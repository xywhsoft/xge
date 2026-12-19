#include "xui_test_recorder.h"
#include "xui_control_pixel_test.h"

static xui_draw_text_proc base_draw;
static xui_font branch_font, leaf_font;
static int selections;

static int track_draw(xui_test_hooks proxy, xui_draw_context draw, const xui_text_item_t* item,
	xui_rect_t rect, uint32_t color, uint32_t flags)
{
	if ( strcmp(item->sText, "Branch folder") == 0 ) branch_font = item->pFont;
	if ( strcmp(item->sText, "Child command") == 0 ) leaf_font = item->pFont;
	return base_draw(proxy, draw, item, rect, color, flags);
}

static void configure(xui_test_hooks proxy)
{
	base_draw = proxy->drawText;
	proxy->drawText = track_draw;
}

static void selected(xui_widget menu, int index, int value, void* user)
{
	(void)menu;
	(void)user;
	PIXEL_CHECK(index == 0 && value == 42);
	++selections;
}

static int prepare(pixel_fixture_t* f)
{
	xui_layout_stats_t stats = {.iSize = sizeof(stats)};
	branch_font = leaf_font = NULL;
	return xuiLayout(f->context) == XUI_OK && xuiRenderPrepare(f->context) == XUI_OK &&
		xuiGetLayoutStats(f->context, &stats) == XUI_OK && stats.bStabilized;
}

int main(void)
{
	pixel_fixture_t f;
	xui_widget menu = NULL, child = NULL, popup, child_popup;
	xui_font large = NULL;
	xui_menu_item_t branch = {.iType = XUI_MENU_ITEM_SUBMENU, .iState = XUI_MENU_ITEM_ENABLED,
		.sText = "Branch folder", .sShortcut = "Ctrl+R"};
	const xui_menu_item_t leaf = {.iType = XUI_MENU_ITEM_NORMAL, .iState = XUI_MENU_ITEM_ENABLED,
		.sText = "Child command", .iValue = 42};
	xui_menu_desc_t child_desc = {.iSize = sizeof(child_desc)};
	xui_rect_t old_menu, old_child, old_item, old_anchor, new_menu, new_child, new_anchor, item, world;
	xui_theme_t theme = {.iSize = sizeof(theme)};
	int x, y;
	if ( !pixel_init_proxy(&f, configure) ) {
		PIXEL_CHECK(0 && "menu font fixture");
		goto done;
	}
	PIXEL_CHECK(f.proxy.hooks.fontLoadMemory(&f.proxy.hooks, &large, "large", 5, 30,
		XUI_FONT_FORMAT_TTF) == XUI_OK && large);
	child_desc.pFont = f.font;
	PIXEL_CHECK(xuiMenuCreate(f.context, &child, &child_desc) == XUI_OK && child);
	if ( !large || !child ) goto done;
	branch.pSubmenu = child;
	PIXEL_CHECK(xuiMenuCreate(f.context, &menu, NULL) == XUI_OK && menu);
	if ( !menu ) goto done;
	PIXEL_CHECK(xuiMenuAddItem(child, &leaf) == XUI_OK && xuiMenuAddItem(menu, &branch) == XUI_OK);
	popup = xuiMenuGetPopupWidget(menu);
	child_popup = xuiMenuGetPopupWidget(child);
	PIXEL_CHECK(popup && child_popup);
	if ( !popup || !child_popup ) goto done;
	PIXEL_CHECK(xuiMenuSetSelect(child, selected, NULL) == XUI_OK &&
		xuiMenuOpenAt(menu, f.root, 20, 25) == XUI_OK && xuiLayout(f.context) == XUI_OK &&
		xuiMenuSetHoverIndex(menu, 0) == XUI_OK && xuiMenuCommitHover(menu) == XUI_OK && prepare(&f));
	PIXEL_CHECK(xuiMenuIsOpen(menu) && xuiMenuIsOpen(child) && branch_font == f.font && leaf_font == f.font);
	old_menu = xuiPopupGetPopupRect(popup);
	old_child = xuiPopupGetPopupRect(child_popup);
	old_item = xuiMenuGetItemRect(child, 0);
	old_anchor = xuiPopupGetAnchorRect(child_popup);
	PIXEL_CHECK(old_menu.fW > 0 && old_child.fW > 0);

	PIXEL_CHECK(xuiSetDefaultFont(f.context, large) == XUI_OK);
	/* Measuring via the public query must not consume the pending popup resize. */
	PIXEL_CHECK(xuiMenuGetItemRect(menu, 0).fW > old_menu.fW);
	PIXEL_CHECK(prepare(&f));
	new_menu = xuiPopupGetPopupRect(popup);
	new_child = xuiPopupGetPopupRect(child_popup);
	PIXEL_CHECK(xuiMenuGetFont(menu) == large && branch_font == large);
	PIXEL_CHECK(xuiMenuGetFont(child) == f.font && leaf_font == NULL && new_child.fW == old_child.fW);
	PIXEL_CHECK(new_menu.fW > old_menu.fW && new_menu.fH == old_menu.fH && new_menu.fX == old_menu.fX);
	item = xuiMenuGetItemRect(menu, 0);
	world = xuiWidgetGetWorldRect(menu);
	new_anchor = xuiPopupGetAnchorRect(child_popup);
	PIXEL_CHECK(new_anchor.fX + new_anchor.fW == world.fX + item.fX + item.fW - 1 &&
		new_anchor.fX + new_anchor.fW > old_anchor.fX + old_anchor.fW);
	PIXEL_CHECK(xuiMenuIsOpen(menu) && xuiMenuIsOpen(child) && xuiMenuGetHoverIndex(menu) == 0);

	PIXEL_CHECK(xuiMenuSetFont(child, NULL) == XUI_OK && prepare(&f) && leaf_font == large);
	PIXEL_CHECK(xuiGetTheme(f.context, &theme) == XUI_OK);
	theme.pFont = f.font;
	PIXEL_CHECK(xuiSetTheme(f.context, &theme) == XUI_OK && prepare(&f));
	PIXEL_CHECK(branch_font == f.font && leaf_font == f.font && xuiMenuGetFont(child) == f.font);
	printf("Menu widths: initial=%d/%d expanded=%d/%d restored=%d/%d\n",
		old_menu.fW, old_child.fW, new_menu.fW, new_child.fW,
		xuiPopupGetPopupRect(popup).fW, xuiPopupGetPopupRect(child_popup).fW);
	PIXEL_CHECK(xuiPopupGetPopupRect(popup).fW == old_menu.fW &&
		xuiPopupGetPopupRect(child_popup).fW == old_child.fW);
	PIXEL_CHECK(xuiSetDefaultFont(f.context, f.font) == XUI_OK && prepare(&f) && !branch_font && !leaf_font);

	PIXEL_CHECK(xuiSetDefaultFont(f.context, large) == XUI_OK && prepare(&f));
	item = xuiMenuGetItemRect(child, 0);
	world = xuiWidgetGetWorldRect(child);
	printf("Child hit area: item=%d -> %d, popup=%d, world=%d\n",
		old_item.fW, item.fW, xuiPopupGetPopupRect(child_popup).fW, world.fW);
	PIXEL_CHECK(item.fW > old_item.fW + 4 && xuiPopupGetPopupRect(child_popup).fW > old_child.fW);
	x = world.fX + item.fX + old_item.fW + 2;
	y = world.fY + item.fY + item.fH / 2;
	PIXEL_CHECK(xuiInputPointerDown(f.context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(f.context) == XUI_OK &&
		xuiInputPointerUp(f.context, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiDispatchPendingEvents(f.context) == XUI_OK);
	PIXEL_CHECK(selections == 1 && !xuiMenuIsOpen(menu) && !xuiMenuIsOpen(child));
done:
	pixel_cleanup(&f);
	if ( large ) f.proxy.hooks.fontDestroy(&f.proxy.hooks, large);
	return pixel_result("xui_menu_default_font_test");
}
