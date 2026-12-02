#include "xui.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>

enum { INPUT, TEXT_EDIT, CODE_EDIT, TERMINAL };
enum { DELIVERED, QUEUED, DISABLE_AND_REFOCUS, QUEUE_PRESSURE };

typedef struct edit_watch_t {
	xui_context context;
	xui_widget widget, refocus;
	const char* expected;
	int preedits, ends, texts, errors;
} edit_watch_t;

static int checks, failures;

#define CHECK(expr) do { ++checks; if (!(expr)) { ++failures; \
	fprintf(stderr, "IME focus %s line %d: %s\n", name, __LINE__, #expr); } } while (0)
#define REQUIRE(expr) do { ++checks; if (!(expr)) { ++failures; \
	fprintf(stderr, "IME focus %s setup line %d: %s\n", name, __LINE__, #expr); goto done; } } while (0)

static int preedit(xui_context context, const char* text)
{
	const int length = (int)strlen(text);
	const xui_ime_composition_t composition = {.iSize = sizeof(composition),
		.sText = text, .iTextSize = length, .iCursor = length, .bActive = 1};
	return xuiInputImeCompositionEx(context, &composition);
}

static int edited(xui_widget widget, const xui_edit_event_t* event, void* user)
{
	edit_watch_t* watch = user;
	if (event->iType == XUI_EDIT_EVENT_TEXT_CHANGED) ++watch->texts;
	if (event->iType != XUI_EDIT_EVENT_COMPOSITION_CHANGED) return XUI_OK;
	if (widget != watch->widget || !event->bValid) ++watch->errors;
	if (event->iTextSize > 0) {
		++watch->preedits;
		if (!event->sText || strcmp(event->sText, watch->expected) != 0) ++watch->errors;
	} else {
		++watch->ends;
		if (event->iCompositionStart || event->iCompositionEnd) ++watch->errors;
		if (watch->refocus) {
			xui_widget next = watch->refocus;
			watch->refocus = NULL;
			if (xuiSetFocusWidget(watch->context, next) != XUI_OK ||
			    preedit(watch->context, "new mark") != XUI_OK) ++watch->errors;
		}
	}
	return XUI_OK;
}

static int create_editor(xui_context context, xui_widget* widget, int kind)
{
	const xui_input_desc_t input = {.iSize = sizeof(input), .sText = "seed"};
	const xui_text_edit_desc_t text = {.iSize = sizeof(text), .sText = "seed"};
	const xui_code_edit_desc_t code = {.iSize = sizeof(code), .sText = "seed"};
	const xui_terminal_desc_t terminal = {.iSize = sizeof(terminal), .iColumns = 20, .iRows = 5};
	if (kind == TEXT_EDIT) return xuiTextEditCreate(context, widget, &text);
	if (kind == CODE_EDIT) return xuiCodeEditCreate(context, widget, &code);
	if (kind == TERMINAL) return xuiTerminalCreate(context, widget, &terminal);
	return xuiInputCreate(context, widget, &input);
}

static void handoff(const char* name, int first_kind, int second_kind, int mode)
{
	const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_test_proxy_state_t proxy;
	xui_context context = NULL;
	xui_widget root = NULL, first = NULL, second = NULL;
	edit_watch_t a = {.expected = "old mark"}, b = {.expected = "new mark"};
	xallocationbudget* quota = NULL;
	xallocationscope scope = {0};
	int quota_active = 0, expected_old_preedits = 1;
	xuiTestProxyInit(&proxy);
	REQUIRE(xuiCreateEx(&desc, &context) == XUI_OK &&
		xuiSetProxy(context, &proxy.tProxy) == XUI_OK);
	REQUIRE(xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK);
	REQUIRE(create_editor(context, &first, first_kind) == XUI_OK &&
		create_editor(context, &second, second_kind) == XUI_OK);
	REQUIRE(xuiWidgetAddChild(root, first) == XUI_OK &&
		xuiWidgetAddChild(root, second) == XUI_OK);
	a.context = b.context = context;
	a.widget = first;
	b.widget = second;
	REQUIRE(xuiEditSetEvent(first, edited, &a) == XUI_OK &&
		xuiEditSetEvent(second, edited, &b) == XUI_OK &&
		xuiSetFocusWidget(context, first) == XUI_OK && xuiDispatchPendingEvents(context) == XUI_OK);
	REQUIRE(preedit(context, a.expected) == XUI_OK);
	if (mode != QUEUED)
		REQUIRE(xuiDispatchPendingEvents(context) == XUI_OK && a.preedits == 1 && a.ends == 0);

	if (mode == QUEUE_PRESSURE) {
		xui_event_t unused;
		xallocationbudgetinfo info = {.Size = sizeof(info)};
		int count = 0, status = XUI_OK;
		REQUIRE(xrtAllocationBudgetCreate(1, &quota));
		quota_active = xrtAllocationBudgetEnter(quota, &scope);
		REQUIRE(quota_active);
		while (count < 256 && (status = preedit(context, a.expected)) == XUI_OK) ++count;
		REQUIRE(count > 2 && status == XUI_ERROR_OUT_OF_MEMORY);
		xrtErrorFree(xrtTakeError());
		/* Leave one free slot: enough for a blur alone, not for the handoff. */
		REQUIRE(xuiPollEvent(context, &unused) == 1 &&
			unused.iType == XUI_EVENT_IME_COMPOSITION && unused.pTarget == first);
		status = xuiSetFocusWidget(context, second);
		REQUIRE(xrtAllocationBudgetLeave(&scope));
		quota_active = 0;
		xrtErrorFree(xrtTakeError());
		CHECK(status == XUI_ERROR_OUT_OF_MEMORY && xuiGetFocusWidget(context) == first &&
			(xuiWidgetGetInputState(first) & XUI_WIDGET_STATE_FOCUS) != 0u);
		CHECK(xrtAllocationBudgetInfo(quota, &info) && info.Rejections >= 2 && info.LiveBytes == 0);
		expected_old_preedits = count;
		CHECK(xuiDispatchPendingEvents(context) == XUI_OK && a.preedits == expected_old_preedits &&
			a.ends == 0 && b.preedits == 0 && b.ends == 0);
	}

	if (mode == DISABLE_AND_REFOCUS) {
		a.refocus = second;
		REQUIRE(xuiWidgetSetEnabled(first, 0) == XUI_OK);
	} else {
		REQUIRE(xuiSetFocusWidget(context, second) == XUI_OK && preedit(context, b.expected) == XUI_OK);
	}
	CHECK(xuiDispatchPendingEvents(context) == XUI_OK && xuiGetFocusWidget(context) == second);
	printf("%s: old preedit/end=%d/%d, new preedit/end=%d/%d\n",
		name, a.preedits, a.ends, b.preedits, b.ends);
	CHECK(a.preedits == expected_old_preedits && a.ends == 1);
	CHECK(b.preedits == 1 && b.ends == 0);
	CHECK(a.errors == 0 && b.errors == 0 && a.texts == 0 && b.texts == 0);
	CHECK((first_kind == TERMINAL || strcmp(xuiEditGetText(first), "seed") == 0) &&
		(second_kind == TERMINAL || strcmp(xuiEditGetText(second), "seed") == 0));

	/* The receiving editor must still accept its own composition end. */
	const xui_ime_composition_t cancel = {.iSize = sizeof(cancel), .sText = ""};
	CHECK(xuiInputImeCompositionEx(context, &cancel) == XUI_OK &&
		xuiDispatchPendingEvents(context) == XUI_OK && b.ends == 1 && b.preedits == 1 && a.ends == 1);

done:
	if (quota_active) (void)xrtAllocationBudgetLeave(&scope);
	if (quota) xrtAllocationBudgetFree(quota);
	if (context) xuiDestroy(context);
}

int main(void)
{
	handoff("Input to Input", INPUT, INPUT, DELIVERED);
	handoff("queued Input to TextEdit", INPUT, TEXT_EDIT, QUEUED);
	handoff("TextEdit to CodeEdit", TEXT_EDIT, CODE_EDIT, DELIVERED);
	handoff("CodeEdit to Input", CODE_EDIT, INPUT, DELIVERED);
	handoff("Terminal to Input", TERMINAL, INPUT, DELIVERED);
	handoff("disable Input and refocus in end callback", INPUT, INPUT, DISABLE_AND_REFOCUS);
	handoff("allocation failure with one queue slot left", INPUT, INPUT, QUEUE_PRESSURE);
	printf("IME focus handoff: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
