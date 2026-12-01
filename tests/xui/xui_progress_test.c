#include "xui.h"
#include "xui_test_proxy.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_progress_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

static int __xuiProgressRectEq(xui_rect_t tRect, float fX, float fY, float fW, float fH)
{
	return (tRect.fX == fX) && (tRect.fY == fY) && (tRect.fW == fW) && (tRect.fH == fH);
}

static int __xuiProgressFloatFinite(float fValue)
{
	return (fValue == fValue) && (fValue >= -FLT_MAX) && (fValue <= FLT_MAX);
}

static xui_style_value_t __xuiProgressStyleColor(uint32_t iColor)
{
	xui_style_value_t tValue;

	memset(&tValue, 0, sizeof(tValue));
	tValue.iSize = sizeof(tValue);
	tValue.iType = XUI_STYLE_VALUE_COLOR;
	tValue.iColor = iColor;
	return tValue;
}

static xui_style_value_t __xuiProgressStyleInt(int iValue)
{
	xui_style_value_t tValue;

	memset(&tValue, 0, sizeof(tValue));
	tValue.iSize = sizeof(tValue);
	tValue.iType = XUI_STYLE_VALUE_INT;
	tValue.iInt = iValue;
	return tValue;
}

static xui_style_property_t __xuiProgressStyleProp(const char* sName, xui_style_value_t tValue)
{
	xui_style_property_t tProp;

	memset(&tProp, 0, sizeof(tProp));
	tProp.iSize = sizeof(tProp);
	tProp.sName = sName;
	tProp.tValue = tValue;
	return tProp;
}

static int (*g_onSurfaceGeneration)(xui_proxy, xui_surface, uint32_t*);
static int g_bFailSurfaceGeneration;
static xui_widget g_pReenterTrackPatch;
static int g_iReenterTrackResult;

static int __xuiProgressSurfaceGeneration(xui_proxy pProxy, xui_surface pSurface, uint32_t* pGeneration)
{
	if ( g_pReenterTrackPatch != NULL ) {
		xui_widget pProgress = g_pReenterTrackPatch;
		g_pReenterTrackPatch = NULL;
		g_iReenterTrackResult = xuiProgressClearTrackPatch(pProgress);
	}
	if ( !g_bFailSurfaceGeneration ) return g_onSurfaceGeneration(pProxy, pSurface, pGeneration);
	*pGeneration = 0u;
	xrtSetErrorTake(xrtErrorCreate(XERR_STATE, "progress-test", 28, "surface generation callback failed"));
	return XUI_OK;
}

static int __xuiProgressTestAccessibleTextRefresh(xui_context pContext, xui_widget pRoot, xui_font pFont)
{
	const xui_progress_desc_t tDesc = {.iSize=sizeof(tDesc), .sText="{value}",
		.pFont=pFont, .fMax=100.0f, .fValue=25.0f};
	xui_style_property_t arrHidden[] = {
		__xuiProgressStyleProp("progress.text_color", __xuiProgressStyleColor(0)),
		__xuiProgressStyleProp("progress.fill_text_color", __xuiProgressStyleColor(0))
	};
	xui_accessible_node_t tNode = {.iSize=sizeof(tNode)};
	xui_widget pProgress = NULL;
	uint32_t iRevision;
	int iFailed = 0;

	XUI_TEST_CHECK(xuiProgressCreate(pContext, &pProgress, &tDesc) == XUI_OK &&
		xuiWidgetSetRect(pProgress, (xui_rect_t){0, 0, 100, 20}) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pProgress) == XUI_OK && xuiUpdate(pContext, 0) == XUI_OK,
		"accessible text refresh setup");
	iRevision = xuiWidgetGetAccessibilityRevision(pProgress);
	XUI_TEST_CHECK(xuiProgressSetText(pProgress, pFont, "Done {value}") == XUI_OK &&
		xuiUpdate(pContext, 0) == XUI_OK &&
		xuiWidgetGetAccessibilityRevision(pProgress) == ++iRevision,
		"one accessibility revision for a new display value");
	XUI_TEST_CHECK(xuiProgressSetTextTemplate(pProgress, "Done 25") == XUI_OK &&
		xuiUpdate(pContext, 0) == XUI_OK && xuiWidgetGetAccessibilityRevision(pProgress) == iRevision,
		"equivalent formatted value does not change accessibility");
	XUI_TEST_CHECK(xuiWidgetSetInlineStyle(pProgress, arrHidden, 2) == XUI_OK &&
		xuiUpdate(pContext, 0) == XUI_OK &&
		xuiWidgetGetAccessibilityRevision(pProgress) == ++iRevision &&
		xuiProgressSetText(pProgress, pFont, "Ready {value}") == XUI_OK && xuiUpdate(pContext, 0) == XUI_OK &&
		xuiWidgetGetAccessibleNode(pProgress, 0, &tNode) == XUI_OK && tNode.sValue == NULL &&
		xuiWidgetGetAccessibilityRevision(pProgress) == iRevision,
		"hiding notifies once, and editing while hidden remains quiet");
	XUI_TEST_CHECK(xuiWidgetSetInlineStyle(pProgress, NULL, 0) == XUI_OK &&
		xuiUpdate(pContext, 0) == XUI_OK && xuiWidgetGetAccessibleNode(pProgress, 0, &tNode) == XUI_OK &&
		tNode.sValue != NULL && strcmp(tNode.sValue, "Ready 25") == 0 &&
		xuiWidgetGetAccessibilityRevision(pProgress) == ++iRevision && xuiUpdate(pContext, 0) == XUI_OK &&
		xuiWidgetGetAccessibilityRevision(pProgress) == iRevision,
		"style reveals the current Value once");
	XUI_TEST_CHECK(xuiWidgetSetInlineStyle(pProgress, arrHidden, 1) == XUI_OK &&
		xuiProgressSetIndeterminate(pProgress, 1) == XUI_OK && xuiUpdate(pContext, 0) == XUI_OK &&
		xuiWidgetGetAccessibleNode(pProgress, 0, &tNode) == XUI_OK && tNode.sValue != NULL,
		"fill-only marquee Value setup");
	iRevision = xuiWidgetGetAccessibilityRevision(pProgress);
	XUI_TEST_CHECK(xuiUpdate(pContext, 0.75f) == XUI_OK &&
		xuiWidgetGetAccessibleNode(pProgress, 0, &tNode) == XUI_OK && tNode.sValue == NULL &&
		xuiUpdate(pContext, 0.75f) == XUI_OK &&
		xuiWidgetGetAccessibleNode(pProgress, 0, &tNode) == XUI_OK && tNode.sValue != NULL &&
		xuiWidgetGetAccessibilityRevision(pProgress) == iRevision,
		"marquee wrapping off the edge does not repeat the Value notification");

cleanup:
	if ( pProgress != NULL ) xuiWidgetDestroy(pProgress);
	return !iFailed;
}

static int (*g_onMeasureProgressText)(xui_proxy, const xui_text_item_t*, xui_vec2_t*);
static int (*g_onDrawProgressText)(xui_proxy, xui_draw_context, const xui_text_item_t*, xui_rect_t, uint32_t, uint32_t);
static xui_widget g_pReenterProgressText;
static int g_iProgressTextReentry;
static int g_iProgressTextReentryResult;
static int g_bProgressCallbackTextStable;
static int g_bProgressStaleDraw;

static int __xuiProgressMeasureReentry(xui_proxy pProxy, const xui_text_item_t* pItem, xui_vec2_t* pSize)
{
	if ( g_pReenterProgressText != NULL && g_iProgressTextReentry != 2 ) {
		xui_widget pProgress = g_pReenterProgressText;
		g_pReenterProgressText = NULL;
		if ( g_iProgressTextReentry == 1 ) {
			g_iProgressTextReentryResult = xuiProgressSetValue(pProgress, 85);
			g_bProgressCallbackTextStable = strcmp(pItem->sText, "84%") == 0;
		} else {
			xuiWidgetDestroy(pProgress);
			g_bProgressCallbackTextStable = strcmp(pItem->sText, "New") == 0;
		}
	}
	return g_onMeasureProgressText(pProxy, pItem, pSize);
}

static int __xuiProgressDrawReentry(xui_proxy pProxy, xui_draw_context pDraw,
	const xui_text_item_t* pItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags)
{
	if ( strcmp(pItem->sText, "84%") == 0 ) g_bProgressStaleDraw = 1;
	if ( g_pReenterProgressText != NULL && g_iProgressTextReentry == 2 ) {
		xui_widget pProgress = g_pReenterProgressText;
		g_pReenterProgressText = NULL;
		g_iProgressTextReentryResult = xuiProgressSetTextTemplate(pProgress, "New");
		g_bProgressCallbackTextStable = strcmp(pItem->sText, "85%") == 0;
	}
	return g_onDrawProgressText(pProxy, pDraw, pItem, tRect, iColor, iFlags);
}

static int __xuiProgressTestNoClipValue(void)
{
	xui_test_proxy_state_t tState;
	xui_context pContext = NULL;
	xui_widget pRoot = NULL;
	xui_widget pProgress = NULL;
	xui_font pFont = NULL;
	xui_font pWideFont = NULL;
	xui_surface pCache;
	xui_accessible_node_t tNode = {.iSize=sizeof(tNode)};
	xui_progress_desc_t tDesc = {.iSize=sizeof(tDesc), .sText="Ready", .fMax=100, .fValue=25};
	uint32_t iRevision;
	int iMeasures;
	int iFailed = 0;

	xuiTestProxyInit(&tState);
	/* The three hooks form one capability; a partially implemented proxy cannot clip. */
	tState.tProxy.drawClipClear = NULL;
	g_onMeasureProgressText = tState.tProxy.textMeasure;
	g_onDrawProgressText = tState.tProxy.drawText;
	tState.tProxy.textMeasure = __xuiProgressMeasureReentry;
	tState.tProxy.drawText = __xuiProgressDrawReentry;
	XUI_TEST_CHECK(xuiCreate(&pContext) == XUI_OK && xuiSetProxy(pContext, &tState.tProxy) == XUI_OK &&
		xuiInputViewport(pContext, 100, 20) == XUI_OK &&
		tState.tProxy.fontLoadMemory(&tState.tProxy, &pFont, "body", 4, 16, XUI_FONT_FORMAT_TTF) == XUI_OK &&
		tState.tProxy.fontLoadMemory(&tState.tProxy, &pWideFont, "wide", 4, 40, XUI_FONT_FORMAT_TTF) == XUI_OK &&
		xuiWidgetCreate(pContext, &pRoot) == XUI_OK && xuiSetRootWidget(pContext, pRoot) == XUI_OK,
		"no-clip context setup");
	tDesc.pFont = pFont;
	XUI_TEST_CHECK(xuiProgressCreate(pContext, &pProgress, &tDesc) == XUI_OK &&
		xuiWidgetSetRect(pProgress, (xui_rect_t){0, 0, 100, 20}) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pProgress) == XUI_OK && xuiProgressSetTextColor(pProgress, 0) == XUI_OK &&
		xuiUpdate(pContext, 0) == XUI_OK && xuiRenderPrepare(pContext) == XUI_OK,
		"no-clip progress setup");
	pCache = xuiWidgetGetCacheSurface(pProgress, 0);
	XUI_TEST_CHECK(pCache != NULL && xuiTestSurfaceGetTextDrawCount(pCache) == 0 &&
		xuiTestProxyGetTextMeasureCount(&tState) == 1,
		"no-clip partial fill measures but does not draw text that does not fit");
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pProgress, 0, &tNode) == XUI_OK &&
		tNode.sValue == NULL && tNode.tRange.fValue == 25,
		"no-clip narrow fill must not expose the undrawn Value text or suppress the range");
	iRevision = xuiWidgetGetAccessibilityRevision(pProgress);
	XUI_TEST_CHECK(xuiProgressSetValue(pProgress, 80) == XUI_OK && xuiRenderPrepare(pContext) == XUI_OK &&
		xuiTestSurfaceGetTextDrawCount(pCache) == 1 &&
		xuiWidgetGetAccessibleNode(pProgress, 0, &tNode) == XUI_OK &&
		tNode.sValue != NULL && strcmp(tNode.sValue, "Ready") == 0 && tNode.tRange.fValue == 80,
		"no-clip wide but still partial fill both draws and exposes text that fits");
	XUI_TEST_CHECK(xuiUpdate(pContext, 0) == XUI_OK && xuiWidgetGetAccessibilityRevision(pProgress) == ++iRevision &&
		xuiUpdate(pContext, 0) == XUI_OK && xuiWidgetGetAccessibilityRevision(pProgress) == iRevision &&
		xuiWidgetGetAccessibleNode(pProgress, 0, &tNode) == XUI_OK && xuiRenderPrepare(pContext) == XUI_OK &&
		xuiTestProxyGetTextMeasureCount(&tState) == 2 && xuiTestSurfaceGetTextDrawCount(pCache) == 1,
		"no-clip numeric reveal notifies once; stable updates, queries and renders add no text callbacks");
	XUI_TEST_CHECK(xuiProgressSetTextFlags(pProgress, XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_RTL) == XUI_OK &&
		xuiRenderPrepare(pContext) == XUI_OK, "no-clip RTL repaint");
	XUI_TEST_CHECK(
		(tState.iLastTextMeasureFlags & XUI_TEXT_SHAPE_RTL) != 0 &&
		tState.iLastTextMeasureFlags == tState.iLastTextDrawItemFlags,
		"no-clip RTL measure and draw share shaping flags");
	XUI_TEST_CHECK(xuiUpdate(pContext, 0) == XUI_OK && xuiWidgetGetAccessibilityRevision(pProgress) == iRevision,
		"no-clip RTL repaint does not repeat the Value notification");
	xuiTestSurfaceReset(pCache);
	iMeasures = xuiTestProxyGetTextMeasureCount(&tState);
	XUI_TEST_CHECK(xuiProgressSetFont(pProgress, pWideFont) == XUI_OK &&
		xuiWidgetGetAccessibleNode(pProgress, 0, &tNode) == XUI_OK && tNode.sValue == NULL &&
		xuiUpdate(pContext, 0) == XUI_OK && xuiWidgetGetAccessibilityRevision(pProgress) == ++iRevision &&
		xuiTestProxyGetTextMeasureCount(&tState) == iMeasures,
		"font change hides and notifies without consulting the proxy outside paint");
	XUI_TEST_CHECK(xuiRenderPrepare(pContext) == XUI_OK && xuiTestProxyGetTextMeasureCount(&tState) == ++iMeasures &&
		xuiTestSurfaceGetTextDrawCount(pCache) == 0 &&
		xuiUpdate(pContext, 0) == XUI_OK && xuiWidgetGetAccessibilityRevision(pProgress) == iRevision,
		"unfitting font measures once without drawing or repeating the notification");
	XUI_TEST_CHECK(xuiProgressSetFont(pProgress, pFont) == XUI_OK && xuiRenderPrepare(pContext) == XUI_OK &&
		xuiTestProxyGetTextMeasureCount(&tState) == ++iMeasures && xuiTestSurfaceGetTextDrawCount(pCache) == 1 &&
		xuiUpdate(pContext, 0) == XUI_OK && xuiWidgetGetAccessibilityRevision(pProgress) == ++iRevision,
		"first valid measurement after a font change reveals and notifies once");
	XUI_TEST_CHECK(xuiInputDpi(pContext, 2.0f) == XUI_OK &&
		xuiWidgetGetAccessibleNode(pProgress, 0, &tNode) == XUI_OK && tNode.sValue == NULL &&
		xuiWidgetGetAccessibleNode(pProgress, 0, &tNode) == XUI_OK && tNode.sValue == NULL &&
		xuiTestProxyGetTextMeasureCount(&tState) == iMeasures && xuiRenderPrepare(pContext) == XUI_OK &&
		xuiTestProxyGetTextMeasureCount(&tState) == ++iMeasures &&
		xuiWidgetGetAccessibleNode(pProgress, 0, &tNode) == XUI_OK && tNode.sValue != NULL &&
		strcmp(tNode.sValue, "Ready") == 0 && xuiUpdate(pContext, 0) == XUI_OK &&
		xuiWidgetGetAccessibilityRevision(pProgress) == iRevision,
		"DPI invalidates cached metrics until paint without probing the proxy or reannouncing unchanged text");

	XUI_TEST_CHECK(xuiProgressSetValue(pProgress, 84) == XUI_OK &&
		xuiProgressSetTextTemplate(pProgress, "{value}%") == XUI_OK, "no-clip reentry setup");
	g_pReenterProgressText = pProgress;
	g_iProgressTextReentry = 1;
	g_bProgressCallbackTextStable = g_bProgressStaleDraw = 0;
	(void)xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(g_pReenterProgressText == NULL && g_iProgressTextReentryResult == XUI_OK &&
		g_bProgressCallbackTextStable && !g_bProgressStaleDraw && xuiRenderPrepare(pContext) == XUI_OK &&
		xuiWidgetGetAccessibleNode(pProgress, 0, &tNode) == XUI_OK && tNode.sValue != NULL &&
		strcmp(tNode.sValue, "85%") == 0 && strcmp(xuiTestSurfaceGetLastText(xuiWidgetGetCacheSurface(pProgress, 0)), "85%") == 0,
		"measure reentry preserves the callback's old bytes but does not draw stale dynamic text");
	XUI_TEST_CHECK(xuiWidgetInvalidate(pProgress, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER) == XUI_OK,
		"invalidate before draw reentry");
	g_pReenterProgressText = pProgress;
	g_iProgressTextReentry = 2;
	g_bProgressCallbackTextStable = 0;
	(void)xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(g_pReenterProgressText == NULL && g_iProgressTextReentryResult == XUI_OK &&
		g_bProgressCallbackTextStable && xuiRenderPrepare(pContext) == XUI_OK &&
		xuiWidgetGetAccessibleNode(pProgress, 0, &tNode) == XUI_OK && tNode.sValue != NULL &&
		strcmp(tNode.sValue, "New") == 0 && strcmp(xuiTestSurfaceGetLastText(xuiWidgetGetCacheSurface(pProgress, 0)), "New") == 0,
		"draw reentry preserves callback bytes and the next paint exposes only the replacement");
	XUI_TEST_CHECK(xuiWidgetInvalidate(pProgress, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER) == XUI_OK,
		"invalidate before destroy reentry");
	g_pReenterProgressText = pProgress;
	g_iProgressTextReentry = 3;
	g_bProgressCallbackTextStable = 0;
	(void)xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(g_pReenterProgressText == NULL && g_bProgressCallbackTextStable &&
		xuiRenderPrepare(pContext) == XUI_OK, "measure callback can destroy Progress without freeing its callback text early");

cleanup:
	g_pReenterProgressText = NULL;
	if ( pContext != NULL ) xuiDestroy(pContext);
	if ( pFont != NULL ) tState.tProxy.fontDestroy(&tState.tProxy, pFont);
	if ( pWideFont != NULL ) tState.tProxy.fontDestroy(&tState.tProxy, pWideFont);
	return !iFailed;
}

static int __xuiProgressTestClippedDefaultFont(void)
{
	xui_test_proxy_state_t tState;
	xui_context pContext = NULL;
	xui_widget pRoot = NULL;
	xui_widget pProgress = NULL;
	xui_accessible_node_t tNode = {.iSize=sizeof(tNode)};
	const xui_progress_desc_t tDesc = {.iSize=sizeof(tDesc), .sText="Ready", .fMax=100, .fValue=25};
	int iFailed = 0;

	xuiTestProxyInit(&tState);
	XUI_TEST_CHECK(xuiCreate(&pContext) == XUI_OK && xuiSetProxy(pContext, &tState.tProxy) == XUI_OK &&
		xuiInputViewport(pContext, 100, 20) == XUI_OK &&
		xuiWidgetCreate(pContext, &pRoot) == XUI_OK && xuiSetRootWidget(pContext, pRoot) == XUI_OK &&
		xuiProgressCreate(pContext, &pProgress, &tDesc) == XUI_OK &&
		xuiWidgetSetRect(pProgress, (xui_rect_t){0, 0, 100, 20}) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pProgress) == XUI_OK && xuiProgressSetTextColor(pProgress, 0) == XUI_OK,
		"clipped default font setup");
	XUI_TEST_CHECK(tState.iSystemFontLoadCount == 0 &&
		xuiWidgetGetAccessibleNode(pProgress, 0, &tNode) == XUI_OK &&
		tNode.sValue != NULL && strcmp(tNode.sValue, "Ready") == 0 && tState.iSystemFontLoadCount == 1,
		"clipped Value retains lazy default font resolution before paint");
	XUI_TEST_CHECK(xuiUpdate(pContext, 0) == XUI_OK && xuiRenderPrepare(pContext) == XUI_OK &&
		xuiTestSurfaceGetTextDrawCount(xuiWidgetGetCacheSurface(pProgress, 0)) == 1 &&
		xuiTestProxyGetTextMeasureCount(&tState) == 0 && tState.iSystemFontLoadCount == 1,
		"clipped text draws without fallback measurement or another default font load");

cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	return !iFailed;
}

static int __xuiProgressCustomCache(xui_widget pWidget, xui_draw_context pDraw,
	uint32_t iState, void* pUser)
{
	(void)pWidget;
	(void)pDraw;
	(void)iState;
	++*(int*)pUser;
	return XUI_OK;
}

static int __xuiProgressTestStablePixels(xui_test_proxy_state_t* pProxyState,
	xui_context pContext, xui_widget pRoot)
{
	const xui_progress_desc_t tDesc = {.iSize=sizeof(tDesc), .sText="Working",
		.fMax=1000.0f, .fValue=250.0f};
	xui_accessible_node_t tNode = {.iSize=sizeof(tNode)};
	xui_widget pProgress = NULL;
	xui_surface pCache;
	xui_surface pTexture = NULL;
	xui_nine_patch_t tPatch = {.iSize=sizeof(tPatch), .iMode=XUI_NINE_PATCH_STRETCH};
	xui_rect_t tOldSrc;
	unsigned iRevision;
	int iDraws;
	int iCustomDraws = 0;
	int i;
	int iFailed = 0;

	XUI_TEST_CHECK(xuiProgressCreate(pContext, &pProgress, &tDesc) == XUI_OK &&
		xuiWidgetSetRect(pProgress, (xui_rect_t){0, 0, 100, 20}) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pProgress) == XUI_OK &&
		xuiUpdate(pContext, 0) == XUI_OK && xuiRenderPrepare(pContext) == XUI_OK,
		"same-pixel progress setup");
	pCache = xuiWidgetGetCacheSurface(pProgress, xuiWidgetGetStateId(pProgress));
	XUI_TEST_CHECK(pCache != NULL, "same-pixel progress cache");
	iDraws = xuiTestSurfaceGetRectFillCount(pCache);
	iRevision = xuiWidgetGetAccessibilityRevision(pProgress);
	for ( i = 1; i <= 128; i++ ) {
		XUI_TEST_CHECK(xuiProgressSetValue(pProgress, 250.0f + i / 128.0f) == XUI_OK &&
			xuiUpdate(pContext, 0) == XUI_OK && xuiRenderPrepare(pContext) == XUI_OK,
			"same-pixel progress frame");
	}
	printf("128 same-pixel progress changes: %d extra fill calls\n",
		xuiTestSurfaceGetRectFillCount(pCache) - iDraws);
	XUI_TEST_CHECK(xuiWidgetGetCacheSurface(pProgress, xuiWidgetGetStateId(pProgress)) == pCache &&
		xuiTestSurfaceGetRectFillCount(pCache) == iDraws,
		"128 same-pixel value changes rebuild no progress cache");
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pProgress, 0, &tNode) == XUI_OK &&
		tNode.tRange.fValue == 251.0f &&
		xuiWidgetGetAccessibilityRevision(pProgress) == iRevision + 128,
		"unchanged pixels still publish exact numeric changes");
	XUI_TEST_CHECK(xuiProgressSetRange(pProgress, 0, 1001.0f) == XUI_OK &&
		xuiUpdate(pContext, 0) == XUI_OK && xuiRenderPrepare(pContext) == XUI_OK &&
		xuiWidgetGetAccessibleNode(pProgress, 0, &tNode) == XUI_OK &&
		tNode.tRange.fMax == 1001.0f && xuiTestSurfaceGetRectFillCount(pCache) == iDraws,
		"range-only changes with stable pixels still publish the range");
	XUI_TEST_CHECK(xuiProgressSetValue(pProgress, 268.0f) == XUI_OK &&
		xuiRenderPrepare(pContext) == XUI_OK &&
		xuiTestSurfaceGetRectFillCount(pCache) > iDraws &&
		xuiProgressGetFillRect(pProgress).fW == 27,
		"crossing a pixel rebuilds the progress cache");
	XUI_TEST_CHECK(xuiProgressSetTextTemplate(pProgress, "{value}") == XUI_OK &&
		xuiRenderPrepare(pContext) == XUI_OK, "dynamic data setup");
	iDraws = xuiTestSurfaceGetRectFillCount(pCache);
	XUI_TEST_CHECK(xuiProgressSetValue(pProgress, 269.0f) == XUI_OK &&
		xuiRenderPrepare(pContext) == XUI_OK &&
		xuiTestSurfaceGetRectFillCount(pCache) > iDraws &&
		strcmp(xuiProgressGetDisplayText(pProgress), "269") == 0,
		"text-only visual change rebuilds the progress cache");
	XUI_TEST_CHECK(xuiProgressSetTextTemplate(pProgress, "Working") == XUI_OK &&
		xuiTestSurfaceCreate(pProxyState, &pTexture, 4096, 4, XUI_SURFACE_ALPHA_PREMULTIPLIED) == XUI_OK,
		"texture with finer increments than the progress track");
	tPatch.pSurface = pTexture;
	XUI_TEST_CHECK(xuiProgressSetFillPatch(pProgress, &tPatch) == XUI_OK &&
		xuiProgressSetFillPatchMode(pProgress, XUI_PROGRESS_FILL_REVEAL) == XUI_OK &&
		xuiRenderPrepare(pContext) == XUI_OK, "textured progress cache setup");
	tOldSrc = xuiTestSurfaceGetLastSrc(pCache);
	XUI_TEST_CHECK(xuiProgressSetValue(pProgress, 270.0f) == XUI_OK &&
		xuiRenderPrepare(pContext) == XUI_OK && xuiProgressGetFillRect(pProgress).fW == 27 &&
		xuiTestSurfaceGetLastSrc(pCache).fW > tOldSrc.fW,
		"revealed texels can change even when the destination stays put");
	XUI_TEST_CHECK(xuiProgressClearFillPatch(pProgress) == XUI_OK &&
		xuiWidgetSetCacheRenderCallback(pProgress, __xuiProgressCustomCache,
			&iCustomDraws) == XUI_OK && xuiRenderPrepare(pContext) == XUI_OK &&
		iCustomDraws > 0, "custom progress cache setup");
	iDraws = iCustomDraws;
	XUI_TEST_CHECK(xuiProgressSetValue(pProgress, 271.0f) == XUI_OK &&
		xuiRenderPrepare(pContext) == XUI_OK && iCustomDraws > iDraws,
		"custom rendering still observes every value change");
	puts("128 same-pixel progress changes: no cache rebuilds; numeric revisions preserved");

cleanup:
	if ( pProgress != NULL ) xuiWidgetDestroy(pProgress);
	if ( pTexture != NULL ) pProxyState->tProxy.surfaceDestroy(&pProxyState->tProxy, pTexture);
	return !iFailed;
}

typedef struct xui_progress_parent_paint_t {
	xui_widget pProgress;
	float fValue;
	float fMax;
	int iDraws;
} xui_progress_parent_paint_t;

static int __xuiProgressAncestorCache(xui_widget pWidget, xui_draw_context pDraw,
	uint32_t iState, void* pUser)
{
	xui_progress_parent_paint_t* pPaint = (xui_progress_parent_paint_t*)pUser;
	(void)pWidget;
	(void)pDraw;
	(void)iState;
	pPaint->iDraws++;
	pPaint->fValue = xuiProgressGetValue(pPaint->pProgress);
	return xuiProgressGetRange(pPaint->pProgress, NULL, &pPaint->fMax);
}

static int __xuiProgressTestAncestorPixels(xui_test_proxy_state_t* pProxyState,
	xui_context pContext, xui_widget pRoot)
{
	const xui_progress_desc_t tDesc = {.iSize=sizeof(tDesc), .fMax=1000, .fValue=250};
	xui_cache_policy_t tPolicy = {.iSize=sizeof(tPolicy), .iPolicy=XUI_CACHE_POLICY_SUBTREE};
	xui_progress_parent_paint_t tPaint = {0};
	xui_widget pParent = NULL;
	xui_surface pTarget = NULL;
	int iDraws;
	int iFailed = 0;

	XUI_TEST_CHECK(xuiTestSurfaceCreate(pProxyState, &pTarget, 260, 180,
		XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED) == XUI_OK &&
		xuiWidgetCreate(pContext, &pParent) == XUI_OK &&
		xuiWidgetSetRect(pParent, (xui_rect_t){0, 0, 104, 24}) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pParent) == XUI_OK &&
		xuiProgressCreate(pContext, &tPaint.pProgress, &tDesc) == XUI_OK &&
		xuiWidgetSetRect(tPaint.pProgress, (xui_rect_t){0, 0, 100, 20}) == XUI_OK &&
		xuiWidgetAddChild(pParent, tPaint.pProgress) == XUI_OK &&
		xuiWidgetSetCacheRenderCallback(pParent, __xuiProgressAncestorCache, &tPaint) == XUI_OK &&
		xuiWidgetSetCachePolicy(pParent, &tPolicy) == XUI_OK &&
		xuiRender(pContext, pTarget, NULL, 0) == XUI_OK && tPaint.iDraws > 0 &&
		tPaint.fValue == 250 && tPaint.fMax == 1000, "ancestor subtree painter setup");
	iDraws = tPaint.iDraws;
	xuiClearDamage(pContext);
	XUI_TEST_CHECK(xuiProgressSetValue(tPaint.pProgress, 251) == XUI_OK && xuiHasDamage(pContext) &&
		xuiRender(pContext, pTarget, NULL, 0) == XUI_OK && tPaint.iDraws > iDraws && tPaint.fValue == 251 &&
		xuiProgressGetFillRect(tPaint.pProgress).fW == 25,
		"ancestor subtree painter sees stable-pixel value change");
	tPolicy.iPolicy = XUI_CACHE_POLICY_AUTO;
	XUI_TEST_CHECK(xuiWidgetSetCachePolicy(pParent, &tPolicy) == XUI_OK &&
		xuiRender(pContext, pTarget, NULL, 0) == XUI_OK, "automatic ancestor subtree painter setup");
	iDraws = tPaint.iDraws;
	xuiClearDamage(pContext);
	XUI_TEST_CHECK(xuiProgressSetRange(tPaint.pProgress, 0, 1001) == XUI_OK && xuiHasDamage(pContext) &&
		xuiRender(pContext, pTarget, NULL, 0) == XUI_OK && tPaint.iDraws > iDraws && tPaint.fMax == 1001 &&
		xuiProgressGetFillRect(tPaint.pProgress).fW == 25,
		"automatic ancestor subtree painter sees stable-pixel range change");

cleanup:
	if ( pParent != NULL ) xuiWidgetDestroy(pParent);
	if ( pTarget != NULL ) pProxyState->tProxy.surfaceDestroy(&pProxyState->tProxy, pTarget);
	return !iFailed;
}

int main(void)
{
	xui_test_proxy_state_t tState;
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pProgress;
	xui_widget pInvalid;
	xui_surface pCache;
	xui_surface pPatchSurface;
	xui_font pFont;
	xui_progress_desc_t tDesc;
	xui_nine_patch_t tPatch;
	xui_nine_patch_t tInvalidPatch;
	xui_accessible_node_t tNode;
	xui_style_property_t arrStyle[3];
	xui_layout_t tLayout;
	xui_layout_t tSavedLayout;
	xui_vec2_t tMeasured;
	xui_rect_t tRect;
	xallocationbudget* pBudget;
	xallocationscope tScope;
	uint32_t iAccessibilityRevision;
	float fMin;
	float fMax;
	int iFailed;
	int iRet;

	pContext = NULL;
	pRoot = NULL;
	pProgress = NULL;
	pInvalid = NULL;
	pPatchSurface = NULL;
	pFont = NULL;
	pBudget = NULL;
	iFailed = 0;
	xuiTestProxyInit(&tState);
	xuiTestProxyEnableFrameClock(&tState, 0.0);
	g_onSurfaceGeneration = tState.tProxy.surfaceGetGeneration;
	tState.tProxy.surfaceGetGeneration = __xuiProgressSurfaceGeneration;

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "context create");
	iRet = xuiSetProxy(pContext, &tState.tProxy);
	XUI_TEST_CHECK(iRet == XUI_OK, "proxy set");
	iRet = xuiInputViewport(pContext, 260.0f, 180.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport");
	iRet = tState.tProxy.fontLoadMemory(&tState.tProxy, &pFont, "body", 4, 16.0f, XUI_FONT_FORMAT_TTF);
	XUI_TEST_CHECK(iRet == XUI_OK && pFont != NULL, "font create");
	iRet = xuiSetDefaultFont(pContext, pFont);
	XUI_TEST_CHECK(iRet == XUI_OK, "default font");

	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK && pRoot != NULL, "root create");
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "root set");
	iRet = xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 260.0f, 180.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "root rect");
	XUI_TEST_CHECK(__xuiProgressTestAccessibleTextRefresh(pContext, pRoot, pFont), "accessible text refresh");
	XUI_TEST_CHECK(__xuiProgressTestClippedDefaultFont(), "clipped default font behavior");
	XUI_TEST_CHECK(__xuiProgressTestNoClipValue(), "no-clip Value fallback");
	XUI_TEST_CHECK(__xuiProgressTestAncestorPixels(&tState, pContext, pRoot), "ancestor painter regression");
	XUI_TEST_CHECK(__xuiProgressTestStablePixels(&tState, pContext, pRoot), "same-pixel progress regression");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pFont = pFont;
	tDesc.sText = "%1.0f%%";
	tDesc.fMin = 0.0f;
	tDesc.fMax = 100.0f;
	tDesc.fValue = 25.0f;
	iRet = xuiProgressCreate(pContext, &pProgress, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pProgress != NULL, "progress create");
	iRet = xuiWidgetSetRect(pProgress, (xui_rect_t){10.0f, 20.0f, 100.0f, 20.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "progress rect");
	iRet = xuiWidgetAddChild(pRoot, pProgress);
	XUI_TEST_CHECK(iRet == XUI_OK, "progress add");

	iRet = xuiWidgetMeasureContent(pProgress, (xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 120.0f && tMeasured.fY == 12.0f, "default measure");
	iRet = xuiWidgetMeasureContent(pProgress, (xui_vec2_t){73.0f, 7.0f}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 73.0f && tMeasured.fY == 7.0f,
		"horizontal measure respects finite constraints");
	XUI_TEST_CHECK(xuiProgressGetValue(pProgress) == 25.0f, "default value");
	XUI_TEST_CHECK(xuiProgressGetRate(pProgress) == 0.25f, "default rate");
	XUI_TEST_CHECK(strcmp(xuiProgressGetDisplayText(pProgress), "25%") == 0, "dynamic display text");
	memset(&tNode, 0, sizeof(tNode));
	tNode.iSize = sizeof(tNode);
	iRet = xuiWidgetGetAccessibleNode(pProgress, 0, &tNode);
	XUI_TEST_CHECK(iRet == XUI_OK && tNode.iRole == XUI_ACCESSIBLE_ROLE_PROGRESS &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_READONLY) != 0u &&
		tNode.iActions == 0u && !xuiWidgetGetFocusable(pProgress) && !xuiWidgetGetTabStop(pProgress) &&
		tNode.tRange.iSize == sizeof(tNode.tRange) &&
		tNode.tRange.fMin == 0.0 && tNode.tRange.fMax == 100.0 &&
		tNode.tRange.fValue == 25.0 && strcmp(tNode.sValue, "25%") == 0,
		"progress accessibility range");
	iAccessibilityRevision = xuiWidgetGetAccessibilityRevision(pProgress);
	tRect = xuiProgressGetFillRect(pProgress);
	XUI_TEST_CHECK(__xuiProgressRectEq(tRect, 0.0f, 0.0f, 25.0f, 20.0f), "left-to-right fill rect");
	XUI_TEST_CHECK(!xuiProgressGetIndeterminate(pProgress) &&
		xuiProgressGetMarqueeInterval(pProgress) == 1.5f, "marquee defaults");
	XUI_TEST_CHECK(xuiProgressSetMarqueeInterval(pProgress, 0.0f) == XUI_ERROR_INVALID_ARGUMENT &&
		xuiProgressSetMarqueeInterval(pProgress, NAN) == XUI_ERROR_INVALID_ARGUMENT,
		"invalid marquee interval rejected");
	iRet = xuiProgressSetMarqueeInterval(pProgress, 1.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiProgressGetMarqueeInterval(pProgress) == 1.0f,
		"set marquee interval");
	{
		int iFrameRequests = tState.iFrameRequestCount;
		iRet = xuiProgressSetIndeterminate(pProgress, 1);
		XUI_TEST_CHECK(iRet == XUI_OK && xuiProgressGetIndeterminate(pProgress) &&
			tState.iFrameRequestCount > iFrameRequests,
			"enable indeterminate progress");
	}
	tRect = xuiProgressGetFillRect(pProgress);
	XUI_TEST_CHECK(tRect.fW > 0 && tRect.fW < 100 && tRect.fH == 20,
		"indeterminate segment rect");
	memset(&tNode, 0, sizeof(tNode));
	tNode.iSize = sizeof(tNode);
	iRet = xuiWidgetGetAccessibleNode(pProgress, 0, &tNode);
	XUI_TEST_CHECK(iRet == XUI_OK && tNode.tRange.iSize == 0,
		"indeterminate accessibility omits numeric range");
	{
		int iFrameRequests = tState.iFrameRequestCount;
		iRet = xuiUpdate(pContext, 0.0f);
		XUI_TEST_CHECK(iRet == XUI_OK && tState.iFrameRequestCount > iFrameRequests,
			"stationary marquee requests the next animation frame");
	}
	iRet = xuiUpdate(pContext, 0.25f);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		!__xuiProgressRectEq(xuiProgressGetFillRect(pProgress), tRect.fX, tRect.fY, tRect.fW, tRect.fH),
		"marquee advances during update");
	{
		int iFrameRequests;
		uint32_t iSubpixelDirty;
		iRet = xuiProgressSetIndeterminate(pProgress, 0);
		if ( iRet == XUI_OK ) iRet = xuiProgressSetIndeterminate(pProgress, 1);
		if ( iRet == XUI_OK ) iRet = xuiRenderPrepare(pContext);
		XUI_TEST_CHECK(iRet == XUI_OK &&
			__xuiProgressRectEq(xuiProgressGetFillRect(pProgress), 35, 0, 30, 20),
			"marquee geometry after restart");
		xuiWidgetClearDirty(pProgress, XUI_WIDGET_DIRTY_ALL);
		iFrameRequests = tState.iFrameRequestCount;
		iRet = xuiUpdate(pContext, 0.001f);
		iSubpixelDirty = xuiWidgetGetDirtyFlags(pProgress);
		XUI_TEST_CHECK(iRet == XUI_OK && tState.iFrameRequestCount > iFrameRequests &&
			__xuiProgressRectEq(xuiProgressGetFillRect(pProgress), 35, 0, 30, 20),
			"subpixel motion keeps the frame request and visible geometry");
		iRet = xuiUpdate(pContext, 0.004f);
		XUI_TEST_CHECK(iRet == XUI_OK &&
			__xuiProgressRectEq(xuiProgressGetFillRect(pProgress), 36, 0, 30, 20),
			"marquee rounds both moving edges to the nearest pixel");
		XUI_TEST_CHECK((iSubpixelDirty & (XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER)) == 0 &&
			(xuiWidgetGetDirtyFlags(pProgress) & XUI_WIDGET_DIRTY_CACHE) != 0,
			"marquee repaints only when its pixels change");
		iRet = xuiProgressSetFillDirection(pProgress, XUI_PROGRESS_RIGHT_TO_LEFT);
		XUI_TEST_CHECK(iRet == XUI_OK &&
			__xuiProgressRectEq(xuiProgressGetFillRect(pProgress), 34, 0, 30, 20),
			"reverse marquee mirrors the snapped edges");
		iRet = xuiProgressSetFillDirection(pProgress, XUI_PROGRESS_BOTTOM_TO_TOP);
		if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(pProgress, (xui_rect_t){10, 20, 20, 100});
		XUI_TEST_CHECK(iRet == XUI_OK &&
			__xuiProgressRectEq(xuiProgressGetFillRect(pProgress), 0, 34, 20, 30),
			"vertical marquee uses the same edge geometry");
		iRet = xuiWidgetSetEnabled(pRoot, 0);
		iFrameRequests = tState.iFrameRequestCount;
		if ( iRet == XUI_OK ) iRet = xuiUpdate(pContext, 0.0f);
		XUI_TEST_CHECK(iRet == XUI_OK && tState.iFrameRequestCount > iFrameRequests &&
			xuiWidgetGetAccessibleNode(pProgress, 0, &tNode) == XUI_OK &&
			(tNode.iState & XUI_ACCESSIBLE_STATE_DISABLED) != 0u &&
			tNode.iActions == 0u && tNode.tRange.iSize == 0u,
			"disabled ancestor affects accessibility without stopping passive animation");
		XUI_TEST_CHECK(xuiWidgetSetEnabled(pRoot, 1) == XUI_OK, "re-enable progress ancestor");
		iRet = xuiWidgetSetVisible(pRoot, 0);
		iFrameRequests = tState.iFrameRequestCount;
		if ( iRet == XUI_OK ) iRet = xuiUpdate(pContext, 0.25f);
		XUI_TEST_CHECK(iRet == XUI_OK && tState.iFrameRequestCount == iFrameRequests &&
			__xuiProgressRectEq(xuiProgressGetFillRect(pProgress), 0, 34, 20, 30) &&
			xuiWidgetGetAccessibleNode(pProgress, 0, &tNode) == XUI_OK &&
			(tNode.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) != 0u,
			"hidden ancestor suspends animation and frame requests");
		iRet = xuiWidgetSetVisible(pRoot, 1);
		if ( iRet == XUI_OK ) iRet = xuiProgressSetFillDirection(pProgress, XUI_PROGRESS_LEFT_TO_RIGHT);
		if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(pProgress, (xui_rect_t){10, 20, 100, 20});
		XUI_TEST_CHECK(iRet == XUI_OK, "restore horizontal progress after marquee edges");
	}
	iRet = xuiProgressSetMarqueeInterval(pProgress, FLT_MIN);
	XUI_TEST_CHECK(iRet == XUI_OK, "minimum positive marquee interval");
	iRet = xuiUpdate(pContext, FLT_MAX);
	tRect = xuiProgressGetFillRect(pProgress);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiProgressFloatFinite(tRect.fX) &&
		__xuiProgressFloatFinite(tRect.fY) && __xuiProgressFloatFinite(tRect.fW) &&
		__xuiProgressFloatFinite(tRect.fH),
		"extreme marquee timing keeps finite geometry");
	iRet = xuiProgressSetMarqueeInterval(pProgress, 1.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore marquee interval");
	iRet = xuiProgressSetIndeterminate(pProgress, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiProgressGetIndeterminate(pProgress) &&
		__xuiProgressRectEq(xuiProgressGetFillRect(pProgress), 0.0f, 0.0f, 25.0f, 20.0f),
		"restore determinate progress");
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pProgress, 0, &tNode) == XUI_OK &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_READONLY) != 0u && tNode.iActions == 0u &&
		tNode.tRange.iSize == sizeof(tNode.tRange) && tNode.tRange.fValue == 25.0,
		"restoring determinate mode restores the read-only range");

	xuiTestSurfaceReset(xuiWidgetGetCacheSurface(pProgress, xuiWidgetGetStateId(pProgress)));
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render prepare");
	pCache = xuiWidgetGetCacheSurface(pProgress, xuiWidgetGetStateId(pProgress));
	XUI_TEST_CHECK(pCache != NULL, "cache surface");
	XUI_TEST_CHECK(xuiTestSurfaceGetRectFillCount(pCache) == 2, "track and fill draw count");
	XUI_TEST_CHECK(xuiTestSurfaceGetTextDrawCount(pCache) == 2,
		"partial fill draws clipped fill text");
	XUI_TEST_CHECK(xuiTestSurfaceGetLastTextColor(pCache) == XUI_COLOR_WHITE &&
		tState.iDrawClipGetCount > 0 && tState.iDrawClipSetCount > 0 &&
		tState.iDrawClipClearCount > 0 && !tState.bLastDrawClipActive,
		"partial fill text uses and restores draw clip");
	XUI_TEST_CHECK(__xuiProgressRectEq(xuiTestSurfaceGetLastTextRect(pCache), 0.0f, 0.0f, 100.0f, 20.0f), "base text rect");

	iRet = xuiProgressSetRange(pProgress, 100.0f, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "swap range");
	iRet = xuiProgressGetRange(pProgress, &fMin, &fMax);
	XUI_TEST_CHECK(iRet == XUI_OK && fMin == 0.0f && fMax == 100.0f, "range normalized");
	iRet = xuiProgressSetValue(pProgress, 130.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiProgressGetValue(pProgress) == 100.0f && xuiProgressGetRate(pProgress) == 1.0f, "value clamp high");
	xuiTestSurfaceReset(pCache);
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render full text");
	pCache = xuiWidgetGetCacheSurface(pProgress, xuiWidgetGetStateId(pProgress));
	XUI_TEST_CHECK(xuiTestSurfaceGetTextDrawCount(pCache) == 2, "full fill text count");
	XUI_TEST_CHECK(xuiTestSurfaceGetLastTextColor(pCache) == XUI_COLOR_WHITE, "full fill text color");
	iRet = xuiProgressSetValue(pProgress, 40.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiProgressGetDisplayText(pProgress), "40%") == 0, "dynamic text update");
	iRet = xuiUpdate(pContext, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiWidgetGetAccessibilityRevision(pProgress) > iAccessibilityRevision,
		"value updates accessibility");
	iRet = xuiProgressSetRange(pProgress, -FLT_MAX, FLT_MAX);
	XUI_TEST_CHECK(iRet == XUI_OK, "wide finite range");
	iRet = xuiProgressSetValue(pProgress, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && isfinite(xuiProgressGetRate(pProgress)) && xuiProgressGetRate(pProgress) == 0.5f, "wide range rate finite");
	iRet = xuiProgressSetRange(pProgress, FLT_MAX, FLT_MAX);
	XUI_TEST_CHECK(iRet == XUI_OK, "equal maximum range normalized");
	iRet = xuiProgressGetRange(pProgress, &fMin, &fMax);
	XUI_TEST_CHECK(iRet == XUI_OK && isfinite(fMin) && isfinite(fMax) && fMin < fMax, "equal maximum range remains finite");
	iRet = xuiProgressSetRange(pProgress, 0.0f, 100.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore range");
	iRet = xuiProgressSetValue(pProgress, 40.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore value");

	iRet = xuiProgressSetFillDirection(pProgress, XUI_PROGRESS_RIGHT_TO_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "right-to-left");
	tRect = xuiProgressGetFillRect(pProgress);
	XUI_TEST_CHECK(__xuiProgressRectEq(tRect, 60.0f, 0.0f, 40.0f, 20.0f), "right-to-left fill rect");
	iRet = xuiProgressSetFillDirection(pProgress, XUI_PROGRESS_BOTTOM_TO_TOP);
	XUI_TEST_CHECK(iRet == XUI_OK, "bottom-to-top");
	memset(&tNode, 0, sizeof(tNode));
	tNode.iSize = sizeof(tNode);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pProgress, 0, &tNode) == XUI_OK &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_VERTICAL) != 0u, "vertical progress accessibility");
	iRet = xuiWidgetSetRect(pProgress, (xui_rect_t){10.0f, 20.0f, 20.0f, 100.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "vertical rect");
	iRet = xuiWidgetMeasureContent(pProgress, (xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 12.0f && tMeasured.fY == 120.0f, "vertical measure");
	iRet = xuiWidgetMeasureContent(pProgress, (xui_vec2_t){7.0f, 73.0f}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 7.0f && tMeasured.fY == 73.0f,
		"vertical measure respects finite constraints");
	tRect = xuiProgressGetFillRect(pProgress);
	XUI_TEST_CHECK(__xuiProgressRectEq(tRect, 0.0f, 60.0f, 20.0f, 40.0f), "bottom-to-top fill rect");
	iRet = xuiProgressSetFillDirection(pProgress, XUI_PROGRESS_TOP_TO_BOTTOM);
	XUI_TEST_CHECK(iRet == XUI_OK, "top-to-bottom");
	tRect = xuiProgressGetFillRect(pProgress);
	XUI_TEST_CHECK(__xuiProgressRectEq(tRect, 0.0f, 0.0f, 20.0f, 40.0f), "top-to-bottom fill rect");
	tSavedLayout = xuiWidgetGetLayout(pProgress);
	tLayout = tSavedLayout;
	tLayout.tPadding = (xui_thickness_t){60.0f, 20.0f, 60.0f, 20.0f};
	iRet = xuiWidgetSetRect(pProgress, (xui_rect_t){10.0f, 20.0f, 100.0f, 20.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "empty content rect widget size");
	iRet = xuiWidgetSetLayout(pProgress, &tLayout);
	XUI_TEST_CHECK(iRet == XUI_OK, "empty content rect padding");
	tRect = xuiProgressGetFillRect(pProgress);
	XUI_TEST_CHECK(tRect.fW == 0.0f && tRect.fH == 0.0f,
		"collapsed content rect does not fall back to widget bounds");
	iRet = xuiWidgetSetLayout(pProgress, &tSavedLayout);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore progress layout");

	iRet = xuiProgressSetTextTemplate(pProgress, "{{{value}}}/{max} {percent}%");
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiProgressGetDisplayText(pProgress), "{40}/100 40%") == 0,
		"named template tokens and escaping");
	iRet = xuiProgressSetTextTemplate(pProgress, "{{value}} %% {{percent}}");
	XUI_TEST_CHECK(iRet == XUI_OK &&
		strcmp(xuiProgressGetDisplayText(pProgress), "{value} % {percent}") == 0,
		"escaped named tokens remain static literals");
	memset(&tScope, 0, sizeof(tScope));
	XUI_TEST_CHECK(xrtAllocationBudgetCreate(1u, &pBudget),
		"create escaped template allocation budget");
	XUI_TEST_CHECK(xrtAllocationBudgetEnter(pBudget, &tScope),
		"enter escaped template allocation budget");
	{
		int iFirst = xuiProgressSetValue(pProgress, 41.0f);
		int iSecond = xuiProgressSetRange(pProgress, 0.0f, 200.0f);
		XUI_TEST_CHECK(xrtAllocationBudgetLeave(&tScope),
			"leave escaped template allocation budget");
		xrtAllocationBudgetFree(pBudget);
		pBudget = NULL;
		XUI_TEST_CHECK(iFirst == XUI_OK && iSecond == XUI_OK &&
			strcmp(xuiProgressGetDisplayText(pProgress), "{value} % {percent}") == 0,
			"escaped static template updates without heap churn");
	}
	XUI_TEST_CHECK(xuiProgressSetRange(pProgress, 0.0f, 100.0f) == XUI_OK &&
		xuiProgressSetValue(pProgress, 40.0f) == XUI_OK,
		"restore range after escaped template test");
	iRet = xuiProgressSetTextTemplate(pProgress, "{value} / {max}");
	XUI_TEST_CHECK(iRet == XUI_OK &&
		strcmp(xuiProgressGetDisplayText(pProgress), "40 / 100") == 0,
		"dynamic template prepared");
	memset(&tScope, 0, sizeof(tScope));
	XUI_TEST_CHECK(xrtAllocationBudgetCreate(1u, &pBudget),
		"create dynamic reuse allocation budget");
	XUI_TEST_CHECK(xrtAllocationBudgetEnter(pBudget, &tScope),
		"enter dynamic reuse allocation budget");
	{
		int iFirst = xuiProgressSetValue(pProgress, 41.0f);
		int iSecond = xuiProgressSetValue(pProgress, 42.0f);
		int iThird = xuiProgressSetRange(pProgress, 0.0f, 200.0f);
		XUI_TEST_CHECK(xrtAllocationBudgetLeave(&tScope),
			"leave dynamic reuse allocation budget");
		xrtAllocationBudgetFree(pBudget);
		pBudget = NULL;
		XUI_TEST_CHECK(iFirst == XUI_OK && iSecond == XUI_OK && iThird == XUI_OK &&
			strcmp(xuiProgressGetDisplayText(pProgress), "42 / 200") == 0,
			"dynamic template reuses display capacity");
	}
	XUI_TEST_CHECK(xuiProgressSetRange(pProgress, -FLT_MAX, FLT_MAX) == XUI_OK &&
		xuiProgressSetValue(pProgress, 0.0f) == XUI_OK,
		"prepare dynamic growth range");
	iRet = xuiProgressSetTextTemplate(pProgress,
		"{value}{value}{value}{value}{value}{value}{value}{value}");
	XUI_TEST_CHECK(iRet == XUI_OK &&
		strcmp(xuiProgressGetDisplayText(pProgress), "00000000") == 0,
		"prepare compact repeated template");
	memset(&tScope, 0, sizeof(tScope));
	XUI_TEST_CHECK(xrtAllocationBudgetCreate(1u, &pBudget),
		"create dynamic growth allocation budget");
	XUI_TEST_CHECK(xrtAllocationBudgetEnter(pBudget, &tScope),
		"enter dynamic growth allocation budget");
	iRet = xuiProgressSetValue(pProgress, FLT_MAX);
	XUI_TEST_CHECK(xrtAllocationBudgetLeave(&tScope),
		"leave dynamic growth allocation budget");
	xrtAllocationBudgetFree(pBudget);
	pBudget = NULL;
	XUI_TEST_CHECK(iRet == XUI_ERROR_OUT_OF_MEMORY &&
		xuiProgressGetValue(pProgress) == 0.0f &&
		strcmp(xuiProgressGetDisplayText(pProgress), "00000000") == 0,
		"dynamic display growth failure is atomic");
	XUI_TEST_CHECK(xuiProgressSetRange(pProgress, 0.0f, 100.0f) == XUI_OK &&
		xuiProgressSetValue(pProgress, 40.0f) == XUI_OK,
		"restore range after dynamic growth test");
	iRet = xuiProgressSetTextTemplate(pProgress, "Loading");
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiProgressGetDisplayText(pProgress), "Loading") == 0, "static text");
	iRet = xuiProgressSetTextTemplate(pProgress, "Progress %s");
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiProgressGetDisplayText(pProgress), "Progress %s") == 0, "unsafe format literal");
	iRet = xuiProgressSetTextTemplate(pProgress, "%05.1f%%");
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiProgressGetDisplayText(pProgress), "040.0%") == 0,
		"zero-padded percentage format");
	iRet = xuiProgressSetTextTemplate(pProgress, "Progress %05d");
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiProgressGetDisplayText(pProgress), "Progress %05d") == 0,
		"unsupported formatted token remains literal");
	memset(&tScope, 0, sizeof(tScope));
	XUI_TEST_CHECK(xrtAllocationBudgetCreate(1u, &pBudget), "create static text allocation budget");
	XUI_TEST_CHECK(xrtAllocationBudgetEnter(pBudget, &tScope), "enter static text allocation budget");
	{
		int iFirst = xuiProgressSetValue(pProgress, 41.0f);
		int iSecond = xuiProgressSetValue(pProgress, 42.0f);
		int iThird = xuiProgressSetRange(pProgress, 0.0f, 200.0f);
		XUI_TEST_CHECK(xrtAllocationBudgetLeave(&tScope), "leave static text allocation budget");
		xrtAllocationBudgetFree(pBudget);
		pBudget = NULL;
		XUI_TEST_CHECK(iFirst == XUI_OK && iSecond == XUI_OK && iThird == XUI_OK &&
			strcmp(xuiProgressGetDisplayText(pProgress), "Progress %05d") == 0,
			"static progress text updates without heap churn");
	}
	iRet = xuiProgressSetRange(pProgress, 0.0f, 100.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore range after static text test");
	iRet = xuiProgressSetValue(pProgress, 40.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore value after static text test");
	iRet = xuiProgressSetTextTemplate(pProgress, "Progress %s");
	XUI_TEST_CHECK(iRet == XUI_OK, "restore unsafe literal template");
	memset(&tScope, 0, sizeof(tScope));
	XUI_TEST_CHECK(xrtAllocationBudgetCreate(1u, &pBudget), "create allocation budget");
	XUI_TEST_CHECK(xrtAllocationBudgetEnter(pBudget, &tScope), "enter allocation budget");
	iRet = xuiProgressSetText(pProgress, NULL, "{value} / {max}");
	XUI_TEST_CHECK(xrtAllocationBudgetLeave(&tScope), "leave allocation budget");
	xrtAllocationBudgetFree(pBudget);
	pBudget = NULL;
	XUI_TEST_CHECK(iRet == XUI_ERROR_OUT_OF_MEMORY && xuiProgressGetFont(pProgress) == pFont &&
		strcmp(xuiProgressGetTextTemplate(pProgress), "Progress %s") == 0 &&
		strcmp(xuiProgressGetDisplayText(pProgress), "Progress %s") == 0,
		"set text allocation failure is atomic");
	iRet = xuiProgressSetTextTemplate(pProgress, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiProgressGetTextTemplate(pProgress) == NULL && xuiProgressGetDisplayText(pProgress) == NULL, "clear text");

	arrStyle[0] = __xuiProgressStyleProp("progress.fill_direction", __xuiProgressStyleInt(XUI_PROGRESS_RIGHT_TO_LEFT));
	arrStyle[1] = __xuiProgressStyleProp("progress.track_color", __xuiProgressStyleColor(XUI_COLOR_RGBA(20, 40, 60, 255)));
	arrStyle[2] = __xuiProgressStyleProp("progress.fill_color", __xuiProgressStyleColor(XUI_COLOR_RGBA(70, 100, 140, 255)));
	iRet = xuiWidgetSetInlineStyle(pProgress, arrStyle, 3);
	XUI_TEST_CHECK(iRet == XUI_OK, "inline style");
	memset(&tNode, 0, sizeof(tNode));
	tNode.iSize = sizeof(tNode);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pProgress, 0, &tNode) == XUI_OK &&
		(tNode.iState & XUI_ACCESSIBLE_STATE_VERTICAL) == 0u, "style direction controls accessible orientation");
	iRet = xuiWidgetSetRect(pProgress, (xui_rect_t){10.0f, 20.0f, 100.0f, 20.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "style rect");
	tRect = xuiProgressGetFillRect(pProgress);
	XUI_TEST_CHECK(__xuiProgressRectEq(tRect, 60.0f, 0.0f, 40.0f, 20.0f), "style direction fill rect");
	xuiTestSurfaceReset(pCache);
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render style");
	pCache = xuiWidgetGetCacheSurface(pProgress, xuiWidgetGetStateId(pProgress));
	XUI_TEST_CHECK(xuiTestSurfaceGetLastColor(pCache) == XUI_COLOR_RGBA(70, 100, 140, 255), "style fill color");

	iRet = xuiTestSurfaceCreate(&tState, &pPatchSurface, 16, 8, XUI_SURFACE_ALPHA_PREMULTIPLIED);
	XUI_TEST_CHECK(iRet == XUI_OK && pPatchSurface != NULL, "patch surface");
	memset(&tPatch, 0, sizeof(tPatch));
	tPatch.iSize = sizeof(tPatch);
	tPatch.pSurface = pPatchSurface;
	tPatch.iColor = XUI_COLOR_WHITE;
	tPatch.iMode = XUI_NINE_PATCH_STRETCH;
	{
		xerror* pAmbient = xrtErrorCreate(XERR_STATE, "progress-test", 27, "prior operation failed");
		xerror* pAfter;
		int bPreserved;
		XUI_TEST_CHECK(pAmbient != NULL, "create entry diagnostic");
		xrtSetErrorTake(pAmbient);
		iRet = xuiProgressSetTrackPatch(pProgress, &tPatch);
		pAfter = xrtTakeError();
		bPreserved = (pAfter == pAmbient);
		xrtErrorFree(pAfter);
		if ( iRet != XUI_OK ) printf("track patch returned %d\n", iRet);
		XUI_TEST_CHECK(iRet == XUI_OK && bPreserved && xuiProgressHasTrackPatch(pProgress),
			"track patch succeeds without consuming the prior diagnostic");
	}
	g_pReenterTrackPatch = pProgress;
	iRet = xuiProgressSetTrackPatch(pProgress, &tPatch);
	XUI_TEST_CHECK(iRet == XUI_OK && g_pReenterTrackPatch == NULL &&
		g_iReenterTrackResult == XUI_ERROR_BUSY && xuiProgressHasTrackPatch(pProgress),
		"generation callback cannot change the same track patch while it is being checked");
	{
		xerror* pError;
		int bReported;
		g_bFailSurfaceGeneration = 1;
		iRet = xuiProgressSetFillPatch(pProgress, &tPatch);
		g_bFailSurfaceGeneration = 0;
		pError = xrtTakeError();
		bReported = (pError != NULL);
		xrtErrorFree(pError);
		XUI_TEST_CHECK(iRet == XUI_ERROR_CALLBACK_FAILED && bReported && !xuiProgressHasFillPatch(pProgress),
			"fill patch refuses a new callback diagnostic without partial publication");
	}
	iRet = xuiProgressSetFillPatch(pProgress, &tPatch);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiProgressHasFillPatch(pProgress), "fill patch");
	iRet = xuiProgressSetFillPatchMode(pProgress, XUI_PROGRESS_FILL_REVEAL);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiProgressGetFillPatchMode(pProgress) == XUI_PROGRESS_FILL_REVEAL, "reveal mode");
	iRet = xuiProgressSetValue(pProgress, 50.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "patch value");
	xuiTestSurfaceReset(pCache);
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render patch");
	pCache = xuiWidgetGetCacheSurface(pProgress, xuiWidgetGetStateId(pProgress));
	XUI_TEST_CHECK(xuiTestSurfaceGetDrawCount(pCache) >= 2, "patch draw count");
	XUI_TEST_CHECK(__xuiProgressRectEq(xuiTestSurfaceGetLastSrc(pCache), 8.0f, 0.0f, 8.0f, 8.0f), "reveal patch src");
	XUI_TEST_CHECK(__xuiProgressRectEq(xuiTestSurfaceGetLastDst(pCache), 50.0f, 0.0f, 50.0f, 20.0f), "reveal patch dst");
	{
		static const struct {
			int iDirection;
			float fValue;
			xui_rect_t tSrc;
			xui_rect_t tDst;
		} arrReveal[] = {
			{XUI_PROGRESS_LEFT_TO_RIGHT, 2.0f, {3, 2, 1, 4}, {0, 0, 2, 100}},
			{XUI_PROGRESS_RIGHT_TO_LEFT, 2.0f, {10, 2, 1, 4}, {98, 0, 2, 100}},
			{XUI_PROGRESS_TOP_TO_BOTTOM, 2.0f, {3, 2, 8, 1}, {0, 0, 100, 2}},
			{XUI_PROGRESS_BOTTOM_TO_TOP, 2.0f, {3, 5, 8, 1}, {0, 98, 100, 2}},
			{XUI_PROGRESS_RIGHT_TO_LEFT, 20.0f, {9, 2, 2, 4}, {80, 0, 20, 100}},
			{XUI_PROGRESS_BOTTOM_TO_TOP, 100.0f, {3, 2, 8, 4}, {0, 0, 100, 100}},
			{XUI_PROGRESS_LEFT_TO_RIGHT, 0.0f, {0, 0, 16, 8}, {0, 0, 100, 100}}
		};
		xui_nine_patch_t tRevealPatch = tPatch;
		size_t iPassed = 0u;
		tRevealPatch.tSrc = (xui_rect_t){3, 2, 8, 4};
		XUI_TEST_CHECK(xuiWidgetSetRect(pProgress, (xui_rect_t){10, 20, 100, 100}) == XUI_OK &&
			xuiProgressSetFillPatch(pProgress, &tRevealPatch) == XUI_OK, "set up reveal crop cases");
		for ( size_t i = 0u; i < sizeof(arrReveal) / sizeof(arrReveal[0]); i++ ) {
			xui_rect_t tSrc = arrReveal[i].tSrc;
			xui_rect_t tDst = arrReveal[i].tDst;
			arrStyle[0].tValue = __xuiProgressStyleInt(arrReveal[i].iDirection);
			XUI_TEST_CHECK(xuiWidgetSetInlineStyle(pProgress, arrStyle, 3) == XUI_OK &&
				xuiProgressSetValue(pProgress, arrReveal[i].fValue) == XUI_OK, "set reveal crop case");
			xuiTestSurfaceReset(xuiWidgetGetCacheSurface(pProgress, xuiWidgetGetStateId(pProgress)));
			XUI_TEST_CHECK(xuiRenderPrepare(pContext) == XUI_OK, "render reveal crop case");
			pCache = xuiWidgetGetCacheSurface(pProgress, xuiWidgetGetStateId(pProgress));
			if ( xuiTestSurfaceGetDrawCount(pCache) == (arrReveal[i].fValue > 0.0f ? 2 : 1) &&
			     __xuiProgressRectEq(xuiTestSurfaceGetLastSrc(pCache), tSrc.fX, tSrc.fY, tSrc.fW, tSrc.fH) &&
			     __xuiProgressRectEq(xuiTestSurfaceGetLastDst(pCache), tDst.fX, tDst.fY, tDst.fW, tDst.fH) ) {
				iPassed++;
			} else {
				printf("reveal crop mismatch: direction %d at %.0f%% (%d surface draws)\n",
					arrReveal[i].iDirection, arrReveal[i].fValue, xuiTestSurfaceGetDrawCount(pCache));
			}
		}
		printf("reveal crop cases: %zu/%zu passed\n", iPassed, sizeof(arrReveal) / sizeof(arrReveal[0]));
		if ( iPassed != sizeof(arrReveal) / sizeof(arrReveal[0]) ) iFailed = 1;
		xuiTestSurfaceReset(pCache);
		XUI_TEST_CHECK(xuiProgressSetIndeterminate(pProgress, 1) == XUI_OK &&
			xuiRenderPrepare(pContext) == XUI_OK, "render marquee with reveal patch");
		pCache = xuiWidgetGetCacheSurface(pProgress, xuiWidgetGetStateId(pProgress));
		XUI_TEST_CHECK(xuiTestSurfaceGetDrawCount(pCache) == 2 &&
			__xuiProgressRectEq(xuiTestSurfaceGetLastSrc(pCache), 3, 2, 8, 4) &&
			__xuiProgressRectEq(xuiTestSurfaceGetLastDst(pCache), 35, 0, 30, 100),
			"marquee draws the full reveal patch independently of the numeric value");
		arrStyle[0].tValue = __xuiProgressStyleInt(XUI_PROGRESS_RIGHT_TO_LEFT);
		XUI_TEST_CHECK(xuiProgressSetIndeterminate(pProgress, 0) == XUI_OK &&
			xuiWidgetSetInlineStyle(pProgress, arrStyle, 3) == XUI_OK &&
			xuiWidgetSetRect(pProgress, (xui_rect_t){10, 20, 100, 20}) == XUI_OK &&
			xuiProgressSetFillPatch(pProgress, &tPatch) == XUI_OK &&
			xuiProgressSetValue(pProgress, 50.0f) == XUI_OK &&
			xuiRenderPrepare(pContext) == XUI_OK, "restore reveal patch setup");
		pCache = xuiWidgetGetCacheSurface(pProgress, xuiWidgetGetStateId(pProgress));
	}
	{
		int iDrawCount = xuiTestSurfaceGetDrawCount(pCache);
		tPatch.iSize = 0;
		XUI_TEST_CHECK(xuiProgressSetTrackPatch(pProgress, &tPatch) == XUI_OK &&
			xuiProgressSetFillPatch(pProgress, &tPatch) == XUI_OK,
			"repeat equivalent patches");
		XUI_TEST_CHECK(xuiRenderPrepare(pContext) == XUI_OK &&
			xuiTestSurfaceGetDrawCount(pCache) == iDrawCount,
			"equivalent patches do not rebuild cache");
		tPatch.iSize = sizeof(tPatch);
	}
	{
		int iDrawCount = xuiTestSurfaceGetDrawCount(pCache);
		iRet = tState.tProxy.surfaceUpdateRGBA(&tState.tProxy, pPatchSurface,
			(xui_rect_i_t){0, 0, 1, 1}, NULL, 0);
		XUI_TEST_CHECK(iRet == XUI_OK, "patch surface update");
		iRet = xuiUpdate(pContext, 0.016f);
		XUI_TEST_CHECK(iRet == XUI_OK, "update after patch surface update");
		iRet = xuiRenderPrepare(pContext);
		XUI_TEST_CHECK(iRet == XUI_OK, "render after patch surface update");
		XUI_TEST_CHECK(xuiTestSurfaceGetDrawCount(pCache) > iDrawCount, "patch generation invalidates progress cache");
	}
	tPatch.tSlice = (xui_thickness_t){32, 16, 32, 16};
	iRet = xuiProgressSetTrackPatch(pProgress, &tPatch);
	XUI_TEST_CHECK(iRet == XUI_OK, "oversized patch slices accepted");
	iRet = xuiProgressClearFillPatch(pProgress);
	XUI_TEST_CHECK(iRet == XUI_OK, "clear fill patch for slice test");
	xuiTestSurfaceReset(pCache);
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render oversized patch slices");
	tRect = xuiTestSurfaceGetLastSrc(pCache);
	XUI_TEST_CHECK(tRect.fX >= 0 && tRect.fY >= 0 && tRect.fW >= 0 && tRect.fH >= 0 &&
		tRect.fX + tRect.fW <= 16 && tRect.fY + tRect.fH <= 8,
		"oversized slices clamp source rectangles");
	tPatch.tSlice = (xui_thickness_t){0, 0, 0, 0};
	iRet = xuiProgressSetFillPatch(pProgress, &tPatch);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore fill patch");
	tPatch.tSrc = (xui_rect_t){0, 0, 1, 1};
	tPatch.iMode = XUI_NINE_PATCH_TILE;
	iRet = xuiProgressSetTrackPatch(pProgress, &tPatch);
	XUI_TEST_CHECK(iRet == XUI_OK, "tiny tile patch accepted");
	iRet = xuiProgressClearFillPatch(pProgress);
	XUI_TEST_CHECK(iRet == XUI_OK, "clear fill patch for tile budget test");
	xuiTestSurfaceReset(pCache);
	iRet = xuiWidgetSetRect(pProgress, (xui_rect_t){10, 20, 200, 100});
	XUI_TEST_CHECK(iRet == XUI_OK, "large destination for tile budget test");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render tiny tile patch");
	pCache = xuiWidgetGetCacheSurface(pProgress, xuiWidgetGetStateId(pProgress));
	XUI_TEST_CHECK(xuiTestSurfaceGetDrawCount(pCache) <= 4,
		"one-pixel tile falls back before exceeding draw budget");
	iRet = xuiWidgetSetRect(pProgress, (xui_rect_t){10, 20, 100, 20});
	XUI_TEST_CHECK(iRet == XUI_OK, "restore rect after tile budget test");
	tPatch.tSrc = (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	tPatch.iMode = XUI_NINE_PATCH_STRETCH;
	XUI_TEST_CHECK(xuiProgressSetTrackPatch(pProgress, &tPatch) == XUI_OK &&
		xuiProgressSetFillPatch(pProgress, &tPatch) == XUI_OK,
		"restore progress patches after tile budget test");

	iRet = xuiProgressSetFillDirection(pProgress, 99);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "invalid direction");
	iRet = xuiProgressSetFillPatchMode(pProgress, 99);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "invalid patch mode");
	iRet = xuiProgressSetRange(pProgress, NAN, 100.0f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "nan range rejected");
	iRet = xuiProgressSetValue(pProgress, INFINITY);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && xuiProgressGetValue(pProgress) == 50.0f, "infinite value rejected");
	tInvalidPatch = tPatch;
	tInvalidPatch.tSrc.fW = -1;
	iRet = xuiProgressSetTrackPatch(pProgress, &tInvalidPatch);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "negative patch source rejected");
	XUI_TEST_CHECK(xuiProgressHasTrackPatch(pProgress), "invalid track patch preserves prior state");
	tInvalidPatch = tPatch;
	tInvalidPatch.tSrc = (xui_rect_t){0, 0, 0, 8};
	iRet = xuiProgressSetTrackPatch(pProgress, &tInvalidPatch);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT &&
		xuiProgressHasTrackPatch(pProgress),
		"mismatched track patch source rejected without mutation");
	tInvalidPatch = tPatch;
	tInvalidPatch.tSlice.fLeft = -1;
	iRet = xuiProgressSetFillPatch(pProgress, &tInvalidPatch);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "negative patch slice rejected");
	XUI_TEST_CHECK(xuiProgressHasFillPatch(pProgress), "invalid fill patch preserves prior state");
	tInvalidPatch = tPatch;
	tInvalidPatch.tSrc = (xui_rect_t){0, 0, 8, 0};
	iRet = xuiProgressSetFillPatch(pProgress, &tInvalidPatch);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT &&
		xuiProgressHasFillPatch(pProgress),
		"mismatched fill patch source rejected without mutation");
	tInvalidPatch = tPatch;
	tInvalidPatch.tSrc = (xui_rect_t){(int)XUI_LAYOUT_UNBOUNDED, 0, 1, 1};
	iRet = xuiProgressSetTrackPatch(pProgress, &tInvalidPatch);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT,
		"patch source extent beyond geometry bound rejected");
	tInvalidPatch = tPatch;
	tInvalidPatch.tSlice = (xui_thickness_t){(int)XUI_LAYOUT_UNBOUNDED, 0, 1, 0};
	iRet = xuiProgressSetFillPatch(pProgress, &tInvalidPatch);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT,
		"combined patch slice beyond geometry bound rejected");
	tDesc.bHasTrackPatch = 1;
	tDesc.tTrackPatch = tPatch;
	tDesc.tTrackPatch.tSrc = (xui_rect_t){0, 0, 0, 8};
	pInvalid = pRoot;
	iRet = xuiProgressCreate(pContext, &pInvalid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL,
		"mismatched descriptor patch source rejected");
	tDesc.bHasTrackPatch = 0;
	tDesc.fMin = NAN;
	pInvalid = pRoot;
	iRet = xuiProgressCreate(pContext, &pInvalid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL, "nan descriptor rejected");
	XUI_TEST_CHECK(xuiProgressSetIndeterminate(pProgress, 1) == XUI_OK &&
		xuiWidgetDestroyChecked(pProgress) == XUI_OK && xuiWidgetGetFirstChild(pRoot) == NULL,
		"destroy progress with an active marquee");
	{
		int iFrameRequests = tState.iFrameRequestCount;
		XUI_TEST_CHECK(xuiUpdate(pContext, 0.25f) == XUI_OK && tState.iFrameRequestCount == iFrameRequests,
			"destroyed marquee does not request another frame");
	}

cleanup:
	if ( pBudget != NULL ) {
		xrtAllocationBudgetFree(pBudget);
	}
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	if ( pPatchSurface != NULL ) {
		tState.tProxy.surfaceDestroy(&tState.tProxy, pPatchSurface);
	}
	if ( pFont != NULL ) {
		tState.tProxy.fontDestroy(&tState.tProxy, pFont);
	}
	if ( iFailed ) {
		return 1;
	}
	printf("xui_progress_test passed\n");
	return 0;
}
