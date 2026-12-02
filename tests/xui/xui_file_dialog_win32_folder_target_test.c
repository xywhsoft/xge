#include "xge.h"
#include "xui_test_proxy.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define FIXTURE "file_dialog_win32_folder_target_fixture"
#define CHILD FIXTURE "\\target"

enum { WIDTH = 900, HEIGHT = 620 };
enum scenario { REMOVED_SELECTION, REPLACED_SELECTION, MISSING_CURRENT };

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
#define CHECK(expr) (++checks, (expr) ? 1 : (++failures, fprintf(stderr, "FileDialog folder target line %d: %s\n", __LINE__, #expr), 0))
#define REQUIRE(expr) do { if (!CHECK(expr)) { setup_failure = 1; goto cleanup; } } while (0)

static void on_result(xui_file_dialog dialog, int code, const char* path, void* user)
{
	result_t* log = user;
	++log->count;
	log->code = code;
	snprintf(log->path, sizeof(log->path), "%s", path);
	CHECK(!xuiFileDialogIsOpen(dialog) && xuiFileDialogGetResult(dialog) == code);
}

static int tap(fixture_t* f, UINT key, unsigned scan)
{
	LPARAM params = (LPARAM)((scan << 16) | 1u);
	SendMessageW(f->window, WM_KEYDOWN, key, params);
	SendMessageW(f->window, WM_KEYUP, key, params | (LPARAM)0xc0000000u);
	return OK(xuiProxyXgePumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(f->context));
}

static int tab_to(fixture_t* f, xui_widget target)
{
	for (int i = 0; i < 24 && xuiGetFocusWidget(f->context) != target; ++i) {
		if (!tap(f, VK_TAB, 0x0f)) return 0;
	}
	return xuiGetFocusWidget(f->context) == target;
}

static void folder_target(fixture_t* f, enum scenario scenario)
{
	static const char* const names[] = {"removed selection via Select button", "selection replaced by file via name Enter",
		"missing current folder after failed refresh via Select button"};
	xui_file_dialog dialog = NULL;
	result_t log = {0};
	int owns_dir = 0, owns_file = 0;
	int expected_row = 0;
	const char* expected_name = "target";
	const char* expected_dir = FIXTURE;
	const xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = FIXTURE, .bModal = 1,
		.onResult = on_result, .pResultUser = &log};

	REQUIRE((owns_dir = !!CreateDirectoryA(CHILD, NULL)));
	REQUIRE(OK(xuiSelectFolderDialog(f->context, &dialog, &desc)));
	xui_widget list = xuiFileDialogGetFileListWidget(dialog);
	xui_widget input = xuiFileDialogGetNameInputWidget(dialog);
	xui_widget button = xuiFileDialogGetOkButtonWidget(dialog);
	REQUIRE(xuiGetFocusWidget(f->context) == list && xuiListViewGetSelected(list) == -1 &&
		xuiFileDialogGetEntryCount(dialog) == 1 && tap(f, VK_DOWN, 0x150));
	REQUIRE(xuiListViewGetSelected(list) == 0 && xuiFileDialogEntryIsDir(dialog, 0) &&
		!strcmp(xuiFileDialogGetEntryPath(dialog, 0), CHILD) && !strcmp(xuiInputGetText(input), "target"));
	if (scenario == MISSING_CURRENT) {
		REQUIRE(tap(f, VK_RETURN, 0x1c));
		expected_row = -1;
		expected_name = "";
		expected_dir = CHILD;
		REQUIRE(xuiFileDialogIsOpen(dialog) && !log.count && !strcmp(xuiFileDialogGetDirectory(dialog), CHILD) &&
			xuiListViewGetSelected(list) == -1 && xuiFileDialogGetEntryCount(dialog) == 0);
	}

	xui_widget submit = scenario == REPLACED_SELECTION ? input : button;
	REQUIRE(tab_to(f, submit) && !xuiInputGetError(input) && !strcmp(xuiInputGetText(input), expected_name));
	REQUIRE(RemoveDirectoryA(CHILD));
	owns_dir = 0;
	if (scenario == REPLACED_SELECTION) {
		HANDLE file = CreateFileA(CHILD, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
		REQUIRE(file != INVALID_HANDLE_VALUE);
		owns_file = 1;
		REQUIRE(CloseHandle(file));
	} else if (scenario == MISSING_CURRENT) {
		REQUIRE(xuiFileDialogRefresh(dialog) == XUI_ERROR_FILE_NOT_FOUND &&
			xuiGetFocusWidget(f->context) == submit && !strcmp(xuiFileDialogGetDirectory(dialog), CHILD));
	}

	REQUIRE(tap(f, VK_RETURN, 0x1c));
	printf("%s: open=%d folder_error=%d callbacks=%d path='%s'\n", names[scenario],
		xuiFileDialogIsOpen(dialog), xuiInputGetError(input), log.count, log.path);
	if (!CHECK(xuiFileDialogIsOpen(dialog) && xuiInputGetError(input) && !log.count &&
		xuiFileDialogGetResult(dialog) == XUI_FILE_DIALOG_RESULT_NONE && !*xuiFileDialogGetResultPath(dialog))) goto cleanup;
	CHECK(xuiGetFocusWidget(f->context) == submit && xuiListViewGetSelected(list) == expected_row &&
		!strcmp(xuiInputGetText(input), expected_name) && !strcmp(xuiFileDialogGetDirectory(dialog), expected_dir));

	if (owns_file) {
		REQUIRE(DeleteFileA(CHILD));
		owns_file = 0;
	}
	REQUIRE((owns_dir = !!CreateDirectoryA(CHILD, NULL)));
	if (scenario == MISSING_CURRENT) REQUIRE(OK(xuiFileDialogRefresh(dialog)));
	REQUIRE(tap(f, VK_RETURN, 0x1c));
	CHECK(!xuiFileDialogIsOpen(dialog) && !xuiInputGetError(input) && log.count == 1 &&
		log.code == XUI_FILE_DIALOG_RESULT_OK && !strcmp(log.path, CHILD));
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
	if (owns_file) CHECK(DeleteFileA(CHILD));
	if (owns_dir) CHECK(RemoveDirectoryA(CHILD));
}

static int frame(void* user)
{
	(void)user;
	xui_test_proxy_state_t proxy;
	xui_widget root;
	const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	fixture_t f = {.window = (HWND)xgePlatformNativeHandle()};
	ran = 1;
	REQUIRE(f.window && IsWindow(f.window));
	xuiTestProxyInit(&proxy);
	REQUIRE(OK(xuiCreateEx(&desc, &f.context)) && OK(xuiSetProxy(f.context, &proxy.tProxy)) &&
		OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(f.context, &root)) &&
		OK(xuiSetRootWidget(f.context, root)));
	folder_target(&f, REMOVED_SELECTION);
	folder_target(&f, REPLACED_SELECTION);
	folder_target(&f, MISSING_CURRENT);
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
	int owns_fixture = 0, status = 1;
	const xge_desc_t desc = {.sTitle = "FileDialog Win32 folder target audit", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	REQUIRE((owns_fixture = !!CreateDirectoryA(FIXTURE, NULL)));
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-FileDialog-FolderTarget-%lu", GetCurrentProcessId());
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
	if (owns_fixture) CHECK(RemoveDirectoryA(FIXTURE));
	printf("FileDialog Win32 folder target: %d checks, %d failures; frame=%d status=%d\n", checks, failures, ran, status);
	return setup_failure || status != XGE_OK || !ran ? 1 : failures ? 2 : 0;
}
