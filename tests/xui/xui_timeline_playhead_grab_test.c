#include "xui.h"
#include "xui_test_recorder.h"

#include <stdio.h>

enum { HEADER = 80, CELL = 12, SCROLL = 35, START = 10 };
static int failures;

#define OK(c) ((c) == XUI_OK)
#define CHECK(c) do { if (!(c)) { ++failures; fprintf(stderr, "Playhead grab:%d: %s\n", __LINE__, #c); } } while (0)
#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "Playhead grab control:%d: %s\n", __LINE__, #c); goto cleanup; } } while (0)

typedef struct changes_t {
	int count, old_frame, new_frame;
} changes_t;

static void changed(xui_widget widget, int old_frame, int new_frame, void* user)
{
	changes_t* events = user;
	(void)widget;
	++events->count;
	events->old_frame = old_frame;
	events->new_frame = new_frame;
}

static int down(xui_context context, int x, int y)
{
	return OK(xuiInputPointerDown(context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT)) &&
		OK(xuiDispatchPendingEvents(context));
}

static int move(xui_context context, int x, int y)
{
	return OK(xuiInputPointerMove(context, x, y, XUI_POINTER_BUTTON_LEFT)) && OK(xuiDispatchPendingEvents(context));
}

static int up(xui_context context, int x, int y)
{
	return OK(xuiInputPointerUp(context, x, y, XUI_POINTER_BUTTON_LEFT, 0)) && OK(xuiDispatchPendingEvents(context));
}

static int frame(xui_widget widget) { return xuiTimeLineViewGetCurrentFrame(widget); }

int main(void)
{
	xui_test_recorder_t proxy;
	xui_context context = NULL;
	xui_widget root, timeline;
	xui_rect_t world;
	xui_timeline_hit_t hit;
	xui_timeline_view_desc_t desc = {.iSize = sizeof(desc), .iFrameCount = 60,
		.fLayerHeaderWidth = HEADER, .fFrameWidth = CELL, .fRulerHeight = 20, .fRowHeight = 24};
	changes_t events = {0};
	int layer, y, handle, code = 1;
	float offset;

	xuiTestRecorderInit(&proxy);
	REQUIRE(OK(xuiCreate(&context)) && OK(xuiTestRecord(context, &proxy.hooks)) && OK(xuiInputViewport(context, 640, 280)));
	REQUIRE(OK(xuiWidgetCreate(context, &root)) && OK(xuiSetRootWidget(context, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)));
	REQUIRE(OK(xuiTimeLineViewCreate(context, &timeline, &desc)) && OK(xuiWidgetAddChild(root, timeline)) &&
		OK(xuiWidgetSetRect(timeline, (xui_rect_t){27, 33, 304, 104})) &&
		OK(xuiTimeLineViewAddLayer(timeline, "Motion", &layer)) && OK(xuiLayout(context)));
	REQUIRE(OK(xuiTimeLineViewSetOffset(timeline, SCROLL, 0)) &&
		OK(xuiTimeLineViewGetOffset(timeline, &offset, NULL)) && offset == SCROLL &&
		OK(xuiTimeLineViewSetCurrentFrame(timeline, START)) && OK(xuiTimeLineViewSelectFrame(timeline, layer, 1, 1)) &&
		OK(xuiTimeLineViewSetCurrentFrameCallbacks(timeline, NULL, changed, &events)));
	world = xuiWidgetGetWorldRect(timeline);
	y = world.fY + 8;
	handle = world.fX + HEADER + START * CELL - SCROLL;

	REQUIRE(OK(xuiTimeLineViewHitTest(timeline, handle - world.fX - 3, 8, &hit)));
	REQUIRE(hit.iType == XUI_TIMELINE_HIT_PLAYHEAD && xuiQueryCursor(context, handle - 3, y) == XUI_CURSOR_RESIZE_EW);
	printf("left hit: frame=%d, rect.x=%d\n", hit.iFrame, hit.tRect.fX);
	CHECK(hit.iFrame == START && hit.tRect.fX == handle - world.fX);
	REQUIRE(down(context, handle - 3, y) && xuiGetPointerCapture(context) == timeline);
	printf("stationary left grab: down=%d, ", frame(timeline));
	CHECK(frame(timeline) == START && events.count == 0);
	REQUIRE(up(context, handle - 3, y) && xuiGetPointerCapture(context) == NULL);
	printf("up=%d, callbacks=%d\n", frame(timeline), events.count);
	CHECK(frame(timeline) == START && events.count == 0);

	REQUIRE(OK(xuiTimeLineViewSetCurrentFrame(timeline, START)));
	events.count = 0;
	REQUIRE(down(context, handle - 3, y) && xuiGetPointerCapture(context) == timeline);
	REQUIRE(move(context, handle - 3 + 2 * CELL, y));
	printf("left drag: moved=%d, ", frame(timeline));
	CHECK(frame(timeline) == START + 2 && events.count == 1 && events.old_frame == START && events.new_frame == START + 2);
	REQUIRE(OK(xuiTimeLineViewSetOffset(timeline, SCROLL + CELL, 0)));
	REQUIRE(up(context, handle - 3 + 2 * CELL, y + 120) && xuiGetPointerCapture(context) == NULL);
	printf("after scroll and outside release=%d, callbacks=%d\n", frame(timeline), events.count);
	CHECK(frame(timeline) == START + 3 && events.count == 2 && events.old_frame == START + 2 && events.new_frame == START + 3);

	REQUIRE(OK(xuiTimeLineViewSetOffset(timeline, SCROLL, 0)) && OK(xuiTimeLineViewSetCurrentFrame(timeline, START)));
	events.count = 0;
	REQUIRE(down(context, handle + 4, y) && xuiGetPointerCapture(context) == timeline);
	REQUIRE(move(context, handle + 4 + CELL - 2, y));
	printf("right drag: below one-frame delta=%d, ", frame(timeline));
	CHECK(frame(timeline) == START && events.count == 0);
	REQUIRE(up(context, handle + 4 + CELL, y) && xuiGetPointerCapture(context) == NULL);
	printf("at one-frame delta=%d, callbacks=%d\n", frame(timeline), events.count);
	REQUIRE(frame(timeline) == START + 1 && events.count == 1);

	/* The grab offset must not carry over into an ordinary ruler scrub. */
	int target_start = handle + 8 * CELL;
	REQUIRE(OK(xuiTimeLineViewHitTest(timeline, target_start + 5 - world.fX, 8, &hit)) &&
		hit.iType == XUI_TIMELINE_HIT_RULER && hit.iFrame == START + 8);
	REQUIRE(down(context, target_start + 5, y) && frame(timeline) == START + 8);
	REQUIRE(up(context, target_start + CELL + 1, y) && xuiGetPointerCapture(context) == NULL);
	REQUIRE(frame(timeline) == START + 9 && xuiTimeLineViewGetSelectionCount(timeline) == 1 &&
		xuiTimeLineViewIsFrameSelected(timeline, layer, 1));
	puts("ordinary ruler scrub remains absolute and preserves frame selection");
	printf("TimelineView playhead grab: %d mismatches\n", failures);
	code = failures ? 2 : 0;
cleanup:
	if (context) xuiDestroy(context);
	return code;
}
