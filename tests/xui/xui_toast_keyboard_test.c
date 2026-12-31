#include "xui.h"
#include "xui_test_recorder.h"

#include <stdio.h>

typedef struct {
	xui_test_recorder_t proxy;
	xui_context context;
	xui_toast toast;
	xui_widget root, before, after;
	int slot, clicks, clicked, closes, closed, reason, outside_keys;
} fixture;

static int failures, focus_rings;
static xui_draw_rect_stroke_proc stroke;
#define FAIL(c) do { ++failures; fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #c); } while (0)
#define CHECK(c) do { if (!(c)) FAIL(c); } while (0)
#define REQUIRE(c) do { if (!(c)) { FAIL(c); goto cleanup; } } while (0)

static int paint_stroke(xui_test_hooks proxy, xui_draw_context draw, xui_rect_t rect, float width, uint32_t color)
{
	if (width == 2 && rect.fX == 2 && rect.fY == 2) ++focus_rings;
	return stroke(proxy, draw, rect, width, color);
}

static void clicked(xui_toast toast, int id, void* user)
{
	(void)toast;
	fixture* f = user;
	f->clicks++;
	f->clicked = id;
}

static void destroy_on_action(xui_toast toast, int id, void* user)
{
	fixture* f = user;
	clicked(toast, id, user);
	xuiToastDestroy(toast);
	f->toast = NULL;
}

static void closed(xui_toast toast, int id, int reason, void* user)
{
	(void)toast;
	fixture* f = user;
	f->closes++;
	f->closed = id;
	f->reason = reason;
}

static int outside_key(xui_widget widget, const xui_event_t* event, void* user)
{
	(void)widget;
	fixture* f = user;
	if (event->iPhase == XUI_EVENT_PHASE_TARGET && (event->iKey == XUI_KEY_ESCAPE || event->iKey == XUI_KEY_SPACE))
		f->outside_keys++;
	return XUI_OK;
}

static int focus_shortcut(xui_widget widget, const xui_event_t* event, void* user)
{
	(void)widget;
	(void)event;
	fixture* f = user;
	xui_widget target = xuiToastGetItemWidget(f->toast, f->slot);
	if (!target || !xuiWidgetGetVisible(target)) return XUI_OK;
	int result = xuiWidgetSetFocusable(target, 1);
	if (result == XUI_OK) result = xuiSetFocusWidget(f->context, target);
	return result == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : result;
}

static int fixture_open(fixture* f, int max_visible)
{
	xui_toast_metrics_t metrics = {0};
	xuiTestRecorderInit(&f->proxy);
	stroke = f->proxy.hooks.drawRectStroke;
	f->proxy.hooks.drawRectStroke = paint_stroke;
	if (!stroke || xuiTestCreate(&f->proxy.hooks, NULL, &f->context) != XUI_OK ||
	    xuiSetViewportSize(f->context, 600, 300) != XUI_OK || xuiWidgetCreate(f->context, &f->root) != XUI_OK ||
	    xuiSetRootWidget(f->context, f->root) != XUI_OK || xuiWidgetSetLayoutType(f->root, XUI_LAYOUT_MANUAL) != XUI_OK ||
	    xuiWidgetCreate(f->context, &f->before) != XUI_OK || xuiWidgetAddChild(f->root, f->before) != XUI_OK ||
	    xuiWidgetCreate(f->context, &f->after) != XUI_OK || xuiWidgetAddChild(f->root, f->after) != XUI_OK ||
	    xuiWidgetSetRect(f->before, (xui_rect_t){10, 10, 120, 24}) != XUI_OK ||
	    xuiWidgetSetRect(f->after, (xui_rect_t){10, 50, 120, 24}) != XUI_OK ||
	    xuiWidgetSetFocusable(f->before, 1) != XUI_OK || xuiWidgetSetTabStop(f->before, 1) != XUI_OK ||
	    xuiWidgetSetFocusable(f->after, 1) != XUI_OK || xuiWidgetSetTabStop(f->after, 1) != XUI_OK ||
	    xuiWidgetSetEventHandler(f->after, XUI_EVENT_KEY_DOWN, outside_key, f) != XUI_OK ||
	    xuiToastCreate(f->context, &f->toast, NULL) != XUI_OK || xuiToastSetClose(f->toast, closed, f) != XUI_OK ||
	    xuiToastGetMetrics(f->toast, &metrics) != XUI_OK) return 0;
	metrics.iMaxVisible = max_visible;
	return xuiToastSetMetrics(f->toast, &metrics) == XUI_OK && xuiLayout(f->context) == XUI_OK &&
		xuiSetFocusWidget(f->context, f->before) == XUI_OK && xuiDispatchPendingEvents(f->context) == XUI_OK;
}

static void fixture_close(fixture* f)
{
	if (f->toast) xuiToastDestroy(f->toast);
	if (f->context) xuiDestroy(f->context);
}

static int show(fixture* f, float seconds, xui_toast_click_proc action)
{
	return xuiToastShow(f->toast, XUI_TOAST_TYPE_INFO, "Toast", "Keyboard audit", seconds, action, f);
}

static int down(fixture* f, int key, uint32_t modifiers, int consumed)
{
	uint32_t result = 0;
	return xuiInputKeyDownEx(f->context, key, modifiers, &result) == XUI_OK &&
		((result & XUI_INPUT_RESULT_CONSUMED) != 0) == consumed;
}

static int tap(fixture* f, int key, uint32_t modifiers, int consumed)
{
	return down(f, key, modifiers, consumed) && xuiInputKeyUp(f->context, key, modifiers) == XUI_OK &&
		xuiDispatchPendingEvents(f->context) == XUI_OK;
}

static int focus_toast(fixture* f, int slot)
{
	f->slot = slot;
	return tap(f, XUI_KEY_F6, 0, 1) && xuiGetFocusWidget(f->context) == xuiToastGetItemWidget(f->toast, slot);
}

static int enable_shortcut(fixture* f)
{
	return xuiHotKeyRegister(f->context, f->root, XUI_KEY_F6, 0, focus_shortcut, f) == XUI_OK;
}

static void action_and_close(void)
{
	fixture f = {0};
	puts("Default focus, explicit F6 entry, ring, Enter/Space action, Escape close");
	REQUIRE(fixture_open(&f, 1));
	int id = show(&f, 0, clicked);
	REQUIRE(id > 0 && xuiGetFocusWidget(f.context) == f.before);
	xui_widget slot = xuiToastGetItemWidget(f.toast, 0);
	REQUIRE(slot && !xuiWidgetGetFocusable(slot) && !xuiWidgetGetTabStop(slot));
	REQUIRE(tap(&f, XUI_KEY_TAB, 0, 1) && xuiGetFocusWidget(f.context) == f.after);
	REQUIRE(tap(&f, XUI_KEY_ESCAPE, 0, 0) && tap(&f, XUI_KEY_SPACE, 0, 0) && f.outside_keys == 2);
	REQUIRE(tap(&f, XUI_KEY_F6, 0, 0) && xuiGetFocusWidget(f.context) == f.after);
	REQUIRE(xuiUpdate(f.context, 0) == XUI_OK && f.closes == 0);
	focus_rings = 0;
	REQUIRE(xuiRenderPrepare(f.context) == XUI_OK);
	CHECK(focus_rings == 0);
	REQUIRE(enable_shortcut(&f) && focus_toast(&f, 0));
	focus_rings = 0;
	REQUIRE(xuiRenderPrepare(f.context) == XUI_OK);
	CHECK(focus_rings == 1);
	REQUIRE(tap(&f, XUI_KEY_ENTER, XUI_MOD_CTRL, 0) && xuiUpdate(f.context, 0) == XUI_OK && f.closes == 0);
	REQUIRE(down(&f, XUI_KEY_ENTER, 0, 1) && down(&f, XUI_KEY_ENTER, 0, 1));
	REQUIRE(xuiUpdate(f.context, 0) == XUI_OK && f.clicks == 0 && f.closes == 0);
	REQUIRE(xuiInputKeyUp(f.context, XUI_KEY_ENTER, 0) == XUI_OK && f.clicks == 0 && f.closes == 0);
	REQUIRE(xuiUpdate(f.context, 0) == XUI_OK && f.clicks == 1 && f.clicked == id &&
		f.closes == 1 && f.closed == id && f.reason == XUI_TOAST_CLOSE_CLICK && xuiGetFocusWidget(f.context) == f.after);
	REQUIRE((id = show(&f, 0, clicked)) > 0 && xuiGetFocusWidget(f.context) == f.after);
	REQUIRE(focus_toast(&f, 0) && tap(&f, XUI_KEY_SPACE, 0, 1) && xuiUpdate(f.context, 0) == XUI_OK &&
		f.clicks == 2 && f.clicked == id && f.closes == 2 && f.reason == XUI_TOAST_CLOSE_CLICK);
	REQUIRE((id = show(&f, 0, NULL)) > 0 && focus_toast(&f, 0));
	REQUIRE(tap(&f, XUI_KEY_ENTER, 0, 1) && tap(&f, XUI_KEY_SPACE, 0, 1) && xuiUpdate(f.context, 0) == XUI_OK && f.closes == 2);
	REQUIRE(tap(&f, XUI_KEY_ESCAPE, 0, 1) && xuiUpdate(f.context, 0) == XUI_OK &&
		f.clicks == 2 && f.closes == 3 && f.closed == id && f.reason == XUI_TOAST_CLOSE_BUTTON &&
		xuiGetFocusWidget(f.context) == f.after);
cleanup:
	fixture_close(&f);
}

static void reused_slots(void)
{
	fixture f = {0};
	puts("Focus cannot follow reused slots; stale releases do not act");
	REQUIRE(fixture_open(&f, 2) && enable_shortcut(&f));
	int one = show(&f, 0, clicked), two = show(&f, 0, clicked), three = show(&f, 0, clicked);
	REQUIRE(one > 0 && two > one && three > two && xuiToastGetPendingCount(f.toast) == 1);
	REQUIRE(focus_toast(&f, 1) && down(&f, XUI_KEY_SPACE, 0, 1));
	REQUIRE(xuiToastClose(f.toast, one) == XUI_OK && xuiGetFocusWidget(f.context) == f.before &&
		xuiToastGetPendingCount(f.toast) == 0);
	REQUIRE(focus_toast(&f, 1) && xuiInputKeyUp(f.context, XUI_KEY_SPACE, 0) == XUI_OK && xuiUpdate(f.context, 0) == XUI_OK);
	CHECK(f.clicks == 0 && f.closes == 1 && f.closed == one);
	REQUIRE(tap(&f, XUI_KEY_SPACE, 0, 1) && xuiUpdate(f.context, 0) == XUI_OK && f.clicked == three &&
		f.closes == 2 && xuiGetFocusWidget(f.context) == f.before);
	REQUIRE(focus_toast(&f, 0) && tap(&f, XUI_KEY_ESCAPE, 0, 1));
	REQUIRE(xuiSetFocusWidget(f.context, f.after) == XUI_OK && xuiUpdate(f.context, 0) == XUI_OK &&
		f.closed == two && f.closes == 3 && xuiGetFocusWidget(f.context) == f.after);
cleanup:
	fixture_close(&f);
}

static void queued_blur(int fresh)
{
	fixture f = {0};
	REQUIRE(fixture_open(&f, 1) && enable_shortcut(&f));
	REQUIRE(show(&f, 0, clicked) > 0 && focus_toast(&f, 0));
	xui_widget slot = xuiGetFocusWidget(f.context);
	if (!fresh) REQUIRE(down(&f, XUI_KEY_SPACE, 0, 1));
	REQUIRE(xuiSetFocusWidget(f.context, f.before) == XUI_OK && xuiSetFocusWidget(f.context, slot) == XUI_OK);
	if (fresh) REQUIRE(down(&f, XUI_KEY_SPACE, 0, 1) && xuiDispatchPendingEvents(f.context) == XUI_OK);
	REQUIRE(xuiInputKeyUp(f.context, XUI_KEY_SPACE, 0) == XUI_OK && xuiDispatchPendingEvents(f.context) == XUI_OK);
	REQUIRE(xuiUpdate(f.context, 0) == XUI_OK);
	CHECK(f.clicks == fresh && f.closes == fresh);
cleanup:
	fixture_close(&f);
}

static void focus_lifetime(void)
{
	fixture f = {0};
	puts("Focused countdown, blur cancellation, return widget lifetime, destruction in action");
	REQUIRE(fixture_open(&f, 2) && enable_shortcut(&f));
	int id = show(&f, 0.25f, clicked);
	REQUIRE(id > 0 && focus_toast(&f, 0) && down(&f, XUI_KEY_SPACE, 0, 1));
	CHECK(xuiUpdate(f.context, 5) == XUI_OK && f.closes == 0);
	REQUIRE(tap(&f, XUI_KEY_TAB, 0, 1) && xuiGetFocusWidget(f.context) == f.before);
	REQUIRE(focus_toast(&f, 0) && xuiInputKeyUp(f.context, XUI_KEY_SPACE, 0) == XUI_OK && xuiUpdate(f.context, 0) == XUI_OK && f.clicks == 0);
	REQUIRE(tap(&f, XUI_KEY_TAB, 0, 1) && xuiUpdate(f.context, 0.5f) == XUI_OK &&
		f.closes == 1 && f.closed == id && f.reason == XUI_TOAST_CLOSE_TIMEOUT);
	REQUIRE((id = show(&f, 0, NULL)) > 0 && focus_toast(&f, 0));
	xuiWidgetDestroy(f.before);
	f.before = NULL;
	REQUIRE(tap(&f, XUI_KEY_ESCAPE, 0, 1) && xuiUpdate(f.context, 0) == XUI_OK && f.closed == id && xuiGetFocusWidget(f.context) == NULL);
	REQUIRE(xuiSetFocusWidget(f.context, f.after) == XUI_OK && (id = show(&f, 0, destroy_on_action)) > 0 && focus_toast(&f, 0));
	REQUIRE(tap(&f, XUI_KEY_ENTER, 0, 1) && xuiUpdate(f.context, 0) == XUI_OK && f.toast == NULL &&
		f.clicks == 1 && f.clicked == id && xuiGetFocusWidget(f.context) == f.after);
cleanup:
	fixture_close(&f);
}

int main(void)
{
	action_and_close();
	reused_slots();
	queued_blur(0);
	queued_blur(1);
	focus_lifetime();
	printf("Toast keyboard: %d failure(s)\n", failures);
	return failures != 0;
}
