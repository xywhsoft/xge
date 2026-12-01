#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>

enum { TAB, OTHER_TAB, SIDE, FLOAT_TITLE, LAYER, RULER, SPAN, NAMES };
static const char *const names[NAMES] = {
    "Build", "Output", "Tools", "Floating inspector", "Layer name", "11", "Span label"
};
typedef struct {
    xui_font draw, measure, raster;
    xui_rect_t rect;
} observation;
static observation seen[NAMES];
static xui_draw_text_proc draw_text;
static xui_text_measure_proc measure_text;
static xui_text_draw_proc raster_text;
static xui_draw_surface_quad_proc draw_quad;
static xui_surface side_surface;
static int side_composites;
static const char *phase;
static int failures;

#define CHECK(test) do { if (!(test)) { \
    fprintf(stderr, "%s:%d: %s\n", phase, __LINE__, #test); ++failures; \
} } while (0)
#define REQUIRE(test) do { if (!(test)) { CHECK(0 && #test); goto done; } } while (0)

typedef struct {
    xui_test_proxy_state_t backend;
    xui_context context;
    xui_widget root;
    xui_font a, b, style;
} fixture;

static int index_of(const xui_text_item_t *item)
{
    if (item && item->sText) {
        for (int i = 0; i < NAMES; ++i)
            if (strcmp(item->sText, names[i]) == 0) return i;
    }
    return -1;
}

static int track_draw(xui_proxy proxy, xui_draw_context draw, const xui_text_item_t *item,
    xui_rect_t rect, uint32_t color, uint32_t flags)
{
    int i = index_of(item);
    if (i >= 0) { seen[i].draw = item->pFont; seen[i].rect = rect; }
    return draw_text(proxy, draw, item, rect, color, flags);
}

static int track_measure(xui_proxy proxy, const xui_text_item_t *item, xui_vec2_t *size)
{
    int i = index_of(item);
    if (i >= 0) seen[i].measure = item->pFont;
    return measure_text(proxy, item, size);
}

static int track_raster(xui_proxy proxy, xui_surface target, const xui_text_item_t *item,
    xui_rect_t rect, uint32_t color, uint32_t flags)
{
    int i = index_of(item);
    if (i >= 0) seen[i].raster = item->pFont;
    if (i == SIDE) side_surface = target;
    return raster_text(proxy, target, item, rect, color, flags);
}

static int track_quad(xui_proxy proxy, xui_draw_context draw, xui_surface surface,
    const xui_surface_vertex_t *vertices, uint32_t flags)
{
    if (surface == side_surface) ++side_composites;
    return draw_quad(proxy, draw, surface, vertices, flags);
}

static int init(fixture *f)
{
    const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
    xui_proxy proxy = &f->backend.tProxy;
    xuiTestProxyInit(&f->backend);
    draw_text = proxy->drawText;
    measure_text = proxy->textMeasure;
    raster_text = proxy->textDraw;
    draw_quad = proxy->drawSurfaceQuad;
    proxy->drawText = track_draw;
    proxy->textMeasure = track_measure;
    proxy->textDraw = track_raster;
    proxy->drawSurfaceQuad = track_quad;
    side_surface = NULL;
    return xuiCreateEx(&desc, &f->context) == XUI_OK &&
        xuiSetProxy(f->context, proxy) == XUI_OK &&
        proxy->fontLoadMemory(proxy, &f->a, "a", 1, 12, XUI_FONT_FORMAT_TTF) == XUI_OK &&
        proxy->fontLoadMemory(proxy, &f->b, "b", 1, 36, XUI_FONT_FORMAT_TTF) == XUI_OK &&
        proxy->fontLoadMemory(proxy, &f->style, "c", 1, 24, XUI_FONT_FORMAT_TTF) == XUI_OK &&
        xuiRegisterFont(f->context, "audit-font", f->style) == XUI_OK &&
        xuiSetViewportSize(f->context, 760, 400) == XUI_OK &&
        xuiWidgetCreate(f->context, &f->root) == XUI_OK &&
        xuiSetRootWidget(f->context, f->root) == XUI_OK &&
        xuiWidgetSetLayoutType(f->root, XUI_LAYOUT_MANUAL) == XUI_OK;
}

static void destroy(fixture *f)
{
    xui_proxy proxy = &f->backend.tProxy;
    if (f->context) xuiDestroy(f->context);
    if (f->a) proxy->fontDestroy(proxy, f->a);
    if (f->b) proxy->fontDestroy(proxy, f->b);
    if (f->style) proxy->fontDestroy(proxy, f->style);
}

static int prepare(fixture *f)
{
    memset(seen, 0, sizeof(seen));
    side_composites = 0;
    return xuiLayout(f->context) == XUI_OK && xuiRenderPrepare(f->context) == XUI_OK;
}

static int set_style(xui_widget widget)
{
    const xui_style_property_t style = {.iSize = sizeof(style), .sName = "font.name",
        .tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_STRING, .sText = "audit-font"}};
    return xuiWidgetSetInlineStyle(widget, &style, 1);
}

static void dock_font(int late)
{
    fixture f = {0};
    xui_widget dock, option, overflow;
    xui_dock_window_info_t first = {.iSize = sizeof(first)}, second = {.iSize = sizeof(second)};
    xui_dock_window_info_t side = {.iSize = sizeof(side)};
    xui_dock_pane_info_t pane = {.iSize = sizeof(pane)};
    xui_dock_hit_t hit = {.iSize = sizeof(hit)};
    float small_width, small_next_x, small_side;
    int w0, w1, w2, w3, tool, pane_id, tool_pane;
    phase = late ? "dock late default" : "dock initial A";
    REQUIRE(init(&f));
    REQUIRE(late || xuiSetDefaultFont(f.context, f.a) == XUI_OK);
    REQUIRE(xuiDockPanelCreate(f.context, &dock, NULL) == XUI_OK);
    REQUIRE(xuiWidgetSetRect(dock, (xui_rect_t){0, 0, 760, 400}) == XUI_OK &&
        xuiWidgetAddChild(f.root, dock) == XUI_OK);
    REQUIRE(xuiDockPanelAddWindow(dock, names[TAB], NULL, &w0) == XUI_OK &&
        xuiDockPanelDockWindow(dock, w0, XUI_DOCK_PANEL_REGION_DOCUMENT, XUI_DOCK_PANEL_SIDE_FILL, .5f, &pane_id) == XUI_OK &&
        xuiDockPanelAddWindow(dock, names[OTHER_TAB], NULL, &w1) == XUI_OK &&
        xuiDockPanelDockWindowToPane(dock, w1, pane_id) == XUI_OK &&
        xuiDockPanelAddWindow(dock, names[SIDE], NULL, &w2) == XUI_OK &&
        xuiDockPanelDockWindow(dock, w2, XUI_DOCK_PANEL_REGION_LEFT, XUI_DOCK_PANEL_SIDE_FILL, .5f, NULL) == XUI_OK &&
        xuiDockPanelAutoHideWindow(dock, w2) == XUI_OK &&
        xuiDockPanelAddWindow(dock, "Pinned tools", NULL, &tool) == XUI_OK &&
        xuiDockPanelDockWindow(dock, tool, XUI_DOCK_PANEL_REGION_RIGHT, XUI_DOCK_PANEL_SIDE_FILL, .5f, &tool_pane) == XUI_OK &&
        xuiDockPanelAddWindow(dock, names[FLOAT_TITLE], NULL, &w3) == XUI_OK &&
        xuiDockPanelFloatWindow(dock, w3, (xui_rect_t){300, 100, 240, 160}) == XUI_OK);
    REQUIRE(prepare(&f));
    CHECK(seen[TAB].draw == (late ? NULL : f.a));
    CHECK(seen[SIDE].raster == (late ? NULL : f.a));
    REQUIRE(xuiDockPanelGetWindowInfo(dock, w0, &first) == XUI_OK &&
        xuiDockPanelGetWindowInfo(dock, w1, &second) == XUI_OK &&
        xuiDockPanelGetWindowInfo(dock, w2, &side) == XUI_OK);
    small_width = first.tTabRect.fW;
    small_next_x = second.tTabRect.fX;
    small_side = side.tAutoHideRect.fH;
    REQUIRE(small_width > 0 && second.tTabRect.fW > 0 && small_side > 0);
    option = xuiDockPanelGetOptionMenu(dock);
    overflow = xuiDockPanelGetOverflowMenu(dock);
    REQUIRE(option && overflow && xuiMenuSetFont(overflow, f.style) == XUI_OK);

    phase = late ? "dock first default B" : "dock default A to B";
    REQUIRE(xuiSetDefaultFont(f.context, f.b) == XUI_OK && prepare(&f));
    CHECK(xuiDockPanelGetFont(dock) == f.b);
    CHECK(seen[TAB].measure == f.b && seen[OTHER_TAB].measure == f.b);
    CHECK(seen[TAB].draw == f.b && seen[OTHER_TAB].draw == f.b);
    CHECK(seen[SIDE].measure == f.b && seen[SIDE].raster == f.b);
    CHECK(side_composites > 0);
    CHECK(seen[FLOAT_TITLE].draw == f.b);
    CHECK(xuiMenuGetFont(option) == f.b && xuiMenuGetFont(overflow) == f.style);
    REQUIRE(xuiDockPanelGetWindowInfo(dock, w0, &first) == XUI_OK &&
        xuiDockPanelGetWindowInfo(dock, w1, &second) == XUI_OK &&
        xuiDockPanelGetWindowInfo(dock, w2, &side) == XUI_OK &&
        xuiDockPanelGetPaneInfo(dock, tool_pane, &pane) == XUI_OK);
    CHECK(first.tTabRect.fW > small_width && second.tTabRect.fX > small_next_x);
    CHECK(side.tAutoHideRect.fH > small_side);
    CHECK(xuiDockPanelHitTest(dock, first.tTabRect.fX + first.tTabRect.fW - 12,
        first.tTabRect.fY + first.tTabRect.fH / 2, &hit) == XUI_OK &&
        hit.iType == XUI_DOCK_PANEL_HIT_PANE_TAB_CLOSE && hit.iWindow == w0);
    CHECK(xuiDockPanelHitTest(dock, pane.tOptionRect.fX - 2 - pane.tOptionRect.fW / 2,
        pane.tOptionRect.fY + pane.tOptionRect.fH / 2, &hit) == XUI_OK &&
        hit.iType == XUI_DOCK_PANEL_HIT_PANE_PIN);
    REQUIRE(xuiSetDefaultFont(f.context, f.b) == XUI_OK && prepare(&f));
    CHECK(!seen[TAB].draw && !seen[SIDE].raster && !seen[FLOAT_TITLE].draw);
    if (late) goto done;

    phase = "dock custom menu survives a matching context default";
    REQUIRE(xuiSetDefaultFont(f.context, f.style) == XUI_OK && prepare(&f));
    CHECK(xuiMenuGetFont(option) == f.style && xuiMenuGetFont(overflow) == f.style);
    REQUIRE(xuiSetDefaultFont(f.context, f.b) == XUI_OK && prepare(&f));
    CHECK(xuiMenuGetFont(option) == f.b && xuiMenuGetFont(overflow) == f.style);
    memset(seen, 0, sizeof(seen));
    REQUIRE(xuiDockPanelOpenOverflowMenu(dock, pane_id) == XUI_OK);
    CHECK(seen[TAB].measure == f.style && seen[OTHER_TAB].measure == f.style);
    REQUIRE(prepare(&f));
    CHECK(seen[TAB].draw == f.style && seen[OTHER_TAB].draw == f.style);
    REQUIRE(xuiMenuClose(overflow) == XUI_OK && prepare(&f));

    phase = "dock explicit B equal to current default";
    REQUIRE(xuiDockPanelSetFont(dock, f.b) == XUI_OK && prepare(&f));
    REQUIRE(xuiSetDefaultFont(f.context, f.a) == XUI_OK && prepare(&f));
    CHECK(xuiDockPanelGetFont(dock) == f.b && !seen[TAB].draw && !seen[SIDE].raster);
    phase = "dock reset, style precedence, and removal";
    REQUIRE(xuiDockPanelSetFont(dock, NULL) == XUI_OK && prepare(&f));
    CHECK(seen[TAB].draw == f.a && seen[SIDE].raster == f.a);
    REQUIRE(xuiSetDefaultFont(f.context, f.b) == XUI_OK && prepare(&f));
    CHECK(seen[TAB].draw == f.b && seen[SIDE].raster == f.b);
    REQUIRE(xuiDockPanelSetFont(dock, f.a) == XUI_OK);
    int style_status = set_style(dock);
    CHECK(style_status == XUI_OK);
    if (style_status == XUI_OK) {
        REQUIRE(prepare(&f));
        CHECK(seen[TAB].draw == f.style && seen[TAB].measure == f.style && seen[SIDE].raster == f.style);
        REQUIRE(xuiWidgetSetInlineStyle(dock, NULL, 0) == XUI_OK && prepare(&f));
        CHECK(seen[TAB].draw == f.a && seen[SIDE].raster == f.a);
    }
    REQUIRE(xuiDockPanelSetFont(dock, NULL) == XUI_OK && prepare(&f));
    REQUIRE(xuiSetDefaultFont(f.context, NULL) == XUI_OK && prepare(&f));
    CHECK(xuiDockPanelGetFont(dock) == NULL && !seen[TAB].draw && !seen[SIDE].raster && !side_composites);
done:
    destroy(&f);
}

static void dock_tab_measure_cache(void)
{
    fixture f = {0};
    xui_widget dock;
    xui_dock_pane_info_t pane = {.iSize = sizeof(pane)};
    xui_rect_t prev, next;
    int window, pane_id, first, count, x, y;
    phase = "dock tab scroll measurement cache";
    REQUIRE(init(&f) && xuiSetDefaultFont(f.context, f.a) == XUI_OK);
    REQUIRE(xuiDockPanelCreate(f.context, &dock, NULL) == XUI_OK &&
        xuiWidgetSetRect(dock, (xui_rect_t){0, 0, 320, 200}) == XUI_OK &&
        xuiWidgetAddChild(f.root, dock) == XUI_OK &&
        xuiDockPanelAddWindow(dock, names[TAB], NULL, &first) == XUI_OK &&
        xuiDockPanelDockWindow(dock, first, XUI_DOCK_PANEL_REGION_DOCUMENT,
            XUI_DOCK_PANEL_SIDE_FILL, .5f, &pane_id) == XUI_OK);
    for (int i = 0; i < 10; ++i) {
        REQUIRE(xuiDockPanelAddWindow(dock, names[OTHER_TAB], NULL, &window) == XUI_OK &&
            xuiDockPanelDockWindowToPane(dock, window, pane_id) == XUI_OK);
    }
    REQUIRE(prepare(&f) && xuiDockPanelGetPaneInfo(dock, pane_id, &pane) == XUI_OK && pane.bOverflow);
    CHECK(seen[TAB].measure == f.a && seen[OTHER_TAB].measure == f.a);
    REQUIRE(xuiDockPanelGetPaneTabScrollRects(dock, pane_id, &prev, &next) == XUI_OK && next.fW > 0);
    x = (int)(next.fX + next.fW / 2);
    y = (int)(next.fY + next.fH / 2);
    count = xuiTestProxyGetTextMeasureCount(&f.backend);
    for (int i = 0; i < 4; ++i) {
        REQUIRE(xuiInputPointerWheel(f.context, x, y, 1, 0, 0) == XUI_OK &&
            xuiDispatchPendingEvents(f.context) == XUI_OK && prepare(&f));
    }
    REQUIRE(xuiDockPanelGetPaneInfo(dock, pane_id, &pane) == XUI_OK);
    CHECK(pane.iFirstVisibleTab >= 4);
    CHECK(xuiTestProxyGetTextMeasureCount(&f.backend) == count);
    REQUIRE(xuiDockPanelSetWindowTitle(dock, first, names[SIDE]) == XUI_OK && prepare(&f));
    CHECK(seen[SIDE].measure == f.a && !seen[OTHER_TAB].measure);
    REQUIRE(xuiSetVirtualDpi(f.context, 1.25f) == XUI_OK && prepare(&f));
    CHECK(seen[SIDE].measure == f.a && seen[OTHER_TAB].measure == f.a);
done:
    destroy(&f);
}

static void timeline_font(int late)
{
    fixture f = {0};
    const xui_timeline_view_desc_t desc = {.iSize = sizeof(desc), .iFrameCount = 80, .fFrameWidth = 10};
    const xui_vec2_t limit = {XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED};
    xui_widget timeline;
    xui_vec2_t natural, updated;
    float width_a;
    int layer;
    phase = late ? "timeline late default" : "timeline initial A";
    REQUIRE(init(&f));
    REQUIRE(late || xuiSetDefaultFont(f.context, f.a) == XUI_OK);
    REQUIRE(xuiTimeLineViewCreate(f.context, &timeline, &desc) == XUI_OK &&
        xuiWidgetSetRect(timeline, (xui_rect_t){0, 0, 740, 240}) == XUI_OK &&
        xuiWidgetAddChild(f.root, timeline) == XUI_OK &&
        xuiTimeLineViewAddLayer(timeline, names[LAYER], &layer) == XUI_OK &&
        xuiTimeLineViewAddSpan(timeline, layer, 2, 30, XUI_TIMELINE_FRAME_NORMAL, names[SPAN], NULL) == XUI_OK);
    REQUIRE(prepare(&f) && xuiWidgetMeasure(timeline, limit, &natural) == XUI_OK);
    CHECK(seen[LAYER].draw == (late ? NULL : f.a) && seen[RULER].draw == (late ? NULL : f.a) &&
        seen[SPAN].draw == (late ? NULL : f.a));
    width_a = seen[RULER].rect.fW;

    phase = late ? "timeline first default B" : "timeline default A to B";
    REQUIRE(xuiSetDefaultFont(f.context, f.b) == XUI_OK && prepare(&f));
    CHECK(xuiTimeLineViewGetFont(timeline) == f.b);
    CHECK(seen[LAYER].draw == f.b && seen[SPAN].draw == f.b);
    CHECK(seen[RULER].draw == f.b && seen[RULER].measure == f.b && seen[RULER].rect.fW > width_a);
    REQUIRE(xuiWidgetMeasure(timeline, limit, &updated) == XUI_OK);
    CHECK(updated.fX == natural.fX && updated.fY == natural.fY && updated.fX > 0 && updated.fY > 0);
    REQUIRE(xuiSetDefaultFont(f.context, f.b) == XUI_OK && prepare(&f));
    CHECK(!seen[LAYER].draw && !seen[RULER].draw && !seen[SPAN].draw);
    if (late) goto done;

    phase = "timeline explicit B equal to current default";
    REQUIRE(xuiTimeLineViewSetFont(timeline, f.b) == XUI_OK && prepare(&f));
    REQUIRE(xuiSetDefaultFont(f.context, f.a) == XUI_OK && prepare(&f));
    CHECK(xuiTimeLineViewGetFont(timeline) == f.b && !seen[LAYER].draw && !seen[SPAN].draw);
    phase = "timeline reset and style precedence";
    REQUIRE(xuiTimeLineViewSetFont(timeline, NULL) == XUI_OK && prepare(&f));
    CHECK(seen[LAYER].draw == f.a && seen[RULER].draw == f.a && seen[SPAN].draw == f.a);
    REQUIRE(xuiSetDefaultFont(f.context, f.b) == XUI_OK && prepare(&f));
    CHECK(seen[LAYER].draw == f.b && seen[RULER].draw == f.b && seen[SPAN].draw == f.b);
    REQUIRE(xuiTimeLineViewSetFont(timeline, f.a) == XUI_OK && set_style(timeline) == XUI_OK && prepare(&f));
    CHECK(seen[LAYER].draw == f.style && seen[RULER].measure == f.style && seen[SPAN].draw == f.style);
    REQUIRE(xuiWidgetSetInlineStyle(timeline, NULL, 0) == XUI_OK && prepare(&f));
    CHECK(seen[LAYER].draw == f.a && seen[SPAN].draw == f.a);
done:
    destroy(&f);
}

int main(void)
{
    dock_font(0);
    dock_font(1);
    dock_tab_measure_cache();
    timeline_font(0);
    timeline_font(1);
    printf("DockPanel and TimelineView default fonts: %d failures\n", failures);
    return failures ? 1 : 0;
}
