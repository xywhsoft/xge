#include "xui.h"

#include <stdio.h>

enum { ROW_COUNT = 32, A = 5, B = 6, TOUCH = 42 };

typedef struct test_state {
	xui_context context;
	xui_widget list;
	int mutate, triggering, cancel_count, select_count, select_index;
	int cancel_result, select_during_trigger, selected_a, selected_b;
	float scroll_before, at_cancel, at_select;
} test_state;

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
	if ( state->cancel_result != XUI_OK || !state->mutate ) return;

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

static int run_case(int mutate)
{
	const char *label = mutate ? "changed-selection" : "unchanged-selection";
	const char *rows[ROW_COUNT];
	test_state state = {.mutate = mutate, .select_index = -1};
	xui_list_view_desc_t desc = {
		.iSize = sizeof(desc), .arrItems = rows, .iItemCount = ROW_COUNT,
		.iSelected = A, .iSelectionMode = XUI_SELECTION_MULTI,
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
	int result = run_case(0);
	return result != 0 ? result : run_case(1);
}
