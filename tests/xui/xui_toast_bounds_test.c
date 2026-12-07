#include "xui.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>

typedef struct {
	xui_test_proxy_state_t proxy;
	xui_context context;
	xui_widget root;
	xui_toast toast;
	int clicks, closes, closed, reason, nested_status, replacement;
} fixture_t;

static int failures;
#define CHECK(expr) ((expr) ? 1 : (++failures, fprintf(stderr, "%d: %s\n", __LINE__, #expr), 0))
#define REQUIRE(expr) do { if (!CHECK(expr)) goto cleanup; } while (0)

static void closed(xui_toast toast, int id, int reason, void* user)
{
	fixture_t* f = user;
	(void)toast;
	++f->closes;
	f->closed = id;
	f->reason = reason;
}

static void clicked(xui_toast toast, int id, void* user)
{
	fixture_t* f = user;
	(void)toast;
	(void)id;
	++f->clicks;
}

static void reentered(xui_toast toast, int id, void* user)
{
	fixture_t* f = user;
	clicked(toast, id, user);
	if (f->clicks == 1) f->nested_status = xuiUpdate(f->context, 1.0f);
}

static int open_fixture(fixture_t* f, int w, int h, int rooted)
{
	xuiTestProxyInit(&f->proxy);
	if (xuiCreate(&f->context) != XUI_OK ||
	    xuiSetProxy(f->context, &f->proxy.tProxy) != XUI_OK ||
	    xuiSetViewportSize(f->context, w, h) != XUI_OK) return 0;
	if (rooted && (xuiWidgetCreate(f->context, &f->root) != XUI_OK ||
	    xuiWidgetSetRect(f->root, (xui_rect_t){0, 0, w, h}) != XUI_OK ||
	    xuiSetRootWidget(f->context, f->root) != XUI_OK)) return 0;
	return xuiToastCreate(f->context, &f->toast, NULL) == XUI_OK &&
		xuiToastSetClose(f->toast, closed, f) == XUI_OK;
}

static void dispose(fixture_t* f)
{
	if (f->toast) xuiToastDestroy(f->toast);
	if (f->context) xuiDestroy(f->context);
}

static int show(fixture_t* f, float duration, xui_toast_click_proc callback)
{
	return xuiToastShow(f->toast, XUI_TOAST_TYPE_INFO, "Toast", "Bounded message", duration, callback, f);
}

static void timeout_reentered(xui_toast toast, int id, int reason, void* user)
{
	fixture_t* f = user;
	closed(toast, id, reason, user);
	if (f->closes == 1) {
		f->replacement = show(f, 0.25f, NULL);
		f->nested_status = xuiUpdate(f->context, 1.0f);
	}
}

static int down(fixture_t* f, uint64_t id, int type, int x, int y, int button)
{
	return xuiInputPointerDownEx(f->context, id, type, x, y, button, button) == XUI_OK &&
		xuiDispatchPendingEvents(f->context) == XUI_OK;
}

static int up(fixture_t* f, uint64_t id, int type, int x, int y, int button)
{
	return xuiInputPointerUpEx(f->context, id, type, x, y, button, 0) == XUI_OK &&
		xuiDispatchPendingEvents(f->context) == XUI_OK;
}

static int move(fixture_t* f, int x, int y, uint32_t buttons)
{
	return xuiInputPointerMove(f->context, x, y, buttons) == XUI_OK &&
		xuiDispatchPendingEvents(f->context) == XUI_OK;
}

static int inside(xui_rect_t item, xui_rect_t bounds)
{
	return item.fX >= bounds.fX && item.fY >= bounds.fY &&
		item.fX + item.fW <= bounds.fX + bounds.fW &&
		item.fY + item.fH <= bounds.fY + bounds.fH;
}

static void geometry(void)
{
	fixture_t f = {0};
	xui_rect_t first, second, close;
	int id;
	REQUIRE(open_fixture(&f, 100, 160, 0));
	REQUIRE((id = show(&f, 0.5f, clicked)) > 0 && show(&f, 0.0f, NULL) > 0);
	REQUIRE(xuiUpdate(f.context, 0.25f) == XUI_OK);
	first = xuiToastGetItemRect(f.toast, 0);
	close = xuiToastGetCloseRect(f.toast, 0);
	printf("rootless 100x160: item=(%d,%d %dx%d)\n", first.fX, first.fY, first.fW, first.fH);
	CHECK(first.fW == 100 && first.fH > 0 && inside(first, (xui_rect_t){0, 0, 100, 160}));
	CHECK(close.fW > 0 && close.fH > 0 && inside(close, first));
	CHECK(xuiHitTest(f.context, first.fX + 1, first.fY + 1, XUI_WIDGET_HIT_DEFAULT) ==
		xuiToastGetItemWidget(f.toast, 0));
	REQUIRE(xuiSetViewportSize(f.context, 1, 1) == XUI_OK && xuiUpdate(f.context, 0.0f) == XUI_OK);
	first = xuiToastGetItemRect(f.toast, 0);
	second = xuiToastGetItemRect(f.toast, 1);
	printf("rootless 1x1: item=(%d,%d %dx%d); tail height=%d\n",
		first.fX, first.fY, first.fW, first.fH, second.fH);
	CHECK(first.fW == 1 && first.fH == 1 && inside(first, (xui_rect_t){0, 0, 1, 1}));
	CHECK(second.fW == 0 && second.fH == 0 && !xuiWidgetGetVisible(xuiToastGetItemWidget(f.toast, 1)));
	CHECK(xuiHitTest(f.context, 0, 0, XUI_WIDGET_HIT_DEFAULT) == xuiToastGetItemWidget(f.toast, 0));
	REQUIRE(xuiSetViewportSize(f.context, 0, 0) == XUI_OK && xuiUpdate(f.context, 2.0f) == XUI_OK);
	CHECK(!xuiWidgetGetVisible(xuiToastGetItemWidget(f.toast, 0)) && f.closes == 0);
	REQUIRE(xuiSetViewportSize(f.context, 100, 160) == XUI_OK && xuiUpdate(f.context, 2.0f) == XUI_OK);
	CHECK(xuiWidgetGetVisible(xuiToastGetItemWidget(f.toast, 0)) && f.closes == 0);
	CHECK(xuiUpdate(f.context, 0.25f) == XUI_OK && f.closes == 1 && f.closed == id &&
		f.reason == XUI_TOAST_CLOSE_TIMEOUT);
cleanup:
	dispose(&f);
}

static void pointer_sequences(void)
{
	fixture_t f = {0};
	xui_rect_t item, close;
	xui_interaction_policy_t policy;
	const uint64_t mouse = XUI_POINTER_ID_MOUSE;
	const int type = XUI_POINTER_TYPE_MOUSE, left = XUI_POINTER_BUTTON_LEFT, right = XUI_POINTER_BUTTON_RIGHT;
	int x, y, id;
	REQUIRE(open_fixture(&f, 640, 420, 1));
	REQUIRE((id = show(&f, 0.0f, clicked)) > 0);
	item = xuiToastGetItemRect(f.toast, 0);
	close = xuiToastGetCloseRect(f.toast, 0);
	x = item.fX + 20;
	y = close.fY + close.fH / 2;
	xuiInteractionPolicyDefault(&policy);
	policy.iDragWidth = 8;
	policy.iDragHeight = 8;
	REQUIRE(xuiSetInteractionPolicy(f.context, &policy) == XUI_OK);
	REQUIRE(down(&f, mouse, type, x, y, left) && move(&f, x + 8, y, left) &&
		move(&f, x, y, left) && up(&f, mouse, type, x, y, left));
	REQUIRE(down(&f, mouse, type, close.fX - 1, y, left) && up(&f, mouse, type, close.fX, y, left));
	REQUIRE(down(&f, mouse, type, close.fX, y, left) && up(&f, mouse, type, close.fX - 1, y, left));
	REQUIRE(down(&f, mouse, type, x, y, right) && up(&f, mouse, type, x, y, right));
	REQUIRE(down(&f, mouse, type, x, y, left) && xuiInputPointerCancelEx(f.context, mouse, type) == XUI_OK &&
		xuiDispatchPendingEvents(f.context) == XUI_OK && up(&f, mouse, type, x, y, left));
	REQUIRE(down(&f, mouse, type, item.fX, y, left) && up(&f, mouse, type, item.fX - 1, y, left));
	CHECK(xuiUpdate(f.context, 0.0f) == XUI_OK && f.clicks == 0 && f.closes == 0);
	REQUIRE(down(&f, mouse, type, x, y, left) && up(&f, mouse, type, x + 7, y, left));
	CHECK(xuiUpdate(f.context, 0.0f) == XUI_OK && f.clicks == 1 && f.closes == 1 &&
		f.closed == id && f.reason == XUI_TOAST_CLOSE_CLICK);
cleanup:
	dispose(&f);
}

static void rooted_geometry(void)
{
	fixture_t f = {0};
	xui_rect_t item;
	REQUIRE(open_fixture(&f, 640, 420, 1));
	REQUIRE(xuiWidgetSetRect(f.root, (xui_rect_t){5, 8, 100, 160}) == XUI_OK && show(&f, 0.0f, NULL) > 0);
	item = xuiToastGetItemRect(f.toast, 0);
	printf("rooted narrow: item=(%d,%d %dx%d)\n", item.fX, item.fY, item.fW, item.fH);
	CHECK(item.fW == 100 && inside(item, (xui_rect_t){5, 8, 100, 160}));
	REQUIRE(xuiSetViewportSize(f.context, 8, 10) == XUI_OK && xuiUpdate(f.context, 0.0f) == XUI_OK);
	item = xuiToastGetItemRect(f.toast, 0);
	printf("stale root in 8x10 viewport: item=(%d,%d %dx%d)\n", item.fX, item.fY, item.fW, item.fH);
	CHECK(item.fW == 3 && item.fH == 2 && inside(item, (xui_rect_t){0, 0, 8, 10}));
	CHECK(inside(xuiToastGetCloseRect(f.toast, 0), item));
cleanup:
	dispose(&f);
}

static void capture_and_contacts(void)
{
	fixture_t f = {0};
	xui_rect_t item;
	xui_widget slot;
	const int left = XUI_POINTER_BUTTON_LEFT, touch = XUI_POINTER_TYPE_TOUCH;
	const uint64_t mouse = XUI_POINTER_ID_MOUSE;
	int x, y, timed, sticky;
	REQUIRE(open_fixture(&f, 640, 420, 1));
	REQUIRE((timed = show(&f, 0.25f, clicked)) > 0);
	item = xuiToastGetItemRect(f.toast, 0);
	slot = xuiToastGetItemWidget(f.toast, 0);
	x = item.fX + 20;
	y = item.fY + 20;
	REQUIRE(down(&f, mouse, XUI_POINTER_TYPE_MOUSE, x, y, left) &&
		xuiSetPointerCapture(f.context, slot) == XUI_OK && move(&f, 0, 0, left));
	CHECK(xuiUpdate(f.context, 0.25f) == XUI_OK && f.closes == 1 && f.closed == timed &&
		f.reason == XUI_TOAST_CLOSE_TIMEOUT && f.clicks == 0);
	REQUIRE(xuiReleasePointerCapture(f.context, slot) == XUI_OK && up(&f, mouse, XUI_POINTER_TYPE_MOUSE, 0, 0, left));
	REQUIRE(xuiToastClear(f.toast) == XUI_OK && (sticky = show(&f, 0.0f, clicked)) > 0);
	f.closes = 0;
	REQUIRE(down(&f, 11, touch, x, y, left) && down(&f, 12, touch, x, y, left) && up(&f, 11, touch, x, y, left));
	CHECK(xuiUpdate(f.context, 0.0f) == XUI_OK && f.closes == 1 && f.closed == sticky && f.clicks == 1);
	REQUIRE(up(&f, 12, touch, x, y, left));
	CHECK(xuiUpdate(f.context, 0.0f) == XUI_OK && f.closes == 1 && f.clicks == 1);
	REQUIRE(xuiToastClear(f.toast) == XUI_OK && (timed = show(&f, 0.25f, NULL)) > 0);
	f.closes = 0;
	REQUIRE(move(&f, x, y, 0) && down(&f, 21, touch, x, y, left) &&
		xuiInputPointerCancelEx(f.context, 21, touch) == XUI_OK && xuiDispatchPendingEvents(f.context) == XUI_OK);
	CHECK(xuiUpdate(f.context, 1.0f) == XUI_OK && f.closes == 0);
	REQUIRE(move(&f, 0, 0, 0));
	CHECK(xuiUpdate(f.context, 0.25f) == XUI_OK && f.closes == 1 && f.closed == timed &&
		f.reason == XUI_TOAST_CLOSE_TIMEOUT);
cleanup:
	dispose(&f);
}

static void hidden_and_reentrant(void)
{
	fixture_t f = {.nested_status = XUI_ERROR};
	xui_rect_t item;
	const int type = XUI_POINTER_TYPE_MOUSE, left = XUI_POINTER_BUTTON_LEFT;
	int timed, sticky;
	REQUIRE(open_fixture(&f, 640, 420, 1));
	REQUIRE(show(&f, 0.0f, NULL) > 0 && (timed = show(&f, 0.25f, NULL)) > 0);
	REQUIRE(xuiWidgetSetVisible(xuiToastGetItemWidget(f.toast, 0), 0) == XUI_OK);
	CHECK(xuiUpdate(f.context, 0.25f) == XUI_OK && f.closes == 1 && f.closed == timed &&
		f.reason == XUI_TOAST_CLOSE_TIMEOUT);
	REQUIRE(xuiToastClear(f.toast) == XUI_OK);
	f.closes = 0;
	REQUIRE((sticky = show(&f, 0.0f, reentered)) > 0 && (timed = show(&f, 0.25f, NULL)) > 0);
	item = xuiToastGetItemRect(f.toast, 0);
	REQUIRE(down(&f, XUI_POINTER_ID_MOUSE, type, item.fX + 10, item.fY + 10, left) &&
		up(&f, XUI_POINTER_ID_MOUSE, type, item.fX + 10, item.fY + 10, left) && move(&f, 0, 0, 0));
	int updated = xuiUpdate(f.context, 0.125f);
	printf("click callback: outer=%d nested=%d clicks=%d closes=%d\n", updated, f.nested_status, f.clicks, f.closes);
	CHECK(updated == XUI_OK && f.nested_status == XUI_OK && f.clicks == 1 &&
		f.closes == 1 && f.closed == sticky && f.reason == XUI_TOAST_CLOSE_CLICK);
	CHECK(xuiUpdate(f.context, 0.125f) == XUI_OK && f.closes == 2 && f.closed == timed &&
		f.reason == XUI_TOAST_CLOSE_TIMEOUT);
	REQUIRE((sticky = show(&f, 0.0f, clicked)) > 0);
	REQUIRE(down(&f, XUI_POINTER_ID_MOUSE, type, item.fX + 10, item.fY + 10, left) &&
		up(&f, XUI_POINTER_ID_MOUSE, type, item.fX + 10, item.fY + 10, left) &&
		xuiWidgetSetVisible(xuiToastGetItemWidget(f.toast, 0), 0) == XUI_OK);
	CHECK(xuiUpdate(f.context, 0.0f) == XUI_OK && f.clicks == 2 && f.closes == 3 &&
		f.closed == sticky && f.reason == XUI_TOAST_CLOSE_CLICK);
cleanup:
	dispose(&f);
}

static void timeout_reentry(void)
{
	fixture_t f = {.nested_status = XUI_ERROR};
	xui_toast_metrics_t metrics;
	int first, queued;
	REQUIRE(open_fixture(&f, 640, 420, 1));
	REQUIRE(xuiToastGetMetrics(f.toast, &metrics) == XUI_OK);
	metrics.iMaxVisible = 2;
	REQUIRE(xuiToastSetMetrics(f.toast, &metrics) == XUI_OK &&
		xuiToastSetClose(f.toast, timeout_reentered, &f) == XUI_OK);
	REQUIRE((first = show(&f, 0.25f, NULL)) > 0 && show(&f, 0.0f, NULL) > 0 &&
		(queued = show(&f, 0.25f, NULL)) > 0 && xuiToastGetPendingCount(f.toast) == 1);
	int updated = xuiUpdate(f.context, 0.25f);
	printf("timeout callback: outer=%d nested=%d closes=%d active=%d pending=%d\n",
		updated, f.nested_status, f.closes, xuiToastGetActiveCount(f.toast), xuiToastGetPendingCount(f.toast));
	CHECK(updated == XUI_OK && f.nested_status == XUI_OK && f.replacement > 0 && f.closes == 1 &&
		f.closed == first && xuiToastGetPendingCount(f.toast) == 1);
	CHECK(xuiUpdate(f.context, 0.125f) == XUI_OK && f.closes == 1);
	CHECK(xuiUpdate(f.context, 0.125f) == XUI_OK && f.closes == 2 && f.closed == queued);
	CHECK(xuiUpdate(f.context, 0.25f) == XUI_OK && f.closes == 3 && f.closed == f.replacement &&
		f.reason == XUI_TOAST_CLOSE_TIMEOUT);
cleanup:
	dispose(&f);
}

static void hover_during_timeout_reflow(void)
{
	fixture_t f = {0};
	xui_rect_t hovered_rect, moved_rect;
	int first, hovered, x, y;
	REQUIRE(open_fixture(&f, 640, 420, 1));
	REQUIRE((first = show(&f, 0.25f, NULL)) > 0 && (hovered = show(&f, 0.25f, NULL)) > 0);
	REQUIRE(xuiUpdate(f.context, 0.125f) == XUI_OK && f.closes == 0);
	hovered_rect = xuiToastGetItemRect(f.toast, 1);
	x = hovered_rect.fX + hovered_rect.fW / 2;
	y = hovered_rect.fY + hovered_rect.fH / 2;
	REQUIRE(move(&f, x, y, 0) && xuiHitTest(f.context, x, y, XUI_WIDGET_HIT_DEFAULT) ==
		xuiToastGetItemWidget(f.toast, 1));
	REQUIRE(xuiUpdate(f.context, 0.125f) == XUI_OK);
	printf("hovered timeout reflow: closes=%d last=%d first=%d hovered=%d active=%d\n",
		f.closes, f.closed, first, hovered, xuiToastGetActiveCount(f.toast));
	REQUIRE(f.closes == 1 && f.closed == first && f.reason == XUI_TOAST_CLOSE_TIMEOUT &&
		xuiToastGetActiveCount(f.toast) == 1 && xuiToastGetExpireCount(f.toast) == 1);
	moved_rect = xuiToastGetItemRect(f.toast, 0);
	CHECK(moved_rect.fH > 0 && moved_rect.fY + moved_rect.fH <= y);
	CHECK(xuiUpdate(f.context, 0.0625f) == XUI_OK && f.closes == 1);
	CHECK(xuiUpdate(f.context, 0.0625f) == XUI_OK && f.closes == 2 && f.closed == hovered &&
		f.reason == XUI_TOAST_CLOSE_TIMEOUT && xuiToastGetExpireCount(f.toast) == 2);
cleanup:
	dispose(&f);
}

static void hover_entered_by_timeout_reflow(void)
{
	fixture_t f = {0};
	xui_rect_t first_rect, second_rect;
	int first, moved, x, y;
	REQUIRE(open_fixture(&f, 640, 420, 1));
	REQUIRE((first = show(&f, 0.25f, NULL)) > 0);
	REQUIRE((moved = xuiToastShow(f.toast, XUI_TOAST_TYPE_INFO, "Tall toast",
		"One\nTwo\nThree\nFour\nFive\nSix", 0.375f, NULL, NULL)) > 0);
	REQUIRE(xuiUpdate(f.context, 0.125f) == XUI_OK && f.closes == 0);
	first_rect = xuiToastGetItemRect(f.toast, 0);
	second_rect = xuiToastGetItemRect(f.toast, 1);
	x = first_rect.fX + first_rect.fW / 2;
	y = first_rect.fY + first_rect.fH;
	REQUIRE(y < second_rect.fY && move(&f, x, y, 0) && xuiGetHoverWidget(f.context) == f.root);
	REQUIRE(xuiUpdate(f.context, 0.125f) == XUI_OK && f.closes == 1 && f.closed == first &&
		f.reason == XUI_TOAST_CLOSE_TIMEOUT && xuiToastGetActiveCount(f.toast) == 1);
	REQUIRE(xuiHitTest(f.context, x, y, XUI_WIDGET_HIT_DEFAULT) == xuiToastGetItemWidget(f.toast, 0));
	REQUIRE(xuiUpdate(f.context, 1.0f) == XUI_OK);
	printf("stationary pointer after timeout reflow: closes=%d active=%d first=%d moved=%d last=%d\n",
		f.closes, xuiToastGetActiveCount(f.toast), first, moved, f.closed);
	REQUIRE(f.closes == 1 && xuiToastGetActiveCount(f.toast) == 1);

	REQUIRE(xuiSetViewportSize(f.context, 0, 0) == XUI_OK && xuiUpdate(f.context, 1.0f) == XUI_OK);
	CHECK(!xuiWidgetGetVisible(xuiToastGetItemWidget(f.toast, 0)) && f.closes == 1);
	REQUIRE(xuiSetViewportSize(f.context, 640, 420) == XUI_OK && xuiUpdate(f.context, 1.0f) == XUI_OK);
	REQUIRE(xuiWidgetGetVisible(xuiToastGetItemWidget(f.toast, 0)) && f.closes == 1);
	REQUIRE(xuiUpdate(f.context, 1.0f) == XUI_OK && f.closes == 1);

	REQUIRE(xuiInputPointerLeave(f.context) == XUI_OK && xuiDispatchPendingEvents(f.context) == XUI_OK);
	CHECK(xuiUpdate(f.context, 0.125f) == XUI_OK && f.closes == 1);
	CHECK(xuiUpdate(f.context, 0.125f) == XUI_OK && f.closes == 2 && f.closed == moved &&
		f.reason == XUI_TOAST_CLOSE_TIMEOUT && xuiToastGetExpireCount(f.toast) == 2);
cleanup:
	dispose(&f);
}

static void stationary_pointer_cover(void)
{
	fixture_t f = {0};
	xui_widget cover = NULL;
	xui_layout_stats_t layout = {.iSize = sizeof(layout)};
	int id, x, y;
	REQUIRE(open_fixture(&f, 640, 420, 1));
	REQUIRE((id = show(&f, 0.25f, NULL)) > 0);
	xui_rect_t rect = xuiToastGetItemRect(f.toast, 0);
	x = rect.fX + rect.fW / 2;
	y = rect.fY + rect.fH / 2;
	REQUIRE(xuiWidgetCreate(f.context, &cover) == XUI_OK &&
		xuiWidgetSetFlowMode(cover, XUI_FLOW_ABSOLUTE) == XUI_OK &&
		xuiWidgetSetRect(cover, rect) == XUI_OK &&
		xuiWidgetSetHitTestVisible(cover, 0) == XUI_OK &&
		xuiOverlayAttach(f.context, NULL, cover, XUI_LAYER_TOOLTIP, 512) == XUI_OK &&
		move(&f, x, y, 0) && xuiGetHoverWidget(f.context) == xuiToastGetItemWidget(f.toast, 0));
	REQUIRE(xuiUpdate(f.context, 0) == XUI_OK && xuiGetLayoutStats(f.context, &layout) == XUI_OK);
	uint32_t generation = layout.iGeneration;
	for (int i = 0; i < 128; ++i)
		REQUIRE(xuiUpdate(f.context, 0.125f) == XUI_OK);
	REQUIRE(xuiGetLayoutStats(f.context, &layout) == XUI_OK && layout.iGeneration == generation &&
		f.closes == 0);
	printf("128 paused ticks: layout generation %u -> %u\n", generation, layout.iGeneration);

	REQUIRE(xuiWidgetSetHitTestVisible(cover, 1) == XUI_OK &&
		xuiHitTest(f.context, x, y, XUI_WIDGET_HIT_DEFAULT) == cover);
	REQUIRE(xuiUpdate(f.context, 0.125f) == XUI_OK && f.closes == 0);
	REQUIRE(xuiWidgetSetHitTestVisible(cover, 0) == XUI_OK &&
		xuiUpdate(f.context, 1.0f) == XUI_OK && f.closes == 0);
	REQUIRE(xuiWidgetSetHitTestVisible(cover, 1) == XUI_OK &&
		xuiUpdate(f.context, 0.125f) == XUI_OK);
	CHECK(f.closes == 1 && f.closed == id && f.reason == XUI_TOAST_CLOSE_TIMEOUT);
cleanup:
	dispose(&f);
}

static void slot_click_through_survives_reflow(void)
{
	fixture_t f = {0};
	xui_toast_metrics_t metrics = {.iSize = sizeof(metrics)};
	const uint64_t mouse = XUI_POINTER_ID_MOUSE;
	const int type = XUI_POINTER_TYPE_MOUSE, left = XUI_POINTER_BUTTON_LEFT;
	REQUIRE(open_fixture(&f, 640, 420, 1));
	xui_widget slot = xuiToastGetItemWidget(f.toast, 0);
	REQUIRE(slot && !xuiWidgetGetEffectiveHitTestVisible(slot) &&
		xuiWidgetSetHitTestVisible(slot, 0) == XUI_OK);
	REQUIRE(xuiToastGetMetrics(f.toast, &metrics) == XUI_OK);
	metrics.iMaxVisible = 1;
	REQUIRE(xuiToastSetMetrics(f.toast, &metrics) == XUI_OK);
	int first = show(&f, 0.25f, clicked);
	int queued = show(&f, 0, clicked);
	REQUIRE(first > 0 && queued > 0 && xuiToastGetPendingCount(f.toast) == 1);
	xui_rect_t rect = xuiToastGetItemRect(f.toast, 0);
	int x = rect.fX + rect.fW / 2, y = rect.fY + rect.fH / 2;
	REQUIRE(xuiWidgetGetEffectiveVisible(slot) && !xuiWidgetGetHitTestVisible(slot) &&
		move(&f, x, y, 0) && xuiGetHoverWidget(f.context) == f.root);
	REQUIRE(down(&f, mouse, type, x, y, left) && up(&f, mouse, type, x, y, left) &&
		xuiUpdate(f.context, 0.25f) == XUI_OK && f.clicks == 0 &&
		f.closes == 1 && f.closed == first && f.reason == XUI_TOAST_CLOSE_TIMEOUT);
	REQUIRE(xuiToastGetPendingCount(f.toast) == 0 && xuiToastGetItemWidget(f.toast, 0) == slot);
	REQUIRE(xuiToastSetPlacement(f.toast, XUI_TOAST_PLACEMENT_BOTTOM_LEFT) == XUI_OK);
	rect = xuiToastGetItemRect(f.toast, 0);
	x = rect.fX + rect.fW / 2;
	y = rect.fY + rect.fH / 2;
	REQUIRE(xuiWidgetGetEffectiveVisible(slot) && !xuiWidgetGetHitTestVisible(slot) &&
		xuiHitTest(f.context, x, y, XUI_WIDGET_HIT_DEFAULT) == f.root);
	REQUIRE(xuiWidgetSetHitTestVisible(slot, 1) == XUI_OK &&
		xuiHitTest(f.context, x, y, XUI_WIDGET_HIT_DEFAULT) == slot);
	CHECK(down(&f, mouse, type, x, y, left) && up(&f, mouse, type, x, y, left) &&
		xuiUpdate(f.context, 0) == XUI_OK && f.clicks == 1 &&
		f.closes == 2 && f.closed == queued && f.reason == XUI_TOAST_CLOSE_CLICK &&
		!xuiWidgetGetEffectiveHitTestVisible(slot));
cleanup:
	dispose(&f);
}

static void accessible_query_budget(void)
{
	fixture_t f = {0};
	xui_accessible_node_t group = {.iSize = sizeof(group)}, action = {.iSize = sizeof(action)};
	xui_layout_stats_t layout = {.iSize = sizeof(layout)};
	REQUIRE(open_fixture(&f, 640, 420, 1));
	REQUIRE(show(&f, 0, clicked) > 0 && xuiUpdate(f.context, 0) == XUI_OK);
	xui_widget slot = xuiToastGetItemWidget(f.toast, 0);
	REQUIRE(xuiWidgetGetAccessibleNodeCount(slot) == 3 &&
		xuiWidgetGetAccessibleNode(slot, 0, &group) == XUI_OK &&
		xuiWidgetGetAccessibleNode(slot, 1, &action) == XUI_OK && action.iParentId == group.iId);
	uint64_t group_id = group.iId, action_id = action.iId;
	REQUIRE(xuiToastSetPlacement(f.toast, XUI_TOAST_PLACEMENT_TOP_LEFT) == XUI_OK &&
		xuiUpdate(f.context, 0) == XUI_OK && xuiGetLayoutStats(f.context, &layout) == XUI_OK);
	uint32_t generation = layout.iGeneration;
	int measured = xuiTestProxyGetTextMeasureCount(&f.proxy);
	for (int i = 0; i < 256; ++i) {
		REQUIRE(xuiWidgetGetAccessibleNodeCount(slot) == 3 &&
			xuiWidgetGetAccessibleNode(slot, 0, &group) == XUI_OK && group.iId == group_id &&
			xuiWidgetGetAccessibleNode(slot, 1, &action) == XUI_OK && action.iId == action_id &&
			xuiWidgetGetAccessibleNode(slot, 2, &action) == XUI_OK && action.iParentId == group_id);
	}
	REQUIRE(xuiGetLayoutStats(f.context, &layout) == XUI_OK && layout.iGeneration == generation &&
		xuiTestProxyGetTextMeasureCount(&f.proxy) == measured);
	puts("256 accessibility enumeration cycles: no layout or text measurement");
	REQUIRE(xuiToastClear(f.toast) == XUI_OK && show(&f, 0, clicked) > 0);
	REQUIRE(xuiToastGetItemWidget(f.toast, 0) == slot && xuiWidgetGetAccessibleNode(slot, 0, &group) == XUI_OK &&
		group.iId != group_id && xuiWidgetPerformAccessibleAction(slot, action_id,
		XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL) == XUI_ERROR_NOT_FOUND);
	CHECK(xuiUpdate(f.context, 0) == XUI_OK && f.clicks == 0 && xuiToastGetActiveCount(f.toast) == 1);
cleanup:
	dispose(&f);
}

static int slot_visible(fixture_t* f, int index)
{
	xui_widget slot = xuiToastGetItemWidget(f->toast, index);
	xui_rect_t rect = xuiToastGetItemRect(f->toast, index);
	return slot && xuiWidgetGetEffectiveVisible(slot) && rect.fW > 0 && rect.fH > 0;
}

static void lower_visible_limit(void)
{
	fixture_t f = {0};
	xui_toast_metrics_t metrics = {.iSize = sizeof(metrics)};
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	int first, timed, third, queued;
	REQUIRE(open_fixture(&f, 640, 420, 1));
	REQUIRE(xuiToastGetMetrics(f.toast, &metrics) == XUI_OK);
	metrics.iMaxVisible = 3;
	REQUIRE(xuiToastSetMetrics(f.toast, &metrics) == XUI_OK &&
		(first = show(&f, 0.0f, NULL)) > 0 &&
		(timed = xuiToastShow(f.toast, XUI_TOAST_TYPE_INFO, "Timed", "", 0.375f, clicked, &f)) > 0 &&
		(third = xuiToastShow(f.toast, XUI_TOAST_TYPE_INFO, "Third", "", 0.0f, NULL, NULL)) > 0 &&
		(queued = xuiToastShow(f.toast, XUI_TOAST_TYPE_INFO, "Queued", "", 0.0f, NULL, NULL)) > 0);
	REQUIRE(xuiUpdate(f.context, 0.125f) == XUI_OK &&
		xuiToastGetActiveCount(f.toast) == 3 && xuiToastGetPendingCount(f.toast) == 1 &&
		slot_visible(&f, 0) && slot_visible(&f, 1) && slot_visible(&f, 2));
	xui_widget focused = xuiToastGetItemWidget(f.toast, 2);
	xui_widget timed_slot = xuiToastGetItemWidget(f.toast, 1);
	REQUIRE(xuiWidgetSetFocusable(f.root, 1) == XUI_OK && xuiSetFocusWidget(f.context, f.root) == XUI_OK &&
		xuiWidgetSetFocusable(focused, 1) == XUI_OK && xuiSetFocusWidget(f.context, focused) == XUI_OK);
	REQUIRE(xuiDispatchPendingEvents(f.context) == XUI_OK &&
		xuiWidgetGetAccessibleNode(timed_slot, 1, &node) == XUI_OK);
	uint64_t old_action = node.iId;

	metrics.iMaxVisible = 1;
	REQUIRE(xuiToastSetMetrics(f.toast, &metrics) == XUI_OK);
	printf("visible after 3 -> 1: %d/%d/%d, active=%d, pending=%d, focus restored=%d\n",
		slot_visible(&f, 0), slot_visible(&f, 1), slot_visible(&f, 2),
		xuiToastGetActiveCount(f.toast), xuiToastGetPendingCount(f.toast), xuiGetFocusWidget(f.context) == f.root);
	CHECK(slot_visible(&f, 0) && !slot_visible(&f, 1) && !slot_visible(&f, 2));
	CHECK(xuiGetFocusWidget(f.context) == f.root);
	CHECK(xuiWidgetGetAccessibleNodeCount(timed_slot) == 0);
	if (!slot_visible(&f, 1))
		CHECK(xuiWidgetPerformAccessibleAction(timed_slot, old_action, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL) < 0);
	REQUIRE(xuiUpdate(f.context, 1.0f) == XUI_OK);
	REQUIRE(f.clicks == 0 && f.closes == 0 && xuiToastGetActiveCount(f.toast) == 3 && xuiToastGetPendingCount(f.toast) == 1);

	REQUIRE(xuiToastClose(f.toast, first) == XUI_OK && f.closed == first &&
		slot_visible(&f, 0) && !slot_visible(&f, 1));
	REQUIRE(xuiUpdate(f.context, 0.125f) == XUI_OK && f.closes == 1);
	REQUIRE(xuiUpdate(f.context, 0.125f) == XUI_OK && f.closes == 2 && f.closed == timed &&
		f.reason == XUI_TOAST_CLOSE_TIMEOUT && xuiToastGetPendingCount(f.toast) == 1);
	REQUIRE(xuiWidgetGetAccessibleNode(xuiToastGetItemWidget(f.toast, 0), 0, &node) == XUI_OK &&
		node.sName && !strcmp(node.sName, "Third"));
	metrics.iMaxVisible = 3;
	REQUIRE(xuiToastSetMetrics(f.toast, &metrics) == XUI_OK &&
		xuiToastGetActiveCount(f.toast) == 2 && xuiToastGetPendingCount(f.toast) == 0 &&
		slot_visible(&f, 0) && slot_visible(&f, 1));
	CHECK(xuiToastClose(f.toast, third) == XUI_OK && f.closed == third &&
		xuiToastClose(f.toast, queued) == XUI_OK && f.closed == queued);
cleanup:
	dispose(&f);
}

int main(void)
{
	puts("geometry"); geometry(); rooted_geometry();
	puts("pointer sequences"); pointer_sequences();
	puts("capture and contacts"); capture_and_contacts();
	puts("hidden and reentrant timers"); hidden_and_reentrant(); timeout_reentry();
	puts("hovered timeout reflow"); hover_during_timeout_reflow();
	puts("stationary pointer entered by timeout reflow"); hover_entered_by_timeout_reflow();
	puts("stationary pointer covered by another overlay"); stationary_pointer_cover();
	puts("click-through survives queue promotion and reflow"); slot_click_through_survives_reflow();
	puts("accessible query budget and slot reuse"); accessible_query_budget();
	puts("runtime visible limit"); lower_visible_limit();
	printf("xui_toast_bounds_test: %d failure(s)\n", failures);
	return failures != 0;
}
