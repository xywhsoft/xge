#include "xui.h"
#include "xui_test_recorder.h"

#ifdef _WIN32
#include "xge.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_virtual_joystick_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

#define XUI_TEST_EXPECT(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_virtual_joystick_test failed: %s\n", (msg)); \
			iFailed = 1; \
		} \
	} while ( 0 )

static int __xuiVirtualJoystickNear(float fA, float fB)
{
	float fD;

	fD = fA - fB;
	if ( fD < 0.0f ) fD = -fD;
	return fD < 0.03f;
}

static void __xuiVirtualJoystickChanged(xui_widget pWidget, const xui_virtual_joystick_state_t* pState, void* pUser)
{
	int* pCount;

	(void)pWidget;
	(void)pState;
	pCount = (int*)pUser;
	if ( pCount != NULL ) {
		(*pCount)++;
	}
}

static void __xuiVirtualJoystickDestroyOnChange(
	xui_widget pWidget,
	const xui_virtual_joystick_state_t* pState,
	void* pUser)
{
	int* pCount = (int*)pUser;

	(void)pState;
	if ( pCount != NULL ) (*pCount)++;
	xuiWidgetDestroy(pWidget);
}

static int __xuiVirtualJoystickRootKey(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	int* pCount = (int*)pUser;

	(void)pWidget;
	if ( pEvent != NULL && pEvent->iType == XUI_EVENT_KEY_DOWN && pEvent->iKey == XUI_KEY_ESCAPE &&
	     pCount != NULL ) (*pCount)++;
	return XUI_OK;
}

static xui_widget_cache_render_proc g_xuiVirtualJoystickOriginalRender;
static void* g_xuiVirtualJoystickOriginalRenderUser;
static int g_xuiVirtualJoystickRenderCount;

static int __xuiVirtualJoystickCountRender(
	xui_widget pWidget,
	xui_draw_context pDraw,
	uint32_t iState,
	void* pUser)
{
	(void)pUser;
	g_xuiVirtualJoystickRenderCount++;
	return g_xuiVirtualJoystickOriginalRender(
		pWidget, pDraw, iState, g_xuiVirtualJoystickOriginalRenderUser);
}

static float g_xuiParentValue;
static int __xuiVirtualJoystickParentRender(xui_widget pWidget, xui_draw_context pDraw,
	uint32_t iState, void* pUser)
{
	(void)pWidget;
	(void)pDraw;
	(void)iState;
	g_xuiParentValue = xuiVirtualJoystickGetX((xui_widget)pUser);
	return XUI_OK;
}

static int __xuiVirtualJoystickRender(xui_context pContext, xui_surface pTarget)
{
	xui_rect_i_t tFullRect;

	tFullRect = (xui_rect_i_t){0, 0, 260, 240};
	return xuiRender(pContext, pTarget, &tFullRect, 1);
}

static int __xuiVirtualJoystickSameRect(xui_rect_t a, xui_rect_t b)
{
	return a.fX == b.fX && a.fY == b.fY && a.fW == b.fW && a.fH == b.fH;
}

static int __xuiVirtualJoystickTestPixelNeutral(xui_context pContext,
	xui_widget pJoystick, xui_surface pTarget)
{
	xui_virtual_joystick_state_t tState;
	xui_rect_t tBase, tKnob, tWorld, tPaint;
	int iFailed = 0;
	int iCenterX, iCenterY, iLeftX, iRightX;
	const uint64_t iTouch = 69;

	XUI_TEST_CHECK(xuiWidgetSetRect(pJoystick, (xui_rect_t){30, 25, 70, 61}) == XUI_OK &&
		xuiWidgetSetPadding(pJoystick, (xui_thickness_t){5, 7, 3, 5}) == XUI_OK,
		"set an odd fitted base with asymmetric padding");
	for ( int i = 0; i < 2; i++ ) {
		XUI_TEST_CHECK(xuiVirtualJoystickSetMetrics(pJoystick, 70.0f, 46.0f + 2.0f * i, 0.0f) == XUI_OK &&
			__xuiVirtualJoystickRender(pContext, pTarget) == XUI_OK, "render odd fitted base");
		tWorld = xuiWidgetGetWorldRect(pJoystick);
		tBase = xuiVirtualJoystickGetBaseRect(pJoystick);
		tKnob = xuiVirtualJoystickGetKnobRect(pJoystick);
		XUI_TEST_CHECK(tBase.fW == 49 && tBase.fH == 49 && tKnob.fW == 16 + i,
			"exercise both knob parities against an odd fitted base");
		iCenterX = tWorld.fX + tKnob.fX + tKnob.fW / 2;
		iCenterY = tWorld.fY + tKnob.fY + tKnob.fH / 2;
		iLeftX = tWorld.fX + tBase.fX + tKnob.fW / 2;
		iRightX = iLeftX + tBase.fW - tKnob.fW;

		XUI_TEST_CHECK(xuiInputPointerDownEx(pContext, iTouch, XUI_POINTER_TYPE_TOUCH,
			iCenterX, iCenterY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK &&
			xuiGetPointerCaptureEx(pContext, iTouch, XUI_POINTER_TYPE_TOUCH) == pJoystick &&
			xuiVirtualJoystickGetState(pJoystick, &tState) == XUI_OK && tState.bActive &&
			tState.iSource == XUI_VIRTUAL_JOYSTICK_SOURCE_POINTER, "capture at the painted knob center");
		XUI_TEST_EXPECT(tState.fX == 0.0f && tState.fY == 0.0f && tState.fMagnitude == 0.0f,
			"painted knob center is neutral with zero deadzone");

		for ( int iSide = -1; iSide <= 1; iSide += 2 ) {
			XUI_TEST_CHECK(xuiInputPointerMoveEx(pContext, iTouch, XUI_POINTER_TYPE_TOUCH,
				iSide < 0 ? iLeftX : iRightX, iCenterY, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
				xuiDispatchPendingEvents(pContext) == XUI_OK &&
				xuiVirtualJoystickGetState(pJoystick, &tState) == XUI_OK &&
				__xuiVirtualJoystickRender(pContext, pTarget) == XUI_OK, "move to the painted rim");
			tPaint = xuiVirtualJoystickGetKnobRect(pJoystick);
			XUI_TEST_EXPECT(tState.fX == (float)iSide && tState.fY == 0.0f && tState.fMagnitude == 1.0f &&
				tPaint.fX == (iSide < 0 ? tBase.fX : tBase.fX + tBase.fW - tKnob.fW) &&
				tPaint.fY == tKnob.fY, "each rim produces full horizontal output without vertical drift");
		}

		XUI_TEST_CHECK(xuiInputPointerMoveEx(pContext, iTouch, XUI_POINTER_TYPE_TOUCH,
			iCenterX, iCenterY, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK &&
			xuiVirtualJoystickGetState(pJoystick, &tState) == XUI_OK, "return to neutral while captured");
		XUI_TEST_EXPECT(tState.bActive && tState.fX == 0.0f && tState.fY == 0.0f && tState.fMagnitude == 0.0f,
			"return to the painted center zeros the captured stick");
		XUI_TEST_CHECK(xuiInputPointerUpEx(pContext, iTouch, XUI_POINTER_TYPE_TOUCH,
			iCenterX, iCenterY, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK &&
			xuiGetPointerCaptureEx(pContext, iTouch, XUI_POINTER_TYPE_TOUCH) == NULL &&
			xuiVirtualJoystickGetState(pJoystick, &tState) == XUI_OK && !tState.bActive &&
			tState.iSource == XUI_VIRTUAL_JOYSTICK_SOURCE_NONE && tState.fMagnitude == 0.0f &&
			__xuiVirtualJoystickRender(pContext, pTarget) == XUI_OK &&
			__xuiVirtualJoystickSameRect(tKnob, xuiVirtualJoystickGetKnobRect(pJoystick)),
			"touch release clears capture and restores the neutral paint");
	}
cleanup:
	return iFailed;
}

static int __xuiVirtualJoystickTestWarmSurfacePadding(xui_context pContext,
	xui_widget pJoystick, xui_surface pTarget)
{
	xui_rect_t tOuter, tContent, tExpected, tPaint;
	xui_surface pCache;
	uint32_t iState;
	int iFailed = 0;

	XUI_TEST_CHECK(__xuiVirtualJoystickRender(pContext, pTarget) == XUI_OK,
		"warm active custom surface with initial padding");
	iState = xuiWidgetGetStateId(pJoystick);
	pCache = xuiWidgetGetCacheSurface(pJoystick, iState);
	tOuter = xuiWidgetGetWorldRect(pJoystick);
	tContent = xuiWidgetGetContentRect(pJoystick);
	tExpected = xuiVirtualJoystickGetKnobRect(pJoystick);
	XUI_TEST_CHECK(pCache != NULL && tExpected.fW > 0 && tExpected.fH > 0 &&
		__xuiVirtualJoystickSameRect(tExpected, xuiTestSurfaceGetLastDst(pCache)),
		"warm cache contains custom knob paint");
	g_xuiVirtualJoystickRenderCount = 0;
	XUI_TEST_CHECK(__xuiVirtualJoystickRender(pContext, pTarget) == XUI_OK &&
		g_xuiVirtualJoystickRenderCount == 0, "custom surface cache is clean before padding changes");

	tContent.fX += 12;
	tContent.fY += 4;
	tExpected.fX += 12;
	tExpected.fY += 4;
	XUI_TEST_CHECK(xuiWidgetSetPadding(pJoystick, (xui_thickness_t){16, 10, 4, 6}) == XUI_OK &&
		__xuiVirtualJoystickRender(pContext, pTarget) == XUI_OK &&
		__xuiVirtualJoystickSameRect(tOuter, xuiWidgetGetWorldRect(pJoystick)) &&
		__xuiVirtualJoystickSameRect(tContent, xuiWidgetGetContentRect(pJoystick)) &&
		xuiWidgetGetStateId(pJoystick) == iState, "padding only moves the custom joystick content origin");
	pCache = xuiWidgetGetCacheSurface(pJoystick, iState);
	XUI_TEST_CHECK(pCache != NULL, "translated joystick cache exists");
	tPaint = xuiTestSurfaceGetLastDst(pCache);
	if ( !__xuiVirtualJoystickSameRect(tPaint, tExpected) ) {
		printf("custom joystick hot padding: cached knob at (%d,%d), expected (%d,%d)\n",
			tPaint.fX, tPaint.fY, tExpected.fX, tExpected.fY);
		iFailed = 1;
	}
	g_xuiVirtualJoystickRenderCount = 0;
	XUI_TEST_CHECK(__xuiVirtualJoystickRender(pContext, pTarget) == XUI_OK &&
		g_xuiVirtualJoystickRenderCount == 0 && xuiWidgetGetCacheSurface(pJoystick, iState) == pCache,
		"static custom joystick reuses the translated cache");

	XUI_TEST_CHECK(xuiWidgetSetPadding(pJoystick, (xui_thickness_t){166, 10, 4, 6}) == XUI_OK &&
		__xuiVirtualJoystickRender(pContext, pTarget) == XUI_OK &&
		xuiWidgetGetContentRect(pJoystick).fW == 0 &&
		__xuiVirtualJoystickSameRect(tOuter, xuiWidgetGetWorldRect(pJoystick)),
		"padding empties joystick content without resizing its outer rect");
	pCache = xuiWidgetGetCacheSurface(pJoystick, iState);
	XUI_TEST_CHECK(pCache != NULL && xuiTestSurfaceGetLastColor(pCache) == 0 &&
		xuiVirtualJoystickGetBaseRect(pJoystick).fW == 0 && xuiVirtualJoystickGetKnobRect(pJoystick).fW == 0,
		"empty joystick clears its cache and published paint bounds");

cleanup:
	return !iFailed;
}

static int __xuiVirtualJoystickTestPointer(xui_context pContext, void* pWindow,
	int iEvent, uint64_t iPointerId, int iPointerType, int iX, int iY)
{
	const int iLeft = XUI_POINTER_BUTTON_LEFT;
#ifdef _WIN32
	if ( pWindow != NULL ) {
		UINT iMessage = iEvent == XUI_EVENT_POINTER_DOWN ? WM_LBUTTONDOWN :
			iEvent == XUI_EVENT_POINTER_MOVE ? WM_MOUSEMOVE : WM_LBUTTONUP;
		SendMessageW((HWND)pWindow, iMessage, iMessage == WM_LBUTTONUP ? 0 : MK_LBUTTON,
			MAKELPARAM(iX, iY));
		return xuiPumpInputRect(pContext, (xui_rect_t){0, 0, 320, 240});
	}
#else
	(void)pWindow;
#endif
	if ( iEvent == XUI_EVENT_POINTER_DOWN ) {
		return xuiInputPointerDownEx(pContext, iPointerId, iPointerType, iX, iY, iLeft, iLeft);
	}
	if ( iEvent == XUI_EVENT_POINTER_MOVE ) {
		return xuiInputPointerMoveEx(pContext, iPointerId, iPointerType, iX, iY, iLeft);
	}
	return xuiInputPointerUpEx(pContext, iPointerId, iPointerType, iX, iY, iLeft, 0);
}

static int __xuiVirtualJoystickWithoutFocus(int iPointerType, uint64_t iPointerId, void* pWindow)
{
	xui_context pContext = NULL;
	xui_widget pRoot, pJoystick;
	xui_accessible_node_t tNode = {.iSize = sizeof(tNode)};
	xui_virtual_joystick_state_t tState = {0};
	int iFailed = 0;

	XUI_TEST_CHECK(xuiCreate(&pContext) == XUI_OK &&
		xuiInputViewport(pContext, 320, 240) == XUI_OK &&
		xuiWidgetCreate(pContext, &pRoot) == XUI_OK && xuiSetRootWidget(pContext, pRoot) == XUI_OK &&
		xuiWidgetSetFocusable(pRoot, 1) == XUI_OK &&
		xuiVirtualJoystickCreate(pContext, &pJoystick, NULL) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pJoystick) == XUI_OK &&
		xuiWidgetSetRect(pJoystick, (xui_rect_t){10, 10, 180, 180}) == XUI_OK &&
		xuiWidgetSetFocusable(pJoystick, 0) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		xuiSetFocusWidget(pContext, pRoot) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK,
		"nonfocusable joystick fixture");
	XUI_TEST_EXPECT(xuiWidgetGetAccessibleNode(pJoystick, 0, &tNode) == XUI_OK &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_FOCUSABLE) == 0 && tNode.iActions == 0,
		"nonfocusable joystick does not advertise a focus action");
	XUI_TEST_EXPECT(xuiWidgetPerformAccessibleAction(pJoystick, tNode.iId,
		XUI_ACCESSIBLE_ACTION_FOCUS, NULL) != XUI_OK && xuiGetFocusWidget(pContext) == pRoot,
		"nonfocusable joystick rejects accessibility focus");
	XUI_TEST_EXPECT(__xuiVirtualJoystickTestPointer(pContext, pWindow, XUI_EVENT_POINTER_DOWN,
		iPointerId, iPointerType, 135, 100) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, iPointerId, iPointerType) == pJoystick &&
		xuiGetFocusWidget(pContext) == pRoot &&
		xuiVirtualJoystickGetState(pJoystick, &tState) == XUI_OK &&
		tState.iSource == XUI_VIRTUAL_JOYSTICK_SOURCE_POINTER && tState.fX > 0.4f,
		"pointer presses a nonfocusable joystick without moving focus");
	XUI_TEST_EXPECT(__xuiVirtualJoystickTestPointer(pContext, pWindow, XUI_EVENT_POINTER_MOVE,
		iPointerId, iPointerType, 65, 100) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiVirtualJoystickGetX(pJoystick) < -0.4f && xuiGetFocusWidget(pContext) == pRoot,
		"nonfocusable joystick tracks captured pointer motion");
	XUI_TEST_EXPECT(__xuiVirtualJoystickTestPointer(pContext, pWindow, XUI_EVENT_POINTER_UP,
		iPointerId, iPointerType, 65, 100) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, iPointerId, iPointerType) == NULL &&
		xuiVirtualJoystickGetState(pJoystick, &tState) == XUI_OK && !tState.bActive &&
		xuiGetFocusWidget(pContext) == pRoot,
		"nonfocusable joystick releases and returns to neutral");
	XUI_TEST_EXPECT(xuiWidgetSetFocusable(pJoystick, 1) == XUI_OK &&
		xuiWidgetGetAccessibleNode(pJoystick, 0, &tNode) == XUI_OK &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_FOCUSABLE) != 0 &&
		(tNode.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS)) != 0 &&
		xuiWidgetPerformAccessibleAction(pJoystick, tNode.iId, XUI_ACCESSIBLE_ACTION_FOCUS, NULL) == XUI_OK &&
		xuiGetFocusWidget(pContext) == pJoystick,
		"restoring focusability exposes a working focus action");
cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	return iFailed;
}

#ifdef _WIN32
static int __xuiVirtualJoystickNativeFrame(void* pUser)
{
	HWND hWindow = (HWND)xgePlatformNativeHandle();
	int* pResult = (int*)pUser;
	if ( hWindow != NULL && IsWindow(hWindow) ) {
		*pResult = __xuiVirtualJoystickWithoutFocus(XUI_POINTER_TYPE_MOUSE, 0, hWindow);
	}
	xgeQuit();
	return XGE_OK;
}

static int __xuiVirtualJoystickNativeMouse(void)
{
	char sName[64];
	HDESK hOriginal = GetThreadDesktop(GetCurrentThreadId());
	snprintf(sName, sizeof(sName), "XUI-Joystick-%lu", GetCurrentProcessId());
	HDESK hPrivate = CreateDesktopA(sName, NULL, NULL, 0, GENERIC_ALL, NULL);
	if ( hPrivate == NULL || !SetThreadDesktop(hPrivate) ) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if ( hPrivate != NULL ) CloseDesktop(hPrivate);
		return 2;
	}
	const xge_desc_t tDesc = {.iWidth = 320, .iHeight = 240, .iFlags = XGE_INIT_OFFSCREEN,
		.iRunMode = XGE_RUN_GAME_LOOP, .sTitle = "XUI VirtualJoystick native mouse"};
	int iResult = 2;
	int iRet = xgeInit(&tDesc);
	if ( iRet == XGE_OK ) {
		iRet = xgeRun(__xuiVirtualJoystickNativeFrame, &iResult);
		xgeUnit();
	}
	SetThreadDesktop(hOriginal);
	CloseDesktop(hPrivate);
	printf("VirtualJoystick Win32 mouse: result=%d, host=%d\n", iResult, iRet);
	return iRet == XGE_OK ? iResult : 2;
}
#endif

static int __xuiVirtualJoystickQueuedTransfer(void)
{
	xui_context pContext = NULL;
	xui_widget pRoot, pJoystick, pOther;
	xui_virtual_joystick_state_t tJoystick = {0};
	int iChanges = 0;
	int iFailed = 0;
	const int iLeft = XUI_POINTER_BUTTON_LEFT;
	const int iTouch = XUI_POINTER_TYPE_TOUCH;

	XUI_TEST_CHECK(xuiCreate(&pContext) == XUI_OK &&
		xuiInputViewport(pContext, 320, 240) == XUI_OK &&
		xuiWidgetCreate(pContext, &pRoot) == XUI_OK && xuiSetRootWidget(pContext, pRoot) == XUI_OK &&
		xuiVirtualJoystickCreate(pContext, &pJoystick, NULL) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pJoystick) == XUI_OK &&
		xuiWidgetSetRect(pJoystick, (xui_rect_t){10, 10, 180, 180}) == XUI_OK &&
		xuiWidgetCreate(pContext, &pOther) == XUI_OK && xuiWidgetAddChild(pRoot, pOther) == XUI_OK &&
		xuiWidgetSetRect(pOther, (xui_rect_t){220, 10, 90, 180}) == XUI_OK &&
		xuiVirtualJoystickSetChange(pJoystick, __xuiVirtualJoystickChanged, &iChanges) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK, "queued transfer fixture");
	XUI_TEST_CHECK(xuiInputPointerDownEx(pContext, 71, iTouch, 130, 100, iLeft, iLeft) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 71, iTouch) == pJoystick &&
		iChanges == 1, "old touch owns joystick before transfer");
	XUI_TEST_CHECK(xuiInputPointerDownEx(pContext, 72, iTouch, 70, 100, iLeft, iLeft) == XUI_OK &&
		xuiSetPointerCaptureEx(pContext, 71, iTouch, pOther) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiVirtualJoystickGetState(pJoystick, &tJoystick) == XUI_OK, "deliver second touch before old loss event");
	XUI_TEST_EXPECT(xuiGetPointerCaptureEx(pContext, 71, iTouch) == pOther &&
		xuiGetPointerCaptureEx(pContext, 72, iTouch) == pJoystick &&
		tJoystick.iSource == XUI_VIRTUAL_JOYSTICK_SOURCE_POINTER &&
		tJoystick.iPointerId == 72 && tJoystick.fX < -0.4f && iChanges == 2,
		"transferred capture cannot block a new thumb or cancel it with queued loss");
	XUI_TEST_CHECK(xuiInputPointerUpEx(pContext, 72, iTouch, 70, 100, iLeft, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 71, iTouch) == pOther &&
		xuiGetPointerCaptureEx(pContext, 72, iTouch) == NULL &&
		xuiVirtualJoystickGetState(pJoystick, &tJoystick) == XUI_OK && !tJoystick.bActive,
		"new thumb releases independently of transferred capture");
	XUI_TEST_EXPECT(iChanges == 3, "queued transfer publishes only the two presses and new release");
cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	return iFailed;
}

enum {
	XUI_JOYSTICK_DRAG_STEAL,
	XUI_JOYSTICK_DRAG_RELEASE,
	XUI_JOYSTICK_DRAG_RESET
};

typedef struct xui_joystick_drag_test_t {
	xui_context pContext;
	xui_widget pJoystick;
	xui_widget pSource;
	xui_data_object pObject;
	int iMode;
	int iLeaves;
} xui_joystick_drag_test_t;

static int __xuiVirtualJoystickDragBegin(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_joystick_drag_test_t* pTest = pUser;

	(void)pEvent;
	return xuiDragBegin(pTest->pContext, pWidget, pTest->pObject,
		XUI_DRAG_EFFECT_COPY, XUI_DRAG_EFFECT_COPY);
}

static int __xuiVirtualJoystickDragLeave(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_joystick_drag_test_t* pTest = pUser;

	(void)pWidget;
	pTest->iLeaves++;
	if ( pTest->iMode == XUI_JOYSTICK_DRAG_STEAL ) {
		return xuiSetPointerCaptureEx(pTest->pContext, pEvent->iPointerId,
			pEvent->iPointerType, pTest->pSource);
	}
	return xuiVirtualJoystickSetValue(pTest->pJoystick, -0.5f, 0.0f, 1);
}

static int __xuiVirtualJoystickDragReentry(int iMode)
{
	xui_joystick_drag_test_t t = {.iMode = iMode};
	xui_widget pRoot, pOther, pDrag;
	xui_virtual_joystick_state_t tJoystick = {0};
	xui_event_t tPointer = {0};
	int iChanges = 0;
	int iFailed = 0;
	const int iLeft = XUI_POINTER_BUTTON_LEFT;
	const int iTouch = XUI_POINTER_TYPE_TOUCH;
	const int bSteal = iMode == XUI_JOYSTICK_DRAG_STEAL;

	XUI_TEST_CHECK(xuiCreate(&t.pContext) == XUI_OK &&
		xuiInputViewport(t.pContext, 420, 240) == XUI_OK &&
		xuiWidgetCreate(t.pContext, &pRoot) == XUI_OK && xuiSetRootWidget(t.pContext, pRoot) == XUI_OK &&
		xuiVirtualJoystickCreate(t.pContext, &t.pJoystick, NULL) == XUI_OK &&
		xuiWidgetAddChild(pRoot, t.pJoystick) == XUI_OK &&
		xuiWidgetSetRect(t.pJoystick, (xui_rect_t){10, 10, 180, 180}) == XUI_OK &&
		xuiWidgetCreate(t.pContext, &t.pSource) == XUI_OK && xuiWidgetAddChild(pRoot, t.pSource) == XUI_OK &&
		xuiWidgetSetRect(t.pSource, (xui_rect_t){220, 10, 80, 180}) == XUI_OK &&
		xuiWidgetCreate(t.pContext, &pOther) == XUI_OK && xuiWidgetAddChild(pRoot, pOther) == XUI_OK &&
		xuiWidgetSetRect(pOther, (xui_rect_t){320, 10, 90, 180}) == XUI_OK &&
		xuiDataObjectCreateOwned(&t.pObject) == XUI_OK &&
		xuiVirtualJoystickSetChange(t.pJoystick, __xuiVirtualJoystickChanged, &iChanges) == XUI_OK,
		"drag reentry fixture");
	pDrag = bSteal ? t.pSource : t.pJoystick;
	XUI_TEST_CHECK(xuiWidgetSetDragEnabled(pDrag, 1) == XUI_OK &&
		xuiWidgetSetEventHandler(pDrag, XUI_EVENT_DRAG_BEGIN, __xuiVirtualJoystickDragBegin, &t) == XUI_OK &&
		xuiWidgetSetDropEnabled(pOther, 1) == XUI_OK &&
		xuiWidgetSetEventHandler(pOther, XUI_EVENT_DRAG_LEAVE, __xuiVirtualJoystickDragLeave, &t) == XUI_OK &&
		xuiLayout(t.pContext) == XUI_OK &&
		xuiInputPointerDownEx(t.pContext, 73, iTouch, bSteal ? 250 : 130, 100, iLeft, iLeft) == XUI_OK &&
		xuiDispatchPendingEvents(t.pContext) == XUI_OK &&
		xuiSetPointerCaptureEx(t.pContext, 73, iTouch, pDrag) == XUI_OK &&
		xuiInputPointerMoveEx(t.pContext, 73, iTouch, 350, 100, iLeft) == XUI_OK &&
		xuiDispatchPendingEvents(t.pContext) == XUI_OK && xuiDragIsActive(t.pContext),
		"arm captured drag across the drop target");
	iChanges = 0;
	tPointer.iSize = sizeof(tPointer);
	tPointer.iType = bSteal ? XUI_EVENT_POINTER_DOWN : XUI_EVENT_POINTER_UP;
	tPointer.pTarget = t.pJoystick;
	tPointer.fX = 130;
	tPointer.fY = 100;
	tPointer.iPointerId = 73;
	tPointer.iPointerType = iTouch;
	tPointer.iButton = iLeft;
	tPointer.iButtons = bSteal ? iLeft : 0;
	XUI_TEST_CHECK((iMode == XUI_JOYSTICK_DRAG_RESET ? xuiVirtualJoystickReset(t.pJoystick, 1) :
		xuiDispatchEvent(t.pContext, &tPointer)) == XUI_OK && t.iLeaves == 1 && !xuiDragIsActive(t.pContext) &&
		xuiVirtualJoystickGetState(t.pJoystick, &tJoystick) == XUI_OK, "synchronous drag leave");
	if ( bSteal ) {
		XUI_TEST_EXPECT(xuiGetPointerCaptureEx(t.pContext, 73, iTouch) == t.pSource &&
			!tJoystick.bActive && iChanges == 0, "capture stolen during acquisition does not publish a phantom thumb");
	} else {
		XUI_TEST_EXPECT(xuiGetPointerCaptureEx(t.pContext, 73, iTouch) == NULL &&
			tJoystick.iSource == XUI_VIRTUAL_JOYSTICK_SOURCE_PROGRAM && tJoystick.fX == -0.5f && iChanges == 1,
			iMode == XUI_JOYSTICK_DRAG_RESET ? "outer reset preserves program value set by drag leave" :
			"pointer release preserves program value set by drag leave");
	}
	XUI_TEST_CHECK(xuiDispatchPendingEvents(t.pContext) == XUI_OK, "drain drag cancellation");
	XUI_TEST_EXPECT(iChanges == (bSteal ? 0 : 1), "queued loss does not publish extra changes");
cleanup:
	if ( t.pContext != NULL ) xuiDestroy(t.pContext);
	if ( t.pObject != NULL ) xuiDataObjectRelease(t.pObject);
	return iFailed;
}

static int __xuiVirtualJoystickBench(xui_context pContext, xui_widget pJoystick,
	int iX, int iY, int* pChanges)
{
	const int iMoves = 100000;
	const uint64_t iPointerId = 21;
	clock_t iStart;
	int iChanged;
	int i;
	int bVary;
	int iRun;
	int iRet;

	if ( xuiInputPointerDownEx(pContext, iPointerId, XUI_POINTER_TYPE_TOUCH,
		iX, iY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) != XUI_OK ||
		xuiDispatchPendingEvents(pContext) != XUI_OK ||
		xuiGetPointerCaptureEx(pContext, iPointerId, XUI_POINTER_TYPE_TOUCH) != pJoystick ) return 1;
	for ( iRun = 0; iRun < 3; iRun++ ) {
		for ( bVary = 0; bVary <= 1; bVary++ ) {
			iChanged = *pChanges;
			iStart = clock();
			for ( i = 0; i < iMoves; i++ ) {
				iRet = xuiInputPointerMoveEx(pContext, iPointerId, XUI_POINTER_TYPE_TOUCH,
					iX + (bVary && (i & 1) ? 10 : 0), iY, XUI_POINTER_BUTTON_LEFT);
				if ( iRet != XUI_OK || xuiDispatchPendingEvents(pContext) != XUI_OK ) return 1;
			}
			printf("virtual_joystick_bench %s run=%d moves=%d changes=%d ms=%.1f\n",
				bVary ? "alternating" : "stationary", iRun + 1, iMoves, *pChanges - iChanged,
				1000.0 * (double)(clock() - iStart) / CLOCKS_PER_SEC);
			if ( *pChanges - iChanged != (bVary ? iMoves - 1 : (iRun != 0)) ) return 1;
		}
	}
	if ( xuiInputPointerMoveEx(pContext, iPointerId, XUI_POINTER_TYPE_TOUCH,
		iX - 10000, iY + 1, XUI_POINTER_BUTTON_LEFT) != XUI_OK ||
		xuiDispatchPendingEvents(pContext) != XUI_OK ) return 1;
	iChanged = *pChanges;
	iStart = clock();
	for ( i = 0; i < iMoves; i++ ) {
		iRet = xuiInputPointerMoveEx(pContext, iPointerId, XUI_POINTER_TYPE_TOUCH,
			iX - 10000, iY + ((i & 1) ? 1 : -1), XUI_POINTER_BUTTON_LEFT);
		if ( iRet != XUI_OK || xuiDispatchPendingEvents(pContext) != XUI_OK ) return 1;
	}
	printf("virtual_joystick_bench angle-wrap moves=%d changes=%d ms=%.1f\n",
		iMoves, *pChanges - iChanged, 1000.0 * (double)(clock() - iStart) / CLOCKS_PER_SEC);
	return 0;
}

int main(int argc, char** argv)
{
	xui_test_recorder_t tState;
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pJoystick;
	xui_widget pLifecycleJoystick;
	xui_widget pInvalid;
	xui_widget pChild;
	xui_surface pTarget;
	xui_surface pCustomSurface;
	xui_surface pCache;
	xui_virtual_joystick_desc_t tDesc;
	xui_virtual_joystick_desc_t tInvalidDesc;
	xui_virtual_joystick_state_t tJoyState;
	xui_accessible_node_t tAccessible;
	xui_event_t tKeyEvent;
	xui_rect_t tBase;
	xui_rect_t tKnob;
	xui_rect_t tWorld;
	xui_rect_t tLastSrc;
	xui_vec2_t tNatural;
	xui_vec2_t tMeasured;
	float fRadius;
	float fKnob;
	float fDeadZone;
	float fPressed;
	const float fTiny = 1.0f / 4096.0f;
	uint32_t iDirtyFlags;
	int iCenterX;
	int iCenterY;
	int iPressed;
	int iChanged;
	int iDestroyChanges;
	int iRootEscapeCount;
	int iFailed;
	int iRet;

#ifdef _WIN32
	if ( argc == 2 && strcmp(argv[1], "--native-mouse") == 0 ) {
		return __xuiVirtualJoystickNativeMouse();
	}
#endif
	pContext = NULL;
	pRoot = NULL;
	pJoystick = NULL;
	pLifecycleJoystick = NULL;
	pInvalid = NULL;
	pChild = NULL;
	pTarget = NULL;
	pCustomSurface = NULL;
	pCache = NULL;
	iChanged = 0;
	iDestroyChanges = 0;
	iRootEscapeCount = 0;
	iFailed = 0;
	xuiTestRecorderInit(&tState);

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && pContext != NULL, "context create");
	iRet = xuiTestRecord(pContext, &tState.hooks);
	XUI_TEST_CHECK(iRet == XUI_OK, "proxy set");
	iRet = xuiInputViewport(pContext, 260.0f, 240.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport");

	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK && pRoot != NULL, "root create");
	(void)xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 260.0f, 240.0f});
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "set root");
	iRet = xuiWidgetSetEventHandler(pRoot, XUI_EVENT_KEY_DOWN,
		__xuiVirtualJoystickRootKey, &iRootEscapeCount);
	XUI_TEST_CHECK(iRet == XUI_OK, "root key observer");
	pInvalid = pRoot;
	iRet = xuiVirtualJoystickCreate(NULL, &pInvalid, NULL);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL,
		"reject invalid context");

	memset(&tInvalidDesc, 0, sizeof(tInvalidDesc));
	tInvalidDesc.iSize = sizeof(tInvalidDesc);
	tInvalidDesc.fRadius = NAN;
	pLifecycleJoystick = pRoot;
	iRet = xuiVirtualJoystickCreate(pContext, &pLifecycleJoystick, &tInvalidDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pLifecycleJoystick == NULL,
		"reject NaN descriptor");
	tInvalidDesc.fRadius = 0.0f;
	tInvalidDesc.tKnobSrc.fX = INFINITY;
	pLifecycleJoystick = pRoot;
	iRet = xuiVirtualJoystickCreate(pContext, &pLifecycleJoystick, &tInvalidDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pLifecycleJoystick == NULL,
		"reject infinite source rect");
	tInvalidDesc.tKnobSrc.fX = 0.0f;
	tInvalidDesc.fRadius = XUI_LAYOUT_UNBOUNDED;
	pLifecycleJoystick = pRoot;
	iRet = xuiVirtualJoystickCreate(pContext, &pLifecycleJoystick, &tInvalidDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pLifecycleJoystick == NULL,
		"reject descriptor radius that can overflow layout geometry");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.fRadius = 70.0f;
	tDesc.fKnobSize = 46.0f;
	tDesc.fDeadZone = 0.05f;
	tDesc.bUseBuiltinAtlas = 1;
	tDesc.onChange = __xuiVirtualJoystickChanged;
	tDesc.pChangeUser = &iChanged;
	iRet = xuiVirtualJoystickCreate(pContext, &pJoystick, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pJoystick != NULL, "joystick create");
	iRet = xuiWidgetMeasure(pJoystick,
		(xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tNatural);
	XUI_TEST_CHECK(iRet == XUI_OK && tNatural.fX > 90.0f && tNatural.fY > 80.0f,
		"joystick intrinsic measure exceeds finite constraint");
	iRet = xuiWidgetMeasure(pJoystick, (xui_vec2_t){90.0f, 80.0f}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 90.0f && tMeasured.fY == 80.0f,
		"joystick finite measure constraint");
	iRet = xuiWidgetMeasure(pJoystick,
		(xui_vec2_t){90.0f, XUI_LAYOUT_UNBOUNDED}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 90.0f &&
		tMeasured.fY == tNatural.fY, "joystick single-axis measure constraint");
	iRet = xuiWidgetAddChild(pRoot, pJoystick);
	XUI_TEST_CHECK(iRet == XUI_OK, "add joystick");
	iRet = xuiWidgetCreate(pContext, &pChild);
	XUI_TEST_CHECK(iRet == XUI_OK && pChild != NULL, "child create");
	iRet = xuiWidgetAddChild(pJoystick, pChild);
	XUI_TEST_CHECK(iRet == XUI_OK, "child add");
	(void)xuiWidgetSetHitTestVisible(pChild, 0);
	(void)xuiWidgetSetRect(pJoystick, (xui_rect_t){30.0f, 25.0f, 170.0f, 170.0f});
	iRet = xuiWidgetGetCacheRenderCallback(pJoystick,
		&g_xuiVirtualJoystickOriginalRender, &g_xuiVirtualJoystickOriginalRenderUser);
	XUI_TEST_CHECK(iRet == XUI_OK && g_xuiVirtualJoystickOriginalRender != NULL,
		"get cache renderer");
	{
		const int iRight = XUI_VIRTUAL_JOYSTICK_CHANNEL_RIGHT;
		xui_style_property_t tZone = { .iSize = sizeof(tZone), .sName = "virtual_joystick.deadzone",
			.tValue = { .iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_FLOAT, .fFloat = 0.6f } };

		XUI_TEST_CHECK(xuiVirtualJoystickSetChannel(pJoystick, iRight, 1, 0.25f, 1) == XUI_OK &&
			xuiRenderPrepare(pContext) == XUI_OK, "paint held channel");
		tKnob = xuiVirtualJoystickGetKnobRect(pJoystick);
		iChanged = 0;
		XUI_TEST_EXPECT(xuiVirtualJoystickSetChannel(pJoystick, iRight, 1, 0.251f, 1) == XUI_OK &&
			iChanged == 1 && xuiVirtualJoystickGetX(pJoystick) == 0.251f &&
			!(xuiWidgetGetDirtyFlags(pJoystick) & XUI_WIDGET_DIRTY_CACHE),
			"same pixel updates the vector and notifies without repainting");
		XUI_TEST_CHECK(xuiVirtualJoystickSetChannel(pJoystick, iRight, 1, 0.28f, 1) == XUI_OK &&
			iChanged == 2 && xuiRenderPrepare(pContext) == XUI_OK &&
			xuiVirtualJoystickGetKnobRect(pJoystick).fX > tKnob.fX, "crossing a pixel moves the knob");
		XUI_TEST_EXPECT(xuiVirtualJoystickSetChannel(pJoystick, iRight, 1, 0.2802f, 1) == XUI_OK &&
			xuiWidgetSetInlineStyle(pJoystick, &tZone, 1) == XUI_OK && xuiRenderPrepare(pContext) == XUI_OK &&
			xuiVirtualJoystickGetState(pJoystick, &tJoyState) == XUI_OK && tJoyState.bActive &&
			tJoyState.iSource == XUI_VIRTUAL_JOYSTICK_SOURCE_CHANNEL && tJoyState.fMagnitude == 0.0f &&
			iChanged == 2, "live deadzone centers the held channel without a new input event");
		XUI_TEST_EXPECT(xuiWidgetSetInlineStyle(pJoystick, NULL, 0) == XUI_OK && xuiRenderPrepare(pContext) == XUI_OK &&
			xuiVirtualJoystickGetX(pJoystick) == 0.2802f && iChanged == 2,
			"clearing the style restores the latest raw sample, including filtered motion");
	}
	{
		xui_cache_policy_t tSaved = xuiWidgetGetCachePolicy(pRoot);
		xui_cache_policy_t tPolicy = {.iSize = sizeof(tPolicy), .iPolicy = XUI_CACHE_POLICY_SUBTREE};
		XUI_TEST_CHECK(xuiWidgetSetCacheRenderCallback(pRoot, __xuiVirtualJoystickParentRender, pJoystick) == XUI_OK &&
			xuiWidgetSetCachePolicy(pRoot, &tPolicy) == XUI_OK && xuiRenderPrepare(pContext) == XUI_OK &&
			g_xuiParentValue == 0.2802f, "parent reads the initial vector");
		xuiClearDamage(pContext);
		XUI_TEST_EXPECT(xuiVirtualJoystickSetChannel(pJoystick, XUI_VIRTUAL_JOYSTICK_CHANNEL_RIGHT, 1, 0.279f, 0) == XUI_OK &&
			xuiHasDamage(pContext) && xuiRenderPrepare(pContext) == XUI_OK && g_xuiParentValue == 0.279f,
			"ancestor subtree painter observes changes within a pixel");
		XUI_TEST_CHECK(xuiWidgetSetCacheRenderCallback(pRoot, NULL, NULL) == XUI_OK &&
			xuiWidgetSetCachePolicy(pRoot, &tSaved) == XUI_OK, "restore root painter");
	}
	iRet = xuiWidgetSetCacheRenderCallback(pJoystick, __xuiVirtualJoystickCountRender, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "install cache renderer probe");
	XUI_TEST_CHECK(xuiRenderPrepare(pContext) == XUI_OK, "warm custom joystick renderer");
	g_xuiVirtualJoystickRenderCount = 0;
	XUI_TEST_CHECK(xuiVirtualJoystickSetValue(pJoystick, 0.281f, 0.0f, 1) == XUI_OK &&
		xuiRenderPrepare(pContext) == XUI_OK && g_xuiVirtualJoystickRenderCount == 1,
		"custom renderer sees continuous changes within one pixel");
	XUI_TEST_CHECK(xuiVirtualJoystickReset(pJoystick, 0) == XUI_OK, "reset channel and value");
	XUI_TEST_CHECK(xuiWidgetGetFocusable(pJoystick) == 1, "focusable");
	XUI_TEST_CHECK(xuiVirtualJoystickGetUseBuiltinAtlas(pJoystick) == 1, "builtin atlas enabled");
	{
		xui_style_property_info_t tPropertyInfo;
		uint32_t iPropertyId;

		iPropertyId = xuiStyleFindProperty(pContext, "virtual_joystick.knob_size");
		memset(&tPropertyInfo, 0, sizeof(tPropertyInfo));
		tPropertyInfo.iSize = sizeof(tPropertyInfo);
		iRet = xuiStyleGetPropertyInfo(pContext, iPropertyId, &tPropertyInfo);
		XUI_TEST_CHECK(iPropertyId != 0u && iRet == XUI_OK &&
			(tPropertyInfo.iDirtyFlags & XUI_WIDGET_DIRTY_LAYOUT) == 0u &&
			(tPropertyInfo.iDirtyFlags & XUI_WIDGET_DIRTY_CACHE) != 0u,
			"knob size style invalidates paint without relayout");

		iPropertyId = xuiStyleFindProperty(pContext, "virtual_joystick.radius");
		memset(&tPropertyInfo, 0, sizeof(tPropertyInfo));
		tPropertyInfo.iSize = sizeof(tPropertyInfo);
		iRet = xuiStyleGetPropertyInfo(pContext, iPropertyId, &tPropertyInfo);
		XUI_TEST_CHECK(iPropertyId != 0u && iRet == XUI_OK &&
			(tPropertyInfo.iDirtyFlags & XUI_WIDGET_DIRTY_LAYOUT) != 0u,
			"radius style still invalidates layout");
	}

	iRet = xuiVirtualJoystickGetMetrics(pJoystick, &fRadius, &fKnob, &fDeadZone);
	XUI_TEST_CHECK(iRet == XUI_OK && fRadius == 70.0f && fKnob == 46.0f && fDeadZone == 0.05f, "metrics");
	iRet = xuiTestSurfaceCreate(&tState, &pTarget, 260, 240, XUI_SURFACE_USAGE_TARGET);
	XUI_TEST_CHECK(iRet == XUI_OK && pTarget != NULL, "target create");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout");
	iRet = xuiUpdate(pContext, 0.016f);
	XUI_TEST_CHECK(iRet == XUI_OK, "update");
	g_xuiVirtualJoystickRenderCount = 0;
	iRet = __xuiVirtualJoystickRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "initial render");
	XUI_TEST_CHECK(g_xuiVirtualJoystickRenderCount == 1, "only current state cache rendered");
	XUI_TEST_CHECK(xuiTestSurfaceGetDrawCount(pTarget) > 0, "draw count");
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNodeCount(pJoystick) == 1 &&
		xuiWidgetGetAccessibleNode(pJoystick, 0, &tAccessible) == XUI_OK &&
		tAccessible.iRole == XUI_ACCESSIBLE_ROLE_GROUP &&
		strcmp(tAccessible.sValue, "X 0.00, Y 0.00") == 0 &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_FOCUSABLE) != 0,
		"joystick accessibility root");
	iRet = xuiWidgetPerformAccessibleAction(pJoystick, tAccessible.iId,
		XUI_ACCESSIBLE_ACTION_FOCUS, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetFocusWidget(pContext) == pJoystick,
		"joystick accessibility focus action");
	XUI_TEST_CHECK(xuiWidgetSetVisible(pJoystick, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK, "hide joystick");
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pJoystick, 0, &tAccessible) == XUI_OK &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) != 0 &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_FOCUSABLE) == 0 &&
		tAccessible.iActions == 0,
		"hidden joystick accessibility is offscreen and inert");
	XUI_TEST_CHECK(xuiWidgetPerformAccessibleAction(pJoystick, tAccessible.iId,
		XUI_ACCESSIBLE_ACTION_FOCUS, NULL) == XUI_ERROR_INVALID_ARGUMENT,
		"hidden joystick rejects accessibility focus");
	XUI_TEST_CHECK(xuiWidgetSetVisible(pJoystick, 1) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK, "show joystick");
	tBase = xuiVirtualJoystickGetBaseRect(pJoystick);
	tKnob = xuiVirtualJoystickGetKnobRect(pJoystick);
	XUI_TEST_CHECK(tBase.fW > 120.0f && tBase.fH > 120.0f, "base rect");
	XUI_TEST_CHECK(tKnob.fW > 40.0f && tKnob.fH > 40.0f, "knob rect");
	tWorld = xuiWidgetGetWorldRect(pJoystick);
	iCenterX = (int)(tWorld.fX + tBase.fX + tBase.fW * 0.5f);
	iCenterY = (int)(tWorld.fY + tBase.fY + tBase.fH * 0.5f);
	if ( argc == 2 && strcmp(argv[1], "--bench") == 0 ) {
		iFailed = __xuiVirtualJoystickBench(pContext, pJoystick, iCenterX, iCenterY, &iChanged);
		goto cleanup;
	}
	if ( argc == 2 && strcmp(argv[1], "--probe-pixel-neutral") == 0 ) {
		iFailed = __xuiVirtualJoystickTestPixelNeutral(pContext, pJoystick, pTarget);
		goto cleanup;
	}
	if ( argc == 2 && strcmp(argv[1], "--probe-batched-cancel") == 0 ) {
		XUI_TEST_CHECK(xuiInputPointerDownEx(pContext, 21, XUI_POINTER_TYPE_TOUCH, iCenterX, iCenterY,
			XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
			xuiInputPointerCancelEx(pContext, 21, XUI_POINTER_TYPE_TOUCH) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK &&
			xuiVirtualJoystickGetState(pJoystick, &tJoyState) == XUI_OK,
			"dispatch batched down and cancel");
		XUI_TEST_CHECK(!tJoyState.bActive &&
			xuiGetPointerCaptureEx(pContext, 21, XUI_POINTER_TYPE_TOUCH) == NULL,
			"batched cancel before dispatch must not leave a captured touch");
		goto cleanup;
	}

	iFailed |= __xuiVirtualJoystickWithoutFocus(XUI_POINTER_TYPE_MOUSE, 0, NULL);
	iFailed |= __xuiVirtualJoystickWithoutFocus(XUI_POINTER_TYPE_TOUCH, 71, NULL);
	iFailed |= __xuiVirtualJoystickQueuedTransfer();
	iFailed |= __xuiVirtualJoystickDragReentry(XUI_JOYSTICK_DRAG_STEAL);
	iFailed |= __xuiVirtualJoystickDragReentry(XUI_JOYSTICK_DRAG_RELEASE);
	iFailed |= __xuiVirtualJoystickDragReentry(XUI_JOYSTICK_DRAG_RESET);

	iChanged = 0;
	iRet = xuiVirtualJoystickSetChannel(pJoystick, XUI_VIRTUAL_JOYSTICK_CHANNEL_RIGHT, 1, 0.5f, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "right channel set");
	iRet = xuiVirtualJoystickGetState(pJoystick, &tJoyState);
	XUI_TEST_CHECK(iRet == XUI_OK, "get state");
	XUI_TEST_CHECK(tJoyState.bActive && tJoyState.iSource == XUI_VIRTUAL_JOYSTICK_SOURCE_CHANNEL, "channel source");
	XUI_TEST_CHECK(__xuiVirtualJoystickNear(tJoyState.fX, 0.5f) && __xuiVirtualJoystickNear(tJoyState.fY, 0.0f), "right channel vector");
	XUI_TEST_CHECK(iChanged == 1 && xuiVirtualJoystickGetChangeCount(pJoystick) >= 1, "channel change count");
	iRet = xuiVirtualJoystickGetChannel(pJoystick, XUI_VIRTUAL_JOYSTICK_CHANNEL_RIGHT, &iPressed, &fPressed);
	XUI_TEST_CHECK(iRet == XUI_OK && iPressed == 1 && fPressed == 0.5f, "get channel");

	iRet = xuiVirtualJoystickSetChannel(pJoystick, XUI_VIRTUAL_JOYSTICK_CHANNEL_UP, 1, 1.0f, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "up channel set");
	iRet = xuiVirtualJoystickGetState(pJoystick, &tJoyState);
	XUI_TEST_CHECK(iRet == XUI_OK && tJoyState.fX > 0.40f && tJoyState.fY < -0.80f, "diagonal channel vector");

	iRet = xuiVirtualJoystickSetValue(pJoystick, 2.0f, 0.0f, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "program set");
	XUI_TEST_CHECK(__xuiVirtualJoystickNear(xuiVirtualJoystickGetX(pJoystick), 1.0f), "program clamp x");
	XUI_TEST_CHECK(xuiVirtualJoystickGetMagnitude(pJoystick) <= 1.0f, "program clamp magnitude");
	XUI_TEST_CHECK(xuiVirtualJoystickSetValue(pJoystick, NAN, 0.0f, 1) == XUI_ERROR_INVALID_ARGUMENT,
		"reject NaN program value");
	XUI_TEST_CHECK(xuiVirtualJoystickSetChannel(pJoystick,
		XUI_VIRTUAL_JOYSTICK_CHANNEL_LEFT, 1, INFINITY, 1) == XUI_ERROR_INVALID_ARGUMENT,
		"reject infinite channel value");
	XUI_TEST_CHECK(xuiVirtualJoystickSetMetrics(pJoystick, NAN, 44.0f, 0.1f) ==
		XUI_ERROR_INVALID_ARGUMENT, "reject NaN metrics");
	XUI_TEST_CHECK(xuiVirtualJoystickSetMetrics(pJoystick, XUI_LAYOUT_UNBOUNDED,
		44.0f, 0.1f) == XUI_ERROR_INVALID_ARGUMENT,
		"reject radius that can overflow layout geometry");
	XUI_TEST_CHECK(xuiVirtualJoystickSetSurface(pJoystick, XUI_VIRTUAL_JOYSTICK_PART_BASE,
		NULL, (xui_rect_t){NAN, 0.0f, 0.0f, 0.0f}) == XUI_ERROR_INVALID_ARGUMENT,
		"reject NaN surface rect");
	iChanged = 0;
	iRet = xuiVirtualJoystickSetValue(pJoystick, 0.25f, 0.0f, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && iChanged == 1, "program set sends one notification");
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pJoystick, 0, &tAccessible) == XUI_OK &&
		strcmp(tAccessible.sValue, "X 0.25, Y 0.00") == 0,
		"accessibility value follows joystick state");
	iChanged = 0;
	iRet = xuiVirtualJoystickReset(pJoystick, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && iChanged == 0, "silent reset stays silent");

	iRet = xuiVirtualJoystickClearChannels(pJoystick, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "clear channels");
	iRet = xuiVirtualJoystickReset(pJoystick, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "reset");
	iRet = xuiVirtualJoystickGetState(pJoystick, &tJoyState);
	XUI_TEST_CHECK(iRet == XUI_OK && !tJoyState.bActive && tJoyState.iSource == XUI_VIRTUAL_JOYSTICK_SOURCE_NONE, "reset state");
	XUI_TEST_CHECK(xuiVirtualJoystickSetMetrics(pJoystick, 70.0f, 46.0f, 0.0f) == XUI_OK &&
		xuiVirtualJoystickSetValue(pJoystick, 0.05f, 0.0f, 0) == XUI_OK,
		"prepare deadzone metric update");
	XUI_TEST_CHECK(xuiVirtualJoystickSetMetrics(pJoystick, 70.0f, 46.0f, 0.10f) == XUI_OK &&
		xuiVirtualJoystickGetState(pJoystick, &tJoyState) == XUI_OK &&
		!tJoyState.bActive && __xuiVirtualJoystickNear(tJoyState.fMagnitude, 0.0f),
		"deadzone metric update immediately normalizes current value");
	XUI_TEST_CHECK(xuiVirtualJoystickSetMetrics(pJoystick, 70.0f, 46.0f, 0.04f) == XUI_OK &&
		xuiVirtualJoystickGetState(pJoystick, &tJoyState) == XUI_OK &&
		tJoyState.bActive && tJoyState.iSource == XUI_VIRTUAL_JOYSTICK_SOURCE_PROGRAM &&
		__xuiVirtualJoystickNear(tJoyState.fX, 0.05f),
		"lower deadzone restores the current raw program value");
	XUI_TEST_CHECK(xuiVirtualJoystickReset(pJoystick, 0) == XUI_OK,
		"reset restored deadzone state");
	XUI_TEST_CHECK(xuiVirtualJoystickSetMetrics(pJoystick, 70.0f, 46.0f, fTiny) == XUI_OK &&
		xuiVirtualJoystickSetChannel(pJoystick, XUI_VIRTUAL_JOYSTICK_CHANNEL_RIGHT, 1, fTiny, 0) == XUI_OK &&
		xuiVirtualJoystickGetMagnitude(pJoystick) == fTiny,
		"exact radial deadzone boundary is accepted");
	XUI_TEST_CHECK(xuiVirtualJoystickSetMetrics(pJoystick, 70.0f, 46.0f, fTiny * 2.0f) == XUI_OK &&
		xuiVirtualJoystickGetState(pJoystick, &tJoyState) == XUI_OK, "raise tiny deadzone");
	XUI_TEST_EXPECT(tJoyState.bActive && tJoyState.iSource == XUI_VIRTUAL_JOYSTICK_SOURCE_CHANNEL &&
		tJoyState.fX == 0.0f && tJoyState.fMagnitude == 0.0f,
		"raising deadzone centers tiny active channel vector");
	XUI_TEST_CHECK(xuiVirtualJoystickReset(pJoystick, 0) == XUI_OK &&
		xuiVirtualJoystickSetChannel(pJoystick, XUI_VIRTUAL_JOYSTICK_CHANNEL_RIGHT, 1, fTiny, 0) == XUI_OK &&
		xuiVirtualJoystickGetMagnitude(pJoystick) == 0.0f, "start active channel inside deadzone");
	XUI_TEST_CHECK(xuiVirtualJoystickSetMetrics(pJoystick, 70.0f, 46.0f, fTiny) == XUI_OK,
		"lower tiny deadzone");
	XUI_TEST_EXPECT(xuiVirtualJoystickGetMagnitude(pJoystick) == fTiny,
		"lowering deadzone restores tiny active channel vector");
	XUI_TEST_CHECK(xuiVirtualJoystickReset(pJoystick, 0) == XUI_OK, "clear tiny channel");
	XUI_TEST_CHECK(xuiVirtualJoystickSetMetrics(pJoystick, 70.0f, 46.0f, 0.05f) == XUI_OK,
		"restore pointer test metrics");

	iRet = __xuiVirtualJoystickRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "render before touch");
	tBase = xuiVirtualJoystickGetBaseRect(pJoystick);
	tWorld = xuiWidgetGetWorldRect(pJoystick);
	iRet = xuiInputPointerMoveEx(pContext, 7, XUI_POINTER_TYPE_TOUCH, tWorld.fX + tBase.fX + tBase.fW * 0.5f, tWorld.fY + tBase.fY + tBase.fH * 0.5f, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "touch move input");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "touch move dispatch");
	iRet = xuiInputPointerDownEx(pContext, 7, XUI_POINTER_TYPE_TOUCH, tWorld.fX + tBase.fX + tBase.fW, tWorld.fY + tBase.fY + tBase.fH * 0.5f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "touch down input");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCaptureEx(pContext, 7, XUI_POINTER_TYPE_TOUCH) == pJoystick, "touch capture");
	iRet = xuiVirtualJoystickGetState(pJoystick, &tJoyState);
	XUI_TEST_CHECK(iRet == XUI_OK && tJoyState.bActive && tJoyState.iSource == XUI_VIRTUAL_JOYSTICK_SOURCE_POINTER && tJoyState.iPointerId == 7, "touch state");
	XUI_TEST_CHECK(tJoyState.fX > 0.90f && __xuiVirtualJoystickNear(tJoyState.fY, 0.0f), "touch vector");
	memset(&tKeyEvent, 0, sizeof(tKeyEvent));
	tKeyEvent.iSize = sizeof(tKeyEvent);
	tKeyEvent.iType = XUI_EVENT_KEY_DOWN;
	tKeyEvent.pTarget = pChild;
	tKeyEvent.iKey = XUI_KEY_ESCAPE;
	iRet = xuiDispatchEvent(pContext, &tKeyEvent);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 7, XUI_POINTER_TYPE_TOUCH) == pJoystick &&
		iRootEscapeCount == 1,
		"descendant escape bubbles without cancelling joystick");
	iRet = xuiInputPointerDownEx(pContext, 8, XUI_POINTER_TYPE_TOUCH,
		tWorld.fX + tBase.fX + tBase.fW * 0.5f,
		tWorld.fY + tBase.fY + tBase.fH * 0.5f,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "second touch down input");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 7, XUI_POINTER_TYPE_TOUCH) == pJoystick &&
		xuiGetPointerCaptureEx(pContext, 8, XUI_POINTER_TYPE_TOUCH) == NULL,
		"second touch cannot steal joystick");
	iRet = xuiVirtualJoystickGetState(pJoystick, &tJoyState);
	XUI_TEST_CHECK(iRet == XUI_OK && tJoyState.bActive && tJoyState.iPointerId == 7,
		"second touch preserves active pointer");
	iRet = xuiSetPointerCaptureEx(pContext, 8, XUI_POINTER_TYPE_TOUCH, pJoystick);
	XUI_TEST_CHECK(iRet == XUI_OK, "capture unrelated pointer");
	iRet = xuiInputPointerUpEx(pContext, 8, XUI_POINTER_TYPE_TOUCH,
		tWorld.fX + tBase.fX + tBase.fW * 0.5f,
		tWorld.fY + tBase.fY + tBase.fH * 0.5f,
		XUI_POINTER_BUTTON_LEFT, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "captured unrelated touch up input");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 7, XUI_POINTER_TYPE_TOUCH) == pJoystick &&
		xuiGetPointerCaptureEx(pContext, 8, XUI_POINTER_TYPE_TOUCH) == NULL,
		"captured unrelated touch release preserves active capture");
	iRet = xuiVirtualJoystickGetState(pJoystick, &tJoyState);
	XUI_TEST_CHECK(iRet == XUI_OK && tJoyState.bActive && tJoyState.iPointerId == 7,
		"captured unrelated touch release preserves active pointer state");
	iRet = xuiInputPointerUpEx(pContext, 7, XUI_POINTER_TYPE_TOUCH, tWorld.fX + tBase.fX + tBase.fW, tWorld.fY + tBase.fY + tBase.fH * 0.5f, XUI_POINTER_BUTTON_LEFT, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "touch up input");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCaptureEx(pContext, 7, XUI_POINTER_TYPE_TOUCH) == NULL, "touch release");
	iRet = xuiVirtualJoystickGetState(pJoystick, &tJoyState);
	XUI_TEST_CHECK(iRet == XUI_OK && !tJoyState.bActive, "touch release state");

	memset(&tKeyEvent, 0, sizeof(tKeyEvent));
	tKeyEvent.iSize = sizeof(tKeyEvent);
	tKeyEvent.iType = XUI_EVENT_KEY_DOWN;
	tKeyEvent.pTarget = pJoystick;
	tKeyEvent.iKey = XUI_KEY_ESCAPE;
	iRet = xuiDispatchEvent(pContext, &tKeyEvent);
	XUI_TEST_CHECK(iRet == XUI_OK && iRootEscapeCount == 2,
		"inactive escape bubbles to parent");

	iRet = xuiInputPointerDown(pContext,
		tWorld.fX + tBase.fX + tBase.fW,
		tWorld.fY + tBase.fY + tBase.fH * 0.5f,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "mouse down before lost button");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pJoystick,
		"mouse capture before lost button");
	iRet = xuiInputPointerMove(pContext,
		tWorld.fX + tBase.fX + tBase.fW * 0.75f,
		tWorld.fY + tBase.fY + tBase.fH * 0.5f, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "mouse move without held button");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL &&
		xuiVirtualJoystickGetState(pJoystick, &tJoyState) == XUI_OK && !tJoyState.bActive,
		"lost mouse button cancels joystick capture");

	XUI_TEST_CHECK(xuiInputPointerDown(pContext,
		tWorld.fX + tBase.fX + tBase.fW,
		tWorld.fY + tBase.fY + tBase.fH * 0.5f,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiGetPointerCapture(pContext) == pJoystick,
		"capture before ancestor disable");
	XUI_TEST_CHECK(xuiWidgetSetEnabled(pRoot, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiGetPointerCapture(pContext) == NULL &&
		xuiVirtualJoystickGetState(pJoystick, &tJoyState) == XUI_OK && !tJoyState.bActive,
		"ancestor disable cancels joystick capture");
	XUI_TEST_CHECK(xuiWidgetSetEnabled(pRoot, 1) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK,
		"restore ancestor enabled state");

	XUI_TEST_CHECK(xuiInputPointerDown(pContext,
		tWorld.fX + tBase.fX + tBase.fW,
		tWorld.fY + tBase.fY + tBase.fH * 0.5f,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiGetPointerCapture(pContext) == pJoystick,
		"capture before ancestor hide");
	XUI_TEST_CHECK(xuiWidgetSetVisible(pRoot, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiGetPointerCapture(pContext) == NULL &&
		xuiVirtualJoystickGetState(pJoystick, &tJoyState) == XUI_OK && !tJoyState.bActive,
		"ancestor hide cancels joystick capture");
	XUI_TEST_CHECK(xuiWidgetSetVisible(pRoot, 1) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK,
		"restore ancestor visibility");

	XUI_TEST_CHECK(xuiVirtualJoystickSetChannel(pJoystick, XUI_VIRTUAL_JOYSTICK_CHANNEL_RIGHT, 1, 0.5f, 0) == XUI_OK &&
		xuiVirtualJoystickSetValue(pJoystick, -0.25f, 0.0f, 0) == XUI_OK,
		"set a program value over a held channel before disable");
	iChanged = 0;
	XUI_TEST_CHECK(xuiWidgetSetEnabled(pJoystick, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiWidgetGetStateId(pJoystick) == XUI_WIDGET_STATE_DISABLED &&
		xuiVirtualJoystickGetState(pJoystick, &tJoyState) == XUI_OK,
		"disable joystick with no pointer");
	XUI_TEST_EXPECT(tJoyState.iSource == XUI_VIRTUAL_JOYSTICK_SOURCE_PROGRAM &&
		tJoyState.fX == -0.25f && iChanged == 0,
		"disable without a pointer does not resurrect a held channel");
	XUI_TEST_CHECK(xuiInputPointerDownEx(pContext, 10, XUI_POINTER_TYPE_TOUCH,
		tWorld.fX + tBase.fX + tBase.fW * 0.5f, tWorld.fY + tBase.fY + tBase.fH * 0.5f,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 10, XUI_POINTER_TYPE_TOUCH) == NULL &&
		xuiInputPointerCancelEx(pContext, 10, XUI_POINTER_TYPE_TOUCH) == XUI_OK,
		"disabled joystick cannot capture a new touch");
	XUI_TEST_CHECK(xuiWidgetSetEnabled(pJoystick, 1) == XUI_OK &&
		xuiVirtualJoystickReset(pJoystick, 0) == XUI_OK,
		"restore joystick after program value test");

	XUI_TEST_CHECK(__xuiVirtualJoystickRender(pContext, pTarget) == XUI_OK,
		"warm neutral joystick before asymmetric padding");
	tWorld = xuiWidgetGetWorldRect(pJoystick);
	g_xuiVirtualJoystickRenderCount = 0;
	XUI_TEST_CHECK(xuiVirtualJoystickGetBaseRect(pJoystick).fX == 15 &&
		__xuiVirtualJoystickRender(pContext, pTarget) == XUI_OK && g_xuiVirtualJoystickRenderCount == 0,
		"neutral joystick cache is clean before asymmetric padding");
	XUI_TEST_CHECK(xuiWidgetSetPadding(pJoystick, (xui_thickness_t){14, 18, 2, 4}) == XUI_OK &&
		__xuiVirtualJoystickRender(pContext, pTarget) == XUI_OK &&
		__xuiVirtualJoystickSameRect(tWorld, xuiWidgetGetWorldRect(pJoystick)),
		"render padding-only change at fixed joystick bounds");
	tBase = xuiVirtualJoystickGetBaseRect(pJoystick);
	iCenterX = (int)tWorld.fX + 91;
	iCenterY = (int)tWorld.fY + 92;
	XUI_TEST_EXPECT(tBase.fX + tBase.fW * 0.5f == 91 && tBase.fY + tBase.fH * 0.5f == 92,
		"asymmetric padding moves the rendered center of the warmed joystick");
	g_xuiVirtualJoystickRenderCount = 0;
	XUI_TEST_CHECK(__xuiVirtualJoystickRender(pContext, pTarget) == XUI_OK &&
		g_xuiVirtualJoystickRenderCount == 0, "static padded joystick does not re-record paint");
	XUI_TEST_CHECK(xuiInputPointerDownEx(pContext, 9, XUI_POINTER_TYPE_TOUCH, iCenterX, iCenterY,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 9, XUI_POINTER_TYPE_TOUCH) == pJoystick &&
		xuiVirtualJoystickGetState(pJoystick, &tJoyState) == XUI_OK && tJoyState.bActive &&
		tJoyState.fX == 0.0f && tJoyState.fY == 0.0f,
		"rendered center is neutral but keeps touch active");
	XUI_TEST_CHECK(xuiInputPointerMoveEx(pContext, 9, XUI_POINTER_TYPE_TOUCH,
		iCenterX + 24, iCenterY - 12, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiVirtualJoystickGetState(pJoystick, &tJoyState) == XUI_OK &&
		__xuiVirtualJoystickNear(tJoyState.fX, 24.0f / 47.0f) &&
		__xuiVirtualJoystickNear(tJoyState.fY, -12.0f / 47.0f),
		"world coordinates map to the padded center and knob travel");
	XUI_TEST_CHECK(xuiInputPointerMoveEx(pContext, 9, XUI_POINTER_TYPE_TOUCH,
		iCenterX + 100, iCenterY - 100, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiVirtualJoystickGetState(pJoystick, &tJoyState) == XUI_OK &&
		__xuiVirtualJoystickNear(tJoyState.fX, 0.7071f) &&
		__xuiVirtualJoystickNear(tJoyState.fY, -0.7071f) && tJoyState.fMagnitude == 1.0f,
		"captured drag outside the widget retains direction and clamps magnitude");
	XUI_TEST_CHECK(xuiInputPointerMoveEx(pContext, 9, XUI_POINTER_TYPE_TOUCH,
		iCenterX - 10000, iCenterY + 1, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		__xuiVirtualJoystickRender(pContext, pTarget) == XUI_OK &&
		xuiVirtualJoystickGetState(pJoystick, &tJoyState) == XUI_OK &&
		tJoyState.fMagnitude == 1.0f && tJoyState.fX < -0.99f &&
		tJoyState.fY > 0 && tJoyState.fAngle > 3.14f,
		"leftward saturated vector starts just below positive pi");
	g_xuiVirtualJoystickRenderCount = 0;
	iChanged = 0;
	for ( int i = 0; i < 8; i++ ) {
		XUI_TEST_CHECK(xuiInputPointerMoveEx(pContext, 9, XUI_POINTER_TYPE_TOUCH,
			iCenterX - 10000, iCenterY + ((i & 1) ? 1 : -1), XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK &&
			__xuiVirtualJoystickRender(pContext, pTarget) == XUI_OK, "sample across the angle wrap");
	}
	XUI_TEST_EXPECT(iChanged == 0 && g_xuiVirtualJoystickRenderCount == 0,
		"sub-threshold angle wrapping does not notify or rebuild the cache");
	XUI_TEST_CHECK(xuiInputPointerMoveEx(pContext, 9, XUI_POINTER_TYPE_TOUCH,
		iCenterX - 10000, iCenterY - 40, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiVirtualJoystickGetState(pJoystick, &tJoyState) == XUI_OK &&
		tJoyState.fMagnitude == 1.0f && tJoyState.fY < -0.003f && tJoyState.fAngle < -3.13f,
		"meaningful movement across the wrap still reports the new direction");
	XUI_TEST_CHECK(xuiInputPointerUpEx(pContext, 9, XUI_POINTER_TYPE_TOUCH, iCenterX + 100, iCenterY - 100,
		XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiInputPointerDownEx(pContext, 9, XUI_POINTER_TYPE_TOUCH, iCenterX - 30, iCenterY,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 9, XUI_POINTER_TYPE_TOUCH) == pJoystick &&
		xuiVirtualJoystickGetState(pJoystick, &tJoyState) == XUI_OK,
		"release and press again with the same touch id in one dispatch");
	XUI_TEST_EXPECT(tJoyState.bActive && tJoyState.iSource == XUI_VIRTUAL_JOYSTICK_SOURCE_POINTER &&
		tJoyState.iPointerId == 9 && tJoyState.iPointerType == XUI_POINTER_TYPE_TOUCH && tJoyState.fX < -0.6f,
		"queued loss of old capture does not cancel the new press");
	XUI_TEST_CHECK(xuiSetPointerCaptureEx(pContext, 9, XUI_POINTER_TYPE_PEN, pJoystick) == XUI_OK &&
		xuiInputPointerCancelEx(pContext, 9, XUI_POINTER_TYPE_PEN) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 9, XUI_POINTER_TYPE_PEN) == NULL &&
		xuiGetPointerCaptureEx(pContext, 9, XUI_POINTER_TYPE_TOUCH) == pJoystick,
		"same numeric pointer id with another type cannot clear touch capture");
	XUI_TEST_CHECK(xuiVirtualJoystickSetChannel(pJoystick, XUI_VIRTUAL_JOYSTICK_CHANNEL_UP, 1, 0.75f, 0) == XUI_OK &&
		xuiVirtualJoystickGetState(pJoystick, &tJoyState) == XUI_OK,
		"set channel while the touch owns capture");
	XUI_TEST_EXPECT(tJoyState.iSource == XUI_VIRTUAL_JOYSTICK_SOURCE_POINTER,
		"channel updates stay latent until the active touch ends");
	XUI_TEST_CHECK(xuiInputPointerCancelEx(pContext, 9, XUI_POINTER_TYPE_TOUCH) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 9, XUI_POINTER_TYPE_TOUCH) == NULL &&
		xuiVirtualJoystickGetState(pJoystick, &tJoyState) == XUI_OK &&
		tJoyState.iSource == XUI_VIRTUAL_JOYSTICK_SOURCE_CHANNEL && tJoyState.fY == -0.75f,
		"real capture loss restores the held channel");
	XUI_TEST_CHECK(xuiVirtualJoystickReset(pJoystick, 0) == XUI_OK &&
		xuiWidgetSetPadding(pJoystick, (xui_thickness_t){0}) == XUI_OK,
		"restore joystick after batched touch test");
	{
		xui_rect_t tOriginalRect = xuiWidgetGetRect(pJoystick);
		xui_rect_t tContent;

		XUI_TEST_CHECK(xuiWidgetSetRect(pJoystick, (xui_rect_t){tOriginalRect.fX, tOriginalRect.fY, 80, 64}) == XUI_OK &&
			xuiWidgetSetPadding(pJoystick, (xui_thickness_t){6, 8, 10, 8}) == XUI_OK &&
			__xuiVirtualJoystickRender(pContext, pTarget) == XUI_OK, "render constrained padded joystick");
		tContent = xuiWidgetGetContentRect(pJoystick);
		tBase = xuiVirtualJoystickGetBaseRect(pJoystick);
		tKnob = xuiVirtualJoystickGetKnobRect(pJoystick);
		tWorld = xuiWidgetGetWorldRect(pJoystick);
		iCenterX = (int)(tWorld.fX + tContent.fX + tContent.fW * 0.5f);
		iCenterY = (int)(tWorld.fY + tContent.fY + tContent.fH * 0.5f);
		XUI_TEST_EXPECT(tContent.fW == 64 && tContent.fH == 48 &&
			tBase.fX == tContent.fX + 8 && tBase.fY == tContent.fY && tBase.fW == 48 && tBase.fH == 48 &&
			tKnob.fW == 16 && tKnob.fH == 16,
			"base and knob fit the smaller padded content proportionally");
		XUI_TEST_CHECK(xuiInputPointerDownEx(pContext, 11, XUI_POINTER_TYPE_TOUCH, iCenterX, iCenterY,
			XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK &&
			xuiInputPointerMoveEx(pContext, 11, XUI_POINTER_TYPE_TOUCH, iCenterX + 16, iCenterY,
				XUI_POINTER_BUTTON_LEFT) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK &&
			xuiVirtualJoystickGetState(pJoystick, &tJoyState) == XUI_OK &&
			__xuiVirtualJoystickRender(pContext, pTarget) == XUI_OK, "move inside constrained content");
		tKnob = xuiVirtualJoystickGetKnobRect(pJoystick);
		XUI_TEST_EXPECT(tJoyState.fX == 1.0f && tJoyState.fY == 0.0f &&
			tKnob.fX + tKnob.fW == tBase.fX + tBase.fW,
			"fitted travel reaches full output with the knob at the visible rim");
		XUI_TEST_CHECK(xuiInputPointerCancelEx(pContext, 11, XUI_POINTER_TYPE_TOUCH) == XUI_OK &&
			xuiDispatchPendingEvents(pContext) == XUI_OK &&
			xuiWidgetSetPadding(pJoystick, (xui_thickness_t){0}) == XUI_OK &&
			xuiWidgetSetRect(pJoystick, tOriginalRect) == XUI_OK, "restore layout after constrained joystick");
	}

	iRet = xuiVirtualJoystickSetMetrics(pJoystick, 64.0f, 44.0f, 0.10f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set metrics");
	xuiWidgetClearDirty(pJoystick, XUI_WIDGET_DIRTY_LAYOUT |
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	iRet = xuiVirtualJoystickSetMetrics(pJoystick, 64.0f, 45.0f, 0.11f);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		(xuiWidgetGetDirtyFlags(pJoystick) & XUI_WIDGET_DIRTY_LAYOUT) == 0u &&
		(xuiWidgetGetDirtyFlags(pJoystick) & XUI_WIDGET_DIRTY_CACHE) != 0u,
		"knob and deadzone metrics invalidate paint without relayout");
	XUI_TEST_CHECK(xuiVirtualJoystickSetMetrics(pJoystick, 64.0f, 44.0f, 0.10f) == XUI_OK,
		"restore paint-only metrics");
	xuiWidgetClearDirty(pJoystick, XUI_WIDGET_DIRTY_LAYOUT |
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	XUI_TEST_CHECK(xuiVirtualJoystickSetMetrics(pJoystick, 65.0f, 44.0f, 0.10f) == XUI_OK &&
		(xuiWidgetGetDirtyFlags(pJoystick) & XUI_WIDGET_DIRTY_LAYOUT) != 0u,
		"radius metric still invalidates layout");
	XUI_TEST_CHECK(xuiVirtualJoystickSetMetrics(pJoystick, 64.0f, 44.0f, 0.10f) == XUI_OK,
		"restore layout metric");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "prepare before idempotence");
	iDirtyFlags = xuiWidgetGetDirtyFlags(pJoystick);
	iRet = xuiVirtualJoystickSetMetrics(pJoystick, 64.0f, 44.0f, 0.10f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiWidgetGetDirtyFlags(pJoystick) == iDirtyFlags,
		"same metrics are idempotent");
	iRet = xuiVirtualJoystickUseBuiltinAtlas(pJoystick, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiVirtualJoystickGetUseBuiltinAtlas(pJoystick) == 0, "disable atlas");
	iRet = xuiVirtualJoystickSetColors(pJoystick, XUI_COLOR_RGBA(30, 40, 52, 130), XUI_COLOR_RGBA(40, 120, 210, 180), XUI_COLOR_RGBA(230, 238, 248, 240), XUI_COLOR_RGBA(255, 255, 255, 255), XUI_COLOR_RGBA(72, 154, 255, 120), XUI_COLOR_RGBA(72, 154, 255, 180), XUI_COLOR_RGBA(150, 160, 170, 120));
	XUI_TEST_CHECK(iRet == XUI_OK, "set colors");
	iRet = __xuiVirtualJoystickRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "fallback render");
	iRet = xuiTestSurfaceCreate(&tState, &pCustomSurface, 16, 16,
		XUI_SURFACE_USAGE_TARGET);
	XUI_TEST_CHECK(iRet == XUI_OK && pCustomSurface != NULL,
		"custom joystick surface create");
	XUI_TEST_CHECK(xuiWidgetSetPadding(pJoystick, (xui_thickness_t){4, 6, 16, 10}) == XUI_OK &&
		xuiVirtualJoystickSetSurface(pJoystick,
		XUI_VIRTUAL_JOYSTICK_PART_BASE, pCustomSurface,
		(xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f}) == XUI_OK &&
		xuiVirtualJoystickSetSurface(pJoystick,
			XUI_VIRTUAL_JOYSTICK_PART_KNOB, pCustomSurface,
			(xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f}) == XUI_OK &&
		xuiVirtualJoystickSetValue(pJoystick, 0.5f, 0.0f, 0) == XUI_OK,
		"set normal custom surfaces for active state");
	XUI_TEST_CHECK(__xuiVirtualJoystickRender(pContext, pTarget) == XUI_OK,
		"prime active custom surface cache");
	pCache = xuiWidgetGetCacheSurface(pJoystick, xuiWidgetGetStateId(pJoystick));
	XUI_TEST_CHECK(pCache != NULL, "active custom surface cache");
	xuiTestSurfaceReset(pCache);
	XUI_TEST_CHECK(xuiWidgetInvalidate(pJoystick,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER) == XUI_OK &&
		__xuiVirtualJoystickRender(pContext, pTarget) == XUI_OK,
		"render active custom surface fallback");
	tLastSrc = xuiTestSurfaceGetLastSrc(pCache);
	XUI_TEST_CHECK(tLastSrc.fX == 0.0f && tLastSrc.fY == 0.0f &&
		tLastSrc.fW == 16.0f && tLastSrc.fH == 16.0f,
		"active state reuses normal custom surface and resolves full source rect");
	XUI_TEST_CHECK(xuiRenderPrepare(pContext) == XUI_OK &&
		__xuiVirtualJoystickRender(pContext, pTarget) == XUI_OK,
		"prepare borrowed joystick surface dependency");
	xuiWidgetClearDirty(pJoystick, XUI_WIDGET_DIRTY_ALL);
	xuiWidgetClearDirty(pRoot, XUI_WIDGET_DIRTY_ALL);
	g_xuiVirtualJoystickRenderCount = 0;
	XUI_TEST_CHECK(xuiRenderPrepare(pContext) == XUI_OK &&
		g_xuiVirtualJoystickRenderCount == 0,
		"unchanged borrowed joystick surface reuses cache");
	iRet = tState.hooks.surfaceUpdateRGBA(&tState.hooks, pCustomSurface,
		(xui_rect_i_t){0, 0, 1, 1}, NULL, 0);
	if ( iRet == XUI_OK ) iRet = __xuiVirtualJoystickRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK && g_xuiVirtualJoystickRenderCount > 0,
		"borrowed joystick surface generation rebuilds cache");
	iFailed |= !__xuiVirtualJoystickTestWarmSurfacePadding(pContext, pJoystick, pTarget);

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.onChange = __xuiVirtualJoystickDestroyOnChange;
	tDesc.pChangeUser = &iDestroyChanges;
	iRet = xuiVirtualJoystickCreate(pContext, &pLifecycleJoystick, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pLifecycleJoystick != NULL, "lifecycle joystick create");
	iRet = xuiWidgetAddChild(pRoot, pLifecycleJoystick);
	XUI_TEST_CHECK(iRet == XUI_OK, "lifecycle joystick add");
	iRet = xuiVirtualJoystickSetValue(pLifecycleJoystick, 0.5f, 0.0f, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && iDestroyChanges == 1 &&
		xuiVirtualJoystickGetChangeCount(pLifecycleJoystick) == 0,
		"change callback may destroy joystick");
	pLifecycleJoystick = NULL;

cleanup:
	if ( pTarget != NULL ) {
		tState.hooks.surfaceDestroy(&tState.hooks, pTarget);
	}
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	if ( pCustomSurface != NULL ) {
		tState.hooks.surfaceDestroy(&tState.hooks, pCustomSurface);
	}
	if ( iFailed ) {
		return 1;
	}
	printf("xui_virtual_joystick_test passed\n");
	return 0;
}
