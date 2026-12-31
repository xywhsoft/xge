#include "xui.h"
#include "xui_test_recorder.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

enum { MARGIN_WIDTH = 24, MINIMAP_WIDTH = 64, BAR = 8 };
static const uint32_t background = XUI_COLOR_RGBA(11, 12, 13, 255);
static const uint32_t gutter = XUI_COLOR_RGBA(21, 22, 23, 255);
static const uint32_t minimap = XUI_COLOR_RGBA(31, 32, 33, 255);
static const uint32_t active = XUI_COLOR_RGBA(41, 42, 43, 255);
static const char line[] = "wide text 0123456789 0123456789 0123456789 0123456789 0123456789";
static const char* phase = "setup";
static int failures;
static xui_draw_text_spans_proc base_spans;
static xui_rect_t glyph_box, glyph_clip;
static int saw_glyphs, glyph_clipped;

#define CHECK(c) do { if (!(c)) { ++failures; fprintf(stderr, "%s:%d: %s\n", phase, __LINE__, #c); } } while (0)
#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", phase, __LINE__, #c); return 1; } } while (0)
#define OK(c) ((c) == XUI_OK)

typedef struct margin_probe_t {
	xui_test_hooks proxy;
	xui_rect_t paint[2], clip, event;
	int paint_count[2], clipped, event_count, line;
} margin_probe_t;

static int equals(xui_rect_t a, xui_rect_t b)
{
	return a.fX == b.fX && a.fY == b.fY && a.fW == b.fW && a.fH == b.fH;
}

static void rect(const char* name, xui_rect_t got, xui_rect_t expected)
{
	if (!equals(got, expected)) {
		++failures;
		fprintf(stderr, "%s %s: got {%d,%d,%d,%d}, expected {%d,%d,%d,%d}\n",
			phase, name, got.fX, got.fY, got.fW, got.fH,
			expected.fX, expected.fY, expected.fW, expected.fH);
	}
}

static int draw_spans(xui_test_hooks proxy, xui_draw_context draw, const xui_text_item_t* item,
	xui_rect_t box, uint32_t color, uint32_t flags, const xui_text_paint_span_t* spans, int count)
{
	if (!saw_glyphs && item && item->sText && item->iTextSize >= 4 && !memcmp(item->sText, line, 4)) {
		saw_glyphs = 1;
		glyph_box = box;
		int status = proxy->drawClipGet(proxy, draw, &glyph_clip, &glyph_clipped);
		if (status != XUI_OK) return status;
	}
	return base_spans(proxy, draw, item, box, color, flags, spans, count);
}

static int margin_paint(xui_widget widget, int id, int line_index, xui_draw_context draw, xui_rect_t box, void* user)
{
	margin_probe_t* probe = user;
	(void)widget;
	(void)id;
	if (line_index >= 0 && line_index < 2) {
		++probe->paint_count[line_index];
		probe->paint[line_index] = box;
		if (line_index == 0) return probe->proxy->drawClipGet(probe->proxy, draw, &probe->clip, &probe->clipped);
	}
	return XUI_OK;
}

static int margin_event(xui_widget widget, int id, int line_index, int event, xui_rect_t box, void* user)
{
	margin_probe_t* probe = user;
	(void)widget;
	(void)id;
	if (event == XUI_EVENT_POINTER_DOWN) {
		++probe->event_count;
		probe->line = line_index;
		probe->event = box;
	}
	return XUI_OK;
}

static void click(xui_context context, int x, int y, xui_widget capture)
{
	static uint32_t id = 1230;
	++id;
	CHECK(OK(xuiInputPointerDownEx(context, id, XUI_POINTER_TYPE_TOUCH, x, y,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT)));
	CHECK(OK(xuiDispatchPendingEvents(context)));
	CHECK(xuiGetPointerCaptureEx(context, id, XUI_POINTER_TYPE_TOUCH) == capture);
	CHECK(OK(xuiInputPointerUpEx(context, id, XUI_POINTER_TYPE_TOUCH, x, y, XUI_POINTER_BUTTON_LEFT, 0)));
	CHECK(OK(xuiDispatchPendingEvents(context)));
	CHECK(xuiGetPointerCaptureEx(context, id, XUI_POINTER_TYPE_TOUCH) == NULL);
}

int main(void)
{
	xui_test_recorder_t proxy;
	margin_probe_t probe = {.proxy = &proxy.hooks};
	xui_context context;
	xui_widget root, parent, editor, hbar, vbar;
	xui_font font;
	xui_code_edit_desc_t desc = {.iSize = sizeof(desc)};
	xui_code_margin_desc_t margin = {.iSize = sizeof(margin), .iId = 99, .iKind = XUI_CODE_MARGIN_CUSTOM,
		.fWidth = MARGIN_WIDTH, .iFlags = XUI_CODE_MARGIN_VISIBLE | XUI_CODE_MARGIN_CLICKABLE,
		.onRender = margin_paint, .onEvent = margin_event, .pUser = &probe};
	xui_style_property_t styles[] = {
		{.sName = "codeedit.background.color"}, {.sName = "codeedit.margin.background_color"},
		{.sName = "codeedit.minimap.background_color"}, {.sName = "codeedit.current_line.color"},
	};
	const uint32_t colors[] = {background, gutter, minimap, active};
	const xui_thickness_t paddings[] = {{0, 0, 0, 0}, {37, 29, 13, 31}, {11, 41, 7, 17}};
	float margin_total;
	char text[40 * sizeof(line) + 1];
	for (size_t i = 0; i < 40; ++i) {
		memcpy(text + i * sizeof(line), line, sizeof(line) - 1);
		text[(i + 1) * sizeof(line) - 1] = '\n';
	}
	text[sizeof(text) - 1] = '\0';
	desc.sText = text;
	for (size_t i = 0; i < sizeof(styles) / sizeof(styles[0]); ++i) {
		styles[i].iSize = sizeof(styles[i]);
		styles[i].tValue = (xui_style_value_t){.iSize = sizeof(xui_style_value_t),
			.iType = XUI_STYLE_VALUE_COLOR, .iColor = colors[i]};
	}
	xuiTestRecorderInit(&proxy);
	base_spans = proxy.hooks.drawTextSpans;
	proxy.hooks.drawTextSpans = draw_spans;
	REQUIRE(OK(xuiCreate(&context)) && OK(xuiTestRecord(context, &proxy.hooks)) && OK(xuiInputViewport(context, 500, 420)));
	REQUIRE(OK(proxy.hooks.fontLoadFile(&proxy.hooks, &font, "Padding.ttf", 16, 0)));
	desc.pFont = font;
	REQUIRE(OK(xuiWidgetCreate(context, &root)) && OK(xuiSetRootWidget(context, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) && OK(xuiWidgetCreate(context, &parent)) &&
		OK(xuiWidgetAddChild(root, parent)) && OK(xuiWidgetSetLayoutType(parent, XUI_LAYOUT_MANUAL)) &&
		OK(xuiWidgetSetRect(parent, (xui_rect_t){19, 27, 420, 330})));
	REQUIRE(OK(xuiCodeEditCreate(context, &editor, &desc)) && OK(xuiWidgetAddChild(parent, editor)) &&
		OK(xuiWidgetSetRect(editor, (xui_rect_t){31, 23, 300, 200})) &&
		OK(xuiCodeEditSetDefaultMargins(editor, 0, 0, 0, 0)) &&
		OK(xuiCodeMarginModelAdd(xuiCodeEditGetMargins(editor), &margin)) &&
		OK(xuiWidgetSetInlineStyle(editor, styles, sizeof(styles) / sizeof(styles[0]))));
	REQUIRE(OK(xuiCodeMarginModelGetTotalWidth(xuiCodeEditGetMargins(editor), &margin_total)) && margin_total >= MARGIN_WIDTH);
	hbar = xuiCodeEditGetHScrollBarWidget(editor);
	vbar = xuiCodeEditGetVScrollBarWidget(editor);
	REQUIRE(hbar && vbar);

	for (int i = 0; i < 3; ++i) {
		xui_rect_t content, world, expected, caret, painted, clip_edge, bar;
		xui_scroll_model_t scroll;
		xui_surface cache;
		xui_code_edit_text_hit_t hit = {0};
		xui_code_diagnostic_hit_t diagnostic_hit = {0};
		xui_code_diagnostic_t diagnostic = {.iSize = sizeof(diagnostic), .tRange = {(int)sizeof(line), (int)sizeof(line) + 5},
			.iSeverity = XUI_CODE_DIAGNOSTIC_ERROR, .sMessage = "padding diagnostic"};
		float h, max_y, scroll_y;
		int start, end, minimap_y;
		phase = i == 0 ? "zero padding" : i == 1 ? "asymmetric padding" : "changed padding";
		REQUIRE(OK(xuiWidgetSetPadding(editor, paddings[i])) && OK(xuiCodeEditSetMinimap(editor, 0, 0)) &&
			OK(xuiLayout(context)) && OK(xuiEditSetSelection(editor, sizeof(line), sizeof(line))) &&
			OK(xuiCodeEditSetScroll(editor, 0, 0)));
		probe.paint_count[0] = probe.paint_count[1] = 0;
		saw_glyphs = glyph_clipped = 0;
		REQUIRE(OK(xuiRenderPrepare(context)) && OK(xuiCodeEditGetScrollSnapshot(editor, &scroll)) &&
			OK(xuiCodeEditGetOffsetRect(editor, sizeof(line), &caret)));
		content = xuiWidgetGetContentRect(editor);
		world = xuiWidgetGetWorldRect(editor);
		expected = (xui_rect_t){content.fX, content.fY, content.fW - BAR, content.fH - BAR};
		rect("scroll viewport", scroll.tViewportRect, expected);
		CHECK(xuiWidgetGetVisible(hbar) && xuiWidgetGetVisible(vbar));
		rect("horizontal scrollbar", xuiWidgetGetRect(hbar), (xui_rect_t){content.fX,
			content.fY + expected.fH, expected.fW, BAR});
		rect("vertical scrollbar", xuiWidgetGetRect(vbar), (xui_rect_t){content.fX + expected.fW,
			content.fY, BAR, expected.fH});
		cache = xuiWidgetGetCacheSurface(editor, xuiWidgetGetStateId(editor));
		REQUIRE(cache && probe.paint_count[0] && probe.paint_count[1]);
		h = caret.fH;
		painted = (xui_rect_t){content.fX + margin_total - MARGIN_WIDTH, content.fY + 4 + h, MARGIN_WIDTH, h};
		rect("gutter callback paint", probe.paint[1], painted);
		rect("background paint", xuiTestSurfaceGetLastRectFillColorRect(cache, background), content);
		rect("gutter background", xuiTestSurfaceGetLastRectFillColorRect(cache, gutter),
			(xui_rect_t){content.fX, content.fY, margin_total, expected.fH});
		rect("current-line paint", xuiTestSurfaceGetLastRectFillColorRect(cache, active),
			(xui_rect_t){content.fX + margin_total, painted.fY, expected.fW - margin_total, h});
		CHECK(saw_glyphs && glyph_clipped && glyph_box.fX == content.fX + margin_total + 4 &&
			glyph_box.fY >= content.fY + 4 && glyph_box.fY < painted.fY);
		rect("body glyph clip", glyph_clip, (xui_rect_t){content.fX + margin_total, content.fY,
			expected.fW - margin_total, expected.fH});
		rect("offset rect", caret, (xui_rect_t){world.fX + content.fX + margin_total + 4,
			world.fY + painted.fY, 2, h});
		CHECK(OK(xuiCodeEditHitTestText(editor, world.fX + content.fX + margin_total + 5,
			world.fY + painted.fY + 1, &hit)));
		CHECK(hit.bInsideText && hit.iByteOffset == (int)sizeof(line) && hit.iLine == 1);
		CHECK(hit.tLineRect.fX == world.fX + content.fX + margin_total + 4 && hit.tLineRect.fY == world.fY + painted.fY);
		REQUIRE(OK(xuiCodeEditApplyDiagnostics(editor, xuiCodeDocumentGetVersion(xuiCodeEditGetDocument(editor)), &diagnostic, 1)));
		CHECK(OK(xuiCodeEditHitTestDiagnostic(editor, world.fX + content.fX + margin_total + 5,
			world.fY + painted.fY + 1, &diagnostic_hit)));
		probe.event_count = 0;
		click(context, world.fX + content.fX + margin_total - 2, world.fY + painted.fY + 1, NULL);
		CHECK(probe.event_count == 1 && probe.line == 1);
		painted.fX += world.fX;
		painted.fY += world.fY;
		rect("gutter event rect", probe.event, painted);
		click(context, world.fX + content.fX + margin_total + 5, painted.fY + 1, editor);
		CHECK(OK(xuiEditGetSelection(editor, &start, &end)) && start == (int)sizeof(line) && end == start);

		if (i != 0) {
			CHECK(xuiQueryCursor(context, (int)world.fX + 2, (int)(painted.fY + 1)) == XUI_CURSOR_ARROW);
			probe.event_count = 0;
			click(context, world.fX + 2, painted.fY + 1, NULL);
			CHECK(!probe.event_count && OK(xuiEditGetSelection(editor, &start, &end)) && start == (int)sizeof(line) && end == start);
			CHECK(OK(xuiCodeEditHitTestText(editor, world.fX + content.fX + margin_total + 5,
				world.fY + content.fY - 2, &hit)) && !hit.bInsideText && hit.iLine == 0);
			probe.clipped = 0;
			REQUIRE(OK(xuiCodeEditSetScroll(editor, 0, 4 + floorf(h / 2))) && OK(xuiRenderPrepare(context)));
			clip_edge = probe.clip;
			CHECK(probe.clipped && clip_edge.fY == content.fY && clip_edge.fY + clip_edge.fH <= content.fY + expected.fH);
		}

		REQUIRE(OK(xuiCodeEditSetScroll(editor, 0, 0)) && OK(xuiCodeEditSetMinimap(editor, 1, MINIMAP_WIDTH)) &&
			OK(xuiRenderPrepare(context)) && OK(xuiCodeEditGetScrollSnapshot(editor, &scroll)) &&
			OK(xuiScrollModelGetMaxOffset(&scroll, NULL, &max_y)) && max_y > 0);
		expected = (xui_rect_t){content.fX + content.fW - MINIMAP_WIDTH, content.fY, MINIMAP_WIDTH, content.fH};
		rect("minimap getter", xuiCodeEditGetMinimapRect(editor), expected);
		cache = xuiWidgetGetCacheSurface(editor, xuiWidgetGetStateId(editor));
		REQUIRE(cache);
		rect("minimap paint", xuiTestSurfaceGetLastRectFillColorRect(cache, minimap), expected);
		bar = xuiWidgetGetRect(hbar);
		CHECK(xuiWidgetGetVisible(hbar) && !xuiWidgetGetVisible(vbar) && bar.fX + bar.fW == expected.fX);
		CHECK(xuiQueryCursor(context, (int)(world.fX + expected.fX - 3),
			(int)(world.fY + expected.fY + 10)) == XUI_CURSOR_IBEAM);
		CHECK(xuiQueryCursor(context, (int)(world.fX + expected.fX + expected.fW - 2),
			(int)(world.fY + expected.fY + 10)) == XUI_CURSOR_ARROW);
		minimap_y = expected.fH / 4;
		click(context, world.fX + expected.fX + expected.fW - 2, world.fY + expected.fY + minimap_y, editor);
		CHECK(OK(xuiCodeEditGetScroll(editor, NULL, &scroll_y)) &&
			fabsf(scroll_y - max_y * ((float)minimap_y / expected.fH)) < 0.01f);
		printf("%s: body, gutter, bars, diagnostic and minimap checked\n", phase);
		if (i == 0 && failures) return 1;
	}
	/* Reserving space for one bar or the minimap must not create overflow on the other axis. */
	for (int i = 0; i < 3; ++i) {
		phase = i == 0 ? "only horizontal" : i == 1 ? "only vertical" : "minimap only";
		const char* rows = i == 0 ? line : "a\nb\nc\nd\ne\nf\ng\nh\ni\nj\nk\nl\n";
		xui_scroll_model_t scroll;
		float max_x, max_y;
		REQUIRE(OK(xuiCodeEditSetMinimap(editor, i == 2, MINIMAP_WIDTH)) &&
			OK(xuiCodeEditSetText(editor, rows)) && OK(xuiLayout(context)) &&
			OK(xuiCodeEditGetScrollSnapshot(editor, &scroll)) &&
			OK(xuiScrollModelGetMaxOffset(&scroll, &max_x, &max_y)));
		xui_rect_t area = xuiWidgetGetContentRect(editor);
		if (i == 2) area.fW -= MINIMAP_WIDTH;
		if (i == 1) area.fW -= BAR;
		if (i == 0) area.fH -= BAR;
		rect("viewport", xuiScrollModelGetViewport(&scroll), area);
		CHECK(xuiWidgetGetVisible(hbar) == (i == 0) && xuiWidgetGetVisible(vbar) == (i == 1));
		CHECK((max_x > 0) == (i == 0) && (max_y > 0) == (i != 0));
	}
	xuiDestroy(context);
	proxy.hooks.fontDestroy(&proxy.hooks, font);
	printf("CodeEdit padding: %d mismatches\n", failures);
	return failures ? 2 : 0;
}
