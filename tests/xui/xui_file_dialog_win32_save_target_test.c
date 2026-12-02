#include "xge.h"
#include "xui_test_proxy.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define FIXTURE "file_dialog_win32_save_target_fixture"
#define TARGET FIXTURE "\\target.txt"
#define PARENT FIXTURE "\\parent"
#define NESTED_TARGET PARENT "\\nested.txt"

enum { WIDTH = 900, HEIGHT = 620 };
enum submit { NAME_ENTER, SAVE_BUTTON, LIST_ENTER, LIST_DOUBLE_CLICK, OVERWRITE_ENTER };
enum parent_submit { MISSING_PARENT_ENTER, FILE_PARENT_BUTTON, REMOVED_PARENT_OVERWRITE };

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
#define CHECK(expr) (++checks, (expr) ? 1 : (++failures, fprintf(stderr, "FileDialog save target line %d: %s\n", __LINE__, #expr), 0))
#define REQUIRE(expr) do { if (!CHECK(expr)) { setup_failure = 1; goto cleanup; } } while (0)

static void on_result(xui_file_dialog dialog, int code, const char* path, void* user)
{
	result_t* log = user;
	++log->count;
	log->code = code;
	snprintf(log->path, sizeof(log->path), "%s", path);
	CHECK(!xuiFileDialogIsOpen(dialog) && xuiFileDialogGetResult(dialog) == code);
}

static int pump(fixture_t* f)
{
	return OK(xuiProxyXgePumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(f->context));
}

static int tap(fixture_t* f, UINT vk, unsigned scan)
{
	LPARAM key = (LPARAM)((scan << 16) | 1u);
	SendMessageW(f->window, WM_KEYDOWN, vk, key);
	SendMessageW(f->window, WM_KEYUP, vk, key | (LPARAM)0xc0000000u);
	return pump(f);
}

static int enter(fixture_t* f)
{
	return tap(f, VK_RETURN, 0x1c);
}

static int type_name(fixture_t* f, const char* name)
{
	for (; *name; ++name) SendMessageW(f->window, WM_CHAR, (unsigned char)*name, 1);
	return pump(f);
}

static int click_at(fixture_t* f, int x, int y)
{
	RECT client;
	if (!GetClientRect(f->window, &client)) return 0;
	LPARAM pos = MAKELPARAM(MulDiv(x, client.right, WIDTH), MulDiv(y, client.bottom, HEIGHT));
	SendMessageW(f->window, WM_MOUSEMOVE, 0, pos);
	SendMessageW(f->window, WM_LBUTTONDOWN, MK_LBUTTON, pos);
	if (!pump(f)) return 0;
	SendMessageW(f->window, WM_LBUTTONUP, 0, pos);
	return pump(f);
}

static int click(fixture_t* f, xui_widget widget)
{
	if (!OK(xuiLayout(f->context))) return 0;
	xui_rect_t rect = xuiWidgetGetWorldRect(widget);
	int x = (int)(rect.fX + rect.fW / 2), y = (int)(rect.fY + rect.fH / 2);
	return rect.fW > 0 && rect.fH > 0 && xuiHitTest(f->context, x, y, 0) == widget && click_at(f, x, y);
}

static int touch(const char* path)
{
	HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
	return file != INVALID_HANDLE_VALUE && CloseHandle(file);
}

static void save_target(fixture_t* f, enum submit submit)
{
	static const char* const names[] = {"filename Enter", "Save button", "stale list Enter",
		"stale list double-click", "stale overwrite Yes"};
	xui_file_dialog dialog = NULL;
	xui_msgbox prompt = NULL;
	result_t log = {0};
	int owns_file = 0, owns_directory = 0;
	int stale = submit >= LIST_ENTER;
	int from_list = submit == LIST_ENTER || submit == LIST_DOUBLE_CLICK;
	int row = -1, x = 0, y = 0;
	const char* name = from_list ? "target.txt" : "target";
	const xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = FIXTURE,
		.sFilter = "Text (*.txt)|*.txt", .onResult = on_result, .pResultUser = &log};
	if (stale) {
		REQUIRE((owns_file = touch(TARGET)));
	} else {
		REQUIRE((owns_directory = !!CreateDirectoryA(TARGET, NULL)));
	}
	REQUIRE(OK(xuiSaveFileDialog(f->context, &dialog, &desc)));
	xui_widget input = xuiFileDialogGetNameInputWidget(dialog);
	xui_widget list = xuiFileDialogGetFileListWidget(dialog);
	xui_widget button = xuiFileDialogGetOkButtonWidget(dialog);
	REQUIRE(xuiGetFocusWidget(f->context) == input);
	if (from_list) {
		for (int i = 0; i < 24 && xuiGetFocusWidget(f->context) != list; ++i)
			REQUIRE(tap(f, VK_TAB, 0x0f));
		REQUIRE(xuiGetFocusWidget(f->context) == list && tap(f, VK_DOWN, 0x150));
		row = xuiListViewGetSelected(list);
		REQUIRE(row >= 0 && !xuiFileDialogEntryIsDir(dialog, row) &&
			!strcmp(xuiFileDialogGetEntryPath(dialog, row), TARGET));
		if (submit == LIST_DOUBLE_CLICK) {
			REQUIRE(OK(xuiLayout(f->context)));
			xui_rect_t rect = xuiListViewGetItemRect(list, row);
			xui_widget viewport = xuiListViewGetViewportWidget(list);
			xui_rect_t world = xuiWidgetGetWorldRect(viewport);
			x = (int)(world.fX + rect.fX + rect.fW / 2);
			y = (int)(world.fY + rect.fY + rect.fH / 2);
			REQUIRE(rect.fW > 0 && rect.fH > 0 && xuiHitTest(f->context, x, y, 0) == viewport);
		}
	} else {
		REQUIRE(type_name(f, name));
	}
	REQUIRE(!strcmp(xuiInputGetText(input), name));
	if (submit == OVERWRITE_ENTER) {
		REQUIRE(enter(f));
		prompt = xuiFileDialogGetOverwriteMsgBox(dialog);
		REQUIRE(prompt && xuiMsgBoxIsOpen(prompt) && !log.count);
	}
	if (stale) {
		/* A file snapshot or confirmation must not turn into approval of a directory. */
		REQUIRE(DeleteFileA(TARGET));
		owns_file = 0;
		REQUIRE((owns_directory = !!CreateDirectoryA(TARGET, NULL)));
	}
	DWORD attributes = GetFileAttributesA(TARGET);
	REQUIRE(attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY));
	if (submit == LIST_DOUBLE_CLICK) {
		REQUIRE(click_at(f, x, y));
		REQUIRE(xuiFileDialogIsOpen(dialog) && !xuiInputGetError(input) && !log.count);
		REQUIRE(click_at(f, x, y));
	} else {
		REQUIRE(submit == SAVE_BUTTON ? click(f, button) : enter(f));
	}
	printf("%s: open=%d filename_error=%d callbacks=%d path='%s'\n", names[submit],
		xuiFileDialogIsOpen(dialog), xuiInputGetError(input), log.count, log.path);
	if (!CHECK(xuiFileDialogIsOpen(dialog) && xuiInputGetError(input) && !log.count &&
		xuiFileDialogGetResult(dialog) == XUI_FILE_DIALOG_RESULT_NONE && !*xuiFileDialogGetResultPath(dialog))) goto cleanup;
	prompt = xuiFileDialogGetOverwriteMsgBox(dialog);
	CHECK((!prompt || !xuiMsgBoxIsOpen(prompt)) && !strcmp(xuiInputGetText(input), name) &&
		!strcmp(xuiFileDialogGetDirectory(dialog), FIXTURE));
	CHECK(xuiGetFocusWidget(f->context) == (from_list ? list : submit == SAVE_BUTTON ? button : input) &&
		xuiListViewGetSelected(list) == row);
	REQUIRE(RemoveDirectoryA(TARGET));
	owns_directory = 0;
	if (submit == OVERWRITE_ENTER) {
		REQUIRE((owns_file = touch(TARGET)));
		REQUIRE(prompt && enter(f) && xuiMsgBoxIsOpen(prompt) && !log.count);
	}
	REQUIRE(submit == SAVE_BUTTON ? click(f, button) : enter(f));
	CHECK(!xuiFileDialogIsOpen(dialog) && !xuiInputGetError(input) && log.count == 1 &&
		log.code == XUI_FILE_DIALOG_RESULT_OK && !strcmp(log.path, TARGET));
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
	if (owns_file) CHECK(DeleteFileA(TARGET));
	if (owns_directory) CHECK(RemoveDirectoryA(TARGET));
}

static void save_parent(fixture_t* f, enum parent_submit submit)
{
	static const char* const names[] = {"missing parent Enter", "file as parent Save button",
		"parent removed before overwrite Yes"};
	xui_file_dialog dialog = NULL;
	xui_msgbox prompt = NULL;
	result_t log = {0};
	char absolute[MAX_PATH];
	int owns_parent = 0, owns_file = 0, owns_target = 0;
	const char* name = "parent\\nested";
	const char* target = NESTED_TARGET;
	const xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = FIXTURE,
		.sFilter = "Text (*.txt)|*.txt", .onResult = on_result, .pResultUser = &log};
	if (submit == FILE_PARENT_BUTTON) {
		DWORD len = GetFullPathNameA(NESTED_TARGET, sizeof(absolute), absolute, NULL);
		REQUIRE(len && len < sizeof(absolute));
		name = target = absolute;
		REQUIRE((owns_file = touch(PARENT)));
	} else if (submit == REMOVED_PARENT_OVERWRITE) {
		REQUIRE((owns_parent = !!CreateDirectoryA(PARENT, NULL)));
		REQUIRE((owns_target = touch(NESTED_TARGET)));
	}
	REQUIRE(OK(xuiSaveFileDialog(f->context, &dialog, &desc)));
	xui_widget input = xuiFileDialogGetNameInputWidget(dialog);
	xui_widget button = xuiFileDialogGetOkButtonWidget(dialog);
	REQUIRE(xuiGetFocusWidget(f->context) == input && type_name(f, name) &&
		!strcmp(xuiInputGetText(input), name));
	if (submit == REMOVED_PARENT_OVERWRITE) {
		REQUIRE(enter(f));
		prompt = xuiFileDialogGetOverwriteMsgBox(dialog);
		REQUIRE(prompt && xuiMsgBoxIsOpen(prompt) && !log.count);
		REQUIRE(DeleteFileA(NESTED_TARGET));
		owns_target = 0;
		REQUIRE(RemoveDirectoryA(PARENT));
		owns_parent = 0;
	}
	DWORD attributes = GetFileAttributesA(PARENT);
	REQUIRE(submit == FILE_PARENT_BUTTON ?
		attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY) :
		attributes == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND);
	REQUIRE(submit == FILE_PARENT_BUTTON ? click(f, button) : enter(f));
	printf("%s: open=%d filename_error=%d callbacks=%d path='%s'\n", names[submit],
		xuiFileDialogIsOpen(dialog), xuiInputGetError(input), log.count, log.path);
	if (!CHECK(xuiFileDialogIsOpen(dialog) && xuiInputGetError(input) && !log.count &&
		xuiFileDialogGetResult(dialog) == XUI_FILE_DIALOG_RESULT_NONE &&
		!*xuiFileDialogGetResultPath(dialog))) goto cleanup;
	CHECK(!strcmp(xuiInputGetText(input), name) && !strcmp(xuiFileDialogGetDirectory(dialog), FIXTURE));
	CHECK(xuiGetFocusWidget(f->context) == (submit == FILE_PARENT_BUTTON ? button : input));
	prompt = xuiFileDialogGetOverwriteMsgBox(dialog);
	CHECK(!prompt || !xuiMsgBoxIsOpen(prompt));
	if (owns_file) {
		REQUIRE(DeleteFileA(PARENT));
		owns_file = 0;
	}
	REQUIRE((owns_parent = !!CreateDirectoryA(PARENT, NULL)));
	REQUIRE(submit == FILE_PARENT_BUTTON ? click(f, button) : enter(f));
	CHECK(!xuiFileDialogIsOpen(dialog) && !xuiInputGetError(input) && log.count == 1 &&
		log.code == XUI_FILE_DIALOG_RESULT_OK && !strcmp(log.path, target));
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
	if (owns_target) CHECK(DeleteFileA(NESTED_TARGET));
	if (owns_file) CHECK(DeleteFileA(PARENT));
	if (owns_parent) CHECK(RemoveDirectoryA(PARENT));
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
	save_target(&f, NAME_ENTER);
	save_target(&f, SAVE_BUTTON);
	save_target(&f, LIST_ENTER);
	save_target(&f, LIST_DOUBLE_CLICK);
	save_target(&f, OVERWRITE_ENTER);
	save_parent(&f, MISSING_PARENT_ENTER);
	save_parent(&f, FILE_PARENT_BUTTON);
	save_parent(&f, REMOVED_PARENT_OVERWRITE);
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
	const xge_desc_t desc = {.sTitle = "FileDialog Win32 save target audit", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	REQUIRE((owns_fixture = !!CreateDirectoryA(FIXTURE, NULL)));
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-FileDialog-SaveTarget-%lu", GetCurrentProcessId());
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
	printf("FileDialog Win32 save target: %d checks, %d failures; frame=%d status=%d\n", checks, failures, ran, status);
	return setup_failure || status != XGE_OK || !ran ? 1 : failures ? 2 : 0;
}
