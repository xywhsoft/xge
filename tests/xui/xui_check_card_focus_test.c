#include "xge.h"
#include "xui.h"

#include <stdio.h>
#include <string.h>

enum { WIDTH = 184, HEIGHT = 96 };

static const uint32_t border = XUI_COLOR_RGBA(110, 130, 150, 255);
static const uint32_t normal = XUI_COLOR_RGBA(32, 48, 64, 255);
static const uint32_t hover = XUI_COLOR_RGBA(48, 80, 120, 255);
static const uint32_t active = XUI_COLOR_RGBA(80, 104, 136, 255);
static const uint32_t checked = XUI_COLOR_RGBA(64, 96, 80, 255);
static const uint32_t ring = XUI_COLOR_RGBA(255, 216, 32, 255);
static int failures;
static int samples;

#define REQUIRE(expr) do { if (!(expr)) { \
	fprintf(stderr, "Setup/input failed at line %d: %s\n", __LINE__, #expr); \
	++failures; goto cleanup; \
} } while (0)

static uint32_t rgba(const unsigned char* p)
{
	return XUI_COLOR_RGBA(p[0], p[1], p[2], p[3]);
}

static void sample(xui_context ui, xui_surface target, const char* phase,
	int is_checked, int show_ring, uint32_t fill)
{
	const xui_rect_i_t damage = {0, 0, WIDTH, HEIGHT};
	unsigned char pixels[HEIGHT][WIDTH][4];
	uint32_t edge, center;
	REQUIRE(xuiSurfaceClear(target, 0) == XUI_OK &&
		xuiRender(ui, target, &damage, 1) == XUI_OK &&
		xuiSurfaceReadRGBA(target, pixels, WIDTH * 4) == XUI_OK);
	/* Center of the inset left stroke and a separate point inside the fill. */
	edge = rgba(pixels[42][14]);
	center = rgba(pixels[42][80]);
	++samples;
	/* The stroke sits inside the outer edge even when the card has square corners. */
	if ( !strcmp(phase, "idle") ) {
		if ( rgba(pixels[42][12]) != border || rgba(pixels[42][155]) != border ||
		     rgba(pixels[12][80]) != border || rgba(pixels[75][80]) != border ||
		     rgba(pixels[42][13]) != fill || rgba(pixels[42][154]) != fill ) {
			fprintf(stderr, "checked=%d: outer edge %08x, adjacent pixel %08x\n",
				is_checked, rgba(pixels[42][12]), rgba(pixels[42][13]));
			++failures;
		}
	}
	if (edge != (show_ring ? ring : fill) || center != fill) {
		fprintf(stderr, "checked=%d %s: ring probe %08x (expected %08x), fill %08x (expected %08x)\n",
			is_checked, phase, edge, show_ring ? ring : fill, center, fill);
		++failures;
	}
cleanup:
	return;
}

static void focus_cases(void)
{
	xui_context ui = NULL;
	xui_widget root = NULL, card = NULL;
	xui_surface target = NULL;

	const xui_surface_desc_t surface_desc = {XUI_SURFACE_KIND_TEXTURE, XUI_SURFACE_FORMAT_RGBA8,
		WIDTH, HEIGHT, XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	const xui_check_card_desc_t card_desc = {.iSize = sizeof(card_desc), .fFocusWidth = 3,
		.iBorderColor = border, .iCheckedBorderColor = border,
		.iFocusColor = ring, .iBackgroundColor = normal, .iHoverBackgroundColor = hover,
		.iActiveBackgroundColor = active, .iCheckedBackgroundColor = checked};

	REQUIRE(xuiCreate(&ui) == XUI_OK &&
		xuiInputViewport(ui, WIDTH, HEIGHT) == XUI_OK && xuiSurfaceCreate(ui, &target, &surface_desc) == XUI_OK);
	REQUIRE(xuiWidgetCreate(ui, &root) == XUI_OK && xuiSetRootWidget(ui, root) == XUI_OK &&
		xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK &&
		xuiWidgetSetRect(root, (xui_rect_t){0, 0, WIDTH, HEIGHT}) == XUI_OK &&
		xuiCheckCardCreate(ui, &card, &card_desc) == XUI_OK && xuiWidgetAddChild(root, card) == XUI_OK &&
		xuiWidgetSetRect(card, (xui_rect_t){12, 12, 144, 64}) == XUI_OK && xuiLayout(ui) == XUI_OK);

	for (int i = 0; i <= 1; ++i) {
		uint32_t idle = i ? checked : normal;
		int changes = xuiCheckCardGetChangeCount(card);
		REQUIRE(xuiCheckCardSetChecked(card, i) == XUI_OK && xuiSetFocusWidget(ui, NULL) == XUI_OK &&
			xuiInputPointerMove(ui, 170, 42, 0) == XUI_OK && xuiDispatchPendingEvents(ui) == XUI_OK);
		sample(ui, target, "idle", i, 0, idle);
		REQUIRE(xuiInputPointerMove(ui, 80, 42, 0) == XUI_OK && xuiDispatchPendingEvents(ui) == XUI_OK);
		sample(ui, target, "unfocused hover", i, 0, hover);
		REQUIRE(xuiInputKeyDown(ui, XUI_KEY_TAB, 0) == XUI_OK && xuiInputKeyUp(ui, XUI_KEY_TAB, 0) == XUI_OK &&
			xuiDispatchPendingEvents(ui) == XUI_OK && xuiGetFocusWidget(ui) == card);
		sample(ui, target, "Tab focus while hovered", i, 1, hover);
		REQUIRE(xuiInputKeyDown(ui, XUI_KEY_SPACE, 0) == XUI_OK);
		sample(ui, target, "Space held", i, 1, active);
		REQUIRE(xuiInputKeyDown(ui, XUI_KEY_ESCAPE, 0) == XUI_OK && xuiInputKeyUp(ui, XUI_KEY_ESCAPE, 0) == XUI_OK &&
			xuiInputKeyUp(ui, XUI_KEY_SPACE, 0) == XUI_OK);
		sample(ui, target, "after Escape cancels Space", i, 1, hover);
		REQUIRE(xuiInputPointerDown(ui, 80, 42, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
			xuiDispatchPendingEvents(ui) == XUI_OK);
		sample(ui, target, "left button held", i, 1, active);
		REQUIRE(xuiInputPointerMove(ui, 170, 42, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
			xuiInputPointerUp(ui, 170, 42, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
			xuiDispatchPendingEvents(ui) == XUI_OK &&
			xuiCheckCardGetChecked(card) == i && xuiCheckCardGetChangeCount(card) == changes);
		sample(ui, target, "focused after outside release", i, 1, idle);
		REQUIRE(xuiWidgetSetEnabled(root, 0) == XUI_OK);
		sample(ui, target, "disabled by ancestor", i, 0, idle);
		REQUIRE(xuiWidgetSetEnabled(root, 1) == XUI_OK);
	}
cleanup:
	if (ui != NULL) xuiDestroy(ui);
	if (target != NULL) xuiSurfaceReleaseChecked(target);
}

static int frame(void* user)
{
	int status = xgeBegin();
	(void)user;
	if (status == XGE_OK) {
		focus_cases();
		status = xgeEnd();
	}
	xgeQuit();
	return status;
}

int main(void)
{
	const xge_desc_t desc = {.iWidth = WIDTH, .iHeight = HEIGHT, .iFlags = XGE_INIT_OFFSCREEN,
		.iRunMode = XGE_RUN_GAME_LOOP, .sTitle = "CheckCard focus readback"};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	printf("CheckCard native focus: %d rendered samples, %d failures (backend status %d)\n", samples, failures, status);
	return status != XGE_OK || failures != 0 || samples != 16;
}
