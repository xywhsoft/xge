#include "xui.h"
#include "xui_test_recorder.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_carousel_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

typedef struct xui_carousel_test_state_t {
	int iChanges;
	int iOld;
	int iNew;
	int iEscapes;
	int bStopOnChange;
	int bDestroyOnChange;
} xui_carousel_test_state_t;

static xui_style_value_t __xuiCarouselStyleBool(int bValue)
{
	xui_style_value_t tValue;

	memset(&tValue, 0, sizeof(tValue));
	tValue.iSize = sizeof(tValue);
	tValue.iType = XUI_STYLE_VALUE_BOOL;
	tValue.iInt = bValue ? 1 : 0;
	return tValue;
}

static xui_style_property_t __xuiCarouselStyleProp(const char* sName,
	xui_style_value_t tValue)
{
	xui_style_property_t tProp;

	memset(&tProp, 0, sizeof(tProp));
	tProp.iSize = sizeof(tProp);
	tProp.sName = sName;
	tProp.tValue = tValue;
	return tProp;
}

static int __xuiCarouselRootEvent(xui_widget pWidget, const xui_event_t* pEvent,
	void* pUser)
{
	xui_carousel_test_state_t* pState = (xui_carousel_test_state_t*)pUser;

	(void)pWidget;
	if ( pState != NULL && pEvent != NULL &&
	     pEvent->iType == XUI_EVENT_KEY_DOWN && pEvent->iKey == XUI_KEY_ESCAPE ) {
		pState->iEscapes++;
	}
	return XUI_OK;
}

static void __xuiCarouselTestChanged(xui_widget pWidget, int iOldIndex, int iNewIndex, void* pUser)
{
	xui_carousel_test_state_t* pState;

	(void)pWidget;
	pState = (xui_carousel_test_state_t*)pUser;
	if ( pState != NULL ) {
		pState->iChanges++;
		pState->iOld = iOldIndex;
		pState->iNew = iNewIndex;
		if ( pState->bStopOnChange ) xuiCarouselSetAutoPlay(pWidget, 0, 0);
		if ( pState->bDestroyOnChange ) xuiWidgetDestroy(pWidget);
	}
}

typedef struct xui_carousel_blur_test_t {
	xui_context pContext;
	xui_widget pCarousel;
	xui_widget pOutside;
	int iCalls;
} xui_carousel_blur_test_t;

static int __xuiCarouselChildBlur(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_carousel_blur_test_t* pTest = (xui_carousel_blur_test_t*)pUser;
	if ( pEvent->pTarget != pWidget ) return XUI_OK;
	pTest->iCalls++;
	if ( pTest->pOutside != NULL ) return xuiSetFocusWidget(pTest->pContext, pTest->pOutside);
	return xuiCarouselSetCurrent(pTest->pCarousel, 2, 1);
}

static int __xuiCarouselPress(xui_context pContext, int iX, int iY, int bDown)
{
	int iRet = bDown ? xuiInputPointerDown(pContext, iX, iY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) :
		xuiInputPointerUp(pContext, iX, iY, XUI_POINTER_BUTTON_LEFT, 0);
	return iRet == XUI_OK ? xuiDispatchPendingEvents(pContext) : iRet;
}

static xui_draw_rect_stroke_proc g_onCarouselStroke;
static int g_iCarouselFocusStrokes;
static const uint32_t g_iCarouselFocusColor = XUI_COLOR_RGBA(31, 85, 143, 249);

static int __xuiCarouselStroke(xui_test_hooks hooks, xui_draw_context pDraw, xui_rect_t tRect,
	float fWidth, uint32_t iColor)
{
	if ( iColor == g_iCarouselFocusColor ) g_iCarouselFocusStrokes++;
	return g_onCarouselStroke(hooks, pDraw, tRect, fWidth, iColor);
}

#define CAROUSEL_CASE(expr, msg) do { \
	iCases++; \
	if ( !(expr) ) { printf("carousel container: %s\n", (msg)); iFailed++; } \
} while ( 0 )

static int __xuiCarouselContainerTest(void)
{
	xui_test_recorder_t hooks;
	xui_context pContext = NULL;
	xui_widget pRoot, pClip, pCarousel, pChild, pOutside, pOutgoing, pChrome;
	xui_surface pTarget = NULL;
	xui_rect_i_t tFull = {0, 0, 400, 200};
	xui_carousel_desc_t tDesc = {.iSize = sizeof(tDesc), .iPageCount = 3, .bShowIndicators = 1};
	xui_accessible_node_t tNode = {.iSize = sizeof(tNode)};
	xui_carousel_test_state_t tChange = {0};
	xui_carousel_blur_test_t tBlur;
	xui_rect_t tIndicator;
	int iCases = 0, iFailed = 0;
	int iCut;

	xuiTestRecorderInit(&hooks);
	g_onCarouselStroke = hooks.hooks.drawRectStroke;
	hooks.hooks.drawRectStroke = __xuiCarouselStroke;
	XUI_TEST_CHECK(xuiTestCreate(&hooks.hooks, NULL, &pContext) == XUI_OK &&
		xuiInputViewport(pContext, 400, 200) == XUI_OK &&
		xuiWidgetCreate(pContext, &pRoot) == XUI_OK && xuiSetRootWidget(pContext, pRoot) == XUI_OK &&
		xuiWidgetCreate(pContext, &pClip) == XUI_OK && xuiWidgetAddChild(pRoot, pClip) == XUI_OK &&
		xuiWidgetSetOverflow(pClip, XUI_OVERFLOW_CLIP) == XUI_OK &&
		xuiWidgetSetRect(pClip, (xui_rect_t){0, 0, 225, 200}) == XUI_OK &&
		xuiCarouselCreate(pContext, &pCarousel, &tDesc) == XUI_OK &&
		xuiWidgetSetRect(pCarousel, (xui_rect_t){20, 20, 240, 120}) == XUI_OK &&
		xuiWidgetAddChild(pClip, pCarousel) == XUI_OK && xuiLayout(pContext) == XUI_OK,
		"container fixture");
	XUI_TEST_CHECK(__xuiCarouselPress(pContext, 222, 80, 1) == XUI_OK &&
		xuiGetPointerCapture(pContext) == pCarousel, "capture visible part of next arrow");
	CAROUSEL_CASE(__xuiCarouselPress(pContext, 225, 80, 0) == XUI_OK &&
		xuiGetPointerCapture(pContext) == NULL && xuiCarouselGetCurrent(pCarousel) == 0 &&
		xuiCarouselGetHoverArrow(pCarousel) == XUI_CAROUSEL_ARROW_NONE,
		"release at ancestor clip edge must not activate or hover next arrow");
	CAROUSEL_CASE(xuiWidgetGetAccessibleNode(pCarousel, 0, &tNode) == XUI_OK &&
		tNode.tBounds.fW == 205, "clipped Carousel root bounds");
	XUI_TEST_CHECK(xuiCarouselSetCurrent(pCarousel, 0, 0) == XUI_OK, "reset clipped Carousel");
	CAROUSEL_CASE(__xuiCarouselPress(pContext, 222, 80, 1) == XUI_OK &&
		__xuiCarouselPress(pContext, 222, 80, 0) == XUI_OK && xuiCarouselGetCurrent(pCarousel) == 1,
		"visible portion of the next arrow remains clickable");
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pCarousel, 3, &tNode) == XUI_OK &&
		tNode.tBounds.fW >= 4, "indicator geometry");
	tIndicator = tNode.tBounds;
	iCut = tIndicator.fX + tIndicator.fW / 2;
	XUI_TEST_CHECK(xuiWidgetSetRect(pClip, (xui_rect_t){0, 0, iCut, 200}) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK, "clip indicator halfway");
	CAROUSEL_CASE(xuiWidgetGetAccessibleNode(pCarousel, 3, &tNode) == XUI_OK &&
		tNode.tBounds.fX == tIndicator.fX && tNode.tBounds.fW == iCut - tIndicator.fX &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) == 0, "partially clipped indicator bounds");
	XUI_TEST_CHECK(xuiWidgetSetRect(pClip, (xui_rect_t){0, 0, tIndicator.fX, 200}) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK, "fully clip indicator");
	CAROUSEL_CASE(xuiWidgetGetAccessibleNode(pCarousel, 3, &tNode) == XUI_OK &&
		tNode.tBounds.fW == 0 && (tNode.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) != 0,
		"fully clipped indicator retains its node and reports offscreen");
	CAROUSEL_CASE(__xuiCarouselPress(pContext, tIndicator.fX - 1, tIndicator.fY + tIndicator.fH / 2, 1) == XUI_OK &&
		xuiGetPointerCapture(pContext) == NULL, "fully clipped indicator has no extended target in the visible strip");
	XUI_TEST_CHECK(__xuiCarouselPress(pContext, tIndicator.fX - 1, tIndicator.fY + tIndicator.fH / 2, 0) == XUI_OK,
		"release beside fully clipped indicator");
	XUI_TEST_CHECK(xuiWidgetSetRect(pClip, (xui_rect_t){0, 0, 400, 200}) == XUI_OK &&
		xuiWidgetCreate(pContext, &pChild) == XUI_OK &&
		xuiWidgetSetRect(pChild, (xui_rect_t){80, 60, 100, 60}) == XUI_OK &&
		xuiWidgetSetFocusable(pChild, 1) == XUI_OK && xuiWidgetSetTabStop(pChild, 1) == XUI_OK &&
		xuiCarouselAddPageChild(pCarousel, 0, pChild) == XUI_OK &&
		xuiWidgetCreate(pContext, &pOutside) == XUI_OK && xuiWidgetSetFocusable(pOutside, 1) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pOutside) == XUI_OK && xuiLayout(pContext) == XUI_OK,
		"page child and outside focus fixtures");
	XUI_TEST_CHECK(xuiCarouselSetCurrent(pCarousel, 0, 0) == XUI_OK &&
		xuiSetFocusWidget(pContext, pChild) == XUI_OK, "focus outgoing page child");
	CAROUSEL_CASE(xuiCarouselSetCurrent(pCarousel, 1, 0) == XUI_OK &&
		xuiGetFocusWidget(pContext) == pCarousel, "changing page falls back to Carousel focus");
	XUI_TEST_CHECK(xuiCarouselSetCurrent(pCarousel, 0, 0) == XUI_OK &&
		xuiSetFocusWidget(pContext, pChild) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK,
		"reset before blur callback");
	tBlur = (xui_carousel_blur_test_t){pContext, pCarousel, pOutside, 0};
	XUI_TEST_CHECK(xuiWidgetSetEventHandler(pChild, XUI_EVENT_BLUR, __xuiCarouselChildBlur, &tBlur) == XUI_OK,
		"install child blur handler");
	CAROUSEL_CASE(xuiCarouselSetCurrent(pCarousel, 1, 0) == XUI_OK && tBlur.iCalls == 1 &&
		xuiGetFocusWidget(pContext) == pOutside, "Carousel must preserve focus chosen by child blur callback");
	XUI_TEST_CHECK(xuiCarouselSetCurrent(pCarousel, 0, 0) == XUI_OK &&
		xuiSetFocusWidget(pContext, pChild) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiCarouselSetChange(pCarousel, __xuiCarouselTestChanged, &tChange) == XUI_OK,
		"reset before reentrant page change");
	tBlur.pOutside = NULL;
	CAROUSEL_CASE(xuiCarouselSetCurrent(pCarousel, 1, 1) == XUI_OK && tBlur.iCalls == 2 &&
		xuiCarouselGetCurrent(pCarousel) == 2 && xuiWidgetGetVisible(xuiCarouselGetPageWidget(pCarousel, 2)) &&
		!xuiWidgetGetVisible(xuiCarouselGetPageWidget(pCarousel, 1)) &&
		tChange.iChanges == 1 && tChange.iNew == 2, "reentrant page change supersedes stale sync and notification");
	XUI_TEST_CHECK(xuiWidgetSetEventHandler(pChild, XUI_EVENT_BLUR, NULL, NULL) == XUI_OK &&
		xuiWidgetCreate(pContext, &pOutgoing) == XUI_OK && xuiWidgetSetFocusable(pOutgoing, 1) == XUI_OK &&
		xuiWidgetSetTabStop(pOutgoing, 1) == XUI_OK && xuiCarouselAddPageChild(pCarousel, 2, pOutgoing) == XUI_OK &&
		xuiSetFocusWidget(pContext, pCarousel) == XUI_OK,
		"focus child in page to be removed");
	CAROUSEL_CASE(xuiFocusNext(pContext, 1) == XUI_OK && xuiGetFocusWidget(pContext) == pOutgoing,
		"Tab enters the current page and skips the hidden page's child");
	XUI_TEST_CHECK(xuiSetFocusWidget(pContext, pOutgoing) == XUI_OK, "focus outgoing child before shrinking");
	CAROUSEL_CASE(xuiCarouselSetPageCount(pCarousel, 1) == XUI_OK &&
		xuiCarouselGetCurrent(pCarousel) == 0 && xuiGetFocusWidget(pContext) == pCarousel,
		"shrinking page count moves focus out of the hidden page");
	XUI_TEST_CHECK(xuiLayout(pContext) == XUI_OK &&
		xuiSetFocusWidget(pContext, pOutside) == XUI_OK, "single-page child fixture");
	CAROUSEL_CASE(__xuiCarouselPress(pContext, 140, 113, 1) == XUI_OK &&
		xuiGetPointerCapture(pContext) == NULL && xuiGetFocusWidget(pContext) == pChild,
		"undrawn single-page indicator must not steal the child press");
	XUI_TEST_CHECK(__xuiCarouselPress(pContext, 140, 113, 0) == XUI_OK &&
		xuiCarouselSetFocusColor(pCarousel, g_iCarouselFocusColor) == XUI_OK &&
		xuiTestSurfaceCreate(&hooks, &pTarget, 400, 200, XUI_SURFACE_USAGE_TARGET) == XUI_OK &&
		xuiSetFocusWidget(pContext, pCarousel) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK,
		"focus paint fixture");
	g_iCarouselFocusStrokes = 0;
	XUI_TEST_CHECK(xuiRender(pContext, pTarget, &tFull, 1) == XUI_OK && g_iCarouselFocusStrokes > 0,
		"focused Carousel renders a focus outline");
	pChrome = xuiWidgetGetLastChild(pCarousel);
	XUI_TEST_CHECK(pChrome != NULL && pChrome != xuiCarouselGetPageWidget(pCarousel, 0) &&
		(xuiWidgetGetDirtyFlags(pChrome) & XUI_WIDGET_DIRTY_CACHE) == 0, "warm chrome cache");
	CAROUSEL_CASE(xuiSetFocusWidget(pContext, pChild) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK &&
		(xuiWidgetGetDirtyFlags(pChrome) & XUI_WIDGET_DIRTY_CACHE) != 0,
		"moving focus to a child invalidates the cached chrome");
	CAROUSEL_CASE(xuiWidgetSetEnabled(pRoot, 0) == XUI_OK && xuiGetFocusWidget(pContext) == NULL &&
		xuiWidgetSetEnabled(pRoot, 1) == XUI_OK && xuiGetFocusWidget(pContext) == NULL &&
		xuiSetFocusWidget(pContext, pChild) == XUI_OK && xuiWidgetSetVisible(pRoot, 0) == XUI_OK &&
		xuiGetFocusWidget(pContext) == NULL, "disabled and hidden ancestors do not steal focus back");

cleanup:
	if ( pTarget != NULL ) hooks.hooks.surfaceDestroy(&hooks.hooks, pTarget);
	if ( pContext != NULL ) xuiDestroy(pContext);
	printf("carousel container: %d/%d passed\n", iCases - iFailed, iCases);
	return iFailed != 0;
}

static int __xuiCarouselNestedWheelTest(void)
{
	xui_test_recorder_t hooks;
	xui_context pContext = NULL;
	xui_widget pRoot, pOuter, pCarousel, pInner, pPage;
	xui_carousel_desc_t tCarousel = {.iSize = sizeof(tCarousel), .iPageCount = 2};
	xui_page_desc_t tPage = {.iSize = sizeof(tPage), .iPageCount = 5};
	xui_scroll_view_desc_t tScroll = {.iSize = sizeof(tScroll), .fContentWidth = 250,
		.fContentHeight = 500, .fWheelStep = 20, .iWheelAxis = XUI_WHEEL_AXIS_VERTICAL,
		.iPolicyX = XUI_SCROLLBAR_POLICY_HIDDEN, .iPolicyY = XUI_SCROLLBAR_POLICY_HIDDEN};
	const float arrInnerStart[] = {20, 400, 0};
	const float arrWheel[] = {-1, -1, 1};
	const float arrInnerEnd[] = {40, 400, 0};
	const float arrOuterEnd[] = {30, 50, 10};
	int iCases = 0, iFailed = 0;

	xuiTestRecorderInit(&hooks);
	XUI_TEST_CHECK(xuiTestCreate(&hooks.hooks, NULL, &pContext) == XUI_OK &&
		xuiInputViewport(pContext, 400, 240) == XUI_OK &&
		xuiWidgetCreate(pContext, &pRoot) == XUI_OK && xuiSetRootWidget(pContext, pRoot) == XUI_OK &&
		xuiWidgetSetRect(pRoot, (xui_rect_t){0, 0, 400, 240}) == XUI_OK &&
		xuiScrollViewCreate(pContext, &pOuter, &tScroll) == XUI_OK &&
		xuiWidgetSetRect(pOuter, (xui_rect_t){20, 20, 280, 200}) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pOuter) == XUI_OK &&
		xuiCarouselCreate(pContext, &pCarousel, &tCarousel) == XUI_OK &&
		xuiWidgetSetRect(pCarousel, (xui_rect_t){20, 50, 220, 130}) == XUI_OK &&
		xuiWidgetAddChild(xuiScrollViewGetContentWidget(pOuter), pCarousel) == XUI_OK &&
		xuiScrollViewCreate(pContext, &pInner, &tScroll) == XUI_OK &&
		xuiWidgetSetRect(pInner, (xui_rect_t){10, 10, 200, 100}) == XUI_OK &&
		xuiCarouselAddPageChild(pCarousel, 0, pInner) == XUI_OK &&
		xuiPageCreate(pContext, &pPage, &tPage) == XUI_OK &&
		xuiWidgetAddChild(xuiScrollViewGetContentWidget(pInner), pPage) == XUI_OK && xuiLayout(pContext) == XUI_OK,
		"nested wheel fixture");
	for ( int i = 0; i < 3; i++ ) {
		xui_rect_t tWorld;
		float fOuter = -1, fInner = -1;
		XUI_TEST_CHECK(xuiScrollViewSetOffset(pOuter, 0, 30) == XUI_OK &&
			xuiScrollViewSetOffset(pInner, 0, arrInnerStart[i]) == XUI_OK &&
			xuiWidgetSetRect(pPage, (xui_rect_t){10, (int)arrInnerStart[i] + 12, 180, 28}) == XUI_OK &&
			xuiLayout(pContext) == XUI_OK, "position pagination in nested viewport");
		tWorld = xuiWidgetGetWorldRect(pPage);
		XUI_TEST_CHECK(xuiHitTest(pContext, tWorld.fX + 20, tWorld.fY + 10, XUI_WIDGET_HIT_DEFAULT) == pPage,
			"wheel starts on Page inside the Carousel");
		CAROUSEL_CASE(xuiInputPointerWheel(pContext, tWorld.fX + 20, tWorld.fY + 10, 0, arrWheel[i], 0) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK &&
			xuiScrollViewGetOffset(pOuter, NULL, &fOuter) == XUI_OK &&
			xuiScrollViewGetOffset(pInner, NULL, &fInner) == XUI_OK &&
			fOuter == arrOuterEnd[i] && fInner == arrInnerEnd[i] &&
			xuiPageGetCurrent(pPage) == 1 && xuiCarouselGetCurrent(pCarousel) == 0,
			"wheel stays in inner view until its boundary, then reaches the outer view");
	}

cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	printf("nested wheel: %d/%d passed\n", iCases - iFailed, iCases);
	return iFailed != 0;
}

#undef CAROUSEL_CASE

typedef struct xui_container_drag_test_t {
	xui_context pContext;
	xui_widget pControl;
	xui_data_object pData;
	int bPage;
	int iLeaves;
} xui_container_drag_test_t;

static int __xuiContainerDragEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_container_drag_test_t* pTest = (xui_container_drag_test_t*)pUser;
	if ( pEvent->pTarget != pWidget ) return XUI_OK;
	if ( pEvent->iType == XUI_EVENT_DRAG_BEGIN ) {
		return xuiDragBegin(pTest->pContext, pWidget, pTest->pData, XUI_DRAG_EFFECT_COPY, XUI_DRAG_EFFECT_COPY);
	}
	if ( pEvent->iType == XUI_EVENT_DRAG_LEAVE ) {
		pTest->iLeaves++;
		if ( pTest->bPage ) {
			int iRet = xuiPageSetCurrent(pTest->pControl, 3, 0);
			(void)xuiPageGetItemCount(pTest->pControl);
			return iRet;
		}
		return xuiCarouselSetCurrent(pTest->pControl, 2, 0);
	}
	return XUI_OK;
}

typedef struct xui_container_recapture_test_t {
	xui_context pContext;
	xui_event_t tDown;
	int iCalls;
	int iResult;
} xui_container_recapture_test_t;

static void __xuiContainerRecapture(xui_widget pWidget, int iOld, int iNew, void* pUser)
{
	xui_container_recapture_test_t* pTest = (xui_container_recapture_test_t*)pUser;
	(void)pWidget;
	(void)iOld;
	(void)iNew;
	if ( ++pTest->iCalls == 1 ) pTest->iResult = xuiDispatchEvent(pTest->pContext, &pTest->tDown);
}

typedef struct xui_carousel_resource_test_t {
	xui_test_recorder_t tState;
	xui_surface_create_proc onCreate;
	xui_draw_circle_fill_proc onCircle;
	float fX, fY, fRadius;
	int iCreated;
} xui_carousel_resource_test_t;

static int __xuiCarouselCountSurfaceCreate(xui_test_hooks hooks, xui_surface* ppSurface, const xui_surface_desc_t* pDesc)
{
	xui_carousel_resource_test_t* pTest = (xui_carousel_resource_test_t*)hooks->pUser;
	int iRet = pTest->onCreate(hooks, ppSurface, pDesc);
	if ( iRet == XUI_OK && *ppSurface != NULL ) pTest->iCreated++;
	return iRet;
}

static int __xuiCarouselRecordCircle(xui_test_hooks hooks, xui_draw_context pDraw,
	float fX, float fY, float fRadius, uint32_t iColor)
{
	xui_carousel_resource_test_t* pTest = (xui_carousel_resource_test_t*)hooks->pUser;
	pTest->fX = fX;
	pTest->fY = fY;
	pTest->fRadius = fRadius;
	return pTest->onCircle(hooks, pDraw, fX, fY, fRadius, iColor);
}

static int __xuiCarouselResourceTest(void)
{
	enum { STEADY = 32 };
	xui_carousel_resource_test_t tTest;
	xui_context pContext = NULL;
	xui_widget pRoot, pCarousel, pPage, pChild;
	xui_surface pTarget = NULL;
	xui_font pFont = NULL;
	xui_carousel_desc_t tDesc = {.iSize = sizeof(tDesc), .iPageCount = 3, .bShowIndicators = 1};
	xui_surface_desc_t tTarget = {.iWidth = 400, .iHeight = 200, .iKind = XUI_SURFACE_KIND_TEXTURE,
		.iFormat = XUI_SURFACE_FORMAT_RGBA8, .iFlags = XUI_SURFACE_USAGE_TARGET};
	xui_rect_i_t tFull = {0, 0, 400, 200};
	int iCreated, iDestroyed, iFailed = 0;

	xuiTestRecorderInit(&tTest.tState);
	xui_test_hooks hooks = &tTest.tState.hooks;
	tTest.iCreated = 0;
	tTest.fX = tTest.fY = tTest.fRadius = 0;
	tTest.onCircle = hooks->drawCircleFill;
	hooks->drawCircleFill = __xuiCarouselRecordCircle;
	tTest.onCreate = hooks->surfaceCreate;
	hooks->surfaceCreate = __xuiCarouselCountSurfaceCreate;
	XUI_TEST_CHECK(hooks->fontLoadMemory(hooks, &pFont, "carousel", 8, 14.0f, XUI_FONT_FORMAT_TTF) == XUI_OK,
		"load borrowed carousel font");
	tDesc.pFont = pFont;
	XUI_TEST_CHECK(xuiTestCreate(hooks, NULL, &pContext) == XUI_OK &&
		xuiSetViewportSize(pContext, 400, 200) == XUI_OK &&
		xuiWidgetCreate(pContext, &pRoot) == XUI_OK && xuiSetRootWidget(pContext, pRoot) == XUI_OK &&
		xuiCarouselCreate(pContext, &pCarousel, &tDesc) == XUI_OK && xuiWidgetAddChild(pRoot, pCarousel) == XUI_OK &&
		xuiWidgetSetRect(pCarousel, (xui_rect_t){20, 20, 300, 140}) == XUI_OK &&
		xuiWidgetCreate(pContext, &pChild) == XUI_OK && xuiCarouselAddPageChild(pCarousel, 2, pChild) == XUI_OK &&
		hooks->surfaceCreate(hooks, &pTarget, &tTarget) == XUI_OK && xuiRender(pContext, pTarget, &tFull, 1) == XUI_OK,
		"warm carousel resource fixture");
	XUI_TEST_CHECK(xuiWidgetGetCacheSurface(pCarousel, 0) != NULL, "carousel cache exists");
	xui_accessible_node_t tNode = {.iSize = sizeof(tNode)};
	XUI_TEST_CHECK(xuiCarouselSetMetrics(pCarousel, 32.6f, 8.6f, 6.4f, 18.6f) == XUI_OK &&
		xuiRenderPrepare(pContext) == XUI_OK && xuiWidgetGetAccessibleNode(pCarousel, 3, &tNode) == XUI_OK,
		"fractional indicator metrics");
	xui_rect_t tDot = tNode.tBounds;
	XUI_TEST_CHECK(tDot.fW == 9 && tDot.fH == 9 && tTest.fRadius == 4.5f &&
		tTest.fX + 20 == tDot.fX + 4.5f && tTest.fY + 20 == tDot.fY + 4.5f,
		"odd dot centre matches the accessible rectangle");
	int iMid = tDot.fX - 3, iY = tDot.fY + 4;
	XUI_TEST_CHECK(xuiInputPointerMove(pContext, iMid, iY, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && xuiCarouselGetHoverIndicator(pCarousel) == 1 &&
		xuiRenderPrepare(pContext) == XUI_OK, "overlapping targets break a tie by page order");
	xui_surface pBase = xuiWidgetGetCacheSurface(pCarousel, xuiWidgetGetStateId(pCarousel));
	int iFills = xuiTestSurfaceGetRectFillCount(pBase);
	XUI_TEST_CHECK(pBase && iFills > 0 && xuiInputPointerMove(pContext, iMid + 1, iY, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && xuiCarouselGetHoverIndicator(pCarousel) == 2 &&
		xuiRenderPrepare(pContext) == XUI_OK && xuiTestSurfaceGetRectFillCount(pBase) == iFills,
		"moving to the closer dot repaints the overlay alone");
	iCreated = tTest.iCreated;
	iDestroyed = tTest.tState.iSurfaceDestroyCount;
	for ( int i = 0; i < STEADY; i++ ) {
		XUI_TEST_CHECK(xuiUpdate(pContext, 0.016f) == XUI_OK && xuiRender(pContext, pTarget, &tFull, 1) == XUI_OK,
			"steady carousel frame");
	}
	printf("Carousel %d steady renders: %d surface creates, %d destroys\n", STEADY,
		tTest.iCreated - iCreated, tTest.tState.iSurfaceDestroyCount - iDestroyed);
	XUI_TEST_CHECK(tTest.iCreated == iCreated && tTest.tState.iSurfaceDestroyCount == iDestroyed,
		"no steady surface churn");
	pPage = xuiCarouselGetPageWidget(pCarousel, 2);
	XUI_TEST_CHECK(pPage != NULL && xuiCarouselSetCurrent(pCarousel, 2, 1) == XUI_OK &&
		xuiWidgetGetEffectiveVisible(pChild) && xuiRender(pContext, pTarget, &tFull, 1) == XUI_OK &&
		xuiCarouselSetPageCount(pCarousel, 1) == XUI_OK && xuiCarouselGetPageWidget(pCarousel, 2) == NULL &&
		!xuiWidgetGetEffectiveVisible(pChild) && xuiRender(pContext, pTarget, &tFull, 1) == XUI_OK &&
		xuiCarouselSetPageCount(pCarousel, 3) == XUI_OK && xuiCarouselGetPageWidget(pCarousel, 2) == pPage &&
		xuiWidgetGetParent(pChild) == pPage && xuiCarouselSetCurrent(pCarousel, 2, 1) == XUI_OK &&
		xuiWidgetGetEffectiveVisible(pChild) && xuiRender(pContext, pTarget, &tFull, 1) == XUI_OK,
		"shrink/regrow reuses the page and owned child");
	xuiWidgetDestroy(pCarousel);
	XUI_TEST_CHECK(tTest.tState.iFontDestroyCount == 0, "carousel leaves the borrowed font alive");

cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	if ( pTarget != NULL ) hooks->surfaceDestroy(hooks, pTarget);
	if ( pFont != NULL && tTest.tState.iFontDestroyCount == 0 ) hooks->fontDestroy(hooks, pFont);
	printf("Carousel resource teardown: %d/%d surfaces created/destroyed; %d font destroys\n",
		tTest.iCreated, tTest.tState.iSurfaceDestroyCount, tTest.tState.iFontDestroyCount);
	return iFailed || tTest.iCreated != tTest.tState.iSurfaceDestroyCount || tTest.tState.iFontDestroyCount != 1;
}

enum { XUI_CAPTURE_TRANSFER, XUI_CAPTURE_DRAG_LEAVE, XUI_CAPTURE_RESTART };

static int __xuiContainerCaptureTest(int bPage, int iCase)
{
	xui_test_recorder_t hooks;
	xui_context pContext = NULL;
	xui_widget pRoot, pControl, pOther;
	xui_container_drag_test_t tDrag = {.bPage = bPage};
	xui_container_recapture_test_t tRestart = {0};
	int (*onGetCurrent)(xui_widget) = bPage ? xuiPageGetCurrent : xuiCarouselGetCurrent;
	int (*onGetChanges)(xui_widget) = bPage ? xuiPageGetChangeCount : xuiCarouselGetChangeCount;
	int (*onSetCurrent)(xui_widget, int, int) = bPage ? xuiPageSetCurrent : xuiCarouselSetCurrent;
	int iX = 522, iY = 80;
	int iFirst = bPage ? 1 : 0;
	int iFailed = 0;

	xuiTestRecorderInit(&hooks);
	XUI_TEST_CHECK(xuiTestCreate(&hooks.hooks, NULL, &pContext) == XUI_OK &&
		xuiInputViewport(pContext, 760, 200) == XUI_OK &&
		xuiWidgetCreate(pContext, &pRoot) == XUI_OK && xuiSetRootWidget(pContext, pRoot) == XUI_OK &&
		xuiWidgetCreate(pContext, &pOther) == XUI_OK && xuiWidgetAddChild(pRoot, pOther) == XUI_OK &&
		xuiWidgetSetRect(pOther, (xui_rect_t){610, 130, 130, 60}) == XUI_OK, "capture fixture");
	if ( bPage ) {
		xui_page_desc_t tDesc = {.iSize = sizeof(tDesc), .iPageCount = 5};
		XUI_TEST_CHECK(xuiPageCreate(pContext, &pControl, &tDesc) == XUI_OK, "capture fixture Page");
	} else {
		xui_carousel_desc_t tDesc = {.iSize = sizeof(tDesc), .iPageCount = 5};
		XUI_TEST_CHECK(xuiCarouselCreate(pContext, &pControl, &tDesc) == XUI_OK, "capture fixture Carousel");
	}
	XUI_TEST_CHECK(xuiWidgetSetRect(pControl, (xui_rect_t){20, 20, 540, 120}) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pControl) == XUI_OK && xuiLayout(pContext) == XUI_OK, "capture layout");
	if ( bPage ) {
		xui_page_item_info_t tInfo = {.iSize = sizeof(tInfo)};
		XUI_TEST_CHECK(xuiPageGetItemInfo(pControl, xuiPageGetItemCount(pControl) - 1, &tInfo) == XUI_OK &&
			tInfo.iType == XUI_PAGE_ITEM_NEXT, "capture fixture Next item");
		iX = 20 + tInfo.tRect.fX + tInfo.tRect.fW / 2;
		iY = 20 + tInfo.tRect.fY + tInfo.tRect.fH / 2;
	}
	if ( iCase == XUI_CAPTURE_DRAG_LEAVE ) {
		tDrag.pContext = pContext;
		tDrag.pControl = pControl;
		/* The input pump starts a drag on the hit widget, not its ancestor. */
		XUI_TEST_CHECK(bPage || xuiWidgetSetHitTestVisible(xuiCarouselGetPageWidget(pControl, 0), 0) == XUI_OK,
			"hit Carousel itself for drag setup");
		XUI_TEST_CHECK(xuiDataObjectCreateOwned(&tDrag.pData) == XUI_OK &&
			xuiWidgetSetDragEnabled(pControl, 1) == XUI_OK && xuiWidgetSetDropEnabled(pOther, 1) == XUI_OK &&
			xuiWidgetSetEventHandler(pControl, XUI_EVENT_DRAG_BEGIN, __xuiContainerDragEvent, &tDrag) == XUI_OK &&
			xuiWidgetSetEventHandler(pOther, XUI_EVENT_DRAG_LEAVE, __xuiContainerDragEvent, &tDrag) == XUI_OK,
			"capture fixture drag setup");
	}
	if ( iCase == XUI_CAPTURE_RESTART ) {
		tRestart.pContext = pContext;
		tRestart.tDown = (xui_event_t){.iSize = sizeof(tRestart.tDown), .iType = XUI_EVENT_POINTER_DOWN,
			.pTarget = pControl, .fX = iX, .fY = iY, .iButton = XUI_POINTER_BUTTON_LEFT,
			.iButtons = XUI_POINTER_BUTTON_LEFT, .iPointerId = XUI_POINTER_ID_MOUSE,
			.iPointerType = XUI_POINTER_TYPE_MOUSE};
		XUI_TEST_CHECK((bPage ? xuiPageSetChange(pControl, __xuiContainerRecapture, &tRestart) :
			xuiCarouselSetChange(pControl, __xuiContainerRecapture, &tRestart)) == XUI_OK, "install press-restart callback");
	}
	XUI_TEST_CHECK(__xuiCarouselPress(pContext, iX, iY, 1) == XUI_OK &&
		xuiGetPointerCapture(pContext) == pControl, "press Next before capture test");
	if ( iCase == XUI_CAPTURE_DRAG_LEAVE ) {
		/* Direct dispatch keeps the drag active until the control releases capture. */
		xui_event_t tUp = {.iSize = sizeof(tUp), .iType = XUI_EVENT_POINTER_UP, .pTarget = pControl,
			.fX = iX, .fY = iY, .iButton = XUI_POINTER_BUTTON_LEFT,
			.iPointerId = XUI_POINTER_ID_MOUSE, .iPointerType = XUI_POINTER_TYPE_MOUSE};
		XUI_TEST_CHECK(xuiInputPointerMove(pContext, 660, 155, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK && xuiDragIsActive(pContext), "arm drag before direct up");
		XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tUp) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK,
			"dispatch release through reentrant drag cancel");
		printf("%s drag-cancel release: leave=%d current=%d changes=%d control-capture=%d\n",
			bPage ? "Page" : "Carousel", tDrag.iLeaves, onGetCurrent(pControl), onGetChanges(pControl),
			xuiGetPointerCapture(pContext) == pControl);
		XUI_TEST_CHECK(tDrag.iLeaves == 1 && !xuiDragIsActive(pContext) &&
			onGetCurrent(pControl) == iFirst + 2 && onGetChanges(pControl) == 1 &&
			xuiGetPointerCapture(pContext) == NULL, "drag-leave selection supersedes release without reviving capture");
	} else if ( iCase == XUI_CAPTURE_RESTART ) {
		XUI_TEST_CHECK(__xuiCarouselPress(pContext, iX, iY, 0) == XUI_OK &&
			tRestart.iCalls == 1 && tRestart.iResult == XUI_OK && xuiGetPointerCapture(pContext) == pControl,
			"change callback re-acquires capture before old capture loss is delivered");
		XUI_TEST_CHECK(__xuiCarouselPress(pContext, iX, iY, 0) == XUI_OK, "release restarted press");
		printf("%s press restarted from change callback: changes=%d\n", bPage ? "Page" : "Carousel", tRestart.iCalls);
		XUI_TEST_CHECK(tRestart.iCalls == 2 && onGetCurrent(pControl) == iFirst + 2 &&
			xuiGetPointerCapture(pContext) == NULL, "old capture-loss event must not clear a fresh press");
	} else {
		XUI_TEST_CHECK(xuiInputPointerUp(pContext, iX, iY, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
			xuiSetPointerCapture(pContext, pOther) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK,
			"transfer capture before queued up is dispatched");
		printf("%s queued release after transfer: changes=%d new-capture=%d\n",
			bPage ? "Page" : "Carousel", onGetChanges(pControl), xuiGetPointerCapture(pContext) == pOther);
		if ( onGetCurrent(pControl) != iFirst || onGetChanges(pControl) != 0 ||
		     xuiGetPointerCapture(pContext) != pOther || (bPage && xuiPageGetActiveItem(pControl) >= 0) ) {
			printf("stale release must not select or disturb new capture\n");
			iFailed = 1;
		}
		XUI_TEST_CHECK(xuiReleasePointerCapture(pContext, pOther) == XUI_OK &&
			onSetCurrent(pControl, iFirst, 0) == XUI_OK && __xuiCarouselPress(pContext, iX, iY, 1) == XUI_OK &&
			xuiGetPointerCapture(pContext) == pControl && __xuiCarouselPress(pContext, iX, iY, 0) == XUI_OK &&
			onGetCurrent(pControl) == iFirst + 1, "fresh click still selects after transfer");
	}

cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	if ( tDrag.pData != NULL ) xuiDataObjectRelease(tDrag.pData);
	return iFailed;
}

int main(void)
{
	xui_test_recorder_t tProxyState;
	xui_carousel_test_state_t tState;
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pCarousel;
	xui_widget pInvalid;
	xui_widget pChild;
	xui_surface pTarget;
	xui_font pFont;
	xui_font pFontAlt;
	xui_carousel_desc_t tDesc;
	xui_carousel_desc_t tInvalidDesc;
	xui_accessible_node_t tAccessible;
	xui_style_property_t tStyle;
	xui_rect_t tWorld;
	xui_rect_i_t tFullRect;
	xui_vec2_t tMeasured;
	int bAuto;
	float fInterval;
	int iChangeBefore;
	int iCallbackBefore;
	int iEscapeBefore;
	int iCurrentBefore;
	int iFailed;
	int iRet;

	pContext = NULL;
	pRoot = NULL;
	pCarousel = NULL;
	pInvalid = NULL;
	pChild = NULL;
	pTarget = NULL;
	pFont = NULL;
	pFontAlt = NULL;
	iFailed = 0;
	memset(&tState, 0, sizeof(tState));
	xuiTestRecorderInit(&tProxyState);

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && pContext != NULL, "context create");
	iRet = xuiTestRecord(pContext, &tProxyState.hooks);
	XUI_TEST_CHECK(iRet == XUI_OK, "proxy set");
	iRet = tProxyState.hooks.fontLoadMemory(&tProxyState.hooks, &pFont, "carousel", 8, 14.0f, XUI_FONT_FORMAT_TTF);
	XUI_TEST_CHECK(iRet == XUI_OK && pFont != NULL, "font create");
	iRet = tProxyState.hooks.fontLoadMemory(&tProxyState.hooks, &pFontAlt,
		"carousel-alt", 12, 16.0f, XUI_FONT_FORMAT_TTF);
	XUI_TEST_CHECK(iRet == XUI_OK && pFontAlt != NULL, "alternate font create");
	iRet = xuiSetDefaultFont(pContext, pFont);
	XUI_TEST_CHECK(iRet == XUI_OK, "default font");
	iRet = xuiInputViewport(pContext, 520.0f, 320.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport");

	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK && pRoot != NULL, "root create");
	(void)xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 520.0f, 320.0f});
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "root set");
	iRet = xuiWidgetSetEventHandler(pRoot, XUI_EVENT_KEY_DOWN,
		__xuiCarouselRootEvent, &tState);
	XUI_TEST_CHECK(iRet == XUI_OK, "root key handler");
	pInvalid = pRoot;
	iRet = xuiCarouselCreate(NULL, &pInvalid, NULL);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL,
		"reject invalid context");

	memset(&tInvalidDesc, 0, sizeof(tInvalidDesc));
	tInvalidDesc.iSize = sizeof(tInvalidDesc);
	tInvalidDesc.iPageCount = 1;
	tInvalidDesc.fAutoInterval = NAN;
	pCarousel = pRoot;
	iRet = xuiCarouselCreate(pContext, &pCarousel, &tInvalidDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pCarousel == NULL, "reject NaN descriptor interval");
	tInvalidDesc.fAutoInterval = 0.0f;
	tInvalidDesc.fIndicatorGap = INFINITY;
	iRet = xuiCarouselCreate(pContext, &pCarousel, &tInvalidDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pCarousel == NULL, "reject infinite descriptor metric");
	tInvalidDesc.fIndicatorGap = 0.0f;
	tInvalidDesc.fIndicatorSize = XUI_LAYOUT_UNBOUNDED;
	iRet = xuiCarouselCreate(pContext, &pCarousel, &tInvalidDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pCarousel == NULL,
		"reject descriptor metric that can overflow indicator geometry");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.iPageCount = 4;
	tDesc.iCurrent = 2;
	tDesc.pFont = pFont;
	tDesc.fAutoInterval = 0.1f;
	tDesc.bShowIndicators = 1;
	iRet = xuiCarouselCreate(pContext, &pCarousel, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pCarousel != NULL, "carousel create");
	iRet = xuiWidgetMeasureContent(pCarousel,
		(xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 460.0f && tMeasured.fY == 290.0f,
		"carousel intrinsic content measure");
	iRet = xuiWidgetMeasureContent(pCarousel, (xui_vec2_t){180.0f, 120.0f}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 180.0f && tMeasured.fY == 120.0f,
		"carousel content measure respects tight constraints");
	(void)xuiWidgetSetRect(pCarousel, (xui_rect_t){20.0f, 20.0f, 460.0f, 260.0f});
	iRet = xuiCarouselSetChange(pCarousel, __xuiCarouselTestChanged, &tState);
	XUI_TEST_CHECK(iRet == XUI_OK, "change callback");
	iRet = xuiWidgetAddChild(pRoot, pCarousel);
	XUI_TEST_CHECK(iRet == XUI_OK, "add carousel");

	XUI_TEST_CHECK(xuiCarouselGetPageCount(pCarousel) == 4, "page count");
	XUI_TEST_CHECK(xuiCarouselGetCurrent(pCarousel) == 2, "initial current");
	XUI_TEST_CHECK(xuiCarouselGetLoop(pCarousel) == 0, "descriptor loop false honored");
	XUI_TEST_CHECK(xuiCarouselGetPageWidget(pCarousel, 0) != NULL, "page widget 0");
	XUI_TEST_CHECK(xuiCarouselGetPageWidget(pCarousel, 3) != NULL, "page widget 3");
	XUI_TEST_CHECK(xuiWidgetGetVisible(xuiCarouselGetPageWidget(pCarousel, 2)) != 0, "current page visible");
	XUI_TEST_CHECK(xuiWidgetGetVisible(xuiCarouselGetPageWidget(pCarousel, 0)) == 0, "inactive page hidden");
	{
		const char* arrPaintOnlyProperties[] = {
			"carousel.arrow.size",
			"carousel.indicator.size",
			"carousel.indicator.gap",
			"carousel.indicator.bottom",
			"carousel.indicator.visible",
			"carousel.arrow.hover_only"
		};
		xui_style_property_info_t tPropertyInfo;
		uint32_t iPropertyId;
		int i;

		for ( i = 0; i < (int)(sizeof(arrPaintOnlyProperties) /
			sizeof(arrPaintOnlyProperties[0])); i++ ) {
			iPropertyId = xuiStyleFindProperty(pContext, arrPaintOnlyProperties[i]);
			memset(&tPropertyInfo, 0, sizeof(tPropertyInfo));
			tPropertyInfo.iSize = sizeof(tPropertyInfo);
			iRet = xuiStyleGetPropertyInfo(pContext, iPropertyId, &tPropertyInfo);
			XUI_TEST_CHECK(iPropertyId != 0u && iRet == XUI_OK &&
				(tPropertyInfo.iDirtyFlags & XUI_WIDGET_DIRTY_LAYOUT) == 0u &&
				(tPropertyInfo.iDirtyFlags & XUI_WIDGET_DIRTY_CACHE) != 0u,
				"carousel chrome style invalidates paint without relayout");
		}
	}
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	if (!(xuiWidgetGetAccessibleNodeCount(pCarousel) == 5 &&
		xuiWidgetGetAccessibleNode(pCarousel, 0, &tAccessible) == XUI_OK &&
		tAccessible.iRole == XUI_ACCESSIBLE_ROLE_TAB_LIST &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_SELECTION_REQUIRED) != 0 &&
		strcmp(tAccessible.sValue, "Page 3 of 4") == 0)) {
		puts("carousel accessibility root");
		iFailed = 1;
	}
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	if (!(xuiWidgetGetAccessibleNode(pCarousel, 3, &tAccessible) == XUI_OK &&
		tAccessible.iRole == XUI_ACCESSIBLE_ROLE_TAB &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_SELECTED) != 0)) {
		puts("carousel accessibility current page");
		iFailed = 1;
	}

	iRet = xuiWidgetCreate(pContext, &pChild);
	XUI_TEST_CHECK(iRet == XUI_OK && pChild != NULL, "child create");
	XUI_TEST_CHECK(xuiWidgetSetFocusable(pChild, 1) == XUI_OK &&
		xuiWidgetSetTabStop(pChild, 1) == XUI_OK, "child focusable");
	iRet = xuiCarouselAddPageChild(pCarousel, 1, pChild);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiWidgetGetParent(pChild) == xuiCarouselGetPageWidget(pCarousel, 1), "add page child");
	XUI_TEST_CHECK(xuiCarouselSetCurrent(pCarousel, 1, 0) == XUI_OK, "select child page");
	XUI_TEST_CHECK(xuiSetFocusWidget(pContext, pChild) == XUI_OK, "focus page child");
	XUI_TEST_CHECK(xuiInputKeyDown(pContext, XUI_KEY_RIGHT, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && xuiCarouselGetCurrent(pCarousel) == 1,
		"page child arrow does not navigate carousel");
	XUI_TEST_CHECK(xuiSetFocusWidget(pContext, pCarousel) == XUI_OK, "focus carousel");
	XUI_TEST_CHECK(xuiInputKeyDown(pContext, XUI_KEY_END, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && xuiCarouselGetCurrent(pCarousel) == 3,
		"end selects last page");
	XUI_TEST_CHECK(xuiInputKeyDown(pContext, XUI_KEY_HOME, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && xuiCarouselGetCurrent(pCarousel) == 0,
		"home selects first page");
	iEscapeBefore = tState.iEscapes;
	XUI_TEST_CHECK(xuiInputKeyDown(pContext, XUI_KEY_ESCAPE, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		tState.iEscapes == iEscapeBefore + 1,
		"idle escape bubbles to the parent scope");
	iChangeBefore = tState.iChanges;
	XUI_TEST_CHECK(xuiWidgetPerformAccessibleAction(pCarousel, 4u,
		XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL) == XUI_OK &&
		xuiCarouselGetCurrent(pCarousel) == 2 && tState.iChanges == iChangeBefore + 1,
		"accessibility selects page");
	tState.iChanges = 0;
	tState.iOld = -1;
	tState.iNew = -1;
	pChild = NULL;

	iRet = xuiCarouselNext(pCarousel, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCarouselGetCurrent(pCarousel) == 3, "next");
	XUI_TEST_CHECK(tState.iChanges == 1 && tState.iOld == 2 && tState.iNew == 3, "next callback");
	iRet = xuiCarouselNext(pCarousel, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCarouselGetCurrent(pCarousel) == 3, "descriptor non-loop end");
	iRet = xuiCarouselSetLoop(pCarousel, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCarouselGetLoop(pCarousel) == 1, "enable loop");
	iRet = xuiCarouselNext(pCarousel, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCarouselGetCurrent(pCarousel) == 0, "loop next");
	iRet = xuiCarouselPrev(pCarousel, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCarouselGetCurrent(pCarousel) == 3, "loop prev");
	iRet = xuiCarouselSetLoop(pCarousel, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCarouselGetLoop(pCarousel) == 0, "set loop false");
	iRet = xuiCarouselNext(pCarousel, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCarouselGetCurrent(pCarousel) == 3, "next at end without loop");
	iRet = xuiCarouselSetLoop(pCarousel, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "set loop true");
	iRet = xuiCarouselSetCurrent(pCarousel, 0, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCarouselGetCurrent(pCarousel) == 0, "set current");
	iRet = xuiCarouselSetAutoPlay(pCarousel, 1, 0.1f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set autoplay");
	iRet = xuiCarouselGetAutoPlay(pCarousel, &bAuto, &fInterval);
	XUI_TEST_CHECK(iRet == XUI_OK && bAuto && fInterval >= 0.09f, "get autoplay");
	xuiTestRecorderEnableFrameClock(&tProxyState, 0.0);
	int iRequests = tProxyState.iFrameRequestCount;
	XUI_TEST_CHECK(xuiUpdate(pContext, 0.04f) == XUI_OK && xuiCarouselGetCurrent(pCarousel) == 0 &&
		tProxyState.iFrameRequestCount == ++iRequests && fabsf(tProxyState.fLastFrameDelay - 0.06f) < 0.0001f,
		"on-demand autoplay requests only the remaining interval");
	XUI_TEST_CHECK(xuiUpdate(pContext, 0.07f) == XUI_OK && xuiCarouselGetCurrent(pCarousel) == 1 &&
		tProxyState.iFrameRequestCount == ++iRequests && fabsf(tProxyState.fLastFrameDelay - 0.1f) < 0.0001f,
		"auto advance requests the next page");
	XUI_TEST_CHECK(xuiCarouselSetLoop(pCarousel, 0) == XUI_OK &&
		xuiCarouselSetCurrent(pCarousel, 2, 0) == XUI_OK && xuiUpdate(pContext, 0.1f) == XUI_OK &&
		xuiCarouselGetCurrent(pCarousel) == 3 && xuiUpdate(pContext, 0.01f) == XUI_OK &&
		tProxyState.iFrameRequestCount == iRequests, "a non-looping last page needs no wakeup");
	XUI_TEST_CHECK(xuiCarouselSetLoop(pCarousel, 1) == XUI_OK, "resume loop");
	tState.bStopOnChange = 1;
	XUI_TEST_CHECK(xuiUpdate(pContext, 0.1f) == XUI_OK && xuiCarouselGetCurrent(pCarousel) == 0 &&
		tProxyState.iFrameRequestCount == iRequests, "callback can pause before the next wakeup");
	tState.bStopOnChange = 0;
	XUI_TEST_CHECK(xuiCarouselSetAutoPlay(pCarousel, 0, 0.0f) == XUI_OK &&
		xuiCarouselSetCurrent(pCarousel, 0, 0) == XUI_OK,
		"prepare style autoplay default interval");
	tStyle = __xuiCarouselStyleProp("carousel.auto.enabled",
		__xuiCarouselStyleBool(1));
	XUI_TEST_CHECK(xuiWidgetSetInlineStyle(pCarousel, &tStyle, 1) == XUI_OK,
		"enable autoplay through style");
	XUI_TEST_CHECK(xuiUpdate(pContext, 2.9f) == XUI_OK &&
		xuiCarouselGetCurrent(pCarousel) == 0,
		"style autoplay waits for its default interval");
	XUI_TEST_CHECK(tProxyState.iFrameRequestCount == ++iRequests &&
		fabsf(tProxyState.fLastFrameDelay - 0.1f) < 0.0001f, "style autoplay schedules its remainder");
	XUI_TEST_CHECK(xuiUpdate(pContext, 0.2f) == XUI_OK &&
		xuiCarouselGetCurrent(pCarousel) == 1,
		"style autoplay uses the API default interval");
	XUI_TEST_CHECK(xuiWidgetSetInlineStyle(pCarousel, NULL, 0) == XUI_OK,
		"clear autoplay style");
	iRet = xuiCarouselSetMetrics(pCarousel, 34.0f, 8.0f, 6.0f, 18.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set metrics");
	XUI_TEST_CHECK(xuiCarouselSetMetrics(pCarousel, NAN, 8.0f, 6.0f, 18.0f) == XUI_ERROR_INVALID_ARGUMENT, "reject NaN metrics");
	XUI_TEST_CHECK(xuiCarouselSetMetrics(pCarousel, 34.0f,
		XUI_LAYOUT_UNBOUNDED, 6.0f, 18.0f) == XUI_ERROR_INVALID_ARGUMENT,
		"reject metrics that can overflow indicator geometry");
	XUI_TEST_CHECK(xuiCarouselSetAutoPlay(pCarousel, 1, INFINITY) == XUI_ERROR_INVALID_ARGUMENT, "reject infinite autoplay interval");
	XUI_TEST_CHECK(xuiCarouselSetPageCount(pCarousel, 0) == XUI_ERROR_INVALID_ARGUMENT, "reject zero page count");
	XUI_TEST_CHECK(xuiCarouselSetPageCount(pCarousel, XUI_CAROUSEL_MAX_PAGES + 1) == XUI_ERROR_INVALID_ARGUMENT, "reject excessive page count");
	iRet = xuiCarouselSetColors(pCarousel,
		XUI_COLOR_RGBA(255, 82, 36, 255),
		XUI_COLOR_RGBA(20, 20, 20, 120),
		XUI_COLOR_RGBA(20, 20, 20, 180),
		XUI_COLOR_RGBA(255, 255, 255, 255),
		XUI_COLOR_RGBA(255, 255, 255, 140),
		XUI_COLOR_RGBA(255, 255, 255, 255),
		XUI_COLOR_RGBA(255, 255, 255, 210));
	XUI_TEST_CHECK(iRet == XUI_OK, "set colors");
	XUI_TEST_CHECK(xuiCarouselGetChangeCount(pCarousel) >= 3, "change count");

	iRet = xuiTestSurfaceCreate(&tProxyState, &pTarget, 520, 320, XUI_SURFACE_USAGE_TARGET);
	XUI_TEST_CHECK(iRet == XUI_OK && pTarget != NULL, "target create");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout");
	tFullRect = (xui_rect_i_t){0, 0, 520, 320};
	iRet = xuiRender(pContext, pTarget, &tFullRect, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "render");
	XUI_TEST_CHECK(xuiWidgetGetCacheSurface(pCarousel, 0) != NULL, "carousel cache");
	xuiWidgetClearDirty(pCarousel, XUI_WIDGET_DIRTY_ALL);
	XUI_TEST_CHECK(xuiCarouselSetIndicatorsVisible(pCarousel, 0) == XUI_OK &&
		(xuiWidgetGetDirtyFlags(pCarousel) & XUI_WIDGET_DIRTY_LAYOUT) == 0u &&
		(xuiWidgetGetDirtyFlags(pCarousel) & XUI_WIDGET_DIRTY_CACHE) != 0u,
		"indicator visibility invalidates paint without relayout");
	XUI_TEST_CHECK(xuiCarouselSetIndicatorsVisible(pCarousel, 1) == XUI_OK,
		"restore indicator visibility");
	xuiWidgetClearDirty(pCarousel, XUI_WIDGET_DIRTY_ALL);
	XUI_TEST_CHECK(xuiCarouselSetArrowsOnHover(pCarousel, 1) == XUI_OK &&
		(xuiWidgetGetDirtyFlags(pCarousel) & XUI_WIDGET_DIRTY_LAYOUT) == 0u &&
		(xuiWidgetGetDirtyFlags(pCarousel) & XUI_WIDGET_DIRTY_CACHE) != 0u,
		"arrow visibility mode invalidates paint without relayout");
	XUI_TEST_CHECK(xuiCarouselSetArrowsOnHover(pCarousel, 0) == XUI_OK,
		"restore arrow visibility mode");
	xuiWidgetClearDirty(pCarousel, XUI_WIDGET_DIRTY_ALL);
	XUI_TEST_CHECK(xuiCarouselSetMetrics(pCarousel, 35.0f, 9.0f, 7.0f, 19.0f) == XUI_OK &&
		(xuiWidgetGetDirtyFlags(pCarousel) & XUI_WIDGET_DIRTY_LAYOUT) == 0u &&
		(xuiWidgetGetDirtyFlags(pCarousel) & XUI_WIDGET_DIRTY_CACHE) != 0u,
		"chrome metrics invalidate paint without relayout");
	XUI_TEST_CHECK(xuiCarouselSetMetrics(pCarousel, 34.0f, 8.0f, 6.0f, 18.0f) == XUI_OK,
		"restore chrome metrics");
	xuiWidgetClearDirty(pCarousel, XUI_WIDGET_DIRTY_ALL);
	XUI_TEST_CHECK(xuiCarouselSetFont(pCarousel, pFontAlt) == XUI_OK &&
		xuiCarouselGetFont(pCarousel) == pFontAlt &&
		(xuiWidgetGetDirtyFlags(pCarousel) & XUI_WIDGET_DIRTY_LAYOUT) == 0u &&
		(xuiWidgetGetDirtyFlags(pCarousel) & XUI_WIDGET_DIRTY_CACHE) != 0u,
		"compatibility font invalidates paint without relayout");
	XUI_TEST_CHECK(xuiCarouselSetFont(pCarousel, pFont) == XUI_OK,
		"restore compatibility font");

	iRet = xuiCarouselSetCurrent(pCarousel, 0, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "reset before autoplay state tests");
	iRet = xuiCarouselSetAutoPlay(pCarousel, 1, 0.1f);
	XUI_TEST_CHECK(iRet == XUI_OK, "enable autoplay state tests");
	iRequests = tProxyState.iFrameRequestCount;
	tWorld = xuiWidgetGetWorldRect(pCarousel);
	XUI_TEST_CHECK(xuiInputPointerMove(pContext,
		tWorld.fX + tWorld.fW * 0.5f, tWorld.fY + tWorld.fH * 0.5f, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiUpdate(pContext, 0.11f) == XUI_OK && xuiCarouselGetCurrent(pCarousel) == 0,
		"hover pauses autoplay");
	XUI_TEST_CHECK(tProxyState.iFrameRequestCount == iRequests, "hover suspends autoplay wakeups");
	XUI_TEST_CHECK(xuiInputPointerMove(pContext, 2, 2, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiUpdate(pContext, 0.05f) == XUI_OK && xuiCarouselGetCurrent(pCarousel) == 0 &&
		xuiUpdate(pContext, 0.06f) == XUI_OK && xuiCarouselGetCurrent(pCarousel) == 1,
		"autoplay restarts a full interval after hover");
	XUI_TEST_CHECK(xuiCarouselSetCurrent(pCarousel, 0, 0) == XUI_OK &&
		xuiUpdate(pContext, 0.09f) == XUI_OK &&
		xuiCarouselSetPageCount(pCarousel, 3) == XUI_OK &&
		xuiUpdate(pContext, 0.02f) == XUI_OK && xuiCarouselGetCurrent(pCarousel) == 0,
		"page-count changes reset autoplay timing");
	XUI_TEST_CHECK(xuiCarouselSetPageCount(pCarousel, 4) == XUI_OK,
		"restore page count after autoplay timing test");
	XUI_TEST_CHECK(xuiWidgetSetEnabled(pCarousel, 0) == XUI_OK, "disable carousel");
	XUI_TEST_CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK, "dispatch disabled carousel");
	iRequests = tProxyState.iFrameRequestCount;
	XUI_TEST_CHECK(xuiUpdate(pContext, 0.11f) == XUI_OK && xuiCarouselGetCurrent(pCarousel) == 0 &&
		tProxyState.iFrameRequestCount == iRequests, "disabled carousel pauses autoplay");
	XUI_TEST_CHECK(xuiWidgetSetEnabled(pCarousel, 1) == XUI_OK, "enable carousel");
	XUI_TEST_CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK, "dispatch enabled carousel");
	XUI_TEST_CHECK(xuiUpdate(pContext, 0.05f) == XUI_OK && xuiCarouselGetCurrent(pCarousel) == 0, "enabled carousel restarts autoplay interval");
	XUI_TEST_CHECK(xuiUpdate(pContext, 0.06f) == XUI_OK && xuiCarouselGetCurrent(pCarousel) == 1, "enabled carousel advances after interval");
	iRet = xuiCarouselSetCurrent(pCarousel, 0, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "reset before hidden autoplay test");
	XUI_TEST_CHECK(xuiWidgetSetVisible(pCarousel, 0) == XUI_OK, "hide carousel");
	XUI_TEST_CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK, "dispatch hidden carousel");
	iRequests = tProxyState.iFrameRequestCount;
	XUI_TEST_CHECK(xuiUpdate(pContext, 0.11f) == XUI_OK && xuiCarouselGetCurrent(pCarousel) == 0 &&
		tProxyState.iFrameRequestCount == iRequests, "hidden carousel pauses autoplay");
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pCarousel, 0, &tAccessible) == XUI_OK &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) != 0,
		"hidden carousel accessibility root is offscreen");
	iCurrentBefore = xuiCarouselGetCurrent(pCarousel);
	XUI_TEST_CHECK(xuiWidgetPerformAccessibleAction(pCarousel, tAccessible.iId,
		XUI_ACCESSIBLE_ACTION_INCREMENT, NULL) == XUI_ERROR_INVALID_ARGUMENT &&
		xuiCarouselGetCurrent(pCarousel) == iCurrentBefore,
		"hidden carousel rejects accessibility navigation");
	XUI_TEST_CHECK(xuiWidgetSetVisible(pCarousel, 1) == XUI_OK, "show carousel");
	XUI_TEST_CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK, "dispatch shown carousel");

	XUI_TEST_CHECK(xuiCarouselSetAutoPlay(pCarousel, 0, 0.0f) == XUI_OK, "disable autoplay for pointer tests");
	XUI_TEST_CHECK(xuiCarouselSetArrowsOnHover(pCarousel, 0) == XUI_OK, "show arrows for pointer tests");
	XUI_TEST_CHECK(xuiLayout(pContext) == XUI_OK, "layout pointer tests");
	XUI_TEST_CHECK(xuiRender(pContext, pTarget, &tFullRect, 1) == XUI_OK, "render pointer tests");
	tWorld = xuiWidgetGetWorldRect(pCarousel);
	XUI_TEST_CHECK(xuiCarouselSetLoop(pCarousel, 0) == XUI_OK &&
		xuiCarouselSetCurrent(pCarousel, 0, 0) == XUI_OK, "prepare unavailable previous arrow");
	XUI_TEST_CHECK(xuiRender(pContext, pTarget, &tFullRect, 1) == XUI_OK,
		"render unavailable previous arrow");
	XUI_TEST_CHECK(xuiInputPointerDown(pContext, tWorld.fX + 35, tWorld.fY + tWorld.fH / 2,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == NULL,
		"unavailable previous arrow is not interactive");
	XUI_TEST_CHECK(xuiInputPointerUp(pContext, tWorld.fX + 35, tWorld.fY + tWorld.fH / 2,
		XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK,
		"release unavailable previous arrow");
	XUI_TEST_CHECK(xuiCarouselSetLoop(pCarousel, 1) == XUI_OK, "restore loop for pointer tests");
	iChangeBefore = tState.iChanges;
	iRet = xuiInputPointerDownEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + 35), (int)(tWorld.fY + tWorld.fH / 2),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH) == pCarousel,
		"first touch owns carousel arrow press");
	iRet = xuiInputPointerDownEx(pContext, 502u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + 35), (int)(tWorld.fY + tWorld.fH / 2),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerMoveEx(pContext, 502u,
		XUI_POINTER_TYPE_TOUCH, (int)(tWorld.fX + 36),
		(int)(tWorld.fY + tWorld.fH / 2), 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUpEx(pContext, 502u,
		XUI_POINTER_TYPE_TOUCH, (int)(tWorld.fX + 35),
		(int)(tWorld.fY + tWorld.fH / 2), XUI_POINTER_BUTTON_LEFT, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCarouselGetCurrent(pCarousel) == 0 &&
		tState.iChanges == iChangeBefore &&
		xuiGetPointerCaptureEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH) == pCarousel,
		"unrelated touch move and release preserve carousel press");
	iRet = xuiInputPointerMoveEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + 36), (int)(tWorld.fY + tWorld.fH / 2), 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH) == pCarousel,
		"touch move without mouse buttons preserves carousel capture");
	iRet = xuiInputPointerUpEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + 35), (int)(tWorld.fY + tWorld.fH / 2),
		XUI_POINTER_BUTTON_LEFT, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCarouselGetCurrent(pCarousel) == 3 &&
		tState.iChanges == iChangeBefore + 1 &&
		xuiGetPointerCaptureEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"owning touch activates carousel arrow once");
	iRet = xuiInputPointerDown(pContext, tWorld.fX + 35, tWorld.fY + tWorld.fH / 2,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "metric mutation pointer down");
	XUI_TEST_CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == pCarousel, "metric mutation capture");
	XUI_TEST_CHECK(xuiCarouselSetMetrics(pCarousel, 35.0f, 8.0f, 6.0f, 18.0f) == XUI_OK, "mutate metrics while pressed");
	XUI_TEST_CHECK(xuiGetPointerCapture(pContext) == NULL, "metric mutation cancels capture");

	iRet = xuiInputPointerDown(pContext, tWorld.fX + 35, tWorld.fY + tWorld.fH / 2,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "lost button pointer down");
	XUI_TEST_CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == pCarousel, "lost button capture");
	XUI_TEST_CHECK(xuiInputPointerMove(pContext, tWorld.fX + 36, tWorld.fY + tWorld.fH / 2, 0) == XUI_OK, "lost button pointer move");
	XUI_TEST_CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == NULL, "lost button cancels capture");

	XUI_TEST_CHECK(xuiInputPointerDown(pContext, tWorld.fX + 35, tWorld.fY + tWorld.fH / 2,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK, "disable pointer down");
	XUI_TEST_CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == pCarousel, "disable pointer capture");
	XUI_TEST_CHECK(xuiWidgetSetEnabled(pCarousel, 0) == XUI_OK, "disable pressed carousel");
	XUI_TEST_CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == NULL, "disable cancels pointer capture");
	XUI_TEST_CHECK(xuiWidgetSetEnabled(pCarousel, 1) == XUI_OK, "reenable pressed carousel");
	XUI_TEST_CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK, "dispatch reenabled pressed carousel");

	XUI_TEST_CHECK(xuiInputPointerDown(pContext, tWorld.fX + 35, tWorld.fY + tWorld.fH / 2,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK, "hide pointer down");
	XUI_TEST_CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == pCarousel, "hide pointer capture");
	XUI_TEST_CHECK(xuiWidgetSetVisible(pCarousel, 0) == XUI_OK, "hide pressed carousel");
	XUI_TEST_CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == NULL, "hide cancels pointer capture");
	XUI_TEST_CHECK(xuiWidgetSetVisible(pCarousel, 1) == XUI_OK, "restore pressed carousel");
	XUI_TEST_CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK, "dispatch restored pressed carousel");
	XUI_TEST_CHECK(xuiCarouselSetCurrent(pCarousel, 3, 0) == XUI_OK, "select last before shrink");
	iChangeBefore = xuiCarouselGetChangeCount(pCarousel);
	iCallbackBefore = tState.iChanges;
	XUI_TEST_CHECK(xuiCarouselSetPageCount(pCarousel, 2) == XUI_OK &&
		xuiCarouselGetCurrent(pCarousel) == 1 &&
		xuiCarouselGetChangeCount(pCarousel) == iChangeBefore + 1 &&
		tState.iChanges == iCallbackBefore && xuiWidgetGetAccessibleNodeCount(pCarousel) == 3,
		"page shrink clamps selection without user callback");
	XUI_TEST_CHECK(xuiCarouselSetPageCount(pCarousel, 4) == XUI_OK &&
		xuiCarouselSetCurrent(pCarousel, 0, 0) == XUI_OK,
		"restore pages after shrink");
	XUI_TEST_CHECK(xuiLayout(pContext) == XUI_OK, "layout reentrant callback test");
	XUI_TEST_CHECK(xuiRender(pContext, pTarget, &tFullRect, 1) == XUI_OK, "render reentrant callback test");
	tWorld = xuiWidgetGetWorldRect(pCarousel);
	iChangeBefore = tState.iChanges;
	tState.bDestroyOnChange = 1;
	XUI_TEST_CHECK(xuiInputPointerDown(pContext, tWorld.fX + tWorld.fW - 36, tWorld.fY + tWorld.fH / 2,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK, "reentrant callback pointer down");
	XUI_TEST_CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK && xuiGetPointerCapture(pContext) == pCarousel, "reentrant callback capture");
	XUI_TEST_CHECK(xuiInputPointerUp(pContext, tWorld.fX + tWorld.fW - 36, tWorld.fY + tWorld.fH / 2,
		XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK, "reentrant callback pointer up");
	XUI_TEST_CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK, "dispatch reentrant callback");
	XUI_TEST_CHECK(tState.iChanges == iChangeBefore + 1 && xuiGetPointerCapture(pContext) == NULL, "destroying callback completes safely");

cleanup:
	if ( pTarget != NULL ) {
		tProxyState.hooks.surfaceDestroy(&tProxyState.hooks, pTarget);
	}
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	if ( pFont != NULL ) {
		tProxyState.hooks.fontDestroy(&tProxyState.hooks, pFont);
	}
	if ( pFontAlt != NULL ) {
		tProxyState.hooks.fontDestroy(&tProxyState.hooks, pFontAlt);
	}
	iFailed |= __xuiCarouselContainerTest();
	iFailed |= __xuiCarouselNestedWheelTest();
	iFailed |= __xuiCarouselResourceTest();
	for ( int bPage = 0; bPage <= 1; bPage++ ) {
		for ( int iCase = XUI_CAPTURE_TRANSFER; iCase <= XUI_CAPTURE_RESTART; iCase++ ) {
			iFailed |= __xuiContainerCaptureTest(bPage, iCase);
		}
	}
	if ( iFailed ) {
		return 1;
	}
	printf("xui_carousel_test passed\n");
	return 0;
}
