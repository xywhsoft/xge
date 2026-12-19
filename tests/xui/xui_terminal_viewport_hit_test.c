#include "xui.h"
#include "xui_test_recorder.h"

#include <stdio.h>
#include <string.h>

enum { COLS = 24, ROWS = 3, CELL_W = 8, CELL_H = 16, INSET = 12 };
static const char url[] = "https://example.test";
static const uint32_t hover_color = XUI_COLOR_RGBA(91, 103, 117, 255);
static xui_draw_text_proc base_text;
static xui_draw_line_proc base_line;
static xui_rect_t painted_url;
static int url_paints, hover_paints, failures;

typedef struct fixture_t {
	xui_context context;
	xui_widget terminal;
	char input[256];
	int input_size, links;
} fixture_t;

#define CHECK(c) do { if (!(c)) { ++failures; fprintf(stderr, "Terminal viewport:%d: %s\n", __LINE__, #c); } } while (0)
#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "Terminal viewport setup/control:%d: %s\n", __LINE__, #c); return 1; } } while (0)
#define OK(c) ((c) == XUI_OK)

static int draw_text(xui_test_hooks proxy, xui_draw_context draw, const xui_text_item_t* item,
	xui_rect_t rect, uint32_t color, uint32_t flags)
{
	if (item && item->sText && !strcmp(item->sText, url)) {
		++url_paints;
		painted_url = rect;
	}
	return base_text(proxy, draw, item, rect, color, flags);
}

static int draw_line(xui_test_hooks proxy, xui_draw_context draw, float x0, float y0,
	float x1, float y1, float width, uint32_t color)
{
	if (color == hover_color) ++hover_paints;
	return base_line(proxy, draw, x0, y0, x1, y1, width, color);
}

static void on_link(xui_widget widget, const char* target, void* user)
{
	fixture_t* f = user;
	CHECK(widget == f->terminal && !strcmp(target, url));
	++f->links;
}

static void on_input(xui_widget widget, const uint8_t* data, int count, void* user)
{
	fixture_t* f = user;
	CHECK(widget == f->terminal && count >= 0 && count < (int)sizeof(f->input) - f->input_size);
	if (count >= 0 && count < (int)sizeof(f->input) - f->input_size) {
		memcpy(f->input + f->input_size, data, (size_t)count);
		f->input_size += count;
		f->input[f->input_size] = '\0';
	}
}

static int write_output(const fixture_t* f, const char* text)
{
	return OK(xuiTerminalWriteText(f->terminal, text)) && OK(xuiTerminalFlush(f->terminal));
}

static int down(const fixture_t* f, int x, int y)
{
	return OK(xuiInputPointerDown(f->context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT)) &&
		OK(xuiDispatchPendingEvents(f->context));
}

static int move(const fixture_t* f, int x, int y, int buttons)
{
	return OK(xuiInputPointerMove(f->context, x, y, buttons)) && OK(xuiDispatchPendingEvents(f->context));
}

static int up(const fixture_t* f, int x, int y)
{
	return OK(xuiInputPointerUp(f->context, x, y, XUI_POINTER_BUTTON_LEFT, 0)) &&
		OK(xuiDispatchPendingEvents(f->context));
}

static int selection(const fixture_t* f, const char* expected)
{
	char text[96] = {0};
	return xuiTerminalGetSelectionText(f->terminal, text, sizeof(text)) == (int)strlen(expected) &&
		!strcmp(text, expected);
}

int main(void)
{
	fixture_t f = {0};
	xui_test_recorder_t proxy;
	xui_widget root, parent;
	xui_font font;
	xui_terminal_desc_t desc = {.iSize = sizeof(desc), .iColumns = COLS, .iRows = ROWS, .iScrollbackLimit = 32,
		.fCellWidth = CELL_W, .fCellHeight = CELL_H, .fPadding = INSET, .iLinkHoverColor = hover_color};
	const xui_thickness_t padding = {.fLeft = 19, .fTop = 11, .fRight = 14, .fBottom = 17};
	xui_rect_t content, world;
	xui_scroll_model_t scroll;
	float max_y;
	int x, y, outer_x, top_y, tail_y, right_x, previous_links;

	xuiTestRecorderInit(&proxy);
	base_text = proxy.hooks.drawText;
	base_line = proxy.hooks.drawLine;
	proxy.hooks.drawText = draw_text;
	proxy.hooks.drawLine = draw_line;
	REQUIRE(OK(xuiCreate(&f.context)) && OK(xuiTestRecord(f.context, &proxy.hooks)) && OK(xuiInputViewport(f.context, 460, 300)));
	REQUIRE(OK(proxy.hooks.fontLoadFile(&proxy.hooks, &font, "TerminalTest.ttf", 16, 0)));
	desc.pFont = font;
	REQUIRE(OK(xuiWidgetCreate(f.context, &root)) && OK(xuiSetRootWidget(f.context, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) && OK(xuiWidgetCreate(f.context, &parent)) &&
		OK(xuiWidgetSetLayoutType(parent, XUI_LAYOUT_MANUAL)) && OK(xuiWidgetAddChild(root, parent)) &&
		OK(xuiWidgetSetRect(parent, (xui_rect_t){23, 31, 380, 240})));
	REQUIRE(OK(xuiTerminalCreate(f.context, &f.terminal, &desc)) && OK(xuiWidgetAddChild(parent, f.terminal)) &&
		OK(xuiWidgetSetPadding(f.terminal, padding)) &&
		OK(xuiWidgetSetRect(f.terminal, (xui_rect_t){29, 27, COLS * CELL_W + 2 * INSET + padding.fLeft + padding.fRight,
			ROWS * CELL_H + 2 * INSET + padding.fTop + padding.fBottom})) &&
		OK(xuiLayout(f.context)) && OK(xuiDispatchPendingEvents(f.context)) &&
		OK(xuiTerminalSetLigaturesEnabled(f.terminal, 1)) &&
		OK(xuiTerminalSetLinkCallback(f.terminal, on_link, &f)) && OK(xuiTerminalSetInputCallback(f.terminal, on_input, &f)));
	REQUIRE(xuiTerminalGetColumns(f.terminal) == COLS && xuiTerminalGetRows(f.terminal) == ROWS);
	REQUIRE(write_output(&f, "https://example.test\r\nanchor\r\ntwo\r\nthree\r\nfour\r\nfive\r\nsix\r\nseven"));
	REQUIRE(OK(xuiTerminalSetScrollOffset(f.terminal, 5)) && OK(xuiRenderPrepare(f.context)));
	world = xuiWidgetGetWorldRect(f.terminal);
	content = xuiWidgetGetContentRect(f.terminal);
	x = world.fX + content.fX + INSET + 1;
	y = world.fY + content.fY + INSET - 5 + 2;
	outer_x = world.fX + 1;
	top_y = world.fY + content.fY + 1;
	tail_y = world.fY + content.fY + content.fH - 1;
	right_x = world.fX + content.fX + content.fW - 2;
	REQUIRE(url_paints && painted_url.fX == content.fX + INSET && painted_url.fY == content.fY + INSET - 5);
	REQUIRE(move(&f, x, y, 0) && OK(xuiRenderPrepare(f.context)) && hover_paints > 0);
	REQUIRE(down(&f, x, y) && up(&f, x, y) && f.links == 1);
	puts("painted scrollback link at a non-row-aligned scroll offset remains interactive");

	REQUIRE(OK(xuiTerminalSetSelectionRange(f.terminal, 1, 0, 1, 6)) && selection(&f, "anchor"));
	hover_paints = 0;
	REQUIRE(move(&f, outer_x, y, 0) && OK(xuiRenderPrepare(f.context)));
	CHECK(hover_paints == 0);
	previous_links = f.links;
	const int blank[][2] = {{outer_x, y}, {x - 3, y}, {x, top_y}, {x + COLS * CELL_W - 1, y},
		{right_x, y}, {x, tail_y}};
	for (size_t i = 0; i < sizeof(blank) / sizeof(blank[0]); ++i) {
		REQUIRE(down(&f, blank[i][0], blank[i][1]));
		CHECK(xuiGetPointerCapture(f.context) == NULL);
		REQUIRE(up(&f, blank[i][0], blank[i][1]));
		CHECK(f.links == previous_links && selection(&f, "anchor"));
		REQUIRE(OK(xuiTerminalSetSelectionRange(f.terminal, 1, 0, 1, 6)));
		previous_links = f.links;
	}
	printf("blank widget/content edges: %d total link activations (expected 1)\n", f.links);
	REQUIRE(down(&f, x, tail_y - 1) && xuiGetPointerCapture(f.context) == f.terminal);
	REQUIRE(move(&f, x + 5 * CELL_W, tail_y - 1, XUI_POINTER_BUTTON_LEFT) && up(&f, x + 5 * CELL_W, tail_y - 1));
	REQUIRE(xuiGetPointerCapture(f.context) == NULL && selection(&f, "three"));
	REQUIRE(down(&f, x + 3 * CELL_W, y) && xuiGetPointerCapture(f.context) == f.terminal);
	REQUIRE(move(&f, outer_x, y, XUI_POINTER_BUTTON_LEFT) && up(&f, outer_x, y));
	REQUIRE(xuiGetPointerCapture(f.context) == NULL && selection(&f, "htt"));
	puts("captured selection still clamps to the first column on an outside release");

	REQUIRE(write_output(&f, "\x1b[?1000h\x1b[?1006h"));
	REQUIRE(OK(xuiTerminalGetScrollSnapshot(f.terminal, &scroll)) && OK(xuiScrollModelGetMaxOffset(&scroll, NULL, &max_y)) &&
		OK(xuiTerminalSetScrollOffset(f.terminal, max_y)));
	y = world.fY + content.fY + INSET + 2;
	REQUIRE(down(&f, outer_x, y));
	CHECK(xuiGetPointerCapture(f.context) == NULL);
	REQUIRE(up(&f, outer_x, y));
	REQUIRE(OK(xuiInputPointerWheel(f.context, right_x, y, 0, 1, 0)) && OK(xuiDispatchPendingEvents(f.context)));
	CHECK(f.input_size == 0);
	printf("blank edges sent %d application mouse bytes (expected 0)\n", f.input_size);
	f.input_size = 0;
	REQUIRE(down(&f, x + 2 * CELL_W, y) && xuiGetPointerCapture(f.context) == f.terminal);
	REQUIRE(up(&f, right_x, y) && xuiGetPointerCapture(f.context) == NULL);
	REQUIRE(!strcmp(f.input, "\x1b[<0;3;1M\x1b[<0;24;1m"));
	puts("application mouse keeps a matching release when a valid press ends outside the grid");
	xuiDestroy(f.context);
	proxy.hooks.fontDestroy(&proxy.hooks, font);
	printf("Terminal viewport: %d mismatches\n", failures);
	return failures ? 2 : 0;
}
