#include "xge.h"
#include "xui_test_proxy.h"

#include <windows.h>
#include <stdio.h>
#include <string.h>

enum { WIDTH = 400, HEIGHT = 240, BLANK = -1, COMMAND = 0, DISABLED = 1, LAST = 2 };

typedef struct fixture_t {
	xui_test_proxy_state_t proxy;
	xui_context context;
	xui_widget root, before, bar, disabled_menu, last_menu;
	HWND window;
	RECT client;
	int selects, index, value;
} fixture_t;

static int checks, failures, ran;
#define CHECK(expr) do { ++checks; if (!(expr)) { ++failures; \
	fprintf(stderr, "MenuBar Win32 line %d: %s\n", __LINE__, #expr); } } while (0)

static int pump(fixture_t* f)
{
	int status = xuiProxyXgePumpInput(f->context);
	return status == XUI_OK ? xuiDispatchPendingEvents(f->context) : status;
}

static void key(fixture_t* f, UINT vk, UINT scan)
{
	BYTE saved[256], state[256];
	UINT down = vk == VK_F10 ? WM_SYSKEYDOWN : WM_KEYDOWN;
	UINT up = vk == VK_F10 ? WM_SYSKEYUP : WM_KEYUP;
	LPARAM bits = 1 | (scan << 16);
	if (!GetKeyboardState(saved)) { CHECK(0); return; }
	memcpy(state, saved, sizeof(state));
	state[VK_SHIFT] = state[VK_CONTROL] = state[VK_MENU] = state[VK_LWIN] = state[VK_RWIN] = 0;
	if (!SetKeyboardState(state)) { CHECK(0); return; }
	SendMessageW(f->window, down, vk, bits);
	SendMessageW(f->window, up, vk, bits | 0xc0000000u);
	CHECK(SetKeyboardState(saved));
	CHECK(pump(f) == XUI_OK);
}

static void move(fixture_t* f, int item)
{
	xui_rect_t world = xuiWidgetGetWorldRect(f->bar);
	xui_rect_t hit = item == BLANK ? (xui_rect_t){world.fW - 14, 4, 10, 20} :
		xuiMenuBarGetItemRect(f->bar, item);
	int x = (int)(world.fX + hit.fX + hit.fW / 2);
	int y = (int)(world.fY + hit.fY + hit.fH / 2);
	CHECK(hit.fW > 0 && hit.fH > 0 && xuiHitTest(f->context, x, y, XUI_WIDGET_HIT_DEFAULT) == f->bar);
	SendMessageW(f->window, WM_MOUSEMOVE, 0,
		MAKELPARAM(MulDiv(x, f->client.right, WIDTH), MulDiv(y, f->client.bottom, HEIGHT)));
	CHECK(pump(f) == XUI_OK);
}

static void select_item(xui_widget bar, int index, int value, void* user)
{
	fixture_t* f = user;
	(void)bar;
	++f->selects;
	f->index = index;
	f->value = value;
}

static int setup(fixture_t* f)
{
	const xui_menu_item_t choices[] = {
		{.sText = "Unavailable", .iType = XUI_MENU_ITEM_NORMAL},
		{.sText = "Available", .iType = XUI_MENU_ITEM_NORMAL, .iState = XUI_MENU_ITEM_ENABLED},
	};
	f->window = (HWND)xgePlatformNativeHandle();
	if (!f->window) return 0;
	ShowWindow(f->window, SW_HIDE);
	xuiTestProxyInit(&f->proxy);
	if (!GetClientRect(f->window, &f->client) || f->client.right <= 0 || f->client.bottom <= 0 ||
		xuiCreate(&f->context) != XUI_OK || xuiSetProxy(f->context, &f->proxy.tProxy) != XUI_OK ||
		xuiSetViewportSize(f->context, WIDTH, HEIGHT) != XUI_OK ||
		xuiWidgetCreate(f->context, &f->root) != XUI_OK || xuiSetRootWidget(f->context, f->root) != XUI_OK ||
		xuiWidgetCreate(f->context, &f->before) != XUI_OK ||
		xuiWidgetSetRect(f->before, (xui_rect_t){20, 80, 100, 28}) != XUI_OK ||
		xuiWidgetSetFocusable(f->before, 1) != XUI_OK || xuiWidgetAddChild(f->root, f->before) != XUI_OK ||
		xuiMenuCreate(f->context, &f->disabled_menu, NULL) != XUI_OK ||
		xuiMenuCreate(f->context, &f->last_menu, NULL) != XUI_OK ||
		xuiMenuSetItems(f->disabled_menu, choices, 2) != XUI_OK ||
		xuiMenuSetItems(f->last_menu, choices, 2) != XUI_OK ||
		xuiMenuBarCreate(f->context, &f->bar, NULL) != XUI_OK ||
		xuiWidgetSetRect(f->bar, (xui_rect_t){20, 20, 360, 28}) != XUI_OK ||
		xuiWidgetAddChild(f->root, f->bar) != XUI_OK) return 0;
	const xui_menubar_item_t items[] = {
		[COMMAND] = {.sText = "&First", .iState = XUI_MENUBAR_ITEM_ENABLED, .iValue = 10},
		[DISABLED] = {.sText = "&Disabled", .pMenu = f->disabled_menu},
		[LAST] = {.sText = "&Last", .pMenu = f->last_menu, .iState = XUI_MENUBAR_ITEM_ENABLED},
	};
	return xuiMenuBarSetItems(f->bar, items, 3) == XUI_OK &&
		xuiMenuBarSetSelect(f->bar, select_item, f) == XUI_OK && xuiLayout(f->context) == XUI_OK &&
		pump(f) == XUI_OK && xuiSetFocusWidget(f->context, f->before) == XUI_OK && pump(f) == XUI_OK;
}

static void test_navigation(fixture_t* f)
{
	key(f, VK_F10, 0x44);
	CHECK(xuiGetFocusWidget(f->context) == f->bar && xuiMenuBarGetHoverIndex(f->bar) == COMMAND);
	key(f, VK_END, 0x14f);
	CHECK(xuiMenuBarGetHoverIndex(f->bar) == LAST && !xuiMenuBarIsOpen(f->bar));
	move(f, DISABLED);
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
	move(f, BLANK);
	CHECK(xuiMenuBarGetHoverIndex(f->bar) == LAST && !xuiMenuBarIsOpen(f->bar));
	move(f, COMMAND);
	CHECK(xuiMenuBarGetHoverIndex(f->bar) == COMMAND && f->selects == selects);
	key(f, VK_RETURN, 0x1c);
	CHECK(f->selects == selects + 1 && f->index == COMMAND && f->value == 10);
	CHECK(xuiGetFocusWidget(f->context) == f->before);
	move(f, LAST);
	CHECK(xuiMenuBarGetHoverIndex(f->bar) == LAST && !xuiMenuBarIsOpen(f->bar));
	move(f, DISABLED);
	CHECK(xuiMenuBarGetHoverIndex(f->bar) == -1 && xuiGetFocusWidget(f->context) == f->before);
}

static int frame(void* user)
{
	fixture_t f = {0};
	(void)user;
	ran = setup(&f);
	if (ran) test_navigation(&f);
	else fprintf(stderr, "MenuBar Win32 fixture setup failed\n");
	if (f.context) xuiDestroy(f.context);
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	WCHAR name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-MenuBar-Audit-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	const xge_desc_t desc = {.sTitle = "MenuBar Win32 navigation", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) { status = xgeRun(frame, NULL); xgeUnit(); }
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("MenuBar Win32 navigation: %d checks, %d failures; ran=%d, status=%d\n",
		checks, failures, ran, status);
	return status != XGE_OK || !ran ? 2 : failures != 0;
}
