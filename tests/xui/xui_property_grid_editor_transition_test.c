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

typedef struct name_click_trace_t {
	int validates;
	int changes;
	int selects;
	int validated_property;
	int changed_property;
	int selected_property;
	int changes_at_select;
	int destroy_on_change;
} name_click_trace_t;

static int validate_name_click(xui_widget grid, int property, const char* id, const char* value,
	int type, void* user)
{
	name_click_trace_t* trace = user;
	trace->validates++;
	trace->validated_property = property;
	return strcmp(value, "invalid draft") != 0;
}

static void change_name_click(xui_widget grid, int property, const char* id, const char* value,
	int type, void* user)
{
	name_click_trace_t* trace = user;
	trace->changes++;
	trace->changed_property = property;
	if (trace->destroy_on_change) xuiWidgetDestroy(grid);
}

static void select_name_click(xui_widget grid, int property, const char* id, void* user)
{
	name_click_trace_t* trace = user;
	trace->selects++;
	trace->selected_property = property;
	trace->changes_at_select = trace->changes;
}

static int name_pointer(xui_context context, int x, int y, int down)
{
	int status = down ? xuiInputPointerDown(context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) :
		xuiInputPointerUp(context, x, y, XUI_POINTER_BUTTON_LEFT, 0);
	return status == XUI_OK ? xuiDispatchPendingEvents(context) : status;
}

static void check_editor_property(xui_widget grid, xui_widget table, int expected)
{
	int row = -1, column = -1;
	PIXEL_CHECK(xuiTableGridGetEditingCell(table, &row, &column) == XUI_OK);
	PIXEL_CHECK(column == 1 && xuiPropertyGridGetVisibleProperty(grid, row) == expected);
}

static void test_name_click_handoff(pixel_fixture_t* f, int mode, int destroy_on_change)
{
	xui_widget grid = NULL;
	xui_property_grid_desc_t desc = {.iSize = sizeof(desc), .iEditMode = mode};
	name_click_trace_t trace = {0};
	printf("Click another property name while editing (%s%s)\n",
		mode == XUI_TABLE_GRID_EDIT_QUICK ? "quick" : "display",
		destroy_on_change ? ", destroy on change" : "");
	REQUIRE(xuiWidgetSetLayoutType(f->root, XUI_LAYOUT_MANUAL) == XUI_OK);
	REQUIRE(xuiPropertyGridCreate(f->context, &grid, &desc) == XUI_OK);
	REQUIRE(xuiWidgetSetRect(grid, (xui_rect_t){20, 20, 360, 220}) == XUI_OK);
	REQUIRE(xuiWidgetAddChild(f->root, grid) == XUI_OK);
	int category = xuiPropertyGridAddCategory(grid, "group", "Group", 1);
	REQUIRE(category >= 0);
	int edited = add_text(grid, category, "edited", "original");
	int next = add_text(grid, category, "next", "next value");
	REQUIRE(edited == 0 && next == 1);
	REQUIRE(xuiPropertyGridSetValidate(grid, validate_name_click, &trace) == XUI_OK);
	REQUIRE(xuiPropertyGridSetChange(grid, change_name_click, &trace) == XUI_OK);
	REQUIRE(xuiPropertyGridSetSelect(grid, select_name_click, &trace) == XUI_OK);
	xui_widget table = xuiPropertyGridGetTableGrid(grid);
	xui_widget view = xuiPropertyGridGetTableView(grid);
	REQUIRE(table && view && xuiLayout(f->context) == XUI_OK);
	REQUIRE(xuiPropertyGridBeginEdit(grid, edited) == 1);
	xui_widget editor = xuiGetFocusWidget(f->context);
	REQUIRE(editor && editor != view && xuiInputSetText(editor, "invalid draft") == XUI_OK);
	REQUIRE(xuiLayout(f->context) == XUI_OK);

	xui_rect_t world = xuiWidgetGetWorldRect(view), name, value;
	REQUIRE(xuiTableViewGetCellRect(view, 2, 0, &name) == XUI_OK);
	REQUIRE(xuiTableViewGetCellRect(view, 2, 1, &value) == XUI_OK);
	int name_x = (int)(world.fX + name.fX + name.fW / 2);
	int value_x = (int)(world.fX + value.fX + value.fW / 2);
	int y = (int)(world.fY + name.fY + name.fH / 2);

	if (destroy_on_change) {
		trace.destroy_on_change = 1;
		REQUIRE(xuiInputSetText(editor, "close grid") == XUI_OK);
		REQUIRE(name_pointer(f->context, name_x, y, 1) == XUI_OK);
		PIXEL_CHECK(xuiWidgetGetFirstChild(f->root) == NULL);
		REQUIRE(name_pointer(f->context, name_x, y, 0) == XUI_OK);
		PIXEL_CHECK(trace.validates == 1 && trace.validated_property == edited);
		PIXEL_CHECK(trace.changes == 1 && trace.changed_property == edited && trace.selects == 0);
		return;
	}

	REQUIRE(name_pointer(f->context, name_x, y, 1) == XUI_OK);
	check_selection(grid, view, edited);
	check_editor_property(grid, table, edited);
	PIXEL_CHECK(trace.validates == 1 && trace.validated_property == edited);
	PIXEL_CHECK(trace.changes == 0 && trace.selects == 0);
	/* A rejected name press must not fall through to quick edit on release over the value. */
	REQUIRE(name_pointer(f->context, value_x, y, 0) == XUI_OK);
	check_selection(grid, view, edited);
	check_editor_property(grid, table, edited);
	PIXEL_CHECK(trace.validates == 1 && trace.changes == 0 && trace.selects == 0);
	PIXEL_CHECK(strcmp(xuiInputGetText(editor), "invalid draft") == 0);
	PIXEL_CHECK(strcmp(xuiPropertyGridGetValue(grid, edited), "original") == 0);
	PIXEL_CHECK(strcmp(xuiPropertyGridGetValue(grid, next), "next value") == 0);

	REQUIRE(xuiInputSetText(editor, "accepted draft") == XUI_OK);
	REQUIRE(name_pointer(f->context, name_x, y, 1) == XUI_OK);
	check_selection(grid, view, next);
	PIXEL_CHECK(!xuiPropertyGridIsEditing(grid));
	PIXEL_CHECK(trace.validates == 2 && trace.validated_property == edited);
	PIXEL_CHECK(trace.changes == 1 && trace.changed_property == edited);
	PIXEL_CHECK(trace.selects == 1 && trace.selected_property == next && trace.changes_at_select == 1);
	PIXEL_CHECK(strcmp(xuiPropertyGridGetValue(grid, edited), "accepted draft") == 0);

	REQUIRE(name_pointer(f->context, name_x, y, 0) == XUI_OK);
	if (mode == XUI_TABLE_GRID_EDIT_QUICK) {
		check_editor_property(grid, table, next);
		PIXEL_CHECK(xuiGetFocusWidget(f->context) == editor);
		REQUIRE(key(f->context, XUI_KEY_ESCAPE) == XUI_OK);
	}
	PIXEL_CHECK(!xuiPropertyGridIsEditing(grid));
	PIXEL_CHECK(trace.validates == 2 && trace.changes == 1 && trace.selects == 1);
	PIXEL_CHECK(strcmp(xuiPropertyGridGetValue(grid, next), "next value") == 0);
}

int main(void)
{
	pixel_fixture_t f;
	int ready = pixel_init(&f);
	PIXEL_CHECK(ready);
	if (ready) test_transitions(&f);
	pixel_cleanup(&f);
	for (int i = 0; i < 3; ++i) {
		ready = pixel_init(&f);
		PIXEL_CHECK(ready);
		if (ready) test_name_click_handoff(&f,
			i == 0 ? XUI_TABLE_GRID_EDIT_DISPLAY : XUI_TABLE_GRID_EDIT_QUICK, i == 2);
		pixel_cleanup(&f);
	}
	return pixel_result("PropertyGrid editor transitions");
}
