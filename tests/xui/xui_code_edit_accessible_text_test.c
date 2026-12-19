#include "xui.h"
#include "xui_accessibility_text_internal.h"
#include "xui_test_recorder.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks;
#define CHECK(c) do { ++checks; if (!(c)) { fprintf(stderr, "CodeEdit text range %d: %s\n", __LINE__, #c); exit(1); } } while (0)
#define OK(c) CHECK((c) == XUI_OK)

typedef xui_internal_accessible_text_range range;

#define WRAP_TEXT "wrap abc def ghi jkl mno pqr stu vwx yz 012 345 6789 "
#define TAIL "\nintermediate\nspacer\nfinal row"
static const char initial[] = "header e\xcc\x81\nhidden secret\nvisible marker\n" WRAP_TEXT WRAP_TEXT TAIL;
static const char assigned[] = "other header\nhidden secret\nvisible marker\n" WRAP_TEXT WRAP_TEXT TAIL;
static const char batched[] = "batch other header\nhidden secret\nvisible marker\n" WRAP_TEXT WRAP_TEXT TAIL;

static range* query(xui_widget editor, int kind, uint64_t after, double x, double y)
{
	xui_internal_accessible_text_request request = {kind, after, x, y};
	range* out = NULL;
	int status = xuiInternalAccessibilityCreateTextRange(editor, 1, &request, &out);
	if ( status != XUI_OK ) fprintf(stderr, "request=%d returned %d\n", kind, status);
	OK(status);
	CHECK(out != NULL);
	return out;
}

static void text(range* r, const char* expected)
{
	char buffer[512];
	uint64_t bytes = 0;
	OK(r->ops->getText(r, buffer, sizeof(buffer), &bytes));
	CHECK(bytes == strlen(expected) && !strcmp(buffer, expected));
}

static uint64_t bounds(range* r, uint64_t start, uint64_t end)
{
	uint64_t a, b, bytes;
	OK(r->ops->getOffsets(r, &a, &b, &bytes));
	if ( a != start || b != end ) fprintf(stderr, "range=%llu:%llu expected=%llu:%llu\n",
		(unsigned long long)a, (unsigned long long)b, (unsigned long long)start, (unsigned long long)end);
	CHECK(a == start && b == end && end <= bytes);
	return b;
}

static range* find(range* r, const char* needle)
{
	range* out = NULL;
	OK(r->ops->findText(r, needle, strlen(needle), 0, 0, &out));
	CHECK(out != NULL);
	return out;
}

static uint64_t rects(range* r, xui_rect_t* out, uint64_t capacity)
{
	uint64_t count = 0;
	OK(r->ops->getRects(r, out, capacity, &count));
	return count;
}

static int visual_rows(xui_widget editor, int start, int end, uint64_t* rows, int capacity)
{
	xui_rect_t rect;
	OK(xuiCodeEditGetOffsetRect(editor, start, &rect));
	float y = rect.fY;
	rows[0] = (uint64_t)start;
	int count = 1;
	for ( int at = start + 1; at < end; ++at ) {
		OK(xuiCodeEditGetOffsetRect(editor, at, &rect));
		if ( rect.fY == y ) continue;
		CHECK(count < capacity);
		rows[count++] = (uint64_t)at;
		y = rect.fY;
	}
	return count;
}

static xui_widget watched_editor;
static xui_text_shape_proc original_shape;
static int observed_shape, attempted_wrap, attempted_tabs, attempted_close;

static int watch_shape(xui_test_hooks proxy, const xui_text_item_t* item, xui_text_shape_t* shape)
{
	if ( watched_editor && item->iTextSize >= 12 && memcmp(item->sText, "unique-cold-", 12) == 0 ) {
		xui_widget editor = watched_editor;
		watched_editor = NULL;
		++observed_shape;
		attempted_wrap = xuiCodeEditSetWordWrap(editor, 0);
		attempted_tabs = xuiCodeEditSetTabColumns(editor, 7);
		attempted_close = xuiWidgetDestroyChecked(editor);
	}
	return original_shape(proxy, item, shape);
}

static void check_line_units(xui_context context, xui_widget editor, xui_test_recorder_t* proxy,
	bool cold_only)
{
	OK(xuiCodeEditSetWordWrap(editor, 1));
	OK(xuiLayout(context));
	range* whole = query(editor, XUI_INTERNAL_TEXT_DOCUMENT, 0, 0, 0);
	range* line;
	int moved;
	if ( !cold_only ) {
		uint64_t rows[32], wider[32];
		int first = (int)(strstr(initial, WRAP_TEXT) - initial);
		int next = first + (int)strlen(WRAP_TEXT WRAP_TEXT) + 1;
		int count = visual_rows(editor, first, next - 1, rows, 32);
		CHECK(count >= 3);
		line = find(whole, WRAP_TEXT WRAP_TEXT);
		OK(line->ops->expand(line, XUI_INTERNAL_TEXT_LINE));
		bounds(line, rows[0], rows[1]);
		OK(line->ops->move(line, XUI_INTERNAL_TEXT_LINE, 1, &moved));
		CHECK(moved == 1);
		bounds(line, rows[1], rows[2]);
		OK(line->ops->move(line, XUI_INTERNAL_TEXT_LINE, -1, &moved));
		CHECK(moved == -1);
		bounds(line, rows[0], rows[1]);
		OK(line->ops->moveEndpoint(line, XUI_INTERNAL_TEXT_END, XUI_INTERNAL_TEXT_LINE, count - 1, &moved));
		CHECK(moved == count - 1);
		bounds(line, rows[0], (uint64_t)next);
		OK(line->ops->moveEndpoint(line, XUI_INTERNAL_TEXT_END, XUI_INTERNAL_TEXT_LINE, -1, &moved));
		bounds(line, rows[0], rows[count - 1]);
		OK(line->ops->setOffsets(line, rows[1], rows[1]));
		OK(line->ops->expand(line, XUI_INTERNAL_TEXT_LINE));
		bounds(line, rows[1], rows[2]);
		OK(line->ops->expand(line, XUI_INTERNAL_TEXT_PARAGRAPH));
		bounds(line, rows[0], (uint64_t)next);
		range* hidden = find(whole, "secret");
		OK(hidden->ops->expand(hidden, XUI_INTERNAL_TEXT_LINE));
		text(hidden, "hidden secret\n");
		hidden->ops->release(hidden);
		int before = xuiTestRecorderGetTextShapeCount(proxy);
		for ( int i = 0; i < 8; ++i ) {
			OK(line->ops->expand(line, XUI_INTERNAL_TEXT_LINE));
			OK(line->ops->move(line, XUI_INTERNAL_TEXT_LINE, 1, &moved));
			OK(line->ops->move(line, XUI_INTERNAL_TEXT_LINE, -1, &moved));
		}
		CHECK(xuiTestRecorderGetTextShapeCount(proxy) == before);
		OK(xuiWidgetSetRect(editor, (xui_rect_t){6, 5, 280, 72}));
		OK(xuiLayout(context));
		CHECK(visual_rows(editor, first, next - 1, wider, 32) >= 2 && wider[1] > rows[1]);
		OK(line->ops->expand(line, XUI_INTERNAL_TEXT_LINE));
		bounds(line, wider[0], wider[1]);
		OK(xuiCodeEditSetWordWrap(editor, 0));
		OK(line->ops->expand(line, XUI_INTERNAL_TEXT_LINE));
		bounds(line, rows[0], (uint64_t)next);
		line->ops->release(line);
	} else {
		char input[16384];
		int pos = 0;
		for ( int i = 0; i < 700; ++i ) pos += snprintf(input + pos, sizeof(input) - (size_t)pos, "narrow %04d\n", i);
		int previous = pos;
		const char tail[] = "before-offscreen\nunique-cold-" WRAP_TEXT WRAP_TEXT "\nend";
		memcpy(input + pos, tail, sizeof(tail));
		OK(xuiCodeDocumentSetText(xuiCodeEditGetDocument(editor), input));
		OK(xuiLayout(context));
		line = query(editor, XUI_INTERNAL_TEXT_CARET, 0, 0, 0);
		OK(line->ops->setOffsets(line, (uint64_t)previous, (uint64_t)previous));
		watched_editor = editor;
		int status = line->ops->move(line, XUI_INTERNAL_TEXT_LINE, 2, &moved);
		watched_editor = NULL;
		printf("Cold wrapped query: callback=%d wrap=%d tabs=%d close=%d move=%d steps=%d\n",
			observed_shape, attempted_wrap, attempted_tabs, attempted_close, status, moved);
		CHECK(observed_shape == 1 && attempted_wrap == XUI_ERROR_BUSY && attempted_tabs == XUI_ERROR_BUSY);
		CHECK((attempted_close == XUI_OK || attempted_close == XUI_STATUS_DEFERRED) &&
			status == XUI_ERROR_INVALID_STATE && moved == 0);
		uint64_t a, b, bytes;
		CHECK(whole->ops->getOffsets(whole, &a, &b, &bytes) == XUI_ERROR_INVALID_STATE);
		line->ops->release(line);
	}
	whole->ops->release(whole);
}

static void check_bounded_read(xui_context context, xui_widget editor)
{
	enum { payload = 4 * 1024 * 1024 };
	static const char prefix[] = "A\xf0\x9f\x99\x82\xe4\xb8\xad" "e\xcc\x81 tail\n";
	static const char record[] = "record payload with ordinary text\n";
	char* input = malloc(payload + 1u);
	CHECK(input != NULL);
	int length = (int)strlen(prefix);
	memcpy(input, prefix, (size_t)length);
	for ( ; length + (int)sizeof(record) < payload; length += (int)sizeof(record) - 1 )
		memcpy(input + length, record, sizeof(record) - 1);
	input[length] = '\0';
	xui_code_document document = xuiCodeEditGetDocument(editor);
	OK(xuiCodeDocumentSetText(document, input));
	free(input);
	/* The live split is between the inserted ASCII and the original CJK character. */
	OK(xuiCodeDocumentInsert(document, 5, "X"));
	OK(xuiLayout(context));
	OK(xuiEditSetSelection(editor, 1, 9));
	xui_rect_t position;
	OK(xuiCodeEditGetOffsetRect(editor, 1, &position));
	range* whole = query(editor, XUI_INTERNAL_TEXT_DOCUMENT, 0, 0, 0);
	range* selection = query(editor, XUI_INTERNAL_TEXT_SELECTION, 0, 0, 0);
	xallocationbudget* budget = NULL;
	xallocationscope scope = {0};
	xallocationbudgetinfo info = {.Size = sizeof(info)};
	uint64_t a = 0, b = 0, bytes = 0, copied = 0, nrect = 0;
	char buffer[40] = {0};
	int moved = 0;
	int offset_result = XUI_OK, text_result = XUI_OK, geometry_result = XUI_OK, motion_result = XUI_OK;
	CHECK(xrtAllocationBudgetCreate(65536, &budget) && xrtAllocationBudgetEnter(budget, &scope));
	for ( int i = 0; i < 24; ++i ) {
		offset_result = whole->ops->getOffsets(whole, &a, &b, &bytes);
		text_result = selection->ops->getText(selection, buffer, sizeof(buffer), &copied);
		geometry_result = selection->ops->getRects(selection, NULL, 0, &nrect);
		motion_result = selection->ops->setOffsets(selection, 2, 2);
		if ( motion_result == XUI_OK )
			motion_result = selection->ops->move(selection, XUI_INTERNAL_TEXT_GRAPHEME, 2, &moved);
		if ( motion_result == XUI_OK ) motion_result = selection->ops->setOffsets(selection, 1, 9);
		if ( offset_result != XUI_OK || text_result != XUI_OK || geometry_result != XUI_OK || motion_result != XUI_OK ) break;
	}
	CHECK(xrtAllocationBudgetLeave(&scope) && xrtAllocationBudgetInfo(budget, &info));
	printf("CodeEdit %d bytes with 64 KiB budget: offset=%d text=%d geometry=%d motion=%d refusals=%llu peak=%llu\n",
		length + 1, offset_result, text_result, geometry_result, motion_result,
		(unsigned long long)info.Rejections, (unsigned long long)info.PeakBytes);
	CHECK(offset_result == XUI_OK && text_result == XUI_OK && geometry_result == XUI_OK && motion_result == XUI_OK);
	CHECK(a == 0 && b == (uint64_t)(length + 1) && bytes == b);
	CHECK(copied == 8 && !strcmp(buffer, "\xf0\x9f\x99\x82X\xe4\xb8\xad") && nrect == 1 && moved == 2);
	CHECK(info.Rejections == 0 && info.PeakBytes <= 4096);
	xrtAllocationBudgetFree(budget);
	/* Regex and grapheme logic must still work when their input crosses the split. */
	range* match = find(selection, "X\xe4\xb8\xad");
	text(match, "X\xe4\xb8\xad");
	match->ops->release(match);
	OK(selection->ops->setOffsets(selection, 10, 11));
	OK(selection->ops->expand(selection, XUI_INTERNAL_TEXT_GRAPHEME));
	text(selection, "e\xcc\x81");
	selection->ops->release(selection);
	whole->ops->release(whole);
}

int main(int argc, char** argv)
{
	xui_test_recorder_t proxy;
	xui_context context;
	xui_widget root, clip, editor;
	xui_font font;
	xui_rect_t box[12];
	xui_context_desc_t host = {.iSize = sizeof(host), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_code_edit_desc_t desc = {.iSize = sizeof(desc), .sText = initial, .bShowLineNumbers = 1};
	xuiTestRecorderInit(&proxy);
	bool cold_only = argc == 2 && !strcmp(argv[1], "--cold-line");
	bool bounded = argc == 2 && !strcmp(argv[1], "--bounded");
	if ( cold_only ) {
		original_shape = proxy.hooks.textShape;
		proxy.hooks.textShape = watch_shape;
	}
	OK(xuiCreateEx(&host, &context));
	OK(xuiTestRecord(context, &proxy.hooks));
	OK(proxy.hooks.fontLoadFile(&proxy.hooks, &font, "code-probe.ttf", 16, 0));
	desc.pFont = font;
	OK(xuiSetViewportSize(context, 360, 180));
	OK(xuiWidgetCreate(context, &root));
	OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL));
	OK(xuiSetRootWidget(context, root));
	OK(xuiWidgetCreate(context, &clip));
	OK(xuiWidgetSetLayoutType(clip, XUI_LAYOUT_MANUAL));
	OK(xuiWidgetSetOverflow(clip, XUI_OVERFLOW_CLIP));
	OK(xuiWidgetAddChild(root, clip));
	OK(xuiWidgetSetRect(clip, (xui_rect_t){17, 13, 182, 72}));
	OK(xuiCodeEditCreate(context, &editor, &desc));
	OK(xuiWidgetAddChild(clip, editor));
	OK(xuiWidgetSetRect(editor, (xui_rect_t){6, 5, 210, 72}));
	xui_code_document document = xuiCodeEditGetDocument(editor);
	xui_code_fold_state folds = xuiCodeEditGetFoldState(editor);
	xui_code_fold_range_t fold = {.iSize = sizeof(fold), .iStartLine = 0, .iEndLine = 1,
		.iFlags = XUI_CODE_FOLD_HEADER | XUI_CODE_FOLD_COLLAPSED};
	OK(xuiCodeFoldStateSetRanges(folds, &fold, 1));
	OK(xuiLayout(context));
	OK(xuiSetFocusWidget(context, editor));
	if ( bounded || cold_only || (argc == 2 && !strcmp(argv[1], "--line-units")) ) {
		if ( bounded ) check_bounded_read(context, editor);
		else check_line_units(context, editor, &proxy, cold_only);
		(void)xuiDestroy(context);
		proxy.hooks.fontDestroy(&proxy.hooks, font);
		printf("CodeEdit %s: %d checks passed\n", argv[1], checks);
		return 0;
	}
	CHECK(argc == 1);

	range* whole = query(editor, XUI_INTERNAL_TEXT_DOCUMENT, 0, 0, 0);
	text(whole, initial);
	range* secret = find(whole, "secret");
	CHECK(rects(secret, box, 12) == 0);
	CHECK(secret->ops->scrollIntoView(secret, 1) == XUI_ERROR_UNSUPPORTED);
	range* visible = query(editor, XUI_INTERNAL_TEXT_VISIBLE, 0, 0, 0);
	uint64_t header_end = bounds(visible, 0, sizeof("header e\xcc\x81\n") - 1);
	visible->ops->release(visible);
	visible = query(editor, XUI_INTERNAL_TEXT_VISIBLE_NEXT, header_end, 0, 0);
	uint64_t a, b, bytes;
	OK(visible->ops->getOffsets(visible, &a, &b, &bytes));
	CHECK(a == (uint64_t)(strstr(initial, "visible") - initial) && b > a);
	visible->ops->release(visible);

	range* marker = find(whole, "marker");
	uint64_t start = (uint64_t)(strstr(initial, "marker") - initial);
	CHECK(rects(marker, box, 12) == 1 && box[0].fX + box[0].fW <= 199.0f);
	range* point = query(editor, XUI_INTERNAL_TEXT_POINT, 0, box[0].fX + 1, box[0].fY + 2);
	bounds(point, start, start);
	point->ops->release(point);
	OK(xuiEditSetSelection(editor, (int)(start + 6), (int)start));
	range* selection = query(editor, XUI_INTERNAL_TEXT_SELECTION, 0, 0, 0);
	text(selection, "marker");
	selection->ops->release(selection);
	range* caret = query(editor, XUI_INTERNAL_TEXT_CARET, 0, 0, 0);
	bounds(caret, start, start);
	caret->ops->release(caret);
	range* final = find(whole, "final row");
	CHECK(rects(final, box, 12) == 0);
	OK(final->ops->scrollIntoView(final, 0));
	CHECK(rects(final, box, 12) == 1 && box[0].fY + box[0].fH <= 85);
	xui_code_selection_t model_selection = {0};
	OK(xuiCodeSelectionGetState(xuiCodeEditGetSelection(editor), &model_selection));
	CHECK(model_selection.iAnchorOffset == (int)(start + 6) && model_selection.iCaretOffset == (int)start);
	OK(xuiCodeEditSetScroll(editor, 10000, 0));
	CHECK(rects(marker, box, 12) == 0);
	visible = query(editor, XUI_INTERNAL_TEXT_VISIBLE, 0, 0, 0);
	OK(visible->ops->getOffsets(visible, &a, &b, &bytes));
	CHECK(a > start + 6 && b > a);
	visible->ops->release(visible);
	OK(xuiCodeEditSetWordWrap(editor, 1));
	OK(xuiCodeEditSetScroll(editor, 0, 20));
	range* wrapped = find(whole, WRAP_TEXT WRAP_TEXT);
	uint64_t n = rects(wrapped, box, 12);
	CHECK(n >= 2 && n <= 12);
	for ( uint64_t i = 0; i < n; ++i )
		CHECK(box[i].fX >= 23 && box[i].fX + box[i].fW <= 199 && box[i].fY + box[i].fH <= 85);
	wrapped->ops->release(wrapped);

	OK(xuiCodeDocumentInsert(document, 0, "?"));
	bounds(marker, start + 1, start + 7);
	OK(xuiCodeDocumentUndo(document));
	bounds(marker, start, start + 6);
	OK(xuiCodeDocumentRedo(document));
	bounds(marker, start + 1, start + 7);
	OK(xuiCodeDocumentSetText(document, assigned));
	start = (uint64_t)(strstr(assigned, "marker") - assigned);
	bounds(marker, start, start + 6);
	text(whole, assigned);
	xui_code_document_batch_item_t item = {document, xuiCodeDocumentGetChangeVersion(document),
		{assigned, sizeof(assigned) - 1}, {batched, sizeof(batched) - 1}};
	xui_code_document_batch batch = NULL;
	bool committed = false;
	OK(xuiCodeDocumentBatchPrepare(&item, 1, 0, &batch));
	OK(xuiCodeDocumentBatchCommit(batch, &committed));
	CHECK(committed);
	OK(xuiCodeDocumentBatchDestroy(batch));
	bounds(marker, start + 6, start + 12);
	text(marker, "marker");
	text(whole, batched);
	OK(xuiCodeEditSetReadonly(editor, 1));
	OK(marker->ops->select(marker));
	CHECK(xuiWidgetSetAccessibleTextValue(editor, 1, "no") == XUI_ERROR_UNSUPPORTED);
	OK(xuiCodeEditSetReadonly(editor, 0));
	OK(xuiInputImeCompositionEx(context, &(xui_ime_composition_t){.iSize = sizeof(xui_ime_composition_t),
		.bActive = 1, .sText = "draft", .iTextSize = 5, .iCursor = 5}));
	OK(xuiDispatchPendingEvents(context));
	text(whole, batched);
	CHECK(rects(marker, box, 12) == 0);
	CHECK(marker->ops->select(marker) == XUI_ERROR_UNSUPPORTED);
	(void)xuiDestroy(context);
	CHECK(marker->ops->getOffsets(marker, &a, &b, &bytes) == XUI_ERROR_INVALID_STATE);
	marker->ops->release(marker);
	whole->ops->release(whole);
	secret->ops->release(secret);
	final->ops->release(final);
	proxy.hooks.fontDestroy(&proxy.hooks, font);
	printf("CodeEdit accessible text: %d checks passed\n", checks);
	return 0;
}
