#include "xui.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>

typedef struct fixture_t {
	xui_test_proxy_state_t proxy;
	xui_context context;
	xui_widget edit;
	xui_font font;
	int edit_events;
	int accessible_events;
	int event_first;
	int event_last;
	int ime_events;
	int platform_ime;
} fixture_t;

#define CHECK(expr, message) do { \
	if ( !(expr) ) { fprintf(stderr, "%s: %s\n", name, message); goto cleanup; } \
} while (0)

static int set_platform_ime(xui_proxy proxy, int enabled)
{
	fixture_t* f = proxy->pUser;
	f->platform_ime = enabled;
	return XUI_OK;
}

static int init(fixture_t* f, const char* text, int readonly)
{
	xui_text_edit_desc_t desc = {.iSize = sizeof(desc), .sText = text, .bReadonly = readonly};
	xuiTestProxyInit(&f->proxy);
	f->platform_ime = -1;
	f->proxy.tProxy.imeSetEnabled = set_platform_ime;
	if ( xuiCreate(&f->context) != XUI_OK || xuiSetProxy(f->context, &f->proxy.tProxy) != XUI_OK ||
	     f->proxy.tProxy.fontLoadFile(&f->proxy.tProxy, &f->font, "test.ttf", 14.0f, 0) != XUI_OK ) return 0;
	desc.pFont = f->font;
	return xuiTextEditCreate(f->context, &f->edit, &desc) == XUI_OK &&
		xuiSetRootWidget(f->context, f->edit) == XUI_OK &&
		xuiInputViewport(f->context, 280, 130) == XUI_OK &&
		xuiWidgetSetRect(f->edit, (xui_rect_t){0, 0, 280, 130}) == XUI_OK &&
		xuiLayout(f->context) == XUI_OK && xuiSetFocusWidget(f->context, f->edit) == XUI_OK &&
		xuiDispatchPendingEvents(f->context) == XUI_OK && xuiUpdate(f->context, 0) == XUI_OK;
}

static void finish(fixture_t* f)
{
	if ( f->context != NULL ) xuiDestroy(f->context);
	if ( f->font != NULL ) f->proxy.tProxy.fontDestroy(&f->proxy.tProxy, f->font);
}

static xui_rect_t caret(fixture_t* f, int offset)
{
	if ( xuiTextEditSetSelection(f->edit, offset, offset) != XUI_OK ) return (xui_rect_t){0};
	return xuiTextEditGetCursorRect(f->edit);
}

static int click(fixture_t* f, float x, float y)
{
	return xuiInputPointerDown(f->context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(f->context) == XUI_OK &&
		xuiInputPointerUp(f->context, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiDispatchPendingEvents(f->context) == XUI_OK;
}

static int drag(fixture_t* f, float x0, float y0, float x1, float y1)
{
	return xuiInputPointerDown(f->context, x0, y0, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(f->context) == XUI_OK &&
		xuiInputPointerMove(f->context, x1, y1, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(f->context) == XUI_OK &&
		xuiInputPointerUp(f->context, x1, y1, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiDispatchPendingEvents(f->context) == XUI_OK;
}

static int check_drag(int outside)
{
	const char* name = outside ? "blank-space drag" : "selected-glyph drag";
	const char* text = "abc\ndef\nghi";
	const char* expected = outside ? text : "a\nbcdef\nghi";
	fixture_t f = {0};
	int first = -1, last = -1, pass = 0;
	CHECK(init(&f, text, 0), "set up a multiline document");
	xui_rect_t c_start = caret(&f, 2);
	xui_rect_t c_end = caret(&f, 3);
	xui_rect_t line_two = caret(&f, 4);
	CHECK(c_start.fX < c_end.fX && c_end.fY < line_two.fY && c_end.fH > 0 && line_two.fH > 0,
		"get caret coordinates on two rows");
	CHECK(xuiTextEditSetSelection(f.edit, 1, 3) == XUI_OK, "select the last two glyphs on the first row");
	const float x = outside ? c_end.fX + 100.0f : c_start.fX + 0.75f * (c_end.fX - c_start.fX);
	CHECK(drag(&f, x, c_end.fY + c_end.fH * 0.5f,
		line_two.fX + 0.25f, line_two.fY + line_two.fH * 0.5f), "dispatch the drag to the next row");
	CHECK(xuiTextEditGetSelection(f.edit, &first, &last) == XUI_OK, "query the resulting range");
	const int unchanged = strcmp(xuiTextEditGetText(f.edit), text) == 0;
	printf("%s: document unchanged=%d, selection=[%d,%d]\n", name, unchanged, first, last);
	CHECK(strcmp(xuiTextEditGetText(f.edit), expected) == 0 && first == (outside ? 3 : 2) && last == 4,
		outside ? "blank space must start a new selection without editing the document" :
			"a drag over the last selected glyph must still move selected text");
	pass = 1;
cleanup:
	finish(&f);
	return pass;
}

static int on_edit(xui_widget widget, const xui_edit_event_t* event, void* user)
{
	fixture_t* f = user;
	if ( widget == f->edit && event->iType == XUI_EDIT_EVENT_SELECTION_CHANGED ) {
		f->edit_events++;
		f->event_first = event->iSelectionStart;
		f->event_last = event->iSelectionEnd;
	}
	if ( widget == f->edit && event->iType == XUI_EDIT_EVENT_COMPOSITION_CHANGED ) f->ime_events++;
	return XUI_OK;
}

static void on_accessibility(xui_context context, xui_widget widget,
	const xui_accessibility_event_t* event, void* user)
{
	fixture_t* f = user;
	(void)context;
	if ( widget == f->edit && event->iType == XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED ) f->accessible_events++;
}

static int check_double_click(void)
{
	const char* name = "double-click selection";
	fixture_t f = {0};
	int first = -1, last = -1, pass = 0;
	CHECK(init(&f, "one two\nthree", 0), "set up a multiline document");
	xui_rect_t c = caret(&f, 1);
	CHECK(c.fX > 0 && c.fH > 0 && xuiEditSetEvent(f.edit, on_edit, &f) == XUI_OK &&
		xuiSetAccessibilityEventCallback(f.context, on_accessibility, &f) == XUI_OK,
		"register edit and accessibility observers");
	CHECK(click(&f, c.fX + 0.25f, c.fY + c.fH * 0.5f) && xuiUpdate(f.context, 0) == XUI_OK,
		"click once and flush earlier notifications");
	f.edit_events = f.accessible_events = 0;
	CHECK(click(&f, c.fX + 0.25f, c.fY + c.fH * 0.5f) && xuiUpdate(f.context, 0) == XUI_OK &&
		xuiTextEditGetSelection(f.edit, &first, &last) == XUI_OK && first == 0 && last == 3,
		"the second click selects the word");
	printf("%s: selection=[%d,%d], edit events=%d, accessibility events=%d\n",
		name, first, last, f.edit_events, f.accessible_events);
	CHECK(f.edit_events == 1 && f.accessible_events == 1 && f.event_first == 0 && f.event_last == 3,
		"report the word selection to both observers exactly once");
	pass = 1;
cleanup:
	finish(&f);
	return pass;
}

static int ime(fixture_t* f, const char* text, int active)
{
	const int size = (int)strlen(text);
	const xui_ime_composition_t composition = {.iSize = sizeof(composition), .sText = text,
		.iTextSize = size, .bActive = active, .iCursor = size,
		.iSelectionStart = size, .iSelectionEnd = size};
	return xuiInputImeCompositionEx(f->context, &composition) == XUI_OK &&
		xuiDispatchPendingEvents(f->context) == XUI_OK;
}

static int check_readonly_ime(int initial)
{
	const char* name = initial ? "initial read-only IME" : "live read-only IME";
	const char* text = "abc\ndef";
	fixture_t f = {0};
	int pass = 0;
	CHECK(init(&f, text, initial) && xuiEditSetEvent(f.edit, on_edit, &f) == XUI_OK &&
		xuiTextEditSetSelection(f.edit, 1, 2) == XUI_OK, "focus TextEdit with a replacement selection");
	if ( !initial ) {
		CHECK(f.platform_ime == 1 && xuiHasImeCandidateRect(f.context) && ime(&f, "xy\nz", 1) && f.ime_events == 1 &&
			strcmp(xuiTextEditGetText(f.edit), text) == 0, "start an uncommitted multiline preedit");
		CHECK(xuiTextEditSetReadonly(f.edit, 1) == XUI_OK && xuiDispatchPendingEvents(f.context) == XUI_OK,
			"make the focused edit read-only during preedit");
	}
	const int readonly_rect = xuiHasImeCandidateRect(f.context);
	const int readonly_mode = xuiWidgetGetImeMode(f.edit);
	const int readonly_platform = f.platform_ime;
	const int ime_events = f.ime_events;
	CHECK(xuiGetFocusWidget(f.context) == f.edit && ime(&f, "ignored", 1) && ime(&f, "ignored", 0) &&
		f.ime_events == ime_events && strcmp(xuiTextEditGetText(f.edit), text) == 0 && !xuiTextEditCanUndo(f.edit),
		"keep focus and reject composition without changing the text or undo history");
	CHECK(xuiTextEditSetReadonly(f.edit, 0) == XUI_OK && f.platform_ime == 1 && xuiHasImeCandidateRect(f.context) &&
		ime(&f, "new preedit", 1) && ime(&f, "X", 0) && strcmp(xuiTextEditGetText(f.edit), "aXc\ndef") == 0 &&
		xuiTextEditUndo(f.edit) == XUI_OK && strcmp(xuiTextEditGetText(f.edit), text) == 0,
		"restore IME and commit one undoable replacement at the original selection");
	printf("%s: candidate rect=%d, IME mode=%d, platform IME enabled=%d\n",
		name, readonly_rect, readonly_mode, readonly_platform);
	CHECK(!readonly_rect && readonly_mode == XUI_IME_DISABLED && readonly_platform == 0,
		"do not request a platform IME session while read-only");
	pass = 1;
cleanup:
	finish(&f);
	return pass;
}

int main(void)
{
	int failures = 0;
	failures += !check_drag(1);
	failures += !check_drag(0);
	failures += !check_double_click();
	failures += !check_readonly_ime(1);
	failures += !check_readonly_ime(0);
	printf("TextEdit Round 71: %d failed\n", failures);
	return failures ? 2 : 0;
}
