#include "xge.h"
#include "xui.h"
#include "xui_test_recorder.h"

#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

enum { COLS = 12, ROWS = 4, CELL_W = 8, CELL_H = 16, INSET = 2 };
enum { WIDTH = COLS * CELL_W + 2 * INSET, HEIGHT = ROWS * CELL_H + 2 * INSET };

static HWND window;
static xui_context context;
static xui_widget terminal;
static xui_test_recorder_t proxy;
static int checks, guards, regressions, ran;

#define REQUIRE(c) do { ++checks; if (!(c)) { \
	fprintf(stderr, "line %d: %s\n", __LINE__, #c); ++guards; goto done; } } while (0)
#define EXPECT(c) do { ++checks; if (!(c)) { \
	fprintf(stderr, "line %d: %s\n", __LINE__, #c); ++regressions; } } while (0)
#define OK(c) ((c) == XUI_OK)

static int pump(void)
{
	RECT client;
	return GetClientRect(window, &client) &&
		OK(xuiPumpInputRect(context, (xui_rect_t){0, 0, (float)client.right, (float)client.bottom})) &&
		OK(xuiDispatchPendingEvents(context));
}

static int mouse(UINT message, int column, int row)
{
	xui_rect_t world = xuiWidgetGetWorldRect(terminal);
	xui_rect_t content = xuiWidgetGetContentRect(terminal);
	int x = (int)(world.fX + content.fX) + INSET + CELL_W / 2 + column * CELL_W;
	int y = (int)(world.fY + content.fY) + INSET + CELL_H / 2 + row * CELL_H;
	BYTE saved[256], neutral[256] = {0};
	int ok;
	/* Use an unmodified mouse message even if the queue inherited a held key. */
	if (!GetKeyboardState(saved) || !SetKeyboardState(neutral)) return 0;
	SendMessageW(window, message, message == WM_LBUTTONUP ? 0 : MK_LBUTTON, MAKELPARAM(x, y));
	ok = pump();
	return SetKeyboardState(saved) && ok;
}

static int copy_key(void)
{
	BYTE saved[256], state[256] = {0};
	int ok;
	if (!GetKeyboardState(saved)) return 0;
	state[VK_CONTROL] = state[VK_LCONTROL] = state[VK_SHIFT] = state[VK_LSHIFT] = 0x80;
	if (!SetKeyboardState(state)) return 0;
	SendMessageW(window, WM_KEYDOWN, 'C', 0x002e0001);
	ok = pump();
	SendMessageW(window, WM_KEYUP, 'C', 0xc02e0001);
	ok = pump() && ok;
	return SetKeyboardState(saved) && ok;
}

static int output(const char* text)
{
	return OK(xuiTerminalWriteText(terminal, text)) && OK(xuiTerminalFlush(terminal));
}

static int load_rows(void)
{
	return OK(xuiTerminalClear(terminal)) && OK(xuiTerminalClearScrollback(terminal)) &&
		output("\x1b[rfirst!\r\nmove!!\r\nthird!\r\nfooter\x1b[1;3r");
}

static int screen_and_history(const char* expected)
{
	char text[96] = {0};
	int size = xuiTerminalSerializeText(terminal, text, sizeof(text));
	if (size == (int)strlen(expected) && strcmp(text, expected) == 0) return 1;
	printf("serialized: expected '%s', got '%s' (%d bytes)\n", expected, text, size);
	return 0;
}

static int selection_range(const char* label, int start_line, int start_col, int end_line, int end_col,
	const char* expected)
{
	char text[96] = {0};
	int line0 = -1, col0 = -1, line1 = -1, col1 = -1;
	int size = xuiTerminalGetSelectionText(terminal, text, sizeof(text));
	int range = xuiTerminalGetSelectionRange(terminal, &line0, &col0, &line1, &col1);
	printf("%s: [%d:%d, %d:%d) '%s'; expected [%d:%d, %d:%d) '%s'\n",
		label, line0, col0, line1, col1, text, start_line, start_col, end_line, end_col, expected);
	return OK(range) && line0 == start_line && line1 == end_line && col0 == start_col && col1 == end_col &&
		size == (int)strlen(expected) && strcmp(text, expected) == 0;
}

static int selection(const char* label, int line, const char* expected)
{
	return selection_range(label, line, 0, line, 6, expected);
}

static float scroll_offset(void)
{
	xui_scroll_model_t scroll;
	return OK(xuiTerminalGetScrollSnapshot(terminal, &scroll)) ? scroll.fScrollY : -1.0f;
}

static int tick(int frames)
{
	for (int i = 0; i < frames; ++i) {
		if (!OK(xuiUpdate(context, 1.0f / 60.0f))) return 0;
	}
	return 1;
}

static void audit_drag_autoscroll(void)
{
	char line[16];
	float before, after;
	int end_line;

	REQUIRE(OK(xuiTerminalClear(terminal)) && OK(xuiTerminalClearScrollback(terminal)) &&
		OK(xuiTerminalSetScrollbackLimit(terminal, 32)) && output("\x1b[r"));
	for (int i = 0; i < 20; ++i) {
		snprintf(line, sizeof(line), "%sline%02d", i ? "\r\n" : "", i);
		REQUIRE(output(line));
	}
	REQUIRE(scroll_offset() == 16 * CELL_H && OK(xuiTerminalSetScrollOffset(terminal, 8 * CELL_H)));

	/* Deliver one outside move, then leave the captured pointer still. */
	REQUIRE(mouse(WM_LBUTTONDOWN, 0, 2) && GetCapture() == window &&
		xuiGetPointerCapture(context) == terminal && mouse(WM_MOUSEMOVE, 4, -4));
	EXPECT(selection_range("outside move stops at the painted top edge", 8, 4, 10, 0, "08\nline09\n"));
	before = scroll_offset();
	REQUIRE(tick(8));
	after = scroll_offset();
	printf("held above: %.1f -> %.1f\n", before, after);
	EXPECT(after >= 0 && after < before && GetCapture() == window);
	REQUIRE(tick(120) && mouse(WM_LBUTTONUP, 4, -4));
	EXPECT(scroll_offset() == 0 && GetCapture() == NULL && xuiGetPointerCapture(context) == NULL);
	EXPECT(selection_range("release at oldest scrollback", 0, 4, 10, 0,
		"00\nline01\nline02\nline03\nline04\nline05\nline06\nline07\nline08\nline09\n"));
	REQUIRE(OK(xuiTestRecorderSetClipboardText(&proxy, "copy sentinel")) && copy_key());
	EXPECT(strcmp(xuiTestRecorderGetClipboardText(&proxy),
		"00\nline01\nline02\nline03\nline04\nline05\nline06\nline07\nline08\nline09\n") == 0);

	REQUIRE(OK(xuiTerminalSetScrollOffset(terminal, 8 * CELL_H)) &&
		mouse(WM_LBUTTONDOWN, 0, 1) && GetCapture() == window && mouse(WM_MOUSEMOVE, 6, 12));
	EXPECT(selection_range("outside move stops at the painted bottom edge", 9, 0, 11, 6,
		"line09\nline10\nline11"));
	before = scroll_offset();
	REQUIRE(tick(8));
	after = scroll_offset();
	printf("held below: %.1f -> %.1f\n", before, after);
	REQUIRE(OK(xuiTerminalGetSelectionRange(terminal, NULL, NULL, &end_line, NULL)));
	EXPECT(after > before && after < 16 * CELL_H && end_line > 11 && end_line < 19);
	REQUIRE(mouse(WM_MOUSEMOVE, 6, 2) && tick(12));
	EXPECT(scroll_offset() == after);
	REQUIRE(mouse(WM_MOUSEMOVE, 6, 12) && tick(4));
	EXPECT(scroll_offset() > after);
	before = scroll_offset();
	REQUIRE(OK(xuiTerminalGetSelectionRange(terminal, NULL, NULL, &end_line, NULL)));
	REQUIRE(mouse(WM_LBUTTONUP, 6, 12) && tick(24));
	EXPECT(scroll_offset() == before && GetCapture() == NULL && xuiGetPointerCapture(context) == NULL);
	{
		int released_line;
		REQUIRE(OK(xuiTerminalGetSelectionRange(terminal, NULL, NULL, &released_line, NULL)));
		EXPECT(released_line == end_line);
	}

	REQUIRE(OK(xuiTerminalSetScrollOffset(terminal, 14 * CELL_H)) &&
		mouse(WM_LBUTTONDOWN, 1, 0) && GetCapture() == window && mouse(WM_MOUSEMOVE, 6, 12) && tick(120));
	EXPECT(scroll_offset() == 16 * CELL_H);
	REQUIRE(mouse(WM_LBUTTONUP, 6, 12) && GetCapture() == NULL);
	EXPECT(selection_range("release at newest scrollback", 14, 1, 19, 6,
		"ine14\nline15\nline16\nline17\nline18\nline19"));

	REQUIRE(OK(xuiTerminalSetScrollOffset(terminal, 8 * CELL_H)) &&
		mouse(WM_LBUTTONDOWN, 0, 3) && GetCapture() == window && mouse(WM_MOUSEMOVE, 4, -4) && tick(4));
	before = scroll_offset();
	EXPECT(before >= 0 && before < 8 * CELL_H);
	REQUIRE(ReleaseCapture() && pump() && xuiGetPointerCapture(context) == NULL && tick(24));
	EXPECT(scroll_offset() == before);

	REQUIRE(OK(xuiTerminalSetScrollOffset(terminal, 8 * CELL_H)) && output("\x1b[?1002h\x1b[?1006h") &&
		mouse(WM_LBUTTONDOWN, 0, 0) && GetCapture() == window && mouse(WM_MOUSEMOVE, 4, -4) && tick(24));
	EXPECT(scroll_offset() == 8 * CELL_H);
	REQUIRE(mouse(WM_LBUTTONUP, 4, -4) && GetCapture() == NULL && xuiGetPointerCapture(context) == NULL);

done:
	return;
}

static void audit_combining_selection(void)
{
	static const char accented[] = "e\xCC\x81\xCC\xA3";
	static const char wide[] = "\xE7\x95\x8C\xCC\x81";

	REQUIRE(OK(xuiTerminalClear(terminal)) && OK(xuiTerminalClearScrollback(terminal)) &&
		output("\x1b[?1002l\x1b[?1006l\x1b[re\xCC\x81\xCC\xA3X\r\n"
			"\xE7\x95\x8C\xCC\x81!\r\nthird\r\nfourth") &&
		screen_and_history("e\xCC\x81\xCC\xA3X\n\xE7\x95\x8C\xCC\x81!\nthird\nfourth"));

	REQUIRE(mouse(WM_LBUTTONDOWN, 0, 0) && GetCapture() == window &&
		mouse(WM_MOUSEMOVE, 1, 0) && mouse(WM_LBUTTONUP, 1, 0));
	EXPECT(GetCapture() == NULL && xuiGetPointerCapture(context) == NULL);
	EXPECT(selection_range("one accented cell", 0, 0, 0, 1, accented));
	REQUIRE(OK(xuiTestRecorderSetClipboardText(&proxy, "copy sentinel")) && copy_key());
	EXPECT(strcmp(xuiTestRecorderGetClipboardText(&proxy), accented) == 0);

	REQUIRE(mouse(WM_LBUTTONDOWN, 2, 0) && mouse(WM_MOUSEMOVE, 1, 0) && mouse(WM_LBUTTONUP, 1, 0));
	EXPECT(selection_range("reverse drag of adjacent cell", 0, 1, 0, 2, "X"));
	REQUIRE(OK(xuiTestRecorderSetClipboardText(&proxy, "copy sentinel")) && copy_key());
	EXPECT(strcmp(xuiTestRecorderGetClipboardText(&proxy), "X") == 0);

	REQUIRE(mouse(WM_LBUTTONDOWN, 0, 1) && mouse(WM_MOUSEMOVE, 2, 1) && mouse(WM_LBUTTONUP, 2, 1));
	EXPECT(selection_range("wide accented cell", 1, 0, 1, 2, wide));

	REQUIRE(output("\r\nfifth\r\nsixth") && scroll_offset() == 2 * CELL_H &&
		OK(xuiTerminalSetScrollOffset(terminal, 0)));
	REQUIRE(mouse(WM_LBUTTONDOWN, 0, 0) && mouse(WM_MOUSEMOVE, 1, 0) && mouse(WM_LBUTTONUP, 1, 0));
	EXPECT(selection_range("accented cell in scrollback", 0, 0, 0, 1, accented));
	REQUIRE(mouse(WM_LBUTTONDOWN, 1, 0) && mouse(WM_MOUSEMOVE, 2, 1) && mouse(WM_LBUTTONUP, 2, 1));
	EXPECT(selection_range("multi-line scrollback selection", 0, 1, 1, 2, "X\n\xE7\x95\x8C\xCC\x81"));

done:
	return;
}

static void audit_output_replaces_selection(void)
{
	REQUIRE(load_rows() && mouse(WM_LBUTTONDOWN, 0, 0) && mouse(WM_MOUSEMOVE, 6, 0) &&
		GetCapture() == window && xuiGetPointerCapture(context) == terminal &&
		selection("main selection before alternate screen", 0, "first!"));
	REQUIRE(output("\x1b[?1049h" "child!") && pump());
	/* XGE keeps HWND capture until the physical button is released. */
	EXPECT(xuiGetPointerCapture(context) == NULL);
	EXPECT(selection_range("after switching to alternate", -1, 0, -1, 0, ""));
	REQUIRE(mouse(WM_LBUTTONUP, 6, 0) && GetCapture() == NULL);
	EXPECT(selection_range("after the old button release", -1, 0, -1, 0, ""));
	REQUIRE(OK(xuiTestRecorderSetClipboardText(&proxy, "copy sentinel")) && copy_key());
	EXPECT(strcmp(xuiTestRecorderGetClipboardText(&proxy), "copy sentinel") == 0);
	REQUIRE(output("\x1b[?1049l") && screen_and_history("first!\nmove!!\nthird!\nfooter"));

	REQUIRE(load_rows() && output("\x1b[r\x1b[4;1H\r\nfifth") && scroll_offset() == CELL_H &&
		OK(xuiTerminalSetScrollOffset(terminal, 0)));
	REQUIRE(mouse(WM_LBUTTONDOWN, 0, 0) && mouse(WM_MOUSEMOVE, 6, 0) &&
		GetCapture() == window && xuiGetPointerCapture(context) == terminal &&
		selection("history selection before erase", 0, "first!"));
	REQUIRE(output("\x1b[3J") && pump() && scroll_offset() == 0);
	EXPECT(xuiGetPointerCapture(context) == NULL);
	EXPECT(selection_range("after erasing history", -1, 0, -1, 0, ""));
	REQUIRE(mouse(WM_LBUTTONUP, 6, 0) && GetCapture() == NULL &&
		screen_and_history("move!!\nthird!\nfooter\nfifth"));
	REQUIRE(OK(xuiTestRecorderSetClipboardText(&proxy, "copy sentinel")) && copy_key());
	EXPECT(strcmp(xuiTestRecorderGetClipboardText(&proxy), "copy sentinel") == 0);

done:
	return;
}

static int frame(void* user)
{
	xui_widget root = NULL;
	const xui_context_desc_t ctx = {.iSize = sizeof(ctx), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_terminal_desc_t term = {.iSize = sizeof(term), .iColumns = COLS, .iRows = ROWS,
		.iScrollbackLimit = 8, .fCellWidth = CELL_W, .fCellHeight = CELL_H, .fPadding = INSET};
	RECT client;
	(void)user;
	ran = 1;
	window = (HWND)xgePlatformNativeHandle();
	REQUIRE(window && IsWindow(window));
	SetFocus(window);
	REQUIRE(GetFocus() == window && GetClientRect(window, &client) && client.right >= WIDTH && client.bottom >= HEIGHT);
	xuiTestRecorderInit(&proxy);
	REQUIRE(OK(xuiCreateEx(&ctx, &context)) && OK(xuiTestRecord(context, &proxy.hooks)) &&
		OK(xuiWidgetCreate(context, &root)) && OK(xuiSetRootWidget(context, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) && OK(xuiTerminalCreate(context, &terminal, &term)) &&
		OK(xuiWidgetAddChild(root, terminal)) && OK(xuiSetViewportSize(context, client.right, client.bottom)) &&
		OK(xuiWidgetSetRect(terminal, (xui_rect_t){20, 20, WIDTH, HEIGHT})) && OK(xuiLayout(context)) && pump());
	REQUIRE(xuiTerminalGetColumns(terminal) == COLS && xuiTerminalGetRows(terminal) == ROWS && load_rows());

	REQUIRE(mouse(WM_LBUTTONDOWN, 0, 3) && GetCapture() == window && xuiGetPointerCapture(context) == terminal);
	REQUIRE(mouse(WM_MOUSEMOVE, 6, 3) && mouse(WM_LBUTTONUP, 6, 3) &&
		GetCapture() == NULL && xuiGetPointerCapture(context) == NULL && selection("before LF", 3, "footer"));
	REQUIRE(output("\x1b[3;1H\r\nfresh!") && screen_and_history("first!\nmove!!\nthird!\nfresh!\nfooter"));
	EXPECT(selection("completed selection after LF", 4, "footer"));
	REQUIRE(OK(xuiTestRecorderSetClipboardText(&proxy, "copy sentinel")) && copy_key());
	printf("Ctrl+Shift+C after LF: '%s'\n", xuiTestRecorderGetClipboardText(&proxy));
	EXPECT(strcmp(xuiTestRecorderGetClipboardText(&proxy), "footer") == 0);

	REQUIRE(load_rows() && mouse(WM_LBUTTONDOWN, 6, 3) && mouse(WM_MOUSEMOVE, 0, 3) &&
		GetCapture() == window && xuiGetPointerCapture(context) == terminal && selection("before scroll up", 3, "footer"));
	REQUIRE(output("\x1b[2S") && screen_and_history("first!\nmove!!\nthird!\n\n\nfooter"));
	REQUIRE(GetCapture() == window && xuiGetPointerCapture(context) == terminal);
	EXPECT(selection("active reverse selection after two-row scroll up", 5, "footer"));
	REQUIRE(mouse(WM_LBUTTONUP, 0, 3) && GetCapture() == NULL && xuiGetPointerCapture(context) == NULL);
	EXPECT(selection("reverse selection after release", 5, "footer"));

	REQUIRE(load_rows() && mouse(WM_LBUTTONDOWN, 0, 0) && mouse(WM_MOUSEMOVE, 6, 0) &&
		mouse(WM_LBUTTONUP, 6, 0) && selection("before promotion to history", 0, "first!"));
	REQUIRE(output("\x1b[3;1H\r\nfresh!") && selection("after promotion to history", 0, "first!"));

	REQUIRE(load_rows() && output("\x1b[3;1H\r\nfresh!\x1b[2;4r"));
	REQUIRE(mouse(WM_LBUTTONDOWN, 6, 1) && mouse(WM_MOUSEMOVE, 0, 1) &&
		mouse(WM_LBUTTONUP, 0, 1) && selection("before scroll down", 2, "third!"));
	REQUIRE(output("\x1b[2T") && screen_and_history("first!\nmove!!\n\n\nthird!"));
	EXPECT(selection("completed reverse selection after two-row scroll down", 4, "third!"));
	REQUIRE(OK(xuiTestRecorderSetClipboardText(&proxy, "copy sentinel")) && copy_key());
	printf("Ctrl+Shift+C after scroll down: '%s'\n", xuiTestRecorderGetClipboardText(&proxy));
	EXPECT(strcmp(xuiTestRecorderGetClipboardText(&proxy), "third!") == 0);

	REQUIRE(load_rows() && output("\x1b[r\x1b[1;1H") &&
		OK(xuiTerminalSetSelectionRange(terminal, 3, 2, 2, 0)));
	REQUIRE(output("\x1bM") && screen_and_history("\nfirst!\nmove!!\nthird!"));
	EXPECT(selection_range("reverse index with one endpoint discarded", 3, 0, 3, COLS, "third!"));

	REQUIRE(load_rows() && OK(xuiTerminalSetSelectionRange(terminal, 2, 0, 2, 6)));
	REQUIRE(output("\x1b[T") && screen_and_history("\nfirst!\nmove!!\nfooter"));
	EXPECT(selection_range("discarded row must not select replacement text", -1, 0, -1, 0, ""));
	REQUIRE(OK(xuiTestRecorderSetClipboardText(&proxy, "copy sentinel")) && copy_key());
	EXPECT(strcmp(xuiTestRecorderGetClipboardText(&proxy), "copy sentinel") == 0);

	REQUIRE(load_rows() && OK(xuiTerminalSetSelectionRange(terminal, 2, 4, 3, 6)));
	REQUIRE(output("\x1b[T") && screen_and_history("\nfirst!\nmove!!\nfooter"));
	EXPECT(selection("selection clipped to stationary row below", 3, "footer"));

	REQUIRE(load_rows() && output("\x1b[2;3r") && OK(xuiTerminalSetSelectionRange(terminal, 0, 0, 1, 3)));
	REQUIRE(output("\x1b[2T") && screen_and_history("first!\n\n\nfooter"));
	EXPECT(selection_range("selection clipped above a fully cleared region", 0, 0, 0, COLS, "first!"));

	audit_drag_autoscroll();
	if (!guards) audit_combining_selection();
	if (!guards) audit_output_replaces_selection();

done:
	if (GetCapture() == window) ReleaseCapture();
	if (context) xuiDestroy(context);
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	WCHAR name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-Terminal-Scroll-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	/* Keep the input desktop unchanged while driving the real HWND. */
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 1;
	}
	const xge_desc_t desc = {.sTitle = "Terminal Win32 scroll selection", .iWidth = 360, .iHeight = 188,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("Terminal Win32 scroll selection: %d checks, %d setup/guard failures, %d regressions; frame=%d status=%d\n",
		checks, guards, regressions, ran, status);
	return status != XGE_OK || !ran || guards ? 1 : regressions ? 2 : 0;
}
