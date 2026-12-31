#include "xui.h"
#include "xui_test_recorder.h"

#include <stdio.h>
#include <string.h>

#define CHECK(test) do { \
	if (!(test)) { fprintf(stderr, "inlay test line %d: %s\n", __LINE__, #test); return 1; } \
} while (0)
#define OK(test) ((test) == XUI_OK)

enum { FIRST, SECOND, UNICODE, HIDDEN, END, GHOST, SUFFIX, TAB_MARK, PROBE_COUNT };
static const char* const labels[] = {": int", ": u8", ": type", ": hidden", ": end", "ghost", "xyz", ">"};
static xui_draw_text_proc baseDraw;
static xui_draw_text_spans_proc baseSpans;
static xui_text_measure_proc baseMeasure;
static xui_rect_t boxes[PROBE_COUNT];
static int painted[PROBE_COUNT];
static int measured[PROBE_COUNT];

static int targetLabel(const xui_text_item_t* item)
{
	if (item == NULL || item->sText == NULL) return -1;
	size_t length = item->iTextSize < 0 ? strlen(item->sText) : (size_t)item->iTextSize;
	for (int i = 0; i < PROBE_COUNT; ++i)
		if (strlen(labels[i]) == length && memcmp(item->sText, labels[i], length) == 0) return i;
	return -1;
}

static void capture(const xui_text_item_t* item, xui_rect_t box)
{
	int index = targetLabel(item);
	if (index >= 0) {
		boxes[index] = box;
		painted[index]++;
	}
}

static int measureText(xui_test_hooks proxy, const xui_text_item_t* item, xui_vec2_t* size)
{
	int index = targetLabel(item);
	if (index >= 0) measured[index]++;
	return baseMeasure(proxy, item, size);
}

static int drawText(xui_test_hooks proxy, xui_draw_context draw, const xui_text_item_t* item,
	xui_rect_t box, uint32_t color, uint32_t flags)
{
	capture(item, box);
	return baseDraw(proxy, draw, item, box, color, flags);
}

static int drawSpans(xui_test_hooks proxy, xui_draw_context draw, const xui_text_item_t* item,
	xui_rect_t box, uint32_t color, uint32_t flags, const xui_text_paint_span_t* spans, int count)
{
	capture(item, box);
	return baseSpans(proxy, draw, item, box, color, flags, spans, count);
}

static int paint(xui_context context, xui_widget editor)
{
	memset(painted, 0, sizeof(painted));
	int status = xuiWidgetInvalidate(editor, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	return status == XUI_OK ? xuiRenderPrepare(context) : status;
}

static int checkHit(xui_widget editor, xui_rect_t label, int offset)
{
	xui_code_edit_text_hit_t hit = {0};
	return OK(xuiCodeEditHitTestText(editor, label.fX + label.fW / 2.0f,
		label.fY + label.fH / 2.0f, &hit)) && hit.iByteOffset == offset &&
		!hit.bInsideText && hit.iClusterStart == offset && hit.iClusterEnd == offset;
}

int main(void)
{
	static const char text[] = "abxyz\n\xe6\x95\xb0\tvalu\ndata\n";
	xui_test_recorder_t state;
	xuiTestRecorderInit(&state);
	baseDraw = state.hooks.drawText;
	baseSpans = state.hooks.drawTextSpans;
	baseMeasure = state.hooks.textMeasure;
	state.hooks.drawText = drawText;
	state.hooks.drawTextSpans = drawSpans;
	state.hooks.textMeasure = measureText;
	xui_context context = NULL;
	xui_widget root = NULL, editor = NULL;
	xui_font font = NULL;
	CHECK(OK(xuiCreate(&context)) && OK(xuiTestRecord(context, &state.hooks)));
	CHECK(OK(xuiInputViewport(context, 500, 360)));
	CHECK(OK(state.hooks.fontLoadFile(&state.hooks, &font, "Inlay.ttf", 16, 0)));
	CHECK(OK(xuiWidgetCreate(context, &root)) && OK(xuiSetRootWidget(context, root)));
	CHECK(OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)));
	xui_code_edit_desc_t desc = {.iSize = sizeof(desc), .sText = text, .pFont = font};
	CHECK(OK(xuiCodeEditCreate(context, &editor, &desc)) && OK(xuiWidgetAddChild(root, editor)));
	CHECK(OK(xuiWidgetSetRect(editor, (xui_rect_t){0, 0, 290, 142})));
	CHECK(OK(xuiCodeEditSetDefaultMargins(editor, 0, 0, 0, 0)));
	CHECK(OK(xuiLayout(context)));
	xui_code_document document = xuiCodeEditGetDocument(editor);
	uint32_t version = xuiCodeDocumentGetVersion(document);
	xui_rect_t baseline, anchor, shifted;
	CHECK(OK(xuiCodeEditGetTextOffsetRect(editor, 3, &baseline)));
	CHECK(OK(xuiCodeEditGetTextOffsetRect(editor, 2, &anchor)));

	char first[] = ": int";
	xui_code_inlay_hint_t items[] = {
		{sizeof(items[0]), 2, first},
		{sizeof(items[0]), 2, ": u8"},
		{sizeof(items[0]), 9, ": type"},
		{sizeof(items[0]), 16, ": hidden"},
		{sizeof(items[0]), 19, ": end"},
	};
	CHECK(OK(xuiCodeEditApplyInlayHints(editor, version, items, 5)));
	first[2] = 'X';
	CHECK(OK(paint(context, editor)));
	for (int i = FIRST; i <= END; ++i) CHECK(painted[i] == 1);
	CHECK(painted[SUFFIX] == 1);
	CHECK(boxes[FIRST].fX < boxes[SECOND].fX);
	CHECK(boxes[SECOND].fX + boxes[SECOND].fW < boxes[SUFFIX].fX);
	CHECK(checkHit(editor, boxes[FIRST], 2) && checkHit(editor, boxes[SECOND], 2));
	CHECK(checkHit(editor, boxes[UNICODE], 9) && checkHit(editor, boxes[END], 19));
	CHECK(OK(xuiCodeEditGetTextOffsetRect(editor, 3, &shifted)) && shifted.fX > baseline.fX + 40);
	CHECK(OK(xuiCodeEditGetTextOffsetRect(editor, 2, &shifted)) && shifted.fX == anchor.fX);
	CHECK(xuiCodeDocumentGetVersion(document) == version && !strcmp(xuiCodeEditGetText(editor), text));

	first[2] = 'i';
	memset(measured, 0, sizeof(measured));
	CHECK(OK(xuiCodeEditApplyInlayHints(editor, version, items, 5)) && OK(paint(context, editor)));
	for (int i = FIRST; i <= END; ++i) CHECK(!measured[i] && painted[i] == 1);
	xui_code_inlay_hint_t reduced[] = {items[0], items[1], items[3], items[4]};
	CHECK(OK(xuiCodeEditApplyInlayHints(editor, version, reduced, 4)) && OK(paint(context, editor)));
	CHECK(!painted[UNICODE] && painted[END] == 1);
	CHECK(!measured[FIRST] && !measured[SECOND] && !measured[HIDDEN] && !measured[END]);
	CHECK(OK(xuiCodeEditApplyInlayHints(editor, version, items, 5)) && OK(paint(context, editor)));
	CHECK(measured[UNICODE] == 1 && painted[UNICODE] == 1 && painted[END] == 1);
	CHECK(!measured[FIRST] && !measured[SECOND] && !measured[HIDDEN] && !measured[END]);

	xui_code_inlay_hint_t invalid = {sizeof(invalid), 7, ": bad"};
	CHECK(xuiCodeEditApplyInlayHints(editor, version, &invalid, 1) == XUI_ERROR_INVALID_ARGUMENT);
	invalid.iOffset = 2;
	invalid.sLabel = "bad\nlabel";
	CHECK(xuiCodeEditApplyInlayHints(editor, version, &invalid, 1) == XUI_ERROR_INVALID_ARGUMENT);
	CHECK(xuiCodeEditApplyInlayHints(editor, version + 1, NULL, 0) == XUI_ERROR_INVALID_STATE);
	CHECK(OK(paint(context, editor)) && painted[FIRST] == 1 && painted[END] == 1);
	CHECK(OK(xuiSetFocusWidget(context, editor)) && OK(xuiEditSetSelection(editor, 2, 2)));
	CHECK(OK(xuiCodeEditSetInlineCompletion(editor, 2, "ghost")));
	CHECK(OK(paint(context, editor)) && painted[GHOST] == 1);
	CHECK(boxes[GHOST].fX >= boxes[SECOND].fX + boxes[SECOND].fW);
	CHECK(OK(xuiCodeEditClearInlineCompletion(editor)));

	xui_code_fold_range_t fold = {.iSize = sizeof(fold), .iStartLine = 1, .iEndLine = 2,
		.iFlags = XUI_CODE_FOLD_HEADER | XUI_CODE_FOLD_COLLAPSED};
	xui_code_fold_state folds = xuiCodeEditGetFoldState(editor);
	CHECK(OK(xuiCodeFoldStateSetRanges(folds, &fold, 1)));
	CHECK(OK(paint(context, editor)) && painted[UNICODE] == 1 && !painted[HIDDEN] && !painted[END]);
	CHECK(OK(xuiCodeFoldStateSetRanges(folds, NULL, 0)));

	CHECK(OK(xuiWidgetSetRect(editor, (xui_rect_t){0, 0, 108, 142})));
	CHECK(OK(xuiLayout(context)) && OK(xuiCodeEditSetWordWrap(editor, 1)));
	CHECK(OK(paint(context, editor)) && painted[FIRST] == 1 && painted[SECOND] == 1);
	CHECK(boxes[FIRST].fY > anchor.fY && checkHit(editor, boxes[FIRST], 2));
	CHECK(OK(xuiCodeEditGetTextOffsetRect(editor, 3, &shifted)) && shifted.fY >= boxes[FIRST].fY);

	CHECK(OK(xuiCodeEditSetWordWrap(editor, 0)));
	CHECK(OK(xuiCodeEditSetScroll(editor, 1000.0f, 0.0f)));
	float scroll = 0.0f;
	CHECK(OK(xuiCodeEditGetScroll(editor, &scroll, NULL)) && scroll > 0.0f);
	CHECK(OK(paint(context, editor)) && painted[SECOND] == 1 && checkHit(editor, boxes[SECOND], 2));

	CHECK(OK(xuiCodeDocumentReplace(document, 2, 2, "!")));
	CHECK(xuiCodeEditApplyInlayHints(editor, version, items, 5) == XUI_ERROR_INVALID_STATE);
	CHECK(OK(paint(context, editor)) && !painted[FIRST] && !painted[END]);
	CHECK(OK(xuiCodeEditGetScroll(editor, &scroll, NULL)) && scroll == 0.0f);
	CHECK(OK(xuiEditUndo(editor)) && !strcmp(xuiCodeEditGetText(editor), text));
	CHECK(OK(paint(context, editor)) && !painted[FIRST]);

	/* A hint before a tab shifts its start but the right edge stays on a tab stop. */
	CHECK(OK(xuiWidgetSetRect(editor, (xui_rect_t){0, 0, 290, 142})));
	CHECK(OK(xuiCodeEditSetText(editor, "a\txyz")));
	xui_code_inlay_hint_t hint = {sizeof(hint), 0, ": int"};
	CHECK(OK(xuiCodeEditApplyInlayHints(editor, xuiCodeDocumentGetVersion(document), &hint, 1)));
	CHECK(OK(xuiCodeEditSetDisplayOptions(editor, XUI_CODE_EDIT_SHOW_WHITESPACE)));
	CHECK(OK(xuiLayout(context)) && OK(paint(context, editor)) && painted[TAB_MARK] == 1);
	CHECK(OK(xuiCodeEditGetTextOffsetRect(editor, 1, &anchor)));
	CHECK(OK(xuiCodeEditGetTextOffsetRect(editor, 2, &shifted)));
	CHECK(boxes[TAB_MARK].fX == anchor.fX && boxes[TAB_MARK].fX + boxes[TAB_MARK].fW == shifted.fX);

	xuiDestroy(context);
	state.hooks.fontDestroy(&state.hooks, font);
	puts("CodeEdit inlay geometry, cache reuse, hint lifetime, folding, wrapping and scrolling passed");
	return 0;
}
