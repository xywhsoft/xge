#ifndef XUI_RING_H
#define XUI_RING_H

#include "xui_leaf.h"

#define XUI_RING_TAU 6.2831853071795864769f

/* Angles are clockwise from the top. The stroke stays inside the shorter side. */
static inline int xuiRingPaint(xui_draw_context draw, xui_rect_t bounds, float width,
	float angle, float rate, bool clockwise, bool roundCap, bool pie, uint32_t track, uint32_t fill)
{
	float outer = fminf(bounds.fW, bounds.fH) * 0.5f;
	if (outer <= 0) return XUI_OK;
	float x = bounds.fX + bounds.fW * 0.5f, y = bounds.fY + bounds.fH * 0.5f;
	width = fminf(width, outer * 0.9f);
	float radius = outer - width * 0.5f;
	int rc = XUI_OK;
	if ((track & 255u) && (rate < 1 || (fill & 255u) != 255)) {
		rc = pie ? xuiInternalDrawCircleFill(draw, x, y, outer, track)
			: xuiInternalDrawCircleStroke(draw, x, y, radius, width, track);
	}
	if (rc != XUI_OK || rate <= 0 || !(fill & 255u)) return rc;
	if (rate >= 1) return pie ? xuiInternalDrawCircleFill(draw, x, y, outer, fill)
		: xuiInternalDrawCircleStroke(draw, x, y, radius, width, fill);

	float sweep = XUI_RING_TAU * rate;
	float start = fmodf(angle, XUI_RING_TAU) - XUI_RING_TAU * 0.25f;
	if (!clockwise) start -= sweep;
	if (pie) return xuiInternalDrawPie(draw, x, y, outer, start, sweep, fill);
	if (!roundCap) return xuiInternalDrawArc(draw, x, y, radius, start, sweep, width, fill);

	/* Two outward half-disks meet the stroke at the radial cuts. Full disks
	 * would double-blend translucent endpoints. A very short arc is one dot. */
	float half = width * 0.5f;
	float trim = asinf(half / radius);
	if (sweep <= 2 * trim) {
		float mid = start + sweep * 0.5f;
		return xuiInternalDrawCircleFill(draw, x + radius * cosf(mid), y + radius * sinf(mid),
			radius * sinf(sweep * 0.5f), fill);
	}
	float a = start + trim, b = start + sweep - trim;
	rc = xuiInternalDrawArc(draw, x, y, radius, a, b - a, width, fill);
	if (rc == XUI_OK) rc = xuiInternalDrawPie(draw, x + radius * cosf(a), y + radius * sinf(a),
		half, a - XUI_RING_TAU * 0.5f, XUI_RING_TAU * 0.5f, fill);
	if (rc == XUI_OK) rc = xuiInternalDrawPie(draw, x + radius * cosf(b), y + radius * sinf(b),
		half, b, XUI_RING_TAU * 0.5f, fill);
	return rc;
}

#endif
