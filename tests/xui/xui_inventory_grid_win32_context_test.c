#include "xge.h"
#include "xui.h"

#include <windows.h>
#include <stdio.h>

enum { WIDTH = 180, HEIGHT = 140, CURRENT = 15, FIRST = 1, SECOND = 3 };

typedef struct fixture_t {
	HWND window;
	xui_context context;
	xui_widget grid;
	int calls, slot, selected;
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

static int menu_key(const fixture_t* f)
{
	const LPARAM key = 1u | (0x15du << 16);
	SendMessageW(f->window, WM_KEYDOWN, VK_APPS, key);
	SendMessageW(f->window, WM_KEYUP, VK_APPS, key | 0xc0000000u);
	return pump(f);
}

static int keyboard_slot(fixture_t* f, int offscreen)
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
	if (!CHECK(menu_key(f) && OK(xuiInventoryGridGetSlotRect(f->grid, CURRENT, &after)))) return 0;
	printf("%s: slot=%d anchor=(%g,%g) rowY=%d->%d selects=%d\n",
		offscreen ? "offscreen" : "visible", f->slot, f->x, f->y, before.fY, after.fY, f->selected);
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
	const int visible = keyboard_slot(&f, 0);
	/* Restore the initial selection before testing with the focus scrolled out. */
	REQUIRE(OK(xuiInventoryGridSetSelected(f.grid, CURRENT, 0, 0)));
	const int offscreen = keyboard_slot(&f, 1);
	const xui_rect_t world = xuiWidgetGetWorldRect(f.grid);
	f.calls = f.selected = 0;
	REQUIRE(OK(xuiInventoryGridSetCurrent(f.grid, -1, 0)) && menu_key(&f));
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
	printf("InventoryGrid Win32 context: %d/4 scenarios passed\n", visible + offscreen + noCurrent + mouse);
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
