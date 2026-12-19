#define XRT_MODULE_ALL
#include "extlibs/xrt/xrt.h"
#include "xui_test_recorder.h"

#include <stdio.h>
#include <string.h>

static const char text[] = "abcdefghijklmnop\nsecond line\nthird line";
static const char placeholder[] = "TextEdit placeholder";
static const char command[] = "TextEdit context command";
static const uint32_t selection_color = XUI_COLOR_RGBA(37, 100, 181, 255);
static const uint32_t caret_color = XUI_COLOR_RGBA(101, 39, 127, 255);
static const char *phase;
static int failures;

#define CHECK(expr) do { if (!(expr)) { \
	fprintf(stderr, "%s:%d: %s\n", phase, __LINE__, #expr); ++failures; \
} } while (0)
#define REQUIRE(expr) do { if (!(expr)) { CHECK(0 && #expr); goto done; } } while (0)

static xui_draw_text_proc base_text;
static xui_draw_text_shape_range_proc base_shape;
static xui_draw_rect_fill_proc base_fill;
static struct {
	xui_font placeholder, gutter, menu;
	float glyph_height, line_height;
	xui_rect_t selection, caret;
} seen;

static int track_text(xui_test_hooks group, xui_draw_context draw, const xui_text_item_t *item,
	xui_rect_t rect, uint32_t color, uint32_t flags)
{
	int size = item->iTextSize < 0 ? (int)strlen(item->sText) : item->iTextSize;
	if (size == sizeof(placeholder) - 1 && memcmp(item->sText, placeholder, size) == 0)
		seen.placeholder = item->pFont;
	if (size == 1 && item->sText[0] == '1') seen.gutter = item->pFont;
	if (size == sizeof(command) - 1 && memcmp(item->sText, command, size) == 0)
		seen.menu = item->pFont;
	return base_text(group, draw, item, rect, color, flags);
}

static int track_shape(xui_test_hooks group, xui_draw_context draw, const xui_text_shape_t *shape,
	int start, int end, xui_rect_t rect, uint32_t color, uint32_t flags)
{
	seen.glyph_height = shape->fHeight;
	seen.line_height = rect.fH;
	return base_shape(group, draw, shape, start, end, rect, color, flags);
}

static int track_fill(xui_test_hooks group, xui_draw_context draw, xui_rect_t rect, uint32_t color)
{
	if (color == selection_color) seen.selection = rect;
	if (color == caret_color) seen.caret = rect;
	return base_fill(group, draw, rect, color);
}

static int prepare(xui_context context)
{
	memset(&seen, 0, sizeof(seen));
	return xuiLayout(context) == XUI_OK && xuiRenderPrepare(context) == XUI_OK;
}

static int click(xui_context context, xui_widget edit, int x, int y)
{
	xui_rect_t world = xuiWidgetGetWorldRect(edit), viewport = xuiTextEditGetTextRect(edit);
	x += (int)(world.fX + viewport.fX);
	y += (int)(world.fY + viewport.fY);
	return xuiInputPointerDown(context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(context) == XUI_OK &&
		xuiInputPointerUp(context, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiDispatchPendingEvents(context) == XUI_OK;
}

static void audit(void)
{
	const xui_context_desc_t context_desc = {.iSize = sizeof(context_desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_text_edit_desc_t text_desc = {.iSize = sizeof(text_desc), .sText = text, .bLineNumbers = 1,
		.fLineNumberWidth = 30, .iSelectionColor = selection_color, .iCursorColor = caret_color};
	const xui_text_edit_desc_t empty_desc = {.iSize = sizeof(empty_desc), .sPlaceholder = placeholder};
	const xui_style_property_t gap_style = {.iSize = sizeof(gap_style), .sName = "textedit.line_gap",
		.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_FLOAT, .fFloat = 26}};
	const xui_style_property_t font_style = {.iSize = sizeof(font_style), .sName = "font.name",
		.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_STRING, .sText = "audit-large"}};
	xui_test_recorder_t backend;
	xui_test_hooks group = &backend.hooks;
	xui_context context = NULL;
	xui_font small = NULL, large = NULL;
	xui_widget root, edit, empty, menu;
	xui_theme_t theme;
	xui_rect_t viewport_small, caret_small, caret_large;
	xui_scroll_model_t model;
	float selection_small, content_w, content_h, menu_w;
	int start, end, hit_small;

	phase = "Create TextEdit with a default and one without";
	xuiTestRecorderInit(&backend);
	xuiTestRecorderEnableFrameClock(&backend, 0);
	xuiTestRecorderEnableRetainedText(&backend);
	base_text = group->drawText;
	base_shape = group->drawTextShapeRange;
	base_fill = group->drawRectFill;
	group->drawText = track_text;
	group->drawTextShapeRange = track_shape;
	group->drawRectFill = track_fill;
	REQUIRE(xuiCreateEx(&context_desc, &context) == XUI_OK && xuiTestRecord(context, group) == XUI_OK);
	REQUIRE(group->fontLoadMemory(group, &small, "a", 1, 12, XUI_FONT_FORMAT_TTF) == XUI_OK &&
		group->fontLoadMemory(group, &large, "b", 1, 36, XUI_FONT_FORMAT_TTF) == XUI_OK);
	REQUIRE(xuiTextEditCreate(context, &empty, &empty_desc) == XUI_OK && xuiTextEditGetFont(empty) == NULL);
	REQUIRE(xuiSetDefaultFont(context, small) == XUI_OK && xuiTextEditCreate(context, &edit, &text_desc) == XUI_OK);
	REQUIRE(xuiSetViewportSize(context, 640, 360) == XUI_OK &&
		xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK &&
		xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK &&
		xuiWidgetAddChild(root, edit) == XUI_OK && xuiWidgetAddChild(root, empty) == XUI_OK &&
		xuiWidgetSetRect(edit, (xui_rect_t){10, 10, 210, 110}) == XUI_OK &&
		xuiWidgetSetRect(empty, (xui_rect_t){10, 130, 320, 60}) == XUI_OK &&
		xuiSetFocusWidget(context, edit) == XUI_OK && xuiTextEditSetSelection(edit, 1, 4) == XUI_OK && prepare(context));
	CHECK(xuiTextEditGetFont(empty) == small && xuiTextEditGetFont(edit) == small);
	CHECK(seen.placeholder == small && seen.gutter == small && seen.glyph_height == 12 && seen.line_height == 14);
	selection_small = seen.selection.fW;
	viewport_small = xuiTextEditGetTextRect(edit);
	caret_small = xuiTextEditGetCursorRect(edit);
	CHECK(selection_small > 0 && caret_small.fH == 10);
	REQUIRE(click(context, edit, 32, 5) && xuiTextEditGetSelection(edit, &hit_small, &end) == XUI_OK);
	REQUIRE(xuiTextEditSetSelection(edit, 1, 4) == XUI_OK);

	phase = "Theme changes active glyph, caret, selection, viewport and hit geometry";
	REQUIRE(xuiGetTheme(context, &theme) == XUI_OK);
	theme.pFont = large;
	REQUIRE(xuiSetTheme(context, &theme) == XUI_OK && prepare(context));
	CHECK(xuiTextEditGetFont(edit) == large && xuiTextEditGetFont(empty) == large);
	CHECK(seen.placeholder == large && seen.gutter == large && seen.glyph_height == 36 && seen.line_height == 38);
	caret_large = xuiTextEditGetCursorRect(edit);
	CHECK(caret_large.fX > caret_small.fX && caret_large.fH == 34 && seen.selection.fW > selection_small);
	CHECK(xuiTextEditGetSelection(edit, &start, &end) == XUI_OK && start == 1 && end == 4);
	CHECK(strcmp(xuiTextEditGetText(edit), text) == 0);
	CHECK(xuiTextEditGetTextRect(edit).fW < viewport_small.fW && xuiTextEditGetTextRect(edit).fH < viewport_small.fH);
	CHECK(xuiWidgetGetVisible(xuiTextEditGetHScrollBarWidget(edit)) && xuiWidgetGetVisible(xuiTextEditGetVScrollBarWidget(edit)));
	REQUIRE(xuiTextEditGetScrollSnapshot(edit, &model) == XUI_OK &&
		xuiScrollModelGetContentSize(&model, &content_w, &content_h) == XUI_OK);
	CHECK(content_w > viewport_small.fW && content_h == 114);
	REQUIRE(click(context, edit, 32, 11) && xuiTextEditGetSelection(edit, &start, &end) == XUI_OK && prepare(context));
	CHECK(start == end && start > 0 && start < hit_small);
	CHECK(seen.caret.fX == xuiTextEditGetCursorRect(edit).fX && seen.caret.fH == 34);

	phase = "Equal-to-current override pins TextEdit and its owned Menu";
	menu = xuiTextEditGetMenuWidget(edit);
	REQUIRE(menu && xuiTextEditSetFont(edit, large) == XUI_OK && xuiSetDefaultFont(context, small) == XUI_OK && prepare(context));
	CHECK(xuiTextEditGetFont(edit) == large && xuiMenuGetFont(menu) == large && seen.placeholder == small);
	CHECK(xuiTextEditGetCursorRect(edit).fH == 34);

	phase = "Reset resumes live inheritance, including an already open Menu";
	REQUIRE(xuiTextEditSetFont(edit, NULL) == XUI_OK && prepare(context));
	CHECK(xuiTextEditGetFont(edit) == small && !xuiWidgetGetVisible(xuiTextEditGetHScrollBarWidget(edit)) &&
		!xuiWidgetGetVisible(xuiTextEditGetVScrollBarWidget(edit)));
	REQUIRE(xuiTextEditSetMenuTitle(edit, XUI_INPUT_MENU_SELECT_ALL, command) == XUI_OK &&
		xuiTextEditOpenMenu(edit, 230, 30) == XUI_OK && prepare(context));
	CHECK(seen.menu == small && xuiMenuGetFont(menu) == small);
	menu_w = xuiMenuGetItemRect(menu, 8).fW;
	REQUIRE(xuiSetDefaultFont(context, large) == XUI_OK && prepare(context));
	CHECK(seen.menu == large && xuiMenuGetFont(menu) == large && xuiMenuGetItemRect(menu, 8).fW > menu_w);
	REQUIRE(xuiMenuClose(menu) == XUI_OK && xuiSetDefaultFont(context, small) == XUI_OK && prepare(context));

	phase = "Resolved line gap updates warmed geometry without a font change";
	REQUIRE(xuiTextEditSetFont(edit, small) == XUI_OK && xuiWidgetSetInlineStyle(edit, &gap_style, 1) == XUI_OK && prepare(context));
	CHECK(seen.glyph_height == 12 && seen.line_height == 38 && xuiTextEditGetCursorRect(edit).fH == 34);
	CHECK(!xuiWidgetGetVisible(xuiTextEditGetHScrollBarWidget(edit)) && xuiWidgetGetVisible(xuiTextEditGetVScrollBarWidget(edit)));
	REQUIRE(click(context, edit, 5, 26) && xuiTextEditGetSelection(edit, &start, &end) == XUI_OK);
	CHECK(start == end && start < 16);
	REQUIRE(xuiWidgetSetInlineStyle(edit, NULL, 0) == XUI_OK && prepare(context));
	CHECK(seen.line_height == 14 && xuiTextEditGetCursorRect(edit).fH == 10);
	REQUIRE(click(context, edit, 5, 20) && xuiTextEditGetSelection(edit, &start, &end) == XUI_OK);
	CHECK(start == end && start >= 17);

	phase = "Named style still overrides the pinned base font until removed";
	REQUIRE(xuiRegisterFont(context, "audit-large", large) == XUI_OK &&
		xuiWidgetSetInlineStyle(edit, &font_style, 1) == XUI_OK && prepare(context));
	CHECK(xuiTextEditGetFont(edit) == small && seen.glyph_height == 36 && seen.gutter == large &&
		xuiTextEditGetCursorRect(edit).fH == 34);
	REQUIRE(xuiWidgetSetInlineStyle(edit, NULL, 0) == XUI_OK && prepare(context));
	CHECK(seen.glyph_height == 12 && seen.gutter == small && xuiTextEditGetCursorRect(edit).fH == 10);
done:
	if (context) xuiDestroy(context);
	if (large) group->fontDestroy(group, large);
	if (small) group->fontDestroy(group, small);
}

typedef struct {
	xui_widget edit;
	xui_font observed;
	int drops, status;
} font_probe;

static bool owner_hold(const void *raw) { ++*(size_t *)raw; return true; }
static bool owner_drop(const void *raw) { --*(size_t *)raw; return true; }
static bool owner_count(const void *raw, size_t *count) { *count = *(const size_t *)raw; return *count != 0; }
static bool owner_trace(const void *raw, xrtownershipvisitor visit, void *user)
{
	(void)raw; (void)visit; (void)user;
	return true;
}

static int font_drop(xui_resource_group group, void *payload)
{
	font_probe *probe = *(font_probe **)payload;
	(void)group;
	++probe->drops;
	if (probe->edit) probe->observed = xuiTextEditGetFont(probe->edit);
	return probe->status;
}

static xui_font make_font(xui_resource_group group, font_probe *probe)
{
	xui_font font = NULL;
	void *payload = NULL;
	if (xuiFontCreateOwned(group, sizeof(probe), font_drop, &font, &payload) == XUI_OK)
		*(font_probe **)payload = probe;
	return font;
}

static void owned_fonts(void)
{
	const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xrtownershipops ops = {owner_count, owner_trace};
	size_t refs = 1;
	const xui_callback_owner_t owner = {{&refs, &ops}, owner_hold, owner_drop};
	xui_test_recorder_t backend;
	xui_resource_group group = NULL;
	xui_context context = NULL;
	xui_widget edit, menu;
	xui_font first = NULL, second = NULL, retiring = NULL;
	font_probe first_probe = {0}, second_probe = {0}, retiring_probe = {0};

	phase = "Unpainted inheritors do not own the old Context default";
	xuiTestRecorderInit(&backend);
	REQUIRE(xuiTestGroupCreate(&backend.hooks, &owner, &group) == XUI_OK &&
		xuiTestGroupContext(group, &desc, &context) == XUI_OK);
	REQUIRE((first = make_font(group, &first_probe)) && (second = make_font(group, &second_probe)) &&
		(retiring = make_font(group, &retiring_probe)));
	REQUIRE(xuiSetDefaultFont(context, first) == XUI_OK && xuiTextEditCreate(context, &edit, NULL) == XUI_OK);
	REQUIRE(xuiFontReleaseChecked(first) == XUI_OK);
	first = NULL;
	REQUIRE(xuiSetDefaultFont(context, second) == XUI_OK);
	CHECK(first_probe.drops == 1 && xuiTextEditGetFont(edit) == second);

	phase = "Old Menu font finalizer sees the newly published TextEdit font";
	menu = xuiTextEditGetMenuWidget(edit);
	REQUIRE(menu && xuiMenuSetFont(menu, retiring) == XUI_OK && xuiFontReleaseChecked(retiring) == XUI_OK);
	retiring = NULL;
	retiring_probe.edit = edit;
	retiring_probe.status = XUI_ERROR_BACKEND_FAILED;
	CHECK(xuiTextEditSetFont(edit, second) == XUI_ERROR_BACKEND_FAILED);
	CHECK(retiring_probe.drops == 1 && retiring_probe.observed == second);
	CHECK(xuiTextEditGetFont(edit) == second && xuiMenuGetFont(menu) == second);
	REQUIRE(xuiSetDefaultFont(context, NULL) == XUI_OK && xuiTextEditGetFont(edit) == second);
	REQUIRE(xuiTextEditSetFont(edit, NULL) == XUI_OK);
	CHECK(xuiTextEditGetFont(edit) == NULL && xuiMenuGetFont(menu) == NULL);
done:
	retiring_probe.status = XUI_OK;
	retiring_probe.edit = NULL;
	if (context) CHECK(xuiDestroyChecked(context) == XUI_OK);
	if (first) CHECK(xuiFontReleaseChecked(first) == XUI_OK);
	if (second) CHECK(xuiFontReleaseChecked(second) == XUI_OK && second_probe.drops == 1);
	if (retiring) CHECK(xuiFontReleaseChecked(retiring) == XUI_OK);
	if (group) CHECK(xuiInternalGroupReleaseChecked(group) == XUI_OK);
	CHECK(refs == 1);
}

int main(void)
{
	audit();
	owned_fonts();
	printf("TextEdit live default font and geometry: %d failures\n", failures);
	return failures != 0;
}
