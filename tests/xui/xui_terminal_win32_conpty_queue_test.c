#include "xge.h"
#include "xui.h"
#include "xui_test_recorder.h"

#include <windows.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

enum { COLS = 56, ROWS = 10, CELL_W = 8, CELL_H = 16, PAD = 2,
	BUDGET = 31, LINES = 48, TIMEOUT_MS = 6000, RESIZE_ROWS = 8, SCROLL_RESIZE_ROWS = 16,
	PASTE_BLOCKS = 16384, PASTE_DISPATCH_LIMIT_MS = 750, PASTE_READ_FALLBACK_MS = 2500,
	COMPOUND_TIMEOUT_MS = 15000, COMPOUND_PASTE_ROW = ROWS + 2, COMPOUND_LATE_ROW = SCROLL_RESIZE_ROWS - 3,
	CANCEL_INPUT_BYTES = 9 * 1024 * 1024, OVERSIZED_INPUT_BYTES = 17 * 1024 * 1024 };

static const struct {
	int cols, rows;
	char ack;
} resize_steps[] = {{COLS, ROWS + 2, 'h'}, {COLS - 4, ROWS + 2, 'w'}};
enum { RESIZES = sizeof(resize_steps) / sizeof(resize_steps[0]) };

typedef struct resize_case_t {
	int rows_per_burst;
	int coalesce;
	int paste;
	int drag_selection;
	int pressure;
	int cancel;
	int split_line;
	int close_after_resize;
} resize_case_t;

/* Exercise the existing queue without moving the child application's cursor. */
static const char local_bytes[117];
static const char manual_line[] = "R149:MANUAL abcdefghijklmnopqrstuvwxyz";
static const char automatic_end[] = "R149:AUTO-END";
static const char manual_end[] = "R149:MANUAL-END";
static const char unlimited_end[] = "R149:UNLIMITED-END";
static const char paste_text[] = "R155 paste \xc3\xa9\xe7\x95\x8c abcdefghijklmnopqrstuvwxyz 0123456789!";
static const WCHAR paste_expected[] = L"R155 paste \u00e9\u754c abcdefghijklmnopqrstuvwxyz 0123456789!";
static char screen[8192];
static xui_test_recorder_t proxy;
static int result = 1;
static HANDLE child_input, child_output;

#define OK(c) ((c) == XUI_OK)
#define REQUIRE(c) do { if (!(c)) { \
	fprintf(stderr, "line %d: %s\n", __LINE__, #c); goto done; } } while (0)

static int child_write(const char* text)
{
	DWORD wrote = 0, length = (DWORD)strlen(text);
	return WriteConsoleA(child_output, text, length, &wrote, NULL) &&
		wrote == length;
}

static int child_read(WCHAR expected)
{
	WCHAR input;
	DWORD count;
	return ReadConsoleW(child_input, &input, 1, &count, NULL) &&
		count == 1 && input == expected;
}

static int child_read_sequence(const WCHAR* expected)
{
	for (; *expected; ++expected) if (!child_read(*expected)) return 0;
	return 1;
}

static void format_line(char* text, size_t size, int line)
{
	snprintf(text, size, "R149:ROW:%02d abcdefghijklmnopqrstuvwxyz", line);
}

static int child_open(DWORD access)
{
	child_input = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE,
		FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
	child_output = CreateFileW(L"CONOUT$", access,
		FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
	return child_input != INVALID_HANDLE_VALUE && child_output != INVALID_HANDLE_VALUE &&
		SetConsoleMode(child_input, 0);
}

static int child(void)
{
	char burst[4096] = "";
	char line[64];
	if (!child_open(GENERIC_WRITE) || !child_write("R149:READY\r\n")) return 11;
	if (!child_read(L'a') || !child_read(0x00e9) || !child_read(L'\r')) {
		child_write("R149:BAD-INPUT\r\n");
		return 12;
	}
	for (int i = 0; i < LINES; ++i) {
		format_line(line, sizeof(line), i);
		strcat(burst, line);
		strcat(burst, "\r\n");
	}
	strcat(burst, "R149:AUTO-END\r\n");
	if (!child_write(burst)) return 13;
	if (!child_read(L'p')) return 14;
	if (!child_write(manual_line) || !child_write("\r\nR149:MANUAL-END\r\n")) return 15;
	if (!child_read(L'z')) return 16;
	return child_write("R149:UNLIMITED abcdefghijklmnopqrstuvwxyz\r\nR149:UNLIMITED-END\r\n") ? 0 : 17;
}

static int child_size(int cols, int rows)
{
	CONSOLE_SCREEN_BUFFER_INFO info;
	if (!GetConsoleScreenBufferInfo(child_output, &info)) return -1;
	return info.srWindow.Right - info.srWindow.Left + 1 == cols &&
		info.srWindow.Bottom - info.srWindow.Top + 1 == rows;
}

static int child_check_paste(const char* event_name)
{
	for (size_t i = 0; paste_expected[i]; ++i) {
		if (!child_read(paste_expected[i])) return 0;
	}
	if (child_size(COLS, ROWS) != 1) return 0;
	HANDLE received = OpenEventA(EVENT_MODIFY_STATE, FALSE, event_name);
	if (!received) return 0;
	int ok = SetEvent(received);
	CloseHandle(received);
	return ok;
}

static int pressure_clipboard(xui_test_hooks proxy, char* text, int capacity)
{
	const int stride = sizeof(paste_text) - 1;
	const int bytes = PASTE_BLOCKS * stride;
	for (int i = 0; text && i < capacity && i <= bytes; ++i) {
		if (i == capacity - 1 || i == bytes) text[i] = '\0';
		else text[i] = i % stride ? paste_text[i % stride] : 'A' + (i / stride) % 26;
	}
	return bytes;
}

typedef struct {
	int packets, framed, following_key;
} pressure_input_t;

static void pressure_input(xui_widget widget, const uint8_t* bytes, int size, void* user)
{
	pressure_input_t* seen = user;
	++seen->packets;
	if (size == PASTE_BLOCKS * (int)(sizeof(paste_text) - 1) + 12 &&
		!memcmp(bytes, "\x1b[200~", 6) && !memcmp(bytes + size - 6, "\x1b[201~", 6))
		++seen->framed;
	if (size == 1 && bytes[0] == 'K') ++seen->following_key;
}

static int child_pressure_paste(const char* output, const char* event_name)
{
	int arrived = 0;
	ULONGLONG deadline = GetTickCount64() + TIMEOUT_MS;
	/* Produce more output only once the paste has reached the console; leave input unread. */
	do {
		INPUT_RECORD records[32];
		DWORD pending;
		if (!PeekConsoleInputW(child_input, records, ARRAYSIZE(records), &pending)) return 0;
		for (DWORD i = 0; i < pending; ++i) {
			if (records[i].EventType == KEY_EVENT && records[i].Event.KeyEvent.bKeyDown &&
				records[i].Event.KeyEvent.uChar.UnicodeChar == L'A') arrived = 1;
		}
		if (arrived) break;
		Sleep(1);
	} while (GetTickCount64() < deadline);
	if (!arrived || child_size(COLS, ROWS) != 1 || !child_write(output)) return 0;
	HANDLE begin_read = OpenEventA(SYNCHRONIZE, FALSE, event_name);
	if (!begin_read) return 0;
	/* A timeout lets the synchronous baseline finish, then fails the test. */
	DWORD wait = WaitForSingleObject(begin_read, PASTE_READ_FALLBACK_MS);
	CloseHandle(begin_read);
	if (wait != WAIT_OBJECT_0) child_write("R161:READ-GATE-TIMED-OUT\r\n");
	WCHAR first;
	DWORD received;
	if (!ReadConsoleW(child_input, &first, 1, &received, NULL) || received != 1) return 0;
	/* Some console hosts consume bracketed paste delimiters before delivering text. */
	if (first == L'\x1b' ? !child_read_sequence(L"[200~") : first != L'A') return 0;
	const DWORD stride = sizeof(paste_expected) / sizeof(paste_expected[0]) - 1;
	const DWORD units = PASTE_BLOCKS * stride;
	for (DWORD done = first == L'\x1b' ? 0 : 1; done < units;) {
		WCHAR input[1024];
		DWORD count, want = units - done;
		if (want > sizeof(input) / sizeof(input[0])) want = sizeof(input) / sizeof(input[0]);
		if (!ReadConsoleW(child_input, input, want, &count, NULL) || !count) {
			child_write("R161:PASTE-READ-FAILED\r\n");
			return 0;
		}
		for (DWORD i = 0; i < count; ++i, ++done) {
			WCHAR expected = done % stride ? paste_expected[done % stride] : L'A' + (done / stride) % 26;
			if (input[i] != expected) {
				child_write("R160:PASTE-CORRUPTED\r\n");
				return 0;
			}
		}
	}
	WCHAR tail;
	if (!ReadConsoleW(child_input, &tail, 1, &received, NULL) || received != 1) return 0;
	if (tail == L'\x1b' ? !child_read_sequence(L"[201~K") : tail != L'K') {
		child_write("R161:BAD-TAIL-INPUT\r\n");
		return 0;
	}
	return wait == WAIT_OBJECT_0;
}

static int cancel_child(void)
{
	if (!child_open(GENERIC_READ | GENERIC_WRITE) || !child_write("R161:READY\r\n")) return 31;
	ULONGLONG deadline = GetTickCount64() + TIMEOUT_MS;
	do {
		INPUT_RECORD record;
		DWORD count;
		if (!PeekConsoleInputW(child_input, &record, 1, &count)) return 32;
		if (count && record.EventType == KEY_EVENT && record.Event.KeyEvent.uChar.UnicodeChar == L'q') {
			if (!child_write("R161:PENDING\r\n")) return 33;
			/* Remain alive without consuming any input. */
			Sleep(COMPOUND_TIMEOUT_MS);
			return 34;
		}
		Sleep(1);
	} while (GetTickCount64() < deadline);
	return 35;
}

static int split_line_child(const char* event_name)
{
	HANDLE finished = OpenEventA(SYNCHRONIZE, FALSE, event_name);
	if (!finished) return 36;
	int ok = child_open(GENERIC_READ | GENERIC_WRITE) && child_write("R161:READY\r\n") &&
		WaitForSingleObject(finished, COMPOUND_TIMEOUT_MS) == WAIT_OBJECT_0;
	CloseHandle(finished);
	return ok ? 0 : 37;
}

static int resize_child(int rows_per_burst, const char* paste_event, int pressure)
{
	if (!child_open(GENERIC_READ | GENERIC_WRITE)) return 21;
	for (int step = 0; step <= RESIZES; ++step) {
		/* The short variant stays below the initial viewport's scroll boundary. */
		char burst[SCROLL_RESIZE_ROWS * 64];
		size_t used = 0;
		size_t late = 0;
		for (int i = 0; i < rows_per_burst; ++i) {
			char line[64];
			if (i == COMPOUND_LATE_ROW) late = used;
			format_line(line, sizeof(line), step * rows_per_burst + i);
			int length = snprintf(burst + used, sizeof(burst) - used, "%s\r\n", line);
			if (length < 0 || (size_t)length >= sizeof(burst) - used) return 22;
			used += (size_t)length;
		}
		if (pressure && !step) {
			/* Leave the final rows for the interval in which the paste is unread. */
			char first = burst[late];
			burst[late] = '\0';
			if (!child_write(burst)) return 22;
			burst[late] = first;
			if (!child_pressure_paste(burst + late, paste_event)) return 28;
		} else if (!child_write(burst)) return 22;
		if (step == RESIZES) break;
		if (!pressure && paste_event && !step && !child_check_paste(paste_event)) return 27;
		if (!child_read(resize_steps[step].ack)) {
			child_write("R161:BAD-RESIZE-ACK\r\n");
			return 23;
		}
		ULONGLONG deadline = GetTickCount64() + TIMEOUT_MS;
		for (;;) {
			int size = child_size(resize_steps[step].cols, resize_steps[step].rows);
			if (size < 0) return 24;
			if (size) break;
			if (GetTickCount64() >= deadline) return 25;
			Sleep(1);
		}
	}
	return child_write("R152:RESIZE-END\r\n") ? 0 : 26;
}

static int snapshot(xui_widget terminal)
{
	int length = xuiTerminalSerializeText(terminal, screen, (int)sizeof(screen));
	return length >= 0 && (size_t)length < sizeof(screen);
}

static const char* after_line(const char* from, const char* line)
{
	const char* match = strstr(from, line);
	if (!match || (match != screen && match[-1] != '\n')) return NULL;
	match += strlen(line);
	if (*match == '\r') ++match;
	return *match == '\n' ? match + 1 : NULL;
}

static int same_queue(xui_terminal_stats_t first, xui_terminal_stats_t second)
{
	return first.iQueuedBytes == second.iQueuedBytes && first.iOutputBytesReceived == second.iOutputBytesReceived &&
		first.iOutputBytesParsed == second.iOutputBytesParsed;
}

static int pump(xui_context context, RECT client)
{
	return OK(xuiPumpInputRect(context,
		(xui_rect_t){0, 0, (float)client.right, (float)client.bottom})) &&
		OK(xuiDispatchPendingEvents(context));
}

static int paste_shortcut(xui_context context)
{
	HWND window = (HWND)xgePlatformNativeHandle();
	RECT client;
	BYTE saved[256], state[256] = {0};
	if (!GetClientRect(window, &client) || !OK(xuiTestRecorderSetClipboardText(&proxy, paste_text)) ||
		!GetKeyboardState(saved)) return 0;
	state[VK_CONTROL] = state[VK_LCONTROL] = state[VK_SHIFT] = state[VK_LSHIFT] = 0x80;
	if (!SetKeyboardState(state)) return 0;
	UINT scan = MapVirtualKeyW('V', MAPVK_VK_TO_VSC);
	SendMessageW(window, WM_KEYDOWN, 'V', MAKELPARAM(1, scan));
	int ok = pump(context, client);
	SendMessageW(window, WM_KEYUP, 'V', MAKELPARAM(1, 0xc000 | scan));
	ok = pump(context, client) && ok;
	return SetKeyboardState(saved) && ok;
}

static int mouse(xui_context context, xui_widget terminal, UINT message, int column)
{
	HWND window = (HWND)xgePlatformNativeHandle();
	RECT client;
	xui_rect_t world = xuiWidgetGetWorldRect(terminal);
	xui_rect_t content = xuiWidgetGetContentRect(terminal);
	int x = (int)(world.fX + content.fX) + PAD + CELL_W / 2 + column * CELL_W;
	int y = (int)(world.fY + content.fY) + PAD + CELL_H / 2;
	if (!GetClientRect(window, &client)) return 0;
	SendMessageW(window, message, message == WM_LBUTTONUP ? 0 : MK_LBUTTON, MAKELPARAM(x, y));
	return pump(context, client);
}

static int selection(xui_widget terminal, const char* expected)
{
	char text[128] = {0};
	int length = xuiTerminalGetSelectionText(terminal, text, sizeof(text));
	if (length == (int)strlen(expected) && !strcmp(text, expected)) return 1;
	fprintf(stderr, "selection: expected [%s], got [%s] (%d bytes)\n", expected, text, length);
	return 0;
}

static int captured(xui_context context, xui_widget terminal)
{
	return GetCapture() == (HWND)xgePlatformNativeHandle() && xuiGetPointerCapture(context) == terminal;
}

static int scroll_position(xui_widget terminal, float offset, int at_tail)
{
	xui_scroll_model_t scroll;
	float max_y;
	return OK(xuiTerminalGetScrollSnapshot(terminal, &scroll)) &&
		OK(xuiScrollModelGetMaxOffset(&scroll, NULL, &max_y)) &&
		(at_tail ? max_y > 0 && scroll.fScrollY == max_y : scroll.fScrollY == offset && offset < max_y);
}

static int await_output(xui_context context, xui_widget terminal, const char* marker)
{
	ULONGLONG limit = GetTickCount64() + TIMEOUT_MS;
	do {
		if (!OK(xuiUpdate(context, 0)) || !snapshot(terminal)) return 0;
		if (after_line(screen, marker)) return 1;
		Sleep(1);
	} while (GetTickCount64() < limit);
	return 0;
}

static int check_conpty_close(xui_context context, xui_widget terminal, xui_terminal_session_t** handle, int terminate);

static int check_input_cancel(xui_context context, xui_widget terminal, xui_terminal_session_t** handle, int mode)
{
	xui_terminal_session_t* session = *handle;
	char* data = malloc(OVERSIZED_INPUT_BYTES);
	int status = 1;
	REQUIRE(data && await_output(context, terminal, "R161:READY"));
	memset(data, 'q', OVERSIZED_INPUT_BYTES);
	int oversized = xuiTerminalSessionWrite(session, data, OVERSIZED_INPUT_BYTES);
	REQUIRE(oversized == XUI_ERROR_BUFFER_TOO_SMALL);
	ULONGLONG start = GetTickCount64();
	REQUIRE(OK(xuiTerminalSessionWrite(session, data, CANCEL_INPUT_BYTES)));
	data[CANCEL_INPUT_BYTES] = '\0';
	REQUIRE(OK(xuiTerminalSetBracketedPaste(terminal, 1)));
	int full = xuiTerminalPasteText(terminal, data);
	ULONGLONG submit = GetTickCount64() - start;
	REQUIRE(full == XUI_ERROR_BUSY && submit < PASTE_DISPATCH_LIMIT_MS);
	REQUIRE(await_output(context, terminal, "R161:PENDING") && xuiTerminalSessionIsRunning(session) == 1);

	if (mode == 3) {
		/* Trigger a native repaint while the previously enqueued input is unread. */
		xui_terminal_stats_t stats;
		REQUIRE(OK(xuiTerminalResize(terminal, COLS + 3, ROWS + 1)));
		const ULONGLONG limit = GetTickCount64() + TIMEOUT_MS;
		do {
			REQUIRE(OK(xuiUpdate(context, 0)) && OK(xuiTerminalGetStats(terminal, &stats)));
			if (stats.iColumns == COLS + 3 && stats.iRows == ROWS + 1) break;
			Sleep(1);
		} while (GetTickCount64() < limit);
		REQUIRE(stats.iColumns == COLS + 3 && stats.iRows == ROWS + 1);
	}
	printf("ConPTY input capacity: oversized=%d, full=%d, submit=%llu ms, resized=%s\n",
		oversized, full, (unsigned long long)submit, mode == 3 ? "yes" : "no");
	status = check_conpty_close(context, terminal, handle, mode != 2);
done:
	free(data);
	return status;
}

static int check_split_line(xui_context context, xui_widget terminal, xui_terminal_session_t* session)
{
	xui_terminal_stats_t stats;
	REQUIRE(await_output(context, terminal, "R161:READY"));
	/* Drain the child's initial repaint before injecting an exact split. */
	Sleep(70);
	REQUIRE(xuiTerminalSessionPoll(session) >= 0 && OK(xuiTerminalClear(terminal)));
	REQUIRE(OK(xuiTerminalWriteText(terminal, "\x1b[Hkeep-first-row\x1b[10;1Hbottom\r")) &&
		OK(xuiTerminalFlush(terminal)));
	REQUIRE(OK(xuiTerminalResize(terminal, COLS, ROWS + 2)) &&
		OK(xuiTerminalGetStats(terminal, &stats)));
	printf("split line: before LF grid=%dx%d history=%d\n", stats.iColumns, stats.iRows, stats.iHistoryDisplayRows);
	REQUIRE(stats.iRows == ROWS && stats.iHistoryDisplayRows == 0);
	REQUIRE(OK(xuiTerminalWriteText(terminal, "\n")) && OK(xuiTerminalFlush(terminal)) && OK(xuiUpdate(context, 0)) &&
		OK(xuiTerminalGetStats(terminal, &stats)));
	printf("split line: after LF grid=%dx%d history=%d\n", stats.iColumns, stats.iRows, stats.iHistoryDisplayRows);
	REQUIRE(stats.iRows == ROWS + 2 && stats.iHistoryDisplayRows == 1 &&
		snapshot(terminal) && after_line(screen, "keep-first-row"));

	Sleep(70);
	REQUIRE(xuiTerminalSessionPoll(session) >= 0 && OK(xuiTerminalGetStats(terminal, &stats)));
	int history = stats.iHistoryDisplayRows;
	REQUIRE(OK(xuiTerminalWriteText(terminal, "\x1b[12;1Hlone-return\r")) && OK(xuiTerminalFlush(terminal)));
	REQUIRE(OK(xuiTerminalResize(terminal, COLS, ROWS + 3)) && OK(xuiTerminalGetStats(terminal, &stats)));
	REQUIRE(stats.iRows == ROWS + 2);
	Sleep(100);
	REQUIRE(OK(xuiUpdate(context, 0)) && OK(xuiTerminalGetStats(terminal, &stats)));
	REQUIRE(stats.iRows == ROWS + 3 && stats.iHistoryDisplayRows == history);
	REQUIRE(OK(xuiTerminalWriteText(terminal, "\n")) && OK(xuiTerminalFlush(terminal)) &&
		OK(xuiTerminalGetStats(terminal, &stats)));
	REQUIRE(stats.iRows == ROWS + 3 && stats.iHistoryDisplayRows == history + 1);
	puts("split line: before and after the resize timeout, LF stored the old row; lone CR did not block resize");
	return 0;
done:
	return 1;
}

static DWORD WINAPI close_deadline(void* signal)
{
	if (WaitForSingleObject(signal, TIMEOUT_MS) == WAIT_TIMEOUT) {
		fputs("FAIL: closing ConPTY did not return before the test deadline.\n", stderr);
		fflush(stderr);
		ExitProcess(124);
	}
	return 0;
}

static int check_conpty_close(xui_context context, xui_widget terminal, xui_terminal_session_t** handle, int terminate)
{
	xui_terminal_session_t* session = *handle;
	if (xuiTerminalSessionIsRunning(session) != 1) return 1;
	HANDLE finished = CreateEventW(NULL, TRUE, FALSE, NULL);
	if (!finished) return 1;
	HANDLE guard = CreateThread(NULL, 0, close_deadline, finished, 0, NULL);
	if (!guard) {
		CloseHandle(finished);
		return 1;
	}
	const ULONGLONG start = GetTickCount64();
	printf("Closing live ConPTY (%s).\n", terminate ? "terminate" : "destroy");
	fflush(stdout);
	int status = XUI_OK;
	if (terminate) status = xuiTerminalSessionTerminate(session);
	else {
		xuiTerminalSessionDestroy(session);
		*handle = NULL;
	}
	const ULONGLONG elapsed = GetTickCount64() - start;
	SetEvent(finished);
	WaitForSingleObject(guard, INFINITE);
	CloseHandle(guard);
	CloseHandle(finished);
	printf("ConPTY close: returned after %llu ms, status=%d\n", (unsigned long long)elapsed, status);
	if (!OK(status) || elapsed >= PASTE_DISPATCH_LIMIT_MS) return 1;
	if (terminate && (xuiTerminalSessionIsRunning(session) != 0 ||
	    xuiTerminalSessionWrite(session, "x", 1) != XUI_ERROR_BACKEND_FAILED)) return 1;
	return !OK(xuiTerminalDetachSession(terminal)) || !OK(xuiUpdate(context, 0));
}

static int check_resize(xui_context context, xui_widget terminal, xui_terminal_session_t* session,
	const resize_case_t* test, HANDLE paste_event)
{
	xui_terminal_stats_t before, now, resized;
	uint64_t max_read = 0, max_parsed = 0;
	uint64_t requested_at = 0;
	int step = 0, active = 0, running, waiting = 0, deferred = 0;
	int old_columns = 0, old_rows = 0, moved_in_history = 0, pasted = 0;
	pressure_input_t input = {0};
	char line[64], latest[64];
	const char* pos;
	const char end[] = "R152:RESIZE-END";
	const char* const selected[] = {test->pressure ? "R149:ROW:01" : "R149:ROW:00", "abcd"};
	const char* extended = test->pressure ? "R149:ROW:01 a" : "R149:ROW:00 a";
	const int anchor[] = {0, 12}, endpoint[] = {11, 16};
	const int rows_per_burst = test->rows_per_burst;
	const int lines = (RESIZES + 1) * rows_per_burst;
	const float view_offset = test->pressure ? CELL_H : 0.0f;
	ULONGLONG deadline = GetTickCount64() + (test->pressure ? COMPOUND_TIMEOUT_MS : TIMEOUT_MS);

	REQUIRE(OK(xuiTerminalGetStats(terminal, &before)));
	if (test->pressure)
		REQUIRE(OK(xuiTerminalSetInputCallback(terminal, pressure_input, &input)));
	do {
		REQUIRE(OK(xuiUpdate(context, 0)) && OK(xuiTerminalGetStats(terminal, &now)));
		const uint64_t received = now.iOutputBytesReceived - before.iOutputBytesReceived;
		const uint64_t parsed = now.iOutputBytesParsed - before.iOutputBytesParsed;
		const uint64_t room = before.iQueuedBytes >= BUDGET ? 0 : (uint64_t)(BUDGET - before.iQueuedBytes);
		const uint64_t available = (uint64_t)before.iQueuedBytes + received;
		REQUIRE(received <= room && parsed == (available < BUDGET ? available : BUDGET) &&
			(uint64_t)now.iQueuedBytes == available - parsed);
		if (received > max_read) max_read = received;
		if (parsed > max_parsed) max_parsed = parsed;
		if (received) ++active;
		REQUIRE(snapshot(terminal));
		running = xuiTerminalSessionIsRunning(session);
		REQUIRE(running >= 0);
		if (test->pressure && !pasted) {
			format_line(line, sizeof(line), COMPOUND_PASTE_ROW);
			if (after_line(screen, line)) {
				REQUIRE(running && now.iHistoryDisplayRows > 0 &&
					OK(xuiTerminalSetScrollOffset(terminal, view_offset)) &&
					mouse(context, terminal, WM_LBUTTONDOWN, anchor[0]) &&
					mouse(context, terminal, WM_MOUSEMOVE, endpoint[0]) &&
					captured(context, terminal) && selection(terminal, selected[0]) &&
					scroll_position(terminal, view_offset, 0));
				proxy.onClipboardGetText = pressure_clipboard;
				ULONGLONG start = GetTickCount64();
				pasted = paste_shortcut(context);
				ULONGLONG elapsed = GetTickCount64() - start;
				proxy.onClipboardGetText = NULL;
				printf("compound paste: %zu UTF-8 bytes, dispatch=%llu ms\n",
					PASTE_BLOCKS * (sizeof(paste_text) - 1), (unsigned long long)elapsed);
				REQUIRE(elapsed < PASTE_DISPATCH_LIMIT_MS && pasted && captured(context, terminal) &&
					selection(terminal, selected[0]) && scroll_position(terminal, 0, 1));
				REQUIRE(OK(xuiTerminalInputText(terminal, "K")) &&
					OK(xuiTerminalSetScrollOffset(terminal, view_offset)) &&
					OK(xuiTerminalGetStats(terminal, &resized)) && same_queue(now, resized));
				REQUIRE(input.packets == 2 && input.framed == 1 && input.following_key == 1);
			}
		}
		if (step < RESIZES && !waiting) {
			int request_row = test->pressure && !step ? COMPOUND_LATE_ROW : step * rows_per_burst;
			format_line(line, sizeof(line), request_row);
			if (after_line(screen, line)) {
				/* Resize after the first row but before the rest of this burst is drained. */
				format_line(latest, sizeof(latest), (step + 1) * rows_per_burst - 1);
				REQUIRE(received && running && !strstr(screen, latest));
				if (test->drag_selection && (!test->pressure || step)) {
					REQUIRE((step != 0) == (now.iHistoryDisplayRows > 0));
					REQUIRE(OK(xuiTerminalSetScrollOffset(terminal, step ? 0.0f : view_offset)) &&
						mouse(context, terminal, WM_LBUTTONDOWN, anchor[step]) &&
						mouse(context, terminal, WM_MOUSEMOVE, endpoint[step]) &&
						captured(context, terminal) && selection(terminal, selected[step]));
				}
				if (test->pressure && !step)
					REQUIRE(pasted && captured(context, terminal) && selection(terminal, selected[0]));
				if (test->coalesce && !step) {
					/* This request must never become the child-visible size. */
					REQUIRE(OK(xuiTerminalResize(terminal, resize_steps[step].cols - 1, resize_steps[step].rows + 1)) &&
						OK(xuiTerminalGetStats(terminal, &resized)));
					REQUIRE(resized.iColumns == now.iColumns && resized.iRows == now.iRows && same_queue(now, resized));
				}
				if (test->drag_selection) {
					/* Layout must agree with the grid request while dispatching native input. */
					REQUIRE(OK(xuiWidgetSetRect(terminal, (xui_rect_t){0, 0,
						resize_steps[step].cols * CELL_W + 2 * PAD, resize_steps[step].rows * CELL_H + 2 * PAD})) &&
						OK(xuiLayout(context)));
				} else {
					REQUIRE(OK(xuiTerminalResize(terminal, resize_steps[step].cols, resize_steps[step].rows)));
				}
				REQUIRE(OK(xuiTerminalGetStats(terminal, &resized)));
				REQUIRE(same_queue(now, resized));
				old_columns = now.iColumns;
				old_rows = now.iRows;
				requested_at = now.iOutputBytesParsed;
				now = resized;
				waiting = 1;
				if (now.iColumns == old_columns && now.iRows == old_rows) ++deferred;
				if (test->drag_selection && (now.iColumns != old_columns || now.iRows != old_rows)) {
					fprintf(stderr, "selection window lost at step %d: resize applied immediately (%dx%d -> %dx%d)\n",
						step, old_columns, old_rows, now.iColumns, now.iRows);
					goto done;
				}
				if (paste_event && !test->pressure && !step) {
					if (now.iColumns != old_columns || now.iRows != old_rows)
						fprintf(stderr, "paste window lost: resize applied immediately (%dx%d -> %dx%d)\n",
							old_columns, old_rows, now.iColumns, now.iRows);
					REQUIRE(now.iColumns == old_columns && now.iRows == old_rows);
					REQUIRE(paste_shortcut(context));
					/* The child must receive the exact paste at the old size before the next Update. */
					REQUIRE(WaitForSingleObject(paste_event, TIMEOUT_MS) == WAIT_OBJECT_0);
					REQUIRE(OK(xuiTerminalGetStats(terminal, &resized)) && same_queue(now, resized) &&
						resized.iColumns == old_columns && resized.iRows == old_rows);
				}
			}
		}
		if (waiting && now.iColumns == resize_steps[step].cols && now.iRows == resize_steps[step].rows) {
			if (test->drag_selection) {
				REQUIRE(now.iOutputBytesParsed - requested_at > BUDGET && after_line(screen, latest));
				if (!step) {
					const char* expected = test->pressure ? "R149:ROW:01 abc" : "R149:ROW:00 abc";
					const char* moved = test->pressure ? "R149:ROW:01 ab" : "R149:ROW:00 ab";
					if (!captured(context, terminal)) fputs("selection: height commit lost pointer capture\n", stderr);
					REQUIRE(moved_in_history && captured(context, terminal) && selection(terminal, extended));
					REQUIRE(!test->pressure || scroll_position(terminal, view_offset, 0));
					REQUIRE(mouse(context, terminal, WM_MOUSEMOVE, 14) && selection(terminal, moved) &&
						mouse(context, terminal, WM_LBUTTONUP, 15) && selection(terminal, expected) &&
						OK(xuiTerminalCopySelection(terminal)) &&
						!strcmp(xuiTestRecorderGetClipboardText(&proxy), expected));
					printf("selection: height resize retained capture and %s text; copied [%s]\n",
						test->pressure ? "scrolled history" : "live-to-history", expected);
				} else {
					REQUIRE(xuiGetPointerCapture(context) == NULL && selection(terminal, ""));
					REQUIRE(mouse(context, terminal, WM_MOUSEMOVE, 18) &&
						xuiGetPointerCapture(context) == NULL && selection(terminal, ""));
					REQUIRE(mouse(context, terminal, WM_LBUTTONUP, 18) && selection(terminal, ""));
					puts("selection: width resize canceled drag; stale move and release did not restore it");
				}
				REQUIRE(GetCapture() == NULL && xuiGetPointerCapture(context) == NULL);
				REQUIRE(OK(xuiTerminalGetStats(terminal, &resized)) && same_queue(now, resized));
			}
			if (paste_event && !test->pressure && !step) {
				uint64_t drained = now.iOutputBytesParsed - requested_at;
				REQUIRE(requested_at && drained > BUDGET);
				printf("paste: child received %zu UTF-16 units at %dx%d; %" PRIu64 " output bytes parsed afterward before resize\n",
					wcslen(paste_expected), old_columns, old_rows, drained);
			}
			if (test->pressure && !step) REQUIRE(SetEvent(paste_event));
			printf("resize: %dx%d -> %dx%d, requested at row %d of %d, no synchronous read or parse\n",
				old_columns, old_rows, now.iColumns, now.iRows,
				test->pressure && !step ? COMPOUND_LATE_ROW : step * rows_per_burst, lines);
			REQUIRE(OK(xuiTerminalSessionWrite(session, &resize_steps[step].ack, 1)));
			++step;
			waiting = 0;
		} else if (waiting) {
			REQUIRE(now.iColumns == old_columns && now.iRows == old_rows);
			if (test->drag_selection) {
				REQUIRE(captured(context, terminal) &&
					selection(terminal, !step && moved_in_history ? extended : selected[step]));
				if (!step && !moved_in_history && now.iHistoryDisplayRows > 0) {
					/* Continue the held drag in history at the old size. */
					REQUIRE(OK(xuiTerminalSetScrollOffset(terminal, view_offset)) &&
						mouse(context, terminal, WM_MOUSEMOVE, 13) && captured(context, terminal) &&
						selection(terminal, extended));
					REQUIRE(OK(xuiTerminalGetStats(terminal, &resized)) && same_queue(now, resized) &&
						resized.iColumns == old_columns && resized.iRows == old_rows);
					moved_in_history = 1;
				}
			}
		}
		before = now;
		if (!running && after_line(screen, end)) break;
		Sleep(1);
	} while (GetTickCount64() < deadline);
	REQUIRE(step == RESIZES && !running && now.iQueuedBytes == 0 && after_line(screen, end));
	REQUIRE(max_read == BUDGET && max_parsed == BUDGET);
	format_line(line, sizeof(line), 0);
	pos = strstr(screen, line);
	for (int i = 0; i < lines; ++i) {
		format_line(line, sizeof(line), i);
		REQUIRE(pos && !strncmp(pos, line, strlen(line)));
		pos = after_line(pos, line);
	}
	REQUIRE(pos && !strncmp(pos, end, strlen(end)));
	if (rows_per_burst == SCROLL_RESIZE_ROWS) REQUIRE(deferred > 0);
	if (test->pressure)
		printf("compound: child emitted %d rows with unread input at %dx%d, waited for height commit,"
			" verified %zu UTF-16 units and subsequent input; host submitted one bracketed packet\n",
			SCROLL_RESIZE_ROWS - COMPOUND_LATE_ROW, COLS, ROWS, PASTE_BLOCKS * wcslen(paste_expected));
	printf("resize: ordered rows=%d/%d, active=%d, deferred=%d, max read=%" PRIu64 " max parsed=%" PRIu64
		" B/update (budget=%d)\n", lines, lines, active, deferred, max_read, max_parsed, BUDGET);
	if (test->pressure) (void)xuiTerminalSetInputCallback(terminal, NULL, NULL);
	return 0;
done:
	if (test->pressure) (void)xuiTerminalSetInputCallback(terminal, NULL, NULL);
	fprintf(stderr, "resize: step=%d, active=%d, screen=[%s]\n", step, active, screen);
	return 1;
}

static int frame(void* user)
{
	xui_context context = NULL;
	xui_widget root = NULL, terminal = NULL;
	xui_terminal_session_t* session = NULL;
	xui_terminal_stats_t before, now;
	RECT client;
	char path[MAX_PATH], command[MAX_PATH + 128], line[64];
	const char* pos;
	ULONGLONG deadline, start, elapsed;
	uint64_t delta, maximum = 0, total = 0, read_maximum = 0;
	int active = 0, over = 0, over_read = 0, empty = 0, polled = 0, manual_maximum = 0;
	int rc, queued, running;
	HWND window = (HWND)xgePlatformNativeHandle();
	const xui_context_desc_t ctx = {.iSize = sizeof(ctx), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_terminal_desc_t term = {.iSize = sizeof(term), .iColumns = COLS, .iRows = ROWS,
		.iScrollbackLimit = 128, .iParseBudgetBytes = BUDGET, .fCellWidth = CELL_W,
		.fCellHeight = CELL_H, .fPadding = PAD};
	const xui_terminal_process_desc_t process = {.iSize = sizeof(process), .iFlags = XUI_TERMINAL_PROCESS_CONPTY,
		.iColumns = COLS, .iRows = ROWS, .sCommandLine = command};
	const resize_case_t* resize = user;
	HANDLE paste_event = NULL;

	REQUIRE(window && IsWindowUnicode(window));
	SetFocus(window);
	REQUIRE(GetFocus() == window && GetClientRect(window, &client));
	xuiTestRecorderInit(&proxy);
	REQUIRE(OK(xuiCreateEx(&ctx, &context)) && OK(xuiTestRecord(context, &proxy.hooks)) &&
		OK(xuiWidgetCreate(context, &root)) && OK(xuiSetRootWidget(context, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) && OK(xuiTerminalCreate(context, &terminal, &term)) &&
		OK(xuiWidgetAddChild(root, terminal)) && OK(xuiSetViewportSize(context, client.right, client.bottom)) &&
		OK(xuiWidgetSetRect(terminal, (xui_rect_t){0, 0, COLS * CELL_W + 2 * PAD, ROWS * CELL_H + 2 * PAD})) &&
		OK(xuiLayout(context)) && pump(context, client) && OK(xuiSetFocusWidget(context, terminal)));
	REQUIRE(xuiGetFocusWidget(context) == terminal && xuiTerminalGetParseBudget(terminal) == BUDGET);
	if (resize->pressure) REQUIRE(OK(xuiTerminalSetBracketedPaste(terminal, 1)));
	DWORD length = GetModuleFileNameA(NULL, path, MAX_PATH);
	REQUIRE(length > 0 && length < MAX_PATH);
	const char* child_mode = resize->cancel ? "--input-cancel-child" : !resize->rows_per_burst ? "--child" :
		resize->rows_per_burst == SCROLL_RESIZE_ROWS ? "--resize-scroll-child" : "--resize-child";
	if (resize->paste || resize->pressure || resize->split_line) {
		/* Pass the name rather than inheriting a handle through ConPTY. */
		char name[80];
		snprintf(name, sizeof(name), "Local\\XUI-Terminal-Paste-%lu-%llu", GetCurrentProcessId(),
			(unsigned long long)GetTickCount64());
		paste_event = CreateEventA(NULL, TRUE, FALSE, name);
		REQUIRE(paste_event && GetLastError() != ERROR_ALREADY_EXISTS);
		const char* mode = resize->split_line ? "--split-line-child" :
			resize->pressure ? "--compound-child" : "--resize-paste-child";
		snprintf(command, sizeof(command), "\"%s\" %s %s", path, mode, name);
	} else {
		snprintf(command, sizeof(command), "\"%s\" %s", path, child_mode);
	}
	REQUIRE((session = xuiTerminalCreateProcessSession(&process)) != NULL &&
		OK(xuiTerminalAttachSession(terminal, session)));
	if (resize->split_line) {
		result = check_split_line(context, terminal, session);
		if (resize->close_after_resize && result == 0) {
			result = check_conpty_close(context, terminal, &session, resize->close_after_resize == 2);
			goto done;
		}
		/* Keep the line-order-only path independent of live teardown. */
		REQUIRE(SetEvent(paste_event));
		deadline = GetTickCount64() + TIMEOUT_MS;
		while (xuiTerminalSessionIsRunning(session) == 1 && GetTickCount64() < deadline) {
			if (xuiTerminalSessionPoll(session) < 0) { result = 1; break; }
			Sleep(1);
		}
		if (xuiTerminalSessionIsRunning(session) != 0 || xuiTerminalSessionPoll(session) < 0) result = 1;
		goto done;
	}
	if (resize->cancel) {
		result = check_input_cancel(context, terminal, &session, resize->cancel);
		goto done;
	}
	if (resize->rows_per_burst) {
		result = check_resize(context, terminal, session, resize, paste_event);
		goto done;
	}
	deadline = GetTickCount64() + TIMEOUT_MS;
	do {
		REQUIRE(OK(xuiUpdate(context, 0)) && snapshot(terminal));
		if (strstr(screen, "R149:READY")) break;
		Sleep(1);
	} while (GetTickCount64() < deadline);
	if (!strstr(screen, "R149:READY") && OK(xuiTerminalGetStats(terminal, &now)))
		fprintf(stderr, "startup: running=%d received=%" PRIu64 " parsed=%" PRIu64 " grid=%dx%d screen=[%s]\n",
			xuiTerminalSessionIsRunning(session), now.iOutputBytesReceived, now.iOutputBytesParsed,
			now.iColumns, now.iRows, screen);
	REQUIRE(strstr(screen, "R149:READY"));

	REQUIRE(OK(xuiTerminalWrite(terminal, local_bytes, (int)sizeof(local_bytes))));
	REQUIRE(OK(xuiTerminalGetStats(terminal, &before)) && before.iQueuedBytes > 3 * BUDGET);
	queued = before.iQueuedBytes;
	SendMessageW(window, WM_CHAR, L'a', 1);
	SendMessageW(window, WM_CHAR, 0x00e9, 1);
	SendMessageW(window, WM_KEYDOWN, VK_RETURN, MAKELPARAM(1, MapVirtualKeyW(VK_RETURN, MAPVK_VK_TO_VSC)));
	SendMessageW(window, WM_KEYUP, VK_RETURN, MAKELPARAM(1, 0xc000 | MapVirtualKeyW(VK_RETURN, MAPVK_VK_TO_VSC)));
	REQUIRE(pump(context, client));
	start = GetTickCount64();
	deadline = start + TIMEOUT_MS;
	do {
		REQUIRE(OK(xuiUpdate(context, 0)) && OK(xuiTerminalGetStats(terminal, &now)) && snapshot(terminal));
		REQUIRE(!strstr(screen, "R149:BAD-INPUT"));
		delta = now.iOutputBytesParsed - before.iOutputBytesParsed;
		const uint64_t received = now.iOutputBytesReceived - before.iOutputBytesReceived;
		const uint64_t room = before.iQueuedBytes >= BUDGET ? 0 : (uint64_t)(BUDGET - before.iQueuedBytes);
		if (received > room) ++over_read;
		if (received > read_maximum) read_maximum = received;
		if (delta > BUDGET) ++over;
		if (delta > maximum) maximum = delta;
		if (delta > 0) ++active; else ++empty;
		total += delta;
		before = now;
		if (after_line(screen, automatic_end)) break;
		if (!delta) Sleep(1);
	} while (GetTickCount64() < deadline);
	elapsed = GetTickCount64() - start;
	REQUIRE(after_line(screen, automatic_end) && now.iQueuedBytes == 0);
	format_line(line, sizeof(line), 0);
	pos = strstr(screen, line);
	REQUIRE(pos != NULL);
	for (int i = 0; i < LINES; ++i) {
		format_line(line, sizeof(line), i);
		const char* next = after_line(pos, line);
		REQUIRE(next && !strncmp(pos, line, strlen(line)));
		pos = next;
	}
	REQUIRE(!strncmp(pos, automatic_end, strlen(automatic_end)));
	printf("automatic: native ASCII + Unicode + Enter, ordered rows=%d/%d, local backlog=%d; "
		"parsed=%" PRIu64 " bytes, active=%d empty=%d, max parsed=%" PRIu64 " max read=%" PRIu64
		" B/update, over parse=%d over read=%d, budget=%d, peak queue=%d B, elapsed=%llu ms\n",
		LINES, LINES, queued, total, active, empty, maximum, read_maximum, over, over_read,
		BUDGET, now.iQueuePeakBytes, (unsigned long long)elapsed);

	SendMessageW(window, WM_CHAR, L'p', 1);
	REQUIRE(pump(context, client));
	deadline = GetTickCount64() + TIMEOUT_MS;
	do {
		rc = xuiTerminalSessionPoll(session);
		REQUIRE(rc >= 0 && OK(xuiTerminalGetStats(terminal, &now)) && snapshot(terminal));
		REQUIRE(now.iQueuedBytes == 0 && now.iOutputBytesParsed - before.iOutputBytesParsed == (uint64_t)rc);
		polled += rc;
		if (rc > manual_maximum) manual_maximum = rc;
		before = now;
		if (strstr(screen, manual_end)) break;
		Sleep(1);
	} while (GetTickCount64() < deadline);
	REQUIRE(after_line(screen, manual_line) && strstr(screen, manual_end));
	REQUIRE(polled > BUDGET && manual_maximum > BUDGET);
	printf("explicit: %d bytes, max=%d B/poll, immediately parsed\n", polled, manual_maximum);

	REQUIRE(OK(xuiTerminalSetParseBudget(terminal, 0)));
	REQUIRE(OK(xuiTerminalWrite(terminal, local_bytes, (int)sizeof(local_bytes))));
	REQUIRE(OK(xuiTerminalGetStats(terminal, &before)) && before.iQueuedBytes == queued);
	REQUIRE(OK(xuiUpdate(context, 0)) && OK(xuiTerminalGetStats(terminal, &now)) &&
		now.iQueuedBytes == 0 && now.iOutputBytesParsed - before.iOutputBytesParsed ==
			(uint64_t)queued + now.iOutputBytesReceived - before.iOutputBytesReceived);
	SendMessageW(window, WM_CHAR, L'z', 1);
	REQUIRE(pump(context, client));
	before = now;
	deadline = GetTickCount64() + TIMEOUT_MS;
	do {
		REQUIRE(OK(xuiUpdate(context, 0)) && OK(xuiTerminalGetStats(terminal, &now)) &&
			now.iQueuedBytes == 0 && snapshot(terminal));
		running = xuiTerminalSessionIsRunning(session);
		REQUIRE(running >= 0);
		if (!running && strstr(screen, unlimited_end)) break;
		Sleep(1);
	} while (GetTickCount64() < deadline);
	REQUIRE(strstr(screen, unlimited_end) && !running);
	printf("zero budget: %d local bytes in one update, %" PRIu64 " process bytes, child exited\n",
		queued, now.iOutputBytesParsed - before.iOutputBytesParsed);
	result = over || over_read ? 2 : 0;
done:
	if (session) xuiTerminalSessionDestroy(session);
	if (paste_event) CloseHandle(paste_event);
	if (context) xuiDestroy(context);
	xgeQuit();
	return XGE_OK;
}

int main(int argc, char** argv)
{
	if (argc == 2 && strcmp(argv[1], "--child") == 0) return child();
	if (argc == 2 && strcmp(argv[1], "--input-cancel-child") == 0) return cancel_child();
	if (argc == 3 && strcmp(argv[1], "--split-line-child") == 0) return split_line_child(argv[2]);
	if (argc == 2 && strcmp(argv[1], "--resize-child") == 0) return resize_child(RESIZE_ROWS, NULL, 0);
	if (argc == 2 && strcmp(argv[1], "--resize-scroll-child") == 0) return resize_child(SCROLL_RESIZE_ROWS, NULL, 0);
	if (argc == 3 && strcmp(argv[1], "--resize-paste-child") == 0) return resize_child(SCROLL_RESIZE_ROWS, argv[2], 0);
	if (argc == 3 && strcmp(argv[1], "--compound-child") == 0) return resize_child(SCROLL_RESIZE_ROWS, argv[2], 1);
	resize_case_t resize = {0};
	if (argc == 2 && strcmp(argv[1], "--resize-split-line") == 0) resize.split_line = 1;
	if (argc == 2 && strcmp(argv[1], "--resize-close") == 0)
		resize = (resize_case_t){.split_line = 1, .close_after_resize = 1};
	if (argc == 2 && strcmp(argv[1], "--resize-terminate") == 0)
		resize = (resize_case_t){.split_line = 1, .close_after_resize = 2};
	if (argc == 2 && strcmp(argv[1], "--resize-close-paste") == 0) resize.cancel = 3;
	if (argc == 2 && strcmp(argv[1], "--input-terminate") == 0) resize.cancel = 1;
	if (argc == 2 && strcmp(argv[1], "--input-destroy") == 0) resize.cancel = 2;
	if (argc == 2 && strcmp(argv[1], "--resize") == 0) resize.rows_per_burst = RESIZE_ROWS;
	/* Cover a burst that crosses the old viewport's scroll boundary. */
	if (argc == 2 && strcmp(argv[1], "--resize-scroll") == 0) resize.rows_per_burst = SCROLL_RESIZE_ROWS;
	if (argc == 2 && strcmp(argv[1], "--resize-coalesce") == 0) resize = (resize_case_t){.rows_per_burst = SCROLL_RESIZE_ROWS, .coalesce = 1};
	if (argc == 2 && strcmp(argv[1], "--resize-paste") == 0) resize = (resize_case_t){.rows_per_burst = SCROLL_RESIZE_ROWS, .paste = 1};
	if (argc == 2 && strcmp(argv[1], "--resize-select") == 0)
		resize = (resize_case_t){.rows_per_burst = SCROLL_RESIZE_ROWS, .drag_selection = 1};
	if (argc == 2 && strcmp(argv[1], "--resize-compound") == 0)
		resize = (resize_case_t){.rows_per_burst = SCROLL_RESIZE_ROWS, .coalesce = 1,
			.drag_selection = 1, .pressure = 1};

	WCHAR name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-Terminal-ConPTY-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 1;
	}
	const xge_desc_t desc = {.sTitle = "Terminal Win32 ConPTY queue", .iWidth = 480, .iHeight = 210,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, &resize);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("Terminal Win32 ConPTY queue: %s (xge=%d)\n",
		result == 0 ? "PASS" : result == 2 ? "BUDGET MISMATCH" : "FIXTURE FAILURE", status);
	return status == XGE_OK ? result : 1;
}
