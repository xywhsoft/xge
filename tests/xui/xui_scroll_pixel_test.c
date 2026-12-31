#include "xui.h"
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
static void bars(xui_context c, xui_widget parent, int vertical, int odd)
{
    xui_widget bar;
    xui_rect_t track, thumb, dec, inc;
    int length = 150 + odd, cross = 19 + odd, i;
    float values[] = {0, .5f, 43.25f, 199.75f, 200};
    CHECK(xuiScrollBarCreate(c, &bar, NULL) == XUI_OK);
    CHECK(xuiWidgetAddChild(parent, bar) == XUI_OK);
    CHECK(xuiScrollBarSetOrientation(bar, vertical ? XUI_ORIENTATION_VERTICAL : XUI_ORIENTATION_HORIZONTAL) == XUI_OK);
    CHECK(xuiScrollBarSetButtonMode(bar, XUI_SCROLLBAR_BUTTONS_ON) == XUI_OK);
    CHECK(xuiScrollBarSetMetrics(bar, 7.75f, 9.5f, 12.5f) == XUI_OK);
    CHECK(xuiScrollBarSetRange(bar, 0, 200, 37.5f) == XUI_OK);
    CHECK(xuiWidgetSetRect(bar, (xui_rect_t){4, 6, vertical ? cross : length, vertical ? length : cross}) == XUI_OK);
    CHECK(xuiLayout(c) == XUI_OK);
    dec = vertical ? pixels(0, 0, cross, 12.5f) : pixels(0, 0, 12.5f, cross);
    inc = vertical ? pixels(0, length - 12.5f, cross, 12.5f) : pixels(length - 12.5f, 0, 12.5f, cross);
    track = vertical ? pixels(0, 12.5f, cross, length - 25.0f) : pixels(12.5f, 0, length - 25.0f, cross);
    CHECK(same(xuiScrollBarGetDecreaseRect(bar), dec));
    CHECK(same(xuiScrollBarGetIncreaseRect(bar), inc));
    CHECK(same(xuiScrollBarGetTrackRect(bar), track));
    CHECK(vertical ? dec.fY + dec.fH == track.fY && track.fY + track.fH == inc.fY :
        dec.fX + dec.fW == track.fX && track.fX + track.fW == inc.fX);
    for (i = 0; i < 5; ++i) {
        float len = (vertical ? track.fH : track.fW) * 37.5f / 237.5f;
        float pos = (vertical ? track.fY : track.fX) + ((vertical ? track.fH : track.fW) - len) * values[i] / 200;
        thumb = vertical ? pixels((cross - 7.75f) * .5f, pos, 7.75f, len) :
            pixels(pos, (cross - 7.75f) * .5f, len, 7.75f);
        CHECK(xuiScrollBarSetValue(bar, values[i]) == XUI_OK);
        CHECK(xuiScrollBarGetValue(bar) == values[i]);
        CHECK(same(xuiScrollBarGetThumbRect(bar), thumb));
        CHECK(thumb.fX >= track.fX && thumb.fY >= track.fY &&
            thumb.fX + thumb.fW <= track.fX + track.fW && thumb.fY + thumb.fH <= track.fY + track.fH);
    }
    CHECK(xuiScrollBarSetMetrics(bar, 8.5f, 9.5f, 11.75f) == XUI_OK);
    CHECK(!same(xuiScrollBarGetTrackRect(bar), track));
    CHECK(xuiScrollBarGetValue(bar) == 200);
    xuiWidgetDestroy(bar);
}
static void views(int odd, int offset, float reserve)
{
    xui_test_recorder_t p;
    xui_context c = NULL;
    xui_widget root, parent, view, frame, content, child;
    xui_surface target = NULL;
    xui_scroll_view_desc_t d;
    xui_rect_t viewport, hbar, vbar, corner, world, clipped, r;
    int w = 152 + odd, h = 108 + odd, i;
    const float offsets[] = {.1f, .49f, .5f, .75f, 13.75f, 20.6f};
    float ox, oy;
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
    bars(c, parent, 0, odd);
    bars(c, parent, 1, odd);
    memset(&d, 0, sizeof(d));
    d.iSize = sizeof(d);
    d.fContentWidth = 500.75f; d.fContentHeight = 400.5f;
    d.iPolicyX = d.iPolicyY = XUI_SCROLLBAR_POLICY_ALWAYS;
    d.iScrollbarMode = XUI_SCROLLBAR_MODE_FULL;
    d.iCornerMode = XUI_SCROLL_FRAME_CORNER_GRIP;
    d.fScrollbarSize = reserve;
    CHECK(xuiScrollViewCreate(c, &view, &d) == XUI_OK);
    CHECK(xuiWidgetAddChild(parent, view) == XUI_OK);
    CHECK(xuiWidgetSetRect(view, (xui_rect_t){5, 7, w, h}) == XUI_OK);
    CHECK(xuiLayout(c) == XUI_OK);
    frame = xuiScrollViewGetFrameWidget(view);
    content = xuiScrollViewGetContentWidget(view);
    viewport = pixels(0, 0, w - reserve, h - reserve);
    hbar = pixels(0, h - reserve, w - reserve, reserve);
    vbar = pixels(w - reserve, 0, reserve, h - reserve);
    corner = pixels(w - reserve, h - reserve, reserve, reserve);
    CHECK(same(xuiScrollViewGetViewportRect(view), viewport));
    CHECK(same(xuiScrollFrameGetHScrollBarRect(frame), hbar));
    CHECK(same(xuiScrollFrameGetVScrollBarRect(frame), vbar));
    CHECK(same(xuiScrollFrameGetCornerRect(frame), corner));
    CHECK(viewport.fW == vbar.fX && viewport.fH == hbar.fY);
    CHECK(hbar.fY + hbar.fH == h && vbar.fX + vbar.fW == w);
    CHECK(same(xuiWidgetGetRect(xuiScrollFrameGetViewportWidget(frame)), viewport));
    CHECK(same(xuiWidgetGetRect(xuiScrollFrameGetCornerWidget(frame)), corner));
    for (i = 0; i < 6; ++i) {
        CHECK(xuiScrollViewSetOffset(view, offsets[i], offsets[5 - i]) == XUI_OK);
        CHECK(xuiScrollViewGetOffset(view, &ox, &oy) == XUI_OK);
        CHECK(ox == offsets[i] && oy == offsets[5 - i]);
        CHECK(same(xuiWidgetGetRect(content), pixels(-ox, -oy, 501, 401)));
        CHECK(xuiLayout(c) == XUI_OK);
        CHECK(same(xuiWidgetGetRect(content), pixels(-ox, -oy, 501, 401)));
    }
    CHECK(xuiWidgetCreate(c, &child) == XUI_OK);
    CHECK(xuiWidgetAddChild(content, child) == XUI_OK);
    CHECK(xuiWidgetSetRect(child, (xui_rect_t){480, 380, 10, 10}) == XUI_OK);
    CHECK(xuiLayout(c) == XUI_OK);
    world = xuiWidgetGetWorldRect(child);
    CHECK(xuiHitTest(c, world.fX, world.fY, XUI_WIDGET_HIT_DEFAULT) != child);
    CHECK(xuiTestSurfaceCreate(&p, &target, 400, 300, XUI_SURFACE_USAGE_TARGET) == XUI_OK);
    CHECK(xuiRenderPrepare(c) == XUI_OK);
    tracked = xuiWidgetGetCacheSurface(frame, xuiWidgetGetInputState(frame));
    CHECK(tracked != NULL);
    r = pixels(corner.fX + corner.fW - fminf(corner.fW, corner.fH) / 4.0f * 3 - 2,
        corner.fY + corner.fH - 10, fminf(corner.fW, corner.fH) / 4.0f * 3, 1);
    CHECK(same(xuiTestSurfaceGetLastRect(tracked), r));
    world = xuiWidgetGetWorldRect(frame);
    clipped = world;
    if (clipped.fX < 0) { clipped.fW += clipped.fX; clipped.fX = 0; }
    if (clipped.fY < 0) { clipped.fH += clipped.fY; clipped.fY = 0; }
    copies = 0;
    CHECK(xuiRender(c, target, NULL, 0) == XUI_OK);
    CHECK(copies > 0 && same(dstSeen, clipped));
    CHECK(same(srcSeen, (xui_rect_t){clipped.fX - world.fX, clipped.fY - world.fY, clipped.fW, clipped.fH}));
    CHECK(xuiScrollViewSetScrollbarPolicy(view, XUI_SCROLLBAR_POLICY_HIDDEN, XUI_SCROLLBAR_POLICY_ALWAYS) == XUI_OK);
    CHECK(xuiLayout(c) == XUI_OK);
    CHECK(same(xuiScrollViewGetViewportRect(view), pixels(0, 0, w - reserve, h)));
    CHECK(xuiScrollViewGetOffset(view, &ox, &oy) == XUI_OK && ox == offsets[5] && oy == offsets[0]);
    CHECK(xuiScrollViewSetContentSize(view, 20.25f, 30.75f) == XUI_OK);
    CHECK(xuiLayout(c) == XUI_OK);
    CHECK(xuiScrollViewGetOffset(view, &ox, &oy) == XUI_OK && ox == 0 && oy == 0);
    tracked = NULL;
    p.hooks.surfaceDestroy(&p.hooks, target);
    xuiDestroy(c);
}
static void translation_keeps_layout(int odd, int offset)
{
    xui_test_recorder_t p;
    xui_context c = NULL;
    xui_widget root, parent, view, content, a, b, label;
    xui_font font = NULL;
    xui_surface cache;
    xui_scroll_view_desc_t d;
    xui_label_desc_t ld;
    xui_rect_t r, world, viewport;
    char text[168];
    const float offsets[] = {0, .25f, .5f, .75f, 1, 1.25f, 1.5f, 13.75f, 0};
    float ox, oy, cw, ch;
    int i, axis;
    xuiTestRecorderInit(&p);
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
    memset(&d, 0, sizeof(d)); d.iSize = sizeof(d);
    d.fContentWidth = d.fContentHeight = 500.5f;
    d.iPolicyX = d.iPolicyY = XUI_SCROLLBAR_POLICY_ALWAYS;
    CHECK(xuiScrollViewCreate(c, &view, &d) == XUI_OK);
    CHECK(xuiWidgetAddChild(parent, view) == XUI_OK);
    CHECK(xuiWidgetSetRect(view, (xui_rect_t){5, 7, 152 + odd, 108 + odd}) == XUI_OK);
    content = xuiScrollViewGetContentWidget(view);
    CHECK(xuiWidgetSetLayoutType(content, XUI_LAYOUT_FLOW) == XUI_OK);
    CHECK(xuiWidgetSetGap(content, 0) == XUI_OK);
    CHECK(xuiWidgetCreate(c, &a) == XUI_OK);
    CHECK(xuiWidgetCreate(c, &b) == XUI_OK);
    CHECK(xuiWidgetAddChild(content, a) == XUI_OK);
    CHECK(xuiWidgetAddChild(content, b) == XUI_OK);
    CHECK(xuiWidgetSetSizeMode(a, XUI_SIZE_FIXED, XUI_SIZE_FIXED) == XUI_OK);
    CHECK(xuiWidgetSetSizeMode(b, XUI_SIZE_FIXED, XUI_SIZE_FIXED) == XUI_OK);
    CHECK(xuiWidgetSetFlowMode(a, XUI_FLOW_INLINE) == XUI_OK);
    CHECK(xuiWidgetSetFlowMode(b, XUI_FLOW_INLINE) == XUI_OK);
    CHECK(xuiWidgetSetPreferredSize(a, (xui_vec2_t){250, 20}) == XUI_OK);
    CHECK(xuiWidgetSetPreferredSize(b, (xui_vec2_t){251, 20}) == XUI_OK);
    CHECK(p.hooks.fontLoadMemory(&p.hooks, &font, "body", 4, 6, XUI_FONT_FORMAT_TTF) == XUI_OK);
    memset(text, 'a', sizeof(text) - 1); text[sizeof(text) - 1] = 0;
    memset(&ld, 0, sizeof(ld)); ld.iSize = sizeof(ld);
    ld.sText = text; ld.pFont = font; ld.iWrapMode = XUI_TEXT_WRAP_CHAR;
    ld.iTextColor = XUI_COLOR_RGBA(0, 0, 0, 255); ld.iTextFlags = XUI_TEXT_ALIGN_TOP;
    CHECK(xuiLabelCreate(c, &label, &ld) == XUI_OK);
    CHECK(xuiWidgetAddChild(content, label) == XUI_OK);
    CHECK(xuiWidgetSetFlowMode(label, XUI_FLOW_BLOCK) == XUI_OK);
    CHECK(xuiWidgetSetSizeMode(label, XUI_SIZE_FILL, XUI_SIZE_FIXED) == XUI_OK);
    CHECK(xuiWidgetSetPreferredSize(label, (xui_vec2_t){0, 20}) == XUI_OK);
    CHECK(xuiLayout(c) == XUI_OK);
    for (axis = 0; axis < 3; ++axis)
    for (i = 0; i < (int)(sizeof(offsets) / sizeof(offsets[0])); ++i) {
        float x = axis == 1 ? 0 : offsets[i], y = axis == 0 ? 0 : offsets[i];
        CHECK(xuiScrollViewSetOffset(view, x, y) == XUI_OK);
        /* Both the immediate sync and a complete layout must only translate. */
        CHECK(same(xuiWidgetGetRect(content), pixels(-x, -y, 501, 501)));
        CHECK(xuiLayout(c) == XUI_OK);
        CHECK(same(xuiWidgetGetRect(content), pixels(-x, -y, 501, 501)));
        CHECK(xuiScrollViewGetContentSize(view, &cw, &ch) == XUI_OK && cw == 500.5f && ch == 500.5f);
        CHECK(xuiScrollViewGetOffset(view, &ox, &oy) == XUI_OK && ox == x && oy == y);
        CHECK(same(xuiWidgetGetRect(a), (xui_rect_t){0, 0, 250, 20}));
        CHECK(same(xuiWidgetGetRect(b), (xui_rect_t){250, 0, 251, 20}));
        CHECK(same(xuiWidgetGetRect(label), (xui_rect_t){0, 20, 501, 20}));
        CHECK(xuiRenderPrepare(c) == XUI_OK);
        cache = xuiWidgetGetCacheSurface(label, xuiWidgetGetStateId(label));
        CHECK(cache != NULL);
        CHECK(same(xuiTestSurfaceGetLastTextRect(cache), (xui_rect_t){0, 0, 501, 6}));
        r = xuiWidgetGetRect(content);
        world = xuiWidgetGetWorldRect(content);
        viewport = xuiWidgetGetWorldRect(xuiScrollViewGetViewportWidget(view));
        CHECK(world.fX == viewport.fX + r.fX && world.fY == viewport.fY + r.fY);
    }
    /* A real size change still relayouts; small content still fills the viewport. */
    CHECK(xuiScrollViewSetContentSize(view, 501.5f, 502.5f) == XUI_OK);
    CHECK(xuiScrollViewSetOffset(view, .25f, .5f) == XUI_OK);
    CHECK(xuiLayout(c) == XUI_OK);
    CHECK(same(xuiWidgetGetRect(content), pixels(-.25f, -.5f, 502, 503)));
    CHECK(xuiWidgetGetRect(label).fW == 502);
    CHECK(xuiScrollViewSetContentSize(view, 20.25f, 30.75f) == XUI_OK);
    CHECK(xuiLayout(c) == XUI_OK);
    viewport = xuiScrollViewGetViewportRect(view);
    CHECK(same(xuiWidgetGetRect(content), (xui_rect_t){0, 0, viewport.fW, viewport.fH}));
    CHECK(xuiScrollViewGetContentSize(view, &cw, &ch) == XUI_OK && cw == 20.25f && ch == 30.75f);
    CHECK(xuiScrollViewGetOffset(view, &ox, &oy) == XUI_OK && ox == 0 && oy == 0);
    xuiDestroy(c);
    p.hooks.fontDestroy(&p.hooks, font);
}

static void test_context(xui_test_recorder_t* p, xui_context* c, xui_widget* root)
{
    xuiTestRecorderInit(p);
    CHECK(xuiCreate(c) == XUI_OK);
    CHECK(xuiTestRecord(*c, &p->hooks) == XUI_OK);
    CHECK(xuiSetViewportSize(*c, 320, 240) == XUI_OK);
    CHECK(xuiWidgetCreate(*c, root) == XUI_OK);
    CHECK(xuiSetRootWidget(*c, *root) == XUI_OK);
    CHECK(xuiWidgetSetLayoutType(*root, XUI_LAYOUT_MANUAL) == XUI_OK);
}

static void steal_capture(xui_widget bar, float value, void* user)
{
    (void)value;
    CHECK(xuiSetPointerCapture(xuiWidgetGetContext(bar), user) == XUI_OK);
}

static void clear_focus(xui_widget bar, float value, void* user)
{
    (void)value;
    (void)user;
    CHECK(xuiSetFocusWidget(xuiWidgetGetContext(bar), NULL) == XUI_OK);
}

static void bar_value_event(xui_context c, xui_widget bar, const xui_accessibility_event_t* e, void* user)
{
    if (e->iType == XUI_ACCESSIBLE_EVENT_VALUE_CHANGED) *(float*)user = xuiScrollBarGetValue(bar);
}

static int bar_custom_paint(xui_widget bar, xui_draw_context draw, uint32_t state, void* user)
{
    *(float*)user = xuiScrollBarGetValue(bar);
    return XUI_OK;
}

static void bar_paint(void)
{
    xui_test_recorder_t p;
    xui_context c = NULL;
    xui_widget root = NULL, bar = NULL;
    float observed = -1, painted = -1;
    test_context(&p, &c, &root);
    CHECK(xuiScrollBarCreate(c, &bar, NULL) == XUI_OK && xuiWidgetAddChild(root, bar) == XUI_OK);
    CHECK(xuiWidgetSetRect(bar, (xui_rect_t){0, 0, 20, 125}) == XUI_OK);
    CHECK(xuiScrollBarSetButtonMode(bar, XUI_SCROLLBAR_BUTTONS_OFF) == XUI_OK);
    CHECK(xuiScrollBarSetRange(bar, 0, 100, 17) == XUI_OK && xuiUpdate(c, 0) == XUI_OK);
    CHECK(xuiRenderPrepare(c) == XUI_OK);
    xui_surface cache = xuiWidgetGetCacheSurface(bar, xuiWidgetGetStateId(bar));
    CHECK(cache != NULL);
    xuiTestSurfaceReset(cache);
    CHECK(xuiSetAccessibilityEventCallback(c, bar_value_event, &observed) == XUI_OK);
    xuiClearDamage(c);
    int changes = xuiScrollBarGetChangeCount(bar);
    CHECK(xuiScrollBarSetValue(bar, .2f) == XUI_OK && xuiUpdate(c, 0) == XUI_OK);
    CHECK(observed == .2f && xuiScrollBarGetChangeCount(bar) == changes + 1);
    CHECK(!xuiHasDamage(c) && xuiRenderPrepare(c) == XUI_OK && !xuiTestSurfaceGetDrawCount(cache));
    xui_rect_t first = xuiScrollBarGetThumbRect(bar);
    CHECK(xuiScrollBarSetValue(bar, .4f) == XUI_OK && xuiRenderPrepare(c) == XUI_OK);
    xui_rect_t second = xuiScrollBarGetThumbRect(bar);
    CHECK(first.fY == second.fY && first.fH + 1 == second.fH && xuiTestSurfaceGetDrawCount(cache) > 0);

    CHECK(xuiScrollBarSetMetrics(bar, 0, .1f, 0) == XUI_OK && xuiScrollBarSetRange(bar, 0, 100000, 0) == XUI_OK);
    CHECK(xuiScrollBarGetThumbRect(bar).fH == 1);
    CHECK(xuiScrollBarSetValue(bar, 100000) == XUI_OK && xuiScrollBarGetThumbRect(bar).fY == 124);
    /* An 8px compact bar has no gutter for a focus stroke outside the track. */
    CHECK(xuiScrollBarSetMode(bar, XUI_SCROLLBAR_MODE_COMPACT) == XUI_OK);
    CHECK(xuiWidgetSetRect(bar, (xui_rect_t){10, 10, 8, 125}) == XUI_OK);
    CHECK(xuiSetFocusWidget(c, bar) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK && xuiRenderPrepare(c) == XUI_OK);
    CHECK(xuiWidgetGetStateId(bar) & XUI_WIDGET_STATE_FOCUS);
    cache = xuiWidgetGetCacheSurface(bar, xuiWidgetGetStateId(bar));
    CHECK(same(xuiTestSurfaceGetLastRectFillColorRect(cache, XUI_COLOR_RGBA(47, 128, 237, 130)), pixels(0, 0, 8, 125)));
    CHECK(xuiSetFocusWidget(c, NULL) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
    CHECK(xuiWidgetSetCacheRenderCallback(bar, bar_custom_paint, &painted) == XUI_OK &&
        xuiRenderPrepare(c) == XUI_OK && painted == 100000);
    CHECK(xuiScrollBarSetValue(bar, 99999) == XUI_OK && xuiRenderPrepare(c) == XUI_OK && painted == 99999);

    xui_widget frame;
    xui_scroll_frame_desc_t desc = {.iSize = sizeof(desc), .fContentWidth = 100000, .fContentHeight = 100000};
    CHECK(xuiScrollFrameCreate(c, &frame, &desc) == XUI_OK && xuiWidgetAddChild(root, frame) == XUI_OK);
    CHECK(xuiWidgetSetRect(frame, (xui_rect_t){40, 0, 200, 200}) == XUI_OK && xuiRenderPrepare(c) == XUI_OK);
    xui_widget h = xuiScrollFrameGetHScrollBarWidget(frame), v = xuiScrollFrameGetVScrollBarWidget(frame);
    CHECK(xuiScrollFrameSetOffset(frame, 1, 2) == XUI_OK && xuiScrollBarGetValue(h) == 1 && xuiScrollBarGetValue(v) == 2);
    CHECK(!((xuiWidgetGetDirtyFlags(h) | xuiWidgetGetDirtyFlags(v)) & XUI_WIDGET_DIRTY_CACHE));
    xuiDestroy(c);
}

static void scroll_gestures(void)
{
    const int touch = XUI_POINTER_TYPE_TOUCH, left = XUI_POINTER_BUTTON_LEFT;
    xui_test_recorder_t p;
    xui_context c = NULL;
    xui_widget root = NULL, frame = NULL;
    xui_scroll_frame_desc_t desc = {.iSize = sizeof(desc), .fContentWidth = 600, .fContentHeight = 600,
        .bContentDragEnabled = 1};
    test_context(&p, &c, &root);
    CHECK(xuiScrollFrameCreate(c, &frame, &desc) == XUI_OK && xuiWidgetAddChild(root, frame) == XUI_OK);
    CHECK(xuiWidgetSetRect(frame, (xui_rect_t){0, 0, 200, 200}) == XUI_OK && xuiLayout(c) == XUI_OK);
    xui_widget h = xuiScrollFrameGetHScrollBarWidget(frame), v = xuiScrollFrameGetVScrollBarWidget(frame);
    int x = xuiWidgetGetWorldRect(v).fX + 3, y = xuiWidgetGetWorldRect(h).fY + 3;
    CHECK(xuiInputPointerDownEx(c, 1, touch, 15, y, left, left) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
    CHECK(xuiInputPointerDownEx(c, 2, touch, x, 15, left, left) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
    CHECK(xuiGetFocusWidget(c) == h && xuiGetPointerCaptureEx(c, 1, touch) == h && xuiGetPointerCaptureEx(c, 2, touch) == v);
    CHECK(xuiInputPointerMoveEx(c, 1, touch, 35, y, 0) == XUI_OK && xuiInputPointerMoveEx(c, 2, touch, x, 55, 0) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK);
    CHECK(xuiScrollBarGetValue(h) > 0 && xuiScrollBarGetValue(v) > xuiScrollBarGetValue(h));
    CHECK(xuiScrollFrameGetChangeCount(frame) == 2);
    CHECK(xuiInputPointerCancelEx(c, 2, touch) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
    CHECK(xuiGetPointerCaptureEx(c, 1, touch) == h && !xuiGetPointerCaptureEx(c, 2, touch));
    CHECK(xuiInputPointerUpEx(c, 1, touch, 35, y, left, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
    CHECK(xuiScrollFrameSetOffset(frame, 0, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);

    /* A queued capture loss from a canceled drag precedes the move of its replacement. */
    xui_event_t e = {.iSize = sizeof(e), .iType = XUI_EVENT_POINTER_DOWN, .pTarget = frame,
        .iPointerType = XUI_POINTER_TYPE_MOUSE, .iButton = left, .iButtons = left, .fX = 90, .fY = 90};
    CHECK(xuiDispatchEvent(c, &e) == XUI_OK && xuiGetPointerCapture(c) == frame);
    CHECK(xuiScrollFrameSetContentDragEnabled(frame, 0) == XUI_OK && !xuiGetPointerCapture(c));
    CHECK(xuiScrollFrameSetContentDragEnabled(frame, 1) == XUI_OK && xuiDispatchEvent(c, &e) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK && xuiGetPointerCapture(c) == frame);
    e.iType = XUI_EVENT_POINTER_MOVE;
    e.fY = 70;
    CHECK(xuiDispatchEvent(c, &e) == XUI_OK && xuiScrollBarGetValue(v) == 20);
    e.iButtons = 0;
    e.fY = 60;
    CHECK(xuiDispatchEvent(c, &e) == XUI_OK && !xuiGetPointerCapture(c) && xuiScrollBarGetValue(v) == 20);

    /* Ignore an older blur on a new grab, but honor a later focus round trip. */
    CHECK(xuiSetFocusWidget(c, h) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
    e.pTarget = h;
    e.iType = XUI_EVENT_POINTER_DOWN;
    e.iButtons = left;
    e.fX = 15;
    e.fY = y;
    CHECK(xuiSetFocusWidget(c, NULL) == XUI_OK && xuiSetFocusWidget(c, h) == XUI_OK);
    CHECK(xuiDispatchEvent(c, &e) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK && xuiGetPointerCapture(c) == h);
    CHECK(xuiSetFocusWidget(c, NULL) == XUI_OK && xuiSetFocusWidget(c, h) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK && !xuiGetPointerCapture(c));
    CHECK(xuiDispatchEvent(c, &e) == XUI_OK && xuiGetPointerCapture(c) == h);
    e.iType = XUI_EVENT_POINTER_MOVE;
    e.iButtons = 0;
    e.fX = 85;
    CHECK(xuiDispatchEvent(c, &e) == XUI_OK && !xuiGetPointerCapture(c) && xuiScrollBarGetValue(h) == 0);

    /* An automatic bar can make the other axis overflow, in either order. */
    for (int axis = 0; axis < 2; ++axis) {
        CHECK(xuiScrollFrameSetContentSize(frame, 200 + axis, 201 - axis) == XUI_OK && xuiLayout(c) == XUI_OK);
        CHECK(xuiWidgetGetVisible(h) && xuiWidgetGetVisible(v));
        CHECK(xuiScrollFrameSetContentSize(frame, 200, 200) == XUI_OK && xuiLayout(c) == XUI_OK);
        CHECK(!xuiWidgetGetVisible(h) && !xuiWidgetGetVisible(v));
    }
    xuiDestroy(c);
}

static void bar_interaction(void)
{
    xui_test_recorder_t p;
    xui_context c = NULL;
    xui_widget root = NULL, bar = NULL;
    xui_event_t wheel = {.iSize = sizeof(wheel), .iType = XUI_EVENT_POINTER_WHEEL};
    xui_interaction_policy_t policy = {.iSize = sizeof(policy)};
    float start, value;
    int changes;
    test_context(&p, &c, &root);
    CHECK(xuiScrollBarCreate(c, &bar, NULL) == XUI_OK);
    CHECK(xuiWidgetAddChild(root, bar) == XUI_OK);
    CHECK(xuiWidgetSetRect(bar, (xui_rect_t){10, 10, 20, 170}) == XUI_OK);
    CHECK(xuiScrollBarSetButtonMode(bar, XUI_SCROLLBAR_BUTTONS_OFF) == XUI_OK);
    CHECK(xuiScrollBarSetRange(bar, 0, 100, 20) == XUI_OK);
    CHECK(xuiScrollBarSetSteps(bar, 1, 10) == XUI_OK);
    CHECK(xuiLayout(c) == XUI_OK);

    CHECK(xuiInputPointerDown(c, 20, 149, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK && xuiScrollBarGetValue(bar) == 10);
    CHECK(xuiGetPointerCapture(c) == bar && xuiGetFocusWidget(c) == bar);
    CHECK(xuiInputPointerMove(c, 80, 149, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK);
    CHECK(xuiUpdate(c, .5f) == XUI_OK && xuiScrollBarGetValue(bar) == 10);
    CHECK(xuiInputPointerMove(c, 20, 149, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK);
    CHECK(xuiUpdate(c, .07f) == XUI_OK && xuiScrollBarGetValue(bar) > 10);
    CHECK(xuiInputPointerUp(c, 20, 149, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK && xuiGetPointerCapture(c) == NULL);

    CHECK(xuiScrollBarSetButtonMode(bar, XUI_SCROLLBAR_BUTTONS_ON) == XUI_OK);
    CHECK(xuiScrollBarSetValue(bar, 20) == XUI_OK);
    CHECK(xuiInputPointerDown(c, 20, 170, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK && xuiScrollBarGetValue(bar) == 21);
    CHECK(xuiScrollBarSetChange(bar, steal_capture, root) == XUI_OK);
    CHECK(xuiUpdate(c, 2.0f) == XUI_OK && xuiScrollBarGetValue(bar) == 22);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK && xuiGetPointerCapture(c) == root);
    CHECK(xuiScrollBarGetActivePart(bar) == XUI_SCROLLBAR_PART_NONE);
    CHECK(xuiScrollBarSetChange(bar, NULL, NULL) == XUI_OK);
    CHECK(xuiInputPointerUp(c, 20, 170, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK);

    CHECK(xuiScrollBarSetValue(bar, 20) == XUI_OK);
    CHECK(xuiInputPointerDown(c, 20, 170, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK && xuiGetFocusWidget(c) == bar);
    CHECK(xuiScrollBarSetChange(bar, clear_focus, NULL) == XUI_OK);
    CHECK(xuiUpdate(c, 2.0f) == XUI_OK && xuiScrollBarGetValue(bar) == 22);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK && xuiGetPointerCapture(c) == NULL);
    CHECK(xuiScrollBarSetChange(bar, NULL, NULL) == XUI_OK);
    CHECK(xuiInputPointerUp(c, 20, 170, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK);

    CHECK(xuiSetPointerCapture(c, bar) == XUI_OK);
    CHECK(xuiSetFocusWidget(c, bar) == XUI_OK);
    CHECK(xuiScrollBarSetValue(bar, 50) == XUI_OK);
    CHECK(xuiGetPointerCapture(c) == bar); /* SetValue does not own this capture. */
    CHECK(xuiSetPointerCapture(c, bar) == XUI_OK);
    CHECK(xuiInputKeyDown(c, XUI_KEY_ESCAPE, 0) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK && xuiGetPointerCapture(c) == bar);
    CHECK(xuiReleasePointerCapture(c, bar) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK);

    CHECK(xuiWidgetSetFocusable(bar, 0) == XUI_OK);
    CHECK(xuiInputPointerDown(c, 20, 170, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK && xuiScrollBarGetValue(bar) == 51 &&
        xuiGetPointerCapture(c) == bar && xuiGetFocusWidget(c) != bar);
    CHECK(xuiInputPointerUp(c, 20, 170, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK && xuiGetPointerCapture(c) == NULL);

    wheel.pTarget = bar;
    CHECK(xuiScrollBarSetValue(bar, 50) == XUI_OK);
    wheel.fWheelX = -4; wheel.fWheelY = 1;
    CHECK(xuiDispatchEvent(c, &wheel) == XUI_OK && xuiScrollBarGetValue(bar) == 49);
    CHECK(xuiScrollBarSetOrientation(bar, XUI_ORIENTATION_HORIZONTAL) == XUI_OK);
    CHECK(xuiScrollBarSetValue(bar, 50) == XUI_OK);
    wheel.fWheelX = 1; wheel.fWheelY = -4;
    CHECK(xuiDispatchEvent(c, &wheel) == XUI_OK && xuiScrollBarGetValue(bar) == 49);
    CHECK(xuiScrollBarSetValue(bar, 49) == XUI_OK);
    wheel.fWheelX = 0; wheel.fWheelY = -1;
    CHECK(xuiDispatchEvent(c, &wheel) == XUI_OK && xuiScrollBarGetValue(bar) == 50);

    CHECK(xuiWidgetSetFocusable(bar, 1) == XUI_OK);
    CHECK(xuiScrollBarSetRange(bar, 0, 100, 17) == XUI_OK);
    CHECK(xuiScrollBarSetValue(bar, 5) == XUI_OK);
    CHECK(xuiScrollBarSetButtonMode(bar, XUI_SCROLLBAR_BUTTONS_OFF) == XUI_OK);
    CHECK(xuiWidgetSetRect(bar, (xui_rect_t){10, 10, 125, 20}) == XUI_OK);
    CHECK(xuiLayout(c) == XUI_OK);
    start = 10 + xuiScrollBarGetThumbRect(bar).fX + 3;
    CHECK(xuiScrollBarGetThumbRect(bar).fW == 19);
    CHECK(xuiInputPointerDown(c, start, 20, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK && xuiGetPointerCapture(c) == bar);
    CHECK(xuiInputPointerMove(c, start + 21, 20, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK);
    value = xuiScrollBarGetValue(bar);
    changes = xuiScrollBarGetChangeCount(bar);
    CHECK(value > 24 && value < 25 && xuiScrollBarGetThumbRect(bar).fW == 18);
    CHECK(xuiInputPointerUp(c, start + 21, 20, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK && xuiGetPointerCapture(c) == NULL);
    CHECK(xuiScrollBarGetValue(bar) == value && xuiScrollBarGetChangeCount(bar) == changes);

    CHECK(xuiScrollBarSetButtonMode(bar, XUI_SCROLLBAR_BUTTONS_ON) == XUI_OK);
    CHECK(xuiScrollBarSetValue(bar, 0) == XUI_OK);
    CHECK(xuiGetInteractionPolicy(c, &policy) == XUI_OK);
    policy.fCaretBlinkSeconds = 0; /* Exercise the scrollbar timer, not caret catch-up. */
    CHECK(xuiSetInteractionPolicy(c, &policy) == XUI_OK);
    CHECK(xuiInputPointerDown(c, 125, 20, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK && xuiScrollBarGetValue(bar) == 1);
    xuiTestRecorderEnableFrameClock(&p, 0);
    int requests = p.iFrameRequestCount;
    CHECK(xuiUpdate(c, 0) == XUI_OK && p.iFrameRequestCount == ++requests && p.fLastFrameDelay == .35f);
    CHECK(xuiUpdate(c, .20f) == XUI_OK && p.iFrameRequestCount == ++requests && fabsf(p.fLastFrameDelay - .15f) < .0001f);
    CHECK(xuiUpdate(c, 1.0e8f) == XUI_OK && xuiScrollBarGetValue(bar) == 17);
    CHECK(p.iFrameRequestCount == ++requests && p.fLastFrameDelay == .06f);
    CHECK(xuiUpdate(c, 0) == XUI_OK && xuiScrollBarGetValue(bar) == 17);
    value = xuiScrollBarGetValue(bar);
    CHECK(xuiUpdate(c, .07f) == XUI_OK && xuiScrollBarGetValue(bar) == value + 1);
    /* Missing mouse-up must stop both button repeat and thumb drag. */
    CHECK(xuiInputPointerMove(c, 125, 20, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
    requests = p.iFrameRequestCount;
    CHECK(xuiUpdate(c, .5f) == XUI_OK && p.iFrameRequestCount == requests &&
        xuiGetPointerCapture(c) == NULL && xuiScrollBarGetValue(bar) == value + 1);
    CHECK(xuiInputPointerUp(c, 125, 20, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK && xuiGetPointerCapture(c) == NULL);
    value = xuiScrollBarGetValue(bar);
    start = 10 + xuiScrollBarGetThumbRect(bar).fX + 3;
    CHECK(xuiInputPointerDown(c, start, 20, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK && xuiGetPointerCapture(c) == bar);
    CHECK(xuiInputPointerMove(c, start + 20, 20, XUI_POINTER_BUTTON_RIGHT) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK && xuiGetPointerCapture(c) == NULL &&
        xuiScrollBarGetValue(bar) == value && xuiScrollBarGetActivePart(bar) == XUI_SCROLLBAR_PART_NONE);
    xuiDestroy(c);
}

typedef struct view_audit_state_t {
    xui_widget view;
    int layouts;
    int changes;
    int reenter;
    int destroy;
    float notifiedY;
} view_audit_state_t;

static int view_child_layout(xui_widget child, xui_rect_t rect, void* user)
{
    view_audit_state_t* s = user;
    (void)child;
    (void)rect;
    ++s->layouts;
    if (s->reenter) {
        s->reenter = 0;
        CHECK(xuiScrollViewSetOffset(s->view, 0, 35) == XUI_OK);
    }
    if (s->destroy) {
        s->destroy = 0;
        xuiWidgetDestroy(s->view);
        s->view = NULL;
    }
    return XUI_OK;
}

static void view_changed(xui_widget view, float x, float y, void* user)
{
    view_audit_state_t* s = user;
    (void)view;
    (void)x;
    ++s->changes;
    s->notifiedY = y;
}

static void view_contract(void)
{
    xui_test_recorder_t p;
    xui_context c = NULL;
    xui_widget root = NULL, frame, content, child, hbar, vbar, viewport;
    xui_scroll_view_desc_t d = {.iSize = sizeof(d), .fContentWidth = 116, .fContentHeight = 180,
        .iScrollbarMode = XUI_SCROLLBAR_MODE_COMPACT, .fScrollbarSize = 8, .fWheelStep = 10};
    xui_accessible_node_t node = {.iSize = sizeof(node)};
    const uint64_t change_mask = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_VALUE) |
        XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_INCREMENT) |
        XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_DECREMENT);
    view_audit_state_t s = {0};
    xui_rect_t thumb;
    float x, y, value;
    int n;
    test_context(&p, &c, &root);
    CHECK(xuiScrollViewCreate(c, &s.view, &d) == XUI_OK);
    CHECK(xuiWidgetAddChild(root, s.view) == XUI_OK);
    CHECK(xuiWidgetSetRect(s.view, (xui_rect_t){10, 10, 120, 100}) == XUI_OK);
    frame = xuiScrollViewGetFrameWidget(s.view);
    content = xuiScrollViewGetContentWidget(s.view);
    viewport = xuiScrollViewGetViewportWidget(s.view);
    hbar = xuiScrollFrameGetHScrollBarWidget(frame);
    vbar = xuiScrollFrameGetVScrollBarWidget(frame);
    CHECK(xuiWidgetCreate(c, &child) == XUI_OK);
    CHECK(xuiWidgetAddChild(content, child) == XUI_OK);
    CHECK(xuiWidgetSetRect(child, (xui_rect_t){5, 5, 20, 20}) == XUI_OK);
    CHECK(xuiWidgetSetLayoutCompleteCallback(child, view_child_layout, &s) == XUI_OK);
    CHECK(xuiScrollViewSetChange(s.view, view_changed, &s) == XUI_OK);
    CHECK(xuiWidgetSetAccessibleName(s.view, "Results") == XUI_OK);
    CHECK(xuiLayout(c) == XUI_OK);
    CHECK(s.layouts > 0);
    CHECK(xuiScrollFrameIsHScrollBarVisible(frame) && xuiScrollFrameIsVScrollBarVisible(frame));
    CHECK(same(xuiScrollViewGetViewportRect(s.view), (xui_rect_t){0, 0, 112, 92}));
    CHECK(xuiWidgetGetAccessibleNode(s.view, 0, &node) == XUI_OK &&
        node.iRole == XUI_ACCESSIBLE_ROLE_GROUP && node.sName && strcmp(node.sName, "Results") == 0);
    CHECK(xuiWidgetGetAccessibleNode(vbar, 0, &node) == XUI_OK &&
        node.iRole == XUI_ACCESSIBLE_ROLE_SCROLLBAR && (node.iState & XUI_ACCESSIBLE_STATE_VERTICAL) &&
        (node.iActions & change_mask) == change_mask);
    CHECK(xuiWidgetGetAccessibleNode(hbar, 0, &node) == XUI_OK &&
        !(node.iState & XUI_ACCESSIBLE_STATE_VERTICAL) && node.tRange.fMax == 4);

    thumb = xuiScrollBarGetThumbRect(hbar);
    x = 10 + thumb.fX + 2; y = 10 + 92 + 2;
    CHECK(xuiInputPointerDown(c, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK && xuiGetFocusWidget(c) == hbar && xuiGetPointerCapture(c) == hbar);
    CHECK(xuiScrollViewSetContentSize(s.view, 110, 180) == XUI_OK);
    CHECK(xuiLayout(c) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
    CHECK(!xuiScrollFrameIsHScrollBarVisible(frame) && xuiScrollFrameIsVScrollBarVisible(frame));
    CHECK(xuiGetFocusWidget(c) != hbar && xuiGetPointerCapture(c) == NULL);
    CHECK(xuiWidgetGetAccessibleNode(hbar, 0, &node) == XUI_OK && !node.iActions);
    CHECK(xuiInputPointerUp(c, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
    CHECK(xuiDispatchPendingEvents(c) == XUI_OK);

    CHECK(xuiScrollViewSetScrollbarPolicy(s.view, XUI_SCROLLBAR_POLICY_ALWAYS, XUI_SCROLLBAR_POLICY_AUTO) == XUI_OK);
    CHECK(xuiLayout(c) == XUI_OK && xuiScrollFrameIsHScrollBarVisible(frame));
    CHECK(xuiScrollBarGetRange(hbar, NULL, &value, NULL) == XUI_OK && value == 0);
    CHECK(xuiScrollBarGetThumbRect(hbar).fW == xuiScrollBarGetTrackRect(hbar).fW);
    CHECK(xuiWidgetGetAccessibleNode(hbar, 0, &node) == XUI_OK &&
        (node.iState & XUI_ACCESSIBLE_STATE_READONLY) && !(node.iActions & change_mask));
    CHECK(xuiWidgetPerformAccessibleAction(hbar, 1, XUI_ACCESSIBLE_ACTION_INCREMENT, NULL) != XUI_OK);
    CHECK(xuiScrollBarGetValue(hbar) == 0 && s.changes == 0);
    CHECK(xuiScrollBarSetValue(hbar, 0) == XUI_OK);

    CHECK(xuiWidgetSetRect(child, (xui_rect_t){5, 149, 20, 20}) == XUI_OK);
    CHECK(xuiWidgetSetFocusable(child, 1) == XUI_OK);
    CHECK(xuiWidgetSetTabStop(child, 1) == XUI_OK);
    CHECK(xuiLayout(c) == XUI_OK);
    CHECK(xuiSetFocusWidget(c, NULL) == XUI_OK);
    CHECK(xuiFocusNext(c, 1) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
    CHECK(xuiGetFocusWidget(c) == child);
    CHECK(xuiScrollViewGetOffset(s.view, &x, &y) == XUI_OK && x == 0 && y == 77);
    CHECK(xuiWidgetGetWorldRect(child).fY + 20 ==
        xuiWidgetGetWorldRect(viewport).fY + xuiWidgetGetWorldRect(viewport).fH);
    CHECK(xuiSetFocusWidget(c, NULL) == XUI_OK);
    CHECK(xuiWidgetSetRect(child, (xui_rect_t){5, 5, 20, 20}) == XUI_OK);
    CHECK(xuiScrollViewSetOffset(s.view, 0, 0) == XUI_OK);
    CHECK(xuiWidgetSetPadding(viewport, (xui_thickness_t){3, 4, 0, 0}) == XUI_OK);
    CHECK(xuiLayout(c) == XUI_OK);
    CHECK(xuiWidgetGetRect(content).fX == 3 && xuiWidgetGetRect(content).fY == 4);
    n = s.layouts;
    for (int i = 0; i < 200; ++i) CHECK(xuiScrollViewSetOffset(s.view, 0, (i & 1) ? .1f : .2f) == XUI_OK);
    CHECK(s.layouts == n && s.changes == 0);
    CHECK(xuiScrollViewSetOffset(s.view, 0, 1) == XUI_OK);
    CHECK(xuiWidgetGetRect(content).fX == 3 && xuiWidgetGetRect(content).fY == 3 && s.layouts == n + 1);

    s.reenter = 1;
    CHECK(xuiWidgetPerformAccessibleAction(vbar, 1, XUI_ACCESSIBLE_ACTION_INCREMENT, NULL) == XUI_OK);
    CHECK(xuiScrollViewGetOffset(s.view, &x, &y) == XUI_OK && x == 0 && y == 35);
    CHECK(s.changes == 1 && s.notifiedY == 35 && xuiWidgetGetRect(content).fY == -31);
    s.destroy = 1;
    CHECK(xuiWidgetPerformAccessibleAction(vbar, 1, XUI_ACCESSIBLE_ACTION_INCREMENT, NULL) == XUI_OK);
    CHECK(s.view == NULL && s.changes == 1);
    xuiDestroy(c);
}

int main(void)
{
    int odd, offset, metric;
    bar_paint();
    bar_interaction();
    scroll_gestures();
    view_contract();
    for (odd = 0; odd <= 1; ++odd)
    for (offset = -17; offset <= 17; offset += 34) translation_keeps_layout(odd, offset);
    for (odd = 0; odd <= 1; ++odd)
    for (offset = -17; offset <= 17; offset += 34)
    for (metric = 0; metric < 2; ++metric) views(odd, offset, metric ? 16.5f : 16.75f);
    printf("xui_scroll_pixel_test: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
