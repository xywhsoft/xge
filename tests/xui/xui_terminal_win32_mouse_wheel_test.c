#include "xge.h"
#include "xui.h"
#include "xui_test_proxy.h"

#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

enum { COLS = 12, ROWS = 4, CELL_W = 8, CELL_H = 16, INSET = 2, ORIGIN = 20 };
enum { WIDTH = COLS * CELL_W + 2 * INSET, HEIGHT = ROWS * CELL_H + 2 * INSET };

static HWND window;
static xui_context context;
static xui_widget terminal;
static xui_test_proxy_state_t proxy;
static char input[256];
static size_t input_size;
static int ran, guards, failures, checks;

#define OK(c) ((c) == XUI_OK)
#define REQUIRE(c) do { ++checks; if (!(c)) { \
	fprintf(stderr, "line %d: %s\n", __LINE__, #c); ++guards; goto done; } } while (0)

static int pump(void)
{
	RECT client;
	return GetClientRect(window, &client) &&
		OK(xuiProxyXgePumpInputRect(context, (xui_rect_t){0, 0, (float)client.right, (float)client.bottom})) &&
		OK(xuiDispatchPendingEvents(context));
}

static void on_input(xui_widget widget, const uint8_t* bytes, int size, void* user)
{
	(void)widget;
	(void)user;
	if (size < 0 || (size_t)size > sizeof(input) - input_size) {
		++guards;
		return;
	}
	memcpy(input + input_size, bytes, (size_t)size);
	input_size += (size_t)size;
}

static int wheel(UINT message, int delta, UINT keys)
{
	/* WM_*WHEEL carries screen coordinates; use live grid column 3, row 2. */
	POINT p = {ORIGIN + INSET + 2 * CELL_W + CELL_W / 2, ORIGIN + INSET + CELL_H + CELL_H / 2};
	BYTE saved[256], neutral[256] = {0};
	int ok;
	if (!ClientToScreen(window, &p) || !GetKeyboardState(saved) || !SetKeyboardState(neutral)) return 0;
	SendMessageW(window, message, MAKEWPARAM(keys, delta), MAKELPARAM(p.x, p.y));
	ok = pump();
	return SetKeyboardState(saved) && ok;
}

static int output(const char* text)
{
	return OK(xuiTerminalWriteText(terminal, text)) && OK(xuiTerminalFlush(terminal));
}

static int scroll_is(float offset)
{
	xui_scroll_model_t scroll;
	return OK(xuiTerminalGetScrollSnapshot(terminal, &scroll)) && scroll.fScrollY == offset;
}

static void report_bytes(const char* label, const char* expected)
{
	size_t i;
	int matches = input_size == strlen(expected) && memcmp(input, expected, input_size) == 0;
	++checks;
	printf("%s: %s; expected %zu bytes, received %zu:", label, matches ? "PASS" : "FAIL", strlen(expected), input_size);
	for (i = 0; i < input_size; ++i) printf(" %02x", (unsigned char)input[i]);
	putchar('\n');
	if (!matches) ++failures;
	input_size = 0;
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
	REQUIRE(GetFocus() == window && GetClientRect(window, &client));
	xuiTestProxyInit(&proxy);
	REQUIRE(OK(xuiCreateEx(&ctx, &context)) && OK(xuiSetProxy(context, &proxy.tProxy)) &&
		OK(xuiWidgetCreate(context, &root)) && OK(xuiSetRootWidget(context, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) && OK(xuiTerminalCreate(context, &terminal, &term)) &&
		OK(xuiWidgetAddChild(root, terminal)) && OK(xuiSetViewportSize(context, client.right, client.bottom)) &&
		OK(xuiWidgetSetRect(terminal, (xui_rect_t){ORIGIN, ORIGIN, WIDTH, HEIGHT})) && OK(xuiLayout(context)) && pump());
	REQUIRE(OK(xuiTerminalSetInputCallback(terminal, on_input, NULL)) && output("\x1b[?1000;1006h"));

	REQUIRE(wheel(WM_MOUSEWHEEL, WHEEL_DELTA, 0) && wheel(WM_MOUSEWHEEL, -WHEEL_DELTA, 0) &&
		wheel(WM_MOUSEHWHEEL, -WHEEL_DELTA, 0) && wheel(WM_MOUSEHWHEEL, WHEEL_DELTA, 0));
	report_bytes("full detent directions", "\x1b[<64;3;2M\x1b[<65;3;2M\x1b[<66;3;2M\x1b[<67;3;2M");

	for (int i = 0; i < 3; ++i) REQUIRE(wheel(WM_MOUSEWHEEL, WHEEL_DELTA / 4, 0));
	report_bytes("three quarter detents", "");
	REQUIRE(wheel(WM_MOUSEWHEEL, WHEEL_DELTA / 4, 0));
	report_bytes("fourth quarter completes one detent", "\x1b[<64;3;2M");

	REQUIRE(wheel(WM_MOUSEWHEEL, 60, 0) && wheel(WM_MOUSEHWHEEL, 60, 0) && wheel(WM_MOUSEWHEEL, -30, 0));
	report_bytes("separate axes and vertical reversal", "");
	REQUIRE(wheel(WM_MOUSEWHEEL, 90, 0) && wheel(WM_MOUSEHWHEEL, 60, 0));
	report_bytes("remaining motion completes each axis independently", "\x1b[<64;3;2M\x1b[<67;3;2M");

	REQUIRE(wheel(WM_MOUSEWHEEL, 4, 0));
	report_bytes("non-binary partial detent", "");
	REQUIRE(wheel(WM_MOUSEWHEEL, 116, 0));
	report_bytes("non-binary deltas sum to exactly one native detent", "\x1b[<64;3;2M");

	REQUIRE(wheel(WM_MOUSEWHEEL, 90, 0) && output("\x1b[?1000l\x1b[?1000h\x1b[?1006l") &&
		wheel(WM_MOUSEWHEEL, -180, 0) && wheel(WM_MOUSEWHEEL, -60, 0));
	report_bytes("mode reset starts fresh; legacy gets two negative reports", "\x1b[Ma#\"\x1b[Ma#\"");

	REQUIRE(output("zero\r\none\r\ntwo\r\nthree\r\nfour\r\nfive\r\nsix\r\nseven\x1b[?1006h") && scroll_is(64.0f));
	REQUIRE(wheel(WM_MOUSEWHEEL, 90, 0) && scroll_is(64.0f) && wheel(WM_MOUSEWHEEL, 30, MK_SHIFT) &&
		scroll_is(52.0f) && wheel(WM_MOUSEWHEEL, 30, 0) && scroll_is(52.0f));
	report_bytes("Shift scrolls local history without contributing to app wheel reports", "");
	REQUIRE(wheel(WM_MOUSEWHEEL, 90, 0) && scroll_is(52.0f));
	report_bytes("app report does not jump back to the live bottom", "\x1b[<64;3;1M");

done:
	if (context) xuiDestroy(context);
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	WCHAR name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-Terminal-Wheel-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 1;
	}
	const xge_desc_t desc = {.sTitle = "Terminal Win32 application mouse wheel", .iWidth = 360, .iHeight = 188,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("Terminal Win32 mouse wheel: %d checks, %d guard failures, %d report mismatches; frame=%d status=%d\n",
		checks, guards, failures, ran, status);
	return status != XGE_OK || !ran || guards ? 1 : failures ? 2 : 0;
}
