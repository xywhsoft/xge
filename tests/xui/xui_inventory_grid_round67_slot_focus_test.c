#include "xui.h"

#include <stdio.h>

#define CHECK(expr, message) do { \
	if ( !(expr) ) { fprintf(stderr, "%s: %s\n", name, message); goto cleanup; } \
} while (0)

enum { SLOT_COUNT = 12, CURRENT = 4, SELECTED = 8 };

typedef struct probe_t {
	xui_widget grid;
	int selects;
	int activates;
	int activated_slot;
	int focus_events;
	int selection_events;
} probe_t;

static void on_select(xui_widget grid, int slot, void* user)
{
	(void)grid;
	(void)slot;
	((probe_t*)user)->selects++;
}

static void on_activate(xui_widget grid, int slot, int button, void* user)
{
	(void)grid;
	(void)button;
	probe_t* probe = user;
	probe->activates++;
	probe->activated_slot = slot;
}

static void on_accessibility(xui_context context, xui_widget grid,
	const xui_accessibility_event_t* event, void* user)
{
	(void)context;
	probe_t* probe = user;
	if ( grid != probe->grid ) return;
	if ( event->iType == XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED ) probe->focus_events++;
	if ( event->iType == XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED ) probe->selection_events++;
}

static int press_key(xui_context context, int key)
{
	return xuiInputKeyDown(context, key, 0) == XUI_OK &&
		xuiDispatchPendingEvents(context) == XUI_OK &&
		xuiInputKeyUp(context, key, 0) == XUI_OK &&
		xuiDispatchPendingEvents(context) == XUI_OK;
}

static int setup(xui_context* context, xui_widget* grid, int mode, probe_t* probe)
{
	const xui_inventory_grid_desc_t desc = {
		.iSize = sizeof(desc), .iSlotCount = SLOT_COUNT, .bHasLayout = 1,
		.tLayout = {.iColumns = 3, .iSelectionMode = mode,
			.fSlotSize = 20, .fSlotGap = 4, .fPadding = 2}
	};
	return xuiCreate(context) == XUI_OK &&
		xuiInventoryGridCreate(*context, grid, &desc) == XUI_OK &&
		(probe->grid = *grid) != NULL &&
		xuiSetRootWidget(*context, *grid) == XUI_OK &&
		xuiSetViewportSize(*context, 76, 100) == XUI_OK &&
		xuiWidgetSetRect(*grid, (xui_rect_t){0, 0, 76, 100}) == XUI_OK &&
		xuiInventoryGridSetSelectCallback(*grid, on_select, probe) == XUI_OK &&
		xuiInventoryGridSetActivateCallback(*grid, on_activate, probe) == XUI_OK &&
		xuiSetAccessibilityEventCallback(*context, on_accessibility, probe) == XUI_OK &&
		xuiLayout(*context) == XUI_OK && xuiSetFocusWidget(*context, *grid) == XUI_OK;
}

static int check_invalidation(const char* name, int mode, uint32_t flag)
{
	xui_context context = NULL;
	xui_widget grid = NULL;
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	const xui_inventory_slot_t disabled = {.iSize = sizeof(disabled), .iFlags = flag};
	const xui_inventory_slot_content_t locked = {.tSettings = {.iFlags = flag}};
	probe_t probe = {0};
	int pass = 0;
	const int selectable = mode != XUI_INVENTORY_SELECTION_NONE;

	CHECK(setup(&context, &grid, mode, &probe) && press_key(context, XUI_KEY_HOME) &&
		press_key(context, XUI_KEY_DOWN) && press_key(context, XUI_KEY_RIGHT) &&
		xuiInventoryGridGetCurrent(grid) == CURRENT &&
		xuiInventoryGridGetSelected(grid, CURRENT) == selectable &&
		xuiWidgetGetAccessibleNode(grid, CURRENT + 1, &node) == XUI_OK &&
		(node.iState & XUI_ACCESSIBLE_STATE_FOCUSED) && xuiUpdate(context, 0.0f) == XUI_OK,
		"navigate to and focus the current slot");
	probe.focus_events = probe.selection_events = 0;
	const int changes = xuiInventoryGridGetChangeCount(grid);
	const int selects = probe.selects;
	CHECK((flag == XUI_INVENTORY_SLOT_DISABLED ? xuiInventoryGridSetSlot(grid, CURRENT, &disabled) :
		xuiInventoryGridSetSlotContent(grid, CURRENT, &locked)) == XUI_OK &&
		xuiWidgetGetAccessibleNode(grid, CURRENT + 1, &node) == XUI_OK &&
		(node.iState & XUI_ACCESSIBLE_STATE_DISABLED) &&
		!xuiInventoryGridGetSelected(grid, CURRENT), "make the current slot unavailable and deselect it");
	const int current_after = xuiInventoryGridGetCurrent(grid);
	const int focused_after = (node.iState & XUI_ACCESSIBLE_STATE_FOCUSED) != 0;
	CHECK(xuiUpdate(context, 0.0f) == XUI_OK, "flush accessibility events from the slot update");
	const int focus_events = probe.focus_events;
	const int selection_events = probe.selection_events;
	CHECK(xuiGetFocusWidget(context) == grid && xuiInventoryGridGetChangeCount(grid) == changes + 1 &&
		probe.selects == selects && press_key(context, XUI_KEY_ENTER) && probe.activates == 0 &&
		press_key(context, XUI_KEY_RIGHT), "keep widget focus, do not activate unavailable slot, and navigate again");
	printf("%s: unavailable current=%d, focused=%d, next Right=%d\n", name, current_after,
		focused_after, xuiInventoryGridGetCurrent(grid));
	CHECK(current_after == -1 && !focused_after && xuiInventoryGridGetCurrent(grid) == 0 &&
		xuiInventoryGridGetSelected(grid, 0) == selectable,
		"unavailable slot must lose focus and the next key must restart navigation");
	CHECK(focus_events == 1 && selection_events == selectable,
		"publish focus loss and report a selection change only if the slot was selected");
	pass = 1;

cleanup:
	if ( context != NULL && xuiDestroyChecked(context) != XUI_OK ) pass = 0;
	return pass;
}

static int check_single_refresh(const char* name, int refresh_slot)
{
	xui_context context = NULL;
	xui_widget grid = NULL;
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	const xui_inventory_slot_content_t content = {.sText = "refreshed item",
		.tSettings = {.iFlags = refresh_slot == SELECTED ? XUI_INVENTORY_SLOT_SELECTED : 0}};
	const xui_inventory_slot_content_t new_selection = {.sText = "new selection",
		.tSettings = {.iFlags = XUI_INVENTORY_SLOT_SELECTED}};
	const xui_inventory_slot_content_t locked = {.tSettings = {.iFlags = XUI_INVENTORY_SLOT_LOCKED}};
	probe_t probe = {0};
	int pass = 0;

	CHECK(setup(&context, &grid, XUI_INVENTORY_SELECTION_SINGLE, &probe) &&
		xuiInventoryGridSetSelected(grid, SELECTED, 1, 0) == XUI_OK &&
		xuiInventoryGridSetCurrent(grid, CURRENT, 0) == XUI_OK &&
		xuiWidgetGetAccessibleNode(grid, CURRENT + 1, &node) == XUI_OK &&
		(node.iState & XUI_ACCESSIBLE_STATE_FOCUSED) && xuiInventoryGridGetSelected(grid, SELECTED),
		"set a separate single selection and current slot");
	CHECK(xuiInventoryGridSetSlotContent(grid, refresh_slot, &content) == XUI_OK &&
		xuiWidgetGetAccessibleNode(grid, CURRENT + 1, &node) == XUI_OK &&
		press_key(context, XUI_KEY_ENTER), "refresh item content and activate the focused slot");
	printf("%s: current=%d, selected=%d, activated=%d\n", name, xuiInventoryGridGetCurrent(grid),
		xuiInventoryGridGetSelected(grid, SELECTED), probe.activated_slot);
	CHECK(xuiInventoryGridGetCurrent(grid) == CURRENT && (node.iState & XUI_ACCESSIBLE_STATE_FOCUSED) &&
		xuiInventoryGridGetSelected(grid, SELECTED) && !xuiInventoryGridGetSelected(grid, CURRENT) &&
		probe.selects == 0 && probe.activates == 1 && probe.activated_slot == CURRENT,
		"an item refresh must not move independent keyboard focus or change selection");
	CHECK(xuiInventoryGridSetSlotContent(grid, 2, &new_selection) == XUI_OK &&
		xuiInventoryGridGetSelected(grid, 2) && !xuiInventoryGridGetSelected(grid, SELECTED) &&
		xuiInventoryGridGetCurrent(grid) == 2, "a newly selected slot still replaces the single selection");
	CHECK(xuiInventoryGridSetCurrent(grid, CURRENT, 0) == XUI_OK &&
		xuiInventoryGridSetSlotContent(grid, CURRENT, &locked) == XUI_OK &&
		xuiInventoryGridGetCurrent(grid) == 2 && xuiInventoryGridGetSelected(grid, 2),
		"unavailable focus can still fall back to the existing single selection");
	pass = 1;

cleanup:
	if ( context != NULL && xuiDestroyChecked(context) != XUI_OK ) pass = 0;
	return pass;
}

int main(void)
{
	int pass = 1;
	pass &= check_invalidation("single disable", XUI_INVENTORY_SELECTION_SINGLE, XUI_INVENTORY_SLOT_DISABLED);
	pass &= check_invalidation("single lock", XUI_INVENTORY_SELECTION_SINGLE, XUI_INVENTORY_SLOT_LOCKED);
	pass &= check_invalidation("none disable", XUI_INVENTORY_SELECTION_NONE, XUI_INVENTORY_SLOT_DISABLED);
	pass &= check_invalidation("none lock", XUI_INVENTORY_SELECTION_NONE, XUI_INVENTORY_SLOT_LOCKED);
	pass &= check_invalidation("multi disable", XUI_INVENTORY_SELECTION_MULTI, XUI_INVENTORY_SLOT_DISABLED);
	pass &= check_invalidation("multi lock", XUI_INVENTORY_SELECTION_MULTI, XUI_INVENTORY_SLOT_LOCKED);
	pass &= check_single_refresh("single refresh unrelated slot", 6);
	pass &= check_single_refresh("single refresh selected slot", SELECTED);
	return pass ? 0 : 1;
}
