#include "xui.h"
#include "xui_test_recorder.h"

#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
	fprintf(stderr, "ScrollView resources line %d: %s\n", __LINE__, #expr); \
	failed = 1; goto cleanup; \
} } while (0)

static const xui_scroll_view_desc_t desc = {
	.iSize = sizeof(desc), .iPolicyX = XUI_SCROLLBAR_POLICY_ALWAYS, .iPolicyY = XUI_SCROLLBAR_POLICY_ALWAYS,
	.fContentWidth = 500, .fContentHeight = 500, .fScrollbarSize = 12, .fWheelStep = 16,
};

static int constructor_failures(xui_context context, xui_widget root)
{
	xui_widget view = NULL;
	xallocationbudget* budget = NULL;
	xallocationscope scope = {0};
	xallocationbudgetinfo info = {.Size = sizeof(info)};
	int active = 0, failed = 0, rejects = 0;
	size_t limit = 1, failed_peak = 0;
	int children = xuiWidgetGetChildCount(root);

	CHECK(xuiScrollViewCreate(context, &view, &desc) == XUI_OK && view);
	CHECK(xuiWidgetAddChild(root, view) == XUI_OK);
	CHECK(xuiWidgetDestroyChecked(view) == XUI_OK);
	view = NULL;
	for (; limit <= 512u * 1024u; limit *= 2) {
		view = root;
		CHECK(xrtAllocationBudgetCreate(limit, &budget));
		active = xrtAllocationBudgetEnter(budget, &scope);
		CHECK(active);
		int status = xuiScrollViewCreate(context, &view, &desc);
		CHECK(xrtAllocationBudgetLeave(&scope));
		active = 0;
		CHECK(xrtAllocationBudgetInfo(budget, &info));
		CHECK(xuiWidgetGetChildCount(root) == children);
		if (status == XUI_OK) break;
		CHECK(status == XUI_ERROR_OUT_OF_MEMORY && view == NULL && info.Rejections > 0);
		CHECK(info.LiveBytes == 0 && info.LiveCount == 0);
		++rejects;
		if (info.PeakBytes > failed_peak) failed_peak = info.PeakBytes;
		xrtAllocationBudgetFree(budget);
		budget = NULL;
	}
	CHECK(rejects > 1 && failed_peak > 0 && view && view != root && budget);
	CHECK(xuiWidgetAddChild(root, view) == XUI_OK && xuiLayout(context) == XUI_OK);
	xui_widget frame = xuiScrollViewGetFrameWidget(view);
	xui_widget viewport = xuiScrollViewGetViewportWidget(view);
	xui_widget content = xuiScrollViewGetContentWidget(view);
	CHECK(frame && viewport && content && xuiWidgetGetParent(frame) == view &&
		xuiWidgetGetParent(viewport) == frame && xuiWidgetGetParent(content) == viewport);
	CHECK(xuiWidgetDestroyChecked(view) == XUI_OK);
	view = NULL;
	CHECK(xrtAllocationBudgetInfo(budget, &info) && info.LiveBytes == 0 && info.LiveCount == 0);
	printf("ScrollView create rollback: %d rejected budgets, largest failed peak=%zu bytes, success budget=%zu bytes\n",
		rejects, failed_peak, limit);
cleanup:
	if (active) (void)xrtAllocationBudgetLeave(&scope);
	if (view && view != root) xuiWidgetDestroy(view);
	if (budget) xrtAllocationBudgetFree(budget);
	return failed;
}

static int count_layout(xui_widget widget, xui_rect_t rect, void* user)
{
	(void)widget;
	(void)rect;
	++*(int*)user;
	return XUI_OK;
}

typedef struct layout_probe_t {
	xui_widget child;
	int calls;
} layout_probe_t;

static int arrange_probe(xui_widget widget, xui_rect_t rect, void* user)
{
	(void)rect;
	layout_probe_t* probe = user;
	++probe->calls;
	return xuiLayoutArrangeChild(widget, probe->child, (xui_rect_t){1, 1, 2, 2});
}

static int hot_scroll(xui_context context, xui_widget root, xui_test_recorder_t* proxy, int count,
	int report_only)
{
	xui_widget view = NULL, sample = NULL;
	xallocationbudget* budget = NULL;
	xallocationscope scope = {0};
	xallocationbudgetinfo info = {.Size = sizeof(info)};
	layout_probe_t probe = {0};
	int active = 0, failed = 0, completions = 0;
	enum { ITERATIONS = 256 };
	CHECK(xuiScrollViewCreate(context, &view, &desc) == XUI_OK && view);
	CHECK(xuiWidgetAddChild(root, view) == XUI_OK);
	CHECK(xuiWidgetSetRect(view, (xui_rect_t){20, 20, 180, 140}) == XUI_OK);
	xui_widget content = xuiScrollViewGetContentWidget(view);
	CHECK(content && xuiWidgetSetLayoutType(content, XUI_LAYOUT_MANUAL) == XUI_OK);
	for (int i = 0; i < count; ++i) {
		xui_widget child = NULL;
		CHECK(xuiWidgetCreate(context, &child) == XUI_OK && child);
		CHECK(xuiWidgetAddChild(content, child) == XUI_OK);
		CHECK(xuiWidgetSetRect(child, (xui_rect_t){32 + i % 40 * 10, 32 + i % 40 * 10, 8, 8}) == XUI_OK);
		CHECK(xuiWidgetSetLayoutCompleteCallback(child, count_layout, &completions) == XUI_OK);
		if (!sample) sample = child;
	}
	CHECK(xuiWidgetCreate(context, &probe.child) == XUI_OK && xuiWidgetAddChild(sample, probe.child) == XUI_OK);
	CHECK(xuiWidgetSetLayoutChildrenCallback(sample, arrange_probe, &probe) == XUI_OK);
	CHECK(xuiLayout(context) == XUI_OK && completions >= count && probe.calls > 0);
	CHECK(xuiScrollViewSetOffset(view, 0, 0) == XUI_OK);
	CHECK(xuiScrollViewSetOffset(view, 16, 16) == XUI_OK);
	xui_rect_t before = xuiWidgetGetWorldRect(sample);
	int measures = xuiTestRecorderGetTextMeasureCount(proxy);
	int shapes = xuiTestRecorderGetTextShapeCount(proxy);
	completions = 0;
	probe.calls = 0;
	CHECK(xrtAllocationBudgetCreate(1, &budget));
	active = xrtAllocationBudgetEnter(budget, &scope);
	CHECK(active);
	double start = xrtTimer();
	for (int i = 0; i < ITERATIONS; ++i) {
		float offset = (i & 1) ? 16.0f : 16.25f;
		CHECK(xuiScrollViewSetOffset(view, offset, offset) == XUI_OK);
		xui_rect_t after = xuiWidgetGetWorldRect(sample);
		CHECK(after.fX == before.fX && after.fY == before.fY);
	}
	double same_pixel_ms = (xrtTimer() - start) * 1000;
	CHECK(xrtAllocationBudgetLeave(&scope));
	active = 0;
	CHECK(xrtAllocationBudgetInfo(budget, &info) && info.PeakBytes == 0 && info.Rejections == 0);
	CHECK(completions == 0 && probe.calls == 0 && xuiTestRecorderGetTextMeasureCount(proxy) == measures &&
		xuiTestRecorderGetTextShapeCount(proxy) == shapes);
	printf("ScrollView same-pixel offsets: %d children, %d changes, %.3f ms, zero layout callbacks, allocations or text calls\n",
		count, ITERATIONS, same_pixel_ms);

	start = xrtTimer();
	for (int i = 0; i < ITERATIONS; ++i) {
		int offset = (i & 1) ? 16 : 0;
		CHECK(xuiScrollViewSetOffset(view, offset, offset) == XUI_OK);
		xui_rect_t after = xuiWidgetGetWorldRect(sample);
		CHECK(after.fX == before.fX + 16 - offset && after.fY == before.fY + 16 - offset);
	}
	printf("ScrollView whole-pixel translations: %d children, %d changes, %.3f ms, %d arrangements, %d completion callbacks\n",
		count, ITERATIONS, (xrtTimer() - start) * 1000, probe.calls, completions);
	CHECK(completions == count * ITERATIONS);
	CHECK(report_only || (probe.calls == 0 && xuiTestRecorderGetTextMeasureCount(proxy) == measures &&
		xuiTestRecorderGetTextShapeCount(proxy) == shapes));
cleanup:
	if (active) (void)xrtAllocationBudgetLeave(&scope);
	if (view) xuiWidgetDestroy(view);
	if (budget) xrtAllocationBudgetFree(budget);
	return failed;
}

int main(int argc, char** argv)
{
	xui_test_recorder_t proxy;
	xui_context context = NULL;
	xui_widget root = NULL;
	int failed = 0;
	int report_only = argc == 2 && strcmp(argv[1], "--report-only") == 0;
	CHECK(argc == 1 || report_only);
	xuiTestRecorderInit(&proxy);
	CHECK(xuiCreate(&context) == XUI_OK && context);
	CHECK(xuiTestRecord(context, &proxy.hooks) == XUI_OK && xuiSetViewportSize(context, 360, 270) == XUI_OK);
	CHECK(xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK);
	CHECK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK);
	CHECK(!constructor_failures(context, root));
	CHECK(!hot_scroll(context, root, &proxy, 1000, report_only));
	CHECK(!hot_scroll(context, root, &proxy, 10000, report_only));
cleanup:
	if (context) xuiDestroy(context);
	return failed;
}
