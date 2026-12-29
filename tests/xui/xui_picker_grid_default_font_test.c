#include "xui_test_recorder.h"
#include "xui_control_pixel_test.h"

static xui_draw_text_proc base_draw;
static xui_text_shape_proc base_shape;
static const char* popup_label;
static const char* field_label;
static const char* draft_text;
static xui_rect_t field_rect;
static xui_font popup_font;
static xui_font field_font;
static xui_font draft_font;
static int popup_draws, field_draws;
static int row_counts, cell_reads, config_reads, model_writes, changes;

static int track_text(xui_test_hooks proxy, xui_draw_context draw, const xui_text_item_t* item,
	xui_rect_t rect, uint32_t color, uint32_t flags)
{
	if (popup_label && item->sText && strcmp(item->sText, popup_label) == 0) {
		popup_font = item->pFont;
		++popup_draws;
	}
	if (field_label && item->sText && strcmp(item->sText, field_label) == 0 &&
		rect.fX == field_rect.fX && rect.fY == field_rect.fY && rect.fW == field_rect.fW && rect.fH == field_rect.fH) {
		field_font = item->pFont;
		++field_draws;
	}
	return base_draw(proxy, draw, item, rect, color, flags);
}

static int track_shape(xui_test_hooks proxy, const xui_text_item_t* item, xui_text_shape_t* shape)
{
	if (draft_text && item->sText && item->iTextSize == (int)strlen(draft_text) &&
		memcmp(item->sText, draft_text, item->iTextSize) == 0) draft_font = item->pFont;
	return base_shape(proxy, item, shape);
}

static int count_rows(xui_widget grid, void* user)
{
	++row_counts;
	return 1;
}

static int read_cell(xui_widget grid, int row, int column, xui_table_view_cell_t* cell, void* user)
{
	++cell_reads;
	cell->sText = column ? "2026-05-18" : "#2F80ED";
	cell->iType = column ? XUI_TABLE_CELL_TYPE_DATE : XUI_TABLE_CELL_TYPE_COLOR;
	return XUI_OK;
}

static int read_config(xui_widget grid, int row, int column, int type,
	xui_table_grid_editor_config_t* config, void* user)
{
	static const char* options[] = {"Raster", "Vector"};
	if (type == XUI_TABLE_CELL_TYPE_ENUM) {
		config->arrEnumItems = options;
		config->iEnumItemCount = 2;
	}
	++config_reads;
	return XUI_OK;
}

static void write_cell(xui_widget grid, int row, int column, const char* value, int type, void* user)
{
	++model_writes;
}

static void change_cell(xui_widget grid, int row, int column, const char* value, int type, void* user)
{
	++changes;
}

static xui_widget find_child(xui_widget parent, xui_widget_type type)
{
	for (xui_widget child = xuiWidgetGetFirstChild(parent); child; child = xuiWidgetGetNextSibling(child)) {
		if (xuiWidgetGetType(child) == type) return child;
	}
	return NULL;
}

static void same_rect(xui_rect_t a, xui_rect_t b)
{
	PIXEL_CHECK(a.fX == b.fX && a.fY == b.fY && a.fW == b.fW && a.fH == b.fH);
}

static void render(pixel_fixture_t* f)
{
	popup_draws = field_draws = 0;
	popup_font = field_font = NULL;
	PIXEL_CHECK(xuiRender(f->context, f->target, NULL, 0) == XUI_OK);
}

static void check_popup_font(xui_font expected)
{
	printf("  %s draws=%d, expected font=%d\n", popup_label, popup_draws, popup_font == expected);
	PIXEL_CHECK(popup_draws > 0 && popup_font == expected);
}

enum { INHERITED, PINNED, STYLED };

static void check_picker(pixel_fixture_t* f, xui_widget grid, xui_font large, int column, int mode)
{
	const xui_style_property_t named_font = {.iSize = sizeof(named_font), .sName = "font.name",
		.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_STRING, .sText = "picker-small"}};
	xui_widget_type type = column ? xuiDatePickerGetType(f->context) : xuiColorPickerGetType(f->context);
	xui_widget editor = find_child(grid, type);
	xui_widget panel, focus;
	xui_rect_t cell = {0}, world_cell, editor_rect, panel_rect;
	xui_widget table = xuiTableGridGetTableView(grid);
	int row = -1, edited_column = -1;
	int cancels, configs;

	popup_label = column ? "Today" : "Old";
	printf("active %s, %s font\n", column ? "DatePicker" : "ColorPicker",
		mode == PINNED ? "pinned" : mode == STYLED ? "style override" : "inherited");
	PIXEL_CHECK(editor != NULL);
	if (!editor) return;
	PIXEL_CHECK(xuiSetDefaultFont(f->context, f->font) == XUI_OK);
	if (mode == PINNED) PIXEL_CHECK(xuiTableGridSetFont(grid, f->font) == XUI_OK);
	if (mode == STYLED) PIXEL_CHECK(xuiWidgetSetInlineStyle(editor, &named_font, 1) == XUI_OK);
	PIXEL_CHECK(xuiTableGridBeginEdit(grid, 0, column) == 1);
	render(f);
	field_label = column ? xuiDatePickerGetText(editor) : xuiColorPickerGetHex(editor);
	field_rect = column ? xuiDatePickerGetTextRect(editor) : xuiColorPickerGetTextRect(editor);
	PIXEL_CHECK((column ? xuiDatePickerOpen(editor) : xuiColorPickerOpen(editor)) == XUI_OK);
	render(f);
	check_popup_font(f->font);
	PIXEL_CHECK(field_draws > 0 && field_font == f->font);
	panel = column ? xuiDatePickerGetPanelWidget(editor) : xuiColorPickerGetPanelWidget(editor);
	focus = xuiGetFocusWidget(f->context);
	PIXEL_CHECK(panel && focus && xuiTableViewGetCellRect(table, 0, column, &cell) == XUI_OK);
	editor_rect = xuiWidgetGetWorldRect(editor);
	panel_rect = xuiWidgetGetWorldRect(panel);
	world_cell = xuiWidgetGetWorldRect(table);
	world_cell = (xui_rect_t){world_cell.fX + cell.fX, world_cell.fY + cell.fY, cell.fW, cell.fH};
	same_rect(editor_rect, world_cell);
	PIXEL_CHECK(editor_rect.fW > 0 && editor_rect.fH > 0 && panel_rect.fW > 0 && panel_rect.fH > 0);
	cancels = xuiTableGridGetCancelCount(grid);
	configs = config_reads;
	render(f);
	PIXEL_CHECK(popup_draws == 0 && field_draws == 0);

	puts("  Context replacement, direct render");
	row_counts = cell_reads = 0;
	PIXEL_CHECK(xuiSetDefaultFont(f->context, large) == XUI_OK);
	PIXEL_CHECK(row_counts == 0 && cell_reads == 0);
	render(f);
	if (mode == INHERITED) {
		check_popup_font(large);
		PIXEL_CHECK(field_draws > 0 && field_font == large);
	} else if (mode == PINNED) {
		PIXEL_CHECK(popup_draws == 0 && field_draws == 0);
	} else {
		PIXEL_CHECK(!popup_draws || popup_font == f->font);
		PIXEL_CHECK(!field_draws || field_font == f->font);
	}
	printf("  render model reads: rows=%d cells=%d\n", row_counts, cell_reads);
	PIXEL_CHECK(row_counts <= 1 && cell_reads <= 2);
	PIXEL_CHECK(xuiTableGridGetEditingCell(grid, &row, &edited_column) == XUI_OK && row == 0 && edited_column == column);
	PIXEL_CHECK(xuiGetFocusWidget(f->context) == focus && (column ? xuiDatePickerIsOpen(editor) : xuiColorPickerIsOpen(editor)));
	same_rect(xuiWidgetGetWorldRect(editor), editor_rect);
	same_rect(xuiWidgetGetWorldRect(panel), panel_rect);
	PIXEL_CHECK(xuiTableGridGetCancelCount(grid) == cancels && config_reads == configs);
	PIXEL_CHECK(xuiTableGridGetCommitCount(grid) == 0 && xuiTableGridGetChangeCount(grid) == 0 && model_writes == 0 && changes == 0);
	row_counts = cell_reads = 0;
	render(f);
	PIXEL_CHECK(popup_draws == 0 && field_draws == 0 && row_counts == 0 && cell_reads == 0);
	PIXEL_CHECK(xuiTableGridEndEdit(grid, 0) == 1);
	if (mode == PINNED) PIXEL_CHECK(xuiTableGridSetFont(grid, NULL) == XUI_OK);
	if (mode == STYLED) PIXEL_CHECK(xuiWidgetSetInlineStyle(editor, NULL, 0) == XUI_OK);
	field_label = NULL;
}

static void check_draft(pixel_fixture_t* f, xui_widget grid, xui_font large, int column, const char* draft)
{
	xui_widget editor;
	const char* text;
	int start = 0, end = 0, row = -1, edited_column = -1;
	int cancels = xuiTableGridGetCancelCount(grid);
	int configs;

	printf("active draft: %s\n", draft);
	PIXEL_CHECK(xuiSetDefaultFont(f->context, f->font) == XUI_OK);
	PIXEL_CHECK(xuiTableGridBeginEdit(grid, 0, column) == 1);
	editor = xuiGetFocusWidget(f->context);
	if (!editor) { PIXEL_CHECK(editor != NULL); return; }
	configs = config_reads;
	draft_text = draft;
	draft_font = NULL;
	PIXEL_CHECK(xuiEditSetText(editor, draft) == XUI_OK && xuiEditSetSelection(editor, 1, 2) == XUI_OK);
	render(f);
	PIXEL_CHECK(draft_font == f->font);
	draft_font = NULL;
	PIXEL_CHECK(xuiSetDefaultFont(f->context, large) == XUI_OK);
	render(f);
	PIXEL_CHECK(draft_font == large);
	text = xuiEditGetText(editor);
	PIXEL_CHECK(xuiGetFocusWidget(f->context) == editor && text && strcmp(text, draft) == 0);
	PIXEL_CHECK(xuiEditGetSelection(editor, &start, &end) == XUI_OK && start == 1 && end == 2);
	PIXEL_CHECK(xuiTableGridGetEditingCell(grid, &row, &edited_column) == XUI_OK && row == 0 && edited_column == column);
	PIXEL_CHECK(xuiTableGridGetCancelCount(grid) == cancels && config_reads == configs);
	PIXEL_CHECK(xuiTableGridGetCommitCount(grid) == 0 && model_writes == 0 && changes == 0);
	PIXEL_CHECK(xuiTableGridEndEdit(grid, 0) == 1);
	draft_text = NULL;
}

static void check_combo(pixel_fixture_t* f, xui_widget grid, xui_font large)
{
	xui_widget combo = find_child(grid, xuiComboBoxGetType(f->context));
	xui_widget focus;
	int selected, configs;

	puts("active ComboBox");
	if (!combo) { PIXEL_CHECK(combo != NULL); return; }
	popup_label = "Vector";
	PIXEL_CHECK(xuiSetDefaultFont(f->context, f->font) == XUI_OK);
	PIXEL_CHECK(xuiTableGridBeginEdit(grid, 0, 3) == 1);
	render(f);
	PIXEL_CHECK(xuiComboBoxOpen(combo) == XUI_OK);
	render(f);
	check_popup_font(f->font);
	selected = xuiComboBoxGetSelected(combo);
	focus = xuiGetFocusWidget(f->context);
	configs = config_reads;
	PIXEL_CHECK(xuiSetDefaultFont(f->context, large) == XUI_OK);
	render(f);
	check_popup_font(large);
	PIXEL_CHECK(xuiComboBoxIsOpen(combo) && xuiComboBoxGetSelected(combo) == selected && xuiTableGridIsEditing(grid));
	PIXEL_CHECK(xuiGetFocusWidget(f->context) == focus && config_reads == configs && model_writes == 0 && changes == 0);
	PIXEL_CHECK(xuiTableGridEndEdit(grid, 0) == 1);
	popup_label = NULL;
}

static void check_cascader(pixel_fixture_t* f, xui_font large)
{
	const xui_style_property_t named = {.iSize = sizeof(named), .sName = "font.name",
		.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_STRING, .sText = "picker-small"}};
	const xui_cascader_item_t item = {"Cascader option", 1, -1, 0, NULL};
	const xui_cascader_desc_t desc = {.iSize = sizeof(desc), .arrItems = &item, .iItemCount = 1};
	const xui_vec2_t limit = {240, 100};
	xui_vec2_t small = {0}, big = {0}, measured = {0};
	xui_widget w = NULL;
	PIXEL_CHECK(xuiCascaderCreate(f->context, &w, &desc) == XUI_OK);
	PIXEL_CHECK(xuiWidgetAddChild(f->root, w) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetRect(w, (xui_rect_t){24, 20, 190, 40}) == XUI_OK);
	PIXEL_CHECK(xuiSetDefaultFont(f->context, f->font) == XUI_OK);
	render(f);
	popup_label = item.sText;
	PIXEL_CHECK(xuiCascaderOpen(w) == XUI_OK);
	render(f);
	check_popup_font(f->font);
	PIXEL_CHECK(xuiWidgetMeasureContent(w, limit, &small) == XUI_OK);
	PIXEL_CHECK(xuiCascaderSetFont(w, large) == XUI_OK);
	render(f);
	check_popup_font(large);
	PIXEL_CHECK(xuiWidgetMeasureContent(w, limit, &big) == XUI_OK && big.fY > small.fY);
	PIXEL_CHECK(xuiWidgetSetInlineStyle(w, &named, 1) == XUI_OK);
	render(f);
	check_popup_font(f->font);
	PIXEL_CHECK(xuiWidgetMeasureContent(w, limit, &measured) == XUI_OK && measured.fY == small.fY);
	PIXEL_CHECK(xuiWidgetSetInlineStyle(w, NULL, 0) == XUI_OK);
	render(f);
	check_popup_font(large);
	PIXEL_CHECK(xuiWidgetMeasureContent(w, limit, &measured) == XUI_OK && measured.fY == big.fY);
	popup_label = NULL;
	PIXEL_CHECK(xuiWidgetDestroyChecked(w) == XUI_OK);
}

static void check_standalone_picker(pixel_fixture_t* f, xui_font large, int date)
{
	xui_widget picker = NULL;
	int status = date ? xuiDatePickerCreate(f->context, &picker, NULL) :
		xuiColorPickerCreate(f->context, &picker, NULL);
	PIXEL_CHECK(status == XUI_OK);
	if (status != XUI_OK) return;
	PIXEL_CHECK(xuiWidgetAddChild(f->root, picker) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetRect(picker, (xui_rect_t){24, 20, 180, 40}) == XUI_OK);
	PIXEL_CHECK(xuiSetDefaultFont(f->context, f->font) == XUI_OK);
	render(f);
	popup_label = date ? "Today" : "Old";
	PIXEL_CHECK((date ? xuiDatePickerOpen(picker) : xuiColorPickerOpen(picker)) == XUI_OK);
	render(f);
	check_popup_font(f->font);
	PIXEL_CHECK(xuiSetDefaultFont(f->context, large) == XUI_OK);
	render(f);
	check_popup_font(large);
	render(f);
	PIXEL_CHECK(popup_draws == 0);
	popup_label = NULL;
	PIXEL_CHECK(xuiWidgetDestroyChecked(picker) == XUI_OK);
}

int main(void)
{
	const xui_table_view_column_t columns[] = {
		{.sTitle = "Color", .fWidth = 160, .iType = XUI_TABLE_CELL_TYPE_COLOR},
		{.sTitle = "Date", .fWidth = 160, .iType = XUI_TABLE_CELL_TYPE_DATE}
	};
	const xui_table_grid_desc_t desc = {.iSize = sizeof(desc), .arrColumns = columns,
		.iColumnCount = 2, .fDefaultRowHeight = 42, .fHeaderHeight = 26, .onCount = count_rows,
		.onCell = read_cell, .onSet = write_cell, .onChange = change_cell, .onEditorConfig = read_config};
	const xui_table_view_column_t draft_columns[] = {
		{.sTitle = "Text", .fWidth = 110, .iType = XUI_TABLE_CELL_TYPE_TEXT},
		{.sTitle = "Number", .fWidth = 110, .iType = XUI_TABLE_CELL_TYPE_FLOAT},
		{.sTitle = "Notes", .fWidth = 110, .iType = XUI_TABLE_CELL_TYPE_TEXTAREA},
		{.sTitle = "Kind", .fWidth = 110, .iType = XUI_TABLE_CELL_TYPE_ENUM}
	};
	const xui_table_grid_desc_t draft_desc = {.iSize = sizeof(draft_desc), .arrColumns = draft_columns,
		.iColumnCount = 4, .iRowCount = 1, .fDefaultRowHeight = 42, .fHeaderHeight = 26,
		.onSet = write_cell, .onChange = change_cell, .onEditorConfig = read_config};
	const xui_context_desc_t context = {.iSize = sizeof(context), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	pixel_fixture_t f = {0};
	xui_widget grid = NULL;
	xui_font large = NULL;
	xui_test_hooks proxy = &f.proxy.hooks;

	xuiTestRecorderInit(&f.proxy);
	xuiTestRecorderEnableRetainedText(&f.proxy);
	base_draw = proxy->drawText;
	base_shape = proxy->textShape;
	proxy->drawText = track_text;
	proxy->textShape = track_shape;
	if (xuiTestCreate(proxy, &context, &f.context) == XUI_OK &&
		xuiInputViewport(f.context, 640, 480) == XUI_OK &&
		proxy->fontLoadMemory(proxy, &f.font, "small", 5, 16, XUI_FONT_FORMAT_TTF) == XUI_OK &&
		proxy->fontLoadMemory(proxy, &large, "large", 5, 29, XUI_FONT_FORMAT_TTF) == XUI_OK &&
		xuiSetDefaultFont(f.context, f.font) == XUI_OK &&
		xuiRegisterFont(f.context, "picker-small", f.font) == XUI_OK &&
		xuiTestSurfaceCreate(&f.proxy, &f.target, 640, 480, XUI_SURFACE_USAGE_TARGET) == XUI_OK &&
		xuiWidgetCreate(f.context, &f.root) == XUI_OK && xuiSetRootWidget(f.context, f.root) == XUI_OK &&
		xuiWidgetSetLayoutType(f.root, XUI_LAYOUT_MANUAL) == XUI_OK &&
		xuiTableGridCreate(f.context, &grid, &desc) == XUI_OK &&
		xuiWidgetAddChild(f.root, grid) == XUI_OK &&
		xuiWidgetSetRect(grid, (xui_rect_t){20, 20, 370, 300}) == XUI_OK) {
		render(&f);
		check_picker(&f, grid, large, 0, INHERITED);
		check_picker(&f, grid, large, 1, INHERITED);
		check_picker(&f, grid, large, 0, PINNED);
		check_picker(&f, grid, large, 1, STYLED);
		popup_label = NULL;
		if (xuiWidgetSetVisible(grid, 0) == XUI_OK &&
			xuiTableGridCreate(f.context, &grid, &draft_desc) == XUI_OK &&
			xuiWidgetAddChild(f.root, grid) == XUI_OK &&
			xuiWidgetSetRect(grid, (xui_rect_t){20, 20, 490, 300}) == XUI_OK) {
			render(&f);
			check_draft(&f, grid, large, 0, "Input draft");
			check_draft(&f, grid, large, 1, "23.");
			check_draft(&f, grid, large, 2, "Notes draft");
			check_combo(&f, grid, large);
			PIXEL_CHECK(xuiWidgetSetVisible(grid, 0) == XUI_OK);
			check_standalone_picker(&f, large, 0);
			check_standalone_picker(&f, large, 1);
			check_cascader(&f, large);
		} else {
			PIXEL_CHECK(0 && "draft fixture initialization");
		}
	} else {
		PIXEL_CHECK(0 && "fixture initialization");
	}
	pixel_cleanup(&f);
	if (large) proxy->fontDestroy(proxy, large);
	return pixel_result("picker_grid_default_font");
}
