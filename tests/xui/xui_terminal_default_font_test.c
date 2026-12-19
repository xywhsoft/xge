#include "xui.h"
#include "xui_test_recorder.h"

#include <stdio.h>
#include <string.h>

static const uint32_t cursor_color = XUI_COLOR_RGBA(231, 54, 104, 255);
static const char* phase;
static int checks, failures;
static xui_draw_text_proc base_text;
static xui_draw_rect_stroke_proc base_stroke;
static const xui_context_desc_t context_desc = {
	.iSize = sizeof(context_desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED
};
static struct {
	xui_font inherit_font, pin_font, menu_font;
	xui_rect_t glyph, caret;
	int inherit_draws, pin_draws, menu_draws, caret_draws;
} frame;

#define CHECK(expr) do { \
	++checks; \
	if (!(expr)) { ++failures; printf("%s, line %d: %s\n", phase, __LINE__, #expr); } \
} while (0)
#define REQUIRE(expr) do { \
	++checks; \
	if (!(expr)) { ++failures; printf("%s, line %d: %s\n", phase, __LINE__, #expr); goto done; } \
} while (0)

static int draw_text(xui_test_hooks group, xui_draw_context draw, const xui_text_item_t* item,
	xui_rect_t rect, uint32_t color, uint32_t flags)
{
	int ret = base_text(group, draw, item, rect, color, flags);
	if (ret != XUI_OK || !item || !item->sText) return ret;
	size_t len = item->iTextSize < 0 ? strlen(item->sText) : (size_t)item->iTextSize;
	if (len == 1 && item->sText[0] == 'I') {
		frame.inherit_font = item->pFont;
		frame.glyph = rect;
		++frame.inherit_draws;
	} else if (len == 1 && item->sText[0] == 'P') {
		frame.pin_font = item->pFont;
		++frame.pin_draws;
	} else if (len == 11 && !memcmp(item->sText, "Font sample", 11)) {
		frame.menu_font = item->pFont;
		++frame.menu_draws;
	}
	return ret;
}

static int draw_stroke(xui_test_hooks group, xui_draw_context draw, xui_rect_t rect,
	float width, uint32_t color)
{
	if (color == cursor_color) {
		frame.caret = rect;
		++frame.caret_draws;
	}
	return base_stroke(group, draw, rect, width, color);
}

static int same_rect(xui_rect_t a, xui_rect_t b)
{
	return a.fX == b.fX && a.fY == b.fY && a.fW == b.fW && a.fH == b.fH;
}

typedef struct fixture_t {
	xui_test_recorder_t group;
	xui_context ctx;
	xui_widget root, terminal;
	xui_font a, b, named;
	char input[32];
} fixture_t;

static int init(fixture_t* f)
{
	xuiTestRecorderInit(&f->group);
	base_text = f->group.hooks.drawText;
	base_stroke = f->group.hooks.drawRectStroke;
	f->group.hooks.drawText = draw_text;
	f->group.hooks.drawRectStroke = draw_stroke;
	return xuiCreateEx(&context_desc, &f->ctx) == XUI_OK &&
		xuiTestRecord(f->ctx, &f->group.hooks) == XUI_OK &&
		xuiInputViewport(f->ctx, 440, 220) == XUI_OK &&
		xuiWidgetCreate(f->ctx, &f->root) == XUI_OK &&
		xuiWidgetSetRect(f->root, (xui_rect_t){0, 0, 440, 220}) == XUI_OK &&
		xuiSetRootWidget(f->ctx, f->root) == XUI_OK;
}

static void cleanup(fixture_t* f)
{
	if (f->ctx) CHECK(xuiDestroyChecked(f->ctx) == XUI_OK);
	if (f->a) f->group.hooks.fontDestroy(&f->group.hooks, f->a);
	if (f->b) f->group.hooks.fontDestroy(&f->group.hooks, f->b);
	if (f->named) f->group.hooks.fontDestroy(&f->group.hooks, f->named);
}

static int load(fixture_t* f, xui_font* font, int size)
{
	return f->group.hooks.fontLoadMemory(&f->group.hooks, font, "x", 1, size, XUI_FONT_FORMAT_TTF);
}

static int create_terminal(fixture_t* f, xui_widget* out, xui_font font, int x)
{
	const xui_terminal_desc_t desc = {.iSize = sizeof(desc), .pFont = font,
		.iColumns = 18, .iRows = 5, .fPadding = 4, .iCursorColor = cursor_color};
	return xuiTerminalCreate(f->ctx, out, &desc) == XUI_OK &&
		xuiWidgetSetRect(*out, (xui_rect_t){x, 10, 157, 106}) == XUI_OK &&
		xuiWidgetSetPadding(*out, (xui_thickness_t){2, 3, 3, 6}) == XUI_OK &&
		xuiWidgetAddChild(f->root, *out) == XUI_OK;
}

static int write_text(xui_widget terminal, const char* text)
{
	return xuiTerminalWriteText(terminal, text) == XUI_OK && xuiTerminalFlush(terminal) == XUI_OK;
}

static void capture_input(xui_widget widget, const uint8_t* bytes, int size, void* user)
{
	fixture_t* f = (fixture_t*)user;
	int used = (int)strlen(f->input);
	(void)widget;
	if (size >= (int)sizeof(f->input) - used) return;
	memcpy(f->input + used, bytes, (size_t)size);
	f->input[used + size] = '\0';
}

static void click_cell(fixture_t* f, const char* expected)
{
	xui_rect_t world = xuiWidgetGetWorldRect(f->terminal);
	xui_rect_t content = xuiWidgetGetContentRect(f->terminal);
	int x = world.fX + content.fX + 4 + 27;
	int y = world.fY + content.fY + 4 + 26;
	f->input[0] = '\0';
	CHECK(xuiInputPointerDown(f->ctx, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	CHECK(xuiInputPointerUp(f->ctx, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(f->ctx) == XUI_OK);
	CHECK(strcmp(f->input, expected) == 0);
}

static void prepare(fixture_t* f)
{
	memset(&frame, 0, sizeof(frame));
	CHECK(xuiRenderPrepare(f->ctx) == XUI_OK);
}

static void check_geometry(fixture_t* f, xui_font font, int width, int height, int cols, int rows)
{
	xui_rect_t content = xuiWidgetGetContentRect(f->terminal);
	xui_rect_t caret = xuiEditGetCaretRect(f->terminal);
	xui_scroll_model_t scroll = {0};
	CHECK(frame.inherit_draws && frame.inherit_font == font &&
		same_rect(frame.glyph, (xui_rect_t){content.fX + 4, content.fY + 4, width, height}));
	CHECK(xuiTerminalGetColumns(f->terminal) == cols && xuiTerminalGetRows(f->terminal) == rows);
	CHECK(same_rect(caret, (xui_rect_t){content.fX + 4 + 2 * width, content.fY + 4 + height, width, height}));
	CHECK(frame.caret_draws && same_rect(frame.caret, caret));
	CHECK(xuiTerminalGetScrollSnapshot(f->terminal, &scroll) == XUI_OK &&
		same_rect(scroll.tViewportRect, content) && scroll.fContentHeight == content.fH && scroll.fScrollY == 0);
}

static void font_case(void)
{
	fixture_t f = {0};
	xui_widget pinned = NULL, menu = NULL;
	xui_theme_t theme = {.iSize = sizeof(theme)};
	xui_style_property_t style = {.iSize = sizeof(style), .sName = "font.name",
		.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_STRING, .sText = "named"}};

	phase = "warm A and pin explicitly to the identical current default";
	REQUIRE(init(&f) && load(&f, &f.a, 16) == XUI_OK && load(&f, &f.b, 32) == XUI_OK &&
		load(&f, &f.named, 24) == XUI_OK && xuiSetDefaultFont(f.ctx, f.a) == XUI_OK);
	REQUIRE(create_terminal(&f, &f.terminal, NULL, 11) && create_terminal(&f, &pinned, NULL, 180));
	REQUIRE(xuiLayout(f.ctx) == XUI_OK);
	REQUIRE(write_text(f.terminal, "I\x1b[2;3H\x1b[2 q\x1b[?1000h\x1b[?1006h") &&
		write_text(pinned, "P") &&
		xuiTerminalSetInputCallback(f.terminal, capture_input, &f) == XUI_OK &&
		xuiSetFocusWidget(f.ctx, f.terminal) == XUI_OK);
	prepare(&f);
	check_geometry(&f, f.a, 8, 16, 18, 5);
	CHECK(frame.pin_draws && frame.pin_font == f.a);
	click_cell(&f, "\x1b[<0;4;2M\x1b[<0;4;2m");
	CHECK(xuiTerminalSetFont(pinned, f.a) == XUI_OK);
	prepare(&f);

	phase = "default B updates warm draw, fit, caret, mouse reporting, and menu";
	CHECK(xuiSetDefaultFont(f.ctx, f.b) == XUI_OK);
	prepare(&f);
	check_geometry(&f, f.b, 16, 32, 9, 2);
	printf("Default change: %d draws, glyph %dx%d if drawn; grid %dx%d\n",
		frame.inherit_draws, frame.glyph.fW, frame.glyph.fH,
		xuiTerminalGetColumns(f.terminal), xuiTerminalGetRows(f.terminal));
	CHECK(xuiTerminalGetFont(f.terminal) == f.b && xuiTerminalGetFont(pinned) == f.a);
	CHECK(xuiMenuGetFont(xuiTerminalGetMenuWidget(pinned)) == f.a);
	CHECK(xuiTerminalGetColumns(pinned) == 18 && xuiTerminalGetRows(pinned) == 5);
	CHECK(!frame.pin_draws || frame.pin_font == f.a);
	click_cell(&f, "\x1b[<0;2;1M\x1b[<0;2;1m");
	menu = xuiTerminalGetMenuWidget(f.terminal);
	REQUIRE(menu && xuiTerminalSetMenuTitle(f.terminal, XUI_TERMINAL_MENU_COPY, "Font sample") == XUI_OK &&
		xuiTerminalOpenMenu(f.terminal, 17, 20) == XUI_OK);
	prepare(&f);
	CHECK(xuiMenuGetFont(menu) == f.b && frame.menu_draws && frame.menu_font == f.b);
	int menu_width = xuiWidgetGetRect(menu).fW;

	phase = "theme A refreshes the already-open owned menu";
	REQUIRE(xuiGetTheme(f.ctx, &theme) == XUI_OK);
	theme.pFont = f.a;
	CHECK(xuiSetTheme(f.ctx, &theme) == XUI_OK);
	prepare(&f);
	CHECK(xuiTerminalGetFont(f.terminal) == f.a && frame.inherit_draws && frame.inherit_font == f.a);
	CHECK(xuiMenuIsOpen(menu) && frame.menu_draws && frame.menu_font == f.a);
	CHECK(xuiWidgetGetRect(menu).fW < menu_width);
	CHECK(xuiMenuClose(menu) == XUI_OK);

	phase = "named style takes precedence, then removal restores the live default";
	REQUIRE(xuiRegisterFont(f.ctx, "named", f.named) == XUI_OK);
	CHECK(xuiWidgetSetInlineStyle(f.terminal, &style, 1) == XUI_OK);
	CHECK(xuiSetDefaultFont(f.ctx, f.b) == XUI_OK);
	prepare(&f);
	CHECK(frame.inherit_draws && frame.inherit_font == f.named && xuiMenuGetFont(menu) == f.named);
	CHECK(xuiWidgetSetInlineStyle(f.terminal, NULL, 0) == XUI_OK);
	prepare(&f);
	CHECK(frame.inherit_draws && frame.inherit_font == f.b && xuiMenuGetFont(menu) == f.b);

	phase = "NULL clears the pin, including a subsequent same-default no-op";
	CHECK(xuiTerminalSetFont(pinned, NULL) == XUI_OK);
	prepare(&f);
	CHECK(xuiTerminalGetFont(pinned) == f.b && frame.pin_draws && frame.pin_font == f.b);
	CHECK(xuiSetDefaultFont(f.ctx, f.b) == XUI_OK && xuiTerminalSetFont(pinned, NULL) == XUI_OK);
	prepare(&f);
	CHECK(!frame.inherit_draws && !frame.pin_draws);
done:
	cleanup(&f);
}

static void late_case(void)
{
	fixture_t f = {0};
	xui_scroll_model_t scroll = {0};

	phase = "install and remove the first default on a warmed fontless Terminal";
	REQUIRE(init(&f) && load(&f, &f.b, 32) == XUI_OK &&
		create_terminal(&f, &f.terminal, NULL, 11) && xuiLayout(f.ctx) == XUI_OK &&
		write_text(f.terminal, "I"));
	prepare(&f);
	CHECK(!frame.inherit_draws && !xuiTerminalGetFont(f.terminal));
	CHECK(xuiSetDefaultFont(f.ctx, f.b) == XUI_OK);
	prepare(&f);
	CHECK(frame.inherit_draws && frame.inherit_font == f.b && xuiTerminalGetFont(f.terminal) == f.b);
	REQUIRE(write_text(f.terminal, "\r\nL\r\nL\r\nL\r\nL\r\nL\r\nL\r\nI"));
	prepare(&f);
	CHECK(frame.inherit_draws && frame.inherit_font == f.b);
	CHECK(xuiTerminalGetScrollSnapshot(f.terminal, &scroll) == XUI_OK && scroll.fScrollY > 0 &&
		scroll.fScrollY == scroll.fContentHeight - scroll.tViewportRect.fH);
	CHECK(xuiSetDefaultFont(f.ctx, NULL) == XUI_OK);
	prepare(&f);
	CHECK(!frame.inherit_draws && !xuiTerminalGetFont(f.terminal) && xuiTerminalGetRows(f.terminal) == 5);
	CHECK(xuiTerminalGetScrollSnapshot(f.terminal, &scroll) == XUI_OK &&
		scroll.fScrollY > 0 && scroll.fScrollY == scroll.fContentHeight - scroll.tViewportRect.fH);
done:
	cleanup(&f);
}

static bool owner_hold(const void* payload) { ++*(size_t*)payload; return true; }
static bool owner_drop(const void* payload) { --*(size_t*)payload; return true; }
static bool owner_count(const void* payload, size_t* count) { *count = *(const size_t*)payload; return *count != 0; }
static bool owner_trace(const void* payload, xrtownershipvisitor visit, void* user)
{
	(void)payload; (void)visit; (void)user;
	return true;
}

static int finalize_font(xui_resource_group group, void* payload)
{
	(void)group;
	++**(int**)payload;
	return XUI_OK;
}

static void ownership_case(void)
{
	static const xrtownershipops ops = {owner_count, owner_trace};
	xui_test_recorder_t backend;
	xui_resource_group group = NULL;
	xui_context context = NULL;
	xui_widget terminal = NULL, pinned = NULL;
	xui_font a = NULL, b = NULL;
	void* payload = NULL;
	size_t refs = 1;
	int drops_a = 0, drops_b = 0;
	const xui_callback_owner_t owner = {{&refs, &ops}, owner_hold, owner_drop};
	xui_terminal_desc_t desc = {.iSize = sizeof(desc)};

	phase = "replacing a warmed inherited default releases it; explicit font stays owned";
	xuiTestRecorderInit(&backend);
	REQUIRE(xuiTestGroupCreate(&backend.hooks, &owner, &group) == XUI_OK &&
		xuiTestGroupContext(group, &context_desc, &context) == XUI_OK);
	REQUIRE(xuiFontCreateOwned(group, sizeof(int*), finalize_font, &a, &payload) == XUI_OK);
	*(int**)payload = &drops_a;
	REQUIRE(xuiFontCreateOwned(group, sizeof(int*), finalize_font, &b, &payload) == XUI_OK);
	*(int**)payload = &drops_b;
	REQUIRE(xuiSetDefaultFont(context, a) == XUI_OK &&
		xuiTerminalCreate(context, &terminal, NULL) == XUI_OK && xuiTerminalFit(terminal) == XUI_OK);
	REQUIRE(xuiSetDefaultFont(context, b) == XUI_OK && xuiTerminalFit(terminal) == XUI_OK);
	REQUIRE(xuiFontReleaseChecked(a) == XUI_OK);
	a = NULL;
	CHECK(drops_a == 1 && xuiTerminalGetFont(terminal) == b);
	desc.pFont = b;
	REQUIRE(xuiTerminalCreate(context, &pinned, &desc) == XUI_OK &&
		xuiSetDefaultFont(context, NULL) == XUI_OK && xuiTerminalFit(terminal) == XUI_OK);
	REQUIRE(xuiFontReleaseChecked(b) == XUI_OK);
	b = NULL;
	CHECK(drops_b == 0);
	CHECK(xuiTerminalSetFont(pinned, NULL) == XUI_OK && drops_b == 1);
done:
	if (a) CHECK(xuiFontReleaseChecked(a) == XUI_OK);
	if (b) CHECK(xuiFontReleaseChecked(b) == XUI_OK);
	if (context) CHECK(xuiDestroyChecked(context) == XUI_OK);
	if (group) CHECK(xuiInternalGroupReleaseChecked(group) == XUI_OK && refs == 1);
}

static void viewport_case(void)
{
	fixture_t f = {0};
	xui_scroll_model_t before = {0}, after = {0};
	int cols, rows;

	phase = "resize within the same grid, query viewport after layout without drawing";
	REQUIRE(init(&f) && create_terminal(&f, &f.terminal, NULL, 11) && xuiLayout(f.ctx) == XUI_OK);
	prepare(&f);
	REQUIRE(xuiTerminalGetScrollSnapshot(f.terminal, &before) == XUI_OK);
	cols = xuiTerminalGetColumns(f.terminal);
	rows = xuiTerminalGetRows(f.terminal);
	REQUIRE(xuiWidgetSetRect(f.terminal, (xui_rect_t){11, 10, 158, 107}) == XUI_OK &&
		xuiLayout(f.ctx) == XUI_OK && xuiTerminalGetScrollSnapshot(f.terminal, &after) == XUI_OK);
	CHECK(xuiTerminalGetColumns(f.terminal) == cols && xuiTerminalGetRows(f.terminal) == rows);
	CHECK(after.tViewportRect.fW == before.tViewportRect.fW + 1 &&
		after.tViewportRect.fH == before.tViewportRect.fH + 1 &&
		same_rect(after.tViewportRect, xuiWidgetGetContentRect(f.terminal)) &&
		after.fContentWidth == after.tViewportRect.fW && after.fContentHeight == after.tViewportRect.fH);
	printf("Viewport: %dx%d -> %dx%d (grid %dx%d)\n", before.tViewportRect.fW, before.tViewportRect.fH,
		after.tViewportRect.fW, after.tViewportRect.fH, cols, rows);
done:
	cleanup(&f);
}

int main(void)
{
	font_case();
	late_case();
	ownership_case();
	viewport_case();
	printf("Terminal default font and viewport: %d/%d passed\n", checks - failures, checks);
	return failures != 0;
}
