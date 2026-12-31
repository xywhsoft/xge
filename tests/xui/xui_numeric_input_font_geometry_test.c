#define XRT_MODULE_ALL
#include "extlibs/xrt/xrt.h"
#include "xui_test_recorder.h"

#include <stdio.h>
#include <string.h>

static const char* phase;
static int failures;
static const char draft[] = "27.";
static xui_font shaped_font;
static xui_text_shape_proc base_shape;
static xui_draw_triangle_fill_proc base_triangle;
static const uint32_t arrow_color = XUI_COLOR_RGBA(10, 91, 176, 255);
static xui_vec2_t arrows[2][3];
static int arrow_count;

static void fail(int line, const char* expr)
{
	fprintf(stderr, "%s:%d: %s\n", phase, line, expr);
	++failures;
}

#define CHECK(expr) do { if (!(expr)) fail(__LINE__, #expr); } while (0)
#define REQUIRE(expr) do { if (!(expr)) { fail(__LINE__, #expr); goto done; } } while (0)

static int track_shape(xui_test_hooks proxy, const xui_text_item_t* item, xui_text_shape_t* shape)
{
	if (item->iTextSize == sizeof(draft) - 1 && memcmp(item->sText, draft, sizeof(draft) - 1) == 0)
		shaped_font = item->pFont;
	return base_shape(proxy, item, shape);
}

static int track_triangle(xui_test_hooks proxy, xui_draw_context draw, xui_vec2_t a, xui_vec2_t b,
	xui_vec2_t c, uint32_t color)
{
	if (color == arrow_color && arrow_count < 2) {
		arrows[arrow_count][0] = a;
		arrows[arrow_count][1] = b;
		arrows[arrow_count++][2] = c;
	}
	return base_triangle(proxy, draw, a, b, c, color);
}

static int contains(xui_rect_t rect, xui_vec2_t point)
{
	return point.fX >= rect.fX && point.fX < rect.fX + rect.fW &&
		point.fY >= rect.fY && point.fY < rect.fY + rect.fH;
}

static int click(xui_context context, int x, int y)
{
	int status = xuiInputPointerMove(context, x, y, 0);
	if (status == XUI_OK) status = xuiDispatchPendingEvents(context);
	if (status == XUI_OK) status = xuiInputPointerDown(context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if (status == XUI_OK) status = xuiDispatchPendingEvents(context);
	if (status == XUI_OK) status = xuiInputPointerUp(context, x, y, XUI_POINTER_BUTTON_LEFT, 0);
	return status == XUI_OK ? xuiDispatchPendingEvents(context) : status;
}

int main(void)
{
	const xui_context_desc_t context_desc = {.iSize = sizeof(context_desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_numeric_input_desc_t numeric_desc = {.iSize = sizeof(numeric_desc), .fMax = 100,
		.fValue = 5, .fStep = 1, .iPrecision = 1, .bSpinnerVisible = 1};
	const xui_style_property_t named_font = {.iSize = sizeof(named_font), .sName = "font.name",
		.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_STRING, .sText = "numeric-test"}};
	const xui_rect_i_t frame = {0, 0, 320, 180};
	const xui_vec2_t constraint = {320, 180};
	xui_test_recorder_t backend;
	xui_test_hooks proxy = &backend.hooks;
	xui_context context = NULL;
	xui_font a = NULL, b = NULL;
	xui_surface target = NULL;
	xui_widget root, numeric, input, menu;
	xui_vec2_t measured;
	xui_rect_t content, child, spinner, up, down, world;
	int start, end;
	float value;

	phase = "setup";
	xuiTestRecorderInit(&backend);
	xuiTestRecorderEnableRetainedText(&backend);
	base_shape = proxy->textShape;
	base_triangle = proxy->drawTriangleFill;
	proxy->textShape = track_shape;
	proxy->drawTriangleFill = track_triangle;
	REQUIRE(xuiTestCreate(proxy, &context_desc, &context) == XUI_OK);
	REQUIRE(proxy->fontLoadFile(proxy, &a, "a.ttf", 12, 0) == XUI_OK &&
		proxy->fontLoadFile(proxy, &b, "b.ttf", 36, 0) == XUI_OK &&
		xuiSetDefaultFont(context, a) == XUI_OK && xuiRegisterFont(context, "numeric-test", b) == XUI_OK);
	REQUIRE(xuiSetViewportSize(context, frame.iW, frame.iH) == XUI_OK &&
		xuiTestSurfaceCreate(&backend, &target, frame.iW, frame.iH, XUI_SURFACE_USAGE_TARGET) == XUI_OK &&
		xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK &&
		xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK &&
		xuiNumericInputCreate(context, &numeric, &numeric_desc) == XUI_OK &&
		xuiWidgetAddChild(root, numeric) == XUI_OK &&
		xuiWidgetSetRect(numeric, (xui_rect_t){20, 20, 150, 55}) == XUI_OK);
	input = xuiNumericInputGetInputWidget(numeric);
	menu = xuiNumericInputGetMenuWidget(numeric);
	REQUIRE(input && menu && xuiSetFocusWidget(context, input) == XUI_OK &&
		xuiNumericInputSetText(numeric, draft) == XUI_OK && xuiEditSetSelection(numeric, 1, 2) == XUI_OK &&
		xuiRender(context, target, &frame, 1) == XUI_OK &&
		xuiWidgetMeasureContent(numeric, constraint, &measured) == XUI_OK);
	CHECK(xuiInputGetFont(input) == a && xuiMenuGetFont(menu) == a && shaped_font == a);
	CHECK(measured.fY == 24);

	phase = "Context font A to B";
	shaped_font = NULL;
	REQUIRE(xuiSetDefaultFont(context, b) == XUI_OK);
	CHECK((xuiWidgetGetDirtyFlags(numeric) & XUI_WIDGET_DIRTY_LAYOUT) != 0);
	REQUIRE(xuiRender(context, target, &frame, 1) == XUI_OK &&
		xuiWidgetMeasureContent(numeric, constraint, &measured) == XUI_OK);
	CHECK(xuiInputGetFont(input) == b && xuiMenuGetFont(menu) == b && shaped_font == b);
	CHECK(measured.fY == 44);
	CHECK(xuiGetFocusWidget(context) == input && xuiEditGetSelection(numeric, &start, &end) == XUI_OK &&
		start == 1 && end == 2 && strcmp(xuiNumericInputGetText(numeric), draft) == 0 &&
		xuiNumericInputGetValue(numeric) == 5 && xuiNumericInputGetChangeCount(numeric) == 0 &&
		!xuiNumericInputGetError(numeric));

	phase = "explicit B pins; NULL resumes inheritance";
	REQUIRE(xuiNumericInputSetFont(numeric, b) == XUI_OK && xuiSetDefaultFont(context, a) == XUI_OK &&
		xuiRender(context, target, &frame, 1) == XUI_OK);
	CHECK(xuiNumericInputGetFont(numeric) == b && xuiInputGetFont(input) == b && xuiMenuGetFont(menu) == b);
	REQUIRE(xuiNumericInputSetFont(numeric, NULL) == XUI_OK);
	CHECK(xuiNumericInputGetFont(numeric) == NULL && xuiInputGetFont(input) == a && xuiMenuGetFont(menu) == a);
	REQUIRE(xuiSetDefaultFont(context, b) == XUI_OK && xuiRender(context, target, &frame, 1) == XUI_OK);
	CHECK(xuiInputGetFont(input) == b && xuiMenuGetFont(menu) == b);

	phase = "named font and style removal";
	REQUIRE(xuiSetDefaultFont(context, a) == XUI_OK &&
		xuiWidgetSetInlineStyle(numeric, &named_font, 1) == XUI_OK && xuiRender(context, target, &frame, 1) == XUI_OK);
	CHECK(xuiInputGetFont(input) == b && xuiMenuGetFont(menu) == b);
	REQUIRE(xuiWidgetSetInlineStyle(numeric, NULL, 0) == XUI_OK && xuiRender(context, target, &frame, 1) == XUI_OK);
	CHECK(xuiInputGetFont(input) == a && xuiMenuGetFont(menu) == a);
	REQUIRE(xuiNumericInputCommit(numeric) == XUI_OK);
	CHECK(xuiNumericInputGetValue(numeric) == 27 && !xuiNumericInputGetError(numeric));

	phase = "fractional width and odd padded height";
	REQUIRE(xuiWidgetSetPadding(numeric, (xui_thickness_t){3, 2, 5, 4}) == XUI_OK &&
		xuiNumericInputSetSpinnerWidth(numeric, 10.75f) == XUI_OK && xuiLayout(context) == XUI_OK);
	content = xuiWidgetGetContentRect(numeric);
	child = xuiWidgetGetRect(input);
	spinner = xuiNumericInputGetSpinnerRect(numeric);
	up = xuiNumericInputGetButtonRect(numeric, XUI_NUMERIC_INPUT_BUTTON_UP);
	down = xuiNumericInputGetButtonRect(numeric, XUI_NUMERIC_INPUT_BUTTON_DOWN);
	CHECK(content.fH % 2 == 1 && spinner.fW == 11 && child.fX == content.fX && child.fY == content.fY &&
		child.fH == content.fH && child.fX + child.fW == spinner.fX &&
		spinner.fX + spinner.fW == content.fX + content.fW);
	CHECK(up.fY == content.fY && up.fY + up.fH == down.fY &&
		down.fY + down.fH == content.fY + content.fH);
	world = xuiWidgetGetWorldRect(numeric);
	value = xuiNumericInputGetValue(numeric);
	REQUIRE(click(context, world.fX + content.fX + content.fW - 1, world.fY + content.fY + content.fH - 1) == XUI_OK);
	CHECK(xuiNumericInputGetValue(numeric) == value - 1);
	REQUIRE(click(context, world.fX + spinner.fX, world.fY + down.fY - 1) == XUI_OK);
	CHECK(xuiNumericInputGetValue(numeric) == value);

	phase = "styled width matches hit testing and child layout";
	const xui_style_property_t width = {.iSize = sizeof(width), .sName = "numeric_input.spinner.width",
		.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_FLOAT, .fFloat = 25.6f}};
	REQUIRE(xuiWidgetSetInlineStyle(numeric, &width, 1) == XUI_OK && xuiRender(context, target, &frame, 1) == XUI_OK);
	spinner = xuiNumericInputGetSpinnerRect(numeric);
	child = xuiWidgetGetRect(input);
	CHECK(spinner.fW == 26 && child.fX + child.fW == spinner.fX);
	REQUIRE(click(context, world.fX + spinner.fX, world.fY + down.fY) == XUI_OK);
	CHECK(xuiNumericInputGetValue(numeric) == value - 1);
	REQUIRE(xuiWidgetSetInlineStyle(numeric, NULL, 0) == XUI_OK && xuiLayout(context) == XUI_OK);
	CHECK(xuiNumericInputGetSpinnerRect(numeric).fW == 11);

	phase = "compact spinner arrow bounds";
	REQUIRE(xuiNumericInputSetSpinnerWidth(numeric, 4) == XUI_OK &&
		xuiWidgetSetRect(numeric, (xui_rect_t){20, 20, 70, 13}) == XUI_OK &&
		xuiNumericInputSetSpinnerColors(numeric, 0, 0, 0, 0, arrow_color, arrow_color) == XUI_OK &&
		xuiRender(context, target, &frame, 1) == XUI_OK);
	up = xuiNumericInputGetButtonRect(numeric, XUI_NUMERIC_INPUT_BUTTON_UP);
	down = xuiNumericInputGetButtonRect(numeric, XUI_NUMERIC_INPUT_BUTTON_DOWN);
	CHECK(arrow_count == 2);
	for (int i = 0; i < arrow_count; ++i)
		for (int j = 0; j < 3; ++j) CHECK(contains(i == 0 ? up : down, arrows[i][j]));

	phase = "only button state changes repaint the built-in frame";
	arrow_count = 0;
	REQUIRE(xuiNumericInputStep(numeric, 1) == XUI_OK && xuiRender(context, target, &frame, 1) == XUI_OK);
	CHECK(arrow_count == 0);
	REQUIRE(xuiNumericInputSetValue(numeric, 100) == XUI_OK && xuiRender(context, target, &frame, 1) == XUI_OK);
	CHECK(arrow_count == 2 && !xuiNumericInputIsButtonEnabled(numeric, XUI_NUMERIC_INPUT_BUTTON_UP));
	arrow_count = 0;
	REQUIRE(xuiNumericInputSetRange(numeric, 0, 101) == XUI_OK && xuiRender(context, target, &frame, 1) == XUI_OK);
	CHECK(arrow_count == 2 && xuiNumericInputIsButtonEnabled(numeric, XUI_NUMERIC_INPUT_BUTTON_UP));

	phase = "oversized and hidden spinner";
	REQUIRE(xuiNumericInputSetSpinnerWidth(numeric, 100) == XUI_OK && xuiLayout(context) == XUI_OK);
	content = xuiWidgetGetContentRect(numeric);
	child = xuiWidgetGetRect(input);
	spinner = xuiNumericInputGetSpinnerRect(numeric);
	CHECK(spinner.fX == content.fX && spinner.fW == content.fW && child.fW == 0);
	REQUIRE(xuiNumericInputSetSpinnerVisible(numeric, 0) == XUI_OK && xuiLayout(context) == XUI_OK);
	child = xuiWidgetGetRect(input);
	CHECK(child.fX == content.fX && child.fW == content.fW && xuiNumericInputGetSpinnerRect(numeric).fW == 0);

done:
	if (target) proxy->surfaceDestroy(proxy, target);
	if (context) xuiDestroy(context);
	if (b) proxy->fontDestroy(proxy, b);
	if (a) proxy->fontDestroy(proxy, a);
	if (!failures) puts("NumericInput font and geometry checks passed");
	return failures != 0;
}
