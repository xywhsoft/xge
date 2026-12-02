#include "xge.h"
#include "xui_test_proxy.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define FIXTURE "file_dialog_win32_name_fixture"
#define CHILD FIXTURE "\\child"
#define DRAFT FIXTURE "\\draft.txt"
#define TAKEN FIXTURE "\\taken.txt"

enum { WIDTH = 900, HEIGHT = 620, ENTER_SCAN = 0x1c, EXTENDED = 0x100 };

typedef struct fixture_t {
	HWND window;
	xui_context context;
} fixture_t;

typedef struct result_t {
	int count, code;
	char path[MAX_PATH];
} result_t;

static int checks, failures, setup_failure, ran;

#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr) (++checks, (expr) ? 1 : (++failures, fprintf(stderr, "FileDialog Win32 name line %d: %s\n", __LINE__, #expr), 0))
#define REQUIRE(expr) do { if (!CHECK(expr)) { setup_failure = 1; goto cleanup; } } while (0)

static void on_result(xui_file_dialog dialog, int code, const char* path, void* user)
{
	result_t* log = user;
	++log->count;
	log->code = code;
	snprintf(log->path, sizeof(log->path), "%s", path);
	CHECK(!xuiFileDialogIsOpen(dialog) && xuiFileDialogGetResult(dialog) == code);
}

static int tap(fixture_t* f, UINT vk, unsigned scan)
{
	LPARAM key = (LPARAM)((scan << 16) | 1u);
	SendMessageW(f->window, WM_KEYDOWN, vk, key);
	SendMessageW(f->window, WM_KEYUP, vk, key | (LPARAM)0xc0000000u);
	return OK(xuiProxyXgePumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(f->context));
}

static int tab_to(fixture_t* f, xui_widget target)
{
	for (int i = 0; i < 24 && xuiGetFocusWidget(f->context) != target; ++i)
		if (!tap(f, VK_TAB, 0x0f)) return 0;
	return xuiGetFocusWidget(f->context) == target;
}

static int select_folder(fixture_t* f, xui_file_dialog dialog)
{
	xui_widget list = xuiFileDialogGetFileListWidget(dialog);
	if (!tab_to(f, list) || !tap(f, VK_DOWN, EXTENDED | 0x50)) return 0;
	int row = xuiListViewGetSelected(list);
	return row >= 0 && xuiFileDialogEntryIsDir(dialog, row) &&
		!strcmp(xuiFileDialogGetEntryPath(dialog, row), CHILD);
}

static void open_removed_file(fixture_t* f, int from_list)
{
	xui_file_dialog dialog = NULL;
	char directory[MAX_PATH], path[MAX_PATH];
	const char* name = "removed.txt";
	result_t log = {0};
	int owns_file = 0;
	DWORD length = GetFullPathNameA(FIXTURE, MAX_PATH, directory, NULL);
	REQUIRE(length > 0 && length < MAX_PATH);
	int written = snprintf(path, sizeof(path), "%s\\%s", directory, name);
	REQUIRE(written > 0 && (size_t)written < sizeof(path));
	HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
	REQUIRE((owns_file = file != INVALID_HANDLE_VALUE));
	REQUIRE(CloseHandle(file));
	const xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .bModal = 1, .sInitialDir = directory,
		.sFilter = "Text (*.txt)|*.txt", .onResult = on_result, .pResultUser = &log};
	REQUIRE(OK(xuiOpenFileDialog(f->context, &dialog, &desc)));
	xui_widget list = xuiFileDialogGetFileListWidget(dialog);
	xui_widget input = xuiFileDialogGetNameInputWidget(dialog);
	REQUIRE(xuiGetFocusWidget(f->context) == list);
	int row = -1;
	for (int i = 0; i < xuiFileDialogGetEntryCount(dialog); ++i) {
		if (!strcmp(xuiFileDialogGetEntryPath(dialog, i), path)) {
			row = i;
			break;
		}
	}
	REQUIRE(row >= 0 && !xuiFileDialogEntryIsDir(dialog, row));
	for (int i = 0; i <= row && xuiListViewGetSelected(list) != row; ++i)
		REQUIRE(tap(f, VK_DOWN, EXTENDED | 0x50));
	REQUIRE(xuiListViewGetSelected(list) == row && !strcmp(xuiInputGetText(input), name));
	xui_widget focus = from_list ? list : xuiFileDialogGetOkButtonWidget(dialog);
	REQUIRE(tab_to(f, focus));
	REQUIRE(DeleteFileA(path));
	owns_file = 0;
	REQUIRE(GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND);
	REQUIRE(tap(f, VK_RETURN, ENTER_SCAN));
	printf("removed selection via %s: open=%d, filename error=%d, callbacks=%d, result path='%s'\n",
		from_list ? "list Enter" : "Open button", xuiFileDialogIsOpen(dialog),
		xuiInputGetError(input), log.count, log.path);
	if (!CHECK(xuiFileDialogIsOpen(dialog) && log.count == 0 &&
		xuiFileDialogGetResult(dialog) == XUI_FILE_DIALOG_RESULT_NONE)) goto cleanup;
	CHECK(xuiInputGetError(input) && !strcmp(xuiInputGetText(input), name) &&
		xuiGetFocusWidget(f->context) == focus && xuiListViewGetSelected(list) == row);

	file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
	REQUIRE((owns_file = file != INVALID_HANDLE_VALUE));
	REQUIRE(CloseHandle(file));
	REQUIRE(tap(f, VK_RETURN, ENTER_SCAN));
	CHECK(!xuiFileDialogIsOpen(dialog) && !xuiInputGetError(input) && log.count == 1 &&
		log.code == XUI_FILE_DIALOG_RESULT_OK && !strcmp(log.path, path));
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
	if (owns_file) DeleteFileA(path);
}

static void save_from_name(fixture_t* f, unsigned scan, int overwrite)
{
	xui_file_dialog dialog = NULL;
	result_t log = {0};
	const char* name = overwrite ? "taken" : "draft";
	const xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = FIXTURE,
		.sFileName = name, .sFilter = "Text (*.txt)|*.txt", .onResult = on_result, .pResultUser = &log};
	REQUIRE(OK(xuiSaveFileDialog(f->context, &dialog, &desc)));
	xui_widget input = xuiFileDialogGetNameInputWidget(dialog);
	xui_widget list = xuiFileDialogGetFileListWidget(dialog);
	REQUIRE(xuiGetFocusWidget(f->context) == input && xuiInputHasSelection(input));
	REQUIRE(select_folder(f, dialog));
	int row = xuiListViewGetSelected(list);
	REQUIRE(tab_to(f, input));
	REQUIRE(xuiListViewGetSelected(list) == row && !strcmp(xuiInputGetText(input), name));
	REQUIRE(tap(f, VK_RETURN, scan));
	xui_msgbox prompt = xuiFileDialogGetOverwriteMsgBox(dialog);
	printf("filename '%s' + %s: directory='%s', open=%d, overwrite=%d, callbacks=%d, result path='%s'\n",
		name, scan & EXTENDED ? "keypad Enter" : "Enter", xuiFileDialogGetDirectory(dialog),
		xuiFileDialogIsOpen(dialog), prompt && xuiMsgBoxIsOpen(prompt), log.count, log.path);
	CHECK(!strcmp(xuiFileDialogGetDirectory(dialog), FIXTURE));
	if (overwrite) {
		CHECK(xuiFileDialogIsOpen(dialog) && log.count == 0);
		if (!CHECK(prompt && xuiMsgBoxIsOpen(prompt))) goto cleanup;
		REQUIRE(tap(f, VK_ESCAPE, 0x01));
		CHECK(!xuiMsgBoxIsOpen(prompt) && xuiFileDialogIsOpen(dialog) && log.count == 0);
		if (!CHECK(xuiGetFocusWidget(f->context) == input && xuiListViewGetSelected(list) == row &&
			!strcmp(xuiInputGetText(input), name))) goto cleanup;
		REQUIRE(tap(f, VK_RETURN, scan));
		if (!CHECK(xuiMsgBoxIsOpen(prompt))) goto cleanup;
		REQUIRE(tap(f, VK_RETURN, scan));
	}
	CHECK(!xuiFileDialogIsOpen(dialog) && log.count == 1 && log.code == XUI_FILE_DIALOG_RESULT_OK &&
		!strcmp(log.path, overwrite ? TAKEN : DRAFT));
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
}

static void navigate_folder(fixture_t* f, int blank_name)
{
	xui_file_dialog dialog = NULL;
	result_t log = {0};
	const char* name = blank_name ? "" : "draft";
	const xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = FIXTURE,
		.sFileName = name, .onResult = on_result, .pResultUser = &log};
	REQUIRE(OK(xuiSaveFileDialog(f->context, &dialog, &desc)) && select_folder(f, dialog));
	xui_widget input = xuiFileDialogGetNameInputWidget(dialog);
	xui_widget focus = blank_name ? input : xuiFileDialogGetFileListWidget(dialog);
	if (blank_name) REQUIRE(tab_to(f, input));
	REQUIRE(xuiGetFocusWidget(f->context) == focus && !strcmp(xuiInputGetText(input), name));
	REQUIRE(tap(f, VK_RETURN, ENTER_SCAN));
	printf("%s + Enter: directory='%s', callbacks=%d\n",
		blank_name ? "empty filename focus" : "list focus", xuiFileDialogGetDirectory(dialog), log.count);
	CHECK(!strcmp(xuiFileDialogGetDirectory(dialog), CHILD) && xuiFileDialogIsOpen(dialog) &&
		!strcmp(xuiInputGetText(input), name) && xuiGetFocusWidget(f->context) == focus && log.count == 0);
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
}

static int frame(void* user)
{
	(void)user;
	fixture_t f = {0};
	xui_test_proxy_state_t proxy;
	xui_widget root = NULL;
	const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	ran = 1;
	f.window = (HWND)xgePlatformNativeHandle();
	REQUIRE(f.window && IsWindow(f.window));
	xuiTestProxyInit(&proxy);
	REQUIRE(OK(xuiCreateEx(&desc, &f.context)) && OK(xuiSetProxy(f.context, &proxy.tProxy)) &&
		OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(f.context, &root)) &&
		OK(xuiSetRootWidget(f.context, root)));
	navigate_folder(&f, 0);
	navigate_folder(&f, 1);
	save_from_name(&f, ENTER_SCAN, 0);
	save_from_name(&f, EXTENDED | ENTER_SCAN, 0);
	save_from_name(&f, ENTER_SCAN, 1);
	open_removed_file(&f, 1);
	open_removed_file(&f, 0);
cleanup:
	if (f.context) xuiDestroy(f.context);
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	wchar_t name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId()), desktop = NULL;
	int owns_fixture = 0, owns_child = 0, owns_file = 0;
	int status = 1;
	const xge_desc_t desc = {.sTitle = "FileDialog Win32 name audit", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	REQUIRE((owns_fixture = !!CreateDirectoryA(FIXTURE, NULL)));
	REQUIRE((owns_child = !!CreateDirectoryA(CHILD, NULL)));
	HANDLE file = CreateFileA(TAKEN, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
	REQUIRE((owns_file = file != INVALID_HANDLE_VALUE));
	REQUIRE(CloseHandle(file));
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-FileDialog-Audit-%lu", GetCurrentProcessId());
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
	if (owns_file) DeleteFileA(TAKEN);
	if (owns_child) RemoveDirectoryA(CHILD);
	if (owns_fixture) RemoveDirectoryA(FIXTURE);
	printf("FileDialog Win32 name: %d checks, %d failures; frame=%d status=%d\n", checks, failures, ran, status);
	return setup_failure || status != XGE_OK || !ran ? 1 : failures ? 2 : 0;
}
