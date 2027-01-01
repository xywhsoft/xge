#include "xui_control_pixel_test.h"

static void changed(xui_widget widget, void* user)
{
	(void)widget;
	++*(int*)user;
}

static void click(xui_context ctx, int x, int y)
{
	PIXEL_CHECK(xuiInputPointerDown(ctx, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(ctx) == XUI_OK);
	PIXEL_CHECK(xuiInputPointerUp(ctx, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(ctx) == XUI_OK);
}

static void owner_buttons(pixel_fixture_t* f, int tree)
{
	xui_context ctx = f->context;
	xui_widget w = NULL;
	int changes = 0;
	if (tree) {
		xui_tree_node_desc_t node = {{.iId=7, .iParent=-1, .bEnabled=1}, "A"};
		xui_tree_select_desc_t desc = {.iSize=sizeof(desc), .arrNodes=&node, .iNodeCount=1};
		PIXEL_CHECK(xuiTreeSelectCreate(ctx, &w, &desc) == XUI_OK);
		PIXEL_CHECK(xuiTreeSelectSetSelected(w, 7) == XUI_OK);
		PIXEL_CHECK(xuiTreeSelectSetOnChange(w, changed, &changes) == XUI_OK);
	} else {
		xui_choice_item_t item = {7, "A", 0, 1};
		xui_multi_select_desc_t desc = {.iSize=sizeof(desc), .arrItems=&item, .iItemCount=1};
		PIXEL_CHECK(xuiMultiSelectCreate(ctx, &w, &desc) == XUI_OK);
		PIXEL_CHECK(xuiMultiSelectSetOnChange(w, changed, &changes) == XUI_OK);
	}
	PIXEL_CHECK(xuiWidgetAddChild(f->root, w) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetRect(w, (xui_rect_t){12, 8, 280, 48}) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetPadding(w, (xui_thickness_t){8, 6, 24, 10}) == XUI_OK);
	PIXEL_CHECK(xuiRenderPrepare(ctx) == XUI_OK);
	/* The content ends at x=268. Its arrow overlaps the old, unpadded clear target. */
	click(ctx, 254, 30);
	PIXEL_CHECK(!changes && (tree ? xuiTreeSelectIsOpen(w) : xuiMultiSelectIsOpen(w)));
	PIXEL_CHECK((tree ? xuiTreeSelectSetOpen(w, 0) : xuiMultiSelectSetOpen(w, 0)) == XUI_OK);
	click(ctx, 232, 10); /* The top padding is outside the clear target. */
	PIXEL_CHECK(!changes);
	PIXEL_CHECK((tree ? xuiTreeSelectSetOpen(w, 0) : xuiMultiSelectSetOpen(w, 0)) == XUI_OK);
	click(ctx, 232, 30);
	PIXEL_CHECK(changes == 1 && !(tree ? xuiTreeSelectIsOpen(w) : xuiMultiSelectIsOpen(w)));
	PIXEL_CHECK(tree ? xuiTreeSelectGetSelected(w) == -1 : !xuiMultiSelectGetSelectedCount(w));
	PIXEL_CHECK(xuiWidgetDestroyChecked(w) == XUI_OK);
}

static void chips(pixel_fixture_t* f)
{
	xui_context ctx = f->context;
	xui_widget w = NULL;
	int changes = 0;
	xui_choice_item_t items[] = {{7, "Long label", 0, 1}, {9, "Locked", 1, 1}};
	xui_multi_select_desc_t desc = {.iSize=sizeof(desc), .arrItems=items, .iItemCount=2};
	PIXEL_CHECK(xuiMultiSelectCreate(ctx, &w, &desc) == XUI_OK);
	PIXEL_CHECK(xuiMultiSelectSetOnChange(w, changed, &changes) == XUI_OK);
	PIXEL_CHECK(xuiWidgetAddChild(f->root, w) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetRect(w, (xui_rect_t){12, 8, 140, 32}) == XUI_OK && xuiLayout(ctx) == XUI_OK);
	/* Width 140 leaves 51 pixels for the first chip beside the overflow count. */
	click(ctx, 60, 24);
	PIXEL_CHECK(!xuiMultiSelectIsOpen(w) && changes == 1 && !xuiMultiSelectIsSelected(w, 7));
	PIXEL_CHECK(xuiMultiSelectSetOpen(w, 0) == XUI_OK && xuiMultiSelectSetSelected(w, 7, 1) == XUI_OK);
	PIXEL_CHECK(xuiRenderPrepare(ctx) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetRect(w, (xui_rect_t){12, 8, 340, 32}) == XUI_OK && xuiLayout(ctx) == XUI_OK);
	click(ctx, 60, 24);
	PIXEL_CHECK(xuiMultiSelectIsOpen(w) && xuiMultiSelectIsSelected(w, 7) && changes == 1);
	PIXEL_CHECK(xuiMultiSelectSetOpen(w, 0) == XUI_OK && xuiRenderPrepare(ctx) == XUI_OK);
	xuiTestRecorderResetTextCounters(&f->proxy);
	for (int i = 0; i < 8; ++i) pixel_paint(f, w, 0);
	PIXEL_CHECK(xuiTestRecorderGetTextMeasureCount(&f->proxy) == 0);
	click(ctx, 184, 24); /* Right end of the locked chip. */
	PIXEL_CHECK(xuiMultiSelectIsSelected(w, 9) && xuiMultiSelectIsOpen(w) && changes == 1);
	PIXEL_CHECK(xuiMultiSelectSetOpen(w, 0) == XUI_OK);
	xui_choice_item_t replacement[] = {{3, "Other", 0, 0}, {4, "B", 0, 1}};
	PIXEL_CHECK(xuiMultiSelectSetItems(w, replacement, 2) == XUI_OK);
	click(ctx, 46, 24);
	PIXEL_CHECK(!xuiMultiSelectIsOpen(w) && !xuiMultiSelectGetSelectedCount(w) && changes == 2);
	PIXEL_CHECK(xuiWidgetDestroyChecked(w) == XUI_OK);
}

int main(void)
{
	pixel_fixture_t f;
	if (!pixel_init(&f)) return 1;
	owner_buttons(&f, 0);
	owner_buttons(&f, 1);
	chips(&f);
	pixel_cleanup(&f);
	return pixel_result("xui_choice_popup_test");
}
