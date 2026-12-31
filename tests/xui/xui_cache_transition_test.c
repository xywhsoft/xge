#define main xui_render_schedule_reference_main
#include "xui_render_schedule_test.c"
#undef main

static int cache_transitions(void)
{
	xui_test_hooks_t proxy = __xuiTestRecorder();
	xui_context context = NULL;
	xui_widget root = NULL, branch = NULL, leaf = NULL;
	xui_surface target = NULL;
	xui_draw_context draw = NULL;
	xui_surface_desc_t desc = {0};
	xui_cache_policy_t policy = {0};
	unsigned char expected[64 * 64 * 4];
	uint32_t white = XUI_COLOR_WHITE;
	uint32_t red = XUI_COLOR_RGBA(255, 0, 0, 128);
	uint32_t blue = XUI_COLOR_RGBA(0, 0, 255, 128);
	int policies[] = {XUI_CACHE_POLICY_SUBTREE, XUI_CACHE_POLICY_SELF,
		XUI_CACHE_POLICY_AUTO, XUI_CACHE_POLICY_NONE, XUI_CACHE_POLICY_SELF};
	int iFailed = 0;
	int i, state;
	XUI_TEST_CHECK(xuiCreate(&context) == XUI_OK &&
		xuiTestRecord(context, &proxy) == XUI_OK &&
		xuiSetViewportSize(context, 64, 64) == XUI_OK, "transition context");
	XUI_TEST_CHECK(xuiWidgetCreate(context, &root) == XUI_OK &&
		xuiWidgetCreate(context, &branch) == XUI_OK &&
		xuiWidgetCreate(context, &leaf) == XUI_OK, "transition widgets");
	(void)xuiSetRootWidget(context, root);
	(void)xuiWidgetSetRect(branch, (xui_rect_t){7, 9, 40, 40});
	(void)xuiWidgetSetRect(leaf, (xui_rect_t){3, 5, 20, 20});
	(void)xuiWidgetAddChild(root, branch);
	(void)xuiWidgetAddChild(branch, leaf);
	(void)xuiWidgetSetCacheRenderCallback(root, __xuiTestSolidDraw, &white);
	(void)xuiWidgetSetCacheRenderCallback(leaf, __xuiTestSolidDraw, &red);
	desc.iWidth = desc.iHeight = 64;
	desc.iKind = XUI_SURFACE_KIND_TEXTURE;
	desc.iFormat = XUI_SURFACE_FORMAT_RGBA8;
	desc.iFlags = XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED;
	XUI_TEST_CHECK(proxy.surfaceCreate(&proxy, &target, &desc) == XUI_OK, "transition target");
	XUI_TEST_CHECK(xuiRender(context, target, NULL, 0) == XUI_OK, "self baseline");
	memcpy(expected, target->pPixels, sizeof(expected));
	policy = xuiWidgetGetCachePolicy(branch);
	for (i = 0; i < (int)(sizeof(policies) / sizeof(policies[0])); ++i) {
		policy.iPolicy = policies[i];
		XUI_TEST_CHECK(xuiWidgetSetCachePolicy(branch, &policy) == XUI_OK, "switch policy");
		for (state = 0; state < 2; ++state) {
			(void)xuiWidgetSetStateId(branch, (uint32_t)state);
			XUI_TEST_CHECK(xuiRender(context, target, NULL, 0) == XUI_OK, "transition render");
			XUI_TEST_CHECK(memcmp(expected, target->pPixels, sizeof(expected)) == 0,
				"policy transition reused descendants or doubled translucent pixels");
		}
	}
	/* A manually populated SELF cache remains owned by its caller on warm frames. */
	XUI_TEST_CHECK(xuiWidgetUpdateBegin(branch, 1, XUI_WIDGET_UPDATE_CLEAR, 0, &draw) == XUI_OK,
		"manual self begin");
	XUI_TEST_CHECK(__xuiTestSolidDraw(branch, draw, 1, &blue) == XUI_OK, "manual self paint");
	XUI_TEST_CHECK(xuiWidgetUpdateEnd(branch, 1, draw) == XUI_OK, "manual self end");
	draw = NULL;
	XUI_TEST_CHECK(xuiRender(context, target, NULL, 0) == XUI_OK &&
		__xuiPixelEquals(target->pPixels, 256, 8, 10, 127, 127, 255, 255), "manual self missing");
	XUI_TEST_CHECK(xuiRender(context, target, NULL, 0) == XUI_OK &&
		__xuiPixelEquals(target->pPixels, 256, 8, 10, 127, 127, 255, 255), "manual self purged on warm frame");
	policy.iPolicy = XUI_CACHE_POLICY_SUBTREE;
	XUI_TEST_CHECK(xuiWidgetSetCachePolicy(branch, &policy) == XUI_OK, "manual to subtree");
	XUI_TEST_CHECK(xuiRender(context, target, NULL, 0) == XUI_OK &&
		memcmp(expected, target->pPixels, sizeof(expected)) == 0, "manual self leaked into subtree");
	policy.iPolicy = XUI_CACHE_POLICY_AUTO;
	(void)xuiWidgetSetCachePolicy(branch, &policy);
	for (state = 0; state < 2; ++state) {
		(void)xuiWidgetSetStateId(branch, (uint32_t)state);
		XUI_TEST_CHECK(xuiRender(context, target, NULL, 0) == XUI_OK, "auto subtree prime");
	}
	XUI_TEST_CHECK(xuiWidgetRemoveFromParent(leaf) == XUI_OK, "auto remove child");
	for (state = 0; state < 2; ++state) {
		(void)xuiWidgetSetStateId(branch, (uint32_t)state);
		XUI_TEST_CHECK(xuiRender(context, target, NULL, 0) == XUI_OK &&
			__xuiPixelEquals(target->pPixels, 256, 12, 16, 255, 255, 255, 255),
			"auto leaf retained a removed child in an inactive cache state");
	}
	(void)xuiWidgetAddChild(branch, leaf);
	XUI_TEST_CHECK(xuiRender(context, target, NULL, 0) == XUI_OK &&
		memcmp(expected, target->pPixels, sizeof(expected)) == 0, "auto reattach child");
cleanup:
	if (draw != NULL) (void)xuiWidgetUpdateEnd(branch, 1, draw);
	if (leaf != NULL && xuiWidgetGetParent(leaf) == NULL) xuiWidgetDestroy(leaf);
	if (target != NULL) proxy.surfaceDestroy(&proxy, target);
	if (context != NULL) xuiDestroy(context);
	return !iFailed;
}

typedef struct content_paint_probe {
	int calls[2];
	uint32_t colors[2];
} content_paint_probe;

static int paint_content_box(xui_widget widget, xui_draw_context draw, uint32_t state, void* user)
{
	content_paint_probe* probe = user;
	if (state >= 2) return XUI_ERROR_INVALID_ARGUMENT;
	probe->calls[state]++;
	return __xuiTestSurfaceFillRect(draw->pTarget, xuiWidgetGetContentRect(widget), probe->colors[state]);
}

static int content_box_cache_states(int branch_policy, int use_layout)
{
	xui_test_hooks_t proxy = __xuiTestRecorder();
	xui_context context = NULL;
	xui_widget root = NULL, branch = NULL, leaf = NULL, sibling = NULL;
	xui_surface target = NULL;
	xui_draw_context manual_draw = NULL;
	xui_surface_desc_t desc = {0};
	xui_cache_policy_t policy = {.iSize = sizeof(policy), .iPolicy = XUI_CACHE_POLICY_SELF,
		.iFlags = XUI_CACHE_CLEAR_ON_UPDATE};
	xui_rect_i_t damage = {0, 0, 64, 64};
	xui_thickness_t padding = {8, 6, 2, 3};
	uint32_t white = XUI_COLOR_WHITE;
	content_paint_probe subject = {{0, 0}, {XUI_COLOR_RGBA(255, 0, 0, 255), XUI_COLOR_RGBA(0, 255, 0, 255)}};
	content_paint_probe unrelated = {{0, 0}, {XUI_COLOR_RGBA(0, 0, 255, 255), 0}};
	int iFailed = 0;
	int sibling_count;
	int initial0, initial1;
	xui_rect_t before, after;

	XUI_TEST_CHECK(xuiCreate(&context) == XUI_OK && xuiTestRecord(context, &proxy) == XUI_OK &&
		xuiSetViewportSize(context, 64, 64) == XUI_OK, "content box context");
	XUI_TEST_CHECK(xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK &&
		xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK &&
		xuiWidgetSetCachePolicy(root, &policy) == XUI_OK &&
		xuiWidgetSetCacheRenderCallback(root, __xuiTestSolidDraw, &white) == XUI_OK, "content box root");
	XUI_TEST_CHECK(xuiWidgetCreate(context, &branch) == XUI_OK && xuiWidgetAddChild(root, branch) == XUI_OK &&
		xuiWidgetSetRect(branch, (xui_rect_t){6, 6, 40, 40}) == XUI_OK &&
		xuiWidgetSetLayoutType(branch, XUI_LAYOUT_MANUAL) == XUI_OK, "content box branch");
	XUI_TEST_CHECK(xuiWidgetCreate(context, &leaf) == XUI_OK && xuiWidgetAddChild(branch, leaf) == XUI_OK &&
		xuiWidgetSetRect(leaf, (xui_rect_t){4, 4, 20, 20}) == XUI_OK &&
		xuiWidgetSetCachePolicy(leaf, &policy) == XUI_OK &&
		xuiWidgetSetCacheStateCount(leaf, 2) == XUI_OK &&
		xuiWidgetSetCacheRenderCallback(leaf, paint_content_box, &subject) == XUI_OK, "content box subject");
	XUI_TEST_CHECK(xuiWidgetCreate(context, &sibling) == XUI_OK && xuiWidgetAddChild(root, sibling) == XUI_OK &&
		xuiWidgetSetRect(sibling, (xui_rect_t){48, 6, 8, 8}) == XUI_OK &&
		xuiWidgetSetCachePolicy(sibling, &policy) == XUI_OK &&
		xuiWidgetSetCacheRenderCallback(sibling, paint_content_box, &unrelated) == XUI_OK, "unrelated cache");
	policy.iPolicy = branch_policy;
	XUI_TEST_CHECK(xuiWidgetSetCachePolicy(branch, &policy) == XUI_OK &&
		xuiWidgetSetCacheStateCount(branch, 2) == XUI_OK, "content box branch caches");

	desc.iWidth = desc.iHeight = 64;
	desc.iKind = XUI_SURFACE_KIND_TEXTURE;
	desc.iFormat = XUI_SURFACE_FORMAT_RGBA8;
	desc.iFlags = XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED;
	XUI_TEST_CHECK(proxy.surfaceCreate(&proxy, &target, &desc) == XUI_OK, "content box target");
	XUI_TEST_CHECK(xuiWidgetSetStateId(leaf, 1) == XUI_OK && xuiWidgetSetStateId(branch, 1) == XUI_OK &&
		xuiRender(context, target, &damage, 1) == XUI_OK &&
		__xuiPixelEquals(target->pPixels, 256, 11, 11, 0, 255, 0, 255), "warm alternate state");
	XUI_TEST_CHECK(xuiWidgetSetStateId(leaf, 0) == XUI_OK && xuiWidgetSetStateId(branch, 0) == XUI_OK &&
		xuiRender(context, target, &damage, 1) == XUI_OK &&
		__xuiPixelEquals(target->pPixels, 256, 11, 11, 255, 0, 0, 255), "warm current state");
	before = xuiWidgetGetWorldRect(leaf);
	initial0 = subject.calls[0];
	initial1 = subject.calls[1];
	sibling_count = unrelated.calls[0];

	if (use_layout) {
		xui_layout_t layout = xuiWidgetGetLayout(leaf);
		layout.tPadding = padding;
		XUI_TEST_CHECK(xuiWidgetSetLayout(leaf, &layout) == XUI_OK, "replace layout with changed padding");
	} else {
		XUI_TEST_CHECK(xuiWidgetSetPadding(leaf, padding) == XUI_OK, "change only padding");
	}
	XUI_TEST_CHECK(xuiRender(context, target, &damage, 1) == XUI_OK, "paint changed content box");
	after = xuiWidgetGetWorldRect(leaf);
	XUI_TEST_CHECK(before.fX == after.fX && before.fY == after.fY &&
		before.fW == after.fW && before.fH == after.fH, "outer bounds must not change");
	printf("content box policy=%d setter=%s current paints=%d\n",
		branch_policy, use_layout ? "layout" : "padding", subject.calls[0] - initial0);
	XUI_TEST_CHECK(subject.calls[0] == initial0 + 1 && subject.calls[1] == initial1 &&
		__xuiPixelEquals(target->pPixels, 256, 11, 11, 255, 255, 255, 255) &&
		__xuiPixelEquals(target->pPixels, 256, 19, 17, 255, 0, 0, 255),
		"padding changes pixels in current cache at a fixed outer size");
	XUI_TEST_CHECK(xuiWidgetSetStateId(leaf, 1) == XUI_OK && xuiWidgetSetStateId(branch, 1) == XUI_OK &&
		xuiRender(context, target, &damage, 1) == XUI_OK &&
		subject.calls[1] == initial1 + 1 &&
		__xuiPixelEquals(target->pPixels, 256, 11, 11, 255, 255, 255, 255) &&
		__xuiPixelEquals(target->pPixels, 256, 19, 17, 0, 255, 0, 255),
		"previously cached inactive state must pick up the new padding");
	XUI_TEST_CHECK(xuiWidgetSetPadding(leaf, padding) == XUI_OK &&
		xuiRender(context, target, &damage, 1) == XUI_OK &&
		subject.calls[0] == initial0 + 1 && subject.calls[1] == initial1 + 1 &&
		unrelated.calls[0] == sibling_count &&
		__xuiPixelEquals(target->pPixels, 256, 49, 7, 0, 0, 255, 255),
		"unchanged padding and sibling must not replay paint");
	{
		xui_layout_t same_layout = xuiWidgetGetLayout(leaf);
		XUI_TEST_CHECK(xuiWidgetSetLayout(leaf, &same_layout) == XUI_OK &&
			xuiRender(context, target, &damage, 1) == XUI_OK &&
			subject.calls[0] == initial0 + 1 && subject.calls[1] == initial1 + 1,
			"replacing the layout without a padding change must not replay SELF paint");
	}
	/* A single-state refresh must not leave old pixels in the inactive slot. */
	subject.colors[0] = XUI_COLOR_RGBA(0, 0, 255, 255);
	XUI_TEST_CHECK(xuiWidgetInvalidate(leaf, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER) == XUI_OK &&
		xuiRender(context, target, &damage, 1) == XUI_OK && subject.calls[0] == initial0 + 1 &&
		xuiWidgetSetStateId(leaf, 0) == XUI_OK && xuiRender(context, target, &damage, 1) == XUI_OK &&
		subject.calls[0] == initial0 + 2 && __xuiPixelEquals(target->pPixels, 256, 19, 17, 0, 0, 255, 255),
		"inactive state refreshes on demand after content invalidation");
	XUI_TEST_CHECK(xuiWidgetSetStateId(leaf, 1) == XUI_OK && xuiRender(context, target, &damage, 1) == XUI_OK &&
		subject.calls[1] == initial1 + 2 && unrelated.calls[0] == sibling_count,
		"warm state switch must not replay automatic or sibling paint");
	XUI_TEST_CHECK(xuiWidgetSetCacheRenderCallback(sibling, NULL, NULL) == XUI_OK &&
		xuiWidgetUpdateBegin(sibling, 0, XUI_WIDGET_UPDATE_CLEAR, 0, &manual_draw) == XUI_OK,
		"manual SELF cache begins after removing automatic paint");
	XUI_TEST_CHECK(__xuiTestSolidDraw(sibling, manual_draw, 0, &unrelated.colors[0]) == XUI_OK,
		"manual SELF paint");
	{
		int end = xuiWidgetUpdateEnd(sibling, 0, manual_draw);
		manual_draw = NULL;
		XUI_TEST_CHECK(end == XUI_OK, "manual SELF cache ends");
	}
	XUI_TEST_CHECK(xuiWidgetSetPadding(sibling, (xui_thickness_t){2, 2, 2, 2}) == XUI_OK &&
		xuiRender(context, target, &damage, 1) == XUI_OK &&
		__xuiPixelEquals(target->pPixels, 256, 49, 7, 0, 0, 255, 255),
		"padding must not discard a caller-painted SELF cache");

cleanup:
	if (manual_draw != NULL) (void)xuiWidgetUpdateEnd(sibling, 0, manual_draw);
	if (target != NULL) proxy.surfaceDestroy(&proxy, target);
	if (context != NULL) xuiDestroy(context);
	return !iFailed;
}

static int empty_edit_font_metrics(xui_test_hooks proxy, xui_font font, xui_font_metrics_t* metrics)
{
	(void)proxy;
	(void)font;
	memset(metrics, 0, sizeof(*metrics));
	metrics->fAscent = 12;
	metrics->fDescent = 4;
	metrics->fLineHeight = 16;
	return XUI_OK;
}

static int closed_window_empty_text_edit_first_paint(void)
{
	xui_test_hooks_t proxy = __xuiTestRecorder();
	xui_font font = NULL;
	xui_context context = NULL;
	xui_widget root = NULL;
	xui_widget window = NULL;
	xui_widget client;
	xui_widget toolbar = NULL;
	xui_widget edit = NULL;
	xui_surface target = NULL;
	xui_surface_desc_t surface_desc = {0};
	xui_window_desc_t window_desc = {0};
	xui_text_edit_desc_t edit_desc = {0};
	xui_rect_t edit_world;
	int x;
	int y;
	int iFailed = 0;

	proxy.fontGetMetrics = empty_edit_font_metrics;
	XUI_TEST_CHECK(xuiCreate(&context) == XUI_OK &&
		xuiTestRecord(context, &proxy) == XUI_OK &&
		xuiSetViewportSize(context, 320, 200) == XUI_OK,
		"closed window context");
	XUI_TEST_CHECK(xuiWidgetCreate(context, &root) == XUI_OK &&
		xuiSetRootWidget(context, root) == XUI_OK,
		"closed window root");
	window_desc.iSize = sizeof(window_desc);
	window_desc.sTitle = "Closed window";
	window_desc.bClosed = 1;
	window_desc.bHideCollapse = 1;
	window_desc.bHideMaximize = 1;
	XUI_TEST_CHECK(xuiWindowCreate(context, &window, &window_desc) == XUI_OK,
		"closed window create");
	(void)xuiWidgetSetRect(window, (xui_rect_t){10, 10, 300, 160});
	client = xuiWindowGetClientWidget(window);
	XUI_TEST_CHECK(client != NULL && xuiWidgetSetLayoutType(client, XUI_LAYOUT_COLUMN) == XUI_OK,
		"closed window client");
	XUI_TEST_CHECK(xuiWidgetCreate(context, &toolbar) == XUI_OK,
		"closed window toolbar");
	(void)xuiWidgetSetLayoutType(toolbar, XUI_LAYOUT_ROW);
	(void)xuiWidgetSetSizeMode(toolbar, XUI_SIZE_FILL, XUI_SIZE_FIXED);
	(void)xuiWidgetSetPreferredSize(toolbar, (xui_vec2_t){0, 36});
	edit_desc.iSize = sizeof(edit_desc);
	void* payload = NULL;
	XUI_TEST_CHECK(xuiFontCreateOwned(proxy.group, sizeof(*font)-sizeof(font->owned),
		finishResource, &font, &payload) == XUI_OK, "edit font");
	edit_desc.pFont = font;
	edit_desc.sPlaceholder = "Empty input";
	XUI_TEST_CHECK(xuiTextEditCreate(context, &edit, &edit_desc) == XUI_OK,
		"closed window text edit");
	(void)xuiWidgetSetSizeMode(edit, XUI_SIZE_FIXED, XUI_SIZE_FILL);
	(void)xuiWidgetSetPreferredSize(edit, (xui_vec2_t){180, 0});
	XUI_TEST_CHECK(xuiWidgetAddChild(toolbar, edit) == XUI_OK &&
		xuiWindowAddChild(window, toolbar) == XUI_OK &&
		xuiWidgetAddChild(root, window) == XUI_OK,
		"closed window attach tree");
	XUI_TEST_CHECK(xuiWindowSetOpen(window, 1) == XUI_OK,
		"closed window open");

	surface_desc.iWidth = 320;
	surface_desc.iHeight = 200;
	surface_desc.iKind = XUI_SURFACE_KIND_TEXTURE;
	surface_desc.iFormat = XUI_SURFACE_FORMAT_RGBA8;
	surface_desc.iFlags = XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED;
	XUI_TEST_CHECK(proxy.surfaceCreate(&proxy, &target, &surface_desc) == XUI_OK,
		"closed window target");
	XUI_TEST_CHECK(xuiRender(context, target, NULL, 0) == XUI_OK,
		"closed window first render");
	XUI_TEST_CHECK(xuiTextEditGetLineCount(edit) == 1,
		"empty text edit must retain one caret line");
	edit_world = xuiWidgetGetWorldRect(edit);
	x = edit_world.fX + edit_world.fW / 2;
	y = edit_world.fY + edit_world.fH / 2;
	XUI_TEST_CHECK(edit_world.fW > 0 && edit_world.fH > 0,
		"closed window text edit arranged");
	XUI_TEST_CHECK(__xuiPixelEquals(target->pPixels, 320 * 4, x, y, 255, 255, 255, 255),
		"empty text edit missing on first visible frame");

cleanup:
	if (font) xuiFontReleaseChecked(font);
	if (target != NULL) proxy.surfaceDestroy(&proxy, target);
	if (context != NULL) xuiDestroy(context);
	return !iFailed;
}


typedef struct transient_paint_probe {
	int calls[2];
	int fail;
	int exposed;
	uint32_t colors[2];
} transient_paint_probe;

static int paint_transient(xui_widget widget, xui_draw_context draw, uint32_t state, void* user)
{
	transient_paint_probe* probe = user;
	if (state >= 2) return XUI_ERROR_INVALID_ARGUMENT;
	++probe->calls[state];
	probe->exposed |= xuiWidgetGetCacheSurface(widget, state) != NULL;
	if (probe->fail) return XUI_ERROR_INVALID_STATE;
	return __xuiTestSolidDraw(widget, draw, state, &probe->colors[state]);
}

static int transient_paint(void)
{
	xui_test_hooks_t proxy = __xuiTestRecorder();
	xui_context context = NULL;
	xui_widget root = NULL, branch = NULL, leaf = NULL, sibling = NULL;
	xui_surface target = NULL;
	xui_surface_desc_t desc = {.iWidth = 64, .iHeight = 64, .iKind = XUI_SURFACE_KIND_TEXTURE,
		.iFormat = XUI_SURFACE_FORMAT_RGBA8, .iFlags = XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	xui_cache_policy_t policy = {.iSize = sizeof(policy), .iPolicy = XUI_CACHE_POLICY_SUBTREE,
		.iFlags = XUI_CACHE_CLEAR_ON_UPDATE};
	xui_rect_i_t damage = {0, 0, 64, 64};
	uint32_t white = XUI_COLOR_WHITE;
	transient_paint_probe probe = {{0, 0}, 0, 0,
		{XUI_COLOR_RGBA(255, 0, 0, 128), XUI_COLOR_RGBA(0, 255, 0, 128)}};
	content_paint_probe stationary = {{0, 0}, {XUI_COLOR_RGBA(0, 0, 255, 255), 0}};
	int iFailed = 0;
	XUI_TEST_CHECK(xuiCreate(&context) == XUI_OK && xuiTestRecord(context, &proxy) == XUI_OK &&
		xuiSetViewportSize(context, 64, 64) == XUI_OK &&
		xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK &&
		xuiWidgetSetCachePolicy(root, &policy) == XUI_OK &&
		xuiWidgetSetCacheRenderCallback(root, __xuiTestSolidDraw, &white) == XUI_OK, "frame-only root");
	XUI_TEST_CHECK(xuiWidgetCreate(context, &branch) == XUI_OK && xuiWidgetAddChild(root, branch) == XUI_OK &&
		xuiWidgetSetRect(branch, (xui_rect_t){7, 9, 20, 20}) == XUI_OK &&
		xuiWidgetSetOverflow(branch, XUI_OVERFLOW_CLIP) == XUI_OK &&
		xuiWidgetSetCachePolicy(branch, &policy) == XUI_OK, "frame-only branch");
	XUI_TEST_CHECK(xuiWidgetCreate(context, &leaf) == XUI_OK && xuiWidgetAddChild(branch, leaf) == XUI_OK &&
		xuiWidgetSetRect(leaf, (xui_rect_t){4, 5, 30, 30}) == XUI_OK &&
		xuiWidgetSetCacheStateCount(leaf, 2) == XUI_OK &&
		xuiWidgetSetCacheRenderCallback(leaf, paint_transient, &probe) == XUI_OK, "frame-only leaf");
	XUI_TEST_CHECK(xuiWidgetCreate(context, &sibling) == XUI_OK && xuiWidgetAddChild(root, sibling) == XUI_OK &&
		xuiWidgetSetRect(sibling, (xui_rect_t){48, 6, 8, 8}) == XUI_OK &&
		xuiWidgetSetCacheRenderCallback(sibling, paint_content_box, &stationary) == XUI_OK &&
		proxy.surfaceCreate(&proxy, &target, &desc) == XUI_OK &&
		xuiRender(context, target, &damage, 1) == XUI_OK, "warm retained frame");
	int warm_sibling = stationary.calls[0];
	XUI_TEST_CHECK(xuiWidgetGetCacheSurface(leaf, 0) != NULL, "warm retained leaf exists");

	policy.iPolicy = XUI_CACHE_POLICY_NONE;
	policy.iFlags = XUI_CACHE_DRAW_UNCACHED | XUI_CACHE_UPDATE_ALL_STATES | XUI_CACHE_PINNED;
	XUI_TEST_CHECK(xuiWidgetSetCachePolicy(leaf, &policy) == XUI_OK &&
		xuiRenderPrepare(context) == XUI_OK && xuiWidgetGetCacheSurface(leaf, 0) == NULL,
		"prepare alone releases old cache without creating a public frame surface");
	xui_cache_stats_t before = {0}, after = {0};
	XUI_TEST_CHECK(xuiGetCacheStats(context, &before) == XUI_OK, "retained cache baseline after prepare");
	probe.calls[0] = probe.calls[1] = 0;
	probe.exposed = 0;
	for (int i = 0; i < 2; ++i) {
		XUI_TEST_CHECK(xuiRender(context, target, &damage, 1) == XUI_OK &&
			__xuiPixelEquals(target->pPixels, 256, 12, 15, 255, 127, 127, 255) &&
			__xuiPixelEquals(target->pPixels, 256, 28, 15, 255, 255, 255, 255) &&
			__xuiPixelEquals(target->pPixels, 256, 49, 7, 0, 0, 255, 255) &&
			probe.calls[0] == i + 1 && probe.calls[1] == 0 &&
			!probe.exposed && xuiWidgetGetCacheSurface(leaf, 0) == NULL &&
			xuiWidgetGetCacheSurface(leaf, 1) == NULL && stationary.calls[0] == warm_sibling &&
			xuiGetCacheStats(context, &after) == XUI_OK && after.iUsedBytes == before.iUsedBytes &&
			after.iSurfaceCount == before.iSurfaceCount,
			"active state repainted once with clipping and single alpha blend");
	}
	XUI_TEST_CHECK(xuiWidgetSetStateId(leaf, 1) == XUI_OK &&
		xuiRender(context, target, &damage, 1) == XUI_OK && probe.calls[1] == 1 &&
		__xuiPixelEquals(target->pPixels, 256, 12, 15, 127, 255, 127, 255),
		"alternate state painted through the same frame path");
	probe.fail = 1;
	(void)xuiRender(context, target, &damage, 1);
	XUI_TEST_CHECK(xuiWidgetGetCacheSurface(leaf, 1) == NULL &&
		__xuiPixelEquals(target->pPixels, 256, 12, 15, 255, 255, 255, 255),
		"failed paint releases the frame surface");
	probe.fail = 0;
	XUI_TEST_CHECK(xuiRender(context, target, &damage, 1) == XUI_OK &&
		__xuiPixelEquals(target->pPixels, 256, 12, 15, 127, 255, 127, 255),
		"frame painter recovers on next render");

	policy.iFlags = 0;
	int calls = probe.calls[1];
	XUI_TEST_CHECK(xuiWidgetSetCachePolicy(leaf, &policy) == XUI_OK &&
		xuiRender(context, target, &damage, 1) == XUI_OK && probe.calls[1] == calls &&
		__xuiPixelEquals(target->pPixels, 256, 12, 15, 255, 255, 255, 255),
		"unflagged none preserves cache-only behavior");
	policy.iPolicy = XUI_CACHE_POLICY_SELF;
	policy.iFlags = XUI_CACHE_CLEAR_ON_UPDATE;
	XUI_TEST_CHECK(xuiWidgetSetCachePolicy(leaf, &policy) == XUI_OK &&
		xuiRender(context, target, &damage, 1) == XUI_OK && probe.calls[1] == calls + 1 &&
		xuiWidgetGetCacheSurface(leaf, 1) != NULL &&
		__xuiPixelEquals(target->pPixels, 256, 12, 15, 127, 255, 127, 255),
		"retained painting restored");
	XUI_TEST_CHECK(xuiRender(context, target, &damage, 1) == XUI_OK &&
		probe.calls[1] == calls + 1 && stationary.calls[0] == warm_sibling, "retained warm frame remained warm");
cleanup:
	if (target != NULL) proxy.surfaceDestroy(&proxy, target);
	if (context != NULL) xuiDestroy(context);
	return !iFailed;
}


typedef struct cache_budget_probe {
	int calls[3];
	uint32_t colors[3];
} cache_budget_probe;

static int paint_budget_state(xui_widget widget, xui_draw_context draw, uint32_t state, void* user)
{
	cache_budget_probe* probe = user;
	if (state >= 3) return XUI_ERROR_INVALID_ARGUMENT;
	++probe->calls[state];
	return __xuiTestSolidDraw(widget, draw, state, &probe->colors[state]);
}

static int cache_budget(void)
{
	const size_t root_bytes = 64u * 64u * 4u;
	const size_t state_bytes = 16u * 16u * 4u;
	xui_test_hooks_t proxy = __xuiTestRecorder();
	xui_context context = NULL;
	xui_widget root = NULL, card = NULL;
	xui_surface target = NULL;
	xui_draw_context draw = NULL;
	xui_surface_desc_t desc = {.iWidth = 64, .iHeight = 64, .iKind = XUI_SURFACE_KIND_TEXTURE,
		.iFormat = XUI_SURFACE_FORMAT_RGBA8, .iFlags = XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	xui_cache_stats_t stats = {0};
	xui_rect_i_t damage = {0, 0, 64, 64};
	xui_cache_policy_t policy = {.iSize = sizeof(policy), .iPolicy = XUI_CACHE_POLICY_SUBTREE,
		.iFlags = XUI_CACHE_CLEAR_ON_UPDATE};
	uint32_t white = XUI_COLOR_WHITE;
	cache_budget_probe probe = {{0, 0, 0}, {XUI_COLOR_RGBA(255, 0, 0, 128),
		XUI_COLOR_RGBA(0, 255, 0, 128), XUI_COLOR_RGBA(0, 0, 255, 128)}};
	int iFailed = 0;

	XUI_TEST_CHECK(xuiCreate(&context) == XUI_OK && xuiTestRecord(context, &proxy) == XUI_OK &&
		xuiSetViewportSize(context, 64, 64) == XUI_OK &&
		xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK &&
		xuiWidgetSetLayoutType(root, XUI_LAYOUT_COLUMN) == XUI_OK &&
		xuiWidgetSetCachePolicy(root, &policy) == XUI_OK &&
		xuiWidgetSetCacheRenderCallback(root, __xuiTestSolidDraw, &white) == XUI_OK, "budget root");
	policy.iPolicy = XUI_CACHE_POLICY_SELF;
	policy.iFlags |= XUI_CACHE_UPDATE_ALL_STATES | XUI_CACHE_PINNED;
	XUI_TEST_CHECK(xuiWidgetCreate(context, &card) == XUI_OK && xuiWidgetAddChild(root, card) == XUI_OK &&
		xuiWidgetSetSizeMode(card, XUI_SIZE_FIXED, XUI_SIZE_FIXED) == XUI_OK &&
		xuiWidgetSetPreferredSize(card, (xui_vec2_t){16, 16}) == XUI_OK &&
		xuiWidgetSetCachePolicy(card, &policy) == XUI_OK &&
		xuiWidgetSetCacheStateCount(card, 2) == XUI_OK &&
		xuiWidgetSetCacheRenderCallback(card, paint_budget_state, &probe) == XUI_OK &&
		proxy.surfaceCreate(&proxy, &target, &desc) == XUI_OK, "budget subject");
	XUI_TEST_CHECK(xuiWidgetSetStateId(card, 2) == XUI_OK &&
		xuiRender(context, target, &damage, 1) == XUI_OK &&
		xuiWidgetGetCacheStateCount(card) == 3 && xuiWidgetGetCacheStateId(card, 2) == 2 &&
		xuiGetCacheStats(context, &stats) == XUI_OK && stats.iUsedBytes == root_bytes + 3u * state_bytes,
		"unlimited policy warms all states including an unregistered current ID");
	xui_rect_t bounds = xuiWidgetGetWorldRect(card);
	int x = (int)bounds.fX + 2;
	int y = (int)bounds.fY + 2;
	XUI_TEST_CHECK(bounds.fW == 16.0f && bounds.fH == 16.0f &&
		__xuiPixelEquals(target->pPixels, 256, x, y, 127, 127, 255, 255), "warm active state paints once");

	policy.iMaxBytes = 2u * state_bytes;
	XUI_TEST_CHECK(xuiWidgetSetCachePolicy(card, &policy) == XUI_OK &&
		xuiWidgetGetCachePolicy(card).iMaxBytes == policy.iMaxBytes &&
		xuiGetCacheStats(context, &stats) == XUI_OK && stats.iUsedBytes == root_bytes + 2u * state_bytes &&
		xuiWidgetGetCacheSurface(card, 0) && !xuiWidgetGetCacheSurface(card, 1) &&
		xuiWidgetGetCacheSurface(card, 2), "budget-only edit trims immediately and keeps current state");
	XUI_TEST_CHECK(xuiRender(context, target, &damage, 1) == XUI_OK &&
		xuiWidgetGetCacheSurface(card, 2) && xuiWidgetGetCacheStateCount(card) == 3 &&
		__xuiPixelEquals(target->pPixels, 256, x, y, 127, 127, 255, 255), "pinned surfaces remain locally capped");
	int paint_count = probe.calls[0] + probe.calls[1] + probe.calls[2];
	XUI_TEST_CHECK(xuiRender(context, target, &damage, 1) == XUI_OK &&
		probe.calls[0] + probe.calls[1] + probe.calls[2] == paint_count, "budget keeps hot states warm");
	XUI_TEST_CHECK(xuiWidgetSetStateId(card, 1) == XUI_OK &&
		xuiRender(context, target, &damage, 1) == XUI_OK &&
		xuiWidgetGetCacheSurface(card, 1) && !xuiWidgetGetCacheSurface(card, 2) &&
		__xuiPixelEquals(target->pPixels, 256, x, y, 127, 255, 127, 255), "new active state takes precedence");

	policy.iMaxBytes = state_bytes / 4u;
	XUI_TEST_CHECK(xuiWidgetUpdateBegin(card, 1, 0, 0, &draw) == XUI_OK &&
		xuiWidgetSetCachePolicy(card, &policy) == XUI_ERROR_BUSY &&
		xuiWidgetGetCachePolicy(card).iMaxBytes == 2u * state_bytes &&
		xuiWidgetUpdateEnd(card, 1, draw) == XUI_OK, "budget reduction waits for an active manual draw");
	draw = NULL;
	XUI_TEST_CHECK(xuiWidgetSetCachePolicy(card, &policy) == XUI_OK &&
		xuiWidgetUpdateBegin(card, 7, 0, 0, &draw) == XUI_ERROR_LIMIT_EXCEEDED && draw == NULL &&
		xuiWidgetGetCacheStateCount(card) == 3, "oversize manual paint leaves state table unchanged");
	XUI_TEST_CHECK(xuiRenderPrepare(context) == XUI_OK && !xuiWidgetGetCacheSurface(card, 1),
		"prepare without a frame allocates no oversize cache");
	XUI_TEST_CHECK(xuiRender(context, target, &damage, 1) == XUI_OK &&
		__xuiPixelEquals(target->pPixels, 256, x, y, 127, 255, 127, 255) &&
		!xuiWidgetGetCacheSurface(card, 1) && xuiGetCacheStats(context, &stats) == XUI_OK &&
		stats.iUsedBytes == root_bytes, "oversize painter draws once through frame-only composition");

	XUI_TEST_CHECK(xuiWidgetSetPreferredSize(card, (xui_vec2_t){8, 8}) == XUI_OK &&
		xuiRender(context, target, &damage, 1) == XUI_OK &&
		xuiWidgetGetCacheSurface(card, 1) && xuiGetCacheStats(context, &stats) == XUI_OK &&
		stats.iUsedBytes == root_bytes + policy.iMaxBytes &&
		__xuiPixelEquals(target->pPixels, 256, x, y, 127, 255, 127, 255), "layout shrink restores retained painting");
	XUI_TEST_CHECK(xuiWidgetSetPreferredSize(card, (xui_vec2_t){16, 16}) == XUI_OK &&
		xuiRender(context, target, &damage, 1) == XUI_OK &&
		!xuiWidgetGetCacheSurface(card, 1) &&
		__xuiPixelEquals(target->pPixels, 256, x, y, 127, 255, 127, 255), "layout growth uses frame-only painting again");

	policy.iMaxBytes = 0u;
	policy.iTileWidth = 32;
	policy.iTileHeight = 40;
	XUI_TEST_CHECK(xuiWidgetSetCachePolicy(card, &policy) == XUI_OK &&
		xuiRender(context, target, &damage, 1) == XUI_OK &&
		xuiGetCacheStats(context, &stats) == XUI_OK && stats.iUsedBytes == root_bytes + 3u * state_bytes,
		"clearing the limit restores all retained states");
	/* An extra manually painted state must not dirty itself or other warmed slots. */
	paint_count = probe.calls[0] + probe.calls[1] + probe.calls[2];
	XUI_TEST_CHECK(xuiWidgetUpdateBegin(card, UINT32_MAX, XUI_WIDGET_UPDATE_CLEAR, white, &draw) == XUI_OK &&
		xuiWidgetUpdateEnd(card, UINT32_MAX, draw) == XUI_OK, "append a manual state");
	draw = NULL;
	XUI_TEST_CHECK(xuiWidgetSetStateId(card, UINT32_MAX) == XUI_OK &&
		xuiRender(context, target, &damage, 1) == XUI_OK && xuiWidgetGetCacheStateCount(card) == 4 &&
		xuiWidgetGetCacheStateId(card, 3) == UINT32_MAX &&
		__xuiPixelEquals(target->pPixels, 256, x, y, 255, 255, 255, 255) &&
		paint_count == probe.calls[0] + probe.calls[1] + probe.calls[2], "manual state survives first display");
	policy.iTileWidth = 48;
	XUI_TEST_CHECK(xuiWidgetSetCachePolicy(card, &policy) == XUI_OK &&
		xuiWidgetGetCachePolicy(card).iTileWidth == 48 && xuiWidgetGetCachePolicy(card).iTileHeight == 40,
		"numeric policy changes are stored independently");
cleanup:
	if (draw != NULL) (void)xuiWidgetUpdateEnd(card, 1, draw);
	if (target != NULL) proxy.surfaceDestroy(&proxy, target);
	if (context != NULL) xuiDestroy(context);
	return !iFailed;
}

/* Public slot order from the built-in constructors, including combined states. */
static int control_cache_ids(xui_widget widget, const uint32_t* ids, int count)
{
	if (xuiWidgetGetCacheStateCount(widget) != count) return 0;
	for (int i = 0; i < count; ++i) {
		if (xuiWidgetGetCacheStateId(widget, i) != ids[i]) return 0;
		for (int j = 0; j < i; ++j) if (ids[i] == ids[j]) return 0;
	}
	return xuiWidgetSetCacheStateId(widget, 0, ids[1]) == XUI_ERROR_ALREADY_INITIALIZED &&
		xuiWidgetGetCacheStateId(widget, 0) == ids[0];
}

static int control_cache_states(void)
{
	xui_context context = NULL;
	xui_widget widget = NULL, divider = NULL;
	int iFailed = 0;
	XUI_TEST_CHECK(xuiCreate(&context) == XUI_OK, "control state context");
#define CHECK_STATES(name, ...) do { \
		const uint32_t ids[] = {__VA_ARGS__}; \
		XUI_TEST_CHECK(xui##name##Create(context, &widget, NULL) == XUI_OK && \
			control_cache_ids(widget, ids, (int)(sizeof(ids) / sizeof(ids[0]))), #name " cache states"); \
		xuiWidgetDestroy(widget); \
	} while (0)
	CHECK_STATES(Button, 0, 1, 2, 4, 8, 16, 20);
	CHECK_STATES(CheckBox, 0, 1, 2, 4, 8, 16, 17, 18, 20, 24, 32, 33, 34, 36, 40);
	CHECK_STATES(CheckCard, 0, 1, 2, 4, 8, 16, 17, 18, 20, 24, 5, 6, 21, 22);
	CHECK_STATES(Hyperlink, 0, 1, 2, 4, 5, 6);
	CHECK_STATES(Radio, 0, 1, 2, 4, 8, 16, 17, 18, 20, 24);
	CHECK_STATES(Toggle, 0, 1, 2, 4, 8, 16, 17, 18, 20, 24);
	CHECK_STATES(Page, 0, 1, 2, 4, 8);
	CHECK_STATES(RangeSlider, 0, 1, 2, 4, 8, 5);
	CHECK_STATES(ScrollBar, 0, 1, 2, 4, 8);
	CHECK_STATES(Slider, 0, 1, 2, 4, 8, 5);
	CHECK_STATES(VirtualJoystick, 0, 1, 2, 4, 8);
#undef CHECK_STATES
	XUI_TEST_CHECK(xuiSplitLayoutCreate(context, &widget, NULL) == XUI_OK, "split layout");
	for (divider = xuiWidgetGetFirstChild(widget); divider; divider = xuiWidgetGetNextSibling(divider))
		if (divider != xuiSplitLayoutGetPaneWidget(widget, 0) && divider != xuiSplitLayoutGetPaneWidget(widget, 1)) break;
	XUI_TEST_CHECK(control_cache_ids(divider, (uint32_t[]){0, 1, 2, 4, 5, 8, 6}, 7), "divider cache states");
	xuiWidgetDestroy(widget);
cleanup:
	if (context) xuiDestroy(context);
	return !iFailed;
}

static int cache_state_table_growth(void)
{
    const int largeCount=32769;
    const uint32_t retained[]={17,UINT32_MAX,2,0};
    xui_context context=NULL;
    xui_widget widget=NULL;
    xallocationbudget* budget=NULL;
    xallocationscope scope={0};
    xallocationbudgetinfo usage={.Size=sizeof(usage)};
    uint32_t next=1;
    int iFailed=0;
    XUI_TEST_CHECK(xuiCreate(&context)==XUI_OK &&
        xuiWidgetCreate(context,&widget)==XUI_OK && xuiSetRootWidget(context,widget)==XUI_OK,
        "state table context");
    XUI_TEST_CHECK(xrtAllocationBudgetCreate(SIZE_MAX,&budget) && xrtAllocationBudgetEnter(budget,&scope),
        "measure state slot allocation");
    int resize=xuiWidgetSetCacheStateCount(widget,2);
    XUI_TEST_CHECK(xrtAllocationBudgetLeave(&scope) && resize==XUI_OK &&
        xrtAllocationBudgetInfo(budget,&usage) && usage.LiveCount==1 && usage.LiveBytes>0 &&
        usage.LiveBytes%2u==0 && usage.LiveBytes/2u<=SIZE_MAX/(size_t)largeCount, "state slot bytes");
    size_t slotBudget=(usage.LiveBytes/2u)*(size_t)largeCount;
    xrtAllocationBudgetFree(budget);
    budget=NULL;
    XUI_TEST_CHECK(xuiWidgetSetCacheStateCount(widget,4)==XUI_OK &&
        xuiWidgetSetCacheStateId(widget,0,retained[0])==XUI_OK &&
        xuiWidgetSetCacheStateId(widget,1,retained[1])==XUI_OK &&
        xuiWidgetSetCacheStateId(widget,3,retained[3])==XUI_OK, "sparse retained IDs");
    XUI_TEST_CHECK(xrtAllocationBudgetCreate(slotBudget,&budget) && xrtAllocationBudgetEnter(budget,&scope),
        "allow new state slots without the bitmap");
    resize=xuiWidgetSetCacheStateCount(widget,largeCount);
    XUI_TEST_CHECK(xrtAllocationBudgetLeave(&scope) && xrtAllocationBudgetInfo(budget,&usage) &&
        resize==XUI_ERROR_OUT_OF_MEMORY && usage.Rejections>0 && usage.PeakBytes==slotBudget &&
        usage.LiveBytes==0 && xuiWidgetGetCacheStateCount(widget)==4,
        "bitmap allocation failure preserves state table");
    for (int i=0; i<4; ++i)
        XUI_TEST_CHECK(xuiWidgetGetCacheStateId(widget,i)==retained[i], "failed growth preserves cache IDs");
    puts("cache state bitmap allocation failure preserved retained cache state IDs");
    XUI_TEST_CHECK(xuiWidgetSetCacheStateCount(widget,largeCount)==XUI_OK &&
        xuiWidgetGetCacheStateCount(widget)==largeCount, "large state table");
    for (int i=0; i<4; ++i)
        XUI_TEST_CHECK(xuiWidgetGetCacheStateId(widget,i)==retained[i], "retained state ID");
    for (int i=4; i<largeCount; ++i) {
        if (next==2 || next==17) ++next;
        XUI_TEST_CHECK(xuiWidgetGetCacheStateId(widget,i)==next++, "lowest free state ID");
    }
    XUI_TEST_CHECK(xuiWidgetSetCacheStateCount(widget,4)==XUI_OK &&
        xuiWidgetSetCacheStateCount(widget,7)==XUI_OK &&
        xuiWidgetGetCacheStateId(widget,4)==1 && xuiWidgetGetCacheStateId(widget,5)==3 &&
        xuiWidgetGetCacheStateId(widget,6)==4, "resize across allocation paths");
    XUI_TEST_CHECK(xuiWidgetSetCacheStateCount(widget,0)==XUI_OK &&
        xuiWidgetSetCacheStateCount(widget,3)==XUI_OK &&
        xuiWidgetGetCacheStateId(widget,0)==0 && xuiWidgetGetCacheStateId(widget,1)==1 &&
        xuiWidgetGetCacheStateId(widget,2)==2, "grow from empty");
cleanup:
    if (budget) xrtAllocationBudgetFree(budget);
    if (context) xuiDestroy(context);
    return !iFailed;
}

int main(void)
{
	int standalone = content_box_cache_states(XUI_CACHE_POLICY_SELF, 0);
	int subtree = content_box_cache_states(XUI_CACHE_POLICY_SUBTREE, 1);
	if (!standalone || !subtree) return 1;
	if (!cache_transitions()) return 1;
	if (!transient_paint()) return 1;
	if (!cache_budget()) return 1;
	if (!control_cache_states() || !cache_state_table_growth()) return 1;
	if (!closed_window_empty_text_edit_first_paint()) return 1;
	puts("xui_cache_transition_test: passed");
	return 0;
}
