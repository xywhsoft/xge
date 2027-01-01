#include "xui_test_recorder.h"
#include "xui_control_pixel_test.h"

static xui_rect_t g_body;
static int g_body_count;
static xui_rect_t g_marker;
#define FOCUS_MARK XUI_COLOR_RGBA(54, 17, 92, 255)
#define TRACK_COLOR XUI_COLOR_RGBA(11, 22, 33, 255)

static int draw_rect(xui_test_hooks proxy, xui_draw_context draw, xui_rect_t rect, uint32_t color)
{
	if (color == FOCUS_MARK) g_marker = rect;
	if (color == TRACK_COLOR || color == TRACK_COLOR - 1) { g_body = rect; g_body_count++; }
	return XUI_OK;
}

static int focus_strokes;
static int draw_stroke(xui_test_hooks proxy, xui_draw_context draw, xui_rect_t rect, float width, uint32_t color)
{
	if (color == FOCUS_MARK && width > 0 && rect.fW && rect.fH) ++focus_strokes;
	return XUI_OK;
}

static void configure(xui_test_hooks proxy)
{
	proxy->drawRectFill = draw_rect;
	proxy->drawRectStroke = draw_stroke;
}

static void check_knob(xui_rect_t rect, float w, float h, float length, float origin,
	float rate, float knob, int vertical)
{
	float size = fminf(knob, fminf(w, h));
	float center = origin + length * (vertical ? 1 - rate : rate);
	float pos = fmaxf(0, fminf(center - size * 0.5f, (vertical ? h : w) - size));
	if (w <= 0 || h <= 0) pixel_rect(rect, 0, 0, 0, 0);
	else if (vertical) pixel_rect(rect, (w - size) * 0.5f, pos, size, size);
	else pixel_rect(rect, pos, (h - size) * 0.5f, size, size);
}

static void check_compact_drag(pixel_fixture_t* f, xui_widget widget, int range, int vertical)
{
	int orientation = vertical ? XUI_ORIENTATION_VERTICAL : XUI_ORIENTATION_HORIZONTAL;
	xui_rect_t rect = {range ? 120 : 20, 20, vertical ? 8 : 40, vertical ? 40 : 8};
	int startX = rect.fX + 4;
	int startY = rect.fY + (vertical ? 36 : 4);
	int midX = rect.fX + (vertical ? 4 : 20);
	int midY = rect.fY + (vertical ? 20 : 4);

	PIXEL_CHECK(xuiWidgetSetRect(widget, rect) == XUI_OK);
	if (range) {
		PIXEL_CHECK(xuiRangeSliderSetOrientation(widget, orientation) == XUI_OK);
		PIXEL_CHECK(xuiRangeSliderSetMetrics(widget, 4.0f, 50.0f) == XUI_OK);
		PIXEL_CHECK(xuiRangeSliderSetValues(widget, 0.0f, 1.0f) == XUI_OK);
	} else {
		PIXEL_CHECK(xuiSliderSetOrientation(widget, orientation) == XUI_OK);
		PIXEL_CHECK(xuiSliderSetMetrics(widget, 4.0f, 50.0f, 0.0f) == XUI_OK);
		PIXEL_CHECK(xuiSliderSetValue(widget, 0.0f) == XUI_OK);
	}
	PIXEL_CHECK(xuiLayout(f->context) == XUI_OK);
	PIXEL_CHECK(xuiInputPointerDown(f->context, startX, startY,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	PIXEL_CHECK(xuiGetPointerCapture(f->context) == widget);
	PIXEL_CHECK(xuiInputPointerMove(f->context, midX, midY, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	PIXEL_CHECK(xuiInputPointerUp(f->context, midX, midY, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	PIXEL_CHECK(xuiGetPointerCapture(f->context) == NULL);
	if (range) PIXEL_CHECK(xuiRangeSliderGetStart(widget) == 0.5f && xuiRangeSliderGetEnd(widget) == 1.0f);
	else PIXEL_CHECK(xuiSliderGetValue(widget) == 0.5f);
}

static float slider_value(xui_widget widget, int range)
{
	return range ? xuiRangeSliderGetStart(widget) : xuiSliderGetValue(widget);
}

static int slider_changes(xui_widget widget, int range)
{
	return range ? xuiRangeSliderGetChangeCount(widget) : xuiSliderGetChangeCount(widget);
}

static void set_unit_values(xui_widget widget, int range, float value)
{
	if (range) PIXEL_CHECK(xuiRangeSliderSetValues(widget, value, 0.8f) == XUI_OK);
	else PIXEL_CHECK(xuiSliderSetValue(widget, value) == XUI_OK);
}

static void left_down(xui_context context, int x, int y)
{
	PIXEL_CHECK(xuiInputPointerDown(context, x, y, XUI_POINTER_BUTTON_LEFT,
		XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(context) == XUI_OK);
}

static void left_up(xui_context context, int x, int y)
{
	PIXEL_CHECK(xuiInputPointerUp(context, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(context) == XUI_OK);
}

static void check_stationary_grabs(pixel_fixture_t* f, xui_widget widget, int range, int vertical)
{
	int orientation = vertical ? XUI_ORIENTATION_VERTICAL : XUI_ORIENTATION_HORIZONTAL;
	int x0 = range ? 200 : 20, y0 = 60;
	xui_rect_t knob;
	int i;

	PIXEL_CHECK(xuiWidgetSetRect(widget, (xui_rect_t){x0, y0,
		vertical ? 30 : 120, vertical ? 120 : 30}) == XUI_OK);
	if (range) {
		PIXEL_CHECK(xuiRangeSliderSetOrientation(widget, orientation) == XUI_OK);
		PIXEL_CHECK(xuiRangeSliderSetMetrics(widget, 4.5f, 14.5f) == XUI_OK);
	} else {
		PIXEL_CHECK(xuiSliderSetOrientation(widget, orientation) == XUI_OK);
		PIXEL_CHECK(xuiSliderSetMetrics(widget, 4.5f, 14.5f, 0.0f) == XUI_OK);
	}
	PIXEL_CHECK(xuiLayout(f->context) == XUI_OK);
	for (i = 0; i < 2; ++i) {
		float value = i == 0 ? 0.2f : nextafterf(0.2f, 1.0f);
		int x, y, changes;
		set_unit_values(widget, range, value);
		changes = slider_changes(widget, range);
		knob = range ? xuiRangeSliderGetStartKnobRect(widget) : xuiSliderGetKnobRect(widget);
		/* First hit the leading painted pixel, then test an interior float round trip. */
		x = x0 + knob.fX + ((vertical || i == 1) ? knob.fW / 2 : 0);
		y = y0 + knob.fY + ((!vertical || i == 1) ? knob.fH / 2 : 0);
		left_down(f->context, x, y);
		PIXEL_CHECK(xuiGetPointerCapture(f->context) == widget);
		PIXEL_CHECK(xuiInputPointerMove(f->context, x + vertical, y + !vertical,
			XUI_POINTER_BUTTON_LEFT) == XUI_OK);
		PIXEL_CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
		left_up(f->context, x + vertical, y + !vertical);
		PIXEL_CHECK(xuiGetPointerCapture(f->context) == NULL);
		PIXEL_CHECK(slider_value(widget, range) == value && slider_changes(widget, range) == changes);
	}
}

static void root_cancel(xui_widget widget, void* user)
{
	(void)widget;
	++*(int*)user;
}

typedef struct regrab_test_t {
	xui_context context;
	int x, y, calls;
} regrab_test_t;

static void regrab_on_change(xui_widget widget, float value, void* user)
{
	regrab_test_t* test = user;
	(void)value;
	if (++test->calls != 1) return;
	PIXEL_CHECK(xuiGetPointerCapture(test->context) == NULL);
	PIXEL_CHECK(xuiInputKeyDown(test->context, XUI_KEY_ESCAPE, 0) == XUI_OK);
	left_down(test->context, test->x, test->y);
	PIXEL_CHECK(xuiGetPointerCapture(test->context) == widget);
}

static void range_regrab_on_change(xui_widget widget, float start, float end, void* user)
{
	(void)end;
	regrab_on_change(widget, start, user);
}

static void check_gesture_routing(pixel_fixture_t* f, xui_widget widget, int range)
{
	const int left = XUI_POINTER_BUTTON_LEFT, right = XUI_POINTER_BUTTON_RIGHT;
	int x0 = range ? 200 : 20, y = 75, cancel_calls = 0, changes;
	regrab_test_t regrab = {f->context, x0 + 50, y, 0};
	xui_context context = f->context;

	PIXEL_CHECK(xuiWidgetSetRect(widget, (xui_rect_t){x0, 60, 120, 30}) == XUI_OK);
	if (range) PIXEL_CHECK(xuiRangeSliderSetOrientation(widget, XUI_ORIENTATION_HORIZONTAL) == XUI_OK);
	else PIXEL_CHECK(xuiSliderSetOrientation(widget, XUI_ORIENTATION_HORIZONTAL) == XUI_OK);
	PIXEL_CHECK(xuiLayout(context) == XUI_OK);
	set_unit_values(widget, range, 0.2f);
	PIXEL_CHECK(xuiWidgetSetCancelAction(f->root, root_cancel, &cancel_calls) == XUI_OK);
	PIXEL_CHECK(xuiSetFocusWidget(context, widget) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(context) == XUI_OK);
	PIXEL_CHECK(xuiInputKeyDown(context, XUI_KEY_ESCAPE, 0) == XUI_OK);
	PIXEL_CHECK(cancel_calls == 1);

	left_down(context, x0 + 28, y);
	PIXEL_CHECK(xuiInputPointerMove(context, x0 - 5, y, left) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(context) == XUI_OK);
	PIXEL_CHECK(slider_value(widget, range) == 0.0f);
	changes = slider_changes(widget, range);
	PIXEL_CHECK(xuiInputPointerDown(context, x0 + 40, y, right, left | right) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(context) == XUI_OK);
	PIXEL_CHECK(xuiInputPointerUp(context, x0 + 40, y, right, left) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(context) == XUI_OK);
	PIXEL_CHECK(slider_value(widget, range) == 0.0f && slider_changes(widget, range) == changes);
	PIXEL_CHECK(xuiGetPointerCapture(context) == widget);
	PIXEL_CHECK(xuiInputPointerMove(context, x0 + 42, y, left) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(context) == XUI_OK);
	PIXEL_CHECK(slider_value(widget, range) > 0.0f);
	PIXEL_CHECK(xuiInputKeyDown(context, XUI_KEY_ESCAPE, 0) == XUI_OK);
	PIXEL_CHECK(xuiGetPointerCapture(context) == NULL && cancel_calls == 1);
	left_up(context, x0 + 42, y);
	PIXEL_CHECK(xuiWidgetSetCancelAction(f->root, NULL, NULL) == XUI_OK);

	set_unit_values(widget, range, 0.2f);
	left_down(context, x0 + 28, y);
	changes = slider_changes(widget, range);
	PIXEL_CHECK(xuiInputPointerUp(context, x0 + 50, y, left, 0) == XUI_OK);
	PIXEL_CHECK(xuiSetPointerCapture(context, f->root) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(context) == XUI_OK);
	PIXEL_CHECK(slider_value(widget, range) == 0.2f && slider_changes(widget, range) == changes);
	PIXEL_CHECK(xuiGetPointerCapture(context) == f->root);
	PIXEL_CHECK(xuiReleasePointerCapture(context, f->root) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(context) == XUI_OK);

	set_unit_values(widget, range, 0.2f);
	left_down(context, x0 + 28, y);
	if (range) {
		float after_move;
		PIXEL_CHECK(xuiInputKeyDown(context, XUI_KEY_TAB, 0) == XUI_OK);
		PIXEL_CHECK(xuiRangeSliderGetActiveThumb(widget) == XUI_RANGE_SLIDER_THUMB_END);
		PIXEL_CHECK(xuiInputPointerMove(context, x0 + 50, y, left) == XUI_OK);
		PIXEL_CHECK(xuiDispatchPendingEvents(context) == XUI_OK);
		PIXEL_CHECK(xuiRangeSliderGetStart(widget) > 0.2f && xuiRangeSliderGetEnd(widget) == 0.8f);
		PIXEL_CHECK(xuiRangeSliderGetActiveThumb(widget) == XUI_RANGE_SLIDER_THUMB_END);
		after_move = xuiRangeSliderGetStart(widget);
		left_up(context, x0 + 54, y);
		PIXEL_CHECK(xuiRangeSliderGetStart(widget) > after_move && xuiRangeSliderGetEnd(widget) == 0.8f);
		set_unit_values(widget, range, 0.2f);
		left_down(context, x0 + 28, y);
		PIXEL_CHECK(xuiRangeSliderSetChange(widget, range_regrab_on_change, &regrab) == XUI_OK);
	} else {
		PIXEL_CHECK(xuiSliderSetChange(widget, regrab_on_change, &regrab) == XUI_OK);
	}
	left_up(context, regrab.x, regrab.y);
	PIXEL_CHECK(regrab.calls == 1);
	PIXEL_CHECK(xuiGetPointerCapture(context) == widget);
	if (range) PIXEL_CHECK(xuiRangeSliderSetChange(widget, NULL, NULL) == XUI_OK);
	else PIXEL_CHECK(xuiSliderSetChange(widget, NULL, NULL) == XUI_OK);
	left_up(context, regrab.x, regrab.y);
	PIXEL_CHECK(xuiGetPointerCapture(context) == NULL);
}

static void check_stale_capture_loss(pixel_fixture_t* f, xui_widget widget, int range)
{
	xui_event_t down = {0};
	down.iSize = sizeof(down);
	down.iType = XUI_EVENT_POINTER_DOWN;
	down.pTarget = widget;
	down.iPointerType = XUI_POINTER_TYPE_MOUSE;
	down.iButton = down.iButtons = XUI_POINTER_BUTTON_LEFT;
	down.fX = range ? 228 : 48;
	down.fY = 75;

	set_unit_values(widget, range, 0.2f);
	left_down(f->context, down.fX, down.fY);
	PIXEL_CHECK(xuiGetPointerCapture(f->context) == widget);
	/* Cancel queues capture loss; the new down dispatches before the old loss. */
	PIXEL_CHECK(xuiInputKeyDown(f->context, XUI_KEY_ESCAPE, 0) == XUI_OK);
	/* The queued blur also belongs to the previous grab. */
	PIXEL_CHECK(xuiSetFocusWidget(f->context, NULL) == XUI_OK);
	PIXEL_CHECK(xuiSetFocusWidget(f->context, widget) == XUI_OK);
	PIXEL_CHECK(xuiDispatchEvent(f->context, &down) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	PIXEL_CHECK(xuiWidgetGetStateId(widget) == XUI_WIDGET_STATE_ACTIVE);
	PIXEL_CHECK(xuiGetPointerCapture(f->context) == widget);
	/* A later round trip interrupts this grab even if focus is already back. */
	PIXEL_CHECK(xuiSetFocusWidget(f->context, NULL) == XUI_OK);
	PIXEL_CHECK(xuiSetFocusWidget(f->context, widget) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	PIXEL_CHECK(xuiGetPointerCapture(f->context) == NULL);
	left_up(f->context, down.fX, down.fY);
	PIXEL_CHECK(xuiGetPointerCapture(f->context) == NULL);
	PIXEL_CHECK(xuiReleasePointerCapture(f->context, widget) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
}

typedef struct value_probe_t {
	xui_widget widget;
	int range, changes, events, paints;
	float observed;
} value_probe_t;

static void value_event(xui_context c, xui_widget w, const xui_accessibility_event_t* e, void* user)
{
	value_probe_t* probe = user;
	if (w == probe->widget && e->iType == XUI_ACCESSIBLE_EVENT_VALUE_CHANGED) {
		++probe->events;
		probe->observed = slider_value(w, probe->range);
	}
}

static void slider_change(xui_widget w, float value, void* user)
{
	value_probe_t* probe = user;
	PIXEL_CHECK(value == slider_value(w, probe->range));
	++probe->changes;
}

static void range_change(xui_widget w, float start, float end, void* user)
{
	slider_change(w, start, user);
}

static int raw_paint(xui_widget w, xui_draw_context draw, uint32_t state, void* user)
{
	value_probe_t* probe = user;
	++probe->paints;
	probe->observed = slider_value(w, probe->range);
	return XUI_OK;
}

static void check_value_paint(pixel_fixture_t* f, xui_widget w, int range)
{
	value_probe_t probe = {.widget=w, .range=range};
	xui_context c = f->context;
	xui_render_stats_t stats = {.iSize=sizeof(stats)};
	PIXEL_CHECK(xuiWidgetSetRect(w, (xui_rect_t){range ? 300 : 10, 10, 215, 30}) == XUI_OK);
	if (range) {
		PIXEL_CHECK(xuiRangeSliderSetMetrics(w, 4, 15) == XUI_OK);
		PIXEL_CHECK(xuiRangeSliderSetStep(w, .0001f, .1f) == XUI_OK);
		PIXEL_CHECK(xuiRangeSliderSetChange(w, range_change, &probe) == XUI_OK);
	} else {
		PIXEL_CHECK(xuiSliderSetMetrics(w, 4, 15, 0) == XUI_OK);
		PIXEL_CHECK(xuiSliderSetStep(w, .0001f, .1f) == XUI_OK);
		PIXEL_CHECK(xuiSliderSetChange(w, slider_change, &probe) == XUI_OK);
	}
	set_unit_values(w, range, .25f);
	PIXEL_CHECK(xuiSetFocusWidget(c, w) == XUI_OK && xuiUpdate(c, 0) == XUI_OK);
	PIXEL_CHECK(xuiRenderPrepare(c) == XUI_OK);
	PIXEL_CHECK(xuiSetAccessibilityEventCallback(c, value_event, &probe) == XUI_OK);
	xuiClearDamage(c);
	int changes = slider_changes(w, range);
	set_unit_values(w, range, .2501f);
	PIXEL_CHECK(xuiUpdate(c, 0) == XUI_OK && probe.changes == 0 && probe.events == 1 && probe.observed == .2501f);
	PIXEL_CHECK(xuiInputKeyDown(c, XUI_KEY_RIGHT, 0) == XUI_OK && xuiInputKeyUp(c, XUI_KEY_RIGHT, 0) == XUI_OK);
	PIXEL_CHECK(xuiUpdate(c, 0) == XUI_OK && probe.changes == 1 && probe.events == 2 &&
		probe.observed > .2501f && slider_changes(w, range) == changes + 2);
	PIXEL_CHECK(!xuiHasDamage(c) && !(xuiWidgetGetDirtyFlags(w) & XUI_WIDGET_DIRTY_CACHE));
	PIXEL_CHECK(xuiRenderPrepare(c) == XUI_OK && xuiGetRenderStats(c, &stats) == XUI_OK && stats.iUpdatedCaches == 0);
	/* The odd knob moves one pixel while the fill edge stays put. */
	set_unit_values(w, range, .2526f);
	PIXEL_CHECK((xuiWidgetGetDirtyFlags(w) & XUI_WIDGET_DIRTY_CACHE) && xuiRenderPrepare(c) == XUI_OK);
	PIXEL_CHECK(xuiGetRenderStats(c, &stats) == XUI_OK && stats.iUpdatedCaches == 1);
	if (range) {
		PIXEL_CHECK(xuiRangeSliderSetValues(w, .2526f, .8001f) == XUI_OK);
		PIXEL_CHECK(!(xuiWidgetGetDirtyFlags(w) & XUI_WIDGET_DIRTY_CACHE));
		PIXEL_CHECK(xuiRangeSliderSetValues(w, .2526f, .7999f) == XUI_OK);
		PIXEL_CHECK((xuiWidgetGetDirtyFlags(w) & XUI_WIDGET_DIRTY_CACHE) && xuiRenderPrepare(c) == XUI_OK);
		PIXEL_CHECK(xuiRangeSliderSetChange(w, NULL, NULL) == XUI_OK);
	} else PIXEL_CHECK(xuiSliderSetChange(w, NULL, NULL) == XUI_OK);
	/* Returning to a cached state must show the new value, even without new input. */
	PIXEL_CHECK(xuiWidgetSetStateId(w, XUI_WIDGET_STATE_ACTIVE) == XUI_OK);
	set_unit_values(w, range, .35f);
	PIXEL_CHECK(xuiRenderPrepare(c) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetStateId(w, XUI_WIDGET_STATE_FOCUS) == XUI_OK && xuiRenderPrepare(c) == XUI_OK);
	PIXEL_CHECK(xuiGetRenderStats(c, &stats) == XUI_OK && stats.iUpdatedCaches == 1);
	PIXEL_CHECK(xuiSetAccessibilityEventCallback(c, NULL, NULL) == XUI_OK);
	/* At 14.75 px the leading edge alone crosses pixel 50.5 before the
	 * unstyled 15 px knob would. The next change stays in the same pixels. */
	xui_style_property_t style = {.iSize=sizeof(style), .sName=range ? "rangeslider.knob.size" : "slider.knob.size",
		.tValue={.iSize=sizeof(xui_style_value_t), .iType=XUI_STYLE_VALUE_FLOAT, .fFloat=14.75f}};
	PIXEL_CHECK(xuiWidgetSetInlineStyle(w, &style, 1) == XUI_OK);
	set_unit_values(w, range, .2521f);
	PIXEL_CHECK(xuiRenderPrepare(c) == XUI_OK);
	set_unit_values(w, range, .2523f);
	PIXEL_CHECK((xuiWidgetGetDirtyFlags(w) & XUI_WIDGET_DIRTY_CACHE) && xuiRenderPrepare(c) == XUI_OK);
	set_unit_values(w, range, .2526f);
	PIXEL_CHECK(!(xuiWidgetGetDirtyFlags(w) & XUI_WIDGET_DIRTY_CACHE));
	PIXEL_CHECK(xuiWidgetSetInlineStyle(w, NULL, 0) == XUI_OK);
	xui_widget_cache_render_proc render = NULL;
	void* user = NULL;
	PIXEL_CHECK(xuiWidgetGetCacheRenderCallback(w, &render, &user) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetCacheRenderCallback(w, raw_paint, &probe) == XUI_OK);
	set_unit_values(w, range, .253f);
	PIXEL_CHECK(xuiRenderPrepare(c) == XUI_OK);
	probe.paints = 0;
	set_unit_values(w, range, .2531f);
	PIXEL_CHECK(xuiRenderPrepare(c) == XUI_OK && probe.paints && probe.observed == .2531f);
	PIXEL_CHECK(xuiWidgetSetCacheRenderCallback(w, render, user) == XUI_OK);
	PIXEL_CHECK(xuiSetFocusWidget(c, NULL) == XUI_OK && xuiUpdate(c, 0) == XUI_OK);
}

static void check_hover_cache(xui_context context, xui_widget widget)
{
	xui_rect_t rect = xuiWidgetGetWorldRect(widget);
	xui_render_stats_t stats = {.iSize = sizeof(stats)};
	for (int i = 0; i < 10; ++i) {
		/* One explicit paint change must refresh each state once, including the inactive one. */
		if (i == 6) PIXEL_CHECK(xuiWidgetInvalidate(widget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER) == XUI_OK);
		int inside = i % 2;
		PIXEL_CHECK(xuiInputPointerMove(context, inside ? rect.fX + 10 : 2, rect.fY + 10, 0) == XUI_OK);
		PIXEL_CHECK(xuiDispatchPendingEvents(context) == XUI_OK && xuiRenderPrepare(context) == XUI_OK);
		PIXEL_CHECK(!!(xuiWidgetGetStateId(widget) & XUI_WIDGET_STATE_HOVER) == inside);
		PIXEL_CHECK(xuiGetRenderStats(context, &stats) == XUI_OK);
		if (i >= 2) PIXEL_CHECK(stats.iUpdatedCaches == (i == 6 || i == 7 ? 1 : 0));
	}
}

static void check_slider_focus(xui_context c, xui_widget slider)
{
	PIXEL_CHECK(xuiSliderSetColors(slider, TRACK_COLOR, XUI_COLOR_WHITE, XUI_COLOR_WHITE,
		FOCUS_MARK, 0) == XUI_OK);
	PIXEL_CHECK(xuiInputPointerMove(c, 25, 20, 0) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
	PIXEL_CHECK(xuiInputKeyDown(c, XUI_KEY_TAB, 0) == XUI_OK && xuiInputKeyUp(c, XUI_KEY_TAB, 0) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(c) == XUI_OK && xuiGetFocusWidget(c) == slider);
	PIXEL_CHECK(xuiSliderGetState(slider) == (XUI_WIDGET_STATE_HOVER | XUI_WIDGET_STATE_FOCUS));
	focus_strokes = 0;
	PIXEL_CHECK(xuiRenderPrepare(c) == XUI_OK && focus_strokes == 1);
	PIXEL_CHECK(xuiRenderPrepare(c) == XUI_OK && focus_strokes == 1);
	PIXEL_CHECK(xuiSetFocusWidget(c, NULL) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
	PIXEL_CHECK(xuiWidgetGetStateId(slider) == XUI_WIDGET_STATE_HOVER);
	PIXEL_CHECK(xuiRenderPrepare(c) == XUI_OK && focus_strokes == 1);
}

static void check_range_focus(pixel_fixture_t* f, xui_widget slider, xui_widget range)
{
	xui_context c = f->context;
	PIXEL_CHECK(xuiRangeSliderSetValues(range, .5f, .5f) == XUI_OK);
	/* Only an opaque square completely covers the other thumb. */
	for ( int opaque = 0; opaque < 2; ++opaque ) {
		PIXEL_CHECK(xuiRangeSliderSetColors(range, 0, 0, opaque ? TRACK_COLOR : TRACK_COLOR - 1, FOCUS_MARK, 0) == XUI_OK);
		g_body_count = 0;
		pixel_paint(f, range, 0);
		PIXEL_CHECK(g_body_count == (opaque ? 1 : 2));
	}
	PIXEL_CHECK(xuiRangeSliderSetColors(range, 0, 0, XUI_COLOR_WHITE, FOCUS_MARK, 0) == XUI_OK);
	int changes = xuiRangeSliderGetChangeCount(range);
	for (int vertical = 0; vertical <= 1; ++vertical) {
		PIXEL_CHECK(xuiRangeSliderSetOrientation(range, vertical ?
			XUI_ORIENTATION_VERTICAL : XUI_ORIENTATION_HORIZONTAL) == XUI_OK);
		PIXEL_CHECK(xuiWidgetSetRect(range, (xui_rect_t){300, 10, 80, 80}) == XUI_OK);
		PIXEL_CHECK(xuiLayout(c) == XUI_OK);
		PIXEL_CHECK(xuiInputPointerMove(c, vertical ? 340 : 500, 50, 0) == XUI_OK);
		for (int sample = 0; sample < 6; ++sample) {
			int reverse = sample % 2;
			PIXEL_CHECK(xuiRangeSliderSetMetrics(range, 4, (float[]){14, 4, 6}[sample/2]) == XUI_OK);
			uint32_t mods = reverse ? XUI_MOD_SHIFT : 0;
			int first = reverse ? XUI_RANGE_SLIDER_THUMB_END : XUI_RANGE_SLIDER_THUMB_START;
			/* Seed the opposite end. Tab entry must work before queued focus delivery. */
			PIXEL_CHECK(xuiWidgetPerformAccessibleAction(range, reverse ? 2u : 3u,
				XUI_ACCESSIBLE_ACTION_FOCUS, NULL) == XUI_OK);
			PIXEL_CHECK(xuiSetFocusWidget(c, slider) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
			PIXEL_CHECK(xuiInputKeyDown(c, XUI_KEY_TAB, mods) == XUI_OK);
			PIXEL_CHECK(xuiGetFocusWidget(c) == range && xuiRangeSliderGetActiveThumb(range) == first);
			for (int i = 0; i < 2; ++i) {
				xui_accessible_node_t node = {.iSize=sizeof(node)};
				int start = i == reverse;
				PIXEL_CHECK(xuiInputKeyUp(c, XUI_KEY_TAB, mods) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
				PIXEL_CHECK(xuiWidgetGetAccessibleNode(range, start ? 1 : 2, &node) == XUI_OK &&
					(node.iState & XUI_ACCESSIBLE_STATE_FOCUSED));
				g_marker = (xui_rect_t){0};
				PIXEL_CHECK(xuiRenderPrepare(c) == XUI_OK);
				PIXEL_CHECK(xuiWidgetGetStateId(range) == (XUI_WIDGET_STATE_FOCUS |
					(vertical ? XUI_WIDGET_STATE_HOVER : 0)));
				xui_rect_t knob = xuiRangeSliderGetStartKnobRect(range);
				PIXEL_CHECK(g_marker.fW && g_marker.fH && g_marker.fX >= knob.fX && g_marker.fY >= knob.fY &&
					g_marker.fX + g_marker.fW <= knob.fX + knob.fW && g_marker.fY + g_marker.fH <= knob.fY + knob.fH);
				PIXEL_CHECK(vertical ? (2 * g_marker.fY + g_marker.fH > 2 * knob.fY + knob.fH) == start :
					(2 * g_marker.fX + g_marker.fW < 2 * knob.fX + knob.fW) == start);
				PIXEL_CHECK(xuiInputKeyDown(c, XUI_KEY_TAB, mods) == XUI_OK);
			}
			PIXEL_CHECK(xuiInputKeyUp(c, XUI_KEY_TAB, mods) == XUI_OK && xuiDispatchPendingEvents(c) == XUI_OK);
			PIXEL_CHECK(xuiGetFocusWidget(c) == slider && xuiRangeSliderGetChangeCount(range) == changes);
		}
	}
}

int main(void)
{
	pixel_fixture_t f;
	xui_widget slider = NULL, range = NULL;
	xui_slider_desc_t sd = {0};
	xui_range_slider_desc_t rd = {0};
	const int lengths[] = {0, 1, 2, 17, 18, 99, 100};
	const int crosses[] = {0, 1, 2, 17, 18, 33, 34};
	const float knobs[] = {1.5f, 14.5f, 15.0f};
	const float rates[] = {0, 0.125f, 0.5f, 0.875f, 1};
	size_t li, ci, ki, ri;
	int vertical;
	if (!pixel_init_proxy(&f, configure)) return 1;
	sd.iSize = sizeof(sd); sd.fMax = 1;
	rd.iSize = sizeof(rd); rd.fMax = 1; rd.fEnd = 1;
	PIXEL_CHECK(xuiSliderCreate(f.context, &slider, &sd) == XUI_OK);
	PIXEL_CHECK(xuiRangeSliderCreate(f.context, &range, &rd) == XUI_OK);
	if (!slider || !range) { pixel_cleanup(&f); return 1; }
	PIXEL_CHECK(xuiWidgetAddChild(f.root, slider) == XUI_OK);
	PIXEL_CHECK(xuiWidgetAddChild(f.root, range) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetRect(range, (xui_rect_t){10, 50, 24, 20}) == XUI_OK);
	PIXEL_CHECK(xuiRangeSliderSetValues(range, .48f, .55f) == XUI_OK);
	PIXEL_CHECK(xuiLayout(f.context) == XUI_OK);
	/* The endpoints at 11.8 and 12.5 snap to 12 and 13 independently. */
	PIXEL_CHECK(xuiRangeSliderGetFillRect(range).fX == 12 && xuiRangeSliderGetFillRect(range).fW == 1);
	check_value_paint(&f, slider, 0);
	check_value_paint(&f, range, 1);
	check_hover_cache(f.context, slider);
	check_hover_cache(f.context, range);
	xui_widget bar;
	PIXEL_CHECK(xuiScrollBarCreate(f.context, &bar, NULL) == XUI_OK && xuiWidgetAddChild(f.root, bar) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetRect(bar, (xui_rect_t){10, 60, 20, 125}) == XUI_OK && xuiLayout(f.context) == XUI_OK);
	check_hover_cache(f.context, bar);
	xuiWidgetDestroy(bar);
	check_slider_focus(f.context, slider);
	check_range_focus(&f, slider, range);
	PIXEL_CHECK(xuiSliderSetColors(slider, TRACK_COLOR, XUI_COLOR_WHITE, XUI_COLOR_WHITE, XUI_COLOR_WHITE, XUI_COLOR_WHITE) == XUI_OK);
	for (vertical = 0; vertical <= 1; vertical++) {
		check_compact_drag(&f, slider, 0, vertical);
		check_compact_drag(&f, range, 1, vertical);
	}
	for (vertical = 0; vertical <= 1; vertical++) {
		check_stationary_grabs(&f, slider, 0, vertical);
		check_stationary_grabs(&f, range, 1, vertical);
	}
	check_gesture_routing(&f, slider, 0);
	check_stale_capture_loss(&f, slider, 0);
	check_gesture_routing(&f, range, 1);
	check_stale_capture_loss(&f, range, 1);
	for (vertical = 0; vertical <= 1; vertical++) {
		int orientation = vertical ? XUI_ORIENTATION_VERTICAL : XUI_ORIENTATION_HORIZONTAL;
		PIXEL_CHECK(xuiSliderSetOrientation(slider, orientation) == XUI_OK);
		PIXEL_CHECK(xuiRangeSliderSetOrientation(range, orientation) == XUI_OK);
		for (li = 0; li < sizeof(lengths) / sizeof(lengths[0]); li++) {
			for (ci = 0; ci < sizeof(crosses) / sizeof(crosses[0]); ci++) {
				int iw = vertical ? crosses[ci] : lengths[li], ih = vertical ? lengths[li] : crosses[ci];
				float w = (float)iw, h = (float)ih;
				PIXEL_CHECK(xuiWidgetSetRect(slider, (xui_rect_t){-5, -3, iw, ih}) == XUI_OK);
				PIXEL_CHECK(xuiWidgetSetRect(range, (xui_rect_t){-5, -3, iw, ih}) == XUI_OK);
				for (ki = 0; ki < sizeof(knobs) / sizeof(knobs[0]); ki++) {
					float axis = (float)lengths[li], cross = (float)crosses[ci];
					float inset = fminf(knobs[ki], fminf(axis, cross)) * 0.5f;
					float length = fmaxf(0, axis - inset * 2);
					float origin = (axis - length) * 0.5f;
					float thickness = fminf(4.5f, cross), offset = (cross - thickness) * 0.5f;
					PIXEL_CHECK(xuiSliderSetMetrics(slider, 4.5f, knobs[ki], 1.5f) == XUI_OK);
					PIXEL_CHECK(xuiRangeSliderSetMetrics(range, 4.5f, knobs[ki]) == XUI_OK);
					for (ri = 0; ri < sizeof(rates) / sizeof(rates[0]); ri++) {
						float a = fminf(rates[ri], 1 - rates[ri]), b = fmaxf(rates[ri], 1 - rates[ri]);
						xui_rect_t track;
						int slider_changes, range_changes;
						PIXEL_CHECK(xuiSliderSetValue(slider, rates[ri]) == XUI_OK);
						PIXEL_CHECK(xuiRangeSliderSetValues(range, a, b) == XUI_OK);
						slider_changes = xuiSliderGetChangeCount(slider);
						range_changes = xuiRangeSliderGetChangeCount(range);
						track = xuiSliderGetTrackRect(slider);
						if (w <= 0.0f || h <= 0.0f) {
							pixel_rect(track, 0, 0, 0, 0);
							pixel_rect(xuiRangeSliderGetTrackRect(range), 0, 0, 0, 0);
							pixel_rect(xuiSliderGetFillRect(slider), 0, 0, 0, 0);
							pixel_rect(xuiRangeSliderGetFillRect(range), 0, 0, 0, 0);
						} else if (vertical) {
							pixel_rect(track, offset, origin, thickness, length);
							pixel_rect(xuiRangeSliderGetTrackRect(range), offset, origin, thickness, length);
							pixel_rect(xuiSliderGetFillRect(slider), offset, origin + length * (1 - rates[ri]), thickness, length * rates[ri]);
							pixel_rect(xuiRangeSliderGetFillRect(range), offset, origin + length * (1 - b), thickness, length * (b - a));
						} else {
							pixel_rect(track, origin, offset, length, thickness);
							pixel_rect(xuiRangeSliderGetTrackRect(range), origin, offset, length, thickness);
							pixel_rect(xuiSliderGetFillRect(slider), origin, offset, length * rates[ri], thickness);
							pixel_rect(xuiRangeSliderGetFillRect(range), origin + length * a, offset, length * (b - a), thickness);
						}
						check_knob(xuiSliderGetKnobRect(slider), w, h, length, origin, rates[ri], knobs[ki], vertical);
						check_knob(xuiRangeSliderGetStartKnobRect(range), w, h, length, origin, a, knobs[ki], vertical);
						check_knob(xuiRangeSliderGetEndKnobRect(range), w, h, length, origin, b, knobs[ki], vertical);
						PIXEL_CHECK(xuiSliderGetValue(slider) == rates[ri]);
						PIXEL_CHECK(xuiRangeSliderGetStart(range) == a && xuiRangeSliderGetEnd(range) == b);
						if (ri == 0 && track.fW > 3 && track.fH > 3) {
							g_body_count = 0;
							pixel_paint(&f, slider, 0);
							PIXEL_CHECK(g_body_count == 1);
							/* Both the native silhouette and the rectangular test fallback use the full track. */
							pixel_rect(g_body, track.fX, track.fY, track.fW, track.fH);
						}
						PIXEL_CHECK(xuiSliderGetChangeCount(slider) == slider_changes && xuiRangeSliderGetChangeCount(range) == range_changes);
					}
				}
			}
		}
	}
	pixel_cleanup(&f);
	return pixel_result("xui_slider_pixel_test");
}
