/* Native scroll patterns use the same offset and step as the live widget. */
static HRESULT action_result(int result);

typedef struct native_scroll_metrics {
    double offset[2], range[2], view[2];
} native_scroll_metrics;

static const xui_internal_accessible_scroll_t* scroll_adapter(xui_widget widget)
{
    if (!xuiInternalWidgetIsValid(widget)) return NULL;
    for (xui_widget_type type = widget->pType; type; type = type->pParent)
        if (type->pAccessibleAdapter) return type->pAccessibleAdapter->pScroll;
    return NULL;
}

static const xui_internal_accessible_scroll_t* scroll_container(native_node* node)
{ return !node->host && node->id == 1 ? scroll_adapter(node->widget) : NULL; }

static int scroll_content_contains(xui_widget owner, const xui_internal_accessible_scroll_t* adapter,
    xui_widget widget)
{
    xui_widget content = adapter->content(owner);
    for (xui_widget child = widget->pParent; child && child != owner; child = child->pParent)
        if (child == content) return 1;
    return 0;
}

static const xui_internal_accessible_scroll_t* scroll_owner(xui_widget widget, xui_widget* owner)
{
    if (owner) *owner = NULL;
    if (!xuiInternalWidgetIsValid(widget)) return NULL;
    for (xui_widget p = widget->pParent; p; p = p->pParent) {
        const xui_internal_accessible_scroll_t* adapter = scroll_adapter(p);
        if (adapter && scroll_content_contains(p, adapter, widget)) {
            if (owner) *owner = p;
            return adapter;
        }
    }
    return NULL;
}

static const xui_internal_accessible_scroll_t* scroll_parent(native_node* node)
{ return !node->host && node->id == 1 ? scroll_owner(node->widget, NULL) : NULL; }

static xui_rect_t scroll_item_bounds(xui_widget widget, uint64_t id, xui_rect_t bounds)
{
    if (id != 1 || !scroll_owner(widget, NULL)) return bounds;
    return xuiInternalRectIntersect(bounds, xuiInternalWidgetVisibleWorldRect(widget,
        xuiWidgetGetWorldRect(widget)));
}

static void scroll_project(const xui_scroll_model_t* model, native_scroll_metrics* m)
{
    m->offset[0] = model->fScrollX; m->offset[1] = model->fScrollY;
    m->range[0] = fmaxf(0.0f, model->fContentWidth - model->tViewportRect.fW);
    m->range[1] = fmaxf(0.0f, model->fContentHeight - model->tViewportRect.fH);
    m->view[0] = model->tViewportRect.fW; m->view[1] = model->tViewportRect.fH;
}

static HRESULT scroll_metrics(native_node* node, const xui_internal_accessible_scroll_t* adapter,
    native_scroll_metrics* m)
{
    xui_scroll_model_t model;
    if (!adapter) return (HRESULT)UIA_E_NOTSUPPORTED;
    int result = adapter->snapshot(node->widget, &model);
    if (result != XUI_OK) return action_result(result);
    scroll_project(&model, m);
    return S_OK;
}

/* UIA's NoScroll sentinel is not declared by older Windows-compatible headers. */
#define XUI_UIA_NO_SCROLL (-1.0)
static double scroll_percent(const native_scroll_metrics* m, int axis)
{ return m->range[axis] > 0 ? 100 * m->offset[axis] / m->range[axis] : XUI_UIA_NO_SCROLL; }
static double scroll_view_size(const native_scroll_metrics* m, int axis)
{ return m->range[axis] > 0 ? 100 * m->view[axis] / (m->view[axis] + m->range[axis]) : 100; }

static void scroll_property_value(const native_scroll_metrics* m, PROPERTYID id, VARIANT* out)
{
    switch (id) {
    case UIA_ScrollHorizontallyScrollablePropertyId: case UIA_ScrollVerticallyScrollablePropertyId:
        out->vt = VT_BOOL;
        out->boolVal = m->range[id == UIA_ScrollVerticallyScrollablePropertyId] > 0 ? VARIANT_TRUE : VARIANT_FALSE;
        break;
    case UIA_ScrollHorizontalScrollPercentPropertyId: case UIA_ScrollVerticalScrollPercentPropertyId:
        out->vt = VT_R8; out->dblVal = scroll_percent(m, id == UIA_ScrollVerticalScrollPercentPropertyId); break;
    case UIA_ScrollHorizontalViewSizePropertyId: case UIA_ScrollVerticalViewSizePropertyId:
        out->vt = VT_R8; out->dblVal = scroll_view_size(m, id == UIA_ScrollVerticalViewSizePropertyId); break;
    }
}

static HRESULT scroll_property(native_node* node, PROPERTYID id, VARIANT* out)
{
    const xui_internal_accessible_scroll_t* adapter = scroll_container(node);
    native_scroll_metrics m;
    if (!adapter) return S_OK;
    HRESULT hr = scroll_metrics(node, adapter, &m);
    if (SUCCEEDED(hr)) scroll_property_value(&m, id, out);
    return hr;
}

static void scroll_raise_changes(native_node* node)
{
    static const PROPERTYID properties[] = {
        UIA_ScrollHorizontallyScrollablePropertyId, UIA_ScrollVerticallyScrollablePropertyId,
        UIA_ScrollHorizontalViewSizePropertyId, UIA_ScrollVerticalViewSizePropertyId,
        UIA_ScrollHorizontalScrollPercentPropertyId, UIA_ScrollVerticalScrollPercentPropertyId
    };
    const xui_internal_accessible_scroll_t* adapter = scroll_container(node);
    native_scroll_metrics before, after;
    if (!adapter || !adapter->previous || FAILED(scroll_metrics(node, adapter, &after))) return;
    const xui_scroll_model_t* previous = adapter->previous(node->widget);
    if (!previous) return;
    scroll_project(previous, &before);
    for (size_t i = 0; i < sizeof(properties) / sizeof(properties[0]); ++i) {
        VARIANT old_value, new_value;
        VariantInit(&old_value); VariantInit(&new_value);
        scroll_property_value(&before, properties[i], &old_value);
        scroll_property_value(&after, properties[i], &new_value);
        if (old_value.vt == VT_BOOL ? old_value.boolVal != new_value.boolVal :
            old_value.dblVal != new_value.dblVal) {
            (void)uia_property(&node->simple, properties[i], old_value, new_value);
            xui_context context = node->bridge->context;
            if (!context || xuiInternalContextDestroyPending(context) ||
                !xuiInternalWidgetIsValid(node->widget) || !xuiWidgetIsAttachedToContext(node->widget)) return;
        }
    }
}

static HRESULT scroll_action_allowed(xui_widget widget)
{
    if (!xuiWidgetGetEffectiveEnabled(widget)) return (HRESULT)UIA_E_ELEMENTNOTENABLED;
    if (!xuiInternalAccessibilityCanAct(widget) || widget->bAccessibleActionActive)
        return (HRESULT)UIA_E_INVALIDOPERATION;
    return S_OK;
}

static HRESULT scroll_reveal(native_node* node)
{
    if (node->host || node->id != 1) return (HRESULT)UIA_E_NOTSUPPORTED;
    xui_widget target = node->widget, owner;
    const xui_internal_accessible_scroll_t* adapter = scroll_owner(target, &owner);
    if (!adapter) return (HRESULT)UIA_E_NOTSUPPORTED;
    HRESULT hr = scroll_action_allowed(target);
    if (FAILED(hr)) return hr;
    xui_context context = target->pContext;
    target->bAccessibleActionActive = 1;
    while (adapter) {
        hr = scroll_action_allowed(owner);
        if (FAILED(hr)) break;
        xui_widget next_owner, current_owner;
        (void)scroll_owner(owner, &next_owner);
        owner->bAccessibleActionActive = 1;
        int result = adapter->reveal(owner, target);
        owner->bAccessibleActionActive = 0;
        /* An inner change callback may destroy or move the target or its container. */
        if (xuiInternalContextDestroyPending(context) || !xuiInternalWidgetIsValid(target) ||
            !xuiInternalWidgetIsValid(owner)) {
            hr = (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
            break;
        }
        hr = result == XUI_ERROR_INVALID_STATE ? (HRESULT)UIA_E_INVALIDOPERATION : action_result(result);
        if (FAILED(hr)) break;
        const xui_internal_accessible_scroll_t* next_adapter = scroll_owner(owner, &current_owner);
        if (current_owner != next_owner || !scroll_content_contains(owner, adapter, target)) {
            hr = (HRESULT)UIA_E_INVALIDOPERATION;
            break;
        }
        if (next_adapter && !xuiInternalAccessibilityCanAct(target)) {
            hr = xuiWidgetGetEffectiveEnabled(target) ? (HRESULT)UIA_E_INVALIDOPERATION :
                (HRESULT)UIA_E_ELEMENTNOTENABLED;
            break;
        }
        owner = next_owner;
        adapter = next_adapter;
    }
    target->bAccessibleActionActive = 0;
    return hr;
}

static HRESULT scroll_set(native_node* node, const xui_internal_accessible_scroll_t* adapter,
    const native_scroll_metrics* m, double x, double y)
{
    xui_widget widget = node->widget;
    float offset_x = (float)fmax(0, fmin(x, m->range[0]));
    float offset_y = (float)fmax(0, fmin(y, m->range[1]));
    if (offset_x == m->offset[0] && offset_y == m->offset[1]) return S_OK;
    widget->bAccessibleActionActive = 1;
    HRESULT hr = action_result(adapter->setOffset(widget, offset_x, offset_y));
    widget->bAccessibleActionActive = 0;
    return hr;
}

static HRESULT STDMETHODCALLTYPE scroll_set_percent(IScrollProvider* p, double x, double y)
{
    native_node* node = NODE(IScrollProvider, scroll, p);
    xui_context context;
    HRESULT hr = native_begin(node, &context);
    if (FAILED(hr)) return hr;
    const xui_internal_accessible_scroll_t* adapter = scroll_container(node);
    native_scroll_metrics m;
    hr = scroll_metrics(node, adapter, &m);
    if (SUCCEEDED(hr)) hr = scroll_action_allowed(node->widget);
    if (FAILED(hr)) return native_end(context, hr);
    if ((x != XUI_UIA_NO_SCROLL && !(x >= 0 && x <= 100)) ||
        (y != XUI_UIA_NO_SCROLL && !(y >= 0 && y <= 100))) return native_end(context, E_INVALIDARG);
    if ((x != XUI_UIA_NO_SCROLL && m.range[0] <= 0) || (y != XUI_UIA_NO_SCROLL && m.range[1] <= 0))
        return native_end(context, (HRESULT)UIA_E_INVALIDOPERATION);
    return native_end(context, scroll_set(node, adapter, &m,
        x == XUI_UIA_NO_SCROLL ? m.offset[0] : m.range[0] * x / 100,
        y == XUI_UIA_NO_SCROLL ? m.offset[1] : m.range[1] * y / 100));
}

static int scroll_delta(enum ScrollAmount amount, double line, double page, double* delta)
{
    switch (amount) {
    case ScrollAmount_NoAmount: *delta = 0; break;
    case ScrollAmount_SmallDecrement: *delta = -line; break;
    case ScrollAmount_SmallIncrement: *delta = line; break;
    case ScrollAmount_LargeDecrement: *delta = -page; break;
    case ScrollAmount_LargeIncrement: *delta = page; break;
    default: return 0;
    }
    return 1;
}

static HRESULT STDMETHODCALLTYPE scroll_action(IScrollProvider* p, enum ScrollAmount horizontal,
    enum ScrollAmount vertical)
{
    native_node* node = NODE(IScrollProvider, scroll, p);
    xui_context context;
    HRESULT hr = native_begin(node, &context);
    if (FAILED(hr)) return hr;
    const xui_internal_accessible_scroll_t* adapter = scroll_container(node);
    native_scroll_metrics m;
    hr = scroll_metrics(node, adapter, &m);
    if (SUCCEEDED(hr)) hr = scroll_action_allowed(node->widget);
    if (FAILED(hr)) return native_end(context, hr);
    double step = adapter->lineStep(node->widget), x, y;
    if (!scroll_delta(horizontal, step, m.view[0], &x) || !scroll_delta(vertical, step, m.view[1], &y))
        return native_end(context, E_INVALIDARG);
    if ((horizontal != ScrollAmount_NoAmount && m.range[0] <= 0) ||
        (vertical != ScrollAmount_NoAmount && m.range[1] <= 0))
        return native_end(context, (HRESULT)UIA_E_INVALIDOPERATION);
    return native_end(context, scroll_set(node, adapter, &m, m.offset[0] + x, m.offset[1] + y));
}

static HRESULT scroll_get_double(IScrollProvider* p, double* out, int axis, int view)
{
    native_node* node = NODE(IScrollProvider, scroll, p);
    xui_context context; native_scroll_metrics m;
    if (!out) return E_POINTER;
    *out = 0;
    HRESULT hr = native_begin(node, &context);
    if (FAILED(hr)) return hr;
    hr = scroll_metrics(node, scroll_container(node), &m);
    if (SUCCEEDED(hr)) *out = view ? scroll_view_size(&m, axis) : scroll_percent(&m, axis);
    return native_end(context, hr);
}

static HRESULT scroll_get_scrollable(IScrollProvider* p, WINBOOL* out, int axis)
{
    native_node* node = NODE(IScrollProvider, scroll, p);
    xui_context context; native_scroll_metrics m;
    if (!out) return E_POINTER;
    *out = FALSE;
    HRESULT hr = native_begin(node, &context);
    if (FAILED(hr)) return hr;
    hr = scroll_metrics(node, scroll_container(node), &m);
    if (SUCCEEDED(hr)) *out = m.range[axis] > 0;
    return native_end(context, hr);
}

static HRESULT STDMETHODCALLTYPE scroll_horizontal_percent(IScrollProvider* p, double* out)
{ return scroll_get_double(p, out, 0, 0); }
static HRESULT STDMETHODCALLTYPE scroll_vertical_percent(IScrollProvider* p, double* out)
{ return scroll_get_double(p, out, 1, 0); }
static HRESULT STDMETHODCALLTYPE scroll_horizontal_view(IScrollProvider* p, double* out)
{ return scroll_get_double(p, out, 0, 1); }
static HRESULT STDMETHODCALLTYPE scroll_vertical_view(IScrollProvider* p, double* out)
{ return scroll_get_double(p, out, 1, 1); }
static HRESULT STDMETHODCALLTYPE scroll_horizontal_enabled(IScrollProvider* p, WINBOOL* out)
{ return scroll_get_scrollable(p, out, 0); }
static HRESULT STDMETHODCALLTYPE scroll_vertical_enabled(IScrollProvider* p, WINBOOL* out)
{ return scroll_get_scrollable(p, out, 1); }

static IScrollProviderVtbl scroll_vtbl = {scroll_query, scroll_addref, scroll_release,
    scroll_action, scroll_set_percent, scroll_horizontal_percent, scroll_vertical_percent,
    scroll_horizontal_view, scroll_vertical_view, scroll_horizontal_enabled, scroll_vertical_enabled};
