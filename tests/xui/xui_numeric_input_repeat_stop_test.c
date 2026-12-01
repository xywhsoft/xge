#include "xui.h"
#include "xui_test_proxy.h"

#include <stdio.h>

#define CHECK(condition) \
	do { \
		if ( !(condition) ) { \
			fprintf(stderr, "line %d: %s\n", __LINE__, #condition); \
			return 2; \
		} \
	} while ( 0 )

typedef struct {
	xui_context pContext;
	xui_widget pNumeric;
	xui_widget pOther;
	int iX;
	int iY;
	int iChanges;
	int iTransferOnChange;
	int bTransferred;
} repeat_test_t;

static void onChange(xui_widget pWidget, float fValue, void* pUser)
{
	repeat_test_t* pTest = pUser;
	(void)pWidget;
	(void)fValue;
	if ( ++pTest->iChanges == pTest->iTransferOnChange ) {
		pTest->bTransferred = xuiSetPointerCaptureEx(pTest->pContext, XUI_POINTER_ID_MOUSE,
			XUI_POINTER_TYPE_MOUSE, pTest->pOther) == XUI_OK &&
			xuiGetPointerCapture(pTest->pContext) == pTest->pOther;
	}
}

static int press(repeat_test_t* pTest)
{
	CHECK(xuiInputPointerDown(pTest->pContext, pTest->iX, pTest->iY,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(pTest->pContext) == XUI_OK);
	CHECK(xuiGetPointerCapture(pTest->pContext) == pTest->pNumeric);
	CHECK(xuiNumericInputGetActiveButton(pTest->pNumeric) == XUI_NUMERIC_INPUT_BUTTON_UP);
	return 0;
}

static int release(repeat_test_t* pTest)
{
	CHECK(xuiInputPointerUp(pTest->pContext, pTest->iX, pTest->iY,
		XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(pTest->pContext) == XUI_OK);
	return 0;
}

static int checkStopAfterTransfer(repeat_test_t* pTest, int iTransferOnChange)
{
	float fAfterTransfer;
	int iAfterTransfer;
	xui_context pContext = pTest->pContext;
	xui_widget pNumeric = pTest->pNumeric;

	pTest->iChanges = 0;
	pTest->iTransferOnChange = iTransferOnChange;
	pTest->bTransferred = 0;
	CHECK(xuiNumericInputSetValue(pNumeric, 0) == XUI_OK);
	CHECK(press(pTest) == 0);
	CHECK(xuiNumericInputGetValue(pNumeric) == 0 && pTest->iChanges == 0);
	CHECK(xuiUpdate(pContext, 0.39f) == XUI_OK);
	CHECK(xuiNumericInputGetValue(pNumeric) == 0 && pTest->iChanges == 0);
	/* There is enough elapsed time for several steps in this one update. */
	CHECK(xuiUpdate(pContext, 0.30f) == XUI_OK);
	CHECK(pTest->bTransferred && xuiGetPointerCapture(pContext) == pTest->pOther);
	fAfterTransfer = xuiNumericInputGetValue(pNumeric);
	iAfterTransfer = pTest->iChanges;
	CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK);
	CHECK(xuiGetPointerCapture(pContext) == pTest->pOther);
	CHECK(xuiNumericInputGetActiveButton(pNumeric) == XUI_NUMERIC_INPUT_BUTTON_NONE);
	CHECK(xuiUpdate(pContext, 0.60f) == XUI_OK);
	CHECK(release(pTest) == 0);
	CHECK(xuiReleasePointerCapture(pContext, pTest->pOther) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK);
	printf("capture transfer on change %d: value=%g, changes=%d, after release=%g/%d\n",
		iTransferOnChange, fAfterTransfer, iAfterTransfer,
		xuiNumericInputGetValue(pNumeric), pTest->iChanges);
	CHECK(xuiNumericInputGetValue(pNumeric) == fAfterTransfer && pTest->iChanges == iAfterTransfer);
	return fAfterTransfer != (float)iTransferOnChange || iAfterTransfer != iTransferOnChange;
}

static int checkOtherStops(repeat_test_t* pTest)
{
	xui_context pContext = pTest->pContext;
	xui_widget pNumeric = pTest->pNumeric;
	xui_widget pEditor = xuiNumericInputGetInputWidget(pNumeric);
	xui_rect_t tEditor = xuiWidgetGetWorldRect(pEditor);
	uint32_t iChord = XUI_POINTER_BUTTON_LEFT | XUI_POINTER_BUTTON_RIGHT;

	pTest->iTransferOnChange = 0;
	CHECK(xuiNumericInputSetValue(pNumeric, 0) == XUI_OK);
	CHECK(press(pTest) == 0);
	CHECK(xuiInputPointerDown(pContext, (int)(tEditor.fX + tEditor.fW / 2),
		pTest->iY, XUI_POINTER_BUTTON_RIGHT, iChord) == XUI_OK);
	CHECK(xuiInputPointerMove(pContext, pTest->iX, pTest->iY, iChord) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK);
	CHECK(xuiGetFocusWidget(pContext) == pEditor && xuiGetPointerCapture(pContext) == pNumeric);
	CHECK(xuiUpdate(pContext, 0.41f) == XUI_OK && xuiNumericInputGetValue(pNumeric) == 1);
	CHECK(xuiInputPointerUp(pContext, pTest->iX, pTest->iY,
		XUI_POINTER_BUTTON_RIGHT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK);
	CHECK(xuiGetPointerCapture(pContext) == pNumeric);
	CHECK(xuiUpdate(pContext, 0.09f) == XUI_OK && xuiNumericInputGetValue(pNumeric) == 2);
	CHECK(xuiWidgetSetEnabled(pNumeric, 0) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK);
	CHECK(xuiGetPointerCapture(pContext) == NULL);
	CHECK(xuiWidgetSetEnabled(pNumeric, 1) == XUI_OK);
	CHECK(xuiUpdate(pContext, 0.60f) == XUI_OK && release(pTest) == 0);
	CHECK(xuiNumericInputGetValue(pNumeric) == 2);
	puts("mouse chord preserves left hold; disable stops it even after re-enable");

	CHECK(press(pTest) == 0);
	CHECK(xuiUpdate(pContext, 0.41f) == XUI_OK && xuiNumericInputGetValue(pNumeric) == 3);
	CHECK(xuiSetFocusWidget(pContext, pTest->pOther) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK);
	CHECK(xuiGetPointerCapture(pContext) == NULL);
	CHECK(xuiUpdate(pContext, 0.60f) == XUI_OK && release(pTest) == 0);
	CHECK(xuiNumericInputGetValue(pNumeric) == 3);
	puts("focus leaving NumericInput stops the hold without a release step");

	pTest->iChanges = 0;
	CHECK(xuiNumericInputSetRange(pNumeric, 0, 4) == XUI_OK);
	CHECK(press(pTest) == 0);
	CHECK(xuiUpdate(pContext, 0.70f) == XUI_OK && xuiNumericInputGetValue(pNumeric) == 4);
	CHECK(xuiUpdate(pContext, 0.50f) == XUI_OK && pTest->iChanges == 1);
	CHECK(xuiNumericInputSetRange(pNumeric, 0, 20) == XUI_OK && pTest->iChanges == 1);
	CHECK(xuiUpdate(pContext, 0.39f) == XUI_OK && xuiNumericInputGetValue(pNumeric) == 4);
	CHECK(xuiUpdate(pContext, 0.02f) == XUI_OK && xuiNumericInputGetValue(pNumeric) == 5);
	CHECK(release(pTest) == 0 && xuiNumericInputGetValue(pNumeric) == 5 && pTest->iChanges == 2);
	puts("endpoint pauses repeat; range expansion after a blocked frame restarts the delay");
	return 0;
}

static int run(xui_context pContext, xui_proxy pProxy)
{
	repeat_test_t tTest = {.pContext = pContext};
	xui_widget pRoot = NULL;
	xui_rect_t tWorld;
	xui_rect_t tButton;
	xui_numeric_input_desc_t tDesc = {.iSize = sizeof(tDesc), .fMax = 20, .fStep = 1};
	int iFirst, iSecond, iOther;

	CHECK(xuiSetProxy(pContext, pProxy) == XUI_OK);
	CHECK(xuiInputViewport(pContext, 240, 160) == XUI_OK);
	CHECK(xuiWidgetCreate(pContext, &pRoot) == XUI_OK);
	CHECK(xuiWidgetSetRect(pRoot, (xui_rect_t){0, 0, 240, 160}) == XUI_OK);
	CHECK(xuiSetRootWidget(pContext, pRoot) == XUI_OK);
	CHECK(xuiNumericInputCreate(pContext, &tTest.pNumeric, &tDesc) == XUI_OK);
	CHECK(xuiWidgetAddChild(pRoot, tTest.pNumeric) == XUI_OK);
	CHECK(xuiWidgetSetRect(tTest.pNumeric, (xui_rect_t){20, 20, 140, 32}) == XUI_OK);
	CHECK(xuiWidgetCreate(pContext, &tTest.pOther) == XUI_OK);
	CHECK(xuiWidgetAddChild(pRoot, tTest.pOther) == XUI_OK);
	CHECK(xuiWidgetSetRect(tTest.pOther, (xui_rect_t){20, 80, 140, 32}) == XUI_OK);
	CHECK(xuiWidgetSetFocusable(tTest.pOther, 1) == XUI_OK);
	CHECK(xuiLayout(pContext) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK);
	tWorld = xuiWidgetGetWorldRect(tTest.pNumeric);
	tButton = xuiNumericInputGetButtonRect(tTest.pNumeric, XUI_NUMERIC_INPUT_BUTTON_UP);
	CHECK(tButton.fW > 0 && tButton.fH > 0);
	tTest.iX = (int)(tWorld.fX + tButton.fX + tButton.fW * 0.5f);
	tTest.iY = (int)(tWorld.fY + tButton.fY + tButton.fH * 0.5f);
	CHECK(xuiNumericInputSetChange(tTest.pNumeric, onChange, &tTest) == XUI_OK);
	iFirst = checkStopAfterTransfer(&tTest, 1);
	iSecond = checkStopAfterTransfer(&tTest, 2);
	iOther = checkOtherStops(&tTest);
	CHECK(xuiNumericInputSetChange(tTest.pNumeric, NULL, NULL) == XUI_OK);
	return iFirst | iSecond | iOther;
}

int main(void)
{
	xui_test_proxy_state_t tProxy;
	xui_context pContext = NULL;
	int iResult;

	xuiTestProxyInit(&tProxy);
	CHECK(xuiCreate(&pContext) == XUI_OK);
	iResult = run(pContext, &tProxy.tProxy);
	xuiDestroy(pContext);
	return iResult;
}
