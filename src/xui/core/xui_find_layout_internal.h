#ifndef XUI_FIND_LAYOUT_INTERNAL_H
#define XUI_FIND_LAYOUT_INTERNAL_H

#include "xui_internal.h"
#include <math.h>

enum { XUI_FIND_LAYOUT_INSET = 12, XUI_FIND_LAYOUT_GAP = 8 };

typedef struct xui_find_layout_item_t {
	xui_widget pWidget;
	int iWidth;
	int iHeight;
} xui_find_layout_item_t;

static inline xui_find_layout_item_t xuiFindLayoutMeasure(xui_widget pWidget, int iMinWidth, int iMinHeight)
{
	xui_vec2_t tSize = {0};
	xui_thickness_t tPadding = xuiWidgetGetPadding(pWidget);
	(void)xuiWidgetMeasureContent(pWidget, (xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tSize);
	return (xui_find_layout_item_t){pWidget,
		(int)ceilf(fmaxf(iMinWidth, tSize.fX + tPadding.fLeft + tPadding.fRight + 4)),
		(int)ceilf(fmaxf(iMinHeight, tSize.fY + tPadding.fTop + tPadding.fBottom + 4))};
}

static inline int xuiFindLayoutPlaceRow(const xui_find_layout_item_t* pItems, size_t iCount, int iWidth, int iY)
{
	int iX = 0, iHeight = 0;
	for ( size_t i = 0; i < iCount; ++i ) {
		if ( iX > 0 && iX + pItems[i].iWidth > iWidth ) {
			iY += iHeight + XUI_FIND_LAYOUT_GAP;
			iX = 0;
			iHeight = 0;
		}
		(void)xuiWidgetSetRect(pItems[i].pWidget,
			(xui_rect_t){iX + XUI_FIND_LAYOUT_INSET, iY, pItems[i].iWidth, pItems[i].iHeight});
		iX += pItems[i].iWidth + XUI_FIND_LAYOUT_GAP;
		if ( pItems[i].iHeight > iHeight ) iHeight = pItems[i].iHeight;
	}
	return iY + iHeight + XUI_FIND_LAYOUT_GAP;
}

/* The first entry is the input. Keep a usable editing width or give it its own row. */
static inline int xuiFindLayoutPlaceQuery(xui_find_layout_item_t* pItems, size_t iCount, int iWidth, int iY, int iHeight)
{
	int iInputWidth = iWidth;
	for ( size_t i = 1; i < iCount; ++i ) iInputWidth -= pItems[i].iWidth + XUI_FIND_LAYOUT_GAP;
	pItems[0].iWidth = iInputWidth >= 160 ? iInputWidth : iWidth;
	for ( size_t i = 0; i < iCount; ++i ) pItems[i].iHeight = iHeight;
	return xuiFindLayoutPlaceRow(pItems, iCount, iWidth, iY);
}

static inline float xuiFindLayoutChrome(xui_widget pWindow, const char* sName, float fFallback)
{
	xui_style_property_t tProperty = {.iSize = sizeof(tProperty)};
	if ( xuiWidgetGetResolvedStyleProperty(pWindow, sName, &tProperty) == XUI_OK &&
	     tProperty.tValue.iType == XUI_STYLE_VALUE_FLOAT &&
	     isfinite(tProperty.tValue.fFloat) && tProperty.tValue.fFloat >= 0 &&
	     tProperty.tValue.fFloat <= XUI_LAYOUT_UNBOUNDED ) return tProperty.tValue.fFloat;
	return fFallback;
}

#endif
