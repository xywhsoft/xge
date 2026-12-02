#include "xge.h"
#include "xui.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

enum { WIDTH = 480, HEIGHT = 320 };
enum { ORIGINAL, REPLACEMENT, MODAL, OTHER_CHILD, OWNER, BACKGROUND, TARGET_COUNT };

typedef struct keys_t {
	int escape;
	int marker;
} keys_t;

typedef struct fixture_t {
	HWND window;
	xui_context context;
	xui_widget root, owner, background, popup, other;
	xui_widget modal_child, second_child, other_child;
	keys_t keys[TARGET_COUNT];
	int original_closes, replacement_closes;
} fixture_t;

static const char* test_name;
static int checks, failures, ran, setup_failed;

#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr) (++checks, (expr) ? 1 : (++failures, fprintf(stderr, "%s line %d: %s\n", test_name, __LINE__, #expr), 0))
#define REQUIRE(expr) do { if (!CHECK(expr)) { setup_failed = 1; return; } } while (0)

static int on_key(xui_widget widget, const xui_event_t* event, void* user)
{
	keys_t* keys = user;
	(void)widget;
	if (event->iPhase == XUI_EVENT_PHASE_TARGET && event->iModifiers == 0) {
		if (event->iKey == XUI_KEY_ESCAPE) ++keys->escape;
		if (event->iKey == 'K') ++keys->marker;
	}
	return XUI_OK;
}

static int make_target(fixture_t* f, xui_widget parent, xui_widget* target, xui_rect_t rect, keys_t* keys)
{
	return OK(xuiWidgetCreate(f->context, target)) && OK(xuiWidgetAddChild(parent, *target)) &&
		OK(xuiWidgetSetRect(*target, rect)) && OK(xuiWidgetSetFocusable(*target, 1)) &&
		OK(xuiWidgetSetTabStop(*target, 1)) &&
		(!keys || OK(xuiWidgetSetEventHandler(*target, XUI_EVENT_KEY_DOWN, on_key, keys)));
}

static int make_popup(fixture_t* f, xui_widget owner, int modal, xui_widget* popup, xui_widget* child, keys_t* keys)
{
	const xui_popup_desc_t desc = {.iSize = sizeof(desc), .pOwner = owner, .bModal = modal,
		.iFocusPolicy = XUI_POPUP_FOCUS_CUSTOM, .iEscapePolicy = XUI_POPUP_ESCAPE_CLOSE,
		.iOutsidePolicy = XUI_POPUP_OUTSIDE_IGNORE, .fContentWidth = 120, .fContentHeight = 70};
	return OK(xuiPopupCreate(f->context, popup, &desc)) &&
		make_target(f, xuiPopupGetContentWidget(*popup), child, (xui_rect_t){8, 8, 50, 20}, keys) &&
		OK(xuiPopupSetFocusPolicy(*popup, XUI_POPUP_FOCUS_CUSTOM, *child));
}

static int pump(const fixture_t* f)
{
	return OK(xuiProxyXgePumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(f->context));
}

static int send_key(const fixture_t* f, UINT key, UINT scan, int up, int repeat)
{
	BYTE saved[256], keys[256];
	if (GetFocus() != f->window || xgeInputEventPendingCount() != 0 || !GetKeyboardState(saved)) {
		setup_failed = 1;
		return 0;
	}
	memcpy(keys, saved, sizeof(keys));
	/* SendMessage leaves the keyboard state of the sending thread unchanged. */
	keys[VK_SHIFT] = keys[VK_LSHIFT] = keys[VK_RSHIFT] = 0;
	keys[VK_CONTROL] = keys[VK_LCONTROL] = keys[VK_RCONTROL] = 0;
	keys[VK_MENU] = keys[VK_LMENU] = keys[VK_RMENU] = keys[VK_LWIN] = keys[VK_RWIN] = 0;
	if (!SetKeyboardState(keys)) {
		setup_failed = 1;
		return 0;
	}
	const LPARAM data = (LPARAM)(1u | (scan << 16) | (up ? 0xc0000000u : repeat ? 0x40000000u : 0u));
	SendMessageW(f->window, up ? WM_KEYUP : WM_KEYDOWN, key, data);
	const int queued = xgeInputEventPendingCount();
	const int restored = SetKeyboardState(saved);
	const int pumped = pump(f);
	const int pending = xgeInputEventPendingCount();
	printf("  WM_KEY%s vk=0x%02x repeat=%d queued=%d pending=%d\n", up ? "UP" : "DOWN", key, repeat, queued, pending);
	if (restored && pumped && queued == 1 && pending == 0 && GetFocus() == f->window) return 1;
	setup_failed = 1;
	return 0;
}

static int marker(const fixture_t* f)
{
	const int down = send_key(f, 'K', 0x25, 0, 0);
	return send_key(f, 'K', 0x25, 1, 0) && down;
}

static void on_replacement_change(xui_widget widget, int open, void* user)
{
	fixture_t* f = user;
	(void)widget;
	if (open) return;
	++f->replacement_closes;
	CHECK(xuiGetFocusWidget(f->context) == f->owner);
}

static void replace_popup(xui_widget widget, int open, void* user)
{
	fixture_t* f = user;
	if (open) return;
	++f->original_closes;
	CHECK(widget == f->popup && !xuiPopupIsOpen(widget) && xuiGetFocusWidget(f->context) == f->owner);
	f->popup = NULL;
	xuiWidgetDestroy(widget);
	CHECK(OK(xuiPopupSetOpen(f->other, 1)));
}

static void escape_replacement(fixture_t* f, int held)
{
	REQUIRE(make_popup(f, f->owner, 1, &f->popup, &f->modal_child, &f->keys[ORIGINAL]) &&
		make_popup(f, f->owner, 1, &f->other, &f->other_child, &f->keys[REPLACEMENT]) &&
		OK(xuiPopupSetChange(f->popup, replace_popup, f)) &&
		OK(xuiPopupSetChange(f->other, on_replacement_change, f)) &&
		OK(xuiPopupSetOpen(f->popup, 1)) && xuiGetFocusWidget(f->context) == f->modal_child && pump(f));
	CHECK(send_key(f, VK_ESCAPE, 1, 0, 0));
	CHECK(f->original_closes == 1 && f->replacement_closes == 0 && xuiPopupIsOpen(f->other));
	CHECK(xuiGetFocusWidget(f->context) == f->other_child && f->keys[ORIGINAL].escape == 1 &&
		f->keys[REPLACEMENT].escape == 0 && f->keys[OWNER].escape == 0);
	if (held) {
		CHECK(send_key(f, VK_ESCAPE, 1, 0, 1));
		printf("  after held Escape: replacement_open=%d replacement_closes=%d\n",
			xuiPopupIsOpen(f->other), f->replacement_closes);
		CHECK(xuiPopupIsOpen(f->other) && f->replacement_closes == 0 && xuiGetFocusWidget(f->context) == f->other_child);
		CHECK(f->keys[REPLACEMENT].escape == 1 && f->keys[OWNER].escape == 0);
	}
	CHECK(send_key(f, VK_ESCAPE, 1, 1, 0));
	CHECK(xuiPopupIsOpen(f->other) && f->replacement_closes == 0 && xuiGetFocusWidget(f->context) == f->other_child);
	CHECK(send_key(f, VK_ESCAPE, 1, 0, 0));
	CHECK(!xuiPopupIsOpen(f->other) && f->original_closes == 1 && f->replacement_closes == 1);
	CHECK(xuiGetFocusWidget(f->context) == f->owner && f->keys[OWNER].escape == 0 &&
		f->keys[REPLACEMENT].escape == 1 + held);
	CHECK(send_key(f, VK_ESCAPE, 1, 1, 0));
	CHECK(marker(f));
	CHECK(f->keys[OWNER].marker == 1 && f->keys[REPLACEMENT].marker == 0 && f->keys[BACKGROUND].marker == 0);
}

static void owner_rebind(fixture_t* f)
{
	REQUIRE(make_popup(f, f->owner, 1, &f->popup, &f->modal_child, &f->keys[MODAL]) &&
		make_target(f, xuiPopupGetContentWidget(f->popup), &f->second_child, (xui_rect_t){62, 8, 50, 20}, NULL) &&
		OK(xuiPopupSetOpen(f->popup, 1)) && xuiGetFocusWidget(f->context) == f->modal_child &&
		make_popup(f, f->modal_child, 0, &f->other, &f->other_child, &f->keys[OTHER_CHILD]) &&
		OK(xuiPopupSetOpen(f->other, 1)) && xuiGetFocusWidget(f->context) == f->other_child && pump(f));
	CHECK(OK(xuiPopupSetOwner(f->other, f->second_child)) && xuiPopupGetOwner(f->other) == f->second_child &&
		xuiGetFocusWidget(f->context) == f->other_child);
	CHECK(marker(f));
	CHECK(f->keys[OTHER_CHILD].marker == 1 && f->keys[MODAL].marker == 0);
	CHECK(OK(xuiPopupSetOwner(f->other, f->background)));
	CHECK(xuiGetFocusWidget(f->context) == f->modal_child &&
		(xuiWidgetGetStateId(f->other_child) & XUI_WIDGET_STATE_FOCUS) == 0);
	/* No separate layout or event pump may repair focus before this first keydown. */
	CHECK(marker(f));
	printf("  first key after outside rebind: modal=%d former_target_total=%d background=%d\n",
		f->keys[MODAL].marker, f->keys[OTHER_CHILD].marker, f->keys[BACKGROUND].marker);
	CHECK(f->keys[MODAL].marker == 1 && f->keys[OTHER_CHILD].marker == 1 &&
		f->keys[OWNER].marker == 0 && f->keys[BACKGROUND].marker == 0);
	const xui_rect_t anchor = xuiWidgetGetWorldRect(f->background), popup = xuiPopupGetPopupRect(f->other);
	CHECK(xuiPopupGetOwner(f->other) == f->background && xuiPopupIsOpen(f->other) &&
		popup.fX == anchor.fX && popup.fY == anchor.fY + anchor.fH);
	CHECK(OK(xuiWidgetSetVisible(f->background, 0)) && !xuiPopupIsOpen(f->other) && xuiPopupIsOpen(f->popup));
	CHECK(send_key(f, VK_ESCAPE, 1, 0, 0));
	CHECK(!xuiPopupIsOpen(f->popup) && xuiGetFocusWidget(f->context) == f->owner && f->keys[MODAL].escape == 1);
	CHECK(send_key(f, VK_ESCAPE, 1, 1, 0));
	CHECK(marker(f));
	CHECK(f->keys[OWNER].marker == 1 && f->keys[OWNER].escape == 0 && f->keys[BACKGROUND].marker == 0);
}

static void run(fixture_t* f)
{
	REQUIRE(f->window && IsWindow(f->window) && GetWindowThreadProcessId(f->window, NULL) == GetCurrentThreadId());
	SetFocus(f->window);
	REQUIRE(GetFocus() == f->window);
	printf("Focused XGE HWND=%p\n", (void*)f->window);
	REQUIRE(OK(xuiCreate(&f->context)) && OK(xuiSetViewportSize(f->context, WIDTH, HEIGHT)) &&
		OK(xuiWidgetCreate(f->context, &f->root)) && OK(xuiSetRootWidget(f->context, f->root)) &&
		OK(xuiWidgetSetLayoutType(f->root, XUI_LAYOUT_MANUAL)) &&
		make_target(f, f->root, &f->owner, (xui_rect_t){20, 20, 52, 20}, &f->keys[OWNER]) &&
		make_target(f, f->root, &f->background, (xui_rect_t){280, 40, 52, 20}, &f->keys[BACKGROUND]) &&
		OK(xuiLayout(f->context)) && OK(xuiSetFocusWidget(f->context, f->owner)) && pump(f));
	ran = 1;
	if (strcmp(test_name, "owner_rebind_first_key") == 0) owner_rebind(f);
	else escape_replacement(f, strcmp(test_name, "escape_held_replacement") == 0);
}

static int frame(void* user)
{
	fixture_t f = {.window = (HWND)xgePlatformNativeHandle()};
	(void)user;
	run(&f);
	if (f.popup) {
		(void)xuiPopupSetChange(f.popup, NULL, NULL);
		xuiWidgetDestroy(f.popup);
	}
	if (f.other) {
		(void)xuiPopupSetChange(f.other, NULL, NULL);
		xuiWidgetDestroy(f.other);
	}
	if (f.context && !CHECK(OK(xuiDestroyChecked(f.context)))) setup_failed = 1;
	xgeQuit();
	return XGE_OK;
}

static DWORD WINAPI desktop_run(void* user)
{
	if (!SetThreadDesktop((HDESK)user)) {
		fprintf(stderr, "Cannot attach to private Win32 desktop (%lu)\n", GetLastError());
		return 2;
	}
	const xge_desc_t desc = {.iWidth = WIDTH, .iHeight = HEIGHT, .iFlags = XGE_INIT_OFFSCREEN,
		.iRunMode = XGE_RUN_GAME_LOOP, .sTitle = "Popup native key test"};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	printf("%s: %d/%d checks passed, ran=%d setup_failed=%d status=%d\n",
		test_name, checks - failures, checks, ran, setup_failed, status);
	return status != XGE_OK || !ran || setup_failed ? 2 : failures != 0;
}

int main(int argc, char** argv)
{
	char dll[MAX_PATH], desktop_name[64];
	if (argc != 2 || (strcmp(argv[1], "escape_replacement") != 0 && strcmp(argv[1], "escape_held_replacement") != 0 &&
		strcmp(argv[1], "owner_rebind_first_key") != 0)) {
		fprintf(stderr, "Expected escape_replacement, escape_held_replacement or owner_rebind_first_key\n");
		return 2;
	}
	test_name = argv[1];
	const HMODULE module = GetModuleHandleW(L"xge.dll");
	const DWORD length = module ? GetModuleFileNameA(module, dll, MAX_PATH) : 0;
	if (length == 0 || length >= MAX_PATH) return 2;
	printf("Loaded DLL: %s\n", dll);
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	if (!original) {
		fprintf(stderr, "Cannot get the original Win32 desktop (%lu)\n", GetLastError());
		return 2;
	}
	snprintf(desktop_name, sizeof(desktop_name), "XUI-Popup-Keys-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		return 2;
	}
	/* CreateDesktop also attaches the calling thread. Leave only the worker on it. */
	if (!SetThreadDesktop(original)) {
		fprintf(stderr, "Cannot restore the original Win32 desktop (%lu)\n", GetLastError());
		return 2;
	}
	/* The window thread exits before the private desktop is closed. */
	HANDLE thread = CreateThread(NULL, 0, desktop_run, desktop, 0, NULL);
	DWORD result = 2;
	if (!thread || WaitForSingleObject(thread, INFINITE) != WAIT_OBJECT_0 || !GetExitCodeThread(thread, &result)) {
		fprintf(stderr, "Cannot run private window thread (%lu)\n", GetLastError());
		result = 2;
	}
	if (thread) CloseHandle(thread);
	if (!CloseDesktop(desktop)) {
		fprintf(stderr, "Cannot close private Win32 desktop (%lu)\n", GetLastError());
		return 2;
	}
	return (int)result;
}
