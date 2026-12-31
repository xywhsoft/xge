#include "xui.h"
#include "xrt.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#endif

static int g_checks;
static int g_failures;

#define CHECK(expr) do { ++g_checks; if (!(expr)) { ++g_failures; \
	printf("FAIL line %d: %s\n", __LINE__, #expr); } } while (0)

static xui_widget add_widget(xui_context context, xui_widget parent, int index, int tab_stop)
{
	xui_widget widget = NULL;
	if (xuiWidgetCreate(context, &widget) != XUI_OK) return NULL;
	if (xuiWidgetSetFocusable(widget, index >= 0) != XUI_OK ||
		xuiWidgetSetTabStop(widget, tab_stop) != XUI_OK ||
		(index >= 0 && xuiWidgetSetTabIndex(widget, index) != XUI_OK) ||
		(parent != NULL && xuiWidgetAddChild(parent, widget) != XUI_OK)) {
		xuiWidgetDestroy(widget);
		return NULL;
	}
	return widget;
}

static void key_tab(xui_context context, int forward, xui_widget expected)
{
	uint32_t modifiers = forward ? 0 : XUI_MOD_SHIFT;
	CHECK(xuiInputKeyDown(context, XUI_KEY_TAB, modifiers) == XUI_OK);
	CHECK(xuiInputKeyUp(context, XUI_KEY_TAB, modifiers) == XUI_OK);
	CHECK(xuiGetFocusWidget(context) == expected);
	xuiClearEvents(context);
}

static void check_warm_allocation(xui_context context, xui_widget first, xui_widget second)
{
	xallocationbudget* budget = NULL;
	xallocationscope scope = {0};
	xallocationbudgetinfo info = {.Size = sizeof(info)};
	int result;
	xui_widget focused;
	CHECK(xuiSetFocusWidget(context, first) == XUI_OK);
	xuiClearEvents(context);
	CHECK(xrtAllocationBudgetCreate(1, &budget));
	if (budget == NULL) return;
	if (!xrtAllocationBudgetEnter(budget, &scope)) {
		CHECK(0);
		xrtAllocationBudgetFree(budget);
		return;
	}
	result = xuiFocusNext(context, 1);
	focused = xuiGetFocusWidget(context);
	CHECK(xrtAllocationBudgetLeave(&scope));
	CHECK(xrtAllocationBudgetInfo(budget, &info));
	xrtAllocationBudgetFree(budget);
	printf("Warm focus navigation: %llu rejected allocations, %zu peak bytes\n",
		(unsigned long long)info.Rejections, info.PeakBytes);
	CHECK(result == XUI_OK && focused == second);
	CHECK(info.Rejections == 0 && info.PeakBytes == 0);
	xrtClearError();
	xuiClearEvents(context);
}

static int redirect_focus(xui_widget widget, const xui_event_t* event, void* user)
{
	CHECK(xuiSetFocusWidget(xuiWidgetGetContext(widget), user) == XUI_OK);
	return event->iType == XUI_EVENT_TEXT ? XUI_OK : XUI_EVENT_DISPATCH_STOP;
}

static void check_focus_results(void)
{
	xui_context context = NULL;
	uint32_t flags = 0;
	CHECK(xuiCreate(&context) == XUI_OK);
	if (!context) return;
	xui_widget root = add_widget(context, NULL, -1, 0);
	CHECK(root && xuiSetRootWidget(context, root) == XUI_OK);
	xui_widget a = add_widget(context, root, 1, 1), b = add_widget(context, root, 2, 1);
	CHECK(a && b && xuiSetFocusWidget(context, a) == XUI_OK);
	CHECK(xuiWidgetSetEventHandler(a, XUI_EVENT_KEY_UP, redirect_focus, b) == XUI_OK);
	CHECK(xuiWidgetSetEventHandler(b, XUI_EVENT_TEXT, redirect_focus, a) == XUI_OK);
	CHECK(xuiHotKeyRegister(context, a, 'K', XUI_MOD_CTRL, redirect_focus, b) == XUI_OK);
	CHECK(xuiInputKeyUpEx(context, 'A', 0, &flags) == XUI_OK && xuiGetFocusWidget(context) == b &&
		flags == (XUI_INPUT_RESULT_FOCUS_CHANGED | XUI_INPUT_RESULT_CONSUMED));
	CHECK(xuiInputTextEx(context, 'x', &flags) == XUI_OK && xuiGetFocusWidget(context) == a &&
		flags == XUI_INPUT_RESULT_FOCUS_CHANGED);
	CHECK(xuiInputKeyDownEx(context, 'K', XUI_MOD_CTRL, &flags) == XUI_OK && xuiGetFocusWidget(context) == b &&
		flags == (XUI_INPUT_RESULT_FOCUS_CHANGED | XUI_INPUT_RESULT_CONSUMED | XUI_INPUT_RESULT_HOTKEY));
	CHECK(xuiInputKeyDownEx(context, 'K', XUI_MOD_CTRL, &flags) == XUI_OK &&
		flags == (XUI_INPUT_RESULT_CONSUMED | XUI_INPUT_RESULT_HOTKEY));
	CHECK(xuiInputTextEx(context, 0x110000u, &flags) == XUI_ERROR_INVALID_ARGUMENT && !flags);
	xuiDestroy(context);
}

static void check_overlay_order(void)
{
	xui_context context = NULL;
	CHECK(xuiCreate(&context) == XUI_OK);
	if (!context) return;
	xui_widget root = add_widget(context, NULL, -1, 0);
	CHECK(root && xuiSetRootWidget(context, root) == XUI_OK);
	xui_widget branch = add_widget(context, root, -1, 0);
	xui_widget owner = add_widget(context, branch, -1, 0);
	xui_widget overlay = add_widget(context, NULL, -1, 0);
	CHECK(xuiOverlayAttach(context, owner, overlay, XUI_LAYER_FLOATING, 0) == XUI_OK);
	xui_widget scope = xuiOverlayRoot(context);
	CHECK(xuiWidgetSetFocusScope(scope, 1) == XUI_OK);
	xui_widget a = add_widget(context, scope, 1, 1);
	xui_widget b = add_widget(context, overlay, 2, 1);
	xui_widget c = add_widget(context, scope, 3, 1);
	CHECK(a && b && c && xuiSetFocusWidget(context, a) == XUI_OK);
	key_tab(context, 1, b);
	key_tab(context, 1, c);
	CHECK(xuiWidgetSetEnabled(branch, 0) == XUI_OK);
	CHECK(xuiOverlayGetOwner(overlay) == owner && xuiSetFocusWidget(context, b) == XUI_ERROR_INVALID_STATE);
	key_tab(context, 0, a);
	CHECK(xuiWidgetSetEnabled(branch, 1) == XUI_OK && xuiWidgetSetVisible(owner, 0) == XUI_OK);
	key_tab(context, 1, c);
	CHECK(xuiWidgetSetVisible(owner, 1) == XUI_OK);
	key_tab(context, 0, b);
	CHECK(xuiWidgetSetFocusScope(overlay, 1) == XUI_OK);
	key_tab(context, 1, b);
	CHECK(xuiWidgetSetVisible(branch, 0) == XUI_OK && !xuiGetFocusWidget(context));
	CHECK(!(xuiWidgetGetInputState(b) & XUI_WIDGET_STATE_FOCUS) && xuiOverlayGetOwner(overlay) == owner);
	CHECK(xuiWidgetSetVisible(branch, 1) == XUI_OK && xuiSetFocusWidget(context, b) == XUI_OK);
	CHECK(xuiWidgetRemoveFromParent(branch) == XUI_OK && !xuiOverlayGetOwner(overlay) && !xuiGetFocusWidget(context));
	xuiWidgetDestroy(branch);
	xuiDestroy(context);
}

static void check_order(void)
{
	xui_context context = NULL;
	xui_widget root, automatic_a, low, branch, tie_a, tabless, automatic_b, maximum;
	xui_widget tie_b, hidden, disabled, tail;
	xui_widget order[7];
	int count = (int)(sizeof(order) / sizeof(order[0]));
	CHECK(xuiCreate(&context) == XUI_OK);
	if (context == NULL) return;
	CHECK(xuiFocusNext(context, 1) == XUI_OK && xuiGetFocusWidget(context) == NULL);
	root = add_widget(context, NULL, -1, 0);
	CHECK(root != NULL && xuiSetRootWidget(context, root) == XUI_OK);
	if (root == NULL || xuiGetRootWidget(context) != root) goto cleanup;
	automatic_a = add_widget(context, root, 0, 1);
	low = add_widget(context, root, 1, 1);
	branch = add_widget(context, root, -1, 0);
	CHECK(branch != NULL);
	if (branch == NULL) goto cleanup;
	tie_a = add_widget(context, branch, 2, 1);
	tabless = add_widget(context, branch, 1, 0);
	automatic_b = add_widget(context, branch, 0, 1);
	maximum = add_widget(context, branch, INT_MAX, 1);
	tie_b = add_widget(context, root, 2, 1);
	hidden = add_widget(context, root, -1, 0);
	disabled = add_widget(context, root, -1, 0);
	tail = add_widget(context, root, 0, 1);
	CHECK(automatic_a && low && tie_a && tabless && automatic_b && maximum && tie_b && hidden && disabled && tail);
	if (!hidden || !disabled) goto cleanup;
	CHECK(add_widget(context, hidden, 1, 1) != NULL && xuiWidgetSetVisible(hidden, 0) == XUI_OK);
	CHECK(add_widget(context, disabled, 1, 1) != NULL && xuiWidgetSetEnabled(disabled, 0) == XUI_OK);
	order[0] = low;
	order[1] = tie_a;
	order[2] = tie_b;
	order[3] = automatic_a;
	order[4] = automatic_b;
	order[5] = maximum;
	order[6] = tail;
	for (int i = 0; i < count; ++i) key_tab(context, 1, order[i]);
	key_tab(context, 1, order[0]);
	for (int i = count - 1; i >= 0; --i) key_tab(context, 0, order[i]);
	/* Unrelated resolved properties must not be rebuilt on focus changes. */
	xui_style_property_t prop = {.iSize = sizeof(prop), .sName = "tab.color",
		.tValue = {.iSize = sizeof(prop.tValue), .iType = XUI_STYLE_VALUE_COLOR, .iColor = 0x123456ff}};
	CHECK(xuiWidgetSetInlineStyle(low, &prop, 1) == XUI_OK);
	CHECK(xuiWidgetSetInlineStyle(tie_a, &prop, 1) == XUI_OK);
	check_warm_allocation(context, low, tie_a);
	CHECK(xuiSetFocusWidget(context, tabless) == XUI_OK);
	key_tab(context, 1, low);
	CHECK(xuiSetFocusWidget(context, tabless) == XUI_OK);
	key_tab(context, 0, tail);
	CHECK(xuiWidgetSetTabIndex(tie_b, 1) == XUI_OK);
	CHECK(xuiSetFocusWidget(context, low) == XUI_OK);
	key_tab(context, 1, tie_b);
	CHECK(xuiWidgetSetFocusScope(branch, 1) == XUI_OK);
	CHECK(xuiSetFocusWidget(context, maximum) == XUI_OK);
	key_tab(context, 1, tie_a);
	key_tab(context, 0, maximum);
	CHECK(xuiWidgetSetVisible(automatic_b, 0) == XUI_OK);
	CHECK(xuiWidgetSetTabStop(maximum, 0) == XUI_OK);
	key_tab(context, 0, tie_a);
	key_tab(context, 1, tie_a);
	CHECK(xuiWidgetSetTabStop(tie_a, 0) == XUI_OK);
	key_tab(context, 1, tie_a);

cleanup:
	xuiDestroy(context);
}

static int compare_double(const void* a, const void* b)
{
	double lhs = *(const double*)a;
	double rhs = *(const double*)b;
	return (lhs > rhs) - (lhs < rhs);
}

static double benchmark_microseconds(void)
{
#ifdef _WIN32
	static LARGE_INTEGER frequency;
	LARGE_INTEGER counter;
	if ((frequency.QuadPart > 0 || QueryPerformanceFrequency(&frequency)) &&
		QueryPerformanceCounter(&counter)) {
		return (double)counter.QuadPart * 1e6 / (double)frequency.QuadPart;
	}
#endif
	clock_t ticks = clock();
	return ticks == (clock_t)-1 ? -1.0 : (double)ticks * 1e6 / CLOCKS_PER_SEC;
}

static double sample_cost(int count)
{
	enum { SAMPLES = 5, PAIRS = 16 };
	xui_context context = NULL;
	xui_widget root, first = NULL, second = NULL;
	double samples[SAMPLES] = {0};
	int completed = 0;
	if (xuiCreate(&context) != XUI_OK) return -1.0;
	root = add_widget(context, NULL, -1, 0);
	if (root == NULL || xuiSetRootWidget(context, root) != XUI_OK) goto cleanup;
	for (int i = count; i > 0; --i) {
		xui_widget child = add_widget(context, root, i, 1);
		if (child == NULL) goto cleanup;
		if (i == 2) second = child;
		if (i == 1) first = child;
	}
	if (xuiSetFocusWidget(context, first) != XUI_OK) goto cleanup;
	if (xuiFocusNext(context, 1) != XUI_OK || xuiGetFocusWidget(context) != second ||
		xuiFocusNext(context, 0) != XUI_OK || xuiGetFocusWidget(context) != first) goto cleanup;
	for (int sample = 0; sample < SAMPLES; ++sample) {
		double start = benchmark_microseconds();
		for (int i = 0; i < PAIRS; ++i) {
			if (xuiFocusNext(context, 1) != XUI_OK || xuiGetFocusWidget(context) != second ||
				xuiFocusNext(context, 0) != XUI_OK || xuiGetFocusWidget(context) != first) goto cleanup;
			xuiClearEvents(context);
		}
		double end = benchmark_microseconds();
		if (start >= 0.0 && end >= start) samples[sample] = (end - start) / (2.0 * PAIRS);
	}
	completed = 1;

cleanup:
	xuiDestroy(context);
	qsort(samples, SAMPLES, sizeof(samples[0]), compare_double);
	return completed ? samples[SAMPLES / 2] : -1.0;
}

int main(int argc, char** argv)
{
	check_order();
	check_focus_results();
	check_overlay_order();
	if (argc == 2 && strcmp(argv[1], "--bench") == 0) {
		double small = sample_cost(2048);
		double large = sample_cost(8192);
		printf("Reverse-order tab traversal: %.2f us (2048), %.2f us (8192), %.2fx\n",
			small, large, small > 0.0 ? large / small : 0.0);
		/* A clock below sample resolution does not invalidate traversal. */
		CHECK(small >= 0.0 && large >= 0.0);
	}
	printf("Widget tab order: %d checks, %d failures\n", g_checks, g_failures);
	return g_failures != 0;
}
