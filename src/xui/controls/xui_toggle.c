#include "xui_config.h"
#if XUI_ENABLE_TOGGLE
#include "xui_internal.h"
#include "xui_box.h"
#include "xui_choice_press.h"
#include "xui_choice_indicator.h"

#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#define XUI_TOGGLE_SURFACE_DEPENDENCY_COUNT	2

typedef struct xui_toggle_metrics_t {
	float width, height, thumb, gap, padding, innerGap;
	uint32_t flags;
	bool inner;
} xui_toggle_metrics_t;

typedef struct xui_toggle_geometry_t {
	xui_rect_t track, text, thumb[2], inner[2];
	int width, height;
	uint32_t generation, styleVersion, flags;
} xui_toggle_geometry_t;

typedef struct xui_toggle_data_t {
	char* sText;
	char* sUncheckedText;
	char* sCheckedText;
	int iTextCapacity;
	int iUncheckedTextCapacity;
	int iCheckedTextCapacity;
	bool bChecked;
	bool bUseBuiltinAtlas;
	xui_font pFont;
	xui_toggle_change_proc onChange;
	void* pChangeUser;
	uint32_t iTextColor;
	uint32_t iDisabledTextColor;
	uint32_t iUncheckedTextColor;
	uint32_t iCheckedTextColor;
	uint32_t iTextFlags;
	uint32_t iAccentColor;
	uint32_t iAccentHoverColor;
	uint32_t iAccentActiveColor;
	uint32_t iTrackColor;
	uint32_t iTrackHoverColor;
	uint32_t iFocusColor;
	float fTrackRadius;
	float fTrackWidth;
	float fTrackHeight;
	float fThumbSize;
	float fGap;
	float fInnerTextPadding;
	float fInnerTextGap;
	xui_choice_press_t tPress;
	xui_surface pUncheckedSurface;
	xui_surface pCheckedSurface;
	xui_rect_t tUncheckedSrc;
	xui_rect_t tCheckedSrc;
	xui_toggle_geometry_t tGeometry;
	int iChangeCount;
	xui_surface_dependency_t arrSurfaceDependencies[XUI_TOGGLE_SURFACE_DEPENDENCY_COUNT];
} xui_toggle_data_t;

/* The enclosing native input/accessibility operation protects all control
 * storage through the full callback return tail. The typed slot is unchanged. */
static void __xuiToggleInvokeOwnedChange(xui_widget widget,xui_toggle_data_t* data,xui_toggle_change_proc callback,void* user,int value)
{
    if(!widget->pEventOwners || !widget->pEventOwners->pBindings){callback(widget,value,user);return;}
    xui_callback_snapshot_t snapshot={0};
    if(xuiInternalCallbackSnapshotBeginReported(widget,&data->onChange,&user,&snapshot)!=XUI_OK)return;
    callback(widget,value,user);
    (void)xuiInternalCallbackSnapshotEnd(&snapshot,XUI_OK);
}


static int __xuiToggleFloatValid(float fValue)
{
	return isfinite(fValue) &&
	       fValue >= -XUI_LAYOUT_UNBOUNDED &&
	       fValue <= XUI_LAYOUT_UNBOUNDED;
}

static int __xuiToggleNonNegativeFloatValid(float fValue)
{
	return __xuiToggleFloatValid(fValue) && fValue >= 0.0f;
}

static int __xuiToggleSourceRectValid(xui_rect_t tRect)
{
	return __xuiToggleFloatValid(tRect.fX) &&
	       __xuiToggleFloatValid(tRect.fY) &&
	       __xuiToggleNonNegativeFloatValid(tRect.fW) &&
	       __xuiToggleNonNegativeFloatValid(tRect.fH);
}

static int __xuiToggleRectEqual(xui_rect_t tA, xui_rect_t tB)
{
	return tA.fX == tB.fX && tA.fY == tB.fY &&
	       tA.fW == tB.fW && tA.fH == tB.fH;
}

static int __xuiToggleDescValid(const xui_toggle_desc_t* pDesc)
{
	return (pDesc == NULL) ||
		(pDesc->iSize >= sizeof(*pDesc) &&
		 __xuiToggleNonNegativeFloatValid(pDesc->fTrackWidth) &&
		 __xuiToggleNonNegativeFloatValid(pDesc->fTrackHeight) &&
		 __xuiToggleNonNegativeFloatValid(pDesc->fThumbSize) &&
		 __xuiToggleNonNegativeFloatValid(pDesc->fGap) &&
		 __xuiToggleNonNegativeFloatValid(pDesc->fInnerTextPadding) &&
		 __xuiToggleNonNegativeFloatValid(pDesc->fInnerTextGap));
}

static int __xuiToggleTextRequired(const char* sText, int* pRequired)
{
	size_t iLength;

	if ( pRequired == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( sText == NULL ) {
		sText = "";
	}
	iLength = strlen(sText);
	if ( iLength >= (size_t)INT_MAX ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*pRequired = (int)iLength + 1;
	return XUI_OK;
}

static int __xuiToggleTextSet(xui_toggle_data_t* pData, const char* sText)
{
	int iRequired;
	int iRet;

	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = __xuiToggleTextRequired(sText, &iRequired);
	if ( iRet != XUI_OK ) return iRet;
	if ( sText == NULL ) sText = "";
	iRet = xuiInternalTextBufferReserve(&pData->sText,
		&pData->iTextCapacity, iRequired);
	if ( iRet != XUI_OK ) return iRet;
	memmove(pData->sText, sText, (size_t)iRequired);
	return XUI_OK;
}

static int __xuiToggleTextInBuffer(const char* sText, const char* sBuffer, int iCapacity)
{
	uintptr_t iTextAddress;
	uintptr_t iBufferAddress;

	if ( sText == NULL || sBuffer == NULL || iCapacity <= 0 ) return 0;
	iTextAddress = (uintptr_t)(const void*)sText;
	iBufferAddress = (uintptr_t)(const void*)sBuffer;
	return iTextAddress >= iBufferAddress &&
		iTextAddress - iBufferAddress < (uintptr_t)iCapacity;
}

static int __xuiToggleInnerTextSet(xui_widget pWidget, xui_toggle_data_t* pData,
	const char* sUncheckedText, const char* sCheckedText)
{
	char* sUncheckedCopy;
	char* sCheckedCopy;
	int iUncheckedRequired;
	int iCheckedRequired;
	int iRet;

	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( sUncheckedText == NULL ) sUncheckedText = "";
	if ( sCheckedText == NULL ) sCheckedText = "";
	iRet = __xuiToggleTextRequired(sUncheckedText, &iUncheckedRequired);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiToggleTextRequired(sCheckedText, &iCheckedRequired);
	if ( iRet != XUI_OK ) return iRet;
	sUncheckedCopy = NULL;
	sCheckedCopy = NULL;
	if ( __xuiToggleTextInBuffer(sUncheckedText, pData->sCheckedText,
	     pData->iCheckedTextCapacity) ) {
		sUncheckedCopy = (char*)xrtMalloc((size_t)iUncheckedRequired);
		if ( sUncheckedCopy == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
		memcpy(sUncheckedCopy, sUncheckedText, (size_t)iUncheckedRequired);
		sUncheckedText = sUncheckedCopy;
	}
	if ( __xuiToggleTextInBuffer(sCheckedText, pData->sUncheckedText,
	     pData->iUncheckedTextCapacity) ) {
		sCheckedCopy = (char*)xrtMalloc((size_t)iCheckedRequired);
		if ( sCheckedCopy == NULL ) {
			iRet = XUI_ERROR_OUT_OF_MEMORY;
			goto cleanup;
		}
		memcpy(sCheckedCopy, sCheckedText, (size_t)iCheckedRequired);
		sCheckedText = sCheckedCopy;
	}
	iRet = xuiInternalTextBufferReserve(&pData->sUncheckedText,
		&pData->iUncheckedTextCapacity, iUncheckedRequired);
	if ( iRet == XUI_OK ) {
		iRet = xuiInternalTextBufferReserve(&pData->sCheckedText,
			&pData->iCheckedTextCapacity, iCheckedRequired);
	}
	if ( iRet == XUI_OK && pWidget != NULL ) {
		iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT |
			XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	if ( iRet == XUI_OK ) {
		memmove(pData->sUncheckedText, sUncheckedText, (size_t)iUncheckedRequired);
		memmove(pData->sCheckedText, sCheckedText, (size_t)iCheckedRequired);
	}
cleanup:
	if ( sUncheckedCopy != NULL ) xrtFree(sUncheckedCopy);
	if ( sCheckedCopy != NULL ) xrtFree(sCheckedCopy);
	return iRet;
}

static int __xuiToggleInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser);

static XUI_NOINLINE xui_toggle_data_t* __xuiToggleGetData(xui_widget pWidget)
{
	return xuiInternalIndicatorData(pWidget, __xuiToggleInit, "toggle");
}

static int __xuiToggleDataAlive(xui_widget pWidget, const xui_toggle_data_t* pData)
{
	return (pData != NULL) && (__xuiToggleGetData(pWidget) == pData);
}

static uint32_t __xuiToggleComputeState(xui_widget pWidget, xui_toggle_data_t* pData)
{
	return xuiInternalChoiceInputState(pWidget, &pData->tPress) |
		(pData->bChecked ? XUI_TOGGLE_STATE_CHECKED : 0);
}

static uint32_t __xuiToggleStateId(uint32_t iState)
{
	return xuiInternalChoiceStateId(iState, XUI_TOGGLE_STATE_CHECKED);
}

static int __xuiToggleSyncState(xui_widget pWidget, xui_toggle_data_t* pData)
{
	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return xuiInternalChoiceSetVisualState(pWidget, &pData->tPress,
		__xuiToggleStateId(__xuiToggleComputeState(pWidget, pData)));
}

static int __xuiToggleHasSurfaceIndicator(const xui_toggle_data_t* pData)
{
	return (pData != NULL) &&
	       ((pData->pCheckedSurface != NULL) || (pData->pUncheckedSurface != NULL) || pData->bUseBuiltinAtlas);
}

static int __xuiToggleHasInnerLabels(const xui_toggle_data_t* pData)
{
	return (pData != NULL) &&
	       (((pData->sUncheckedText != NULL) && (pData->sUncheckedText[0] != '\0')) ||
	        ((pData->sCheckedText != NULL) && (pData->sCheckedText[0] != '\0')));
}

static int __xuiToggleHasInnerText(const xui_toggle_data_t* pData)
{
	return !__xuiToggleHasSurfaceIndicator(pData) && __xuiToggleHasInnerLabels(pData);
}

static uint32_t __xuiToggleIndicatorDirty(const xui_toggle_data_t* pData, int bSurfaceIndicator)
{
	uint32_t iDirty = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	if ( bSurfaceIndicator != __xuiToggleHasSurfaceIndicator(pData) &&
	     __xuiToggleHasInnerLabels(pData) ) iDirty |= XUI_WIDGET_DIRTY_LAYOUT;
	return iDirty;
}

static xui_toggle_metrics_t __xuiToggleMetrics(xui_widget w, const xui_toggle_data_t* data)
{
	xui_toggle_metrics_t m = {data->fTrackWidth, data->fTrackHeight, data->fThumbSize, data->fGap,
		data->fInnerTextPadding, data->fInnerTextGap, data->iTextFlags, __xuiToggleHasInnerText(data)};
	if ( w->iResolvedStyleCount ) {
		int flags;
		xuiInternalStyleMetric(w, "toggle.track.width", &m.width);
		xuiInternalStyleMetric(w, "toggle.track.height", &m.height);
		xuiInternalStyleMetric(w, "toggle.thumb.size", &m.thumb);
		xuiInternalStyleMetric(w, "choice.indicator.gap", &m.gap);
		if ( m.inner ) {
			xuiInternalStyleMetric(w, "toggle.inner_text.padding", &m.padding);
			xuiInternalStyleMetric(w, "toggle.inner_text.gap", &m.innerGap);
		}
		if ( xuiInternalStyleInt(w, "text.flags", &flags) ) m.flags = (uint32_t)flags | XUI_TEXT_CLIP;
	}
	if ( m.width < 2 ) m.width = 2;
	if ( m.height < 2 ) m.height = 2;
	return m;
}

static bool __xuiToggleMeasureText(xui_widget w, const xui_toggle_data_t* data, uint32_t flags,
	const char* text, xui_vec2_t* size)
{
	*size = (xui_vec2_t){0};
	if ( !text || !*text ) return true;
	xui_text_item_t item = xuiInternalIndicatorText(w, data->pFont, text, flags);
	return item.pFont && xuiInternalXgeTextMeasure(&item, size) == XUI_OK;
}

static bool __xuiToggleMeasureInner(xui_widget w, const xui_toggle_data_t* data, uint32_t flags, xui_vec2_t* size)
{
	xui_vec2_t other;
	bool first = __xuiToggleMeasureText(w, data, flags, data->sUncheckedText, size);
	bool second = __xuiToggleMeasureText(w, data, flags, data->sCheckedText, &other);
	if ( other.fX > size->fX ) size->fX = other.fX;
	if ( other.fY > size->fY ) size->fY = other.fY;
	return first && second;
}

static float __xuiToggleWidth(const xui_toggle_metrics_t* m, float thumb, float label)
{
	if ( !m->inner ) return m->width;
	float width = m->width < 54 ? 54 : m->width;
	float need = thumb + label + m->padding * 2 + m->innerGap;
	return width < need ? need : width;
}

static float __xuiToggleThumbSize(const xui_toggle_metrics_t* m)
{
	float limit = m->height - 4;
	if ( limit < 1 || m->thumb < 1 ) return 1;
	return m->thumb < limit ? m->thumb : limit;
}

static int __xuiToggleContentMeasure(xui_widget w, xui_vec2_t constraint, xui_vec2_t* size, void* user)
{
	(void)user;
	xui_toggle_data_t* data = __xuiToggleGetData(w);
	if ( !data || !size ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_toggle_metrics_t m = __xuiToggleMetrics(w, data);
	float thumb = __xuiToggleThumbSize(&m);
	bool text = data->sText && *data->sText;
	bool capX = constraint.fX >= 0 && constraint.fX < XUI_LAYOUT_UNBOUNDED;
	bool capY = constraint.fY >= 0 && constraint.fY < XUI_LAYOUT_UNBOUNDED;
	size->fX = __xuiToggleWidth(&m, thumb, 0) + (text ? m.gap : 0);
	size->fY = m.height < 24 ? 24 : m.height;
	if ( capX && capY && constraint.fX <= size->fX && constraint.fY <= size->fY ) {
		*size = constraint;
		return XUI_OK;
	}
	xui_vec2_t label = {0}, inner = {0};
	if ( text ) __xuiToggleMeasureText(w, data, m.flags, data->sText, &label);
	if ( m.inner ) {
		__xuiToggleMeasureInner(w, data, m.flags, &inner);
		size->fX = __xuiToggleWidth(&m, thumb, inner.fX) + (text ? m.gap : 0);
		if ( inner.fY > size->fY ) size->fY = inner.fY;
	}
	size->fX += label.fX;
	if ( label.fY > size->fY ) size->fY = label.fY;
	if ( capX && size->fX > constraint.fX ) size->fX = constraint.fX;
	if ( capY && size->fY > constraint.fY ) size->fY = constraint.fY;
	return XUI_OK;
}

/* Both values share a track. Keep the two thumb/label positions so painting a
 * dormant cache slot never changes the rectangles seen by event handlers. */
static XUI_NOINLINE void __xuiToggleLayout(xui_widget w, xui_toggle_data_t* data)
{
	xui_toggle_metrics_t m = __xuiToggleMetrics(w, data);
	xui_rect_t box = xuiWidgetGetContentRect(w);
	uint32_t generation = w->iContentMeasureGeneration;
	if ( m.height > box.fH ) m.height = box.fH;
	float thumb = __xuiToggleThumbSize(&m);
	float width = __xuiToggleWidth(&m, thumb, 0);
	if ( m.inner && width < box.fW ) {
		xui_vec2_t inner;
		if ( !__xuiToggleMeasureInner(w, data, m.flags, &inner) ) generation = 0;
		width = __xuiToggleWidth(&m, thumb, inner.fX);
	}
	if ( width > box.fW ) width = box.fW;
	if ( thumb > m.height ) thumb = m.height;
	if ( thumb > width ) thumb = width;
	float inset = (m.height - thumb) * 0.5f;
	if ( inset < 1 ) inset = 1;
	if ( inset > (width - thumb) * 0.5f ) inset = (width - thumb) * 0.5f;
	bool rtl = (m.flags & XUI_TEXT_RTL) != 0;
	float x = rtl ? box.fX + box.fW - width : box.fX;
	float y = box.fY + (box.fH - m.height) * 0.5f;
	float gap = m.gap < box.fW - width ? m.gap : box.fW - width;
	xui_toggle_geometry_t* g = &data->tGeometry;
	g->track = xuiInternalRectFromFloatNearest(x, y, width, m.height);
	g->text = xuiInternalRectFromFloatNearest(rtl ? box.fX : x + width + gap, box.fY, box.fW - width - gap, box.fH);
	/* Snap only final edges, including the fractional thumb inset in RTL. */
	for ( int on = 0; on < 2; ++on ) {
		bool trailing = on != rtl;
		float tx = trailing ? x + width - inset - thumb : x + inset;
		g->thumb[on] = xuiInternalRectFromFloatNearest(tx, y + (m.height - thumb) * 0.5f, thumb, thumb);
		g->inner[on] = (xui_rect_t){0};
		if ( !m.inner ) continue;
		float left = trailing ? x : tx + thumb;
		float right = trailing ? tx : x + width;
		float space = right > left ? right - left : 0;
		float pad = m.padding < space ? m.padding : space;
		float innerGap = m.innerGap < space - pad ? m.innerGap : space - pad;
		left += trailing ? pad : innerGap;
		right -= trailing ? innerGap : pad;
		g->inner[on] = xuiInternalRectFromFloatNearest(left, y, right - left, m.height);
	}
	g->width = w->tRect.fW;
	g->height = w->tRect.fH;
	g->flags = m.flags;
	g->styleVersion = w->iStyleVersion;
	g->generation = generation;
}

static inline const xui_toggle_geometry_t* __xuiToggleGeometry(xui_widget w, xui_toggle_data_t* data)
{
	xui_toggle_geometry_t* g = &data->tGeometry;
	/* Resizing and paint-only style updates can bypass content measurement. */
	if ( !g->generation || g->generation != w->iContentMeasureGeneration ||
	     g->styleVersion != w->iStyleVersion || g->width != w->tRect.fW || g->height != w->tRect.fH )
		__xuiToggleLayout(w, data);
	return g;
}

static int __xuiToggleDrawLabel(xui_widget w, xui_draw_context draw, const xui_toggle_data_t* data,
	xui_rect_t rect, uint32_t flags, uint32_t state, bool inner)
{
	bool on = (state & XUI_TOGGLE_STATE_CHECKED) != 0;
	const char* text = inner ? (on ? data->sCheckedText : data->sUncheckedText) : data->sText;
	if ( !text || !*text || rect.fW <= 0 || rect.fH <= 0 ) return XUI_OK;
	bool disabled = (state & XUI_WIDGET_STATE_DISABLED) != 0;
	uint32_t color = inner && !disabled ?
		xuiInternalIndicatorColor(w, on ? "toggle.inner_text.checked_color" : "toggle.inner_text.unchecked_color",
			on ? data->iCheckedTextColor : data->iUncheckedTextColor) :
		xuiInternalIndicatorTextColor(w, disabled, disabled ? data->iDisabledTextColor : data->iTextColor);
	if ( !(color & 0xffu) ) return XUI_OK;
	xui_text_item_t item = xuiInternalIndicatorText(w, data->pFont, text, flags);
	if ( !item.pFont ) return XUI_OK;
	if ( inner ) flags = XUI_TEXT_ALIGN_CENTER | XUI_TEXT_CLIP | (flags & XUI_TEXT_RTL);
	return xuiInternalDrawText(draw, &item, rect, color, flags | XUI_TEXT_ALIGN_MIDDLE);
}

static int __xuiToggleDrawTrack(xui_widget w, xui_draw_context draw, const xui_toggle_data_t* data,
	const xui_toggle_geometry_t* g, uint32_t state, float radius)
{
	bool on = (state & XUI_TOGGLE_STATE_CHECKED) != 0;
	bool active = (state & XUI_WIDGET_STATE_ACTIVE) != 0;
	bool hover = (state & XUI_WIDGET_STATE_HOVER) != 0;
	uint32_t fill, border, knob, edge;
	if ( state & XUI_WIDGET_STATE_DISABLED ) {
		fill = xuiInternalIndicatorColor(w, "toggle.track.disabled_color", XUI_COLOR_RGBA(232, 237, 244, 255));
		border = xuiInternalIndicatorColor(w, "toggle.track.disabled_border_color", XUI_COLOR_RGBA(214, 221, 230, 255));
		knob = xuiInternalIndicatorColor(w, "toggle.thumb.disabled_color", XUI_COLOR_RGBA(247, 249, 252, 255));
		edge = xuiInternalIndicatorColor(w, "toggle.thumb.disabled_border_color", XUI_COLOR_RGBA(205, 214, 225, 255));
	} else {
		if ( on ) {
			fill = border = xuiInternalIndicatorColor(w, active ? "choice.accent.active_color" :
				hover ? "choice.accent.hover_color" : "choice.accent.color",
				active ? data->iAccentActiveColor : hover ? data->iAccentHoverColor : data->iAccentColor);
		} else {
			fill = xuiInternalIndicatorColor(w, active ? "toggle.track.active_color" :
				hover ? "toggle.track.hover_color" : "toggle.track.color",
				active ? XUI_COLOR_RGBA(190, 207, 226, 255) : hover ? data->iTrackHoverColor : data->iTrackColor);
			border = xuiInternalIndicatorColor(w, "toggle.track.border_color", XUI_COLOR_RGBA(185, 199, 216, 255));
		}
		knob = xuiInternalIndicatorColor(w, "toggle.thumb.color", XUI_COLOR_WHITE);
		edge = xuiInternalIndicatorColor(w, "toggle.thumb.border_color", XUI_COLOR_RGBA(186, 199, 214, 255));
	}
	float trackRadius = xuiInternalBoxRadius(g->track, radius);
	int result = xuiInternalDrawBox(draw, g->track, trackRadius, fill, 1.0f, border);
	if ( result != XUI_OK ) return result;
	if ( g->inner[on].fW > 0 ) {
		result = __xuiToggleDrawLabel(w, draw, data, g->inner[on], g->flags, state, true);
		if ( result != XUI_OK ) return result;
	}
	/* Keep the thumb concentric with the track, even when the label widens it. */
	if ( radius > 0 ) {
		float inset = (g->track.fH - g->thumb[on].fH) * 0.5f;
		radius = trackRadius > inset ? trackRadius - inset : 0;
	}
	return xuiInternalDrawBox(draw, g->thumb[on], radius, knob, 1.0f, edge);
}

static int __xuiToggleCacheRender(xui_widget w, xui_draw_context draw, uint32_t stateId, void* user)
{
	(void)user;
	xui_toggle_data_t* data = __xuiToggleGetData(w);
	if ( !data || !draw ) return XUI_ERROR_INVALID_ARGUMENT;
	const xui_toggle_geometry_t* g = __xuiToggleGeometry(w, data);
	if ( g->track.fW <= 0 || g->track.fH <= 0 ) return XUI_OK;
	uint32_t state = __xuiToggleStateId(stateId);
	bool on = (state & XUI_TOGGLE_STATE_CHECKED) != 0;
	xui_surface surface = on ? data->pCheckedSurface : data->pUncheckedSurface;
	const char* asset = data->bUseBuiltinAtlas ? (on ? "toggle_checked" : "toggle_unchecked") : NULL;
	bool drawn = (surface || asset) && xuiInternalIndicatorSurface(w, draw, surface,
		on ? data->tCheckedSrc : data->tUncheckedSrc, asset, g->track);
	float radius = 0;
	if ( !drawn ) {
		radius = xuiInternalStyleRadius(w, "toggle.track.radius", data->fTrackRadius);
		int result = __xuiToggleDrawTrack(w, draw, data, g, state, radius);
		if ( result != XUI_OK ) return result;
	}
	if ( state & XUI_WIDGET_STATE_FOCUS ) {
		uint32_t color = xuiInternalIndicatorColor(w, "choice.focus.color", data->iFocusColor);
		float width = xuiInternalStyleMetricOr(w, "choice.focus.width", 2.0f);
		if ( width > 0 && (color & 0xffu) ) {
			radius = xuiInternalBoxRadius(g->track, radius);
			int result = xuiInternalDrawBox(draw, xuiInternalInsetRect(g->track, -2.0f),
				radius > 0 ? radius + 2.0f : 0, 0, width, color);
			if ( result != XUI_OK ) return result;
		}
	}
	return __xuiToggleDrawLabel(w, draw, data, g->text, g->flags, state, false);
}

static void __xuiToggleNotify(xui_widget pWidget, xui_toggle_data_t* pData)
{
	xui_toggle_change_proc onChange;
	void* pUser;
	int bChecked;

	pData->iChangeCount++;
	onChange = pData->onChange;
	pUser = pData->pChangeUser;
	bChecked = pData->bChecked;
	if ( onChange != NULL ) __xuiToggleInvokeOwnedChange(pWidget,pData,onChange,pUser,bChecked);
}

static int __xuiToggleSetCheckedInternal(xui_widget pWidget, xui_toggle_data_t* pData, int bChecked, int bNotify)
{
	int bOldChecked;
	int iRet;

	bChecked = (bChecked != 0);
	if ( pData->bChecked == bChecked ) {
		return XUI_OK;
	}
	bOldChecked = pData->bChecked;
	pData->bChecked = bChecked;
	iRet = __xuiToggleSyncState(pWidget, pData);
	if ( iRet != XUI_OK ) {
		pData->bChecked = bOldChecked;
		(void)__xuiToggleSyncState(pWidget, pData);
		return iRet;
	}
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
	if ( bNotify ) {
		__xuiToggleNotify(pWidget, pData);
		if ( !__xuiToggleDataAlive(pWidget, pData) ) return XUI_OK;
	}
	return XUI_OK;
}

static void __xuiToggleDefaultAction(xui_widget pWidget, void* pUser)
{
	xui_toggle_data_t* pData;

	(void)pUser;
	pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL || !xuiWidgetGetEffectiveEnabled(pWidget) ||
	     !xuiWidgetGetEffectiveVisible(pWidget) ) {
		return;
	}
	(void)__xuiToggleSetCheckedInternal(pWidget, pData, !pData->bChecked, 1);
}

static int __xuiToggleEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	(void)pUser;
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	if ( !pData || !pEvent ) return XUI_ERROR_INVALID_ARGUMENT;

	bool bSync, bActivate;
	int iResult = xuiInternalChoicePressEvent(pWidget, pEvent, &pData->tPress,
		XUI_CHOICE_TOGGLE, &bSync, &bActivate);
	if ( bSync ) {
		if ( pEvent->iType == XUI_EVENT_POINTER_UP && !__xuiToggleDataAlive(pWidget, pData) ) return iResult;
		int iRet = __xuiToggleSyncState(pWidget, pData);
		if ( iRet != XUI_OK ) {
			if ( pEvent->iType == XUI_EVENT_POINTER_DOWN )
				(void)xuiInternalPointerPressCancel(xuiWidgetGetContext(pWidget), pWidget, &pData->tPress.tPointer);
			return iRet;
		}
	}
	if ( bActivate ) {
		int iRet = __xuiToggleSetCheckedInternal(pWidget, pData, !pData->bChecked, 1);
		if ( iRet != XUI_OK ) return iRet;
	}
	return iResult;
}

static void __xuiToggleDefaultLayout(xui_layout_t* pLayout)
{
	memset(pLayout, 0, sizeof(*pLayout));
	pLayout->iLayoutType = XUI_LAYOUT_MANUAL;
	pLayout->iWidthMode = XUI_SIZE_CONTENT;
	pLayout->iHeightMode = XUI_SIZE_CONTENT;
	pLayout->iFlowMode = XUI_FLOW_BLOCK;
	pLayout->iDock = XUI_DOCK_FILL;
	pLayout->iOverflow = XUI_OVERFLOW_VISIBLE;
	pLayout->iAlignX = XUI_ALIGN_START;
	pLayout->iAlignY = XUI_ALIGN_START;
	pLayout->iTableRowSpan = 1;
	pLayout->iTableColumnSpan = 1;
	pLayout->iGridColumnCount = 1;
	pLayout->fMaxWidth = XUI_LAYOUT_UNBOUNDED;
	pLayout->fMaxHeight = XUI_LAYOUT_UNBOUNDED;
	pLayout->fShrink = 1.0f;
	pLayout->tPadding = (xui_thickness_t){4.0f, 3.0f, 4.0f, 3.0f};
}

static void __xuiToggleDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE | XUI_CACHE_UPDATE_ALL_STATES;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static int __xuiToggleInitCacheStates(xui_widget pWidget)
{
	static const uint32_t arrState[] = {
		0,
		XUI_WIDGET_STATE_HOVER,
		XUI_WIDGET_STATE_ACTIVE,
		XUI_WIDGET_STATE_FOCUS,
		XUI_WIDGET_STATE_DISABLED,
		XUI_TOGGLE_STATE_CHECKED,
		XUI_TOGGLE_STATE_CHECKED | XUI_WIDGET_STATE_HOVER,
		XUI_TOGGLE_STATE_CHECKED | XUI_WIDGET_STATE_ACTIVE,
		XUI_TOGGLE_STATE_CHECKED | XUI_WIDGET_STATE_FOCUS,
		XUI_TOGGLE_STATE_CHECKED | XUI_WIDGET_STATE_DISABLED
	};
	return xuiInternalWidgetInitCacheStates(pWidget, arrState, (int)(sizeof(arrState) / sizeof(arrState[0])));
}

static int __xuiToggleInitEvents(xui_widget pWidget)
{
	int iRet;

	iRet = xuiWidgetSetDefaultAction(pWidget, __xuiToggleDefaultAction, NULL);
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetInitPressEvents(pWidget, __xuiToggleEvent, XUI_EVENT_KEY_UP);
	return iRet;
}

static int __xuiToggleInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_toggle_data_t* pData;
	const xui_toggle_desc_t* pDesc;
	xui_thickness_t tPadding;
	int iRet;

	(void)pUser;
	pData = (xui_toggle_data_t*)pTypeData;
	pDesc = (const xui_toggle_desc_t*)pCreateData;
	if ( (pWidget == NULL) || (pData == NULL) || !__xuiToggleDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData->pFont = (pDesc != NULL) ? pDesc->pFont : NULL;
	pData->iTextColor = (pDesc != NULL && pDesc->iTextColor != 0) ? pDesc->iTextColor : XUI_COLOR_RGBA(31, 41, 55, 255);
	pData->iDisabledTextColor = (pDesc != NULL && pDesc->iDisabledTextColor != 0) ? pDesc->iDisabledTextColor : XUI_COLOR_RGBA(156, 163, 175, 255);
	pData->iUncheckedTextColor = (pDesc != NULL && pDesc->iUncheckedTextColor != 0) ? pDesc->iUncheckedTextColor : XUI_COLOR_RGBA(112, 126, 140, 255);
	pData->iCheckedTextColor = (pDesc != NULL && pDesc->iCheckedTextColor != 0) ? pDesc->iCheckedTextColor : XUI_COLOR_WHITE;
	pData->iTextFlags = ((pDesc != NULL && pDesc->iTextFlags != 0) ? pDesc->iTextFlags : (XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE)) | XUI_TEXT_CLIP;
	pData->iAccentColor = XUI_COLOR_RGBA(47, 128, 237, 255);
	pData->iAccentHoverColor = XUI_COLOR_RGBA(64, 146, 255, 255);
	pData->iAccentActiveColor = XUI_COLOR_RGBA(31, 111, 214, 255);
	pData->iTrackColor = XUI_COLOR_RGBA(215, 225, 237, 255);
	pData->iTrackHoverColor = XUI_COLOR_RGBA(204, 218, 233, 255);
	pData->iFocusColor = XUI_COLOR_RGBA(47, 128, 237, 160);
	pData->fTrackRadius = XUI_RADIUS_CAPSULE;
	pData->fTrackWidth = (pDesc != NULL && pDesc->fTrackWidth > 0.0f) ? pDesc->fTrackWidth : 38.0f;
	pData->fTrackHeight = (pDesc != NULL && pDesc->fTrackHeight > 0.0f) ? pDesc->fTrackHeight : 22.0f;
	pData->fThumbSize = (pDesc != NULL && pDesc->fThumbSize > 0.0f) ? pDesc->fThumbSize : 14.0f;
	pData->fGap = (pDesc != NULL && pDesc->fGap > 0.0f) ? pDesc->fGap : 8.0f;
	pData->fInnerTextPadding = (pDesc != NULL && pDesc->fInnerTextPadding > 0.0f) ? pDesc->fInnerTextPadding : 6.0f;
	pData->fInnerTextGap = (pDesc != NULL && pDesc->fInnerTextGap > 0.0f) ? pDesc->fInnerTextGap : 2.0f;
	pData->bChecked = (pDesc != NULL) ? (pDesc->bChecked != 0) : 0;
	pData->bUseBuiltinAtlas = (pDesc != NULL) ? (pDesc->bUseBuiltinAtlas != 0) : 0;
	iRet = __xuiToggleTextSet(pData, (pDesc != NULL) ? pDesc->sText : "");
	if ( iRet != XUI_OK ) goto failed;
	iRet = __xuiToggleInnerTextSet(NULL, pData,
		(pDesc != NULL) ? pDesc->sUncheckedText : "",
		(pDesc != NULL) ? pDesc->sCheckedText : "");
	if ( iRet != XUI_OK ) goto failed;
	tPadding = (xui_thickness_t){4.0f, 3.0f, 4.0f, 3.0f};
	iRet = xuiWidgetSetPadding(pWidget, tPadding);
	if ( iRet != XUI_OK ) goto failed;
	iRet = xuiWidgetSetFocusable(pWidget, 1);
	if ( iRet != XUI_OK ) goto failed;
	iRet = xuiWidgetSetTabStop(pWidget, 1);
	if ( iRet != XUI_OK ) goto failed;
	iRet = __xuiToggleInitCacheStates(pWidget);
	if ( iRet != XUI_OK ) goto failed;
	iRet = __xuiToggleInitEvents(pWidget);
	if ( iRet != XUI_OK ) goto failed;
	iRet = __xuiToggleSyncState(pWidget, pData);
	if ( iRet == XUI_OK ) return XUI_OK;

failed:
	/* Only successful stages enter the generic destroy chain. Release all
	 * partial text buffers here; base cache/events and Font admission stay
	 * with the existing Widget construction transaction. */
	xrtFree(pData->sText);
	xrtFree(pData->sUncheckedText);
	xrtFree(pData->sCheckedText);
	pData->sText = pData->sUncheckedText = pData->sCheckedText = NULL;
	pData->iTextCapacity = pData->iUncheckedTextCapacity = pData->iCheckedTextCapacity = 0;
	return iRet;
}

static void __xuiToggleDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_toggle_data_t* pData;

	(void)pUser;
	pData = (xui_toggle_data_t*)pTypeData;
	if ( pData == NULL ) return;
	(void)xuiInternalPointerPressCancel(xuiWidgetGetContext(pWidget), pWidget,
		&pData->tPress.tPointer);
	if ( pData->sText != NULL ) {
		xrtFree(pData->sText);
	}
	if ( pData->sUncheckedText != NULL ) {
		xrtFree(pData->sUncheckedText);
	}
	if ( pData->sCheckedText != NULL ) {
		xrtFree(pData->sCheckedText);
	}
	memset(pData, 0, sizeof(*pData));
}

static void __xuiToggleRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
	static const xui_control_style_t properties[] = {
		{"toggle.track.radius", XUI_STYLE_VALUE_FLOAT, XUI_STYLE_DIRTY_PAINT, 0},
		{"choice.text.color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, XUI_STYLE_PROPERTY_INHERITED},
		{"choice.text.disabled_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, XUI_STYLE_PROPERTY_INHERITED},
		{"choice.indicator.gap", XUI_STYLE_VALUE_FLOAT, XUI_STYLE_DIRTY_LAYOUT, 0},
		{"toggle.inner_text.unchecked_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, 0},
		{"toggle.inner_text.checked_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, 0},
		{"toggle.inner_text.padding", XUI_STYLE_VALUE_FLOAT, XUI_STYLE_DIRTY_LAYOUT, 0},
		{"toggle.inner_text.gap", XUI_STYLE_VALUE_FLOAT, XUI_STYLE_DIRTY_LAYOUT, 0},
		{"choice.accent.color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, XUI_STYLE_PROPERTY_INHERITED},
		{"choice.accent.hover_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, XUI_STYLE_PROPERTY_INHERITED},
		{"choice.accent.active_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, XUI_STYLE_PROPERTY_INHERITED},
		{"choice.focus.color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, XUI_STYLE_PROPERTY_INHERITED},
		{"choice.focus.width", XUI_STYLE_VALUE_FLOAT, XUI_STYLE_DIRTY_PAINT, 0},
		{"toggle.track.width", XUI_STYLE_VALUE_FLOAT, XUI_STYLE_DIRTY_LAYOUT, 0},
		{"toggle.track.height", XUI_STYLE_VALUE_FLOAT, XUI_STYLE_DIRTY_LAYOUT, 0},
		{"toggle.thumb.size", XUI_STYLE_VALUE_FLOAT, XUI_STYLE_DIRTY_LAYOUT, 0},
		{"toggle.track.color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, 0},
		{"toggle.track.hover_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, 0},
		{"toggle.track.active_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, 0},
		{"toggle.track.border_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, 0},
		{"toggle.thumb.color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, 0},
		{"toggle.thumb.border_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, 0},
		{"toggle.track.disabled_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, 0},
		{"toggle.track.disabled_border_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, 0},
		{"toggle.thumb.disabled_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, 0},
		{"toggle.thumb.disabled_border_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, 0},
		{"text.color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, XUI_STYLE_PROPERTY_INHERITED},
		{"text.disabled_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, XUI_STYLE_PROPERTY_INHERITED},
		{"text.flags", XUI_STYLE_VALUE_INT, XUI_STYLE_DIRTY_LAYOUT, XUI_STYLE_PROPERTY_INHERITED},
		{"font.name", XUI_STYLE_VALUE_STRING, XUI_STYLE_DIRTY_LAYOUT, XUI_STYLE_PROPERTY_INHERITED},
	};
	xuiInternalRegisterControlStyles(pContext, pType, properties, sizeof(properties) / sizeof(properties[0]));
}

static int __xuiTogglePreparePaint(xui_widget pWidget)
{
	xui_toggle_data_t* pData;
	int bChanged;

	pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bChanged = xuiInternalSurfaceDependencySync(pData->pUncheckedSurface,
		pData->arrSurfaceDependencies, 0);
	bChanged |= xuiInternalSurfaceDependencySync(pData->pCheckedSurface,
		pData->arrSurfaceDependencies, 1);
	return bChanged ? xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER) : XUI_OK;
}

static int __xuiToggleAccessibleNode(xui_widget pWidget, xui_accessible_node_t* pNode)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	if ( (pData == NULL) || (pNode == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pNode->iRole = XUI_ACCESSIBLE_ROLE_SWITCH;
	pNode->sName = xuiWidgetGetAccessibleName(pWidget) != NULL ?
		xuiWidgetGetAccessibleName(pWidget) : pData->sText;
	pNode->sDescription = xuiWidgetGetAccessibleDescription(pWidget);
	pNode->sValue = pData->bChecked ? "true" : "false";
	if ( pData->bChecked ) pNode->iState |= XUI_ACCESSIBLE_STATE_CHECKED;
	pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE) |
		XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_TOGGLE);
	return XUI_OK;
}

static const xui_internal_accessibility_adapter_t g_xuiToggleAccessible = {.getNode = __xuiToggleAccessibleNode, .performAction = NULL};

XUI_API xui_widget_type xuiToggleGetType(xui_context pContext)
{
	xui_widget_type_desc_t tDesc;
	xui_widget_type pType;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return NULL;
	}
	pType = xuiWidgetFindType(pContext, "toggle");
	if ( pType != NULL ) {
		__xuiToggleRegisterStyleProperties(pContext, pType);
		pType->onPreparePaint = __xuiTogglePreparePaint;
		pType->pAccessibleAdapter = &g_xuiToggleAccessible;
	return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "toggle";
	tDesc.pParent = xuiWidgetGetBaseType();
	/* External image generations can change while this subtree is clean. */
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY |
		XUI_WIDGET_TYPE_PREPARE_FRAME_DEPENDENT;
	tDesc.iTypeDataSize = sizeof(xui_toggle_data_t);
	tDesc.onInit = __xuiToggleInit;
	tDesc.onDestroy = __xuiToggleDestroy;
	tDesc.onContentMeasure = __xuiToggleContentMeasure;
	tDesc.onCacheRender = __xuiToggleCacheRender;
	__xuiToggleDefaultLayout(&tDesc.tLayout);
	__xuiToggleDefaultCachePolicy(&tDesc.tCachePolicy);
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) {
		return NULL;
	}
	__xuiToggleRegisterStyleProperties(pContext, pType);
	pType->onPreparePaint = __xuiTogglePreparePaint;
	pType->bCachedInputStates = true;
	pType->pAccessibleAdapter = &g_xuiToggleAccessible;
	    static const size_t fontOffsets[]={offsetof(xui_toggle_data_t,pFont)};
    pType->pFontOffsets=fontOffsets;pType->iFontSlotCount=sizeof(fontOffsets)/sizeof(fontOffsets[0]);
	pType->iDefaultFontSlot = 1;

	    static const size_t surfaceOffsets[]={offsetof(xui_toggle_data_t,pUncheckedSurface),offsetof(xui_toggle_data_t,pCheckedSurface)};
    pType->pSurfaceOffsets=surfaceOffsets;pType->iSurfaceSlotCount=sizeof(surfaceOffsets)/sizeof(surfaceOffsets[0]);
    return pType;
}

XUI_API int xuiToggleCreate(xui_context pContext, xui_widget* ppWidget, const xui_toggle_desc_t* pDesc)
{
	xui_widget_type pType;

	if ( ppWidget == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppWidget = NULL;
	if ( !xuiInternalContextIsValid(pContext) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !__xuiToggleDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	pType = xuiToggleGetType(pContext);
	if ( pType == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	return xuiWidgetCreateTyped(pContext, pType, ppWidget, pDesc);
}

XUI_API int xuiToggleSetChangeOwned(xui_widget pWidget,xui_toggle_change_proc onChange,void* pUser,const xui_callback_owner_t* pOwner)
{
    xui_toggle_data_t* pData=__xuiToggleGetData(pWidget);
    if(!pData)return XUI_ERROR_INVALID_ARGUMENT;
    xui_callback_update_t update={0};
    int result=xuiInternalCallbackUpdateBegin(pWidget,&pData->onChange,onChange!=NULL,pUser,pOwner,&update);
    if(result!=XUI_OK)return result;
    pData->onChange=onChange;pData->pChangeUser=pUser;
    xuiInternalCallbackUpdatePublish(&update);
    return xuiInternalCallbackUpdateEnd(&update,XUI_OK);
}

XUI_API int xuiToggleSetChange(xui_widget pWidget, xui_toggle_change_proc onChange, void* pUser)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
    if(xuiInternalCallbackSlotOwned(pWidget,&pData->onChange))return xuiToggleSetChangeOwned(pWidget,onChange,pUser,NULL);
	pData->onChange = onChange;
	pData->pChangeUser = pUser;
	return XUI_OK;
}

XUI_API int xuiToggleSetText(xui_widget pWidget, const char* sText)
{
	xui_toggle_data_t* pData;
	int iRequired;
	int iRet;

	pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( sText == NULL ) sText = "";
	if ( pData->sText != NULL && strcmp(pData->sText, sText) == 0 ) return XUI_OK;
	iRet = __xuiToggleTextRequired(sText, &iRequired);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalTextBufferReserve(&pData->sText,
		&pData->iTextCapacity, iRequired);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	memmove(pData->sText, sText, (size_t)iRequired);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	return XUI_OK;
}

XUI_API const char* xuiToggleGetText(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL && pData->sText != NULL) ? pData->sText : "";
}

XUI_API int xuiToggleSetInnerText(xui_widget pWidget, const char* sUncheckedText, const char* sCheckedText)
{
	xui_toggle_data_t* pData;

	pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( sUncheckedText == NULL ) sUncheckedText = "";
	if ( sCheckedText == NULL ) sCheckedText = "";
	if ( pData->sUncheckedText != NULL && pData->sCheckedText != NULL &&
	     strcmp(pData->sUncheckedText, sUncheckedText) == 0 &&
	     strcmp(pData->sCheckedText, sCheckedText) == 0 ) return XUI_OK;
	return __xuiToggleInnerTextSet(pWidget, pData, sUncheckedText, sCheckedText);
}

XUI_API const char* xuiToggleGetUncheckedText(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL && pData->sUncheckedText != NULL) ? pData->sUncheckedText : "";
}

XUI_API const char* xuiToggleGetCheckedText(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL && pData->sCheckedText != NULL) ? pData->sCheckedText : "";
}

XUI_API int xuiToggleSetInnerTextColor(xui_widget pWidget, uint32_t iUncheckedColor, uint32_t iCheckedColor)
{
	xui_toggle_data_t* pData;
	int iRet;

	pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iUncheckedTextColor == iUncheckedColor &&
	     pData->iCheckedTextColor == iCheckedColor ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->iUncheckedTextColor = iUncheckedColor;
	pData->iCheckedTextColor = iCheckedColor;
	return XUI_OK;
}

XUI_API int xuiToggleGetInnerTextColor(xui_widget pWidget, uint32_t* pUncheckedColor, uint32_t* pCheckedColor)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pUncheckedColor != NULL ) *pUncheckedColor = pData->iUncheckedTextColor;
	if ( pCheckedColor != NULL ) *pCheckedColor = pData->iCheckedTextColor;
	return XUI_OK;
}

XUI_API int xuiToggleSetInnerTextMetrics(xui_widget pWidget, float fPadding, float fGap)
{
	xui_toggle_data_t* pData;
	int iRet;

	pData = __xuiToggleGetData(pWidget);
	if ( (pData == NULL) || !__xuiToggleNonNegativeFloatValid(fPadding) ||
	     !__xuiToggleNonNegativeFloatValid(fGap) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->fInnerTextPadding == fPadding && pData->fInnerTextGap == fGap ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->fInnerTextPadding = fPadding;
	pData->fInnerTextGap = fGap;
	return XUI_OK;
}

XUI_API int xuiToggleGetInnerTextMetrics(xui_widget pWidget, float* pPadding, float* pGap)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pPadding != NULL ) *pPadding = pData->fInnerTextPadding;
	if ( pGap != NULL ) *pGap = pData->fInnerTextGap;
	return XUI_OK;
}

XUI_API int xuiToggleSetFont(xui_widget pWidget, xui_font pFont)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->pFont == pFont ) return XUI_OK;
    xui_font_slot_update_t fontUpdate={0};
    int fontStatus=xuiInternalFontSlotPrepare(pWidget->pContext,&pData->pFont,pFont,pWidget->bTypeInitialized!=0,false,&fontUpdate);
    if(fontStatus!=XUI_OK)return fontStatus;
    fontUpdate.widget=pWidget;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return xuiInternalFontSlotEnd(&fontUpdate,true,iRet);
	fontStatus=xuiInternalFontSlotPublish(&fontUpdate);
    if(fontStatus!=XUI_OK)return xuiInternalFontSlotEnd(&fontUpdate,true,fontStatus);
	return xuiInternalFontSlotEnd(&fontUpdate,true,XUI_OK);
}

XUI_API xui_font xuiToggleGetFont(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) return NULL;
	return pData->pFont != NULL ? pData->pFont : xuiGetDefaultFont(xuiWidgetGetContext(pWidget));
}

XUI_API int xuiToggleSetTextFlags(xui_widget pWidget, uint32_t iTextFlags)
{
	xui_toggle_data_t* pData;
	uint32_t iDirtyFlags;
	int iRet;

	pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iTextFlags |= XUI_TEXT_CLIP;
	if ( pData->iTextFlags == iTextFlags ) return XUI_OK;
	iDirtyFlags = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	if ( ((pData->iTextFlags ^ iTextFlags) & XUI_TEXT_RTL) != 0 ) {
		iDirtyFlags |= XUI_WIDGET_DIRTY_LAYOUT;
	}
	iRet = xuiWidgetInvalidate(pWidget, iDirtyFlags);
	if ( iRet != XUI_OK ) return iRet;
	pData->iTextFlags = iTextFlags;
	pData->tGeometry.generation = 0;
	return XUI_OK;
}

XUI_API uint32_t xuiToggleGetTextFlags(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL) ? pData->iTextFlags : 0;
}

XUI_API int xuiToggleSetChecked(xui_widget pWidget, int bChecked)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiToggleSetCheckedInternal(pWidget, pData, bChecked, 0);
}

XUI_API int xuiToggleGetChecked(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL) ? pData->bChecked : 0;
}

XUI_API int xuiToggleSetTextColor(xui_widget pWidget, uint32_t iColor)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iTextColor == iColor ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->iTextColor = iColor;
	return XUI_OK;
}

XUI_API uint32_t xuiToggleGetTextColor(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL) ? pData->iTextColor : 0;
}

XUI_API int xuiToggleSetDisabledTextColor(xui_widget pWidget, uint32_t iColor)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iDisabledTextColor == iColor ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->iDisabledTextColor = iColor;
	return XUI_OK;
}

XUI_API uint32_t xuiToggleGetDisabledTextColor(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL) ? pData->iDisabledTextColor : 0;
}

XUI_API int xuiToggleSetTrackRadius(xui_widget pWidget, float fRadius)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return xuiInternalSetRadius(pWidget, pData ? &pData->fTrackRadius : NULL, fRadius);
}

XUI_API float xuiToggleGetTrackRadius(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return pData ? pData->fTrackRadius : 0.0f;
}

XUI_API int xuiToggleSetTrackSize(xui_widget pWidget, float fWidth, float fHeight)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || !__xuiToggleNonNegativeFloatValid(fWidth) ||
	     !__xuiToggleNonNegativeFloatValid(fHeight) ||
	     (fWidth <= 0.0f) || (fHeight <= 0.0f) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->fTrackWidth == fWidth && pData->fTrackHeight == fHeight ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->fTrackWidth = fWidth;
	pData->fTrackHeight = fHeight;
	return XUI_OK;
}

XUI_API float xuiToggleGetTrackWidth(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL) ? pData->fTrackWidth : 0.0f;
}

XUI_API float xuiToggleGetTrackHeight(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL) ? pData->fTrackHeight : 0.0f;
}

XUI_API int xuiToggleSetThumbSize(xui_widget pWidget, float fSize)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || !__xuiToggleNonNegativeFloatValid(fSize) ||
	     (fSize <= 0.0f) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->fThumbSize == fSize ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->fThumbSize = fSize;
	return XUI_OK;
}

XUI_API float xuiToggleGetThumbSize(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL) ? pData->fThumbSize : 0.0f;
}

XUI_API int xuiToggleSetGap(xui_widget pWidget, float fGap)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || !__xuiToggleNonNegativeFloatValid(fGap) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->fGap == fGap ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->fGap = fGap;
	return XUI_OK;
}

XUI_API float xuiToggleGetGap(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL) ? pData->fGap : 0.0f;
}

XUI_API int xuiToggleSetColors(xui_widget pWidget, uint32_t iAccent, uint32_t iTrack, uint32_t iHoverTrack, uint32_t iFocus)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iAccentColor == iAccent && pData->iAccentHoverColor == iAccent &&
	     pData->iAccentActiveColor == iAccent && pData->iTrackColor == iTrack &&
	     pData->iTrackHoverColor == iHoverTrack && pData->iFocusColor == iFocus ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->iAccentColor = iAccent;
	pData->iAccentHoverColor = iAccent;
	pData->iAccentActiveColor = iAccent;
	pData->iTrackColor = iTrack;
	pData->iTrackHoverColor = iHoverTrack;
	pData->iFocusColor = iFocus;
	return XUI_OK;
}

XUI_API int xuiToggleGetColors(xui_widget pWidget, uint32_t* pAccent, uint32_t* pTrack, uint32_t* pHoverTrack, uint32_t* pFocus)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pAccent != NULL ) *pAccent = pData->iAccentColor;
	if ( pTrack != NULL ) *pTrack = pData->iTrackColor;
	if ( pHoverTrack != NULL ) *pHoverTrack = pData->iTrackHoverColor;
	if ( pFocus != NULL ) *pFocus = pData->iFocusColor;
	return XUI_OK;
}

XUI_API int xuiToggleSetIndicatorSurface(xui_widget pWidget, xui_surface pUncheckedSurface, xui_rect_t tUncheckedSrc, xui_surface pCheckedSurface, xui_rect_t tCheckedSrc)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	int iRet;
	if ( pData == NULL || !__xuiToggleSourceRectValid(tUncheckedSrc) ||
	     !__xuiToggleSourceRectValid(tCheckedSrc) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->pUncheckedSurface == pUncheckedSurface && pData->pCheckedSurface == pCheckedSurface &&
	     __xuiToggleRectEqual(pData->tUncheckedSrc, tUncheckedSrc) &&
	     __xuiToggleRectEqual(pData->tCheckedSrc, tCheckedSrc) ) return XUI_OK;
    xui_surface_slot_update_t surfaces[2];memset(surfaces,0,sizeof(surfaces));
    xui_surface* slots[]={&pData->pUncheckedSurface,&pData->pCheckedSurface};
    xui_surface values[]={pUncheckedSurface,pCheckedSurface};
    iRet=xuiInternalSurfaceSlotsPrepare(pWidget,2,slots,values,surfaces);
    if(iRet!=XUI_OK)return iRet;
	iRet = xuiWidgetInvalidate(pWidget, __xuiToggleIndicatorDirty(pData,
		pUncheckedSurface != NULL || pCheckedSurface != NULL || pData->bUseBuiltinAtlas));
	if ( iRet != XUI_OK ) return xuiInternalSurfaceSlotsEnd(surfaces,2,false,iRet);
    iRet=xuiInternalSurfaceSlotsPublish(surfaces,2);
    if(iRet!=XUI_OK)return xuiInternalSurfaceSlotsEnd(surfaces,2,false,iRet);

	pData->tUncheckedSrc = tUncheckedSrc;

	pData->tCheckedSrc = tCheckedSrc;
	return xuiInternalSurfaceSlotsEnd(surfaces,2,true,XUI_OK);
}

XUI_API int xuiToggleGetIndicatorSurface(xui_widget pWidget, xui_surface* ppUncheckedSurface, xui_rect_t* pUncheckedSrc, xui_surface* ppCheckedSurface, xui_rect_t* pCheckedSrc)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( ppUncheckedSurface != NULL ) *ppUncheckedSurface = pData->pUncheckedSurface;
	if ( pUncheckedSrc != NULL ) *pUncheckedSrc = pData->tUncheckedSrc;
	if ( ppCheckedSurface != NULL ) *ppCheckedSurface = pData->pCheckedSurface;
	if ( pCheckedSrc != NULL ) *pCheckedSrc = pData->tCheckedSrc;
	return XUI_OK;
}

XUI_API int xuiToggleUseBuiltinAtlas(xui_widget pWidget, int bEnable)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bEnable = (bEnable != 0);
	if ( pData->bUseBuiltinAtlas == bEnable ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, __xuiToggleIndicatorDirty(pData,
		pData->pUncheckedSurface != NULL || pData->pCheckedSurface != NULL || bEnable));
	if ( iRet != XUI_OK ) return iRet;
	pData->bUseBuiltinAtlas = bEnable;
	return XUI_OK;
}

XUI_API int xuiToggleGetUseBuiltinAtlas(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL) ? pData->bUseBuiltinAtlas : 0;
}

XUI_API xui_rect_t xuiToggleGetTrackRect(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return pData ? __xuiToggleGeometry(pWidget, pData)->track : (xui_rect_t){0};
}

XUI_API xui_rect_t xuiToggleGetThumbRect(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return pData ? __xuiToggleGeometry(pWidget, pData)->thumb[pData->bChecked] : (xui_rect_t){0};
}

XUI_API xui_rect_t xuiToggleGetTextRect(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return pData ? __xuiToggleGeometry(pWidget, pData)->text : (xui_rect_t){0};
}

XUI_API xui_rect_t xuiToggleGetInnerTextRect(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return pData ? __xuiToggleGeometry(pWidget, pData)->inner[pData->bChecked] : (xui_rect_t){0};
}

XUI_API uint32_t xuiToggleGetState(xui_widget pWidget)
{
	xui_toggle_data_t* pData = __xuiToggleGetData(pWidget);
	return (pData != NULL) ? __xuiToggleComputeState(pWidget, pData) : 0;
}

#endif
