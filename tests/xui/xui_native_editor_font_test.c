#include "xui.h"
#include "xge.h"

#include <stdio.h>

enum { WIDTH = 512, HEIGHT = 144 };

static const char font_path[] = "res/xui/document_web/fonts/KaTeX_Typewriter-Regular.ttf";
static const char sample[] = "WWWmm000WWmm";
static const uint32_t ink = XUI_COLOR_RGBA(244, 12, 220, 255);
static int failures;
static int images;

typedef struct ink_span_t {
	int width;
	int pixels;
} ink_span_t;

static int snapshot(xui_context context, xui_surface target, ink_span_t* span)
{
	unsigned char rgba[WIDTH * HEIGHT * 4];
	int left = WIDTH, right = -1;
	int status = xuiRender(context, target, NULL, 0);
	if (status == XUI_OK) status = xuiSurfaceReadRGBA(target, rgba, WIDTH * 4);
	if (status != XUI_OK) return status;
	*span = (ink_span_t){0};
	for (int y = 0; y < HEIGHT; ++y) for (int x = 0; x < WIDTH; ++x) {
		const unsigned char* pixel = &rgba[(y * WIDTH + x) * 4];
		if (pixel[0] - pixel[1] < 24 || pixel[2] - pixel[1] < 24) continue;
		if (x < left) left = x;
		if (x > right) right = x;
		++span->pixels;
	}
	if (right >= left) span->width = right - left + 1;
	++images;
	return XUI_OK;
}

static int create_text(xui_context context, xui_widget* widget)
{
	const xui_text_edit_desc_t desc = {.iSize = sizeof(desc), .sText = sample,
		.iTextColor = ink, .iBackgroundColor = XUI_COLOR_WHITE};
	return xuiTextEditCreate(context, widget, &desc);
}

static int create_code(xui_context context, xui_widget* widget)
{
	const xui_code_edit_desc_t desc = {.iSize = sizeof(desc), .sText = sample};
	const xui_style_property_t prop = {.iSize = sizeof(prop), .sName = "codeedit.text.color",
		.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_COLOR, .iColor = ink}};
	int status = xuiCodeEditCreate(context, widget, &desc);
	if (status == XUI_OK) status = xuiCodeEditSetMinimap(*widget, 0, 0);
	if (status == XUI_OK) status = xuiWidgetSetInlineStyle(*widget, &prop, 1);
	return status;
}

static int create_terminal(xui_context context, xui_widget* widget)
{
	const xui_terminal_desc_t desc = {.iSize = sizeof(desc), .iColumns = 20, .iRows = 3,
		.iForegroundColor = ink, .iBackgroundColor = XUI_COLOR_WHITE, .iCursorColor = XUI_COLOR_WHITE};
	int status = xuiTerminalCreate(context, widget, &desc);
	if (status == XUI_OK) status = xuiTerminalWriteText(*widget, "\x1b[?25l");
	if (status == XUI_OK) status = xuiTerminalWriteText(*widget, sample);
	if (status == XUI_OK) status = xuiTerminalFlush(*widget);
	return status;
}

typedef struct editor_t {
	const char* name;
	int (*create)(xui_context, xui_widget*);
	int (*set_font)(xui_widget, xui_font);
} editor_t;

static const editor_t editors[] = {
	{"TextEdit", create_text, xuiTextEditSetFont},
	{"CodeEdit", create_code, xuiCodeEditSetFont},
	{"Terminal", create_terminal, xuiTerminalSetFont}
};

static void run_case(const editor_t* editor, float dpi, xui_context resources, xui_font small, xui_font large)
{
	xui_context_desc_t desc = {0};
	xui_context context = NULL;
	xui_widget root = NULL, widget = NULL;
	xui_surface target = NULL;
	const xui_surface_desc_t surface = {.iWidth = WIDTH, .iHeight = HEIGHT,
		.iKind = XUI_SURFACE_KIND_TEXTURE, .iFormat = XUI_SURFACE_FORMAT_RGBA8,
		.iFlags = XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	xui_theme_t theme = {.iSize = sizeof(theme)};
	ink_span_t initial, expanded, pinned, restored;
	int status;
#define TRY(expr) do { status = (expr); if (status != XUI_OK) { \
	printf("%s dpi=%.2f: %s returned %d\n", editor->name, dpi, #expr, status); \
	++failures; goto cleanup; } } while (0)
	xuiContextDescDefault(&desc);
	desc.iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED;
	TRY(xuiCreateShared(resources, &desc, &context));

	TRY(xuiSetDefaultFont(context, small));
	TRY(xuiSetViewportSize(context, WIDTH, HEIGHT));
	TRY(xuiInputViewport(context, WIDTH, HEIGHT));
	TRY(xuiSetVirtualDpi(context, dpi));
	TRY(xuiWidgetCreate(context, &root));
	TRY(xuiSetRootWidget(context, root));
	TRY(editor->create(context, &widget));
	TRY(xuiWidgetAddChild(root, widget));
	TRY(xuiWidgetSetRect(widget, (xui_rect_t){12, 12, 440, 116}));
	TRY(xuiSurfaceCreate(context, &target, &surface));
	TRY(snapshot(context, target, &initial));

	TRY(xuiGetTheme(context, &theme));
	theme.pFont = large;
	TRY(xuiSetTheme(context, &theme));
	TRY(snapshot(context, target, &expanded));

	TRY(editor->set_font(widget, large));
	TRY(xuiSetDefaultFont(context, small));
	TRY(snapshot(context, target, &pinned));

	TRY(editor->set_font(widget, NULL));
	TRY(snapshot(context, target, &restored));

	printf("%s dpi=%.2f: glyph span %d -> %d -> %d -> %d, ink pixels %d/%d/%d/%d\n",
		editor->name, dpi, initial.width, expanded.width, pinned.width, restored.width,
		initial.pixels, expanded.pixels, pinned.pixels, restored.pixels);
	if (initial.pixels <= 50 || expanded.width < initial.width + initial.width / 3 ||
		pinned.width != expanded.width || pinned.pixels != expanded.pixels ||
		restored.width != initial.width || restored.pixels != initial.pixels) {
		printf("%s dpi=%.2f: did not paint live, pinned, and restored fonts consistently\n", editor->name, dpi);
		++failures;
	}
cleanup:
	if (context != NULL) xuiDestroy(context);
	if (target != NULL) (void)xuiSurfaceReleaseChecked(target);
#undef TRY
}

static int frame(void* user)
{

	xui_context context = NULL;
	xui_font small = NULL, large = NULL;
	int* result = (int*)user;
	*result = xgeBegin();
	if (*result == XGE_OK) {
		*result = xuiCreate(&context);
		if (*result == XUI_OK) *result = xuiContextXgeLoadFont(context, &small, font_path, 14.0f, XUI_FONT_FORMAT_TTF);
		if (*result == XUI_OK) *result = xuiContextXgeLoadFont(context, &large, font_path, 24.0f, XUI_FONT_FORMAT_TTF);
		if (*result == XUI_OK) {
			for (size_t i = 0; i < sizeof(editors) / sizeof(editors[0]); ++i) {
				run_case(&editors[i], 1.0f, context, small, large);
				run_case(&editors[i], 1.5f, context, small, large);
			}
		}
		if (large != NULL) (void)xuiFontReleaseChecked(large);
		if (small != NULL) (void)xuiFontReleaseChecked(small);
		if (context) xuiDestroy(context);
		int end = xgeEnd();
		if (*result == XGE_OK) *result = end;
	}
	xgeQuit();
	return *result;
}

int main(void)
{
	xge_desc_t desc = {.iWidth = WIDTH, .iHeight = HEIGHT, .iFlags = XGE_INIT_OFFSCREEN,
		.iRunMode = XGE_RUN_GAME_LOOP, .sTitle = "xui_native_editor_font_test"};
	int result = XGE_ERROR_NOT_INITIALIZED;
	int run = xgeInit(&desc);
	if (run == XGE_OK) run = xgeRun(frame, &result);
	xgeUnit();
	printf("Native editor fonts: %d images, %d failed cases, backend=%d/%d\n", images, failures, run, result);
	return run == XGE_OK && result == XGE_OK && failures == 0 && images == 24 ? 0 : 1;
}
