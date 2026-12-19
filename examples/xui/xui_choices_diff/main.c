/* Run interactively, or use --capture output.png font.ttf 125 dark. */
#include "xge.h"
#include "xui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TRY(expr) do { int rc_ = (expr); if (rc_ != XUI_OK) { \
	fprintf(stderr, "%s:%d: %s returned %d\n", __FILE__, __LINE__, #expr, rc_); return rc_; \
} } while (0)

enum { W = 872, H = 656 };
static xui_context ui;
static xui_font font;
static xui_widget root, platforms, profile, modules, diff;
static xui_surface target;
static uint32_t paper;
static int frames, frameLimit;

static const xui_choice_item_t os[] = {
	{1,"Windows",0,1},{2,"Linux",0,1},{3,"macOS",0,0},{4,"Android",0,1},{5,"iOS",0,0}
};

static const xui_choice_item_t parts[] = {
	{0,"Core    核心运行时",1,1},{1,"Audio    声音",0,1},{2,"Physics    物理模拟",0,0},
	{3,"Shape    矢量图形",0,1},{4,"Video    视频解码",0,0},{5,"Particles    粒子系统",0,1},
	{6,"XR    虚拟现实",0,0},{7,"XUI    用户界面",0,1},{8,"SVG    图标导入",0,0},{9,"Profiler    性能分析",0,0}
};

static int refresh(void)
{
	const char* old = "[build]\nplatforms = Windows, Linux\nprofile = 桌面 / 调试\n[modules]\n"
		"core = true\naudio = true\nphysics = true\nshape = true\nxui = true";
	const char* names[] = {"core","audio","physics","shape","video","particles","xr","xui","svg","profiler"};
	char current[1024] = "[build]\nplatforms = ";
	int n = 0;
	for (int i = 0; i < 5; ++i) if (xuiMultiSelectIsSelected(platforms,os[i].iId)) {
		if (n++) strcat(current,", ");
		strcat(current,os[i].sText);
	}
	strcat(current,"\nprofile = ");
	strcat(current,xuiTreeSelectGetDisplayText(profile));
	strcat(current,"\n[modules]");
	for (int i = 0; i < 10; ++i) if (xuiTransferIsTarget(modules,i)) {
		strcat(current,"\n");
		strcat(current,names[i]);
		strcat(current," = true");
	}
	return xuiDiffViewSetTexts(diff,old,current);
}

static void updatePreview(xui_widget widget, void* user)
{
	(void)widget; (void)user;
	if (refresh() != XUI_OK) fprintf(stderr,"Could not refresh the preview\n");
}

static int toggleMode(xui_widget widget, const xui_event_t* event, void* user)
{
	(void)event; (void)user;
	int mode = xuiDiffViewGetMode(widget) == XUI_DIFF_UNIFIED ? XUI_DIFF_SIDE_BY_SIDE : XUI_DIFF_UNIFIED;
	int rc = xuiDiffViewSetMode(widget,mode);
	return rc == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : rc;
}

static int place(xui_widget w, float x, float y, float width, float height, const char* name)
{
	TRY(xuiWidgetAddChild(root,w));
	TRY(xuiWidgetSetRect(w,(xui_rect_t){x,y,width,height}));
	return xuiWidgetSetAccessibleName(w,name);
}

static int title(const char* text, float x, uint32_t color)
{
	xui_widget label;
	xui_label_desc_t desc = {.iSize=sizeof(desc),.pFont=font,.sText=text,.iTextColor=color,
		.iTextFlags=XUI_TEXT_ALIGN_LEFT|XUI_TEXT_ALIGN_MIDDLE};
	TRY(xuiLabelCreate(ui,&label,&desc));
	return place(label,x,10,380,28,text);
}

static int createControls(int dark)
{
	paper = dark ? 0x141c27ff : 0xf3f6faff;
	xui_choice_colors_t c = {.iBackground=dark ? 0x202b3bff : 0xffffffff,
		.iText=dark ? 0xe3ebf6ff : 0x203951ff,.iMuted=dark ? 0xa1b4cbff : 0x61768dff,
		.iBorder=dark ? 0x45566cff : 0xc4d1dfff,.iAccent=dark ? 0x5299edff : 0x226bc8ff,
		.iHover=dark ? 0x2b3b50ff : 0xe6edf7ff,.iSelected=dark ? 0x2c486aff : 0xe1efffff};
	TRY(xuiWidgetCreate(ui,&root));
	TRY(xuiSetRootWidget(ui,root));
	TRY(xuiWidgetSetRect(root,(xui_rect_t){0,0,W,H}));
	TRY(title("目标平台",24,c.iText));
	TRY(title("构建配置",468,c.iText));
	xui_multi_select_desc_t multi = {.iSize=sizeof(multi),.pFont=font,.arrItems=os,.iItemCount=5,
		.sPlaceholder="选择目标平台",.bSearchable=XUI_ENABLE_INPUT,.fRadius=5,.tColors=c,.fPopupHeight=182};
	TRY(xuiMultiSelectCreate(ui,&platforms,&multi));
	TRY(place(platforms,24,40,380,38,"目标平台"));

	const xui_tree_node_desc_t nodes[] = {
		{{.iId=0,.iParent=-1,.bEnabled=1,.bExpanded=1},"桌面"},
		{{.iId=1,.iParent=0,.bEnabled=1},"调试"},{{.iId=2,.iParent=0,.bEnabled=1},"发行"},
		{{.iId=3,.iParent=-1,.bEnabled=1,.bExpanded=1},"跨平台"},
		{{.iId=4,.iParent=3,.bEnabled=1},"性能测试"},{{.iId=5,.iParent=3,.bEnabled=1},"发行"}
	};
	xui_tree_select_desc_t tree = {.iSize=sizeof(tree),.pFont=font,.arrNodes=nodes,.iNodeCount=6,
		.bShowPath=1,.bLeafOnly=1,.sPlaceholder="选择构建配置",.bSearchable=XUI_ENABLE_INPUT,
		.fRadius=5,.tColors=c,.fPopupHeight=210};
	TRY(xuiTreeSelectCreate(ui,&profile,&tree));
	TRY(place(profile,468,40,380,38,"构建配置"));
	TRY(xuiTreeSelectSetSelected(profile,5));

	xui_transfer_desc_t transfer = {.iSize=sizeof(transfer),.arrItems=parts,.iItemCount=10,
		.pFont=font,.sSourceTitle="可用模块",.sTargetTitle="已启用模块",.bSearchable=XUI_ENABLE_INPUT,
		.fRadius=4,.fItemHeight=30,.tColors=c};
	TRY(xuiTransferCreate(ui,&modules,&transfer));
	TRY(place(modules,24,94,824,226,"模块选择"));
	TRY(xuiTransferSetMarked(modules,2,1));
	TRY(xuiTransferSetMarked(modules,8,1));
#if XUI_ENABLE_INPUT
	TRY(xuiInputSetPlaceholder(xuiMultiSelectGetSearchInput(platforms),"搜索平台"));
	TRY(xuiInputSetPlaceholder(xuiTreeSelectGetSearchInput(profile),"搜索配置"));
	TRY(xuiInputSetPlaceholder(xuiTransferGetSearchInput(modules,0),"搜索可用模块"));
	TRY(xuiInputSetPlaceholder(xuiTransferGetSearchInput(modules,1),"搜索已启用模块"));
#endif
	xui_diff_view_desc_t compare = {.iSize=sizeof(compare),.pFont=font,.sLeftTitle="上次构建    build.ini",
		.sRightTitle="当前配置    build.ini",.fLineHeight=26,.tColors=c,
		.iDeleteBackground=dark ? 0x492934ff : 0,.iInsertBackground=dark ? 0x163f39ff : 0,
		.iDeleteText=dark ? 0xff9caaff : 0,.iInsertText=dark ? 0x69d9b0ff : 0};
	TRY(xuiDiffViewCreate(ui,&diff,&compare));
	TRY(place(diff,24,340,824,292,"配置差异"));
	TRY(xuiHotKeyRegister(ui,diff,XUI_KEY_F6,0,toggleMode,NULL));
	TRY(xuiMultiSelectSetOnChange(platforms,updatePreview,NULL));
	TRY(xuiTreeSelectSetOnChange(profile,updatePreview,NULL));
	TRY(xuiTransferSetOnChange(modules,updatePreview,NULL));
	TRY(refresh());
	return xuiUpdate(ui,0);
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
		TRY(xuiContextXgeLoadFont(ui, &font, argv[3], 16, XUI_FONT_FORMAT_TTF));
		TRY(xuiSetDefaultFont(ui, font));
	}
	TRY(xuiContextXgeCreateSurfaceRGBA(ui, &target, W, H, NULL, 0,
		XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED));
	TRY(createControls(!strcmp(argv[argc-1], "dark") || (offscreen && argc > 5 && !strcmp(argv[5],"dark"))));
	if (offscreen && argc > 6) {
		if (!strcmp(argv[6],"multi")) TRY(xuiMultiSelectSetOpen(platforms,1));
		if (!strcmp(argv[6],"tree")) TRY(xuiTreeSelectSetOpen(profile,1));
		if (!strcmp(argv[6],"unified")) {
			TRY(xuiInputKeyDown(ui,XUI_KEY_F6,0));
			TRY(xuiInputKeyUp(ui,XUI_KEY_F6,0));
			TRY(xuiDispatchPendingEvents(ui));
			if (xuiDiffViewGetMode(diff) != XUI_DIFF_UNIFIED) return XUI_ERROR;
		}
	}
	if (offscreen) return capture(argv[2], dpi);
	if (argc > 2 && !strcmp(argv[1], "--frames")) frameLimit = atoi(argv[2]);
	return xgeRun(frame, NULL);
}

int main(int argc, char** argv)
{
	int offscreen = argc > 1 && !strcmp(argv[1], "--capture");
	if (offscreen && argc < 5) return 1;
	xge_desc_t app = {.iWidth = W, .iHeight = H, .sTitle = "XUI Choices and Diff   |   F6  Split / Unified", .iTargetFPS = 60,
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
	if (rc != XUI_OK) fprintf(stderr, "XUI Choices and Diff failed (%d)\n", rc);
	return rc != XUI_OK;
}
