#include "xui.h"
#include "xui_test_proxy.h"
#include <stdio.h>
#include <string.h>

static int checks, guard_failures, regressions;
static const char* phase;

#define REQUIRE(c) do { ++checks; if (!(c)) { \
	++guard_failures; printf("%s:%d: guard failed: %s\n", phase, __LINE__, #c); goto done; \
} } while (0)
#define CHECK(c) do { ++checks; if (!(c)) { \
	++regressions; printf("%s:%d: %s\n", phase, __LINE__, #c); \
} } while (0)

static xui_widget find_part(xui_widget parent, xui_widget_type type, int* index)
{
	for ( xui_widget child = xuiWidgetGetFirstChild(parent); child; child = xuiWidgetGetNextSibling(child) ) {
		if ( xuiWidgetGetType(child) == type && (*index)-- == 0 ) return child;
		xui_widget part = find_part(child, type, index);
		if ( part ) return part;
	}
	return NULL;
}

static xui_widget part(xui_widget window, const char* type, int index)
{
	return find_part(xuiWindowGetClientWidget(window),
		xuiWidgetFindType(xuiWidgetGetContext(window), type), &index);
}

static int frame(xui_context ctx)
{
	return xuiDispatchPendingEvents(ctx) == XUI_OK && xuiUpdate(ctx, 0.01f) == XUI_OK &&
		xuiLayout(ctx) == XUI_OK && xuiRenderPrepare(ctx) == XUI_OK;
}

static int key(xui_context ctx, int code, unsigned modifiers)
{
	return xuiInputKeyDown(ctx, code, modifiers) == XUI_OK &&
		xuiInputKeyUp(ctx, code, 0) == XUI_OK && frame(ctx);
}

static int type_text(xui_context ctx, xui_widget input, const char* text)
{
	if ( xuiSetFocusWidget(ctx, input) != XUI_OK || !key(ctx, 'A', XUI_MOD_CTRL) ) return 0;
	for ( const unsigned char* ch = (const unsigned char*)text; *ch; ++ch ) {
		if ( xuiInputText(ctx, *ch) != XUI_OK ) return 0;
	}
	return frame(ctx) && strcmp(xuiInputGetText(input), text) == 0;
}

static int click(xui_context ctx, xui_widget widget)
{
	xui_rect_t r = xuiWidgetGetWorldRect(widget);
	int x = r.fX + r.fW / 2, y = r.fY + r.fH / 2;
	return r.fW > 0 && r.fH > 0 &&
		xuiInputPointerDown(ctx, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiInputPointerUp(ctx, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK && frame(ctx);
}

static void selection(xui_widget editor, const char* action, int start, int end)
{
	int a = -1, b = -1;
	int ret = xuiTextEditGetSelection(editor, &a, &b);
	++checks;
	printf("%s / %s: %d..%d (expected %d..%d)%s\n", phase, action, a, b, start, end,
		ret == XUI_OK && a == start && b == end ? "" : " FAIL");
	if ( ret != XUI_OK ) ++guard_failures;
	else if ( a != start || b != end ) ++regressions;
}

int main(void)
{
	const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_text_edit_desc_t text = {.iSize = sizeof(text), .sText = "x\xc3\xa9"};
	xui_test_proxy_state_t proxy;
	xui_context ctx = NULL;
	xui_font font = NULL;
	xui_widget root = NULL, editor = NULL, window, query, replace, regex, scoped, prev, next, current, all;

	phase = "setup";
	xuiTestProxyInit(&proxy);
	REQUIRE(xuiCreateEx(&desc, &ctx) == XUI_OK);
	REQUIRE(xuiSetProxy(ctx, &proxy.tProxy) == XUI_OK);
	REQUIRE(xuiSetLanguage(ctx, XUI_LANGUAGE_EN) == XUI_OK);
	REQUIRE(proxy.tProxy.fontLoadFile(&proxy.tProxy, &font, "find.ttf", 16, 0) == XUI_OK);
	REQUIRE(xuiSetDefaultFont(ctx, font) == XUI_OK);
	REQUIRE(xuiInputViewport(ctx, 920, 680) == XUI_OK);
	REQUIRE(xuiWidgetCreate(ctx, &root) == XUI_OK && xuiSetRootWidget(ctx, root) == XUI_OK);
	REQUIRE(xuiWidgetSetRect(root, (xui_rect_t){0, 0, 920, 680}) == XUI_OK);
	REQUIRE(xuiTextEditCreate(ctx, &editor, &text) == XUI_OK && xuiWidgetAddChild(root, editor) == XUI_OK);
	REQUIRE(xuiWidgetSetRect(editor, (xui_rect_t){10, 20, 600, 260}) == XUI_OK);
	REQUIRE(xuiTextEditSetSelection(editor, 0, 0) == XUI_OK);
	REQUIRE(xuiSetFocusWidget(ctx, editor) == XUI_OK && frame(ctx) && key(ctx, 'F', XUI_MOD_CTRL));
	window = xuiTextEditGetFindWindow(editor);
	REQUIRE(window && xuiWindowIsOpen(window));
	query = part(window, "input", 0); replace = part(window, "input", 1);
	prev = part(window, "button", 0); next = part(window, "button", 1);
	current = part(window, "button", 2); all = part(window, "button", 3);
	regex = part(window, "checkbox", 2); scoped = part(window, "checkbox", 4);
	REQUIRE(query && replace && prev && next && current && all && regex && scoped);
	REQUIRE(xuiGetFocusWidget(ctx) == query && !xuiCheckBoxGetChecked(regex));
	REQUIRE(click(ctx, regex) && xuiCheckBoxGetChecked(regex));
	REQUIRE(type_text(ctx, query, "a*"));

	phase = "zero-width keyboard";
	REQUIRE(key(ctx, XUI_KEY_ENTER, 0));
	selection(editor, "first Enter is inclusive", 0, 0);
	REQUIRE(key(ctx, XUI_KEY_F3, 0));
	selection(editor, "F3 advances", 1, 1);
	REQUIRE(key(ctx, XUI_KEY_ENTER, 0));
	selection(editor, "Enter crosses UTF-8 to EOF", 3, 3);
	REQUIRE(key(ctx, XUI_KEY_F3, 0));
	selection(editor, "F3 wraps to start", 0, 0);
	REQUIRE(key(ctx, XUI_KEY_F3, XUI_MOD_SHIFT));
	selection(editor, "Shift+F3 wraps to EOF", 3, 3);
	REQUIRE(key(ctx, XUI_KEY_ENTER, XUI_MOD_SHIFT));
	selection(editor, "Shift+Enter advances backward", 1, 1);
	REQUIRE(key(ctx, XUI_KEY_F3, XUI_MOD_SHIFT));
	selection(editor, "Shift+F3 reaches start", 0, 0);
	CHECK(xuiGetFocusWidget(ctx) == query);

	phase = "zero-width buttons and query change";
	REQUIRE(type_text(ctx, query, "b*"));
	REQUIRE(click(ctx, next));
	selection(editor, "edited query starts inclusively", 0, 0);
	REQUIRE(click(ctx, next));
	selection(editor, "Next advances", 1, 1);
	REQUIRE(click(ctx, prev));
	selection(editor, "Previous changes direction", 0, 0);
	REQUIRE(click(ctx, prev));
	selection(editor, "Previous wraps", 3, 3);
	REQUIRE(type_text(ctx, query, "$"));
	REQUIRE(click(ctx, next));
	selection(editor, "only match", 3, 3);
	REQUIRE(click(ctx, next) && click(ctx, prev));
	selection(editor, "single result wraps to itself", 3, 3);

	phase = "selection scope";
	REQUIRE(xuiTextEditSetText(editor, "xxxxxxx") == XUI_OK);
	REQUIRE(xuiTextEditSetSelection(editor, 2, 4) == XUI_OK);
	REQUIRE(type_text(ctx, query, "a*") && click(ctx, scoped) && xuiCheckBoxGetChecked(scoped));
	REQUIRE(click(ctx, next));
	selection(editor, "first result includes selected range end", 4, 4);
	REQUIRE(click(ctx, next));
	selection(editor, "forward wrap stays in range", 2, 2);
	REQUIRE(click(ctx, next));
	selection(editor, "next result in selected range", 3, 3);
	REQUIRE(click(ctx, prev));
	selection(editor, "previous reaches selected range start", 2, 2);
	REQUIRE(click(ctx, prev));
	selection(editor, "backward wrap stays in range", 4, 4);
	REQUIRE(click(ctx, scoped) && !xuiCheckBoxGetChecked(scoped));

	phase = "explicit offset and manual caret";
	xui_find_options_t options = {.iSize = sizeof(options), .sPattern = "a*",
		.iFlags = XUI_FIND_REGEX, .iStartOffset = 2};
	REQUIRE(xuiTextEditFindNext(editor, &options) == XUI_OK);
	selection(editor, "explicit offset locates exact empty match", 2, 2);
	REQUIRE(xuiTextEditFindNext(editor, &options) == XUI_OK);
	selection(editor, "repeated explicit offset stays inclusive", 2, 2);
	options.iStartOffset = 0;
	options.iRangeStart = 2;
	options.iRangeEnd = 4;
	REQUIRE(xuiTextEditFindNext(editor, &options) == XUI_OK);
	selection(editor, "changed range starts inclusively", 2, 2);
	REQUIRE(xuiTextEditFindNext(editor, &options) == XUI_OK);
	selection(editor, "matching range resumes", 3, 3);
	REQUIRE(xuiTextEditSetSelection(editor, 3, 3) == XUI_OK);
	REQUIRE(xuiTextEditFindNext(editor, &options) == XUI_OK);
	selection(editor, "explicit caret placement restarts", 3, 3);

	phase = "overlapping regex results";
	REQUIRE(xuiTextEditSetText(editor, "aaa") == XUI_OK);
	REQUIRE(xuiTextEditSetSelection(editor, 1, 1) == XUI_OK && type_text(ctx, query, "aa"));
	REQUIRE(click(ctx, next));
	selection(editor, "direct consuming overlap remains reachable", 1, 3);
	REQUIRE(xuiTextEditSetText(editor, "a xz") == XUI_OK);
	REQUIRE(xuiTextEditSetSelection(editor, 1, 1) == XUI_OK && type_text(ctx, query, "a x|\\b"));
	REQUIRE(click(ctx, next));
	selection(editor, "direct empty overlap outside highlights", 1, 1);
	REQUIRE(click(ctx, next));
	selection(editor, "repeat leaves the overlapping empty match", 2, 2);
	REQUIRE(click(ctx, prev));
	selection(editor, "backward repeat leaves the overlapping empty match", 1, 1);

	phase = "consuming find and replacement";
	REQUIRE(xuiTextEditSetText(editor, "ab ab") == XUI_OK);
	REQUIRE(xuiTextEditSetSelection(editor, 0, 0) == XUI_OK);
	REQUIRE(xuiSetFocusWidget(ctx, query) == XUI_OK && key(ctx, 'H', XUI_MOD_CTRL));
	REQUIRE(xuiWidgetGetVisible(replace) && click(ctx, regex) && !xuiCheckBoxGetChecked(regex));
	REQUIRE(type_text(ctx, query, "ab") && type_text(ctx, replace, "xy"));
	REQUIRE(click(ctx, next));
	selection(editor, "first consuming result", 0, 2);
	REQUIRE(click(ctx, next));
	selection(editor, "second consuming result", 3, 5);
	REQUIRE(click(ctx, next));
	selection(editor, "consuming result wraps", 0, 2);
	REQUIRE(click(ctx, prev));
	selection(editor, "consuming previous wraps", 3, 5);
	REQUIRE(click(ctx, current));
	CHECK(strcmp(xuiTextEditGetText(editor), "ab xy") == 0);
	REQUIRE(xuiTextEditUndo(editor) == XUI_OK);
	CHECK(strcmp(xuiTextEditGetText(editor), "ab ab") == 0);
	REQUIRE(click(ctx, all));
	CHECK(strcmp(xuiTextEditGetText(editor), "xy xy") == 0);

	phase = "zero-width replacement";
	REQUIRE(xuiTextEditSetText(editor, "xyz") == XUI_OK && xuiTextEditSetSelection(editor, 0, 0) == XUI_OK);
	REQUIRE(click(ctx, regex) && xuiCheckBoxGetChecked(regex));
	REQUIRE(type_text(ctx, query, "^|$") && type_text(ctx, replace, "!"));
	REQUIRE(click(ctx, next));
	selection(editor, "first anchor is active", 0, 0);
	REQUIRE(click(ctx, current));
	CHECK(strcmp(xuiTextEditGetText(editor), "!xyz") == 0);
	REQUIRE(xuiTextEditUndo(editor) == XUI_OK);
	CHECK(strcmp(xuiTextEditGetText(editor), "xyz") == 0);
	REQUIRE(click(ctx, all));
	CHECK(strcmp(xuiTextEditGetText(editor), "!xyz!") == 0);

done:
	if ( ctx && xuiDestroyChecked(ctx) != XUI_OK ) ++guard_failures;
	if ( font ) proxy.tProxy.fontDestroy(&proxy.tProxy, font);
	printf("TextEdit Find input: %d checks, %d regressions, %d guard failures\n",
		checks, regressions, guard_failures);
	return guard_failures ? 2 : regressions ? 1 : 0;
}
