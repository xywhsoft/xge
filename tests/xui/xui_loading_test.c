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
	memcpy(reference, pixels, sizeof(pixels));
	OK(xuiWidgetSetVisible(root, 0));
	draw(0.25f);
	OK(xuiWidgetSetVisible(root, 1));
	draw(0);
	CHECK(!memcmp(reference, pixels, sizeof(pixels)));
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	OK(xuiWidgetGetAccessibleNode(w, 0, &node));
	CHECK(node.iRole == XUI_ACCESSIBLE_ROLE_PROGRESS && !node.tRange.iSize);
	finish();
	puts("Loading passed");
	return 0;
}
