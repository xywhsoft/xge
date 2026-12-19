/* Native resources must survive their original UI tree. Run with and without ShapeEx. */
#include "xge.h"
#include "xui.h"
#include <stdio.h>
#include <stdlib.h>

#define CHECK(e) do { if ( !(e) ) { fprintf(stderr, "xui_xge_handles_test:%d: %s\n", __LINE__, #e); exit(1); } } while (0)
#define OK(e) CHECK((e) == 0)

static int drawSample(xui_draw_context draw, void* user)
{
	CHECK(xuiDrawGetTarget(draw) == user);
	xgeClipSetPixels((xge_rect_i_t){4, 4, 8, 8});
	xgeShapeRectFillPixels((xge_rect_i_t){0, 0, 32, 32}, 0x2060ffff);
	/* The opaque background and four translucent strips are one batch.
	 * A clipped border corner must be covered exactly once. */
	xge_frame_stats_t before = xgeFrameStatsGet();
	xgeShapeRectBorderPixels((xge_rect_i_t){4, 4, 8, 8}, (xge_edges_i_t){1, 1, 1, 1}, 0xff000080);
	OK(xgeFlush());
	CHECK(xgeFrameStatsGet().iDrawCallCount == before.iDrawCallCount + 1);
	xge_camera_t camera = xgeCameraDefault(32, 32);
	camera.fRotation = 0.5f;
	xgeCameraSet(&camera);
	xgeViewportSetPixels((xge_rect_i_t){4, 4, 8, 8});
	return XUI_ERROR;
}

static int releaseDuringDraw(xui_draw_context draw, void* user)
{
	(void)user;
	OK(xuiDrawReleaseChecked(draw));
	/* The visitor still has a live Pass until it returns. */
	xgeShapeRectFillPixels((xge_rect_i_t){20, 20, 4, 4}, 0xff0000ff);
	return XUI_OK;
}

static void checkFont(xui_context ui, xui_context sibling, xui_surface target, const char* path)
{
	xui_font font = NULL, sized = NULL;
	OK(xuiContextXgeLoadFont(ui, &font, path, 12, XUI_FONT_FORMAT_TTF));
	OK(xuiFontCreateSized(font, &sized, 16));
	OK(xuiFontReleaseChecked(font));
	OK(xuiSetDefaultFont(sibling, sized));
	xui_font_metrics_t metrics;
	OK(xuiFontGetMetrics(sized, &metrics));
	xui_text_item_t text = {.iSize = sizeof(text), .pFont = sized, .sText = "UI", .iTextSize = -1};
	xui_vec2_t size;
	OK(xuiTextMeasure(&text, &size));
	CHECK(size.fX > 0 && size.fY > 0);
	xui_draw_context draw;
	OK(xuiDrawBegin(target, &draw));
	OK(xuiDrawText(draw, &text, (xui_rect_t){0, 0, 32, 32}, 0xffffffff, XUI_TEXT_CLIP));
	OK(xuiDrawReleaseChecked(draw));
	OK(xuiFontReleaseChecked(sized));
}

int main(int argc, char** argv)
{
	xge_desc_t app = {.iWidth = 64, .iHeight = 64, .iRunMode = XGE_RUN_MANUAL, .iFlags = XGE_INIT_OFFSCREEN};
	xge_graphics_context graphics = NULL;
	/* Layout and ownership do not require a current graphics target. */
	xui_context cold = NULL;
	OK(xuiCreate(&cold));
	OK(xuiSetViewportSize(cold, 320, 200));
	OK(xuiDestroyChecked(cold));
	OK(xgeInit(&app));
	OK(xgeGraphicsContextCreateOffscreenOwned(&graphics, 64, 64, NULL));
	xui_context ui = NULL, sibling = NULL, other = NULL;
	xui_context_desc_t desc;
	xuiContextDescDefault(&desc);
	desc.iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED;
	OK(xuiCreateXgeEx(&desc, &ui));
	OK(xuiCreateShared(ui, &desc, &sibling));
	OK(xuiCreateEx(&desc, &other));
	xui_surface_desc_t sd = {.iWidth = 32, .iHeight = 32,
		.iFlags = XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	xui_surface target, foreign, source;
	OK(xuiSurfaceCreate(ui, &target, &sd));
	OK(xuiSurfaceCreate(other, &foreign, &sd));
	OK(xuiContextXgeCreateSurfaceRGBA(sibling, &source, 1, 1, NULL, 0, XUI_SURFACE_ALPHA_PREMULTIPLIED));
	xui_surface_read_extent_t extent;
	OK(xuiSurfaceGetReadExtent(target, &extent));
	CHECK(extent.iWidth == 32 && extent.iHeight == 32);
	xui_surface_sampler_t sampler;
	OK(xuiSurfaceGetSampler(source, &sampler));
	OK(xuiSurfaceSetSampler(source, &sampler));
	unsigned char green[] = {0, 255, 0, 255};
	OK(xuiSurfaceUpdateRGBA(source, (xui_rect_i_t){0, 0, 1, 1}, green, 4));
	OK(xgeBegin());
	if ( argc > 1 ) checkFont(ui, sibling, target, argv[1]);
	OK(xuiDestroyChecked(ui));
	CHECK(xuiRender(other, target, NULL, 0) == XUI_ERROR_INVALID_ARGUMENT);
	CHECK(xuiContextXgeClearSurface(other, target, 0) == XUI_ERROR_INVALID_ARGUMENT);
	OK(xuiContextXgeClearSurface(sibling, target, 0));
	const xui_surface_vertex_t quad[4] = {
		{2, 0, 0, 1, 0, 0, XUI_COLOR_WHITE}, {4, 0, 0, 1, 1, 0, XUI_COLOR_WHITE},
		{4, 2, 0, 1, 1, 1, XUI_COLOR_WHITE}, {2, 2, 0, 1, 0, 1, XUI_COLOR_WHITE}
	};
	CHECK(xuiContextXgeDrawSurfaceQuad(sibling, foreign, quad, 0) == XUI_ERROR_INVALID_ARGUMENT);
	OK(xuiDestroyChecked(sibling));

	uint32_t before, after;
	OK(xuiSurfaceGetGeneration(target, &before));
	xui_draw_context draw = NULL;
	OK(xuiDrawBegin(target, &draw));
	xui_rect_t rect = {0, 0, 2, 2};
	CHECK(xuiDrawSurface(draw, foreign, rect, rect, XUI_COLOR_WHITE, 0) == XUI_ERROR_INVALID_ARGUMENT);
	CHECK(xuiDrawSurface(draw, target, rect, rect, XUI_COLOR_WHITE, 0) == XUI_ERROR_INVALID_ARGUMENT);
	OK(xuiDrawSurface(draw, source, (xui_rect_t){0, 0, 1, 1}, rect, XUI_COLOR_WHITE, 0));
	CHECK(xuiDrawSurfaceQuad(draw, foreign, quad, 0) == XUI_ERROR_INVALID_ARGUMENT);
	CHECK(xuiDrawSurfaceQuad(draw, target, quad, 0) == XUI_ERROR_INVALID_ARGUMENT);
	OK(xuiDrawSurfaceQuad(draw, source, quad, 0));
	int clipped = 0;
	xui_rect_t bounds;
	OK(xuiDrawClipSet(draw, (xui_rect_t){12, 12, 4, 4}));
	OK(xuiDrawClipGet(draw, &bounds, &clipped));
	CHECK(clipped && bounds.fX == 12 && bounds.fW == 4);
	OK(xuiDrawRectFill(draw, (xui_rect_t){0, 0, 32, 32}, XUI_COLOR_WHITE));
	OK(xuiDrawClipClear(draw));
	OK(xuiDrawCircleFill(draw, 26, 8, 3, XUI_COLOR_WHITE));
	OK(xuiDrawLine(draw, 4, 26, 14, 26, 3, XUI_COLOR_WHITE));
	xgeClipSetPixels((xge_rect_i_t){1, 1, 28, 28});
	xge_camera_t saved = xgeCameraGet();
	CHECK(xuiDrawVisitXge(draw, drawSample, target) == XUI_ERROR);
	xge_rect_i_t viewport = xgeViewportGetPixels(), clip = xgeClipGetPixels();
	CHECK(viewport.iX == 0 && viewport.iY == 0 && viewport.iW == 32 && viewport.iH == 32);
	CHECK(clip.iX == 1 && clip.iY == 1 && clip.iW == 28 && clip.iH == 28);
	CHECK(xgeCameraGet().fRotation == saved.fRotation);
	OK(xuiDrawVisitXge(draw, releaseDuringDraw, NULL));
	CHECK(xgePassIsIdle());
	OK(xuiSurfaceGetGeneration(target, &after));
	CHECK(after == before + 1);
	unsigned char pixels[32][32][4];
	OK(xuiSurfaceReadRGBA(target, pixels, 32 * 4));
	CHECK(pixels[0][0][1] == 255 && pixels[0][2][1] == 255 && !pixels[3][3][3] && pixels[6][6][2] == 255 && pixels[22][22][0] == 255);
	for (int y = 4; y < 12; ++y) for (int x = 4; x < 12; ++x) {
		if (x > 4 && x < 11 && y > 4 && y < 11) continue;
		CHECK(abs((int)pixels[y][x][0] - 144) <= 1);
		CHECK(abs((int)pixels[y][x][1] - 48) <= 1);
		CHECK(abs((int)pixels[y][x][2] - 127) <= 1);
		CHECK(pixels[y][x][3] == 255);
	}
	CHECK(!pixels[12][11][3] && pixels[12][12][3] == 255 && !pixels[12][16][3]);
	CHECK(pixels[8][26][3] == 255 && pixels[26][9][3] == 255);
	OK(xuiSurfaceReleaseChecked(foreign));
	OK(xuiSurfaceReleaseChecked(source));
	OK(xuiSurfaceReleaseChecked(target));
	OK(xuiDestroyChecked(other));
	OK(xgeEnd());
	OK(xgeGraphicsContextReleaseChecked(graphics));
	OK(xgeUnitChecked());
	puts("xui_xge_handles_test passed");
	return 0;
}
