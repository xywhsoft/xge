#include "xui.h"
#include "xui_test_recorder.h"

#include <stdio.h>
#include <string.h>

#define CHECK(expression) do { \
	if (!(expression)) { \
		fprintf(stderr, "viewport check failed on line %d: %s\n", __LINE__, #expression); \
		return 1; \
	} \
} while (0)
#define OK(expression) ((expression) == XUI_OK)

static int expectRange(xui_code_range_t range, int first, int end)
{
	return range.iStart == first && range.iEnd == end;
}

typedef struct viewport_paint_probe {
	uint32_t lines;
	int calls;
} viewport_paint_probe;

static int readFromPaint(xui_widget widget, int margin, int line,
	xui_draw_context draw, xui_rect_t rect, void* user)
{
	(void)margin;
	(void)draw;
	(void)rect;
	viewport_paint_probe* probe = user;
	int count = -1;
	if (line < 0 || line >= 32 ||
	    xuiCodeEditGetVisibleLineRanges(widget, NULL, 0, &count, NULL) != XUI_ERROR_BUSY || count != -1)
		return XUI_ERROR_INVALID_STATE;
	probe->lines |= UINT32_C(1) << line;
	++probe->calls;
	return XUI_OK;
}

int main(void)
{
	static const char text[] =
		"row 0\nrow 1\nrow 2\nrow 3\nrow 4\nrow 5\nrow 6\nrow 7\n"
		"row 8\nrow 9\nrow 10\nrow 11\nrow 12\nrow 13\nrow 14\nrow 15\n";
	xui_test_recorder_t proxy;
	xuiTestRecorderInit(&proxy);
	xui_context context = NULL;
	xui_widget root = NULL, editor = NULL;
	xui_font font = NULL;
	CHECK(OK(xuiCreate(&context)));
	CHECK(OK(xuiTestRecord(context, &proxy.hooks)));
	CHECK(OK(xuiInputViewport(context, 640, 480)));
	CHECK(OK(proxy.hooks.fontLoadFile(&proxy.hooks, &font, "Viewport.ttf", 16, 0)));
	CHECK(OK(xuiWidgetCreate(context, &root)) && OK(xuiSetRootWidget(context, root)));
	CHECK(OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)));
	xui_code_edit_desc_t desc = {.iSize = sizeof(desc), .sText = text, .pFont = font};
	CHECK(OK(xuiCodeEditCreate(context, &editor, &desc)));
	CHECK(OK(xuiWidgetAddChild(root, editor)));
	CHECK(OK(xuiWidgetSetRect(editor, (xui_rect_t){25, 37, 260, 132})));
	CHECK(OK(xuiWidgetSetPadding(editor, (xui_thickness_t){7, 5, 11, 9})));
	CHECK(OK(xuiLayout(context)));
	CHECK(OK(xuiCodeEditSetDefaultMargins(editor, 0, 0, 0, 0)));
	xui_code_document doc = xuiCodeEditGetDocument(editor);
	xui_code_range_t ranges[8] = {{-1, -1}};
	int count = -1;
	uint32_t version = 0;
	xui_rect_t rowZero, rowOne;
	CHECK(xuiCodeEditGetVisibleLineRanges(editor, NULL, 1, &count, NULL) == XUI_ERROR_INVALID_ARGUMENT);
	CHECK(xuiCodeEditGetVisibleLineRanges(editor, NULL, 0, NULL, NULL) == XUI_ERROR_INVALID_ARGUMENT);
	CHECK(OK(xuiCodeEditGetVisibleLineRanges(editor, ranges, 8, &count, &version)));
	CHECK(count == 1 && ranges[0].iStart == 0 && ranges[0].iEnd > 4 && ranges[0].iEnd < 16);
	CHECK(version == xuiCodeDocumentGetVersion(doc));
	CHECK(OK(xuiCodeEditGetTextOffsetRect(editor, 0, &rowZero)));
	CHECK(OK(xuiCodeEditGetTextOffsetRect(editor, 6, &rowOne)));
	float lineHeight = rowOne.fY - rowZero.fY;
	CHECK(lineHeight > 0.0f);
	CHECK(OK(xuiCodeEditSetScroll(editor, 0.0f, 4.0f + 2.5f * lineHeight)));
	CHECK(OK(xuiCodeEditGetVisibleLineRanges(editor, ranges, 8, &count, NULL)));
	CHECK(count == 1 && ranges[0].iStart == 2);

	xui_code_fold_range_t fold = {.iSize = sizeof(fold), .iStartLine = 1, .iEndLine = 4,
		.iFlags = XUI_CODE_FOLD_HEADER | XUI_CODE_FOLD_COLLAPSED};
	xui_code_fold_state folds = xuiCodeEditGetFoldState(editor);
	CHECK(OK(xuiCodeFoldStateSetRanges(folds, &fold, 1)));
	CHECK(OK(xuiCodeEditSetScroll(editor, 0.0f, 0.0f)));
	CHECK(OK(xuiCodeEditGetVisibleLineRanges(editor, NULL, 0, &count, NULL)) && count == 2);
	CHECK(OK(xuiCodeEditGetVisibleLineRanges(editor, ranges, 1, &count, &version)));
	CHECK(count == 2 && expectRange(ranges[0], 0, 2));
	CHECK(OK(xuiCodeEditGetVisibleLineRanges(editor, ranges, 8, &count, NULL)));
	CHECK(count == 2 && expectRange(ranges[0], 0, 2) && ranges[1].iStart == 5);

	CHECK(OK(xuiCodeFoldStateSetRanges(folds, NULL, 0)));
	CHECK(OK(xuiEditSetSelection(editor, 0, 0)));
	CHECK(OK(xuiCodeEditSetInlineCompletion(editor, 0, "hint\na\nb\nc\nd\ne\nf\ng\nh\ni")));
	CHECK(OK(xuiCodeEditGetVisibleLineRanges(editor, ranges, 8, &count, NULL)));
	CHECK(count == 1 && expectRange(ranges[0], 0, 1));
	CHECK(OK(xuiCodeEditSetScroll(editor, 0.0f, 4.0f + 2.5f * lineHeight)));
	CHECK(OK(xuiCodeEditGetVisibleLineRanges(editor, ranges, 8, &count, NULL)));
	CHECK(count == 0);
	CHECK(xuiCodeEditHasInlineCompletion(editor));
	CHECK(!strcmp(xuiCodeEditGetText(editor), text) && xuiCodeDocumentGetVersion(doc) == version);
	CHECK(OK(xuiCodeEditClearInlineCompletion(editor)));

	xui_code_margin_model margins = xuiCodeEditGetMargins(editor);
	xui_code_margin_desc_t margin = {.iSize = sizeof(margin), .iId = 99,
		.iKind = XUI_CODE_MARGIN_CUSTOM, .fWidth = 400.0f, .iFlags = XUI_CODE_MARGIN_VISIBLE};
	CHECK(OK(xuiCodeMarginModelAdd(margins, &margin)));
	CHECK(OK(xuiCodeEditGetVisibleLineRanges(editor, ranges, 8, &count, NULL)) && count == 0);
	CHECK(OK(xuiCodeMarginModelRemove(margins, 99)));
	viewport_paint_probe paint = {0};
	margin.fWidth = 20.0f;
	margin.onRender = readFromPaint;
	margin.pUser = &paint;
	CHECK(OK(xuiCodeMarginModelAdd(margins, &margin)));
	CHECK(OK(xuiCodeFoldStateSetRanges(folds, &fold, 1)));
	CHECK(OK(xuiCodeEditSetScroll(editor, 0.0f, 0.0f)));
	CHECK(OK(xuiRenderPrepare(context)) && paint.calls > 0);
	CHECK(OK(xuiCodeEditGetVisibleLineRanges(editor, ranges, 8, &count, NULL)) && count == 2);
	uint32_t requested = 0;
	for (int run = 0; run < count; ++run)
		for (int line = ranges[run].iStart; line < ranges[run].iEnd; ++line)
			requested |= UINT32_C(1) << line;
	CHECK(requested == paint.lines);
	CHECK(OK(xuiCodeMarginModelRemove(margins, 99)));
	CHECK(OK(xuiCodeFoldStateSetRanges(folds, NULL, 0)));

	char wrapped[2048];
	size_t size = 0;
	for (int i = 0; i < 128; ++i) {
		memcpy(wrapped + size, "word ", 5);
		size += 5;
	}
	strcpy(wrapped + size, "\r\nnext\r\nlast");
	CHECK(OK(xuiCodeEditSetText(editor, wrapped)) && OK(xuiCodeEditSetWordWrap(editor, 1)));
	CHECK(OK(xuiCodeEditSetScroll(editor, 0.0f, 0.0f)));
	CHECK(OK(xuiCodeEditGetVisibleLineRanges(editor, ranges, 8, &count, &version)));
	CHECK(count == 1 && expectRange(ranges[0], 0, 1));
	CHECK(version == xuiCodeDocumentGetVersion(doc));
	int endOffset = xuiCodeDocumentGetLength(doc);
	CHECK(OK(xuiEditSetSelection(editor, endOffset, endOffset)));
	CHECK(OK(xuiCodeEditEnsureCaretVisible(editor)));
	CHECK(OK(xuiCodeEditGetVisibleLineRanges(editor, ranges, 8, &count, NULL)));
	CHECK(count == 1 && ranges[0].iEnd == 3);

	CHECK(OK(xuiWidgetSetVisible(root, 0)));
	CHECK(OK(xuiCodeEditGetVisibleLineRanges(editor, ranges, 8, &count, &version)));
	CHECK(count == 0 && version == xuiCodeDocumentGetVersion(doc));
	const char* normalized = xuiCodeEditGetText(editor);
	CHECK(normalized && !memcmp(normalized, wrapped, size) && !strcmp(normalized + size, "\nnext\nlast"));
	xuiDestroy(context);
	proxy.hooks.fontDestroy(&proxy.hooks, font);
	puts("CodeEdit viewport passed: partial rows, scroll, folds, wrap, ghost rows, gutter, paint reentry, hidden editor and version.");
	return 0;
}
