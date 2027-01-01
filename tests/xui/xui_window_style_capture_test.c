#include "xui_test_recorder.h"
#include "xrt.h"
#ifdef XUI_WINDOW_STYLE_FAULTS
#include "xrt/memory_debug.h"
#endif

#include <stdio.h>
#include <string.h>

typedef enum {
	CHANGE, SAME, PAINT, CLEAR, TOKEN, QUEUED_UP, OTHER_POINTER, REJECT_COPY, REJECT_RESOLVE,
	REJECT_DAMAGE, RESTORE_DAMAGE
} transition_t;

typedef struct {
	const char* name;
	xui_widget (*button)(xui_widget);
	int part;
} gesture_t;

static const xui_rect_t initial = {60, 60, 300, 200};
static int failures;

static void on_close(xui_widget window, void* user)
{
	(void)window;
	++*(int*)user;
}

static int on_other_up(xui_widget root, const xui_event_t* event, void* user)
{
	if (event->pTarget == root && event->iPointerId == 41 && event->iPointerType == XUI_POINTER_TYPE_TOUCH &&
	    event->fX == 500 && event->fY == 300) ++*(int*)user;
	return XUI_OK;
}

static int same_rect(xui_rect_t a, xui_rect_t b)
{
	return a.fX == b.fX && a.fY == b.fY && a.fW == b.fW && a.fH == b.fH;
}

static int pointer(xui_context context, int x, int y, int down)
{
	int status = down ? xuiInputPointerDown(context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) :
		xuiInputPointerUp(context, x, y, XUI_POINTER_BUTTON_LEFT, 0);
	return status == XUI_OK && xuiDispatchPendingEvents(context) == XUI_OK;
}

static int acted(xui_widget window, const gesture_t* gesture, int closes, int expected)
{
	xui_rect_t rect = initial;
	if (expected && gesture->part == XUI_WINDOW_PART_TITLE_BAR) {
		rect.fX += 25;
		rect.fY += 12;
	}
	if (expected && gesture->part == XUI_WINDOW_PART_RESIZE) rect.fW += 25;
	if (xuiWindowIsCollapsed(window) != (expected && gesture->part == XUI_WINDOW_PART_COLLAPSE) ||
	    xuiWindowIsMaximized(window) != (expected && gesture->part == XUI_WINDOW_PART_MAXIMIZE) ||
	    closes != (expected && gesture->part == XUI_WINDOW_PART_CLOSE) ||
	    xuiWindowIsOpen(window) != (closes == 0)) return 0;
	return (expected && gesture->button != NULL) || same_rect(xuiWidgetGetRect(window), rect);
}

static int run(const gesture_t* gesture, const char* property, float value, transition_t transition, int fail_after)
{
	static const char* names[] = {"change", "equivalent", "paint", "clear", "token", "queued up", "other pointer",
		"reject copy", "reject resolve", "reject damage", "restore after damage rejection"};
	xui_test_recorder_t proxy;
	xui_context context = NULL;
	xui_widget root, window, button, owner, preview = NULL;
	xui_rect_t title, button_rect = {0};
	xui_style_property_t style = {.iSize = sizeof(style), .sName = property,
		.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_FLOAT, .fFloat = value}};
	xui_style_value_t token = style.tValue;
	xui_style_property_t resolved;
	int x, y, end_x, end_y, status, injected = 0, closes = 0, fixture = 0;
	int other_ups = 0;
	const int reject = transition >= REJECT_COPY;
	const int reject_damage = transition == REJECT_DAMAGE || transition == RESTORE_DAMAGE;
	const int cancel = transition == CHANGE || transition == CLEAR || transition == TOKEN ||
		transition == QUEUED_UP || transition == OTHER_POINTER || transition == REJECT_DAMAGE;

#define CHECK(expr) do { if (!(expr)) { \
	printf("  FAIL %s:%d: %s\n", gesture->name, __LINE__, #expr); ++failures; \
} } while (0)
#define REQUIRE(expr) do { if (!(expr)) { \
	printf("  FIXTURE %s:%d: %s\n", gesture->name, __LINE__, #expr); fixture = 1; goto cleanup; \
} } while (0)
	xuiTestRecorderInit(&proxy);
	printf("%s / %s / %s\n", gesture->name, property, names[transition]);
	REQUIRE(xuiTestCreate(&proxy.hooks, NULL, &context) == XUI_OK &&
		xuiSetViewportSize(context, 640, 480) == XUI_OK && xuiWidgetCreate(context, &root) == XUI_OK &&
		xuiSetRootWidget(context, root) == XUI_OK && xuiWindowCreate(context, &window, NULL) == XUI_OK &&
		xuiWidgetSetRect(window, initial) == XUI_OK && xuiWindowSetClose(window, on_close, &closes) == XUI_OK);
	if (gesture->part == XUI_WINDOW_PART_COLLAPSE) REQUIRE(xuiWindowSetShowCollapse(window, 1) == XUI_OK);
	if (transition == SAME)
		REQUIRE(xuiWindowGetChrome(window, NULL, NULL, NULL, &style.tValue.fFloat) == XUI_OK);
	if (transition == CLEAR) REQUIRE(xuiWidgetSetInlineStyle(window, &style, 1) == XUI_OK);
	if (transition == TOKEN) {
		REQUIRE(xuiWindowGetChrome(window, &token.fFloat, NULL, NULL, NULL) == XUI_OK);
		REQUIRE(xuiStyleSetToken(context, "capture-title-height", &token) == XUI_OK);
		style.tValue.iType = XUI_STYLE_VALUE_TOKEN;
		style.tValue.sText = "capture-title-height";
		REQUIRE(xuiWidgetSetInlineStyle(window, &style, 1) == XUI_OK);
		token.fFloat = value;
	}
	REQUIRE(xuiLayout(context) == XUI_OK);
	title = xuiWindowGetTitleBarRect(window);
	button = gesture->button ? gesture->button(window) : NULL;
	owner = button ? button : window;
	if (button != NULL) button_rect = xuiWidgetGetWorldRect(button);
	x = button ? button_rect.fX + button_rect.fW / 2 :
		gesture->part == XUI_WINDOW_PART_RESIZE ? initial.fX + initial.fW - 4 : initial.fX + 50;
	y = button ? button_rect.fY + button_rect.fH / 2 :
		gesture->part == XUI_WINDOW_PART_RESIZE ? initial.fY + 100 : initial.fY + 15;
	end_x = button ? x : x + 25;
	end_y = gesture->part == XUI_WINDOW_PART_TITLE_BAR ? y + 12 : y;
	REQUIRE(pointer(context, x, y, 1) && xuiGetPointerCapture(context) == owner &&
		xuiWindowGetActivePart(window) == gesture->part);
	if (button == NULL) {
		REQUIRE(xuiInputPointerMove(context, end_x, end_y, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
			xuiDispatchPendingEvents(context) == XUI_OK && xuiLayout(context) == XUI_OK);
		preview = xuiOverlayTop(context);
		REQUIRE(preview != NULL && xuiOverlayGetOwner(preview) == window &&
			xuiWidgetGetEffectiveVisible(preview) && same_rect(xuiWidgetGetRect(window), initial));
	}
	if (transition == QUEUED_UP)
		REQUIRE(xuiInputPointerUp(context, end_x, end_y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
	if (transition == OTHER_POINTER) {
		REQUIRE(xuiWidgetSetEventHandler(root, XUI_EVENT_POINTER_UP, on_other_up, &other_ups) == XUI_OK &&
			xuiInputPointerDownEx(context, 41, XUI_POINTER_TYPE_TOUCH, 500, 300,
				XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
			xuiDispatchPendingEvents(context) == XUI_OK &&
			xuiGetPointerCaptureEx(context, 0, XUI_POINTER_TYPE_MOUSE) == owner);
	}
	if (transition == PAINT) {
		style.tValue.iType = XUI_STYLE_VALUE_COLOR;
		style.tValue.iColor = XUI_COLOR_RGBA(30, 90, 170, 255);
	}
	if (reject_damage) {
		xuiClearDamage(context);
		for (int i = 0; i < 8; ++i)
			REQUIRE(xuiInvalidateRect(context, (xui_rect_i_t){600, 400 + 4 * i, 1, 1}) == XUI_OK);
		REQUIRE(xuiGetDamageRects(context, NULL, 0) == 8);
	}
#ifdef XUI_WINDOW_STYLE_FAULTS
	if (reject) REQUIRE(xrtMemDebugFailAfter((uint64)fail_after));
#else
	(void)fail_after;
	REQUIRE(!reject);
#endif
	status = transition == CLEAR ? xuiWidgetSetInlineStyle(window, NULL, 0) :
		transition == TOKEN ? xuiStyleSetToken(context, "capture-title-height", &token) :
		xuiWidgetSetInlineStyle(window, &style, 1);
#ifdef XUI_WINDOW_STYLE_FAULTS
	if (reject) {
		injected = xrtMemDebugFailTriggered();
		xrtMemDebugFailClear();
		xrtErrorFree(xrtTakeError());
	}
#endif
	printf("  set=%d fault=%d resolved=%d before layout: captured=%d active=%d\n", status, injected,
		xuiWidgetGetResolvedStyleProperty(window, property, &resolved) == XUI_OK,
		xuiGetPointerCapture(context) == owner, xuiWindowGetActivePart(window));
	REQUIRE(status == (reject ? XUI_ERROR_OUT_OF_MEMORY : XUI_OK) && injected == reject);
	if (reject) {
		/* A late damage failure has already published the style in the shared resolver. */
		CHECK((xuiWidgetGetInlineStyleProperty(window, property, &resolved) == XUI_OK) == reject_damage);
		CHECK((xuiWidgetGetResolvedStyleProperty(window, property, &resolved) == XUI_OK) == reject_damage);
		CHECK(xuiGetPointerCapture(context) == owner && xuiWindowGetActivePart(window) == gesture->part &&
			same_rect(xuiWindowGetTitleBarRect(window), title) &&
			(button == NULL || same_rect(xuiWidgetGetWorldRect(button), button_rect)) &&
			(preview == NULL || xuiOverlayGetOwner(preview) == window));
		xuiClearDamage(context);
		if (transition == RESTORE_DAMAGE)
			REQUIRE(xuiWidgetSetInlineStyle(window, NULL, 0) == XUI_OK);
	}
	if (transition != QUEUED_UP) {
		if (transition == OTHER_POINTER) {
			REQUIRE(xuiInputPointerUpEx(context, 41, XUI_POINTER_TYPE_TOUCH, 500, 300,
				XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK && xuiDispatchPendingEvents(context) == XUI_OK);
			CHECK(other_ups == 1);
		}
		REQUIRE(xuiRenderPrepare(context) == XUI_OK);
		printf("  after layout: captured=%d active=%d preview=%d\n",
			xuiGetPointerCaptureEx(context, 0, XUI_POINTER_TYPE_MOUSE) == owner, xuiWindowGetActivePart(window),
			preview != NULL && xuiWidgetGetEffectiveVisible(preview));
		CHECK(xuiGetPointerCaptureEx(context, 0, XUI_POINTER_TYPE_MOUSE) == (cancel ? NULL : owner) &&
			xuiWindowGetActivePart(window) == (cancel ? XUI_WINDOW_PART_NONE : gesture->part) &&
			(preview == NULL || xuiWidgetGetEffectiveVisible(preview) == !cancel));
		if (strcmp(property, "window.titlebar.height") == 0 || strcmp(property, "window.border.width") == 0)
			CHECK(same_rect(xuiWindowGetTitleBarRect(window), title) == !cancel);
		if (button != NULL && strcmp(property, "window.button.size") == 0)
			CHECK(same_rect(xuiWidgetGetWorldRect(button), button_rect) == !cancel);
		if (strcmp(property, "window.resize_grip") == 0)
			CHECK((xuiWindowGetResizeEdgesAt(window, x, y) == XUI_WINDOW_EDGE_RIGHT) == !cancel);
		if (button != NULL && cancel) {
			/* Release inside the same button's new bounds, not over another part. */
			xui_rect_t current = xuiWidgetGetWorldRect(button);
			end_x = current.fX + current.fW / 2;
			end_y = current.fY + current.fH / 2;
		}
		REQUIRE(pointer(context, end_x, end_y, 0));
	} else {
		REQUIRE(xuiDispatchPendingEvents(context) == XUI_OK);
	}
	printf("  release: close=%d maximize=%d collapse=%d rect=%d,%d,%d,%d\n", closes,
		xuiWindowIsMaximized(window), xuiWindowIsCollapsed(window), xuiWidgetGetRect(window).fX,
		xuiWidgetGetRect(window).fY, xuiWidgetGetRect(window).fW, xuiWidgetGetRect(window).fH);
	CHECK(acted(window, gesture, closes, !cancel) && xuiGetPointerCapture(context) == NULL &&
		xuiWindowGetActivePart(window) == XUI_WINDOW_PART_NONE &&
		(preview == NULL || !xuiWidgetGetEffectiveVisible(preview)));
	/* A fresh press works with the new geometry. */
	if (cancel && button != NULL && xuiWindowIsOpen(window) &&
	    !xuiWindowIsCollapsed(window) && !xuiWindowIsMaximized(window)) {
		REQUIRE(xuiLayout(context) == XUI_OK);
		button_rect = xuiWidgetGetWorldRect(button);
		x = button_rect.fX + button_rect.fW / 2;
		y = button_rect.fY + button_rect.fH / 2;
		REQUIRE(pointer(context, x, y, 1) && xuiGetPointerCapture(context) == button);
		REQUIRE(pointer(context, x, y, 0));
		CHECK(acted(window, gesture, closes, 1) && xuiGetPointerCapture(context) == NULL);
	} else if (cancel && button == NULL && acted(window, gesture, closes, 0)) {
		/* A capture loss queued for the canceled gesture cannot kill a new one. */
		xui_event_t lost = {.iSize = sizeof(lost), .iType = XUI_EVENT_POINTER_CAPTURE_LOST,
			.iPointerType = XUI_POINTER_TYPE_MOUSE, .pTarget = window};
		if (gesture->part == XUI_WINDOW_PART_RESIZE) x = initial.fX + initial.fW - 1;
		REQUIRE(pointer(context, x, y, 1) && xuiGetPointerCapture(context) == owner);
		CHECK(xuiDispatchEvent(context, &lost) == XUI_OK && xuiGetPointerCapture(context) == owner &&
			xuiWindowGetActivePart(window) == gesture->part);
		REQUIRE(pointer(context, x + 25, end_y, 0));
		if (strcmp(property, "window.min_width") == 0)
			CHECK(xuiWidgetGetRect(window).fW == value);
		else
			CHECK(acted(window, gesture, closes, 1));
		CHECK(xuiGetPointerCapture(context) == NULL && xuiWindowGetActivePart(window) == XUI_WINDOW_PART_NONE);
	}
cleanup:
	if (context != NULL) xuiDestroy(context);
	return fixture;
#undef CHECK
#undef REQUIRE
}

int main(void)
{
	const gesture_t close = {"Close", xuiWindowGetCloseButtonWidget, XUI_WINDOW_PART_CLOSE};
	const gesture_t max = {"Maximize", xuiWindowGetMaximizeButtonWidget, XUI_WINDOW_PART_MAXIMIZE};
	const gesture_t collapse = {"Collapse", xuiWindowGetCollapseButtonWidget, XUI_WINDOW_PART_COLLAPSE};
	const gesture_t move = {"Move", NULL, XUI_WINDOW_PART_TITLE_BAR};
	const gesture_t resize = {"Resize", NULL, XUI_WINDOW_PART_RESIZE};
	int fixtures = 0;

	fixtures += run(&close, "window.button.size", 30, CHANGE, 0);
	fixtures += run(&max, "window.titlebar.height", 46, CHANGE, 0);
	fixtures += run(&collapse, "window.border.width", 6, CHANGE, 0);
	fixtures += run(&move, "window.titlebar.height", 40, CHANGE, 0);
	fixtures += run(&resize, "window.resize_grip", 2, CHANGE, 0);
	fixtures += run(&resize, "window.min_width", 400, CHANGE, 0);
	fixtures += run(&close, "window.button.size", 30, CLEAR, 0);
	fixtures += run(&close, "window.titlebar.height", 46, TOKEN, 0);
	fixtures += run(&max, "window.titlebar.height", 46, QUEUED_UP, 0);
	fixtures += run(&move, "window.border.width", 6, QUEUED_UP, 0);
	fixtures += run(&close, "window.button.size", 30, OTHER_POINTER, 0);
	fixtures += run(&close, "window.button.size", 0, SAME, 0);
	fixtures += run(&collapse, "window.button.active_color", 0, PAINT, 0);
	fixtures += run(&move, "window.titlebar.color", 0, PAINT, 0);
	fixtures += run(&resize, "window.border.active_color", 0, PAINT, 0);
#ifdef XUI_WINDOW_STYLE_FAULTS
	/* Registered keys are shared. Only the inline and resolved arrays precede damage. */
	fixtures += run(&close, "window.button.size", 30, REJECT_COPY, 0);
	fixtures += run(&resize, "window.resize_grip", 2, REJECT_RESOLVE, 1);
	fixtures += run(&max, "window.titlebar.height", 46, REJECT_DAMAGE, 2);
	fixtures += run(&max, "window.titlebar.height", 46, RESTORE_DAMAGE, 2);
#endif
	printf("Window style capture: %d mismatches, %d fixture failures\n", failures, fixtures);
	return fixtures ? 1 : failures ? 2 : 0;
}
