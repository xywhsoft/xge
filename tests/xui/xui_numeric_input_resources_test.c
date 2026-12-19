#include "xui_internal.h"
#include "xui_test_recorder.h"

#include <stdio.h>
#include <string.h>

static int assertions, assertion_failures;

static int check(int passed, const char* name, int line, const char* expression)
{
	++assertions;
	if (!passed) {
		++assertion_failures;
		fprintf(stderr, "NumericInput %s line %d: %s\n", name, line, expression);
	}
	return passed;
}

#define EXPECT(expr) do { if (!check(!!(expr), name, __LINE__, #expr)) failed = 1; } while (0)
#define CHECK(expr) do { if (!check(!!(expr), name, __LINE__, #expr)) { failed = 1; goto cleanup; } } while (0)

static const xui_numeric_input_desc_t desc = {
	.iSize = sizeof(desc), .fMin = 1, .fMax = 20, .fValue = 5.5f, .fStep = 1,
	.iPrecision = 2, .sPlaceholder = "Numeric input",
};

static int constructor_failures(xui_context context, xui_widget root)
{
	const char* name = "warm constructor";
	xui_widget numeric = NULL;
	xallocationbudget* budget = NULL;
	xallocationscope scope = {0};
	xallocationbudgetinfo info = {.Size = sizeof(info)};
	int active = 0, failed = 0, rejected = 0;

	/* Type/style registration belongs to the context, not to one construction. */
	CHECK(xuiNumericInputCreate(context, &numeric, &desc) == XUI_OK && numeric);
	CHECK(xuiWidgetDestroyChecked(numeric) == XUI_OK);
	numeric = NULL;
	const xui_widget first = context->pAllWidgets;
	const int children = xuiWidgetGetChildCount(root);
	for (size_t limit = 1; limit <= 512u * 1024u; limit *= 2) {
		CHECK(xrtAllocationBudgetCreate(limit, &budget));
		CHECK((active = xrtAllocationBudgetEnter(budget, &scope)));
		numeric = root;
		const int status = xuiNumericInputCreate(context, &numeric, &desc);
		CHECK(xrtAllocationBudgetLeave(&scope));
		active = 0;
		CHECK(xrtAllocationBudgetInfo(budget, &info));
		EXPECT(xuiWidgetGetChildCount(root) == children);
		if (status == XUI_OK) break;
		EXPECT(status == XUI_ERROR_OUT_OF_MEMORY && info.Rejections > 0);
		EXPECT(info.LiveBytes == 0 && info.LiveCount == 0 && context->pAllWidgets == first);
		CHECK(numeric == NULL);
		++rejected;
		xrtAllocationBudgetFree(budget);
		budget = NULL;
	}
	CHECK(rejected > 1 && numeric && numeric != root && budget && info.Rejections == 0 && info.PeakBytes > 1);
	const size_t late_limit = info.PeakBytes - 1;
	xui_widget editor = xuiNumericInputGetInputWidget(numeric);
	CHECK(editor && xuiWidgetGetParent(editor) == numeric);
	CHECK(xuiNumericInputGetValue(numeric) == 5.5f && strcmp(xuiInputGetText(editor), "5.50") == 0);
	CHECK(xuiWidgetDestroyChecked(numeric) == XUI_OK);
	numeric = NULL;
	CHECK(xrtAllocationBudgetInfo(budget, &info) && info.LiveBytes == 0 && info.LiveCount == 0);
	xrtAllocationBudgetFree(budget);
	budget = NULL;

	CHECK(xrtAllocationBudgetCreate(late_limit, &budget));
	CHECK((active = xrtAllocationBudgetEnter(budget, &scope)));
	numeric = root;
	const int status = xuiNumericInputCreate(context, &numeric, &desc);
	CHECK(xrtAllocationBudgetLeave(&scope));
	active = 0;
	CHECK(xrtAllocationBudgetInfo(budget, &info));
	EXPECT(status == XUI_ERROR_OUT_OF_MEMORY && numeric == NULL && info.Rejections > 0 && info.PeakBytes > 0);
	EXPECT(info.LiveBytes == 0 && info.LiveCount == 0 && context->pAllWidgets == first &&
		xuiWidgetGetChildCount(root) == children);
	printf("NumericInput %s: %d rejected budgets; late cap=%zu peak=%zu status=%d hits=%zu live=%zu/%zu\n",
		name, rejected + 1, late_limit, info.PeakBytes, status, info.Rejections, info.LiveBytes, info.LiveCount);
	CHECK(numeric == NULL);
	CHECK(xuiNumericInputCreate(context, &numeric, &desc) == XUI_OK && numeric);
	CHECK(xuiWidgetAddChild(root, numeric) == XUI_OK && xuiLayout(context) == XUI_OK);
	EXPECT(xuiNumericInputStep(numeric, 1) == XUI_OK && xuiNumericInputGetValue(numeric) == 6.5f &&
		strcmp(xuiNumericInputGetText(numeric), "6.50") == 0);
cleanup:
	if (active) (void)xrtAllocationBudgetLeave(&scope);
	if (numeric && numeric != root) xuiWidgetDestroy(numeric);
	if (budget) xrtAllocationBudgetFree(budget);
	return failed;
}

typedef struct formatter_t {
	xui_widget widget;
	const char* text;
	xallocationbudget* callback_budget;
	size_t refs;
	int calls, holds, drops, rejected, reentry;
} formatter_t;

static bool owner_count(const void* user, size_t* count)
{
	*count = ((const formatter_t*)user)->refs;
	return true;
}

static bool owner_trace(const void* user, xrtownershipvisitor visit, void* visit_user)
{
	(void)user;
	(void)visit;
	(void)visit_user;
	return true;
}

static bool owner_hold(const void* user)
{
	formatter_t* formatter = (formatter_t*)user;
	++formatter->refs;
	++formatter->holds;
	return true;
}

static bool owner_drop(const void* user)
{
	formatter_t* formatter = (formatter_t*)user;
	--formatter->refs;
	++formatter->drops;
	return true;
}

static xstrview format_owned(float value, void* user)
{
	formatter_t* formatter = user;
	++formatter->calls;
	formatter->reentry = xuiNumericInputSetValue(formatter->widget, value);
	const size_t size = strlen(formatter->text);
	xallocationscope scope = {0};
	char* text;
	if (formatter->callback_budget) {
		if (!xrtAllocationBudgetEnter(formatter->callback_budget, &scope)) return (xstrview){0};
		text = xrtMalloc(size);
		(void)xrtAllocationBudgetLeave(&scope);
	} else {
		text = xrtMalloc(size);
	}
	if (!text) {
		++formatter->rejected;
		xrtSetErrorKind(XERR_MEMORY);
		return (xstrview){0};
	}
	memcpy(text, formatter->text, size);
	return (xstrview){text, size};
}

static int install_owned(formatter_t* formatter)
{
	static const xrtownershipops ops = {owner_count, owner_trace};
	const xui_callback_owner_t owner = {{formatter, &ops}, owner_hold, owner_drop};
	return xuiNumericInputSetFormatterOwned(formatter->widget, format_owned, formatter, &owner);
}

static int format_raw(float value, char* text, int capacity, void* user)
{
	formatter_t* formatter = user;
	(void)value;
	++formatter->calls;
	return snprintf(text, (size_t)capacity, "%s", formatter->text) >= 0;
}

typedef struct notifications_t {
	xui_widget widget;
	int values, states, nodes, changes, errors, validation;
	float error_callback_value;
	char error_callback_text[96];
} notifications_t;

static void accessible_event(xui_context context, xui_widget widget, const xui_accessibility_event_t* event, void* user)
{
	(void)context;
	notifications_t* notes = user;
	if (widget != notes->widget) return;
	if (event->iType == XUI_ACCESSIBLE_EVENT_VALUE_CHANGED) ++notes->values;
	if (event->iType == XUI_ACCESSIBLE_EVENT_STATE_CHANGED) ++notes->states;
	if (event->iType == XUI_ACCESSIBLE_EVENT_NODE_CHANGED) ++notes->nodes;
}

static void value_changed(xui_widget widget, float value, void* user)
{
	(void)widget;
	(void)value;
	++((notifications_t*)user)->changes;
}

static void error_changed(xui_widget widget, int error, void* user)
{
	notifications_t* notes = user;
	++notes->errors;
	if (!error) {
		notes->error_callback_value = xuiNumericInputGetValue(widget);
		snprintf(notes->error_callback_text, sizeof(notes->error_callback_text), "%s", xuiNumericInputGetText(widget));
	}
}

static int edit_event(xui_widget widget, const xui_edit_event_t* event, void* user)
{
	(void)widget;
	if (event->iType == XUI_EDIT_EVENT_VALIDATION_CHANGED) ++((notifications_t*)user)->validation;
	return XUI_OK;
}

enum mutation { RAW_EDITOR, OWNED_SLOT, OWNED_CALLBACK, VALUE_CALLBACK, VALUE_EDITOR, COMMIT_CALLBACK,
	RANGE_CALLBACK, INTEGER_CALLBACK, PRECISION_CALLBACK };

static const char* const mutation_names[] = {"raw formatter/editor", "owned formatter/record",
	"owned replacement/callback", "value/callback", "value/editor", "commit/callback", "range/callback",
	"integer/callback", "precision/callback"};

static int mutate(enum mutation kind, xui_widget numeric, formatter_t* candidate)
{
	switch (kind) {
	case RAW_EDITOR: return xuiNumericInputSetFormatter(numeric, format_raw, candidate);
	case OWNED_SLOT: case OWNED_CALLBACK: return install_owned(candidate);
	case VALUE_CALLBACK: case VALUE_EDITOR: return xuiNumericInputSetValue(numeric, 7);
	case COMMIT_CALLBACK: return xuiNumericInputCommit(numeric);
	case RANGE_CALLBACK: return xuiNumericInputSetRange(numeric, 8, 20);
	case INTEGER_CALLBACK: return xuiNumericInputSetInteger(numeric, 1);
	case PRECISION_CALLBACK: return xuiNumericInputSetPrecision(numeric, 4);
	}
	return XUI_ERROR_INVALID_ARGUMENT;
}

static int mutation_failure(xui_context context, xui_widget root, enum mutation kind)
{
	const char* name = mutation_names[kind];
	xui_widget numeric = NULL;
	xallocationbudget* budget = NULL;
	xallocationscope scope = {0};
	xallocationbudgetinfo info = {.Size = sizeof(info)};
	int active = 0, failed = 0;
	const int had_error = kind >= VALUE_CALLBACK && kind != PRECISION_CALLBACK;
	const int raw = kind == RAW_EDITOR || kind == OWNED_SLOT || kind == VALUE_EDITOR;
	const int callback_fault = !raw;
	const int replacement = kind <= OWNED_CALLBACK;
	const char* previous = had_error ? (kind == COMMIT_CALLBACK ? "7" : "bad") : "old";
	char long_text[90];
	memset(long_text, '9', sizeof(long_text) - 1);
	long_text[sizeof(long_text) - 1] = '\0';
	formatter_t old = {.text = "old", .refs = 1};
	formatter_t candidate = {.text = long_text, .refs = 1};
	notifications_t notes = {0};

	CHECK(xuiNumericInputCreate(context, &numeric, &desc) == XUI_OK && numeric);
	CHECK(xuiWidgetAddChild(root, numeric) == XUI_OK);
	CHECK(xuiWidgetSetRect(numeric, (xui_rect_t){32, 32, 240, 28}) == XUI_OK && xuiLayout(context) == XUI_OK);
	xui_widget editor = xuiNumericInputGetInputWidget(numeric);
	CHECK(editor);
	old.widget = candidate.widget = notes.widget = numeric;
	CHECK((raw ? xuiNumericInputSetFormatter(numeric, format_raw, &old) : install_owned(&old)) == XUI_OK);
	if (had_error) {
		CHECK(xuiNumericInputSetText(numeric, "bad") == XUI_OK && xuiNumericInputCommit(numeric) == XUI_OK);
		CHECK(xuiNumericInputGetError(numeric) && xuiInputGetError(editor));
		if (kind == COMMIT_CALLBACK) CHECK(xuiNumericInputSetText(numeric, previous) == XUI_OK);
	}
	int sel_start = 0, sel_end = 0;
	CHECK(xuiInputSetSelection(editor, 0, 1) == XUI_OK);
	CHECK(xuiInputGetSelection(editor, &sel_start, &sel_end) == XUI_OK && sel_start == 0 && sel_end == 1);
	CHECK(strcmp(xuiNumericInputGetText(numeric), previous) == 0);
	CHECK(xuiNumericInputSetChange(numeric, value_changed, &notes) == XUI_OK);
	CHECK(xuiNumericInputSetErrorChange(numeric, error_changed, &notes) == XUI_OK);
	CHECK(xuiEditSetEvent(numeric, edit_event, &notes) == XUI_OK);
	CHECK(xuiSetAccessibilityEventCallback(context, accessible_event, &notes) == XUI_OK && xuiUpdate(context, 0) == XUI_OK);
	notes = (notifications_t){.widget = numeric};
	const int changes = xuiNumericInputGetChangeCount(numeric);
	const int editor_changes = xuiInputGetChangeCount(editor);
	xuiClearDamage(context);

	CHECK(xrtAllocationBudgetCreate(1, &budget));
	formatter_t* target = replacement ? &candidate : &old;
	if (kind == VALUE_EDITOR) old.text = long_text;
	if (callback_fault) target->callback_budget = budget;
	else CHECK((active = xrtAllocationBudgetEnter(budget, &scope)));
	const int calls = target->calls;
	const int status = mutate(kind, numeric, &candidate);
	if (active) CHECK(xrtAllocationBudgetLeave(&scope));
	active = 0;
	target->callback_budget = NULL;
	CHECK(xrtAllocationBudgetInfo(budget, &info) && info.Rejections > 0);
	EXPECT(status == (callback_fault ? XUI_ERROR_CALLBACK_FAILED : XUI_ERROR_OUT_OF_MEMORY));
	EXPECT(info.LiveBytes == 0 && info.LiveCount == 0);
	EXPECT(target->calls == calls + (kind != OWNED_SLOT) && target->rejected == callback_fault);
	if (callback_fault) EXPECT(target->reentry == XUI_ERROR_BUSY);
	EXPECT(old.refs == (raw ? 1u : 2u) && candidate.refs == 1 && candidate.holds == candidate.drops);
	if (kind == OWNED_CALLBACK) EXPECT(candidate.holds == 1);
	float min, max;
	EXPECT(xuiNumericInputGetRange(numeric, &min, &max) == XUI_OK && min == 1 && max == 20);
	EXPECT(!xuiNumericInputIsInteger(numeric) && xuiNumericInputGetPrecision(numeric) == 2);
	EXPECT(xuiNumericInputGetValue(numeric) == 5.5f && xuiNumericInputGetChangeCount(numeric) == changes);
	EXPECT(xuiInputGetChangeCount(editor) == editor_changes && strcmp(xuiNumericInputGetText(numeric), previous) == 0);
	EXPECT(xuiInputGetSelection(editor, &sel_start, &sel_end) == XUI_OK && sel_start == 0 && sel_end == 1);
	CHECK(xuiUpdate(context, 0) == XUI_OK);
	printf("NumericInput %s: status=%d hits=%zu live=%zu/%zu error=%d/%d events(value/state/node/change/error/validation)=%d/%d/%d/%d/%d/%d\n",
		name, status, info.Rejections, info.LiveBytes, info.LiveCount, xuiNumericInputGetError(numeric),
		xuiInputGetError(editor), notes.values, notes.states, notes.nodes, notes.changes, notes.errors, notes.validation);
	EXPECT(xuiNumericInputGetError(numeric) == had_error && xuiInputGetError(editor) == had_error);
	EXPECT(!notes.values && !notes.states && !notes.nodes && !notes.changes && !notes.errors && !notes.validation);

	if (replacement) {
		/* A failed replacement must not displace the still callable old formatter. */
		const int old_calls = old.calls, rejected_calls = candidate.calls;
		CHECK(xuiNumericInputSetValue(numeric, 5.5f) == XUI_OK && xuiUpdate(context, 0) == XUI_OK);
		EXPECT(old.calls == old_calls + 1 && candidate.calls == rejected_calls && !notes.values);
		EXPECT(strcmp(xuiNumericInputGetText(numeric), "old") == 0);
	}
	notes = (notifications_t){.widget = numeric};
	CHECK(mutate(kind, numeric, &candidate) == XUI_OK && xuiUpdate(context, 0) == XUI_OK);
	const int number_changed = kind >= VALUE_CALLBACK && kind != PRECISION_CALLBACK;
	const int value_changed_now = kind != PRECISION_CALLBACK;
	const float expected = kind == RANGE_CALLBACK ? 8 : kind == INTEGER_CALLBACK ? 6 :
		(number_changed ? 7 : 5.5f);
	EXPECT(xuiNumericInputGetValue(numeric) == expected &&
		xuiNumericInputGetChangeCount(numeric) == changes + number_changed);
	EXPECT(strcmp(xuiNumericInputGetText(numeric), (replacement || kind == VALUE_EDITOR) ? long_text : "old") == 0);
	EXPECT(!xuiNumericInputGetError(numeric) && !xuiInputGetError(editor));
	EXPECT(notes.values == value_changed_now && notes.changes == (kind == COMMIT_CALLBACK));
	EXPECT(notes.states == had_error && notes.errors == had_error && notes.validation == had_error);
	if (kind == VALUE_EDITOR) {
		const int saw_formatted = strcmp(notes.error_callback_text, long_text) == 0;
		printf("NumericInput onError: value=%.2f text=%s\n", (double)notes.error_callback_value,
			saw_formatted ? "new formatted text" : notes.error_callback_text);
		EXPECT(notes.error_callback_value == 5.5f && saw_formatted);
	}
	notes = (notifications_t){.widget = numeric};
	CHECK(mutate(kind, numeric, &candidate) == XUI_OK && xuiUpdate(context, 0) == XUI_OK);
	EXPECT(!notes.values && !notes.states && !notes.nodes && !notes.changes && !notes.errors && !notes.validation);
	if (kind == VALUE_EDITOR) {
		/* Empty output avoids text shaping. With full damage covering both
		 * rectangles, this isolates the validation repaint from editor allocations. */
		CHECK(xuiNumericInputSetText(numeric, "bad") == XUI_OK && xuiNumericInputCommit(numeric) == XUI_OK);
		CHECK(xuiNumericInputGetError(numeric) && xuiInputGetError(editor) && xuiUpdate(context, 0) == XUI_OK);
		old.text = "";
		notes = (notifications_t){.widget = numeric};
		xuiClearDamage(context);
		CHECK(xuiInvalidateRect(context, (xui_rect_i_t){32, 32, 240, 28}) == XUI_OK);
		const int capacity = context->iDamageCapacity;
		for (int i = 1; i < capacity; ++i) {
			CHECK(xuiInvalidateRect(context, (xui_rect_i_t){i * 3, 2, 1, 1}) == XUI_OK);
		}
		CHECK(context->iDamageCount == capacity);
		xrtAllocationBudgetFree(budget);
		budget = NULL;
		CHECK(xrtAllocationBudgetCreate(1, &budget));
		CHECK((active = xrtAllocationBudgetEnter(budget, &scope)));
		const int repaint_status = xuiNumericInputSetValue(numeric, 8);
		CHECK(xrtAllocationBudgetLeave(&scope));
		active = 0;
		CHECK(xrtAllocationBudgetInfo(budget, &info));
		printf("NumericInput full-damage retry: %d/%d slots, status=%d hits=%zu\n",
			context->iDamageCount, capacity, repaint_status, info.Rejections);
		EXPECT(repaint_status == XUI_OK && info.Rejections == 0 && context->iDamageCount == capacity);
		EXPECT(xuiNumericInputGetValue(numeric) == 8 && xuiNumericInputGetText(numeric)[0] == '\0' &&
			!xuiNumericInputGetError(numeric) && !xuiInputGetError(editor));
		CHECK(xuiUpdate(context, 0) == XUI_OK);
		EXPECT(notes.values == 1 && notes.states == 1 && notes.errors == 1 && notes.validation == 1);
	}
cleanup:
	if (active) (void)xrtAllocationBudgetLeave(&scope);
	(void)xuiSetAccessibilityEventCallback(context, NULL, NULL);
	if (numeric) xuiWidgetDestroy(numeric);
	if (budget) xrtAllocationBudgetFree(budget);
	EXPECT(old.refs == 1 && candidate.refs == 1 && old.holds == old.drops && candidate.holds == candidate.drops);
	return failed;
}

static int spinner_mode_failure(xui_context context, xui_widget root, bool readonly)
{
	const char* name = readonly ? "readonly/damage" : "spinner visibility/damage";
	xui_widget numeric = NULL;
	xallocationbudget* budget = NULL;
	xallocationscope scope = {0};
	xallocationbudgetinfo info = {.Size = sizeof(info)};
	int active = 0, failed = 0;
	CHECK(xuiNumericInputCreate(context, &numeric, &desc) == XUI_OK && numeric);
	CHECK(xuiWidgetAddChild(root, numeric) == XUI_OK);
	CHECK(xuiWidgetSetRect(numeric, (xui_rect_t){32, 32, 240, 28}) == XUI_OK && xuiLayout(context) == XUI_OK);
	xui_widget editor = xuiNumericInputGetInputWidget(numeric);
	CHECK(editor);
	const xui_rect_t world = xuiWidgetGetWorldRect(numeric);
	const xui_rect_t button = xuiNumericInputGetButtonRect(numeric, XUI_NUMERIC_INPUT_BUTTON_UP);
	CHECK(button.fW > 0 && button.fH > 0);
	const int x = (int)(world.fX + button.fX + button.fW * 0.5f);
	const int y = (int)(world.fY + button.fY + button.fH * 0.5f);
	CHECK(xuiInputPointerDown(context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(context) == XUI_OK);
	CHECK(xuiGetPointerCapture(context) == numeric);
	CHECK(xuiNumericInputGetActiveButton(numeric) == XUI_NUMERIC_INPUT_BUTTON_UP);

	xuiClearDamage(context);
	const int capacity = context->iDamageCapacity;
	for (int i = 0; i < capacity; ++i)
		CHECK(xuiInvalidateRect(context, (xui_rect_i_t){(i % 200) * 3, 2 + (i / 200) * 3, 1, 1}) == XUI_OK);
	CHECK(capacity > 0 && context->iDamageCount == capacity);
	CHECK(xrtAllocationBudgetCreate(1, &budget));
	CHECK((active = xrtAllocationBudgetEnter(budget, &scope)));
	const int status = readonly ? xuiNumericInputSetReadonly(numeric, 1) : xuiNumericInputSetSpinnerVisible(numeric, 0);
	CHECK(xrtAllocationBudgetLeave(&scope));
	active = 0;
	CHECK(xrtAllocationBudgetInfo(budget, &info));
	const int captured = xuiGetPointerCapture(context) == numeric;
	const int button_active = xuiNumericInputGetActiveButton(numeric);
	printf("NumericInput %s: status=%d hits=%zu visible=%d readonly=%d/%d captured=%d active=%d\n",
		name, status, info.Rejections, xuiNumericInputGetSpinnerVisible(numeric),
		xuiNumericInputIsReadonly(numeric), xuiInputIsReadonly(editor), captured, button_active);
	EXPECT(status == XUI_ERROR_OUT_OF_MEMORY && info.Rejections > 0 && info.LiveBytes == 0);
	EXPECT(xuiNumericInputGetSpinnerVisible(numeric) && !xuiNumericInputIsReadonly(numeric) &&
		!xuiInputIsReadonly(editor) && captured && button_active == XUI_NUMERIC_INPUT_BUTTON_UP);
	xuiClearDamage(context);
	CHECK((readonly ? xuiNumericInputSetReadonly(numeric, 1) : xuiNumericInputSetSpinnerVisible(numeric, 0)) == XUI_OK);
	EXPECT(!!xuiNumericInputGetSpinnerVisible(numeric) == readonly &&
		!!xuiNumericInputIsReadonly(numeric) == readonly && !!xuiInputIsReadonly(editor) == readonly &&
		xuiGetPointerCapture(context) == NULL && xuiNumericInputGetActiveButton(numeric) == XUI_NUMERIC_INPUT_BUTTON_NONE);
	CHECK(xuiInputPointerUp(context, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(context) == XUI_OK);
	EXPECT(xuiNumericInputGetValue(numeric) == desc.fValue);
cleanup:
	if (active) (void)xrtAllocationBudgetLeave(&scope);
	if (numeric) xuiWidgetDestroy(numeric);
	if (budget) xrtAllocationBudgetFree(budget);
	return failed;
}

enum { READONLY_DAMAGE = -3, SPINNER_DAMAGE, CONSTRUCTOR };

static int run_case(int kind)
{
	const char* name = kind == READONLY_DAMAGE ? "readonly/damage" : kind == SPINNER_DAMAGE ? "spinner visibility/damage" :
		kind == CONSTRUCTOR ? "warm constructor" : mutation_names[kind];
	xui_test_recorder_t proxy;
	xui_context context = NULL;
	xui_widget root = NULL;
	int failed = 0;
	xuiTestRecorderInit(&proxy);
	CHECK(xuiCreate(&context) == XUI_OK && context);
	CHECK(xuiTestRecord(context, &proxy.hooks) == XUI_OK && xuiSetViewportSize(context, 640, 480) == XUI_OK);
	CHECK(xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK);
	CHECK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK);
	if (kind < CONSTRUCTOR) failed = spinner_mode_failure(context, root, kind == READONLY_DAMAGE);
	else if (kind == CONSTRUCTOR) failed = constructor_failures(context, root);
	else failed = mutation_failure(context, root, (enum mutation)kind);
cleanup:
	if (context) xuiDestroy(context);
	return failed;
}

int main(void)
{
	int failed = 0;
	for (int kind = READONLY_DAMAGE; kind <= PRECISION_CALLBACK; ++kind) failed |= run_case(kind);
	printf("NumericInput resources: %d assertions, %d failures\n", assertions, assertion_failures);
	return failed;
}
