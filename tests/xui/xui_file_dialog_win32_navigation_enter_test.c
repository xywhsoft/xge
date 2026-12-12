#include "xge.h"
#include "xui_test_proxy.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <aclapi.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define FIXTURE "file_dialog_navigation_enter_fixture"
#define CHILD FIXTURE "\\child"
#define MISSING FIXTURE "\\missing"
#define MOVED FIXTURE "\\moved"
#define SWAP FIXTURE "\\swap"
#define DRAFT "draft"
#define OLD_NAME "old.txt"
#define REPLACEMENT "replacement.txt"
#define SWAP_NAME "current.txt"
#define SAVE_NAME "new-save"

enum { WIDTH = 900, HEIGHT = 620, ENTER_SCAN = 0x1c, KEYPAD = 0x100, SCROLL_FILES = 128 };
enum folder_activation { ADDRESS_ENTER, ROW_ENTER, ROW_DOUBLE_CLICK };
enum navigation_failure { DENIED_UP, DENIED_REFRESH, MISSING_REFRESH, DENIED_BREADCRUMB };
enum find_reentry { FIND_NAVIGATE, FIND_NAVIGATE_FAIL, FIND_DIRECT_FAIL, FIND_CLOSE, FIND_NEW_SESSION };

typedef struct fixture_t {
	HWND window;
	xui_context context;
} fixture_t;

typedef struct result_t {
	int count, code;
	char path[MAX_PATH];
} result_t;

static int checks, failures, setup_failure, ran;
static int test_inaccessible, test_inaccessible_row, test_directory_scroll, test_toolbar_failure, test_places_failure;
static int test_selected_folder_failure, test_active_rename, test_find_reentry;

#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr) (++checks, (expr) ? 1 : (++failures, fprintf(stderr, "line %d: %s\n", __LINE__, #expr), 0))
#define REQUIRE(expr) do { if (!CHECK(expr)) { setup_failure = 1; goto cleanup; } } while (0)

static void on_result(xui_file_dialog dialog, int code, const char* path, void* user)
{
	result_t* log = user;
	++log->count;
	log->code = code;
	snprintf(log->path, sizeof(log->path), "%s", path);
	CHECK(!xuiFileDialogIsOpen(dialog) && xuiFileDialogGetResult(dialog) == code);
}

static int pump(const fixture_t* f)
{
	return OK(xuiProxyXgePumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(f->context));
}

static void key_message(const fixture_t* f, UINT vk, unsigned scan, DWORD flags)
{
	SendMessageW(f->window, flags & 0x80000000u ? WM_KEYUP : WM_KEYDOWN, vk,
		(LPARAM)((scan << 16) | flags | 1u));
}

static int tap(const fixture_t* f, UINT vk, unsigned scan)
{
	key_message(f, vk, scan, 0);
	key_message(f, vk, scan, 0xc0000000u);
	return pump(f);
}

static int tab_to(const fixture_t* f, xui_widget target)
{
	for (int i = 0; i < 24 && xuiGetFocusWidget(f->context) != target; ++i)
		if (!tap(f, VK_TAB, 0x0f)) return 0;
	return xuiGetFocusWidget(f->context) == target;
}

static int edit_address(const fixture_t* f, xui_file_dialog dialog)
{
	xui_widget crumb = xuiFileDialogGetPathBreadcrumbWidget(dialog);
	xui_rect_t rect = xuiWidgetGetWorldRect(crumb);
	/* Click beyond the last crumb, in the part of the path bar reserved for editing. */
	LPARAM pos = MAKELPARAM((int)(rect.fX + rect.fW - 4), (int)(rect.fY + rect.fH / 2));
	SendMessageW(f->window, WM_LBUTTONDOWN, MK_LBUTTON, pos);
	SendMessageW(f->window, WM_LBUTTONUP, 0, pos);
	return pump(f) && xuiGetFocusWidget(f->context) == xuiFileDialogGetPathInputWidget(dialog);
}

static int open_save(const fixture_t* f, xui_file_dialog* dialog, result_t* log)
{
	const xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = FIXTURE,
		.sFileName = DRAFT, .sFilter = "Text|*.txt|All|*.*", .onResult = on_result, .pResultUser = log};
	return OK(xuiSaveFileDialog(f->context, dialog, &desc)) && OK(xuiLayout(f->context));
}

static int pending(xui_file_dialog dialog, const result_t* log)
{
	return xuiFileDialogIsOpen(dialog) && xuiFileDialogGetResult(dialog) == XUI_FILE_DIALOG_RESULT_NONE &&
		!xuiFileDialogGetResultPath(dialog)[0] && !xuiFileDialogGetOverwriteMsgBox(dialog) && log->count == 0;
}

static void retry_address(const fixture_t* f, unsigned scan)
{
	xui_file_dialog dialog = NULL;
	result_t log = {0};
	REQUIRE(open_save(f, &dialog, &log));
	xui_widget address = xuiFileDialogGetPathInputWidget(dialog);
	xui_widget name = xuiFileDialogGetNameInputWidget(dialog);
	xui_widget list = xuiFileDialogGetFileListWidget(dialog);
	xui_widget combo = xuiFileDialogGetFilterComboWidget(dialog);
	xui_widget crumb = xuiFileDialogGetPathBreadcrumbWidget(dialog);
	int filter = xuiComboBoxGetSelected(combo);
	REQUIRE(filter == 0 && xuiFileDialogGetEntryCount(dialog) == 1);
	REQUIRE(tab_to(f, list) && tap(f, VK_DOWN, 0x150));
	REQUIRE(xuiListViewGetSelected(list) == 0 && !strcmp(xuiFileDialogGetEntryName(dialog, 0), "child"));
	REQUIRE(edit_address(f, dialog) && OK(xuiInputSetText(address, MISSING)));
	REQUIRE(tap(f, VK_RETURN, scan));
	CHECK(pending(dialog, &log) && !strcmp(xuiFileDialogGetDirectory(dialog), FIXTURE) &&
		xuiGetFocusWidget(f->context) == address && xuiWidgetGetVisible(address) && !xuiWidgetGetVisible(crumb) &&
		xuiInputGetError(address) && !strcmp(xuiInputGetText(address), MISSING) &&
		!strcmp(xuiInputGetText(name), DRAFT) && xuiListViewGetSelected(list) == 0 &&
		xuiComboBoxGetSelected(combo) == filter);

	REQUIRE(OK(xuiInputSetText(address, CHILD)));
	key_message(f, VK_RETURN, scan, 0);
	REQUIRE(pump(f));
	REQUIRE(pending(dialog, &log) && !strcmp(xuiFileDialogGetDirectory(dialog), CHILD) &&
		xuiGetFocusWidget(f->context) == list && !xuiWidgetGetVisible(address) && xuiWidgetGetVisible(crumb) &&
		!xuiInputGetError(address) && !strcmp(xuiInputGetText(name), DRAFT) &&
		xuiListViewGetSelected(list) == -1 && xuiComboBoxGetSelected(combo) == filter);
	for (int i = 0; i < 3; ++i) {
		key_message(f, VK_RETURN, scan, 0x40000000u);
		REQUIRE(pump(f));
	}
	key_message(f, VK_RETURN, scan, 0xc0000000u);
	REQUIRE(pump(f));
	printf("address retry, %s held: open=%d callbacks=%d path='%s'\n",
		scan & KEYPAD ? "keypad Enter" : "Enter", xuiFileDialogIsOpen(dialog), log.count, log.path);
	if (!CHECK(pending(dialog, &log) && xuiGetFocusWidget(f->context) == list &&
		!strcmp(xuiFileDialogGetDirectory(dialog), CHILD) && !strcmp(xuiInputGetText(name), DRAFT))) goto cleanup;

	REQUIRE(tab_to(f, name) && tap(f, VK_RETURN, scan));
	CHECK(!xuiFileDialogIsOpen(dialog) && log.count == 1 && log.code == XUI_FILE_DIALOG_RESULT_OK &&
		!strcmp(log.path, CHILD "\\" DRAFT ".txt"));
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
}

static void places_enter(const fixture_t* f)
{
	xui_file_dialog dialog = NULL;
	result_t log = {0};
	REQUIRE(open_save(f, &dialog, &log));
	xui_widget places = xuiFileDialogGetRootListWidget(dialog);
	xui_widget name = xuiFileDialogGetNameInputWidget(dialog);
	REQUIRE(tab_to(f, places) && xuiTreeViewGetVisibleCount(places) > 0);
	REQUIRE(xuiTreeViewGetSelected(places) == -1 && xuiTreeViewGetFocusIndex(places) == -1);
	REQUIRE(tap(f, VK_RETURN, ENTER_SCAN));
	printf("Places without an active row: open=%d callbacks=%d path='%s'\n",
		xuiFileDialogIsOpen(dialog), log.count, log.path);
	if (!CHECK(pending(dialog, &log) && xuiGetFocusWidget(f->context) == places &&
		xuiTreeViewGetSelected(places) == -1 && !strcmp(xuiFileDialogGetDirectory(dialog), FIXTURE) &&
		!strcmp(xuiInputGetText(name), DRAFT))) goto cleanup;

	REQUIRE(tab_to(f, name) && tap(f, VK_RETURN, ENTER_SCAN));
	CHECK(!xuiFileDialogIsOpen(dialog) && log.count == 1 && log.code == XUI_FILE_DIALOG_RESULT_OK &&
		!strcmp(log.path, FIXTURE "\\" DRAFT ".txt"));
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
}

static void selected_place_enter(const fixture_t* f)
{
	xui_file_dialog dialog = NULL;
	result_t log = {0};
	char directory[MAX_PATH], volume[MAX_PATH];
	REQUIRE(GetFullPathNameA(FIXTURE, MAX_PATH, directory, NULL) > 0 &&
		GetVolumePathNameA(directory, volume, MAX_PATH) && GetDriveTypeA(volume) == DRIVE_FIXED);
	REQUIRE(open_save(f, &dialog, &log));
	xui_widget places = xuiFileDialogGetRootListWidget(dialog);
	xui_widget name = xuiFileDialogGetNameInputWidget(dialog);
	REQUIRE(tab_to(f, places));
	int computer = -1;
	const char* label = xuiTranslate(f->context, XUI_TR_FILE_THIS_PC);
	for (int i = 0; i < xuiTreeViewGetVisibleCount(places); ++i) {
		const xui_tree_view_node_t* node = xuiTreeViewGetVisibleNode(places, i);
		if (node && node->iParent == -1 && !strcmp(node->sText, label)) {
			computer = node->iId;
			break;
		}
	}
	REQUIRE(computer >= 0 && OK(xuiTreeViewSetSelected(places, computer)));
	int selects = xuiTreeViewGetSelectCount(places);
	REQUIRE(tap(f, VK_RETURN, KEYPAD | ENTER_SCAN));
	CHECK(xuiTreeViewGetSelectCount(places) == selects + 1 && xuiTreeViewGetSelected(places) == computer &&
		pending(dialog, &log) && !strcmp(xuiFileDialogGetDirectory(dialog), FIXTURE) &&
		!strcmp(xuiInputGetText(name), DRAFT));

	int drive = -1;
	char path[MAX_PATH];
	for (int i = 0; i < xuiTreeViewGetVisibleCount(places); ++i) {
		const xui_tree_view_node_t* node = xuiTreeViewGetVisibleNode(places, i);
		if (node && node->iParent == computer && !_stricmp(node->sText, volume)) {
			drive = node->iId;
			snprintf(path, sizeof(path), "%s", node->sText);
			break;
		}
	}
	REQUIRE(drive >= 0 && OK(xuiTreeViewSetSelected(places, drive)));
	selects = xuiTreeViewGetSelectCount(places);
	REQUIRE(tap(f, VK_RETURN, ENTER_SCAN));
	printf("selected drive: directory='%s' callbacks=%d\n", xuiFileDialogGetDirectory(dialog), log.count);
	CHECK(xuiTreeViewGetSelectCount(places) == selects + 1 && xuiTreeViewGetSelected(places) == drive &&
		xuiGetFocusWidget(f->context) == places && !strcmp(xuiFileDialogGetDirectory(dialog), path) &&
		pending(dialog, &log) && !strcmp(xuiInputGetText(name), DRAFT));
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
}

static int create_empty_file(const char* path)
{
	HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_HANDLE_VALUE) return 0;
	CloseHandle(file);
	return 1;
}

static void scroll_fixture_path(char path[MAX_PATH], int side, int index)
{
	snprintf(path, MAX_PATH, "%s\\%s-%03d.txt", side ? CHILD : FIXTURE, side ? "inner" : "outer", index);
}

static void check_directory_top(xui_widget list, const char* step)
{
	xui_rect_t viewport = xuiListViewGetViewportRect(list);
	xui_rect_t first = xuiListViewGetItemRect(list, 0);
	float offset = xuiListViewGetScroll(list);
	printf("%s: offset=%.0f first_row_top=%d viewport_top=%d\n",
		step, offset, first.fY, viewport.fY);
	CHECK(offset == 0 && first.fH > 0 && first.fY == viewport.fY && first.fH <= viewport.fH);
}

static void directory_scroll(const fixture_t* f)
{
	xui_file_dialog dialog = NULL;
	result_t log = {0};
	int created[2] = {0};
	char path[MAX_PATH];
	xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = FIXTURE, .bModal = 1,
		.onResult = on_result, .pResultUser = &log};
	for (int side = 0; side < 2; ++side) {
		for (; created[side] < SCROLL_FILES; ++created[side]) {
			scroll_fixture_path(path, side, created[side]);
			REQUIRE(create_empty_file(path));
		}
	}
	REQUIRE(OK(xuiOpenFileDialog(f->context, &dialog, &desc)) && OK(xuiLayout(f->context)));
	xui_widget window = xuiFileDialogGetWindowWidget(dialog);
	xui_widget list = xuiFileDialogGetFileListWidget(dialog);
	xui_widget name = xuiFileDialogGetNameInputWidget(dialog);
	xui_widget address = xuiFileDialogGetPathInputWidget(dialog);
	REQUIRE(xuiFileDialogGetEntryCount(dialog) == SCROLL_FILES + 1 &&
		xuiGetFocusWidget(f->context) == list && tap(f, VK_END, 0x14f));
	float warm = xuiListViewGetScroll(list);
	REQUIRE(warm > 0 && xuiListViewGetSelected(list) == SCROLL_FILES &&
		!strcmp(xuiInputGetText(name), "outer-127.txt"));
	REQUIRE(tap(f, VK_ESCAPE, 0x01) && !xuiFileDialogIsOpen(dialog) &&
		log.count == 1 && log.code == XUI_FILE_DIALOG_RESULT_CANCEL);
	log = (result_t){0};
	REQUIRE(OK(xuiFileDialogShow(f->context, &dialog, NULL)) && OK(xuiLayout(f->context)));
	CHECK(pending(dialog, &log) && xuiFileDialogGetWindowWidget(dialog) == window &&
		xuiGetFocusWidget(f->context) == list && xuiListViewGetScroll(list) == warm &&
		xuiListViewGetSelected(list) == SCROLL_FILES && !strcmp(xuiInputGetText(name), "outer-127.txt"));

	REQUIRE(edit_address(f, dialog) && OK(xuiInputSetText(address, MISSING)) &&
		tap(f, VK_RETURN, ENTER_SCAN));
	CHECK(pending(dialog, &log) && xuiGetFocusWidget(f->context) == address && xuiInputGetError(address) &&
		!strcmp(xuiFileDialogGetDirectory(dialog), FIXTURE) && xuiListViewGetScroll(list) == warm &&
		xuiListViewGetSelected(list) == SCROLL_FILES && !strcmp(xuiInputGetText(name), "outer-127.txt"));
	REQUIRE(OK(xuiInputSetText(address, CHILD)) && tap(f, VK_RETURN, ENTER_SCAN) && OK(xuiLayout(f->context)));
	CHECK(pending(dialog, &log) && !strcmp(xuiFileDialogGetDirectory(dialog), CHILD) &&
		xuiGetFocusWidget(f->context) == list && !xuiInputGetError(address) && !xuiWidgetGetVisible(address) &&
		xuiListViewGetSelected(list) == -1 && !xuiInputGetText(name)[0] &&
		xuiFileDialogGetEntryCount(dialog) == SCROLL_FILES && !strcmp(xuiFileDialogGetEntryName(dialog, 0), "inner-000.txt"));
	check_directory_top(list, "Address Enter into child");

	REQUIRE(tap(f, VK_END, 0x14f) && xuiListViewGetScroll(list) > 0 &&
		xuiListViewGetSelected(list) == SCROLL_FILES - 1);
	REQUIRE(tap(f, VK_ESCAPE, 0x01) && !xuiFileDialogIsOpen(dialog) &&
		log.count == 1 && log.code == XUI_FILE_DIALOG_RESULT_CANCEL);
	log = (result_t){0};
	REQUIRE(OK(xuiFileDialogShow(f->context, &dialog, &desc)) && OK(xuiLayout(f->context)));
	CHECK(pending(dialog, &log) && xuiFileDialogGetWindowWidget(dialog) == window &&
		!strcmp(xuiFileDialogGetDirectory(dialog), FIXTURE) && xuiGetFocusWidget(f->context) == list &&
		xuiListViewGetSelected(list) == -1 && !xuiInputGetText(name)[0] &&
		!strcmp(xuiFileDialogGetEntryName(dialog, 0), "child"));
	check_directory_top(list, "Reopen with different directory");
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
	for (int side = 0; side < 2; ++side) {
		for (int i = 0; i < created[side]; ++i) {
			scroll_fixture_path(path, side, i);
			if (!CHECK(DeleteFileA(path))) {
				fprintf(stderr, "Could not remove fixture file: %s\n", path);
			}
		}
	}
}

static int activate_folder(const fixture_t* f, enum folder_activation activation, LPARAM row_pos)
{
	if (activation != ROW_DOUBLE_CLICK) return tap(f, VK_RETURN, ENTER_SCAN);
	SendMessageW(f->window, WM_MOUSEMOVE, 0, row_pos);
	for (int i = 0; i < 2; ++i) {
		SendMessageW(f->window, WM_LBUTTONDOWN, MK_LBUTTON, row_pos);
		SendMessageW(f->window, WM_LBUTTONUP, 0, row_pos);
		if (!pump(f)) return 0;
	}
	return 1;
}

static int visible_folder_tip(const fixture_t* f, const char* path)
{
	xui_widget_type type = xuiWidgetFindType(f->context, "msgtip");
	for (xui_widget widget = xuiWidgetGetFirstChild(xuiOverlayRoot(f->context)); widget;
	     widget = xuiWidgetGetNextSibling(widget)) {
		if (xuiWidgetGetType(widget) == type && xuiWidgetGetEffectiveVisible(widget)) {
			xui_accessible_node_t node = {0};
			if (!path) return 1;
			if (OK(xuiWidgetGetAccessibleNode(widget, 0, &node)) && node.sName) {
				size_t len = strlen(node.sName), path_len = strlen(path);
				if (len >= path_len && !strcmp(node.sName + len - path_len, path)) return 1;
			}
		}
	}
	return 0;
}

typedef struct directory_denial_t {
	HANDLE handle;
	PSECURITY_DESCRIPTOR original;
	PACL original_acl, denied_acl;
	int active;
} directory_denial_t;

static int deny_listing(directory_denial_t* denial, const char* path, const char* pattern)
{
	BYTE everyone[SECURITY_MAX_SID_SIZE];
	DWORD sid_size = sizeof(everyone);
	EXPLICIT_ACCESSW deny = {0};
	WIN32_FIND_DATAA data;

	/* Deny only enumeration of a test-owned directory, not its attributes or children. */
	denial->handle = CreateFileA(path, READ_CONTROL | WRITE_DAC, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
	if (denial->handle == INVALID_HANDLE_VALUE || !CreateWellKnownSid(WinWorldSid, NULL, everyone, &sid_size) ||
		GetSecurityInfo(denial->handle, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL,
			&denial->original_acl, NULL, &denial->original) != ERROR_SUCCESS) return 0;
	deny.grfAccessPermissions = FILE_LIST_DIRECTORY;
	deny.grfAccessMode = DENY_ACCESS;
	BuildTrusteeWithSidW(&deny.Trustee, everyone);
	if (SetEntriesInAclW(1, &deny, denial->original_acl, &denial->denied_acl) != ERROR_SUCCESS ||
		SetSecurityInfo(denial->handle, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL,
			denial->denied_acl, NULL) != ERROR_SUCCESS) return 0;
	denial->active = 1;
	DWORD attributes = GetFileAttributesA(path);
	if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY)) return 0;
	HANDLE search = FindFirstFileA(pattern, &data);
	if (search == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_ACCESS_DENIED;
	FindClose(search);
	return 0;
}

static int restore_listing(directory_denial_t* denial)
{
	if (!denial->active) return 1;
	if (SetSecurityInfo(denial->handle, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL,
		denial->original_acl, NULL) != ERROR_SUCCESS) return 0;
	denial->active = 0;
	return 1;
}

static void close_denial(directory_denial_t* denial)
{
	CHECK(restore_listing(denial));
	if (denial->handle != INVALID_HANDLE_VALUE) CloseHandle(denial->handle);
	if (denial->denied_acl) LocalFree(denial->denied_acl);
	if (denial->original) LocalFree(denial->original);
}

static void inaccessible_folder(const fixture_t* f, enum folder_activation activation)
{
	xui_file_dialog dialog = NULL;
	result_t log = {0};
	directory_denial_t denial = {.handle = INVALID_HANDLE_VALUE};
	int owns_file = 0;
	int from_address = activation == ADDRESS_ENTER;
	LPARAM row_pos = 0;

	REQUIRE((owns_file = create_empty_file(CHILD "\\" OLD_NAME)));
	REQUIRE(open_save(f, &dialog, &log));
	xui_widget address = xuiFileDialogGetPathInputWidget(dialog);
	xui_widget name = xuiFileDialogGetNameInputWidget(dialog);
	xui_widget list = xuiFileDialogGetFileListWidget(dialog);
	xui_widget crumb = xuiFileDialogGetPathBreadcrumbWidget(dialog);
	REQUIRE(tab_to(f, list) && tap(f, VK_DOWN, 0x150) && xuiListViewGetSelected(list) == 0);
	if (from_address) {
		REQUIRE(edit_address(f, dialog) && OK(xuiInputSetText(address, CHILD)));
	} else if (activation == ROW_DOUBLE_CLICK) {
		xui_widget viewport = xuiListViewGetViewportWidget(list);
		xui_rect_t world = xuiWidgetGetWorldRect(viewport);
		xui_rect_t row = xuiListViewGetItemRect(list, 0);
		int x = (int)(world.fX + row.fX + row.fW / 2);
		int y = (int)(world.fY + row.fY + row.fH / 2);
		REQUIRE(row.fH > 0 && xuiHitTest(f->context, x, y, 0) == viewport);
		row_pos = MAKELPARAM(x, y);
	}

	REQUIRE(deny_listing(&denial, CHILD, CHILD "\\*"));
	int api_status = xuiFileDialogSetDirectory(dialog, CHILD);
	xrtClearError();
	CHECK(api_status == XUI_ERROR_BACKEND_FAILED && !xuiInputGetError(address));

	int dispatched = activate_folder(f, activation, row_pos);
	int feedback = from_address ? xuiInputGetError(address) : visible_folder_tip(f, CHILD);
	printf("Denied %s: direct_status=%d dispatch_ok=%d feedback=%d open=%d callbacks=%d\n",
		from_address ? "address Enter" : activation == ROW_ENTER ? "row Enter" : "row double-click",
		api_status, dispatched, feedback, xuiFileDialogIsOpen(dialog), log.count);
	CHECK(dispatched);
	CHECK(feedback);
	CHECK(pending(dialog, &log) && xuiGetFocusWidget(f->context) == (from_address ? address : list) &&
		xuiWidgetGetVisible(address) == from_address && xuiWidgetGetVisible(crumb) != from_address &&
		!strcmp(xuiInputGetText(address), from_address ? CHILD : FIXTURE));
	CHECK(!strcmp(xuiFileDialogGetDirectory(dialog), FIXTURE) && !strcmp(xuiInputGetText(name), DRAFT) &&
		xuiListViewGetSelected(list) == 0 && xuiFileDialogGetEntryCount(dialog) == 1 &&
		!strcmp(xuiFileDialogGetEntryName(dialog, 0), "child"));

	REQUIRE(restore_listing(&denial));
	/* Each failed activation can be retried on the same row using a fresh key. */
	REQUIRE(tap(f, VK_RETURN, ENTER_SCAN));
	CHECK(pending(dialog, &log) && !strcmp(xuiFileDialogGetDirectory(dialog), CHILD) &&
		xuiGetFocusWidget(f->context) == list && !xuiWidgetGetVisible(address) && xuiWidgetGetVisible(crumb) &&
		!xuiInputGetError(address) && !strcmp(xuiInputGetText(name), DRAFT) &&
		xuiListViewGetSelected(list) == -1 && xuiFileDialogGetEntryCount(dialog) == 1 &&
		!strcmp(xuiFileDialogGetEntryName(dialog, 0), OLD_NAME));
	if (!from_address) CHECK(!visible_folder_tip(f, NULL));
	REQUIRE(tab_to(f, name) && tap(f, VK_RETURN, ENTER_SCAN));
	CHECK(!xuiFileDialogIsOpen(dialog) && log.count == 1 && log.code == XUI_FILE_DIALOG_RESULT_OK &&
		!strcmp(log.path, CHILD "\\" DRAFT ".txt"));
cleanup:
	close_denial(&denial);
	if (dialog) xuiFileDialogDestroy(dialog);
	if (owns_file) CHECK(DeleteFileA(CHILD "\\" OLD_NAME));
}

static int invoke_navigation(const fixture_t* f, LPARAM pos, UINT key)
{
	if (key) {
		const unsigned scan = key == VK_RETURN ? ENTER_SCAN : 0x39u;
		key_message(f, key, scan, 0);
		key_message(f, key, scan, 0xc0000000u);
	} else {
		SendMessageW(f->window, WM_MOUSEMOVE, 0, pos);
		SendMessageW(f->window, WM_LBUTTONDOWN, MK_LBUTTON, pos);
		SendMessageW(f->window, WM_LBUTTONUP, 0, pos);
	}
	int status = xuiProxyXgePumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT});
	return status == XUI_OK ? xuiDispatchPendingEvents(f->context) : status;
}

static _Thread_local struct {
	DWORD rename_error, swap_error, terminal_error;
	HANDLE handle;
	int armed, moved, replace, swapped;
} active_rename;

static BOOL WINAPI rename_during_find(HANDLE handle, LPWIN32_FIND_DATAW data)
{
	BOOL found = FindNextFileW(handle, data);
	DWORD error = GetLastError();
	if (active_rename.armed) {
		if (!active_rename.handle && found && !wcscmp(data->cFileName, L"" REPLACEMENT)) {
			active_rename.handle = handle;
			active_rename.moved = !!MoveFileExW(L"" CHILD, L"" MOVED, 0);
			if (!active_rename.moved) active_rename.rename_error = GetLastError();
			if (active_rename.moved && active_rename.replace) {
				active_rename.swapped = !!MoveFileExW(L"" SWAP, L"" CHILD, 0);
				if (!active_rename.swapped) active_rename.swap_error = GetLastError();
			}
		} else if (active_rename.handle == handle && !found) {
			active_rename.terminal_error = error;
		}
	}
	SetLastError(error);
	return found;
}

/* Intercept only the SDK's FindNextFileW import; the find and rename are both real. */
static ULONG_PTR* find_next_import(void)
{
	BYTE* base = (BYTE*)GetModuleHandleW(L"xge.dll");
	const IMAGE_DOS_HEADER* dos = (const IMAGE_DOS_HEADER*)base;
	if (!dos || dos->e_magic != IMAGE_DOS_SIGNATURE) return NULL;
	const IMAGE_NT_HEADERS* pe = (const IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
	if (pe->Signature != IMAGE_NT_SIGNATURE) return NULL;
	DWORD imports = pe->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
	if (!imports) return NULL;
	const IMAGE_IMPORT_DESCRIPTOR* dll = (const IMAGE_IMPORT_DESCRIPTOR*)(base + imports);
	for (; dll->Name; ++dll) {
		if (!dll->OriginalFirstThunk || !dll->FirstThunk) continue;
		const IMAGE_THUNK_DATA* name = (const IMAGE_THUNK_DATA*)(base + dll->OriginalFirstThunk);
		IMAGE_THUNK_DATA* slot = (IMAGE_THUNK_DATA*)(base + dll->FirstThunk);
		for (; name->u1.AddressOfData; ++name, ++slot) {
			if (IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal)) continue;
			const IMAGE_IMPORT_BY_NAME* entry = (const IMAGE_IMPORT_BY_NAME*)(base + name->u1.AddressOfData);
			if (!strcmp((const char*)entry->Name, "FindNextFileW")) return &slot->u1.Function;
		}
	}
	return NULL;
}

static int set_find_next_import(ULONG_PTR* slot, ULONG_PTR value)
{
	DWORD protection, ignored;
	if (!VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &protection)) return 0;
	InterlockedExchangePointer((PVOID volatile*)slot, (PVOID)value);
	return !!VirtualProtect(slot, sizeof(*slot), protection, &ignored);
}

typedef struct find_reentry_t {
	const fixture_t* fixture;
	xui_file_dialog* dialog;
	result_t* result;
	enum find_reentry action;
	DWORD thread, fired_thread;
	int nested_status;
} find_reentry_t;

static _Thread_local find_reentry_t* find_reentry;

static BOOL WINAPI reenter_during_find(HANDLE handle, LPWIN32_FIND_DATAW data)
{
	BOOL found = FindNextFileW(handle, data);
	DWORD error = GetLastError();
	find_reentry_t* probe = find_reentry;
	if (probe && !probe->fired_thread && found && !wcscmp(data->cFileName, L"" REPLACEMENT)) {
		probe->fired_thread = GetCurrentThreadId();
		if (probe->action == FIND_CLOSE) {
			probe->nested_status = xuiFileDialogSetOpen(*probe->dialog, 0);
		} else if (probe->action == FIND_NEW_SESSION) {
			const xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = SWAP,
				.sFileName = SAVE_NAME, .onResult = on_result, .pResultUser = probe->result, .bModal = 1};
			probe->nested_status = xuiFileDialogShow(probe->fixture->context, probe->dialog, &desc);
		} else {
			probe->nested_status = xuiFileDialogSetDirectory(*probe->dialog, SWAP);
			if (probe->nested_status == XUI_OK)
				probe->nested_status = xuiFileDialogSelectIndex(*probe->dialog, 0);
			if (probe->action == FIND_NAVIGATE_FAIL || probe->action == FIND_DIRECT_FAIL) {
				/* The OS produced a real item; only this obsolete completion is faulted. */
				found = FALSE;
				error = ERROR_ACCESS_DENIED;
			}
		}
	}
	SetLastError(error);
	return found;
}

static void count_error(xui_context context, const xui_error_info_t* error, void* user)
{
	(void)context;
	(void)error;
	++*(int*)user;
}

static void active_find_reentry(const fixture_t* f, enum find_reentry action)
{
	const char* label = action == FIND_CLOSE ? "close" : action == FIND_NEW_SESSION ? "new session" :
		action == FIND_NAVIGATE_FAIL ? "navigate + obsolete toolbar error" :
		action == FIND_DIRECT_FAIL ? "navigate + obsolete API error" : "navigate";
	xui_file_dialog dialog = NULL;
	result_t log = {0}, new_log = {0}, obsolete_log = {0};
	find_reentry_t probe = {.fixture = f, .dialog = &dialog, .result = &new_log, .action = action,
		.thread = GetCurrentThreadId(), .nested_status = XUI_ERROR_INVALID_STATE};
	const xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = CHILD,
		.sFileName = DRAFT, .sFilter = "Text|*.txt", .onResult = on_result, .pResultUser = &log};
	const xui_file_dialog_desc_t obsolete = {.iSize = sizeof(obsolete), .sInitialDir = CHILD,
		.sFileName = "obsolete", .onResult = on_result, .pResultUser = &obsolete_log, .bModal = 1};
	ULONG_PTR* slot = NULL;
	ULONG_PTR original = 0;
	int old_file = 0, replacement = 0, swap_dir = 0, marker = 0, error_hook = 0, errors = 0;
	REQUIRE((old_file = create_empty_file(CHILD "\\" OLD_NAME)));
	REQUIRE((swap_dir = !!CreateDirectoryA(SWAP, NULL)) && (marker = create_empty_file(SWAP "\\" SWAP_NAME)));
	REQUIRE(OK(xuiSaveFileDialog(f->context, &dialog, &desc)) && OK(xuiLayout(f->context)));
	xui_widget list = xuiFileDialogGetFileListWidget(dialog);
	xui_widget address = xuiFileDialogGetPathInputWidget(dialog);
	xui_widget name = xuiFileDialogGetNameInputWidget(dialog);
	xui_widget button = xuiFileDialogGetRefreshButtonWidget(dialog);
	xui_rect_t rect = xuiWidgetGetWorldRect(button);
	int x = (int)(rect.fX + rect.fW / 2), y = (int)(rect.fY + rect.fH / 2);
	REQUIRE(xuiHitTest(f->context, x, y, 0) == button && xuiFileDialogGetEntryCount(dialog) == 1);
	REQUIRE(OK(xuiFileDialogSelectIndex(dialog, 0)) && xuiListViewGetSelected(list) == 0);
	REQUIRE((replacement = create_empty_file(CHILD "\\" REPLACEMENT)));
	if (action == FIND_NEW_SESSION) REQUIRE(OK(xuiFileDialogSetOpen(dialog, 0)));
	REQUIRE((error_hook = OK(xuiSetErrorCallback(f->context, count_error, &errors))));
	REQUIRE((slot = find_next_import()) != NULL);
	original = *slot;
	REQUIRE(set_find_next_import(slot, (ULONG_PTR)reenter_during_find));
	find_reentry = &probe;
	int status = action == FIND_NEW_SESSION ? xuiFileDialogShow(f->context, &dialog, &obsolete) :
		action == FIND_DIRECT_FAIL ? xuiFileDialogRefresh(dialog) : invoke_navigation(f, MAKELPARAM(x, y), 0);
	find_reentry = NULL;
	REQUIRE(set_find_next_import(slot, original));
	original = 0;
	int runtime_error = xrtGetError() != NULL;
	xrtClearError();
	int tip = visible_folder_tip(f, NULL);
	int rows = xuiFileDialogGetEntryCount(dialog);
	const char* first = xuiFileDialogGetEntryName(dialog, 0);
	printf("Find re-entry %s: same_thread=%d nested=%d outer=%d open=%d dir='%s' rows=%d first='%s' "
		"selected=%d result_callbacks=%d errors=%d runtime_error=%d tip=%d\n", label,
		probe.fired_thread == probe.thread, probe.nested_status, status, xuiFileDialogIsOpen(dialog),
		xuiFileDialogGetDirectory(dialog), rows, first ? first : "", xuiListViewGetSelected(list),
		log.count + new_log.count + obsolete_log.count, errors, runtime_error, tip);
	REQUIRE(probe.fired_thread == probe.thread && OK(probe.nested_status));
	CHECK(OK(status) && !errors && !runtime_error && !tip && !xuiInputGetError(address));
	CHECK(xuiFileDialogIsOpen(dialog) == (action != FIND_CLOSE) &&
		xuiFileDialogGetResult(dialog) == XUI_FILE_DIALOG_RESULT_NONE && !xuiFileDialogGetResultPath(dialog)[0] &&
		!log.count && !new_log.count && !obsolete_log.count);
	const char* expected_dir = action == FIND_CLOSE ? CHILD : SWAP;
	CHECK(!strcmp(xuiFileDialogGetDirectory(dialog), expected_dir) && !strcmp(xuiInputGetText(address), expected_dir));
	CHECK(rows == 1 && first && !strcmp(first, action == FIND_CLOSE ? OLD_NAME : SWAP_NAME));
	CHECK(xuiListViewGetSelected(list) == (action == FIND_NEW_SESSION ? -1 : 0));
	if (action == FIND_NEW_SESSION) {
		CHECK(!strcmp(xuiInputGetText(name), SAVE_NAME));
		CHECK(OK(xuiFileDialogCommit(dialog)) && new_log.count == 1 && new_log.code == XUI_FILE_DIALOG_RESULT_OK &&
			!strcmp(new_log.path, SWAP "\\" SAVE_NAME ".txt") && !log.count && !obsolete_log.count && !errors);
	} else if (action == FIND_CLOSE) {
		CHECK(OK(xuiFileDialogShow(f->context, &dialog, NULL)) && pending(dialog, &log));
		CHECK(OK(xuiFileDialogRefresh(dialog)) && xuiFileDialogGetEntryCount(dialog) == 2);
	}
cleanup:
	find_reentry = NULL;
	if (original) CHECK(set_find_next_import(slot, original));
	if (error_hook) CHECK(OK(xuiSetErrorCallback(f->context, NULL, NULL)));
	if (dialog) CHECK(OK(xuiFileDialogDestroyChecked(dialog)));
	if (marker) CHECK(DeleteFileA(SWAP "\\" SWAP_NAME));
	if (swap_dir) CHECK(RemoveDirectoryA(SWAP));
	if (replacement) CHECK(DeleteFileA(CHILD "\\" REPLACEMENT));
	if (old_file) CHECK(DeleteFileA(CHILD "\\" OLD_NAME));
}

static void active_directory_rename(const fixture_t* f, int navigate, int replace)
{
	xui_file_dialog dialog = NULL;
	result_t log = {0};
	ULONG_PTR* slot = NULL;
	ULONG_PTR original = 0;
	int owns_old = 0, owns_new = 0, owns_swap = 0, owns_marker = 0;
	const char* start = navigate ? FIXTURE : CHILD;
	const char* initial_row = navigate ? "child" : OLD_NAME;
	const xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = start,
		.sFileName = DRAFT, .sFilter = "Text|*.txt", .onResult = on_result, .pResultUser = &log};
	memset(&active_rename, 0, sizeof(active_rename));
	active_rename.replace = replace;
	REQUIRE((owns_old = create_empty_file(CHILD "\\" OLD_NAME)));
	REQUIRE(OK(xuiSaveFileDialog(f->context, &dialog, &desc)) && OK(xuiLayout(f->context)));
	xui_widget list = xuiFileDialogGetFileListWidget(dialog);
	xui_widget address = xuiFileDialogGetPathInputWidget(dialog);
	xui_widget name = xuiFileDialogGetNameInputWidget(dialog);
	xui_widget button = xuiFileDialogGetRefreshButtonWidget(dialog);
	xui_rect_t rect = xuiWidgetGetWorldRect(button);
	int x = (int)(rect.fX + rect.fW / 2), y = (int)(rect.fY + rect.fH / 2);
	LPARAM pos = MAKELPARAM(x, y);
	REQUIRE(xuiFileDialogGetEntryCount(dialog) == 1 && !strcmp(xuiFileDialogGetEntryName(dialog, 0), initial_row));
	REQUIRE(OK(xuiFileDialogSelectIndex(dialog, 0)) && xuiListViewGetSelected(list) == 0);
	REQUIRE(OK(xuiInputSetText(name, DRAFT)) && xuiHitTest(f->context, x, y, 0) == button);
	REQUIRE((owns_new = create_empty_file(CHILD "\\" REPLACEMENT)));
	if (replace) {
		REQUIRE((owns_swap = !!CreateDirectoryA(SWAP, NULL)));
		REQUIRE((owns_marker = create_empty_file(SWAP "\\" SWAP_NAME)));
	}
	REQUIRE((slot = find_next_import()) != NULL);
	original = *slot;
	REQUIRE(set_find_next_import(slot, (ULONG_PTR)rename_during_find));
	active_rename.armed = 1;
	int status = navigate ? xuiFileDialogSetDirectory(dialog, CHILD) : invoke_navigation(f, pos, 0);
	active_rename.armed = 0;
	REQUIRE(set_find_next_import(slot, original));
	original = 0;
	int runtime_error = xrtGetError() != NULL;
	xrtClearError();
	int tip = visible_folder_tip(f, CHILD);
	int rows = xuiFileDialogGetEntryCount(dialog);
	int stale = 0;
	for (int i = 0; i < rows; ++i)
		if (!strcmp(xuiFileDialogGetEntryName(dialog, i), REPLACEMENT)) stale = 1;
	printf("Active rename %s %s: moved=%d rename_error=%lu swapped=%d swap_error=%lu find_end=%lu "
		"status=%d rows=%d stale=%d tip=%d runtime_error=%d\n",
		replace ? "replacement" : "vanished", navigate ? "SetDirectory" : "Refresh",
		active_rename.moved, active_rename.rename_error, active_rename.swapped, active_rename.swap_error,
		active_rename.terminal_error, status, rows, stale, tip, runtime_error);
	REQUIRE(active_rename.moved && active_rename.swapped == replace &&
		active_rename.terminal_error == ERROR_NO_MORE_FILES);
	CHECK(GetFileAttributesA(MOVED "\\" REPLACEMENT) != INVALID_FILE_ATTRIBUTES);
	CHECK(replace ? GetFileAttributesA(CHILD "\\" SWAP_NAME) != INVALID_FILE_ATTRIBUTES &&
		GetFileAttributesA(CHILD "\\" REPLACEMENT) == INVALID_FILE_ATTRIBUTES :
		GetFileAttributesA(CHILD) == INVALID_FILE_ATTRIBUTES);
	CHECK(status == (navigate ? (replace ? XUI_ERROR_BACKEND_FAILED : XUI_ERROR_FILE_NOT_FOUND) : XUI_OK) &&
		!runtime_error);
	CHECK(tip == !navigate);
	CHECK(pending(dialog, &log) && !strcmp(xuiFileDialogGetDirectory(dialog), start) &&
		!strcmp(xuiInputGetText(address), start));
	CHECK(!stale && rows == 1 && !strcmp(xuiFileDialogGetEntryName(dialog, 0), initial_row));
	CHECK(xuiListViewGetSelected(list) == 0 && !strcmp(xuiInputGetText(name), DRAFT));

	if (!replace) {
		REQUIRE(MoveFileExA(MOVED, CHILD, 0));
		active_rename.moved = 0;
	}
	int retry = navigate ? xuiFileDialogSetDirectory(dialog, CHILD) : invoke_navigation(f, pos, 0);
	printf("Active rename %s %s retry: status=%d rows=%d first=%s\n",
		replace ? "replacement" : "vanished", navigate ? "SetDirectory" : "Refresh",
		retry, xuiFileDialogGetEntryCount(dialog), xuiFileDialogGetEntryName(dialog, 0));
	CHECK(retry == XUI_OK && pending(dialog, &log) && !visible_folder_tip(f, NULL) &&
		!strcmp(xuiFileDialogGetDirectory(dialog), CHILD) && !strcmp(xuiInputGetText(address), CHILD));
	if (replace) {
		CHECK(xuiFileDialogGetEntryCount(dialog) == 1 && !strcmp(xuiFileDialogGetEntryName(dialog, 0), SWAP_NAME));
	} else {
		CHECK(xuiFileDialogGetEntryCount(dialog) == 2 && !strcmp(xuiFileDialogGetEntryName(dialog, 0), OLD_NAME) &&
			!strcmp(xuiFileDialogGetEntryName(dialog, 1), REPLACEMENT));
	}
	CHECK(!strcmp(xuiInputGetText(name), DRAFT));
cleanup:
	active_rename.armed = 0;
	if (original) CHECK(set_find_next_import(slot, original));
	if (dialog) xuiFileDialogDestroy(dialog);
	if (owns_marker) CHECK(DeleteFileA(active_rename.swapped ? CHILD "\\" SWAP_NAME : SWAP "\\" SWAP_NAME));
	if (owns_swap) CHECK(RemoveDirectoryA(active_rename.swapped ? CHILD : SWAP));
	if (owns_new) CHECK(DeleteFileA(active_rename.moved ? MOVED "\\" REPLACEMENT : CHILD "\\" REPLACEMENT));
	if (owns_old) CHECK(DeleteFileA(active_rename.moved ? MOVED "\\" OLD_NAME : CHILD "\\" OLD_NAME));
	if (active_rename.moved) CHECK(MoveFileExA(MOVED, CHILD, 0));
}

static void unavailable_selected_folder(const fixture_t* f, int save)
{
	xui_file_dialog dialog = NULL;
	result_t log = {0};
	directory_denial_t denial = {.handle = INVALID_HANDLE_VALUE};
	int moved = 0, owns_file = 0;
	const xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = FIXTURE,
		.sFileName = DRAFT, .sFilter = "Text|*.txt|All|*.*", .onResult = on_result, .pResultUser = &log};

	REQUIRE((owns_file = create_empty_file(CHILD "\\" OLD_NAME)));
	REQUIRE(OK(save ? xuiSaveFileDialog(f->context, &dialog, &desc) :
		xuiOpenFileDialog(f->context, &dialog, &desc)) && OK(xuiLayout(f->context)));
	xui_widget list = xuiFileDialogGetFileListWidget(dialog);
	xui_widget name = xuiFileDialogGetNameInputWidget(dialog);
	xui_widget address = xuiFileDialogGetPathInputWidget(dialog);
	xui_widget button = xuiFileDialogGetOkButtonWidget(dialog);
	REQUIRE(xuiFileDialogGetEntryCount(dialog) == 1 && xuiFileDialogEntryIsDir(dialog, 0));
	REQUIRE(tab_to(f, list) && tap(f, VK_DOWN, 0x150) && xuiListViewGetSelected(list) == 0);
	REQUIRE(!strcmp(xuiInputGetText(name), save ? DRAFT : "child"));
	xui_rect_t rect = xuiWidgetGetWorldRect(button);
	int x = (int)(rect.fX + rect.fW / 2), y = (int)(rect.fY + rect.fH / 2);
	LPARAM pos = MAKELPARAM(x, y);
	REQUIRE(xuiHitTest(f->context, x, y, 0) == button);
	if (save) {
		REQUIRE(tab_to(f, button));
		REQUIRE(deny_listing(&denial, CHILD, CHILD "\\*"));
	} else {
		REQUIRE((moved = !!MoveFileExA(CHILD, MOVED, 0)));
		REQUIRE(GetFileAttributesA(CHILD) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND);
	}

	int api = xuiFileDialogCommit(dialog);
	xrtClearError();
	CHECK(api == (save ? XUI_ERROR_BACKEND_FAILED : XUI_ERROR_FILE_NOT_FOUND) && !visible_folder_tip(f, NULL));
	int dispatched = invoke_navigation(f, pos, save ? VK_SPACE : 0);
	int runtime_error = xrtGetError() != NULL;
	xrtClearError();
	int feedback = visible_folder_tip(f, CHILD);
	printf("Selected folder %s: api=%d dispatch=%d xrt_error=%d tip=%d selected=%d result=%d callbacks=%d\n",
		save ? "Save/ACL" : "Open/rename", api, dispatched, runtime_error, feedback,
		xuiListViewGetSelected(list), xuiFileDialogGetResult(dialog), log.count);
	CHECK(dispatched == XUI_OK && !runtime_error);
	CHECK(feedback);
	CHECK(pending(dialog, &log) && !strcmp(xuiFileDialogGetDirectory(dialog), FIXTURE) &&
		!strcmp(xuiInputGetText(address), FIXTURE) && !xuiWidgetGetVisible(address) && !xuiInputGetError(address) &&
		!strcmp(xuiInputGetText(name), save ? DRAFT : "child") && !xuiInputGetError(name) &&
		xuiListViewGetSelected(list) == 0 && xuiFileDialogGetEntryCount(dialog) == 1 &&
		!strcmp(xuiFileDialogGetEntryName(dialog, 0), "child"));

	REQUIRE(restore_listing(&denial));
	if (moved) {
		REQUIRE(MoveFileExA(MOVED, CHILD, 0));
		moved = 0;
	}
	CHECK(invoke_navigation(f, pos, save ? VK_SPACE : 0) == XUI_OK);
	CHECK(!visible_folder_tip(f, NULL));
	REQUIRE(pending(dialog, &log) && !strcmp(xuiFileDialogGetDirectory(dialog), CHILD) &&
		!strcmp(xuiInputGetText(address), CHILD) && !strcmp(xuiInputGetText(name), save ? DRAFT : "") &&
		xuiListViewGetSelected(list) == -1 && xuiFileDialogGetEntryCount(dialog) == 1 &&
		!strcmp(xuiFileDialogGetEntryName(dialog, 0), OLD_NAME));
	if (save) {
		REQUIRE(tab_to(f, name));
	} else {
		REQUIRE(tab_to(f, list) && tap(f, VK_DOWN, 0x150) && xuiListViewGetSelected(list) == 0);
	}
	CHECK(tap(f, VK_RETURN, ENTER_SCAN));
	CHECK(!xuiFileDialogIsOpen(dialog) && log.count == 1 && log.code == XUI_FILE_DIALOG_RESULT_OK &&
		!strcmp(log.path, save ? CHILD "\\" DRAFT ".txt" : CHILD "\\" OLD_NAME) &&
		!strcmp(xuiFileDialogGetResultPath(dialog), log.path));
cleanup:
	close_denial(&denial);
	if (dialog) xuiFileDialogDestroy(dialog);
	if (owns_file) CHECK(DeleteFileA(moved ? MOVED "\\" OLD_NAME : CHILD "\\" OLD_NAME));
	if (moved) CHECK(MoveFileExA(MOVED, CHILD, 0));
}

static void unavailable_navigation_target(const fixture_t* f, enum navigation_failure failure)
{
	xui_file_dialog dialog = NULL;
	result_t log = {0};
	directory_denial_t denial = {.handle = INVALID_HANDLE_VALUE};
	int moved = 0, owns_file = 0, owns_new = 0;
	int breadcrumb = failure == DENIED_BREADCRUMB;
	int up = failure == DENIED_UP || breadcrumb, missing = failure == MISSING_REFRESH;
	const char* action = breadcrumb ? "Breadcrumb" : up ? "Up" : "Refresh";
	const char* target = up ? FIXTURE : CHILD;
	const char* replacement = up ? FIXTURE "\\" REPLACEMENT : CHILD "\\" REPLACEMENT;

	REQUIRE((owns_file = create_empty_file(CHILD "\\" OLD_NAME)));
	const xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = CHILD,
		.sFileName = DRAFT, .sFilter = "Text|*.txt|All|*.*", .onResult = on_result, .pResultUser = &log};
	REQUIRE(OK(xuiSaveFileDialog(f->context, &dialog, &desc)) && OK(xuiLayout(f->context)));
	xui_widget button = breadcrumb ? xuiFileDialogGetPathBreadcrumbWidget(dialog) :
		up ? xuiFileDialogGetUpButtonWidget(dialog) : xuiFileDialogGetRefreshButtonWidget(dialog);
	xui_widget list = xuiFileDialogGetFileListWidget(dialog);
	xui_widget address = xuiFileDialogGetPathInputWidget(dialog);
	xui_widget name = xuiFileDialogGetNameInputWidget(dialog);
	REQUIRE(xuiFileDialogGetEntryCount(dialog) == 1 && !strcmp(xuiFileDialogGetEntryName(dialog, 0), OLD_NAME));
	REQUIRE(OK(xuiFileDialogSelectIndex(dialog, 0)) && xuiListViewGetSelected(list) == 0);
	char saved_name[MAX_PATH];
	snprintf(saved_name, sizeof(saved_name), "%s", xuiInputGetText(name));
	xui_rect_t rect = xuiWidgetGetWorldRect(button);
	if (breadcrumb) {
		int i;
		for (i = 0; i < xuiBreadcrumbGetItemCount(button); ++i)
			if (xuiBreadcrumbGetItemValue(button, i) == (int)strlen(FIXTURE)) break;
		REQUIRE(i < xuiBreadcrumbGetItemCount(button) && xuiBreadcrumbGetItemClickable(button, i));
		xui_rect_t item = xuiBreadcrumbGetItemRect(button, i);
		REQUIRE(item.fW > 0 && item.fH > 0);
		rect = (xui_rect_t){rect.fX + item.fX, rect.fY + item.fY, item.fW, item.fH};
	}
	int x = (int)(rect.fX + rect.fW / 2), y = (int)(rect.fY + rect.fH / 2);
	LPARAM pos = MAKELPARAM(x, y);
	REQUIRE(xuiHitTest(f->context, x, y, 0) == button && !visible_folder_tip(f, NULL));
	if (missing) {
		REQUIRE(tab_to(f, button));
		REQUIRE((moved = !!MoveFileExA(CHILD, MOVED, 0)));
		REQUIRE(GetFileAttributesA(CHILD) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND);
	} else {
		REQUIRE(deny_listing(&denial, target, up ? FIXTURE "\\*" : CHILD "\\*"));
	}
	int api = up ? xuiFileDialogGoUp(dialog) : xuiFileDialogRefresh(dialog);
	xrtClearError();
	CHECK(api == (missing ? XUI_ERROR_FILE_NOT_FOUND : XUI_ERROR_BACKEND_FAILED) && !visible_folder_tip(f, NULL));

	int dispatched = invoke_navigation(f, pos, missing ? VK_SPACE : 0);
	int runtime_error = xrtGetError() != NULL;
	xrtClearError();
	int feedback = visible_folder_tip(f, target);
	printf("%s %s: api=%d dispatch=%d xrt_error=%d tip=%d open=%d callbacks=%d\n",
		action, missing ? "missing" : "denied", api, dispatched, runtime_error, feedback,
		xuiFileDialogIsOpen(dialog), log.count);
	CHECK(dispatched == XUI_OK && !runtime_error);
	CHECK(feedback);
	CHECK(pending(dialog, &log) && !strcmp(xuiFileDialogGetDirectory(dialog), CHILD) &&
		!strcmp(xuiInputGetText(address), CHILD) && !xuiInputGetError(address) && !xuiWidgetGetVisible(address) &&
		!strcmp(xuiInputGetText(name), saved_name) && xuiListViewGetSelected(list) == 0 &&
		xuiFileDialogGetEntryCount(dialog) == 1 && !strcmp(xuiFileDialogGetEntryName(dialog, 0), OLD_NAME));

	REQUIRE(restore_listing(&denial));
	if (moved) {
		REQUIRE(MoveFileExA(MOVED, CHILD, 0));
		moved = 0;
	}
	REQUIRE((owns_new = create_empty_file(replacement)));
	int retry = invoke_navigation(f, pos, missing ? VK_SPACE : 0);
	printf("%s %s retry: dispatch=%d entries=%d tip=%d\n", action,
		missing ? "missing" : "denied", retry, xuiFileDialogGetEntryCount(dialog), visible_folder_tip(f, NULL));
	CHECK(retry == XUI_OK && !visible_folder_tip(f, NULL) && pending(dialog, &log) &&
		!strcmp(xuiFileDialogGetDirectory(dialog), target) && !strcmp(xuiInputGetText(address), target) &&
		!strcmp(xuiInputGetText(name), saved_name) && xuiListViewGetSelected(list) == -1 &&
		xuiFileDialogGetEntryCount(dialog) == 2 &&
		!strcmp(xuiFileDialogGetEntryName(dialog, 0), up ? "child" : OLD_NAME) &&
		!strcmp(xuiFileDialogGetEntryName(dialog, 1), REPLACEMENT));
cleanup:
	close_denial(&denial);
	if (dialog) xuiFileDialogDestroy(dialog);
	if (owns_new) CHECK(DeleteFileA(replacement));
	if (owns_file) CHECK(DeleteFileA(moved ? MOVED "\\" OLD_NAME : CHILD "\\" OLD_NAME));
	if (moved) CHECK(MoveFileExA(MOVED, CHILD, 0));
}

static void unavailable_place(const fixture_t* f, int keyboard)
{
	xui_file_dialog dialog = NULL;
	result_t log = {0};
	directory_denial_t denial = {.handle = INVALID_HANDLE_VALUE};
	const DWORD map_flags = DDD_RAW_TARGET_PATH | DDD_NO_BROADCAST_SYSTEM;
	char device[] = "Z:", drive[] = "Z:\\", pattern[] = "Z:\\*", target[MAX_PATH + 4] = "\\??\\";
	int mapped = 0, moved = 0, old_file = 0, new_file = 0;
	DWORD length = GetFullPathNameA(CHILD, MAX_PATH, target + 4, NULL);
	REQUIRE(length > 0 && length < MAX_PATH);
	/* Use an unassigned DOS drive for this test-owned directory only. */
	for (; device[0] >= 'P'; --device[0]) {
		char existing[MAX_PATH];
		if (!QueryDosDeviceA(device, existing, MAX_PATH) && GetLastError() == ERROR_FILE_NOT_FOUND &&
		    !(GetLogicalDrives() & (1u << (device[0] - 'A'))) &&
		    DefineDosDeviceA(map_flags, device, target)) { mapped = 1; break; }
	}
	REQUIRE(mapped);
	drive[0] = pattern[0] = device[0];
	const DWORD attributes = GetFileAttributesA(drive);
	REQUIRE(attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY));
	REQUIRE((old_file = create_empty_file(FIXTURE "\\" OLD_NAME)) &&
		(new_file = create_empty_file(CHILD "\\" REPLACEMENT)) && open_save(f, &dialog, &log));
	xui_widget places = xuiFileDialogGetRootListWidget(dialog);
	xui_widget list = xuiFileDialogGetFileListWidget(dialog);
	xui_widget name = xuiFileDialogGetNameInputWidget(dialog);
	xui_widget address = xuiFileDialogGetPathInputWidget(dialog);
	REQUIRE(xuiFileDialogGetEntryCount(dialog) == 2 && !strcmp(xuiFileDialogGetEntryName(dialog, 1), OLD_NAME) &&
		OK(xuiFileDialogSelectIndex(dialog, 1)) && xuiListViewGetSelected(list) == 1);
	char saved_name[MAX_PATH];
	snprintf(saved_name, sizeof(saved_name), "%s", xuiInputGetText(name));
	int row = -1, id = -1;
	for (int i = 0; i < xuiTreeViewGetVisibleCount(places); ++i) {
		const xui_tree_view_node_t* node = xuiTreeViewGetVisibleNode(places, i);
		if (node && !_stricmp(node->sText, drive)) { row = i; id = node->iId; break; }
	}
	REQUIRE(id >= 0 && xuiTreeViewGetSelected(places) == -1 && OK(xuiTreeViewEnsureVisible(places, id)));
	xui_rect_t world = xuiWidgetGetWorldRect(places);
	xui_rect_t item = xuiTreeViewGetItemRect(places, row);
	int x = (int)(world.fX + item.fX + item.fW / 2), y = (int)(world.fY + item.fY + item.fH / 2);
	LPARAM pos = MAKELPARAM(x, y);
	if (keyboard) {
		REQUIRE(tab_to(f, places) && OK(xuiTreeViewSetSelected(places, id)));
		REQUIRE((moved = !!MoveFileExA(CHILD, MOVED, 0)) && GetFileAttributesA(drive) == INVALID_FILE_ATTRIBUTES);
	} else {
		REQUIRE(xuiTreeViewGetItemAt(places, (float)x - world.fX, (float)y - world.fY) == row);
		REQUIRE(deny_listing(&denial, CHILD, pattern));
	}
	int direct = xuiFileDialogSetDirectory(dialog, drive);
	CHECK(direct == (keyboard ? XUI_ERROR_FILE_NOT_FOUND : XUI_ERROR_BACKEND_FAILED));
	xrtClearError();
	REQUIRE(!visible_folder_tip(f, NULL));
	int dispatched = invoke_navigation(f, pos, keyboard ? VK_RETURN : 0);
	int runtime_error = xrtGetError() != NULL;
	xrtClearError();
	int feedback = visible_folder_tip(f, drive);
	printf("Places %s: api=%d dispatch=%d xrt_error=%d tip=%d selected=%d focus_row=%d\n",
		keyboard ? "missing" : "denied", direct, dispatched, runtime_error, feedback,
		xuiTreeViewGetSelected(places), xuiTreeViewGetFocusIndex(places));
	CHECK(dispatched == XUI_OK && !runtime_error && feedback);
	CHECK(xuiGetFocusWidget(f->context) == places && xuiTreeViewGetSelected(places) == -1 &&
		xuiTreeViewGetFocusIndex(places) == row);
	CHECK(pending(dialog, &log) && !strcmp(xuiFileDialogGetDirectory(dialog), FIXTURE) &&
		!strcmp(xuiInputGetText(address), FIXTURE) && !xuiInputGetError(address) && !xuiWidgetGetVisible(address) &&
		!strcmp(xuiInputGetText(name), saved_name) && xuiListViewGetSelected(list) == 1 &&
		xuiFileDialogGetEntryCount(dialog) == 2 && !strcmp(xuiFileDialogGetEntryName(dialog, 1), OLD_NAME));

	REQUIRE(restore_listing(&denial));
	if (moved) { REQUIRE(MoveFileExA(MOVED, CHILD, 0)); moved = 0; }
	int retry = invoke_navigation(f, pos, keyboard ? VK_RETURN : 0);
	printf("Places %s retry: dispatch=%d entries=%d tip=%d\n", keyboard ? "missing" : "denied",
		retry, xuiFileDialogGetEntryCount(dialog), visible_folder_tip(f, NULL));
	CHECK(retry == XUI_OK && pending(dialog, &log) && !visible_folder_tip(f, NULL) &&
		!strcmp(xuiFileDialogGetDirectory(dialog), drive) && !strcmp(xuiInputGetText(address), drive) &&
		xuiTreeViewGetSelected(places) == id && xuiGetFocusWidget(f->context) == places &&
		!strcmp(xuiInputGetText(name), saved_name) && xuiListViewGetSelected(list) == -1 &&
		xuiFileDialogGetEntryCount(dialog) == 1 && !strcmp(xuiFileDialogGetEntryName(dialog, 0), REPLACEMENT));
cleanup:
	close_denial(&denial);
	if (dialog) xuiFileDialogDestroy(dialog);
	if (mapped) CHECK(DefineDosDeviceA(map_flags | DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE, device, target));
	if (old_file) CHECK(DeleteFileA(FIXTURE "\\" OLD_NAME));
	if (new_file) CHECK(DeleteFileA(moved ? MOVED "\\" REPLACEMENT : CHILD "\\" REPLACEMENT));
	if (moved) CHECK(MoveFileExA(MOVED, CHILD, 0));
}

static void reopen_name(const fixture_t* f, int mode)
{
	xui_file_dialog dialog = NULL;
	result_t log = {0};
	int save = mode == XUI_FILE_DIALOG_MODE_SAVE_FILE;
	const char* replacement = save ? SAVE_NAME : REPLACEMENT;
	const char* expected = save ? CHILD "\\" SAVE_NAME ".txt" : CHILD "\\" REPLACEMENT;
	const xui_file_dialog_desc_t initial = {.iSize = sizeof(initial), .iMode = mode, .bModal = 1,
		.sInitialDir = CHILD, .sFilter = "Text|*.txt", .onResult = on_result, .pResultUser = &log};
	const xui_file_dialog_desc_t reuse = {.iSize = sizeof(reuse), .iMode = mode, .bModal = 1,
		.sFileName = replacement, .onResult = on_result, .pResultUser = &log};
	REQUIRE(OK(xuiFileDialogShow(f->context, &dialog, &initial)) && OK(xuiLayout(f->context)));
	xui_widget list = xuiFileDialogGetFileListWidget(dialog);
	xui_widget name = xuiFileDialogGetNameInputWidget(dialog);
	xui_widget window = xuiFileDialogGetWindowWidget(dialog);
	REQUIRE(xuiFileDialogGetEntryCount(dialog) == 2 && !strcmp(xuiFileDialogGetEntryName(dialog, 0), OLD_NAME));
	REQUIRE(tab_to(f, list) && tap(f, VK_DOWN, 0x150));
	REQUIRE(xuiListViewGetSelected(list) == 0 && !strcmp(xuiInputGetText(name), OLD_NAME));
	REQUIRE(OK(xuiFileDialogSetOpen(dialog, 0)) && OK(xuiFileDialogShow(f->context, &dialog, NULL)));
	CHECK(pending(dialog, &log) && xuiFileDialogGetWindowWidget(dialog) == window &&
		xuiListViewGetSelected(list) == 0 && !strcmp(xuiInputGetText(name), OLD_NAME));
	REQUIRE(OK(xuiFileDialogSetOpen(dialog, 0)) && OK(xuiFileDialogShow(f->context, &dialog, &reuse)) &&
		OK(xuiLayout(f->context)));
	CHECK(pending(dialog, &log) && xuiFileDialogGetWindowWidget(dialog) == window &&
		!strcmp(xuiFileDialogGetDirectory(dialog), CHILD) && !strcmp(xuiInputGetText(name), replacement));
	CHECK(xuiGetFocusWidget(f->context) == (save ? name : list));
	int selected = xuiListViewGetSelected(list);
	CHECK(selected == -1);
	REQUIRE(tab_to(f, name) && tap(f, VK_RETURN, ENTER_SCAN));
	xui_msgbox overwrite = xuiFileDialogGetOverwriteMsgBox(dialog);
	printf("reopen %s with '%s': selected=%d overwrite=%d callbacks=%d path='%s'\n",
		save ? "Save" : "Open", replacement, selected, overwrite && xuiMsgBoxIsOpen(overwrite), log.count, log.path);
	CHECK(!xuiFileDialogIsOpen(dialog) && !overwrite && log.count == 1 && log.code == XUI_FILE_DIALOG_RESULT_OK &&
		!strcmp(log.path, expected) && !strcmp(xuiFileDialogGetResultPath(dialog), expected));
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
}

static void reopen_filtered_directory(const fixture_t* f)
{
	xui_file_dialog dialog = NULL;
	result_t log = {0};
	int moved = 0;
	xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .iMode = XUI_FILE_DIALOG_MODE_OPEN_FILE,
		.sInitialDir = CHILD, .sFilter = "All|*.*", .bModal = 1, .onResult = on_result, .pResultUser = &log};
	REQUIRE(OK(xuiFileDialogShow(f->context, &dialog, &desc)) && OK(xuiLayout(f->context)));
	xui_widget window = xuiFileDialogGetWindowWidget(dialog);
	xui_widget list = xuiFileDialogGetFileListWidget(dialog);
	xui_widget name = xuiFileDialogGetNameInputWidget(dialog);
	REQUIRE(OK(xuiFileDialogSelectIndex(dialog, 0)) && OK(xuiFileDialogSetOpen(dialog, 0)));
	desc.sInitialDir = MISSING;
	desc.sFilter = "Binary|*.bin";
	CHECK(xuiFileDialogShow(f->context, &dialog, &desc) == XUI_ERROR_FILE_NOT_FOUND);
	CHECK(!xuiFileDialogIsOpen(dialog) && log.count == 0 && !strcmp(xuiFileDialogGetDirectory(dialog), CHILD) &&
		!strcmp(xuiFileDialogGetFilter(dialog), "*.*") && xuiFileDialogGetEntryCount(dialog) == 2 &&
		xuiListViewGetSelected(list) == 0 && !strcmp(xuiInputGetText(name), OLD_NAME));

	/* The previous location may no longer exist when a new session starts. */
	REQUIRE((moved = !!MoveFileA(CHILD, MOVED)));
	desc.sInitialDir = MOVED;
	desc.sFileName = DRAFT;
	int status = xuiFileDialogShow(f->context, &dialog, &desc);
	printf("reopen filtered after rename: status=%d entries=%d\n", status, xuiFileDialogGetEntryCount(dialog));
	if (!CHECK(OK(status))) goto cleanup;
	REQUIRE(OK(xuiLayout(f->context)));
	CHECK(pending(dialog, &log) && xuiFileDialogGetWindowWidget(dialog) == window &&
		!strcmp(xuiFileDialogGetDirectory(dialog), MOVED) && !strcmp(xuiFileDialogGetFilter(dialog), "*.bin") &&
		xuiFileDialogGetEntryCount(dialog) == 0 && xuiListViewGetSelected(list) == -1 &&
		!strcmp(xuiInputGetText(name), DRAFT) && xuiGetFocusWidget(f->context) == list);
	CHECK(OK(xuiFileDialogSetFilter(dialog, "Text|*.txt")) && xuiFileDialogGetEntryCount(dialog) == 2 &&
		!strcmp(xuiFileDialogGetEntryName(dialog, 0), OLD_NAME));
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
	if (moved) CHECK(MoveFileA(MOVED, CHILD));
}

static void deep_breadcrumb_navigation(const fixture_t* f)
{
	char path[MAX_PATH] = CHILD;
	int created = 0;
	result_t log = {0};
	xui_file_dialog dialog = NULL;
	const xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = path, .bModal = 1,
		.onResult = on_result, .pResultUser = &log};
	size_t end = strlen(path);
	for (; created < XUI_BREADCRUMB_MAX_ITEMS; ++created) {
		int n = snprintf(path + end, sizeof(path) - end, "\\d%02d", created);
		REQUIRE(n > 0 && (size_t)n < sizeof(path) - end && CreateDirectoryA(path, NULL));
		end += (size_t)n;
	}
	REQUIRE(OK(xuiOpenFileDialog(f->context, &dialog, &desc)) && OK(xuiLayout(f->context)));
	xui_widget crumb = xuiFileDialogGetPathBreadcrumbWidget(dialog);
	for (int up = 0; up <= 1; ++up) {
		int index = xuiBreadcrumbGetItemCount(crumb) - 1 - up;
		REQUIRE(index >= 0 && xuiBreadcrumbGetItemClickable(crumb, index));
		xui_rect_t item = xuiBreadcrumbGetItemRect(crumb, index);
		xui_rect_t bar = xuiWidgetGetWorldRect(crumb);
		int x = (int)(bar.fX + item.fX + item.fW / 2), y = (int)(bar.fY + item.fY + item.fH / 2);
		REQUIRE(xuiHitTest(f->context, x, y, 0) == crumb);
		REQUIRE(OK(invoke_navigation(f, MAKELPARAM(x, y), 0)) && OK(xuiLayout(f->context)));
		size_t expected = up ? (size_t)(strrchr(path, '\\') - path) : end;
		const char* current = xuiFileDialogGetDirectory(dialog);
		CHECK(pending(dialog, &log) && strlen(current) == expected && !memcmp(current, path, expected));
	}
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
	path[end] = 0;
	while (created-- > 0) {
		CHECK(RemoveDirectoryA(path));
		*strrchr(path, '\\') = 0;
	}
}

static int frame(void* user)
{
	(void)user;
	int owns_old = 0, owns_replacement = 0;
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
	if (test_directory_scroll) {
		directory_scroll(&f);
	} else if (test_inaccessible) {
		inaccessible_folder(&f, ADDRESS_ENTER);
	} else if (test_inaccessible_row) {
		inaccessible_folder(&f, ROW_ENTER);
		inaccessible_folder(&f, ROW_DOUBLE_CLICK);
	} else if (test_toolbar_failure) {
		unavailable_navigation_target(&f, DENIED_UP);
		unavailable_navigation_target(&f, DENIED_REFRESH);
		unavailable_navigation_target(&f, MISSING_REFRESH);
	} else if (test_places_failure) {
		unavailable_place(&f, 0);
		unavailable_place(&f, 1);
		unavailable_navigation_target(&f, DENIED_BREADCRUMB);
	} else if (test_selected_folder_failure) {
		unavailable_selected_folder(&f, 0);
		unavailable_selected_folder(&f, 1);
	} else if (test_active_rename) {
		active_directory_rename(&f, 0, 0);
		active_directory_rename(&f, 1, 0);
		active_directory_rename(&f, 0, 1);
		active_directory_rename(&f, 1, 1);
	} else if (test_find_reentry) {
		active_find_reentry(&f, FIND_NAVIGATE);
		active_find_reentry(&f, FIND_NAVIGATE_FAIL);
		active_find_reentry(&f, FIND_DIRECT_FAIL);
		active_find_reentry(&f, FIND_CLOSE);
		active_find_reentry(&f, FIND_NEW_SESSION);
	} else {
		retry_address(&f, ENTER_SCAN);
		retry_address(&f, KEYPAD | ENTER_SCAN);
		places_enter(&f);
		selected_place_enter(&f);
		REQUIRE((owns_old = create_empty_file(CHILD "\\" OLD_NAME)));
		REQUIRE((owns_replacement = create_empty_file(CHILD "\\" REPLACEMENT)));
		reopen_name(&f, XUI_FILE_DIALOG_MODE_OPEN_FILE);
		reopen_name(&f, XUI_FILE_DIALOG_MODE_SAVE_FILE);
		reopen_filtered_directory(&f);
		deep_breadcrumb_navigation(&f);
	}
	CHECK(xgeInputEventPendingCount() == 0);
cleanup:
	if (f.context) xuiDestroy(f.context);
	if (owns_replacement) DeleteFileA(CHILD "\\" REPLACEMENT);
	if (owns_old) DeleteFileA(CHILD "\\" OLD_NAME);
	xgeQuit();
	return XGE_OK;
}

int main(int argc, char** argv)
{
	wchar_t name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId()), desktop = NULL;
	int owns_fixture = 0, owns_child = 0, status = 1;
	const xge_desc_t desc = {.sTitle = "FileDialog Win32 navigation Enter audit", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	if (argc == 2 && !strcmp(argv[1], "--inaccessible-address")) test_inaccessible = 1;
	else if (argc == 2 && !strcmp(argv[1], "--inaccessible-row")) test_inaccessible_row = 1;
	else if (argc == 2 && !strcmp(argv[1], "--directory-scroll")) test_directory_scroll = 1;
	else if (argc == 2 && !strcmp(argv[1], "--toolbar-failure")) test_toolbar_failure = 1;
	else if (argc == 2 && !strcmp(argv[1], "--places-failure")) test_places_failure = 1;
	else if (argc == 2 && !strcmp(argv[1], "--selected-folder-failure")) test_selected_folder_failure = 1;
	else if (argc == 2 && !strcmp(argv[1], "--active-rename")) test_active_rename = 1;
	else if (argc == 2 && !strcmp(argv[1], "--find-reentry")) test_find_reentry = 1;
	else if (argc != 1) return 1;
	REQUIRE((owns_fixture = !!CreateDirectoryA(FIXTURE, NULL)));
	REQUIRE((owns_child = !!CreateDirectoryA(CHILD, NULL)));
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-FileDialog-Nav-%lu", GetCurrentProcessId());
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
	if (owns_child) RemoveDirectoryA(CHILD);
	if (owns_fixture) RemoveDirectoryA(FIXTURE);
	printf("FileDialog Win32 %s: %d checks, %d failures; frame=%d status=%d\n",
		test_directory_scroll ? "directory scroll" : test_inaccessible ? "inaccessible address" :
		test_inaccessible_row ? "inaccessible row" : test_toolbar_failure ? "toolbar failure" :
		test_places_failure ? "Places and breadcrumb failure" :
		test_selected_folder_failure ? "selected folder failure" : test_active_rename ? "active rename" :
		test_find_reentry ? "find re-entry" : "navigation Enter",
		checks, failures, ran, status);
	return setup_failure || status != XGE_OK || !ran ? 1 : failures ? 2 : 0;
}
