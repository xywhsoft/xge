#include "xge.h"
#include "xui.h"
#include "xui_test_proxy.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>

enum { WIDTH = 320, HEIGHT = 180 };

static int cases, failures, setup_failures;

#define OK(expr) ((expr) == XUI_OK)
#define REQUIRE(expr) do { if (!(expr)) { ++setup_failures; \
	fprintf(stderr, "SETUP line %d: %s\n", __LINE__, #expr); goto cleanup; } } while (0)

static int send_find_key(xui_context context, HWND window, int backward)
{
	BYTE saved[256], keys[256] = {0};
	if (!GetKeyboardState(saved)) return 0;
	/* Sent messages do not update the receiving thread's modifier state. */
	keys[VK_SHIFT] = keys[VK_LSHIFT] = backward ? 0x80 : 0;
	if (!SetKeyboardState(keys)) return 0;
	SendMessageW(window, WM_KEYDOWN, VK_F3, 0x003d0001L);
	int ok = OK(xuiProxyXgePumpInputRect(context, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(context));
	SendMessageW(window, WM_KEYUP, VK_F3, 0xc03d0001L);
	ok = OK(xuiProxyXgePumpInputRect(context, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(context)) && ok;
	return SetKeyboardState(saved) && ok;
}

static int check_find_key(xui_context context, HWND window, xui_widget editor,
	const char* name, int caret, int backward, int start, int end)
{
	xui_code_document document = xuiCodeEditGetDocument(editor);
	xui_code_selection_model selection = xuiCodeEditGetSelection(editor);
	xui_code_selection_t state = {0};
	if (!OK(xuiCodeSelectionSetRange(selection, document, caret, caret)) ||
		!send_find_key(context, window, backward) ||
		!OK(xuiCodeSelectionGetState(selection, &state))) return 0;
	++cases;
	int matches = state.iAnchorOffset == start && state.iCaretOffset == end;
	printf("%s%s: [%d,%d), expected [%d,%d) %s\n", name, backward ? " Shift+F3" : " F3",
		state.iAnchorOffset, state.iCaretOffset, start, end, matches ? "PASS" : "FAIL");
	failures += !matches;
	return 1;
}

static int frame(void* user)
{
	(void)user;
	HWND window = (HWND)xgePlatformNativeHandle();
	xui_context context = NULL;
	xui_widget editor = NULL;
	xui_font font = NULL;
	xui_test_proxy_state_t proxy;
	xui_code_edit_desc_t desc = {.iSize = sizeof(desc), .sText = "xx needle yy"};
	xui_find_options_t options = {.iSize = sizeof(options), .sPattern = "needle",
		.iFlags = XUI_FIND_WRAP};
	int count;

	REQUIRE(window && IsWindow(window));
	ShowWindow(window, SW_HIDE);
	xuiTestProxyInit(&proxy);
	REQUIRE(OK(xuiCreate(&context)) && OK(xuiSetProxy(context, &proxy.tProxy)) &&
		OK(proxy.tProxy.fontLoadFile(&proxy.tProxy, &font, "test.ttf", 16.0f, 0)));
	desc.pFont = font;
	REQUIRE(OK(xuiSetViewportSize(context, WIDTH, HEIGHT)) &&
		OK(xuiCodeEditCreate(context, &editor, &desc)) && OK(xuiSetRootWidget(context, editor)) &&
		OK(xuiWidgetSetRect(editor, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiLayout(context)) && OK(xuiSetFocusWidget(context, editor)) &&
		xuiGetFocusWidget(context) == editor);
	REQUIRE(OK(xuiCodeEditFindAll(editor, &options, &count)) && count == 1);
	REQUIRE(check_find_key(context, window, editor, "only match, caret before", 0, 0, 3, 9));
	REQUIRE(check_find_key(context, window, editor, "only match, caret after", 12, 1, 3, 9));
	REQUIRE(check_find_key(context, window, editor, "only match, caret inside", 5, 0, 3, 9));
	REQUIRE(check_find_key(context, window, editor, "only match, caret inside", 5, 1, 3, 9));

	options.sPattern = "n[e]+dle";
	options.iFlags |= XUI_FIND_REGEX;
	REQUIRE(OK(xuiCodeEditFindAll(editor, &options, &count)) && count == 1);
	REQUIRE(check_find_key(context, window, editor, "only regex match, caret inside", 5, 0, 3, 9));
	REQUIRE(check_find_key(context, window, editor, "only regex match, caret inside", 5, 1, 3, 9));

	options.sPattern = "needle";
	options.iFlags = XUI_FIND_WRAP;
	REQUIRE(OK(xuiCodeEditSetText(editor, "needle xx needle yy needle")) &&
		OK(xuiCodeEditFindAll(editor, &options, &count)) && count == 3);
	REQUIRE(check_find_key(context, window, editor, "middle match, caret inside", 12, 0, 20, 26));
	REQUIRE(check_find_key(context, window, editor, "middle match, caret inside", 12, 1, 0, 6));
	REQUIRE(check_find_key(context, window, editor, "last match, caret inside", 22, 0, 0, 6));
	REQUIRE(check_find_key(context, window, editor, "first match, caret inside", 2, 1, 20, 26));

	options.sPattern = "aa";
	REQUIRE(OK(xuiCodeEditSetText(editor, "aaa")) &&
		OK(xuiCodeEditFindAll(editor, &options, &count)) && count == 1);
	REQUIRE(check_find_key(context, window, editor, "unprojected overlap", 1, 0, 1, 3));

	options.sPattern = "(e\xCC\x81|\xCC\x81x)";
	options.iFlags |= XUI_FIND_REGEX;
	REQUIRE(OK(xuiCodeEditSetText(editor, "e\xCC\x81x")) &&
		OK(xuiCodeEditFindAll(editor, &options, &count)) && count == 1);
	/* The later regex hit starts at byte 1; the editor snaps the drawn selection to byte 0. */
	REQUIRE(check_find_key(context, window, editor, "unprojected combining-mark overlap", 4, 1, 0, 4));

	options.sPattern = "(needle[0-9]+)";
	REQUIRE(OK(xuiCodeEditSetText(editor,
		"needle01\nneedle02\nneedle03\nneedle04\nneedle05\nneedle06\n")) &&
		OK(xuiCodeEditFindAll(editor, &options, &count)) && count == 6);
	REQUIRE(check_find_key(context, window, editor, "dense regex, caret inside last match", 49, 1, 36, 44));
	REQUIRE(check_find_key(context, window, editor, "dense regex, wrap from start", 0, 1, 45, 53));
	REQUIRE(OK(xuiCodeEditSetText(editor,
		"needle01\nneedle02\nneedle03\nneedle04\nneedle05\nremoved!\n")));
	REQUIRE(check_find_key(context, window, editor, "same-length source change, wrap from start", 0, 1, 36, 44));

cleanup:
	if (context && !OK(xuiDestroyChecked(context))) {
		fprintf(stderr, "SETUP: CodeEdit context cleanup failed\n");
		++setup_failures;
	}
	if (font) proxy.tProxy.fontDestroy(&proxy.tProxy, font);
	xgeQuit();
	return XGE_OK;
}

static DWORD WINAPI run_on_desktop(LPVOID desktop)
{
	if (!SetThreadDesktop((HDESK)desktop)) {
		fprintf(stderr, "SETUP: SetThreadDesktop failed (%lu)\n", GetLastError());
		return 2;
	}
	const xge_desc_t desc = {.iWidth = WIDTH, .iHeight = HEIGHT, .iFlags = XGE_INIT_OFFSCREEN,
		.iRunMode = XGE_RUN_GAME_LOOP, .sTitle = "CodeEdit find wrap test"};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	printf("CodeEdit Win32 find wrap: cases=%d failures=%d setup_failures=%d status=%d\n",
		cases, failures, setup_failures, status);
	return status != XGE_OK || setup_failures || cases != 15 ? 2 : failures != 0;
}

int main(void)
{
	char name[64];
	snprintf(name, sizeof(name), "XUI-CodeEdit-FindWrap-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop) {
		fprintf(stderr, "SETUP: CreateDesktop failed (%lu)\n", GetLastError());
		return 2;
	}
	HANDLE thread = CreateThread(NULL, 0, run_on_desktop, desktop, 0, NULL);
	DWORD status = 2;
	if (!thread || WaitForSingleObject(thread, INFINITE) != WAIT_OBJECT_0 ||
		!GetExitCodeThread(thread, &status)) {
		fprintf(stderr, "SETUP: desktop worker failed (%lu)\n", GetLastError());
		status = 2;
	}
	if (thread) CloseHandle(thread);
	if (!CloseDesktop(desktop)) {
		DWORD error = GetLastError();
		/* Windows releases a still-attached desktop when this process exits. */
		if (error != ERROR_BUSY) {
			fprintf(stderr, "SETUP: CloseDesktop failed (%lu)\n", error);
			return 2;
		}
	}
	return (int)status;
}
