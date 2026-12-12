#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include "xge.h"
#include "xui.h"
#include "xui_accessibility_text_internal.h"
#include "xui_native_accessibility_internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 320, HEIGHT = 168 };
enum { TEST_UNWRAPPED, TEST_TAB, TEST_WRAP, TEST_UIA_WRAP, TEST_WRAP_BOUNDS, TEST_VIRTUAL, TEST_VIRTUAL_LONG,
	TEST_VIRTUAL_TABS, TEST_REFLOW, TEST_REFLOW_LONG };
enum { WRAP_LATIN_FIRST, WRAP_HEBREW_IN_LTR, WRAP_HEBREW_IN_RTL, WRAP_HEBREW_AFTER_RTL_TAB, WRAP_HEBREW_THEN_TAB };
static unsigned char pixels[HEIGHT][WIDTH][4];
static int checks, failures, ran;
#define HEBREW "\xd7\x90\xd7\x91\xd7\x92"
static const char line[] = "AB " HEBREW " CD";
static const xui_rect_i_t damage = {0, 0, WIDTH, HEIGHT};
static const xui_rect_t viewport = {0, 0, WIDTH, HEIGHT};
#define OK(x) ((x) == XUI_OK)
#define NEED(x) do { if (!(x)) { fprintf(stderr, "setup %d: %s\n", __LINE__, #x); goto done; } } while (0)
#define CHECK(x, label) do { ++checks; if (!(x)) { ++failures; fprintf(stderr, "FAIL: %s\n", label); } } while (0)

static xui_text_shape_proc native_shape;
static struct { int calls, bytes, max_bytes, retained_bytes, rtl_calls; } shape_work;

static int count_shape(xui_proxy proxy, const xui_text_item_t* item, xui_text_shape_t* shape)
{
	const int bytes = item->iTextSize < 0 ? (int)strlen(item->sText) : item->iTextSize;
	++shape_work.calls;
	shape_work.bytes += bytes;
	if (bytes > shape_work.max_bytes) shape_work.max_bytes = bytes;
	if (item->iFlags & XUI_TEXT_SHAPE_RETAIN_PAINT) shape_work.retained_bytes += bytes;
	if (item->iFlags & XUI_TEXT_SHAPE_RTL) ++shape_work.rtl_calls;
	return native_shape(proxy, item, shape);
}

static int rgb_matches(int x, int y, int r, int g, int b)
{
	const unsigned char* p = pixels[y][x];
	return abs((int)p[0] - r) < 5 && abs((int)p[1] - g) < 5 && abs((int)p[2] - b) < 5;
}

static int color_ink(int x, int y, int width, int height, int r, int g, int b)
{
	int count = 0;
	for (int row = y; row < y + height; ++row)
		for (int a = x; a < x + width; ++a)
			count += rgb_matches(a, row, r, g, b);
	return count;
}

static int magenta_ink(int x, int width)
{
	return color_ink(x, 23, width, 49, 255, 0, 255);
}

static int click(xui_context context, HWND window, int x, int y)
{
	SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
	if (!OK(xuiProxyXgePumpInputRect(context, viewport)) || !OK(xuiDispatchPendingEvents(context))) return 0;
	SendMessageW(window, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
	return OK(xuiProxyXgePumpInputRect(context, viewport)) && OK(xuiDispatchPendingEvents(context));
}

static int key(xui_context context, HWND window, UINT vk, bool shift)
{
	BYTE saved[256], keys[256] = {0};
	const UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
	if (!scan || !GetKeyboardState(saved)) return 0;
	/* Sent messages do not update the window thread's modifier state. */
	keys[VK_SHIFT] = keys[VK_LSHIFT] = shift ? 0x80 : 0;
	if (!SetKeyboardState(keys)) return 0;
	SendMessageW(window, WM_KEYDOWN, vk, (LPARAM)(0x01000001u | (scan << 16)));
	int ok = OK(xuiProxyXgePumpInputRect(context, viewport)) && OK(xuiDispatchPendingEvents(context));
	SendMessageW(window, WM_KEYUP, vk, (LPARAM)(0xc1000001u | (scan << 16)));
	ok = OK(xuiProxyXgePumpInputRect(context, viewport)) && OK(xuiDispatchPendingEvents(context)) && ok;
	return SetKeyboardState(saved) && ok;
}

static void expect_caret(xui_widget editor, int anchor, int offset, int x, int y, const char* label)
{
	xui_code_selection_t selection = {0};
	xui_rect_t caret = xuiEditGetCaretRect(editor), world = xuiWidgetGetWorldRect(editor);
	const int actual_x = caret.fX + world.fX, actual_y = caret.fY + world.fY;
	int ok = OK(xuiCodeSelectionGetState(xuiCodeEditGetSelection(editor), &selection)) &&
		selection.iAnchorOffset == anchor && selection.iCaretOffset == offset &&
		caret.fH > 0 && abs(actual_x - x) <= 1 && actual_y == y;
	if (!ok) printf("  %s: %d:%d at (%d,%d), expected %d:%d at (%d,%d)\n", label,
		selection.iAnchorOffset, selection.iCaretOffset, actual_x, actual_y, anchor, offset, x, y);
	CHECK(ok, label);
}

static int line_number_rect(xui_widget editor, xui_rect_t* rect)
{
	xui_rect_t content = xuiWidgetGetContentRect(editor);
	xui_rect_t world = xuiWidgetGetWorldRect(editor);
	xui_code_margin_model margins = xuiCodeEditGetMargins(editor);
	content.fX += world.fX;
	content.fY += world.fY;
	for (int i = 0; i < xuiCodeMarginModelGetCount(margins); ++i) {
		xui_code_margin_info_t info = {0};
		if (OK(xuiCodeMarginModelGet(margins, i, &info)) && info.iKind == XUI_CODE_MARGIN_LINE_NUMBER)
			return OK(xuiCodeMarginModelGetRect(margins, info.iId, content, rect));
	}
	return 0;
}

static void wrapped_case(xui_context context, HWND window, xui_widget editor,
	xui_proxy proxy, xui_surface image, xui_font font, int scenario)
{
	static const char* const labels[] = {
		"Latin prefix before Hebrew", "Hebrew first on continuation, LTR paragraph",
		"same Hebrew-first continuation, RTL paragraph",
		"same Hebrew-first continuation, RTL paragraph with a Tab before the wrap",
		"Hebrew followed by a Tab and Latin letter on an LTR continuation"
	};
	const int rtl_paragraph = scenario == WRAP_HEBREW_IN_RTL || scenario == WRAP_HEBREW_AFTER_RTL_TAB;
	const int inline_tab = scenario == WRAP_HEBREW_THEN_TAB;
	const char* first_row = scenario == WRAP_HEBREW_AFTER_RTL_TAB ? "\t" HEBREW " " :
		rtl_paragraph ? HEBREW HEBREW HEBREW " " : "WWWWW ";
	const char* continuation = scenario == WRAP_LATIN_FIRST ? line : inline_tab ? HEBREW "\tZ" : HEBREW " - CD";
	const int boundary = (int)strlen(first_row), prefix_len = scenario == WRAP_LATIN_FIRST ? 3 : 0;
	const int alef = boundary + prefix_len, gimel = alef + 4, end = gimel + 2;
	char source[48];
	snprintf(source, sizeof(source), "%s%s\nZ", first_row, continuation);
	const int next_line = boundary + (int)strlen(continuation) + 1;
	xui_text_shape_t prefix = {0}, rtl = {0};
	xui_code_document document = xuiCodeEditGetDocument(editor);
	xui_code_selection_model model = xuiCodeEditGetSelection(editor);
	xui_rect_t home, before_wrap, after_wrap, next, gutter, offset;
	xui_internal_accessible_text_range* range = NULL;
	printf("Wrapped %s\n", labels[scenario]);
	NEED(OK(xuiCodeEditSetText(editor, source)) && OK(xuiLayout(context)) &&
		OK(xuiCodeEditSetScroll(editor, 0, 0)) && OK(xuiEditSetSelection(editor, 0, 0)));
	const uint32_t version = xuiCodeDocumentGetVersion(document);
	const xui_code_token_t tokens[] = {
		{.iStartOffset=gimel, .iEndOffset=end, .iKind=XUI_CODE_TOKEN_STRING, .iStyle=XUI_CODE_TOKEN_STRING},
		{.iStartOffset=end, .iEndOffset=end + 1, .iKind=XUI_CODE_TOKEN_STRING, .iStyle=XUI_CODE_TOKEN_STRING}
	};
	NEED(OK(xuiCodeTokenBufferSetRange(xuiCodeEditGetTokenBuffer(editor), tokens, inline_tab ? 2 : 1, version,
		0, (int)strlen(source))));
	NEED(OK(xuiCodeEditGetOffsetRect(editor, 0, &home)) &&
		OK(xuiCodeEditGetOffsetRect(editor, boundary - 1, &before_wrap)) &&
		OK(xuiCodeEditGetOffsetRect(editor, boundary, &after_wrap)) &&
		OK(xuiCodeEditGetOffsetRect(editor, next_line, &next)) && line_number_rect(editor, &gutter));
	const int row_top = home.fY + home.fH, y = row_top + home.fH / 2;
	CHECK(xuiCodeDocumentGetLineCount(document) == 2 && before_wrap.fY == home.fY &&
		after_wrap.fY == row_top && next.fY == row_top + home.fH,
		"the first logical line occupies exactly two visual rows at the expected soft break");

	/* The identical Hebrew-first continuation inherits its paragraph direction.
	 * In the RTL paragraph, CD and its separator precede Gimel visually. Use
	 * their font advances and the plain Z line's origin to predict Gimel's X. */
	xui_text_item_t item = {.iSize=sizeof(item), .pFont=font,
		.sText=rtl_paragraph ? " - CD" : continuation, .iTextSize=rtl_paragraph ? 5 : prefix_len,
		.iFlags=XUI_TEXT_SHAPE_DEFAULT};
	if (item.iTextSize) NEED(OK(xuiTextShape(context, &item, &prefix)));
	item.sText = continuation + prefix_len;
	item.iTextSize = end - alef;
	item.iFlags |= XUI_TEXT_SHAPE_RTL;
	NEED(OK(xuiTextShape(context, &item, &rtl)) && rtl.iClusterCount == 3);
	const int left = next.fX + (int)lroundf(prefix.fWidth);
	const int width = (int)lroundf(rtl.pClusters[2].fAdvance);
	const int right = left + width;
	NEED(width >= 4 && left > 0 && right < WIDTH && home.fH > 0 && home.fY >= 0 &&
		row_top + 2 * home.fH <= HEIGHT && gutter.fX >= 0 && gutter.fW > 0 &&
		gutter.fX + gutter.fW <= next.fX);
	NEED(OK(proxy->surfaceClear(proxy, image, XUI_COLOR_WHITE)) && OK(xuiRender(context, image, &damage, 1)) &&
		OK(proxy->surfaceReadRGBA(proxy, image, pixels[0][0], WIDTH * 4)));
	const int ink = color_ink(left, row_top, width, home.fH, 255, 0, 255);
	const int row_ink = color_ink(0, row_top, WIDTH, home.fH, 255, 0, 255);
	const int head_ink = color_ink(gutter.fX, home.fY, gutter.fW, home.fH, 0, 192, 0);
	const int continuation_ink = color_ink(gutter.fX, row_top, gutter.fW, home.fH, 0, 192, 0);
	const int next_ink = color_ink(gutter.fX, row_top + home.fH, gutter.fW, home.fH, 0, 192, 0);
	printf("  Gimel [%d,%d) at X=%d..%d row Y=%d token pixels=%d/%d gutter=%d/%d/%d\n",
		gimel, end, left, right, row_top, ink, row_ink, head_ink, continuation_ink, next_ink);
	CHECK(ink >= 10 && ink == row_ink && row_ink == color_ink(0, 0, WIDTH, HEIGHT, 255, 0, 255),
		"Gimel token pixels occupy the leftmost Hebrew cell on the continuation");
	CHECK(head_ink > 4 && continuation_ink == 0 && next_ink > 4,
		"gutter paints numbers for the two logical lines and leaves the continuation blank");

	xui_code_edit_text_hit_t hit = {.iSize=sizeof(hit)};
	NEED(OK(xuiCodeEditHitTestText(editor, left + 1, y, &hit)));
	printf("  Hit byte=%d cluster=[%d,%d) rect=(%d,%d,%d) row=%d:%d trailing=%d\n",
		hit.iByteOffset, hit.iClusterStart, hit.iClusterEnd, hit.tCharacterRect.fX,
		hit.tCharacterRect.fY, hit.tCharacterRect.fW, hit.iLine, hit.iVisualLine, hit.bTrailing);
	CHECK(hit.bInsideText && hit.iLine == 0 && hit.iVisualLine == 1 && hit.bTrailing &&
		hit.iByteOffset == end && hit.iClusterStart == gimel && hit.iClusterEnd == end &&
		abs(hit.tCharacterRect.fX - left) <= 1 && hit.tCharacterRect.fY == row_top &&
		abs(hit.tCharacterRect.fW - width) <= 1,
		"public hit finds the RTL grapheme and its trailing caret edge in visual row one");
	NEED(OK(xuiCodeEditGetOffsetRect(editor, gimel, &offset)));
	printf("  Offset rect=(%d,%d), expected=(%d,%d)\n", offset.fX, offset.fY, right, row_top);
	CHECK(abs(offset.fX - right) <= 1 && offset.fY == row_top,
		"programmatic caret geometry puts the start of Gimel on its right edge");

	xui_code_selection_t selected;
	const xui_rect_t world = xuiWidgetGetWorldRect(editor);
	for (int leading = 0; leading <= 1; ++leading) {
		const int edge = leading ? right : left, byte = leading ? gimel : end;
		NEED(click(context, window, leading ? edge - 1 : edge + 1, y) &&
			OK(xuiCodeSelectionGetState(model, &selected)));
		const xui_rect_t caret = xuiEditGetCaretRect(editor);
		const int caret_x = caret.fX + world.fX, caret_y = caret.fY + world.fY;
		printf("  Native %s click selection=%d:%d caret=(%d,%d), expected byte=%d at (%d,%d)\n",
			leading ? "right" : "left", selected.iAnchorOffset, selected.iCaretOffset,
			caret_x, caret_y, byte, edge, row_top);
		CHECK(selected.iAnchorOffset == byte && selected.iCaretOffset == byte,
			"native click chooses the byte at the expected edge of Gimel");
		CHECK(caret.fH > 0 && abs(caret_x - edge) <= 1 && caret_y == row_top,
			"native caret geometry places the caret at the expected edge of Gimel");
	}
	NEED(key(context, window, VK_LEFT, false));
	expect_caret(editor, end, end, left, row_top, "Left crosses Gimel in visual order");
	NEED(click(context, window, next.fX + 2, y + home.fH) &&
		click(context, window, left + 1, y) && key(context, window, VK_RIGHT, false));
	expect_caret(editor, gimel, gimel, right, row_top, "Right crosses Gimel in visual order");
	NEED(OK(xuiEditSetSelection(editor, gimel, gimel)) && key(context, window, VK_LEFT, true));
	expect_caret(editor, gimel, end, left, row_top, "Shift+Left retains the anchor in the RTL run");
	NEED(click(context, window, next.fX + 2, y + home.fH) &&
		click(context, window, left + 1, y) && key(context, window, VK_RIGHT, true));
	expect_caret(editor, end, gimel, right, row_top, "Shift+Right extends to a smaller UTF-8 byte");
	NEED(xuiCodeSelectionGetCount(model) == 1 && OK(xuiEditSetSelection(editor, end, gimel)) &&
		key(context, window, VK_LEFT, false));
	expect_caret(editor, end, end, left, row_top, "Left collapses to the visual left of the selected RTL cell");
	NEED(OK(xuiEditSetSelection(editor, gimel, end)) && key(context, window, VK_RIGHT, false));
	expect_caret(editor, gimel, gimel, right, row_top, "Right collapses to the visual right of the selected RTL cell");
	NEED(OK(xuiEditSetSelection(editor, gimel, end)) && key(context, window, VK_LEFT, false));
	expect_caret(editor, end, end, left, row_top, "Left collapses to the same visual edge with the endpoints swapped");
	NEED(OK(xuiEditSetSelection(editor, end, gimel)) && key(context, window, VK_RIGHT, false));
	expect_caret(editor, gimel, gimel, right, row_top, "Right collapses to the same visual edge with the endpoints swapped");

	const int row_left = hit.tLineRect.fX, row_right = row_left + hit.tLineRect.fW;
	xui_code_edit_text_hit_t home_hit = {.iSize=sizeof(home_hit)}, end_hit = {.iSize=sizeof(end_hit)};
	NEED(OK(xuiCodeEditHitTestText(editor, row_left - 1, y, &home_hit)) &&
		OK(xuiCodeEditHitTestText(editor, row_right + 1, y, &end_hit)));
	NEED(key(context, window, VK_HOME, false));
	expect_caret(editor, home_hit.iByteOffset, home_hit.iByteOffset, row_left, row_top,
		"Home uses the visual row's left edge");
	NEED(key(context, window, VK_END, true));
	expect_caret(editor, home_hit.iByteOffset, end_hit.iByteOffset, row_right, row_top,
		"Shift+End extends to the visual row's right edge");
	NEED(key(context, window, VK_HOME, true));
	expect_caret(editor, home_hit.iByteOffset, home_hit.iByteOffset, row_left, row_top,
		"Shift+Home returns to the original anchor");
	NEED(key(context, window, VK_END, false) && key(context, window, VK_RIGHT, false));
	expect_caret(editor, next_line, next_line, next.fX, next.fY, "Right leaves the visual row at the hard break");
	NEED(key(context, window, VK_LEFT, false));
	expect_caret(editor, end_hit.iByteOffset, end_hit.iByteOffset, row_right, row_top,
		"Left re-enters bidi from the next physical line at the visual right edge");

	if (scenario == WRAP_LATIN_FIRST) {
		xui_code_edit_text_hit_t upstream = {.iSize=sizeof(upstream)};
		NEED(OK(xuiCodeEditHitTestText(editor, world.fX + world.fW - 12, y - home.fH, &upstream)) &&
			upstream.iByteOffset == boundary && OK(xuiEditSetSelection(editor, boundary, boundary)) &&
			key(context, window, VK_LEFT, true));
		const int upstream_x = upstream.tLineRect.fX + upstream.tLineRect.fW;
		expect_caret(editor, boundary, boundary, upstream_x, home.fY,
			"Shift+Left can move only affinity, leaving an empty selection at the wrap byte");
		NEED(key(context, window, VK_RIGHT, true));
		expect_caret(editor, boundary, boundary, row_left, row_top,
			"Shift+Right restores downstream affinity at the same byte");
		NEED(OK(xuiEditSetSelection(editor, boundary - 1, end)) && key(context, window, VK_RIGHT, false));
		expect_caret(editor, alef, alef, left + (int)lroundf(rtl.fWidth), row_top,
			"Right collapses a cross-wrap selection to the rightmost selected edge on the last row");

		xui_ime_composition_t preedit = {.iSize=sizeof(preedit), .sText="X", .iTextSize=1,
			.bActive=1, .iCursor=1, .iSelectionStart=1, .iSelectionEnd=1};
		NEED(OK(xuiEditSetSelection(editor, gimel, gimel)) && OK(xuiInputImeCompositionEx(context, &preedit)) &&
			OK(xuiDispatchPendingEvents(context)) && key(context, window, VK_RIGHT, false) &&
			OK(xuiCodeSelectionGetState(model, &selected)));
		CHECK(selected.iAnchorOffset == end && selected.iCaretOffset == end,
			"Right during active preedit retains the existing logical fallback");
		SendMessageW(window, WM_CHAR, 'Q', 1);
		NEED(OK(xuiProxyXgePumpInputRect(context, viewport)) && OK(xuiDispatchPendingEvents(context)));
		CHECK(xuiCodeDocumentGetVersion(document) == version && !strcmp(xuiCodeEditGetText(editor), source),
			"Right leaves preedit active and ordinary character input suppressed until cancellation");
		preedit = (xui_ime_composition_t){.iSize=sizeof(preedit), .sText=""};
		NEED(OK(xuiInputImeCompositionEx(context, &preedit)) && OK(xuiDispatchPendingEvents(context)) &&
			OK(xuiEditSetSelection(editor, gimel, gimel)) && key(context, window, VK_LEFT, false));
		expect_caret(editor, end, end, left, row_top, "Visual movement resumes after canceled preedit");
	}

	if (scenario == WRAP_HEBREW_IN_LTR) {
		const int leading_edge = left + (int)lroundf(rtl.fWidth);
		NEED(click(context, window, world.fX + world.fW - 12, y - home.fH) &&
			OK(xuiCodeSelectionGetState(model, &selected)));
		xui_rect_t caret = xuiEditGetCaretRect(editor);
		CHECK(selected.iCaretOffset == boundary && caret.fY + world.fY == home.fY,
			"a hit at the end of the first row keeps upstream soft-break affinity");
		const int upstream_x = caret.fX + world.fX;
		NEED(key(context, window, VK_RIGHT, false));
		expect_caret(editor, end, end, left, row_top, "Right at the soft break enters the next row at its visual left edge");
		NEED(key(context, window, VK_LEFT, false));
		expect_caret(editor, boundary, boundary, upstream_x, home.fY, "Left returns to the previous row's right edge");
		NEED(key(context, window, VK_RIGHT, true));
		expect_caret(editor, boundary, end, left, row_top, "Shift+Right crosses the wrap with a fixed logical anchor");
		NEED(key(context, window, VK_LEFT, true));
		expect_caret(editor, boundary, boundary, upstream_x, home.fY, "Shift+Left restores the anchor and upstream affinity");
		NEED(click(context, window, leading_edge - 1, y) && OK(xuiCodeSelectionGetState(model, &selected)));
		caret = xuiEditGetCaretRect(editor);
		CHECK(selected.iCaretOffset == boundary && abs(caret.fX + world.fX - leading_edge) <= 1 &&
			caret.fY + world.fY == row_top, "the same byte on the RTL leading edge keeps downstream affinity");
		bool handled = false;
		NEED(OK(xuiEditSetSelection(editor, 0, 0)) &&
			OK(xuiCodeEditExecuteCommand(editor, XUI_CODE_COMMAND_MOVE_DOWN, &handled)) && handled &&
			OK(xuiCodeSelectionGetState(model, &selected)));
		caret = xuiEditGetCaretRect(editor);
		CHECK(selected.iCaretOffset == end && abs(caret.fX + world.fX - left) <= 1 &&
			caret.fY + world.fY == row_top, "Down preserves the visual X goal on the mixed continuation");
	}
	NEED(OK(xuiEditSetSelection(editor, gimel, end)) &&
		OK(proxy->surfaceClear(proxy, image, XUI_COLOR_WHITE)) && OK(xuiRender(context, image, &damage, 1)) &&
		OK(proxy->surfaceReadRGBA(proxy, image, pixels[0][0], WIDTH * 4)));
	const int selected_ink = color_ink(left, row_top, width, home.fH, 0, 248, 255);
	CHECK(selected_ink > 4 && selected_ink == color_ink(left, row_top, WIDTH - left, home.fH, 0, 248, 255) &&
		color_ink(0, row_top, left, home.fH, 0, 248, 255) == 0,
		"the logical selection of Gimel fills only its visual cell");
	xui_internal_accessible_text_request request = {XUI_INTERNAL_TEXT_SELECTION, 0, 0, 0};
	xui_rect_t bounds[2];
	uint64_t count = 0;
	NEED(OK(xuiInternalAccessibilityCreateTextRange(editor, 1, &request, &range)) &&
		range && OK(range->ops->getRects(range, bounds, 2, &count)));
	CHECK(count == 1 && abs(bounds[0].fX - left) <= 1 && bounds[0].fY == row_top &&
		abs(bounds[0].fW - width) <= 1, "the accessible selection range uses the same visual row and cell");

	if (inline_tab) {
		xui_rect_t tab, latin;
		NEED(OK(xuiCodeEditGetOffsetRect(editor, end, &tab)) && OK(xuiCodeEditGetOffsetRect(editor, end + 1, &latin)));
		const int tab_width = latin.fX - tab.fX;
		NEED(tab_width >= 4 && tab.fX >= 0 && latin.fX < WIDTH);
		printf("  Tab [%d,%d) has cell X=%d..%d row Y=%d\n", end, end + 1, tab.fX, latin.fX, tab.fY);
		CHECK(tab.fY == row_top && latin.fY == row_top &&
			abs(tab.fX - left - (int)lroundf(rtl.fWidth)) <= 1,
			"a Tab follows the whole visually reversed Hebrew run, before Latin text");
		NEED(OK(xuiCodeEditHitTestText(editor, tab.fX + 1, y, &hit)));
		CHECK(hit.iByteOffset == end && hit.iClusterStart == end && hit.iClusterEnd == end + 1 &&
			!hit.bTrailing && abs(hit.tCharacterRect.fW - tab_width) <= 1,
			"the blank Tab is a hit-testable one-byte cluster");
		NEED(click(context, window, tab.fX + 1, y));
		expect_caret(editor, end, end, tab.fX, row_top, "native click finds the leading Tab edge");
		NEED(key(context, window, VK_RIGHT, true));
		expect_caret(editor, end, end + 1, latin.fX, row_top, "Shift+Right selects exactly one Tab byte");
		NEED(OK(proxy->surfaceClear(proxy, image, XUI_COLOR_WHITE)) && OK(xuiRender(context, image, &damage, 1)) &&
			OK(proxy->surfaceReadRGBA(proxy, image, pixels[0][0], WIDTH * 4)));
		CHECK(color_ink(tab.fX, row_top, tab_width, home.fH, 0, 248, 255) > 4 &&
			color_ink(0, row_top, tab.fX, home.fH, 0, 248, 255) == 0 &&
			color_ink(latin.fX, row_top, WIDTH - latin.fX, home.fH, 0, 248, 255) == 0,
			"selecting only the Tab fills its advance and neither neighboring run");
	}

	NEED(click(context, window, gutter.fX + gutter.fW / 2, y) && OK(xuiCodeSelectionGetState(model, &selected)));
	CHECK(selected.iAnchorOffset == 0 && selected.iCaretOffset == next_line,
		"clicking the blank continuation gutter selects its whole logical line");
	CHECK(xuiCodeDocumentGetVersion(document) == version && !strcmp(xuiCodeEditGetText(editor), source),
		"wrapping and pointer interaction preserve the document");
	if (scenario == WRAP_LATIN_FIRST) {
		NEED(OK(xuiEditSetSelection(editor, 0, 0)) &&
			OK(xuiWidgetSetRect(editor, (xui_rect_t){23, 19, 295, 140})) && OK(xuiLayout(context)) &&
			OK(xuiCodeEditGetOffsetRect(editor, gimel, &offset)));
		CHECK(offset.fY == home.fY, "widening discards the continuation row");
		NEED(OK(xuiWidgetSetRect(editor, (xui_rect_t){23, 19, 176, 140})) && OK(xuiLayout(context)) &&
			OK(xuiCodeEditGetOffsetRect(editor, gimel, &offset)));
		CHECK(abs(offset.fX - right) <= 1 && offset.fY == row_top,
			"narrowing rebuilds the continuation with its original visual geometry");
	}
	++ran;
done:
	if (range) range->ops->release(range);
	xuiTextShapeFree(&prefix);
	xuiTextShapeFree(&rtl);
}

static void wrapped_tab(xui_context context, HWND window, xui_widget editor)
{
	static const char source[] = "WWWWW AB\tCD\nZ";
	enum { BEFORE_WRAP = 5, AFTER_WRAP = 6, TAB = 8 };
	xui_rect_t before, after, tab, next;
	NEED(OK(xuiCodeEditSetText(editor, source)) && OK(xuiLayout(context)) &&
		OK(xuiCodeEditGetOffsetRect(editor, BEFORE_WRAP, &before)) &&
		OK(xuiCodeEditGetOffsetRect(editor, AFTER_WRAP, &after)) &&
		OK(xuiCodeEditGetOffsetRect(editor, TAB, &tab)) &&
		OK(xuiCodeEditGetOffsetRect(editor, TAB + 1, &next)));
	CHECK(before.fY + before.fH == after.fY && after.fY == tab.fY &&
		tab.fY == next.fY && tab.fX < next.fX, "the ASCII tab has an advance on the continuation row");
	NEED(OK(xuiEditSetSelection(editor, BEFORE_WRAP, BEFORE_WRAP)) && key(context, window, VK_RIGHT, false));
	expect_caret(editor, AFTER_WRAP, AFTER_WRAP, after.fX, after.fY, "ASCII Right crosses the wrap in one logical step");
	NEED(key(context, window, VK_LEFT, false));
	expect_caret(editor, BEFORE_WRAP, BEFORE_WRAP, before.fX, before.fY, "ASCII Left crosses back in one logical step");
	NEED(OK(xuiEditSetSelection(editor, TAB, TAB)) && key(context, window, VK_RIGHT, false));
	expect_caret(editor, TAB + 1, TAB + 1, next.fX, next.fY, "Right crosses a wrapped code tab in one step");
	NEED(key(context, window, VK_LEFT, true));
	expect_caret(editor, TAB + 1, TAB, tab.fX, tab.fY, "Shift+Left selects the wrapped code tab");
	++ran;
done:
	return;
}

static int render_pixels(xui_context context, xui_proxy proxy, xui_surface image)
{
	return OK(proxy->surfaceClear(proxy, image, XUI_COLOR_WHITE)) &&
		OK(xuiRender(context, image, &damage, 1)) &&
		OK(proxy->surfaceReadRGBA(proxy, image, pixels[0][0], WIDTH * 4));
}

static int color_islands(int y, int r, int g, int b)
{
	int islands = 0, previous = 0;
	for (int x = 0; x < WIDTH; ++x) {
		const int here = rgb_matches(x, y, r, g, b);
		islands += here && !previous;
		previous = here;
	}
	return islands;
}

static void mixed_virtual_case(xui_context context, xui_widget editor, xui_proxy proxy,
	xui_surface image, int wrap, int ime, int replace, int long_bytes)
{
	static const char preview[] = "\xd7\x93" "x" "\xd7\x94";
	const char* body = wrap >= 4 ? "AB " HEBREW "\tCD" : "AB " HEBREW " CD";
	const char* prefix = wrap == 6 ? HEBREW "\t" : wrap == 5 ? "\t" :
		wrap >= 3 ? "\tWWWWWW " : wrap == 2 ? "WWWWWWWWW " : "";
	const bool wrapping = wrap > 0 && wrap <= 4;
	const bool tabbed = wrap >= 5;
	const int prefixBytes = (int)strlen(prefix), anchor = prefixBytes + 5, cursor = 2;
	const int removed = replace ? 2 : 0;
	const int size = (int)sizeof(preview) - 1, after = anchor + size;
	size_t capacity = (size_t)long_bytes + 64;
	char* source = malloc(capacity);
	char* committed = malloc(capacity);
	xui_code_document document = xuiCodeEditGetDocument(editor);
	xui_rect_t candidate = {0}, expected, row, home;
	xui_code_selection_t selection;
	unsigned char ink[HEIGHT][WIDTH] = {0};
	NEED(source && committed);
	int source_bytes = snprintf(source, capacity, "%s%s", prefix, body);
	int committed_bytes = snprintf(committed, capacity, "%s%.*s%s%s", prefix, 5, body, preview, body + 5 + removed);
	if (long_bytes) {
		/* A wide word forces the first break after the edited text. */
		source[source_bytes++] = committed[committed_bytes++] = ' ';
		int tail = long_bytes - source_bytes;
		memset(source + source_bytes, 'W', (size_t)tail);
		memset(committed + committed_bytes, 'W', (size_t)tail);
		source_bytes += tail;
		committed_bytes += tail;
	}
	memcpy(source + source_bytes, "\nZ", 3);
	memcpy(committed + committed_bytes, "\nZ", 3);
	NEED(OK(xuiCodeEditSetWordWrap(editor, wrapping)) && OK(xuiCodeEditSetText(editor, source)) &&
		OK(xuiLayout(context)) && OK(xuiSetFocusWidget(context, editor)) &&
		OK(xuiEditSetSelection(editor, anchor, anchor)) && OK(xuiCodeEditGetOffsetRect(editor, anchor, &row)) &&
		OK(xuiCodeEditGetOffsetRect(editor, 0, &home)) && (!wrapping || wrap < 2 || row.fY > home.fY));
	const uint32_t version = xuiCodeDocumentGetVersion(document);
	const xui_code_token_t source_tokens[] = {
		{.iStartOffset=prefixBytes + 7, .iEndOffset=prefixBytes + 9,
		 .iKind=XUI_CODE_TOKEN_STRING, .iStyle=XUI_CODE_TOKEN_STRING},
		{.iStartOffset=source_bytes - 2, .iEndOffset=source_bytes,
		 .iKind=XUI_CODE_TOKEN_STRING, .iStyle=XUI_CODE_TOKEN_STRING}
	};
	NEED(OK(xuiCodeTokenBufferSetRange(xuiCodeEditGetTokenBuffer(editor), source_tokens,
		tabbed ? 2 : 1, version, 0, source_bytes + 2)));
	if (long_bytes) {
		NEED(render_pixels(context, proxy, image));
		memset(&shape_work, 0, sizeof(shape_work));
	}
	if (ime) {
		const xui_ime_composition_t composition = {.iSize=sizeof(composition), .sText=preview, .iTextSize=size,
			.bActive=1, .iCursor=cursor, .iSelectionStart=cursor, .iSelectionEnd=cursor, .bReplacementRange=1,
			.iReplacementStart=anchor, .iReplacementEnd=anchor + removed, .iAttribute=XUI_IME_ATTRIBUTE_INPUT_ERROR};
		NEED(OK(xuiInputImeCompositionEx(context, &composition)) && OK(xuiDispatchPendingEvents(context)) &&
			xuiHasImeCandidateRect(context));
		candidate = xuiGetImeCandidateRect(context);
	} else {
		NEED(OK(xuiCodeEditSetInlineCompletion(editor, anchor, preview)));
	}
	NEED(row.fY >= 0 && row.fH >= 8 && row.fY + row.fH <= HEIGHT && render_pixels(context, proxy, image));
	if (long_bytes) {
		printf("  long preview shaped %d bytes (%d retained)\n", shape_work.bytes, shape_work.retained_bytes);
		CHECK(shape_work.bytes < 512, "long preview shapes visible text only");
	}
	/* Compare against normal token painting in the same colors. */
	int virtual_pixels = 0;
	for (int y = row.fY; y < row.fY + row.fH - 3; ++y)
		for (int x = 0; x < WIDTH; ++x) {
			const int ghost = ime ? rgb_matches(x, y, 37, 99, 235) : rgb_matches(x, y, 24, 151, 195);
			ink[y][x] = ghost | (rgb_matches(x, y, 15, 23, 42) << 1) |
				(rgb_matches(x, y, 255, 0, 255) << 2);
			virtual_pixels += ghost;
		}
	CHECK(virtual_pixels > 20, "virtual text actually paints");
	CHECK(xuiCodeDocumentGetVersion(document) == version && !strcmp(xuiCodeEditGetText(editor), source) &&
		OK(xuiCodeSelectionGetState(xuiCodeEditGetSelection(editor), &selection)) &&
		selection.iAnchorOffset == anchor && selection.iCaretOffset == anchor,
		"preview does not mutate document, selection, or version");
	if (ime) {
		const xui_ime_composition_t clause = {.iSize=sizeof(clause), .sText=preview, .iTextSize=size,
			.bActive=1, .iCursor=cursor, .iSelectionStart=0, .iSelectionEnd=size, .bReplacementRange=1,
			.iReplacementStart=anchor, .iReplacementEnd=anchor + removed, .iAttribute=XUI_IME_ATTRIBUTE_INPUT_ERROR};
		if (long_bytes) memset(&shape_work, 0, sizeof(shape_work));
		NEED(OK(xuiInputImeCompositionEx(context, &clause)) && OK(xuiDispatchPendingEvents(context)) &&
			render_pixels(context, proxy, image));
		if (long_bytes) {
			printf("  clause update shaped %d retained bytes\n", shape_work.retained_bytes);
			CHECK(shape_work.retained_bytes == 0, "clause-only update reuses the long-row projection");
		}
		CHECK(color_islands(row.fY + 1, 0, 248, 255) >= 2 &&
			color_islands(row.fY + row.fH - 2, 220, 38, 38) >= 2,
			"the IME clause and underline leave the intervening document glyph cells unmarked");
		xui_rect_t next, unchanged;
		const int nextByte = (int)strlen(source) - 1;
		NEED(OK(xuiCodeEditGetOffsetRect(editor, nextByte, &next)) &&
			OK(xuiCodeEditSetInlineCompletion(editor, anchor, "ghost\nextra")) &&
			OK(xuiLayout(context)) &&
			OK(xuiCodeEditGetOffsetRect(editor, nextByte, &unchanged)));
		CHECK(!xuiCodeEditHasInlineCompletion(editor) && next.fY == unchanged.fY,
			"a completion arriving during preedit neither becomes actionable nor adds rows");
		const xui_ime_composition_t cancel = {.iSize=sizeof(cancel), .sText=""};
		NEED(OK(xuiInputImeCompositionEx(context, &cancel)) && OK(xuiDispatchPendingEvents(context)));
		CHECK(abs(xuiGetImeCandidateRect(context).fX - row.fX) <= 1, "cancel restores candidate origin");
	} else {
		NEED(OK(xuiCodeEditClearInlineCompletion(editor)));
	}
	NEED(render_pixels(context, proxy, image));
	CHECK(color_ink(0, row.fY, WIDTH, row.fH, ime ? 37 : 24, ime ? 99 : 151, ime ? 235 : 195) == 0,
		"cancel clears virtual glyphs");

	NEED(OK(xuiCodeEditSetText(editor, committed)) && OK(xuiLayout(context)));
	const int kind = ime ? XUI_CODE_TOKEN_KEYWORD : XUI_CODE_TOKEN_COMMENT;
	const xui_code_token_t tokens[] = {
		{.iStartOffset=anchor, .iEndOffset=after, .iKind=kind, .iStyle=kind},
		{.iStartOffset=source_tokens[0].iStartOffset + size - removed,
		 .iEndOffset=source_tokens[0].iEndOffset + size - removed,
		 .iKind=XUI_CODE_TOKEN_STRING, .iStyle=XUI_CODE_TOKEN_STRING},
		{.iStartOffset=committed_bytes - 2, .iEndOffset=committed_bytes,
			.iKind=XUI_CODE_TOKEN_STRING, .iStyle=XUI_CODE_TOKEN_STRING}
	};
	NEED(OK(xuiCodeTokenBufferSetRange(xuiCodeEditGetTokenBuffer(editor), tokens, tabbed ? 3 : 2,
		xuiCodeDocumentGetVersion(document), 0, committed_bytes + 2)) &&
		OK(xuiCodeEditGetOffsetRect(editor, anchor + cursor, &expected)) &&
		expected.fY == row.fY && render_pixels(context, proxy, image));
	int diff[3] = {0}, reference = 0;
	for (int y = row.fY; y < row.fY + row.fH - 3; ++y)
		for (int x = 0; x < WIDTH; ++x) {
			const int target = ime ? rgb_matches(x, y, 37, 99, 235) : rgb_matches(x, y, 24, 151, 195);
			diff[0] += target != (ink[y][x] & 1);
			diff[1] += rgb_matches(x, y, 15, 23, 42) != ((ink[y][x] >> 1) & 1);
			diff[2] += rgb_matches(x, y, 255, 0, 255) != ((ink[y][x] >> 2) & 1);
			reference += target;
		}
	printf("Virtual wrap=%d ime=%d replace=%d long=%d: virtual/reference=%d/%d mask differences=%d/%d/%d",
		wrap, ime, replace, long_bytes, virtual_pixels, reference, diff[0], diff[1], diff[2]);
	if (ime) printf(" candidate=(%d,%d) expected=(%d,%d)", candidate.fX, candidate.fY, expected.fX, expected.fY);
	putchar('\n');
	CHECK(reference > 20 && diff[0] == 0, "mixed virtual glyphs are shaped in document context");
	CHECK(diff[1] == 0 && diff[2] == 0, "document glyphs and suffix syntax colors move without overlap");
	if (tabbed) {
		xui_rect_t suffix;
		NEED(OK(xuiCodeEditGetOffsetRect(editor, committed_bytes - 2, &suffix)));
		int suffix_ink = 0;
		for (int y = row.fY; y < row.fY + row.fH - 3; ++y)
			for (int x = suffix.fX; x >= 0 && x < WIDTH; ++x)
				suffix_ink += (ink[y][x] & 4) != 0;
		CHECK(suffix_ink > 10, "colored suffix beyond the trailing Tab remains visible in the projected view");
	}
	if (ime) CHECK(candidate.fX == expected.fX && candidate.fY == expected.fY,
		"synthetic composition candidate follows the visual cursor in the projected row");
	++ran;
done:
	free(committed);
	free(source);
	return;
}

static void reflow_virtual_case(xui_context context, xui_widget editor, xui_proxy proxy,
	xui_surface image, int ime, bool shrink, bool tab, int bytes, int prefix)
{
	const char* short_line = tab ? "AB " HEBREW "\tCD" : "AB " HEBREW " CD";
	static const char words[] = "\xd7\x93" " xy abc def xyz " "\xd7\x94" " ghi";
	const int header = prefix ? 5 : 0;
	prefix += header;
	bytes += header;
	const char* inserted = shrink ? "x" : words;
	const int size = (int)strlen(inserted), first = prefix + 5;
	const int last = first + (shrink ? (int)sizeof(words) - 1 : 0);
	const size_t capacity = (size_t)bytes + 128;
	char* source = malloc(capacity);
	char* committed = malloc(capacity);
	float scroll = 0;
	xui_rect_t before, during, after, expected, suffix, candidate = {0};
	const xui_code_token_t projected = {.iStartOffset = first, .iEndOffset = first + size,
		.iKind = ime ? XUI_CODE_TOKEN_KEYWORD : XUI_CODE_TOKEN_COMMENT,
		.iStyle = ime ? XUI_CODE_TOKEN_KEYWORD : XUI_CODE_TOKEN_COMMENT};
	const uint32_t mark = ime ? 0 : 1;
	unsigned char preview[HEIGHT][WIDTH];
	bool underlined[HEIGHT] = {false};
	int painted = 0, differ = 0;
	NEED(source && committed);
	if (prefix) {
		memset(source, 'W', (size_t)prefix);
		memcpy(source, "HEAD\n", 5);
		source[prefix - 1] = ' ';
	}
	int n = prefix + snprintf(source + prefix, capacity - prefix, "%.5s%s%s",
		short_line, shrink ? words : "", short_line + 5);
	const int suffixAt = n - 1;
	if (bytes) {
		NEED(n < bytes);
		source[n++] = ' ';
		memset(source + n, 'W', (size_t)(bytes - n));
		if (tab) {
			memcpy(source + n + 2, "\t\t", 2);
			source[bytes - 1] = '\t';
		}
		n = bytes;
	}
	memcpy(source + n, "\nFOLLOW", sizeof("\nFOLLOW"));
	snprintf(committed, capacity, "%.*s%s%s", first, source, inserted, source + last);
	const int tail = n + 1;
	NEED(OK(xuiCodeEditSetWordWrap(editor, 1)) && OK(xuiCodeEditSetText(editor, source)) &&
		OK(xuiLayout(context)) && OK(xuiSetFocusWidget(context, editor)) && OK(xuiEditSetSelection(editor, first, first)) &&
		OK(xuiCodeEditSetScroll(editor, 0, 0)));
	if (prefix) {
		xui_rect_t anchor;
		NEED(OK(xuiCodeEditGetOffsetRect(editor, first, &anchor)));
		scroll = anchor.fY - 23;
		NEED(scroll > 0 && OK(xuiCodeEditSetScroll(editor, 0, scroll)));
	}
	NEED(render_pixels(context, proxy, image) &&
		OK(xuiCodeEditGetOffsetRect(editor, tail, &before)));
	if (prefix) {
		float actual = 0;
		xui_rect_t visible;
		NEED(OK(xuiCodeEditGetScroll(editor, NULL, &actual)) && OK(xuiCodeEditGetOffsetRect(editor, first, &visible)));
		CHECK(actual == scroll && abs(visible.fY - 23) <= 1,
			"measuring scrollbar widths keeps a late row visible before composition");
	}
	memset(&shape_work, 0, sizeof(shape_work));
	xui_code_document doc = xuiCodeEditGetDocument(editor);
	const uint32_t version = xuiCodeDocumentGetVersion(doc);
	if (ime) {
		const xui_ime_composition_t comp = {.iSize = sizeof(comp), .sText = inserted, .iTextSize = size,
			.bActive = 1, .iCursor = size, .iSelectionStart = size, .iSelectionEnd = size,
			.bReplacementRange = 1, .iReplacementStart = first, .iReplacementEnd = last,
			.iAttribute = XUI_IME_ATTRIBUTE_INPUT_ERROR};
		NEED(OK(xuiInputImeCompositionEx(context, &comp)) && OK(xuiDispatchPendingEvents(context)) &&
			xuiHasImeCandidateRect(context));
		candidate = xuiGetImeCandidateRect(context);
	} else {
		NEED(OK(xuiCodeEditSetInlineCompletion(editor, first, inserted)));
	}
	NEED(OK(xuiLayout(context)) && OK(xuiCodeEditGetOffsetRect(editor, tail, &during)) &&
		OK(xuiCodeEditGetOffsetRect(editor, suffixAt, &suffix)) &&
		render_pixels(context, proxy, image));
	xui_code_edit_text_hit_t hit = {.iSize = sizeof(hit)};
	NEED(OK(xuiCodeEditHitTestText(editor, suffix.fX + 1, suffix.fY + 8, &hit)));
	CHECK(hit.iClusterStart == suffixAt && hit.iClusterEnd == suffixAt + 1 && hit.tCharacterRect.fY == suffix.fY,
		"visible suffix hit maps back to committed byte offsets");
	if (bytes) {
		printf("  source=%d anchor=%d shape=%d retained=%d\n", bytes - header, first, shape_work.bytes, shape_work.retained_bytes);
		CHECK(shape_work.bytes < 512 && shape_work.retained_bytes < 256,
			"reflow shapes only the edit neighborhood and demanded rows");
		memset(&shape_work, 0, sizeof(shape_work));
		xui_rect_t repeat;
		NEED(OK(xuiCodeEditGetOffsetRect(editor, suffixAt, &repeat)));
		CHECK(!shape_work.calls && repeat.fY == suffix.fY && repeat.fX == suffix.fX,
			"repeated projected hit geometry reuses shape caches");
	}
	xui_code_selection_t selection;
	CHECK(!strcmp(xuiCodeEditGetText(editor), source) && xuiCodeDocumentGetVersion(doc) == version &&
		!xuiCodeDocumentCanUndo(doc) && OK(xuiCodeSelectionGetState(xuiCodeEditGetSelection(editor), &selection)) &&
		selection.iAnchorOffset == first && selection.iCaretOffset == first, "reflow does not edit source or create Undo");
	for (int y = 0; y < HEIGHT; ++y)
		for (int x = 0; x < WIDTH; ++x) {
			const int ghost = mark ? rgb_matches(x, y, 24, 151, 195) : rgb_matches(x, y, 37, 99, 235);
			preview[y][x] = (unsigned char)(ghost | (rgb_matches(x, y, 15, 23, 42) << 1));
			painted += ghost;
		}
	if (ime) {
		int underlinedRows = 0;
		for (int y = 0; y < HEIGHT; ++y) {
			underlined[y] = color_ink(0, y, WIDTH, 1, 220, 38, 38) > 3;
			underlinedRows += underlined[y];
		}
		CHECK(shrink ? underlinedRows == 1 : underlinedRows > 1,
			"IME decoration covers each projected composition row");
		if (bytes && !shrink) {
			const xui_ime_composition_t clause = {.iSize = sizeof(clause), .sText = inserted,
				.iTextSize = size, .bActive = 1, .iCursor = size, .iSelectionStart = 0,
				.iSelectionEnd = size, .bReplacementRange = 1, .iReplacementStart = first,
				.iReplacementEnd = last, .iAttribute = XUI_IME_ATTRIBUTE_INPUT_ERROR};
			memset(&shape_work, 0, sizeof(shape_work));
			NEED(OK(xuiInputImeCompositionEx(context, &clause)) && OK(xuiDispatchPendingEvents(context)) &&
				render_pixels(context, proxy, image));
			int highlighted = 0;
			for (int y = 0; y < HEIGHT; ++y)
				if (underlined[y] && color_ink(0, y, WIDTH, 1, 0, 248, 255) +
					(y > 2 ? color_ink(0, y - 2, WIDTH, 1, 0, 248, 255) : 0) > 3) ++highlighted;
			CHECK(highlighted > 1 && highlighted == underlinedRows && !shape_work.retained_bytes,
				"changing the clause highlights every composition row without reshaping");
		}
	}
	if (ime) {
		const xui_ime_composition_t cancel = {.iSize = sizeof(cancel), .sText = ""};
		NEED(OK(xuiInputImeCompositionEx(context, &cancel)) && OK(xuiDispatchPendingEvents(context)));
	} else {
		NEED(OK(xuiCodeEditClearInlineCompletion(editor)));
	}
	NEED(OK(xuiLayout(context)) && OK(xuiCodeEditGetOffsetRect(editor, tail, &after)));
	CHECK(after.fY == before.fY && !strcmp(xuiCodeEditGetText(editor), source), "cancel restores following row and source");
	NEED(OK(xuiCodeEditSetText(editor, committed)) && OK(xuiLayout(context)) &&
		OK(xuiCodeEditSetScroll(editor, 0, scroll)) &&
		OK(xuiCodeTokenBufferSetRange(xuiCodeEditGetTokenBuffer(editor), &projected, 1,
			xuiCodeDocumentGetVersion(doc), 0, (int)strlen(committed))) &&
		OK(xuiCodeEditGetOffsetRect(editor, first + size, &expected)) &&
		OK(xuiCodeEditGetOffsetRect(editor, tail + size - (last - first), &after)) &&
		render_pixels(context, proxy, image));
	/* The underline can replace descender pixels on its scanline. */
	for (int y = 0; y < HEIGHT; ++y) {
		if (underlined[y]) continue;
		for (int x = 0; x < WIDTH; ++x) {
			const int ghost = mark ? rgb_matches(x, y, 24, 151, 195) : rgb_matches(x, y, 37, 99, 235);
			const int ink = ghost | (rgb_matches(x, y, 15, 23, 42) << 1);
			differ += ink != preview[y][x];
		}
	}
	printf("Virtual reflow: ime=%d shrink=%d tab=%d next row was=%d during=%d after commit=%d diff=%d; candidate=%d,%d expected=%d,%d\n",
		ime, shrink, tab, before.fY, during.fY, after.fY, differ, candidate.fX, candidate.fY, expected.fX, expected.fY);
	CHECK((shrink ? after.fY < before.fY : after.fY > before.fY) && during.fY == after.fY,
		"following logical line follows projected soft rows");
	CHECK(painted > 20 && differ == 0, "preview and logical suffix use the same pixels as a normal committed layout");
	if (ime) CHECK(candidate.fX == expected.fX && candidate.fY == expected.fY,
		"candidate tracks the composition cursor on its projected row");
	++ran;
done:
	free(committed);
	free(source);
	return;
}

/* Keep the accepted paragraph identical. Moving the insertion by one byte
 * puts either edge of the 48-byte shaping context at A|V or AV|x. */
static int reflow_kerning(void)
{
	static const char prefix[] = "ab " HEBREW " a";
	static const char suffix[] = "\tXYZ " HEBREW " e\xcc\x81 ffi ";
	static const struct { const char* face; int width; } cases[] = {{"calibri.ttf", 203}, {"arial.ttf", 209}};
	enum { span = 48, v = sizeof(prefix) + span, tab = v + span + 3, bytes = 16 * 1024 + 1 };
	const int offsets[] = {v, tab + 1, bytes + 1};
	enum { faceCount = sizeof(cases) / sizeof(*cases), samples = sizeof(offsets) / sizeof(*offsets) };
	char accepted[bytes + 16], source[sizeof(accepted)], windows[MAX_PATH], path[MAX_PATH + 32];
	xui_context context = NULL;
	xui_font fonts[faceCount] = {0};
	xui_widget root, editor;
	int result = 2;
	const UINT length = GetWindowsDirectoryA(windows, sizeof(windows));
	NEED(length && length < sizeof(windows) && OK(xuiCreateXge(&context)));
	NEED(OK(xuiSetViewportSize(context, WIDTH, 320)) && OK(xuiWidgetCreate(context, &root)) &&
		OK(xuiSetRootWidget(context, root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)));
	memset(accepted, 'x', tab);
	memcpy(accepted, prefix, sizeof(prefix) - 1);
	memcpy(accepted + v - 1, "AV", 2);
	memcpy(accepted + tab, suffix, sizeof(suffix) - 1);
	memset(accepted + tab + sizeof(suffix) - 1, 'W', bytes - tab - sizeof(suffix) + 1);
	strcpy(accepted + bytes, "\nFOLLOW");
	for (int f = 0; f < faceCount; ++f) {
		const int width = cases[f].width;
		snprintf(path, sizeof(path), "%s/Fonts/%s", windows, cases[f].face);
		if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) {
			printf("SKIP CodeEdit kerning: missing %s\n", cases[f].face);
			continue;
		}
		NEED(OK(xuiContextXgeLoadFont(context, &fonts[f], path, 24, XUI_FONT_FORMAT_TTF)));
		const xui_code_edit_desc_t desc = {.iSize=sizeof(desc), .pFont=fonts[f], .sText="", .iTabColumns=4};
		NEED(OK(xuiCodeEditCreate(context, &editor, &desc)) && OK(xuiWidgetAddChild(root, editor)) &&
			OK(xuiWidgetSetRect(editor, (xui_rect_t){0, 0, width, 320})) &&
			OK(xuiCodeEditSetDefaultMargins(editor, 0, 0, 0, 0)) && OK(xuiCodeEditSetWordWrap(editor, 1)));
		for (int left = 0; left <= 1; ++left) for (int control = 0; control <= 1; ++control) {
			const int first = v + (left ? span : -span - 1) + control;
			xui_rect_t before[samples], after;
			/* Remove one x, then warm the unmodified line before proposing it back. */
			memcpy(source, accepted, first);
			strcpy(source + first, accepted + first + 1);
			NEED(OK(xuiCodeEditSetText(editor, source)) && OK(xuiLayout(context)) &&
				OK(xuiEditSetSelection(editor, first, first)) && OK(xuiCodeEditGetOffsetRect(editor, first, &after)) &&
				OK(xuiCodeEditSetInlineCompletion(editor, first, "x")) && OK(xuiLayout(context)) &&
				OK(xuiCodeEditSetScroll(editor, 0, 0)));
			for (int i = 0; i < samples; ++i)
				NEED(OK(xuiCodeEditGetOffsetRect(editor, offsets[i] - (offsets[i] > first), &before[i])));
			NEED(OK(xuiCodeEditAcceptInlineCompletion(editor)) && OK(xuiLayout(context)) &&
				OK(xuiCodeEditSetScroll(editor, 0, 0)) && !strcmp(xuiCodeEditGetText(editor), accepted));
			for (int i = 0; i < samples; ++i) {
				NEED(OK(xuiCodeEditGetOffsetRect(editor, offsets[i], &after)));
				const bool same = before[i].fX == after.fX && before[i].fY == after.fY;
				if (!same) fprintf(stderr, "%s width=%d %s %s offset=%d preview=(%d,%d) accepted=(%d,%d)\n",
					cases[f].face, width, left ? "left" : "right", control ? "AV|x" : "A|V", offsets[i],
					before[i].fX, before[i].fY, after.fX, after.fY);
				CHECK(same, "long mixed preview preserves kerning at the shaping boundary");
			}
			++ran;
		}
	}
	printf("CodeEdit kerning: %d cases, %d checks, %d failures\n", ran, checks, failures);
	result = failures != 0;
done:
	if (context) xuiDestroy(context);
	for (int f = 0; f < faceCount; ++f)
		if (fonts[f] && !OK(xuiFontReleaseChecked(fonts[f]))) result = 2;
	return result;
}

static void reflow_candidate_scroll(xui_context context, xui_widget editor)
{
	static const char original[] = "AB " HEBREW " CD\nFOLLOW\nONE\nTWO";
	static const char input[] = "\xd7\x93" " xy abc def xyz " "\xd7\x94" " ghi jkl mno pqr";
	const xui_rect_t rect = {23, 19, 198, 75};
	const int offset = 5, bytes = (int)sizeof(input) - 1;
	const xui_ime_composition_t comp = {.iSize = sizeof(comp), .sText = input, .iTextSize = bytes,
		.bActive = 1, .iCursor = bytes, .iSelectionStart = bytes, .iSelectionEnd = bytes};
	const xui_ime_composition_t cancel = {.iSize = sizeof(cancel), .sText = ""};
	float before = 0, during = 0, after = 0;
	NEED(OK(xuiWidgetSetRect(editor, rect)) && OK(xuiCodeEditSetText(editor, original)) &&
		OK(xuiLayout(context)) && OK(xuiCodeEditSetScroll(editor, 0, 0)) &&
		OK(xuiEditSetSelection(editor, offset, offset)) && OK(xuiCodeEditGetScroll(editor, NULL, &before)));
	for (int manual = 0; manual < 2; ++manual) {
		NEED(OK(xuiInputImeCompositionEx(context, &comp)) && OK(xuiDispatchPendingEvents(context)) &&
			xuiHasImeCandidateRect(context) && OK(xuiCodeEditGetScroll(editor, NULL, &during)));
		const xui_rect_t candidate = xuiGetImeCandidateRect(context);
		printf("Candidate scroll: before=%g during=%g candidate=%d..%d\n", before, during,
			candidate.fY, candidate.fY + candidate.fH);
		CHECK(during > before && candidate.fY >= rect.fY && candidate.fY + candidate.fH <= rect.fY + rect.fH,
			"projected IME cursor scrolls into view");
		if (manual) NEED(OK(xuiCodeEditSetScroll(editor, 0, 8)));
		NEED(OK(xuiInputImeCompositionEx(context, &cancel)) && OK(xuiDispatchPendingEvents(context)) &&
			OK(xuiCodeEditGetScroll(editor, NULL, &after)));
		CHECK(after == (manual ? 8 : before), "cancel restores only automatically changed scroll");
	}
	++ran;
done:
	return;
}

static void wrapped_bounds(xui_context context, HWND window, xui_widget editor,
	xui_proxy proxy, xui_surface image)
{
	enum { BOUND = 16 * 1024, ALEF = 8, GIMEL = 12 };
	static const char prefix[] = "\t" HEBREW " " HEBREW " - CD ";
	static const int sizes[] = {BOUND - 1, BOUND, 4 * BOUND};
	char* source = malloc(4 * BOUND + 1);
	LARGE_INTEGER frequency, start, cold, warm;
	NEED(source && QueryPerformanceFrequency(&frequency));
	memcpy(source, prefix, sizeof(prefix) - 1);
	for (size_t i = 0; i < sizeof(sizes) / sizeof(*sizes); ++i) {
		const int bytes = sizes[i];
		memset(source + sizeof(prefix) - 1, 'W', (size_t)bytes - (sizeof(prefix) - 1));
		source[bytes] = '\0';
		memset(&shape_work, 0, sizeof(shape_work));
		QueryPerformanceCounter(&start);
		xui_rect_t alef, gimel, first;
		NEED(OK(xuiCodeEditSetText(editor, source)) && OK(xuiLayout(context)) &&
			OK(xuiCodeEditSetScroll(editor, 0, 0)) && OK(xuiCodeEditGetOffsetRect(editor, 0, &first)) &&
			OK(xuiCodeEditGetOffsetRect(editor, ALEF, &alef)) && OK(xuiCodeEditGetOffsetRect(editor, GIMEL, &gimel)));
		QueryPerformanceCounter(&cold);
		const int cold_calls = shape_work.calls;
		for (int j = 0; j < 32; ++j) {
			xui_rect_t repeat;
			NEED(OK(xuiCodeEditGetOffsetRect(editor, GIMEL, &repeat)) && repeat.fX == gimel.fX && repeat.fY == gimel.fY);
		}
		QueryPerformanceCounter(&warm);
		printf("  Wrapped bytes=%d continuation alef/gimel=%d/%d row=%d shape calls=%d bytes=%d largest=%d"
			" retained=%d RTL calls=%d warm calls=%d cold_ms=%.3f warm_32_ms=%.3f\n",
			bytes, alef.fX, gimel.fX, gimel.fY, cold_calls, shape_work.bytes, shape_work.max_bytes,
			shape_work.retained_bytes, shape_work.rtl_calls, shape_work.calls - cold_calls,
			1000.0 * (cold.QuadPart - start.QuadPart) / frequency.QuadPart,
			1000.0 * (warm.QuadPart - cold.QuadPart) / frequency.QuadPart);
		CHECK(gimel.fY == first.fY + first.fH && gimel.fY == alef.fY, "the probe glyphs share a continuation");
		CHECK(gimel.fX < alef.fX && shape_work.rtl_calls > 0, "bidi glyph order survives the long-line threshold");
		CHECK(shape_work.retained_bytes <= 2 * BOUND, "cold retained shaping is bounded independently of line bytes");
		CHECK(shape_work.calls == cold_calls, "warm offset queries do not reshape the paragraph");
		if (bytes < BOUND) continue;

		CHECK(shape_work.retained_bytes <= 256 && shape_work.bytes <= bytes + 256,
			"long bidi geometry adds only requested rows to the existing measurement pass");
		xui_code_edit_text_hit_t hit = {.iSize=sizeof(hit)};
		const int y = gimel.fY + gimel.fH / 2;
		NEED(OK(xuiCodeEditHitTestText(editor, gimel.fX - 2, y, &hit)));
		CHECK(hit.iClusterStart == GIMEL && hit.iClusterEnd == GIMEL + 2 && hit.iByteOffset == GIMEL,
			"long continuation hit testing uses the RTL cluster's leading edge");
		NEED(click(context, window, gimel.fX - 2, y) && key(context, window, VK_LEFT, false));
		xui_code_selection_t selection;
		NEED(OK(xuiCodeSelectionGetState(xuiCodeEditGetSelection(editor), &selection)));
		CHECK(selection.iCaretOffset == GIMEL + 2, "Left follows visual order on the long continuation");

		xui_code_document document = xuiCodeEditGetDocument(editor);
		const uint32_t version = xuiCodeDocumentGetVersion(document);
		const xui_code_token_t token = {.iStartOffset=GIMEL, .iEndOffset=GIMEL + 2,
			.iKind=XUI_CODE_TOKEN_STRING, .iStyle=XUI_CODE_TOKEN_STRING};
		NEED(OK(xuiCodeTokenBufferSetRange(xuiCodeEditGetTokenBuffer(editor), &token, 1, version, 0, bytes)) &&
			OK(proxy->surfaceClear(proxy, image, XUI_COLOR_WHITE)) && OK(xuiRender(context, image, &damage, 1)) &&
			OK(proxy->surfaceReadRGBA(proxy, image, pixels[0][0], WIDTH * 4)));
		CHECK(color_ink(gimel.fX - 11, gimel.fY, 11, gimel.fH, 255, 0, 255) > 0,
			"retained long-row paint colors the RTL glyph on the correct side of its caret");
		const int painted_calls = shape_work.calls;
		NEED(OK(xuiWidgetInvalidate(editor, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER)) &&
			OK(proxy->surfaceClear(proxy, image, XUI_COLOR_WHITE)) && OK(xuiRender(context, image, &damage, 1)));
		CHECK(shape_work.calls == painted_calls, "warm paints do not reshape visible rows");

		NEED(OK(xuiEditSetSelection(editor, GIMEL, GIMEL)) &&
			OK(xuiCodeEditSetInlineCompletion(editor, GIMEL, "M")) &&
			OK(proxy->surfaceClear(proxy, image, XUI_COLOR_WHITE)) && OK(xuiRender(context, image, &damage, 1)) &&
			OK(proxy->surfaceReadRGBA(proxy, image, pixels[0][0], WIDTH * 4)));
		CHECK(color_ink(gimel.fX, gimel.fY, 27, gimel.fH, 24, 151, 195) > 0,
			"inline completion paints at the wrapped visual caret");
		NEED(OK(xuiCodeEditClearInlineCompletion(editor)));
		xui_ime_composition_t preedit = {.iSize=sizeof(preedit), .sText="X", .iTextSize=1, .bActive=1,
			.iCursor=1, .iSelectionStart=1, .iSelectionEnd=1};
		NEED(OK(xuiInputImeCompositionEx(context, &preedit)) && OK(xuiDispatchPendingEvents(context)) &&
			OK(proxy->surfaceClear(proxy, image, XUI_COLOR_WHITE)) && OK(xuiRender(context, image, &damage, 1)) &&
			OK(proxy->surfaceReadRGBA(proxy, image, pixels[0][0], WIDTH * 4)));
		CHECK(color_ink(gimel.fX, gimel.fY, 24, gimel.fH, 37, 99, 235) > 0,
			"synthetic IME preedit paints at the wrapped visual caret");
		preedit = (xui_ime_composition_t){.iSize=sizeof(preedit), .sText=""};
		NEED(OK(xuiInputImeCompositionEx(context, &preedit)) && OK(xuiDispatchPendingEvents(context)));
		xui_rect_t restored;
		NEED(OK(xuiCodeEditGetOffsetRect(editor, GIMEL, &restored)));
		CHECK(restored.fX == gimel.fX && restored.fY == gimel.fY &&
			xuiCodeDocumentGetVersion(document) == version && !strcmp(xuiCodeEditGetText(editor), source),
			"inline and IME overlays leave the paragraph and caret geometry intact");

		/* Walk more distinct rows than the retained cache can hold, without
		 * scrolling or shaping any of the rows between the sampled offsets. */
		memset(&shape_work, 0, sizeof(shape_work));
		enum { SAMPLED_ROWS = 160 };
		for (int j = 1; j <= SAMPLED_ROWS; ++j)
			NEED(OK(xuiCodeEditGetOffsetRect(editor, j * 64, &restored)));
		const int visited_bytes = shape_work.retained_bytes;
		NEED(OK(xuiCodeEditGetOffsetRect(editor, GIMEL, &restored)));
		printf("  Row cache walk: retained bytes=%d revisit bytes=%d\n",
			visited_bytes, shape_work.retained_bytes - visited_bytes);
		CHECK(visited_bytes >= SAMPLED_ROWS && visited_bytes <= SAMPLED_ROWS * 32 &&
			shape_work.retained_bytes > visited_bytes && shape_work.retained_bytes <= visited_bytes + 32,
			"scattered requests shape only sampled rows and evict the old row");
		CHECK(restored.fX == gimel.fX && restored.fY == gimel.fY,
			"rebuilding an evicted row retains its original visual geometry");
		NEED(OK(xuiWidgetSetRect(editor, (xui_rect_t){23, 19, 260, 140})) && OK(xuiLayout(context)) &&
			OK(xuiCodeEditGetOffsetRect(editor, GIMEL, &restored)));
		CHECK(restored.fY == first.fY, "reflow discards the old continuation row");
		NEED(OK(xuiWidgetSetRect(editor, (xui_rect_t){23, 19, 176, 140})) && OK(xuiLayout(context)) &&
			OK(xuiCodeEditGetOffsetRect(editor, GIMEL, &restored)));
		CHECK(restored.fX == gimel.fX && restored.fY == gimel.fY, "narrowing rebuilds the bidi row at the new width");
	}

	/* The same far-away row starts with Hebrew in both documents, so resolving
	 * it in isolation would place the Latin run on the same side in both. */
	static const char tail[] = " " HEBREW " - CD";
	const int tail_start = 4 * BOUND - (int)(sizeof(tail) - 1);
	NEED(OK(xuiWidgetSetRect(editor, (xui_rect_t){23, 19, 260, 140})));
	memcpy(source + tail_start, tail, sizeof(tail));
	for (int ltr = 0; ltr <= 1; ++ltr) {
		source[0] = ltr ? 'A' : '\t';
		xui_rect_t hebrew, latin;
		NEED(OK(xuiCodeEditSetText(editor, source)) && OK(xuiLayout(context)) &&
			OK(xuiCodeEditGetOffsetRect(editor, tail_start + 3, &hebrew)) &&
			OK(xuiCodeEditGetOffsetRect(editor, 4 * BOUND - 2, &latin)));
		printf("  Distant continuation %s: Hebrew=(%d,%d) Latin=(%d,%d)\n",
			ltr ? "LTR paragraph" : "RTL paragraph", hebrew.fX, hebrew.fY, latin.fX, latin.fY);
		CHECK(hebrew.fY == latin.fY && (hebrew.fX < latin.fX) == ltr,
			"a distant mixed continuation inherits its physical paragraph direction");
	}
	++ran;
done:
	free(source);
}

static void wrapped_uia(xui_context context, HWND window, xui_widget editor)
{
	static const char source[] = "Z\nWWWWW AB " HEBREW "CD\nZ\nZ\nZ\nZ\nZ\nZ\nZ\nZ\nZ\nZ\nZ\nZ";
	enum { first_row = 2, soft = 8, split = 11, rtl_end = 17 };
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *edit = NULL;
	IUIAutomationCondition* condition = NULL;
	IUIAutomationTextPattern* pattern = NULL;
	IUIAutomationTextRange *point = NULL, *clone = NULL, *retained = NULL;
	VARIANT name = {.vt = VT_BSTR};
	POINT origin = {0};
	xui_rect_t head, prefix, rtl, end, next;
	const xui_rect_t world = xuiWidgetGetWorldRect(editor);
	bool initialized = SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	NEED(initialized && ClientToScreen(window, &origin));
	NEED(OK(xuiWidgetSetAccessibleName(editor, "Wrapped CodeEdit affinity")) &&
		OK(xuiCodeEditSetText(editor, source)) && OK(xuiLayout(context)) &&
		OK(xuiCodeEditSetScroll(editor, 0, 0)) &&
		OK(xuiInternalNativeAccessibilityBind(context, window, viewport)));
	name.bstrVal = SysAllocString(L"Wrapped CodeEdit affinity");
	NEED(name.bstrVal &&
		SUCCEEDED(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client)) &&
		SUCCEEDED(IUIAutomation_ElementFromHandle(client, window, &host)) && host &&
		SUCCEEDED(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, name, &condition)) && condition &&
		SUCCEEDED(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, condition, &edit)) && edit &&
		SUCCEEDED(IUIAutomationElement_GetCurrentPattern(edit, UIA_TextPatternId, (IUnknown**)&pattern)) && pattern);
	NEED(OK(xuiCodeEditGetOffsetRect(editor, first_row, &head)) &&
		OK(xuiCodeEditGetOffsetRect(editor, soft, &prefix)) &&
		OK(xuiCodeEditGetOffsetRect(editor, split, &rtl)) &&
		OK(xuiCodeEditGetOffsetRect(editor, rtl_end, &end)) &&
		OK(xuiCodeEditGetOffsetRect(editor, rtl_end - 2, &next)));
	NEED(prefix.fY == head.fY + head.fH && rtl.fY == prefix.fY && end.fY == prefix.fY &&
		next.fY == prefix.fY && next.fX + 3 < rtl.fX && end.fX == rtl.fX);
	xui_code_edit_text_hit_t gimel = {.iSize = sizeof(gimel)};
	NEED(OK(xuiCodeEditHitTestText(editor, next.fX - 1, rtl.fY + rtl.fH / 2, &gimel)) &&
		gimel.iClusterStart == rtl_end - 2 && gimel.iClusterEnd == rtl_end);
	const struct { int x, y, byte, edge; const char* label; } probes[] = {
		{gimel.tCharacterRect.fX + 1, rtl.fY, rtl_end, gimel.tCharacterRect.fX, "bidi trailing"},
		{end.fX + 2, rtl.fY, rtl_end, end.fX, "bidi leading"},
		{world.fX + world.fW - 14, head.fY, soft, 0, "upstream soft wrap"},
		{prefix.fX + 2, prefix.fY, soft, prefix.fX, "downstream soft wrap"}
	};
	for (size_t i = 0; i < sizeof(probes) / sizeof(*probes); ++i) {
		const int x = probes[i].x;
		const int y = probes[i].y + (int)head.fH / 2, byte = probes[i].byte;
		POINT at = {origin.x + x, origin.y + y};
		NEED(SUCCEEDED(IUIAutomationTextPattern_RangeFromPoint(pattern, at, &point)) && point &&
			SUCCEEDED(IUIAutomationTextRange_Clone(point, &clone)) && clone);
		BOOL same = FALSE;
		CHECK(SUCCEEDED(IUIAutomationTextRange_Compare(point, clone, &same)) && same,
			"UIA Clone retains both endpoints");
		/* A separated click on the first line resets the native multi-click sequence. */
		NEED(click(context, window, prefix.fX + 2, world.fY + 12) && click(context, window, x, y));
		const xui_rect_t physical = xuiEditGetCaretRect(editor);
		const int physical_x = physical.fX + world.fX;
		CHECK((!probes[i].edge || abs(physical_x - probes[i].edge) <= 1) &&
			physical.fY + world.fY == probes[i].y, probes[i].label);
		expect_caret(editor, byte, byte, physical_x, probes[i].y, "physical hit lands on the expected byte");
		for (int copy = 0; copy <= 1; ++copy) {
			if (copy) {
				/* Change only the visual affinity at the same logical byte. */
				NEED(click(context, window, prefix.fX + 2, world.fY + 12) &&
					click(context, window, probes[i ^ 1].x, probes[i ^ 1].y + (int)head.fH / 2));
				const xui_rect_t opposite = xuiEditGetCaretRect(editor);
				expect_caret(editor, byte, byte, opposite.fX + world.fX, probes[i ^ 1].y,
					"opposite point uses the same byte");
				CHECK(opposite.fX != physical.fX || opposite.fY != physical.fY,
					"opposite point has a distinct visual caret");
			} else {
				NEED(OK(xuiEditSetSelection(editor, 0, 0)));
			}
			NEED(SUCCEEDED(IUIAutomationTextRange_Select(copy ? clone : point)));
			const xui_rect_t selected = xuiEditGetCaretRect(editor);
			printf("  UIA %s %s: byte=%d pointer=(%d,%d) selected=(%d,%d)\n",
				probes[i].label, copy ? "clone" : "point", byte, physical_x, probes[i].y,
				(int)(selected.fX + world.fX), (int)(selected.fY + world.fY));
			expect_caret(editor, byte, byte, physical_x, probes[i].y, "UIA Select restores the physical caret");
		}
		float scroll = 0;
		NEED(OK(xuiCodeEditSetScroll(editor, 0, 0)) &&
			SUCCEEDED(IUIAutomationTextRange_ScrollIntoView(clone, TRUE)) &&
			OK(xuiCodeEditGetScroll(editor, NULL, &scroll)));
		printf("  UIA %s scroll Y=%.1f expected %d\n", probes[i].label, scroll, probes[i].y - world.fY);
		CHECK(fabsf(scroll - (probes[i].y - world.fY)) <= 1, "UIA ScrollIntoView aligns the hit row, not its neighbor");
		NEED(OK(xuiCodeEditSetScroll(editor, 0, 0)));
		if (i == 0) { retained = clone; clone = NULL; }
		if (clone) { IUIAutomationTextRange_Release(clone); clone = NULL; }
		IUIAutomationTextRange_Release(point); point = NULL;
	}

	/* Narrow until the former interior bidi stop becomes a soft break. Its
	 * retained bidi edge did not also request the previous wrap row. */
	int width;
	for (width = 175; width >= 80; --width) {
		NEED(OK(xuiWidgetSetRect(editor, (xui_rect_t){23, 19, width, 140})) && OK(xuiLayout(context)) &&
			OK(xuiCodeEditGetOffsetRect(editor, rtl_end - 2, &next)) &&
			OK(xuiCodeEditGetOffsetRect(editor, rtl_end, &end)));
		if (next.fY < end.fY) break;
	}
	NEED(width >= 80 && OK(xuiEditSetSelection(editor, 0, 0)));
	const int expected_scroll = end.fY - world.fY;
	float scroll = 0;
	NEED(SUCCEEDED(IUIAutomationTextRange_ScrollIntoView(retained, TRUE)) &&
		OK(xuiCodeEditGetScroll(editor, NULL, &scroll)));
	printf("  UIA reflow width=%d: retained bidi scroll Y=%.1f expected %d\n", width, scroll, expected_scroll);
	CHECK(fabsf(scroll - expected_scroll) <= 1, "retained bidi ScrollIntoView aligns the downstream row after reflow");
	NEED(OK(xuiCodeEditSetScroll(editor, 0, 0)) && SUCCEEDED(IUIAutomationTextRange_Select(retained)) &&
		OK(xuiCodeEditGetOffsetRect(editor, rtl_end, &end)) && OK(xuiCodeEditGetScroll(editor, NULL, &scroll)));
	printf("  UIA reflow Select: implicit scroll Y=%.1f downstream caret=(%d,%d)\n", scroll, end.fX, end.fY);
	CHECK(scroll > 0 && end.fY + end.fH <= world.fY + world.fH, "implicit Select scroll reveals the downstream row");
	expect_caret(editor, rtl_end, rtl_end, end.fX, end.fY,
		"retained bidi affinity does not become upstream soft-wrap affinity after reflow");
	++ran;
done:
	if (retained) IUIAutomationTextRange_Release(retained);
	if (clone) IUIAutomationTextRange_Release(clone);
	if (point) IUIAutomationTextRange_Release(point);
	if (pattern) IUIAutomationTextPattern_Release(pattern);
	if (edit) IUIAutomationElement_Release(edit);
	if (condition) IUIAutomationCondition_Release(condition);
	if (host) IUIAutomationElement_Release(host);
	if (client) IUIAutomation_Release(client);
	VariantClear(&name);
	if (initialized) CoUninitialize();
}

static int frame(void* user)
{
	const int mode = *(const int*)user, tab = mode == TEST_TAB;
	char source[48];
	snprintf(source, sizeof(source), "%s%s", tab ? "\t" : "", line);
	const int gimel = 7 + tab, end = 9 + tab, split = 3 + tab;
	xui_context context = NULL;
	xui_surface image = NULL;
	xui_font font = NULL;
	xui_widget root, clipper, editor;
	xui_proxy_t proxy = xuiProxyXge();
	if (mode == TEST_WRAP_BOUNDS || mode == TEST_VIRTUAL_LONG || mode == TEST_REFLOW_LONG) {
		native_shape = proxy.textShape;
		proxy.textShape = count_shape;
	}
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
		 .tValue={.iSize=sizeof(xui_style_value_t),.iType=XUI_STYLE_VALUE_COLOR,.iColor=XUI_COLOR_RGBA(0,248,255,255)}},
		{.iSize=sizeof(*style), .sName="codeedit.line_number.color",
		 .tValue={.iSize=sizeof(xui_style_value_t),.iType=XUI_STYLE_VALUE_COLOR,.iColor=XUI_COLOR_RGBA(0,192,0,255)}},
		{.iSize=sizeof(*style), .sName="codeedit.line_number.active_color",
		 .tValue={.iSize=sizeof(xui_style_value_t),.iType=XUI_STYLE_VALUE_COLOR,.iColor=XUI_COLOR_RGBA(0,192,0,255)}},
		{.iSize=sizeof(*style), .sName="codeedit.inline_completion.color",
		 .tValue={.iSize=sizeof(xui_style_value_t),.iType=XUI_STYLE_VALUE_COLOR,.iColor=XUI_COLOR_RGBA(24,151,195,255)}},
		{.iSize=sizeof(*style), .sName="codeedit.syntax.keyword.color",
		 .tValue={.iSize=sizeof(xui_style_value_t),.iType=XUI_STYLE_VALUE_COLOR,.iColor=XUI_COLOR_RGBA(37,99,235,255)}},
		{.iSize=sizeof(*style), .sName="codeedit.syntax.comment.color",
		 .tValue={.iSize=sizeof(xui_style_value_t),.iType=XUI_STYLE_VALUE_COLOR,.iColor=XUI_COLOR_RGBA(24,151,195,255)}},
		{.iSize=sizeof(*style), .sName="codeedit.caret.color",
		 .tValue={.iSize=sizeof(xui_style_value_t),.iType=XUI_STYLE_VALUE_COLOR,.iColor=0}}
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
		OK(xuiStyleSetDefault(context, style,
			(mode == TEST_VIRTUAL || mode == TEST_VIRTUAL_LONG || mode == TEST_VIRTUAL_TABS ||
			 mode == TEST_REFLOW || mode == TEST_REFLOW_LONG) ? sizeof(style) / sizeof(*style) :
			(mode == TEST_WRAP || mode == TEST_WRAP_BOUNDS) ? 5 : 2)) &&
		OK(xuiLayout(context)));
	if (mode == TEST_VIRTUAL) {
		for (int wrap = 0; wrap <= 3; ++wrap) {
			mixed_virtual_case(context, editor, &proxy, image, wrap, 0, 0, 0);
			mixed_virtual_case(context, editor, &proxy, image, wrap, 1, 0, 0);
			mixed_virtual_case(context, editor, &proxy, image, wrap, 1, 1, 0);
		}
		goto done;
	}
	if (mode == TEST_VIRTUAL_TABS) {
		NEED(OK(xuiCodeEditSetTabColumns(editor, 2)));
		for (int tab = 5; tab <= 6; ++tab) {
			mixed_virtual_case(context, editor, &proxy, image, tab, 0, 0, 0);
			mixed_virtual_case(context, editor, &proxy, image, tab, 1, 0, 0);
			mixed_virtual_case(context, editor, &proxy, image, tab, 1, 1, 0);
		}
		goto done;
	}
	if (mode == TEST_REFLOW || mode == TEST_REFLOW_LONG) {
		NEED(OK(xuiWidgetSetRect(editor, (xui_rect_t){23, 19, 198, 140})) &&
			OK(xuiCodeEditSetDefaultMargins(editor, 1, 0, 0, 0)));
		if (mode == TEST_REFLOW_LONG) {
			for (int bytes = 16384; bytes <= 65536; bytes *= 4) {
				reflow_virtual_case(context, editor, &proxy, image, 0, false, false, bytes, 0);
				reflow_virtual_case(context, editor, &proxy, image, 1, false, true, bytes, 0);
				reflow_virtual_case(context, editor, &proxy, image, 1, false, true, bytes, bytes - 128);
				reflow_virtual_case(context, editor, &proxy, image, 1, true, false, bytes + 64, bytes - 128);
			}
			goto done;
		}
		reflow_virtual_case(context, editor, &proxy, image, 0, false, false, 0, 0);
		reflow_virtual_case(context, editor, &proxy, image, 1, false, false, 0, 0);
		reflow_virtual_case(context, editor, &proxy, image, 1, true, false, 0, 0);
		reflow_virtual_case(context, editor, &proxy, image, 1, false, true, 0, 0);
		reflow_candidate_scroll(context, editor);
		goto done;
	}
	if (mode == TEST_VIRTUAL_LONG) {
		for (int bytes = 16384; bytes <= 65536; bytes *= 4) {
			mixed_virtual_case(context, editor, &proxy, image, 1, 0, 0, bytes);
			mixed_virtual_case(context, editor, &proxy, image, 3, 1, 0, bytes);
			mixed_virtual_case(context, editor, &proxy, image, 3, 1, 1, bytes);
			mixed_virtual_case(context, editor, &proxy, image, 4, 1, 1, bytes);
		}
		goto done;
	}
	if (mode == TEST_WRAP || mode == TEST_UIA_WRAP || mode == TEST_WRAP_BOUNDS) {
		NEED(OK(xuiWidgetSetRect(editor, (xui_rect_t){23, 19, 176, 140})) &&
			OK(xuiCodeEditSetDefaultMargins(editor, 1, 0, 0, 0)) && OK(xuiCodeEditSetWordWrap(editor, 1)));
		if (mode == TEST_WRAP_BOUNDS) {
			wrapped_bounds(context, window, editor, &proxy, image);
			goto done;
		}
		if (mode == TEST_UIA_WRAP) {
			wrapped_uia(context, window, editor);
			goto done;
		}
		wrapped_case(context, window, editor, &proxy, image, font, WRAP_LATIN_FIRST);
		wrapped_case(context, window, editor, &proxy, image, font, WRAP_HEBREW_IN_LTR);
		wrapped_case(context, window, editor, &proxy, image, font, WRAP_HEBREW_IN_RTL);
		wrapped_case(context, window, editor, &proxy, image, font, WRAP_HEBREW_AFTER_RTL_TAB);
		wrapped_case(context, window, editor, &proxy, image, font, WRAP_HEBREW_THEN_TAB);
		wrapped_tab(context, window, editor);
		goto done;
	}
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
	int mode = TEST_UNWRAPPED;
	if (argc > 2) return 2;
	if (argc == 2) {
		if (!strcmp(argv[1], "--tab")) mode = TEST_TAB;
		else if (!strcmp(argv[1], "--wrap")) mode = TEST_WRAP;
		else if (!strcmp(argv[1], "--uia-wrap")) mode = TEST_UIA_WRAP;
		else if (!strcmp(argv[1], "--wrap-bounds")) mode = TEST_WRAP_BOUNDS;
		else if (!strcmp(argv[1], "--virtual")) mode = TEST_VIRTUAL;
		else if (!strcmp(argv[1], "--virtual-long")) mode = TEST_VIRTUAL_LONG;
		else if (!strcmp(argv[1], "--virtual-tabs")) mode = TEST_VIRTUAL_TABS;
		else if (!strcmp(argv[1], "--virtual-reflow")) mode = TEST_REFLOW;
		else if (!strcmp(argv[1], "--reflow-long")) mode = TEST_REFLOW_LONG;
		else if (!strcmp(argv[1], "--reflow-kerning")) return reflow_kerning();
		else return 2;
	}
	setvbuf(stdout, NULL, _IONBF, 0);
	char name[64];
	snprintf(name, sizeof(name), "XUI-CodeEdit-Bidi-%lu", GetCurrentProcessId());
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) return 2;
	const xge_desc_t desc = {.iWidth=WIDTH, .iHeight=HEIGHT, .iFlags=XGE_INIT_OFFSCREEN,
		.iRunMode=XGE_RUN_GAME_LOOP, .sTitle="CodeEdit bidi"};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, &mode);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("CodeEdit bidi: %d checks, %d failures, ran=%d, XGE=%d\n", checks, failures, ran, status);
	return status != XGE_OK || ran != (mode == TEST_VIRTUAL ? 12 : (mode == TEST_VIRTUAL_LONG || mode == TEST_REFLOW_LONG) ? 8 : mode == TEST_REFLOW ? 5 :
		(mode == TEST_WRAP || mode == TEST_VIRTUAL_TABS) ? 6 : 1) ? 2 : failures != 0;
}
