#include "xui.h"
#include "xui_test_recorder.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OK(c) ((c) == XUI_OK)
#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "%d: %s\n", __LINE__, #c); exit(1); } } while (0)

#define UTF8_RUN "abc \xc3\xa9 \xe4\xb8\xad \xf0\x9f\x99\x82 def "
static const char header[] = UTF8_RUN UTF8_RUN UTF8_RUN UTF8_RUN UTF8_RUN UTF8_RUN
	UTF8_RUN UTF8_RUN UTF8_RUN UTF8_RUN UTF8_RUN UTF8_RUN;
static const char tail[] = "\nfolded \xe4\xb8\xad\nvisible";

static int check_copy(xui_context context, xui_widget editor, xui_test_recorder_t* proxy,
	const char* text, int wrap)
{
	xui_code_document document = xuiCodeEditGetDocument(editor);
	xui_code_fold_state folds = xuiCodeEditGetFoldState(editor);
	xui_code_selection_model model = xuiCodeEditGetSelection(editor);
	xui_code_selection_t selection = {0};
	xui_rect_t caret_rect, anchor_rect, visible_rect;
	const int caret = sizeof("abc ") - 1;
	const int anchor = wrap ? (int)strlen(text) : (int)sizeof(header) - 1;
	const int visible = (int)strlen(text) - (int)strlen("visible");
	const size_t expected_bytes = (size_t)(anchor - caret);
	uint32_t version = xuiCodeDocumentGetVersion(document);
	float x_before, y_before, x_after, y_after;
	int line_visible;

	REQUIRE(OK(xuiCodeEditSetWordWrap(editor, wrap)) && OK(xuiLayout(context)));
	REQUIRE(OK(xuiCodeFoldStateIsLineVisible(folds, 1, &line_visible)) && !line_visible);
	REQUIRE(OK(xuiEditSetSelection(editor, anchor, caret)));
	REQUIRE(OK(xuiCodeEditSetScroll(editor, wrap ? 0 : 100000, wrap ? 32 : 0)));
	REQUIRE(OK(xuiCodeEditGetOffsetRect(editor, caret, &caret_rect)) &&
		OK(xuiCodeEditGetOffsetRect(editor, anchor, &anchor_rect)) &&
		OK(xuiCodeEditGetOffsetRect(editor, visible, &visible_rect)) &&
		OK(xuiCodeEditGetScroll(editor, &x_before, &y_before)));
	xui_rect_t bounds = xuiWidgetGetWorldRect(editor);
	REQUIRE(OK(xuiCodeSelectionGetState(model, &selection)) &&
		selection.iAnchorOffset == anchor && selection.iCaretOffset == caret);
	if (wrap) {
		REQUIRE(visible_rect.fY - caret_rect.fY > caret_rect.fH);
		REQUIRE(x_before == 0 && y_before > 0 && caret_rect.fY < bounds.fY);
		REQUIRE(anchor_rect.fY >= bounds.fY);
	} else {
		REQUIRE(visible_rect.fY - caret_rect.fY == caret_rect.fH);
		REQUIRE(x_before > 0 && y_before == 0 && caret_rect.fX < bounds.fX);
		REQUIRE(anchor_rect.fX >= bounds.fX && anchor_rect.fX < bounds.fX + bounds.fW);
	}

	REQUIRE(OK(xuiTestRecorderSetClipboardText(proxy, "untouched")));
	REQUIRE(OK(xuiInputKeyDown(context, 'C', XUI_MOD_CTRL)) && OK(xuiDispatchPendingEvents(context)));
	REQUIRE(OK(xuiInputKeyUp(context, 'C', XUI_MOD_CTRL)) && OK(xuiDispatchPendingEvents(context)));
	REQUIRE(OK(xuiCodeEditGetScroll(editor, &x_after, &y_after)) &&
		OK(xuiCodeSelectionGetState(model, &selection)) &&
		OK(xuiCodeFoldStateIsLineVisible(folds, 1, &line_visible)));
	const char* clipboard = xuiTestRecorderGetClipboardText(proxy);
	size_t bytes = strlen(clipboard);
	int exact = bytes == expected_bytes && memcmp(clipboard, text + caret, bytes) == 0;
	int unchanged = selection.iAnchorOffset == anchor && selection.iCaretOffset == caret &&
		!line_visible && xuiCodeDocumentGetVersion(document) == version;
	int stable = x_before == x_after && y_before == y_after;
	printf("%s: clipboard=%zu/%zu exact=%d selection=%d:%d unchanged=%d scroll=(%.1f,%.1f)->(%.1f,%.1f)\n",
		wrap ? "wrapped with fold" : "unwrapped horizontal with fold", bytes, expected_bytes, exact,
		selection.iAnchorOffset, selection.iCaretOffset, unchanged, x_before, y_before, x_after, y_after);
	return !(exact && unchanged && stable);
}

int main(void)
{
	char text[sizeof(header) + sizeof(tail) - 1];
	xui_test_recorder_t proxy;
	xui_context context;
	xui_widget root, editor;
	xui_font font;
	xui_context_desc_t context_desc = {.iSize = sizeof(context_desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_code_edit_desc_t desc = {.iSize = sizeof(desc), .sText = text};
	xui_code_fold_range_t fold = {.iSize = sizeof(fold), .iStartLine = 0, .iEndLine = 1,
		.iFlags = XUI_CODE_FOLD_HEADER | XUI_CODE_FOLD_COLLAPSED};

	memcpy(text, header, sizeof(header) - 1);
	memcpy(text + sizeof(header) - 1, tail, sizeof(tail));
	xuiTestRecorderInit(&proxy);
	REQUIRE(OK(xuiCreateEx(&context_desc, &context)) && OK(xuiTestRecord(context, &proxy.hooks)));
	REQUIRE(OK(xuiInputViewport(context, 320, 240)) &&
		OK(proxy.hooks.fontLoadFile(&proxy.hooks, &font, "CopyScroll.ttf", 16, 0)));
	desc.pFont = font;
	REQUIRE(OK(xuiWidgetCreate(context, &root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) &&
		OK(xuiSetRootWidget(context, root)) && OK(xuiCodeEditCreate(context, &editor, &desc)) &&
		OK(xuiWidgetAddChild(root, editor)) && OK(xuiWidgetSetRect(editor, (xui_rect_t){20, 20, 190, 95})));
	REQUIRE(OK(xuiCodeFoldStateSetRanges(xuiCodeEditGetFoldState(editor), &fold, 1)) &&
		OK(xuiSetFocusWidget(context, editor)));
	int failures = check_copy(context, editor, &proxy, text, 1);
	failures += check_copy(context, editor, &proxy, text, 0);

	xuiDestroy(context);
	proxy.hooks.fontDestroy(&proxy.hooks, font);
	printf("CodeEdit copy scroll: cases=2 failures=%d\n", failures);
	return failures ? 2 : 0;
}
