#include "xge.h"
#include "xui.h"
#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "xui_internal.h"
#ifdef __GNUC__
#pragma GCC diagnostic pop
#endif
#include "xui_accessibility_text_internal.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { WIDTH = 400, HEIGHT = 240, LINE_BYTES = 6 };
static const char rows[] =
	"row00\nrow01\nrow02\nrow03\nrow04\nrow05\nrow06\nrow07\nrow08\nrow09\nrow10\nrow11";
static const char wrapped[] =
	"first first first first first first first first first first first first first first  \r\nnext\nlast";

typedef struct {
	HWND host;
	xui_context context;
	xui_widget edit;
	int native;
} fixture;

typedef struct {
	int start, end;
	float x, y;
} selection;

static int checks, failures, setup_failed;

#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr, label) do { ++checks; if (!(expr)) { ++failures; \
	fprintf(stderr, "FAIL [%s]: %s\n", mode, label); \
} else { printf("PASS [%s]: %s\n", mode, label); } } while (0)
#define REQUIRE(expr) do { if (!(expr)) { setup_failed = 1; \
	fprintf(stderr, "TextEdit [%s] setup/dispatch:%d: %s\n", mode, __LINE__, #expr); goto cleanup; \
} } while (0)

static int pump(const fixture* f)
{
	return (!f->native || OK(xuiProxyXgePumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT}))) &&
		OK(xuiDispatchPendingEvents(f->context));
}

static int mouse(const fixture* f, UINT message, int x, int y)
{
	if (f->native) {
		SendMessageW(f->host, message, message == WM_LBUTTONUP ? 0 : MK_LBUTTON, MAKELPARAM(x, y));
	} else {
		int status;
		if (message == WM_LBUTTONDOWN)
			status = xuiInputPointerDown(f->context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
		else if (message == WM_MOUSEMOVE)
			status = xuiInputPointerMove(f->context, x, y, XUI_POINTER_BUTTON_LEFT);
		else
			status = xuiInputPointerUp(f->context, x, y, XUI_POINTER_BUTTON_LEFT, 0);
		if (!OK(status)) return 0;
	}
	return pump(f);
}

static int begin(const fixture* f, int x, int y)
{
	return mouse(f, WM_LBUTTONDOWN, x, y) && xuiGetPointerCapture(f->context) == f->edit &&
		(!f->native || GetCapture() == f->host) && xuiGetFocusWidget(f->context) == f->edit;
}

static int end(const fixture* f, int x, int y)
{
	return mouse(f, WM_LBUTTONUP, x, y) && xuiGetPointerCapture(f->context) == NULL &&
		(!f->native || GetCapture() == NULL);
}

static int sample(const fixture* f, selection* s)
{
	return OK(xuiTextEditGetSelection(f->edit, &s->start, &s->end)) &&
		OK(xuiTextEditGetScroll(f->edit, &s->x, &s->y));
}

static int bounds(const fixture* f, int start, int end_pos)
{
	selection s;
	if (!sample(f, &s)) return 0;
	if (s.start == start && s.end == end_pos) return 1;
	fprintf(stderr, "  selection=[%d,%d], expected=[%d,%d]\n", s.start, s.end, start, end_pos);
	return 0;
}

static int same(selection a, selection b)
{
	if (a.start == b.start && a.end == b.end && a.x == b.x && a.y == b.y) return 1;
	fprintf(stderr, "  selection=[%d,%d] scroll=(%.1f,%.1f), expected=[%d,%d] scroll=(%.1f,%.1f)\n",
		a.start, a.end, a.x, a.y, b.start, b.end, b.x, b.y);
	return 0;
}

static int reset(const fixture* f, float scroll)
{
	return OK(xuiTextEditSetSelection(f->edit, 0, 0)) && OK(xuiTextEditSetScroll(f->edit, 0, scroll)) && pump(f);
}

static void selected_text_drop(const fixture* f, const char* mode, HWND other,
	int press, int y0, int drop, int y2)
{
	static const char moved[] =
		"\nrow01\nrow02row00\nrow03\nrow04\nrow05\nrow06\nrow07\nrow08\nrow09\nrow10\nrow11";
	const int last = 3 * LINE_BYTES - 1;
	for (int with_move = 1; with_move >= 0; --with_move) {
		REQUIRE(OK(xuiTextEditSetSelection(f->edit, LINE_BYTES - 1, 0)) &&
			begin(f, press, y0) && bounds(f, 0, LINE_BYTES - 1));
		if (with_move) {
			REQUIRE(mouse(f, WM_MOUSEMOVE, drop, y2));
			CHECK(!strcmp(xuiTextEditGetText(f->edit), rows) && bounds(f, 0, LINE_BYTES - 1),
				"moving a selection does not edit before release");
		}
		REQUIRE(end(f, drop, y2));
		CHECK(!strcmp(xuiTextEditGetText(f->edit), moved) && bounds(f, last - (LINE_BYTES - 1), last),
			with_move ? "drop after mouse move relocates the selected text" :
				"release beyond drag slop without a mouse move relocates the same text");
		int can_undo = xuiTextEditCanUndo(f->edit);
		CHECK(can_undo && OK(xuiTextEditUndo(f->edit)) && !strcmp(xuiTextEditGetText(f->edit), rows) &&
			bounds(f, 0, LINE_BYTES - 1) && !xuiTextEditCanUndo(f->edit),
			with_move ? "one undo restores text and selection after a normal drop" :
				"one undo restores text and selection after a release-only drop");
	}

	selection s;
	REQUIRE(OK(xuiTextEditSetSelection(f->edit, 0, LINE_BYTES - 1)) &&
		begin(f, press, y0) && end(f, press + 6, y0) && sample(f, &s));
	CHECK(s.start == s.end && s.start > 0 && s.start < LINE_BYTES - 1 &&
		!strcmp(xuiTextEditGetText(f->edit), rows) && !xuiTextEditCanUndo(f->edit),
		"release at the drag threshold is a click, without an edit or undo");

	REQUIRE(OK(xuiTextEditSetSelection(f->edit, 0, LINE_BYTES - 1)) && begin(f, press, y0) &&
		mouse(f, WM_MOUSEMOVE, drop, y2) && end(f, press, y0));
	CHECK(!strcmp(xuiTextEditGetText(f->edit), rows) && bounds(f, 0, LINE_BYTES - 1) &&
		!xuiTextEditCanUndo(f->edit), "dragging back onto the original selection is a no-op");

	REQUIRE(begin(f, press, y0));
	if (f->native) {
		SetCapture(other);
		REQUIRE(GetCapture() == other && pump(f) && ReleaseCapture());
	} else {
		REQUIRE(OK(xuiReleasePointerCapture(f->context, f->edit)) && pump(f));
	}
	REQUIRE(!xuiGetPointerCapture(f->context) && end(f, drop, y2));
	CHECK(!strcmp(xuiTextEditGetText(f->edit), rows) && bounds(f, 0, LINE_BYTES - 1) &&
		!xuiTextEditCanUndo(f->edit), "release after selection capture loss cannot move text");

	REQUIRE(begin(f, press, y0) && OK(xuiSetFocusWidget(f->context, NULL)) && pump(f) &&
		!xuiGetFocusWidget(f->context) && !xuiGetPointerCapture(f->context) && end(f, drop, y2));
	CHECK(!strcmp(xuiTextEditGetText(f->edit), rows) && bounds(f, 0, LINE_BYTES - 1) &&
		!xuiTextEditCanUndo(f->edit), "release after selection loses focus cannot move text");

cleanup:
	return;
}

static void wrap_selection(const fixture* f, const char* mode)
{
	static const char body[] = "first elephant end\r\nCR\nLF";
	const xui_rect_t wide = {23, 19, 240, 125}, narrow = {23, 19, 96, 125};
	const xui_internal_accessible_text_request request = {XUI_INTERNAL_TEXT_DOCUMENT, 0, 0, 0};
	xui_internal_accessible_text_range *whole = NULL, *word = NULL, *lf = NULL, *crlf = NULL;
	xui_rect_t boxes[4];
	uint64_t count, a, b, bytes;
	REQUIRE(OK(xuiTextEditSetLineNumbers(f->edit, 0, 0)) && OK(xuiTextEditSetWordWrap(f->edit, 1)) &&
		OK(xuiTextEditSetText(f->edit, body)) && OK(xuiWidgetSetRect(f->edit, wide)) &&
		OK(xuiLayout(f->context)) && reset(f, 0) && xuiTextEditGetLineCount(f->edit) == 3);
	REQUIRE(OK(xuiInternalAccessibilityCreateTextRange(f->edit, 1, &request, &whole)) && whole &&
		OK(whole->ops->findText(whole, " elephant", 9, 0, 0, &word)) && word &&
		OK(whole->ops->findText(whole, "\r\n", 2, 0, 0, &crlf)) && crlf &&
		OK(whole->ops->findText(whole, "\n", 1, 1, 0, &lf)) && lf);
	REQUIRE(OK(word->ops->getRects(word, boxes, 4, &count)) && count == 1);
	const float unwrapped_y = boxes[0].fY;

	REQUIRE(OK(xuiWidgetSetRect(f->edit, narrow)) && OK(xuiLayout(f->context)) &&
		xuiTextEditGetLineCount(f->edit) > 3 && OK(word->ops->getOffsets(word, &a, &b, &bytes)));
	CHECK(a == 5 && b == 14 && bytes == sizeof(body) - 1, "retained range keeps its bytes through reflow");
	REQUIRE(OK(word->ops->getRects(word, boxes, 4, &count)));
	CHECK(count == 1 && boxes[0].fY > unwrapped_y, "retained range has no rectangle on the preceding soft row");

	REQUIRE(OK(crlf->ops->getRects(crlf, boxes, 4, &count)));
	CHECK(count == 1 && boxes[0].fW == 4 && boxes[0].fY > unwrapped_y, "CRLF keeps its line-end rectangle");
	const float crlf_y = boxes[0].fY;
	REQUIRE(OK(lf->ops->getRects(lf, boxes, 4, &count)));
	CHECK(count == 1 && boxes[0].fW == 4 && boxes[0].fY > crlf_y, "LF keeps its line-end rectangle");

	REQUIRE(OK(xuiWidgetSetRect(f->edit, wide)) && OK(xuiLayout(f->context)) &&
		OK(word->ops->getRects(word, boxes, 4, &count)));
	CHECK(count == 1 && boxes[0].fY == unwrapped_y, "same range returns to one row after widening");

	REQUIRE(OK(xuiWidgetSetRect(f->edit, narrow)) && OK(xuiLayout(f->context)) &&
		OK(xuiTextEditSetSelection(f->edit, 5, 5)));
	const xui_rect_t world = xuiWidgetGetWorldRect(f->edit);
	const xui_rect_t edge = xuiTextEditGetCursorRect(f->edit);
	const int blank = world.fX + edge.fX + 1, y = world.fY + edge.fY + edge.fH / 2;
	const int left = world.fX + xuiTextEditGetTextRect(f->edit).fX;
	REQUIRE(blank - left > 6 && OK(word->ops->select(word)) && bounds(f, 5, 14) &&
		begin(f, blank, y) && mouse(f, WM_MOUSEMOVE, left, y) && end(f, left, y));
	CHECK(!strcmp(xuiTextEditGetText(f->edit), body) && bounds(f, 0, 5),
		"drag from blank space after a soft row selects text without moving the old selection");

cleanup:
	if (lf) lf->ops->release(lf);
	if (crlf) crlf->ops->release(crlf);
	if (word) word->ops->release(word);
	if (whole) whole->ops->release(whole);
}

static void run(int native, const char* font_path)
{
	const char* mode = native ? "Win32" : "XUI queue";
	fixture f = {.host = xgePlatformNativeHandle(), .native = native};
	xui_proxy_t proxy = xuiProxyXge();
	xui_font font = NULL;
	xui_widget root = NULL;
	HWND other = NULL;
	const xui_context_desc_t context = {.iSize = sizeof(context), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_text_edit_desc_t edit = {.iSize = sizeof(edit), .sText = rows};

	REQUIRE(IsWindow(f.host));
	if (native) {
		other = CreateWindowW(L"STATIC", L"TextEdit capture owner", WS_POPUP, 0, 0, 32, 32,
			NULL, NULL, GetModuleHandleW(NULL), NULL);
		SetFocus(f.host);
		REQUIRE(other && GetFocus() == f.host);
	}
	REQUIRE(OK(proxy.fontLoadFile(&proxy, &font, font_path, 14.0f, XUI_FONT_FORMAT_TTF)));
	edit.pFont = font;
	REQUIRE(OK(xuiCreateEx(&context, &f.context)) && OK(xuiSetProxy(f.context, &proxy)) &&
		OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(f.context, &root)) &&
		OK(xuiSetRootWidget(f.context, root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) &&
		OK(xuiTextEditCreate(f.context, &f.edit, &edit)) && OK(xuiWidgetAddChild(root, f.edit)) &&
		OK(xuiWidgetSetRect(f.edit, (xui_rect_t){23, 19, 190, 92})) &&
		OK(xuiTextEditSetLineNumbers(f.edit, 1, 36)) && OK(xuiLayout(f.context)) && reset(&f, 0));

	const xui_rect_t area = xuiTextEditGetTextRect(f.edit);
	const xui_rect_t world = xuiWidgetGetWorldRect(f.edit);
	const int line_height = xuiTextEditGetCursorRect(f.edit).fH + 4;
	const int y0 = world.fY + area.fY + line_height / 2;
	const int y1 = y0 + line_height, y2 = y1 + line_height;
	const int text = world.fX + area.fX, right = text + 100, gutter = text - 18;
	const int below = world.fY + area.fY + area.fH + line_height / 2;
	REQUIRE(line_height > 4 && y2 < world.fY + area.fY + area.fH && area.fW > 100);

	REQUIRE(begin(&f, right, y0) && end(&f, right, y0));
	CHECK(bounds(&f, LINE_BYTES - 1, LINE_BYTES - 1), "stationary text click does not extend selection");
	REQUIRE(reset(&f, 0) && begin(&f, text, y0) && end(&f, right, y2));
	CHECK(bounds(&f, 0, 3 * LINE_BYTES - 1), "text release without a move extends to the release point");
	REQUIRE(reset(&f, 0) && begin(&f, right, y2) && mouse(&f, WM_MOUSEMOVE, right, y1));
	CHECK(bounds(&f, 2 * LINE_BYTES - 1, 3 * LINE_BYTES - 1), "backward text drag updates before release");
	REQUIRE(end(&f, text, y0));
	CHECK(bounds(&f, 0, 3 * LINE_BYTES - 1), "backward text release supersedes the last move");

	REQUIRE(reset(&f, 0) && begin(&f, gutter, y1) && end(&f, gutter, y1));
	CHECK(bounds(&f, LINE_BYTES, 2 * LINE_BYTES), "stationary gutter click selects exactly one full line");
	REQUIRE(reset(&f, 0) && begin(&f, gutter, y2) && end(&f, gutter, y0));
	CHECK(bounds(&f, 0, 3 * LINE_BYTES), "backward gutter release includes the newline on the anchor line");

	for (int margin = 0; margin <= 1; ++margin) {
		selection moved, released;
		const int x = margin ? gutter : text;
		const int target = margin ? gutter : right;
		const float start_scroll = line_height + 3;
		REQUIRE(reset(&f, start_scroll) && begin(&f, x, y0) && mouse(&f, WM_MOUSEMOVE, target, below) &&
			sample(&f, &moved) && end(&f, target, below) && sample(&f, &released));
		CHECK(moved.y > start_scroll && moved.start == LINE_BYTES && moved.end >= 4 * LINE_BYTES,
			margin ? "gutter move scrolls and extends from the visible anchor line" :
				"text move scrolls and extends from the visible anchor line");
		CHECK(same(released, moved), margin ? "gutter up at the last move does not scroll twice" :
			"text up at the last move does not scroll twice");
		REQUIRE(reset(&f, start_scroll) && begin(&f, x, y0) && end(&f, target, below) && sample(&f, &released));
		CHECK(same(released, moved), margin ? "out-of-viewport gutter up matches the same drag move" :
			"out-of-viewport text up matches the same drag move");

		REQUIRE(reset(&f, 0) && begin(&f, x, y0));
		if (native) {
			SetCapture(other);
			REQUIRE(GetCapture() == other && pump(&f) && ReleaseCapture());
		} else {
			REQUIRE(OK(xuiReleasePointerCapture(f.context, f.edit)) && pump(&f));
		}
		REQUIRE(!xuiGetPointerCapture(f.context) && sample(&f, &moved) &&
			end(&f, target, below) && sample(&f, &released));
		CHECK(same(released, moved), margin ? "stale gutter up after capture loss changes nothing" :
			"stale text up after capture loss changes nothing");
	}
	CHECK(strcmp(xuiTextEditGetText(f.edit), rows) == 0 && !xuiTextEditCanUndo(f.edit),
		"range gestures neither edit the document nor create undo history");
	REQUIRE(reset(&f, 0));
	selected_text_drop(&f, mode, other, text + 10, y0, right, y2);

	REQUIRE(OK(xuiTextEditSetText(f.edit, wrapped)) && OK(xuiTextEditSetWordWrap(f.edit, 1)) &&
		reset(&f, 0) && xuiTextEditGetLineCount(f.edit) >= 5);
	const int next = (int)(strchr(wrapped, '\n') - wrapped) + 1;
	REQUIRE(begin(&f, gutter, y1));
	CHECK(bounds(&f, 0, next), "gutter on a wrapped continuation selects the whole physical line");
	REQUIRE(end(&f, gutter, below + 3 * line_height));
	selection wrap_end;
	REQUIRE(sample(&f, &wrap_end));
	CHECK(wrap_end.y > 0 && bounds(&f, 0, (int)sizeof(wrapped) - 1),
		"gutter release from a wrapped continuation extends through the last physical line");

	REQUIRE(reset(&f, 0) && begin(&f, text, y0) && end(&f, text, y0));
	if (native) {
		SendMessageW(f.host, WM_CHAR, 'X', 1);
	} else {
		REQUIRE(OK(xuiInputText(f.context, 'X')));
	}
	REQUIRE(pump(&f) && reset(&f, 0) && begin(&f, gutter, y1) && end(&f, gutter, y1));
	const char* edited = xuiTextEditGetText(f.edit);
	CHECK(edited[0] == 'X' && strcmp(edited + 1, wrapped) == 0 && bounds(&f, 0, next + 1),
		"typing reflows the physical line without splitting its gutter selection");
	REQUIRE(OK(xuiTextEditUndo(f.edit)));
	CHECK(strcmp(xuiTextEditGetText(f.edit), wrapped) == 0, "undo restores the wrapped document");

	if (!native) {
		REQUIRE(OK(xuiTextEditSetWordWrap(f.edit, 0)) && OK(xuiTextEditSetText(f.edit, rows)) && reset(&f, 0) &&
			OK(xuiInputPointerDown(f.context, gutter, y0, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT)) &&
			OK(xuiInputPointerUp(f.context, gutter, y2, XUI_POINTER_BUTTON_LEFT, 0)) && pump(&f));
		CHECK(!xuiGetPointerCapture(f.context) && bounds(&f, 0, 3 * LINE_BYTES),
			"down and up queued together still use the release location and clear capture");
	}
	wrap_selection(&f, mode);

cleanup:
	if (native && (GetCapture() == f.host || GetCapture() == other)) (void)ReleaseCapture();
	if (other) DestroyWindow(other);
	if (f.context && !OK(xuiDestroyChecked(f.context))) setup_failed = 1;
	if (font) proxy.fontDestroy(&proxy, font);
}

static int frame(void* user)
{
	const char* font_path = user;
	run(1, font_path);
	run(0, font_path);
	xgeQuit();
	return XGE_OK;
}

static unsigned char ime_reference[HEIGHT][WIDTH][4], ime_pixels[HEIGHT][WIDTH][4];

static int ime_render(xui_proxy proxy, xui_context context, xui_surface image,
	unsigned char pixels[HEIGHT][WIDTH][4])
{
	const xui_rect_i_t full = {0, 0, WIDTH, HEIGHT};
	return OK(proxy->surfaceClear(proxy, image, XUI_COLOR_WHITE)) &&
		OK(xuiRender(context, image, &full, 1)) &&
		OK(proxy->surfaceReadRGBA(proxy, image, &pixels[0][0][0], WIDTH * 4));
}

static int ime_changed_pixels(int left, int top, int right, int bottom)
{
	int count = 0;
	for (int y = top; y < bottom; ++y) {
		for (int x = left; x < right; ++x)
			count += memcmp(ime_pixels[y][x], ime_reference[y][x], 4) != 0;
	}
	return count;
}

static int ime_pixels_frame(void* user)
{
	const char* mode = "Win32 IME cache pixels";
	const char* initial = "top\nabc";
	const xui_context_desc_t options = {.iSize = sizeof(options), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_surface_desc_t surface = {.iWidth = WIDTH, .iHeight = HEIGHT, .iKind = XUI_SURFACE_KIND_TEXTURE,
		.iFormat = XUI_SURFACE_FORMAT_RGBA8, .iFlags = XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	xui_text_edit_desc_t desc = {.iSize = sizeof(desc), .sText = initial, .iMaxLength = 8};
	xui_proxy_t proxy = xuiProxyXge();
	xui_surface image = NULL;
	xui_context context = NULL;
	xui_widget root, edit;
	xui_font font = NULL;
	REQUIRE(proxy.surfaceReadRGBA &&
		OK(proxy.fontLoadFile(&proxy, &font, user, 20.0f, XUI_FONT_FORMAT_TTF)) &&
		OK(proxy.surfaceCreate(&proxy, &image, &surface)) &&
		OK(xuiCreateEx(&options, &context)) && OK(xuiSetProxy(context, &proxy)) &&
		OK(xuiSetViewportSize(context, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(context, &root)) &&
		OK(xuiSetRootWidget(context, root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)));
	desc.pFont = font;
	REQUIRE(OK(xuiTextEditCreate(context, &edit, &desc)) && OK(xuiWidgetAddChild(root, edit)) &&
		OK(xuiWidgetSetRect(edit, (xui_rect_t){23, 19, 240, 112})) && OK(xuiLayout(context)) &&
		OK(xuiSetFocusWidget(context, edit)) && OK(xuiDispatchPendingEvents(context)));
	for (int wrap = 0; wrap < 2; ++wrap) {
		REQUIRE(OK(xuiTextEditSetWordWrap(edit, wrap)) && OK(xuiTextEditSetSelection(edit, 7, 7)) &&
			ime_render(&proxy, context, image, ime_reference));
		const xui_rect_t world = xuiWidgetGetWorldRect(edit);
		const xui_rect_t caret = xuiTextEditGetCursorRect(edit);
		const xui_rect_t text = xuiTextEditGetTextRect(edit);
		/* Skip the blinking caret; compare the area where the preedit extends the line. */
		const int left = world.fX + caret.fX + 3, right = world.fX + text.fX + text.fW - 4;
		const int top = world.fY + caret.fY - 2, bottom = world.fY + caret.fY + caret.fH + 3;
		REQUIRE(left >= 0 && top >= 0 && right > left + 50 && bottom > top &&
			right <= WIDTH && bottom <= HEIGHT);
		REQUIRE(OK(xuiInputImeComposition(context, "WWWW", 4, 0, 4)) &&
			OK(xuiDispatchPendingEvents(context)) && ime_render(&proxy, context, image, ime_pixels));
		const int active = ime_changed_pixels(left, top, right, bottom);
		REQUIRE(active > 100);
		REQUIRE(OK(xuiInputImeComposition(context, "\xC3\xA9", 2, 0, 0)) &&
			OK(xuiDispatchPendingEvents(context)) && ime_render(&proxy, context, image, ime_pixels));
		const int after = ime_changed_pixels(left, top, right, bottom);
		printf("wrap=%d: preedit changed %d pixels, rejected commit leaves %d changed\n", wrap, active, after);
		CHECK(after == 0, "cached glyphs and underline are removed after a rejected commit");
		CHECK(!strcmp(xuiTextEditGetText(edit), initial) && !xuiTextEditCanUndo(edit),
			"rejected commit does not modify the document or undo history");
	}
cleanup:
	if (context && !OK(xuiDestroyChecked(context))) setup_failed = 1;
	if (image) proxy.surfaceDestroy(&proxy, image);
	if (font) proxy.fontDestroy(&proxy, font);
	xgeQuit();
	return XGE_OK;
}

static int post_ime(const fixture* f, int type, const char* text, int start, int end)
{
	const int size = (int)strlen(text);
	const xge_input_event_t event = {.iSize = sizeof(event), .iType = type,
		.sText = text, .iTextSize = size, .iCursor = size, .iSelectStart = size, .iSelectEnd = size,
		.bReplacementRange = start >= 0, .iReplacementStart = start, .iReplacementEnd = end};
	return xgeInputEventPost(&event) == XGE_OK && pump(f);
}

static int ime_range_frame(void* user)
{
	const char* mode = "Win32 explicit IME replacement";
	static const char initial[] = "top\xC3\xA9\nline line line\nlast";
	static const char committed[] = "topXline line line\nlast";
	static const char typed[] = "top\xC3\xA9\nline line line\nZ";
	enum { LAST_END = sizeof(initial) - 1, LAST_START = LAST_END - 4, START = 3, END = 6 };
	const xui_context_desc_t options = {.iSize = sizeof(options), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_surface_desc_t surface = {.iWidth = WIDTH, .iHeight = HEIGHT, .iKind = XUI_SURFACE_KIND_TEXTURE,
		.iFormat = XUI_SURFACE_FORMAT_RGBA8, .iFlags = XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	xui_text_edit_desc_t desc = {.iSize = sizeof(desc), .sText = initial, .iMaxLength = LAST_END};
	xui_proxy_t proxy = xuiProxyXge();
	xui_surface image = NULL;
	xui_widget root;
	xui_font font = NULL;
	fixture f = {.host = xgePlatformNativeHandle(), .native = 1};

	REQUIRE(IsWindow(f.host) && proxy.surfaceReadRGBA &&
		OK(proxy.fontLoadFile(&proxy, &font, user, 20.0f, XUI_FONT_FORMAT_TTF)) &&
		OK(proxy.surfaceCreate(&proxy, &image, &surface)) && OK(xuiCreateEx(&options, &f.context)) &&
		OK(xuiSetProxy(f.context, &proxy)) && OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) &&
		OK(xuiWidgetCreate(f.context, &root)) && OK(xuiSetRootWidget(f.context, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)));
	desc.pFont = font;
	REQUIRE(OK(xuiTextEditCreate(f.context, &f.edit, &desc)) && OK(xuiWidgetAddChild(root, f.edit)) &&
		OK(xuiWidgetSetRect(f.edit, (xui_rect_t){23, 19, 120, 170})) && OK(xuiLayout(f.context)) &&
		OK(xuiSetFocusWidget(f.context, f.edit)) && pump(&f));

	for (int wrap = 0; wrap < 2; ++wrap) {
		printf("wrap=%d\n", wrap);
		REQUIRE(OK(xuiTextEditSetWordWrap(f.edit, wrap)) && OK(xuiTextEditSetText(f.edit, initial)) &&
			OK(xuiTextEditSetSelection(f.edit, LAST_END, LAST_START)) &&
			xuiTextEditGetLineCount(f.edit) >= 3 + wrap && ime_render(&proxy, f.context, image, ime_reference));
		const xui_rect_t world = xuiWidgetGetWorldRect(f.edit);
		const xui_rect_t area = xuiTextEditGetTextRect(f.edit);
		const xui_rect_t caret = xuiTextEditGetCursorRect(f.edit);
		const int left = world.fX + area.fX, top = world.fY + area.fY;
		const int right = left + area.fW, bottom = world.fY + caret.fY - 2;
		/* Compare the edited rows but exclude the original blinking caret on the last row. */
		REQUIRE(left >= 0 && top >= 0 && right <= WIDTH && bottom <= HEIGHT && right > left && bottom > top);
		REQUIRE(post_ime(&f, XGE_EVENT_IME_UPDATE, "WWWW", START, END) &&
			ime_render(&proxy, f.context, image, ime_pixels));
		const int active = ime_changed_pixels(left, top, right, bottom);
		CHECK(active > 100 && !strcmp(xuiTextEditGetText(f.edit), initial) && bounds(&f, LAST_START, LAST_END),
			"preedit paints the cross-line range without changing the document or selection");

		/* Three bytes are available after replacing e-acute and its newline, not four. */
		REQUIRE(post_ime(&f, XGE_EVENT_IME_COMMIT, "\xF0\x9F\x98\x80", START, END) &&
			post_ime(&f, XGE_EVENT_IME_END, "", -1, -1) && ime_render(&proxy, f.context, image, ime_pixels));
		const int after = ime_changed_pixels(left, top, right, bottom);
		printf("preedit changed %d pixels; rejected replacement leaves %d changed\n", active, after);
		CHECK(after == 0, "rejected replacement restores the original pixels above the caret");
		CHECK(!strcmp(xuiTextEditGetText(f.edit), initial) && !xuiTextEditCanUndo(f.edit),
			"rejected replacement does not change the document or history");
		CHECK(bounds(&f, LAST_START, LAST_END), "rejected replacement preserves the disjoint selection");
		SendMessageW(f.host, WM_CHAR, 'Z', 1);
		REQUIRE(pump(&f));
		CHECK(!strcmp(xuiTextEditGetText(f.edit), typed), "native typing replaces the original selection, not the IME range");

		REQUIRE(OK(xuiTextEditSetText(f.edit, initial)) && OK(xuiTextEditSetSelection(f.edit, LAST_END, LAST_START)));
		/* Exercise both explicit commit without preedit and a commit using the preedit anchor. */
		if (wrap) REQUIRE(post_ime(&f, XGE_EVENT_IME_UPDATE, "WWWW", START, END));
		REQUIRE(post_ime(&f, XGE_EVENT_IME_COMMIT, "X", wrap ? -1 : START, wrap ? -1 : END));
		CHECK(!strcmp(xuiTextEditGetText(f.edit), committed) && bounds(&f, START + 1, START + 1) &&
			xuiTextEditCanUndo(f.edit), "successful commit edits just the cross-line range and collapses at its end");
		REQUIRE(OK(xuiTextEditUndo(f.edit)));
		const xui_rect_t restored = xuiTextEditGetCursorRect(f.edit);
		CHECK(!strcmp(xuiTextEditGetText(f.edit), initial) && bounds(&f, LAST_START, LAST_END) &&
			restored.fX == caret.fX && restored.fY == caret.fY && !xuiTextEditCanUndo(f.edit),
			"one undo restores the original bytes, selection, and active end");
		REQUIRE(OK(xuiTextEditRedo(f.edit)));
		CHECK(!strcmp(xuiTextEditGetText(f.edit), committed) && bounds(&f, START + 1, START + 1),
			"redo restores the committed bytes and caret");
	}
cleanup:
	if (f.context && !OK(xuiDestroyChecked(f.context))) setup_failed = 1;
	if (image) proxy.surfaceDestroy(&proxy, image);
	if (font) proxy.fontDestroy(&proxy, font);
	xgeQuit();
	return XGE_OK;
}

static int horizontal_pixels_frame(void* user)
{
	const char* mode = "Win32 TextEdit horizontal pixels";
	static const char initial[] =
		"0123456789 ABCDEFGHIJKLMNOPQRSTUVWXYZ !?@#0123456789\nHi\nlast";
	enum { SCROLL = 72 };
	const xui_context_desc_t options = {.iSize = sizeof(options), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_surface_desc_t surface = {.iWidth = WIDTH, .iHeight = HEIGHT, .iKind = XUI_SURFACE_KIND_TEXTURE,
		.iFormat = XUI_SURFACE_FORMAT_RGBA8, .iFlags = XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	xui_text_edit_desc_t desc = {.iSize = sizeof(desc), .sText = initial};
	fixture f = {.host = xgePlatformNativeHandle(), .native = 1};
	xui_proxy_t proxy = xuiProxyXge();
	xui_surface image = NULL;
	xui_widget root;
	xui_font font = NULL;

	REQUIRE(IsWindow(f.host) && proxy.surfaceReadRGBA && proxy.drawTextShapeRange &&
		OK(proxy.fontLoadFile(&proxy, &font, user, 20.0f, XUI_FONT_FORMAT_TTF)) &&
		OK(proxy.surfaceCreate(&proxy, &image, &surface)));
	desc.pFont = font;
	for (int shaped = 1; shaped >= 0; --shaped) {
		mode = shaped ? "Win32 TextEdit shaped horizontal pixels" : "Win32 TextEdit raw horizontal pixels";
		if (!shaped) proxy.drawTextShapeRange = NULL;
		REQUIRE(OK(xuiCreateEx(&options, &f.context)) && OK(xuiSetProxy(f.context, &proxy)) &&
			OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(f.context, &root)) &&
			OK(xuiSetRootWidget(f.context, root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) &&
			OK(xuiTextEditCreate(f.context, &f.edit, &desc)) && OK(xuiWidgetAddChild(root, f.edit)) &&
			OK(xuiTextEditSetWordWrap(f.edit, 0)) && OK(xuiTextEditSetLineNumbers(f.edit, 1, 36.0f)) &&
			OK(xuiWidgetSetRect(f.edit, (xui_rect_t){23, 19, 200, 112})) && OK(xuiLayout(f.context)) &&
			ime_render(&proxy, f.context, image, ime_reference));

		const xui_rect_t world = xuiWidgetGetWorldRect(f.edit);
		const xui_rect_t area = xuiTextEditGetTextRect(f.edit);
		const int left = world.fX + area.fX, top = world.fY + area.fY;
		const int right = left + area.fW, bottom = top + area.fH;
		selection previous, current;
		REQUIRE(right - left > SCROLL + 20 && bottom - top > 60 &&
			OK(xuiTextEditSetScroll(f.edit, SCROLL, 0)) && sample(&f, &current) && current.x == SCROLL &&
			ime_render(&proxy, f.context, image, ime_pixels));
		int shifted = 0;
		for (int y = top + 1; y < bottom - 1; ++y) {
			for (int x = left + 2; x < right - SCROLL - 2; ++x)
				shifted += memcmp(ime_pixels[y][x], ime_reference[y][x + SCROLL], 4) != 0;
		}
		CHECK(shifted == 0 && ime_changed_pixels(left + 2, top + 1, right - SCROLL - 2, bottom - 1) > 50,
			"visible glyphs move by the exact scroll offset, including a short row entirely outside the viewport");
		CHECK(ime_changed_pixels((int)world.fX, top, left, bottom) == 0,
			"scrolled text does not paint over the line-number gutter");

		const int hit = left + SCROLL + 26, y = top + 10;
		REQUIRE(OK(xuiTextEditSetScroll(f.edit, 0, 0)) && begin(&f, hit, y) && end(&f, hit, y) &&
			sample(&f, &previous) && previous.start > 2 && OK(xuiTextEditSetScroll(f.edit, SCROLL, 0)) &&
			begin(&f, hit - SCROLL, y) && end(&f, hit - SCROLL, y) && sample(&f, &current));
		CHECK(previous.start == previous.end && current.start == previous.start && current.end == previous.end &&
			current.x == SCROLL, "click at the same translated glyph preserves the UTF-8 offset and scroll position");
		REQUIRE(OK(xuiDestroyChecked(f.context)));
		f.context = NULL;
	}
cleanup:
	if (f.context && !OK(xuiDestroyChecked(f.context))) setup_failed = 1;
	if (image) proxy.surfaceDestroy(&proxy, image);
	if (font) proxy.fontDestroy(&proxy, font);
	xgeQuit();
	return XGE_OK;
}

static int caret_pixels_at(int x, int y)
{
	int count = 0;
	for (int row = y - 2; row <= y + 2; ++row) {
		const unsigned char* pixel = ime_pixels[row][x];
		count += pixel[0] == 255 && pixel[1] == 0 && pixel[2] == 255 && pixel[3] == 255;
	}
	return count;
}

static int shift_key(const fixture* f, int key)
{
	return OK(xuiInputKeyDown(f->context, key, XUI_MOD_SHIFT)) &&
		OK(xuiInputKeyUp(f->context, key, XUI_MOD_SHIFT)) && pump(f);
}

static int wrap_affinity_frame(void* user)
{
	static const struct { const char* mode; const char* text; } cases[] = {
		{"mixed UTF-8", "firstfirstfirst-left \xd7\x90\xd7\x91\xd7\x92\nlast"},
		{"mixed UTF-8 with a source-mapped row", "firstfirstfirst-left \xd7\x90\xd7\x91\xd7\x92\nlast\xe2\x80\x8b" "row"},
		{"LTR control", "firstfirstfirst-left abc\nlast"}
	};
	const char* mode = "Win32 TextEdit wrap affinity";
	const xui_context_desc_t options = {.iSize = sizeof(options), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_surface_desc_t surface = {.iWidth = WIDTH, .iHeight = HEIGHT, .iKind = XUI_SURFACE_KIND_TEXTURE,
		.iFormat = XUI_SURFACE_FORMAT_RGBA8, .iFlags = XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	xui_text_edit_desc_t desc = {.iSize = sizeof(desc), .bWordWrap = 1,
		.iCursorColor = XUI_COLOR_RGBA(255, 0, 255, 255)};
	fixture f = {.host = xgePlatformNativeHandle(), .native = 1};
	xui_proxy_t proxy = xuiProxyXge();
	xui_surface image = NULL;
	xui_font font = NULL;
	xui_text_layout layout = NULL;
	xui_widget root;

	REQUIRE(IsWindow(f.host) && proxy.surfaceReadRGBA &&
		OK(proxy.fontLoadFile(&proxy, &font, user, 20.0f, XUI_FONT_FORMAT_TTF)) &&
		OK(proxy.surfaceCreate(&proxy, &image, &surface)));
	desc.pFont = font;
	desc.sText = cases[0].text;
	REQUIRE(OK(xuiCreateEx(&options, &f.context)) && OK(xuiSetProxy(f.context, &proxy)) &&
		OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(f.context, &root)) &&
		OK(xuiSetRootWidget(f.context, root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) &&
		OK(xuiTextEditCreate(f.context, &f.edit, &desc)) && OK(xuiWidgetAddChild(root, f.edit)) &&
		OK(xuiWidgetSetRect(f.edit, (xui_rect_t){23, 19, 131, 124})) && OK(xuiLayout(f.context)));
	const xui_rect_t world = xuiWidgetGetWorldRect(f.edit);
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
		xui_text_line_t first = {0}, second = {0};
		mode = cases[i].mode;
		REQUIRE(OK(xuiTextEditSetText(f.edit, cases[i].text)) && reset(&f, 0));
		const xui_rect_t area = xuiTextEditGetTextRect(f.edit);
		const xui_text_layout_desc_t reference = {.iSize = sizeof(reference), .sText = cases[i].text,
			.iTextSize = (int)strlen(cases[i].text), .pFont = font, .fMaxWidth = area.fW, .fMaxHeight = XUI_LAYOUT_UNBOUNDED,
			.iWrapMode = XUI_TEXT_WRAP_WORD};
		REQUIRE(OK(xuiTextLayoutCreate(f.context, &layout, &reference)) &&
			OK(xuiTextLayoutGetLine(layout, 0, &first)) && OK(xuiTextLayoutGetLine(layout, 1, &second)));
		printf("  width=%d; rows: [%d,%d) break=%d, [%d,%d) break=%d\n", area.fW,
			first.iTextOffset, first.iTextOffset + first.iTextSize, first.iBreakType,
			second.iTextOffset, second.iTextOffset + second.iTextSize, second.iBreakType);
		REQUIRE(first.iBreakType == XUI_TEXT_BREAK_WRAP && second.iBreakType == XUI_TEXT_BREAK_NEWLINE &&
			second.iTextOffset == first.iTextSize && second.iTextSize > 2);
		xuiTextLayoutDestroy(layout);
		layout = NULL;
		const int boundary = second.iTextOffset;
		REQUIRE(OK(xuiTextEditSetSelection(f.edit, boundary, boundary)));
		const xui_rect_t previous = xuiTextEditGetCursorRect(f.edit);
		REQUIRE(OK(xuiTextEditSetSelection(f.edit, boundary + 2, boundary + 2)));
		const xui_rect_t inside = xuiTextEditGetCursorRect(f.edit);
		const int left = world.fX + area.fX, right = world.fX + previous.fX;
		const int y0 = world.fY + previous.fY + previous.fH / 2;
		const int y1 = world.fY + inside.fY + inside.fH / 2;
		REQUIRE(left >= 0 && right > left + 16 && right < world.fX + area.fX + area.fW &&
			y0 >= 2 && y1 > y0 + 4 && y1 < HEIGHT - 2);

		REQUIRE(begin(&f, right, y0) && end(&f, right, y0) &&
			ime_render(&proxy, f.context, image, ime_pixels));
		CHECK(bounds(&f, boundary, boundary) && caret_pixels_at(right, y0) == 5,
			"previous row end paints the caret at the shared byte boundary");

		REQUIRE(begin(&f, left, y1) && end(&f, left, y1) &&
			ime_render(&proxy, f.context, image, ime_pixels));
		const xui_rect_t actual = xuiTextEditGetCursorRect(f.edit);
		printf("  byte=%d; clicked=(%d,%d); caret=(%d,%d); ink previous=%d, continuation=%d\n",
			boundary, left, y1, world.fX + actual.fX, world.fY + actual.fY,
			caret_pixels_at(right, y0), caret_pixels_at(left, y1));
		CHECK(bounds(&f, boundary, boundary), "continuation start has the same UTF-8 offset as the previous row end");
		CHECK(caret_pixels_at(left, y1) == 5 && caret_pixels_at(right, y0) == 0,
			"continuation click paints the caret on the clicked row, not the previous row");
		SendMessageW(f.host, WM_KEYDOWN, VK_END, 0x014f0001L);
		SendMessageW(f.host, WM_KEYUP, VK_END, 0xc14f0001L);
		REQUIRE(pump(&f));
		const int continuation_end = boundary + second.iTextSize;
		CHECK(bounds(&f, continuation_end, continuation_end),
			"End after the click uses the clicked visual row");

		REQUIRE(begin(&f, right, y0) && end(&f, left, y1) &&
			ime_render(&proxy, f.context, image, ime_pixels));
		CHECK(bounds(&f, boundary, boundary) && caret_pixels_at(left, y1) == 5 && caret_pixels_at(right, y0) == 0,
			"drag release at the other side of the same byte boundary preserves its visual row");

		/* Select back across LF to either visual side of the same soft-wrap offset. */
		const int anchor = continuation_end + 1;
		for (int at_start = 0; at_start <= 1; ++at_start) {
			const xui_rect_t expected = at_start ? actual : previous;
			REQUIRE(OK(xuiTextEditSetSelection(f.edit, anchor, anchor)) && shift_key(&f, XUI_KEY_UP));
			if (!at_start) REQUIRE(shift_key(&f, XUI_KEY_UP) && shift_key(&f, XUI_KEY_END));
			const xui_rect_t before = xuiTextEditGetCursorRect(f.edit);
			REQUIRE(bounds(&f, boundary, anchor) && before.fX == expected.fX && before.fY == expected.fY);
			REQUIRE(post_ime(&f, XGE_EVENT_IME_START, "", -1, -1) &&
				post_ime(&f, XGE_EVENT_IME_UPDATE, "WW", -1, -1) &&
				post_ime(&f, XGE_EVENT_IME_COMMIT, "X", -1, -1) &&
				post_ime(&f, XGE_EVENT_IME_END, "", -1, -1));
			const char* edited = xuiTextEditGetText(f.edit);
			REQUIRE(!strncmp(edited, cases[i].text, boundary) && edited[boundary] == 'X' &&
				!strcmp(edited + boundary + 1, cases[i].text + anchor) && bounds(&f, boundary + 1, boundary + 1));
			REQUIRE(OK(xuiTextEditUndo(f.edit)));
			const xui_rect_t restored = xuiTextEditGetCursorRect(f.edit);
			printf("  injected IME: bytes=[%d,%d] caret=(%d,%d) undo=(%d,%d)\n",
				boundary, anchor, before.fX, before.fY, restored.fX, restored.fY);
			CHECK(!strcmp(xuiTextEditGetText(f.edit), cases[i].text) && bounds(&f, boundary, anchor) &&
				restored.fX == before.fX && restored.fY == before.fY && !xuiTextEditCanUndo(f.edit),
				at_start ? "undo restores the continuation start" : "undo restores the previous row end");
			REQUIRE(shift_key(&f, XUI_KEY_END));
			CHECK(bounds(&f, at_start ? continuation_end : boundary, anchor),
				"Shift+End after undo extends on the original visual row");
		}
	}
cleanup:
	if (layout) xuiTextLayoutDestroy(layout);
	if (GetCapture() == f.host) (void)ReleaseCapture();
	if (f.context && !OK(xuiDestroyChecked(f.context))) setup_failed = 1;
	if (image) proxy.surfaceDestroy(&proxy, image);
	if (font) proxy.fontDestroy(&proxy, font);
	xgeQuit();
	return XGE_OK;
}

static int bidi_preedit(const fixture* f, const char* text, int start, int end, int cursor)
{
	const xge_input_event_t event = {.iSize=sizeof(event), .iType=XGE_EVENT_IME_UPDATE,
		.sText=text, .iTextSize=(int)strlen(text), .iCursor=cursor, .iSelectStart=cursor,
		.iSelectEnd=cursor, .bReplacementRange=1, .iReplacementStart=start, .iReplacementEnd=end,
		.iAttribute=XGE_IME_ATTRIBUTE_INPUT_ERROR};
	return xgeInputEventPost(&event) == XGE_OK && pump(f);
}

static int underline_red(const unsigned char pixel[4])
{
	return pixel[0] == 220 && pixel[1] == 38 && pixel[2] == 38;
}

static xui_text_shape_proc bidi_shape_next;
static unsigned bidi_shape_calls;

static int bidi_shape_count(xui_proxy proxy, const xui_text_item_t* item, xui_text_shape_t* shape)
{
	++bidi_shape_calls;
	return bidi_shape_next(proxy, item, shape);
}

static int bidi_ime_checks(const fixture* f, xui_proxy proxy, xui_surface image, const char* text,
	int wrap, int origin, int top, int underline, float left, float right, float gimel, float aleph)
{
	const char* mode = wrap ? "TextEdit wrapped bidi preedit" : "TextEdit bidi preedit";
	const int length = (int)strlen(text);
	const int l = (int)(left + gimel * .5f), r = (int)(right - aleph * .5f);
	xui_rect_t anchor;
	REQUIRE(underline > top + 8 && underline < HEIGHT);
	REQUIRE(OK(xuiSetFocusWidget(f->context, f->edit)) && OK(xuiTextEditSetSelection(f->edit, 1, 1)) &&
		ime_render(proxy, f->context, image, ime_reference));
	if (wrap) REQUIRE(xuiTextEditGetLineCount(f->edit) > 2);
	REQUIRE(bidi_preedit(f, "\xd7\x92", 7, 9, 2) &&
		ime_render(proxy, f->context, image, ime_pixels));
	anchor = xuiGetImeCandidateRect(f->context);
	int moved = 0;
	for (int y = top + 2; y < underline - 1; ++y) for (int x = (int)left + 1; x < (int)right - 1; ++x) {
		const unsigned char* before = ime_reference[y][x];
		const unsigned char* after = ime_pixels[y][x];
		if (x == anchor.fX) continue; /* The caret is not part of the glyph mask. */
		if (before[0] > 200 && before[1] < 50 && before[2] < 50) continue;
		if (after[0] > 200 && after[1] < 50 && after[2] < 50) continue;
		moved += memcmp(before, after, 4) != 0;
	}
	printf("bidi IME: wrap=%d glyph differences=%d anchor x=%d expected=%.1f; error underline=%d/%d\n",
		wrap, moved, anchor.fX, left, underline_red(ime_pixels[underline][l]), underline_red(ime_pixels[underline][r]));
	CHECK(moved == 0, "preedit does not reverse the unchanged RTL body glyphs");
	CHECK(xuiHasImeCandidateRect(f->context) && anchor.fX >= (int)left - 1 && anchor.fX <= (int)left + 1,
		"candidate anchor follows the visual trailing edge of the preedit glyph");
	CHECK(underline_red(ime_pixels[underline][l]) && !underline_red(ime_pixels[underline][r]),
		"IME error underline marks the glyph at the visual left edge of the RTL run");
	CHECK(bounds(f, 1, 1) && !strcmp(xuiTextEditGetText(f->edit), text),
		"preedit leaves the committed document and selection unchanged");
	xui_widget_ime_rect_proc get_candidate;
	void* candidate_user = NULL;
	REQUIRE(OK(xuiWidgetGetImeCandidateRect(f->edit, &get_candidate, &candidate_user)) && get_candidate);
	const unsigned warm_calls = bidi_shape_calls;
	xui_rect_t warm = get_candidate(f->edit, candidate_user);
	(void)get_candidate(f->edit, candidate_user);
	printf("bidi IME: wrap=%d warm candidate shape calls=%u\n", wrap, bidi_shape_calls - warm_calls);
	CHECK(warm.fX == anchor.fX && warm.fY == anchor.fY && bidi_shape_calls == warm_calls,
		"repeated candidate queries reuse the unchanged preedit layout and glyphs");
	REQUIRE(bidi_preedit(f, "AB \xd7\x90", 0, 5, 0) &&
		ime_render(proxy, f->context, image, ime_pixels));
	CHECK(underline_red(ime_pixels[underline][origin + 2]) && !underline_red(ime_pixels[underline][l]) &&
		underline_red(ime_pixels[underline][r]), "mixed preedit underline has two disjoint visual spans");
	REQUIRE(bidi_preedit(f, "\xd7\x93", 7, 9, 0) &&
		ime_render(proxy, f->context, image, ime_pixels));
	anchor = xuiGetImeCandidateRect(f->context);
	printf("bidi IME: wrap=%d RTL start x=%d; changed glyph pixels=%d\n", wrap,
		anchor.fX, ime_changed_pixels((int)left + 2, top + 2, l, underline - 1));
	CHECK(ime_changed_pixels((int)left + 2, top + 2, l, underline - 1) > 5,
		"a different same-size preedit replaces the visible glyph");
	REQUIRE(post_ime(f, XGE_EVENT_IME_END, "", -1, -1) && ime_render(proxy, f->context, image, ime_pixels));
	CHECK(!underline_red(ime_pixels[underline][origin + 2]) && !underline_red(ime_pixels[underline][r]) &&
		ime_changed_pixels((int)left + 1, top + 2, (int)right - 1, underline - 1) == 0 &&
		bounds(f, 1, 1) && !strcmp(xuiTextEditGetText(f->edit), text),
		"cancel removes the changed glyph and underlines and restores document geometry");
	REQUIRE(bidi_preedit(f, "\xd7\x93", 7, 9, 2) &&
		post_ime(f, XGE_EVENT_IME_COMMIT, "\xd7\x93", -1, -1) &&
		post_ime(f, XGE_EVENT_IME_END, "", -1, -1));
	const char* committed = xuiTextEditGetText(f->edit);
	CHECK((int)strlen(committed) == length && !memcmp(text, committed, 7) &&
		!memcmp(committed + 7, "\xd7\x93", 2) && !strcmp(text + 9, committed + 9),
		"commit replaces only the original UTF-8 source bytes");
	CHECK(OK(xuiTextEditUndo(f->edit)) && bounds(f, 1, 1) && !strcmp(xuiTextEditGetText(f->edit), text),
		"undo after commit returns to the original document and selection");
	return 1;
cleanup:
	return 0;
}

static int bidi_selection_pixels(int left, int top, int right, int bottom)
{
	int count = 0;
	for (int y = top; y < bottom; ++y) for (int x = left; x < right; ++x) {
		const unsigned char* p = ime_pixels[y][x];
		count += p[0] == 0 && p[1] == 255 && p[2] == 255 && p[3] == 255;
	}
	return count;
}

static void bidi_range_scroll_checks(const fixture* f, xui_proxy proxy, xui_surface image)
{
	const char* mode = "TextEdit bidi selection range scrolling";
	const xui_internal_accessible_text_request query = {XUI_INTERNAL_TEXT_SELECTION, 0, 0, 0};
	xui_internal_accessible_text_range* range = NULL;
	for (int split = 0; split <= 1; ++split) {
		const int start = split ? 0 : 3, end_pos = 5;
		xui_rect_t reference[2], actual[2];
		uint64_t count;
		REQUIRE(OK(xuiWidgetSetRect(f->edit, (xui_rect_t){23, 19, 250, 124})) && OK(xuiLayout(f->context)) &&
			OK(xuiTextEditSetSelection(f->edit, start, end_pos)) && OK(xuiTextEditSetScroll(f->edit, 0, 0)) &&
			OK(xuiInternalAccessibilityCreateTextRange(f->edit, 1, &query, &range)) && range &&
			OK(range->ops->getRects(range, reference, 2, &count)) && count == (uint64_t)(split + 1));
		const xui_rect_t world = xuiWidgetGetWorldRect(f->edit);
		const xui_rect_t wide = xuiTextEditGetTextRect(f->edit);
		const int origin = world.fX + wide.fX;
		const int top = world.fY + wide.fY;
		const float gap_start = reference[0].fX + reference[0].fW - origin;
		const float initial_x = split ? gap_start + 2 : 0;
		REQUIRE(OK(xuiWidgetSetRect(f->edit, (xui_rect_t){23, 19, split ? 28 : 61, 124})) &&
			OK(xuiLayout(f->context)));
		const int width = xuiTextEditGetTextRect(f->edit).fW;
		printf("bidi range setup: split=%d origin=%d viewport width=%d spans=[%d,%d]/[%d,%d]\n",
			split, origin, width, reference[0].fX, reference[0].fX + reference[0].fW,
			split ? reference[1].fX : 0, split ? reference[1].fX + reference[1].fW : 0);
		REQUIRE(width > 4 && (split ? origin + initial_x + width < reference[1].fX :
			origin + width < reference[0].fX && width > reference[0].fW));
		for (int align_top = 1; align_top >= 0; --align_top) {
			selection current, repeat;
			REQUIRE(OK(xuiTextEditSetScroll(f->edit, initial_x, 0)) &&
				OK(range->ops->getRects(range, NULL, 0, &count)) && count == 0 &&
				ime_render(proxy, f->context, image, ime_pixels) &&
				bidi_selection_pixels(origin, top, origin + width, top + 35) == 0 &&
				OK(range->ops->scrollIntoView(range, align_top)) && sample(f, &current) &&
				OK(range->ops->getRects(range, actual, 2, &count)) &&
				ime_render(proxy, f->context, image, ime_pixels));
			const int pixels = bidi_selection_pixels(origin, top, origin + width, top + 35);
			const xui_rect_t expected = reference[split && !align_top];
			const float expected_width = expected.fW < width ? expected.fW : width;
			printf("bidi range: split=%d top=%d scroll x=%.1f->%.1f y=%.1f, rects=%llu width=%.1f/%.1f, pixels=%d\n",
				split, align_top, initial_x, current.x, current.y, (unsigned long long)count,
				count ? (double)actual[0].fW : 0.0, expected_width, pixels);
			CHECK(count == 1 && actual[0].fW >= expected_width - 1 && pixels > 0 &&
				actual[0].fX + current.x >= expected.fX - 1 &&
				actual[0].fX + current.x + actual[0].fW <= expected.fX + expected.fW + 1,
				split ? (align_top ? "top reveals the left selected span across a bidi gap" :
					"bottom reveals the right selected span across a bidi gap") :
				"an offscreen RTL glyph is fully revealed at either alignment");
			REQUIRE(OK(range->ops->scrollIntoView(range, align_top)) && sample(f, &repeat));
			CHECK(current.start == start && current.end == end_pos && current.y == 0 && same(repeat, current),
				"range scrolling is stable and preserves the selection and single-line vertical position");
		}
		range->ops->release(range);
		range = NULL;
	}
cleanup:
	if (range) range->ops->release(range);
}

static void bidi_wrapped_range_scroll_checks(const fixture* f)
{
	const char* mode = "TextEdit wrapped bidi selection range scrolling";
	static const char prefix[] = "above\nabove\nAB ";
	static const char text[] = "above\nabove\nAB \xd7\x90\xd7\x91\xd7\x92 CD more words continue here\nbelow\nbelow\nbelow\nbelow";
	const int a = sizeof(prefix) - 1, b = strstr(text, "\nbelow") - text;
	const xui_internal_accessible_text_request query = {XUI_INTERNAL_TEXT_SELECTION, 0, 0, 0};
	xui_internal_accessible_text_range* range = NULL;
	xui_rect_t rects[12];
	uint64_t count;
	REQUIRE(OK(xuiTextEditSetText(f->edit, text)) && OK(xuiTextEditSetWordWrap(f->edit, 1)) &&
		OK(xuiWidgetSetRect(f->edit, (xui_rect_t){23, 0, 115, HEIGHT})) && OK(xuiLayout(f->context)) &&
		OK(xuiTextEditSetSelection(f->edit, a, b)) && OK(xuiTextEditSetScroll(f->edit, 0, 0)) &&
		OK(xuiInternalAccessibilityCreateTextRange(f->edit, 1, &query, &range)) && range &&
		OK(range->ops->getRects(range, rects, 12, &count)) && count > 1 && count <= 12 &&
		rects[count - 1].fY > rects[0].fY);
	const int first = rects[0].fY, last = rects[count - 1].fY + rects[count - 1].fH;
	REQUIRE(OK(xuiWidgetSetRect(f->edit, (xui_rect_t){23, 0, 115, 54})) && OK(xuiLayout(f->context)));
	const xui_rect_t view = xuiTextEditGetTextRect(f->edit);
	REQUIRE(last - first > view.fH);
	for (int align_top = 1; align_top >= 0; --align_top) {
		selection current;
		REQUIRE(OK(xuiTextEditSetScroll(f->edit, 0, 0)) && OK(range->ops->scrollIntoView(range, align_top)) &&
			sample(f, &current) && OK(range->ops->getRects(range, rects, 12, &count)) && count > 0 && count <= 12);
		const int edge = align_top ? rects[0].fY : rects[count - 1].fY + rects[count - 1].fH;
		const int expected = align_top ? view.fY + 1 : view.fY + view.fH - 1;
		const int reference = align_top ? first : last;
		printf("wrapped bidi range: top=%d scroll=(%.1f,%.1f), edge=%d/%d\n",
			align_top, current.x, current.y, edge, expected);
		CHECK(edge >= expected - 1 && edge <= expected + 1 &&
			edge + current.y >= reference - 1 && edge + current.y <= reference + 1 &&
			current.x == 0 && current.start == a && current.end == b,
			"the corresponding wrapped range row aligns vertically without horizontal scrolling or selection changes");
	}
cleanup:
	if (range) range->ops->release(range);
}

static int bidi_frame_impl(void* user, int composition)
{
	static const char short_text[] = "AB \xd7\x90\xd7\x91\xd7\x92 CD\nnext";
	static const char wrap_text[] = "AB \xd7\x90\xd7\x91\xd7\x92 CD more words continue here\nnext";
	const char* text = composition == 2 ? wrap_text : short_text;
	static const char prefix[] = "AB ";
	static const char rtl[] = "\xd7\x90\xd7\x91\xd7\x92";
	const char* mode = "TextEdit physical bidi line";
	const xui_context_desc_t options = {.iSize = sizeof(options), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_surface_desc_t surface = {.iWidth = WIDTH, .iHeight = HEIGHT, .iKind = XUI_SURFACE_KIND_TEXTURE,
		.iFormat = XUI_SURFACE_FORMAT_RGBA8, .iFlags = XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	xui_text_edit_desc_t desc = {.iSize = sizeof(desc), .sText = text,
		.iCursorColor = XUI_COLOR_RGBA(255, 0, 255, 255), .iSelectionColor = XUI_COLOR_RGBA(0, 255, 255, 255)};
	fixture f = {.host = xgePlatformNativeHandle(), .native = 1};
	xui_proxy_t proxy = xuiProxyXge();
	if (composition) {
		bidi_shape_next = proxy.textShape;
		bidi_shape_calls = 0;
		proxy.textShape = bidi_shape_count;
	}
	xui_surface image = NULL;
	xui_font font = NULL;
	xui_widget root;
	xui_text_shape_t lead = {0}, hebrew = {0};
	xui_internal_accessible_text_range *native_selection = NULL, *native_point = NULL;
	xui_internal_accessible_text_range *native_left = NULL, *native_right = NULL, *clone = NULL;
	xui_internal_accessible_text_range *native_caret = NULL;

	REQUIRE(IsWindow(f.host) && proxy.surfaceReadRGBA &&
		OK(proxy.fontLoadFile(&proxy, &font, user, 24.0f, XUI_FONT_FORMAT_TTF)) &&
		OK(proxy.surfaceCreate(&proxy, &image, &surface)));
	desc.pFont = font;
	REQUIRE(OK(xuiCreateEx(&options, &f.context)) && OK(xuiSetProxy(f.context, &proxy)) &&
		OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(f.context, &root)) &&
		OK(xuiSetRootWidget(f.context, root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) &&
		OK(xuiTextEditCreate(f.context, &f.edit, &desc)) && OK(xuiWidgetAddChild(root, f.edit)) &&
		OK(xuiWidgetSetRect(f.edit, (xui_rect_t){23, 19, composition == 2 ? 115 : 250, 124})) &&
		OK(xuiTextEditSetWordWrap(f.edit, composition == 2)) && OK(xuiLayout(f.context)) &&
		OK(xuiTextEditSetSelection(f.edit, 0, 0)));
	xui_text_item_t item = {.iSize = sizeof(item), .pFont = font, .sText = prefix,
		.iTextSize = sizeof(prefix) - 1, .iFlags = XUI_TEXT_SHAPE_DEFAULT};
	REQUIRE(OK(xuiTextShape(f.context, &item, &lead)));
	item.sText = rtl; item.iTextSize = sizeof(rtl) - 1; item.iFlags |= XUI_TEXT_SHAPE_RTL;
	REQUIRE(OK(xuiTextShape(f.context, &item, &hebrew)) && hebrew.iClusterCount == 3 &&
		hebrew.pClusters[0].iTextStart == 0 && hebrew.pClusters[2].iTextStart == 4);
	const xui_rect_t world = xuiWidgetGetWorldRect(f.edit), view = xuiTextEditGetTextRect(f.edit);
	const xui_rect_t cursor = xuiTextEditGetCursorRect(f.edit);
	const int y = world.fY + cursor.fY + cursor.fH / 2;
	const float origin = world.fX + view.fX, left = origin + lead.fWidth, right = left + hebrew.fWidth;
	const float gimel = hebrew.pClusters[2].fAdvance, aleph = hebrew.pClusters[0].fAdvance;
	const int before_rtl = (int)left - 1, after_rtl = (int)right - 1;
	const int leftmost = (int)(left + gimel * .2f), selected_rtl = (int)(right - aleph * .5f);
	REQUIRE(y > 2 && y < HEIGHT - 3 && gimel >= 5 && aleph >= 5 && right < WIDTH - 2);

	if (composition) {
		int top = world.fY + view.fY;
		REQUIRE(bidi_ime_checks(&f, &proxy, image, text, composition == 2,
			(int)origin, top, top + cursor.fH + 2, left, right, gimel, aleph));
		goto cleanup;
	}

	REQUIRE(begin(&f, leftmost, y) && end(&f, leftmost, y));
	CHECK(bounds(&f, 9, 9), "the physical left part of Gimel hits its logical trailing edge");
	SendMessageW(f.host, WM_KEYDOWN, VK_RIGHT, 0x014d0001L);
	SendMessageW(f.host, WM_KEYUP, VK_RIGHT, 0xc14d0001L);
	REQUIRE(pump(&f));
	CHECK(bounds(&f, 7, 7), "Right moves physically across Gimel toward Bet");

	const int blank = (int)(origin + view.fW - 8);
	REQUIRE(begin(&f, blank, y) && end(&f, blank, y) &&
		begin(&f, before_rtl, y) && end(&f, before_rtl, y) && ime_render(&proxy, f.context, image, ime_pixels));
	const int leading = (int)(world.fX + xuiTextEditGetCursorRect(f.edit).fX);
	CHECK(bounds(&f, 3, 3) && leading >= (int)left - 1 && leading <= (int)left + 1 &&
		caret_pixels_at(leading, y) == 5, "the LTR edge at byte 3 paints at the left split position");
	REQUIRE(begin(&f, after_rtl, y) && end(&f, after_rtl, y) && ime_render(&proxy, f.context, image, ime_pixels));
	const int trailing = (int)(world.fX + xuiTextEditGetCursorRect(f.edit).fX);
	CHECK(bounds(&f, 3, 3) && trailing >= (int)right - 1 && trailing <= (int)right + 1 &&
		caret_pixels_at(trailing, y) == 5, "the RTL edge at byte 3 paints at the right split position");

	REQUIRE(OK(xuiTextEditSetSelection(f.edit, 0, 5)) && ime_render(&proxy, f.context, image, ime_pixels));
	const int columns[] = {(int)(origin + lead.fWidth - 2), leftmost, selected_rtl};
	int ink[3] = {0};
	for (int i = 0; i < 3; ++i) for (int yy = y - 6; yy <= y + 6; ++yy) {
		const unsigned char* p = ime_pixels[yy][columns[i]];
		ink[i] += p[0] == 0 && p[1] == 255 && p[2] == 255 && p[3] == 255;
	}
	printf("bidi edges: left=%.1f right=%.1f; cursor=%d/%d; selection ink=%d/%d/%d\n",
		left, right, leading, trailing, ink[0], ink[1], ink[2]);
	CHECK(ink[0] > 0 && ink[1] == 0 && ink[2] > 0,
		"logical selection paints two disjoint visual spans, excluding unselected RTL glyphs");
	xui_internal_accessible_text_request query = {XUI_INTERNAL_TEXT_SELECTION, 0, 0, 0};
	xui_rect_t rects[3];
	uint64_t count = 0, a = 0, b = 0, bytes = 0;
	REQUIRE(OK(xuiInternalAccessibilityCreateTextRange(f.edit, 1, &query, &native_selection)) &&
		native_selection && OK(native_selection->ops->getRects(native_selection, rects, 3, &count)));
	CHECK(count == 2 && rects[0].fX + rects[0].fW < leftmost && rects[1].fX > leftmost &&
		rects[1].fX <= selected_rtl && rects[1].fX + rects[1].fW > selected_rtl,
		"native range rectangles describe the two painted spans");
	query = (xui_internal_accessible_text_request){XUI_INTERNAL_TEXT_POINT, 0, leftmost, y};
	REQUIRE(OK(xuiInternalAccessibilityCreateTextRange(f.edit, 1, &query, &native_point)) &&
		native_point && OK(native_point->ops->getOffsets(native_point, &a, &b, &bytes)));
	CHECK(a == 9 && b == 9 && bytes >= b, "native point range uses the visual glyph hit");
	query = (xui_internal_accessible_text_request){XUI_INTERNAL_TEXT_POINT, 0, before_rtl, y};
	REQUIRE(OK(xuiInternalAccessibilityCreateTextRange(f.edit, 1, &query, &native_left)) && native_left);
	query.x = after_rtl;
	REQUIRE(OK(xuiInternalAccessibilityCreateTextRange(f.edit, 1, &query, &native_right)) && native_right &&
		OK(native_left->ops->clone(native_left, &clone)) && clone);
	REQUIRE(OK(clone->ops->getOffsets(clone, &a, &b, &bytes)));
	CHECK(a == 3 && b == 3, "the left native point and its clone represent byte 3");
	REQUIRE(OK(native_right->ops->getOffsets(native_right, &a, &b, &bytes)));
	CHECK(a == 3 && b == 3, "the right native point also represents byte 3");
	REQUIRE(OK(clone->ops->select(clone)) && ime_render(&proxy, f.context, image, ime_pixels));
	CHECK(bounds(&f, 3, 3) && (int)(world.fX + xuiTextEditGetCursorRect(f.edit).fX) == leading &&
		caret_pixels_at(leading, y) == 5, "Select on the cloned left native range restores the left edge");
	REQUIRE(OK(native_right->ops->select(native_right)) && ime_render(&proxy, f.context, image, ime_pixels));
	CHECK(bounds(&f, 3, 3) && (int)(world.fX + xuiTextEditGetCursorRect(f.edit).fX) == trailing &&
		caret_pixels_at(trailing, y) == 5, "Select on the right native range restores the right edge");
	query = (xui_internal_accessible_text_request){XUI_INTERNAL_TEXT_CARET, 0, 0, 0};
	REQUIRE(OK(native_left->ops->select(native_left)) &&
		OK(xuiInternalAccessibilityCreateTextRange(f.edit, 1, &query, &native_caret)) && native_caret &&
		OK(native_right->ops->select(native_right)) && OK(native_caret->ops->select(native_caret)));
	CHECK(bounds(&f, 3, 3) && (int)(world.fX + xuiTextEditGetCursorRect(f.edit).fX) == leading,
		"a native caret range restores the captured edge after another edge of the same byte is selected");
	REQUIRE(OK(xuiWidgetSetRect(f.edit, (xui_rect_t){23, 19, 61, 124})) && OK(xuiLayout(f.context)) &&
		OK(xuiTextEditSetScroll(f.edit, 0, 0)));
	const float narrowed = xuiTextEditGetTextRect(f.edit).fW;
	float scroll_x = 0, scroll_y = 0;
	REQUIRE(narrowed > left - origin && narrowed < right - origin &&
		OK(native_right->ops->scrollIntoView(native_right, 1)) &&
		OK(xuiTextEditGetScroll(f.edit, &scroll_x, &scroll_y)));
	CHECK(scroll_x >= right - origin - narrowed,
		"ScrollIntoView reveals the native right edge even when the same byte's left edge is already visible");
	bidi_range_scroll_checks(&f, &proxy, image);
	bidi_wrapped_range_scroll_checks(&f);
cleanup:
	if (native_caret) native_caret->ops->release(native_caret);
	if (clone) clone->ops->release(clone);
	if (native_right) native_right->ops->release(native_right);
	if (native_left) native_left->ops->release(native_left);
	if (native_point) native_point->ops->release(native_point);
	if (native_selection) native_selection->ops->release(native_selection);
	xuiTextShapeFree(&hebrew);
	xuiTextShapeFree(&lead);
	if (GetCapture() == f.host) (void)ReleaseCapture();
	if (f.context && !OK(xuiDestroyChecked(f.context))) setup_failed = 1;
	if (image) proxy.surfaceDestroy(&proxy, image);
	if (font) proxy.fontDestroy(&proxy, font);
	xgeQuit();
	return XGE_OK;
}
static int bidi_frame(void* user) { return bidi_frame_impl(user, 0); }
static int bidi_ime_frame(void* user) { return bidi_frame_impl(user, 1); }
static int bidi_wrap_ime_frame(void* user) { return bidi_frame_impl(user, 2); }

static const char shy_word[] = "\xd7\x90\xd7\x91\xd7\x92-";
static xui_draw_text_shape_range_proc shy_draw_next;
static const void* shy_rtl_paint;
static unsigned shy_paint_calls, shy_rtl_calls, shy_rtl_draws;

static int shy_shape(xui_proxy proxy, const xui_text_item_t* item, xui_text_shape_t* shape)
{
	const int suffix = (int)sizeof(shy_word) - 1;
	int result = bidi_shape_next(proxy, item, shape);
	if (OK(result) && (item->iFlags & XUI_TEXT_SHAPE_RETAIN_PAINT) && item->iTextSize >= suffix &&
		!memcmp(item->sText + item->iTextSize - suffix, shy_word, suffix)) {
		++shy_paint_calls;
		if (item->iTextSize == suffix && (item->iFlags & XUI_TEXT_SHAPE_RTL)) {
			++shy_rtl_calls;
			shy_rtl_paint = shape->pPaint;
		}
	}
	return result;
}

static int shy_draw(xui_proxy proxy, xui_draw_context draw, const xui_text_shape_t* shape,
	int start, int end, xui_rect_t rect, uint32_t color, uint32_t flags)
{
	int result = shy_draw_next(proxy, draw, shape, start, end, rect, color, flags);
	if (OK(result) && shy_rtl_paint && shy_rtl_paint == shape->pPaint && (flags & XUI_TEXT_RTL) &&
		start == 0 && end == (int)sizeof(shy_word) - 1) ++shy_rtl_draws;
	return result;
}

static int bidi_shy_frame(void* user)
{
	static const char text[] = "top\nAB \xd7\x90\xd7\x91\xd7\x92\xc2\xad"
		"\xd7\x93\xd7\x94\xd7\x95\xd7\x96 CD";
	static const char marked[] = "top\nAB \xd7\x90\xd7\x91\xe2\x80\x8e\xd7\x92\xd7\x93 CD";
	enum { ROW_START = 4, ALEPH_END = 9, SHY_START = 13, SHY_END = 15, BYTES = sizeof(text) - 1 };
	const char* mode = "TextEdit bidi display soft hyphen";
	const xui_context_desc_t options = {.iSize = sizeof(options), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_surface_desc_t surface = {.iWidth = WIDTH, .iHeight = HEIGHT, .iKind = XUI_SURFACE_KIND_TEXTURE,
		.iFormat = XUI_SURFACE_FORMAT_RGBA8, .iFlags = XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	fixture f = {.host = xgePlatformNativeHandle(), .native = 1};
	xui_proxy_t proxy = xuiProxyXge();
	bidi_shape_next = proxy.textShape;
	shy_draw_next = proxy.drawTextShapeRange;
	proxy.textShape = shy_shape;
	proxy.drawTextShapeRange = shy_draw;
	xui_surface image = NULL;
	xui_font font = NULL;
	xui_widget root;
	xui_text_shape_t lead = {0}, rtl = {0};
	xui_internal_accessible_text_range* range = NULL;
	xui_rect_t rects[3];
	uint64_t a, b, bytes, count;
	char source[sizeof(text)];

	REQUIRE(IsWindow(f.host) && proxy.surfaceReadRGBA && shy_draw_next &&
		OK(proxy.fontLoadFile(&proxy, &font, user, 24.0f, XUI_FONT_FORMAT_TTF)) &&
		OK(proxy.surfaceCreate(&proxy, &image, &surface)));
	const xui_text_edit_desc_t desc = {.iSize = sizeof(desc), .pFont = font, .sText = text, .bWordWrap = 1,
		.iSelectionColor = XUI_COLOR_RGBA(0, 255, 255, 255)};
	REQUIRE(OK(xuiCreateEx(&options, &f.context)) && OK(xuiSetProxy(f.context, &proxy)) &&
		OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(f.context, &root)) &&
		OK(xuiSetRootWidget(f.context, root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) &&
		OK(xuiTextEditCreate(f.context, &f.edit, &desc)) && OK(xuiWidgetAddChild(root, f.edit)) &&
		OK(xuiWidgetSetRect(f.edit, (xui_rect_t){23, 19, 250, 196})) && OK(xuiLayout(f.context)) &&
		ime_render(&proxy, f.context, image, ime_pixels));
	xui_text_item_t item = {.iSize = sizeof(item), .pFont = font, .sText = "AB ", .iTextSize = 3};
	REQUIRE(OK(xuiTextShape(f.context, &item, &lead)));
	item.sText = shy_word; item.iTextSize = sizeof(shy_word) - 1; item.iFlags = XUI_TEXT_SHAPE_RTL;
	REQUIRE(OK(xuiTextShape(f.context, &item, &rtl)) && rtl.iClusterCount == 4 &&
		rtl.pClusters[3].iTextStart == 6 && rtl.pClusters[3].fAdvance >= 5);
	const int outer_width = (int)ceilf(250 - xuiTextEditGetTextRect(f.edit).fW + lead.fWidth + rtl.fWidth + 2);
	const float hyphen_width = rtl.pClusters[3].fAdvance;
	for (int pass = 0; pass < 3; ++pass) {
		const int narrow = pass != 1;
		shy_paint_calls = shy_rtl_calls = shy_rtl_draws = 0;
		shy_rtl_paint = NULL;
		REQUIRE(OK(xuiWidgetSetRect(f.edit, (xui_rect_t){23, 19, narrow ? outer_width : 250, 196})) &&
			OK(xuiLayout(f.context)) && OK(xuiTextEditSetSelection(f.edit, SHY_START, SHY_END)) &&
			ime_render(&proxy, f.context, image, ime_pixels));
		const xui_rect_t world = xuiWidgetGetWorldRect(f.edit), view = xuiTextEditGetTextRect(f.edit);
		const xui_rect_t caret = xuiTextEditGetCursorRect(f.edit);
		const float left = world.fX + view.fX + lead.fWidth;
		const int y = world.fY + caret.fY + caret.fH / 2;
		const int hyphen = (int)roundf(left + hyphen_width * .25f);
		const int near_word = (int)roundf(left + hyphen_width * .75f);
		const int aleph = (int)(left + rtl.fWidth - rtl.pClusters[0].fAdvance * .5f);
		const int lines = xuiTextEditGetLineCount(f.edit);
		printf("  pass=%d width=%d rows=%d y=%d hyphen x=%.1f..%.1f, shape=%u (RTL=%u), RTL draw=%u\n",
			pass, view.fW, lines, y, left, left + hyphen_width, shy_paint_calls, shy_rtl_calls, shy_rtl_draws);
		REQUIRE(y >= 6 && y + 6 < HEIGHT && hyphen >= 0 && aleph < WIDTH);
		xui_internal_accessible_text_request request = {XUI_INTERNAL_TEXT_SELECTION, 0, 0, 0};
		REQUIRE(OK(xuiInternalAccessibilityCreateTextRange(f.edit, 1, &request, &range)) && range &&
			OK(range->ops->getOffsets(range, &a, &b, &bytes)) &&
			OK(range->ops->getText(range, source, sizeof(source), &count)));
		CHECK(a == SHY_START && b == SHY_END && bytes == BYTES && count == 2 && !strcmp(source, "\xc2\xad"),
			"the selected bytes contain U+00AD, never a literal ASCII hyphen");
		REQUIRE(OK(range->ops->getRects(range, rects, 3, &count)));
		if (narrow) {
			CHECK(lines > 2 && shy_paint_calls > 0, "the wrapped display provider sends a real '-' with the Hebrew word to native shaping");
			CHECK(shy_rtl_calls > 0 && shy_rtl_draws > 0,
				"the virtual hyphen is shaped and drawn with the RTL run, not the LTR prefix");
			CHECK(count == 1 && fabsf(rects[0].fX - left) <= 1 &&
				fabsf(rects[0].fW - hyphen_width) <= 1 &&
				bidi_selection_pixels(hyphen, y - 6, hyphen + 1, y + 6) > 0 &&
				bidi_selection_pixels(aleph, y - 6, aleph + 1, y + 6) == 0,
				"selecting only SHY highlights the visible hyphen at the left edge of the RTL run");
		} else {
			CHECK(lines == 2 && !shy_paint_calls && !count,
				"widening removes the virtual glyph and leaves the same source selection at zero width");
		}
		range->ops->release(range); range = NULL;
		if (!narrow) {
			request = (xui_internal_accessible_text_request){XUI_INTERNAL_TEXT_POINT, 0, left + 1, y};
			REQUIRE(OK(xuiInternalAccessibilityCreateTextRange(f.edit, 1, &request, &range)) && range &&
				OK(range->ops->getOffsets(range, &a, &b, &bytes)));
			CHECK(a == 23 && b == 23 && bytes == BYTES,
				"the left edge of the widened RTL run still maps past the hidden SHY to the source word end");
			range->ops->release(range); range = NULL;
			continue;
		}

		if (pass == 0) {
			REQUIRE(OK(xuiTextEditSetSelection(f.edit, 0, 0)) && begin(&f, hyphen, y) && end(&f, hyphen, y));
			const xui_rect_t hit = xuiTextEditGetCursorRect(f.edit);
			CHECK(bounds(&f, SHY_END, SHY_END) && hit.fY == caret.fY && fabsf(world.fX + hit.fX - left) <= 1,
				"clicking the left half of the RTL hyphen hits its source end on the wrapped row");
		}
		request = (xui_internal_accessible_text_request){XUI_INTERNAL_TEXT_POINT, 0, near_word, y};
		REQUIRE(OK(xuiInternalAccessibilityCreateTextRange(f.edit, 1, &request, &range)) && range &&
			OK(range->ops->getOffsets(range, &a, &b, &bytes)) && OK(range->ops->select(range)));
		CHECK(a == SHY_START && b == SHY_START && bytes == BYTES && bounds(&f, SHY_START, SHY_START),
			"the other half returns the source start through the native point range");
		range->ops->release(range); range = NULL;

		REQUIRE(OK(xuiTextEditSetSelection(f.edit, ROW_START, ALEPH_END)) &&
			ime_render(&proxy, f.context, image, ime_pixels));
		CHECK(bidi_selection_pixels((int)left - 2, y - 6, (int)left - 1, y + 6) > 0 &&
			bidi_selection_pixels(hyphen, y - 6, hyphen + 1, y + 6) == 0 &&
			bidi_selection_pixels(aleph, y - 6, aleph + 1, y + 6) > 0,
			"a logical mixed selection paints separated LTR and RTL spans, excluding the virtual hyphen");
	}
	xui_internal_accessible_text_request document = {XUI_INTERNAL_TEXT_DOCUMENT, 0, 0, 0};
	REQUIRE(OK(xuiInternalAccessibilityCreateTextRange(f.edit, 1, &document, &range)) && range &&
		OK(range->ops->getOffsets(range, &a, &b, &bytes)) &&
		OK(range->ops->getText(range, source, sizeof(source), &count)));
	CHECK(a == 0 && b == BYTES && bytes == BYTES && count == BYTES && !strcmp(source, text) &&
		!strcmp(xuiTextEditGetText(f.edit), text) && !xuiTextEditCanUndo(f.edit),
		"the document range and editor retain the exact UTF-8 before and after the wrap");
	range->ops->release(range); range = NULL;

	REQUIRE(OK(xuiWidgetSetRect(f.edit, (xui_rect_t){23, 19, 250, 196})) &&
		OK(xuiTextEditSetText(f.edit, marked)) && OK(xuiLayout(f.context)) &&
		OK(xuiTextEditSetSelection(f.edit, 11, 14)) && ime_render(&proxy, f.context, image, ime_pixels));
	const xui_rect_t world = xuiWidgetGetWorldRect(f.edit), view = xuiTextEditGetTextRect(f.edit);
	const xui_rect_t caret = xuiTextEditGetCursorRect(f.edit);
	xui_internal_accessible_text_request point = {XUI_INTERNAL_TEXT_POINT, 0,
		world.fX + view.fX + lead.fWidth + 1, world.fY + caret.fY + caret.fH / 2};
	REQUIRE(OK(xuiInternalAccessibilityCreateTextRange(f.edit, 1, &point, &range)) && range &&
		OK(range->ops->getOffsets(range, &a, &b, &bytes)));
	CHECK(a == 11 && b == 11 && bytes == sizeof(marked) - 1,
		"a stripped LRM still separates two RTL runs; the left edge hits the end of the first run");
cleanup:
	if (range) range->ops->release(range);
	xuiTextShapeFree(&rtl);
	xuiTextShapeFree(&lead);
	if (GetCapture() == f.host) (void)ReleaseCapture();
	if (f.context && !OK(xuiDestroyChecked(f.context))) setup_failed = 1;
	if (image) proxy.surfaceDestroy(&proxy, image);
	if (font) proxy.fontDestroy(&proxy, font);
	xgeQuit();
	return XGE_OK;
}

static int bidi_paragraph_frame(void* user)
{
	static const char text[] = "L0\r\n" "\xd7\x90\xd7\x91 CD \xd7\x92\xd7\x93" "\nR1";
	enum { TOP_INNER = 1, TOP_END = 2, RTL_RIGHT = 4, RTL_RIGHT_INNER = 6,
		RTL_LEFT_INNER = 14, RTL_LEFT = 16, BOTTOM_START = 17, BOTTOM_INNER = 18 };
	static const int positions[] = {TOP_INNER, TOP_END, RTL_RIGHT, RTL_RIGHT_INNER,
		RTL_LEFT_INNER, RTL_LEFT, BOTTOM_START, BOTTOM_INNER};
	static const struct {
		const char* name;
		int anchor, key, shift, count;
		int cursor[5];
	} cases[] = {
		{"Right enters left edge across CRLF; Left exits", TOP_END, XUI_KEY_RIGHT, 0, 2,
			{RTL_LEFT, TOP_END}},
		{"Left enters right edge across LF; Right exits", BOTTOM_START, XUI_KEY_LEFT, 0, 2,
			{RTL_RIGHT, BOTTOM_START}},
		{"Shift+Right enters mixed row and reverses through LTR anchor", TOP_END, XUI_KEY_RIGHT, 1, 5,
			{RTL_LEFT, RTL_LEFT_INNER, RTL_LEFT, TOP_END, TOP_INNER}},
		{"Shift+Left enters mixed row and reverses through LTR anchor", BOTTOM_START, XUI_KEY_LEFT, 1, 5,
			{RTL_RIGHT, RTL_RIGHT_INNER, RTL_RIGHT, BOTTOM_START, BOTTOM_INNER}},
		{"Shift+Left exits mixed row and reenters through RTL anchor", RTL_LEFT, XUI_KEY_LEFT, 1, 5,
			{TOP_END, TOP_INNER, TOP_END, RTL_LEFT, RTL_LEFT_INNER}},
		{"Shift+Right exits mixed row and reenters through RTL anchor", RTL_RIGHT, XUI_KEY_RIGHT, 1, 5,
			{BOTTOM_START, BOTTOM_INNER, BOTTOM_START, RTL_RIGHT, RTL_RIGHT_INNER}},
	};
	const char* mode = "TextEdit adjacent bidi paragraphs";
	const xui_context_desc_t options = {.iSize = sizeof(options), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_text_edit_desc_t desc = {.iSize = sizeof(desc), .sText = text};
	fixture f = {.host = xgePlatformNativeHandle()};
	xui_proxy_t proxy = xuiProxyXge();
	xui_font font = NULL;
	xui_widget root;
	xui_rect_t caret[sizeof(text)] = {0};

	REQUIRE(IsWindow(f.host) && OK(proxy.fontLoadFile(&proxy, &font, user, 24.0f, XUI_FONT_FORMAT_TTF)));
	desc.pFont = font;
	REQUIRE(OK(xuiCreateEx(&options, &f.context)) && OK(xuiSetProxy(f.context, &proxy)) &&
		OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(f.context, &root)) &&
		OK(xuiSetRootWidget(f.context, root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) &&
		OK(xuiTextEditCreate(f.context, &f.edit, &desc)) && OK(xuiWidgetAddChild(root, f.edit)) &&
		OK(xuiWidgetSetRect(f.edit, (xui_rect_t){23, 19, 250, 135})) && OK(xuiLayout(f.context)) &&
		OK(xuiSetFocusWidget(f.context, f.edit)) && pump(&f) && xuiTextEditGetLineCount(f.edit) == 3);
	for (size_t i = 0; i < sizeof(positions) / sizeof(positions[0]); ++i) {
		const int at = positions[i];
		REQUIRE(OK(xuiTextEditSetSelection(f.edit, at, at)) && bounds(&f, at, at));
		caret[at] = xuiTextEditGetCursorRect(f.edit);
	}
	const int left = xuiTextEditGetTextRect(f.edit).fX;
	REQUIRE(caret[RTL_LEFT].fX == left && caret[RTL_LEFT_INNER].fX > left &&
		caret[RTL_RIGHT].fX > caret[RTL_RIGHT_INNER].fX &&
		caret[RTL_RIGHT_INNER].fX > caret[RTL_LEFT_INNER].fX &&
		caret[RTL_RIGHT].fY == caret[RTL_LEFT].fY && caret[TOP_END].fY < caret[RTL_LEFT].fY &&
		caret[RTL_RIGHT].fY < caret[BOTTOM_START].fY);

	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
		const int anchor = cases[i].anchor, first = cases[i].key;
		const int opposite = first == XUI_KEY_LEFT ? XUI_KEY_RIGHT : XUI_KEY_LEFT;
		const uint32_t mods = cases[i].shift ? XUI_MOD_SHIFT : 0;
		mode = cases[i].name;
		REQUIRE(OK(xuiTextEditSetSelection(f.edit, anchor, anchor)));
		for (int step = 0; step < cases[i].count; ++step) {
			const int key = step < (cases[i].shift ? 2 : 1) ? first : opposite;
			const int at = cases[i].cursor[step];
			const int fixed = cases[i].shift ? anchor : at;
			char label[80];
			snprintf(label, sizeof(label), "step %d: %s, anchor=%d cursor=%d", step + 1,
				key == XUI_KEY_LEFT ? "Left" : "Right", fixed, at);
			REQUIRE(OK(xuiInputKeyDown(f.context, key, mods)) &&
				OK(xuiInputKeyUp(f.context, key, mods)) && pump(&f));
			const xui_rect_t actual = xuiTextEditGetCursorRect(f.edit);
			if (actual.fX != caret[at].fX || actual.fY != caret[at].fY)
				fprintf(stderr, "  caret=(%d,%d), expected=(%d,%d)\n",
					actual.fX, actual.fY, caret[at].fX, caret[at].fY);
			CHECK(bounds(&f, fixed < at ? fixed : at, fixed > at ? fixed : at) &&
				actual.fX == caret[at].fX && actual.fY == caret[at].fY, label);
		}
	}
	mode = "TextEdit adjacent bidi paragraphs";
	CHECK(!strcmp(xuiTextEditGetText(f.edit), text) && !xuiTextEditCanUndo(f.edit),
		"keyboard selection does not edit text or add undo history");

	/* Four visual steps reach opposite sides of CD. Byte 9 has two caret positions. */
	static const struct {
		const char* name;
		int anchor, key, start, end;
		const char* committed;
	} ime_cases[] = {
		{"Shift+Right across CRLF, injected IME", TOP_END, XUI_KEY_RIGHT, TOP_END, 11,
			"L0\xd7\x94 \xd7\x92\xd7\x93\nR1"},
		{"Shift+Left across LF, injected IME", BOTTOM_START, XUI_KEY_LEFT, 9, BOTTOM_START,
			"L0\r\n\xd7\x90\xd7\x91 \xd7\x94R1"},
	};
	f.native = 1; /* Pump synthetic XGE events through the proxy, without a replacement range. */
	/* Emulate a candidate list that arrived before the preedit on a private
	 * desktop. The proxy creates the real popup; this is not a live TSF run. */
	xui_widget previous_head = f.context->pAllWidgets;
	const int ime_status = xgeImeSetMode(XGE_IME_MODE_FULL);
	REQUIRE((ime_status == XGE_OK || ime_status == XGE_ERROR_UNSUPPORTED) &&
		xgeImeGetMode() == XGE_IME_MODE_FULL && pump(&f));
	xui_widget popup = NULL;
	for (xui_widget w = f.context->pAllWidgets; w && w != previous_head; w = w->pContextNext) {
		if (xuiWidgetIsType(w, xuiPopupGetType(f.context)) && xuiPopupGetOwner(w) == f.edit) {
			REQUIRE(!popup);
			popup = w;
		}
	}
	REQUIRE(popup && !xuiPopupIsOpen(popup));
	for (size_t i = 0; i < sizeof(ime_cases) / sizeof(ime_cases[0]); ++i) {
		const int key = ime_cases[i].key, anchor = ime_cases[i].anchor;
		const int start = ime_cases[i].start, end = ime_cases[i].end;
		mode = ime_cases[i].name;
		REQUIRE(OK(xuiTextEditSetSelection(f.edit, anchor, anchor)));
		for (int step = 0; step < 4; ++step) REQUIRE(shift_key(&f, key));
		REQUIRE(bounds(&f, start, end));
		const xui_rect_t before = xuiTextEditGetCursorRect(f.edit);
		const xui_rect_t world = xuiWidgetGetWorldRect(f.edit);
		REQUIRE(OK(xuiPopupSetAnchorRect(popup, xuiGetImeCandidateRect(f.context))) &&
			OK(xuiPopupSetOpen(popup, 1)) && xuiGetFocusWidget(f.context) == f.edit);
		REQUIRE(post_ime(&f, XGE_EVENT_IME_START, "", -1, -1));
		const xui_rect_t empty = xuiGetImeCandidateRect(f.context);
		const xui_rect_t initial_anchor = xuiPopupGetAnchorRect(popup);
		CHECK(initial_anchor.fX == empty.fX && initial_anchor.fY == empty.fY,
			"early candidate popup follows the first selected row as soon as preedit starts");
		CHECK(xuiHasImeCandidateRect(f.context) && empty.fY == world.fY +
			(start == TOP_END ? caret[TOP_END].fY : caret[RTL_RIGHT].fY) &&
			bounds(&f, start, end) && !strcmp(xuiTextEditGetText(f.edit), text) && !xuiTextEditCanUndo(f.edit),
			"empty start projects the first selected row without editing");
		REQUIRE(post_ime(&f, XGE_EVENT_IME_UPDATE, "WW", -1, -1));
		const xui_rect_t active = xuiGetImeCandidateRect(f.context);
		CHECK(active.fY == empty.fY && active.fX != empty.fX && bounds(&f, start, end) &&
			!strcmp(xuiTextEditGetText(f.edit), text) && !xuiTextEditCanUndo(f.edit),
			"preedit moves only the candidate caret");
		const xui_rect_t moved_anchor = xuiPopupGetAnchorRect(popup);
		CHECK(xuiPopupIsOpen(popup) && moved_anchor.fX == active.fX && moved_anchor.fY == active.fY,
			"open candidate popup follows the updated caret without another candidate event");
		REQUIRE(OK(xuiPopupSetOpen(popup, 0)));
		REQUIRE(post_ime(&f, XGE_EVENT_IME_END, "", -1, -1));
		CHECK(!xuiPopupIsOpen(popup), "moving the caret does not reopen a dismissed candidate list");
		const xui_rect_t cancel = xuiGetImeCandidateRect(f.context);
		CHECK(cancel.fX == world.fX + before.fX && cancel.fY == world.fY + before.fY &&
			bounds(&f, start, end) && !strcmp(xuiTextEditGetText(f.edit), text) && !xuiTextEditCanUndo(f.edit),
			"cancel restores the visual active end without undo history");

		REQUIRE(post_ime(&f, XGE_EVENT_IME_START, "", -1, -1) &&
			post_ime(&f, XGE_EVENT_IME_UPDATE, "WW", -1, -1) &&
			post_ime(&f, XGE_EVENT_IME_COMMIT, "\xd7\x94", -1, -1) &&
			post_ime(&f, XGE_EVENT_IME_END, "", -1, -1));
		CHECK(!strcmp(xuiTextEditGetText(f.edit), ime_cases[i].committed) &&
			bounds(&f, start + 2, start + 2) && xuiTextEditCanUndo(f.edit),
			"commit replaces exactly the keyboard selection including its line break");
		REQUIRE(OK(xuiTextEditUndo(f.edit)));
		const xui_rect_t restored = xuiTextEditGetCursorRect(f.edit);
		printf("paragraph IME: bytes=[%d,%d] caret=(%d,%d) undo=(%d,%d)\n",
			start, end, before.fX, before.fY, restored.fX, restored.fY);
		CHECK(!strcmp(xuiTextEditGetText(f.edit), text) && bounds(&f, start, end) &&
			restored.fX == before.fX && restored.fY == before.fY && !xuiTextEditCanUndo(f.edit),
			"one undo restores bytes, selection and visual active end");
		REQUIRE(shift_key(&f, key));
		CHECK(bounds(&f, anchor == TOP_END ? anchor : 10, anchor == TOP_END ? 10 : anchor),
			"the next Shift step enters CD from the restored edge with the same anchor");
	}
cleanup:
	if (f.context && !OK(xuiDestroyChecked(f.context))) setup_failed = 1;
	if (font) proxy.fontDestroy(&proxy, font);
	xgeQuit();
	return XGE_OK;
}

typedef struct {
	HDESK desktop;
	const char* font_path;
	int (*frame_proc)(void*);
} run_options;

static DWORD WINAPI desktop_run(void* user)
{
	const run_options* options = user;
	const xge_desc_t desc = {.sTitle = "TextEdit Win32 selection", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	if (!SetThreadDesktop(options->desktop)) return 2;
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(options->frame_proc, (void*)options->font_path);
		xgeUnit();
	}
	printf("TextEdit selection: %d checks, %d failures; XGE status=%d\n", checks, failures, status);
	return status != XGE_OK || setup_failed ? 2 : failures != 0;
}

int main(int argc, char** argv)
{
	char name[64], dll[MAX_PATH];
	int (*frame_proc)(void*) = frame;
	if (argc > 3) return 2;
	if (argc == 3) {
		if (!strcmp(argv[2], "--rejected-ime-pixels")) frame_proc = ime_pixels_frame;
		else if (!strcmp(argv[2], "--explicit-ime-range")) frame_proc = ime_range_frame;
		else if (!strcmp(argv[2], "--horizontal-pixels")) frame_proc = horizontal_pixels_frame;
		else if (!strcmp(argv[2], "--wrap-affinity")) frame_proc = wrap_affinity_frame;
		else if (!strcmp(argv[2], "--bidi")) frame_proc = bidi_frame;
		else if (!strcmp(argv[2], "--bidi-ime")) frame_proc = bidi_ime_frame;
		else if (!strcmp(argv[2], "--bidi-ime-wrap")) frame_proc = bidi_wrap_ime_frame;
		else if (!strcmp(argv[2], "--bidi-shy")) frame_proc = bidi_shy_frame;
		else if (!strcmp(argv[2], "--bidi-paragraphs")) frame_proc = bidi_paragraph_frame;
		else return 2;
	}
	setvbuf(stdout, NULL, _IONBF, 0);
	HMODULE module = GetModuleHandleW(L"xge.dll");
	DWORD length = module ? GetModuleFileNameA(module, dll, MAX_PATH) : 0;
	if (!length || length >= MAX_PATH) return 2;
	printf("Loaded DLL: %s\n", dll);
	snprintf(name, sizeof(name), "XUI-TextEdit-Selection-%lu", GetCurrentProcessId());
	run_options options = {.desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL),
		.font_path = argc > 1 ? argv[1] : "res/xui/document_web/fonts/KaTeX_Typewriter-Regular.ttf",
		.frame_proc = frame_proc};
	if (!options.desktop) {
		fprintf(stderr, "Creating private Win32 desktop failed (%lu)\n", GetLastError());
		return 2;
	}
	HANDLE thread = CreateThread(NULL, 0, desktop_run, &options, 0, NULL);
	DWORD exit_code = 2;
	if (!thread || WaitForSingleObject(thread, 30000u) != WAIT_OBJECT_0 || !GetExitCodeThread(thread, &exit_code)) {
		fprintf(stderr, "Running private Win32 window thread failed (%lu)\n", GetLastError());
		return 2;
	}
	CloseHandle(thread);
	if (!CloseDesktop(options.desktop) && GetLastError() != ERROR_BUSY) return 2;
	return (int)exit_code;
}
