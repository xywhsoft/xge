#include "xge.h"
#include "xui.h"
#include "xui_test_proxy.h"

#include <windows.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

enum { COLS = 56, ROWS = 10, CELL_W = 8, CELL_H = 16, PAD = 2,
	BUDGET = 31, LINES = 48, TIMEOUT_MS = 6000, RESIZE_ROWS = 8, SCROLL_RESIZE_ROWS = 16 };

static const struct {
	int cols, rows;
	char ack;
} resize_steps[] = {{COLS, ROWS + 2, 'h'}, {COLS - 4, ROWS + 2, 'w'}};
enum { RESIZES = sizeof(resize_steps) / sizeof(resize_steps[0]) };

typedef struct resize_case_t {
	int rows_per_burst;
	int coalesce;
} resize_case_t;

/* Exercise the existing queue without moving the child application's cursor. */
static const char local_bytes[117];
static const char manual_line[] = "R149:MANUAL abcdefghijklmnopqrstuvwxyz";
static const char automatic_end[] = "R149:AUTO-END";
static const char manual_end[] = "R149:MANUAL-END";
static const char unlimited_end[] = "R149:UNLIMITED-END";
static char screen[8192];
static xui_test_proxy_state_t proxy;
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

static int resize_child(int rows_per_burst)
{
	if (!child_open(GENERIC_READ | GENERIC_WRITE)) return 21;
	for (int step = 0; step <= RESIZES; ++step) {
		/* Keep the first burst below the initial viewport's scroll boundary. */
		char burst[SCROLL_RESIZE_ROWS * 64];
		size_t used = 0;
		for (int i = 0; i < rows_per_burst; ++i) {
			char line[64];
			format_line(line, sizeof(line), step * rows_per_burst + i);
			int length = snprintf(burst + used, sizeof(burst) - used, "%s\r\n", line);
			if (length < 0 || (size_t)length >= sizeof(burst) - used) return 22;
			used += (size_t)length;
		}
		if (!child_write(burst)) return 22;
		if (step == RESIZES) break;
		if (!child_read(resize_steps[step].ack)) return 23;
		ULONGLONG deadline = GetTickCount64() + TIMEOUT_MS;
		for (;;) {
			CONSOLE_SCREEN_BUFFER_INFO info;
			if (!GetConsoleScreenBufferInfo(child_output, &info)) return 24;
			if (info.srWindow.Right - info.srWindow.Left + 1 == resize_steps[step].cols &&
				info.srWindow.Bottom - info.srWindow.Top + 1 == resize_steps[step].rows) break;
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

static int check_resize(xui_context context, xui_widget terminal, xui_terminal_session_t* session, const resize_case_t* test)
{
	xui_terminal_stats_t before, now, resized;
	uint64_t max_read = 0, max_parsed = 0;
	int step = 0, active = 0, running, waiting = 0, deferred = 0;
	int old_columns = 0, old_rows = 0;
	char line[64], latest[64];
	const char* pos;
	const char end[] = "R152:RESIZE-END";
	const int rows_per_burst = test->rows_per_burst;
	const int lines = (RESIZES + 1) * rows_per_burst;
	ULONGLONG deadline = GetTickCount64() + TIMEOUT_MS;

	REQUIRE(OK(xuiTerminalGetStats(terminal, &before)));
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
		if (step < RESIZES && !waiting) {
			format_line(line, sizeof(line), step * rows_per_burst);
			if (after_line(screen, line)) {
				/* Resize after the first row but before the rest of this burst is drained. */
				format_line(latest, sizeof(latest), (step + 1) * rows_per_burst - 1);
				REQUIRE(received && running && !strstr(screen, latest));
				if (test->coalesce && !step) {
					/* This request must never become the child-visible size. */
					REQUIRE(OK(xuiTerminalResize(terminal, resize_steps[step].cols - 1, resize_steps[step].rows + 1)) &&
						OK(xuiTerminalGetStats(terminal, &resized)));
					REQUIRE(resized.iColumns == now.iColumns && resized.iRows == now.iRows && same_queue(now, resized));
				}
				REQUIRE(OK(xuiTerminalResize(terminal, resize_steps[step].cols, resize_steps[step].rows)) &&
					OK(xuiTerminalGetStats(terminal, &resized)));
				REQUIRE(same_queue(now, resized));
				old_columns = now.iColumns;
				old_rows = now.iRows;
				now = resized;
				waiting = 1;
				if (now.iColumns == old_columns && now.iRows == old_rows) ++deferred;
			}
		}
		if (waiting && now.iColumns == resize_steps[step].cols && now.iRows == resize_steps[step].rows) {
			printf("resize: %dx%d -> %dx%d, requested at row %d of %d, no synchronous read or parse\n",
				old_columns, old_rows, now.iColumns, now.iRows, step * rows_per_burst, lines);
			REQUIRE(OK(xuiTerminalSessionWrite(session, &resize_steps[step].ack, 1)));
			++step;
			waiting = 0;
		} else if (waiting) {
			REQUIRE(now.iColumns == old_columns && now.iRows == old_rows);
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
	printf("resize: ordered rows=%d/%d, active=%d, deferred=%d, max read=%" PRIu64 " max parsed=%" PRIu64
		" B/update (budget=%d)\n", lines, lines, active, deferred, max_read, max_parsed, BUDGET);
	return 0;
done:
	fprintf(stderr, "resize: step=%d, active=%d, screen=[%s]\n", step, active, screen);
	return 1;
}

static int pump(xui_context context, RECT client)
{
	return OK(xuiProxyXgePumpInputRect(context,
		(xui_rect_t){0, 0, (float)client.right, (float)client.bottom})) &&
		OK(xuiDispatchPendingEvents(context));
}

static int frame(void* user)
{
	xui_context context = NULL;
	xui_widget root = NULL, terminal = NULL;
	xui_terminal_session_t* session = NULL;
	xui_terminal_stats_t before, now;
	RECT client;
	char path[MAX_PATH], command[MAX_PATH + 24], line[64];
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

	REQUIRE(window && IsWindowUnicode(window));
	SetFocus(window);
	REQUIRE(GetFocus() == window && GetClientRect(window, &client));
	xuiTestProxyInit(&proxy);
	REQUIRE(OK(xuiCreateEx(&ctx, &context)) && OK(xuiSetProxy(context, &proxy.tProxy)) &&
		OK(xuiWidgetCreate(context, &root)) && OK(xuiSetRootWidget(context, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) && OK(xuiTerminalCreate(context, &terminal, &term)) &&
		OK(xuiWidgetAddChild(root, terminal)) && OK(xuiSetViewportSize(context, client.right, client.bottom)) &&
		OK(xuiWidgetSetRect(terminal, (xui_rect_t){0, 0, COLS * CELL_W + 2 * PAD, ROWS * CELL_H + 2 * PAD})) &&
		OK(xuiLayout(context)) && pump(context, client) && OK(xuiSetFocusWidget(context, terminal)));
	REQUIRE(xuiGetFocusWidget(context) == terminal && xuiTerminalGetParseBudget(terminal) == BUDGET);
	DWORD length = GetModuleFileNameA(NULL, path, MAX_PATH);
	REQUIRE(length > 0 && length < MAX_PATH);
	const char* child_mode = !resize->rows_per_burst ? "--child" :
		resize->rows_per_burst == SCROLL_RESIZE_ROWS ? "--resize-scroll-child" : "--resize-child";
	snprintf(command, sizeof(command), "\"%s\" %s", path, child_mode);
	REQUIRE((session = xuiTerminalCreateProcessSession(&process)) != NULL &&
		OK(xuiTerminalAttachSession(terminal, session)));
	if (resize->rows_per_burst) {
		result = check_resize(context, terminal, session, resize);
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
		Sleep(1);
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
	if (context) xuiDestroy(context);
	xgeQuit();
	return XGE_OK;
}

int main(int argc, char** argv)
{
	if (argc == 2 && strcmp(argv[1], "--child") == 0) return child();
	if (argc == 2 && strcmp(argv[1], "--resize-child") == 0) return resize_child(RESIZE_ROWS);
	if (argc == 2 && strcmp(argv[1], "--resize-scroll-child") == 0) return resize_child(SCROLL_RESIZE_ROWS);
	resize_case_t resize = {0};
	if (argc == 2 && strcmp(argv[1], "--resize") == 0) resize.rows_per_burst = RESIZE_ROWS;
	/* Cover a burst that crosses the old viewport's scroll boundary. */
	if (argc == 2 && strcmp(argv[1], "--resize-scroll") == 0) resize.rows_per_burst = SCROLL_RESIZE_ROWS;
	if (argc == 2 && strcmp(argv[1], "--resize-coalesce") == 0) resize = (resize_case_t){SCROLL_RESIZE_ROWS, 1};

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
