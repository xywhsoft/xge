#include "xui.h"
#include "xui_test_proxy.h"

#include <stdio.h>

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

static int hot_scroll(xui_context context, xui_widget root, xui_test_proxy_state_t* proxy, int count)
{
	xui_widget view = NULL, sample = NULL;
	xallocationbudget* budget = NULL;
	xallocationscope scope = {0};
	xallocationbudgetinfo info = {.Size = sizeof(info)};
	int active = 0, failed = 0, layouts = 0;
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
		CHECK(xuiWidgetSetLayoutCompleteCallback(child, count_layout, &layouts) == XUI_OK);
		if (!sample) sample = child;
	}
	CHECK(xuiLayout(context) == XUI_OK && layouts >= count);
	CHECK(xuiScrollViewSetOffset(view, 0, 0) == XUI_OK);
	CHECK(xuiScrollViewSetOffset(view, 16, 16) == XUI_OK);
	xui_rect_t before = xuiWidgetGetWorldRect(sample);
	int measures = xuiTestProxyGetTextMeasureCount(proxy);
	int shapes = xuiTestProxyGetTextShapeCount(proxy);
	layouts = 0;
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
	CHECK(layouts == 0 && xuiTestProxyGetTextMeasureCount(proxy) == measures &&
		xuiTestProxyGetTextShapeCount(proxy) == shapes);
	printf("ScrollView same-pixel offsets: %d children, %d changes, %.3f ms, zero layout callbacks, allocations or text calls\n",
		count, ITERATIONS, same_pixel_ms);

	start = xrtTimer();
	for (int i = 0; i < ITERATIONS; ++i) {
		int offset = (i & 1) ? 16 : 0;
		CHECK(xuiScrollViewSetOffset(view, offset, offset) == XUI_OK);
		xui_rect_t after = xuiWidgetGetWorldRect(sample);
		CHECK(after.fX == before.fX + 16 - offset && after.fY == before.fY + 16 - offset);
	}
	printf("ScrollView whole-pixel translations: %d children, %d changes, %.3f ms, %d layout callbacks\n",
		count, ITERATIONS, (xrtTimer() - start) * 1000, layouts);
cleanup:
	if (active) (void)xrtAllocationBudgetLeave(&scope);
	if (view) xuiWidgetDestroy(view);
	if (budget) xrtAllocationBudgetFree(budget);
	return failed;
}

int main(void)
{
	xui_test_proxy_state_t proxy;
	xui_context context = NULL;
	xui_widget root = NULL;
	int failed = 0;
	xuiTestProxyInit(&proxy);
	CHECK(xuiCreate(&context) == XUI_OK && context);
	CHECK(xuiSetProxy(context, &proxy.tProxy) == XUI_OK && xuiSetViewportSize(context, 360, 270) == XUI_OK);
	CHECK(xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK);
	CHECK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK);
	CHECK(!constructor_failures(context, root));
	CHECK(!hot_scroll(context, root, &proxy, 1000));
	CHECK(!hot_scroll(context, root, &proxy, 10000));
cleanup:
	if (context) xuiDestroy(context);
	return failed;
}
