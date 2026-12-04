#include "xui.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>

typedef struct {
	xui_context context;
	xui_widget terminal;
	xui_test_proxy_state_t* proxy;
	char input[8192];
	int inputSize;
	int x;
	int y;
	int selectionCleared;
	int unexpectedSelectionEvent;
} fixture_t;

#define CHECK(expr) do { if (!(expr)) { \
	printf("  line %d: %s\n", __LINE__, #expr); return 0; } } while (0)

static void on_input(xui_widget widget, const uint8_t* data, int size, void* user)
{
	fixture_t* f = user;
	(void)widget;
	if (size > 0 && size <= (int)sizeof(f->input) - f->inputSize) {
		memcpy(f->input + f->inputSize, data, (size_t)size);
		f->inputSize += size;
	}
}

static int write_output(const fixture_t* f, const char* text)
{
	return xuiTerminalWriteText(f->terminal, text) == XUI_OK &&
		xuiTerminalFlush(f->terminal) == XUI_OK;
}

static int input_is(const fixture_t* f, const char* expected)
{
	return f->inputSize == (int)strlen(expected) &&
		memcmp(f->input, expected, (size_t)f->inputSize) == 0;
}

static int has_offset(const fixture_t* f, float expected)
{
	xui_scroll_model_t scroll;
	float offset;
	return xuiTerminalGetScrollSnapshot(f->terminal, &scroll) == XUI_OK &&
		xuiScrollModelGetOffset(&scroll, NULL, &offset) == XUI_OK && offset == expected;
}

static int populate_history(const fixture_t* f)
{
	CHECK(write_output(f, "zero\r\none\r\ntwo\r\nthree\r\nfour\r\nfive\r\nsix\r\nseven"));
	CHECK(has_offset(f, 64.0f));
	return 1;
}

static int populate_wrapped_history(const fixture_t* f)
{
	CHECK(xuiTerminalResize(f->terminal, 8, 2) == XUI_OK);
	CHECK(xuiTerminalSetScrollbackLimit(f->terminal, 4) == XUI_OK);
	CHECK(write_output(f, "ABCDEFGHijklmnopQRSTUV\r\none\r\ntwo\r\nthree\r\nfour\r\nfive"));
	CHECK(has_offset(f, 96.0f));
	return 1;
}

static int selection_is(const fixture_t* f, const char* expected)
{
	char selected[64];
	int size = xuiTerminalGetSelectionText(f->terminal, selected, sizeof(selected));
	if (size == (int)strlen(expected) && strcmp(selected, expected) == 0) return 1;
	printf("  expected selection '%s', got '%.*s' (%d bytes)\n", expected,
		size > 0 && size < (int)sizeof(selected) ? size : 0, selected, size);
	return 0;
}

static int prepare_scrolled_selection(fixture_t* f)
{
	CHECK(populate_history(f));
	CHECK(xuiTerminalSetSelectionRange(f->terminal, 1, 0, 1, 3) == XUI_OK);
	CHECK(xuiTerminalSetScrollOffset(f->terminal, 16.0f) == XUI_OK);
	CHECK(selection_is(f, "one") && has_offset(f, 16.0f));
	return 1;
}

static int send_key(fixture_t* f, int key, uint32_t modifiers)
{
	uint32_t result = 0;
	int status = xuiInputKeyDownEx(f->context, key, modifiers, &result);
	if (status != XUI_OK || result != XUI_INPUT_RESULT_CONSUMED) {
		printf("  key %#x modifiers %#x: status %d, flags %#x\n",
			(unsigned)key, (unsigned)modifiers, status, (unsigned)result);
		return 0;
	}
	return 1;
}

static int paste_was_noop(const fixture_t* f)
{
	xui_scroll_model_t scroll;
	float offset;
	int selected = selection_is(f, "one");
	CHECK(xuiTerminalGetScrollSnapshot(f->terminal, &scroll) == XUI_OK);
	CHECK(xuiScrollModelGetOffset(&scroll, NULL, &offset) == XUI_OK);
	if (f->inputSize == 0 && offset == 16.0f && selected) return 1;
	printf("  expected no paste at offset 16, got %d bytes at offset %g\n", f->inputSize, (double)offset);
	return 0;
}

static int scrolled_clipboard_shortcuts(fixture_t* f)
{
	CHECK(prepare_scrolled_selection(f));
	CHECK(send_key(f, 'C', XUI_MOD_CTRL | XUI_MOD_SHIFT));
	CHECK(strcmp(xuiTestProxyGetClipboardText(f->proxy), "one") == 0);
	CHECK(input_is(f, "") && has_offset(f, 16.0f) && selection_is(f, "one"));
	CHECK(xuiTestProxySetClipboardText(f->proxy, "paste\n") == XUI_OK);
	CHECK(send_key(f, 'V', XUI_MOD_CTRL | XUI_MOD_SHIFT));
	CHECK(input_is(f, "paste\n") && has_offset(f, 64.0f) && selection_is(f, "one"));
	f->inputSize = 0;
	CHECK(xuiTerminalSetScrollOffset(f->terminal, 16.0f) == XUI_OK);
	CHECK(write_output(f, "\x1b[?2004h"));
	CHECK(send_key(f, 'V', XUI_MOD_CTRL | XUI_MOD_SHIFT));
	CHECK(input_is(f, "\x1b[200~paste\n\x1b[201~"));
	CHECK(has_offset(f, 64.0f) && selection_is(f, "one"));
	return 1;
}

static int scrolled_long_clipboard_paste(fixture_t* f)
{
	char expected[6 + 4096 + 6 + 1];
	CHECK(prepare_scrolled_selection(f));
	CHECK(xuiTerminalSetBracketedPaste(f->terminal, 1) == XUI_OK);
	memcpy(expected, "\x1b[200~", 6);
	memset(expected + 6, 'x', 4096);
	expected[6 + 4096] = '\0';
	CHECK(xuiTestProxySetClipboardText(f->proxy, expected + 6) == XUI_OK);
	memcpy(expected + 6 + 4096, "\x1b[201~", 7);
	CHECK(send_key(f, 'V', XUI_MOD_CTRL | XUI_MOD_SHIFT));
	CHECK(input_is(f, expected) && has_offset(f, 64.0f) && selection_is(f, "one"));
	return 1;
}

static int scrolled_tui_control_keys(fixture_t* f)
{
	static const struct { int key; uint32_t modifiers; const char* bytes; } keys[] = {
		{'A', XUI_MOD_CTRL, "\x01"}, {'C', XUI_MOD_CTRL, "\x03"},
		{'V', XUI_MOD_CTRL, "\x16"}, {'X', XUI_MOD_CTRL, "\x18"},
		{XUI_KEY_BACKSPACE, XUI_MOD_CTRL, "\x08"},
		{XUI_KEY_INSERT, XUI_MOD_CTRL, "\x1b[2;5~"},
		{XUI_KEY_INSERT, XUI_MOD_SHIFT, "\x1b[2;2~"},
	};
	CHECK(prepare_scrolled_selection(f));
	CHECK(xuiTestProxySetClipboardText(f->proxy, "sentinel") == XUI_OK);
	for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
		f->inputSize = 0;
		CHECK(xuiTerminalSetScrollOffset(f->terminal, 16.0f) == XUI_OK);
		CHECK(send_key(f, keys[i].key, keys[i].modifiers));
		CHECK(input_is(f, keys[i].bytes) && has_offset(f, 64.0f) && selection_is(f, "one"));
		CHECK(strcmp(xuiTestProxyGetClipboardText(f->proxy), "sentinel") == 0);
	}
	return 1;
}

static int clipboard_unavailable(xui_proxy proxy, char* text, int capacity)
{
	if (capacity > 0) text[0] = '\0';
	return XUI_ERROR_BACKEND_FAILED;
}

static int clipboard_becomes_empty(xui_proxy proxy, char* text, int capacity)
{
	if (capacity > 4096) {
		text[0] = '\0';
		return 0;
	}
	memset(text, 'x', (size_t)capacity - 1);
	text[capacity - 1] = '\0';
	return 4096;
}

static int clipboard_grows(xui_proxy proxy, char* text, int capacity)
{
	memset(text, 'x', (size_t)capacity - 1);
	text[capacity - 1] = '\0';
	return capacity;
}

static int empty_clipboard_paste(fixture_t* f)
{
	CHECK(prepare_scrolled_selection(f));
	CHECK(xuiTerminalSetBracketedPaste(f->terminal, 1) == XUI_OK);
	CHECK(send_key(f, 'V', XUI_MOD_CTRL | XUI_MOD_SHIFT));
	CHECK(xuiEditPaste(f->terminal) == XUI_OK);
	CHECK(paste_was_noop(f));
	return 1;
}

static int unavailable_clipboard_paste(fixture_t* f)
{
	CHECK(prepare_scrolled_selection(f));
	CHECK(xuiTerminalSetBracketedPaste(f->terminal, 1) == XUI_OK);
	f->proxy->onClipboardGetText = clipboard_unavailable;
	CHECK(xuiEditPaste(f->terminal) == XUI_ERROR_BACKEND_FAILED);
	CHECK(send_key(f, 'V', XUI_MOD_CTRL | XUI_MOD_SHIFT));
	CHECK(paste_was_noop(f));
	return 1;
}

static int empty_paste_text(fixture_t* f)
{
	CHECK(prepare_scrolled_selection(f));
	CHECK(xuiTerminalSetBracketedPaste(f->terminal, 1) == XUI_OK);
	CHECK(xuiTerminalPasteText(f->terminal, "") == XUI_OK);
	CHECK(paste_was_noop(f));
	return 1;
}

static int paste_clipboard_cleared_during_read(fixture_t* f)
{
	CHECK(prepare_scrolled_selection(f));
	CHECK(xuiTerminalSetBracketedPaste(f->terminal, 1) == XUI_OK);
	f->proxy->onClipboardGetText = clipboard_becomes_empty;
	CHECK(send_key(f, 'V', XUI_MOD_CTRL | XUI_MOD_SHIFT));
	CHECK(paste_was_noop(f));
	return 1;
}

static int paste_clipboard_grown_during_read(fixture_t* f)
{
	CHECK(prepare_scrolled_selection(f));
	CHECK(xuiTerminalSetBracketedPaste(f->terminal, 1) == XUI_OK);
	f->proxy->onClipboardGetText = clipboard_grows;
	CHECK(send_key(f, 'V', XUI_MOD_CTRL | XUI_MOD_SHIFT));
	CHECK(paste_was_noop(f));
	CHECK(xuiEditPaste(f->terminal) == XUI_ERROR_BUFFER_TOO_SMALL);
	return 1;
}

static int eviction_preserves_viewport(fixture_t* f)
{
	int line;
	CHECK(populate_wrapped_history(f));
	CHECK(xuiTerminalFindText(f->terminal, "two", 0, &line, NULL) == 1 && line == 4);
	CHECK(xuiTerminalSetScrollOffset(f->terminal, 69.0f) == XUI_OK);
	CHECK(write_output(f, "\r\nsix"));
	/* Three display rows were evicted; keep both the top row and its pixel remainder. */
	CHECK(has_offset(f, 21.0f));
	CHECK(xuiTerminalGetFindMatch(f->terminal, &line, NULL, NULL) == 1 && line == 1);
	CHECK(write_output(f, "\r\nseven\r\neight"));
	CHECK(has_offset(f, 0.0f));
	CHECK(xuiTerminalGetFindMatch(f->terminal, NULL, NULL, NULL) == 0);
	return 1;
}

static int eviction_preserves_selection(fixture_t* f)
{
	CHECK(populate_wrapped_history(f));
	/* Reverse selection across history and the live row that is about to enter history. */
	CHECK(xuiTerminalSetSelectionRange(f->terminal, 6, 2, 4, 1) == XUI_OK);
	CHECK(selection_is(f, "wo\nthree\nfo"));
	CHECK(write_output(f, "\r\nsix"));
	CHECK(selection_is(f, "wo\nthree\nfo"));
	CHECK(has_offset(f, 64.0f));
	CHECK(write_output(f, "\r\nseven\r\neight"));
	CHECK(selection_is(f, "three\nfo"));
	CHECK(write_output(f, "\r\nnine\r\nten"));
	CHECK(selection_is(f, ""));
	CHECK(has_offset(f, 64.0f));
	return 1;
}

static int eviction_clips_wrapped_selection(fixture_t* f)
{
	CHECK(populate_wrapped_history(f));
	CHECK(xuiTerminalSetSelectionRange(f->terminal, 2, 4, 4, 2) == XUI_OK);
	CHECK(selection_is(f, "UV\none\ntw"));
	CHECK(write_output(f, "\r\nsix"));
	CHECK(selection_is(f, "one\ntw"));
	return 1;
}

static int eviction_preserves_drag(fixture_t* f)
{
	CHECK(xuiTerminalSetScrollbackLimit(f->terminal, 4) == XUI_OK);
	CHECK(populate_history(f));
	CHECK(xuiTerminalSetScrollOffset(f->terminal, 32.0f) == XUI_OK);
	CHECK(xuiInputPointerDown(f->context, f->x + 8, f->y,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	CHECK(xuiInputPointerMove(f->context, f->x + 24, f->y, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	CHECK(selection_is(f, "wo"));
	CHECK(write_output(f, "\r\neight"));
	CHECK(xuiGetPointerCapture(f->context) == f->terminal);
	CHECK(selection_is(f, "wo"));
	CHECK(xuiInputPointerMove(f->context, f->x + 16, f->y, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	CHECK(xuiInputPointerUp(f->context, f->x + 16, f->y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	CHECK(xuiGetPointerCapture(f->context) == NULL);
	CHECK(selection_is(f, "w"));
	return 1;
}

static int protocol_reply_keeps_history(fixture_t* f)
{
	CHECK(populate_history(f));
	CHECK(xuiTerminalSetScrollOffset(f->terminal, 5.0f) == XUI_OK);
	CHECK(write_output(f, "\r\neight\x1b[5n\x1b[6n\x1b[c"));
	CHECK(input_is(f, "\x1b[0n\x1b[4;6R\x1b[?1;2c"));
	CHECK(has_offset(f, 5.0f));
	CHECK(xuiInputKeyDown(f->context, XUI_KEY_ENTER, 0) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	CHECK(input_is(f, "\x1b[0n\x1b[4;6R\x1b[?1;2c\r"));
	CHECK(has_offset(f, 80.0f));
	return 1;
}

static int secondary_da_has_no_nul(fixture_t* f)
{
	CHECK(write_output(f, "\x1b[>c\x1b[5n"));
	CHECK(input_is(f, "\x1b[>0;1;0c\x1b[0n"));
	return 1;
}

static int focus_report_keeps_history(fixture_t* f)
{
	CHECK(populate_history(f));
	CHECK(write_output(f, "\x1b[?1004h"));
	CHECK(xuiTerminalSetScrollOffset(f->terminal, 5.0f) == XUI_OK);
	CHECK(xuiSetFocusWidget(f->context, NULL) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	CHECK(xuiSetFocusWidget(f->context, f->terminal) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	CHECK(input_is(f, "\x1b[O\x1b[I"));
	CHECK(has_offset(f, 5.0f));
	return 1;
}

static int shift_wheel_scrolls_history(fixture_t* f)
{
	CHECK(populate_history(f));
	CHECK(write_output(f, "\x1b[?1000h\x1b[?1006h"));
	CHECK(xuiInputKeyDown(f->context, 'Z', XUI_MOD_SHIFT) == XUI_OK);
	CHECK(xuiInputPointerWheel(f->context, f->x, f->y, 0.0f, 1.0f, 0) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	CHECK(f->inputSize == 0);
	CHECK(has_offset(f, 16.0f));
	return 1;
}

static int clamped_wheel_does_not_invalidate(fixture_t* f)
{
	int before;
	CHECK(populate_history(f));
	CHECK(xuiInputPointerMove(f->context, f->x, f->y, 0) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	before = xuiTerminalGetChangeCount(f->terminal);
	CHECK(xuiInputPointerWheel(f->context, f->x, f->y, 0.0f, -1.0f, 0) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	CHECK(has_offset(f, 64.0f));
	CHECK(xuiTerminalGetChangeCount(f->terminal) == before);
	return 1;
}

static int application_mouse_uses_grid_cell(fixture_t* f)
{
	CHECK(write_output(f, "\x1b[?1000h\x1b[?1006h"));
	CHECK(xuiTerminalGetColumns(f->terminal) == 12);
	/* The press is on the last grid pixel; the captured release is outside. */
	CHECK(xuiInputPointerDown(f->context, f->x + 94, f->y,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	CHECK(xuiInputPointerUp(f->context, f->x + 130, f->y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	CHECK(input_is(f, "\x1b[<0;12;1M\x1b[<0;12;1m"));
	return 1;
}

static int application_mouse_keeps_history(fixture_t* f)
{
	CHECK(populate_history(f));
	CHECK(write_output(f, "\x1b[?1000h\x1b[?1006h"));
	CHECK(xuiTerminalSetScrollOffset(f->terminal, 48.0f) == XUI_OK);
	CHECK(xuiInputPointerDown(f->context, f->x, f->y + 16,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	CHECK(xuiInputPointerUp(f->context, f->x, f->y + 16, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	CHECK(has_offset(f, 48.0f));
	CHECK(input_is(f, "\x1b[<0;1;1M\x1b[<0;1;1m"));
	return 1;
}

static int application_mouse_keeps_owning_button(fixture_t* f)
{
	CHECK(write_output(f, "\x1b[?1002h\x1b[?1006h"));
	CHECK(xuiInputPointerDown(f->context, f->x, f->y,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	CHECK(xuiInputPointerDown(f->context, f->x, f->y, XUI_POINTER_BUTTON_RIGHT,
		XUI_POINTER_BUTTON_LEFT | XUI_POINTER_BUTTON_RIGHT) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	CHECK(xuiInputPointerUp(f->context, f->x, f->y,
		XUI_POINTER_BUTTON_RIGHT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	CHECK(xuiGetPointerCapture(f->context) == f->terminal);
	CHECK(input_is(f, "\x1b[<0;1;1M"));
	CHECK(xuiInputPointerMove(f->context, f->x + 8, f->y, XUI_POINTER_BUTTON_RIGHT) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	CHECK(xuiGetPointerCapture(f->context) == NULL);
	CHECK(input_is(f, "\x1b[<0;1;1M\x1b[<0;2;1m"));
	return 1;
}

static int selection_reset_releases_capture(fixture_t* f, int operation)
{
	CHECK(write_output(f, "abcdef"));
	CHECK(xuiInputPointerDown(f->context, f->x, f->y,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	CHECK(xuiInputPointerMove(f->context, f->x + 16, f->y, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	CHECK(xuiGetPointerCapture(f->context) == f->terminal);
	CHECK(xuiTerminalGetSelectionText(f->terminal, NULL, 0) == 2);
	if (operation == 0) CHECK(xuiTerminalClear(f->terminal) == XUI_OK);
	if (operation == 1) CHECK(xuiTerminalClearScrollback(f->terminal) == XUI_OK);
	if (operation == 2) CHECK(xuiTerminalSetScrollbackLimit(f->terminal, 4) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	CHECK(xuiGetPointerCapture(f->context) == NULL);
	CHECK(xuiInputPointerUp(f->context, f->x + 16, f->y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	CHECK(xuiTerminalGetSelectionText(f->terminal, NULL, 0) == 0);
	return 1;
}

static int clear_screen(fixture_t* f) { return selection_reset_releases_capture(f, 0); }
static int clear_history(fixture_t* f) { return selection_reset_releases_capture(f, 1); }
static int change_history_limit(fixture_t* f) { return selection_reset_releases_capture(f, 2); }

static int on_output_selection(xui_widget widget, const xui_edit_event_t* event, void* user)
{
	fixture_t* f = user;
	if (event->iType != XUI_EDIT_EVENT_SELECTION_CHANGED) return XUI_OK;
	if (event->iSelectionStart == 0 && event->iSelectionEnd == 0 &&
		xuiTerminalGetSelectionText(widget, NULL, 0) == 0) ++f->selectionCleared;
	else ++f->unexpectedSelectionEvent;
	return XUI_OK;
}

static int switch_buffer_clears_selection(fixture_t* f)
{
	char screen[96];
	CHECK(write_output(f, "main"));
	CHECK(xuiTerminalSetSelectionRange(f->terminal, 0, 0, 0, 4) == XUI_OK && selection_is(f, "main"));
	CHECK(xuiEditSetEvent(f->terminal, on_output_selection, f) == XUI_OK);
	CHECK(write_output(f, "\x1b[?1049h" "child"));
	CHECK(selection_is(f, "") && f->selectionCleared == 1 && f->unexpectedSelectionEvent == 0);
	CHECK(xuiTerminalSerializeText(f->terminal, screen, sizeof(screen)) > 0 && strncmp(screen, "child", 5) == 0);
	CHECK(xuiEditSetEvent(f->terminal, NULL, NULL) == XUI_OK);
	CHECK(xuiTerminalSetSelectionRange(f->terminal, 0, 0, 0, 5) == XUI_OK && selection_is(f, "child"));
	CHECK(xuiEditSetEvent(f->terminal, on_output_selection, f) == XUI_OK);
	CHECK(write_output(f, "\x1b[?1049h") && selection_is(f, "child") && f->selectionCleared == 1);
	CHECK(write_output(f, "\x1b[?1049l") && selection_is(f, "") &&
		f->selectionCleared == 2 && f->unexpectedSelectionEvent == 0);
	CHECK(xuiTerminalSerializeText(f->terminal, screen, sizeof(screen)) > 0 && strncmp(screen, "main", 4) == 0);
	CHECK(xuiEditSetEvent(f->terminal, NULL, NULL) == XUI_OK);
	return 1;
}

static int begin_selection_drag(const fixture_t* f, int x, int y)
{
	return xuiInputPointerDown(f->context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(f->context) == XUI_OK &&
		xuiInputPointerMove(f->context, x + 16, y, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(f->context) == XUI_OK &&
		xuiGetPointerCapture(f->context) == f->terminal;
}

static int release_selection_drag(const fixture_t* f, int x, int y)
{
	return xuiInputPointerUp(f->context, x + 16, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiDispatchPendingEvents(f->context) == XUI_OK && xuiGetPointerCapture(f->context) == NULL &&
		selection_is(f, "");
}

static int switch_buffer_releases_selection_capture(fixture_t* f)
{
	CHECK(write_output(f, "main"));
	CHECK(begin_selection_drag(f, f->x, f->y) && selection_is(f, "ma"));
	CHECK(write_output(f, "\x1b[?47") && xuiGetPointerCapture(f->context) == f->terminal);
	CHECK(write_output(f, "hchild") && xuiGetPointerCapture(f->context) == NULL);
	CHECK(release_selection_drag(f, f->x, f->y));
	CHECK(begin_selection_drag(f, f->x, f->y + 16) && xuiGetPointerCapture(f->context) == f->terminal);
	CHECK(write_output(f, "\x1b[?47l") && xuiGetPointerCapture(f->context) == NULL);
	return release_selection_drag(f, f->x, f->y + 16);
}

static int erase_history_releases_selection_capture(fixture_t* f)
{
	char screen[96];
	CHECK(populate_history(f) && xuiTerminalSetScrollOffset(f->terminal, 16.0f) == XUI_OK);
	CHECK(begin_selection_drag(f, f->x, f->y) && selection_is(f, "on"));
	CHECK(xuiEditSetEvent(f->terminal, on_output_selection, f) == XUI_OK);
	CHECK(write_output(f, "\x1b[3J\x1b[3J"));
	CHECK(has_offset(f, 0) && xuiGetPointerCapture(f->context) == NULL &&
		f->selectionCleared == 1 && f->unexpectedSelectionEvent == 0);
	CHECK(release_selection_drag(f, f->x, f->y) && f->selectionCleared == 1);
	CHECK(xuiTerminalSerializeText(f->terminal, screen, sizeof(screen)) > 0 && strncmp(screen, "four", 4) == 0);
	CHECK(xuiEditSetEvent(f->terminal, NULL, NULL) == XUI_OK);
	CHECK(xuiTerminalSetSelectionRange(f->terminal, 0, 0, 0, 4) == XUI_OK && selection_is(f, "four"));
	CHECK(write_output(f, "\x1b[3J") && selection_is(f, "four"));
	CHECK(write_output(f, "\r\neight\r\nnine") && has_offset(f, 32));
	CHECK(xuiTerminalSetScrollOffset(f->terminal, 0) == XUI_OK && has_offset(f, 0));
	return 1;
}

static int destroy_on_output_selection(xui_widget widget, const xui_edit_event_t* event, void* user)
{
	fixture_t* f = user;
	(void)on_output_selection(widget, event, user);
	if (f->selectionCleared != 1) return XUI_ERROR_INVALID_STATE;
	xuiWidgetDestroy(widget);
	return XUI_OK;
}

static int output_selection_callback_can_destroy(fixture_t* f)
{
	CHECK(write_output(f, "main"));
	CHECK(xuiTerminalSelectAll(f->terminal) == XUI_OK);
	CHECK(xuiEditSetEvent(f->terminal, destroy_on_output_selection, f) == XUI_OK);
	CHECK(write_output(f, "\x1b[?1047h" "child") && f->selectionCleared == 1 &&
		f->unexpectedSelectionEvent == 0);
	CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK && xuiGetFocusWidget(f->context) != f->terminal);
	return 1;
}

static int triple_click_selects_line(fixture_t* f)
{
	static const char* expected[] = {"", "beta", "alpha beta"};
	char selected[32];
	int x = f->x + 8 * 7;
	CHECK(write_output(f, "alpha beta\r\nsecond"));
	for (int i = 0; i < 3; ++i) {
		CHECK(xuiInputPointerDown(f->context, x, f->y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
		CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
		CHECK(xuiInputPointerUp(f->context, x, f->y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
		CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
		CHECK(xuiGetPointerCapture(f->context) == NULL);
		CHECK(xuiTerminalGetSelectionText(f->terminal, selected, sizeof(selected)) == (int)strlen(expected[i]));
		CHECK(strcmp(selected, expected[i]) == 0);
	}
	return 1;
}

static int setup(fixture_t* f, xui_test_proxy_state_t* proxy)
{
	xui_widget root;
	xui_rect_t world, content;
	xui_terminal_desc_t desc = {.iSize = sizeof(desc), .iColumns = 12, .iRows = 4,
		.iScrollbackLimit = 8, .fCellWidth = 8.0f, .fCellHeight = 16.0f, .fPadding = 2.0f};
	f->proxy = proxy;
	xuiTestProxyInit(proxy);
	CHECK(xuiCreate(&f->context) == XUI_OK);
	CHECK(xuiSetProxy(f->context, &proxy->tProxy) == XUI_OK);
	CHECK(xuiWidgetCreate(f->context, &root) == XUI_OK);
	CHECK(xuiWidgetSetRect(root, (xui_rect_t){0, 0, 200, 120}) == XUI_OK);
	CHECK(xuiSetRootWidget(f->context, root) == XUI_OK);
	CHECK(xuiTerminalCreate(f->context, &f->terminal, &desc) == XUI_OK);
	CHECK(xuiWidgetSetRect(f->terminal, (xui_rect_t){10, 10, 100, 68}) == XUI_OK);
	CHECK(xuiWidgetAddChild(root, f->terminal) == XUI_OK);
	CHECK(xuiLayout(f->context) == XUI_OK);
	CHECK(xuiSetFocusWidget(f->context, f->terminal) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	CHECK(xuiTerminalSetInputCallback(f->terminal, on_input, f) == XUI_OK);
	world = xuiWidgetGetWorldRect(f->terminal);
	content = xuiWidgetGetContentRect(f->terminal);
	f->x = (int)(world.fX + content.fX + 3.0f);
	f->y = (int)(world.fY + content.fY + 3.0f);
	return 1;
}

int main(void)
{
	static const struct { const char* name; int (*run)(fixture_t*); } cases[] = {
		{"scrolled_clipboard_shortcuts", scrolled_clipboard_shortcuts},
		{"scrolled_long_clipboard_paste", scrolled_long_clipboard_paste},
		{"scrolled_tui_control_keys", scrolled_tui_control_keys},
		{"empty_clipboard_paste", empty_clipboard_paste},
		{"unavailable_clipboard_paste", unavailable_clipboard_paste},
		{"empty_paste_text", empty_paste_text},
		{"paste_clipboard_cleared_during_read", paste_clipboard_cleared_during_read},
		{"paste_clipboard_grown_during_read", paste_clipboard_grown_during_read},
		{"protocol_reply_keeps_history", protocol_reply_keeps_history},
		{"secondary_da_has_no_nul", secondary_da_has_no_nul},
		{"focus_report_keeps_history", focus_report_keeps_history},
		{"shift_wheel_scrolls_history", shift_wheel_scrolls_history},
		{"clamped_wheel_does_not_invalidate", clamped_wheel_does_not_invalidate},
		{"application_mouse_uses_grid_cell", application_mouse_uses_grid_cell},
		{"application_mouse_keeps_history", application_mouse_keeps_history},
		{"application_mouse_keeps_owning_button", application_mouse_keeps_owning_button},
		{"clear_screen_releases_selection_capture", clear_screen},
		{"clear_history_releases_selection_capture", clear_history},
		{"change_history_limit_releases_selection_capture", change_history_limit},
		{"switch_buffer_clears_selection", switch_buffer_clears_selection},
		{"switch_buffer_releases_selection_capture", switch_buffer_releases_selection_capture},
		{"erase_history_releases_selection_capture", erase_history_releases_selection_capture},
		{"output_selection_callback_can_destroy", output_selection_callback_can_destroy},
		{"triple_click_selects_line", triple_click_selects_line},
		{"eviction_preserves_viewport", eviction_preserves_viewport},
		{"eviction_preserves_selection", eviction_preserves_selection},
		{"eviction_clips_wrapped_selection", eviction_clips_wrapped_selection},
		{"eviction_preserves_drag", eviction_preserves_drag},
	};
	int failed = 0;
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
		fixture_t f = {0};
		xui_test_proxy_state_t proxy = {0};
		int passed = setup(&f, &proxy) && cases[i].run(&f);
		printf("%s %s\n", passed ? "PASS" : "FAIL", cases[i].name);
		if (!passed) ++failed;
		if (f.context != NULL) xuiDestroy(f.context);
	}
	printf("terminal interaction audit: %zu cases, %d failed\n",
		sizeof(cases) / sizeof(cases[0]), failed);
	return failed != 0;
}
