#include "xui_control_pixel_test.h"

typedef struct font_control_t {
	const char* name;
	int (*create)(xui_context, xui_widget*);
	int (*set_text)(xui_widget, const char*);
	int (*set_font)(xui_widget, xui_font);
	xui_font (*get_font)(xui_widget);
} font_control_t;

#define FONT_CONTROL(type) \
	static int create_##type(xui_context context, xui_widget* out) \
	{ return xui##type##Create(context, out, NULL); }
FONT_CONTROL(Label)
FONT_CONTROL(Button)
FONT_CONTROL(Hyperlink)
FONT_CONTROL(CheckBox)
FONT_CONTROL(Toggle)
#undef FONT_CONTROL
#define FONT_CASE(type) {#type, create_##type, xui##type##SetText, xui##type##SetFont, xui##type##GetFont}
static const font_control_t controls[] = {
	FONT_CASE(Label), FONT_CASE(Button), FONT_CASE(Hyperlink),
	FONT_CASE(CheckBox), FONT_CASE(Toggle)
};
#undef FONT_CASE

static xui_text_shape_proc base_shape;
static xui_draw_text_proc base_draw;
static xui_font observed[2];
static const char* const texts[] = {"inherited font", "explicit font"};

static void observe(const xui_text_item_t* item)
{
	if ( !item || !item->sText ) return;
	for ( size_t i = 0; i < sizeof(texts) / sizeof(*texts); ++i )
		if ( strcmp(item->sText, texts[i]) == 0 ) observed[i] = item->pFont;
}

static int track_shape(xui_test_hooks group, const xui_text_item_t* item, xui_text_shape_t* shape)
{
	observe(item);
	return base_shape(group, item, shape);
}

static int track_draw(xui_test_hooks group, xui_draw_context draw,
	const xui_text_item_t* item, xui_rect_t rect, uint32_t color, uint32_t flags)
{
	observe(item);
	return base_draw(group, draw, item, rect, color, flags);
}

static void configure(xui_test_hooks group)
{
	base_shape = group->textShape;
	base_draw = group->drawText;
	group->textShape = track_shape;
	group->drawText = track_draw;
}

static xui_vec2_t measure(xui_widget widget)
{
	xui_vec2_t size = {0};
	PIXEL_CHECK(xuiWidgetMeasureContent(widget, (xui_vec2_t){400, 100}, &size) == XUI_OK);
	return size;
}

static void font_case(const font_control_t* control)
{
	pixel_fixture_t f;
	xui_font large = NULL;
	xui_widget pair[2] = {0};
	xui_vec2_t initial[2];
	xui_vec2_t inherited;
	xui_vec2_t explicit_size;
	xui_theme_t theme = {.iSize = sizeof(theme)};
	int before = g_failures;

	if ( !pixel_init_proxy(&f, configure) ) {
		PIXEL_CHECK(0 && "font fixture");
		pixel_cleanup(&f);
		return;
	}
	PIXEL_CHECK(f.proxy.hooks.fontLoadMemory(&f.proxy.hooks, &large, "large", 5,
		30, XUI_FONT_FORMAT_TTF) == XUI_OK && large);
	for ( size_t i = 0; i < sizeof(pair) / sizeof(*pair); ++i ) {
		PIXEL_CHECK(control->create(f.context, &pair[i]) == XUI_OK && pair[i]);
		if ( !pair[i] ) goto cleanup;
		PIXEL_CHECK(control->set_text(pair[i], texts[i]) == XUI_OK);
		PIXEL_CHECK(xuiWidgetSetRect(pair[i], (xui_rect_t){10, 10 + 70 * i, 300, 60}) == XUI_OK);
		PIXEL_CHECK(xuiWidgetAddChild(f.root, pair[i]) == XUI_OK);
	}
	if ( !large ) goto cleanup;
	PIXEL_CHECK(control->set_font(pair[1], f.font) == XUI_OK);
	observed[0] = observed[1] = NULL;
	PIXEL_CHECK(xuiLayout(f.context) == XUI_OK && xuiRenderPrepare(f.context) == XUI_OK);
	PIXEL_CHECK(observed[0] == f.font && observed[1] == f.font);
	initial[0] = measure(pair[0]); initial[1] = measure(pair[1]);

	/* The name can be registered or rebound after styles and caches are warm. */
	const xui_style_property_t style = {.iSize = sizeof(style), .sName = "font.name",
		.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_STRING, .sText = "live"}};
	PIXEL_CHECK(xuiWidgetSetInlineStyle(pair[1], &style, 1) == XUI_OK && xuiRenderPrepare(f.context) == XUI_OK);
	observed[0] = observed[1] = NULL;
	PIXEL_CHECK(xuiRegisterFont(f.context, "live", large) == XUI_OK &&
		(xuiWidgetGetDirtyFlags(pair[1]) & XUI_WIDGET_DIRTY_LAYOUT) && xuiRenderPrepare(f.context) == XUI_OK);
	PIXEL_CHECK(!observed[0] && observed[1] == large && measure(pair[1]).fX > initial[1].fX);
	observed[0] = observed[1] = NULL;
	PIXEL_CHECK(xuiRegisterFont(f.context, "live", large) == XUI_OK &&
		xuiRegisterFont(f.context, "unused", f.font) == XUI_OK && xuiRenderPrepare(f.context) == XUI_OK);
	PIXEL_CHECK(!observed[0] && !observed[1]);
	PIXEL_CHECK(xuiRegisterFont(f.context, "live", f.font) == XUI_OK && xuiRenderPrepare(f.context) == XUI_OK);
	PIXEL_CHECK(!observed[0] && observed[1] == f.font && measure(pair[1]).fX == initial[1].fX);
	PIXEL_CHECK(xuiWidgetSetInlineStyle(pair[1], NULL, 0) == XUI_OK && xuiRenderPrepare(f.context) == XUI_OK);

	observed[0] = observed[1] = NULL;
	PIXEL_CHECK(xuiSetDefaultFont(f.context, large) == XUI_OK);
	PIXEL_CHECK(xuiLayout(f.context) == XUI_OK && xuiRenderPrepare(f.context) == XUI_OK);
	PIXEL_CHECK(observed[0] == large && observed[1] == NULL);
	PIXEL_CHECK(control->get_font(pair[0]) == large && control->get_font(pair[1]) == f.font);
	inherited = measure(pair[0]); explicit_size = measure(pair[1]);
	PIXEL_CHECK(inherited.fX > initial[0].fX && inherited.fY > initial[0].fY);
	PIXEL_CHECK(explicit_size.fX == initial[1].fX && explicit_size.fY == initial[1].fY);

	observed[0] = observed[1] = NULL;
	PIXEL_CHECK(xuiSetDefaultFont(f.context, large) == XUI_OK && xuiRenderPrepare(f.context) == XUI_OK);
	PIXEL_CHECK(observed[0] == NULL && observed[1] == NULL);
	PIXEL_CHECK(xuiGetTheme(f.context, &theme) == XUI_OK);
	theme.pFont = f.font;
	observed[0] = observed[1] = NULL;
	PIXEL_CHECK(xuiSetTheme(f.context, &theme) == XUI_OK && xuiLayout(f.context) == XUI_OK &&
		xuiRenderPrepare(f.context) == XUI_OK);
	PIXEL_CHECK(observed[0] == f.font && control->get_font(pair[0]) == f.font);
	inherited = measure(pair[0]);
	PIXEL_CHECK(inherited.fX == initial[0].fX && inherited.fY == initial[0].fY);

	PIXEL_CHECK(control->set_font(pair[1], NULL) == XUI_OK);
	observed[0] = observed[1] = NULL;
	PIXEL_CHECK(xuiSetDefaultFont(f.context, large) == XUI_OK && xuiLayout(f.context) == XUI_OK &&
		xuiRenderPrepare(f.context) == XUI_OK);
	PIXEL_CHECK(observed[0] == large && observed[1] == large && control->get_font(pair[1]) == large);
	PIXEL_CHECK(control->set_font(pair[1], large) == XUI_OK &&
		xuiWidgetSetInlineStyle(pair[1], &style, 1) == XUI_OK && xuiRenderPrepare(f.context) == XUI_OK);
	observed[0] = observed[1] = NULL;
	xuiClearFonts(f.context);
	PIXEL_CHECK((xuiWidgetGetDirtyFlags(pair[0]) & XUI_WIDGET_DIRTY_LAYOUT) &&
		(xuiWidgetGetDirtyFlags(pair[1]) & XUI_WIDGET_DIRTY_LAYOUT));
	PIXEL_CHECK(xuiRenderPrepare(f.context) == XUI_OK && observed[1] == large);
cleanup:
	printf("%s default font: %d failures\n", control->name, g_failures - before);
	pixel_cleanup(&f);
	if ( large ) f.proxy.hooks.fontDestroy(&f.proxy.hooks, large);
}

static void panel_font_case(void)
{
	pixel_fixture_t f;
	xui_font large = NULL;
	xui_widget panel = NULL, title;
	int before = g_failures;
	if ( !pixel_init_proxy(&f, configure) ) {
		PIXEL_CHECK(0 && "panel fixture");
		pixel_cleanup(&f);
		return;
	}
	PIXEL_CHECK(f.proxy.hooks.fontLoadMemory(&f.proxy.hooks, &large, "large", 5,
		30, XUI_FONT_FORMAT_TTF) == XUI_OK && large);
	PIXEL_CHECK(xuiPanelCreate(f.context, &panel, NULL) == XUI_OK && panel);
	if ( !large || !panel ) goto cleanup;
	PIXEL_CHECK(xuiPanelSetTitle(panel, texts[0]) == XUI_OK);
	title = xuiPanelGetTitleWidget(panel);
	PIXEL_CHECK(title != NULL);
	PIXEL_CHECK(xuiWidgetSetRect(panel, (xui_rect_t){10, 10, 300, 100}) == XUI_OK);
	PIXEL_CHECK(xuiWidgetAddChild(f.root, panel) == XUI_OK && xuiLayout(f.context) == XUI_OK);
	PIXEL_CHECK(xuiPanelSetFont(panel, f.font) == XUI_OK);
	PIXEL_CHECK(xuiSetDefaultFont(f.context, large) == XUI_OK && xuiLayout(f.context) == XUI_OK);
	PIXEL_CHECK(xuiLabelGetFont(title) == f.font);
	PIXEL_CHECK(xuiPanelSetFont(panel, NULL) == XUI_OK && xuiLabelGetFont(title) == large);
	PIXEL_CHECK(xuiRenderPrepare(f.context) == XUI_OK);
	observed[0] = NULL;
	PIXEL_CHECK(xuiSetDefaultFont(f.context, f.font) == XUI_OK && xuiLayout(f.context) == XUI_OK &&
		xuiRenderPrepare(f.context) == XUI_OK);
	PIXEL_CHECK(xuiLabelGetFont(title) == f.font && observed[0] == f.font);
cleanup:
	printf("Panel title font: %d failures\n", g_failures - before);
	pixel_cleanup(&f);
	if ( large ) f.proxy.hooks.fontDestroy(&f.proxy.hooks, large);
}

static void breadcrumb_font_case(void)
{
	static const xui_breadcrumb_item_t items[] = {
		{.sText = "inherited font", .bClickable = 1}, {.sText = "Second folder", .bClickable = 1}
	};
	const xui_breadcrumb_desc_t desc = {.iSize = sizeof(desc), .pItems = items, .iItemCount = 2};
	const xui_style_property_t style = {.iSize = sizeof(style), .sName = "font.name",
		.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_STRING,
			.sText = "breadcrumb-override"}};
	pixel_fixture_t f;
	xui_widget trail = NULL;
	xui_font large = NULL;
	xui_theme_t theme = {.iSize = sizeof(theme)};
	xui_rect_t initial_first, initial_second, initial_separator;
	int before = g_failures;
	if ( !pixel_init_proxy(&f, configure) ) {
		PIXEL_CHECK(0 && "breadcrumb font fixture");
		goto cleanup;
	}
	PIXEL_CHECK(f.proxy.hooks.fontLoadMemory(&f.proxy.hooks, &large, "large", 5, 30,
		XUI_FONT_FORMAT_TTF) == XUI_OK && large);
	PIXEL_CHECK(xuiBreadcrumbCreate(f.context, &trail, &desc) == XUI_OK && trail);
	if ( !large || !trail ) goto cleanup;
	PIXEL_CHECK(xuiWidgetSetRect(trail, (xui_rect_t){10, 10, 460, 44}) == XUI_OK &&
		xuiWidgetAddChild(f.root, trail) == XUI_OK);
	observed[0] = NULL;
	PIXEL_CHECK(xuiLayout(f.context) == XUI_OK && xuiRenderPrepare(f.context) == XUI_OK);
	PIXEL_CHECK(observed[0] == f.font && xuiBreadcrumbGetFont(trail) == f.font);
	initial_first = xuiBreadcrumbGetItemRect(trail, 0);
	initial_second = xuiBreadcrumbGetItemRect(trail, 1);
	initial_separator = xuiBreadcrumbGetSeparatorRect(trail, 0);
	PIXEL_CHECK(initial_first.fW > 0 && initial_separator.fW > 0);

	observed[0] = NULL;
	PIXEL_CHECK(xuiSetDefaultFont(f.context, large) == XUI_OK && xuiLayout(f.context) == XUI_OK &&
		xuiRenderPrepare(f.context) == XUI_OK);
	PIXEL_CHECK(observed[0] == large && xuiBreadcrumbGetFont(trail) == large);
	PIXEL_CHECK(xuiBreadcrumbGetItemRect(trail, 0).fW > initial_first.fW &&
		xuiBreadcrumbGetSeparatorRect(trail, 0).fW > initial_separator.fW &&
		xuiBreadcrumbGetItemRect(trail, 1).fX > initial_second.fX);
	observed[0] = NULL;
	PIXEL_CHECK(xuiSetDefaultFont(f.context, large) == XUI_OK && xuiRenderPrepare(f.context) == XUI_OK && !observed[0]);
	PIXEL_CHECK(xuiBreadcrumbSetFont(trail, f.font) == XUI_OK && xuiLayout(f.context) == XUI_OK &&
		xuiRenderPrepare(f.context) == XUI_OK && observed[0] == f.font);
	observed[0] = NULL;
	PIXEL_CHECK(xuiSetDefaultFont(f.context, f.font) == XUI_OK && xuiLayout(f.context) == XUI_OK &&
		xuiRenderPrepare(f.context) == XUI_OK && !observed[0]);
	PIXEL_CHECK(xuiBreadcrumbGetItemRect(trail, 1).fX == initial_second.fX &&
		xuiBreadcrumbGetFont(trail) == f.font);

	PIXEL_CHECK(xuiBreadcrumbSetFont(trail, NULL) == XUI_OK && xuiLayout(f.context) == XUI_OK &&
		xuiRenderPrepare(f.context) == XUI_OK && xuiGetTheme(f.context, &theme) == XUI_OK);
	theme.pFont = large;
	observed[0] = NULL;
	PIXEL_CHECK(xuiSetTheme(f.context, &theme) == XUI_OK && xuiLayout(f.context) == XUI_OK &&
		xuiRenderPrepare(f.context) == XUI_OK);
	PIXEL_CHECK(observed[0] == large && xuiBreadcrumbGetFont(trail) == large);
	PIXEL_CHECK(xuiBreadcrumbGetItemRect(trail, 1).fX > initial_second.fX);

	observed[0] = NULL;
	PIXEL_CHECK(xuiRegisterFont(f.context, "breadcrumb-override", f.font) == XUI_OK &&
		xuiWidgetSetInlineStyle(trail, &style, 1) == XUI_OK && xuiLayout(f.context) == XUI_OK &&
		xuiRenderPrepare(f.context) == XUI_OK);
	PIXEL_CHECK(observed[0] == f.font && xuiBreadcrumbGetItemRect(trail, 1).fX == initial_second.fX);
	observed[0] = NULL;
	PIXEL_CHECK(xuiWidgetSetInlineStyle(trail, NULL, 0) == XUI_OK && xuiLayout(f.context) == XUI_OK &&
		xuiRenderPrepare(f.context) == XUI_OK && observed[0] == large);
cleanup:
	pixel_cleanup(&f);
	if ( large ) f.proxy.hooks.fontDestroy(&f.proxy.hooks, large);
	printf("Breadcrumb font and geometry: %d failures\n", g_failures - before);
}

static bool owner_hold(const void* payload)
{
	++*(size_t*)payload;
	return true;
}

static bool owner_drop(const void* payload)
{
	--*(size_t*)payload;
	return true;
}

static bool owner_count(const void* payload, size_t* count)
{
	*count = *(const size_t*)payload;
	return *count != 0;
}

static bool owner_trace(const void* payload, xrtownershipvisitor visit, void* user)
{
	(void)payload;
	(void)visit;
	(void)user;
	return true;
}

static int finalize_font(xui_resource_group group, void* payload)
{
	(void)group;
	++**(int**)payload;
	return XUI_OK;
}

static int new_owned_font(xui_resource_group group, int* drops, xui_font* font)
{
	void* payload = NULL;
	int status = xuiFontCreateOwned(group, sizeof(drops), finalize_font, font, &payload);
	if ( status == XUI_OK ) *(int**)payload = drops;
	return status;
}

static void owned_font_case(void)
{
	static const xrtownershipops ops = {owner_count, owner_trace};
	xui_test_recorder_t backend;
	xui_resource_group group = NULL;
	xui_context context = NULL;
	xui_widget fixed = NULL, trail_before = NULL, trail_after = NULL;
	xui_font first = NULL, second = NULL;
	size_t owner_refs = 1;
	int drops[2] = {0};
	int before = g_failures;
	int status;
	const xui_callback_owner_t owner = {{&owner_refs, &ops}, owner_hold, owner_drop};
	const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};

	xuiTestRecorderInit(&backend);
	PIXEL_CHECK(xuiTestGroupCreate(&backend.hooks, &owner, &group) == XUI_OK && group);
	if ( !group ) goto cleanup;
	PIXEL_CHECK(xuiTestGroupContext(group, &desc, &context) == XUI_OK && context);
	if ( !context ) goto cleanup;
	PIXEL_CHECK(new_owned_font(group, &drops[0], &first) == XUI_OK && first);
	PIXEL_CHECK(new_owned_font(group, &drops[1], &second) == XUI_OK && second);
	if ( !first || !second ) goto cleanup;
	PIXEL_CHECK(xuiBreadcrumbCreate(context, &trail_before, NULL) == XUI_OK && trail_before &&
		xuiBreadcrumbGetFont(trail_before) == NULL);
	PIXEL_CHECK(xuiSetDefaultFont(context, first) == XUI_OK);
	PIXEL_CHECK(trail_before && xuiBreadcrumbGetFont(trail_before) == first);
	PIXEL_CHECK(xuiBreadcrumbCreate(context, &trail_after, NULL) == XUI_OK && trail_after &&
		xuiBreadcrumbGetFont(trail_after) == first);
	for ( size_t i = 0; i < sizeof(controls) / sizeof(*controls); ++i ) {
		xui_widget inherited = NULL;
		PIXEL_CHECK(controls[i].create(context, &inherited) == XUI_OK && inherited &&
			controls[i].get_font(inherited) == first);
	}
	PIXEL_CHECK(xuiSetDefaultFont(context, second) == XUI_OK);
	PIXEL_CHECK(trail_before && trail_after && xuiBreadcrumbGetFont(trail_before) == second &&
		xuiBreadcrumbGetFont(trail_after) == second);
	status = xuiFontReleaseChecked(first);
	if ( status == XUI_OK ) first = NULL;
	PIXEL_CHECK(status == XUI_OK && drops[0] == 1);

	PIXEL_CHECK(xuiButtonCreate(context, &fixed, NULL) == XUI_OK && fixed);
	if ( !fixed ) goto cleanup;
	PIXEL_CHECK(xuiButtonSetFont(fixed, second) == XUI_OK);
	PIXEL_CHECK(xuiSetDefaultFont(context, NULL) == XUI_OK);
	status = xuiFontReleaseChecked(second);
	if ( status == XUI_OK ) second = NULL;
	PIXEL_CHECK(status == XUI_OK && drops[1] == 0);
	PIXEL_CHECK(xuiWidgetDestroyChecked(fixed) == XUI_OK && drops[1] == 1);
cleanup:
	if ( first ) PIXEL_CHECK(xuiFontReleaseChecked(first) == XUI_OK);
	if ( second ) PIXEL_CHECK(xuiFontReleaseChecked(second) == XUI_OK);
	if ( context ) PIXEL_CHECK(xuiDestroyChecked(context) == XUI_OK);
	if ( group ) PIXEL_CHECK(xuiInternalGroupReleaseChecked(group) == XUI_OK && owner_refs == 1);
	printf("Owned default font: %d failures\n", g_failures - before);
}

int main(void)
{
	for ( size_t i = 0; i < sizeof(controls) / sizeof(*controls); ++i )
		font_case(&controls[i]);
	panel_font_case();
	breadcrumb_font_case();
	owned_font_case();
	return pixel_result("xui_default_font_controls_test");
}
