#include "xui_test_recorder.h"
#include "xui_control_pixel_test.h"

typedef struct box_t { float x, y, w, h; } box_t;
static xui_surface g_icon, g_badge, g_patch;
static xui_rect_t g_icon_rect, g_badge_rect, g_text_rect;
static int g_icon_count, g_badge_count, g_text_count;
static int g_measure_count;
static uint32_t g_shape_flags, g_draw_flags;
static int g_coverage[24][24];
static int g_patch_width, g_patch_height;

static int measure(xui_test_hooks proxy, const xui_text_item_t* pTextItem, xui_vec2_t* size)
{
	g_measure_count++;
	*size = (xui_vec2_t){23.5f, 11.5f};
	return XUI_OK;
}

static int draw_text(xui_test_hooks proxy, xui_draw_context draw, const xui_text_item_t* pTextItem, xui_rect_t rect, uint32_t color, uint32_t flags)
{
	g_text_rect = rect;
	g_shape_flags = pTextItem->iFlags;
	g_draw_flags = flags;
	g_text_count++;
	return XUI_OK;
}

static int draw_surface(xui_test_hooks proxy, xui_draw_context draw, xui_surface surface,
	xui_rect_t src, xui_rect_t dst, uint32_t color, uint32_t flags)
{
	int x, y;
	if (surface == g_icon) { g_icon_rect = dst; g_icon_count++; }
	if (surface == g_badge) { g_badge_rect = dst; g_badge_count++; }
	if (surface == g_patch) {
		PIXEL_CHECK(src.fX >= 3 && src.fY >= 5 && src.fX + src.fW <= 15 && src.fY + src.fH <= 15);
		PIXEL_CHECK(dst.fW > 0 && dst.fH > 0 && dst.fX >= 0 && dst.fY >= 0 &&
			dst.fX + dst.fW <= g_patch_width && dst.fY + dst.fH <= g_patch_height);
		for (y = dst.fY; y < dst.fY + dst.fH; y++) {
			for (x = dst.fX; x < dst.fX + dst.fW; x++) {
				if (x >= 0 && x < 24 && y >= 0 && y < 24) g_coverage[y][x]++;
			}
		}
	}
	return XUI_OK;
}

static void configure(xui_test_hooks proxy)
{
	proxy->textMeasure = measure;
	proxy->drawText = draw_text;
	proxy->drawSurface = draw_surface;
}

static void layout_case(pixel_fixture_t* f, xui_widget button, int w, int h, int placement, float size, int text)
{
	float gap = 0.5f, tw = 23.5f, th = 11.5f, gw, gh, x, y;
	box_t icon, label = {0}, group;
	int anchor, layout_text, paint_text;
	PIXEL_CHECK(xuiWidgetSetRect(button, (xui_rect_t){-5, -3, w, h}) == XUI_OK);
	PIXEL_CHECK(xuiButtonSetText(button, text ? "Label" : "") == XUI_OK);
	PIXEL_CHECK(xuiButtonSetIconLayout(button, placement, size, gap) == XUI_OK);
	size = fminf(size, fminf((float)w, (float)h));
	layout_text = text && ((placement == XUI_BUTTON_ICON_TOP ||
		placement == XUI_BUTTON_ICON_BOTTOM) ? (float)h : (float)w) > size + gap;
	if (!layout_text) {
		icon = (box_t){(w - size) * 0.5f, (h - size) * 0.5f, size, size};
		group = icon;
	} else if (placement == XUI_BUTTON_ICON_TOP || placement == XUI_BUTTON_ICON_BOTTOM) {
		tw = fminf(tw, (float)w);
		gw = fmaxf(tw, size); gh = fminf(size + gap + th, (float)h);
		th = fmaxf(0, gh - size - gap);
		x = (w - gw) * 0.5f; y = (h - gh) * 0.5f;
		icon = (box_t){x + (gw - size) * 0.5f, placement == XUI_BUTTON_ICON_BOTTOM ? y + th + gap : y, size, size};
		label = (box_t){x, placement == XUI_BUTTON_ICON_TOP ? y + size + gap : y, gw, th};
		group = (box_t){x, y, gw, gh};
	} else {
		tw = fmaxf(0, fminf(tw, w - size - gap));
		gw = size + gap + tw; gh = fminf(fmaxf(th, size), (float)h);
		x = (w - gw) * 0.5f; y = (h - gh) * 0.5f;
		icon = (box_t){placement == XUI_BUTTON_ICON_RIGHT ? x + tw + gap : x, y + (gh - size) * 0.5f, size, size};
		label = (box_t){placement == XUI_BUTTON_ICON_LEFT ? x + size + gap : x, y, tw, gh};
		group = (box_t){x, y, gw, gh};
	}
	paint_text = layout_text && floorf(label.x + label.w + 0.5f) > floorf(label.x + 0.5f) &&
		floorf(label.y + label.h + 0.5f) > floorf(label.y + 0.5f);
	for (anchor = XUI_BUTTON_BADGE_CONTENT_TOP_RIGHT; anchor <= XUI_BUTTON_BADGE_TEXT_TOP_RIGHT; anchor++) {
		box_t a = group;
		if (anchor == XUI_BUTTON_BADGE_WIDGET_TOP_RIGHT) a = (box_t){0, 0, (float)w, (float)h};
		if (anchor == XUI_BUTTON_BADGE_ICON_TOP_RIGHT) a = icon;
		if (anchor == XUI_BUTTON_BADGE_TEXT_TOP_RIGHT) a = layout_text ? label :
			(text ? group : (box_t){0, 0, (float)w, (float)h});
		PIXEL_CHECK(xuiButtonSetBadgeAnchor(button, anchor) == XUI_OK);
		g_icon_count = g_badge_count = g_text_count = 0;
		pixel_paint(f, button, 0);
		PIXEL_CHECK(g_icon_count == 1 && g_badge_count == 1 && g_text_count == paint_text);
		pixel_rect(g_icon_rect, icon.x, icon.y, icon.w, icon.h);
		if (paint_text) pixel_rect(g_text_rect, label.x, label.y, label.w, label.h);
		pixel_rect(g_badge_rect, a.x + a.w - 7.5f - 40.5f, a.y - 0.5f, 7.5f, 7.5f);
	}
}

static void compact_and_decorated(pixel_fixture_t* f, xui_widget button)
{
	xui_vec2_t size;
	const int placements[] = {XUI_BUTTON_ICON_LEFT, XUI_BUTTON_ICON_RIGHT,
		XUI_BUTTON_ICON_TOP, XUI_BUTTON_ICON_BOTTOM};
	PIXEL_CHECK(xuiButtonSetText(button, "Text with an icon") == XUI_OK);
	PIXEL_CHECK(xuiButtonSetTextFlags(button, XUI_TEXT_ALIGN_RIGHT | XUI_TEXT_ALIGN_BOTTOM |
		XUI_TEXT_RTL | XUI_TEXT_UNDERLINE) == XUI_OK);
	g_measure_count = 0;
	PIXEL_CHECK(xuiWidgetMeasureContent(button, (xui_vec2_t){0, 0}, &size) == XUI_OK &&
		size.fX == 0 && size.fY == 0 && g_measure_count == 0);
	PIXEL_CHECK(xuiWidgetSetRect(button, (xui_rect_t){0, 0, 8, 8}) == XUI_OK);
	for (size_t i = 0; i < sizeof(placements) / sizeof(placements[0]); ++i) {
		PIXEL_CHECK(xuiButtonSetIconLayout(button, placements[i], 8, 6) == XUI_OK);
		g_icon_count = g_text_count = 0;
		pixel_paint(f, button, 0);
		PIXEL_CHECK(g_icon_count == 1 && g_text_count == 0);
		pixel_rect(g_icon_rect, 0, 0, 8, 8);
	}
	PIXEL_CHECK(g_measure_count == 0);
	PIXEL_CHECK(xuiWidgetSetRect(button, (xui_rect_t){0, 0, 80, 45}) == XUI_OK);
	pixel_paint(f, button, 0);
	PIXEL_CHECK(g_text_count == 1 && g_measure_count == 1);
	PIXEL_CHECK((g_shape_flags & XUI_TEXT_SHAPE_RTL) != 0 &&
		g_draw_flags == (XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE |
			XUI_TEXT_CLIP | XUI_TEXT_RTL | XUI_TEXT_UNDERLINE));
}

static void collapsed_content(pixel_fixture_t* f, xui_widget button)
{
	const xui_thickness_t pad[] = {{22, 0, 20, 0}, {0, 15, 0, 17}};
	const uint32_t states[] = {0, XUI_WIDGET_STATE_DISABLED};
	PIXEL_CHECK(xuiWidgetSetRect(button, (xui_rect_t){0, 0, 40, 30}) == XUI_OK);
	PIXEL_CHECK(xuiButtonSetIconLayout(button, XUI_BUTTON_ICON_LEFT, 8, 2) == XUI_OK);
	PIXEL_CHECK(xuiButtonSetBadgeOffset(button, 0, 0) == XUI_OK);
	for (size_t i = 0; i < sizeof(pad) / sizeof(pad[0]); ++i) {
		xui_rect_t area;
		PIXEL_CHECK(xuiWidgetSetPadding(button, pad[i]) == XUI_OK && xuiLayout(f->context) == XUI_OK);
		area = xuiWidgetGetContentRect(button);
		PIXEL_CHECK(i == 0 ? area.fW == 0 && area.fH > 0 : area.fW > 0 && area.fH == 0);
		for (int anchor = XUI_BUTTON_BADGE_CONTENT_TOP_RIGHT; anchor <= XUI_BUTTON_BADGE_TEXT_TOP_RIGHT; ++anchor) {
			PIXEL_CHECK(xuiButtonSetBadgeAnchor(button, anchor) == XUI_OK);
			for (size_t state = 0; state < sizeof(states) / sizeof(states[0]); ++state) {
				g_icon_count = g_text_count = g_badge_count = 0;
				g_measure_count = 0;
				pixel_paint(f, button, states[state]);
				PIXEL_CHECK(g_icon_count == 0 && g_text_count == 0 && g_measure_count == 0);
				PIXEL_CHECK(g_badge_count == (anchor == XUI_BUTTON_BADGE_WIDGET_TOP_RIGHT));
			}
		}
	}
	PIXEL_CHECK(xuiWidgetSetPadding(button, (xui_thickness_t){0}) == XUI_OK && xuiLayout(f->context) == XUI_OK);
	PIXEL_CHECK(xuiButtonSetBadgeAnchor(button, XUI_BUTTON_BADGE_CONTENT_TOP_RIGHT) == XUI_OK);
	g_icon_count = g_text_count = g_badge_count = 0;
	pixel_paint(f, button, 0);
	PIXEL_CHECK(g_icon_count == 1 && g_text_count == 1 && g_badge_count == 1);
}

static void styled_metrics(pixel_fixture_t* f, xui_widget button)
{
	xui_style_property_t style[] = {
		{.iSize = sizeof(*style), .sName = "button.icon_size",
			.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_FLOAT, .fFloat = 12}},
		{.iSize = sizeof(*style), .sName = "button.icon_gap",
			.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_FLOAT, .fFloat = 3.5f}},
		{.iSize = sizeof(*style), .sName = "button.icon_placement",
			.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_INT, .iInt = XUI_BUTTON_ICON_TOP}},
		{.iSize = sizeof(*style), .sName = "button.normal_color",
			.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_COLOR, .iColor = 0x133366FF}}
	};
	xui_vec2_t measured;
	PIXEL_CHECK(xuiWidgetSetInlineStyle(button, style, sizeof(style) / sizeof(*style)) == XUI_OK);
	PIXEL_CHECK(xuiWidgetMeasureContent(button, (xui_vec2_t){100, 100}, &measured) == XUI_OK &&
		measured.fX == 23.5f && measured.fY == 27.0f);
	g_icon_count = g_text_count = 0;
	pixel_paint(f, button, 0);
	PIXEL_CHECK(g_icon_count == 1 && g_text_count == 1);
	pixel_rect(g_icon_rect, 14.0f, 1.5f, 12.0f, 12.0f);
	pixel_rect(g_text_rect, 8.25f, 17.0f, 23.5f, 11.5f);
	style[3].tValue.iColor = 0x337744FF;
	PIXEL_CHECK(xuiWidgetSetInlineStyle(button, style, sizeof(style) / sizeof(*style)) == XUI_OK);
	g_measure_count = 0;
	PIXEL_CHECK(xuiWidgetMeasureContent(button, (xui_vec2_t){100, 100}, &measured) == XUI_OK &&
		measured.fX == 23.5f && measured.fY == 27.0f && g_measure_count == 0);
	PIXEL_CHECK(xuiWidgetSetInlineStyle(button, NULL, 0) == XUI_OK);
}

int main(void)
{
	pixel_fixture_t f;
	xui_widget button = NULL;
	xui_button_desc_t desc = {0};
	xui_nine_patch_t patch = {0};
	const int placements[] = {XUI_BUTTON_ICON_LEFT, XUI_BUTTON_ICON_RIGHT, XUI_BUTTON_ICON_TOP, XUI_BUTTON_ICON_BOTTOM};
	const float sizes[] = {1.5f, 15.5f, 16.0f};
	int w, h, text, mode, x, y;
	size_t pi, si;
	if (!pixel_init_proxy(&f, configure)) return 1;
	PIXEL_CHECK(xuiTestSurfaceCreate(&f.proxy, &g_icon, 19, 17, 0) == XUI_OK);
	PIXEL_CHECK(xuiTestSurfaceCreate(&f.proxy, &g_badge, 9, 9, 0) == XUI_OK);
	PIXEL_CHECK(xuiTestSurfaceCreate(&f.proxy, &g_patch, 19, 19, 0) == XUI_OK);
	desc.iSize = sizeof(desc);
	PIXEL_CHECK(xuiButtonCreate(f.context, &button, &desc) == XUI_OK);
	if (!button) { pixel_cleanup(&f); return 1; }
	PIXEL_CHECK(xuiWidgetAddChild(f.root, button) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetPadding(button, (xui_thickness_t){0}) == XUI_OK);
	PIXEL_CHECK(xuiButtonSetIcon(button, g_icon, (xui_rect_t){0}) == XUI_OK);
	PIXEL_CHECK(xuiButtonSetBadgeSurface(button, g_badge, (xui_rect_t){0}) == XUI_OK);
	PIXEL_CHECK(xuiButtonSetBadgeVisible(button, 1) == XUI_OK);
	PIXEL_CHECK(xuiButtonSetBadgeSize(button, 7.5f) == XUI_OK);
	PIXEL_CHECK(xuiButtonSetBadgeOffset(button, -40.5f, -0.5f) == XUI_OK);
	for (w = 31; w <= 32; w++) for (h = 17; h <= 18; h++) {
		for (pi = 0; pi < sizeof(placements) / sizeof(placements[0]); pi++) {
			for (si = 0; si < sizeof(sizes) / sizeof(sizes[0]); si++) {
				for (text = 0; text <= 1; text++) layout_case(&f, button, w, h, placements[pi], sizes[si], text);
			}
		}
	}
	compact_and_decorated(&f, button);
	collapsed_content(&f, button);
	styled_metrics(&f, button);
	PIXEL_CHECK(xuiButtonSetIcon(button, NULL, (xui_rect_t){0}) == XUI_OK);
	PIXEL_CHECK(xuiButtonSetText(button, "") == XUI_OK);
	PIXEL_CHECK(xuiButtonSetBadgeVisible(button, 0) == XUI_OK);
	patch.iSize = sizeof(patch); patch.pSurface = g_patch;
	patch.tSrc = (xui_rect_t){3, 5, 12, 10};
	patch.tSlice = (xui_thickness_t){4, 3, 5, 4};
	patch.iColor = XUI_COLOR_WHITE;
	for (mode = XUI_NINE_PATCH_STRETCH; mode <= XUI_NINE_PATCH_TILE; mode++) {
		patch.iMode = mode;
		PIXEL_CHECK(xuiButtonSetPatch(button, 0, &patch) == XUI_OK);
		for (w = 1; w <= 23; w++) for (h = 1; h <= 23; h++) {
			g_patch_width = w; g_patch_height = h;
			memset(g_coverage, 0, sizeof(g_coverage));
			PIXEL_CHECK(xuiWidgetSetRect(button, (xui_rect_t){-3, -5, w, h}) == XUI_OK);
			pixel_paint(&f, button, 0);
			for (y = 0; y < h; y++) for (x = 0; x < w; x++) PIXEL_CHECK(g_coverage[y][x] == 1);
		}
	}
	pixel_cleanup(&f);
	f.proxy.hooks.surfaceDestroy(&f.proxy.hooks, g_icon);
	f.proxy.hooks.surfaceDestroy(&f.proxy.hooks, g_badge);
	f.proxy.hooks.surfaceDestroy(&f.proxy.hooks, g_patch);
	return pixel_result("xui_button_pixel_test");
}
