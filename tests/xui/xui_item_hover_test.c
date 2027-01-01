#include "xui_control_pixel_test.h"

enum { TRAIL, PAGE, STATUS, TOOLS };

static xui_rect_t item_rect(xui_widget w, int kind, int index)
{
	if (kind == TRAIL) return xuiBreadcrumbGetItemRect(w, index);
	if (kind == STATUS) return xuiStatusBarGetItemRect(w, index);
	if (kind == TOOLS) return xuiToolbarGetItemRect(w, index);
	xui_page_item_info_t info = {.iSize = sizeof(info)};
	PIXEL_CHECK(xuiPageGetItemInfo(w, index, &info) == XUI_OK);
	return info.tRect;
}

static int paint_trail(xui_widget w, xui_draw_context draw, uint32_t state, void* user)
{
	return XUI_OK;
}

static void check_items(int kind)
{
	pixel_fixture_t f;
	xui_widget w = NULL;
	xui_breadcrumb_item_t crumbs[] = {{"Home", 1, 1}, {"Docs", 1, 2}};
	xui_toolbar_item_t tools[] = {{.sText="File", .iState=XUI_TOOLBAR_ITEM_ENABLED},
		{.sText="Edit", .iState=XUI_TOOLBAR_ITEM_ENABLED}};
	xui_statusbar_item_t items[2];
	for (int i = 0; i < 2; ++i) items[i] = (xui_statusbar_item_t){.sText="Ready", .fWidth=64,
		.iState=XUI_STATUSBAR_ITEM_ENABLED | XUI_STATUSBAR_ITEM_CLICKABLE};
	xui_breadcrumb_desc_t trail = {.iSize=sizeof(trail), .pItems=crumbs, .iItemCount=2};
	xui_page_desc_t page = {.iSize=sizeof(page), .iPageCount=5};
	xui_statusbar_desc_t bar = {.iSize=sizeof(bar), .pItems=items, .iItemCount=2};
	xui_toolbar_desc_t toolbar = {.iSize=sizeof(toolbar), .pItems=tools, .iItemCount=2};
	int (*hover)(xui_widget) = kind == TRAIL ? xuiBreadcrumbGetHoverIndex : kind == PAGE ?
		xuiPageGetHoverItem : kind == STATUS ? xuiStatusBarGetHoverIndex : xuiToolbarGetHoverIndex;
	if (!pixel_init(&f)) { PIXEL_CHECK(0); goto cleanup; }
	xui_context c = f.context;
	int status = kind == TRAIL ? xuiBreadcrumbCreate(c, &w, &trail) : kind == PAGE ? xuiPageCreate(c, &w, &page) :
		kind == STATUS ? xuiStatusBarCreate(c, &w, &bar) : xuiToolbarCreate(c, &w, &toolbar);
	PIXEL_CHECK(status == XUI_OK && w);
	if (!w) goto cleanup;
	PIXEL_CHECK(xuiWidgetAddChild(f.root, w) == XUI_OK && xuiWidgetSetRect(w, (xui_rect_t){18, 12, 580, 40}) == XUI_OK);
	PIXEL_CHECK(xuiLayout(c) == XUI_OK && xuiRenderPrepare(c) == XUI_OK);
	int first = kind == PAGE ? 3 : 0;
	xui_rect_t world = xuiWidgetGetWorldRect(w), a = item_rect(w, kind, first), b = item_rect(w, kind, first + 1);
	int x = world.fX + a.fX + a.fW / 2, y = world.fY + a.fY + a.fH / 2, z = world.fX + b.fX + b.fW / 2;
	PIXEL_CHECK(a.fW > 0 && b.fW > 0 && x < z);
	PIXEL_CHECK(xuiInputPointerMove(c, x, y, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK && hover(w) == first);
	PIXEL_CHECK(xuiRenderPrepare(c) == XUI_OK);
	xuiClearDamage(c);
	PIXEL_CHECK(xuiInputPointerMoveEx(c, 9, XUI_POINTER_TYPE_PEN, z, y, 0) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(c) == XUI_OK && hover(w) == first + 1);
	if (kind == TRAIL) {
		xui_rect_i_t damage = {0};
		PIXEL_CHECK(xuiGetDamageRects(c, &damage, 1) == 1 && damage.iX <= x &&
			damage.iX + damage.iW > z && damage.iX + damage.iW <= world.fX + b.fX + b.fW + 2);
	}
	PIXEL_CHECK(xuiInputPointerCancelEx(c, 9, XUI_POINTER_TYPE_PEN) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(c) == XUI_OK && hover(w) == first);

	/* Leaving an older pointer must not repaint the pen's unchanged item. */
	PIXEL_CHECK(xuiInputPointerMoveEx(c, 9, XUI_POINTER_TYPE_PEN, z, y, 0) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(c) == XUI_OK && xuiRenderPrepare(c) == XUI_OK);
	PIXEL_CHECK(xuiInputPointerLeave(c) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
	PIXEL_CHECK(hover(w) == first + 1 && !(xuiWidgetGetDirtyFlags(w) & XUI_WIDGET_DIRTY_CACHE));
	PIXEL_CHECK(xuiInputPointerCancelEx(c, 9, XUI_POINTER_TYPE_PEN) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(c) == XUI_OK && hover(w) == -1);

	if (kind == TRAIL) {
		/* An application painter may show the hovered name anywhere on the trail. */
		PIXEL_CHECK(xuiWidgetSetCacheRenderCallback(w, paint_trail, NULL) == XUI_OK);
		PIXEL_CHECK(xuiInputPointerMove(c, z, y, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
		PIXEL_CHECK(xuiRenderPrepare(c) == XUI_OK);
		xuiClearDamage(c);
		PIXEL_CHECK(xuiInputPointerMove(c, x, y, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
		xui_rect_i_t damage = {0};
		PIXEL_CHECK(xuiGetDamageRects(c, &damage, 1) == 1 && damage.iW == world.fW);
	}
	if (kind == STATUS) {
		xui_style_property_t pad = {.iSize=sizeof(pad), .sName="statusbar.padding.x",
			.tValue={.iSize=sizeof(xui_style_value_t), .iType=XUI_STYLE_VALUE_FLOAT, .fFloat=17}};
		PIXEL_CHECK(xuiWidgetSetInlineStyle(w, &pad, 1) == XUI_OK && xuiLayout(c) == XUI_OK);
		PIXEL_CHECK(xuiStatusBarGetItemRect(w, 0).fX == 17);
		PIXEL_CHECK(xuiStatusBarSetHoverIndex(w, 1) == XUI_OK);
		/* Reading the collapsed item cannot publish a selection change. The
		 * next interactive lookup must reconcile it even with warm bounds. */
		xui_accessible_node_t node = {.iSize=sizeof(node)};
		PIXEL_CHECK(xuiWidgetSetRect(w, (xui_rect_t){18, 12, 64, 40}) == XUI_OK);
		PIXEL_CHECK(xuiWidgetGetAccessibleNode(w, 2, &node) == XUI_OK && node.tBounds.fW == 0 && hover(w) == 1);
		PIXEL_CHECK(xuiStatusBarGetItemRect(w, 1).fW == 0 && hover(w) == -1);
		PIXEL_CHECK(xuiWidgetSetRect(w, world) == XUI_OK && xuiStatusBarGetItemRect(w, 1).fW == b.fW);
	}
	if (kind == PAGE) for (int i = 0; i < 2; ++i) {
		int type = i ? XUI_POINTER_TYPE_PEN : XUI_POINTER_TYPE_TOUCH, px = i ? z : x;
		PIXEL_CHECK(xuiInputPointerDownEx(c, 9, type, px, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
		PIXEL_CHECK(xuiDispatchPendingEvents(c) == XUI_OK && xuiPageGetActiveItem(w) == first + i);
		PIXEL_CHECK(xuiInputPointerMoveEx(c, 9, type, px + 1, y, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
		PIXEL_CHECK(xuiGetPointerCaptureEx(c, 9, type) == w && xuiPageGetActiveItem(w) == first + i);
		PIXEL_CHECK(xuiInputPointerUpEx(c, 9, type, px + 1, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
		PIXEL_CHECK(xuiDispatchPendingEvents(c) == XUI_OK && xuiPageGetCurrent(w) == 2 + i);
	}
cleanup:
	pixel_cleanup(&f);
}

int main(void)
{
	for (int kind = TRAIL; kind <= TOOLS; ++kind) check_items(kind);
	return pixel_result("xui_item_hover_test");
}
