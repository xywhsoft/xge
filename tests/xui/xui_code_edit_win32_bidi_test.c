#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "xge.h"
#include "xui.h"
#include "xui_accessibility_text_internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 320, HEIGHT = 168 };
static unsigned char pixels[HEIGHT][WIDTH][4];
static int checks, failures, ran;
static const char line[] = "AB \xd7\x90\xd7\x91\xd7\x92 CD";
static const xui_rect_i_t damage = {0, 0, WIDTH, HEIGHT};
static const xui_rect_t viewport = {0, 0, WIDTH, HEIGHT};
#define OK(x) ((x) == XUI_OK)
#define NEED(x) do { if (!(x)) { fprintf(stderr, "setup %d: %s\n", __LINE__, #x); goto done; } } while (0)
#define CHECK(x, label) do { ++checks; if (!(x)) { ++failures; fprintf(stderr, "FAIL: %s\n", label); } } while (0)

static int rgb_matches(int x, int y, int r, int g, int b)
{
	const unsigned char* p = pixels[y][x];
	return abs((int)p[0] - r) < 5 && abs((int)p[1] - g) < 5 && abs((int)p[2] - b) < 5;
}

static int magenta_ink(int x, int width)
{
	int count = 0;
	for (int y = 23; y < 72; ++y)
		for (int a = x; a < x + width; ++a)
			count += rgb_matches(a, y, 255, 0, 255);
	return count;
}

static int click(xui_context context, HWND window, int x, int y)
{
	SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
	if (!OK(xuiProxyXgePumpInputRect(context, viewport)) || !OK(xuiDispatchPendingEvents(context))) return 0;
	SendMessageW(window, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
	return OK(xuiProxyXgePumpInputRect(context, viewport)) && OK(xuiDispatchPendingEvents(context));
}

static int frame(void* user)
{
	const int tab = *(const int*)user;
	char source[48];
	snprintf(source, sizeof(source), "%s%s", tab ? "\t" : "", line);
	const int gimel = 7 + tab, end = 9 + tab, split = 3 + tab;
	xui_context context = NULL;
	xui_surface image = NULL;
	xui_font font = NULL;
	xui_widget root, clipper, editor;
	xui_proxy_t proxy = xuiProxyXge();
	xui_internal_accessible_text_range *point = NULL, *selection = NULL;
	xui_text_shape_t prefix = {0}, rtl = {0};
	HWND window = xgePlatformNativeHandle();
	xui_code_edit_desc_t desc = {.iSize = sizeof(desc), .sText = source};
	const xui_surface_desc_t surface = {.iWidth=WIDTH, .iHeight=HEIGHT, .iKind=XUI_SURFACE_KIND_TEXTURE,
		.iFormat=XUI_SURFACE_FORMAT_RGBA8, .iFlags=XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	const xui_context_desc_t options = {.iSize=sizeof(options), .iSystemFontPolicy=XUI_SYSTEM_FONT_DISABLED};
	const xui_style_property_t style[] = {
		{.iSize=sizeof(*style), .sName="codeedit.syntax.string.color",
		 .tValue={.iSize=sizeof(xui_style_value_t),.iType=XUI_STYLE_VALUE_COLOR,.iColor=XUI_COLOR_RGBA(255,0,255,255)}},
		{.iSize=sizeof(*style), .sName="codeedit.selection.color",
		 .tValue={.iSize=sizeof(xui_style_value_t),.iType=XUI_STYLE_VALUE_COLOR,.iColor=XUI_COLOR_RGBA(0,248,255,255)}}
	};
	NEED(IsWindow(window) && proxy.surfaceReadRGBA);
	ShowWindow(window, SW_HIDE);
	char fontpath[MAX_PATH];
	NEED(GetWindowsDirectoryA(fontpath, MAX_PATH - 20) > 0);
	strcat(fontpath, "/Fonts/arial.ttf");
	NEED(OK(proxy.fontLoadFile(&proxy, &font, fontpath, 28, XUI_FONT_FORMAT_TTF)) &&
		OK(proxy.surfaceCreate(&proxy, &image, &surface)));
	desc.pFont = font;
	NEED(OK(xuiCreateEx(&options, &context)) && OK(xuiSetProxy(context, &proxy)) &&
		OK(xuiSetViewportSize(context, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(context, &root)) &&
		OK(xuiSetRootWidget(context, root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) &&
		OK(xuiWidgetCreate(context, &clipper)) && OK(xuiWidgetAddChild(root, clipper)) &&
		OK(xuiWidgetSetLayoutType(clipper, XUI_LAYOUT_MANUAL)) &&
		OK(xuiWidgetSetOverflow(clipper, XUI_OVERFLOW_CLIP)) && OK(xuiWidgetSetRect(clipper, viewport)) &&
		OK(xuiCodeEditCreate(context, &editor, &desc)) && OK(xuiWidgetAddChild(clipper, editor)) &&
		OK(xuiWidgetSetRect(editor, (xui_rect_t){23, 19, 260, 105})) &&
		OK(xuiStyleSetDefault(context, style, 2)) && OK(xuiLayout(context)));
	const int len = (int)strlen(source);
	const xui_code_token_t token = {.iStartOffset=gimel, .iEndOffset=end,
		.iKind=XUI_CODE_TOKEN_STRING, .iStyle=XUI_CODE_TOKEN_STRING};
	const xui_code_diagnostic_t diagnostic = {.iSize=sizeof(diagnostic), .tRange={gimel,end},
		.iSeverity=XUI_CODE_DIAGNOSTIC_WARNING, .sMessage="RTL cluster"};
	xui_code_document document = xuiCodeEditGetDocument(editor);
	xui_code_selection_model model = xuiCodeEditGetSelection(editor);
	NEED(OK(xuiCodeTokenBufferSetRange(xuiCodeEditGetTokenBuffer(editor), &token, 1,
		xuiCodeDocumentGetVersion(document), 0, len)));
	NEED(OK(xuiCodeEditApplyDiagnostics(editor, xuiCodeDocumentGetVersion(document), &diagnostic, 1)));
	xui_rect_t home;
	NEED(OK(xuiCodeEditGetOffsetRect(editor, tab, &home)));
	xui_text_item_t item = {.iSize=sizeof(item), .pFont=font, .sText=line, .iTextSize=3, .iFlags=XUI_TEXT_SHAPE_DEFAULT};
	NEED(OK(xuiTextShape(context, &item, &prefix)));
	item.sText += 3;
	item.iTextSize = 6;
	item.iFlags |= XUI_TEXT_SHAPE_RTL;
	NEED(OK(xuiTextShape(context, &item, &rtl)) && rtl.iClusterCount == 3);
	const int left = home.fX + (int)lroundf(prefix.fWidth);
	const int width = (int)lroundf(rtl.pClusters[2].fAdvance);
	const int right = left + (int)lroundf(rtl.fWidth), y = home.fY + 11;
	NEED(OK(proxy.surfaceClear(&proxy, image, XUI_COLOR_WHITE)) && OK(xuiRender(context, image, &damage, 1)) &&
		OK(proxy.surfaceReadRGBA(&proxy, image, pixels[0][0], WIDTH * 4)));
	CHECK(magenta_ink(left, width) >= 10 && magenta_ink(left + width + 1, right - left - width - 1) == 0,
		"syntax-colored Gimel was drawn in its actual RTL run position");
	xui_code_edit_text_hit_t hit = {.iSize=sizeof(hit)};
	NEED(OK(xuiCodeEditHitTestText(editor, left + 1, y, &hit)));
	CHECK(hit.iByteOffset == end && hit.iClusterStart == gimel && hit.iClusterEnd == end &&
		abs(hit.tCharacterRect.fX - left) <= 1, "public hit reports the visible glyph, caret byte, and rect");
	xui_code_diagnostic_hit_t diagnostic_hit = {.iSize=sizeof(diagnostic_hit)};
	CHECK(OK(xuiCodeEditHitTestDiagnostic(editor, left + 1, y, &diagnostic_hit)) &&
		diagnostic_hit.tDiagnostic.tRange.iStart == gimel && abs(diagnostic_hit.tRect.fX - left) <= 1,
		"diagnostic hit uses the visual bounds of the RTL cluster");
	NEED(click(context, window, left + 1, y));
	xui_code_selection_t selected;
	NEED(OK(xuiCodeSelectionGetState(model, &selected)));
	CHECK(selected.iCaretOffset == end, "native click chooses trailing edge of Gimel");
	xui_internal_accessible_text_request request = {XUI_INTERNAL_TEXT_POINT, 0, left + 1, y};
	uint64_t first = 0, last = 0, size = 0;
	NEED(OK(xuiInternalAccessibilityCreateTextRange(editor, 1, &request, &point)) &&
		point && OK(point->ops->getOffsets(point, &first, &last, &size)));
	CHECK(first == (uint64_t)end && last == first, "native point range follows the visible glyph");
	point->ops->release(point); point = NULL;
	UINT scan = MapVirtualKeyW(VK_RIGHT, MAPVK_VK_TO_VSC);
	SendMessageW(window, WM_KEYDOWN, VK_RIGHT, (LPARAM)(0x01000001u | (scan << 16)));
	NEED(OK(xuiProxyXgePumpInputRect(context, viewport)) && OK(xuiDispatchPendingEvents(context)));
	SendMessageW(window, WM_KEYUP, VK_RIGHT, (LPARAM)(0xc1000001u | (scan << 16)));
	NEED(OK(xuiProxyXgePumpInputRect(context, viewport)) && OK(xuiDispatchPendingEvents(context)));
	NEED(OK(xuiCodeSelectionGetState(model, &selected)));
	printf("Right: byte=%d expected=%d\n", selected.iCaretOffset, gimel);
	CHECK(selected.iCaretOffset == gimel, "Right moves from Gimel toward Bet in visual order");
	NEED(click(context, window, home.fX + 2, y + 48));
	NEED(click(context, window, left - 2, y));
	xui_rect_t left_caret = xuiEditGetCaretRect(editor);
	xui_rect_t world = xuiWidgetGetWorldRect(editor);
	NEED(OK(xuiCodeSelectionGetState(model, &selected)));
	printf("LTR edge: byte=%d, X=%d, expected=%d:%d\n",
		selected.iCaretOffset, left_caret.fX + world.fX, split, left);
	CHECK(selected.iCaretOffset == split &&
		abs(left_caret.fX + world.fX - left) <= 1, "split caret preserves the leading LTR visual edge");
	NEED(click(context, window, right - 2, y));
	xui_rect_t right_caret = xuiEditGetCaretRect(editor);
	NEED(OK(xuiCodeSelectionGetState(model, &selected)));
	printf("RTL edge: byte=%d, X=%d, expected=%d:%d\n",
		selected.iCaretOffset, right_caret.fX + world.fX, split, right);
	CHECK(selected.iCaretOffset == split &&
		abs(right_caret.fX + world.fX - right) <= 1, "same byte at the visual RTL edge stays at that edge");
	NEED(OK(xuiEditSetSelection(editor, tab, split + 2)));
	NEED(OK(proxy.surfaceClear(&proxy, image, XUI_COLOR_WHITE)) && OK(xuiRender(context, image, &damage, 1)) &&
		OK(proxy.surfaceReadRGBA(&proxy, image, pixels[0][0], WIDTH * 4)));
	int ink[3] = {0};
	for (int py = home.fY + 2; py < home.fY + home.fH - 2; ++py) {
		ink[0] += rgb_matches(home.fX + 2, py, 0,248,255);
		ink[1] += rgb_matches(left + 2, py, 0,248,255);
		ink[2] += rgb_matches(right - 2, py, 0,248,255);
	}
	printf("Selection ink: %d/%d/%d\n", ink[0], ink[1], ink[2]);
	CHECK(ink[0] > 4 && ink[1] == 0 && ink[2] > 4, "logical selection paints two disjoint visual spans");
	request = (xui_internal_accessible_text_request){XUI_INTERNAL_TEXT_SELECTION, 0, 0, 0};
	xui_rect_t bounds[4];
	uint64_t count = 0;
	NEED(OK(xuiInternalAccessibilityCreateTextRange(editor, 1, &request, &selection)) &&
		selection && OK(selection->ops->getRects(selection, bounds, 4, &count)));
	CHECK(count == 2 && bounds[0].fX + bounds[0].fW < bounds[1].fX,
		"native selection range reports separated visual rectangles");
	NEED(OK(xuiWidgetSetRect(clipper, (xui_rect_t){left + 1, 0, width - 2, HEIGHT})) &&
		OK(xuiWidgetSetRect(editor, (xui_rect_t){22 - left, 19, 260, 105})) && OK(xuiLayout(context)));
	request = (xui_internal_accessible_text_request){XUI_INTERNAL_TEXT_VISIBLE, 0, 0, 0};
	NEED(OK(xuiInternalAccessibilityCreateTextRange(editor, 1, &request, &point)) &&
		point && OK(point->ops->getOffsets(point, &first, &last, &size)));
	CHECK(first == (uint64_t)gimel && last == (uint64_t)end,
		"native visible range reports the clipped RTL grapheme, not the same logical column");
	printf("CodeEdit bidi tab=%d, painted run X=%d..%d, Gimel=%d:%d, UIA spans=%llu\n",
		tab, left, right, hit.iClusterStart, hit.iClusterEnd, (unsigned long long)count);
	++ran;
done:
	if (point) point->ops->release(point);
	if (selection) selection->ops->release(selection);
	xuiTextShapeFree(&prefix);
	xuiTextShapeFree(&rtl);
	if (context) xuiDestroy(context);
	if (image) proxy.surfaceDestroy(&proxy, image);
	if (font) proxy.fontDestroy(&proxy, font);
	xgeQuit();
	return XGE_OK;
}

int main(int argc, char** argv)
{
	int tab = argc == 2 && !strcmp(argv[1], "--tab");
	if (argc > 1 && !tab) return 2;
	char name[64];
	snprintf(name, sizeof(name), "XUI-CodeEdit-Bidi-%lu", GetCurrentProcessId());
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) return 2;
	const xge_desc_t desc = {.iWidth=WIDTH, .iHeight=HEIGHT, .iFlags=XGE_INIT_OFFSCREEN,
		.iRunMode=XGE_RUN_GAME_LOOP, .sTitle="CodeEdit bidi"};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, &tab);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("CodeEdit bidi: %d checks, %d failures, ran=%d, XGE=%d\n", checks, failures, ran, status);
	return status != XGE_OK || !ran ? 2 : failures != 0;
}
