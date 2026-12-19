/* Run interactively, or use --capture output.png font.ttf 125 dark. */
#include "xge.h"
#include "xui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TRY(expr) do { int rc_ = (expr); if (rc_ != XUI_OK) { \
	fprintf(stderr, "%s:%d: %s returned %d\n", __FILE__, __LINE__, #expr, rc_); return rc_; \
} } while (0)

enum { W = 752, H = 452 };
static xui_context ui;
static xui_font font;
static xui_widget root, grid;
static xui_surface target;
static uint32_t paper;
static int frames, frameLimit;

#define ITEM(id, parent, open, name, kind, mesh, material, layer) \
	{id, parent, (const char*[]){name, kind, mesh, material, layer}, 5, open, 0, 0}

/* All display data is copied. Keys and parent IDs are independent of row order. */
static int createControls(int dark)
{
	const xui_table_view_column_t columns[] = {
		{.sTitle = "场景层级", .fWidth = 246, .fMinWidth = 100},
		{.sTitle = "类型", .fWidth = 102, .fMinWidth = 70},
		{.sTitle = "三角面数", .iType = XUI_TABLE_CELL_TYPE_INT, .iAlign = XUI_TEXT_ALIGN_RIGHT,
			.fWidth = 108, .fMinWidth = 74},
		{.sTitle = "材质", .fWidth = 152, .fMinWidth = 70},
		{.sTitle = "渲染层", .fWidth = 110, .fMinWidth = 70}
	};
	const xui_tree_grid_node_t objects[] = {
		ITEM(1, -1, 1, "白帆港", "场景", "", "", ""),
		ITEM(2, 1, 1, "环境", "分组", "", "", ""),
		ITEM(3, 2, 0, "天空盒", "网格", "12", "Sky / Dawn", "背景"),
		ITEM(4, 2, 0, "朝阳", "平行光", "", "", "全局"),
		ITEM(5, 1, 1, "建筑", "分组", "", "", ""),
		ITEM(6, 5, 1, "西岸灯塔", "预制体", "", "", ""),
		ITEM(7, 6, 0, "塔身", "网格", "3648", "Stone / White", "静态"),
		ITEM(8, 6, 0, "信号灯", "网格", "512", "Glass / Amber", "发光"),
		ITEM(9, 5, 0, "木栈桥", "网格", "1872", "Wood / Pine", "静态"),
		ITEM(10, 1, 0, "植被", "分组", "", "", ""),
		ITEM(11, 10, 0, "海岸松", "网格", "1456", "Leaf / Pine", "静态"),
		ITEM(12, 10, 0, "芦苇", "网格", "480", "Leaf / Reed", "静态"),
		ITEM(13, 1, 0, "海面", "网格", "8192", "Water / Ocean", "透明"),
		ITEM(14, 1, 0, "主相机", "相机", "", "", "全局")
	};
	paper = dark ? 0x141b24ff : 0xf3f6faff;
	uint32_t field = dark ? 0x1e2835ff : 0xffffffff;
	uint32_t ink = dark ? 0xdce6f3ff : 0x223954ff;
	uint32_t border = dark ? 0x354455ff : 0xe0e7f0ff;
	xui_tree_grid_desc_t desc = {
		.iSize = sizeof(desc), .pFont = font, .arrColumns = columns, .iColumnCount = 5,
		.arrNodes = objects, .iNodeCount = (int)(sizeof(objects) / sizeof(objects[0])),
		.fRowHeight = 32, .fHeaderHeight = 34, .fIndent = 22,
		.bEditable = XUI_ENABLE_TABLE_GRID,
		.tColors = {.iBackgroundColor = field, .iHeaderColor = dark ? 0x2c3a4aff : 0xe8eff8ff,
			.iHeaderTextColor = ink, .iRowColor = field, .iTextColor = ink,
			.iAltRowColor = dark ? 0x212d3aff : 0xf9fbfeff, .iGridColor = border,
			.iHoverColor = dark ? 0x30475fff : 0xe8f3ffff, .iSelectedColor = 0x246ccbff}
	};
	TRY(xuiWidgetCreate(ui, &root));
	TRY(xuiSetRootWidget(ui, root));
	TRY(xuiWidgetSetRect(root, (xui_rect_t){0, 0, W, H}));
	TRY(xuiTreeGridCreate(ui, &grid, &desc));
	TRY(xuiWidgetAddChild(root, grid));
	TRY(xuiWidgetSetRect(grid, (xui_rect_t){16, 16, W - 32, H - 32}));
	TRY(xuiWidgetSetAccessibleName(grid, "场景层级"));
	TRY(xuiUpdate(ui, 0));
	return xuiTreeGridSetSelected(grid, 8, 0);
}

static int paint(float delta)
{
	xui_rect_i_t area = {0, 0, W, H};
	TRY(xuiUpdate(ui, delta));
	TRY(xuiSurfaceClear(target, paper));
	return xuiRender(ui, target, &area, 1);
}

static int frame(void* user)
{
	(void)user;
	TRY(xgeBegin());
	TRY(xuiPumpInput(ui));
	float dt = xgeGetDelta();
	TRY(paint(dt));
	xgeClear(paper);
	xui_rect_t full = {0, 0, W, H};
	TRY(xuiContextXgeDrawSurface(ui, target, full, full, XUI_COLOR_WHITE, XUI_SURFACE_DRAW_SCREEN_SPACE));
	TRY(xgeEnd());
	if (frameLimit && ++frames >= frameLimit) xgeQuit();
	return XGE_OK;
}

static int capture(const char* path, int dpi)
{
	int width = W * dpi / 100, height = H * dpi / 100, stride = 4 * width;
	void* pixels = malloc((size_t)stride * height);
	if (!pixels) return XUI_ERROR_OUT_OF_MEMORY;
	xui_surface_read_extent_t size;
	int rc = xgeBegin();
	if (rc == XGE_OK) {
		rc = paint(0.15f);
		if (rc == XUI_OK) rc = xuiSurfaceReadPixels(target, pixels, stride, &size);
		if (rc == XUI_OK && (width != size.iWidth || height != size.iHeight)) rc = XUI_ERROR;
		if (rc == XUI_OK) rc = xgeImageSavePNG(path, width, height, pixels, stride);
		int end = xgeEnd();
		if (rc == XUI_OK) rc = end;
	}
	free(pixels);
	return rc;
}

static int run(int argc, char** argv, int offscreen)
{
	int dpi = offscreen ? atoi(argv[4]) : 100;
	if (dpi != 100 && dpi != 125 && dpi != 150 && dpi != 200) return XUI_ERROR_INVALID_ARGUMENT;
	TRY(xuiCreateXge(&ui));
	TRY(xuiSetRenderScale(ui, dpi / 100.0f));
	TRY(xuiInputViewport(ui, W, H));
	if (offscreen) {
		TRY(xuiContextXgeLoadFont(ui, &font, argv[3], 14, XUI_FONT_FORMAT_TTF));
		TRY(xuiSetDefaultFont(ui, font));
	}
	TRY(xuiContextXgeCreateSurfaceRGBA(ui, &target, W, H, NULL, 0,
		XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED));
	TRY(createControls(!strcmp(argv[argc-1], "dark")));
	if (offscreen) return capture(argv[2], dpi);
	if (argc > 2 && !strcmp(argv[1], "--frames")) frameLimit = atoi(argv[2]);
	return xgeRun(frame, NULL);
}

int main(int argc, char** argv)
{
	int offscreen = argc > 1 && !strcmp(argv[1], "--capture");
	if (offscreen && argc < 5) return 1;
	xge_desc_t app = {.iWidth = W, .iHeight = H, .sTitle = "XUI TreeGrid", .iTargetFPS = 60,
		.iRunMode = offscreen ? XGE_RUN_MANUAL : XGE_RUN_GAME_LOOP,
		.iFlags = offscreen ? XGE_INIT_OFFSCREEN : XGE_INIT_WINDOW | XGE_INIT_VSYNC};
	xge_graphics_context graphics = NULL;
	if (xgeInit(&app) != XGE_OK) return 1;
	int rc = offscreen ? xgeGraphicsContextCreateOffscreenOwned(&graphics, 64, 64, NULL) : XGE_OK;
	if (rc == XGE_OK) rc = run(argc, argv, offscreen);
	if (target) xuiSurfaceReleaseChecked(target);
	if (ui) xuiDestroyChecked(ui);
	if (font) xuiFontReleaseChecked(font);
	if (graphics) xgeGraphicsContextReleaseChecked(graphics);
	xgeUnitChecked();
	if (rc != XUI_OK) fprintf(stderr, "XUI TreeGrid failed (%d)\n", rc);
	return rc != XUI_OK;
}
