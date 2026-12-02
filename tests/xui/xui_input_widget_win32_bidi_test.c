#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <imm.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#include "xge.h"
#include "xui_native_accessibility_internal.h"

#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "Input bidi setup line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define STATUS(c) do { long status = (long)(c); if (status != 0) { \
	fprintf(stderr, "Input bidi operation line %d: %s -> 0x%08lx\n", __LINE__, #c, (unsigned long)status); \
	ExitProcess(2); } } while (0)
#define HR(c) do { HRESULT hr = (c); if (FAILED(hr)) { \
	fprintf(stderr, "Input bidi HRESULT line %d: %s -> 0x%08lx\n", __LINE__, #c, (unsigned long)hr); \
	ExitProcess(2); } } while (0)
#define CHECK(c, why) do { ++checks; if (!(c)) { fprintf(stderr, "FAIL: %s\n", why); ++failures; } } while (0)

#define SAMPLE_UTF8 "AB \xd7\x90\xd7\x91\xd7\x92 CD"
#define SAMPLE_UTF16 L"AB \x05d0\x05d1\x05d2 CD"
#define HEBREW_UTF16 L"\x05d0\x05d1\x05d2"
#define HEAD_UTF16 L"AB \x05d0"
#define INPUT_NAME L"Round86 BASIC Input bidi"
enum { WIDTH = 420, HEIGHT = 100, FONT_PX = 32 };
enum { A, B, SPACE_1, ALEPH, BET, GIMEL, SPACE_2, C, D, GLYPH_COUNT };
enum { PROBE_GET_SELECTION = WM_APP + 1, PROBE_SET_SELECTION, PROBE_CLIP, PROBE_KEY_CARET,
	PROBE_TYPE, PROBE_IME_TEXT, PROBE_HISTORY, PROBE_IME_CALLS };

typedef struct {
	double left, right;
} span;

typedef struct {
	double x, y, w, h;
} box;

typedef struct {
	int start, end;
} selection;

typedef struct {
	selection bytes;
	xui_rect_t rect;
} caret;

typedef struct {
	unsigned enabled, rect;
} ime_calls;

static const struct {
	const char* name;
	int start, end;
	wchar_t ch;
} glyph[GLYPH_COUNT] = {
	{"A", 0, 1, L'A'}, {"B", 1, 2, L'B'}, {"space-1", 2, 3, L' '},
	{"aleph", 3, 5, 0x05d0}, {"bet", 5, 7, 0x05d1}, {"gimel", 7, 9, 0x05d2},
	{"space-2", 9, 10, L' '}, {"C", 10, 11, L'C'}, {"D", 11, 12, L'D'}
};
static const int physical_order[] = {A, B, SPACE_1, GIMEL, BET, ALEPH, SPACE_2, C, D};
static span expected[GLYPH_COUNT];
static double screen_x, screen_y, line_x;
static xui_context context;
static xui_widget clip, field;
static int checks, failures;
static ime_calls platform_ime;

/* The standalone HWND has no XGE window backend. Keep XUI caret geometry,
 * but do not forward IME state or placement requests to that backend. */
static int no_platform_ime(xui_proxy proxy, int enabled)
{
	(void)proxy;
	(void)enabled;
	++platform_ime.enabled;
	return XUI_ERROR_UNSUPPORTED;
}

static int no_platform_ime_rect(xui_proxy proxy, xui_rect_t rect)
{
	(void)proxy;
	(void)rect;
	++platform_ime.rect;
	return XUI_ERROR_UNSUPPORTED;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	switch (message) {
	case PROBE_GET_SELECTION: {
		selection* s = (selection*)lp;
		STATUS(xuiInputGetSelection(field, &s->start, &s->end));
		return 0;
	}
	case PROBE_SET_SELECTION:
		STATUS(xuiInputSetSelection(field, (int)wp, (int)lp));
		STATUS(xuiUpdate(context, 0));
		return 0;
	case PROBE_CLIP:
		STATUS(xuiWidgetSetRect(clip, (xui_rect_t){0, 0, (float)wp, HEIGHT}));
		STATUS(xuiLayout(context));
		return 0;
	case PROBE_KEY_CARET: {
		caret* result = (caret*)lp;
		if (wp) {
			STATUS(xuiInputKeyDown(context, (int)wp, 0));
			STATUS(xuiInputKeyUp(context, (int)wp, 0));
			STATUS(xuiDispatchPendingEvents(context));
		} else {
			STATUS(xuiSetFocusWidget(context, field));
			STATUS(xuiDispatchPendingEvents(context));
		}
		STATUS(xuiInputGetSelection(field, &result->bytes.start, &result->bytes.end));
		if (xuiHasImeCandidateRect(context)) result->rect = xuiGetImeCandidateRect(context);
		return 0;
	}
	case PROBE_TYPE:
		STATUS(xuiInputText(context, (uint32_t)wp));
		STATUS(xuiDispatchPendingEvents(context));
		return 0;
	case PROBE_IME_TEXT:
		STATUS(xuiInputImeComposition(context, "\xd7\x93", 2, 0, wp ? 2 : 0));
		STATUS(xuiDispatchPendingEvents(context));
		return 0;
	case PROBE_HISTORY:
		STATUS(wp ? xuiInputRedo(field) : xuiInputUndo(field));
		STATUS(xuiUpdate(context, 0));
		return 0;
	case PROBE_IME_CALLS:
		*(ime_calls*)lp = platform_ime;
		return 0;
	default:
		return DefWindowProcW(window, message, wp, lp);
	}
}

static void measure_font(const char* path)
{
	/* Three resolved runs for this one LTR fixture, not a general bidi resolver. */
	static const int boundaries[] = {0, 3, 9, 12};
	xge_font_t font = {0};
	double pen = 0.0;
	int seen[GLYPH_COUNT] = {0};

	STATUS(xgeFontLoad(&font, path, FONT_PX));
	for (int part = 0; part < 3; ++part) {
		int start = boundaries[part];
		xge_glyph_run_t run = {.iSize = sizeof(run)};
		xge_text_shape_desc_t desc = {.iSize = sizeof(desc), .pFont = &font,
			.sText = SAMPLE_UTF8 + start, .iTextSize = boundaries[part + 1] - start,
			.iFlags = XGE_TEXT_SHAPE_DEFAULT | (part == 1 ? XGE_TEXT_SHAPE_RTL : 0)};
		STATUS(xgeTextShape(&desc, &run));
		REQUIRE(run.iGlyphCount == 3);
		for (int i = 0; i < run.iGlyphCount; ++i) {
			const xge_glyph_position_t* g = &run.pGlyphs[i];
			int j = 0;
			while (j < GLYPH_COUNT && (uint32_t)glyph[j].start != start + g->iCluster) ++j;
			REQUIRE(j < GLYPH_COUNT && !seen[j] && start + g->iClusterEnd == (uint32_t)glyph[j].end);
			REQUIRE(g->pFont == &font && g->iGlyph > 0 && g->fAdvanceX > 4.0f);
			seen[j] = 1;
			expected[j] = (span){pen + g->fVisualX, pen + g->fVisualX + g->fAdvanceX};
		}
		pen += run.fWidth;
		xgeGlyphRunFree(&run);
	}
	printf("XGE %s %dpx; visual advance boxes relative to line origin:\n", path, FONT_PX);
	for (int i = 0; i < GLYPH_COUNT; ++i) {
		int j = physical_order[i];
		printf("  %-7s bytes [%d,%d): [%.2f, %.2f)\n", glyph[j].name, glyph[j].start,
			glyph[j].end, expected[j].left, expected[j].right);
		REQUIRE(i == 0 || expected[physical_order[i - 1]].left < expected[j].left);
	}
	printf("  head expects [%.2f, %.2f) and [%.2f, %.2f)\n", expected[A].left,
		expected[SPACE_1].right, expected[ALEPH].left, expected[ALEPH].right);
	xgeFontFree(&font);
}

static IUIAutomationTextRange* find(IUIAutomationTextRange* document, const wchar_t* needle)
{
	IUIAutomationTextRange* result = NULL;
	BSTR text = SysAllocString(needle);
	REQUIRE(text);
	HR(IUIAutomationTextRange_FindText(document, text, FALSE, FALSE, &result));
	SysFreeString(text);
	return result;
}

static void check_text(IUIAutomationTextRange* range, const wchar_t* text, const char* why)
{
	BSTR actual = NULL;
	HR(IUIAutomationTextRange_GetText(range, -1, &actual));
	UINT length = SysStringLen(actual);
	CHECK(length == wcslen(text) && (!length || !wmemcmp(actual, text, length)), why);
	SysFreeString(actual);
}

static int read_boxes(IUIAutomationTextRange* range, box* boxes, int capacity)
{
	SAFEARRAY* values = NULL;
	LONG lo, hi;
	int count;
	HR(IUIAutomationTextRange_GetBoundingRectangles(range, &values));
	if (!values) return 0;
	REQUIRE(SafeArrayGetDim(values) == 1);
	HR(SafeArrayGetLBound(values, 1, &lo));
	HR(SafeArrayGetUBound(values, 1, &hi));
	REQUIRE(hi >= lo - 1 && (hi - lo + 1) % 4 == 0);
	count = (hi - lo + 1) / 4;
	for (int i = 0; i < count && i < capacity; ++i) {
		double p[4];
		for (int j = 0; j < 4; ++j) {
			LONG index = lo + i * 4 + j;
			HR(SafeArrayGetElement(values, &index, &p[j]));
		}
		boxes[i] = (box){p[0], p[1], p[2], p[3]};
	}
	HR(SafeArrayDestroy(values));
	return count;
}

static void print_boxes(const char* name, const box* boxes, int count, int capacity)
{
	printf("UIA %-7s: %d box(es)", name, count);
	for (int i = 0; i < count && i < capacity; ++i)
		printf(" [%.2f, %.2f) y=%.2f h=%.2f", boxes[i].x - screen_x,
			boxes[i].x + boxes[i].w - screen_x, boxes[i].y, boxes[i].h);
	putchar('\n');
}

static int matches_box(box b, span s)
{
	/* The independent reference uses fractional XGE advances; UIA uses pixel geometry. */
	return b.w > 0 && b.h > 0 && b.y <= screen_y && b.y + b.h > screen_y &&
		fabs(b.x - screen_x - s.left) <= 2.0 &&
		fabs(b.x + b.w - screen_x - s.right) <= 2.0;
}

static void check_geometry(IUIAutomationTextRange* document)
{
	static const int probes[] = {A, ALEPH, BET, GIMEL, D};
	IUIAutomationTextRange* range;
	box boxes[4], letters[GLYPH_COUNT] = {0};
	int seen[GLYPH_COUNT] = {0};
	char label[96];

	range = find(document, HEBREW_UTF16);
	CHECK(range, "FindText finds Hebrew in logical aleph/bet/gimel order");
	if (range) {
		check_text(range, HEBREW_UTF16, "FindText Hebrew run returns logical text");
		IUIAutomationTextRange_Release(range);
	}
	range = find(document, L"\x05d2\x05d1\x05d0");
	CHECK(!range, "FindText does not search the visual Hebrew glyph order");
	if (range) IUIAutomationTextRange_Release(range);

	for (size_t i = 0; i < sizeof(probes) / sizeof(probes[0]); ++i) {
		int j = probes[i];
		wchar_t needle[] = {glyph[j].ch, 0};
		range = find(document, needle);
		snprintf(label, sizeof(label), "FindText finds %s", glyph[j].name);
		CHECK(range, label);
		if (!range) continue;
		snprintf(label, sizeof(label), "FindText returns logical %s text", glyph[j].name);
		check_text(range, needle, label);
		int n = read_boxes(range, boxes, 4);
		print_boxes(glyph[j].name, boxes, n, 4);
		snprintf(label, sizeof(label), "%s is at its physical XGE position", glyph[j].name);
		CHECK(n == 1 && matches_box(boxes[0], expected[j]), label);
		if (n == 1) {
			seen[j] = 1;
			letters[j] = boxes[0];
		}
		IUIAutomationTextRange_Release(range);
	}
	CHECK(seen[A] && seen[GIMEL] && seen[BET] && seen[ALEPH] && seen[D] &&
		letters[A].x < letters[GIMEL].x && letters[GIMEL].x < letters[BET].x &&
		letters[BET].x < letters[ALEPH].x && letters[ALEPH].x < letters[D].x,
		"physical order is A ... gimel, bet, aleph ... D");
}

static void check_head_boxes(const char* label, IUIAutomationTextRange* range)
{
	box boxes[2];
	int n = read_boxes(range, boxes, 2);
	print_boxes(label, boxes, n, 2);
	CHECK(n == 2, "logical head [AB + space + aleph] has two physical boxes");
	if (n != 2) return;
	if (boxes[0].x > boxes[1].x) {
		box swap = boxes[0];
		boxes[0] = boxes[1];
		boxes[1] = swap;
	}
	CHECK(matches_box(boxes[0], (span){expected[A].left, expected[SPACE_1].right}) &&
		matches_box(boxes[1], expected[ALEPH]) && boxes[0].x + boxes[0].w < boxes[1].x,
		"head boxes enclose AB + space and aleph, leaving bet and gimel unselected");
}

static selection get_native_selection(HWND window)
{
	selection value = {-1, -1};
	SendMessageW(window, PROBE_GET_SELECTION, 0, (LPARAM)&value);
	return value;
}

static IUIAutomationTextRange* get_selection(IUIAutomationTextPattern* pattern)
{
	IUIAutomationTextRangeArray* ranges = NULL;
	IUIAutomationTextRange* range = NULL;
	int length = 0;
	HR(IUIAutomationTextPattern_GetSelection(pattern, &ranges));
	if (ranges) {
		HR(IUIAutomationTextRangeArray_get_Length(ranges, &length));
		if (length == 1) HR(IUIAutomationTextRangeArray_GetElement(ranges, 0, &range));
		IUIAutomationTextRangeArray_Release(ranges);
	}
	CHECK(length == 1 && range, "GetSelection exposes exactly one range");
	return range;
}

static void check_head(HWND window, IUIAutomationTextPattern* pattern, IUIAutomationTextRange* document)
{
	const int end = glyph[ALEPH].end;
	IUIAutomationTextRange *head = find(document, HEAD_UTF16), *selected;
	CHECK(head, "FindText finds the logical head through aleph");
	if (!head) return;
	check_text(head, HEAD_UTF16, "FindText returns the logical head");
	check_head_boxes("head", head);
	HR(IUIAutomationTextRange_Select(head));
	selection native = get_native_selection(window);
	CHECK(native.start == 0 && native.end == end, "UIA Select(head) sets native UTF-8 bytes [0,5)");

	/* Set a different range so readback cannot reuse the UIA-selected head. */
	SendMessageW(window, PROBE_SET_SELECTION, glyph[BET].start, glyph[GIMEL].end);
	selected = get_selection(pattern);
	if (selected) {
		check_text(selected, L"\x05d1\x05d2", "native SetSelection([5,9)) is reported as logical bet/gimel");
		IUIAutomationTextRange_Release(selected);
	}
	SendMessageW(window, PROBE_SET_SELECTION, end, 0);
	selected = get_selection(pattern);
	if (selected) {
		BOOL equal = FALSE;
		check_text(selected, HEAD_UTF16, "native reversed anchor returns the same logical head");
		HR(IUIAutomationTextRange_Compare(selected, head, &equal));
		CHECK(equal, "native-selected head has the same logical endpoints as FindText");
		check_head_boxes("selected head", selected);
		IUIAutomationTextRange_Release(selected);
	}
	IUIAutomationTextRange_Release(head);
}

static void check_hits(HWND window, IUIAutomationTextPattern* pattern)
{
	static const int probes[] = {A, GIMEL, BET, ALEPH, D};
	for (size_t i = 0; i < sizeof(probes) / sizeof(probes[0]); ++i) {
		int j = probes[i], rtl = j >= ALEPH && j <= GIMEL;
		for (int right = 0; right <= 1; ++right) {
			/* Quarter points avoid hit ties. In RTL the leading edge is at the right. */
			span s = expected[j];
			POINT hit = {(LONG)lround(screen_x + s.left + (s.right - s.left) * (right ? 0.75 : 0.25)),
				(LONG)lround(screen_y)};
			int want = (right == rtl) ? glyph[j].start : glyph[j].end;
			IUIAutomationTextRange *point = NULL, *selected;
			char label[128];
			HR(IUIAutomationTextPattern_RangeFromPoint(pattern, hit, &point));
			CHECK(point, "RangeFromPoint returns a range at an interior quarter point");
			if (!point) continue;
			check_text(point, L"", "RangeFromPoint returns a degenerate text range");
			SendMessageW(window, PROBE_SET_SELECTION, 0, glyph[D].end);
			HR(IUIAutomationTextRange_Select(point));
			selection uia = get_native_selection(window);
			snprintf(label, sizeof(label), "RangeFromPoint %s %s quarter: native bytes [%d,%d), expected [%d,%d)",
				glyph[j].name, right ? "right" : "left", uia.start, uia.end, want, want);
			CHECK(uia.start == want && uia.end == want, label);
			if (j == BET) {
				selected = get_selection(pattern);
				if (selected) {
					BOOL equal = FALSE;
					HR(IUIAutomationTextRange_Compare(selected, point, &equal));
					CHECK(equal, "GetSelection round-trips the UIA point caret");
					IUIAutomationTextRange_Release(selected);
				}
			}
			IUIAutomationTextRange_Release(point);
		}
	}
}

static void check_clipped_visible(HWND window, IUIAutomationTextPattern* pattern)
{
	static const wchar_t* const want[] = {L"AB ", L"\x05d1\x05d2"};
	IUIAutomationTextRangeArray* ranges = NULL;
	int count = 0;
	/* The clip intersects bet but excludes aleph and the entire right Latin run. */
	LONG edge = (LONG)lround(line_x + (expected[BET].left + expected[BET].right) * 0.5);
	SendMessageW(window, PROBE_CLIP, edge, 0);
	HR(IUIAutomationTextPattern_GetVisibleRanges(pattern, &ranges));
	if (ranges) HR(IUIAutomationTextRangeArray_get_Length(ranges, &count));
	printf("GetVisibleRanges: %d range(s) clipped at x=%.2f from line origin\n", count, edge - line_x);
	CHECK(count == 2, "clipping through bet returns two disjoint logical visible ranges");
	for (int i = 0; i < count && i < 2; ++i) {
		IUIAutomationTextRange* range = NULL;
		HR(IUIAutomationTextRangeArray_GetElement(ranges, i, &range));
		CHECK(range, "GetVisibleRanges entry is a text range");
		if (range) {
			check_text(range, want[i], i == 0 ? "visible range 0 is AB + space" :
				"visible range 1 is bet/gimel in logical order, without aleph");
			IUIAutomationTextRange_Release(range);
		}
	}
	if (ranges) IUIAutomationTextRangeArray_Release(ranges);
	SendMessageW(window, PROBE_CLIP, WIDTH, 0);
}

static void check_visual_arrows(HWND window)
{
	static const struct {
		int key, at, cell;
	} steps[] = {
		{0, 7, BET},
		{XUI_KEY_RIGHT, 5, ALEPH},
		{XUI_KEY_LEFT, 7, BET},
		{XUI_KEY_LEFT, 9, GIMEL},
		{XUI_KEY_RIGHT, 7, BET}
	};
	SendMessageW(window, PROBE_SET_SELECTION, 7, 7);
	for (size_t i = 0; i < sizeof(steps) / sizeof(steps[0]); ++i) {
		const char* name = !steps[i].key ? "seed" : steps[i].key == XUI_KEY_RIGHT ? "Right" : "Left";
		double want_x = expected[steps[i].cell].left;
		caret actual = {0};
		char label[128];
		SendMessageW(window, PROBE_KEY_CARET, steps[i].key, (LPARAM)&actual);
		double x = actual.rect.fX - line_x;
		printf("caret %-5s: UTF-8 [%d,%d) x=%.2f (want %d at %.2f)\n", name,
			actual.bytes.start, actual.bytes.end, x, steps[i].at, want_x);
		snprintf(label, sizeof(label), "%s step %zu moves to UTF-8 caret %d", name, i, steps[i].at);
		CHECK(actual.bytes.start == steps[i].at && actual.bytes.end == steps[i].at, label);
		snprintf(label, sizeof(label), "%s step %zu places caret at physical x=%.2f", name, i, want_x);
		CHECK(actual.rect.fH > 0 && fabs(x - want_x) <= 2.0, label);
	}
}

static void check_point_caret_affinity(HWND window, IUIAutomationTextPattern* pattern)
{
	static const struct {
		int glyph, at;
		bool right;
	} probes[] = {{SPACE_1, 3, true}, {ALEPH, 3, true}, {GIMEL, 9, false}, {SPACE_2, 9, false}};
	for (size_t i = 0; i < sizeof(probes) / sizeof(probes[0]); ++i) {
		span s = expected[probes[i].glyph];
		double edge = probes[i].right ? s.right : s.left;
		POINT where = {(LONG)lround(screen_x + s.left + (s.right - s.left) * (probes[i].right ? .75 : .25)),
			(LONG)lround(screen_y)};
		IUIAutomationTextRange* point = NULL;
		caret actual = {0};
		HR(IUIAutomationTextPattern_RangeFromPoint(pattern, where, &point));
		REQUIRE(point);
		HR(IUIAutomationTextRange_Select(point));
		IUIAutomationTextRange_Release(point);
		SendMessageW(window, PROBE_KEY_CARET, 0, (LPARAM)&actual);
		double x = actual.rect.fX - line_x;
		printf("affinity %-7s: byte %d x=%.2f (want %d at %.2f)\n", glyph[probes[i].glyph].name,
			actual.bytes.start, x, probes[i].at, edge);
		CHECK(actual.bytes.start == probes[i].at && actual.bytes.end == probes[i].at, "point caret keeps logical offset");
		CHECK(actual.rect.fH > 0 && fabs(x - edge) <= 2.0, "point caret keeps the hit side of a bidi boundary");
	}
}

static void check_edit_caret(HWND window, const char* step, int at, double want_x)
{
	caret actual = {0};
	SendMessageW(window, PROBE_KEY_CARET, 0, (LPARAM)&actual);
	double x = actual.rect.fX - line_x;
	printf("edit %-22s: byte %d x=%.2f (want %d at %.2f)\n", step, actual.bytes.end, x, at, want_x);
	CHECK(actual.bytes.start == at && actual.bytes.end == at, step);
	CHECK(actual.rect.fH > 0 && fabs(x - want_x) <= 2.0, step);
}

static void check_edit_affinity(HWND window, IUIAutomationTextPattern* pattern, IUIAutomationTextRange* document)
{
	double left = expected[GIMEL].left, right = expected[SPACE_2].left;
	ime_calls before, moved, stayed;
	SendMessageW(window, PROBE_SET_SELECTION, 9, 9);
	check_edit_caret(window, "typing seed on right", 9, right);
	SendMessageW(window, PROBE_IME_CALLS, 0, (LPARAM)&before);
	SendMessageW(window, PROBE_TYPE, 0x05d3, 0);
	check_edit_caret(window, "after typing dalet", 11, left);
	SendMessageW(window, PROBE_IME_CALLS, 0, (LPARAM)&moved);
	check_text(document, L"AB \x05d0\x05d1\x05d2\x05d3 CD", "dalet inserted at logical boundary");
	SendMessageW(window, PROBE_TYPE, 0x05d4, 0);
	check_edit_caret(window, "after typing he", 13, left);
	SendMessageW(window, PROBE_IME_CALLS, 0, (LPARAM)&stayed);
	CHECK(before.enabled == moved.enabled && moved.enabled == stayed.enabled, "typing does not restart the IME owner");
	CHECK(moved.rect == before.rect + 1 && stayed.rect == moved.rect, "platform IME anchor updates only when it moves");
	check_text(document, L"AB \x05d0\x05d1\x05d2\x05d3\x05d4 CD", "typing stays in logical order");
	SendMessageW(window, PROBE_HISTORY, 0, 0);
	check_edit_caret(window, "undo typing group", 9, right);
	check_text(document, SAMPLE_UTF16, "undo restored original logical text");
	SendMessageW(window, PROBE_HISTORY, 1, 0);
	check_edit_caret(window, "redo typing group", 13, left);
	check_text(document, L"AB \x05d0\x05d1\x05d2\x05d3\x05d4 CD", "redo restored the typing group");
	SendMessageW(window, PROBE_HISTORY, 0, 0);

	POINT where = {(LONG)lround(screen_x + left + (expected[GIMEL].right - left) * .25), (LONG)lround(screen_y)};
	IUIAutomationTextRange* point = NULL;
	HR(IUIAutomationTextPattern_RangeFromPoint(pattern, where, &point));
	REQUIRE(point);
	HR(IUIAutomationTextRange_Select(point));
	IUIAutomationTextRange_Release(point);
	check_edit_caret(window, "IME seed on left", 9, left);
	SendMessageW(window, PROBE_IME_TEXT, TRUE, 0);
	check_edit_caret(window, "IME preedit", 9, left);
	SendMessageW(window, PROBE_IME_TEXT, FALSE, 0);
	check_edit_caret(window, "after IME commit", 11, left);
	check_text(document, L"AB \x05d0\x05d1\x05d2\x05d3 CD", "IME committed logical text");
	SendMessageW(window, PROBE_HISTORY, 0, 0);
	check_edit_caret(window, "undo IME commit", 9, left);
	check_text(document, SAMPLE_UTF16, "undo restored text and preedit origin");
	SendMessageW(window, PROBE_HISTORY, 1, 0);
	check_edit_caret(window, "redo IME commit", 11, left);
	check_text(document, L"AB \x05d0\x05d1\x05d2\x05d3 CD", "redo restored committed text");
}

static DWORD WINAPI client_thread(void* arg)
{
	HWND window = arg;
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *edit = NULL;
	IUIAutomationCondition* condition = NULL;
	IUIAutomationTextPattern* pattern = NULL;
	IUIAutomationTextRange* document = NULL;
	VARIANT name;
	enum SupportedTextSelection supported;

	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER,
		&IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	VariantInit(&name);
	V_VT(&name) = VT_BSTR;
	V_BSTR(&name) = SysAllocString(INPUT_NAME);
	REQUIRE(V_BSTR(&name));
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, name, &condition));
	HR(VariantClear(&name));
	HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, condition, &edit));
	REQUIRE(edit);
	HR(IUIAutomationElement_GetCurrentPatternAs(edit, UIA_TextPatternId,
		&IID_IUIAutomationTextPattern, (void**)&pattern));
	REQUIRE(pattern);
	HR(IUIAutomationTextPattern_get_SupportedTextSelection(pattern, &supported));
	CHECK(supported == SupportedTextSelection_Single, "BASIC Input supports single text selection");
	HR(IUIAutomationTextPattern_get_DocumentRange(pattern, &document));
	REQUIRE(document);
	check_text(document, SAMPLE_UTF16, "DocumentRange returns logical UTF-16");
	check_geometry(document);
	check_head(window, pattern, document);
	check_hits(window, pattern);
	check_clipped_visible(window, pattern);
	check_visual_arrows(window);
	check_point_caret_affinity(window, pattern);
	check_edit_affinity(window, pattern, document);
	IUIAutomationTextRange_Release(document);
	IUIAutomationTextPattern_Release(pattern);
	IUIAutomationElement_Release(edit);
	IUIAutomationCondition_Release(condition);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return 0;
}

int main(int argc, char** argv)
{
	WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.Input.Bidi.Probe"};
	HDESK original = GetThreadDesktop(GetCurrentThreadId()), desktop;
	wchar_t desktop_name[64];
	char font_path[MAX_PATH];
	xui_context_desc_t ui = {0};
	xui_proxy_t proxy = xuiProxyXge();
	xui_font font = NULL;
	xui_widget root = NULL;
	HWND window;
	HANDLE thread;
	MSG msg;
	POINT origin = {0, 0};
	DWORD result;
	ULONGLONG started, elapsed;
	xui_input_desc_t input = {.iSize = sizeof(input), .sText = SAMPLE_UTF8, .iTextAlign = XUI_TEXT_ALIGN_LEFT};

	setvbuf(stdout, NULL, _IONBF, 0);
	setvbuf(stderr, NULL, _IONBF, 0);
	REQUIRE(argc <= 2);
	const char* windir = getenv("WINDIR");
	REQUIRE(argc == 2 || windir);
	int font_len = argc == 2 ? snprintf(font_path, sizeof(font_path), "%s", argv[1]) :
		snprintf(font_path, sizeof(font_path), "%s\\Fonts\\arial.ttf", windir);
	REQUIRE(font_len > 0 && (size_t)font_len < sizeof(font_path));
	REQUIRE(GetFileAttributesA(font_path) != INVALID_FILE_ATTRIBUTES);
	swprintf(desktop_name, sizeof(desktop_name) / sizeof(desktop_name[0]),
		L"XUI-Input-Bidi-%lu", GetCurrentProcessId());
	desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	REQUIRE(desktop && SetThreadDesktop(desktop));
	REQUIRE(ImmDisableIME(0));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	REQUIRE(RegisterClassW(&wc));
	window = CreateWindowW(wc.lpszClassName, L"XUI Input bidi probe", WS_POPUP,
		32, 48, WIDTH, HEIGHT, NULL, NULL, wc.hInstance, NULL);
	REQUIRE(window && ClientToScreen(window, &origin));
	ShowWindow(window, SW_SHOWNOACTIVATE);

	measure_font(font_path);
	xuiContextDescDefault(&ui);
	ui.iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED;
	STATUS(xuiCreateEx(&ui, &context));
	proxy.imeSetEnabled = no_platform_ime;
	proxy.imeSetCandidateRect = no_platform_ime_rect;
	STATUS(xuiSetProxy(context, &proxy));
	STATUS(proxy.fontLoadFile(&proxy, &font, font_path, FONT_PX, XUI_FONT_FORMAT_TTF));
	STATUS(xuiSetDefaultFont(context, font));
	STATUS(xuiSetViewportSize(context, WIDTH, HEIGHT));
	STATUS(xuiWidgetCreate(context, &root));
	STATUS(xuiSetRootWidget(context, root));
	STATUS(xuiWidgetCreate(context, &clip));
	STATUS(xuiWidgetAddChild(root, clip));
	STATUS(xuiWidgetSetRect(clip, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	STATUS(xuiWidgetSetOverflow(clip, XUI_OVERFLOW_CLIP));
	STATUS(xuiInputCreate(context, &field, &input));
	STATUS(xuiWidgetAddChild(clip, field));
	STATUS(xuiWidgetSetRect(field, (xui_rect_t){24, 20, 350, 56}));
	STATUS(xuiWidgetSetAccessibleName(field, "Round86 BASIC Input bidi"));
	STATUS(xuiLayout(context));
	STATUS(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	xui_rect_t content = xuiWidgetGetContentRect(field);
	xui_rect_t world = xuiWidgetGetWorldRect(field);
	line_x = world.fX + content.fX;
	screen_x = origin.x + line_x;
	screen_y = origin.y + world.fY + content.fY + content.fH * 0.5;
	REQUIRE(content.fW > expected[D].right + 8.0 && content.fH > 0);
	printf("Screen line origin x=%.2f, hit row y=%.2f (private unswitched desktop)\n", screen_x, screen_y);

	started = GetTickCount64();
	thread = CreateThread(NULL, 0, client_thread, window, 0, NULL);
	REQUIRE(thread);
	while ((result = MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT)) != WAIT_OBJECT_0) {
		REQUIRE((result == WAIT_OBJECT_0 + 1 || result == WAIT_TIMEOUT) && GetTickCount64() - started < 15000);
		while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
	}
	REQUIRE(GetExitCodeThread(thread, &result) && result == 0);
	elapsed = GetTickCount64() - started;
	CloseHandle(thread);
	xuiDestroy(context);
	proxy.fontDestroy(&proxy, font);
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	REQUIRE(SetThreadDesktop(original));
	CloseDesktop(desktop);
	printf("Input bidi: %d checks, %d failures (UIA phase %llu ms; not a benchmark)\n",
		checks, failures, (unsigned long long)elapsed);
	return failures != 0;
}
