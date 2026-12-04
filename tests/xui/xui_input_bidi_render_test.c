#include "xge.h"
#include "xui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define HEBREW "\xd7\x90\xd7\x91\xd7\x92"
#define ARABIC "\xd8\xa8\xd8\xb3\xd9\x85"
#define BLACK XUI_COLOR_RGBA(0, 0, 0, 255)
enum { W = 260, H = 88 };
static unsigned char pixels[H][W][4], reference[H][W][4];
static xui_text_shape_proc shape_proc;
static int shapes, checks, failures, ran, arabic;

#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "Input bidi render setup line %d: %s\n", __LINE__, #c); goto done; } } while (0)
#define CHECK(c) do { ++checks; if (!(c)) { fprintf(stderr, "Input bidi render line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

static int count_shape(xui_proxy proxy, const xui_text_item_t* item, xui_text_shape_t* shape)
{
	++shapes;
	return shape_proc(proxy, item, shape);
}

static int selected_at(int x, int y)
{
	const unsigned char* p = pixels[y][x];
	return p[0] == 25 && p[1] == 160 && p[2] == 230 && p[3] == 255;
}

static int frame(void* user)
{
	xui_proxy_t proxy = xuiProxyXge();
	xui_context context = NULL;
	xui_widget root, input;
	xui_font font = NULL;
	xui_surface image = NULL, expected = NULL;
	xui_draw_context draw = NULL;
	xui_text_shape_t rtl = {0}, ltr = {0};
	const char* run = arabic ? ARABIC : HEBREW;
	const xui_input_desc_t desc = {.iSize=sizeof(desc), .sText=arabic ? "AB " ARABIC " CD" : "AB " HEBREW " CD",
		.iTextColor=BLACK, .iBackgroundColor=XUI_COLOR_WHITE, .iSelectionColor=XUI_COLOR_RGBA(25, 160, 230, 255)};
	const xui_surface_desc_t surface = {.iWidth=W, .iHeight=H, .iKind=XUI_SURFACE_KIND_TEXTURE,
		.iFormat=XUI_SURFACE_FORMAT_RGBA8, .iFlags=XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	const xui_rect_i_t full = {0, 0, W, H};
	const xui_rect_t widget = {13, 14, 226, 62};
	shape_proc = proxy.textShape;
	REQUIRE(shape_proc && proxy.surfaceReadRGBA);
	proxy.textShape = count_shape;
	REQUIRE(xuiCreate(&context) == XUI_OK && xuiSetProxy(context, &proxy) == XUI_OK);
	REQUIRE(proxy.fontLoadFile(&proxy, &font, user, 32, 0) == XUI_OK && xuiSetDefaultFont(context, font) == XUI_OK);
	REQUIRE(xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK &&
		xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK && xuiSetViewportSize(context, W, H) == XUI_OK);
	REQUIRE(xuiInputCreate(context, &input, &desc) == XUI_OK && xuiWidgetAddChild(root, input) == XUI_OK &&
		xuiWidgetSetRect(input, widget) == XUI_OK && xuiLayout(context) == XUI_OK);
	REQUIRE(proxy.surfaceCreate(&proxy, &image, &surface) == XUI_OK &&
		proxy.surfaceCreate(&proxy, &expected, &surface) == XUI_OK);
	xui_text_item_t item = {.iSize=sizeof(item), .pFont=font, .sText="AB ", .iTextSize=3,
		.iFlags=XUI_TEXT_SHAPE_DEFAULT};
	REQUIRE(xuiTextShape(context, &item, &ltr) == XUI_OK && ltr.iClusterCount == 3);
	item.sText = run; item.iTextSize = 6;
	item.iFlags |= XUI_TEXT_SHAPE_RTL | XUI_TEXT_SHAPE_RETAIN_PAINT;
	REQUIRE(xuiTextShape(context, &item, &rtl) == XUI_OK && rtl.iClusterCount == 3);
	float latin = 0, rtl_width = 0;
	for (int i = 0; i < 3; ++i) { latin += ltr.pClusters[i].fAdvance; rtl_width += rtl.pClusters[i].fAdvance; }
	xui_rect_t content = xuiWidgetGetContentRect(input);
	content.fX += widget.fX; content.fY += widget.fY;
	int x = content.fX + (int)lroundf(latin);
	int y = (int)lroundf(content.fY + (content.fH - rtl.fHeight) * .5f);
	REQUIRE(proxy.surfaceClear(&proxy, expected, XUI_COLOR_WHITE) == XUI_OK &&
		proxy.drawBegin(&proxy, &draw, expected) == XUI_OK);
	REQUIRE(proxy.drawTextShapeRange(&proxy, draw, &rtl, 0, 6,
		(xui_rect_t){x, y, (int)ceilf(rtl_width), (int)ceilf(rtl.fHeight)}, BLACK, XUI_TEXT_RTL) == XUI_OK);
	int draw_status = proxy.drawEnd(&proxy, draw);
	draw = NULL;
	REQUIRE(draw_status == XUI_OK && proxy.surfaceReadRGBA(&proxy, expected, &reference[0][0][0], W * 4) == XUI_OK);
	REQUIRE(proxy.surfaceClear(&proxy, image, XUI_COLOR_WHITE) == XUI_OK && xuiRender(context, image, &full, 1) == XUI_OK &&
		proxy.surfaceReadRGBA(&proxy, image, &pixels[0][0][0], W * 4) == XUI_OK);
	int ink = 0, different = 0;
	for (int row = content.fY + 1; row < content.fY + content.fH - 1; ++row) {
		for (int col = x + 1; col < x + (int)rtl_width - 1; ++col) {
			const unsigned char* a = pixels[row][col];
			const unsigned char* b = reference[row][col];
			ink += b[0] < 230;
			different += (a[0] < 230) != (b[0] < 230);
		}
	}
	REQUIRE(ink > 100);
	printf("%s RTL glyph mask: %d reference ink pixels, %d mismatches\n", arabic ? "Arabic" : "Hebrew", ink, different);
	CHECK(different < ink / 20);
	int before = shapes;
	REQUIRE(xuiInputSetSelection(input, 0, 5) == XUI_OK && xuiRender(context, image, &full, 1) == XUI_OK &&
		proxy.surfaceReadRGBA(&proxy, image, &pixels[0][0][0], W * 4) == XUI_OK);
	int band = content.fY + 5;
	CHECK(selected_at(content.fX + 6, band));
	CHECK(!selected_at(x + 5, band));
	CHECK(selected_at(x + (int)(rtl_width - rtl.pClusters[0].fAdvance * .5f), band));
	CHECK(!selected_at(x + (int)rtl_width + 6, band));
	printf("Warm selection paint used %d additional shape calls\n", shapes - before);
	CHECK(shapes == before);
	ran = 1;
done:
	if (draw) proxy.drawEnd(&proxy, draw);
	xuiTextShapeFree(&rtl);
	xuiTextShapeFree(&ltr);
	if (context) xuiDestroy(context);
	if (font) proxy.fontDestroy(&proxy, font);
	if (image) proxy.surfaceDestroy(&proxy, image);
	if (expected) proxy.surfaceDestroy(&proxy, expected);
	xgeQuit();
	return XGE_OK;
}

int main(int argc, char** argv)
{
	const xge_desc_t engine = {.iWidth=W, .iHeight=H, .sTitle="Input bidi render",
		.iFlags=XGE_INIT_OFFSCREEN, .iRunMode=XGE_RUN_GAME_LOOP};
	if (argc == 3 && !strcmp(argv[2], "--arabic")) arabic = 1;
	else if (argc != 2) return 2;
	if (xgeInit(&engine) != XGE_OK) return 2;
	int status = xgeRun(frame, argv[1]);
	xgeUnit();
	printf("Input bidi render: %d checks, %d failures; frame=%d status=%d\n", checks, failures, ran, status);
	return status != XGE_OK || !ran ? 2 : failures != 0;
}
