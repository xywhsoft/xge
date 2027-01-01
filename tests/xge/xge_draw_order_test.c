/* Exercise the ordering barrier without a driver or an active GL context. */
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

enum { XGE_OK = 0 };
static struct { int bGraphicsRunning, iRenderCommandCount; } g_xge;
static int locked, shapes, failure;
static char events[32];
static int count;

static void record(char event)
{
	assert(!locked && count < (int)sizeof(events) - 1);
	events[count++] = event;
}

static void __xgeRenderCommandLock(void) { assert(!locked); locked = 1; }
static void __xgeRenderCommandUnlock(void) { assert(locked); locked = 0; }

static int __xgeShapeAutoBatchFlush(void)
{
	if (failure) return failure;
	if (shapes) record('S');
	shapes = 0;
	return XGE_OK;
}

static int xgeTextureUploadFlush(void)
{
	record('U');
	return 1; /* The result is an upload count, not a status. */
}

static int __xgeRenderCommandFlush(void)
{
	assert(g_xge.iRenderCommandCount > 0);
	record('D');
	g_xge.iRenderCommandCount = 0;
	return XGE_OK;
}

#include "src/xge/render/xge_draw_order.inl"

int main(void)
{
	g_xge.iRenderCommandCount = 2;
	assert(__xgePrepareGeometryDraw(true) == XGE_OK);
	assert(!count && g_xge.iRenderCommandCount == 2);

	g_xge.bGraphicsRunning = 1;
	assert(__xgePrepareGeometryDraw(false) == XGE_OK);
	record('Q');
	assert(!strcmp(events, "UDQ"));

	assert(__xgePrepareGeometryDraw(true) == XGE_OK);
	shapes++;
	assert(__xgePrepareGeometryDraw(true) == XGE_OK);
	shapes++;
	assert(shapes == 2 && count == 3);

	g_xge.iRenderCommandCount++;
	failure = -4;
	assert(__xgePrepareGeometryDraw(true) == failure);
	assert(shapes == 2 && g_xge.iRenderCommandCount == 1 && count == 3);
	failure = 0;
	assert(__xgePrepareGeometryDraw(true) == XGE_OK);
	assert(!strcmp(events, "UDQSUD"));

	shapes++;
	assert(__xgePrepareGeometryDraw(false) == XGE_OK);
	record('R');
	assert(!strcmp(events, "UDQSUDSR") && !locked);
	puts("mixed geometry order OK");
	return 0;
}
