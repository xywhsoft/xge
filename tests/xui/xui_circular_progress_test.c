#include "xui_control_fixture.h"

static int alpha(int x, int y)
{
	return pixels[y][x][3];
}

int main(void)
{
	start();
	xui_circular_progress_desc_t desc = {.fValue = NAN};
	CHECK(xuiCircularProgressCreate(ui, &w, &desc) == XUI_ERROR_INVALID_ARGUMENT && !w);
	OK(xuiCircularProgressCreate(ui, &w, NULL));
	attach(10, 10, 160, 100);
	CHECK(xuiCircularProgressGetThickness(w) == 6 && xuiCircularProgressGetClockwise(w));
	CHECK(xuiCircularProgressSetThickness(w, 0) == XUI_ERROR_INVALID_ARGUMENT);
	CHECK(xuiCircularProgressSetValue(root, 10) == XUI_ERROR_INVALID_ARGUMENT);
	OK(xuiCircularProgressSetRange(w, 100, -100));
	OK(xuiCircularProgressSetTextTemplate(w, "{value} / {max}"));
	OK(xuiCircularProgressSetValue(w, 500));
	CHECK(xuiCircularProgressGetValue(w) == 100 && xuiCircularProgressGetRate(w) == 1);
	CHECK(!strcmp(xuiCircularProgressGetDisplayText(w), "100 / 100"));
	OK(xuiCircularProgressSetTextTemplate(w, "%.0f%%"));
	OK(xuiCircularProgressSetValue(w, 0));
	CHECK(!strcmp(xuiCircularProgressGetDisplayText(w), "50%"));
	OK(xuiUpdate(ui, 0));
	unsigned revision = xuiWidgetGetAccessibilityRevision(w);
	OK(xuiCircularProgressSetTextTemplate(w, "50%"));
	CHECK(!strcmp(xuiCircularProgressGetTextTemplate(w), "50%"));
	OK(xuiUpdate(ui, 0));
	CHECK(xuiWidgetGetAccessibilityRevision(w) == revision);
	OK(xuiCircularProgressSetValue(w, 10));
	CHECK(!strcmp(xuiCircularProgressGetDisplayText(w), "50%"));
	OK(xuiUpdate(ui, 0));
	CHECK(xuiWidgetGetAccessibilityRevision(w) == ++revision);
	OK(xuiCircularProgressSetTextTemplate(w, "%.0f%%"));
	CHECK(!strcmp(xuiCircularProgressGetDisplayText(w), "55%"));
	OK(xuiUpdate(ui, 0));
	CHECK(xuiWidgetGetAccessibilityRevision(w) == ++revision);
	OK(xuiCircularProgressSetValue(w, 0));
	OK(xuiUpdate(ui, 0));
	CHECK(xuiWidgetGetAccessibilityRevision(w) == ++revision);
	OK(xuiCircularProgressSetTextTemplate(w, ""));
	OK(xuiUpdate(ui, 0));
	CHECK(xuiWidgetGetAccessibilityRevision(w) == ++revision);
	OK(xuiCircularProgressSetTextTemplate(w, NULL));
	OK(xuiUpdate(ui, 0));
	CHECK(xuiWidgetGetAccessibilityRevision(w) == revision);
	OK(xuiCircularProgressSetRange(w, 0, 100));
	OK(xuiCircularProgressSetColors(w, 0, XUI_COLOR_WHITE));
	OK(xuiCircularProgressSetThickness(w, 10));
	draw(0);
	CHECK(!alpha(90, 15) && !alpha(90, 60));
	OK(xuiCircularProgressSetValue(w, 25));
	draw(0);
	CHECK(alpha(122, 28) > 230 && !alpha(58, 28) && !alpha(90, 60));
	OK(xuiCircularProgressSetClockwise(w, 0));
	draw(0);
	CHECK(alpha(58, 28) > 230 && !alpha(122, 28));
	OK(xuiCircularProgressSetMode(w, XUI_CIRCULAR_PROGRESS_PIE));
	draw(0);
	CHECK(alpha(80, 50) > 230 && !alpha(100, 70));
	OK(xuiCircularProgressSetMode(w, XUI_CIRCULAR_PROGRESS_RING));
	OK(xuiCircularProgressSetCap(w, XUI_CIRCULAR_PROGRESS_CAP_ROUND));
	OK(xuiCircularProgressSetColors(w, 0, XUI_COLOR_RGBA(40, 100, 200, 128)));
	const float rates[] = {1, 15, 50, 99, 100};
	for (size_t i = 0; i < sizeof(rates) / sizeof(rates[0]); ++i) {
		OK(xuiCircularProgressSetValue(w, rates[i]));
		draw(0);
		for (int y = 0; y < H; ++y)
			for (int x = 0; x < W; ++x) CHECK(alpha(x, y) <= 132);
	}
	CHECK(alpha(90, 15) > 120 && !alpha(90, 60));
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	OK(xuiWidgetGetAccessibleNode(w, 0, &node));
	CHECK(node.iRole == XUI_ACCESSIBLE_ROLE_PROGRESS && node.tRange.fValue == 100);
	OK(xuiCircularProgressSetRange(w, 1, 1));
	float lo, hi;
	OK(xuiCircularProgressGetRange(w, &lo, &hi));
	CHECK(lo == 1 && hi > lo);
	finish();
	puts("CircularProgress passed");
	return 0;
}
