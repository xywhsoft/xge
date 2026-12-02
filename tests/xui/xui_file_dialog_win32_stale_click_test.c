#include "xge.h"
#include "xui_test_proxy.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define FIXTURE "file_dialog_stale_click_fixture"
#define CHILD FIXTURE "\\child"
#define INSIDE CHILD "\\inside.txt"
#define REMOVED FIXTURE "\\removed.txt"
#define REPLACEMENT FIXTURE "\\replacement.txt"

enum { WIDTH = 900, HEIGHT = 620 };

typedef struct {
	HWND window;
	xui_context context;
} fixture_t;

typedef struct {
	int count, code;
	char path[MAX_PATH];
} result_t;

static int checks, failures, setup_failure, ran;

#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr) (++checks, (expr) ? 1 : (++failures, fprintf(stderr, "FileDialog stale click line %d: %s\n", __LINE__, #expr), 0))
#define REQUIRE(expr) do { if (!CHECK(expr)) { setup_failure = 1; goto cleanup; } } while (0)

static void on_result(xui_file_dialog dialog, int code, const char* path, void* user)
{
	result_t* log = user;
	++log->count;
	log->code = code;
	snprintf(log->path, sizeof(log->path), "%s", path);
	CHECK(!xuiFileDialogIsOpen(dialog) && xuiFileDialogGetResult(dialog) == code);
}

static int touch(const char* path)
{
	HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
	return file != INVALID_HANDLE_VALUE && CloseHandle(file);
}

static int pump(fixture_t* f)
{
	int status = xuiProxyXgePumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT});
	if (status == XUI_OK) status = xuiDispatchPendingEvents(f->context);
	if (status != XUI_OK) fprintf(stderr, "input pump: %d\n", status);
	return status == XUI_OK;
}

static int tap(fixture_t* f, UINT vk, unsigned scan)
{
	LPARAM key = (LPARAM)((scan << 16) | 1u);
	SendMessageW(f->window, WM_KEYDOWN, vk, key);
	SendMessageW(f->window, WM_KEYUP, vk, key | (LPARAM)0xc0000000u);
	return pump(f);
}

static int edit_address(fixture_t* f)
{
	BYTE saved[256], state[256];
	if (!GetKeyboardState(saved)) return 0;
	memcpy(state, saved, sizeof(state));
	state[VK_MENU] = state[VK_LMENU] = 0x80;
	if (!SetKeyboardState(state)) return 0;
	SendMessageW(f->window, WM_SYSKEYDOWN, VK_MENU, 0x20380001u);
	SendMessageW(f->window, WM_SYSKEYDOWN, 'D', 0x20200001u);
	SendMessageW(f->window, WM_SYSKEYUP, 'D', 0xe0200001u);
	SendMessageW(f->window, WM_SYSKEYUP, VK_MENU, 0xe0380001u);
	return SetKeyboardState(saved) && pump(f);
}

static int mouse(fixture_t* f, POINT at, UINT message, WPARAM buttons)
{
	RECT client;
	if (!GetClientRect(f->window, &client)) return 0;
	LPARAM pos = MAKELPARAM(MulDiv(at.x, client.right, WIDTH), MulDiv(at.y, client.bottom, HEIGHT));
	SendMessageW(f->window, message, buttons, pos);
	return pump(f);
}

static int press(fixture_t* f, POINT at)
{
	return mouse(f, at, WM_MOUSEMOVE, 0) && mouse(f, at, WM_LBUTTONDOWN, MK_LBUTTON);
}

static int click(fixture_t* f, POINT at)
{
	/* The XGE window accepts down/up; XUI recognizes the double-click from these pairs. */
	return press(f, at) && mouse(f, at, WM_LBUTTONUP, 0);
}

static int find_row(fixture_t* f, xui_file_dialog dialog, const char* name, POINT* at)
{
	xui_widget list = xuiFileDialogGetFileListWidget(dialog);
	if (!OK(xuiLayout(f->context))) return -1;
	for (int i = 0; i < xuiFileDialogGetEntryCount(dialog); ++i) {
		if (strcmp(xuiFileDialogGetEntryName(dialog, i), name)) continue;
		xui_rect_t row = xuiListViewGetItemRect(list, i);
		xui_rect_t viewport = xuiWidgetGetWorldRect(xuiListViewGetViewportWidget(list));
		if (row.fW <= 0 || row.fH <= 0) return -1;
		*at = (POINT){(LONG)(viewport.fX + row.fX + row.fW / 2),
			(LONG)(viewport.fY + row.fY + row.fH / 2)};
		for (xui_widget hit = xuiHitTest(f->context, at->x, at->y, 0); hit; hit = xuiWidgetGetParent(hit))
			if (hit == list) return i;
	}
	return -1;
}

static int open_dialog(fixture_t* f, xui_file_dialog* dialog, const char* dir, result_t* log)
{
	const xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = dir,
		.onResult = on_result, .pResultUser = log};
	return OK(xuiOpenFileDialog(f->context, dialog, &desc));
}

static void removed_file(fixture_t* f)
{
	xui_file_dialog dialog = NULL;
	result_t log = {0};
	POINT at, folder;
	int owns_file = 0;
	REQUIRE((owns_file = touch(REMOVED)) && open_dialog(f, &dialog, FIXTURE, &log));
	xui_widget list = xuiFileDialogGetFileListWidget(dialog);
	xui_widget name = xuiFileDialogGetNameInputWidget(dialog);
	int row = find_row(f, dialog, "removed.txt", &at);
	REQUIRE(row >= 0 && find_row(f, dialog, "child", &folder) >= 0 && click(f, at));
	REQUIRE(xuiListViewGetSelected(list) == row && !strcmp(xuiInputGetText(name), "removed.txt"));
	REQUIRE(DeleteFileA(REMOVED));
	owns_file = 0;
	REQUIRE(GetFileAttributesA(REMOVED) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND);
	REQUIRE(click(f, at));
	printf("removed file double-click: open=%d error=%d callbacks=%d\n",
		xuiFileDialogIsOpen(dialog), xuiInputGetError(name), log.count);
	if (!CHECK(xuiFileDialogIsOpen(dialog) && xuiInputGetError(name) && !log.count &&
		xuiFileDialogGetResult(dialog) == XUI_FILE_DIALOG_RESULT_NONE && !*xuiFileDialogGetResultPath(dialog))) goto cleanup;
	CHECK(xuiGetFocusWidget(f->context) == list && xuiListViewGetSelected(list) == row &&
		!strcmp(xuiInputGetText(name), "removed.txt") && !strcmp(xuiFileDialogGetDirectory(dialog), FIXTURE));
	REQUIRE((owns_file = touch(REMOVED)));
	/* Use a different row once to end the previous sequence, then double-click the restored file. */
	REQUIRE(click(f, folder) && click(f, at) && click(f, at));
	CHECK(!xuiFileDialogIsOpen(dialog) && !xuiInputGetError(name) && log.count == 1 &&
		log.code == XUI_FILE_DIALOG_RESULT_OK && !strcmp(log.path, REMOVED));
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
	if (owns_file) DeleteFileA(REMOVED);
}

enum boundary { NAVIGATE, NAVIGATE_HELD, ADDRESS_BLUR, REFRESH, REOPEN };

static void listing_boundary(fixture_t* f, enum boundary boundary)
{
	xui_file_dialog dialog = NULL;
	result_t log = {0};
	POINT before, after;
	const char* owned_file = NULL;
	const char* first_name = boundary == REOPEN ? "inside.txt" : "child";
	const char* next_name = boundary == REFRESH ? "removed.txt" : "inside.txt";
	const char* next_path = boundary == REFRESH ? REMOVED : INSIDE;
	if (boundary == REFRESH) {
		REQUIRE(touch(REPLACEMENT));
		owned_file = REPLACEMENT;
		first_name = "replacement.txt";
	}
	REQUIRE(open_dialog(f, &dialog, boundary == REOPEN ? CHILD : FIXTURE, &log));
	xui_widget list = xuiFileDialogGetFileListWidget(dialog);
	xui_widget name = xuiFileDialogGetNameInputWidget(dialog);
	int row = find_row(f, dialog, first_name, &before);
	REQUIRE(row >= 0 && (boundary == NAVIGATE_HELD ? press(f, before) : click(f, before)));
	REQUIRE(xuiFileDialogIsOpen(dialog) && !log.count && xuiListViewGetSelected(list) == row);
	if (boundary == NAVIGATE || boundary == NAVIGATE_HELD) {
		REQUIRE(tap(f, VK_RETURN, 0x1c));
		REQUIRE(xuiFileDialogIsOpen(dialog) && !log.count && xuiListViewGetSelected(list) == -1 &&
			!strcmp(xuiFileDialogGetDirectory(dialog), CHILD) && !*xuiInputGetText(name));
		if (boundary == NAVIGATE_HELD) REQUIRE(mouse(f, before, WM_LBUTTONUP, 0));
	} else if (boundary == ADDRESS_BLUR) {
		xui_widget address = xuiFileDialogGetPathInputWidget(dialog);
		REQUIRE(edit_address(f) && xuiGetFocusWidget(f->context) == address &&
			xuiWidgetGetVisible(address) && OK(xuiInputSetText(address, CHILD)) && click(f, before));
		printf("click that commits edited address: directory='%s' open=%d callbacks=%d path='%s'\n",
			xuiFileDialogGetDirectory(dialog), xuiFileDialogIsOpen(dialog), log.count, log.path);
		if (!CHECK(!strcmp(xuiFileDialogGetDirectory(dialog), CHILD) && !xuiWidgetGetVisible(address) &&
			xuiFileDialogIsOpen(dialog) && !log.count)) goto cleanup;
	} else if (boundary == REFRESH) {
		/* Change the file occupying the same coordinates without changing the path bar. */
		REQUIRE(MoveFileA(REPLACEMENT, REMOVED));
		owned_file = REMOVED;
		REQUIRE(OK(xuiFileDialogRefresh(dialog)) && xuiListViewGetSelected(list) == -1);
	} else {
		REQUIRE(tap(f, VK_ESCAPE, 0x01));
		REQUIRE(!xuiFileDialogIsOpen(dialog) && log.count == 1 && log.code == XUI_FILE_DIALOG_RESULT_CANCEL);
		REQUIRE(OK(xuiFileDialogSetOpen(dialog, 1)));
		CHECK(xuiFileDialogGetResult(dialog) == XUI_FILE_DIALOG_RESULT_NONE && !*xuiFileDialogGetResultPath(dialog));
		memset(&log, 0, sizeof(log));
	}
	row = find_row(f, dialog, next_name, &after);
	REQUIRE(row >= 0 && before.x == after.x && before.y == after.y && click(f, after));
	printf("first click after %s: open=%d callbacks=%d path='%s'\n",
		boundary == NAVIGATE ? "keyboard navigation" : boundary == NAVIGATE_HELD ? "navigation with mouse held" :
		boundary == ADDRESS_BLUR ? "address commit" : boundary == REFRESH ? "refresh" : "reopen",
		xuiFileDialogIsOpen(dialog), log.count, log.path);
	if (!CHECK(xuiFileDialogIsOpen(dialog) && !log.count && xuiFileDialogGetResult(dialog) == XUI_FILE_DIALOG_RESULT_NONE)) goto cleanup;
	CHECK(xuiListViewGetSelected(list) == row && xuiGetFocusWidget(f->context) == list &&
		!strcmp(xuiInputGetText(name), next_name));
	REQUIRE(click(f, after));
	CHECK(!xuiFileDialogIsOpen(dialog) && log.count == 1 && log.code == XUI_FILE_DIALOG_RESULT_OK &&
		!strcmp(log.path, next_path));
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
	if (owned_file) DeleteFileA(owned_file);
}

static int frame(void* user)
{
	(void)user;
	xui_test_proxy_state_t proxy;
	xui_widget root;
	const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	fixture_t f = {.window = (HWND)xgePlatformNativeHandle()};
	xui_interaction_policy_t policy;
	ran = 1;
	REQUIRE(f.window && IsWindow(f.window));
	xuiTestProxyInit(&proxy);
	REQUIRE(OK(xuiCreateEx(&desc, &f.context)) && OK(xuiSetProxy(f.context, &proxy.tProxy)) &&
		OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(f.context, &root)) &&
		OK(xuiSetRootWidget(f.context, root)));
	xuiInteractionPolicyDefault(&policy);
	policy.fDoubleClickSeconds = 3.0f;
	REQUIRE(OK(xuiSetInteractionPolicy(f.context, &policy)));
	removed_file(&f);
	listing_boundary(&f, NAVIGATE);
	listing_boundary(&f, NAVIGATE_HELD);
	listing_boundary(&f, ADDRESS_BLUR);
	listing_boundary(&f, REFRESH);
	listing_boundary(&f, REOPEN);
	CHECK(xgeInputEventPendingCount() == 0);
cleanup:
	if (f.context) xuiDestroy(f.context);
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	wchar_t name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId()), desktop = NULL;
	int owns_fixture = 0, owns_child = 0, owns_file = 0, status = 1;
	const xge_desc_t desc = {.sTitle = "FileDialog Win32 stale click audit", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	REQUIRE((owns_fixture = !!CreateDirectoryA(FIXTURE, NULL)));
	REQUIRE((owns_child = !!CreateDirectoryA(CHILD, NULL)));
	REQUIRE((owns_file = touch(INSIDE)));
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-FileDialog-StaleClick-%lu", GetCurrentProcessId());
	desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	REQUIRE(desktop && SetThreadDesktop(desktop));
	status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
cleanup:
	if (desktop) {
		SetThreadDesktop(original);
		CloseDesktop(desktop);
	}
	if (owns_file) DeleteFileA(INSIDE);
	if (owns_child) RemoveDirectoryA(CHILD);
	if (owns_fixture) RemoveDirectoryA(FIXTURE);
	printf("FileDialog Win32 stale click: %d checks, %d failures; frame=%d status=%d\n", checks, failures, ran, status);
	return setup_failure || status != XGE_OK || !ran ? 1 : failures ? 2 : 0;
}
