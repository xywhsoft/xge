/* Plot geometry is shared by painting, hit testing and numeric editing. */
static xui_rect_t plotRect(xui_widget w)
{
	xui_rect_t r = xuiWidgetGetContentRect(w);
	int left = r.fW >= 170 ? 46 : 10;
	int bottom = r.fH >= 96 ? 28 : 10;
	r.fX += left;
	r.fY += 12;
	r.fW -= left + 18;
	r.fH -= bottom + 12;
	if (r.fW < 0) r.fW = 0;
	if (r.fH < 0) r.fH = 0;
	return r;
}

XUI_API xui_rect_t xuiCurveEditorGetPlotRect(xui_widget w)
{
	return getData(w) ? plotRect(w) : (xui_rect_t){0};
}

static double timeSpan(xui_curve_view_t view)
{
	return (double)view.fTimeMax - view.fTimeMin;
}

static double valueSpan(xui_curve_view_t view)
{
	return (double)view.fValueMax - view.fValueMin;
}

static double screenX(xui_curve_view_t view, xui_rect_t r, double time)
{
	return r.fX + (time - view.fTimeMin) / timeSpan(view) * r.fW;
}

static double screenY(xui_curve_view_t view, xui_rect_t r, double value)
{
	return r.fY + (view.fValueMax - value) / valueSpan(view) * r.fH;
}

static xui_vec2_t keyPoint(xui_curve_view_t view, xui_rect_t r, xui_curve_key_t key)
{
	return (xui_vec2_t){finiteFloat(screenX(view, r, key.fTime)), finiteFloat(screenY(view, r, key.fValue))};
}

static bool handlePoint(curve_editor_data_t* d, xui_rect_t r, int side, xui_vec2_t* out)
{
	int i = d->selected;
	if (d->mode != XUI_CURVE_HERMITE || i < 0 || i + side < 0 || i + side >= d->count ||
		d->readOnly || !r.fW || !r.fH) return false;
	xui_curve_key_t k = d->keys[i];
	xui_vec2_t p = keyPoint(d->view, r, k);
	if (p.fX < r.fX || p.fX > r.fX + r.fW || p.fY < r.fY || p.fY > r.fY + r.fH) return false;
	double m = side < 0 ? k.fInTangent : k.fOutTangent;
	double slope = -m * timeSpan(d->view) * r.fH / (valueSpan(d->view) * r.fW);
	double dx = fmin(68 / hypot(1, slope),
		fabs(screenX(d->view, r, d->keys[i+side].fTime) - p.fX) * 0.44);
	if (slope != 0) dx = fmin(dx, (side * slope < 0 ? p.fY - r.fY : r.fY + r.fH - p.fY) / fabs(slope));
	out->fX = (float)(p.fX + side * dx);
	out->fY = (float)(p.fY + side * dx * slope);
	return hypot(dx, dx * slope) >= 10;
}

static void ticks(curve_ticks_t* out, double min, double max, int pixels, int spacing)
{
	double raw = (max - min) * spacing / pixels;
	double base = pow(10, floor(log10(raw)));
	double step = base * (raw <= base ? 1 : raw <= 2*base ? 2 : raw <= 5*base ? 5 : 10);
	double first = ceil(min / step);
	out->count = 0;
	for (int i = 0; i < 64; ++i) {
		double value = (first + i) * step;
		if (value > max + step * 1e-7) break;
		out->position[i] = (float)((value - min) * pixels / (max - min));
		snprintf(out->label[i], sizeof(out->label[i]), "%.5g", value == 0 ? 0 : value);
		++out->count;
	}
}

static int grid(xui_draw_context draw, curve_editor_data_t* d, xui_font font)
{
	xui_rect_t r = d->plot;
	for (int axis = 0; axis < 2; ++axis) {
		curve_ticks_t* list = axis ? &d->values : &d->times;
		for (int i = 0; i < list->count; ++i) {
			int offset = (int)roundf(list->position[i]);
			int x = axis ? r.fX : r.fX + offset;
			int y = axis ? r.fY + r.fH - offset : r.fY;
			xui_rect_t line = {x, y, axis ? r.fW + 1 : 1, axis ? 1 : r.fH + 1};
			int rc = xuiInternalDrawRectFill(draw, line, d->colors.iGrid);
			if (rc != XUI_OK) return rc;
			if (!font || (axis ? r.fW < 106 : r.fH < 56)) continue;
			xui_rect_t label = axis ? (xui_rect_t){x-43, y-10, 36, 20}
				: (xui_rect_t){x-24, y+r.fH+4, 48, 20};
			if (!axis && x > r.fX + r.fW - 10) {
				label.fX = x - 16;
				label.fW = 32;
			}
			xui_text_item_t item = xuiLeafText(font, list->label[i]);
			rc = xuiInternalDrawText(draw, &item, label, d->colors.iText, XUI_TEXT_CLIP |
				XUI_TEXT_ALIGN_MIDDLE | (axis ? XUI_TEXT_ALIGN_RIGHT : XUI_TEXT_ALIGN_CENTER));
			if (rc != XUI_OK) return rc;
		}
	}
	return XUI_OK;
}

static void releaseSpans(curve_editor_data_t* d)
{
	for (int i = 0; i < d->spanCapacity; ++i)
		if (d->segments[i].points) xrtFree(d->segments[i].points);
	if (d->segments) xrtFree(d->segments);
	d->segments = NULL;
	d->spanCount = d->spanCapacity = 0;
}

static int preparePlot(curve_editor_data_t* d, xui_rect_t r, float scale, int first, int last)
{
	bool dirty = d->viewDirty || d->scale != scale || memcmp(&r, &d->plot, sizeof(r));
	int count = d->mode == XUI_CURVE_HERMITE && last > first ? last - first : 0;
	if (dirty) {
		ticks(&d->times, d->view.fTimeMin, d->view.fTimeMax, r.fW, 54);
		ticks(&d->values, d->view.fValueMin, d->view.fValueMax, r.fH, 30);
	}
	if (count < d->spanCapacity / 4 || !count) releaseSpans(d);
	if (d->spanCapacity < count) {
		if ((size_t)count > SIZE_MAX / sizeof(*d->segments)) return XUI_ERROR_LIMIT_EXCEEDED;
		curve_segment_t* spans = xrtRealloc(d->segments, (size_t)count * sizeof(*spans));
		if (!spans) return XUI_ERROR_OUT_OF_MEMORY;
		memset(spans + d->spanCapacity, 0, (size_t)(count - d->spanCapacity) * sizeof(*spans));
		d->segments = spans;
		d->spanCapacity = count;
	}
	if (dirty || first != d->first || count != d->spanCount)
		for (int i = 0; i < count; ++i) d->segments[i].count = 0;
	d->first = first;
	d->spanCount = count;
	d->plot = r;
	d->scale = scale;
	d->viewDirty = false;
	return XUI_OK;
}

/* Uniform time spacing makes a cubic's two inner ordinates sufficient for
 * de Casteljau subdivision. Test both so a symmetric S is never a straight chord. */
static int appendPoint(curve_segment_t* span, double x, double y)
{
	if (span->count == span->capacity) {
		int cap = span->capacity ? span->capacity * 2 : 8;
		xui_vec2_t* points = xrtRealloc(span->points, (size_t)cap * sizeof(*points));
		if (!points) return XUI_ERROR_OUT_OF_MEMORY;
		span->points = points;
		span->capacity = cap;
	}
	span->points[span->count++] = (xui_vec2_t){(float)x, finiteFloat(y)};
	return XUI_OK;
}

static int subdivide(curve_segment_t* span, const curve_editor_data_t* d, int depth,
	double x0, double x1, double a, double b, double c, double e)
{
	double top = d->plot.fY - 40, bottom = d->plot.fY + d->plot.fH + 40;
	double error = fmax(fabs(3*b - 2*a - e), fabs(3*c - a - 2*e)) / 3;
	if (depth == 0 || error * d->scale <= 0.5 ||
		fmax(fmax(a,b), fmax(c,e)) < top || fmin(fmin(a,b), fmin(c,e)) > bottom)
		return appendPoint(span, x1, e);
	double middle = (a + 3*b + 3*c + e) / 8, x = (x0 + x1) * 0.5;
	int rc = subdivide(span, d, depth-1, x0, x, a, (a+b)/2, (a+2*b+c)/4, middle);
	if (rc != XUI_OK) return rc;
	return subdivide(span, d, depth-1, x, x1, middle, (b+2*c+e)/4, (c+e)/2, e);
}

static double derivative(const xui_curve_key_t* a, const xui_curve_key_t* b, double t)
{
	double span = (double)b->fTime - a->fTime, u = (t - a->fTime) / span;
	return 6*u*(1-u)*((double)b->fValue - a->fValue) / span +
		(3*u*u - 4*u + 1)*a->fOutTangent + (3*u*u - 2*u)*b->fInTangent;
}

static int tessellate(curve_editor_data_t* d, curve_segment_t* span, int i, double t0, double t1)
{
	const xui_curve_key_t *a = d->keys+i, *b = a+1;
	double x0 = screenX(d->view, d->plot, t0), x1 = screenX(d->view, d->plot, t1);
	double y0 = screenY(d->view, d->plot, sampleSpan(a, b, t0, d->mode));
	double y1 = screenY(d->view, d->plot, sampleSpan(a, b, t1, d->mode));
	double dt = (t1-t0) * d->plot.fH / (3 * valueSpan(d->view));
	int rc = appendPoint(span, x0, y0);
	if (rc == XUI_OK) rc = subdivide(span, d, 9, x0, x1, y0,
		y0 - derivative(a, b, t0) * dt, y1 + derivative(a, b, t1) * dt, y1);
	if (rc != XUI_OK) span->count = 0;
	return rc;
}

/* Stream one connected, antialiased stroke. Adjacent spans share a cross
 * section; translucent bends need neither overlapping lines nor join disks. */
typedef struct curve_stroke_t {
	xui_draw_context draw;
	xui_mesh_vertex_t vertices[16 * 4];
	uint32_t indices[15 * 18];
	int count;
	float half, fringe;
	uint32_t color;
	xui_vec2_t point, normal;
	bool started, moving;
} curve_stroke_t;

static int flushStroke(curve_stroke_t* s)
{
	if (s->count < 2) return XUI_OK;
	int rc = xuiInternalDrawMeshTriangles(s->draw, s->vertices, s->count * 4,
		s->indices, (s->count - 1) * 18, 0);
	memcpy(s->vertices, s->vertices + (s->count - 1)*4, sizeof(s->vertices[0]) * 4);
	s->count = 1;
	return rc;
}

static int section(curve_stroke_t* s, xui_vec2_t normal)
{
	uint32_t base = (uint32_t)s->count * 4;
	float distance[4] = {-s->half-s->fringe, -s->half, s->half, s->half+s->fringe};
	for (int i = 0; i < 4; ++i) {
		s->vertices[base+i] = (xui_mesh_vertex_t){s->point.fX + normal.fX*distance[i],
			s->point.fY + normal.fY*distance[i], (i == 0 || i == 3) ? 0 : s->color};
		if (base && i < 3) {
			uint32_t k = base + i;
			uint32_t tri[] = {k-4,k,k-3, k-3,k,k+1};
			memcpy(s->indices + 18*(s->count-1) + i*6, tri, sizeof(tri));
		}
	}
	return ++s->count == 16 ? flushStroke(s) : XUI_OK;
}

static int lineTo(curve_stroke_t* s, double x, double y)
{
	xui_vec2_t p = {(float)x, (float)fmax(-1e7, fmin(1e7, y))};
	if (!s->started) {
		s->started = true;
		s->point = p;
		return XUI_OK;
	}
	float dx = p.fX - s->point.fX, dy = p.fY - s->point.fY;
	float length = hypotf(dx, dy);
	if (length < 0.0001f) return XUI_OK;
	xui_vec2_t n = {-dy/length, dx/length}, m = n;
	if (s->moving) {
		float dot = n.fX*s->normal.fX + n.fY*s->normal.fY;
		float factor = 1.0f / fmaxf(0.5f, 1 + dot);
		m = (xui_vec2_t){(n.fX+s->normal.fX)*factor, (n.fY+s->normal.fY)*factor};
	}
	int rc = section(s, m);
	s->point = p;
	s->normal = n;
	s->moving = true;
	return rc;
}

static int drawCurve(xui_draw_context draw, curve_editor_data_t* d, int first, int last)
{
	if (!d->count) return XUI_OK;
	xui_curve_view_t v = d->view;
	xui_rect_t r = d->plot;
	float aa = 1.0f / d->scale;
	curve_stroke_t s = {.draw = draw, .half = fmaxf(0, (d->width - aa)*0.5f),
		.fringe = aa, .color = d->colors.iCurve};
	int rc = XUI_OK;
	if (d->keys[0].fTime >= v.fTimeMin) {
		double y = screenY(v, r, d->keys[0].fValue);
		lineTo(&s, r.fX, y);
		rc = lineTo(&s, screenX(v, r, fmin(v.fTimeMax, d->keys[0].fTime)), y);
	}
	for (int i = first; rc == XUI_OK && i < last; ++i) {
		const xui_curve_key_t *a = d->keys+i, *b = a+1;
		double t0 = fmax(a->fTime, v.fTimeMin), t1 = fmin(b->fTime, v.fTimeMax);
		if (t0 >= t1) continue;
		if (d->mode == XUI_CURVE_HERMITE) {
			curve_segment_t* span = d->segments + (i-first);
			if (!span->count) rc = tessellate(d, span, i, t0, t1);
			for (int j = 0; rc == XUI_OK && j < span->count; ++j)
				rc = lineTo(&s, span->points[j].fX, span->points[j].fY);
		} else {
			rc = lineTo(&s, screenX(v,r,t0), screenY(v,r,sampleSpan(a,b,t0,d->mode)));
			if (rc == XUI_OK) rc = lineTo(&s, screenX(v,r,t1), screenY(v,r,sampleSpan(a,b,t1,d->mode)));
			if (rc == XUI_OK && d->mode == XUI_CURVE_STEP && t1 == b->fTime)
				rc = lineTo(&s, screenX(v,r,t1), screenY(v,r,b->fValue));
		}
	}
	xui_curve_key_t end = d->keys[d->count-1];
	if (rc == XUI_OK && end.fTime <= v.fTimeMax) {
		double y = screenY(v, r, end.fValue);
		rc = lineTo(&s, screenX(v,r,fmax(v.fTimeMin,end.fTime)), y);
		if (rc == XUI_OK) rc = lineTo(&s, r.fX+r.fW, y);
	}
	if (rc == XUI_OK && s.moving) rc = section(&s, s.normal);
	return rc == XUI_OK ? flushStroke(&s) : rc;
}

static int overlay(xui_draw_context draw, curve_editor_data_t* d, int first, int last)
{
	xui_rect_t r = d->plot;
	int rc = XUI_OK;
	if (d->cursorVisible && d->cursor >= d->view.fTimeMin && d->cursor <= d->view.fTimeMax) {
		int x = (int)round(screenX(d->view, r, d->cursor));
		rc = xuiInternalDrawRectFill(draw, (xui_rect_t){x,r.fY,1,r.fH}, d->colors.iCursor);
	}
	for (int side = -1; rc == XUI_OK && side <= 1; side += 2) {
		xui_vec2_t handle;
		if (!handlePoint(d, r, side, &handle)) continue;
		xui_vec2_t p = keyPoint(d->view, r, d->keys[d->selected]);
		rc = xuiInternalDrawLine(draw, p.fX, p.fY, handle.fX, handle.fY, 1, d->colors.iTangent);
		if (rc == XUI_OK) rc = xuiInternalDrawCircleFill(draw, handle.fX, handle.fY, 3.4f, d->colors.iTangent);
		if (rc == XUI_OK) rc = xuiInternalDrawCircleFill(draw, handle.fX, handle.fY, 1.7f, d->colors.iBackground);
	}
	for (int i = first; rc == XUI_OK && i <= last; ++i) {
		xui_vec2_t p = keyPoint(d->view, r, d->keys[i]);
		float x = p.fX, y = p.fY;
		if (x < r.fX || x > r.fX+r.fW || y < r.fY || y > r.fY+r.fH) continue;
		bool selected = i == d->selected;
		float sz = selected ? 6 : 5;
		if (selected) {
			rc = xuiInternalDrawCircleFill(draw, x, y, 9, (d->colors.iSelected & ~255u) | 42u);
			if (rc != XUI_OK) return rc;
		}
		uint32_t color = selected ? d->colors.iSelected : d->colors.iKey;
		xui_mesh_vertex_t diamond[] = {{x,y-sz,color},{x+sz,y,color},{x,y+sz,color},{x-sz,y,color}};
		static const uint32_t indices[] = {0,1,2,2,3,0};
		rc = xuiInternalDrawMeshTriangles(draw, diamond, 4, indices, 6, 0);
		if (rc == XUI_OK && !selected)
			rc = xuiInternalDrawCircleFill(draw, x, y, 2, d->colors.iBackground);
	}
	return rc;
}

static int paint(xui_widget w, xui_draw_context draw, uint32_t state, void* user)
{
	(void)state; (void)user;
	curve_editor_data_t* d = getData(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	xui_rect_t area = xuiWidgetGetContentRect(w), r = plotRect(w);
	int rc = xuiInternalDrawBox(draw, area, xuiInternalStyleRadius(w, "curve.editor.radius", d->radius),
		d->colors.iBackground, 1, xuiGetFocusWidget(w->pContext) == w ? d->colors.iSelected : d->colors.iBorder);
	if (rc != XUI_OK || r.fW <= 0 || r.fH <= 0) return rc;
	int first = lowerBound(d, d->view.fTimeMin);
	if (first) --first;
	int last = lowerBound(d, d->view.fTimeMax);
	if (last == d->count) --last;
	rc = preparePlot(d, r, xuiGetRenderScale(w->pContext), first, last);
	if (rc != XUI_OK) return rc;
	rc = grid(draw, d, xuiLeafFont(w, d->font));
	if (rc != XUI_OK) return rc;
	xui_rect_t old;
	int clipped;
	rc = xuiInternalDrawClipGet(draw, &old, &clipped);
	if (rc != XUI_OK) return rc;
	int left = r.fX-1, top = r.fY-1, right = r.fX+r.fW+2, bottom = r.fY+r.fH+2;
	if (clipped) {
		if (old.fX > left) left = old.fX;
		if (old.fY > top) top = old.fY;
		if (old.fX+old.fW < right) right = old.fX+old.fW;
		if (old.fY+old.fH < bottom) bottom = old.fY+old.fH;
	}
	if (right <= left || bottom <= top) return XUI_OK;
	rc = xuiInternalDrawClipSet(draw, (xui_rect_t){left,top,right-left,bottom-top});
	if (rc != XUI_OK) return rc;
	rc = drawCurve(draw, d, first, last);
	int restore = clipped ? xuiInternalDrawClipSet(draw, old) : xuiInternalDrawClipClear(draw);
	if (rc != XUI_OK || restore != XUI_OK) return rc != XUI_OK ? rc : restore;
	return overlay(draw, d, first, last);
}
