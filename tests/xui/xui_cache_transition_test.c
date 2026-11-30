#define main xui_render_schedule_reference_main
#include "xui_render_schedule_test.c"
#undef main

static int cache_transitions(void)
{
	xui_proxy_t proxy = __xuiTestProxy();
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
		xuiSetProxy(context, &proxy) == XUI_OK &&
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
	xui_proxy_t proxy = __xuiTestProxy();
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

	XUI_TEST_CHECK(xuiCreate(&context) == XUI_OK && xuiSetProxy(context, &proxy) == XUI_OK &&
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

static int empty_edit_font_metrics(xui_proxy proxy, xui_font font, xui_font_metrics_t* metrics)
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
	xui_proxy_t proxy = __xuiTestProxy();
	struct xui_font_t font = {0};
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
		xuiSetProxy(context, &proxy) == XUI_OK &&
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
	edit_desc.pFont = &font;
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
	if (target != NULL) proxy.surfaceDestroy(&proxy, target);
	if (context != NULL) xuiDestroy(context);
	return !iFailed;
}

int main(void)
{
	int standalone = content_box_cache_states(XUI_CACHE_POLICY_SELF, 0);
	int subtree = content_box_cache_states(XUI_CACHE_POLICY_SUBTREE, 1);
	if (!standalone || !subtree) return 1;
	if (!cache_transitions()) return 1;
	if (!closed_window_empty_text_edit_first_paint()) return 1;
	puts("xui_cache_transition_test: passed");
	return 0;
}
