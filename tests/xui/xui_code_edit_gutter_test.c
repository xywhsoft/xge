#include "xui.h"
#include "xui_test_proxy.h"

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

static int margin_event(xui_widget widget, int id, int line, int event, xui_rect_t rect, void* user)
{
	if (event == XUI_EVENT_POINTER_DOWN) ++margin_downs;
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

int main(void)
{
	static const char text[] = "alpha beta gamma delta epsilon zeta eta theta iota\nsecond\n";
	const int end = (int)strlen(text), second = end - (int)strlen("second\n");
	xui_context context;
	xui_widget root, editor;
	xui_font font;
	xui_test_proxy_state_t proxy;
	xui_context_desc_t context_desc = {.iSize = sizeof(context_desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_code_edit_desc_t desc = {.iSize = sizeof(desc), .sText = text};
	xui_code_margin_desc_t custom = {.iSize = sizeof(custom), .iId = 99, .iKind = XUI_CODE_MARGIN_CUSTOM,
		.fWidth = 14, .iFlags = XUI_CODE_MARGIN_VISIBLE | XUI_CODE_MARGIN_CLICKABLE, .onEvent = margin_event};
	xuiTestProxyInit(&proxy);
	REQUIRE(OK(xuiCreateEx(&context_desc, &context)) && OK(xuiSetProxy(context, &proxy.tProxy)));
	REQUIRE(OK(xuiInputViewport(context, 420, 340)) && OK(proxy.tProxy.fontLoadFile(&proxy.tProxy, &font, "Gutter.ttf", 16, 0)));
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

	xuiDestroy(context);
	proxy.tProxy.fontDestroy(&proxy.tProxy, font);
	printf("CodeEdit gutter: %d checks, %d failures; real rows, drag and fold controls passed\n", checks, failures);
	return failures ? 2 : 0;
}
