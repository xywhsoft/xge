/* Windowed WebView2 test double. No browser process or native input injection. */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <WebView2.h>

static HWND host;
static RECT bounds;
static RECT last_position;
static int moves, closes, positions, bounds_writes, fail_position;
static int visibility_writes, fail_bounds, fail_show;
static UINT64 nav_id;
static ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler* pending_environment;
static ICoreWebView2CapturePreviewCompletedHandler* pending_capture;
static IStream* capture_stream;

#define STUB_REFS(name, type) \
    static ULONG STDMETHODCALLTYPE name##_add(type* self) { (void)self; return 2; } \
    static ULONG STDMETHODCALLTYPE name##_release(type* self) { (void)self; return 1; }

#define EVENT(name, type, iface) \
    static iface* name##_handler; \
    static HRESULT STDMETHODCALLTYPE name##_add(type* self, iface* handler, \
            EventRegistrationToken* token) \
    { \
        (void)self; token->value = 1; name##_handler = handler; \
        handler->lpVtbl->AddRef(handler); return S_OK; \
    } \
    static HRESULT STDMETHODCALLTYPE name##_remove(type* self, EventRegistrationToken token) \
    { \
        (void)self; (void)token; name##_handler->lpVtbl->Release(name##_handler); \
        name##_handler = NULL; return S_OK; \
    }

EVENT(start, ICoreWebView2, ICoreWebView2NavigationStartingEventHandler)
EVENT(done, ICoreWebView2, ICoreWebView2NavigationCompletedEventHandler)
EVENT(process, ICoreWebView2, ICoreWebView2ProcessFailedEventHandler)
EVENT(message, ICoreWebView2, ICoreWebView2WebMessageReceivedEventHandler)
EVENT(got, ICoreWebView2Controller, ICoreWebView2FocusChangedEventHandler)
EVENT(lost, ICoreWebView2Controller, ICoreWebView2FocusChangedEventHandler)
EVENT(tab, ICoreWebView2Controller, ICoreWebView2MoveFocusRequestedEventHandler)

typedef struct fake_focus_args {
    ICoreWebView2MoveFocusRequestedEventArgs iface;
    COREWEBVIEW2_MOVE_FOCUS_REASON reason;
    BOOL handled;
} fake_focus_args;

static HRESULT STDMETHODCALLTYPE focus_reason(ICoreWebView2MoveFocusRequestedEventArgs* self,
    COREWEBVIEW2_MOVE_FOCUS_REASON* reason)
{ *reason = ((fake_focus_args*)self)->reason; return S_OK; }

static HRESULT STDMETHODCALLTYPE focus_handled(ICoreWebView2MoveFocusRequestedEventArgs* self,
    BOOL handled)
{ ((fake_focus_args*)self)->handled = handled; return S_OK; }

static ICoreWebView2MoveFocusRequestedEventArgsVtbl focus_args_vt = {
    .get_Reason = focus_reason, .put_Handled = focus_handled
};

static HRESULT STDMETHODCALLTYPE starting_id(ICoreWebView2NavigationStartingEventArgs* self, UINT64* id)
{ (void)self; *id = nav_id; return S_OK; }
static HRESULT STDMETHODCALLTYPE completed_id(ICoreWebView2NavigationCompletedEventArgs* self, UINT64* id)
{ (void)self; *id = nav_id; return S_OK; }
static HRESULT STDMETHODCALLTYPE completed_ok(ICoreWebView2NavigationCompletedEventArgs* self, BOOL* ok)
{ (void)self; *ok = TRUE; return S_OK; }
static ICoreWebView2NavigationStartingEventArgsVtbl starting_vt = {.get_NavigationId = starting_id};
static ICoreWebView2NavigationCompletedEventArgsVtbl completed_vt = {
    .get_NavigationId = completed_id, .get_IsSuccess = completed_ok
};

STUB_REFS(settings, ICoreWebView2Settings)
static HRESULT STDMETHODCALLTYPE settings_messages(ICoreWebView2Settings* self, BOOL enabled)
{ (void)self; (void)enabled; return S_OK; }
static ICoreWebView2SettingsVtbl settings_vt = {
    .Release = settings_release, .AddRef = settings_add, .put_IsWebMessageEnabled = settings_messages
};
static ICoreWebView2Settings settings = {&settings_vt};

STUB_REFS(view, ICoreWebView2)
static HRESULT STDMETHODCALLTYPE view_settings(ICoreWebView2* self, ICoreWebView2Settings** out)
{ (void)self; *out = &settings; return S_OK; }
static HRESULT STDMETHODCALLTYPE view_html(ICoreWebView2* self, LPCWSTR html)
{
    ICoreWebView2NavigationStartingEventArgs starting = {&starting_vt};
    ICoreWebView2NavigationCompletedEventArgs completed = {&completed_vt};
    (void)html;
    ++nav_id;
    ICoreWebView2NavigationStartingEventHandler_Invoke(start_handler, self, &starting);
    ICoreWebView2NavigationCompletedEventHandler_Invoke(done_handler, self, &completed);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE view_capture(ICoreWebView2* self,
    COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT format, IStream* stream,
    ICoreWebView2CapturePreviewCompletedHandler* handler)
{
    (void)self; (void)format;
    if (pending_capture) return E_UNEXPECTED;
    pending_capture = handler;
    capture_stream = stream;
    ICoreWebView2CapturePreviewCompletedHandler_AddRef(handler);
    IStream_AddRef(stream);
    return S_OK;
}
static ICoreWebView2Vtbl view_vt = {
    .AddRef = view_add, .Release = view_release, .get_Settings = view_settings,
    .NavigateToString = view_html, .CapturePreview = view_capture,
    .add_NavigationStarting = start_add, .remove_NavigationStarting = start_remove,
    .add_NavigationCompleted = done_add, .remove_NavigationCompleted = done_remove,
    .add_ProcessFailed = process_add, .remove_ProcessFailed = process_remove,
    .add_WebMessageReceived = message_add, .remove_WebMessageReceived = message_remove
};
static ICoreWebView2 view = {&view_vt};

STUB_REFS(controller, ICoreWebView2Controller)
static HRESULT STDMETHODCALLTYPE controller_view(ICoreWebView2Controller* self, ICoreWebView2** out)
{ (void)self; *out = &view; return S_OK; }
static HRESULT STDMETHODCALLTYPE controller_visible(ICoreWebView2Controller* self, BOOL visible)
{
    (void)self;
    ++visibility_writes;
    if (visible && fail_show) { fail_show = 0; return E_FAIL; }
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE controller_bounds(ICoreWebView2Controller* self, RECT value)
{
    (void)self;
    ++bounds_writes;
    if (fail_bounds) { fail_bounds = 0; return E_FAIL; }
    bounds = value;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE controller_position(ICoreWebView2Controller* self)
{
    (void)self;
    ++positions;
    if (fail_position) { fail_position = 0; return E_FAIL; }
    return GetWindowRect(host, &last_position) ? S_OK : E_FAIL;
}
static HRESULT STDMETHODCALLTYPE controller_move(ICoreWebView2Controller* self, COREWEBVIEW2_MOVE_FOCUS_REASON reason)
{
    if (reason != COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC || !IsWindowEnabled(host)) return E_FAIL;
    ++moves;
    SetFocus(host);
    if (got_handler) ICoreWebView2FocusChangedEventHandler_Invoke(got_handler, self, NULL);
    return GetFocus() == host ? S_OK : E_FAIL;
}
static HRESULT STDMETHODCALLTYPE controller_close(ICoreWebView2Controller* self)
{ (void)self; ++closes; return S_OK; }
static ICoreWebView2ControllerVtbl controller_vt = {
    .AddRef = controller_add, .Release = controller_release, .get_CoreWebView2 = controller_view,
    .put_IsVisible = controller_visible, .put_Bounds = controller_bounds,
    .NotifyParentWindowPositionChanged = controller_position,
    .MoveFocus = controller_move, .Close = controller_close,
    .add_GotFocus = got_add, .remove_GotFocus = got_remove,
    .add_LostFocus = lost_add, .remove_LostFocus = lost_remove,
    .add_MoveFocusRequested = tab_add, .remove_MoveFocusRequested = tab_remove
};
static ICoreWebView2Controller controller = {&controller_vt};

static HRESULT STDMETHODCALLTYPE make_controller(ICoreWebView2Environment* self, HWND parent,
    ICoreWebView2CreateCoreWebView2ControllerCompletedHandler* handler)
{
    (void)self;
    host = parent;
    return ICoreWebView2CreateCoreWebView2ControllerCompletedHandler_Invoke(handler, S_OK, &controller);
}
static ICoreWebView2EnvironmentVtbl environment_vt = {.CreateCoreWebView2Controller = make_controller};
static ICoreWebView2Environment environment = {&environment_vt};

__declspec(dllexport) HRESULT STDAPICALLTYPE GetAvailableCoreWebView2BrowserVersionString(
    PCWSTR folder, LPWSTR* version)
{
    (void)folder;
    *version = CoTaskMemAlloc(sizeof(L"1.0.0.0"));
    if (!*version) return E_OUTOFMEMORY;
    lstrcpyW(*version, L"1.0.0.0");
    return S_OK;
}

__declspec(dllexport) HRESULT STDAPICALLTYPE CreateCoreWebView2EnvironmentWithOptions(
    PCWSTR folder, PCWSTR profile, ICoreWebView2EnvironmentOptions* options,
    ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler* handler)
{
    (void)folder; (void)profile; (void)options;
    if (pending_environment) return E_UNEXPECTED;
    ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler_AddRef(handler);
    pending_environment = handler;
    return S_OK;
}

__declspec(dllexport) int fakeWebViewStep(int action, RECT* rect)
{
    if (action == 1 && pending_environment) {
        ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler* handler = pending_environment;
        pending_environment = NULL;
        ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler_Invoke(handler, S_OK, &environment);
        ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler_Release(handler);
        return 1;
    }
    if (action == 2 && pending_capture) {
        static const unsigned char png_signature[] = {137, 80, 78, 71, 13, 10, 26, 10};
        IStream_Write(capture_stream, png_signature, sizeof(png_signature), NULL);
        ICoreWebView2CapturePreviewCompletedHandler_Invoke(pending_capture, S_OK);
        ICoreWebView2CapturePreviewCompletedHandler_Release(pending_capture);
        IStream_Release(capture_stream);
        pending_capture = NULL;
        capture_stream = NULL;
        return 1;
    }
    if (action == 3 && rect) { *rect = bounds; return 1; }
    if (action == 4) return moves;
    if (action == 5) return closes;
    if (action == 6) return positions;
    if (action == 7) return bounds_writes;
    if (action == 8 && rect) { *rect = last_position; return positions != 0; }
    if (action == 9) { fail_position = 1; return 1; }
    if (action == 10) { fail_bounds = 1; return 1; }
    if (action == 11) { fail_show = 1; return 1; }
    if (action == 12) return visibility_writes;
    return 0;
}

__declspec(dllexport) int fakeWebViewFocusRequest(int forward)
{
    fake_focus_args args = {{&focus_args_vt}, forward ? COREWEBVIEW2_MOVE_FOCUS_REASON_NEXT :
        COREWEBVIEW2_MOVE_FOCUS_REASON_PREVIOUS, FALSE};
    if (!tab_handler || FAILED(ICoreWebView2MoveFocusRequestedEventHandler_Invoke(tab_handler,
            &controller, &args.iface))) return -1;
    return args.handled != FALSE;
}
