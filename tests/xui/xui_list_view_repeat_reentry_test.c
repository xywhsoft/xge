#include "xui.h"

#include <stdio.h>
#include <string.h>

enum { ROW_COUNT = 32, A = 5, B = 6, TOUCH = 42 };
enum { SAME_SELECTION, CHANGE_SELECTION, SHIFT_SWAP, CTRL_SWAP, SHIFT_MODE, SHIFT_SELECT };

typedef struct test_state {
	xui_context context;
	xui_widget list;
	int mutate, triggering, cancel_count, select_count, select_index;
	int cancel_result, select_during_trigger, selected_a, selected_b;
	float scroll_before, at_cancel, at_select;
} test_state;

static const char* virtual_row(xui_widget widget, int index, void* user)
{
	(void)widget;
	(void)index;
	return user ? "Replacement row" : "Original row";
}

static void cancel_thumb(xui_widget bar, void *user)
{
	test_state *state = user;
	++state->cancel_count;
	state->at_cancel = xuiListViewGetScroll(state->list);
	if ( !state->triggering || state->at_cancel != state->scroll_before ||
	     xuiGetPointerCaptureEx(state->context, TOUCH, XUI_POINTER_TYPE_TOUCH) != bar ||
	     xuiGetFocusWidget(state->context) != state->list ||
	     xuiListViewGetFocusIndex(state->list) != A ) {
		state->cancel_result = XUI_ERROR_INVALID_STATE;
		return;
	}
	state->cancel_result = xuiReleasePointerCaptureEx(state->context, TOUCH,
		XUI_POINTER_TYPE_TOUCH, bar);
	if ( state->cancel_result != XUI_OK || state->mutate == SAME_SELECTION ) return;
	if ( state->mutate == SHIFT_MODE ) {
		state->cancel_result = xuiListViewSetSelectionMode(state->list, XUI_SELECTION_SINGLE);
		return;
	}
	if ( state->mutate == SHIFT_SELECT ) {
		state->cancel_result = xuiListViewSetItemSelected(state->list, B, 1);
		return;
	}
	if ( state->mutate >= SHIFT_SWAP ) {
		state->cancel_result = xuiListViewSetVirtualItems(state->list, ROW_COUNT, virtual_row, state);
		return;
	}

	/* Keep the row and the source alive; restore the primary selection and focus. */
	state->cancel_result = xuiListViewSetItemSelected(state->list, B, 1);
	if ( state->cancel_result == XUI_OK )
		state->cancel_result = xuiListViewSetItemSelected(state->list, A, 0);
	if ( state->cancel_result == XUI_OK )
		state->cancel_result = xuiListViewSetItemSelected(state->list, A, 1);
}

static void selected(xui_widget list, int index, void *user)
{
	test_state *state = user;
	++state->select_count;
	state->select_index = index;
	state->select_during_trigger = state->triggering;
	state->selected_a = xuiListViewIsItemSelected(list, A);
	state->selected_b = xuiListViewIsItemSelected(list, B);
	state->at_select = xuiListViewGetScroll(list);
}

#define CHECK(expr, what) do { if ( !(expr) ) { \
	printf("FIXTURE ERROR (%s): %s at %d\n", label, what, __LINE__); \
	goto cleanup; \
} } while (0)

static int key(xui_context context, uint32_t modifiers)
{
	int status = xuiInputKeyDown(context, XUI_KEY_END, modifiers);
	if (status == XUI_OK) status = xuiDispatchPendingEvents(context);
	if (status == XUI_OK) status = xuiInputKeyUp(context, XUI_KEY_END, modifiers);
	if (status == XUI_OK) status = xuiDispatchPendingEvents(context);
	return status;
}

static int run_case(int mutate)
{
	const char *labels[] = {"unchanged-selection", "changed-selection", "Shift+End source swap", "Ctrl+End source swap",
		"Shift+End mode change", "Shift+End selection change"};
	const char *label = labels[mutate];
	const int swap = mutate >= SHIFT_SWAP;
	const char *rows[ROW_COUNT];
	test_state state = {.mutate = mutate, .select_index = -1};
	xui_list_view_desc_t desc = {
		.iSize = sizeof(desc), .arrItems = rows, .iItemCount = ROW_COUNT,
		.iSelected = A, .iSelectionMode = swap ? XUI_SELECTION_RANGE : XUI_SELECTION_MULTI,
		.fItemHeight = 20, .bNotifyRepeatSelect = 1
	};
	xui_widget bar;
	xui_rect_t bar_rect, thumb, viewport, row;
	int thumb_x, thumb_y, row_x, row_y, dispatch_result, result = 2;

	for ( int i = 0; i < ROW_COUNT; ++i ) rows[i] = "List row";
	CHECK(xuiCreate(&state.context) == XUI_OK &&
		xuiInputViewport(state.context, 240, 108) == XUI_OK &&
		xuiListViewCreate(state.context, &state.list, &desc) == XUI_OK &&
		xuiWidgetSetRect(state.list, (xui_rect_t){0, 0, 240, 108}) == XUI_OK &&
		xuiSetRootWidget(state.context, state.list) == XUI_OK, "create list");
	if (swap) CHECK(xuiListViewSetVirtualItems(state.list, ROW_COUNT, virtual_row, NULL) == XUI_OK, "bind original rows");
	bar = xuiScrollFrameGetVScrollBarWidget(xuiListViewGetFrameWidget(state.list));
	/* Keep thumb capture and list keyboard focus independent. No focus or blur
	 * may be pending when the selection gesture is dispatched. */
	CHECK(bar != NULL && xuiWidgetSetFocusable(bar, 0) == XUI_OK &&
		xuiLayout(state.context) == XUI_OK &&
		xuiSetFocusWidget(state.context, state.list) == XUI_OK &&
		xuiDispatchPendingEvents(state.context) == XUI_OK &&
		xuiListViewSetScroll(state.list, A * 20 + 5) == XUI_OK &&
		xuiDispatchPendingEvents(state.context) == XUI_OK &&
		xuiGetFocusWidget(state.context) == state.list &&
		xuiListViewGetFocusIndex(state.list) == A &&
		xuiListViewGetSelected(state.list) == A &&
		xuiListViewIsItemSelected(state.list, A) &&
		!xuiListViewIsItemSelected(state.list, B), "settle initial focus and selection");
	state.scroll_before = xuiListViewGetScroll(state.list);

	bar_rect = xuiWidgetGetWorldRect(bar);
	thumb = xuiScrollBarGetThumbRect(bar);
	thumb_x = (int)(bar_rect.fX + thumb.fX + thumb.fW / 2);
	thumb_y = (int)(bar_rect.fY + thumb.fY + thumb.fH / 2);
	CHECK(xuiInputPointerDownEx(state.context, TOUCH, XUI_POINTER_TYPE_TOUCH,
		thumb_x, thumb_y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(state.context) == XUI_OK &&
		xuiGetPointerCaptureEx(state.context, TOUCH, XUI_POINTER_TYPE_TOUCH) == bar &&
		xuiScrollBarGetActivePart(bar) == XUI_SCROLLBAR_PART_THUMB &&
		xuiGetFocusWidget(state.context) == state.list &&
		xuiListViewGetScroll(state.list) == state.scroll_before, "real touch capture with unchanged focus and scroll");
	CHECK(xuiWidgetSetCancelAction(bar, cancel_thumb, &state) == XUI_OK &&
		xuiListViewSetSelect(state.list, selected, &state) == XUI_OK &&
		xuiDispatchPendingEvents(state.context) == XUI_OK &&
		state.cancel_count == 0 && state.select_count == 0 &&
		xuiGetPointerCaptureEx(state.context, TOUCH, XUI_POINTER_TYPE_TOUCH) == bar,
		"arm observers after the fixture is quiescent");

	if (swap) {
		int last = ROW_COUNT - 1;
		int shift = mutate != CTRL_SWAP;
		uint32_t mods = shift ? XUI_MOD_SHIFT : XUI_MOD_CTRL;
		state.triggering = 1;
		dispatch_result = key(state.context, mods);
		state.triggering = 0;
		printf("%s: dispatch=%d cancel=%d/%d lead=%d focus=%d last-selected=%d notices=%d\n", label,
			dispatch_result, state.cancel_count, state.cancel_result, xuiListViewGetSelected(state.list),
			xuiListViewGetFocusIndex(state.list), xuiListViewIsItemSelected(state.list, last), state.select_count);
		CHECK(dispatch_result == XUI_OK && state.cancel_count == 1 && state.cancel_result == XUI_OK &&
			xuiGetPointerCaptureEx(state.context, TOUCH, XUI_POINTER_TYPE_TOUCH) == NULL &&
			!strcmp(xuiListViewGetItemText(state.list, last), mutate >= SHIFT_MODE ? "Original row" : "Replacement row"),
			"cancel during reveal");
		result = 1;
		int lead = mutate == SHIFT_SELECT ? B : A;
		CHECK(xuiListViewGetSelected(state.list) == lead && xuiListViewGetFocusIndex(state.list) == lead &&
			xuiListViewIsItemSelected(state.list, A) && !xuiListViewIsItemSelected(state.list, last) &&
			state.select_count == 0, "the interrupted key must preserve the callback's selection");
		CHECK(key(state.context, mods) == XUI_OK && xuiListViewGetFocusIndex(state.list) == last &&
			xuiListViewGetSelected(state.list) == (shift ? last : A) &&
			xuiListViewIsItemSelected(state.list, last) == shift && state.select_count == shift,
			"a fresh key can navigate the updated list");
		printf("PASS: %s\n", label);
		result = 0;
		goto cleanup;
	}

	viewport = xuiListViewGetViewportRect(state.list);
	row = xuiListViewGetItemRect(state.list, A);
	row_x = (int)(row.fX + 12);
	row_y = (int)(viewport.fY + 3);
	CHECK(row.fY < viewport.fY && row_y < row.fY + row.fH &&
		xuiListViewGetItemAt(state.list, row_x, row_y) == A, "selected row is clipped but hittable");
	printf("%s before: scroll=%g row_y=%d viewport_y=%d focus=%d capture=thumb\n",
		label, state.scroll_before, row.fY, viewport.fY, xuiListViewGetFocusIndex(state.list));

	state.triggering = 1;
	dispatch_result = xuiInputPointerDown(state.context, row_x, row_y, XUI_POINTER_BUTTON_LEFT, 0);
	if ( dispatch_result == XUI_OK ) dispatch_result = xuiDispatchPendingEvents(state.context);
	state.triggering = 0;
	printf("%s after: dispatch=%d cancel=%d/%d at=%g scroll=%g focus=%d selected[A,B]=%d,%d "
		"onSelect=%d index=%d during=%d saw[A,B]=%d,%d at=%g\n",
		label, dispatch_result, state.cancel_count, state.cancel_result, state.at_cancel,
		xuiListViewGetScroll(state.list), xuiListViewGetFocusIndex(state.list),
		xuiListViewIsItemSelected(state.list, A), xuiListViewIsItemSelected(state.list, B),
		state.select_count, state.select_index, state.select_during_trigger, state.selected_a,
		state.selected_b, state.at_select);
	CHECK(dispatch_result == XUI_OK && state.cancel_count == 1 && state.cancel_result == XUI_OK &&
		xuiListViewGetScroll(state.list) < state.scroll_before &&
		xuiGetPointerCaptureEx(state.context, TOUCH, XUI_POINTER_TYPE_TOUCH) == NULL &&
		xuiGetFocusWidget(state.context) == state.list && xuiListViewGetFocusIndex(state.list) == A &&
		xuiListViewGetSelected(state.list) == A && xuiListViewIsItemSelected(state.list, A) &&
		xuiListViewIsItemSelected(state.list, B) == mutate, "reveal and reentry postconditions");
	CHECK(xuiInputPointerUp(state.context, row_x, row_y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiInputPointerUpEx(state.context, TOUCH, XUI_POINTER_TYPE_TOUCH,
			thumb_x, thumb_y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiDispatchPendingEvents(state.context) == XUI_OK, "release both pointers");

	if ( !mutate ) {
		CHECK(state.select_count == 1 && state.select_index == A &&
			state.select_during_trigger && state.selected_a && !state.selected_b &&
			state.at_select == xuiListViewGetScroll(state.list), "control emits the valid repeat event");
	} else if ( state.select_count != 0 ) {
		CHECK(state.select_count == 1 && state.select_index == A &&
			state.select_during_trigger && state.selected_a && state.selected_b &&
			state.at_select == xuiListViewGetScroll(state.list), "identify the stale event");
		puts("REPRODUCED: old plain-click repeat notified after the cancel callback changed its selection.");
		result = 1;
		goto cleanup;
	}
	printf("PASS: %s\n", label);
	result = 0;

cleanup:
	if ( state.context != NULL ) xuiDestroy(state.context);
	return result;
}

int main(void)
{
	int result = 0;
	for (int i = SAME_SELECTION; i <= SHIFT_SELECT; ++i) {
		int status = run_case(i);
		if (status > result) result = status;
	}
	return result;
}
