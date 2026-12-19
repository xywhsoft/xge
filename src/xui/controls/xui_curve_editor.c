#include "xui_config.h"
#if XUI_ENABLE_CURVE_EDITOR
#include "xui_leaf.h"
#include "xui_box.h"
#include <float.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct curve_segment_t {
	xui_vec2_t* points;
	int count, capacity;
} curve_segment_t;

typedef struct curve_ticks_t {
	int count;
	float position[64];
	char label[64][24];
} curve_ticks_t;

enum { IDLE, MOVE_KEY, MOVE_IN, MOVE_OUT, PAN };

typedef struct curve_editor_data_t {
	xui_curve_key_t* keys;
	int count, capacity, selected, preset, mode;
	uint64_t nextId;
	xui_curve_limits_t limits;
	xui_curve_view_t view;
	xui_curve_colors_t colors;
	xui_font font;
	float radius, width, timeStep, valueStep, cursor;
	int linked, readOnly, cursorVisible;
	xui_curve_edit_proc onEdit;
	void* onEditUser;

	int drag, pointerType;
	uint64_t pointerId;
	xui_vec2_t origin;
	xui_curve_key_t before;
	xui_curve_view_t beforeView;

	/* Only visible cubic spans keep tessellations. A zero count marks a dirty span. */
	curve_segment_t* segments;
	int first, spanCount, spanCapacity;
	xui_rect_t plot;
	float scale;
	bool viewDirty;
	curve_ticks_t times, values;
} curve_editor_data_t;

static int init(xui_widget, void*, const void*, void*);

static curve_editor_data_t* getData(xui_widget w)
{
	return xuiLeafData(w, init);
}

#include "xui_curve_model.inl"
#include "xui_curve_paint.inl"

static int notify(xui_widget w, curve_editor_data_t* d, int phase,
	xui_curve_key_t before, xui_curve_key_t after)
{
	xui_curve_edit_proc callback = d->onEdit;
	if (!callback) return XUI_OK;
	xui_curve_edit_t edit = {phase, before, after};
	xui_callback_snapshot_t snapshot = {0};
	void* user = d->onEditUser;
	int rc = xuiInternalCallbackSnapshotBeginReturned(w, &d->onEdit, &user, &snapshot);
	if (rc != XUI_OK) return rc;
	callback(w, &edit, user);
	return xuiInternalCallbackSnapshotEnd(&snapshot, XUI_OK);
}

static bool alive(xui_widget w, curve_editor_data_t* d)
{
	return getData(w) == d && !xuiInternalContextDestroyPending(w->pContext);
}

static bool contains(xui_rect_t r, xui_vec2_t pos, int padding)
{
	return pos.fX >= r.fX-padding && pos.fX <= r.fX+r.fW+padding &&
		pos.fY >= r.fY-padding && pos.fY <= r.fY+r.fH+padding;
}

static int hitKey(curve_editor_data_t* d, xui_rect_t r, xui_vec2_t pos, float distance)
{
	double t0 = d->view.fTimeMin + (pos.fX - distance - r.fX) * timeSpan(d->view) / r.fW;
	double t1 = d->view.fTimeMin + (pos.fX + distance - r.fX) * timeSpan(d->view) / r.fW;
	int index = -1;
	for (int i = lowerBound(d, t0); i < d->count && d->keys[i].fTime <= t1; ++i) {
		xui_vec2_t p = keyPoint(d->view, r, d->keys[i]);
		float length = hypotf(p.fX - pos.fX, p.fY - pos.fY);
		if (contains(r, p, 0) && length <= distance) {
			index = i;
			distance = length;
		}
	}
	return index;
}

static float constrained(double value, float step, float min, float max, float fallback)
{
	if (step > 0) {
		/* Test representable floats, not the quotient alone. For example
		 * 20 * 0.05f rounds to 1 even though floor(1.0 / 0.05f) is 19. */
		float snapped = finiteFloat(round(fmax(min, fmin(max, value)) / step) * step);
		if (snapped < min) snapped = finiteFloat(ceil((double)min / step) * step);
		if (snapped > max) snapped = finiteFloat(floor((double)max / step) * step);
		return snapped >= min && snapped <= max ? snapped : fallback;
	}
	return (float)fmax(min, fmin(max, value));
}

static xui_curve_key_t positionKey(curve_editor_data_t* d, xui_curve_key_t k, int index,
	double time, double value, bool horizontal, bool vertical)
{
	xui_curve_view_t bounds = d->limits.tBounds;
	float min = d->preset ? fmaxf(0, bounds.fTimeMin) : bounds.fTimeMin;
	float max = d->preset ? fminf(1, bounds.fTimeMax) : bounds.fTimeMax;
	if (index > 0) min = fmaxf(min, nextafterf(d->keys[index-1].fTime, INFINITY));
	if (index >= 0 && index + 1 < d->count) max = fminf(max, nextafterf(d->keys[index+1].fTime, -INFINITY));
	if (horizontal) k.fTime = constrained(time, d->timeStep, min, max, k.fTime);
	if (vertical) k.fValue = constrained(value, d->valueStep, bounds.fValueMin, bounds.fValueMax, k.fValue);
	return k;
}

static int insertAt(xui_widget w, curve_editor_data_t* d, xui_rect_t r, xui_vec2_t p)
{
	double t = d->view.fTimeMin + (p.fX-r.fX) * timeSpan(d->view) / r.fW;
	double v = d->view.fValueMax - (p.fY-r.fY) * valueSpan(d->view) / r.fH;
	xui_curve_key_t k = positionKey(d, (xui_curve_key_t){0}, -1, t, v, true, true);
	int i = lowerBound(d, k.fTime);
	if (i < d->count && d->keys[i].fTime == k.fTime)
		return xuiCurveEditorSetSelectedKey(w, d->keys[i].iId);
	if (!fitsCount(d->count + 1, d->limits.iMaxKeys, d->preset)) return XUI_OK;
	int rc = xuiCurveEditorAddKey(w, &k, &k.iId);
	if (rc != XUI_OK) return rc;
	d->selected = i;
	return notify(w, d, XUI_CURVE_EDIT_COMMIT, (xui_curve_key_t){0}, k);
}

static int startDrag(xui_widget w, curve_editor_data_t* d, const xui_event_t* e, xui_vec2_t p, int mode)
{
	int rc = xuiSetPointerCaptureEx(w->pContext, e->iPointerId, e->iPointerType, w);
	if (rc != XUI_OK || !alive(w, d)) return rc;
	if (mode != PAN && d->selected < 0)
		return xuiReleasePointerCaptureEx(w->pContext, e->iPointerId, e->iPointerType, w);
	d->drag = mode;
	d->pointerType = e->iPointerType;
	d->pointerId = e->iPointerId;
	d->origin = p;
	d->beforeView = d->view;
	if (mode == PAN) return XUI_OK;
	d->before = d->keys[d->selected];
	return notify(w, d, XUI_CURVE_EDIT_BEGIN, d->before, d->before);
}

static int endDrag(xui_widget w, curve_editor_data_t* d, bool cancel)
{
	int mode = d->drag;
	if (!mode) return XUI_OK;
	xui_curve_key_t before = d->before, after = {0};
	int rc = XUI_OK;
	d->drag = IDLE;
	if (mode == PAN) {
		if (cancel) rc = changeView(w, d, d->beforeView);
	} else {
		after = d->keys[d->selected];
		if (cancel) rc = replaceKey(w, d, d->selected, before);
	}
	if (xuiGetPointerCaptureEx(w->pContext, d->pointerId, d->pointerType) == w) {
		int released = xuiReleasePointerCaptureEx(w->pContext, d->pointerId, d->pointerType, w);
		if (rc == XUI_OK) rc = released;
	}
	if (rc != XUI_OK || mode == PAN || !alive(w, d)) return rc;
	if (cancel || sameKey(before, after)) return notify(w, d, XUI_CURVE_EDIT_CANCEL, before, before);
	return notify(w, d, XUI_CURVE_EDIT_COMMIT, before, after);
}

static int dragTo(xui_widget w, curve_editor_data_t* d, xui_rect_t r, xui_vec2_t p)
{
	xui_curve_view_t v = d->beforeView;
	double dt = (p.fX - d->origin.fX) * timeSpan(v) / r.fW;
	double dv = (d->origin.fY - p.fY) * valueSpan(v) / r.fH;
	if (d->drag == PAN) {
		xui_curve_view_t next = {finiteFloat(v.fTimeMin-dt), finiteFloat(v.fTimeMax-dt),
			finiteFloat(v.fValueMin-dv), finiteFloat(v.fValueMax-dv)};
		return viewValid(next) ? changeView(w, d, next) : XUI_OK;
	}
	xui_curve_key_t k = d->before;
	if (d->drag == MOVE_KEY) {
		k = positionKey(d, k, d->selected, k.fTime + dt, k.fValue + dv, dt != 0, dv != 0);
	} else {
		xui_vec2_t q = keyPoint(v, r, k);
		double dx = p.fX - q.fX;
		if (d->drag == MOVE_IN ? dx >= -0.5 : dx <= 0.5) return XUI_OK;
		float m = finiteFloat((q.fY - p.fY) * valueSpan(v) * r.fW / (dx * timeSpan(v) * r.fH));
		if (d->linked || d->drag == MOVE_IN) k.fInTangent = m;
		if (d->linked || d->drag == MOVE_OUT) k.fOutTangent = m;
	}
	if (sameKey(d->keys[d->selected], k)) return XUI_OK;
	int rc = replaceKey(w, d, d->selected, k);
	return rc == XUI_OK ? notify(w, d, XUI_CURVE_EDIT_PREVIEW, d->before, k) : rc;
}

static int zoom(xui_widget w, curve_editor_data_t* d, xui_rect_t r, xui_vec2_t p, float wheel)
{
	xui_curve_view_t v = d->view;
	double factor = wheel > 0 ? 0.8 : 1.25;
	double t = v.fTimeMin + (p.fX - r.fX) * timeSpan(v) / r.fW;
	double y = v.fValueMax - (p.fY - r.fY) * valueSpan(v) / r.fH;
	xui_curve_view_t next = {finiteFloat(t + (v.fTimeMin-t)*factor), finiteFloat(t + (v.fTimeMax-t)*factor),
		finiteFloat(y + (v.fValueMin-y)*factor), finiteFloat(y + (v.fValueMax-y)*factor)};
	return viewValid(next) ? changeView(w, d, next) : XUI_OK;
}

static int keyboard(xui_widget w, curve_editor_data_t* d, const xui_event_t* e)
{
	int rc = XUI_OK;
	if (e->iKey == XUI_KEY_ESCAPE && d->drag) rc = endDrag(w, d, true);
	else if (d->drag || (e->iModifiers & ~XUI_MOD_SHIFT)) return XUI_OK;
	else if (e->iKey == XUI_KEY_HOME) rc = xuiCurveEditorFitView(w);
	else if (e->iKey == XUI_KEY_PAGE_UP || e->iKey == XUI_KEY_PAGE_DOWN) {
		if (!d->count) return XUI_OK;
		int next = d->selected + (e->iKey == XUI_KEY_PAGE_UP ? -1 : 1);
		if (next < 0) next = 0;
		if (next >= d->count) next = d->count - 1;
		rc = xuiCurveEditorSetSelectedKey(w, d->keys[next].iId);
	} else if (d->selected >= 0 && !d->readOnly) {
		xui_curve_key_t before = d->keys[d->selected], after = {0};
		if (e->iKey == XUI_KEY_DELETE) {
			rc = xuiCurveEditorRemoveKey(w, before.iId);
		} else {
			int x = (e->iKey == XUI_KEY_RIGHT) - (e->iKey == XUI_KEY_LEFT);
			int y = (e->iKey == XUI_KEY_UP) - (e->iKey == XUI_KEY_DOWN);
			if (!x && !y) return XUI_OK;
			int step = (e->iModifiers & XUI_MOD_SHIFT) ? 10 : 1;
			double dt = d->timeStep ? d->timeStep : timeSpan(d->view)*0.01;
			double dv = d->valueStep ? d->valueStep : valueSpan(d->view)*0.01;
			after = positionKey(d, before, d->selected, before.fTime + x*dt*step,
				before.fValue + y*dv*step, x != 0, y != 0);
			if (sameKey(before, after)) return XUI_EVENT_DISPATCH_STOP;
			rc = replaceKey(w, d, d->selected, after);
		}
		if (rc == XUI_OK) rc = notify(w, d, XUI_CURVE_EDIT_COMMIT, before, after);
	} else return XUI_OK;
	return rc == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : rc;
}

static int event(xui_widget w, const xui_event_t* e, void* user)
{
	(void)user;
	curve_editor_data_t* d = getData(w);
	if (!d || e->pTarget != w) return XUI_OK;
	if (e->iType == XUI_EVENT_FOCUS) return xuiLeafDirty(w);
	if (e->iType == XUI_EVENT_BLUR || e->iType == XUI_EVENT_VISIBLE_CHANGED ||
		e->iType == XUI_EVENT_ENABLED_CHANGED) {
		if (d->drag) return endDrag(w, d, true);
		return xuiLeafDirty(w);
	}
	if (e->iType == XUI_EVENT_KEY_DOWN) return keyboard(w, d, e);
	if (d->drag && (d->pointerType != e->iPointerType || d->pointerId != e->iPointerId)) return XUI_OK;
	if (e->iType == XUI_EVENT_POINTER_CAPTURE_LOST) return endDrag(w, d, true);
	xui_rect_t r = plotRect(w), bounds = xuiWidgetGetWorldRect(w);
	if (r.fW <= 0 || r.fH <= 0) return endDrag(w, d, true);
	xui_vec2_t p = {e->fX - bounds.fX, e->fY - bounds.fY};
	int rc = XUI_OK;
	int distance = e->iPointerType == XUI_POINTER_TYPE_TOUCH ? 13 : 7;
	if (e->iType == XUI_EVENT_POINTER_DOWN && !d->drag && contains(r, p, distance)) {
		if (e->iButton != XUI_POINTER_BUTTON_LEFT && e->iButton != XUI_POINTER_BUTTON_MIDDLE) return XUI_OK;
		rc = xuiSetFocusWidget(w->pContext, w);
		if (rc != XUI_OK || !alive(w, d)) return rc;
		int mode = e->iButton == XUI_POINTER_BUTTON_MIDDLE ? PAN : IDLE;
		if (mode == IDLE) {
			for (int side = -1; side <= 1; side += 2) {
				xui_vec2_t h;
				if (handlePoint(d, r, side, &h) && hypotf(p.fX - h.fX, p.fY - h.fY) <= distance) {
					mode = side < 0 ? MOVE_IN : MOVE_OUT;
					break;
				}
			}
		}
		if (mode == IDLE) {
			d->selected = hitKey(d, r, p, distance);
			rc = xuiLeafDirty(w);
			if (d->selected >= 0 && !d->readOnly) mode = MOVE_KEY;
		}
		if (rc == XUI_OK && mode != IDLE) rc = startDrag(w, d, e, p, mode);
	} else if (e->iType == XUI_EVENT_POINTER_DOUBLE_CLICK && !d->drag && !d->readOnly &&
		e->iButton == XUI_POINTER_BUTTON_LEFT && contains(r, p, 0) && hitKey(d, r, p, distance) < 0) {
		rc = insertAt(w, d, r, p);
	} else if (e->iType == XUI_EVENT_POINTER_WHEEL && !d->drag && e->fWheelY && contains(r, p, 0)) {
		rc = zoom(w, d, r, p, e->fWheelY);
	} else if (d->drag && e->iType == XUI_EVENT_POINTER_MOVE) {
		rc = dragTo(w, d, r, p);
	} else if (d->drag && e->iType == XUI_EVENT_POINTER_UP &&
		e->iButton == (int)(d->drag == PAN ? XUI_POINTER_BUTTON_MIDDLE : XUI_POINTER_BUTTON_LEFT)) {
		if (d->drag == PAN || d->drag == MOVE_KEY || p.fX != d->origin.fX || p.fY != d->origin.fY)
			rc = dragTo(w, d, r, p);
		if (rc == XUI_OK && alive(w, d) && d->drag) rc = endDrag(w, d, false);
	} else return XUI_OK;
	return rc == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : rc;
}

static int measure(xui_widget w, xui_vec2_t limit, xui_vec2_t* out, void* user)
{
	(void)w; (void)user;
	return xuiLeafMeasure(limit, out, 320, 180);
}

static void destroy(xui_widget w, void* storage, void* user)
{
	(void)w; (void)user;
	curve_editor_data_t* d = storage;
	releaseSpans(d);
	if (d->keys) xrtFree(d->keys);
}

static int init(xui_widget w, void* storage, const void* create, void* user)
{
	(void)user;
	curve_editor_data_t* d = storage;
	const xui_curve_editor_desc_t empty = {0};
	const xui_curve_editor_desc_t* desc = create ? create : &empty;
	if ((desc->iSize && desc->iSize < sizeof(*desc)) || (unsigned)desc->iInterpolation > XUI_CURVE_HERMITE ||
		(unsigned)desc->iPreset > XUI_CURVE_PRESET_PARTICLE || !xuiInternalRadiusValid(desc->fRadius) ||
		!isfinite(desc->fLineWidth) || desc->fLineWidth < 0 || desc->fLineWidth > 64 ||
		!isfinite(desc->fTimeStep) || !isfinite(desc->fValueStep) ||
		desc->fTimeStep < 0 || desc->fValueStep < 0) return XUI_ERROR_INVALID_ARGUMENT;
	d->view = (xui_curve_view_t){0, 1, 0, 1};
	d->limits.tBounds = (xui_curve_view_t){-FLT_MAX, FLT_MAX, -FLT_MAX, FLT_MAX};
	d->selected = -1;
	d->preset = desc->iPreset;
	d->mode = desc->iInterpolation;
	d->font = desc->pFont;
	d->width = desc->fLineWidth ? desc->fLineWidth : 2;
	d->radius = desc->fRadius;
	d->linked = !desc->bBrokenTangents;
	d->readOnly = !!desc->bReadOnly;
	d->timeStep = desc->fTimeStep;
	d->valueStep = desc->fValueStep;
	xui_theme_t theme = {.iSize = sizeof(theme)};
	xuiGetTheme(w->pContext, &theme);
	d->colors = (xui_curve_colors_t){
		theme.iPanelColor, theme.iBorderColor, XUI_COLOR_RGBA(122,145,167,54), theme.iTextColor,
		theme.iAccentColor, theme.iAccentColor, theme.iAccentColor, XUI_COLOR_RGBA(225,141,35,255),
		XUI_COLOR_RGBA(231,81,75,255)
	};
	static const int events[] = {XUI_EVENT_POINTER_DOWN, XUI_EVENT_POINTER_UP, XUI_EVENT_POINTER_MOVE,
		XUI_EVENT_POINTER_DOUBLE_CLICK, XUI_EVENT_POINTER_CAPTURE_LOST, XUI_EVENT_POINTER_WHEEL,
		XUI_EVENT_KEY_DOWN, XUI_EVENT_BLUR, XUI_EVENT_FOCUS, XUI_EVENT_ENABLED_CHANGED, XUI_EVENT_VISIBLE_CHANGED};
	int rc = xuiLeafInteractive(w, event, events, sizeof(events) / sizeof(events[0]));
	if (rc != XUI_OK) return rc;
	return importKeys(d, desc->pKeys, desc->iCount);
}

static int accessible(xui_widget w, xui_accessible_node_t* node)
{
	curve_editor_data_t* d = getData(w);
	if (!d || !node) return XUI_ERROR_INVALID_ARGUMENT;
	node->iRole = XUI_ACCESSIBLE_ROLE_GROUP;
	if (d->readOnly) node->iState |= XUI_ACCESSIBLE_STATE_READONLY;
	return XUI_OK;
}

XUI_API xui_widget_type xuiCurveEditorGetType(xui_context ctx)
{
	static const xui_internal_accessibility_adapter_t adapter = {.getNode = accessible};
	static const size_t font = offsetof(curve_editor_data_t, font);
	xui_widget_type_desc_t desc = {
		.sName = "curve_editor", .iTypeDataSize = sizeof(curve_editor_data_t),
		.onInit = init, .onContentMeasure = measure, .onCacheRender = paint, .onDestroy = destroy
	};
	xui_widget_type type = xuiLeafType(ctx, desc, &adapter, &font);
	if (type) xuiInternalRegisterRadius(ctx, type, "curve.editor.radius");
	return type;
}

XUI_API int xuiCurveEditorCreate(xui_context ctx, xui_widget* out, const xui_curve_editor_desc_t* desc)
{
	if (!out) return XUI_ERROR_INVALID_ARGUMENT;
	*out = NULL;
	xui_widget_type type = xuiCurveEditorGetType(ctx);
	return type ? xuiWidgetCreateTyped(ctx, type, out, desc) : XUI_ERROR_NOT_INITIALIZED;
}

XUI_API int xuiCurveEditorSetReadOnly(xui_widget w, int readOnly)
{
	curve_editor_data_t* d = getData(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	if (d->drag) return XUI_ERROR_BUSY;
	if (d->readOnly == !!readOnly) return XUI_OK;
	d->readOnly = !!readOnly;
	return xuiLeafDirty(w);
}

XUI_API int xuiCurveEditorGetReadOnly(xui_widget w)
{
	curve_editor_data_t* d = getData(w);
	return d ? d->readOnly : 0;
}
#endif
