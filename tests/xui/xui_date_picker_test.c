#include "xui.h"
#include "xui_internal.h"
#include "xui_test_proxy.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_date_picker_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

#define XUI_TEST_EXPECT(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_date_picker_test failed: %s\n", (msg)); \
			iFailed = 1; \
		} \
	} while ( 0 )

typedef struct xui_date_picker_test_events_t {
	int iChanging;
	int iChange;
	int iCommit;
	int iCancel;
	int iClear;
	xtime tStart;
	xtime tEnd;
	int iMode;
} xui_date_picker_test_events_t;

typedef struct xui_date_picker_destroy_test_t {
	xui_widget* ppWidget;
	int iCount;
	int bSawClosed;
} xui_date_picker_destroy_test_t;

typedef struct xui_date_picker_event_destroy_test_t {
	xui_widget* ppWidget;
	int iEventType;
	int iCount;
} xui_date_picker_event_destroy_test_t;

static int __xuiDatePickerRectEq(xui_rect_t tRect, float fX, float fY, float fW, float fH)
{
	return (tRect.fX == fX) && (tRect.fY == fY) && (tRect.fW == fW) && (tRect.fH == fH);
}

static int __xuiDatePickerTimeFieldsFit(xui_widget pPicker, int iPanel, int iCount)
{
	xui_rect_t tPanel;
	xui_rect_t tField;
	int i;

	tPanel = xuiDatePickerGetTimePanelRect(pPicker, iPanel);
	if ( tPanel.fW <= 0.0f || tPanel.fH <= 0.0f ) return 0;
	for ( i = 0; i < iCount; i++ ) {
		tField = xuiDatePickerGetTimeRect(pPicker, iPanel, i);
		if ( tField.fW <= 0.0f || tField.fH <= 0.0f ) return 0;
		if ( tField.fX < tPanel.fX + 10.0f ) return 0;
		if ( tField.fX + tField.fW > tPanel.fX + tPanel.fW - 10.0f ) return 0;
		if ( tField.fY - 18.0f < tPanel.fY + 24.0f ) return 0;
		if ( tField.fY + tField.fH > tPanel.fY + tPanel.fH - 6.0f ) return 0;
	}
	return 1;
}

static int __xuiDatePickerSameValueSettersStayClean(xui_widget pPicker)
{
	xui_widget pPanel;
	xui_widget pPopup;
	xui_font pFont;
	xtime tValue;
	xtime tStart;
	xtime tEnd;
	xtime tMin;
	xtime tMax;
	float fBorderWidth;
	uint32_t arrColors[6];
	uint32_t arrBorderColors[3];
	uint32_t arrArrowColors[2];
	uint32_t arrPopupColors[11];
	int bHasMin;
	int bHasMax;
	int iRet;

	pPanel = xuiDatePickerGetPanelWidget(pPicker);
	pPopup = xuiDatePickerGetPopupWidget(pPicker);
	if ( pPanel == NULL || pPopup == NULL ) return 0;
	pFont = xuiDatePickerGetFont(pPicker);
	tValue = xuiDatePickerGetValue(pPicker);
	iRet = xuiDatePickerGetRangeValue(pPicker, &tStart, &tEnd);
	if ( iRet == XUI_OK ) iRet = xuiDatePickerGetLimitRange(pPicker, &bHasMin, &tMin, &bHasMax, &tMax);
	if ( iRet == XUI_OK ) iRet = xuiDatePickerGetMetrics(pPicker, &fBorderWidth);
	if ( iRet == XUI_OK ) iRet = xuiDatePickerGetColors(pPicker,
		&arrColors[0], &arrColors[1], &arrColors[2], &arrColors[3], &arrColors[4], &arrColors[5]);
	if ( iRet == XUI_OK ) iRet = xuiDatePickerGetBorderColors(pPicker,
		&arrBorderColors[0], &arrBorderColors[1], &arrBorderColors[2]);
	if ( iRet == XUI_OK ) iRet = xuiDatePickerGetArrowColors(pPicker,
		&arrArrowColors[0], &arrArrowColors[1]);
	if ( iRet == XUI_OK ) iRet = xuiDatePickerGetPopupColors(pPicker,
		&arrPopupColors[0], &arrPopupColors[1], &arrPopupColors[2], &arrPopupColors[3],
		&arrPopupColors[4], &arrPopupColors[5], &arrPopupColors[6], &arrPopupColors[7],
		&arrPopupColors[8], &arrPopupColors[9], &arrPopupColors[10]);
	if ( iRet != XUI_OK ) return 0;
	xuiWidgetClearDirty(pPicker, XUI_WIDGET_DIRTY_ALL);
	xuiWidgetClearDirty(pPanel, XUI_WIDGET_DIRTY_ALL);
	xuiWidgetClearDirty(pPopup, XUI_WIDGET_DIRTY_ALL);
	iRet = xuiDatePickerSetMode(pPicker, xuiDatePickerGetMode(pPicker));
	if ( iRet == XUI_OK ) iRet = xuiDatePickerSetNullable(pPicker, xuiDatePickerGetNullable(pPicker));
	if ( iRet == XUI_OK ) iRet = xuiDatePickerSetValue(pPicker, tValue);
	if ( iRet == XUI_OK ) iRet = xuiDatePickerSetRangeValue(pPicker, tStart, tEnd);
	if ( iRet == XUI_OK ) iRet = xuiDatePickerClearValue(pPicker);
	if ( iRet == XUI_OK ) iRet = xuiDatePickerSetLimitRange(pPicker, bHasMin, tMin, bHasMax, tMax);
	if ( iRet == XUI_OK ) iRet = xuiDatePickerSetFormat(pPicker, NULL);
	if ( iRet == XUI_OK ) iRet = xuiDatePickerSetRangeSeparator(pPicker, xuiDatePickerGetRangeSeparator(pPicker));
	if ( iRet == XUI_OK ) iRet = xuiDatePickerSetShowSecond(pPicker, xuiDatePickerGetShowSecond(pPicker));
	if ( iRet == XUI_OK ) iRet = xuiDatePickerSetFirstDayOfWeek(pPicker, xuiDatePickerGetFirstDayOfWeek(pPicker));
	if ( iRet == XUI_OK ) iRet = xuiDatePickerSetDefaultRangeSpan(pPicker, xuiDatePickerGetDefaultRangeSpan(pPicker));
	if ( iRet == XUI_OK ) iRet = xuiDatePickerSetPopupSize(pPicker, 0.0f, 0.0f);
	if ( iRet == XUI_OK ) iRet = xuiDatePickerSetPopupPlacement(pPicker, xuiDatePickerGetPopupPlacement(pPicker));
	if ( iRet == XUI_OK ) iRet = xuiDatePickerSetMetrics(pPicker, fBorderWidth);
	if ( iRet == XUI_OK ) iRet = xuiDatePickerSetColors(pPicker,
		arrColors[0], arrColors[1], arrColors[2], arrColors[3], arrColors[4], arrColors[5]);
	if ( iRet == XUI_OK ) iRet = xuiDatePickerSetBorderColors(pPicker,
		arrBorderColors[0], arrBorderColors[1], arrBorderColors[2]);
	if ( iRet == XUI_OK ) iRet = xuiDatePickerSetArrowColors(pPicker,
		arrArrowColors[0], arrArrowColors[1]);
	if ( iRet == XUI_OK ) iRet = xuiDatePickerSetPopupColors(pPicker,
		arrPopupColors[0], arrPopupColors[1], arrPopupColors[2], arrPopupColors[3],
		arrPopupColors[4], arrPopupColors[5], arrPopupColors[6], arrPopupColors[7],
		arrPopupColors[8], arrPopupColors[9], arrPopupColors[10]);
	if ( iRet == XUI_OK ) iRet = xuiDatePickerSetFont(pPicker, pFont);
	return iRet == XUI_OK && xuiWidgetGetDirtyFlags(pPicker) == 0u &&
		xuiWidgetGetDirtyFlags(pPanel) == 0u && xuiWidgetGetDirtyFlags(pPopup) == 0u;
}

static xtime __xuiDatePickerTestTime(int iHour, int iMinute, int iSecond)
{
	return (xtime)iHour * XRT_TIME_HOUR + (xtime)iMinute * XRT_TIME_MINUTE + (xtime)iSecond * XRT_TIME_SECOND;
}

static xtime __xuiDatePickerTestDateTime(int64 iYear, int iMonth, int iDay, int iHour, int iMinute, int iSecond)
{
	xtime tDate = 0;
	(void)xrtDate(iYear, iMonth, iDay, &tDate);
	return tDate + __xuiDatePickerTestTime(iHour, iMinute, iSecond);
}

static xtime __xuiDatePickerTestDate(int64 iYear, int iMonth, int iDay)
{
	xtime tDate = 0;
	(void)xrtDate(iYear, iMonth, iDay, &tDate);
	return tDate;
}

static void __xuiDatePickerChanging(xui_widget pWidget, xtime tStart, xtime tEnd, int iMode, void* pUser)
{
	xui_date_picker_test_events_t* pEvents;

	(void)pWidget;
	pEvents = (xui_date_picker_test_events_t*)pUser;
	pEvents->iChanging++;
	pEvents->tStart = tStart;
	pEvents->tEnd = tEnd;
	pEvents->iMode = iMode;
}

static void __xuiDatePickerCloseOnChanging(xui_widget pWidget, xtime tStart, xtime tEnd, int iMode, void* pUser)
{
	__xuiDatePickerChanging(pWidget, tStart, tEnd, iMode, pUser);
	(void)xuiDatePickerClose(pWidget);
}

static void __xuiDatePickerChange(xui_widget pWidget, xtime tStart, xtime tEnd, int iMode, void* pUser)
{
	xui_date_picker_test_events_t* pEvents;

	(void)pWidget;
	pEvents = (xui_date_picker_test_events_t*)pUser;
	pEvents->iChange++;
	pEvents->tStart = tStart;
	pEvents->tEnd = tEnd;
	pEvents->iMode = iMode;
}

static void __xuiDatePickerCommit(xui_widget pWidget, xtime tStart, xtime tEnd, int iMode, void* pUser)
{
	xui_date_picker_test_events_t* pEvents;

	(void)pWidget;
	pEvents = (xui_date_picker_test_events_t*)pUser;
	pEvents->iCommit++;
	pEvents->tStart = tStart;
	pEvents->tEnd = tEnd;
	pEvents->iMode = iMode;
}

static void __xuiDatePickerCancel(xui_widget pWidget, xtime tStart, xtime tEnd, int iMode, void* pUser)
{
	xui_date_picker_test_events_t* pEvents;

	(void)pWidget;
	pEvents = (xui_date_picker_test_events_t*)pUser;
	pEvents->iCancel++;
	pEvents->tStart = tStart;
	pEvents->tEnd = tEnd;
	pEvents->iMode = iMode;
}

static void __xuiDatePickerClear(xui_widget pWidget, xtime tStart, xtime tEnd, int iMode, void* pUser)
{
	xui_date_picker_test_events_t* pEvents;

	(void)pWidget;
	pEvents = (xui_date_picker_test_events_t*)pUser;
	pEvents->iClear++;
	pEvents->tStart = tStart;
	pEvents->tEnd = tEnd;
	pEvents->iMode = iMode;
}

static void __xuiDatePickerDestroyOnCommit(xui_widget pWidget, xtime tStart, xtime tEnd, int iMode, void* pUser)
{
	xui_date_picker_destroy_test_t* pDestroy;

	(void)tStart;
	(void)tEnd;
	(void)iMode;
	pDestroy = (xui_date_picker_destroy_test_t*)pUser;
	if ( pDestroy == NULL ) return;
	pDestroy->iCount++;
	pDestroy->bSawClosed = !xuiDatePickerIsOpen(pWidget);
	xuiWidgetDestroy(pWidget);
	if ( pDestroy->ppWidget != NULL ) *pDestroy->ppWidget = NULL;
}

static int __xuiDatePickerDestroyVictimOnEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_date_picker_event_destroy_test_t* pDestroy = (xui_date_picker_event_destroy_test_t*)pUser;
	xui_widget pVictim;

	(void)pWidget;
	if ( (pDestroy == NULL) || (pEvent == NULL) || (pEvent->iType != pDestroy->iEventType) ||
	     (pDestroy->ppWidget == NULL) || (*pDestroy->ppWidget == NULL) ) return XUI_OK;
	pVictim = *pDestroy->ppWidget;
	*pDestroy->ppWidget = NULL;
	pDestroy->iCount++;
	xuiWidgetDestroy(pVictim);
	return XUI_OK;
}

static int __xuiDatePickerRender(xui_context pContext, xui_surface pTarget)
{
	xui_rect_i_t tFullRect;

	tFullRect = (xui_rect_i_t){0, 0, 760, 620};
	return xuiRender(pContext, pTarget, &tFullRect, 1);
}

static int __xuiDatePickerClick(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = xuiInputPointerDown(pContext, (int)floorf(fX + 0.5f), (int)floorf(fY + 0.5f),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInputPointerUp(pContext, (int)floorf(fX + 0.5f), (int)floorf(fY + 0.5f),
		XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiDatePickerDispatchDown(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = xuiInputPointerDown(pContext, (int)floorf(fX + 0.5f), (int)floorf(fY + 0.5f),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiDatePickerClickPanelRect(xui_context pContext, xui_widget pPanel, xui_rect_t tRect)
{
	xui_rect_t tWorld;

	tWorld = xuiWidgetGetWorldRect(pPanel);
	return __xuiDatePickerClick(pContext, tWorld.fX + tRect.fX + tRect.fW * 0.5f, tWorld.fY + tRect.fY + tRect.fH * 0.5f);
}

static int __xuiDatePickerInputKey(xui_context pContext, int iKey)
{
	int iRet;

	iRet = xuiInputKeyDown(pContext, iKey, 0);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiDatePickerInputText(xui_context pContext, const char* sText)
{
	int iRet;

	if ( sText == NULL ) return XUI_OK;
	while ( *sText != '\0' ) {
		iRet = xuiInputText(pContext, (uint32_t)(unsigned char)*sText++);
		if ( iRet != XUI_OK ) return iRet;
		iRet = xuiDispatchPendingEvents(pContext);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiDatePickerDispatchTextPacket(xui_context pContext, xui_widget pPanel, const char* sText)
{
	xui_event_t tEvent = {0};
	size_t iLen = strlen(sText);

	if ( iLen >= sizeof(tEvent.sText) ) return XUI_ERROR_INVALID_ARGUMENT;
	tEvent.iSize = sizeof(tEvent);
	tEvent.iType = XUI_EVENT_TEXT;
	tEvent.pTarget = pPanel;
	tEvent.iTextSize = (int)iLen;
	memcpy(tEvent.sText, sText, iLen + 1);
	return xuiDispatchEvent(pContext, &tEvent);
}

static int __xuiDatePickerInputWheel(xui_context pContext, xui_widget pPanel, xui_rect_t tRect, float fWheelY)
{
	xui_rect_t tWorld;
	int iRet;

	tWorld = xuiWidgetGetWorldRect(pPanel);
	iRet = xuiInputPointerWheel(pContext,
		(int)floorf(tWorld.fX + tRect.fX + tRect.fW * 0.5f + 0.5f),
		(int)floorf(tWorld.fY + tRect.fY + tRect.fH * 0.5f + 0.5f),
		0.0f, fWheelY, 0);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static void __xuiDatePickerHeaderFieldRects(xui_widget pPicker, int iPanel, xui_rect_t* pYear, xui_rect_t* pMonth)
{
	xui_rect_t tPanel;
	float fHeaderH;
	float fButtonW;
	float fYearW;
	float fMonthW;
	float fGap;
	float fComboW;
	float fComboX;

	tPanel = xuiDatePickerGetCalendarPanelRect(pPicker, iPanel);
	fHeaderH = 32.0f;
	fButtonW = 28.0f;
	fYearW = 112.0f;
	fMonthW = 62.0f;
	fGap = 6.0f;
	fComboW = fYearW + fMonthW + fGap;
	if ( fComboW > tPanel.fW - fButtonW * 2.0f - 12.0f ) {
		fComboW = tPanel.fW - fButtonW * 2.0f - 12.0f;
		if ( fComboW < 104.0f ) fComboW = 104.0f;
		fYearW = (fComboW - fGap) * 0.64f;
		fMonthW = fComboW - fGap - fYearW;
	}
	fComboX = tPanel.fX + (tPanel.fW - fComboW) * 0.5f;
	if ( pYear != NULL ) *pYear = (xui_rect_t){fComboX, tPanel.fY + 4.0f, fYearW, fHeaderH - 8.0f};
	if ( pMonth != NULL ) *pMonth = (xui_rect_t){fComboX + fYearW + fGap, tPanel.fY + 4.0f, fMonthW, fHeaderH - 8.0f};
}

static xui_rect_t __xuiDatePickerMonthOptionRect(xui_widget pPicker, int iPanel, int iIndex)
{
	xui_rect_t tCalendar;
	xui_rect_t tMonth;
	xui_rect_t tDrop;
	float fPopupH;
	float fCellW;
	float fCellH;

	__xuiDatePickerHeaderFieldRects(pPicker, iPanel, NULL, &tMonth);
	tCalendar = xuiDatePickerGetCalendarPanelRect(pPicker, iPanel);
	(void)xuiDatePickerGetPopupSize(pPicker, NULL, &fPopupH);
	tDrop = (xui_rect_t){tMonth.fX + tMonth.fW - 144.0f, tMonth.fY + tMonth.fH + 2.0f, 144.0f, 96.0f};
	if ( tDrop.fX < tCalendar.fX + 2.0f ) tDrop.fX = tCalendar.fX + 2.0f;
	if ( tDrop.fX + tDrop.fW > tCalendar.fX + tCalendar.fW - 2.0f ) tDrop.fX = tCalendar.fX + tCalendar.fW - tDrop.fW - 2.0f;
	if ( tDrop.fY + tDrop.fH > fPopupH - 50.0f ) tDrop.fY = fPopupH - 50.0f - tDrop.fH;
	if ( tDrop.fY < tMonth.fY + tMonth.fH + 2.0f ) tDrop.fY = tMonth.fY + tMonth.fH + 2.0f;
	fCellW = tDrop.fW / 3.0f;
	fCellH = tDrop.fH / 4.0f;
	return (xui_rect_t){tDrop.fX + (float)(iIndex % 3) * fCellW, tDrop.fY + (float)(iIndex / 3) * fCellH, fCellW, fCellH};
}

static int __xuiDatePickerFindDay(xui_widget pPicker, int iPanel, xtime tDay)
{
	int i;

	for ( i = 0; i < 42; i++ ) {
		if ( xuiDatePickerGetDayValue(pPicker, iPanel, i) == xrtDatePart(tDay) ) {
			return i;
		}
	}
	return -1;
}

typedef struct xui_date_picker_reopen_test_t {
	xui_date_picker_test_events_t* pEvents;
	xui_widget pPicker;
	int bArmed;
	int iResult;
	int bSawOwnerFocus;
} xui_date_picker_reopen_test_t;

static void __xuiDatePickerReopenOnChanging(xui_widget pWidget, xtime tStart, xtime tEnd, int iMode, void* pUser)
{
	xui_date_picker_reopen_test_t* pTest = (xui_date_picker_reopen_test_t*)pUser;
	__xuiDatePickerChanging(pWidget, tStart, tEnd, iMode, pTest->pEvents);
	if ( !pTest->bArmed ) return;
	pTest->bArmed = 0;
	pTest->iResult = xuiDatePickerClose(pWidget);
	if ( pTest->iResult == XUI_OK ) pTest->iResult = xuiDatePickerOpen(pWidget);
}

static void __xuiDatePickerReopenOnPopupClose(xui_widget pPopup, int bOpen, void* pUser)
{
	xui_date_picker_reopen_test_t* pTest = (xui_date_picker_reopen_test_t*)pUser;
	if ( bOpen || !pTest->bArmed ) return;
	pTest->bArmed = 0;
	pTest->bSawOwnerFocus = xuiGetFocusWidget(xuiWidgetGetContext(pPopup)) == pTest->pPicker;
	pTest->iResult = xuiDatePickerOpen(pTest->pPicker);
}

static int __xuiDatePickerTestDraftOwnership(xui_context pContext, xui_widget pRoot)
{
	xui_widget pPicker = NULL;
	xui_widget pPanel;
	xui_widget pPopup;
	xui_date_picker_test_events_t tEvents = {0};
	xui_date_picker_reopen_test_t tReopen = {.pEvents = &tEvents, .iResult = XUI_OK};
	xui_date_picker_desc_t tDesc = {.iSize = sizeof(tDesc), .iMode = XUI_DATE_PICKER_MODE_DATE_RANGE};
	xtime tMay18 = __xuiDatePickerTestDate(2026, 5, 18);
	xtime tMay31 = __xuiDatePickerTestDate(2026, 5, 31);
	xtime tJune5 = __xuiDatePickerTestDate(2026, 6, 5);
	xtime tDateTime = __xuiDatePickerTestDateTime(2026, 5, 18, 14, 30, 0);
	xtime tStart;
	xtime tEnd;
	xui_rect_t tWorld;
	xui_rect_t tCell;
	int iX;
	int iY;
	int iDay;
	int iFailed = 0;

	XUI_TEST_CHECK(xuiDatePickerCreate(pContext, &pPicker, &tDesc) == XUI_OK &&
		xuiWidgetSetRect(pPicker, (xui_rect_t){64, 72, 210, 30}) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pPicker) == XUI_OK &&
		xuiDatePickerSetChanging(pPicker, __xuiDatePickerChanging, &tEvents) == XUI_OK &&
		xuiDatePickerSetChange(pPicker, __xuiDatePickerChange, &tEvents) == XUI_OK &&
		xuiDatePickerSetCommit(pPicker, __xuiDatePickerCommit, &tEvents) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK && xuiSetFocusWidget(pContext, pPicker) == XUI_OK,
		"draft ownership fixture");
	pPanel = xuiDatePickerGetPanelWidget(pPicker);
	pPopup = xuiDatePickerGetPopupWidget(pPicker);
	tReopen.pPicker = pPicker;

	XUI_TEST_CHECK(xuiDatePickerSetRangeValue(pPicker, tMay31, tMay31) == XUI_OK &&
		xuiDatePickerOpen(pPicker) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		xuiGetFocusWidget(pContext) == pPanel &&
		__xuiDatePickerInputKey(pContext, XUI_KEY_RIGHT) == XUI_OK &&
		__xuiDatePickerInputKey(pContext, XUI_KEY_RIGHT) == XUI_OK &&
		xuiDatePickerGetRangeValue(pPicker, &tStart, &tEnd) == XUI_OK,
		"move the range endpoint twice across the month boundary");
	XUI_TEST_EXPECT(tEvents.iChanging == 2 && tEvents.tStart == tMay31 &&
		tEvents.tEnd == __xuiDatePickerTestDate(2026, 6, 2),
		"calendar arrows keep moving the same endpoint after range normalization swaps it");
	XUI_TEST_EXPECT(xuiDatePickerIsOpen(pPicker) && tStart == tMay31 && tEnd == tMay31 &&
		tEvents.iChange == 0 && tEvents.iCommit == 0, "range arrows change only the draft");
	XUI_TEST_CHECK(__xuiDatePickerInputKey(pContext, XUI_KEY_ENTER) == XUI_OK &&
		xuiDatePickerGetRangeValue(pPicker, &tStart, &tEnd) == XUI_OK, "confirm keyboard range");
	XUI_TEST_EXPECT(!xuiDatePickerIsOpen(pPicker) && xuiGetFocusWidget(pContext) == pPicker &&
		tStart == tMay31 && tEnd == __xuiDatePickerTestDate(2026, 6, 2) &&
		tEvents.iChange == 1 && tEvents.iCommit == 1, "Enter commits the final range once and restores focus");

	tEvents = (xui_date_picker_test_events_t){0};
	XUI_TEST_CHECK(xuiDatePickerSetRangeValue(pPicker, tMay18, tMay18 + 2 * XRT_TIME_DAY) == XUI_OK &&
		xuiDatePickerOpen(pPicker) == XUI_OK && xuiLayout(pContext) == XUI_OK, "open for lost day capture");
	iDay = __xuiDatePickerFindDay(pPicker, 1, tJune5);
	XUI_TEST_CHECK(iDay >= 0, "find right-hand calendar day");
	tCell = xuiDatePickerGetDayRect(pPicker, 1, iDay);
	tWorld = xuiWidgetGetWorldRect(pPanel);
	iX = (int)(tWorld.fX + tCell.fX + tCell.fW * 0.5f);
	iY = (int)(tWorld.fY + tCell.fY + tCell.fH * 0.5f);
	XUI_TEST_CHECK(__xuiDatePickerDispatchDown(pContext, iX, iY) == XUI_OK &&
		xuiGetPointerCapture(pContext) == pPanel &&
		xuiReleasePointerCapture(pContext, pPanel) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiInputPointerUp(pContext, iX, iY, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK, "lose capture and then release the old day press");
	XUI_TEST_EXPECT(tEvents.iChanging == 0 && xuiDatePickerGetActivePart(pPicker) == XUI_DATE_PICKER_PART_NONE,
		"release after capture loss does not select a day");
	XUI_TEST_CHECK(__xuiDatePickerInputKey(pContext, XUI_KEY_LEFT) == XUI_OK, "move range after capture loss");
	XUI_TEST_EXPECT(tEvents.iChanging == 1 && tEvents.tStart == tMay18 - XRT_TIME_DAY &&
		tEvents.tEnd == tMay18 + 2 * XRT_TIME_DAY,
		"lost day press does not redirect keyboard input to the other range endpoint");
	iDay = __xuiDatePickerFindDay(pPicker, 1, tJune5);
	XUI_TEST_CHECK(iDay >= 0 && __xuiDatePickerClickPanelRect(pContext, pPanel,
		xuiDatePickerGetDayRect(pPicker, 1, iDay)) == XUI_OK, "fresh click after losing capture");
	XUI_TEST_EXPECT(xuiDatePickerIsOpen(pPicker) && tEvents.iChanging == 2 &&
		tEvents.tEnd == tJune5 && tEvents.iChange == 0 && tEvents.iCommit == 0,
		"fresh day press changes only the range draft");
	XUI_TEST_CHECK(__xuiDatePickerInputKey(pContext, XUI_KEY_ESCAPE) == XUI_OK &&
		xuiDatePickerGetRangeValue(pPicker, &tStart, &tEnd) == XUI_OK &&
		tStart == tMay18 && tEnd == tMay18 + 2 * XRT_TIME_DAY && !xuiDatePickerIsOpen(pPicker),
		"Escape discards the unconfirmed range");

	tEvents = (xui_date_picker_test_events_t){0};
	XUI_TEST_CHECK(xuiDatePickerSetMode(pPicker, XUI_DATE_PICKER_MODE_DATE) == XUI_OK &&
		xuiDatePickerSetValue(pPicker, tMay31) == XUI_OK && xuiDatePickerOpen(pPicker) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK, "open for held cell during PageDown");
	iDay = __xuiDatePickerFindDay(pPicker, 0, tMay18);
	XUI_TEST_CHECK(iDay >= 0, "find the day pressed before paging");
	tCell = xuiDatePickerGetDayRect(pPicker, 0, iDay);
	tWorld = xuiWidgetGetWorldRect(pPanel);
	iX = (int)(tWorld.fX + tCell.fX + tCell.fW * 0.5f);
	iY = (int)(tWorld.fY + tCell.fY + tCell.fH * 0.5f);
	XUI_TEST_CHECK(__xuiDatePickerDispatchDown(pContext, iX, iY) == XUI_OK &&
		__xuiDatePickerInputKey(pContext, XUI_KEY_PAGE_DOWN) == XUI_OK &&
		xuiDatePickerGetDayValue(pPicker, 0, iDay) != tMay18 &&
		xuiInputPointerUp(pContext, iX, iY, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK, "page the calendar and release in the same cell");
	XUI_TEST_EXPECT(tEvents.iChanging == 1 && tEvents.tStart == __xuiDatePickerTestDate(2026, 6, 30) &&
		xuiDatePickerGetValue(pPicker) == tMay31 && xuiDatePickerIsOpen(pPicker),
		"reused day cell cannot overwrite the keyboard draft");
	XUI_TEST_CHECK(__xuiDatePickerInputKey(pContext, XUI_KEY_ENTER) == XUI_OK, "confirm paged date");
	XUI_TEST_EXPECT(xuiDatePickerGetValue(pPicker) == __xuiDatePickerTestDate(2026, 6, 30),
		"Enter confirms the keyboard draft rather than the date under the old press");

	tEvents = (xui_date_picker_test_events_t){0};
	XUI_TEST_CHECK(xuiDatePickerOpen(pPicker) == XUI_OK && xuiLayout(pContext) == XUI_OK,
		"open before replacing the draft under a held OK");
	tCell = xuiDatePickerGetFooterRect(pPicker, XUI_DATE_PICKER_FOOTER_OK);
	tWorld = xuiWidgetGetWorldRect(pPanel);
	iX = (int)(tWorld.fX + tCell.fX + tCell.fW * 0.5f);
	iY = (int)(tWorld.fY + tCell.fY + tCell.fH * 0.5f);
	XUI_TEST_CHECK(__xuiDatePickerDispatchDown(pContext, iX, iY) == XUI_OK &&
		xuiDatePickerSetValue(pPicker, tMay18) == XUI_OK &&
		xuiInputPointerUp(pContext, iX, iY, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK, "replace the draft between OK press and release");
	XUI_TEST_EXPECT(xuiDatePickerIsOpen(pPicker) && tEvents.iChanging == 0 &&
		tEvents.iChange == 0 && tEvents.iCommit == 0, "held OK cannot confirm a programmatically replaced draft");
	XUI_TEST_CHECK(xuiDatePickerClose(pPicker) == XUI_OK, "close after checking held OK");

	tEvents = (xui_date_picker_test_events_t){0};
	tReopen.bArmed = 1;
	XUI_TEST_CHECK(xuiDatePickerSetMode(pPicker, XUI_DATE_PICKER_MODE_DATETIME) == XUI_OK &&
		xuiDatePickerSetValue(pPicker, tDateTime) == XUI_OK &&
		xuiDatePickerSetChanging(pPicker, __xuiDatePickerReopenOnChanging, &tReopen) == XUI_OK &&
		xuiDatePickerOpen(pPicker) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		__xuiDatePickerClickPanelRect(pContext, pPanel, xuiDatePickerGetTimeRect(pPicker, 0, 0)) == XUI_OK &&
		__xuiDatePickerInputText(pContext, "09") == XUI_OK, "enter pending hour before clicking OK");
	XUI_TEST_CHECK(__xuiDatePickerClickPanelRect(pContext, pPanel,
		xuiDatePickerGetFooterRect(pPicker, XUI_DATE_PICKER_FOOTER_OK)) == XUI_OK &&
		!tReopen.bArmed && tReopen.iResult == XUI_OK, "changing callback closes and reopens");
	XUI_TEST_EXPECT(xuiDatePickerIsOpen(pPicker) && xuiGetFocusWidget(pContext) == pPanel &&
		tEvents.iChanging == 1 && tEvents.tStart == __xuiDatePickerTestDateTime(2026, 5, 18, 9, 30, 0) &&
		tEvents.iChange == 0 && tEvents.iCommit == 0 && xuiDatePickerGetValue(pPicker) == tDateTime,
		"OK from the old popup cannot confirm or close the replacement draft");
	XUI_TEST_CHECK(xuiDatePickerClose(pPicker) == XUI_OK &&
		xuiDatePickerSetChanging(pPicker, __xuiDatePickerChanging, &tEvents) == XUI_OK &&
		xuiSetFocusWidget(pContext, pPicker) == XUI_OK &&
		xuiDatePickerOpen(pPicker) == XUI_OK && xuiLayout(pContext) == XUI_OK,
		"open a fresh draft before popup close reentry");

	tEvents = (xui_date_picker_test_events_t){0};
	tReopen.bArmed = 1;
	XUI_TEST_CHECK(xuiPopupSetChange(pPopup, __xuiDatePickerReopenOnPopupClose, &tReopen) == XUI_OK &&
		__xuiDatePickerInputKey(pContext, XUI_KEY_RIGHT) == XUI_OK &&
		__xuiDatePickerInputKey(pContext, XUI_KEY_ENTER) == XUI_OK &&
		!tReopen.bArmed && tReopen.iResult == XUI_OK && tReopen.bSawOwnerFocus,
		"popup close callback reopens during confirmation after focus restoration");
	XUI_TEST_EXPECT(xuiDatePickerIsOpen(pPicker) && xuiGetFocusWidget(pContext) == pPanel &&
		xuiDatePickerGetValue(pPicker) == tDateTime && tEvents.iChange == 0 && tEvents.iCommit == 0,
		"superseded confirmation does not commit the replacement draft");
	XUI_TEST_CHECK(xuiPopupSetChange(pPopup, NULL, NULL) == XUI_OK &&
		__xuiDatePickerInputKey(pContext, XUI_KEY_RIGHT) == XUI_OK &&
		__xuiDatePickerInputKey(pContext, XUI_KEY_ENTER) == XUI_OK, "confirm a fresh keyboard selection after reopening");
	XUI_TEST_EXPECT(!xuiDatePickerIsOpen(pPicker) && xuiGetFocusWidget(pContext) == pPicker &&
		xuiDatePickerGetValue(pPicker) == tDateTime + XRT_TIME_DAY &&
		tEvents.iChange == 1 && tEvents.iCommit == 1, "fresh confirmation commits once after reentry");

cleanup:
	if ( pPicker != NULL ) xuiWidgetDestroy(pPicker);
	return iFailed;
}

static int __xuiDatePickerFindAccessible(xui_widget pPanel, const char* sName,
	xui_accessible_node_t* pNode)
{
	int iCount = xuiWidgetGetAccessibleNodeCount(pPanel);
	int i;

	for ( i = 1; i < iCount; i++ ) {
		*pNode = (xui_accessible_node_t){.iSize = sizeof(*pNode)};
		if ( xuiWidgetGetAccessibleNode(pPanel, i, pNode) == XUI_OK && pNode->sName != NULL &&
		     strcmp(pNode->sName, sName) == 0 ) return 1;
	}
	return 0;
}

static int __xuiDatePickerTestHeaderSelectors(xui_context pContext, xui_widget pRoot)
{
	static const char* const arrNames[] = {"Choose start year", "Choose start month",
		"Choose end year", "Choose end month"};
	xui_date_picker_desc_t tDesc = {.iSize = sizeof(tDesc), .iMode = XUI_DATE_PICKER_MODE_DATE_RANGE,
		.bHasRangeValue = 1};
	xui_widget pPicker = NULL;
	xui_widget pPanel;
	xui_rect_t tBefore;
	xui_rect_t tPress;
	xui_accessible_node_t tNode;
	xui_event_t tRepeat = {.iSize = sizeof(tRepeat), .iType = XUI_EVENT_KEY_DOWN,
		.iKey = XUI_KEY_ENTER, .iFlags = XUI_INTERNAL_EVENT_KEY_REPEAT};
	uint64_t arrIds[4];
	xtime tStart, tEnd;
	int i, j;
	int iFailed = 0;

	tDesc.tStart = __xuiDatePickerTestDate(2026, 5, 20);
	tDesc.tEnd = __xuiDatePickerTestDate(2026, 6, 4);
	XUI_TEST_CHECK(xuiDatePickerCreate(pContext, &pPicker, &tDesc) == XUI_OK &&
		xuiWidgetSetRect(pPicker, (xui_rect_t){16, 16, 200, 30}) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pPicker) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		xuiSetFocusWidget(pContext, pPicker) == XUI_OK &&
		__xuiDatePickerInputKey(pContext, XUI_KEY_F4) == XUI_OK && xuiLayout(pContext) == XUI_OK,
		"open range picker without the pointer");
	pPanel = xuiDatePickerGetPanelWidget(pPicker);
	tRepeat.pTarget = pPanel;
	XUI_TEST_CHECK(__xuiDatePickerInputKey(pContext, XUI_KEY_TAB) == XUI_OK &&
		xuiGetFocusWidget(pContext) == pPanel && __xuiDatePickerFindAccessible(pPanel, arrNames[0], &tNode) &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_FOCUSED), "Tab reaches the start year launcher");
	XUI_TEST_CHECK(__xuiDatePickerInputKey(pContext, XUI_KEY_ENTER) == XUI_OK &&
		xuiDispatchEvent(pContext, &tRepeat) == XUI_OK &&
		__xuiDatePickerFindAccessible(pPanel, "2026", &tNode) &&
		__xuiDatePickerInputText(pContext, "2025") == XUI_OK &&
		__xuiDatePickerInputKey(pContext, XUI_KEY_ENTER) == XUI_OK &&
		__xuiDatePickerFindDay(pPicker, 0, __xuiDatePickerTestDate(2025, 5, 20)) >= 0 &&
		__xuiDatePickerFindDay(pPicker, 1, tDesc.tEnd) >= 0,
		"keyboard year edit survives autorepeat and browses just the start calendar");
	for ( i = 0; i < 4; ++i ) {
		if ( i != 0 ) XUI_TEST_CHECK(__xuiDatePickerInputKey(pContext, XUI_KEY_TAB) == XUI_OK, "next header stop");
		XUI_TEST_CHECK(__xuiDatePickerFindAccessible(pPanel, arrNames[i], &tNode) &&
			tNode.iRole == XUI_ACCESSIBLE_ROLE_BUTTON && (tNode.iState & XUI_ACCESSIBLE_STATE_FOCUSED),
			"each header stop has a unique focused accessibility button");
		arrIds[i] = tNode.iId;
		for ( j = 0; j < i; ++j ) XUI_TEST_EXPECT(arrIds[i] != arrIds[j], "launcher IDs do not alias");
	}
	tBefore = tNode.tBounds;
	XUI_TEST_CHECK(xuiDatePickerSetPopupSize(pPicker, 700, 330) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		__xuiDatePickerFindAccessible(pPanel, arrNames[3], &tNode) && tNode.iId == arrIds[3] &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_FOCUSED) && tNode.tBounds.fW > 0.0f &&
		tNode.tBounds.fX > tBefore.fX, "range launcher bounds reflow without losing identity or focus");
	XUI_TEST_CHECK(__xuiDatePickerInputKey(pContext, XUI_KEY_SPACE) == XUI_OK &&
		__xuiDatePickerFindAccessible(pPanel, "2026-06", &tNode) && (tNode.iState & XUI_ACCESSIBLE_STATE_FOCUSED) &&
		__xuiDatePickerInputKey(pContext, XUI_KEY_RIGHT) == XUI_OK &&
		__xuiDatePickerInputKey(pContext, XUI_KEY_ENTER) == XUI_OK &&
		__xuiDatePickerFindDay(pPicker, 1, __xuiDatePickerTestDate(2026, 7, 20)) >= 0 &&
		__xuiDatePickerFindDay(pPicker, 0, __xuiDatePickerTestDate(2025, 5, 20)) >= 0,
		"keyboard month chooser browses just the end calendar");
	XUI_TEST_EXPECT(xuiDatePickerGetRangeValue(pPicker, &tStart, &tEnd) == XUI_OK &&
		tStart == tDesc.tStart && tEnd == tDesc.tEnd && xuiDatePickerGetChangingCount(pPicker) == 0 &&
		xuiDatePickerGetCommitCount(pPicker) == 0, "header browsing changes neither draft nor committed range");

	/* A warmed focus-only cycle should not request layout for either widget. */
	xuiWidgetClearDirty(pPicker, XUI_WIDGET_DIRTY_ALL);
	xuiWidgetClearDirty(pPanel, XUI_WIDGET_DIRTY_ALL);
	for ( i = 0; i < 128; ++i ) {
		XUI_TEST_CHECK(xuiInputKeyDown(pContext, XUI_KEY_TAB, XUI_MOD_SHIFT) == XUI_OK &&
			__xuiDatePickerInputKey(pContext, XUI_KEY_TAB) == XUI_OK, "repeat keyboard header traversal");
	}
	XUI_TEST_EXPECT(!((xuiWidgetGetDirtyFlags(pPicker) | xuiWidgetGetDirtyFlags(pPanel)) & XUI_WIDGET_DIRTY_LAYOUT) &&
		__xuiDatePickerFindAccessible(pPanel, arrNames[3], &tNode) && (tNode.iState & XUI_ACCESSIBLE_STATE_FOCUSED),
		"256 warmed focus steps stay on the panel without dirtying layout");

	tPress = tNode.tBounds;
	XUI_TEST_CHECK(__xuiDatePickerClick(pContext, tPress.fX + tPress.fW / 2, tPress.fY + tPress.fH / 2) == XUI_OK &&
		__xuiDatePickerFindAccessible(pPanel, "2026-07", &tNode), "native launcher geometry hits the same pointer target");
	XUI_TEST_CHECK(__xuiDatePickerInputKey(pContext, XUI_KEY_ESCAPE) == XUI_OK && xuiDatePickerIsOpen(pPicker),
		"Escape dismisses only the open month chooser");
	XUI_TEST_CHECK(__xuiDatePickerInputKey(pContext, XUI_KEY_ENTER) == XUI_OK && !xuiDatePickerIsOpen(pPicker) &&
		xuiDatePickerGetRangeValue(pPicker, &tStart, &tEnd) == XUI_OK &&
		tStart == tDesc.tStart && tEnd == tDesc.tEnd && xuiDatePickerGetCommitCount(pPicker) == 1 &&
		xuiDatePickerGetChangeCount(pPicker) == 0, "confirming after browsing commits the untouched draft");
	XUI_TEST_CHECK(xuiDatePickerOpen(pPicker) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		__xuiDatePickerFindAccessible(pPanel, arrNames[3], &tNode), "restore a fresh range draft before holding a press");
	arrIds[3] = tNode.iId;
	tPress = tNode.tBounds;
	XUI_TEST_CHECK(__xuiDatePickerDispatchDown(pContext, tPress.fX + tPress.fW / 2, tPress.fY + tPress.fH / 2) == XUI_OK &&
		xuiGetPointerCapture(pContext) == pPanel && xuiDatePickerClose(pPicker) == XUI_OK &&
		xuiDatePickerOpen(pPicker) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		xuiInputPointerUp(pContext, (int)(tPress.fX + tPress.fW / 2), (int)(tPress.fY + tPress.fH / 2),
			XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK,
		"reopen while a launcher press is held, then release");
	XUI_TEST_EXPECT(xuiGetPointerCapture(pContext) == NULL &&
		xuiWidgetPerformAccessibleAction(pPanel, arrIds[3], XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL) != XUI_OK &&
		__xuiDatePickerFindAccessible(pPanel, arrNames[3], &tNode) && tNode.iId != arrIds[3] &&
		!(tNode.iState & XUI_ACCESSIBLE_STATE_FOCUSED) && xuiDatePickerGetCommitCount(pPicker) == 1,
		"a reopened draft rejects both a stale release and an old launcher command");
	XUI_TEST_CHECK(__xuiDatePickerDispatchDown(pContext, tPress.fX + tPress.fW / 2, tPress.fY + tPress.fH / 2) == XUI_OK &&
		xuiGetPointerCapture(pContext) == pPanel, "hold a launcher on the fresh draft");
	xuiWidgetDestroy(pPicker);
	pPicker = NULL;
	XUI_TEST_EXPECT(xuiGetPointerCapture(pContext) == NULL &&
		xuiInputPointerUp(pContext, (int)(tPress.fX + tPress.fW / 2), (int)(tPress.fY + tPress.fH / 2),
			XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK,
		"destroying the picker retires its captured launcher");

cleanup:
	if ( pPicker != NULL ) xuiWidgetDestroy(pPicker);
	return iFailed;
}

static int __xuiDatePickerTestCalendarItems(xui_context pContext, xui_widget pRoot)
{
	xui_date_picker_desc_t tDesc = {.iSize = sizeof(tDesc), .iMode = XUI_DATE_PICKER_MODE_DATETIME,
		.bHasValue = 1, .bHasMin = 1, .bHasMax = 1};
	xui_widget pPicker = NULL;
	xui_widget pPanel;
	xui_accessible_node_t tNode;
	xui_rect_t tMonth;
	xui_rect_t tOption;
	xui_rect_t tWorld;
	uint64_t iNodeId = 0;
	int iFailed = 0;
	int iBefore;
	int iDay;

	tDesc.tValue = __xuiDatePickerTestDateTime(2026, 5, 20, 9, 0, 0);
	tDesc.tMin = __xuiDatePickerTestDateTime(2026, 5, 12, 12, 15, 20);
	tDesc.tMax = __xuiDatePickerTestDateTime(2026, 6, 26, 16, 30, 40);
	XUI_TEST_CHECK(xuiDatePickerCreate(pContext, &pPicker, &tDesc) == XUI_OK &&
		xuiWidgetSetRect(pPicker, (xui_rect_t){16, 16, 200, 30}) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pPicker) == XUI_OK && xuiDatePickerOpen(pPicker) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK, "open bounded datetime calendar");
	pPanel = xuiDatePickerGetPanelWidget(pPicker);
	iBefore = xuiDatePickerGetChangingCount(pPicker);
	iDay = __xuiDatePickerFindDay(pPicker, 0, tDesc.tMin - XRT_TIME_DAY);
	XUI_TEST_CHECK(iDay >= 0 && __xuiDatePickerClickPanelRect(pContext, pPanel,
		xuiDatePickerGetDayRect(pPicker, 0, iDay)) == XUI_OK, "click day outside minimum");
	XUI_TEST_EXPECT(xuiDatePickerGetChangingCount(pPicker) == iBefore, "out-of-bounds day cannot change draft");
	iDay = __xuiDatePickerFindDay(pPicker, 0, tDesc.tMin);
	XUI_TEST_CHECK(iDay >= 0 && __xuiDatePickerClickPanelRect(pContext, pPanel,
		xuiDatePickerGetDayRect(pPicker, 0, iDay)) == XUI_OK, "click the day containing a midday minimum");
	XUI_TEST_EXPECT(xuiDatePickerGetChangingCount(pPicker) == iBefore + 1 &&
		xuiDatePickerGetValue(pPicker) == tDesc.tValue && xuiDatePickerIsOpen(pPicker),
		"partial minimum day changes only the draft");
	XUI_TEST_EXPECT(__xuiDatePickerFindAccessible(pPanel, "2026-05-12", &tNode) &&
		tNode.iRole == XUI_ACCESSIBLE_ROLE_CELL && tNode.tBounds.fW > 0 &&
		(tNode.iState & (XUI_ACCESSIBLE_STATE_SELECTED | XUI_ACCESSIBLE_STATE_FOCUSED)) ==
		(XUI_ACCESSIBLE_STATE_SELECTED | XUI_ACCESSIBLE_STATE_FOCUSED), "active calendar day has a named focused cell");
	XUI_TEST_EXPECT(__xuiDatePickerFindAccessible(pPanel, "2026-05-11", &tNode) &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_DISABLED) &&
		!(tNode.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE)),
		"out-of-bounds day is exposed but cannot be activated");
	XUI_TEST_CHECK(__xuiDatePickerInputKey(pContext, XUI_KEY_ENTER) == XUI_OK,
		"confirm partial minimum day");
	XUI_TEST_EXPECT(xuiDatePickerGetValue(pPicker) == tDesc.tMin + 40 * XRT_TIME_SECOND &&
		xuiDatePickerGetCommitCount(pPicker) == 1, "confirmation clamps time on the selected boundary day");

	XUI_TEST_CHECK(xuiDatePickerSetValue(pPicker, tDesc.tValue) == XUI_OK &&
		xuiDatePickerOpen(pPicker) == XUI_OK && xuiLayout(pContext) == XUI_OK, "reopen in May");
	__xuiDatePickerHeaderFieldRects(pPicker, 0, NULL, &tMonth);
	iBefore = xuiDatePickerGetChangingCount(pPicker);
	XUI_TEST_CHECK(__xuiDatePickerClickPanelRect(pContext, pPanel, tMonth) == XUI_OK &&
		__xuiDatePickerInputKey(pContext, XUI_KEY_RIGHT) == XUI_OK, "move within open month chooser");
	XUI_TEST_EXPECT(xuiDatePickerGetChangingCount(pPicker) == iBefore,
		"open month chooser owns arrows instead of editing the draft");
	XUI_TEST_EXPECT(__xuiDatePickerFindAccessible(pPanel, "2026-06", &tNode) &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_FOCUSED), "month chooser exposes its keyboard target");
	XUI_TEST_CHECK(__xuiDatePickerInputKey(pContext, XUI_KEY_ENTER) == XUI_OK, "accept keyboard month option");
	XUI_TEST_EXPECT(xuiDatePickerIsOpen(pPicker) && __xuiDatePickerFindDay(pPicker, 0, tDesc.tMax) >= 0 &&
		xuiDatePickerGetChangingCount(pPicker) == iBefore && xuiDatePickerGetValue(pPicker) == tDesc.tValue,
		"month Enter browses June without editing or confirming the date");
	XUI_TEST_CHECK(__xuiDatePickerClickPanelRect(pContext, pPanel, tMonth) == XUI_OK, "open month chooser again");
	tOption = __xuiDatePickerMonthOptionRect(pPicker, 0, 6);
	tWorld = xuiWidgetGetWorldRect(pPanel);
	tWorld.fX += tOption.fX + tOption.fW * 0.5f;
	tWorld.fY += tOption.fY + tOption.fH * 0.5f;
	XUI_TEST_CHECK(__xuiDatePickerDispatchDown(pContext, tWorld.fX, tWorld.fY) == XUI_OK &&
		xuiGetPointerCapture(pContext) == pPanel,
		"hold a month option under capture");
	XUI_TEST_CHECK(__xuiDatePickerInputKey(pContext, XUI_KEY_ESCAPE) == XUI_OK, "dismiss only the month chooser");
	XUI_TEST_EXPECT(xuiGetPointerCapture(pContext) == NULL && xuiDatePickerIsOpen(pPicker),
		"month Escape releases capture without closing calendar");
	XUI_TEST_CHECK(xuiInputPointerUp(pContext, (int)(tWorld.fX + 0.5f), (int)(tWorld.fY + 0.5f),
		XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK,
		"release the dismissed month press");
	XUI_TEST_EXPECT(xuiDatePickerGetChangingCount(pPicker) == iBefore &&
		__xuiDatePickerFindDay(pPicker, 0, tDesc.tMax) >= 0, "stale month release cannot select a day or change the view");
	if ( __xuiDatePickerFindAccessible(pPanel, "2026-06-26", &tNode) ) {
		iNodeId = tNode.iId;
		XUI_TEST_EXPECT(xuiWidgetPerformAccessibleAction(pPanel, iNodeId, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL) == XUI_OK &&
			xuiDatePickerGetChangingCount(pPicker) == iBefore + 1 && xuiDatePickerIsOpen(pPicker) &&
			xuiDatePickerGetValue(pPicker) == tDesc.tValue, "accessible day action uses the draft selection path");
	} else {
		XUI_TEST_EXPECT(0, "named June day is available after leaving the chooser");
	}
	XUI_TEST_CHECK(__xuiDatePickerInputKey(pContext, XUI_KEY_ESCAPE) == XUI_OK, "cancel the current calendar session");
	XUI_TEST_EXPECT(!xuiDatePickerIsOpen(pPicker) && xuiDatePickerGetValue(pPicker) == tDesc.tValue &&
		xuiDatePickerGetCommitCount(pPicker) == 1 && xuiDatePickerGetCancelCount(pPicker) == 1 &&
		xuiWidgetGetAccessibleNodeCount(pPanel) <= 1, "cancel restores value and hides calendar items");
	if ( iNodeId != 0 ) {
		XUI_TEST_EXPECT(xuiWidgetPerformAccessibleAction(pPanel, iNodeId, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL) != XUI_OK,
			"a closed calendar rejects an old accessible action");
	}
	XUI_TEST_EXPECT(xuiDatePickerSetLimits(pPicker, tDesc.tMin, tDesc.tMin + XRT_TIME_SECOND) ==
		XUI_ERROR_INVALID_ARGUMENT && xuiDatePickerGetValue(pPicker) == tDesc.tValue,
		"reject a datetime interval with no representable minute without changing the value");
	XUI_TEST_CHECK(xuiDatePickerSetLimits(pPicker, tDesc.tMin, tDesc.tMax) == XUI_OK &&
		xuiDatePickerSetValue(pPicker, tDesc.tMax + XRT_TIME_DAY) == XUI_OK, "clamp a programmatic datetime to the maximum");
	XUI_TEST_EXPECT(xuiDatePickerGetValue(pPicker) == tDesc.tMax - 40 * XRT_TIME_SECOND,
		"maximum with hidden seconds floors to the last legal minute");
	XUI_TEST_CHECK(xuiDatePickerSetShowSecond(pPicker, 1) == XUI_OK &&
		xuiDatePickerSetLimits(pPicker, tDesc.tMin, tDesc.tMin + XRT_TIME_SECOND) == XUI_OK,
		"seconds make the narrow datetime interval representable");
	XUI_TEST_EXPECT(xuiDatePickerSetShowSecond(pPicker, 0) == XUI_ERROR_INVALID_ARGUMENT &&
		xuiDatePickerGetShowSecond(pPicker) && xuiDatePickerGetValue(pPicker) == tDesc.tMin + XRT_TIME_SECOND,
		"cannot hide seconds if it would put every value outside the bounds");

	XUI_TEST_CHECK(xuiDatePickerClearLimits(pPicker) == XUI_OK &&
		xuiDatePickerSetMode(pPicker, XUI_DATE_PICKER_MODE_DATE) == XUI_OK &&
		xuiDatePickerSetLimits(pPicker, tDesc.tMin, tDesc.tMax) == XUI_OK &&
		xuiDatePickerSetValue(pPicker, tDesc.tValue) == XUI_OK &&
		xuiDatePickerOpen(pPicker) == XUI_OK && xuiLayout(pContext) == XUI_OK, "open date-only calendar with timestamp bounds");
	iBefore = xuiDatePickerGetChangingCount(pPicker);
	iDay = __xuiDatePickerFindDay(pPicker, 0, tDesc.tMin);
	XUI_TEST_CHECK(iDay >= 0 && __xuiDatePickerClickPanelRect(pContext, pPanel,
		xuiDatePickerGetDayRect(pPicker, 0, iDay)) == XUI_OK, "click date-only minimum");
	XUI_TEST_EXPECT(xuiDatePickerGetChangingCount(pPicker) == iBefore + 1,
		"date-only calendar permits the minimum calendar date regardless of time");
	tOption = xuiDatePickerGetNextRect(pPicker, 0);
	tWorld = xuiWidgetGetWorldRect(pPanel);
	tWorld.fX += tOption.fX + tOption.fW * 0.5f;
	tWorld.fY += tOption.fY + tOption.fH * 0.5f;
	XUI_TEST_CHECK(__xuiDatePickerDispatchDown(pContext, tWorld.fX, tWorld.fY) == XUI_OK &&
		xuiGetPointerCapture(pContext) == pPanel && __xuiDatePickerInputKey(pContext, XUI_KEY_PAGE_DOWN) == XUI_OK &&
		xuiInputPointerUp(pContext, (int)(tWorld.fX + 0.5f), (int)(tWorld.fY + 0.5f),
			XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK,
		"hold Next while Page Down changes the visible month");
	XUI_TEST_EXPECT(__xuiDatePickerFindDay(pPicker, 0, __xuiDatePickerTestDate(2026, 6, 12)) >= 0 &&
		xuiGetPointerCapture(pContext) == NULL, "release cannot activate Next for a different visible month");
	XUI_TEST_CHECK(__xuiDatePickerInputKey(pContext, XUI_KEY_ESCAPE) == XUI_OK, "close date-only test calendar");

cleanup:
	if ( pPicker != NULL ) xuiWidgetDestroy(pPicker);
	return iFailed;
}

static int __xuiDatePickerTestTimeLimits(xui_context pContext, xui_widget pRoot)
{
	xui_date_picker_desc_t tDesc = {.iSize = sizeof(tDesc), .iMode = XUI_DATE_PICKER_MODE_TIME,
		.bHasValue = 1, .bHasMin = 1, .bHasMax = 1};
	xui_date_picker_test_events_t tEvents = {0};
	xui_widget pPicker = NULL, pRejected = NULL, pPanel;
	xtime tPast = __xuiDatePickerTestDate(1800, 1, 1);
	xtime tFuture = __xuiDatePickerTestDate(2026, 5, 12);
	xtime tMin = __xuiDatePickerTestTime(9, 15, 20);
	xtime tMax = __xuiDatePickerTestTime(10, 30, 40);
	xtime tLastMinute = XRT_TIME_DAY - XRT_TIME_MINUTE;
	xtime tStart, tEnd;
	int bHasMin, bHasMax, iFailed = 0;

	tDesc.tMin = tFuture + tMin;
	tDesc.tMax = tPast + tMax;
	tDesc.tValue = tPast + XRT_TIME_HOUR;
	XUI_TEST_CHECK(xuiDatePickerCreate(pContext, &pPicker, &tDesc) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pPicker) == XUI_OK &&
		xuiWidgetSetRect(pPicker, (xui_rect_t){20, 20, 200, 30}) == XUI_OK,
		"create minute clock with dates ignored even when raw serial bounds are reversed");
	XUI_TEST_EXPECT(xuiDatePickerGetValue(pPicker) == __xuiDatePickerTestTime(9, 16, 0),
		"time lower bound rounds up to the first representable minute");
	XUI_TEST_CHECK(xuiDatePickerSetValue(pPicker, tFuture + 20 * XRT_TIME_HOUR) == XUI_OK,
		"set a dated clock value above the maximum");
	XUI_TEST_EXPECT(xuiDatePickerGetValue(pPicker) == __xuiDatePickerTestTime(10, 30, 0),
		"time upper bound rounds down to the last representable minute");
	XUI_TEST_EXPECT(xuiDatePickerSetLimits(pPicker, tDesc.tMin, tDesc.tMin + XRT_TIME_SECOND) ==
		XUI_ERROR_INVALID_ARGUMENT, "reject a time interval with no representable minute");
	XUI_TEST_EXPECT(xuiDatePickerSetLimits(pPicker, tPast + tMax, tFuture + tMin) ==
		XUI_ERROR_INVALID_ARGUMENT, "ordered wall-clock bounds do not wrap across midnight");
	XUI_TEST_EXPECT(xuiDatePickerGetLimitRange(pPicker, &bHasMin, &tStart, &bHasMax, &tEnd) == XUI_OK &&
		bHasMin && bHasMax && tStart == tDesc.tMin && tEnd == tDesc.tMax &&
		xuiDatePickerGetValue(pPicker) == __xuiDatePickerTestTime(10, 30, 0),
		"rejected time limits retain the raw dated serial bounds and current value");
	XUI_TEST_EXPECT(xuiDatePickerSetLimitRange(pPicker, 1, tPast + tLastMinute + XRT_TIME_SECOND, 0, 0) ==
		XUI_ERROR_INVALID_ARGUMENT, "a one-sided minimum cannot round into tomorrow");
	XUI_TEST_CHECK(xuiDatePickerSetLimitRange(pPicker, 1, tLastMinute, 0, 0) == XUI_OK,
		"the exact last representable minute is legal as a one-sided minimum");
	XUI_TEST_EXPECT(xuiDatePickerGetValue(pPicker) == tLastMinute,
		"valid end-of-day minimum does not wrap");
	XUI_TEST_CHECK(xuiDatePickerSetLimitRange(pPicker, 0, 0, 1, tPast + XRT_TIME_SECOND) == XUI_OK,
		"a one-sided upper bound just after midnight is legal");
	XUI_TEST_EXPECT(xuiDatePickerGetValue(pPicker) == 0, "midnight is a representable clock value");
	XUI_TEST_CHECK(xuiDatePickerSetShowSecond(pPicker, 1) == XUI_OK &&
		xuiDatePickerSetLimits(pPicker, tFuture + tMin + 1, tPast + tMin + 2 * XRT_TIME_SECOND - 1) == XUI_OK,
		"dated subsecond limits contain a single whole second");
	XUI_TEST_EXPECT(xuiDatePickerGetValue(pPicker) == tMin + XRT_TIME_SECOND,
		"time precision also rounds the lower bound up to a whole second");
	XUI_TEST_EXPECT(xuiDatePickerSetValue(pPicker, XRT_TIME_HOUR * 20) == XUI_OK &&
		xuiDatePickerGetValue(pPicker) == tMin + XRT_TIME_SECOND,
		"time precision also rounds the upper bound down to a whole second");
	XUI_TEST_EXPECT(xuiDatePickerSetShowSecond(pPicker, 0) == XUI_ERROR_INVALID_ARGUMENT &&
		xuiDatePickerGetShowSecond(pPicker) && xuiDatePickerGetValue(pPicker) == tMin + XRT_TIME_SECOND,
		"hiding seconds rejects a time interval without minutes atomically");

	tDesc.iMode = XUI_DATE_PICKER_MODE_TIME_RANGE;
	tDesc.tMin = tFuture + tLastMinute + 1;
	tDesc.bHasMax = 0;
	XUI_TEST_EXPECT(xuiDatePickerCreate(pContext, &pRejected, &tDesc) == XUI_ERROR_INVALID_ARGUMENT && pRejected == NULL,
		"a time range descriptor rejects a one-sided unrepresentable minute minimum");
	if ( pRejected != NULL ) {
		xuiWidgetDestroy(pRejected);
		pRejected = NULL;
	}
	tDesc.bShowSecond = 1;
	tDesc.tMin = tPast + XRT_TIME_DAY - 1;
	XUI_TEST_EXPECT(xuiDatePickerCreate(pContext, &pRejected, &tDesc) == XUI_ERROR_INVALID_ARGUMENT && pRejected == NULL,
		"a time range descriptor rejects a one-sided unrepresentable second minimum");
	if ( pRejected != NULL ) {
		xuiWidgetDestroy(pRejected);
		pRejected = NULL;
	}

	XUI_TEST_CHECK(xuiDatePickerClearLimits(pPicker) == XUI_OK && xuiDatePickerSetShowSecond(pPicker, 0) == XUI_OK &&
		xuiDatePickerSetMode(pPicker, XUI_DATE_PICKER_MODE_DATE_RANGE) == XUI_OK &&
		xuiDatePickerSetLimits(pPicker, tFuture + tMin, tFuture + tMin + XRT_TIME_SECOND) == XUI_OK,
		"a date range can hold bounds that fall within one calendar day");
	XUI_TEST_EXPECT(xuiDatePickerSetMode(pPicker, XUI_DATE_PICKER_MODE_TIME_RANGE) == XUI_ERROR_INVALID_ARGUMENT &&
		xuiDatePickerGetMode(pPicker) == XUI_DATE_PICKER_MODE_DATE_RANGE,
		"switching to a clock range with no representable value keeps the old mode");
	XUI_TEST_CHECK(xuiDatePickerClearLimits(pPicker) == XUI_OK &&
		xuiDatePickerSetMode(pPicker, XUI_DATE_PICKER_MODE_TIME_RANGE) == XUI_OK &&
		xuiDatePickerSetLimits(pPicker, tFuture + tMin, tPast + tMax) == XUI_OK &&
		xuiDatePickerSetRangeValue(pPicker, tPast + 21 * XRT_TIME_HOUR, tFuture + 2 * XRT_TIME_HOUR) == XUI_OK &&
		xuiDatePickerGetRangeValue(pPicker, &tStart, &tEnd) == XUI_OK,
		"set a clock range with reversed time-of-day endpoints");
	XUI_TEST_EXPECT(tStart == __xuiDatePickerTestTime(9, 16, 0) && tEnd == __xuiDatePickerTestTime(10, 30, 0),
		"time range is ordered after stripping dates and rounding both bounds inward");
	XUI_TEST_CHECK(xuiDatePickerSetRangeValue(pPicker, 10 * XRT_TIME_HOUR, 10 * XRT_TIME_HOUR) == XUI_OK &&
		xuiDatePickerSetChanging(pPicker, __xuiDatePickerChanging, &tEvents) == XUI_OK &&
		xuiDatePickerSetCommit(pPicker, __xuiDatePickerCommit, &tEvents) == XUI_OK &&
		xuiDatePickerOpen(pPicker) == XUI_OK && xuiLayout(pContext) == XUI_OK, "open bounded time range for editing");
	pPanel = xuiDatePickerGetPanelWidget(pPicker);
	XUI_TEST_CHECK(__xuiDatePickerClickPanelRect(pContext, pPanel, xuiDatePickerGetTimeRect(pPicker, 0, 0)) == XUI_OK &&
		__xuiDatePickerDispatchTextPacket(pContext, pPanel, "08") == XUI_OK &&
		__xuiDatePickerInputKey(pContext, XUI_KEY_ENTER) == XUI_OK, "apply a typed hour below the minimum to the draft");
	XUI_TEST_EXPECT(tEvents.iChanging == 1 && tEvents.tStart == __xuiDatePickerTestTime(9, 16, 0) &&
		tEvents.tEnd == 10 * XRT_TIME_HOUR && xuiDatePickerGetValue(pPicker) == 10 * XRT_TIME_HOUR,
		"draft callback reports the first legal minute without changing the committed range");
	XUI_TEST_CHECK(__xuiDatePickerClickPanelRect(pContext, pPanel,
		xuiDatePickerGetFooterRect(pPicker, XUI_DATE_PICKER_FOOTER_OK)) == XUI_OK &&
		xuiDatePickerGetRangeValue(pPicker, &tStart, &tEnd) == XUI_OK, "confirm time range draft");
	XUI_TEST_EXPECT(tStart == __xuiDatePickerTestTime(9, 16, 0) && tEnd == 10 * XRT_TIME_HOUR &&
		tEvents.iCommit == 1 && tEvents.tStart == tStart && tEvents.tEnd == tEnd && !xuiDatePickerIsOpen(pPicker),
		"time range confirmation publishes the same legal draft exactly once");

cleanup:
	if ( pRejected != NULL ) xuiWidgetDestroy(pRejected);
	if ( pPicker != NULL ) xuiWidgetDestroy(pPicker);
	return iFailed;
}

int main(void)
{
	xui_test_proxy_state_t tState;
	xui_date_picker_test_events_t tEvents;
	xui_date_picker_destroy_test_t tDestroy;
	xui_date_picker_event_destroy_test_t tFocusDestroy;
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pPicker;
	xui_widget pInvalid;
	xui_widget pDestroyPicker;
	xui_widget pFocusDestroyPicker;
	xui_widget pFocusDestroyPanel;
	xui_widget pSpanPicker;
	xui_widget pPopup;
	xui_widget pPanel;
	xui_surface pTarget;
	xui_surface pOwnerCache;
	xui_font pFont;
	xui_date_picker_desc_t tDesc;
	xui_accessible_node_t tAccessible;
	xui_accessible_value_t tAccessibleValue;
	xui_event_t tEvent;
	xui_rect_t tRect;
	xui_rect_t tYearRect;
	xui_rect_t tMonthRect;
	xui_rect_t tTimeRect;
	xui_rect_t tWorld;
	xui_vec2_t tMeasured;
	xtime tStart;
	xtime tEnd;
	xtime tTarget;
	float fBorderWidth;
	float fPopupWidth;
	float fPopupHeight;
	float fCheckWidth;
	float fCheckHeight;
	int bHasMin;
	int bHasMax;
	int iChangingBefore;
	int iCommitBefore;
	char sLongFormat[80];
	char sLongSeparator[40];
	int iFailed;
	int iRet;
	int iIndex;

	pContext = NULL;
	pRoot = NULL;
	pPicker = NULL;
	pInvalid = NULL;
	pDestroyPicker = NULL;
	pFocusDestroyPicker = NULL;
	pFocusDestroyPanel = NULL;
	pSpanPicker = NULL;
	pTarget = NULL;
	pOwnerCache = NULL;
	pFont = NULL;
	iFailed = 0;
	memset(&tEvents, 0, sizeof(tEvents));
	memset(&tDestroy, 0, sizeof(tDestroy));
	memset(&tFocusDestroy, 0, sizeof(tFocusDestroy));
	xuiTestProxyInit(&tState);

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && pContext != NULL, "context create");
	iRet = xuiSetProxy(pContext, &tState.tProxy);
	XUI_TEST_CHECK(iRet == XUI_OK, "proxy set");
	iRet = tState.tProxy.fontLoadMemory(&tState.tProxy, &pFont, "datepicker", 10, 14.0f, XUI_FONT_FORMAT_TTF);
	XUI_TEST_CHECK(iRet == XUI_OK && pFont != NULL, "font create");
	iRet = xuiSetDefaultFont(pContext, pFont);
	XUI_TEST_CHECK(iRet == XUI_OK, "default font");
	iRet = xuiInputViewport(pContext, 760.0f, 620.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport");

	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK && pRoot != NULL, "root create");
	xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 760.0f, 620.0f});
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "set root");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.iMode = XUI_DATE_PICKER_MODE_DATE;
	tDesc.fPopupWidth = NAN;
	pInvalid = pRoot;
	iRet = xuiDatePickerCreate(pContext, &pInvalid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL,
		"reject NaN descriptor popup width and clear output");
	tDesc.fPopupWidth = 200.0f;
	pInvalid = pRoot;
	iRet = xuiDatePickerCreate(pContext, &pInvalid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL, "reject undersized descriptor popup");
	tDesc.fPopupWidth = 0.0f;
	tDesc.fBorderWidth = INFINITY;
	pInvalid = pRoot;
	iRet = xuiDatePickerCreate(pContext, &pInvalid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL, "reject infinite descriptor border");
	tDesc.fBorderWidth = XUI_LAYOUT_UNBOUNDED * 2.0f;
	pInvalid = pRoot;
	iRet = xuiDatePickerCreate(pContext, &pInvalid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL, "reject oversized finite descriptor border");
	tDesc.fBorderWidth = 0.0f;
	tDesc.fPopupWidth = XUI_LAYOUT_UNBOUNDED * 2.0f;
	pInvalid = pRoot;
	iRet = xuiDatePickerCreate(pContext, &pInvalid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL, "reject oversized finite descriptor popup");
	tDesc.fPopupWidth = 0.0f;
	tDesc.bHasMin = 1;
	tDesc.bHasMax = 1;
	tDesc.tMin = __xuiDatePickerTestDate(2026, 6, 1);
	tDesc.tMax = __xuiDatePickerTestDate(2026, 5, 1);
	pInvalid = pRoot;
	iRet = xuiDatePickerCreate(pContext, &pInvalid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL, "reject reversed descriptor limits");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.iMode = XUI_DATE_PICKER_MODE_DATE;
	tDesc.bHasValue = 1;
	tDesc.tValue = __xuiDatePickerTestDateTime(2026, 5, 19, 11, 30, 19);
	tDesc.pFont = pFont;
	iRet = xuiDatePickerCreate(pContext, &pPicker, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pPicker != NULL, "date picker create");
	(void)xuiDatePickerSetChanging(pPicker, __xuiDatePickerChanging, &tEvents);
	(void)xuiDatePickerSetChange(pPicker, __xuiDatePickerChange, &tEvents);
	(void)xuiDatePickerSetCommit(pPicker, __xuiDatePickerCommit, &tEvents);
	(void)xuiDatePickerSetCancel(pPicker, __xuiDatePickerCancel, &tEvents);
	(void)xuiDatePickerSetClear(pPicker, __xuiDatePickerClear, &tEvents);
	xuiWidgetSetRect(pPicker, (xui_rect_t){36.0f, 32.0f, 210.0f, 30.0f});
	iRet = xuiWidgetAddChild(pRoot, pPicker);
	XUI_TEST_CHECK(iRet == XUI_OK, "add picker");

	iRet = xuiTestSurfaceCreate(&tState, &pTarget, 760, 620, XUI_SURFACE_USAGE_TARGET);
	XUI_TEST_CHECK(iRet == XUI_OK && pTarget != NULL, "target create");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout");
	iRet = xuiUpdate(pContext, 0.016f);
	XUI_TEST_CHECK(iRet == XUI_OK, "update");
	iRet = __xuiDatePickerRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "render");

	XUI_TEST_CHECK(xuiDatePickerGetMode(pPicker) == XUI_DATE_PICKER_MODE_DATE, "initial mode");
	XUI_TEST_CHECK(xuiDatePickerGetValue(pPicker) == __xuiDatePickerTestDate(2026, 5, 19), "date normalizes");
	XUI_TEST_CHECK(strcmp(xuiDatePickerGetText(pPicker), "2026-05-19") == 0, "date text");
	iRet = xuiDatePickerGetMetrics(pPicker, &fBorderWidth);
	XUI_TEST_CHECK(iRet == XUI_OK && fBorderWidth == 1.0f, "default metrics");
	iRet = xuiDatePickerGetPopupSize(pPicker, &fPopupWidth, &fPopupHeight);
	XUI_TEST_CHECK(iRet == XUI_OK, "get initial popup size");
	iRet = xuiDatePickerSetPopupSize(pPicker, NAN, fPopupHeight);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject NaN runtime popup size");
	iRet = xuiDatePickerSetPopupSize(pPicker, 200.0f, fPopupHeight);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject undersized runtime popup size");
	iRet = xuiDatePickerSetPopupSize(pPicker, fPopupWidth, 250.0f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject popup height that clips year options");
	iRet = xuiDatePickerSetMetrics(pPicker, INFINITY);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject infinite runtime border");
	iRet = xuiDatePickerSetPopupSize(pPicker, XUI_LAYOUT_UNBOUNDED * 2.0f, fPopupHeight);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject oversized finite runtime popup");
	iRet = xuiDatePickerSetMetrics(pPicker, XUI_LAYOUT_UNBOUNDED * 2.0f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject oversized finite runtime border");
	iRet = xuiDatePickerGetPopupSize(pPicker, &fCheckWidth, &fCheckHeight);
	XUI_TEST_CHECK(iRet == XUI_OK && fCheckWidth == fPopupWidth && fCheckHeight == fPopupHeight, "invalid popup size preserves state");
	pOwnerCache = xuiWidgetGetCacheSurface(pPicker, xuiWidgetGetStateId(pPicker));
	XUI_TEST_CHECK(pOwnerCache != NULL, "owner cache surface");
	XUI_TEST_CHECK(xuiTestSurfaceGetRectFillCount(pOwnerCache) >= 4, "owner cache draw count");
	tRect = xuiTestSurfaceGetLastRect(pOwnerCache);
	XUI_TEST_CHECK(__xuiDatePickerRectEq(tRect, 0.0f, 0.0f, 210.0f, 30.0f), "owner pixel border inside cache");
	tRect = xuiDatePickerGetTextRect(pPicker);
	XUI_TEST_CHECK(__xuiDatePickerRectEq(tRect, 8.0f, 0.0f, 166.0f, 30.0f), "owner text rect local");
	tRect = xuiDatePickerGetButtonRect(pPicker);
	XUI_TEST_CHECK(__xuiDatePickerRectEq(tRect, 180.0f, 0.0f, 30.0f, 30.0f), "owner button rect local");
	iRet = xuiWidgetMeasureContent(pPicker, (xui_vec2_t){60.0f, 12.0f}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 60.0f && tMeasured.fY == 12.0f,
		"content measure respects tight constraints");
	XUI_TEST_CHECK(xuiWidgetSetRect(pPicker, (xui_rect_t){36.0f, 32.0f, 7.0f, 3.0f}) == XUI_OK,
		"set tiny owner rect");
	tRect = xuiDatePickerGetButtonRect(pPicker);
	tTimeRect = xuiDatePickerGetTextRect(pPicker);
	XUI_TEST_CHECK(tRect.fX >= 0.0f && tRect.fY >= 0.0f &&
		tRect.fX + tRect.fW <= 7.0f && tRect.fY + tRect.fH <= 3.0f &&
		tTimeRect.fX >= 0.0f && tTimeRect.fY >= 0.0f &&
		tTimeRect.fX + tTimeRect.fW <= 7.0f && tTimeRect.fY + tTimeRect.fH <= 3.0f,
		"tiny owner geometry stays inside the widget");
	XUI_TEST_CHECK(xuiWidgetSetRect(pPicker, (xui_rect_t){36.0f, 32.0f, 210.0f, 30.0f}) == XUI_OK,
		"restore owner rect");
	XUI_TEST_CHECK(__xuiDatePickerSameValueSettersStayClean(pPicker),
		"same-value setters do not dirty owner or popup widgets");

	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	iRet = xuiWidgetGetAccessibleNode(pPicker, 0, &tAccessible);
	XUI_TEST_CHECK(iRet == XUI_OK && tAccessible.iRole == XUI_ACCESSIBLE_ROLE_COMBOBOX &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_READONLY) != 0u &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_COLLAPSED) != 0u &&
		strcmp(tAccessible.sValue, "2026-05-19") == 0,
		"date picker accessibility node");
	iRet = xuiWidgetPerformAccessibleAction(pPicker, tAccessible.iId,
		XUI_ACCESSIBLE_ACTION_EXPAND, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiDatePickerIsOpen(pPicker), "accessibility expands date picker");
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pPicker, 0, &tAccessible) == XUI_OK &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_EXPANDED) != 0u,
		"accessibility reports expanded date picker");
	XUI_TEST_CHECK(xuiWidgetPerformAccessibleAction(pPicker, tAccessible.iId,
		XUI_ACCESSIBLE_ACTION_COLLAPSE, NULL) == XUI_OK && !xuiDatePickerIsOpen(pPicker),
		"accessibility collapses date picker");
	memset(&tAccessibleValue, 0, sizeof(tAccessibleValue));
	tAccessibleValue.iSize = sizeof(tAccessibleValue);
	tAccessibleValue.iType = XUI_ACCESSIBLE_VALUE_TEXT;
	tAccessibleValue.sText = "2026-05-20";
	XUI_TEST_CHECK(xuiWidgetPerformAccessibleAction(pPicker, tAccessible.iId,
		XUI_ACCESSIBLE_ACTION_SET_VALUE, &tAccessibleValue) == XUI_ERROR_UNSUPPORTED,
		"date picker rejects untyped accessibility value parsing");
	pPanel = xuiDatePickerGetPanelWidget(pPicker);
	pPopup = xuiDatePickerGetPopupWidget(pPicker);
	XUI_TEST_CHECK(pPanel != NULL && pPopup != NULL, "date picker popup widgets");
	iChangingBefore = tEvents.iChanging;
	memset(&tEvent, 0, sizeof(tEvent));
	tEvent.iSize = sizeof(tEvent);
	tEvent.iType = XUI_EVENT_KEY_DOWN;
	tEvent.pTarget = pPanel;
	tEvent.iKey = XUI_KEY_RIGHT;
	XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tEvent) == XUI_OK && !xuiDatePickerIsOpen(pPicker) &&
		tEvents.iChanging == iChangingBefore,
		"closed panel ignores directly targeted keyboard input");
	XUI_TEST_CHECK(xuiSetFocusWidget(pContext, pPicker) == XUI_OK, "focus owner before popup shortcuts");
	XUI_TEST_CHECK(xuiInputKeyDown(pContext, XUI_KEY_F4, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && xuiDatePickerIsOpen(pPicker),
		"F4 opens date picker popup");
	XUI_TEST_CHECK(xuiInputKeyDown(pContext, XUI_KEY_F4, XUI_MOD_ALT) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && xuiDatePickerIsOpen(pPicker),
		"Alt+F4 is not consumed as a date picker shortcut");
	XUI_TEST_CHECK(xuiInputKeyDown(pContext, XUI_KEY_F4, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && !xuiDatePickerIsOpen(pPicker),
		"F4 closes date picker popup");
	XUI_TEST_CHECK(xuiInputKeyDown(pContext, XUI_KEY_DOWN, XUI_MOD_ALT) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && xuiDatePickerIsOpen(pPicker),
		"Alt+Down opens date picker popup");
	XUI_TEST_CHECK(xuiInputKeyDown(pContext, XUI_KEY_UP, XUI_MOD_ALT) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && !xuiDatePickerIsOpen(pPicker),
		"Alt+Up closes date picker popup");

	iRet = xuiDatePickerSetMode(pPicker, XUI_DATE_PICKER_MODE_TIME);
	XUI_TEST_CHECK(iRet == XUI_OK, "time mode");
	iRet = xuiDatePickerSetShowSecond(pPicker, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "hide second");
	iRet = xuiDatePickerSetValue(pPicker, __xuiDatePickerTestTime(9, 30, 45));
	XUI_TEST_CHECK(iRet == XUI_OK && xuiDatePickerGetValue(pPicker) == __xuiDatePickerTestTime(9, 30, 0), "time no seconds");
	XUI_TEST_CHECK(strcmp(xuiDatePickerGetText(pPicker), "09:30") == 0, "time text");
	tRect = xuiDatePickerGetTimePanelRect(pPicker, 0);
	tTimeRect = xuiDatePickerGetTimeRect(pPicker, 0, 0);
	XUI_TEST_CHECK(__xuiDatePickerRectEq(tRect, 12.0f, 24.0f, 244.0f, 104.0f), "time panel rect");
	XUI_TEST_CHECK(__xuiDatePickerRectEq(tTimeRect, 58.0f, 71.0f, 72.0f, 28.0f), "time field vertical center");
	XUI_TEST_CHECK(__xuiDatePickerTimeFieldsFit(pPicker, 0, 2), "time fields stay inside panel");
	iRet = xuiDatePickerSetNullable(pPicker, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "time nullable expands default popup");
	iRet = xuiDatePickerGetPopupSize(pPicker, &fCheckWidth, &fCheckHeight);
	XUI_TEST_CHECK(iRet == XUI_OK && fCheckWidth == 324.0f && fCheckHeight == 168.0f,
		"nullable time footer fits popup");
	iRet = xuiDatePickerSetNullable(pPicker, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "time nullable off");
	iRet = xuiDatePickerGetPopupSize(pPicker, &fCheckWidth, &fCheckHeight);
	XUI_TEST_CHECK(iRet == XUI_OK && fCheckWidth == 268.0f && fCheckHeight == 168.0f,
		"noncustom popup returns to mode default");
	iRet = xuiDatePickerSetShowSecond(pPicker, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "show second");
	iRet = xuiDatePickerSetValue(pPicker, __xuiDatePickerTestTime(10, 15, 30));
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiDatePickerGetText(pPicker), "10:15:30") == 0, "time second text");
	XUI_TEST_CHECK(__xuiDatePickerTimeFieldsFit(pPicker, 0, 3), "time second fields stay inside panel");
	iRet = xuiDatePickerOpen(pPicker);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiDatePickerIsOpen(pPicker), "time edit open");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "time edit layout");
	pPanel = xuiDatePickerGetPanelWidget(pPicker);
	iChangingBefore = tEvents.iChanging;
	iRet = __xuiDatePickerInputWheel(pContext, pPanel, xuiDatePickerGetTimeRect(pPicker, 0, 0), 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && tEvents.iChanging == iChangingBefore,
		"zero wheel delta leaves time draft unchanged");
	iRet = __xuiDatePickerClickPanelRect(pContext, pPanel, xuiDatePickerGetTimeRect(pPicker, 0, 0));
	XUI_TEST_CHECK(iRet == XUI_OK, "time hour field click");
	iRet = __xuiDatePickerInputText(pContext, "16");
	XUI_TEST_CHECK(iRet == XUI_OK, "time hour text");
	iRet = __xuiDatePickerInputKey(pContext, XUI_KEY_ENTER);
	XUI_TEST_CHECK(iRet == XUI_OK, "time hour commit");
	iRet = __xuiDatePickerClickPanelRect(pContext, pPanel, xuiDatePickerGetTimeRect(pPicker, 0, 1));
	XUI_TEST_CHECK(iRet == XUI_OK, "time minute field click");
	iRet = __xuiDatePickerInputText(pContext, "45");
	XUI_TEST_CHECK(iRet == XUI_OK, "time minute text");
	iRet = __xuiDatePickerInputKey(pContext, XUI_KEY_ENTER);
	XUI_TEST_CHECK(iRet == XUI_OK, "time minute commit");
	iRet = __xuiDatePickerClickPanelRect(pContext, pPanel, xuiDatePickerGetFooterRect(pPicker, XUI_DATE_PICKER_FOOTER_OK));
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiDatePickerIsOpen(pPicker), "time edit ok closes");
	XUI_TEST_CHECK(xuiDatePickerGetValue(pPicker) == __xuiDatePickerTestTime(16, 45, 30), "time edit commits typed values");

	iRet = xuiDatePickerSetValue(pPicker, __xuiDatePickerTestTime(10, 15, 30));
	XUI_TEST_CHECK(iRet == XUI_OK, "time clamp reset");
	iRet = xuiDatePickerOpen(pPicker);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiDatePickerIsOpen(pPicker), "time clamp open");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "time clamp layout");
	pPanel = xuiDatePickerGetPanelWidget(pPicker);
	iRet = __xuiDatePickerClickPanelRect(pContext, pPanel, xuiDatePickerGetTimeRect(pPicker, 0, 0));
	XUI_TEST_CHECK(iRet == XUI_OK, "time clamp hour click");
	iRet = __xuiDatePickerInputText(pContext, "66");
	XUI_TEST_CHECK(iRet == XUI_OK, "time clamp hour text");
	iRet = __xuiDatePickerInputKey(pContext, XUI_KEY_ENTER);
	XUI_TEST_CHECK(iRet == XUI_OK, "time clamp hour enter");
	iRet = __xuiDatePickerClickPanelRect(pContext, pPanel, xuiDatePickerGetTimeRect(pPicker, 0, 1));
	XUI_TEST_CHECK(iRet == XUI_OK, "time clamp minute click");
	iRet = __xuiDatePickerInputText(pContext, "99");
	XUI_TEST_CHECK(iRet == XUI_OK, "time clamp minute text");
	iRet = __xuiDatePickerInputKey(pContext, XUI_KEY_ENTER);
	XUI_TEST_CHECK(iRet == XUI_OK, "time clamp minute enter");
	iRet = __xuiDatePickerClickPanelRect(pContext, pPanel, xuiDatePickerGetTimeRect(pPicker, 0, 2));
	XUI_TEST_CHECK(iRet == XUI_OK, "time clamp second click");
	iRet = __xuiDatePickerInputText(pContext, "88");
	XUI_TEST_CHECK(iRet == XUI_OK, "time clamp second text");
	iRet = __xuiDatePickerClickPanelRect(pContext, pPanel, xuiDatePickerGetFooterRect(pPicker, XUI_DATE_PICKER_FOOTER_OK));
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiDatePickerIsOpen(pPicker), "time clamp ok closes");
	XUI_TEST_CHECK(xuiDatePickerGetValue(pPicker) == __xuiDatePickerTestTime(23, 59, 59), "time edit clamps invalid values");

	{
		xui_date_picker_test_events_t tBefore = tEvents;
		xtime tBeforeValue = __xuiDatePickerTestTime(10, 15, 30);
		xtime tExpected = __xuiDatePickerTestTime(23, 45, 30);

		XUI_TEST_CHECK(xuiDatePickerSetValue(pPicker, tBeforeValue) == XUI_OK &&
			xuiDatePickerOpen(pPicker) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
			__xuiDatePickerClickPanelRect(pContext, pPanel, xuiDatePickerGetTimeRect(pPicker, 0, 0)) == XUI_OK &&
			__xuiDatePickerDispatchTextPacket(pContext, pPanel, "2x") == XUI_OK &&
			__xuiDatePickerDispatchTextPacket(pContext, pPanel, "123") == XUI_OK &&
			__xuiDatePickerDispatchTextPacket(pContext, pPanel, "66") == XUI_OK,
			"reject malformed and overlong hour packets before accepting a valid one");
		XUI_TEST_EXPECT(tEvents.iChanging == tBefore.iChanging && tEvents.iCommit == tBefore.iCommit &&
			xuiDatePickerGetValue(pPicker) == tBeforeValue, "text packets do not publish a draft or commit");
		XUI_TEST_CHECK(__xuiDatePickerInputKey(pContext, XUI_KEY_ENTER) == XUI_OK, "apply the hour edit to the draft");
		XUI_TEST_EXPECT(tEvents.iChanging == tBefore.iChanging + 1 &&
			tEvents.tStart == __xuiDatePickerTestTime(23, 15, 30), "valid hour packet replaces selection and clamps to 23");
		XUI_TEST_CHECK(__xuiDatePickerClickPanelRect(pContext, pPanel, xuiDatePickerGetTimeRect(pPicker, 0, 1)) == XUI_OK &&
			__xuiDatePickerInputText(pContext, "4") == XUI_OK &&
			__xuiDatePickerDispatchTextPacket(pContext, pPanel, "12") == XUI_OK &&
			__xuiDatePickerDispatchTextPacket(pContext, pPanel, "5") == XUI_OK &&
			__xuiDatePickerClickPanelRect(pContext, pPanel, xuiDatePickerGetFooterRect(pPicker, XUI_DATE_PICKER_FOOTER_OK)) == XUI_OK,
			"reject a packet too long for the remaining minute field and confirm after a valid append");
		XUI_TEST_EXPECT(!xuiDatePickerIsOpen(pPicker) && xuiDatePickerGetValue(pPicker) == tExpected &&
			tEvents.tStart == tExpected && tEvents.iChanging == tBefore.iChanging + 2 &&
			tEvents.iChange == tBefore.iChange + 1 && tEvents.iCommit == tBefore.iCommit + 1,
			"mixed scalar and packet time edit confirms the expected value exactly once");
	}

	iRet = xuiDatePickerSetMode(pPicker, XUI_DATE_PICKER_MODE_DATETIME);
	XUI_TEST_CHECK(iRet == XUI_OK, "datetime mode");
	iRet = xuiDatePickerSetValue(pPicker, __xuiDatePickerTestDateTime(2026, 5, 19, 15, 45, 30));
	XUI_TEST_CHECK(iRet == XUI_OK && xuiDatePickerGetValue(pPicker) == __xuiDatePickerTestDateTime(2026, 5, 19, 15, 45, 30), "datetime value");
	XUI_TEST_CHECK(__xuiDatePickerTimeFieldsFit(pPicker, 0, 3), "datetime time fields stay inside panel");
	iRet = xuiDatePickerOpen(pPicker);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiDatePickerIsOpen(pPicker), "datetime keyboard time open");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "datetime keyboard time layout");
	pPanel = xuiDatePickerGetPanelWidget(pPicker);
	iRet = __xuiDatePickerClickPanelRect(pContext, pPanel, xuiDatePickerGetTimeRect(pPicker, 0, 0));
	XUI_TEST_CHECK(iRet == XUI_OK, "datetime keyboard hour focus");
	iRet = __xuiDatePickerInputKey(pContext, XUI_KEY_ENTER);
	XUI_TEST_CHECK(iRet == XUI_OK, "datetime keyboard hour edit commit");
	iRet = __xuiDatePickerInputKey(pContext, XUI_KEY_UP);
	XUI_TEST_CHECK(iRet == XUI_OK, "datetime keyboard hour increment");
	iRet = __xuiDatePickerInputKey(pContext, XUI_KEY_ENTER);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiDatePickerIsOpen(pPicker) &&
		xuiDatePickerGetValue(pPicker) == __xuiDatePickerTestDateTime(2026, 5, 19, 16, 45, 30),
		"active datetime time field consumes arrows before calendar");

	{
		xui_date_picker_test_events_t tBefore = tEvents;
		xtime tBeforeValue = xuiDatePickerGetValue(pPicker);

		XUI_TEST_CHECK(xuiInputDpi(pContext, 1.5f) == XUI_OK &&
			xuiDatePickerOpen(pPicker) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
			xuiGetFocusWidget(pContext) == pPanel, "open scaled datetime popup with panel focus");
		XUI_TEST_CHECK(__xuiDatePickerClickPanelRect(pContext, pPanel, xuiDatePickerGetTimeRect(pPicker, 0, 0)) == XUI_OK &&
			__xuiDatePickerInputText(pContext, "09") == XUI_OK, "enter pending hour using scaled popup coordinates");
		XUI_TEST_CHECK(__xuiDatePickerClickPanelRect(pContext, pPanel,
			xuiDatePickerGetFooterRect(pPicker, XUI_DATE_PICKER_FOOTER_CANCEL)) == XUI_OK,
			"click Cancel using scaled popup coordinates");
		XUI_TEST_EXPECT(!xuiDatePickerIsOpen(pPicker) && xuiGetFocusWidget(pContext) == pPicker &&
			xuiDatePickerGetValue(pPicker) == tBeforeValue && tEvents.iChanging == tBefore.iChanging &&
			tEvents.iChange == tBefore.iChange && tEvents.iCommit == tBefore.iCommit &&
			tEvents.iCancel == tBefore.iCancel + 1, "Cancel discards pending time without a draft or commit callback");
		XUI_TEST_CHECK(xuiDatePickerClose(pPicker) == XUI_OK && xuiInputDpi(pContext, 1.0f) == XUI_OK,
			"restore datetime test DPI");

		tBefore = tEvents;
		XUI_TEST_CHECK(xuiDatePickerSetChanging(pPicker, __xuiDatePickerCloseOnChanging, &tEvents) == XUI_OK &&
			xuiDatePickerOpen(pPicker) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
			__xuiDatePickerClickPanelRect(pContext, pPanel, xuiDatePickerGetTimeRect(pPicker, 0, 0)) == XUI_OK &&
			__xuiDatePickerInputText(pContext, "09") == XUI_OK, "prepare pending hour and close-on-changing callback");
		iIndex = __xuiDatePickerFindDay(pPicker, 0, __xuiDatePickerTestDate(2026, 5, 20));
		XUI_TEST_CHECK(iIndex >= 0 && __xuiDatePickerClickPanelRect(pContext, pPanel,
			xuiDatePickerGetDayRect(pPicker, 0, iIndex)) == XUI_OK, "click day after pending time edit");
		XUI_TEST_EXPECT(!xuiDatePickerIsOpen(pPicker) && xuiGetFocusWidget(pContext) == pPicker &&
			xuiDatePickerGetValue(pPicker) == tBeforeValue && tEvents.iChanging == tBefore.iChanging + 1,
			"draft callback closes before the same pointer event can select a day");
		XUI_TEST_CHECK(xuiDatePickerClose(pPicker) == XUI_OK &&
			xuiDatePickerSetChanging(pPicker, __xuiDatePickerChanging, &tEvents) == XUI_OK, "restore draft callback");
	}

	iRet = xuiDatePickerSetMode(pPicker, XUI_DATE_PICKER_MODE_DATE_RANGE);
	XUI_TEST_CHECK(iRet == XUI_OK, "date range mode");
	iRet = xuiDatePickerSetRangeValue(pPicker, __xuiDatePickerTestDate(2026, 5, 20), __xuiDatePickerTestDate(2026, 5, 18));
	XUI_TEST_CHECK(iRet == XUI_OK, "date range set");
	iRet = xuiDatePickerGetRangeValue(pPicker, &tStart, &tEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && tStart == __xuiDatePickerTestDate(2026, 5, 18) && tEnd == __xuiDatePickerTestDate(2026, 5, 20), "date range swaps");

	iRet = xuiDatePickerSetMode(pPicker, XUI_DATE_PICKER_MODE_TIME_RANGE);
	XUI_TEST_CHECK(iRet == XUI_OK, "time range mode");
	iRet = xuiDatePickerSetShowSecond(pPicker, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "time range hide second");
	iRet = xuiDatePickerSetRangeValue(pPicker, __xuiDatePickerTestTime(13, 0, 59), __xuiDatePickerTestTime(9, 0, 12));
	XUI_TEST_CHECK(iRet == XUI_OK, "time range set");
	iRet = xuiDatePickerGetRangeValue(pPicker, &tStart, &tEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && tStart == __xuiDatePickerTestTime(9, 0, 0) && tEnd == __xuiDatePickerTestTime(13, 0, 0), "time range normalize");
	XUI_TEST_CHECK(__xuiDatePickerTimeFieldsFit(pPicker, 0, 2) && __xuiDatePickerTimeFieldsFit(pPicker, 1, 2), "time range fields stay inside panels");

	iRet = xuiDatePickerSetMode(pPicker, XUI_DATE_PICKER_MODE_DATETIME_RANGE);
	XUI_TEST_CHECK(iRet == XUI_OK, "datetime range mode");
	iRet = xuiDatePickerSetShowSecond(pPicker, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "datetime range hide second");
	iRet = xuiDatePickerSetFormat(pPicker, "yyyy-mm-dd hh:nn");
	XUI_TEST_CHECK(iRet == XUI_OK, "custom format");
	memset(sLongFormat, 'a', 62u);
	memcpy(sLongFormat + 62, "\xe4\xb8\xad", 4u);
	iRet = xuiDatePickerSetFormat(pPicker, sLongFormat);
	XUI_TEST_CHECK(iRet == XUI_OK && strlen(xuiDatePickerGetFormat(pPicker)) == 62u,
		"truncated format preserves UTF-8 boundary");
	iRet = xuiDatePickerSetFormat(pPicker, "yyyy-mm-dd hh:nn");
	XUI_TEST_CHECK(iRet == XUI_OK, "restore custom format");
	iRet = xuiDatePickerSetRangeSeparator(pPicker, " / ");
	XUI_TEST_CHECK(iRet == XUI_OK, "range separator");
	memset(sLongSeparator, 'b', 22u);
	memcpy(sLongSeparator + 22, "\xe4\xb8\xad", 4u);
	iRet = xuiDatePickerSetRangeSeparator(pPicker, sLongSeparator);
	XUI_TEST_CHECK(iRet == XUI_OK && strlen(xuiDatePickerGetRangeSeparator(pPicker)) == 22u,
		"truncated range separator preserves UTF-8 boundary");
	iRet = xuiDatePickerSetRangeSeparator(pPicker, " / ");
	XUI_TEST_CHECK(iRet == XUI_OK, "restore range separator");
	iRet = xuiDatePickerSetRangeValue(pPicker, __xuiDatePickerTestDateTime(2026, 5, 19, 9, 0, 22), __xuiDatePickerTestDateTime(2026, 5, 19, 13, 0, 44));
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiDatePickerGetText(pPicker), "2026-05-19 09:00 / 2026-05-19 13:00") == 0, "datetime range text");
	XUI_TEST_CHECK(__xuiDatePickerTimeFieldsFit(pPicker, 0, 2) && __xuiDatePickerTimeFieldsFit(pPicker, 1, 2), "datetime range fields stay inside panels");
	iRet = xuiDatePickerSetShowSecond(pPicker, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "datetime range show second");
	XUI_TEST_CHECK(strcmp(xuiDatePickerGetFormat(pPicker), "yyyy-mm-dd hh:nn") == 0,
		"show second preserves custom format");
	XUI_TEST_CHECK(__xuiDatePickerTimeFieldsFit(pPicker, 0, 3) && __xuiDatePickerTimeFieldsFit(pPicker, 1, 3), "datetime range second fields stay inside panels");

	iRet = xuiDatePickerSetMode(pPicker, XUI_DATE_PICKER_MODE_DATE);
	XUI_TEST_CHECK(iRet == XUI_OK, "date mode for limits");
	iRet = xuiDatePickerSetFormat(pPicker, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "default format");
	iRet = xuiDatePickerSetLimits(pPicker, __xuiDatePickerTestDate(2026, 5, 1), __xuiDatePickerTestDate(2026, 5, 31));
	XUI_TEST_CHECK(iRet == XUI_OK, "limits");
	iRet = xuiDatePickerSetLimits(pPicker, __xuiDatePickerTestDate(2026, 6, 1), __xuiDatePickerTestDate(2026, 5, 1));
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject reversed runtime limits");
	iRet = xuiDatePickerGetLimitRange(pPicker, &bHasMin, &tStart, &bHasMax, &tEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && bHasMin && bHasMax &&
		tStart == __xuiDatePickerTestDate(2026, 5, 1) && tEnd == __xuiDatePickerTestDate(2026, 5, 31),
		"invalid limits preserve state");
	iRet = xuiDatePickerSetValue(pPicker, __xuiDatePickerTestDate(2026, 6, 20));
	XUI_TEST_CHECK(iRet == XUI_OK && xuiDatePickerGetValue(pPicker) == __xuiDatePickerTestDate(2026, 5, 31), "limit clamps");

	iRet = xuiDatePickerSetNullable(pPicker, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "nullable");
	iRet = xuiDatePickerClearValue(pPicker);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiDatePickerHasValue(pPicker) && strcmp(xuiDatePickerGetText(pPicker), "") == 0, "nullable clear");
	iRet = xuiDatePickerSetNullable(pPicker, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiDatePickerHasValue(pPicker), "nullable off ensures value");
	(void)xuiDatePickerClearLimits(pPicker);
	(void)xuiDatePickerSetValue(pPicker, __xuiDatePickerTestDate(2026, 5, 19));

	iRet = xuiDatePickerOpen(pPicker);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiDatePickerIsOpen(pPicker), "open");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "open layout");
	iRet = __xuiDatePickerRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "open render");
	pPopup = xuiDatePickerGetPopupWidget(pPicker);
	pPanel = xuiDatePickerGetPanelWidget(pPicker);
	XUI_TEST_CHECK(pPopup != NULL && pPanel != NULL && xuiGetFocusWidget(pContext) == pPanel, "popup focus");
	XUI_TEST_CHECK(xuiWidgetGetImeMode(pPicker) == XUI_IME_DISABLED &&
		xuiWidgetGetImeMode(pPanel) == XUI_IME_DISABLED, "numeric date fields keep IME disabled");
	XUI_TEST_CHECK((xuiDatePickerGetState(pPicker) & XUI_DATE_PICKER_STATE_OPEN) != 0u, "open state");
	tRect = xuiPopupGetPopupRect(pPopup);
	XUI_TEST_CHECK(tRect.fY >= 60.0f, "popup below owner");
	tRect = xuiDatePickerGetFooterRect(pPicker, XUI_DATE_PICKER_FOOTER_OK);
	tWorld = xuiWidgetGetWorldRect(pPanel);
	iRet = xuiInputPointerMove(pContext,
		tWorld.fX + tRect.fX + tRect.fW * 0.5f,
		tWorld.fY + tRect.fY + tRect.fH * 0.5f, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiDatePickerGetHoverPart(pPicker) == XUI_DATE_PICKER_PART_OK,
		"date picker footer hover is tracked");
	iRet = xuiDatePickerClose(pPicker);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiDatePickerIsOpen(pPicker) &&
		xuiDatePickerGetHoverPart(pPicker) == XUI_DATE_PICKER_PART_NONE,
		"closing date picker clears panel hover state");
	iRet = xuiDatePickerOpen(pPicker);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	if ( iRet == XUI_OK ) iRet = __xuiDatePickerRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiDatePickerIsOpen(pPicker),
		"reopen after panel hover close");
	pPanel = xuiDatePickerGetPanelWidget(pPicker);
	tRect = xuiDatePickerGetFooterRect(pPicker, XUI_DATE_PICKER_FOOTER_OK);
	tWorld = xuiWidgetGetWorldRect(pPanel);
	iRet = xuiInputPointerMove(pContext,
		tWorld.fX + tRect.fX + tRect.fW * 0.5f,
		tWorld.fY + tRect.fY + tRect.fH * 0.5f, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiDatePickerGetHoverPart(pPicker) == XUI_DATE_PICKER_PART_OK,
		"date picker footer hover is restored after reopen");
	iRet = xuiInputPointerMove(pContext, 1.0f, 1.0f, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiDatePickerGetHoverPart(pPicker) == XUI_DATE_PICKER_PART_NONE,
		"date picker panel leave clears hover state");
	iRet = xuiInputPointerDownEx(pContext, 801u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + tRect.fX + tRect.fW * 0.5f),
		(int)(tWorld.fY + tRect.fY + tRect.fH * 0.5f),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 801u, XUI_POINTER_TYPE_TOUCH) == pPanel,
		"date picker owner touch captures footer press");
	iRet = xuiInputPointerDownEx(pContext, 802u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + tRect.fX + tRect.fW * 0.5f),
		(int)(tWorld.fY + tRect.fY + tRect.fH * 0.5f),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUpEx(pContext, 802u,
		XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + tRect.fX + tRect.fW * 0.5f),
		(int)(tWorld.fY + tRect.fY + tRect.fH * 0.5f),
		XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiDatePickerIsOpen(pPicker) &&
		xuiGetPointerCaptureEx(pContext, 801u, XUI_POINTER_TYPE_TOUCH) == pPanel &&
		xuiGetPointerCaptureEx(pContext, 802u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"unrelated touch cannot commit footer or end owner capture");
	iRet = xuiInputPointerMoveEx(pContext, 801u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorld.fX + 1.0f), (int)(tWorld.fY + 1.0f),
		XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUpEx(pContext, 801u,
		XUI_POINTER_TYPE_TOUCH, (int)(tWorld.fX + 1.0f),
		(int)(tWorld.fY + 1.0f), XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiDatePickerIsOpen(pPicker) &&
		xuiGetPointerCaptureEx(pContext, 801u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"date picker owner touch releases cancelled footer press");
	iRet = xuiInputPointerDown(pContext, tWorld.fX + tRect.fX + tRect.fW * 0.5f,
		tWorld.fY + tRect.fY + tRect.fH * 0.5f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "footer press input");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pPanel, "footer press captures pointer");
	iRet = xuiInputPointerMove(pContext, tWorld.fX + 1.0f, tWorld.fY + 1.0f, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "footer drag out input");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "footer drag out dispatch");
	iRet = xuiInputPointerUp(pContext, tWorld.fX + 1.0f, tWorld.fY + 1.0f, XUI_POINTER_BUTTON_LEFT, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "footer release out input");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiDatePickerIsOpen(pPicker) && xuiGetPointerCapture(pContext) != pPanel,
		"footer drag out cancels activation");
	iRet = __xuiDatePickerInputKey(pContext, XUI_KEY_RIGHT);
	XUI_TEST_CHECK(iRet == XUI_OK, "calendar right key moves draft");
	iRet = __xuiDatePickerInputKey(pContext, XUI_KEY_ENTER);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiDatePickerIsOpen(pPicker) &&
		 xuiDatePickerGetValue(pPicker) == __xuiDatePickerTestDate(2026, 5, 20), "calendar keyboard enter commits draft");
	iRet = xuiDatePickerSetValue(pPicker, __xuiDatePickerTestDate(2026, 5, 19));
	XUI_TEST_CHECK(iRet == XUI_OK, "reset value after calendar keyboard test");
	iRet = xuiDatePickerOpen(pPicker);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiDatePickerIsOpen(pPicker), "reopen after calendar keyboard test");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "calendar keyboard reopen layout");
	pPanel = xuiDatePickerGetPanelWidget(pPicker);

	__xuiDatePickerHeaderFieldRects(pPicker, 0, &tYearRect, &tMonthRect);
	iRet = __xuiDatePickerClickPanelRect(pContext, pPanel, tYearRect);
	XUI_TEST_CHECK(iRet == XUI_OK, "year field click");
	iRet = __xuiDatePickerInputText(pContext, "2027");
	XUI_TEST_CHECK(iRet == XUI_OK, "year text input");
	iRet = __xuiDatePickerInputKey(pContext, XUI_KEY_ENTER);
	XUI_TEST_CHECK(iRet == XUI_OK, "year edit commit");
	XUI_TEST_EXPECT(__xuiDatePickerFindDay(pPicker, 0, __xuiDatePickerTestDate(2027, 5, 19)) >= 0,
		"scalar year input changes calendar view");
	iRet = __xuiDatePickerClickPanelRect(pContext, pPanel, tYearRect);
	XUI_TEST_CHECK(iRet == XUI_OK, "six digit year field click");
	XUI_TEST_CHECK(__xuiDatePickerDispatchTextPacket(pContext, pPanel, "12x456") == XUI_OK &&
		__xuiDatePickerDispatchTextPacket(pContext, pPanel, "1234567") == XUI_OK &&
		__xuiDatePickerDispatchTextPacket(pContext, pPanel, "123456") == XUI_OK,
		"reject malformed and overlong year packets before accepting all six valid digits");
	iRet = __xuiDatePickerInputKey(pContext, XUI_KEY_ENTER);
	XUI_TEST_CHECK(iRet == XUI_OK, "six digit year edit commit");
	XUI_TEST_EXPECT(__xuiDatePickerFindDay(pPicker, 0, __xuiDatePickerTestDate(123456, 5, 19)) >= 0,
		"valid six digit year packet replaces the selection atomically");
	iRet = __xuiDatePickerClickPanelRect(pContext, pPanel, tMonthRect);
	XUI_TEST_CHECK(iRet == XUI_OK, "month field click");
	iRet = __xuiDatePickerClickPanelRect(pContext, pPanel, __xuiDatePickerMonthOptionRect(pPicker, 0, 11));
	XUI_TEST_CHECK(iRet == XUI_OK, "month option click");
	iIndex = __xuiDatePickerFindDay(pPicker, 0, __xuiDatePickerTestDate(123456, 12, 19));
	XUI_TEST_EXPECT(iIndex >= 0, "six digit year month combo changes calendar view");
	iRet = __xuiDatePickerInputKey(pContext, XUI_KEY_ESCAPE);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiDatePickerIsOpen(pPicker), "combo view cancel closes");
	XUI_TEST_CHECK(xuiDatePickerGetValue(pPicker) == __xuiDatePickerTestDate(2026, 5, 19), "combo view does not commit value");

	{
		int iCancelBefore = tEvents.iCancel;

		XUI_TEST_CHECK(xuiDatePickerOpen(pPicker) == XUI_OK && xuiLayout(pContext) == XUI_OK,
			"open to cancel invalid year edit");
		__xuiDatePickerHeaderFieldRects(pPicker, 0, &tYearRect, &tMonthRect);
		XUI_TEST_CHECK(__xuiDatePickerClickPanelRect(pContext, pPanel, tYearRect) == XUI_OK &&
			__xuiDatePickerInputKey(pContext, XUI_KEY_BACKSPACE) == XUI_OK, "clear year editor");
		XUI_TEST_CHECK(__xuiDatePickerClickPanelRect(pContext, pPanel,
			xuiDatePickerGetFooterRect(pPicker, XUI_DATE_PICKER_FOOTER_CANCEL)) == XUI_OK,
			"click Cancel with empty year editor");
		XUI_TEST_EXPECT(!xuiDatePickerIsOpen(pPicker) && xuiGetFocusWidget(pContext) == pPicker &&
			tEvents.iCancel == iCancelBefore + 1 &&
			xuiDatePickerGetValue(pPicker) == __xuiDatePickerTestDate(2026, 5, 19),
			"invalid year does not block Cancel");
		XUI_TEST_CHECK(xuiDatePickerClose(pPicker) == XUI_OK, "restore closed date popup");
	}

	iRet = xuiDatePickerOpen(pPicker);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiDatePickerIsOpen(pPicker), "reopen after combo view");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "reopen combo layout");
	iRet = __xuiDatePickerRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "reopen combo render");
	pPanel = xuiDatePickerGetPanelWidget(pPicker);
	tTarget = __xuiDatePickerTestDate(2026, 5, 20);
	iIndex = __xuiDatePickerFindDay(pPicker, 0, tTarget);
	XUI_TEST_CHECK(iIndex >= 0, "find target day");
	iRet = __xuiDatePickerClickPanelRect(pContext, pPanel, xuiDatePickerGetDayRect(pPicker, 0, iIndex));
	XUI_TEST_CHECK(iRet == XUI_OK && xuiDatePickerIsOpen(pPicker), "day keeps popup open");
	XUI_TEST_CHECK(tEvents.iChanging > 0 && xuiDatePickerGetValue(pPicker) == __xuiDatePickerTestDate(2026, 5, 19), "draft only before ok");
	iRet = __xuiDatePickerClickPanelRect(pContext, pPanel, xuiDatePickerGetFooterRect(pPicker, XUI_DATE_PICKER_FOOTER_OK));
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiDatePickerIsOpen(pPicker), "ok closes");
	XUI_TEST_CHECK(tEvents.iCommit > 0 && tEvents.iChange > 0 && xuiDatePickerGetValue(pPicker) == tTarget, "ok commits");

	iRet = xuiDatePickerOpen(pPicker);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiDatePickerIsOpen(pPicker), "reopen");
	tTarget = __xuiDatePickerTestDate(2026, 5, 21);
	iIndex = __xuiDatePickerFindDay(pPicker, 0, tTarget);
	XUI_TEST_CHECK(iIndex >= 0, "find cancel day");
	iRet = __xuiDatePickerClickPanelRect(pContext, pPanel, xuiDatePickerGetDayRect(pPicker, 0, iIndex));
	XUI_TEST_CHECK(iRet == XUI_OK, "cancel draft day");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_ESCAPE, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "escape input");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiDatePickerIsOpen(pPicker), "escape closes");
	XUI_TEST_CHECK(tEvents.iCancel > 0 && xuiDatePickerGetValue(pPicker) == __xuiDatePickerTestDate(2026, 5, 20), "escape cancels");

	iRet = xuiDatePickerSetNullable(pPicker, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "nullable for clear");
	iRet = xuiDatePickerOpen(pPicker);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiDatePickerIsOpen(pPicker), "open clear");
	iRet = __xuiDatePickerClickPanelRect(pContext, pPanel, xuiDatePickerGetFooterRect(pPicker, XUI_DATE_PICKER_FOOTER_CLEAR));
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiDatePickerIsOpen(pPicker), "clear closes");
	XUI_TEST_CHECK(tEvents.iClear > 0 && !xuiDatePickerHasValue(pPicker), "clear callback");

	iRet = xuiWidgetSetEnabled(pPicker, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "disable");
	iRet = xuiDatePickerOpen(pPicker);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiDatePickerIsOpen(pPicker), "disabled no open");
	XUI_TEST_CHECK((xuiDatePickerGetState(pPicker) & XUI_WIDGET_STATE_DISABLED) != 0u, "disabled state");
	iRet = xuiWidgetSetEnabled(pPicker, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "re-enable picker");
	iRet = xuiWidgetSetEnabled(pRoot, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "disable parent");
	iRet = xuiDatePickerOpen(pPicker);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiDatePickerIsOpen(pPicker) &&
		(xuiDatePickerGetState(pPicker) & XUI_WIDGET_STATE_DISABLED) != 0u, "effective parent disable blocks open");
	iRet = xuiWidgetSetEnabled(pRoot, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "enable parent");
	XUI_TEST_CHECK(xuiWidgetSetVisible(pPicker, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK, "hide date picker");
	memset(&tEvent, 0, sizeof(tEvent));
	tEvent.iSize = sizeof(tEvent);
	tEvent.iType = XUI_EVENT_KEY_DOWN;
	tEvent.pTarget = pPicker;
	tEvent.iKey = XUI_KEY_F4;
	XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tEvent) == XUI_OK && !xuiDatePickerIsOpen(pPicker),
		"hidden date picker ignores directly targeted key input");
	tEvent.iType = XUI_EVENT_POINTER_DOWN;
	tEvent.iButton = XUI_POINTER_BUTTON_LEFT;
	tEvent.fX = 40.0f;
	tEvent.fY = 36.0f;
	XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tEvent) == XUI_OK && !xuiDatePickerIsOpen(pPicker),
		"hidden date picker ignores directly targeted pointer input");
	XUI_TEST_CHECK(xuiWidgetSetVisible(pPicker, 1) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK, "restore date picker visibility");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.iMode = XUI_DATE_PICKER_MODE_DATETIME_RANGE;
	tDesc.bNullable = 1;
	tDesc.tDefaultRangeSpan = INT64_MAX;
	tDesc.pFont = pFont;
	iRet = xuiDatePickerCreate(pContext, &pSpanPicker, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pSpanPicker != NULL, "overflow span picker create");
	XUI_TEST_CHECK(!xuiDatePickerHasValue(pSpanPicker),
		"nullable descriptor without an explicit value starts empty");
	xuiWidgetSetRect(pSpanPicker, (xui_rect_t){500.0f, 32.0f, 210.0f, 30.0f});
	iRet = xuiWidgetAddChild(pRoot, pSpanPicker);
	XUI_TEST_CHECK(iRet == XUI_OK, "overflow span picker add");
	iRet = xuiDatePickerOpen(pSpanPicker);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiDatePickerIsOpen(pSpanPicker), "overflow span picker open");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "overflow span picker layout");
	XUI_TEST_CHECK(!xuiDatePickerHasValue(pSpanPicker) &&
		__xuiDatePickerFindDay(pSpanPicker, 0, xrtNow()) >= 0,
		"empty nullable picker shows its current-date draft without committing it");
	pPanel = xuiDatePickerGetPanelWidget(pSpanPicker);
	iRet = __xuiDatePickerClickPanelRect(pContext, pPanel,
		xuiDatePickerGetFooterRect(pSpanPicker, XUI_DATE_PICKER_FOOTER_OK));
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiDatePickerIsOpen(pSpanPicker), "overflow span picker commit");
	iRet = xuiDatePickerGetRangeValue(pSpanPicker, &tStart, &tEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && tStart == tEnd, "overflow default span degrades to a valid zero span");

	iFailed |= __xuiDatePickerTestDraftOwnership(pContext, pRoot);
	iFailed |= __xuiDatePickerTestCalendarItems(pContext, pRoot);
	iFailed |= __xuiDatePickerTestHeaderSelectors(pContext, pRoot);
	iFailed |= __xuiDatePickerTestTimeLimits(pContext, pRoot);

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.iMode = XUI_DATE_PICKER_MODE_DATE;
	tDesc.bHasValue = 1;
	tDesc.tValue = __xuiDatePickerTestDate(2026, 8, 12);
	tDesc.pFont = pFont;
	iRet = xuiDatePickerCreate(pContext, &pDestroyPicker, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pDestroyPicker != NULL, "destroy callback picker create");
	xuiWidgetSetRect(pDestroyPicker, (xui_rect_t){280.0f, 32.0f, 210.0f, 30.0f});
	iRet = xuiWidgetAddChild(pRoot, pDestroyPicker);
	XUI_TEST_CHECK(iRet == XUI_OK, "destroy callback picker add");
	tDestroy.ppWidget = &pDestroyPicker;
	iRet = xuiDatePickerSetChange(pDestroyPicker, __xuiDatePickerDestroyOnCommit, &tDestroy);
	XUI_TEST_CHECK(iRet == XUI_OK, "destroy change callback set");
	iCommitBefore = tEvents.iCommit;
	iRet = xuiDatePickerSetCommit(pDestroyPicker, __xuiDatePickerCommit, &tEvents);
	XUI_TEST_CHECK(iRet == XUI_OK, "commit callback after destroy change set");
	iRet = xuiDatePickerOpen(pDestroyPicker);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiDatePickerIsOpen(pDestroyPicker), "destroy change picker open");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "destroy change layout");
	iRet = __xuiDatePickerInputKey(pContext, XUI_KEY_RIGHT);
	XUI_TEST_CHECK(iRet == XUI_OK, "destroy change moves draft");
	iRet = __xuiDatePickerInputKey(pContext, XUI_KEY_ENTER);
	XUI_TEST_CHECK(iRet == XUI_OK && tDestroy.iCount == 1 && tDestroy.bSawClosed &&
		pDestroyPicker == NULL && tEvents.iCommit == iCommitBefore,
		"change callback may destroy picker and suppresses later commit callback");

	memset(&tDestroy, 0, sizeof(tDestroy));
	iRet = xuiDatePickerCreate(pContext, &pDestroyPicker, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pDestroyPicker != NULL, "commit destroy picker create");
	xuiWidgetSetRect(pDestroyPicker, (xui_rect_t){280.0f, 72.0f, 210.0f, 30.0f});
	iRet = xuiWidgetAddChild(pRoot, pDestroyPicker);
	XUI_TEST_CHECK(iRet == XUI_OK, "commit destroy picker add");
	tDestroy.ppWidget = &pDestroyPicker;
	iRet = xuiDatePickerSetCommit(pDestroyPicker, __xuiDatePickerDestroyOnCommit, &tDestroy);
	XUI_TEST_CHECK(iRet == XUI_OK, "destroy commit callback set");
	iRet = xuiDatePickerOpen(pDestroyPicker);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiDatePickerIsOpen(pDestroyPicker), "destroy callback picker open");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "destroy callback layout");
	pPanel = xuiDatePickerGetPanelWidget(pDestroyPicker);
	iRet = __xuiDatePickerClickPanelRect(pContext, pPanel,
		xuiDatePickerGetFooterRect(pDestroyPicker, XUI_DATE_PICKER_FOOTER_OK));
	XUI_TEST_CHECK(iRet == XUI_OK && tDestroy.iCount == 1 && tDestroy.bSawClosed && pDestroyPicker == NULL,
		"commit callback observes closed popup and may destroy picker");

	iRet = xuiDatePickerCreate(pContext, &pFocusDestroyPicker, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pFocusDestroyPicker != NULL,
		"focus destroy picker create");
	XUI_TEST_CHECK(xuiWidgetSetRect(pFocusDestroyPicker,
		(xui_rect_t){500.0f, 72.0f, 210.0f, 30.0f}) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pFocusDestroyPicker) == XUI_OK,
		"focus destroy picker add");
	pFocusDestroyPanel = xuiDatePickerGetPanelWidget(pFocusDestroyPicker);
	tFocusDestroy.ppWidget = &pFocusDestroyPicker;
	tFocusDestroy.iEventType = XUI_EVENT_FOCUS;
	XUI_TEST_CHECK(pFocusDestroyPanel != NULL &&
		xuiWidgetSetEventHandler(pFocusDestroyPanel, XUI_EVENT_FOCUS,
			__xuiDatePickerDestroyVictimOnEvent, &tFocusDestroy) == XUI_OK,
		"install date picker focus destroy callback");
	XUI_TEST_CHECK(xuiLayout(pContext) == XUI_OK && xuiSetFocusWidget(pContext, NULL) == XUI_OK,
		"prepare date picker focus destroy callback");
	tWorld = xuiWidgetGetWorldRect(pFocusDestroyPicker);
	iRet = __xuiDatePickerDispatchDown(pContext,
		tWorld.fX + tWorld.fW * 0.5f, tWorld.fY + tWorld.fH * 0.5f);
	XUI_TEST_CHECK(iRet == XUI_OK, "focus destroy pointer dispatch returns safely");
	XUI_TEST_CHECK(tFocusDestroy.iCount == 1 && pFocusDestroyPicker == NULL,
		"focus callback destroys date picker exactly once");

cleanup:
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	if ( pFont != NULL ) {
		tState.tProxy.fontDestroy(&tState.tProxy, pFont);
	}
	if ( iFailed ) {
		return 1;
	}
	printf("xui_date_picker_test passed\n");
	return 0;
}
