#include "xui.h"
#include "xui_test_proxy.h"

#if defined(_WIN32)
#include "xge.h"
#endif

#include <math.h>
#include <stdio.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_separator_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

static int __xuiSeparatorRectEq(xui_rect_t tRect, float fX, float fY, float fW, float fH)
{
	return (tRect.fX == fX) && (tRect.fY == fY) && (tRect.fW == fW) && (tRect.fH == fH);
}

static xui_style_value_t __xuiSeparatorStyleColor(uint32_t iColor)
{
	xui_style_value_t tValue;

	memset(&tValue, 0, sizeof(tValue));
	tValue.iSize = sizeof(tValue);
	tValue.iType = XUI_STYLE_VALUE_COLOR;
	tValue.iColor = iColor;
	return tValue;
}

static xui_style_value_t __xuiSeparatorStyleFloat(float fValue)
{
	xui_style_value_t tValue;

	memset(&tValue, 0, sizeof(tValue));
	tValue.iSize = sizeof(tValue);
	tValue.iType = XUI_STYLE_VALUE_FLOAT;
	tValue.fFloat = fValue;
	return tValue;
}

static xui_style_value_t __xuiSeparatorStyleInt(int iValue)
{
	xui_style_value_t tValue;

	memset(&tValue, 0, sizeof(tValue));
	tValue.iSize = sizeof(tValue);
	tValue.iType = XUI_STYLE_VALUE_INT;
	tValue.iInt = iValue;
	return tValue;
}

static xui_style_property_t __xuiSeparatorStyleProp(const char* sName, xui_style_value_t tValue)
{
	xui_style_property_t tProp;

	memset(&tProp, 0, sizeof(tProp));
	tProp.iSize = sizeof(tProp);
	tProp.sName = sName;
	tProp.tValue = tValue;
	return tProp;
}

static int __xuiSeparatorExisting(void)
{
	xui_test_proxy_state_t tState;
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pSeparator;
	xui_widget pInvalidSeparator;
	xui_surface pCache;
	xui_separator_desc_t tDesc;
	xui_separator_desc_t tInvalidDesc;
	xui_accessible_node_t tAccessible;
	xui_style_property_t arrStyle[4];
	xui_vec2_t tMeasured;
	xui_rect_t tRect;
	int iDestroyBefore;
	int iFailed;
	int iRet;

	pContext = NULL;
	pRoot = NULL;
	pSeparator = NULL;
	pInvalidSeparator = NULL;
	iFailed = 0;
	xuiTestProxyInit(&tState);

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "context create");
	iRet = xuiSetProxy(pContext, &tState.tProxy);
	XUI_TEST_CHECK(iRet == XUI_OK, "proxy set");
	iRet = xuiInputViewport(pContext, 240.0f, 160.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport");

	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK && pRoot != NULL, "root create");
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "root set");
	iRet = xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 240.0f, 160.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "root rect");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	iRet = xuiSeparatorCreate(pContext, &pSeparator, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pSeparator != NULL, "separator create");
	iRet = xuiWidgetSetRect(pSeparator, (xui_rect_t){20.0f, 20.0f, 100.0f, 14.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "separator rect");
	iRet = xuiWidgetAddChild(pRoot, pSeparator);
	XUI_TEST_CHECK(iRet == XUI_OK, "separator add");

	iRet = xuiWidgetMeasureContent(pSeparator, (xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 0.0f && tMeasured.fY == 1.0f, "default measure");
	iRet = xuiWidgetMeasureContent(pSeparator, (xui_vec2_t){100.0f, 0.5f}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 0.0f && tMeasured.fY == 0.5f,
		"horizontal measure respects finite cross-axis constraint");
	XUI_TEST_CHECK(xuiSeparatorGetOrientation(pSeparator) == XUI_SEPARATOR_HORIZONTAL, "default orientation");
	XUI_TEST_CHECK(xuiSeparatorGetAlign(pSeparator) == XUI_ALIGN_CENTER, "default align");
	XUI_TEST_CHECK(xuiSeparatorGetLineStyle(pSeparator) == XUI_SEPARATOR_SOLID, "default line style");
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	iRet = xuiWidgetGetAccessibleNode(pSeparator, 0, &tAccessible);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiWidgetGetAccessibleNodeCount(pSeparator) == 1 &&
		tAccessible.iRole == XUI_ACCESSIBLE_ROLE_SEPARATOR &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_VERTICAL) == 0u && tAccessible.iActions == 0u &&
		!xuiWidgetGetFocusable(pSeparator) && !xuiWidgetGetTabStop(pSeparator),
		"default accessibility");
	tRect = xuiSeparatorGetLineRect(pSeparator);
	XUI_TEST_CHECK(__xuiSeparatorRectEq(tRect, 0.0f, 7.0f, 100.0f, 1.0f), "default line rect");

	iRet = xuiSeparatorSetThickness(pSeparator, 2.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set thickness");
	iRet = xuiSeparatorSetColor(pSeparator, XUI_COLOR_RGBA(80, 102, 130, 190));
	XUI_TEST_CHECK(iRet == XUI_OK, "set color");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render prepare solid");
	pCache = xuiWidgetGetCacheSurface(pSeparator, xuiWidgetGetStateId(pSeparator));
	XUI_TEST_CHECK(pCache != NULL, "cache surface");
	XUI_TEST_CHECK(xuiTestSurfaceGetRectFillCount(pCache) == 1, "solid draw count");
	XUI_TEST_CHECK(__xuiSeparatorRectEq(xuiTestSurfaceGetLastRect(pCache), 0.0f, 6.0f, 100.0f, 2.0f), "solid draw rect");
	XUI_TEST_CHECK(xuiTestSurfaceGetLastColor(pCache) == XUI_COLOR_RGBA(80, 102, 130, 190), "solid color");

	xuiWidgetClearDirty(pSeparator, XUI_WIDGET_DIRTY_ALL);
	iRet = xuiSeparatorSetColor(pSeparator, XUI_COLOR_RGBA(80, 102, 130, 190));
	XUI_TEST_CHECK(iRet == XUI_OK && xuiWidgetGetDirtyFlags(pSeparator) == 0u,
		"idempotent color stays clean");
	iRet = xuiSeparatorSetAlign(pSeparator, XUI_ALIGN_CENTER);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiWidgetGetDirtyFlags(pSeparator) == 0u,
		"idempotent align stays clean");
	iRet = xuiSeparatorSetLineStyle(pSeparator, XUI_SEPARATOR_SOLID);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiWidgetGetDirtyFlags(pSeparator) == 0u,
		"idempotent line style stays clean");
	iRet = xuiSeparatorSetThickness(pSeparator, 2.25f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiSeparatorGetThickness(pSeparator) == 2.25f &&
		xuiWidgetGetDirtyFlags(pSeparator) == 0u,
		"same-pixel thickness updates without invalidation");
	iRet = xuiSeparatorSetColor(pSeparator, XUI_COLOR_RGBA(70, 90, 120, 200));
	XUI_TEST_CHECK(iRet == XUI_OK &&
		(xuiWidgetGetDirtyFlags(pSeparator) & XUI_WIDGET_DIRTY_LAYOUT) == 0u &&
		(xuiWidgetGetDirtyFlags(pSeparator) & XUI_WIDGET_DIRTY_CACHE) != 0u,
		"color invalidates paint only");
	xuiWidgetClearDirty(pSeparator, XUI_WIDGET_DIRTY_ALL);
	iRet = xuiSeparatorSetThickness(pSeparator, 3.0f);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		(xuiWidgetGetDirtyFlags(pSeparator) & XUI_WIDGET_DIRTY_LAYOUT) != 0u &&
		(xuiWidgetGetDirtyFlags(pSeparator) & XUI_WIDGET_DIRTY_CACHE) != 0u,
		"pixel thickness invalidates layout and paint");
	iRet = xuiSeparatorSetThickness(pSeparator, 2.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore thickness after dirty checks");
	iRet = xuiSeparatorSetColor(pSeparator, XUI_COLOR_RGBA(80, 102, 130, 190));
	XUI_TEST_CHECK(iRet == XUI_OK, "restore color after dirty checks");

	iRet = xuiSeparatorSetLineStyle(pSeparator, XUI_SEPARATOR_DOT);
	XUI_TEST_CHECK(iRet == XUI_OK, "dot style");
	xuiTestSurfaceReset(pCache);
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render prepare dot");
	pCache = xuiWidgetGetCacheSurface(pSeparator, xuiWidgetGetStateId(pSeparator));
	XUI_TEST_CHECK(xuiTestSurfaceGetRectFillCount(pCache) > 1, "dot segments");

	iRet = xuiSeparatorSetOrientation(pSeparator, XUI_SEPARATOR_VERTICAL);
	XUI_TEST_CHECK(iRet == XUI_OK, "set vertical");
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	iRet = xuiWidgetGetAccessibleNode(pSeparator, 0, &tAccessible);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_VERTICAL) != 0u,
		"vertical accessibility");
	iRet = xuiWidgetSetEnabled(pRoot, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "disable separator parent");
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	iRet = xuiWidgetGetAccessibleNode(pSeparator, 0, &tAccessible);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_DISABLED) != 0u,
		"separator inherits disabled accessibility state");
	iRet = xuiWidgetSetEnabled(pRoot, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "enable separator parent");
	iRet = xuiSeparatorSetAlign(pSeparator, XUI_ALIGN_END);
	XUI_TEST_CHECK(iRet == XUI_OK, "set align end");
	iRet = xuiSeparatorSetLineStyle(pSeparator, XUI_SEPARATOR_SOLID);
	XUI_TEST_CHECK(iRet == XUI_OK, "set solid");
	iRet = xuiSeparatorSetThickness(pSeparator, 3.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set thickness 3");
	iRet = xuiWidgetSetRect(pSeparator, (xui_rect_t){20.0f, 20.0f, 14.0f, 80.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "vertical rect");
	iRet = xuiWidgetMeasureContent(pSeparator, (xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 3.0f && tMeasured.fY == 0.0f, "vertical measure");
	iRet = xuiWidgetMeasureContent(pSeparator, (xui_vec2_t){1.5f, 100.0f}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 1.5f && tMeasured.fY == 0.0f,
		"vertical measure respects finite cross-axis constraint");
	tRect = xuiSeparatorGetLineRect(pSeparator);
	XUI_TEST_CHECK(__xuiSeparatorRectEq(tRect, 11.0f, 0.0f, 3.0f, 80.0f), "vertical line rect");
	xuiTestSurfaceReset(pCache);
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render prepare vertical");
	pCache = xuiWidgetGetCacheSurface(pSeparator, xuiWidgetGetStateId(pSeparator));
	XUI_TEST_CHECK(__xuiSeparatorRectEq(xuiTestSurfaceGetLastRect(pCache), 11.0f, 0.0f, 3.0f, 80.0f), "vertical draw rect");

	arrStyle[0] = __xuiSeparatorStyleProp("separator.orientation", __xuiSeparatorStyleInt(XUI_SEPARATOR_HORIZONTAL));
	arrStyle[1] = __xuiSeparatorStyleProp("separator.align", __xuiSeparatorStyleInt(XUI_ALIGN_END));
	arrStyle[2] = __xuiSeparatorStyleProp("separator.thickness", __xuiSeparatorStyleFloat(4.0f));
	arrStyle[3] = __xuiSeparatorStyleProp("separator.color", __xuiSeparatorStyleColor(XUI_COLOR_RGBA(40, 90, 180, 255)));
	iRet = xuiWidgetSetInlineStyle(pSeparator, arrStyle, 4);
	XUI_TEST_CHECK(iRet == XUI_OK, "inline style");
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	iRet = xuiWidgetGetAccessibleNode(pSeparator, 0, &tAccessible);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_VERTICAL) == 0u,
		"style orientation accessibility");
	tRect = xuiSeparatorGetLineRect(pSeparator);
	XUI_TEST_CHECK(__xuiSeparatorRectEq(tRect, 0.0f, 76.0f, 14.0f, 4.0f), "style line rect");
	xuiTestSurfaceReset(pCache);
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render prepare style");
	pCache = xuiWidgetGetCacheSurface(pSeparator, xuiWidgetGetStateId(pSeparator));
	XUI_TEST_CHECK(xuiTestSurfaceGetLastColor(pCache) == XUI_COLOR_RGBA(40, 90, 180, 255), "style color");

	iRet = xuiWidgetSetInlineStyle(pSeparator, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "clear inline style");
	iRet = xuiSeparatorSetOrientation(pSeparator, XUI_SEPARATOR_HORIZONTAL);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore horizontal");
	iRet = xuiSeparatorSetAlign(pSeparator, XUI_ALIGN_CENTER);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore center align");
	iRet = xuiSeparatorSetThickness(pSeparator, 2.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore thickness");
	iRet = xuiWidgetSetRect(pSeparator, (xui_rect_t){20, 20, 14, 8});
	XUI_TEST_CHECK(iRet == XUI_OK, "short pattern rect");
	iRet = xuiSeparatorSetLineStyle(pSeparator, XUI_SEPARATOR_DASH);
	XUI_TEST_CHECK(iRet == XUI_OK, "dash style");
	xuiTestSurfaceReset(pCache);
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render prepare dash");
	pCache = xuiWidgetGetCacheSurface(pSeparator, xuiWidgetGetStateId(pSeparator));
	XUI_TEST_CHECK(xuiTestSurfaceGetRectFillCount(pCache) == 2, "dash segments clipped to line");

	iRet = xuiSeparatorSetLineStyle(pSeparator, XUI_SEPARATOR_DASH_DOT);
	XUI_TEST_CHECK(iRet == XUI_OK, "dash-dot style");
	xuiTestSurfaceReset(pCache);
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render prepare dash-dot");
	pCache = xuiWidgetGetCacheSurface(pSeparator, xuiWidgetGetStateId(pSeparator));
	XUI_TEST_CHECK(xuiTestSurfaceGetRectFillCount(pCache) == 2, "dash-dot segments clipped to line");

	for ( int bVertical = 0; bVertical <= 1; ++bVertical ) {
		iRet = xuiSeparatorSetOrientation(pSeparator, bVertical ? XUI_SEPARATOR_VERTICAL : XUI_SEPARATOR_HORIZONTAL);
		if ( iRet == XUI_OK ) iRet = xuiSeparatorSetLineStyle(pSeparator, XUI_SEPARATOR_DOT);
		if ( iRet == XUI_OK ) iRet = xuiSeparatorSetThickness(pSeparator, 12.0f);
		if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(pSeparator,
			(xui_rect_t){20, 20, bVertical ? 2 : 14, bVertical ? 14 : 2});
		XUI_TEST_CHECK(iRet == XUI_OK, "constrain dotted separator to 2 px");
		xuiTestSurfaceReset(pCache);
		iRet = xuiRenderPrepare(pContext);
		pCache = xuiWidgetGetCacheSurface(pSeparator, xuiWidgetGetStateId(pSeparator));
		XUI_TEST_CHECK(iRet == XUI_OK && pCache != NULL && xuiTestSurfaceGetRectFillCount(pCache) == 4 &&
			__xuiSeparatorRectEq(xuiTestSurfaceGetLastRect(pCache), bVertical ? 0 : 12, bVertical ? 12 : 0, 2, 2),
			"dot and gap are square at the effective painted thickness");
	}
	iRet = xuiSeparatorSetOrientation(pSeparator, XUI_SEPARATOR_HORIZONTAL);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore horizontal after compact dots");

	iRet = xuiWidgetSetRect(pSeparator, (xui_rect_t){20, 20, 40000, 8});
	XUI_TEST_CHECK(iRet == XUI_OK, "oversized pattern rect");
	iRet = xuiSeparatorSetThickness(pSeparator, 1.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "oversized pattern thickness");
	iRet = xuiSeparatorSetLineStyle(pSeparator, XUI_SEPARATOR_DOT);
	XUI_TEST_CHECK(iRet == XUI_OK, "oversized dot style");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render oversized pattern");
	pCache = xuiWidgetGetCacheSurface(pSeparator, xuiWidgetGetStateId(pSeparator));
	XUI_TEST_CHECK(xuiTestSurfaceGetRectFillCount(pCache) == 1,
		"oversized pattern falls back to bounded draw work");
	iRet = xuiWidgetSetRect(pSeparator, (xui_rect_t){20, 20, 14, 8});
	XUI_TEST_CHECK(iRet == XUI_OK, "restore short pattern rect");

	iRet = xuiSeparatorSetThickness(pSeparator, XUI_LAYOUT_UNBOUNDED);
	XUI_TEST_CHECK(iRet == XUI_OK, "maximum thickness");
	iRet = xuiSeparatorSetLineStyle(pSeparator, XUI_SEPARATOR_DASH);
	XUI_TEST_CHECK(iRet == XUI_OK, "maximum thickness dash");
	XUI_TEST_CHECK(__xuiSeparatorRectEq(xuiSeparatorGetLineRect(pSeparator), 0.0f, 0.0f, 14.0f, 8.0f),
		"maximum thickness clamps to content");
	xuiTestSurfaceReset(pCache);
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render maximum thickness");
	pCache = xuiWidgetGetCacheSurface(pSeparator, xuiWidgetGetStateId(pSeparator));
	XUI_TEST_CHECK(xuiTestSurfaceGetRectFillCount(pCache) == 1,
		"maximum thickness pattern avoids overflow");
	iRet = xuiSeparatorSetThickness(pSeparator, XUI_LAYOUT_UNBOUNDED + 1024.0f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT &&
		xuiSeparatorGetThickness(pSeparator) == XUI_LAYOUT_UNBOUNDED,
		"out-of-range thickness preserves state");

	iRet = xuiSeparatorSetThickness(pSeparator, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "zero thickness");
	iRet = xuiWidgetMeasureContent(pSeparator,
		(xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 0.0f && tMeasured.fY == 0.0f,
		"zero thickness measure");
	xuiTestSurfaceReset(pCache);
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render zero thickness");
	pCache = xuiWidgetGetCacheSurface(pSeparator, xuiWidgetGetStateId(pSeparator));
	XUI_TEST_CHECK(xuiTestSurfaceGetRectFillCount(pCache) == 0, "zero thickness draws nothing");

	iRet = xuiSeparatorSetThickness(pSeparator, -1.0f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "invalid thickness");
	iRet = xuiSeparatorSetThickness(pSeparator, NAN);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "nan thickness");
	iRet = xuiSeparatorSetThickness(pSeparator, INFINITY);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "infinite thickness");
	iRet = xuiSeparatorSetLineStyle(pSeparator, 99);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "invalid line style");
	iRet = xuiSeparatorSetOrientation(pSeparator, 99);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "invalid orientation");
	iRet = xuiSeparatorSetAlign(pSeparator, XUI_ALIGN_STRETCH);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "invalid align");

	tInvalidDesc = tDesc;
	tInvalidDesc.fThickness = NAN;
	pInvalidSeparator = pRoot;
	iRet = xuiSeparatorCreate(pContext, &pInvalidSeparator, &tInvalidDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalidSeparator == NULL,
		"invalid create clears output");
	tInvalidDesc.fThickness = XUI_LAYOUT_UNBOUNDED + 1024.0f;
	pInvalidSeparator = pRoot;
	iRet = xuiSeparatorCreate(pContext, &pInvalidSeparator, &tInvalidDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalidSeparator == NULL,
		"out-of-range descriptor clears output");

	iDestroyBefore = xuiTestProxyGetSurfaceDestroyCount(&tState);
	iRet = xuiWidgetDestroyChecked(pSeparator);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiWidgetGetFirstChild(pRoot) == NULL &&
		xuiTestProxyGetSurfaceDestroyCount(&tState) > iDestroyBefore,
		"destroy removes the separator and its cached drawing from the parent");

cleanup:
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	if ( iFailed ) {
		return 1;
	}
	printf("xui_separator_test: existing coverage passed\n");
	return 0;
}

static int __xuiSeparatorAudit(void)
{
	static const struct {
		int iStyle;
		int iCount;
		int iLastStart;
		int iLastLength;
	} arrPatterns[] = {
		{XUI_SEPARATOR_SOLID, 1, 0, 15},
		{XUI_SEPARATOR_DOT, 8, 14, 1},
		{XUI_SEPARATOR_DASH, 3, 12, 3},
		{XUI_SEPARATOR_DASH_DOT, 3, 9, 4}
	};
	xui_test_proxy_state_t tState;
	xui_context pContext = NULL;
	xui_widget pRoot = NULL, pBehind = NULL, pSeparator = NULL;
	xui_surface pCache;
	xui_style_property_t arrStyle[5];
	xui_rect_t tRect, tPaint;
	xui_vec2_t tMeasured;
	int iChecks = 0, iFailures = 0, iFailed = 0;

#define XUI_AUDIT_CHECK(expr, msg) do { \
	++iChecks; \
	if ( !(expr) ) { printf("xui_separator_test audit: %s\n", (msg)); ++iFailures; } \
} while ( 0 )

	xuiTestProxyInit(&tState);
	XUI_TEST_CHECK(xuiCreate(&pContext) == XUI_OK &&
		xuiSetProxy(pContext, &tState.tProxy) == XUI_OK &&
		xuiInputViewport(pContext, 64, 64) == XUI_OK &&
		xuiWidgetCreate(pContext, &pRoot) == XUI_OK &&
		xuiSetRootWidget(pContext, pRoot) == XUI_OK &&
		xuiWidgetCreate(pContext, &pBehind) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pBehind) == XUI_OK &&
		xuiSeparatorCreate(pContext, &pSeparator, NULL) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pSeparator) == XUI_OK, "audit fixture");
	XUI_TEST_CHECK(xuiSeparatorSetThickness(pSeparator, 3) == XUI_OK &&
		xuiWidgetSetSizeMode(pBehind, XUI_SIZE_FIXED, XUI_SIZE_FIXED) == XUI_OK &&
		xuiWidgetSetSizeMode(pSeparator, XUI_SIZE_FIXED, XUI_SIZE_FIXED) == XUI_OK, "fractional size modes");
	for ( int bVertical = 0; bVertical <= 1; ++bVertical ) {
		XUI_TEST_CHECK(xuiSeparatorSetOrientation(pSeparator, bVertical) == XUI_OK &&
			xuiWidgetSetLayoutType(pRoot, bVertical ? XUI_LAYOUT_COLUMN : XUI_LAYOUT_ROW) == XUI_OK &&
			xuiWidgetSetPreferredSize(pBehind, (xui_vec2_t){0.75f, 0.75f}) == XUI_OK &&
			xuiWidgetSetPreferredSize(pSeparator, bVertical ? (xui_vec2_t){0.75f, 15.5f} :
				(xui_vec2_t){15.5f, 0.75f}) == XUI_OK && xuiLayout(pContext) == XUI_OK,
			"fractional fixture");
		tRect = xuiWidgetGetRect(pSeparator);
		XUI_AUDIT_CHECK(bVertical ? __xuiSeparatorRectEq(tRect, 0, 1, 1, 15) :
			__xuiSeparatorRectEq(tRect, 1, 0, 15, 1), "fractional layout rounds shared edges, not the extent");
		for ( size_t i = 0; i < sizeof(arrPatterns) / sizeof(arrPatterns[0]); ++i ) {
			XUI_TEST_CHECK(xuiSeparatorSetLineStyle(pSeparator, arrPatterns[i].iStyle) == XUI_OK &&
				xuiRenderPrepare(pContext) == XUI_OK, "paint fractional fixture");
			pCache = xuiWidgetGetCacheSurface(pSeparator, xuiWidgetGetStateId(pSeparator));
			tRect = xuiSeparatorGetLineRect(pSeparator);
			tPaint = xuiTestSurfaceGetLastRect(pCache);
			int iBefore = iFailures;
			XUI_AUDIT_CHECK(bVertical ? __xuiSeparatorRectEq(tRect, 0, 0, 1, 15) :
				__xuiSeparatorRectEq(tRect, 0, 0, 15, 1), "fractional layout retains a one-pixel clipped line");
			XUI_AUDIT_CHECK(xuiTestSurfaceGetRectFillCount(pCache) == arrPatterns[i].iCount &&
				(bVertical ? __xuiSeparatorRectEq(tPaint, 0, arrPatterns[i].iLastStart, 1, arrPatterns[i].iLastLength) :
					__xuiSeparatorRectEq(tPaint, arrPatterns[i].iLastStart, 0, arrPatterns[i].iLastLength, 1)),
				"fractional paint uses the same pixel bounds and clips the last segment");
			if ( iFailures != iBefore ) {
				xui_rect_t tContent = xuiWidgetGetContentRect(pSeparator);
				printf("  vertical=%d style=%d content=(%d,%d,%d,%d) line=(%d,%d,%d,%d) paint=(%d,%d,%d,%d) fills=%d\n",
					bVertical, arrPatterns[i].iStyle, tContent.fX, tContent.fY, tContent.fW, tContent.fH,
					tRect.fX, tRect.fY, tRect.fW, tRect.fH, tPaint.fX, tPaint.fY, tPaint.fW, tPaint.fH,
					xuiTestSurfaceGetRectFillCount(pCache));
			}
			xuiTestSurfaceReset(pCache);
		}
	}
	XUI_TEST_CHECK(xuiWidgetSetLayoutType(pRoot, XUI_LAYOUT_MANUAL) == XUI_OK &&
		xuiWidgetSetRect(pBehind, (xui_rect_t){8, 8, 16, 16}) == XUI_OK &&
		xuiWidgetSetRect(pSeparator, (xui_rect_t){8, 8, 4, 16}) == XUI_OK &&
		xuiRenderPrepare(pContext) == XUI_OK, "overlapping separator fixture");
	XUI_AUDIT_CHECK(xuiHitTest(pContext, 10, 10, 0) == pBehind, "decorative separator passes hits through");
	XUI_TEST_CHECK(xuiWidgetSetHitTestVisible(pSeparator, 1) == XUI_OK, "opt in to separator hit testing");
	XUI_AUDIT_CHECK(xuiHitTest(pContext, 10, 10, 0) == pSeparator, "explicit widget hit-test opt-in still works");
	XUI_TEST_CHECK(xuiWidgetSetHitTestVisible(pSeparator, 0) == XUI_OK, "restore decorative hit testing");
	XUI_TEST_CHECK(xuiWidgetSetPadding(pSeparator, (xui_thickness_t){0}) == XUI_OK &&
		xuiWidgetSetSizeMode(pSeparator, XUI_SIZE_CONTENT, XUI_SIZE_CONTENT) == XUI_OK &&
		xuiSeparatorSetLineStyle(pSeparator, XUI_SEPARATOR_SOLID) == XUI_OK &&
		xuiRenderPrepare(pContext) == XUI_OK, "prime padding cache");
	pCache = xuiWidgetGetCacheSurface(pSeparator, xuiWidgetGetStateId(pSeparator));
	XUI_TEST_CHECK(pCache != NULL, "padding cache surface");
	xuiTestSurfaceReset(pCache);
	XUI_TEST_CHECK(xuiWidgetSetPadding(pSeparator, (xui_thickness_t){.fTop = 3}) == XUI_OK &&
		xuiRenderPrepare(pContext) == XUI_OK, "prepare after padding-only edit");
	pCache = xuiWidgetGetCacheSurface(pSeparator, xuiWidgetGetStateId(pSeparator));
	XUI_AUDIT_CHECK(xuiTestSurfaceGetRectFillCount(pCache) == 1 &&
		__xuiSeparatorRectEq(xuiTestSurfaceGetLastRect(pCache), 1, 3, 3, 13),
		"padding-only edit repaints a same-size cache");
	xuiTestSurfaceReset(pCache);
	XUI_TEST_CHECK(xuiRenderPrepare(pContext) == XUI_OK, "prepare unchanged cache");
	XUI_AUDIT_CHECK(xuiTestSurfaceGetRectFillCount(pCache) == 0, "unchanged layout does not repaint");

	arrStyle[0] = __xuiSeparatorStyleProp("separator.orientation", __xuiSeparatorStyleInt(XUI_SEPARATOR_HORIZONTAL));
	arrStyle[1] = __xuiSeparatorStyleProp("separator.thickness", __xuiSeparatorStyleFloat(2));
	arrStyle[2] = __xuiSeparatorStyleProp("separator.color", __xuiSeparatorStyleColor(0));
	arrStyle[3] = __xuiSeparatorStyleProp("separator.align", __xuiSeparatorStyleInt(XUI_ALIGN_START));
	arrStyle[4] = __xuiSeparatorStyleProp("separator.line_style", __xuiSeparatorStyleInt(99));
	XUI_TEST_CHECK(xuiWidgetSetRect(pSeparator, (xui_rect_t){8, 8, 14, 16}) == XUI_OK &&
		xuiWidgetSetInlineStyle(pSeparator, arrStyle, 5) == XUI_OK &&
		xuiRenderPrepare(pContext) == XUI_OK, "prepare transparent style");
	pCache = xuiWidgetGetCacheSurface(pSeparator, xuiWidgetGetStateId(pSeparator));
	XUI_AUDIT_CHECK(__xuiSeparatorRectEq(xuiSeparatorGetLineRect(pSeparator), 0, 3, 14, 2) &&
		xuiTestSurfaceGetRectFillCount(pCache) == 0, "transparent style preserves geometry without drawing");
	XUI_TEST_CHECK(xuiWidgetMeasureContent(pSeparator, (xui_vec2_t){64, 0.75f}, &tMeasured) == XUI_OK,
		"measure with fractional constraint");
	XUI_AUDIT_CHECK(tMeasured.fX == 0 && tMeasured.fY == 0.75f, "style measurement honors fractional constraint");
	xuiWidgetClearDirty(pSeparator, XUI_WIDGET_DIRTY_ALL);
	XUI_TEST_CHECK(xuiSeparatorSetThickness(pSeparator, 4) == XUI_OK, "store masked thickness");
	XUI_AUDIT_CHECK(xuiSeparatorGetThickness(pSeparator) == 4 && xuiWidgetGetDirtyFlags(pSeparator) == 0,
		"masked setter stores base thickness without repaint");
	arrStyle[2] = __xuiSeparatorStyleProp("separator.color", __xuiSeparatorStyleColor(XUI_COLOR_WHITE));
	XUI_TEST_CHECK(xuiWidgetSetInlineStyle(pSeparator, arrStyle, 5) == XUI_OK &&
		xuiRenderPrepare(pContext) == XUI_OK, "prepare opaque style");
	pCache = xuiWidgetGetCacheSurface(pSeparator, xuiWidgetGetStateId(pSeparator));
	XUI_AUDIT_CHECK(xuiTestSurfaceGetRectFillCount(pCache) == 1 &&
		__xuiSeparatorRectEq(xuiTestSurfaceGetLastRect(pCache), 0, 3, 14, 2),
		"invalid line style falls back to the base solid");
	xuiTestSurfaceReset(pCache);
	arrStyle[4] = __xuiSeparatorStyleProp("separator.line_style", __xuiSeparatorStyleInt(XUI_SEPARATOR_DOT));
	XUI_TEST_CHECK(xuiWidgetSetInlineStyle(pSeparator, arrStyle, 5) == XUI_OK &&
		xuiRenderPrepare(pContext) == XUI_OK, "prepare styled dots");
	pCache = xuiWidgetGetCacheSurface(pSeparator, xuiWidgetGetStateId(pSeparator));
	XUI_AUDIT_CHECK(xuiTestSurfaceGetRectFillCount(pCache) == 4 &&
		__xuiSeparatorRectEq(xuiTestSurfaceGetLastRect(pCache), 12, 3, 2, 2),
		"valid line style overrides the base solid");

	XUI_TEST_CHECK(xuiWidgetSetPadding(pSeparator, (xui_thickness_t){0}) == XUI_OK &&
		xuiWidgetSetLayoutType(pRoot, XUI_LAYOUT_ROW) == XUI_OK && xuiLayout(pContext) == XUI_OK,
		"measure separator in a managed row");
	tRect = xuiWidgetGetRect(pSeparator);
	XUI_AUDIT_CHECK(tRect.fW == 0 && tRect.fH == 2, "row consumes the styled intrinsic size");
	XUI_TEST_CHECK(xuiWidgetSetInlineStyle(pSeparator, NULL, 0) == XUI_OK && xuiLayout(pContext) == XUI_OK,
		"clear style in a managed row");
	tRect = xuiWidgetGetRect(pSeparator);
	XUI_AUDIT_CHECK(tRect.fW == 4 && tRect.fH == 0, "style removal remeasures the row with base orientation and thickness");

cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	printf("xui_separator_test audit: %d checks, %d failures\n", iChecks, iFailures);
#undef XUI_AUDIT_CHECK
	return iFailed || iFailures != 0;
}

#if defined(_WIN32)
static int __xuiSeparatorNativeRead(xui_context pContext, xui_widget pSeparator, xui_proxy pProxy,
	unsigned char* pPixels)
{
	xui_surface pCache;
	int iRet = xuiRenderPrepare(pContext);
	if ( iRet != XUI_OK ) return iRet;
	pCache = xuiWidgetGetCacheSurface(pSeparator, xuiWidgetGetStateId(pSeparator));
	return pCache != NULL ? pProxy->surfaceReadRGBA(pProxy, pCache, pPixels, 16 * 4) : XUI_ERROR_INVALID_STATE;
}

static int __xuiSeparatorNativeFrame(void* pUser)
{
	xui_proxy_t tProxy = xuiProxyXge();
	xui_context pContext = NULL;
	xui_widget pRoot = NULL, pSeparator = NULL;
	xui_style_property_t tTransparent = __xuiSeparatorStyleProp("separator.color", __xuiSeparatorStyleColor(0));
	unsigned char arrPixels[16 * 4 * 4];
	int* pFailures = pUser;
	int iFailed = 0, iFrame = 0, iMismatches = 0;

	XUI_TEST_CHECK(xgeBegin() == XGE_OK, "begin native frame");
	iFrame = 1;
	XUI_TEST_CHECK(xuiCreate(&pContext) == XUI_OK &&
		xuiSetProxy(pContext, &tProxy) == XUI_OK &&
		xuiInputViewport(pContext, 64, 64) == XUI_OK &&
		xuiWidgetCreate(pContext, &pRoot) == XUI_OK &&
		xuiSetRootWidget(pContext, pRoot) == XUI_OK &&
		xuiSeparatorCreate(pContext, &pSeparator, NULL) == XUI_OK &&
		xuiWidgetSetRect(pSeparator, (xui_rect_t){8, 8, 16, 4}) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pSeparator) == XUI_OK &&
		xuiSeparatorSetColor(pSeparator, XUI_COLOR_WHITE) == XUI_OK &&
		xuiSeparatorSetLineStyle(pSeparator, XUI_SEPARATOR_DOT) == XUI_OK &&
		xuiSeparatorSetThickness(pSeparator, 2.75f) == XUI_OK, "native fixture");

	for ( int iPass = 0; iPass < 3; ++iPass ) {
		if ( iPass == 1 ) {
			XUI_TEST_CHECK(xuiWidgetSetPadding(pSeparator, (xui_thickness_t){.fTop = 2, .fRight = 1, .fBottom = 1}) == XUI_OK,
				"native padding-only clip");
		} else if ( iPass == 2 ) {
			XUI_TEST_CHECK(xuiWidgetSetInlineStyle(pSeparator, &tTransparent, 1) == XUI_OK, "native transparent style");
		}
		XUI_TEST_CHECK(__xuiSeparatorNativeRead(pContext, pSeparator, &tProxy, arrPixels) == XUI_OK, "read native cache");
		for ( int y = 0; y < 4; ++y ) {
			for ( int x = 0; x < 16; ++x ) {
				int bPainted = iPass == 0 ? (y >= 1 && x % 6 < 3) :
					(iPass == 1 && y == 2 && x < 15 && x % 2 == 0);
				if ( arrPixels[4 * (y * 16 + x) + 3] != (bPainted ? 255 : 0) ) ++iMismatches;
			}
		}
	}

cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	if ( iFrame && xgeEnd() != XGE_OK ) iFailed = 1;
	printf("xui_separator_test native: %d pixel mismatches\n", iMismatches);
	*pFailures += iFailed + iMismatches;
	xgeQuit();
	return XGE_OK;
}
#endif

int main(int argc, char** argv)
{
	int iFailed;
#if defined(_WIN32)
	if ( argc == 2 && strcmp(argv[1], "--native") == 0 ) {
		xge_desc_t tDesc = {.iWidth = 64, .iHeight = 64, .iFlags = XGE_INIT_OFFSCREEN,
			.iRunMode = XGE_RUN_GAME_LOOP, .sTitle = "xui_separator_test"};
		int iRet = xgeInit(&tDesc);
		iFailed = 0;
		if ( iRet == XGE_OK ) iRet = xgeRun(__xuiSeparatorNativeFrame, &iFailed);
		xgeUnit();
		printf("xui_separator_test native: backend=%d\n", iRet);
		return iFailed || iRet != XGE_OK;
	}
#else
	(void)argv;
#endif
	if ( argc != 1 ) return 2;
	iFailed = __xuiSeparatorExisting();
	return __xuiSeparatorAudit() || iFailed;
}
