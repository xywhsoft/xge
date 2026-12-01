#include "xui.h"

#include <stdio.h>

#define CHECK(expr, message) do { \
	if ( !(expr) ) { fprintf(stderr, "%s: %s\n", name, message); goto cleanup; } \
} while (0)

typedef struct select_probe_t {
	int calls;
	int last;
} select_probe_t;

static void on_select(xui_widget grid, int slot, void* user)
{
	(void)grid;
	select_probe_t* probe = user;
	probe->calls++;
	probe->last = slot;
}

static int press_key(xui_context context, int key, uint32_t modifiers)
{
	return xuiInputKeyDown(context, key, modifiers) == XUI_OK &&
		xuiDispatchPendingEvents(context) == XUI_OK &&
		xuiInputKeyUp(context, key, modifiers) == XUI_OK &&
		xuiDispatchPendingEvents(context) == XUI_OK;
}

static int check_reveal(const char* name, int mode, uint32_t modifiers, int key)
{
	enum { SLOT_COUNT = 18, FIRST = 1, LAST = SLOT_COUNT - 2 };
	const int target = key == XUI_KEY_HOME ? FIRST : LAST;
	const int shift = (modifiers & XUI_MOD_SHIFT) != 0;
	const xui_inventory_grid_desc_t desc = {
		.iSize = sizeof(desc), .iSlotCount = SLOT_COUNT, .bHasLayout = 1,
		.tLayout = {.iColumns = 3, .iSelectionMode = mode,
			.fSlotSize = 20, .fSlotGap = 4, .fPadding = 2}
	};
	const xui_inventory_slot_t disabled = {.iSize = sizeof(disabled), .iFlags = XUI_INVENTORY_SLOT_DISABLED};
	const xui_inventory_slot_t locked = {.iSize = sizeof(locked), .iFlags = XUI_INVENTORY_SLOT_LOCKED};
	xui_context context = NULL;
	xui_widget grid = NULL;
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	xui_inventory_slot_t slot;
	xui_scroll_model_t before, after;
	select_probe_t probe = {.last = -1};
	int pass = 0;

	CHECK(xuiCreate(&context) == XUI_OK &&
		xuiInventoryGridCreate(context, &grid, &desc) == XUI_OK &&
		xuiSetRootWidget(context, grid) == XUI_OK &&
		xuiSetViewportSize(context, 76, 50) == XUI_OK &&
		xuiWidgetSetRect(grid, (xui_rect_t){0, 0, 76, 50}) == XUI_OK &&
		xuiInventoryGridSetSlot(grid, 0, &disabled) == XUI_OK &&
		xuiInventoryGridSetSlot(grid, 8, &disabled) == XUI_OK &&
		xuiInventoryGridSetSlot(grid, SLOT_COUNT - 1, &locked) == XUI_OK &&
		xuiInventoryGridSetSelectCallback(grid, on_select, &probe) == XUI_OK &&
		xuiLayout(context) == XUI_OK && xuiSetFocusWidget(context, grid) == XUI_OK,
		"create and focus the scrollable grid");

	CHECK(press_key(context, key == XUI_KEY_HOME ? XUI_KEY_END : XUI_KEY_HOME, 0) &&
		xuiInventoryGridGetCurrent(grid) == (key == XUI_KEY_HOME ? LAST : FIRST) &&
		press_key(context, key, modifiers) && xuiInventoryGridGetCurrent(grid) == target &&
		xuiInventoryGridGetSlot(grid, target, &slot) == XUI_OK &&
		(slot.iFlags & XUI_INVENTORY_SLOT_EMPTY) != 0 &&
		xuiWidgetGetAccessibleNode(grid, (size_t)target + 1, &node) == XUI_OK &&
		(node.iState & XUI_ACCESSIBLE_STATE_FOCUSED) != 0 &&
		(node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) == 0,
		"first navigation skips disabled/locked endpoints and reveals an enabled empty slot");
	CHECK(probe.calls == (modifiers == XUI_MOD_CTRL ? 1 : 2) &&
		probe.last == (modifiers == XUI_MOD_CTRL ? FIRST : target),
		"first navigation notifies only when selection or current changes");

	int selected[SLOT_COUNT];
	for ( int i = 0; i < SLOT_COUNT; ++i ) selected[i] = xuiInventoryGridGetSelected(grid, i);
	CHECK(!selected[0] && !selected[8] && !selected[SLOT_COUNT - 1] &&
		selected[target] == (mode != XUI_INVENTORY_SELECTION_NONE && modifiers != XUI_MOD_CTRL) &&
		selected[FIRST + 1] == shift, "selection flags respect mode, disabled slots, and range extension");

	CHECK(xuiInventoryGridSetScrollOffset(grid, 0, key == XUI_KEY_HOME ? 1000 : 0) == XUI_OK &&
		xuiInventoryGridGetScrollSnapshot(grid, &before) == XUI_OK &&
		xuiWidgetGetAccessibleNode(grid, (size_t)target + 1, &node) == XUI_OK &&
		(node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) != 0,
		"manual scroll takes the current slot out of view");
	const int calls = probe.calls;
	const int changes = xuiInventoryGridGetChangeCount(grid);
	CHECK(press_key(context, key, modifiers) &&
		xuiInventoryGridGetScrollSnapshot(grid, &after) == XUI_OK &&
		xuiWidgetGetAccessibleNode(grid, (size_t)target + 1, &node) == XUI_OK,
		"repeat navigation and read the resulting geometry");
	printf("%s: scrollY %.0f -> %.0f, current=%d, select callbacks=%d\n",
		name, before.fScrollY, after.fScrollY, xuiInventoryGridGetCurrent(grid), probe.calls);
	CHECK((key == XUI_KEY_HOME ? after.fScrollY < before.fScrollY : after.fScrollY > before.fScrollY) &&
		(node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) == 0 &&
		(node.iState & XUI_ACCESSIBLE_STATE_FOCUSED) != 0,
		"repeat navigation must bring the existing current slot back into view");
	CHECK(xuiInventoryGridGetCurrent(grid) == target && probe.calls == calls &&
		xuiInventoryGridGetChangeCount(grid) == changes, "reveal does not publish a selection change");
	for ( int i = 0; i < SLOT_COUNT; ++i ) {
		CHECK(xuiInventoryGridGetSelected(grid, i) == selected[i], "reveal preserves the selection");
	}
	CHECK(press_key(context, key, modifiers) && xuiInventoryGridGetScrollSnapshot(grid, &before) == XUI_OK &&
		before.fScrollY == after.fScrollY && probe.calls == calls &&
		xuiInventoryGridGetChangeCount(grid) == changes, "already visible navigation remains a no-op");
	pass = 1;

cleanup:
	if ( context != NULL && xuiDestroyChecked(context) != XUI_OK ) pass = 0;
	return pass;
}

int main(void)
{
	int pass = 1;
	pass &= check_reveal("single End", XUI_INVENTORY_SELECTION_SINGLE, 0, XUI_KEY_END);
	pass &= check_reveal("multi Home", XUI_INVENTORY_SELECTION_MULTI, 0, XUI_KEY_HOME);
	pass &= check_reveal("multi Shift+End", XUI_INVENTORY_SELECTION_MULTI, XUI_MOD_SHIFT, XUI_KEY_END);
	pass &= check_reveal("no selection End", XUI_INVENTORY_SELECTION_NONE, 0, XUI_KEY_END);
	pass &= check_reveal("multi Ctrl+End", XUI_INVENTORY_SELECTION_MULTI, XUI_MOD_CTRL, XUI_KEY_END);
	return pass ? 0 : 1;
}
