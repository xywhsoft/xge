#include "xui.h"
#include "xui_test_recorder.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_step_bar_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

static xui_draw_circle_stroke_proc g_onCircleStroke;
static xui_draw_line_proc g_onDrawLine;
static xui_draw_text_proc g_onDrawText;
static xui_draw_rect_fill_proc g_onDrawRectFill;
static int g_bFailCircleStroke;
static int g_iErrorCount;
static int g_iLastError;
static int g_iLastErrorStage;
static xui_widget g_pLastErrorWidget;

#define XUI_TEST_STEP_LINK_COLOR XUI_COLOR_RGBA(147, 82, 213, 255)
#define XUI_TEST_STEP_PADDING_BACKGROUND XUI_COLOR_RGBA(33, 77, 123, 255)
static int g_iStepLinkCalls;
static int g_iStepLinksWithoutGap;
static xui_rect_t g_tPaddingBackground;

static const char* const g_arrSlotTitles[2][3] = {
	{"H0 long first title", "H1 long middle title", "H2 long last title"},
	{"V0 long first title", "V1 long middle title", "V2 long last title"}
};
static struct {
	xui_rect_t tRect;
	uint32_t iFlags;
	int iCount;
} g_arrSlotDraws[2][3];

static void __xuiStepBarTestError(xui_context pContext, const xui_error_info_t* pError, void* pUser)
{
	(void)pContext;
	(void)pUser;
	if ( pError == NULL ) return;
	g_iErrorCount++;
	g_iLastError = pError->iCode;
	g_iLastErrorStage = pError->iStage;
	g_pLastErrorWidget = pError->pWidget;
}

static int __xuiStepBarTestCircleStroke(xui_test_hooks hooks, xui_draw_context pDraw,
	float fX, float fY, float fRadius, float fWidth, uint32_t iColor)
{
	if ( g_bFailCircleStroke ) {
		g_bFailCircleStroke = 0;
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	return g_onCircleStroke(hooks, pDraw, fX, fY, fRadius, fWidth, iColor);
}

static int __xuiStepBarTestDrawLine(xui_test_hooks hooks, xui_draw_context pDraw,
	float fX0, float fY0, float fX1, float fY1, float fWidth, uint32_t iColor)
{
	if ( iColor == XUI_TEST_STEP_LINK_COLOR ) {
		g_iStepLinkCalls++;
		if ( fX1 <= fX0 && fY1 <= fY0 ) g_iStepLinksWithoutGap++;
	}
	return g_onDrawLine(hooks, pDraw, fX0, fY0, fX1, fY1, fWidth, iColor);
}

static int __xuiStepBarTestDrawRectFill(xui_test_hooks hooks, xui_draw_context pDraw,
	xui_rect_t tRect, uint32_t iColor)
{
	if ( iColor == XUI_TEST_STEP_PADDING_BACKGROUND ) g_tPaddingBackground = tRect;
	return g_onDrawRectFill(hooks, pDraw, tRect, iColor);
}

static int __xuiStepBarTestDrawText(xui_test_hooks hooks, xui_draw_context pDraw,
	const xui_text_item_t* pText, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags)
{
	const char* sText = pText->sText;

	if ( sText != NULL && (sText[0] == 'H' || sText[0] == 'V') &&
	     sText[1] >= '0' && sText[1] <= '2' ) {
		int iAxis = (sText[0] == 'V');
		int iStep = sText[1] - '0';
		if ( strcmp(sText, g_arrSlotTitles[iAxis][iStep]) == 0 ) {
			g_arrSlotDraws[iAxis][iStep].tRect = tRect;
			g_arrSlotDraws[iAxis][iStep].iFlags = iFlags;
			g_arrSlotDraws[iAxis][iStep].iCount++;
		}
	}
	return g_onDrawText(hooks, pDraw, pText, tRect, iColor, iFlags);
}

static int __xuiStepBarTestDotSlots(xui_context pContext, xui_widget pDot, xui_widget pVertical)
{
	xui_widget arrBars[2] = {pDot, pVertical};
	int iFailed = 0;
	int iAxis;
	int i;

	XUI_TEST_CHECK(xuiWidgetSetRect(pDot, (xui_rect_t){20, 80, 185, 76}) == XUI_OK &&
		xuiWidgetSetRect(pVertical, (xui_rect_t){20, 170, 180, 64}) == XUI_OK,
		"set slot regression bounds");
	XUI_TEST_CHECK(xuiStepBarSetMetrics(pDot, 0.0f, 11.0f, 0.0f) == XUI_OK &&
		xuiStepBarSetMetrics(pVertical, 0.0f, 4.0f, 0.0f) == XUI_OK,
		"set slot regression dot radii");
	for ( iAxis = 0; iAxis < 2; iAxis++ ) {
		XUI_TEST_CHECK(xuiStepBarSetSteps(arrBars[iAxis], g_arrSlotTitles[iAxis], 3) == XUI_OK,
			"set long slot regression titles");
	}
	memset(g_arrSlotDraws, 0, sizeof(g_arrSlotDraws));
	XUI_TEST_CHECK(xuiLayout(pContext) == XUI_OK && xuiRenderPrepare(pContext) == XUI_OK,
		"draw slot regression titles");
	for ( iAxis = 0; iAxis < 2; iAxis++ ) {
		int iPrevStepEnd = 0;
		int iPrevTextEnd = 0;
		int iExtent = (iAxis != 0) ? 64 : 185;

		for ( i = 0; i < 3; i++ ) {
			xui_rect_t tStep = xuiStepBarGetStepRect(arrBars[iAxis], i);
			xui_rect_t tText = g_arrSlotDraws[iAxis][i].tRect;
			int iStepStart = (iAxis != 0) ? tStep.fY : tStep.fX;
			int iStepEnd = iStepStart + ((iAxis != 0) ? tStep.fH : tStep.fW);
			int iTextStart = (iAxis != 0) ? tText.fY : tText.fX;
			int iTextEnd = iTextStart + ((iAxis != 0) ? tText.fH : tText.fW);

			XUI_TEST_CHECK(g_arrSlotDraws[iAxis][i].iCount == 1 &&
				(g_arrSlotDraws[iAxis][i].iFlags & XUI_TEXT_CLIP) != 0u &&
				iTextStart >= iStepStart && iTextEnd <= iStepEnd && iTextStart < iTextEnd,
				"title draws exactly once and clips inside the queried step");
			XUI_TEST_CHECK(iStepStart >= 0 && iStepEnd <= iExtent &&
				(i != 0 || iStepStart == 0), "slot stays within the content");
			if ( iStepStart < iPrevStepEnd || iTextStart < iPrevTextEnd ) {
				printf("%s dot slot %d overlaps: step %d < %d, text %d < %d\n",
					iAxis != 0 ? "vertical" : "horizontal", i, iStepStart,
					iPrevStepEnd, iTextStart, iPrevTextEnd);
				iFailed = 1;
			}
			iPrevStepEnd = iStepEnd;
			iPrevTextEnd = iTextEnd;
		}
		if ( iPrevStepEnd != iExtent ) {
			printf("%s dot last slot ends at %d instead of %d\n",
				iAxis != 0 ? "vertical" : "horizontal", iPrevStepEnd, iExtent);
			iFailed = 1;
		}
	}

cleanup:
	return !iFailed;
}

static int __xuiStepBarTestDotGeometry(xui_widget pWidget, int bVertical)
{
	static const int arrExtents[] = {0, 1, 2, 3, 7, 17, 20, 63, 64, 65, 101, 185, 253, 460};
	static const int arrCounts[] = {0, 1, 2, 3, 7, XUI_STEP_BAR_MAX_STEPS};
	static const float arrRadii[] = {0.25f, 4.0f, 11.0f, 100.0f};
	const xui_thickness_t tPadding = {3, 5, 7, 9};
	int iFailed = 0;
	size_t e;
	size_t n;
	size_t r;

	XUI_TEST_CHECK(xuiWidgetSetPadding(pWidget, tPadding) == XUI_OK, "dot matrix padding");
	for ( e = 0; e < sizeof(arrExtents) / sizeof(arrExtents[0]); e++ ) {
		int iExtent = arrExtents[e];
		xui_rect_t tBounds = bVertical ? (xui_rect_t){20, 170, 38, iExtent + 14} :
			(xui_rect_t){20, 80, iExtent + 10, 42};
		xui_rect_t tContent;
		int iStart;
		XUI_TEST_CHECK(xuiWidgetSetRect(pWidget, tBounds) == XUI_OK, "dot matrix bounds");
		tContent = xuiWidgetGetContentRect(pWidget);
		iStart = bVertical ? tContent.fY : tContent.fX;
		XUI_TEST_CHECK(iStart > 0 && iExtent == (bVertical ? tContent.fH : tContent.fW),
			"dot matrix has non-zero content origin and the requested extent");
		for ( n = 0; n < sizeof(arrCounts) / sizeof(arrCounts[0]); n++ ) {
			XUI_TEST_CHECK(xuiStepBarSetSteps(pWidget, NULL, arrCounts[n]) == XUI_OK, "dot matrix count");
			for ( r = 0; r < sizeof(arrRadii) / sizeof(arrRadii[0]); r++ ) {
				int iPrev = iStart;
				int i;
				XUI_TEST_CHECK(xuiStepBarSetMetrics(pWidget, 0.0f, arrRadii[r], 0.0f) == XUI_OK,
					"dot matrix radius");
				for ( i = 0; i < arrCounts[n]; i++ ) {
					xui_rect_t tStep = xuiStepBarGetStepRect(pWidget, i);
					int iStepStart = bVertical ? tStep.fY : tStep.fX;
					int iLength = bVertical ? tStep.fH : tStep.fW;
					if ( iExtent == 0 ) {
						XUI_TEST_CHECK(tStep.fW == 0 && tStep.fH == 0, "empty content has no step geometry");
						continue;
					}
					XUI_TEST_CHECK(iStepStart >= iPrev && iLength >= 0 &&
						iLength <= (bVertical ? 56 : 152) && iStepStart + iLength <= iStart + iExtent,
						"dot matrix slots are ordered, capped and inside content");
					iPrev = iStepStart + iLength;
				}
			}
			XUI_TEST_CHECK(xuiStepBarGetStepRect(pWidget, arrCounts[n]).fW == 0 &&
				xuiStepBarGetIndicatorRect(pWidget, -1).fH == 0, "invalid indices have no geometry");
		}
	}

cleanup:
	return !iFailed;
}

static int __xuiStepBarTestPassiveState(xui_context pContext, xui_widget pRoot, xui_widget pWidget)
{
	xui_accessible_node_t tNode = {.iSize = sizeof(tNode)};
	char sTitle[260];
	int iFailed = 0;
	int iChanges = xuiStepBarGetChangeCount(pWidget);
	int iCurrent = xuiStepBarGetCurrent(pWidget);

	XUI_TEST_CHECK(xuiWidgetGetAccessibleNodeCount(pWidget) == 1 &&
		xuiWidgetGetAccessibleNode(pWidget, 0, &tNode) == XUI_OK && tNode.iActions == 0u &&
		!xuiWidgetGetFocusable(pWidget) && !xuiWidgetGetTabStop(pWidget), "passive progress node");
	XUI_TEST_CHECK(xuiWidgetSetAccessibleNumberValue(pWidget, tNode.iId, 1.0) == XUI_ERROR_UNSUPPORTED,
		"accessibility cannot change progress");
	XUI_TEST_CHECK(xuiInputPointerDown(pContext, 30, 90, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiInputPointerUp(pContext, 30, 90, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiInputKeyDown(pContext, XUI_KEY_TAB, 0) == XUI_OK && xuiGetFocusWidget(pContext) != pWidget &&
		xuiStepBarGetChangeCount(pWidget) == iChanges && xuiStepBarGetCurrent(pWidget) == iCurrent,
		"pointer and Tab do not focus or modify progress");
	XUI_TEST_CHECK(xuiWidgetSetEnabled(pRoot, 0) == XUI_OK &&
		xuiWidgetGetAccessibleNode(pWidget, 0, &tNode) == XUI_OK &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_DISABLED) != 0u, "progress inherits disabled state");
	XUI_TEST_CHECK(xuiWidgetSetEnabled(pRoot, 1) == XUI_OK, "restore root enabled state");

	XUI_TEST_CHECK(xuiStepBarSetSteps(pWidget, NULL, 0) == XUI_OK &&
		xuiWidgetGetAccessibleNode(pWidget, 0, &tNode) == XUI_OK &&
		tNode.tRange.iSize == 0 && tNode.sValue == NULL, "empty progress has no value or range");
	memset(sTitle, 'x', sizeof(sTitle));
	memcpy(sTitle + 250, "\xe4\xb8\xad", 3);
	sTitle[sizeof(sTitle) - 1] = '\0';
	XUI_TEST_CHECK(xuiStepBarSetSteps(pWidget, NULL, 1) == XUI_OK &&
		xuiStepBarSetTitle(pWidget, 0, sTitle) == XUI_OK, "set mutable UTF-8 title");
	sTitle[0] = 'z';
	XUI_TEST_CHECK(xuiStepBarGetTitle(pWidget, 0)[0] == 'x' &&
		xuiWidgetGetAccessibleNode(pWidget, 0, &tNode) == XUI_OK && tNode.sValue != NULL &&
		strncmp(tNode.sValue, "1/1 xxx", 7u) == 0 && strlen(tNode.sValue) == 254u &&
		tNode.sValue[253] == 'x', "title is copied and the accessible value does not end in partial UTF-8");

cleanup:
	return !iFailed;
}

static int __xuiStepBarTestClippedState(xui_context pContext, xui_widget pRoot)
{
	xui_accessible_node_t tNode = {.iSize = sizeof(tNode)};
	xui_step_bar_desc_t tDesc = {.iSize = sizeof(tDesc), .iStepCount = 3, .iCurrent = 1};
	xui_widget pClip = NULL;
	xui_widget pBar = NULL;
	int iChanges;
	int iFailed = 0;

	XUI_TEST_CHECK(xuiWidgetCreate(pContext, &pClip) == XUI_OK &&
		xuiWidgetSetRect(pClip, (xui_rect_t){300, 180, 80, 60}) == XUI_OK &&
		xuiWidgetSetOverflow(pClip, XUI_OVERFLOW_HIDDEN) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pClip) == XUI_OK &&
		xuiStepBarCreate(pContext, &pBar, &tDesc) == XUI_OK &&
		xuiWidgetAddChild(pClip, pBar) == XUI_OK &&
		xuiWidgetSetAccessibleName(pBar, "Setup progress") == XUI_OK &&
		xuiWidgetSetRect(pBar, (xui_rect_t){60, 4, 50, 32}) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK, "set up partially clipped progress");
	iChanges = xuiStepBarGetChangeCount(pBar);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pBar, 0, &tNode) == XUI_OK &&
		tNode.iRole == XUI_ACCESSIBLE_ROLE_PROGRESS && tNode.iActions == 0u &&
		(tNode.iState & (XUI_ACCESSIBLE_STATE_READONLY | XUI_ACCESSIBLE_STATE_OFFSCREEN)) ==
			XUI_ACCESSIBLE_STATE_READONLY && tNode.sName != NULL &&
		strcmp(tNode.sName, "Setup progress") == 0 && tNode.sValue != NULL &&
		strcmp(tNode.sValue, "2/3") == 0, "partially visible progress stays readable and passive");
	if ( tNode.tBounds.fX != 360 || tNode.tBounds.fY != 184 ||
	     tNode.tBounds.fW != 20 || tNode.tBounds.fH != 32 ) {
		printf("partially clipped progress reports bounds %d,%d %dx%d; expected 360,184 20x32\n",
			tNode.tBounds.fX, tNode.tBounds.fY, tNode.tBounds.fW, tNode.tBounds.fH);
		iFailed = 1;
	}
	XUI_TEST_CHECK(xuiHitTest(pContext, 365, 190, 0) == pBar &&
		xuiHitTest(pContext, 395, 190, 0) != pBar &&
		xuiInputPointerDown(pContext, 365, 190, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiInputPointerUp(pContext, 395, 190, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiInputKeyDown(pContext, XUI_KEY_SPACE, 0) == XUI_OK &&
		xuiInputKeyUp(pContext, XUI_KEY_SPACE, 0) == XUI_OK &&
		xuiInputKeyDown(pContext, XUI_KEY_ENTER, 0) == XUI_OK &&
		xuiInputKeyUp(pContext, XUI_KEY_ENTER, 0) == XUI_OK &&
		xuiGetFocusWidget(pContext) != pBar && xuiStepBarGetCurrent(pBar) == 1 &&
		xuiStepBarGetChangeCount(pBar) == iChanges &&
		xuiWidgetPerformAccessibleAction(pBar, tNode.iId, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL) ==
			XUI_ERROR_UNSUPPORTED, "partial clip does not make progress activatable");
	XUI_TEST_CHECK(xuiWidgetSetEnabled(pClip, 0) == XUI_OK &&
		xuiHitTest(pContext, 365, 190, 0) != pBar &&
		xuiWidgetGetAccessibleNode(pBar, 0, &tNode) == XUI_OK &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_DISABLED) != 0u && tNode.iActions == 0u &&
		xuiWidgetSetEnabled(pClip, 1) == XUI_OK, "clipped progress honors ancestor disabled state");
	XUI_TEST_CHECK(xuiWidgetSetRect(pBar, (xui_rect_t){80, 4, 50, 32}) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK && xuiHitTest(pContext, 385, 190, 0) != pBar &&
		xuiWidgetGetAccessibleNode(pBar, 0, &tNode) == XUI_OK, "query fully clipped progress");
	if ( (tNode.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) == 0u ||
	     (tNode.tBounds.fW > 0 && tNode.tBounds.fH > 0) ) {
		printf("fully clipped progress reports on-screen bounds %dx%d\n", tNode.tBounds.fW, tNode.tBounds.fH);
		iFailed = 1;
	}
	XUI_TEST_CHECK(xuiWidgetSetRect(pBar, (xui_rect_t){20, 4, 50, 32}) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK && xuiWidgetGetAccessibleNode(pBar, 0, &tNode) == XUI_OK &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) == 0u && tNode.tBounds.fW == 50 &&
		tNode.tRange.fValue == 2.0, "moving back into view restores progress bounds without changing value");

cleanup:
	if ( pBar != NULL ) (void)xuiWidgetDestroyChecked(pBar);
	if ( pClip != NULL ) (void)xuiWidgetDestroyChecked(pClip);
	return !iFailed;
}

static int __xuiStepBarTestDotConnectors(xui_context pContext, xui_widget pRoot)
{
	static const struct {
		int iPrimary, iCross;
		float fRadius;
		int iLinks;
	} arrCases[] = {{48, 0, 100.0f, 0}, {0, 32, 100.0f, 0},
		{48, 32, 100.0f, 0}, {80, 32, 1.0f, 8}, {80, 32, 0.25f, 8},
		{80, 3, 11.0f, 8}, {80, 4, 11.0f, 8}, {80, 5, 11.0f, 8}, {80, 7, 11.0f, 8}};
	xui_step_bar_desc_t tDesc = {.iSize = sizeof(tDesc), .iStepCount = XUI_STEP_BAR_MAX_STEPS,
		.iCurrent = 7, .iLineColor = XUI_TEST_STEP_LINK_COLOR,
		.iBackgroundColor = XUI_COLOR_RGBA(225, 235, 245, 255)};
	xui_widget pBar = NULL;
	int iFailed = 0;
	int bVertical;
	size_t i;

	XUI_TEST_CHECK(xuiStepBarCreate(pContext, &pBar, &tDesc) == XUI_OK &&
		xuiWidgetSetPadding(pBar, (xui_thickness_t){3, 5, 7, 9}) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pBar) == XUI_OK, "set up padded max-count step bar");
	for ( bVertical = 0; bVertical <= 1; bVertical++ ) {
		XUI_TEST_CHECK(xuiStepBarSetStyle(pBar,
			bVertical ? XUI_STEP_BAR_STYLE_VERTICAL : XUI_STEP_BAR_STYLE_DOT) == XUI_OK, "set dot orientation");
		for ( i = 0; i < sizeof(arrCases) / sizeof(arrCases[0]); i++ ) {
			int iW = bVertical ? arrCases[i].iCross : arrCases[i].iPrimary;
			int iH = bVertical ? arrCases[i].iPrimary : arrCases[i].iCross;
			xui_surface pCache;
			xui_rect_t tContent;
			XUI_TEST_CHECK(xuiWidgetSetRect(pBar, (xui_rect_t){300, 180, iW + 10, iH + 14}) == XUI_OK &&
				xuiStepBarSetMetrics(pBar, 0.0f, arrCases[i].fRadius, 0.0f) == XUI_OK &&
				xuiLayout(pContext) == XUI_OK, "arrange constrained padded dots");
			tContent = xuiWidgetGetContentRect(pBar);
			XUI_TEST_CHECK(tContent.fX == 3 && tContent.fY == 5 && tContent.fW == iW && tContent.fH == iH,
				"dot content is inset by padding and has the requested size");
			if ( iW && iH ) {
				for ( int j = 0; j < XUI_STEP_BAR_MAX_STEPS; ++j ) {
					xui_rect_t dot = xuiStepBarGetIndicatorRect(pBar, j);
					XUI_TEST_CHECK(dot.fW > 0 && dot.fW == dot.fH &&
						dot.fX >= tContent.fX && dot.fX + dot.fW <= tContent.fX + iW &&
						dot.fY >= tContent.fY && dot.fY + dot.fH <= tContent.fY + iH,
						"thin padded content retains each dot inside the strip");
				}
			}
			g_iStepLinkCalls = g_iStepLinksWithoutGap = 0;
			XUI_TEST_CHECK(xuiRenderPrepare(pContext) == XUI_OK, "render constrained padded dots");
			pCache = xuiWidgetGetCacheSurface(pBar, 0);
			XUI_TEST_CHECK(pCache != NULL, "padded dot widget retains its cache");
			if ( g_iStepLinkCalls != arrCases[i].iLinks || g_iStepLinksWithoutGap != 0 ||
			     ((xuiTestSurfaceGetDrawCount(pCache) == 0) != (iW == 0 || iH == 0)) ) {
				printf("%s dots with content %dx%d: %d connectors (%d without gap), expected %d; %d draws\n",
					bVertical ? "vertical" : "horizontal", iW, iH, g_iStepLinkCalls,
					g_iStepLinksWithoutGap, arrCases[i].iLinks, xuiTestSurfaceGetDrawCount(pCache));
				iFailed = 1;
			}
		}
	}

cleanup:
	if ( pBar != NULL ) (void)xuiWidgetDestroyChecked(pBar);
	return !iFailed;
}

static int __xuiStepBarTestSameRect(xui_rect_t a, xui_rect_t b)
{
	return a.fX == b.fX && a.fY == b.fY && a.fW == b.fW && a.fH == b.fH;
}

static int __xuiStepBarTestWarmPadding(xui_context pContext, xui_widget pRoot,
	xui_surface pTarget, int iStyle)
{
	const xui_rect_t tOuter = {300, 180, 144, 80};
	const xui_rect_t tBefore = {4, 6, 120, 64};
	const xui_rect_t tAfter = {20, 10, 120, 64};
	xui_rect_i_t tFrame = {0, 0, 520, 320};
	xui_step_bar_desc_t tDesc = {.iSize = sizeof(tDesc), .iStyle = iStyle, .iStepCount = 3,
		.iCurrent = 1, .iBackgroundColor = XUI_TEST_STEP_PADDING_BACKGROUND};
	xui_widget pBar = NULL;
	xui_surface pCache;
	xui_rect_t tPaint, tStep;
	int iDraws, iFailed = 0;

	g_tPaddingBackground = (xui_rect_t){0};
	XUI_TEST_CHECK(xuiStepBarCreate(pContext, &pBar, &tDesc) == XUI_OK &&
		xuiWidgetSetRect(pBar, tOuter) == XUI_OK &&
		xuiWidgetSetPadding(pBar, (xui_thickness_t){4, 6, 20, 10}) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pBar) == XUI_OK && xuiRender(pContext, pTarget, &tFrame, 1) == XUI_OK,
		"warm the padded step bar cache");
	pCache = xuiWidgetGetCacheSurface(pBar, 0);
	XUI_TEST_CHECK(pCache != NULL && __xuiStepBarTestSameRect(tBefore, g_tPaddingBackground) &&
		xuiTestSurfaceGetRectFillColorCount(pCache, XUI_TEST_STEP_PADDING_BACKGROUND) > 0,
		"initial cache paints the inset background");
	tStep = xuiStepBarGetStepRect(pBar, 1);
	iDraws = xuiTestSurfaceGetDrawCount(pCache);
	XUI_TEST_CHECK(xuiRender(pContext, pTarget, &tFrame, 1) == XUI_OK &&
		xuiWidgetGetCacheSurface(pBar, 0) == pCache &&
		xuiTestSurfaceGetDrawCount(pCache) == iDraws, "step bar cache is clean before padding changes");

	XUI_TEST_CHECK(xuiWidgetSetPadding(pBar, (xui_thickness_t){20, 10, 4, 6}) == XUI_OK &&
		xuiRender(pContext, pTarget, &tFrame, 1) == XUI_OK &&
		__xuiStepBarTestSameRect(tOuter, xuiWidgetGetWorldRect(pBar)) &&
		__xuiStepBarTestSameRect(tAfter, xuiWidgetGetContentRect(pBar)),
		"padding moves only the step bar content origin");
	tStep.fX += tAfter.fX - tBefore.fX;
	tStep.fY += tAfter.fY - tBefore.fY;
	XUI_TEST_CHECK(__xuiStepBarTestSameRect(tStep, xuiStepBarGetStepRect(pBar, 1)),
		"queried step translates with the content origin");
	pCache = xuiWidgetGetCacheSurface(pBar, 0);
	XUI_TEST_CHECK(pCache != NULL, "translated step bar cache exists");
	tPaint = g_tPaddingBackground;
	if ( !__xuiStepBarTestSameRect(tPaint, tAfter) ) {
		printf("step bar style %d hot padding: cached background at (%d,%d), expected (%d,%d)\n",
			iStyle, tPaint.fX, tPaint.fY, tAfter.fX, tAfter.fY);
		iFailed = 1;
	}
	iDraws = xuiTestSurfaceGetDrawCount(pCache);
	XUI_TEST_CHECK(xuiRender(pContext, pTarget, &tFrame, 1) == XUI_OK &&
		xuiWidgetGetCacheSurface(pBar, 0) == pCache &&
		xuiTestSurfaceGetDrawCount(pCache) == iDraws, "static translated step bar reuses the cache");

	XUI_TEST_CHECK(xuiWidgetSetPadding(pBar, (xui_thickness_t){140, 10, 4, 6}) == XUI_OK &&
		xuiRender(pContext, pTarget, &tFrame, 1) == XUI_OK &&
		xuiWidgetGetContentRect(pBar).fW == 0 &&
		__xuiStepBarTestSameRect(tOuter, xuiWidgetGetWorldRect(pBar)),
		"padding empties step bar content without resizing its outer rect");
	pCache = xuiWidgetGetCacheSurface(pBar, 0);
	XUI_TEST_CHECK(pCache != NULL && xuiTestSurfaceGetLastColor(pCache) == 0,
		"empty step bar cache ends with a transparent clear, not old paint");

cleanup:
	if ( pBar != NULL ) (void)xuiWidgetDestroyChecked(pBar);
	return !iFailed;
}

int main(void)
{
	xui_test_recorder_t tState;
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pArrow;
	xui_widget pDot;
	xui_widget pVertical;
	xui_widget pInvalid;
	xui_surface pTarget;
	xui_font pFont;
	xui_step_bar_desc_t tDesc;
	xui_step_bar_desc_t tInvalidDesc;
	const char* arrTitles[3];
	const char* arrLongTitle[1];
	const char* sLongTitle;
	const char* sRenderedText;
	xui_rect_t tRect;
	xui_rect_t tNextRect;
	xui_rect_t tLastRect;
	xui_rect_i_t tFullRect;
	xui_vec2_t tMeasured;
	xui_accessible_node_t tAccessible;
	xallocationbudget* pBudget;
	xallocationscope tScope;
	xallocationbudgetinfo tBudgetInfo = {.Size = sizeof(tBudgetInfo)};
	uint32_t iAccessibilityRevision;
	float fBarHeight;
	float fDotRadius;
	float fLineWidth;
	int iFailed;
	int iRet;

	pContext = NULL;
	pRoot = NULL;
	pArrow = NULL;
	pDot = NULL;
	pVertical = NULL;
	pInvalid = NULL;
	pTarget = NULL;
	pFont = NULL;
	pBudget = NULL;
	iFailed = 0;
	xuiTestRecorderInit(&tState);
	g_onCircleStroke = tState.hooks.drawCircleStroke;
	tState.hooks.drawCircleStroke = __xuiStepBarTestCircleStroke;
	g_onDrawLine = tState.hooks.drawLine;
	tState.hooks.drawLine = __xuiStepBarTestDrawLine;
	g_onDrawText = tState.hooks.drawText;
	tState.hooks.drawText = __xuiStepBarTestDrawText;
	g_onDrawRectFill = tState.hooks.drawRectFill;
	tState.hooks.drawRectFill = __xuiStepBarTestDrawRectFill;

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && pContext != NULL, "context create");
	iRet = xuiSetErrorCallback(pContext, __xuiStepBarTestError, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "error callback set");
	iRet = xuiTestRecord(pContext, &tState.hooks);
	XUI_TEST_CHECK(iRet == XUI_OK, "proxy set");
	iRet = tState.hooks.fontLoadMemory(&tState.hooks, &pFont, "step", 4, 14.0f, XUI_FONT_FORMAT_TTF);
	XUI_TEST_CHECK(iRet == XUI_OK && pFont != NULL, "font create");
	iRet = xuiSetDefaultFont(pContext, pFont);
	XUI_TEST_CHECK(iRet == XUI_OK, "default font");
	iRet = xuiInputViewport(pContext, 520.0f, 320.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport");

	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK && pRoot != NULL, "root create");
	xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 520.0f, 320.0f});
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "root set");

	arrTitles[0] = "First";
	arrTitles[1] = "Second";
	arrTitles[2] = "Third";
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.ppTitles = arrTitles;
	tDesc.iStepCount = 3;
	tDesc.iCurrent = 1;
	tDesc.iStyle = XUI_STEP_BAR_STYLE_ARROW;
	tDesc.pFont = pFont;
	iRet = xuiStepBarCreate(pContext, &pArrow, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pArrow != NULL, "arrow create");
	xuiWidgetSetRect(pArrow, (xui_rect_t){20.0f, 20.0f, 460.0f, 36.0f});
	iRet = xuiWidgetAddChild(pRoot, pArrow);
	XUI_TEST_CHECK(iRet == XUI_OK, "add arrow");
	XUI_TEST_CHECK(xuiStepBarGetStepCount(pArrow) == 3, "step count");
	XUI_TEST_CHECK(strcmp(xuiStepBarGetTitle(pArrow, 1), "Second") == 0, "title copy");
	XUI_TEST_CHECK(xuiStepBarGetCurrent(pArrow) == 1, "current");
	{
		xui_style_property_info_t tPropertyInfo;
		uint32_t iPropertyId;

		iPropertyId = xuiStyleFindProperty(pContext, "stepbar.dot_radius");
		memset(&tPropertyInfo, 0, sizeof(tPropertyInfo));
		tPropertyInfo.iSize = sizeof(tPropertyInfo);
		iRet = xuiStyleGetPropertyInfo(pContext, iPropertyId, &tPropertyInfo);
		XUI_TEST_CHECK(iPropertyId != 0u && iRet == XUI_OK &&
			(tPropertyInfo.iDirtyFlags & XUI_WIDGET_DIRTY_LAYOUT) == 0u &&
			(tPropertyInfo.iDirtyFlags & XUI_WIDGET_DIRTY_CACHE) != 0u,
			"dot radius style invalidates paint without relayout");
	}
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	iRet = xuiWidgetGetAccessibleNode(pArrow, 0, &tAccessible);
	XUI_TEST_CHECK(iRet == XUI_OK && tAccessible.iRole == XUI_ACCESSIBLE_ROLE_PROGRESS &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_READONLY) != 0u &&
		tAccessible.tRange.iSize == sizeof(tAccessible.tRange) &&
		tAccessible.tRange.fMin == 1.0 && tAccessible.tRange.fMax == 3.0 &&
		tAccessible.tRange.fValue == 2.0 && strcmp(tAccessible.sValue, "2/3 Second") == 0,
		"step bar accessibility state");
	iAccessibilityRevision = xuiWidgetGetAccessibilityRevision(pArrow);
	iRet = xuiWidgetMeasureContent(pArrow, (xui_vec2_t){1000.0f, 1000.0f}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 420.0f && tMeasured.fY == 30.0f,
		"large constraint preserves arrow preferred size");
	iRet = xuiWidgetMeasureContent(pArrow, (xui_vec2_t){100.0f, 20.0f}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 100.0f && tMeasured.fY == 20.0f,
		"small constraint clamps arrow preferred size");

	tDesc.iStyle = XUI_STEP_BAR_STYLE_DOT;
	iRet = xuiStepBarCreate(pContext, &pDot, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pDot != NULL, "dot create");
	xuiWidgetSetRect(pDot, (xui_rect_t){20.0f, 80.0f, 460.0f, 76.0f});
	iRet = xuiWidgetAddChild(pRoot, pDot);
	XUI_TEST_CHECK(iRet == XUI_OK, "add dot");
	iRet = xuiWidgetMeasureContent(pDot, (xui_vec2_t){1000.0f, 1000.0f}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 420.0f && tMeasured.fY == 72.0f,
		"large constraint preserves dot preferred size");

	tDesc.iStyle = XUI_STEP_BAR_STYLE_VERTICAL;
	iRet = xuiStepBarCreate(pContext, &pVertical, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pVertical != NULL, "vertical create");
	xuiWidgetSetRect(pVertical, (xui_rect_t){20.0f, 170.0f, 180.0f, 130.0f});
	iRet = xuiWidgetAddChild(pRoot, pVertical);
	XUI_TEST_CHECK(iRet == XUI_OK, "add vertical");
	iRet = xuiWidgetMeasureContent(pVertical, (xui_vec2_t){1000.0f, 1000.0f}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 180.0f && tMeasured.fY == 216.0f,
		"large constraint preserves vertical preferred size");

	iRet = xuiStepBarSetCurrent(pArrow, 2);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStepBarGetCurrent(pArrow) == 2, "set current");
	iRet = xuiUpdate(pContext, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiWidgetGetAccessibilityRevision(pArrow) > iAccessibilityRevision,
		"current change queues accessibility event");
	iRet = xuiStepBarSetCurrent(pArrow, 3);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "invalid current");
	iRet = xuiStepBarSetStyle(pArrow, XUI_STEP_BAR_STYLE_DOT);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStepBarGetStyle(pArrow) == XUI_STEP_BAR_STYLE_DOT, "set style");
	iRet = xuiStepBarSetTitle(pArrow, 0, "Start");
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiStepBarGetTitle(pArrow, 0), "Start") == 0, "set title");
	{
		int iChangeCount = xuiStepBarGetChangeCount(pArrow);
		iRet = xuiStepBarSetTitle(pArrow, 0, "Start");
		XUI_TEST_CHECK(iRet == XUI_OK && xuiStepBarGetChangeCount(pArrow) == iChangeCount,
			"same title is idempotent");
	}
	xuiWidgetClearDirty(pArrow, XUI_WIDGET_DIRTY_LAYOUT |
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	iRet = xuiStepBarSetTitle(pArrow, 0, "Start updated");
	XUI_TEST_CHECK(iRet == XUI_OK &&
		(xuiWidgetGetDirtyFlags(pArrow) & XUI_WIDGET_DIRTY_LAYOUT) == 0u &&
		(xuiWidgetGetDirtyFlags(pArrow) & XUI_WIDGET_DIRTY_CACHE) != 0u,
		"title update invalidates paint without relayout");
	iRet = xuiStepBarSetTitle(pArrow, 0, "Start");
	XUI_TEST_CHECK(iRet == XUI_OK, "restore first title");
	{
		const char* arrRetitled[3] = {"Start", "Second updated", "Third"};
		const char* arrRestored[3] = {"Start", "Second", "Third"};

		xuiWidgetClearDirty(pArrow, XUI_WIDGET_DIRTY_LAYOUT |
			XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		iRet = xuiStepBarSetSteps(pArrow, arrRetitled, 3);
		XUI_TEST_CHECK(iRet == XUI_OK &&
			(xuiWidgetGetDirtyFlags(pArrow) & XUI_WIDGET_DIRTY_LAYOUT) == 0u &&
			(xuiWidgetGetDirtyFlags(pArrow) & XUI_WIDGET_DIRTY_CACHE) != 0u,
			"same-count step replacement avoids relayout");
		iRet = xuiStepBarSetSteps(pArrow, arrRestored, 3);
		XUI_TEST_CHECK(iRet == XUI_OK, "restore step titles");
	}
	xuiWidgetClearDirty(pArrow, XUI_WIDGET_DIRTY_LAYOUT |
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	iRet = xuiStepBarSetFont(pArrow, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		(xuiWidgetGetDirtyFlags(pArrow) & XUI_WIDGET_DIRTY_LAYOUT) == 0u &&
		(xuiWidgetGetDirtyFlags(pArrow) & XUI_WIDGET_DIRTY_CACHE) != 0u,
		"font update invalidates paint without relayout");
	iRet = xuiStepBarSetFont(pArrow, pFont);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore step font");
	iRet = xuiStepBarSetColors(pArrow, XUI_COLOR_RGBA(100, 190, 120, 255), XUI_COLOR_RGBA(50, 160, 90, 255), XUI_COLOR_RGBA(220, 220, 220, 255), XUI_COLOR_RGBA(200, 200, 200, 255));
	XUI_TEST_CHECK(iRet == XUI_OK, "set colors");
	iRet = xuiStepBarSetMetrics(pArrow, 32.0f, 10.0f, 2.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set metrics");
	xuiWidgetClearDirty(pArrow, XUI_WIDGET_DIRTY_LAYOUT |
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	iRet = xuiStepBarSetMetrics(pArrow, 0.0f, 11.0f, 3.0f);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		(xuiWidgetGetDirtyFlags(pArrow) & XUI_WIDGET_DIRTY_LAYOUT) == 0u &&
		(xuiWidgetGetDirtyFlags(pArrow) & XUI_WIDGET_DIRTY_CACHE) != 0u,
		"dot and line metrics avoid relayout");
	iRet = xuiStepBarSetMetrics(pArrow, 0.0f, 10.0f, 2.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore paint-only metrics");
	xuiWidgetClearDirty(pArrow, XUI_WIDGET_DIRTY_LAYOUT |
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	iRet = xuiStepBarSetMetrics(pArrow, 33.0f, 0.0f, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		(xuiWidgetGetDirtyFlags(pArrow) & XUI_WIDGET_DIRTY_LAYOUT) != 0u,
		"bar height update still requests relayout");
	iRet = xuiStepBarSetMetrics(pArrow, 32.0f, 0.0f, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore bar height");
	iRet = xuiStepBarGetMetrics(pArrow, &fBarHeight, &fDotRadius, &fLineWidth);
	XUI_TEST_CHECK(iRet == XUI_OK && fBarHeight == 32.0f && fDotRadius == 10.0f && fLineWidth == 2.0f, "get metrics");
	iRet = xuiStepBarSetMetrics(pArrow, NAN, 11.0f, 3.0f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject nan metrics");
	iRet = xuiStepBarSetMetrics(pArrow, 33.0f, INFINITY, 3.0f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject infinite metrics");
	iRet = xuiStepBarSetMetrics(pArrow, 33.0f, FLT_MAX, 3.0f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject out of layout range metrics");
	iRet = xuiStepBarGetMetrics(pArrow, &fBarHeight, &fDotRadius, &fLineWidth);
	XUI_TEST_CHECK(iRet == XUI_OK && fBarHeight == 32.0f && fDotRadius == 10.0f && fLineWidth == 2.0f, "invalid metrics preserve state");
	tInvalidDesc = tDesc;
	tInvalidDesc.fDotRadius = NAN;
	pInvalid = pRoot;
	iRet = xuiStepBarCreate(pContext, &pInvalid, &tInvalidDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL, "reject nan descriptor");
	tInvalidDesc = tDesc;
	tInvalidDesc.fLineWidth = FLT_MAX;
	pInvalid = pRoot;
	iRet = xuiStepBarCreate(pContext, &pInvalid, &tInvalidDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL,
		"reject out of layout range descriptor metric");
	tInvalidDesc = tDesc;
	tInvalidDesc.iCurrent = tInvalidDesc.iStepCount;
	pInvalid = pRoot;
	iRet = xuiStepBarCreate(pContext, &pInvalid, &tInvalidDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL,
		"reject out of range descriptor current");
	memset(&tScope, 0, sizeof(tScope));
	XUI_TEST_CHECK(xrtAllocationBudgetCreate(20u, &pBudget), "create partial replacement allocation budget");
	XUI_TEST_CHECK(xrtAllocationBudgetEnter(pBudget, &tScope), "enter allocation budget");
	{
		const char* arrReplacement[2] = {"Replacement", "Other"};
		iRet = xuiStepBarSetSteps(pArrow, arrReplacement, 2);
	}
	XUI_TEST_CHECK(xrtAllocationBudgetLeave(&tScope), "leave allocation budget");
	XUI_TEST_CHECK(xrtAllocationBudgetInfo(pBudget, &tBudgetInfo) && tBudgetInfo.PeakBytes > 0u &&
		tBudgetInfo.LiveCount == 0u && tBudgetInfo.Rejections == 1u,
		"partial replacement releases its prepared title on allocation failure");
	xrtAllocationBudgetFree(pBudget);
	pBudget = NULL;
	XUI_TEST_CHECK(iRet == XUI_ERROR_OUT_OF_MEMORY && xuiStepBarGetStepCount(pArrow) == 3 &&
		strcmp(xuiStepBarGetTitle(pArrow, 0), "Start") == 0 && xuiStepBarGetCurrent(pArrow) == 2,
		"step replacement allocation failure is atomic");
	memset(&tScope, 0, sizeof(tScope));
	XUI_TEST_CHECK(xrtAllocationBudgetCreate(1u, &pBudget), "create empty title allocation budget");
	XUI_TEST_CHECK(xrtAllocationBudgetEnter(pBudget, &tScope), "enter empty title allocation budget");
	iRet = xuiStepBarSetSteps(pArrow, NULL, XUI_STEP_BAR_MAX_STEPS);
	XUI_TEST_CHECK(xrtAllocationBudgetLeave(&tScope), "leave empty title allocation budget");
	xrtAllocationBudgetFree(pBudget);
	pBudget = NULL;
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStepBarGetStepCount(pArrow) == XUI_STEP_BAR_MAX_STEPS &&
		xuiStepBarGetTitle(pArrow, 0)[0] == '\0' && xuiStepBarGetCurrent(pArrow) == 2,
		"empty titles require no per-step allocation");
	iRet = xuiStepBarSetSteps(pArrow, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiStepBarGetCurrent(pArrow) == 0, "clear steps resets current");
	iRet = xuiStepBarSetCurrent(pArrow, 1);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "empty step bar rejects nonzero current");
	iRet = xuiStepBarSetCurrent(pArrow, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "empty step bar accepts zero current");
	iRet = xuiStepBarSetSteps(pArrow, arrTitles, 3);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore steps");
	XUI_TEST_CHECK(xuiStepBarGetChangeCount(pArrow) >= 3, "change count");
	iRet = xuiStepBarSetStyle(pArrow, XUI_STEP_BAR_STYLE_ARROW);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore arrow style");
	iRet = xuiWidgetSetRect(pArrow, (xui_rect_t){20, 20, 101, 36});
	XUI_TEST_CHECK(iRet == XUI_OK, "set non-divisible arrow width");
	tRect = xuiStepBarGetStepRect(pArrow, 0);
	tNextRect = xuiStepBarGetStepRect(pArrow, 1);
	tLastRect = xuiStepBarGetStepRect(pArrow, 2);
	XUI_TEST_CHECK(tRect.fX == 0 && tRect.fX + tRect.fW == tNextRect.fX &&
		tNextRect.fX + tNextRect.fW == tLastRect.fX &&
		tLastRect.fX + tLastRect.fW == 101,
		"arrow steps partition every content pixel without gaps");
	sLongTitle =
		"abcdefghijklmnopqrstuvwxyz"
		"abcdefghijklmnopqrstuvwxyz"
		"abcdefghijklmnopqrstuvwxyz"
		"abcdefghijklmnopqrstuvwxyz"
		"abcdefghijklmnopqrstuvwxyz"
		"abcdefghijklmnopqrstuvwxyz"
		"abcdefghijklmnopqrstuvwxyz";
	arrLongTitle[0] = sLongTitle;
	iRet = xuiStepBarSetSteps(pArrow, arrLongTitle, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiStepBarGetTitle(pArrow, 0), sLongTitle) == 0,
		"long arrow title remains available without truncation");
	iRet = xuiWidgetSetRect(pArrow, (xui_rect_t){20, 20, 460, 36});
	XUI_TEST_CHECK(iRet == XUI_OK, "restore arrow rect");
	iRet = xuiStepBarSetMetrics(pDot, 32.0f, 100.0f, 2.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set oversized horizontal dot radius");
	iRet = xuiStepBarSetColors(pDot, XUI_COLOR_RGBA(30, 140, 70, 255),
		XUI_COLOR_RGBA(30, 100, 200, 255), XUI_COLOR_RGBA(210, 120, 40, 255),
		XUI_COLOR_RGBA(90, 90, 90, 255));
	XUI_TEST_CHECK(iRet == XUI_OK, "set distinct dot colors");
	iRet = xuiStepBarSetTextColors(pDot, XUI_COLOR_RGBA(20, 80, 40, 255),
		XUI_COLOR_RGBA(20, 60, 140, 255), XUI_COLOR_RGBA(110, 40, 150, 255));
	XUI_TEST_CHECK(iRet == XUI_OK, "set distinct dot text colors");
	xuiWidgetSetRect(pDot, (xui_rect_t){20.0f, 80.0f, 20.0f, 20.0f});
	iRet = xuiStepBarSetMetrics(pVertical, 32.0f, 100.0f, 2.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set oversized vertical dot radius");
	xuiWidgetSetRect(pVertical, (xui_rect_t){20.0f, 170.0f, 20.0f, 20.0f});

	iRet = xuiTestSurfaceCreate(&tState, &pTarget, 520, 320, XUI_SURFACE_USAGE_TARGET);
	XUI_TEST_CHECK(iRet == XUI_OK && pTarget != NULL, "target create");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout");
	tFullRect = (xui_rect_i_t){0, 0, 520, 320};
	iRet = xuiRender(pContext, pTarget, &tFullRect, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "render");
	XUI_TEST_CHECK(xuiWidgetGetCacheSurface(pArrow, 0) != NULL, "arrow cache");
	XUI_TEST_CHECK(xuiWidgetGetCacheSurface(pDot, 0) != NULL, "dot cache");
	XUI_TEST_CHECK(xuiWidgetGetCacheSurface(pVertical, 0) != NULL, "vertical cache");
	sRenderedText = xuiTestSurfaceGetLastText(xuiWidgetGetCacheSurface(pArrow, 0));
	XUI_TEST_CHECK(sRenderedText != NULL && strncmp(sRenderedText, "1.", 2u) == 0 &&
		strcmp(sRenderedText + 2, sLongTitle) == 0,
		"arrow rendering does not truncate long copied titles");
	tRect = xuiStepBarGetStepRect(pDot, 1);
	XUI_TEST_CHECK(tRect.fW > 0.0f && tRect.fH > 0.0f, "dot step rect");
	tRect = xuiStepBarGetIndicatorRect(pDot, 0);
	XUI_TEST_CHECK(tRect.fX >= 0.0f && tRect.fY >= 0.0f &&
	               tRect.fX + tRect.fW <= 20.0f && tRect.fY + tRect.fH <= 20.0f,
	               "horizontal indicator stays inside tiny content");
	tNextRect = xuiStepBarGetIndicatorRect(pDot, 1);
	XUI_TEST_CHECK(tRect.fX + tRect.fW <= tNextRect.fX,
		"horizontal indicators do not overlap in tiny content");
	tRect = xuiStepBarGetIndicatorRect(pVertical, 1);
	XUI_TEST_CHECK(tRect.fX >= 0.0f && tRect.fY >= 0.0f &&
	               tRect.fX + tRect.fW <= 20.0f && tRect.fY + tRect.fH <= 20.0f,
	               "vertical indicator stays inside tiny content");
	tRect = xuiStepBarGetIndicatorRect(pVertical, 0);
	tNextRect = xuiStepBarGetIndicatorRect(pVertical, 1);
	XUI_TEST_CHECK(tRect.fY + tRect.fH <= tNextRect.fY,
		"vertical indicators do not overlap in tiny content");
	XUI_TEST_CHECK(xuiTestSurfaceGetRectFillColorCount(xuiWidgetGetCacheSurface(pDot, 0),
		XUI_COLOR_RGBA(210, 120, 40, 255)) > 0,
		"pending indicator uses pending color");

	xuiWidgetSetRect(pDot, (xui_rect_t){20.0f, 80.0f, 60.0f, 20.0f});
	tRect = xuiStepBarGetIndicatorRect(pDot, 2);
	XUI_TEST_CHECK(tRect.fX > 40.0f && tRect.fX + tRect.fW <= 60.0f,
		"geometry query reflects current widget size before render");

	g_bFailCircleStroke = 1;
	g_iErrorCount = 0;
	g_iLastError = XUI_OK;
	g_iLastErrorStage = XUI_ERROR_STAGE_GENERAL;
	g_pLastErrorWidget = NULL;
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "relayout before draw failure test");
	iRet = xuiRender(pContext, pTarget, &tFullRect, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && g_bFailCircleStroke == 0 && g_iErrorCount == 1 &&
		g_iLastError == XUI_ERROR_OUT_OF_MEMORY && g_iLastErrorStage == XUI_ERROR_STAGE_CACHE &&
		g_pLastErrorWidget == pDot,
		"circle draw failure reaches recoverable error channel");
	XUI_TEST_CHECK(__xuiStepBarTestDotSlots(pContext, pDot, pVertical),
		"dot slots and title clips do not overlap");
	XUI_TEST_CHECK(__xuiStepBarTestPassiveState(pContext, pRoot, pDot), "passive state audit");
	XUI_TEST_CHECK(__xuiStepBarTestDotGeometry(pDot, 0) && __xuiStepBarTestDotGeometry(pVertical, 1),
		"dot geometry matrix");
	iFailed |= !__xuiStepBarTestClippedState(pContext, pRoot);
	iFailed |= !__xuiStepBarTestDotConnectors(pContext, pRoot);
	iFailed |= !__xuiStepBarTestWarmPadding(pContext, pRoot, pTarget, XUI_STEP_BAR_STYLE_ARROW);
	iFailed |= !__xuiStepBarTestWarmPadding(pContext, pRoot, pTarget, XUI_STEP_BAR_STYLE_DOT);
	iFailed |= !__xuiStepBarTestWarmPadding(pContext, pRoot, pTarget, XUI_STEP_BAR_STYLE_VERTICAL);
	{
		xui_style_property_t tStyle = {.iSize = sizeof(tStyle), .sName = "stepbar.style",
			.tValue = {.iSize = sizeof(tStyle.tValue), .iType = XUI_STYLE_VALUE_INT,
				.iInt = XUI_STEP_BAR_STYLE_DOT}};
		const char* arrFull[XUI_STEP_BAR_MAX_STEPS];
		xui_surface pCache;
		int iChildren;
		int iDestroyBefore;
		int iDraws;
		int i;

		XUI_TEST_CHECK(xuiStepBarSetStyle(pDot, XUI_STEP_BAR_STYLE_ARROW) == XUI_OK &&
			xuiWidgetSetInlineStyle(pDot, &tStyle, 1) == XUI_OK &&
			xuiStepBarGetStyle(pDot) == XUI_STEP_BAR_STYLE_ARROW &&
			xuiWidgetMeasureContent(pDot, (xui_vec2_t){1000.0f, 1000.0f}, &tMeasured) == XUI_OK &&
			tMeasured.fY == 72.0f, "inline dot style affects measure without replacing the API setting");
		xui_style_property_t arrDot[] = {tStyle, {.iSize = sizeof(tStyle), .sName = "stepbar.dot_radius",
			.tValue = {.iSize = sizeof(tStyle.tValue), .iType = XUI_STYLE_VALUE_FLOAT, .fFloat = 3.5f}}};
		XUI_TEST_CHECK(xuiStepBarSetSteps(pDot, NULL, 3) == XUI_OK &&
			xuiWidgetSetRect(pDot, (xui_rect_t){20, 80, 460, 76}) == XUI_OK &&
			xuiWidgetSetInlineStyle(pDot, arrDot, 2) == XUI_OK &&
			xuiStepBarGetIndicatorRect(pDot, 1).fW == 7 &&
			xuiWidgetSetInlineStyle(pDot, &tStyle, 1) == XUI_OK, "geometry honors inline radius before paint");
		for ( i = 0; i < XUI_STEP_BAR_MAX_STEPS; i++ ) arrFull[i] = "Step";
		XUI_TEST_CHECK(xuiWidgetSetRect(pDot, (xui_rect_t){20, 80, 460, 76}) == XUI_OK &&
			xuiStepBarSetMetrics(pDot, 0.0f, 11.0f, 0.0f) == XUI_OK &&
			xuiStepBarSetSteps(pDot, arrFull, XUI_STEP_BAR_MAX_STEPS) == XUI_OK &&
			xuiStepBarSetCurrent(pDot, 7) == XUI_OK && xuiRenderPrepare(pContext) == XUI_OK,
			"prepare max-count dot cache");
		pCache = xuiWidgetGetCacheSurface(pDot, 0);
		XUI_TEST_CHECK(pCache != NULL, "max-count dot cache exists");
		iDraws = xuiTestSurfaceGetDrawCount(pCache);
		XUI_TEST_CHECK(xuiTestSurfaceGetTextDrawCount(pCache) == 24 &&
			iDraws > 0 && iDraws <= 5 * XUI_STEP_BAR_MAX_STEPS, "bounded max-count draw work");
		xuiTestSurfaceReset(pCache);
		XUI_TEST_CHECK(xuiRenderPrepare(pContext) == XUI_OK && xuiWidgetGetCacheSurface(pDot, 0) == pCache &&
			xuiTestSurfaceGetDrawCount(pCache) == 0, "clean cache does not redraw");
		printf("dot geometry matrix passed; max-count draws: %d cold, 0 warm\n", iDraws);

		iChildren = xuiWidgetGetChildCount(pRoot);
		iDestroyBefore = xuiTestRecorderGetSurfaceDestroyCount(&tState);
		XUI_TEST_CHECK(xuiWidgetDestroyChecked(pDot) == XUI_OK && xuiWidgetGetChildCount(pRoot) == iChildren - 1 &&
			xuiTestRecorderGetSurfaceDestroyCount(&tState) > iDestroyBefore,
			"checked destroy detaches the bar and releases its cache");
	}

cleanup:
	if ( pBudget != NULL ) {
		xrtAllocationBudgetFree(pBudget);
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
	if ( iFailed ) {
		return 1;
	}
	printf("xui_step_bar_test passed\n");
	return 0;
}
