#include "xui.h"
#include "xui_test_proxy.h"

#include <stdio.h>

#define CHECK(e) do { if (!(e)) { \
	fprintf(stderr, "ScrollView translation %s:%d: %s\n", __func__, __LINE__, #e); \
	goto cleanup; \
} } while (0)

enum { WIDTH = 200, HEIGHT = 150, STRIPE = 7 };
static const uint32_t swatches[] = {
	XUI_COLOR_RGBA(14, 22, 31, 255),
	XUI_COLOR_RGBA(236, 52, 41, 255), XUI_COLOR_RGBA(28, 115, 209, 255),
	XUI_COLOR_RGBA(196, 94, 18, 255), XUI_COLOR_RGBA(19, 139, 72, 255),
};
static const xui_scroll_view_desc_t view_desc = {
	.iSize = sizeof(view_desc), .iPolicyX = XUI_SCROLLBAR_POLICY_HIDDEN,
	.iPolicyY = XUI_SCROLLBAR_POLICY_HIDDEN, .fContentWidth = 300, .fContentHeight = 240,
};

typedef struct {
	xui_test_proxy_state_t proxy;
	xui_surface target;
	xui_surface_draw_to_proc original_blit;
	xui_widget root;
	uint32_t pixels[HEIGHT][WIDTH];
} paint_fixture_t;

typedef struct {
	int seen;
	xui_rect_t world;
} bounds_t;

typedef struct {
	xui_widget leaf;
	bounds_t capture, bubble;
} ancestor_bounds_t;

static int same_rect(xui_rect_t a, xui_rect_t b)
{
	return a.fX == b.fX && a.fY == b.fY && a.fW == b.fW && a.fH == b.fH;
}

static int contains(xui_rect_t rect, float x, float y)
{
	return x >= rect.fX && x < rect.fX + rect.fW && y >= rect.fY && y < rect.fY + rect.fH;
}

static int bounds_changed(xui_widget widget, const xui_event_t* event, void* user)
{
	bounds_t* bounds = user;
	if (event->iPhase == XUI_EVENT_PHASE_TARGET && event->pTarget == widget) {
		bounds->seen = 1;
		bounds->world = xuiWidgetGetWorldRect(widget);
	}
	return XUI_OK;
}

static int ancestor_event(xui_widget widget, const xui_event_t* event, void* user)
{
	ancestor_bounds_t* a = user;
	bounds_t* bounds;
	(void)widget;
	if (event->iType != XUI_EVENT_BOUNDS_CHANGED || event->pTarget != a->leaf) return XUI_OK;
	if (event->iPhase == XUI_EVENT_PHASE_CAPTURE) bounds = &a->capture;
	else if (event->iPhase == XUI_EVENT_PHASE_BUBBLE) bounds = &a->bubble;
	else return XUI_OK;
	bounds->seen = 1;
	bounds->world = xuiWidgetGetWorldRect(a->leaf);
	return XUI_OK;
}

static int put_widget(xui_context context, xui_widget parent, xui_widget* widget, xui_rect_t rect)
{
	return xuiWidgetCreate(context, widget) == XUI_OK &&
		xuiWidgetAddChild(parent, *widget) == XUI_OK && xuiWidgetSetRect(*widget, rect) == XUI_OK;
}

static int put_view(xui_context context, xui_widget parent, xui_widget* view, xui_rect_t rect)
{
	return xuiScrollViewCreate(context, view, &view_desc) == XUI_OK &&
		xuiWidgetAddChild(parent, *view) == XUI_OK && xuiWidgetSetRect(*view, rect) == XUI_OK &&
		xuiWidgetSetLayoutType(xuiScrollViewGetContentWidget(*view), XUI_LAYOUT_MANUAL) == XUI_OK;
}

static int draw_swatch(xui_widget widget, xui_draw_context draw, uint32_t state, void* user)
{
	paint_fixture_t* f = user;
	xui_proxy proxy = &f->proxy.tProxy;
	xui_rect_t rect = xuiWidgetGetRect(widget);
	(void)state;
	rect.fX = rect.fY = 0;
	if (widget == f->root) return proxy->drawRectFill(proxy, draw, rect, swatches[0]);
	int index = xuiGetVirtualDpi(xuiWidgetGetContext(widget)) > 1 ? 3 : 1;
	int status = proxy->drawRectFill(proxy, draw, (xui_rect_t){0, 0, STRIPE, rect.fH}, swatches[index]);
	return status == XUI_OK ? proxy->drawRectFill(proxy, draw,
		(xui_rect_t){STRIPE, 0, rect.fW - STRIPE, rect.fH}, swatches[index + 1]) : status;
}

/* Replay the renderer's actual source/destination blits for the two opaque
 * test widgets. Keep pixels across frames so missing damage leaves a trace. */
static int blit(xui_proxy proxy, xui_surface target, xui_surface source,
	xui_rect_t src, xui_rect_t dst, uint32_t color, uint32_t flags)
{
	paint_fixture_t* f = (paint_fixture_t*)proxy->pUser;
	int status = f->original_blit(proxy, target, source, src, dst, color, flags);
	if (status != XUI_OK || target != f->target || dst.fW <= 0 || dst.fH <= 0) return status;
	for (unsigned i = 0; i < sizeof(swatches) / sizeof(swatches[0]); ++i) {
		if (!xuiTestSurfaceGetRectFillColorCount(source, swatches[i])) continue;
		xui_rect_t fill = xuiTestSurfaceGetLastRectFillColorRect(source, swatches[i]);
		for (int y = (int)dst.fY; y < dst.fY + dst.fH && y < HEIGHT; ++y) {
			float sy = src.fY + (y + .5f - dst.fY) * src.fH / dst.fH;
			for (int x = (int)dst.fX; x < dst.fX + dst.fW && x < WIDTH; ++x) {
				float sx = src.fX + (x + .5f - dst.fX) * src.fW / dst.fW;
				if (x >= 0 && y >= 0 && contains(fill, sx, sy)) f->pixels[y][x] = swatches[i];
			}
		}
	}
	return status;
}

static uint32_t expected_pixel(xui_rect_t world, xui_rect_t clip, int high_dpi, int x, int y)
{
	if (!contains(clip, x, y) || !contains(world, x, y)) return swatches[0];
	return swatches[(high_dpi ? 3 : 1) + (x >= world.fX + STRIPE)];
}

static int expect_frame(paint_fixture_t* f, xui_context context, xui_rect_t world, xui_rect_t clip,
	int high_dpi, int check_damage)
{
	if (check_damage) {
		xui_rect_i_t damage[32];
		int count = xuiGetDamageRects(context, damage, sizeof(damage) / sizeof(damage[0]));
		if (count < 0 || count > (int)(sizeof(damage) / sizeof(damage[0]))) return 0;
		for (int y = 0; y < HEIGHT; ++y) for (int x = 0; x < WIDTH; ++x) {
			if (f->pixels[y][x] == expected_pixel(world, clip, high_dpi, x, y)) continue;
			int i;
			for (i = 0; i < count; ++i) {
				xui_rect_i_t d = damage[i];
				if (x >= d.iX && x < d.iX + d.iW && y >= d.iY && y < d.iY + d.iH) break;
			}
			if (i == count) {
				fprintf(stderr, "changed pixel (%d,%d) not covered by pending damage\n", x, y);
				return 0;
			}
		}
	}
	if (xuiRender(context, f->target, NULL, 0) != XUI_OK || xuiHasDamage(context)) return 0;
	for (int y = 0; y < HEIGHT; ++y) for (int x = 0; x < WIDTH; ++x) {
		uint32_t expected = expected_pixel(world, clip, high_dpi, x, y);
		if (f->pixels[y][x] != expected) {
			fprintf(stderr, "pixel (%d,%d): got %08lx, expected %08lx\n", x, y,
				(unsigned long)f->pixels[y][x], (unsigned long)expected);
			return 0;
		}
	}
	return 1;
}

static int test_clean_scroll_and_damage(void)
{
	paint_fixture_t f = {0};
	xui_context context = NULL;
	xui_widget parent, view, content, branch, leaf;
	xui_call_scope_t scope = {0};
	xui_cache_policy_t cache = {.iSize = sizeof(cache), .iPolicy = XUI_CACHE_POLICY_SELF};
	xui_rect_t clip = {42, 30, 78, 60}, local = {66, 46, 28, 24}, world = {113, 79, 28, 24};
	bounds_t bounds = {0};
	ancestor_bounds_t ancestor = {0};
	int scope_active = 0, passed = 0;
	static const struct {
		float x, y;
		int pixel_x, pixel_y;
	} steps[] = {{12.25f, 9.75f, 12, 10}, {29.75f, 20.25f, 30, 20},
		{105, 74, 105, 74}, {79, 56, 79, 56}};

	xuiTestProxyInit(&f.proxy);
	f.original_blit = f.proxy.tProxy.surfaceDrawTo;
	f.proxy.tProxy.surfaceDrawTo = blit;
	CHECK(xuiCreate(&context) == XUI_OK && xuiSetProxy(context, &f.proxy.tProxy) == XUI_OK);
	CHECK(xuiSetViewportSize(context, WIDTH, HEIGHT) == XUI_OK);
	CHECK(xuiTestSurfaceCreate(&f.proxy, &f.target, WIDTH, HEIGHT, XUI_SURFACE_USAGE_TARGET) == XUI_OK);
	CHECK(xuiWidgetCreate(context, &f.root) == XUI_OK && xuiSetRootWidget(context, f.root) == XUI_OK);
	CHECK(xuiWidgetSetLayoutType(f.root, XUI_LAYOUT_MANUAL) == XUI_OK);
	CHECK(put_widget(context, f.root, &parent, (xui_rect_t){30, 20, 90, 70}));
	CHECK(xuiWidgetSetLayoutType(parent, XUI_LAYOUT_MANUAL) == XUI_OK &&
		xuiWidgetSetOverflow(parent, XUI_OVERFLOW_HIDDEN) == XUI_OK);
	CHECK(put_view(context, parent, &view, (xui_rect_t){12, 10, 100, 80}));
	content = xuiScrollViewGetContentWidget(view);
	CHECK(put_widget(context, content, &branch, (xui_rect_t){5, 3, 150, 130}));
	CHECK(xuiWidgetSetLayoutType(branch, XUI_LAYOUT_MANUAL) == XUI_OK &&
		put_widget(context, branch, &leaf, local));
	CHECK(xuiWidgetSetCachePolicy(f.root, &cache) == XUI_OK && xuiWidgetSetCachePolicy(leaf, &cache) == XUI_OK);
	CHECK(xuiWidgetSetCacheRenderCallback(f.root, draw_swatch, &f) == XUI_OK &&
		xuiWidgetSetCacheRenderCallback(leaf, draw_swatch, &f) == XUI_OK);
	CHECK(xuiWidgetSetEventHandler(leaf, XUI_EVENT_BOUNDS_CHANGED, bounds_changed, &bounds) == XUI_OK);
	CHECK(expect_frame(&f, context, world, clip, 0, 0));
	CHECK(xuiHitTest(context, 114, 81, XUI_WIDGET_HIT_DEFAULT) == leaf);
	CHECK(xuiHitTest(context, 120, 81, XUI_WIDGET_HIT_DEFAULT) != leaf);

	for (unsigned i = 0; i < sizeof(steps) / sizeof(steps[0]); ++i) {
		bounds.seen = 0;
		world = (xui_rect_t){113 - steps[i].pixel_x, 79 - steps[i].pixel_y, 28, 24};
		CHECK(xuiScrollViewSetOffset(view, steps[i].x, steps[i].y) == XUI_OK);
		CHECK(same_rect(xuiWidgetGetRect(content), (xui_rect_t){-steps[i].pixel_x, -steps[i].pixel_y, 300, 240}));
		CHECK(same_rect(xuiWidgetGetRect(leaf), local) && same_rect(xuiWidgetGetWorldRect(leaf), world));
		CHECK(bounds.seen && same_rect(bounds.world, world));
		CHECK(expect_frame(&f, context, world, clip, 0, 1));
		CHECK((xuiHitTest(context, 45, 33, XUI_WIDGET_HIT_DEFAULT) == leaf) == (i == 3));
	}
	CHECK(xuiSetVirtualDpi(context, 1.5f) == XUI_OK);
	CHECK(expect_frame(&f, context, world, clip, 1, 1));
	CHECK(xuiScrollViewScrollBy(view, 3.25f, 4.75f) == XUI_OK);
	world = (xui_rect_t){31, 18, 28, 24};
	CHECK(same_rect(xuiWidgetGetWorldRect(leaf), world));
	CHECK(expect_frame(&f, context, world, clip, 1, 1));

	/* The app move exposes pixels beyond the old viewport's damage. */
	CHECK(xuiCallScopeBegin(context, &scope) == XUI_OK);
	scope_active = 1;
	bounds.seen = 0;
	CHECK(xuiScrollViewSetOffset(view, 35, 22) == XUI_OK);
	CHECK(xuiWidgetSetRect(parent, (xui_rect_t){70, 35, 90, 70}) == XUI_OK);
	local = (xui_rect_t){72, 49, 28, 24};
	CHECK(xuiWidgetSetRect(leaf, local) == XUI_OK);
	int status = xuiCallScopeEnd(&scope);
	scope_active = 0;
	CHECK(status == XUI_OK);
	world = (xui_rect_t){124, 75, 28, 24};
	clip = (xui_rect_t){82, 45, 78, 60};
	CHECK(same_rect(xuiWidgetGetRect(leaf), local) && same_rect(xuiWidgetGetWorldRect(leaf), world));
	CHECK(bounds.seen && same_rect(bounds.world, world));
	CHECK(expect_frame(&f, context, world, clip, 1, 1));

	CHECK(xuiCallScopeBegin(context, &scope) == XUI_OK);
	scope_active = 1;
	CHECK(xuiScrollViewSetOffset(view, 47, 29) == XUI_OK);
	CHECK(xuiWidgetSetVisible(leaf, 0) == XUI_OK);
	status = xuiCallScopeEnd(&scope);
	scope_active = 0;
	CHECK(status == XUI_OK && expect_frame(&f, context, (xui_rect_t){0}, clip, 1, 1));
	CHECK(xuiWidgetSetVisible(leaf, 1) == XUI_OK);
	world = (xui_rect_t){112, 68, 28, 24};
	CHECK(expect_frame(&f, context, world, clip, 1, 1));
	CHECK(xuiHitTest(context, 113, 69, XUI_WIDGET_HIT_DEFAULT) == leaf);

	CHECK(xuiWidgetSetEventHandler(leaf, XUI_EVENT_BOUNDS_CHANGED, NULL, NULL) == XUI_OK);
	ancestor.leaf = leaf;
	CHECK(xuiWidgetSetEventCallback(branch, ancestor_event, &ancestor) == XUI_OK);
	CHECK(xuiScrollViewSetOffset(view, 50, 33) == XUI_OK);
	world = (xui_rect_t){109, 64, 28, 24};
	CHECK(ancestor.capture.seen && same_rect(ancestor.capture.world, world));
	CHECK(ancestor.bubble.seen && same_rect(ancestor.bubble.world, world));
	CHECK(expect_frame(&f, context, world, clip, 1, 1));

	CHECK(xuiWidgetSetEventCallback(branch, NULL, NULL) == XUI_OK);
	CHECK(xuiUpdate(context, 0) == XUI_OK);
	uint32_t revision = xuiWidgetGetAccessibilityRevision(leaf);
	CHECK(xuiScrollViewSetOffset(view, 55, 34) == XUI_OK);
	CHECK(xuiUpdate(context, 0) == XUI_OK && xuiWidgetGetAccessibilityRevision(leaf) != revision);
	world = (xui_rect_t){104, 63, 28, 24};
	CHECK(expect_frame(&f, context, world, clip, 1, 1));

	CHECK(xuiWidgetSetRect(parent, (xui_rect_t){70, 35, 8, 7}) == XUI_OK);
	clip = (xui_rect_t){0};
	CHECK(expect_frame(&f, context, world, clip, 1, 1));
	CHECK(xuiScrollViewSetOffset(view, 58, 40) == XUI_OK);
	world = (xui_rect_t){101, 57, 28, 24};
	CHECK(same_rect(xuiWidgetGetRect(leaf), local) && same_rect(xuiWidgetGetWorldRect(leaf), world));
	CHECK(expect_frame(&f, context, world, clip, 1, 1));
	CHECK(xuiHitTest(context, 102, 58, XUI_WIDGET_HIT_DEFAULT) != leaf);
	passed = 1;
cleanup:
	if (scope_active) (void)xuiCallScopeEnd(&scope);
	if (context) xuiDestroy(context);
	if (f.target) f.proxy.tProxy.surfaceDestroy(&f.proxy.tProxy, f.target);
	return passed;
}

typedef struct {
	xui_widget outer, inner, leaf;
	xui_rect_t desired;
	int armed, status;
} reentry_t;

static int arrange_leaf(xui_widget branch, xui_rect_t rect, void* user)
{
	reentry_t* r = user;
	(void)rect;
	return xuiLayoutArrangeChild(branch, r->leaf, r->desired);
}

static int reenter_scroll(xui_widget leaf, xui_rect_t rect, void* user)
{
	reentry_t* r = user;
	(void)leaf;
	(void)rect;
	if (!r->armed) return XUI_OK;
	r->armed = 0;
	r->status = xuiScrollViewSetOffset(r->inner, 9, 5);
	if (r->status == XUI_OK) r->status = xuiScrollViewSetOffset(r->outer, 18, 10);
	return r->status;
}

static int test_dirty_nested_reentry(void)
{
	xui_test_proxy_state_t proxy;
	xui_context context = NULL;
	xui_widget root, branch;
	reentry_t r = {.desired = {8, 4, 14, 10}};
	bounds_t bounds = {0};
	xui_rect_t world = {69, 50, 14, 10};
	float x, y;
	int passed = 0;

	xuiTestProxyInit(&proxy);
	CHECK(xuiCreate(&context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK);
	CHECK(xuiSetViewportSize(context, WIDTH, HEIGHT) == XUI_OK);
	CHECK(xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK);
	CHECK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK);
	CHECK(put_view(context, root, &r.outer, (xui_rect_t){25, 18, 116, 92}));
	CHECK(put_view(context, xuiScrollViewGetContentWidget(r.outer), &r.inner, (xui_rect_t){24, 17, 70, 56}));
	CHECK(put_widget(context, xuiScrollViewGetContentWidget(r.inner), &branch, (xui_rect_t){12, 11, 70, 20}));
	CHECK(put_widget(context, branch, &r.leaf, r.desired));
	CHECK(xuiWidgetSetLayoutChildrenCallback(branch, arrange_leaf, &r) == XUI_OK &&
		xuiWidgetSetLayoutCompleteCallback(r.leaf, reenter_scroll, &r) == XUI_OK);
	CHECK(xuiWidgetSetEventHandler(r.leaf, XUI_EVENT_BOUNDS_CHANGED, bounds_changed, &bounds) == XUI_OK);
	CHECK(xuiLayout(context) == XUI_OK && same_rect(xuiWidgetGetWorldRect(r.leaf), world));
	CHECK(xuiScrollViewSetOffset(r.outer, 8, 6) == XUI_OK && xuiScrollViewSetOffset(r.inner, 4, 3) == XUI_OK);
	CHECK(same_rect(xuiWidgetGetRect(r.leaf), r.desired) &&
		same_rect(xuiWidgetGetWorldRect(r.leaf), (xui_rect_t){57, 41, 14, 10}));

	/* An offset must not bypass a real pending arrangement. That arrangement
	 * scrolls both views again before the outer call returns. */
	r.desired = (xui_rect_t){17, 6, 18, 11};
	r.armed = 1;
	bounds.seen = 0;
	CHECK(xuiWidgetInvalidate(branch, XUI_WIDGET_DIRTY_LAYOUT) == XUI_OK);
	CHECK(xuiScrollViewSetOffset(r.outer, 10, 8) == XUI_OK);
	CHECK(!r.armed && r.status == XUI_OK);
	CHECK(xuiScrollViewGetOffset(r.outer, &x, &y) == XUI_OK && x == 18 && y == 10);
	CHECK(xuiScrollViewGetOffset(r.inner, &x, &y) == XUI_OK && x == 9 && y == 5);
	world = (xui_rect_t){51, 37, 18, 11};
	CHECK(same_rect(xuiWidgetGetRect(r.leaf), r.desired) && same_rect(xuiWidgetGetWorldRect(r.leaf), world));
	CHECK(bounds.seen && same_rect(bounds.world, world));
	CHECK(xuiLayout(context) == XUI_OK && same_rect(xuiWidgetGetRect(r.leaf), r.desired) &&
		same_rect(xuiWidgetGetWorldRect(r.leaf), world));
	passed = 1;
cleanup:
	if (context) xuiDestroy(context);
	return passed;
}

int main(void)
{
	int paint = test_clean_scroll_and_damage();
	int nested = test_dirty_nested_reentry();
	if (!paint || !nested) return 1;
	puts("xui_scroll_view_translation_test passed");
	return 0;
}
