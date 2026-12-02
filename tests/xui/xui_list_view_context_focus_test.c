#include "xui.h"

#include <stdio.h>

enum { ROW_COUNT = 32, ANCHOR = 3, SELECTED = 4, FOCUSED = 5, REPLACEMENT = 7, TOUCH = 42 };
typedef enum context_case_t { INDEPENDENT, OFFSCREEN, FOCUS_ONLY, NO_CURRENT, POINTER, REENTRY } context_case_t;

typedef struct fixture_t {
	xui_context context;
	xui_widget list;
	int calls, index, cancel_calls, cancel_result;
	float x, y;
} fixture_t;

#define CHECK(expr, message) do { \
	if ( !(expr) ) { fprintf(stderr, "%s: %s\n", name, message); goto cleanup; } \
} while (0)

static int on_context(xui_widget list, int index, float x, float y, void* user)
{
	(void)list;
	fixture_t* fixture = user;
	fixture->calls++;
	fixture->index = index;
	fixture->x = x;
	fixture->y = y;
	return XUI_EVENT_DISPATCH_STOP;
}

static void cancel_thumb(xui_widget bar, void* user)
{
	fixture_t* fixture = user;
	fixture->cancel_calls++;
	fixture->cancel_result = xuiReleasePointerCaptureEx(fixture->context, TOUCH, XUI_POINTER_TYPE_TOUCH, bar);
	if ( fixture->cancel_result == XUI_OK )
		fixture->cancel_result = xuiListViewSetItemSelected(fixture->list, REPLACEMENT, 1);
}

static int press_key(xui_context context, int key, uint32_t modifiers)
{
	return xuiInputKeyDown(context, key, modifiers) == XUI_OK && xuiDispatchPendingEvents(context) == XUI_OK &&
		xuiInputKeyUp(context, key, modifiers) == XUI_OK && xuiDispatchPendingEvents(context) == XUI_OK;
}

static int right_click(xui_context context, float x, float y)
{
	int button = XUI_POINTER_BUTTON_RIGHT;
	return xuiInputPointerDown(context, x, y, button, button) == XUI_OK &&
		xuiDispatchPendingEvents(context) == XUI_OK &&
		xuiInputPointerUp(context, x, y, button, 0) == XUI_OK && xuiDispatchPendingEvents(context) == XUI_OK;
}

static int arm_thumb(fixture_t* fixture, xui_widget bar)
{
	xui_rect_t world = xuiWidgetGetWorldRect(bar);
	xui_rect_t thumb = xuiScrollBarGetThumbRect(bar);
	int x = world.fX + thumb.fX + thumb.fW / 2;
	int y = world.fY + thumb.fY + thumb.fH / 2;
	int left = XUI_POINTER_BUTTON_LEFT;
	return xuiInputPointerDownEx(fixture->context, TOUCH, XUI_POINTER_TYPE_TOUCH, x, y, left, left) == XUI_OK &&
		xuiDispatchPendingEvents(fixture->context) == XUI_OK &&
		xuiGetPointerCaptureEx(fixture->context, TOUCH, XUI_POINTER_TYPE_TOUCH) == bar &&
		xuiScrollBarGetActivePart(bar) == XUI_SCROLLBAR_PART_THUMB &&
		xuiWidgetSetCancelAction(bar, cancel_thumb, fixture) == XUI_OK;
}

static int run_case(const char* name, context_case_t mode)
{
	const char* rows[ROW_COUNT];
	fixture_t fixture = {.index = -1};
	const int has_range = mode != NO_CURRENT && mode != FOCUS_ONLY;
	const int focused = mode == NO_CURRENT ? -1 : mode == FOCUS_ONLY ? ROW_COUNT - 1 : FOCUSED;
	const xui_list_view_desc_t desc = {.iSize = sizeof(desc), .arrItems = rows, .iItemCount = ROW_COUNT,
		.iSelected = has_range ? ANCHOR : -1, .iSelectionMode = XUI_SELECTION_RANGE, .fItemHeight = 20};
	xui_rect_t row, world, viewport;
	xui_widget bar = NULL;
	int result = 2;
	for ( int i = 0; i < ROW_COUNT; ++i ) rows[i] = "Row";
	CHECK(xuiCreate(&fixture.context) == XUI_OK && xuiInputViewport(fixture.context, 240, 108) == XUI_OK &&
		xuiListViewCreate(fixture.context, &fixture.list, &desc) == XUI_OK &&
		xuiWidgetSetRect(fixture.list, (xui_rect_t){0, 0, 240, 108}) == XUI_OK &&
		xuiSetRootWidget(fixture.context, fixture.list) == XUI_OK &&
		xuiListViewSetContextMenu(fixture.list, on_context, &fixture) == XUI_OK, "create list and install context handler");
	bar = xuiScrollFrameGetVScrollBarWidget(xuiListViewGetFrameWidget(fixture.list));
	CHECK(bar != NULL && xuiWidgetSetFocusable(bar, 0) == XUI_OK && xuiLayout(fixture.context) == XUI_OK &&
		xuiSetFocusWidget(fixture.context, fixture.list) == XUI_OK && xuiDispatchPendingEvents(fixture.context) == XUI_OK,
		"focus the laid-out list");
	if ( has_range ) {
		CHECK(press_key(fixture.context, XUI_KEY_DOWN, XUI_MOD_SHIFT) &&
			press_key(fixture.context, XUI_KEY_DOWN, XUI_MOD_CTRL), "select a range, then move only focus");
	} else if ( mode == FOCUS_ONLY ) {
		CHECK(press_key(fixture.context, XUI_KEY_END, XUI_MOD_CTRL), "move focus with no selection");
	}
	CHECK(xuiListViewGetFocusIndex(fixture.list) == focused &&
		xuiListViewGetSelected(fixture.list) == (has_range ? SELECTED : -1) &&
		xuiListViewIsItemSelected(fixture.list, ANCHOR) == has_range &&
		(focused < 0 || !xuiListViewIsItemSelected(fixture.list, focused)), "verify focus and selection are independent");
	if ( mode == OFFSCREEN || mode == REENTRY ) {
		CHECK(xuiListViewSetScroll(fixture.list, (FOCUSED + 1) * 20 + 5) == XUI_OK &&
			xuiDispatchPendingEvents(fixture.context) == XUI_OK, "scroll the focused row out of view");
		row = xuiListViewGetItemRect(fixture.list, FOCUSED);
		viewport = xuiListViewGetViewportRect(fixture.list);
		CHECK(row.fY + row.fH < viewport.fY, "focused row is fully above the viewport");
	}
	if ( mode == REENTRY ) {
		CHECK(arm_thumb(&fixture, bar) && xuiGetFocusWidget(fixture.context) == fixture.list,
			"hold thumb capture without transferring keyboard focus");
	}
	const int notices = xuiListViewGetSelectCount(fixture.list);
	const float before = xuiListViewGetScroll(fixture.list);
	world = xuiWidgetGetWorldRect(fixture.list);
	row = xuiListViewGetItemRect(fixture.list, focused);
	const float click_x = world.fX + row.fX + 8;
	const float click_y = world.fY + row.fY + row.fH / 2;
	CHECK(mode == POINTER ? right_click(fixture.context, click_x, click_y) :
		press_key(fixture.context, XUI_KEY_CONTEXT_MENU, 0), "dispatch the context gesture");
	printf("%s: calls=%d row=%d point=(%g,%g) scroll=%g->%g focus=%d selected=%d cancel=%d/%d\n",
		name, fixture.calls, fixture.index, fixture.x, fixture.y, before, xuiListViewGetScroll(fixture.list),
		xuiListViewGetFocusIndex(fixture.list), xuiListViewGetSelected(fixture.list), fixture.cancel_calls, fixture.cancel_result);
	result = 1;
	if ( mode == REENTRY ) {
		CHECK(fixture.cancel_calls == 1 && fixture.cancel_result == XUI_OK && fixture.calls == 0 &&
			xuiListViewGetFocusIndex(fixture.list) == REPLACEMENT,
			"reveal must not publish the old context request after focus changes during capture cancellation");
	} else if ( mode == POINTER ) {
		CHECK(fixture.calls == 1 && fixture.index == FOCUSED && fixture.x == click_x && fixture.y == click_y &&
			xuiListViewGetSelected(fixture.list) == FOCUSED && !xuiListViewIsItemSelected(fixture.list, ANCHOR) &&
			xuiListViewGetSelectCount(fixture.list) == notices + 1, "pointer context still selects the clicked row and uses pointer coordinates");
	} else {
		row = focused >= 0 ? xuiListViewGetItemRect(fixture.list, focused) : (xui_rect_t){0, 0, world.fW, world.fH};
		viewport = xuiListViewGetViewportRect(fixture.list);
		CHECK(fixture.calls == 1 && fixture.index == focused && fixture.x == world.fX + row.fX &&
			fixture.y == world.fY + row.fY + row.fH &&
			(focused < 0 || (row.fY >= viewport.fY && row.fY + row.fH <= viewport.fY + viewport.fH)),
			"keyboard context must anchor to the visible focused row, or to the list with no current row");
		CHECK(xuiListViewGetFocusIndex(fixture.list) == focused &&
			xuiListViewGetSelected(fixture.list) == (has_range ? SELECTED : -1) &&
			xuiListViewIsItemSelected(fixture.list, ANCHOR) == has_range &&
			(focused < 0 || !xuiListViewIsItemSelected(fixture.list, focused)) && xuiListViewGetSelectCount(fixture.list) == notices,
			"keyboard context must preserve selection without sending onSelect");
	}
	result = 0;
cleanup:
	if ( mode == REENTRY && bar != NULL ) (void)xuiWidgetSetCancelAction(bar, NULL, NULL);
	if ( fixture.context != NULL && xuiDestroyChecked(fixture.context) != XUI_OK ) result = 2;
	return result;
}

int main(void)
{
	int result = 0;
	const char* names[] = {"independent", "offscreen", "focus-only", "no-current", "pointer", "reentry"};
	for ( int i = INDEPENDENT; i <= REENTRY; ++i ) {
		int status = run_case(names[i], (context_case_t)i);
		if ( status > result ) result = status;
	}
	return result;
}
