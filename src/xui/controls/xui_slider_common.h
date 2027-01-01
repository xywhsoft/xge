#ifndef XUI_SLIDER_COMMON_H
#define XUI_SLIDER_COMMON_H

#include "xui_leaf.h"
#include "xui_pointer_press_internal.h"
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
	float value;
	if ( !xuiInternalStyleBoundedMetric(w, name, XUI_LAYOUT_UNBOUNDED, &value) ) return current;
	return value > 0 ? value : fallback;
}

/* Geometry queries and dragging only depend on sizes, never on paint state. */
static inline float xuiSliderCommonStyledKnob(xui_widget w, bool range, float knob)
{
	return w->iResolvedStyleCount ?
		xuiSliderCommonStyleSize(w, range ? "rangeslider.knob.size" : "slider.knob.size", knob, 14) : knob;
}

static inline xui_slider_metrics_t xuiSliderCommonMetrics(xui_widget w, bool range, float track, float knob)
{
	if ( w->iResolvedStyleCount )
		track = xuiSliderCommonStyleSize(w, range ? "rangeslider.track.size" : "slider.track.size", track, 4);
	return (xui_slider_metrics_t){track, xuiSliderCommonStyledKnob(w, range, knob)};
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

/* A wheel notch can chain to a scrolling ancestor. Directional keys belong
 * to the focused slider even at its limit. */
static inline bool xuiSliderCommonInputValue(const xui_event_t* event, float min, float max,
	float step, float page, float* value)
{
	if ( event->iType == XUI_EVENT_POINTER_WHEEL ) {
		float delta = fabsf(event->fWheelY) >= fabsf(event->fWheelX) ? event->fWheelY : event->fWheelX;
		if ( !isfinite(delta) || delta == 0.0f ) return false;
		*value = xuiSliderCommonStepValue(*value, min, max, (double)delta * xuiSliderCommonStep(min, max, step, 0.01));
		return true;
	}
	int key = event->iKey;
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
	xui_rect_t content, float track, float knob, int orientation)
{
	if ( content.fW <= 0 || content.fH <= 0 ) return (xui_slider_common_rect_t){0};
	/* The effective knob fits both dimensions, so the track length cannot be negative. */
	float size = xuiSliderCommonEffectiveKnobSize(content, knob);
	float cross = track > 0 ? track : 4.0f;
	if ( orientation == XUI_ORIENTATION_HORIZONTAL ) {
		cross = xuiSliderCommonMin(cross, content.fH);
		return (xui_slider_common_rect_t){content.fX + size * 0.5f, content.fY + (content.fH - cross) * 0.5f,
			content.fW - size, cross};
	}
	cross = xuiSliderCommonMin(cross, content.fW);
	return (xui_slider_common_rect_t){content.fX + (content.fW - cross) * 0.5f, content.fY + size * 0.5f,
		cross, content.fH - size};
}

static inline float xuiSliderCommonCenter(xui_slider_common_rect_t track, int orientation, float rate)
{
	return orientation == XUI_ORIENTATION_HORIZONTAL ?
		track.fX + track.fW * rate : track.fY + track.fH * (1.0f - rate);
}

static inline float xuiSliderCommonKnobOrigin(xui_rect_t content, int orientation, float size, float center)
{
	float pos = center - size * 0.5f;
	return orientation == XUI_ORIENTATION_HORIZONTAL ?
		xuiSliderCommonClamp(pos, content.fX, content.fX + content.fW - size) :
		xuiSliderCommonClamp(pos, content.fY, content.fY + content.fH - size);
}

typedef struct xui_slider_layout_t {
	xui_rect_t content;
	xui_slider_common_rect_t track;
	float knob;
	int orientation;
} xui_slider_layout_t;

/* Only the knob size affects travel. Hit tests and drag projection do not
 * depend on the thickness of the painted rail. */
static XUI_NOINLINE xui_slider_layout_t xuiSliderCommonLayout(xui_widget w, bool range, int orientation,
	float track, float knob, bool knobOnly)
{
	xui_rect_t content = xuiWidgetGetContentRect(w);
	xui_slider_metrics_t size = knobOnly ?
		(xui_slider_metrics_t){0, xuiSliderCommonStyledKnob(w, range, knob)} :
		xuiSliderCommonMetrics(w, range, track, knob);
	return (xui_slider_layout_t){content, xuiSliderCommonTrackRect(content,
		size.fTrackSize, size.fKnobSize, orientation), xuiSliderCommonEffectiveKnobSize(content, size.fKnobSize), orientation};
}

static inline xui_slider_common_rect_t xuiSliderCommonKnobRect(const xui_slider_layout_t* layout, float rate)
{
	xui_rect_t content = layout->content;
	float size = layout->knob;
	if ( size <= 0 ) return (xui_slider_common_rect_t){0};
	int orientation = layout->orientation;
	float pos = xuiSliderCommonKnobOrigin(content, orientation, size, xuiSliderCommonCenter(layout->track, orientation, rate));
	if ( orientation == XUI_ORIENTATION_HORIZONTAL )
		return (xui_slider_common_rect_t){pos, content.fY + (content.fH - size) * 0.5f, size, size};
	return (xui_slider_common_rect_t){content.fX + (content.fW - size) * 0.5f, pos, size, size};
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

typedef struct xui_slider_drag_t {
	xui_pointer_owner_t owner;
	float offset;
	int point;
	uint32_t focusGeneration;
	uint8_t thumb; /* Range selection can move to the other thumb during the grab. */
} xui_slider_drag_t;

static inline bool xuiSliderCommonCanInteract(xui_widget widget)
{
	for ( xui_widget w = widget; w; w = w->pParent )
		if ( !w->bVisible || !w->bEnabled ) return false;
	return true;
}

static inline bool xuiSliderCommonAlive(xui_widget w)
{
	return xuiInternalWidgetIsValid(w) && !xuiInternalContextDestroyPending(w->pContext);
}

static int xuiSliderCommonCancel(xui_widget w, xui_slider_drag_t* drag)
{
	int result = xuiSliderCommonSyncState(w, false);
	int release = xuiInternalPointerOwnerCancel(w->pContext, w, &drag->owner);
	return result == XUI_OK ? release : result;
}

static inline int xuiSliderCommonAxis(const xui_event_t* event, int orientation)
{
	return orientation == XUI_ORIENTATION_HORIZONTAL ? event->fX : event->fY;
}

/* Focus was resolved when input was queued. Taking it again at dispatch would
 * let a second touch blur the first slider and cancel its independent grab. */
static int xuiSliderCommonGrab(xui_widget w, const xui_event_t* event, xui_slider_drag_t* drag,
	int orientation, int thumb, float offset)
{
	xui_context context = w->pContext;
	xui_pointer_owner_t next = {0};
	int status = xuiInternalPointerOwnerBegin(context, w, event, &next);
	if ( status != XUI_OK ) return status;
	/* Cancelling the previous drag can synchronously transfer capture again. */
	if ( !xuiSliderCommonAlive(w) || xuiGetPointerCaptureEx(context, next.iPointerId, next.iPointerType) != w )
		return XUI_EVENT_DISPATCH_STOP;
	if ( drag->owner.bActive ) {
		if ( !xuiInternalPointerOwnerMatches(&drag->owner, event) ) xuiInternalPointerOwnerCancel(context, w, &next);
		return XUI_EVENT_DISPATCH_STOP;
	}
	drag->owner = next;
	drag->point = xuiSliderCommonAxis(event, orientation);
	drag->focusGeneration = w->pContext->iFocusGeneration;
	drag->thumb = (uint8_t)thumb;
	drag->offset = offset;
	if ( !xuiSliderCommonCanInteract(w) ) {
		xuiSliderCommonCancel(w, drag);
		return XUI_EVENT_DISPATCH_STOP;
	}
	status = xuiSliderCommonSyncState(w, true);
	if ( status != XUI_OK ) xuiSliderCommonCancel(w, drag);
	return status;
}

/* Leave projection and the typed change callback to the individual control.
 * Never infer a new value from the rounded knob on cross-axis movement. */
static inline int xuiSliderCommonRoute(xui_widget w, const xui_event_t* event,
	xui_slider_drag_t* drag, int orientation, bool* project)
{
	xui_context context = w->pContext;
	xui_pointer_owner_t* owner = &drag->owner;
	bool active = owner->bActive != 0;
	*project = false;
	switch ( event->iType ) {
	case XUI_EVENT_POINTER_DOWN:
		if ( event->iButton != XUI_POINTER_BUTTON_LEFT || !xuiSliderCommonCanInteract(w) ||
		     !xuiSliderCommonPointerInside(w, event) ) return XUI_OK;
		if ( active ) {
			if ( xuiGetPointerCaptureEx(context, owner->iPointerId, owner->iPointerType) == w )
				return xuiInternalPointerOwnerMatches(owner, event) ? XUI_EVENT_DISPATCH_STOP : XUI_OK;
			/* A new down can precede the queued loss of the old pointer. */
			int status = xuiSliderCommonCancel(w, drag);
			if ( status != XUI_OK ) return status;
		}
		*project = true;
		return XUI_OK;
	case XUI_EVENT_POINTER_MOVE:
	case XUI_EVENT_POINTER_UP: {
		bool up = event->iType == XUI_EVENT_POINTER_UP;
		if ( up && event->iButton != XUI_POINTER_BUTTON_LEFT ) return XUI_OK;
		if ( !active ) return up ? XUI_OK : xuiSliderCommonSyncState(w, false);
		if ( !xuiInternalPointerOwnerMatches(owner, event) ) return XUI_OK;
		int point = xuiSliderCommonAxis(event, orientation);
		if ( xuiGetPointerCaptureEx(context, owner->iPointerId, owner->iPointerType) == w &&
		     !xuiInternalPointerMissedMouseRelease(event) && xuiSliderCommonCanInteract(w) ) {
			if ( drag->point != point ) {
				drag->point = point;
				*project = true;
				return XUI_OK;
			}
			if ( !up ) return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	}
	case XUI_EVENT_POINTER_CAPTURE_LOST:
		if ( !xuiInternalPointerOwnerMatches(owner, event) ||
		     xuiGetPointerCaptureEx(context, owner->iPointerId, owner->iPointerType) == w ) return XUI_OK;
		return xuiSliderCommonCancel(w, drag);
	case XUI_EVENT_BLUR:
		/* A previously queued blur can arrive after a new press. A real
		 * focus round trip must still cancel the grab it interrupted. */
		if ( active && (context->pFocusWidget != w || drag->focusGeneration != context->iFocusGeneration) )
			return xuiSliderCommonCancel(w, drag);
		/* fall through */
	case XUI_EVENT_FOCUS:
	case XUI_EVENT_POINTER_ENTER:
	case XUI_EVENT_POINTER_LEAVE:
		return xuiSliderCommonSyncState(w, active);
	case XUI_EVENT_POINTER_CLICK:
		return event->iButton == XUI_POINTER_BUTTON_LEFT ? XUI_EVENT_DISPATCH_STOP : XUI_OK;
	case XUI_EVENT_KEY_DOWN:
		if ( event->iKey != XUI_KEY_ESCAPE || !active ) return XUI_OK;
		break;
	case XUI_EVENT_ENABLED_CHANGED:
	case XUI_EVENT_VISIBLE_CHANGED: {
		int status = active && !xuiSliderCommonCanInteract(w) ?
			xuiSliderCommonCancel(w, drag) : xuiSliderCommonSyncState(w, active);
		return status == XUI_OK ? xuiWidgetInvalidate(w, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER) : status;
	}
	default:
		return XUI_OK;
	}
	int result = xuiSliderCommonCancel(w, drag);
	return result == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : result;
}

static inline int xuiSliderCommonAfterChange(xui_widget w, xui_slider_drag_t* drag, int status)
{
	if ( xuiSliderCommonAlive(w) && drag->owner.bActive && (status != XUI_OK || !xuiSliderCommonCanInteract(w)) )
		xuiSliderCommonCancel(w, drag);
	return status == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : status;
}

static XUI_NOINLINE xui_rect_t xuiSliderCommonOutputRect(xui_slider_common_rect_t tRect)
{
	return xuiInternalRectFromFloatNearest(tRect.fX, tRect.fY,
		tRect.fW, tRect.fH);
}

/* The fill ends at the snapped knob centers. Adding a separately rounded
 * interval to its start can lose a pixel right at a half-pixel boundary. */
static inline xui_rect_t xuiSliderCommonFillRect(const xui_slider_layout_t* layout,
	xui_rect_t fill, float start, float end)
{
	int orientation = layout->orientation;
	/* At zero the track already supplies the snapped starting edge. */
	int a = start == 0 ? (orientation == XUI_ORIENTATION_HORIZONTAL ? fill.fX : fill.fY + fill.fH) :
		xuiInternalSnapPixel(xuiSliderCommonCenter(layout->track, orientation, start));
	int b = xuiInternalSnapPixel(xuiSliderCommonCenter(layout->track, orientation, end));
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
	float a = xuiSliderCommonCenter(track, orientation, before);
	float b = xuiSliderCommonCenter(track, orientation, after);
	if ( xuiInternalSnapPixel(a) != xuiInternalSnapPixel(b) ) return false;
	/* Fractional knobs can move one edge while the fill stays on the same pixel. */
	float left = xuiSliderCommonKnobOrigin(content, orientation, knob, a);
	float right = xuiSliderCommonKnobOrigin(content, orientation, knob, b);
	return xuiInternalSnapPixel(left) == xuiInternalSnapPixel(right) &&
		xuiInternalSnapPixel(left + knob) == xuiInternalSnapPixel(right + knob);
}

static inline int xuiSliderCommonInvalidateValue(xui_widget widget, xui_widget_cache_render_proc builtin,
	bool range, float knob, int orientation, float min, float max, float oldStart, float start, float oldEnd, float end)
{
	const uint32_t paint = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	if ( (widget->iDirtyFlags & paint) == paint ) return XUI_OK;
	if ( widget->onCacheRender == builtin && !(widget->iDirtyFlags & XUI_WIDGET_DIRTY_CACHE) ) {
		xui_rect_t content = xuiWidgetGetContentRect(widget);
		/* Only movement along the track affects value damage. */
		knob = xuiSliderCommonEffectiveKnobSize(content, xuiSliderCommonStyledKnob(widget, range, knob));
		xui_slider_common_rect_t track = xuiSliderCommonTrackRect(content, 0, knob, orientation);
		if ( (oldStart == start || xuiSliderCommonSamePixels(content, track, knob, orientation,
				xuiSliderCommonRate(min, max, oldStart), xuiSliderCommonRate(min, max, start))) &&
		     (oldEnd == end || xuiSliderCommonSamePixels(content, track, knob, orientation,
				xuiSliderCommonRate(min, max, oldEnd), xuiSliderCommonRate(min, max, end))) &&
		     !xuiLeafHasAncestorPainter(widget) ) return XUI_OK;
	}
	return xuiLeafDirty(widget);
}

static inline float xuiSliderCommonDragValue(xui_widget pWidget, const xui_event_t* pEvent,
	float knob, int iOrientation, float fOffset, float fCurrent, float fMin, float fMax)
{
	xui_slider_common_rect_t tTrack = xuiSliderCommonTrackRect(xuiWidgetGetContentRect(pWidget),
		0, knob, iOrientation);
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
