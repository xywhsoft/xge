#include "xui.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>

enum { STEP_INHERITED, STEP_FIXED, STEP_NUMBER, TAG_INHERITED, TAG_FIXED,
	EDIT_INHERITED, EDIT_FIXED, EDIT_PLACEHOLDER, TEXT_COUNT };
static const char* const texts[TEXT_COUNT] = {
	"Inherited step", "Fixed step", "2", "inherit-chip", "fixed-chip", "Draft", "Keep", "Placeholder"
};

typedef struct observation_t {
	xui_font font;
	int count;
	int mixed;
} observation_t;

static observation_t drawn[TEXT_COUNT], measured[TEXT_COUNT];
static xui_draw_text_proc base_draw;
static xui_text_measure_proc base_measure;
static const char* suite;
static const char* phase;
static int checks, failures;

#define CHECK(expr) do { \
	++checks; \
	if (!(expr)) { \
		++failures; \
		printf("%s / %s, line %d: %s\n", suite, phase, __LINE__, #expr); \
	} \
} while (0)

static void observe(observation_t* out, const xui_text_item_t* item)
{
	const char* text = item->sText;
	size_t length = item->iTextSize < 0 ? strlen(item->sText) : (size_t)item->iTextSize;
	/* The arrow mode prefixes its first title with "1.". */
	if (length > 2 && memcmp(text, "1.", 2) == 0) {
		text += 2;
		length -= 2;
	}
	for (int i = 0; i < TEXT_COUNT; ++i) {
		if (strlen(texts[i]) == length && memcmp(texts[i], text, length) == 0) {
			if (out[i].count && out[i].font != item->pFont) out[i].mixed = 1;
			out[i].font = item->pFont;
			++out[i].count;
			break;
		}
	}
}

static int track_draw(xui_proxy proxy, xui_draw_context draw, const xui_text_item_t* item,
	xui_rect_t rect, uint32_t color, uint32_t flags)
{
	int result = base_draw(proxy, draw, item, rect, color, flags);
	if (result == XUI_OK && item && item->sText) observe(drawn, item);
	return result;
}

static int track_measure(xui_proxy proxy, const xui_text_item_t* item, xui_vec2_t* size)
{
	int result = base_measure(proxy, item, size);
	if (result == XUI_OK && item && item->sText) observe(measured, item);
	return result;
}

static int saw(const observation_t* out, int which, xui_font font)
{
	return out[which].count > 0 && !out[which].mixed && out[which].font == font;
}

typedef struct fixture_t {
	xui_test_proxy_state_t proxy;
	xui_context context;
	xui_widget root;
	xui_font a, b, style;
} fixture_t;

static int init(fixture_t* f, int with_default)
{
	const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xuiTestProxyInit(&f->proxy);
	base_draw = f->proxy.tProxy.drawText;
	base_measure = f->proxy.tProxy.textMeasure;
	f->proxy.tProxy.drawText = track_draw;
	f->proxy.tProxy.textMeasure = track_measure;
	return xuiCreateEx(&desc, &f->context) == XUI_OK &&
		xuiSetProxy(f->context, &f->proxy.tProxy) == XUI_OK &&
		xuiInputViewport(f->context, 760, 300) == XUI_OK &&
		f->proxy.tProxy.fontLoadMemory(&f->proxy.tProxy, &f->a, "a", 1, 16, XUI_FONT_FORMAT_TTF) == XUI_OK &&
		f->proxy.tProxy.fontLoadMemory(&f->proxy.tProxy, &f->b, "b", 1, 36, XUI_FONT_FORMAT_TTF) == XUI_OK &&
		f->proxy.tProxy.fontLoadMemory(&f->proxy.tProxy, &f->style, "style", 5, 56, XUI_FONT_FORMAT_TTF) == XUI_OK &&
		(!with_default || xuiSetDefaultFont(f->context, f->a) == XUI_OK) &&
		xuiRegisterFont(f->context, "audit-style", f->style) == XUI_OK &&
		xuiWidgetCreate(f->context, &f->root) == XUI_OK &&
		xuiWidgetSetRect(f->root, (xui_rect_t){0, 0, 760, 300}) == XUI_OK &&
		xuiSetRootWidget(f->context, f->root) == XUI_OK;
}

static void cleanup(fixture_t* f)
{
	if (f->context) xuiDestroy(f->context);
	if (f->a) f->proxy.tProxy.fontDestroy(&f->proxy.tProxy, f->a);
	if (f->b) f->proxy.tProxy.fontDestroy(&f->proxy.tProxy, f->b);
	if (f->style) f->proxy.tProxy.fontDestroy(&f->proxy.tProxy, f->style);
}

static void prepare(fixture_t* f)
{
	memset(drawn, 0, sizeof(drawn));
	memset(measured, 0, sizeof(measured));
	/* Let render preparation detect and run layout; do not force a cache rebuild. */
	CHECK(xuiRenderPrepare(f->context) == XUI_OK);
}

static int attach(fixture_t* f, xui_widget widget, float x)
{
	return xuiWidgetSetRect(widget, (xui_rect_t){x, 10, 320, 110}) == XUI_OK &&
		xuiWidgetAddChild(f->root, widget) == XUI_OK;
}

static int step_create(fixture_t* f, xui_widget* widget, int mode, int fixed)
{
	const char* titles[] = {texts[fixed ? STEP_FIXED : STEP_INHERITED], ""};
	const xui_step_bar_desc_t desc = {.iSize = sizeof(desc), .iStyle = mode,
		.ppTitles = titles, .iStepCount = fixed ? 1 : 2, .pFont = fixed ? f->a : NULL};
	return xuiStepBarCreate(f->context, widget, &desc) == XUI_OK &&
		attach(f, *widget, fixed ? 370 : 10);
}

static int tag_create(fixture_t* f, xui_widget* widget, int fixed, int placeholder)
{
	const char* tags[] = {texts[fixed ? TAG_FIXED : TAG_INHERITED]};
	const xui_tag_input_desc_t desc = {.iSize = sizeof(desc), .ppTags = tags, .iTagCount = 1,
		.sText = placeholder ? "" : texts[fixed ? EDIT_FIXED : EDIT_INHERITED],
		.sPlaceholder = texts[EDIT_PLACEHOLDER], .pFont = fixed ? f->a : NULL};
	return xuiTagInputCreate(f->context, widget, &desc) == XUI_OK &&
		attach(f, *widget, fixed ? 370 : 10);
}

static xui_vec2_t measure(xui_widget widget)
{
	xui_vec2_t size = {0};
	CHECK(xuiWidgetMeasureContent(widget, (xui_vec2_t){320, 200}, &size) == XUI_OK);
	return size;
}

static int style_font(xui_widget widget, const char* name)
{
	const xui_style_property_t prop = {.iSize = sizeof(prop), .sName = "font.name",
		.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_STRING, .sText = name}};
	return xuiWidgetSetInlineStyle(widget, name != NULL ? &prop : NULL, name != NULL);
}

static void step_case(const char* name, int mode)
{
	fixture_t f = {0};
	xui_widget inherited = NULL, fixed = NULL;
	int ready, before = failures;
	suite = name;
	phase = "initial default A";
	ready = init(&f, 1) && step_create(&f, &inherited, mode, 0) && step_create(&f, &fixed, mode, 1);
	CHECK(ready);
	if (!ready) goto done;
	prepare(&f);
	CHECK(saw(drawn, STEP_INHERITED, f.a) && saw(drawn, STEP_FIXED, f.a));
	if (mode != XUI_STEP_BAR_STYLE_ARROW) CHECK(saw(drawn, STEP_NUMBER, f.a));
	CHECK(xuiWidgetGetCacheSurface(inherited, 0) && xuiWidgetGetCacheSurface(fixed, 0));
	xui_vec2_t initial = measure(inherited);
	CHECK(initial.fX > 0 && initial.fY > 0);

	phase = "default A to B";
	CHECK(xuiSetDefaultFont(f.context, f.b) == XUI_OK);
	prepare(&f);
	CHECK(saw(drawn, STEP_INHERITED, f.b) && drawn[STEP_FIXED].count == 0);
	CHECK(xuiStepBarGetFont(inherited) == f.b && xuiStepBarGetFont(fixed) == f.a);
	if (mode != XUI_STEP_BAR_STYLE_ARROW) CHECK(saw(drawn, STEP_NUMBER, f.b));
	xui_vec2_t size = measure(inherited);
	CHECK(size.fX == initial.fX && size.fY == initial.fY);

	phase = "style overrides explicit A";
	CHECK(style_font(fixed, "audit-style") == XUI_OK);
	prepare(&f);
	CHECK(saw(drawn, STEP_FIXED, f.style));
	CHECK(style_font(fixed, NULL) == XUI_OK);
	prepare(&f);
	CHECK(saw(drawn, STEP_FIXED, f.a));

	phase = "reset fixed to inherit B, then change to A";
	CHECK(xuiStepBarSetFont(fixed, NULL) == XUI_OK);
	prepare(&f);
	CHECK(saw(drawn, STEP_FIXED, f.b));
	CHECK(xuiSetDefaultFont(f.context, f.a) == XUI_OK);
	prepare(&f);
	CHECK(saw(drawn, STEP_INHERITED, f.a) && saw(drawn, STEP_FIXED, f.a));
done:
	cleanup(&f);
	printf("%s: %d failures\n", name, failures - before);
}

static void tag_case(void)
{
	fixture_t f = {0};
	xui_widget inherited = NULL, fixed = NULL, child, fixed_child;
	xui_rect_t chip_a, editor_a, caret_a, fixed_a;
	xui_vec2_t size_a, fixed_size_a;
	int start, end, ready, before = failures;
	suite = "TagInput";
	phase = "initial default A";
	ready = init(&f, 1) && tag_create(&f, &inherited, 0, 0) && tag_create(&f, &fixed, 1, 0) &&
		(child = xuiTagInputGetInputWidget(inherited)) != NULL &&
		(fixed_child = xuiTagInputGetInputWidget(fixed)) != NULL;
	CHECK(ready);
	if (!ready) goto done;
	CHECK(xuiEditSetSelection(inherited, 1, 3) == XUI_OK);
	prepare(&f);
	CHECK(saw(drawn, TAG_INHERITED, f.a) && saw(drawn, EDIT_INHERITED, f.a));
	CHECK(saw(drawn, TAG_FIXED, f.a) && saw(drawn, EDIT_FIXED, f.a));
	chip_a = xuiTagInputGetTagRect(inherited, 0);
	editor_a = xuiWidgetGetRect(child);
	caret_a = xuiEditGetCaretRect(inherited);
	fixed_a = xuiTagInputGetTagRect(fixed, 0);
	size_a = measure(inherited);
	fixed_size_a = measure(fixed);
	CHECK(chip_a.fW > 0 && editor_a.fH > 0 && caret_a.fX > 0);

	phase = "default A to B";
	CHECK(xuiSetDefaultFont(f.context, f.b) == XUI_OK);
	prepare(&f);
	CHECK(xuiTagInputGetFont(inherited) == f.b && xuiTagInputGetFont(fixed) == f.a);
	CHECK(saw(measured, TAG_INHERITED, f.b));
	CHECK(saw(drawn, TAG_INHERITED, f.b) && saw(drawn, EDIT_INHERITED, f.b));
	CHECK(drawn[TAG_FIXED].count == 0 && drawn[EDIT_FIXED].count == 0);
	CHECK(xuiInputGetFont(child) == f.b && xuiInputGetFont(fixed_child) == f.a);
	CHECK(xuiTagInputGetTagRect(inherited, 0).fW > chip_a.fW &&
		xuiTagInputGetTagRect(fixed, 0).fW == fixed_a.fW);
	CHECK(xuiWidgetGetRect(child).fH > editor_a.fH && xuiEditGetCaretRect(inherited).fX > caret_a.fX);
	xui_vec2_t size_b = measure(inherited);
	CHECK(size_b.fY > size_a.fY && measure(fixed).fY == fixed_size_a.fY);
	printf("TagInput A to B: chip width %d -> %d, editor height %d -> %d, caret x %d -> %d, measured height %.0f -> %.0f\n",
		chip_a.fW, xuiTagInputGetTagRect(inherited, 0).fW, editor_a.fH, xuiWidgetGetRect(child).fH,
		caret_a.fX, xuiEditGetCaretRect(inherited).fX, size_a.fY, size_b.fY);
	CHECK(xuiEditGetSelection(inherited, &start, &end) == XUI_OK && start == 1 && end == 3 &&
		strcmp(xuiInputGetText(child), texts[EDIT_INHERITED]) == 0);

	phase = "same default keeps warm caches";
	CHECK(xuiSetDefaultFont(f.context, f.b) == XUI_OK);
	prepare(&f);
	CHECK(drawn[TAG_INHERITED].count == 0 && drawn[EDIT_INHERITED].count == 0 &&
		drawn[TAG_FIXED].count == 0 && drawn[EDIT_FIXED].count == 0);

	phase = "style overrides explicit A";
	CHECK(style_font(fixed, "audit-style") == XUI_OK);
	prepare(&f);
	CHECK(saw(measured, TAG_FIXED, f.style));
	CHECK(saw(drawn, TAG_FIXED, f.style) && saw(drawn, EDIT_FIXED, f.style));
	CHECK(xuiTagInputGetTagRect(fixed, 0).fW > fixed_a.fW);
	CHECK(style_font(fixed, NULL) == XUI_OK);
	prepare(&f);
	CHECK(saw(drawn, TAG_FIXED, f.a) && saw(drawn, EDIT_FIXED, f.a));
	CHECK(xuiTagInputGetTagRect(fixed, 0).fW == fixed_a.fW);

	phase = "reset fixed to inherit B, then change to A";
	CHECK(xuiTagInputSetFont(fixed, NULL) == XUI_OK);
	prepare(&f);
	CHECK(saw(drawn, TAG_FIXED, f.b) && saw(drawn, EDIT_FIXED, f.b));
	CHECK(xuiSetDefaultFont(f.context, f.a) == XUI_OK);
	prepare(&f);
	CHECK(saw(drawn, TAG_INHERITED, f.a) && saw(drawn, EDIT_INHERITED, f.a));
	CHECK(saw(drawn, TAG_FIXED, f.a) && saw(drawn, EDIT_FIXED, f.a));
	CHECK(xuiInputGetFont(fixed_child) == f.a && xuiTagInputGetTagRect(fixed, 0).fW == fixed_a.fW);

	phase = "pin current default through the setter or a named style";
	CHECK(xuiRegisterFont(f.context, "audit-current", f.a) == XUI_OK);
	CHECK(xuiTagInputSetFont(inherited, f.a) == XUI_OK);
	CHECK(style_font(fixed, "audit-current") == XUI_OK);
	prepare(&f);
	CHECK(xuiSetDefaultFont(f.context, f.b) == XUI_OK);
	CHECK(xuiInputGetFont(child) == f.a && xuiInputGetFont(fixed_child) == f.a);
	prepare(&f);
	CHECK(xuiTagInputGetTagRect(inherited, 0).fW == chip_a.fW &&
		xuiTagInputGetTagRect(fixed, 0).fW == fixed_a.fW);
	CHECK(!saw(drawn, EDIT_INHERITED, f.b) && !saw(drawn, EDIT_FIXED, f.b));

	phase = "clear the overrides and inherit again";
	CHECK(xuiTagInputSetFont(inherited, NULL) == XUI_OK);
	CHECK(style_font(fixed, NULL) == XUI_OK);
	prepare(&f);
	CHECK(xuiInputGetFont(child) == f.b && xuiInputGetFont(fixed_child) == f.b);
	CHECK(saw(drawn, TAG_INHERITED, f.b) && saw(drawn, EDIT_INHERITED, f.b));
	CHECK(saw(drawn, TAG_FIXED, f.b) && saw(drawn, EDIT_FIXED, f.b));
	CHECK(xuiSetDefaultFont(f.context, f.a) == XUI_OK);
	CHECK(xuiInputGetFont(child) == f.a && xuiInputGetFont(fixed_child) == f.a);
	prepare(&f);
	CHECK(xuiEditGetSelection(inherited, &start, &end) == XUI_OK && start == 1 && end == 3 &&
		strcmp(xuiInputGetText(child), texts[EDIT_INHERITED]) == 0);
done:
	cleanup(&f);
	printf("TagInput: %d failures\n", failures - before);
}

static void late_case(void)
{
	fixture_t f = {0};
	xui_widget step = NULL, tag = NULL;
	int ready, before = failures;
	suite = "Late default";
	phase = "no default";
	ready = init(&f, 0) && step_create(&f, &step, XUI_STEP_BAR_STYLE_ARROW, 0) && tag_create(&f, &tag, 0, 1);
	CHECK(ready);
	if (!ready) goto done;
	CHECK(xuiWidgetSetRect(tag, (xui_rect_t){370, 10, 320, 110}) == XUI_OK);
	CHECK(xuiGetDefaultFont(f.context) == NULL);
	prepare(&f);
	CHECK(drawn[STEP_INHERITED].count == 0 && drawn[TAG_INHERITED].count == 0 &&
		drawn[EDIT_PLACEHOLDER].count == 0);
	xui_vec2_t size = measure(tag);
	xui_rect_t chip = xuiTagInputGetTagRect(tag, 0);
	CHECK(chip.fW > 0);

	phase = "install first default B";
	CHECK(xuiSetDefaultFont(f.context, f.b) == XUI_OK);
	prepare(&f);
	CHECK(saw(drawn, STEP_INHERITED, f.b));
	CHECK(saw(measured, TAG_INHERITED, f.b) && saw(drawn, TAG_INHERITED, f.b) &&
		saw(drawn, EDIT_PLACEHOLDER, f.b));
	CHECK(xuiInputGetFont(xuiTagInputGetInputWidget(tag)) == f.b);
	CHECK(xuiTagInputGetTagRect(tag, 0).fW > chip.fW && measure(tag).fY > size.fY);
done:
	cleanup(&f);
	printf("Late default: %d failures\n", failures - before);
}

int main(void)
{
	step_case("StepBar arrow", XUI_STEP_BAR_STYLE_ARROW);
	step_case("StepBar dot", XUI_STEP_BAR_STYLE_DOT);
	step_case("StepBar vertical", XUI_STEP_BAR_STYLE_VERTICAL);
	tag_case();
	late_case();
	printf("xui_tag_step_default_font_test: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
