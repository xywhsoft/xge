#include "xui_test_recorder.h"
#include "xui_control_pixel_test.h"

static xui_draw_text_proc draw_text;
static xui_text_measure_proc measure_text;
static xui_font_get_metrics_proc font_metrics;
static xui_font descriptor_font, vertical_font, explicit_font;
static int measures, metric_queries;

static int track_draw(xui_test_hooks proxy, xui_draw_context draw, const xui_text_item_t* item,
	xui_rect_t rect, uint32_t color, uint32_t flags)
{
	if ( strcmp(item->sText, "Descriptor selected") == 0 ) descriptor_font = item->pFont;
	if ( strcmp(item->sText, "Vertical crop") == 0 ) vertical_font = item->pFont;
	if ( strcmp(item->sText, "Explicit") == 0 ) explicit_font = item->pFont;
	return draw_text(proxy, draw, item, rect, color, flags);
}

static int track_measure(xui_test_hooks proxy, const xui_text_item_t* item, xui_vec2_t* size)
{
	++measures;
	return measure_text(proxy, item, size);
}

static int track_metrics(xui_test_hooks proxy, xui_font font, xui_font_metrics_t* metrics)
{
	++metric_queries;
	return font_metrics(proxy, font, metrics);
}

static void configure(xui_test_hooks proxy)
{
	draw_text = proxy->drawText;
	measure_text = proxy->textMeasure;
	font_metrics = proxy->fontGetMetrics;
	proxy->drawText = track_draw;
	proxy->textMeasure = track_measure;
	proxy->fontGetMetrics = track_metrics;
}

static void close_tab(xui_widget tabs, int index, void* user)
{
	(void)tabs; (void)index; (void)user;
}

static void check_last_glyph(xui_widget tabs)
{
	xui_surface cache = xuiWidgetGetCacheSurface(xuiTabsGetButtonWidget(tabs, 0), 0);
	xui_rect_t last = xuiTestSurfaceGetLastTextRect(cache);
	xui_rect_t tab = xuiTabsGetTabRect(tabs, 0);
	xui_rect_t text = xuiTabsGetTextRect(tabs, 0);
	xui_rect_t close = xuiTabsGetCloseRect(tabs, 0);
	PIXEL_CHECK(last.fH > 0 && tab.fY + last.fY + last.fH == text.fY + text.fH);
	PIXEL_CHECK(close.fH > 0 && tab.fY + last.fY + last.fH <= close.fY);
}

static int prepare(pixel_fixture_t* f)
{
	descriptor_font = vertical_font = explicit_font = NULL;
	measures = metric_queries = 0;
	return xuiRenderPrepare(f->context) == XUI_OK;
}

static int click(pixel_fixture_t* f, xui_widget tabs, xui_rect_t rect)
{
	xui_rect_t world = xuiWidgetGetWorldRect(tabs);
	float x = world.fX + rect.fX + rect.fW / 2;
	float y = world.fY + rect.fY + rect.fH / 2;
	return rect.fW > 0 && rect.fH > 0 &&
		xuiInputPointerDown(f->context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(f->context) == XUI_OK &&
		xuiInputPointerUp(f->context, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiDispatchPendingEvents(f->context) == XUI_OK;
}

int main(void)
{
	pixel_fixture_t f;
	xui_widget inherited = NULL, vertical = NULL, fixed = NULL, menu, popup;
	xui_font large = NULL;
	const char* items[] = {"Descriptor first", "Descriptor selected", "Descriptor third", "Descriptor last"};
	const char* vertical_items[] = {"Vertical crop"};
	const char* fixed_items[] = {"Explicit"};
	xui_tabs_desc_t desc = {.iSize = sizeof(desc), .arrItems = items, .iItemCount = 4, .bScrollable = 1};
	xui_tabs_desc_t fixed_desc = {.iSize = sizeof(fixed_desc), .arrItems = fixed_items, .iItemCount = 1,
		.fTabWidth = 80, .fTabHeight = 28};
	xui_style_property_t width = {.iSize = sizeof(width), .sName = "tabs.tab.width",
		.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_FLOAT, .fFloat = 88}};
	xui_style_desc_t named = {.iSize = sizeof(named), .sName = "round33.tabs", .pProperties = &width, .iPropertyCount = 1};
	xui_theme_t theme = {.iSize = sizeof(theme)};
	xui_rect_t backward, forward, list, tab;
	int old_popup_width, new_popup_width, changes;

	if ( !pixel_init_proxy(&f, configure) ) {
		PIXEL_CHECK(0 && "Tabs fixture");
		goto done;
	}
	fixed_desc.pFont = f.font;
	if ( f.proxy.hooks.fontLoadMemory(&f.proxy.hooks, &large, "large", 5, 28, XUI_FONT_FORMAT_TTF) != XUI_OK ||
	     !large || xuiWidgetSetLayoutType(f.root, XUI_LAYOUT_MANUAL) != XUI_OK ||
	     xuiTabsCreate(f.context, &inherited, &desc) != XUI_OK ||
	     xuiTabsCreate(f.context, &vertical, NULL) != XUI_OK ||
	     xuiTabsCreate(f.context, &fixed, &fixed_desc) != XUI_OK ) {
		PIXEL_CHECK(0 && "Tabs setup");
		goto done;
	}
	PIXEL_CHECK(xuiWidgetAddChild(f.root, inherited) == XUI_OK &&
		xuiWidgetAddChild(f.root, vertical) == XUI_OK && xuiWidgetAddChild(f.root, fixed) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetRect(inherited, (xui_rect_t){20, 20, 220, 140}) == XUI_OK &&
		xuiWidgetSetRect(vertical, (xui_rect_t){260, 20, 140, 200}) == XUI_OK &&
		xuiWidgetSetRect(fixed, (xui_rect_t){420, 20, 170, 140}) == XUI_OK);
	PIXEL_CHECK(xuiStyleSetNamed(f.context, &named) == XUI_OK && xuiWidgetSetStyleName(inherited, named.sName) == XUI_OK);
	PIXEL_CHECK(xuiTabsSetPlacement(vertical, XUI_TABS_PLACEMENT_LEFT) == XUI_OK &&
		xuiTabsSetItems(vertical, vertical_items, 1) == XUI_OK && xuiTabsSetClose(vertical, close_tab, 1, NULL) == XUI_OK &&
		xuiTabsSetTabSize(vertical, 104, 42) == XUI_OK);
	PIXEL_CHECK(prepare(&f) && descriptor_font == f.font && vertical_font == f.font && explicit_font == f.font);
	check_last_glyph(vertical);
	PIXEL_CHECK(xuiTabsSetSelected(inherited, 1) == XUI_OK &&
		xuiTabsSetScroll(inherited, 87) == XUI_OK && prepare(&f));
	changes = xuiTabsGetChangeCount(inherited);
	backward = xuiTabsGetScrollBackwardRect(inherited);
	forward = xuiTabsGetScrollForwardRect(inherited);
	list = xuiTabsGetOverflowRect(inherited);
	tab = xuiTabsGetTabRect(inherited, 1);
	PIXEL_CHECK(xuiTabsIsOverflow(inherited) && backward.fW > 0 && forward.fW > 0 && list.fW > 0);
	PIXEL_CHECK(tab.fW == 88 && xuiTabsGetTabRect(fixed, 0).fW == 80 && xuiTabsGetTabBarRect(fixed).fH == 30);
	PIXEL_CHECK(descriptor_font == f.font && xuiTabsGetFont(inherited) == f.font);
	PIXEL_CHECK(xuiTabsGetFont(vertical) == f.font && xuiTabsGetFont(fixed) == f.font);

	PIXEL_CHECK(xuiSetDefaultFont(f.context, large) == XUI_OK && prepare(&f));
	printf("Default font repaint: descriptor=%s, no descriptor=%s, explicit repainted=%d\n",
		descriptor_font == large ? "large" : descriptor_font ? "other" : "none",
		vertical_font == large ? "large" : vertical_font ? "other" : "none", explicit_font != NULL);
	PIXEL_CHECK(descriptor_font == large && vertical_font == large && explicit_font == NULL);
	check_last_glyph(vertical);
	PIXEL_CHECK(xuiTabsGetFont(inherited) == large && xuiTabsGetFont(vertical) == large && xuiTabsGetFont(fixed) == f.font);
	PIXEL_CHECK(xuiTabsGetSelected(inherited) == 1 && xuiTabsGetChangeCount(inherited) == changes);
	pixel_rect(xuiTabsGetScrollBackwardRect(inherited), backward.fX, backward.fY, backward.fW, backward.fH);
	pixel_rect(xuiTabsGetScrollForwardRect(inherited), forward.fX, forward.fY, forward.fW, forward.fH);
	pixel_rect(xuiTabsGetTabRect(inherited, 1), tab.fX, tab.fY, tab.fW, tab.fH);
	PIXEL_CHECK(prepare(&f) && measures == 0 && metric_queries == 0 && !descriptor_font && !vertical_font && !explicit_font);

	menu = xuiTabsGetOverflowMenu(inherited);
	PIXEL_CHECK(menu && click(&f, inherited, list) && prepare(&f) && xuiMenuIsOpen(menu));
	popup = xuiMenuGetPopupWidget(menu);
	new_popup_width = xuiPopupGetPopupRect(popup).fW;
	PIXEL_CHECK(xuiMenuGetFont(menu) == large && new_popup_width > 0);
	PIXEL_CHECK(xuiGetTheme(f.context, &theme) == XUI_OK);
	theme.pFont = f.font;
	PIXEL_CHECK(xuiSetTheme(f.context, &theme) == XUI_OK && prepare(&f));
	old_popup_width = xuiPopupGetPopupRect(popup).fW;
	printf("Open tab-list popup width: %d -> %d\n", new_popup_width, old_popup_width);
	PIXEL_CHECK(xuiMenuIsOpen(menu) && xuiMenuGetFont(menu) == f.font && old_popup_width < new_popup_width);
	PIXEL_CHECK(xuiTabsGetSelected(inherited) == 1 && xuiTabsGetChangeCount(inherited) == changes);
	PIXEL_CHECK(prepare(&f) && measures == 0 && metric_queries == 0);
	PIXEL_CHECK(xuiMenuClose(menu) == XUI_OK);

	/* NULL must restore inheritance even when the explicit font equals today's default. */
	PIXEL_CHECK(xuiTabsSetFont(fixed, NULL) == XUI_OK && prepare(&f));
	PIXEL_CHECK(xuiSetDefaultFont(f.context, large) == XUI_OK && prepare(&f));
	PIXEL_CHECK(explicit_font == large && xuiTabsGetFont(fixed) == large && xuiMenuGetFont(xuiTabsGetOverflowMenu(fixed)) == large);
	PIXEL_CHECK(xuiWidgetSetRect(inherited, (xui_rect_t){20, 20, 410, 140}) == XUI_OK && prepare(&f));
	PIXEL_CHECK(!xuiTabsIsOverflow(inherited) && xuiTabsGetScrollBackwardRect(inherited).fW == 0 &&
		xuiTabsGetScrollForwardRect(inherited).fW == 0 && xuiTabsGetTabRect(inherited, 1).fW == 88 &&
		xuiTabsGetSelected(inherited) == 1 && xuiTabsGetChangeCount(inherited) == changes);
	PIXEL_CHECK(xuiWidgetSetRect(inherited, (xui_rect_t){20, 20, 220, 140}) == XUI_OK && prepare(&f));
	PIXEL_CHECK(click(&f, inherited, xuiTabsGetScrollForwardRect(inherited)) && prepare(&f) &&
		xuiTabsGetScroll(inherited) > 0 && xuiTabsGetSelected(inherited) == 1 && xuiTabsGetChangeCount(inherited) == changes);
done:
	pixel_cleanup(&f);
	if ( large ) f.proxy.hooks.fontDestroy(&f.proxy.hooks, large);
	return pixel_result("xui_tabs_default_font_test");
}
