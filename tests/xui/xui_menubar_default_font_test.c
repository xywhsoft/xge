#include "xui_test_recorder.h"
#include "xui_control_pixel_test.h"

static const uint32_t font_dirty = XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
static const char* phase;
static const char* const labels[] = {"Schedule", "Settings", "Configure notification rules"};
static xui_font painted[3];
static xui_rect_t painted_rect[3];
static xui_draw_text_proc base_draw;

#undef PIXEL_CHECK
#define PIXEL_CHECK(expr) do { \
	++g_checks; \
	if (!(expr)) { ++g_failures; printf("%s, line %d: %s\n", phase, __LINE__, #expr); } \
} while (0)

static int track_draw(xui_test_hooks proxy, xui_draw_context draw, const xui_text_item_t* item,
	xui_rect_t rect, uint32_t color, uint32_t flags)
{
	int result = base_draw(proxy, draw, item, rect, color, flags);
	for ( int i = 0; result == XUI_OK && item->sText && i < 3; ++i ) {
		if ( strcmp(item->sText, labels[i]) != 0 ) continue;
		painted[i] = item->pFont;
		painted_rect[i] = rect;
	}
	return result;
}

static int init(pixel_fixture_t* f, xui_font* large, int late)
{
	const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_test_hooks proxy = &f->proxy.hooks;
	xuiTestRecorderInit(&f->proxy);
	base_draw = proxy->drawText;
	proxy->drawText = track_draw;
	return xuiTestCreate(proxy, &desc, &f->context) == XUI_OK &&
		xuiInputViewport(f->context, 640, 240) == XUI_OK &&
		proxy->fontLoadMemory(proxy, &f->font, "a", 1, 16, XUI_FONT_FORMAT_TTF) == XUI_OK &&
		proxy->fontLoadMemory(proxy, large, "b", 1, 28, XUI_FONT_FORMAT_TTF) == XUI_OK &&
		(late || xuiSetDefaultFont(f->context, f->font) == XUI_OK) &&
		xuiTestSurfaceCreate(&f->proxy, &f->target, 640, 240, XUI_SURFACE_USAGE_TARGET) == XUI_OK &&
		xuiWidgetCreate(f->context, &f->root) == XUI_OK &&
		xuiWidgetSetLayoutType(f->root, XUI_LAYOUT_COLUMN) == XUI_OK &&
		xuiSetRootWidget(f->context, f->root) == XUI_OK;
}

static int create(pixel_fixture_t* f, xui_widget* bar, xui_font bar_font, xui_widget* menu, xui_font menu_font)
{
	const xui_menubar_desc_t bar_desc = {.iSize = sizeof(bar_desc), .pFont = bar_font};
	const xui_menu_desc_t menu_desc = {.iSize = sizeof(menu_desc), .pFont = menu_font};
	const xui_menu_item_t item = {.iType = XUI_MENU_ITEM_NORMAL, .iState = XUI_MENU_ITEM_ENABLED,
		.sText = labels[2], .iValue = 23};
	return (menu == NULL || (xuiMenuCreate(f->context, menu, &menu_desc) == XUI_OK &&
		xuiMenuAddItem(*menu, &item) == XUI_OK)) &&
		xuiMenuBarCreate(f->context, bar, &bar_desc) == XUI_OK &&
		xuiMenuBarAddItem(*bar, "&Schedule", NULL, 1) == XUI_OK &&
		xuiMenuBarAddItem(*bar, "&Settings", menu ? *menu : NULL, 2) == XUI_OK &&
		xuiWidgetSetSizeMode(*bar, XUI_SIZE_CONTENT, XUI_SIZE_CONTENT) == XUI_OK &&
		xuiWidgetSetAlign(*bar, XUI_ALIGN_START, XUI_ALIGN_START) == XUI_OK &&
		xuiWidgetSetMargin(*bar, (xui_thickness_t){11, 7, 0, 0}) == XUI_OK &&
		xuiWidgetAddChild(f->root, *bar) == XUI_OK;
}

static void frame(pixel_fixture_t* f)
{
	memset(painted, 0, sizeof(painted));
	memset(painted_rect, 0, sizeof(painted_rect));
	PIXEL_CHECK(xuiLayout(f->context) == XUI_OK);
	PIXEL_CHECK(xuiRender(f->context, f->target, NULL, 0) == XUI_OK);
}

static void check_bar(xui_widget bar, xui_font font, int text_width)
{
	xui_vec2_t measured = {0};
	int cell = text_width + 20;
	int width = 2 * cell + 11;
	PIXEL_CHECK(xuiMenuBarGetFont(bar) == font);
	PIXEL_CHECK(xuiWidgetGetRect(bar).fW == width);
	PIXEL_CHECK(xuiWidgetMeasureContent(bar, (xui_vec2_t){640, 240}, &measured) == XUI_OK);
	PIXEL_CHECK(measured.fX == width && measured.fY == 26);
	pixel_rect(xuiMenuBarGetItemRect(bar, 0), 5, 3, cell, 20);
	pixel_rect(xuiMenuBarGetItemRect(bar, 1), 6 + cell, 3, cell, 20);
	PIXEL_CHECK(painted[0] == font && painted[1] == font);
	if ( font ) pixel_rect(painted_rect[1], 16 + cell, 3, text_width, 20);
}

static void click(xui_context context, int x, int y)
{
	PIXEL_CHECK(xuiInputPointerMove(context, x, y, 0) == XUI_OK);
	PIXEL_CHECK(xuiInputPointerDown(context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(context) == XUI_OK);
	PIXEL_CHECK(xuiInputPointerUp(context, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(context) == XUI_OK);
}

static void check_anchor(xui_widget bar, xui_widget menu, xui_widget popup, int text_width)
{
	xui_rect_t world = xuiWidgetGetWorldRect(bar);
	PIXEL_CHECK(popup && xuiMenuIsOpen(menu) && xuiMenuGetPopupWidget(menu) == popup &&
		xuiMenuBarGetOpenIndex(bar) == 1 && xuiMenuGetOwner(menu) == bar);
	if ( popup ) {
		pixel_rect(xuiPopupGetAnchorRect(popup), world.fX + text_width + 26, world.fY + 23, 0, 0);
		xui_rect_t placed = xuiPopupGetPopupRect(popup);
		PIXEL_CHECK(placed.fX == world.fX + text_width + 26 && placed.fY == world.fY + 23);
	}
}

static void selected(xui_widget menu, int index, int value, void* user)
{
	(void)menu;
	PIXEL_CHECK(index == 0 && value == 23);
	++*(int*)user;
}

static void late_default(void)
{
	pixel_fixture_t f = {0};
	xui_font large = NULL;
	xui_widget bar = NULL;
	phase = "no Context default at creation";
	if ( !init(&f, &large, 1) || !create(&f, &bar, NULL, NULL, NULL) ) {
		PIXEL_CHECK(0 && "MenuBar fixture");
		goto cleanup;
	}
	frame(&f);
	check_bar(bar, NULL, 56);
	phase = "late Context default";
	PIXEL_CHECK(xuiSetDefaultFont(f.context, f.font) == XUI_OK);
	PIXEL_CHECK((xuiWidgetGetDirtyFlags(bar) & font_dirty) == font_dirty);
	frame(&f);
	check_bar(bar, f.font, 64);

	phase = "descriptor override equal to Context default";
	xuiWidgetDestroy(bar);
	if ( !create(&f, &bar, f.font, NULL, NULL) ) {
		PIXEL_CHECK(0 && "explicit MenuBar fixture");
		goto cleanup;
	}
	frame(&f);
	check_bar(bar, f.font, 64);
	PIXEL_CHECK(xuiSetDefaultFont(f.context, large) == XUI_OK);
	PIXEL_CHECK((xuiWidgetGetDirtyFlags(bar) & font_dirty) == 0);
	frame(&f);
	PIXEL_CHECK(xuiMenuBarGetFont(bar) == f.font && xuiWidgetGetRect(bar).fW == 179);
	PIXEL_CHECK(painted[0] == NULL && painted[1] == NULL);
cleanup:
	pixel_cleanup(&f);
	if ( large ) f.proxy.hooks.fontDestroy(&f.proxy.hooks, large);
}

static void open_menu(int inherit_menu)
{
	pixel_fixture_t f = {0};
	xui_font large = NULL;
	xui_widget bar = NULL, menu = NULL, popup;
	xui_rect_t world, row;
	int selections = 0;
	int menu_width;
	phase = inherit_menu ? "inherited Menu open" : "custom Menu open";
	if ( !init(&f, &large, 0) || !create(&f, &bar, NULL, &menu, inherit_menu ? NULL : f.font) ) {
		PIXEL_CHECK(0 && "MenuBar fixture");
		goto cleanup;
	}
	PIXEL_CHECK(xuiMenuSetSelect(menu, selected, &selections) == XUI_OK);
	frame(&f);
	check_bar(bar, f.font, 64);
	world = xuiWidgetGetWorldRect(bar);
	click(f.context, world.fX + 94, world.fY + 13);
	frame(&f);
	popup = xuiMenuGetPopupWidget(menu);
	check_anchor(bar, menu, popup, 64);
	PIXEL_CHECK(painted[2] == f.font);
	menu_width = xuiWidgetGetWorldRect(menu).fW;

	phase = inherit_menu ? "open inheriting Menu after A to B" : "open custom Menu after A to B";
	PIXEL_CHECK(xuiSetDefaultFont(f.context, large) == XUI_OK);
	PIXEL_CHECK((xuiWidgetGetDirtyFlags(bar) & font_dirty) == font_dirty);
	frame(&f);
	check_bar(bar, large, 112);
	check_anchor(bar, menu, popup, 112);
	if ( inherit_menu ) {
		PIXEL_CHECK(xuiMenuGetFont(menu) == large && painted[2] == large);
		PIXEL_CHECK(xuiWidgetGetWorldRect(menu).fW > menu_width);
		goto cleanup;
	}
	PIXEL_CHECK(xuiMenuGetFont(menu) == f.font && xuiWidgetGetWorldRect(menu).fW == menu_width);
	if ( painted[2] == NULL ) {
		PIXEL_CHECK(xuiWidgetInvalidate(menu, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER) == XUI_OK);
		frame(&f);
	}
	PIXEL_CHECK(painted[2] == f.font);
	row = xuiMenuGetItemRect(menu, 0);
	/* This point is inside the relocated row but past its old right edge. */
	click(f.context, world.fX + 138 + row.fX + row.fW - 3,
		world.fY + 23 + row.fY + row.fH / 2);
	PIXEL_CHECK(selections == 1 && !xuiMenuIsOpen(menu));

	phase = "explicit MenuBar override";
	PIXEL_CHECK(xuiMenuBarSetFont(bar, f.font) == XUI_OK);
	frame(&f);
	check_bar(bar, f.font, 64);
	PIXEL_CHECK(xuiSetDefaultFont(f.context, NULL) == XUI_OK);
	PIXEL_CHECK((xuiWidgetGetDirtyFlags(bar) & font_dirty) == 0);
	frame(&f);
	PIXEL_CHECK(painted[0] == NULL && painted[1] == NULL && xuiMenuBarGetFont(bar) == f.font);
	PIXEL_CHECK(xuiSetDefaultFont(f.context, large) == XUI_OK);

	phase = "MenuBar reset to live Context default";
	PIXEL_CHECK(xuiMenuBarSetFont(bar, NULL) == XUI_OK);
	frame(&f);
	check_bar(bar, large, 112);
	PIXEL_CHECK(xuiSetDefaultFont(f.context, f.font) == XUI_OK);
	frame(&f);
	check_bar(bar, f.font, 64);
	PIXEL_CHECK(xuiMenuGetFont(menu) == f.font);

	phase = "clear inherited Context default";
	PIXEL_CHECK(xuiSetDefaultFont(f.context, NULL) == XUI_OK);
	PIXEL_CHECK((xuiWidgetGetDirtyFlags(bar) & font_dirty) == font_dirty);
	frame(&f);
	check_bar(bar, NULL, 56);
cleanup:
	pixel_cleanup(&f);
	if ( large ) f.proxy.hooks.fontDestroy(&f.proxy.hooks, large);
}

int main(int argc, char** argv)
{
	late_default();
	open_menu(0);
	/* The default run includes the Menu contract; a MenuBar-only relink can isolate its own checks. */
	if ( argc != 2 || strcmp(argv[1], "--menubar-only") != 0 ) open_menu(1);
	return pixel_result("xui_menubar_default_font_test");
}
