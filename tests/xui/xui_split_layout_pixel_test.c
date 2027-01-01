#include "src/xui/core/xui_internal.h"
#include "xui_test_recorder.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int checks, failures;
#define CHECK(e) do { ++checks; if (!(e)) { if (failures < 12) { printf("FAIL %d: %s\n", __LINE__, #e); } ++failures; } } while (0)
static xui_rect_t pixels(float x, float y, float w, float h)
{
    int l = (int)floorf(x + .5f), t = (int)floorf(y + .5f);
    return (xui_rect_t){l, t, (int)floorf(x + w + .5f) - l, (int)floorf(y + h + .5f) - t};
}
static int same(xui_rect_t a, xui_rect_t b)
{
    return a.fX == b.fX && a.fY == b.fY && a.fW == b.fW && a.fH == b.fH;
}
static xui_rect_t centered(xui_rect_t r, int vertical, float size)
{
    return vertical ? pixels(r.fX + (r.fW - size) * .5f, r.fY, size, r.fH) :
        pixels(r.fX, r.fY + (r.fH - size) * .5f, r.fW, size);
}
static xui_surface tracked;
static xui_rect_t srcSeen, dstSeen;
static int copies;
static xui_surface_draw_to_proc copyOriginal;
static int copy_capture(xui_test_hooks p, xui_surface target, xui_surface source,
    xui_rect_t src, xui_rect_t dst, uint32_t color, uint32_t flags)
{
    if (source == tracked) { srcSeen = src; dstSeen = dst; ++copies; }
    return copyOriginal(p, target, source, src, dst, color, flags);
}
static int live_input(xui_widget w, xui_draw_context draw, uint32_t state, void* user)
{
    (void)draw;
    (void)state;
    *(uint32_t*)user = xuiWidgetGetInputState(w);
    return XUI_OK;
}
static void geometry(int vertical, int odd, int offset)
{
    xui_test_recorder_t p;
    xui_context c = NULL;
    xui_widget root, parent, split, divider;
    xui_surface target = NULL;
    xui_split_layout_desc_t d;
    xui_rect_t layout, visual, hit, world, clipped, shadow, final;
    int x, y, dx = vertical ? 14 : 0, dy = vertical ? 0 : -12;
    xuiTestRecorderInit(&p);
    copyOriginal = p.hooks.surfaceDrawTo;
    p.hooks.surfaceDrawTo = copy_capture;
    CHECK(xuiTestCreate(&p.hooks, NULL, &c) == XUI_OK);
    CHECK(xuiSetViewportSize(c, 400, 300) == XUI_OK);
    CHECK(xuiWidgetCreate(c, &root) == XUI_OK);
    CHECK(xuiSetRootWidget(c, root) == XUI_OK);
    CHECK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK);
    CHECK(xuiWidgetCreate(c, &parent) == XUI_OK);
    CHECK(xuiWidgetAddChild(root, parent) == XUI_OK);
    CHECK(xuiWidgetSetLayoutType(parent, XUI_LAYOUT_MANUAL) == XUI_OK);
    CHECK(xuiWidgetSetOverflow(parent, XUI_OVERFLOW_HIDDEN) == XUI_OK);
    CHECK(xuiWidgetSetRect(parent, (xui_rect_t){offset, offset, 380, 260}) == XUI_OK);
    memset(&d, 0, sizeof(d));
    d.iSize = sizeof(d);
    d.iOrientation = vertical ? XUI_ORIENTATION_VERTICAL : XUI_ORIENTATION_HORIZONTAL;
    d.iPaneCount = 2;
    d.fDividerSize = 5.75f;
    d.fDividerVisualSize = 2.5f;
    d.fDividerHitSize = 11.75f;
    CHECK(xuiSplitLayoutCreate(c, &split, &d) == XUI_OK);
    CHECK(xuiWidgetAddChild(parent, split) == XUI_OK);
    CHECK(xuiWidgetSetRect(split, (xui_rect_t){5, 7, 320 + odd, 190 + odd}) == XUI_OK);
    CHECK(xuiSplitLayoutSetPaneMode(split, 0, XUI_SPLIT_PANE_FIXED) == XUI_OK);
    CHECK(xuiSplitLayoutSetPaneFixedSize(split, 0, 89.25f) == XUI_OK);
    CHECK(xuiSplitLayoutSetPaneMinSize(split, 0, 80.75f) == XUI_OK);
    CHECK(xuiLayout(c) == XUI_OK);
    layout = xuiSplitLayoutGetDividerLayoutRect(split, 0);
    visual = centered(layout, vertical, 2.5f);
    hit = centered(layout, vertical, 11.75f);
    CHECK(same(xuiSplitLayoutGetDividerVisualRect(split, 0), visual));
    CHECK(same(xuiSplitLayoutGetDividerHitRect(split, 0), hit));
    divider = xuiWidgetGetLastChild(split);
    CHECK(same(xuiWidgetGetRect(divider), layout));
    CHECK(xuiTestSurfaceCreate(&p, &target, 400, 300, XUI_SURFACE_USAGE_TARGET) == XUI_OK);
    CHECK(xuiRenderPrepare(c) == XUI_OK);
    tracked = xuiWidgetGetCacheSurface(divider, xuiWidgetGetInputState(divider));
    CHECK(tracked != NULL);
    CHECK(same(xuiTestSurfaceGetLastRect(tracked),
        (xui_rect_t){visual.fX - layout.fX, visual.fY - layout.fY, visual.fW, visual.fH}));
    world = xuiWidgetGetWorldRect(divider);
    clipped = world;
    if (clipped.fX < 0) { clipped.fW += clipped.fX; clipped.fX = 0; }
    if (clipped.fY < 0) { clipped.fH += clipped.fY; clipped.fY = 0; }
    copies = 0;
    CHECK(xuiRender(c, target, NULL, 0) == XUI_OK);
    CHECK(copies > 0 && same(dstSeen, clipped));
    CHECK(same(srcSeen, (xui_rect_t){clipped.fX - world.fX, clipped.fY - world.fY, clipped.fW, clipped.fH}));
    CHECK(xuiHitTest(c, -1, 100, XUI_WIDGET_HIT_DEFAULT) == NULL);
    x = world.fX + world.fW / 2;
    y = world.fY + world.fH / 2;
    /* The first pixel beyond the expanded hit rectangle belongs to the pane. */
    int edgeX = vertical ? world.fX - layout.fX + hit.fX + hit.fW : x;
    int edgeY = vertical ? y : world.fY - layout.fY + hit.fY + hit.fH;
    int cursor = vertical ? XUI_CURSOR_RESIZE_EW : XUI_CURSOR_RESIZE_NS;
    CHECK(xuiQueryCursor(c, edgeX - vertical, edgeY - !vertical) == cursor);
    CHECK(xuiQueryCursor(c, edgeX, edgeY) != cursor);
    CHECK(xuiInputPointerMove(c, edgeX, edgeY, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
    CHECK(xuiSplitLayoutGetHoverDivider(split) == -1);
    CHECK(xuiInputPointerDown(c, edgeX, edgeY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK && !xuiGetPointerCapture(c));
    CHECK(xuiInputPointerUp(c, edgeX, edgeY, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
    CHECK(xuiInputPointerDown(c, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK);
    CHECK(xuiSplitLayoutGetActiveDivider(split) == 0);
    CHECK(xuiInputPointerMove(c, x + dx, y + dy, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK);
    shadow = xuiSplitLayoutGetShadowRect(split);
    CHECK(same(layout, xuiSplitLayoutGetDividerLayoutRect(split, 0)));
    CHECK(xuiInputPointerUp(c, x + dx, y + dy, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK);
    CHECK(xuiLayout(c) == XUI_OK);
    final = xuiSplitLayoutGetDividerVisualRect(split, 0);
    world = xuiWidgetGetWorldRect(split);
    final.fX += world.fX; final.fY += world.fY;
    CHECK(same(shadow, final));
    CHECK(fabsf(xuiSplitLayoutGetPaneFixedSize(split, 0) -
        fmaxf(80.75f, (vertical ? layout.fX + dx : layout.fY + dy))) < .001f);
    CHECK(xuiRenderPrepare(c) == XUI_OK);
    /* A new stroke width must repaint even when the layout track did not change. */
    CHECK(xuiSplitLayoutSetDividerVisualSize(split, 4.25f) == XUI_OK);
    CHECK(xuiLayout(c) == XUI_OK && xuiRenderPrepare(c) == XUI_OK);
    layout = xuiSplitLayoutGetDividerLayoutRect(split, 0);
    visual = centered(layout, vertical, 4.25f);
    tracked = xuiWidgetGetCacheSurface(divider, 0);
    CHECK(tracked != NULL && same(xuiTestSurfaceGetLastRect(tracked),
        (xui_rect_t){visual.fX - layout.fX, visual.fY - layout.fY, visual.fW, visual.fH}));
    /* Built-in divider states are prepainted. A replacement may sample live input. */
    world = xuiWidgetGetWorldRect(divider);
    x = world.fX + world.fW / 2;
    y = world.fY + world.fH / 2;
    CHECK(xuiInputPointerMove(c, 1, 1, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
    CHECK(xuiRenderPrepare(c) == XUI_OK);
    CHECK(xuiInputPointerMove(c, x, y, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
    CHECK((xuiWidgetGetStateId(divider) & XUI_WIDGET_STATE_HOVER) &&
        !(xuiWidgetGetDirtyFlags(divider) & XUI_WIDGET_DIRTY_CACHE));
    uint32_t input = 0;
    CHECK((odd ? xuiWidgetSetCacheRenderCallback(divider, live_input, &input) :
        xuiWidgetSetCacheRenderCallbackOwned(divider, live_input, &input, NULL)) == XUI_OK);
    CHECK(xuiRenderPrepare(c) == XUI_OK && (input & XUI_WIDGET_STATE_HOVER));
    CHECK(xuiInputPointerMove(c, 1, 1, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
    CHECK(xuiRenderPrepare(c) == XUI_OK && !(input & XUI_WIDGET_STATE_HOVER));
    tracked = NULL;
    p.hooks.surfaceDestroy(&p.hooks, target);
    xuiDestroy(c);
}

static void count_change(xui_widget split, int divider, void* user)
{
    (void)split;
    (void)divider;
    ++*(int*)user;
}

static void constrained_noop_drag(int vertical, int at_max)
{
    xui_test_recorder_t p;
    xui_context c = NULL;
    xui_widget root = NULL, split = NULL;
    xui_split_layout_desc_t d = {0};
    xui_rect_t layout, visual, shadow, after, world;
    const float configured = at_max ? 176.25f : 70.25f;
    const float limit = at_max ? 130.25f : 90.25f;
    const int delta = at_max ? 24 : -24;
    const int dx = vertical ? delta : 0, dy = vertical ? 0 : delta;
    int x, y, callbacks = 0;

    xuiTestRecorderInit(&p);
    CHECK(xuiTestCreate(&p.hooks, NULL, &c) == XUI_OK);
    CHECK(xuiSetViewportSize(c, 400, 360) == XUI_OK);
    CHECK(xuiWidgetCreate(c, &root) == XUI_OK);
    CHECK(xuiSetRootWidget(c, root) == XUI_OK);
    CHECK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK);
    d.iSize = sizeof(d);
    d.iOrientation = vertical ? XUI_ORIENTATION_VERTICAL : XUI_ORIENTATION_HORIZONTAL;
    d.iPaneCount = 2;
    d.fDividerSize = 6.0f;
    d.fDividerVisualSize = 2.0f;
    d.fDividerHitSize = 12.0f;
    CHECK(xuiSplitLayoutCreate(c, &split, &d) == XUI_OK);
    CHECK(xuiWidgetAddChild(root, split) == XUI_OK);
    CHECK(xuiWidgetSetRect(split, (xui_rect_t){19, 27, 310, 280}) == XUI_OK);
    CHECK(xuiSplitLayoutSetPaneMode(split, 0, XUI_SPLIT_PANE_FIXED) == XUI_OK);
    CHECK(xuiSplitLayoutSetPaneFixedSize(split, 0, configured) == XUI_OK);
    if (at_max) CHECK(xuiSplitLayoutSetPaneMaxSize(split, 0, limit) == XUI_OK);
    else CHECK(xuiSplitLayoutSetPaneMinSize(split, 0, limit) == XUI_OK);
    CHECK(xuiSplitLayoutSetChange(split, count_change, &callbacks) == XUI_OK);
    CHECK(xuiLayout(c) == XUI_OK);
    CHECK(xuiSplitLayoutGetPaneSize(split, 0) == floorf(limit + .5f));
    layout = xuiSplitLayoutGetDividerLayoutRect(split, 0);
    visual = xuiSplitLayoutGetDividerVisualRect(split, 0);
    world = xuiWidgetGetWorldRect(split);
    visual.fX += world.fX;
    visual.fY += world.fY;
    x = (int)(visual.fX + visual.fW * .5f);
    y = (int)(visual.fY + visual.fH * .5f);

    CHECK(xuiInputPointerDown(c, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK);
    CHECK(xuiSplitLayoutGetActiveDivider(split) == 0 && xuiGetPointerCapture(c) != NULL);
    CHECK(xuiInputPointerMove(c, x + dx, y + dy, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK);
    CHECK(same(visual, xuiSplitLayoutGetShadowRect(split)));
    CHECK(xuiInputPointerMove(c, x - dx, y - dy, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK);
    shadow = xuiSplitLayoutGetShadowRect(split);
    CHECK((vertical ? shadow.fX - visual.fX : shadow.fY - visual.fY) == -delta);
    CHECK(same(layout, xuiSplitLayoutGetDividerLayoutRect(split, 0)));
    CHECK(xuiInputPointerUp(c, x + dx, y + dy, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK);
    CHECK(xuiLayout(c) == XUI_OK);
    CHECK(xuiSplitLayoutGetActiveDivider(split) == -1 && xuiGetPointerCapture(c) == NULL);
    CHECK(same((xui_rect_t){0}, xuiSplitLayoutGetShadowRect(split)));
    CHECK(xuiSplitLayoutGetHoverDivider(split) == -1);
    CHECK(same(layout, xuiSplitLayoutGetDividerLayoutRect(split, 0)));
    CHECK(xuiSplitLayoutGetPaneFixedSize(split, 0) == configured);
    CHECK(callbacks == 0 && xuiSplitLayoutGetChangeCount(split) == 0);
    printf("constrained release axis=%s limit=%s configured=%.2f actual=%.2f callbacks=%d changes=%d\n",
        vertical ? "x" : "y", at_max ? "max" : "min", configured,
        xuiSplitLayoutGetPaneFixedSize(split, 0), callbacks, xuiSplitLayoutGetChangeCount(split));

    xui_widget divider = xuiWidgetGetLastChild(split);
    xui_accessible_node_t node = {.iSize = sizeof(node)};
    CHECK(xuiWidgetGetAccessibleNode(divider, 0, &node) == XUI_OK &&
        node.tRange.fValue == floorf(limit + .5f));
    CHECK((at_max ? node.tRange.fMax : node.tRange.fMin) == node.tRange.fValue);
    xui_accessible_value_t value = {.iSize = sizeof(value), .iType = XUI_ACCESSIBLE_VALUE_NUMBER,
        .fNumber = node.tRange.fValue};
    CHECK(xuiWidgetPerformAccessibleAction(divider, node.iId, XUI_ACCESSIBLE_ACTION_SET_VALUE, &value) == XUI_OK);
    CHECK(xuiWidgetPerformAccessibleAction(divider, node.iId,
        at_max ? XUI_ACCESSIBLE_ACTION_INCREMENT : XUI_ACCESSIBLE_ACTION_DECREMENT, NULL) == XUI_OK);
    CHECK(xuiSetFocusWidget(c, divider) == XUI_OK);
    const int key = vertical ? (at_max ? XUI_KEY_RIGHT : XUI_KEY_LEFT) :
        (at_max ? XUI_KEY_DOWN : XUI_KEY_UP);
    uint32_t result = 0;
    CHECK(xuiInputKeyDownEx(c, key, XUI_MOD_SHIFT, &result) == XUI_OK &&
        (result & XUI_INPUT_RESULT_CONSUMED));
    CHECK(xuiInputKeyUp(c, key, XUI_MOD_SHIFT) == XUI_OK && xuiLayout(c) == XUI_OK);
    CHECK(same(layout, xuiSplitLayoutGetDividerLayoutRect(split, 0)) &&
        xuiSplitLayoutGetPaneFixedSize(split, 0) == configured &&
        callbacks == 0 && xuiSplitLayoutGetChangeCount(split) == 0);

    /* Losing the mouse button during capture cancels a deferred resize. */
    CHECK(xuiInputPointerDown(c, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK && xuiGetPointerCapture(c) == divider);
    CHECK(xuiInputPointerMove(c, x - dx, y - dy, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
    CHECK(!xuiGetPointerCapture(c) && xuiSplitLayoutGetActiveDivider(split) == -1);
    CHECK(same((xui_rect_t){0}, xuiSplitLayoutGetShadowRect(split)));
    CHECK(xuiInputPointerUp(c, x - dx, y - dy, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
    CHECK(callbacks == 0 && xuiSplitLayoutGetPaneFixedSize(split, 0) == configured);

    /* Reacquire before the previous release notification is delivered. */
    xui_event_t event = {.iSize = sizeof(event), .pTarget = divider, .iPointerType = XUI_POINTER_TYPE_MOUSE,
        .iType = XUI_EVENT_POINTER_DOWN, .iButton = XUI_POINTER_BUTTON_LEFT, .fX = x, .fY = y};
    CHECK(xuiDispatchEvent(c, &event) == XUI_OK && xuiGetPointerCapture(c) == divider);
    event.iType = XUI_EVENT_POINTER_UP;
    CHECK(xuiDispatchEvent(c, &event) == XUI_OK && !xuiGetPointerCapture(c));
    event.iType = XUI_EVENT_POINTER_DOWN;
    CHECK(xuiDispatchEvent(c, &event) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
    CHECK(xuiSplitLayoutGetActiveDivider(split) == 0 && xuiGetPointerCapture(c) == divider);
    event.iType = XUI_EVENT_POINTER_UP;
    CHECK(xuiDispatchEvent(c, &event) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
    CHECK(!xuiGetPointerCapture(c) && callbacks == 0);

    if (at_max) CHECK(xuiSplitLayoutSetPaneMaxSize(split, 0, 0.0f) == XUI_OK);
    else CHECK(xuiSplitLayoutSetPaneMinSize(split, 0, 0.0f) == XUI_OK);
    CHECK(xuiLayout(c) == XUI_OK);
    after = xuiSplitLayoutGetPaneRect(split, 0);
    CHECK((vertical ? after.fW : after.fH) == floorf(configured + .5f));
    xuiDestroy(c);
}

int main(void)
{
    int vertical, odd, offset;
    for (vertical = 0; vertical <= 1; ++vertical)
    for (odd = 0; odd <= 1; ++odd)
    for (offset = -17; offset <= 17; offset += 34) geometry(vertical, odd, offset);
    for (vertical = 0; vertical <= 1; ++vertical) {
        constrained_noop_drag(vertical, 0);
        constrained_noop_drag(vertical, 1);
    }
    printf("xui_split_layout_pixel_test: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
