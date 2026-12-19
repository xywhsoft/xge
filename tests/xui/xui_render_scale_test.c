/* Logical layout stays stable while the backing texture and glyph atlas
 * use physical pixels. Exercise both loaded and retained text. */
#include "xge.h"
#include "xui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(e) do { if (!(e)) { fprintf(stderr, "scale:%d: %s\n", __LINE__, #e); exit(1); } } while (0)
#define OK(e) CHECK((e) == XUI_OK)
enum { W = 96, H = 40 };
static unsigned char physical[H * 2][W * 2][4], reference[H * 2][W * 2][4];

static xui_surface target(xui_context ui, int width, int height)
{
	xui_surface result;
	xui_surface_desc_t desc = {.iWidth = width, .iHeight = height,
		.iFlags = XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	OK(xuiSurfaceCreate(ui, &result, &desc));
	return result;
}

static void checkUpload(xui_context ui, float scale)
{
	unsigned char data[5][32], restored[5][32];
	for (int y = 0; y < 5; ++y) {
		for (int x = 0; x < 8; ++x) {
			unsigned char* pixel = &data[y][x*4];
			pixel[0] = x * 23; pixel[1] = y * 45; pixel[2] = x + y; pixel[3] = 255;
		}
	}
	OK(xuiSetRenderScale(ui, scale));
	xui_surface surface;
	OK(xuiContextXgeCreateSurfaceRGBA(ui, &surface, 7, 5, data, 32,
		XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED));
	memset(restored, 0, sizeof(restored));
	OK(xuiSurfaceReadRGBA(surface, restored, 32));
	for (int y = 0; y < 5; ++y) {
		if (scale >= 1) CHECK(!memcmp(data[y], restored[y], 28));
		CHECK(restored[y][28] == 0);
	}
	xui_surface_read_extent_t extent;
	OK(xuiSurfaceReadPixels(surface, reference, W * 8, &extent));
	OK(xuiSurfaceClear(surface, 0));
	for (int y = 0; y < 5; ++y)
		for (int x = 0; x < 7; ++x)
			OK(xuiSurfaceUpdateRGBA(surface, (xui_rect_i_t){x,y,1,1}, &data[y][4*x], 4));
	OK(xuiSurfaceReadPixels(surface, physical, W * 8, &extent));
	for (int y = 0; y < extent.iHeight; ++y)
		CHECK(!memcmp(physical[y], reference[y], extent.iWidth * 4));
	OK(xuiSurfaceReleaseChecked(surface));
}

static void compareText(xui_context ui, xui_context native, xui_surface dst, const char* path)
{
	xui_surface expected = target(native, W * 2, H * 2);
	xui_font font, large;
	OK(xuiContextXgeLoadFont(ui, &font, path, 14, XUI_FONT_FORMAT_TTF));
	OK(xuiContextXgeLoadFont(native, &large, path, 28, XUI_FONT_FORMAT_TTF));
	xui_text_item_t text = {.iSize = sizeof(text), .pFont = font, .sText = "AV fi", .iTextSize = -1,
		.iFlags = XUI_TEXT_SHAPE_DEFAULT | XUI_TEXT_SHAPE_RETAIN_PAINT};
	xui_vec2_t before, after;
	OK(xuiTextMeasure(&text, &before));
	OK(xuiSetRenderScale(ui, 2));
	OK(xuiTextMeasure(&text, &after));
	CHECK(before.fX == after.fX && before.fY == after.fY);
	xui_font_metrics_t metrics;
	OK(xuiFontGetMetrics(font, &metrics));
	CHECK(metrics.fSize == 14);
	OK(xuiFontGetPixelMetrics(font, &metrics));
	CHECK(metrics.fSize == 28);
	xui_text_shape_t shape = {0};
	OK(xuiTextShape(ui, &text, &shape));
	CHECK(shape.pPaint && shape.iTextSize == 5);
	text.pFont = large;
	OK(xuiSurfaceClear(expected, 0));
	OK(xuiSurfaceDrawText(expected, &text, (xui_rect_t){6, 4, 160, 60}, 0xffffffff, XUI_TEXT_CLIP));
	OK(xuiSurfaceReadRGBA(expected, reference, W * 8));
	text.pFont = font;
	for (int retained = 0; retained < 2; ++retained) {
		xui_draw_context draw;
		xui_surface_read_extent_t extent;
		xui_rect_t rect = {3, 2, 80, 30};
		OK(xuiSurfaceClear(dst, 0));
		OK(xuiDrawBegin(dst, &draw));
		if (retained) {
			OK(xuiDrawTextShapeRange(draw, &shape, 0, 5, rect, 0xffffffff, XUI_TEXT_CLIP));
		} else {
			OK(xuiDrawText(draw, &text, rect, 0xffffffff, XUI_TEXT_CLIP));
		}
		OK(xuiDrawReleaseChecked(draw));
		OK(xuiSurfaceReadPixels(dst, physical, W * 8, &extent));
		CHECK(!memcmp(physical, reference, sizeof(reference)));
		int ink = 0;
		for (int i = 0; i < W * H * 4; ++i) ink += ((unsigned char*)physical)[i * 4 + 3] > 0;
		CHECK(ink > 32);
	}
	/* A scale change can evict the font while an older run still borrows it. */
	OK(xuiSetRenderScale(ui, 1.5f));
	OK(xuiFontGetPixelMetrics(font, &metrics));
	CHECK(metrics.fSize == 21);
	OK(xuiFontReleaseChecked(font));
	OK(xuiTextShapeFreeChecked(&shape));
	OK(xuiFontReleaseChecked(large));
	OK(xuiSurfaceReleaseChecked(expected));
}

int main(int argc, char** argv)
{
	xge_desc_t app = {.iWidth = 240, .iHeight = 120, .iRunMode = XGE_RUN_MANUAL, .iFlags = XGE_INIT_OFFSCREEN};
	xge_graphics_context graphics;
	xui_context ui, shared, native;
	OK(xgeInit(&app));
	OK(xgeGraphicsContextCreateOffscreenOwned(&graphics, 240, 120, NULL));
	OK(xuiCreate(&ui));
	OK(xuiCreateShared(ui, NULL, &shared));
	OK(xuiCreate(&native));
	OK(xgeBegin());
	xui_surface dst = target(ui, W, H);
	CHECK(xuiGetRenderScale(ui) == 1 && xuiSetRenderScale(ui, NAN) == XUI_ERROR_INVALID_ARGUMENT);
	xui_call_scope_t outer = {0}, nested = {0};
	OK(xuiCallScopeBeginManaged(shared, &outer));
	CHECK(xuiSetRenderScale(ui, 1.25f) == XUI_ERROR_BUSY);
	OK(xuiCallScopeBeginManaged(shared, &nested));
	CHECK(xuiSetRenderScale(shared, 1.25f) == XUI_ERROR_BUSY);
	OK(xuiCallScopeEnd(&nested));
	OK(xuiSetRenderScale(shared, 1.25f));
	OK(xuiCallScopeEnd(&outer));
	CHECK(xuiGetRenderScale(ui) == 1.25f && xuiGetRenderScale(native) == 1);
	xui_surface src = target(shared, 8, 8);
	OK(xuiSurfaceClear(src, 0x00ff00ff));
	OK(xuiSurfaceClear(dst, 0));
	xui_surface_desc_t desc;
	OK(xuiSurfaceGetDesc(dst, &desc));
	CHECK(desc.iWidth == W && desc.iHeight == H);
	xui_draw_context draw;
	OK(xuiDrawBegin(dst, &draw));
	CHECK(xuiSetRenderScale(shared, 2) == XUI_ERROR_BUSY);
	xui_rect_t clip = {1, 0, 70, 20}, saved;
	int clipped;
	OK(xuiDrawClipSet(draw, clip));
	OK(xuiDrawClipGet(draw, &saved, &clipped));
	CHECK(clipped && !memcmp(&saved, &clip, sizeof(clip)));
	OK(xuiDrawBox(draw, (xui_rect_t){0, 0, 9, 12}, 0, 0xff0000ff, 0, 0));
	OK(xuiDrawBox(draw, (xui_rect_t){9, 0, 8, 12}, 0, 0x0000ffff, 0, 0));
	OK(xuiDrawSurface(draw, src, (xui_rect_t){0}, (xui_rect_t){20, 0, 8, 8}, 0xffffffff, 0));
	OK(xuiDrawBox(draw, (xui_rect_t){40, 0, 20, 12}, XUI_RADIUS_CAPSULE, 0xffffffff, 0, 0));
	OK(xuiDrawReleaseChecked(draw));
	xui_surface_read_extent_t extent;
	OK(xuiSurfaceReadPixels(dst, NULL, 0, &extent));
	CHECK(extent.iWidth == 120 && extent.iHeight == 50);
	CHECK(xuiSurfaceReadPixels(dst, physical, W * 4, &extent) == XUI_ERROR_INVALID_ARGUMENT);
	OK(xuiSurfaceReadPixels(dst, physical, W * 8, &extent));
	CHECK(!physical[1][0][3] && physical[1][10][0] == 255 && physical[1][11][2] == 255);
	CHECK(physical[1][25][1] == 255 && physical[1][34][1] == 255 && !physical[1][35][3]);
	CHECK(!physical[0][50][3] && physical[6][62][3] == 255);
	unsigned char logical[H][W][4], white[] = {255,255,255,255};
	OK(xuiSurfaceUpdateRGBA(dst, (xui_rect_i_t){32, 4, 1, 1}, white, 4));
	OK(xuiSurfaceReadRGBA(dst, logical, W * 4));
	CHECK(logical[4][32][3] == 255 && !logical[4][33][3]);
	checkUpload(ui, 0.75f);
	checkUpload(ui, 1.25f);
	checkUpload(ui, 1.5f);
	checkUpload(ui, 1.75f);
	OK(xuiDestroyChecked(ui));
	if (argc > 1) compareText(shared, native, dst, argv[1]);
	OK(xuiSetRenderScale(shared, 1));
	OK(xuiSurfaceClear(dst, 0));
	OK(xuiSurfaceReadPixels(dst, NULL, 0, &extent));
	CHECK(extent.iWidth == W && extent.iHeight == H);
	OK(xuiSurfaceReleaseChecked(src));
	OK(xuiSurfaceReleaseChecked(dst));
	OK(xuiDestroyChecked(shared));
	OK(xuiDestroyChecked(native));
	OK(xgeEnd());
	OK(xgeGraphicsContextReleaseChecked(graphics));
	OK(xgeUnitChecked());
	puts("xui_render_scale_test passed");
	return 0;
}
