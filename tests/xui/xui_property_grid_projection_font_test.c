#include "xui_control_pixel_test.h"

static const char* const labels[] = {"Before", "After", "First name", "Second name",
	"Enum name", "Enum two", "Enum one", "Focused description", "committed"};
static struct { xui_font font; int count; } draws[sizeof(labels) / sizeof(labels[0])];
static xui_draw_text_proc base_draw;

#define REQUIRE(expr) do { \
	++g_checks; \
	if (!(expr)) { printf("line %d: %s\n", __LINE__, #expr); ++g_failures; return; } \
} while (0)

static int track_text(xui_test_hooks group, xui_draw_context draw, const xui_text_item_t* item,
	xui_rect_t rect, uint32_t color, uint32_t flags)
{
	if (item->sText) {
		size_t length = item->iTextSize < 0 ? strlen(item->sText) : (size_t)item->iTextSize;
		for (size_t i = 0; i < sizeof(labels) / sizeof(labels[0]); ++i) {
			if (strlen(labels[i]) == length && memcmp(item->sText, labels[i], length) == 0) {
				draws[i].font = item->pFont;
				++draws[i].count;
			}
		}
	}
	return base_draw(group, draw, item, rect, color, flags);
}

static void render(pixel_fixture_t* f)
{
	memset(draws, 0, sizeof(draws));
	PIXEL_CHECK(xuiRender(f->context, f->target, NULL, 0) == XUI_OK);
}

static void check_draw(int index, xui_font font)
{
	if (font) PIXEL_CHECK(draws[index].count > 0 && draws[index].font == font);
	else PIXEL_CHECK(draws[index].count == 0);
}

static void check_font(pixel_fixture_t* f, xui_font font)
{
	render(f);
	printf("  category=%d name=%d enum=%d description=%d\n",
		draws[0].count, draws[2].count, draws[5].count, draws[7].count);
	for (int i = 0; i <= 5; ++i) check_draw(i, font);
	check_draw(6, NULL);
	check_draw(7, font);
	render(f);
	for (int i = 0; i <= 7; ++i) check_draw(i, NULL);
}

static int add_property(xui_widget grid, int category, const char* id, const char* name,
	const char* value, const char* description, int type)
{
	const xui_property_desc_t desc = {.sId = id, .sName = name, .sValue = value,
		.sDescription = description, .iType = type};
	return xuiPropertyGridAddProperty(grid, category, &desc);
}

static int key(pixel_fixture_t* f, int code)
{
	int status = xuiInputKeyDown(f->context, code, 0);
	if (status == XUI_OK) status = xuiInputKeyUp(f->context, code, 0);
	return status == XUI_OK ? xuiDispatchPendingEvents(f->context) : status;
}

static void check_selection(xui_widget grid, xui_widget view, int property, int row)
{
	int selected = -1, column = -1;
	PIXEL_CHECK(xuiPropertyGridGetSelected(grid) == property);
	PIXEL_CHECK(xuiPropertyGridGetVisibleProperty(grid, row) == property);
	PIXEL_CHECK(xuiTableViewGetSelectedCell(view, &selected, &column) == XUI_OK);
	printf("  expected row=%d; selected=(%d,%d)\n", row, selected, column);
	PIXEL_CHECK(selected == row && column == 1);
}

static void test_grid(pixel_fixture_t* f, xui_font large)
{
	xui_widget grid = NULL;
	const xui_property_grid_desc_t desc = {.iSize = sizeof(desc), .iEditMode = XUI_TABLE_GRID_EDIT_DISPLAY,
		.iDescriptionMode = XUI_PROPERTY_GRID_DESCRIPTION_PANEL, .fDescriptionPanelHeight = 40};
	REQUIRE(xuiPropertyGridCreate(f->context, &grid, &desc) == XUI_OK && grid);
	REQUIRE(xuiWidgetSetRect(grid, (xui_rect_t){20, 20, 360, 240}) == XUI_OK);
	REQUIRE(xuiWidgetAddChild(f->root, grid) == XUI_OK);
	int before = xuiPropertyGridAddCategory(grid, "before", "Before", 1);
	int after = xuiPropertyGridAddCategory(grid, "after", "After", 1);
	int first = add_property(grid, before, "first", "First name", "first value", NULL, XUI_TABLE_CELL_TYPE_TEXT);
	int second = add_property(grid, after, "second", "Second name", "second value", "Focused description", XUI_TABLE_CELL_TYPE_TEXT);
	int enum_property = add_property(grid, after, "enum", "Enum name", "2", NULL, XUI_TABLE_CELL_TYPE_ENUM);
	static const xui_combobox_item_t items[] = {{.iValue = 1, .sText = "Enum one"}, {.iValue = 2, .sText = "Enum two"}};
	const xui_table_grid_editor_config_t config = {.arrEnumItemData = items, .iEnumItemCount = 2, .bEnumUseValue = 1};
	REQUIRE(first == 0 && second == 1 && enum_property == 2);
	REQUIRE(xuiPropertyGridSetEditorConfig(grid, enum_property, &config) == XUI_OK);
	REQUIRE(xuiPropertyGridSetSelected(grid, second) == XUI_OK);
	xui_widget view = xuiPropertyGridGetTableView(grid);
	REQUIRE(view);

	puts("cold with no default");
	check_font(f, NULL);
	puts("late default and warm replacement");
	PIXEL_CHECK(xuiSetDefaultFont(f->context, f->font) == XUI_OK);
	check_font(f, f->font);
	PIXEL_CHECK(xuiSetDefaultFont(f->context, large) == XUI_OK);
	check_font(f, large);
	puts("explicit runtime font and return to inheritance");
	PIXEL_CHECK(xuiPropertyGridSetFont(grid, f->font) == XUI_OK);
	PIXEL_CHECK(xuiPropertyGridGetFont(grid) == f->font);
	check_font(f, f->font);
	PIXEL_CHECK(xuiSetDefaultFont(f->context, NULL) == XUI_OK);
	render(f);
	for (int i = 0; i <= 7; ++i) check_draw(i, NULL);
	PIXEL_CHECK(xuiSetDefaultFont(f->context, large) == XUI_OK);
	PIXEL_CHECK(xuiPropertyGridSetFont(grid, NULL) == XUI_OK);
	PIXEL_CHECK(xuiPropertyGridGetFont(grid) == NULL);
	check_font(f, large);
	PIXEL_CHECK(xuiSetDefaultFont(f->context, NULL) == XUI_OK);
	check_font(f, NULL);
	PIXEL_CHECK(xuiSetDefaultFont(f->context, large) == XUI_OK);

	puts("model value updates repaint translated enum");
	PIXEL_CHECK(xuiPropertyGridSetValue(grid, enum_property, "1") == XUI_OK);
	render(f);
	check_draw(5, NULL);
	check_draw(6, large);
	PIXEL_CHECK(xuiPropertyGridSetValue(grid, enum_property, "2") == XUI_OK);

	puts("selection across category projection, then keyboard commit");
	REQUIRE(xuiSetFocusWidget(f->context, view) == XUI_OK);
	REQUIRE(xuiDispatchPendingEvents(f->context) == XUI_OK);
	check_selection(grid, view, second, 3);
	REQUIRE(xuiPropertyGridSetCategoryExpanded(grid, before, 0) == XUI_OK);
	REQUIRE(xuiLayout(f->context) == XUI_OK);
	check_selection(grid, view, second, 2);
	PIXEL_CHECK(xuiGetFocusWidget(f->context) == view);
	REQUIRE(key(f, XUI_KEY_ENTER) == XUI_OK);
	if (xuiPropertyGridIsEditing(grid)) {
		xui_widget editor = xuiGetFocusWidget(f->context);
		const char* text = xuiInputGetText(editor);
		PIXEL_CHECK(text && strcmp(text, "second value") == 0);
		if (text) {
			PIXEL_CHECK(xuiInputSetText(editor, "committed") == XUI_OK);
			render(f);
			check_draw(8, large);
			PIXEL_CHECK(xuiSetDefaultFont(f->context, f->font) == XUI_OK);
			render(f);
			check_draw(8, f->font);
			PIXEL_CHECK(xuiGetFocusWidget(f->context) == editor);
			PIXEL_CHECK(xuiSetDefaultFont(f->context, large) == XUI_OK);
		}
		PIXEL_CHECK(key(f, XUI_KEY_ENTER) == XUI_OK);
	} else PIXEL_CHECK(0 && "Enter opens the selected property's text editor");
	PIXEL_CHECK(!xuiPropertyGridIsEditing(grid));
	PIXEL_CHECK(xuiGetFocusWidget(f->context) == view);
	PIXEL_CHECK(strcmp(xuiPropertyGridGetValue(grid, second), "committed") == 0);
	PIXEL_CHECK(strcmp(xuiPropertyGridGetValue(grid, enum_property), "2") == 0);
	render(f);
	check_draw(8, large);

	REQUIRE(xuiPropertyGridSetCategoryExpanded(grid, before, 1) == XUI_OK);
	check_selection(grid, view, second, 3);
	REQUIRE(xuiPropertyGridSetPropertyFlags(grid, first, XUI_PROPERTY_FLAG_HIDDEN) == XUI_OK);
	check_selection(grid, view, second, 2);
	REQUIRE(xuiPropertyGridSetPropertyFlags(grid, first, 0) == XUI_OK);
	check_selection(grid, view, second, 3);
	REQUIRE(xuiPropertyGridSetCategoryExpanded(grid, after, 0) == XUI_OK);
	int row = 0, column = 0;
	PIXEL_CHECK(xuiTableViewGetSelectedCell(view, &row, &column) == XUI_OK && row == -1 && column == -1);
	REQUIRE(xuiPropertyGridSetCategoryExpanded(grid, after, 1) == XUI_OK);
	check_selection(grid, view, second, 3);

	puts("category keyboard anchor survives a preceding collapse");
	REQUIRE(xuiTableViewSetSelectedCell(view, 2, 0) == XUI_OK);
	REQUIRE(xuiPropertyGridSetCategoryExpanded(grid, before, 0) == XUI_OK);
	PIXEL_CHECK(xuiTableViewGetSelectedCell(view, &row, &column) == XUI_OK && row == 1 && column == 0);
	PIXEL_CHECK(key(f, XUI_KEY_LEFT) == XUI_OK && xuiPropertyGridGetCategoryExpanded(grid, after) == 0);
}

static bool proxy_hold(const void* user) { ++*(size_t*)user; return true; }
static bool proxy_drop(const void* user) { --*(size_t*)user; return true; }
static bool proxy_count(const void* user, size_t* count) { *count = *(const size_t*)user; return true; }
static bool proxy_trace(const void* user, xrtownershipvisitor visit, void* data) { return true; }
static int finalize_font(xui_resource_group group, void* data) { ++**(int**)data; return XUI_OK; }

static void check_owned_font(xui_test_hooks_t* source, const xui_context_desc_t* desc)
{
	static const xrtownershipops ops = {proxy_count, proxy_trace};
	size_t refs = 1;
	xui_callback_owner_t owner = {{&refs, &ops}, proxy_hold, proxy_drop};
	xui_context context = NULL;
	xui_resource_group group = NULL;
	xui_widget grid = NULL;
	xui_font font = NULL;
	void* payload = NULL;
	int finalized = 0;

	puts("explicit owned font lives until override is cleared");
	PIXEL_CHECK(xuiTestGroupCreate(source, &owner, &group) == XUI_OK && group);
	if (!group) return;
	PIXEL_CHECK(xuiTestGroupContext(group,desc,&context) == XUI_OK);
	if (!context) goto cleanup;
	PIXEL_CHECK(xuiPropertyGridCreate(context, &grid, NULL) == XUI_OK && grid);
	if (!grid) goto cleanup;
	PIXEL_CHECK(xuiFontCreateOwned(group, sizeof(int*), finalize_font, &font, &payload) == XUI_OK && font);
	if (!font) goto cleanup;
	*(int**)payload = &finalized;
	PIXEL_CHECK(xuiPropertyGridSetFont(grid, font) == XUI_OK);
	bool consumed = false;
	PIXEL_CHECK(xuiFontReleaseOwnerChecked(font, &consumed) == XUI_OK && consumed);
	if (consumed) font = NULL;
	PIXEL_CHECK(finalized == 0);
	PIXEL_CHECK(xuiPropertyGridSetFont(grid, NULL) == XUI_OK);
	PIXEL_CHECK(finalized == 1);
cleanup:
	if (context) PIXEL_CHECK(xuiDestroyChecked(context) == XUI_OK);
	if (font) PIXEL_CHECK(xuiFontReleaseChecked(font) == XUI_OK);
	PIXEL_CHECK(xuiInternalGroupReleaseChecked(group) == XUI_OK && refs == 1);
}

int main(void)
{
	pixel_fixture_t f = {0};
	xui_font large = NULL;
	const xui_context_desc_t context = {.iSize = sizeof(context), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xuiTestRecorderInit(&f.proxy);
	xui_test_hooks group = &f.proxy.hooks;
	base_draw = group->drawText;
	group->drawText = track_text;
	int ready = xuiCreateEx(&context, &f.context) == XUI_OK && xuiTestRecord(f.context, group) == XUI_OK &&
		xuiInputViewport(f.context, 640, 480) == XUI_OK &&
		group->fontLoadMemory(group, &f.font, "small", 5, 12, XUI_FONT_FORMAT_TTF) == XUI_OK &&
		group->fontLoadMemory(group, &large, "large", 5, 22, XUI_FONT_FORMAT_TTF) == XUI_OK &&
		xuiTestSurfaceCreate(&f.proxy, &f.target, 640, 480, XUI_SURFACE_USAGE_TARGET) == XUI_OK &&
		xuiWidgetCreate(f.context, &f.root) == XUI_OK &&
		xuiWidgetSetLayoutType(f.root, XUI_LAYOUT_MANUAL) == XUI_OK && xuiSetRootWidget(f.context, f.root) == XUI_OK;
	PIXEL_CHECK(ready);
	if (ready) test_grid(&f, large);
	pixel_cleanup(&f);
	if (large) group->fontDestroy(group, large);
	check_owned_font(group, &context);
	return pixel_result("property_grid_projection_font");
}
