#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "xge.h"
#include "xui.h"
#include "src/xui/document/xui_webview_internal.h"

static xui_context context;
static xui_widget root, before, after, clip, view;
static int failures, checks, ready_events, closed_events, focus_events, pointer_events;
static int (*step)(int action, RECT* rect);
static int (*focus_request)(int forward);
static int (*capture_png)(xui_widget widget, xui_web_request* out);
static int (*request_state)(xui_web_request request);
static void (*request_release)(xui_web_request request);

#define REQUIRE(expr) do { if (!(expr)) { \
    fprintf(stderr, "Fixture failed at line %d: %s\n", __LINE__, #expr); return 2; \
} } while (0)

static void check(const char* name, int actual, int expected)
{
    printf("%s %s: actual=%d expected=%d\n", actual == expected ? "PASS" : "FAIL", name, actual, expected);
    ++checks;
    failures += actual != expected;
}

static void view_event(xui_widget widget, int event, int32_t error, void* user)
{
    (void)widget; (void)error; (void)user;
    ready_events += event == XUI_WEBVIEW_EVENT_READY;
    closed_events += event == XUI_WEBVIEW_EVENT_CLOSED;
}

static int app_event(xui_widget widget, const xui_event_t* event, void* user)
{
    (void)widget; (void)user;
    focus_events += event->iType == XUI_EVENT_FOCUS;
    pointer_events += event->iType == XUI_EVENT_POINTER_DOWN;
    return XUI_OK;
}

static int ordinary_widget(xui_widget* widget, xui_widget parent, xui_rect_t rect)
{
    return xuiWidgetCreate(context, widget) == XUI_OK && xuiWidgetSetRect(*widget, rect) == XUI_OK &&
        (!parent || xuiWidgetAddChild(parent, *widget) == XUI_OK);
}

static int fixture(void)
{
    xui_webview_desc_t desc = {.iSize = sizeof(desc), .onEvent = view_event};
    return xuiCreate(&context) == XUI_OK &&
        ordinary_widget(&root, NULL, (xui_rect_t){0, 0, 500, 320}) &&
        xuiSetRootWidget(context, root) == XUI_OK &&
        ordinary_widget(&before, root, (xui_rect_t){10, 10, 75, 30}) &&
        xuiWidgetSetFocusable(before, 1) == XUI_OK && xuiWidgetSetTabIndex(before, 1) == XUI_OK &&
        ordinary_widget(&clip, root, (xui_rect_t){110, 30, 125, 125}) &&
        xuiWidgetSetOverflow(clip, XUI_OVERFLOW_HIDDEN) == XUI_OK &&
        xuiWebViewCreate(context, &view, &desc) == XUI_OK &&
        xuiWidgetSetRect(view, (xui_rect_t){-20, 10, 210, 100}) == XUI_OK &&
        xuiWidgetSetTabIndex(view, 2) == XUI_OK && xuiWidgetAddChild(clip, view) == XUI_OK &&
        ordinary_widget(&after, root, (xui_rect_t){10, 60, 75, 30}) &&
        xuiWidgetSetFocusable(after, 1) == XUI_OK && xuiWidgetSetTabIndex(after, 3) == XUI_OK &&
        xuiLayout(context) == XUI_OK;
}

static int click(int x, int y)
{
    return xuiInputPointerDown(context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
        xuiInputPointerUp(context, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
        xuiDispatchPendingEvents(context) == XUI_OK;
}

static int tab_from_before(void)
{
    return xuiSetFocusWidget(context, before) == XUI_OK && xuiFocusNext(context, 1) == XUI_OK &&
        xuiDispatchPendingEvents(context) == XUI_OK;
}

static int update(void)
{
    return xuiLayout(context) == XUI_OK && xuiUpdate(context, .016f) == XUI_OK &&
        xuiDispatchPendingEvents(context) == XUI_OK;
}

static int disabled(void)
{
    REQUIRE(fixture());
    check("initialize without backend", xuiWebViewInitializeAsync(view), XUI_ERROR_UNSUPPORTED);
    check("unsupported leaves created state", xuiWebViewGetState(view), XUI_WEBVIEW_CREATED);
    REQUIRE(tab_from_before());
    check("unsupported view is skipped by Tab", xuiGetFocusWidget(context) == after, 1);
    REQUIRE(click(116, 45));
    check("placeholder click does not claim keyboard focus", xuiGetFocusWidget(context) == view, 0);
    REQUIRE(click(18, 68));
    check("ordinary sibling still receives pointer focus", xuiGetFocusWidget(context) == after, 1);
    REQUIRE(xuiWebViewClose(view) == XUI_OK && xuiWebViewClose(view) == XUI_OK);
    check("CLOSED emitted exactly once", closed_events, 1);
    REQUIRE(tab_from_before());
    check("closed view is skipped by Tab", xuiGetFocusWidget(context) == after, 1);
    REQUIRE(xuiDestroyChecked(context) == XUI_OK);
    return failures != 0;
}

static int native_cases(void)
{
    RECT rect;
    const RECT expected = {-20, 0, 190, 100};
    xui_web_request request = NULL, new_request = NULL;
    HWND parent = (HWND)xgePlatformNativeHandle();
    REQUIRE(parent && fixture());
    REQUIRE(xuiWebViewInitializeAsync(view) == XUI_OK);
    REQUIRE(tab_from_before());
    check("initializing view is skipped by Tab", xuiGetFocusWidget(context) == after, 1);
    REQUIRE(step(1, NULL) == 1 && ready_events == 1 && update());
    REQUIRE(step(3, &rect) == 1);
    check("partial clip retains full browser bounds and negative offset", EqualRect(&rect, &expected), 1);
    HWND host = FindWindowExW(parent, NULL, L"Static", NULL);
    REQUIRE(host && IsWindowVisible(host));
    REQUIRE(GetWindowRect(host, &rect));
    check("native child clips to the ancestor's visible width", rect.right - rect.left, 125);

    REQUIRE(xuiWidgetSetEventCallback(view, app_event, NULL) == XUI_OK);
    REQUIRE(xuiSetFocusWidget(context, before) == XUI_OK && xuiDispatchPendingEvents(context) == XUI_OK);
    SetFocus(parent);
    REQUIRE(click(116, 45));
    check("ordinary pointer reaches application callback", pointer_events, 1);
    check("focus reaches application callback", focus_events, 1);
    check("application callback does not replace native focus transfer", GetFocus() == host, 1);
    REQUIRE(xuiWebViewFocus(view) == XUI_OK && xuiWebViewFocus(view) == XUI_OK);
    check("repeat focus does not call the backend again", step(4, NULL), 1);
    REQUIRE(click(18, 68));
    check("ordinary sibling takes XUI focus", xuiGetFocusWidget(context) == after, 1);
    check("ordinary sibling returns native focus to the parent", GetFocus() == parent, 1);

    REQUIRE(xuiWebViewLoadHtml(view, "<p>test</p>", 11) == XUI_OK);
    REQUIRE(capture_png(view, &request) == XUI_OK && step(2, NULL) == 1);
    check("capture completes with stable geometry", request_state(request), XUI_WEB_REQUEST_COMPLETED);
    request_release(request);
    REQUIRE(capture_png(view, &request) == XUI_OK);
    REQUIRE(xuiWidgetSetVisible(clip, 0) == XUI_OK);
    REQUIRE(step(2, NULL) == 1);
    check("late completion before update after hide", request_state(request), XUI_WEB_REQUEST_CANCELLED);
    request_release(request);
    check("new capture rejected immediately after hide", capture_png(view, &new_request), XUI_ERROR_INVALID_STATE);
    if (new_request) { REQUIRE(step(2, NULL) == 1); request_release(new_request); }
    REQUIRE(update() && xuiWidgetSetVisible(clip, 1) == XUI_OK && update());

    REQUIRE(capture_png(view, &request) == XUI_OK);
    REQUIRE(xuiWidgetSetRect(view, (xui_rect_t){-23, 10, 213, 100}) == XUI_OK);
    REQUIRE(step(2, NULL) == 1);
    check("completion after resize but before host sync", request_state(request), XUI_WEB_REQUEST_CANCELLED);
    request_release(request);
    check("new capture rejected before host resize", capture_png(view, &new_request), XUI_ERROR_INVALID_STATE);
    if (new_request) { REQUIRE(step(2, NULL) == 1); request_release(new_request); }
    REQUIRE(update());

    REQUIRE(capture_png(view, &request) == XUI_OK);
    REQUIRE(xuiWidgetSetRect(view, (xui_rect_t){-25, 10, 220, 100}) == XUI_OK && update());
    REQUIRE(step(2, NULL) == 1);
    check("resize cancels previous viewport capture", request_state(request), XUI_WEB_REQUEST_CANCELLED);
    request_release(request);
    SetCapture(host);
    REQUIRE(GetCapture() == host);
    REQUIRE(xuiWidgetSetRect(view, (xui_rect_t){130, 10, 210, 100}) == XUI_OK && update());
    check("fully clipped native host is hidden", IsWindowVisible(host) != 0, 0);
    check("fully clipped native host releases mouse capture", GetCapture() == host, 0);
    if (GetCapture() == host) ReleaseCapture();
    REQUIRE(tab_from_before());
    check("fully clipped view is skipped by Tab", xuiGetFocusWidget(context) == after, 1);
    REQUIRE(xuiWidgetSetRect(view, (xui_rect_t){-20, 10, 210, 100}) == XUI_OK && update());
    REQUIRE(tab_from_before());
    check("restored viewport re-enters Tab order", xuiGetFocusWidget(context) == view, 1);
    SetCapture(host);
    REQUIRE(GetCapture() == host);
    REQUIRE(xuiWidgetSetEnabled(clip, 0) == XUI_OK && update());
    check("disabled native host releases mouse capture", GetCapture() == host, 0);
    if (GetCapture() == host) ReleaseCapture();
    REQUIRE(xuiWidgetSetEnabled(clip, 1) == XUI_OK && update());
    SetCapture(parent);
    REQUIRE(GetCapture() == parent);
    REQUIRE(xuiWidgetSetVisible(clip, 0) == XUI_OK && update());
    check("hiding WebView leaves unrelated parent capture intact", GetCapture() == parent, 1);
    if (GetCapture() == parent) ReleaseCapture();
    REQUIRE(xuiWidgetSetVisible(clip, 1) == XUI_OK && update());

    REQUIRE(capture_png(view, &request) == XUI_OK);
    REQUIRE(xuiWebViewClose(view) == XUI_OK && xuiWebViewClose(view) == XUI_OK);
    check("closing cancels pending capture", request_state(request), XUI_WEB_REQUEST_CANCELLED);
    check("backend controller is closed exactly once", step(5, NULL), 1);
    check("CLOSED emitted exactly once", closed_events, 1);
    REQUIRE(step(2, NULL) == 1);
    request_release(request);

    xui_widget initializing = NULL;
    xui_webview_desc_t late = {.iSize = sizeof(late), .onEvent = view_event};
    REQUIRE(xuiWebViewCreate(context, &initializing, &late) == XUI_OK);
    REQUIRE(xuiWidgetAddChild(clip, initializing) == XUI_OK);
    REQUIRE(xuiWebViewInitializeAsync(initializing) == XUI_OK);
    REQUIRE(xuiWebViewClose(initializing) == XUI_OK && step(1, NULL) == 1);
    check("late initialization does not resurrect closed view", xuiWebViewGetState(initializing), XUI_WEBVIEW_CLOSED);
    check("late initialization did not emit READY", ready_events, 1);
    check("no controller created after close during initialization", step(5, NULL), 1);
    REQUIRE(xuiDestroyChecked(context) == XUI_OK);
    return failures != 0;
}

static int move_window(HWND window, int dx, int dy)
{
    RECT rect;
    return GetWindowRect(window, &rect) && SetWindowPos(window, NULL,
        rect.left + dx, rect.top + dy, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static int start_position_fixture(HWND parent)
{
    REQUIRE(parent && fixture());
    REQUIRE(xuiWebViewInitializeAsync(view) == XUI_OK && step(1, NULL) == 1 && update());
    HWND host = FindWindowExW(parent, NULL, L"Static", NULL);
    REQUIRE(host);
    if (!IsWindowVisible(parent)) {
        check("hidden first frame keeps the native child hidden",
            (GetWindowLongPtrW(host, GWL_STYLE) & WS_VISIBLE) != 0, 0);
        check("hidden first frame does not publish a screen position", step(6, NULL), 0);
        check("hidden first frame cannot move focus into the browser",
            xuiWebViewFocus(view), XUI_ERROR_INVALID_STATE);
    }
    return 0;
}

static int position_cases(void)
{
    HWND parent = (HWND)xgePlatformNativeHandle();
    RECT original, shifted, reported;
    xui_web_request request = NULL;
    xui_accessible_node_t node = {.iSize = sizeof(node)};
    int positions, bounds_writes;
    REQUIRE(parent && IsWindowVisible(parent));
    if (!context) REQUIRE(start_position_fixture(parent) == 0);
    else REQUIRE(update());
    HWND host = FindWindowExW(parent, NULL, L"Static", NULL);
    REQUIRE(host && IsWindowVisible(host) && GetWindowRect(host, &original));
    check("first sync notifies the new controller of its screen position", step(6, NULL), 1);
    REQUIRE(xuiWidgetSetAccessibleName(view, "Offline Web content") == XUI_OK);
    REQUIRE(tab_from_before() && GetFocus() == host);
    REQUIRE(xuiWidgetGetAccessibleNode(view, 0, &node) == XUI_OK);
    check("XUI exposes one embedded-object node", xuiWidgetGetAccessibleNodeCount(view) == 1 &&
        node.iRole == XUI_ACCESSIBLE_ROLE_EMBEDDED_OBJECT, 1);
    check("embedded-object node carries the accessible name and focus", node.sName &&
        strcmp(node.sName, "Offline Web content") == 0 &&
        (node.iState & (XUI_ACCESSIBLE_STATE_FOCUSABLE | XUI_ACCESSIBLE_STATE_FOCUSED)) ==
            (XUI_ACCESSIBLE_STATE_FOCUSABLE | XUI_ACCESSIBLE_STATE_FOCUSED), 1);
    REQUIRE(xuiWebViewLoadHtml(view, "<p>test</p>", 11) == XUI_OK);
    REQUIRE(capture_png(view, &request) == XUI_OK);
    positions = step(6, NULL);
    bounds_writes = step(7, NULL);
    REQUIRE(move_window(parent, 13, 17) && update() && GetWindowRect(host, &shifted));
    REQUIRE(shifted.left - original.left == 13 && shifted.top - original.top == 17);
    check("top-level move notifies WebView exactly once", step(6, NULL) - positions, 1);
    check("backend sees the host at its new screen position", step(8, &reported) &&
        EqualRect(&shifted, &reported), 1);
    check("top-level move leaves browser bounds untouched", step(7, NULL) - bounds_writes, 0);
    check("top-level move preserves XUI and native focus", xuiGetFocusWidget(context) == view &&
        GetFocus() == host, 1);
    REQUIRE(step(2, NULL) == 1);
    check("top-level move preserves an in-flight PNG request", request_state(request), XUI_WEB_REQUEST_COMPLETED);
    request_release(request);

    positions = step(6, NULL);
    for (int i = 0; i < 256; ++i) REQUIRE(xuiUpdate(context, .016f) == XUI_OK);
    check("256 idle updates send no position notifications", step(6, NULL) - positions, 0);
    check("256 idle updates write no browser bounds", step(7, NULL) - bounds_writes, 0);
    REQUIRE(xuiWidgetSetRect(clip, (xui_rect_t){110, 30, 120, 125}) == XUI_OK && update());
    REQUIRE(GetWindowRect(host, &shifted) && shifted.right - shifted.left == 120);
    check("clip-width-only change sends no position notification", step(6, NULL) - positions, 0);
    check("clip-width-only change does not resize the browser", step(7, NULL) - bounds_writes, 0);

    positions = step(6, NULL);
    REQUIRE(xuiWidgetSetRect(clip, (xui_rect_t){118, 30, 120, 125}) == XUI_OK && update());
    check("child host movement still notifies WebView exactly once", step(6, NULL) - positions, 1);
    REQUIRE(GetWindowRect(host, &shifted));
    check("backend receives the child host's updated screen position", step(8, &reported) &&
        EqualRect(&shifted, &reported), 1);

    positions = step(6, NULL);
    REQUIRE(step(9, NULL) == 1 && move_window(parent, -9, 7) && update());
    check("failed notification is attempted once in the move frame", step(6, NULL) - positions, 1);
    check("failed notification reports the backend error", xuiWebViewGetNativeError(view) == (int32_t)E_FAIL, 1);
    REQUIRE(update());
    check("failed notification is retried at the same position", step(6, NULL) - positions, 2);
    REQUIRE(update());
    check("successful retry is not repeated", step(6, NULL) - positions, 2);
    check("retry does not write unchanged browser bounds", step(7, NULL) - bounds_writes, 0);

    positions = step(6, NULL);
    REQUIRE(xuiWidgetSetVisible(clip, 0) == XUI_OK && update());
    REQUIRE(xuiWidgetGetAccessibleNode(view, 0, &node) == XUI_OK);
    check("hidden embedded object is offscreen and not focused", (node.iState &
        (XUI_ACCESSIBLE_STATE_OFFSCREEN | XUI_ACCESSIBLE_STATE_FOCUSABLE | XUI_ACCESSIBLE_STATE_FOCUSED)) ==
            XUI_ACCESSIBLE_STATE_OFFSCREEN, 1);
    REQUIRE(move_window(parent, 11, -12) && update());
    check("hidden host defers position notification", step(6, NULL) - positions, 0);
    REQUIRE(xuiWidgetSetVisible(clip, 1) == XUI_OK && update());
    check("restored host reports latest position once", step(6, NULL) - positions, 1);
    positions = step(6, NULL);
    REQUIRE(xuiWebViewClose(view) == XUI_OK && move_window(parent, -15, -12) && update());
    check("closed host receives no movement updates", step(6, NULL) - positions, 0);
    check("backend controller closed exactly once", step(5, NULL), 1);
    REQUIRE(xuiDestroyChecked(context) == XUI_OK);
    return failures != 0;
}

static int boundary_cases(void)
{
    HWND parent = (HWND)xgePlatformNativeHandle();
    POINT point = {116, 45};
    const UINT hit_flags = CWP_SKIPINVISIBLE | CWP_SKIPDISABLED;
    const xui_rect_t normal = {-20, 10, 210, 100};
    int visibility_writes, bounds_writes;
    REQUIRE(parent && fixture());
    REQUIRE(xuiWebViewInitializeAsync(view) == XUI_OK && update());
    HWND host = FindWindowExW(parent, NULL, L"Static", NULL);
    REQUIRE(host && IsWindowVisible(parent));
    check("pending controller does not show a native child", IsWindowVisible(host) != 0, 0);
    check("pending controller leaves the client point to XUI", ChildWindowFromPointEx(parent, point, hit_flags) == parent, 1);

    REQUIRE(step(11, NULL) == 1 && step(1, NULL) == 1);
    check("failed first show keeps the native child hidden", IsWindowVisible(host) != 0, 0);
    check("failed first show leaves the client point to XUI", ChildWindowFromPointEx(parent, point, hit_flags) == parent, 1);
    check("failed first show records its backend error", xuiWebViewGetNativeError(view) == (int32_t)E_FAIL, 1);
    REQUIRE(tab_from_before());
    check("failed first show does not enter Tab order", xuiGetFocusWidget(context) == after, 1);
    REQUIRE(update());
    check("successful show retry restores the native hit", ChildWindowFromPointEx(parent, point, hit_flags) == host, 1);
    check("controller readiness is emitted once", ready_events, 1);

    REQUIRE(tab_from_before() && GetFocus() == host);
    check("browser Tab reaches the next XUI widget", focus_request(1), 1);
    check("forward Tab returns native focus to XUI", xuiGetFocusWidget(context) == after && GetFocus() == parent, 1);
    REQUIRE(xuiDispatchPendingEvents(context) == XUI_OK && tab_from_before() && GetFocus() == host);
    check("browser Shift+Tab reaches the previous XUI widget", focus_request(0), 1);
    check("reverse Tab returns native focus to XUI", xuiGetFocusWidget(context) == before && GetFocus() == parent, 1);

    REQUIRE(xuiDispatchPendingEvents(context) == XUI_OK && tab_from_before() && GetFocus() == host);
    SetFocus(parent);
    REQUIRE(GetFocus() == parent);
    check("late browser Tab after native focus leaves is unhandled", focus_request(1), 0);
    check("late native request does not advance XUI focus", xuiGetFocusWidget(context) == view, 1);
    REQUIRE(xuiDispatchPendingEvents(context) == XUI_OK && tab_from_before() && GetFocus() == host);
    REQUIRE(xuiSetFocusWidget(context, after) == XUI_OK && GetFocus() == host);
    check("late browser Shift+Tab after logical handoff is unhandled", focus_request(0), 0);
    check("late logical request does not steal the new XUI focus", xuiGetFocusWidget(context) == after, 1);

    REQUIRE(xuiDispatchPendingEvents(context) == XUI_OK && tab_from_before() && GetFocus() == host);
    REQUIRE(xuiWidgetSetRect(view, (xui_rect_t){-20, 10, 220, 100}) == XUI_OK && xuiLayout(context) == XUI_OK);
    check("browser Tab from stale controller geometry is unhandled", focus_request(1), 0);
    check("stale geometry request does not advance XUI focus", xuiGetFocusWidget(context) == view, 1);
    REQUIRE(xuiWidgetSetRect(view, normal) == XUI_OK && update());

    REQUIRE(tab_from_before() && GetFocus() == host);
    SetCapture(host);
    REQUIRE(GetCapture() == host && step(10, NULL) == 1);
    REQUIRE(xuiWidgetSetRect(view, (xui_rect_t){-20, 10, 230, 100}) == XUI_OK && update());
    check("failed bounds write hides the stale child", IsWindowVisible(host) != 0, 0);
    check("failed bounds write leaves the client point to XUI", ChildWindowFromPointEx(parent, point, hit_flags) == parent, 1);
    check("failed bounds write releases native capture", GetCapture() == host, 0);
    check("failed bounds write clears native and XUI focus", GetFocus() == parent && xuiGetFocusWidget(context) == NULL, 1);
    REQUIRE(tab_from_before());
    check("out-of-sync view is skipped by Tab", xuiGetFocusWidget(context) == after, 1);
    REQUIRE(update());
    check("successful bounds retry restores the clipped native hit", ChildWindowFromPointEx(parent, point, hit_flags) == host, 1);
    REQUIRE(tab_from_before());
    check("successful bounds retry restores XUI and native focus eligibility", GetFocus() == host && xuiGetFocusWidget(context) == view, 1);
    if (GetCapture() == host) ReleaseCapture();

    visibility_writes = step(12, NULL);
    bounds_writes = step(7, NULL);
    for (int i = 0; i < 256; ++i) REQUIRE(xuiUpdate(context, .016f) == XUI_OK);
    check("256 idle updates make no visibility writes", step(12, NULL) - visibility_writes, 0);
    check("256 idle updates make no bounds writes after retry", step(7, NULL) - bounds_writes, 0);

    ShowWindow(parent, SW_HIDE);
    REQUIRE(!IsWindowVisible(parent) && update());
    REQUIRE(xuiWidgetSetVisible(clip, 0) == XUI_OK && update());
    check("clipping under a hidden native parent clears child WS_VISIBLE",
        (GetWindowLongPtrW(host, GWL_STYLE) & WS_VISIBLE) != 0, 0);
    ShowWindow(parent, SW_SHOWNA);
    REQUIRE(IsWindowVisible(parent));
    check("native parent reshow does not expose a clipped child before XUI updates",
        ChildWindowFromPointEx(parent, point, hit_flags) == parent, 1);
    REQUIRE(xuiWidgetSetVisible(clip, 1) == XUI_OK && update());
    check("XUI visibility restoration shows the clipped viewport again",
        ChildWindowFromPointEx(parent, point, hit_flags) == host, 1);

    REQUIRE(xuiWebViewClose(view) == XUI_OK);
    check("closed native child is destroyed", IsWindow(host) != 0, 0);
    check("closed native child leaves the client point to XUI", ChildWindowFromPointEx(parent, point, hit_flags) == parent, 1);
    REQUIRE(xuiDestroyChecked(context) == XUI_OK);
    return failures != 0;
}

static int host_visibility_cases(int minimize)
{
    HWND parent = (HWND)xgePlatformNativeHandle();
    POINT point = {116, 45};
    const UINT hit_flags = CWP_SKIPINVISIBLE | CWP_SKIPDISABLED;
    xui_web_request request = NULL, rejected = NULL;
    int positions, visibility_writes, bounds_writes;
    REQUIRE(parent && IsWindowVisible(parent) && fixture());
    REQUIRE(xuiWebViewInitializeAsync(view) == XUI_OK && step(1, NULL) == 1 && update());
    HWND host = FindWindowExW(parent, NULL, L"Static", NULL);
    REQUIRE(host && ChildWindowFromPointEx(parent, point, hit_flags) == host);
    HWND browser_child = CreateWindowExW(0, L"Static", NULL, WS_CHILD | WS_VISIBLE,
        0, 0, 20, 20, host, NULL, NULL, NULL);
    REQUIRE(browser_child && tab_from_before() && GetFocus() == host);
    REQUIRE(xuiWebViewLoadHtml(view, "<p>test</p>", 11) == XUI_OK);
    REQUIRE(capture_png(view, &request) == XUI_OK);

    ShowWindow(parent, minimize ? SW_MINIMIZE : SW_HIDE);
    if (minimize) {
        REQUIRE(IsIconic(parent) && IsWindowVisible(parent));
        check("minimized parent rejects direct WebView focus before sync",
            xuiWebViewFocus(view), XUI_ERROR_INVALID_STATE);
    } else {
        REQUIRE(!IsWindowVisible(parent));
    }
    REQUIRE(xuiWidgetGetVisible(clip));
    /* Model capture owned by a browser descendant on the host thread. */
    SetCapture(browser_child);
    REQUIRE(GetCapture() == browser_child);
    positions = step(6, NULL);
    visibility_writes = step(12, NULL);
    bounds_writes = step(7, NULL);
    REQUIRE(update());
    check("native parent hide clears child WS_VISIBLE", (GetWindowLongPtrW(host, GWL_STYLE) & WS_VISIBLE) != 0, 0);
    check("native parent hide hides the controller once", step(12, NULL) - visibility_writes, 1);
    check("native parent hide releases descendant mouse capture", GetCapture() == browser_child, 0);
    if (GetCapture() == browser_child) ReleaseCapture();
    check("native parent hide clears WebView logical focus", xuiGetFocusWidget(context) == NULL, 1);
    check("native parent hide leaves no native focus in WebView", GetFocus() != host && GetFocus() != browser_child, 1);
    check("native parent hide cancels PNG before backend completion", request_state(request), XUI_WEB_REQUEST_CANCELLED);
    check("native parent hide rejects a new PNG", capture_png(view, &rejected), XUI_ERROR_INVALID_STATE);
    check("rejected PNG leaves output empty", rejected == NULL, 1);
    REQUIRE(tab_from_before());
    check("WebView is skipped by Tab while native parent is hidden", xuiGetFocusWidget(context) == after, 1);
    REQUIRE(xuiSetFocusWidget(context, after) == XUI_OK && xuiDispatchPendingEvents(context) == XUI_OK);
    if (!minimize) REQUIRE(move_window(parent, 13, 17));
    for (int i = 0; i < 32; ++i) REQUIRE(update());
    check("moving the hidden parent defers the position notification", step(6, NULL) - positions, 0);
    check("hidden updates do not repeat the controller hide", step(12, NULL) - visibility_writes, 1);
    check("native parent hide does not rewrite unchanged browser bounds", step(7, NULL) - bounds_writes, 0);

    ShowWindow(parent, minimize ? SW_RESTORE : SW_SHOWNA);
    REQUIRE(IsWindowVisible(parent) && !IsIconic(parent));
    if (minimize) REQUIRE(move_window(parent, 13, 17));
    check("native parent reshow does not expose child before sync", ChildWindowFromPointEx(parent, point, hit_flags) == parent, 1);
    REQUIRE(update());
    check("resync restores the native hit", ChildWindowFromPointEx(parent, point, hit_flags) == host, 1);
    check("resync shows the controller once", step(12, NULL) - visibility_writes, 2);
    check("resync reports the deferred position once", step(6, NULL) - positions, 1);
    check("resync does not steal the sibling's logical focus", xuiGetFocusWidget(context) == after, 1);
    REQUIRE(step(2, NULL) == 1);
    check("late completion after reshow leaves old PNG cancelled", request_state(request), XUI_WEB_REQUEST_CANCELLED);
    request_release(request);
    if (rejected) request_release(rejected);
    REQUIRE(tab_from_before());
    check("resync restores Tab and native focus eligibility", xuiGetFocusWidget(context) == view && GetFocus() == host, 1);
    REQUIRE(capture_png(view, &request) == XUI_OK && step(2, NULL) == 1);
    check("new PNG completes after resync", request_state(request), XUI_WEB_REQUEST_COMPLETED);
    request_release(request);
    check("reshow does not emit a second READY", ready_events, 1);
    REQUIRE(xuiWebViewClose(view) == XUI_OK && xuiDestroyChecked(context) == XUI_OK);
    return failures != 0;
}

static int host_hide_cases(void)
{
    return host_visibility_cases(0);
}

static int host_minimize_cases(void)
{
    return host_visibility_cases(1);
}

static WNDPROC observed_host_proc;
static xui_web_request observed_capture;
static int observed_hidden, observed_disarmed;

static LRESULT CALLBACK observe_host_hide(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
    if (message == WM_SHOWWINDOW && !wp && observed_capture) {
        observed_hidden++;
        observed_disarmed += request_state(observed_capture) == XUI_WEB_REQUEST_CANCELLED &&
            xuiWebViewFocus(view) == XUI_ERROR_INVALID_STATE;
    }
    return CallWindowProcW(observed_host_proc, window, message, wp, lp);
}

static int host_between_updates_cases(void)
{
    HWND parent = (HWND)xgePlatformNativeHandle();
    POINT point = {116, 45};
    const UINT hit_flags = CWP_SKIPINVISIBLE | CWP_SKIPDISABLED;
    xui_web_request request = NULL, rejected = NULL;
    REQUIRE(parent && IsWindowVisible(parent) && fixture());
    REQUIRE(xuiWebViewInitializeAsync(view) == XUI_OK && step(1, NULL) == 1 && update());
    HWND host = FindWindowExW(parent, NULL, L"Static", NULL);
    REQUIRE(host && ChildWindowFromPointEx(parent, point, hit_flags) == host);
    REQUIRE(xuiWebViewLoadHtml(view, "<p>test</p>", 11) == XUI_OK);
    observed_host_proc = (WNDPROC)SetWindowLongPtrW(host, GWLP_WNDPROC, (LONG_PTR)observe_host_hide);
    REQUIRE(observed_host_proc);

    for (int use_position = 0; use_position <= 1; ++use_position) {
        puts(use_position ? "SetWindowPos hide/show:" : "ShowWindow hide/show:");
        REQUIRE(tab_from_before() && GetFocus() == host);
        REQUIRE(capture_png(view, &request) == XUI_OK);
        observed_capture = request;
        observed_hidden = observed_disarmed = 0;
        int positions = step(6, NULL), bounds_writes = step(7, NULL), visibility_writes = step(12, NULL);
        UINT flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE;

        int stale_hits = 0;
        for (int i = 0; i < 3; ++i) {
            if (use_position) REQUIRE(SetWindowPos(parent, NULL, 0, 0, 0, 0, flags | SWP_HIDEWINDOW));
            else ShowWindow(parent, SW_HIDE);
            REQUIRE(!IsWindowVisible(parent));
            if (use_position) REQUIRE(SetWindowPos(parent, NULL, 0, 0, 0, 0, flags | SWP_SHOWWINDOW));
            else ShowWindow(parent, SW_SHOWNA);
            REQUIRE(IsWindowVisible(parent));
            stale_hits += ChildWindowFromPointEx(parent, point, hit_flags) != parent;
        }
        observed_capture = NULL;
        check("three hide/show cycles expose no stale native hits before update", stale_hits, 0);
        check("child hide reentrancy sees capture and focus disarmed, exactly once",
            observed_hidden == 1 && observed_disarmed == 1, 1);
        check("hide cancels the pending PNG before the backend replies", request_state(request),
            XUI_WEB_REQUEST_CANCELLED);
        REQUIRE(step(2, NULL) == 1);
        check("PNG completion cannot cross a hide/show between updates", request_state(request),
            XUI_WEB_REQUEST_CANCELLED);
        request_release(request);
        check("new PNG is rejected until the restored viewport is synchronized",
            capture_png(view, &rejected), XUI_ERROR_INVALID_STATE);
        if (rejected) { REQUIRE(step(2, NULL) == 1); request_release(rejected); rejected = NULL; }
        check("direct native focus is rejected until sync", xuiWebViewFocus(view), XUI_ERROR_INVALID_STATE);
        check("native notifications do not write controller visibility", step(12, NULL) - visibility_writes, 0);

        REQUIRE(xuiSetFocusWidget(context, after) == XUI_OK && xuiDispatchPendingEvents(context) == XUI_OK);
        REQUIRE(update());
        check("next update restores the native hit", ChildWindowFromPointEx(parent, point, hit_flags) == host, 1);
        check("next update does not steal sibling focus", xuiGetFocusWidget(context) == after, 1);
        check("next update hides and shows the controller once", step(12, NULL) - visibility_writes, 2);
        check("unchanged restored geometry is not rewritten",
            (step(6, NULL) - positions) + (step(7, NULL) - bounds_writes), 0);
        REQUIRE(capture_png(view, &request) == XUI_OK && step(2, NULL) == 1);
        check("new PNG completes after synchronization", request_state(request), XUI_WEB_REQUEST_COMPLETED);
        request_release(request);
    }
    REQUIRE(xuiWebViewClose(view) == XUI_OK && xuiDestroyChecked(context) == XUI_OK);
    ShowWindow(parent, SW_HIDE);
    ShowWindow(parent, SW_SHOWNA);
    check("retired WebView does not reappear when the parent shows", IsWindow(host) != 0, 0);
    return failures != 0;
}

static int parent_destroy_cases(void)
{
    HWND parent = (HWND)xgePlatformNativeHandle();
    xui_web_request request = NULL;
    REQUIRE(parent && fixture());
    REQUIRE(xuiWebViewInitializeAsync(view) == XUI_OK && step(1, NULL) == 1 && update());
    HWND host = FindWindowExW(parent, NULL, L"Static", NULL);
    REQUIRE(host && IsWindowVisible(host));
    REQUIRE(xuiWebViewLoadHtml(view, "<p>test</p>", 11) == XUI_OK);
    REQUIRE(capture_png(view, &request) == XUI_OK);

    REQUIRE(DestroyWindow(parent));
    check("parent teardown destroys the child HWND", !IsWindow(host), 1);
    REQUIRE(step(2, NULL) == 1);
    check("capture cannot complete after native parent teardown", request_state(request), XUI_WEB_REQUEST_CANCELLED);
    request_release(request);
    check("WebView still closes after the native parent is gone", xuiWebViewClose(view), XUI_OK);
    check("controller closes exactly once", step(5, NULL), 1);
    check("CLOSED emitted exactly once", closed_events, 1);
    REQUIRE(xuiDestroyChecked(context) == XUI_OK);
    return failures != 0;
}

typedef struct native_run_t {
    int (*cases)(void);
    int result;
    int deferred;
} native_run_t;

static int native_frame(void* result)
{
    native_run_t* run = result;
    HWND parent = (HWND)xgePlatformNativeHandle();
    /* A pre-existing UIA client delays ShowWindow until the first frame
     * returns. Exercise controller creation while hidden in the position
     * scenario, then require a visible host on the very next frame. */
    if (parent && !IsWindowVisible(parent) && !run->deferred) {
        run->deferred = 1;
        if (run->cases != position_cases || start_position_fixture(parent) == 0) return XGE_OK;
    } else if (parent && IsWindowVisible(parent)) {
        run->result = run->cases();
    } else {
        fprintf(stderr, "WebView host not visible after startup\n");
    }
    xgeQuit();
    return XGE_OK;
}

static int native_main(int argc, char** argv)
{
    HMODULE fake = GetModuleHandleW(L"WebView2Loader.dll");
    HMODULE dll = GetModuleHandleW(L"xge.dll");
    REQUIRE(fake && dll);
    step = (void*)GetProcAddress(fake, "fakeWebViewStep");
    focus_request = (void*)GetProcAddress(fake, "fakeWebViewFocusRequest");
    capture_png = (void*)GetProcAddress(dll, "xuiWebViewCapturePngAsync");
    request_state = (void*)GetProcAddress(dll, "xuiWebRequestGetState");
    request_release = (void*)GetProcAddress(dll, "xuiWebRequestRelease");
    REQUIRE(step && capture_png && request_state && request_release);
    xge_desc_t desc = {.iWidth = 500, .iHeight = 320, .sTitle = "WebView fake backend audit",
        .iRunMode = XGE_RUN_GAME_LOOP, .iTargetFPS = 60};
    REQUIRE(xgeInit(&desc) == XGE_OK);
    int (*cases)(void) = native_cases;
    if (argc == 2 && strcmp(argv[1], "position") == 0) cases = position_cases;
    if (argc == 2 && strcmp(argv[1], "host-visibility") == 0) cases = host_hide_cases;
    if (argc == 2 && strcmp(argv[1], "host-minimize") == 0) cases = host_minimize_cases;
    if (argc == 2 && strcmp(argv[1], "host-between-updates") == 0) cases = host_between_updates_cases;
    if (argc == 2 && strcmp(argv[1], "host-parent-destroy") == 0) cases = parent_destroy_cases;
    if (argc == 2 && strcmp(argv[1], "boundary") == 0) {
        REQUIRE(focus_request);
        cases = boundary_cases;
    }
    native_run_t run = {.cases = cases, .result = 2};
    xgeRun(native_frame, &run);
    xgeUnit();
    printf("WebView audit: %d passed, %d failed\n", checks - failures, failures);
    return run.result;
}

int main(int argc, char** argv)
{
    if (argc == 2 && strcmp(argv[1], "disabled") == 0) {
        int result = disabled();
        printf("WebView audit: %d passed, %d failed\n", checks - failures, failures);
        return result;
    }
    char name[64];
    HDESK original = GetThreadDesktop(GetCurrentThreadId());
    snprintf(name, sizeof(name), "XUI-WebView-Audit-%lu", GetCurrentProcessId());
    HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
    if (!desktop || !SetThreadDesktop(desktop)) {
        fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
        if (desktop) CloseDesktop(desktop);
        return 2;
    }
    int result = native_main(argc, argv);
    SetThreadDesktop(original);
    CloseDesktop(desktop);
    return result;
}
