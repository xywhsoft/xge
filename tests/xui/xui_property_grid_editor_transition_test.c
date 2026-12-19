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

typedef struct name_reentry_t {
	int target;
	int replacement;
	int selects;
	int opened;
	int rebuild;
	int rebuilt;
} name_reentry_t;

static void select_replacement(xui_widget grid, int property, const char* id, void* user)
{
	name_reentry_t* trace = user;
	trace->selects++;
	if (property != trace->target) return;
	if (trace->rebuild) {
		if (xuiPropertyGridClear(grid) != XUI_OK) return;
		int category = xuiPropertyGridAddCategory(grid, "group", "Replacement group", 1);
		trace->rebuilt = category >= 0 && add_text(grid, category, id, "rebuilt value") == property &&
			xuiPropertyGridSetSelected(grid, property) == XUI_OK;
		return;
	}
	trace->opened = xuiPropertyGridBeginEditChecked(grid, trace->replacement);
}

static void test_name_click_reentry(pixel_fixture_t* f, int same_property, int rebuild)
{
	xui_widget grid = NULL;
	const xui_property_grid_desc_t desc = {.iSize = sizeof(desc), .iEditMode = XUI_TABLE_GRID_EDIT_QUICK};
	printf("Quick edit name release after selection callback %s\n", rebuild ? "rebuilds the same row" :
		same_property ? "opens the clicked editor" : "opens another editor");
	REQUIRE(xuiWidgetSetLayoutType(f->root, XUI_LAYOUT_MANUAL) == XUI_OK);
	REQUIRE(xuiPropertyGridCreate(f->context, &grid, &desc) == XUI_OK);
	REQUIRE(xuiWidgetSetRect(grid, (xui_rect_t){20, 20, 360, 220}) == XUI_OK);
	REQUIRE(xuiWidgetAddChild(f->root, grid) == XUI_OK);
	int category = xuiPropertyGridAddCategory(grid, "group", "Group", 1);
	REQUIRE(category >= 0);
	int target = add_text(grid, category, "clicked", "clicked value");
	int replacement = add_text(grid, category, "replacement", "replacement value");
	REQUIRE(target == 0 && replacement == 1);
	if (same_property) replacement = target;
	name_reentry_t trace = {.target = target, .replacement = replacement, .rebuild = rebuild};
	REQUIRE(xuiPropertyGridSetSelect(grid, select_replacement, &trace) == XUI_OK);
	xui_widget view = xuiPropertyGridGetTableView(grid);
	xui_widget table = xuiPropertyGridGetTableGrid(grid);
	REQUIRE(view && table && xuiLayout(f->context) == XUI_OK);
	xui_rect_t world = xuiWidgetGetWorldRect(view), name;
	REQUIRE(xuiTableViewGetCellRect(view, 1, 0, &name) == XUI_OK);
	int x = (int)(world.fX + name.fX + name.fW / 2);
	int y = (int)(world.fY + name.fY + name.fH / 2);

	REQUIRE(name_pointer(f->context, x, y, 1) == XUI_OK);
	if (rebuild) {
		REQUIRE(trace.selects == 1 && trace.rebuilt);
		check_selection(grid, view, target);
		REQUIRE(name_pointer(f->context, x, y, 0) == XUI_OK);
		PIXEL_CHECK(!xuiPropertyGridIsEditing(grid));
		check_selection(grid, view, target);
		REQUIRE(xuiSetFocusWidget(f->context, view) == XUI_OK);
		REQUIRE(key(f->context, XUI_KEY_ENTER) == XUI_OK);
		check_editor_property(grid, table, target);
		const char* text = xuiInputGetText(xuiGetFocusWidget(f->context));
		PIXEL_CHECK(text && strcmp(text, "rebuilt value") == 0);
		PIXEL_CHECK(trace.selects == 1);
		return;
	}
	REQUIRE(trace.selects == 1 && trace.opened == 1);
	check_selection(grid, view, replacement);
	check_editor_property(grid, table, replacement);
	xui_widget editor = xuiGetFocusWidget(f->context);
	REQUIRE(editor && editor != view && xuiInputSetText(editor, "replacement draft") == XUI_OK);

	REQUIRE(name_pointer(f->context, x, y, 0) == XUI_OK);
	check_selection(grid, view, replacement);
	check_editor_property(grid, table, replacement);
	PIXEL_CHECK(xuiGetFocusWidget(f->context) == editor);
	PIXEL_CHECK(strcmp(xuiInputGetText(editor), "replacement draft") == 0);
	PIXEL_CHECK(xuiTableGridGetCommitCount(table) == 0);
	PIXEL_CHECK(strcmp(xuiPropertyGridGetValue(grid, replacement),
		same_property ? "clicked value" : "replacement value") == 0);

	REQUIRE(key(f->context, XUI_KEY_ESCAPE) == XUI_OK);
	PIXEL_CHECK(!xuiPropertyGridIsEditing(grid) && xuiGetFocusWidget(f->context) == view);
	check_selection(grid, view, replacement);
	REQUIRE(key(f->context, XUI_KEY_ENTER) == XUI_OK);
	check_editor_property(grid, table, replacement);
	PIXEL_CHECK(strcmp(xuiPropertyGridGetValue(grid, target), "clicked value") == 0);
	PIXEL_CHECK(trace.selects == 1);
}

typedef struct enum_edit_trace_t {
	int category;
	int other;
	int validates;
	int changes;
	int collapse_result;
	int begin_result;
	char validated[XUI_PROPERTY_GRID_VALUE_CAPACITY];
} enum_edit_trace_t;

static int validate_enum_edit(xui_widget grid, int property, const char* id, const char* value,
	int type, void* user)
{
	enum_edit_trace_t* trace = user;
	trace->validates++;
	snprintf(trace->validated, sizeof(trace->validated), "%s", value);
	if (strcmp(value, "Gamma") != 0) return 1;
	trace->collapse_result = xuiPropertyGridSetCategoryExpanded(grid, trace->category, 0);
	trace->begin_result = xuiPropertyGridBeginEdit(grid, trace->other);
	return 0;
}

static void change_enum_edit(xui_widget grid, int property, const char* id, const char* value,
	int type, void* user)
{
	((enum_edit_trace_t*)user)->changes++;
}

static void test_enum_reopen(pixel_fixture_t* f, int with_item_data)
{
	enum { Alpha, DisabledBeta, Beta, Gamma, Count };
	const char* items[] = {"Alpha", "Beta", "Beta", "Gamma"};
	const int enabled[] = {1, 0, 1, 1};
	const xui_combobox_item_t item_data[] = {
		{.sText = "Alpha", .iValue = 101, .bEnabled = 1},
		{.sText = "Beta", .iValue = 102, .bEnabled = 0},
		{.sText = "Beta", .iValue = 103, .bEnabled = 1},
		{.sText = "Gamma", .iValue = 104, .bEnabled = 1},
	};
	const xui_property_desc_t property = {.sId = "choice", .sValue = "Alpha", .iType = XUI_TABLE_CELL_TYPE_ENUM};
	const xui_table_grid_editor_config_t config = {
		.arrEnumItems = with_item_data ? NULL : items,
		.arrEnumItemData = with_item_data ? item_data : NULL,
		.arrEnumEnabled = with_item_data ? NULL : enabled,
		.iEnumItemCount = Count, .iEnumSelected = Alpha,
	};
	enum_edit_trace_t trace = {.collapse_result = XUI_OK, .begin_result = 1};
	xui_widget grid = NULL;
	printf("Keyboard enum reopen (%s)\n", with_item_data ? "item data" : "labels");
	REQUIRE(xuiWidgetSetLayoutType(f->root, XUI_LAYOUT_MANUAL) == XUI_OK);
	REQUIRE(xuiPropertyGridCreate(f->context, &grid, NULL) == XUI_OK && grid);
	REQUIRE(xuiPropertyGridSetEditMode(grid, XUI_TABLE_GRID_EDIT_DISPLAY) == XUI_OK);
	REQUIRE(xuiWidgetSetRect(grid, (xui_rect_t){20, 20, 360, 220}) == XUI_OK);
	REQUIRE(xuiWidgetAddChild(f->root, grid) == XUI_OK);
	trace.category = xuiPropertyGridAddCategory(grid, "group", "Group", 1);
	REQUIRE(trace.category == 0);
	int edited = xuiPropertyGridAddProperty(grid, trace.category, &property);
	trace.other = add_text(grid, trace.category, "other", "other value");
	REQUIRE(edited == 0 && trace.other == 1);
	REQUIRE(xuiPropertyGridSetEditorConfig(grid, edited, &config) == XUI_OK);
	REQUIRE(xuiPropertyGridSetValidate(grid, validate_enum_edit, &trace) == XUI_OK);
	REQUIRE(xuiPropertyGridSetChange(grid, change_enum_edit, &trace) == XUI_OK);
	xui_widget view = xuiPropertyGridGetTableView(grid);
	xui_widget table = xuiPropertyGridGetTableGrid(grid);
	REQUIRE(view && table && xuiLayout(f->context) == XUI_OK);
	REQUIRE(xuiPropertyGridSetSelected(grid, edited) == XUI_OK);
	REQUIRE(xuiSetFocusWidget(f->context, view) == XUI_OK);
	REQUIRE(key(f->context, XUI_KEY_ENTER) == XUI_OK && xuiPropertyGridIsEditing(grid));
	xui_widget combo = xuiGetFocusWidget(f->context);
	REQUIRE(combo && combo != view && xuiComboBoxGetSelected(combo) == Alpha);
	REQUIRE(xuiComboBoxSetSelected(combo, Beta) == XUI_OK);
	REQUIRE(key(f->context, XUI_KEY_ENTER) == XUI_OK && !xuiPropertyGridIsEditing(grid));
	REQUIRE(strcmp(xuiPropertyGridGetValue(grid, edited), "Beta") == 0 && trace.changes == 1);

	REQUIRE(key(f->context, XUI_KEY_ENTER) == XUI_OK && xuiGetFocusWidget(f->context) == combo);
	PIXEL_CHECK(xuiComboBoxGetSelected(combo) == Beta);
	REQUIRE(key(f->context, XUI_KEY_ENTER) == XUI_OK && !xuiPropertyGridIsEditing(grid));
	printf("Untouched reopen committed value=%s; change callbacks=%d\n",
		xuiPropertyGridGetValue(grid, edited), trace.changes);
	PIXEL_CHECK(strcmp(trace.validated, "Beta") == 0);
	PIXEL_CHECK(strcmp(xuiPropertyGridGetValue(grid, edited), "Beta") == 0);
	PIXEL_CHECK(trace.validates == 2 && trace.changes == 1 && xuiTableGridGetCommitCount(table) == 1);

	/* Start the rejection case from the same model even on a regressing SDK. */
	REQUIRE(xuiPropertyGridSetValue(grid, edited, "Beta") == XUI_OK);
	int commits = xuiTableGridGetCommitCount(table), changes = trace.changes;
	int selections = xuiPropertyGridGetSelectCount(grid);
	REQUIRE(key(f->context, XUI_KEY_ENTER) == XUI_OK && xuiGetFocusWidget(f->context) == combo);
	REQUIRE(xuiComboBoxSetSelected(combo, Gamma) == XUI_OK);
	REQUIRE(key(f->context, XUI_KEY_ENTER) == XUI_OK);
	check_selection(grid, view, edited);
	check_editor_property(grid, table, edited);
	PIXEL_CHECK(xuiGetFocusWidget(f->context) == combo && xuiComboBoxGetSelected(combo) == Gamma);
	PIXEL_CHECK(trace.validates == 3 && strcmp(trace.validated, "Gamma") == 0 && trace.changes == changes);
	PIXEL_CHECK(trace.collapse_result == XUI_ERROR_INVALID_STATE && trace.begin_result == 0);
	PIXEL_CHECK(xuiPropertyGridGetCategoryExpanded(grid, trace.category) == 1 && xuiPropertyGridGetToggleCount(grid) == 0);
	PIXEL_CHECK(strcmp(xuiPropertyGridGetValue(grid, edited), "Beta") == 0);
	PIXEL_CHECK(strcmp(xuiPropertyGridGetValue(grid, trace.other), "other value") == 0);
	PIXEL_CHECK(xuiTableGridGetCommitCount(table) == commits && xuiPropertyGridGetSelectCount(grid) == selections);
	REQUIRE(key(f->context, XUI_KEY_ESCAPE) == XUI_OK && !xuiPropertyGridIsEditing(grid));
	PIXEL_CHECK(xuiGetFocusWidget(f->context) == view && strcmp(xuiPropertyGridGetValue(grid, edited), "Beta") == 0);

	/* A configured index still supplies the fallback for an unlisted model value. */
	REQUIRE(xuiPropertyGridSetValue(grid, edited, "unlisted") == XUI_OK);
	REQUIRE(key(f->context, XUI_KEY_ENTER) == XUI_OK && xuiGetFocusWidget(f->context) == combo);
	PIXEL_CHECK(xuiComboBoxGetSelected(combo) == Alpha);
	REQUIRE(key(f->context, XUI_KEY_ESCAPE) == XUI_OK && !xuiPropertyGridIsEditing(grid));
	PIXEL_CHECK(strcmp(xuiPropertyGridGetValue(grid, edited), "unlisted") == 0);
}

typedef struct {
	xui_widget grid;
	int property;
	xui_ime_set_enabled_proc original;
	int calls;
	int opened;
	int wrote;
	xui_widget editor;
} focus_edit_trace_t;

/* XUI queues widget focus events. Observe the synchronous focus change
 * at the host IME boundary, while the projection mutation is in progress. */
static focus_edit_trace_t* active_focus_trace;

static int begin_edit_on_focus(xui_test_hooks hooks, int enabled)
{
	focus_edit_trace_t* trace = active_focus_trace;
	int status = trace->original ? trace->original(hooks, enabled) : XUI_OK;
	xui_widget view = xuiPropertyGridGetTableView(trace->grid);
	if ( xuiGetFocusWidget(xuiWidgetGetContext(view)) != view || trace->calls++ != 0 ) return status;
	trace->opened = xuiPropertyGridBeginEdit(trace->grid, trace->property);
	if (trace->opened) {
		trace->editor = xuiGetFocusWidget(xuiWidgetGetContext(view));
		trace->wrote = trace->editor != view && xuiInputSetText(trace->editor, "new draft") == XUI_OK;
	}
	return status;
}

static void test_focus_edit_reentry(pixel_fixture_t* f, int hide)
{
	xui_widget grid = NULL;
	printf("Focus opens a replacement editor during %s\n", hide ? "property hide" : "category collapse");
	REQUIRE(xuiWidgetSetLayoutType(f->root, XUI_LAYOUT_MANUAL) == XUI_OK);
	REQUIRE(xuiPropertyGridCreate(f->context, &grid, NULL) == XUI_OK && grid);
	REQUIRE(xuiWidgetSetRect(grid, (xui_rect_t){20, 20, 360, 220}) == XUI_OK);
	REQUIRE(xuiWidgetAddChild(f->root, grid) == XUI_OK);
	int category = xuiPropertyGridAddCategory(grid, "group", "Group", 1);
	REQUIRE(category == 0);
	int source = add_text(grid, category, "source", "old source");
	int sibling = add_text(grid, category, "sibling", "old sibling");
	REQUIRE(source == 0 && sibling == 1);
	xui_widget view = xuiPropertyGridGetTableView(grid);
	xui_widget table = xuiPropertyGridGetTableGrid(grid);
	REQUIRE(view && table && xuiLayout(f->context) == XUI_OK);
	REQUIRE(xuiPropertyGridBeginEdit(grid, source));
	xui_widget editor = xuiGetFocusWidget(f->context);
	REQUIRE(editor && editor != view && xuiInputSetText(editor, "first draft") == XUI_OK);

	focus_edit_trace_t trace = {.grid = grid, .property = sibling};
	trace.original = f->proxy.hooks.imeSetEnabled;
	active_focus_trace = &trace;
	f->proxy.hooks.imeSetEnabled = begin_edit_on_focus;
	int result = hide ? xuiPropertyGridSetPropertyFlags(grid, sibling, XUI_PROPERTY_FLAG_HIDDEN) :
		xuiPropertyGridSetCategoryExpanded(grid, category, 0);
	f->proxy.hooks.imeSetEnabled = trace.original;
	active_focus_trace = NULL;

	int visible = xuiPropertyGridGetVisibleCount(grid);
	printf("Mutation=%d, focus callback calls=%d, opened=%d, wrote=%d, rows=%d\n",
		result, trace.calls, trace.opened, trace.wrote, visible);
	PIXEL_CHECK(trace.calls == 1 && trace.opened && trace.wrote);
	PIXEL_CHECK(result == XUI_ERROR_INVALID_STATE);
	PIXEL_CHECK(xuiPropertyGridGetCategoryExpanded(grid, category) == 1 &&
		xuiPropertyGridGetToggleCount(grid) == 0);
	PIXEL_CHECK(xuiPropertyGridGetPropertyFlags(grid, sibling) == 0 && visible == 3);
	PIXEL_CHECK(strcmp(xuiPropertyGridGetValue(grid, source), "first draft") == 0);
	PIXEL_CHECK(strcmp(xuiPropertyGridGetValue(grid, sibling), "old sibling") == 0);
	PIXEL_CHECK(xuiTableGridGetCommitCount(table) == 1 && xuiTableGridGetCancelCount(table) == 0);
	check_selection(grid, view, sibling);
	check_editor_property(grid, table, sibling);
	const char* draft = trace.editor ? xuiInputGetText(trace.editor) : NULL;
	PIXEL_CHECK(draft && strcmp(draft, "new draft") == 0 && xuiGetFocusWidget(f->context) == trace.editor);

	PIXEL_CHECK(key(f->context, XUI_KEY_ENTER) == XUI_OK && !xuiPropertyGridIsEditing(grid));
	PIXEL_CHECK(strcmp(xuiPropertyGridGetValue(grid, sibling), "new draft") == 0);
	PIXEL_CHECK(xuiTableGridGetCommitCount(table) == 2 && xuiGetFocusWidget(f->context) == view);
	PIXEL_CHECK((hide ? xuiPropertyGridSetPropertyFlags(grid, sibling, XUI_PROPERTY_FLAG_HIDDEN) :
		xuiPropertyGridSetCategoryExpanded(grid, category, 0)) == XUI_OK);
	PIXEL_CHECK(xuiPropertyGridGetVisibleCount(grid) == (hide ? 2 : 1));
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
	for (int i = 0; i < 3; ++i) {
		ready = pixel_init(&f);
		PIXEL_CHECK(ready);
		if (ready) test_name_click_reentry(&f, i == 1, i == 2);
		pixel_cleanup(&f);
	}
	for (int i = 0; i < 2; ++i) {
		ready = pixel_init(&f);
		PIXEL_CHECK(ready);
		if (ready) test_enum_reopen(&f, i);
		pixel_cleanup(&f);
	}
	for (int i = 0; i < 2; ++i) {
		ready = pixel_init(&f);
		PIXEL_CHECK(ready);
		if (ready) test_focus_edit_reentry(&f, i);
		pixel_cleanup(&f);
	}
	return pixel_result("PropertyGrid editor transitions");
}
