#include "xge.h"
#include "xui.h"
#include "xui_test_proxy.h"

#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

enum { WIDTH = 100, NARROW = 60, HEIGHT = 68, CELL_W = 8, CELL_H = 16, INSET = 2 };
enum { HOST_X = 260, HOST_Y = 120 };

static HWND window;
static xui_context context;
static xui_widget terminal;
static xui_test_proxy_state_t proxy;
static int ran, failures, regressions, checks;

#define CHECK(expr) do { ++checks; if (!(expr)) { \
	fprintf(stderr, "line %d: %s\n", __LINE__, #expr); ++failures; } } while (0)
#define REQUIRE(expr) do { int before = failures; CHECK(expr); if (failures != before) goto done; } while (0)
#define OK(expr) ((expr) == XUI_OK)

static int pump(void)
{
	RECT client;
	return GetClientRect(window, &client) &&
		OK(xuiProxyXgePumpInputRect(context, (xui_rect_t){0, 0, (float)client.right, (float)client.bottom})) &&
		OK(xuiDispatchPendingEvents(context));
}

static int fit_client(int width)
{
	RECT outer, client;
	if (!GetWindowRect(window, &outer) || !GetClientRect(window, &client) ||
		!SetWindowPos(window, NULL, 0, 0, outer.right - outer.left + HOST_X + width - client.right,
			outer.bottom - outer.top + HOST_Y + HEIGHT - client.bottom, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) ||
		!GetClientRect(window, &client)) return 0;
	if (client.right != HOST_X + width || client.bottom != HOST_Y + HEIGHT) {
		printf("native client dimensions: expected %dx%d, got %ldx%ld\n", HOST_X + width, HOST_Y + HEIGHT,
			client.right, client.bottom);
		return 0;
	}
	return OK(xuiSetViewportSize(context, (int)client.right, (int)client.bottom)) &&
		OK(xuiWidgetSetRect(terminal, (xui_rect_t){0, 0, (float)(client.right - HOST_X), (float)(client.bottom - HOST_Y)})) &&
		OK(xuiLayout(context)) && pump();
}

static int mouse(UINT message, int column, int row)
{
	xui_rect_t world = xuiWidgetGetWorldRect(terminal);
	xui_rect_t content = xuiWidgetGetContentRect(terminal);
	int x = (int)(world.fX + content.fX) + INSET + CELL_W / 2 + column * CELL_W;
	int y = (int)(world.fY + content.fY) + INSET + CELL_H / 2 + row * CELL_H;
	SendMessageW(window, message, message == WM_LBUTTONUP ? 0 : MK_LBUTTON, MAKELPARAM(x, y));
	return pump();
}

static int copy_key(void)
{
	BYTE saved[256], state[256];
	int ok;
	if (!GetKeyboardState(saved)) return 0;
	memcpy(state, saved, sizeof(state));
	state[VK_CONTROL] = state[VK_LCONTROL] = state[VK_SHIFT] = state[VK_LSHIFT] = 0x80;
	if (!SetKeyboardState(state)) return 0;
	SendMessageW(window, WM_KEYDOWN, 'C', 0x002e0001);
	ok = pump();
	SendMessageW(window, WM_KEYUP, 'C', 0xc02e0001);
	ok = pump() && ok;
	return SetKeyboardState(saved) && ok;
}

static int selection(const char* expected)
{
	char buf[128] = {0};
	int size = xuiTerminalGetSelectionText(terminal, buf, sizeof(buf));
	if (size == (int)strlen(expected) && strcmp(buf, expected) == 0) return 1;
	printf("selection: expected '%s', got '%s' (%d bytes)\n", expected, buf, size);
	return 0;
}

static int load_text(void)
{
	return OK(xuiTerminalClear(terminal)) && OK(xuiTerminalWriteText(terminal, "ABCDEFGHIJKL\r\nsecond")) &&
		OK(xuiTerminalFlush(terminal));
}

static int all_selected(void)
{
	char serialized[128] = {0};
	int size = xuiTerminalSerializeText(terminal, serialized, sizeof(serialized));
	return size > 0 && size < (int)sizeof(serialized) && strstr(serialized, "second") && selection(serialized);
}

static int frame(void* user)
{
	(void)user;
	xui_widget root = NULL;
	const xui_context_desc_t ctx = {.iSize = sizeof(ctx), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_terminal_desc_t term = {.iSize = sizeof(term), .iColumns = 12, .iRows = 4,
		.iScrollbackLimit = 8, .fCellWidth = CELL_W, .fCellHeight = CELL_H, .fPadding = INSET};
	const char* copied;
	int selection_size;
	int capture, anchor;

	ran = 1;
	window = (HWND)xgePlatformNativeHandle();
	REQUIRE(window && IsWindow(window));
	SetFocus(window);
	REQUIRE(GetFocus() == window);
	xuiTestProxyInit(&proxy);
	REQUIRE(OK(xuiCreateEx(&ctx, &context)) && OK(xuiSetProxy(context, &proxy.tProxy)) &&
		OK(xuiWidgetCreate(context, &root)) && OK(xuiSetRootWidget(context, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) && OK(xuiTerminalCreate(context, &terminal, &term)) &&
		OK(xuiWidgetAddChild(root, terminal)));
	REQUIRE(fit_client(WIDTH));
	REQUIRE(xuiTerminalGetColumns(terminal) == 12 && xuiTerminalGetRows(terminal) == 4 && load_text());

	REQUIRE(mouse(WM_LBUTTONDOWN, 0, 1) && GetCapture() == window && xuiGetPointerCapture(context) == terminal);
	REQUIRE(mouse(WM_MOUSEMOVE, 6, 1) && mouse(WM_LBUTTONUP, 6, 1) &&
		GetCapture() == NULL && xuiGetPointerCapture(context) == NULL && selection("second"));
	REQUIRE(copy_key() && strcmp(xuiTestProxyGetClipboardText(&proxy), "second") == 0);
	REQUIRE(fit_client(WIDTH + 1) && xuiTerminalGetColumns(terminal) == 12 && selection("second"));
	REQUIRE(fit_client(NARROW) && xuiTerminalGetColumns(terminal) == 7 && xuiTerminalGetRows(terminal) == 4);
	REQUIRE(copy_key());
	copied = xuiTestProxyGetClipboardText(&proxy);
	selection_size = xuiTerminalGetSelectionText(terminal, NULL, 0);
	if (selection_size != 0 || strcmp(copied, "second") != 0) {
		printf("completed selection after native resize: copied '%s' instead of retaining 'second' on the clipboard (%d bytes selected)\n",
			copied, selection_size);
		++regressions;
	} else puts("completed selection after native resize: empty; clipboard remains 'second'");

	REQUIRE(fit_client(WIDTH) && load_text() && mouse(WM_LBUTTONDOWN, 0, 1) &&
		mouse(WM_MOUSEMOVE, 6, 1) && GetCapture() == window && xuiGetPointerCapture(context) == terminal && selection("second"));
	REQUIRE(fit_client(WIDTH + 1) && xuiTerminalGetColumns(terminal) == 12 &&
		GetCapture() == window && xuiGetPointerCapture(context) == terminal && selection("second"));
	REQUIRE(fit_client(NARROW) && xuiTerminalGetColumns(terminal) == 7);
	capture = xuiGetPointerCapture(context) != NULL;
	REQUIRE(mouse(WM_LBUTTONUP, 6, 1) && GetCapture() == NULL && xuiGetPointerCapture(context) == NULL);
	selection_size = xuiTerminalGetSelectionText(terminal, NULL, 0);
	if (capture || selection_size != 0) {
		printf("active selection after native resize: XUI capture retained=%d; old mouse-up left %d bytes selected\n",
			capture, selection_size);
		++regressions;
	} else puts("active selection after native resize: XUI capture released; old mouse-up did not create a selection");
	REQUIRE(mouse(WM_LBUTTONDOWN, 0, 2) && mouse(WM_MOUSEMOVE, 6, 2) && mouse(WM_LBUTTONUP, 6, 2) && selection("second"));
	REQUIRE(OK(xuiTestProxySetClipboardText(&proxy, "fresh copy sentinel")) && copy_key() &&
		strcmp(xuiTestProxyGetClipboardText(&proxy), "second") == 0);

	REQUIRE(OK(xuiTerminalResize(terminal, 7, 4)) && selection("second"));
	REQUIRE(!OK(xuiTerminalResize(terminal, 0, 4)) && selection("second"));
	REQUIRE(OK(xuiTerminalResize(terminal, 12, 4)) && xuiTerminalGetColumns(terminal) == 12 &&
		OK(xuiTerminalGetSelectionRange(terminal, &anchor, NULL, NULL, NULL)));
	if (anchor != -1 || !selection("")) {
		puts("explicit column resize: stale selection retained");
		++regressions;
	} else puts("explicit column resize: stale selection cleared");
	REQUIRE(OK(xuiTerminalSelectAll(terminal)) && all_selected() &&
		fit_client(WIDTH) && fit_client(NARROW) && all_selected());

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
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-Terminal-Resize-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 1;
	}
	const xge_desc_t desc = {.sTitle = "Terminal Win32 selection resize", .iWidth = HOST_X + WIDTH, .iHeight = HOST_Y + HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN | XGE_INIT_RESIZABLE, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("Terminal Win32 selection resize: %d checks, %d setup/guard failures, %d regressions; frame=%d status=%d\n",
		checks, failures, regressions, ran, status);
	if (status != XGE_OK || !ran || failures != 0) return 1;
	return regressions == 0 ? 0 : regressions == 3 ? 2 : 3;
}
