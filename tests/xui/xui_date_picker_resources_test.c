#include "xui_internal.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>

#define EXPECT(expr) do { if (!(expr)) { \
	fprintf(stderr, "DatePicker resources line %d: %s\n", __LINE__, #expr); \
	failed = 1; \
} } while (0)
#define CHECK(expr) do { if (!(expr)) { \
	fprintf(stderr, "DatePicker resources line %d: %s\n", __LINE__, #expr); \
	failed = 1; goto cleanup; \
} } while (0)

static const xui_date_picker_desc_t desc = {
	.iSize = sizeof(desc), .iMode = XUI_DATE_PICKER_MODE_DATETIME_RANGE, .bNullable = 1,
};

static int attach_picker(xui_context context, xui_widget root, xui_widget* picker)
{
	return xuiDatePickerCreate(context, picker, &desc) == XUI_OK && *picker &&
		xuiWidgetAddChild(root, *picker) == XUI_OK &&
		xuiWidgetSetRect(*picker, (xui_rect_t){250, 100, 250, 28}) == XUI_OK &&
		xuiLayout(context) == XUI_OK;
}

static int constructor_failures(xui_context context, xui_widget root)
{
	xui_widget picker = NULL;
	xallocationbudget* budget = NULL;
	xallocationscope scope = {0};
	xallocationbudgetinfo info = {.Size = sizeof(info)};
	int active = 0, failed = 0, rejected = 0;
	size_t peak = 0;
	int children = xuiWidgetGetChildCount(root);

	/* Register the context-owned types and style keys before measuring widget ownership. */
	CHECK(xuiDatePickerCreate(context, &picker, &desc) == XUI_OK && picker);
	CHECK(xuiWidgetDestroyChecked(picker) == XUI_OK);
	picker = NULL;
	for (size_t limit = 1; limit <= 512u * 1024u; limit *= 2) {
		picker = root;
		CHECK(xrtAllocationBudgetCreate(limit, &budget));
		CHECK((active = xrtAllocationBudgetEnter(budget, &scope)));
		int status = xuiDatePickerCreate(context, &picker, &desc);
		CHECK(xrtAllocationBudgetLeave(&scope));
		active = 0;
		CHECK(xrtAllocationBudgetInfo(budget, &info));
		CHECK(xuiWidgetGetChildCount(root) == children);
		if (status == XUI_OK) break;
		EXPECT(status == XUI_ERROR_OUT_OF_MEMORY && picker == NULL && info.Rejections > 0);
		EXPECT(info.LiveBytes == 0 && info.LiveCount == 0);
		CHECK(picker == NULL);
		++rejected;
		xrtAllocationBudgetFree(budget);
		budget = NULL;
	}
	CHECK(rejected > 1 && picker && picker != root && budget && info.PeakBytes > 1);
	peak = info.PeakBytes;
	xui_widget popup = xuiDatePickerGetPopupWidget(picker);
	xui_widget panel = xuiDatePickerGetPanelWidget(picker);
	CHECK(popup && panel && xuiPopupGetContentWidget(popup) == panel && !xuiDatePickerIsOpen(picker));
	CHECK(xuiWidgetDestroyChecked(picker) == XUI_OK);
	picker = NULL;
	CHECK(xrtAllocationBudgetInfo(budget, &info) && info.LiveBytes == 0 && info.LiveCount == 0);
	xrtAllocationBudgetFree(budget);
	budget = NULL;

	CHECK(xrtAllocationBudgetCreate(peak - 1, &budget));
	CHECK((active = xrtAllocationBudgetEnter(budget, &scope)));
	picker = root;
	int status = xuiDatePickerCreate(context, &picker, &desc);
	CHECK(xrtAllocationBudgetLeave(&scope));
	active = 0;
	CHECK(status == XUI_ERROR_OUT_OF_MEMORY && picker == NULL);
	CHECK(xrtAllocationBudgetInfo(budget, &info) && info.Rejections > 0 && info.PeakBytes > 0);
	EXPECT(info.LiveBytes == 0 && info.LiveCount == 0 && xuiWidgetGetChildCount(root) == children);
	CHECK(attach_picker(context, root, &picker));
	CHECK(xuiDatePickerOpen(picker) == XUI_OK && xuiDatePickerIsOpen(picker));
	CHECK(xuiGetFocusWidget(context) == xuiDatePickerGetPanelWidget(picker));
	printf("DatePicker warm construction: %d rejected budgets; late rejection at %zu bytes\n", rejected + 1, peak - 1);
cleanup:
	if (active) (void)xrtAllocationBudgetLeave(&scope);
	if (picker && picker != root) xuiWidgetDestroy(picker);
	if (budget) xrtAllocationBudgetFree(budget);
	return failed;
}

enum mutation { OPEN, RESIZE, RANGE, VALUE, CLEAR_VALUE, LIMITS, CLEAR_LIMITS, FORMAT, SEPARATOR, PRECISION, WEEK_START,
	METRICS, COLORS, BORDER_COLORS, ARROW_COLORS };

static const char* const mutation_names[] = {"open", "resize", "range", "value", "clear value", "limits", "clear limits",
	"format", "separator", "precision", "week start", "metrics", "colors", "border colors", "arrow colors"};

static const uint32_t new_colors[] = {
	0x112233ffu, 0x223344ffu, 0x334455ffu, 0x445566ffu, 0x556677ffu, 0x667788ffu,
	0x778899ffu, 0x8899aaffu, 0x99aabbffu, 0x223355ffu, 0x335577ffu,
};

static int read_style(xui_widget picker, float* border, uint32_t values[11])
{
	return xuiDatePickerGetMetrics(picker, border) == XUI_OK &&
		xuiDatePickerGetColors(picker, &values[0], &values[1], &values[2], &values[3], &values[4], &values[5]) == XUI_OK &&
		xuiDatePickerGetBorderColors(picker, &values[6], &values[7], &values[8]) == XUI_OK &&
		xuiDatePickerGetArrowColors(picker, &values[9], &values[10]) == XUI_OK;
}

static int mutate(xui_widget picker, enum mutation kind, float width, float height, xtime start, xtime end, int week_start)
{
	switch (kind) {
	case OPEN: return xuiDatePickerOpen(picker);
	case RESIZE: return xuiDatePickerSetPopupSize(picker, width + 24, height + 12);
	case RANGE: return xuiDatePickerSetRangeValue(picker, start, end);
	case VALUE: return xuiDatePickerSetValue(picker, start);
	case CLEAR_VALUE: return xuiDatePickerClearValue(picker);
	case LIMITS: return xuiDatePickerSetLimits(picker, start, end);
	case CLEAR_LIMITS: return xuiDatePickerClearLimits(picker);
	case FORMAT: return xuiDatePickerSetFormat(picker, "dd/mm/yyyy hh:nn");
	case SEPARATOR: return xuiDatePickerSetRangeSeparator(picker, " / ");
	case PRECISION: return xuiDatePickerSetShowSecond(picker, 1);
	case WEEK_START: return xuiDatePickerSetFirstDayOfWeek(picker, week_start);
	case METRICS: return xuiDatePickerSetMetrics(picker, 3);
	case COLORS: return xuiDatePickerSetColors(picker, new_colors[0], new_colors[1], new_colors[2], new_colors[3],
		new_colors[4], new_colors[5]);
	case BORDER_COLORS: return xuiDatePickerSetBorderColors(picker, new_colors[6], new_colors[7], new_colors[8]);
	case ARROW_COLORS: return xuiDatePickerSetArrowColors(picker, new_colors[9], new_colors[10]);
	}
	return XUI_ERROR_INVALID_ARGUMENT;
}

typedef struct mutation_events_t {
	xui_widget picker;
	xui_widget panel;
	int values;
	int trees;
} mutation_events_t;

static void mutation_event(xui_context context, xui_widget widget, const xui_accessibility_event_t* event, void* user)
{
	(void)context;
	mutation_events_t* events = user;
	if (widget == events->picker && event->iType == XUI_ACCESSIBLE_EVENT_VALUE_CHANGED) ++events->values;
	if (widget == events->panel && event->iType == XUI_ACCESSIBLE_EVENT_TREE_CHANGED) ++events->trees;
}

static int start_hour(xui_widget panel, xui_accessible_node_t* node)
{
	int count = xuiWidgetGetAccessibleNodeCount(panel);
	for (int i = 0; i < count; ++i) {
		*node = (xui_accessible_node_t){.iSize = sizeof(*node)};
		if (xuiWidgetGetAccessibleNode(panel, i, node) == XUI_OK &&
		    node->sName && strcmp(node->sName, "Start hour") == 0) return 1;
	}
	return 0;
}

static int mutation_failure(xui_context context, xui_widget root, enum mutation kind)
{
	xui_widget picker = NULL;
	xallocationbudget* budget = NULL;
	xallocationscope scope = {0};
	xallocationbudgetinfo info = {.Size = sizeof(info)};
	xtime date;
	int active = 0, failed = 0, status, has_min = 0, has_max = 0;
	float width = 0, height = 0, check_width, check_height;
	float border, check_border;
	uint32_t colors[11], check_colors[11];
	xtime check_start, check_end, check_min, check_max;
	CHECK(xrtDate(2026, 5, 18, &date));
	const xtime start = date + 9 * XRT_TIME_HOUR, end = date + XRT_TIME_DAY + 10 * XRT_TIME_HOUR;
	const xtime new_start = start + 7 * XRT_TIME_DAY, new_end = end + 7 * XRT_TIME_DAY;
	const xtime old_min = start - 28 * XRT_TIME_DAY, old_max = end + 28 * XRT_TIME_DAY;

	CHECK(attach_picker(context, root, &picker));
	CHECK(xuiDatePickerSetLimits(picker, old_min, old_max) == XUI_OK);
	CHECK(xuiDatePickerSetShowSecond(picker, 0) == XUI_OK);
	CHECK(xuiDatePickerSetRangeValue(picker, start, end) == XUI_OK);
	CHECK(xuiDatePickerGetRangeValue(picker, &check_start, &check_end) == XUI_OK &&
		check_start == start && check_end == end);
	CHECK(xuiDatePickerGetPopupSize(picker, &width, &height) == XUI_OK);
	CHECK(read_style(picker, &border, colors));
	xui_widget popup = xuiDatePickerGetPopupWidget(picker);
	xui_widget panel = xuiDatePickerGetPanelWidget(picker);
	mutation_events_t events = {.picker = picker, .panel = panel};
	CHECK(popup && panel);
	CHECK(xuiSetFocusWidget(context, picker) == XUI_OK);
	if (kind != OPEN) CHECK(xuiDatePickerOpen(picker) == XUI_OK && xuiLayout(context) == XUI_OK);
	uint64_t hour_id = 0;
	xui_accessible_node_t hour;
	if (kind >= RANGE) {
		CHECK(start_hour(panel, &hour));
		hour_id = hour.iId;
		const xui_accessible_value_t edit = {.iSize = sizeof(edit), .iType = XUI_ACCESSIBLE_VALUE_TEXT, .sText = "13"};
		CHECK(xuiWidgetPerformAccessibleAction(panel, hour_id, XUI_ACCESSIBLE_ACTION_SET_VALUE, &edit) == XUI_OK);
		CHECK(start_hour(panel, &hour) && hour.iId == hour_id && hour.sValue && strcmp(hour.sValue, "13") == 0);
	}
	CHECK(xuiSetAccessibilityEventCallback(context, mutation_event, &events) == XUI_OK && xuiUpdate(context, 0) == XUI_OK);
	events.values = events.trees = 0;
	const xui_rect_t panel_rect = xuiWidgetGetWorldRect(panel);
	xuiClearDamage(context);
	for (int i = 0; i < context->iDamageCapacity; ++i) {
		CHECK(xuiInvalidateRect(context, (xui_rect_i_t){2 + i * 3, 2, 1, 1}) == XUI_OK);
	}
	CHECK(context->iDamageCount == context->iDamageCapacity);
	const int cancels = xuiDatePickerGetCancelCount(picker);
	const int changes = xuiDatePickerGetChangeCount(picker);
	const int commits = xuiDatePickerGetCommitCount(picker);
	const int drafts = xuiDatePickerGetChangingCount(picker);
	char text[256], format[64], separator[32];
	snprintf(text, sizeof(text), "%s", xuiDatePickerGetText(picker));
	snprintf(format, sizeof(format), "%s", xuiDatePickerGetFormat(picker));
	snprintf(separator, sizeof(separator), "%s", xuiDatePickerGetRangeSeparator(picker));
	const int week_start = xuiDatePickerGetFirstDayOfWeek(picker), new_week_start = (week_start + 1) % 7;

	CHECK(xrtAllocationBudgetCreate(1, &budget));
	CHECK((active = xrtAllocationBudgetEnter(budget, &scope)));
	status = mutate(picker, kind, width, height, new_start, new_end, new_week_start);
	CHECK(xrtAllocationBudgetLeave(&scope));
	active = 0;
	CHECK(xrtAllocationBudgetInfo(budget, &info) && info.Rejections > 0);
	printf("DatePicker %s: %zu XRT rejections, status %d\n", mutation_names[kind], info.Rejections, status);
	EXPECT(status == XUI_ERROR_OUT_OF_MEMORY);
	EXPECT(info.LiveBytes == 0 && info.LiveCount == 0);
	EXPECT(xuiDatePickerGetCancelCount(picker) == cancels &&
		xuiDatePickerGetChangeCount(picker) == changes && xuiDatePickerGetCommitCount(picker) == commits &&
		xuiDatePickerGetChangingCount(picker) == drafts);
	EXPECT(xuiDatePickerHasValue(picker) && xuiDatePickerGetRangeValue(picker, &check_start, &check_end) == XUI_OK &&
		check_start == start && check_end == end && strcmp(text, xuiDatePickerGetText(picker)) == 0);
	EXPECT(xuiDatePickerGetLimitRange(picker, &has_min, &check_min, &has_max, &check_max) == XUI_OK &&
		has_min && check_min == old_min && has_max && check_max == old_max);
	EXPECT(strcmp(format, xuiDatePickerGetFormat(picker)) == 0 &&
		strcmp(separator, xuiDatePickerGetRangeSeparator(picker)) == 0 &&
		!xuiDatePickerGetShowSecond(picker) && xuiDatePickerGetFirstDayOfWeek(picker) == week_start);
	EXPECT(read_style(picker, &check_border, check_colors) && check_border == border &&
		memcmp(colors, check_colors, sizeof(colors)) == 0);
	EXPECT(xuiDatePickerIsOpen(picker) == (kind != OPEN));
	EXPECT(xuiWidgetGetVisible(popup) == (kind != OPEN));
	EXPECT(xuiGetFocusWidget(context) == (kind == OPEN ? picker : panel));
	EXPECT(xuiDatePickerGetPopupSize(picker, &check_width, &check_height) == XUI_OK &&
		check_width == width && check_height == height);
	EXPECT(xuiPopupGetContentSize(popup, &check_width, &check_height) == XUI_OK &&
		check_width == width && check_height == height);
	CHECK(xuiUpdate(context, 0) == XUI_OK && xuiLayout(context) == XUI_OK);
	EXPECT(events.values == 0 && (kind < RANGE || events.trees == 0));
	if (kind >= RANGE) {
		EXPECT(start_hour(panel, &hour) && hour.iId == hour_id && hour.sValue && strcmp(hour.sValue, "13") == 0);
	}
	if (kind != OPEN) {
		xui_rect_t after = xuiWidgetGetWorldRect(panel);
		EXPECT(after.fX == panel_rect.fX && after.fY == panel_rect.fY && after.fW == panel_rect.fW && after.fH == panel_rect.fH);
	}

	xuiClearDamage(context);
	CHECK(mutate(picker, kind, width, height, new_start, new_end, new_week_start) == XUI_OK);
	EXPECT(xuiHasDamage(context));
	if (kind == OPEN) {
		CHECK(xuiDatePickerIsOpen(picker) && xuiGetFocusWidget(context) == panel);
	} else if (kind == RESIZE) {
		CHECK(xuiPopupGetContentSize(popup, &check_width, &check_height) == XUI_OK &&
			check_width == width + 24 && check_height == height + 12);
	} else if (kind == RANGE || kind == VALUE) {
		EXPECT(xuiDatePickerGetRangeValue(picker, &check_start, &check_end) == XUI_OK &&
			check_start == new_start && check_end == (kind == RANGE ? new_end : new_start));
	} else if (kind == CLEAR_VALUE) {
		EXPECT(!xuiDatePickerHasValue(picker) && xuiDatePickerGetText(picker)[0] == '\0');
	} else if (kind == LIMITS) {
		EXPECT(xuiDatePickerGetLimitRange(picker, &has_min, &check_min, &has_max, &check_max) == XUI_OK &&
			has_min && check_min == new_start && has_max && check_max == new_end);
		EXPECT(xuiDatePickerGetRangeValue(picker, &check_start, &check_end) == XUI_OK &&
			check_start == new_start && check_end == new_start);
	} else if (kind == CLEAR_LIMITS) {
		EXPECT(xuiDatePickerGetLimitRange(picker, &has_min, &check_min, &has_max, &check_max) == XUI_OK &&
			!has_min && check_min == old_min && !has_max && check_max == old_max);
	} else if (kind == FORMAT) {
		EXPECT(strcmp(xuiDatePickerGetFormat(picker), "dd/mm/yyyy hh:nn") == 0);
	} else if (kind == SEPARATOR) {
		EXPECT(strcmp(xuiDatePickerGetRangeSeparator(picker), " / ") == 0);
	} else if (kind == PRECISION) {
		EXPECT(xuiDatePickerGetShowSecond(picker));
	} else if (kind == WEEK_START) {
		EXPECT(xuiDatePickerGetFirstDayOfWeek(picker) == new_week_start);
	}
	if (kind >= METRICS) {
		CHECK(read_style(picker, &check_border, check_colors));
		EXPECT(check_border == (kind == METRICS ? 3 : border));
		for (int i = 0; i < 11; ++i) {
			const int changed = (kind == COLORS && i < 6) || (kind == BORDER_COLORS && i >= 6 && i < 9) ||
				(kind == ARROW_COLORS && i >= 9);
			EXPECT(check_colors[i] == (changed ? new_colors[i] : colors[i]));
		}
	}
	CHECK(xuiUpdate(context, 0) == XUI_OK);
	if (kind >= RANGE) {
		const int changes_text = kind <= PRECISION && kind != CLEAR_LIMITS;
		const int resets_draft = kind <= CLEAR_LIMITS || kind == PRECISION;
		const int changes_tree = resets_draft || kind == WEEK_START;
		EXPECT(events.values == changes_text && events.trees == changes_tree);
		EXPECT(start_hour(panel, &hour) && (resets_draft ? hour.iId != hour_id :
			(hour.iId == hour_id && hour.sValue && strcmp(hour.sValue, "13") == 0)));
		xuiClearDamage(context);
		CHECK(mutate(picker, kind, width, height, new_start, new_end, new_week_start) == XUI_OK);
		EXPECT(!xuiHasDamage(context));
		CHECK(xuiUpdate(context, 0) == XUI_OK);
		EXPECT(events.values == changes_text && events.trees == changes_tree);
	}
	CHECK(xuiDatePickerClose(picker) == XUI_OK && !xuiDatePickerIsOpen(picker));
	CHECK(xuiGetFocusWidget(context) == picker);
cleanup:
	if (active) (void)xrtAllocationBudgetLeave(&scope);
	(void)xuiSetAccessibilityEventCallback(context, NULL, NULL);
	if (picker) xuiWidgetDestroy(picker);
	if (budget) xrtAllocationBudgetFree(budget);
	return failed;
}

static int run_case(int kind)
{
	xui_test_proxy_state_t proxy;
	xui_context context = NULL;
	xui_widget root = NULL;
	int failed = 0;
	xuiTestProxyInit(&proxy);
	CHECK(xuiCreate(&context) == XUI_OK && context);
	CHECK(xuiSetProxy(context, &proxy.tProxy) == XUI_OK && xuiSetViewportSize(context, 1024, 768) == XUI_OK);
	CHECK(xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK);
	CHECK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK);
	failed = kind < 0 ? constructor_failures(context, root) : mutation_failure(context, root, (enum mutation)kind);
cleanup:
	if (context) xuiDestroy(context);
	return failed;
}

int main(void)
{
	int failed = 0;
	for (int kind = -1; kind <= ARROW_COLORS; ++kind) failed |= run_case(kind);
	return failed;
}
