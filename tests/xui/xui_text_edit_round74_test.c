#include "xui.h"
#include "xui_test_proxy.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct fixture_t {
	xui_test_proxy_state_t proxy;
	xui_context context;
	xui_widget edit;
	xui_font font;
} fixture_t;

static int failures, setup_failed;

#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr) do { if (!(expr)) { \
	fprintf(stderr, "TextEdit line %d: %s\n", __LINE__, #expr); ++failures; \
} } while (0)
#define REQUIRE(expr) do { if (!(expr)) { \
	fprintf(stderr, "TextEdit setup/dispatch line %d: %s\n", __LINE__, #expr); setup_failed = 1; goto cleanup; \
} } while (0)

static int key(fixture_t* f, int code, unsigned modifiers)
{
	return OK(xuiInputKeyDown(f->context, code, modifiers)) &&
		OK(xuiInputKeyUp(f->context, code, modifiers)) && OK(xuiDispatchPendingEvents(f->context));
}

static int ime(fixture_t* f, const char* text, int active)
{
	const int size = (int)strlen(text);
	const xui_ime_composition_t composition = {.iSize = sizeof(composition), .sText = text,
		.iTextSize = size, .bActive = active, .iCursor = size,
		.iSelectionStart = size, .iSelectionEnd = size};
	return OK(xuiInputImeCompositionEx(f->context, &composition)) && OK(xuiDispatchPendingEvents(f->context));
}

static int near(float a, float b)
{
	return fabsf(a - b) < 0.6f;
}

static void sample(fixture_t* f, const char* step, int first, int last,
	float doc_x, float doc_y, int scrolled)
{
	int start = -1, end = -1;
	float sx = 0.0f, sy = 0.0f;
	xui_rect_t caret = xuiTextEditGetCursorRect(f->edit);
	xui_rect_t area = xuiTextEditGetTextRect(f->edit);
	xui_rect_t world = xuiWidgetGetWorldRect(f->edit);
	xui_rect_t candidate = xuiGetImeCandidateRect(f->context);
	CHECK(OK(xuiTextEditGetSelection(f->edit, &start, &end)) && OK(xuiTextEditGetScroll(f->edit, &sx, &sy)));
	printf("%s: selection=[%d,%d] caret=(%d,%d) scroll=(%.0f,%.0f) doc=(%.0f,%.0f) expected=[%d,%d] at (%.0f,%.0f)\n",
		step, start, end, caret.fX, caret.fY, sx, sy, caret.fX + sx, caret.fY + sy, first, last, doc_x, doc_y);
	fflush(stdout);
	CHECK(start == first && end == last);
	CHECK(near(caret.fX + sx, doc_x) && near(caret.fY + sy, doc_y));
	CHECK(caret.fH > 0 && caret.fY >= area.fY && caret.fY + caret.fH <= area.fY + area.fH &&
		caret.fX >= area.fX && caret.fX + caret.fW <= area.fX + area.fW);
	CHECK(sx == 0.0f && ((sy > 0.0f) == scrolled));
	CHECK(xuiHasImeCandidateRect(f->context) && near(candidate.fX, world.fX + caret.fX) &&
		near(candidate.fY, world.fY + caret.fY));
}

int main(void)
{
	static const char text[] = "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz\nlast";
	fixture_t f = {0};
	xui_widget root = NULL;
	xui_text_layout layout = NULL;
	xui_scroll_model_t scroll;
	xui_text_line_t rows[4];
	char replaced[sizeof(text)];
	int start = -1, end = -1;
	xui_context_desc_t context = {.iSize = sizeof(context), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_text_edit_desc_t desc = {.iSize = sizeof(desc), .sText = text, .bWordWrap = 1};
	xui_text_layout_desc_t wrap = {.iSize = sizeof(wrap), .sText = text, .iTextSize = -1,
		.fMaxHeight = XUI_LAYOUT_UNBOUNDED, .iWrapMode = XUI_TEXT_WRAP_WORD};
	xuiTestProxyInit(&f.proxy);
	REQUIRE(OK(xuiCreateEx(&context, &f.context)) && OK(xuiSetProxy(f.context, &f.proxy.tProxy)) &&
		OK(f.proxy.tProxy.fontLoadFile(&f.proxy.tProxy, &f.font, "test.ttf", 14.0f, 0)));
	desc.pFont = wrap.pFont = f.font;
	REQUIRE(OK(xuiWidgetCreate(f.context, &root)) && OK(xuiSetRootWidget(f.context, root)) &&
		OK(xuiInputViewport(f.context, 340, 220)) && OK(xuiWidgetSetRect(root, (xui_rect_t){0, 0, 340, 220})) &&
		OK(xuiTextEditCreate(f.context, &f.edit, &desc)) && OK(xuiWidgetAddChild(root, f.edit)) &&
		OK(xuiWidgetSetRect(f.edit, (xui_rect_t){11, 19, 210, 110})) && OK(xuiLayout(f.context)) &&
		OK(xuiSetFocusWidget(f.context, f.edit)) && OK(xuiDispatchPendingEvents(f.context)) && OK(xuiUpdate(f.context, 0)) &&
		OK(xuiTextEditSetSelection(f.edit, 0, 0)));
	const int wide_rows = xuiTextEditGetLineCount(f.edit);
	xui_rect_t origin = xuiTextEditGetCursorRect(f.edit);
	const float row = origin.fH + 4.0f;

	/* Resize without a layout/update pass, then send keys to the same focused editor. */
	xui_rect_t narrow = {11, 19, 106, 38};
	REQUIRE(OK(xuiWidgetSetRect(f.edit, narrow)) && key(&f, XUI_KEY_DOWN, 0) &&
		OK(xuiTextEditGetScrollSnapshot(f.edit, &scroll)));
	xui_rect_t viewport = xuiScrollModelGetViewport(&scroll);
	wrap.fMaxWidth = viewport.fW;
	REQUIRE(wrap.fMaxWidth > 16 && OK(xuiTextLayoutCreate(f.context, &layout, &wrap)) &&
		xuiTextLayoutGetLineCount(layout) > wide_rows && row > 4);
	for (int i = 0; i < 4; ++i) REQUIRE(OK(xuiTextLayoutGetLine(layout, i, &rows[i])) && rows[i].iTextSize > 1);
	for (int i = 1; i < 4; ++i) REQUIRE(rows[i-1].iTextOffset + rows[i-1].iTextSize == rows[i].iTextOffset);
	REQUIRE(viewport.fH >= row && viewport.fH < 2 * row && rows[1].fW + 1 <= wrap.fMaxWidth);
	printf("wrap fixture: wide=%d narrow=%d viewport=%.0fx%d row=%.0f first offsets=%d,%d,%d,%d\n",
		wide_rows, xuiTextLayoutGetLineCount(layout), wrap.fMaxWidth, viewport.fH, row,
		rows[0].iTextOffset, rows[1].iTextOffset, rows[2].iTextOffset, rows[3].iTextOffset);

	sample(&f, "Down to wrapped start", rows[1].iTextOffset, rows[1].iTextOffset, origin.fX, origin.fY + row, 1);
	REQUIRE(key(&f, XUI_KEY_PAGE_DOWN, XUI_MOD_SHIFT));
	sample(&f, "Shift+Page Down", rows[1].iTextOffset, rows[2].iTextOffset, origin.fX, origin.fY + 2 * row, 1);
	REQUIRE(key(&f, XUI_KEY_UP, XUI_MOD_SHIFT));
	sample(&f, "Shift+Up back to anchor", rows[1].iTextOffset, rows[1].iTextOffset, origin.fX, origin.fY + row, 1);
	REQUIRE(key(&f, XUI_KEY_END, 0));
	sample(&f, "End of same visual row", rows[2].iTextOffset, rows[2].iTextOffset,
		origin.fX + rows[1].fW, origin.fY + row, 1);
	REQUIRE(key(&f, XUI_KEY_HOME, 0));
	sample(&f, "Home of same visual row", rows[1].iTextOffset, rows[1].iTextOffset, origin.fX, origin.fY + row, 1);
	REQUIRE(key(&f, XUI_KEY_HOME, XUI_MOD_SHIFT));
	sample(&f, "Shift+Home at visual start", rows[1].iTextOffset, rows[1].iTextOffset, origin.fX, origin.fY + row, 1);
	REQUIRE(key(&f, XUI_KEY_UP, 0));
	sample(&f, "Up to first row", 0, 0, origin.fX, origin.fY, 0);

	/* Start inside a wrapped row, then select back to its visual start and replace via IME. */
	const int boundary = rows[1].iTextOffset;
	REQUIRE(OK(xuiTextEditSetSelection(f.edit, boundary + 1, boundary + 1)) && key(&f, XUI_KEY_HOME, XUI_MOD_SHIFT));
	sample(&f, "Backward selection to wrapped start", boundary, boundary + 1, origin.fX, origin.fY + row, 1);
	/* The preedit ends at the next shared offset, on the trailing side of its row. */
	char preedit[sizeof(text)];
	memset(preedit, 'x', (size_t)rows[1].iTextSize);
	preedit[rows[1].iTextSize] = '\0';
	REQUIRE(ime(&f, preedit, 1) && OK(xuiUpdate(f.context, 0)));
	xui_rect_t composed = xuiGetImeCandidateRect(f.context);
	xui_rect_t world = xuiWidgetGetWorldRect(f.edit);
	float sy = 0.0f;
	REQUIRE(OK(xuiTextEditGetScroll(f.edit, NULL, &sy)));
	printf("Active preedit: candidate local=(%d,%d) docY=%.0f\n", composed.fX - world.fX,
		composed.fY - world.fY, composed.fY - world.fY + sy);
	CHECK(xuiHasImeCandidateRect(f.context) && near(composed.fX - world.fX, origin.fX + rows[1].fW) &&
		near(composed.fY - world.fY + sy, origin.fY + row));
	CHECK(!strcmp(xuiTextEditGetText(f.edit), text) &&
		OK(xuiTextEditGetSelection(f.edit, &start, &end)) && start == boundary && end == boundary + 1);
	REQUIRE(ime(&f, "", 0) && OK(xuiUpdate(f.context, 0)));
	sample(&f, "Cancelled preedit restores document caret", boundary, boundary + 1, origin.fX, origin.fY + row, 1);
	REQUIRE(ime(&f, "X", 1) && ime(&f, "X", 0));
	memcpy(replaced, text, sizeof(text));
	replaced[boundary] = 'X';
	CHECK(!strcmp(xuiTextEditGetText(f.edit), replaced) && xuiTextEditCanUndo(f.edit));
	CHECK(OK(xuiTextEditUndo(f.edit)) && !strcmp(xuiTextEditGetText(f.edit), text));
	CHECK(OK(xuiTextEditGetSelection(f.edit, &start, &end)) && start == boundary && end == boundary + 1);
cleanup:
	if (layout) xuiTextLayoutDestroy(layout);
	if (f.context) xuiDestroy(f.context);
	if (f.font) f.proxy.tProxy.fontDestroy(&f.proxy.tProxy, f.font);
	printf("TextEdit Round 74: %d failures, setup=%s\n", failures, setup_failed ? "failed" : "ok");
	return setup_failed ? 1 : failures ? 2 : 0;
}
