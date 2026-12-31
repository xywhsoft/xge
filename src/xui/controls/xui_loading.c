#include "xui_config.h"
#if XUI_ENABLE_LOADING
#include "xui_ring.h"

typedef struct loading_data_t {
	double phase, elapsed;
	float period, width;
	int mode, running;
	uint32_t track, fill;
} loading_data_t;

static int init(xui_widget w, void* storage, const void* create, void* user)
{
	(void)user;
	const xui_loading_desc_t empty = {0};
	const xui_loading_desc_t* desc = create ? create : &empty;
	if ((desc->iSize && desc->iSize < sizeof(*desc)) || (unsigned)desc->iMode > 1 ||
		!isfinite(desc->fPeriod) || desc->fPeriod < 0 || !isfinite(desc->fThickness) ||
		desc->fThickness < 0) return XUI_ERROR_INVALID_ARGUMENT;
	loading_data_t* d = storage;
	d->mode = desc->iMode;
	d->period = desc->fPeriod ? desc->fPeriod : 0.95f;
	d->width = desc->fThickness ? desc->fThickness : 2.5f;
	d->running = !desc->bPaused;
	d->track = desc->iTrackColor ? desc->iTrackColor : XUI_COLOR_RGBA(131, 155, 185, 65);
	d->fill = desc->iFillColor ? desc->iFillColor : XUI_COLOR_RGBA(46, 124, 214, 255);
	return xuiLeafPassive(w);
}

static loading_data_t* getData(xui_widget w)
{
	return xuiLeafData(w, init);
}

static int measure(xui_widget w, xui_vec2_t limit, xui_vec2_t* out, void* user)
{
	(void)w; (void)user;
	return xuiLeafMeasure(limit, out, 24, 24);
}

static int paint(xui_widget w, xui_draw_context draw, uint32_t state, void* user);

/* Limit arc repaints even when another control drives the application at 120 Hz.
 * In dot mode schedule the next discrete step, retaining any fractional period. */
static int update(xui_widget w, float delta, void* user)
{
	loading_data_t* d = user;
	if (!d->running || !xuiWidgetGetEffectiveVisible(w)) return XUI_OK;
	double dt = isfinite(delta) && delta > 0 ? delta : 0;
	double before = d->phase;
	double delay;
	bool changed;
	if (d->mode == XUI_LOADING_DOTS) {
		double phase = before + dt / d->period;
		d->phase = phase < 1.0 ? phase : fmod(phase, 1.0);
		int step = (int)(d->phase * 8);
		changed = (int)(before * 8) != step;
		delay = ((step + 1) * 0.125 - d->phase) * d->period;
	} else {
		const double interval = 1.0 / 30;
		d->elapsed += dt;
		if (d->elapsed >= interval) {
			double remainder = fmod(d->elapsed, interval);
			d->phase = fmod(before + (d->elapsed - remainder) / d->period, 1.0);
			d->elapsed = remainder;
		}
		changed = before != d->phase;
		delay = interval - d->elapsed;
	}
	/* A transparent animation leaves at most a static track. Keep time when
	 * another widget drives updates, but do not wake an idle application. */
	if (w->onCacheRender == paint && !(xuiLeafColor(w, "loading.fill.color", d->fill) & 255u)) return XUI_OK;
	xuiInternalRequestFrame(w->pContext, (float)fmax(delay, 0.001));
	return changed ? xuiLeafDirty(w) : XUI_OK;
}

static int paint(xui_widget w, xui_draw_context draw, uint32_t state, void* user)
{
	(void)state; (void)user;
	loading_data_t* d = getData(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	xui_rect_t rect = xuiWidgetGetContentRect(w);
	uint32_t fill = xuiLeafColor(w, "loading.fill.color", d->fill);
	if (d->mode == XUI_LOADING_ARC)
		return xuiRingPaint(draw, rect, d->width, (float)d->phase * XUI_RING_TAU, 1.0f / 3,
			true, true, false, xuiLeafColor(w, "loading.track.color", d->track), fill);

	float size = fminf(rect.fW, rect.fH);
	if (size <= 0) return XUI_OK;
	float dot = fminf(d->width * 0.75f, size * 0.12f);
	float radius = size * 0.5f - dot;
	float x = rect.fX + rect.fW * 0.5f, y = rect.fY + rect.fH * 0.5f;
	/* Rotate the brightness sequence, keeping the eight dot centres fixed. */
	float diagonal = radius * 0.70710678f;
	const float offsets[] = {0, diagonal, radius, diagonal, 0, -diagonal, -radius, -diagonal};
	int first = (int)(d->phase * 8);
	for (int i = 0; i < 8; ++i) {
		int pos = (first + 8 - i) & 7;
		uint32_t alpha = (fill & 255u) * (8 - i) / 8;
		if (!alpha) break;
		int rc = xuiInternalDrawCircleFill(draw, x + offsets[pos], y - offsets[(pos + 2) & 7],
			dot, (fill & ~255u) | alpha);
		if (rc != XUI_OK) return rc;
	}
	return XUI_OK;
}

static int accessible(xui_widget w, xui_accessible_node_t* node)
{
	if (!getData(w) || !node) return XUI_ERROR_INVALID_ARGUMENT;
	node->iRole = XUI_ACCESSIBLE_ROLE_PROGRESS;
	node->iState |= XUI_ACCESSIBLE_STATE_READONLY;
	if (!node->sName) node->sName = "Loading";
	return XUI_OK;
}

XUI_API xui_widget_type xuiLoadingGetType(xui_context ctx)
{
	static const xui_internal_accessibility_adapter_t adapter = {.getNode = accessible};
	xui_widget_type_desc_t desc = {
		.sName = "loading", .iTypeDataSize = sizeof(loading_data_t),
		.onInit = init, .onContentMeasure = measure, .onCacheRender = paint, .onUpdate = update
	};
	xui_widget_type type = xuiLeafType(ctx, desc, &adapter, NULL);
	if (type) {
		xuiLeafRegisterColor(ctx, type, "loading.track.color");
		xuiLeafRegisterColor(ctx, type, "loading.fill.color");
	}
	return type;
}

XUI_API int xuiLoadingCreate(xui_context ctx, xui_widget* out, const xui_loading_desc_t* desc)
{
	if (!out) return XUI_ERROR_INVALID_ARGUMENT;
	*out = NULL;
	xui_widget_type type = xuiLoadingGetType(ctx);
	return type ? xuiWidgetCreateTyped(ctx, type, out, desc) : XUI_ERROR_NOT_INITIALIZED;
}

XUI_API int xuiLoadingSetColors(xui_widget w, uint32_t track, uint32_t fill)
{
	loading_data_t* d = getData(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	if (d->track == track && d->fill == fill) return XUI_OK;
	int rc = xuiLeafDirty(w);
	if (rc == XUI_OK) { d->track = track; d->fill = fill; }
	return rc;
}

XUI_API uint32_t xuiLoadingGetTrackColor(xui_widget w)
{
	loading_data_t* d = getData(w);
	return d ? d->track : 0;
}

XUI_API uint32_t xuiLoadingGetFillColor(xui_widget w)
{
	loading_data_t* d = getData(w);
	return d ? d->fill : 0;
}

XUI_API int xuiLoadingSetRunning(xui_widget widget, int value)
{
	loading_data_t* d = getData(widget);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	if (d->running == !!value) return XUI_OK;
	int rc = xuiLeafDirty(widget);
	if (rc == XUI_OK) d->running = !!value;
	return rc;
}

XUI_API int xuiLoadingGetRunning(xui_widget widget)
{
	loading_data_t* d = getData(widget);
	return d ? d->running : 0;
}

XUI_API int xuiLoadingSetMode(xui_widget widget, int value)
{
	loading_data_t* d = getData(widget);
	if (!d || !((unsigned)value <= 1)) return XUI_ERROR_INVALID_ARGUMENT;
	if (d->mode == value) return XUI_OK;
	int rc = xuiLeafDirty(widget);
	if (rc == XUI_OK) d->mode = value;
	if (rc == XUI_OK) d->elapsed = 0;
	return rc;
}

XUI_API int xuiLoadingGetMode(xui_widget widget)
{
	loading_data_t* d = getData(widget);
	return d ? d->mode : 0;
}

XUI_API int xuiLoadingSetPeriod(xui_widget widget, float value)
{
	loading_data_t* d = getData(widget);
	if (!d || !(isfinite(value) && value > 0)) return XUI_ERROR_INVALID_ARGUMENT;
	if (d->period == value) return XUI_OK;
	int rc = xuiLeafDirty(widget);
	if (rc == XUI_OK) d->period = value;
	return rc;
}

XUI_API float xuiLoadingGetPeriod(xui_widget widget)
{
	loading_data_t* d = getData(widget);
	return d ? d->period : 0;
}

XUI_API int xuiLoadingSetThickness(xui_widget widget, float value)
{
	loading_data_t* d = getData(widget);
	if (!d || !(isfinite(value) && value > 0)) return XUI_ERROR_INVALID_ARGUMENT;
	if (d->width == value) return XUI_OK;
	int rc = xuiLeafDirty(widget);
	if (rc == XUI_OK) d->width = value;
	return rc;
}

XUI_API float xuiLoadingGetThickness(xui_widget widget)
{
	loading_data_t* d = getData(widget);
	return d ? d->width : 0;
}

#endif
