#include "xge.h"
#include "xui_test_proxy.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define FIXTURE "file_dialog_address_shortcut_fixture"
#define CHILD FIXTURE "\\child"

enum { WIDTH = 900, HEIGHT = 620 };

typedef struct {
	HWND window;
	xui_context context;
} fixture_t;

typedef struct {
	int count, code;
} result_t;

static int checks, failures, setup_failure, ran;

#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr) (++checks, (expr) ? 1 : (++failures, fprintf(stderr, "line %d: %s\n", __LINE__, #expr), 0))
#define REQUIRE(expr) do { if (!CHECK(expr)) { setup_failure = 1; goto cleanup; } } while (0)

static void on_result(xui_file_dialog dialog, int code, const char* path, void* user)
{
	result_t* log = user;
	(void)dialog;
	(void)path;
	++log->count;
	log->code = code;
}

static int pump(const fixture_t* f)
{
	int status = xuiProxyXgePumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT});
	if (status == XUI_OK) status = xuiDispatchPendingEvents(f->context);
	if (status != XUI_OK) fprintf(stderr, "input pump: %d\n", status);
	return status == XUI_OK;
}

static int tap(const fixture_t* f, UINT vk, unsigned scan)
{
	LPARAM key = (LPARAM)((scan << 16) | 1u);
	SendMessageW(f->window, WM_KEYDOWN, vk, key);
	SendMessageW(f->window, WM_KEYUP, vk, key | (LPARAM)0xc0000000u);
	return pump(f);
}

static int shortcut(const fixture_t* f, int alt)
{
	BYTE saved[256], state[256];
	if (!GetKeyboardState(saved)) return 0;
	memcpy(state, saved, sizeof(state));
	UINT mod = alt ? VK_MENU : VK_CONTROL;
	state[mod] = state[alt ? VK_LMENU : VK_LCONTROL] = 0x80;
	if (!SetKeyboardState(state)) return 0;
	UINT down = alt ? WM_SYSKEYDOWN : WM_KEYDOWN;
	UINT up = alt ? WM_SYSKEYUP : WM_KEYUP;
	LPARAM modifier = alt ? 0x20380001u : 0x001d0001u;
	LPARAM key = alt ? 0x20200001u : 0x00260001u;
	SendMessageW(f->window, down, mod, modifier);
	SendMessageW(f->window, down, alt ? 'D' : 'L', key);
	/* TranslateMessage can generate form feed for Ctrl+L. */
	if (!alt) SendMessageW(f->window, WM_CHAR, 0x0c, key);
	SendMessageW(f->window, up, alt ? 'D' : 'L', key | (LPARAM)0xc0000000u);
	SendMessageW(f->window, up, mod, modifier | (LPARAM)0xc0000000u);
	return SetKeyboardState(saved) && pump(f);
}

static int open_dialog(const fixture_t* f, xui_file_dialog* dialog, result_t* log)
{
	const xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = FIXTURE,
		.sFilter = "Text|*.txt|All|*.*", .onResult = on_result, .pResultUser = log};
	return OK(xuiOpenFileDialog(f->context, dialog, &desc)) && OK(xuiLayout(f->context));
}

static int open_filter(const fixture_t* f, xui_widget combo)
{
	xui_widget menu = xuiComboBoxGetMenuWidget(combo);
	return CHECK(OK(xuiSetFocusWidget(f->context, combo))) && CHECK(tap(f, VK_F4, 0x3e)) &&
		CHECK(xuiComboBoxIsOpen(combo)) && CHECK(xuiGetFocusWidget(f->context) == menu) &&
		CHECK(tap(f, VK_DOWN, 0x150)) && CHECK(xuiMenuGetHoverIndex(menu) != xuiComboBoxGetSelected(combo));
}

static int address_mode(const fixture_t* f, xui_file_dialog dialog)
{
	xui_widget address = xuiFileDialogGetPathInputWidget(dialog);
	int start, end;
	return xuiGetFocusWidget(f->context) == address && xuiWidgetGetVisible(address) &&
		!xuiWidgetGetVisible(xuiFileDialogGetPathBreadcrumbWidget(dialog)) &&
		!strcmp(xuiInputGetText(address), FIXTURE) && OK(xuiInputGetSelection(address, &start, &end)) &&
		start == 0 && end == (int)strlen(FIXTURE);
}

static void address_shortcut(const fixture_t* f, int popup, int alt)
{
	xui_file_dialog dialog = NULL;
	result_t log = {0};
	REQUIRE(open_dialog(f, &dialog, &log));
	xui_widget list = xuiFileDialogGetFileListWidget(dialog);
	xui_widget combo = xuiFileDialogGetFilterComboWidget(dialog);
	xui_widget address = xuiFileDialogGetPathInputWidget(dialog);
	int selected = xuiComboBoxGetSelected(combo);
	int filter_changes = xuiComboBoxGetChangeCount(combo);
	REQUIRE(xuiGetFocusWidget(f->context) == list && !xuiWidgetGetVisible(address) && selected >= 0);
	REQUIRE(tap(f, VK_DOWN, 0x150));
	int row = xuiListViewGetSelected(list);
	REQUIRE(row >= 0 && !strcmp(xuiFileDialogGetEntryName(dialog, row), "child"));
	if (popup) REQUIRE(open_filter(f, combo));
	int dispatched = shortcut(f, alt);
	int editing = address_mode(f, dialog);
	int still_open = xuiComboBoxIsOpen(combo);
	printf("%s from %s: dispatch=%d address=%d dropdown=%d filter=%d results=%d\n",
		alt ? "Alt+D" : "Ctrl+L", popup ? "filter dropdown" : "file list",
		dispatched, editing, still_open, xuiComboBoxGetSelected(combo), log.count);
	if (!CHECK(dispatched && editing && !still_open)) goto cleanup;
	CHECK(xuiComboBoxGetSelected(combo) == selected && xuiComboBoxGetChangeCount(combo) == filter_changes &&
		xuiListViewGetSelected(list) == row && !log.count && xuiFileDialogIsOpen(dialog));
	for (const char* c = CHILD; *c; ++c) SendMessageW(f->window, WM_CHAR, (unsigned char)*c, 1);
	REQUIRE(pump(f));
	CHECK(!strcmp(xuiInputGetText(address), CHILD));
	REQUIRE(tap(f, VK_RETURN, 0x1c));
	CHECK(!strcmp(xuiFileDialogGetDirectory(dialog), CHILD) && xuiGetFocusWidget(f->context) == list &&
		!xuiWidgetGetVisible(address) && xuiWidgetGetVisible(xuiFileDialogGetPathBreadcrumbWidget(dialog)) &&
		xuiComboBoxGetSelected(combo) == selected && xuiFileDialogIsOpen(dialog) && !log.count);
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
}

static void ordinary_filter_keys(const fixture_t* f)
{
	xui_file_dialog dialog = NULL;
	result_t log = {0};
	REQUIRE(open_dialog(f, &dialog, &log));
	xui_widget combo = xuiFileDialogGetFilterComboWidget(dialog);
	int initial = xuiComboBoxGetSelected(combo);
	REQUIRE(open_filter(f, combo) && tap(f, VK_ESCAPE, 0x01));
	CHECK(!xuiComboBoxIsOpen(combo) && xuiComboBoxGetSelected(combo) == initial &&
		xuiGetFocusWidget(f->context) == combo && xuiFileDialogIsOpen(dialog) && !log.count);
	REQUIRE(open_filter(f, combo) && tap(f, VK_RETURN, 0x1c));
	CHECK(!xuiComboBoxIsOpen(combo) && xuiComboBoxGetSelected(combo) != initial &&
		xuiGetFocusWidget(f->context) == combo && xuiFileDialogIsOpen(dialog) && !log.count);
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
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
	address_shortcut(&f, 0, 1);
	address_shortcut(&f, 0, 0);
	address_shortcut(&f, 1, 1);
	address_shortcut(&f, 1, 0);
	ordinary_filter_keys(&f);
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
	int owns_fixture = 0, owns_child = 0, status = 1;
	const xge_desc_t desc = {.sTitle = "FileDialog Win32 address shortcut audit", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	REQUIRE((owns_fixture = !!CreateDirectoryA(FIXTURE, NULL)));
	REQUIRE((owns_child = !!CreateDirectoryA(CHILD, NULL)));
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-FileDialog-Address-%lu", GetCurrentProcessId());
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
	printf("FileDialog Win32 address shortcuts: %d checks, %d failures; frame=%d status=%d\n", checks, failures, ran, status);
	return setup_failure || status != XGE_OK || !ran ? 1 : failures ? 2 : 0;
}
