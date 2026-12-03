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
#define REQUIRE(e) do { if (!(e)) { fprintf(stderr, "TreeView events setup line %d: %s\n", __LINE__, #e); ExitProcess(2); } } while (0)
#define HR(e) do { HRESULT hr_ = (e); if (FAILED(hr_)) { fprintf(stderr, "TreeView events HRESULT line %d: %08lx (%s)\n", __LINE__, (unsigned long)hr_, #e); ExitProcess(2); } } while (0)
#define OK(e) REQUIRE((e) == XUI_OK)

enum { STEP = WM_APP + 1 };
enum { ENTER_CONTROL, ENTER_TREE, FOCUS_CHILD, INSERT_VISIBLE, REVEAL, REORDER, REFRESH,
       DROP_SELECTION, EMPTY, FLUSH, COLLAPSE_FOLDER, DISABLE_CHILD, ENABLE_CHILD,
       DISABLE_TREE, ENABLE_TREE, CHECK_CHILD, UNCHECK_CHILD, MOVE_CHILD_TO_END,
       RESTORE_CHILD_POSITION, DROP_LARGE_CHILD };
enum { CONTROL, TREE, FOLDER, CHILD, PEER, SELECTION, STRUCTURE, EXPANDED, COLLAPSED,
       SELECTED_ITEM, REMOVED_CHILD, REMOVED_PEER, ITEM_ENABLED, ITEM_DISABLED,
       ITEM_CHECKED, ITEM_UNCHECKED, EXTRA, COUNTERS };
enum { MODE_EVENTS, MODE_SCALE, MODE_MEMBERSHIP, MODE_ITEM_STATE, MODE_IDENTITY_SCALE };
enum { LARGE_NODE_COUNT = 16384 };
static const wchar_t* const names[] = {L"Tree audit control", L"Tree events audit", L"Folder", L"Child", L"Peer"};
static const xui_tree_view_node_t nodes[] = {
    {.iId = 10, .iParent = -1, .sText = "Folder", .bExpanded = 1, .bEnabled = 1},
    {.iId = 20, .iParent = 10, .sText = "Child", .bEnabled = 1},
    {.iId = 40, .iParent = -1, .sText = "Peer", .bEnabled = 1}
};
static xui_context context;
static xui_widget tree, control;
static DWORD provider_pid;
static volatile LONG counters[COUNTERS];
static unsigned checks, failures, dataset;
static int mode;

static int node_count(xui_widget widget, void* user)
{
    (void)widget;
    (void)user;
    if (mode == MODE_SCALE || mode == MODE_IDENTITY_SCALE) return LARGE_NODE_COUNT - (dataset == 5);
    return dataset <= 1 ? 3 : dataset == 2 ? 2 : 0;
}

static int node_at(xui_widget widget, int index, xui_tree_view_node_t* out, void* user)
{
    static const int order[] = {2, 0, 1};
    (void)widget; (void)user;
    if (mode == MODE_IDENTITY_SCALE && dataset >= 4) {
        if (dataset == 4 && index == LARGE_NODE_COUNT - 1) {
            *out = nodes[1];
            return XUI_OK;
        }
        if (index > 0) ++index;
    }
    if (index >= 3) {
        *out = (xui_tree_view_node_t){.iId = 100 + index, .iParent = -1, .sText = "Other", .bEnabled = 1};
        return XUI_OK;
    }
    *out = nodes[dataset == 1 ? order[index] : index];
    if (mode == MODE_ITEM_STATE && out->iId == 20) out->bCheckReserved = 1;
    return XUI_OK;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
    if (message != STEP) return DefWindowProcW(window, message, wp, lp);
    switch (wp) {
    case ENTER_CONTROL: OK(xuiSetFocusWidget(context, control)); break;
    case ENTER_TREE: OK(xuiSetFocusWidget(context, tree)); break;
    case FOCUS_CHILD: {
        int index = xuiTreeViewFindNode(tree, 20);
        xui_accessible_node_t child = {.iSize = sizeof(child)};
        REQUIRE(index >= 0);
        OK(xuiWidgetGetAccessibleNode(tree, index + 1, &child));
        OK(xuiWidgetPerformAccessibleAction(tree, child.iId, XUI_ACCESSIBLE_ACTION_FOCUS, NULL));
        break;
    }
    case INSERT_VISIBLE: OK(xuiTreeViewAddNode(tree, 30, 10, "Inserted")); break;
    case REVEAL: OK(xuiTreeViewEnsureVisible(tree, 20)); break;
    case REORDER: dataset = 1; OK(xuiTreeViewRefreshAdapter(tree)); break;
    case REFRESH: OK(xuiTreeViewRefreshAdapter(tree)); break;
    case DROP_SELECTION: dataset = 2; OK(xuiTreeViewRefreshAdapter(tree)); break;
    case EMPTY: dataset = 3; OK(xuiTreeViewRefreshAdapter(tree)); break;
    case COLLAPSE_FOLDER: OK(xuiTreeViewSetNodeExpanded(tree, 10, 0)); break;
    case DISABLE_CHILD: OK(xuiTreeViewSetNodeEnabled(tree, 20, 0)); break;
    case ENABLE_CHILD: OK(xuiTreeViewSetNodeEnabled(tree, 20, 1)); break;
    case DISABLE_TREE: OK(xuiWidgetSetEnabled(tree, 0)); break;
    case ENABLE_TREE: OK(xuiWidgetSetEnabled(tree, 1)); break;
    case CHECK_CHILD: OK(xuiTreeViewSetNodeChecked(tree, 20, 1)); break;
    case UNCHECK_CHILD: OK(xuiTreeViewSetNodeChecked(tree, 20, 0)); break;
    case MOVE_CHILD_TO_END: dataset = 4; OK(xuiTreeViewRefreshAdapter(tree)); break;
    case RESTORE_CHILD_POSITION: dataset = 0; OK(xuiTreeViewRefreshAdapter(tree)); break;
    case DROP_LARGE_CHILD: dataset = 5; OK(xuiTreeViewRefreshAdapter(tree)); break;
    case FLUSH: break;
    default: REQUIRE(0);
    }
    OK(xuiUpdate(context, 0));
    OK(xuiLayout(context));
    OK(xuiDispatchPendingEvents(context));
    return 1;
}

#define HANDLER(Type, prefix) \
static ULONG STDMETHODCALLTYPE prefix##_ref(Type* self) { (void)self; return 1; } \
static HRESULT STDMETHODCALLTYPE prefix##_query(Type* self, REFIID iid, void** out) \
{ \
    if (!out) return E_POINTER; \
    *out = NULL; \
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_##Type)) return E_NOINTERFACE; \
    *out = self; return S_OK; \
}
HANDLER(IUIAutomationFocusChangedEventHandler, focus)
HANDLER(IUIAutomationEventHandler, selection)
HANDLER(IUIAutomationStructureChangedEventHandler, structure)
HANDLER(IUIAutomationPropertyChangedEventHandler, property)

static HRESULT STDMETHODCALLTYPE on_focus(IUIAutomationFocusChangedEventHandler* self, IUIAutomationElement* sender)
{
    int pid = 0;
    BSTR name = NULL;
    (void)self;
    if (FAILED(IUIAutomationElement_get_CachedProcessId(sender, &pid)) || (DWORD)pid != provider_pid) return S_OK;
    if (SUCCEEDED(IUIAutomationElement_get_CachedName(sender, &name)) && name) {
        for (size_t i = 0; i < COUNT(names); ++i) {
            if (!wcscmp(name, names[i])) { InterlockedIncrement(&counters[i]); SysFreeString(name); return S_OK; }
        }
    }
    SysFreeString(name);
    InterlockedIncrement(&counters[EXTRA]);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_selection(IUIAutomationEventHandler* self, IUIAutomationElement* sender, EVENTID event)
{
    int code = EXTRA;
    (void)self;
    if (event == UIA_Selection_InvalidatedEventId) code = SELECTION;
    if (event == UIA_SelectionItem_ElementSelectedEventId || event == UIA_SelectionItem_ElementRemovedFromSelectionEventId) {
        BSTR name = NULL;
        if (SUCCEEDED(IUIAutomationElement_get_CachedName(sender, &name)) && name) {
            if (!wcscmp(name, names[CHILD]))
                code = event == UIA_SelectionItem_ElementSelectedEventId ? SELECTED_ITEM : REMOVED_CHILD;
            else if (event == UIA_SelectionItem_ElementRemovedFromSelectionEventId && !wcscmp(name, names[PEER]))
                code = REMOVED_PEER;
        }
        SysFreeString(name);
    }
    InterlockedIncrement(&counters[code]);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_structure(IUIAutomationStructureChangedEventHandler* self,
    IUIAutomationElement* sender, enum StructureChangeType change, SAFEARRAY* id)
{
    (void)self; (void)sender; (void)id;
    InterlockedIncrement(&counters[change == StructureChangeType_ChildrenInvalidated ? STRUCTURE : EXTRA]);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_property(IUIAutomationPropertyChangedEventHandler* self,
    IUIAutomationElement* sender, PROPERTYID prop, VARIANT value)
{
    (void)self; (void)sender;
    int code = EXTRA;
    if (prop == UIA_ExpandCollapseExpandCollapseStatePropertyId && value.vt == VT_I4) {
        if (value.lVal == ExpandCollapseState_Expanded) code = EXPANDED;
        if (value.lVal == ExpandCollapseState_Collapsed) code = COLLAPSED;
    } else if (mode == MODE_ITEM_STATE) {
        BSTR name = NULL;
        if (SUCCEEDED(IUIAutomationElement_get_CachedName(sender, &name)) && name && !wcscmp(name, names[CHILD])) {
            if (prop == UIA_IsEnabledPropertyId && value.vt == VT_BOOL)
                code = value.boolVal ? ITEM_ENABLED : ITEM_DISABLED;
            if (prop == UIA_ToggleToggleStatePropertyId && value.vt == VT_I4) {
                if (value.lVal == ToggleState_On) code = ITEM_CHECKED;
                if (value.lVal == ToggleState_Off) code = ITEM_UNCHECKED;
            }
        }
        SysFreeString(name);
    }
    InterlockedIncrement(&counters[code]);
    return S_OK;
}

static IUIAutomationFocusChangedEventHandlerVtbl focus_vtbl = {focus_query, focus_ref, focus_ref, on_focus};
static IUIAutomationEventHandlerVtbl selection_vtbl = {selection_query, selection_ref, selection_ref, on_selection};
static IUIAutomationStructureChangedEventHandlerVtbl structure_vtbl = {structure_query, structure_ref, structure_ref, on_structure};
static IUIAutomationPropertyChangedEventHandlerVtbl property_vtbl = {property_query, property_ref, property_ref, on_property};
static IUIAutomationFocusChangedEventHandler focus_sink = {&focus_vtbl};
static IUIAutomationEventHandler selection_sink = {&selection_vtbl};
static IUIAutomationStructureChangedEventHandler structure_sink = {&structure_vtbl};
static IUIAutomationPropertyChangedEventHandler property_sink = {&property_vtbl};

static void check(const char* label, int pass)
{
    ++checks;
    failures += !pass;
    printf("%s: %s\n", label, pass ? "PASS" : "FAIL");
}

static void step(HWND window, WPARAM action)
{
    DWORD_PTR result;
    REQUIRE(SendMessageTimeoutW(window, STEP, action, 0, SMTO_ABORTIFHUNG, 5000, &result) && result == 1);
}

static void collect_events(HWND window, const LONG expected[COUNTERS], LONG actual[COUNTERS])
{
    step(window, FLUSH);
    ULONGLONG start = GetTickCount64();
    for (;;) {
        int ready = 1;
        for (int i = 0; i < COUNTERS; ++i)
            if (InterlockedCompareExchange(&counters[i], 0, 0) < expected[i]) ready = 0;
        if (ready || GetTickCount64() - start >= 3000) break;
        Sleep(15);
    }
    Sleep(180);
    for (int i = 0; i < COUNTERS; ++i) actual[i] = InterlockedExchange(&counters[i], 0);
}

static int report_events(HWND window, const char* label, int focus_target, int selected, int structure, int expanded, int collapsed)
{
    LONG actual[COUNTERS], expected[COUNTERS] = {0};
    if (focus_target >= 0) expected[focus_target] = 1;
    expected[SELECTION] = selected; expected[STRUCTURE] = structure;
    expected[EXPANDED] = expanded; expected[COLLAPSED] = collapsed;
    collect_events(window, expected, actual);
    int pass = !memcmp(actual, expected, sizeof(actual));
    printf("  focus(control/tree/folder/child/peer)=%ld/%ld/%ld/%ld/%ld selection=%ld structure=%ld expand=%ld collapse=%ld other=%ld\n",
        actual[CONTROL], actual[TREE], actual[FOLDER], actual[CHILD], actual[PEER],
        actual[SELECTION], actual[STRUCTURE], actual[EXPANDED], actual[COLLAPSED], actual[EXTRA]);
    check(label, pass);
    return pass;
}

static IUIAutomationElement* find_named(IUIAutomation* ui, IUIAutomationElement* root, int which)
{
    IUIAutomationCondition* condition = NULL;
    IUIAutomationElement* item = NULL;
    VARIANT name = {.vt = VT_BSTR, .bstrVal = SysAllocString(names[which])};
    REQUIRE(name.bstrVal);
    HR(IUIAutomation_CreatePropertyCondition(ui, UIA_NamePropertyId, name, &condition));
    VariantClear(&name);
    HR(IUIAutomationElement_FindFirst(root, TreeScope_Descendants, condition, &item));
    IUIAutomationCondition_Release(condition);
    REQUIRE(item);
    return item;
}

static int focused(IUIAutomationElement* element)
{
    BOOL value = FALSE;
    HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(element, &value));
    return value != FALSE;
}

static int selected(IUIAutomationElement* element)
{
    IUIAutomationSelectionItemPattern* pattern = NULL;
    BOOL value = FALSE;
    HR(IUIAutomationElement_GetCurrentPattern(element, UIA_SelectionItemPatternId, (IUnknown**)&pattern));
    REQUIRE(pattern);
    HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(pattern, &value));
    IUIAutomationSelectionItemPattern_Release(pattern);
    return value != FALSE;
}

static int same_element(IUIAutomation* ui, IUIAutomationElement* a, IUIAutomationElement* b)
{
    BOOL same = FALSE;
    if (a && b) HR(IUIAutomation_CompareElements(ui, a, b, &same));
    return same != FALSE;
}

static void selection_contract(HWND window, IUIAutomation* ui, IUIAutomationElement* root,
    IUIAutomationElement* folder, IUIAutomationElement* child, IUIAutomationCacheRequest* cache)
{
    IUIAutomationSelectionItemPattern* item = NULL;
    IUIAutomationSelectionPattern* treeSelection = NULL;
    IUIAutomationExpandCollapsePattern* leaf = NULL;
    IUIAutomationElement *container = NULL, *parent = NULL;
    IUIAutomationTreeWalker* walker = NULL;
    HR(IUIAutomationElement_GetCurrentPattern(child, UIA_SelectionItemPatternId, (IUnknown**)&item));
    HR(IUIAutomationElement_GetCurrentPattern(root, UIA_SelectionPatternId, (IUnknown**)&treeSelection));
    REQUIRE(item && treeSelection);
    HR(IUIAutomationSelectionItemPattern_get_CurrentSelectionContainer(item, &container));
    check("nested item reports the tree as its selection container", same_element(ui, container, root));
    if (container) IUIAutomationElement_Release(container);
    HR(IUIAutomation_get_RawViewWalker(ui, &walker)); REQUIRE(walker);
    HR(IUIAutomationTreeWalker_GetParentElement(walker, child, &parent));
    check("raw navigation still has the folder as the parent", same_element(ui, parent, folder));
    if (parent) IUIAutomationElement_Release(parent);
    IUIAutomationTreeWalker_Release(walker);
    HR(IUIAutomationElement_GetCurrentPattern(child, UIA_ExpandCollapsePatternId, (IUnknown**)&leaf));
    int leaf_ok = 0;
    if (leaf) {
        enum ExpandCollapseState state;
        HR(IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(leaf, &state));
        leaf_ok = state == ExpandCollapseState_LeafNode &&
            IUIAutomationExpandCollapsePattern_Expand(leaf) == (HRESULT)UIA_E_INVALIDOPERATION &&
            IUIAutomationExpandCollapsePattern_Collapse(leaf) == (HRESULT)UIA_E_INVALIDOPERATION;
        IUIAutomationExpandCollapsePattern_Release(leaf);
    }
    check("leaf exposes LeafNode and rejects expand/collapse", leaf_ok);

    HR(IUIAutomation_AddAutomationEventHandler(ui, UIA_Selection_InvalidatedEventId, root, TreeScope_Element, cache, &selection_sink));
    HR(IUIAutomation_AddAutomationEventHandler(ui, UIA_SelectionItem_ElementSelectedEventId, child, TreeScope_Element, cache, &selection_sink));
    HR(IUIAutomationSelectionItemPattern_Select(item));
    step(window, FLUSH);
    ULONGLONG started = GetTickCount64();
    while (InterlockedCompareExchange(&counters[SELECTED_ITEM], 0, 0) == 0 && GetTickCount64() - started < 1200) Sleep(10);
    Sleep(180);
    LONG item_events = InterlockedExchange(&counters[SELECTED_ITEM], 0);
    LONG tree_events = InterlockedExchange(&counters[SELECTION], 0);
    check("native Select reports the nested item and invalidates its tree once",
        item_events == 1 && tree_events == 1);
    HR(IUIAutomationSelectionItemPattern_Select(item));
    step(window, FLUSH); Sleep(180);
    check("restating selection emits no duplicate selection event",
        InterlockedCompareExchange(&counters[SELECTED_ITEM], 0, 0) == 0 &&
        InterlockedCompareExchange(&counters[SELECTION], 0, 0) == 0);

    LARGE_INTEGER frequency, start, end;
    REQUIRE(QueryPerformanceFrequency(&frequency) && QueryPerformanceCounter(&start));
    int all_match = 1;
    for (int i = 0; i < 16; ++i) {
        IUIAutomationElementArray* array = NULL;
        IUIAutomationElement* entry = NULL;
        int count = 0;
        HR(IUIAutomationSelectionPattern_GetCurrentSelection(treeSelection, &array)); REQUIRE(array);
        HR(IUIAutomationElementArray_get_Length(array, &count));
        if (count == 1) HR(IUIAutomationElementArray_GetElement(array, 0, &entry));
        all_match &= same_element(ui, entry, child);
        if (entry) IUIAutomationElement_Release(entry);
        IUIAutomationElementArray_Release(array);
    }
    REQUIRE(QueryPerformanceCounter(&end));
    printf("TreeView selection: 16384 nodes, 16 native queries, %.3f ms\n",
        1000.0 * (end.QuadPart - start.QuadPart) / frequency.QuadPart);
    check("whole-tree selection consistently returns the same nested item", all_match);
    IUIAutomationSelectionPattern_Release(treeSelection);
    IUIAutomationSelectionItemPattern_Release(item);
}

static void member_events(HWND window, const char* label, int item_event)
{
    LONG actual[COUNTERS], expected[COUNTERS] = {0};
    if (item_event >= 0) expected[SELECTION] = expected[item_event] = 1;
    collect_events(window, expected, actual);
    printf("  invalidated=%ld selected_child=%ld removed_child=%ld removed_peer=%ld other=%ld\n",
        actual[SELECTION], actual[SELECTED_ITEM], actual[REMOVED_CHILD], actual[REMOVED_PEER], actual[EXTRA]);
    check(label, !memcmp(actual, expected, sizeof(actual)));
}

static void membership_contract(HWND window, IUIAutomation* ui, IUIAutomationElement* root,
    IUIAutomationElement* folder, IUIAutomationElement* child, IUIAutomationElement* peer,
    IUIAutomationCacheRequest* cache)
{
    IUIAutomationSelectionItemPattern *child_item = NULL, *peer_item = NULL;
    IUIAutomationSelectionPattern* selection = NULL;
    IUIAutomationElementArray* array = NULL;
    BOOL multiple = TRUE, required = TRUE, offscreen = FALSE;
    int length = -1;
    HR(IUIAutomationElement_GetCurrentPattern(child, UIA_SelectionItemPatternId, (IUnknown**)&child_item));
    HR(IUIAutomationElement_GetCurrentPattern(peer, UIA_SelectionItemPatternId, (IUnknown**)&peer_item));
    HR(IUIAutomationElement_GetCurrentPattern(root, UIA_SelectionPatternId, (IUnknown**)&selection));
    REQUIRE(child_item && peer_item && selection);
    HR(IUIAutomationSelectionPattern_get_CurrentCanSelectMultiple(selection, &multiple));
    HR(IUIAutomationSelectionPattern_get_CurrentIsSelectionRequired(selection, &required));
    check("tree advertises an optional single selection", !multiple && !required);
    step(window, FOCUS_CHILD);
    check("independent focus starts on the child, with the peer selected", focused(child) && selected(peer));
    HR(IUIAutomation_AddAutomationEventHandler(ui, UIA_Selection_InvalidatedEventId, root, TreeScope_Element, cache, &selection_sink));
    HR(IUIAutomation_AddAutomationEventHandler(ui, UIA_SelectionItem_ElementSelectedEventId, child, TreeScope_Element, cache, &selection_sink));
    HR(IUIAutomation_AddAutomationEventHandler(ui, UIA_SelectionItem_ElementRemovedFromSelectionEventId, child, TreeScope_Element, cache, &selection_sink));
    HR(IUIAutomation_AddAutomationEventHandler(ui, UIA_SelectionItem_ElementRemovedFromSelectionEventId, peer, TreeScope_Element, cache, &selection_sink));

    check("adding the selected peer is a successful no-op", IUIAutomationSelectionItemPattern_AddToSelection(peer_item) == S_OK);
    check("removing an unselected child is a successful no-op", IUIAutomationSelectionItemPattern_RemoveFromSelection(child_item) == S_OK);
    check("adding a second item refuses to replace the selection",
        IUIAutomationSelectionItemPattern_AddToSelection(child_item) == (HRESULT)UIA_E_INVALIDOPERATION && focused(child) && selected(peer));
    member_events(window, "no-op and conflicting operations send no events", -1);

    check("remove clears the selected peer without moving independent focus",
        IUIAutomationSelectionItemPattern_RemoveFromSelection(peer_item) == S_OK && !selected(peer) && focused(child));
    member_events(window, "clearing invalidates the tree and reports the peer removed once", REMOVED_PEER);
    step(window, COLLAPSE_FOLDER);
    HR(IUIAutomationElement_get_CurrentIsOffscreen(child, &offscreen));
    check("collapse hides the child and moves keyboard focus to its folder", offscreen && focused(folder));
    HRESULT add = IUIAutomationSelectionItemPattern_AddToSelection(child_item);
    HR(IUIAutomationElement_get_CurrentIsOffscreen(child, &offscreen));
    check("add reveals a hidden child without replacing keyboard focus", add == S_OK && !offscreen && selected(child) && focused(folder));
    member_events(window, "add reports exactly one selected-child event and one invalidation", SELECTED_ITEM);
    check("repeated add is a successful no-op", IUIAutomationSelectionItemPattern_AddToSelection(child_item) == S_OK);
    member_events(window, "repeated add emits no events", -1);
    check("remove clears the selected child while the folder keeps focus",
        IUIAutomationSelectionItemPattern_RemoveFromSelection(child_item) == S_OK && !selected(child) && focused(folder));
    member_events(window, "clearing reports the nested child removed once", REMOVED_CHILD);
    HR(IUIAutomationSelectionPattern_GetCurrentSelection(selection, &array)); REQUIRE(array);
    HR(IUIAutomationElementArray_get_Length(array, &length));
    check("selection array is empty after removing the last item", length == 0);
    IUIAutomationElementArray_Release(array);

    step(window, DISABLE_CHILD);
    check("disabled children reject membership changes",
        IUIAutomationSelectionItemPattern_AddToSelection(child_item) == (HRESULT)UIA_E_ELEMENTNOTENABLED &&
        IUIAutomationSelectionItemPattern_RemoveFromSelection(child_item) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
    step(window, EMPTY);
    check("retired children reject membership changes",
        IUIAutomationSelectionItemPattern_AddToSelection(child_item) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE &&
        IUIAutomationSelectionItemPattern_RemoveFromSelection(child_item) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
    member_events(window, "disabled and retired actions do not publish selection changes", -1);
    IUIAutomationSelectionPattern_Release(selection);
    IUIAutomationSelectionItemPattern_Release(child_item); IUIAutomationSelectionItemPattern_Release(peer_item);
}

static BOOL is_enabled(IUIAutomationElement* item)
{
    BOOL result = FALSE;
    HR(IUIAutomationElement_get_CurrentIsEnabled(item, &result));
    return result;
}

static enum ToggleState toggle_value(IUIAutomationTogglePattern* toggle)
{
    enum ToggleState result = ToggleState_Indeterminate;
    HR(IUIAutomationTogglePattern_get_CurrentToggleState(toggle, &result));
    return result;
}

static void item_events(HWND window, const char* label, int event)
{
    LONG expected[COUNTERS] = {0}, actual[COUNTERS];
    if (event >= 0) expected[event] = 1;
    collect_events(window, expected, actual);
    printf("  child enabled=%ld disabled=%ld checked=%ld unchecked=%ld other=%ld\n",
        actual[ITEM_ENABLED], actual[ITEM_DISABLED], actual[ITEM_CHECKED], actual[ITEM_UNCHECKED], actual[EXTRA]);
    check(label, !memcmp(expected, actual, sizeof(actual)));
}

static void item_state_contract(HWND window, IUIAutomation* ui, IUIAutomationElement* child,
    IUIAutomationElement* peer, IUIAutomationCacheRequest* cache)
{
    IUIAutomationTogglePattern* toggle = NULL;
    BOOL offscreen = FALSE;
    PROPERTYID props[] = {UIA_IsEnabledPropertyId, UIA_ToggleToggleStatePropertyId};
    HR(IUIAutomationElement_GetCurrentPattern(child, UIA_TogglePatternId, (IUnknown**)&toggle));
    REQUIRE(toggle);
    check("child starts enabled and unchecked", is_enabled(child) && toggle_value(toggle) == ToggleState_Off);
    HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(ui, child, TreeScope_Element,
        cache, &property_sink, props, COUNT(props)));
    HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(ui, peer, TreeScope_Element,
        cache, &property_sink, props, COUNT(props)));

    step(window, CHECK_CHILD);
    check("programmatic check is readable immediately", toggle_value(toggle) == ToggleState_On);
    item_events(window, "programmatic check notifies only the child once", ITEM_CHECKED);
    step(window, CHECK_CHILD);
    item_events(window, "repeating check is silent", -1);
    HR(IUIAutomationTogglePattern_Toggle(toggle));
    check("native toggle changes the same child", toggle_value(toggle) == ToggleState_Off && selected(peer));
    item_events(window, "native toggle notifies only the child once", ITEM_UNCHECKED);

    step(window, DISABLE_CHILD);
    check("disabled state is readable and cached Toggle rejects the action",
        !is_enabled(child) && is_enabled(peer) &&
        IUIAutomationTogglePattern_Toggle(toggle) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
    item_events(window, "disabling only changes the child once", ITEM_DISABLED);
    step(window, DISABLE_CHILD);
    item_events(window, "repeating disable is silent", -1);
    step(window, ENABLE_CHILD);
    check("enabled state is readable after reenabling", is_enabled(child));
    item_events(window, "reenabling only changes the child once", ITEM_ENABLED);

    step(window, COLLAPSE_FOLDER);
    HR(IUIAutomationElement_get_CurrentIsOffscreen(child, &offscreen));
    check("collapsed child remains live and offscreen", offscreen && is_enabled(child));
    step(window, CHECK_CHILD);
    check("collapsed child still reports its updated toggle state", toggle_value(toggle) == ToggleState_On);
    item_events(window, "collapsed child still reports the actual change", ITEM_CHECKED);
    step(window, UNCHECK_CHILD);
    item_events(window, "collapsed child reports its state reverting once", ITEM_UNCHECKED);

    step(window, DISABLE_TREE);
    HR(IUIAutomation_RemovePropertyChangedEventHandler(ui, peer, &property_sink));
    /* Flushing twice isolates ancestor changes from the explicit child setters. */
    LONG ignored[COUNTERS], empty[COUNTERS] = {0};
    collect_events(window, empty, ignored);
    step(window, DISABLE_CHILD);
    step(window, ENABLE_CHILD);
    check("local enabled flags do not bypass disabled ancestry", !is_enabled(child));
    item_events(window, "a masked local change does not report effective IsEnabled", -1);
    step(window, ENABLE_TREE);
    check("enabling the tree restores the last local state", is_enabled(child));
    HR(IUIAutomation_RemoveAllEventHandlers(ui));
    step(window, EMPTY);
    check("a retired child's Toggle action is unavailable",
        IUIAutomationTogglePattern_Toggle(toggle) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
    IUIAutomationTogglePattern_Release(toggle);
}

static void identity_scale_contract(HWND window, IUIAutomationElement* child, IUIAutomationElement* peer)
{
    LARGE_INTEGER freq, start, end;
    LONGLONG ticks = 0;
    int mismatches = 0;
    BSTR name = NULL;
    REQUIRE(QueryPerformanceFrequency(&freq));
    for (int i = 0; i < 8; ++i) {
        step(window, i % 2 ? RESTORE_CHILD_POSITION : MOVE_CHILD_TO_END);
        QueryPerformanceCounter(&start);
        HRESULT status = IUIAutomationElement_get_CurrentName(child, &name);
        QueryPerformanceCounter(&end);
        ticks += end.QuadPart - start.QuadPart;
        mismatches += FAILED(status) || !name || wcscmp(name, names[CHILD]) != 0;
        SysFreeString(name);
        name = NULL;
    }
    check("retained child still resolves after eight large adapter reorders", mismatches == 0);
    check("the retained peer remains selected", selected(peer));
    step(window, DROP_LARGE_CHILD);
    HRESULT status = IUIAutomationElement_get_CurrentName(child, &name);
    check("removing the child invalidates its old provider in the large tree", status == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
    SysFreeString(name);
    printf("TreeView retained identity: %d nodes, 8 reads after reorder, %.3f ms\n",
        LARGE_NODE_COUNT, ticks * 1000.0 / freq.QuadPart);
}

static int run_client(HWND window)
{
    IUIAutomation* ui = NULL;
    IUIAutomationCacheRequest* cache = NULL;
    IUIAutomationElement* host = NULL;
    IUIAutomationExpandCollapsePattern* pattern = NULL;
    PROPERTYID expansion = UIA_ExpandCollapseExpandCollapseStatePropertyId;
    int observable = 0;
    REQUIRE(GetWindowThreadProcessId(window, &provider_pid) && provider_pid != GetCurrentProcessId());
    HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&ui));
    HR(IUIAutomation_ElementFromHandle(ui, window, &host));
    REQUIRE(host);
    IUIAutomationElement* root = find_named(ui, host, TREE);
    IUIAutomationElement* folder = find_named(ui, root, FOLDER);
    IUIAutomationElement* child = find_named(ui, folder, CHILD);
    IUIAutomationElement* peer = find_named(ui, root, PEER);
    HR(IUIAutomationElement_GetCurrentPattern(folder, UIA_ExpandCollapsePatternId, (IUnknown**)&pattern));
    REQUIRE(pattern && selected(peer));
    HR(IUIAutomation_CreateCacheRequest(ui, &cache));
    HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_NamePropertyId));
    HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_ProcessIdPropertyId));
    if (mode != MODE_EVENTS) {
        if (mode == MODE_SCALE) selection_contract(window, ui, root, folder, child, cache);
        else if (mode == MODE_MEMBERSHIP) membership_contract(window, ui, root, folder, child, peer, cache);
        else if (mode == MODE_ITEM_STATE) item_state_contract(window, ui, child, peer, cache);
        else identity_scale_contract(window, child, peer);
        printf("TreeView Win32 %s: %u checks, %u failures\n",
            mode == MODE_SCALE ? "selection" : mode == MODE_MEMBERSHIP ? "membership" :
            mode == MODE_ITEM_STATE ? "item state" : "identity scale", checks, failures);
        goto cleanup;
    }
    HR(IUIAutomation_AddFocusChangedEventHandler(ui, cache, &focus_sink));
    HR(IUIAutomation_AddAutomationEventHandler(ui, UIA_Selection_InvalidatedEventId, root, TreeScope_Element, cache, &selection_sink));
    HR(IUIAutomation_AddStructureChangedEventHandler(ui, root, TreeScope_Element, cache, &structure_sink));
    HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(ui, folder, TreeScope_Element, cache, &property_sink, &expansion, 1));
    Sleep(140);

    step(window, ENTER_CONTROL);
    observable = report_events(window, "sibling is a positive focus-event control", CONTROL, 0, 0, 0, 0);
    step(window, ENTER_TREE);
    report_events(window, "enter reports the selected peer once", PEER, 0, 0, 0, 0);

    HR(IUIAutomationExpandCollapsePattern_Collapse(pattern));
    report_events(window, "collapse reports the changed folder, not the shifted peer", -1, 0, 1, 0, 1);
    check("collapsing a preceding branch leaves peer selected and focused", focused(peer) && selected(peer));
    HR(IUIAutomationExpandCollapsePattern_Collapse(pattern));
    report_events(window, "idempotent collapse is silent", -1, 0, 0, 0, 0);
    HR(IUIAutomationExpandCollapsePattern_Expand(pattern));
    report_events(window, "expand reports the changed folder, not the shifted peer", -1, 0, 1, 1, 0);

    step(window, FOCUS_CHILD);
    report_events(window, "independent child focus does not replace selection", CHILD, 0, 0, 0, 0);
    step(window, INSERT_VISIBLE);
    report_events(window, "inserting an unrelated child only changes structure", -1, 0, 1, 0, 0);
    check("insert keeps independent focus and selection", focused(child) && selected(peer));
    step(window, FOCUS_CHILD);
    report_events(window, "restating child focus is silent", -1, 0, 0, 0, 0);
    HR(IUIAutomationExpandCollapsePattern_Collapse(pattern));
    report_events(window, "collapsing a focused child falls back to its folder once", FOLDER, 0, 1, 0, 1);
    check("focus fallback keeps the separate selection", focused(folder) && selected(peer));
    step(window, REVEAL);
    report_events(window, "revealing a hidden row announces the expanded folder without moving focus", -1, 0, 1, 1, 0);

    step(window, REORDER);
    report_events(window, "adapter reorder does not announce retained selection or focus", -1, 0, 1, 0, 0);
    IUIAutomationElement* moved = find_named(ui, root, PEER);
    BOOL same = FALSE;
    HR(IUIAutomation_CompareElements(ui, moved, peer, &same));
    check("reorder preserves peer identity and independent folder focus", same && focused(folder) && selected(peer));
    IUIAutomationElement_Release(moved);
    step(window, REFRESH);
    report_events(window, "unchanged adapter refresh has no focus or selection event", -1, 0, 1, 0, 0);
    step(window, DROP_SELECTION);
    report_events(window, "removing the selected peer only invalidates selection", -1, 1, 1, 0, 0);
    step(window, EMPTY);
    report_events(window, "removing the focused folder returns focus to tree root", TREE, 0, 1, 0, 0);
    check("empty tree root has focus", focused(root));
    step(window, REFRESH);
    report_events(window, "empty refresh does not repeat focus and selection", -1, 0, 1, 0, 0);

    printf("TreeView Win32 events: %u checks, %u failures; positive focus %s\n", checks, failures, observable ? "received" : "missing");
cleanup:
    HR(IUIAutomation_RemoveAllEventHandlers(ui));
    IUIAutomationCacheRequest_Release(cache);
    IUIAutomationExpandCollapsePattern_Release(pattern);
    IUIAutomationElement_Release(peer); IUIAutomationElement_Release(child); IUIAutomationElement_Release(folder);
    IUIAutomationElement_Release(root); IUIAutomationElement_Release(host); IUIAutomation_Release(ui);
    CoUninitialize();
    return mode == MODE_EVENTS && !observable ? 3 : failures != 0;
}

int main(int argc, char** argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc > 1 && !strcmp(argv[argc - 1], "--selection-scale")) mode = MODE_SCALE;
    if (argc > 1 && !strcmp(argv[argc - 1], "--membership")) mode = MODE_MEMBERSHIP;
    if (argc > 1 && !strcmp(argv[argc - 1], "--item-state")) mode = MODE_ITEM_STATE;
    if (argc > 1 && !strcmp(argv[argc - 1], "--identity-scale")) mode = MODE_IDENTITY_SCALE;
    if (argc == 3 + (mode != MODE_EVENTS) && !strcmp(argv[1], "--client"))
        return run_client((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10));
    REQUIRE(argc == 1 + (mode != MODE_EVENTS));
    HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
    WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"XUI.TreeView.Events"};
    REQUIRE(RegisterClassW(&wc));
    int x = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) + 64;
    int y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    HWND window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, wc.lpszClassName, L"Tree events provider",
        WS_OVERLAPPEDWINDOW, x, y, 500, 370, NULL, NULL, wc.hInstance, NULL);
    RECT rect;
    REQUIRE(window && GetClientRect(window, &rect));
    xui_test_proxy_state_t proxy;
    xui_font font;
    xui_widget root;
    const xui_button_desc_t button = {.iSize = sizeof(button), .sText = "Tree audit control"};
    xuiTestProxyInit(&proxy);
    OK(xuiCreate(&context)); OK(xuiSetProxy(context, &proxy.tProxy));
    OK(proxy.tProxy.fontLoadFile(&proxy.tProxy, &font, "test.ttf", 16, 0));
    OK(xuiSetDefaultFont(context, font)); OK(xuiSetViewportSize(context, rect.right, rect.bottom));
    OK(xuiWidgetCreate(context, &root)); OK(xuiSetRootWidget(context, root));
    OK(xuiButtonCreate(context, &control, &button)); OK(xuiWidgetAddChild(root, control));
    OK(xuiWidgetSetRect(control, (xui_rect_t){10, 10, 160, 25}));
    OK(xuiTreeViewCreate(context, &tree, NULL)); OK(xuiWidgetAddChild(root, tree));
    OK(xuiWidgetSetRect(tree, (xui_rect_t){10, 45, 350, 250}));
    OK(xuiWidgetSetAccessibleName(tree, "Tree events audit"));
    OK(xuiTreeViewSetAdapter(tree, node_count, node_at, NULL));
    OK(xuiTreeViewSetSelected(tree, 40)); OK(xuiLayout(context));
    OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, rect.right, rect.bottom}));
    REQUIRE(SetWindowPos(window, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW));
    REQUIRE(GetWindowRect(window, &rect) && rect.left >= x && GetForegroundWindow() != window);
    OK(xuiUpdate(context, 0));
    wchar_t executable[MAX_PATH], command[MAX_PATH + 80];
    DWORD length = GetModuleFileNameW(NULL, executable, COUNT(executable));
    REQUIRE(length && length < COUNT(executable));
    REQUIRE(swprintf(command, COUNT(command), L"\"%ls\" --client %llu%ls", executable,
        (unsigned long long)(UINT_PTR)window, mode == MODE_SCALE ? L" --selection-scale" :
        mode == MODE_MEMBERSHIP ? L" --membership" : mode == MODE_ITEM_STATE ? L" --item-state" :
        mode == MODE_IDENTITY_SCALE ? L" --identity-scale" : L"") > 0);
    STARTUPINFOW startup = {.cb = sizeof(startup)};
    PROCESS_INFORMATION child;
    REQUIRE(CreateProcessW(executable, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
    CloseHandle(child.hThread);
    ULONGLONG start = GetTickCount64();
    DWORD result, wait;
    while ((wait = MsgWaitForMultipleObjects(1, &child.hProcess, FALSE, 50, QS_ALLINPUT)) != WAIT_OBJECT_0) {
        REQUIRE(wait == WAIT_TIMEOUT || wait == WAIT_OBJECT_0 + 1);
        if (GetTickCount64() - start >= 60000) { TerminateProcess(child.hProcess, 2); REQUIRE(0 && "UIA client timed out"); }
        MSG message;
        while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
    }
    REQUIRE(GetExitCodeProcess(child.hProcess, &result));
    CloseHandle(child.hProcess);
    REQUIRE(GetForegroundWindow() != window);
    OK(xuiDestroyChecked(context));
    proxy.tProxy.fontDestroy(&proxy.tProxy, font);
    DestroyWindow(window);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    CoUninitialize();
    return (int)result;
}
