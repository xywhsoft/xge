#include "xui_config.h"
#if XUI_ENABLE_CIRCULAR_PROGRESS
#include "xui_progress_value.h"
#include "xui_ring.h"
#include "xui_native_accessibility_internal.h"

typedef struct circular_progress_data_t {
	xui_progress_value_t value;
	xui_font font, measuredFont;
	uint32_t dpi;
	float textDiameter;
	float width, angle;
	int mode, cap, clockwise;
	uint32_t track, fill, text;
} circular_progress_data_t;

static int init(xui_widget w, void* storage, const void* create, void* user)
{
	(void)user;
	circular_progress_data_t* d = storage;
	const xui_circular_progress_desc_t empty = {0};
	const xui_circular_progress_desc_t* desc = create ? create : &empty;
	if ((desc->iSize && desc->iSize < sizeof(*desc)) || !isfinite(desc->fMin) ||
		!isfinite(desc->fMax) || !isfinite(desc->fValue) || !isfinite(desc->fStartAngle) ||
		!isfinite(desc->fThickness) || desc->fThickness < 0 || (unsigned)desc->iMode > 1 ||
		(unsigned)desc->iCap > 1) return XUI_ERROR_INVALID_ARGUMENT;
	int rc = xuiLeafPassive(w);
	if (rc != XUI_OK) return rc;
	d->value.fMin = desc->fMin;
	d->value.fMax = !desc->fMin && !desc->fMax ? 100 : desc->fMax;
	xuiInternalProgressNormalizeRange(&d->value.fMin, &d->value.fMax);
	d->value.fValue = xuiInternalProgressClampFloat(desc->fValue, d->value.fMin, d->value.fMax);
	d->width = desc->fThickness ? desc->fThickness : 6;
	d->angle = desc->fStartAngle;
	d->clockwise = !desc->bCounterClockwise;
	d->cap = desc->iCap;
	d->mode = desc->iMode;
	d->font = desc->pFont;
	xui_theme_t theme = {.iSize = sizeof(theme)};
	xuiGetTheme(w->pContext, &theme);
	d->track = desc->iTrackColor ? desc->iTrackColor : XUI_COLOR_RGBA(131, 155, 185, 65);
	d->fill = desc->iFillColor ? desc->iFillColor : XUI_COLOR_RGBA(46, 124, 214, 255);
	d->text = desc->iTextColor ? desc->iTextColor : theme.iTextColor;
	return xuiInternalProgressSetTextTemplateData(&d->value, desc->sText);
}

static circular_progress_data_t* getData(xui_widget w)
{
	return xuiLeafData(w, init);
}

static void destroy(xui_widget w, void* storage, void* user)
{
	(void)w; (void)user;
	circular_progress_data_t* d = storage;
	xuiInternalProgressReleaseDisplayText(&d->value);
	if (d->value.sTextTemplate) xrtFree(d->value.sTextTemplate);
}

static int measure(xui_widget w, xui_vec2_t limit, xui_vec2_t* out, void* user)
{
	(void)w; (void)user;
	return xuiLeafMeasure(limit, out, 64, 64);
}

static int paint(xui_widget w, xui_draw_context draw, uint32_t state, void* user)
{
	(void)state; (void)user;
	circular_progress_data_t* d = getData(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	xui_rect_t bounds = xuiWidgetGetContentRect(w);
	int rc = xuiRingPaint(draw, bounds, d->width, d->angle, xuiInternalProgressRateData(&d->value),
		d->clockwise, d->cap == XUI_CIRCULAR_PROGRESS_CAP_ROUND, d->mode == XUI_CIRCULAR_PROGRESS_PIE,
		xuiLeafColor(w, "circular.progress.track.color", d->track),
		xuiLeafColor(w, "circular.progress.fill.color", d->fill));
	if (rc != XUI_OK || !d->value.sDisplayText || !d->value.sDisplayText[0]) return rc;
	float diameter = fminf(bounds.fW, bounds.fH);
	if (d->mode == XUI_CIRCULAR_PROGRESS_RING) diameter -= 2 * fminf(d->width, diameter * 0.45f);
	xui_font font = xuiLeafFont(w, d->font);
	if (!font || diameter <= 0) return XUI_OK;
	if (d->value.sPaintingText) return XUI_ERROR_BUSY;
	char* text = d->value.sPaintingText = d->value.sDisplayText;
	xui_text_item_t item = xuiLeafText(font, text);
	if (font != d->measuredFont || d->dpi != w->pContext->iDpiGeneration) {
		xui_vec2_t size;
		rc = xuiInternalXgeTextMeasure(&item, &size);
		if (rc == XUI_OK && text == d->value.sDisplayText) {
			d->textDiameter = hypotf(size.fX, size.fY);
			d->measuredFont = font;
			d->dpi = w->pContext->iDpiGeneration;
		}
	}
	if (rc == XUI_OK && text == d->value.sDisplayText && d->textDiameter <= diameter)
		rc = xuiInternalDrawText(draw, &item, bounds, xuiLeafColor(w, "text.color", d->text),
			XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
	d->value.sPaintingText = NULL;
	if (text != d->value.sDisplayText) xrtFree(text);
	return rc;
}

static int accessible(xui_widget w, xui_accessible_node_t* node)
{
	circular_progress_data_t* d = getData(w);
	if (!d || !node) return XUI_ERROR_INVALID_ARGUMENT;
	node->iRole = XUI_ACCESSIBLE_ROLE_PROGRESS;
	node->iState |= XUI_ACCESSIBLE_STATE_READONLY;
	node->sValue = d->value.sDisplayText;
	node->tRange.iSize = sizeof(node->tRange);
	node->tRange.fMin = d->value.fMin;
	node->tRange.fMax = d->value.fMax;
	node->tRange.fValue = d->value.fValue;
	return XUI_OK;
}

XUI_API xui_widget_type xuiCircularProgressGetType(xui_context ctx)
{
	static const xui_internal_accessibility_adapter_t adapter = {.getNode = accessible};
	static const size_t font = offsetof(circular_progress_data_t, font);
	xui_widget_type_desc_t desc = {
		.sName = "circular_progress", .iTypeDataSize = sizeof(circular_progress_data_t),
		.onInit = init, .onContentMeasure = measure, .onCacheRender = paint, .onDestroy = destroy
	};
	xui_widget_type type = xuiLeafType(ctx, desc, &adapter, &font);
	if (type) {
		xuiLeafRegisterColor(ctx, type, "circular.progress.track.color");
		xuiLeafRegisterColor(ctx, type, "circular.progress.fill.color");
	}
	return type;
}

XUI_API int xuiCircularProgressCreate(xui_context ctx, xui_widget* out, const xui_circular_progress_desc_t* desc)
{
	if (!out) return XUI_ERROR_INVALID_ARGUMENT;
	*out = NULL;
	xui_widget_type type = xuiCircularProgressGetType(ctx);
	return type ? xuiWidgetCreateTyped(ctx, type, out, desc) : XUI_ERROR_NOT_INITIALIZED;
}

static void trackValue(xui_widget w, const xui_progress_value_t* current)
{
#if defined(_WIN32)
	if (xuiInternalNativeAccessibilityListening(w->pContext)) {
		const char* text = current->sDisplayText;
		xuiInternalNativeAccessibilityTrackDualValue(w, text && *text ? text : NULL, true, current->fValue);
	}
#else
	(void)w; (void)current;
#endif
}

static int changeValue(xui_widget w, circular_progress_data_t* d, float lo, float hi, float value)
{
	xui_progress_value_t* current = &d->value;
	value = xuiInternalProgressClampFloat(value, lo, hi);
	if (lo == current->fMin && hi == current->fMax && value == current->fValue) return XUI_OK;
	xui_progress_value_t next = *current;
	next.fMin = lo;
	next.fMax = hi;
	next.fValue = value;
	xui_progress_prepared_text_t prepared;
	int rc = xuiInternalProgressPrepareNumeric(&next, &prepared);
	if (rc != XUI_OK) return rc;
	/* A transparent fill leaves a fixed track. Custom painters may use the raw value. */
	if (prepared.bDisplayChanged || w->onCacheRender != paint ||
	    (xuiLeafColor(w, "circular.progress.fill.color", d->fill) & 255u) || xuiLeafHasAncestorPainter(w)) {
		rc = xuiLeafDirty(w);
		if (rc != XUI_OK) {
			xuiInternalProgressPreparedTextClear(&prepared);
			return rc;
		}
	}
	trackValue(w, current);
	rc = xuiInternalProgressCommitNumeric(current, &next, &prepared);
	if (prepared.bDisplayChanged) d->measuredFont = NULL;
	if (rc != XUI_OK) return rc;
	xuiInternalAccessibilityQueue(w, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
	return XUI_OK;
}

XUI_API int xuiCircularProgressSetRange(xui_widget w, float min, float max)
{
	circular_progress_data_t* d = getData(w);
	if (!d || !isfinite(min) || !isfinite(max)) return XUI_ERROR_INVALID_ARGUMENT;
	xuiInternalProgressNormalizeRange(&min, &max);
	return changeValue(w, d, min, max, d->value.fValue);
}

XUI_API int xuiCircularProgressGetRange(xui_widget w, float* min, float* max)
{
	circular_progress_data_t* d = getData(w);
	if (!d || (!min && !max)) return XUI_ERROR_INVALID_ARGUMENT;
	if (min) *min = d->value.fMin;
	if (max) *max = d->value.fMax;
	return XUI_OK;
}

XUI_API int xuiCircularProgressSetValue(xui_widget w, float value)
{
	circular_progress_data_t* d = getData(w);
	if (!d || !isfinite(value)) return XUI_ERROR_INVALID_ARGUMENT;
	return changeValue(w, d, d->value.fMin, d->value.fMax, value);
}

XUI_API float xuiCircularProgressGetValue(xui_widget w)
{
	circular_progress_data_t* d = getData(w);
	return d ? d->value.fValue : 0;
}

XUI_API float xuiCircularProgressGetRate(xui_widget w)
{
	circular_progress_data_t* d = getData(w);
	return d ? xuiInternalProgressRateData(&d->value) : 0;
}

XUI_API int xuiCircularProgressSetTextTemplate(xui_widget w, const char* text)
{
	circular_progress_data_t* d = getData(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	const char* old = d->value.sTextTemplate;
	if (text == old || (text && old && !strcmp(text, old))) return XUI_OK;
	xui_progress_prepared_text_t prepared;
	int rc = xuiInternalProgressPrepareText(&d->value, text, &prepared);
	if (rc != XUI_OK) return rc;
	rc = xuiLeafDirty(w);
	if (rc != XUI_OK) {
		xuiInternalProgressPreparedTextClear(&prepared);
		return rc;
	}
	const char* before = d->value.sDisplayText;
	bool changed = strcmp(before ? before : "", prepared.sDisplay ? prepared.sDisplay : "") != 0;
	if (changed) {
		trackValue(w, &d->value);
		d->measuredFont = NULL;
	}
	xuiInternalProgressCommitPreparedText(&d->value, &prepared);
	if (changed) xuiInternalAccessibilityQueue(w, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
	return XUI_OK;
}

XUI_API const char* xuiCircularProgressGetTextTemplate(xui_widget w)
{
	circular_progress_data_t* d = getData(w);
	return d ? d->value.sTextTemplate : NULL;
}

XUI_API const char* xuiCircularProgressGetDisplayText(xui_widget w)
{
	circular_progress_data_t* d = getData(w);
	return d ? d->value.sDisplayText : NULL;
}

XUI_API int xuiCircularProgressSetFont(xui_widget w, xui_font font)
{
	circular_progress_data_t* d = getData(w);
	return xuiLeafSetFont(w, d ? &d->font : NULL, font);
}

XUI_API xui_font xuiCircularProgressGetFont(xui_widget w)
{
	circular_progress_data_t* d = getData(w);
	return d ? d->font : NULL;
}

XUI_API int xuiCircularProgressSetColors(xui_widget w, uint32_t track, uint32_t fill)
{
	circular_progress_data_t* d = getData(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	if (d->track == track && d->fill == fill) return XUI_OK;
	int rc = xuiLeafDirty(w);
	if (rc == XUI_OK) { d->track = track; d->fill = fill; }
	return rc;
}

XUI_API uint32_t xuiCircularProgressGetTrackColor(xui_widget w)
{
	circular_progress_data_t* d = getData(w);
	return d ? d->track : 0;
}

XUI_API uint32_t xuiCircularProgressGetFillColor(xui_widget w)
{
	circular_progress_data_t* d = getData(w);
	return d ? d->fill : 0;
}

XUI_API int xuiCircularProgressSetTextColor(xui_widget widget, uint32_t value)
{
	circular_progress_data_t* d = getData(widget);
	return xuiLeafSetU32(widget, d ? &d->text : NULL, value);
}

XUI_API uint32_t xuiCircularProgressGetTextColor(xui_widget widget)
{
	circular_progress_data_t* d = getData(widget);
	return d ? d->text : 0;
}

XUI_API int xuiCircularProgressSetMode(xui_widget widget, int value)
{
	circular_progress_data_t* d = getData(widget);
	return xuiLeafSetInt(widget, d && (unsigned)value <= 1 ? &d->mode : NULL, value);
}

XUI_API int xuiCircularProgressGetMode(xui_widget widget)
{
	circular_progress_data_t* d = getData(widget);
	return d ? d->mode : 0;
}

XUI_API int xuiCircularProgressSetCap(xui_widget widget, int value)
{
	circular_progress_data_t* d = getData(widget);
	return xuiLeafSetInt(widget, d && (unsigned)value <= 1 ? &d->cap : NULL, value);
}

XUI_API int xuiCircularProgressGetCap(xui_widget widget)
{
	circular_progress_data_t* d = getData(widget);
	return d ? d->cap : 0;
}

XUI_API int xuiCircularProgressSetThickness(xui_widget widget, float value)
{
	circular_progress_data_t* d = getData(widget);
	return xuiLeafSetFloat(widget, d && value > 0 ? &d->width : NULL, value);
}

XUI_API float xuiCircularProgressGetThickness(xui_widget widget)
{
	circular_progress_data_t* d = getData(widget);
	return d ? d->width : 0;
}

XUI_API int xuiCircularProgressSetStartAngle(xui_widget widget, float value)
{
	circular_progress_data_t* d = getData(widget);
	return xuiLeafSetFloat(widget, d ? &d->angle : NULL, value);
}

XUI_API float xuiCircularProgressGetStartAngle(xui_widget widget)
{
	circular_progress_data_t* d = getData(widget);
	return d ? d->angle : 0;
}

XUI_API int xuiCircularProgressSetClockwise(xui_widget widget, int value)
{
	circular_progress_data_t* d = getData(widget);
	return xuiLeafSetInt(widget, d ? &d->clockwise : NULL, !!value);
}

XUI_API int xuiCircularProgressGetClockwise(xui_widget widget)
{
	circular_progress_data_t* d = getData(widget);
	return d ? d->clockwise : 0;
}

#endif
