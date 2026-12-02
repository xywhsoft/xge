#include "xui_control_pixel_test.h"

#define REQUIRE(expr) do { \
	int ok = !!(expr); \
	PIXEL_CHECK(ok && #expr); \
	if (!ok) return; \
} while (0)

static int add_text(xui_widget grid, int category, const char* id, const char* value)
{
	const xui_property_desc_t desc = {.sId = id, .sName = id, .sValue = value,
		.iType = XUI_TABLE_CELL_TYPE_TEXT};
	return xuiPropertyGridAddProperty(grid, category, &desc);
}

static int key(xui_context context, int code)
{
	int status = xuiInputKeyDown(context, code, 0);
	if (status == XUI_OK) status = xuiInputKeyUp(context, code, 0);
	return status == XUI_OK ? xuiDispatchPendingEvents(context) : status;
}

static void check_selection(xui_widget grid, xui_widget view, int expected)
{
	int row = -1, column = -1;
	PIXEL_CHECK(xuiTableViewGetSelectedCell(view, &row, &column) == XUI_OK);
	printf("Selection: expected property=%d, model=%d, table property=%d (%d,%d)\n",
		expected, xuiPropertyGridGetSelected(grid), xuiPropertyGridGetVisibleProperty(grid, row), row, column);
	PIXEL_CHECK(xuiPropertyGridGetSelected(grid) == expected);
	PIXEL_CHECK(expected >= 0 ? column == 1 && xuiPropertyGridGetVisibleProperty(grid, row) == expected :
		row == -1 && column == -1);
}

static void test_transitions(pixel_fixture_t* f)
{
	xui_widget grid = NULL;
	REQUIRE(xuiWidgetSetLayoutType(f->root, XUI_LAYOUT_MANUAL) == XUI_OK);
	REQUIRE(xuiPropertyGridCreate(f->context, &grid, NULL) == XUI_OK && grid);
	REQUIRE(xuiWidgetSetRect(grid, (xui_rect_t){20, 20, 360, 220}) == XUI_OK);
	REQUIRE(xuiWidgetAddChild(f->root, grid) == XUI_OK);
	int category = xuiPropertyGridAddCategory(grid, "group", "Group", 1);
	REQUIRE(category >= 0);
	int preceding = add_text(grid, category, "preceding", "untouched");
	int previous = add_text(grid, category, "previous", "previous value");
	int edited = add_text(grid, category, "edited", "initial value");
	REQUIRE(preceding == 0 && previous == 1 && edited == 2);
	xui_widget view = xuiPropertyGridGetTableView(grid);
	xui_widget table = xuiPropertyGridGetTableGrid(grid);
	REQUIRE(view && table && xuiLayout(f->context) == XUI_OK);
	REQUIRE(xuiPropertyGridSetSelected(grid, previous) == XUI_OK);
	REQUIRE(xuiSetFocusWidget(f->context, view) == XUI_OK);
	int commits = xuiTableGridGetCommitCount(table);
	int selections = xuiPropertyGridGetSelectCount(grid);

	REQUIRE(xuiPropertyGridBeginEditChecked(grid, edited) == 1 && xuiPropertyGridIsEditing(grid));
	xui_widget editor = xuiGetFocusWidget(f->context);
	REQUIRE(editor && editor != view && xuiInputGetText(editor) && strcmp(xuiInputGetText(editor), "initial value") == 0);
	check_selection(grid, view, edited);
	PIXEL_CHECK(xuiPropertyGridGetSelectCount(grid) == selections);
	REQUIRE(xuiInputSetText(editor, "projection commit") == XUI_OK);
	REQUIRE(xuiPropertyGridSetPropertyFlags(grid, preceding, XUI_PROPERTY_FLAG_HIDDEN) == XUI_OK);
	PIXEL_CHECK(!xuiPropertyGridIsEditing(grid) && xuiGetFocusWidget(f->context) == view);
	PIXEL_CHECK(xuiTableGridGetCommitCount(table) == commits + 1);
	PIXEL_CHECK(strcmp(xuiPropertyGridGetValue(grid, edited), "projection commit") == 0);
	check_selection(grid, view, edited);

	REQUIRE(key(f->context, XUI_KEY_ENTER) == XUI_OK && xuiPropertyGridIsEditing(grid));
	REQUIRE(xuiGetFocusWidget(f->context) == editor);
	printf("Reused editor after projection: %s\n", xuiInputGetText(editor));
	PIXEL_CHECK(strcmp(xuiInputGetText(editor), "projection commit") == 0);
	REQUIRE(xuiInputSetText(editor, "discard me") == XUI_OK);
	REQUIRE(key(f->context, XUI_KEY_ESCAPE) == XUI_OK);
	PIXEL_CHECK(!xuiPropertyGridIsEditing(grid) && xuiGetFocusWidget(f->context) == view);
	PIXEL_CHECK(xuiTableGridGetCommitCount(table) == commits + 1);
	PIXEL_CHECK(strcmp(xuiPropertyGridGetValue(grid, edited), "projection commit") == 0);
	PIXEL_CHECK(strcmp(xuiPropertyGridGetValue(grid, previous), "previous value") == 0);

	REQUIRE(key(f->context, XUI_KEY_ENTER) == XUI_OK && xuiGetFocusWidget(f->context) == editor);
	REQUIRE(xuiInputSetText(editor, "keyboard commit") == XUI_OK);
	REQUIRE(key(f->context, XUI_KEY_ENTER) == XUI_OK);
	PIXEL_CHECK(!xuiPropertyGridIsEditing(grid) && xuiGetFocusWidget(f->context) == view);
	PIXEL_CHECK(xuiTableGridGetCommitCount(table) == commits + 2);
	PIXEL_CHECK(strcmp(xuiPropertyGridGetValue(grid, edited), "keyboard commit") == 0);
	PIXEL_CHECK(strcmp(xuiPropertyGridGetValue(grid, previous), "previous value") == 0);

	/* Hiding the edited property itself still commits and clears selection. */
	REQUIRE(xuiPropertyGridSetSelected(grid, edited) == XUI_OK);
	REQUIRE(xuiPropertyGridBeginEditChecked(grid, edited) == 1 && xuiGetFocusWidget(f->context) == editor);
	REQUIRE(xuiInputSetText(editor, "hidden commit") == XUI_OK);
	REQUIRE(xuiPropertyGridSetPropertyFlags(grid, edited, XUI_PROPERTY_FLAG_HIDDEN) == XUI_OK);
	PIXEL_CHECK(!xuiPropertyGridIsEditing(grid) && xuiGetFocusWidget(f->context) == view);
	PIXEL_CHECK(xuiTableGridGetCommitCount(table) == commits + 3);
	PIXEL_CHECK(strcmp(xuiPropertyGridGetValue(grid, edited), "hidden commit") == 0);
	check_selection(grid, view, -1);
}

int main(void)
{
	pixel_fixture_t f;
	int ready = pixel_init(&f);
	PIXEL_CHECK(ready);
	if (ready) test_transitions(&f);
	pixel_cleanup(&f);
	return pixel_result("PropertyGrid editor transitions");
}
