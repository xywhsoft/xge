#include "xui.h"
#include "xui_test_proxy.h"

#include <stdio.h>

#define CHECK(expr) do { if ( !(expr) ) { printf("  line %d: %s\n", __LINE__, #expr); return 0; } } while ( 0 )

typedef struct picker_test_t {
	xui_test_proxy_state_t tProxy;
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pBefore;
	xui_widget pPicker;
	xui_widget pAfter;
	xui_icon_category pCategory;
	xui_surface pTarget;
	xui_font pFont;
	xui_icon_id iFirst;
	xui_icon_id iLast;
	xui_icon_id iFirstDrawn;
	xui_rect_t tFirstDrawRect;
	xui_icon_id iOldChange;
	xui_icon_id iNewChange;
	int iDraws;
	int iChanges;
	int iReentryResult;
	int bRemoveOnDraw;
} picker_test_t;

static int draw_icon(xui_icon pIcon, xui_painter pPainter, xui_rect_t tRect,
	const xui_icon_draw_desc_t* pDesc, void* pUser)
{
	picker_test_t* pTest = (picker_test_t*)pUser;
	(void)pPainter;
	(void)pDesc;
	if ( pTest->iDraws++ == 0 ) {
		pTest->iFirstDrawn = xuiIconGetId(pIcon);
		pTest->tFirstDrawRect = tRect;
	}
	if ( pTest->bRemoveOnDraw ) {
		pTest->bRemoveOnDraw = 0;
		pTest->iReentryResult = xuiIconRemoveById(pTest->pCategory, xuiIconGetId(pIcon));
	}
	return XUI_OK;
}

static void on_change(xui_widget pWidget, xui_icon_id iOld, xui_icon_id iNew, void* pUser)
{
	(void)pWidget;
	picker_test_t* pTest = (picker_test_t*)pUser;
	pTest->iOldChange = iOld;
	pTest->iNewChange = iNew;
	pTest->iChanges++;
}

static int add_icons(picker_test_t* pTest, int iCount)
{
	xui_icon_custom_desc_t tCustom = {0};
	int iStart = (int)xuiIconCategoryGetIconSlotCount(pTest->pCategory);
	int i;
	tCustom.iSize = sizeof(tCustom);
	tCustom.onDraw = draw_icon;
	tCustom.pUser = pTest;
	CHECK(xuiIconCategoryBeginUpdate(pTest->pCategory) == XUI_OK);
	for ( i = 0; i < iCount; ++i ) {
		char sName[32];
		xui_icon pIcon;
		snprintf(sName, sizeof(sName), "icon-%d", iStart + i);
		CHECK(xuiIconAddCustom(pTest->pCategory, sName, &tCustom, NULL, &pIcon) == XUI_OK);
		pTest->iLast = xuiIconGetId(pIcon);
		if ( pTest->iFirst == XUI_ICON_ID_INVALID ) pTest->iFirst = pTest->iLast;
	}
	CHECK(xuiIconCategoryEndUpdate(pTest->pCategory) == XUI_OK);
	return 1;
}

static int setup(picker_test_t* pTest, int iCount)
{
	xui_icon_picker_desc_t tDesc = {0};
	xui_context* ppContext = &pTest->pContext;
	xuiTestProxyInit(&pTest->tProxy);
	CHECK(xuiCreate(ppContext) == XUI_OK);
	CHECK(xuiSetProxy(*ppContext, &pTest->tProxy.tProxy) == XUI_OK);
	CHECK(xuiInputViewport(*ppContext, 640.0f, 480.0f) == XUI_OK);
	CHECK(xuiWidgetCreate(*ppContext, &pTest->pRoot) == XUI_OK);
	CHECK(xuiWidgetSetRect(pTest->pRoot, (xui_rect_t){0, 0, 640, 480}) == XUI_OK);
	CHECK(xuiSetRootWidget(*ppContext, pTest->pRoot) == XUI_OK);
	CHECK(xuiIconCategoryCreate(*ppContext, "audit", NULL, &pTest->pCategory) == XUI_OK);
	CHECK(add_icons(pTest, iCount));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pCategory = pTest->pCategory;
	tDesc.iVisibleRows = 2;
	tDesc.iVisibleColumns = 3;
	CHECK(xuiIconPickerCreate(*ppContext, &pTest->pPicker, &tDesc) == XUI_OK);
	CHECK(xuiIconPickerSetChange(pTest->pPicker, on_change, pTest) == XUI_OK);
	CHECK(xuiWidgetCreate(*ppContext, &pTest->pBefore) == XUI_OK);
	CHECK(xuiWidgetCreate(*ppContext, &pTest->pAfter) == XUI_OK);
	CHECK(xuiWidgetSetFocusable(pTest->pBefore, 1) == XUI_OK && xuiWidgetSetTabStop(pTest->pBefore, 1) == XUI_OK);
	CHECK(xuiWidgetSetFocusable(pTest->pAfter, 1) == XUI_OK && xuiWidgetSetTabStop(pTest->pAfter, 1) == XUI_OK);
	CHECK(xuiWidgetSetRect(pTest->pBefore, (xui_rect_t){20, 8, 160, 28}) == XUI_OK);
	CHECK(xuiWidgetSetRect(pTest->pPicker, (xui_rect_t){20, 40, 160, 32}) == XUI_OK);
	CHECK(xuiWidgetSetRect(pTest->pAfter, (xui_rect_t){20, 250, 160, 28}) == XUI_OK);
	CHECK(xuiWidgetAddChild(pTest->pRoot, pTest->pBefore) == XUI_OK);
	CHECK(xuiWidgetAddChild(pTest->pRoot, pTest->pPicker) == XUI_OK);
	CHECK(xuiWidgetAddChild(pTest->pRoot, pTest->pAfter) == XUI_OK);
	CHECK(xuiTestSurfaceCreate(&pTest->tProxy, &pTest->pTarget, 640, 480, XUI_SURFACE_USAGE_TARGET) == XUI_OK);
	CHECK(xuiLayout(*ppContext) == XUI_OK);
	return 1;
}

static int key(picker_test_t* pTest, int iKey, uint32_t iMods)
{
	return xuiInputKeyDown(pTest->pContext, iKey, iMods) == XUI_OK &&
		xuiDispatchPendingEvents(pTest->pContext) == XUI_OK;
}

static int open_picker(picker_test_t* pTest)
{
	return xuiIconPickerOpen(pTest->pPicker) == XUI_OK && xuiIconPickerIsOpen(pTest->pPicker) &&
		xuiLayout(pTest->pContext) == XUI_OK &&
		xuiGetFocusWidget(pTest->pContext) == xuiIconPickerGetViewportWidget(pTest->pPicker);
}

static int render(picker_test_t* pTest)
{
	xui_rect_i_t tRect = {0, 0, 640, 480};
	return xuiRender(pTest->pContext, pTest->pTarget, &tRect, 1) == XUI_OK;
}

static int pointer(picker_test_t* pTest, float fX, float fY, int bDown)
{
	int iRet = bDown ? xuiInputPointerDown(pTest->pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) :
		xuiInputPointerUp(pTest->pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, 0);
	return iRet == XUI_OK && xuiDispatchPendingEvents(pTest->pContext) == XUI_OK;
}

static int pointer_after_removal(picker_test_t* pTest)
{
	xui_widget pViewport;
	xui_rect_t tWorld;
	xui_rect_t tItem;
	float fX, fY;
	CHECK(open_picker(pTest));
	pViewport = xuiIconPickerGetViewportWidget(pTest->pPicker);
	tWorld = xuiWidgetGetWorldRect(pViewport);
	tItem = xuiIconPickerGetItemRect(pTest->pPicker, 1);
	fX = tWorld.fX + tItem.fX + tItem.fW * 0.5f;
	fY = tWorld.fY + tItem.fY + tItem.fH * 0.5f;
	CHECK(pointer(pTest, fX, fY, 1) && xuiGetPointerCapture(pTest->pContext) == pViewport);
	CHECK(xuiIconRemoveById(pTest->pCategory, pTest->iFirst) == XUI_OK);
	CHECK(pointer(pTest, fX, fY, 0) && xuiGetPointerCapture(pTest->pContext) == NULL);
	CHECK(xuiIconPickerIsOpen(pTest->pPicker) && xuiIconPickerGetSelectedId(pTest->pPicker) == XUI_ICON_ID_INVALID && pTest->iChanges == 0);
	return 1;
}

static int enter_after_removal(picker_test_t* pTest)
{
	CHECK(open_picker(pTest) && key(pTest, XUI_KEY_END, 0u));
	CHECK(xuiIconRemoveById(pTest->pCategory, pTest->iLast) == XUI_OK);
	CHECK(key(pTest, XUI_KEY_ENTER, 0u));
	CHECK(!xuiIconPickerIsOpen(pTest->pPicker) && xuiIconPickerGetSelectedId(pTest->pPicker) == pTest->iFirst && pTest->iChanges == 1);
	CHECK(xuiGetFocusWidget(pTest->pContext) == pTest->pPicker);
	return 1;
}

static int focus_after_removal(picker_test_t* pTest)
{
	xui_widget pFrame = xuiIconPickerGetFrameWidget(pTest->pPicker);
	float fOffset;
	CHECK(open_picker(pTest) && key(pTest, XUI_KEY_END, 0u));
	CHECK(xuiScrollFrameGetOffset(pFrame, NULL, &fOffset) == XUI_OK && fOffset > 0.0f);
	CHECK(xuiIconRemoveById(pTest->pCategory, pTest->iLast) == XUI_OK && xuiUpdate(pTest->pContext, 0.016f) == XUI_OK);
	CHECK(xuiIconPickerGetFocusIndex(pTest->pPicker) == 0);
	CHECK(xuiScrollFrameGetOffset(pFrame, NULL, &fOffset) == XUI_OK && fOffset == 0.0f);
	return 1;
}

static int growth_after_render(picker_test_t* pTest)
{
	xui_widget pFrame = xuiIconPickerGetFrameWidget(pTest->pPicker);
	float fOld, fNew, fOffset;
	CHECK(open_picker(pTest) && render(pTest));
	CHECK(xuiScrollFrameGetContentSize(pFrame, NULL, &fOld) == XUI_OK);
	CHECK(add_icons(pTest, 12));
	CHECK(xuiWidgetInvalidate(pTest->pPicker, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER) == XUI_OK);
	CHECK(render(pTest) && xuiIconPickerGetItemRect(pTest->pPicker, 17).fW > 0.0f);
	CHECK(xuiUpdate(pTest->pContext, 0.016f) == XUI_OK && xuiLayout(pTest->pContext) == XUI_OK);
	CHECK(xuiScrollFrameGetContentSize(pFrame, NULL, &fNew) == XUI_OK && fNew > fOld);
	CHECK(xuiIconPickerEnsureVisible(pTest->pPicker, pTest->iLast) == XUI_OK);
	CHECK(xuiScrollFrameGetOffset(pFrame, NULL, &fOffset) == XUI_OK && fOffset > 0.0f);
	return 1;
}

static int ensure_after_growth(picker_test_t* pTest)
{
	float fOffset;
	CHECK(open_picker(pTest) && add_icons(pTest, 12));
	CHECK(xuiIconPickerEnsureVisible(pTest->pPicker, pTest->iLast) == XUI_OK);
	CHECK(xuiScrollFrameGetOffset(xuiIconPickerGetFrameWidget(pTest->pPicker), NULL, &fOffset) == XUI_OK && fOffset > 0.0f);
	return 1;
}

static int selection_and_focus(picker_test_t* pTest)
{
	xui_widget pFrame = xuiIconPickerGetFrameWidget(pTest->pPicker);
	float fOffset;
	CHECK(open_picker(pTest) && xuiIconPickerSetSelectedId(pTest->pPicker, pTest->iLast) == XUI_OK);
	CHECK(xuiScrollFrameGetOffset(pFrame, NULL, &fOffset) == XUI_OK && fOffset > 0.0f);
	CHECK(xuiIconPickerClearSelection(pTest->pPicker) == XUI_OK && pTest->iChanges == 0);
	CHECK(xuiIconPickerGetFocusIndex(pTest->pPicker) == 17);
	CHECK(key(pTest, XUI_KEY_ENTER, 0u) && !xuiIconPickerIsOpen(pTest->pPicker));
	CHECK(xuiIconPickerGetSelectedId(pTest->pPicker) == pTest->iLast && pTest->iChanges == 1);
	return 1;
}

static int tab_focus(picker_test_t* pTest)
{
	CHECK(open_picker(pTest) && key(pTest, XUI_KEY_TAB, 0u));
	CHECK(!xuiIconPickerIsOpen(pTest->pPicker) && xuiGetFocusWidget(pTest->pContext) == pTest->pAfter);
	CHECK(open_picker(pTest) && key(pTest, XUI_KEY_TAB, XUI_MOD_SHIFT));
	CHECK(!xuiIconPickerIsOpen(pTest->pPicker) && xuiGetFocusWidget(pTest->pContext) == pTest->pBefore);
	return 1;
}

static int pointer_dismissal(picker_test_t* pTest)
{
	CHECK(pointer(pTest, 50.0f, 56.0f, 1) && pointer(pTest, 50.0f, 56.0f, 0) && xuiIconPickerIsOpen(pTest->pPicker));
	CHECK(pointer(pTest, 50.0f, 56.0f, 1) && pointer(pTest, 50.0f, 56.0f, 0) && !xuiIconPickerIsOpen(pTest->pPicker));
	CHECK(open_picker(pTest) && pointer(pTest, 40.0f, 260.0f, 1) && pointer(pTest, 40.0f, 260.0f, 0));
	CHECK(!xuiIconPickerIsOpen(pTest->pPicker) && pTest->iChanges == 0);
	return 1;
}

static void close_on_open(xui_widget pPopup, int bOpen, void* pUser)
{
	picker_test_t* pTest = (picker_test_t*)pUser;
	(void)pPopup;
	if ( bOpen ) pTest->iReentryResult = xuiIconPickerClose(pTest->pPicker);
}

static int reentrant_close(picker_test_t* pTest)
{
	CHECK(xuiPopupSetChange(xuiIconPickerGetPopupWidget(pTest->pPicker), close_on_open, pTest) == XUI_OK);
	pTest->iReentryResult = XUI_ERROR_INVALID_STATE;
	CHECK(xuiIconPickerOpen(pTest->pPicker) == XUI_OK);
	CHECK(pTest->iReentryResult == XUI_OK && !xuiIconPickerIsOpen(pTest->pPicker));
	CHECK(xuiGetFocusWidget(pTest->pContext) == pTest->pPicker);
	return 1;
}

static void unregister_on_close(xui_widget pPopup, int bOpen, void* pUser)
{
	picker_test_t* pTest = (picker_test_t*)pUser;
	(void)pPopup;
	if ( !bOpen ) pTest->iReentryResult = xuiIconCategoryRemove(pTest->pContext, "incoming");
}

static int category_ownership(picker_test_t* pTest)
{
	xui_icon_category pIncoming;
	int iRefBefore = xuiIconCategoryGetRefCount(pTest->pCategory);
	CHECK(xuiIconCategoryCreate(pTest->pContext, "incoming", NULL, &pIncoming) == XUI_OK);
	CHECK(open_picker(pTest));
	CHECK(xuiPopupSetChange(xuiIconPickerGetPopupWidget(pTest->pPicker), unregister_on_close, pTest) == XUI_OK);
	pTest->iReentryResult = XUI_ERROR_INVALID_STATE;
	CHECK(xuiIconPickerSetCategory(pTest->pPicker, pIncoming) == XUI_OK);
	CHECK(pTest->iReentryResult == XUI_OK && xuiIconCategoryFind(pTest->pContext, "incoming") == NULL);
	CHECK(xuiIconPickerGetCategory(pTest->pPicker) == pIncoming && xuiIconCategoryGetRefCount(pIncoming) == 1);
	CHECK(xuiIconCategoryGetRefCount(pTest->pCategory) == iRefBefore - 1);
	return 1;
}

static void select_on_close(xui_widget pPopup, int bOpen, void* pUser)
{
	picker_test_t* pTest = (picker_test_t*)pUser;
	(void)pPopup;
	if ( !bOpen ) pTest->iReentryResult = xuiIconPickerSetSelectedId(pTest->pPicker, pTest->iFirst);
}

static int superseded_commit(picker_test_t* pTest)
{
	CHECK(open_picker(pTest) && key(pTest, XUI_KEY_END, 0u));
	CHECK(xuiPopupSetChange(xuiIconPickerGetPopupWidget(pTest->pPicker), select_on_close, pTest) == XUI_OK);
	pTest->iReentryResult = XUI_ERROR_INVALID_STATE;
	CHECK(key(pTest, XUI_KEY_ENTER, 0u));
	CHECK(pTest->iReentryResult == XUI_OK && xuiIconPickerGetSelectedId(pTest->pPicker) == pTest->iFirst);
	CHECK(pTest->iChanges == 0 && xuiIconPickerGetChangeCount(pTest->pPicker) == 0);
	return 1;
}

static void reselect_on_close(xui_widget pPopup, int bOpen, void* pUser)
{
	picker_test_t* pTest = (picker_test_t*)pUser;
	(void)pPopup;
	if ( bOpen ) return;
	pTest->iReentryResult = xuiIconPickerSetSelectedId(pTest->pPicker, pTest->iFirst);
	if ( pTest->iReentryResult == XUI_OK )
		pTest->iReentryResult = xuiIconPickerSetSelectedId(pTest->pPicker, pTest->iLast);
}

static int reselected_commit(picker_test_t* pTest)
{
	CHECK(open_picker(pTest) && key(pTest, XUI_KEY_END, 0u));
	CHECK(xuiPopupSetChange(xuiIconPickerGetPopupWidget(pTest->pPicker), reselect_on_close, pTest) == XUI_OK);
	pTest->iReentryResult = XUI_ERROR_INVALID_STATE;
	CHECK(key(pTest, XUI_KEY_ENTER, 0u));
	CHECK(pTest->iReentryResult == XUI_OK && !xuiIconPickerIsOpen(pTest->pPicker));
	CHECK(xuiIconPickerGetSelectedId(pTest->pPicker) == pTest->iLast && xuiGetFocusWidget(pTest->pContext) == pTest->pPicker);
	CHECK(pTest->iChanges == 0 && xuiIconPickerGetChangeCount(pTest->pPicker) == 0);
	return 1;
}

static int page_and_escape(picker_test_t* pTest)
{
	xui_widget pFrame = xuiIconPickerGetFrameWidget(pTest->pPicker);
	float fOffset;
	CHECK(xuiIconPickerSetSelectedId(pTest->pPicker, pTest->iFirst) == XUI_OK);
	CHECK(open_picker(pTest) && key(pTest, XUI_KEY_RIGHT, 0u) && key(pTest, XUI_KEY_PAGE_DOWN, 0u));
	CHECK(xuiIconPickerGetFocusIndex(pTest->pPicker) == 7);
	CHECK(xuiScrollFrameGetOffset(pFrame, NULL, &fOffset) == XUI_OK && fOffset > 0.0f);
	CHECK(key(pTest, XUI_KEY_PAGE_UP, 0u) && xuiIconPickerGetFocusIndex(pTest->pPicker) == 1);
	CHECK(key(pTest, XUI_KEY_END, 0u) && xuiIconPickerGetFocusIndex(pTest->pPicker) == 16);
	CHECK(key(pTest, XUI_KEY_ESCAPE, 0u) && !xuiIconPickerIsOpen(pTest->pPicker));
	CHECK(xuiGetFocusWidget(pTest->pContext) == pTest->pPicker && xuiIconPickerGetSelectedId(pTest->pPicker) == pTest->iFirst);
	CHECK(pTest->iChanges == 0 && open_picker(pTest) && xuiIconPickerGetFocusIndex(pTest->pPicker) == 0);
	CHECK(key(pTest, XUI_KEY_SPACE, 0u) && !xuiIconPickerIsOpen(pTest->pPicker) && pTest->iChanges == 0);
	CHECK(open_picker(pTest) && key(pTest, XUI_KEY_END, 0u) && key(pTest, XUI_KEY_ENTER, 0u));
	CHECK(pTest->iChanges == 1 && pTest->iOldChange == pTest->iFirst && pTest->iNewChange == pTest->iLast);
	CHECK(xuiIconPickerGetSelectedId(pTest->pPicker) == pTest->iLast && xuiGetFocusWidget(pTest->pContext) == pTest->pPicker);
	return 1;
}

static int vertical_grid_navigation(picker_test_t* pTest)
{
	static const struct { int iKey, iIndex; } steps[] = {
		{XUI_KEY_RIGHT, 1}, {XUI_KEY_UP, 1}, {XUI_KEY_PAGE_UP, 1},
		{XUI_KEY_RIGHT, 2}, {XUI_KEY_DOWN, 5}, {XUI_KEY_PAGE_DOWN, 11},
		{XUI_KEY_DOWN, 14}, {XUI_KEY_DOWN, 16}, {XUI_KEY_LEFT, 15},
		{XUI_KEY_DOWN, 15}, {XUI_KEY_PAGE_DOWN, 15}, {XUI_KEY_PAGE_UP, 9},
		{XUI_KEY_PAGE_UP, 3}, {XUI_KEY_PAGE_UP, 0}
	};
	CHECK(open_picker(pTest));
	for ( size_t i = 0; i < sizeof(steps) / sizeof(steps[0]); ++i ) {
		CHECK(key(pTest, steps[i].iKey, 0));
		if ( xuiIconPickerGetFocusIndex(pTest->pPicker) != steps[i].iIndex )
			printf("  grid step %u: focus %d, expected %d\n", (unsigned)i,
				xuiIconPickerGetFocusIndex(pTest->pPicker), steps[i].iIndex);
		CHECK(xuiIconPickerGetFocusIndex(pTest->pPicker) == steps[i].iIndex);
	}
	CHECK(pTest->iChanges == 0 && xuiIconPickerGetSelectedId(pTest->pPicker) == XUI_ICON_ID_INVALID);
	return 1;
}

static int reveal_existing_focus(picker_test_t* pTest)
{
	xui_widget pFrame = xuiIconPickerGetFrameWidget(pTest->pPicker);
	float fOffset;
	CHECK(open_picker(pTest) && xuiIconPickerGetFocusIndex(pTest->pPicker) == 0);
	CHECK(xuiScrollFrameSetOffset(pFrame, 0, 99999) == XUI_OK && xuiLayout(pTest->pContext) == XUI_OK);
	CHECK(xuiScrollFrameGetOffset(pFrame, NULL, &fOffset) == XUI_OK && fOffset > 0);
	CHECK(key(pTest, XUI_KEY_HOME, 0) && xuiIconPickerGetFocusIndex(pTest->pPicker) == 0);
	CHECK(xuiScrollFrameGetOffset(pFrame, NULL, &fOffset) == XUI_OK && fOffset == 0);
	CHECK(key(pTest, XUI_KEY_END, 0) && xuiIconPickerGetFocusIndex(pTest->pPicker) == 16);
	CHECK(xuiScrollFrameSetOffset(pFrame, 0, 0) == XUI_OK && xuiLayout(pTest->pContext) == XUI_OK);
	CHECK(key(pTest, XUI_KEY_END, 0) && xuiIconPickerGetFocusIndex(pTest->pPicker) == 16);
	CHECK(xuiScrollFrameGetOffset(pFrame, NULL, &fOffset) == XUI_OK && fOffset > 0);
	CHECK(pTest->iChanges == 0);
	return 1;
}

static int repeated_open(picker_test_t* pTest)
{
	xui_widget pPopup = xuiIconPickerGetPopupWidget(pTest->pPicker);
	xui_widget pFrame = xuiIconPickerGetFrameWidget(pTest->pPicker);
	float fOffset, fAfter;
	CHECK(xuiIconPickerSetSelectedId(pTest->pPicker, pTest->iFirst) == XUI_OK);
	CHECK(open_picker(pTest) && key(pTest, XUI_KEY_END, 0));
	CHECK(xuiScrollFrameGetOffset(pFrame, NULL, &fOffset) == XUI_OK && fOffset > 0);
	int iChanges = xuiPopupGetChangeCount(pPopup);
	CHECK(open_picker(pTest));
	CHECK(xuiPopupGetChangeCount(pPopup) == iChanges && xuiIconPickerGetFocusIndex(pTest->pPicker) == 16);
	CHECK(xuiScrollFrameGetOffset(pFrame, NULL, &fAfter) == XUI_OK && fAfter == fOffset);
	CHECK(xuiIconPickerGetSelectedId(pTest->pPicker) == pTest->iFirst && pTest->iChanges == 0);
	CHECK(key(pTest, XUI_KEY_ENTER, 0) && !xuiIconPickerIsOpen(pTest->pPicker));
	CHECK(xuiIconPickerGetSelectedId(pTest->pPicker) == pTest->iLast && pTest->iChanges == 1);
	CHECK(xuiGetFocusWidget(pTest->pContext) == pTest->pPicker);
	return 1;
}

static int empty_grid(picker_test_t* pTest)
{
	CHECK(open_picker(pTest));
	CHECK(key(pTest, XUI_KEY_DOWN, 0) && key(pTest, XUI_KEY_PAGE_DOWN, 0) && key(pTest, XUI_KEY_ENTER, 0));
	CHECK(xuiIconPickerIsOpen(pTest->pPicker) && xuiIconPickerGetFocusIndex(pTest->pPicker) == -1);
	CHECK(pTest->iChanges == 0 && xuiIconPickerGetSelectedId(pTest->pPicker) == XUI_ICON_ID_INVALID);
	CHECK(key(pTest, XUI_KEY_TAB, 0) && xuiGetFocusWidget(pTest->pContext) == pTest->pAfter);
	return 1;
}

static int change_viewport(picker_test_t* pTest, int iWidth, int iHeight)
{
	return xuiInputViewport(pTest->pContext, iWidth, iHeight) == XUI_OK &&
		xuiDispatchPendingEvents(pTest->pContext) == XUI_OK &&
		xuiWidgetSetRect(pTest->pRoot, (xui_rect_t){0, 0, iWidth, iHeight}) == XUI_OK &&
		xuiUpdate(pTest->pContext, .016f) == XUI_OK && xuiLayout(pTest->pContext) == XUI_OK;
}

static int clipped_popup_navigation(picker_test_t* pTest)
{
	xui_widget pPicker = pTest->pPicker;
	xui_widget pPopup = xuiIconPickerGetPopupWidget(pPicker);
	xui_widget pOuterScroll = xuiPopupGetScrollViewWidget(pPopup);
	xui_widget pFrame = xuiIconPickerGetFrameWidget(pPicker);
	xui_widget pViewport = xuiIconPickerGetViewportWidget(pPicker);
	xui_rect_t tOuter, tInner, tIcon, tWorld;
	float fCellHeight, fGapY, fOffsetX, fOffsetY, fContentW, fContentH;
	CHECK(xuiWidgetSetRect(pPicker, (xui_rect_t){12, 36, 120, 32}) == XUI_OK);
	CHECK(xuiIconPickerSetGrid(pPicker, 8, 5) == XUI_OK && change_viewport(pTest, 154, 178));
	CHECK(open_picker(pTest));
	tOuter = xuiPopupGetViewportRect(pPopup);
	tInner = xuiWidgetGetRect(pViewport);
	printf("  clipped outer=%dx%d inner=%dx%d\n", tOuter.fW, tOuter.fH, tInner.fW, tInner.fH);
	CHECK(tInner.fW > 0 && tInner.fH > 0 && tInner.fW <= tOuter.fW && tInner.fH <= tOuter.fH);
	CHECK(xuiScrollViewGetContentSize(pOuterScroll, &fContentW, &fContentH) == XUI_OK &&
		fContentW == tOuter.fW && fContentH == tOuter.fH);
	CHECK(xuiIconPickerGetCellSize(pPicker, NULL, &fCellHeight) == XUI_OK &&
		xuiIconPickerGetSpacing(pPicker, NULL, &fGapY, NULL) == XUI_OK);
	int iVisibleRows = (int)((tInner.fH + fGapY) / (fCellHeight + fGapY));
	if ( iVisibleRows < 1 ) iVisibleRows = 1;
	CHECK(iVisibleRows < 8 && key(pTest, XUI_KEY_PAGE_DOWN, 0));
	CHECK(xuiIconPickerGetFocusIndex(pPicker) == iVisibleRows * 5);
	CHECK(key(pTest, XUI_KEY_END, 0) && xuiIconPickerGetFocusIndex(pPicker) == 47);
	CHECK(xuiScrollFrameGetOffset(pFrame, &fOffsetX, &fOffsetY) == XUI_OK && fOffsetX > 0 && fOffsetY > 0);

	CHECK(change_viewport(pTest, 640, 480));
	CHECK(xuiScrollFrameGetOffset(pFrame, &fOffsetX, NULL) == XUI_OK && fOffsetX == 0);
	CHECK(change_viewport(pTest, 144, 150));
	tOuter = xuiPopupGetViewportRect(pPopup);
	tWorld = xuiWidgetGetWorldRect(pViewport);
	tIcon = xuiIconPickerGetItemRect(pPicker, 47);
	CHECK(tWorld.fW <= tOuter.fW && tWorld.fH <= tOuter.fH);
	CHECK(tIcon.fX >= 0 && tIcon.fY >= 0 && tIcon.fX + tIcon.fW <= tWorld.fW && tIcon.fY + tIcon.fH <= tWorld.fH);
	int x = tWorld.fX + tIcon.fX + tIcon.fW / 2, y = tWorld.fY + tIcon.fY + tIcon.fH / 2;
	CHECK(x >= 0 && x < 144 && y >= 0 && y < 150);
	CHECK(xuiInputPointerWheel(pTest->pContext, x, y, 0, -1, 0) == XUI_OK);
	CHECK(xuiUpdate(pTest->pContext, .016f) == XUI_OK && xuiLayout(pTest->pContext) == XUI_OK);
	CHECK(xuiScrollViewGetOffset(pOuterScroll, &fOffsetX, &fOffsetY) == XUI_OK && fOffsetX == 0 && fOffsetY == 0);
	CHECK(pointer(pTest, x, y, 1) && pointer(pTest, x, y, 0));
	CHECK(!xuiIconPickerIsOpen(pPicker) && xuiIconPickerGetSelectedId(pPicker) == pTest->iLast && pTest->iChanges == 1);
	return 1;
}

static int fractional_tail_hit(picker_test_t* pTest)
{
	xui_rect_t tWorld, tLast;
	float fX, fY;
	CHECK(xuiIconPickerSetSpacing(pTest->pPicker, 5.5f, 4.5f, 7.0f) == XUI_OK);
	CHECK(open_picker(pTest) && xuiIconPickerEnsureVisible(pTest->pPicker, pTest->iLast) == XUI_OK);
	tWorld = xuiWidgetGetWorldRect(xuiIconPickerGetViewportWidget(pTest->pPicker));
	tLast = xuiIconPickerGetItemRect(pTest->pPicker, 16);
	fX = tWorld.fX + tLast.fX;
	fY = tWorld.fY + tLast.fY + tLast.fH * 0.5f;
	CHECK(pointer(pTest, fX - 2, fY, 1) && pointer(pTest, fX - 2, fY, 0)); /* Gap left of the cell. */
	CHECK(pointer(pTest, fX + tLast.fW + 12, fY, 1) && pointer(pTest, fX + tLast.fW + 12, fY, 0)); /* Empty column. */
	CHECK(pointer(pTest, fX + 12, tWorld.fY + tLast.fY - 2, 1) && pointer(pTest, fX + 12, tWorld.fY + tLast.fY - 2, 0));
	CHECK(xuiIconPickerIsOpen(pTest->pPicker) && pTest->iChanges == 0);
	CHECK(pointer(pTest, fX + 12, fY, 1) && pointer(pTest, fX + 12, fY, 0));
	CHECK(!xuiIconPickerIsOpen(pTest->pPicker) && pTest->iChanges == 1 && pTest->iNewChange == pTest->iLast);
	return 1;
}

static int silent_scroll_draws(picker_test_t* pTest)
{
	xui_widget pFrame = xuiIconPickerGetFrameWidget(pTest->pPicker);
	xui_rect_t tWorld, tItem;
	float fX, fY;
	float fHeight, fGap;
	CHECK(open_picker(pTest) && render(pTest) && pTest->iFirstDrawn == pTest->iFirst);
	CHECK(xuiIconPickerGetCellSize(pTest->pPicker, NULL, &fHeight) == XUI_OK);
	CHECK(xuiIconPickerGetSpacing(pTest->pPicker, NULL, &fGap, NULL) == XUI_OK);
	pTest->iDraws = 0;
	CHECK(render(pTest) && pTest->iDraws == 0);
	CHECK(xuiScrollFrameSetOffset(pFrame, 0.0f, 4.0f * (fHeight + fGap)) == XUI_OK);
	CHECK(render(pTest));
	printf("  silent scroll: %d draws, first ID %u\n", pTest->iDraws, (unsigned)pTest->iFirstDrawn);
	CHECK(pTest->iDraws > 0 && pTest->iDraws <= 12 && pTest->iFirstDrawn == pTest->iFirst + 12u);
	pTest->iDraws = 0;
	CHECK(render(pTest) && pTest->iDraws == 0);
	tWorld = xuiWidgetGetWorldRect(xuiIconPickerGetViewportWidget(pTest->pPicker));
	tItem = xuiIconPickerGetItemRect(pTest->pPicker, 12);
	fX = tWorld.fX + tItem.fX + tItem.fW * 0.5f;
	fY = tWorld.fY + tItem.fY + tItem.fH * 0.5f;
	CHECK(xuiInputPointerMove(pTest->pContext, (int)fX, (int)fY, 0u) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(pTest->pContext) == XUI_OK && xuiIconPickerGetHoverIndex(pTest->pPicker) == 12);
	CHECK(render(pTest));
	pTest->iDraws = 0;
	CHECK(xuiScrollFrameSetOffset(pFrame, 0.0f, 5.0f * (fHeight + fGap)) == XUI_OK);
	CHECK(render(pTest) && xuiIconPickerGetHoverIndex(pTest->pPicker) == -1);
	CHECK(pTest->iDraws > 0 && pTest->iDraws <= 12 && pTest->iFirstDrawn == pTest->iFirst + 15u);
	CHECK(pointer(pTest, fX, fY, 1) && pointer(pTest, fX, fY, 0));
	CHECK(!xuiIconPickerIsOpen(pTest->pPicker) && pTest->iChanges == 1 && pTest->iNewChange == pTest->iFirst + 15u);
	return 1;
}

static int horizontal_offset_hit(picker_test_t* pTest)
{
	xui_widget pFrame = xuiIconPickerGetFrameWidget(pTest->pPicker);
	xui_widget pViewport = xuiIconPickerGetViewportWidget(pTest->pPicker);
	xui_rect_t tWorld, tFirst, tSecond;
	float fContentWidth, fContentHeight, fOffsetX, fPadding;
	int iX, iY;
	CHECK(xuiIconPickerSetSpacing(pTest->pPicker, 4.5f, 4.0f, 7.0f) == XUI_OK);
	CHECK(open_picker(pTest) && render(pTest));
	CHECK(xuiWidgetIsType(pFrame, xuiScrollFrameGetType(pTest->pContext)));
	CHECK(xuiScrollFrameGetContentSize(pFrame, &fContentWidth, &fContentHeight) == XUI_OK);
	/* IconPicker normally fits the grid horizontally. Expand the borrowed frame's
	 * model to exercise clipping and the same offset through paint and input. */
	CHECK(xuiScrollFrameSetContentSize(pFrame, fContentWidth + 64.0f, fContentHeight) == XUI_OK);
	CHECK(xuiLayout(pTest->pContext) == XUI_OK);
	CHECK(xuiScrollFrameSetOffset(pFrame, 24.5f, 0.0f) == XUI_OK);
	CHECK(xuiScrollFrameGetOffset(pFrame, &fOffsetX, NULL) == XUI_OK && fOffsetX == 24.5f);
	pTest->iDraws = 0;
	CHECK(render(pTest) && pTest->iDraws > 0 && pTest->iFirstDrawn == pTest->iFirst);
	tFirst = xuiIconPickerGetItemRect(pTest->pPicker, 0);
	tSecond = xuiIconPickerGetItemRect(pTest->pPicker, 1);
	CHECK(tFirst.fX < 0.0f && tFirst.fX + tFirst.fW > 0.0f);
	CHECK(xuiIconPickerGetSpacing(pTest->pPicker, NULL, NULL, &fPadding) == XUI_OK);
	CHECK(pTest->tFirstDrawRect.fX == tFirst.fX + (int)fPadding);
	tWorld = xuiWidgetGetWorldRect(pViewport);
	iY = tWorld.fY + tFirst.fH / 2;
	iX = tWorld.fX + tFirst.fX + tFirst.fW - 1;
	CHECK(xuiInputPointerMove(pTest->pContext, iX, iY, 0u) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(pTest->pContext) == XUI_OK && xuiIconPickerGetHoverIndex(pTest->pPicker) == 0);
	iX = tWorld.fX + tSecond.fX - 1;
	CHECK(pointer(pTest, iX, iY, 1) && pointer(pTest, iX, iY, 0));
	CHECK(xuiIconPickerIsOpen(pTest->pPicker) && pTest->iChanges == 0);
	iX = tWorld.fX + tSecond.fX;
	CHECK(xuiScrollFrameGetOffset(pFrame, &fOffsetX, NULL) == XUI_OK && fOffsetX == 24.5f);
	CHECK(xuiInputPointerMove(pTest->pContext, iX, iY, 0u) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(pTest->pContext) == XUI_OK && xuiIconPickerGetHoverIndex(pTest->pPicker) == 1);
	CHECK(tSecond.fX == 28);
	CHECK(pointer(pTest, iX, iY, 1) && xuiGetPointerCapture(pTest->pContext) == pViewport);
	CHECK(xuiScrollFrameGetOffset(pFrame, &fOffsetX, NULL) == XUI_OK && fOffsetX == 24.5f);
	CHECK(pointer(pTest, iX, iY, 0));
	CHECK(!xuiIconPickerIsOpen(pTest->pPicker) && pTest->iChanges == 1 && pTest->iNewChange == pTest->iFirst + 1u);
	return 1;
}

static int idle_prepare_visits(picker_test_t* pTest)
{
	xui_render_stats_t tClosed = {0}, tOpen = {0}, tReclosed = {0};
	int i;
	for ( i = 0; i < 127; ++i ) {
		xui_widget pPicker;
		CHECK(xuiIconPickerCreate(pTest->pContext, &pPicker, NULL) == XUI_OK);
		CHECK(xuiWidgetSetRect(pPicker, (xui_rect_t){200 + i % 8 * 50, 10 + i / 8 * 28, 48, 26}) == XUI_OK);
		CHECK(xuiWidgetAddChild(pTest->pRoot, pPicker) == XUI_OK);
	}
	for ( i = 0; i < 4; ++i ) CHECK(render(pTest));
	CHECK(xuiGetRenderStats(pTest->pContext, &tClosed) == XUI_OK);
	CHECK(open_picker(pTest));
	for ( i = 0; i < 4; ++i ) CHECK(render(pTest));
	CHECK(xuiGetRenderStats(pTest->pContext, &tOpen) == XUI_OK);
	CHECK(xuiIconPickerClose(pTest->pPicker) == XUI_OK);
	for ( i = 0; i < 4; ++i ) CHECK(render(pTest));
	CHECK(xuiGetRenderStats(pTest->pContext, &tReclosed) == XUI_OK);
	printf("  prepare visits with 128 pickers: closed=%d one open=%d reclosed=%d\n",
		tClosed.iPrepareVisitedWidgets, tOpen.iPrepareVisitedWidgets, tReclosed.iPrepareVisitedWidgets);
	CHECK(tClosed.iPrepareVisitedWidgets == 0 && tOpen.iPrepareVisitedWidgets <= 16 && tReclosed.iPrepareVisitedWidgets <= 16);
	return 1;
}

static int subpixel_cells(picker_test_t* pTest)
{
	xui_rect_t tWorld;
	xui_rect_t tFirst;
	CHECK(xuiIconPickerSetSpacing(pTest->pPicker, 12.0f, 10.0f, 0.0f) == XUI_OK);
	CHECK(xuiIconPickerSetCellSize(pTest->pPicker, 0.5f, 0.5f) == XUI_OK);
	CHECK(open_picker(pTest) && render(pTest));
	tWorld = xuiWidgetGetWorldRect(xuiIconPickerGetViewportWidget(pTest->pPicker));
	tFirst = xuiIconPickerGetItemRect(pTest->pPicker, 0);
	CHECK(tFirst.fW == 0 && tFirst.fH == 0 && pTest->iDraws == 0);
	CHECK(xuiInputPointerMove(pTest->pContext, tWorld.fX, tWorld.fY, 0u) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(pTest->pContext) == XUI_OK && xuiIconPickerGetHoverIndex(pTest->pPicker) == -1);
	return 1;
}

static int wide_virtual_draws(picker_test_t* pTest)
{
	xui_widget pPicker = pTest->pPicker;
	xui_widget pFrame = xuiIconPickerGetFrameWidget(pPicker);
	xui_widget pViewport = xuiIconPickerGetViewportWidget(pPicker);
	xui_rect_t tViewport, tItem;
	int i, iVisible = 0, iFirst = -1;

	CHECK(change_viewport(pTest, 144, 150));
	CHECK(xuiIconPickerSetGrid(pPicker, 2, 512) == XUI_OK);
	CHECK(xuiIconPickerSetSpacing(pPicker, 4.5f, 4.5f, 7.0f) == XUI_OK);
	CHECK(open_picker(pTest));
	CHECK(xuiScrollFrameSetOffset(pFrame, 460.5f, 50.5f) == XUI_OK);
	tViewport = xuiScrollFrameGetViewportRect(pFrame);
	for ( i = 0; i < 2048; ++i ) {
		tItem = xuiIconPickerGetItemRect(pPicker, i);
		if ( tItem.fX < tViewport.fW && tItem.fX + tItem.fW > 0.0f &&
		     tItem.fY < tViewport.fH && tItem.fY + tItem.fH > 0.0f ) {
			if ( iFirst < 0 ) iFirst = i;
			++iVisible;
		}
	}
	CHECK(iFirst > 512 && iVisible > 0 && iVisible <= 12);
	CHECK(render(pTest));
	printf("  clipped grid (512 columns): %d draws for %d intersecting cells, first ID %u (expected %u)\n",
		pTest->iDraws, iVisible, (unsigned)pTest->iFirstDrawn, (unsigned)(pTest->iFirst + iFirst));
	CHECK(pTest->iDraws == iVisible && pTest->iFirstDrawn == pTest->iFirst + (xui_icon_id)iFirst);
	tItem = xuiIconPickerGetItemRect(pPicker, iFirst + 1);
	tViewport = xuiWidgetGetWorldRect(pViewport);
	CHECK(pointer(pTest, tViewport.fX + tItem.fX + 10, tViewport.fY + tItem.fY + 10, 1));
	CHECK(pointer(pTest, tViewport.fX + tItem.fX + 10, tViewport.fY + tItem.fY + 10, 0));
	CHECK(pTest->iChanges == 1 && pTest->iNewChange == pTest->iFirst + (xui_icon_id)iFirst + 1u);
	return 1;
}

static int focus_after_grid_reflow(picker_test_t* pTest)
{
	xui_widget pPicker = pTest->pPicker;
	xui_widget pFrame = xuiIconPickerGetFrameWidget(pPicker);
	xui_rect_t tBefore, tAfter, tItem;

	CHECK(change_viewport(pTest, 144, 150));
	CHECK(open_picker(pTest) && key(pTest, XUI_KEY_END, 0));
	tBefore = xuiScrollFrameGetViewportRect(pFrame);
	CHECK(xuiIconPickerSetGrid(pPicker, 2, 4) == XUI_OK && xuiLayout(pTest->pContext) == XUI_OK);
	tAfter = xuiScrollFrameGetViewportRect(pFrame);
	CHECK(tBefore.fW == tAfter.fW && tBefore.fH == tAfter.fH);
	CHECK(xuiIconPickerGetFocusIndex(pPicker) == 47);
	tItem = xuiIconPickerGetItemRect(pPicker, 47);
	CHECK(tItem.fX >= 0.0f && tItem.fX + tItem.fW <= tAfter.fW);
	CHECK(tItem.fY >= 0.0f && tItem.fY + tItem.fH <= tAfter.fH);
	CHECK(key(pTest, XUI_KEY_ENTER, 0) && pTest->iChanges == 1 && pTest->iNewChange == pTest->iLast);
	return 1;
}

static int missed_mouse_release(picker_test_t* pTest)
{
	xui_widget pViewport = xuiIconPickerGetViewportWidget(pTest->pPicker);
	xui_rect_t tWorld;
	int iX, iY;

	CHECK(open_picker(pTest));
	tWorld = xuiWidgetGetWorldRect(pViewport);
	iX = (int)tWorld.fX + 16;
	iY = (int)tWorld.fY + 16;
	CHECK(pointer(pTest, iX, iY, 1) && xuiGetPointerCapture(pTest->pContext) == pViewport);
	CHECK(xuiInputPointerMove(pTest->pContext, iX + 1, iY, 0) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(pTest->pContext) == XUI_OK);
	CHECK(xuiGetPointerCapture(pTest->pContext) == NULL);
	CHECK(pointer(pTest, iX + 1, iY, 0));
	CHECK(xuiIconPickerIsOpen(pTest->pPicker) && pTest->iChanges == 0);
	CHECK(pointer(pTest, iX + 1, iY, 1) && pointer(pTest, iX + 1, iY, 0));
	CHECK(pTest->iChanges == 1 && pTest->iNewChange == pTest->iFirst);
	return 1;
}

static int hover_after_grid_reflow(picker_test_t* pTest)
{
	xui_widget pPicker = pTest->pPicker;
	xui_widget pViewport = xuiIconPickerGetViewportWidget(pPicker);
	xui_proxy pProxy = &pTest->tProxy.tProxy;
	xui_rect_t tWorld, tCell;
	int iX, iY;

	CHECK(pProxy->fontLoadMemory(pProxy, &pTest->pFont, "audit", 5, 14.0f, XUI_FONT_FORMAT_TTF) == XUI_OK);
	CHECK(xuiSetDefaultFont(pTest->pContext, pTest->pFont) == XUI_OK);
	CHECK(open_picker(pTest));
	tWorld = xuiWidgetGetWorldRect(pViewport);
	tCell = xuiIconPickerGetItemRect(pPicker, 1);
	iX = (int)(tWorld.fX + tCell.fX) + 2;
	iY = (int)(tWorld.fY + tCell.fY) + 16;
	CHECK(xuiInputPointerMove(pTest->pContext, iX, iY, 0) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(pTest->pContext) == XUI_OK && xuiIconPickerGetHoverIndex(pPicker) == 1);
	CHECK(xuiUpdate(pTest->pContext, 0.46f) == XUI_OK && xuiWidgetTooltipIsOpen(pTest->pContext));
	CHECK(xuiIconPickerSetSpacing(pPicker, 24.0f, 4.0f, 7.0f) == XUI_OK);
	CHECK(xuiLayout(pTest->pContext) == XUI_OK);
	tWorld = xuiWidgetGetWorldRect(pViewport);
	tCell = xuiIconPickerGetItemRect(pPicker, 1);
	CHECK(iX < tWorld.fX + tCell.fX && iX >= tWorld.fX + 48.0f);
	CHECK(xuiIconPickerGetHoverIndex(pPicker) == -1 && !xuiWidgetTooltipIsOpen(pTest->pContext));
	return 1;
}

static int removal_during_draw(picker_test_t* pTest)
{
	CHECK(open_picker(pTest));
	pTest->bRemoveOnDraw = 1;
	pTest->iReentryResult = XUI_ERROR_INVALID_STATE;
	CHECK(render(pTest) && pTest->iReentryResult == XUI_OK);
	CHECK(xuiIconFindById(pTest->pCategory, pTest->iFirst) == NULL);
	printf("  draws in the interrupted grid pass: %d\n", pTest->iDraws);
	CHECK(pTest->iDraws == 1 && pTest->iFirstDrawn == pTest->iFirst);
	pTest->iDraws = 0;
	CHECK(render(pTest) && pTest->iDraws > 0 && pTest->iFirstDrawn == pTest->iFirst + 1u);
	return 1;
}

static int selected_id_after_removal(picker_test_t* pTest)
{
	CHECK(xuiIconPickerSetSelectedId(pTest->pPicker, pTest->iFirst) == XUI_OK);
	CHECK(xuiIconRemoveById(pTest->pCategory, pTest->iFirst) == XUI_OK);
	CHECK(xuiIconPickerGetSelectedIcon(pTest->pPicker) == NULL);
	CHECK(xuiIconPickerGetSelectedId(pTest->pPicker) == XUI_ICON_ID_INVALID);
	CHECK(pTest->iChanges == 0);
	return 1;
}

static int virtual_draws(picker_test_t* pTest)
{
	int iFirstDraws, iLastDraws;
	CHECK(open_picker(pTest) && render(pTest));
	iFirstDraws = pTest->iDraws;
	CHECK(iFirstDraws >= 6 && iFirstDraws <= 12);
	CHECK(key(pTest, XUI_KEY_END, 0u) && xuiIconPickerGetFocusIndex(pTest->pPicker) == 2047 && render(pTest));
	iLastDraws = pTest->iDraws - iFirstDraws;
	printf("  draws for 2048 icons: start=%d end=%d\n", iFirstDraws, iLastDraws);
	CHECK(iLastDraws > 0 && iLastDraws <= 12);
	CHECK(key(pTest, XUI_KEY_ENTER, 0u) && xuiIconPickerGetSelectedId(pTest->pPicker) == pTest->iLast);
	return 1;
}

int main(void)
{
	static const struct {
		const char* sName;
		int iIcons;
		int (*onRun)(picker_test_t*);
	} arrCases[] = {
		{"pointer after removal", 6, pointer_after_removal},
		{"Enter after removal", 6, enter_after_removal},
		{"focus after removal", 18, focus_after_removal},
		{"growth after render", 6, growth_after_render},
		{"ensure after growth", 6, ensure_after_growth},
		{"selection and focus", 18, selection_and_focus},
		{"Tab focus", 6, tab_focus},
		{"pointer dismissal", 6, pointer_dismissal},
		{"reentrant close", 6, reentrant_close},
		{"category ownership", 6, category_ownership},
		{"superseded commit", 6, superseded_commit},
		{"reselected commit", 6, reselected_commit},
		{"Page and Escape", 17, page_and_escape},
		{"vertical grid navigation", 17, vertical_grid_navigation},
		{"reveal existing keyboard focus", 17, reveal_existing_focus},
		{"repeated open preserves navigation", 17, repeated_open},
		{"empty grid", 0, empty_grid},
		{"clipped popup navigation", 48, clipped_popup_navigation},
		{"fractional tail hit", 17, fractional_tail_hit},
		{"silent scroll draws", 2048, silent_scroll_draws},
		{"partial horizontal offset", 6, horizontal_offset_hit},
		{"idle prepare visits", 6, idle_prepare_visits},
		{"subpixel cells", 6, subpixel_cells},
		{"virtual draws", 2048, virtual_draws},
		{"clipped wide-grid draws", 2048, wide_virtual_draws},
		{"focus after clipped grid reflow", 48, focus_after_grid_reflow},
		{"hover after grid reflow", 6, hover_after_grid_reflow},
		{"missed mouse release", 6, missed_mouse_release},
		{"category removal during draw", 6, removal_during_draw},
		{"selected ID immediately after removal", 6, selected_id_after_removal}
	};
	int iPass = 0;
	int i;
	int iTotal = (int)(sizeof(arrCases) / sizeof(arrCases[0]));
	for ( i = 0; i < iTotal; ++i ) {
		picker_test_t tTest = {0};
		int bPass = setup(&tTest, arrCases[i].iIcons) && arrCases[i].onRun(&tTest);
		printf("%s %s\n", bPass ? "PASS" : "FAIL", arrCases[i].sName);
		if ( tTest.pTarget != NULL ) tTest.tProxy.tProxy.surfaceDestroy(&tTest.tProxy.tProxy, tTest.pTarget);
		if ( tTest.pContext != NULL ) xuiDestroy(tTest.pContext);
		if ( tTest.pFont != NULL ) tTest.tProxy.tProxy.fontDestroy(&tTest.tProxy.tProxy, tTest.pFont);
		iPass += bPass;
	}
	printf("xui_icon_picker_audit_test: %d/%d passed\n", iPass, iTotal);
	return iPass == iTotal ? 0 : 1;
}
