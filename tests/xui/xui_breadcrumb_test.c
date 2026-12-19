#include "xui.h"
#include "xui_test_recorder.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_breadcrumb_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

typedef struct xui_breadcrumb_test_events_t {
	int iClickCount;
	int iLastIndex;
	int iLastValue;
	int iContextCount;
} xui_breadcrumb_test_events_t;

typedef struct xui_breadcrumb_destroy_test_t {
	xui_widget pVictim;
	int iDestroyCount;
} xui_breadcrumb_destroy_test_t;

static xui_style_value_t __xuiBreadcrumbTestStyleFloat(float fValue)
{
	xui_style_value_t tValue;

	memset(&tValue, 0, sizeof(tValue));
	tValue.iSize = sizeof(tValue);
	tValue.iType = XUI_STYLE_VALUE_FLOAT;
	tValue.fFloat = fValue;
	return tValue;
}

static xui_style_property_t __xuiBreadcrumbTestStyleProperty(const char* sName, xui_style_value_t tValue)
{
	xui_style_property_t tProperty;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	tProperty.sName = sName;
	tProperty.tValue = tValue;
	return tProperty;
}

static void __xuiBreadcrumbTestClick(xui_widget pWidget, int iIndex, int iValue, void* pUser)
{
	xui_breadcrumb_test_events_t* pEvents = (xui_breadcrumb_test_events_t*)pUser;

	(void)pWidget;
	if ( pEvents == NULL ) return;
	pEvents->iClickCount++;
	pEvents->iLastIndex = iIndex;
	pEvents->iLastValue = iValue;
}

static int __xuiBreadcrumbTestContext(xui_widget pWidget, int iIndex, int iValue,
	float fX, float fY, void* pUser)
{
	xui_breadcrumb_test_events_t* pEvents = (xui_breadcrumb_test_events_t*)pUser;

	(void)pWidget;
	(void)iIndex;
	(void)iValue;
	(void)fX;
	(void)fY;
	if ( pEvents != NULL ) pEvents->iContextCount++;
	return XUI_OK;
}

static void __xuiBreadcrumbTestDestroyClick(xui_widget pWidget, int iIndex, int iValue, void* pUser)
{
	xui_breadcrumb_destroy_test_t* pState = (xui_breadcrumb_destroy_test_t*)pUser;

	(void)iIndex;
	(void)iValue;
	if ( pState == NULL ) return;
	pState->iDestroyCount++;
	pState->pVictim = NULL;
	xuiWidgetDestroy(pWidget);
}

static int __xuiBreadcrumbTestDestroyOnBlur(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_breadcrumb_destroy_test_t* pState = (xui_breadcrumb_destroy_test_t*)pUser;
	xui_widget pVictim;

	(void)pWidget;
	if ( pState == NULL || pEvent == NULL || pEvent->iType != XUI_EVENT_BLUR || pState->pVictim == NULL ) {
		return XUI_OK;
	}
	pVictim = pState->pVictim;
	pState->pVictim = NULL;
	pState->iDestroyCount++;
	xuiWidgetDestroy(pVictim);
	return XUI_OK;
}

static int __xuiBreadcrumbTestClickAt(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = xuiInputPointerMove(pContext, fX, fY, 0);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInputPointerDown(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInputPointerUp(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiBreadcrumbTestPressAt(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = xuiInputPointerMove(pContext, fX, fY, 0);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInputPointerDown(pContext, fX, fY,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiBreadcrumbTestReleaseAt(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = xuiInputPointerUp(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiBreadcrumbTestSetItemsOomPreserves(xui_widget pBreadcrumb)
{
	xallocationbudget* pBudget = NULL;
	xallocationscope tScope;
	xui_breadcrumb_item_t arrReplacement[2] = {
		{"Replacement", 1, 1}, {"Other", 1, 2}
	};
	int iRet;

	if ( pBreadcrumb == NULL ) return 0;
	memset(&tScope, 0, sizeof(tScope));
	if ( !xrtAllocationBudgetCreate(1u, &pBudget) ) return 0;
	if ( !xrtAllocationBudgetEnter(pBudget, &tScope) ) {
		xrtAllocationBudgetFree(pBudget);
		return 0;
	}
	iRet = xuiBreadcrumbSetItems(pBreadcrumb, arrReplacement, 2);
	(void)xrtAllocationBudgetLeave(&tScope);
	xrtAllocationBudgetFree(pBudget);
	return iRet == XUI_ERROR_OUT_OF_MEMORY && xuiBreadcrumbGetItemCount(pBreadcrumb) == 3 &&
		strcmp(xuiBreadcrumbGetItemText(pBreadcrumb, 0), "Workspace") == 0;
}

typedef struct breadcrumb_popup_test_t {
	xui_widget pPopup;
	int iCalls;
	int iIndex;
	int iValue;
	float fX;
	float fY;
} breadcrumb_popup_test_t;

static int breadcrumb_open_popup(xui_widget pWidget, int iIndex, int iValue,
	float fX, float fY, void* pUser)
{
	breadcrumb_popup_test_t* pState = pUser;
	int iRet;
	(void)pWidget;
	pState->iCalls++;
	pState->iIndex = iIndex;
	pState->iValue = iValue;
	pState->fX = fX;
	pState->fY = fY;
	iRet = xuiPopupSetAnchorRect(pState->pPopup, (xui_rect_t){fX, fY, 1, 1});
	if ( iRet == XUI_OK ) iRet = xuiPopupSetOpen(pState->pPopup, 1);
	return iRet == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
}

#define BREADCRUMB_REGRESSION(expr, msg) do { \
	if ( !(expr) ) { printf("breadcrumb regression failed: %s\n", (msg)); iFailed = 1; } \
} while ( 0 )

static xui_rect_t breadcrumb_replace_on_focus(xui_widget pWidget, void* pUser)
{
	int* pArmed = pUser;
	if ( *pArmed ) {
		*pArmed = 0;
		(void)xuiBreadcrumbSetItem(pWidget, 0, "First long label", 1, 44);
	}
	return xuiWidgetGetWorldRect(pWidget);
}

static xui_text_measure_proc g_onBreadcrumbMeasure;

static int breadcrumb_invalid_measure(xui_test_hooks pGroup, const xui_text_item_t* pText, xui_vec2_t* pSize)
{
	if ( strcmp(pText->sText, "Bad metrics") != 0 ) return g_onBreadcrumbMeasure(pGroup, pText, pSize);
	*pSize = (xui_vec2_t){NAN, INFINITY};
	return XUI_OK;
}

static bool breadcrumb_owner_count(const void* pRaw, size_t* pCount)
{
	*pCount = *(const size_t*)pRaw;
	return true;
}

static bool breadcrumb_owner_trace(const void* pRaw, xrtownershipvisitor onVisit, void* pUser)
{
	(void)pRaw;
	(void)onVisit;
	(void)pUser;
	return true;
}

static bool breadcrumb_owner_hold(const void* pRaw)
{
	++*(size_t*)pRaw;
	return true;
}

static bool breadcrumb_owner_drop(const void* pRaw)
{
	--*(size_t*)pRaw;
	return true;
}

static int breadcrumb_icon_finalize(xui_resource_group pGroup, void* pPayload)
{
	(void)pGroup;
	++**(int**)pPayload;
	return XUI_OK;
}

static int breadcrumb_owned_separator_regression(void)
{
	static const xrtownershipops tOps = {breadcrumb_owner_count, breadcrumb_owner_trace};
	size_t iRefs = 1;
	xui_callback_owner_t tOwner = {{&iRefs, &tOps}, breadcrumb_owner_hold, breadcrumb_owner_drop};
	xui_test_recorder_t tBackend;
	xui_context_desc_t tOptions = {.iSize=sizeof(tOptions), .iSystemFontPolicy=XUI_SYSTEM_FONT_DISABLED};
	xui_resource_group pGroup = NULL;
	xui_context pContext = NULL;
	xui_widget pTrail = NULL;
	xui_surface pIcon = NULL;
	void* pPayload;
	int iDrops = 0, iFailed = 0, bPublished = 0, bCallerReleased = 0;

	xuiTestRecorderInit(&tBackend);
	XUI_TEST_CHECK(xuiTestGroupCreate(&tBackend.hooks, &tOwner, &pGroup) == XUI_OK &&
		xuiTestGroupContext(pGroup, &tOptions, &pContext) == XUI_OK &&
		xuiBreadcrumbCreate(pContext, &pTrail, NULL) == XUI_OK, "create owned breadcrumb context");
	XUI_TEST_CHECK(xuiSurfaceCreateOwned(pGroup, sizeof(int*), breadcrumb_icon_finalize, &pIcon, &pPayload) ==
		XUI_OK, "create owned breadcrumb separator surface");
	*(int**)pPayload = &iDrops;
	XUI_TEST_CHECK(xuiBreadcrumbSetSeparatorIcon(pTrail, pIcon, (xui_rect_t){0, 0, 12, 12}, 12) == XUI_OK,
		"retain separator surface in breadcrumb");
	bPublished = 1;
	XUI_TEST_CHECK(xuiSurfaceReleaseChecked(pIcon) == XUI_OK, "release caller separator reference");
	bCallerReleased = 1;
	XUI_TEST_CHECK(iDrops == 0, "separator only retained by breadcrumb slot");
	XUI_TEST_CHECK(xuiBreadcrumbSetSeparator(pTrail, ">") == XUI_OK &&
		xuiBreadcrumbGetSeparatorIcon(pTrail) == NULL && strcmp(xuiBreadcrumbGetSeparator(pTrail), ">") == 0,
		"switch owned icon separator to text");
	BREADCRUMB_REGRESSION(iDrops == 1, "switch to text retires the owned separator exactly once");

cleanup:
	if ( pTrail != NULL ) xuiWidgetDestroy(pTrail);
	if ( pContext != NULL ) xuiDestroy(pContext);
	if ( pIcon != NULL && (!bCallerReleased || (bPublished && iDrops == 0)) ) {
		(void)xuiSurfaceReleaseChecked(pIcon);
	}
	if ( pGroup != NULL ) (void)xuiInternalGroupReleaseChecked(pGroup);
	return iFailed;
}

static int breadcrumb_desktop_regressions(xui_context pContext, xui_widget pRoot,
	xui_test_recorder_t* pGroup, xui_surface pTarget, const xui_rect_i_t* pDamage)
{
	xui_widget pClip = NULL, pTrail = NULL, pBlur = NULL;
	breadcrumb_popup_test_t tPopup = {0};
	xui_breadcrumb_test_events_t tClick = {0};
	xui_breadcrumb_item_t arrItems[] = {{"First long label", 1, 11}, {"Second", 1, 22}};
	xui_breadcrumb_desc_t tDesc = {.iSize=sizeof(tDesc), .pItems=arrItems, .iItemCount=2};
	xui_popup_desc_t tPopupDesc = {.iSize=sizeof(tPopupDesc), .bModal=1,
		.fContentWidth=90, .fContentHeight=42};
	xui_accessible_node_t tNode = {.iSize=sizeof(tNode)};
	xui_event_t tDown = {.iSize=sizeof(tDown), .iType=XUI_EVENT_POINTER_DOWN,
		.iButton=XUI_POINTER_BUTTON_LEFT, .iButtons=XUI_POINTER_BUTTON_LEFT,
		.iPointerType=XUI_POINTER_TYPE_MOUSE, .iPointerId=XUI_POINTER_ID_MOUSE, .fX=345, .fY=108};
	xui_event_t tUp;
	xui_layout_t tLayout;
	xui_vec2_t tSize;
	xui_rect_t tItem;
	uint32_t iFlags;
	int iFailed = 0, iMeasures, iClicks, iCalls, iRet, bReplaceOnFocus = 1;

	XUI_TEST_CHECK(xuiWidgetCreate(pContext, &pClip) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pClip) == XUI_OK &&
		xuiBreadcrumbCreate(pContext, &pTrail, &tDesc) == XUI_OK &&
		xuiWidgetAddChild(pClip, pTrail) == XUI_OK, "create desktop breadcrumb fixture");
	tLayout = xuiWidgetGetLayout(pClip);
	tLayout.iOverflow = XUI_OVERFLOW_HIDDEN;
	XUI_TEST_CHECK(xuiWidgetSetLayout(pClip, &tLayout) == XUI_OK &&
		xuiWidgetSetRect(pClip, (xui_rect_t){330, 95, 180, 70}) == XUI_OK &&
		xuiWidgetSetRect(pTrail, (xui_rect_t){0, 0, 175, 36}) == XUI_OK &&
		xuiBreadcrumbSetClick(pTrail, __xuiBreadcrumbTestClick, &tClick) == XUI_OK &&
		xuiSetFocusWidget(pContext, pTrail) == XUI_OK &&
		xuiRender(pContext, pTarget, pDamage, 1) == XUI_OK, "prepare desktop breadcrumb fixture");

	XUI_TEST_CHECK(xuiInputKeyDown(pContext, XUI_KEY_END, 0) == XUI_OK &&
		xuiInputKeyDown(pContext, XUI_KEY_SPACE, 0) == XUI_OK &&
		xuiBreadcrumbGetActiveIndex(pTrail) == 1 &&
		xuiWidgetSetRect(pTrail, (xui_rect_t){0, 0, 44, 36}) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK &&
		xuiInputKeyUp(pContext, XUI_KEY_SPACE, 0) == XUI_OK, "shrink between key down and up");
	BREADCRUMB_REGRESSION(tClick.iClickCount == 0 && xuiBreadcrumbGetActiveIndex(pTrail) == -1,
		"key release cannot activate a newly clipped item");
	XUI_TEST_CHECK(xuiRender(pContext, pTarget, pDamage, 1) == XUI_OK, "render narrow breadcrumb");
	{
		xui_surface pCache = xuiWidgetGetCacheSurface(pTrail, 0);
		BREADCRUMB_REGRESSION(pCache != NULL && strcmp(xuiTestSurfaceGetLastText(pCache), arrItems[0].sText) == 0 &&
			xuiTestSurfaceGetLastTextRect(pCache).fW == 44,
			"draw the clipped label only, without drawing hidden separator or second label");
	}
	iClicks = tClick.iClickCount;
	BREADCRUMB_REGRESSION(xuiInputKeyDown(pContext, XUI_KEY_ENTER, 0) == XUI_OK &&
		xuiInputKeyUp(pContext, XUI_KEY_ENTER, 0) == XUI_OK &&
		tClick.iClickCount == iClicks + 1 && tClick.iLastValue == 11,
		"activation recovers to a visible item without an extra arrow key");
	BREADCRUMB_REGRESSION(xuiInputKeyDownEx(pContext, XUI_KEY_ESCAPE, 0, &iFlags) == XUI_OK &&
		(iFlags & XUI_INPUT_RESULT_CONSUMED) == 0, "idle Escape is not swallowed");
	BREADCRUMB_REGRESSION(xuiInputKeyDown(pContext, XUI_KEY_ENTER, XUI_MOD_CTRL) == XUI_OK &&
		xuiInputKeyUpEx(pContext, XUI_KEY_ENTER, XUI_MOD_CTRL, &iFlags) == XUI_OK &&
		(iFlags & XUI_INPUT_RESULT_CONSUMED) == 0, "unhandled modified Enter release is not swallowed");

	XUI_TEST_CHECK(xuiWidgetSetRect(pTrail, (xui_rect_t){-18, -6, 175, 36}) == XUI_OK &&
		xuiWidgetSetRect(pClip, (xui_rect_t){330, 95, 70, 20}) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK, "clip by ancestor on three edges");
	BREADCRUMB_REGRESSION(xuiWidgetGetAccessibleNode(pTrail, 1, &tNode) == XUI_OK &&
		strcmp(tNode.sName, arrItems[0].sText) == 0 &&
		tNode.tBounds.fX == 330 && tNode.tBounds.fY == 95 && tNode.tBounds.fH == 20 &&
		tNode.tBounds.fX + tNode.tBounds.fW <= 400,
		"partial item reports visible world bounds and full accessible label");
	tNode = (xui_accessible_node_t){.iSize=sizeof(tNode)};
	BREADCRUMB_REGRESSION(xuiWidgetGetAccessibleNode(pTrail, 2, &tNode) == XUI_OK &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) && tNode.iActions == 0 &&
		xuiWidgetPerformAccessibleAction(pTrail, 3, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL) ==
			XUI_ERROR_INVALID_STATE, "ancestor-clipped item is offscreen and cannot activate");
	iClicks = tClick.iClickCount;
	XUI_TEST_CHECK(__xuiBreadcrumbTestPressAt(pContext, 335, 102) == XUI_OK &&
		xuiGetPointerCapture(pContext) == pTrail &&
		__xuiBreadcrumbTestReleaseAt(pContext, 326, 102) == XUI_OK,
		"captured pointer reaches outside ancestor clip");
	BREADCRUMB_REGRESSION(tClick.iClickCount == iClicks, "capture release on hidden pixels is not a click");

	tPopupDesc.pOwner = pTrail;
	XUI_TEST_CHECK(xuiPopupCreate(pContext, &tPopup.pPopup, &tPopupDesc) == XUI_OK &&
		xuiOverlayAttach(pContext, pTrail, tPopup.pPopup, XUI_LAYER_POPUP, 0) == XUI_OK &&
		xuiBreadcrumbSetContextMenu(pTrail, breadcrumb_open_popup, &tPopup) == XUI_OK,
		"set actual popup as breadcrumb context callback");
	BREADCRUMB_REGRESSION(xuiInputKeyDown(pContext, XUI_KEY_CONTEXT_MENU, 0) == XUI_OK &&
		tPopup.iCalls == 1 && tPopup.iIndex == 0 && tPopup.iValue == 11 &&
		tPopup.fX == 330 && tPopup.fY == 115 && xuiPopupIsOpen(tPopup.pPopup),
		"Menu key opens popup at visible item edge");
	BREADCRUMB_REGRESSION(xuiInputKeyDown(pContext, XUI_KEY_ESCAPE, 0) == XUI_OK &&
		!xuiPopupIsOpen(tPopup.pPopup) && xuiGetFocusWidget(pContext) == pTrail,
		"Escape closes callback popup and restores breadcrumb focus");
	iCalls = tPopup.iCalls;
	BREADCRUMB_REGRESSION(xuiInputKeyDown(pContext, XUI_KEY_F10, XUI_MOD_SHIFT) == XUI_OK &&
		tPopup.iCalls == iCalls + 1 && tPopup.iIndex == 0 && xuiPopupIsOpen(tPopup.pPopup),
		"Shift+F10 opens the same context popup once");
	(void)xuiPopupSetOpen(tPopup.pPopup, 0);
	iCalls = tPopup.iCalls;
	XUI_TEST_CHECK(xuiInputPointerDown(pContext, 342, 104, XUI_POINTER_BUTTON_RIGHT,
		XUI_POINTER_BUTTON_RIGHT) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiInputPointerUp(pContext, 342, 104, XUI_POINTER_BUTTON_RIGHT, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK, "right-click context dispatch");
	BREADCRUMB_REGRESSION(tPopup.iCalls == iCalls + 1 && tPopup.iIndex == 0 &&
		tPopup.fX == 342 && tPopup.fY == 104 && xuiPopupIsOpen(tPopup.pPopup),
		"pointer popup uses pointer coordinates, not keyboard anchor");
	(void)xuiPopupSetOpen(tPopup.pPopup, 0);

	XUI_TEST_CHECK(xuiWidgetSetRect(pClip, (xui_rect_t){330, 95, 180, 70}) == XUI_OK &&
		xuiWidgetSetRect(pTrail, (xui_rect_t){0, 0, 175, 36}) == XUI_OK &&
		xuiRender(pContext, pTarget, pDamage, 1) == XUI_OK, "restore desktop breadcrumb width");
	iMeasures = xuiTestRecorderGetTextMeasureCount(pGroup);
	XUI_TEST_CHECK(xuiBreadcrumbSetItem(pTrail, 0, arrItems[0].sText, 1, 33) == XUI_OK &&
		xuiRender(pContext, pTarget, pDamage, 1) == XUI_OK, "change only item value");
	BREADCRUMB_REGRESSION(xuiTestRecorderGetTextMeasureCount(pGroup) == iMeasures,
		"changing only item metadata does not remeasure its text");
	XUI_TEST_CHECK(xuiWidgetCreate(pContext, &pBlur) == XUI_OK &&
		xuiWidgetAddChild(pClip, pBlur) == XUI_OK && xuiWidgetSetFocusable(pBlur, 1) == XUI_OK &&
		xuiSetFocusWidget(pContext, pBlur) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiWidgetSetImeMode(pTrail, XUI_IME_ENABLED) == XUI_OK &&
		xuiWidgetSetImeCandidateRect(pTrail, breadcrumb_replace_on_focus, &bReplaceOnFocus) == XUI_OK,
		"focus another widget before reentrant item replacement");
	iClicks = tClick.iClickCount;
	tDown.pTarget = pTrail;
	tUp = tDown;
	tUp.iType = XUI_EVENT_POINTER_UP;
	tUp.iButtons = 0;
	XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tDown) >= 0 && xuiDispatchEvent(pContext, &tUp) >= 0 &&
		xuiBreadcrumbGetItemValue(pTrail, 0) == 44, "focus synchronously replaces the pressed item");
	BREADCRUMB_REGRESSION(tClick.iClickCount == iClicks, "focus callback cannot transfer a press to replacement item");
	iClicks = tClick.iClickCount;
	BREADCRUMB_REGRESSION(xuiDispatchEvent(pContext, &tDown) >= 0 && xuiDispatchEvent(pContext, &tUp) >= 0 &&
		tClick.iClickCount == iClicks + 1 && tClick.iLastValue == 44,
		"a fresh press can activate the replacement item");
	XUI_TEST_CHECK(xuiBreadcrumbSetItem(pTrail, 0, "A", 1, 33) == XUI_OK,
		"replace the first label without rendering");
	tItem = xuiBreadcrumbGetItemRect(pTrail, 1);
	BREADCRUMB_REGRESSION(tItem.fX > 0 && tItem.fX < 50,
		"geometry getter sees updated item layout without requiring a paint");
	XUI_TEST_CHECK(xuiBreadcrumbSetItems(pTrail, arrItems, 1) == XUI_OK &&
		xuiBreadcrumbSetSeparatorIcon(pTrail, pTarget, (xui_rect_t){0}, 100) == XUI_OK &&
		xuiWidgetMeasureContent(pTrail, (xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED},
		&tSize) == XUI_OK, "measure single item with configured separator");
	BREADCRUMB_REGRESSION(tSize.fY == 32, "undrawn separator does not inflate single-item height");
	XUI_TEST_CHECK(xuiBreadcrumbSetItem(pTrail, 0, "Bad metrics", 1, 99) == XUI_OK &&
		xuiBreadcrumbSetSeparator(pTrail, "/") == XUI_OK, "set up invalid measurement test");
	iRet = xuiWidgetMeasureContent(pTrail, (xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tSize);
	BREADCRUMB_REGRESSION(iRet == XUI_OK && tSize.fX == 88 && tSize.fY == 32,
		"non-finite group measurement falls back for both width and height");

cleanup:
	if ( tPopup.pPopup != NULL ) xuiWidgetDestroy(tPopup.pPopup);
	if ( pClip != NULL ) xuiWidgetDestroy(pClip);
	return iFailed;
}

static int breadcrumb_overflow_navigation(xui_context pContext, xui_widget pRoot)
{
	const uint32_t iRingColor = XUI_COLOR_RGBA(18, 52, 86, 255);
	xui_breadcrumb_item_t arrItems[] = {{"First", 1, 11}, {"Second", 1, 22}, {"Third", 1, 33}};
	xui_breadcrumb_desc_t tDesc = {.iSize=sizeof(tDesc), .pItems=arrItems, .iItemCount=3,
		.iActiveTextColor=iRingColor};
	xui_breadcrumb_test_events_t tClick = {0};
	xui_accessible_node_t tNode = {.iSize=sizeof(tNode)};
	xui_widget pClip = NULL, pTrail = NULL;
	xui_layout_t tLayout;
	xui_rect_t tFirst, tSecond, tThird;
	xui_surface pCache;
	int iFailed = 0;

	XUI_TEST_CHECK(xuiWidgetCreate(pContext, &pClip) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pClip) == XUI_OK &&
		xuiBreadcrumbCreate(pContext, &pTrail, &tDesc) == XUI_OK &&
		xuiWidgetAddChild(pClip, pTrail) == XUI_OK, "create overflow navigation fixture");
	tLayout = xuiWidgetGetLayout(pClip);
	tLayout.iOverflow = XUI_OVERFLOW_CLIP;
	XUI_TEST_CHECK(xuiWidgetSetLayout(pClip, &tLayout) == XUI_OK &&
		xuiWidgetSetRect(pClip, (xui_rect_t){330, 95, 240, 36}) == XUI_OK &&
		xuiWidgetSetRect(pTrail, (xui_rect_t){0, 0, 240, 36}) == XUI_OK &&
		xuiBreadcrumbSetClick(pTrail, __xuiBreadcrumbTestClick, &tClick) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK && xuiSetFocusWidget(pContext, pTrail) == XUI_OK &&
		xuiInputKeyDown(pContext, XUI_KEY_END, 0) == XUI_OK, "focus last crumb before clipping");

	tFirst = xuiBreadcrumbGetItemRect(pTrail, 0);
	tSecond = xuiBreadcrumbGetItemRect(pTrail, 1);
	tThird = xuiBreadcrumbGetItemRect(pTrail, 2);
	XUI_TEST_CHECK(xuiRenderPrepare(pContext) == XUI_OK &&
		(pCache = xuiWidgetGetCacheSurface(pTrail, 0)) != NULL &&
		xuiTestSurfaceGetLastRectFillColorRect(pCache, iRingColor).fX == tThird.fX,
		"cache contains focus ring on the third crumb");
	XUI_TEST_CHECK(tSecond.fW > 4 && tThird.fX > tSecond.fX + 4 &&
		xuiWidgetSetRect(pClip, (xui_rect_t){330, 95, tSecond.fX + 4, 36}) == XUI_OK &&
		xuiRenderPrepare(pContext) == XUI_OK, "clip third crumb and leave four pixels of second");
	pCache = xuiWidgetGetCacheSurface(pTrail, 0);
	BREADCRUMB_REGRESSION(pCache != NULL && xuiTestSurfaceGetLastRectFillOrder(pCache, iRingColor) > 0 &&
		xuiTestSurfaceGetLastRectFillColorRect(pCache, iRingColor).fX == tFirst.fX,
		"ancestor-only clipping refreshes the cached ring on the fallback crumb");
	BREADCRUMB_REGRESSION(xuiWidgetGetAccessibleNode(pTrail, 1, &tNode) == XUI_OK &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_FOCUSED), "clipping falls back to the first visible crumb");
	tNode = (xui_accessible_node_t){.iSize=sizeof(tNode)};
	BREADCRUMB_REGRESSION(xuiWidgetGetAccessibleNode(pTrail, 2, &tNode) == XUI_OK &&
		tNode.tBounds.fW == 4, "partially clipped second crumb is still visible");
	XUI_TEST_CHECK(xuiWidgetSetRect(pClip, (xui_rect_t){330, 95, 240, 36}) == XUI_OK &&
		xuiRenderPrepare(pContext) == XUI_OK, "expand ancestor with no keyboard navigation");
	pCache = xuiWidgetGetCacheSurface(pTrail, 0);
	BREADCRUMB_REGRESSION(pCache != NULL &&
		xuiTestSurfaceGetLastRectFillColorRect(pCache, iRingColor).fX == tThird.fX,
		"ancestor expansion restores the cached ring on the original crumb");
	XUI_TEST_CHECK(xuiWidgetSetRect(pClip, (xui_rect_t){330, 95, tSecond.fX + 4, 36}) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK, "clip to exercise arrow navigation");
	BREADCRUMB_REGRESSION(xuiInputKeyDown(pContext, XUI_KEY_RIGHT, 0) == XUI_OK &&
		xuiInputKeyDown(pContext, XUI_KEY_ENTER, 0) == XUI_OK &&
		xuiInputKeyUp(pContext, XUI_KEY_ENTER, 0) == XUI_OK &&
		tClick.iClickCount == 1 && tClick.iLastValue == 22,
		"Right steps from the visible focus to the partially visible second crumb");

	XUI_TEST_CHECK(xuiWidgetSetRect(pClip, (xui_rect_t){330, 95, 240, 36}) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK && xuiInputKeyDown(pContext, XUI_KEY_END, 0) == XUI_OK &&
		xuiWidgetSetRect(pClip, (xui_rect_t){330, 95, tSecond.fX + 4, 36}) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK, "restore and clip last crumb again");
	BREADCRUMB_REGRESSION(xuiInputKeyDown(pContext, XUI_KEY_LEFT, 0) == XUI_OK &&
		xuiInputKeyDown(pContext, XUI_KEY_ENTER, 0) == XUI_OK &&
		xuiInputKeyUp(pContext, XUI_KEY_ENTER, 0) == XUI_OK &&
		tClick.iClickCount == 2 && tClick.iLastValue == 11,
		"Left does not jump forward from the first visible crumb");

cleanup:
	if ( pClip != NULL ) xuiWidgetDestroy(pClip);
	return iFailed;
}

typedef struct breadcrumb_nested_press_t {
	xui_event_t tDown;
	int bArmed;
	int iDispatch;
	xui_breadcrumb_test_events_t tClick;
	int iReplace;
} breadcrumb_nested_press_t;

static xui_rect_t breadcrumb_press_on_focus(xui_widget pWidget, void* pUser)
{
	breadcrumb_nested_press_t* pState = pUser;
	if ( pState->bArmed ) {
		pState->bArmed = 0;
		pState->iDispatch = xuiDispatchEvent(xuiWidgetGetContext(pWidget), &pState->tDown);
	}
	return xuiWidgetGetWorldRect(pWidget);
}

static void breadcrumb_replace_on_click(xui_widget pWidget, int iIndex, int iValue, void* pUser)
{
	breadcrumb_nested_press_t* pState = pUser;
	static const xui_breadcrumb_item_t tReplacement = {"New trail", 1, 99};
	__xuiBreadcrumbTestClick(pWidget, iIndex, iValue, &pState->tClick);
	if ( pState->tClick.iClickCount == 1 ) {
		pState->iReplace = xuiBreadcrumbSetItems(pWidget, &tReplacement, 1);
	}
}

static int breadcrumb_nested_press(xui_context pContext, xui_widget pRoot)
{
	xui_breadcrumb_item_t arrItems[] = {{"First", 1, 11}, {"Second", 1, 22}};
	xui_breadcrumb_desc_t tDesc = {.iSize=sizeof(tDesc), .pItems=arrItems, .iItemCount=2};
	xui_widget pTrail = NULL;
	breadcrumb_nested_press_t tState = {.bArmed=1, .iDispatch=-1, .iReplace=-1};
	xui_event_t tMouse = {.iSize=sizeof(tMouse), .iType=XUI_EVENT_POINTER_DOWN,
		.iButton=XUI_POINTER_BUTTON_LEFT, .iButtons=XUI_POINTER_BUTTON_LEFT,
		.iPointerId=XUI_POINTER_ID_MOUSE, .iPointerType=XUI_POINTER_TYPE_MOUSE, .fX=335, .fY=108};
	xui_rect_t tSecond;
	int iFailed = 0;

	XUI_TEST_CHECK(xuiBreadcrumbCreate(pContext, &pTrail, &tDesc) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pTrail) == XUI_OK &&
		xuiWidgetSetRect(pTrail, (xui_rect_t){330, 95, 220, 36}) == XUI_OK &&
		xuiBreadcrumbSetClick(pTrail, breadcrumb_replace_on_click, &tState) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK && xuiSetFocusWidget(pContext, NULL) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK, "prepare nested press fixture");
	tSecond = xuiBreadcrumbGetItemRect(pTrail, 1);
	tMouse.pTarget = pTrail;
	tState.tDown = tMouse;
	tState.tDown.iPointerId = 42;
	tState.tDown.iPointerType = XUI_POINTER_TYPE_TOUCH;
	tState.tDown.fX = 330 + tSecond.fX + 2;
	XUI_TEST_CHECK(xuiWidgetSetImeMode(pTrail, XUI_IME_ENABLED) == XUI_OK &&
		xuiWidgetSetImeCandidateRect(pTrail, breadcrumb_press_on_focus, &tState) == XUI_OK,
		"dispatch a touch press from the mouse press's focus callback");
	BREADCRUMB_REGRESSION(xuiDispatchEvent(pContext, &tMouse) >= 0 && tState.iDispatch >= 0,
		"outer press leaves the nested capture without reporting an error");
	XUI_TEST_CHECK(xuiGetPointerCaptureEx(pContext, 42, XUI_POINTER_TYPE_TOUCH) == pTrail &&
		xuiGetPointerCaptureEx(pContext, XUI_POINTER_ID_MOUSE, XUI_POINTER_TYPE_MOUSE) == NULL &&
		xuiBreadcrumbGetActiveIndex(pTrail) == 1, "only the nested touch owns the second crumb");
	tMouse.iType = XUI_EVENT_POINTER_UP;
	tMouse.iButtons = 0;
	BREADCRUMB_REGRESSION(xuiDispatchEvent(pContext, &tMouse) >= 0 && tState.tClick.iClickCount == 0 &&
		xuiBreadcrumbGetActiveIndex(pTrail) == 1 &&
		xuiGetPointerCaptureEx(pContext, 42, XUI_POINTER_TYPE_TOUCH) == pTrail,
		"unrelated mouse release neither activates nor cancels the touch");
	tState.tDown.iType = XUI_EVENT_POINTER_UP;
	tState.tDown.iButtons = 0;
	BREADCRUMB_REGRESSION(xuiDispatchEvent(pContext, &tState.tDown) >= 0 &&
		tState.tClick.iClickCount == 1 && tState.tClick.iLastIndex == 1 && tState.tClick.iLastValue == 22 &&
		xuiGetPointerCaptureEx(pContext, 42, XUI_POINTER_TYPE_TOUCH) == NULL &&
		xuiBreadcrumbGetActiveIndex(pTrail) == -1 && tState.iReplace == XUI_OK &&
		xuiBreadcrumbGetItemCount(pTrail) == 1, "owned release selects the original crumb and may replace all items");
	tMouse.iType = XUI_EVENT_POINTER_DOWN;
	tMouse.iButtons = XUI_POINTER_BUTTON_LEFT;
	BREADCRUMB_REGRESSION(xuiDispatchEvent(pContext, &tMouse) >= 0 &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && xuiBreadcrumbGetActiveIndex(pTrail) == 0,
		"queued loss for the old touch does not cancel a fresh mouse press");
	tMouse.iType = XUI_EVENT_POINTER_UP;
	tMouse.iButtons = 0;
	BREADCRUMB_REGRESSION(xuiDispatchEvent(pContext, &tMouse) >= 0 &&
		tState.tClick.iClickCount == 2 && tState.tClick.iLastValue == 99,
		"a fresh press can select the replacement crumb");

cleanup:
	if ( pTrail != NULL ) xuiWidgetDestroy(pTrail);
	return iFailed;
}

static int breadcrumb_queued_capture_loss(xui_context pContext, xui_widget pRoot)
{
	xui_breadcrumb_item_t tItem = {"Crumb", 1, 11};
	xui_breadcrumb_desc_t tDesc = {.iSize=sizeof(tDesc), .pItems=&tItem, .iItemCount=1};
	xui_breadcrumb_test_events_t tClick = {0};
	xui_widget pTrail = NULL;
	int iFailed = 0, iClicks;

	XUI_TEST_CHECK(xuiBreadcrumbCreate(pContext, &pTrail, &tDesc) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pTrail) == XUI_OK &&
		xuiWidgetSetRect(pTrail, (xui_rect_t){330, 95, 220, 36}) == XUI_OK &&
		xuiBreadcrumbSetClick(pTrail, __xuiBreadcrumbTestClick, &tClick) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK,
		"prepare queued capture loss fixture");
	XUI_TEST_CHECK(xuiInputPointerDown(pContext, 335, 108, XUI_POINTER_BUTTON_LEFT,
		XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiInputPointerUp(pContext, 335, 108, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiInputPointerDown(pContext, 335, 108, XUI_POINTER_BUTTON_LEFT,
			XUI_POINTER_BUTTON_LEFT) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK,
		"dispatch two mouse presses with the first release between them");
	BREADCRUMB_REGRESSION(tClick.iClickCount == 1 && xuiGetPointerCapture(pContext) == pTrail &&
		xuiBreadcrumbGetActiveIndex(pTrail) == 0, "old mouse capture loss does not cancel a newer mouse press");
	BREADCRUMB_REGRESSION(__xuiBreadcrumbTestReleaseAt(pContext, 335, 108) == XUI_OK &&
		tClick.iClickCount == 2 && xuiGetPointerCapture(pContext) == NULL,
		"newer mouse press selects and releases capture");

	iClicks = tClick.iClickCount;
	XUI_TEST_CHECK(__xuiBreadcrumbTestPressAt(pContext, 335, 108) == XUI_OK &&
		xuiGetPointerCapture(pContext) == pTrail && xuiSetPointerCapture(pContext, pRoot) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK, "steal breadcrumb capture");
	BREADCRUMB_REGRESSION(xuiBreadcrumbGetActiveIndex(pTrail) == -1 &&
		__xuiBreadcrumbTestReleaseAt(pContext, 335, 108) == XUI_OK && tClick.iClickCount == iClicks,
		"actual capture loss cancels the press");

cleanup:
	if ( pTrail != NULL ) xuiWidgetDestroy(pTrail);
	if ( xuiGetPointerCapture(pContext) == pRoot ) (void)xuiReleasePointerCapture(pContext, pRoot);
	return iFailed;
}

int main(void)
{
	xui_test_recorder_t tState;
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pBreadcrumb;
	xui_widget pInvalid;
	xui_surface pTarget;
	xui_surface pIcon;
	xui_font pFont;
	xui_breadcrumb_desc_t tDesc;
	xui_breadcrumb_item_t arrItems[3];
	xui_breadcrumb_test_events_t tEvents;
	xui_rect_i_t tFullRect;
	xui_rect_t tRect;
	xui_rect_t tWorld;
	xui_rect_t tOldRect;
	xui_vec2_t tIntrinsic;
	xui_vec2_t tMeasured;
	xui_event_t tEvent;
	xui_style_property_t tStyle;
	xui_accessible_node_t tAccessible;
	float fGap;
	float fPaddingX;
	float fPaddingY;
	float fPressX;
	float fPressY;
	int iFailed;
	int iMeasureCount;
	int iRet;

	pContext = NULL;
	pRoot = NULL;
	pBreadcrumb = NULL;
	pInvalid = NULL;
	pTarget = NULL;
	pIcon = NULL;
	pFont = NULL;
	iFailed = 0;
	memset(&tEvents, 0, sizeof(tEvents));
	tEvents.iLastIndex = -1;
	tEvents.iLastValue = 0;
	xuiTestRecorderInit(&tState);
	g_onBreadcrumbMeasure = tState.hooks.textMeasure;
	tState.hooks.textMeasure = breadcrumb_invalid_measure;

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && pContext != NULL, "context create");
	iRet = xuiTestRecord(pContext, &tState.hooks);
	XUI_TEST_CHECK(iRet == XUI_OK, "group set");
	iRet = tState.hooks.fontLoadMemory(&tState.hooks, &pFont, "breadcrumb", 10, 14.0f, XUI_FONT_FORMAT_TTF);
	XUI_TEST_CHECK(iRet == XUI_OK && pFont != NULL, "font create");
	iRet = xuiSetDefaultFont(pContext, pFont);
	XUI_TEST_CHECK(iRet == XUI_OK, "default font");
	iRet = xuiInputViewport(pContext, 520.0f, 180.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport");

	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK && pRoot != NULL, "root create");
	xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 520.0f, 180.0f});
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "root set");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.iItemCount = 1;
	pInvalid = pRoot;
	iRet = xuiBreadcrumbCreate(pContext, &pInvalid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL,
		"reject missing descriptor items");
	tDesc.iItemCount = 0;
	tDesc.fGap = NAN;
	pInvalid = pRoot;
	iRet = xuiBreadcrumbCreate(pContext, &pInvalid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL,
		"reject non-finite descriptor metric");
	tDesc.fGap = 0.0f;
	tDesc.tSeparatorIconSrc.fW = -1;
	pInvalid = pRoot;
	iRet = xuiBreadcrumbCreate(pContext, &pInvalid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL,
		"reject negative descriptor source size");
	tDesc.tSeparatorIconSrc = (xui_rect_t){NAN, 0.0f, 0.0f, 0.0f};
	pInvalid = pRoot;
	iRet = xuiBreadcrumbCreate(pContext, &pInvalid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL,
		"reject non-finite descriptor source coordinate");
	tDesc.tSeparatorIconSrc = (xui_rect_t){0.0f, 0.0f, 0.0f, 12.0f};
	pInvalid = pRoot;
	iRet = xuiBreadcrumbCreate(pContext, &pInvalid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL,
		"reject mismatched descriptor source dimensions");
	tDesc.tSeparatorIconSrc = (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	tDesc.fGap = 1.0e20f;
	pInvalid = pRoot;
	iRet = xuiBreadcrumbCreate(pContext, &pInvalid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL,
		"reject oversized descriptor metric");

	arrItems[0].sText = "Workspace";
	arrItems[0].bClickable = 1;
	arrItems[0].iValue = 10;
	arrItems[1].sText = "Console";
	arrItems[1].bClickable = 1;
	arrItems[1].iValue = 20;
	arrItems[2].sText = "Visits";
	arrItems[2].bClickable = 0;
	arrItems[2].iValue = 30;
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pItems = arrItems;
	tDesc.iItemCount = 3;
	tDesc.sSeparator = "/";
	tDesc.pFont = pFont;
	iRet = xuiBreadcrumbCreate(pContext, &pBreadcrumb, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pBreadcrumb != NULL, "breadcrumb create");
	xuiWidgetSetRect(pBreadcrumb, (xui_rect_t){20.0f, 20.0f, 420.0f, 36.0f});
	iRet = xuiWidgetAddChild(pRoot, pBreadcrumb);
	XUI_TEST_CHECK(iRet == XUI_OK, "breadcrumb add");
	iRet = xuiBreadcrumbSetClick(pBreadcrumb, __xuiBreadcrumbTestClick, &tEvents);
	XUI_TEST_CHECK(iRet == XUI_OK, "set click");
	iRet = xuiBreadcrumbSetContextMenu(pBreadcrumb, __xuiBreadcrumbTestContext, &tEvents);
	XUI_TEST_CHECK(iRet == XUI_OK, "set context menu");

	XUI_TEST_CHECK(xuiBreadcrumbGetItemCount(pBreadcrumb) == 3, "item count");
	XUI_TEST_CHECK(strcmp(xuiBreadcrumbGetItemText(pBreadcrumb, 1), "Console") == 0, "item text");
	XUI_TEST_CHECK(xuiBreadcrumbGetItemClickable(pBreadcrumb, 2) == 0, "disabled item");
	XUI_TEST_CHECK(xuiBreadcrumbGetItemValue(pBreadcrumb, 1) == 20, "item value");
	XUI_TEST_CHECK(strcmp(xuiBreadcrumbGetSeparator(pBreadcrumb), "/") == 0, "separator default");
	XUI_TEST_CHECK(__xuiBreadcrumbTestSetItemsOomPreserves(pBreadcrumb),
		"failed item replacement preserves breadcrumb state");
	iRet = xuiWidgetMeasureContent(pBreadcrumb,
		(xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tIntrinsic);
	XUI_TEST_CHECK(iRet == XUI_OK && tIntrinsic.fX > 0.0f && tIntrinsic.fY >= 32.0f,
		"breadcrumb intrinsic content measure");
	iRet = xuiWidgetMeasureContent(pBreadcrumb,
		(xui_vec2_t){tIntrinsic.fX + 100.0f, tIntrinsic.fY + 100.0f}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == tIntrinsic.fX &&
		tMeasured.fY == tIntrinsic.fY,
		"roomy constraints do not stretch content measure");
	iRet = xuiWidgetMeasureContent(pBreadcrumb,
		(xui_vec2_t){tIntrinsic.fX * 0.5f, 16.0f}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX <= tIntrinsic.fX * 0.5f &&
		tMeasured.fY <= 16.0f,
		"tight constraints clamp content measure");

	iRet = xuiTestSurfaceCreate(&tState, &pTarget, 520, 180, XUI_SURFACE_USAGE_TARGET);
	XUI_TEST_CHECK(iRet == XUI_OK && pTarget != NULL, "target create");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout");
	tFullRect = (xui_rect_i_t){0, 0, 520, 180};
	iRet = xuiRender(pContext, pTarget, &tFullRect, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "render");
	XUI_TEST_CHECK(xuiWidgetGetCacheSurface(pBreadcrumb, 0) != NULL, "cache surface");
	iMeasureCount = xuiTestRecorderGetTextMeasureCount(&tState);
	XUI_TEST_CHECK(iMeasureCount == 4, "breadcrumb measures each item and separator once");
	iRet = xuiWidgetInvalidate(pBreadcrumb, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	XUI_TEST_CHECK(iRet == XUI_OK, "invalidate breadcrumb cache");
	iRet = xuiRender(pContext, pTarget, &tFullRect, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTestRecorderGetTextMeasureCount(&tState) == iMeasureCount,
		"cache rebuild reuses breadcrumb text measurements");
	tRect = xuiBreadcrumbGetItemRect(pBreadcrumb, 1);
	XUI_TEST_CHECK(tRect.fW > 0.0f && tRect.fH > 0.0f, "item rect");
	XUI_TEST_CHECK(xuiBreadcrumbGetSeparatorRect(pBreadcrumb, 0).fW > 0.0f, "separator rect");

	tWorld = xuiWidgetGetWorldRect(pBreadcrumb);
	XUI_TEST_CHECK(xuiQueryCursor(pContext,
		(int)(tWorld.fX + tRect.fX + tRect.fW * 0.5f),
		(int)(tWorld.fY + tRect.fY + tRect.fH * 0.5f)) == XUI_CURSOR_HAND,
		"clickable breadcrumb item uses hand cursor");
	tRect = xuiBreadcrumbGetItemRect(pBreadcrumb, 2);
	XUI_TEST_CHECK(xuiQueryCursor(pContext,
		(int)(tWorld.fX + tRect.fX + tRect.fW * 0.5f),
		(int)(tWorld.fY + tRect.fY + tRect.fH * 0.5f)) == XUI_CURSOR_ARROW,
		"non-clickable breadcrumb item uses arrow cursor");
	iRet = xuiBreadcrumbSetItem(pBreadcrumb, 2, "Visits", 1, 30);
	XUI_TEST_CHECK(iRet == XUI_OK, "temporarily enable last item");
	iRet = xuiRender(pContext, pTarget, &tFullRect, 1);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiTestSurfaceGetLastTextColor(xuiWidgetGetCacheSurface(pBreadcrumb, 0)) ==
			XUI_COLOR_RGBA(135, 148, 164, 255),
		"enabled breadcrumb uses normal item color");
	iRet = xuiWidgetSetEnabled(pRoot, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "disable breadcrumb parent");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "dispatch inherited disable");
	iRet = xuiRender(pContext, pTarget, &tFullRect, 1);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiTestSurfaceGetLastTextColor(xuiWidgetGetCacheSurface(pBreadcrumb, 0)) ==
			XUI_COLOR_RGBA(88, 102, 121, 255),
		"inherited disable uses disabled item color");
	iRet = xuiWidgetSetEnabled(pRoot, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore breadcrumb parent");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "dispatch inherited enable");
	iRet = xuiBreadcrumbSetItem(pBreadcrumb, 2, "Visits", 0, 30);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore non-clickable last item");
	tRect = xuiBreadcrumbGetItemRect(pBreadcrumb, 1);
	iRet = __xuiBreadcrumbTestClickAt(pContext, tWorld.fX + tRect.fX + tRect.fW * 0.5f, tWorld.fY + tRect.fY + tRect.fH * 0.5f);
	XUI_TEST_CHECK(iRet == XUI_OK, "click dispatch");
	XUI_TEST_CHECK(tEvents.iClickCount == 1 && tEvents.iLastIndex == 1 && tEvents.iLastValue == 20, "click callback");
	XUI_TEST_CHECK(xuiBreadcrumbGetClickCount(pBreadcrumb) == 1, "click count");
	XUI_TEST_CHECK(xuiGetFocusWidget(pContext) == pBreadcrumb, "pointer click focuses breadcrumb");

	tRect = xuiBreadcrumbGetItemRect(pBreadcrumb, 2);
	iRet = __xuiBreadcrumbTestClickAt(pContext, tWorld.fX + tRect.fX + tRect.fW * 0.5f, tWorld.fY + tRect.fY + tRect.fH * 0.5f);
	XUI_TEST_CHECK(iRet == XUI_OK, "disabled click dispatch");
	XUI_TEST_CHECK(tEvents.iClickCount == 1, "disabled item ignores click");

	tRect = xuiBreadcrumbGetItemRect(pBreadcrumb, 0);
	fPressX = tWorld.fX + tRect.fX + tRect.fW * 0.5f;
	fPressY = tWorld.fY + tRect.fY + tRect.fH * 0.5f;
	iRet = __xuiBreadcrumbTestPressAt(pContext, fPressX, fPressY);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pBreadcrumb &&
		xuiBreadcrumbGetActiveIndex(pBreadcrumb) == 0, "press captures breadcrumb");
	iRet = xuiBreadcrumbSetItems(pBreadcrumb, arrItems, 3);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pBreadcrumb &&
		xuiBreadcrumbGetActiveIndex(pBreadcrumb) == 0,
		"identical item refresh preserves active pointer press");
	iRet = xuiSetFocusWidget(pContext, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "clear breadcrumb focus");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL &&
		xuiBreadcrumbGetActiveIndex(pBreadcrumb) == -1, "blur cancels pointer press");
	iRet = __xuiBreadcrumbTestReleaseAt(pContext, fPressX, fPressY);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iClickCount == 1, "release after blur stays cancelled");

	iRet = __xuiBreadcrumbTestPressAt(pContext, fPressX, fPressY);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pBreadcrumb,
		"disable press captures breadcrumb");
	iRet = xuiWidgetSetEnabled(pBreadcrumb, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "disable breadcrumb");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL &&
		xuiBreadcrumbGetActiveIndex(pBreadcrumb) == -1, "disable cancels pointer press");
	iRet = xuiWidgetSetEnabled(pBreadcrumb, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore breadcrumb enabled");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "dispatch breadcrumb enabled");
	iRet = __xuiBreadcrumbTestReleaseAt(pContext, fPressX, fPressY);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iClickCount == 1, "release after disable stays cancelled");

	iRet = __xuiBreadcrumbTestPressAt(pContext, fPressX, fPressY);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pBreadcrumb,
		"hide press captures breadcrumb");
	iRet = xuiWidgetSetVisible(pBreadcrumb, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "hide breadcrumb");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL &&
		xuiBreadcrumbGetActiveIndex(pBreadcrumb) == -1, "hide cancels pointer press");
	memset(&tEvent, 0, sizeof(tEvent));
	tEvent.iSize = sizeof(tEvent);
	tEvent.iType = XUI_EVENT_POINTER_MOVE;
	tEvent.pTarget = pBreadcrumb;
	tEvent.fX = (int)fPressX;
	tEvent.fY = (int)fPressY;
	iRet = xuiDispatchEvent(pContext, &tEvent);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiBreadcrumbGetHoverIndex(pBreadcrumb) == -1,
		"hidden breadcrumb ignores direct pointer event");
	tEvent.iType = XUI_EVENT_CONTEXT_MENU;
	iRet = xuiDispatchEvent(pContext, &tEvent);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iContextCount == 0,
		"hidden breadcrumb ignores direct context event");
	iRet = xuiWidgetSetVisible(pBreadcrumb, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore breadcrumb visible");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "dispatch breadcrumb visible");
	iRet = xuiDispatchEvent(pContext, &tEvent);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iContextCount == 1,
		"restored breadcrumb accepts context event");
	iRet = __xuiBreadcrumbTestReleaseAt(pContext, fPressX, fPressY);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iClickCount == 1, "release after hide stays cancelled");

	iRet = xuiBreadcrumbSetSeparator(pBreadcrumb, ">");
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiBreadcrumbGetSeparator(pBreadcrumb), ">") == 0, "set separator");
	iRet = xuiTestSurfaceCreate(&tState, &pIcon, 12, 12, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && pIcon != NULL, "icon surface create");
	{
		xui_widget pIconBreadcrumb = NULL;
		xui_breadcrumb_item_t arrIconItems[2] = {
			{"Root", 1, 1}, {"Leaf", 0, 2}
		};
		xui_breadcrumb_desc_t tIconDesc;
		int iBefore;

		iRet = xuiLayout(pContext);
		XUI_TEST_CHECK(iRet == XUI_OK, "settle separator text measurement");
		iBefore = xuiTestRecorderGetTextMeasureCount(&tState);
		memset(&tIconDesc, 0, sizeof(tIconDesc));
		tIconDesc.iSize = sizeof(tIconDesc);
		tIconDesc.pItems = arrIconItems;
		tIconDesc.iItemCount = 2;
		tIconDesc.sSeparator = "unused";
		tIconDesc.pSeparatorIcon = pIcon;
		tIconDesc.fSeparatorIconSize = 10.0f;
		tIconDesc.pFont = pFont;
		iRet = xuiBreadcrumbCreate(pContext, &pIconBreadcrumb, &tIconDesc);
		XUI_TEST_CHECK(iRet == XUI_OK && pIconBreadcrumb != NULL,
			"icon breadcrumb create");
		(void)xuiWidgetSetRect(pIconBreadcrumb, (xui_rect_t){260.0f, 125.0f, 200.0f, 36.0f});
		iRet = xuiWidgetAddChild(pRoot, pIconBreadcrumb);
		if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
		XUI_TEST_CHECK(iRet == XUI_OK &&
			xuiTestRecorderGetTextMeasureCount(&tState) == iBefore + 2,
			"icon breadcrumb skips unused separator text measurement");
		xuiWidgetDestroy(pIconBreadcrumb);
	}
	iRet = xuiBreadcrumbSetSeparatorIcon(pBreadcrumb, pIcon,
		(xui_rect_t){0.0f, 0.0f, -1.0f, 12.0f}, 10.0f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT &&
		xuiBreadcrumbGetSeparatorIcon(pBreadcrumb) == NULL,
		"reject negative icon source size");
	iRet = xuiBreadcrumbSetSeparatorIcon(pBreadcrumb, pIcon,
		(xui_rect_t){0.0f, 0.0f, 12.0f, 12.0f}, INFINITY);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT &&
		xuiBreadcrumbGetSeparatorIcon(pBreadcrumb) == NULL,
		"reject non-finite icon size");
	iRet = xuiBreadcrumbSetSeparatorIcon(pBreadcrumb, pIcon,
		(xui_rect_t){NAN, 0.0f, 12.0f, 12.0f}, 10.0f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT &&
		xuiBreadcrumbGetSeparatorIcon(pBreadcrumb) == NULL,
		"reject non-finite icon source coordinate");
	iRet = xuiBreadcrumbSetSeparatorIcon(pBreadcrumb, pIcon,
		(xui_rect_t){0.0f, 0.0f, 0.0f, 12.0f}, 10.0f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT &&
		xuiBreadcrumbGetSeparatorIcon(pBreadcrumb) == NULL,
		"reject mismatched icon source dimensions");
	iRet = xuiBreadcrumbSetSeparatorIcon(pBreadcrumb, pIcon,
		(xui_rect_t){0.0f, 0.0f, 12.0f, 12.0f}, 1.0e20f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT &&
		xuiBreadcrumbGetSeparatorIcon(pBreadcrumb) == NULL,
		"reject oversized icon size");
	iRet = xuiBreadcrumbSetSeparatorIcon(pBreadcrumb, pIcon, (xui_rect_t){0.0f, 0.0f, 12.0f, 12.0f}, 10.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiBreadcrumbGetSeparatorIcon(pBreadcrumb) == pIcon, "set separator icon");
	XUI_TEST_CHECK(xuiBreadcrumbGetSeparatorIconSize(pBreadcrumb) == 10.0f, "icon size");
	iRet = xuiBreadcrumbAddItem(pBreadcrumb, "Realtime", 1, 40);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiBreadcrumbGetItemCount(pBreadcrumb) == 4, "add item");
	iRet = xuiBreadcrumbSetItem(pBreadcrumb, 0, "Home", 1, 100);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiBreadcrumbGetItemText(pBreadcrumb, 0), "Home") == 0 && xuiBreadcrumbGetItemValue(pBreadcrumb, 0) == 100, "set item");
	iRet = xuiBreadcrumbSetTextColors(pBreadcrumb, XUI_COLOR_RGBA(80, 90, 100, 255), XUI_COLOR_RGBA(40, 120, 210, 255), XUI_COLOR_RGBA(20, 90, 170, 255), XUI_COLOR_RGBA(160, 170, 180, 255));
	XUI_TEST_CHECK(iRet == XUI_OK, "set colors");
	iRet = xuiBreadcrumbSetMetrics(pBreadcrumb, 10.0f, 2.0f, 5.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set metrics");
	iRet = xuiBreadcrumbGetMetrics(pBreadcrumb, &fGap, &fPaddingX, &fPaddingY);
	XUI_TEST_CHECK(iRet == XUI_OK && fGap == 10.0f && fPaddingX == 2.0f && fPaddingY == 5.0f,
		"get metrics");
	iRet = xuiBreadcrumbSetMetrics(pBreadcrumb, NAN, 2.0f, 5.0f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject nan metric");
	iRet = xuiBreadcrumbSetMetrics(pBreadcrumb, 10.0f, INFINITY, 5.0f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject infinite metric");
	iRet = xuiBreadcrumbSetMetrics(pBreadcrumb, 10.0f, 2.0f, 1.0e20f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject oversized metric");
	iRet = xuiBreadcrumbGetMetrics(pBreadcrumb, &fGap, &fPaddingX, &fPaddingY);
	XUI_TEST_CHECK(iRet == XUI_OK && fGap == 10.0f && fPaddingX == 2.0f && fPaddingY == 5.0f,
		"invalid metrics preserve state");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout updated");
	iRet = xuiRender(pContext, pTarget, &tFullRect, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "render updated");
	XUI_TEST_CHECK(xuiBreadcrumbGetSeparatorRect(pBreadcrumb, 0).fW == 10.0f, "icon separator rect");

	{
		xui_surface pCache = xuiWidgetGetCacheSurface(pBreadcrumb, xuiWidgetGetStateId(pBreadcrumb));
		XUI_TEST_CHECK(pCache != NULL, "breadcrumb cache before icon update");
		xuiTestSurfaceReset(pCache);
		iRet = tState.hooks.surfaceUpdateRGBA(&tState.hooks, pIcon,
			(xui_rect_i_t){0, 0, 1, 1}, NULL, 0);
		XUI_TEST_CHECK(iRet == XUI_OK, "separator icon update");
		iRet = xuiUpdate(pContext, 0.016f);
		XUI_TEST_CHECK(iRet == XUI_OK, "update after separator icon update");
		iRet = xuiRender(pContext, pTarget, &tFullRect, 1);
		XUI_TEST_CHECK(iRet == XUI_OK, "render after separator icon update");
		pCache = xuiWidgetGetCacheSurface(pBreadcrumb, xuiWidgetGetStateId(pBreadcrumb));
		XUI_TEST_CHECK(pCache != NULL && xuiTestSurfaceGetDrawCount(pCache) > 0,
			"separator icon generation invalidates cache");
	}
	iRet = xuiBreadcrumbSetSeparatorIcon(pBreadcrumb, pIcon,
		(xui_rect_t){0, 0, 0, 0}, 6.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiBreadcrumbGetSeparatorIconSize(pBreadcrumb) == 6.0f,
		"set separator icon with implicit source");
	iRet = xuiLayout(pContext);
	if ( iRet == XUI_OK ) iRet = xuiRender(pContext, pTarget, &tFullRect, 1);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiTestSurfaceGetLastSrc(xuiWidgetGetCacheSurface(pBreadcrumb, 0)).fW == 12 &&
		xuiTestSurfaceGetLastSrc(xuiWidgetGetCacheSurface(pBreadcrumb, 0)).fH == 12,
		"implicit separator source uses full surface");
	iRet = xuiBreadcrumbSetSeparatorIcon(pBreadcrumb, pIcon,
		(xui_rect_t){0, 0, 0, 0}, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiBreadcrumbGetSeparatorIconSize(pBreadcrumb) == 0.0f,
		"zero separator icon size restores default");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiBreadcrumbGetSeparatorRect(pBreadcrumb, 0).fW == 12,
		"default separator icon size restored");

	tOldRect = xuiBreadcrumbGetItemRect(pBreadcrumb, 1);
	tStyle = __xuiBreadcrumbTestStyleProperty("breadcrumb.gap",
		__xuiBreadcrumbTestStyleFloat(NAN));
	iRet = xuiWidgetSetInlineStyle(pBreadcrumb, &tStyle, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "set invalid style metric");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout invalid style metric");
	tRect = xuiBreadcrumbGetItemRect(pBreadcrumb, 1);
	XUI_TEST_CHECK(tRect.fX == tOldRect.fX,
		"ignore invalid style metric");
	iRet = xuiWidgetSetInlineStyle(pBreadcrumb, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "clear invalid style metric");

	xuiWidgetSetRect(pBreadcrumb, (xui_rect_t){20.0f, 20.0f, 420.0f, 4.0f});
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout tiny breadcrumb");
	tRect = xuiBreadcrumbGetItemRect(pBreadcrumb, 0);
	XUI_TEST_CHECK(tRect.fH >= 0.0f, "tiny breadcrumb has non-negative geometry");
	xuiWidgetSetRect(pBreadcrumb, (xui_rect_t){20.0f, 20.0f, 420.0f, 36.0f});
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore breadcrumb geometry");
	tWorld = xuiWidgetGetWorldRect(pBreadcrumb);
	tRect = xuiBreadcrumbGetItemRect(pBreadcrumb, 0);
	fPressX = tWorld.fX + tRect.fX + tRect.fW * 0.5f;
	fPressY = tWorld.fY + tRect.fY + tRect.fH * 0.5f;
	iRet = __xuiBreadcrumbTestPressAt(pContext, fPressX, fPressY);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pBreadcrumb,
		"metric press captures breadcrumb");
	iRet = xuiBreadcrumbSetMetrics(pBreadcrumb, 8.0f, 3.0f, 4.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL &&
		xuiBreadcrumbGetActiveIndex(pBreadcrumb) == -1,
		"geometry mutation cancels pointer press");
	iRet = __xuiBreadcrumbTestReleaseAt(pContext, fPressX, fPressY);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iClickCount == 1,
		"release after geometry mutation stays cancelled");

	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNodeCount(pBreadcrumb) == 5,
		"breadcrumb accessibility exposes root and items");
	iRet = xuiWidgetGetAccessibleNode(pBreadcrumb, 0, &tAccessible);
	XUI_TEST_CHECK(iRet == XUI_OK && tAccessible.iRole == XUI_ACCESSIBLE_ROLE_GROUP &&
		tAccessible.iColumnCount == 4, "breadcrumb accessibility root");
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	iRet = xuiWidgetGetAccessibleNode(pBreadcrumb, 2, &tAccessible);
	XUI_TEST_CHECK(iRet == XUI_OK && tAccessible.iRole == XUI_ACCESSIBLE_ROLE_LINK &&
		strcmp(tAccessible.sName, "Console") == 0 &&
		(tAccessible.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE)) != 0,
		"clickable breadcrumb accessibility item");
	iRet = xuiWidgetPerformAccessibleAction(pBreadcrumb, 3u, XUI_ACCESSIBLE_ACTION_FOCUS, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetFocusWidget(pContext) == pBreadcrumb,
		"accessibility focuses breadcrumb item");
	iRet = xuiWidgetPerformAccessibleAction(pBreadcrumb, 3u, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iClickCount == 2 && tEvents.iLastIndex == 1,
		"accessibility activates breadcrumb item");
	iRet = xuiWidgetPerformAccessibleAction(pBreadcrumb, 4u, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_STATE,
		"non-clickable breadcrumb item rejects accessibility activation");
	(void)xuiWidgetSetRect(pBreadcrumb, (xui_rect_t){20.0f, 20.0f, 50.0f, 36.0f});
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout clipped breadcrumb");
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	iRet = xuiWidgetGetAccessibleNode(pBreadcrumb, 4, &tAccessible);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) != 0u &&
		tAccessible.iActions == 0u,
		"clipped breadcrumb item is offscreen and exposes no actions");
	iRet = xuiWidgetPerformAccessibleAction(pBreadcrumb, 5u,
		XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_STATE,
		"clipped breadcrumb item rejects accessibility activation");
	memset(&tEvent, 0, sizeof(tEvent));
	tEvent.iSize = sizeof(tEvent);
	tEvent.iType = XUI_EVENT_POINTER_LEAVE;
	tEvent.pTarget = pBreadcrumb;
	(void)xuiDispatchEvent(pContext, &tEvent);
	tRect = xuiBreadcrumbGetItemRect(pBreadcrumb, 3);
	tWorld = xuiWidgetGetWorldRect(pBreadcrumb);
	tEvent.iType = XUI_EVENT_POINTER_MOVE;
	tEvent.fX = tWorld.fX + tRect.fX + tRect.fW * 0.5f;
	tEvent.fY = tWorld.fY + tRect.fY + tRect.fH * 0.5f;
	iRet = xuiDispatchEvent(pContext, &tEvent);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiBreadcrumbGetHoverIndex(pBreadcrumb) == -1,
		"direct pointer event cannot hit clipped breadcrumb item");
	memset(&tEvent, 0, sizeof(tEvent));
	tEvent.iSize = sizeof(tEvent);
	tEvent.iType = XUI_EVENT_KEY_DOWN;
	tEvent.pTarget = pBreadcrumb;
	tEvent.iKey = XUI_KEY_END;
	iRet = xuiDispatchEvent(pContext, &tEvent);
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	if ( iRet == XUI_EVENT_DISPATCH_STOP ) {
		iRet = xuiWidgetGetAccessibleNode(pBreadcrumb, 4, &tAccessible);
	}
	XUI_TEST_CHECK(iRet == XUI_OK &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_FOCUSED) == 0u,
		"keyboard end skips clipped breadcrumb item");
	(void)xuiWidgetSetRect(pBreadcrumb, (xui_rect_t){20.0f, 20.0f, 420.0f, 36.0f});
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore breadcrumb after clipping test");
	tRect = xuiBreadcrumbGetItemRect(pBreadcrumb, 0);
	tWorld = xuiWidgetGetWorldRect(pBreadcrumb);
	fPressX = tWorld.fX + tRect.fX + tRect.fW * 0.5f;
	fPressY = tWorld.fY + tRect.fY + tRect.fH * 0.5f;
	iRet = xuiInputPointerDownEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH,
		(int)fPressX, (int)fPressY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH) == pBreadcrumb &&
		xuiBreadcrumbGetActiveIndex(pBreadcrumb) == 0,
		"first touch owns breadcrumb press");
	iRet = xuiInputPointerDownEx(pContext, 502u, XUI_POINTER_TYPE_TOUCH,
		(int)fPressX, (int)fPressY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUpEx(pContext, 502u,
		XUI_POINTER_TYPE_TOUCH, (int)fPressX, (int)fPressY,
		XUI_POINTER_BUTTON_LEFT, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iClickCount == 2 &&
		xuiGetPointerCaptureEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH) == pBreadcrumb &&
		xuiBreadcrumbGetActiveIndex(pBreadcrumb) == 0,
		"unrelated touch cannot click or release breadcrumb press");
	iRet = xuiInputPointerUpEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH,
		(int)fPressX, (int)fPressY, XUI_POINTER_BUTTON_LEFT, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iClickCount == 3 &&
		tEvents.iLastIndex == 0 &&
		xuiGetPointerCaptureEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH) == NULL &&
		xuiBreadcrumbGetActiveIndex(pBreadcrumb) == -1,
		"owning touch commits breadcrumb click once");

	{
		xui_widget pContextBreadcrumb = NULL;
		xui_breadcrumb_item_t arrContextItems[2] = {
			{"Parent", 0, 1}, {"Current", 0, 2}
		};
		xui_breadcrumb_desc_t tContextDesc;

		memset(&tContextDesc, 0, sizeof(tContextDesc));
		tContextDesc.iSize = sizeof(tContextDesc);
		tContextDesc.pItems = arrContextItems;
		tContextDesc.iItemCount = 2;
		iRet = xuiBreadcrumbCreate(pContext, &pContextBreadcrumb, &tContextDesc);
		XUI_TEST_CHECK(iRet == XUI_OK && pContextBreadcrumb != NULL,
			"context-only breadcrumb create");
		(void)xuiWidgetSetRect(pContextBreadcrumb, (xui_rect_t){20, 125, 240, 36});
		iRet = xuiWidgetAddChild(pRoot, pContextBreadcrumb);
		XUI_TEST_CHECK(iRet == XUI_OK, "context-only breadcrumb add");
		iRet = xuiBreadcrumbSetContextMenu(pContextBreadcrumb,
			__xuiBreadcrumbTestContext, NULL);
		XUI_TEST_CHECK(iRet == XUI_OK && xuiWidgetGetTabStop(pContextBreadcrumb),
			"context-only breadcrumb remains keyboard focusable");
		iRet = xuiWidgetPerformAccessibleAction(pContextBreadcrumb, 2u,
			XUI_ACCESSIBLE_ACTION_FOCUS, NULL);
		XUI_TEST_CHECK(iRet == XUI_OK && xuiGetFocusWidget(pContext) == pContextBreadcrumb,
			"context-only breadcrumb item supports accessibility focus");
		iRet = xuiWidgetPerformAccessibleAction(pContextBreadcrumb, 2u,
			XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL);
		XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_STATE,
			"context-only breadcrumb item does not expose activation");
		xuiWidgetDestroy(pContextBreadcrumb);
	}

	{
		xui_breadcrumb_destroy_test_t tDestroy;
		xui_widget pDestroyBreadcrumb = NULL;
		xui_breadcrumb_item_t tDestroyItem = {"Destroy", 1, 77};
		xui_breadcrumb_desc_t tDestroyDesc;
		xui_rect_t tDestroyRect;
		xui_rect_t tDestroyWorld;

		memset(&tDestroy, 0, sizeof(tDestroy));
		memset(&tDestroyDesc, 0, sizeof(tDestroyDesc));
		tDestroyDesc.iSize = sizeof(tDestroyDesc);
		tDestroyDesc.pItems = &tDestroyItem;
		tDestroyDesc.iItemCount = 1;
		iRet = xuiBreadcrumbCreate(pContext, &pDestroyBreadcrumb, &tDestroyDesc);
		XUI_TEST_CHECK(iRet == XUI_OK && pDestroyBreadcrumb != NULL, "destroy callback breadcrumb create");
		tDestroy.pVictim = pDestroyBreadcrumb;
		(void)xuiWidgetSetRect(pDestroyBreadcrumb, (xui_rect_t){20, 80, 180, 36});
		iRet = xuiWidgetAddChild(pRoot, pDestroyBreadcrumb);
		XUI_TEST_CHECK(iRet == XUI_OK, "destroy callback breadcrumb add");
		iRet = xuiBreadcrumbSetClick(pDestroyBreadcrumb, __xuiBreadcrumbTestDestroyClick, &tDestroy);
		XUI_TEST_CHECK(iRet == XUI_OK, "set destroying breadcrumb callback");
		iRet = xuiLayout(pContext);
		XUI_TEST_CHECK(iRet == XUI_OK, "layout destroy callback breadcrumb");
		tDestroyRect = xuiBreadcrumbGetItemRect(pDestroyBreadcrumb, 0);
		tDestroyWorld = xuiWidgetGetWorldRect(pDestroyBreadcrumb);
		iRet = __xuiBreadcrumbTestClickAt(pContext,
			tDestroyWorld.fX + tDestroyRect.fX + tDestroyRect.fW / 2,
			tDestroyWorld.fY + tDestroyRect.fY + tDestroyRect.fH / 2);
		XUI_TEST_CHECK(iRet == XUI_OK && tDestroy.iDestroyCount == 1 && tDestroy.pVictim == NULL,
			"click callback may destroy breadcrumb");
	}

	{
		xui_breadcrumb_destroy_test_t tDestroy;
		xui_widget pFocusTrap = NULL;
		xui_widget pDestroyBreadcrumb = NULL;
		xui_breadcrumb_item_t tDestroyItem = {"Focus destroy", 1, 88};
		xui_breadcrumb_desc_t tDestroyDesc;
		xui_rect_t tDestroyRect;
		xui_rect_t tDestroyWorld;

		memset(&tDestroy, 0, sizeof(tDestroy));
		memset(&tDestroyDesc, 0, sizeof(tDestroyDesc));
		tDestroyDesc.iSize = sizeof(tDestroyDesc);
		tDestroyDesc.pItems = &tDestroyItem;
		tDestroyDesc.iItemCount = 1;
		iRet = xuiWidgetCreate(pContext, &pFocusTrap);
		XUI_TEST_CHECK(iRet == XUI_OK && pFocusTrap != NULL, "focus trap create");
		(void)xuiWidgetSetFocusable(pFocusTrap, 1);
		(void)xuiWidgetSetTabStop(pFocusTrap, 1);
		(void)xuiWidgetSetRect(pFocusTrap, (xui_rect_t){220, 80, 80, 36});
		iRet = xuiWidgetAddChild(pRoot, pFocusTrap);
		XUI_TEST_CHECK(iRet == XUI_OK, "focus trap add");
		iRet = xuiBreadcrumbCreate(pContext, &pDestroyBreadcrumb, &tDestroyDesc);
		XUI_TEST_CHECK(iRet == XUI_OK && pDestroyBreadcrumb != NULL, "focus destroy breadcrumb create");
		tDestroy.pVictim = pDestroyBreadcrumb;
		(void)xuiWidgetSetRect(pDestroyBreadcrumb, (xui_rect_t){320, 80, 180, 36});
		iRet = xuiWidgetAddChild(pRoot, pDestroyBreadcrumb);
		XUI_TEST_CHECK(iRet == XUI_OK, "focus destroy breadcrumb add");
		iRet = xuiWidgetSetEventHandler(pFocusTrap, XUI_EVENT_BLUR,
			__xuiBreadcrumbTestDestroyOnBlur, &tDestroy);
		XUI_TEST_CHECK(iRet == XUI_OK, "focus trap blur handler");
		iRet = xuiSetFocusWidget(pContext, pFocusTrap);
		XUI_TEST_CHECK(iRet == XUI_OK, "focus trap focus");
		iRet = xuiDispatchPendingEvents(pContext);
		XUI_TEST_CHECK(iRet == XUI_OK, "focus trap dispatch");
		iRet = xuiLayout(pContext);
		XUI_TEST_CHECK(iRet == XUI_OK, "layout focus destroy breadcrumb");
		tDestroyRect = xuiBreadcrumbGetItemRect(pDestroyBreadcrumb, 0);
		tDestroyWorld = xuiWidgetGetWorldRect(pDestroyBreadcrumb);
		iRet = __xuiBreadcrumbTestPressAt(pContext,
			tDestroyWorld.fX + tDestroyRect.fX + tDestroyRect.fW / 2,
			tDestroyWorld.fY + tDestroyRect.fY + tDestroyRect.fH / 2);
		XUI_TEST_CHECK(iRet == XUI_OK && tDestroy.iDestroyCount == 1 && tDestroy.pVictim == NULL,
			"focus callback may destroy pressed breadcrumb");
	}

	iFailed |= breadcrumb_desktop_regressions(pContext, pRoot, &tState, pTarget, &tFullRect);
	iFailed |= breadcrumb_overflow_navigation(pContext, pRoot);
	iFailed |= breadcrumb_nested_press(pContext, pRoot);
	iFailed |= breadcrumb_queued_capture_loss(pContext, pRoot);
	iFailed |= breadcrumb_owned_separator_regression();

cleanup:
	if ( pIcon != NULL ) {
		tState.hooks.surfaceDestroy(&tState.hooks, pIcon);
	}
	if ( pTarget != NULL ) {
		tState.hooks.surfaceDestroy(&tState.hooks, pTarget);
	}
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	if ( pFont != NULL ) {
		tState.hooks.fontDestroy(&tState.hooks, pFont);
	}
	if ( iFailed ) return 1;
	printf("xui_breadcrumb_test passed\n");
	return 0;
}
