#include "xui.h"
#include "xui_test_proxy.h"
#include <stdio.h>
#include <string.h>

static int checks, failures;
static const char* phase;
static xui_draw_text_proc base_draw;
static const char* table_heading;
static xui_font table_font, table_body_font;

#define CHECK(e) do { ++checks; if (!(e)) { ++failures; printf("%s:%d: %s\n", phase, __LINE__, #e); } } while (0)
#define REQUIRE(e) do { ++checks; if (!(e)) { ++failures; printf("%s:%d: %s\n", phase, __LINE__, #e); goto done; } } while (0)

static int draw(xui_proxy proxy, xui_draw_context target, const xui_text_item_t* item,
	xui_rect_t rect, uint32_t color, uint32_t flags)
{
	if ( item && item->sText && table_heading ) {
		static const char preview[] = "alpha beta alpha";
		size_t n = item->iTextSize < 0 ? strlen(item->sText) : (size_t)item->iTextSize;
		if ( strlen(table_heading) == n && memcmp(item->sText, table_heading, n) == 0 )
			table_font = item->pFont;
		if ( (flags & XUI_TEXT_ALIGN_MIDDLE) && n == sizeof(preview) - 1 &&
			 memcmp(item->sText, preview, n) == 0 )
			table_body_font = item->pFont;
	}
	return base_draw(proxy, target, item, rect, color, flags);
}

static xui_widget find_child(xui_widget widget, xui_widget_type type, int* index)
{
	for ( xui_widget child = xuiWidgetGetFirstChild(widget); child; child = xuiWidgetGetNextSibling(child) ) {
		if ( xuiWidgetGetType(child) == type && (*index)-- == 0 ) return child;
		xui_widget match = find_child(child, type, index);
		if ( match ) return match;
	}
	return NULL;
}

static xui_widget child(xui_widget window, const char* type, int index)
{
	return find_child(window, xuiWidgetFindType(xuiWidgetGetContext(window), type), &index);
}

static int frame(xui_context ctx)
{
	table_font = table_body_font = NULL;
	return xuiDispatchPendingEvents(ctx) == XUI_OK &&
		xuiUpdate(ctx, 0.1f) == XUI_OK && xuiLayout(ctx) == XUI_OK &&
		xuiRenderPrepare(ctx) == XUI_OK;
}

static int add_editor(xui_context ctx, xui_widget root, xui_widget* out,
	int code, const char* text, xui_font font)
{
	const xui_code_edit_desc_t c = {.iSize = sizeof(c), .sText = text, .pFont = font};
	const xui_text_edit_desc_t t = {.iSize = sizeof(t), .sText = text, .pFont = font};
	return (code ? xuiCodeEditCreate(ctx, out, &c) : xuiTextEditCreate(ctx, out, &t)) == XUI_OK &&
		xuiWidgetSetRect(*out, (xui_rect_t){0, 0, 500, 160}) == XUI_OK &&
		xuiWidgetAddChild(root, *out) == XUI_OK;
}

static void check_fonts(xui_widget window, xui_font effective, xui_font raw, int code)
{
	xui_widget query = child(window, "input", 0), replacement = child(window, "input", 1);
	xui_widget button = child(window, "button", 0), check = child(window, "checkbox", 0);
	xui_widget label = child(window, "label", 0);
	CHECK(query && xuiInputGetFont(query) == effective);
	CHECK(replacement && xuiInputGetFont(replacement) == effective);
	CHECK(button && xuiButtonGetFont(button) == effective);
	CHECK(check && xuiCheckBoxGetFont(check) == effective);
	CHECK(label && xuiLabelGetFont(label) == effective);
	CHECK(xuiWindowGetFont(window) == raw);
	if ( code ) {
		xui_widget table = child(window, "tableview", 0);
		CHECK(table && xuiTableViewGetFont(table) == raw);
	}
}

static void check_state(xui_widget query, xui_widget replacement, xui_widget check)
{
	int start = -1, end = -1;
	CHECK(strcmp(xuiInputGetText(query), "alpha") == 0);
	CHECK(strcmp(xuiInputGetText(replacement), "changed") == 0);
	CHECK(xuiInputGetSelection(query, &start, &end) == XUI_OK && start == 1 && end == 4);
	CHECK(xuiCheckBoxGetChecked(check));
}

static void check_code_find_accessibility(xui_context ctx, xui_widget query,
	xui_widget replacement, xui_widget check, xui_widget table)
{
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	CHECK(xuiWidgetGetAccessibleNode(query, 0, &node) == XUI_OK &&
		node.iRole == XUI_ACCESSIBLE_ROLE_TEXTBOX && node.sName &&
		strcmp(node.sName, xuiTranslate(ctx, XUI_TR_FIND_PLACEHOLDER)) == 0 &&
		node.sValue && strcmp(node.sValue, "alpha") == 0 && (node.iState & XUI_ACCESSIBLE_STATE_FOCUSED));
	CHECK(node.iTextStart == 1 && node.iTextEnd == 4 &&
		(node.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_VALUE)));
	CHECK(xuiWidgetGetAccessibleNode(replacement, 0, &node) == XUI_OK &&
		node.iRole == XUI_ACCESSIBLE_ROLE_TEXTBOX && node.sName &&
		strcmp(node.sName, xuiTranslate(ctx, XUI_TR_REPLACE_PLACEHOLDER)) == 0);
	CHECK(xuiWidgetGetAccessibleNode(check, 0, &node) == XUI_OK &&
		node.iRole == XUI_ACCESSIBLE_ROLE_CHECKBOX && (node.iState & XUI_ACCESSIBLE_STATE_CHECKED) &&
		(node.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_TOGGLE)));
	CHECK(xuiWidgetGetAccessibleNode(table, 0, &node) == XUI_OK &&
		node.iRole == XUI_ACCESSIBLE_ROLE_TABLE && node.iRowCount == 2);
	int first_selected_cell = 1 + node.iColumnCount;
	CHECK(first_selected_cell > 1 && xuiWidgetGetAccessibleNode(table, first_selected_cell, &node) == XUI_OK &&
		node.iRole == XUI_ACCESSIBLE_ROLE_CELL && node.iRow == 1 && (node.iState & XUI_ACCESSIBLE_STATE_SELECTED));
}

static int apply_theme_font(xui_context ctx, xui_font font)
{
	xui_theme_t theme = {.iSize = sizeof(theme)};
	if ( xuiGetTheme(ctx, &theme) != XUI_OK ) return 0;
	theme.pFont = font;
	return xuiSetTheme(ctx, &theme) == XUI_OK;
}

static void run_find(int code, int shared)
{
	const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_test_proxy_state_t proxy;
	xui_context ctx = NULL;
	xui_widget root = NULL, editor = NULL, target = NULL, window = NULL;
	xui_code_find_scope scope = NULL;
	xui_font small = NULL, large = NULL, same_metrics = NULL;
	xui_widget query, replacement, check, button, table;
	float height;
	int row = -1;
	int (*open)(xui_widget) = code ? xuiCodeEditOpenReplace : xuiTextEditOpenReplace;
	int (*set_font)(xui_widget, xui_font) = code ? xuiCodeEditSetFont : xuiTextEditSetFont;
	xui_widget (*get_window)(xui_widget) = code ? xuiCodeEditGetFindWindow : xuiTextEditGetFindWindow;

	phase = shared ? "shared/create" : code ? "CodeEdit/create" : "TextEdit/create";
	xuiTestProxyInit(&proxy);
	base_draw = proxy.tProxy.drawText;
	proxy.tProxy.drawText = draw;
	REQUIRE(xuiCreateEx(&desc, &ctx) == XUI_OK);
	REQUIRE(xuiSetProxy(ctx, &proxy.tProxy) == XUI_OK);
	REQUIRE(proxy.tProxy.fontLoadFile(&proxy.tProxy, &small, "small.ttf", 14, 0) == XUI_OK);
	REQUIRE(proxy.tProxy.fontLoadFile(&proxy.tProxy, &large, "large.ttf", 25, 0) == XUI_OK);
	REQUIRE(xuiSetDefaultFont(ctx, small) == XUI_OK);
	REQUIRE(xuiInputViewport(ctx, 1100, 780) == XUI_OK);
	REQUIRE(xuiWidgetCreate(ctx, &root) == XUI_OK);
	REQUIRE(xuiSetRootWidget(ctx, root) == XUI_OK);
	REQUIRE(xuiWidgetSetRect(root, (xui_rect_t){0, 0, 1100, 780}) == XUI_OK);
	REQUIRE(add_editor(ctx, root, &editor, code, "alpha beta alpha", shared ? large : NULL));
	table_heading = code ? xuiTranslate(ctx, XUI_TR_FIND_COL_CONTENT) : NULL;
	if ( shared ) {
		REQUIRE(add_editor(ctx, root, &target, code, "prefix alpha", small));
		REQUIRE(xuiCodeFindScopeCreate(&scope) == XUI_OK);
		REQUIRE(xuiCodeEditSetFindScope(editor, scope) == XUI_OK);
		REQUIRE(xuiCodeEditSetFindScope(target, scope) == XUI_OK);
	}
	REQUIRE(open(editor) == XUI_OK);
	window = get_window(editor);
	REQUIRE(window != NULL);
	if ( code ) REQUIRE(xuiWidgetSetRect(window, (xui_rect_t){16, 16, 720, 590}) == XUI_OK);
	query = child(window, "input", 0);
	replacement = child(window, "input", 1);
	check = child(window, "checkbox", 0);
	button = child(window, "button", 0);
	table = code ? child(window, "tableview", 0) : NULL;
	REQUIRE(query && replacement && check && button && (!code || table));
	check_fonts(window, small, NULL, code);
	REQUIRE(xuiInputSetText(query, "alpha") == XUI_OK);
	REQUIRE(xuiInputSetText(replacement, "changed") == XUI_OK);
	REQUIRE(xuiCheckBoxSetChecked(check, 1) == XUI_OK);
	/* Programmatic input changes do not dispatch the dialog's search callback. */
	if ( code ) REQUIRE(open(editor) == XUI_OK);
	REQUIRE(xuiInputSetSelection(query, 1, 4) == XUI_OK);
	REQUIRE(frame(ctx));
	height = xuiWidgetGetPreferredSize(query).fY;
	if ( table ) {
		CHECK(table_font == small);
		CHECK(table_body_font == small);
		CHECK(xuiTableViewGetRowCount(table) == 2);
		CHECK(xuiTableViewSetSelectedRow(table, 1) == XUI_OK);
		row = xuiTableViewGetSelectedRow(table);
		CHECK(row == 1);
		check_code_find_accessibility(ctx, query, replacement, check, table);
	}

	phase = shared ? "shared/live-default" : code ? "CodeEdit/live-default" : "TextEdit/live-default";
	REQUIRE(xuiSetDefaultFont(ctx, large) == XUI_OK);
	REQUIRE(frame(ctx));
	check_fonts(window, large, NULL, code);
	check_state(query, replacement, check);
	CHECK(xuiGetFocusWidget(ctx) == query && get_window(editor) == window);
	if ( table ) {
		CHECK(table_font == large);
		CHECK(table_body_font == large);
		CHECK(xuiWidgetGetPreferredSize(query).fY > height);
		CHECK(xuiTableViewGetSelectedRow(table) == row);

		phase = shared ? "shared/same-metrics" : "CodeEdit/same-metrics";
		height = xuiWidgetGetPreferredSize(query).fY;
		REQUIRE(proxy.tProxy.fontLoadFile(&proxy.tProxy, &same_metrics, "same-metrics.ttf", 25, 0) == XUI_OK);
		REQUIRE(xuiSetDefaultFont(ctx, same_metrics) == XUI_OK);
		REQUIRE(frame(ctx));
		CHECK(table_font == same_metrics);
		CHECK(table_body_font == same_metrics);
		CHECK(xuiWidgetGetPreferredSize(query).fY == height);
		CHECK(xuiTableViewGetSelectedRow(table) == row);
		REQUIRE(frame(ctx));
		CHECK(!table_font && !table_body_font);
		REQUIRE(xuiSetDefaultFont(ctx, large) == XUI_OK);
		REQUIRE(frame(ctx));
	}

	if ( shared ) {
		phase = "shared/rebind";
		CHECK(xuiCodeFindScopeSetActiveEditor(scope, target) == XUI_OK);
		CHECK(set_font(editor, small) == XUI_OK && set_font(target, small) == XUI_OK);
		REQUIRE(frame(ctx));
		check_fonts(window, large, NULL, code);
		check_state(query, replacement, check);
		CHECK(xuiCodeFindScopeGetActiveEditor(scope) == target && get_window(target) == window);
		CHECK(xuiTableViewGetRowCount(table) == 1);
		CHECK(xuiCodeFindScopeFindNext(scope, 0) == XUI_OK);
		int start = -1, end = -1;
		CHECK(xuiEditGetSelection(target, &start, &end) == XUI_OK && start == 7 && end == 12);
	} else {
		phase = code ? "CodeEdit/equal-pin" : "TextEdit/equal-pin";
		CHECK(set_font(editor, large) == XUI_OK);
		REQUIRE(frame(ctx));
		check_fonts(window, large, large, code);
		CHECK(apply_theme_font(ctx, small));
		REQUIRE(frame(ctx));
		check_fonts(window, large, large, code);
		check_state(query, replacement, check);
		phase = code ? "CodeEdit/reset" : "TextEdit/reset";
		CHECK(set_font(editor, NULL) == XUI_OK);
		REQUIRE(frame(ctx));
		check_fonts(window, small, NULL, code);
		check_state(query, replacement, check);
	}

	phase = shared ? "shared/reopen" : code ? "CodeEdit/reopen" : "TextEdit/reopen";
	CHECK(xuiWindowSetOpen(window, 0) == XUI_OK);
	CHECK(apply_theme_font(ctx, shared ? small : large));
	REQUIRE(open(editor) == XUI_OK);
	REQUIRE(frame(ctx));
	CHECK(get_window(editor) == window && child(window, "input", 0) == query);
	check_fonts(window, shared ? small : large, NULL, code);
	CHECK(strcmp(xuiInputGetText(query), "alpha") == 0 && strcmp(xuiInputGetText(replacement), "changed") == 0);
	CHECK(xuiCheckBoxGetChecked(check));
	if ( table ) CHECK(table_font == (shared ? small : large));

done:
	table_heading = NULL;
	if ( scope ) CHECK(xuiCodeFindScopeDestroyChecked(scope) == XUI_OK);
	if ( ctx ) CHECK(xuiDestroyChecked(ctx) == XUI_OK);
	if ( small ) proxy.tProxy.fontDestroy(&proxy.tProxy, small);
	if ( large ) proxy.tProxy.fontDestroy(&proxy.tProxy, large);
	if ( same_metrics ) proxy.tProxy.fontDestroy(&proxy.tProxy, same_metrics);
}

int main(void)
{
	run_find(0, 0);
	run_find(1, 0);
	run_find(1, 1);
	printf("xui_find_default_font_test: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
