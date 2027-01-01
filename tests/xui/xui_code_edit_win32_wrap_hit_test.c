#include "xge.h"
#include "xui.h"
#include "xui_test_recorder.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

enum { WIDTH = 320, HEIGHT = 230, WRAP_OFFSET = 3 };

typedef struct fixture_t {
	HWND window;
	xui_context context;
	xui_widget editor;
	xui_font font;
	xui_test_recorder_t proxy;
} fixture_t;

static int checks, failures, setup_failures, ran;
static xui_draw_text_proc original_draw_text;
static xui_rect_t ghost_rows[3];
static int ghost_draws[3];
static const char* const ghost_fragments[] = {"ghostHead", "ghost\xd7\x90\xd7\x91", "ghostTail"};

#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr) do { ++checks; if (!(expr)) { ++failures; \
	fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); } } while (0)
#define REQUIRE(expr) do { if (!(expr)) { ++setup_failures; \
	fprintf(stderr, "SETUP line %d: %s\n", __LINE__, #expr); goto cleanup; } } while (0)

static int mouse(const fixture_t* f, UINT msg, WPARAM buttons, POINT point)
{
	SendMessageW(f->window, msg, buttons, MAKELPARAM(point.x, point.y));
	return OK(xuiPumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(f->context));
}

static int key(const fixture_t* f, UINT vk)
{
	UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
	SendMessageW(f->window, WM_KEYDOWN, vk, (LPARAM)(0x01000001u | (scan << 16)));
	int ok = OK(xuiPumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(f->context));
	SendMessageW(f->window, WM_KEYUP, vk, (LPARAM)(0xc1000001u | (scan << 16)));
	return OK(xuiPumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(f->context)) && ok;
}

static int draw_text(xui_test_hooks proxy, xui_draw_context draw, const xui_text_item_t* item,
	xui_rect_t rect, uint32_t color, uint32_t flags)
{
	if (color == XUI_COLOR_RGBA(100, 116, 139, 170)) {
		size_t length = item->iTextSize < 0 ? strlen(item->sText) : (size_t)item->iTextSize;
		for (int i = 0; i < 3; ++i) {
			if (length == strlen(ghost_fragments[i]) && !memcmp(item->sText, ghost_fragments[i], length)) {
				ghost_rows[i] = rect;
				++ghost_draws[i];
			}
		}
	}
	return original_draw_text(proxy, draw, item, rect, color, flags);
}

static void selection(const fixture_t* f, const char* label, int anchor, int caret)
{
	xui_code_selection_t state = {0};
	CHECK(OK(xuiCodeSelectionGetState(xuiCodeEditGetSelection(f->editor), &state)));
	printf("%s: anchor=%d caret=%d (expected %d,%d)\n", label,
		state.iAnchorOffset, state.iCaretOffset, anchor, caret);
	CHECK(state.iAnchorOffset == anchor && state.iCaretOffset == caret);
}

static void caret_at(const fixture_t* f, const char* label, int x, int y)
{
	xui_rect_t caret = xuiEditGetCaretRect(f->editor);
	xui_rect_t world = xuiWidgetGetWorldRect(f->editor);
	caret.fX += world.fX;
	caret.fY += world.fY;
	printf("%s: caret=(%d,%d) expected=(%d,%d)\n", label, caret.fX, caret.fY, x, y);
	CHECK(caret.fX == x && caret.fY == y);
}

static xui_code_edit_text_hit_t hit(const fixture_t* f, const char* label, POINT point)
{
	xui_code_edit_text_hit_t result = {.iSize = sizeof(result)};
	CHECK(OK(xuiCodeEditHitTestText(f->editor, (float)point.x, (float)point.y, &result)));
	printf("%s: byte=%d cluster=[%d,%d) trailing=%d inside=%d row=%d char=(%d,%d,%d,%d)\n",
		label, result.iByteOffset, result.iClusterStart, result.iClusterEnd,
		result.bTrailing, result.bInsideText, result.iVisualLine,
		result.tCharacterRect.fX, result.tCharacterRect.fY,
		result.tCharacterRect.fW, result.tCharacterRect.fH);
	return result;
}

static void run_scrolled_wrap_boundary(const fixture_t* f)
{
	static const float offsets[] = {1.0f, 1.75f, 1.5f, 1.25f};
	static const char source[] = "ab-cdefghijklmnopqrstuvwxyz0123456789\nsecond logical line";
	xui_rect_t last, next, glyph;
	float scroll_y;
	REQUIRE(OK(xuiCodeEditSetText(f->editor, source)) &&
		OK(xuiWidgetSetRect(f->editor, (xui_rect_t){28, 19, 152, 70})) &&
		OK(xuiLayout(f->context)));
	uint32_t version = xuiCodeDocumentGetVersion(xuiCodeEditGetDocument(f->editor));

	for (size_t i = 0; i < sizeof(offsets) / sizeof(offsets[0]); ++i) {
		REQUIRE(OK(xuiCodeEditSetScroll(f->editor, 0, offsets[i])) &&
			OK(xuiCodeEditGetScroll(f->editor, NULL, &scroll_y)) && scroll_y == offsets[i] &&
			OK(xuiCodeEditGetOffsetRect(f->editor, WRAP_OFFSET - 1, &last)) &&
			OK(xuiCodeEditGetOffsetRect(f->editor, WRAP_OFFSET, &next)) &&
			OK(xuiCodeEditGetOffsetRect(f->editor, WRAP_OFFSET + 1, &glyph)) &&
			last.fY + last.fH == next.fY && next.fY == glyph.fY &&
			glyph.fX - next.fX >= 4);
		printf("scrolled wrap boundary: scrollY=%.2f next row=(%d,%d)\n",
			scroll_y, next.fX, next.fY);
		POINT first = {next.fX + 1, next.fY};
		POINT previous = {first.x, first.y - 1};
		xui_code_edit_text_hit_t a = hit(f, "last pixel of prior row", previous);
		CHECK(a.iByteOffset == 0 && a.iVisualLine == 0 && a.bInsideText &&
			a.tLineRect.fY + a.tLineRect.fH == first.y);
		a = hit(f, "first pixel of continuation", first);
		CHECK(a.iByteOffset == WRAP_OFFSET && a.iVisualLine == 1 && a.bInsideText &&
			a.iClusterStart == WRAP_OFFSET && a.iClusterEnd == WRAP_OFFSET + 1 &&
			a.tCharacterRect.fY == first.y);
		if (offsets[i] == 1.75f) {
			REQUIRE(mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, first) &&
				mouse(f, WM_LBUTTONUP, 0, first));
			selection(f, "native click on first pixel of continuation", WRAP_OFFSET, WRAP_OFFSET);
			caret_at(f, "native click caret follows continuation", next.fX, next.fY);
			CHECK(OK(xuiCodeEditGetScroll(f->editor, NULL, &scroll_y)) && scroll_y == offsets[i]);
			REQUIRE(OK(xuiRenderPrepare(f->context)));
			xui_surface cache = xuiWidgetGetCacheSurface(f->editor, xuiWidgetGetStateId(f->editor));
			xui_rect_t caret = xuiTestSurfaceGetLastRectFillColorRect(cache, XUI_COLOR_RGBA(15, 23, 42, 255));
			xui_rect_t world = xuiWidgetGetWorldRect(f->editor);
			caret.fX += world.fX;
			caret.fY += world.fY;
			printf("painted caret after click: (%d,%d,%d,%d)\n", caret.fX, caret.fY, caret.fW, caret.fH);
			CHECK(cache && caret.fW == 1 && caret.fH > 0 && caret.fX == next.fX &&
				caret.fY >= next.fY && caret.fY + caret.fH <= next.fY + next.fH);
		}
	}
	CHECK(xuiCodeDocumentGetVersion(xuiCodeEditGetDocument(f->editor)) == version &&
		!strcmp(xuiCodeEditGetText(f->editor), source));

cleanup:
	return;
}

static void run_completion(const fixture_t* f)
{
	static const char source[] = "ab-cdefghijklmnopqrstuvwxyz0123456789\nsecond logical line\nthird logical line";
	static const char completion[] = "ghostHead\r\nghost\xd7\x90\xd7\x91\nghostTail";
	enum { anchor = 1 };
	const int first_line_end = (int)(strchr(source, '\n') - source);
	xui_rect_t caret, continuation, end, next, shifted;
	xui_rect_t world = xuiWidgetGetWorldRect(f->editor);
	uint32_t version;
	REQUIRE(OK(xuiWidgetSetRect(f->editor, (xui_rect_t){28, 19, 152, 195})) &&
		OK(xuiCodeEditSetText(f->editor, source)) && OK(xuiLayout(f->context)) &&
		OK(xuiSetFocusWidget(f->context, f->editor)) &&
		OK(xuiEditSetSelection(f->editor, anchor, anchor)) &&
		OK(xuiCodeEditSetScroll(f->editor, 0, 0)) &&
		OK(xuiCodeEditGetOffsetRect(f->editor, anchor, &caret)) &&
		OK(xuiCodeEditGetOffsetRect(f->editor, WRAP_OFFSET, &continuation)) &&
		OK(xuiCodeEditGetOffsetRect(f->editor, first_line_end, &end)) &&
		OK(xuiCodeEditGetOffsetRect(f->editor, first_line_end + 1, &next)));
	const int height = continuation.fY - caret.fY;
	REQUIRE(height > 0 && end.fY > continuation.fY && next.fY == end.fY + height);
	version = xuiCodeDocumentGetVersion(xuiCodeEditGetDocument(f->editor));

	REQUIRE(OK(xuiCodeEditSetInlineCompletion(f->editor, anchor, completion)) &&
		OK(xuiCodeEditGetOffsetRect(f->editor, first_line_end + 1, &shifted)) &&
		OK(xuiRenderPrepare(f->context)));
	printf("ghost paint local y=%d,%d,%d draws=%d,%d,%d; caret y=%d, final wrap y=%d, next logical y=%d -> %d\n",
		ghost_rows[0].fY, ghost_rows[1].fY, ghost_rows[2].fY,
		ghost_draws[0], ghost_draws[1], ghost_draws[2], caret.fY - world.fY,
		end.fY - world.fY, next.fY - world.fY, shifted.fY - world.fY);
	CHECK(ghost_draws[0] == 1 && ghost_draws[1] == 1 && ghost_draws[2] == 1);
	const int text_inset = (int)ghost_rows[0].fY - ((int)caret.fY - world.fY);
	CHECK(ghost_rows[0].fX == caret.fX - world.fX && text_inset >= 0 && text_inset < height);
	CHECK(ghost_rows[1].fY == end.fY - world.fY + height + text_inset &&
		ghost_rows[2].fY == end.fY - world.fY + 2 * height + text_inset);
	CHECK(shifted.fY == next.fY + 2 * height);
	xui_code_edit_text_hit_t target = hit(f, "logical line following completion",
		(POINT){shifted.fX + 1, shifted.fY + height / 2});
	CHECK(target.iByteOffset == first_line_end + 1 && target.bInsideText);
	CHECK(xuiCodeDocumentGetVersion(xuiCodeEditGetDocument(f->editor)) == version &&
		!strcmp(xuiCodeEditGetText(f->editor), source));

	REQUIRE(OK(xuiWidgetSetRect(f->editor, (xui_rect_t){28, 19, 152, 38})) &&
		OK(xuiLayout(f->context)) && OK(xuiCodeEditSetScroll(f->editor, 0, (float)(next.fY - caret.fY))));
	memset(ghost_draws, 0, sizeof(ghost_draws));
	REQUIRE(OK(xuiRenderPrepare(f->context)));
	printf("scrolled ghost draws=%d,%d,%d at y=%d,%d\n",
		ghost_draws[0], ghost_draws[1], ghost_draws[2], ghost_rows[1].fY, ghost_rows[2].fY);
	CHECK(ghost_draws[0] == 0 && ghost_draws[1] == 1 && ghost_draws[2] == 1 &&
		ghost_rows[1].fY == caret.fY - world.fY + text_inset && ghost_rows[2].fY == ghost_rows[1].fY + height);

	REQUIRE(OK(xuiWidgetSetRect(f->editor, (xui_rect_t){28, 19, 152, 195})) &&
		OK(xuiLayout(f->context)) && OK(xuiCodeEditSetScroll(f->editor, 0, 0)));
	const POINT real = {continuation.fX + 1, continuation.fY + height / 2};
	target = hit(f, "real wrap row with completion", real);
	CHECK(target.iByteOffset == WRAP_OFFSET && target.bInsideText);
	REQUIRE(mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, real) && mouse(f, WM_LBUTTONUP, 0, real));
	selection(f, "click while completing", WRAP_OFFSET, WRAP_OFFSET);
	CHECK(!xuiCodeEditHasInlineCompletion(f->editor));

	REQUIRE(OK(xuiEditSetSelection(f->editor, anchor, anchor)) &&
		OK(xuiCodeEditSetInlineCompletion(f->editor, anchor, completion)) && key(f, VK_DOWN));
	selection(f, "Down while completing", WRAP_OFFSET + 1, WRAP_OFFSET + 1);
	CHECK(!xuiCodeEditHasInlineCompletion(f->editor));
	REQUIRE(OK(xuiEditSetSelection(f->editor, anchor, anchor)) &&
		OK(xuiCodeEditSetInlineCompletion(f->editor, anchor, completion)) &&
		OK(xuiInputKeyDown(f->context, XUI_KEY_TAB, 0)) && OK(xuiDispatchPendingEvents(f->context)));
	char accepted[256];
	snprintf(accepted, sizeof(accepted), "aghostHead\nghost\xd7\x90\xd7\x91\nghostTail%s", source + anchor);
	printf("XUI Tab: active=%d actual=%zu expected=%zu\n",
		xuiCodeEditHasInlineCompletion(f->editor), strlen(xuiCodeEditGetText(f->editor)),
		strlen(accepted));
	CHECK(!xuiCodeEditHasInlineCompletion(f->editor) && !strcmp(xuiCodeEditGetText(f->editor), accepted));

cleanup:
	return;
}

static void run_fractional_gutter(const fixture_t* f)
{
	static const char source[] = "alpha beta gamma\nsecond\nthird\nfourth\nfifth\nsixth\nseventh\neighth\nninth";
	const int second = sizeof("alpha beta gamma\n") - 1;
	const int third = second + sizeof("second\n") - 1;
	const int fourth = third + sizeof("third\n") - 1;
	const int end = sizeof(source) - 1;
	const int ninth = end - (sizeof("ninth") - 1);
	const float scroll = 1.75f;
	REQUIRE(OK(xuiCodeEditSetDefaultMargins(f->editor, 1, 0, 0, 0)) &&
		OK(xuiCodeEditSetText(f->editor, source)) &&
		OK(xuiWidgetSetRect(f->editor, (xui_rect_t){28, 19, 152, 115})));
	const xui_rect_t world = xuiWidgetGetWorldRect(f->editor);
	const int x = world.fX + xuiWidgetGetContentRect(f->editor).fX + 4;
	const uint32_t version = xuiCodeDocumentGetVersion(xuiCodeEditGetDocument(f->editor));
	for (int wrap = 0; wrap <= 1; ++wrap) {
		xui_rect_t first, next, last;
		float scroll_y;
		REQUIRE(OK(xuiCodeEditSetWordWrap(f->editor, wrap)) && OK(xuiLayout(f->context)) &&
			OK(xuiCodeEditSetScroll(f->editor, 0, scroll)) &&
			OK(xuiCodeEditGetScroll(f->editor, NULL, &scroll_y)) && scroll_y == scroll &&
			OK(xuiCodeEditGetOffsetRect(f->editor, 0, &first)) &&
			OK(xuiCodeEditGetOffsetRect(f->editor, second, &next)) &&
			OK(xuiCodeEditGetOffsetRect(f->editor, third, &last)) &&
			(next.fY > first.fY + first.fH) == wrap);
		const POINT at = {x, next.fY}, before = {x, next.fY - 1};
		const POINT from = {x, last.fY + last.fH / 2};
		printf("gutter: wrap=%d scrollY=%.2f line-2 boundary=(%ld,%ld)\n", wrap, scroll_y, at.x, at.y);
		REQUIRE(mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, before) && mouse(f, WM_LBUTTONUP, 0, before));
		selection(f, "gutter click just above line 2", 0, second);
		REQUIRE(mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, at) && mouse(f, WM_LBUTTONUP, 0, at));
		selection(f, "gutter click on first pixel of line 2", second, third);
		REQUIRE(mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, from));
		selection(f, "gutter drag starts on line 3", third, fourth);
		REQUIRE(mouse(f, WM_MOUSEMOVE, MK_LBUTTON, at));
		selection(f, "gutter drag to first pixel of line 2", fourth, second);
		REQUIRE(mouse(f, WM_MOUSEMOVE, MK_LBUTTON, before) && mouse(f, WM_LBUTTONUP, 0, before));
		selection(f, "gutter drag one pixel farther into line 1", fourth, 0);
		CHECK(xuiGetPointerCapture(f->context) == NULL &&
			OK(xuiCodeEditGetScroll(f->editor, NULL, &scroll_y)) && scroll_y == scroll);
		const POINT top_blank = {x, first.fY - 1}, top_row = {x, first.fY};
		REQUIRE(mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, top_blank) && mouse(f, WM_LBUTTONUP, 0, top_blank));
		selection(f, "gutter blank pixel above first row", fourth, 0);
		REQUIRE(mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, top_row) && mouse(f, WM_LBUTTONUP, 0, top_row));
		selection(f, "gutter first pixel of first row", 0, second);
		REQUIRE(OK(xuiCodeEditSetScroll(f->editor, 0, 10000)) &&
			OK(xuiCodeEditGetScroll(f->editor, NULL, &scroll_y)) && scroll_y > 1.0f &&
			OK(xuiCodeEditSetScroll(f->editor, 0, scroll_y - .25f)) &&
			OK(xuiCodeEditGetOffsetRect(f->editor, end, &last)));
		const POINT bottom_blank = {x, last.fY + last.fH}, bottom_row = {x, bottom_blank.y - 1};
		REQUIRE(mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, bottom_blank) && mouse(f, WM_LBUTTONUP, 0, bottom_blank));
		selection(f, "gutter first blank pixel after last row", 0, second);
		REQUIRE(mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, bottom_row) && mouse(f, WM_LBUTTONUP, 0, bottom_row));
		selection(f, "gutter last pixel of last row", ninth, end);
	}
	CHECK(xuiCodeDocumentGetVersion(xuiCodeEditGetDocument(f->editor)) == version &&
		!strcmp(xuiCodeEditGetText(f->editor), source));

cleanup:
	return;
}

static void run(HWND window)
{
	fixture_t f = {.window = window};
	xui_widget root = NULL;
	xui_rect_t last_glyph, next_row, next_glyph, down_target, canonical;
	float scroll_y;
	xui_code_edit_desc_t desc = {.iSize = sizeof(desc),
		.sText = "ab-cdefghijklmnopqrstuvwxyz0123456789\nsecond logical line", .bWordWrap = 1};
	xuiTestRecorderInit(&f.proxy);
	original_draw_text = f.proxy.hooks.drawText;
	f.proxy.hooks.drawText = draw_text;
	REQUIRE(OK(xuiCreate(&f.context)) && OK(xuiTestRecord(f.context, &f.proxy.hooks)) &&
		OK(f.proxy.hooks.fontLoadFile(&f.proxy.hooks, &f.font, "test.ttf", 16.0f, 0)));
	desc.pFont = f.font;
	REQUIRE(OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) &&
		OK(xuiWidgetCreate(f.context, &root)) && OK(xuiSetRootWidget(f.context, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) &&
		OK(xuiCodeEditCreate(f.context, &f.editor, &desc)) && OK(xuiWidgetAddChild(root, f.editor)) &&
		OK(xuiWidgetSetRect(f.editor, (xui_rect_t){28, 19, 152, 150})) &&
		OK(xuiWidgetSetPadding(f.editor, (xui_thickness_t){7, 5, 9, 3})) && OK(xuiLayout(f.context)));
	REQUIRE(OK(xuiCodeEditGetOffsetRect(f.editor, WRAP_OFFSET - 1, &last_glyph)) &&
		OK(xuiCodeEditGetOffsetRect(f.editor, WRAP_OFFSET, &next_row)) &&
		OK(xuiCodeEditGetOffsetRect(f.editor, WRAP_OFFSET + 1, &next_glyph)) &&
		OK(xuiCodeEditGetOffsetRect(f.editor, WRAP_OFFSET * 2, &down_target)) &&
		last_glyph.fY + last_glyph.fH == next_row.fY && next_glyph.fY == next_row.fY &&
		down_target.fY == next_row.fY &&
		next_glyph.fX - next_row.fX >= 4);
	ran = 1;

	const int width = next_glyph.fX - next_row.fX;
	const int end_x = last_glyph.fX + width;
	REQUIRE(down_target.fX == end_x);
	const POINT trailing = {last_glyph.fX + width - 1, last_glyph.fY + last_glyph.fH / 2};
	const POINT blank = {last_glyph.fX + width * 5, trailing.y};
	const POINT next = {next_row.fX + 1, next_row.fY + next_row.fH / 2};
	const POINT drag_from = {next_glyph.fX, next.y};
	xui_code_edit_text_hit_t a = hit(&f, "trailing hyphen", trailing);
	CHECK(a.iByteOffset == WRAP_OFFSET && a.iClusterStart == WRAP_OFFSET - 1 &&
		a.iClusterEnd == WRAP_OFFSET && a.bTrailing && a.bInsideText && a.iVisualLine == 0);
	CHECK(a.tCharacterRect.fX == last_glyph.fX && a.tCharacterRect.fY == last_glyph.fY &&
		a.tCharacterRect.fW == width && a.tCharacterRect.fH == last_glyph.fH);
	a = hit(&f, "blank after hyphen", blank);
	CHECK(a.iByteOffset == WRAP_OFFSET && !a.bInsideText && a.iVisualLine == 0 &&
		a.tCharacterRect.fY == last_glyph.fY);
	a = hit(&f, "leading next row", next);
	CHECK(a.iByteOffset == WRAP_OFFSET && a.iClusterStart == WRAP_OFFSET &&
		a.iClusterEnd == WRAP_OFFSET + 1 && !a.bTrailing && a.bInsideText && a.iVisualLine == 1 &&
		a.tCharacterRect.fX == next_row.fX && a.tCharacterRect.fY == next_row.fY && a.tCharacterRect.fW == width);

	REQUIRE(mouse(&f, WM_LBUTTONDOWN, MK_LBUTTON, blank));
	selection(&f, "native blank click", WRAP_OFFSET, WRAP_OFFSET);
	caret_at(&f, "blank click stays on row end", end_x, last_glyph.fY);
	REQUIRE(mouse(&f, WM_LBUTTONUP, 0, blank));
	caret_at(&f, "released caret stays on row end", end_x, last_glyph.fY);
	CHECK(OK(xuiCodeEditGetOffsetRect(f.editor, WRAP_OFFSET, &canonical)) &&
		canonical.fX == next_row.fX && canonical.fY == next_row.fY);
	REQUIRE(OK(xuiInputKeyDown(f.context, XUI_KEY_DOWN, 0)) &&
		OK(xuiInputKeyUp(f.context, XUI_KEY_DOWN, 0)));
	selection(&f, "Down starts from the clicked row end", WRAP_OFFSET * 2, WRAP_OFFSET * 2);
	REQUIRE(mouse(&f, WM_LBUTTONDOWN, MK_LBUTTON, drag_from));
	selection(&f, "native next row click", WRAP_OFFSET + 1, WRAP_OFFSET + 1);
	REQUIRE(mouse(&f, WM_MOUSEMOVE, MK_LBUTTON, blank));
	selection(&f, "native drag to prior row blank", WRAP_OFFSET + 1, WRAP_OFFSET);
	caret_at(&f, "drag into prior row end", end_x, last_glyph.fY);
	REQUIRE(mouse(&f, WM_MOUSEMOVE, MK_LBUTTON, next));
	selection(&f, "native drag to next row start at same byte", WRAP_OFFSET + 1, WRAP_OFFSET);
	caret_at(&f, "drag back into next row start", next_row.fX, next_row.fY);
	REQUIRE(mouse(&f, WM_LBUTTONUP, 0, blank));
	selection(&f, "release keeps the same byte range", WRAP_OFFSET + 1, WRAP_OFFSET);
	caret_at(&f, "release alone restores the prior row end", end_x, last_glyph.fY);
	CHECK(xuiGetPointerCapture(f.context) == NULL);

	REQUIRE(mouse(&f, WM_LBUTTONDOWN, MK_LBUTTON, trailing) && mouse(&f, WM_LBUTTONUP, 0, trailing));
	selection(&f, "native trailing glyph click", WRAP_OFFSET, WRAP_OFFSET);
	caret_at(&f, "trailing glyph click stays on row end", end_x, last_glyph.fY);
	REQUIRE(OK(xuiEditSetSelection(f.editor, WRAP_OFFSET, WRAP_OFFSET)));
	caret_at(&f, "programmatic selection uses the default row", next_row.fX, next_row.fY);

	REQUIRE(OK(xuiWidgetSetRect(f.editor, (xui_rect_t){28, 19, 152, 27})) && OK(xuiLayout(f.context)) &&
		OK(xuiCodeEditSetScroll(f.editor, 0, 0)) &&
		OK(xuiCodeEditGetOffsetRect(f.editor, WRAP_OFFSET, &canonical)) && canonical.fY >= 19 + 27);
	REQUIRE(mouse(&f, WM_LBUTTONDOWN, MK_LBUTTON, blank) && mouse(&f, WM_LBUTTONUP, 0, blank));
	selection(&f, "native row-end click with continuation offscreen", WRAP_OFFSET, WRAP_OFFSET);
	CHECK(OK(xuiCodeEditGetScroll(f.editor, NULL, &scroll_y)));
	printf("row-end click with continuation offscreen: scrollY=%.1f (expected 0)\n", scroll_y);
	CHECK(scroll_y == 0.0f);
	run_completion(&f);
	run_scrolled_wrap_boundary(&f);
	run_fractional_gutter(&f);

cleanup:
	if (f.context) CHECK(OK(xuiDestroyChecked(f.context)));
	if (f.font) f.proxy.hooks.fontDestroy(&f.proxy.hooks, f.font);
}

static int frame(void* user)
{
	(void)user;
	HWND window = (HWND)xgePlatformNativeHandle();
	if (window && IsWindow(window)) {
		ShowWindow(window, SW_HIDE);
		run(window);
	}
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	char name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	snprintf(name, sizeof(name), "XUI-CodeEdit-WrapHit-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	const xge_desc_t desc = {.iWidth = WIDTH, .iHeight = HEIGHT, .iFlags = XGE_INIT_OFFSCREEN,
		.iRunMode = XGE_RUN_GAME_LOOP, .sTitle = "CodeEdit wrap hit test"};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("CodeEdit Win32 wrap hit: checks=%d failures=%d setup_failures=%d ran=%d status=%d\n",
		checks, failures, setup_failures, ran, status);
	return status != XGE_OK || !ran || setup_failures ? 2 : failures != 0;
}
