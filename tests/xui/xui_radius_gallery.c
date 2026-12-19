/* Real controls, three radius settings. See run_radius_gallery.ps1.
 * The checkbox and both sliders use their own native indicator geometry. */
#include "xge.h"
#include "xui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OK(expr) do { int status_ = (expr); if (status_) { \
	fprintf(stderr, "gallery:%d %s returned %d\n", __LINE__, #expr, status_); exit(1); \
} } while (0)

enum { W = 684, H = 486 };
static unsigned char pixels[2 * H][2 * W][4];
static xui_context ui;
static xui_widget root;
static xui_font font;

static void attach(xui_widget widget, xui_rect_t rect)
{
	OK(xuiWidgetAddChild(root, widget));
	OK(xuiWidgetSetRect(widget, rect));
}

static void column(int left, const char* title, float r, int dark)
{
	uint32_t field = dark ? 0x242d42ff : 0xffffffff;
	uint32_t ink = dark ? 0xf0f4ffff : 0x273953ff;
	uint32_t edge = dark ? 0x647597ff : 0x91a5beff;
	uint32_t track = dark ? 0x414d68ff : 0xdce4efff;
	uint32_t blue = dark ? 0x427cefff : 0x2d64dfff;
	uint32_t flags = XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP;
	xui_widget label, button, toggle, input, number, combo, check, progress, slider, range;

	xui_label_desc_t ld = {.iSize = sizeof(ld), .pFont = font, .sText = title,
		.iTextColor = ink, .iTextFlags = flags};
	OK(xuiLabelCreate(ui, &label, &ld));
	attach(label, (xui_rect_t){left, 16, 156, 28});

	xui_button_desc_t bd = {.iSize = sizeof(bd), .pFont = font, .sText = "保存设置",
		.iTextColor = 0xffffffff, .iTextFlags = flags};
	OK(xuiButtonCreate(ui, &button, &bd));
	OK(xuiButtonSetColors(button, blue, blue, blue, blue, blue));
	OK(xuiButtonSetBorder(button, 0, 0));
	if (r != 0) OK(xuiButtonSetRadius(button, r));
	attach(button, (xui_rect_t){left, 60, 156, 38});

	for (int j = 0; j < 2; ++j) {
		OK(xuiToggleCreate(ui, &toggle, NULL));
		OK(xuiToggleSetChecked(toggle, j));
		OK(xuiToggleSetColors(toggle, blue, edge, edge, blue));
		OK(xuiToggleSetTrackSize(toggle, 50, 26));
		OK(xuiToggleSetThumbSize(toggle, 20));
		if (r != XUI_RADIUS_CAPSULE) OK(xuiToggleSetTrackRadius(toggle, r));
		attach(toggle, (xui_rect_t){left + 8 + 82 * j, 109, 64, 38});
	}

	OK(xuiInputCreate(ui, &input, NULL));
	OK(xuiInputSetFont(input, font));
	OK(xuiInputSetText(input, "示例文本"));
	OK(xuiInputSetColors(input, field, ink, edge, blue));
	OK(xuiInputSetRadius(input, r));
	attach(input, (xui_rect_t){left, 156, 156, 36});

	OK(xuiNumericInputCreate(ui, &number, NULL));
	OK(xuiNumericInputSetFont(number, font));
	OK(xuiNumericInputSetValue(number, 26));
	OK(xuiNumericInputSetColors(number, field, ink, edge, blue));
	OK(xuiNumericInputSetSpinnerColors(number, field, field, field, edge, ink, edge));
	OK(xuiNumericInputSetRadius(number, r));
	attach(number, (xui_rect_t){left, 207, 156, 36});

	OK(xuiComboBoxCreate(ui, &combo, NULL));
	OK(xuiComboBoxSetFont(combo, font));
	const char* modes[] = {"简体中文", "English"};
	OK(xuiComboBoxSetItems(combo, modes, 2));
	OK(xuiComboBoxSetSelected(combo, 0));
	OK(xuiComboBoxSetColors(combo, ink, ink, field, field, field, field));
	OK(xuiComboBoxSetArrowColors(combo, ink, ink));
	OK(xuiComboBoxSetButtonColors(combo, field, field, field));
	OK(xuiComboBoxSetBorderColors(combo, edge, edge, edge));
	OK(xuiComboBoxSetRadius(combo, r));
	attach(combo, (xui_rect_t){left, 258, 156, 36});

	xui_checkbox_desc_t cd = {.iSize = sizeof(cd), .pFont = font, .sText = "自动保存",
		.bChecked = 1, .iTextColor = ink, .fIndicatorSize = 22, .fGap = 10};
	OK(xuiCheckBoxCreate(ui, &check, &cd));
	OK(xuiCheckBoxSetColors(check, blue, edge, edge, blue));
	OK(xuiCheckBoxSetRadius(check, r));
	attach(check, (xui_rect_t){left + 4, 310, 150, 36});

	OK(xuiProgressCreate(ui, &progress, NULL));
	OK(xuiProgressSetRange(progress, 0, 100));
	OK(xuiProgressSetValue(progress, 62));
	OK(xuiProgressSetColors(progress, track, blue));
	OK(xuiProgressSetTrackRadius(progress, r));
	attach(progress, (xui_rect_t){left, 364, 156, 16});

	OK(xuiSliderCreate(ui, &slider, NULL));
	OK(xuiSliderSetRange(slider, 0, 100));
	OK(xuiSliderSetValue(slider, 42));
	OK(xuiSliderSetMetrics(slider, 8, 16, r));
	OK(xuiSliderSetColors(slider, track, blue, blue, blue, edge));
	attach(slider, (xui_rect_t){left, 396, 156, 28});

	OK(xuiRangeSliderCreate(ui, &range, NULL));
	OK(xuiRangeSliderSetRange(range, 0, 100));
	OK(xuiRangeSliderSetValues(range, 22, 78));
	OK(xuiRangeSliderSetMetrics(range, 8, 16));
	OK(xuiRangeSliderSetTrackRadius(range, r));
	OK(xuiRangeSliderSetColors(range, track, blue, blue, blue, edge));
	attach(range, (xui_rect_t){left, 434, 156, 28});
}

int main(int argc, char** argv)
{
	if (argc != 5) {
		fprintf(stderr, "Usage: %s output.png font-file light|dark 100|125|150|200\n", argv[0]);
		return 2;
	}
	int dark = strcmp(argv[3], "dark") == 0;
	int dpi = atoi(argv[4]);
	if ((!dark && strcmp(argv[3], "light")) || (dpi != 100 && dpi != 125 && dpi != 150 && dpi != 200))
		return 2;

	xge_desc_t app = {.iWidth = 64, .iHeight = 64, .iRunMode = XGE_RUN_MANUAL, .iFlags = XGE_INIT_OFFSCREEN};
	xge_graphics_context graphics = NULL;
	OK(xgeInit(&app));
	OK(xgeGraphicsContextCreateOffscreenOwned(&graphics, 64, 64, NULL));
	xui_context_desc_t desc;
	xuiContextDescDefault(&desc);
	desc.iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED;
	OK(xuiCreateEx(&desc, &ui));
	OK(xuiSetRenderScale(ui, dpi / 100.0f));
	OK(xuiInputViewport(ui, W, H));
	OK(xuiWidgetCreate(ui, &root));
	OK(xuiSetRootWidget(ui, root));
	OK(xuiWidgetSetRect(root, (xui_rect_t){0, 0, W, H}));
	OK(xuiContextXgeLoadFont(ui, &font, argv[2], 17, XUI_FONT_FORMAT_TTF));
	OK(xuiSetDefaultFont(ui, font));
	column(48, "直角", 0, dark);
	column(264, "圆角 6 px", 6, dark);
	column(480, "胶囊", XUI_RADIUS_CAPSULE, dark);

	xui_surface target;
	OK(xuiContextXgeCreateSurfaceRGBA(ui, &target, W, H, NULL, 0,
		XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED));
	OK(xgeBegin());
	OK(xuiUpdate(ui, 1.0f / 60));
	OK(xuiSurfaceClear(target, dark ? 0x1a2030ff : 0xf7f9fcff));
	xui_rect_i_t area = {0, 0, W, H};
	OK(xuiRender(ui, target, &area, 1));
	xui_surface_read_extent_t size;
	int stride = 2 * W * 4;
	OK(xuiSurfaceReadPixels(target, pixels, stride, &size));
	OK(xgeImageSavePNG(argv[1], size.iWidth, size.iHeight, pixels, stride));
	OK(xgeEnd());
	OK(xuiSurfaceReleaseChecked(target));
	OK(xuiDestroyChecked(ui));
	OK(xuiFontReleaseChecked(font));
	OK(xgeGraphicsContextReleaseChecked(graphics));
	OK(xgeUnitChecked());
	return 0;
}
