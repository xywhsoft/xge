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
	xui_icon_id iFirst;
	xui_icon_id iLast;
	int iDraws;
	int iChanges;
	int iReentryResult;
} picker_test_t;

static int draw_icon(xui_icon pIcon, xui_painter pPainter, xui_rect_t tRect,
	const xui_icon_draw_desc_t* pDesc, void* pUser)
{
	(void)pIcon;
	(void)pPainter;
	(void)tRect;
	(void)pDesc;
	((picker_test_t*)pUser)->iDraws++;
	return XUI_OK;
}

static void on_change(xui_widget pWidget, xui_icon_id iOld, xui_icon_id iNew, void* pUser)
{
	(void)pWidget;
	(void)iOld;
	(void)iNew;
	((picker_test_t*)pUser)->iChanges++;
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
		{"virtual draws", 2048, virtual_draws}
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
		iPass += bPass;
	}
	printf("xui_icon_picker_audit_test: %d/%d passed\n", iPass, iTotal);
	return iPass == iTotal ? 0 : 1;
}
