#include "xui.h"
#include "xui_test_recorder.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_canvas_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

static int __xuiCanvasNear(float fA, float fB)
{
	float fD;

	fD = fA - fB;
	if ( fD < 0.0f ) fD = -fD;
	return fD < 0.01f;
}

static int __xuiCanvasRender(xui_context pContext, xui_surface pTarget)
{
	xui_rect_i_t tFullRect;

	tFullRect = (xui_rect_i_t){0, 0, 360, 240};
	return xuiRender(pContext, pTarget, &tFullRect, 1);
}

static xui_surface_get_generation_proc onTestGeneration;
static xui_surface pMissedGenerationSurface;

enum {
	XUI_CANVAS_TEST_PEN_BOUNDS,
	XUI_CANVAS_TEST_FRAME_SCROLL,
	XUI_CANVAS_TEST_GENERATION,
	XUI_CANVAS_TEST_PAN_BEFORE_MOVE,
	XUI_CANVAS_TEST_PAN_BEFORE_UP,
	XUI_CANVAS_TEST_PAN_BEFORE_PAINT,
	XUI_CANVAS_TEST_VIEWPORT_MOVE,
	XUI_CANVAS_TEST_SAME_PIXEL_PAN,
	XUI_CANVAS_TEST_ACCESSIBLE_PAN,
	XUI_CANVAS_TEST_ANCESTOR_CLIP
};

static int __xuiCanvasMissGenerationOnce(xui_test_hooks hooks, xui_surface pSurface, uint32_t* pGeneration)
{
	if ( pSurface == pMissedGenerationSurface ) {
		pMissedGenerationSurface = NULL;
		return XUI_ERROR_BUSY;
	}
	return onTestGeneration(hooks, pSurface, pGeneration);
}

static int __xuiCanvasViewportRegression(int iCase)
{
	xui_test_recorder_t tState;
	xui_context pContext = NULL;
	xui_widget pRoot, pHost, pCanvas, pViewport;
	xui_surface pSurface, pCache;
	xui_rect_t tWorld, tSrc, tDst;
	int iFailed = 0;
	int iDrawCount;
	float fX, fY;

	xuiTestRecorderInit(&tState);
	onTestGeneration = tState.hooks.surfaceGetGeneration;
	tState.hooks.surfaceGetGeneration = __xuiCanvasMissGenerationOnce;
	XUI_TEST_CHECK(xuiTestCreate(&tState.hooks, NULL, &pContext) == XUI_OK &&
		xuiInputViewport(pContext, 360, 240) == XUI_OK, "viewport regression context");
	XUI_TEST_CHECK(xuiWidgetCreate(pContext, &pRoot) == XUI_OK &&
		xuiSetRootWidget(pContext, pRoot) == XUI_OK &&
		xuiWidgetSetLayoutType(pRoot, XUI_LAYOUT_MANUAL) == XUI_OK, "viewport regression root");
	pHost = pRoot;
	if ( iCase == XUI_CANVAS_TEST_ANCESTOR_CLIP ) {
		XUI_TEST_CHECK(xuiWidgetCreate(pContext, &pHost) == XUI_OK &&
			xuiWidgetSetLayoutType(pHost, XUI_LAYOUT_MANUAL) == XUI_OK &&
			xuiWidgetSetOverflow(pHost, XUI_OVERFLOW_CLIP) == XUI_OK &&
			xuiWidgetAddChild(pRoot, pHost) == XUI_OK &&
			xuiWidgetSetRect(pHost, (xui_rect_t){0, 0, 36, 100}) == XUI_OK,
			"clip the right side of the canvas with an ancestor");
	}
	XUI_TEST_CHECK(xuiCanvasCreate(pContext, &pCanvas, NULL) == XUI_OK &&
		xuiWidgetAddChild(pHost, pCanvas) == XUI_OK &&
		xuiWidgetSetRect(pCanvas, (xui_rect_t){12, 16, 180, 140}) == XUI_OK,
		"viewport regression layout");
	pViewport = xuiCanvasGetViewportWidget(pCanvas);
	XUI_TEST_CHECK(xuiWidgetSetPadding(pViewport, (xui_thickness_t){5, 7, 9, 11}) == XUI_OK &&
		xuiCanvasSetPen(pCanvas, 1, 5, XUI_COLOR_WHITE) == XUI_OK &&
		(iCase != XUI_CANVAS_TEST_PEN_BOUNDS || xuiCanvasSetCanvasSize(pCanvas, 60, 40) == XUI_OK) &&
		xuiRenderPrepare(pContext) == XUI_OK, "prepare padded canvas viewport");
	pSurface = xuiCanvasGetSurface(pCanvas);
	pCache = xuiWidgetGetCacheSurface(pViewport, xuiWidgetGetStateId(pViewport));
	XUI_TEST_CHECK(pSurface && pCache, "padded viewport has backing and cache surfaces");
	tWorld = xuiWidgetGetWorldRect(pViewport);

	if ( iCase == XUI_CANVAS_TEST_PEN_BOUNDS ) {
		tSrc = xuiTestSurfaceGetLastSrc(pCache);
		tDst = xuiTestSurfaceGetLastDst(pCache);
		XUI_TEST_CHECK(tSrc.fX == 0 && tSrc.fY == 0 && tSrc.fW == 60 && tSrc.fH == 40 &&
			tDst.fX == 5 && tDst.fY == 7 && tDst.fW == 60 && tDst.fH == 40,
			"viewport blit stops at the backing surface edges");
		const int points[][2] = {{4, 17}, {15, 6}, {65, 17}, {15, 47}};
		for ( size_t i = 0; i < sizeof(points) / sizeof(points[0]); ++i ) {
			int x = (int)tWorld.fX + points[i][0];
			int y = (int)tWorld.fY + points[i][1];
			iDrawCount = xuiCanvasGetDrawCount(pCanvas);
			XUI_TEST_CHECK(xuiInputPointerDown(pContext, x, y, XUI_POINTER_BUTTON_LEFT,
				XUI_POINTER_BUTTON_LEFT) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK &&
				xuiGetPointerCapture(pContext) == NULL && xuiCanvasGetDrawCount(pCanvas) == iDrawCount,
				"padding and blank area cannot start a pen stroke");
			XUI_TEST_CHECK(xuiInputPointerUp(pContext, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
				xuiDispatchPendingEvents(pContext) == XUI_OK, "release pointer outside the backing surface");
		}
		int x = (int)tWorld.fX + 64, y = (int)tWorld.fY + 46;
		XUI_TEST_CHECK(xuiInputPointerDown(pContext, x, y, XUI_POINTER_BUTTON_LEFT,
			XUI_POINTER_BUTTON_LEFT) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK &&
			xuiGetPointerCapture(pContext) == pViewport, "last visible pixel can start a stroke");
		xuiTestRecorderGetLastPoint(&tState, &fX, &fY);
		XUI_TEST_CHECK(fX == 59 && fY == 39, "pen starts at the last backing surface pixel");
		XUI_TEST_CHECK(xuiInputPointerUp(pContext, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK, "release pen at the backing surface edge");
	} else if ( iCase == XUI_CANVAS_TEST_FRAME_SCROLL ) {
		XUI_TEST_CHECK(xuiScrollFrameSetOffset(xuiCanvasGetFrameWidget(pCanvas), 20.4f, 10.6f) == XUI_OK &&
			xuiRenderPrepare(pContext) == XUI_OK, "prepare after direct frame scroll");
		tSrc = xuiTestSurfaceGetLastSrc(pCache);
		tDst = xuiTestSurfaceGetLastDst(pCache);
		XUI_TEST_CHECK(tSrc.fX == 20 && tSrc.fY == 11, "direct frame scroll updates the cached source");
		xuiTestSurfaceReset(pCache);
		XUI_TEST_CHECK(xuiScrollFrameSetOffset(xuiCanvasGetFrameWidget(pCanvas), 20.1f, 11.2f) == XUI_OK &&
			xuiRenderPrepare(pContext) == XUI_OK && xuiTestSurfaceGetDrawCount(pCache) == 0,
			"direct frame scroll within the same snapped pixel reuses the cache");
		int x = (int)(tWorld.fX + tDst.fX) + 7, y = (int)(tWorld.fY + tDst.fY) + 9;
		XUI_TEST_CHECK(xuiInputPointerDown(pContext, x, y, XUI_POINTER_BUTTON_LEFT,
			XUI_POINTER_BUTTON_LEFT) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK &&
			xuiGetPointerCapture(pContext) == pViewport, "pen starts over the scrolled image");
		xuiTestRecorderGetLastPoint(&tState, &fX, &fY);
		XUI_TEST_CHECK(fX == tSrc.fX + 7 && fY == tSrc.fY + 9, "pen and image use the same snapped offset");
		XUI_TEST_CHECK(xuiWidgetSetVisible(pRoot, 0) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == NULL,
			"hiding an ancestor releases the canvas pen");
		xuiTestSurfaceReset(pCache);
		XUI_TEST_CHECK(xuiScrollFrameSetOffset(xuiCanvasGetFrameWidget(pCanvas), 31, 29) == XUI_OK &&
			xuiRenderPrepare(pContext) == XUI_OK && xuiTestSurfaceGetDrawCount(pCache) == 0,
			"hidden canvas does not repaint");
		XUI_TEST_CHECK(xuiWidgetSetVisible(pRoot, 1) == XUI_OK && xuiRenderPrepare(pContext) == XUI_OK,
			"prepare canvas after showing ancestor");
		tSrc = xuiTestSurfaceGetLastSrc(xuiWidgetGetCacheSurface(pViewport, xuiWidgetGetStateId(pViewport)));
		XUI_TEST_CHECK(tSrc.fX == 31 && tSrc.fY == 29, "first visible frame uses the latest scrolled image");
	} else if ( iCase == XUI_CANVAS_TEST_GENERATION ) {
		xuiTestSurfaceReset(pCache);
		XUI_TEST_CHECK(tState.hooks.surfaceUpdateRGBA(&tState.hooks, pSurface,
			(xui_rect_i_t){0, 0, 1, 1}, NULL, 0) == XUI_OK, "external canvas mutation");
		pMissedGenerationSurface = pSurface;
		XUI_TEST_CHECK(xuiRenderPrepare(pContext) == XUI_OK && !pMissedGenerationSurface &&
			xuiTestSurfaceGetDrawCount(pCache) == 0, "one generation query is missed");
		XUI_TEST_CHECK(xuiRenderPrepare(pContext) == XUI_OK &&
			xuiTestSurfaceGetDrawCount(pCache) > 0, "recovered generation query refreshes the stale viewport");
		xuiTestSurfaceReset(pCache);
		XUI_TEST_CHECK(xuiRenderPrepare(pContext) == XUI_OK && xuiTestSurfaceGetDrawCount(pCache) == 0,
			"unchanged generation reuses the refreshed cache");
	} else {
		xui_widget pFrame = xuiCanvasGetFrameWidget(pCanvas);
		xui_widget pAfterMove = NULL;
		const int bSamePixel = iCase == XUI_CANVAS_TEST_SAME_PIXEL_PAN;
		const int bClipped = iCase == XUI_CANVAS_TEST_ANCESTOR_CLIP;
		const int bContinues = bSamePixel || bClipped;
		const int x = tWorld.fX + 16, y = tWorld.fY + 20;
		XUI_TEST_CHECK(xuiCanvasSetOffset(pCanvas, 20.1f, 10.1f) == XUI_OK &&
			xuiRenderPrepare(pContext) == XUI_OK, "start test with a nonzero snapped pan");
		if ( bClipped ) {
			iDrawCount = xuiCanvasGetDrawCount(pCanvas);
			XUI_TEST_CHECK(xuiInputPointerDown(pContext, x + 10, y, XUI_POINTER_BUTTON_LEFT,
				XUI_POINTER_BUTTON_LEFT) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK &&
				xuiGetPointerCapture(pContext) == NULL && xuiCanvasGetDrawCount(pCanvas) == iDrawCount &&
				xuiInputPointerUp(pContext, x + 10, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
				xuiDispatchPendingEvents(pContext) == XUI_OK, "clipped image pixels cannot start a stroke");
		}
		XUI_TEST_CHECK(xuiInputPointerDown(pContext, x, y, XUI_POINTER_BUTTON_LEFT,
			XUI_POINTER_BUTTON_LEFT) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK &&
			xuiGetPointerCapture(pContext) == pViewport, "visible image starts the stroke");
		xuiTestRecorderGetLastPoint(&tState, &fX, &fY);
		XUI_TEST_CHECK(fX == 31 && fY == 23, "initial stroke uses the padded and panned origin");
		iDrawCount = xuiCanvasGetDrawCount(pCanvas);
		if ( iCase == XUI_CANVAS_TEST_VIEWPORT_MOVE ) {
			XUI_TEST_CHECK(xuiWidgetSetRect(pCanvas, (xui_rect_t){20, 18, 180, 140}) == XUI_OK &&
				xuiRenderPrepare(pContext) == XUI_OK && xuiWidgetGetWorldRect(pViewport).fX == tWorld.fX + 8,
				"move the viewport under a captured pointer");
		} else if ( iCase == XUI_CANVAS_TEST_ACCESSIBLE_PAN ) {
			xui_widget pBar = xuiScrollFrameGetHScrollBarWidget(pFrame);
			xui_accessible_node_t tNode = {.iSize = sizeof(tNode)};
			XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pBar, 0, &tNode) == XUI_OK &&
				tNode.iRole == XUI_ACCESSIBLE_ROLE_SCROLLBAR &&
				xuiWidgetSetAccessibleNumberValue(pBar, tNode.iId, 51) == XUI_OK &&
				xuiCanvasGetOffset(pCanvas, &fX, &fY) == XUI_OK && fX == 51 &&
				xuiGetPointerCapture(pContext) == NULL, "accessible scrollbar pan immediately ends pen capture");
		} else if ( !bClipped ) {
			XUI_TEST_CHECK(xuiScrollFrameSetOffset(pFrame, bSamePixel ? 20.4f : 51.0f, 10.1f) == XUI_OK,
				"pan the exposed frame while the pen is down");
			if ( iCase == XUI_CANVAS_TEST_PAN_BEFORE_PAINT ) {
				XUI_TEST_CHECK(xuiRenderPrepare(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == NULL,
					"preparing the panned image releases the stale pen before more input");
			}
		}
		if ( iCase != XUI_CANVAS_TEST_PAN_BEFORE_UP ) {
			XUI_TEST_CHECK(xuiInputPointerMove(pContext, x + 2, y, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
				xuiDispatchPendingEvents(pContext) == XUI_OK, "move the pointer after the viewport update");
			pAfterMove = xuiGetPointerCapture(pContext);
		}
		XUI_TEST_CHECK(xuiInputPointerUp(pContext, x + 2, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == NULL,
			"release the pointer after the viewport update");
		if ( xuiCanvasGetDrawCount(pCanvas) != iDrawCount + bContinues ) {
			printf("  viewport case %d: %d post-update marks\n", iCase,
				xuiCanvasGetDrawCount(pCanvas) - iDrawCount);
		}
		XUI_TEST_CHECK(xuiCanvasGetDrawCount(pCanvas) == iDrawCount + bContinues,
			"only an unchanged mapping can extend the captured stroke");
		XUI_TEST_CHECK(iCase == XUI_CANVAS_TEST_PAN_BEFORE_UP || pAfterMove == (bContinues ? pViewport : NULL),
			"only an unchanged mapping retains capture after a move");
		XUI_TEST_CHECK(xuiInputPointerDown(pContext, x, y, XUI_POINTER_BUTTON_LEFT,
			XUI_POINTER_BUTTON_LEFT) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK &&
			xuiGetPointerCapture(pContext) == pViewport, "next stroke reacquires capture");
		xuiTestRecorderGetLastPoint(&tState, &fX, &fY);
		float fExpectedX = bContinues ? 31 : (iCase == XUI_CANVAS_TEST_VIEWPORT_MOVE ? 23 : 62);
		XUI_TEST_CHECK(fX == fExpectedX && fY == (iCase == XUI_CANVAS_TEST_VIEWPORT_MOVE ? 21 : 23),
			"next stroke uses the updated mapping");
		XUI_TEST_CHECK(xuiInputPointerUp(pContext, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == NULL,
			"next stroke releases capture");
	}

cleanup:
	pMissedGenerationSurface = NULL;
	if ( pContext != NULL ) xuiDestroy(pContext);
	return iFailed;
}

static int __xuiCanvasBasics(void)
{
	xui_test_recorder_t tState;
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pCanvas;
	xui_widget pLazyCanvas;
	xui_widget pViewport;
	xui_surface pTarget;
	xui_surface pCanvasSurface;
	xui_surface pViewportCache;
	xui_surface pOldSurface;
	xui_canvas_desc_t tDesc;
	xui_canvas_desc_t tInvalidDesc;
	xui_event_t tEvent;
	xui_rect_t tViewportWorld;
	xui_rect_t tViewportContent;
	xui_vec2_t tMeasured;
	xui_mesh_vertex_t arrVertices[3];
	xui_surface_vertex_t arrQuad[4];
	uint32_t arrIndices[3];
	float fWidth;
	float fHeight;
	float fOffsetX;
	float fOffsetY;
	float fMaxX;
	float fMaxY;
	int bPenEnabled;
	float fPenWidth;
	uint32_t iPenColor;
	int iDrawCount;
	int iSurfaceDestroyCount;
	int iRet;
	int iFailed;

	pContext = NULL;
	pRoot = NULL;
	pCanvas = NULL;
	pLazyCanvas = NULL;
	pTarget = NULL;
	iFailed = 0;
	xuiTestRecorderInit(&tState);

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && pContext != NULL, "context create");
	iRet = xuiTestRecord(pContext, &tState.hooks);
	XUI_TEST_CHECK(iRet == XUI_OK, "proxy set");
	iRet = xuiInputViewport(pContext, 360.0f, 240.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport");

	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK && pRoot != NULL, "root create");
	xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 360.0f, 240.0f});
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "set root");
	pCanvas = (xui_widget)(uintptr_t)1;
	iRet = xuiCanvasCreate(NULL, &pCanvas, NULL);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pCanvas == NULL,
		"reject invalid context");

	memset(&tInvalidDesc, 0, sizeof(tInvalidDesc));
	tInvalidDesc.iSize = sizeof(tInvalidDesc);
	tInvalidDesc.fCanvasWidth = NAN;
	iRet = xuiCanvasCreate(pContext, &pCanvas, &tInvalidDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pCanvas == NULL, "reject NaN canvas descriptor");
	tInvalidDesc.fCanvasWidth = INFINITY;
	iRet = xuiCanvasCreate(pContext, &pCanvas, &tInvalidDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pCanvas == NULL, "reject infinite canvas descriptor");
	tInvalidDesc.fCanvasWidth = 32768.0f;
	iRet = xuiCanvasCreate(pContext, &pCanvas, &tInvalidDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pCanvas == NULL, "reject oversized canvas descriptor");
	tInvalidDesc.fCanvasWidth = 320.0f;
	tInvalidDesc.fCanvasHeight = 240.0f;
	tInvalidDesc.fWheelStep = NAN;
	iRet = xuiCanvasCreate(pContext, &pCanvas, &tInvalidDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pCanvas == NULL, "reject NaN canvas metric");
	tInvalidDesc.fWheelStep = 0.0f;
	tInvalidDesc.iScrollbarMode = 99;
	pCanvas = (xui_widget)(uintptr_t)1;
	iRet = xuiCanvasCreate(pContext, &pCanvas, &tInvalidDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pCanvas == NULL, "reject invalid mode and clear output");

	memset(&tInvalidDesc, 0, sizeof(tInvalidDesc));
	tInvalidDesc.iSize = sizeof(tInvalidDesc);
	tInvalidDesc.fCanvasWidth = 100.4f;
	tInvalidDesc.fCanvasHeight = 80.6f;
	tInvalidDesc.iPolicyX = XUI_SCROLLBAR_POLICY_AUTO;
	tInvalidDesc.iPolicyY = XUI_SCROLLBAR_POLICY_AUTO;
	tInvalidDesc.iScrollbarMode = XUI_SCROLLBAR_MODE_COMPACT;
	tInvalidDesc.iWheelAxis = XUI_WHEEL_AXIS_BOTH;
	tInvalidDesc.iCornerMode = XUI_SCROLL_FRAME_CORNER_NONE;
	iRet = xuiCanvasCreate(pContext, &pLazyCanvas, &tInvalidDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pLazyCanvas != NULL, "lazy canvas create");
	iRet = xuiCanvasGetCanvasSize(pLazyCanvas, &fWidth, &fHeight);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiCanvasNear(fWidth, 100.0f) &&
		__xuiCanvasNear(fHeight, 81.0f), "fractional canvas dimensions canonicalized");
	xuiTestRecorderFailNextSurfaceCreate(&tState, XUI_ERROR_OUT_OF_MEMORY);
	iRet = xuiCanvasSetCanvasSize(pLazyCanvas, 120.4f, 90.6f);
	XUI_TEST_CHECK(iRet == XUI_OK, "untouched canvas resize stays lazy");
	iRet = xuiCanvasDrawPoint(pLazyCanvas, 1.0f, 1.0f, 2.0f, XUI_COLOR_RGBA(1, 2, 3, 0));
	XUI_TEST_CHECK(iRet == XUI_OK, "transparent draw stays lazy");
	XUI_TEST_CHECK(xuiCanvasGetSurface(pLazyCanvas) == NULL, "lazy operations preserve pending create failure");
	XUI_TEST_CHECK(xuiCanvasGetSurface(pLazyCanvas) != NULL, "lazy surface creates on demand");
	xuiWidgetDestroy(pLazyCanvas);
	pLazyCanvas = NULL;

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.fCanvasWidth = 480.0f;
	tDesc.fCanvasHeight = 320.0f;
	tDesc.fViewportWidth = 180.0f;
	tDesc.fViewportHeight = 140.0f;
	tDesc.iPolicyX = XUI_SCROLLBAR_POLICY_AUTO;
	tDesc.iPolicyY = XUI_SCROLLBAR_POLICY_AUTO;
	tDesc.iScrollbarMode = XUI_SCROLLBAR_MODE_FULL;
	tDesc.iWheelAxis = XUI_WHEEL_AXIS_BOTH;
	tDesc.iCornerMode = XUI_SCROLL_FRAME_CORNER_GRIP;
	tDesc.fScrollbarSize = 16.0f;
	tDesc.iClearColor = XUI_COLOR_RGBA(255, 255, 255, 255);
	tDesc.iPenColor = XUI_COLOR_RGBA(20, 90, 210, 255);
	iRet = xuiCanvasCreate(pContext, &pCanvas, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pCanvas != NULL, "canvas create");
	XUI_TEST_CHECK(xuiScrollFrameGetScrollbarMode(xuiCanvasGetFrameWidget(pCanvas)) ==
		XUI_SCROLLBAR_MODE_FULL, "canvas delegates full scrollbar mode to scroll frame");
	iRet = xuiWidgetMeasure(pCanvas, (xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiCanvasNear(tMeasured.fX, 180.0f) && __xuiCanvasNear(tMeasured.fY, 140.0f), "canvas extent does not define viewport");
	iRet = xuiWidgetMeasure(pCanvas, (xui_vec2_t){100.0f, 80.0f}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiCanvasNear(tMeasured.fX, 100.0f) &&
		__xuiCanvasNear(tMeasured.fY, 80.0f),
		"canvas viewport hint honors finite constraints");
	iRet = xuiWidgetAddChild(pRoot, pCanvas);
	XUI_TEST_CHECK(iRet == XUI_OK, "add canvas");
	xuiWidgetSetRect(pCanvas, (xui_rect_t){12.0f, 16.0f, 180.0f, 140.0f});

	iRet = xuiTestSurfaceCreate(&tState, &pTarget, 360, 240, XUI_SURFACE_USAGE_TARGET);
	XUI_TEST_CHECK(iRet == XUI_OK && pTarget != NULL, "target create");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout");
	iRet = xuiUpdate(pContext, 0.016f);
	XUI_TEST_CHECK(iRet == XUI_OK, "update");
	iRet = __xuiCanvasRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "initial render");

	iRet = xuiCanvasGetCanvasSize(pCanvas, &fWidth, &fHeight);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiCanvasNear(fWidth, 480.0f) && __xuiCanvasNear(fHeight, 320.0f), "canvas size");
	XUI_TEST_CHECK(xuiCanvasGetFrameWidget(pCanvas) != NULL && xuiCanvasGetViewportWidget(pCanvas) != NULL, "child accessors");
	pCanvasSurface = xuiCanvasGetSurface(pCanvas);
	XUI_TEST_CHECK(pCanvasSurface != NULL, "surface accessor");
	pViewport = xuiCanvasGetViewportWidget(pCanvas);
	pViewportCache = xuiWidgetGetCacheSurface(pViewport,
		xuiWidgetGetStateId(pViewport));
	XUI_TEST_CHECK(pViewportCache != NULL, "viewport cache surface");
	xuiTestSurfaceReset(pViewportCache);
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTestSurfaceGetDrawCount(pViewportCache) == 0,
		"unchanged canvas surface reuses viewport cache");
	iRet = tState.hooks.surfaceUpdateRGBA(&tState.hooks, pCanvasSurface,
		(xui_rect_i_t){0, 0, 1, 1}, NULL, 0);
	if ( iRet == XUI_OK ) iRet = xuiRenderPrepare(pContext);
	pViewportCache = xuiWidgetGetCacheSurface(pViewport,
		xuiWidgetGetStateId(pViewport));
	XUI_TEST_CHECK(iRet == XUI_OK && pViewportCache != NULL &&
		xuiTestSurfaceGetDrawCount(pViewportCache) > 0,
		"external canvas surface update rebuilds viewport cache");
	pOldSurface = pCanvasSurface;
	xuiTestRecorderFailNextSurfaceCreate(&tState, XUI_ERROR_OUT_OF_MEMORY);
	iRet = xuiCanvasSetCanvasSize(pCanvas, 300.0f, 220.0f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_OUT_OF_MEMORY, "resize propagates surface creation failure");
	iRet = xuiCanvasGetCanvasSize(pCanvas, &fWidth, &fHeight);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiCanvasNear(fWidth, 480.0f) && __xuiCanvasNear(fHeight, 320.0f), "failed resize preserves dimensions");
	XUI_TEST_CHECK(xuiCanvasGetSurface(pCanvas) == pOldSurface, "failed resize preserves surface");
	iSurfaceDestroyCount = xuiTestRecorderGetSurfaceDestroyCount(&tState);
	xuiTestRecorderSetSurfaceClearUnsupported(&tState, 1);
	xuiTestRecorderFailNextDrawEnd(&tState, XUI_ERROR_UNSUPPORTED);
	iRet = xuiCanvasSetCanvasSize(pCanvas, 301.0f, 221.0f);
	xuiTestRecorderSetSurfaceClearUnsupported(&tState, 0);
	XUI_TEST_CHECK(iRet == XUI_ERROR_UNSUPPORTED, "resize propagates temporary surface clear failure");
	XUI_TEST_CHECK(xuiTestRecorderGetSurfaceDestroyCount(&tState) == iSurfaceDestroyCount + 1, "failed resize destroys temporary surface");
	XUI_TEST_CHECK(xuiCanvasGetSurface(pCanvas) == pOldSurface, "clear failure preserves old surface");
	iRet = xuiCanvasGetCanvasSize(pCanvas, &fWidth, &fHeight);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiCanvasNear(fWidth, 480.0f) && __xuiCanvasNear(fHeight, 320.0f), "clear failure preserves dimensions");
	XUI_TEST_CHECK(xuiCanvasSetCanvasSize(pCanvas, NAN, 220.0f) == XUI_ERROR_INVALID_ARGUMENT, "reject NaN resize");
	XUI_TEST_CHECK(xuiCanvasSetCanvasSize(pCanvas, 32768.0f, 220.0f) == XUI_ERROR_INVALID_ARGUMENT, "reject oversized resize");

	iRet = xuiCanvasClear(pCanvas, XUI_COLOR_RGBA(250, 250, 250, 255));
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTestSurfaceGetLastColor(pCanvasSurface) == XUI_COLOR_RGBA(250, 250, 250, 255), "clear");
	xuiTestRecorderSetSurfaceClearUnsupported(&tState, 1);
	iDrawCount = xuiCanvasGetDrawCount(pCanvas);
	iRet = xuiCanvasClear(pCanvas, XUI_COLOR_RGBA(245, 245, 245, 255));
	xuiTestRecorderSetSurfaceClearUnsupported(&tState, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCanvasGetDrawCount(pCanvas) == iDrawCount + 1, "fallback clear counts once");
	XUI_TEST_CHECK(xuiTestSurfaceGetLastColor(pCanvasSurface) == XUI_COLOR_RGBA(245, 245, 245, 255), "fallback clear color");
	xuiTestRecorderFailNextDrawEnd(&tState, XUI_ERROR_UNSUPPORTED);
	iDrawCount = xuiCanvasGetDrawCount(pCanvas);
	iRet = xuiCanvasDrawPoint(pCanvas, 2.0f, 3.0f, 1.0f, XUI_COLOR_WHITE);
	XUI_TEST_CHECK(iRet == XUI_ERROR_UNSUPPORTED && xuiCanvasGetDrawCount(pCanvas) == iDrawCount, "draw end failure is propagated");
	iRet = xuiCanvasDrawRectFill(pCanvas, (xui_rect_t){20.0f, 24.0f, 80.0f, 50.0f}, XUI_COLOR_RGBA(230, 80, 90, 255));
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCanvasGetDrawCount(pCanvas) >= 2, "rect fill");
	XUI_TEST_CHECK(xuiTestSurfaceGetRectFillColorCount(pCanvasSurface, XUI_COLOR_RGBA(230, 80, 90, 255)) == 1, "rect color count");
	iRet = xuiCanvasDrawLine(pCanvas, 12.0f, 12.0f, 120.0f, 90.0f, 4.0f, XUI_COLOR_RGBA(20, 90, 210, 255));
	XUI_TEST_CHECK(iRet == XUI_OK, "line");
	iRet = xuiCanvasDrawCircleStroke(pCanvas, 150.0f, 90.0f, 24.0f, 3.0f, XUI_COLOR_RGBA(30, 160, 110, 255));
	XUI_TEST_CHECK(iRet == XUI_OK, "circle stroke");
	XUI_TEST_CHECK(xuiCanvasDrawPoint(pCanvas, NAN, 1.0f, 1.0f, XUI_COLOR_WHITE) == XUI_ERROR_INVALID_ARGUMENT, "reject NaN point");
	XUI_TEST_CHECK(xuiCanvasDrawLine(pCanvas, 0.0f, 0.0f, INFINITY, 1.0f, 1.0f, XUI_COLOR_WHITE) == XUI_ERROR_INVALID_ARGUMENT, "reject infinite line");
	XUI_TEST_CHECK(xuiCanvasDrawCircleFill(pCanvas, 1.0f, 1.0f, -1.0f, XUI_COLOR_WHITE) == XUI_ERROR_INVALID_ARGUMENT, "reject negative circle radius");
	XUI_TEST_CHECK(xuiCanvasDrawRectFill(pCanvas, (xui_rect_t){0, 0, -1, 1}, XUI_COLOR_WHITE) == XUI_ERROR_INVALID_ARGUMENT, "reject negative rectangle");
	XUI_TEST_CHECK(xuiCanvasSetPen(pCanvas, 1, NAN, XUI_COLOR_WHITE) == XUI_ERROR_INVALID_ARGUMENT, "reject NaN pen width");
	memset(arrQuad, 0, sizeof(arrQuad));
	arrQuad[2].fU = NAN;
	XUI_TEST_CHECK(xuiCanvasDrawSurfaceQuad(pCanvas, pTarget, arrQuad, 0) == XUI_ERROR_INVALID_ARGUMENT, "reject NaN surface quad");

	arrVertices[0] = (xui_mesh_vertex_t){220.0f, 34.0f, XUI_COLOR_RGBA(40, 80, 180, 255)};
	arrVertices[1] = (xui_mesh_vertex_t){280.0f, 110.0f, XUI_COLOR_RGBA(40, 180, 120, 255)};
	arrVertices[2] = (xui_mesh_vertex_t){190.0f, 120.0f, XUI_COLOR_RGBA(220, 140, 60, 255)};
	arrIndices[0] = 0;
	arrIndices[1] = 1;
	arrIndices[2] = 2;
	iRet = xuiCanvasDrawMeshTriangles(pCanvas, arrVertices, 3, arrIndices, 3, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTestRecorderGetMeshDrawCount(&tState) == 1, "mesh");
	XUI_TEST_CHECK(xuiCanvasDrawMeshTriangles(pCanvas, arrVertices, 3, arrIndices, 2, 0) == XUI_ERROR_INVALID_ARGUMENT, "reject partial mesh triangle");
	arrIndices[2] = 3;
	XUI_TEST_CHECK(xuiCanvasDrawMeshTriangles(pCanvas, arrVertices, 3, arrIndices, 3, 0) == XUI_ERROR_INVALID_ARGUMENT, "reject out of range mesh index");
	arrIndices[2] = 2;
	arrVertices[1].fX = NAN;
	XUI_TEST_CHECK(xuiCanvasDrawMeshTriangles(pCanvas, arrVertices, 3, arrIndices, 3, 0) == XUI_ERROR_INVALID_ARGUMENT, "reject NaN mesh vertex");
	arrVertices[1].fX = 280.0f;

	iRet = xuiCanvasSetOffset(pCanvas, 120.0f, 80.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set offset");
	iRet = xuiCanvasGetOffset(pCanvas, &fOffsetX, &fOffsetY);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiCanvasNear(fOffsetX, 120.0f) && __xuiCanvasNear(fOffsetY, 80.0f), "get offset");
	iRet = xuiCanvasScrollBy(pCanvas, XUI_LAYOUT_UNBOUNDED,
		XUI_LAYOUT_UNBOUNDED);
	if ( iRet == XUI_OK ) iRet = xuiScrollModelGetMaxOffset(
		xuiCanvasGetModel(pCanvas), &fMaxX, &fMaxY);
	if ( iRet == XUI_OK ) iRet = xuiCanvasGetOffset(pCanvas, &fOffsetX, &fOffsetY);
	XUI_TEST_CHECK(iRet == XUI_OK && fOffsetX == fMaxX && fOffsetY == fMaxY,
		"wide relative scroll saturates at the canvas boundary");
	iRet = xuiCanvasSetOffset(pCanvas, 120.0f, 80.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore canvas offset after wide scroll");
	iRet = __xuiCanvasRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "scrolled render");
	XUI_TEST_CHECK(xuiTestSurfaceGetDrawCount(pTarget) > 0, "scrolled render draw count");

	iRet = xuiCanvasSetCanvasSize(pCanvas, 260.0f, 200.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "resize");
	iRet = xuiCanvasGetCanvasSize(pCanvas, &fWidth, &fHeight);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiCanvasNear(fWidth, 260.0f) && __xuiCanvasNear(fHeight, 200.0f), "resized size");
	iRet = xuiWidgetMeasure(pCanvas, (xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiCanvasNear(tMeasured.fX, 180.0f) && __xuiCanvasNear(tMeasured.fY, 140.0f), "canvas resize keeps viewport hint");

	iRet = xuiCanvasSetPen(pCanvas, 1, 5.0f, XUI_COLOR_RGBA(90, 70, 210, 255));
	XUI_TEST_CHECK(iRet == XUI_OK, "set pen");
	iRet = xuiCanvasGetPen(pCanvas, &bPenEnabled, &fPenWidth, &iPenColor);
	XUI_TEST_CHECK(iRet == XUI_OK && bPenEnabled && __xuiCanvasNear(fPenWidth, 5.0f) && iPenColor == XUI_COLOR_RGBA(90, 70, 210, 255), "get pen");
	pViewport = xuiCanvasGetViewportWidget(pCanvas);
	tViewportWorld = xuiWidgetGetWorldRect(pViewport);
	iRet = xuiInputPointerDown(pContext, tViewportWorld.fX + 20.0f, tViewportWorld.fY + 20.0f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "pen down input");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pViewport, "pen capture");
	iRet = xuiInputPointerMove(pContext, tViewportWorld.fX + 48.0f, tViewportWorld.fY + 44.0f, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "pen move input");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTestSurfaceGetRectFillColorCount(xuiCanvasGetSurface(pCanvas), XUI_COLOR_RGBA(90, 70, 210, 255)) >= 2, "pen draws");
	iDrawCount = xuiCanvasGetDrawCount(pCanvas);
	iRet = xuiInputPointerMove(pContext, tViewportWorld.fX + 48.0f,
		tViewportWorld.fY + 44.0f, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCanvasGetDrawCount(pCanvas) == iDrawCount,
		"duplicate pen sample does not redraw");
	iRet = xuiInputPointerUp(pContext, tViewportWorld.fX + 48.0f, tViewportWorld.fY + 44.0f, XUI_POINTER_BUTTON_LEFT, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "pen up input");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL, "pen release");

	iDrawCount = xuiCanvasGetDrawCount(pCanvas);
	iRet = xuiInputPointerDown(pContext, tViewportWorld.fX + 24.0f,
		tViewportWorld.fY + 24.0f, XUI_POINTER_BUTTON_LEFT,
		XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUp(pContext,
		tViewportWorld.fX + 40.0f, tViewportWorld.fY + 36.0f,
		XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL &&
		xuiCanvasGetDrawCount(pCanvas) == iDrawCount + 2,
		"pointer-up position supplies the final pen sample");

	iRet = xuiInputPointerDown(pContext, tViewportWorld.fX + 20.0f, tViewportWorld.fY + 20.0f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "pen disable down input");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pViewport, "pen disable capture");
	iRet = xuiCanvasSetPen(pCanvas, 0, 0.0f, iPenColor);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL, "disabling pen cancels capture");
	iRet = xuiCanvasSetPen(pCanvas, 1, 5.0f, iPenColor);
	XUI_TEST_CHECK(iRet == XUI_OK, "reenable pen");
	iRet = xuiInputPointerDown(pContext, tViewportWorld.fX + 20.0f,
		tViewportWorld.fY + 20.0f, XUI_POINTER_BUTTON_LEFT,
		XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiCanvasSetScrollbarPolicy(pCanvas,
		XUI_SCROLLBAR_POLICY_AUTO, XUI_SCROLLBAR_POLICY_AUTO);
	if ( iRet == XUI_OK ) iRet = xuiCanvasSetScrollbarMode(pCanvas,
		XUI_SCROLLBAR_MODE_FULL);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pViewport,
		"idempotent scrollbar configuration preserves active pen stroke");
	iRet = xuiCanvasSetScrollbarPolicy(pCanvas, XUI_SCROLLBAR_POLICY_ALWAYS,
		XUI_SCROLLBAR_POLICY_AUTO);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL,
		"changed scrollbar policy cancels active pen stroke");
	XUI_TEST_CHECK(xuiCanvasSetScrollbarPolicy(pCanvas, XUI_SCROLLBAR_POLICY_AUTO,
		XUI_SCROLLBAR_POLICY_AUTO) == XUI_OK, "restore canvas scrollbar policy");
	iRet = xuiInputPointerDown(pContext, tViewportWorld.fX + 20.0f,
		tViewportWorld.fY + 20.0f, XUI_POINTER_BUTTON_LEFT,
		XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiCanvasSetScrollbarMode(pCanvas,
		XUI_SCROLLBAR_MODE_COMPACT);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL,
		"changed scrollbar mode cancels active pen stroke");
	XUI_TEST_CHECK(xuiCanvasSetScrollbarMode(pCanvas, XUI_SCROLLBAR_MODE_FULL) ==
		XUI_OK, "restore canvas scrollbar mode");
	iRet = xuiInputPointerDown(pContext, tViewportWorld.fX + 20.0f,
		tViewportWorld.fY + 20.0f, XUI_POINTER_BUTTON_LEFT,
		XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pViewport,
		"programmatic scroll starts with pen capture");
	iRet = xuiCanvasSetOffset(pCanvas, 0.0f, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL,
		"programmatic scroll cancels the active pen stroke");

	iRet = xuiInputPointerDown(pContext, tViewportWorld.fX + 20.0f, tViewportWorld.fY + 20.0f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "lost button down input");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pViewport, "lost button capture");
	iRet = xuiInputPointerMove(pContext, tViewportWorld.fX + 24.0f, tViewportWorld.fY + 24.0f, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "lost button move input");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL, "lost button move cancels capture");

	iRet = xuiInputPointerDown(pContext, tViewportWorld.fX + 20.0f, tViewportWorld.fY + 20.0f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "disable widget down input");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pViewport, "disable widget capture");
	iRet = xuiWidgetSetEnabled(pCanvas, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "disable canvas");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL, "disabled canvas cancels capture");
	XUI_TEST_CHECK(xuiWidgetSetEnabled(pCanvas, 1) == XUI_OK, "enable canvas");
	XUI_TEST_CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK, "dispatch enabled canvas");

	iRet = xuiInputPointerDown(pContext, tViewportWorld.fX + 20.0f, tViewportWorld.fY + 20.0f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport mutation down input");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pViewport, "viewport mutation capture");
	iRet = xuiCanvasSetViewportHint(pCanvas, 181.0f, 141.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL, "viewport mutation cancels capture");
	iRet = xuiCanvasGetViewportHint(pCanvas, &fWidth, &fHeight);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiCanvasNear(fWidth, 181.0f) && __xuiCanvasNear(fHeight, 141.0f), "canvas viewport hint");
	iRet = xuiScrollFrameGetViewportHint(xuiCanvasGetFrameWidget(pCanvas), &fOffsetX, &fOffsetY);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiCanvasNear(fOffsetX, fWidth) && __xuiCanvasNear(fOffsetY, fHeight), "frame is viewport hint source");

	iRet = xuiWidgetSetPadding(pViewport, (xui_thickness_t){5.0f, 7.0f, 0.0f, 0.0f});
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	if ( iRet == XUI_OK ) iRet = xuiUpdate(pContext, 0.016f);
	if ( iRet == XUI_OK ) iRet = xuiCanvasSetOffset(pCanvas, 20.4f, 10.6f);
	XUI_TEST_CHECK(iRet == XUI_OK, "prepare padded viewport coordinates");
	tViewportWorld = xuiWidgetGetWorldRect(pViewport);
	tViewportContent = xuiWidgetGetContentRect(pViewport);
	tState.fLastPointX = -1.0f;
	tState.fLastPointY = -1.0f;
	iRet = xuiInputPointerDown(pContext,
		(int)(tViewportWorld.fX + tViewportContent.fX + 7.0f),
		(int)(tViewportWorld.fY + tViewportContent.fY + 9.0f),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	xuiTestRecorderGetLastPoint(&tState, &fWidth, &fHeight);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiCanvasNear(fWidth, 27.0f) &&
		__xuiCanvasNear(fHeight, 20.0f), "pen matches padded viewport and snapped scroll offset");
	iRet = xuiInputPointerUp(pContext,
		(int)(tViewportWorld.fX + tViewportContent.fX + 7.0f),
		(int)(tViewportWorld.fY + tViewportContent.fY + 9.0f),
		XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "release padded pen");

	{
		int x = tViewportWorld.fX + tViewportContent.fX + 20;
		int y = tViewportWorld.fY + tViewportContent.fY + 20;
		XUI_TEST_CHECK(xuiInputPointerDown(pContext, x, y, XUI_POINTER_BUTTON_LEFT,
			XUI_POINTER_BUTTON_LEFT) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK &&
			xuiGetPointerCapture(pContext) == pViewport, "first pen stroke owns capture");
		XUI_TEST_CHECK(xuiInputPointerUp(pContext, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
			xuiInputPointerDown(pContext, x + 1, y, XUI_POINTER_BUTTON_LEFT,
			XUI_POINTER_BUTTON_LEFT) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK &&
			xuiGetPointerCapture(pContext) == pViewport, "queued second stroke acquires capture");
		iDrawCount = xuiCanvasGetDrawCount(pCanvas);
		XUI_TEST_CHECK(xuiInputPointerMove(pContext, x + 5, y + 2, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK && xuiCanvasGetDrawCount(pCanvas) == iDrawCount + 1,
			"late capture loss from the first stroke cannot stop the second stroke");
		XUI_TEST_CHECK(xuiInputPointerUp(pContext, x + 8, y + 2, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK && xuiCanvasGetDrawCount(pCanvas) == iDrawCount + 2 &&
			xuiGetPointerCapture(pContext) == NULL, "second stroke samples its release and releases capture");
	}

	iRet = xuiInputPointerDownEx(pContext, 701u, XUI_POINTER_TYPE_TOUCH,
		(int)(tViewportWorld.fX + tViewportContent.fX + 10.0f),
		(int)(tViewportWorld.fY + tViewportContent.fY + 10.0f),
		XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 701u, XUI_POINTER_TYPE_TOUCH) == pViewport,
		"first touch owns pen capture");
	iRet = xuiInputPointerDownEx(pContext, 702u, XUI_POINTER_TYPE_TOUCH,
		(int)(tViewportWorld.fX + tViewportContent.fX + 20.0f),
		(int)(tViewportWorld.fY + tViewportContent.fY + 20.0f),
		XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUpEx(pContext, 702u, XUI_POINTER_TYPE_TOUCH,
		(int)(tViewportWorld.fX + tViewportContent.fX + 20.0f),
		(int)(tViewportWorld.fY + tViewportContent.fY + 20.0f),
		XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 701u, XUI_POINTER_TYPE_TOUCH) == pViewport &&
		xuiGetPointerCaptureEx(pContext, 702u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"second touch cannot steal or release pen capture");
	iRet = xuiInputPointerMoveEx(pContext, 701u, XUI_POINTER_TYPE_TOUCH,
		(int)(tViewportWorld.fX + tViewportContent.fX + 18.0f),
		(int)(tViewportWorld.fY + tViewportContent.fY + 10.0f), 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 701u, XUI_POINTER_TYPE_TOUCH) == pViewport,
		"touch move without mouse buttons preserves canvas capture");
	iRet = xuiInputPointerUpEx(pContext, 701u, XUI_POINTER_TYPE_TOUCH,
		(int)(tViewportWorld.fX + tViewportContent.fX + 10.0f),
		(int)(tViewportWorld.fY + tViewportContent.fY + 10.0f),
		XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 701u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"owning touch releases pen capture");
	iRet = xuiWidgetSetPadding(pViewport, (xui_thickness_t){0});
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	if ( iRet == XUI_OK ) iRet = xuiUpdate(pContext, 0.016f);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore viewport padding");
	iRet = xuiWidgetSetEnabled(pViewport, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "disable canvas viewport");
	iDrawCount = xuiCanvasGetDrawCount(pCanvas);
	memset(&tEvent, 0, sizeof(tEvent));
	tEvent.iSize = sizeof(tEvent);
	tEvent.iType = XUI_EVENT_POINTER_DOWN;
	tEvent.pTarget = pViewport;
	tEvent.iButton = XUI_POINTER_BUTTON_LEFT;
	tEvent.iButtons = XUI_POINTER_BUTTON_LEFT;
	tEvent.fX = tViewportWorld.fX + 20.0f;
	tEvent.fY = tViewportWorld.fY + 20.0f;
	iRet = xuiDispatchEvent(pContext, &tEvent);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL &&
		xuiCanvasGetDrawCount(pCanvas) == iDrawCount,
		"disabled viewport rejects directly dispatched pen input");
	iRet = xuiWidgetSetEnabled(pViewport, 1);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "reenable canvas viewport");

	iRet = xuiInputPointerDown(pContext, tViewportWorld.fX + 20.0f, tViewportWorld.fY + 20.0f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "hide widget down input");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pViewport, "hide widget capture");
	iRet = xuiWidgetSetVisible(pCanvas, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "hide canvas");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL, "hidden canvas cancels capture");

cleanup:
	if ( pLazyCanvas != NULL ) {
		xuiWidgetDestroy(pLazyCanvas);
	}
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	if ( iFailed ) {
		return 1;
	}
	return 0;
}

int main(void)
{
	int iFailed = __xuiCanvasBasics();
	iFailed |= __xuiCanvasViewportRegression(XUI_CANVAS_TEST_PEN_BOUNDS);
	iFailed |= __xuiCanvasViewportRegression(XUI_CANVAS_TEST_FRAME_SCROLL);
	iFailed |= __xuiCanvasViewportRegression(XUI_CANVAS_TEST_GENERATION);
	for ( int iCase = XUI_CANVAS_TEST_PAN_BEFORE_MOVE; iCase <= XUI_CANVAS_TEST_ANCESTOR_CLIP; ++iCase ) {
		iFailed |= __xuiCanvasViewportRegression(iCase);
	}
	if ( !iFailed ) printf("xui_canvas_test passed\n");
	return iFailed;
}
