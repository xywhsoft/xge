#include "xui.h"
#include "xui_test_proxy.h"

#include <stdio.h>

#define CHECK(expr) do { if (!(expr)) { \
	fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #expr); \
	failed = 1; goto cleanup; \
} } while (0)

enum { HORIZONTAL, VERTICAL, AXES };

static const xui_scroll_frame_desc_t desc = {
	.iSize = sizeof(desc), .fContentWidth = 640, .fContentHeight = 480,
	.fOffsetX = 80, .fOffsetY = 70,
	.iPolicyX = XUI_SCROLLBAR_POLICY_ALWAYS, .iPolicyY = XUI_SCROLLBAR_POLICY_ALWAYS,
	.iScrollbarMode = XUI_SCROLLBAR_MODE_FULL, .fScrollbarSize = 16,
	.iCornerMode = XUI_SCROLL_FRAME_CORNER_AUTO, .iWheelAxis = XUI_WHEEL_AXIS_BOTH,
};

static const xui_rect_t frame_rect = {20, 20, 180, 140};
static const xui_rect_t viewport_world = {20, 20, 164, 124};

typedef struct fixture_t {
	xui_test_proxy_state_t proxy;
	xui_context context;
	xui_widget root, frame, viewport, bars[AXES];
	int changes;
} fixture_t;

typedef struct budget_t {
	xallocationbudget* handle;
	xallocationscope scope;
	int active;
} budget_t;

static int enter_budget(budget_t* budget, size_t limit)
{
	return xrtAllocationBudgetCreate(limit, &budget->handle) &&
		(budget->active = xrtAllocationBudgetEnter(budget->handle, &budget->scope));
}

static int leave_budget(budget_t* budget, xallocationbudgetinfo* info)
{
	if (!xrtAllocationBudgetLeave(&budget->scope)) return 0;
	budget->active = 0;
	*info = (xallocationbudgetinfo){.Size = sizeof(*info)};
	return xrtAllocationBudgetInfo(budget->handle, info);
}

static void free_budget(budget_t* budget)
{
	if (budget->active) (void)xrtAllocationBudgetLeave(&budget->scope);
	if (budget->handle) xrtAllocationBudgetFree(budget->handle);
}

static int init_fixture(fixture_t* f)
{
	xuiTestProxyInit(&f->proxy);
	return xuiCreate(&f->context) == XUI_OK &&
		xuiSetProxy(f->context, &f->proxy.tProxy) == XUI_OK &&
		xuiSetViewportSize(f->context, 520, 270) == XUI_OK &&
		xuiWidgetCreate(f->context, &f->root) == XUI_OK &&
		xuiSetRootWidget(f->context, f->root) == XUI_OK &&
		xuiWidgetSetLayoutType(f->root, XUI_LAYOUT_MANUAL) == XUI_OK;
}

static void frame_changed(xui_widget widget, float x, float y, void* user)
{
	(void)widget;
	(void)x;
	(void)y;
	++*(int*)user;
}

static int attach_frame(fixture_t* f, xui_widget frame)
{
	f->frame = frame;
	f->viewport = xuiScrollFrameGetViewportWidget(frame);
	f->bars[HORIZONTAL] = xuiScrollFrameGetHScrollBarWidget(frame);
	f->bars[VERTICAL] = xuiScrollFrameGetVScrollBarWidget(frame);
	xui_widget corner = xuiScrollFrameGetCornerWidget(frame);
	return xuiWidgetGetChildCount(frame) == 4 &&
		xuiWidgetGetParent(f->viewport) == frame && xuiWidgetGetParent(corner) == frame &&
		xuiWidgetGetParent(f->bars[HORIZONTAL]) == frame && xuiWidgetGetParent(f->bars[VERTICAL]) == frame &&
		xuiWidgetAddChild(f->root, frame) == XUI_OK && xuiWidgetSetRect(frame, frame_rect) == XUI_OK &&
		xuiScrollFrameSetChange(frame, frame_changed, &f->changes) == XUI_OK && xuiLayout(f->context) == XUI_OK;
}

static int same_rect(xui_rect_t a, xui_rect_t b)
{
	return a.fX == b.fX && a.fY == b.fY && a.fW == b.fW && a.fH == b.fH;
}

static int expect_state(const fixture_t* f, xui_rect_t viewport, float width, float height, float x, float y)
{
	xui_scroll_model_t model;
	if (xuiScrollFrameGetScrollSnapshot(f->frame, &model) != XUI_OK ||
		!same_rect(model.tViewportRect, viewport) || model.fContentWidth != width ||
		model.fContentHeight != height || model.fScrollX != x || model.fScrollY != y) return 0;
	const float pages[] = {viewport.fW, viewport.fH};
	const float extents[] = {width, height};
	const float values[] = {x, y};
	for (int i = 0; i < AXES; ++i) {
		float min, max, page;
		float expected_max = extents[i] > pages[i] ? extents[i] - pages[i] : 0;
		if (xuiScrollBarGetRange(f->bars[i], &min, &max, &page) != XUI_OK ||
			min != 0 || max != expected_max || page != pages[i] ||
			xuiScrollBarGetValue(f->bars[i]) != values[i]) return 0;
	}
	return 1;
}

static int constructor_trial(size_t limit, int reject, xallocationbudgetinfo* result)
{
	fixture_t f = {0};
	budget_t budget = {0};
	xui_widget frame = NULL;
	int failed = 0;
	*result = (xallocationbudgetinfo){0};
	CHECK(init_fixture(&f));
	/* Keep type registration and first-use context storage out of the quota. */
	CHECK(xuiScrollFrameCreate(f.context, &frame, &desc) == XUI_OK && frame);
	CHECK(xuiWidgetDestroyChecked(frame) == XUI_OK);
	int children = xuiWidgetGetChildCount(f.root);
	frame = f.root;
	CHECK(enter_budget(&budget, limit));
	int status = xuiScrollFrameCreate(f.context, &frame, &desc);
	CHECK(leave_budget(&budget, result));
	xrtErrorFree(xrtTakeError());
	if (reject) {
		printf("create quota %zu: status=%d peak=%zu live=%zu/%zu rejects=%llu\n", limit, status,
			result->PeakBytes, result->LiveBytes, result->LiveCount, (unsigned long long)result->Rejections);
		CHECK(status == XUI_ERROR_OUT_OF_MEMORY && frame == NULL && result->Rejections > 0);
		CHECK(result->LiveBytes == 0 && result->LiveCount == 0);
	} else {
		printf("create control %zu: status=%d peak=%zu live=%zu/%zu rejects=%llu\n", limit, status,
			result->PeakBytes, result->LiveBytes, result->LiveCount, (unsigned long long)result->Rejections);
		CHECK(status == XUI_OK && frame && frame != f.root && result->Rejections == 0);
	}
	CHECK(xuiWidgetGetChildCount(f.root) == children);
	if (reject) CHECK(xuiScrollFrameCreate(f.context, &frame, &desc) == XUI_OK && frame);
	CHECK(attach_frame(&f, frame));
	CHECK(xuiScrollFrameIsHScrollBarVisible(frame) && xuiScrollFrameIsVScrollBarVisible(frame) &&
		xuiScrollFrameIsCornerVisible(frame));
	CHECK(expect_state(&f, viewport_world, desc.fContentWidth, desc.fContentHeight,
		desc.fOffsetX, desc.fOffsetY));
	CHECK(xuiWidgetDestroyChecked(frame) == XUI_OK);
	frame = NULL;
	CHECK(xuiWidgetGetChildCount(f.root) == children);
	xallocationbudgetinfo after = {.Size = sizeof(after)};
	CHECK(xrtAllocationBudgetInfo(budget.handle, &after) && after.LiveBytes == 0 && after.LiveCount == 0);
cleanup:
	free_budget(&budget);
	if (frame && frame != f.root) xuiWidgetDestroy(frame);
	if (f.context) xuiDestroy(f.context);
	return failed;
}

static int constructor_failures(void)
{
	xallocationbudgetinfo baseline = {0}, result = {0};
	if (constructor_trial(512 * 1024, 0, &baseline)) return 1;
	if (baseline.PeakBytes <= 2) {
		fprintf(stderr, "create fixture: no allocatable construction stages\n");
		return 1;
	}
	int failures = constructor_trial(1, 1, &result);
	/* Probe intermediate stages and then deny the last increment of the measured peak. */
	for (size_t limit = 1024; limit < baseline.PeakBytes - 1; limit *= 2)
		failures |= constructor_trial(limit, 1, &result);
	failures |= constructor_trial(baseline.PeakBytes - 1, 1, &result);
	if (result.Rejections == 0 || result.PeakBytes == 0) {
		fprintf(stderr, "create fixture: near-peak probe did not reach partial construction\n");
		failures = 1;
	}
	return failures | constructor_trial(baseline.PeakBytes, 0, &result);
}

static int sync(fixture_t* f, int range)
{
	/* The shrink clamps both old values; the alternate path changes only values. */
	return range ? xuiScrollFrameSetContentSize(f->frame, 180, 148) :
		xuiScrollFrameSetOffset(f->frame, 110, 125);
}

typedef struct value_events_t {
	const fixture_t* fixture;
	int count[AXES];
	float last[AXES];
} value_events_t;

static void observe_value(xui_context context, xui_widget widget, const xui_accessibility_event_t* event, void* user)
{
	(void)context;
	value_events_t* values = user;
	if (event->iType != XUI_ACCESSIBLE_EVENT_VALUE_CHANGED) return;
	for (int i = 0; i < AXES; ++i) {
		if (widget != values->fixture->bars[i]) continue;
		++values->count[i];
		values->last[i] = xuiScrollBarGetValue(widget);
	}
}

static int sync_failure(int range, int late)
{
	fixture_t f = {0};
	budget_t budget = {0};
	xallocationbudgetinfo info;
	value_events_t events = {.fixture = &f};
	int failed = 0;
	CHECK(init_fixture(&f));
	xui_widget frame = NULL;
	CHECK(xuiScrollFrameCreate(f.context, &frame, &desc) == XUI_OK && frame);
	CHECK(attach_frame(&f, frame));
	xui_rect_t viewport = xuiWidgetGetWorldRect(f.viewport);
	CHECK(same_rect(viewport, viewport_world));
	CHECK(expect_state(&f, viewport, 640, 480, 80, 70));
	int frame_changes = xuiScrollFrameGetChangeCount(frame);
	int h_changes = xuiScrollBarGetChangeCount(f.bars[HORIZONTAL]);
	int v_changes = xuiScrollBarGetChangeCount(f.bars[VERTICAL]);
	if (late) {
		/* Normally the frame damage covers both bars. Shift V temporarily so only
		 * its damage needs another slot, after H can update inside frame damage. */
		xui_rect_t shifted = xuiWidgetGetRect(f.bars[VERTICAL]);
		shifted.fX = 235;
		CHECK(xuiWidgetSetRect(f.bars[VERTICAL], shifted) == XUI_OK);
		xui_rect_t world = xuiWidgetGetWorldRect(f.bars[VERTICAL]);
		CHECK(world.fX > frame_rect.fX + frame_rect.fW && world.fX + world.fW < 480);
	}
	CHECK(xuiUpdate(f.context, 0) == XUI_OK); /* Drain setup events before installing the observer. */
	CHECK(xuiSetAccessibilityEventCallback(f.context, observe_value, &events) == XUI_OK);
	xuiClearDamage(f.context);
	int points = late ? 7 : 8;
	for (int i = 0; i < points; ++i)
		CHECK(xuiInvalidateRect(f.context, (xui_rect_i_t){480, 8 + 4 * i, 1, 1}) == XUI_OK);
	CHECK(xuiGetDamageRects(f.context, NULL, 0) == points);
	CHECK(enter_budget(&budget, 1));
	int status = sync(&f, range);
	CHECK(leave_budget(&budget, &info));
	xrtErrorFree(xrtTakeError());
	int damage = xuiGetDamageRects(f.context, NULL, 0);
	int h_delta = xuiScrollBarGetChangeCount(f.bars[HORIZONTAL]) - h_changes;
	int v_delta = xuiScrollBarGetChangeCount(f.bars[VERTICAL]) - v_changes;
	printf("sync %s %s: status=%d rejects=%llu peak=%zu damage=%d->%d bar write deltas=(%d,%d)\n",
		range ? "extent" : "offset", late ? "disjoint V" : "ordinary geometry", status,
		(unsigned long long)info.Rejections, info.PeakBytes, points, damage, h_delta, v_delta);
	if (info.Rejections == 0)
		fprintf(stderr, "sync fixture: damage did not need a fresh allocation\n");
	CHECK(info.Rejections > 0 && status == XUI_ERROR_OUT_OF_MEMORY);
	CHECK(info.LiveBytes == 0 && info.LiveCount == 0);
	CHECK(expect_state(&f, viewport, 640, 480, 80, 70));
	CHECK(f.changes == 0 && xuiScrollFrameGetChangeCount(frame) == frame_changes);
	CHECK(xuiUpdate(f.context, 0) == XUI_OK);
	printf("  post-fault XUI value events: H=%d (last=%g) V=%d (last=%g)\n",
		events.count[HORIZONTAL], events.last[HORIZONTAL], events.count[VERTICAL], events.last[VERTICAL]);
	if (!late) CHECK(damage == points);
	CHECK(h_delta == 0 && v_delta == 0 &&
		events.count[HORIZONTAL] == 0 && events.count[VERTICAL] == 0);

	events.count[HORIZONTAL] = events.count[VERTICAL] = 0;
	xuiClearDamage(f.context);
	CHECK(sync(&f, range) == XUI_OK);
	CHECK(expect_state(&f, viewport, range ? 180 : 640, range ? 148 : 480,
		range ? 16 : 110, range ? 24 : 125));
	CHECK(xuiLayout(f.context) == XUI_OK && expect_state(&f, viewport, range ? 180 : 640,
		range ? 148 : 480, range ? 16 : 110, range ? 24 : 125));
	CHECK(xuiUpdate(f.context, 0) == XUI_OK && events.count[HORIZONTAL] == 1 && events.count[VERTICAL] == 1);
	CHECK(f.changes == 0 && xuiScrollFrameGetChangeCount(frame) == frame_changes);
cleanup:
	free_budget(&budget);
	if (f.context) {
		(void)xuiSetAccessibilityEventCallback(f.context, NULL, NULL);
		xuiDestroy(f.context);
	}
	return failed;
}

typedef struct layout_probe_t {
	xui_widget child;
	int arrangements, completions;
} layout_probe_t;

static int arrange_child(xui_widget widget, xui_rect_t rect, void* user)
{
	(void)rect;
	layout_probe_t* probe = user;
	++probe->arrangements;
	return xuiLayoutArrangeChild(widget, probe->child, (xui_rect_t){1, 1, 2, 2});
}

static int complete_child(xui_widget widget, xui_rect_t rect, void* user)
{
	(void)widget;
	(void)rect;
	++((layout_probe_t*)user)->completions;
	return XUI_OK;
}

static int warm_cost(int children)
{
	enum { ITERATIONS = 256 };
	fixture_t f = {0};
	budget_t budget = {0};
	xallocationbudgetinfo info;
	layout_probe_t probe = {0};
	xui_widget frame = NULL, sample = NULL;
	int failed = 0;
	CHECK(init_fixture(&f));
	CHECK(xuiScrollFrameCreate(f.context, &frame, &desc) == XUI_OK && frame && attach_frame(&f, frame));
	for (int i = 0; i < children; ++i) {
		xui_widget child = NULL;
		CHECK(xuiWidgetCreate(f.context, &child) == XUI_OK && xuiWidgetAddChild(f.viewport, child) == XUI_OK);
		CHECK(xuiWidgetSetRect(child, (xui_rect_t){4 + i % 30 * 5, 4 + i % 22 * 5, 4, 4}) == XUI_OK);
		CHECK(xuiWidgetSetLayoutCompleteCallback(child, complete_child, &probe) == XUI_OK);
		if (!sample) sample = child;
	}
	CHECK(xuiWidgetCreate(f.context, &probe.child) == XUI_OK && xuiWidgetAddChild(sample, probe.child) == XUI_OK);
	CHECK(xuiWidgetSetLayoutChildrenCallback(sample, arrange_child, &probe) == XUI_OK);
	CHECK(xuiLayout(f.context) == XUI_OK && probe.arrangements > 0 && probe.completions >= children);
	CHECK(xuiScrollFrameSetOffset(frame, 17, 28) == XUI_OK);
	CHECK(xuiScrollFrameSetOffset(frame, 16, 27) == XUI_OK && xuiRenderPrepare(f.context) == XUI_OK);
	xui_rect_t sample_before = xuiWidgetGetWorldRect(probe.child);
	xui_rect_t viewport = xuiWidgetGetWorldRect(f.viewport);
	xui_layout_stats_t before = {.iSize = sizeof(before)}, after = {.iSize = sizeof(after)};
	CHECK(xuiGetLayoutStats(f.context, &before) == XUI_OK && before.bStabilized);
	int measures = xuiTestProxyGetTextMeasureCount(&f.proxy);
	int shapes = xuiTestProxyGetTextShapeCount(&f.proxy);
	int changes = xuiScrollFrameGetChangeCount(frame);
	probe.arrangements = probe.completions = 0;
	xuiClearDamage(f.context);
	CHECK(enter_budget(&budget, 1));
	double start = xrtTimer();
	for (int i = 0; i < ITERATIONS; ++i) {
		CHECK(xuiScrollFrameSetOffset(frame, 16, 27) == XUI_OK);
		CHECK(xuiScrollFrameSetContentSize(frame, 640, 480) == XUI_OK);
	}
	double noop_ms = (xrtTimer() - start) * 1000;
	CHECK(!xuiHasDamage(f.context));
	start = xrtTimer();
	for (int i = 0; i < ITERATIONS; ++i) {
		float dx = (i & 1) ? 16.0f : 16.25f;
		float dy = (i & 1) ? 27.0f : 27.5f;
		CHECK(xuiScrollFrameSetOffset(frame, dx, dy) == XUI_OK);
		CHECK(expect_state(&f, viewport, 640, 480, dx, dy));
	}
	double fractional_ms = (xrtTimer() - start) * 1000;
	start = xrtTimer();
	for (int i = 0; i < ITERATIONS; ++i) {
		float dx = (i & 1) ? 16 : 32;
		float dy = (i & 1) ? 27 : 52;
		CHECK(xuiScrollFrameSetOffset(frame, dx, dy) == XUI_OK);
		CHECK(expect_state(&f, viewport, 640, 480, dx, dy));
	}
	double whole_ms = (xrtTimer() - start) * 1000;
	CHECK(xuiHasDamage(f.context));
	CHECK(leave_budget(&budget, &info));
	/* The test proxy allocates draw contexts; prepare outside the setter quota.
	 * Keep the callback probes active to catch layout deferred by the setters. */
	CHECK(xuiRenderPrepare(f.context) == XUI_OK);
	CHECK(xuiGetLayoutStats(f.context, &after) == XUI_OK);
	int measured = xuiTestProxyGetTextMeasureCount(&f.proxy) - measures;
	int shaped = xuiTestProxyGetTextShapeCount(&f.proxy) - shapes;
	printf("warm %d children x %d: no-op pairs %.3f ms, fractional %.3f ms, whole %.3f ms; "
		"arrange=%d complete=%d measure=%d shape=%d peak=%zu rejects=%llu\n",
		children, ITERATIONS, noop_ms, fractional_ms, whole_ms, probe.arrangements, probe.completions,
		measured, shaped, info.PeakBytes, (unsigned long long)info.Rejections);
	CHECK(info.PeakBytes == 0 && info.Rejections == 0 && info.LiveCount == 0);
	CHECK(probe.arrangements == 0 && probe.completions == 0 && measured == 0 && shaped == 0);
	CHECK(after.iGeneration == before.iGeneration && same_rect(xuiWidgetGetWorldRect(probe.child), sample_before));
	CHECK(f.changes == 0 && xuiScrollFrameGetChangeCount(frame) == changes);
cleanup:
	free_budget(&budget);
	if (f.context) xuiDestroy(f.context);
	return failed;
}

int main(void)
{
	int failed = constructor_failures();
	for (int range = 0; range < 2; ++range)
		for (int late = 0; late < 2; ++late)
			failed |= sync_failure(range, late);
	failed |= warm_cost(1000);
	failed |= warm_cost(10000);
	return failed;
}
