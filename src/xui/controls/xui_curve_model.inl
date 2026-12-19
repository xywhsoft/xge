/* Scalar editing state. Runtime particle definitions never own editor memory. */
static bool viewValid(xui_curve_view_t v)
{
	return isfinite(v.fTimeMin) && isfinite(v.fTimeMax) && v.fTimeMin < v.fTimeMax &&
		isfinite(v.fValueMin) && isfinite(v.fValueMax) && v.fValueMin < v.fValueMax;
}

static int lowerBound(const curve_editor_data_t* d, double time)
{
	int lo = 0, hi = d->count;
	while (lo < hi) {
		int mid = lo + (hi - lo) / 2;
		if (d->keys[mid].fTime < time) lo = mid + 1;
		else hi = mid;
	}
	return lo;
}

static int indexOf(const curve_editor_data_t* d, uint64_t id)
{
	if (!id) return -1;
	if (d->selected >= 0 && d->keys[d->selected].iId == id) return d->selected;
	for (int i = 0; i < d->count; ++i) if (d->keys[i].iId == id) return i;
	return -1;
}

static bool fits(const xui_curve_key_t* k, xui_curve_view_t bounds, int preset)
{
	return isfinite(k->fInTangent) && isfinite(k->fOutTangent) &&
		k->fTime >= bounds.fTimeMin && k->fTime <= bounds.fTimeMax &&
		k->fValue >= bounds.fValueMin && k->fValue <= bounds.fValueMax &&
		(!preset || (k->fTime >= 0 && k->fTime <= 1));
}

static bool fitsCount(int count, int maxKeys, int preset)
{
	return (!maxKeys || count <= maxKeys) && (!preset || count <= 8);
}

static float finiteFloat(double v)
{
	return (float)fmax(-FLT_MAX, fmin(FLT_MAX, v));
}

/* Use dy/dt, including the segment duration for both Hermite tangents. */
static double sampleSpan(const xui_curve_key_t* a, const xui_curve_key_t* b, double t, int mode)
{
	if (mode == XUI_CURVE_STEP) return a->fValue;
	double dt = (double)b->fTime - a->fTime, u = (t - a->fTime) / dt;
	if (mode == XUI_CURVE_LINEAR) return (1 - u) * a->fValue + u * b->fValue;
	double u2 = u*u, u3 = u*u2;
	return (2*u3 - 3*u2 + 1) * a->fValue + (u3 - 2*u2 + u) * dt * a->fOutTangent +
		(-2*u3 + 3*u2) * b->fValue + (u3 - u2) * dt * b->fInTangent;
}

XUI_API float xuiCurveEditorEvaluate(xui_widget w, float time, float fallback)
{
	curve_editor_data_t* d = getData(w);
	if (!d || !d->count || !isfinite(time)) return fallback;
	int i = lowerBound(d, time);
	if (i == d->count) return d->keys[i-1].fValue;
	if (!i || d->keys[i].fTime == time) return d->keys[i].fValue;
	return finiteFloat(sampleSpan(&d->keys[i-1], &d->keys[i], time, d->mode));
}

static int compareId(const void* a, const void* b)
{
	uint64_t x = *(const uint64_t*)a, y = *(const uint64_t*)b;
	return (x > y) - (x < y);
}

/* Allocate and validate the whole replacement before disturbing selection. */
static int importKeys(curve_editor_data_t* d, const xui_curve_key_t* keys, int count)
{
	if (count < 0 || (count && !keys)) return XUI_ERROR_INVALID_ARGUMENT;
	if (!fitsCount(count, d->limits.iMaxKeys, d->preset) || (size_t)count > SIZE_MAX / sizeof(*keys))
		return XUI_ERROR_LIMIT_EXCEEDED;
	for (int i = 0; i < count; ++i)
		if (!fits(keys + i, d->limits.tBounds, d->preset) ||
			(i && keys[i].fTime <= keys[i-1].fTime)) return XUI_ERROR_INVALID_ARGUMENT;
	xui_curve_key_t* copy = count ? xrtMalloc(sizeof(*copy) * (size_t)count) : NULL;
	if (count && !copy) return XUI_ERROR_OUT_OF_MEMORY;
	uint64_t next = d->nextId;
	if (count) {
		uint64_t* ids = xrtMalloc(sizeof(*ids) * (size_t)count);
		if (!ids) { xrtFree(copy); return XUI_ERROR_OUT_OF_MEMORY; }
		int used = 0;
		for (int i = 0; i < count; ++i) if (keys[i].iId) ids[used++] = keys[i].iId;
		qsort(ids, used, sizeof(*ids), compareId);
		for (int i = 1; i < used; ++i) {
			if (ids[i-1] == ids[i]) {
				xrtFree(ids);
				xrtFree(copy);
				return XUI_ERROR_INVALID_ARGUMENT;
			}
		}
		for (int i = 0; i < count; ++i) {
			copy[i] = keys[i];
			if (!copy[i].iId) {
				do { ++next; } while (!next || bsearch(&next, ids, used, sizeof(*ids), compareId));
				copy[i].iId = next;
			}
		}
		xrtFree(ids);
	}
	uint64_t selection = d->selected < 0 ? 0 : d->keys[d->selected].iId;
	if (d->keys) xrtFree(d->keys);
	d->keys = copy;
	d->count = d->capacity = count;
	d->nextId = next;
	d->selected = -1;
	d->selected = indexOf(d, selection);
	d->viewDirty = true;
	return XUI_OK;
}

XUI_API int xuiCurveEditorSetKeys(xui_widget w, const xui_curve_key_t* keys, int count)
{
	curve_editor_data_t* d = getData(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	if (d->drag) return XUI_ERROR_BUSY;
	int rc = importKeys(d, keys, count);
	return rc == XUI_OK ? xuiLeafDirty(w) : rc;
}

XUI_API int xuiCurveEditorGetKeyCount(xui_widget w)
{
	curve_editor_data_t* d = getData(w);
	return d ? d->count : 0;
}

XUI_API int xuiCurveEditorCopyKeys(xui_widget w, xui_curve_key_t* keys, int capacity, int* count)
{
	curve_editor_data_t* d = getData(w);
	if (!d || capacity < 0 || (!keys && (capacity || !count))) return XUI_ERROR_INVALID_ARGUMENT;
	if (count) *count = d->count;
	if (!keys) return XUI_OK;
	if (capacity < d->count) return XUI_ERROR_BUFFER_TOO_SMALL;
	if (d->count) memcpy(keys, d->keys, sizeof(*keys) * (size_t)d->count);
	return XUI_OK;
}

XUI_API int xuiCurveEditorGetKey(xui_widget w, uint64_t id, xui_curve_key_t* key)
{
	curve_editor_data_t* d = getData(w);
	if (!d || !key || !id) return XUI_ERROR_INVALID_ARGUMENT;
	int i = indexOf(d, id);
	if (i < 0) return XUI_ERROR_NOT_FOUND;
	*key = d->keys[i];
	return XUI_OK;
}

XUI_API int xuiCurveEditorAddKey(xui_widget w, const xui_curve_key_t* key, uint64_t* id)
{
	curve_editor_data_t* d = getData(w);
	if (!d || !key || !fits(key, d->limits.tBounds, d->preset)) return XUI_ERROR_INVALID_ARGUMENT;
	if (d->drag) return XUI_ERROR_BUSY;
	if (d->count == INT_MAX || !fitsCount(d->count + 1, d->limits.iMaxKeys, d->preset))
		return XUI_ERROR_LIMIT_EXCEEDED;
	xui_curve_key_t k = *key;
	int i = lowerBound(d, k.fTime);
	if ((i < d->count && d->keys[i].fTime == k.fTime) || indexOf(d, k.iId) >= 0)
		return XUI_ERROR_INVALID_ARGUMENT;
	if (d->count == d->capacity) {
		int capacity = d->count > INT_MAX / 2 ? INT_MAX : (d->count ? d->count * 2 : 8);
		if ((size_t)capacity > SIZE_MAX / sizeof(k)) return XUI_ERROR_LIMIT_EXCEEDED;
		xui_curve_key_t* keys = xrtRealloc(d->keys, (size_t)capacity * sizeof(k));
		if (!keys) return XUI_ERROR_OUT_OF_MEMORY;
		d->keys = keys;
		d->capacity = capacity;
	}
	if (!k.iId) {
		do { k.iId = ++d->nextId; } while (!k.iId || indexOf(d, k.iId) >= 0);
	}
	memmove(d->keys + i + 1, d->keys + i, (size_t)(d->count - i) * sizeof(k));
	d->keys[i] = k;
	d->count++;
	if (d->selected >= i) d->selected++;
	d->viewDirty = true;
	if (id) *id = k.iId;
	return xuiLeafDirty(w);
}

XUI_API int xuiCurveEditorRemoveKey(xui_widget w, uint64_t id)
{
	curve_editor_data_t* d = getData(w);
	if (!d || !id) return XUI_ERROR_INVALID_ARGUMENT;
	if (d->drag) return XUI_ERROR_BUSY;
	int i = indexOf(d, id);
	if (i < 0) return XUI_ERROR_NOT_FOUND;
	memmove(d->keys + i, d->keys + i + 1, (size_t)(d->count - i - 1) * sizeof(*d->keys));
	d->count--;
	if (d->selected == i) d->selected = -1;
	else if (d->selected > i) d->selected--;
	d->viewDirty = true;
	return xuiLeafDirty(w);
}

static bool sameKey(xui_curve_key_t a, xui_curve_key_t b)
{
	return a.iId == b.iId && a.fTime == b.fTime && a.fValue == b.fValue &&
		a.fInTangent == b.fInTangent && a.fOutTangent == b.fOutTangent;
}

static int replaceKey(xui_widget w, curve_editor_data_t* d, int i, xui_curve_key_t k)
{
	if (sameKey(k, d->keys[i])) return XUI_OK;
	d->keys[i] = k;
	for (int j = i - 1; j <= i; ++j)
		if (j >= d->first && j - d->first < d->spanCount) d->segments[j - d->first].count = 0;
	return xuiLeafDirty(w);
}

XUI_API int xuiCurveEditorSetKey(xui_widget w, const xui_curve_key_t* key)
{
	curve_editor_data_t* d = getData(w);
	if (!d || !key || !key->iId || !fits(key, d->limits.tBounds, d->preset))
		return XUI_ERROR_INVALID_ARGUMENT;
	if (d->drag) return XUI_ERROR_BUSY;
	int i = indexOf(d, key->iId);
	if (i < 0) return XUI_ERROR_NOT_FOUND;
	if ((i && d->keys[i-1].fTime >= key->fTime) ||
		(i+1 < d->count && d->keys[i+1].fTime <= key->fTime)) return XUI_ERROR_INVALID_ARGUMENT;
	return replaceKey(w, d, i, *key);
}

XUI_API uint64_t xuiCurveEditorGetSelectedKey(xui_widget w)
{
	curve_editor_data_t* d = getData(w);
	return d && d->selected >= 0 ? d->keys[d->selected].iId : 0;
}

XUI_API int xuiCurveEditorSetSelectedKey(xui_widget w, uint64_t id)
{
	curve_editor_data_t* d = getData(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	if (d->drag) return XUI_ERROR_BUSY;
	int i = indexOf(d, id);
	if (id && i < 0) return XUI_ERROR_NOT_FOUND;
	if (i == d->selected) return XUI_OK;
	d->selected = i;
	return xuiLeafDirty(w);
}

static int setLimits(curve_editor_data_t* d, xui_curve_limits_t limits, int preset)
{
	if (!viewValid(limits.tBounds) || limits.iMaxKeys < 0 || (unsigned)preset > 1 ||
		(preset && (limits.tBounds.fTimeMax <= 0 || limits.tBounds.fTimeMin >= 1)))
		return XUI_ERROR_INVALID_ARGUMENT;
	if (d->drag) return XUI_ERROR_BUSY;
	if (!fitsCount(d->count, limits.iMaxKeys, preset)) return XUI_ERROR_LIMIT_EXCEEDED;
	for (int i = 0; i < d->count; ++i)
		if (!fits(d->keys + i, limits.tBounds, preset)) return XUI_ERROR_INVALID_ARGUMENT;
	d->limits = limits;
	d->preset = preset;
	return XUI_OK;
}

XUI_API int xuiCurveEditorSetLimits(xui_widget w, xui_curve_limits_t limits)
{
	curve_editor_data_t* d = getData(w);
	return d ? setLimits(d, limits, d->preset) : XUI_ERROR_INVALID_ARGUMENT;
}

XUI_API int xuiCurveEditorGetLimits(xui_widget w, xui_curve_limits_t* out)
{
	curve_editor_data_t* d = getData(w);
	if (!d || !out) return XUI_ERROR_INVALID_ARGUMENT;
	*out = d->limits;
	return XUI_OK;
}

XUI_API int xuiCurveEditorSetPreset(xui_widget w, int preset)
{
	curve_editor_data_t* d = getData(w);
	return d ? setLimits(d, d->limits, preset) : XUI_ERROR_INVALID_ARGUMENT;
}

XUI_API int xuiCurveEditorGetPreset(xui_widget w)
{
	curve_editor_data_t* d = getData(w);
	return d ? d->preset : 0;
}

XUI_API int xuiCurveEditorSetSnap(xui_widget w, float timeStep, float valueStep)
{
	curve_editor_data_t* d = getData(w);
	if (!d || !isfinite(timeStep) || timeStep < 0 || !isfinite(valueStep) || valueStep < 0)
		return XUI_ERROR_INVALID_ARGUMENT;
	d->timeStep = timeStep;
	d->valueStep = valueStep;
	return XUI_OK;
}

XUI_API int xuiCurveEditorGetSnap(xui_widget w, float* timeStep, float* valueStep)
{
	curve_editor_data_t* d = getData(w);
	if (!d || (!timeStep && !valueStep)) return XUI_ERROR_INVALID_ARGUMENT;
	if (timeStep) *timeStep = d->timeStep;
	if (valueStep) *valueStep = d->valueStep;
	return XUI_OK;
}

XUI_API int xuiCurveEditorSetInterpolation(xui_widget w, int mode)
{
	curve_editor_data_t* d = getData(w);
	if (!d || (unsigned)mode > XUI_CURVE_HERMITE) return XUI_ERROR_INVALID_ARGUMENT;
	if (d->drag) return XUI_ERROR_BUSY;
	if (mode == d->mode) return XUI_OK;
	d->mode = mode;
	d->viewDirty = true;
	return xuiLeafDirty(w);
}

XUI_API int xuiCurveEditorGetInterpolation(xui_widget w)
{
	curve_editor_data_t* d = getData(w);
	return d ? d->mode : 0;
}

static int changeView(xui_widget w, curve_editor_data_t* d, xui_curve_view_t view)
{
	if (!viewValid(view)) return XUI_ERROR_INVALID_ARGUMENT;
	if (view.fTimeMin == d->view.fTimeMin && view.fTimeMax == d->view.fTimeMax &&
		view.fValueMin == d->view.fValueMin && view.fValueMax == d->view.fValueMax) return XUI_OK;
	d->view = view;
	d->viewDirty = true;
	return xuiLeafDirty(w);
}

XUI_API int xuiCurveEditorSetView(xui_widget w, xui_curve_view_t view)
{
	curve_editor_data_t* d = getData(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	if (d->drag) return XUI_ERROR_BUSY;
	return changeView(w, d, view);
}

XUI_API int xuiCurveEditorGetView(xui_widget w, xui_curve_view_t* view)
{
	curve_editor_data_t* d = getData(w);
	if (!d || !view) return XUI_ERROR_INVALID_ARGUMENT;
	*view = d->view;
	return XUI_OK;
}

static void padRange(double a, double b, float* lo, float* hi)
{
	double margin = a == b ? fmax(0.5, fabs(a)*0.05) : (b-a)*0.06;
	*lo = finiteFloat(a - margin);
	*hi = finiteFloat(b + margin);
}

XUI_API int xuiCurveEditorFitView(xui_widget w)
{
	curve_editor_data_t* d = getData(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	if (!d->count) return xuiCurveEditorSetView(w, (xui_curve_view_t){0, 1, 0, 1});
	double lo = d->keys[0].fValue, hi = lo;
	for (int i = 1; i < d->count; ++i) {
		const xui_curve_key_t* a = &d->keys[i-1];
		const xui_curve_key_t* b = &d->keys[i];
		lo = fmin(lo, b->fValue);
		hi = fmax(hi, b->fValue);
		if (d->mode != XUI_CURVE_HERMITE) continue;
		/* Include interior extrema, even when the endpoints are level. */
		double dt = (double)b->fTime - a->fTime, diff = (double)b->fValue - a->fValue;
		double m0 = dt * a->fOutTangent, m1 = dt * b->fInTangent;
		double A = 3 * (m0 + m1 - 2*diff), B = 2 * (3*diff - 2*m0 - m1);
		double disc = B*B - 4*A*m0;
		if (disc < 0 || (!A && !B)) continue;
		double q = -0.5 * (B + copysign(sqrt(disc), B));
		double roots[2] = {A ? q/A : -m0/B, q ? m0/q : 0};
		for (int j = 0; j < 2; ++j) if (roots[j] > 0 && roots[j] < 1) {
			double value = sampleSpan(a, b, a->fTime + dt * roots[j], d->mode);
			lo = fmin(lo, value);
			hi = fmax(hi, value);
		}
	}
	xui_curve_view_t v;
	padRange(d->keys[0].fTime, d->keys[d->count-1].fTime, &v.fTimeMin, &v.fTimeMax);
	padRange(lo, hi, &v.fValueMin, &v.fValueMax);
	return xuiCurveEditorSetView(w, v);
}

XUI_API int xuiCurveEditorSetCursorTime(xui_widget w, float time)
{
	curve_editor_data_t* d = getData(w);
	if (!d || !isfinite(time)) return XUI_ERROR_INVALID_ARGUMENT;
	if (d->cursorVisible && d->cursor == time) return XUI_OK;
	d->cursor = time;
	d->cursorVisible = 1;
	return xuiLeafDirty(w);
}

XUI_API float xuiCurveEditorGetCursorTime(xui_widget w)
{
	curve_editor_data_t* d = getData(w);
	return d ? d->cursor : 0;
}

XUI_API int xuiCurveEditorSetColors(xui_widget w, const xui_curve_colors_t* colors)
{
	curve_editor_data_t* d = getData(w);
	if (!d || !colors) return XUI_ERROR_INVALID_ARGUMENT;
	if (!memcmp(&d->colors, colors, sizeof(*colors))) return XUI_OK;
	d->colors = *colors;
	return xuiLeafDirty(w);
}

XUI_API int xuiCurveEditorGetColors(xui_widget w, xui_curve_colors_t* colors)
{
	curve_editor_data_t* d = getData(w);
	if (!d || !colors) return XUI_ERROR_INVALID_ARGUMENT;
	*colors = d->colors;
	return XUI_OK;
}

XUI_API int xuiCurveEditorSetFont(xui_widget w, xui_font font)
{
	curve_editor_data_t* d = getData(w);
	return xuiLeafSetFont(w, d ? &d->font : NULL, font);
}

XUI_API xui_font xuiCurveEditorGetFont(xui_widget w)
{
	curve_editor_data_t* d = getData(w);
	return d ? d->font : NULL;
}

XUI_API int xuiCurveEditorSetRadius(xui_widget widget, float value)
{
	curve_editor_data_t* d = getData(widget);
	if (!d || !(xuiInternalRadiusValid(value))) return XUI_ERROR_INVALID_ARGUMENT;
	if (d->radius == value) return XUI_OK;
	int rc = xuiLeafDirty(widget);
	if (rc == XUI_OK) d->radius = value;
	return rc;
}

XUI_API float xuiCurveEditorGetRadius(xui_widget widget)
{
	curve_editor_data_t* d = getData(widget);
	return d ? d->radius : 0;
}

XUI_API int xuiCurveEditorSetLineWidth(xui_widget widget, float value)
{
	curve_editor_data_t* d = getData(widget);
	if (!d || !(isfinite(value) && value > 0 && value <= 64)) return XUI_ERROR_INVALID_ARGUMENT;
	if (d->width == value) return XUI_OK;
	int rc = xuiLeafDirty(widget);
	if (rc == XUI_OK) d->width = value;
	return rc;
}

XUI_API float xuiCurveEditorGetLineWidth(xui_widget widget)
{
	curve_editor_data_t* d = getData(widget);
	return d ? d->width : 0;
}

XUI_API int xuiCurveEditorSetCursorVisible(xui_widget widget, int value)
{
	curve_editor_data_t* d = getData(widget);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	if (d->cursorVisible == !!value) return XUI_OK;
	int rc = xuiLeafDirty(widget);
	if (rc == XUI_OK) d->cursorVisible = !!value;
	return rc;
}

XUI_API int xuiCurveEditorGetCursorVisible(xui_widget widget)
{
	curve_editor_data_t* d = getData(widget);
	return d ? d->cursorVisible : 0;
}

XUI_API int xuiCurveEditorSetLinkedTangents(xui_widget widget, int value)
{
	curve_editor_data_t* d = getData(widget);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	if (d->linked == !!value) return XUI_OK;
	int rc = xuiLeafDirty(widget);
	if (rc == XUI_OK) d->linked = !!value;
	return rc;
}

XUI_API int xuiCurveEditorGetLinkedTangents(xui_widget widget)
{
	curve_editor_data_t* d = getData(widget);
	return d ? d->linked : 0;
}

XUI_API int xuiCurveEditorSetOnEditOwned(xui_widget w, xui_curve_edit_proc callback,
	void* user, const xui_callback_owner_t* owner)
{
	curve_editor_data_t* d = getData(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t update = {0};
	int rc = xuiInternalCallbackUpdateBegin(w, &d->onEdit, callback != NULL, user, owner, &update);
	if (rc != XUI_OK) return rc;
	d->onEdit = callback;
	d->onEditUser = user;
	xuiInternalCallbackUpdatePublish(&update);
	return xuiInternalCallbackUpdateEnd(&update, XUI_OK);
}

XUI_API int xuiCurveEditorSetOnEdit(xui_widget w, xui_curve_edit_proc callback, void* user)
{
	return xuiCurveEditorSetOnEditOwned(w, callback, user, NULL);
}
