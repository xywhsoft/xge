#include "xui_test_recorder.h"
#include "xui_control_pixel_test.h"

typedef struct bar_case_t {
	const char* name;
	int (*create)(pixel_fixture_t*, xui_widget*, xui_font, xui_surface, int);
	int (*set_font)(xui_widget, xui_font);
	xui_font (*get_font)(xui_widget);
	xui_rect_t (*item_rect)(xui_widget, int);
	int fixed_cells;
} bar_case_t;

typedef struct observation_t {
	xui_font measured_font, drawn_font;
	float text_width;
	xui_rect_t draw_rect;
} observation_t;

static const char* const texts[2][2] = {{"Inherit!", "TextOnly"}, {"Explicit", "TextFix!"}};
static observation_t observed[2][2];
static xui_text_measure_proc base_measure;
static xui_draw_text_proc base_draw;
static const char* phase;

#undef PIXEL_CHECK
#define PIXEL_CHECK(expr) do { \
	++g_checks; \
	if (!(expr)) { \
		++g_failures; \
		printf("%s, line %d: %s\n", phase, __LINE__, #expr); \
	} \
} while (0)

static observation_t* observation(const char* text)
{
	for ( int i = 0; text && i < 2; ++i )
		for ( int j = 0; j < 2; ++j )
			if ( strcmp(text, texts[i][j]) == 0 ) return &observed[i][j];
	return NULL;
}

static int track_measure(xui_test_hooks proxy, const xui_text_item_t* item, xui_vec2_t* size)
{
	int result = base_measure(proxy, item, size);
	observation_t* seen = observation(item->sText);
	if ( seen && result == XUI_OK ) {
		seen->measured_font = item->pFont;
		seen->text_width = size->fX;
	}
	return result;
}

static int track_draw(xui_test_hooks proxy, xui_draw_context draw, const xui_text_item_t* item,
	xui_rect_t rect, uint32_t color, uint32_t flags)
{
	observation_t* seen = observation(item->sText);
	if ( seen ) {
		seen->drawn_font = item->pFont;
		seen->draw_rect = rect;
	}
	return base_draw(proxy, draw, item, rect, color, flags);
}

static int toolbar(pixel_fixture_t* f, xui_widget* out, xui_font font, xui_surface icon, int id)
{
	const xui_toolbar_item_t items[] = {
		{.sText = texts[id][0], .iType = XUI_TOOLBAR_ITEM_BUTTON, .iState = XUI_TOOLBAR_ITEM_ENABLED,
		 .pIcon = icon, .tIconSrc = {0, 0, 16, 16}},
		{.sText = texts[id][1], .iType = XUI_TOOLBAR_ITEM_BUTTON, .iState = XUI_TOOLBAR_ITEM_ENABLED}
	};
	const xui_toolbar_desc_t desc = {.iSize = sizeof(desc), .pFont = font, .pItems = items, .iItemCount = 2};
	int result = xuiToolbarCreate(f->context, out, &desc);
	if ( result != XUI_OK ) return result;
	return xuiToolbarSetItemSize(*out, 200, 40, 8);
}

static int statusbar(pixel_fixture_t* f, xui_widget* out, xui_font font, xui_surface icon, int id)
{
	const xui_statusbar_item_t item = {.sText = texts[id][0], .iSection = XUI_STATUSBAR_SECTION_LEFT,
		.iType = XUI_STATUSBAR_ITEM_TEXT};
	const xui_statusbar_desc_t desc = {.iSize = sizeof(desc), .pFont = font, .pItems = &item, .iItemCount = 1};
	(void)icon;
	return xuiStatusBarCreate(f->context, out, &desc);
}

static int init(pixel_fixture_t* f, xui_font* large, xui_surface* icon)
{
	const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_test_hooks proxy = &f->proxy.hooks;
	xuiTestRecorderInit(&f->proxy);
	base_measure = proxy->textMeasure;
	base_draw = proxy->drawText;
	proxy->textMeasure = track_measure;
	proxy->drawText = track_draw;
	return xuiTestCreate(proxy, &desc, &f->context) == XUI_OK &&
		xuiInputViewport(f->context, 640, 240) == XUI_OK &&
		proxy->fontLoadMemory(proxy, &f->font, "a", 1, 16, XUI_FONT_FORMAT_TTF) == XUI_OK &&
		proxy->fontLoadMemory(proxy, large, "b", 1, 28, XUI_FONT_FORMAT_TTF) == XUI_OK &&
		xuiTestSurfaceCreate(&f->proxy, icon, 16, 16, 0) == XUI_OK &&
		xuiTestSurfaceCreate(&f->proxy, &f->target, 640, 240, XUI_SURFACE_USAGE_TARGET) == XUI_OK &&
		xuiWidgetCreate(f->context, &f->root) == XUI_OK &&
		xuiWidgetSetRect(f->root, (xui_rect_t){0, 0, 640, 240}) == XUI_OK &&
		xuiWidgetSetLayoutType(f->root, XUI_LAYOUT_COLUMN) == XUI_OK &&
		xuiSetRootWidget(f->context, f->root) == XUI_OK;
}

static int attach(pixel_fixture_t* f, xui_widget widget)
{
	return xuiWidgetSetSizeMode(widget, XUI_SIZE_CONTENT, XUI_SIZE_CONTENT) == XUI_OK &&
		xuiWidgetSetAlign(widget, XUI_ALIGN_START, XUI_ALIGN_START) == XUI_OK &&
		xuiWidgetAddChild(f->root, widget) == XUI_OK;
}

static void frame(pixel_fixture_t* f)
{
	memset(observed, 0, sizeof(observed));
	PIXEL_CHECK(xuiLayout(f->context) == XUI_OK);
	PIXEL_CHECK(xuiRender(f->context, f->target, NULL, 0) == XUI_OK);
}

static void check_paint(const bar_case_t* bar, int id, xui_font font, float width)
{
	PIXEL_CHECK(observed[id][0].drawn_font == font);
	PIXEL_CHECK(observed[id][0].measured_font == font && observed[id][0].text_width == width);
	if ( bar->fixed_cells ) PIXEL_CHECK(observed[id][1].drawn_font == font);
}

static void check_no_repaint(int id)
{
	PIXEL_CHECK(observed[id][0].drawn_font == NULL && observed[id][1].drawn_font == NULL);
}

static void check_geometry(const bar_case_t* bar, xui_widget widget, int cell_width, int bar_width)
{
	xui_vec2_t measured = {0};
	PIXEL_CHECK(xuiWidgetGetRect(widget).fW == bar_width);
	PIXEL_CHECK(xuiWidgetMeasureContent(widget, (xui_vec2_t){640, 240}, &measured) == XUI_OK);
	PIXEL_CHECK(measured.fX == bar_width);
	PIXEL_CHECK(bar->item_rect(widget, 0).fW == cell_width);
}

static void run_case(const bar_case_t* bar, int late)
{
	const uint32_t font_dirty = XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	xui_style_property_t style = {.iSize = sizeof(style), .sName = "font.name",
		.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_STRING, .sText = "bar-override"}};
	pixel_fixture_t f = {0};
	xui_font large = NULL;
	xui_surface icon = NULL;
	xui_widget inherit = NULL, fixed = NULL;
	int cell_a, bar_a, cell_b, bar_b, label_x;
	int before = g_failures;

	phase = "initial frame";
	if ( !init(&f, &large, &icon) || (!late && xuiSetDefaultFont(f.context, f.font) != XUI_OK) ||
	     bar->create(&f, &inherit, NULL, icon, 0) != XUI_OK || !attach(&f, inherit) ||
	     bar->create(&f, &fixed, f.font, icon, 1) != XUI_OK || !attach(&f, fixed) ) {
		PIXEL_CHECK(0 && "bar fixture");
		goto cleanup;
	}
	frame(&f);
	check_paint(bar, 0, late ? NULL : f.font, late ? 0 : 64);
	check_paint(bar, 1, f.font, 64);
	cell_a = bar->item_rect(fixed, 0).fW;
	bar_a = xuiWidgetGetRect(fixed).fW;
	PIXEL_CHECK(cell_a > 0 && bar_a >= cell_a);
	if ( late ) {
		/* Without a font, StatusBar estimates eight glyphs at seven pixels each. */
		check_geometry(bar, inherit, cell_a - (bar->fixed_cells ? 0 : 8), bar_a - (bar->fixed_cells ? 0 : 8));
		phase = "late default";
		PIXEL_CHECK(xuiSetDefaultFont(f.context, f.font) == XUI_OK);
		PIXEL_CHECK((xuiWidgetGetDirtyFlags(inherit) & font_dirty) == font_dirty);
		frame(&f);
		check_paint(bar, 0, f.font, 64);
		check_no_repaint(1);
		check_geometry(bar, inherit, cell_a, bar_a);
		PIXEL_CHECK(bar->get_font(inherit) == f.font);
		goto cleanup;
	}
	check_geometry(bar, inherit, cell_a, bar_a);
	label_x = observed[0][0].draw_rect.fX;
	cell_b = cell_a + (bar->fixed_cells ? 0 : 48);
	bar_b = bar_a + (bar->fixed_cells ? 0 : 48);

	phase = "replace default A with B";
	PIXEL_CHECK(xuiSetDefaultFont(f.context, large) == XUI_OK);
	PIXEL_CHECK((xuiWidgetGetDirtyFlags(inherit) & font_dirty) == font_dirty);
	PIXEL_CHECK((xuiWidgetGetDirtyFlags(fixed) & font_dirty) == 0);
	frame(&f);
	check_paint(bar, 0, large, 112);
	if ( bar->fixed_cells ) PIXEL_CHECK(observed[0][0].draw_rect.fX == label_x - 24);
	check_no_repaint(1);
	check_geometry(bar, inherit, cell_b, bar_b);
	check_geometry(bar, fixed, cell_a, bar_a);
	PIXEL_CHECK(bar->get_font(inherit) == large && bar->get_font(fixed) == f.font);

	phase = "reassign unchanged default";
	PIXEL_CHECK(xuiSetDefaultFont(f.context, large) == XUI_OK);
	frame(&f);
	check_no_repaint(0);
	check_no_repaint(1);

	/* A named style outranks a descriptor font, and removal restores that font. */
	phase = "named style wins";
	PIXEL_CHECK(xuiRegisterFont(f.context, "bar-override", large) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetInlineStyle(fixed, &style, 1) == XUI_OK);
	frame(&f);
	check_paint(bar, 1, large, 112);
	check_geometry(bar, fixed, cell_b, bar_b);
	phase = "remove named style";
	PIXEL_CHECK(xuiWidgetSetInlineStyle(fixed, NULL, 0) == XUI_OK);
	frame(&f);
	check_paint(bar, 1, f.font, 64);
	check_geometry(bar, fixed, cell_a, bar_a);

	phase = "reset explicit font to inherit";
	PIXEL_CHECK(bar->set_font(fixed, NULL) == XUI_OK);
	frame(&f);
	check_paint(bar, 1, large, 112);
	check_geometry(bar, fixed, cell_b, bar_b);
	PIXEL_CHECK(bar->get_font(fixed) == large);
	phase = "replace inherited default B with A after reset";
	PIXEL_CHECK(xuiSetDefaultFont(f.context, f.font) == XUI_OK);
	frame(&f);
	check_paint(bar, 0, f.font, 64);
	check_paint(bar, 1, f.font, 64);
	check_geometry(bar, inherit, cell_a, bar_a);
	check_geometry(bar, fixed, cell_a, bar_a);
cleanup:
	pixel_cleanup(&f);
	if ( large ) f.proxy.hooks.fontDestroy(&f.proxy.hooks, large);
	if ( icon ) f.proxy.hooks.surfaceDestroy(&f.proxy.hooks, icon);
	printf("%s %s: %d failures\n", bar->name, late ? "late default" : "default replacement",
		g_failures - before);
}

int main(void)
{
	const bar_case_t bars[] = {
		{"Toolbar", toolbar, xuiToolbarSetFont, xuiToolbarGetFont, xuiToolbarGetItemRect, 1},
		{"StatusBar", statusbar, xuiStatusBarSetFont, xuiStatusBarGetFont, xuiStatusBarGetItemRect, 0}
	};
	for ( size_t i = 0; i < sizeof(bars) / sizeof(*bars); ++i ) {
		run_case(&bars[i], 0);
		run_case(&bars[i], 1);
	}
	return pixel_result("xui_bar_default_font_test");
}
