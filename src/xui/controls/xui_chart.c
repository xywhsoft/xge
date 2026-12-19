#include "xui_config.h"
#if XUI_ENABLE_CHART
#include "xui_internal.h"
#include "xui_native_accessibility_internal.h"
#include "xui_pointer_press_internal.h"

#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define XUI_CHART_MAX_SERIES 16
#define XUI_CHART_LABEL_CAPACITY 64
#define XUI_CHART_NAME_CAPACITY 64
#define XUI_CHART_DASH_CAPACITY 8
#define XUI_CHART_PI 3.14159265358979323846
#define XUI_CHART_PIE_SEGMENTS 72
#define XUI_CHART_PIE_MAX_STEPS (XUI_CHART_PIE_SEGMENTS + 1)
#define XUI_CHART_PIE_BLOCK_SIZE 32
#define XUI_CHART_PIE_START (-XUI_CHART_PI * 0.5)
#define XUI_CHART_MAP_RATE_LIMIT 1000000.0
#define XUI_CHART_HIT_RADIUS 12.0
#define XUI_CHART_HIT_SEARCH_MIN_SAMPLES 64
#define XUI_CHART_ACCESSIBLE_ROOT_ID 1ull
#define XUI_CHART_ACCESSIBLE_SERIES_SHIFT 60
#define XUI_CHART_ACCESSIBLE_SERIAL_LIMIT (1ull << XUI_CHART_ACCESSIBLE_SERIES_SHIFT)

enum {
	XUI_CHART_ACCESSIBLE_ADD_SELECTION = 0x100,
	XUI_CHART_ACCESSIBLE_REMOVE_SELECTION
};

_Static_assert(XUI_CHART_MAX_SERIES <= 16, "Chart accessibility IDs reserve four series bits");

typedef struct xui_chart_point_id_run_t {
	uint64_t iFirstId;
	int iFirstItem;
} xui_chart_point_id_run_t;

typedef struct xui_chart_accessible_selection_t {
	uint64_t iId;
	int iIndex;
} xui_chart_accessible_selection_t;

typedef struct xui_chart_pie_checkpoint_t {
	double fBefore;
	double fAngle;
} xui_chart_pie_checkpoint_t;

typedef struct xui_chart_series_t {
	int iType;
	int bVisible;
	int iSymbol;
	float fSymbolSize;
	uint32_t iColor;
	int bValueRadius;
	float fValueRadiusMin;
	float fValueRadiusMax;
	int bValueColor;
	uint32_t iValueColorMin;
	uint32_t iValueColorMax;
	int bAreaFill;
	uint32_t iAreaColor;
	int bSmooth;
	float arrDash[XUI_CHART_DASH_CAPACITY];
	int iDashCount;
	char sName[XUI_CHART_NAME_CAPACITY];
	xui_chart_point_t* pPoints;
	int iCount;
	int bXOrdered;
	int bXReverses;
	uint64_t iAccessibleLegendId;
	xui_chart_point_id_run_t tAccessibleFirstRun;
	xui_chart_point_id_run_t* pAccessibleRuns;
	int iAccessibleRunCount;
	int iAccessibleRunCapacity;
	int iPiePositiveCount;
	int* pPiePositiveItems;
	double fPieMax;
	double fPieTotal;
	xui_chart_pie_checkpoint_t* pPieCheckpoints;
	int* pLodIndices;
	int iLodIndexCount;
	int iLodStride;
	int iLodThreshold;
} xui_chart_series_t;

typedef struct xui_chart_data_t {
	xui_font pFont;
	char* sTitle;
	int iXAxisType;
	int iYAxisType;
	int iBarMode;
	int iBarDirection;
	int iPieMode;
	int bLegendVisible;
	int bTooltipVisible;
	xui_chart_tooltip_proc onTooltip;
	xui_chart_tooltip_owned_proc onTooltipOwned;
	void* pTooltipUser;
	xui_chart_context_proc onContext;
	void* pContextUser;
	xui_thickness_t tPadding;
	uint32_t iDirtyFlags;
	uint64_t iVersion;
	uint32_t iBackgroundColor;
	uint32_t iPlotColor;
	uint32_t iGridColor;
	uint32_t iAxisColor;
	uint32_t iTextColor;
	uint32_t iTooltipColor;
	uint32_t iTooltipTextColor;
	float fPieInnerRadius;
	int iLodThreshold;
	int bAnimationEnabled;
	int bAnimationActive;
	float fAnimationDuration;
	float fAnimationProgress;
	xui_rect_t tPlotRect;
	int bViewRange;
	double fViewMinX;
	double fViewMaxX;
	double fViewMinY;
	double fViewMaxY;
	int bBrushRange;
	double fBrushMinX;
	double fBrushMaxX;
	double fBrushMinY;
	double fBrushMaxY;
	int iLastLodStride;
	double fMinX;
	double fMaxX;
	double fMinY;
	double fMaxY;
	int bDataRangeValid;
	double fDataMinX;
	double fDataMaxX;
	double fDataMinY;
	double fDataMaxY;
	xui_chart_series_t arrSeries[XUI_CHART_MAX_SERIES];
	int iSeriesCount;
	/* Slot serials outlive ClearSeries so a replacement cannot reuse a retired ID. */
	uint64_t arrAccessibleNextSerial[XUI_CHART_MAX_SERIES];
	xui_chart_hit_t tHover;
	xui_chart_hit_t tSelected;
	uint64_t iAccessibleSelectedId;
	int bAutoFocusable;
	int iActiveKey;
	int bPointerDown;
	int bKeyboardBrush;
	double fKeyboardBrushX;
	double fKeyboardBrushY;
	int bPanning;
	float fPanStartX;
	float fPanStartY;
	double fPanMinX;
	double fPanMaxX;
	double fPanMinY;
	double fPanMaxY;
	int bBrushing;
	float fBrushStartX;
	float fBrushStartY;
	xui_pointer_owner_t tPointerOwner;
} xui_chart_data_t;

static int __xuiChartInvalidate(xui_widget pWidget, xui_chart_data_t* pData, uint32_t iChartDirty, uint32_t iWidgetDirty)
{
	if ( pData != NULL ) {
		pData->iDirtyFlags |= iChartDirty;
		pData->iVersion++;
	}
	return xuiWidgetInvalidate(pWidget, iWidgetDirty);
}

static uint32_t __xuiChartPalette(int iIndex)
{
	static const uint32_t arrPalette[] = {
		XUI_COLOR_RGBA(42, 124, 221, 255),
		XUI_COLOR_RGBA(28, 164, 115, 255),
		XUI_COLOR_RGBA(238, 145, 42, 255),
		XUI_COLOR_RGBA(211, 75, 98, 255),
		XUI_COLOR_RGBA(112, 92, 210, 255),
		XUI_COLOR_RGBA(38, 154, 180, 255),
		XUI_COLOR_RGBA(185, 118, 42, 255),
		XUI_COLOR_RGBA(82, 104, 134, 255)
	};
	return arrPalette[iIndex % (int)(sizeof(arrPalette) / sizeof(arrPalette[0]))];
}

static uint32_t __xuiChartColorAlpha(uint32_t iColor)
{
	return iColor & 0xffu;
}

static int __xuiChartBlendComponent(int iMin, int iMax, float fRate)
{
	float fValue;

	fValue = (float)iMin + (float)(iMax - iMin) * fRate;
	return (int)(fValue + ((fValue >= 0.0f) ? 0.5f : -0.5f));
}

static int __xuiChartColorR(uint32_t iColor)
{
	return (int)((iColor >> 24) & 0xffu);
}

static int __xuiChartColorG(uint32_t iColor)
{
	return (int)((iColor >> 16) & 0xffu);
}

static int __xuiChartColorB(uint32_t iColor)
{
	return (int)((iColor >> 8) & 0xffu);
}

static uint32_t __xuiChartBlendColor(uint32_t iMinColor, uint32_t iMaxColor, float fRate)
{
	int r;
	int g;
	int b;
	int a;

	if ( fRate < 0.0f ) fRate = 0.0f;
	if ( fRate > 1.0f ) fRate = 1.0f;
	r = __xuiChartBlendComponent(__xuiChartColorR(iMinColor), __xuiChartColorR(iMaxColor), fRate);
	g = __xuiChartBlendComponent(__xuiChartColorG(iMinColor), __xuiChartColorG(iMaxColor), fRate);
	b = __xuiChartBlendComponent(__xuiChartColorB(iMinColor), __xuiChartColorB(iMaxColor), fRate);
	a = __xuiChartBlendComponent((int)__xuiChartColorAlpha(iMinColor), (int)__xuiChartColorAlpha(iMaxColor), fRate);
	return XUI_COLOR_RGBA(r, g, b, a);
}

static uint32_t __xuiChartColorWithAlphaScale(uint32_t iColor, float fScale)
{
	int iAlpha;

	if ( fScale < 0.0f ) fScale = 0.0f;
	if ( fScale > 1.0f ) fScale = 1.0f;
	iAlpha = (int)((float)__xuiChartColorAlpha(iColor) * fScale + 0.5f);
	return (iColor & 0xffffff00u) | (uint32_t)(iAlpha & 0xff);
}

static float __xuiChartAnimationAlpha(const xui_chart_data_t* pData)
{
	if ( (pData == NULL) || !pData->bAnimationEnabled || !pData->bAnimationActive ) {
		return 1.0f;
	}
	if ( pData->fAnimationProgress < 0.0f ) return 0.0f;
	if ( pData->fAnimationProgress > 1.0f ) return 1.0f;
	return pData->fAnimationProgress;
}

static uint32_t __xuiChartAnimatedColor(const xui_chart_data_t* pData, uint32_t iColor)
{
	return __xuiChartColorWithAlphaScale(iColor, __xuiChartAnimationAlpha(pData));
}

static void __xuiChartStartAnimation(xui_chart_data_t* pData)
{
	if ( (pData != NULL) && pData->bAnimationEnabled && (pData->fAnimationDuration > 0.0f) ) {
		pData->bAnimationActive = 1;
		pData->fAnimationProgress = 0.0f;
	}
}

static int __xuiChartSeriesTypeValid(int iType)
{
	return (iType == XUI_CHART_SERIES_LINE) ||
	       (iType == XUI_CHART_SERIES_BAR) ||
	       (iType == XUI_CHART_SERIES_PIE) ||
	       (iType == XUI_CHART_SERIES_SCATTER);
}

static int __xuiChartAxisTypeValid(int iType)
{
	return (iType == XUI_CHART_AXIS_VALUE) || (iType == XUI_CHART_AXIS_CATEGORY);
}

static int __xuiChartBarModeValid(int iMode)
{
	return (iMode == XUI_CHART_BAR_GROUPED) || (iMode == XUI_CHART_BAR_STACKED);
}

static int __xuiChartBarDirectionValid(int iDirection)
{
	return (iDirection == XUI_CHART_BAR_VERTICAL) || (iDirection == XUI_CHART_BAR_HORIZONTAL);
}

static int __xuiChartPieModeValid(int iMode)
{
	return (iMode == XUI_CHART_PIE_NORMAL) || (iMode == XUI_CHART_PIE_ROSE);
}

static int __xuiChartSymbolValid(int iSymbol)
{
	return (iSymbol == XUI_CHART_SYMBOL_NONE) ||
	       (iSymbol == XUI_CHART_SYMBOL_CIRCLE) ||
	       (iSymbol == XUI_CHART_SYMBOL_RECT) ||
	       (iSymbol == XUI_CHART_SYMBOL_TRIANGLE) ||
	       (iSymbol == XUI_CHART_SYMBOL_DIAMOND);
}

static int __xuiChartFiniteFloat(float fValue)
{
	return fValue >= -FLT_MAX && fValue <= FLT_MAX;
}

static double __xuiChartSaturatingAdd(double fA, double fB)
{
	if ( (fB > 0.0) && (fA > DBL_MAX - fB) ) return DBL_MAX;
	if ( (fB < 0.0) && (fA < -DBL_MAX - fB) ) return -DBL_MAX;
	return fA + fB;
}

static double __xuiChartRangeSpan(double fMin, double fMax)
{
	double fScale;
	double fNormalized;

	if ( !isfinite(fMin) || !isfinite(fMax) || (fMax <= fMin) ) return 0.0;
	fScale = fmax(fabs(fMin), fabs(fMax));
	if ( fScale == 0.0 ) return 0.0;
	fNormalized = fMax / fScale - fMin / fScale;
	if ( (fNormalized <= 0.0) || (fNormalized > DBL_MAX / fScale) ) return DBL_MAX;
	return fNormalized * fScale;
}

static double __xuiChartRangePadding(double fMin, double fMax, double fRate)
{
	double fScale;
	double fNormalized;

	if ( (fRate <= 0.0) || (fMax <= fMin) ) return 0.0;
	fScale = fmax(fabs(fMin), fabs(fMax));
	if ( fScale == 0.0 ) return fRate;
	fNormalized = (fMax / fScale - fMin / fScale) * fRate;
	if ( (fNormalized <= 0.0) || (fNormalized > DBL_MAX / fScale) ) return DBL_MAX;
	return fNormalized * fScale;
}

static void __xuiChartExpandEqualRange(double* pMin, double* pMax)
{
	double fValue;
	double fDelta;
	double fMin;
	double fMax;

	if ( (pMin == NULL) || (pMax == NULL) || (*pMin < *pMax) ) return;
	fValue = *pMin;
	if ( fValue == 0.0 ) {
		*pMin = -1.0;
		*pMax = 1.0;
		return;
	}
	fDelta = fabs(fValue) * 0.05;
	fMin = fValue - fDelta;
	fMax = fValue + fDelta;
	if ( !isfinite(fMin) ) fMin = fValue;
	if ( !isfinite(fMax) ) fMax = fValue;
	if ( fMin == fMax ) {
		double fNextMin = nextafter(fValue, -HUGE_VAL);
		double fNextMax = nextafter(fValue, HUGE_VAL);
		if ( isfinite(fNextMin) ) fMin = fNextMin;
		if ( isfinite(fNextMax) ) fMax = fNextMax;
	}
	if ( fMin == fMax ) {
		if ( fValue > 0.0 ) fMin = 0.0;
		else fMax = 0.0;
	}
	*pMin = fMin;
	*pMax = fMax;
}

static double __xuiChartNormalizedRate(double fValue, double fMin, double fMax)
{
	double fScale;
	double fDenominator;
	double fRate;

	if ( fValue == fMin ) return 0.0;
	if ( fValue == fMax ) return 1.0;
	if ( !isfinite(fValue) || !isfinite(fMin) || !isfinite(fMax) || (fMax <= fMin) ) return 0.5;
	fScale = fmax(fabs(fValue), fmax(fabs(fMin), fabs(fMax)));
	if ( fScale == 0.0 ) return 0.5;
	fDenominator = fMax / fScale - fMin / fScale;
	if ( fDenominator <= 0.0 ) {
		return fValue < fMin ? -XUI_CHART_MAP_RATE_LIMIT : XUI_CHART_MAP_RATE_LIMIT;
	}
	fRate = (fValue / fScale - fMin / fScale) / fDenominator;
	if ( !isfinite(fRate) ) {
		return fValue < fMin ? -XUI_CHART_MAP_RATE_LIMIT : XUI_CHART_MAP_RATE_LIMIT;
	}
	if ( fRate < -XUI_CHART_MAP_RATE_LIMIT ) return -XUI_CHART_MAP_RATE_LIMIT;
	if ( fRate > XUI_CHART_MAP_RATE_LIMIT ) return XUI_CHART_MAP_RATE_LIMIT;
	return fRate;
}

static double __xuiChartLerp(double fMin, double fMax, double fRate)
{
	double fScale;
	double fNormalized;

	if ( fRate == 0.0 ) return fMin;
	if ( fRate == 1.0 ) return fMax;
	fScale = fmax(fabs(fMin), fabs(fMax));
	if ( fScale == 0.0 ) return 0.0;
	fNormalized = (fMin / fScale) * (1.0 - fRate) + (fMax / fScale) * fRate;
	if ( !isfinite(fNormalized) || (fNormalized > DBL_MAX / fScale) ) return DBL_MAX;
	if ( fNormalized < -DBL_MAX / fScale ) return -DBL_MAX;
	return fNormalized * fScale;
}

static char* __xuiChartCopyString(const char* sText)
{
	return xuiInternalStringDuplicateNullable(sText);
}

static void __xuiChartSetFixedString(char* sDst, int iCapacity, const char* sText)
{
	if ( (sDst == NULL) || (iCapacity <= 0) ) {
		return;
	}
	sDst[0] = 0;
	if ( sText != NULL ) {
		strncpy(sDst, sText, (size_t)iCapacity - 1u);
		sDst[iCapacity - 1] = 0;
		xuiInternalUtf8TrimIncomplete(sDst);
	}
}

static xui_chart_data_t* __xuiChartGetData(xui_widget pWidget)
{
	xui_context pContext;
	xui_widget_type pType;

	if ( !xuiInternalWidgetIsValid(pWidget) ) {
		return NULL;
	}
	pContext = xuiWidgetGetContext(pWidget);
	pType = xuiWidgetFindType(pContext, "chart");
	if ( (pType == NULL) || !xuiWidgetIsType(pWidget, pType) ) {
		return NULL;
	}
	return (xui_chart_data_t*)xuiWidgetGetTypeData(pWidget);
}

static int __xuiChartStyleColor(xui_widget pWidget, const char* sName, uint32_t* pColor)
{
	xui_style_property_t tProperty;
	int iRet;

	if ( pColor == NULL ) {
		return 0;
	}
	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty);
	if ( (iRet == XUI_OK) && (tProperty.tValue.iType == XUI_STYLE_VALUE_COLOR) ) {
		*pColor = tProperty.tValue.iColor;
		return 1;
	}
	return 0;
}

static void __xuiChartApplyStyleColors(xui_widget pWidget, xui_chart_data_t* pData)
{
	if ( pData == NULL ) {
		return;
	}
	(void)__xuiChartStyleColor(pWidget, "chart.background.color", &pData->iBackgroundColor);
	(void)__xuiChartStyleColor(pWidget, "chart.plot.color", &pData->iPlotColor);
	(void)__xuiChartStyleColor(pWidget, "chart.grid.color", &pData->iGridColor);
	(void)__xuiChartStyleColor(pWidget, "chart.axis.color", &pData->iAxisColor);
	(void)__xuiChartStyleColor(pWidget, "chart.text.color", &pData->iTextColor);
	(void)__xuiChartStyleColor(pWidget, "chart.tooltip.color", &pData->iTooltipColor);
	(void)__xuiChartStyleColor(pWidget, "chart.tooltip.text_color", &pData->iTooltipTextColor);
}

static void __xuiChartFreePoints(xui_chart_point_t* pPoints, int iCount)
{
	int i;

	if ( pPoints == NULL ) return;
	for ( i = 0; i < iCount; i++ ) {
		if ( pPoints[i].label != NULL ) xrtFree((void*)pPoints[i].label);
	}
	xrtFree(pPoints);
}

static void __xuiChartFreeSeries(xui_chart_series_t* pSeries)
{
	if ( pSeries == NULL ) {
		return;
	}
	__xuiChartFreePoints(pSeries->pPoints, pSeries->iCount);
	xrtFree(pSeries->pAccessibleRuns);
	xrtFree(pSeries->pPiePositiveItems);
	xrtFree(pSeries->pPieCheckpoints);
	xrtFree(pSeries->pLodIndices);
	memset(pSeries, 0, sizeof(*pSeries));
}

static xui_rect_t __xuiChartContentRect(xui_widget pWidget)
{
	xui_rect_t tRect;

	tRect = xuiWidgetGetContentRect(pWidget);
	if ( (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) ) {
		tRect = xuiWidgetGetRect(pWidget);
		tRect.fX = 0.0f;
		tRect.fY = 0.0f;
	}
	return xuiInternalSnapRect(tRect);
}

static xui_rect_t __xuiChartIntersectRect(xui_rect_t tA, xui_rect_t tB)
{
	float fLeft = (tA.fX > tB.fX) ? tA.fX : tB.fX;
	float fTop = (tA.fY > tB.fY) ? tA.fY : tB.fY;
	float fRight = ((tA.fX + tA.fW) < (tB.fX + tB.fW)) ? (tA.fX + tA.fW) : (tB.fX + tB.fW);
	float fBottom = ((tA.fY + tA.fH) < (tB.fY + tB.fH)) ? (tA.fY + tA.fH) : (tB.fY + tB.fH);

	if ( (fRight <= fLeft) || (fBottom <= fTop) ) {
		return (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	}
	return (xui_rect_t){fLeft, fTop, fRight - fLeft, fBottom - fTop};
}

static int __xuiChartPlotClipBegin(xui_draw_context pDraw, xui_rect_t tClip,
	xui_rect_t* pOldClip, int* pHadOldClip, int* pActive)
{
	xui_rect_t tOldClip;
	int bHadOldClip;
	int iRet;

	if ( pHadOldClip != NULL ) *pHadOldClip = 0;
	if ( pActive != NULL ) *pActive = 0;
	if ((pDraw == NULL) || (pOldClip == NULL) || (pHadOldClip == NULL) || (pActive == NULL)) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	memset(&tOldClip, 0, sizeof(tOldClip));
	bHadOldClip = 0;
	iRet = xuiInternalDrawClipGet(pDraw, &tOldClip, &bHadOldClip);
	if ( iRet != XUI_OK ) return iRet;
	*pOldClip = tOldClip;
	*pHadOldClip = bHadOldClip ? 1 : 0;
	if ( bHadOldClip ) {
		tClip = __xuiChartIntersectRect(tClip, tOldClip);
	}
	iRet = xuiInternalDrawClipSet(pDraw, xuiInternalSnapRect(tClip));
	if ( iRet != XUI_OK ) return iRet;
	*pActive = 1;
	return XUI_OK;
}

static int __xuiChartPlotClipEnd(xui_draw_context pDraw, xui_rect_t tOldClip,
	int bHadOldClip, int bActive)
{
	if ( !bActive ) return XUI_OK;
	if ((pDraw == NULL)) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return bHadOldClip ? xuiInternalDrawClipSet(pDraw, tOldClip) : xuiInternalDrawClipClear(pDraw);
}

static double __xuiChartSeriesPointX(const xui_chart_data_t* pData, const xui_chart_series_t* pSeries, int iPoint)
{
	return pData->iXAxisType == XUI_CHART_AXIS_CATEGORY ? (double)iPoint : pSeries->pPoints[iPoint].x;
}

static void __xuiChartComputeDataRange(xui_chart_data_t* pData)
{
	double fMinX;
	double fMaxX;
	double fMinY;
	double fMaxY;
	int bAny;
	int iMaxBarCount;
	int bHorizontalBar;
	int bVerticalBar;
	int bValueSeries;
	int i;
	int j;

	fMinX = 0.0;
	fMaxX = 1.0;
	fMinY = 0.0;
	fMaxY = 1.0;
	bAny = 0;
	iMaxBarCount = 0;
	bHorizontalBar = 0;
	bVerticalBar = 0;
	bValueSeries = 0;
	for ( i = 0; i < pData->iSeriesCount; i++ ) {
		xui_chart_series_t* pSeries = &pData->arrSeries[i];
		if ( !pSeries->bVisible || (pSeries->iType == XUI_CHART_SERIES_PIE) ) {
			continue;
		}
		if ( pSeries->iType != XUI_CHART_SERIES_BAR ) {
			bValueSeries = 1;
		}
		if ( pSeries->iType == XUI_CHART_SERIES_BAR && pData->iBarMode == XUI_CHART_BAR_STACKED ) {
			if ( pData->iBarDirection == XUI_CHART_BAR_HORIZONTAL ) bHorizontalBar = 1;
			else bVerticalBar = 1;
			if ( pSeries->iCount > iMaxBarCount ) iMaxBarCount = pSeries->iCount;
			continue;
		}
		for ( j = 0; j < pSeries->iCount; j++ ) {
			double x = __xuiChartSeriesPointX(pData, pSeries, j);
			double y = pSeries->pPoints[j].y;
			if ( pSeries->iType == XUI_CHART_SERIES_BAR && pData->iBarDirection == XUI_CHART_BAR_HORIZONTAL ) {
				x = pSeries->pPoints[j].y;
				y = (double)j;
				bHorizontalBar = 1;
			} else if ( pSeries->iType == XUI_CHART_SERIES_BAR ) {
				bVerticalBar = 1;
			}
			if ( !bAny ) {
				fMinX = fMaxX = x;
				fMinY = fMaxY = y;
				bAny = 1;
			} else {
				if ( x < fMinX ) fMinX = x;
				if ( x > fMaxX ) fMaxX = x;
				if ( y < fMinY ) fMinY = y;
				if ( y > fMaxY ) fMaxY = y;
			}
		}
	}
	if ( pData->iBarMode == XUI_CHART_BAR_STACKED ) {
		for ( j = 0; j < iMaxBarCount; j++ ) {
			double fPositive;
			double fNegative;
			double x;
			int bHasX;

			fPositive = 0.0;
			fNegative = 0.0;
			x = (double)j;
			bHasX = 0;
			for ( i = 0; i < pData->iSeriesCount; i++ ) {
				xui_chart_series_t* pSeries = &pData->arrSeries[i];
				double y;
				if ( !pSeries->bVisible || (pSeries->iType != XUI_CHART_SERIES_BAR) || (j >= pSeries->iCount) ) {
					continue;
				}
				if ( !bHasX ) {
					x = __xuiChartSeriesPointX(pData, pSeries, j);
					bHasX = 1;
				}
				y = pSeries->pPoints[j].y;
				if ( y >= 0.0 ) {
					fPositive = __xuiChartSaturatingAdd(fPositive, y);
				} else {
					fNegative = __xuiChartSaturatingAdd(fNegative, y);
				}
			}
			if ( bHasX ) {
				if ( !bAny ) {
					if ( pData->iBarDirection == XUI_CHART_BAR_HORIZONTAL ) {
						fMinX = fNegative;
						fMaxX = fPositive;
						fMinY = fMaxY = x;
					} else {
						fMinX = fMaxX = x;
						fMinY = fNegative;
						fMaxY = fPositive;
					}
					bAny = 1;
				} else {
					if ( pData->iBarDirection == XUI_CHART_BAR_HORIZONTAL ) {
						if ( fNegative < fMinX ) fMinX = fNegative;
						if ( fPositive > fMaxX ) fMaxX = fPositive;
						if ( x < fMinY ) fMinY = x;
						if ( x > fMaxY ) fMaxY = x;
					} else {
						if ( x < fMinX ) fMinX = x;
						if ( x > fMaxX ) fMaxX = x;
						if ( fNegative < fMinY ) fMinY = fNegative;
						if ( fPositive > fMaxY ) fMaxY = fPositive;
					}
				}
			}
		}
	}
	if ( !bAny ) {
		pData->fDataMinX = pData->fDataMinY = 0.0;
		pData->fDataMaxX = pData->fDataMaxY = 1.0;
		return;
	}
	if ( bVerticalBar ) {
		if ( fMinY > 0.0 ) fMinY = 0.0;
		if ( fMaxY < 0.0 ) fMaxY = 0.0;
	} else if ( pData->iYAxisType == XUI_CHART_AXIS_VALUE && fMinY > 0.0 ) {
		fMinY = 0.0;
	}
	if ( bHorizontalBar ) {
		if ( fMinX > 0.0 ) fMinX = 0.0;
		if ( fMaxX < 0.0 ) fMaxX = 0.0;
	}
	__xuiChartExpandEqualRange(&fMinX, &fMaxX);
	__xuiChartExpandEqualRange(&fMinY, &fMaxY);
	if ( bHorizontalBar ) {
		fMinY -= 0.5;
		fMaxY += 0.5;
	} else if ( bVerticalBar ) {
		fMinX -= 0.5;
		fMaxX += 0.5;
	}
	if ( bValueSeries ) {
		double fPadX = __xuiChartRangePadding(fMinX, fMaxX, 0.05);
		double fPadY = __xuiChartRangePadding(fMinY, fMaxY, 0.05);
		if ( pData->iXAxisType == XUI_CHART_AXIS_VALUE ) {
			double fPaddedMin = __xuiChartSaturatingAdd(fMinX, -fPadX);
			double fPaddedMax = __xuiChartSaturatingAdd(fMaxX, fPadX);
			if ( fPaddedMin < fMinX ) fMinX = fPaddedMin;
			if ( fPaddedMax > fMaxX ) fMaxX = fPaddedMax;
		}
		if ( pData->iYAxisType == XUI_CHART_AXIS_VALUE ) {
			if ( fMinY == 0.0 ) {
				double fPaddedMax = __xuiChartSaturatingAdd(fMaxY, fPadY);
				if ( fPaddedMax > fMaxY ) fMaxY = fPaddedMax;
			} else {
				double fPaddedMin = __xuiChartSaturatingAdd(fMinY, -fPadY);
				double fPaddedMax = __xuiChartSaturatingAdd(fMaxY, fPadY);
				if ( fPaddedMin < fMinY ) fMinY = fPaddedMin;
				if ( fPaddedMax > fMaxY ) fMaxY = fPaddedMax;
			}
		}
	}
	__xuiChartExpandEqualRange(&fMinX, &fMaxX);
	__xuiChartExpandEqualRange(&fMinY, &fMaxY);
	pData->fDataMinX = fMinX;
	pData->fDataMaxX = fMaxX;
	pData->fDataMinY = fMinY;
	pData->fDataMaxY = fMaxY;
}

static void __xuiChartComputeRanges(xui_chart_data_t* pData)
{
	if ( !pData->bDataRangeValid ) {
		__xuiChartComputeDataRange(pData);
		pData->bDataRangeValid = 1;
	}
	pData->fMinX = pData->bViewRange ? pData->fViewMinX : pData->fDataMinX;
	pData->fMaxX = pData->bViewRange ? pData->fViewMaxX : pData->fDataMaxX;
	pData->fMinY = pData->bViewRange ? pData->fViewMinY : pData->fDataMinY;
	pData->fMaxY = pData->bViewRange ? pData->fViewMaxY : pData->fDataMaxY;
}

static void __xuiChartClampPanAxis(double fDataMin, double fDataMax, double fPanMin, double fPanMax,
	double fFrom, double fTo, double fFactor, double* pMin, double* pMax)
{
	double fDataRange, fPanRange, fDelta, fMin, fMax;
	double fRestoreScale = 1.0;

	*pMin = fPanMin;
	*pMax = fPanMax;
	if ( fFactor == 0.0 || fFrom == fTo ) return;
	fPanRange = fPanMax - fPanMin;
	fDelta = (fTo - fFrom) * fFactor;
	/* Halve only on overflow, so tiny ranges keep their original precision. */
	if ( !isfinite(fPanRange) || !isfinite(fDelta) ) {
		fDataMin *= 0.5;
		fDataMax *= 0.5;
		fPanMin *= 0.5;
		fPanMax *= 0.5;
		fPanRange = fPanMax - fPanMin;
		fDelta = (fTo * 0.5 - fFrom * 0.5) * fFactor;
		fRestoreScale = 2.0;
	}
	fDataRange = fDataMax - fDataMin;
	if ( fDelta == 0.0 || fPanRange <= 0.0 ||
	     (isfinite(fDataRange) && fPanRange >= fDataRange * (1.0 - 1.0e-9)) ) return;

	/* Clamp the move before shifting either endpoint; saturation loses the original span. */
	if ( fDelta <= fDataMin - fPanMin ) {
		fMin = fDataMin;
		fMax = fDataMin + fPanRange;
	} else if ( fDelta >= fDataMax - fPanMax ) {
		fMin = fDataMax - fPanRange;
		fMax = fDataMax;
	} else {
		fMin = fPanMin + fDelta;
		fMax = fPanMax + fDelta;
	}
	fMin = fmax(fMin, fDataMin) * fRestoreScale;
	fMax = fmin(fMax, fDataMax) * fRestoreScale;
	if ( fMin < fMax ) {
		*pMin = fMin;
		*pMax = fMax;
	}
}

static void __xuiChartPanAxisBySpan(double fDataMin, double fDataMax, double fPanMin, double fPanMax,
	double fFraction, double* pMin, double* pMax)
{
	__xuiChartClampPanAxis(fDataMin, fDataMax, fPanMin, fPanMax, fPanMin, fPanMax, fFraction, pMin, pMax);
}

static xui_rect_t __xuiChartComputePlotRect(xui_widget pWidget, xui_chart_data_t* pData)
{
	xui_rect_t tRect;
	float fContentX;
	float fContentY;
	float fContentW;
	float fContentH;
	float fTop;
	float fBottom;
	float fLeft;
	float fRight;

	tRect = __xuiChartContentRect(pWidget);
	fContentX = (float)tRect.fX;
	fContentY = (float)tRect.fY;
	fContentW = tRect.fW > 0 ? (float)tRect.fW : 0.0f;
	fContentH = tRect.fH > 0 ? (float)tRect.fH : 0.0f;
	fTop = (pData->sTitle != NULL && pData->sTitle[0] != 0) ? 30.0f : 12.0f;
	fBottom = 34.0f;
	fLeft = 48.0f;
	fRight = pData->bLegendVisible ? 116.0f : 16.0f;
	fTop += pData->tPadding.fTop;
	fBottom += pData->tPadding.fBottom;
	fLeft += pData->tPadding.fLeft;
	fRight += pData->tPadding.fRight;
	if ( tRect.fW < 240.0f ) {
		fRight = 12.0f;
	}
	if ( fLeft > fContentW ) fLeft = fContentW;
	if ( fTop > fContentH ) fTop = fContentH;
	if ( fRight > fContentW - fLeft ) fRight = fContentW - fLeft;
	if ( fBottom > fContentH - fTop ) fBottom = fContentH - fTop;
	{
		float fPlotW = fContentW - fLeft - fRight;
		float fPlotH = fContentH - fTop - fBottom;
		float fMinW = fContentW < 10.0f ? fContentW : 10.0f;
		float fMinH = fContentH < 10.0f ? fContentH : 10.0f;
		if ( fPlotW < fMinW ) {
			fPlotW = fMinW;
			fLeft = fContentW - fPlotW;
		}
		if ( fPlotH < fMinH ) {
			fPlotH = fMinH;
			fTop = fContentH - fPlotH;
		}
		return xuiInternalRectFromFloatNearest(fContentX + fLeft, fContentY + fTop,
			fPlotW, fPlotH);
	}
}

static float __xuiChartMapX(const xui_chart_data_t* pData, double x)
{
	double fRate;

	fRate = __xuiChartNormalizedRate(x, pData->fMinX, pData->fMaxX);
	return pData->tPlotRect.fX + (float)(fRate * pData->tPlotRect.fW);
}

static float __xuiChartMapY(const xui_chart_data_t* pData, double y)
{
	double fRate;

	fRate = __xuiChartNormalizedRate(y, pData->fMinY, pData->fMaxY);
	return pData->tPlotRect.fY + pData->tPlotRect.fH - (float)(fRate * pData->tPlotRect.fH);
}

static double __xuiChartUnmapX(const xui_chart_data_t* pData, float fX)
{
	double fRate;

	if ( pData->tPlotRect.fW == 0.0f ) {
		return pData->fMinX;
	}
	fRate = ((double)fX - (double)pData->tPlotRect.fX) / (double)pData->tPlotRect.fW;
	return __xuiChartLerp(pData->fMinX, pData->fMaxX, fRate);
}

static double __xuiChartUnmapY(const xui_chart_data_t* pData, float fY)
{
	double fRate;

	if ( pData->tPlotRect.fH == 0.0f ) {
		return pData->fMinY;
	}
	fRate = ((double)(pData->tPlotRect.fY + pData->tPlotRect.fH) - (double)fY) / (double)pData->tPlotRect.fH;
	return __xuiChartLerp(pData->fMinY, pData->fMaxY, fRate);
}

static int __xuiChartPointInRect(xui_rect_t tRect, float fX, float fY)
{
	return (tRect.fW > 0) && (tRect.fH > 0) &&
		(fX >= tRect.fX) && (fX < tRect.fX + tRect.fW) &&
		(fY >= tRect.fY) && (fY < tRect.fY + tRect.fH);
}

static int __xuiChartHasVisiblePie(const xui_chart_data_t* pData)
{
	int i;

	if ( pData == NULL ) {
		return 0;
	}
	for ( i = 0; i < pData->iSeriesCount; i++ ) {
		if ( pData->arrSeries[i].bVisible && (pData->arrSeries[i].iType == XUI_CHART_SERIES_PIE) ) {
			return 1;
		}
	}
	return 0;
}

static int __xuiChartHasVisibleBar(const xui_chart_data_t* pData, int iDirection)
{
	int i;

	if ( pData == NULL ) {
		return 0;
	}
	for ( i = 0; i < pData->iSeriesCount; i++ ) {
		if ( pData->arrSeries[i].bVisible && (pData->arrSeries[i].iType == XUI_CHART_SERIES_BAR) &&
		     ((iDirection == 0) || (pData->iBarDirection == iDirection)) ) {
			return 1;
		}
	}
	return 0;
}

static int __xuiChartHasVisibleNonBarValueSeries(const xui_chart_data_t* pData)
{
	int i;

	if ( pData == NULL ) {
		return 0;
	}
	for ( i = 0; i < pData->iSeriesCount; i++ ) {
		int iType = pData->arrSeries[i].iType;
		if ( pData->arrSeries[i].bVisible && (iType != XUI_CHART_SERIES_PIE) && (iType != XUI_CHART_SERIES_BAR) ) {
			return 1;
		}
	}
	return 0;
}

static int __xuiChartSetViewRangeData(xui_chart_data_t* pData, double fMinX, double fMaxX, double fMinY, double fMaxY)
{
	if ( (pData == NULL) || !isfinite(fMinX) || !isfinite(fMaxX) ||
	     !isfinite(fMinY) || !isfinite(fMaxY) || (fMaxX <= fMinX) || (fMaxY <= fMinY) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( !pData->bViewRange || pData->fViewMinX != fMinX || pData->fViewMaxX != fMaxX ||
	     pData->fViewMinY != fMinY || pData->fViewMaxY != fMaxY ) {
		pData->tHover = (xui_chart_hit_t){0};
	}
	pData->bViewRange = 1;
	pData->fViewMinX = fMinX;
	pData->fViewMaxX = fMaxX;
	pData->fViewMinY = fMinY;
	pData->fViewMaxY = fMaxY;
	pData->fMinX = fMinX;
	pData->fMaxX = fMaxX;
	pData->fMinY = fMinY;
	pData->fMaxY = fMaxY;
	return XUI_OK;
}

static int __xuiChartZoomRange(xui_chart_data_t* pData, double fAnchorX, double fAnchorY, double fFactor)
{
	double fMinX = __xuiChartLerp(fAnchorX, pData->fMinX, fFactor);
	double fMaxX = __xuiChartLerp(fAnchorX, pData->fMaxX, fFactor);
	double fMinY = __xuiChartLerp(fAnchorY, pData->fMinY, fFactor);
	double fMaxY = __xuiChartLerp(fAnchorY, pData->fMaxY, fFactor);
	if ( fMinX >= fMaxX ) { fMinX = pData->fMinX; fMaxX = pData->fMaxX; }
	if ( fMinY >= fMaxY ) { fMinY = pData->fMinY; fMaxY = pData->fMaxY; }
	if ( fMinX == pData->fMinX && fMaxX == pData->fMaxX &&
	     fMinY == pData->fMinY && fMaxY == pData->fMaxY ) return 0;
	return __xuiChartSetViewRangeData(pData, fMinX, fMaxX, fMinY, fMaxY) == XUI_OK;
}

static int __xuiChartSetBrushRangeData(xui_chart_data_t* pData, double fMinX, double fMaxX, double fMinY, double fMaxY)
{
	double fTemp;

	if ( (pData == NULL) || !isfinite(fMinX) || !isfinite(fMaxX) ||
	     !isfinite(fMinY) || !isfinite(fMaxY) || (fMinX == fMaxX) || (fMinY == fMaxY) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( fMinX > fMaxX ) {
		fTemp = fMinX;
		fMinX = fMaxX;
		fMaxX = fTemp;
	}
	if ( fMinY > fMaxY ) {
		fTemp = fMinY;
		fMinY = fMaxY;
		fMaxY = fTemp;
	}
	pData->bBrushRange = 1;
	pData->fBrushMinX = fMinX;
	pData->fBrushMaxX = fMaxX;
	pData->fBrushMinY = fMinY;
	pData->fBrushMaxY = fMaxY;
	return XUI_OK;
}

static xui_rect_t __xuiChartRangeToRect(const xui_chart_data_t* pData, double fMinX, double fMaxX, double fMinY, double fMaxY)
{
	float x0 = __xuiChartMapX(pData, fMinX);
	float x1 = __xuiChartMapX(pData, fMaxX);
	float y0 = __xuiChartMapY(pData, fMinY);
	float y1 = __xuiChartMapY(pData, fMaxY);
	xui_rect_t tRect;

	tRect.fX = (x0 < x1) ? x0 : x1;
	tRect.fY = (y0 < y1) ? y0 : y1;
	tRect.fW = (x0 < x1) ? (x1 - x0) : (x0 - x1);
	tRect.fH = (y0 < y1) ? (y1 - y0) : (y0 - y1);
	return xuiInternalSnapRect(tRect);
}

static void __xuiChartClearSeriesLod(xui_chart_series_t* pSeries)
{
	if ( pSeries == NULL ) return;
	xrtFree(pSeries->pLodIndices);
	pSeries->pLodIndices = NULL;
	pSeries->iLodIndexCount = 0;
	pSeries->iLodStride = 1;
	pSeries->iLodThreshold = -1;
}

/* Lines retain bucket extrema; unordered scatter data keeps uniformly spaced
 * source samples. Both modes keep endpoints and honor the requested budget. */
static int __xuiChartEnsureSeriesLod(xui_chart_data_t* pData, xui_chart_series_t* pSeries)
{
	int* pIndices;
	int iBudget;
	int iInterior;
	int iBucketCount;
	int iStride;
	size_t iCapacity;
	int iOutput;
	int iStart;

	if ( (pData == NULL) || (pSeries == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pSeries->iLodThreshold == pData->iLodThreshold ) {
		if ( pSeries->iLodStride > pData->iLastLodStride ) pData->iLastLodStride = pSeries->iLodStride;
		return XUI_OK;
	}
	__xuiChartClearSeriesLod(pSeries);
	if ( (pData->iLodThreshold <= 0) || (pSeries->iCount <= pData->iLodThreshold) ||
	     (pSeries->iCount <= 2) ) {
		pSeries->iLodThreshold = pData->iLodThreshold;
		return XUI_OK;
	}
	iBudget = pData->iLodThreshold;
	if ( iBudget < 2 ) iBudget = 2;
	if ( pSeries->iType == XUI_CHART_SERIES_SCATTER ) {
		int i;
		if ( (size_t)iBudget > (size_t)-1 / sizeof(*pIndices) ) return XUI_ERROR_OUT_OF_MEMORY;
		pIndices = (int*)xrtMalloc(sizeof(*pIndices) * (size_t)iBudget);
		if ( pIndices == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
		for ( i = 0; i < iBudget; i++ ) {
			pIndices[i] = (int)(((int64_t)i * (int64_t)(pSeries->iCount - 1)) /
				(int64_t)(iBudget - 1));
		}
		pSeries->pLodIndices = pIndices;
		pSeries->iLodIndexCount = iBudget;
		pSeries->iLodStride = (pSeries->iCount - 1) / (iBudget - 1) +
			(((pSeries->iCount - 1) % (iBudget - 1)) != 0);
		pSeries->iLodThreshold = pData->iLodThreshold;
		if ( pSeries->iLodStride > pData->iLastLodStride ) pData->iLastLodStride = pSeries->iLodStride;
		return XUI_OK;
	}
	iInterior = pSeries->iCount - 2;
	if ( iBudget <= 3 ) {
		int iExtreme = -1;
		double fReference = __xuiChartLerp(pSeries->pPoints[0].y,
			pSeries->pPoints[pSeries->iCount - 1].y, 0.5);
		double fDistance = -1.0;
		int i;
		if ( (size_t)iBudget > (size_t)-1 / sizeof(*pIndices) ) return XUI_ERROR_OUT_OF_MEMORY;
		pIndices = (int*)xrtMalloc(sizeof(*pIndices) * (size_t)iBudget);
		if ( pIndices == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
		iOutput = 0;
		pIndices[iOutput++] = 0;
		if ( iBudget == 3 ) {
			for ( i = 1; i < pSeries->iCount - 1; i++ ) {
				double fCandidate = pSeries->pPoints[i].y < fReference ?
					__xuiChartRangeSpan(pSeries->pPoints[i].y, fReference) :
					__xuiChartRangeSpan(fReference, pSeries->pPoints[i].y);
				if ( fCandidate > fDistance ) {
					fDistance = fCandidate;
					iExtreme = i;
				}
			}
			if ( iExtreme >= 0 ) pIndices[iOutput++] = iExtreme;
		}
		pIndices[iOutput++] = pSeries->iCount - 1;
		pSeries->pLodIndices = pIndices;
		pSeries->iLodIndexCount = iOutput;
		pSeries->iLodStride = pSeries->iCount - 1;
		pSeries->iLodThreshold = pData->iLodThreshold;
		if ( pSeries->iLodStride > pData->iLastLodStride ) pData->iLastLodStride = pSeries->iLodStride;
		return XUI_OK;
	}
	iBucketCount = (iBudget - 2) / 2;
	if ( iBucketCount <= 0 ) {
		iBucketCount = 1;
	}
	iStride = iInterior / iBucketCount + ((iInterior % iBucketCount) != 0);
	if ( iStride < 1 ) iStride = 1;
	iCapacity = 2u + (size_t)(iInterior / iStride + ((iInterior % iStride) != 0)) * 2u;
	if ( iCapacity > (size_t)-1 / sizeof(*pIndices) ) return XUI_ERROR_OUT_OF_MEMORY;
	pIndices = (int*)xrtMalloc(sizeof(*pIndices) * iCapacity);
	if ( pIndices == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	iOutput = 0;
	pIndices[iOutput++] = 0;
	for ( iStart = 1; iStart < pSeries->iCount - 1; iStart += iStride ) {
		int iEnd = iStart + iStride;
		int iMin = iStart;
		int iMax = iStart;
		int i;
		if ( iEnd > pSeries->iCount - 1 ) iEnd = pSeries->iCount - 1;
		for ( i = iStart + 1; i < iEnd; i++ ) {
			if ( pSeries->pPoints[i].y < pSeries->pPoints[iMin].y ) iMin = i;
			if ( pSeries->pPoints[i].y > pSeries->pPoints[iMax].y ) iMax = i;
		}
		if ( iMin < iMax ) {
			pIndices[iOutput++] = iMin;
			if ( iMax != iMin ) pIndices[iOutput++] = iMax;
		} else {
			pIndices[iOutput++] = iMax;
			if ( iMin != iMax ) pIndices[iOutput++] = iMin;
		}
	}
	if ( pIndices[iOutput - 1] != pSeries->iCount - 1 ) {
		pIndices[iOutput++] = pSeries->iCount - 1;
	}
	pSeries->pLodIndices = pIndices;
	pSeries->iLodIndexCount = iOutput;
	pSeries->iLodStride = iStride;
	pSeries->iLodThreshold = pData->iLodThreshold;
	if ( iStride > pData->iLastLodStride ) pData->iLastLodStride = iStride;
	return XUI_OK;
}

static int __xuiChartSeriesSampleCount(const xui_chart_series_t* pSeries)
{
	return pSeries->pLodIndices != NULL ? pSeries->iLodIndexCount : pSeries->iCount;
}

static int __xuiChartSeriesSampleIndex(const xui_chart_series_t* pSeries, int iSample)
{
	return pSeries->pLodIndices != NULL ? pSeries->pLodIndices[iSample] : iSample;
}

static int __xuiChartDrawText(xui_draw_context pDraw, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags)
{
    xui_font pFont = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->pFont : NULL;
    const char* sText = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->sText : NULL;

	if ((pFont == NULL) || (sText == NULL) || (sText[0] == 0) || ((iColor & 0xffu) == 0u)) {
		return XUI_OK;
	}
	tRect = xuiInternalSnapRect(tRect);
	if ( (tRect.fW <= 0) || (tRect.fH <= 0) ) {
		return XUI_OK;
	}
	return xuiInternalDrawText(pDraw, pTextItem, tRect, iColor, iFlags);
}

static int __xuiChartDrawablePoint(float fX, float fY)
{
	return (fX == fX) && (fY == fY) && (fX > -100000000.0f) && (fX < 100000000.0f) && (fY > -100000000.0f) && (fY < 100000000.0f);
}

static xui_rect_t __xuiChartPointTargetRect(float fX, float fY)
{
	return __xuiChartDrawablePoint(fX, fY) ?
		xuiInternalRectFromFloatNearest(fX - 6.0f, fY - 6.0f, 12.0f, 12.0f) : (xui_rect_t){0};
}

static int __xuiChartDrawSymbol(xui_draw_context pDraw, float fX, float fY, float fSize, int iSymbol, uint32_t iColor)
{
	float r;

	if ((iSymbol == XUI_CHART_SYMBOL_NONE) || (pDraw == NULL) || (fSize <= 0.0f) || (__xuiChartColorAlpha(iColor) == 0) || !(__xuiChartDrawablePoint(fX, fY))) {
		return XUI_OK;
	}
	r = fSize * 0.5f;
	if ( iSymbol == XUI_CHART_SYMBOL_RECT ) {
		return xuiInternalDrawRectFill(pDraw, xuiInternalSnapRect((xui_rect_t){fX - r, fY - r, fSize, fSize}), iColor);
	}
	if ( iSymbol == XUI_CHART_SYMBOL_TRIANGLE ) {
		return xuiInternalDrawTriangleFill(pDraw, (xui_vec2_t){fX, fY - r}, (xui_vec2_t){fX + r, fY + r}, (xui_vec2_t){fX - r, fY + r}, iColor);
	}
	if ( iSymbol == XUI_CHART_SYMBOL_DIAMOND ) {
		int iRet;
		iRet = xuiInternalDrawTriangleFill(pDraw, (xui_vec2_t){fX, fY - r}, (xui_vec2_t){fX + r, fY}, (xui_vec2_t){fX, fY + r}, iColor);
		if ( iRet == XUI_OK ) iRet = xuiInternalDrawTriangleFill(pDraw, (xui_vec2_t){fX, fY - r}, (xui_vec2_t){fX, fY + r}, (xui_vec2_t){fX - r, fY}, iColor);
		return iRet;
	}
	return xuiInternalDrawCircleFill(pDraw, fX, fY, r, iColor);
}

static int __xuiChartSeriesValueRange(const xui_chart_series_t* pSeries, double* pMinValue, double* pMaxValue)
{
	double fMin;
	double fMax;
	int i;

	if ( (pSeries == NULL) || (pSeries->iCount <= 0) || (pSeries->pPoints == NULL) || (pMinValue == NULL) || (pMaxValue == NULL) ) {
		return 0;
	}
	fMin = pSeries->pPoints[0].value;
	fMax = pSeries->pPoints[0].value;
	for ( i = 1; i < pSeries->iCount; i++ ) {
		if ( pSeries->pPoints[i].value < fMin ) fMin = pSeries->pPoints[i].value;
		if ( pSeries->pPoints[i].value > fMax ) fMax = pSeries->pPoints[i].value;
	}
	*pMinValue = fMin;
	*pMaxValue = fMax;
	return 1;
}

static float __xuiChartValueRate(double fValue, double fMinValue, double fMaxValue)
{
	if ( fMaxValue == fMinValue ) {
		return 0.5f;
	}
	return (float)__xuiChartNormalizedRate(fValue, fMinValue, fMaxValue);
}

static int __xuiChartDrawAxes(xui_draw_context pDraw, xui_chart_data_t* pData)
{
	xui_rect_t tPlot;
	int i;
	int iRet;
	int iLabelSeries;

	tPlot = pData->tPlotRect;
	iLabelSeries = -1;
	for ( i = 0; i < pData->iSeriesCount; i++ ) {
		if ( pData->arrSeries[i].bVisible && (pData->arrSeries[i].iType != XUI_CHART_SERIES_PIE) && (pData->arrSeries[i].iCount > 0) ) {
			iLabelSeries = i;
			break;
		}
	}
	iRet = xuiInternalDrawRectFill(pDraw, tPlot, pData->iPlotColor);
	if ( iRet != XUI_OK ) return iRet;
	for ( i = 0; i <= 4; i++ ) {
		float x = tPlot.fX + tPlot.fW * (float)i / 4.0f;
		float y = tPlot.fY + tPlot.fH * (float)i / 4.0f;
		char sText[48];
		iRet = xuiInternalDrawLine(pDraw, x, tPlot.fY, x, tPlot.fY + tPlot.fH, 1.0f, pData->iGridColor);
		if ( iRet != XUI_OK ) return iRet;
		iRet = xuiInternalDrawLine(pDraw, tPlot.fX, y, tPlot.fX + tPlot.fW, y, 1.0f, pData->iGridColor);
		if ( iRet != XUI_OK ) return iRet;
		if ( pData->pFont != NULL ) {
			if ( __xuiChartHasVisibleBar(pData, XUI_CHART_BAR_HORIZONTAL) && (iLabelSeries >= 0) ) {
				int iPoint = (int)((double)(pData->arrSeries[iLabelSeries].iCount - 1) * (double)i / 4.0 + 0.5);
				const char* sLabel = NULL;
				double fXValue;
				if ( (iPoint >= 0) && (iPoint < pData->arrSeries[iLabelSeries].iCount) ) {
					sLabel = pData->arrSeries[iLabelSeries].pPoints[iPoint].label;
				}
				if ( sLabel == NULL ) {
					snprintf(sText, sizeof(sText), "%d", iPoint + 1);
					sLabel = sText;
				}
				iRet = __xuiChartDrawText(pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pData->pFont, .sText=sLabel, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_RIGHT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, (xui_rect_t){tPlot.fX - 46.0f, __xuiChartMapY(pData, (double)iPoint) - 8.0f, 40.0f, 16.0f}, pData->iTextColor, XUI_TEXT_ALIGN_RIGHT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
				if ( iRet != XUI_OK ) return iRet;
				fXValue = __xuiChartLerp(pData->fMinX, pData->fMaxX, (double)i / 4.0);
				snprintf(sText, sizeof(sText), "%.1f", fXValue);
				iRet = __xuiChartDrawText(pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pData->pFont, .sText=sText, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, (xui_rect_t){x - 28.0f, tPlot.fY + tPlot.fH + 4.0f, 56.0f, 18.0f}, pData->iTextColor, XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
				if ( iRet != XUI_OK ) return iRet;
			} else {
				double fYValue = __xuiChartLerp(pData->fMaxY, pData->fMinY, (double)i / 4.0);
				snprintf(sText, sizeof(sText), "%.1f", fYValue);
				iRet = __xuiChartDrawText(pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pData->pFont, .sText=sText, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_RIGHT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, (xui_rect_t){tPlot.fX - 46.0f, y - 8.0f, 40.0f, 16.0f}, pData->iTextColor, XUI_TEXT_ALIGN_RIGHT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
				if ( iRet != XUI_OK ) return iRet;
				if ( pData->iXAxisType == XUI_CHART_AXIS_CATEGORY && iLabelSeries >= 0 ) {
					int iPoint = (int)((double)(pData->arrSeries[iLabelSeries].iCount - 1) * (double)i / 4.0 + 0.5);
					const char* sLabel = NULL;
					if ( (iPoint >= 0) && (iPoint < pData->arrSeries[iLabelSeries].iCount) ) {
						sLabel = pData->arrSeries[iLabelSeries].pPoints[iPoint].label;
					}
					if ( sLabel == NULL ) {
						snprintf(sText, sizeof(sText), "%d", iPoint + 1);
						sLabel = sText;
					}
					iRet = __xuiChartDrawText(pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pData->pFont, .sText=sLabel, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, (xui_rect_t){x - 28.0f, tPlot.fY + tPlot.fH + 4.0f, 56.0f, 18.0f}, pData->iTextColor, XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
					if ( iRet != XUI_OK ) return iRet;
				} else {
					double fXValue = __xuiChartLerp(pData->fMinX, pData->fMaxX, (double)i / 4.0);
					snprintf(sText, sizeof(sText), "%.1f", fXValue);
					iRet = __xuiChartDrawText(pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pData->pFont, .sText=sText, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, (xui_rect_t){x - 28.0f, tPlot.fY + tPlot.fH + 4.0f, 56.0f, 18.0f}, pData->iTextColor, XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
					if ( iRet != XUI_OK ) return iRet;
				}
			}
		}
	}
	iRet = xuiInternalDrawLine(pDraw, tPlot.fX, tPlot.fY + tPlot.fH, tPlot.fX + tPlot.fW, tPlot.fY + tPlot.fH, 1.0f, pData->iAxisColor);
	if ( iRet != XUI_OK ) return iRet;
	return xuiInternalDrawLine(pDraw, tPlot.fX, tPlot.fY, tPlot.fX, tPlot.fY + tPlot.fH, 1.0f, pData->iAxisColor);
}

/* Only keep the four samples needed by the current Catmull-Rom span.
 * The area and stroke traverse exactly the same flattened curve. */
static xui_vec2_t __xuiChartLinePoint(xui_chart_data_t* pData, xui_chart_series_t* pSeries, int iSample)
{
	int i = __xuiChartSeriesSampleIndex(pSeries, iSample);
	double x = __xuiChartSeriesPointX(pData, pSeries, i);
	return (xui_vec2_t){__xuiChartMapX(pData, x), __xuiChartMapY(pData, pSeries->pPoints[i].y)};
}

static int __xuiChartAreaSpan(xui_draw_context pDraw, xui_vec2_t a,
	xui_vec2_t b, float y, uint32_t color)
{
	if ( a.fX == b.fX || (a.fY == y && b.fY == y) ) return XUI_OK;
	/* One indexed mesh keeps internal edges opaque to coverage calculations.
	 * Two independently antialiased triangles would darken their shared seam. */
	xui_mesh_vertex_t vertices[5] = {
		{a.fX, a.fY, color}, {b.fX, b.fY, color}, {a.fX, y, color}, {b.fX, y, color}
	};
	static const uint32_t span[] = {0, 1, 2, 2, 1, 3};
	static const uint32_t split[] = {0, 4, 2, 4, 1, 3};
	if ( (a.fY < y && b.fY > y) || (a.fY > y && b.fY < y) ) {
		/* Split at zero so translucent triangles never overlap across the baseline. */
		float x = a.fX + (b.fX - a.fX) * ((y - a.fY) / (b.fY - a.fY));
		vertices[4] = (xui_mesh_vertex_t){x, y, color};
		return xuiInternalDrawMeshTriangles(pDraw, vertices, 5, split, 6, 0);
	}
	return xuiInternalDrawMeshTriangles(pDraw, vertices, 4, span, 6, 0);
}

/* A value axis may double back while editing. The union of all bands to
 * zero at a given X is just [min(y, baseline), max(y, baseline)]. Collect
 * this only for folded series so translucent paint is applied once per pixel.
 * Clip before conversion to int even for very distant zoomed-out samples. */
typedef struct xui_chart_band_t {
	float top, bottom;
} xui_chart_band_t;

static void __xuiChartAccumulateBand(xui_chart_band_t* bands, int first, int count,
	double scale, xui_vec2_t a, xui_vec2_t b)
{
	if ( a.fX == b.fX ) return;
	double x0 = a.fX * scale - first - 0.5, x1 = b.fX * scale - first - 0.5;
	int left = (int)ceil(fmin(count, fmax(0, fmin(x0, x1))));
	int right = (int)ceil(fmin(count, fmax(0, fmax(x0, x1))));
	for ( int i = left; i < right; ++i ) {
		float y = (float)(a.fY + (i - x0) / (x1 - x0) * ((double)b.fY - a.fY));
		bands[i].top = fminf(bands[i].top, y);
		bands[i].bottom = fmaxf(bands[i].bottom, y);
	}
}

static int __xuiChartPaintBands(xui_draw_context draw, const xui_chart_band_t* bands,
	int first, int count, double scale, xui_rect_t plot, uint32_t color)
{
	for ( int i = 0; i < count; ) {
		int start = i++;
		while ( i < count && bands[i].top == bands[start].top && bands[i].bottom == bands[start].bottom ) i++;
		float top = fmaxf(plot.fY, bands[start].top);
		float bottom = fminf(plot.fY + plot.fH, bands[start].bottom);
		if ( top >= bottom ) continue;
		float left = (float)((first + start) / scale), right = (float)((first + i) / scale);
		int ret = __xuiChartAreaSpan(draw, (xui_vec2_t){left, top}, (xui_vec2_t){right, top}, bottom, color);
		if ( ret != XUI_OK ) return ret;
	}
	return XUI_OK;
}

typedef struct xui_chart_dash_t {
	double lengths[XUI_CHART_DASH_CAPACITY];
	double period;
	double phase;
	int count;
} xui_chart_dash_t;

static int __xuiChartClipSpan(double start, double delta, double min, double max,
	double* from, double* to)
{
	if ( delta == 0 ) return start >= min && start <= max;
	double a = (min - start) / delta;
	double b = (max - start) / delta;
	*from = fmax(*from, fmin(a, b));
	*to = fmin(*to, fmax(a, b));
	return *to > *from;
}

/* Advance over the full segment, but only emit dashes inside the plot.
 * This also bounds work for zoomed-in data with very distant endpoints. */
static int __xuiChartDashSpan(xui_draw_context pDraw, xui_rect_t plot,
	xui_chart_dash_t* dash, xui_vec2_t a, xui_vec2_t b, uint32_t color)
{
	double dx = (double)b.fX - a.fX, dy = (double)b.fY - a.fY;
	double length = hypot(dx, dy);
	if ( length == 0 ) return XUI_OK;
	double phase = dash->phase, from = 0, to = 1;
	dash->phase = fmod(phase + length, dash->period);
	if ( !__xuiChartClipSpan(a.fX, dx, plot.fX - 1.0, plot.fX + 1.0 + plot.fW, &from, &to) ||
	     !__xuiChartClipSpan(a.fY, dy, plot.fY - 1.0, plot.fY + 1.0 + plot.fH, &from, &to) )
		return XUI_OK;
	phase = fmod(phase + from * length, dash->period);
	unsigned index = 0;
	while ( phase >= dash->lengths[index % dash->count] ) {
		phase -= dash->lengths[index % dash->count];
		index++;
	}
	double x = a.fX + from * dx, y = a.fY + from * dy;
	double distance = (to - from) * length;
	dx /= length;
	dy /= length;
	for ( double pos = 0; pos < distance; index++ ) {
		double end = fmin(distance, pos + (dash->lengths[index % dash->count] - phase));
		if ( !(index & 1u) ) {
			int ret = xuiInternalDrawLine(pDraw, (float)(x + pos * dx), (float)(y + pos * dy),
				(float)(x + end * dx), (float)(y + end * dy), 2.0f, color);
			if ( ret != XUI_OK ) return ret;
		}
		pos = end;
		phase = 0;
	}
	return XUI_OK;
}

static int __xuiChartDrawLineSeries(xui_draw_context pDraw, xui_chart_data_t* pData,
	xui_chart_series_t* pSeries)
{
	int count = __xuiChartSeriesSampleCount(pSeries);
	if ( pSeries->iLodStride > pData->iLastLodStride ) pData->iLastLodStride = pSeries->iLodStride;
	if ( count < 1 ) return XUI_OK;
	uint32_t stroke = __xuiChartAnimatedColor(pData, pSeries->iColor);
	uint32_t fill = __xuiChartAnimatedColor(pData, pSeries->iAreaColor);
	float baseline = __xuiChartMapY(pData, 0.0);
	xui_chart_dash_t dash = {0};
	dash.count = pSeries->iDashCount;
	for ( int i = 0; i < dash.count; i++ ) {
		/* Subpixel dashes need a finite step even for denormal style values. */
		dash.lengths[i] = fmax(0.25, pSeries->arrDash[i]);
		dash.period += dash.lengths[i];
	}
	if ( dash.count & 1 ) dash.period *= 2;
	for ( int area = pSeries->bAreaFill; area >= 0 && count > 1; area-- ) {
		xui_chart_band_t* bands = NULL;
		int first = 0, columns = 0;
		double scale = 1.0;
		if ( area && pSeries->bXReverses && pData->iXAxisType == XUI_CHART_AXIS_VALUE ) {
			xui_rect_t plot = pData->tPlotRect;
			scale = xuiInternalDrawGroup(pDraw)->fRenderScale;
			double left = round(plot.fX * scale), right = round((plot.fX + (double)plot.fW) * scale);
			if ( right <= left ) continue;
			if ( left < 0 || right > INT_MAX || right - left > SIZE_MAX / sizeof(*bands) ) return XUI_ERROR_LIMIT_EXCEEDED;
			first = (int)left;
			columns = (int)(right - left);
			bands = xrtMalloc(columns * sizeof(*bands));
			if ( !bands ) return XUI_ERROR_OUT_OF_MEMORY;
			for ( int i = 0; i < columns; i++ ) bands[i] = (xui_chart_band_t){baseline, baseline};
		}
		xui_vec2_t a = __xuiChartLinePoint(pData, pSeries, 0), before = a;
		xui_vec2_t b = __xuiChartLinePoint(pData, pSeries, 1);
		for ( int i = 1; i < count; i++ ) {
			xui_vec2_t after = i + 1 < count ? __xuiChartLinePoint(pData, pSeries, i + 1) : b;
			xui_vec2_t start = a, c1 = a, c2 = b;
			int steps = 1;
			if ( pSeries->bSmooth ) {
				c1.fX += (b.fX - before.fX) / 6.0f;
				c1.fY += (b.fY - before.fY) / 6.0f;
				c2.fX -= (after.fX - a.fX) / 6.0f;
				c2.fY -= (after.fY - a.fY) / 6.0f;
				/* Uneven sample spacing can pull a tangent outside its own span. */
				if ( pSeries->bAreaFill ) {
					float mid = (a.fX + b.fX) * 0.5f;
					if ( a.fX <= b.fX ) {
						c1.fX = fminf(c1.fX, mid);
						c2.fX = fmaxf(c2.fX, mid);
					} else {
						c1.fX = fmaxf(c1.fX, mid);
						c2.fX = fminf(c2.fX, mid);
					}
				}
				/* Bound chord error by the cubic's second derivative, up to 32 steps. */
				float u = hypotf(a.fX - 2*c1.fX + c2.fX, a.fY - 2*c1.fY + c2.fY);
				float v = hypotf(c1.fX - 2*c2.fX + b.fX, c1.fY - 2*c2.fY + b.fY);
				steps = (int)fminf(32, fmaxf(1, ceilf(sqrtf(3 * fmaxf(u, v)))));
			}
			for ( int j = 1; j <= steps; j++ ) {
				xui_vec2_t end = b;
				if ( j != steps ) {
					float t = (float)j / steps, s = 1.0f - t;
					end.fX = s*s*s*a.fX + 3*s*s*t*c1.fX + 3*s*t*t*c2.fX + t*t*t*b.fX;
					end.fY = s*s*s*a.fY + 3*s*s*t*c1.fY + 3*s*t*t*c2.fY + t*t*t*b.fY;
				}
				if ( bands ) {
					__xuiChartAccumulateBand(bands, first, columns, scale, start, end);
					start = end;
					continue;
				}
				int ret;
				if ( area ) ret = __xuiChartAreaSpan(pDraw, start, end, baseline, fill);
				else if ( dash.count ) ret = __xuiChartDashSpan(pDraw, pData->tPlotRect, &dash, start, end, stroke);
				else ret = xuiInternalDrawLine(pDraw, start.fX, start.fY, end.fX, end.fY, 2.0f, stroke);
				if ( ret != XUI_OK ) return ret;
				start = end;
			}
			before = a;
			a = b;
			b = after;
		}
		if ( bands ) {
			int ret = __xuiChartPaintBands(pDraw, bands, first, columns, scale, pData->tPlotRect, fill);
			xrtFree(bands);
			if ( ret != XUI_OK ) return ret;
		}
	}
	if ( pSeries->iSymbol == XUI_CHART_SYMBOL_NONE ) return XUI_OK;
	for ( int i = 0; i < count; i++ ) {
		xui_vec2_t p = __xuiChartLinePoint(pData, pSeries, i);
		int ret = __xuiChartDrawSymbol(pDraw, p.fX, p.fY, pSeries->fSymbolSize, pSeries->iSymbol, stroke);
		if ( ret != XUI_OK ) return ret;
	}
	return XUI_OK;
}

static int __xuiChartVisibleBarSeries(const xui_chart_data_t* pData)
{
	int i;
	int iCount;

	iCount = 0;
	for ( i = 0; i < pData->iSeriesCount; i++ ) {
		if ( pData->arrSeries[i].bVisible && (pData->arrSeries[i].iType == XUI_CHART_SERIES_BAR) ) {
			iCount++;
		}
	}
	return iCount;
}

static int __xuiChartBarVisibleIndex(const xui_chart_data_t* pData, int iSeries)
{
	int i;
	int iIndex;

	iIndex = 0;
	for ( i = 0; i < iSeries; i++ ) {
		if ( pData->arrSeries[i].bVisible && (pData->arrSeries[i].iType == XUI_CHART_SERIES_BAR) ) {
			iIndex++;
		}
	}
	return iIndex;
}

static void __xuiChartStackedBarRange(const xui_chart_data_t* pData, int iSeries, int iItem, double* pStart, double* pEnd)
{
	double fStart;
	double fValue;
	int i;

	fStart = 0.0;
	fValue = pData->arrSeries[iSeries].pPoints[iItem].y;
	for ( i = 0; i < iSeries; i++ ) {
		const xui_chart_series_t* pSeries = &pData->arrSeries[i];
		double y;
		if ( !pSeries->bVisible || (pSeries->iType != XUI_CHART_SERIES_BAR) || (iItem >= pSeries->iCount) ) {
			continue;
		}
		y = pSeries->pPoints[iItem].y;
		if ( ((fValue >= 0.0) && (y >= 0.0)) || ((fValue < 0.0) && (y < 0.0)) ) {
			fStart = __xuiChartSaturatingAdd(fStart, y);
		}
	}
	if ( pStart != NULL ) *pStart = fStart;
	if ( pEnd != NULL ) *pEnd = __xuiChartSaturatingAdd(fStart, fValue);
}

typedef struct xui_chart_bar_layout_t {
	float fWidth;
	float fInset;
	float fOffset;
	float fBaseline;
} xui_chart_bar_layout_t;

static xui_chart_bar_layout_t __xuiChartBarLayout(const xui_chart_data_t* pData, int iSeries)
{
	const xui_chart_series_t* pSeries = &pData->arrSeries[iSeries];
	int bHorizontal = pData->iBarDirection == XUI_CHART_BAR_HORIZONTAL;
	int bStacked = pData->iBarMode == XUI_CHART_BAR_STACKED;
	int iBarCount = bStacked ? 1 : __xuiChartVisibleBarSeries(pData);
	float fSlot = (bHorizontal ? pData->tPlotRect.fH : pData->tPlotRect.fW) /
		(float)(pSeries->iCount > 1 ? pSeries->iCount : 1);
	float fWidth = fSlot * 0.72f / (float)iBarCount;
	return (xui_chart_bar_layout_t){fWidth, fSlot * 0.36f,
		bStacked ? 0.0f : fWidth * (float)__xuiChartBarVisibleIndex(pData, iSeries),
		bHorizontal ? __xuiChartMapX(pData, 0.0) : __xuiChartMapY(pData, 0.0)};
}

static void __xuiChartSetRectTarget(xui_chart_hit_t* pHit, xui_rect_t tRect)
{
	pHit->tRect = tRect;
	pHit->fX = tRect.fX + tRect.fW * 0.5f;
	pHit->fY = tRect.fY + tRect.fH * 0.5f;
}

static xui_rect_t __xuiChartVisibleBarRect(const xui_chart_data_t* pData, int iSeries, int iItem,
	xui_chart_bar_layout_t tLayout, xui_chart_hit_t* pTarget)
{
	const xui_chart_series_t* pSeries = &pData->arrSeries[iSeries];
	int bHorizontal = pData->iBarDirection == XUI_CHART_BAR_HORIZONTAL;
	float fStart = tLayout.fBaseline;
	double fEndValue = pSeries->pPoints[iItem].y;
	float fCategory = bHorizontal ? __xuiChartMapY(pData, (double)iItem) :
		__xuiChartMapX(pData, __xuiChartSeriesPointX(pData, pSeries, iItem));
	fCategory = fCategory - tLayout.fInset + tLayout.fOffset;
	if ( pData->iBarMode == XUI_CHART_BAR_STACKED ) {
		double fStartValue;
		__xuiChartStackedBarRange(pData, iSeries, iItem, &fStartValue, &fEndValue);
		fStart = bHorizontal ? __xuiChartMapX(pData, fStartValue) : __xuiChartMapY(pData, fStartValue);
	}
	float fEnd = bHorizontal ? __xuiChartMapX(pData, fEndValue) : __xuiChartMapY(pData, fEndValue);
	float fLow = fEnd < fStart ? fEnd : fStart;
	float fLength = fabsf(fEnd - fStart);
	/* Match paint's integer geometry without casting far-outside projections to int. */
	double fX = truncf(bHorizontal ? fLow : fCategory);
	double fY = truncf(bHorizontal ? fCategory : fLow);
	double fW = truncf(bHorizontal ? fLength : tLayout.fWidth);
	double fH = truncf(bHorizontal ? tLayout.fWidth : fLength);
	xui_rect_t tPlot = pData->tPlotRect;
	double fLeft = fmax(fX, tPlot.fX);
	double fTop = fmax(fY, tPlot.fY);
	double fRight = fmin(fX + fW, (double)tPlot.fX + tPlot.fW);
	double fBottom = fmin(fY + fH, (double)tPlot.fY + tPlot.fH);
	xui_rect_t tVisible = {0};
	if ( fRight > fLeft && fBottom > fTop ) {
		tVisible = (xui_rect_t){(int)fLeft, (int)fTop, (int)(fRight - fLeft), (int)(fBottom - fTop)};
		if ( pTarget != NULL ) __xuiChartSetRectTarget(pTarget, tVisible);
	} else if ( pTarget != NULL ) {
		/* Keep the raw center for navigation to a fully clipped bar. */
		pTarget->fX = (float)(fX + fW * 0.5);
		pTarget->fY = (float)(fY + fH * 0.5);
		pTarget->tRect = tVisible;
		/* A zero-length bar still has a keyboard target at the baseline. */
		if ( (fW == 0.0 || fH == 0.0) && __xuiChartDrawablePoint(pTarget->fX, pTarget->fY) ) {
			pTarget->tRect = xuiInternalRectFromFloatNearest(pTarget->fX - 6.0f,
				pTarget->fY - 6.0f, 12.0f, 12.0f);
		}
	}
	return tVisible;
}

static int __xuiChartDrawBarSeries(xui_draw_context pDraw, xui_chart_data_t* pData, int iSeries)
{
	xui_chart_series_t* pSeries = &pData->arrSeries[iSeries];
	xui_chart_bar_layout_t tLayout = __xuiChartBarLayout(pData, iSeries);
	int bAnimate = pData->iBarDirection == XUI_CHART_BAR_HORIZONTAL || pData->iBarMode != XUI_CHART_BAR_STACKED;
	int i;
	for ( i = 0; i < pSeries->iCount; i++ ) {
		xui_rect_t tBar = __xuiChartVisibleBarRect(pData, iSeries, i, tLayout, NULL);
		if ( tBar.fW > 0.0f && tBar.fH > 0.0f ) {
			uint32_t iColor = pSeries->pPoints[i].color != 0 ? pSeries->pPoints[i].color : pSeries->iColor;
			int iRet = xuiInternalDrawRectFill(pDraw, tBar,
				bAnimate ? __xuiChartAnimatedColor(pData, iColor) : iColor);
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	return XUI_OK;
}

static int __xuiChartDrawScatterSeries(xui_draw_context pDraw, xui_chart_data_t* pData, xui_chart_series_t* pSeries)
{
	double fMinValue;
	double fMaxValue;
	int iSampleCount;
	int i;
	int iRet;

	fMinValue = 0.0;
	fMaxValue = 0.0;
	iRet = __xuiChartEnsureSeriesLod(pData, pSeries);
	if ( iRet != XUI_OK ) return iRet;
	iSampleCount = __xuiChartSeriesSampleCount(pSeries);
	(void)__xuiChartSeriesValueRange(pSeries, &fMinValue, &fMaxValue);
	for ( i = 0; i < iSampleCount; i++ ) {
		int iPoint = __xuiChartSeriesSampleIndex(pSeries, i);
		float fRate = __xuiChartValueRate(pSeries->pPoints[iPoint].value, fMinValue, fMaxValue);
		float fSize = pSeries->bValueRadius ? (pSeries->fValueRadiusMin + (pSeries->fValueRadiusMax - pSeries->fValueRadiusMin) * fRate) : pSeries->fSymbolSize;
		uint32_t iColor = pSeries->iColor;
		float fX = __xuiChartMapX(pData, __xuiChartSeriesPointX(pData, pSeries, iPoint));
		float fY = __xuiChartMapY(pData, pSeries->pPoints[iPoint].y);
		if ( pSeries->bValueColor ) {
			iColor = __xuiChartBlendColor(pSeries->iValueColorMin, pSeries->iValueColorMax, fRate);
		}
		if ( pSeries->pPoints[iPoint].color != 0 ) {
			iColor = pSeries->pPoints[iPoint].color;
		}
		iColor = __xuiChartAnimatedColor(pData, iColor);
		iRet = __xuiChartDrawSymbol(pDraw, fX, fY, fSize, pSeries->iSymbol, iColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiChartVisiblePieSeries(const xui_chart_data_t* pData)
{
	int i;
	int iCount;

	iCount = 0;
	for ( i = 0; i < pData->iSeriesCount; i++ ) {
		if ( pData->arrSeries[i].bVisible && (pData->arrSeries[i].iType == XUI_CHART_SERIES_PIE) ) {
			iCount++;
		}
	}
	return iCount;
}

static int __xuiChartPieVisibleIndex(const xui_chart_data_t* pData, int iSeries)
{
	int i;
	int iIndex;

	iIndex = 0;
	for ( i = 0; i < iSeries; i++ ) {
		if ( pData->arrSeries[i].bVisible && (pData->arrSeries[i].iType == XUI_CHART_SERIES_PIE) ) {
			iIndex++;
		}
	}
	return iIndex;
}

typedef struct xui_chart_pie_ring_t {
	float fCx;
	float fCy;
	float fInner;
	float fOuter;
} xui_chart_pie_ring_t;

static xui_chart_pie_ring_t __xuiChartPieRing(const xui_chart_data_t* pData, int iSeries)
{
	int iRingCount;
	int iRingIndex;
	float fInnerRate;
	float fOuterRate;
	float fSpanRate;
	xui_rect_t tPlot = pData->tPlotRect;
	float fRadius = (tPlot.fW < tPlot.fH ? tPlot.fW : tPlot.fH) * 0.42f;

	iRingCount = __xuiChartVisiblePieSeries(pData);
	if ( iRingCount <= 0 ) iRingCount = 1;
	iRingIndex = __xuiChartPieVisibleIndex(pData, iSeries);
	if ( iRingIndex < 0 ) iRingIndex = 0;
	if ( iRingIndex >= iRingCount ) iRingIndex = iRingCount - 1;
	fSpanRate = (1.0f - pData->fPieInnerRadius) / (float)iRingCount;
	fInnerRate = pData->fPieInnerRadius + fSpanRate * (float)iRingIndex;
	fOuterRate = pData->fPieInnerRadius + fSpanRate * (float)(iRingIndex + 1);
	return (xui_chart_pie_ring_t){tPlot.fX + tPlot.fW * 0.5f, tPlot.fY + tPlot.fH * 0.5f,
		fRadius * fInnerRate, fRadius * fOuterRate};
}

static int __xuiChartPieItemAt(const xui_chart_series_t* pSeries, int iRank)
{
	return pSeries->pPiePositiveItems != NULL ? pSeries->pPiePositiveItems[iRank] : iRank;
}

static int __xuiChartPieItemRank(const xui_chart_series_t* pSeries, int iItem)
{
	if ( pSeries->pPiePositiveItems == NULL ) return iItem;
	int lo = 0, hi = pSeries->iPiePositiveCount;
	while ( lo < hi ) {
		int mid = lo + (hi - lo) / 2;
		if ( pSeries->pPiePositiveItems[mid] < iItem ) lo = mid + 1;
		else hi = mid;
	}
	return lo;
}

static int __xuiChartPieCheckpointCount(int iPositiveCount)
{
	return iPositiveCount > 0 ? (iPositiveCount - 1) / XUI_CHART_PIE_BLOCK_SIZE : 0;
}

static double __xuiChartPieAdvanceAngle(double fAngle, double fWeight, double fTotal)
{
	return fAngle + (fWeight / fTotal) * XUI_CHART_PI * 2.0;
}

static double __xuiChartRoseAngle(const xui_chart_series_t* pSeries, double fSlot)
{
	return XUI_CHART_PIE_START + XUI_CHART_PI * 2.0 * fSlot / (double)pSeries->iCount;
}

static float __xuiChartRoseOuter(const xui_chart_series_t* pSeries, int iItem, xui_chart_pie_ring_t tRing)
{
	return tRing.fInner + (tRing.fOuter - tRing.fInner) * (float)(pSeries->pPoints[iItem].value / pSeries->fPieMax);
}

static inline double __xuiChartPieSlice(const xui_chart_series_t* pSeries, int iItem, int bRose,
	xui_chart_pie_ring_t tRing, double* pAngle, float* pOuter)
{
	if ( bRose ) {
		*pAngle = __xuiChartRoseAngle(pSeries, (double)iItem);
		*pOuter = __xuiChartRoseOuter(pSeries, iItem, tRing);
		return __xuiChartRoseAngle(pSeries, (double)(iItem + 1));
	}
	*pOuter = tRing.fOuter;
	return __xuiChartPieAdvanceAngle(*pAngle, pSeries->pPoints[iItem].value / pSeries->fPieMax, pSeries->fPieTotal);
}

static xui_vec2_t __xuiChartPieAnchor(xui_chart_pie_ring_t tRing, float fOuter, double fAngle)
{
	float fRadius = (tRing.fInner + fOuter) * 0.5f;
	return (xui_vec2_t){tRing.fCx + (float)cos(fAngle) * fRadius, tRing.fCy + (float)sin(fAngle) * fRadius};
}

static double __xuiChartPieWeightBefore(const xui_chart_series_t* pSeries, int iItem)
{
	int iRank = __xuiChartPieItemRank(pSeries, iItem);
	int iBlock = iRank / XUI_CHART_PIE_BLOCK_SIZE;
	double fBefore = iBlock > 0 ? pSeries->pPieCheckpoints[iBlock - 1].fBefore : 0.0;
	for ( int k = iBlock * XUI_CHART_PIE_BLOCK_SIZE; k < iRank; ++k ) {
		fBefore += pSeries->pPoints[__xuiChartPieItemAt(pSeries, k)].value / pSeries->fPieMax;
	}
	return fBefore;
}

static int __xuiChartPieHitBlock(const xui_chart_series_t* pSeries, int bRose, double fPointAngle)
{
	int lo = 1, hi = 1 + __xuiChartPieCheckpointCount(pSeries->iPiePositiveCount);
	while ( lo < hi ) {
		int mid = lo + (hi - lo) / 2;
		double fStart = bRose ? __xuiChartRoseAngle(pSeries,
			(double)__xuiChartPieItemAt(pSeries, mid * XUI_CHART_PIE_BLOCK_SIZE)) :
			pSeries->pPieCheckpoints[mid - 1].fAngle;
		/* At equality, the preceding slice may own the inclusive edge, even on a plateau. */
		if ( fStart < fPointAngle ) lo = mid + 1;
		else hi = mid;
	}
	return lo - 1;
}

static int __xuiChartDrawPieSliceMesh(xui_draw_context pDraw, float fCx, float fCy, float fInnerRadius, float fOuterRadius, double fAngle, double fNext, int iSteps, uint32_t iColor)
{
	xui_mesh_vertex_t arrVertices[(XUI_CHART_PIE_MAX_STEPS + 1) * 2];
	uint32_t arrIndices[XUI_CHART_PIE_MAX_STEPS * 6];
	int iVertexCount;
	int iIndexCount;
	int s;
	int iRet;

	if ( iSteps < 2 ) {
		iSteps = 2;
	}
	if ( iSteps > XUI_CHART_PIE_MAX_STEPS ) {
		iSteps = XUI_CHART_PIE_MAX_STEPS;
	}
	if ( fInnerRadius <= 0.0f ) {
		iVertexCount = iSteps + 2;
		iIndexCount = iSteps * 3;
	} else {
		iVertexCount = (iSteps + 1) * 2;
		iIndexCount = iSteps * 6;
	}
	if ( fInnerRadius <= 0.0f ) {
		arrVertices[0] = (xui_mesh_vertex_t){fCx, fCy, iColor};
		for ( s = 0; s <= iSteps; s++ ) {
			double a = fAngle + (fNext - fAngle) * (double)s / (double)iSteps;
			arrVertices[s + 1] = (xui_mesh_vertex_t){fCx + (float)cos(a) * fOuterRadius, fCy + (float)sin(a) * fOuterRadius, iColor};
		}
		for ( s = 0; s < iSteps; s++ ) {
			arrIndices[(s * 3) + 0] = 0u;
			arrIndices[(s * 3) + 1] = (uint32_t)(s + 1);
			arrIndices[(s * 3) + 2] = (uint32_t)(s + 2);
		}
	} else {
		for ( s = 0; s <= iSteps; s++ ) {
			double a = fAngle + (fNext - fAngle) * (double)s / (double)iSteps;
			arrVertices[(s * 2) + 0] = (xui_mesh_vertex_t){fCx + (float)cos(a) * fOuterRadius, fCy + (float)sin(a) * fOuterRadius, iColor};
			arrVertices[(s * 2) + 1] = (xui_mesh_vertex_t){fCx + (float)cos(a) * fInnerRadius, fCy + (float)sin(a) * fInnerRadius, iColor};
		}
		for ( s = 0; s < iSteps; s++ ) {
			int iBase = s * 2;
			int iIndex = s * 6;
			arrIndices[iIndex + 0] = (uint32_t)iBase;
			arrIndices[iIndex + 1] = (uint32_t)(iBase + 2);
			arrIndices[iIndex + 2] = (uint32_t)(iBase + 3);
			arrIndices[iIndex + 3] = (uint32_t)iBase;
			arrIndices[iIndex + 4] = (uint32_t)(iBase + 3);
			arrIndices[iIndex + 5] = (uint32_t)(iBase + 1);
		}
	}
	iRet = xuiInternalDrawMeshTriangles(pDraw, arrVertices, iVertexCount, arrIndices, iIndexCount, 0);
	return iRet;
}

static int __xuiChartDrawPieSeries(xui_draw_context pDraw, xui_chart_data_t* pData, int iSeries)
{
	const xui_chart_series_t* pSeries = &pData->arrSeries[iSeries];
	if ( pSeries->iPiePositiveCount == 0 ) return XUI_OK;
	int bRose = pData->iPieMode == XUI_CHART_PIE_ROSE;
	xui_chart_pie_ring_t tRing = __xuiChartPieRing(pData, iSeries);
	float fCx = tRing.fCx, fCy = tRing.fCy, fInnerRadius = tRing.fInner;
	double fAngle = XUI_CHART_PIE_START;
	for ( int k = 0; k < pSeries->iPiePositiveCount; ++k ) {
		int i = __xuiChartPieItemAt(pSeries, k);
		float fSliceOuterRadius;
		double fNext = __xuiChartPieSlice(pSeries, i, bRose, tRing, &fAngle, &fSliceOuterRadius);
		int iSteps = (int)((fNext - fAngle) / (XUI_CHART_PI * 2.0) * (double)XUI_CHART_PIE_SEGMENTS) + 1;
		if ( iSteps < 2 ) iSteps = 2;
		uint32_t iColor = (pSeries->pPoints[i].color != 0) ? pSeries->pPoints[i].color : __xuiChartPalette(i);
		iColor = __xuiChartAnimatedColor(pData, iColor);
		int iRet = __xuiChartDrawPieSliceMesh(pDraw, fCx, fCy, fInnerRadius, fSliceOuterRadius, fAngle, fNext, iSteps, iColor);
		if ( iRet == XUI_ERROR_UNSUPPORTED ) {
			for ( int s = 0; s < iSteps; s++ ) {
				double a0 = fAngle + (fNext - fAngle) * (double)s / (double)iSteps;
				double a1 = fAngle + (fNext - fAngle) * (double)(s + 1) / (double)iSteps;
				xui_vec2_t tOuter0 = {fCx + (float)cos(a0) * fSliceOuterRadius, fCy + (float)sin(a0) * fSliceOuterRadius};
				xui_vec2_t tOuter1 = {fCx + (float)cos(a1) * fSliceOuterRadius, fCy + (float)sin(a1) * fSliceOuterRadius};
				xui_vec2_t tInner0 = {fCx + (float)cos(a0) * fInnerRadius, fCy + (float)sin(a0) * fInnerRadius};
				xui_vec2_t tInner1 = {fCx + (float)cos(a1) * fInnerRadius, fCy + (float)sin(a1) * fInnerRadius};
				if ( fInnerRadius <= 0.0f ) {
					iRet = xuiInternalDrawTriangleFill(pDraw, (xui_vec2_t){fCx, fCy}, tOuter0, tOuter1, iColor);
					if ( iRet != XUI_OK ) return iRet;
				} else {
					iRet = xuiInternalDrawTriangleFill(pDraw, tOuter0, tOuter1, tInner1, iColor);
					if ( iRet != XUI_OK ) return iRet;
					iRet = xuiInternalDrawTriangleFill(pDraw, tOuter0, tInner1, tInner0, iColor);
					if ( iRet != XUI_OK ) return iRet;
				}
			}
		} else if ( iRet != XUI_OK ) {
			return iRet;
		}
		fAngle = fNext;
	}
	return XUI_OK;
}

static int __xuiChartDrawLegend(xui_widget pWidget, xui_draw_context pDraw, xui_chart_data_t* pData, xui_rect_t tContent)
{
	uint32_t iHiddenColor = XUI_COLOR_RGBA(120, 128, 136, 120);
	int i;
	float fX;
	float fY;

	if ( !pData->bLegendVisible ) {
		return XUI_OK;
	}
	fX = tContent.fX + tContent.fW - 108.0f;
	(void)__xuiChartStyleColor(pWidget, "chart.legend.hidden_color", &iHiddenColor);
	fY = tContent.fY + 36.0f;
	for ( i = 0; i < pData->iSeriesCount; i++ ) {
		xui_rect_t tSwatch = {fX, fY + (float)i * 20.0f + 4.0f, 10.0f, 10.0f};
		xui_rect_t tText = {fX + 16.0f, fY + (float)i * 20.0f, 90.0f, 18.0f};
		uint32_t iColor = pData->arrSeries[i].bVisible ? pData->arrSeries[i].iColor : iHiddenColor;
		int iRet = xuiInternalDrawRectFill(pDraw, tSwatch, iColor);
		if ( iRet != XUI_OK ) return iRet;
		iRet = __xuiChartDrawText(pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pData->pFont, .sText=pData->arrSeries[i].sName, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tText, pData->iTextColor, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiChartItemAvailable(const xui_chart_data_t* pData, int iSeries, int iItem)
{
	const xui_chart_series_t* pSeries;
	if ( iSeries < 0 || iSeries >= pData->iSeriesCount ) return 0;
	pSeries = &pData->arrSeries[iSeries];
	return pSeries->bVisible && iItem >= 0 && iItem < pSeries->iCount &&
		(pSeries->iType != XUI_CHART_SERIES_PIE || pSeries->pPoints[iItem].value > 0.0);
}

static int __xuiChartTargetValid(const xui_chart_data_t* pData, const xui_chart_hit_t* pHit)
{
	if ( pHit->iPart == XUI_CHART_HIT_LEGEND ) {
		return pData->bLegendVisible && pHit->iSeries >= 0 && pHit->iSeries < pData->iSeriesCount;
	}
	return pHit->iPart == XUI_CHART_HIT_SERIES && __xuiChartItemAvailable(pData, pHit->iSeries, pHit->iItem);
}

static int __xuiChartSameTarget(const xui_chart_hit_t* pA, const xui_chart_hit_t* pB)
{
	return pA->iPart == pB->iPart && pA->iSeries == pB->iSeries && pA->iItem == pB->iItem;
}

static xui_chart_accessible_selection_t __xuiChartAccessibleSelection(const xui_chart_data_t* pData);
static void __xuiChartTrackAccessibleSelection(xui_widget pWidget, xui_chart_data_t* pData,
	const xui_chart_accessible_selection_t* pBefore);

static int __xuiChartSelectTarget(xui_widget pWidget, xui_chart_data_t* pData, xui_chart_hit_t tHit)
{
	int bChanged = !__xuiChartSameTarget(&pData->tSelected, &tHit);
	pData->tSelected = tHit;
	if ( bChanged ) __xuiChartTrackAccessibleSelection(pWidget, pData, NULL);
	return bChanged;
}

/* A single tab stop traverses data in series/item order, then every legend entry. */
static int __xuiChartStepTarget(const xui_chart_data_t* pData, const xui_chart_hit_t* pCurrent,
	int iStep, xui_chart_hit_t* pNext)
{
	int bValid = __xuiChartTargetValid(pData, pCurrent);
	int iPart = bValid ? pCurrent->iPart : XUI_CHART_HIT_NONE;
	int i, j;
	memset(pNext, 0, sizeof(*pNext));
	pNext->iSize = sizeof(*pNext);
	if ( iStep < 0 && iPart != XUI_CHART_HIT_SERIES && pData->bLegendVisible ) {
		i = (iPart == XUI_CHART_HIT_LEGEND) ? pCurrent->iSeries - 1 : pData->iSeriesCount - 1;
		if ( i >= 0 ) goto legend;
	}
	if ( iPart != XUI_CHART_HIT_LEGEND || iStep < 0 ) {
		i = (iPart == XUI_CHART_HIT_SERIES) ? pCurrent->iSeries : (iStep > 0 ? 0 : pData->iSeriesCount - 1);
		for ( ; i >= 0 && i < pData->iSeriesCount; i += iStep ) {
			const xui_chart_series_t* pSeries = &pData->arrSeries[i];
			if ( !pSeries->bVisible ) continue;
			j = (iPart == XUI_CHART_HIT_SERIES && i == pCurrent->iSeries) ?
				pCurrent->iItem + iStep : (iStep > 0 ? 0 : pSeries->iCount - 1);
			for ( ; j >= 0 && j < pSeries->iCount; j += iStep ) {
				if ( !__xuiChartItemAvailable(pData, i, j) ) continue;
				pNext->iPart = XUI_CHART_HIT_SERIES;
				pNext->iSeries = i;
				pNext->iItem = j;
				return 1;
			}
		}
	}
	if ( iStep > 0 && pData->bLegendVisible ) {
		i = (iPart == XUI_CHART_HIT_LEGEND) ? pCurrent->iSeries + 1 : 0;
		if ( i < pData->iSeriesCount ) goto legend;
	}
	return 0;
legend:
	pNext->iPart = XUI_CHART_HIT_LEGEND;
	pNext->iSeries = i;
	pNext->iItem = -1;
	return 1;
}

static int __xuiChartCancelPointer(xui_widget pWidget, xui_chart_data_t* pData)
{
	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData->bPointerDown = 0;
	pData->bBrushing = 0;
	pData->bPanning = 0;
	return xuiInternalPointerOwnerCancel(xuiWidgetGetContext(pWidget), pWidget,
		&pData->tPointerOwner);
}

static int __xuiChartSyncFocus(xui_widget pWidget, xui_chart_data_t* pData, int bCancelPointer,
	const xui_chart_accessible_selection_t* pBefore)
{
	xui_context pContext = xuiWidgetGetContext(pWidget);
	xui_chart_hit_t tNone = {0};
	xui_chart_hit_t tFirst;
	/* Presentation settings choose automatic keyboard entry, never mouse capability. */
	int bAutoFocusable = (pData->bLegendVisible || pData->bTooltipVisible || pData->onContext != NULL) &&
		__xuiChartStepTarget(pData, &tNone, 1, &tFirst);
	int bChanged = pData->bAutoFocusable != bAutoFocusable;
	int iRet = XUI_OK;
	pData->iActiveKey = 0;
	pData->bKeyboardBrush = 0;
	if ( !__xuiChartTargetValid(pData, &pData->tHover) ) pData->tHover = tNone;
	if ( !__xuiChartTargetValid(pData, &pData->tSelected) ) {
		pData->tSelected = bAutoFocusable && xuiGetFocusWidget(pContext) == pWidget ? tFirst : tNone;
	}
	__xuiChartTrackAccessibleSelection(pWidget, pData, pBefore);
	xuiInternalOperationEnter(pContext);
	if ( bChanged ) iRet = xuiWidgetSetTabStop(pWidget, bAutoFocusable);
	if ( iRet == XUI_OK && bCancelPointer ) iRet = __xuiChartCancelPointer(pWidget, pData);
	if ( iRet == XUI_OK && bChanged && xuiInternalWidgetIsValid(pWidget) ) {
		iRet = xuiWidgetSetFocusable(pWidget, bAutoFocusable);
	}
	if ( iRet == XUI_OK ) pData->bAutoFocusable = bAutoFocusable;
	xuiInternalOperationLeave(pContext);
	return iRet;
}

static int __xuiChartInvalidateAndSyncFocus(xui_widget pWidget, xui_chart_data_t* pData,
	uint32_t iChartDirty, uint32_t iWidgetDirty, int bCancelPointer,
	const xui_chart_accessible_selection_t* pBefore)
{
	int iRet;

	iRet = __xuiChartInvalidate(pWidget, pData, iChartDirty, iWidgetDirty);
	if ( iRet != XUI_OK ) return iRet;
	return __xuiChartSyncFocus(pWidget, pData, bCancelPointer, pBefore);
}

/* Rebuild target geometry from the same data for both mouse and keyboard selection. */
static void __xuiChartTargetRect(xui_widget pWidget, xui_chart_data_t* pData, xui_chart_hit_t* pHit)
{
	xui_chart_series_t* pSeries;
	double x, y;
	float px, py;
	int i = pHit->iSeries;
	int j = pHit->iItem;
	if ( !__xuiChartTargetValid(pData, pHit) ) {
		memset(pHit, 0, sizeof(*pHit));
		return;
	}
	pHit->iSize = sizeof(*pHit);
	if ( pHit->iPart == XUI_CHART_HIT_LEGEND ) {
		xui_rect_t tContent = __xuiChartContentRect(pWidget);
		pHit->tRect = (xui_rect_t){tContent.fX + tContent.fW - 108, tContent.fY + 36 + i * 20, 106, 18};
		pHit->fX = (float)pHit->tRect.fX + 53.0f;
		pHit->fY = (float)pHit->tRect.fY + 9.0f;
		return;
	}
	pSeries = &pData->arrSeries[i];
	if ( pSeries->iType == XUI_CHART_SERIES_BAR ) {
		(void)__xuiChartVisibleBarRect(pData, i, j, __xuiChartBarLayout(pData, i), pHit);
		return;
	}
	if ( pSeries->iType == XUI_CHART_SERIES_PIE ) {
		xui_chart_pie_ring_t tRing = __xuiChartPieRing(pData, i);
		double fAngle;
		float fOuter = tRing.fOuter;
		if ( pData->iPieMode == XUI_CHART_PIE_ROSE ) {
			fAngle = __xuiChartRoseAngle(pSeries, (double)j + 0.5);
			fOuter = __xuiChartRoseOuter(pSeries, j, tRing);
		} else {
			double fBefore = __xuiChartPieWeightBefore(pSeries, j);
			fAngle = XUI_CHART_PIE_START +
				(fBefore + (pSeries->pPoints[j].value / pSeries->fPieMax) * 0.5) / pSeries->fPieTotal * XUI_CHART_PI * 2.0;
		}
		xui_vec2_t tAnchor = __xuiChartPieAnchor(tRing, fOuter, fAngle);
		px = tAnchor.fX;
		py = tAnchor.fY;
	} else {
		x = __xuiChartSeriesPointX(pData, pSeries, j);
		y = pSeries->pPoints[j].y;
		px = __xuiChartMapX(pData, x);
		py = __xuiChartMapY(pData, y);
	}
	pHit->fX = px;
	pHit->fY = py;
	pHit->tRect = __xuiChartPointTargetRect(px, py);
}

/* Keep navigation coordinates intact; clip only the screen-facing target rectangle. */
static xui_rect_t __xuiChartVisibleTargetWorldRect(const xui_chart_data_t* pData,
	const xui_chart_hit_t* pHit, xui_rect_t tWorld, xui_rect_t tVisibleWorld)
{
	xui_rect_t tRect = pHit->tRect;
	if ( pHit->iPart == XUI_CHART_HIT_SERIES ) tRect = __xuiChartIntersectRect(tRect, pData->tPlotRect);
	if ( tRect.fW <= 0 || tRect.fH <= 0 ) return (xui_rect_t){0};
	tRect.fX += tWorld.fX;
	tRect.fY += tWorld.fY;
	return __xuiChartIntersectRect(tRect, tVisibleWorld);
}

static xui_rect_t __xuiChartTooltipRect(xui_widget pWidget, const xui_chart_data_t* pData,
	const xui_chart_hit_t* pHit)
{
	xui_rect_t tWorld = xuiWidgetGetWorldRect(pWidget);
	xui_rect_t tVisible = xuiInternalWidgetVisibleWorldRect(pWidget, tWorld);
	if ( tVisible.fW <= 0 || tVisible.fH <= 0 ) return (xui_rect_t){0};
	if ( pData->arrSeries[pHit->iSeries].iType != XUI_CHART_SERIES_PIE &&
	     __xuiChartVisibleTargetWorldRect(pData, pHit, tWorld, tVisible).fW <= 0 ) return (xui_rect_t){0};

	/* The tooltip may use the margins, but must fit inside the visible chart. */
	float fLeft = ceilf(tVisible.fX - tWorld.fX);
	float fRight = floorf(tVisible.fX + tVisible.fW - tWorld.fX);
	float fTop = ceilf(tVisible.fY - tWorld.fY);
	float fBottom = floorf(tVisible.fY + tVisible.fH - tWorld.fY);
	if ( fRight <= fLeft || fBottom <= fTop ) return (xui_rect_t){0};
	float fX = fmaxf(fLeft, fminf(pHit->fX, fRight));
	float fY = fmaxf(fTop, fminf(pHit->fY, fBottom));
	xui_rect_t tTip = {fX + 10.0f, fY - 28.0f, fminf(118.0f, fRight - fLeft), fminf(24.0f, fBottom - fTop)};
	if ( tTip.fX + tTip.fW > fRight ) tTip.fX = fX - 10.0f - tTip.fW;
	if ( tTip.fY < fTop ) tTip.fY = fY + 4.0f;
	tTip.fX = fmaxf(fLeft, fminf(tTip.fX, fRight - tTip.fW));
	tTip.fY = fmaxf(fTop, fminf(tTip.fY, fBottom - tTip.fH));
	return xuiInternalSnapRect(tTip);
}

static int __xuiChartReadTooltip(xui_widget pWidget, xui_chart_data_t* pData, int iSeries, int iItem,
	char* sText, int iCapacity)
{
	xui_chart_tooltip_owned_proc onTooltip = pData->onTooltipOwned;
	void* pUser = pData->pTooltipUser;
	if ( onTooltip == NULL ) {
		if ( pData->onTooltip != NULL &&
			pData->onTooltip(pWidget, iSeries, iItem, sText, iCapacity, pUser) != XUI_OK ) sText[0] = 0;
		return XUI_OK;
	}
	uint64_t iVersion = pData->iVersion;
	xui_callback_snapshot_t tSnapshot = {0};
	int iRet = xuiInternalCallbackSnapshotBeginReturned(pWidget, &pData->onTooltipOwned, &pUser, &tSnapshot);
	if ( iRet != XUI_OK ) return iRet;
	xstrview tText = {0};
	if ( pData->iVersion == iVersion ) tText = onTooltip(pWidget, iSeries, iItem, pUser);
	if ( xrtGetError() != NULL ) iRet = XUI_ERROR_CALLBACK_FAILED;
	else if ( tText.Data == NULL && tText.Size != 0 ) iRet = XUI_ERROR_INVALID_ARGUMENT;
	iRet = xuiInternalCallbackSnapshotEnd(&tSnapshot, iRet);
	if ( iRet == XUI_OK && tText.Size != 0 ) {
		size_t iCopy = tText.Size < (size_t)iCapacity ? tText.Size : (size_t)iCapacity - 1;
		memcpy(sText, tText.Data, iCopy);
		sText[iCopy] = 0;
	}
	xrtFree((void*)tText.Data);
	return iRet;
}

static int __xuiChartDrawSelection(xui_widget pWidget, xui_draw_context pDraw,
	xui_chart_data_t* pData, int bDrawOverlay, int bDrawTooltip)
{
	uint32_t iBrushColor = XUI_COLOR_RGBA(42, 124, 221, 38);
	uint32_t iBrushBorderColor = XUI_COLOR_RGBA(42, 124, 221, 180);
	uint32_t iSelectionColor = XUI_COLOR_RGBA(30, 40, 52, 220);
	xui_chart_hit_t* pHit;
	xui_rect_t tBrush;
	int iRet;

	(void)__xuiChartStyleColor(pWidget, "chart.brush.color", &iBrushColor);
	(void)__xuiChartStyleColor(pWidget, "chart.brush.border_color", &iBrushBorderColor);
	(void)__xuiChartStyleColor(pWidget, "chart.selection.color", &iSelectionColor);
	if ( bDrawOverlay && pData->bBrushRange && !__xuiChartHasVisiblePie(pData) ) {
		tBrush = __xuiChartRangeToRect(pData, pData->fBrushMinX, pData->fBrushMaxX, pData->fBrushMinY, pData->fBrushMaxY);
		if ( (tBrush.fW > 0.0f) && (tBrush.fH > 0.0f) ) {
			iRet = xuiInternalDrawRectFill(pDraw, tBrush, iBrushColor);
			if ( iRet != XUI_OK ) return iRet;
			iRet = xuiInternalDrawRectStroke(pDraw, tBrush, 1.0f, iBrushBorderColor);
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	pHit = (pData->tSelected.iPart != XUI_CHART_HIT_NONE) ? &pData->tSelected : &pData->tHover;
	if ( pHit->iPart != XUI_CHART_HIT_SERIES ) {
		return XUI_OK;
	}
	if ( pHit->tRect.fW <= 0.0f || pHit->tRect.fH <= 0.0f ||
	     !__xuiChartDrawablePoint(pHit->fX, pHit->fY) ) {
		return XUI_OK;
	}
	if ( bDrawOverlay ) {
		iRet = xuiInternalDrawCircleStroke(pDraw, pHit->fX, pHit->fY, 7.0f, 2.0f, iSelectionColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( bDrawTooltip && pData->bTooltipVisible && (pData->pFont != NULL) &&
	     (pHit->iSeries >= 0) && (pHit->iSeries < pData->iSeriesCount) &&
	     (pHit->iItem >= 0) && (pHit->iItem < pData->arrSeries[pHit->iSeries].iCount) ) {
		char sText[128];
		char sDefault[128];
		xui_chart_data_t* pLive = __xuiChartGetData(pWidget);
		if ( pLive == NULL || pLive->iVersion != pData->iVersion ) return XUI_OK;
		xui_font pFont = pData->pFont;
		uint32_t iTooltipColor = pData->iTooltipColor;
		uint32_t iTooltipTextColor = pData->iTooltipTextColor;
		int iSeries = pHit->iSeries;
		int iItem = pHit->iItem;
		xui_chart_point_t* pPoint = &pData->arrSeries[iSeries].pPoints[iItem];
		xui_rect_t tTip = __xuiChartTooltipRect(pWidget, pData, pHit);
		if ( tTip.fW <= 0 || tTip.fH <= 0 ) return XUI_OK;
		snprintf(sDefault, sizeof(sDefault), "%s %.2f",
			(pPoint->label != NULL) ? pPoint->label : pData->arrSeries[iSeries].sName,
			pPoint->value != 0.0 ? pPoint->value : pPoint->y);
		sText[0] = 0;
		iRet = __xuiChartReadTooltip(pWidget, pLive, iSeries, iItem, sText, (int)sizeof(sText));
		if ( iRet != XUI_OK ) return iRet;
		if ( !xuiInternalWidgetIsValid(pWidget) || pWidget->pContext->bCloseRequested ||
			pLive->iVersion != pData->iVersion ) return XUI_OK;
		sText[sizeof(sText) - 1u] = 0;
		if ( sText[0] == 0 ) {
			memcpy(sText, sDefault, strlen(sDefault) + 1u);
		}
		xuiInternalUtf8TrimIncomplete(sText);
		iRet = xuiInternalDrawRectFill(pDraw, tTip, iTooltipColor);
		if ( iRet != XUI_OK ) return iRet;
		iRet = __xuiChartDrawText(pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=sText, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tTip, iTooltipTextColor, XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiChartCacheRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_chart_data_t* pOwnerData;
	xui_chart_data_t* pData;
	xui_chart_data_t tRenderData;
	xui_rect_t tContent;
	xui_rect_t tOldClip;
	uint64_t iRenderVersion;
	int i;
	int iRet;
	int bHasPie;
	int bHadOldClip;
	int bClipActive;

	(void)iStateId;
	(void)pUser;
	pOwnerData = __xuiChartGetData(pWidget);
	if ( (pOwnerData == NULL) || (pDraw == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	for ( i = 0; i < pOwnerData->iSeriesCount; i++ ) {
		xui_chart_series_t* pSeries = &pOwnerData->arrSeries[i];
		if ( pSeries->bVisible &&
		     (pSeries->iType == XUI_CHART_SERIES_LINE || pSeries->iType == XUI_CHART_SERIES_SCATTER) ) {
			iRet = __xuiChartEnsureSeriesLod(pOwnerData, pSeries);
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	__xuiChartComputeRanges(pOwnerData);
	iRenderVersion = pOwnerData->iVersion;
	tRenderData = *pOwnerData;
	pData = &tRenderData;
	__xuiChartApplyStyleColors(pWidget, pData);
	tContent = __xuiChartContentRect(pWidget);
	pData->tPlotRect = __xuiChartComputePlotRect(pWidget, pData);
	__xuiChartTargetRect(pWidget, pData, &pData->tSelected);
	__xuiChartTargetRect(pWidget, pData, &pData->tHover);
	pData->iLastLodStride = 1;
	memset(&tOldClip, 0, sizeof(tOldClip));
	bHadOldClip = 0;
	bClipActive = 0;
	iRet = xuiInternalDrawRectFill(pDraw, tContent, pData->iBackgroundColor);
	if ( iRet != XUI_OK ) goto cleanup;
	iRet = __xuiChartDrawText(pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pData->pFont, .sText=pData->sTitle, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, (xui_rect_t){tContent.fX + 8.0f, tContent.fY + 4.0f, tContent.fW - 16.0f, 24.0f}, pData->iTextColor, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
	if ( iRet != XUI_OK ) goto cleanup;
	bHasPie = 0;
	for ( i = 0; i < pData->iSeriesCount; i++ ) {
		if ( pData->arrSeries[i].bVisible && (pData->arrSeries[i].iType == XUI_CHART_SERIES_PIE) ) {
			bHasPie = 1;
			break;
		}
	}
	if ( !bHasPie ) {
		iRet = __xuiChartDrawAxes(pDraw, pData);
		if ( iRet != XUI_OK ) goto cleanup;
	} else {
		iRet = xuiInternalDrawRectFill(pDraw, pData->tPlotRect, pData->iPlotColor);
		if ( iRet != XUI_OK ) goto cleanup;
	}
	iRet = __xuiChartPlotClipBegin(pDraw, pData->tPlotRect, &tOldClip, &bHadOldClip, &bClipActive);
	if ( iRet != XUI_OK ) goto cleanup;
	for ( i = 0; i < pData->iSeriesCount; i++ ) {
		xui_chart_series_t* pSeries = &pData->arrSeries[i];
		if ( !pSeries->bVisible ) {
			continue;
		}
		if ( pSeries->iType == XUI_CHART_SERIES_LINE ) {
			iRet = __xuiChartDrawLineSeries(pDraw, pData, pSeries);
		} else if ( pSeries->iType == XUI_CHART_SERIES_BAR ) {
			iRet = __xuiChartDrawBarSeries(pDraw, pData, i);
		} else if ( pSeries->iType == XUI_CHART_SERIES_SCATTER ) {
			iRet = __xuiChartDrawScatterSeries(pDraw, pData, pSeries);
		} else {
			iRet = __xuiChartDrawPieSeries(pDraw, pData, i);
		}
		if ( iRet != XUI_OK ) goto cleanup;
	}
	iRet = __xuiChartDrawSelection(pWidget, pDraw, pData, 1, 0);
	if ( iRet != XUI_OK ) goto cleanup;
	iRet = __xuiChartPlotClipEnd(pDraw, tOldClip, bHadOldClip, bClipActive);
	bClipActive = 0;
	if ( iRet != XUI_OK ) goto cleanup;
	iRet = __xuiChartDrawLegend(pWidget, pDraw, pData, tContent);
	if ( iRet != XUI_OK ) goto cleanup;
	if ( xuiWidgetGetEffectiveEnabled(pWidget) &&
		xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget ) {
		xui_rect_t tFocus = {tContent.fX + 1, tContent.fY + 1, tContent.fW - 2, tContent.fH - 2};
		iRet = xuiInternalDrawRectStroke(pDraw, tFocus, 1.0f, pData->iAxisColor);
		if ( iRet != XUI_OK ) goto cleanup;
		if ( pData->tSelected.iPart == XUI_CHART_HIT_LEGEND ) {
			iRet = xuiInternalDrawRectStroke(pDraw, pData->tSelected.tRect, 1.0f, pData->iTextColor);
			if ( iRet != XUI_OK ) goto cleanup;
		}
	}
	iRet = __xuiChartDrawSelection(pWidget, pDraw, pData, 0, 1);
	if ( iRet == XUI_OK && xuiInternalWidgetIsValid(pWidget) ) {
		pOwnerData = __xuiChartGetData(pWidget);
		if ( pOwnerData != NULL && pOwnerData->iVersion == iRenderVersion ) {
			pOwnerData->tPlotRect = pData->tPlotRect;
			pOwnerData->tSelected = pData->tSelected;
			pOwnerData->tHover = pData->tHover;
			pOwnerData->iLastLodStride = pData->iLastLodStride;
			pOwnerData->iDirtyFlags = 0;
		}
	}
cleanup:
	if ( bClipActive ) {
		int iClipRet = __xuiChartPlotClipEnd(pDraw, tOldClip, bHadOldClip, bClipActive);
		if ( iRet == XUI_OK ) iRet = iClipRet;
	}
	return iRet;
}

static int __xuiChartContentMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	(void)pWidget;
	(void)pUser;
	if ( pSize == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSize->fX = 320.0f;
	pSize->fY = 220.0f;
	if ( (tConstraint.fX >= 0.0f) && (tConstraint.fX < XUI_LAYOUT_UNBOUNDED) &&
	     (pSize->fX > tConstraint.fX) ) pSize->fX = tConstraint.fX;
	if ( (tConstraint.fY >= 0.0f) && (tConstraint.fY < XUI_LAYOUT_UNBOUNDED) &&
	     (pSize->fY > tConstraint.fY) ) pSize->fY = tConstraint.fY;
	return XUI_OK;
}

static int __xuiChartHitLegend(xui_chart_data_t* pData, xui_rect_t tContent, float fX, float fY, xui_chart_hit_t* pHit)
{
	int i;
	float fLeft;
	float fTop;

	if ( !pData->bLegendVisible ) {
		return 0;
	}
	fLeft = tContent.fX + tContent.fW - 108.0f;
	fTop = tContent.fY + 36.0f;
	for ( i = 0; i < pData->iSeriesCount; i++ ) {
		xui_rect_t tRect = {fLeft, fTop + (float)i * 20.0f, 106.0f, 18.0f};
		if ( (fX >= tRect.fX) && (fX < tRect.fX + tRect.fW) &&
		     (fY >= tRect.fY) && (fY < tRect.fY + tRect.fH) ) {
			if ( pHit != NULL ) {
				pHit->iPart = XUI_CHART_HIT_LEGEND;
				pHit->iSeries = i;
				pHit->iItem = -1;
				pHit->tRect = tRect;
				pHit->fX = fX;
				pHit->fY = fY;
			}
			return 1;
		}
	}
	return 0;
}

/* Inside the range MapX uses a fixed normalization scale. Clamping only for
 * the search makes projected X monotone even for extreme out-of-range data.
 * Such a projection can only move toward the pointer's plot, so an excluded
 * sample cannot win. Candidates are still evaluated at their true projection. */
static int __xuiChartHitSampleBound(const xui_chart_data_t* pData, const xui_chart_series_t* pSeries,
	int iLo, int iHi, float fX, int bUpper)
{
	while ( iLo < iHi ) {
		int iMid = iLo + (iHi - iLo) / 2;
		double x = __xuiChartSeriesPointX(pData, pSeries, __xuiChartSeriesSampleIndex(pSeries, iMid));
		float px = __xuiChartMapX(pData, x < pData->fMinX ? pData->fMinX :
			x > pData->fMaxX ? pData->fMaxX : x);
		double dx = (double)px - (double)fX;
		if ( bUpper ? dx < XUI_CHART_HIT_RADIUS : dx <= -XUI_CHART_HIT_RADIUS ) iLo = iMid + 1;
		else iHi = iMid;
	}
	return iLo;
}

static int __xuiChartHitSeries(xui_chart_data_t* pData, xui_rect_t tPointClip, float fX, float fY, xui_chart_hit_t* pHit)
{
	double fBest;
	int iBestSeries;
	int iBestItem;
	int i;
	int j;
	int iSample;
	int iSampleCount;
	const int bSkipLeft = (double)fX - __xuiChartMapX(pData, pData->fMinX) >= XUI_CHART_HIT_RADIUS;
	const int bSkipRight = (double)__xuiChartMapX(pData, pData->fMaxX) - fX >= XUI_CHART_HIT_RADIUS;
	xui_rect_t tBestBar = {0};

	fBest = XUI_CHART_HIT_RADIUS * XUI_CHART_HIT_RADIUS;
	iBestSeries = -1;
	iBestItem = -1;
	for ( i = 0; i < pData->iSeriesCount; i++ ) {
		xui_chart_series_t* pSeries = &pData->arrSeries[i];
		if ( !pSeries->bVisible ) {
			continue;
		}
		if ( pSeries->iType == XUI_CHART_SERIES_PIE ) {
			if ( pSeries->iPiePositiveCount == 0 ) continue;
			xui_chart_pie_ring_t tRing = __xuiChartPieRing(pData, i);
			double dx = (double)fX - (double)tRing.fCx;
			double dy = (double)fY - (double)tRing.fCy;
			double dist = sqrt(dx * dx + dy * dy);
			if ( dist > (double)tRing.fOuter || dist < (double)tRing.fInner ) continue;
			double fPointAngle = atan2(dy, dx);
			if ( fPointAngle < XUI_CHART_PIE_START ) fPointAngle += XUI_CHART_PI * 2.0;
			int bRose = pData->iPieMode == XUI_CHART_PIE_ROSE;
			int iBlock = __xuiChartPieHitBlock(pSeries, bRose, fPointAngle);
			double fAngle = !bRose && iBlock > 0 ? pSeries->pPieCheckpoints[iBlock - 1].fAngle : XUI_CHART_PIE_START;
			for ( int k = iBlock * XUI_CHART_PIE_BLOCK_SIZE; k < pSeries->iPiePositiveCount; ++k ) {
				j = __xuiChartPieItemAt(pSeries, k);
				float fSliceOuterRadius;
				double fNext = __xuiChartPieSlice(pSeries, j, bRose, tRing, &fAngle, &fSliceOuterRadius);
				if ( fPointAngle < fAngle ) break;
				if ( fPointAngle <= fNext && dist <= (double)fSliceOuterRadius ) {
					if ( pHit != NULL ) {
						xui_vec2_t tAnchor = __xuiChartPieAnchor(tRing, fSliceOuterRadius, (fAngle + fNext) * 0.5);
						pHit->iPart = XUI_CHART_HIT_SERIES;
						pHit->iSeries = i;
						pHit->iItem = j;
						pHit->fX = tAnchor.fX;
						pHit->fY = tAnchor.fY;
						pHit->tRect = (xui_rect_t){pHit->fX - 5.0f, pHit->fY - 5.0f, 10.0f, 10.0f};
					}
					return 1;
				}
				fAngle = fNext;
			}
			continue;
		}
		if ( pSeries->iType == XUI_CHART_SERIES_BAR ) {
			xui_chart_bar_layout_t tLayout = __xuiChartBarLayout(pData, i);
			for ( j = 0; j < pSeries->iCount; j++ ) {
				xui_rect_t tBar = __xuiChartVisibleBarRect(pData, i, j, tLayout, NULL);
				if ( __xuiChartPointInRect(tBar, fX, fY) ) {
					fBest = 0.0;
					iBestSeries = i;
					iBestItem = j;
					tBestBar = tBar;
				}
			}
			continue;
		}
		if ( tPointClip.fW <= 0 || tPointClip.fH <= 0 ) continue;
		iSampleCount = pSeries->iCount;
		if ( (pSeries->iType == XUI_CHART_SERIES_LINE || pSeries->iType == XUI_CHART_SERIES_SCATTER) &&
		     __xuiChartEnsureSeriesLod(pData, pSeries) == XUI_OK ) {
			iSampleCount = __xuiChartSeriesSampleCount(pSeries);
		}
		int iSampleStart = 0;
		if ( iSampleCount >= XUI_CHART_HIT_SEARCH_MIN_SAMPLES &&
		     (pSeries->bXOrdered || pData->iXAxisType == XUI_CHART_AXIS_CATEGORY) ) {
			/* Both LOD modes keep source order; scan survivors in that same order. */
			iSampleStart = __xuiChartHitSampleBound(pData, pSeries, 0, iSampleCount, fX, 0);
			iSampleCount = __xuiChartHitSampleBound(pData, pSeries, iSampleStart, iSampleCount, fX, 1);
		}
		for ( iSample = iSampleStart; iSample < iSampleCount; iSample++ ) {
			j = __xuiChartSeriesSampleIndex(pSeries, iSample);
			double x = __xuiChartSeriesPointX(pData, pSeries, j);
			if ( (bSkipLeft && x <= pData->fMinX) || (bSkipRight && x >= pData->fMaxX) ) continue;
			float px = __xuiChartMapX(pData, x);
			double dx = (double)fX - (double)px;
			double dx2 = dx * dx;
			if ( dx2 >= fBest ) continue;
			float py = __xuiChartMapY(pData, pSeries->pPoints[j].y);
			double dy = (double)fY - (double)py;
			double d2 = dx2 + dy * dy;
			if ( d2 < fBest ) {
				/* Keep the tolerance for partial targets, but never prefer a fully clipped point. */
				if ( !__xuiChartPointInRect(tPointClip, px, py) &&
				     __xuiChartIntersectRect(tPointClip, __xuiChartPointTargetRect(px, py)).fW <= 0 ) continue;
				fBest = d2;
				iBestSeries = i;
				iBestItem = j;
			}
		}
	}
	if ( iBestSeries >= 0 ) {
		if ( pHit != NULL ) {
			xui_chart_series_t* pSeries = &pData->arrSeries[iBestSeries];
			pHit->iPart = XUI_CHART_HIT_SERIES;
			pHit->iSeries = iBestSeries;
			pHit->iItem = iBestItem;
			if ( pSeries->iType == XUI_CHART_SERIES_BAR ) {
				__xuiChartSetRectTarget(pHit, tBestBar);
			} else {
				pHit->fX = __xuiChartMapX(pData, __xuiChartSeriesPointX(pData, pSeries, iBestItem));
				pHit->fY = __xuiChartMapY(pData, pSeries->pPoints[iBestItem].y);
				pHit->tRect = __xuiChartPointTargetRect(pHit->fX, pHit->fY);
			}
		}
		return 1;
	}
	return 0;
}

static int __xuiChartActivate(xui_widget pWidget, xui_chart_data_t* pData, xui_chart_hit_t tHit)
{
	__xuiChartTargetRect(pWidget, pData, &tHit);
	int bChanged = __xuiChartSelectTarget(pWidget, pData, tHit);
	if ( tHit.iPart == XUI_CHART_HIT_LEGEND ) {
		return xuiChartSetSeriesVisible(pWidget, tHit.iSeries, !pData->arrSeries[tHit.iSeries].bVisible);
	}
	if ( !bChanged ) return XUI_OK;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_OVERLAY,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiChartEnsureTargetVisible(xui_chart_data_t* pData, const xui_chart_hit_t* pHit)
{
	double x, y;
	double fMinX, fMaxX, fMinY, fMaxY;
	if ( !pData->bViewRange || pHit->iPart != XUI_CHART_HIT_SERIES || __xuiChartHasVisiblePie(pData) ) return 0;
	const xui_chart_series_t* pSeries = &pData->arrSeries[pHit->iSeries];
	if ( pSeries->iType == XUI_CHART_SERIES_BAR ) {
		x = __xuiChartUnmapX(pData, pHit->fX);
		y = __xuiChartUnmapY(pData, pHit->fY);
	} else {
		x = __xuiChartSeriesPointX(pData, pSeries, pHit->iItem);
		y = pSeries->pPoints[pHit->iItem].y;
	}
	__xuiChartClampPanAxis(pData->fDataMinX, pData->fDataMaxX, pData->fMinX, pData->fMaxX,
		fmax(pData->fMinX, fmin(pData->fMaxX, x)), x, 1.0, &fMinX, &fMaxX);
	__xuiChartClampPanAxis(pData->fDataMinY, pData->fDataMaxY, pData->fMinY, pData->fMaxY,
		fmax(pData->fMinY, fmin(pData->fMaxY, y)), y, 1.0, &fMinY, &fMaxY);
	if ( pData->fMinX == fMinX && pData->fMaxX == fMaxX &&
	     pData->fMinY == fMinY && pData->fMaxY == fMaxY ) return 0;
	return __xuiChartSetViewRangeData(pData, fMinX, fMaxX, fMinY, fMaxY) == XUI_OK;
}

static int __xuiChartKey(xui_widget pWidget, xui_chart_data_t* pData, const xui_event_t* pEvent)
{
	xui_context pContext = xuiWidgetGetContext(pWidget);
	xui_chart_hit_t tCurrent, tNext, tNone = {0};
	int iKey = pEvent->iKey;
	int bArrow = iKey == XUI_KEY_LEFT || iKey == XUI_KEY_RIGHT || iKey == XUI_KEY_UP || iKey == XUI_KEY_DOWN;
	int iStep = (iKey == XUI_KEY_LEFT || iKey == XUI_KEY_UP || iKey == XUI_KEY_END) ? -1 : 1;
	int iRet;
	uint32_t iDirty = XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY;
	if ( xuiGetFocusWidget(pContext) != pWidget || !xuiWidgetGetEffectiveFocusable(pWidget) ) return XUI_OK;
	if ( pEvent->iType == XUI_EVENT_KEY_UP ) {
		if ( iKey != XUI_KEY_ENTER && iKey != XUI_KEY_SPACE ) return XUI_OK;
		if ( pData->iActiveKey == iKey ) {
			pData->iActiveKey = 0;
			iRet = __xuiChartActivate(pWidget, pData, pData->tSelected);
			if ( iRet != XUI_OK ) return iRet;
		}
		return XUI_EVENT_DISPATCH_STOP;
	}
	if ( iKey == XUI_KEY_ESCAPE ) {
		int bOverlay = pData->bBrushRange || pData->tHover.iPart != XUI_CHART_HIT_NONE;
		pData->iActiveKey = 0;
		pData->bKeyboardBrush = 0;
		pData->bBrushRange = 0;
		bOverlay |= __xuiChartSelectTarget(pWidget, pData, tNone);
		pData->tHover = tNone;
		iRet = __xuiChartCancelPointer(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		if ( !bOverlay ) return XUI_EVENT_DISPATCH_STOP;
		iDirty = XUI_CHART_DIRTY_OVERLAY;
		goto changed;
	}
	if ( (pEvent->iModifiers & ~(XUI_MOD_CTRL | XUI_MOD_SHIFT)) != 0 ) return XUI_OK;
	if ( pData->bPointerDown && (bArrow || iKey == XUI_KEY_HOME || iKey == XUI_KEY_END ||
		iKey == XUI_KEY_ENTER || iKey == XUI_KEY_SPACE || iKey == XUI_KEY_PAGE_UP || iKey == XUI_KEY_PAGE_DOWN) ) return XUI_EVENT_DISPATCH_STOP;
	__xuiChartComputeRanges(pData);
	pData->tPlotRect = __xuiChartComputePlotRect(pWidget, pData);
	__xuiChartTargetRect(pWidget, pData, &pData->tSelected);
	if ( (pEvent->iModifiers & XUI_MOD_CTRL) != 0 ) {
		double fMinX, fMaxX, fMinY, fMaxY;
		double dx = 0.0, dy = 0.0;
		if ( __xuiChartHasVisiblePie(pData) || (pEvent->iModifiers & XUI_MOD_SHIFT) != 0 ) return XUI_OK;
		if ( iKey == XUI_KEY_HOME ) {
			if ( pData->bViewRange ) pData->tHover = tNone;
			pData->bViewRange = 0;
			goto changed;
		}
		if ( !bArrow ) return XUI_OK;
		pData->iActiveKey = 0;
		if ( !pData->bViewRange ) return XUI_EVENT_DISPATCH_STOP;
		if ( iKey == XUI_KEY_LEFT || iKey == XUI_KEY_RIGHT ) dx = iKey == XUI_KEY_LEFT ? -0.1 : 0.1;
		else dy = iKey == XUI_KEY_DOWN ? -0.1 : 0.1;
		__xuiChartPanAxisBySpan(pData->fDataMinX, pData->fDataMaxX, pData->fMinX, pData->fMaxX, dx, &fMinX, &fMaxX);
		__xuiChartPanAxisBySpan(pData->fDataMinY, pData->fDataMaxY, pData->fMinY, pData->fMaxY, dy, &fMinY, &fMaxY);
		if ( fMinX == pData->fMinX && fMaxX == pData->fMaxX &&
		     fMinY == pData->fMinY && fMaxY == pData->fMaxY ) return XUI_EVENT_DISPATCH_STOP;
		iRet = __xuiChartSetViewRangeData(pData, fMinX, fMaxX, fMinY, fMaxY);
		if ( iRet != XUI_OK ) return iRet;
		goto changed;
	}
	if ( iKey == XUI_KEY_PAGE_UP || iKey == XUI_KEY_PAGE_DOWN ) {
		double fFactor = iKey == XUI_KEY_PAGE_UP ? 0.8 : 1.25;
		double x = __xuiChartLerp(pData->fMinX, pData->fMaxX, 0.5);
		double y = __xuiChartLerp(pData->fMinY, pData->fMaxY, 0.5);
		if ( __xuiChartHasVisiblePie(pData) || pEvent->iModifiers != 0 ) return XUI_OK;
		if ( !__xuiChartZoomRange(pData, x, y, fFactor) ) return XUI_EVENT_DISPATCH_STOP;
		goto changed;
	}
	if ( iKey == XUI_KEY_ENTER || iKey == XUI_KEY_SPACE ) {
		if ( pEvent->iModifiers != 0 ) return XUI_OK;
		if ( pData->iActiveKey == 0 && !pData->bPointerDown ) {
			if ( !__xuiChartTargetValid(pData, &pData->tSelected) && __xuiChartStepTarget(pData, &tNone, 1, &tNext) ) {
				(void)__xuiChartSelectTarget(pWidget, pData, tNext);
				iRet = __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_OVERLAY,
					XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
				if ( iRet != XUI_OK ) return iRet;
			}
			pData->iActiveKey = iKey;
		}
		return XUI_EVENT_DISPATCH_STOP;
	}
	if ( !bArrow && iKey != XUI_KEY_HOME && iKey != XUI_KEY_END ) return XUI_OK;
	tCurrent = pData->tSelected;
	iDirty = 0;
	if ( __xuiChartStepTarget(pData, (iKey == XUI_KEY_HOME || iKey == XUI_KEY_END) ? &tNone : &tCurrent, iStep, &tNext) ) {
		__xuiChartTargetRect(pWidget, pData, &tNext);
		if ( __xuiChartSelectTarget(pWidget, pData, tNext) ) iDirty = XUI_CHART_DIRTY_OVERLAY;
		if ( iDirty && (pEvent->iModifiers & XUI_MOD_SHIFT) != 0 && !__xuiChartHasVisiblePie(pData) &&
			tCurrent.iPart == XUI_CHART_HIT_SERIES && tNext.iPart == XUI_CHART_HIT_SERIES ) {
			double x = __xuiChartUnmapX(pData, pData->tSelected.fX);
			double y = __xuiChartUnmapY(pData, pData->tSelected.fY);
			double fPadX = pData->tPlotRect.fW > 0 ?
				__xuiChartRangeSpan(pData->fMinX, pData->fMaxX) / (double)pData->tPlotRect.fW : 0.0;
			double fPadY = pData->tPlotRect.fH > 0 ?
				__xuiChartRangeSpan(pData->fMinY, pData->fMaxY) / (double)pData->tPlotRect.fH : 0.0;
			if ( !pData->bKeyboardBrush ) {
				pData->fKeyboardBrushX = __xuiChartUnmapX(pData, tCurrent.fX);
				pData->fKeyboardBrushY = __xuiChartUnmapY(pData, tCurrent.fY);
				pData->bKeyboardBrush = 1;
			}
			iRet = __xuiChartSetBrushRangeData(pData, fmin(x, pData->fKeyboardBrushX) - fPadX,
				fmax(x, pData->fKeyboardBrushX) + fPadX, fmin(y, pData->fKeyboardBrushY) - fPadY,
				fmax(y, pData->fKeyboardBrushY) + fPadY);
			if ( iRet != XUI_OK ) return iRet;
		} else if ( iDirty || (pEvent->iModifiers & XUI_MOD_SHIFT) == 0 ) {
			pData->bKeyboardBrush = 0;
		}
		if ( __xuiChartEnsureTargetVisible(pData, &tNext) ) iDirty |= XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY;
	}
changed:
	pData->iActiveKey = 0;
	if ( !iDirty ) return XUI_EVENT_DISPATCH_STOP;
	iRet = __xuiChartInvalidate(pWidget, pData, iDirty,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	return XUI_EVENT_DISPATCH_STOP;
}

static int __xuiChartUpdatePan(xui_widget pWidget, xui_chart_data_t* pData, float fX, float fY)
{
	double fMinX, fMaxX, fMinY, fMaxY;
	int iRet;
	if ( pData->tPlotRect.fW <= 0.0f || pData->tPlotRect.fH <= 0.0f ) return XUI_OK;
	__xuiChartPanAxisBySpan(pData->fDataMinX, pData->fDataMaxX, pData->fPanMinX, pData->fPanMaxX,
		((double)pData->fPanStartX - fX) / pData->tPlotRect.fW, &fMinX, &fMaxX);
	__xuiChartPanAxisBySpan(pData->fDataMinY, pData->fDataMaxY, pData->fPanMinY, pData->fPanMaxY,
		((double)fY - pData->fPanStartY) / pData->tPlotRect.fH, &fMinY, &fMaxY);
	if ( pData->fViewMinX == fMinX && pData->fViewMaxX == fMaxX &&
	     pData->fViewMinY == fMinY && pData->fViewMaxY == fMaxY ) return XUI_OK;
	iRet = __xuiChartSetViewRangeData(pData, fMinX, fMaxX, fMinY, fMaxY);
	if ( iRet != XUI_OK ) return iRet;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiChartUpdateBrush(xui_widget pWidget, xui_chart_data_t* pData, float fX, float fY)
{
	xui_rect_t tPlot = pData->tPlotRect;
	double fX0, fX1, fY0, fY1;
	float fDx, fDy;
	if ( tPlot.fW <= 0.0f || tPlot.fH <= 0.0f ) return XUI_OK;
	fX = fmaxf(tPlot.fX, fminf(fX, tPlot.fX + tPlot.fW));
	fY = fmaxf(tPlot.fY, fminf(fY, tPlot.fY + tPlot.fH));
	fDx = fX - pData->fBrushStartX;
	fDy = fY - pData->fBrushStartY;
	if ( fDx == 0.0f || fDy == 0.0f || fDx * fDx + fDy * fDy < 16.0f ) return XUI_OK;
	fX0 = __xuiChartUnmapX(pData, pData->fBrushStartX);
	fY0 = __xuiChartUnmapY(pData, pData->fBrushStartY);
	fX1 = __xuiChartUnmapX(pData, fX);
	fY1 = __xuiChartUnmapY(pData, fY);
	if ( fX0 == fX1 || fY0 == fY1 ) return XUI_OK;
	return xuiChartSetBrushRange(pWidget, fX0, fX1, fY0, fY1);
}

static int __xuiChartUpdateHover(xui_widget pWidget, xui_chart_data_t* pData, xui_chart_hit_t tHit)
{
	if ( __xuiChartSameTarget(&pData->tHover, &tHit) ) return XUI_OK;
	pData->tHover = tHit;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_OVERLAY,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiChartEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_chart_data_t* pData;
	xui_chart_hit_t tHit;
	xui_event_t tLocal;
	xui_context pContext;
	int iRet;

	(void)pUser;
	pData = __xuiChartGetData(pWidget);
	if ( (pData == NULL) || (pEvent == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pContext = xuiWidgetGetContext(pWidget);
	memset(&tHit, 0, sizeof(tHit));
	tHit.iSize = sizeof(tHit);
	if ( pEvent->iType == XUI_EVENT_BLUR || pEvent->iType == XUI_EVENT_ENABLED_CHANGED ||
		pEvent->iType == XUI_EVENT_VISIBLE_CHANGED || !xuiWidgetGetEffectiveEnabled(pWidget) ||
		!xuiWidgetGetEffectiveVisible(pWidget) ) {
		pData->iActiveKey = 0;
		pData->bKeyboardBrush = 0;
		iRet = __xuiChartCancelPointer(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	if ( pEvent->iType == XUI_EVENT_FOCUS ) {
		if ( !__xuiChartTargetValid(pData, &pData->tSelected) ) {
			xui_chart_hit_t tFirst;
			if ( __xuiChartStepTarget(pData, &tHit, 1, &tFirst) )
				(void)__xuiChartSelectTarget(pWidget, pData, tFirst);
		}
		return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	if ( pEvent->iType == XUI_EVENT_KEY_DOWN || pEvent->iType == XUI_EVENT_KEY_UP ) {
		return __xuiChartKey(pWidget, pData, pEvent);
	}
	if ( pEvent->iType == XUI_EVENT_CONTEXT_MENU ) {
		xui_rect_t tWorld = xuiWidgetGetWorldRect(pWidget);
		xui_rect_t tAnchor = tWorld;
		float fX;
		float fY;
		if ( pData->onContext == NULL ) return XUI_OK;
		__xuiChartComputeRanges(pData);
		pData->tPlotRect = __xuiChartComputePlotRect(pWidget, pData);
		__xuiChartTargetRect(pWidget, pData, &pData->tSelected);
		__xuiChartTargetRect(pWidget, pData, &pData->tHover);
		if ( pEvent->iKey == XUI_KEY_CONTEXT_MENU ) {
			tHit = (pData->tSelected.iPart != XUI_CHART_HIT_NONE) ? pData->tSelected : pData->tHover;
			tAnchor = xuiInternalWidgetVisibleWorldRect(pWidget, tWorld);
			if ( tAnchor.fW <= 0 || tAnchor.fH <= 0 ) return XUI_OK;
			if ( tHit.iPart != XUI_CHART_HIT_NONE ) {
				xui_rect_t tVisible = __xuiChartVisibleTargetWorldRect(pData, &tHit, tWorld, tAnchor);
				tHit.tRect = tVisible;
				if ( tVisible.fW > 0 && tVisible.fH > 0 ) {
					tAnchor = tVisible;
					tHit.tRect.fX -= tWorld.fX;
					tHit.tRect.fY -= tWorld.fY;
				}
			}
		} else {
			iRet = xuiChartHitTest(pWidget, pEvent->fX - tWorld.fX, pEvent->fY - tWorld.fY, &tHit);
			if ( iRet != XUI_OK ) return iRet;
			if ( tHit.iPart != XUI_CHART_HIT_NONE && __xuiChartSelectTarget(pWidget, pData, tHit) ) {
				iRet = __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_OVERLAY,
					XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
				if ( iRet != XUI_OK ) return iRet;
			}
		}
		xuiInternalContextMenuPoint(pEvent, tAnchor, &fX, &fY);
		xui_chart_context_proc onContext = pData->onContext;
		if ( onContext == NULL ) return XUI_OK;
		void* pContextUser = pData->pContextUser;
		if ( !xuiInternalCallbackSlotOwned(pWidget, &pData->onContext) )
			return onContext(pWidget, &tHit, fX, fY, pContextUser);
		uint64_t iVersion = pData->iVersion;
		xui_callback_snapshot_t tSnapshot = {0};
		iRet = xuiInternalCallbackSnapshotBeginReported(pWidget, &pData->onContext, &pContextUser, &tSnapshot);
		if ( iRet != XUI_OK ) return iRet;
		int iHandled = pData->iVersion == iVersion ? onContext(pWidget, &tHit, fX, fY, pContextUser) : XUI_OK;
		iRet = xuiInternalCallbackSnapshotEnd(&tSnapshot, iHandled < 0 ? iHandled : XUI_OK);
		return iRet != XUI_OK ? iRet : iHandled;
	}
	/* Pointer events carry world coordinates; chart hit/range helpers use local coordinates. */
	tLocal = *pEvent;
	{
		xui_rect_t tWorld = xuiWidgetGetWorldRect(pWidget);
		tLocal.fX -= tWorld.fX;
		tLocal.fY -= tWorld.fY;
	}
	pEvent = &tLocal;
	if ( pEvent->iType == XUI_EVENT_POINTER_CAPTURE_LOST ) {
		/* A loss queued by our release can arrive after the next press. */
		if ( pEvent->pTarget != pWidget ||
		     (pEvent->pRelated == NULL && xuiGetPointerCaptureEx(pContext,
		      pEvent->iPointerId, pEvent->iPointerType) == pWidget) ||
		     !xuiInternalPointerOwnerCaptureLost(&pData->tPointerOwner, pEvent) ) {
			return XUI_OK;
		}
		pData->bPanning = 0;
		pData->bBrushing = 0;
		pData->bPointerDown = 0;
		pData->iActiveKey = 0;
		return XUI_OK;
	}
	if ( pData->tPointerOwner.bActive &&
	     (pEvent->iType == XUI_EVENT_POINTER_DOWN ||
	      pEvent->iType == XUI_EVENT_POINTER_UP ||
	      pEvent->iType == XUI_EVENT_POINTER_MOVE ||
	      pEvent->iType == XUI_EVENT_POINTER_CLICK ||
	      pEvent->iType == XUI_EVENT_POINTER_LEAVE ||
	      pEvent->iType == XUI_EVENT_POINTER_WHEEL) &&
	     !xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ) {
		return XUI_OK;
	}
	/* Dispatch can lag behind a capture transfer or a lost button release. */
	if ( pData->tPointerOwner.bActive &&
	     (pEvent->iType == XUI_EVENT_POINTER_MOVE || pEvent->iType == XUI_EVENT_POINTER_UP) &&
	     (xuiGetPointerCaptureEx(pContext, pEvent->iPointerId, pEvent->iPointerType) != pWidget ||
	      xuiInternalPointerMissedMouseRelease(pEvent)) ) {
		iRet = __xuiChartCancelPointer(pWidget, pData);
		return iRet == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	}
	if ( pEvent->iType == XUI_EVENT_POINTER_LEAVE ) {
		return __xuiChartUpdateHover(pWidget, pData, tHit);
	}
	if ( pEvent->iType == XUI_EVENT_POINTER_WHEEL ) {
		double fAnchorX;
		double fAnchorY;
		double fFactor;
		if ( __xuiChartHasVisiblePie(pData) ) return XUI_OK;
		__xuiChartComputeRanges(pData);
		pData->tPlotRect = __xuiChartComputePlotRect(pWidget, pData);
		if ( !__xuiChartPointInRect(pData->tPlotRect, pEvent->fX, pEvent->fY) || (pEvent->fWheelY == 0.0f) ) return XUI_OK;
		fAnchorX = __xuiChartUnmapX(pData, pEvent->fX);
		fAnchorY = __xuiChartUnmapY(pData, pEvent->fY);
		fFactor = (pEvent->fWheelY > 0.0f) ? 0.8 : 1.25;
		int bHadHover = pData->tHover.iPart != XUI_CHART_HIT_NONE;
		if ( !__xuiChartZoomRange(pData, fAnchorX, fAnchorY, fFactor) ) return XUI_EVENT_DISPATCH_STOP;
		if ( bHadHover ) {
			iRet = xuiChartHitTest(pWidget, pEvent->fX, pEvent->fY, &pData->tHover);
			if ( iRet != XUI_OK ) return iRet;
		}
		iRet = __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		if ( iRet != XUI_OK ) return iRet;
		return XUI_EVENT_DISPATCH_STOP;
	}
	if ( pEvent->iType == XUI_EVENT_POINTER_DOWN ) {
		if ( pEvent->iButton != 0 && pEvent->iButton != XUI_POINTER_BUTTON_LEFT ) return XUI_OK;
		if ( pData->tPointerOwner.bActive ) return XUI_EVENT_DISPATCH_STOP;
		pData->iActiveKey = 0;
		pData->bKeyboardBrush = 0;
		if ( __xuiChartHasVisiblePie(pData) ) return XUI_OK;
		__xuiChartComputeRanges(pData);
		pData->tPlotRect = __xuiChartComputePlotRect(pWidget, pData);
		if ( !__xuiChartPointInRect(pData->tPlotRect, pEvent->fX, pEvent->fY) ) return XUI_OK;
		if ( (pEvent->iModifiers & XUI_MOD_SHIFT) != 0 ) {
			pData->bPointerDown = 1;
			pData->bBrushing = 1;
			pData->fBrushStartX = pEvent->fX;
			pData->fBrushStartY = pEvent->fY;
			iRet = xuiInternalPointerOwnerBegin(pContext,
				pWidget, pEvent, &pData->tPointerOwner);
			if ( iRet != XUI_OK ) {
				pData->bBrushing = 0;
				pData->bPointerDown = 0;
				return iRet;
			}
			iRet = __xuiChartUpdateHover(pWidget, pData, tHit);
			return iRet == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
		}
		if ( !pData->bViewRange ) {
			return XUI_OK;
		}
		pData->bPointerDown = 1;
		pData->bPanning = 1;
		pData->fPanStartX = pEvent->fX;
		pData->fPanStartY = pEvent->fY;
		pData->fPanMinX = pData->fMinX;
		pData->fPanMaxX = pData->fMaxX;
		pData->fPanMinY = pData->fMinY;
		pData->fPanMaxY = pData->fMaxY;
		iRet = xuiInternalPointerOwnerBegin(pContext,
			pWidget, pEvent, &pData->tPointerOwner);
		if ( iRet != XUI_OK ) {
			pData->bPanning = 0;
			pData->bPointerDown = 0;
			return iRet;
		}
		iRet = __xuiChartUpdateHover(pWidget, pData, tHit);
		return iRet == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	}
	if ( pEvent->iType == XUI_EVENT_POINTER_UP && (pData->bBrushing || pData->bPanning) ) {
		int iActionRet;
		int iReleaseRet;
		if ( pEvent->iButton != 0 && pEvent->iButton != XUI_POINTER_BUTTON_LEFT ) return XUI_OK;
		if ( !xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ) return XUI_OK;
		iActionRet = pData->bBrushing ? __xuiChartUpdateBrush(pWidget, pData, pEvent->fX, pEvent->fY) :
			__xuiChartUpdatePan(pWidget, pData, pEvent->fX, pEvent->fY);
		pData->bPointerDown = 0;
		pData->bBrushing = 0;
		pData->bPanning = 0;
		iReleaseRet = xuiInternalPointerOwnerEnd(pContext, pWidget, pEvent, &pData->tPointerOwner);
		if ( iActionRet != XUI_OK ) return iActionRet;
		if ( iReleaseRet != XUI_OK ) return iReleaseRet;
		return XUI_EVENT_DISPATCH_STOP;
	}
	if ( pEvent->iType == XUI_EVENT_POINTER_MOVE && (pData->bBrushing || pData->bPanning) ) {
		iRet = pData->bBrushing ? __xuiChartUpdateBrush(pWidget, pData, pEvent->fX, pEvent->fY) :
			__xuiChartUpdatePan(pWidget, pData, pEvent->fX, pEvent->fY);
		return iRet == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	}
	if ( (pEvent->iType == XUI_EVENT_POINTER_MOVE) || (pEvent->iType == XUI_EVENT_POINTER_CLICK) ) {
		iRet = xuiChartHitTest(pWidget, pEvent->fX, pEvent->fY, &tHit);
		if ( iRet != XUI_OK ) return iRet;
		if ( pEvent->iType == XUI_EVENT_POINTER_CLICK ) {
			if ( pEvent->iButton != 0 && pEvent->iButton != XUI_POINTER_BUTTON_LEFT ) return XUI_OK;
			pData->iActiveKey = 0;
			pData->bKeyboardBrush = 0;
			iRet = __xuiChartActivate(pWidget, pData, tHit);
			if ( iRet != XUI_OK ) return iRet;
			return XUI_EVENT_DISPATCH_STOP;
		}
		return __xuiChartUpdateHover(pWidget, pData, tHit);
	}
	return XUI_OK;
}

static uint64_t __xuiChartAccessibleSeriesBase(int iSeries)
{
	return (uint64_t)iSeries << XUI_CHART_ACCESSIBLE_SERIES_SHIFT;
}

static const xui_chart_point_id_run_t* __xuiChartAccessibleRuns(const xui_chart_series_t* pSeries)
{
	return pSeries->pAccessibleRuns != NULL ? pSeries->pAccessibleRuns : &pSeries->tAccessibleFirstRun;
}

/* Runs have increasing item indices and IDs; the next run (or iCount) ends each run. */
static int __xuiChartAccessibleRunAt(const xui_chart_series_t* pSeries, int iItem)
{
	const xui_chart_point_id_run_t* pRuns = __xuiChartAccessibleRuns(pSeries);
	int lo = 0, hi = pSeries->iAccessibleRunCount;
	while ( lo + 1 < hi ) {
		int mid = lo + (hi - lo) / 2;
		if ( pRuns[mid].iFirstItem <= iItem ) lo = mid;
		else hi = mid;
	}
	return lo;
}

static uint64_t __xuiChartAccessiblePointId(const xui_chart_series_t* pSeries, int iItem)
{
	const xui_chart_point_id_run_t* pRun =
		&__xuiChartAccessibleRuns(pSeries)[__xuiChartAccessibleRunAt(pSeries, iItem)];
	return pRun->iFirstId + (uint64_t)(iItem - pRun->iFirstItem);
}

static int __xuiChartAccessibleAppend(xui_chart_data_t* pData, int iSeries, int iCount)
{
	xui_chart_series_t* pSeries = &pData->arrSeries[iSeries];
	uint64_t* pNext = &pData->arrAccessibleNextSerial[iSeries];
	uint64_t iAdded = (uint64_t)(iCount - pSeries->iCount);
	int iRuns = pSeries->iAccessibleRunCount;

	if ( iAdded > XUI_CHART_ACCESSIBLE_SERIAL_LIMIT - *pNext ) return XUI_ERROR_LIMIT_EXCEEDED;
	uint64_t iFirstId = __xuiChartAccessibleSeriesBase(iSeries) | *pNext;
	if ( iRuns > 0 ) {
		const xui_chart_point_id_run_t* pLast = &__xuiChartAccessibleRuns(pSeries)[iRuns - 1];
		if ( pLast->iFirstId + (uint64_t)(pSeries->iCount - pLast->iFirstItem) == iFirstId ) {
			*pNext += iAdded;
			return XUI_OK;
		}
	}
	if ( iRuns > 0 && iRuns >= pSeries->iAccessibleRunCapacity ) {
		size_t iCapacity = (size_t)iRuns * 2;
		if ( iCapacity > INT32_MAX ) iCapacity = INT32_MAX;
		if ( iCapacity > SIZE_MAX / sizeof(xui_chart_point_id_run_t) ) return XUI_ERROR_OUT_OF_MEMORY;
		xui_chart_point_id_run_t* pRuns = xrtRealloc(pSeries->pAccessibleRuns, iCapacity * sizeof(*pRuns));
		if ( pRuns == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
		if ( iRuns == 1 ) pRuns[0] = pSeries->tAccessibleFirstRun;
		pSeries->pAccessibleRuns = pRuns;
		pSeries->iAccessibleRunCapacity = (int)iCapacity;
	}
	xui_chart_point_id_run_t* pRuns =
		pSeries->pAccessibleRuns != NULL ? pSeries->pAccessibleRuns : &pSeries->tAccessibleFirstRun;
	pRuns[iRuns] = (xui_chart_point_id_run_t){iFirstId, pSeries->iCount};
	pSeries->iAccessibleRunCount++;
	*pNext += iAdded;
	return XUI_OK;
}

static void __xuiChartAccessibleTruncate(xui_chart_series_t* pSeries, int iCount)
{
	int iRuns = iCount > 0 ? __xuiChartAccessibleRunAt(pSeries, iCount - 1) + 1 : 0;
	pSeries->iAccessibleRunCount = iRuns;
	if ( iRuns <= 1 && pSeries->pAccessibleRuns != NULL ) {
		xrtFree(pSeries->pAccessibleRuns);
		pSeries->pAccessibleRuns = NULL;
		pSeries->iAccessibleRunCapacity = 0;
	}
}

static int __xuiChartAccessibleSeriesCount(const xui_chart_series_t* pSeries)
{
	if ( !pSeries->bVisible ) return 0;
	return pSeries->iType == XUI_CHART_SERIES_PIE ? pSeries->iPiePositiveCount : pSeries->iCount;
}

static int __xuiChartAccessibleTargetAt(const xui_chart_data_t* pData, int iTarget,
	xui_chart_hit_t* pHit)
{
	int i;
	int j;

	if ( (pData == NULL) || (pHit == NULL) || (iTarget < 0) ) return 0;
	for ( i = 0; i < pData->iSeriesCount; i++ ) {
		const xui_chart_series_t* pSeries = &pData->arrSeries[i];
		int iCount = __xuiChartAccessibleSeriesCount(pSeries);
		if ( iTarget < iCount ) {
			j = __xuiChartPieItemAt(pSeries, iTarget);
			goto found;
		}
		iTarget -= iCount;
	}
	if ( pData->bLegendVisible ) {
		for ( i = 0; i < pData->iSeriesCount; i++ ) {
			if ( iTarget-- == 0 ) {
				memset(pHit, 0, sizeof(*pHit));
				pHit->iSize = sizeof(*pHit);
				pHit->iPart = XUI_CHART_HIT_LEGEND;
				pHit->iSeries = i;
				pHit->iItem = -1;
				return 1;
			}
		}
	}
	return 0;
found:
	memset(pHit, 0, sizeof(*pHit));
	pHit->iSize = sizeof(*pHit);
	pHit->iPart = XUI_CHART_HIT_SERIES;
	pHit->iSeries = i;
	pHit->iItem = j;
	return 1;
}

static int __xuiChartAccessibleCount(xui_widget pWidget, void* pUser)
{
	xui_chart_data_t* pData = (xui_chart_data_t*)pUser;
	if ( pData == NULL || __xuiChartGetData(pWidget) != pData ) return 0;
	int64_t iCount = 1 + (pData->bLegendVisible ? pData->iSeriesCount : 0);
	for ( int i = 0; i < pData->iSeriesCount; i++ )
		iCount += __xuiChartAccessibleSeriesCount(&pData->arrSeries[i]);
	return iCount <= INT_MAX ? (int)iCount : 0;
}

static int __xuiChartAccessibleGet(xui_widget pWidget, int iIndex,
	xui_accessible_node_t* pNode, void* pUser)
{
	xui_chart_data_t* pData = (xui_chart_data_t*)pUser;
	xui_chart_hit_t tHit;
	xui_chart_series_t* pSeries;
	xui_chart_point_t* pPoint;
	xui_rect_t tWorld;
	xui_rect_t tVisible;
	int bDisabled;
	int bVisible;

	if ( (pNode == NULL) || (iIndex < 0) || (__xuiChartGetData(pWidget) != pData) )
		return XUI_ERROR_INVALID_ARGUMENT;
	tWorld = xuiWidgetGetWorldRect(pWidget);
	tVisible = xuiInternalWidgetVisibleWorldRect(pWidget, tWorld);
	bDisabled = !xuiWidgetGetEffectiveEnabled(pWidget);
	bVisible = xuiWidgetGetEffectiveVisible(pWidget);
	if ( iIndex == 0 ) {
		pNode->iId = XUI_CHART_ACCESSIBLE_ROOT_ID;
		pNode->iRole = XUI_ACCESSIBLE_ROLE_GROUP;
		pNode->sName = xuiWidgetGetAccessibleName(pWidget) != NULL ?
			xuiWidgetGetAccessibleName(pWidget) :
			((pData->sTitle != NULL && pData->sTitle[0] != 0) ? pData->sTitle : "Chart");
		pNode->sDescription = xuiWidgetGetAccessibleDescription(pWidget);
		pNode->tBounds = __xuiChartIntersectRect(tWorld, tVisible);
		pNode->iRowCount = pData->iSeriesCount;
		if ( pData->bAutoFocusable ) pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSABLE;
		if ( xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget )
			pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSED;
		if ( bDisabled ) pNode->iState |= XUI_ACCESSIBLE_STATE_DISABLED;
		if ( pNode->tBounds.fW <= 0 || pNode->tBounds.fH <= 0 ) pNode->iState |= XUI_ACCESSIBLE_STATE_OFFSCREEN;
		if ( !bDisabled && bVisible && pData->bAutoFocusable )
			pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS);
		return XUI_OK;
	}
	if ( !__xuiChartAccessibleTargetAt(pData, iIndex - 1, &tHit) ) return XUI_ERROR_NOT_FOUND;
	__xuiChartComputeRanges(pData);
	pData->tPlotRect = __xuiChartComputePlotRect(pWidget, pData);
	__xuiChartTargetRect(pWidget, pData, &tHit);
	pSeries = &pData->arrSeries[tHit.iSeries];
	pNode->iId = tHit.iPart == XUI_CHART_HIT_LEGEND ? pSeries->iAccessibleLegendId :
		__xuiChartAccessiblePointId(pSeries, tHit.iItem);
	pNode->iParentId = XUI_CHART_ACCESSIBLE_ROOT_ID;
	pNode->tBounds = __xuiChartVisibleTargetWorldRect(pData, &tHit, tWorld, tVisible);
	pNode->iColumn = tHit.iSeries;
	pNode->iColumnCount = 1;
	if ( xuiWidgetGetEffectiveFocusable(pWidget) ) pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSABLE;
	if ( tHit.iPart == XUI_CHART_HIT_SERIES ) pNode->iState |= XUI_ACCESSIBLE_STATE_SELECTABLE;
	if ( __xuiChartSameTarget(&pData->tSelected, &tHit) ) {
		if ( tHit.iPart == XUI_CHART_HIT_SERIES ) pNode->iState |= XUI_ACCESSIBLE_STATE_SELECTED;
		if ( xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget )
			pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSED;
	}
	if ( bDisabled ) pNode->iState |= XUI_ACCESSIBLE_STATE_DISABLED;
	if ( pNode->tBounds.fW <= 0 || pNode->tBounds.fH <= 0 )
		pNode->iState |= XUI_ACCESSIBLE_STATE_OFFSCREEN;
	if ( tHit.iPart == XUI_CHART_HIT_LEGEND ) {
		pNode->iRole = XUI_ACCESSIBLE_ROLE_CHECKBOX;
		pNode->sName = pSeries->sName;
		if ( pSeries->bVisible ) pNode->iState |= XUI_ACCESSIBLE_STATE_CHECKED;
		if ( !bDisabled && bVisible ) {
			pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_TOGGLE) |
				XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE);
			if ( pNode->iState & XUI_ACCESSIBLE_STATE_FOCUSABLE )
				pNode->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS);
		}
		return XUI_OK;
	}
	pPoint = &pSeries->pPoints[tHit.iItem];
	pNode->iRole = XUI_ACCESSIBLE_ROLE_LIST_ITEM;
	pNode->sName = (pPoint->label != NULL && pPoint->label[0] != 0) ? pPoint->label : pSeries->sName;
	pNode->sDescription = pSeries->sName;
	pNode->iRow = tHit.iItem;
	pNode->iRowCount = pSeries->iCount;
	pNode->tRange.iSize = sizeof(pNode->tRange);
	pNode->tRange.fValue = pSeries->iType == XUI_CHART_SERIES_PIE ? pPoint->value : pPoint->y;
	if ( pSeries->iType == XUI_CHART_SERIES_PIE ) {
		pNode->tRange.fMin = 0.0;
		pNode->tRange.fMax = pSeries->fPieMax;
	} else if ( pSeries->iType == XUI_CHART_SERIES_BAR &&
	            pData->iBarDirection == XUI_CHART_BAR_HORIZONTAL ) {
		pNode->tRange.fMin = pData->fDataMinX;
		pNode->tRange.fMax = pData->fDataMaxX;
	} else {
		pNode->tRange.fMin = pData->fDataMinY;
		pNode->tRange.fMax = pData->fDataMaxY;
	}
	if ( !bDisabled && bVisible ) {
		pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_SELECTION) |
			XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW) |
			XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE);
		if ( pNode->iState & XUI_ACCESSIBLE_STATE_FOCUSABLE )
			pNode->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS);
	}
	return XUI_OK;
}

static int __xuiChartAccessibleDecode(const xui_chart_data_t* pData, uint64_t iNodeId, xui_chart_hit_t* pHit)
{
	int iSeries = (int)(iNodeId >> XUI_CHART_ACCESSIBLE_SERIES_SHIFT);
	if ( iSeries >= pData->iSeriesCount ) return 0;
	const xui_chart_series_t* pSeries = &pData->arrSeries[iSeries];
	int iItem = -1;
	if ( iNodeId != pSeries->iAccessibleLegendId ) {
		const xui_chart_point_id_run_t* pRuns = __xuiChartAccessibleRuns(pSeries);
		int lo = 0, hi = pSeries->iAccessibleRunCount;
		if ( hi == 0 || iNodeId < pRuns[0].iFirstId ) return 0;
		while ( lo + 1 < hi ) {
			int mid = lo + (hi - lo) / 2;
			if ( pRuns[mid].iFirstId <= iNodeId ) lo = mid;
			else hi = mid;
		}
		int iEnd = lo + 1 < pSeries->iAccessibleRunCount ? pRuns[lo + 1].iFirstItem : pSeries->iCount;
		uint64_t iOffset = iNodeId - pRuns[lo].iFirstId;
		if ( iOffset >= (uint64_t)(iEnd - pRuns[lo].iFirstItem) ) return 0;
		iItem = pRuns[lo].iFirstItem + (int)iOffset;
	}
	memset(pHit, 0, sizeof(*pHit));
	pHit->iSize = sizeof(*pHit);
	pHit->iPart = iItem < 0 ? XUI_CHART_HIT_LEGEND : XUI_CHART_HIT_SERIES;
	pHit->iSeries = iSeries;
	pHit->iItem = iItem;
	return __xuiChartTargetValid(pData, pHit);
}

#if defined(_WIN32)
static int __xuiChartAccessibleTargetIndex(const xui_chart_data_t* pData, const xui_chart_hit_t* pHit)
{
	int iEnd = pHit->iPart == XUI_CHART_HIT_LEGEND ? pData->iSeriesCount : pHit->iSeries;
	int64_t iIndex = 1;
	for ( int i = 0; i < iEnd; i++ )
		iIndex += __xuiChartAccessibleSeriesCount(&pData->arrSeries[i]);
	if ( pHit->iPart == XUI_CHART_HIT_LEGEND ) {
		iIndex += pHit->iSeries;
	} else {
		iIndex += __xuiChartPieItemRank(&pData->arrSeries[pHit->iSeries], pHit->iItem);
	}
	return iIndex < INT_MAX ? (int)iIndex : -1;
}
#endif

static uint64_t __xuiChartAccessibleSelectedId(const xui_chart_data_t* pData)
{
	const xui_chart_hit_t* pHit = &pData->tSelected;
	return pHit->iPart == XUI_CHART_HIT_SERIES && __xuiChartTargetValid(pData, pHit) ?
		__xuiChartAccessiblePointId(&pData->arrSeries[pHit->iSeries], pHit->iItem) : 0;
}

static xui_chart_accessible_selection_t __xuiChartAccessibleSelection(const xui_chart_data_t* pData)
{
	xui_chart_accessible_selection_t tSelection = {__xuiChartAccessibleSelectedId(pData), -1};
#if defined(_WIN32)
	if ( tSelection.iId ) tSelection.iIndex = __xuiChartAccessibleTargetIndex(pData, &pData->tSelected);
#endif
	return tSelection;
}

static void __xuiChartTrackAccessibleSelection(xui_widget pWidget, xui_chart_data_t* pData,
	const xui_chart_accessible_selection_t* pBefore)
{
	uint64_t iBefore = pData->iAccessibleSelectedId;
	uint64_t iCurrent = __xuiChartAccessibleSelectedId(pData);
	if ( iBefore == iCurrent ) return;
	pData->iAccessibleSelectedId = iCurrent;
#if defined(_WIN32)
	if ( pWidget->onAccessibleGet == __xuiChartAccessibleGet ) {
		xui_chart_hit_t tBefore;
		/* The bridge revalidates the ID at delivery. A row hidden now can be
		 * exposed again before the group drains, but a retired ID cannot. */
		int iBeforeIndex = -1;
		if ( pBefore != NULL && pBefore->iId == iBefore ) {
			iBeforeIndex = pBefore->iIndex;
		} else if ( iBefore && __xuiChartAccessibleDecode(pData, iBefore, &tBefore) ) {
			iBeforeIndex = __xuiChartAccessibleTargetIndex(pData, &tBefore);
		}
		int iIndex = iCurrent ? __xuiChartAccessibleTargetIndex(pData, &pData->tSelected) : -1;
		xuiInternalNativeAccessibilityTrackVirtualSelectionWithRemoval(pWidget, iBefore, iBeforeIndex, iCurrent, iIndex);
	}
#else
	(void)pBefore;
#endif
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
}

#if defined(_WIN32)
static xui_chart_data_t* __xuiChartAccessibleOwner(xui_widget pWidget)
{
	return xuiInternalWidgetIsValid(pWidget) && pWidget->onAccessibleCount == __xuiChartAccessibleCount &&
		pWidget->onAccessibleGet == __xuiChartAccessibleGet ? pWidget->pAccessibleUser : NULL;
}

int xuiInternalChartAccessibleNodeIndex(xui_widget pWidget, uint64_t iNodeId, int* pIndex)
{
	xui_chart_data_t* pData = __xuiChartAccessibleOwner(pWidget);
	if ( pData == NULL ) return XUI_ERROR_UNSUPPORTED;
	if ( pIndex == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iNodeId == XUI_CHART_ACCESSIBLE_ROOT_ID ) {
		*pIndex = 0;
		return XUI_OK;
	}
	xui_chart_hit_t tHit;
	if ( __xuiChartAccessibleDecode(pData, iNodeId, &tHit) ) {
		*pIndex = __xuiChartAccessibleTargetIndex(pData, &tHit);
		if ( *pIndex >= 0 ) return XUI_OK;
	}
	*pIndex = -1;
	return XUI_ERROR_NOT_FOUND;
}

int xuiInternalChartResolveAccessibleSelection(xui_widget pWidget, uint64_t* pId, int* pIndex)
{
	xui_chart_data_t* pData = __xuiChartAccessibleOwner(pWidget);
	if ( pData == NULL ) return XUI_ERROR_UNSUPPORTED;
	if ( pId == NULL || pIndex == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*pId = __xuiChartAccessibleSelectedId(pData);
	*pIndex = *pId != 0 ? __xuiChartAccessibleTargetIndex(pData, &pData->tSelected) : -1;
	if ( *pIndex < 0 ) *pId = 0;
	return XUI_OK;
}

int xuiInternalChartModifyAccessibleSelection(xui_widget pWidget, uint64_t iNodeId, bool bAdd)
{
	if ( __xuiChartAccessibleOwner(pWidget) == NULL ) return XUI_ERROR_UNSUPPORTED;
	return xuiWidgetPerformAccessibleAction(pWidget, iNodeId, bAdd ?
		XUI_CHART_ACCESSIBLE_ADD_SELECTION : XUI_CHART_ACCESSIBLE_REMOVE_SELECTION, NULL);
}
#endif

static int __xuiChartAccessibleAction(xui_widget pWidget, uint64_t iNodeId,
	int iAction, const void* pPayload, void* pUser)
{
	xui_chart_data_t* pData = (xui_chart_data_t*)pUser;
	xui_chart_hit_t tHit;
	int iRet;

	(void)pPayload;
	if ( __xuiChartGetData(pWidget) != pData ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !xuiWidgetGetEffectiveEnabled(pWidget) || !xuiWidgetGetEffectiveVisible(pWidget) )
		return XUI_ERROR_INVALID_STATE;
	if ( iNodeId == 0 || iNodeId == XUI_CHART_ACCESSIBLE_ROOT_ID ) {
		return iAction == XUI_ACCESSIBLE_ACTION_FOCUS ?
			xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget) : XUI_ERROR_UNSUPPORTED;
	}
	if ( !__xuiChartAccessibleDecode(pData, iNodeId, &tHit) )
		return XUI_ERROR_NOT_FOUND;
	if ( iAction == XUI_CHART_ACCESSIBLE_ADD_SELECTION || iAction == XUI_CHART_ACCESSIBLE_REMOVE_SELECTION ) {
		if ( tHit.iPart != XUI_CHART_HIT_SERIES ) return XUI_ERROR_UNSUPPORTED;
		uint64_t iCurrent = __xuiChartAccessibleSelectedId(pData);
		if ( iAction == XUI_CHART_ACCESSIBLE_REMOVE_SELECTION ) {
			if ( iCurrent != iNodeId ) return XUI_OK;
			(void)__xuiChartSelectTarget(pWidget, pData, (xui_chart_hit_t){0});
			return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_OVERLAY,
				XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		}
		if ( iCurrent != 0 ) return iCurrent == iNodeId ? XUI_OK : XUI_ERROR_INVALID_STATE;
	}
	if ( tHit.iPart == XUI_CHART_HIT_LEGEND && iAction == XUI_ACCESSIBLE_ACTION_SET_SELECTION )
		return XUI_ERROR_UNSUPPORTED;
	if ( iAction == XUI_ACCESSIBLE_ACTION_TOGGLE || iAction == XUI_ACCESSIBLE_ACTION_ACTIVATE ) {
		if ( tHit.iPart == XUI_CHART_HIT_LEGEND ) {
			return xuiChartSetSeriesVisible(pWidget, tHit.iSeries,
				!pData->arrSeries[tHit.iSeries].bVisible);
		}
		if ( iAction == XUI_ACCESSIBLE_ACTION_TOGGLE ) return XUI_ERROR_UNSUPPORTED;
	} else if ( iAction != XUI_ACCESSIBLE_ACTION_FOCUS &&
	           iAction != XUI_ACCESSIBLE_ACTION_SET_SELECTION &&
	           iAction != XUI_CHART_ACCESSIBLE_ADD_SELECTION &&
	           iAction != XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW ) {
		return XUI_ERROR_UNSUPPORTED;
	}
	if ( iAction != XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW && iAction != XUI_CHART_ACCESSIBLE_ADD_SELECTION &&
		(iAction != XUI_ACCESSIBLE_ACTION_SET_SELECTION || xuiWidgetGetEffectiveFocusable(pWidget)) ) {
		iRet = xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget);
		if ( iRet != XUI_OK ) return iRet;
		if ( __xuiChartGetData(pWidget) != pData || !__xuiChartAccessibleDecode(pData, iNodeId, &tHit) )
			return XUI_ERROR_NOT_FOUND;
	}
	__xuiChartComputeRanges(pData);
	pData->tPlotRect = __xuiChartComputePlotRect(pWidget, pData);
	__xuiChartTargetRect(pWidget, pData, &tHit);
	int bSelectionChanged = iAction != XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW && __xuiChartSelectTarget(pWidget, pData, tHit);
	int bViewChanged = __xuiChartEnsureTargetVisible(pData, &tHit);
	if ( !bSelectionChanged && !bViewChanged ) return XUI_OK;
	return __xuiChartInvalidate(pWidget, pData, (bViewChanged ? XUI_CHART_DIRTY_PLOT : 0) | XUI_CHART_DIRTY_OVERLAY,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiChartInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	static const int arrEvents[] = {
		XUI_EVENT_POINTER_MOVE, XUI_EVENT_POINTER_LEAVE, XUI_EVENT_POINTER_CLICK,
		XUI_EVENT_POINTER_WHEEL, XUI_EVENT_POINTER_DOWN, XUI_EVENT_POINTER_UP,
		XUI_EVENT_POINTER_CAPTURE_LOST, XUI_EVENT_CONTEXT_MENU, XUI_EVENT_KEY_DOWN,
		XUI_EVENT_KEY_UP, XUI_EVENT_FOCUS, XUI_EVENT_BLUR,
		XUI_EVENT_ENABLED_CHANGED, XUI_EVENT_VISIBLE_CHANGED
	};
	xui_chart_data_t* pData;
	const xui_chart_desc_t* pDesc;
	int i;
	int iRet;

	(void)pUser;
	if ( (pWidget == NULL) || (pTypeData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = (xui_chart_data_t*)pTypeData;
	pDesc = (const xui_chart_desc_t*)pCreateData;
	memset(pData, 0, sizeof(*pData));
	pData->pFont = (pDesc != NULL) ? pDesc->pFont : NULL;
	pData->sTitle = __xuiChartCopyString((pDesc != NULL) ? pDesc->sTitle : NULL);
	if ( (pDesc != NULL) && (pDesc->sTitle != NULL) && (pData->sTitle == NULL) ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	pData->iXAxisType = XUI_CHART_AXIS_CATEGORY;
	pData->iYAxisType = XUI_CHART_AXIS_VALUE;
	pData->iBarMode = XUI_CHART_BAR_GROUPED;
	pData->iBarDirection = XUI_CHART_BAR_VERTICAL;
	pData->iPieMode = XUI_CHART_PIE_NORMAL;
	pData->bLegendVisible = 1;
	pData->bTooltipVisible = 1;
	pData->tPadding = (xui_thickness_t){0.0f, 0.0f, 0.0f, 0.0f};
	pData->iDirtyFlags = XUI_CHART_DIRTY_STATIC | XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY;
	pData->iBackgroundColor = (pDesc != NULL && pDesc->iBackgroundColor != 0) ? pDesc->iBackgroundColor : XUI_COLOR_RGBA(248, 250, 252, 255);
	pData->iPlotColor = (pDesc != NULL && pDesc->iPlotColor != 0) ? pDesc->iPlotColor : XUI_COLOR_RGBA(255, 255, 255, 255);
	pData->iGridColor = (pDesc != NULL && pDesc->iGridColor != 0) ? pDesc->iGridColor : XUI_COLOR_RGBA(218, 226, 236, 255);
	pData->iAxisColor = (pDesc != NULL && pDesc->iAxisColor != 0) ? pDesc->iAxisColor : XUI_COLOR_RGBA(108, 122, 140, 255);
	pData->iTextColor = (pDesc != NULL && pDesc->iTextColor != 0) ? pDesc->iTextColor : XUI_COLOR_RGBA(38, 48, 62, 255);
	pData->iTooltipColor = (pDesc != NULL && pDesc->iTooltipColor != 0) ? pDesc->iTooltipColor : XUI_COLOR_RGBA(25, 35, 48, 230);
	pData->iTooltipTextColor = (pDesc != NULL && pDesc->iTooltipTextColor != 0) ? pDesc->iTooltipTextColor : XUI_COLOR_WHITE;
	pData->fPieInnerRadius = 0.0f;
	pData->iLodThreshold = 0;
	pData->iLastLodStride = 1;
	pData->bAnimationEnabled = 0;
	pData->fAnimationDuration = 0.25f;
	pData->fAnimationProgress = 1.0f;
	pData->bAutoFocusable = -1;
	iRet = __xuiChartSyncFocus(pWidget, pData, 0, NULL);
	if ( iRet != XUI_OK ) return iRet;
	for ( i = 0; i < (int)(sizeof(arrEvents) / sizeof(arrEvents[0])); i++ ) {
		iRet = xuiWidgetSetEventHandler(pWidget, arrEvents[i], __xuiChartEvent, NULL);
		if ( iRet != XUI_OK ) return iRet;
	}
	return xuiWidgetSetAccessibilityProvider(pWidget, __xuiChartAccessibleCount,
		__xuiChartAccessibleGet, __xuiChartAccessibleAction, pData);
}

static void __xuiChartDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_chart_data_t* pData;
	int i;

	(void)pUser;
	pData = (xui_chart_data_t*)pTypeData;
	if ( pData == NULL ) {
		return;
	}
	(void)__xuiChartCancelPointer(pWidget, pData);
	for ( i = 0; i < pData->iSeriesCount; i++ ) {
		__xuiChartFreeSeries(&pData->arrSeries[i]);
	}
	if ( pData->sTitle != NULL ) {
		xrtFree(pData->sTitle);
	}
	memset(pData, 0, sizeof(*pData));
}

static void __xuiChartDefaultLayout(xui_layout_t* pLayout)
{
	memset(pLayout, 0, sizeof(*pLayout));
	pLayout->iLayoutType = XUI_LAYOUT_MANUAL;
	pLayout->iWidthMode = XUI_SIZE_FIXED;
	pLayout->iHeightMode = XUI_SIZE_FIXED;
	pLayout->iFlowMode = XUI_FLOW_BLOCK;
	pLayout->iDock = XUI_DOCK_FILL;
	pLayout->iOverflow = XUI_OVERFLOW_VISIBLE;
	pLayout->iAlignX = XUI_ALIGN_START;
	pLayout->iAlignY = XUI_ALIGN_START;
	pLayout->iTableRowSpan = 1;
	pLayout->iTableColumnSpan = 1;
	pLayout->iGridColumnCount = 1;
	pLayout->fPreferredWidth = 320.0f;
	pLayout->fPreferredHeight = 220.0f;
	pLayout->fMaxWidth = XUI_LAYOUT_UNBOUNDED;
	pLayout->fMaxHeight = XUI_LAYOUT_UNBOUNDED;
	pLayout->fShrink = 1.0f;
}

static void __xuiChartDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static void __xuiChartRegisterStyleProperty(xui_context pContext, xui_widget_type pType, const char* sName, int iValueType, uint32_t iDirtyFlags, uint32_t iFlags)
{
	xui_style_property_info_t tInfo;

	if ( xuiStyleFindProperty(pContext, sName) != 0 ) {
		return;
	}
	memset(&tInfo, 0, sizeof(tInfo));
	tInfo.iSize = sizeof(tInfo);
	tInfo.sName = sName;
	tInfo.iValueType = iValueType;
	tInfo.iDirtyFlags = iDirtyFlags;
	tInfo.iFlags = iFlags;
	tInfo.pWidgetType = pType;
	(void)xuiStyleRegisterProperty(pContext, &tInfo, NULL);
}

static void __xuiChartRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
	uint32_t iPaintDirty;

	iPaintDirty = XUI_WIDGET_DIRTY_STYLE | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	__xuiChartRegisterStyleProperty(pContext, pType, "chart.background.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiChartRegisterStyleProperty(pContext, pType, "chart.plot.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiChartRegisterStyleProperty(pContext, pType, "chart.grid.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiChartRegisterStyleProperty(pContext, pType, "chart.axis.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiChartRegisterStyleProperty(pContext, pType, "chart.text.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiChartRegisterStyleProperty(pContext, pType, "chart.tooltip.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiChartRegisterStyleProperty(pContext, pType, "chart.tooltip.text_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiChartRegisterStyleProperty(pContext, pType, "chart.legend.hidden_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiChartRegisterStyleProperty(pContext, pType, "chart.brush.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiChartRegisterStyleProperty(pContext, pType, "chart.brush.border_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiChartRegisterStyleProperty(pContext, pType, "chart.selection.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
}

XUI_API xui_widget_type xuiChartGetType(xui_context pContext)
{
	xui_widget_type_desc_t tDesc;
	xui_widget_type pType;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return NULL;
	}
	pType = xuiWidgetFindType(pContext, "chart");
	if ( pType != NULL ) {
		__xuiChartRegisterStyleProperties(pContext, pType);
		return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "chart";
	tDesc.pParent = xuiWidgetGetBaseType();
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY;
	tDesc.iTypeDataSize = sizeof(xui_chart_data_t);
	tDesc.onInit = __xuiChartInit;
	tDesc.onDestroy = __xuiChartDestroy;
	tDesc.onContentMeasure = __xuiChartContentMeasure;
	tDesc.onCacheRender = __xuiChartCacheRender;
	__xuiChartDefaultLayout(&tDesc.tLayout);
	__xuiChartDefaultCachePolicy(&tDesc.tCachePolicy);
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) {
		return NULL;
	}
	__xuiChartRegisterStyleProperties(pContext, pType);
	    static const size_t fontOffsets[]={offsetof(xui_chart_data_t,pFont)};
    pType->pFontOffsets=fontOffsets;pType->iFontSlotCount=sizeof(fontOffsets)/sizeof(fontOffsets[0]);
    return pType;
}

XUI_API int xuiChartCreate(xui_context pContext, xui_widget* ppWidget, const xui_chart_desc_t* pDesc)
{
	xui_widget_type pType;

	if ( ppWidget == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*ppWidget = NULL;
	if ( (pDesc != NULL) && (pDesc->iSize != 0) && (pDesc->iSize < sizeof(*pDesc)) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pType = xuiChartGetType(pContext);
	if ( pType == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	return xuiWidgetCreateTyped(pContext, pType, ppWidget, pDesc);
}

XUI_API int xuiChartSetTitle(xui_widget pWidget, const char* sTitle)
{
	xui_chart_data_t* pData;
	char* sNew;

	pData = __xuiChartGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( (pData->sTitle == NULL && sTitle == NULL) ||
	     (pData->sTitle != NULL && sTitle != NULL && strcmp(pData->sTitle, sTitle) == 0) ) {
		return XUI_OK;
	}
	sNew = __xuiChartCopyString(sTitle);
	if ( (sTitle != NULL) && (sNew == NULL) ) return XUI_ERROR_OUT_OF_MEMORY;
	if ( pData->sTitle != NULL ) xrtFree(pData->sTitle);
	pData->sTitle = sNew;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_STATIC | XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API const char* xuiChartGetTitle(xui_widget pWidget)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	return (pData != NULL) ? pData->sTitle : NULL;
}

XUI_API int xuiChartSetFont(xui_widget pWidget, xui_font pFont)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->pFont == pFont ) return XUI_OK;
	xui_font_slot_update_t fontUpdate={0};
    int fontStatus=xuiInternalFontSlotBegin(pWidget->pContext,&pData->pFont,pFont,pWidget->bTypeInitialized!=0,&fontUpdate);
    if(fontStatus!=XUI_OK)return fontStatus;
	return xuiInternalFontSlotEnd(&fontUpdate,true,__xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_STATIC | XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER));
}

XUI_API xui_font xuiChartGetFont(xui_widget pWidget)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	return (pData != NULL) ? pData->pFont : NULL;
}

XUI_API int xuiChartSetColors(xui_widget pWidget, uint32_t iBackground, uint32_t iPlot, uint32_t iGrid, uint32_t iAxis, uint32_t iText, uint32_t iTooltip, uint32_t iTooltipText)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);

	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iBackgroundColor == iBackground && pData->iPlotColor == iPlot &&
	     pData->iGridColor == iGrid && pData->iAxisColor == iAxis &&
	     pData->iTextColor == iText && pData->iTooltipColor == iTooltip &&
	     pData->iTooltipTextColor == iTooltipText ) return XUI_OK;
	pData->iBackgroundColor = iBackground;
	pData->iPlotColor = iPlot;
	pData->iGridColor = iGrid;
	pData->iAxisColor = iAxis;
	pData->iTextColor = iText;
	pData->iTooltipColor = iTooltip;
	pData->iTooltipTextColor = iTooltipText;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_STATIC | XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiChartGetColors(xui_widget pWidget, uint32_t* pBackground, uint32_t* pPlot, uint32_t* pGrid, uint32_t* pAxis, uint32_t* pText, uint32_t* pTooltip, uint32_t* pTooltipText)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);

	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pBackground != NULL ) *pBackground = pData->iBackgroundColor;
	if ( pPlot != NULL ) *pPlot = pData->iPlotColor;
	if ( pGrid != NULL ) *pGrid = pData->iGridColor;
	if ( pAxis != NULL ) *pAxis = pData->iAxisColor;
	if ( pText != NULL ) *pText = pData->iTextColor;
	if ( pTooltip != NULL ) *pTooltip = pData->iTooltipColor;
	if ( pTooltipText != NULL ) *pTooltipText = pData->iTooltipTextColor;
	return XUI_OK;
}

XUI_API int xuiChartSetXAxis(xui_widget pWidget, int iAxisType)
{
	xui_chart_data_t* pData;
	if ( !__xuiChartAxisTypeValid(iAxisType) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiChartGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iXAxisType == iAxisType ) return XUI_OK;
	pData->iXAxisType = iAxisType;
	pData->bDataRangeValid = 0;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiChartSetYAxis(xui_widget pWidget, int iAxisType)
{
	xui_chart_data_t* pData;
	if ( !__xuiChartAxisTypeValid(iAxisType) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiChartGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iYAxisType == iAxisType ) return XUI_OK;
	pData->iYAxisType = iAxisType;
	pData->bDataRangeValid = 0;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiChartGetXAxis(xui_widget pWidget)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	return (pData != NULL) ? pData->iXAxisType : 0;
}

XUI_API int xuiChartGetYAxis(xui_widget pWidget)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	return (pData != NULL) ? pData->iYAxisType : 0;
}

XUI_API int xuiChartSetBarMode(xui_widget pWidget, int iMode)
{
	xui_chart_data_t* pData;
	if ( !__xuiChartBarModeValid(iMode) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiChartGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iBarMode == iMode ) return XUI_OK;
	pData->iBarMode = iMode;
	pData->bDataRangeValid = 0;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiChartGetBarMode(xui_widget pWidget)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	return (pData != NULL) ? pData->iBarMode : 0;
}

XUI_API int xuiChartSetBarDirection(xui_widget pWidget, int iDirection)
{
	xui_chart_data_t* pData;
	if ( !__xuiChartBarDirectionValid(iDirection) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiChartGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iBarDirection == iDirection ) return XUI_OK;
	pData->iBarDirection = iDirection;
	pData->bDataRangeValid = 0;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiChartGetBarDirection(xui_widget pWidget)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	return (pData != NULL) ? pData->iBarDirection : 0;
}

XUI_API int xuiChartSetLegendVisible(xui_widget pWidget, int bVisible)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bVisible = bVisible ? 1 : 0;
	if ( pData->bLegendVisible == bVisible ) return XUI_OK;
	pData->bLegendVisible = bVisible;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	return __xuiChartInvalidateAndSyncFocus(pWidget, pData,
		XUI_CHART_DIRTY_STATIC | XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER, 0, NULL);
}

XUI_API int xuiChartGetLegendVisible(xui_widget pWidget)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	return (pData != NULL) ? pData->bLegendVisible : 0;
}

XUI_API int xuiChartSetTooltipVisible(xui_widget pWidget, int bVisible)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bVisible = bVisible ? 1 : 0;
	if ( pData->bTooltipVisible == bVisible ) return XUI_OK;
	pData->bTooltipVisible = bVisible;
	return __xuiChartInvalidateAndSyncFocus(pWidget, pData, XUI_CHART_DIRTY_OVERLAY,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER, 0, NULL);
}

XUI_API int xuiChartGetTooltipVisible(xui_widget pWidget)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	return (pData != NULL) ? pData->bTooltipVisible : 0;
}

static int __xuiChartSetTooltip(xui_widget pWidget, xui_chart_data_t* pData,
	xui_chart_tooltip_proc onTooltip, xui_chart_tooltip_owned_proc onTooltipOwned,
	void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_callback_update_t tUpdate = {0};
	int iRet = xuiInternalCallbackUpdateBegin(pWidget, &pData->onTooltipOwned,
		onTooltipOwned != NULL, pUser, pOwner, &tUpdate);
	if ( iRet != XUI_OK ) return iRet;
	pData->onTooltip = onTooltip;
	pData->onTooltipOwned = onTooltipOwned;
	pData->pTooltipUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	iRet = __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	return xuiInternalCallbackUpdateEnd(&tUpdate, iRet);
}

XUI_API int xuiChartSetTooltipCallbackOwned(xui_widget pWidget, xui_chart_tooltip_owned_proc onTooltip,
	void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiChartSetTooltip(pWidget, pData, NULL, onTooltip, pUser, pOwner);
}

XUI_API int xuiChartSetTooltipCallback(xui_widget pWidget, xui_chart_tooltip_proc onTooltip, void* pUser)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->onTooltipOwned != NULL ) return __xuiChartSetTooltip(pWidget, pData, onTooltip, NULL, pUser, NULL);
	if ( pData->onTooltip == onTooltip && pData->pTooltipUser == pUser ) return XUI_OK;
	pData->onTooltip = onTooltip;
	pData->pTooltipUser = pUser;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiChartSetContextMenuOwned(xui_widget pWidget, xui_chart_context_proc onContext,
	void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iRet = xuiInternalCallbackUpdateBegin(pWidget, &pData->onContext, onContext != NULL, pUser, pOwner, &tUpdate);
	if ( iRet != XUI_OK ) return iRet;
	pData->onContext = onContext;
	pData->pContextUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	iRet = __xuiChartInvalidateAndSyncFocus(pWidget, pData, XUI_CHART_DIRTY_OVERLAY,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER, 0, NULL);
	return xuiInternalCallbackUpdateEnd(&tUpdate, iRet);
}

XUI_API int xuiChartSetContextMenu(xui_widget pWidget, xui_chart_context_proc onContext, void* pUser)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onContext) )
		return xuiChartSetContextMenuOwned(pWidget, onContext, pUser, NULL);
	if ( pData->onContext == onContext && pData->pContextUser == pUser ) return XUI_OK;
	pData->onContext = onContext;
	pData->pContextUser = pUser;
	return __xuiChartInvalidateAndSyncFocus(pWidget, pData, XUI_CHART_DIRTY_OVERLAY,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER, 0, NULL);
}

XUI_API int xuiChartSetPadding(xui_widget pWidget, xui_thickness_t tPadding)
{
	xui_chart_data_t* pData;

	if ( !__xuiChartFiniteFloat(tPadding.fLeft) || !__xuiChartFiniteFloat(tPadding.fTop) ||
	     !__xuiChartFiniteFloat(tPadding.fRight) || !__xuiChartFiniteFloat(tPadding.fBottom) ||
	     (tPadding.fLeft < 0.0f) || (tPadding.fTop < 0.0f) ||
	     (tPadding.fRight < 0.0f) || (tPadding.fBottom < 0.0f) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiChartGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->tPadding.fLeft == tPadding.fLeft && pData->tPadding.fTop == tPadding.fTop &&
	     pData->tPadding.fRight == tPadding.fRight && pData->tPadding.fBottom == tPadding.fBottom ) {
		return XUI_OK;
	}
	pData->tPadding = tPadding;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_STATIC | XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API xui_thickness_t xuiChartGetPadding(xui_widget pWidget)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	xui_thickness_t tPadding;

	memset(&tPadding, 0, sizeof(tPadding));
	return (pData != NULL) ? pData->tPadding : tPadding;
}

XUI_API uint32_t xuiChartGetDirtyFlags(xui_widget pWidget)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	return (pData != NULL) ? pData->iDirtyFlags : 0u;
}

XUI_API int xuiChartSetViewRange(xui_widget pWidget, double fMinX, double fMaxX, double fMinY, double fMaxY)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->bViewRange && pData->fViewMinX == fMinX && pData->fViewMaxX == fMaxX &&
	     pData->fViewMinY == fMinY && pData->fViewMaxY == fMaxY ) return XUI_OK;
	iRet = __xuiChartSetViewRangeData(pData, fMinX, fMaxX, fMinY, fMaxY);
	if ( iRet != XUI_OK ) return iRet;
	__xuiChartStartAnimation(pData);
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiChartGetViewRange(xui_widget pWidget, double* pMinX, double* pMaxX, double* pMinY, double* pMaxY)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiChartComputeRanges(pData);
	if ( pMinX != NULL ) *pMinX = pData->fMinX;
	if ( pMaxX != NULL ) *pMaxX = pData->fMaxX;
	if ( pMinY != NULL ) *pMinY = pData->fMinY;
	if ( pMaxY != NULL ) *pMaxY = pData->fMaxY;
	return pData->bViewRange ? 1 : 0;
}

XUI_API int xuiChartResetViewRange(xui_widget pWidget)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !pData->bViewRange && !pData->bPanning ) return XUI_OK;
	if ( pData->bPanning ) {
		iRet = __xuiChartCancelPointer(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
	}
	pData->bViewRange = 0;
	pData->tHover = (xui_chart_hit_t){0};
	__xuiChartStartAnimation(pData);
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiChartSetBrushRange(xui_widget pWidget, double fMinX, double fMaxX, double fMinY, double fMaxY)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	double fTemp;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( fMinX > fMaxX ) {
		fTemp = fMinX;
		fMinX = fMaxX;
		fMaxX = fTemp;
	}
	if ( fMinY > fMaxY ) {
		fTemp = fMinY;
		fMinY = fMaxY;
		fMaxY = fTemp;
	}
	if ( pData->bBrushRange && pData->fBrushMinX == fMinX && pData->fBrushMaxX == fMaxX &&
	     pData->fBrushMinY == fMinY && pData->fBrushMaxY == fMaxY ) return XUI_OK;
	iRet = __xuiChartSetBrushRangeData(pData, fMinX, fMaxX, fMinY, fMaxY);
	if ( iRet != XUI_OK ) return iRet;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiChartGetBrushRange(xui_widget pWidget, double* pMinX, double* pMaxX, double* pMinY, double* pMaxY)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pMinX != NULL ) *pMinX = pData->fBrushMinX;
	if ( pMaxX != NULL ) *pMaxX = pData->fBrushMaxX;
	if ( pMinY != NULL ) *pMinY = pData->fBrushMinY;
	if ( pMaxY != NULL ) *pMaxY = pData->fBrushMaxY;
	return pData->bBrushRange ? 1 : 0;
}

XUI_API int xuiChartClearBrushRange(xui_widget pWidget)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !pData->bBrushRange && !pData->bBrushing ) return XUI_OK;
	if ( pData->bBrushing ) {
		iRet = __xuiChartCancelPointer(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
	}
	pData->bBrushRange = 0;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiChartSetLodThreshold(xui_widget pWidget, int iThreshold)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	if ( (pData == NULL) || (iThreshold < 0) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iLodThreshold == iThreshold ) return XUI_OK;
	pData->iLodThreshold = iThreshold;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiChartGetLodThreshold(xui_widget pWidget)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	return (pData != NULL) ? pData->iLodThreshold : 0;
}

XUI_API int xuiChartGetLastLodStride(xui_widget pWidget)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	return (pData != NULL) ? pData->iLastLodStride : 0;
}

XUI_API int xuiChartSetAnimation(xui_widget pWidget, int bEnabled, float fDuration)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	if ( (pData == NULL) || !isfinite(fDuration) || (fDuration < 0.0f) ) return XUI_ERROR_INVALID_ARGUMENT;
	bEnabled = bEnabled ? 1 : 0;
	if ( pData->bAnimationEnabled == bEnabled && pData->fAnimationDuration == fDuration ) return XUI_OK;
	pData->bAnimationEnabled = bEnabled;
	pData->fAnimationDuration = fDuration;
	if ( !pData->bAnimationEnabled || (pData->fAnimationDuration == 0.0f) ) {
		pData->bAnimationActive = 0;
		pData->fAnimationProgress = 1.0f;
	} else {
		__xuiChartStartAnimation(pData);
	}
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiChartGetAnimation(xui_widget pWidget, int* pEnabled, float* pDuration, float* pProgress)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pEnabled != NULL ) *pEnabled = pData->bAnimationEnabled;
	if ( pDuration != NULL ) *pDuration = pData->fAnimationDuration;
	if ( pProgress != NULL ) *pProgress = pData->fAnimationProgress;
	return pData->bAnimationActive ? 1 : 0;
}

XUI_API int xuiChartStepAnimation(xui_widget pWidget, float fDeltaSeconds)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	if ( (pData == NULL) || !isfinite(fDeltaSeconds) || (fDeltaSeconds < 0.0f) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !pData->bAnimationEnabled || !pData->bAnimationActive ) return XUI_OK;
	if ( pData->fAnimationDuration <= 0.0f ) {
		pData->fAnimationProgress = 1.0f;
		pData->bAnimationActive = 0;
	} else {
		pData->fAnimationProgress += fDeltaSeconds / pData->fAnimationDuration;
		if ( pData->fAnimationProgress >= 1.0f ) {
			pData->fAnimationProgress = 1.0f;
			pData->bAnimationActive = 0;
		}
	}
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiChartAddSeries(xui_widget pWidget, int iType, const char* sName, int* pIndex)
{
	xui_chart_data_t* pData;
	xui_chart_series_t* pSeries;

	if ( !__xuiChartSeriesTypeValid(iType) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiChartGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iSeriesCount >= XUI_CHART_MAX_SERIES ) return XUI_ERROR_OUT_OF_MEMORY;
	uint64_t* pNext = &pData->arrAccessibleNextSerial[pData->iSeriesCount];
	if ( *pNext == XUI_CHART_ACCESSIBLE_SERIAL_LIMIT ) return XUI_ERROR_LIMIT_EXCEEDED;
	if ( *pNext == 0 ) *pNext = XUI_CHART_ACCESSIBLE_ROOT_ID + 1;
	pSeries = &pData->arrSeries[pData->iSeriesCount];
	memset(pSeries, 0, sizeof(*pSeries));
	pSeries->iAccessibleLegendId = __xuiChartAccessibleSeriesBase(pData->iSeriesCount) | (*pNext)++;
	pSeries->iType = iType;
	pSeries->bVisible = 1;
	pSeries->iSymbol = XUI_CHART_SYMBOL_CIRCLE;
	pSeries->fSymbolSize = (iType == XUI_CHART_SERIES_SCATTER) ? 8.0f : 6.0f;
	pSeries->iColor = __xuiChartPalette(pData->iSeriesCount);
	pSeries->iAreaColor = __xuiChartColorWithAlphaScale(pSeries->iColor, 0.18f);
	pSeries->iLodStride = 1;
	pSeries->iLodThreshold = -1;
	__xuiChartSetFixedString(pSeries->sName, XUI_CHART_NAME_CAPACITY, sName != NULL ? sName : "Series");
	if ( pIndex != NULL ) *pIndex = pData->iSeriesCount;
	pData->iSeriesCount++;
	pData->bDataRangeValid = 0;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	__xuiChartStartAnimation(pData);
	return __xuiChartInvalidateAndSyncFocus(pWidget, pData,
		XUI_CHART_DIRTY_STATIC | XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER, 1, NULL);
}

XUI_API int xuiChartClearSeries(xui_widget pWidget)
{
	xui_chart_data_t* pData;
	xui_context pContext;
#if defined(_WIN32)
	uint64_t arrFirstId[XUI_CHART_MAX_SERIES], arrLastId[XUI_CHART_MAX_SERIES];
#endif
	int iSeriesCount;
	int iRet;
	int i;

	pData = __xuiChartGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iSeriesCount == 0 ) return XUI_OK;
	xui_chart_accessible_selection_t tBefore = __xuiChartAccessibleSelection(pData);
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iSeriesCount = pData->iSeriesCount;
	for ( i = 0; i < iSeriesCount; i++ ) {
#if defined(_WIN32)
		arrFirstId[i] = pData->arrSeries[i].iAccessibleLegendId;
		arrLastId[i] = __xuiChartAccessibleSeriesBase(i) | (pData->arrAccessibleNextSerial[i] - 1);
#endif
		__xuiChartFreeSeries(&pData->arrSeries[i]);
	}
	pData->iSeriesCount = 0;
	pData->bDataRangeValid = 0;
	memset(&pData->tHover, 0, sizeof(pData->tHover));
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	__xuiChartStartAnimation(pData);
	iRet = __xuiChartInvalidateAndSyncFocus(pWidget, pData,
		XUI_CHART_DIRTY_STATIC | XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER, 1, &tBefore);
#if defined(_WIN32)
	for ( i = 0; i < iSeriesCount && xuiInternalWidgetIsValid(pWidget); i++ )
		xuiInternalNativeAccessibilityRetireVirtualNodes(pWidget, arrFirstId[i], arrLastId[i]);
#endif
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiChartGetSeriesCount(xui_widget pWidget)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	return (pData != NULL) ? pData->iSeriesCount : 0;
}

XUI_API int xuiChartGetSeriesType(xui_widget pWidget, int iSeries)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	if ( (pData == NULL) || (iSeries < 0) || (iSeries >= pData->iSeriesCount) ) return -1;
	return pData->arrSeries[iSeries].iType;
}

XUI_API int xuiChartSetSeriesData(xui_widget pWidget, int iSeries, const xui_chart_point_t* pPoints, int iCount)
{
	xui_chart_data_t* pData;
	xui_chart_series_t* pSeries;
	xui_chart_point_t* pNew;
	int* pPieItems = NULL;
	int iPieCount = 0;
	double fPieMax = 0.0, fPieTotal = 0.0;
	xui_chart_pie_checkpoint_t* pPieCheckpoints = NULL;
	xui_context pContext = NULL;
#if defined(_WIN32)
	uint64_t iFirstRetired = 0, iLastRetired = 0;
#endif
	int bSame;
	int bXOrdered = 1, bDescending = 1;
	int iRet;
	int i;

	if ( (iCount < 0) || ((iCount > 0) && (pPoints == NULL)) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiChartGetData(pWidget);
	if ( (pData == NULL) || (iSeries < 0) || (iSeries >= pData->iSeriesCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	pSeries = &pData->arrSeries[iSeries];
	bSame = pSeries->iCount == iCount;
	for ( i = 0; i < iCount; i++ ) {
		if ( !isfinite(pPoints[i].x) || !isfinite(pPoints[i].y) || !isfinite(pPoints[i].value) ) {
			return XUI_ERROR_INVALID_ARGUMENT;
		}
		if ( bSame ) {
			const xui_chart_point_t* pCurrent = &pSeries->pPoints[i];
			if ( pCurrent->x != pPoints[i].x || pCurrent->y != pPoints[i].y ||
			     pCurrent->value != pPoints[i].value ||
			     ((pCurrent->label == NULL) != (pPoints[i].label == NULL)) ||
			     (pCurrent->label != NULL && strcmp(pCurrent->label, pPoints[i].label) != 0) ) {
				bSame = 0;
			}
		}
	}
	if ( bSame ) return XUI_OK;
	pNew = NULL;
	if ( iCount > 0 ) {
		if ( (size_t)iCount > (size_t)-1 / sizeof(xui_chart_point_t) ) return XUI_ERROR_OUT_OF_MEMORY;
		pNew = (xui_chart_point_t*)xrtMalloc(sizeof(xui_chart_point_t) * (size_t)iCount);
		if ( pNew == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
		memset(pNew, 0, sizeof(xui_chart_point_t) * (size_t)iCount);
		for ( i = 0; i < iCount; i++ ) {
			pNew[i] = pPoints[i];
			if ( pSeries->iType == XUI_CHART_SERIES_PIE && pNew[i].value > 0.0 ) {
				iPieCount++;
				if ( pNew[i].value > fPieMax ) fPieMax = pNew[i].value;
			}
			if ( i > 0 ) {
				if ( pNew[i].x < pNew[i - 1].x ) bXOrdered = 0;
				if ( pNew[i].x > pNew[i - 1].x ) bDescending = 0;
			}
			pNew[i].label = NULL;
			if ( pPoints[i].label != NULL ) {
				pNew[i].label = __xuiChartCopyString(pPoints[i].label);
				if ( pNew[i].label == NULL ) {
					__xuiChartFreePoints(pNew, iCount);
					return XUI_ERROR_OUT_OF_MEMORY;
				}
			}
		}
		/* Only mixed pie data needs an index: dense and empty series need no allocation. */
		if ( iPieCount > 0 && iPieCount < iCount ) {
			pPieItems = xrtMalloc((size_t)iPieCount * sizeof(*pPieItems));
			if ( pPieItems == NULL ) {
				__xuiChartFreePoints(pNew, iCount);
				return XUI_ERROR_OUT_OF_MEMORY;
			}
		}
		if ( iPieCount > 0 ) {
			for ( int j = 0, k = 0; j < iCount; ++j ) {
				if ( pNew[j].value <= 0.0 ) continue;
				fPieTotal += pNew[j].value / fPieMax;
				if ( pPieItems != NULL ) pPieItems[k++] = j;
			}
		}
		int iCheckpoints = __xuiChartPieCheckpointCount(iPieCount);
		if ( iCheckpoints > 0 ) {
			/* One pair of doubles per block after the first, in positive-item order.
			 * Target anchors sum weights; draw/hit sum angles. Keep both left folds. */
			pPieCheckpoints = xrtMalloc((size_t)iCheckpoints * sizeof(*pPieCheckpoints));
			if ( pPieCheckpoints == NULL ) {
				xrtFree(pPieItems);
				__xuiChartFreePoints(pNew, iCount);
				return XUI_ERROR_OUT_OF_MEMORY;
			}
			double fBefore = 0.0, fAngle = XUI_CHART_PIE_START;
			for ( int k = 0, b = 0; b < iCheckpoints; ++b ) {
				int iEnd = (b + 1) * XUI_CHART_PIE_BLOCK_SIZE;
				for ( ; k < iEnd; ++k ) {
					double fWeight = pNew[pPieItems != NULL ? pPieItems[k] : k].value / fPieMax;
					fBefore += fWeight;
					fAngle = __xuiChartPieAdvanceAngle(fAngle, fWeight, fPieTotal);
				}
				pPieCheckpoints[b] = (xui_chart_pie_checkpoint_t){fBefore, fAngle};
			}
		}
	}
	xui_chart_accessible_selection_t tBefore = __xuiChartAccessibleSelection(pData);
	if ( iCount > pSeries->iCount ) {
		iRet = __xuiChartAccessibleAppend(pData, iSeries, iCount);
		if ( iRet != XUI_OK ) {
			xrtFree(pPieCheckpoints);
			xrtFree(pPieItems);
			__xuiChartFreePoints(pNew, iCount);
			return iRet;
		}
	} else if ( iCount < pSeries->iCount ) {
#if defined(_WIN32)
		/* Gaps within this per-series interval contain only previously retired IDs. */
		iFirstRetired = __xuiChartAccessiblePointId(pSeries, iCount);
		iLastRetired = __xuiChartAccessiblePointId(pSeries, pSeries->iCount - 1);
#endif
		__xuiChartAccessibleTruncate(pSeries, iCount);
		pContext = xuiWidgetGetContext(pWidget);
		xuiInternalOperationEnter(pContext);
	}
	__xuiChartClearSeriesLod(pSeries);
	__xuiChartFreePoints(pSeries->pPoints, pSeries->iCount);
	xrtFree(pSeries->pPiePositiveItems);
	xrtFree(pSeries->pPieCheckpoints);
	pSeries->pPiePositiveItems = pPieItems;
	pSeries->iPiePositiveCount = iPieCount;
	pSeries->fPieMax = fPieMax;
	pSeries->fPieTotal = fPieTotal;
	pSeries->pPieCheckpoints = pPieCheckpoints;
	pSeries->pPoints = pNew;
	pSeries->iCount = iCount;
	pSeries->bXOrdered = bXOrdered;
	pSeries->bXReverses = !bXOrdered && !bDescending;
	pData->bDataRangeValid = 0;
	if ( pSeries->bVisible ) pData->tHover = (xui_chart_hit_t){0};
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	__xuiChartStartAnimation(pData);
	iRet = __xuiChartInvalidateAndSyncFocus(pWidget, pData,
		XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER, 1, &tBefore);
	if ( pContext != NULL ) {
#if defined(_WIN32)
		if ( xuiInternalWidgetIsValid(pWidget) )
			xuiInternalNativeAccessibilityRetireVirtualNodes(pWidget, iFirstRetired, iLastRetired);
#endif
		xuiInternalOperationLeave(pContext);
	}
	return iRet;
}

XUI_API int xuiChartSetSeriesColor(xui_widget pWidget, int iSeries, uint32_t iColor)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	if ( (pData == NULL) || (iSeries < 0) || (iSeries >= pData->iSeriesCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->arrSeries[iSeries].iColor == iColor ) return XUI_OK;
	pData->arrSeries[iSeries].iColor = iColor;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API uint32_t xuiChartGetSeriesColor(xui_widget pWidget, int iSeries)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	if ( (pData == NULL) || (iSeries < 0) || (iSeries >= pData->iSeriesCount) ) return 0;
	return pData->arrSeries[iSeries].iColor;
}

XUI_API int xuiChartSetSeriesAreaFill(xui_widget pWidget, int iSeries, int bEnabled, uint32_t iColor)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	xui_chart_series_t* pSeries;
	uint32_t iAreaColor;
	int bAreaFill;

	if ( (pData == NULL) || (iSeries < 0) || (iSeries >= pData->iSeriesCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	pSeries = &pData->arrSeries[iSeries];
	if ( pSeries->iType != XUI_CHART_SERIES_LINE ) return XUI_ERROR_UNSUPPORTED;
	bAreaFill = bEnabled ? 1 : 0;
	iAreaColor = (iColor != 0u) ? iColor : __xuiChartColorWithAlphaScale(pSeries->iColor, 0.18f);
	if ( pSeries->bAreaFill == bAreaFill && pSeries->iAreaColor == iAreaColor ) return XUI_OK;
	pSeries->bAreaFill = bAreaFill;
	pSeries->iAreaColor = iAreaColor;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiChartGetSeriesAreaFill(xui_widget pWidget, int iSeries, uint32_t* pColor)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	xui_chart_series_t* pSeries;

	if ( (pData == NULL) || (iSeries < 0) || (iSeries >= pData->iSeriesCount) ) return 0;
	pSeries = &pData->arrSeries[iSeries];
	if ( pSeries->iType != XUI_CHART_SERIES_LINE ) return 0;
	if ( pColor != NULL ) {
		*pColor = pSeries->iAreaColor;
	}
	return pSeries->bAreaFill ? 1 : 0;
}

XUI_API int xuiChartSetSeriesSmooth(xui_widget pWidget, int iSeries, int bSmooth)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	xui_chart_series_t* pSeries;

	if ( (pData == NULL) || (iSeries < 0) || (iSeries >= pData->iSeriesCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	pSeries = &pData->arrSeries[iSeries];
	if ( pSeries->iType != XUI_CHART_SERIES_LINE ) return XUI_ERROR_UNSUPPORTED;
	bSmooth = bSmooth ? 1 : 0;
	if ( pSeries->bSmooth == bSmooth ) return XUI_OK;
	pSeries->bSmooth = bSmooth;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiChartGetSeriesSmooth(xui_widget pWidget, int iSeries)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	if ( (pData == NULL) || (iSeries < 0) || (iSeries >= pData->iSeriesCount) ) return 0;
	if ( pData->arrSeries[iSeries].iType != XUI_CHART_SERIES_LINE ) return 0;
	return pData->arrSeries[iSeries].bSmooth ? 1 : 0;
}

XUI_API int xuiChartSetSeriesDash(xui_widget pWidget, int iSeries, const float* pDashPattern, int iDashCount)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	xui_chart_series_t* pSeries;
	int i;

	if ( (pData == NULL) || (iSeries < 0) || (iSeries >= pData->iSeriesCount) ||
	     (pDashPattern == NULL) || (iDashCount <= 0) || (iDashCount > XUI_CHART_DASH_CAPACITY) ) return XUI_ERROR_INVALID_ARGUMENT;
	pSeries = &pData->arrSeries[iSeries];
	if ( pSeries->iType != XUI_CHART_SERIES_LINE ) return XUI_ERROR_UNSUPPORTED;
	for ( i = 0; i < iDashCount; i++ ) {
		if ( !isfinite(pDashPattern[i]) || pDashPattern[i] <= 0.0f ) return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pSeries->iDashCount == iDashCount &&
	     memcmp(pSeries->arrDash, pDashPattern, sizeof(float) * (size_t)iDashCount) == 0 ) return XUI_OK;
	memcpy(pSeries->arrDash, pDashPattern, sizeof(float) * (size_t)iDashCount);
	pSeries->iDashCount = iDashCount;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiChartClearSeriesDash(xui_widget pWidget, int iSeries)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	xui_chart_series_t* pSeries;

	if ( (pData == NULL) || (iSeries < 0) || (iSeries >= pData->iSeriesCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	pSeries = &pData->arrSeries[iSeries];
	if ( pSeries->iType != XUI_CHART_SERIES_LINE ) return XUI_ERROR_UNSUPPORTED;
	if ( pSeries->iDashCount == 0 ) return XUI_OK;
	pSeries->iDashCount = 0;
	memset(pSeries->arrDash, 0, sizeof(pSeries->arrDash));
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiChartGetSeriesDash(xui_widget pWidget, int iSeries, float* pDashPattern, int iCapacity)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	xui_chart_series_t* pSeries;
	int i;

	if ( (pData == NULL) || (iSeries < 0) || (iSeries >= pData->iSeriesCount) ) return 0;
	pSeries = &pData->arrSeries[iSeries];
	if ( pSeries->iType != XUI_CHART_SERIES_LINE ) return 0;
	if ( (pDashPattern != NULL) && (iCapacity > 0) ) {
		for ( i = 0; (i < pSeries->iDashCount) && (i < iCapacity); i++ ) {
			pDashPattern[i] = pSeries->arrDash[i];
		}
	}
	return pSeries->iDashCount;
}

XUI_API int xuiChartSetSeriesVisible(xui_widget pWidget, int iSeries, int bVisible)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	if ( (pData == NULL) || (iSeries < 0) || (iSeries >= pData->iSeriesCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	bVisible = bVisible ? 1 : 0;
	if ( pData->arrSeries[iSeries].bVisible == bVisible ) return XUI_OK;
	xui_chart_accessible_selection_t tBefore = __xuiChartAccessibleSelection(pData);
	pData->arrSeries[iSeries].bVisible = bVisible;
	pData->bDataRangeValid = 0;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
	__xuiChartStartAnimation(pData);
	return __xuiChartInvalidateAndSyncFocus(pWidget, pData,
		XUI_CHART_DIRTY_STATIC | XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER, 1, &tBefore);
}

XUI_API int xuiChartGetSeriesVisible(xui_widget pWidget, int iSeries)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	if ( (pData == NULL) || (iSeries < 0) || (iSeries >= pData->iSeriesCount) ) return 0;
	return pData->arrSeries[iSeries].bVisible;
}

XUI_API int xuiChartSetSeriesSymbol(xui_widget pWidget, int iSeries, int iSymbol)
{
	xui_chart_data_t* pData;
	if ( !__xuiChartSymbolValid(iSymbol) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiChartGetData(pWidget);
	if ( (pData == NULL) || (iSeries < 0) || (iSeries >= pData->iSeriesCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->arrSeries[iSeries].iSymbol == iSymbol ) return XUI_OK;
	pData->arrSeries[iSeries].iSymbol = iSymbol;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiChartGetSeriesSymbol(xui_widget pWidget, int iSeries)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	if ( (pData == NULL) || (iSeries < 0) || (iSeries >= pData->iSeriesCount) ) return 0;
	return pData->arrSeries[iSeries].iSymbol;
}

XUI_API int xuiChartSetSeriesSymbolSize(xui_widget pWidget, int iSeries, float fSize)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	if ( (pData == NULL) || (iSeries < 0) || (iSeries >= pData->iSeriesCount) ||
	     !isfinite(fSize) || (fSize <= 0.0f) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->arrSeries[iSeries].fSymbolSize == fSize ) return XUI_OK;
	pData->arrSeries[iSeries].fSymbolSize = fSize;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API float xuiChartGetSeriesSymbolSize(xui_widget pWidget, int iSeries)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	if ( (pData == NULL) || (iSeries < 0) || (iSeries >= pData->iSeriesCount) ) return 0.0f;
	return pData->arrSeries[iSeries].fSymbolSize;
}

XUI_API int xuiChartSetSeriesValueRadius(xui_widget pWidget, int iSeries, float fMinSize, float fMaxSize)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	xui_chart_series_t* pSeries;
	if ( (pData == NULL) || (iSeries < 0) || (iSeries >= pData->iSeriesCount) ||
	     !isfinite(fMinSize) || !isfinite(fMaxSize) || (fMinSize <= 0.0f) ||
	     (fMaxSize <= 0.0f) || (fMaxSize < fMinSize) ) return XUI_ERROR_INVALID_ARGUMENT;
	pSeries = &pData->arrSeries[iSeries];
	if ( pSeries->iType != XUI_CHART_SERIES_SCATTER ) return XUI_ERROR_UNSUPPORTED;
	if ( pSeries->bValueRadius && pSeries->fValueRadiusMin == fMinSize &&
	     pSeries->fValueRadiusMax == fMaxSize ) return XUI_OK;
	pSeries->bValueRadius = 1;
	pSeries->fValueRadiusMin = fMinSize;
	pSeries->fValueRadiusMax = fMaxSize;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiChartClearSeriesValueRadius(xui_widget pWidget, int iSeries)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	xui_chart_series_t* pSeries;
	if ( (pData == NULL) || (iSeries < 0) || (iSeries >= pData->iSeriesCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	pSeries = &pData->arrSeries[iSeries];
	if ( pSeries->iType != XUI_CHART_SERIES_SCATTER ) return XUI_ERROR_UNSUPPORTED;
	if ( !pSeries->bValueRadius ) return XUI_OK;
	pSeries->bValueRadius = 0;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiChartGetSeriesValueRadius(xui_widget pWidget, int iSeries, float* pMinSize, float* pMaxSize)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	xui_chart_series_t* pSeries;
	if ( (pData == NULL) || (iSeries < 0) || (iSeries >= pData->iSeriesCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	pSeries = &pData->arrSeries[iSeries];
	if ( pSeries->iType != XUI_CHART_SERIES_SCATTER ) return XUI_ERROR_UNSUPPORTED;
	if ( pMinSize != NULL ) *pMinSize = pSeries->fValueRadiusMin;
	if ( pMaxSize != NULL ) *pMaxSize = pSeries->fValueRadiusMax;
	return pSeries->bValueRadius ? 1 : 0;
}

XUI_API int xuiChartSetSeriesValueColor(xui_widget pWidget, int iSeries, uint32_t iMinColor, uint32_t iMaxColor)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	xui_chart_series_t* pSeries;
	if ( (pData == NULL) || (iSeries < 0) || (iSeries >= pData->iSeriesCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	pSeries = &pData->arrSeries[iSeries];
	if ( pSeries->iType != XUI_CHART_SERIES_SCATTER ) return XUI_ERROR_UNSUPPORTED;
	if ( pSeries->bValueColor && pSeries->iValueColorMin == iMinColor &&
	     pSeries->iValueColorMax == iMaxColor ) return XUI_OK;
	pSeries->bValueColor = 1;
	pSeries->iValueColorMin = iMinColor;
	pSeries->iValueColorMax = iMaxColor;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiChartClearSeriesValueColor(xui_widget pWidget, int iSeries)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	xui_chart_series_t* pSeries;
	if ( (pData == NULL) || (iSeries < 0) || (iSeries >= pData->iSeriesCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	pSeries = &pData->arrSeries[iSeries];
	if ( pSeries->iType != XUI_CHART_SERIES_SCATTER ) return XUI_ERROR_UNSUPPORTED;
	if ( !pSeries->bValueColor ) return XUI_OK;
	pSeries->bValueColor = 0;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiChartGetSeriesValueColor(xui_widget pWidget, int iSeries, uint32_t* pMinColor, uint32_t* pMaxColor)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	xui_chart_series_t* pSeries;
	if ( (pData == NULL) || (iSeries < 0) || (iSeries >= pData->iSeriesCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	pSeries = &pData->arrSeries[iSeries];
	if ( pSeries->iType != XUI_CHART_SERIES_SCATTER ) return XUI_ERROR_UNSUPPORTED;
	if ( pMinColor != NULL ) *pMinColor = pSeries->iValueColorMin;
	if ( pMaxColor != NULL ) *pMaxColor = pSeries->iValueColorMax;
	return pSeries->bValueColor ? 1 : 0;
}

XUI_API int xuiChartSetPieMode(xui_widget pWidget, int iMode)
{
	xui_chart_data_t* pData;
	if ( !__xuiChartPieModeValid(iMode) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiChartGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iPieMode == iMode ) return XUI_OK;
	pData->iPieMode = iMode;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiChartGetPieMode(xui_widget pWidget)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	return (pData != NULL) ? pData->iPieMode : 0;
}

XUI_API int xuiChartSetPieInnerRadius(xui_widget pWidget, float fRate)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	if ( (pData == NULL) || !isfinite(fRate) || (fRate < 0.0f) || (fRate >= 1.0f) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->fPieInnerRadius == fRate ) return XUI_OK;
	pData->fPieInnerRadius = fRate;
	return __xuiChartInvalidate(pWidget, pData, XUI_CHART_DIRTY_PLOT | XUI_CHART_DIRTY_OVERLAY, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API float xuiChartGetPieInnerRadius(xui_widget pWidget)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	return (pData != NULL) ? pData->fPieInnerRadius : 0.0f;
}

XUI_API xui_rect_t xuiChartGetPlotRect(xui_widget pWidget)
{
	xui_chart_data_t* pData = __xuiChartGetData(pWidget);
	xui_rect_t tRect;
	memset(&tRect, 0, sizeof(tRect));
	if ( pData == NULL ) return tRect;
	__xuiChartComputeRanges(pData);
	pData->tPlotRect = __xuiChartComputePlotRect(pWidget, pData);
	return pData->tPlotRect;
}

XUI_API int xuiChartDataToPixel(xui_widget pWidget, double fX, double fY, xui_vec2_t* pPoint)
{
	xui_chart_data_t* pData;

	if ( pPoint == NULL || !isfinite(fX) || !isfinite(fY) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiChartGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiChartComputeRanges(pData);
	pData->tPlotRect = __xuiChartComputePlotRect(pWidget, pData);
	pPoint->fX = __xuiChartMapX(pData, fX);
	pPoint->fY = __xuiChartMapY(pData, fY);
	return XUI_OK;
}

XUI_API int xuiChartPixelToData(xui_widget pWidget, float fX, float fY, double* pDataX, double* pDataY)
{
	xui_chart_data_t* pData;

	if ( (pDataX == NULL) || (pDataY == NULL) || !isfinite(fX) || !isfinite(fY) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiChartGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !isfinite(fX) || !isfinite(fY) ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiChartComputeRanges(pData);
	pData->tPlotRect = __xuiChartComputePlotRect(pWidget, pData);
	*pDataX = __xuiChartUnmapX(pData, fX);
	*pDataY = __xuiChartUnmapY(pData, fY);
	return XUI_OK;
}

XUI_API int xuiChartHitTest(xui_widget pWidget, float fX, float fY, xui_chart_hit_t* pHit)
{
	xui_chart_data_t* pData;
	xui_rect_t tContent;
	xui_rect_t tPlot;

	if ( !isfinite(fX) || !isfinite(fY) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiChartGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pHit != NULL ) {
		memset(pHit, 0, sizeof(*pHit));
		pHit->iSize = sizeof(*pHit);
	}
	tPlot = __xuiChartComputePlotRect(pWidget, pData);
	pData->tPlotRect = tPlot;
	tContent = __xuiChartContentRect(pWidget);
	if ( __xuiChartHitLegend(pData, tContent, fX, fY, pHit) ) return XUI_OK;
	/* Reject axis margins, but keep the exact edges where range endpoints map. */
	if ( tPlot.fW <= 0.0f || tPlot.fH <= 0.0f || fX < tPlot.fX || fX > tPlot.fX + tPlot.fW ||
	     fY < tPlot.fY || fY > tPlot.fY + tPlot.fH ) return XUI_OK;
	__xuiChartComputeRanges(pData);
	xui_rect_t tWorld = xuiWidgetGetWorldRect(pWidget);
	xui_rect_t tPointClip = xuiInternalWidgetVisibleWorldRect(pWidget, tWorld);
	tPointClip.fX -= tWorld.fX;
	tPointClip.fY -= tWorld.fY;
	tPointClip = __xuiChartIntersectRect(tPlot, tPointClip);
	(void)__xuiChartHitSeries(pData, tPointClip, fX, fY, pHit);
	return XUI_OK;
}

#endif
