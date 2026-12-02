#include "xge.h"
#include "xui_test_proxy.h"

#include <windows.h>
#include <stdio.h>
#include <string.h>

enum { WIDTH = 640, HEIGHT = 240, BLANK = -1, COMMAND = 0, MIDDLE, DISABLED, LAST };

typedef struct fixture_t {
	xui_test_proxy_state_t proxy;
	xui_context context;
	xui_widget root, before, bar, middle_menu, disabled_menu, last_menu, submenu;
	HWND window;
	RECT client;
	int selects, index, value, f10;
} fixture_t;

static int checks, failures, ran;
#define CHECK(expr) do { ++checks; if (!(expr)) { ++failures; \
	fprintf(stderr, "MenuBar Win32 line %d: %s\n", __LINE__, #expr); } } while (0)

static int pump(fixture_t* f)
{
	int status = xuiProxyXgePumpInput(f->context);
	return status == XUI_OK ? xuiDispatchPendingEvents(f->context) : status;
}

static void key_with_alt(fixture_t* f, UINT vk, UINT scan, int alt)
{
	BYTE saved[256], state[256];
	UINT down = alt || vk == VK_F10 ? WM_SYSKEYDOWN : WM_KEYDOWN;
	UINT up = alt || vk == VK_F10 ? WM_SYSKEYUP : WM_KEYUP;
	LPARAM context = alt ? 0x20000000u : 0;
	LPARAM bits = 1 | (scan << 16) | context;
	if (!GetKeyboardState(saved)) { CHECK(0); return; }
	memcpy(state, saved, sizeof(state));
	state[VK_SHIFT] = state[VK_CONTROL] = state[VK_MENU] = state[VK_LWIN] = state[VK_RWIN] = 0;
	state[VK_LMENU] = state[VK_RMENU] = 0;
	if (alt) state[VK_MENU] = state[VK_LMENU] = 0x80;
	if (!SetKeyboardState(state)) { CHECK(0); return; }
	if (alt) SendMessageW(f->window, WM_SYSKEYDOWN, VK_MENU, 0x20380001u);
	SendMessageW(f->window, down, vk, bits);
	SendMessageW(f->window, up, vk, bits | 0xc0000000u);
	if (alt) {
		state[VK_MENU] = state[VK_LMENU] = 0;
		CHECK(SetKeyboardState(state));
		SendMessageW(f->window, WM_SYSKEYUP, VK_MENU, 0xe0380001u);
	}
	CHECK(SetKeyboardState(saved));
	CHECK(pump(f) == XUI_OK);
}

static void key(fixture_t* f, UINT vk, UINT scan)
{
	key_with_alt(f, vk, scan, 0);
}

static void key_edge(fixture_t* f, UINT vk, UINT scan, int edge)
{
	const UINT message = vk == VK_F10 ? (edge < 0 ? WM_SYSKEYUP : WM_SYSKEYDOWN) :
		(edge < 0 ? WM_KEYUP : WM_KEYDOWN);
	const LPARAM bits = (scan << 16) | 1u | (edge < 0 ? 0xc0000000u : edge > 0 ? 0x40000000u : 0u);
	SendMessageW(f->window, message, vk, bits);
	/* WM_CHAR normally follows a translated Space or Enter key-down. */
	if (edge >= 0 && (vk == VK_SPACE || vk == VK_RETURN)) SendMessageW(f->window, WM_CHAR, vk, bits);
	CHECK(pump(f) == XUI_OK);
}

static void mouse(fixture_t* f, UINT message, int x, int y)
{
	SendMessageW(f->window, message, message == WM_LBUTTONDOWN ? MK_LBUTTON : 0,
		MAKELPARAM(MulDiv(x, f->client.right, WIDTH), MulDiv(y, f->client.bottom, HEIGHT)));
	CHECK(pump(f) == XUI_OK);
}

static POINT bar_point(fixture_t* f, int item)
{
	xui_rect_t world = xuiWidgetGetWorldRect(f->bar);
	xui_rect_t hit = item == BLANK ? (xui_rect_t){world.fW - 14, 4, 10, 20} :
		xuiMenuBarGetItemRect(f->bar, item);
	POINT point = {(int)(world.fX + hit.fX + hit.fW / 2), (int)(world.fY + hit.fY + hit.fH / 2)};
	CHECK(hit.fW > 0 && hit.fH > 0 && xuiHitTest(f->context, point.x, point.y, XUI_WIDGET_HIT_DEFAULT) == f->bar);
	return point;
}

static void bar_mouse(fixture_t* f, UINT message, int item)
{
	POINT point = bar_point(f, item);
	mouse(f, message, point.x, point.y);
}

static void click(fixture_t* f, int item)
{
	bar_mouse(f, WM_LBUTTONDOWN, item);
	bar_mouse(f, WM_LBUTTONUP, item);
}

static void select_item(xui_widget bar, int index, int value, void* user)
{
	fixture_t* f = user;
	(void)bar;
	++f->selects;
	f->index = index;
	f->value = value;
}

static int count_hotkey(xui_widget widget, const xui_event_t* event, void* user)
{
	(void)widget;
	(void)event;
	++*(int*)user;
	return XUI_EVENT_DISPATCH_STOP;
}

static int setup(fixture_t* f)
{
	const xui_menu_item_t choices[] = {
		{.sText = "Unavailable", .iType = XUI_MENU_ITEM_NORMAL},
		{.sText = "Available", .iType = XUI_MENU_ITEM_NORMAL, .iState = XUI_MENU_ITEM_ENABLED, .iValue = 20},
	};
	xui_menu_item_t last_items[] = {
		choices[0], choices[1],
		{.sText = "Recent", .iType = XUI_MENU_ITEM_SUBMENU, .iState = XUI_MENU_ITEM_ENABLED},
		{.sText = "Other", .iType = XUI_MENU_ITEM_NORMAL, .iState = XUI_MENU_ITEM_ENABLED},
	};
	f->window = (HWND)xgePlatformNativeHandle();
	if (!f->window || !IsWindow(f->window)) return 0;
	ShowWindow(f->window, SW_HIDE);
	xuiTestProxyInit(&f->proxy);
	if (!GetClientRect(f->window, &f->client) || f->client.right <= 0 || f->client.bottom <= 0 ||
		xuiCreate(&f->context) != XUI_OK || xuiSetProxy(f->context, &f->proxy.tProxy) != XUI_OK ||
		xuiSetViewportSize(f->context, WIDTH, HEIGHT) != XUI_OK ||
		xuiWidgetCreate(f->context, &f->root) != XUI_OK || xuiSetRootWidget(f->context, f->root) != XUI_OK ||
		xuiWidgetCreate(f->context, &f->before) != XUI_OK ||
		xuiWidgetSetRect(f->before, (xui_rect_t){20, 80, 100, 28}) != XUI_OK ||
		xuiWidgetSetFocusable(f->before, 1) != XUI_OK || xuiWidgetAddChild(f->root, f->before) != XUI_OK ||
		xuiHotKeyRegister(f->context, f->before, XUI_KEY_F10, 0, count_hotkey, &f->f10) != XUI_OK ||
		xuiMenuCreate(f->context, &f->middle_menu, NULL) != XUI_OK ||
		xuiMenuCreate(f->context, &f->disabled_menu, NULL) != XUI_OK ||
		xuiMenuCreate(f->context, &f->last_menu, NULL) != XUI_OK ||
		xuiMenuCreate(f->context, &f->submenu, NULL) != XUI_OK ||
		xuiMenuSetItems(f->middle_menu, choices, 2) != XUI_OK ||
		xuiMenuSetItems(f->disabled_menu, choices, 2) != XUI_OK ||
		xuiMenuSetItems(f->submenu, choices, 2) != XUI_OK ||
		xuiMenuBarCreate(f->context, &f->bar, NULL) != XUI_OK ||
		xuiWidgetSetRect(f->bar, (xui_rect_t){20, 20, 360, 28}) != XUI_OK ||
		xuiWidgetAddChild(f->root, f->bar) != XUI_OK) return 0;
	last_items[2].pSubmenu = f->submenu;
	if (xuiMenuSetItems(f->last_menu, last_items, 4) != XUI_OK) return 0;
	const xui_menubar_item_t items[] = {
		[COMMAND] = {.sText = "&First", .iState = XUI_MENUBAR_ITEM_ENABLED, .iValue = 10},
		[MIDDLE] = {.sText = "&Middle", .pMenu = f->middle_menu, .iState = XUI_MENUBAR_ITEM_ENABLED},
		[DISABLED] = {.sText = "&Disabled", .pMenu = f->disabled_menu},
		[LAST] = {.sText = "&Last", .pMenu = f->last_menu, .iState = XUI_MENUBAR_ITEM_ENABLED},
	};
	return xuiMenuBarSetItems(f->bar, items, sizeof(items) / sizeof(items[0])) == XUI_OK &&
		xuiMenuBarSetSelect(f->bar, select_item, f) == XUI_OK && xuiLayout(f->context) == XUI_OK &&
		pump(f) == XUI_OK && xuiSetFocusWidget(f->context, f->before) == XUI_OK && pump(f) == XUI_OK;
}

static void test_navigation(fixture_t* f)
{
	key(f, VK_F10, 0x44);
	CHECK(xuiGetFocusWidget(f->context) == f->bar && xuiMenuBarGetHoverIndex(f->bar) == COMMAND);
	key(f, VK_END, 0x14f);
	CHECK(xuiMenuBarGetHoverIndex(f->bar) == LAST && !xuiMenuBarIsOpen(f->bar));
	bar_mouse(f, WM_MOUSEMOVE, DISABLED);
	printf("After disabled title move: hover=%d, open=%d\n",
		xuiMenuBarGetHoverIndex(f->bar), xuiMenuBarGetOpenIndex(f->bar));
	CHECK(xuiMenuBarGetHoverIndex(f->bar) == LAST && !xuiMenuBarIsOpen(f->bar));
	key(f, VK_RETURN, 0x1c);
	printf("After Enter: open=%d, dropdown hover=%d, command callbacks=%d\n",
		xuiMenuBarGetOpenIndex(f->bar), xuiMenuIsOpen(f->last_menu) ? xuiMenuGetHoverIndex(f->last_menu) : -1,
		f->selects);
	CHECK(xuiMenuBarGetOpenIndex(f->bar) == LAST && xuiMenuIsOpen(f->last_menu));
	CHECK(xuiMenuGetHoverIndex(f->last_menu) == 1);
	CHECK(!xuiMenuIsOpen(f->disabled_menu) && f->selects == 0);
	key(f, VK_ESCAPE, 0x01);
	CHECK(!xuiMenuBarIsOpen(f->bar) && !xuiMenuIsOpen(f->last_menu));
	CHECK(xuiGetFocusWidget(f->context) == f->before && xuiMenuBarGetHoverIndex(f->bar) == -1);

	int selects = f->selects;
	key(f, VK_F10, 0x44);
	key(f, VK_END, 0x14f);
	CHECK(xuiMenuBarGetHoverIndex(f->bar) == LAST);
	bar_mouse(f, WM_MOUSEMOVE, BLANK);
	CHECK(xuiMenuBarGetHoverIndex(f->bar) == LAST && !xuiMenuBarIsOpen(f->bar));
	bar_mouse(f, WM_MOUSEMOVE, COMMAND);
	CHECK(xuiMenuBarGetHoverIndex(f->bar) == COMMAND && f->selects == selects);
	key(f, VK_RETURN, 0x1c);
	CHECK(f->selects == selects + 1 && f->index == COMMAND && f->value == 10);
	CHECK(xuiGetFocusWidget(f->context) == f->before);
	bar_mouse(f, WM_MOUSEMOVE, LAST);
	CHECK(xuiMenuBarGetHoverIndex(f->bar) == LAST && !xuiMenuBarIsOpen(f->bar));
	bar_mouse(f, WM_MOUSEMOVE, DISABLED);
	CHECK(xuiMenuBarGetHoverIndex(f->bar) == -1 && xuiGetFocusWidget(f->context) == f->before);
}

static void alt_edge(fixture_t* f, UINT scan, int down, int repeat, int ctrl)
{
	BYTE state[256];
	CHECK(GetKeyboardState(state));
	state[VK_MENU] = state[scan == 0x138 ? VK_RMENU : VK_LMENU] = down ? 0x80 : 0;
	state[VK_CONTROL] = state[VK_LCONTROL] = ctrl ? 0x80 : 0;
	CHECK(SetKeyboardState(state));
	SendMessageW(f->window, down ? WM_SYSKEYDOWN : WM_SYSKEYUP, VK_MENU,
		(LPARAM)(1u | (scan << 16) | 0x20000000u |
			(down ? (repeat ? 0x40000000u : 0u) : 0xc0000000u)));
}

static void test_alt_down(fixture_t* f)
{
	const char* items[] = {"First", "Second"};
	const xui_combobox_desc_t desc = {.iSize = sizeof(desc), .iMode = XUI_COMBOBOX_MODE_SELECT,
		.iItemCount = 2, .arrItems = items};
	xui_widget combo = NULL;
	int status = xuiComboBoxCreate(f->context, &combo, &desc);
	if (status == XUI_OK) status = xuiWidgetSetRect(combo, (xui_rect_t){180, 80, 180, 28});
	if (status == XUI_OK) status = xuiWidgetAddChild(f->root, combo);
	if (status == XUI_OK) status = xuiLayout(f->context);
	if (status == XUI_OK) status = xuiSetFocusWidget(f->context, combo);
	CHECK(status == XUI_OK);
	if (status == XUI_OK) {
		key_with_alt(f, VK_DOWN, 0x150, 1);
		CHECK(xuiComboBoxIsOpen(combo) && xuiGetFocusWidget(f->context) != f->bar &&
			!xuiMenuBarIsOpen(f->bar));
		CHECK(xuiComboBoxClose(combo) == XUI_OK);
	}
	if (combo) xuiWidgetDestroy(combo);
	CHECK(xuiSetFocusWidget(f->context, f->before) == XUI_OK);
	CHECK(pump(f) == XUI_OK);
}

static void test_alt_blocked_by_modal(fixture_t* f)
{
	const xui_popup_desc_t desc = {.iSize = sizeof(desc), .pOwner = f->before, .bModal = 1,
		.iFocusPolicy = XUI_POPUP_FOCUS_POPUP, .iOutsidePolicy = XUI_POPUP_OUTSIDE_IGNORE,
		.fContentWidth = 160, .fContentHeight = 100};
	xui_widget modal = NULL;
	int status = xuiPopupCreate(f->context, &modal, &desc);
	if (status == XUI_OK) status = xuiPopupSetOpen(modal, 1);
	if (status == XUI_OK) status = pump(f);
	CHECK(status == XUI_OK);
	if (status == XUI_OK) {
		CHECK(xuiGetFocusWidget(f->context) == modal && xuiWidgetGetEffectiveFocusable(f->bar));
		alt_edge(f, 0x38, 1, 0, 0);
		alt_edge(f, 0x38, 0, 0, 0);
		status = pump(f);
		printf("Bare Alt behind modal: pump=%d, modal focus=%d, bar hover=%d\n",
			status, xuiGetFocusWidget(f->context) == modal, xuiMenuBarGetHoverIndex(f->bar));
		CHECK(status == XUI_OK && xuiPopupIsOpen(modal) && xuiGetFocusWidget(f->context) == modal &&
			xuiMenuBarGetHoverIndex(f->bar) == -1 && !xuiMenuBarIsOpen(f->bar));
		key(f, VK_F10, 0x44);
		CHECK(xuiPopupIsOpen(modal) && xuiGetFocusWidget(f->context) == modal &&
			xuiMenuBarGetHoverIndex(f->bar) == -1 && !xuiMenuBarIsOpen(f->bar));
	}
	if (modal) {
		CHECK(xuiPopupSetOpen(modal, 0) == XUI_OK);
		xuiWidgetDestroy(modal);
	}
	CHECK(xuiGetFocusWidget(f->context) == f->before && pump(f) == XUI_OK);
}

static void test_bare_alt(fixture_t* f)
{
	BYTE saved[256], state[256] = {0};
	int selects = f->selects;
	if (!GetKeyboardState(saved) || !SetKeyboardState(state)) { CHECK(0); return; }

	alt_edge(f, 0x38, 1, 0, 0);
	CHECK(pump(f) == XUI_OK);
	int focused_on_down = xuiGetFocusWidget(f->context) == f->bar;
	CHECK(xuiGetFocusWidget(f->context) == f->before && !xuiMenuBarIsOpen(f->bar));
	alt_edge(f, 0x38, 1, 1, 0);
	CHECK(pump(f) == XUI_OK);
	CHECK(xuiGetFocusWidget(f->context) == f->before);
	alt_edge(f, 0x38, 0, 0, 0);
	CHECK(pump(f) == XUI_OK);
	printf("Bare Alt HWND: down focus=%d, up focus=%d, up hover=%d, up open=%d\n", focused_on_down,
		xuiGetFocusWidget(f->context) == f->bar, xuiMenuBarGetHoverIndex(f->bar), xuiMenuBarIsOpen(f->bar));
	CHECK(xuiGetFocusWidget(f->context) == f->bar && xuiMenuBarGetHoverIndex(f->bar) == COMMAND &&
		!xuiMenuBarIsOpen(f->bar));
	alt_edge(f, 0x38, 0, 0, 0);
	CHECK(pump(f) == XUI_OK);
	CHECK(xuiGetFocusWidget(f->context) == f->bar);
	alt_edge(f, 0x38, 1, 0, 0);
	alt_edge(f, 0x38, 0, 0, 0);
	CHECK(pump(f) == XUI_OK);
	CHECK(xuiGetFocusWidget(f->context) == f->before && xuiMenuBarGetHoverIndex(f->bar) == -1);
	CHECK(xuiMenuBarClose(f->bar) == XUI_OK); /* Keep later cases independent on baseline. */

	test_alt_down(f);
	key_with_alt(f, 'Q', 0x10, 1);
	CHECK(xuiGetFocusWidget(f->context) == f->before && !xuiMenuBarIsOpen(f->bar));
	SendMessageW(f->window, WM_KEYDOWN, 'Q', 0x00100001u);
	alt_edge(f, 0x38, 1, 0, 0);
	alt_edge(f, 0x38, 0, 0, 0);
	SendMessageW(f->window, WM_KEYUP, 'Q', 0xc0100001u);
	CHECK(pump(f) == XUI_OK);
	CHECK(xuiGetFocusWidget(f->context) == f->before && !xuiMenuBarIsOpen(f->bar));
	alt_edge(f, 0x138, 1, 0, 1);
	SendMessageW(f->window, WM_KEYUP, VK_CONTROL, 0xc01d0001u);
	alt_edge(f, 0x138, 0, 0, 0);
	CHECK(pump(f) == XUI_OK);
	CHECK(xuiGetFocusWidget(f->context) == f->before && !xuiMenuBarIsOpen(f->bar));

	alt_edge(f, 0x38, 1, 0, 0);
	SendMessageW(f->window, WM_KILLFOCUS, 0, 0);
	SendMessageW(f->window, WM_SETFOCUS, 0, 0);
	alt_edge(f, 0x38, 0, 0, 0);
	CHECK(pump(f) == XUI_OK);
	CHECK(xuiGetFocusWidget(f->context) == f->before && !xuiMenuBarIsOpen(f->bar));

	key_with_alt(f, 'M', 0x32, 1);
	CHECK(xuiMenuBarGetOpenMenu(f->bar) == f->middle_menu && xuiGetFocusWidget(f->context) == f->bar);
	key_with_alt(f, 'Q', 0x10, 1);
	CHECK(xuiMenuBarGetOpenMenu(f->bar) == f->middle_menu && xuiGetFocusWidget(f->context) == f->bar);
	alt_edge(f, 0x138, 1, 0, 1);
	SendMessageW(f->window, WM_KEYDOWN, 'L', 0x00260001u);
	SendMessageW(f->window, WM_KEYUP, 'L', 0xc0260001u);
	alt_edge(f, 0x138, 0, 0, 1);
	CHECK(pump(f) == XUI_OK);
	printf("AltGr+L with Middle open: heading=%d\n", xuiMenuBarGetOpenIndex(f->bar));
	CHECK(xuiMenuBarGetOpenMenu(f->bar) == f->middle_menu && !xuiMenuIsOpen(f->last_menu));
	alt_edge(f, 0x138, 1, 0, 0);
	alt_edge(f, 0x138, 0, 0, 0);
	CHECK(pump(f) == XUI_OK);
	CHECK(!xuiMenuBarIsOpen(f->bar) && !xuiMenuIsOpen(f->middle_menu) &&
		xuiGetFocusWidget(f->context) == f->before);
	CHECK(xuiMenuBarClose(f->bar) == XUI_OK);
	CHECK(f->f10 == 0 && f->selects == selects);
	CHECK(xuiHotKeyUnregister(f->context, f->before, XUI_KEY_F10, 0) == XUI_OK);
	test_alt_blocked_by_modal(f);
	CHECK(SetKeyboardState(saved));
}

static void test_disabled_click(fixture_t* f)
{
	int selects = f->selects;
	click(f, LAST);
	CHECK(xuiMenuBarGetOpenMenu(f->bar) == f->last_menu && xuiMenuIsOpen(f->last_menu));
	bar_mouse(f, WM_MOUSEMOVE, DISABLED);
	CHECK(xuiMenuBarGetOpenMenu(f->bar) == f->last_menu && xuiMenuGetHoverIndex(f->last_menu) == 1);
	bar_mouse(f, WM_LBUTTONDOWN, DISABLED);
	int open_after_down = xuiMenuBarGetOpenIndex(f->bar);
	bar_mouse(f, WM_LBUTTONUP, DISABLED);
	int open_after_up = xuiMenuBarGetOpenIndex(f->bar);
	printf("Disabled heading: down=%d, up=%d, dropdown=%d, bar focus=%d, callbacks=%d\n",
		open_after_down, open_after_up, xuiMenuIsOpen(f->last_menu),
		xuiGetFocusWidget(f->context) == f->bar, f->selects - selects);
	CHECK(open_after_down == LAST && open_after_up == LAST && xuiMenuIsOpen(f->last_menu) &&
		xuiMenuGetHoverIndex(f->last_menu) == 1 && xuiGetFocusWidget(f->context) == f->bar);
	CHECK(!xuiMenuIsOpen(f->disabled_menu) && f->selects == selects);
	CHECK(xuiMenuBarClose(f->bar) == XUI_OK && xuiGetFocusWidget(f->context) == f->before);

	click(f, LAST);
	CHECK(xuiMenuBarGetOpenMenu(f->bar) == f->last_menu);
	click(f, BLANK);
	CHECK(!xuiMenuBarIsOpen(f->bar) && !xuiMenuIsOpen(f->last_menu) &&
		xuiGetFocusWidget(f->context) == f->before);
	click(f, LAST);
	CHECK(xuiMenuBarGetOpenMenu(f->bar) == f->last_menu);
	click(f, LAST);
	CHECK(!xuiMenuBarIsOpen(f->bar) && !xuiMenuIsOpen(f->last_menu) &&
		xuiGetFocusWidget(f->context) == f->before && f->selects == selects);
}

static void test_switch_recovery(fixture_t* f)
{
	int selects = f->selects;
	click(f, LAST);
	CHECK(xuiMenuBarGetOpenMenu(f->bar) == f->last_menu && xuiMenuBarGetHoverIndex(f->bar) == LAST);
	const int inactive[] = {DISABLED, BLANK};
	for (size_t i = 0; i < sizeof(inactive) / sizeof(inactive[0]); ++i) {
		bar_mouse(f, WM_MOUSEMOVE, LAST);
		CHECK(xuiMenuBarGetHoverIndex(f->bar) == LAST);
		bar_mouse(f, WM_MOUSEMOVE, inactive[i]);
		int hover = xuiMenuBarGetHoverIndex(f->bar);
		xui_accessible_node_t heading = {.iSize = sizeof(heading)};
		CHECK(xuiWidgetGetAccessibleNode(f->bar, LAST + 1, &heading) == XUI_OK);
		printf("Open dropdown over %s: heading=%d, open=%d, dropdown hover=%d\n",
			inactive[i] == DISABLED ? "disabled heading" : "blank space",
			hover, xuiMenuBarGetOpenIndex(f->bar), xuiMenuGetHoverIndex(f->last_menu));
		CHECK(hover == LAST && (heading.iState & XUI_ACCESSIBLE_STATE_SELECTED) &&
			(heading.iState & XUI_ACCESSIBLE_STATE_EXPANDED));
		CHECK(xuiMenuBarGetOpenMenu(f->bar) == f->last_menu && xuiMenuIsOpen(f->last_menu) &&
			xuiMenuGetHoverIndex(f->last_menu) == 1 && xuiGetFocusWidget(f->context) == f->bar);
		CHECK(!xuiMenuIsOpen(f->disabled_menu) && f->selects == selects);
	}

	bar_mouse(f, WM_MOUSEMOVE, MIDDLE);
	CHECK(xuiMenuBarGetOpenMenu(f->bar) == f->middle_menu && xuiMenuBarGetHoverIndex(f->bar) == MIDDLE &&
		!xuiMenuIsOpen(f->last_menu) && xuiMenuGetHoverIndex(f->middle_menu) == 1 &&
		xuiGetFocusWidget(f->context) == f->bar);
	bar_mouse(f, WM_MOUSEMOVE, DISABLED);
	key(f, VK_RIGHT, 0x14d);
	CHECK(xuiMenuBarGetOpenMenu(f->bar) == f->last_menu && !xuiMenuIsOpen(f->middle_menu));
	key_with_alt(f, 'D', 0x20, 1);
	CHECK(xuiMenuBarGetOpenMenu(f->bar) == f->last_menu && !xuiMenuIsOpen(f->disabled_menu) &&
		f->selects == selects);
	key(f, VK_DOWN, 0x150);
	key(f, VK_RIGHT, 0x14d);
	CHECK(xuiMenuIsOpen(f->submenu) && xuiGetFocusWidget(f->context) == f->submenu);
	key_with_alt(f, 'M', 0x32, 1);
	CHECK(xuiMenuBarGetOpenMenu(f->bar) == f->middle_menu && !xuiMenuIsOpen(f->last_menu) &&
		!xuiMenuIsOpen(f->submenu) && xuiGetFocusWidget(f->context) == f->bar && f->selects == selects);
	key(f, VK_RETURN, 0x1c);
	CHECK(!xuiMenuBarIsOpen(f->bar) && !xuiMenuIsOpen(f->middle_menu) &&
		xuiGetFocusWidget(f->context) == f->before);
	CHECK(f->selects == selects + 1 && f->index == 1 && f->value == 20);

	click(f, LAST);
	bar_mouse(f, WM_MOUSEMOVE, BLANK);
	bar_mouse(f, WM_LBUTTONDOWN, BLANK);
	CHECK(!xuiMenuBarIsOpen(f->bar) && !xuiMenuIsOpen(f->last_menu) &&
		xuiGetFocusWidget(f->context) == f->before);
	bar_mouse(f, WM_LBUTTONUP, BLANK);
	CHECK(!xuiMenuBarIsOpen(f->bar) && xuiGetFocusWidget(f->context) == f->before);
	key_with_alt(f, 'L', 0x26, 1);
	CHECK(xuiMenuBarGetOpenMenu(f->bar) == f->last_menu && xuiMenuBarGetHoverIndex(f->bar) == LAST &&
		xuiGetFocusWidget(f->context) == f->bar);
	key(f, VK_ESCAPE, 0x01);
	CHECK(!xuiMenuBarIsOpen(f->bar) && !xuiMenuIsOpen(f->last_menu) &&
		xuiGetFocusWidget(f->context) == f->before && f->selects == selects + 1);
}

static void test_submenu_routing(fixture_t* f)
{
	const int recent = 2, other = 3;
	key(f, VK_F10, 0x44);
	key(f, VK_END, 0x14f);
	key(f, VK_RETURN, 0x1c);
	key(f, VK_DOWN, 0x150);
	CHECK(xuiMenuBarGetOpenMenu(f->bar) == f->last_menu && xuiMenuGetHoverIndex(f->last_menu) == recent);
	key(f, VK_RIGHT, 0x14d);
	CHECK(xuiMenuIsOpen(f->submenu) && xuiGetFocusWidget(f->context) == f->submenu);
	key(f, VK_LEFT, 0x14b);
	CHECK(!xuiMenuIsOpen(f->submenu) && xuiMenuBarGetOpenMenu(f->bar) == f->last_menu &&
		xuiGetFocusWidget(f->context) == f->bar);

	CHECK(xuiLayout(f->context) == XUI_OK);
	xui_rect_t world = xuiWidgetGetWorldRect(f->last_menu);
	xui_rect_t from = xuiMenuGetItemRect(f->last_menu, recent);
	xui_rect_t to = xuiMenuGetItemRect(f->last_menu, other);
	CHECK(world.fW > 16 && from.fH > 0 && to.fH > 0);
	int x1 = (int)(world.fX + 8), y1 = (int)(world.fY + from.fY + from.fH / 2);
	int x2 = (int)(world.fX + world.fW - 8), y2 = (int)(world.fY + to.fY + to.fH / 2);
	CHECK(xuiHitTest(f->context, x1, y1, XUI_WIDGET_HIT_DEFAULT) == f->last_menu);
	mouse(f, WM_MOUSEMOVE, x1, y1);
	key(f, VK_RIGHT, 0x14d);
	CHECK(xuiMenuIsOpen(f->submenu));
	CHECK(xuiLayout(f->context) == XUI_OK);
	xui_rect_t child = xuiPopupGetPopupRect(xuiMenuGetPopupWidget(f->submenu));
	if (x2 >= (int)child.fX - 4) x2 = (int)child.fX - 4;
	CHECK(x2 > x1 && child.fX > world.fX);
	CHECK(xuiHitTest(f->context, x2, y2, XUI_WIDGET_HIT_DEFAULT) == f->last_menu);
	mouse(f, WM_MOUSEMOVE, x2, y2);
	CHECK(xuiMenuGetHoverIndex(f->last_menu) == recent && xuiMenuIsOpen(f->submenu));
	CHECK(xuiUpdate(f->context, 0.31f) == XUI_OK);
	printf("Submenu aim timeout: parent hover=%d, submenu open=%d\n",
		xuiMenuGetHoverIndex(f->last_menu), xuiMenuIsOpen(f->submenu));
	CHECK(xuiMenuGetHoverIndex(f->last_menu) == other && !xuiMenuIsOpen(f->submenu));
	key(f, VK_ESCAPE, 0x01);
	CHECK(!xuiMenuBarIsOpen(f->bar) && xuiGetFocusWidget(f->context) == f->before);
}

static void test_open_heading_mutation(fixture_t* f)
{
	int selects = f->selects;
	key(f, VK_F10, 0x44);
	key(f, VK_END, 0x14f);
	key(f, VK_RETURN, 0x1c);
	key(f, VK_DOWN, 0x150);
	key(f, VK_RIGHT, 0x14d);
	CHECK(xuiMenuBarGetOpenMenu(f->bar) == f->last_menu && xuiMenuIsOpen(f->submenu));
	CHECK(xuiGetFocusWidget(f->context) == f->submenu);

	CHECK(xuiMenuBarSetItemMenu(f->bar, COMMAND, f->disabled_menu) == XUI_OK);
	CHECK(xuiMenuBarGetOpenMenu(f->bar) == f->last_menu && xuiMenuIsOpen(f->submenu));
	CHECK(xuiGetFocusWidget(f->context) == f->submenu);
	CHECK(xuiMenuBarSetItemMenu(f->bar, COMMAND, NULL) == XUI_OK);

	CHECK(xuiMenuBarSetItemMenu(f->bar, LAST, f->disabled_menu) == XUI_OK);
	CHECK(pump(f) == XUI_OK);
	printf("Replace open heading: dropdown=%d submenu=%d invoker focus=%d hover=%d\n",
		xuiMenuIsOpen(f->last_menu), xuiMenuIsOpen(f->submenu),
		xuiGetFocusWidget(f->context) == f->before, xuiMenuBarGetHoverIndex(f->bar));
	CHECK(xuiMenuBarGetOpenIndex(f->bar) == -1 && xuiMenuBarGetActiveIndex(f->bar) == -1 &&
		!xuiMenuIsOpen(f->last_menu) && !xuiMenuIsOpen(f->submenu) && f->selects == selects);
	CHECK(xuiGetFocusWidget(f->context) == f->before && xuiMenuBarGetHoverIndex(f->bar) == -1);
	/* Recover independently so baseline failures cannot contaminate the next mutation. */
	CHECK(xuiMenuBarClose(f->bar) == XUI_OK && xuiGetFocusWidget(f->context) == f->before);
	CHECK(pump(f) == XUI_OK);

	key(f, VK_F10, 0x44);
	key(f, VK_END, 0x14f);
	key(f, VK_RETURN, 0x1c);
	CHECK(xuiMenuBarGetOpenMenu(f->bar) == f->disabled_menu && xuiGetFocusWidget(f->context) == f->bar);
	CHECK(xuiMenuBarSetItemEnabled(f->bar, LAST, 0) == XUI_OK);
	CHECK(pump(f) == XUI_OK);
	printf("Disable open heading: dropdown=%d invoker focus=%d\n",
		xuiMenuIsOpen(f->disabled_menu), xuiGetFocusWidget(f->context) == f->before);
	CHECK(!xuiMenuBarIsOpen(f->bar) && !xuiMenuIsOpen(f->disabled_menu) && f->selects == selects);
	CHECK(!xuiMenuBarIsItemEnabled(f->bar, LAST) && xuiGetFocusWidget(f->context) == f->before);
	CHECK(xuiMenuBarClose(f->bar) == XUI_OK && xuiGetFocusWidget(f->context) == f->before);
	CHECK(xuiMenuBarSetItemEnabled(f->bar, LAST, 1) == XUI_OK);
	CHECK(xuiMenuBarSetItemMenu(f->bar, LAST, f->last_menu) == XUI_OK);
	CHECK(pump(f) == XUI_OK);

	key(f, VK_F10, 0x44);
	key(f, VK_END, 0x14f);
	key(f, VK_RETURN, 0x1c);
	CHECK(xuiMenuBarGetOpenMenu(f->bar) == f->last_menu);
	key(f, VK_ESCAPE, 0x01);
	CHECK(!xuiMenuBarIsOpen(f->bar) && xuiGetFocusWidget(f->context) == f->before && f->selects == selects);
}

static void test_command_press_focus_transfer(fixture_t* f)
{
	int selects = f->selects;

	bar_mouse(f, WM_LBUTTONDOWN, COMMAND);
	CHECK(xuiGetFocusWidget(f->context) == f->bar && xuiGetPointerCapture(f->context) == f->bar &&
		xuiMenuBarGetActiveIndex(f->bar) == COMMAND && f->selects == selects);
	CHECK(xuiSetFocusWidget(f->context, f->before) == XUI_OK && pump(f) == XUI_OK);
	printf("Command after blur: capture=%d, active=%d\n", xuiGetPointerCapture(f->context) == f->bar,
		xuiMenuBarGetActiveIndex(f->bar));
	CHECK(xuiGetFocusWidget(f->context) == f->before && xuiGetPointerCapture(f->context) == NULL &&
		xuiMenuBarGetActiveIndex(f->bar) == -1 && xuiMenuBarGetHoverIndex(f->bar) == -1);
	bar_mouse(f, WM_LBUTTONUP, COMMAND);
	printf("Command release after blur: callbacks=%d\n", f->selects - selects);
	CHECK(f->selects == selects && xuiGetFocusWidget(f->context) == f->before && !xuiMenuBarIsOpen(f->bar));

	/* Both focus changes are queued before dispatch: checking current focus alone misses the blur. */
	selects = f->selects;
	bar_mouse(f, WM_LBUTTONDOWN, COMMAND);
	CHECK(xuiSetFocusWidget(f->context, f->before) == XUI_OK);
	CHECK(xuiSetFocusWidget(f->context, f->bar) == XUI_OK && pump(f) == XUI_OK);
	bar_mouse(f, WM_LBUTTONUP, COMMAND);
	printf("Command release after queued focus round trip: callbacks=%d\n", f->selects - selects);
	CHECK(f->selects == selects && xuiGetFocusWidget(f->context) == f->bar &&
		xuiMenuBarGetActiveIndex(f->bar) == -1 && xuiGetPointerCapture(f->context) == NULL);

	CHECK(xuiSetFocusWidget(f->context, f->before) == XUI_OK && pump(f) == XUI_OK);
	selects = f->selects;
	click(f, COMMAND);
	CHECK(f->selects == selects + 1 && f->index == COMMAND && f->value == 10 &&
		xuiGetFocusWidget(f->context) == f->before && xuiGetPointerCapture(f->context) == NULL);
}

static void test_command_press_mutation(fixture_t* f)
{
	const xui_menubar_item_t replacement = {
		.sText = "&First replacement", .iState = XUI_MENUBAR_ITEM_ENABLED, .iValue = 90
	};
	int selects = f->selects;

	bar_mouse(f, WM_LBUTTONDOWN, COMMAND);
	CHECK(xuiGetPointerCapture(f->context) == f->bar && xuiMenuBarGetActiveIndex(f->bar) == COMMAND);
	CHECK(xuiMenuBarOpenItem(f->bar, MIDDLE) == XUI_OK && pump(f) == XUI_OK);
	CHECK(xuiGetPointerCapture(f->context) == NULL && xuiMenuBarGetOpenMenu(f->bar) == f->middle_menu);
	bar_mouse(f, WM_LBUTTONUP, COMMAND);
	CHECK(f->selects == selects && xuiMenuBarGetOpenMenu(f->bar) == f->middle_menu &&
		xuiGetFocusWidget(f->context) == f->bar);
	CHECK(xuiMenuBarClose(f->bar) == XUI_OK && pump(f) == XUI_OK && xuiGetFocusWidget(f->context) == f->before);

	POINT press = bar_point(f, COMMAND);
	mouse(f, WM_LBUTTONDOWN, press.x, press.y);
	CHECK(xuiGetPointerCapture(f->context) == f->bar && xuiMenuBarGetActiveIndex(f->bar) == COMMAND);
	CHECK(xuiMenuBarSetItems(f->bar, &replacement, 1) == XUI_OK && xuiLayout(f->context) == XUI_OK && pump(f) == XUI_OK);
	CHECK(xuiGetPointerCapture(f->context) == NULL && xuiMenuBarGetActiveIndex(f->bar) == -1 &&
		xuiGetFocusWidget(f->context) == f->before);
	xui_rect_t bar = xuiWidgetGetWorldRect(f->bar), title = xuiMenuBarGetItemRect(f->bar, COMMAND);
	CHECK(press.x >= bar.fX + title.fX && press.x < bar.fX + title.fX + title.fW &&
		press.y >= bar.fY + title.fY && press.y < bar.fY + title.fY + title.fH);
	mouse(f, WM_LBUTTONUP, press.x, press.y);
	CHECK(f->selects == selects && !xuiMenuBarIsOpen(f->bar));
	click(f, COMMAND);
	CHECK(f->selects == selects + 1 && f->index == COMMAND && f->value == replacement.iValue &&
		xuiGetFocusWidget(f->context) == f->before && xuiGetPointerCapture(f->context) == NULL);
}

static void test_f10_without_enabled_title(fixture_t* f)
{
	const xui_menubar_item_t disabled = {.sText = "&Unavailable"};
	const xui_menubar_item_t enabled = {
		.sText = "&Available", .iState = XUI_MENUBAR_ITEM_ENABLED, .iValue = 91
	};
	const int selects = f->selects;
	for (int count = 0; count <= 1; ++count) {
		CHECK(xuiMenuBarSetItems(f->bar, count ? &disabled : NULL, count) == XUI_OK);
		CHECK(xuiGetFocusWidget(f->context) == f->before && pump(f) == XUI_OK);
		key(f, VK_F10, 0x44);
		printf("F10 with %s bar: invoker focus=%d, bar focus=%d, hover=%d\n",
			count ? "all-disabled" : "empty", xuiGetFocusWidget(f->context) == f->before,
			xuiGetFocusWidget(f->context) == f->bar, xuiMenuBarGetHoverIndex(f->bar));
		CHECK(xuiGetFocusWidget(f->context) == f->before);
		CHECK(xuiMenuBarGetHoverIndex(f->bar) == -1 && !xuiMenuBarIsOpen(f->bar) && f->selects == selects);
		CHECK(xuiMenuBarClose(f->bar) == XUI_OK && pump(f) == XUI_OK);
	}

	xui_widget eligible = NULL;
	int status = xuiMenuBarCreate(f->context, &eligible, NULL);
	if (status == XUI_OK) status = xuiWidgetAddChild(f->root, eligible);
	if (status == XUI_OK) status = xuiMenuBarSetItems(eligible, &enabled, 1);
	if (status == XUI_OK) status = xuiLayout(f->context);
	if (status == XUI_OK) status = pump(f);
	CHECK(status == XUI_OK);
	if (status == XUI_OK) {
		key(f, VK_F10, 0x44);
		printf("F10 fallback: eligible bar focus=%d, disabled bar focus=%d\n",
			xuiGetFocusWidget(f->context) == eligible, xuiGetFocusWidget(f->context) == f->bar);
		CHECK(xuiGetFocusWidget(f->context) == eligible && xuiMenuBarGetHoverIndex(eligible) == 0);
		CHECK(xuiMenuBarGetHoverIndex(f->bar) == -1 && !xuiMenuBarIsOpen(eligible));
		key(f, VK_F10, 0x44);
		CHECK(xuiGetFocusWidget(f->context) == f->before && xuiMenuBarGetHoverIndex(eligible) == -1);
		CHECK(f->selects == selects);
	}
	if (eligible) xuiWidgetDestroy(eligible);
}

static void test_held_activation(fixture_t* f)
{
	CHECK(xuiHotKeyUnregister(f->context, f->before, XUI_KEY_F10, 0) == XUI_OK);
	CHECK(xuiMenuBarClose(f->bar) == XUI_OK && xuiSetFocusWidget(f->context, f->before) == XUI_OK && pump(f) == XUI_OK);
	const int fallback = f->f10;
	key_edge(f, VK_F10, 0x44, 0);
	CHECK(xuiGetFocusWidget(f->context) == f->bar && xuiMenuBarGetHoverIndex(f->bar) == COMMAND);
	key_edge(f, VK_F10, 0x44, 1);
	CHECK(xuiGetFocusWidget(f->context) == f->bar && xuiMenuBarGetHoverIndex(f->bar) == COMMAND);
	key_edge(f, VK_F10, 0x44, 1);
	CHECK(xuiGetFocusWidget(f->context) == f->bar && xuiMenuBarGetHoverIndex(f->bar) == COMMAND);
	key_edge(f, VK_F10, 0x44, -1);
	key(f, VK_F10, 0x44);
	CHECK(xuiGetFocusWidget(f->context) == f->before && xuiMenuBarGetHoverIndex(f->bar) == -1 && f->f10 == fallback);

	const struct { UINT vk, scan; } activation[] = {{VK_RETURN, 0x1c}, {VK_SPACE, 0x39}};
	for (int i = 0; i < 2; ++i) {
		const UINT vk = activation[i].vk, scan = activation[i].scan;
		const int select_before = f->selects;
		key(f, VK_F10, 0x44);
		CHECK(xuiGetFocusWidget(f->context) == f->bar && xuiMenuBarSetHoverIndex(f->bar, LAST) == XUI_OK);
		key_edge(f, vk, scan, 0);
		/* Exercise both the bar's dispatch path and the focused popup's own handler. */
		if (vk == VK_SPACE) CHECK(xuiSetFocusWidget(f->context, f->last_menu) == XUI_OK && pump(f) == XUI_OK);
		xui_widget dropdown_focus = xuiGetFocusWidget(f->context);
		CHECK((dropdown_focus == f->bar || dropdown_focus == f->last_menu) && xuiMenuIsOpen(f->last_menu) &&
			xuiMenuGetHoverIndex(f->last_menu) == 1 && f->selects == select_before);
		key_edge(f, vk, scan, 1);
		key_edge(f, vk, scan, -1);
		CHECK(xuiGetFocusWidget(f->context) == dropdown_focus && xuiMenuIsOpen(f->last_menu) && f->selects == select_before);
		/* Recover the baseline's prematurely committed menu to finish the same scenarios. */
		if (!xuiMenuIsOpen(f->last_menu)) (void)xuiMenuBarOpenItem(f->bar, LAST);
		CHECK(xuiMenuIsOpen(f->last_menu) && pump(f) == XUI_OK);
		key_edge(f, VK_DOWN, 0x150, 0);
		CHECK(xuiMenuGetHoverIndex(f->last_menu) == 2);
		key_edge(f, VK_DOWN, 0x150, 1);
		CHECK(xuiMenuGetHoverIndex(f->last_menu) == 3);
		key_edge(f, VK_DOWN, 0x150, -1);
		const int fresh_select = f->selects;
		key_edge(f, vk, scan, 0);
		key_edge(f, vk, scan, -1);
		CHECK(!xuiMenuIsOpen(f->last_menu) && f->selects == fresh_select + 1);
		CHECK(xuiMenuBarClose(f->bar) == XUI_OK && xuiSetFocusWidget(f->context, f->before) == XUI_OK && pump(f) == XUI_OK);
	}
}

static int frame(void* user)
{
	fixture_t f = {0};
	(void)user;
	ran = setup(&f);
	if (ran) {
		test_bare_alt(&f);
		test_navigation(&f);
		test_disabled_click(&f);
		test_switch_recovery(&f);
		test_submenu_routing(&f);
		test_open_heading_mutation(&f);
		test_command_press_focus_transfer(&f);
		test_command_press_mutation(&f);
		test_f10_without_enabled_title(&f);
	}
	else fprintf(stderr, "MenuBar Win32 fixture setup failed\n");
	if (f.context) xuiDestroy(f.context);
	if (ran) {
		fixture_t held = {0};
		const int ready = setup(&held);
		CHECK(ready);
		if (ready) test_held_activation(&held);
		if (held.context) xuiDestroy(held.context);
	}
	xgeQuit();
	return XGE_OK;
}

static DWORD WINAPI run_on_desktop(void* desktop)
{
	if (!SetThreadDesktop((HDESK)desktop)) {
		fprintf(stderr, "Cannot attach to private Win32 desktop (%lu)\n", GetLastError());
		return 2;
	}
	const xge_desc_t desc = {.sTitle = "MenuBar Win32 navigation", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) { status = xgeRun(frame, NULL); xgeUnit(); }
	printf("MenuBar Win32 navigation: %d checks, %d failures; ran=%d, status=%d\n",
		checks, failures, ran, status);
	return status != XGE_OK || !ran ? 2 : failures != 0;
}

int main(void)
{
	WCHAR name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	if (!original) {
		fprintf(stderr, "Cannot get original Win32 desktop (%lu)\n", GetLastError());
		return 2;
	}
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-MenuBar-Audit-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(original)) {
		fprintf(stderr, "Cannot prepare private Win32 desktop (%lu)\n", GetLastError());
		return 2;
	}
	HANDLE thread = CreateThread(NULL, 0, run_on_desktop, desktop, 0, NULL);
	DWORD result = 2;
	if (!thread || WaitForSingleObject(thread, 30000) != WAIT_OBJECT_0 || !GetExitCodeThread(thread, &result)) {
		fprintf(stderr, "Private Win32 window thread did not complete\n");
		if (thread) CloseHandle(thread);
		return 2;
	}
	CloseHandle(thread);
	if (!CloseDesktop(desktop)) {
		DWORD error = GetLastError();
		/* Windows releases a still-attached desktop when this process exits. */
		if (error != ERROR_BUSY) {
			fprintf(stderr, "Cannot release private Win32 desktop (%lu)\n", error);
			return 2;
		}
	}
	return (int)result;
}
