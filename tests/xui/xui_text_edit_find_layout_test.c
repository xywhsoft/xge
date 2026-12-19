#include "xui.h"
#include "xui_test_recorder.h"
#include <stdio.h>
#include <string.h>

static int checks, failures;
static const char* phase;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("%s:%d: %s\n", phase, __LINE__, #c); } } while (0)
#define REQUIRE(c) do { int before = failures; CHECK(c); if (failures != before) goto done; } while (0)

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
	return find_part(window, xuiWidgetFindType(xuiWidgetGetContext(window), type), &index);
}

static int viewport(xui_context context, int w, int h)
{
	return xuiInputViewport(context, w, h) == XUI_OK && xuiDispatchPendingEvents(context) == XUI_OK;
}

static int frame(xui_context context)
{
	return xuiDispatchPendingEvents(context) == XUI_OK && xuiUpdate(context, 0.1f) == XUI_OK &&
		xuiLayout(context) == XUI_OK && xuiRenderPrepare(context) == XUI_OK;
}

static int overlaps(xui_rect_t a, xui_rect_t b)
{
	return a.fX < b.fX + b.fW && b.fX < a.fX + a.fW && a.fY < b.fY + b.fH && b.fY < a.fY + a.fH;
}

static int inside(xui_rect_t outer, xui_rect_t inner)
{
	return inner.fW > 0 && inner.fH > 0 && inner.fX >= outer.fX && inner.fY >= outer.fY &&
		inner.fX + inner.fW <= outer.fX + outer.fW && inner.fY + inner.fH <= outer.fY + outer.fH;
}

static void state(xui_context ctx, xui_widget query, xui_widget replacement, xui_widget check)
{
	int start = -1, end = -1;
	CHECK(strcmp(xuiInputGetText(query), "alpha") == 0);
	CHECK(strcmp(xuiInputGetText(replacement), "draft") == 0);
	CHECK(xuiInputGetSelection(query, &start, &end) == XUI_OK && start == 1 && end == 4);
	CHECK(xuiCheckBoxGetChecked(check) && xuiGetFocusWidget(ctx) == query);
}

int main(void)
{
	const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_text_edit_desc_t text = {.iSize = sizeof(text), .sText = "alpha beta alpha"};
	xui_test_recorder_t proxy;
	xui_context ctx = NULL;
	xui_widget root = NULL, editor = NULL, window, query, replace, scroll, button, last;
	xui_widget checks_part[5];
	xui_font small = NULL, large = NULL;
	xui_rect_t small_query, large_query, r;
	xui_scroll_model_t snapshot;

	phase = "create";
	xuiTestRecorderInit(&proxy);
	REQUIRE(xuiCreateEx(&desc, &ctx) == XUI_OK);
	REQUIRE(xuiTestRecord(ctx, &proxy.hooks) == XUI_OK);
	REQUIRE(xuiSetLanguage(ctx, XUI_LANGUAGE_EN) == XUI_OK);
	REQUIRE(proxy.hooks.fontLoadFile(&proxy.hooks, &small, "small.ttf", 14, 0) == XUI_OK);
	REQUIRE(proxy.hooks.fontLoadFile(&proxy.hooks, &large, "large.ttf", 40, 0) == XUI_OK);
	REQUIRE(xuiSetDefaultFont(ctx, small) == XUI_OK);
	REQUIRE(viewport(ctx, 920, 680));
	REQUIRE(xuiWidgetCreate(ctx, &root) == XUI_OK && xuiSetRootWidget(ctx, root) == XUI_OK);
	REQUIRE(xuiWidgetSetRect(root, (xui_rect_t){0,0,920,680}) == XUI_OK);
	REQUIRE(xuiTextEditCreate(ctx, &editor, &text) == XUI_OK && xuiWidgetAddChild(root, editor) == XUI_OK);
	REQUIRE(xuiWidgetSetRect(editor, (xui_rect_t){10,20,400,140}) == XUI_OK);
	REQUIRE(frame(ctx) && xuiTextEditOpenReplace(editor) == XUI_OK && frame(ctx));
	window = xuiTextEditGetFindWindow(editor);
	REQUIRE(window);
	query = part(window, "input", 0); replace = part(window, "input", 1);
	button = part(window, "button", 3); last = part(window, "checkbox", 4);
	scroll = part(window, "scrollview", 0);
	for ( int i = 0; i < 5; ++i ) checks_part[i] = part(window, "checkbox", i);
	REQUIRE(query && replace && button && last && checks_part[0]);
	REQUIRE(xuiInputSetText(query, "alpha") == XUI_OK && xuiInputSetText(replace, "draft") == XUI_OK);
	REQUIRE(xuiInputSetSelection(query, 1, 4) == XUI_OK && xuiCheckBoxSetChecked(checks_part[0], 1) == XUI_OK);
	small_query = xuiWidgetGetRect(query);
	int small_height = xuiWidgetGetRect(window).fH, small_button = xuiWidgetGetRect(button).fW, large_height;
	CHECK(xuiWidgetGetRect(checks_part[0]).fY == xuiWidgetGetRect(last).fY);
	r = xuiWidgetGetRect(window);
	r.fX = 64;
	r.fY = 46;
	CHECK(xuiWidgetSetRect(window, r) == XUI_OK);

	phase = "live-large";
	REQUIRE(xuiSetDefaultFont(ctx, large) == XUI_OK);
	REQUIRE(xuiLayout(ctx) == XUI_OK);
	large_query = xuiWidgetGetRect(query);
	large_height = xuiWidgetGetRect(window).fH;
	CHECK(large_query.fH > small_query.fH && large_query.fH >= 40);
	CHECK(xuiWidgetGetRect(button).fW > small_button && xuiWidgetGetRect(window).fH > small_height);
	CHECK(xuiWidgetGetRect(window).fX == 64 && xuiWidgetGetRect(window).fY == 46);
	CHECK(xuiWindowGetTitleBarRect(window).fH >= 40);
	CHECK(xuiWidgetGetRect(last).fY > xuiWidgetGetRect(checks_part[0]).fY);
	state(ctx, query, replace, checks_part[0]);
	for ( int i = 0; i < 5; ++i ) {
		xui_vec2_t m = {0};
		r = xuiWidgetGetRect(checks_part[i]);
		CHECK(xuiWidgetMeasureContent(checks_part[i], (xui_vec2_t){XUI_LAYOUT_UNBOUNDED,XUI_LAYOUT_UNBOUNDED}, &m) == XUI_OK);
		CHECK(r.fW >= m.fX && r.fH >= m.fY);
		for ( int j = 0; j < i; ++j ) CHECK(!overlaps(r, xuiWidgetGetRect(checks_part[j])));
	}
	CHECK(scroll && xuiScrollViewGetScrollSnapshot(scroll, &snapshot) == XUI_OK &&
		snapshot.fContentWidth <= snapshot.tViewportRect.fW && snapshot.fContentHeight <= snapshot.tViewportRect.fH);

	phase = "small viewport";
	REQUIRE(viewport(ctx, 340, 190) && frame(ctx));
	CHECK(inside((xui_rect_t){0,0,340,190}, xuiWidgetGetWorldRect(window)));
	CHECK(scroll && xuiScrollViewGetScrollSnapshot(scroll, &snapshot) == XUI_OK &&
		snapshot.fContentHeight > snapshot.tViewportRect.fH);
	state(ctx, query, replace, checks_part[0]);
	if ( scroll ) {
		REQUIRE(xuiSetFocusWidget(ctx, last) == XUI_OK && frame(ctx));
		CHECK(xuiScrollViewGetScrollSnapshot(scroll, &snapshot) == XUI_OK && snapshot.fScrollY > 0);
		r = xuiWidgetGetWorldRect(last);
		CHECK(inside(xuiWidgetGetWorldRect(xuiScrollViewGetViewportWidget(scroll)), r));
		int x = r.fX + r.fW / 2, y = r.fY + r.fH / 2;
		REQUIRE(xuiInputPointerDown(ctx, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
		REQUIRE(xuiInputPointerUp(ctx, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK && frame(ctx));
		CHECK(xuiCheckBoxGetChecked(last));
	}

	phase = "translation and reuse";
	REQUIRE(viewport(ctx, 920, 680) && frame(ctx));
	xui_language language = xuiCreateLanguage(ctx, "find-layout-test", "Find Layout Test", XUI_LANGUAGE_EN);
	REQUIRE(language);
	REQUIRE(xuiLanguageSetText(ctx, language, XUI_TR_REPLACE_ALL, "Replace all matches in the current document") == XUI_OK);
	r = xuiWidgetGetRect(button);
	REQUIRE(xuiSetLanguage(ctx, xuiGetLanguageId(language)) == XUI_OK && frame(ctx));
	CHECK(xuiWidgetGetRect(button).fW > r.fW);
	REQUIRE(xuiInputKeyDown(ctx, 'F', XUI_MOD_CTRL) == XUI_OK && frame(ctx));
	CHECK(xuiTextEditGetFindWindow(editor) == window && !xuiWidgetGetVisible(replace) && xuiGetFocusWidget(ctx) == query);
	REQUIRE(xuiInputKeyUp(ctx, 'F', XUI_MOD_CTRL) == XUI_OK);
	REQUIRE(xuiInputKeyDown(ctx, XUI_KEY_ESCAPE, 0) == XUI_OK && frame(ctx));
	CHECK(!xuiWindowIsOpen(window) && xuiGetFocusWidget(ctx) == editor);
	REQUIRE(xuiSetDefaultFont(ctx, small) == XUI_OK && xuiTextEditOpenReplace(editor) == XUI_OK && frame(ctx));
	CHECK(xuiTextEditGetFindWindow(editor) == window && xuiWidgetGetRect(query).fH == small_query.fH);
	CHECK(xuiWidgetGetVisible(replace) && xuiGetFocusWidget(ctx) == query);
	int measures = xuiTestRecorderGetTextMeasureCount(&proxy);
	REQUIRE(frame(ctx) && frame(ctx));
	CHECK(xuiTestRecorderGetTextMeasureCount(&proxy) == measures);
	printf("Find query height %d -> %d px, replacement height %d -> %d px\n",
		small_query.fH, large_query.fH, small_height, large_height);

done:
	if ( ctx ) CHECK(xuiDestroyChecked(ctx) == XUI_OK);
	if ( small ) proxy.hooks.fontDestroy(&proxy.hooks, small);
	if ( large ) proxy.hooks.fontDestroy(&proxy.hooks, large);
	printf("TextEdit Find layout: %d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
