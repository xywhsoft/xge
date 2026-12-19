#include "xui.h"
#include "xui_test_recorder.h"

#include <stdio.h>
#include <string.h>

enum { HEADER = 80, CELL = 12, FRAMES = 40, START = 4, END = 8 };

typedef struct test_state_t {
	xui_context context;
	int replace;
	int status;
	int changing;
	int changed;
	int old_frame;
	int new_frame;
	xui_widget capture_at_callback;
} test_state_t;

#define OK(expr) ((expr) == XUI_OK)
#define REQUIRE(expr) do { if (!(expr)) { \
	fprintf(stderr, "%s:%d: %s\n", label, __LINE__, #expr); goto cleanup; \
} } while (0)

static int changing(xui_widget timeline, int old_frame, int new_frame, void* user)
{
	test_state_t* state = user;
	++state->changing;
	state->old_frame = old_frame;
	state->new_frame = new_frame;
	state->capture_at_callback = xuiGetPointerCapture(state->context);
	if (state->replace) {
		state->status = xuiTimeLineViewClear(timeline);
		if (OK(state->status)) state->status = xuiTimeLineViewAddLayer(timeline, "Replacement", NULL);
	} else {
		state->status = xuiTimeLineViewSetFrameCount(timeline, FRAMES);
	}
	return 1;
}

static void changed(xui_widget timeline, int old_frame, int new_frame, void* user)
{
	test_state_t* state = user;
	(void)timeline;
	(void)old_frame;
	(void)new_frame;
	++state->changed;
}

static int ruler_pointer(xui_context context, xui_rect_t world, int frame, int down)
{
	float x = world.fX + HEADER + frame * CELL;
	float y = world.fY + 8;
	int status = down ? xuiInputPointerDown(context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) :
		xuiInputPointerUp(context, x, y, XUI_POINTER_BUTTON_LEFT, 0);
	return OK(status) && OK(xuiDispatchPendingEvents(context));
}

static int run_case(const char* label, int replace, int end)
{
	xui_test_recorder_t proxy;
	test_state_t state = {.replace = replace};
	xui_timeline_view_desc_t desc = {.iSize = sizeof(desc), .iFrameCount = FRAMES,
		.fLayerHeaderWidth = HEADER, .fFrameWidth = CELL, .fRulerHeight = 20, .fRowHeight = 24};
	xui_widget root, timeline;
	xui_rect_t world;
	xui_timeline_hit_t hit;
	int change_count, result = 1;

	xuiTestRecorderInit(&proxy);
	REQUIRE(OK(xuiCreate(&state.context)) && OK(xuiTestRecord(state.context, &proxy.hooks)) &&
		OK(xuiInputViewport(state.context, 480, 220)));
	REQUIRE(OK(xuiWidgetCreate(state.context, &root)) && OK(xuiSetRootWidget(state.context, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)));
	REQUIRE(OK(xuiTimeLineViewCreate(state.context, &timeline, &desc)) && OK(xuiWidgetAddChild(root, timeline)) &&
		OK(xuiWidgetSetRect(timeline, (xui_rect_t){21, 27, 320, 120})) &&
		OK(xuiTimeLineViewAddLayer(timeline, "Original", NULL)) && OK(xuiLayout(state.context)) &&
		OK(xuiTimeLineViewSetCurrentFrame(timeline, START)) &&
		OK(xuiTimeLineViewSetCurrentFrameCallbacks(timeline, changing, changed, &state)));
	world = xuiWidgetGetWorldRect(timeline);
	REQUIRE(OK(xuiTimeLineViewHitTest(timeline, HEADER + START * CELL, 8, &hit)) &&
		hit.iType == XUI_TIMELINE_HIT_PLAYHEAD && hit.iFrame == START);
	change_count = xuiTimeLineViewGetCurrentFrameChangeCount(timeline);
	REQUIRE(ruler_pointer(state.context, world, START, 1) && xuiGetPointerCapture(state.context) == timeline &&
		state.changing == 0 && state.changed == 0);
	REQUIRE(ruler_pointer(state.context, world, end, 0) && xuiGetPointerCapture(state.context) == NULL);
	printf("%s: frame=%d, changing=%d, changed=%d, frame revisions=%d\n", label,
		xuiTimeLineViewGetCurrentFrame(timeline), state.changing, state.changed,
		xuiTimeLineViewGetCurrentFrameChangeCount(timeline) - change_count);
	REQUIRE(OK(state.status) && xuiTimeLineViewGetFrameCount(timeline) == FRAMES);
	if (end != START) {
		REQUIRE(state.changing == 1 && state.old_frame == START && state.new_frame == end &&
			state.capture_at_callback == timeline);
	}
	if (replace) {
		REQUIRE(xuiTimeLineViewGetLayerCount(timeline) == 1 &&
			strcmp(xuiTimeLineViewGetLayerName(timeline, 0), "Replacement") == 0);
		result = 2;
		REQUIRE(xuiTimeLineViewGetCurrentFrame(timeline) == START && state.changed == 0 &&
			xuiTimeLineViewGetCurrentFrameChangeCount(timeline) == change_count);
		result = 1;
		state.replace = 0;
		REQUIRE(ruler_pointer(state.context, world, START, 1) && xuiGetPointerCapture(state.context) == timeline &&
			ruler_pointer(state.context, world, end, 0) && xuiGetPointerCapture(state.context) == NULL &&
			xuiTimeLineViewGetCurrentFrame(timeline) == end && state.changing == 2 && state.changed == 1);
	} else {
		REQUIRE(xuiTimeLineViewGetCurrentFrame(timeline) == end && state.changing == (end != START) &&
			state.changed == (end != START) &&
			xuiTimeLineViewGetCurrentFrameChangeCount(timeline) == change_count + (end != START));
	}
	result = 0;
cleanup:
	if (state.context) xuiDestroy(state.context);
	return result;
}

int main(void)
{
	if (run_case("stationary release", 0, START) || run_case("same-count callback", 0, END)) return 1;
	return run_case("callback replaces layers", 1, END);
}
