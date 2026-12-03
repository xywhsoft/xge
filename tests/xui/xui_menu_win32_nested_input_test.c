#include "xge.h"
#include "xui.h"
#include "xui_test_proxy.h"

#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

enum { WIDTH = 560, HEIGHT = 360, KEEP = 0, TOGGLE = 1, COMMAND = 3, TOGGLE_VALUE = 17 };

typedef struct fixture_t {
	xui_test_proxy_state_t proxy;
	xui_context context;
	xui_widget owner, menu, child, leaf;
	HWND window;
	xui_widget selected;
	int calls, index, value, settled;
} fixture_t;

#define CHECK(expr) do { if (!(expr)) { \
	fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #expr); return 0; \
} } while (0)
#define OK(expr) CHECK((expr) == XUI_OK)

static void selected(xui_widget menu, int index, int value, void* user)
{
	fixture_t* f = user;
	++f->calls;
	f->selected = menu;
	f->index = index;
	f->value = value;
	f->settled = !xuiMenuIsOpen(f->menu) && !xuiMenuIsOpen(f->child) &&
		!xuiMenuIsOpen(f->leaf) && xuiGetFocusWidget(f->context) == f->owner &&
		xuiGetPointerCapture(f->context) == NULL;
}

static int setup(fixture_t* f)
{
	xui_menu_item_t branch = {.sText = "More", .iType = XUI_MENU_ITEM_SUBMENU,
		.iState = XUI_MENU_ITEM_ENABLED};
	const xui_menu_item_t items[] = {
		{.sText = "Keep", .iType = XUI_MENU_ITEM_NORMAL, .iState = XUI_MENU_ITEM_ENABLED},
		{.sText = "Toggle", .iType = XUI_MENU_ITEM_CHECK, .iValue = TOGGLE_VALUE},
		{.iType = XUI_MENU_ITEM_SEPARATOR},
		{.sText = "Run", .iType = XUI_MENU_ITEM_NORMAL, .iState = XUI_MENU_ITEM_ENABLED},
	};
	xuiTestProxyInit(&f->proxy);
	OK(xuiCreate(&f->context));
	OK(xuiSetProxy(f->context, &f->proxy.tProxy));
	OK(xuiInputViewport(f->context, WIDTH, HEIGHT));
	OK(xuiWidgetCreate(f->context, &f->owner));
	OK(xuiWidgetSetRect(f->owner, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	OK(xuiWidgetSetFocusable(f->owner, 1));
	OK(xuiSetRootWidget(f->context, f->owner));
	OK(xuiMenuCreate(f->context, &f->menu, NULL));
	OK(xuiMenuCreate(f->context, &f->child, NULL));
	OK(xuiMenuCreate(f->context, &f->leaf, NULL));
	branch.pSubmenu = f->child;
	OK(xuiMenuSetItems(f->menu, &branch, 1));
	branch.pSubmenu = f->leaf;
	OK(xuiMenuSetItems(f->child, &branch, 1));
	OK(xuiMenuSetItems(f->leaf, items, (int)(sizeof(items) / sizeof(items[0]))));
	OK(xuiMenuSetSelect(f->menu, selected, f));
	OK(xuiLayout(f->context));
	OK(xuiSetFocusWidget(f->context, f->owner));
	return 1;
}

static int key(fixture_t* f, int code, UINT vk)
{
	if (f->window) {
		const UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC) |
			((vk >= VK_END && vk <= VK_DOWN) ? 0x100u : 0u);
		SendMessageW(f->window, WM_KEYDOWN, vk, 1 | (scan << 16));
		SendMessageW(f->window, WM_KEYUP, vk, 1 | (scan << 16) | 0xc0000000u);
		OK(xuiProxyXgePumpInput(f->context));
	} else {
		OK(xuiInputKeyDown(f->context, code, 0));
		OK(xuiInputKeyUp(f->context, code, 0));
		OK(xuiDispatchPendingEvents(f->context));
	}
	return 1;
}

static int open_leaf(fixture_t* f)
{
	OK(xuiMenuOpenAt(f->menu, f->owner, 40, 50));
	CHECK(xuiGetFocusWidget(f->context) == f->menu);
	CHECK(key(f, XUI_KEY_RIGHT, VK_RIGHT));
	CHECK(xuiMenuIsOpen(f->child) && xuiGetFocusWidget(f->context) == f->child);
	CHECK(key(f, XUI_KEY_RIGHT, VK_RIGHT));
	CHECK(xuiMenuIsOpen(f->leaf) && xuiGetFocusWidget(f->context) == f->leaf);
	OK(xuiLayout(f->context));
	return 1;
}

static int mouse_toggle(fixture_t* f, int down)
{
	xui_rect_t row = xuiMenuGetItemRect(f->leaf, TOGGLE);
	xui_rect_t world = xuiWidgetGetWorldRect(f->leaf);
	int x = (int)(world.fX + row.fX + row.fW * 0.5f);
	int y = (int)(world.fY + row.fY + row.fH * 0.5f);
	CHECK(row.fW > 0 && row.fH > 0 && x >= 0 && x < WIDTH && y >= 0 && y < HEIGHT);
	if (f->window) {
		RECT client;
		CHECK(GetClientRect(f->window, &client) && client.right > 0 && client.bottom > 0);
		SendMessageW(f->window, down ? WM_LBUTTONDOWN : WM_LBUTTONUP, down ? MK_LBUTTON : 0,
			MAKELPARAM(MulDiv(x, client.right, WIDTH), MulDiv(y, client.bottom, HEIGHT)));
		OK(xuiProxyXgePumpInput(f->context));
	} else {
		if (down) OK(xuiInputPointerDown(f->context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
		else OK(xuiInputPointerUp(f->context, x, y, XUI_POINTER_BUTTON_LEFT, 0));
		OK(xuiDispatchPendingEvents(f->context));
	}
	return 1;
}

static int nested_keyboard(fixture_t* f)
{
	CHECK(open_leaf(f));
	CHECK(xuiMenuGetHoverIndex(f->leaf) == KEEP);
	CHECK(key(f, XUI_KEY_DOWN, VK_DOWN));
	CHECK(xuiMenuGetHoverIndex(f->leaf) == COMMAND);
	CHECK(key(f, XUI_KEY_UP, VK_UP));
	CHECK(xuiMenuGetHoverIndex(f->leaf) == KEEP);
	CHECK(key(f, XUI_KEY_LEFT, VK_LEFT));
	CHECK(!xuiMenuIsOpen(f->leaf) && xuiMenuIsOpen(f->child) && xuiMenuIsOpen(f->menu));
	CHECK(xuiGetFocusWidget(f->context) == f->child && xuiMenuGetHoverIndex(f->child) == 0);
	CHECK(key(f, XUI_KEY_RIGHT, VK_RIGHT));
	CHECK(xuiMenuIsOpen(f->leaf) && xuiGetFocusWidget(f->context) == f->leaf);
	CHECK(key(f, XUI_KEY_ESCAPE, VK_ESCAPE));
	CHECK(!xuiMenuIsOpen(f->leaf) && !xuiMenuIsOpen(f->child) && !xuiMenuIsOpen(f->menu));
	CHECK(xuiGetFocusWidget(f->context) == f->owner && f->calls == 0);
	return 1;
}

static int disabled_release(fixture_t* f)
{
	CHECK(open_leaf(f));
	CHECK(mouse_toggle(f, 1));
	CHECK(mouse_toggle(f, 0));
	CHECK(xuiGetPointerCapture(f->context) == NULL && xuiMenuIsOpen(f->leaf));
	CHECK(f->calls == 0 && xuiMenuGetSelectCount(f->leaf) == 0 && xuiMenuGetItemState(f->leaf, TOGGLE) == 0);
	return 1;
}

static int enabled_release(fixture_t* f)
{
	CHECK(open_leaf(f));
	OK(xuiMenuSetItemState(f->leaf, TOGGLE, XUI_MENU_ITEM_ENABLED, XUI_MENU_ITEM_ENABLED));
	CHECK(mouse_toggle(f, 1));
	CHECK(f->calls == 0 && xuiGetPointerCapture(f->context) == f->leaf);
	CHECK(mouse_toggle(f, 0));
	CHECK(f->calls == 1 && f->selected == f->leaf && f->index == TOGGLE && f->value == TOGGLE_VALUE);
	CHECK(f->settled && xuiMenuGetSelectCount(f->leaf) == 1 &&
		(xuiMenuGetItemState(f->leaf, TOGGLE) & XUI_MENU_ITEM_CHECKED) != 0);
	return 1;
}

static int enabled_between_press_and_release(fixture_t* f)
{
	CHECK(open_leaf(f));
	CHECK(mouse_toggle(f, 1));
	CHECK(xuiMenuGetHoverIndex(f->leaf) == -1 && f->calls == 0);
	OK(xuiMenuSetItemState(f->leaf, TOGGLE, XUI_MENU_ITEM_ENABLED, XUI_MENU_ITEM_ENABLED));
	CHECK(mouse_toggle(f, 0));
	printf("  old release: calls=%d, selections=%d, checked=%d, leaf open=%d, leaf focus=%d\n",
		f->calls, xuiMenuGetSelectCount(f->leaf),
		(xuiMenuGetItemState(f->leaf, TOGGLE) & XUI_MENU_ITEM_CHECKED) != 0,
		xuiMenuIsOpen(f->leaf), xuiGetFocusWidget(f->context) == f->leaf);
	CHECK(f->calls == 0 && xuiMenuGetSelectCount(f->leaf) == 0 &&
		xuiMenuGetItemState(f->leaf, TOGGLE) == XUI_MENU_ITEM_ENABLED);
	CHECK(xuiGetPointerCapture(f->context) == NULL && xuiMenuIsOpen(f->leaf) &&
		xuiGetFocusWidget(f->context) == f->leaf);
	CHECK(mouse_toggle(f, 1));
	CHECK(mouse_toggle(f, 0));
	CHECK(f->calls == 1 && f->selected == f->leaf && f->index == TOGGLE && f->value == TOGGLE_VALUE);
	CHECK(f->settled && xuiMenuGetSelectCount(f->leaf) == 1 &&
		(xuiMenuGetItemState(f->leaf, TOGGLE) & XUI_MENU_ITEM_CHECKED) != 0);
	return 1;
}

enum { LAST_LONG_ROW = 47, LONG_ROW_VALUE = 70 };

static int open_long_leaf(fixture_t* f)
{
	xui_menu_item_t items[LAST_LONG_ROW + 1];
	for (int i = 0; i <= LAST_LONG_ROW; ++i) {
		items[i] = (xui_menu_item_t){.sText = "Command", .iType = XUI_MENU_ITEM_NORMAL,
			.iValue = LONG_ROW_VALUE + i};
	}
	items[KEEP].iState = items[LAST_LONG_ROW].iState = XUI_MENU_ITEM_ENABLED;
	items[2] = (xui_menu_item_t){.iType = XUI_MENU_ITEM_SEPARATOR};
	OK(xuiMenuSetItems(f->leaf, items, LAST_LONG_ROW + 1));
	return open_leaf(f);
}

static int long_row_visible(fixture_t* f, int index, int expected)
{
	xui_widget popup = xuiMenuGetPopupWidget(f->leaf);
	xui_rect_t row = xuiMenuGetItemRect(f->leaf, index);
	xui_rect_t viewport = xuiPopupGetViewportRect(popup);
	float offset;
	OK(xuiPopupGetScroll(popup, NULL, &offset));
	CHECK(row.fH > 0 && viewport.fH > row.fH);
	printf("  row %d: Y=[%d, %d), visible Y=[%.0f, %.0f)\n",
		index, row.fY, row.fY + row.fH, offset, offset + viewport.fH);
	if (expected) {
		CHECK(row.fY >= offset && row.fY + row.fH <= offset + viewport.fH);
	} else {
		CHECK(row.fY + row.fH <= offset || row.fY >= offset + viewport.fH);
	}
	return 1;
}

static int disable_highlight_reveals_later_row(fixture_t* f)
{
	CHECK(open_long_leaf(f));
	CHECK(xuiMenuGetHoverIndex(f->leaf) == KEEP && long_row_visible(f, LAST_LONG_ROW, 0));
	OK(xuiMenuSetItemState(f->leaf, KEEP, XUI_MENU_ITEM_ENABLED, 0));
	CHECK(xuiMenuGetHoverIndex(f->leaf) == LAST_LONG_ROW && f->calls == 0);
	CHECK(xuiMenuIsOpen(f->leaf) && xuiGetFocusWidget(f->context) == f->leaf);
	CHECK(long_row_visible(f, LAST_LONG_ROW, 1));
	CHECK(key(f, XUI_KEY_ENTER, VK_RETURN));
	CHECK(f->calls == 1 && f->selected == f->leaf && f->index == LAST_LONG_ROW &&
		f->value == LONG_ROW_VALUE + LAST_LONG_ROW && f->settled);
	return 1;
}

static int disable_highlight_reveals_wrapped_row(fixture_t* f)
{
	CHECK(open_long_leaf(f));
	CHECK(key(f, XUI_KEY_END, VK_END));
	CHECK(xuiMenuGetHoverIndex(f->leaf) == LAST_LONG_ROW && long_row_visible(f, KEEP, 0));
	OK(xuiMenuSetItemState(f->leaf, LAST_LONG_ROW, XUI_MENU_ITEM_ENABLED, 0));
	CHECK(xuiMenuGetHoverIndex(f->leaf) == KEEP && f->calls == 0);
	CHECK(long_row_visible(f, KEEP, 1));
	OK(xuiMenuSetItemState(f->leaf, KEEP, XUI_MENU_ITEM_ENABLED, 0));
	CHECK(xuiMenuGetHoverIndex(f->leaf) == -1 && xuiGetFocusWidget(f->context) == f->leaf);
	CHECK(key(f, XUI_KEY_ENTER, VK_RETURN));
	CHECK(xuiMenuIsOpen(f->leaf) && f->calls == 0);
	CHECK(key(f, XUI_KEY_ESCAPE, VK_ESCAPE));
	CHECK(!xuiMenuIsOpen(f->leaf) && !xuiMenuIsOpen(f->child) && !xuiMenuIsOpen(f->menu));
	CHECK(xuiGetFocusWidget(f->context) == f->owner && f->calls == 0);
	return 1;
}

static int run(HWND window)
{
	const struct { const char* name; int (*test)(fixture_t*); } cases[] = {
		{"nested keyboard: skip disabled, Left to parent, Escape to owner", nested_keyboard},
		{"disabled row stays disabled through release", disabled_release},
		{"enabled click commits once with settled state in inherited callback", enabled_release},
		{"enabling a disabled press requires a fresh click", enabled_between_press_and_release},
		{"disabling highlight reveals the next enabled row before Enter", disable_highlight_reveals_later_row},
		{"disabling highlight wraps visibly and handles no enabled rows", disable_highlight_reveals_wrapped_row},
	};
	int failures = 0;
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
		fixture_t f = {.window = window};
		int ready = setup(&f);
		int passed = ready && cases[i].test(&f);
		if (f.context) xuiDestroy(f.context);
		if (!ready) return 2;
		printf("%s %s: %s\n", window ? "Win32" : "DirectUI", passed ? "PASS" : "FAIL", cases[i].name);
		failures += !passed;
	}
	return failures != 0;
}

static int native_frame(void* result)
{
	HWND window = (HWND)xgePlatformNativeHandle();
	if (window && GetWindowThreadProcessId(window, NULL) == GetCurrentThreadId()) {
		ShowWindow(window, SW_HIDE);
		if (!IsWindowVisible(window)) *(int*)result = run(window);
	}
	xgeQuit();
	return XGE_OK;
}

int main(int argc, char** argv)
{
	if (argc == 1) return run(NULL);
	if (argc != 2 || strcmp(argv[1], "--win32") != 0) return 2;

	WCHAR name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-Menu-Nested-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	xge_desc_t desc = {.iWidth = WIDTH, .iHeight = HEIGHT, .sTitle = "XUI Menu nested input",
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int result = 2;
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(native_frame, &result);
		xgeUnit();
	}
	if (SetThreadDesktop(original)) CloseDesktop(desktop);
	if (status != XGE_OK || result == 2) {
		fprintf(stderr, "Win32 test setup failed (XGE status %d)\n", status);
		return 2;
	}
	return result;
}
