#ifndef XUI_SLIDER_COMMON_H
#define XUI_SLIDER_COMMON_H

#include "xui_leaf.h"
#include <float.h>
#include <math.h>

typedef struct xui_slider_common_rect_t {
	float fX;
	float fY;
	float fW;
	float fH;
} xui_slider_common_rect_t;

typedef struct xui_slider_metrics_t {
	float fTrackSize;
	float fKnobSize;
} xui_slider_metrics_t;

typedef struct xui_slider_colors_t {
	uint32_t iTrackColor;
	uint32_t iFillColor;
	uint32_t iFillHoverColor;
	uint32_t iFillActiveColor;
	uint32_t iKnobColor;
	uint32_t iKnobBorderColor;
	uint32_t iFocusColor;
	uint32_t iDisabledColor;
} xui_slider_colors_t;

typedef struct xui_slider_paint_t {
	uint32_t iTrack;
	uint32_t iFill;
	uint32_t iKnob;
	uint32_t iBorder;
	uint32_t iFocus;
} xui_slider_paint_t;

static inline void xuiSliderCommonDefaults(xui_widget_type_desc_t* type)
{
	type->tLayout = (xui_layout_t){
		.iLayoutType = XUI_LAYOUT_MANUAL, .iFlowMode = XUI_FLOW_BLOCK, .iDock = XUI_DOCK_FILL,
		.iWidthMode = XUI_SIZE_CONTENT, .iHeightMode = XUI_SIZE_CONTENT,
		.iAlignX = XUI_ALIGN_START, .iAlignY = XUI_ALIGN_START, .iOverflow = XUI_OVERFLOW_CLIP,
		.iTableRowSpan = 1, .iTableColumnSpan = 1, .iGridColumnCount = 1,
		.fMaxWidth = XUI_LAYOUT_UNBOUNDED, .fMaxHeight = XUI_LAYOUT_UNBOUNDED, .fShrink = 1
	};
	type->tCachePolicy = (xui_cache_policy_t){.iSize = sizeof(xui_cache_policy_t),
		.iPolicy = XUI_CACHE_POLICY_SELF, .iFlags = XUI_CACHE_CLEAR_ON_UPDATE};
}

static inline uint32_t xuiSliderCommonState(xui_widget widget, bool dragging)
{
	uint32_t state = xuiWidgetGetInputState(widget);
	if ( state & XUI_WIDGET_STATE_DISABLED )
		return XUI_WIDGET_STATE_DISABLED;
	return (state & (XUI_WIDGET_STATE_HOVER | XUI_WIDGET_STATE_FOCUS)) |
		(dragging ? XUI_WIDGET_STATE_ACTIVE : 0);
}

static inline int xuiSliderCommonSyncState(xui_widget widget, bool dragging)
{
	uint32_t state = xuiSliderCommonState(widget, dragging);
	return xuiWidgetSetStateId(widget, state & XUI_WIDGET_STATE_ACTIVE ? XUI_WIDGET_STATE_ACTIVE : state);
}

static inline int xuiSliderCommonInitInput(xui_widget widget, xui_widget_event_proc handler)
{
	/* Hover changes the fill without suppressing the keyboard focus outline. */
	static const uint32_t states[] = {
		0, XUI_WIDGET_STATE_HOVER, XUI_WIDGET_STATE_ACTIVE, XUI_WIDGET_STATE_FOCUS,
		XUI_WIDGET_STATE_DISABLED, XUI_WIDGET_STATE_HOVER | XUI_WIDGET_STATE_FOCUS
	};
	int status = xuiWidgetSetPadding(widget, (xui_thickness_t){0});
	if ( status == XUI_OK ) status = xuiWidgetSetOverflow(widget, XUI_OVERFLOW_CLIP);
	if ( status == XUI_OK ) status = xuiWidgetSetFocusable(widget, 1);
	if ( status == XUI_OK ) status = xuiWidgetSetTabStop(widget, 1);
	if ( status == XUI_OK ) status = xuiInternalWidgetInitCacheStates(widget, states, (int)(sizeof(states) / sizeof(states[0])));
	if ( status == XUI_OK ) status = xuiInternalWidgetInitPressEvents(widget, handler, XUI_EVENT_POINTER_WHEEL);
	return status;
}

static inline int xuiSliderCommonMetricValid(float fValue, float fMin)
{
	return isfinite(fValue) && fValue >= fMin &&
	       fValue <= XUI_LAYOUT_UNBOUNDED;
}

static inline float xuiSliderCommonClamp(float fValue, float fMin, float fMax)
{
	if ( fValue < fMin ) return fMin;
	if ( fValue > fMax ) return fMax;
	return fValue;
}

static inline float xuiSliderCommonAbs(float fValue)
{
	return (fValue < 0.0f) ? -fValue : fValue;
}

static inline float xuiSliderCommonMin(float fA, float fB)
{
	return (fA < fB) ? fA : fB;
}

static inline float xuiSliderCommonMax(float fA, float fB)
{
	return (fA > fB) ? fA : fB;
}

static float xuiSliderCommonStyleSize(xui_widget w, const char* name, float current, float fallback)
{
	xui_style_property_t prop = {.iSize = sizeof(prop)};
	if ( xuiWidgetGetResolvedStyleProperty(w, name, &prop) != XUI_OK ||
	     prop.tValue.iType != XUI_STYLE_VALUE_FLOAT || !xuiSliderCommonMetricValid(prop.tValue.fFloat, 0) )
		return current;
	return prop.tValue.fFloat > 0 ? prop.tValue.fFloat : fallback;
}

/* Geometry queries and dragging only depend on sizes, never on paint state. */
static inline xui_slider_metrics_t xuiSliderCommonMetrics(xui_widget w, bool range, float track, float knob)
{
	if ( w->iResolvedStyleCount ) {
		track = xuiSliderCommonStyleSize(w, range ? "rangeslider.track.size" : "slider.track.size", track, 4);
		knob = xuiSliderCommonStyleSize(w, range ? "rangeslider.knob.size" : "slider.knob.size", knob, 14);
	}
	return (xui_slider_metrics_t){track, knob};
}

static inline int xuiSliderCommonMeasure(xui_slider_metrics_t sizes, int orientation,
	xui_vec2_t limit, xui_vec2_t* size)
{
	float cross = xuiSliderCommonMax(18, xuiSliderCommonMax(sizes.fKnobSize, sizes.fTrackSize));
	float length = xuiSliderCommonMin(XUI_LAYOUT_UNBOUNDED, xuiSliderCommonMax(sizes.fKnobSize * 8, 144));
	return orientation == XUI_ORIENTATION_HORIZONTAL ?
		xuiLeafMeasure(limit, size, length, cross) : xuiLeafMeasure(limit, size, cross, length);
}

static inline uint32_t xuiSliderCommonColorWithAlpha(uint32_t iColor, uint32_t iAlpha)
{
	if ( (iColor & 0xffu) == 0u ) return iColor;
	return (iColor & 0xffffff00u) | (iAlpha & 0xffu);
}

static uint32_t xuiSliderCommonLighten(uint32_t iColor, int iAmount)
{
	int iR;
	int iG;
	int iB;
	uint32_t iA;

	iR = (int)((iColor >> 24) & 0xffu) + iAmount;
	iG = (int)((iColor >> 16) & 0xffu) + iAmount;
	iB = (int)((iColor >> 8) & 0xffu) + iAmount;
	iA = iColor & 0xffu;
	if ( iR < 0 ) iR = 0;
	if ( iR > 255 ) iR = 255;
	if ( iG < 0 ) iG = 0;
	if ( iG > 255 ) iG = 255;
	if ( iB < 0 ) iB = 0;
	if ( iB > 255 ) iB = 255;
	return XUI_COLOR_RGBA(iR, iG, iB, iA);
}

static inline int xuiSliderCommonSetColors(xui_widget widget, xui_slider_colors_t* colors,
	uint32_t track, uint32_t fill, uint32_t knob, uint32_t focus, uint32_t disabled)
{
	if ( !colors ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( colors->iTrackColor == track && colors->iFillColor == fill && colors->iKnobColor == knob &&
	     colors->iFocusColor == focus && colors->iDisabledColor == disabled ) return XUI_OK;
	int status = xuiWidgetInvalidate(widget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( status != XUI_OK ) return status;
	colors->iTrackColor = track;
	if ( colors->iFillColor != fill ) {
		colors->iFillColor = fill;
		colors->iFillHoverColor = xuiSliderCommonLighten(fill, 12);
		colors->iFillActiveColor = xuiSliderCommonLighten(fill, -18);
	}
	colors->iKnobColor = knob;
	colors->iFocusColor = focus;
	colors->iDisabledColor = disabled;
	return XUI_OK;
}

static inline xui_slider_paint_t xuiSliderCommonPaint(xui_widget w, bool range,
	const xui_slider_colors_t* colors, uint32_t state)
{
	xui_slider_paint_t paint = {0};
	xuiLeafDirtyOtherStates(w, state);
	paint.iBorder = xuiLeafColor(w, range ? "rangeslider.knob.border_color" : "slider.knob.border_color",
		colors->iKnobBorderColor);
	if ( state & XUI_WIDGET_STATE_DISABLED ) {
		paint.iFill = xuiLeafColor(w, range ? "rangeslider.disabled.color" : "slider.disabled.color", colors->iDisabledColor);
		paint.iTrack = xuiSliderCommonColorWithAlpha(paint.iFill, 72);
		paint.iKnob = xuiLeafColor(w, range ? "rangeslider.knob.disabled_color" : "slider.knob.disabled_color",
			XUI_COLOR_RGBA(232, 237, 244, 255));
		paint.iBorder = xuiSliderCommonColorWithAlpha(paint.iBorder, 105);
		return paint;
	}
	paint.iTrack = xuiLeafColor(w, range ? "rangeslider.track.color" : "slider.track.color", colors->iTrackColor);
	paint.iKnob = xuiLeafColor(w, range ? "rangeslider.knob.color" : "slider.knob.color", colors->iKnobColor);
	if ( state & XUI_WIDGET_STATE_ACTIVE )
		paint.iFill = xuiLeafColor(w, range ? "rangeslider.fill.active_color" : "slider.fill.active_color", colors->iFillActiveColor);
	else if ( state & XUI_WIDGET_STATE_HOVER )
		paint.iFill = xuiLeafColor(w, range ? "rangeslider.fill.hover_color" : "slider.fill.hover_color", colors->iFillHoverColor);
	else
		paint.iFill = xuiLeafColor(w, range ? "rangeslider.fill.color" : "slider.fill.color", colors->iFillColor);
	if ( state & XUI_WIDGET_STATE_FOCUS )
		paint.iFocus = xuiLeafColor(w, range ? "rangeslider.focus.color" : "slider.focus.color", colors->iFocusColor);
	return paint;
}

static inline int xuiSliderCommonColorAlpha(uint32_t iColor)
{
	return (int)(iColor & 0xffu);
}

static inline int xuiSliderCommonDrawRectStroke(xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	if ( (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) || (fWidth <= 0.0f) || (xuiSliderCommonColorAlpha(iColor) == 0) ) {
		return XUI_OK;
	}
	return xuiInternalDrawRectStroke(pDraw, tRect, fWidth, iColor);
}

static inline void xuiSliderCommonNormalizeRange(float* pMin, float* pMax)
{
	float fSwap;

	if ( (*pMax) < (*pMin) ) {
		fSwap = *pMin;
		*pMin = *pMax;
		*pMax = fSwap;
	}
	if ( (*pMax) == (*pMin) ) {
		*pMax = (*pMin) + 1.0f;
		if ( !isfinite(*pMax) || (*pMax == *pMin) ) {
			*pMax = nextafterf(*pMin, INFINITY);
			if ( !isfinite(*pMax) ) {
				*pMax = *pMin;
				*pMin = nextafterf(*pMax, -INFINITY);
			}
		}
	}
}

static inline float xuiSliderCommonRate(float fMin, float fMax, float fValue)
{
	double fRate;

	if ( fMax == fMin ) return 0.0f;
	fRate = ((double)fValue - (double)fMin) /
		((double)fMax - (double)fMin);
	if ( fRate <= 0.0 ) return 0.0f;
	if ( fRate >= 1.0 ) return 1.0f;
	return (float)fRate;
}

static XUI_NOINLINE float xuiSliderCommonStep(float fMin, float fMax,
	float fConfigured, double fFraction)
{
	double fRange;
	double fStep;

	if ( fConfigured > 0.0f ) return fConfigured;
	fRange = (double)fMax - (double)fMin;
	fStep = (fRange > 0.0) ? (fRange * fFraction) : 1.0;
	if ( (fRange >= 1.0) && (fStep < 1.0) ) fStep = 1.0;
	if ( fStep > (double)FLT_MAX ) fStep = (double)FLT_MAX;
	/* A percentage of a nonempty subnormal range can round to zero. */
	return (float)fStep > 0.0f ? (float)fStep : nextafterf(0.0f, 1.0f);
}

static inline float xuiSliderCommonValueWithDelta(float fValue, float fMin,
	float fMax, double fDelta)
{
	double fResult;

	if ( isnan(fDelta) || fDelta == 0.0 ) return fValue;
	fResult = (double)fValue + fDelta;
	if ( fResult <= (double)fMin ) return fMin;
	if ( fResult >= (double)fMax ) return fMax;
	return (float)fResult;
}

/* Discrete inputs must make progress even when one step rounds back to the
 * current float. Continuous scroll offsets retain their normal rounding. */
static XUI_NOINLINE float xuiSliderCommonStepValue(float fValue, float fMin,
	float fMax, double fDelta)
{
	float fNext = xuiSliderCommonValueWithDelta(fValue, fMin, fMax, fDelta);
	if ( fNext != fValue ) return fNext;
	if ( fDelta > 0 && fValue < fMax ) return nextafterf(fValue, fMax);
	if ( fDelta < 0 && fValue > fMin ) return nextafterf(fValue, fMin);
	return fValue;
}

/* Range sliders clamp the result again to the active thumb's interval. */
static inline bool xuiSliderCommonKeyValue(int key, float min, float max, float step, float page, float* value)
{
	switch ( key ) {
	case XUI_KEY_HOME: *value = min; return true;
	case XUI_KEY_END: *value = max; return true;
	case XUI_KEY_PAGE_DOWN:
	case XUI_KEY_PAGE_UP:
		step = xuiSliderCommonStep(min, max, page, 0.10);
		break;
	case XUI_KEY_LEFT:
	case XUI_KEY_DOWN:
	case XUI_KEY_RIGHT:
	case XUI_KEY_UP:
		step = xuiSliderCommonStep(min, max, step, 0.01);
		break;
	default:
		return false;
	}
	if ( key == XUI_KEY_LEFT || key == XUI_KEY_DOWN || key == XUI_KEY_PAGE_DOWN ) step = -step;
	*value = xuiSliderCommonStepValue(*value, min, max, step);
	return true;
}

static inline float xuiSliderCommonEffectiveKnobSize(xui_rect_t tContent, float fKnobSize)
{
	return xuiSliderCommonMin((fKnobSize > 0.0f) ? fKnobSize : 14.0f,
		xuiSliderCommonMin((float)tContent.fW, (float)tContent.fH));
}

static inline xui_slider_common_rect_t xuiSliderCommonTrackRect(
	xui_rect_t tContent, float fTrackSize, float fKnobSize, int iOrientation)
{
	xui_slider_common_rect_t tTrack;
	float fCrossSize;
	float fInset;

	if ( (tContent.fW <= 0.0f) || (tContent.fH <= 0.0f) ) {
		return (xui_slider_common_rect_t){0};
	}
	tTrack = (xui_slider_common_rect_t){tContent.fX, tContent.fY,
		tContent.fW, tContent.fH};
	fCrossSize = (fTrackSize > 0.0f) ? fTrackSize : 4.0f;
	fInset = xuiSliderCommonEffectiveKnobSize(tContent, fKnobSize) * 0.5f;
	if ( iOrientation == XUI_ORIENTATION_HORIZONTAL ) {
		if ( fCrossSize > tContent.fH ) fCrossSize = tContent.fH;
		tTrack.fX = tContent.fX + fInset;
		tTrack.fW = tContent.fW - fInset * 2.0f;
		tTrack.fY = tContent.fY + (tContent.fH - fCrossSize) * 0.5f;
		tTrack.fH = fCrossSize;
	} else {
		if ( fCrossSize > tContent.fW ) fCrossSize = tContent.fW;
		tTrack.fY = tContent.fY + fInset;
		tTrack.fH = tContent.fH - fInset * 2.0f;
		tTrack.fX = tContent.fX + (tContent.fW - fCrossSize) * 0.5f;
		tTrack.fW = fCrossSize;
	}
	if ( tTrack.fW < 0.0f ) tTrack.fW = 0.0f;
	if ( tTrack.fH < 0.0f ) tTrack.fH = 0.0f;
	return tTrack;
}

static inline float xuiSliderCommonCenter(xui_slider_common_rect_t track, int orientation, float rate)
{
	return orientation == XUI_ORIENTATION_HORIZONTAL ?
		track.fX + track.fW * rate : track.fY + track.fH * (1.0f - rate);
}

static inline xui_slider_common_rect_t xuiSliderCommonKnobRect(
	xui_rect_t tContent, xui_slider_common_rect_t tTrack, float fKnobSize,
	int iOrientation, float fRate)
{
	xui_slider_common_rect_t tRect;
	float fSize;
	if ( tContent.fW <= 0 || tContent.fH <= 0 ) return (xui_slider_common_rect_t){0};
	fSize = xuiSliderCommonEffectiveKnobSize(tContent, fKnobSize);
	float pos = xuiSliderCommonCenter(tTrack, iOrientation, fRate) - fSize * 0.5f;
	tRect.fW = tRect.fH = fSize;
	if ( iOrientation == XUI_ORIENTATION_HORIZONTAL ) {
		tRect.fX = xuiSliderCommonClamp(pos, tContent.fX, tContent.fX + tContent.fW - fSize);
		tRect.fY = tContent.fY + (tContent.fH - fSize) * 0.5f;
	} else {
		tRect.fX = tContent.fX + (tContent.fW - fSize) * 0.5f;
		tRect.fY = xuiSliderCommonClamp(pos, tContent.fY, tContent.fY + tContent.fH - fSize);
	}
	return tRect;
}

static inline int xuiSliderCommonRectContains(xui_rect_t tRect, float fX, float fY)
{
	return (tRect.fW > 0.0f) &&
	       (tRect.fH > 0.0f) &&
	       (fX >= tRect.fX) &&
	       (fY >= tRect.fY) &&
	       (fX < (tRect.fX + tRect.fW)) &&
	       (fY < (tRect.fY + tRect.fH));
}

static inline int xuiSliderCommonPointerInside(xui_widget pWidget, const xui_event_t* pEvent)
{
	xui_rect_t tWorld;
	xui_rect_t tContent;
	float fLocalX;
	float fLocalY;

	if ( (pWidget == NULL) || (pEvent == NULL) ) {
		return 0;
	}
	tWorld = xuiWidgetGetWorldRect(pWidget);
	tContent = xuiWidgetGetContentRect(pWidget);
	fLocalX = (float)((double)pEvent->fX - tWorld.fX);
	fLocalY = (float)((double)pEvent->fY - tWorld.fY);
	return xuiSliderCommonRectContains(tContent, fLocalX, fLocalY);
}

static inline xui_rect_t xuiSliderCommonOutputRect(xui_slider_common_rect_t tRect)
{
	return xuiInternalRectFromFloatNearest(tRect.fX, tRect.fY,
		tRect.fW, tRect.fH);
}

/* The fill ends at the snapped knob centers. Adding a separately rounded
 * interval to its start can lose a pixel right at a half-pixel boundary. */
static inline xui_rect_t xuiSliderCommonFillRect(xui_slider_common_rect_t track,
	int orientation, float start, float end)
{
	xui_rect_t fill = xuiSliderCommonOutputRect(track);
	int a = xuiInternalSnapPixel(xuiSliderCommonCenter(track, orientation, start));
	int b = xuiInternalSnapPixel(xuiSliderCommonCenter(track, orientation, end));
	if ( orientation == XUI_ORIENTATION_HORIZONTAL ) {
		fill.fX = a;
		fill.fW = b - a;
	} else {
		fill.fY = b;
		fill.fH = a - b;
	}
	return fill;
}

static inline bool xuiSliderCommonSamePixels(xui_rect_t content, xui_slider_common_rect_t track,
	float knob, int orientation, float before, float after)
{
	if ( before == after ) return true;
	if ( xuiInternalSnapPixel(xuiSliderCommonCenter(track, orientation, before)) !=
	     xuiInternalSnapPixel(xuiSliderCommonCenter(track, orientation, after)) ) return false;
	/* A fractional knob can change just one edge without moving its center pixel. */
	xui_slider_common_rect_t a = xuiSliderCommonKnobRect(content, track, knob, orientation, before);
	xui_slider_common_rect_t b = xuiSliderCommonKnobRect(content, track, knob, orientation, after);
	float left = orientation == XUI_ORIENTATION_HORIZONTAL ? a.fX : a.fY;
	float right = orientation == XUI_ORIENTATION_HORIZONTAL ? b.fX : b.fY;
	return xuiInternalSnapPixel(left) == xuiInternalSnapPixel(right) &&
		xuiInternalSnapPixel(left + a.fW) == xuiInternalSnapPixel(right + b.fW);
}

static inline int xuiSliderCommonInvalidateValue(xui_widget widget, xui_widget_cache_render_proc builtin,
	xui_slider_metrics_t sizes, int orientation, float oldStart, float start, float oldEnd, float end)
{
	if ( widget->onCacheRender == builtin && !(widget->iDirtyFlags & XUI_WIDGET_DIRTY_CACHE) ) {
		xui_rect_t content = xuiWidgetGetContentRect(widget);
		xui_slider_common_rect_t track = xuiSliderCommonTrackRect(content, sizes.fTrackSize, sizes.fKnobSize, orientation);
		if ( xuiSliderCommonSamePixels(content, track, sizes.fKnobSize, orientation, oldStart, start) &&
		     xuiSliderCommonSamePixels(content, track, sizes.fKnobSize, orientation, oldEnd, end) &&
		     !xuiLeafHasAncestorPainter(widget) ) return XUI_OK;
	}
	return xuiInternalWidgetInvalidatePaintIfNeeded(widget);
}

static inline float xuiSliderCommonDragValue(xui_widget pWidget, const xui_event_t* pEvent,
	xui_slider_metrics_t sizes, int iOrientation, float fOffset, float fCurrent, float fMin, float fMax)
{
	xui_slider_common_rect_t tTrack = xuiSliderCommonTrackRect(xuiWidgetGetContentRect(pWidget),
		sizes.fTrackSize, sizes.fKnobSize, iOrientation);
	xui_rect_t tWorld = xuiWidgetGetWorldRect(pWidget);
	float fRate;
	double fValue;
	if ( iOrientation == XUI_ORIENTATION_HORIZONTAL ) {
		if ( tTrack.fW <= 0 ) return fCurrent;
		float x = (float)((double)pEvent->fX - tWorld.fX) - fOffset;
		fRate = (x - tTrack.fX) / tTrack.fW;
	} else {
		if ( tTrack.fH <= 0 ) return fCurrent;
		float y = (float)((double)pEvent->fY - tWorld.fY) - fOffset;
		fRate = 1.0f - ((y - tTrack.fY) / tTrack.fH);
	}
	/* Adding the full span to a much larger negative minimum can lose the maximum. */
	if ( fRate <= 0.0f ) return fMin;
	if ( fRate >= 1.0f ) return fMax;
	fValue = (double)fMin + ((double)fMax - (double)fMin) * (double)fRate;
	if ( fValue <= (double)fMin ) return fMin;
	if ( fValue >= (double)fMax ) return fMax;
	return (float)fValue;
}

#endif
