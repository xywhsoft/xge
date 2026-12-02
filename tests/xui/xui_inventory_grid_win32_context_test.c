#include "xge.h"
#include "xui.h"

#include <windows.h>
#include <stdio.h>
#include <string.h>

enum { WIDTH = 180, HEIGHT = 140, CURRENT = 15, FIRST = 1, SECOND = 3 };

typedef struct fixture_t {
	HWND window;
	xui_context context;
	xui_widget grid, alternate;
	int calls, slot, selected, reserved, redirected;
	float x, y;
} fixture_t;

static int failures, ran;

#define CHECK(expr) ((expr) ? 1 : (++failures, fprintf(stderr, "InventoryGrid context line %d: %s\n", __LINE__, #expr), 0))
#define REQUIRE(expr) do { if (!CHECK(expr)) goto done; } while (0)
#define OK(expr) ((expr) == XUI_OK)

static void on_context(xui_widget grid, int slot, float x, float y, void* user)
{
	(void)grid;
	fixture_t* f = user;
	++f->calls;
	f->slot = slot;
	f->x = x;
	f->y = y;
}

static void on_select(xui_widget grid, int slot, void* user)
{
	(void)grid;
	(void)slot;
	++((fixture_t*)user)->selected;
}

static int pump(const fixture_t* f)
{
	return OK(xuiProxyXgePumpInput(f->context)) && OK(xuiDispatchPendingEvents(f->context));
}

static int send_key(const fixture_t* f, UINT vk, uint32_t mods, int repeats)
{
	BYTE saved[256], keys[256];
	if (!GetKeyboardState(saved)) return 0;
	memcpy(keys, saved, sizeof(keys));
	keys[VK_SHIFT] = (mods & XUI_MOD_SHIFT) ? 0x80 : 0;
	keys[VK_CONTROL] = (mods & XUI_MOD_CTRL) ? 0x80 : 0;
	keys[VK_MENU] = keys[VK_LWIN] = keys[VK_RWIN] = 0;
	if (!SetKeyboardState(keys)) return 0;
	const UINT down = vk == VK_F10 ? WM_SYSKEYDOWN : WM_KEYDOWN;
	const UINT up = vk == VK_F10 ? WM_SYSKEYUP : WM_KEYUP;
	const LPARAM key = 1u | ((vk == VK_F10 ? 0x44u : 0x15du) << 16);
	SendMessageW(f->window, down, vk, key);
	for (int i = 0; i < repeats; ++i) SendMessageW(f->window, down, vk, key | 0x40000000u);
	SendMessageW(f->window, up, vk, key | 0xc0000000u);
	return SetKeyboardState(saved) && pump(f);
}

static int reserve_shortcut(xui_widget widget, const xui_event_t* event, void* user)
{
	(void)widget;
	if (event->iKey != XUI_KEY_F10 || event->iModifiers != XUI_MOD_SHIFT) return XUI_OK;
	++((fixture_t*)user)->reserved;
	return XUI_EVENT_DISPATCH_STOP;
}

static int move_focus(xui_widget widget, const xui_event_t* event, void* user)
{
	fixture_t* f = user;
	return event->iKey == XUI_KEY_CONTEXT_MENU ? xuiSetFocusWidget(xuiWidgetGetContext(widget), f->alternate) : XUI_OK;
}

static int unexpected_context(xui_widget widget, const xui_event_t* event, void* user)
{
	(void)widget;
	(void)event;
	++((fixture_t*)user)->redirected;
	return XUI_EVENT_DISPATCH_STOP;
}

static int keyboard_slot(fixture_t* f, int offscreen, UINT vk)
{
	xui_rect_t before, after;
	const xui_rect_t world = xuiWidgetGetWorldRect(f->grid);
	const xui_rect_t clip = xuiWidgetGetContentRect(f->grid);
	f->calls = f->selected = 0;
	if (!CHECK(OK(xuiInventoryGridSetSelected(f->grid, FIRST, 1, 0)) &&
		OK(xuiInventoryGridSetSelected(f->grid, SECOND, 1, 0)) &&
		OK(xuiInventoryGridSetCurrent(f->grid, CURRENT, 0)) &&
		(!offscreen || OK(xuiInventoryGridSetScrollOffset(f->grid, 0, 0))) &&
		OK(xuiInventoryGridGetSlotRect(f->grid, CURRENT, &before)) &&
		(offscreen ? before.fY >= clip.fY + clip.fH : before.fY + before.fH <= clip.fY + clip.fH))) return 0;
	if (!CHECK(send_key(f, vk, vk == VK_F10 ? XUI_MOD_SHIFT : 0, 0) &&
		OK(xuiInventoryGridGetSlotRect(f->grid, CURRENT, &after)))) return 0;
	printf("%s %s: calls=%d slot=%d anchor=(%g,%g) rowY=%d->%d selects=%d\n",
		vk == VK_F10 ? "Shift+F10" : "Menu", offscreen ? "offscreen" : "visible", f->calls,
		f->slot, f->x, f->y, before.fY, after.fY, f->selected);
	const int target = CHECK(f->calls == 1 && f->slot == CURRENT && f->x == world.fX + after.fX &&
		f->y == world.fY + after.fY + after.fH && after.fY >= clip.fY &&
		after.fY + after.fH <= clip.fY + clip.fH);
	const int selection = CHECK(xuiInventoryGridGetCurrent(f->grid) == CURRENT && f->selected == 0 &&
		xuiInventoryGridGetSelected(f->grid, FIRST) && xuiInventoryGridGetSelected(f->grid, SECOND) &&
		!xuiInventoryGridGetSelected(f->grid, CURRENT));
	return target && selection;
}

static void run(HWND window)
{
	fixture_t f = {.window = window};
	xui_widget root = NULL;
	const xui_inventory_grid_desc_t desc = {.iSize = sizeof(desc), .iSlotCount = 48, .bHasLayout = 1,
		.tLayout = {.iColumns = 4, .iSelectionMode = XUI_INVENTORY_SELECTION_MULTI,
			.fSlotSize = 20, .fSlotGap = 4, .fPadding = 2}};
	REQUIRE(OK(xuiCreate(&f.context)) && OK(xuiWidgetCreate(f.context, &root)) &&
		OK(xuiSetRootWidget(f.context, root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) &&
		OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) && OK(xuiInventoryGridCreate(f.context, &f.grid, &desc)) &&
		OK(xuiWidgetAddChild(root, f.grid)) && OK(xuiWidgetSetRect(f.grid, (xui_rect_t){13, 17, 111, 53})) &&
		OK(xuiInventoryGridSetContextCallback(f.grid, on_context, &f)) &&
		OK(xuiInventoryGridSetSelectCallback(f.grid, on_select, &f)) && OK(xuiLayout(f.context)) &&
		OK(xuiSetFocusWidget(f.context, f.grid)) && pump(&f));
	ran = 1;
	const int visible = keyboard_slot(&f, 0, VK_APPS);
	/* Restore the initial selection before testing with the focus scrolled out. */
	REQUIRE(OK(xuiInventoryGridSetSelected(f.grid, CURRENT, 0, 0)));
	const int offscreen = keyboard_slot(&f, 1, VK_APPS);
	const int shiftOffscreen = keyboard_slot(&f, 1, VK_F10);
	const xui_rect_t world = xuiWidgetGetWorldRect(f.grid);
	f.calls = f.selected = 0;
	REQUIRE(OK(xuiInventoryGridSetCurrent(f.grid, -1, 0)) && send_key(&f, VK_APPS, 0, 0));
	const int noCurrent = CHECK(f.calls == 1 && f.slot == -1 && f.x == world.fX &&
		f.y == world.fY + world.fH && f.selected == 0);
	xui_rect_t mouseSlot;
	REQUIRE(OK(xuiInventoryGridSetScrollOffset(f.grid, 0, 0)) &&
		OK(xuiInventoryGridGetSlotRect(f.grid, 2, &mouseSlot)));
	const int x = world.fX + mouseSlot.fX + 3, y = world.fY + mouseSlot.fY + 4;
	f.calls = f.selected = 0;
	SendMessageW(window, WM_RBUTTONDOWN, MK_RBUTTON, MAKELPARAM(x, y));
	REQUIRE(pump(&f));
	SendMessageW(window, WM_RBUTTONUP, 0, MAKELPARAM(x, y));
	REQUIRE(pump(&f));
	const int mouse = CHECK(f.calls == 1 && f.slot == 2 && f.x == x && f.y == y &&
		f.selected == 1 && xuiInventoryGridGetSelected(f.grid, 2));
	f.calls = 0;
	REQUIRE(send_key(&f, VK_F10, 0, 0) && send_key(&f, VK_F10, XUI_MOD_SHIFT | XUI_MOD_CTRL, 0));
	const int onlyShift = CHECK(f.calls == 0);
	REQUIRE(send_key(&f, VK_APPS, 0, 2));
	const int menuRepeat = CHECK(f.calls == 1);
	f.calls = 0;
	REQUIRE(send_key(&f, VK_F10, XUI_MOD_SHIFT, 2));
	const int shiftRepeat = CHECK(f.calls == 1);

	f.calls = 0;
	REQUIRE(OK(xuiHotKeyRegister(f.context, root, XUI_KEY_F10, XUI_MOD_SHIFT, reserve_shortcut, &f)) &&
		send_key(&f, VK_F10, XUI_MOD_SHIFT, 0));
	const int hotkey = CHECK(f.reserved == 1 && f.calls == 0);
	REQUIRE(OK(xuiWidgetSetEventHandler(f.grid, XUI_EVENT_KEY_DOWN, reserve_shortcut, &f)) &&
		send_key(&f, VK_F10, XUI_MOD_SHIFT, 0));
	const int focusedHandler = CHECK(f.reserved == 2 && f.calls == 0);
	REQUIRE(OK(xuiWidgetCreate(f.context, &f.alternate)) && OK(xuiWidgetAddChild(root, f.alternate)) &&
		OK(xuiWidgetSetRect(f.alternate, (xui_rect_t){138, 17, 26, 26})) && OK(xuiWidgetSetFocusable(f.alternate, 1)) &&
		OK(xuiWidgetSetEventHandler(f.alternate, XUI_EVENT_CONTEXT_MENU, unexpected_context, &f)) &&
		OK(xuiWidgetSetEventHandler(f.grid, XUI_EVENT_KEY_DOWN, move_focus, &f)) && send_key(&f, VK_APPS, 0, 0));
	const int unchangedTarget = CHECK(xuiGetFocusWidget(f.context) == f.alternate && f.calls == 0 && f.redirected == 0);
	f.calls = f.redirected = 0;
	REQUIRE(OK(xuiSetFocusWidget(f.context, NULL)) && send_key(&f, VK_APPS, 0, 0));
	const int noFocus = CHECK(xuiGetFocusWidget(f.context) == NULL && f.calls == 0 && f.redirected == 0);
	printf("InventoryGrid Win32 context: %d/12 scenarios passed\n", visible + offscreen + shiftOffscreen +
		noCurrent + mouse + onlyShift + menuRepeat + shiftRepeat + hotkey + focusedHandler + unchangedTarget + noFocus);
done:
	if (f.context) xuiDestroy(f.context);
}

static int frame(void* user)
{
	(void)user;
	HWND window = (HWND)xgePlatformNativeHandle();
	if (CHECK(window && IsWindow(window))) {
		ShowWindow(window, SW_HIDE);
		run(window);
	}
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	char name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	snprintf(name, sizeof(name), "XUI-Inventory-Context-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	const xge_desc_t desc = {.iWidth = WIDTH, .iHeight = HEIGHT, .iFlags = XGE_INIT_OFFSCREEN,
		.iRunMode = XGE_RUN_GAME_LOOP, .sTitle = "InventoryGrid context test"};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	if (status != XGE_OK) fprintf(stderr, "InventoryGrid context backend status=%d\n", status);
	return status != XGE_OK || !ran ? 2 : failures != 0;
}
