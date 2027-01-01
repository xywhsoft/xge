/* Feed Sokol's Android-style pointer snapshots to the production tracker. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { XGE_TOUCH_MAX = 8, XGE_TOUCH_NONE, XGE_TOUCH_BEGIN, XGE_TOUCH_MOVE,
       XGE_TOUCH_STATIONARY, XGE_TOUCH_END, XGE_TOUCH_CANCEL };
typedef enum { SAPP_EVENTTYPE_TOUCHES_BEGAN, SAPP_EVENTTYPE_TOUCHES_MOVED,
               SAPP_EVENTTYPE_TOUCHES_ENDED, SAPP_EVENTTYPE_TOUCHES_CANCELLED } sapp_event_type;
typedef struct { uintptr_t identifier; float pos_x, pos_y; bool changed; } sapp_touchpoint;
typedef struct { sapp_event_type type; int num_touches; sapp_touchpoint touches[8]; } sapp_event;
typedef struct {
	uint64_t iId;
	int bDown, bChanged, iPhase;
	float fX, fY, fDX, fDY;
} xge_touch_point_t;
static struct { int iTouchCount; xge_touch_point_t arrTouches[XGE_TOUCH_MAX]; } g_xge;

#include "src/xge/core/xge_touch_update.inl"

static void feed(sapp_event_type type, int count, sapp_touchpoint a, sapp_touchpoint b)
{
	sapp_event event = { type, count, {a, b} };
	__xgeTouchUpdate(&event);
}

int main(void)
{
	sapp_touchpoint a = {0, 30, 40, true}, b = {7, 80, 90, true};
	feed(SAPP_EVENTTYPE_TOUCHES_BEGAN, 1, a, b);
	a.changed = false;
	feed(SAPP_EVENTTYPE_TOUCHES_BEGAN, 2, a, b);
	assert(g_xge.iTouchCount == 2 && g_xge.arrTouches[0].iPhase == XGE_TOUCH_STATIONARY);
	assert(!g_xge.arrTouches[0].bChanged && g_xge.arrTouches[1].bChanged);
	feed(SAPP_EVENTTYPE_TOUCHES_ENDED, 2, b, a);
	assert(__xgeTouchFindIndex(0) == 0 && __xgeTouchFindIndex(7) == -1);
	assert(g_xge.arrTouches[0].bDown && !g_xge.arrTouches[0].bChanged);
	assert(g_xge.arrTouches[1].bChanged && g_xge.arrTouches[1].iPhase == XGE_TOUCH_END);

	/* No frame boundary between up and move. An old end must not become a move. */
	a.changed = true;
	a.pos_x += 5;
	a.pos_y -= 3;
	feed(SAPP_EVENTTYPE_TOUCHES_MOVED, 1, a, b);
	assert(g_xge.iTouchCount == 1 && g_xge.arrTouches[0].iId == 0);
	assert(g_xge.arrTouches[0].fDX == 5 && g_xge.arrTouches[0].fDY == -3);
	feed(SAPP_EVENTTYPE_TOUCHES_CANCELLED, 1, a, b);
	assert(!g_xge.arrTouches[0].bDown && g_xge.arrTouches[0].iPhase == XGE_TOUCH_CANCEL);

	for (int i = 0; i < 16; i++) {
		feed(SAPP_EVENTTYPE_TOUCHES_BEGAN, 1, a, b);
		assert(g_xge.iTouchCount == 1 && g_xge.arrTouches[0].fDX == 0);
		feed(SAPP_EVENTTYPE_TOUCHES_ENDED, 1, a, b);
	}
	__xgeTouchRemoveEnded();
	assert(!g_xge.iTouchCount);
	puts("touch snapshots OK");
	return 0;
}
