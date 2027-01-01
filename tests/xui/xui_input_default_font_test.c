#define XRT_MODULE_ALL
#include "extlibs/xrt/xrt.h"
#include "xui_test_recorder.h"

#include <stdio.h>
#include <string.h>

static const char text[] = "shape me";
static const char placeholder[] = "input placeholder";
static const char decoration[] = "USD";
static const char command[] = "Audit input context command";
static const uint32_t selection_color = XUI_COLOR_RGBA(37, 100, 181, 255);
static const uint32_t caret_color = XUI_COLOR_RGBA(101, 39, 127, 255);
static const uint32_t menu_color = XUI_COLOR_RGBA(12, 87, 61, 255);
static const char *phase;
static int failures;

#define CHECK(expr) do { if (!(expr)) { \
	fprintf(stderr, "%s:%d: %s\n", phase, __LINE__, #expr); ++failures; \
} } while (0)
#define REQUIRE(expr) do { if (!(expr)) { CHECK(0 && #expr); goto done; } } while (0)

static xui_draw_text_proc base_draw_text;
static xui_text_shape_proc base_shape;
static xui_draw_text_shape_range_proc base_draw_shape;
static xui_draw_rect_fill_proc base_fill;
static struct {
	xui_font shaped, placeholder, decoration, menu;
	uint32_t menu_color;
	float shape_height;
	xui_rect_t selection, caret;
} seen;

static int track_text(xui_test_hooks group, xui_draw_context draw, const xui_text_item_t *item,
	xui_rect_t rect, uint32_t color, uint32_t flags)
{
	if (strcmp(item->sText, placeholder) == 0) seen.placeholder = item->pFont;
	if (strcmp(item->sText, decoration) == 0) seen.decoration = item->pFont;
	if (strcmp(item->sText, command) == 0) {
		seen.menu = item->pFont;
		seen.menu_color = color;
	}
	return base_draw_text(group, draw, item, rect, color, flags);
}

static int track_shape(xui_test_hooks group, const xui_text_item_t *item, xui_text_shape_t *shape)
{
	if (item->iTextSize == sizeof(text) - 1 && memcmp(item->sText, text, sizeof(text) - 1) == 0)
		seen.shaped = item->pFont;
	return base_shape(group, item, shape);
}

static int track_fill(xui_test_hooks group, xui_draw_context draw, xui_rect_t rect, uint32_t color)
{
	if (color == selection_color) seen.selection = rect;
	if (color == caret_color) seen.caret = rect;
	return base_fill(group, draw, rect, color);
}

static int track_draw_shape(xui_test_hooks group, xui_draw_context draw, const xui_text_shape_t *shape,
	int start, int end, xui_rect_t rect, uint32_t color, uint32_t flags)
{
	seen.shape_height = shape->fHeight;
	return base_draw_shape(group, draw, shape, start, end, rect, color, flags);
}

static int prepare(xui_context context, xui_test_recorder_t *backend)
{
	memset(&seen, 0, sizeof(seen));
	xuiTestRecorderResetTextCounters(backend);
	return xuiLayout(context) == XUI_OK && xuiRenderPrepare(context) == XUI_OK;
}

static void input_inheritance(bool late)
{
	const xui_context_desc_t context_desc = {.iSize = sizeof(context_desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_input_desc_t text_desc = {.iSize = sizeof(text_desc), .sText = text,
		.iSelectionColor = selection_color, .iCursorColor = caret_color};
	const xui_input_desc_t placeholder_desc = {.iSize = sizeof(placeholder_desc), .sPlaceholder = placeholder};
	const xui_input_decoration_desc_t decoration_desc = {.iSize = sizeof(decoration_desc),
		.iKind = XUI_INPUT_DECORATION_TEXT, .fPadding = 2, .sText = decoration};
	const xui_style_property_t menu_style = {.iSize = sizeof(menu_style), .sName = "menu.text.color",
		.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_COLOR, .iColor = menu_color}};
	xui_test_recorder_t backend;
	xui_test_hooks group = &backend.hooks;
	xui_context context = NULL;
	xui_font a = NULL, b = NULL;
	xui_widget root, input, empty, menu;
	xui_input_decoration badge;
	int start, end;
	float selection_a, caret_a, decoration_a;

	phase = late ? "Input created without a default" : "Input created with default A";
	xuiTestRecorderInit(&backend);
	xuiTestRecorderEnableFrameClock(&backend, 0);
	xuiTestRecorderEnableRetainedText(&backend);
	base_draw_text = group->drawText;
	base_shape = group->textShape;
	base_draw_shape = group->drawTextShapeRange;
	base_fill = group->drawRectFill;
	group->drawText = track_text;
	group->textShape = track_shape;
	group->drawTextShapeRange = track_draw_shape;
	group->drawRectFill = track_fill;
	REQUIRE(xuiCreateEx(&context_desc, &context) == XUI_OK && xuiTestRecord(context, group) == XUI_OK);
	REQUIRE(group->fontLoadMemory(group, &a, "a", 1, 12, XUI_FONT_FORMAT_TTF) == XUI_OK &&
		group->fontLoadMemory(group, &b, "b", 1, 36, XUI_FONT_FORMAT_TTF) == XUI_OK);
	REQUIRE(late || xuiSetDefaultFont(context, a) == XUI_OK);
	REQUIRE(xuiSetViewportSize(context, 640, 360) == XUI_OK &&
		xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK &&
		xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK);
	REQUIRE(xuiInputCreate(context, &input, &text_desc) == XUI_OK &&
		xuiInputCreate(context, &empty, &placeholder_desc) == XUI_OK &&
		xuiWidgetAddChild(root, input) == XUI_OK && xuiWidgetAddChild(root, empty) == XUI_OK &&
		xuiWidgetSetRect(input, (xui_rect_t){10, 10, 260, 55}) == XUI_OK &&
		xuiWidgetSetRect(empty, (xui_rect_t){10, 75, 260, 55}) == XUI_OK &&
		xuiInputDecorationAdd(empty, XUI_INPUT_DECORATION_SIDE_LEADING, &badge, &decoration_desc) == XUI_OK &&
		xuiSetFocusWidget(context, input) == XUI_OK &&
		xuiInputSetSelection(input, 1, 4) == XUI_OK && prepare(context, &backend));
	CHECK(xuiInputGetFont(input) == (late ? NULL : a));
	CHECK(seen.shape_height == (late ? 0 : 12) && seen.placeholder == (late ? NULL : a));
	CHECK(seen.decoration == (late ? NULL : a));
	selection_a = seen.selection.fW;
	caret_a = xuiInputGetCursorRect(input).fX;
	decoration_a = xuiInputDecorationGetRect(empty, badge).fW;

	phase = late ? "Input installs first default B" : "Input swaps default A to B";
	REQUIRE(xuiSetDefaultFont(context, b) == XUI_OK && prepare(context, &backend));
	CHECK(xuiInputGetFont(input) == b && xuiInputGetFont(empty) == b);
	CHECK(seen.shaped == b && seen.placeholder == b && seen.shape_height == 36);
	CHECK(seen.decoration == b && xuiInputDecorationGetRect(empty, badge).fW > decoration_a);
	CHECK(xuiInputGetSelection(input, &start, &end) == XUI_OK && start == 1 && end == 4 &&
		strcmp(xuiInputGetText(input), text) == 0);
	CHECK(seen.selection.fW > selection_a && xuiInputGetCursorRect(input).fX > caret_a);
	REQUIRE(xuiInputSetSelection(input, 4, 4) == XUI_OK && prepare(context, &backend));
	CHECK(seen.caret.fX > caret_a && seen.caret.fX == xuiInputGetCursorRect(input).fX);

	phase = "Reapplying default B does not redraw";
	REQUIRE(xuiSetDefaultFont(context, b) == XUI_OK && prepare(context, &backend));
	CHECK(!seen.shaped && !seen.placeholder && !seen.decoration && !seen.caret.fH &&
		xuiTestRecorderGetTextShapeRangeDrawCount(&backend) == 0);
	if (late) goto done;

	phase = "Named font lays out the badge and placeholder together";
	const xui_style_property_t named = {.iSize = sizeof(named), .sName = "font.name",
		.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_STRING, .sText = "small"}};
	REQUIRE(xuiRegisterFont(context, "small", a) == XUI_OK &&
		xuiWidgetSetInlineStyle(empty, &named, 1) == XUI_OK && prepare(context, &backend));
	xuiTestRecorderResetTextCounters(&backend);
	CHECK(seen.placeholder == a && seen.decoration == a && xuiInputDecorationGetRect(empty, badge).fW == decoration_a);
	CHECK(xuiTestRecorderGetTextMeasureCount(&backend) == 1);
	REQUIRE(xuiWidgetSetInlineStyle(empty, NULL, 0) == XUI_OK && prepare(context, &backend));
	CHECK(seen.placeholder == b && seen.decoration == b && xuiInputDecorationGetRect(empty, badge).fW > decoration_a);

	phase = "Explicit B pins an Input already displaying B";
	REQUIRE(xuiInputSetFont(input, b) == XUI_OK && prepare(context, &backend));
	CHECK(xuiTestRecorderGetTextShapeRangeDrawCount(&backend) == 0);
	REQUIRE(xuiSetDefaultFont(context, a) == XUI_OK && prepare(context, &backend));
	CHECK(xuiInputGetFont(input) == b && !seen.shaped && seen.placeholder == a);

	phase = "Input reset resumes live inheritance";
	REQUIRE(xuiInputSetFont(input, NULL) == XUI_OK && prepare(context, &backend));
	CHECK(xuiInputGetFont(input) == a && seen.shaped == a);
	REQUIRE(xuiSetDefaultFont(context, b) == XUI_OK && prepare(context, &backend));
	CHECK(xuiInputGetFont(input) == b && seen.shaped == b && seen.placeholder == b);

	phase = "Input context Menu inherits after reset and font replacement";
	menu = xuiInputGetMenuWidget(input);
	REQUIRE(menu && xuiWidgetSetInlineStyle(menu, &menu_style, 1) == XUI_OK &&
		xuiInputSetMenuTitle(input, XUI_INPUT_MENU_SELECT_ALL, command) == XUI_OK &&
		xuiInputOpenMenu(input, 20, 30) == XUI_OK && prepare(context, &backend));
	CHECK(xuiMenuGetFont(menu) == b && seen.menu == b && seen.menu_color == menu_color);
	float wide = xuiMenuGetItemRect(menu, 8).fW;
	REQUIRE(xuiSetDefaultFont(context, a) == XUI_OK && prepare(context, &backend));
	CHECK(xuiMenuGetFont(menu) == a && seen.menu == a && seen.menu_color == menu_color &&
		xuiMenuGetItemRect(menu, 8).fW < wide);
done:
	if (context) xuiDestroy(context);
	if (b) group->fontDestroy(group, b);
	if (a) group->fontDestroy(group, a);
}

typedef struct {
	xui_widget input;
	xui_font font, observed;
	xerror *error;
	int nested, status, calls;
} font_probe;

static bool owner_hold(const void *raw) { ++*(size_t *)raw; return true; }
static bool owner_drop(const void *raw) { --*(size_t *)raw; return true; }
static bool owner_count(const void *raw, size_t *count) { *count = *(const size_t *)raw; return *count != 0; }
static bool owner_trace(const void *raw, xrtownershipvisitor visit, void *user)
{
	(void)raw; (void)visit; (void)user;
	return true;
}

static int finalize_font(xui_resource_group group, void *payload)
{
	font_probe *probe = *(font_probe **)payload;
	(void)group;
	++probe->calls;
	if (probe->input) {
		probe->observed = xuiInputGetFont(probe->input);
		if (probe->font) probe->nested = xuiInputSetFont(probe->input, probe->font);
	}
	if (probe->error) xrtSetErrorTake(xrtErrorRef(probe->error));
	return probe->status;
}

static xui_font make_font(xui_resource_group group, font_probe *probe)
{
	xui_font font = NULL;
	void *payload = NULL;
	if (xuiFontCreateOwned(group, sizeof(probe), finalize_font, &font, &payload) == XUI_OK)
		*(font_probe **)payload = probe;
	return font;
}

static int no_metrics(xui_test_hooks group, xui_font font, xui_font_metrics_t *metrics)
{
	(void)group; (void)font; (void)metrics;
	return XUI_ERROR_UNSUPPORTED;
}

static int no_measure(xui_test_hooks group, const xui_text_item_t *item, xui_vec2_t *size)
{
	(void)group; (void)item; (void)size;
	return XUI_ERROR_UNSUPPORTED;
}

static void font_slot_failures(void)
{
	const xrtownershipops owner_ops = {owner_count, owner_trace};
	const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	size_t refs = 1;
	const xui_callback_owner_t owner = {{&refs, &owner_ops}, owner_hold, owner_drop};
	xui_test_recorder_t backend;
	xui_resource_group group = NULL, foreign_group = NULL;
	xui_test_recorder_t other;
	xuiTestRecorderInit(&other);
	xui_context context = NULL;
	xui_widget input, menu;
	xui_font a = NULL, b = NULL, busy = NULL, retiring = NULL, foreign = NULL;
	font_probe a_probe = {0}, b_probe = {0}, busy_probe = {0}, foreign_probe = {0};
	font_probe retiring_probe = {.status = XUI_ERROR_BACKEND_FAILED};

	phase = "Input rejects foreign font before publication";
	xuiTestRecorderInit(&backend);
	/* These owned fonts need no backend payload for a closed Menu. */
	backend.hooks.fontGetMetrics = no_metrics;
	backend.hooks.textMeasure = no_measure;
	REQUIRE(xuiTestGroupCreate(&backend.hooks, &owner, &group) == XUI_OK &&
		xuiTestGroupCreate(&other.hooks, &owner, &foreign_group) == XUI_OK &&
		xuiTestGroupContext(group, &desc, &context) == XUI_OK &&
		xuiInputCreate(context, &input, NULL) == XUI_OK);
	menu = xuiInputGetMenuWidget(input);
	REQUIRE(menu && (a = make_font(group, &a_probe)) && (b = make_font(group, &b_probe)) &&
		(busy = make_font(group, &busy_probe)) && (retiring = make_font(group, &retiring_probe)) &&
		(foreign = make_font(foreign_group, &foreign_probe)));
	REQUIRE(xuiInputSetFont(input, a) == XUI_OK);
	CHECK(xuiInputSetFont(input, foreign) == XUI_ERROR_INVALID_ARGUMENT && !xrtGetError());
	CHECK(xuiInputGetFont(input) == a && xuiMenuGetFont(menu) == a);

	phase = "Input rolls back when child Menu slot is busy";
	REQUIRE(xuiSetDefaultFont(context, b) == XUI_OK &&
		xuiMenuSetFont(menu, busy) == XUI_OK && xuiFontReleaseChecked(busy) == XUI_OK);
	busy = NULL;
	busy_probe.input = input;
	busy_probe.font = b;
	/* The effective child font equals requested B, but its raw slot is NULL. */
	REQUIRE(xuiMenuSetFont(menu, NULL) == XUI_OK);
	CHECK(busy_probe.calls == 1 && busy_probe.nested == XUI_ERROR_BUSY && busy_probe.observed == a);
	CHECK(xuiInputGetFont(input) == a);

	phase = "Published Input and Menu stay in sync when old Menu font finalization fails";
	REQUIRE(xuiMenuSetFont(menu, retiring) == XUI_OK && xuiFontReleaseChecked(retiring) == XUI_OK);
	retiring = NULL;
	retiring_probe.input = input;
	xrtSetErrorKind(XERR_TYPE);
	retiring_probe.error = xrtTakeError();
	REQUIRE(retiring_probe.error != NULL);
	CHECK(xuiInputSetFont(input, b) == XUI_ERROR_BACKEND_FAILED && xrtGetError() == retiring_probe.error);
	xrtClearError();
	CHECK(retiring_probe.calls == 1 && retiring_probe.observed == b);
	CHECK(xuiInputGetFont(input) == b && xuiMenuGetFont(menu) == b);
done:
	xrtClearError();
	retiring_probe.status = XUI_OK;
	if (context) CHECK(xuiDestroyChecked(context) == XUI_OK);
	if (a) CHECK(xuiFontReleaseChecked(a) == XUI_OK && a_probe.calls == 1);
	if (b) CHECK(xuiFontReleaseChecked(b) == XUI_OK && b_probe.calls == 1);
	if (busy) CHECK(xuiFontReleaseChecked(busy) == XUI_OK && busy_probe.calls == 1);
	if (retiring) CHECK(xuiFontReleaseChecked(retiring) == XUI_OK && retiring_probe.calls == 1);
	xrtErrorFree(retiring_probe.error);
	if (foreign) CHECK(xuiFontReleaseChecked(foreign) == XUI_OK && foreign_probe.calls == 1);
	if (foreign_group) CHECK(xuiInternalGroupReleaseChecked(foreign_group) == XUI_OK);
	if (group) CHECK(xuiInternalGroupReleaseChecked(group) == XUI_OK);
	CHECK(refs == 1 && !xrtGetError());
}

int main(void)
{
	input_inheritance(false);
	input_inheritance(true);
	font_slot_failures();
	printf("Input default fonts and setter rollback: %d failures\n", failures);
	return failures != 0;
}
