#include "xui_control_fixture.h"

static unsigned char reference[H][W][4];

static int changed(float delta)
{
	memcpy(reference, pixels, sizeof(pixels));
	draw(delta);
	return memcmp(reference, pixels, sizeof(pixels)) != 0;
}

int main(void)
{
	start();
	xui_loading_desc_t desc = {.fPeriod = 1, .bPaused = 1};
	OK(xuiLoadingCreate(ui, &w, &desc));
	attach(0, 0, 80, 80);
	CHECK(!xuiWidgetGetHitTestVisible(w) && !xuiWidgetGetFocusable(w));
	CHECK(xuiLoadingSetPeriod(w, NAN) == XUI_ERROR_INVALID_ARGUMENT);
	CHECK(xuiLoadingSetThickness(w, -1) == XUI_ERROR_INVALID_ARGUMENT);
	CHECK(xuiLoadingSetMode(w, 3) == XUI_ERROR_INVALID_ARGUMENT);
	draw(0);
	CHECK(xuiLoadingSetRunning(NULL, 1) == XUI_ERROR_INVALID_ARGUMENT);
	CHECK(xuiLoadingSetRunning(root, 1) == XUI_ERROR_INVALID_ARGUMENT);
	CHECK(xuiLoadingSetPeriod(w, INFINITY) == XUI_ERROR_INVALID_ARGUMENT && xuiLoadingGetPeriod(w) == 1);
	OK(xuiLoadingSetThickness(w, xuiLoadingGetThickness(w)));
	CHECK(!changed(0.2f));
	OK(xuiLoadingSetRunning(w, 1));
	CHECK(!changed(0.01f));
	CHECK(changed(0.06f));
	xui_surface surface = xuiWidgetGetCacheSurface(w, xuiWidgetGetStateId(w));
	CHECK(changed(0.25f));
	CHECK(surface && surface == xuiWidgetGetCacheSurface(w, xuiWidgetGetStateId(w)));
	OK(xuiLoadingSetRunning(w, 0));
	CHECK(!changed(0.75f));
	OK(xuiLoadingSetMode(w, XUI_LOADING_DOTS));
	CHECK(changed(0));
	OK(xuiLoadingSetRunning(w, 1));
	CHECK(!changed(0.01f));
	CHECK(changed(0.125f));
	CHECK(!changed(4.0f) && changed(4.125f));
	memcpy(reference, pixels, sizeof(pixels));
	OK(xuiWidgetSetVisible(root, 0));
	draw(0.25f);
	OK(xuiWidgetSetVisible(root, 1));
	draw(0);
	CHECK(!memcmp(reference, pixels, sizeof(pixels)));
	/* A transparent fill has no animated pixels, even with a visible track. */
	OK(xuiLoadingSetColors(w, XUI_COLOR_WHITE, XUI_COLOR_RGBA(80, 40, 10, 0)));
	draw(0);
	OK(xuiUpdate(ui, 0.125f));
	CHECK(xuiLoadingGetRunning(w) && !(xuiWidgetGetDirtyFlags(w) & XUI_WIDGET_DIRTY_CACHE));
	OK(xuiLoadingSetColors(w, XUI_COLOR_WHITE, XUI_COLOR_WHITE));
	CHECK(changed(0) && changed(0.125f));
	OK(xuiLoadingSetMode(w, XUI_LOADING_ARC));
	xui_style_property_t hidden = {.iSize = sizeof(hidden), .sName = "loading.fill.color",
		.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_COLOR, .iColor = 0}};
	OK(xuiWidgetSetInlineStyle(w, &hidden, 1));
	draw(0);
	OK(xuiUpdate(ui, 0.125f));
	CHECK(!(xuiWidgetGetDirtyFlags(w) & XUI_WIDGET_DIRTY_CACHE));
	OK(xuiWidgetSetInlineStyle(w, NULL, 0));
	OK(xuiLoadingSetColors(w, 0, XUI_COLOR_WHITE));
	CHECK(changed(0) && changed(0.125f));
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	OK(xuiWidgetGetAccessibleNode(w, 0, &node));
	CHECK(node.iRole == XUI_ACCESSIBLE_ROLE_PROGRESS && !node.tRange.iSize);
	finish();
	puts("Loading passed");
	return 0;
}
