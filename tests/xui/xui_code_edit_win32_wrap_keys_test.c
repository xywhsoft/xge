#include "xge.h"
#include "xui.h"
#include "xui_test_proxy.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

enum { WIDTH = 320, HEIGHT = 180, SHORT_ROW_START = 11, SHORT_ROW_END = 14 };

typedef struct fixture_t {
	HWND window;
	xui_context context;
	xui_widget editor;
	xui_code_document document;
	xui_code_selection_model selection;
} fixture_t;

typedef struct provider_t {
	enum { HANDLE_COMMAND, CHANGE_MODE, DESTROY_EDITOR } action;
	int command;
	int calls;
	int status;
} provider_t;

static const char text[] = "abcdefghij-ab-ABCDEFGHIJ\nxy\n0123456789\nlast";
static int failures, setup_failures, cases;

#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr) do { if (!(expr)) { ++failures; \
	fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); } } while (0)
#define REQUIRE(expr) do { if (!(expr)) { ++setup_failures; \
	fprintf(stderr, "SETUP line %d: %s\n", __LINE__, #expr); goto cleanup; } } while (0)

static int pump(const fixture_t* f)
{
	return OK(xuiProxyXgePumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(f->context));
}

static int key(const fixture_t* f, UINT vk, unsigned modifiers)
{
	BYTE saved[256], keys[256] = {0};
	UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
	if (!scan || !GetKeyboardState(saved)) return 0;
	/* Sent key messages do not update the window thread's modifier state. */
	keys[VK_SHIFT] = keys[VK_LSHIFT] = (modifiers & XUI_MOD_SHIFT) ? 0x80 : 0;
	keys[VK_CONTROL] = keys[VK_LCONTROL] = (modifiers & XUI_MOD_CTRL) ? 0x80 : 0;
	if (!SetKeyboardState(keys)) return 0;
	SendMessageW(f->window, WM_KEYDOWN, vk, (LPARAM)(0x01000001u | (scan << 16)));
	int ok = pump(f);
	SendMessageW(f->window, WM_KEYUP, vk, (LPARAM)(0xc1000001u | (scan << 16)));
	ok = pump(f) && ok;
	return SetKeyboardState(saved) && ok;
}

static int place(const fixture_t* f, int offset)
{
	return OK(xuiEditSetSelection(f->editor, offset, offset));
}

static void expect(const fixture_t* f, const char* label, int anchor, int caret)
{
	xui_code_selection_t state = {0};
	CHECK(OK(xuiCodeSelectionGetState(f->selection, &state)));
	++cases;
	printf("%s: anchor=%d caret=%d (expected %d,%d)\n", label,
		state.iAnchorOffset, state.iCaretOffset, anchor, caret);
	CHECK(state.iAnchorOffset == anchor && state.iCaretOffset == caret);
}

static void expect_short_row_edge(const fixture_t* f, float glyph_width, int end)
{
	xui_rect_t start = {0}, next = {0};
	CHECK(OK(xuiCodeEditGetOffsetRect(f->editor, SHORT_ROW_START, &start)));
	CHECK(OK(xuiCodeEditGetOffsetRect(f->editor, SHORT_ROW_END, &next)));
	xui_rect_t caret = xuiEditGetCaretRect(f->editor);
	xui_rect_t world = xuiWidgetGetWorldRect(f->editor);
	caret.fX += world.fX;
	caret.fY += world.fY;
	int expected_x = (int)(start.fX + (end ? 3 * glyph_width : 0));
	printf("wrap affinity: caret=(%d,%d) expected=(%d,%d); next row y=%d\n",
		caret.fX, caret.fY, expected_x, start.fY, next.fY);
	CHECK(caret.fX == expected_x && caret.fY == start.fY &&
		caret.fY < next.fY);
}

static int command_provider(xui_widget editor, int command, const void* data, int* handled, void* user)
{
	provider_t* p = user;
	(void)data;
	if (command != p->command) return XUI_ERROR_UNSUPPORTED;
	++p->calls;
	if (p->action == HANDLE_COMMAND) {
		*handled = 1;
		return XUI_OK;
	}
	if (p->action == DESTROY_EDITOR) {
		p->status = xuiWidgetDestroyChecked(editor);
	} else {
		p->status = xuiCodeEditSetWordWrap(editor, 0);
		if (OK(p->status)) p->status = xuiEditSetSelection(editor, 1, 1);
		if (OK(p->status)) {
			p->status = xuiCodeProviderSetCommand(xuiCodeEditGetProviders(editor), NULL, NULL);
		}
	}
	return OK(p->status) ? XUI_ERROR_UNSUPPORTED : p->status;
}

static int frame(void* user)
{
	(void)user;
	fixture_t f = {.window = (HWND)xgePlatformNativeHandle()};
	xui_widget root = NULL;
	xui_font font = NULL;
	xui_test_proxy_state_t proxy;
	xui_rect_t first, second, third, before_third, first_col;
	xui_code_fold_range_t fold = {.iSize = sizeof(fold), .iStartLine = 0, .iEndLine = 1,
		.iFlags = XUI_CODE_FOLD_COLLAPSED};
	provider_t provider = {.action = HANDLE_COMMAND, .command = XUI_CODE_COMMAND_MOVE_DOWN};
	xui_code_provider_set providers;
	bool handled;
	float scroll = 0.0f;
	float glyph_width;
	xui_code_edit_desc_t desc = {.iSize = sizeof(desc), .sText = text, .bWordWrap = 1};
	REQUIRE(f.window && IsWindow(f.window));
	ShowWindow(f.window, SW_HIDE);
	xuiTestProxyInit(&proxy);
	REQUIRE(OK(xuiCreate(&f.context)) && OK(xuiSetProxy(f.context, &proxy.tProxy)) &&
		OK(proxy.tProxy.fontLoadFile(&proxy.tProxy, &font, "test.ttf", 16.0f, 0)));
	desc.pFont = font;
	REQUIRE(OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) &&
		OK(xuiWidgetCreate(f.context, &root)) && OK(xuiSetRootWidget(f.context, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) &&
		OK(xuiCodeEditCreate(f.context, &f.editor, &desc)) &&
		OK(xuiWidgetAddChild(root, f.editor)) &&
		OK(xuiWidgetSetRect(f.editor, (xui_rect_t){24, 20, 136, 52})) &&
		OK(xuiWidgetSetPadding(f.editor, (xui_thickness_t){7, 3, 9, 3})) &&
		OK(xuiLayout(f.context)) && OK(xuiSetFocusWidget(f.context, f.editor)) &&
		xuiGetFocusWidget(f.context) == f.editor);
	f.document = xuiCodeEditGetDocument(f.editor);
	f.selection = xuiCodeEditGetSelection(f.editor);
	REQUIRE(f.document && f.selection && place(&f, 6));
	REQUIRE(OK(xuiCodeEditGetOffsetRect(f.editor, 0, &first)) &&
		OK(xuiCodeEditGetOffsetRect(f.editor, 1, &first_col)) &&
		OK(xuiCodeEditGetOffsetRect(f.editor, SHORT_ROW_START, &second)) &&
		OK(xuiCodeEditGetOffsetRect(f.editor, SHORT_ROW_END - 1, &before_third)) &&
		OK(xuiCodeEditGetOffsetRect(f.editor, SHORT_ROW_END, &third)) &&
		first.fY + first.fH == second.fY && second.fY == before_third.fY &&
		second.fY + second.fH == third.fY && first.fX == second.fX &&
		second.fX == third.fX && first_col.fX > first.fX);
	glyph_width = first_col.fX - first.fX;

	REQUIRE(key(&f, VK_DOWN, 0));
	expect(&f, "Down clamps on short continuation", 14, 14);
	expect_short_row_edge(&f, glyph_width, 1);
	REQUIRE(key(&f, VK_DOWN, 0));
	expect(&f, "Down restores visual column", 20, 20);
	CHECK(OK(xuiCodeEditGetScroll(f.editor, NULL, &scroll)) && scroll > 0.0f);
	REQUIRE(key(&f, VK_DOWN, 0));
	expect(&f, "Down clamps on short logical line", 27, 27);
	REQUIRE(key(&f, VK_DOWN, 0));
	expect(&f, "Down restores column on next logical line", 34, 34);

	REQUIRE(place(&f, 20) && key(&f, VK_UP, XUI_MOD_SHIFT));
	expect(&f, "Shift+Up extends to short continuation", 20, 14);
	expect_short_row_edge(&f, glyph_width, 1);
	REQUIRE(key(&f, VK_UP, XUI_MOD_SHIFT));
	expect(&f, "Shift+Up retains anchor and visual column", 20, 6);
	REQUIRE(key(&f, VK_DOWN, XUI_MOD_SHIFT));
	expect(&f, "Shift+Down shrinks selection", 20, 14);
	REQUIRE(place(&f, 6) && key(&f, VK_DOWN, 0) &&
		key(&f, VK_RIGHT, 0) && key(&f, VK_UP, 0));
	expect(&f, "horizontal key resets preferred column", 12, 12);

	REQUIRE(place(&f, 12) && key(&f, VK_HOME, 0));
	expect(&f, "Home stays on the continuation", SHORT_ROW_START, SHORT_ROW_START);
	expect_short_row_edge(&f, glyph_width, 0);
	REQUIRE(place(&f, 12) && key(&f, VK_END, 0));
	expect(&f, "End stays on the continuation", SHORT_ROW_END, SHORT_ROW_END);
	expect_short_row_edge(&f, glyph_width, 1);
	REQUIRE(key(&f, VK_END, 0));
	expect(&f, "repeated End stays at the same soft break", SHORT_ROW_END, SHORT_ROW_END);
	expect_short_row_edge(&f, glyph_width, 1);
	REQUIRE(key(&f, VK_HOME, 0));
	expect(&f, "Home from the trailing side uses the same row", SHORT_ROW_START, SHORT_ROW_START);
	expect_short_row_edge(&f, glyph_width, 0);
	REQUIRE(place(&f, SHORT_ROW_END) && key(&f, VK_HOME, 0));
	expect(&f, "Home from the leading side stays on the next row", SHORT_ROW_END, SHORT_ROW_END);
	REQUIRE(key(&f, VK_END, 0));
	expect(&f, "End on the last continuation reaches the hard break", 24, 24);

	REQUIRE(place(&f, 12) && key(&f, VK_END, XUI_MOD_SHIFT));
	expect(&f, "Shift+End selects to the visual edge", 12, SHORT_ROW_END);
	expect_short_row_edge(&f, glyph_width, 1);
	REQUIRE(key(&f, VK_HOME, XUI_MOD_SHIFT));
	expect(&f, "Shift+Home reverses across the same anchor", 12, SHORT_ROW_START);
	expect_short_row_edge(&f, glyph_width, 0);

	REQUIRE(place(&f, 6) && key(&f, VK_DOWN, 0) && key(&f, VK_END, 0) && key(&f, VK_DOWN, 0));
	expect(&f, "End replaces the sticky column even at the same byte", 17, 17);
	REQUIRE(place(&f, 6) && key(&f, VK_DOWN, 0) && key(&f, VK_HOME, 0) && key(&f, VK_DOWN, 0));
	expect(&f, "Home resets vertical navigation to column zero", SHORT_ROW_END, SHORT_ROW_END);

	REQUIRE(place(&f, 12) && key(&f, VK_END, XUI_MOD_CTRL));
	expect(&f, "Ctrl+End still goes to document end", sizeof(text) - 1, sizeof(text) - 1);
	REQUIRE(place(&f, 12) && key(&f, VK_HOME, XUI_MOD_CTRL | XUI_MOD_SHIFT));
	expect(&f, "Ctrl+Shift+Home still extends to document start", 12, 0);
	REQUIRE(key(&f, VK_END, XUI_MOD_CTRL | XUI_MOD_SHIFT));
	expect(&f, "Ctrl+Shift+End still extends to document end", 12, sizeof(text) - 1);
	REQUIRE(key(&f, VK_HOME, XUI_MOD_CTRL));
	expect(&f, "Ctrl+Home still goes to document start", 0, 0);

	REQUIRE(OK(xuiCodeFoldStateSetRanges(xuiCodeEditGetFoldState(f.editor), &fold, 1)) &&
		place(&f, 20) && key(&f, VK_DOWN, 0));
	expect(&f, "Down skips collapsed logical line", 34, 34);
	REQUIRE(key(&f, VK_UP, 0));
	expect(&f, "Up to folded header lands on its last continuation", 20, 20);
	REQUIRE(OK(xuiCodeFoldStateSetRanges(xuiCodeEditGetFoldState(f.editor), NULL, 0)));

	providers = xuiCodeEditGetProviders(f.editor);
	REQUIRE(providers && OK(xuiCodeProviderSetCommand(providers, command_provider, &provider)) &&
		place(&f, 6) && key(&f, VK_DOWN, 0));
	expect(&f, "handled provider overrides visual movement", 6, 6);
	CHECK(provider.calls == 1);
	provider.action = CHANGE_MODE;
	REQUIRE(key(&f, VK_DOWN, 0));
	expect(&f, "provider disables wrap and changes caret before fallback", 26, 26);
	CHECK(provider.calls == 2 && OK(provider.status) && !xuiCodeEditGetWordWrap(f.editor));
	REQUIRE(OK(xuiCodeEditSetWordWrap(f.editor, 1)) && place(&f, 6) && key(&f, VK_DOWN, 0));
	expect(&f, "removed provider leaves wrapped builtin active", 14, 14);
	CHECK(provider.calls == 2);
	provider = (provider_t){.action = HANDLE_COMMAND, .command = XUI_CODE_COMMAND_MOVE_LINE_END};
	REQUIRE(OK(xuiCodeProviderSetCommand(providers, command_provider, &provider)) &&
		place(&f, 12) && key(&f, VK_END, 0));
	expect(&f, "handled provider overrides visual End", 12, 12);
	CHECK(provider.calls == 1);
	REQUIRE(OK(xuiCodeProviderSetCommand(providers, NULL, NULL)));

	REQUIRE(OK(xuiCodeEditSetWordWrap(f.editor, 0)) && OK(xuiLayout(f.context)) &&
		place(&f, 6) && key(&f, VK_DOWN, 0));
	expect(&f, "wrap disabled keeps logical navigation", 27, 27);
	REQUIRE(key(&f, VK_UP, 0));
	expect(&f, "wrap disabled restores logical column", 6, 6);
	REQUIRE(place(&f, 12) && key(&f, VK_HOME, 0));
	expect(&f, "wrap disabled Home still goes to logical start", 0, 0);
	REQUIRE(place(&f, 12) && key(&f, VK_END, XUI_MOD_SHIFT));
	expect(&f, "wrap disabled Shift+End still extends to logical end", 12, 24);
	CHECK(strcmp(xuiCodeEditGetText(f.editor), text) == 0);

	provider = (provider_t){.action = DESTROY_EDITOR, .command = XUI_CODE_COMMAND_MOVE_DOWN};
	REQUIRE(OK(xuiCodeEditSetWordWrap(f.editor, 1)) &&
		OK(xuiCodeProviderSetCommand(providers, command_provider, &provider)));
	int status = xuiCodeEditExecuteCommand(f.editor, XUI_CODE_COMMAND_MOVE_DOWN, &handled);
	printf("provider retires editor: command status=%d destroy status=%d handled=%d\n",
		status, provider.status, handled);
	CHECK(status == XUI_ERROR_INVALID_STATE && !handled && provider.calls == 1 &&
		OK(provider.status) && xuiWidgetGetChildCount(root) == 0);

cleanup:
	if (f.context && !OK(xuiDestroyChecked(f.context))) ++setup_failures;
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
		.iRunMode = XGE_RUN_GAME_LOOP, .sTitle = "CodeEdit wrap keys test"};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	printf("CodeEdit Win32 wrap keys: cases=%d failures=%d setup_failures=%d status=%d\n",
		cases, failures, setup_failures, status);
	return status != XGE_OK || setup_failures || cases != 32 ? 2 : failures != 0;
}

int main(void)
{
	char name[64];
	snprintf(name, sizeof(name), "XUI-CodeEdit-WrapKeys-%lu", GetCurrentProcessId());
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
	if (!CloseDesktop(desktop) && GetLastError() != ERROR_BUSY) return 2;
	return (int)status;
}
