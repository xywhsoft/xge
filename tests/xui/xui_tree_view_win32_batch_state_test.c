#define COBJMACROS
#define INITGUID
#define WIN32_LEAN_AND_MEAN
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
#define REQUIRE(e) do { if (!(e)) { fprintf(stderr, "setup line %d: %s\n", __LINE__, #e); ExitProcess(2); } } while (0)
#define HR(e) do { HRESULT h_ = (e); if (FAILED(h_)) { fprintf(stderr, "HRESULT line %d: %08lx (%s)\n", __LINE__, (unsigned long)h_, #e); ExitProcess(2); } } while (0)
#define OK(e) REQUIRE((e) == XUI_OK)

enum { STEP = WM_APP + 1, EXTRA_ROWS = 16384, SCALE_PAIRS = 128 };
enum action {
    CHECK_ROW, UNCHECK_ROW, CHECK_DISABLED, UNCHECK_DISABLED, DISABLE_ROW, ENABLE_ROW,
    REORDER_AND_CHANGE, REFRESH, COLLAPSE, UPDATE_COLLAPSED,
    ADAPTER_THEN_SETTER, SETTER_THEN_ADAPTER, DISABLE_PARENT, ENABLE_PARENT,
    MASKED_REFRESH, MASKED_SETTER, PULSE_PARENT, DISABLE_TREE, ENABLE_TREE,
    REPLACE_ROW, READMIT_ROW, ADD_SCALE_ROWS, TIME_SCALE_UPDATES, MIX_ENABLED, SEED_LOCAL_MASK
};
enum row { FOLDER, WATCHED, DISABLED, ROW_COUNT };
enum mixed_flags { ANCESTOR_ENABLED = 1, LOCAL_ENABLED = 2, LOCAL_FIRST = 4, ALSO_PUBLISH = 8 };
enum { WATCHED_ID = 20, REPLACEMENT_ID = 21, DISABLED_ID = 30 };
static const wchar_t tree_name[] = L"Batch state TreeView";
static const wchar_t* const row_names[] = {L"Batch folder", L"Batch watched", L"Batch disabled"};
static xui_tree_view_node_t model[] = {
    {.iId = 10, .iParent = -1, .sText = "Batch folder", .bExpanded = 1, .bEnabled = 1},
    {.iId = WATCHED_ID, .iParent = 10, .sText = "Batch watched", .bEnabled = 1, .bCheckReserved = 1},
    {.iId = DISABLED_ID, .iParent = 10, .sText = "Batch disabled", .bCheckReserved = 1}
};
static xui_context context;
static xui_widget tree, ancestor;
static int scale, extra_rows, reordered;
static unsigned adapter_reads, checks, failures;
static DWORD provider_pid;

static int node_count(xui_widget widget, void* user)
{
    (void)widget; (void)user;
    return ROW_COUNT - scale + extra_rows;
}

static int node_at(xui_widget widget, int index, xui_tree_view_node_t* out, void* user)
{
    static const int order[] = {FOLDER, DISABLED, WATCHED};
    (void)widget; (void)user;
    ++adapter_reads;
    if (scale && index < 2) {
        *out = model[index + 1];
        out->iParent = -1;
    } else if (!scale && index < ROW_COUNT) {
        *out = model[reordered ? order[index] : index];
    } else {
        *out = (xui_tree_view_node_t){.iId = 100 + index, .iParent = -1, .sText = "Unrelated", .bEnabled = 1};
    }
    return XUI_OK;
}

static void flush(void)
{
    OK(xuiUpdate(context, 0));
    OK(xuiLayout(context));
    OK(xuiDispatchPendingEvents(context));
}

static LRESULT time_scale_updates(void)
{
    typedef BOOL (WINAPI *listening_proc)(void);
    listening_proc listening = (listening_proc)(void*)GetProcAddress(
        GetModuleHandleW(L"UIAutomationCore.dll"), "UiaClientsAreListening");
    REQUIRE(listening);
    BOOL listening_before = listening();
    LARGE_INTEGER start, end, freq;
    unsigned before = adapter_reads;
    REQUIRE(QueryPerformanceFrequency(&freq) && QueryPerformanceCounter(&start));
    for (int i = 0; i < SCALE_PAIRS; ++i) {
        xui_widget target = i % 2 ? tree : ancestor;
        OK(xuiWidgetSetEnabled(target, 0));
        flush();
        OK(xuiWidgetSetEnabled(target, 1));
        flush();
    }
    REQUIRE(QueryPerformanceCounter(&end));
    BOOL listening_after = listening();
    printf("Scale: 2 requested row elements, %d unrelated nodes, %d disable/enable pairs: %.3f ms; adapter reads=%u; UIA listening before/after=%d/%d\n",
        extra_rows, SCALE_PAIRS, 1000.0 * (end.QuadPart - start.QuadPart) / freq.QuadPart, adapter_reads - before,
        !!listening_before, !!listening_after);
    REQUIRE(before == adapter_reads);
    return listening_before || listening_after ? 2 : 1;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
    if (message != STEP) return DefWindowProcW(window, message, wp, lp);
    xui_call_scope_t scope = {0};
    switch (wp) {
    case CHECK_ROW: OK(xuiTreeViewSetNodeChecked(tree, WATCHED_ID, 1)); break;
    case UNCHECK_ROW:
        OK(xuiTreeViewSetNodeChecked(tree, WATCHED_ID, 0));
        model[WATCHED].bChecked = 0;
        break;
    case CHECK_DISABLED: OK(xuiTreeViewSetNodeChecked(tree, DISABLED_ID, 1)); break;
    case UNCHECK_DISABLED: OK(xuiTreeViewSetNodeChecked(tree, DISABLED_ID, 0)); break;
    case DISABLE_ROW: OK(xuiTreeViewSetNodeEnabled(tree, WATCHED_ID, 0)); break;
    case ENABLE_ROW: OK(xuiTreeViewSetNodeEnabled(tree, WATCHED_ID, 1)); break;
    case REORDER_AND_CHANGE:
        reordered = 1;
        model[WATCHED].bEnabled = 0;
        model[WATCHED].bChecked = 1;
        /* IDs stay put even though the sibling positions are swapped. */
        REQUIRE(xuiTreeViewFindNode(tree, WATCHED_ID) == 1);
        OK(xuiTreeViewRefreshAdapter(tree));
        REQUIRE(xuiTreeViewFindNode(tree, WATCHED_ID) == 2);
        break;
    case REFRESH: OK(xuiTreeViewRefreshAdapter(tree)); break;
    case COLLAPSE:
        model[FOLDER].bExpanded = 0;
        OK(xuiTreeViewSetNodeExpanded(tree, 10, 0));
        break;
    case UPDATE_COLLAPSED:
        model[WATCHED].bEnabled = 1;
        model[WATCHED].bChecked = 0;
        OK(xuiTreeViewRefreshAdapter(tree));
        break;
    case ADAPTER_THEN_SETTER:
    case SETTER_THEN_ADAPTER:
        OK(xuiCallScopeBegin(context, &scope));
        if (wp == ADAPTER_THEN_SETTER) {
            model[WATCHED].bChecked = 1;
            OK(xuiTreeViewRefreshAdapter(tree));
            OK(xuiTreeViewSetNodeChecked(tree, WATCHED_ID, 0));
            model[WATCHED].bChecked = 0;
        } else {
            OK(xuiTreeViewSetNodeChecked(tree, WATCHED_ID, 1));
            OK(xuiTreeViewRefreshAdapter(tree));
        }
        OK(xuiCallScopeEnd(&scope));
        break;
    case DISABLE_PARENT: OK(xuiWidgetSetEnabled(ancestor, 0)); break;
    case ENABLE_PARENT: OK(xuiWidgetSetEnabled(ancestor, 1)); break;
    case MASKED_REFRESH:
        model[WATCHED].bEnabled = 0;
        OK(xuiTreeViewRefreshAdapter(tree));
        break;
    case MASKED_SETTER:
        model[WATCHED].bEnabled = 1;
        OK(xuiTreeViewSetNodeEnabled(tree, WATCHED_ID, 1));
        break;
    case PULSE_PARENT:
        OK(xuiCallScopeBegin(context, &scope));
        OK(xuiWidgetSetEnabled(ancestor, 1));
        OK(xuiWidgetSetEnabled(ancestor, 0));
        OK(xuiCallScopeEnd(&scope));
        break;
    case DISABLE_TREE: OK(xuiWidgetSetEnabled(tree, 0)); break;
    case ENABLE_TREE: OK(xuiWidgetSetEnabled(tree, 1)); break;
    case SEED_LOCAL_MASK:
        model[WATCHED].bEnabled = 0;
        OK(xuiTreeViewSetNodeEnabled(tree, WATCHED_ID, 0));
        break;
    case MIX_ENABLED: {
        const int ancestor_enabled = !!(lp & ANCESTOR_ENABLED), local_enabled = !!(lp & LOCAL_ENABLED);
        OK(xuiCallScopeBegin(context, &scope));
        if (lp & LOCAL_FIRST) OK(xuiTreeViewSetNodeEnabled(tree, WATCHED_ID, local_enabled));
        OK(xuiWidgetSetEnabled(ancestor, ancestor_enabled));
        if (!(lp & LOCAL_FIRST)) OK(xuiTreeViewSetNodeEnabled(tree, WATCHED_ID, local_enabled));
        if (lp & ALSO_PUBLISH) {
            model[WATCHED].bEnabled = local_enabled;
            model[WATCHED].bChecked = 1;
            OK(xuiTreeViewRefreshAdapter(tree));
        }
        OK(xuiCallScopeEnd(&scope));
        break;
    }
    case REPLACE_ROW:
        OK(xuiCallScopeBegin(context, &scope));
        /* A change is pending for the old identity, not for its same-name replacement. */
        OK(xuiTreeViewSetNodeChecked(tree, WATCHED_ID, 1));
        model[WATCHED].iId = REPLACEMENT_ID;
        model[WATCHED].bEnabled = 0;
        model[WATCHED].bChecked = 1;
        OK(xuiTreeViewRefreshAdapter(tree));
        OK(xuiCallScopeEnd(&scope));
        break;
    case READMIT_ROW:
        model[WATCHED].iId = WATCHED_ID;
        model[WATCHED].bEnabled = 1;
        model[WATCHED].bChecked = 0;
        OK(xuiTreeViewRefreshAdapter(tree));
        break;
    case ADD_SCALE_ROWS:
        extra_rows = EXTRA_ROWS;
        OK(xuiTreeViewRefreshAdapter(tree));
        break;
    case TIME_SCALE_UPDATES: return time_scale_updates();
    default: REQUIRE(0);
    }
    flush();
    return 1;
}

typedef struct runtime_id {
    LONG parts[16];
    unsigned count;
} runtime_id;

static runtime_id read_id(SAFEARRAY* array)
{
    runtime_id id = {0};
    LONG lo, hi;
    if (!array || SafeArrayGetDim(array) != 1 ||
        FAILED(SafeArrayGetLBound(array, 1, &lo)) || FAILED(SafeArrayGetUBound(array, 1, &hi)) ||
        hi < lo || (LONGLONG)hi - lo >= (LONGLONG)COUNT(id.parts)) return id;
    id.count = (unsigned)((LONGLONG)hi - lo + 1);
    for (unsigned i = 0; i < id.count; ++i) {
        LONG index = lo + (LONG)i;
        if (FAILED(SafeArrayGetElement(array, &index, &id.parts[i]))) return (runtime_id){0};
    }
    return id;
}

static runtime_id current_id(IUIAutomationElement* item)
{
    SAFEARRAY* array = NULL;
    HR(IUIAutomationElement_GetRuntimeId(item, &array));
    runtime_id id = read_id(array);
    if (array) SafeArrayDestroy(array);
    REQUIRE(id.count);
    return id;
}

static int same_id(runtime_id a, runtime_id b)
{
    return a.count && a.count == b.count && !memcmp(a.parts, b.parts, a.count * sizeof(a.parts[0]));
}

static void print_id(runtime_id id)
{
    putchar('[');
    for (unsigned i = 0; i < id.count; ++i) printf("%s%ld", i ? "," : "", (long)id.parts[i]);
    putchar(']');
}

typedef struct property_event {
    PROPERTYID property;
    VARTYPE type;
    LONG value;
    int pid;
    wchar_t name[64];
    runtime_id id;
} property_event;

static SRWLOCK event_lock = SRWLOCK_INIT;
static property_event events[32];
static unsigned event_count;

static ULONG STDMETHODCALLTYPE sink_ref(IUIAutomationPropertyChangedEventHandler* self)
{
    (void)self;
    return 1; /* Static sink, alive for the entire client process. */
}

static HRESULT STDMETHODCALLTYPE sink_query(IUIAutomationPropertyChangedEventHandler* self, REFIID iid, void** out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationPropertyChangedEventHandler))
        return E_NOINTERFACE;
    *out = self;
    sink_ref(self);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_property(IUIAutomationPropertyChangedEventHandler* self,
    IUIAutomationElement* sender, PROPERTYID property, VARIANT value)
{
    property_event event = {.property = property, .type = value.vt};
    VARIANT id = {0};
    BSTR name = NULL;
    (void)self;
    if (value.vt == VT_BOOL) event.value = value.boolVal;
    if (value.vt == VT_I4) event.value = value.lVal;
    /* Use cached source identity even if the row retires before delivery. */
    if (SUCCEEDED(IUIAutomationElement_GetCachedPropertyValue(sender, UIA_RuntimeIdPropertyId, &id)) &&
        id.vt == (VT_ARRAY | VT_I4)) event.id = read_id(id.parray);
    VariantClear(&id);
    if (SUCCEEDED(IUIAutomationElement_get_CachedName(sender, &name)) && name && SysStringLen(name) < COUNT(event.name))
        wcscpy(event.name, name);
    SysFreeString(name);
    (void)IUIAutomationElement_get_CachedProcessId(sender, &event.pid);
    AcquireSRWLockExclusive(&event_lock);
    if (event_count < COUNT(events)) events[event_count] = event;
    ++event_count;
    ReleaseSRWLockExclusive(&event_lock);
    return S_OK;
}

static IUIAutomationPropertyChangedEventHandlerVtbl sink_vtable = {sink_query, sink_ref, sink_ref, on_property};
static IUIAutomationPropertyChangedEventHandler sink = {&sink_vtable};

static void check(const char* label, int pass)
{
    ++checks;
    failures += !pass;
    printf("%s: %s\n", label, pass ? "PASS" : "FAIL");
}

static DWORD_PTR step_with(HWND window, enum action action, LPARAM value)
{
    DWORD_PTR result = 0;
    REQUIRE(SendMessageTimeoutW(window, STEP, action, value, SMTO_ABORTIFHUNG, 10000, &result) && result);
    return result;
}

static DWORD_PTR step(HWND window, enum action action)
{
    return step_with(window, action, 0);
}

typedef struct expected_event {
    enum row row;
    PROPERTYID property;
    LONG value;
} expected_event;

#define ENABLED(row, value) {row, UIA_IsEnabledPropertyId, value ? VARIANT_TRUE : VARIANT_FALSE}
#define TOGGLE(row, state) {row, UIA_ToggleToggleStatePropertyId, ToggleState_##state}

static const char* property_name(PROPERTYID id)
{
    if (id == UIA_IsEnabledPropertyId) return "IsEnabled";
    if (id == UIA_ToggleToggleStatePropertyId) return "ToggleState";
    return "unknown";
}

static int report(const char* label, const runtime_id ids[ROW_COUNT], const expected_event* expected, unsigned count)
{
    unsigned matched = 0, consumed;
    REQUIRE(count < sizeof(matched) * 8);
    /* The provider flushes synchronously; the client callback does not. */
    ULONGLONG until = GetTickCount64() + 1700;
    if (count) {
        for (;;) {
            AcquireSRWLockShared(&event_lock);
            consumed = event_count;
            ReleaseSRWLockShared(&event_lock);
            if (consumed >= count || GetTickCount64() >= until) break;
            Sleep(10);
        }
    }
    Sleep(count ? 180 : 350);
    property_event snapshot[COUNT(events)];
    AcquireSRWLockExclusive(&event_lock);
    consumed = event_count;
    memcpy(snapshot, events, sizeof(snapshot));
    event_count = 0;
    ReleaseSRWLockExclusive(&event_lock);
    printf("%s: %u property callbacks (expected %u)\n", label, consumed, count);
    for (unsigned i = 0; i < consumed && i < COUNT(snapshot); ++i) {
        const property_event* event = &snapshot[i];
        printf("  %s(%d) name=\"%ls\" pid=%d runtime=", property_name(event->property),
            event->property, event->name, event->pid);
        print_id(event->id);
        printf(" vt=%u value=%ld\n", (unsigned)event->type, (long)event->value);
        for (unsigned j = 0; j < count; ++j) {
            const expected_event* want = &expected[j];
            if ((matched & (1u << j)) || event->property != want->property ||
                event->type != (want->property == UIA_IsEnabledPropertyId ? VT_BOOL : VT_I4) ||
                event->value != want->value || (DWORD)event->pid != provider_pid ||
                wcscmp(event->name, row_names[want->row]) || !same_id(event->id, ids[want->row])) continue;
            matched |= 1u << j;
            break;
        }
    }
    int pass = consumed == count && matched == (1u << count) - 1;
    if (!pass) for (unsigned j = 0; j < count; ++j) {
        if (matched & (1u << j)) continue;
        printf("  missing %s name=\"%ls\" runtime=", property_name(expected[j].property), row_names[expected[j].row]);
        print_id(ids[expected[j].row]);
        printf(" value=%ld\n", (long)expected[j].value);
    }
    check(label, pass);
    return pass;
}

static IUIAutomationElement* find_named(IUIAutomation* ui, IUIAutomationElement* root, const wchar_t* name)
{
    IUIAutomationCondition* condition = NULL;
    IUIAutomationElement* item = NULL;
    VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
    REQUIRE(value.bstrVal);
    HR(IUIAutomation_CreatePropertyCondition(ui, UIA_NamePropertyId, value, &condition));
    VariantClear(&value);
    HR(IUIAutomationElement_FindFirst(root, TreeScope_Descendants, condition, &item));
    IUIAutomationCondition_Release(condition);
    REQUIRE(item);
    return item;
}

static IUIAutomationTogglePattern* toggle_pattern(IUIAutomationElement* item)
{
    IUIAutomationTogglePattern* toggle = NULL;
    HR(IUIAutomationElement_GetCurrentPattern(item, UIA_TogglePatternId, (IUnknown**)&toggle));
    return toggle;
}

static int row_semantics(IUIAutomationElement* item, runtime_id id, int enabled, int offscreen)
{
    BOOL current_enabled, current_offscreen;
    CONTROLTYPEID type;
    HR(IUIAutomationElement_get_CurrentControlType(item, &type));
    HR(IUIAutomationElement_get_CurrentIsEnabled(item, &current_enabled));
    HR(IUIAutomationElement_get_CurrentIsOffscreen(item, &current_offscreen));
    return type == UIA_TreeItemControlTypeId && same_id(id, current_id(item)) && !!current_enabled == enabled &&
        (offscreen < 0 || !!current_offscreen == offscreen);
}

static int row_state(IUIAutomationElement* item, runtime_id id, int enabled, enum ToggleState checked, int offscreen)
{
    enum ToggleState current_toggle;
    int semantic = row_semantics(item, id, enabled, offscreen);
    IUIAutomationTogglePattern* toggle = toggle_pattern(item);
    if (!toggle) {
        printf("  no Toggle pattern on runtime="); print_id(id); putchar('\n');
        return 0;
    }
    HR(IUIAutomationTogglePattern_get_CurrentToggleState(toggle, &current_toggle));
    IUIAutomationTogglePattern_Release(toggle);
    return semantic && current_toggle == checked;
}

static int retired(IUIAutomationElement* item)
{
    BSTR name = NULL;
    HRESULT hr = IUIAutomationElement_get_CurrentName(item, &name);
    SysFreeString(name);
    return hr == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
}

static void scale_client(HWND window, IUIAutomation* ui, IUIAutomationElement* root)
{
    IUIAutomationTreeWalker* walker = NULL;
    IUIAutomationElement *first = NULL, *second = NULL;
    /* Direct navigation requests two row providers, not a descendant search. */
    HR(IUIAutomation_get_RawViewWalker(ui, &walker));
    HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, root, &first));
    REQUIRE(first);
    HR(IUIAutomationTreeWalker_GetNextSiblingElement(walker, first, &second));
    REQUIRE(second);
    runtime_id a = current_id(first), b = current_id(second);
    DWORD_PTR small = step(window, TIME_SCALE_UPDATES);
    step(window, ADD_SCALE_ROWS);
    DWORD_PTR large = step(window, TIME_SCALE_UPDATES);
    printf("Scale timing: %s (diagnostic only; not an enumeration counter)\n",
        small == 1 && large == 1 ? "no UIA listeners observed" : "UIA reported listeners; no-listener path not verified");
    check("two retained rows still resolve after the large model and state updates",
        row_semantics(first, a, 1, -1) && row_semantics(second, b, 0, -1));
    IUIAutomationElement_Release(second);
    IUIAutomationElement_Release(first);
    IUIAutomationTreeWalker_Release(walker);
}

static void mixed_enabled(HWND window, IUIAutomationElement* watched, IUIAutomationElement* disabled,
    const runtime_id ids[ROW_COUNT])
{
    const expected_event off[] = {ENABLED(WATCHED, 0)}, on[] = {ENABLED(WATCHED, 1)};
    const expected_event toggled[] = {TOGGLE(WATCHED, On)}, untoggled[] = {TOGGLE(WATCHED, Off)};
    const struct {
        const char* label;
        int ancestor, local, expected;
    } cases[] = {
        {"both disabled", 0, 0, 0}, {"both enabled", 1, 1, 1},
        {"mask transfers from ancestor to row", 1, 0, -1},
        {"mask transfers from row to ancestor", 0, 1, -1}
    };
    for (int local_first = 0; local_first <= 1; ++local_first) {
        const int order = local_first ? LOCAL_FIRST : 0;
        for (unsigned i = 0; i < COUNT(cases); ++i) {
            if (i == 2) {
                step(window, DISABLE_PARENT);
                report("mixed enabled: seed ancestor mask", ids, off, COUNT(off));
            }
            char label[128];
            snprintf(label, sizeof(label), "mixed enabled (%s): %s",
                local_first ? "row first" : "ancestor first", cases[i].label);
            step_with(window, MIX_ENABLED, order | (cases[i].ancestor ? ANCESTOR_ENABLED : 0) |
                (cases[i].local ? LOCAL_ENABLED : 0));
            const int expected = cases[i].expected;
            report(label, ids, expected < 0 ? NULL : expected ? on : off, expected >= 0);
            snprintf(label, sizeof(label), "mixed enabled (%s): retained state after %s",
                local_first ? "row first" : "ancestor first", cases[i].label);
            check(label, row_semantics(watched, ids[WATCHED], cases[i].ancestor && cases[i].local, 1) &&
                row_semantics(disabled, ids[DISABLED], 0, 1));
        }
        step(window, ENABLE_PARENT);
        report("mixed enabled: reset ancestor mask", ids, on, COUNT(on));

        step(window, SEED_LOCAL_MASK);
        report("mixed enabled + publication: seed local mask", ids, off, COUNT(off));
        step_with(window, MIX_ENABLED, order | LOCAL_ENABLED | ALSO_PUBLISH);
        report(local_first ? "mixed enabled + publication (row first): Toggle only" :
            "mixed enabled + publication (ancestor first): Toggle only", ids, toggled, COUNT(toggled));
        check("mixed enabled + publication leaves retained row disabled and checked",
            row_state(watched, ids[WATCHED], 0, ToggleState_On, 1) && row_semantics(disabled, ids[DISABLED], 0, 1));
        step(window, ENABLE_PARENT);
        report("mixed enabled + publication: reset ancestor mask", ids, on, COUNT(on));
        step(window, UNCHECK_ROW);
        report("mixed enabled + publication: reset checked state", ids, untoggled, COUNT(untoggled));
    }
}

static int event_client(HWND window, IUIAutomation* ui, IUIAutomationElement* root)
{
    IUIAutomationElement* items[ROW_COUNT];
    runtime_id ids[ROW_COUNT];
    for (unsigned i = 0; i < ROW_COUNT; ++i) {
        items[i] = find_named(ui, root, row_names[i]);
        ids[i] = current_id(items[i]);
        printf("Retained \"%ls\" runtime=", row_names[i]); print_id(ids[i]); putchar('\n');
    }
    IUIAutomationElement* watched = items[WATCHED];
    IUIAutomationElement* disabled = items[DISABLED];
    check("initial rows have different identities and expected state",
        !same_id(ids[WATCHED], ids[DISABLED]) && row_state(watched, ids[WATCHED], 1, ToggleState_Off, -1) &&
        row_semantics(disabled, ids[DISABLED], 0, -1));

    IUIAutomationCacheRequest* cache = NULL;
    PROPERTYID properties[] = {UIA_IsEnabledPropertyId, UIA_ToggleToggleStatePropertyId};
    HR(IUIAutomation_CreateCacheRequest(ui, &cache));
    HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_NamePropertyId));
    HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_ProcessIdPropertyId));
    HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_RuntimeIdPropertyId));
    /* Cover every fixture leaf, including new identities, without subscribing
     * to TreeView's own widgets. Structure invalidation is a separate contract. */
    HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(ui, items[FOLDER], TreeScope_Descendants,
        cache, &sink, properties, COUNT(properties)));

    const expected_event checked[] = {TOGGLE(WATCHED, On)}, unchecked[] = {TOGGLE(WATCHED, Off)};
    const expected_event peer_checked[] = {TOGGLE(DISABLED, On)}, peer_unchecked[] = {TOGGLE(DISABLED, Off)};
    const expected_event batch_off[] = {ENABLED(WATCHED, 0), TOGGLE(WATCHED, On)};
    const expected_event batch_on[] = {ENABLED(WATCHED, 1), TOGGLE(WATCHED, Off)};
    const expected_event enabled_off[] = {ENABLED(WATCHED, 0)}, enabled_on[] = {ENABLED(WATCHED, 1)};

    step(window, CHECK_ROW);
    int observable = report("direct watched toggle reaches the separate UIA client", ids, checked, COUNT(checked));
    step(window, UNCHECK_ROW);
    report("direct watched toggle reset", ids, unchecked, COUNT(unchecked));
    step(window, CHECK_DISABLED);
    observable &= report("direct unrelated-row control proves subscription coverage", ids, peer_checked, COUNT(peer_checked));
    step(window, UNCHECK_DISABLED);
    report("direct unrelated-row toggle reset", ids, peer_unchecked, COUNT(peer_unchecked));
    step(window, DISABLE_ROW);
    observable &= report("direct watched disable reaches the separate UIA client", ids, enabled_off, COUNT(enabled_off));
    step(window, ENABLE_ROW);
    report("direct watched enable reset", ids, enabled_on, COUNT(enabled_on));
    IUIAutomationTogglePattern* disabled_toggle = toggle_pattern(disabled);
    check("fresh disabled-row Toggle command returns UIA_E_ELEMENTNOTENABLED",
        disabled_toggle && IUIAutomationTogglePattern_Toggle(disabled_toggle) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
    if (disabled_toggle) IUIAutomationTogglePattern_Release(disabled_toggle);
    report("attempting native Toggle on the disabled row is silent", ids, NULL, 0);

    step(window, REORDER_AND_CHANGE);
    report("reordering refresh emits exactly two watched property changes", ids, batch_off, COUNT(batch_off));
    check("retained watched identity reads refreshed values",
        row_state(watched, ids[WATCHED], 0, ToggleState_On, -1) &&
        row_semantics(disabled, ids[DISABLED], 0, -1));
    step(window, REFRESH);
    report("unchanged refresh is silent for both watched properties", ids, NULL, 0);

    step(window, COLLAPSE);
    report("collapse alone does not change either property", ids, NULL, 0);
    check("collapsed row is still a semantic TreeItem and offscreen", row_semantics(watched, ids[WATCHED], 0, 1));
    step(window, UPDATE_COLLAPSED);
    report("refresh still reports both properties for the collapsed row", ids, batch_on, COUNT(batch_on));
    check("collapsed row keeps its identity, semantics, and offscreen state",
        row_state(watched, ids[WATCHED], 1, ToggleState_Off, 1));

    step(window, ADAPTER_THEN_SETTER);
    report("same-scope adapter change then setter revert is silent", ids, NULL, 0);
    step(window, SETTER_THEN_ADAPTER);
    report("same-scope setter change then adapter revert is silent", ids, NULL, 0);
    check("both reverted updates leave the collapsed row enabled and unchecked",
        row_state(watched, ids[WATCHED], 1, ToggleState_Off, 1));

    step(window, DISABLE_PARENT);
    report("ancestor disable changes enabled rows only", ids, enabled_off, COUNT(enabled_off));
    check("ancestor disable is visible on both retained leaves",
        row_semantics(watched, ids[WATCHED], 0, 1) && row_semantics(disabled, ids[DISABLED], 0, 1));
    step(window, MASKED_REFRESH);
    report("adapter local disable under disabled ancestor is silent", ids, NULL, 0);
    check("adapter local disable stays effectively disabled", row_semantics(watched, ids[WATCHED], 0, 1));
    step(window, MASKED_SETTER);
    report("setter local enable under disabled ancestor cannot claim IsEnabled", ids, NULL, 0);
    check("setter local enable stays effectively disabled", row_semantics(watched, ids[WATCHED], 0, 1));
    step(window, PULSE_PARENT);
    report("same-scope ancestor enable/disable pulse is silent", ids, NULL, 0);
    check("ancestor pulse leaves the row effectively disabled", row_semantics(watched, ids[WATCHED], 0, 1));
    step(window, ENABLE_PARENT);
    report("ancestor reenable changes enabled rows only", ids, enabled_on, COUNT(enabled_on));
    check("ancestor reenable restores only the locally enabled leaf",
        row_state(watched, ids[WATCHED], 1, ToggleState_Off, 1) &&
        row_semantics(disabled, ids[DISABLED], 0, 1));

    step(window, DISABLE_TREE);
    report("TreeView disable changes enabled rows only", ids, enabled_off, COUNT(enabled_off));
    check("tree disable is visible on the retained leaf", row_semantics(watched, ids[WATCHED], 0, 1));
    step(window, ENABLE_TREE);
    report("TreeView reenable changes enabled rows only", ids, enabled_on, COUNT(enabled_on));
    check("tree reenable restores only the locally enabled leaf",
        row_state(watched, ids[WATCHED], 1, ToggleState_Off, 1) &&
        row_semantics(disabled, ids[DISABLED], 0, 1));

    mixed_enabled(window, watched, disabled, ids);

    step(window, REPLACE_ROW);
    report("same-scope retirement drops the pending change, notifies neither identity", ids, NULL, 0);
    IUIAutomationElement* replacement = find_named(ui, items[FOLDER], row_names[WATCHED]);
    runtime_id replacement_id = current_id(replacement);
    printf("Same-name replacement runtime="); print_id(replacement_id); putchar('\n');
    check("same-name replacement has its own state and old provider is unavailable",
        retired(watched) && !same_id(replacement_id, ids[WATCHED]) &&
        row_state(replacement, replacement_id, 0, ToggleState_On, 1));

    step(window, READMIT_ROW);
    report("readmitting the original model ID does not publish a stale property", ids, NULL, 0);
    IUIAutomationElement* readmitted = find_named(ui, items[FOLDER], row_names[WATCHED]);
    runtime_id readmitted_id = current_id(readmitted);
    printf("Readmitted model ID runtime="); print_id(readmitted_id); putchar('\n');
    check("readmitted ID is a new incarnation and neither retired provider revives",
        retired(watched) && retired(replacement) && !same_id(readmitted_id, ids[WATCHED]) &&
        !same_id(readmitted_id, replacement_id) && row_state(readmitted, readmitted_id, 1, ToggleState_Off, 1));
    ids[WATCHED] = readmitted_id;
    step(window, CHECK_ROW);
    report("post-retirement control reports only the new Runtime ID", ids, checked, COUNT(checked));

    HR(IUIAutomation_RemovePropertyChangedEventHandler(ui, items[FOLDER], &sink));
    IUIAutomationElement_Release(readmitted);
    IUIAutomationElement_Release(replacement);
    IUIAutomationCacheRequest_Release(cache);
    for (unsigned i = 0; i < ROW_COUNT; ++i) IUIAutomationElement_Release(items[i]);
    return observable;
}

static int run_client(HWND window)
{
    IUIAutomation* ui = NULL;
    IUIAutomationElement* host = NULL;
    int observable = 1;
    REQUIRE(GetWindowThreadProcessId(window, &provider_pid) && provider_pid != GetCurrentProcessId());
    printf("UIA provider PID=%lu; client PID=%lu\n", (unsigned long)provider_pid, (unsigned long)GetCurrentProcessId());
    HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&ui));
    HR(IUIAutomation_ElementFromHandle(ui, window, &host));
    REQUIRE(host);
    IUIAutomationElement* root = find_named(ui, host, tree_name);
    if (scale) scale_client(window, ui, root);
    else observable = event_client(window, ui, root);
    IUIAutomationElement_Release(root);
    IUIAutomationElement_Release(host);
    IUIAutomation_Release(ui);
    CoUninitialize();
    printf("TreeView Win32 batch state%s: %u checks, %u failures%s\n", scale ? " scale" : "",
        checks, failures, observable ? "" : "; positive event controls did not match");
    return !observable ? 3 : failures != 0;
}

int main(int argc, char** argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    scale = argc > 1 && !strcmp(argv[argc - 1], "--scale");
    if (argc == 3 + scale && !strcmp(argv[1], "--client"))
        return run_client((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10));
    REQUIRE(argc == 1 + scale);
    HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
    WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
        .lpszClassName = L"XUI.TreeView.Batch.State"};
    REQUIRE(RegisterClassW(&wc));
    int x = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) + 64;
    int y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    HWND window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, wc.lpszClassName,
        L"TreeView batch state probe", WS_OVERLAPPEDWINDOW, x, y, 500, 370, NULL, NULL, wc.hInstance, NULL);
    RECT rect;
    REQUIRE(window && GetClientRect(window, &rect));
    xui_test_proxy_state_t proxy;
    xui_font font;
    xuiTestProxyInit(&proxy);
    OK(xuiCreate(&context));
    OK(xuiSetProxy(context, &proxy.tProxy));
    OK(proxy.tProxy.fontLoadFile(&proxy.tProxy, &font, "test.ttf", 16, 0));
    OK(xuiSetDefaultFont(context, font));
    OK(xuiSetViewportSize(context, rect.right, rect.bottom));
    OK(xuiWidgetCreate(context, &ancestor));
    OK(xuiSetRootWidget(context, ancestor));
    OK(xuiTreeViewCreate(context, &tree, NULL));
    OK(xuiWidgetAddChild(ancestor, tree));
    OK(xuiWidgetSetRect(tree, (xui_rect_t){10, 10, 350, 250}));
    OK(xuiWidgetSetAccessibleName(tree, "Batch state TreeView"));
    OK(xuiTreeViewSetAdapter(tree, node_count, node_at, NULL));
    OK(xuiLayout(context));
    OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, rect.right, rect.bottom}));
    REQUIRE(SetWindowPos(window, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW));
    REQUIRE(GetWindowRect(window, &rect) && rect.left >= x && GetForegroundWindow() != window);
    flush();

    wchar_t executable[MAX_PATH], command[MAX_PATH + 80];
    DWORD length = GetModuleFileNameW(NULL, executable, COUNT(executable));
    REQUIRE(length && length < COUNT(executable));
    REQUIRE(swprintf(command, COUNT(command), L"\"%ls\" --client %llu%ls", executable,
        (unsigned long long)(UINT_PTR)window, scale ? L" --scale" : L"") > 0);
    STARTUPINFOW startup = {.cb = sizeof(startup)};
    PROCESS_INFORMATION client;
    REQUIRE(CreateProcessW(executable, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &client));
    CloseHandle(client.hThread);
    ULONGLONG deadline = GetTickCount64() + 60000;
    DWORD result, wait;
    while ((wait = MsgWaitForMultipleObjects(1, &client.hProcess, FALSE, 50, QS_ALLINPUT)) != WAIT_OBJECT_0) {
        REQUIRE(wait == WAIT_TIMEOUT || wait == WAIT_OBJECT_0 + 1);
        if (GetTickCount64() >= deadline) {
            TerminateProcess(client.hProcess, 2);
            WaitForSingleObject(client.hProcess, 5000);
            REQUIRE(0 && "UIA client timed out");
        }
        MSG message;
        while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
    }
    REQUIRE(GetExitCodeProcess(client.hProcess, &result));
    CloseHandle(client.hProcess);
    REQUIRE(GetForegroundWindow() != window);
    OK(xuiDestroyChecked(context));
    proxy.tProxy.fontDestroy(&proxy.tProxy, font);
    DestroyWindow(window);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    CoUninitialize();
    return (int)result;
}
