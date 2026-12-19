#ifndef XUI_BOX_H
#define XUI_BOX_H

#include "xui_internal.h"
#include <math.h>

/* The requested radius belongs to the control, not to a cache state. */
static inline int xuiInternalRadiusValid(float fRadius)
{
	return fRadius == XUI_RADIUS_CAPSULE || (isfinite(fRadius) && fRadius >= 0.0f);
}

static inline int xuiInternalSetRadius(xui_widget pWidget, float* pValue, float fRadius)
{
	if ( !pValue || !xuiInternalRadiusValid(fRadius) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( *pValue == fRadius ) return XUI_OK;
	int iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet == XUI_OK ) *pValue = fRadius;
	return iRet;
}

static inline float xuiInternalStyleRadius(xui_widget pWidget, const char* sName, float fBase)
{
	if ( pWidget->iResolvedStyleCount == 0 ) return fBase;
	xui_style_property_t tProp = {.iSize = sizeof(tProp)};
	if ( xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProp) == XUI_OK &&
	     tProp.tValue.iType == XUI_STYLE_VALUE_FLOAT && xuiInternalRadiusValid(tProp.tValue.fFloat) ) {
		return tProp.tValue.fFloat;
	}
	return fBase;
}

/* Keep half-pixel radii for odd sizes. Only clamp after pixel snapping. */
static inline float xuiInternalBoxRadius(xui_rect_t tRect, float fRadius)
{
	if ( fRadius == 0.0f || tRect.fW <= 0 || tRect.fH <= 0 ) return 0.0f;
	float fLimit = (tRect.fW < tRect.fH ? tRect.fW : tRect.fH) * 0.5f;
	return (fRadius == XUI_RADIUS_CAPSULE || fRadius > fLimit) ? fLimit : fRadius;
}

int xuiInternalDrawBox(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect,
	float fRadius, uint32_t iFill, float fWidth, uint32_t iBorder);
int xuiInternalFillBoxPart(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tBox,
	xui_rect_t tPart, float fRadius, uint32_t iFill);

#endif
