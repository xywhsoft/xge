/* Exercise independent radii against live, warmed caches. All images below are
 * copies of XGE readbacks. Each row compares the default with the API setting. */
#include "xge.h"
#include "xui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REQUIRE(expr) do { if (!(expr)) { \
	fprintf(stderr, "%s:%d %s\n", name, __LINE__, #expr); exit(1); \
} } while (0)
#define OK(expr) do { int result_ = (expr); if (result_ != XUI_OK) { \
	fprintf(stderr, "%s:%d %s returned %d\n", name, __LINE__, #expr, result_); exit(1); \
} } while (0)

enum { W = 448, H = 528, LABEL = 144, PW = W * 2, PH = H * 2, STRIDE = PW * 4 };
typedef uint32_t frame[PH][PW];
static frame square, rounded, sample, styled;
static const char* name = "extended radius";
static const char* fontFile;
static int width, height, dpi, failures, checks;
static xui_context ui;
static xui_font font;
static xui_widget root, w;
static xui_toast toast;
static xui_msgbox box;
static xui_msgtip tip;
static xui_surface target;
static uint32_t *sheet;
static int sheetWidth, sheetHeight, labelWidth;

static void start(void)
{
	xui_context_desc_t desc;
	xuiContextDescDefault(&desc);
	desc.iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED;
	OK(xuiCreateEx(&desc, &ui));
	OK(xuiSetRenderScale(ui, dpi / 100.0f));
	OK(xuiInputViewport(ui, W, H));
	OK(xuiWidgetCreate(ui, &root));
	OK(xuiSetRootWidget(ui, root));
	OK(xuiWidgetSetRect(root, (xui_rect_t){0, 0, W, H}));
	OK(xuiContextXgeLoadFont(ui, &font, fontFile, 17, XUI_FONT_FORMAT_TTF));
	OK(xuiSetDefaultFont(ui, font));
	OK(xuiContextXgeCreateSurfaceRGBA(ui, &target, W, H, NULL, 0,
		XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED));
}

static void end(void)
{
	if (toast) OK(xuiToastDestroyChecked(toast));
	if (box) OK(xuiMsgBoxDestroyChecked(box));
	if (tip) OK(xuiMsgTipDestroyChecked(tip));
	toast = NULL;
	box = NULL;
	tip = NULL;
	w = NULL;
	OK(xuiSurfaceReleaseChecked(target));
	OK(xuiDestroyChecked(ui));
	OK(xuiFontReleaseChecked(font));
}

static void drawOn(frame pixels, uint32_t background)
{
	xui_rect_i_t area = {0, 0, W, H};
	xui_surface_read_extent_t size;
	OK(xgeBegin());
	OK(xuiUpdate(ui, 0.0f));
	OK(xuiSurfaceClear(target, background));
	OK(xuiRender(ui, target, &area, 1));
	OK(xuiSurfaceReadPixels(target, pixels, STRIDE, &size));
	REQUIRE(size.iWidth == width && size.iHeight == height);
	OK(xgeEnd());
}

static void draw(frame pixels)
{
	drawOn(pixels, 0xdce5efff);
}

static void label(const char* text, int x, int y, int span)
{
	xui_widget l;
	xui_label_desc_t desc = {.iSize = sizeof(desc), .pFont = font, .sText = text,
		.iTextColor = 0x24405eff, .iTextFlags = XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP};
	OK(xuiLabelCreate(ui, &l, &desc));
	OK(xuiWidgetAddChild(root, l));
	OK(xuiWidgetSetRect(l, (xui_rect_t){x, y, span, 32}));
}

static void attach(int h)
{
	OK(xuiWidgetAddChild(root, w));
	OK(xuiWidgetSetRect(w, (xui_rect_t){44, 24, 360, h}));
}

static void setup(int id)
{
	xui_widget part;
	int index, pane;
	switch (id) {
	case 0:
		OK(xuiPanelCreate(ui, &w, NULL));
		OK(xuiPanelSetTitle(w, "项目设置"));
		OK(xuiPanelSetBackgroundColor(w, 0xffffffff));
		OK(xuiPanelSetHeaderColor(w, 0xeef5ffff));
		OK(xuiPanelSetClientColor(w, 0xffffffff));
		OK(xuiPanelSetBorder(w, 1, 0x6787baff));
		attach(100);
		break;
	case 1:
		OK(xuiCheckCardCreate(ui, &w, NULL));
		OK(xuiCheckCardSetChecked(w, 1));
		attach(70);
		label("已选择", 54, 43, 100);
		break;
	case 2:
		OK(xuiTagInputCreate(ui, &w, NULL));
		OK(xuiTagInputAddTag(w, "渲染"));
		OK(xuiTagInputAddTag(w, "UI 框架"));
		attach(44);
		break;
	case 3:
		OK(xuiScrollBarCreate(ui, &w, NULL));
		OK(xuiScrollBarSetOrientation(w, XUI_ORIENTATION_HORIZONTAL));
		OK(xuiScrollBarSetButtonMode(w, XUI_SCROLLBAR_BUTTONS_OFF));
		OK(xuiScrollBarSetRange(w, 0, 100, 34));
		OK(xuiScrollBarSetValue(w, 40));
		OK(xuiScrollBarSetColors(w, 0xf6faffff, 0x3e6dcaff, 0x5881d6ff, 0x3158bfff, 0x235ae0ff, 0x93999fff));
		attach(18);
		break;
	case 4:
		OK(xuiTabsCreate(ui, &w, NULL));
		OK(xuiTabsAddPage(w, "概览", &part));
		OK(xuiTabsAddPage(w, "历史记录", &part));
		OK(xuiTabsAddPage(w, "选项", &part));
		attach(72);
		break;
	case 5:
		OK(xuiToolbarCreate(ui, &w, NULL));
		OK(xuiToolbarAddItem(w, "编辑", XUI_TOOLBAR_ITEM_TOGGLE, 1));
		OK(xuiToolbarAddItem(w, "预览", XUI_TOOLBAR_ITEM_BUTTON, 2));
		OK(xuiToolbarSetItemChecked(w, 0, 1));
		attach(44);
		break;
	case 6:
		OK(xuiStatusBarCreate(ui, &w, NULL));
		OK(xuiStatusBarAddText(w, XUI_STATUSBAR_SECTION_LEFT, "同步完成", 110, 1, 1));
		REQUIRE(xuiStatusBarAddText(w, XUI_STATUSBAR_SECTION_RIGHT, "UTF-8", 80, 0, 2) == 1);
		attach(38);
		OK(xuiUpdate(ui, 0));
		OK(xuiStatusBarSetHoverIndex(w, 0));
		break;
	case 7:
		OK(xuiCarouselCreate(ui, &w, NULL));
		OK(xuiCarouselSetPageCount(w, 3));
		OK(xuiCarouselSetColors(w, 0x4067baff, 0x10204066, 0x102040aa, 0xffffffff,
			0xffffff99, 0xffffffff, 0xffffffdd));
		attach(92);
		break;
	case 8:
		OK(xuiAccordionCreate(ui, &w, NULL));
		OK(xuiAccordionAddSection(w, "外观", 1, 1, &part));
		OK(xuiAccordionAddSection(w, "快捷键", 2, 0, &part));
		attach(146);
		break;
	case 9:
		OK(xuiWindowCreate(ui, &w, NULL));
		OK(xuiWindowSetTitle(w, "工作区"));
		OK(xuiWidgetSetRect(w, (xui_rect_t){44, 24, 360, 134}));
		OK(xuiWindowSetOpen(w, 1));
		break;
	case 10:
		OK(xuiDockPanelCreate(ui, &w, NULL));
		attach(140);
		OK(xuiWidgetCreate(ui, &part));
		OK(xuiDockPanelAddWindow(w, "文档", part, &index));
		OK(xuiDockPanelDockWindow(w, index, XUI_DOCK_PANEL_REGION_DOCUMENT, XUI_DOCK_PANEL_SIDE_FILL, 0, &pane));
		break;
	case 11: {
		OK(xuiFlowGraphWidgetCreate(ui, &w, NULL));
		attach(120);
		xui_flow_graph graph = xuiFlowGraphWidgetGetGraph(w);
		xui_flow_node_desc_t node = {.iSize = sizeof(node), .sId = "a", .sType = "source",
			.sTitle = "输入", .fX = 16, .fY = 20, .fW = 144, .fH = 80};
		OK(xuiFlowGraphAddNode(graph, &node, NULL));
		node.sId = "b";
		node.sTitle = "处理";
		node.fX = 192;
		OK(xuiFlowGraphAddNode(graph, &node, NULL));
		OK(xuiFlowGraphSelectNode(graph, "b", 1));
		break;
	}
	case 12:
		OK(xuiPopupCreate(ui, &w, NULL));
		OK(xuiPopupSetOwner(w, root));
		OK(xuiPopupSetAnchorRect(w, (xui_rect_t){68, 16, 1, 1}));
		OK(xuiPopupSetContentSize(w, 300, 72));
		OK(xuiPopupSetOpen(w, 1));
		break;
	case 13: {
		OK(xuiMenuCreate(ui, &w, NULL));
		xui_menu_item_t item = {.iType = XUI_MENU_ITEM_NORMAL, .iState = XUI_MENU_ITEM_ENABLED,
			.sText = "保存", .sShortcut = "Ctrl+S"};
		OK(xuiMenuAddItem(w, &item));
		item.sText = "另存为";
		item.sShortcut = "Ctrl+Shift+S";
		OK(xuiMenuAddItem(w, &item));
		item.sText = "关闭";
		item.sShortcut = "Ctrl+W";
		OK(xuiMenuAddItem(w, &item));
		OK(xuiMenuOpenAt(w, root, 84, 18));
		OK(xuiMenuSetHoverIndex(w, 1));
		break;
	}
	case 14:
		OK(xuiToastCreate(ui, &toast, NULL));
		REQUIRE(xuiToastShow(toast, XUI_TOAST_TYPE_SUCCESS, "已保存", "项目设置已更新", 10, NULL, NULL) >= 0);
		break;
	case 15:
		OK(xuiMsgTipCreate(ui, &tip, NULL));
		OK(xuiMsgTipShow(tip, XUI_MSGTIP_ICON_INFO, "已复制到剪贴板", 0));
		break;
	case 16: {
		xui_msgbox_desc_t desc = {.iSize = sizeof(desc), .sTitle = "提示",
			.sMessage = "文件已保存。", .bHasModal = 1, .bModal = 0};
		OK(xuiMsgBoxShow(ui, &box, &desc));
		break;
	}
	case 17:
		OK(xuiDatePickerCreate(ui, &w, NULL));
		attach(40);
		OK(xuiUpdate(ui, 0));
		OK(xuiDatePickerOpen(w));
		break;
	case 18: {
		OK(xuiCascaderCreate(ui, &w, NULL));
		xui_cascader_item_t items[] = {
			{"图形", 1, -1, 0, NULL}, {"布局", 2, -1, 0, NULL},
			{"基础图元", 3, 0, 0, NULL}, {"像素", 4, 0, 0, NULL}
		};
		OK(xuiCascaderSetItems(w, items, 4));
		OK(xuiCascaderSetSelectedPath(w, (int[]){1, 3}, 2));
		attach(40);
		OK(xuiUpdate(ui, 0));
		OK(xuiCascaderOpen(w));
		break;
	}
	case 19:
		OK(xuiColorPickerCreate(ui, &w, NULL));
		OK(xuiColorPickerSetColor(w, 0x3e6ddaff));
		attach(40);
		OK(xuiUpdate(ui, 0));
		OK(xuiColorPickerOpen(w));
		break;
	}
}

static int differences(frame a, frame b)
{
	int n = 0;
	for (int y = 0; y < height; ++y)
		for (int x = 0; x < width; ++x)
			n += a[y][x] != b[y][x];
	return n;
}

static void compare(frame a, frame b, int expectChange, const char* reason)
{
	int n = differences(a, b);
	if ((n > 0) != expectChange) {
		fprintf(stderr, "%s %s failed (%d pixels)\n", name, reason, n);
		++failures;
	}
}

/* Copy native pixels, discarding only the unused viewport above and below.
 * Labels are rendered separately so that modal overlays never cover them. */
static void row(const char* title)
{
	int top = 0, bottom = height;
	while (top < height && !memcmp(square[top], sample[height - 1], 4 * width)) ++top;
	while (bottom > top && !memcmp(square[bottom - 1], sample[height - 1], 4 * width)) --bottom;
	int textHeight = 32 * dpi / 100;
	int body = bottom - top > textHeight ? bottom - top : textHeight;
	int gap = 12 * dpi / 100;
	int next = sheetHeight + body + 2 * gap;
	sheet = realloc(sheet, (size_t)next * sheetWidth * 4);
	REQUIRE(sheet);
	label(title, 0, 0, LABEL);
	draw(sample);
	for (int y = 0; y < next - sheetHeight; ++y) {
		uint32_t* d = sheet + (sheetHeight + y) * sheetWidth;
		for (int x = 0; x < sheetWidth; ++x) d[x] = sample[height - 1][0];
		int ty = y - gap - (body - textHeight) / 2;
		if (ty >= 0 && ty < textHeight) memcpy(d, sample[ty], 4 * labelWidth);
		int sy = y - gap - (body - (bottom - top)) / 2 + top;
		if (sy >= top && sy < bottom) {
			memcpy(d + labelWidth, square[sy], 4 * width);
			memcpy(d + labelWidth + width, rounded[sy], 4 * width);
		}
	}
	sheetHeight = next;
}

static void overrideRadius(const char* key, int enable)
{
	xui_style_property_t prop = {.iSize = sizeof(prop), .sName = key,
		.tValue = {.iSize = sizeof(prop.tValue), .iType = XUI_STYLE_VALUE_FLOAT, .fFloat = 0}};
	xui_widget widget = w;
	if (toast) widget = xuiToastGetItemWidget(toast, 0);
	if (tip) widget = xuiMsgTipGetWidget(tip);
	if (box) widget = xuiMsgBoxGetWindowWidget(box);
	REQUIRE(widget && xuiStyleFindProperty(ui, key));
	OK(xuiWidgetSetInlineStyle(widget, enable ? &prop : NULL, enable));
}

#define CHECK_PART(api, part, owner, value, key) do { \
	REQUIRE(xui##api##Get##part##Radius(owner) == 0); \
	REQUIRE(xui##api##Set##part##Radius(owner, -2) == XUI_ERROR_INVALID_ARGUMENT); \
	REQUIRE(xui##api##Set##part##Radius(owner, NAN) == XUI_ERROR_INVALID_ARGUMENT); \
	OK(xui##api##Set##part##Radius(owner, XUI_RADIUS_CAPSULE)); \
	REQUIRE(xui##api##Get##part##Radius(owner) == XUI_RADIUS_CAPSULE); \
	OK(xui##api##Set##part##Radius(owner, value)); \
	draw(rounded); \
	compare(sample, rounded, 1, #part "Radius"); \
	overrideRadius(key, 1); \
	draw(styled); \
	compare(sample, styled, 0, key); \
	REQUIRE(xui##api##Get##part##Radius(owner) == value); \
	overrideRadius(key, 0); \
	draw(sample); \
	compare(rounded, sample, 0, "removed style"); \
	OK(xui##api##Set##part##Radius(owner, value)); \
	REQUIRE(xui##api##Get##part##Radius(owner) == value); \
	++checks; \
} while (0)

static void exercise(int id, int reset)
{
#define PART(api, part, owner, value, key) do { \
	if (reset) OK(xui##api##Set##part##Radius(owner, 0)); \
	else CHECK_PART(api, part, owner, value, key); \
} while (0)
	switch (id) {
	case 0: PART(Panel, , w, 14, "panel.radius"); break;
	case 1: PART(CheckCard, , w, 14, "checkcard.radius"); break;
	case 2: PART(TagInput, , w, 12, "taginput.radius"); PART(TagInput, Tag, w, XUI_RADIUS_CAPSULE, "taginput.tag.radius"); break;
	case 3: PART(ScrollBar, Track, w, XUI_RADIUS_CAPSULE, "scrollbar.track.radius"); PART(ScrollBar, Thumb, w, XUI_RADIUS_CAPSULE, "scrollbar.thumb.radius"); break;
	case 4: PART(Tabs, Tab, w, 9, "tabs.tab.radius"); break;
	case 5: PART(Toolbar, Item, w, 8, "toolbar.item.radius"); break;
	case 6: PART(StatusBar, Item, w, 8, "statusbar.item.radius"); break;
	case 7: PART(Carousel, , w, 16, "carousel.radius"); break;
	case 8: PART(Accordion, , w, 13, "accordion.radius"); PART(Accordion, Header, w, 9, "accordion.header.radius"); break;
	case 9: PART(Window, , w, 14, "window.radius"); break;
	case 10: PART(DockPanel, , w, 13, "dockpanel.radius"); break;
	case 11: PART(FlowGraphWidget, Node, w, 12, "flowgraph.node.radius"); break;
	case 12: PART(Popup, , w, 14, "popup.radius"); break;
	case 13: PART(Menu, , w, 12, "menu.radius"); PART(Menu, Item, w, 8, "menu.item.radius"); break;
	case 14: PART(Toast, , toast, 13, "toast.radius"); break;
	case 15: PART(MsgTip, , tip, 12, "msgtip.radius"); break;
	case 16: PART(MsgBox, , box, 15, "window.radius"); break;
	case 17: PART(DatePicker, , w, 10, "datepicker.radius"); PART(DatePicker, Popup, w, 14, "datepicker.popup.radius"); break;
	case 18: PART(Cascader, , w, 10, "cascader.radius"); PART(Cascader, Popup, w, 14, "cascader.popup.radius"); break;
	case 19: PART(ColorPicker, , w, 10, "colorpicker.radius"); PART(ColorPicker, Popup, w, 14, "colorpicker.popup.radius"); break;
	}
#undef PART
}

/* Check that each tab touches the client and that rounding the free edge
 * leaves the eight pixel rows (or columns) across the join unchanged. */
static void compareTabSeam(xui_widget tabs, int placement)
{
	int vertical = placement == XUI_TABS_PLACEMENT_LEFT || placement == XUI_TABS_PLACEMENT_RIGHT;
	int reverse = placement == XUI_TABS_PLACEMENT_BOTTOM || placement == XUI_TABS_PLACEMENT_RIGHT;
	xui_rect_t c = xuiWidgetGetWorldRect(xuiTabsGetClientWidget(tabs));
	float client = vertical ? c.fX : c.fY;
	if (reverse) client += vertical ? c.fW : c.fH;
	int seam = (int)lroundf(client * dpi / 100);
	REQUIRE(seam >= 4 && seam + 4 <= (vertical ? width : height));
	/* Leave out the shared side strokes and their antialiasing. */
	int inset = (3 * dpi + 99) / 100;
	for (int j = 0; j < 3; ++j) {
		xui_rect_t t = xuiWidgetGetWorldRect(xuiTabsGetButtonWidget(tabs, j));
		float edge = vertical ? t.fX : t.fY;
		if (!reverse) edge += vertical ? t.fW : t.fH;
		REQUIRE(edge == client);
		int startPx = (vertical ? t.fY : t.fX) * dpi / 100;
		int endPx = (vertical ? t.fY + t.fH : t.fX + t.fW) * dpi / 100;
		REQUIRE(startPx >= 0 && endPx <= (vertical ? height : width) && endPx - startPx > 2 * inset);
		for (int a = startPx + inset; a < endPx - inset; ++a) {
			for (int b = seam - 4; b < seam + 4; ++b) {
				int x = vertical ? b : a, y = vertical ? a : b;
				REQUIRE(square[y][x] == rounded[y][x]);
			}
		}
	}
}

static void checkTabSeams(const char* prefix)
{
	static const int placement[] = {XUI_TABS_PLACEMENT_TOP, XUI_TABS_PLACEMENT_BOTTOM,
		XUI_TABS_PLACEMENT_LEFT, XUI_TABS_PLACEMENT_RIGHT};
	static const xui_rect_t bounds[] = {
		{16, 16, 416, 100}, {16, 132, 416, 100}, {16, 248, 200, 264}, {232, 248, 200, 264}
	};
	static const float radii[] = {0.5f, XUI_RADIUS_CAPSULE, 10};
	xui_widget tabs[4], page;
	name = "Tabs seams";
	start();
	for (int i = 0; i < 4; ++i) {
		OK(xuiTabsCreate(ui, &tabs[i], NULL));
		OK(xuiTabsSetPlacement(tabs[i], placement[i]));
		OK(xuiTabsSetTabSize(tabs[i], i < 2 ? 116 : 80, 34));
		OK(xuiTabsSetTabListButtonVisible(tabs[i], 0));
		OK(xuiTabsAddPage(tabs[i], "概览", &page));
		OK(xuiTabsAddPage(tabs[i], "历史", &page));
		OK(xuiTabsAddPage(tabs[i], "选项", &page));
		OK(xuiWidgetAddChild(root, tabs[i]));
		OK(xuiWidgetSetRect(tabs[i], bounds[i]));
	}
	for (int selected = 0; selected < 3; ++selected) {
		for (int i = 0; i < 4; ++i) {
			OK(xuiTabsSetTabRadius(tabs[i], 0));
			OK(xuiTabsSetSelected(tabs[i], selected));
		}
		draw(square);
		for (size_t r = 0; r < sizeof(radii) / sizeof(radii[0]); ++r) {
			for (int i = 0; i < 4; ++i) OK(xuiTabsSetTabRadius(tabs[i], radii[r]));
			draw(rounded);
			if (selected == 1 && radii[r] == 10) {
				char path[1024];
				int len = snprintf(path, sizeof(path), "%s-tabs.png", prefix);
				REQUIRE(len > 0 && len < (int)sizeof(path));
				OK(xgeImageSavePNG(path, width, height, rounded, STRIDE));
			}
			for (int i = 0; i < 4; ++i) compareTabSeam(tabs[i], placement[i]);
		}
	}
	end();
	printf("Tabs seams passed for all four placements at %d%%\n", dpi);
}

static xui_widget fullScrollBar(xui_rect_t rect, int vertical, int kind)
{
	xui_widget bar;
	OK(xuiScrollBarCreate(ui, &bar, NULL));
	OK(xuiScrollBarSetOrientation(bar, vertical ? XUI_ORIENTATION_VERTICAL : XUI_ORIENTATION_HORIZONTAL));
	OK(xuiScrollBarSetMode(bar, XUI_SCROLLBAR_MODE_FULL));
	OK(xuiScrollBarSetButtonMode(bar, XUI_SCROLLBAR_BUTTONS_ON));
	OK(xuiScrollBarSetRange(bar, 0, 100, 36));
	OK(xuiScrollBarSetValue(bar, 42));
	OK(xuiScrollBarSetTrackRadius(bar, XUI_RADIUS_CAPSULE));
	OK(xuiScrollBarSetThumbRadius(bar, XUI_RADIUS_CAPSULE));
	if (kind > 0) OK(xuiScrollBarSetButtonRadius(bar, kind == 1 ? 4 : XUI_RADIUS_CAPSULE));
	if (kind >= 2) OK(xuiScrollBarSetArrowStyle(bar, XUI_SCROLLBAR_ARROW_CHEVRON));
	if (kind == 3) OK(xuiScrollBarSetButtonColors(bar, 0, 0x587291ff));
	OK(xuiWidgetAddChild(root, bar));
	OK(xuiWidgetSetRect(bar, rect));
	return bar;
}

static void checkScrollButtons(void)
{
	name = "ScrollBar buttons";
	start();
	w = fullScrollBar((xui_rect_t){32, 32, 320, 26}, 0, 0);
	draw(square);
	draw(sample);
	int states = xuiWidgetGetCacheStateCount(w);
	xui_rect_t hit = xuiScrollBarGetIncreaseRect(w);
	REQUIRE(xuiScrollBarGetArrowStyle(w) == XUI_SCROLLBAR_ARROW_TRIANGLE);
	REQUIRE(xuiScrollBarSetArrowStyle(w, -1) == XUI_ERROR_INVALID_ARGUMENT);
	REQUIRE(xuiScrollBarSetArrowStyle(w, 2) == XUI_ERROR_INVALID_ARGUMENT);
	CHECK_PART(ScrollBar, Button, w, XUI_RADIUS_CAPSULE, "scrollbar.button.radius");
	OK(xuiScrollBarSetArrowStyle(w, XUI_SCROLLBAR_ARROW_CHEVRON));
	REQUIRE(!(xuiWidgetGetDirtyFlags(w) & XUI_WIDGET_DIRTY_LAYOUT));
	draw(styled);
	compare(rounded, styled, 1, "chevron");
	OK(xuiScrollBarSetButtonRadius(w, XUI_RADIUS_CAPSULE));
	OK(xuiScrollBarSetArrowStyle(w, XUI_SCROLLBAR_ARROW_CHEVRON));
	REQUIRE(!(xuiWidgetGetDirtyFlags(w) & (XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_LAYOUT)));
	REQUIRE(xuiWidgetGetCacheStateCount(w) == states);
	xui_rect_t after = xuiScrollBarGetIncreaseRect(w);
	REQUIRE(hit.fX == after.fX && hit.fY == after.fY && hit.fW == after.fW && hit.fH == after.fH);

	xui_style_property_t style = {.iSize = sizeof(style), .sName = "scrollbar.arrow.style",
		.tValue = {.iSize = sizeof(style.tValue), .iType = XUI_STYLE_VALUE_INT, .iInt = XUI_SCROLLBAR_ARROW_TRIANGLE}};
	REQUIRE(xuiStyleFindProperty(ui, style.sName));
	OK(xuiWidgetSetInlineStyle(w, &style, 1));
	draw(sample);
	compare(rounded, sample, 0, "triangle override");
	REQUIRE(xuiScrollBarGetArrowStyle(w) == XUI_SCROLLBAR_ARROW_CHEVRON);
	OK(xuiWidgetSetInlineStyle(w, NULL, 0));
	draw(sample);
	compare(styled, sample, 0, "chevron restored");

	OK(xuiWidgetSetRect(w, (xui_rect_t){32, 32, 320, 12}));
	draw(sample);
	OK(xuiScrollBarSetArrowStyle(w, XUI_SCROLLBAR_ARROW_TRIANGLE));
	draw(rounded);
	compare(sample, rounded, 0, "tiny triangle fallback");
	OK(xuiWidgetSetRect(w, (xui_rect_t){32, 32, 320, 26}));
	draw(rounded);
	OK(xuiScrollBarSetButtonRadius(w, 0));
	draw(sample);
	compare(square, sample, 0, "default buttons restored");
	OK(xuiScrollBarSetButtonColors(w, 0, 0x587291ff));
	OK(xuiScrollBarSetButtonRadius(w, XUI_RADIUS_CAPSULE));
	OK(xuiScrollBarSetArrowStyle(w, XUI_SCROLLBAR_ARROW_CHEVRON));
	draw(square);
	OK(xuiInputPointerMove(ui, 45, 45, 0));
	OK(xuiDispatchPendingEvents(ui));
	draw(sample);
	REQUIRE(xuiScrollBarGetHoverPart(w) == XUI_SCROLLBAR_PART_DECREASE);
	compare(square, sample, 1, "transparent button hover");
	OK(xuiInputPointerLeave(ui));
	OK(xuiDispatchPendingEvents(ui));
	draw(sample);
	compare(square, sample, 0, "transparent button rest");

	OK(xuiScrollBarSetButtonRadius(w, 0));
	OK(xuiScrollBarSetArrowStyle(w, XUI_SCROLLBAR_ARROW_TRIANGLE));
	OK(xuiScrollBarSetMode(w, XUI_SCROLLBAR_MODE_COMPACT));
	draw(sample);
	OK(xuiScrollBarSetButtonRadius(w, XUI_RADIUS_CAPSULE));
	OK(xuiScrollBarSetArrowStyle(w, XUI_SCROLLBAR_ARROW_CHEVRON));
	draw(rounded);
	compare(sample, rounded, 0, "compact unaffected");
	end();
}

/* The lower row is captured at rest, on hover, on press and while disabled.
 * Only one pointer can be active, so copy the hovered bar before pressing. */
static void showScrollButtons(const char* prefix)
{
	static const char* titles[] = {"A    直角按钮", "B    圆角按钮", "C    圆形按钮", "D    仅显示箭头"};
	static const char* letters[] = {"A", "B", "C", "D"};
	static const char* states[] = {"常态", "悬停", "按下", "禁用"};
	const uint32_t background = 0xc5d2e1ff;
	xui_widget buttons[4];
	start();
	for (int i = 0; i < 4; ++i) {
		label(titles[i], 12, 8 + 100 * i, 256);
		fullScrollBar((xui_rect_t){12, 44 + 100 * i, 256, 26}, 0, i);
		fullScrollBar((xui_rect_t){12, 76 + 100 * i, 256, 16}, 0, i);
		label(letters[i], 280 + 40 * i, 8, 40);
		fullScrollBar((xui_rect_t){289 + 40 * i, 44, 22, 348}, 1, i);
		label(states[i], 8 + 108 * i, 420, 108);
		buttons[i] = fullScrollBar((xui_rect_t){12 + 108 * i, 460, 100, 26}, 0, 2);
	}
	OK(xuiWidgetSetEnabled(buttons[3], 0));
	drawOn(square, background);
	OK(xuiInputPointerMove(ui, 207, 473, 0));
	OK(xuiDispatchPendingEvents(ui));
	drawOn(sample, background);
	REQUIRE(xuiScrollBarGetHoverPart(buttons[1]) == XUI_SCROLLBAR_PART_INCREASE);
	compare(square, sample, 1, "button hover");
	OK(xuiInputPointerMove(ui, 315, 473, 0));
	OK(xuiInputPointerDown(ui, 315, 473, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
	OK(xuiDispatchPendingEvents(ui));
	drawOn(rounded, background);
	REQUIRE(xuiScrollBarGetActivePart(buttons[2]) == XUI_SCROLLBAR_PART_INCREASE);
	REQUIRE(xuiScrollBarGetValue(buttons[2]) > 42);
	OK(xuiInputPointerUp(ui, 315, 473, XUI_POINTER_BUTTON_LEFT, 0));
	OK(xuiDispatchPendingEvents(ui));
	xui_rect_t hover = xuiWidgetGetWorldRect(buttons[1]);
	int x = (int)hover.fX * dpi / 100;
	int span = (int)hover.fW * dpi / 100;
	for (int y = (int)hover.fY * dpi / 100; y < (int)(hover.fY + hover.fH) * dpi / 100; ++y)
		memcpy(rounded[y] + x, sample[y] + x, span * sizeof(uint32_t));
	char path[1024];
	int len = snprintf(path, sizeof(path), "%s-scrollbar.png", prefix);
	REQUIRE(len > 0 && len < (int)sizeof(path));
	OK(xgeImageSavePNG(path, width, height, rounded, STRIDE));
	end();
}

int main(int argc, char** argv)
{
	static const char* titles[] = {
		"Panel", "CheckCard", "TagInput", "ScrollBar", "Tabs", "Toolbar", "StatusBar", "Carousel",
		"Accordion", "Window", "DockPanel", "FlowGraph", "Popup", "Menu", "Toast", "MsgTip",
		"MsgBox", "DatePicker", "Cascader", "ColorPicker"
	};
	REQUIRE(argc == 4);
	fontFile = argv[2];
	dpi = atoi(argv[3]);
	REQUIRE(dpi == 100 || dpi == 125 || dpi == 150 || dpi == 200);
	width = W * dpi / 100;
	height = H * dpi / 100;
	labelWidth = LABEL * dpi / 100;
	sheetWidth = labelWidth + 2 * width;
	xge_desc_t app = {.iWidth = 64, .iHeight = 64, .iRunMode = XGE_RUN_MANUAL, .iFlags = XGE_INIT_OFFSCREEN};
	xge_graphics_context graphics;
	OK(xgeInit(&app));
	OK(xgeGraphicsContextCreateOffscreenOwned(&graphics, 64, 64, NULL));
	checkScrollButtons();
	showScrollButtons(argv[1]);
	checkTabSeams(argv[1]);
	for (int id = 0, page = 1; id < 20; ++id) {
		name = titles[id];
		printf("Checking %s\n", name);
		fflush(stdout);
		if (!sheetHeight) {
			start();
			label("默认直角", 0, 0, W);
			draw(square);
			end();
			start();
			label("独立圆角", 0, 0, W);
			draw(rounded);
			end();
			start();
			draw(sample);
			row("XUI");
			end();
		}
		start();
		setup(id);
		draw(square);
		draw(square);
		memcpy(sample, square, sizeof(sample));
		exercise(id, 0);
		draw(sample);
		compare(rounded, sample, 0, "cached");
		exercise(id, 1);
		draw(sample);
		compare(square, sample, 0, "restored");
		end();

		start();
		draw(sample);
		row(name);
		if (id == 7 || id == 11 || id == 16 || id == 19) {
			char path[1024];
			int len = snprintf(path, sizeof(path), "%s-%d.png", argv[1], page++);
			REQUIRE(len > 0 && len < (int)sizeof(path));
			OK(xgeImageSavePNG(path, sheetWidth, sheetHeight, sheet, 4 * sheetWidth));
			free(sheet);
			sheet = NULL;
			sheetHeight = 0;
		}
		end();
	}
	OK(xgeGraphicsContextReleaseChecked(graphics));
	OK(xgeUnitChecked());
	printf("%d radius properties, %d mismatches at %d%%\n", checks, failures, dpi);
	return failures != 0;
}
