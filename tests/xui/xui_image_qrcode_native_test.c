#include "xge.h"
#include "xui.h"

#include <stdio.h>
#include <string.h>

enum { SIDE = 240 };
static unsigned char g_pixels[SIDE * SIDE * 4];
static unsigned char g_plain[SIDE * SIDE * 4];
static int g_checks, g_failures, g_frames, g_capture;

#define CHECK(expr) do { \
	++g_checks; \
	if (!(expr)) { ++g_failures; fprintf(stderr, "line %d: %s\n", __LINE__, #expr); } \
} while (0)
#define REQUIRE(expr) do { \
	int status = (expr); \
	CHECK(status == XUI_OK); \
	if (status != XUI_OK) { fprintf(stderr, "%s: %d\n", #expr, status); goto cleanup; } \
} while (0)

static uint32_t pixel(int x, int y)
{
	const unsigned char* p = g_pixels + (y * SIDE + x) * 4;
	return XUI_COLOR_RGBA(p[0], p[1], p[2], p[3]);
}

static int read_frame(xui_context context, xui_proxy proxy, xui_surface target)
{
	int status = xuiRender(context, target, NULL, 0);
	if (status == XUI_OK) status = proxy->surfaceReadRGBA(proxy, target, g_pixels, SIDE * 4);
	if (status == XUI_OK) ++g_frames;
	return status;
}

static int clear(xui_widget widget, xui_draw_context draw, uint32_t state, void* user)
{
	xui_proxy proxy = user;
	(void)state;
	return proxy->drawRectFill(proxy, draw, xuiWidgetGetContentRect(widget), XUI_COLOR_WHITE);
}

static void accessible_image(xui_widget widget, xui_widget parent, const char* value)
{
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	const uint32_t focus = XUI_ACCESSIBLE_STATE_FOCUSABLE | XUI_ACCESSIBLE_STATE_FOCUSED;
	REQUIRE(xuiWidgetSetAccessibleName(widget, "Preview"));
	REQUIRE(xuiWidgetSetAccessibleDescription(widget, "Preview description"));
	CHECK(xuiWidgetGetAccessibleNodeCount(widget) == 1);
	REQUIRE(xuiWidgetGetAccessibleNode(widget, 0, &node));
	CHECK(node.iRole == XUI_ACCESSIBLE_ROLE_IMAGE && node.sName && strcmp(node.sName, "Preview") == 0);
	CHECK(node.sDescription && strcmp(node.sDescription, "Preview description") == 0);
	CHECK(value ? node.sValue && strcmp(node.sValue, value) == 0 : node.sValue == NULL);
	CHECK(!xuiWidgetGetFocusable(widget) && !xuiWidgetGetTabStop(widget) && (node.iState & focus) == 0);
	CHECK(node.iActions == 0 && xuiWidgetPerformAccessibleAction(widget, node.iId,
		XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL) != XUI_OK);
	xrtClearError();
	CHECK(xuiWidgetSetAccessibleTextValue(widget, node.iId, "other") != XUI_OK);
	xrtClearError();
	REQUIRE(xuiWidgetSetEnabled(parent, 0));
	REQUIRE(xuiWidgetGetAccessibleNode(widget, 0, &node));
	CHECK((node.iState & XUI_ACCESSIBLE_STATE_DISABLED) != 0 && node.iActions == 0);
	REQUIRE(xuiWidgetSetEnabled(parent, 1));
	REQUIRE(xuiWidgetSetVisible(parent, 0));
	REQUIRE(xuiWidgetGetAccessibleNode(widget, 0, &node));
	CHECK((node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) != 0 && node.iActions == 0);
	REQUIRE(xuiWidgetSetVisible(parent, 1));
cleanup:
	return;
}

static void run_case(float dpi)
{
	static const uint32_t red = XUI_COLOR_RGBA(255, 0, 0, 255);
	static const uint32_t green = XUI_COLOR_RGBA(0, 255, 0, 255);
	static const uint32_t black = XUI_COLOR_RGBA(0, 0, 0, 255);
	xui_proxy_t proxy = xuiProxyXge();
	xui_context context = NULL;
	xui_widget root = NULL, parent = NULL, image = NULL, qr = NULL, first = NULL, last = NULL;
	xui_surface target = NULL, atlas = NULL, logo = NULL, whiteLogo = NULL;
	xui_surface_desc_t targetDesc = {.iWidth = SIDE, .iHeight = SIDE, .iKind = XUI_SURFACE_KIND_TEXTURE,
		.iFormat = XUI_SURFACE_FORMAT_RGBA8, .iFlags = XUI_SURFACE_USAGE_TARGET};
	xui_image_desc_t imageDesc = {.iSize = sizeof(imageDesc), .iMode = XUI_IMAGE_COVER,
		.iAlignX = XUI_ALIGN_CENTER, .iAlignY = XUI_ALIGN_CENTER};
	xui_qrcode_desc_t qrDesc = {.iSize = sizeof(qrDesc), .sValue = "hello", .iMinVersion = 1, .iMaxVersion = 1};
	unsigned char atlasPixels[12 * 8 * 4], logoPixels[8 * 8 * 4];
	int x, y, version, style;
	for (y = 0; y < 8; ++y) for (x = 0; x < 12; ++x) {
		unsigned char* p = atlasPixels + (y * 12 + x) * 4;
		p[0] = x < 6 ? 0 : 255; p[1] = x < 6 ? 255 : 0; p[2] = 0; p[3] = 255;
	}
	memset(logoPixels, 0, sizeof(logoPixels));
	for (x = 3; x < (int)sizeof(logoPixels); x += 4) logoPixels[x] = 255;
	REQUIRE(proxy.surfaceCreate(&proxy, &target, &targetDesc));
	REQUIRE(proxy.surfaceCreateRGBA(&proxy, &atlas, 12, 8, atlasPixels, 12 * 4, 0));
	REQUIRE(proxy.surfaceCreateRGBA(&proxy, &logo, 8, 8, logoPixels, 8 * 4, 0));
	memset(logoPixels, 255, sizeof(logoPixels));
	REQUIRE(proxy.surfaceCreateRGBA(&proxy, &whiteLogo, 8, 8, logoPixels, 8 * 4, 0));
	REQUIRE(xuiCreate(&context));
	REQUIRE(xuiSetProxy(context, &proxy));
	REQUIRE(xuiInputViewport(context, SIDE, SIDE));
	REQUIRE(xuiInputDpi(context, dpi));
	REQUIRE(xuiWidgetCreate(context, &root));
	REQUIRE(xuiSetRootWidget(context, root));
	REQUIRE(xuiWidgetSetCacheRenderCallback(root, clear, &proxy));
	REQUIRE(xuiWidgetCreate(context, &first));
	REQUIRE(xuiWidgetAddChild(root, first));
	REQUIRE(xuiWidgetSetRect(first, (xui_rect_t){1, 1, 4, 4}));
	REQUIRE(xuiWidgetSetFocusable(first, 1));
	REQUIRE(xuiWidgetCreate(context, &parent));
	REQUIRE(xuiWidgetAddChild(root, parent));
	REQUIRE(xuiWidgetSetFocusable(parent, 0));
	REQUIRE(xuiWidgetSetRect(parent, (xui_rect_t){16, 13, 37, 29}));
	REQUIRE(xuiWidgetSetOverflow(parent, XUI_OVERFLOW_HIDDEN));
	imageDesc.pSurface = atlas;
	REQUIRE(xuiImageCreate(context, &image, &imageDesc));
	REQUIRE(xuiImageSetSource(image, (xui_rect_t){7, 2, 4, 4}));
	REQUIRE(xuiWidgetAddChild(parent, image));
	REQUIRE(xuiWidgetSetRect(image, (xui_rect_t){10, 8, 47, 32}));
	REQUIRE(xuiWidgetCreate(context, &last));
	REQUIRE(xuiWidgetAddChild(root, last));
	REQUIRE(xuiWidgetSetRect(last, (xui_rect_t){6, 1, 4, 4}));
	REQUIRE(xuiWidgetSetFocusable(last, 1));
	REQUIRE(xuiLayout(context));
	CHECK(xuiGetVirtualDpi(context) == dpi);
	REQUIRE(read_frame(context, &proxy, target));
	{
		xui_rect_t r = xuiImageGetDrawRect(image);
		CHECK(r.fX == 0 && r.fY == -7 && r.fW == 47 && r.fH == 47);
	}
	CHECK(pixel(26, 21) == red && pixel(52, 41) == red);
	CHECK(pixel(25, 21) == XUI_COLOR_WHITE && pixel(26, 20) == XUI_COLOR_WHITE);
	CHECK(pixel(53, 41) == XUI_COLOR_WHITE && pixel(52, 42) == XUI_COLOR_WHITE);
	CHECK(xuiHitTest(context, 52, 41, 0) == image && xuiHitTest(context, 53, 41, 0) != image);
	REQUIRE(xuiWidgetSetHitTestVisible(image, 0));
	CHECK(xuiHitTest(context, 52, 41, 0) == parent);
	REQUIRE(xuiWidgetSetHitTestVisible(image, 1));
	REQUIRE(xuiFocusNext(context, 1));
	CHECK(xuiGetFocusWidget(context) == first);
	REQUIRE(xuiFocusNext(context, 1));
	CHECK(xuiGetFocusWidget(context) == last);
	REQUIRE(xuiInputPointerDown(context, 50, 38, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
	REQUIRE(xuiDispatchPendingEvents(context));
	CHECK(xuiGetPointerCapture(context) == NULL && xuiGetFocusWidget(context) != image);
	REQUIRE(xuiInputPointerUp(context, 50, 38, XUI_POINTER_BUTTON_LEFT, 0));
	REQUIRE(xuiDispatchPendingEvents(context));
	REQUIRE(xuiImageSetSource(image, (xui_rect_t){1, 2, 4, 4}));
	REQUIRE(read_frame(context, &proxy, target));
	CHECK(pixel(26, 21) == green && pixel(52, 41) == green);
	accessible_image(image, parent, NULL);
	REQUIRE(xuiWidgetSetVisible(parent, 0));
	REQUIRE(read_frame(context, &proxy, target));
	CHECK(pixel(26, 21) == XUI_COLOR_WHITE && xuiHitTest(context, 52, 41, 0) != image);

	REQUIRE(xuiQrCodeCreate(context, &qr, &qrDesc));
	REQUIRE(xuiWidgetAddChild(root, qr));
	REQUIRE(xuiWidgetSetRect(qr, (xui_rect_t){9, 7, 221, 219}));
	REQUIRE(xuiQrCodeSetPadding(qr, 0));
	REQUIRE(xuiLayout(context));
	CHECK(xuiHitTest(context, 100, 100, 0) == qr);
	REQUIRE(xuiSetFocusWidget(context, last));
	REQUIRE(xuiFocusNext(context, 1));
	CHECK(xuiGetFocusWidget(context) == first);
	REQUIRE(xuiInputPointerDown(context, 100, 100, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
	REQUIRE(xuiDispatchPendingEvents(context));
	CHECK(xuiGetFocusWidget(context) != qr && xuiGetPointerCapture(context) == NULL);
	REQUIRE(xuiInputPointerUp(context, 100, 100, XUI_POINTER_BUTTON_LEFT, 0));
	REQUIRE(xuiDispatchPendingEvents(context));
	CHECK(strcmp(xuiQrCodeGetValue(qr), "hello") == 0);
	accessible_image(qr, root, "hello");
	for (version = 1; version <= XUI_QRCODE_MAX_VERSION; ++version) {
		int side = 17 + 4 * version, step = 219 / (side + 8);
		int left = 9 + (221 - side * step + 1) / 2, top = 7 + (219 - side * step + 1) / 2;
		REQUIRE(xuiQrCodeSetVersionRange(qr, version, version));
		for (style = 0; style < 3; ++style) {
			xui_surface icon = style == 0 ? NULL : (style == 1 ? logo : whiteLogo);
			REQUIRE(xuiQrCodeSetIcon(qr, icon, (xui_rect_t){0}, 120));
			REQUIRE(read_frame(context, &proxy, target));
			if (style == 0) {
				for (y = 7; y < 226; ++y) for (x = 9; x < 230; ++x) {
					int inside = x >= left && x < left + side * step && y >= top && y < top + side * step;
					int dark = inside && xuiQrCodeGetModule(qr, (x-left)/step, (y-top)/step);
					uint32_t expected = dark ? black : XUI_COLOR_WHITE;
					if (pixel(x, y) != expected) {
						fprintf(stderr, "QR pixel mismatch at %.2f dpi, version %d, xy %d,%d\n", dpi, version, x, y);
						CHECK(pixel(x, y) == expected);
						goto cleanup;
					}
					++g_checks;
				}
				if (version == 2) memcpy(g_plain, g_pixels, sizeof(g_plain));
			} else if (version == 2) {
				int hits = 0, outside = 0;
				int minX = left + 11 * step, minY = top + 11 * step;
				/* The version-2 center plate gets three full modules, including its padding. */
				for (y = 7; y < 226; ++y) for (x = 9; x < 230; ++x) {
					size_t index = ((size_t)y * SIDE + x) * 4;
					if (memcmp(g_plain + index, g_pixels + index, 4) != 0) {
						++hits;
						outside += x < minX || x >= minX + 3 * step || y < minY || y >= minY + 3 * step;
					}
				}
				CHECK(hits > 0 && outside == 0);
			}
			if (g_capture) {
				char name[48];
				snprintf(name, sizeof(name), "qr-%03d-%02d-%d.png", (int)(100*dpi), version, style);
				REQUIRE(xgeImageSavePNG(name, SIDE, SIDE, g_pixels, SIDE * 4));
			}
		}
	}

cleanup:
	if (context) xuiDestroy(context);
	if (whiteLogo) proxy.surfaceDestroy(&proxy, whiteLogo);
	if (logo) proxy.surfaceDestroy(&proxy, logo);
	if (atlas) proxy.surfaceDestroy(&proxy, atlas);
	if (target) proxy.surfaceDestroy(&proxy, target);
}

static int frame(void* user)
{
	const float dpis[] = {1, 1.25f, 1.5f, 2};
	int status = xgeBegin();
	(void)user;
	if (status == XGE_OK) {
		for (size_t i = 0; i < sizeof(dpis) / sizeof(dpis[0]); ++i) run_case(dpis[i]);
		status = xgeEnd();
	}
	xgeQuit();
	return status;
}

int main(int argc, char** argv)
{
	xge_desc_t desc = {.iWidth = SIDE, .iHeight = SIDE, .iFlags = XGE_INIT_OFFSCREEN,
		.iRunMode = XGE_RUN_GAME_LOOP, .sTitle = "xui_image_qrcode_native_test"};
	int status;
	if (argc > 2 || (argc == 2 && strcmp(argv[1], "--capture-qr") != 0)) return 2;
	g_capture = argc == 2;
	status = xgeInit(&desc);
	if (status == XGE_OK) status = xgeRun(frame, NULL);
	xgeUnit();
	printf("xui_image_qrcode_native_test: backend=%d frames=%d checks=%d failures=%d\n",
		status, g_frames, g_checks, g_failures);
	return status != XGE_OK || g_frames != 132 || g_failures != 0;
}
