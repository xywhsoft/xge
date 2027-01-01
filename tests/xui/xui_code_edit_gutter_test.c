#include "xui.h"
#include "xui_test_recorder.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "%d: %s\n", __LINE__, #c); exit(1); } } while (0)
#define EXPECT(c) do { ++checks; if (!(c)) { fprintf(stderr, "%s:%d: %s\n", phase, __LINE__, #c); ++failures; } } while (0)
#define OK(c) ((c) == XUI_OK)

static const char* phase;
static int checks, failures;
static int margin_downs, margin_ups, margin_line;
static uint64_t pointer_id;
static int reject_up;

static int margin_event(xui_widget widget, int id, int line, int event, xui_rect_t rect, void* user)
{
	if (event == XUI_EVENT_POINTER_DOWN) ++margin_downs;
	if (event == XUI_EVENT_POINTER_UP && reject_up) {
		reject_up = 0;
		return XUI_ERROR_INVALID_STATE;
	}
	if (event == XUI_EVENT_POINTER_UP) ++margin_ups;
	margin_line = line;
	return XUI_OK;
}

static int gutter_x(xui_widget editor, int kind)
{
	xui_code_margin_model margins = xuiCodeEditGetMargins(editor);
	xui_rect_t content = xuiWidgetGetContentRect(editor);
	xui_rect_t world = xuiWidgetGetWorldRect(editor);
	content.fX += world.fX;
	content.fY += world.fY;
	for (int i = 0; i < xuiCodeMarginModelGetCount(margins); ++i) {
		xui_code_margin_info_t info = {0};
		xui_rect_t rect = {0};
		REQUIRE(OK(xuiCodeMarginModelGet(margins, i, &info)));
		if (info.iKind != kind) continue;
		REQUIRE(OK(xuiCodeMarginModelGetRect(margins, info.iId, content, &rect)) && rect.fW >= 2);
		return rect.fX + rect.fW / 2;
	}
	REQUIRE(0);
	return 0;
}

static xui_widget down(xui_context context, int x, int y)
{
	++pointer_id;
	REQUIRE(OK(xuiInputPointerDownEx(context, pointer_id, XUI_POINTER_TYPE_TOUCH, x, y,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT)));
	REQUIRE(OK(xuiDispatchPendingEvents(context)));
	return xuiGetPointerCaptureEx(context, pointer_id, XUI_POINTER_TYPE_TOUCH);
}

static void up(xui_context context, int x, int y)
{
	REQUIRE(OK(xuiInputPointerUpEx(context, pointer_id, XUI_POINTER_TYPE_TOUCH, x, y, XUI_POINTER_BUTTON_LEFT, 0)));
	REQUIRE(OK(xuiDispatchPendingEvents(context)) && !xuiGetPointerCaptureEx(context, pointer_id, XUI_POINTER_TYPE_TOUCH));
}

static void check_empty(xui_context context, xui_widget editor, int x, int y)
{
	xui_code_selection_t selection = {0};
	REQUIRE(OK(xuiEditSetSelection(editor, 1, 3)));
	margin_downs = margin_ups = 0;
	xui_widget capture = down(context, x, y);
	up(context, x, y);
	REQUIRE(OK(xuiCodeSelectionGetState(xuiCodeEditGetSelection(editor), &selection)));
	printf("%s: empty gutter capture=%d selection=%d:%d callbacks=%d/%d\n", phase, capture != NULL,
		selection.iAnchorOffset, selection.iCaretOffset, margin_downs, margin_ups);
	EXPECT(capture == NULL);
	EXPECT(selection.iAnchorOffset == 1 && selection.iCaretOffset == 3);
	EXPECT(margin_downs == 0 && margin_ups == 0);
}

static int changes, anchor, caret;

static int track_selection(xui_widget widget, const xui_edit_event_t* event, void* user)
{
	if (event->iType == XUI_EDIT_EVENT_SELECTION_CHANGED) {
		++changes;
		anchor = event->iSelectionStart;
		caret = event->iSelectionEnd;
	}
	return XUI_OK;
}

static void check_drag(xui_context context, xui_widget editor, int code)
{
	char rows[65];
	for (int i = 0; i < 64; ++i) rows[i] = i % 2 ? '\n' : 'a';
	rows[64] = 0;
	phase = code ? "CodeEdit drag" : "TextEdit drag";
	REQUIRE(OK(xuiEditSetText(editor, rows)) && OK(xuiEditSetSelection(editor, 0, 0)));
	xui_rect_t box = {31, 27, 210, 140};
	REQUIRE(OK(xuiWidgetSetRect(editor, box)) && OK(xuiWidgetSetPadding(editor, (xui_thickness_t){9, 7, 9, 7})));
	REQUIRE(OK(xuiLayout(context)) && OK(xuiUpdate(context, 0)));
	xui_rect_t first = {0};
	if (code) REQUIRE(OK(xuiCodeEditGetOffsetRect(editor, 0, &first)));
	else first = xuiTextEditGetCursorRect(editor);
	const int row = first.fH + (code ? 0 : 4), inset = code ? 4 : 0;
	box.fH = 14 + 4 * row;
	REQUIRE(row > 4 && OK(xuiWidgetSetRect(editor, box)) && OK(xuiLayout(context)));
	int (*scroll)(xui_widget, float, float) = code ? xuiCodeEditSetScroll : xuiTextEditSetScroll;
	int (*read_scroll)(xui_widget, float*, float*) = code ? xuiCodeEditGetScroll : xuiTextEditGetScroll;
	REQUIRE(OK(scroll(editor, 0, inset + 8 * row)) && OK(xuiEditSetEvent(editor, track_selection, NULL)));
	const int top = box.fY + 7, y = top + row + row / 2;
	const int x = code ? gutter_x(editor, XUI_CODE_MARGIN_LINE_NUMBER) : box.fX + 14;
	changes = 0;
	REQUIRE(down(context, x, y) == editor && OK(xuiUpdate(context, 0)));
	EXPECT(changes == 1 && anchor == 18 && caret == 20);
	xuiWidgetClearDirty(editor, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	REQUIRE(OK(xuiInputPointerMoveEx(context, pointer_id, XUI_POINTER_TYPE_TOUCH, x + 1, y + 1, XUI_POINTER_BUTTON_LEFT)));
	REQUIRE(OK(xuiDispatchPendingEvents(context)));
	EXPECT(!(xuiWidgetGetDirtyFlags(editor) & XUI_WIDGET_DIRTY_CACHE));
	REQUIRE(OK(xuiUpdate(context, 0)));
	EXPECT(changes == 1);

	/* One scroll, then hit the last visible row. A horizontal release cannot scroll twice. */
	const int below = top + 6 * row;
	REQUIRE(OK(xuiInputPointerMoveEx(context, pointer_id, XUI_POINTER_TYPE_TOUCH, x, below, XUI_POINTER_BUTTON_LEFT)));
	REQUIRE(OK(xuiDispatchPendingEvents(context)) && OK(xuiUpdate(context, 0)));
	float sx, sy;
	REQUIRE(OK(read_scroll(editor, &sx, &sy)));
	EXPECT(sy == inset + 10 * row && changes == 2 && anchor == 18 && caret == 28);
	up(context, x + 1, below);
	REQUIRE(OK(xuiUpdate(context, 0)) && OK(read_scroll(editor, &sx, &sy)));
	EXPECT(sy == inset + 10 * row && changes == 2 && caret == 28);

	/* Release can supply the first new Y. The top row must be included in reverse order. */
	REQUIRE(down(context, x, y) == editor && OK(xuiUpdate(context, 0)));
	up(context, x, top - 2 * row);
	REQUIRE(OK(xuiUpdate(context, 0)) && OK(read_scroll(editor, &sx, &sy)));
	EXPECT(sy == inset + 8 * row && changes == 4 && anchor == 24 && caret == 16);
	REQUIRE(OK(xuiEditSetEvent(editor, NULL, NULL)));
}

int main(void)
{
	static const char text[] = "alpha beta gamma delta epsilon zeta eta theta iota\nsecond\n";
	const int end = (int)strlen(text), second = end - (int)strlen("second\n");
	xui_context context;
	xui_widget root, editor;
	xui_font font;
	xui_test_recorder_t proxy;
	xui_context_desc_t context_desc = {.iSize = sizeof(context_desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_code_edit_desc_t desc = {.iSize = sizeof(desc), .sText = text};
	xui_code_margin_desc_t custom = {.iSize = sizeof(custom), .iId = 99, .iKind = XUI_CODE_MARGIN_CUSTOM,
		.fWidth = 14, .iFlags = XUI_CODE_MARGIN_VISIBLE | XUI_CODE_MARGIN_CLICKABLE, .onEvent = margin_event};
	xuiTestRecorderInit(&proxy);
	REQUIRE(OK(xuiCreateEx(&context_desc, &context)) && OK(xuiTestRecord(context, &proxy.hooks)));
	REQUIRE(OK(xuiInputViewport(context, 420, 340)) && OK(proxy.hooks.fontLoadFile(&proxy.hooks, &font, "Gutter.ttf", 16, 0)));
	REQUIRE(OK(xuiWidgetCreate(context, &root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) && OK(xuiSetRootWidget(context, root)));
	desc.pFont = font;
	REQUIRE(OK(xuiCodeEditCreate(context, &editor, &desc)) && OK(xuiWidgetAddChild(root, editor)));
	REQUIRE(OK(xuiWidgetSetRect(editor, (xui_rect_t){31, 27, 190, 270})));
	REQUIRE(OK(xuiWidgetSetPadding(editor, (xui_thickness_t){13, 9, 11, 7})));
	REQUIRE(OK(xuiCodeEditSetDefaultMargins(editor, 1, 0, 1, 0)));
	REQUIRE(OK(xuiCodeMarginModelAdd(xuiCodeEditGetMargins(editor), &custom)));
	for (int wrap = 0; wrap <= 1; ++wrap) {
		phase = wrap ? "wrapped" : "unwrapped";
		REQUIRE(OK(xuiCodeEditSetWordWrap(editor, wrap)) && OK(xuiLayout(context)) && OK(xuiCodeEditSetScroll(editor, 0, 0)));
		xui_rect_t first, next, last;
		REQUIRE(OK(xuiCodeEditGetOffsetRect(editor, 0, &first)) && OK(xuiCodeEditGetOffsetRect(editor, second, &next)) &&
			OK(xuiCodeEditGetOffsetRect(editor, end, &last)));
		REQUIRE(first.fH > 0 && (next.fY - first.fY > first.fH) == wrap && last.fY == next.fY + next.fH);
		int line_x = gutter_x(editor, XUI_CODE_MARGIN_LINE_NUMBER);
		int custom_x = gutter_x(editor, XUI_CODE_MARGIN_CUSTOM);
		int top = first.fY - 2, tail = last.fY + last.fH + 12;
		REQUIRE(tail < xuiWidgetGetWorldRect(editor).fY + xuiWidgetGetWorldRect(editor).fH - 20);
		check_empty(context, editor, line_x, top);
		check_empty(context, editor, line_x, tail);
		check_empty(context, editor, custom_x, top);
		check_empty(context, editor, custom_x, tail);

		/* A real empty final line still has a gutter row; an active line drag may extend to it. */
		margin_downs = margin_ups = 0;
		REQUIRE(!down(context, custom_x, last.fY + last.fH / 2));
		up(context, custom_x, last.fY + last.fH / 2);
		REQUIRE(margin_downs == 1 && margin_ups == 1 && margin_line == 2);
		REQUIRE(down(context, line_x, next.fY + next.fH / 2) == editor);
		REQUIRE(OK(xuiInputPointerMoveEx(context, pointer_id, XUI_POINTER_TYPE_TOUCH, line_x, tail, XUI_POINTER_BUTTON_LEFT)));
		REQUIRE(OK(xuiDispatchPendingEvents(context)) && xuiGetPointerCaptureEx(context, pointer_id, XUI_POINTER_TYPE_TOUCH) == editor);
		up(context, line_x, tail);
		xui_code_selection_t selection = {0};
		REQUIRE(OK(xuiCodeSelectionGetState(xuiCodeEditGetSelection(editor), &selection)));
		REQUIRE(selection.iAnchorOffset == second && selection.iCaretOffset == end);

		/* A failing custom margin cannot keep the body drag captured. */
		REQUIRE(down(context, first.fX + 6, first.fY + 4) == editor);
		reject_up = 1;
		REQUIRE(OK(xuiInputPointerUpEx(context, pointer_id, XUI_POINTER_TYPE_TOUCH,
			custom_x, first.fY + 4, XUI_POINTER_BUTTON_LEFT, 0)));
		REQUIRE(OK(xuiDispatchPendingEvents(context)) && !reject_up);
		EXPECT(!xuiGetPointerCaptureEx(context, pointer_id, XUI_POINTER_TYPE_TOUCH));
	}

	phase = "collapsed fold";
	REQUIRE(OK(xuiCodeEditSetWordWrap(editor, 0)) && OK(xuiCodeEditSetScroll(editor, 0, 0)));
	xui_code_fold_state folds = xuiCodeEditGetFoldState(editor);
	xui_code_fold_range_t fold = {.iSize = sizeof(fold), .iStartLine = 0, .iEndLine = 2,
		.iFlags = XUI_CODE_FOLD_HEADER | XUI_CODE_FOLD_COLLAPSED};
	REQUIRE(OK(xuiCodeFoldStateSetRanges(folds, &fold, 1)) && OK(xuiLayout(context)));
	xui_rect_t header;
	REQUIRE(OK(xuiCodeEditGetOffsetRect(editor, 0, &header)) && OK(xuiCodeFoldStateGetRange(folds, 0, &fold)));
	REQUIRE(fold.iFlags & XUI_CODE_FOLD_COLLAPSED);
	int fold_x = gutter_x(editor, XUI_CODE_MARGIN_FOLD);
	int blank_y = header.fY + header.fH * 3;
	REQUIRE(!down(context, fold_x, blank_y));
	up(context, fold_x, blank_y);
	REQUIRE(OK(xuiCodeFoldStateGetRange(folds, 0, &fold)));
	int collapsed = (fold.iFlags & XUI_CODE_FOLD_COLLAPSED) != 0;
	printf("%s: blank gutter leaves fold collapsed=%d\n", phase, collapsed);
	EXPECT(collapsed);
	if (!collapsed) REQUIRE(OK(xuiCodeFoldStateToggleLine(folds, 0)));
	REQUIRE(!down(context, fold_x, header.fY + header.fH / 2));
	up(context, fold_x, header.fY + header.fH / 2);
	REQUIRE(OK(xuiCodeFoldStateGetRange(folds, 0, &fold)) && !(fold.iFlags & XUI_CODE_FOLD_COLLAPSED));

	REQUIRE(OK(xuiCodeFoldStateSetRanges(folds, NULL, 0)));
	for (int i = 0; i < 3; ++i) {
		REQUIRE(OK(xuiInputDpi(context, 1.0f + 0.5f * i)) && OK(xuiCodeEditSetWordWrap(editor, i != 0)));
		check_drag(context, editor, 1);
	}
	REQUIRE(OK(xuiWidgetSetVisible(editor, 0)));
	xui_text_edit_desc_t plain = {.iSize = sizeof(plain), .pFont = font, .bWordWrap = 1};
	REQUIRE(OK(xuiTextEditCreate(context, &editor, &plain)) && OK(xuiWidgetAddChild(root, editor)));
	REQUIRE(OK(xuiTextEditSetLineNumbers(editor, 1, 32)));
	for (int i = 0; i < 3; ++i) {
		REQUIRE(OK(xuiInputDpi(context, 1.0f + 0.5f * i)) && OK(xuiTextEditSetWordWrap(editor, i != 0)));
		check_drag(context, editor, 0);
	}

	xuiDestroy(context);
	proxy.hooks.fontDestroy(&proxy.hooks, font);
	printf("CodeEdit and TextEdit gutter: %d checks, %d failures\n", checks, failures);
	return failures ? 2 : 0;
}
