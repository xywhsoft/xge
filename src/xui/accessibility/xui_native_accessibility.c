#include "xui_config.h"
#if XGE_ENABLE_XUI
#include "xui_native_accessibility_internal.h"
#include "xui_accessibility_text_internal.h"
#include "xui_internal.h"
#if defined(_WIN32)
#if XUI_ENABLE_MENU
#include "../controls/xui_menu_win32_internal.h"
#endif
#if XUI_ENABLE_MENUBAR
#include "../controls/xui_menubar_win32_internal.h"
#endif
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <commctrl.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stddef.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef XUI_NATIVE_ACCESSIBILITY_TREE_CACHE_TEST_COUNT
#define XUI_NATIVE_ACCESSIBILITY_TREE_CACHE_TEST_COUNT(field, count) ((void)0)
#endif

/* All queries and actions belong to the owning UI STA. UIA marshals its
 * calls there (UseComThreading); no worker may access an XUI widget. The
 * cache owns a reference, so a client's Release never unlinks a live node. */
typedef struct native_bridge native_bridge;
typedef struct native_node native_node;
typedef struct native_dual_value {
    BSTR text;
    double number;
    bool tracked;
    bool has_text;
    bool has_range;
} native_dual_value;

typedef struct native_range_slider_values {
    float values[2];
    uint32_t generation;
    bool tracked;
} native_range_slider_values;

typedef struct native_range_properties {
    double min, max, small_change, large_change;
} native_range_properties;

typedef struct native_virtual_selection {
    uint64_t before;
    uint64_t current;
    int before_index;
    int index;
} native_virtual_selection;

typedef struct native_event_sender {
    BSTR name;
    ULONGLONG expires; /* Nonzero only while retained outside the UIA tree. */
    CONTROLTYPEID role;
} native_event_sender;

#if XUI_ENABLE_MENU
typedef struct native_menu_geometry {
    native_node* node;
    struct native_menu_geometry** link;
    struct native_menu_geometry* next;
    struct UiaRect bounds;
    bool offscreen;
} native_menu_geometry;
#endif

struct native_node {
    IRawElementProviderSimple simple;
    IRawElementProviderFragment fragment;
    IRawElementProviderFragmentRoot root;
    IValueProvider value;
    IInvokeProvider invoke;
    IToggleProvider toggle;
    IRangeValueProvider range;
    ISelectionItemProvider selection_item;
    IExpandCollapseProvider expand;
    IScrollProvider scroll;
    IScrollItemProvider scroll_item;
    ITextProvider text;
    ISelectionProvider selection;
    IWindowProvider window;
    IGridProvider grid;
    IGridItemProvider grid_item;
    LONG refs;
    native_bridge* bridge;
    xui_widget widget;
    uint64_t id;
    LONG serial;
    int host;
    int index_hint;
    int radio_selection_before; /* 0 = untracked; 1 = unchecked; 2 = checked */
    int toggle_state_before; /* 0 = untracked; otherwise ToggleState + 1 */
#if XUI_ENABLE_COMBOBOX
    int combo_expansion_before; /* 0 = untracked; otherwise ExpandCollapseState + 1 */
#endif
    unsigned window_state_before;
    native_dual_value value_before;
    native_range_slider_values range_slider_before;
    native_range_properties* range_properties_before;
    native_virtual_selection* virtual_selection;
    int readonly_before; /* 0 = untracked; 1 = writable; 2 = readonly */
    int password_before; /* 0 = untracked; 1 = plain; 2 = protected */
    uint32_t invoked_sequence;
    native_event_sender* event_sender;
#if XUI_ENABLE_TREE_VIEW
    native_node* tree_state_link; /* Pending list on the root, next item on a row. */
    uint8_t tree_state_before;
    uint8_t tree_state_mask;
    bool tree_state_flushing;
#endif
#if XUI_ENABLE_MENU
    native_menu_geometry* menu_geometry;
#endif
    native_node* next;
};
struct native_bridge {
    LONG refs;
    DWORD thread;
    HWND window;
    xui_context context;
    xui_rect_t window_rect;
    native_node* nodes;
    xmap node_ids; /* Non-owning index; the list owns the live references. */
    native_node* host;
    native_node* retired_events;
    UINT_PTR retired_event_timer;
    int retired_event_count;
    bool overlay_structure_pending;
    bool follows_hwnd_focus;
    bool restore_focus_pending;
#if XUI_ENABLE_TREE_VIEW
    native_node* retired_tree_items;
#endif
#if XUI_ENABLE_MENU
    native_menu_geometry* menu_geometry;
    native_menu_geometry* menu_geometry_cursor;
    bool menu_geometry_dirty;
#endif
#if XUI_ENABLE_MENUBAR
    bool menu_mode_reported;
#endif
    native_bridge* next;
};
static native_bridge* bridges;
static DWORD owner_thread;
static _Thread_local bool thread_has_bridge;
static _Thread_local unsigned pending_window_changes;
#if XUI_ENABLE_TREE_VIEW
static _Thread_local unsigned pending_tree_retire_bridges;
#endif
static LONG next_serial;
static LRESULT (WINAPI *uia_return)(HWND, WPARAM, LPARAM, IRawElementProviderSimple*);
static HRESULT (WINAPI *uia_host)(HWND, IRawElementProviderSimple**);
static HRESULT (WINAPI *uia_event)(IRawElementProviderSimple*, EVENTID);
static HRESULT (WINAPI *uia_notification)(IRawElementProviderSimple*, enum NotificationKind,
    enum NotificationProcessing, BSTR, BSTR);
static HRESULT (WINAPI *uia_property)(IRawElementProviderSimple*, PROPERTYID, VARIANT, VARIANT);
static HRESULT (WINAPI *uia_structure)(IRawElementProviderSimple*, enum StructureChangeType, int*, int);
static HRESULT (WINAPI *uia_disconnect)(IRawElementProviderSimple*);
static BOOL (WINAPI *uia_listening)(void);
static HRESULT (WINAPI *uia_not_supported)(IUnknown**);
static BOOL (WINAPI *subclass_set)(HWND, SUBCLASSPROC, UINT_PTR, DWORD_PTR);
static BOOL (WINAPI *subclass_remove)(HWND, SUBCLASSPROC, UINT_PTR);
static LRESULT (WINAPI *subclass_default)(HWND, UINT, WPARAM, LPARAM);
static IRawElementProviderSimpleVtbl simple_vtbl;
static IRawElementProviderFragmentVtbl fragment_vtbl;
static IRawElementProviderFragmentRootVtbl root_vtbl;
static IValueProviderVtbl value_vtbl;
static IInvokeProviderVtbl invoke_vtbl;
static IToggleProviderVtbl toggle_vtbl;
static IRangeValueProviderVtbl range_vtbl;
static ISelectionItemProviderVtbl selection_item_vtbl;
static IExpandCollapseProviderVtbl expand_vtbl;
static IScrollProviderVtbl scroll_vtbl;
static IScrollItemProviderVtbl scroll_item_vtbl;
static ITextProviderVtbl text_vtbl;
static ISelectionProviderVtbl selection_vtbl;
static IWindowProviderVtbl window_vtbl;
static IGridProviderVtbl grid_vtbl;
static IGridItemProviderVtbl grid_item_vtbl;

#if XUI_ENABLE_MENU
static void track_menu_geometry(native_node* node, const xui_accessible_node_t* source);

static void untrack_menu_geometry(native_node* node)
{
    native_menu_geometry* watch = node->menu_geometry;
    if (!watch) return;
    if (node->bridge->menu_geometry_cursor == watch) node->bridge->menu_geometry_cursor = watch->next;
    *watch->link = watch->next;
    if (watch->next) watch->next->link = watch->link;
    node->menu_geometry = NULL;
    free(watch);
}
#endif

#define NODE(type, member, p) ((native_node*)((char*)(p) - offsetof(native_node, member)))
static ULONG native_addref(native_node* n) { return (ULONG)InterlockedIncrement(&n->refs); }
static void bridge_release(native_bridge* b) { if (!InterlockedDecrement(&b->refs)) free(b); }
static void free_event_sender(native_event_sender* sender)
{
    if (!sender) return;
    SysFreeString(sender->name);
    free(sender);
}
static ULONG native_release(native_node* n)
{
    ULONG refs = (ULONG)InterlockedDecrement(&n->refs);
    if (!refs) {
#if XUI_ENABLE_MENU
        untrack_menu_geometry(n);
#endif
#if XUI_ENABLE_TREE_VIEW
        if (n->id == 1) {
            while (n->tree_state_link) {
                native_node* item = n->tree_state_link;
                n->tree_state_link = item->tree_state_link;
                item->tree_state_link = NULL;
                item->tree_state_mask = 0;
                native_release(item);
            }
        }
#endif
        SysFreeString(n->value_before.text);
        free_event_sender(n->event_sender);
        free(n->range_properties_before);
        free(n->virtual_selection);
        bridge_release(n->bridge);
        free(n);
    }
    return refs;
}
static HRESULT native_query(native_node* n, REFIID iid, void** out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IRawElementProviderSimple)) *out = &n->simple;
    else if (IsEqualIID(iid, &IID_IRawElementProviderFragment)) *out = &n->fragment;
    else if (n->host && IsEqualIID(iid, &IID_IRawElementProviderFragmentRoot)) *out = &n->root;
    else if (IsEqualIID(iid, &IID_IValueProvider)) *out = &n->value;
    else if (IsEqualIID(iid, &IID_IInvokeProvider)) *out = &n->invoke;
    else if (IsEqualIID(iid, &IID_IToggleProvider)) *out = &n->toggle;
    else if (IsEqualIID(iid, &IID_IRangeValueProvider)) *out = &n->range;
    else if (IsEqualIID(iid, &IID_ISelectionItemProvider)) *out = &n->selection_item;
    else if (IsEqualIID(iid, &IID_IExpandCollapseProvider)) *out = &n->expand;
    else if (IsEqualIID(iid, &IID_IScrollProvider)) *out = &n->scroll;
    else if (IsEqualIID(iid, &IID_IScrollItemProvider)) *out = &n->scroll_item;
    else if (IsEqualIID(iid, &IID_ITextProvider)) *out = &n->text;
    else if (IsEqualIID(iid, &IID_ISelectionProvider)) *out = &n->selection;
    else if (IsEqualIID(iid, &IID_IWindowProvider)) *out = &n->window;
    else if (IsEqualIID(iid, &IID_IGridProvider)) *out = &n->grid;
    else if (IsEqualIID(iid, &IID_IGridItemProvider)) *out = &n->grid_item;
    else return E_NOINTERFACE;
    native_addref(n); return S_OK;
}
#define UNKNOWN_METHODS(type, member, prefix) \
static HRESULT STDMETHODCALLTYPE prefix##_query(type* p, REFIID i, void** o) { return native_query(NODE(type, member, p), i, o); } \
static ULONG STDMETHODCALLTYPE prefix##_addref(type* p) { return native_addref(NODE(type, member, p)); } \
static ULONG STDMETHODCALLTYPE prefix##_release(type* p) { return native_release(NODE(type, member, p)); }
UNKNOWN_METHODS(IRawElementProviderSimple, simple, simple)
UNKNOWN_METHODS(IRawElementProviderFragment, fragment, fragment)
UNKNOWN_METHODS(IRawElementProviderFragmentRoot, root, root)
UNKNOWN_METHODS(IValueProvider, value, value)
UNKNOWN_METHODS(IInvokeProvider, invoke, invoke)
UNKNOWN_METHODS(IToggleProvider, toggle, toggle)
UNKNOWN_METHODS(IRangeValueProvider, range, range)
UNKNOWN_METHODS(ISelectionItemProvider, selection_item, selection_item)
UNKNOWN_METHODS(IExpandCollapseProvider, expand, expand)
UNKNOWN_METHODS(IScrollProvider, scroll, scroll)
UNKNOWN_METHODS(IScrollItemProvider, scroll_item, scroll_item)
UNKNOWN_METHODS(ITextProvider, text, text)
UNKNOWN_METHODS(ISelectionProvider, selection, selection)
UNKNOWN_METHODS(IWindowProvider, window, window)
UNKNOWN_METHODS(IGridProvider, grid, grid)
UNKNOWN_METHODS(IGridItemProvider, grid_item, grid_item)

static int widget_exposed(xui_widget widget)
{
    /* Clipping does not remove an otherwise visible widget from the fragment tree. */
    return widget && xuiInternalWidgetIsValid(widget) &&
        xuiWidgetGetEffectiveVisible(widget) && xuiWidgetIsAttachedToContext(widget);
}

static bool retired_event_sender(const native_node* n)
{
    return n->event_sender && n->event_sender->expires &&
        (!n->widget || (n->event_sender->expires > GetTickCount64() && !widget_exposed(n->widget)));
}

static HRESULT native_begin_query(native_node* n, xui_context* context, bool allow_event_sender)
{
    native_bridge* b = n->bridge;
    *context = NULL;
    if (!b->context) return (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    if (GetCurrentThreadId() != b->thread) return RPC_E_WRONG_THREAD;
    if (xuiInternalContextDestroyPending(b->context) || b->context->bDestroying)
        return (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    if (!n->host && !widget_exposed(n->widget) && !(allow_event_sender && retired_event_sender(n)))
        return (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    *context = b->context; xuiInternalOperationEnter(*context); return S_OK;
}
static HRESULT native_begin(native_node* n, xui_context* context)
{ return native_begin_query(n, context, false); }
static HRESULT native_end(xui_context context, HRESULT result)
{ xuiInternalOperationLeave(context); return result; }
#if XUI_ENABLE_LIST_VIEW || XUI_ENABLE_INVENTORY_GRID
static int collection_node_index(xui_widget widget, uint64_t id, int* index)
{
#if XUI_ENABLE_LIST_VIEW
    int status = xuiInternalListViewAccessibleNodeIndex(widget, id, index);
    if (status != XUI_ERROR_UNSUPPORTED) return status;
#endif
#if XUI_ENABLE_INVENTORY_GRID
    return xuiInternalInventoryGridAccessibleNodeIndex(widget, id, index);
#else
    return XUI_ERROR_UNSUPPORTED;
#endif
}

static int collection_next_selection(xui_widget widget, int after, uint64_t* id, int* index)
{
#if XUI_ENABLE_LIST_VIEW
    int status = xuiInternalListViewNextAccessibleSelection(widget, after, id, index);
    if (status != XUI_ERROR_UNSUPPORTED) return status;
#endif
#if XUI_ENABLE_INVENTORY_GRID
    return xuiInternalInventoryGridNextAccessibleSelection(widget, after, id, index);
#else
    return XUI_ERROR_UNSUPPORTED;
#endif
}
#endif

enum native_node_fields { NATIVE_NODE_FULL, NATIVE_NODE_TREE, NATIVE_NODE_NAME, NATIVE_NODE_METADATA };

static HRESULT read_widget_node(xui_widget widget, uint64_t id, int* hint,
    xui_accessible_node_t* out, int* node_count, enum native_node_fields fields)
{
    int i, count;
    memset(out, 0, sizeof(*out)); out->iSize = sizeof(*out);
    if (!xuiInternalWidgetIsValid(widget)) return (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    count = xuiWidgetGetAccessibleNodeCount(widget);
    if (node_count) *node_count = count;
    int (*get_node)(xui_widget, int, xui_accessible_node_t*) = fields == NATIVE_NODE_FULL ?
        xuiWidgetGetAccessibleNode : xuiInternalAccessibilityGetMetadata;
#if XUI_ENABLE_DOCUMENT_VIEW
    if (fields == NATIVE_NODE_TREE || fields == NATIVE_NODE_NAME) {
        int result = xuiInternalDocumentViewAccessibleSummary(widget, id, count,
            hint, fields == NATIVE_NODE_NAME, out);
        if (result != XUI_ERROR_UNSUPPORTED)
            return result == XUI_OK ? S_OK : (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    }
#else
    (void)fields;
#endif
#if XUI_ENABLE_LIST_VIEW || XUI_ENABLE_INVENTORY_GRID || XUI_ENABLE_CHART
    int index;
    int status = XUI_ERROR_UNSUPPORTED;
#if XUI_ENABLE_LIST_VIEW || XUI_ENABLE_INVENTORY_GRID
    status = collection_node_index(widget, id, &index);
#endif
#if XUI_ENABLE_CHART
    if (status == XUI_ERROR_UNSUPPORTED)
        status = xuiInternalChartAccessibleNodeIndex(widget, id, &index);
#endif
    if (status != XUI_ERROR_UNSUPPORTED) {
        if (status == XUI_OK && index >= 0 && index < count &&
            get_node(widget, index, out) == XUI_OK && out->iId == id) {
            *hint = index;
            return S_OK;
        }
        return (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    }
#endif
    /* The position is only a hint: provider identity belongs to the ID. */
    if (*hint >= 0 && *hint < count &&
        get_node(widget, *hint, out) == XUI_OK && out->iId == id)
        return S_OK;
    *hint = -1;
#if XUI_ENABLE_TREE_VIEW
    int tree_index;
    int tree_status = xuiInternalTreeViewAccessibleNodeIndex(widget, id, &tree_index);
    if (tree_status != XUI_ERROR_UNSUPPORTED) {
        if (tree_status == XUI_OK && tree_index >= 0 && tree_index < count &&
            get_node(widget, tree_index, out) == XUI_OK && out->iId == id) {
            *hint = tree_index;
            return S_OK;
        }
        return (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    }
#endif
#if XUI_ENABLE_DOCUMENT_VIEW
    int document_index;
    if (xuiInternalDocumentViewAccessibleNodeIndex(widget, id, &document_index)) {
        if (document_index >= 0 && document_index < count &&
            get_node(widget, document_index, out) == XUI_OK && out->iId == id) {
            *hint = document_index;
            return S_OK;
        }
        return (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    }
#endif
#if XUI_ENABLE_TABLE_VIEW
    int table_index;
    int table_status = xuiInternalTableViewAccessibleNodeIndex(widget, id, &table_index);
    if (table_status != XUI_ERROR_UNSUPPORTED) {
        if (table_status == XUI_OK && table_index >= 0 && table_index < count &&
            get_node(widget, table_index, out) == XUI_OK && out->iId == id) {
            *hint = table_index;
            return S_OK;
        }
        return (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    }
#endif
    for (i = 0; i < count; i++) {
        if (get_node(widget, i, out) != XUI_OK)
            return (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
        if (out->iId == id) { *hint = i; return S_OK; }
    }
    return (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
}
static HRESULT read_node_position(native_node* n, xui_accessible_node_t* out,
    int* node_count, enum native_node_fields fields)
{
    if (n->host) {
        *out = (xui_accessible_node_t){.iSize = sizeof(*out), .iRole = XUI_ACCESSIBLE_ROLE_ROOT, .sName = "XUI"};
        return S_OK;
    }
    return read_widget_node(n->widget, n->id, &n->index_hint, out, node_count, fields);
}
static HRESULT read_node(native_node* n, xui_accessible_node_t* out)
{ return read_node_position(n, out, NULL, NATIVE_NODE_FULL); }

static HRESULT read_node_metadata(native_node* n, xui_accessible_node_t* out)
{ return read_node_position(n, out, NULL, NATIVE_NODE_METADATA); }

static xbytesview native_node_key(uint64_t key[2], xui_widget widget, uint64_t id)
{
    key[0] = (uint64_t)(uintptr_t)widget;
    key[1] = id;
    return xuiXrtBytes(key, 2 * sizeof(*key));
}

static native_node* unlink_cached_node(native_bridge* b, native_node** link)
{
    native_node* n = *link;
    uint64_t key[2];
    *link = n->next;
    xrtMapRemove(&b->node_ids, native_node_key(key, n->widget, n->id));
#if XUI_ENABLE_MENU
    untrack_menu_geometry(n);
#endif
    n->widget = NULL;
    return n;
}

static native_node* provider(native_bridge* b, xui_widget w, uint64_t id, int host)
{
    native_node* n;
    native_node** link = &b->nodes;
    uint64_t key[2];
    xbytesview lookup = native_node_key(key, w, id);
    n = host ? b->host : xrtMapGetPtr(&b->node_ids, lookup);
    if (n) return n;
#if XUI_ENABLE_TREE_VIEW
    int tree_root_index;
    if (!host && id > 1 && xuiInternalTreeViewAccessibleNodeIndex(w, 1, &tree_root_index) == XUI_OK) {
        /* Keep a built-in TreeView's rows contiguous after its cached root.
         * Hit testing can materialize a row before the client walks its parent. */
        native_node* root = provider(b, w, 1, 0);
        if (!root) return NULL;
        link = &root->next;
    }
#endif
    /* Never reuse a runtime id, including after widget address reuse. */
    if (next_serial == LONG_MAX) return NULL;
    n = calloc(1, sizeof(*n)); if (!n) return NULL;
    if (!host && !xrtMapSetPtr(&b->node_ids, lookup, n)) {
        free(n);
        return NULL;
    }
    n->simple.lpVtbl = &simple_vtbl; n->fragment.lpVtbl = &fragment_vtbl;
    n->root.lpVtbl = &root_vtbl; n->value.lpVtbl = &value_vtbl;
    n->invoke.lpVtbl = &invoke_vtbl; n->toggle.lpVtbl = &toggle_vtbl;
    n->range.lpVtbl = &range_vtbl; n->selection_item.lpVtbl = &selection_item_vtbl;
    n->expand.lpVtbl = &expand_vtbl; n->scroll.lpVtbl = &scroll_vtbl;
    n->scroll_item.lpVtbl = &scroll_item_vtbl;
    n->text.lpVtbl = &text_vtbl;
    n->selection.lpVtbl = &selection_vtbl; n->window.lpVtbl = &window_vtbl;
    n->grid.lpVtbl = &grid_vtbl; n->grid_item.lpVtbl = &grid_item_vtbl;
    n->refs = 1; n->bridge = b; InterlockedIncrement(&b->refs);
    n->widget = w; n->id = id; n->host = host; n->index_hint = -1;
    n->serial = InterlockedIncrement(&next_serial);
    n->next = *link; *link = n; return n;
}
static native_node* provider_at(native_bridge* b, xui_widget w, uint64_t id, int index)
{
    native_node* n = provider(b, w, id, 0);
    if (n) n->index_hint = index;
    return n;
}
static native_node* widget_root(native_bridge* b, xui_widget w)
{
    xui_accessible_node_t a = {0}; a.iSize = sizeof(a);
    if (!w || xuiInternalAccessibilityGetMetadata(w, 0, &a) != XUI_OK) return NULL;
    native_node* n = provider_at(b, w, a.iId, 0);
#if XUI_ENABLE_MENU
    if (n) track_menu_geometry(n, &a);
#endif
    return n;
}
static HRESULT fragment_out(native_node* n, IRawElementProviderFragment** out)
{ *out = n ? &n->fragment : NULL; if (n) native_addref(n); return S_OK; }
static BSTR wide(const char* s)
{
    int chars; BSTR result;
    if (!s) s = "";
    chars = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    if (!chars) return NULL;
    result = SysAllocStringLen(NULL, (UINT)(chars - 1));
    if (result) MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, result, chars);
    return result;
}

static HRESULT read_direct_text_value(native_node* node, BSTR* out)
{
    xstrview spans[2];
    if (node->host) return (HRESULT)UIA_E_NOTSUPPORTED;
    int status = xuiInternalAccessibilityBorrowTextValue(node->widget, node->id, spans);
    if (status == XUI_ERROR_UNSUPPORTED) return (HRESULT)UIA_E_NOTSUPPORTED;
    if (status != XUI_OK) return (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;

    /* Preserve the existing C-string Value semantics. CodeEdit's gap is at
     * a UTF-8 scalar boundary, so each span can be converted independently. */
    int bytes[2] = {0}, units[2] = {0};
    for (int i = 0; i < 2; ++i) {
        const char* end = memchr(spans[i].Data, 0, spans[i].Size);
        size_t size = end ? (size_t)(end - spans[i].Data) : spans[i].Size;
        if (size > INT_MAX) return E_OUTOFMEMORY;
        bytes[i] = (int)size;
        if (bytes[i]) {
            units[i] = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, spans[i].Data, bytes[i], NULL, 0);
            if (!units[i]) return HRESULT_FROM_WIN32(GetLastError());
        }
        if (end) break;
    }
    size_t length = (size_t)units[0] + units[1];
    if (length > UINT_MAX / sizeof(WCHAR) - 1) return E_OUTOFMEMORY;
    BSTR value = SysAllocStringLen(NULL, (UINT)length);
    if (!value) return E_OUTOFMEMORY;
    for (int i = 0; i < 2; ++i) {
        if (bytes[i] && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, spans[i].Data, bytes[i],
                value + (i ? units[0] : 0), units[i]) != units[i]) {
            HRESULT hr = HRESULT_FROM_WIN32(GetLastError());
            SysFreeString(value);
            return hr;
        }
    }
    *out = value;
    return S_OK;
}
static int control_type(int role)
{
    switch (role) {
    case XUI_ACCESSIBLE_ROLE_DOCUMENT: return UIA_DocumentControlTypeId;
    case XUI_ACCESSIBLE_ROLE_TEXTBOX: return UIA_EditControlTypeId;
    case XUI_ACCESSIBLE_ROLE_LINK: return UIA_HyperlinkControlTypeId;
    case XUI_ACCESSIBLE_ROLE_IMAGE: return UIA_ImageControlTypeId;
    case XUI_ACCESSIBLE_ROLE_TABLE: return UIA_TableControlTypeId;
    case XUI_ACCESSIBLE_ROLE_CELL: return UIA_DataItemControlTypeId;
    case XUI_ACCESSIBLE_ROLE_CHECKBOX: return UIA_CheckBoxControlTypeId;
    case XUI_ACCESSIBLE_ROLE_SWITCH: return UIA_CheckBoxControlTypeId;
    case XUI_ACCESSIBLE_ROLE_RADIO_BUTTON: return UIA_RadioButtonControlTypeId;
    case XUI_ACCESSIBLE_ROLE_LIST: return UIA_ListControlTypeId;
    case XUI_ACCESSIBLE_ROLE_LIST_ITEM: return UIA_ListItemControlTypeId;
    case XUI_ACCESSIBLE_ROLE_TREE: return UIA_TreeControlTypeId;
    case XUI_ACCESSIBLE_ROLE_TREE_ITEM: return UIA_TreeItemControlTypeId;
    case XUI_ACCESSIBLE_ROLE_MENU: return UIA_MenuControlTypeId;
    case XUI_ACCESSIBLE_ROLE_MENU_ITEM: return UIA_MenuItemControlTypeId;
    case XUI_ACCESSIBLE_ROLE_DIALOG: case XUI_ACCESSIBLE_ROLE_WINDOW: return UIA_WindowControlTypeId;
    case XUI_ACCESSIBLE_ROLE_COMBOBOX: return UIA_ComboBoxControlTypeId;
    case XUI_ACCESSIBLE_ROLE_SLIDER: return UIA_SliderControlTypeId;
    case XUI_ACCESSIBLE_ROLE_SCROLLBAR: return UIA_ScrollBarControlTypeId;
    case XUI_ACCESSIBLE_ROLE_PROGRESS: return UIA_ProgressBarControlTypeId;
    case XUI_ACCESSIBLE_ROLE_TOOLBAR: return UIA_ToolBarControlTypeId;
    case XUI_ACCESSIBLE_ROLE_TAB_LIST: return UIA_TabControlTypeId;
    case XUI_ACCESSIBLE_ROLE_TAB: return UIA_TabItemControlTypeId;
    case XUI_ACCESSIBLE_ROLE_SEPARATOR: return UIA_SeparatorControlTypeId;
    case XUI_ACCESSIBLE_ROLE_TEXT: case XUI_ACCESSIBLE_ROLE_HEADING:
    case XUI_ACCESSIBLE_ROLE_PARAGRAPH: case XUI_ACCESSIBLE_ROLE_CODE_BLOCK: return UIA_TextControlTypeId;
    case XUI_ACCESSIBLE_ROLE_BUTTON: return UIA_ButtonControlTypeId;
    case XUI_ACCESSIBLE_ROLE_EMBEDDED_OBJECT: case XUI_ACCESSIBLE_ROLE_ROOT: return UIA_PaneControlTypeId;
    default: return UIA_GroupControlTypeId;
    }
}
static native_node* focused_node(native_bridge* b, xui_context context)
{
    xui_widget widget = xuiGetFocusWidget(context);
    native_node* result;
    uint64_t focused_id = 0;
    int i, count;
    if (!widget_exposed(widget)) return NULL;
#if XUI_ENABLE_MENU
    xui_widget menu = widget;
#if XUI_ENABLE_MENUBAR
    /* XUI sends keys to the bar while UIA focuses the active drop-down row. */
    xui_widget dropdown = xuiInternalMenuBarWin32OpenMenu(widget, NULL);
    if (widget_exposed(dropdown)) menu = dropdown;
#endif
    uint64_t item_id;
    int item_index;
    if (xuiInternalMenuWin32FocusItem(menu, &item_id, &item_index)) {
        native_node* candidate = provider_at(b, menu, item_id, item_index);
        if (candidate) return candidate;
    }
#endif
    result = widget_root(b, widget);
    if (xuiInternalAccessibilityGetFocusedNode(widget, &focused_id) == XUI_OK && focused_id != 0) {
        native_node* candidate = provider(b, widget, focused_id, 0);
        if (candidate) return candidate;
    }
    count = xuiWidgetGetAccessibleNodeCount(widget);
    for (i = 1; i < count; i++) {
        xui_accessible_node_t node = {0};
        native_node* candidate;
        node.iSize = sizeof(node);
        if (xuiWidgetGetAccessibleNode(widget, i, &node) != XUI_OK) break;
        if (!(node.iState & XUI_ACCESSIBLE_STATE_FOCUSED)) continue;
        candidate = provider_at(b, widget, node.iId, i);
        if (candidate) result = candidate;
    }
    return result;
}
static native_node* keyboard_focus(native_bridge* b, xui_context context)
{
    /* Keep the logical caret for SetFocus/activation. Non-activating hosts
     * can manage virtual focus until their HWND takes keyboard focus. */
    if (b->follows_hwnd_focus && GetFocus() != b->window) return NULL;
    return focused_node(b, context);
}
static int text_pattern_supported(native_node* n)
{
    xui_internal_accessible_text_request request = {0};
    xui_internal_accessible_text_range* range = NULL;
    int result;
    if (n->host || !n->widget) return 0;
    request.kind = XUI_INTERNAL_TEXT_DOCUMENT;
    result = xuiInternalAccessibilityCreateTextRange(n->widget, n->id, &request, &range);
    if (range) range->ops->release(range);
    return result == XUI_OK;
}
static bool selection_container(const native_node* node, int role)
{
#if XUI_ENABLE_CHART
    if (role == XUI_ACCESSIBLE_ROLE_GROUP && !node->host && node->id == 1) {
        uint64_t id;
        int index;
        return xuiInternalChartResolveAccessibleSelection(node->widget, &id, &index) == XUI_OK;
    }
#else
    (void)node;
#endif
    return role == XUI_ACCESSIBLE_ROLE_LIST || role == XUI_ACCESSIBLE_ROLE_TREE ||
        role == XUI_ACCESSIBLE_ROLE_TABLE || role == XUI_ACCESSIBLE_ROLE_TAB_LIST ||
        role == XUI_ACCESSIBLE_ROLE_RADIO_GROUP;
}
static int is_radio_group(xui_widget widget)
{
#if XUI_ENABLE_RADIO_GROUP
    return xuiInternalWidgetMatchType(widget, "radiogroup") != NULL;
#else
    (void)widget;
    return 0;
#endif
}

static bool menu_bar_root(const native_node* node, int role)
{
#if XUI_ENABLE_MENUBAR
    if (!node->host && node->id == 1 && node->widget && role == XUI_ACCESSIBLE_ROLE_MENU) {
        return xuiInternalWidgetMatchType(node->widget, "menubar") != NULL;
    }
#else
    (void)node;
    (void)role;
#endif
    return false;
}
static xui_widget radio_group_parent(native_node* n)
{
    xui_widget parent = n->id == 1 ? xuiWidgetGetParent(n->widget) : NULL;
    return is_radio_group(parent) ? parent : NULL;
}
static xui_widget radio_group_selection(xui_widget group)
{
#if XUI_ENABLE_RADIO_GROUP
    if (group) return xuiRadioGroupGetSelectedWidget(group);
#else
    (void)group;
#endif
    return NULL;
}
#include "xui_native_accessibility_scroll.inl"

static bool clips_descendants(xui_widget widget)
{
    return widget->tLayout.iOverflow == XUI_OVERFLOW_HIDDEN || widget->tLayout.iOverflow == XUI_OVERFLOW_CLIP;
}

static xui_rect_t widget_ancestor_clip(xui_widget widget)
{
    xui_context context = widget->pContext;
    /* Use render ancestry, not the semantic parent or an overlay's logical owner.
     * A provider may deliberately place a node outside its own widget's rect. */
    for (xui_widget parent = widget->pParent; parent; parent = parent->pParent) {
        if (clips_descendants(parent))
            return xuiInternalWidgetVisibleWorldRect(parent, xuiWidgetGetWorldRect(parent));
    }
    return (xui_rect_t){0, 0, context->fViewportWidth, context->fViewportHeight};
}

static xui_rect_t node_world_bounds(xui_widget widget, xui_rect_t bounds)
{
    if (bounds.fW > 0 && bounds.fH > 0) {
        bounds = xuiInternalRectIntersect(bounds, widget_ancestor_clip(widget));
        if (bounds.fW > 0 && bounds.fH > 0) return bounds;
    }
    return (xui_rect_t){0};
}

static int host_offscreen(native_bridge* bridge)
{
    return !IsWindowVisible(bridge->window) || IsIconic(bridge->window);
}

static bool node_offscreen(native_node* node, const xui_accessible_node_t* source)
{
    return host_offscreen(node->bridge) || (source->iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) ||
        (!node->host && node_world_bounds(node->widget, source->tBounds).fW == 0);
}

static int progress_has_text_value(const xui_accessible_node_t* node)
{
    return node->iRole == XUI_ACCESSIBLE_ROLE_PROGRESS && node->sValue && *node->sValue &&
        !(node->iState & XUI_ACCESSIBLE_STATE_PROTECTED);
}
static bool has_text_value(const native_node* node, const xui_accessible_node_t* a)
{
    if (!a->sValue || (a->iState & XUI_ACCESSIBLE_STATE_PROTECTED)) return false;
    if (a->iRole == XUI_ACCESSIBLE_ROLE_TEXTBOX || a->iRole == XUI_ACCESSIBLE_ROLE_CELL) return true;
    if (a->iRole == XUI_ACCESSIBLE_ROLE_COMBOBOX) {
        /* Selection-only combos are readonly without an editor. */
        return !(a->iState & XUI_ACCESSIBLE_STATE_READONLY) ||
            (node->widget && node->index_hint == 0 && node->widget->pEditDelegate);
    }
    return progress_has_text_value(a);
}
static bool default_combo_expansion(const native_node* node, const xui_accessible_node_t* a)
{
#if XUI_ENABLE_COMBOBOX
    xui_widget widget = node->widget;
    if (a->iRole == XUI_ACCESSIBLE_ROLE_COMBOBOX && node->id == 1 && widget &&
        !xuiInternalAccessibilityHasNodeProvider(widget)) {
        return xuiInternalWidgetMatchType(widget, "combobox") != NULL;
    }
#else
    (void)node; (void)a;
#endif
    return false;
}

static enum ExpandCollapseState expand_state_from_flags(uint32_t state)
{
    if (state & XUI_ACCESSIBLE_STATE_EXPANDED) return ExpandCollapseState_Expanded;
    if (state & XUI_ACCESSIBLE_STATE_COLLAPSED) return ExpandCollapseState_Collapsed;
    return ExpandCollapseState_LeafNode;
}

static bool tree_item_has_toggle(const native_node* node, int role)
{
#if XUI_ENABLE_TREE_VIEW
    return role == XUI_ACCESSIBLE_ROLE_TREE_ITEM &&
        (xuiInternalTreeViewAccessibleItemFlags(node->widget, NULL, node->id) &
         XUI_NATIVE_TREE_ITEM_CHECKABLE) != 0;
#else
    (void)node;
    (void)role;
    return false;
#endif
}

static bool check_card_toggle(const native_node* node, const xui_accessible_node_t* a)
{
#if XUI_ENABLE_CHECK_CARD
    xui_widget widget = node->widget;
    if (a->iRole == XUI_ACCESSIBLE_ROLE_CHECKBOX && node->id == 1 && widget &&
        !xuiInternalAccessibilityHasNodeProvider(widget)) {
        return xuiInternalWidgetMatchType(widget, "checkcard") != NULL;
    }
#else
    (void)node; (void)a;
#endif
    return false;
}

static enum ToggleState toggle_state_from_flags(uint32_t state)
{
    if (state & XUI_ACCESSIBLE_STATE_MIXED) return ToggleState_Indeterminate;
    return state & XUI_ACCESSIBLE_STATE_CHECKED ? ToggleState_On : ToggleState_Off;
}

static HRESULT STDMETHODCALLTYPE options(IRawElementProviderSimple* p, enum ProviderOptions* out)
{ (void)p; if (!out) return E_POINTER;
    *out = ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading; return S_OK; }
static HRESULT STDMETHODCALLTYPE patterns(IRawElementProviderSimple* p, PATTERNID id, IUnknown** out)
{
    native_node* n = NODE(IRawElementProviderSimple, simple, p);
    xui_context context; xui_accessible_node_t a; HRESULT hr;
    if (!out) return E_POINTER;
    *out = NULL;
    hr = native_begin_query(n, &context, true); if (FAILED(hr)) return hr;
    if (retired_event_sender(n)) return native_end(context, S_OK);
    hr = read_node_metadata(n, &a);
    if (SUCCEEDED(hr)) {
        if (id == UIA_ValuePatternId && has_text_value(n, &a))
            hr = native_query(n, &IID_IValueProvider, (void**)out);
        else if (id == UIA_InvokePatternId && (a.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE)))
            hr = native_query(n, &IID_IInvokeProvider, (void**)out);
        else if (id == UIA_TogglePatternId && a.iRole != XUI_ACCESSIBLE_ROLE_RADIO_BUTTON &&
            ((a.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_TOGGLE)) ||
             check_card_toggle(n, &a) || tree_item_has_toggle(n, a.iRole)))
            hr = native_query(n, &IID_IToggleProvider, (void**)out);
        else if (id == UIA_RangeValuePatternId && a.tRange.iSize >= sizeof(a.tRange))
            hr = native_query(n, &IID_IRangeValueProvider, (void**)out);
        else if (id == UIA_SelectionItemPatternId &&
            ((a.iState & XUI_ACCESSIBLE_STATE_SELECTABLE) ||
             (a.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_SELECTION))))
            hr = native_query(n, &IID_ISelectionItemProvider, (void**)out);
        else if (id == UIA_ExpandCollapsePatternId &&
            ((a.iActions & (XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_EXPAND) |
                            XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_COLLAPSE))) ||
             a.iRole == XUI_ACCESSIBLE_ROLE_TREE_ITEM || default_combo_expansion(n, &a)))
            hr = native_query(n, &IID_IExpandCollapseProvider, (void**)out);
        else if (id == UIA_ScrollPatternId && scroll_container(n))
            hr = native_query(n, &IID_IScrollProvider, (void**)out);
        else if (id == UIA_ScrollItemPatternId &&
            ((a.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW)) || scroll_parent(n)))
            hr = native_query(n, &IID_IScrollItemProvider, (void**)out);
        else if (id == UIA_TextPatternId && !(a.iState & XUI_ACCESSIBLE_STATE_PROTECTED) &&
            text_pattern_supported(n))
            hr = native_query(n, &IID_ITextProvider, (void**)out);
        else if (id == UIA_SelectionPatternId && selection_container(n, a.iRole))
            hr = native_query(n, &IID_ISelectionProvider, (void**)out);
        else if (id == UIA_WindowPatternId &&
            (a.iRole == XUI_ACCESSIBLE_ROLE_WINDOW || a.iRole == XUI_ACCESSIBLE_ROLE_DIALOG))
            hr = native_query(n, &IID_IWindowProvider, (void**)out);
        else if (id == UIA_GridPatternId && a.iRole == XUI_ACCESSIBLE_ROLE_TABLE)
            hr = native_query(n, &IID_IGridProvider, (void**)out);
        else if (id == UIA_GridItemPatternId && a.iRole == XUI_ACCESSIBLE_ROLE_CELL)
            hr = native_query(n, &IID_IGridItemProvider, (void**)out);
    }
    return native_end(context, hr);
}
static HRESULT STDMETHODCALLTYPE property(IRawElementProviderSimple* p, PROPERTYID id, VARIANT* out)
{
    native_node* n = NODE(IRawElementProviderSimple, simple, p);
    xui_context context; xui_accessible_node_t a; HRESULT hr; const char* text = NULL;
#if XUI_ENABLE_MENUBAR
    char access_key[] = "Alt+ ";
#endif
    if (!out) return E_POINTER;
    VariantInit(out);
    hr = native_begin_query(n, &context, true); if (FAILED(hr)) return hr;
    if (retired_event_sender(n)) {
        const native_event_sender* sender = n->event_sender;
        switch (id) {
        case UIA_ControlTypePropertyId: out->vt = VT_I4; out->lVal = sender->role; break;
        case UIA_NamePropertyId:
            out->vt = VT_BSTR;
            out->bstrVal = SysAllocStringLen(sender->name, SysStringLen(sender->name));
            if (!out->bstrVal) hr = E_OUTOFMEMORY;
            break;
        case UIA_FrameworkIdPropertyId:
            out->vt = VT_BSTR; out->bstrVal = wide("XUI"); if (!out->bstrVal) hr = E_OUTOFMEMORY; break;
        case UIA_IsContentElementPropertyId:
            out->vt = VT_BOOL; out->boolVal = sender->role == UIA_MenuBarControlTypeId ? VARIANT_FALSE : VARIANT_TRUE; break;
        case UIA_IsControlElementPropertyId: case UIA_IsOffscreenPropertyId:
            out->vt = VT_BOOL; out->boolVal = VARIANT_TRUE; break;
        case UIA_IsEnabledPropertyId: case UIA_IsKeyboardFocusablePropertyId: case UIA_HasKeyboardFocusPropertyId:
            out->vt = VT_BOOL; out->boolVal = VARIANT_FALSE; break;
        default: break;
        }
        return native_end(context, hr);
    }
    enum native_node_fields fields = NATIVE_NODE_METADATA;
    switch (id) {
    case UIA_NamePropertyId: fields = NATIVE_NODE_NAME; break;
    case UIA_ControlTypePropertyId:
    case UIA_IsContentElementPropertyId:
    case UIA_IsControlElementPropertyId: fields = NATIVE_NODE_TREE; break;
    default: break;
    }
    hr = read_node_position(n, &a, NULL, fields);
#if XUI_ENABLE_MENU
    if (SUCCEEDED(hr)) track_menu_geometry(n, &a);
#endif
    if (SUCCEEDED(hr)) switch (id) {
    case UIA_ControlTypePropertyId:
        out->vt = VT_I4;
        out->lVal = n->host ? UIA_PaneControlTypeId :
            menu_bar_root(n, a.iRole) ? UIA_MenuBarControlTypeId : control_type(a.iRole);
        break;
    case UIA_NamePropertyId:
        text = a.sName && *a.sName ? a.sName :
            control_type(a.iRole) == UIA_TextControlTypeId ? a.sValue : ""; break;
#if XUI_ENABLE_MENU
    case UIA_AcceleratorKeyPropertyId:
        if (!n->host && a.iRole == XUI_ACCESSIBLE_ROLE_MENU_ITEM)
            text = xuiInternalMenuWin32AcceleratorKey(n->widget, n->id);
        break;
#endif
#if XUI_ENABLE_MENUBAR
    case UIA_AccessKeyPropertyId:
        if (menu_bar_root(n, a.iRole)) text = "ALT";
        else if (!n->host && a.iRole == XUI_ACCESSIBLE_ROLE_MENU_ITEM) {
            int key = xuiInternalMenuBarWin32TitleMnemonic(n->widget, n->id);
            if (key) {
                access_key[4] = (char)key;
                text = access_key;
            }
        }
        break;
#endif
    case UIA_HelpTextPropertyId: text = a.sDescription; break;
    case UIA_FrameworkIdPropertyId: text = "XUI"; break;
    case UIA_IsContentElementPropertyId:
        out->vt = VT_BOOL; out->boolVal = menu_bar_root(n, a.iRole) ? VARIANT_FALSE : VARIANT_TRUE; break;
    case UIA_IsControlElementPropertyId:
        out->vt = VT_BOOL; out->boolVal = VARIANT_TRUE; break;
    case UIA_IsEnabledPropertyId: out->vt = VT_BOOL; out->boolVal = (a.iState & XUI_ACCESSIBLE_STATE_DISABLED) ? VARIANT_FALSE : VARIANT_TRUE; break;
    case UIA_IsOffscreenPropertyId: {
        out->vt = VT_BOOL; out->boolVal = node_offscreen(n, &a) ? VARIANT_TRUE : VARIANT_FALSE; break;
    }
    case UIA_OrientationPropertyId:
        if (a.iRole == XUI_ACCESSIBLE_ROLE_SCROLLBAR) {
            out->vt = VT_I4;
            out->lVal = a.iState & XUI_ACCESSIBLE_STATE_VERTICAL ? OrientationType_Vertical : OrientationType_Horizontal;
        }
        break;
    case UIA_ScrollHorizontallyScrollablePropertyId: case UIA_ScrollVerticallyScrollablePropertyId:
    case UIA_ScrollHorizontalScrollPercentPropertyId: case UIA_ScrollVerticalScrollPercentPropertyId:
    case UIA_ScrollHorizontalViewSizePropertyId: case UIA_ScrollVerticalViewSizePropertyId:
        hr = scroll_property(n, id, out); break;
    case UIA_IsPasswordPropertyId: out->vt = VT_BOOL; out->boolVal = (a.iState & XUI_ACCESSIBLE_STATE_PROTECTED) ? VARIANT_TRUE : VARIANT_FALSE; break;
    case UIA_IsTextPatternAvailablePropertyId:
        out->vt = VT_BOOL;
        out->boolVal = !(a.iState & XUI_ACCESSIBLE_STATE_PROTECTED) &&
            text_pattern_supported(n) ? VARIANT_TRUE : VARIANT_FALSE;
        break;
    case UIA_HasKeyboardFocusPropertyId:
        out->vt = VT_BOOL;
        out->boolVal = keyboard_focus(n->bridge, context) == n ? VARIANT_TRUE : VARIANT_FALSE;
        break;
    case UIA_IsKeyboardFocusablePropertyId:
        out->vt = VT_BOOL;
        out->boolVal = (a.iState & XUI_ACCESSIBLE_STATE_FOCUSABLE) ? VARIANT_TRUE : VARIANT_FALSE;
        break;
    default: break;
    }
    if (SUCCEEDED(hr) && text) { out->vt = VT_BSTR; out->bstrVal = wide(text); if (!out->bstrVal) hr = E_OUTOFMEMORY; }
    return native_end(context, hr);
}
static HRESULT STDMETHODCALLTYPE host_provider(IRawElementProviderSimple* p, IRawElementProviderSimple** out)
{
    native_node* n = NODE(IRawElementProviderSimple, simple, p);
    xui_context context; HRESULT hr;
    if (!out) return E_POINTER;
    *out = NULL;
    hr = native_begin_query(n, &context, true); if (FAILED(hr)) return hr;
    hr = n->host ? uia_host(n->bridge->window, out) : S_OK;
    return native_end(context, hr);
}

#if XUI_ENABLE_MENU
static xui_widget menu_open_branch(xui_widget owner, uint64_t* item_id)
{
#if XUI_ENABLE_MENUBAR
    xui_widget dropdown = xuiInternalMenuBarWin32OpenMenu(owner, item_id);
    if (dropdown) return dropdown;
#endif
    return xuiInternalMenuWin32OpenSubmenu(owner, item_id);
}

#if XUI_ENABLE_COMBOBOX
static xui_widget combo_list(xui_widget owner)
{
    return owner && owner->pFirstOwnedPart && widget_exposed(owner) &&
        !xuiInternalAccessibilityHasNodeProvider(owner) ?
        xuiInternalComboBoxWin32OpenList(owner) : NULL;
}

static xui_widget combo_list_owner(xui_widget list)
{
    if (!list || !list->pInternalOwner) return NULL;
    xui_widget owner = xuiMenuGetOwner(list);
    return owner && list->pInternalOwner == owner && combo_list(owner) == list ? owner : NULL;
}
#endif

static xui_widget promoted_menu(xui_widget popup)
{
    if (!popup || !popup->pInternalOwner) return NULL;
    xui_widget owner = xuiPopupGetOwner(popup);
    if (!widget_exposed(owner)) return NULL;
    xui_widget menu = menu_open_branch(owner, NULL);
#if XUI_ENABLE_COMBOBOX
    if (!menu) menu = combo_list(owner);
#endif
    return menu && menu == popup->pInternalOwner && xuiMenuGetPopupWidget(menu) == popup ? menu : NULL;
}

static xui_widget menu_item_owner(xui_widget menu, uint64_t* item_id)
{
    if (!menu->pFirstOwnedPart) return NULL;
    xui_widget owner = xuiMenuGetOwner(menu);
    return widget_exposed(owner) && menu_open_branch(owner, item_id) == menu ? owner : NULL;
}
#endif

static native_node* widget_edge(native_bridge* bridge, xui_widget widget, int forward)
{
    for (; widget; widget = forward ? xuiWidgetGetNextSibling(widget) : xuiWidgetGetPrevSibling(widget)) {
#if XUI_ENABLE_MENU
        /* Promoted menus and lists are reachable through their semantic owner, not popup chrome. */
        if (xuiWidgetGetParent(widget) == widget->pContext->pOverlayRoot && promoted_menu(widget))
            continue;
#endif
        if (widget_exposed(widget)) {
            native_node* node = widget_root(bridge, widget);
            if (node) return node;
        }
    }
    return NULL;
}

static native_node* widget_sibling(native_bridge* bridge, xui_context context, xui_widget widget, int forward)
{
    xui_widget root = xuiGetRootWidget(context);
    xui_widget overlay = context->pOverlayRoot;
    native_node* sibling;
    /* The render-only overlay container is not a node in the native tree. */
    if (widget == root)
        return forward ? widget_edge(bridge, xuiWidgetGetFirstChild(overlay), 1) : NULL;
    sibling = widget_edge(bridge, forward ? xuiWidgetGetNextSibling(widget) : xuiWidgetGetPrevSibling(widget), forward);
#if XUI_ENABLE_COMBOBOX
    if (!sibling && forward) {
        xui_widget list = combo_list(xuiWidgetGetParent(widget));
        if (list) sibling = widget_root(bridge, list);
    }
#endif
    if (!sibling && !forward && overlay && xuiWidgetGetParent(widget) == overlay && widget_exposed(root))
        sibling = widget_root(bridge, root);
    return sibling;
}

static native_node* parent_node(native_node* n, const xui_accessible_node_t* a, xui_context context)
{
    if (n->index_hint == 0) {
#if XUI_ENABLE_COMBOBOX
        xui_widget combo = combo_list_owner(n->widget);
        if (combo) return widget_root(n->bridge, combo);
#endif
#if XUI_ENABLE_MENU
        uint64_t item_id = 0;
        xui_widget owner = menu_item_owner(n->widget, &item_id);
        if (owner) return provider(n->bridge, owner, item_id, 0);
#endif
        xui_widget parent = xuiWidgetGetParent(n->widget);
        return parent && parent != context->pOverlayRoot ? widget_root(n->bridge, parent) : n->bridge->host;
    }
    return a->iParentId ? provider(n->bridge, n->widget, a->iParentId, 0) : widget_root(n->bridge, n->widget);
}

#if XUI_ENABLE_DOCUMENT_VIEW
static bool indexed_related_provider(native_node* n, int count, enum xui_native_doc_relation relation,
    native_node** out, HRESULT* hr)
{
    int index;
    uint64_t id;
    *hr = S_OK;
    if (!xuiInternalDocumentViewAccessibleRelation(n->widget, n->id, n->index_hint, count, relation, &index, &id)) {
#if XUI_ENABLE_MESSAGE_LIST
        int status = xuiInternalMessageListAccessibleRelation(n->widget, n->id, n->index_hint, relation, &index, &id);
        if (status == XUI_ERROR_UNSUPPORTED) return false;
        if (status != XUI_OK) {
            *hr = status == XUI_ERROR_OUT_OF_MEMORY ? E_OUTOFMEMORY : (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
            return true;
        }
        if (index >= count) {
            *hr = (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
            return true;
        }
#else
        return false;
#endif
    }
    if (index < 0) return true;
    /* The built-in adapter reports the ID and index from the same snapshot. */
    *out = provider_at(n->bridge, n->widget, id, index);
    if (!*out) *hr = E_OUTOFMEMORY;
    return true;
}
#endif

static HRESULT semantic_edge(native_node* parent, int forward, native_node** out)
{
    int count = xuiWidgetGetAccessibleNodeCount(parent->widget);
#if XUI_ENABLE_LIST_VIEW || XUI_ENABLE_INVENTORY_GRID
    /* Built-in rows are leaves. Custom providers may expose nested children. */
    int index;
    if (count > 1 && parent->index_hint > 0 &&
        collection_node_index(parent->widget, parent->id, &index) == XUI_OK && index > 0)
        return S_OK;
#endif
#if XUI_ENABLE_DOCUMENT_VIEW
    HRESULT hr;
    if (indexed_related_provider(parent, count, forward ? XUI_NATIVE_DOC_FIRST_CHILD : XUI_NATIVE_DOC_LAST_CHILD,
        out, &hr)) return hr;
#endif
    for (int i = forward ? 1 : count - 1; i > 0 && i < count; i += forward ? 1 : -1) {
        xui_accessible_node_t child = {.iSize = sizeof(child)};
        if (xuiWidgetGetAccessibleNode(parent->widget, i, &child) != XUI_OK)
            return (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
        if (child.iParentId == parent->id) {
            *out = provider_at(parent->bridge, parent->widget, child.iId, i);
            return *out ? S_OK : E_OUTOFMEMORY;
        }
    }
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE navigate(IRawElementProviderFragment* p, enum NavigateDirection direction, IRawElementProviderFragment** out)
{
    native_node* n = NODE(IRawElementProviderFragment, fragment, p), *result = NULL;
    xui_context context; xui_accessible_node_t a; HRESULT hr;
    int count = 0;
    if (!out) return E_POINTER;
    *out = NULL;
    hr = native_begin_query(n, &context, true); if (FAILED(hr)) return hr;
    if (retired_event_sender(n))
        return native_end(context, fragment_out(direction == NavigateDirection_Parent ? n->bridge->host : NULL, out));
    hr = read_node_position(n, &a, &count, NATIVE_NODE_TREE);
    if (FAILED(hr)) return native_end(context, hr);
    if (n->host) {
        xui_widget root = xuiGetRootWidget(context);
        if (direction == NavigateDirection_FirstChild) {
            if (widget_exposed(root)) result = widget_root(n->bridge, root);
            if (!result) result = widget_edge(n->bridge, xuiWidgetGetFirstChild(context->pOverlayRoot), 1);
        } else if (direction == NavigateDirection_LastChild) {
            result = widget_edge(n->bridge, xuiWidgetGetLastChild(context->pOverlayRoot), 0);
            if (!result && widget_exposed(root)) result = widget_root(n->bridge, root);
        }
    } else if (direction == NavigateDirection_Parent) {
        result = parent_node(n, &a, context);
    } else {
        bool is_root = n->index_hint == 0;
        /* Virtual children and exposed widget children form one ordered sibling list. */
        if (direction == NavigateDirection_FirstChild || direction == NavigateDirection_LastChild) {
            int forward = direction == NavigateDirection_FirstChild;
#if XUI_ENABLE_COMBOBOX
            xui_widget list = is_root ? combo_list(n->widget) : NULL;
            if (!forward && list) result = widget_root(n->bridge, list);
#endif
            if (!result && !forward && is_root)
                result = widget_edge(n->bridge, xuiWidgetGetLastChild(n->widget), 0);
            if (!result) hr = semantic_edge(n, forward, &result);
#if XUI_ENABLE_MENU
            if (SUCCEEDED(hr) && !result && !is_root && a.iRole == XUI_ACCESSIBLE_ROLE_MENU_ITEM) {
                uint64_t item_id = 0;
                xui_widget menu = menu_open_branch(n->widget, &item_id);
                if (n->id == item_id && widget_exposed(menu)) result = widget_root(n->bridge, menu);
            }
#endif
            if (SUCCEEDED(hr) && !result && forward && is_root)
                result = widget_edge(n->bridge, xuiWidgetGetFirstChild(n->widget), 1);
#if XUI_ENABLE_COMBOBOX
            if (SUCCEEDED(hr) && !result && forward && list)
                result = widget_root(n->bridge, list);
#endif
        } else if (is_root) {
            int forward = direction == NavigateDirection_NextSibling;
#if XUI_ENABLE_COMBOBOX
            xui_widget combo = combo_list_owner(n->widget);
            if (combo) return native_end(context, fragment_out(forward ? NULL :
                widget_edge(n->bridge, xuiWidgetGetLastChild(combo), 0), out));
#endif
#if XUI_ENABLE_MENU
            if (menu_item_owner(n->widget, NULL))
                return native_end(context, S_OK);
#endif
            result = widget_sibling(n->bridge, context, n->widget, forward);
            if (!result && !forward) {
                native_node* parent = parent_node(n, &a, context);
                if (parent && !parent->host) hr = semantic_edge(parent, 0, &result);
            }
        } else {
            int step = direction == NavigateDirection_NextSibling ? 1 : -1;
#if XUI_ENABLE_DOCUMENT_VIEW
            if (!indexed_related_provider(n, count, step > 0 ? XUI_NATIVE_DOC_NEXT_SIBLING :
                XUI_NATIVE_DOC_PREVIOUS_SIBLING, &result, &hr))
#endif
            for (int i = n->index_hint + step; i > 0 && i < count; i += step) {
                xui_accessible_node_t child = {.iSize = sizeof(child)};
                if (xuiWidgetGetAccessibleNode(n->widget, i, &child) != XUI_OK) {
                    hr = (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
                    break;
                }
                if (child.iParentId != a.iParentId || child.iId == n->id) continue;
                result = provider_at(n->bridge, n->widget, child.iId, i);
                if (!result) hr = E_OUTOFMEMORY;
                break;
            }
            if (SUCCEEDED(hr) && !result && step > 0) {
                bool at_root;
#if XUI_ENABLE_DOCUMENT_VIEW
                int parent_index;
                if (xuiInternalDocumentViewAccessibleNodeIndex(n->widget, a.iParentId, &parent_index))
                    at_root = parent_index == 0;
                else
#endif
                {
                    xui_accessible_node_t root = {.iSize = sizeof(root)};
                    at_root = xuiWidgetGetAccessibleNode(n->widget, 0, &root) == XUI_OK && a.iParentId == root.iId;
                }
                if (at_root)
                    result = widget_edge(n->bridge, xuiWidgetGetFirstChild(n->widget), 1);
            }
        }
    }
    if (SUCCEEDED(hr)) hr = fragment_out(result, out);
    return native_end(context, hr);
}
static HRESULT STDMETHODCALLTYPE runtime_id(IRawElementProviderFragment* p, SAFEARRAY** out)
{
    native_node* n = NODE(IRawElementProviderFragment, fragment, p);
    LONG values[2] = {UiaAppendRuntimeId, n->serial}; LONG index; xui_context context; HRESULT hr;
    if (!out) return E_POINTER;
    *out = NULL;
    hr = native_begin_query(n, &context, true); if (FAILED(hr)) return hr;
    if (!n->host) {
        *out = SafeArrayCreateVector(VT_I4, 0, 2); if (!*out) hr = E_OUTOFMEMORY;
        else for (index = 0; index < 2; index++) SafeArrayPutElement(*out, &index, &values[index]);
    }
    return native_end(context, hr);
}
static double viewport_scale(int physical, int logical)
{
    return logical > 0 ? physical / (double)logical : 1.0;
}

static HRESULT node_bounds_from_source(native_node* n, const xui_accessible_node_t* source, struct UiaRect* out)
{
    POINT origin = {0};
    if (!n->bridge->context || (!n->host && !xuiInternalWidgetIsValid(n->widget)))
        return (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    if (!ClientToScreen(n->bridge->window, &origin)) return (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    if (n->host) { RECT rect; GetClientRect(n->bridge->window, &rect); *out = (struct UiaRect){origin.x, origin.y, rect.right, rect.bottom}; }
    else {
        xui_size_t viewport = xuiGetViewportSize(n->bridge->context);
        xui_rect_t rect = n->bridge->window_rect;
        xui_rect_t bounds = node_world_bounds(n->widget, source->tBounds);
        double sx = viewport_scale(rect.fW, viewport.iW);
        double sy = viewport_scale(rect.fH, viewport.iH);
        if (!bounds.fW) { *out = (struct UiaRect){0}; return S_OK; }
        *out = (struct UiaRect){origin.x + rect.fX + bounds.fX * sx,
            origin.y + rect.fY + bounds.fY * sy, bounds.fW * sx, bounds.fH * sy};
    }
    return S_OK;
}

#if XUI_ENABLE_MENU
static bool popup_geometry_role(const native_node* node, int role)
{
    if (role == XUI_ACCESSIBLE_ROLE_MENU || role == XUI_ACCESSIBLE_ROLE_MENU_ITEM) return true;
#if XUI_ENABLE_COMBOBOX
    if (role == XUI_ACCESSIBLE_ROLE_LIST || role == XUI_ACCESSIBLE_ROLE_LIST_ITEM)
        return combo_list_owner(node->widget) != NULL;
#else
    (void)node;
#endif
    return false;
}

static void track_menu_geometry(native_node* node, const xui_accessible_node_t* source)
{
    if (node->menu_geometry || node->host || !popup_geometry_role(node, source->iRole) ||
        !widget_exposed(node->widget)) return;
    struct UiaRect bounds;
    if (FAILED(node_bounds_from_source(node, source, &bounds))) return;
    native_menu_geometry* watch = calloc(1, sizeof(*watch));
    if (!watch) return;
    native_bridge* bridge = node->bridge;
    watch->node = node;
    watch->bounds = bounds;
    watch->offscreen = node_offscreen(node, source);
    watch->link = &bridge->menu_geometry;
    watch->next = bridge->menu_geometry;
    if (watch->next) watch->next->link = &watch->next;
    bridge->menu_geometry = node->menu_geometry = watch;
}
#endif

static HRESULT node_bounds(native_node* n, struct UiaRect* out)
{
    xui_accessible_node_t source;
    HRESULT hr = read_node_metadata(n, &source);
    if (FAILED(hr)) return hr;
#if XUI_ENABLE_MENU
    track_menu_geometry(n, &source);
#endif
    return node_bounds_from_source(n, &source, out);
}
static HRESULT STDMETHODCALLTYPE bounds(IRawElementProviderFragment* p, struct UiaRect* out)
{
    native_node* n = NODE(IRawElementProviderFragment, fragment, p); xui_context context; HRESULT hr;
    if (!out) return E_POINTER;
    memset(out, 0, sizeof(*out));
    hr = native_begin_query(n, &context, true); if (FAILED(hr)) return hr;
    if (retired_event_sender(n)) return native_end(context, S_OK);
    return native_end(context, node_bounds(n, out));
}
static HRESULT STDMETHODCALLTYPE embedded(IRawElementProviderFragment* p, SAFEARRAY** out)
{ (void)p; if (!out) return E_POINTER;
    *out = NULL; return S_OK; }
static HRESULT action_result(int result)
{
    if (result == XUI_OK) return S_OK;
    if (result == XUI_ERROR_OUT_OF_MEMORY) return E_OUTOFMEMORY;
    if (result == XUI_ERROR_UNSUPPORTED) return (HRESULT)UIA_E_NOTSUPPORTED;
    if (result == XUI_ERROR_NOT_FOUND) return (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    return E_INVALIDARG;
}
static HRESULT act_on_node(native_node* n, const xui_accessible_node_t* a, int action, const void* data)
{
    if (a->iState & XUI_ACCESSIBLE_STATE_DISABLED) return (HRESULT)UIA_E_ELEMENTNOTENABLED;
    if (action == XUI_ACCESSIBLE_ACTION_SET_VALUE && a->iRole == XUI_ACCESSIBLE_ROLE_PROGRESS)
        return (HRESULT)UIA_E_INVALIDOPERATION;
    return action_result(xuiWidgetPerformAccessibleAction(n->widget, n->id, action, data));
}
static HRESULT act(native_node* n, int action, const void* data)
{
    xui_accessible_node_t a; HRESULT hr = read_node(n, &a);
    return FAILED(hr) ? hr : act_on_node(n, &a, action, data);
}
static HRESULT STDMETHODCALLTYPE set_focus(IRawElementProviderFragment* p)
{
    native_node* n = NODE(IRawElementProviderFragment, fragment, p); xui_context context; HRESULT hr;
    hr = native_begin(n, &context); if (FAILED(hr)) return hr;
    if (n->host) {
        n = focused_node(n->bridge, context);
        if (!n) n = widget_root(n->bridge, xuiGetRootWidget(context));
    }
    hr = n ? act(n, XUI_ACCESSIBLE_ACTION_FOCUS, NULL) : (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    return native_end(context, hr);
}
static HRESULT STDMETHODCALLTYPE fragment_root(IRawElementProviderFragment* p, IRawElementProviderFragmentRoot** out)
{
    native_node* n = NODE(IRawElementProviderFragment, fragment, p); xui_context context; HRESULT hr;
    if (!out) return E_POINTER;
    *out = NULL;
    hr = native_begin_query(n, &context, true); if (FAILED(hr)) return hr;
    *out = &n->bridge->host->root; native_addref(n->bridge->host); return native_end(context, S_OK);
}
static HRESULT STDMETHODCALLTYPE get_focus(IRawElementProviderFragmentRoot* p, IRawElementProviderFragment** out)
{
    native_node* n = NODE(IRawElementProviderFragmentRoot, root, p); xui_context context; HRESULT hr;
    if (!out) return E_POINTER;
    *out = NULL;
    hr = native_begin(n, &context); if (FAILED(hr)) return hr;
    hr = fragment_out(keyboard_focus(n->bridge, context), out);
    return native_end(context, hr);
}

static int contains_point(xui_rect_t bounds, double x, double y)
{
    return x >= bounds.fX && y >= bounds.fY && x < (double)bounds.fX + bounds.fW &&
        y < (double)bounds.fY + bounds.fH;
}

static bool point_implementation_part(xui_widget widget, const xui_accessible_node_t* node, xui_widget owner)
{
    if (node->iRole != XUI_ACCESSIBLE_ROLE_GENERIC || node->iActions ||
        (node->iState & XUI_ACCESSIBLE_STATE_FOCUSABLE) || (node->sName && *node->sName) ||
        (node->sDescription && *node->sDescription) || (node->sValue && *node->sValue) ||
        xuiInternalAccessibilityHasNodeProvider(widget)) return false;
    /* A composite's anonymous layout parts are not better hit targets than
     * its virtual item. Real controls and unrelated siblings still compete. */
    for (xui_widget part = (xui_widget)widget->pInternalOwner; xuiInternalWidgetIsValid(part);
        part = (xui_widget)part->pInternalOwner) {
        if (part == owner) return true;
    }
    return false;
}

static bool point_painted_after(xui_widget widget, size_t depth, xui_widget previous, size_t previous_depth)
{
    if (widget == previous || !xuiInternalWidgetIsValid(previous)) return true;
    xui_widget left = widget, right = previous;
    size_t d = depth, pd = previous_depth;
    while (left && d > pd) { left = left->pParent; --d; }
    while (right && pd > d) { right = right->pParent; --pd; }
    if (left == right && left) return depth > previous_depth;

    /* The divergent siblings, not their descendants, determine which branch
     * is painted above the other. Equal keys preserve sibling insertion order. */
    while (left && right && left->pParent != right->pParent) {
        left = left->pParent;
        right = right->pParent;
    }
    if (!left || !right || left == right) return true;
    if (left->tLayout.iLayer != right->tLayout.iLayer)
        return left->tLayout.iLayer > right->tLayout.iLayer;
    return left->tLayout.iZIndex >= right->tLayout.iZIndex;
}

static HRESULT point_branch(xui_context context, double x, double y, xui_widget* out)
{
    const xui_widget* children;
    int count, status;
    *out = xuiGetRootWidget(context);
    if (!context->pOverlayRoot) return S_OK;
    status = xuiInternalStackingChildren(context->pOverlayRoot, &children, &count);
    if (status != XUI_OK) return action_result(status);
    /* Select the painted overlay before asking providers for semantic nodes. */
    for (int i = count - 1; i >= 0; --i) {
        xui_widget widget = children[i];
        if (!xuiWidgetGetEffectiveVisible(widget)) continue;
        xui_rect_t bounds = xuiInternalWidgetVisibleWorldRect(widget, xuiWidgetGetWorldRect(widget));
        if (contains_point(bounds, x, y)) {
            *out = widget;
            break;
        }
    }
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE from_point(IRawElementProviderFragmentRoot* p, double x, double y, IRawElementProviderFragment** out)
{
    native_node* n = NODE(IRawElementProviderFragmentRoot, root, p), *found = n;
    xui_context context; HRESULT hr; xui_widget branch, w; struct UiaRect rect;
    xui_widget hit = NULL;
    uint64_t hit_id = 0;
    int hit_index = 0;
    size_t depth = 0, hit_depth = 0;
    if (!out) return E_POINTER;
    *out = NULL;
    hr = native_begin(n, &context); if (FAILED(hr)) return hr;
    if (host_offscreen(n->bridge) || FAILED(node_bounds(n, &rect)) ||
        x < rect.left || y < rect.top || x >= rect.left + rect.width || y >= rect.top + rect.height)
        return native_end(context, S_OK);
    xui_size_t viewport = xuiGetViewportSize(context);
    xui_rect_t area = n->bridge->window_rect;
    double sx = viewport_scale(area.fW, viewport.iW);
    double sy = viewport_scale(area.fH, viewport.iH);
    if (sx <= 0.0 || sy <= 0.0) return native_end(context, fragment_out(found, out));
    x = (x - rect.left - area.fX) / sx;
    y = (y - rect.top - area.fY) / sy;
    hr = point_branch(context, x, y, &branch);
    if (FAILED(hr)) return native_end(context, hr);
#if XUI_ENABLE_MENU
    xui_widget menu = promoted_menu(branch);
    if (menu) branch = menu;
#endif
    /* Iterative widget walk: deeply nested documents never consume C stack. */
    w = branch;
    while (w && !xuiInternalContextDestroyPending(context)) {
        int count = 0, point_index = 0;
        if (xuiWidgetGetEffectiveVisible(w)) {
#if XUI_ENABLE_TABLE_VIEW
            int status = xuiInternalTableViewAccessiblePoint(w, x, y, &point_index);
            if (status != XUI_ERROR_UNSUPPORTED) {
                if (status != XUI_OK) point_index = 0;
                count = point_index > 0 ? 2 : 1;
            } else
#endif
                count = xuiWidgetGetAccessibleNodeCount(w);
        }
        int clip_checked = 0;
        for (int ordinal = 0; ordinal < count; ++ordinal) {
            /* A merged body hit owns the point. Try only that cell and its
             * root; logical covered slots remain available through Grid. */
            int i = point_index > 0 ? (ordinal == 0 ? point_index : 0) : ordinal;
            xui_accessible_node_t a = {.iSize = sizeof(a)};
            if (xuiInternalAccessibilityGetMetadata(w, i, &a) != XUI_OK) {
                if (point_index > 0 && ordinal == 0) continue;
                break;
            }
            if (!(a.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) &&
                contains_point(a.tBounds, x, y)) {
                if (!clip_checked && (!contains_point(widget_ancestor_clip(w), x, y) ||
                    !point_painted_after(w, depth, hit, hit_depth))) break;
                clip_checked = 1;
                if (i == 0 && hit_index > 0 && point_implementation_part(w, &a, hit)) continue;
                hit = w;
                hit_id = a.iId;
                hit_index = i;
                hit_depth = depth;
                if (point_index > 0) break;
            }
        }
        xui_widget child = xuiWidgetGetFirstChild(w);
        /* The widget's own virtual nodes may overflow. Only its descendants
         * are constrained by this clip, so prune after checking that widget. */
        if (child && xuiWidgetGetEffectiveVisible(w) && (!clips_descendants(w) ||
            contains_point(xuiInternalWidgetVisibleWorldRect(w, xuiWidgetGetWorldRect(w)), x, y))) {
            w = child;
            ++depth;
        } else {
            while (w && w != branch && !xuiWidgetGetNextSibling(w)) {
                w = xuiWidgetGetParent(w);
                if (depth) --depth;
            }
            w = w && w != branch ? xuiWidgetGetNextSibling(w) : NULL;
        }
    }
    if (xuiInternalContextDestroyPending(context)) return native_end(context, (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
    if (widget_exposed(hit)) {
        found = provider_at(n->bridge, hit, hit_id, hit_index);
        if (!found) return native_end(context, E_OUTOFMEMORY);
    }
    return native_end(context, fragment_out(found, out));
}
static HRESULT STDMETHODCALLTYPE get_value(IValueProvider* p, BSTR* out)
{
    native_node* n = NODE(IValueProvider, value, p); xui_context context; xui_accessible_node_t a; HRESULT hr;
    if (!out) return E_POINTER;
    *out = NULL;
    hr = native_begin(n, &context); if (FAILED(hr)) return hr;
    hr = read_direct_text_value(n, out);
    if (hr != (HRESULT)UIA_E_NOTSUPPORTED) return native_end(context, hr);
    hr = read_node(n, &a);
    if (SUCCEEDED(hr) && (a.iState & XUI_ACCESSIBLE_STATE_PROTECTED)) hr = E_ACCESSDENIED;
    if (SUCCEEDED(hr) && !has_text_value(n, &a)) hr = (HRESULT)UIA_E_NOTSUPPORTED;
    if (SUCCEEDED(hr)) { *out = wide(a.sValue); if (!*out) hr = E_OUTOFMEMORY; }
    return native_end(context, hr);
}
static HRESULT STDMETHODCALLTYPE value_readonly(IValueProvider* p, BOOL* out)
{
    native_node* n = NODE(IValueProvider, value, p); xui_context context; xui_accessible_node_t a; HRESULT hr;
    if (!out) return E_POINTER;
    *out = TRUE;
    hr = native_begin(n, &context); if (FAILED(hr)) return hr;
    hr = read_node_metadata(n, &a);
    if (SUCCEEDED(hr) && !has_text_value(n, &a)) hr = (HRESULT)UIA_E_NOTSUPPORTED;
    if (SUCCEEDED(hr)) *out = a.iRole == XUI_ACCESSIBLE_ROLE_PROGRESS ||
        !(a.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_VALUE));
    return native_end(context, hr);
}
static HRESULT STDMETHODCALLTYPE set_value(IValueProvider* p, LPCWSTR value)
{
    native_node* n = NODE(IValueProvider, value, p); xui_context context; HRESULT hr; char* text; int bytes;
    xui_accessible_node_t a; xui_accessible_value_t data = {0}; if (!value) return E_INVALIDARG;
    hr = native_begin(n, &context); if (FAILED(hr)) return hr;
    hr = read_node_metadata(n, &a);
    if (FAILED(hr)) return native_end(context, hr);
    if (a.iState & XUI_ACCESSIBLE_STATE_PROTECTED) return native_end(context, E_ACCESSDENIED);
    if (!has_text_value(n, &a)) return native_end(context, (HRESULT)UIA_E_NOTSUPPORTED);
    if (a.iState & XUI_ACCESSIBLE_STATE_DISABLED) return native_end(context, (HRESULT)UIA_E_ELEMENTNOTENABLED);
    if (!(a.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_VALUE)))
        return native_end(context, (HRESULT)UIA_E_INVALIDOPERATION);
    bytes = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value, -1, NULL, 0, NULL, NULL);
    if (!bytes) return native_end(context, E_INVALIDARG);
    text = malloc((size_t)bytes); if (!text) return native_end(context, E_OUTOFMEMORY);
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value, -1, text, bytes, NULL, NULL);
    data.iSize = sizeof(data); data.iType = XUI_ACCESSIBLE_VALUE_TEXT; data.sText = text;
    hr = act_on_node(n, &a, XUI_ACCESSIBLE_ACTION_SET_VALUE, &data); free(text); return native_end(context, hr);
}
static bool invoke_source_visible(native_node* n, xui_context context)
{
    return n->bridge->context == context && !xuiInternalContextDestroyPending(context) &&
        widget_exposed(n->widget);
}

static void raise_invoked(native_node* node)
{
    if (SUCCEEDED(uia_event(&node->simple, UIA_Invoke_InvokedEventId))) ++node->invoked_sequence;
}

static HRESULT STDMETHODCALLTYPE invoke_action(IInvokeProvider* p)
{
    native_node* n = NODE(IInvokeProvider, invoke, p); xui_context context; HRESULT hr = native_begin(n, &context);
    if (FAILED(hr)) return hr;
    xui_accessible_node_t node;
    hr = read_node(n, &node);
    if (FAILED(hr)) return native_end(context, hr);
    if (node.iState & XUI_ACCESSIBLE_STATE_DISABLED)
        return native_end(context, (HRESULT)UIA_E_ELEMENTNOTENABLED);
    if (!(node.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE)))
        return native_end(context, (HRESULT)UIA_E_NOTSUPPORTED);

    const uint32_t sequence = n->invoked_sequence;
    native_addref(n);
    hr = act_on_node(n, &node, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL);
    if (hr == S_OK && n->invoked_sequence == sequence && uia_listening && uia_listening() && invoke_source_visible(n, context)) {
        xerror* previous = xrtTakeError();
        /* A callback may hide, retire or replace the sender. Never attribute
         * the invocation to a new element occupying its former position. */
        if (read_node(n, &node) == S_OK && n->invoked_sequence == sequence && invoke_source_visible(n, context))
            raise_invoked(n);
        xrtClearError();
        xrtSetErrorTake(previous);
    }
    native_release(n);
    return native_end(context, hr);
}
static HRESULT STDMETHODCALLTYPE toggle_action(IToggleProvider* p)
{
    native_node* n = NODE(IToggleProvider, toggle, p); xui_context context; HRESULT hr = native_begin(n, &context);
    if (FAILED(hr)) return hr;
    return native_end(context, act(n, XUI_ACCESSIBLE_ACTION_TOGGLE, NULL));
}
static HRESULT STDMETHODCALLTYPE toggle_state(IToggleProvider* p, enum ToggleState* out)
{
    native_node* n = NODE(IToggleProvider, toggle, p); xui_context context; xui_accessible_node_t a; HRESULT hr;
    if (!out) return E_POINTER;
    *out = ToggleState_Off;
    hr = native_begin(n, &context); if (FAILED(hr)) return hr;
    hr = read_node(n, &a);
    if (SUCCEEDED(hr)) *out = toggle_state_from_flags(a.iState);
    return native_end(context, hr);
}
static HRESULT STDMETHODCALLTYPE range_set(IRangeValueProvider* p, double value)
{
    native_node* n = NODE(IRangeValueProvider, range, p); xui_context context; HRESULT hr;
    xui_accessible_value_t data = {0};
    hr = native_begin(n, &context); if (FAILED(hr)) return hr;
    data.iSize = sizeof(data); data.iType = XUI_ACCESSIBLE_VALUE_NUMBER; data.fNumber = value;
    return native_end(context, act(n, XUI_ACCESSIBLE_ACTION_SET_VALUE, &data));
}
static HRESULT range_get(IRangeValueProvider* p, double* out, int field)
{
    native_node* n = NODE(IRangeValueProvider, range, p); xui_context context;
    xui_accessible_node_t a; HRESULT hr;
    if (!out) return E_POINTER;
    *out = 0;
    hr = native_begin(n, &context); if (FAILED(hr)) return hr;
    hr = read_node(n, &a);
    if (SUCCEEDED(hr) && a.tRange.iSize < sizeof(a.tRange)) hr = (HRESULT)UIA_E_NOTSUPPORTED;
    if (SUCCEEDED(hr)) {
        if (field == 0) *out = a.tRange.fValue;
        else if (field == 1) *out = a.tRange.fMax;
        else if (field == 2) *out = a.tRange.fMin;
        else if (field == 3) *out = a.tRange.fPageStep;
        else *out = a.tRange.fStep;
    }
    return native_end(context, hr);
}
static HRESULT STDMETHODCALLTYPE range_value(IRangeValueProvider* p, double* out)
{ return range_get(p, out, 0); }
static HRESULT STDMETHODCALLTYPE range_readonly(IRangeValueProvider* p, BOOL* out)
{
    native_node* n = NODE(IRangeValueProvider, range, p); xui_context context;
    xui_accessible_node_t a; HRESULT hr;
    if (!out) return E_POINTER;
    *out = TRUE;
    hr = native_begin(n, &context); if (FAILED(hr)) return hr;
    hr = read_node(n, &a);
    if (SUCCEEDED(hr)) *out = a.iRole == XUI_ACCESSIBLE_ROLE_PROGRESS ||
        !(a.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_VALUE));
    return native_end(context, hr);
}
static HRESULT STDMETHODCALLTYPE range_max(IRangeValueProvider* p, double* out)
{ return range_get(p, out, 1); }
static HRESULT STDMETHODCALLTYPE range_min(IRangeValueProvider* p, double* out)
{ return range_get(p, out, 2); }
static HRESULT STDMETHODCALLTYPE range_large(IRangeValueProvider* p, double* out)
{ return range_get(p, out, 3); }
static HRESULT STDMETHODCALLTYPE range_small(IRangeValueProvider* p, double* out)
{ return range_get(p, out, 4); }
enum selection_item_operation { ITEM_SELECT, ITEM_ADD, ITEM_REMOVE };
#if XUI_ENABLE_LIST_VIEW || XUI_ENABLE_INVENTORY_GRID
static bool collection_single_selection(native_node* node, uint64_t* id, int* index)
{
    uint64_t next;
    int next_index;
    return collection_next_selection(node->widget, 0, id, index) == XUI_OK && *id &&
        collection_next_selection(node->widget, *index, &next, &next_index) == XUI_OK && !next;
}

static void raise_collection_selection_item(native_node* node, enum selection_item_operation operation)
{
    uint64_t id;
    int index;
    EVENTID event;
    if (!uia_listening || !uia_listening() || !widget_exposed(node->widget)) return;
    if (collection_single_selection(node, &id, &index)) {
        if (operation == ITEM_SELECT && id != node->id) return;
        event = UIA_SelectionItem_ElementSelectedEventId;
    } else {
        if (operation == ITEM_SELECT) return;
        id = node->id;
        if (collection_node_index(node->widget, id, &index) != XUI_OK) return;
        event = operation == ITEM_ADD ? UIA_SelectionItem_ElementAddedToSelectionEventId :
            UIA_SelectionItem_ElementRemovedFromSelectionEventId;
    }
    native_node* item = provider_at(node->bridge, node->widget, id, index);
    if (!item) return;
    native_addref(item);
    (void)uia_event(&item->simple, event);
    native_release(item);
}
#endif
static HRESULT selection_item_action(ISelectionItemProvider* p, enum selection_item_operation operation)
{
    native_node* n = NODE(ISelectionItemProvider, selection_item, p);
    xui_context context;
    xui_accessible_node_t a;
    xui_widget group, selected;
    HRESULT hr;
    hr = native_begin(n, &context); if (FAILED(hr)) return hr;
    hr = read_node(n, &a);
    if (FAILED(hr)) return native_end(context, hr);
    if (a.iState & XUI_ACCESSIBLE_STATE_DISABLED)
        return native_end(context, (HRESULT)UIA_E_ELEMENTNOTENABLED);
#if XUI_ENABLE_MESSAGE_LIST
    if (a.iParentId == 1) {
        int row = xuiInternalMessageListAccessibleRow(n->widget, n->id);
        if (row >= 0) {
            int current = xuiMessageListGetSelected(n->widget);
            if (!(a.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_SELECTION)) ||
                (operation == ITEM_ADD && current >= 0 && current != row))
                return native_end(context, (HRESULT)UIA_E_INVALIDOPERATION);
            if (operation == ITEM_REMOVE) {
                if (current != row) return native_end(context, S_OK);
                row = -1;
            }
            return native_end(context, action_result(xuiMessageListSetSelected(n->widget, row)));
        }
    }
#endif
    if (a.iRole != XUI_ACCESSIBLE_ROLE_RADIO_BUTTON) {
        if (operation != ITEM_SELECT) {
            if (a.iState & XUI_ACCESSIBLE_STATE_READONLY)
                return native_end(context, (HRESULT)UIA_E_INVALIDOPERATION);
            int status = XUI_ERROR_UNSUPPORTED;
#if XUI_ENABLE_LIST_VIEW || XUI_ENABLE_INVENTORY_GRID
            bool changed = false;
#endif
#if XUI_ENABLE_LIST_VIEW
            status = xuiInternalListViewModifyAccessibleSelection(n->widget, n->id, operation == ITEM_ADD, &changed);
#endif
#if XUI_ENABLE_INVENTORY_GRID
            if (status == XUI_ERROR_UNSUPPORTED)
                status = xuiInternalInventoryGridModifyAccessibleSelection(n->widget, n->id, operation == ITEM_ADD, &changed);
#endif
#if XUI_ENABLE_LIST_VIEW || XUI_ENABLE_INVENTORY_GRID
            if (status == XUI_OK && changed) raise_collection_selection_item(n, operation);
#endif
#if XUI_ENABLE_ICON_PICKER
            if (status == XUI_ERROR_UNSUPPORTED)
                status = xuiInternalIconPickerModifyAccessibleSelection(n->widget, n->id, operation == ITEM_ADD);
#endif
#if XUI_ENABLE_CASCADER
            if (status == XUI_ERROR_UNSUPPORTED)
                status = xuiInternalCascaderModifyAccessibleSelection(n->widget, n->id, operation == ITEM_ADD);
#endif
#if XUI_ENABLE_TREE_VIEW
            if (status == XUI_ERROR_UNSUPPORTED)
                status = xuiInternalTreeViewModifyAccessibleSelection(n->widget, n->id, operation == ITEM_ADD);
#endif
#if XUI_ENABLE_CHART
            if (status == XUI_ERROR_UNSUPPORTED)
                status = xuiInternalChartModifyAccessibleSelection(n->widget, n->id, operation == ITEM_ADD);
#endif
#if XUI_ENABLE_COMBOBOX
            if (status == XUI_ERROR_UNSUPPORTED)
                status = xuiInternalMenuWin32ModifyComboSelection(n->widget, n->id, operation == ITEM_ADD);
#endif
            return native_end(context, status == XUI_ERROR_UNSUPPORTED || status == XUI_ERROR_INVALID_STATE ?
                (HRESULT)UIA_E_INVALIDOPERATION : action_result(status));
        }
#if XUI_ENABLE_LIST_VIEW || XUI_ENABLE_INVENTORY_GRID
        uint64_t before;
        int position;
        bool collection_event = uia_listening && uia_listening() &&
            collection_node_index(n->widget, n->id, &position) == XUI_OK &&
            !(collection_single_selection(n, &before, &position) && before == n->id);
#endif
        hr = action_result(xuiWidgetPerformAccessibleAction(n->widget, n->id, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL));
#if XUI_ENABLE_LIST_VIEW || XUI_ENABLE_INVENTORY_GRID
        if (SUCCEEDED(hr) && collection_event) raise_collection_selection_item(n, operation);
#endif
        return native_end(context, hr);
    }
    if (a.iState & XUI_ACCESSIBLE_STATE_READONLY)
        return native_end(context, (HRESULT)UIA_E_INVALIDOPERATION);
    if (operation == ITEM_REMOVE ? !(a.iState & XUI_ACCESSIBLE_STATE_SELECTED) :
        (a.iState & XUI_ACCESSIBLE_STATE_SELECTED))
        return native_end(context, S_OK);
    if (!(a.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_SELECTION)))
        return native_end(context, (HRESULT)UIA_E_INVALIDOPERATION);
    group = operation == ITEM_SELECT ? NULL : radio_group_parent(n);
    selected = radio_group_selection(group);
    if (operation == ITEM_REMOVE) {
        /* A real RadioGroup can be cleared; a standalone radio cannot be toggled off. */
        hr = (HRESULT)UIA_E_INVALIDOPERATION;
#if XUI_ENABLE_RADIO_GROUP
        if (group && selected == n->widget)
            hr = action_result(xuiRadioGroupSetSelectedWidget(group, NULL));
#endif
    } else if (operation == ITEM_ADD && selected && selected != n->widget) {
        hr = (HRESULT)UIA_E_INVALIDOPERATION;
    } else {
        hr = action_result(xuiWidgetPerformAccessibleAction(n->widget, n->id,
            XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL));
    }
    return native_end(context, hr);
}
static HRESULT STDMETHODCALLTYPE selection_item_select(ISelectionItemProvider* p)
{ return selection_item_action(p, ITEM_SELECT); }
static HRESULT STDMETHODCALLTYPE selection_item_add(ISelectionItemProvider* p)
{ return selection_item_action(p, ITEM_ADD); }
static HRESULT STDMETHODCALLTYPE selection_item_remove(ISelectionItemProvider* p)
{ return selection_item_action(p, ITEM_REMOVE); }
static HRESULT STDMETHODCALLTYPE selection_item_selected(ISelectionItemProvider* p, BOOL* out)
{
    native_node* n = NODE(ISelectionItemProvider, selection_item, p); xui_context context;
    xui_accessible_node_t a; HRESULT hr;
    if (!out) return E_POINTER;
    *out = FALSE;
    hr = native_begin(n, &context); if (FAILED(hr)) return hr;
    hr = read_node(n, &a);
    if (SUCCEEDED(hr)) {
#if XUI_ENABLE_MESSAGE_LIST
        int row = a.iParentId == 1 ? xuiInternalMessageListAccessibleRow(n->widget, n->id) : -1;
        if (row >= 0) *out = xuiMessageListGetSelected(n->widget) == row;
        else
#endif
            *out = (a.iState & XUI_ACCESSIBLE_STATE_SELECTED) ? TRUE : FALSE;
    }
    return native_end(context, hr);
}
static bool tree_item_selection_root(xui_widget widget, int role, uint64_t* id)
{
    xui_accessible_node_t root = {.iSize = sizeof(root)};
    if (role != XUI_ACCESSIBLE_ROLE_TREE_ITEM || xuiWidgetGetAccessibleNode(widget, 0, &root) != XUI_OK ||
        root.iRole != XUI_ACCESSIBLE_ROLE_TREE) return false;
    *id = root.iId;
    return true;
}

/* Row fragments can separate a cell from its nearest logical table. */
static HRESULT cell_table_owner(xui_widget widget, uint64_t parent_id, int count,
    int child_index, uint64_t* id, int* index)
{
    for (int depth = 0; depth < count; ++depth) {
        xui_accessible_node_t parent = {.iSize = sizeof(parent)};
        int hint = child_index - 1;
        if (parent_id) {
            HRESULT hr = read_widget_node(widget, parent_id, &hint, &parent, NULL, NATIVE_NODE_TREE);
            if (FAILED(hr)) return hr;
        } else {
            if (child_index <= 0) return S_FALSE;
            /* As in fragment navigation, omitted parents attach to the widget root. */
            hint = 0;
            if (xuiInternalAccessibilityGetMetadata(widget, hint, &parent) != XUI_OK)
                return (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
        }
        if (parent.iRole == XUI_ACCESSIBLE_ROLE_TABLE) {
            *id = parent.iId;
            if (index) *index = hint;
            return S_OK;
        }
        parent_id = parent.iParentId;
        child_index = hint;
    }
    return parent_id || child_index > 0 ? (HRESULT)UIA_E_ELEMENTNOTAVAILABLE : S_FALSE;
}

static HRESULT STDMETHODCALLTYPE selection_item_container(ISelectionItemProvider* p,
    IRawElementProviderSimple** out)
{
    native_node* n = NODE(ISelectionItemProvider, selection_item, p); xui_context context;
    xui_accessible_node_t a; native_node* parent = NULL; HRESULT hr;
    uint64_t tree_root;
    if (!out) return E_POINTER;
    *out = NULL;
    hr = native_begin(n, &context); if (FAILED(hr)) return hr;
    hr = read_node(n, &a);
    if (SUCCEEDED(hr)) {
        if (a.iRole == XUI_ACCESSIBLE_ROLE_RADIO_BUTTON) {
            xui_widget group = radio_group_parent(n);
            xui_accessible_node_t container = {0};
            container.iSize = sizeof(container);
            if (group && xuiWidgetGetAccessibleNode(group, 0, &container) == XUI_OK &&
                container.iRole == XUI_ACCESSIBLE_ROLE_RADIO_GROUP) {
                parent = provider(n->bridge, group, container.iId, 0);
                if (!parent) hr = E_OUTOFMEMORY;
            }
        } else if (tree_item_selection_root(n->widget, a.iRole, &tree_root)) {
            /* A folder is the fragment parent, but the tree owns selection. */
            parent = provider_at(n->bridge, n->widget, tree_root, 0);
            if (!parent) hr = E_OUTOFMEMORY;
        } else if (a.iRole == XUI_ACCESSIBLE_ROLE_CELL &&
                xuiInternalAccessibilityHasNodeProvider(n->widget)) {
            uint64_t id;
            int index;
            hr = cell_table_owner(n->widget, a.iParentId, xuiWidgetGetAccessibleNodeCount(n->widget),
                n->index_hint, &id, &index);
            if (hr == S_OK) {
                parent = provider_at(n->bridge, n->widget, id, index);
                if (!parent) hr = E_OUTOFMEMORY;
            } else if (hr == S_FALSE) {
                hr = S_OK;
                parent = parent_node(n, &a, context);
            }
        } else parent = parent_node(n, &a, context);
        if (parent) { *out = &parent->simple; native_addref(parent); }
    }
    return native_end(context, hr);
}
static HRESULT expand_or_collapse(IExpandCollapseProvider* p, int action)
{
    native_node* n = NODE(IExpandCollapseProvider, expand, p); xui_context context; HRESULT hr;
    xui_accessible_node_t a;
    hr = native_begin(n, &context); if (FAILED(hr)) return hr;
    hr = read_node(n, &a);
    if (SUCCEEDED(hr)) {
        if (a.iState & XUI_ACCESSIBLE_STATE_DISABLED) hr = (HRESULT)UIA_E_ELEMENTNOTENABLED;
        else if (a.iRole == XUI_ACCESSIBLE_ROLE_TREE_ITEM && expand_state_from_flags(a.iState) == ExpandCollapseState_LeafNode)
            hr = (HRESULT)UIA_E_INVALIDOPERATION;
        else hr = act_on_node(n, &a, action, NULL);
    }
    return native_end(context, hr);
}
static HRESULT STDMETHODCALLTYPE expand_action(IExpandCollapseProvider* p)
{ return expand_or_collapse(p, XUI_ACCESSIBLE_ACTION_EXPAND); }
static HRESULT STDMETHODCALLTYPE collapse_action(IExpandCollapseProvider* p)
{ return expand_or_collapse(p, XUI_ACCESSIBLE_ACTION_COLLAPSE); }
static HRESULT STDMETHODCALLTYPE expand_state(IExpandCollapseProvider* p, enum ExpandCollapseState* out)
{
    native_node* n = NODE(IExpandCollapseProvider, expand, p); xui_context context;
    xui_accessible_node_t a; HRESULT hr;
    if (!out) return E_POINTER;
    *out = ExpandCollapseState_LeafNode;
    hr = native_begin(n, &context); if (FAILED(hr)) return hr;
    hr = read_node(n, &a);
    if (SUCCEEDED(hr)) *out = expand_state_from_flags(a.iState);
    return native_end(context, hr);
}
static HRESULT STDMETHODCALLTYPE scroll_item_action(IScrollItemProvider* p)
{
    native_node* n = NODE(IScrollItemProvider, scroll_item, p); xui_context context; xui_accessible_node_t a;
    HRESULT hr;
    hr = native_begin(n, &context); if (FAILED(hr)) return hr;
    hr = read_node(n, &a);
    if (SUCCEEDED(hr)) {
        if (a.iState & XUI_ACCESSIBLE_STATE_DISABLED) hr = (HRESULT)UIA_E_ELEMENTNOTENABLED;
        else if (a.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW))
            hr = action_result(xuiWidgetPerformAccessibleAction(n->widget, n->id, XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW, NULL));
        else hr = scroll_reveal(n);
    }
    return native_end(context, hr);
}
static unsigned native_window_state(native_node* node)
{
#if XUI_ENABLE_WINDOW
    if (node->id == 1 && node->widget && !xuiInternalAccessibilityHasNodeProvider(node->widget))
        return xuiInternalWindowAccessibilityState(node->widget);
#else
    (void)node;
#endif
    return 0;
}

static enum WindowVisualState native_window_visual(unsigned state)
{
    return (state & XUI_NATIVE_WINDOW_MAXIMIZED) ? WindowVisualState_Maximized : WindowVisualState_Normal;
}

#include "xui_native_accessibility_patterns.inl"
#include "xui_native_accessibility_text.inl"
static IRawElementProviderSimpleVtbl simple_vtbl = {simple_query, simple_addref, simple_release, options, patterns, property, host_provider};
static IRawElementProviderFragmentVtbl fragment_vtbl = {fragment_query, fragment_addref, fragment_release, navigate, runtime_id, bounds, embedded, set_focus, fragment_root};
static IRawElementProviderFragmentRootVtbl root_vtbl = {root_query, root_addref, root_release, from_point, get_focus};
static IValueProviderVtbl value_vtbl = {value_query, value_addref, value_release, set_value, get_value, value_readonly};
static IInvokeProviderVtbl invoke_vtbl = {invoke_query, invoke_addref, invoke_release, invoke_action};
static IToggleProviderVtbl toggle_vtbl = {toggle_query, toggle_addref, toggle_release, toggle_action, toggle_state};
static IRangeValueProviderVtbl range_vtbl = {range_query, range_addref, range_release,
    range_set, range_value, range_readonly, range_max, range_min, range_large, range_small};
static ISelectionItemProviderVtbl selection_item_vtbl = {selection_item_query,
    selection_item_addref, selection_item_release, selection_item_select,
    selection_item_add, selection_item_remove, selection_item_selected, selection_item_container};
static IExpandCollapseProviderVtbl expand_vtbl = {expand_query, expand_addref, expand_release,
    expand_action, collapse_action, expand_state};
static IScrollItemProviderVtbl scroll_item_vtbl = {scroll_item_query, scroll_item_addref,
    scroll_item_release, scroll_item_action};
static ITextProviderVtbl text_vtbl = {text_query, text_addref, text_release,
    text_get_selection, text_get_visible_ranges, text_range_from_child,
    text_range_from_point, text_document_range, text_supported_selection};
static ISelectionProviderVtbl selection_vtbl = {selection_query, selection_addref,
    selection_release, selection_get, selection_multiple, selection_required};
static IWindowProviderVtbl window_vtbl = {window_query, window_addref, window_release,
    window_visual_set, window_close, window_wait, window_can_maximize,
    window_can_minimize, window_modal, window_visual, window_interaction,
    window_topmost};
static IGridProviderVtbl grid_vtbl = {grid_query, grid_addref, grid_release,
    grid_get_item, grid_row_count, grid_column_count};
static IGridItemProviderVtbl grid_item_vtbl = {grid_item_query, grid_item_addref,
    grid_item_release, grid_item_row, grid_item_column, grid_item_row_span,
    grid_item_column_span, grid_item_containing_grid};

enum { EVENT_SENDER_HOLD_MS = 500, EVENT_SENDER_HOLD_LIMIT = 64 };
static void disconnect_node(native_node* n)
{
    free_event_sender(n->event_sender);
    n->event_sender = NULL;
    uia_disconnect(&n->simple);
    native_release(n);
}

static void disconnect_nodes(native_node* nodes)
{
    /* Disconnect can reenter COM. Only iterate detached, still-owned nodes. */
    while (nodes) {
        native_node* n = nodes;
        nodes = n->next;
        disconnect_node(n);
    }
}

#if XUI_ENABLE_TREE_VIEW
static void drain_retired_tree_items(native_bridge* b)
{
    native_node* item = b->retired_tree_items;
    if (!item) return;
    /* Detach the whole batch before making calls that may reenter COM. */
    b->retired_tree_items = NULL;
    --pending_tree_retire_bridges;
    while (item) {
        native_node* next = item->next;
        XUI_NATIVE_ACCESSIBILITY_TREE_CACHE_TEST_COUNT(disconnected, 1);
        disconnect_node(item);
        item = next;
    }
}

void xuiInternalNativeAccessibilityFlushRetiredTreeItems(xui_context context)
{
    if (!pending_tree_retire_bridges) return;
    for (native_bridge* b = bridges; b; b = b->next) if (b->context == context) {
        if (b->retired_tree_items) {
            xerror* saved = xrtTakeError();
            drain_retired_tree_items(b);
            xrtClearError();
            xrtSetErrorTake(saved);
        }
        return;
    }
}
#endif

static void expire_event_senders(native_bridge* b, bool all)
{
    native_node* expired = NULL;
    ULONGLONG now = GetTickCount64();
    for (native_node** link = &b->retired_events; *link;) {
        native_node* n = *link;
        if (!all && n->event_sender->expires > now) { link = &n->next; continue; }
        *link = n->next;
        n->next = expired;
        expired = n;
        --b->retired_event_count;
    }
    if (!b->retired_events && b->retired_event_timer) {
        KillTimer(b->window, b->retired_event_timer);
        b->retired_event_timer = 0;
    }
    disconnect_nodes(expired);
}

static bool hold_event_sender(native_node* n)
{
    native_bridge* b = n->bridge;
    if (!n->event_sender || b->retired_event_count >= EVENT_SENDER_HOLD_LIMIT) return false;
    ULONGLONG now = GetTickCount64();
    if (n->event_sender->expires && n->event_sender->expires <= now) return false;
    if (!b->retired_event_timer) {
        b->retired_event_timer = SetTimer(b->window, (UINT_PTR)b, EVENT_SENDER_HOLD_MS, NULL);
        if (!b->retired_event_timer) return false;
    }
    /* UIA requests event cache properties asynchronously. Only the snapshot
     * survives retirement; this node has no widget, patterns or tree entry. */
    if (!n->event_sender->expires) n->event_sender->expires = now + EVENT_SENDER_HOLD_MS;
    n->next = b->retired_events;
    b->retired_events = n;
    ++b->retired_event_count;
    return true;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
{
    native_bridge* b = (native_bridge*)data; (void)id;
#if XUI_ENABLE_MENU
    if (b->menu_geometry && (message == WM_WINDOWPOSCHANGED || message == WM_SHOWWINDOW || message == WM_SIZE))
        b->menu_geometry_dirty = true;
#endif
    if (message == WM_SETFOCUS || message == WM_KILLFOCUS) {
        b->follows_hwnd_focus = true;
        /* Resolve the current widget at the update barrier, never inside
         * SetFocus. A click can still move focus during this input batch. */
        if (message == WM_SETFOCUS && !b->restore_focus_pending) {
            b->restore_focus_pending = true;
            ++pending_window_changes;
        }
    }
    /* UIA also maps MSAA event object IDs back to the originating provider.
     * Forward both parameters unchanged, not just UiaRootObjectId requests. */
    if (message == WM_GETOBJECT && b->context) {
        LRESULT result = uia_return(window, wp, lp, &b->host->simple);
        /* Leave application-defined object IDs to the original window. */
        if (result) return result;
    }
    if (message == WM_TIMER && b->retired_event_timer && wp == b->retired_event_timer) {
        expire_event_senders(b, false);
        return 0;
    }
    if (message == WM_NCDESTROY && b->context) xuiInternalNativeAccessibilityDetach(b->context);
    return subclass_default(window, message, wp, lp);
}
XUI_API int xuiInternalNativeAccessibilityBind(xui_context context, void* native, xui_rect_t rect)
{
    return xuiInternalNativeAccessibilityBindHost(context, native, rect, false);
}
int xuiInternalNativeAccessibilityBindHost(xui_context context, void* native, xui_rect_t rect, bool follows_hwnd_focus)
{
    native_bridge* b; HRESULT hr; HWND window = (HWND)native;
    if (!xuiInternalContextIsValid(context) || !window || !IsWindow(window) ||
        GetWindowThreadProcessId(window, NULL) != GetCurrentThreadId()) return XUI_ERROR_INVALID_ARGUMENT;
    if (owner_thread && owner_thread != GetCurrentThreadId()) return XUI_ERROR_UNSUPPORTED;
    for (b = bridges; b; b = b->next) if (b->context == context && b->window == window) {
        if (follows_hwnd_focus) b->follows_hwnd_focus = true;
#if XUI_ENABLE_MENU
        if (b->menu_geometry && (b->window_rect.fX != rect.fX || b->window_rect.fY != rect.fY ||
            b->window_rect.fW != rect.fW || b->window_rect.fH != rect.fH)) b->menu_geometry_dirty = true;
#endif
        b->window_rect = rect;
        return XUI_OK;
    }
    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (FAILED(hr)) return XUI_ERROR_UNSUPPORTED;
    if (!uia_return) {
        HMODULE uia = LoadLibraryW(L"UIAutomationCore.dll"), common = LoadLibraryW(L"comctl32.dll");
        if (!uia || !common) { CoUninitialize(); return XUI_ERROR_UNSUPPORTED; }
#define LOAD(module, target, name) do { FARPROC address = GetProcAddress(module, name); \
        _Static_assert(sizeof(address) == sizeof(target), "Windows function pointer size"); \
        memcpy(&target, &address, sizeof(target)); } while (0)
        LOAD(uia, uia_return, "UiaReturnRawElementProvider"); LOAD(uia, uia_host, "UiaHostProviderFromHwnd");
        LOAD(uia, uia_event, "UiaRaiseAutomationEvent");
        LOAD(uia, uia_notification, "UiaRaiseNotificationEvent");
        LOAD(uia, uia_property, "UiaRaiseAutomationPropertyChangedEvent");
        LOAD(uia, uia_structure, "UiaRaiseStructureChangedEvent");
        LOAD(uia, uia_disconnect, "UiaDisconnectProvider"); LOAD(uia, uia_listening, "UiaClientsAreListening");
        LOAD(uia, uia_not_supported, "UiaGetReservedNotSupportedValue");
        LOAD(common, subclass_set, "SetWindowSubclass"); LOAD(common, subclass_remove, "RemoveWindowSubclass");
        LOAD(common, subclass_default, "DefSubclassProc");
#undef LOAD
    }
    if (!uia_return || !uia_host || !uia_event || !uia_property || !uia_structure || !uia_disconnect ||
        !uia_listening || !uia_not_supported || !subclass_set || !subclass_remove || !subclass_default) { CoUninitialize(); return XUI_ERROR_UNSUPPORTED; }
    /* A single XGE HWND presents one active context. Switching invalidates the
     * old providers before installing the successor, without touching callbacks. */
    for (b = bridges; b;) { native_bridge* next = b->next;
        if (b->window == window || b->context == context) xuiInternalNativeAccessibilityDetach(b->context);
        b = next;
    }
    b = calloc(1, sizeof(*b)); if (!b) { CoUninitialize(); return XUI_ERROR_OUT_OF_MEMORY; }
    if (!xrtMapInit(&b->node_ids, sizeof(native_node*))) {
        free(b); CoUninitialize(); return XUI_ERROR_OUT_OF_MEMORY;
    }
    b->refs = 1; b->thread = GetCurrentThreadId(); b->window = window; b->context = context; b->window_rect = rect;
    b->follows_hwnd_focus = follows_hwnd_focus || GetFocus() == window;
    b->host = provider(b, NULL, 0, 1);
    if (!b->host || !subclass_set(window, window_proc, (UINT_PTR)b, (DWORD_PTR)b)) {
        if (b->host) native_release(b->host);
        xrtMapUnit(&b->node_ids);
        bridge_release(b); CoUninitialize(); return XUI_ERROR_OUT_OF_MEMORY;
    }
    thread_has_bridge = true; owner_thread = b->thread; b->next = bridges; bridges = b;
    /* XGE can show and focus the HWND before its first XUI frame. Let an
     * already listening reader discover the newly installed fragment root.
     * Only announce on attachment, never on per-frame viewport updates. */
    if (GetFocus() == window && !host_offscreen(b) && uia_listening())
        NotifyWinEvent(EVENT_OBJECT_FOCUS, window, OBJID_CLIENT, CHILDID_SELF);
    return XUI_OK;
}
XUI_API void xuiInternalNativeAccessibilityDetach(xui_context context)
{
    native_bridge** link = &bridges;
    while (*link) {
        native_bridge* b = *link; native_node* n;
        if (b->context != context) { link = &b->next; continue; }
        *link = b->next;
        if (b->overlay_structure_pending) --pending_window_changes;
        if (b->restore_focus_pending) --pending_window_changes;
        subclass_remove(b->window, window_proc, (UINT_PTR)b);
        b->context = NULL; uia_return(b->window, 0, 0, NULL);
        expire_event_senders(b, true);
#if XUI_ENABLE_TREE_VIEW
        drain_retired_tree_items(b);
#endif
        n = b->nodes; b->nodes = b->host = NULL;
        xrtMapUnit(&b->node_ids);
        while (n) {
            native_node* next = n->next;
#if XUI_ENABLE_MENU
            untrack_menu_geometry(n);
#endif
            n->widget = NULL;
            uia_disconnect(&n->simple);
            native_release(n);
            n = next;
        }
        CoUninitialize(); bridge_release(b);
        if (!bridges) { owner_thread = 0; thread_has_bridge = false; }
        break;
    }
}
static void retire_widget_nodes(xui_widget widget, uint64_t first, uint64_t last)
{
    native_node* retired = NULL;
    for (native_bridge* b = bridges; b; b = b->next) {
        native_node** link = &b->nodes;
        while (*link) {
            native_node* n = *link;
            if (n->widget == widget && n->virtual_selection) {
                uint64_t selected = n->virtual_selection->current ? n->virtual_selection->current : n->virtual_selection->before;
                if (selected >= first && selected <= last) {
                    free(n->virtual_selection);
                    n->virtual_selection = NULL;
                }
            }
            if (!n->host && n->widget == widget && n->id >= first && n->id <= last) {
                n = unlink_cached_node(b, link);
                if (!hold_event_sender(n)) {
                    n->next = retired;
                    retired = n;
                }
            } else link = &n->next;
        }
    }
    disconnect_nodes(retired);
}
XUI_API void xuiInternalNativeAccessibilityResetWidget(xui_widget widget)
{
    retire_widget_nodes(widget, 0, UINT64_MAX);
}
void xuiInternalNativeAccessibilityRetireVirtualNodes(xui_widget widget, uint64_t first, uint64_t last)
{
    if (thread_has_bridge && widget && first <= last)
        retire_widget_nodes(widget, first, last);
}
void xuiInternalNativeAccessibilityTrackRadioSelection(xui_widget widget, int was_checked)
{
    native_bridge* b;
    if (!uia_listening || !uia_listening() || xuiInternalAccessibilityHasNodeProvider(widget)) return;
    for (b = bridges; b; b = b->next) if (b->context == widget->pContext) {
        native_node* node = provider(b, widget, 1, 0);
        if (node) node->radio_selection_before = was_checked ? 2 : 1;
        return;
    }
}
static bool can_track_before(xui_widget widget, int type)
{
    const uint32_t bit = 1u << (type - 1);
    xui_context context = widget->pContext;
    return thread_has_bridge && !(widget->iActiveAccessibilityEvents & bit) &&
        !(context->bAccessibilityFlushing && widget->iAccessibilitySeenEpoch == context->iAccessibilityFlushEpoch &&
          (widget->iAccessibilitySeenEvents & bit)) && xuiWidgetIsAttachedToContext(widget);
}

static bool should_track_value_before(xui_widget widget)
{
    const uint32_t bit = 1u << (XUI_ACCESSIBLE_EVENT_VALUE_CHANGED - 1);
    return !(widget->iPendingAccessibilityEvents & bit) &&
        can_track_before(widget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
}

static native_node* track_root(xui_widget widget, int type)
{
    if (!can_track_before(widget, type)) return NULL;
    for (native_bridge* b = bridges; b; b = b->next) if (b->context == widget->pContext)
        return uia_listening && uia_listening() ? provider(b, widget, 1, 0) : NULL;
    return NULL;
}

static native_node* track_default_root(xui_widget widget, int type)
{
    return xuiInternalAccessibilityHasNodeProvider(widget) ? NULL : track_root(widget, type);
}

void xuiInternalNativeAccessibilityTrackToggleState(xui_widget widget, uint32_t previous_state)
{
    native_node* node = track_default_root(widget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
    if (node && !node->toggle_state_before)
        node->toggle_state_before = 1 + toggle_state_from_flags(previous_state);
}

#if XUI_ENABLE_COMBOBOX
void xuiInternalNativeAccessibilityTrackComboExpansion(xui_widget widget, bool was_open)
{
    native_node* node = track_default_root(widget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
    if (node && !node->combo_expansion_before)
        node->combo_expansion_before = 1 + (was_open ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed);
}
#endif

void xuiInternalNativeAccessibilityTrackVirtualSelectionWithRemoval(xui_widget widget, uint64_t before,
    int before_index, uint64_t current, int index)
{
    const uint32_t bit = 1u << (XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED - 1);
    const bool can_start = can_track_before(widget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
    if (!can_start && (!thread_has_bridge || (widget->iActiveAccessibilityEvents & bit) ||
        !xuiWidgetIsAttachedToContext(widget))) return;
    for (native_bridge* b = bridges; b; b = b->next) if (b->context == widget->pContext) {
        if (!uia_listening || !uia_listening()) return;
        uint64_t key[2];
        /* An earlier event in the same drain can change the final selection
         * after its event was reserved. Update only a still-pending snapshot. */
        native_node* node = can_start ? provider(b, widget, 1, 0) :
            xrtMapGetPtr(&b->node_ids, native_node_key(key, widget, 1));
        if (!node) return;
        if (node->virtual_selection) {
            node->virtual_selection->current = current;
            node->virtual_selection->index = index;
        } else if (can_start && before != current) {
            native_virtual_selection* change = malloc(sizeof(*change));
            if (change) {
                *change = (native_virtual_selection){before, current, before_index, index};
                node->virtual_selection = change;
            }
        }
        return;
    }
}

void xuiInternalNativeAccessibilityTrackVirtualSelection(xui_widget widget, uint64_t before, uint64_t current,
    int index)
{
    xuiInternalNativeAccessibilityTrackVirtualSelectionWithRemoval(widget, before, -1, current, index);
}

static void track_range_properties(native_node* node, double min, double max,
    double small_change, double large_change)
{
    if (node && !node->range_properties_before) {
        native_range_properties* before = malloc(sizeof(*before));
        if (before) {
            *before = (native_range_properties){min, max, small_change, large_change};
            node->range_properties_before = before;
        }
    }
}

void xuiInternalNativeAccessibilityTrackRangeProperties(xui_widget widget, double min, double max,
    double small_change, double large_change)
{
    track_range_properties(track_default_root(widget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED),
        min, max, small_change, large_change);
}

void xuiInternalNativeAccessibilityTrackPublishedRange(xui_widget widget, const xui_accessible_range_t* before,
    bool value_changed, bool bounds_changed)
{
    if (value_changed && should_track_value_before(widget)) {
        native_node* node = track_root(widget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
        if (node && !node->value_before.tracked)
            node->value_before = (native_dual_value){.number = before->fValue, .tracked = true, .has_range = true};
    }
    if (bounds_changed)
        track_range_properties(track_root(widget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED),
            before->fMin, before->fMax, before->fStep, before->fPageStep);
}

void xuiInternalNativeAccessibilityTrackValueReadonly(xui_widget widget, bool was_readonly)
{
    native_node* node = track_default_root(widget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
    if (node && !node->readonly_before) node->readonly_before = was_readonly ? 2 : 1;
}

void xuiInternalNativeAccessibilityTrackPassword(xui_widget widget, bool was_password)
{
    native_node* node = track_default_root(widget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
    if (node && !node->password_before) node->password_before = was_password ? 2 : 1;
}

void xuiInternalNativeAccessibilityTrackDualValue(xui_widget widget, const char* text,
    bool has_range, double number)
{
    xui_context context = widget->pContext;
    if (!should_track_value_before(widget) || xuiInternalAccessibilityHasNodeProvider(widget)) return;
    for (native_bridge* b = bridges; b; b = b->next) if (b->context == context) {
        if (uia_listening && uia_listening()) {
            native_node* node = provider(b, widget, 1, 0);
            if (node && !node->value_before.tracked) {
                node->value_before = (native_dual_value){
                    text ? wide(text) : NULL, number, true, text != NULL, has_range};
            }
        }
        return;
    }
}
void xuiInternalNativeAccessibilityTrackRangeSliderValues(xui_widget widget, float start, float end)
{
    xui_context context = widget->pContext;
    if (!should_track_value_before(widget)) return;
    for (native_bridge* b = bridges; b; b = b->next) if (b->context == context) {
        if (uia_listening && uia_listening()) {
            native_node* node = provider(b, widget, XUI_RANGE_SLIDER_ACCESSIBLE_ROOT_ID, 0);
            if (node) node->range_slider_before = (native_range_slider_values){
                {start, end}, widget->iAccessibleProviderGeneration, true};
        }
        return;
    }
}
void xuiInternalNativeAccessibilityTrackWindowState(xui_widget widget, unsigned before)
{
    const uint32_t bit = 1u << (XUI_ACCESSIBLE_EVENT_STATE_CHANGED - 1);
    xui_context context = widget->pContext;
    if (!thread_has_bridge || !uia_listening || !uia_listening() ||
        (widget->iActiveAccessibilityEvents & bit) ||
        (context->bAccessibilityFlushing && widget->iAccessibilitySeenEpoch == context->iAccessibilityFlushEpoch &&
         (widget->iAccessibilitySeenEvents & bit)) ||
        !xuiWidgetIsAttachedToContext(widget) || xuiInternalAccessibilityHasNodeProvider(widget)) return;
    for (native_bridge* b = bridges; b; b = b->next) if (b->context == context) {
        native_node* node = provider(b, widget, 1, 0);
        if (node && !node->window_state_before) node->window_state_before = before;
        return;
    }
}
bool xuiInternalNativeAccessibilityListening(xui_context context)
{
    if (!thread_has_bridge) return false;
    for (native_bridge* b = bridges; b; b = b->next)
        if (b->context == context) return uia_listening && uia_listening();
    return false;
}

static BSTR notification_text(const char* title, const char* body)
{
    if (!title || !*title) return body && *body ? wide(body) : NULL;
    if (!body || !*body) return wide(title);
    int title_len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, title, -1, NULL, 0);
    int body_len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, body, -1, NULL, 0);
    if (!title_len || !body_len || title_len > INT_MAX - body_len) return NULL;
    BSTR text = SysAllocStringLen(NULL, (UINT)(title_len + body_len - 1));
    if (!text) return NULL;
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, title, -1, text, title_len) ||
        !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, body, -1, text + title_len, body_len)) {
        SysFreeString(text);
        return NULL;
    }
    text[title_len - 1] = L'\n';
    return text;
}

void xuiInternalNativeAccessibilityAnnounce(xui_widget widget, const char* title, const char* body, bool most_recent)
{
    if (!thread_has_bridge || !uia_notification || !widget_exposed(widget) || !uia_listening()) return;
    xui_context context = xuiWidgetGetContext(widget);
    for (native_bridge* b = bridges; b; b = b->next) {
        if (b->context != context) continue;
        BSTR text = notification_text(title, body);
        if (!text) return;
        BSTR activity = SysAllocString(most_recent ? L"XUI.Status" : L"XUI.Notification");
        if (activity) {
            xui_accessible_node_t root = {.iSize = sizeof(root)};
            xerror* previous = xrtTakeError();
            InterlockedIncrement(&b->refs);
            /* The widget, not the HWND host, is the notification source. */
            if (xuiWidgetGetAccessibleNode(widget, 0, &root) == XUI_OK &&
                b->context == context && !xuiInternalContextDestroyPending(context) && widget_exposed(widget)) {
                native_node* node = provider_at(b, widget, root.iId, 0);
                if (node) {
                    native_addref(node);
                    (void)uia_notification(&node->simple, NotificationKind_Other,
                        most_recent ? NotificationProcessing_MostRecent : NotificationProcessing_All, text, activity);
                    native_release(node);
                }
            }
            bridge_release(b);
            xrtClearError();
            xrtSetErrorTake(previous);
        }
        SysFreeString(activity);
        SysFreeString(text);
        return;
    }
}

void xuiInternalNativeAccessibilityQueueOverlayChange(xui_context context)
{
    if (!thread_has_bridge) return;
    for (native_bridge* b = bridges; b; b = b->next) if (b->context == context) {
        if (!b->overlay_structure_pending) {
            b->overlay_structure_pending = true;
            ++pending_window_changes;
        }
        return;
    }
}

void xuiInternalNativeAccessibilityFlushWindowChanges(xui_context context)
{
    if (!pending_window_changes) return;
    for (native_bridge* b = bridges; b; b = b->next) if (b->context == context) {
        if (!b->overlay_structure_pending && !b->restore_focus_pending) return;
        native_node* host = b->host;
        native_addref(host);
        if (b->overlay_structure_pending) {
            b->overlay_structure_pending = false;
            --pending_window_changes;
            if (uia_listening())
                (void)uia_structure(&host->simple, StructureChangeType_ChildrenInvalidated, NULL, 0);
        }
        if (b->context && b->restore_focus_pending) {
            b->restore_focus_pending = false;
            --pending_window_changes;
            if (uia_listening() && !host_offscreen(b)) {
                native_node* node = keyboard_focus(b, context);
                if (node) {
                    native_addref(node);
                    (void)uia_event(&node->simple, UIA_AutomationFocusChangedEventId);
                    native_release(node);
                }
            }
        }
        native_release(host);
        return;
    }
}

static native_node* event_node(native_bridge* bridge, xui_widget widget,
    const xui_accessibility_event_t* event)
{
    int i, count;
    if (event->iType == XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED) {
        xui_context context = bridge->context;
        /* Blur and edit-host propagation are for XUI observers. Only the
         * current focus widget owns the queued native focus event. */
        if (context->bAccessibilityFlushing && widget != xuiGetFocusWidget(context)) return NULL;
        return keyboard_focus(bridge, context);
    }
    if (widget == bridge->context->pOverlayRoot ||
        (event->iType == XUI_ACCESSIBLE_EVENT_TREE_CHANGED && !widget_exposed(widget))) return NULL;
    if (event->iNodeId <= 1) return widget_root(bridge, widget);
    count = xuiWidgetGetAccessibleNodeCount(widget);
    for (i = 0; i < count; i++) {
        xui_accessible_node_t node = {0}; node.iSize = sizeof(node);
        if (xuiWidgetGetAccessibleNode(widget, i, &node) != XUI_OK) break;
        if (node.iId == event->iNodeId) return provider_at(bridge, widget, node.iId, i);
    }
    return NULL;
}
static void raise_property(native_node* node, PROPERTYID property_id, VARIANT* value)
{
    VARIANT old_value;
    VariantInit(&old_value);
    (void)uia_property(&node->simple, property_id, old_value, *value);
}
static void raise_text_property(native_node* node, PROPERTYID property_id, const char* text)
{
    VARIANT value;
    VariantInit(&value); value.vt = VT_BSTR; value.bstrVal = wide(text);
    if (value.bstrVal) raise_property(node, property_id, &value);
    VariantClear(&value);
}
static void raise_int_property(native_node* node, PROPERTYID property_id, LONG value_number)
{
    VARIANT value;
    VariantInit(&value); value.vt = VT_I4; value.lVal = value_number;
    raise_property(node, property_id, &value);
}
static void raise_bool_property(native_node* node, PROPERTYID property_id, int value_number)
{
    VARIANT value;
    VariantInit(&value); value.vt = VT_BOOL;
    value.boolVal = value_number ? VARIANT_TRUE : VARIANT_FALSE;
    raise_property(node, property_id, &value);
}
static void raise_double_property(native_node* node, PROPERTYID property_id, double value_number)
{
    VARIANT value;
    VariantInit(&value); value.vt = VT_R8; value.dblVal = value_number;
    raise_property(node, property_id, &value);
}

static void raise_pattern_availability(native_node* node, PROPERTYID property_id, bool available)
{
    VARIANT before, after;
    VariantInit(&before);
    VariantInit(&after);
    before.vt = after.vt = VT_BOOL;
    before.boolVal = available ? VARIANT_FALSE : VARIANT_TRUE;
    after.boolVal = available ? VARIANT_TRUE : VARIANT_FALSE;
    (void)uia_property(&node->simple, property_id, before, after);
}

static bool native_event_target_alive(native_node* node)
{
    return node->bridge->context && node->widget && xuiInternalWidgetIsValid(node->widget);
}

static void raise_virtual_selection(native_node* container, native_virtual_selection change)
{
    xui_accessible_node_t a;
    uint64_t tree_root;
    const bool selected = change.current != 0;
    uint64_t id = selected ? change.current : change.before;
    int index = selected ? change.index : change.before_index;
    if (!id || (!selected && index < 0) || change.current == change.before ||
        !native_event_target_alive(container)) return;
    if (FAILED(read_widget_node(container->widget, id, &index, &a, NULL, NATIVE_NODE_FULL)) ||
        (a.iParentId != container->id &&
         (!tree_item_selection_root(container->widget, a.iRole, &tree_root) || tree_root != container->id)) ||
        (a.iState & XUI_ACCESSIBLE_STATE_SELECTED) !=
            (selected ? XUI_ACCESSIBLE_STATE_SELECTED : 0u) ||
        !native_event_target_alive(container)) return;
    native_node* item = provider_at(container->bridge, container->widget, id, index);
    if (!item) return;
    native_addref(item);
    (void)uia_event(&item->simple, selected ? UIA_SelectionItem_ElementSelectedEventId :
        UIA_SelectionItem_ElementRemovedFromSelectionEventId);
    native_release(item);
}

static void raise_range_properties(native_node* node, const xui_accessible_node_t* a,
    const native_range_properties* before)
{
    static const PROPERTYID ids[] = {UIA_RangeValueMinimumPropertyId, UIA_RangeValueMaximumPropertyId,
        UIA_RangeValueSmallChangePropertyId, UIA_RangeValueLargeChangePropertyId};
    const double old_values[] = {before->min, before->max, before->small_change, before->large_change};
    const double new_values[] = {a->tRange.fMin, a->tRange.fMax, a->tRange.fStep, a->tRange.fPageStep};
    if (a->tRange.iSize < sizeof(a->tRange)) return;
    for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]) && native_event_target_alive(node); ++i) {
        if (old_values[i] == new_values[i]) continue;
        VARIANT previous = {.vt = VT_R8}, current = {.vt = VT_R8};
        previous.dblVal = old_values[i];
        current.dblVal = new_values[i];
        (void)uia_property(&node->simple, ids[i], previous, current);
    }
}

static void raise_value_readonly(native_node* node, const xui_accessible_node_t* a, int before)
{
    const bool readonly = !(a->iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_VALUE));
    if (!before || readonly == (before == 2) || !native_event_target_alive(node)) return;
    VARIANT previous = {.vt = VT_BOOL}, current = {.vt = VT_BOOL};
    previous.boolVal = readonly ? VARIANT_FALSE : VARIANT_TRUE;
    current.boolVal = readonly ? VARIANT_TRUE : VARIANT_FALSE;
    if (a->iRole != XUI_ACCESSIBLE_ROLE_PROGRESS && has_text_value(node, a))
        (void)uia_property(&node->simple, UIA_ValueIsReadOnlyPropertyId, previous, current);
    if (a->tRange.iSize >= sizeof(a->tRange) && native_event_target_alive(node))
        (void)uia_property(&node->simple, UIA_RangeValueIsReadOnlyPropertyId, previous, current);
}

static void raise_range_slider_values(native_node* root, const native_range_slider_values* before)
{
    static const uint64_t ids[] = {XUI_RANGE_SLIDER_ACCESSIBLE_START_ID, XUI_RANGE_SLIDER_ACCESSIBLE_END_ID};
    for (int i = 0; i < 2; ++i) {
        xui_accessible_node_t element = {.iSize = sizeof(element)};
        if (!native_event_target_alive(root) || root->widget->iAccessibleProviderGeneration != before->generation) return;
        if (xuiWidgetGetAccessibleNode(root->widget, i + 1, &element) != XUI_OK ||
            element.iId != ids[i] || element.tRange.iSize < sizeof(element.tRange) ||
            element.tRange.fValue == before->values[i]) continue;
        if (!native_event_target_alive(root)) return;
        native_node* thumb = provider(root->bridge, root->widget, ids[i], 0);
        if (!thumb) continue;
        VARIANT old_value = {.vt = VT_R8}, new_value = {.vt = VT_R8};
        old_value.dblVal = before->values[i];
        new_value.dblVal = element.tRange.fValue;
        native_addref(thumb);
        (void)uia_property(&thumb->simple, UIA_RangeValueValuePropertyId, old_value, new_value);
        native_release(thumb);
    }
}

static bool raise_dual_value(native_node* node, const xui_accessible_node_t* accessible,
    const native_dual_value* before, bool has_text)
{
    bool has_range = accessible->tRange.iSize >= sizeof(accessible->tRange);
    /* Copy the borrowed text before raising any event that can invalidate it. */
    BSTR text = has_text ? wide(accessible->sValue) : NULL;
    bool text_changed = text && (!before->text || SysStringLen(text) != SysStringLen(before->text) ||
        wcscmp(text, before->text) != 0);

    if (before->tracked && has_text != before->has_text)
        raise_pattern_availability(node, UIA_IsValuePatternAvailablePropertyId, has_text);
    if (text_changed && native_event_target_alive(node)) {
        VARIANT old_value, new_value;
        VariantInit(&old_value);
        VariantInit(&new_value);
        if (before->text) { old_value.vt = VT_BSTR; old_value.bstrVal = before->text; }
        new_value.vt = VT_BSTR; new_value.bstrVal = text;
        (void)uia_property(&node->simple, UIA_ValueValuePropertyId, old_value, new_value);
    }
    SysFreeString(text);
    if (before->tracked && has_range != before->has_range && native_event_target_alive(node))
        raise_pattern_availability(node, UIA_IsRangeValuePatternAvailablePropertyId, has_range);
    if (has_range && native_event_target_alive(node) &&
        (!before->tracked || !before->has_range || accessible->tRange.fValue != before->number)) {
        VARIANT old_value, new_value;
        VariantInit(&old_value);
        VariantInit(&new_value);
        if (before->has_range) { old_value.vt = VT_R8; old_value.dblVal = before->number; }
        new_value.vt = VT_R8; new_value.dblVal = accessible->tRange.fValue;
        (void)uia_property(&node->simple, UIA_RangeValueValuePropertyId, old_value, new_value);
    }
    return text_changed;
}

static void raise_radio_selection(native_node* node, uint32_t state, int before)
{
    VARIANT old_value, new_value;
    int selected = (state & XUI_ACCESSIBLE_STATE_SELECTED) != 0;
    if (!before || selected == (before == 2)) return;
    VariantInit(&old_value); VariantInit(&new_value);
    old_value.vt = new_value.vt = VT_BOOL;
    old_value.boolVal = selected ? VARIANT_FALSE : VARIANT_TRUE;
    new_value.boolVal = selected ? VARIANT_TRUE : VARIANT_FALSE;
    (void)uia_property(&node->simple, UIA_SelectionItemIsSelectedPropertyId, old_value, new_value);
    if (!node->widget || !xuiInternalWidgetIsValid(node->widget)) return;
    if (selected)
        (void)uia_event(&node->simple, UIA_SelectionItem_ElementSelectedEventId);
    else if (!radio_group_selection(radio_group_parent(node)))
        (void)uia_event(&node->simple, UIA_SelectionItem_ElementRemovedFromSelectionEventId);
}
static void raise_window_state(native_node* node, unsigned before, int can_collapse)
{
    const unsigned after = native_window_state(node);
    const unsigned changed = before ^ after;
    if (!before || !after) return;
    if (changed & XUI_NATIVE_WINDOW_MAXIMIZED) {
        VARIANT old_value = {.vt = VT_I4}, new_value = {.vt = VT_I4};
        old_value.lVal = native_window_visual(before);
        new_value.lVal = native_window_visual(after);
        (void)uia_property(&node->simple, UIA_WindowWindowVisualStatePropertyId, old_value, new_value);
    }
    if (can_collapse && (changed & XUI_NATIVE_WINDOW_COLLAPSED) && native_event_target_alive(node)) {
        VARIANT old_value = {.vt = VT_I4}, new_value = {.vt = VT_I4};
        old_value.lVal = (before & XUI_NATIVE_WINDOW_COLLAPSED) ? ExpandCollapseState_Collapsed : ExpandCollapseState_Expanded;
        new_value.lVal = (after & XUI_NATIVE_WINDOW_COLLAPSED) ? ExpandCollapseState_Collapsed : ExpandCollapseState_Expanded;
        (void)uia_property(&node->simple, UIA_ExpandCollapseExpandCollapseStatePropertyId, old_value, new_value);
    }
    const unsigned flags[] = {XUI_NATIVE_WINDOW_CAN_MAXIMIZE, XUI_NATIVE_WINDOW_TOPMOST};
    const PROPERTYID properties[] = {UIA_WindowCanMaximizePropertyId, UIA_WindowIsTopmostPropertyId};
    for (size_t i = 0; i < sizeof(flags) / sizeof(flags[0]) && native_event_target_alive(node); ++i) {
        if (changed & flags[i]) {
            VARIANT old_value = {.vt = VT_BOOL}, new_value = {.vt = VT_BOOL};
            old_value.boolVal = (before & flags[i]) ? VARIANT_TRUE : VARIANT_FALSE;
            new_value.boolVal = (after & flags[i]) ? VARIANT_TRUE : VARIANT_FALSE;
            (void)uia_property(&node->simple, properties[i], old_value, new_value);
        }
    }
}
static void raise_semantic_event(native_node* node, const xui_accessibility_event_t* event)
{
    xui_accessible_node_t accessible = {0};
    native_dual_value value_before = {0};
    native_range_properties* range_properties_before = NULL;
    unsigned window_before = 0;
    int readonly_before = 0, toggle_before = 0, password_before = 0;
#if XUI_ENABLE_COMBOBOX
    int combo_before = 0;
#endif
    int default_radio;
    HRESULT hr;
    if (event->iType == XUI_ACCESSIBLE_EVENT_TREE_CHANGED) {
        (void)uia_structure(&node->simple, StructureChangeType_ChildrenInvalidated, NULL, 0);
        return;
    }
    if (event->iType == XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED) {
        if (node->bridge->restore_focus_pending) {
            node->bridge->restore_focus_pending = false;
            --pending_window_changes;
        }
        (void)uia_event(&node->simple, UIA_AutomationFocusChangedEventId);
        return;
    }
    if (event->iType == XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED) {
        (void)uia_event(&node->simple, UIA_LayoutInvalidatedEventId);
        return;
    }
    if (event->iType == XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED) {
        native_virtual_selection change = {0};
        if (node->virtual_selection) {
            change = *node->virtual_selection;
            free(node->virtual_selection);
            node->virtual_selection = NULL;
        }
        (void)uia_event(&node->simple, UIA_Selection_InvalidatedEventId);
        raise_virtual_selection(node, change);
        if (native_event_target_alive(node) && SUCCEEDED(read_node_metadata(node, &accessible)) &&
            (accessible.iRole == XUI_ACCESSIBLE_ROLE_TEXTBOX ||
             accessible.iRole == XUI_ACCESSIBLE_ROLE_DOCUMENT) &&
            !(accessible.iState & XUI_ACCESSIBLE_STATE_PROTECTED) && text_pattern_supported(node) &&
            native_event_target_alive(node))
            (void)uia_event(&node->simple, UIA_Text_TextSelectionChangedEventId);
        return;
    }
    if (event->iType == XUI_ACCESSIBLE_EVENT_VALUE_CHANGED) {
        value_before = node->value_before;
        node->value_before = (native_dual_value){0};
        BSTR text = NULL;
        hr = read_direct_text_value(node, &text);
        if (hr != (HRESULT)UIA_E_NOTSUPPORTED) {
            if (SUCCEEDED(hr) && native_event_target_alive(node)) {
                VARIANT value = {.vt = VT_BSTR, .bstrVal = text};
                raise_property(node, UIA_ValueValuePropertyId, &value);
            }
            SysFreeString(text);
            SysFreeString(value_before.text);
            if (native_event_target_alive(node)) (void)uia_event(&node->simple, UIA_Text_TextChangedEventId);
            return;
        }
    }
    if (event->iType == XUI_ACCESSIBLE_EVENT_NODE_CHANGED) {
        range_properties_before = node->range_properties_before;
        node->range_properties_before = NULL;
        password_before = node->password_before;
        node->password_before = 0;
    }
    if (event->iType == XUI_ACCESSIBLE_EVENT_STATE_CHANGED) {
        window_before = node->window_state_before;
        node->window_state_before = 0;
        readonly_before = node->readonly_before;
        node->readonly_before = 0;
        toggle_before = node->toggle_state_before;
        node->toggle_state_before = 0;
#if XUI_ENABLE_COMBOBOX
        combo_before = node->combo_expansion_before;
        node->combo_expansion_before = 0;
#endif
    }
    accessible.iSize = sizeof(accessible);
    hr = event->iType == XUI_ACCESSIBLE_EVENT_VALUE_CHANGED ? read_node(node, &accessible) :
        read_node_metadata(node, &accessible);
    if (FAILED(hr)) {
        free(range_properties_before);
        SysFreeString(value_before.text);
        return;
    }
    default_radio = accessible.iRole == XUI_ACCESSIBLE_ROLE_RADIO_BUTTON &&
        node->widget && !xuiInternalAccessibilityHasNodeProvider(node->widget);
    if (event->iType == XUI_ACCESSIBLE_EVENT_NODE_CHANGED) {
        const bool password = (accessible.iState & XUI_ACCESSIBLE_STATE_PROTECTED) != 0;
        raise_text_property(node, UIA_NamePropertyId, accessible.sName);
        if (node->bridge->context)
            raise_text_property(node, UIA_HelpTextPropertyId, accessible.sDescription);
        if (range_properties_before) raise_range_properties(node, &accessible, range_properties_before);
        if (password_before && password != (password_before == 2) && native_event_target_alive(node)) {
            VARIANT previous = {.vt = VT_BOOL}, current = {.vt = VT_BOOL};
            previous.boolVal = password ? VARIANT_FALSE : VARIANT_TRUE;
            current.boolVal = password ? VARIANT_TRUE : VARIANT_FALSE;
            (void)uia_property(&node->simple, UIA_IsPasswordPropertyId, previous, current);
            if (native_event_target_alive(node) && (password || text_pattern_supported(node)))
                (void)uia_property(&node->simple, UIA_IsTextPatternAvailablePropertyId, current, previous);
        }
    } else if (event->iType == XUI_ACCESSIBLE_EVENT_VALUE_CHANGED) {
        int selection_before = node->radio_selection_before;
        bool text_changed = true;
        node->radio_selection_before = 0;
        if (default_radio)
            raise_radio_selection(node, accessible.iState, selection_before);
        else if (accessible.iRole == XUI_ACCESSIBLE_ROLE_PROGRESS)
            (void)raise_dual_value(node, &accessible, &value_before, progress_has_text_value(&accessible));
        else if ((accessible.iRole == XUI_ACCESSIBLE_ROLE_TEXTBOX &&
                  accessible.tRange.iSize >= sizeof(accessible.tRange)) ||
                 (accessible.iRole == XUI_ACCESSIBLE_ROLE_COMBOBOX && value_before.tracked))
            text_changed = raise_dual_value(node, &accessible, &value_before, has_text_value(node, &accessible));
        else if (accessible.tRange.iSize >= sizeof(accessible.tRange)) {
            if (value_before.tracked) (void)raise_dual_value(node, &accessible, &value_before, false);
            else raise_double_property(node, UIA_RangeValueValuePropertyId, accessible.tRange.fValue);
        }
        else if (!(accessible.iState & XUI_ACCESSIBLE_STATE_PROTECTED) &&
                 (accessible.iRole != XUI_ACCESSIBLE_ROLE_TABLE || accessible.sValue))
            raise_text_property(node, UIA_ValueValuePropertyId, accessible.sValue);
        if (text_changed && !(accessible.iState & XUI_ACCESSIBLE_STATE_PROTECTED) &&
            native_event_target_alive(node) &&
            (accessible.iRole == XUI_ACCESSIBLE_ROLE_TEXTBOX ||
             accessible.iRole == XUI_ACCESSIBLE_ROLE_DOCUMENT))
            (void)uia_event(&node->simple, UIA_Text_TextChangedEventId);
    } else if (event->iType == XUI_ACCESSIBLE_EVENT_STATE_CHANGED) {
        const int has_expand = (accessible.iActions & (XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_EXPAND) |
                                                        XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_COLLAPSE))) != 0;
        const int default_window = accessible.iRole == XUI_ACCESSIBLE_ROLE_WINDOW && native_window_state(node) != 0;
        raise_bool_property(node, UIA_IsEnabledPropertyId,
            !(accessible.iState & XUI_ACCESSIBLE_STATE_DISABLED));
        raise_value_readonly(node, &accessible, readonly_before);
        if (window_before && native_event_target_alive(node)) raise_window_state(node, window_before, has_expand);
        if (node->bridge->context && accessible.iRole != XUI_ACCESSIBLE_ROLE_RADIO_BUTTON) {
            const enum ToggleState after = toggle_state_from_flags(accessible.iState);
            if (check_card_toggle(node, &accessible)) {
                if (toggle_before && toggle_before - 1 != (int)after && widget_exposed(node->widget)) {
                    VARIANT previous = {.vt = VT_I4}, current = {.vt = VT_I4};
                    previous.lVal = toggle_before - 1;
                    current.lVal = after;
                    (void)uia_property(&node->simple, UIA_ToggleToggleStatePropertyId, previous, current);
                }
            } else if (accessible.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_TOGGLE)) {
                raise_int_property(node, UIA_ToggleToggleStatePropertyId, after);
            }
        }
        if (node->bridge->context && !default_window) {
            const enum ExpandCollapseState after = expand_state_from_flags(accessible.iState);
#if XUI_ENABLE_COMBOBOX
            if (default_combo_expansion(node, &accessible)) {
                if (combo_before && combo_before - 1 != (int)after && native_event_target_alive(node)) {
                    VARIANT previous = {.vt = VT_I4}, current = {.vt = VT_I4};
                    previous.lVal = combo_before - 1;
                    current.lVal = after;
                    (void)uia_property(&node->simple, UIA_ExpandCollapseExpandCollapseStatePropertyId, previous, current);
                }
            } else
#endif
            if (has_expand) raise_int_property(node, UIA_ExpandCollapseExpandCollapseStatePropertyId, after);
        }
        if (node->bridge->context && !default_radio &&
            (accessible.iState & XUI_ACCESSIBLE_STATE_SELECTABLE))
            raise_bool_property(node, UIA_SelectionItemIsSelectedPropertyId,
                (accessible.iState & XUI_ACCESSIBLE_STATE_SELECTED) != 0);
    }
    free(range_properties_before);
    SysFreeString(value_before.text);
}
static native_node* virtual_event_target(xui_context context, xui_widget widget, uint64_t id)
{
    if (!thread_has_bridge || !uia_listening || !uia_listening()) return NULL;
    for (native_bridge* b = bridges; b; b = b->next) if (b->context == context) {
        native_node* node = provider(b, widget, id, 0);
        if (node) native_addref(node);
        return node;
    }
    return NULL;
}
static bool cache_event_sender(native_node* node, const xui_accessible_node_t* source)
{
    if (node->event_sender) return true;
    native_event_sender* sender = calloc(1, sizeof(*sender));
    if (!sender) return false;
    sender->name = wide(source->sName);
    sender->role = control_type(source->iRole);
    if (!sender->name) { free(sender); return false; }
    node->event_sender = sender;
    return true;
}

#if XUI_ENABLE_MENUBAR
void xuiInternalNativeAccessibilitySyncMenuMode(xui_context context)
{
    if (!thread_has_bridge || !xuiInternalContextIsValid(context) || context->bDestroying ||
        xuiInternalContextDestroyPending(context)) return;
    const bool active = context->pMenuBarModeOwner != NULL;
    for (native_bridge* b = bridges; b; b = b->next) if (b->context == context) {
        if (b->menu_mode_reported == active) return;
        /* The native host outlives a dismissed or detached MenuBar. End only
         * a mode that this bridge had reported to UI Automation. */
        if (!active) b->menu_mode_reported = false;
        if (!b->host || !uia_listening || !uia_listening()) return;
        b->menu_mode_reported = active;
        native_node* host = b->host;
        native_addref(host);
        xuiInternalOperationEnter(context);
        xerror* saved = xrtTakeError();
        (void)uia_event(&host->simple, active ? UIA_MenuModeStartEventId : UIA_MenuModeEndEventId);
        native_release(host);
        xuiInternalOperationLeave(context);
        xrtClearError();
        xrtSetErrorTake(saved);
        return;
    }
}
#endif

#if XUI_ENABLE_MENU
static VARIANT menu_rect_variant(struct UiaRect rect)
{
    VARIANT value;
    VariantInit(&value);
    SAFEARRAY* array = SafeArrayCreateVector(VT_R8, 0, 4);
    if (!array) return value;
    double entries[] = {rect.left, rect.top, rect.width, rect.height};
    for (LONG i = 0; i < 4; ++i) {
        if (FAILED(SafeArrayPutElement(array, &i, &entries[i]))) {
            SafeArrayDestroy(array);
            return value;
        }
    }
    value.vt = VT_ARRAY | VT_R8;
    value.parray = array;
    return value;
}

static bool same_menu_rect(struct UiaRect a, struct UiaRect b)
{
    return a.left == b.left && a.top == b.top && a.width == b.width && a.height == b.height;
}

static void refresh_menu_geometry(native_node* node)
{
    xui_accessible_node_t source;
    if (!node->menu_geometry || read_node(node, &source) != S_OK || !node->menu_geometry ||
        !native_event_target_alive(node) || xuiInternalContextDestroyPending(node->bridge->context)) return;
    if (!popup_geometry_role(node, source.iRole)) {
        untrack_menu_geometry(node);
        return;
    }
    native_menu_geometry* watch = node->menu_geometry;
    const bool exposed = widget_exposed(node->widget);
    struct UiaRect bounds = {0};
    if (exposed && FAILED(node_bounds_from_source(node, &source, &bounds))) return;
    const bool offscreen = !exposed || node_offscreen(node, &source);
    const bool old_offscreen = watch->offscreen;
    const struct UiaRect old_bounds = watch->bounds;
    const bool bounds_changed = !same_menu_rect(old_bounds, bounds);
    if (!bounds_changed && offscreen == old_offscreen) return;
    if (!exposed) {
        /* A closing menu can leave the tree before UIA obtains event data. */
        if (!cache_event_sender(node, &source)) return;
#if XUI_ENABLE_MENUBAR
        if (menu_bar_root(node, source.iRole)) node->event_sender->role = UIA_MenuBarControlTypeId;
#endif
        node->event_sender->expires = GetTickCount64() + EVENT_SENDER_HOLD_MS;
    }
    watch->bounds = bounds;
    watch->offscreen = offscreen;
    if (bounds_changed) {
        VARIANT before = menu_rect_variant(old_bounds), after = menu_rect_variant(bounds);
        if (before.vt != VT_EMPTY && after.vt != VT_EMPTY)
            (void)uia_property(&node->simple, UIA_BoundingRectanglePropertyId, before, after);
        VariantClear(&before);
        VariantClear(&after);
    }
    if (offscreen != old_offscreen && native_event_target_alive(node) && node->menu_geometry &&
        !xuiInternalContextDestroyPending(node->bridge->context)) {
        VARIANT before, after;
        VariantInit(&before); VariantInit(&after);
        before.vt = after.vt = VT_BOOL;
        before.boolVal = old_offscreen ? VARIANT_TRUE : VARIANT_FALSE;
        after.boolVal = offscreen ? VARIANT_TRUE : VARIANT_FALSE;
        (void)uia_property(&node->simple, UIA_IsOffscreenPropertyId, before, after);
    }
}

void xuiInternalNativeAccessibilityDirtyMenuGeometry(xui_context context)
{
    if (!thread_has_bridge) return;
    for (native_bridge* b = bridges; b; b = b->next) if (b->context == context) {
        if (b->menu_geometry) b->menu_geometry_dirty = true;
        return;
    }
}

void xuiInternalNativeAccessibilityFlushMenuGeometry(xui_context context)
{
    if (!thread_has_bridge) return;
    for (native_bridge* b = bridges; b; b = b->next) if (b->context == context) {
        if (!b->menu_geometry_dirty || !b->menu_geometry || !uia_listening || !uia_listening()) return;
        b->menu_geometry_dirty = false;
        InterlockedIncrement(&b->refs);
        xerror* saved = xrtTakeError();
        b->menu_geometry_cursor = b->menu_geometry;
        /* A provider callback can retire this or the next observer. The bridge
         * owns the cursor so removal can advance it without a temporary array. */
        while (b->menu_geometry_cursor && b->context == context && !xuiInternalContextDestroyPending(context)) {
            native_menu_geometry* watch = b->menu_geometry_cursor;
            native_node* node = watch->node;
            b->menu_geometry_cursor = watch->next;
            native_addref(node);
            refresh_menu_geometry(node);
            native_release(node);
        }
        b->menu_geometry_cursor = NULL;
        bridge_release(b);
        xrtClearError();
        xrtSetErrorTake(saved);
        return;
    }
}

void xuiInternalNativeAccessibilityNotifyMenu(xui_widget widget, bool opened)
{
    if (!thread_has_bridge || !xuiInternalWidgetIsValid(widget) || (opened && !widget_exposed(widget))) return;
    xui_context context = widget->pContext;
    if (context->bDestroying || xuiInternalContextDestroyPending(context)) return;
    xuiInternalNativeAccessibilityDirtyMenuGeometry(context);
    native_node* node = virtual_event_target(context, widget, 1);
    if (!node) return;
    xuiInternalOperationEnter(context);
    xerror* saved = xrtTakeError();
    xui_accessible_node_t source;
    if (read_node(node, &source) == S_OK && source.iRole == XUI_ACCESSIBLE_ROLE_MENU &&
        node->widget == widget && node->bridge->context == context &&
        !xuiInternalContextDestroyPending(context) && (bool)xuiMenuIsOpen(widget) == opened) {
        free_event_sender(node->event_sender);
        node->event_sender = NULL;
        if (opened) {
            track_menu_geometry(node, &source);
#if XUI_ENABLE_MENUBAR
            /* A client may have subscribed after F10 entered menu mode. */
            xuiInternalNativeAccessibilitySyncMenuMode(context);
#endif
            if (node->widget == widget && node->bridge->context == context &&
                !xuiInternalContextDestroyPending(context) && xuiMenuIsOpen(widget))
                (void)uia_event(&node->simple, UIA_MenuOpenedEventId);
        } else if (cache_event_sender(node, &source)) {
            /* Allow the event cache to read the closed root, but not its actions or rows. */
            node->event_sender->expires = GetTickCount64() + EVENT_SENDER_HOLD_MS;
            (void)uia_event(&node->simple, UIA_MenuClosedEventId);
        }
    }
    native_release(node);
    xuiInternalOperationLeave(context);
    xrtClearError();
    xrtSetErrorTake(saved);
}
#endif

void xuiInternalNativeAccessibilityPrepareTransientInvoke(xui_widget widget, uint64_t id, bool notify)
{
    if (!thread_has_bridge || !id || !widget_exposed(widget)) return;
    xui_context context = xuiWidgetGetContext(widget);
    native_node* n = virtual_event_target(context, widget, id);
    if (!n) return;
    xuiInternalOperationEnter(context);
    xerror* previous = xrtTakeError();
    xui_accessible_node_t source;
    if (read_node(n, &source) == S_OK && invoke_source_visible(n, context)) {
        (void)cache_event_sender(n, &source);
        if (notify) raise_invoked(n);
    }
    native_release(n);
    xuiInternalOperationLeave(context);
    xrtClearError();
    xrtSetErrorTake(previous);
}
static void notify_virtual_text_value(xui_context context, xui_widget widget, uint64_t id,
    const char* previous, const char* current, bool text_changed)
{
    native_node* node = virtual_event_target(context, widget, id);
    if (!node) return;
    VARIANT old_value = {.vt = VT_BSTR}, new_value = {.vt = VT_BSTR};
    old_value.bstrVal = wide(previous);
    new_value.bstrVal = wide(current);
    if (new_value.bstrVal) {
        if (!old_value.bstrVal) old_value.vt = VT_EMPTY;
        (void)uia_property(&node->simple, UIA_ValueValuePropertyId, old_value, new_value);
    }
    VariantClear(&new_value);
    VariantClear(&old_value);
    if (text_changed && native_event_target_alive(node))
        (void)uia_event(&node->simple, UIA_Text_TextChangedEventId);
    native_release(node);
}

void xuiInternalNativeAccessibilityNotifyVirtualTextValue(xui_context context, xui_widget widget, uint64_t id,
    const char* previous, const char* current)
{
    notify_virtual_text_value(context, widget, id, previous, current, true);
}

void xuiInternalNativeAccessibilityNotifyVirtualValue(xui_context context, xui_widget widget, uint64_t id,
    const char* previous, const char* current)
{
    if (widget_exposed(widget) && previous && current && strcmp(previous, current) != 0)
        notify_virtual_text_value(context, widget, id, previous, current, false);
}
void xuiInternalNativeAccessibilityNotifyVirtualNumberValue(xui_context context, xui_widget widget, uint64_t id,
    double previous, double current)
{
    if (previous == current) return;
    native_node* node = virtual_event_target(context, widget, id);
    if (!node) return;
    VARIANT old_value = {.vt = VT_R8}, new_value = {.vt = VT_R8};
    old_value.dblVal = previous;
    new_value.dblVal = current;
    (void)uia_property(&node->simple, UIA_RangeValueValuePropertyId, old_value, new_value);
    native_release(node);
}

static void notify_virtual_state(xui_widget widget, uint64_t id, PROPERTYID property, VARIANT previous, VARIANT current)
{
    if (!thread_has_bridge || !widget_exposed(widget)) return;
    xui_context context = widget->pContext;
    native_node* node = virtual_event_target(context, widget, id);
    if (!node) return;
    xuiInternalOperationEnter(context);
    xerror* saved = xrtTakeError();
    (void)uia_property(&node->simple, property, previous, current);
    native_release(node);
    xuiInternalOperationLeave(context);
    xrtClearError();
    xrtSetErrorTake(saved);
}

void xuiInternalNativeAccessibilityNotifyVirtualToggleState(xui_widget widget, uint64_t id, bool previous, bool current)
{
    if (previous == current) return;
    VARIANT old_value = {.vt = VT_I4}, new_value = {.vt = VT_I4};
    old_value.lVal = previous ? ToggleState_On : ToggleState_Off;
    new_value.lVal = current ? ToggleState_On : ToggleState_Off;
    notify_virtual_state(widget, id, UIA_ToggleToggleStatePropertyId, old_value, new_value);
}

void xuiInternalNativeAccessibilityNotifyVirtualEnabledState(xui_widget widget, uint64_t id, bool previous, bool current)
{
    if (previous == current) return;
    VARIANT old_value = {.vt = VT_BOOL}, new_value = {.vt = VT_BOOL};
    old_value.boolVal = previous ? VARIANT_TRUE : VARIANT_FALSE;
    new_value.boolVal = current ? VARIANT_TRUE : VARIANT_FALSE;
    notify_virtual_state(widget, id, UIA_IsEnabledPropertyId, old_value, new_value);
}

void xuiInternalNativeAccessibilityNotifyVirtualExpandCollapseState(xui_widget widget, uint64_t id,
    bool previous, bool current)
{
    if (previous == current) return;
    VARIANT old_value = {.vt = VT_I4}, new_value = {.vt = VT_I4};
    old_value.lVal = previous ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed;
    new_value.lVal = current ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed;
    notify_virtual_state(widget, id, UIA_ExpandCollapseExpandCollapseStatePropertyId, old_value, new_value);
}

#if XUI_ENABLE_TREE_VIEW
static native_bridge* tree_item_cache(xui_widget widget)
{
    int root_index;
    if (!thread_has_bridge ||
        xuiInternalTreeViewAccessibleNodeIndex(widget, 1, &root_index) != XUI_OK) return NULL;
    for (native_bridge* b = bridges; b; b = b->next)
        if (b->context == widget->pContext) return b;
    return NULL;
}

static native_bridge* tree_item_bridge(xui_widget widget)
{
    native_bridge* b = tree_item_cache(widget);
    return b && uia_listening && uia_listening() && widget_exposed(widget) ? b : NULL;
}

static native_node* cached_tree_root(native_bridge* b, xui_widget widget)
{
    uint64_t key[2];
    return xrtMapGetPtr(&b->node_ids, native_node_key(key, widget, 1));
}

static unsigned tree_item_flags(xui_widget widget, const void* model, uint64_t id, bool enabled)
{
    unsigned flags = xuiInternalTreeViewAccessibleItemFlags(widget, model, id);
    return enabled ? flags : flags & ~XUI_NATIVE_TREE_ITEM_ENABLED;
}

static void track_tree_item(native_node* item, unsigned before, unsigned current, bool record_enabled)
{
    if (!(before & current & XUI_NATIVE_TREE_ITEM_PRESENT)) return;
    const unsigned diff = before ^ current;
    unsigned mask = record_enabled ? XUI_NATIVE_TREE_ITEM_ENABLED : diff & XUI_NATIVE_TREE_ITEM_ENABLED;
    if ((before & XUI_NATIVE_TREE_ITEM_CHECKABLE) &&
        (diff & (XUI_NATIVE_TREE_ITEM_CHECKABLE | XUI_NATIVE_TREE_ITEM_CHECKED)))
        mask |= XUI_NATIVE_TREE_ITEM_CHECKED;
    if (!(mask & ~item->tree_state_mask)) return;
    native_node* root = provider(item->bridge, item->widget, 1, 0);
    if (!root || root->tree_state_flushing) return;
    if (!item->tree_state_mask) {
        native_addref(item);
        item->tree_state_link = root->tree_state_link;
        root->tree_state_link = item;
    }
    const unsigned add = mask & ~item->tree_state_mask;
    item->tree_state_before = (uint8_t)((item->tree_state_before & ~add) | (before & add));
    item->tree_state_mask |= (uint8_t)add;
}

static void track_tree_item_edit(native_node* item, unsigned before, unsigned current,
    bool was_enabled, bool enabled)
{
    /* An ancestor notification may follow this edit. Keep the effective
     * pre-edit value even if the ancestor already masks the local change. */
    const bool local_changed = ((before ^ current) & XUI_NATIVE_TREE_ITEM_ENABLED) != 0;
    if (!was_enabled) before &= ~XUI_NATIVE_TREE_ITEM_ENABLED;
    if (!enabled) current &= ~XUI_NATIVE_TREE_ITEM_ENABLED;
    track_tree_item(item, before, current, local_changed);
}

void xuiInternalNativeAccessibilityTrackTreeViewItem(xui_widget widget, uint64_t id, unsigned before)
{
    native_bridge* b = tree_item_bridge(widget);
    if (!b) return;
    uint64_t key[2];
    native_node* item = xrtMapGetPtr(&b->node_ids, native_node_key(key, widget, id));
    if (!item) return;
    const bool enabled = xuiWidgetGetEffectiveEnabled(widget);
    const bool was_enabled = widget->iPendingStateChanges ? widget->bPendingStateOldEnabled : enabled;
    track_tree_item_edit(item, before, tree_item_flags(widget, NULL, id, true), was_enabled, enabled);
}

void xuiInternalNativeAccessibilityTrackTreeViewItems(xui_widget widget, bool was_enabled)
{
    native_bridge* b = tree_item_bridge(widget);
    native_node* root = b ? cached_tree_root(b, widget) : NULL;
    if (!root) return;
    const bool enabled = xuiWidgetGetEffectiveEnabled(widget);
    /* Report changes only to rows already cached under this root. */
    for (native_node* item = root->next; item && item->widget == widget; item = item->next) {
        XUI_NATIVE_ACCESSIBILITY_TREE_CACHE_TEST_COUNT(stateVisits, 1);
        unsigned before = tree_item_flags(widget, NULL, item->id, was_enabled);
        unsigned current = tree_item_flags(widget, NULL, item->id, enabled);
        track_tree_item(item, before, current, false);
    }
}

void xuiInternalNativeAccessibilityPublishTreeViewItems(xui_widget widget, const void* old_model)
{
    native_bridge* b = tree_item_cache(widget);
    native_node* root = b ? cached_tree_root(b, widget) : NULL;
    if (!root) return;
    const bool notify = old_model && uia_listening && uia_listening() && widget_exposed(widget);
    const bool enabled = xuiWidgetGetEffectiveEnabled(widget);
    const bool was_enabled = widget->iPendingStateChanges ? widget->bPendingStateOldEnabled : enabled;
    native_node** link = &root->next;
    while (*link && (*link)->widget == widget) {
        native_node* item = *link;
        XUI_NATIVE_ACCESSIBILITY_TREE_CACHE_TEST_COUNT(publicationVisits, 1);
        unsigned current = tree_item_flags(widget, NULL, item->id, true);
        if (!(current & XUI_NATIVE_TREE_ITEM_PRESENT)) {
            item = unlink_cached_node(b, link);
            if (!b->retired_tree_items) ++pending_tree_retire_bridges;
            item->next = b->retired_tree_items;
            b->retired_tree_items = item;
            XUI_NATIVE_ACCESSIBILITY_TREE_CACHE_TEST_COUNT(retired, 1);
            continue;
        }
        /* A surviving incarnation is kept even if it is collapsed or clipped.
         * Track its first old flags during this same pass. */
        link = &item->next;
        if (notify) track_tree_item_edit(item,
            tree_item_flags(widget, old_model, item->id, true), current, was_enabled, enabled);
    }
}

static unsigned live_tree_item_flags(native_node* root, native_node* item)
{
    if (!root->bridge->context || !root->widget || item->widget != root->widget ||
        !widget_exposed(root->widget)) return 0;
    return tree_item_flags(root->widget, NULL, item->id, xuiWidgetGetEffectiveEnabled(root->widget));
}

static void flush_tree_item_states(native_node* root, bool notify)
{
    native_node* item = root->tree_state_link;
    if (!item) return;
    root->tree_state_link = NULL;
    root->tree_state_flushing = true;
    while (item) {
        native_node* next = item->tree_state_link;
        unsigned before = item->tree_state_before;
        unsigned mask = item->tree_state_mask;
        item->tree_state_mask = 0;
        item->tree_state_link = NULL;
        unsigned current = notify ? live_tree_item_flags(root, item) : 0;
        if ((current & XUI_NATIVE_TREE_ITEM_PRESENT) &&
            ((before ^ current) & mask & XUI_NATIVE_TREE_ITEM_ENABLED)) {
            VARIANT old_value = {.vt = VT_BOOL}, new_value = {.vt = VT_BOOL};
            old_value.boolVal = before & XUI_NATIVE_TREE_ITEM_ENABLED ? VARIANT_TRUE : VARIANT_FALSE;
            new_value.boolVal = current & XUI_NATIVE_TREE_ITEM_ENABLED ? VARIANT_TRUE : VARIANT_FALSE;
            (void)uia_property(&item->simple, UIA_IsEnabledPropertyId, old_value, new_value);
            current = live_tree_item_flags(root, item);
        }
        if ((current & XUI_NATIVE_TREE_ITEM_CHECKABLE) &&
            ((before ^ current) & mask & XUI_NATIVE_TREE_ITEM_CHECKED)) {
            VARIANT old_value = {.vt = VT_I4}, new_value = {.vt = VT_I4};
            old_value.lVal = before & XUI_NATIVE_TREE_ITEM_CHECKED ? ToggleState_On : ToggleState_Off;
            new_value.lVal = current & XUI_NATIVE_TREE_ITEM_CHECKED ? ToggleState_On : ToggleState_Off;
            (void)uia_property(&item->simple, UIA_ToggleToggleStatePropertyId, old_value, new_value);
        }
        native_release(item);
        item = next;
    }
    root->tree_state_flushing = false;
}

static void discard_tree_item_states(native_bridge* b, xui_widget widget)
{
    native_node* root = cached_tree_root(b, widget);
    if (root) flush_tree_item_states(root, false);
}
#endif

XUI_API void xuiInternalNativeAccessibilityNotify(xui_context context, xui_widget widget, const xui_accessibility_event_t* event)
{
    native_bridge* b;
    bool listening;
    if (!thread_has_bridge) return;
    listening = uia_listening && uia_listening();
    for (b = bridges; b; b = b->next) if (b->context == context) {
#if XUI_ENABLE_TREE_VIEW
        const bool tree_item_event = event->iNodeId == 1 &&
            (event->iType == XUI_ACCESSIBLE_EVENT_TREE_CHANGED ||
             event->iType == XUI_ACCESSIBLE_EVENT_NODE_CHANGED ||
             event->iType == XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
#endif
#if XUI_ENABLE_MENU
        if (b->menu_geometry && (event->iType == XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED ||
            event->iType == XUI_ACCESSIBLE_EVENT_STATE_CHANGED || event->iType == XUI_ACCESSIBLE_EVENT_TREE_CHANGED ||
            event->iType == XUI_ACCESSIBLE_EVENT_NODE_CHANGED || event->iType == XUI_INTERNAL_ACCESSIBLE_EVENT_SCROLL_CHANGED))
            b->menu_geometry_dirty = true;
#endif
        if (!listening) {
            /* A client may unsubscribe after we captured the old value. */
#if XUI_ENABLE_TREE_VIEW
            if (tree_item_event) discard_tree_item_states(b, widget);
#endif
            if (event->iType == XUI_ACCESSIBLE_EVENT_VALUE_CHANGED)
                for (native_node* n = b->nodes; n; n = n->next)
                    if (n->widget == widget && (n->value_before.tracked || n->range_slider_before.tracked)) {
                        SysFreeString(n->value_before.text);
                        n->value_before = (native_dual_value){0};
                        n->range_slider_before = (native_range_slider_values){0};
                        break;
                    }
            if (event->iType == XUI_ACCESSIBLE_EVENT_STATE_CHANGED || event->iType == XUI_ACCESSIBLE_EVENT_NODE_CHANGED)
                for (native_node* n = b->nodes; n; n = n->next) if (n->widget == widget) {
                    if (event->iType == XUI_ACCESSIBLE_EVENT_STATE_CHANGED) {
                        n->window_state_before = 0;
                        n->readonly_before = 0;
#if XUI_ENABLE_COMBOBOX
                        n->combo_expansion_before = 0;
#endif
                    } else {
                        n->password_before = 0;
                        free(n->range_properties_before);
                        n->range_properties_before = NULL;
                    }
                }
            if (event->iType == XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED)
                for (native_node* n = b->nodes; n; n = n->next)
                    if (n->widget == widget && n->virtual_selection) {
                        free(n->virtual_selection);
                        n->virtual_selection = NULL;
                        break;
                    }
            return;
        }
        if (event->iType == XUI_INTERNAL_ACCESSIBLE_EVENT_SCROLL_CHANGED) {
            if (!xuiWidgetIsAttachedToContext(widget)) return;
            native_node* scroll = provider(b, widget, 1, 0);
            if (!scroll) return;
            native_addref(scroll);
            scroll_raise_changes(scroll);
            native_release(scroll);
            return;
        }
#if XUI_ENABLE_MESSAGE_LIST
        if (event->iType == XUI_INTERNAL_ACCESSIBLE_EVENT_MESSAGE_TEXT_SELECTION) {
            native_node* text = widget_exposed(widget) ? provider(b, widget, event->iNodeId, 0) : NULL;
            if (text) {
                native_addref(text);
                if (native_event_target_alive(text))
                    (void)uia_event(&text->simple, UIA_Text_TextSelectionChangedEventId);
                native_release(text);
            }
            return;
        }
#endif
        native_node* node = event_node(b, widget, event);
        if (!node) {
#if XUI_ENABLE_TREE_VIEW
            if (tree_item_event) discard_tree_item_states(b, widget);
#endif
            return;
        }
        native_range_slider_values range_before = {0};
        if (event->iType == XUI_ACCESSIBLE_EVENT_VALUE_CHANGED) {
            range_before = node->range_slider_before;
            node->range_slider_before = (native_range_slider_values){0};
        }
        native_addref(node);
        raise_semantic_event(node, event);
#if XUI_ENABLE_TREE_VIEW
        if (tree_item_event) flush_tree_item_states(node, true);
#endif
        if (range_before.tracked) raise_range_slider_values(node, &range_before);
        native_release(node);
        return;
    }
}
#else
XUI_API int xuiInternalNativeAccessibilityBind(xui_context c, void* w, xui_rect_t r)
{ (void)c; (void)w; (void)r; return XUI_ERROR_UNSUPPORTED; }
XUI_API void xuiInternalNativeAccessibilityDetach(xui_context c) { (void)c; }
XUI_API void xuiInternalNativeAccessibilityResetWidget(xui_widget w) { (void)w; }
XUI_API void xuiInternalNativeAccessibilityNotify(xui_context c, xui_widget w, const xui_accessibility_event_t* e)
{ (void)c; (void)w; (void)e; }
#endif
#endif
