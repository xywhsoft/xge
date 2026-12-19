#ifndef XUI_CONTROL_FIXTURE_H
#define XUI_CONTROL_FIXTURE_H

#include "xge.h"
#include "xui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
	fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); exit(1); \
} } while (0)
#define OK(expr) do { int rc_ = (expr); if (rc_ != XUI_OK) { \
	fprintf(stderr, "%s:%d: %s returned %d\n", __FILE__, __LINE__, #expr, rc_); exit(1); \
} } while (0)

enum { W = 320, H = 192 };
static xge_graphics_context graphics;
static xui_context ui;
static xui_widget root, w;
static xui_surface target;
static unsigned char pixels[H][W][4];

static void start(void)
{
	xge_desc_t app = {.iWidth = 64, .iHeight = 64, .iRunMode = XGE_RUN_MANUAL, .iFlags = XGE_INIT_OFFSCREEN};
	OK(xgeInit(&app));
	OK(xgeGraphicsContextCreateOffscreenOwned(&graphics, 64, 64, NULL));
	xui_context_desc_t desc;
	xuiContextDescDefault(&desc);
	desc.iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED;
	OK(xuiCreateEx(&desc, &ui));
	OK(xuiInputViewport(ui, W, H));
	OK(xuiWidgetCreate(ui, &root));
	OK(xuiSetRootWidget(ui, root));
	OK(xuiWidgetSetRect(root, (xui_rect_t){0, 0, W, H}));
	OK(xuiContextXgeCreateSurfaceRGBA(ui, &target, W, H, NULL, 0,
		XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED));
}

static void attach(float x, float y, float width, float height)
{
	OK(xuiWidgetAddChild(root, w));
	OK(xuiWidgetSetRect(w, (xui_rect_t){x, y, width, height}));
}

static void draw(float delta)
{
	xui_rect_i_t area = {0, 0, W, H};
	xui_surface_read_extent_t size;
	OK(xgeBegin());
	OK(xuiUpdate(ui, delta));
	OK(xuiSurfaceClear(target, 0));
	OK(xuiRender(ui, target, &area, 1));
	OK(xuiSurfaceReadPixels(target, pixels, W * 4, &size));
	CHECK(size.iWidth == W && size.iHeight == H);
	OK(xgeEnd());
}

static void finish(void)
{
	OK(xuiSurfaceReleaseChecked(target));
	OK(xuiDestroyChecked(ui));
	OK(xgeGraphicsContextReleaseChecked(graphics));
	OK(xgeUnitChecked());
}

#endif
