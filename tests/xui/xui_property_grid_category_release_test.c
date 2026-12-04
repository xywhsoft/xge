#include "xui_control_pixel_test.h"

#define REQUIRE(expr) do { \
	int ok = !!(expr); \
	PIXEL_CHECK(ok && #expr); \
	if (!ok) return; \
} while (0)

typedef struct trace_t {
	int validates;
	int validated_property;
	int changes;
	int selects;
} trace_t;

static int validate(xui_widget grid, int property, const char* id, const char* value, int type, void* user)
{
	trace_t* trace = user;
	trace->validates++;
	trace->validated_property = property;
	return strcmp(value, "invalid draft") != 0;
}

static void changed(xui_widget grid, int property, const char* id, const char* value, int type, void* user)
{
	((trace_t*)user)->changes++;
}

static void selected(xui_widget grid, int property, const char* id, void* user)
{
	((trace_t*)user)->selects++;
}

static int add_text(xui_widget grid, int category, const char* id, const char* value)
{
	const xui_property_desc_t desc = {.sId = id, .sName = id, .sValue = value,
		.iType = XUI_TABLE_CELL_TYPE_TEXT};
	return xuiPropertyGridAddProperty(grid, category, &desc);
}

static int pointer(xui_context context, int x, int y, int down)
{
	int status = down ? xuiInputPointerDown(context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) :
		xuiInputPointerUp(context, x, y, XUI_POINTER_BUTTON_LEFT, 0);
	return status == XUI_OK ? xuiDispatchPendingEvents(context) : status;
}

static void check_editor(xui_widget grid, xui_widget table, int expected)
{
	int row = -1, column = -1;
	PIXEL_CHECK(xuiTableGridGetEditingCell(table, &row, &column) == XUI_OK);
	PIXEL_CHECK(column == 1 && xuiPropertyGridGetVisibleProperty(grid, row) == expected);
}

static void test_category_release(pixel_fixture_t* f, int rejected)
{
	xui_widget grid = NULL;
	const xui_property_grid_desc_t desc = {.iSize = sizeof(desc), .iEditMode = XUI_TABLE_GRID_EDIT_QUICK};
	trace_t trace = {0};
	printf("Category press, then release over a value (%s)\n", rejected ? "invalid draft" : "valid draft");
	REQUIRE(xuiWidgetSetLayoutType(f->root, XUI_LAYOUT_MANUAL) == XUI_OK);
	REQUIRE(xuiPropertyGridCreate(f->context, &grid, &desc) == XUI_OK);
	REQUIRE(xuiWidgetSetRect(grid, (xui_rect_t){20, 20, 360, 220}) == XUI_OK);
	REQUIRE(xuiWidgetAddChild(f->root, grid) == XUI_OK);
	int before = xuiPropertyGridAddCategory(grid, "before", "Before", 1);
	int after = xuiPropertyGridAddCategory(grid, "after", "After", 1);
	REQUIRE(before == 0 && after == 1 && add_text(grid, before, "hidden", "before value") == 0);
	int edited = add_text(grid, after, "edited", "original");
	int next = add_text(grid, after, "next", "next value");
	REQUIRE(edited == 1 && next == 2);
	REQUIRE(xuiPropertyGridSetValidate(grid, validate, &trace) == XUI_OK);
	REQUIRE(xuiPropertyGridSetChange(grid, changed, &trace) == XUI_OK);
	REQUIRE(xuiPropertyGridSetSelect(grid, selected, &trace) == XUI_OK);
	xui_widget table = xuiPropertyGridGetTableGrid(grid);
	xui_widget view = xuiPropertyGridGetTableView(grid);
	REQUIRE(table && view && xuiLayout(f->context) == XUI_OK);
	REQUIRE(xuiPropertyGridBeginEditChecked(grid, edited) == 1);
	xui_widget editor = xuiGetFocusWidget(f->context);
	const char* draft = rejected ? "invalid draft" : "accepted draft";
	REQUIRE(editor && editor != view && xuiInputSetText(editor, draft) == XUI_OK);
	REQUIRE(xuiLayout(f->context) == XUI_OK);

	xui_rect_t world = xuiWidgetGetWorldRect(view), category, value;
	REQUIRE(xuiTableViewGetCellRect(view, 0, 0, &category) == XUI_OK);
	int x = (int)(world.fX + category.fX + 10);
	int y = (int)(world.fY + category.fY + category.fH / 2);
	REQUIRE(pointer(f->context, x, y, 1) == XUI_OK);
	PIXEL_CHECK(xuiPropertyGridGetCategoryExpanded(grid, before) == rejected);
	PIXEL_CHECK(xuiPropertyGridGetToggleCount(grid) == !rejected);
	PIXEL_CHECK(trace.validates == 1 && trace.validated_property == edited);
	PIXEL_CHECK(trace.changes == !rejected && trace.selects == 0);
	xui_widget focus_after_press = xuiGetFocusWidget(f->context);
	REQUIRE(xuiLayout(f->context) == XUI_OK);
	int next_row = rejected ? 4 : 3;
	REQUIRE(xuiPropertyGridGetVisibleProperty(grid, next_row) == next);
	REQUIRE(xuiTableViewGetCellRect(view, next_row, 1, &value) == XUI_OK);
	int value_x = (int)(world.fX + value.fX + value.fW / 2);
	int value_y = (int)(world.fY + value.fY + value.fH / 2);
	REQUIRE(xuiInputPointerMove(f->context, value_x, value_y, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	REQUIRE(xuiDispatchPendingEvents(f->context) == XUI_OK);
	REQUIRE(pointer(f->context, value_x, value_y, 0) == XUI_OK);
	printf("After release: validations=%d, commits=%d, editing=%d\n",
		trace.validates, xuiTableGridGetCommitCount(table), xuiPropertyGridIsEditing(grid));
	PIXEL_CHECK(trace.validates == 1 && trace.changes == !rejected && trace.selects == 0);
	PIXEL_CHECK(xuiTableGridGetCommitCount(table) == !rejected);
	PIXEL_CHECK(xuiGetFocusWidget(f->context) == focus_after_press);
	PIXEL_CHECK(strcmp(xuiPropertyGridGetValue(grid, edited), rejected ? "original" : draft) == 0);
	PIXEL_CHECK(strcmp(xuiPropertyGridGetValue(grid, next), "next value") == 0);
	int row = -1, column = -1;
	PIXEL_CHECK(xuiPropertyGridGetSelected(grid) == edited);
	PIXEL_CHECK(xuiTableViewGetSelectedCell(view, &row, &column) == XUI_OK &&
		column == 1 && xuiPropertyGridGetVisibleProperty(grid, row) == edited);
	if (rejected) {
		check_editor(grid, table, edited);
		PIXEL_CHECK(strcmp(xuiInputGetText(editor), draft) == 0);
		REQUIRE(xuiInputKeyDown(f->context, XUI_KEY_ESCAPE, 0) == XUI_OK);
		REQUIRE(xuiInputKeyUp(f->context, XUI_KEY_ESCAPE, 0) == XUI_OK);
		REQUIRE(xuiDispatchPendingEvents(f->context) == XUI_OK);
	}
	PIXEL_CHECK(!xuiPropertyGridIsEditing(grid) && xuiGetFocusWidget(f->context) == view);

	/* A fresh press on the same value still enters quick edit. */
	REQUIRE(pointer(f->context, value_x, value_y, 1) == XUI_OK);
	REQUIRE(pointer(f->context, value_x, value_y, 0) == XUI_OK);
	check_editor(grid, table, next);
}

static void test_category_click(pixel_fixture_t* f)
{
	xui_widget grid = NULL;
	const xui_property_grid_desc_t desc = {.iSize = sizeof(desc), .iEditMode = XUI_TABLE_GRID_EDIT_QUICK};
	REQUIRE(xuiWidgetSetLayoutType(f->root, XUI_LAYOUT_MANUAL) == XUI_OK);
	REQUIRE(xuiPropertyGridCreate(f->context, &grid, &desc) == XUI_OK);
	REQUIRE(xuiWidgetSetRect(grid, (xui_rect_t){20, 20, 360, 220}) == XUI_OK);
	REQUIRE(xuiWidgetAddChild(f->root, grid) == XUI_OK);
	int category = xuiPropertyGridAddCategory(grid, "category", "Category", 1);
	REQUIRE(category == 0 && add_text(grid, category, "value", "Editable value") == 0);
	xui_widget table = xuiPropertyGridGetTableGrid(grid);
	xui_widget view = xuiPropertyGridGetTableView(grid);
	REQUIRE(table && view && xuiLayout(f->context) == XUI_OK);
	xui_rect_t world = xuiWidgetGetWorldRect(view), cell;
	REQUIRE(xuiTableViewGetCellRect(view, 0, 0, &cell) == XUI_OK);
	int x = (int)(world.fX + cell.fX + 10);
	int y = (int)(world.fY + cell.fY + cell.fH / 2);
	REQUIRE(pointer(f->context, x, y, 1) == XUI_OK);
	PIXEL_CHECK(xuiPropertyGridGetCategoryExpanded(grid, category) == 0);
	xui_widget focus = xuiGetFocusWidget(f->context);
	REQUIRE(pointer(f->context, x, y, 0) == XUI_OK);
	PIXEL_CHECK(!xuiPropertyGridIsEditing(grid));
	PIXEL_CHECK(xuiGetFocusWidget(f->context) == focus);
	PIXEL_CHECK(xuiPropertyGridSetCategoryExpanded(grid, category, 1) == XUI_OK);
	PIXEL_CHECK(xuiPropertyGridGetVisibleCount(grid) == 2);
	PIXEL_CHECK(!xuiTableGridBeginEdit(table, 0, 0));
	REQUIRE(xuiTableViewGetCellRect(view, 1, 1, &cell) == XUI_OK);
	x = (int)(world.fX + cell.fX + cell.fW / 2);
	y = (int)(world.fY + cell.fY + cell.fH / 2);
	REQUIRE(pointer(f->context, x, y, 1) == XUI_OK);
	REQUIRE(pointer(f->context, x, y, 0) == XUI_OK);
	check_editor(grid, table, 0);
}

int main(void)
{
	for (int rejected = 0; rejected <= 1; ++rejected) {
		pixel_fixture_t f;
		int ready = pixel_init(&f);
		PIXEL_CHECK(ready);
		if (ready) test_category_release(&f, rejected);
		pixel_cleanup(&f);
	}
	pixel_fixture_t f;
	int ready = pixel_init(&f);
	PIXEL_CHECK(ready);
	if (ready) test_category_click(&f);
	pixel_cleanup(&f);
	return pixel_result("PropertyGrid category release");
}
