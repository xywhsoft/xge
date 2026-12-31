#include "xui.h"

#include <stdio.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_style_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

static xui_style_value_t __xuiTestColor(uint32_t iColor)
{
	xui_style_value_t tValue;

	memset(&tValue, 0, sizeof(tValue));
	tValue.iSize = sizeof(tValue);
	tValue.iType = XUI_STYLE_VALUE_COLOR;
	tValue.iColor = iColor;
	return tValue;
}

static xui_style_value_t __xuiTestFloat(float fValue)
{
	xui_style_value_t tValue;

	memset(&tValue, 0, sizeof(tValue));
	tValue.iSize = sizeof(tValue);
	tValue.iType = XUI_STYLE_VALUE_FLOAT;
	tValue.fFloat = fValue;
	return tValue;
}

static xui_style_value_t __xuiTestInt(int iValue)
{
	xui_style_value_t tValue;

	memset(&tValue, 0, sizeof(tValue));
	tValue.iSize = sizeof(tValue);
	tValue.iType = XUI_STYLE_VALUE_INT;
	tValue.iInt = iValue;
	return tValue;
}

static xui_style_value_t __xuiTestString(const char* sText)
{
	xui_style_value_t tValue;

	memset(&tValue, 0, sizeof(tValue));
	tValue.iSize = sizeof(tValue);
	tValue.iType = XUI_STYLE_VALUE_STRING;
	tValue.sText = sText;
	return tValue;
}

static xui_style_value_t __xuiTestToken(const char* sText)
{
	xui_style_value_t tValue;

	memset(&tValue, 0, sizeof(tValue));
	tValue.iSize = sizeof(tValue);
	tValue.iType = XUI_STYLE_VALUE_TOKEN;
	tValue.sText = sText;
	return tValue;
}

static xui_style_property_t __xuiTestProp(const char* sName, uint32_t iDirtyFlags, xui_style_value_t tValue)
{
	xui_style_property_t tProperty;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	tProperty.sName = sName;
	tProperty.iDirtyFlags = iDirtyFlags;
	tProperty.tValue = tValue;
	return tProperty;
}

static xui_style_desc_t __xuiTestStyle(const char* sName, const char* sParent, const xui_style_property_t* pProperties, int iPropertyCount)
{
	xui_style_desc_t tStyle;

	memset(&tStyle, 0, sizeof(tStyle));
	tStyle.iSize = sizeof(tStyle);
	tStyle.sName = sName;
	tStyle.sParent = sParent;
	tStyle.pProperties = pProperties;
	tStyle.iPropertyCount = iPropertyCount;
	return tStyle;
}

int main(void)
{
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pChild;
	xui_style_property_info_t tInfo;
	xui_style_property_t arrTypeProps[2];
	xui_style_property_t arrBaseProps[1];
	xui_style_property_t arrHeadlineProps[1];
	xui_style_property_t arrClassProps[1];
	xui_style_property_t arrAccentProps[1];
	xui_style_property_t arrInlineProps[2];
	xui_style_property_t arrStateProps[1];
	xui_style_property_t arrDefaultProps[1];
	xui_style_property_t tProp;
	xui_style_value_t tValue;
	xui_style_desc_t tStyle;
	xui_state_style_desc_t tStateStyle;
	xui_theme_t tTheme;
	xui_chrome_style_t tChrome;
	xui_font pFont = NULL;
	const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_system_font_desc_t font = {.iSize = sizeof(font)};
	uint32_t iAccentProperty;
	uint32_t iGenerationBefore;
	uint32_t iTokenGenerationBefore;
	uint32_t iHashBefore;
	uint32_t iHashAfter;
	int iRet;
	int iFailed;

	pContext = NULL;
	pRoot = NULL;
	pChild = NULL;
	iFailed = 0;

	iRet = xuiCreateEx(&desc, &pContext);
	XUI_TEST_CHECK((iRet == XUI_OK) && (pContext != NULL), "xuiCreate failed");
	iRet = xuiSetViewportSize(pContext, 200.0f, 120.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport set failed");

	memset(&tInfo, 0, sizeof(tInfo));
	tInfo.iSize = sizeof(tInfo);
	tInfo.sName = "theme.accent";
	tInfo.iValueType = XUI_STYLE_VALUE_COLOR;
	tInfo.iDirtyFlags = XUI_STYLE_DIRTY_DEFAULT;
	tInfo.iFlags = XUI_STYLE_PROPERTY_INHERITED;
	tInfo.tDefaultValue = __xuiTestColor(XUI_COLOR_RGBA(12, 34, 56, 255));
	iRet = xuiStyleRegisterProperty(pContext, &tInfo, &iAccentProperty);
	XUI_TEST_CHECK((iRet == XUI_OK) && (iAccentProperty != 0), "style property register failed");
	XUI_TEST_CHECK(xuiStyleFindProperty(pContext, "theme.accent") == iAccentProperty, "style property lookup failed");
	memset(&tInfo, 0, sizeof(tInfo));
	iRet = xuiStyleGetPropertyInfo(pContext, iAccentProperty, &tInfo);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tInfo.iValueType == XUI_STYLE_VALUE_COLOR) &&
	               ((tInfo.iFlags & XUI_STYLE_PROPERTY_INHERITED) != 0), "style property info failed");
	iTokenGenerationBefore = xuiStyleGetTokenGeneration(pContext);
	tValue = __xuiTestColor(XUI_COLOR_RGBA(8, 120, 220, 255));
	iRet = xuiStyleSetToken(pContext, "accent.primary", &tValue);
	XUI_TEST_CHECK(iRet == XUI_OK, "style token set failed");
	XUI_TEST_CHECK(xuiStyleGetTokenGeneration(pContext) != iTokenGenerationBefore, "style token generation failed");
	memset(&tValue, 0, sizeof(tValue));
	iRet = xuiStyleGetToken(pContext, "accent.primary", &tValue);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tValue.iType == XUI_STYLE_VALUE_COLOR) &&
	               (tValue.iColor == XUI_COLOR_RGBA(8, 120, 220, 255)), "style token getter failed");

	arrTypeProps[0] = __xuiTestProp("type.priority", XUI_WIDGET_DIRTY_STYLE, __xuiTestInt(10));
	arrTypeProps[1] = __xuiTestProp("type.source", XUI_WIDGET_DIRTY_STYLE, __xuiTestString("base-widget"));
	tStyle = __xuiTestStyle(NULL, NULL, arrTypeProps, 2);
	iRet = xuiStyleSetType(pContext, xuiWidgetGetBaseType(), &tStyle);
	XUI_TEST_CHECK(iRet == XUI_OK, "type style set failed");

	arrBaseProps[0] = __xuiTestProp("text.color", XUI_STYLE_DIRTY_DEFAULT, __xuiTestColor(XUI_COLOR_RGBA(255, 0, 0, 255)));
	tStyle = __xuiTestStyle("base.text", NULL, arrBaseProps, 1);
	iRet = xuiStyleSetNamed(pContext, &tStyle);
	XUI_TEST_CHECK(iRet == XUI_OK, "base named style set failed");

	arrHeadlineProps[0] = __xuiTestProp("text.size", XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER, __xuiTestFloat(18.0f));
	tStyle = __xuiTestStyle("headline", "base.text", arrHeadlineProps, 1);
	iRet = xuiStyleSetNamed(pContext, &tStyle);
	XUI_TEST_CHECK(iRet == XUI_OK, "headline named style set failed");

	arrClassProps[0] = __xuiTestProp("text.color", XUI_STYLE_DIRTY_DEFAULT, __xuiTestColor(XUI_COLOR_RGBA(0, 180, 80, 255)));
	tStyle = __xuiTestStyle(NULL, NULL, arrClassProps, 1);
	iRet = xuiStyleSetClass(pContext, "primary", &tStyle);
	XUI_TEST_CHECK(iRet == XUI_OK, "class style set failed");

	arrAccentProps[0] = __xuiTestProp("theme.accent", XUI_STYLE_DIRTY_DEFAULT, __xuiTestToken("accent.primary"));
	tStyle = __xuiTestStyle(NULL, NULL, arrAccentProps, 1);
	iRet = xuiStyleSetClass(pContext, "accented", &tStyle);
	XUI_TEST_CHECK(iRet == XUI_OK, "accent class style set failed");

	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK((iRet == XUI_OK) && (pRoot != NULL), "root create failed");
	iRet = xuiWidgetCreate(pContext, &pChild);
	XUI_TEST_CHECK((iRet == XUI_OK) && (pChild != NULL), "child create failed");
	iRet = xuiWidgetAddChild(pRoot, pChild);
	XUI_TEST_CHECK(iRet == XUI_OK, "child add failed");
	iRet = xuiWidgetAddStyleClass(pRoot, "accented");
	XUI_TEST_CHECK(iRet == XUI_OK, "root inherited class add failed");

	/* An invalid token on a detached parent fails after the child copied its defaults. */
	iHashBefore = xuiWidgetGetStyleHash(pChild);
	tValue = __xuiTestString("not a color");
	XUI_TEST_CHECK(xuiStyleSetToken(pContext, "accent.primary", &tValue) == XUI_OK, "stage incompatible token");
	{
		xallocationbudget* pBudget = NULL;
		xallocationscope tScope = {0};
		xallocationbudgetinfo tUsage = {.Size = sizeof(tUsage)};
		XUI_TEST_CHECK(xrtAllocationBudgetCreate(65536, &pBudget), "style allocation budget");
		int bEntered = xrtAllocationBudgetEnter(pBudget, &tScope);
		iRet = bEntered ? xuiWidgetResolveStyle(pChild) : XUI_ERROR;
		int bMeasured = bEntered && xrtAllocationBudgetLeave(&tScope) && xrtAllocationBudgetInfo(pBudget, &tUsage);
		xrtAllocationBudgetFree(pBudget);
		XUI_TEST_CHECK(bMeasured && iRet == XUI_ERROR_INVALID_ARGUMENT && tUsage.PeakBytes > 0 &&
		               !tUsage.LiveCount && xuiWidgetGetStyleHash(pChild) == iHashBefore, "failed parent resolution leaked or replaced child style");
	}
	tValue = __xuiTestColor(XUI_COLOR_RGBA(8, 120, 220, 255));
	XUI_TEST_CHECK(xuiStyleSetToken(pContext, "accent.primary", &tValue) == XUI_OK, "restore accent token");
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "root set failed");

	iRet = xuiWidgetSetStyleName(pChild, "headline");
	XUI_TEST_CHECK(iRet == XUI_OK, "style name set failed");
	XUI_TEST_CHECK(strcmp(xuiWidgetGetStyleName(pChild), "headline") == 0, "style name getter failed");
	iRet = xuiWidgetAddStyleClass(pChild, "primary");
	XUI_TEST_CHECK(iRet == XUI_OK, "style class add failed");
	XUI_TEST_CHECK((xuiWidgetGetStyleClassCount(pChild) == 1) &&
	               (strcmp(xuiWidgetGetStyleClass(pChild, 0), "primary") == 0) &&
	               xuiWidgetHasStyleClass(pChild, "primary"), "style class getter failed");

	arrInlineProps[0] = __xuiTestProp("text.color", XUI_STYLE_DIRTY_DEFAULT, __xuiTestColor(XUI_COLOR_RGBA(40, 90, 255, 255)));
	arrInlineProps[1] = __xuiTestProp("inline.note", XUI_WIDGET_DIRTY_STYLE, __xuiTestString("inline"));
	iRet = xuiWidgetSetInlineStyle(pChild, arrInlineProps, 2);
	XUI_TEST_CHECK(iRet == XUI_OK, "inline style set failed");
	iRet = xuiWidgetGetInlineStyleProperty(pChild, "inline.note", &tProp);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tProp.tValue.iType == XUI_STYLE_VALUE_STRING) &&
	               (strcmp(tProp.tValue.sText, "inline") == 0), "inline property getter failed");

	iRet = xuiWidgetGetResolvedStyleProperty(pChild, "text.color", &tProp);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tProp.tValue.iColor == XUI_COLOR_RGBA(40, 90, 255, 255)), "inline should override class color");
	iRet = xuiWidgetGetResolvedStyleProperty(pChild, "text.size", &tProp);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tProp.tValue.iType == XUI_STYLE_VALUE_FLOAT) && (tProp.tValue.fFloat == 18.0f), "named parent style failed");
	iRet = xuiWidgetGetResolvedStyleProperty(pChild, "type.source", &tProp);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tProp.tValue.iType == XUI_STYLE_VALUE_STRING) &&
	               (strcmp(tProp.tValue.sText, "base-widget") == 0), "type style failed");
	iRet = xuiWidgetGetResolvedStyleProperty(pChild, "theme.accent", &tProp);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tProp.iPropertyId == iAccentProperty) &&
	               (tProp.tValue.iType == XUI_STYLE_VALUE_COLOR) &&
	               (tProp.tValue.iColor == XUI_COLOR_RGBA(8, 120, 220, 255)), "inherited token style failed");
	XUI_TEST_CHECK(xuiWidgetGetResolvedStylePropertyCount(pChild) == 6, "resolved property count failed");

	/* A new key, an override, then a duplicate must keep the first slot and last value. */
	xui_style_property_t mixed[] = {arrInlineProps[1], arrInlineProps[0], arrInlineProps[1]};
	mixed[2].tValue = __xuiTestString("last");
	XUI_TEST_CHECK(xuiWidgetSetInlineStyle(pChild, mixed, 3) == XUI_OK &&
		xuiWidgetGetResolvedStylePropertyCount(pChild) == 6 &&
		xuiWidgetGetResolvedStylePropertyAt(pChild, 5, &tProp) == XUI_OK &&
		!strcmp(tProp.sName, "inline.note") && !strcmp(tProp.tValue.sText, "last"), "mixed duplicate cascade");
	iHashBefore = xuiWidgetGetStyleHash(pChild);
	iRet = xuiWidgetSetInlineStyle(pChild, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "inline clear failed");
	iHashAfter = xuiWidgetGetStyleHash(pChild);
	XUI_TEST_CHECK(iHashAfter != iHashBefore, "style hash should change after inline clear");
	iRet = xuiWidgetGetResolvedStyleProperty(pChild, "text.color", &tProp);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tProp.tValue.iColor == XUI_COLOR_RGBA(0, 180, 80, 255)), "class should override named color");
	XUI_TEST_CHECK(xuiWidgetGetResolvedStyleProperty(pChild, "inline.note", &tProp) == XUI_ERROR_FILE_NOT_FOUND, "cleared inline property should be missing");

	/* Local changes must reach already resolved descendants without a global refresh. */
	arrInlineProps[0] = __xuiTestProp("theme.accent", XUI_STYLE_DIRTY_DEFAULT, __xuiTestColor(0xaabbccff));
	XUI_TEST_CHECK(xuiWidgetSetInlineStyle(pRoot, arrInlineProps, 1) == XUI_OK &&
		xuiWidgetGetResolvedStyleProperty(pChild, "theme.accent", &tProp) == XUI_OK &&
		tProp.tValue.iColor == 0xaabbccff, "live inherited override");
	XUI_TEST_CHECK(xuiWidgetSetInlineStyle(pRoot, NULL, 0) == XUI_OK &&
		xuiWidgetGetResolvedStyleProperty(pChild, "theme.accent", &tProp) == XUI_OK &&
		tProp.tValue.iColor == XUI_COLOR_RGBA(8, 120, 220, 255), "live inherited restore");
	xuiWidgetClearDirty(pChild, 0);
	iGenerationBefore = xuiStyleGetGeneration(pContext);
	iHashBefore = xuiWidgetGetStyleHash(pChild);
	iRet = xuiStyleBeginUpdate(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "style update begin failed");
	arrClassProps[0] = __xuiTestProp("text.color", XUI_STYLE_DIRTY_DEFAULT, __xuiTestColor(XUI_COLOR_RGBA(240, 220, 40, 255)));
	tStyle = __xuiTestStyle(NULL, NULL, arrClassProps, 1);
	iRet = xuiStyleSetClass(pContext, "primary", &tStyle);
	XUI_TEST_CHECK(iRet == XUI_OK, "batched class set failed");
	XUI_TEST_CHECK(xuiStyleGetGeneration(pContext) == iGenerationBefore, "style generation should not change inside batch");
	iRet = xuiWidgetGetResolvedStyleProperty(pChild, "text.color", &tProp);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tProp.tValue.iColor == XUI_COLOR_RGBA(0, 180, 80, 255)), "batch should defer resolved cache refresh");
	iRet = xuiStyleEndUpdate(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "style update end failed");
	XUI_TEST_CHECK(xuiStyleGetGeneration(pContext) != iGenerationBefore, "style generation should change after batch");
	iRet = xuiWidgetGetResolvedStyleProperty(pChild, "text.color", &tProp);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tProp.tValue.iColor == XUI_COLOR_RGBA(240, 220, 40, 255)), "batch refresh failed");
	XUI_TEST_CHECK(xuiWidgetGetStyleHash(pChild) != iHashBefore, "batch refresh hash failed");
	XUI_TEST_CHECK((xuiWidgetGetDirtyFlags(pChild) & XUI_STYLE_DIRTY_DEFAULT) == XUI_STYLE_DIRTY_DEFAULT, "style refresh dirty flags failed");

	arrStateProps[0] = __xuiTestProp("text.color", XUI_STYLE_DIRTY_DEFAULT, __xuiTestColor(XUI_COLOR_RGBA(20, 120, 250, 255)));
	memset(&tStateStyle, 0, sizeof(tStateStyle));
	tStateStyle.iSize = sizeof(tStateStyle);
	tStateStyle.sClass = "primary";
	tStateStyle.iStateMask = XUI_WIDGET_STATE_DISABLED;
	tStateStyle.pProperties = arrStateProps;
	tStateStyle.iPropertyCount = 1;
	iRet = xuiStyleSetStateClass(pContext, &tStateStyle);
	XUI_TEST_CHECK(iRet == XUI_OK, "state class style set failed");
	iRet = xuiWidgetSetEnabled(pChild, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "child disable failed");
	iRet = xuiWidgetGetResolvedStyleProperty(pChild, "text.color", &tProp);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tProp.tValue.iColor == XUI_COLOR_RGBA(20, 120, 250, 255)), "disabled state class should override normal class");
	iRet = xuiStyleRemoveStateClass(pContext, "primary", XUI_WIDGET_STATE_DISABLED);
	XUI_TEST_CHECK(iRet == XUI_OK, "state class remove failed");
	iRet = xuiWidgetGetResolvedStyleProperty(pChild, "text.color", &tProp);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tProp.tValue.iColor == XUI_COLOR_RGBA(240, 220, 40, 255)), "state class remove should restore normal class");
	iRet = xuiWidgetSetEnabled(pChild, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "child reenable failed");

	tStateStyle.iStateMask = XUI_WIDGET_STATE_FOCUS;
	XUI_TEST_CHECK(xuiStyleSetStateClass(pContext, &tStateStyle) == XUI_OK &&
		xuiWidgetSetFocusable(pChild, 1) == XUI_OK && xuiSetFocusWidget(pContext, pChild) == XUI_OK &&
		xuiWidgetGetResolvedStyleProperty(pChild, "text.color", &tProp) == XUI_OK &&
		tProp.tValue.iColor == arrStateProps[0].tValue.iColor, "activate previously inactive focus rule");
	XUI_TEST_CHECK(xuiSetFocusWidget(pContext, NULL) == XUI_OK &&
		xuiWidgetGetResolvedStyleProperty(pChild, "text.color", &tProp) == XUI_OK &&
		tProp.tValue.iColor == arrClassProps[0].tValue.iColor, "restore class after focus loss");

	iRet = xuiWidgetRemoveStyleClass(pChild, "primary");
	XUI_TEST_CHECK(iRet == XUI_OK, "class remove failed");
	XUI_TEST_CHECK(!xuiWidgetHasStyleClass(pChild, "primary"), "class remove getter failed");
	iRet = xuiWidgetGetResolvedStyleProperty(pChild, "text.color", &tProp);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tProp.tValue.iColor == XUI_COLOR_RGBA(255, 0, 0, 255)), "named color should remain after class remove");
	xuiWidgetClearStyleClasses(pChild);
	XUI_TEST_CHECK(xuiWidgetGetStyleClassCount(pChild) == 0, "class clear failed");

	arrDefaultProps[0] = __xuiTestProp("ua.padding", XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_RENDER, __xuiTestFloat(6.0f));
	iRet = xuiStyleSetDefault(pContext, arrDefaultProps, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "default style set failed");
	iRet = xuiWidgetGetResolvedStyleProperty(pChild, "ua.padding", &tProp);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tProp.tValue.iType == XUI_STYLE_VALUE_FLOAT) && (tProp.tValue.fFloat == 6.0f), "default style property failed");
	iRet = xuiStyleClearDefault(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "default style clear failed");
	XUI_TEST_CHECK(xuiWidgetGetResolvedStyleProperty(pChild, "ua.padding", &tProp) == XUI_ERROR_FILE_NOT_FOUND, "default style clear property failed");

	/* Moving a definition in and out of the default set must not reorder it. */
	{
		xui_widget_type pType = NULL;
		xui_widget_type_desc_t tType = {.iSize = sizeof(tType), .sName = "style.local"};
		xui_style_property_info_t tKey = {.iSize = sizeof(tKey), .iValueType = XUI_STYLE_VALUE_INT};
		const char* keys[] = {"test.a", "test.b", "test.c", "test.d", "test.e", "test.f"};
		XUI_TEST_CHECK(xuiWidgetRegisterType(pContext, &pType, &tType) == XUI_OK, "register local type");
		for ( int i = 0; i < 6; ++i ) {
			tKey.sName = keys[i];
			tKey.pWidgetType = i == 2 ? pType : NULL;
			tKey.tDefaultValue = __xuiTestInt(i);
			XUI_TEST_CHECK(xuiStyleRegisterProperty(pContext, &tKey, NULL) == XUI_OK, "register default");
		}
		iHashBefore = xuiWidgetGetStyleHash(pChild);
		tKey.sName = keys[1];
		tKey.tDefaultValue = (xui_style_value_t){0};
		XUI_TEST_CHECK(xuiStyleRegisterProperty(pContext, &tKey, NULL) == XUI_OK &&
		               xuiWidgetGetResolvedStyleProperty(pChild, keys[1], &tProp) == XUI_ERROR_FILE_NOT_FOUND, "remove default");
		tKey.tDefaultValue = __xuiTestInt(1);
		XUI_TEST_CHECK(xuiStyleRegisterProperty(pContext, &tKey, NULL) == XUI_OK &&
		               xuiWidgetGetStyleHash(pChild) == iHashBefore, "restore default at original position");
		XUI_TEST_CHECK(xuiWidgetUnregisterType(pType) == XUI_OK && xuiStyleRefresh(pContext) == XUI_OK &&
		               !xuiStyleFindProperty(pContext, keys[2]), "retire local default");
		for ( int i = 5, at = 0; i >= 0; --i ) {
			if ( i == 2 ) continue;
			XUI_TEST_CHECK(xuiWidgetGetResolvedStylePropertyAt(pChild, at++, &tProp) == XUI_OK &&
			               !strcmp(tProp.sName, keys[i]) && xuiWidgetGetResolvedStyleProperty(pChild, keys[i], &tProp) == XUI_OK &&
			               tProp.tValue.iInt == i, "default order or name changed");
		}
	}

	xuiThemeDefault(&tTheme);
	tTheme.iAccentColor = XUI_COLOR_RGBA(1, 2, 3, 255);
	iRet = xuiSetTheme(pContext, &tTheme);
	XUI_TEST_CHECK(iRet == XUI_OK, "theme set failed");
	memset(&tTheme, 0, sizeof(tTheme));
	iRet = xuiGetTheme(pContext, &tTheme);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tTheme.iAccentColor == XUI_COLOR_RGBA(1, 2, 3, 255)), "theme get failed");
	iRet = xuiStyleGetToken(pContext, "theme.accent", &tValue);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tValue.iType == XUI_STYLE_VALUE_COLOR) &&
	               (tValue.iColor == XUI_COLOR_RGBA(1, 2, 3, 255)), "theme token failed");

	memset(&tChrome, 0, sizeof(tChrome));
	tChrome.iSize = sizeof(tChrome);
	tChrome.iPopupColor = XUI_COLOR_RGBA(4, 5, 6, 255);
	tChrome.iTooltipTextColor = XUI_COLOR_RGBA(7, 8, 9, 255);
	iRet = xuiSetChromeStyle(pContext, &tChrome);
	XUI_TEST_CHECK(iRet == XUI_OK, "chrome style set failed");
	memset(&tChrome, 0, sizeof(tChrome));
	iRet = xuiGetChromeStyle(pContext, &tChrome);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tChrome.iPopupColor == XUI_COLOR_RGBA(4, 5, 6, 255)), "chrome style get failed");
	iRet = xuiStyleGetToken(pContext, "chrome.popup", &tValue);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tValue.iType == XUI_STYLE_VALUE_COLOR) &&
	               (tValue.iColor == XUI_COLOR_RGBA(4, 5, 6, 255)), "chrome token failed");

	iRet = xuiFontLoadSystem(pContext, &pFont, &font);
	XUI_TEST_CHECK(iRet == XUI_OK && pFont, "load font failed");
	iRet = xuiRegisterFont(pContext, "ui", pFont);
	XUI_TEST_CHECK(iRet == XUI_OK, "font register failed");
	XUI_TEST_CHECK(xuiFindFont(pContext, "ui") == pFont, "font find failed");
	iRet = xuiSetDefaultFont(pContext, pFont);
	XUI_TEST_CHECK((iRet == XUI_OK) && (xuiGetDefaultFont(pContext) == pFont), "default font failed");
	xuiClearFonts(pContext);
	XUI_TEST_CHECK((xuiFindFont(pContext, "ui") == NULL) && (xuiGetDefaultFont(pContext) == NULL), "font clear failed");

cleanup:
	if ( pFont && xuiFontReleaseChecked(pFont) != XUI_OK ) iFailed = 1;
	if ( pChild != NULL ) {
		xuiWidgetDestroy(pChild);
	}
	if ( pRoot != NULL ) {
		xuiWidgetDestroy(pRoot);
	}
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	if ( iFailed ) {
		return 1;
	}
	printf("xui_style_test passed\n");
	return 0;
}
