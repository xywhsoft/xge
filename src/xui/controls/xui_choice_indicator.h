#ifndef XUI_CHOICE_INDICATOR_H
#define XUI_CHOICE_INDICATOR_H

#include "xui_internal.h"
#include "xui_text_internal.h"

/* Built-in instances have a private initializer. Derived types still use the name chain. */
static inline void* xuiInternalIndicatorData(xui_widget widget, xui_widget_type_init_proc init, const char* name)
{
	xui_widget_type type = xuiWidgetGetType(widget);
	if ( !type || type->iMagic != XUI_WIDGET_TYPE_MAGIC || !__xuiContextValid(widget->pContext) ) return NULL;
	return type->onInit == init ? widget->pTypeData : xuiInternalWidgetDataAs(widget, name);
}

/* Radio and CheckBox have the same label and square indicator bounds. */
typedef struct xui_choice_geometry_t {
	xui_rect_t tIndicator, tText;
	uint32_t iTextFlags, iGeneration;
} xui_choice_geometry_t;

typedef struct xui_choice_indicator_t {
	uint32_t iTextColor, iDisabledTextColor, iTextFlags;
	uint32_t iAccentColor, iAccentHoverColor, iAccentActiveColor;
	uint32_t iBorderColor, iBorderHoverColor, iFocusColor;
	float fIndicatorSize, fGap;
	xui_choice_geometry_t tGeometry;
} xui_choice_indicator_t;

typedef struct xui_choice_metrics_t {
	float size, gap;
	uint32_t flags;
} xui_choice_metrics_t;

typedef struct xui_choice_paint_t {
	uint32_t fill, border, mark;
} xui_choice_paint_t;

static inline void xuiInternalIndicatorInit(xui_choice_indicator_t* data, uint32_t text,
	uint32_t disabled, uint32_t flags, float size, float gap)
{
	data->iTextColor = text ? text : XUI_COLOR_RGBA(31, 41, 55, 255);
	data->iDisabledTextColor = disabled ? disabled : XUI_COLOR_RGBA(156, 163, 175, 255);
	data->iTextFlags = (flags ? flags : (XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE)) | XUI_TEXT_CLIP;
	data->iAccentColor = XUI_COLOR_RGBA(47, 128, 237, 255);
	data->iAccentHoverColor = XUI_COLOR_RGBA(64, 146, 255, 255);
	data->iAccentActiveColor = XUI_COLOR_RGBA(31, 111, 214, 255);
	data->iBorderColor = XUI_COLOR_RGBA(184, 196, 210, 255);
	data->iBorderHoverColor = XUI_COLOR_RGBA(127, 181, 243, 255);
	data->iFocusColor = XUI_COLOR_RGBA(47, 128, 237, 160);
	data->fIndicatorSize = size > 0.0f ? size : 18.0f;
	data->fGap = gap > 0.0f ? gap : 8.0f;
}

static inline xui_choice_metrics_t xuiInternalIndicatorMetrics(xui_widget w, const xui_choice_indicator_t* data)
{
	xui_choice_metrics_t m = {data->fIndicatorSize, data->fGap, data->iTextFlags};
	if ( w->iResolvedStyleCount ) {
		int flags;
		xuiInternalStyleMetric(w, "choice.indicator.size", &m.size);
		xuiInternalStyleMetric(w, "choice.indicator.gap", &m.gap);
		if ( xuiInternalStyleInt(w, "text.flags", &flags) ) m.flags = (uint32_t)flags | XUI_TEXT_CLIP;
	}
	return m;
}

static inline xui_text_item_t xuiInternalIndicatorText(xui_widget w, xui_font font, const char* text, uint32_t flags)
{
	if ( !font ) font = xuiGetDefaultFont(w->pContext);
	if ( w->iResolvedStyleCount ) font = xuiInternalStyleFont(w, font);
	return (xui_text_item_t){.iSize = sizeof(xui_text_item_t), .pFont = font, .sText = text, .iTextSize = -1,
		.iFlags = XUI_TEXT_SHAPE_DEFAULT | ((flags & XUI_TEXT_RTL) ? XUI_TEXT_SHAPE_RTL : 0)};
}

static inline int xuiInternalIndicatorMeasure(xui_widget w, const xui_choice_indicator_t* data,
	xui_font font, const char* text, xui_vec2_t limit, xui_vec2_t* out)
{
	xui_choice_metrics_t m = xuiInternalIndicatorMetrics(w, data);
	bool label = text && *text;
	bool capX = limit.fX >= 0 && limit.fX < XUI_LAYOUT_UNBOUNDED;
	bool capY = limit.fY >= 0 && limit.fY < XUI_LAYOUT_UNBOUNDED;
	out->fX = m.size + (label ? m.gap : 0);
	out->fY = m.size < 24 ? 24 : m.size;
	/* Both axes must be saturated before the label can be ignored. */
	if ( label && !(capX && capY && limit.fX <= out->fX && limit.fY <= out->fY) ) {
		xui_text_item_t item = xuiInternalIndicatorText(w, font, text, m.flags);
		xui_vec2_t extent = {0};
		if ( item.pFont ) (void)xuiInternalXgeTextMeasure(&item, &extent);
		out->fX = m.size + (m.gap + extent.fX);
		if ( extent.fY > out->fY ) out->fY = extent.fY;
	}
	if ( capX && out->fX > limit.fX ) out->fX = limit.fX;
	if ( capY && out->fY > limit.fY ) out->fY = limit.fY;
	return XUI_OK;
}

/* Geometry queries can precede painting. No font lookup or text measurement is needed. */
static XUI_NOINLINE void xuiInternalIndicatorLayout(xui_widget w, xui_choice_indicator_t* data)
{
	xui_choice_geometry_t* g = &data->tGeometry;
	xui_choice_metrics_t m = xuiInternalIndicatorMetrics(w, data);
	xui_rect_t box = xuiWidgetGetContentRect(w);
	float size = m.size < 1 ? 1 : m.size;
	if ( size > box.fH ) size = box.fH;
	if ( size > box.fW ) size = box.fW;
	float available = box.fW - size;
	float gap = m.gap < available ? m.gap : available;
	bool rtl = (m.flags & XUI_TEXT_RTL) != 0;
	g->tIndicator = xuiInternalRectFromFloatNearest(rtl ? box.fX + box.fW - size : box.fX,
		box.fY + (box.fH - size) * 0.5f, size, size);
	g->tText = xuiInternalRectFromFloatNearest(rtl ? box.fX : box.fX + size + gap,
		box.fY, available - gap, box.fH);
	g->iTextFlags = m.flags;
	g->iGeneration = w->iGeneration;
}

static inline const xui_choice_geometry_t* xuiInternalIndicatorGeometry(xui_widget w, xui_choice_indicator_t* data)
{
	if ( data->tGeometry.iGeneration != w->iGeneration ) xuiInternalIndicatorLayout(w, data);
	return &data->tGeometry;
}

static inline uint32_t xuiInternalIndicatorColor(xui_widget w, const char* key, uint32_t fallback)
{
	if ( w->iResolvedStyleCount ) xuiInternalStyleColor(w, key, &fallback);
	return fallback;
}

static inline xui_choice_paint_t xuiInternalIndicatorPaint(xui_widget w, const xui_choice_indicator_t* data,
	uint32_t state, bool checked, const char* mark, const char* disabledMark)
{
	xui_choice_paint_t p = {0};
	bool active = (state & XUI_WIDGET_STATE_ACTIVE) != 0;
	bool hover = (state & XUI_WIDGET_STATE_HOVER) != 0;
	if ( state & XUI_WIDGET_STATE_DISABLED ) {
		p.fill = xuiInternalIndicatorColor(w, "choice.background.disabled_color", XUI_COLOR_RGBA(243, 245, 248, 255));
		p.border = xuiInternalIndicatorColor(w, "choice.border.disabled_color", XUI_COLOR_RGBA(214, 221, 230, 255));
		if ( checked ) p.mark = xuiInternalIndicatorColor(w, disabledMark, XUI_COLOR_RGBA(174, 184, 196, 255));
	} else if ( checked ) {
		p.fill = p.border = xuiInternalIndicatorColor(w, active ? "choice.accent.active_color" :
			hover ? "choice.accent.hover_color" : "choice.accent.color",
			active ? data->iAccentActiveColor : hover ? data->iAccentHoverColor : data->iAccentColor);
		p.mark = xuiInternalIndicatorColor(w, mark, XUI_COLOR_WHITE);
	} else if ( active ) {
		p.fill = xuiInternalIndicatorColor(w, "choice.background.active_color", XUI_COLOR_RGBA(234, 244, 255, 255));
		p.border = xuiInternalIndicatorColor(w, "choice.accent.active_color", data->iAccentActiveColor);
	} else if ( hover ) {
		p.fill = xuiInternalIndicatorColor(w, "choice.background.hover_color", XUI_COLOR_RGBA(247, 251, 255, 255));
		p.border = xuiInternalIndicatorColor(w, "choice.border.hover_color", data->iBorderHoverColor);
	} else {
		p.fill = xuiInternalIndicatorColor(w, "choice.background.color", XUI_COLOR_WHITE);
		p.border = xuiInternalIndicatorColor(w, "choice.border.color", data->iBorderColor);
	}
	return p;
}

static inline bool xuiInternalIndicatorSurface(xui_widget w, xui_draw_context draw,
	xui_surface surface, xui_rect_t src, const char* asset, xui_rect_t dst)
{
	if ( !surface && (!asset || xuiBuiltinAssetGetAtlas(w->pContext, &surface) != XUI_OK ||
	     xuiBuiltinAssetGetRect(asset, &src) != XUI_OK) ) return false;
	return surface && xuiInternalDrawSurface(draw, surface, src, dst, XUI_COLOR_WHITE, 0) == XUI_OK;
}

static inline uint32_t xuiInternalIndicatorTextColor(xui_widget w, bool disabled, uint32_t color)
{
	if ( w->iResolvedStyleCount && !xuiInternalStyleColor(w, disabled ? "text.disabled_color" : "text.color", &color) )
		xuiInternalStyleColor(w, disabled ? "choice.text.disabled_color" : "choice.text.color", &color);
	return color;
}

static inline int xuiInternalIndicatorDrawText(xui_widget w, xui_draw_context draw,
	const xui_choice_indicator_t* data, xui_font font, const char* text, uint32_t state)
{
	const xui_choice_geometry_t* g = &data->tGeometry;
	if ( !text || !*text || g->tText.fW <= 0 ) return XUI_OK;
	bool disabled = (state & XUI_WIDGET_STATE_DISABLED) != 0;
	uint32_t color = xuiInternalIndicatorTextColor(w, disabled, disabled ? data->iDisabledTextColor : data->iTextColor);
	if ( !(color & 0xffu) ) return XUI_OK;
	xui_text_item_t item = xuiInternalIndicatorText(w, font, text, g->iTextFlags);
	if ( !item.pFont ) return XUI_OK;
	return xuiInternalDrawText(draw, &item, g->tText, color, g->iTextFlags | XUI_TEXT_ALIGN_MIDDLE);
}

#endif
