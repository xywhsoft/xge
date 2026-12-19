/* Run interactively, or use --capture output.png font.ttf 125 dark. */
#include "xge.h"
#include "xui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TRY(expr) do { int rc_ = (expr); if (rc_ != XUI_OK) { \
	fprintf(stderr, "%s:%d: %s returned %d\n", __FILE__, __LINE__, #expr, rc_); return rc_; \
} } while (0)

enum { W = 736, H = 536 };
static xui_context ui;
static xui_font font;
static xui_widget root, curve, loading[2], progress[3], modes[3];
static xui_surface target;
static uint32_t paper, ink, sub, field, border, accent, track;
static int frames, frameLimit;
static float elapsed;

static int place(xui_widget widget, int x, int y, int width, int height)
{
	TRY(xuiWidgetAddChild(root, widget));
	return xuiWidgetSetRect(widget, (xui_rect_t){x, y, width, height});
}

static int label(const char* text, int x, int y, int width, uint32_t color, int center)
{
	xui_widget widget;
	xui_label_desc_t desc = {.iSize = sizeof(desc), .sText = text, .pFont = font,
		.iTextColor = color, .iTextFlags = XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP |
		(center ? XUI_TEXT_ALIGN_CENTER : XUI_TEXT_ALIGN_LEFT)};
	TRY(xuiLabelCreate(ui, &widget, &desc));
	return place(widget, x, y, width, 24);
}

/* The host owns command conflicts. Neither input registers or removes a binding. */
static int validate(xui_widget widget, xui_hotkey_value_t old, xui_hotkey_value_t value,
	char* reason, size_t capacity, void* user)
{
	(void)widget; (void)old; (void)user;
	if (value.iKey != 'S' || value.iModifiers != XUI_MOD_CTRL) return 1;
	snprintf(reason, capacity, "已用于保存");
	return 0;
}

static void selectMode(xui_widget button, void* user)
{
	(void)user;
	for (int i = 0; i < 3; ++i) {
		int active = modes[i] == button;
		if (active) xuiCurveEditorSetInterpolation(curve, i);
		xuiButtonSetColors(modes[i], active ? track : field, track, border, track, border);
		xuiButtonSetBorder(modes[i], 1, active ? accent : border);
	}
}

static int createControls(int dark)
{
	paper = dark ? 0x191e26ff : 0xf5f7faff;
	ink = dark ? 0xe5edf7ff : 0x162c44ff;
	sub = dark ? 0xacbed2ff : 0x53697fff;
	field = dark ? 0x222a35ff : 0xffffffff;
	border = dark ? 0x47586dff : 0xbacbdbff;
	accent = dark ? 0x69b5ffff : 0x1b70cfff;
	track = dark ? 0x34465aff : 0xdbe8f5ff;
	xui_theme_t theme;
	xuiThemeDefault(&theme);
	theme.iPanelColor = field;
	theme.iTextColor = ink;
	theme.iBorderColor = border;
	theme.iAccentColor = accent;
	TRY(xuiSetTheme(ui, &theme));
	TRY(xuiWidgetCreate(ui, &root));
	TRY(xuiSetRootWidget(ui, root));
	TRY(xuiWidgetSetRect(root, (xui_rect_t){0, 0, W, H}));

	TRY(label("HotKeyInput", 24, 14, 132, ink, 0));
	TRY(label("Ctrl + S 已用于保存", 534, 14, 178, sub, 1));
	for (int i = 0; i < 2; ++i) {
		xui_hotkey_input_desc_t desc = {.iSize = sizeof(desc), .pFont = font,
			.tValue = {i ? 'P' : 'K', i ? XUI_MOD_CTRL | XUI_MOD_SHIFT : XUI_MOD_CTRL},
			.iDisplayMode = i, .fRadius = i ? 6 : 0};
		xui_widget key;
		TRY(xuiHotKeyInputCreate(ui, &key, &desc));
		TRY(xuiHotKeyInputSetValidator(key, validate, NULL));
		TRY(place(key, 24 + i*352, 46, 336, 38));
	}

	TRY(label("CurveEditor", 24, 104, 110, ink, 0));
	TRY(label("粒子透明度", 139, 104, 148, sub, 0));
	static const xui_curve_key_t keys[] = {
		{1, 0, .10f, 2.7f, 2.7f}, {2, .29f, .80f, .7f, .7f},
		{3, .64f, .49f, -.2f, -.2f}, {4, 1, .86f, 1.9f, 1.9f}
	};
	xui_curve_editor_desc_t editor = {.iSize = sizeof(editor), .pFont = font,
		.iPreset = XUI_CURVE_PRESET_PARTICLE, .iInterpolation = XUI_CURVE_HERMITE,
		.pKeys = keys, .iCount = 4, .fLineWidth = 2.4f};
	TRY(xuiCurveEditorCreate(ui, &curve, &editor));
	TRY(xuiCurveEditorSetLimits(curve, (xui_curve_limits_t){{0,1,0,1},8}));
	TRY(xuiCurveEditorSetSelectedKey(curve, 2));
	xui_curve_colors_t colors;
	TRY(xuiCurveEditorGetColors(curve, &colors));
	colors.iText = sub;
	colors.iGrid = dark ? 0x36404eff : 0xe4ebf2ff;
	TRY(xuiCurveEditorSetColors(curve, &colors));
	TRY(place(curve, 24, 140, W-48, 210));
	static const char* const names[] = {"线性", "阶梯", "Hermite"};
	for (int i = 0; i < 3; ++i) {
		xui_button_desc_t button = {.iSize = sizeof(button), .sText = names[i], .pFont = font,
			.iTextColor = ink, .iTextFlags = XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP};
		TRY(xuiButtonCreate(ui, &modes[i], &button));
		TRY(xuiButtonSetClick(modes[i], selectMode, NULL));
		TRY(place(modes[i], 466 + 82*i, 101, 82, 30));
	}
	selectMode(modes[2], NULL);

	TRY(label("Loading", 24, 368, 184, ink, 0));
	TRY(label("CircularProgress", 302, 368, 220, ink, 0));
	for (int i = 0; i < 2; ++i) {
		xui_loading_desc_t spinner = {.iSize = sizeof(spinner), .iMode = i, .fThickness = 4,
			.iTrackColor = track, .iFillColor = accent};
		TRY(xuiLoadingCreate(ui, &loading[i], &spinner));
		TRY(place(loading[i], 53 + 118*i, 417, 44, 44));
		TRY(label(i ? "点阵" : "圆弧", 22 + 118*i, 489, 106, sub, 1));
	}
	static const char* const captions[] = {"平头", "圆头", "扇形"};
	for (int i = 0; i < 3; ++i) {
		xui_circular_progress_desc_t meter = {.iSize = sizeof(meter), .fValue = 68,
			.fThickness = 8, .iCap = i == 1, .iMode = i == 2, .pFont = font,
			.iTrackColor = track, .iFillColor = accent, .iTextColor = ink,
			.sText = i == 2 ? NULL : "%.0f%%"};
		TRY(xuiCircularProgressCreate(ui, &progress[i], &meter));
		TRY(place(progress[i], 324 + 142*i, 397, 84, 84));
		TRY(label(captions[i], 310 + 142*i, 489, 112, sub, 1));
	}
	return XUI_OK;
}

static int paint(float delta)
{
	xui_rect_i_t area = {0, 0, W, H};
	TRY(xuiUpdate(ui, delta));
	TRY(xuiSurfaceClear(target, paper));
	return xuiRender(ui, target, &area, 1);
}

static int frame(void* user)
{
	(void)user;
	TRY(xgeBegin());
	TRY(xuiPumpInput(ui));
	float dt = xgeGetDelta();
	elapsed += dt;
	if (elapsed > 5) elapsed = 0;
	TRY(xuiCurveEditorSetCursorTime(curve, elapsed / 5));
	float alpha = xuiCurveEditorEvaluate(curve, elapsed / 5, 0);
	for (int i = 0; i < 3; ++i) TRY(xuiCircularProgressSetValue(progress[i], 100 * alpha));
	TRY(paint(dt));
	xgeClear(paper);
	xui_rect_t full = {0, 0, W, H};
	TRY(xuiContextXgeDrawSurface(ui, target, full, full, XUI_COLOR_WHITE, XUI_SURFACE_DRAW_SCREEN_SPACE));
	TRY(xgeEnd());
	if (frameLimit && ++frames >= frameLimit) xgeQuit();
	return XGE_OK;
}

static int capture(const char* path, int dpi)
{
	int width = W * dpi / 100, height = H * dpi / 100, stride = 4 * width;
	void* pixels = malloc((size_t)stride * height);
	if (!pixels) return XUI_ERROR_OUT_OF_MEMORY;
	xui_surface_read_extent_t size;
	int rc = xgeBegin();
	if (rc == XGE_OK) {
		rc = paint(0.15f);
		if (rc == XUI_OK) rc = xuiSurfaceReadPixels(target, pixels, stride, &size);
		if (rc == XUI_OK && (width != size.iWidth || height != size.iHeight)) rc = XUI_ERROR;
		if (rc == XUI_OK) rc = xgeImageSavePNG(path, width, height, pixels, stride);
		int end = xgeEnd();
		if (rc == XUI_OK) rc = end;
	}
	free(pixels);
	return rc;
}

static int run(int argc, char** argv, int offscreen)
{
	int dpi = offscreen ? atoi(argv[4]) : 100;
	if (dpi != 100 && dpi != 125 && dpi != 150 && dpi != 200) return XUI_ERROR_INVALID_ARGUMENT;
	TRY(xuiCreateXge(&ui));
	TRY(xuiSetRenderScale(ui, dpi / 100.0f));
	TRY(xuiInputViewport(ui, W, H));
	if (offscreen) {
		TRY(xuiContextXgeLoadFont(ui, &font, argv[3], 14, XUI_FONT_FORMAT_TTF));
		TRY(xuiSetDefaultFont(ui, font));
	}
	TRY(xuiContextXgeCreateSurfaceRGBA(ui, &target, W, H, NULL, 0,
		XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED));
	TRY(createControls(!strcmp(argv[argc-1], "dark")));
	if (offscreen) return capture(argv[2], dpi);
	if (argc > 2 && !strcmp(argv[1], "--frames")) frameLimit = atoi(argv[2]);
	return xgeRun(frame, NULL);
}

int main(int argc, char** argv)
{
	int offscreen = argc > 1 && !strcmp(argv[1], "--capture");
	if (offscreen && argc < 5) return 1;
	xge_desc_t app = {.iWidth = W, .iHeight = H, .sTitle = "XUI Controls", .iTargetFPS = 60,
		.iRunMode = offscreen ? XGE_RUN_MANUAL : XGE_RUN_GAME_LOOP,
		.iFlags = offscreen ? XGE_INIT_OFFSCREEN : XGE_INIT_WINDOW | XGE_INIT_VSYNC};
	xge_graphics_context graphics = NULL;
	if (xgeInit(&app) != XGE_OK) return 1;
	int rc = offscreen ? xgeGraphicsContextCreateOffscreenOwned(&graphics, 64, 64, NULL) : XGE_OK;
	if (rc == XGE_OK) rc = run(argc, argv, offscreen);
	if (target) xuiSurfaceReleaseChecked(target);
	if (ui) xuiDestroyChecked(ui);
	if (font) xuiFontReleaseChecked(font);
	if (graphics) xgeGraphicsContextReleaseChecked(graphics);
	xgeUnitChecked();
	if (rc != XUI_OK) fprintf(stderr, "XUI controls failed (%d)\n", rc);
	return rc != XUI_OK;
}
