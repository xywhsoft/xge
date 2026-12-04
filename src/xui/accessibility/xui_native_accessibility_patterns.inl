/* Collection and window patterns shared by semantic controls. */
static HRESULT selection_append(native_node*** items, int* count, int* capacity,
    native_node* item)
{
    native_node** resized;
    int next;
    if (*count == *capacity) {
        next = *capacity ? *capacity * 2 : 4;
        if (next < *capacity || (size_t)next > SIZE_MAX / sizeof(**items))
            return E_OUTOFMEMORY;
        resized = realloc(*items, (size_t)next * sizeof(**items));
        if (!resized) return E_OUTOFMEMORY;
        *items = resized;
        *capacity = next;
    }
    (*items)[(*count)++] = item;
    return S_OK;
}
#if XUI_ENABLE_DOCUMENT_VIEW
typedef struct native_document_selection {
    native_node* table;
    native_node** items;
    int count, capacity;
} native_document_selection;

static int selection_append_document_cell(uint64_t id, int index, void* user)
{
    native_document_selection* selection = user;
    native_node* table = selection->table;
    native_node* item = provider_at(table->bridge, table->widget, id, index);
    return item && SUCCEEDED(selection_append(&selection->items, &selection->count,
        &selection->capacity, item)) ? XUI_OK : XUI_ERROR_OUT_OF_MEMORY;
}
#endif
static HRESULT STDMETHODCALLTYPE selection_get(ISelectionProvider* p,
    SAFEARRAY** out)
{
    native_node* node = NODE(ISelectionProvider, selection, p);
    native_node** selected = NULL;
    xui_context context;
    SAFEARRAY* array = NULL;
    HRESULT hr;
    int count = 0, capacity = 0, i, semantic_count = 0;
    bool resolved = false, nested_table = false;
    LONG index;
    if (!out) return E_POINTER;
    *out = NULL;
    hr = native_begin(node, &context);
    if (FAILED(hr)) return hr;
#if XUI_ENABLE_ICON_PICKER || XUI_ENABLE_CASCADER || XUI_ENABLE_TREE_VIEW || XUI_ENABLE_CHART || XUI_ENABLE_MESSAGE_LIST
    if (node->id == 1) {
        uint64_t selected_id;
        int selected_index;
        int status = XUI_ERROR_UNSUPPORTED;
#if XUI_ENABLE_ICON_PICKER
        status = xuiInternalIconPickerResolveAccessibleSelection(node->widget, &selected_id, &selected_index);
#endif
#if XUI_ENABLE_CASCADER
        if (status == XUI_ERROR_UNSUPPORTED)
            status = xuiInternalCascaderResolveAccessibleSelection(node->widget, &selected_id, &selected_index);
#endif
#if XUI_ENABLE_TREE_VIEW
        if (status == XUI_ERROR_UNSUPPORTED)
            status = xuiInternalTreeViewResolveAccessibleSelection(node->widget, &selected_id, &selected_index);
#endif
#if XUI_ENABLE_CHART
        if (status == XUI_ERROR_UNSUPPORTED)
            status = xuiInternalChartResolveAccessibleSelection(node->widget, &selected_id, &selected_index);
#endif
#if XUI_ENABLE_MESSAGE_LIST
        if (status == XUI_ERROR_UNSUPPORTED)
            status = xuiInternalMessageListAccessibleSelection(node->widget, &selected_id, &selected_index);
#endif
        if (status != XUI_ERROR_UNSUPPORTED) {
            resolved = true;
            hr = action_result(status);
            if (SUCCEEDED(hr) && selected_id) {
                native_node* item = provider_at(node->bridge, node->widget, selected_id, selected_index);
                hr = item ? selection_append(&selected, &count, &capacity, item) : E_OUTOFMEMORY;
            }
        }
    }
#endif
#if XUI_ENABLE_LIST_VIEW || XUI_ENABLE_INVENTORY_GRID || XUI_ENABLE_TABLE_VIEW
    if (!resolved && node->id == 1) {
        uint64_t id;
        int index = 0;
        for (;;) {
            int status = XUI_ERROR_UNSUPPORTED;
#if XUI_ENABLE_TABLE_VIEW
            status = xuiInternalTableViewNextAccessibleSelection(node->widget, index, &id, &index);
#endif
#if XUI_ENABLE_LIST_VIEW || XUI_ENABLE_INVENTORY_GRID
            if (status == XUI_ERROR_UNSUPPORTED)
                status = collection_next_selection(node->widget, index, &id, &index);
#endif
            if (status == XUI_ERROR_UNSUPPORTED) break;
            resolved = true;
            hr = action_result(status);
            if (FAILED(hr) || !id) break;
            native_node* item = provider_at(node->bridge, node->widget, id, index);
            hr = item ? selection_append(&selected, &count, &capacity, item) : E_OUTOFMEMORY;
            if (FAILED(hr)) break;
        }
    }
#endif
    if (!resolved) {
        semantic_count = xuiWidgetGetAccessibleNodeCount(node->widget);
        if (semantic_count > 1) {
            xui_accessible_node_t container;
            hr = read_node_metadata(node, &container);
            if (FAILED(hr)) return native_end(context, hr);
            nested_table = container.iRole == XUI_ACCESSIBLE_ROLE_TABLE && container.iParentId != 0;
        }
#if XUI_ENABLE_DOCUMENT_VIEW
        if (nested_table) {
            native_document_selection selection = {.table = node};
            int status = xuiInternalDocumentViewAccessibleGridSelection(node->widget, node->id,
                selection_append_document_cell, &selection);
            if (status != XUI_ERROR_UNSUPPORTED) {
                selected = selection.items;
                count = selection.count;
                semantic_count = 0;
                resolved = true;
                if (status != XUI_OK)
                    hr = status == XUI_ERROR_OUT_OF_MEMORY ? E_OUTOFMEMORY : (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
            }
        }
#endif
    }
    for (i = 1; SUCCEEDED(hr) && i < semantic_count; i++) {
        xui_accessible_node_t child = {0};
        native_node* item;
        child.iSize = sizeof(child);
        if (xuiWidgetGetAccessibleNode(node->widget, i, &child) != XUI_OK) {
            hr = (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
            break;
        }
        if (!(child.iState & XUI_ACCESSIBLE_STATE_SELECTED)) continue;
        if (nested_table) {
            uint64_t id;
            if (child.iRole != XUI_ACCESSIBLE_ROLE_CELL) continue;
            hr = cell_table_owner(node->widget, child.iParentId, semantic_count, i, &id, NULL);
            if (FAILED(hr)) break;
            if (hr != S_OK || id != node->id) continue;
        }
        item = provider_at(node->bridge, node->widget, child.iId, i);
        if (!item) hr = E_OUTOFMEMORY;
        else hr = selection_append(&selected, &count, &capacity, item);
    }
    /* RadioGroup and similar composite widgets expose selection through their
     * child widgets instead of virtual semantic children. */
    if (!resolved && SUCCEEDED(hr) && semantic_count <= 1) {
        int radio_group = is_radio_group(node->widget);
        xui_widget child_widget = radio_group ? radio_group_selection(node->widget) :
            xuiWidgetGetFirstChild(node->widget);
        for (; child_widget; child_widget = radio_group ? NULL : xuiWidgetGetNextSibling(child_widget)) {
            xui_accessible_node_t child = {0};
            native_node* item;
            child.iSize = sizeof(child);
            if (xuiWidgetGetAccessibleNode(child_widget, 0, &child) != XUI_OK)
                continue;
            if (!(child.iState & XUI_ACCESSIBLE_STATE_SELECTED)) continue;
            item = provider_at(node->bridge, child_widget, child.iId, 0);
            if (!item) hr = E_OUTOFMEMORY;
            else hr = selection_append(&selected, &count, &capacity, item);
            if (FAILED(hr)) break;
        }
    }
    if (SUCCEEDED(hr)) {
        array = SafeArrayCreateVector(VT_UNKNOWN, 0, (ULONG)count);
        if (!array) hr = E_OUTOFMEMORY;
        for (index = 0; SUCCEEDED(hr) && index < count; index++)
            hr = SafeArrayPutElement(array, &index,
                (IUnknown*)&selected[index]->simple);
    }
    free(selected);
    if (FAILED(hr)) SafeArrayDestroy(array);
    else *out = array;
    return native_end(context, hr);
}
static HRESULT selection_property(ISelectionProvider* p, WINBOOL* out, uint32_t state)
{
    native_node* node = NODE(ISelectionProvider, selection, p);
    xui_context context;
    xui_accessible_node_t accessible;
    HRESULT hr;
    if (!out) return E_POINTER;
    *out = FALSE;
    hr = native_begin(node, &context);
    if (FAILED(hr)) return hr;
    hr = read_node(node, &accessible);
    if (SUCCEEDED(hr)) *out = (accessible.iState & state) ? TRUE : FALSE;
    return native_end(context, hr);
}
static HRESULT STDMETHODCALLTYPE selection_multiple(ISelectionProvider* p,
    WINBOOL* out)
{ return selection_property(p, out, XUI_ACCESSIBLE_STATE_MULTISELECTABLE); }
static HRESULT STDMETHODCALLTYPE selection_required(ISelectionProvider* p,
    WINBOOL* out)
{ return selection_property(p, out, XUI_ACCESSIBLE_STATE_SELECTION_REQUIRED); }

static HRESULT grid_metric(native_node* node, int* out, int column)
{
    xui_context context;
    xui_accessible_node_t accessible;
    HRESULT hr;
    if (!out) return E_POINTER;
    *out = 0;
    hr = native_begin(node, &context);
    if (FAILED(hr)) return hr;
    hr = read_node(node, &accessible);
    if (SUCCEEDED(hr)) {
        *out = column ? accessible.iColumnCount : accessible.iRowCount;
        if (*out < 0) hr = (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    }
    return native_end(context, hr);
}
static HRESULT STDMETHODCALLTYPE grid_row_count(IGridProvider* p, int* out)
{ return grid_metric(NODE(IGridProvider, grid, p), out, 0); }
static HRESULT STDMETHODCALLTYPE grid_column_count(IGridProvider* p, int* out)
{ return grid_metric(NODE(IGridProvider, grid, p), out, 1); }
static HRESULT STDMETHODCALLTYPE grid_get_item(IGridProvider* p, int row, int column,
    IRawElementProviderSimple** out)
{
    native_node* node = NODE(IGridProvider, grid, p);
    xui_context context;
    xui_accessible_node_t table;
    HRESULT hr;
    int count, i;
    if (!out) return E_POINTER;
    *out = NULL;
    if (row < 0 || column < 0) return E_INVALIDARG;
    hr = native_begin(node, &context);
    if (FAILED(hr)) return hr;
    hr = read_node(node, &table);
    if (SUCCEEDED(hr) && (row >= table.iRowCount || column >= table.iColumnCount))
        hr = E_INVALIDARG;
#if XUI_ENABLE_TABLE_VIEW
    if (SUCCEEDED(hr) && table.iId == 1) {
        xui_widget widget = node->widget;
        int index;
        uint64_t id;
        int status = xuiInternalTableViewAccessibleGridItem(widget, row, column, &index, &id);
        if (status != XUI_ERROR_UNSUPPORTED) {
            if (status == XUI_OK && node->widget == widget && node->bridge->context == context && widget_exposed(widget)) {
                native_node* result = provider_at(node->bridge, widget, id, index);
                if (result) { *out = &result->simple; native_addref(result); }
                else hr = E_OUTOFMEMORY;
            } else hr = status == XUI_ERROR_OUT_OF_MEMORY ? E_OUTOFMEMORY : (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
            return native_end(context, hr);
        }
    }
#endif
    if (SUCCEEDED(hr) && table.iRole == XUI_ACCESSIBLE_ROLE_TABLE) {
        int status = XUI_ERROR_UNSUPPORTED, index = -1;
        uint64_t id = 0;
#if XUI_ENABLE_DOCUMENT_VIEW
        status = xuiInternalDocumentViewAccessibleGridItem(node->widget, table.iId, row, column, &index, &id);
#endif
#if XUI_ENABLE_MESSAGE_LIST
        if (status == XUI_ERROR_UNSUPPORTED)
            status = xuiInternalMessageListAccessibleGridItem(node->widget, table.iId, node->index_hint,
                row, column, &index, &id);
#endif
        if (status != XUI_ERROR_UNSUPPORTED) {
            if (status == XUI_OK) {
                native_node* result = provider_at(node->bridge, node->widget, id, index);
                if (result) { *out = &result->simple; native_addref(result); }
                else hr = E_OUTOFMEMORY;
            } else hr = status == XUI_ERROR_OUT_OF_MEMORY ? E_OUTOFMEMORY : (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
            return native_end(context, hr);
        }
    }
    count = SUCCEEDED(hr) ? xuiWidgetGetAccessibleNodeCount(node->widget) : 0;
    for (i = 0; SUCCEEDED(hr) && i < count; i++) {
        xui_accessible_node_t cell = {0};
        int row_span, column_span;
        uint64_t owner;
        native_node* result;
        cell.iSize = sizeof(cell);
        if (xuiWidgetGetAccessibleNode(node->widget, i, &cell) != XUI_OK) {
            hr = (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
            break;
        }
        if (cell.iRole != XUI_ACCESSIBLE_ROLE_CELL) continue;
        row_span = cell.iRowCount > 0 ? cell.iRowCount : 1;
        column_span = cell.iColumnCount > 0 ? cell.iColumnCount : 1;
        if (cell.iRow < 0 || cell.iColumn < 0 || row < cell.iRow || column < cell.iColumn ||
            row - cell.iRow >= row_span || column - cell.iColumn >= column_span) continue;
        hr = cell_table_owner(node->widget, cell.iParentId, count, i, &owner, NULL);
        if (FAILED(hr)) break;
        if (hr != S_OK || owner != node->id) continue;
        result = provider_at(node->bridge, node->widget, cell.iId, i);
        if (!result) hr = E_OUTOFMEMORY;
        else { *out = &result->simple; native_addref(result); }
        break;
    }
    if (SUCCEEDED(hr) && !*out) hr = (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    return native_end(context, hr);
}

static HRESULT grid_item_metric(native_node* node, int* out, int field)
{
    xui_context context;
    xui_accessible_node_t accessible;
    HRESULT hr;
    if (!out) return E_POINTER;
    *out = 0;
    hr = native_begin(node, &context);
    if (FAILED(hr)) return hr;
    hr = read_node(node, &accessible);
    if (SUCCEEDED(hr)) {
        if (field == 0) *out = accessible.iRow;
        else if (field == 1) *out = accessible.iColumn;
        else if (field == 2) *out = accessible.iRowCount > 0 ? accessible.iRowCount : 1;
        else *out = accessible.iColumnCount > 0 ? accessible.iColumnCount : 1;
        if (*out < 0) hr = (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    }
    return native_end(context, hr);
}
static HRESULT STDMETHODCALLTYPE grid_item_row(IGridItemProvider* p, int* out)
{ return grid_item_metric(NODE(IGridItemProvider, grid_item, p), out, 0); }
static HRESULT STDMETHODCALLTYPE grid_item_column(IGridItemProvider* p, int* out)
{ return grid_item_metric(NODE(IGridItemProvider, grid_item, p), out, 1); }
static HRESULT STDMETHODCALLTYPE grid_item_row_span(IGridItemProvider* p, int* out)
{ return grid_item_metric(NODE(IGridItemProvider, grid_item, p), out, 2); }
static HRESULT STDMETHODCALLTYPE grid_item_column_span(IGridItemProvider* p, int* out)
{ return grid_item_metric(NODE(IGridItemProvider, grid_item, p), out, 3); }
static HRESULT STDMETHODCALLTYPE grid_item_containing_grid(IGridItemProvider* p,
    IRawElementProviderSimple** out)
{
    native_node* node = NODE(IGridItemProvider, grid_item, p);
    xui_context context;
    xui_accessible_node_t current;
    HRESULT hr;
    uint64_t id;
    int index;
    if (!out) return E_POINTER;
    *out = NULL;
    hr = native_begin(node, &context);
    if (FAILED(hr)) return hr;
    hr = read_node_metadata(node, &current);
    if (SUCCEEDED(hr))
        hr = cell_table_owner(node->widget, current.iParentId, xuiWidgetGetAccessibleNodeCount(node->widget),
            node->index_hint, &id, &index);
    if (hr == S_OK) {
        native_node* result = provider_at(node->bridge, node->widget, id, index);
        if (!result) hr = E_OUTOFMEMORY;
        else { *out = &result->simple; native_addref(result); }
    }
    if (SUCCEEDED(hr) && !*out) hr = (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    return native_end(context, hr);
}

static HRESULT STDMETHODCALLTYPE window_visual_set(IWindowProvider* p,
    enum WindowVisualState state)
{
    native_node* node = NODE(IWindowProvider, window, p);
    xui_context context;
    HRESULT hr;
    if (state != WindowVisualState_Normal && state != WindowVisualState_Maximized &&
        state != WindowVisualState_Minimized) return E_INVALIDARG;
    hr = native_begin(node, &context);
    if (FAILED(hr)) return hr;
    unsigned window = native_window_state(node);
    hr = (HRESULT)UIA_E_INVALIDOPERATION;
    if (state == WindowVisualState_Normal && !(window & XUI_NATIVE_WINDOW_PRESENT)) hr = S_OK;
#if XUI_ENABLE_WINDOW
    if ((window & XUI_NATIVE_WINDOW_PRESENT) && state != WindowVisualState_Minimized) {
        if (!xuiWidgetGetEffectiveEnabled(node->widget))
            hr = (HRESULT)UIA_E_ELEMENTNOTENABLED;
        else if (xuiWindowIsOpen(node->widget) && xuiInternalAccessibilityCanAct(node->widget) &&
                 (state == WindowVisualState_Normal || (window & XUI_NATIVE_WINDOW_CAN_MAXIMIZE)))
            hr = action_result(xuiWindowSetMaximized(node->widget, state == WindowVisualState_Maximized));
    }
#endif
    return native_end(context, hr);
}
static HRESULT STDMETHODCALLTYPE window_close(IWindowProvider* p)
{
    native_node* node = NODE(IWindowProvider, window, p);
    xui_context context;
    HRESULT hr = native_begin(node, &context);
    if (FAILED(hr)) return hr;
    hr = act(node, XUI_ACCESSIBLE_ACTION_CLOSE, NULL);
    return native_end(context, hr);
}
static HRESULT STDMETHODCALLTYPE window_wait(IWindowProvider* p, int milliseconds,
    WINBOOL* out)
{
    native_node* node = NODE(IWindowProvider, window, p);
    xui_context context;
    HRESULT hr;
    if (!out) return E_POINTER;
    *out = FALSE;
    if (milliseconds < 0) return E_INVALIDARG;
    hr = native_begin(node, &context);
    if (FAILED(hr)) return hr;
    /* Calls execute on XUI's owning STA, so reaching the provider already
     * means all older window messages have been dispatched. */
    *out = TRUE;
    return native_end(context, S_OK);
}
static HRESULT window_flag(IWindowProvider* p, WINBOOL* out, unsigned flag)
{
    native_node* node = NODE(IWindowProvider, window, p);
    xui_context context;
    HRESULT hr;
    if (!out) return E_POINTER;
    *out = FALSE;
    hr = native_begin(node, &context);
    if (FAILED(hr)) return hr;
    *out = (native_window_state(node) & flag) ? TRUE : FALSE;
    return native_end(context, S_OK);
}
static HRESULT STDMETHODCALLTYPE window_can_maximize(IWindowProvider* p, WINBOOL* out)
{ return window_flag(p, out, XUI_NATIVE_WINDOW_CAN_MAXIMIZE); }
static HRESULT STDMETHODCALLTYPE window_can_minimize(IWindowProvider* p, WINBOOL* out)
{ return window_flag(p, out, 0); }
static HRESULT STDMETHODCALLTYPE window_topmost(IWindowProvider* p, WINBOOL* out)
{ return window_flag(p, out, XUI_NATIVE_WINDOW_TOPMOST); }
static HRESULT STDMETHODCALLTYPE window_modal(IWindowProvider* p, WINBOOL* out)
{
    native_node* node = NODE(IWindowProvider, window, p);
    xui_context context;
    xui_accessible_node_t accessible;
    HRESULT hr;
    if (!out) return E_POINTER;
    *out = FALSE;
    hr = native_begin(node, &context);
    if (FAILED(hr)) return hr;
    hr = read_node(node, &accessible);
    if (SUCCEEDED(hr))
        *out = (accessible.iState & XUI_ACCESSIBLE_STATE_MODAL) ? TRUE : FALSE;
    return native_end(context, hr);
}
static HRESULT STDMETHODCALLTYPE window_visual(IWindowProvider* p,
    enum WindowVisualState* out)
{
    native_node* node = NODE(IWindowProvider, window, p);
    xui_context context;
    HRESULT hr;
    if (!out) return E_POINTER;
    *out = WindowVisualState_Normal;
    hr = native_begin(node, &context);
    if (FAILED(hr)) return hr;
    *out = native_window_visual(native_window_state(node));
    return native_end(context, S_OK);
}
static HRESULT STDMETHODCALLTYPE window_interaction(IWindowProvider* p,
    enum WindowInteractionState* out)
{
    native_node* node = NODE(IWindowProvider, window, p);
    xui_context context;
    HRESULT hr;
    if (!out) return E_POINTER;
    *out = WindowInteractionState_ReadyForUserInteraction;
    hr = native_begin(node, &context);
    if (FAILED(hr)) return hr;
    xui_widget modal = xuiInternalInputModalRoot(context);
    if (modal && node->widget && !xuiInternalInputFocusContains(modal, node->widget))
        *out = WindowInteractionState_BlockedByModalWindow;
    return native_end(context, S_OK);
}
