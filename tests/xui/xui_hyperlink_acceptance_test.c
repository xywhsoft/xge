#include "xui_control_pixel_test.h"

static const uint32_t visual_states[] = {
	0, XUI_WIDGET_STATE_HOVER, XUI_WIDGET_STATE_ACTIVE, XUI_WIDGET_STATE_FOCUS,
	XUI_WIDGET_STATE_HOVER | XUI_WIDGET_STATE_FOCUS,
	XUI_WIDGET_STATE_ACTIVE | XUI_WIDGET_STATE_FOCUS
};

static void count_action(xui_widget widget, void* user)
{
	(void)widget;
	++*(int*)user;
}

static void pointer(pixel_fixture_t* f, int down, int x, int y)
{
	const int left = XUI_POINTER_BUTTON_LEFT;
	PIXEL_CHECK((down ? xuiInputPointerDown : xuiInputPointerUp)(f->context, x, y, left, down ? left : 0) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
}

static void interaction(pixel_fixture_t* f, xui_widget host, xui_widget link)
{
	int clicks = 0, cancels = 0;
	uint32_t result = 0;
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	PIXEL_CHECK(xuiHyperlinkSetClick(link, count_action, &clicks) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetCancelAction(host, count_action, &cancels) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetOverflow(host, XUI_OVERFLOW_HIDDEN) == XUI_OK && xuiLayout(f->context) == XUI_OK);
	PIXEL_CHECK(xuiHitTest(f->context, 96, 37, XUI_WIDGET_HIT_DEFAULT) == link);
	PIXEL_CHECK(xuiHitTest(f->context, 100, 37, XUI_WIDGET_HIT_DEFAULT) != link);
	pointer(f, 1, 96, 37);
	PIXEL_CHECK(xuiGetPointerCapture(f->context) == link);
	pointer(f, 0, 100, 37);
	PIXEL_CHECK(xuiGetPointerCapture(f->context) == NULL && clicks == 0 &&
		!(xuiHyperlinkGetState(link) & XUI_WIDGET_STATE_ACTIVE));
	pointer(f, 1, 96, 37);
	pointer(f, 0, 96, 37);
	PIXEL_CHECK(clicks == 1 && xuiHyperlinkGetClickCount(link) == 1);

	PIXEL_CHECK(xuiSetFocusWidget(f->context, NULL) == XUI_OK);
	PIXEL_CHECK(xuiInputKeyDown(f->context, XUI_KEY_TAB, XUI_MOD_SHIFT) == XUI_OK &&
		xuiGetFocusWidget(f->context) == link && xuiDispatchPendingEvents(f->context) == XUI_OK);
	PIXEL_CHECK(xuiInputKeyDown(f->context, XUI_KEY_SPACE, 0) == XUI_OK &&
		(xuiHyperlinkGetState(link) & XUI_WIDGET_STATE_ACTIVE) && clicks == 1);
	PIXEL_CHECK(xuiInputKeyDownEx(f->context, XUI_KEY_ESCAPE, 0, &result) == XUI_OK &&
		(result & XUI_INPUT_RESULT_CONSUMED) && cancels == 1 && xuiGetFocusWidget(f->context) == link);
	PIXEL_CHECK(!(xuiHyperlinkGetState(link) & XUI_WIDGET_STATE_ACTIVE));
	PIXEL_CHECK(xuiInputKeyUp(f->context, XUI_KEY_SPACE, 0) == XUI_OK && clicks == 1);
	const int before_repeat = clicks;
	PIXEL_CHECK(xuiInputKeyDown(f->context, XUI_KEY_SPACE, 0) == XUI_OK && xuiInputKeyDown(f->context, XUI_KEY_ESCAPE, 0) == XUI_OK && cancels == 2);
	PIXEL_CHECK(xuiInputKeyDown(f->context, XUI_KEY_SPACE, 0) == XUI_OK && !(xuiHyperlinkGetState(link) & XUI_WIDGET_STATE_ACTIVE));
	PIXEL_CHECK(xuiInputKeyUp(f->context, XUI_KEY_SPACE, 0) == XUI_OK && clicks == before_repeat);
	const int before_space = clicks;
	PIXEL_CHECK(xuiInputKeyDown(f->context, XUI_KEY_SPACE, 0) == XUI_OK && xuiInputKeyUp(f->context, XUI_KEY_SPACE, 0) == XUI_OK && clicks == before_space + 1);
	const int before_enter = clicks;
	PIXEL_CHECK(xuiInputKeyDown(f->context, XUI_KEY_ENTER, 0) == XUI_OK && clicks == before_enter + 1);

	PIXEL_CHECK(xuiWidgetGetAccessibleNodeCount(link) == 1 && xuiWidgetGetAccessibleNode(link, 0, &node) == XUI_OK);
	PIXEL_CHECK(node.iRole == XUI_ACCESSIBLE_ROLE_LINK && node.sName && strcmp(node.sName, "Open settings") == 0);
	PIXEL_CHECK((node.iState & (XUI_ACCESSIBLE_STATE_FOCUSABLE | XUI_ACCESSIBLE_STATE_FOCUSED)) ==
		(XUI_ACCESSIBLE_STATE_FOCUSABLE | XUI_ACCESSIBLE_STATE_FOCUSED));
	PIXEL_CHECK((node.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE)) != 0);
	PIXEL_CHECK(xuiWidgetSetAccessibleName(link, "Settings link") == XUI_OK &&
		xuiWidgetGetAccessibleNode(link, 0, &node) == XUI_OK && node.sName && strcmp(node.sName, "Settings link") == 0);
	const int before_disable = clicks;
	PIXEL_CHECK(xuiInputKeyDown(f->context, XUI_KEY_SPACE, 0) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetEnabled(host, 0) == XUI_OK && xuiDispatchPendingEvents(f->context) == XUI_OK);
	PIXEL_CHECK(xuiWidgetGetAccessibleNode(link, 0, &node) == XUI_OK &&
		(node.iState & XUI_ACCESSIBLE_STATE_DISABLED) && !(node.iState & XUI_ACCESSIBLE_STATE_FOCUSED));
	PIXEL_CHECK(xuiWidgetPerformAccessibleAction(link, node.iId, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL) == XUI_ERROR_INVALID_ARGUMENT);
	PIXEL_CHECK(xuiWidgetSetEnabled(host, 1) == XUI_OK && xuiSetFocusWidget(f->context, link) == XUI_OK);
	PIXEL_CHECK(xuiInputKeyUp(f->context, XUI_KEY_SPACE, 0) == XUI_OK && clicks == before_disable);
	PIXEL_CHECK(xuiWidgetPerformAccessibleAction(link, node.iId, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL) == XUI_OK && clicks == before_disable + 1);
	PIXEL_CHECK(xuiWidgetSetCancelAction(host, NULL, NULL) == XUI_OK);
	PIXEL_CHECK(xuiHyperlinkSetClick(link, NULL, NULL) == XUI_OK);
}

static void cache(pixel_fixture_t* f, xui_widget link)
{
	const uint32_t flags = XUI_TEXT_RTL | XUI_TEXT_ALIGN_RIGHT | XUI_TEXT_CLIP;
	const uint32_t focus_color = XUI_COLOR_RGBA(40, 147, 189, 255);
	const uint32_t text_colors[] = {XUI_COLOR_RGBA(50, 99, 90, 255), XUI_COLOR_RGBA(20, 158, 100, 255),
		XUI_COLOR_RGBA(134, 82, 198, 255), XUI_COLOR_RGBA(42, 42, 42, 255)};
	const xui_style_property_t focus = {.iSize = sizeof(focus), .sName = "hyperlink.focus.color",
		.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_COLOR, .iColor = focus_color}};
	int cold_shapes = 0, cold_draws = 0, warm_updates = 0;
	const float dpi_values[] = {1, 1.25f, 1.5f, 2};
	PIXEL_CHECK(xuiHyperlinkSetText(link, "\xd7\x90\xd7\x91-42\n\xd7\x92\xd7\x93-7") == XUI_OK &&
		xuiHyperlinkSetTextFlags(link, flags) == XUI_OK &&
		xuiHyperlinkSetUnderline(link, 0, 1, 1) == XUI_OK &&
		xuiHyperlinkSetTextColors(link, text_colors[0], text_colors[1], text_colors[2], text_colors[3]) == XUI_OK &&
		xuiWidgetSetInlineStyle(link, &focus, 1) == XUI_OK);
	for (size_t dpi = 0; dpi < sizeof(dpi_values) / sizeof(*dpi_values); ++dpi) {
		xui_vec2_t full_size = {0};
		PIXEL_CHECK(xuiSetVirtualDpi(f->context, dpi_values[dpi]) == XUI_OK);
		PIXEL_CHECK(xuiWidgetMeasureContent(link, (xui_vec2_t){120, 120}, &full_size) == XUI_OK &&
			full_size.fY > 0 && full_size.fY <= 72);
		const xui_thickness_t padding[] = {{0, 0, 12, 8}, {12, 8, 0, 0}, {12, 8, 0, 72 - ceilf(full_size.fY / 2)}};
		for (int step = 0; step < 3; ++step) {
			int draws[sizeof(visual_states) / sizeof(*visual_states)] = {0};
			xui_render_stats_t stats = {.iSize = sizeof(stats)};
			xui_vec2_t size;
			PIXEL_CHECK(xuiWidgetSetPadding(link, padding[step]) == XUI_OK && xuiLayout(f->context) == XUI_OK);
			xuiTestRecorderResetTextCounters(&f->proxy);
			PIXEL_CHECK(xuiWidgetMeasureContent(link, (xui_vec2_t){0, 0}, &size) == XUI_OK && size.fX == 0 && size.fY == 0);
			PIXEL_CHECK(xuiTestRecorderGetTextShapeCount(&f->proxy) == 0 && xuiTestRecorderGetTextMeasureCount(&f->proxy) == 0);
			for (size_t v = 0; v < sizeof(visual_states) / sizeof(*visual_states); ++v) {
				xui_surface s = xuiWidgetGetCacheSurface(link, visual_states[v]);
				draws[v] = s ? xuiTestSurfaceGetTextDrawCount(s) : 0;
			}
			PIXEL_CHECK(xuiRenderPrepare(f->context) == XUI_OK);
			xui_rect_t content = xuiWidgetGetContentRect(link);
			xui_rect_t outer = xuiWidgetGetWorldRect(link);
			PIXEL_CHECK(outer.fX == 36 && outer.fY == 28 && outer.fW == 120 && outer.fH == 80);
			int shapes = xuiTestRecorderGetTextShapeCount(&f->proxy);
			cold_shapes += shapes;
			PIXEL_CHECK(shapes == 1 && xuiTestRecorderGetTextMeasureCount(&f->proxy) == 0);
			PIXEL_CHECK((f->proxy.iLastTextShapeFlags & XUI_TEXT_SHAPE_RTL) != 0);
			for (size_t v = 0; v < sizeof(visual_states) / sizeof(*visual_states); ++v) {
				xui_surface s = xuiWidgetGetCacheSurface(link, visual_states[v]);
				PIXEL_CHECK(s != NULL);
				if (!s) continue;
				xui_rect_t text = xuiTestSurfaceGetLastTextRect(s);
				int count = xuiTestSurfaceGetTextDrawCount(s);
				PIXEL_CHECK(count - draws[v] == (step == 2 ? 1 : 2));
				cold_draws += count - draws[v];
				PIXEL_CHECK(text.fX == content.fX && text.fW == content.fW && text.fH > 0 &&
					text.fY >= content.fY && text.fY + text.fH <= content.fY + content.fH);
				const char* expected = step == 2 ? "\xd7\x90\xd7\x91-42" : "\xd7\x92\xd7\x93-7";
				PIXEL_CHECK(strcmp(xuiTestSurfaceGetLastText(s), expected) == 0);
				int color_index = (visual_states[v] & XUI_WIDGET_STATE_ACTIVE) ? 2 :
					(visual_states[v] & XUI_WIDGET_STATE_HOVER) ? 1 : 0;
				PIXEL_CHECK(xuiTestSurfaceGetLastTextColor(s) == text_colors[color_index]);
				if (visual_states[v] & XUI_WIDGET_STATE_FOCUS) {
					xui_rect_t stroke = xuiTestSurfaceGetLastRectFillColorRect(s, focus_color);
					pixel_rect(stroke, content.fX, content.fY, content.fW, content.fH);
				}
			}
			xuiTestRecorderResetTextCounters(&f->proxy);
			PIXEL_CHECK(xuiRenderPrepare(f->context) == XUI_OK && xuiGetRenderStats(f->context, &stats) == XUI_OK);
			warm_updates += stats.iUpdatedCaches;
			PIXEL_CHECK(stats.iUpdatedCaches == 0 && xuiTestRecorderGetTextShapeCount(&f->proxy) == 0 &&
				xuiTestRecorderGetTextMeasureCount(&f->proxy) == 0);
		}
	}
	printf("Cache: 12 invalidated and 12 quiet frames, %d shape calls, %d recorded text draws, %d quiet cache updates\n",
		cold_shapes, cold_draws, warm_updates);
}

typedef struct retirement_t {
	int callbacks;
	int retired;
} retirement_t;

static void destroy_link(xui_widget widget, void* user)
{
	retirement_t* state = user;
	++state->callbacks;
	PIXEL_CHECK(xuiHyperlinkGetClickCount(widget) == 1 && !(xuiHyperlinkGetState(widget) & XUI_WIDGET_STATE_ACTIVE));
	PIXEL_CHECK(xuiWidgetDestroyChecked(widget) >= XUI_OK);
}

static void retired(void* user)
{
	++((retirement_t*)user)->retired;
}

static void lifetime(pixel_fixture_t* f, xui_widget host, int key)
{
	xui_widget link = NULL;
	xui_lifetime_link_t watch = {0};
	retirement_t state = {0};
	const xui_hyperlink_desc_t desc = {.iSize = sizeof(desc), .sText = "Close this link"};
	PIXEL_CHECK(xuiHyperlinkCreate(f->context, &link, &desc) == XUI_OK && link);
	if (!link) return;
	PIXEL_CHECK(xuiWidgetSetRect(link, (xui_rect_t){4, 4, 64, 24}) == XUI_OK &&
		xuiWidgetAddChild(host, link) == XUI_OK && xuiRenderPrepare(f->context) == XUI_OK);
	int destroyed = xuiTestRecorderGetSurfaceDestroyCount(&f->proxy);
	PIXEL_CHECK(xuiWidgetLifetimeWatch(link, &watch, retired, &state) == XUI_OK);
	PIXEL_CHECK(xuiHyperlinkSetClick(link, destroy_link, &state) == XUI_OK);
	if (key) {
		PIXEL_CHECK(xuiSetFocusWidget(f->context, link) == XUI_OK);
		PIXEL_CHECK(xuiInputKeyDown(f->context, key, 0) == XUI_OK);
		if (key == XUI_KEY_SPACE) PIXEL_CHECK(xuiInputKeyUp(f->context, key, 0) == XUI_OK);
	} else {
		pointer(f, 1, 30, 30);
		pointer(f, 0, 30, 30);
	}
	PIXEL_CHECK(state.callbacks == 1 && state.retired == 1 && xuiWidgetGetChildCount(host) == 0);
	PIXEL_CHECK(xuiGetFocusWidget(f->context) == NULL && xuiGetPointerCapture(f->context) == NULL);
	PIXEL_CHECK(xuiRenderPrepare(f->context) == XUI_OK && xuiTestRecorderGetSurfaceDestroyCount(&f->proxy) == destroyed + 6);
	xuiLifetimeUnwatch(&watch);
	if (!state.retired) (void)xuiWidgetDestroyChecked(link);
}

int main(void)
{
	pixel_fixture_t f;
	xui_widget host = NULL, link = NULL;
	PIXEL_CHECK(pixel_init(&f));
	if (g_failures) goto done;
	PIXEL_CHECK(xuiWidgetCreate(f.context, &host) == XUI_OK && host);
	char text[] = "Open settings";
	xui_hyperlink_desc_t desc = {.iSize = sizeof(desc), .sText = text};
	PIXEL_CHECK(xuiHyperlinkCreate(f.context, &link, &desc) == XUI_OK && link);
	if (!host || !link) goto done;
	text[0] = '?';
	PIXEL_CHECK(strcmp(xuiHyperlinkGetText(link), "Open settings") == 0);
	PIXEL_CHECK(xuiWidgetSetRect(host, (xui_rect_t){20, 20, 80, 100}) == XUI_OK &&
		xuiWidgetSetRect(link, (xui_rect_t){16, 8, 120, 80}) == XUI_OK &&
		xuiWidgetAddChild(f.root, host) == XUI_OK && xuiWidgetAddChild(host, link) == XUI_OK);
	interaction(&f, host, link);
	cache(&f, link);
	PIXEL_CHECK(xuiWidgetDestroyChecked(link) == XUI_OK);
	lifetime(&f, host, 0);
	lifetime(&f, host, XUI_KEY_SPACE);
	lifetime(&f, host, XUI_KEY_ENTER);
done:
	pixel_cleanup(&f);
	return pixel_result("xui_hyperlink_acceptance_test");
}
