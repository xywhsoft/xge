#include "xge.h"
#include "xui.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

enum { WIDTH = 320, HEIGHT = 240, ROWS = 32, FIRST = 3, SELECTED = 4, FOCUSED = 5, LAST = ROWS - 1 };

typedef struct fixture_t {
	HWND window;
	xui_context context;
	xui_widget list;
	int menus, row, selects, row_visible_at_callback;
	float x, y, expected_callback_x, expected_callback_y, callback_scroll;
} fixture_t;

typedef struct gesture_t {
	UINT vk, down, up, scan;
	uint32_t mods;
} gesture_t;

static const gesture_t apps = {VK_APPS, WM_KEYDOWN, WM_KEYUP, 0x15d, 0};
static const gesture_t shift_f10 = {VK_F10, WM_SYSKEYDOWN, WM_SYSKEYUP, 0x44, XUI_MOD_SHIFT};
static const gesture_t bare_f10 = {VK_F10, WM_SYSKEYDOWN, WM_SYSKEYUP, 0x44, 0};
static const gesture_t shift_down = {VK_DOWN, WM_KEYDOWN, WM_KEYUP, 0x150, XUI_MOD_SHIFT};
static const gesture_t ctrl_down = {VK_DOWN, WM_KEYDOWN, WM_KEYUP, 0x150, XUI_MOD_CTRL};
static const gesture_t ctrl_end = {VK_END, WM_KEYDOWN, WM_KEYUP, 0x14f, XUI_MOD_CTRL};

static int checks, failures, ran, setup_failed;
#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr) (++checks, (expr) ? 1 : (++failures, fprintf(stderr, "ListView line %d: %s\n", __LINE__, #expr), 0))
#define REQUIRE(expr) do { if (!CHECK(expr)) { setup_failed = 1; goto cleanup; } } while (0)

static int fully_visible(xui_rect_t row, xui_rect_t view)
{
	return row.fH > 0 && row.fY >= view.fY && row.fY + row.fH <= view.fY + view.fH;
}

static int on_context(xui_widget list, int row, float x, float y, void* user)
{
	fixture_t* f = user;
	const xui_rect_t world = xuiWidgetGetWorldRect(list);
	const xui_rect_t item = xuiListViewGetItemRect(list, row);
	++f->menus;
	f->row = row;
	f->x = x;
	f->y = y;
	f->expected_callback_x = world.fX + item.fX;
	f->expected_callback_y = world.fY + item.fY + item.fH;
	f->row_visible_at_callback = fully_visible(item, xuiListViewGetViewportRect(list));
	f->callback_scroll = xuiListViewGetScroll(list);
	return XUI_EVENT_DISPATCH_STOP;
}

static void on_select(xui_widget list, int row, void* user)
{
	(void)list;
	(void)row;
	++((fixture_t*)user)->selects;
}

static int pump(const fixture_t* f)
{
	return OK(xuiProxyXgePumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(f->context));
}

static int send_key(const fixture_t* f, const gesture_t* gesture, int up, int repeat)
{
	BYTE saved[256], keys[256];
	if (GetFocus() != f->window || !GetKeyboardState(saved)) return 0;
	memcpy(keys, saved, sizeof(keys));
	/* SendMessage does not update the per-thread modifier state read by the native backend. */
	keys[VK_SHIFT] = keys[VK_LSHIFT] = (gesture->mods & XUI_MOD_SHIFT) ? 0x80 : 0;
	keys[VK_CONTROL] = keys[VK_LCONTROL] = (gesture->mods & XUI_MOD_CTRL) ? 0x80 : 0;
	keys[VK_RSHIFT] = keys[VK_RCONTROL] = 0;
	keys[VK_MENU] = keys[VK_LMENU] = keys[VK_RMENU] = keys[VK_LWIN] = keys[VK_RWIN] = 0;
	if (!SetKeyboardState(keys)) return 0;
	const LPARAM data = 1u | (gesture->scan << 16) | (up ? 0xc0000000u : repeat ? 0x40000000u : 0u);
	const int before = xgeInputEventPendingCount();
	SendMessageW(f->window, up ? gesture->up : gesture->down, gesture->vk, data);
	const int queued = xgeInputEventPendingCount() - before;
	if (!SetKeyboardState(saved) || !pump(f)) return 0;
	if (queued == 1 && xgeInputEventPendingCount() == 0) return 1;
	fprintf(stderr, "native key 0x%02x %s: queued=%d pending after pump=%d\n",
		gesture->vk, up ? "up" : repeat ? "repeat" : "down", queued, xgeInputEventPendingCount());
	return 0;
}

static int press(const fixture_t* f, const gesture_t* gesture)
{
	const int down = send_key(f, gesture, 0, 0);
	return send_key(f, gesture, 1, 0) && down;
}

static int selection_is(const fixture_t* f, int current, int first, int second)
{
	if (xuiListViewGetSelected(f->list) != current) return 0;
	for (int i = 0; i < ROWS; ++i) {
		if (xuiListViewIsItemSelected(f->list, i) != (i == first || i == second)) return 0;
	}
	return 1;
}

static void check_anchor(const fixture_t* f, int row, int expected_menus)
{
	CHECK(f->menus == expected_menus && f->row == row);
	CHECK(f->row_visible_at_callback && f->x == f->expected_callback_x && f->y == f->expected_callback_y);
	CHECK(OK(xuiLayout(f->context)));
	const xui_rect_t world = xuiWidgetGetWorldRect(f->list);
	const xui_rect_t item = xuiListViewGetItemRect(f->list, row);
	const xui_rect_t view = xuiListViewGetViewportRect(f->list);
	const float x = world.fX + item.fX, y = world.fY + item.fY + item.fH;
	printf("  callbacks=%d row=%d anchor=(%g,%g) expected at callback=(%g,%g) after layout=(%g,%g) scroll=%g->%g\n",
		f->menus, f->row, f->x, f->y, f->expected_callback_x, f->expected_callback_y,
		x, y, f->callback_scroll, xuiListViewGetScroll(f->list));
	CHECK(f->x == x && f->y == y && fully_visible(item, view) && f->callback_scroll == xuiListViewGetScroll(f->list));
}

static void keyboard_menu(fixture_t* f, const char* name, const gesture_t* gesture, int row, int above)
{
	const int menus = f->menus, selects = f->selects, notices = xuiListViewGetSelectCount(f->list);
	const xui_rect_t before = xuiListViewGetItemRect(f->list, row);
	const xui_rect_t view = xuiListViewGetViewportRect(f->list);
	const float scroll = xuiListViewGetScroll(f->list);
	printf("%s: initial row y=%d viewport y=%d height=%d scroll=%g\n", name, before.fY, view.fY, view.fH, scroll);
	CHECK(xuiGetFocusWidget(f->context) == f->list && xuiListViewGetFocusIndex(f->list) == row &&
		selection_is(f, SELECTED, FIRST, SELECTED));
	CHECK(above ? before.fY + before.fH < view.fY : before.fY > view.fY + view.fH);

	CHECK(send_key(f, gesture, 0, 0));
	check_anchor(f, row, menus + 1);
	const float revealed = xuiListViewGetScroll(f->list);
	CHECK(above ? revealed < scroll : revealed > scroll);
	for (int i = 0; i < 2; ++i) {
		CHECK(send_key(f, gesture, 0, 1));
		CHECK(f->menus == menus + 1);
	}
	CHECK(send_key(f, gesture, 1, 0));
	CHECK(f->menus == menus + 1);
	printf("  after two repeat downs and keyup: callbacks=%d\n", f->menus);
	CHECK(send_key(f, gesture, 0, 0));
	check_anchor(f, row, menus + 2);
	CHECK(send_key(f, gesture, 1, 0));
	CHECK(f->menus == menus + 2 && xuiListViewGetScroll(f->list) == revealed && GetFocus() == f->window);
	CHECK(xuiGetFocusWidget(f->context) == f->list && xuiListViewGetFocusIndex(f->list) == row &&
		selection_is(f, SELECTED, FIRST, SELECTED) && f->selects == selects && xuiListViewGetSelectCount(f->list) == notices);
}

static int frame(void* user)
{
	(void)user;
	fixture_t f = {.window = (HWND)xgePlatformNativeHandle(), .row = -1};
	xui_widget root = NULL;
	const char* rows[ROWS];
	for (int i = 0; i < ROWS; ++i) rows[i] = "Row";
	const xui_list_view_desc_t list = {.iSize = sizeof(list), .arrItems = rows, .iItemCount = ROWS,
		.iSelected = FIRST, .iSelectionMode = XUI_SELECTION_RANGE, .fItemHeight = 20};
	REQUIRE(f.window && IsWindow(f.window));
	SetFocus(f.window);
	REQUIRE(GetFocus() == f.window);
	printf("Focused XGE HWND=%p\n", (void*)f.window);
	REQUIRE(OK(xuiCreate(&f.context)) && OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) &&
		OK(xuiWidgetCreate(f.context, &root)) && OK(xuiSetRootWidget(f.context, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) && OK(xuiListViewCreate(f.context, &f.list, &list)) &&
		OK(xuiWidgetAddChild(root, f.list)) && OK(xuiWidgetSetRect(f.list, (xui_rect_t){37, 41, 192, 108})) &&
		OK(xuiListViewSetContextMenu(f.list, on_context, &f)) && OK(xuiListViewSetSelect(f.list, on_select, &f)) &&
		OK(xuiLayout(f.context)) && OK(xuiSetFocusWidget(f.context, f.list)) && pump(&f));
	ran = 1;
	CHECK(press(&f, &shift_down));
	printf("native Shift+Down: focus=%d selected=%d\n", xuiListViewGetFocusIndex(f.list), xuiListViewGetSelected(f.list));
	CHECK(xuiListViewGetFocusIndex(f.list) == SELECTED && selection_is(&f, SELECTED, FIRST, SELECTED) && f.selects == 1);
	CHECK(press(&f, &ctrl_down));
	printf("native Ctrl+Down: focus=%d selected=%d selection notifications=%d\n",
		xuiListViewGetFocusIndex(f.list), xuiListViewGetSelected(f.list), f.selects);
	CHECK(xuiListViewGetFocusIndex(f.list) == FOCUSED && selection_is(&f, SELECTED, FIRST, SELECTED) && f.selects == 1 && f.menus == 0);
	REQUIRE(OK(xuiListViewSetScroll(f.list, (FOCUSED + 1) * 20 + 5)) && pump(&f));
	keyboard_menu(&f, "VK_APPS (row above)", &apps, FOCUSED, 1);

	CHECK(press(&f, &ctrl_end));
	REQUIRE(OK(xuiListViewSetScroll(f.list, 0)) && pump(&f));
	const int before = f.menus;
	CHECK(press(&f, &bare_f10));
	printf("bare F10: new callbacks=%d\n", f.menus - before);
	CHECK(f.menus == before && xuiListViewGetScroll(f.list) == 0);
	keyboard_menu(&f, "Shift+F10 (row below)", &shift_f10, LAST, 0);

	REQUIRE(OK(xuiListViewSetScroll(f.list, 0)) && pump(&f));
	const int mouse_row = 1, menus = f.menus, selects = f.selects, notices = xuiListViewGetSelectCount(f.list);
	const xui_rect_t world = xuiWidgetGetWorldRect(f.list), item = xuiListViewGetItemRect(f.list, mouse_row);
	const POINT at = {world.fX + item.fX + 11, world.fY + item.fY + item.fH / 2};
	SendMessageW(f.window, WM_RBUTTONDOWN, MK_RBUTTON, MAKELPARAM(at.x, at.y));
	REQUIRE(pump(&f));
	SendMessageW(f.window, WM_RBUTTONUP, 0, MAKELPARAM(at.x, at.y));
	REQUIRE(pump(&f));
	printf("right-click: new callbacks=%d row=%d anchor=(%g,%g) click=(%ld,%ld) selection notifications=%d\n",
		f.menus - menus, f.row, f.x, f.y, at.x, at.y, f.selects - selects);
	CHECK(f.menus == menus + 1 && f.row == mouse_row && f.x == at.x && f.y == at.y);
	CHECK(selection_is(&f, mouse_row, mouse_row, -1) && xuiListViewGetFocusIndex(f.list) == mouse_row &&
		f.selects == selects + 1 && xuiListViewGetSelectCount(f.list) == notices + 1);
cleanup:
	if (f.context && !CHECK(OK(xuiDestroyChecked(f.context)))) setup_failed = 1;
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	char name[64];
	char dll[MAX_PATH];
	const HMODULE module = GetModuleHandleW(L"xge.dll");
	const DWORD length = module ? GetModuleFileNameA(module, dll, MAX_PATH) : 0;
	if (length == 0 || length >= MAX_PATH) {
		fprintf(stderr, "Cannot identify loaded xge.dll\n");
		return 2;
	}
	printf("Loaded DLL: %s\n", dll);
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	snprintf(name, sizeof(name), "XUI-ListView-Context-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	const xge_desc_t desc = {.iWidth = WIDTH, .iHeight = HEIGHT, .iFlags = XGE_INIT_OFFSCREEN,
		.iRunMode = XGE_RUN_GAME_LOOP, .sTitle = "ListView native context test"};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("ListView native context: %d/%d checks passed, ran=%d setup_failed=%d status=%d\n",
		checks - failures, checks, ran, setup_failed, status);
	return status != XGE_OK || !ran || setup_failed ? 2 : failures != 0;
}
