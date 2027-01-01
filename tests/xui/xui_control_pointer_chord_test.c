#ifdef _WIN32
#include <windows.h>
#include "xge.h"
#endif
#include "xui_control_pixel_test.h"

typedef struct activation_t {
	int count;
	int value;
} activation_t;

static void changed(xui_widget widget, int value, void* user)
{
	activation_t* activation = user;
	++activation->count;
	activation->value = value;
}

static void clicked(xui_widget widget, void* user)
{
	changed(widget, 1, user);
}

static int bind_button(xui_widget widget, activation_t* activation)
{
	return xuiButtonSetClick(widget, clicked, activation);
}

static int bind_link(xui_widget widget, activation_t* activation)
{
	return xuiHyperlinkSetClick(widget, clicked, activation);
}

typedef struct control_t {
	const char* name;
	int (*create)(xui_context, xui_widget*);
	int (*bind_click)(xui_widget, activation_t*);
	int (*bind_change)(xui_widget, void (*)(xui_widget, int, void*), void*);
	int (*value)(xui_widget);
} control_t;

#define CREATE_CONTROL(name) \
	static int create_##name(xui_context context, xui_widget* widget) \
	{ return xui##name##Create(context, widget, NULL); }
CREATE_CONTROL(Button)
CREATE_CONTROL(Hyperlink)
CREATE_CONTROL(CheckBox)
CREATE_CONTROL(CheckCard)
CREATE_CONTROL(Radio)
CREATE_CONTROL(Toggle)
#undef CREATE_CONTROL

static const control_t controls[] = {
	{"BUTTON", create_Button, bind_button, NULL, xuiButtonIsSelected},
	{"HYPERLINK", create_Hyperlink, bind_link, NULL, NULL},
	{"CHECKBOX", create_CheckBox, NULL, xuiCheckBoxSetChange, xuiCheckBoxGetCheckState},
	{"CHECKCARD", create_CheckCard, NULL, xuiCheckCardSetChange, xuiCheckCardGetChecked},
	{"RADIO", create_Radio, NULL, xuiRadioSetChange, xuiRadioGetChecked},
	{"TOGGLE", create_Toggle, NULL, xuiToggleSetChange, xuiToggleGetChecked},
};

#define L XUI_POINTER_BUTTON_LEFT
#define R XUI_POINTER_BUTTON_RIGHT
enum { DOWN, UP, MOVE, CANCEL };
enum { START = 40, DRAG = 80, SIBLING = 220, Y = 30, VISUAL_ONLY_RELEASED = -1 };

typedef struct step_t {
	const char* name;
	int action, x, button;
	unsigned buttons;
	int captured, active, activations;
} step_t;

#define LEFT_DOWN    {"left down",  DOWN, START, L, L,     1, 1, 0}
#define RIGHT_DOWN   {"right down", DOWN, START, R, R,     0, VISUAL_ONLY_RELEASED, 0}
#define ADD_LEFT     {"left down",  DOWN, START, L, L | R, 1, 1, 0}
#define ADD_RIGHT    {"right down", DOWN, START, R, L | R, 1, 1, 0}
#define RIGHT_UP     {"right up",   UP,   START, R, 0,     0, 0, 0}
#define DROP_RIGHT   {"right up",   UP,   START, R, L,     1, 1, 0}
#define LEFT_UP      {"left up",    UP,   START, L, 0,     0, 0, 1}
#define DROP_LEFT    {"left up",    UP,   START, L, R,     0, VISUAL_ONLY_RELEASED, 1}
#define NO_ACTIVATE  {"left up",    UP,   START, L, 0,     0, 0, 0}
#define RECOVERY     LEFT_DOWN, LEFT_UP

static const struct {
	const char* name;
	step_t steps[9];
} cases[] = {
	{"right only, then plain left", {RIGHT_DOWN, RIGHT_UP, RECOVERY}},
	{"left first, right released first", {LEFT_DOWN, ADD_RIGHT, DROP_RIGHT, LEFT_UP}},
	{"left first, left released first", {LEFT_DOWN, ADD_RIGHT, DROP_LEFT,
		{"right up", UP, START, R, 0, 0, 0, 1}}},
	{"right first, left released first", {RIGHT_DOWN, ADD_LEFT, DROP_LEFT,
		{"right up", UP, START, R, 0, 0, 0, 1}}},
	{"drag threshold crossed before right down", {LEFT_DOWN,
		{"move beyond threshold", MOVE, DRAG, 0, L, 1, 1, 0},
		{"move back", MOVE, START, 0, L, 1, 1, 0},
		ADD_RIGHT, DROP_RIGHT, NO_ACTIVATE, RECOVERY}},
	{"drag threshold crossed with both buttons held", {LEFT_DOWN, ADD_RIGHT,
		{"move beyond threshold", MOVE, DRAG, 0, L | R, 1, 1, 0},
		{"move back", MOVE, START, 0, L | R, 1, 1, 0},
		DROP_RIGHT, NO_ACTIVATE, RECOVERY}},
	{"missed left up", {LEFT_DOWN,
		{"move without buttons", MOVE, START, 0, 0, 0, 0, 0}, NO_ACTIVATE, RECOVERY}},
	{"missed left up while right held", {LEFT_DOWN, ADD_RIGHT,
		{"right only move", MOVE, START, 0, R, 0, VISUAL_ONLY_RELEASED, 0},
		{"late left up", UP, START, L, R, 0, VISUAL_ONLY_RELEASED, 0}, RIGHT_UP, RECOVERY}},
	{"missed right up while left held", {LEFT_DOWN, ADD_RIGHT,
		{"left only move", MOVE, START, 0, L, 1, 1, 0}, LEFT_UP}},
	{"pointer canceled after right release", {LEFT_DOWN, ADD_RIGHT, DROP_RIGHT,
		{"cancel", CANCEL, START, 0, 0, 0, 0, 0}, NO_ACTIVATE, RECOVERY}},
};

static const step_t sibling_chord[] = {
	{"right down on sibling", DOWN, SIBLING, R, R, 0, 0, 0}, ADD_LEFT,
	{"right up over the left control", UP, START, R, L, 1, 1, 0}, LEFT_UP, {0},
};

static void expect(const control_t* control, const char* test, const step_t* step,
	const char* property, int actual, int expected)
{
	++g_checks;
	if (actual != expected) {
		++g_failures;
		fprintf(stderr, "%s / %s / %s: %s = %d, expected %d\n",
			control->name, test, step->name, property, actual, expected);
	}
}

#ifdef _WIN32
static HWND native_window;

static int send_native_message(xui_context context, const step_t* step)
{
	RECT client;
	UINT message;
	xui_size_t viewport = xuiGetViewportSize(context);
	WPARAM buttons = (step->buttons & L ? MK_LBUTTON : 0) | (step->buttons & R ? MK_RBUTTON : 0);
	if (!GetClientRect(native_window, &client)) return XUI_ERROR_INVALID_STATE;
	switch (step->action) {
	case DOWN: message = step->button == L ? WM_LBUTTONDOWN : WM_RBUTTONDOWN; break;
	case UP: message = step->button == L ? WM_LBUTTONUP : WM_RBUTTONUP; break;
	case MOVE: message = WM_MOUSEMOVE; break;
	/* A controlled blur cancels XUI input; it is not a capture-steal test. */
	case CANCEL: message = WM_KILLFOCUS; break;
	default: return XUI_ERROR_INVALID_ARGUMENT;
	}
	LPARAM point = step->action == CANCEL ? 0 : MAKELPARAM(
		MulDiv(step->x, client.right, viewport.iW), MulDiv(Y, client.bottom, viewport.iH));
	SendMessageW(native_window, message, buttons, point);
	return XUI_OK;
}

static int send_native_step(xui_context context, const step_t* step)
{
	int result = send_native_message(context, step);
	return result == XUI_OK ? xuiPumpInput(context) : result;
}
#endif

static int send_step(xui_context context, const step_t* step)
{
#ifdef _WIN32
	if (native_window) return send_native_step(context, step);
#endif
	switch (step->action) {
	case DOWN: return xuiInputPointerDown(context, step->x, Y, step->button, step->buttons);
	case UP: return xuiInputPointerUp(context, step->x, Y, step->button, step->buttons);
	case MOVE: return xuiInputPointerMove(context, step->x, Y, step->buttons);
	case CANCEL: return xuiInputPointerCancelEx(context, XUI_POINTER_ID_MOUSE, XUI_POINTER_TYPE_MOUSE);
	default: return XUI_ERROR_INVALID_ARGUMENT;
	}
}

static int place_control(pixel_fixture_t* fixture, const control_t* control, int x,
	xui_widget* widget, activation_t* activation)
{
	return control->create(fixture->context, widget) == XUI_OK && *widget &&
	       xuiWidgetSetRect(*widget, (xui_rect_t){x - 20, 10, 140, 40}) == XUI_OK &&
	       xuiWidgetAddChild(fixture->root, *widget) == XUI_OK &&
	       (control->create != create_Button || xuiButtonSetSelectable(*widget, 1) == XUI_OK) &&
	       (!control->bind_click || control->bind_click(*widget, activation) == XUI_OK) &&
	       (!control->bind_change || control->bind_change(*widget, changed, activation) == XUI_OK);
}

static void run_case(const control_t* control, const char* test, const step_t* steps, int with_sibling)
{
	pixel_fixture_t fixture;
	xui_widget widget = NULL, sibling = NULL;
	activation_t activation = {0}, sibling_activation = {0};
	xui_interaction_policy_t policy = {.iSize = sizeof(policy)};
	if (!pixel_init(&fixture) ||
	    xuiGetInteractionPolicy(fixture.context, &policy) != XUI_OK) goto setup_failed;
	policy.iDragWidth = policy.iDragHeight = 6;
	if (xuiSetInteractionPolicy(fixture.context, &policy) != XUI_OK ||
	    !place_control(&fixture, control, START, &widget, &activation) ||
	    (with_sibling && !place_control(&fixture, control, SIBLING, &sibling, &sibling_activation)) ||
	    xuiLayout(fixture.context) != XUI_OK ||
	    xuiHitTest(fixture.context, START, Y, XUI_WIDGET_HIT_DEFAULT) != widget ||
	    xuiHitTest(fixture.context, DRAG, Y, XUI_WIDGET_HIT_DEFAULT) != widget ||
	    (with_sibling && xuiHitTest(fixture.context, SIBLING, Y, XUI_WIDGET_HIT_DEFAULT) != sibling)) goto setup_failed;

	for (const step_t* step = steps; step->name; ++step) {
		xui_context context = fixture.context;
		int result = send_step(context, step);
		expect(control, test, step, "input result", result, XUI_OK);
		if (result != XUI_OK) break;
		result = xuiDispatchPendingEvents(context);
		expect(control, test, step, "dispatch result", result, XUI_OK);
		if (result != XUI_OK) break;
		expect(control, test, step, "capture matches expected widget",
			xuiGetPointerCapture(context) == (step->captured ? widget : NULL), 1);
#ifdef _WIN32
		if (native_window && step->action != CANCEL)
			expect(control, test, step, "Win32 capture", GetCapture() == native_window, step->buttons != 0);
#endif
		expect(control, test, step, "active visual", !!(xuiWidgetGetStateId(widget) & XUI_WIDGET_STATE_ACTIVE), step->active == 1);
		if (step->active != VISUAL_ONLY_RELEASED)
			expect(control, test, step, "active input state", !!(xuiWidgetGetInputState(widget) & XUI_WIDGET_STATE_ACTIVE), step->active);
		expect(control, test, step, "callbacks", activation.count, step->activations);
		expect(control, test, step, "last callback value", activation.value, step->activations != 0);
		if (control->value)
			expect(control, test, step, "selected or checked", control->value(widget), step->activations != 0);
		if (sibling) {
			expect(control, test, step, "sibling callbacks", sibling_activation.count, 0);
			expect(control, test, step, "sibling active visual", !!(xuiWidgetGetStateId(sibling) & XUI_WIDGET_STATE_ACTIVE), 0);
			if (!(step->buttons & R))
				expect(control, test, step, "sibling active input state", !!(xuiWidgetGetInputState(sibling) & XUI_WIDGET_STATE_ACTIVE), 0);
		}
	}
	pixel_cleanup(&fixture);
	return;

setup_failed:
	++g_failures;
	fprintf(stderr, "%s / %s: fixture setup failed\n", control->name, test);
	pixel_cleanup(&fixture);
}

enum { DISABLE_CHILD, HIDE_CHILD, RETURN_BEFORE_UP, RETURN_BEFORE_DOWN, OWNER_CASES };

static void keyboard_owner(const control_t* control, int scenario, int key)
{
	pixel_fixture_t fixture;
	xui_widget widget = NULL, child = NULL;
	activation_t activation = {0};
	if (!pixel_init(&fixture) || !place_control(&fixture, control, START, &widget, &activation)) {
		PIXEL_CHECK(0);
		goto done;
	}
	xui_context ctx = fixture.context;
	PIXEL_CHECK(xuiWidgetCreate(ctx, &child) == XUI_OK && xuiWidgetAddChild(widget, child) == XUI_OK);
	PIXEL_CHECK(xuiSetFocusWidget(ctx, widget) == XUI_OK && xuiDispatchPendingEvents(ctx) == XUI_OK);
	/* Key events are immediate. Focus changes can still be in the queue. */
	if (scenario != RETURN_BEFORE_DOWN) PIXEL_CHECK(xuiInputKeyDown(ctx, key, 0) == XUI_OK);
	if (scenario == DISABLE_CHILD) PIXEL_CHECK(xuiWidgetSetEnabled(child, 0) == XUI_OK);
	if (scenario == HIDE_CHILD) PIXEL_CHECK(xuiWidgetSetVisible(child, 0) == XUI_OK);
	if (scenario == RETURN_BEFORE_UP || scenario == RETURN_BEFORE_DOWN) {
		PIXEL_CHECK(xuiSetFocusWidget(ctx, NULL) == XUI_OK && xuiSetFocusWidget(ctx, widget) == XUI_OK);
		if (scenario == RETURN_BEFORE_DOWN) {
			PIXEL_CHECK(xuiInputKeyDown(ctx, key, 0) == XUI_OK);
			PIXEL_CHECK(xuiDispatchPendingEvents(ctx) == XUI_OK);
		}
	}
	PIXEL_CHECK(xuiGetFocusWidget(ctx) == widget && activation.count == 0);
	if (scenario != RETURN_BEFORE_UP) PIXEL_CHECK(xuiWidgetGetStateId(widget) & XUI_WIDGET_STATE_ACTIVE);
	PIXEL_CHECK(xuiInputKeyUp(ctx, key, 0) == XUI_OK);
	PIXEL_CHECK(!(xuiWidgetGetStateId(widget) & XUI_WIDGET_STATE_ACTIVE));
	PIXEL_CHECK(xuiDispatchPendingEvents(ctx) == XUI_OK && activation.count == (scenario != RETURN_BEFORE_UP));
done:
	pixel_cleanup(&fixture);
}

static int shortcut(xui_widget w, const xui_event_t* e, void* user)
{
	(void)w;
	PIXEL_CHECK(e->iType == XUI_EVENT_HOTKEY && e->iModifiers == XUI_MOD_CTRL);
	++*(int*)user;
	return XUI_EVENT_DISPATCH_STOP;
}

static void keyboard_focus(const control_t* control)
{
	pixel_fixture_t fixture;
	xui_widget widget = NULL;
	activation_t activation = {0};
	if (!pixel_init(&fixture) || !place_control(&fixture, control, START, &widget, &activation)) {
		PIXEL_CHECK(0);
		goto done;
	}
	xui_context ctx = fixture.context;
	if (control->create == create_Hyperlink)
		PIXEL_CHECK(xuiHyperlinkSetText(widget, "Cached link") == XUI_OK);
	int count = xuiWidgetGetCacheStateCount(widget);
	int lazy = control->create != create_CheckCard && control->create != create_Hyperlink;
	PIXEL_CHECK(xuiLayout(ctx) == XUI_OK && xuiInputPointerMove(ctx, START, Y, 0) == XUI_OK &&
		xuiDispatchPendingEvents(ctx) == XUI_OK && xuiWidgetGetStateId(widget) == XUI_WIDGET_STATE_HOVER);
	PIXEL_CHECK(xuiInputKeyDown(ctx, XUI_KEY_TAB, 0) == XUI_OK && xuiInputKeyUp(ctx, XUI_KEY_TAB, 0) == XUI_OK &&
		xuiDispatchPendingEvents(ctx) == XUI_OK && xuiGetFocusWidget(ctx) == widget);
	PIXEL_CHECK(xuiWidgetGetStateId(widget) == (XUI_WIDGET_STATE_FOCUS | XUI_WIDGET_STATE_HOVER));
	PIXEL_CHECK(xuiRenderPrepare(ctx) == XUI_OK && xuiWidgetGetCacheStateCount(widget) == count + lazy);
	xui_render_stats_t stats = {.iSize = sizeof(stats)};
	xuiTestRecorderResetTextCounters(&fixture.proxy);
	for (int i = 0; i < 2; ++i) {
		PIXEL_CHECK(xuiInputPointerMove(ctx, i ? START : SIBLING, Y, 0) == XUI_OK &&
			xuiDispatchPendingEvents(ctx) == XUI_OK && xuiRenderPrepare(ctx) == XUI_OK);
		PIXEL_CHECK(xuiWidgetGetStateId(widget) == (XUI_WIDGET_STATE_FOCUS | (i ? XUI_WIDGET_STATE_HOVER : 0)));
		PIXEL_CHECK(xuiGetRenderStats(ctx, &stats) == XUI_OK && !stats.iUpdatedCaches &&
			!xuiTestRecorderGetTextShapeCount(&fixture.proxy));
	}
	int calls = 0;
	const int keys[] = {XUI_KEY_SPACE, XUI_KEY_ENTER};
	for (int i = 0; i < 2; ++i) {
		uint32_t down = 0, up = 0;
		PIXEL_CHECK(xuiHotKeyRegister(ctx, fixture.root, keys[i], XUI_MOD_CTRL, shortcut, &calls) == XUI_OK);
		PIXEL_CHECK(xuiInputKeyDownEx(ctx, keys[i], XUI_MOD_CTRL, &down) == XUI_OK &&
			down == (XUI_INPUT_RESULT_CONSUMED | XUI_INPUT_RESULT_HOTKEY) && calls == i + 1);
		PIXEL_CHECK(xuiWidgetGetStateId(widget) == (XUI_WIDGET_STATE_FOCUS | XUI_WIDGET_STATE_HOVER));
		PIXEL_CHECK(xuiInputKeyUpEx(ctx, keys[i], XUI_MOD_CTRL, &up) == XUI_OK && up == 0 && !activation.count);
	}
	PIXEL_CHECK(xuiInputKeyDown(ctx, XUI_KEY_SPACE, 0) == XUI_OK &&
		xuiWidgetGetStateId(widget) == (XUI_WIDGET_STATE_FOCUS | XUI_WIDGET_STATE_ACTIVE));
	PIXEL_CHECK(xuiRenderPrepare(ctx) == XUI_OK && xuiWidgetGetCacheStateCount(widget) == count + 2 * lazy);
	PIXEL_CHECK(xuiInputKeyDown(ctx, XUI_KEY_ESCAPE, 0) == XUI_OK && xuiInputKeyUp(ctx, XUI_KEY_ESCAPE, 0) == XUI_OK &&
		xuiInputKeyUp(ctx, XUI_KEY_SPACE, 0) == XUI_OK && activation.count == 0 &&
		xuiWidgetGetStateId(widget) == (XUI_WIDGET_STATE_FOCUS | XUI_WIDGET_STATE_HOVER));
	PIXEL_CHECK(xuiInputPointerDown(ctx, START, Y, L, L) == XUI_OK && xuiDispatchPendingEvents(ctx) == XUI_OK &&
		xuiWidgetGetStateId(widget) == (XUI_WIDGET_STATE_ACTIVE | (lazy ? 0 : XUI_WIDGET_STATE_FOCUS)));
	PIXEL_CHECK(xuiInputPointerUp(ctx, START, Y, L, 0) == XUI_OK && xuiDispatchPendingEvents(ctx) == XUI_OK &&
		activation.count == 1);
	PIXEL_CHECK(xuiInputKeyDown(ctx, XUI_KEY_SPACE, 0) == XUI_OK &&
		(xuiWidgetGetStateId(widget) & XUI_WIDGET_STATE_FOCUS));
done:
	pixel_cleanup(&fixture);
}

static int run_matrix(void)
{
	for (size_t i = 0; i < sizeof(controls) / sizeof(controls[0]); ++i) {
		int checks = g_checks, failures = g_failures;
		keyboard_focus(&controls[i]);
		for (int scenario = 0; scenario < OWNER_CASES; ++scenario) {
			keyboard_owner(&controls[i], scenario, XUI_KEY_SPACE);
			if (controls[i].create == create_CheckCard) keyboard_owner(&controls[i], scenario, XUI_KEY_ENTER);
		}
		for (size_t j = 0; j < sizeof(cases) / sizeof(cases[0]); ++j)
			run_case(&controls[i], cases[j].name, cases[j].steps, 0);
		run_case(&controls[i], "right on sibling, left holds capture", sibling_chord, 1);
		printf("%s: %d checks, %d failures\n", controls[i].name, g_checks - checks, g_failures - failures);
	}
	return pixel_result("xui_control_pointer_chord_test");
}

#ifdef _WIN32
static void run_native_capture_case(HWND other, const char* name, int pending, int cancel_mode)
{
	const control_t* control = &controls[0];
	const step_t down = LEFT_DOWN, add_right = ADD_RIGHT, up = NO_ACTIVATE, right_up = RIGHT_UP;
	const step_t loss = {.name = "capture lost"}, recovery = {.name = "fresh click"};
	const uint64_t touch = 17;
	pixel_fixture_t fixture;
	xui_widget widget = NULL, sibling = NULL;
	activation_t activation = {0}, sibling_activation = {0};
	const LPARAM key = 1 | ((LPARAM)MapVirtualKeyW('A', MAPVK_VK_TO_VSC) << 16);
	if (!pixel_init(&fixture) || !place_control(&fixture, control, START, &widget, &activation) ||
		!place_control(&fixture, control, SIBLING, &sibling, &sibling_activation) ||
		xuiLayout(fixture.context) != XUI_OK || xuiSetFocusWidget(fixture.context, widget) != XUI_OK) {
		++g_failures;
		fprintf(stderr, "%s: capture fixture setup failed\n", name);
		pixel_cleanup(&fixture);
		return;
	}
	xui_context context = fixture.context;
	SendMessageW(native_window, WM_KEYDOWN, 'A', key);
	expect(control, name, &down, "mouse down", send_native_message(context, &down), XUI_OK);
	expect(control, name, &down, "right joins chord", send_native_message(context, &add_right), XUI_OK);
	if (!pending) {
		expect(control, name, &down, "pump before loss", xuiPumpInput(context), XUI_OK);
		expect(control, name, &down, "XUI captures mouse", xuiGetPointerCapture(context) == widget, 1);
		expect(control, name, &down, "XUI captures touch",
			xuiSetPointerCaptureEx(context, touch, XUI_POINTER_TYPE_TOUCH, sibling), XUI_OK);
	}
	expect(control, name, &down, "native capture", GetCapture() == native_window, 1);
	expect(control, name, &down, "held key", xgeKeyDown('A'), 1);
	if (cancel_mode) SendMessageW(native_window, WM_CANCELMODE, 0, 0);
	else SetCapture(other);
	expect(control, name, &loss, "native capture changed", GetCapture() == (cancel_mode ? NULL : other), 1);
	expect(control, name, &loss, "pump loss", xuiPumpInput(context), XUI_OK);
	expect(control, name, &loss, "XUI mouse capture cleared", xuiGetPointerCapture(context) == NULL, 1);
	expect(control, name, &loss, "active visual cleared", !!(xuiWidgetGetStateId(widget) & XUI_WIDGET_STATE_ACTIVE), 0);
	expect(control, name, &loss, "active input cleared", !!(xuiWidgetGetInputState(widget) & XUI_WIDGET_STATE_ACTIVE), 0);
	expect(control, name, &loss, "left button cleared", xgeMouseDown(XGE_MOUSE_LEFT), 0);
	expect(control, name, &loss, "right button cleared", xgeMouseDown(XGE_MOUSE_RIGHT), 0);
	expect(control, name, &loss, "keyboard focus preserved", xuiGetFocusWidget(context) == widget, 1);
	expect(control, name, &loss, "held key preserved", xgeKeyDown('A'), 1);
	if (!pending) {
		expect(control, name, &loss, "touch capture preserved",
			xuiGetPointerCaptureEx(context, touch, XUI_POINTER_TYPE_TOUCH) == sibling, 1);
		expect(control, name, &loss, "clean up touch",
			xuiInputPointerCancelEx(context, touch, XUI_POINTER_TYPE_TOUCH), XUI_OK);
	}
	if (GetCapture() == other) ReleaseCapture();
	if (!pending) {
		expect(control, name, &up, "orphan left up", send_native_step(context, &up), XUI_OK);
		expect(control, name, &right_up, "orphan right up", send_native_step(context, &right_up), XUI_OK);
		expect(control, name, &up, "orphan up did not activate", activation.count, 0);
	}
	SendMessageW(native_window, WM_KEYUP, 'A', key | (LPARAM)0xC0000000u);
	expect(control, name, &recovery, "fresh down", send_native_step(context, &down), XUI_OK);
	expect(control, name, &recovery, "native capture reacquired", GetCapture() == native_window, 1);
	expect(control, name, &recovery, "fresh up", send_native_step(context, &up), XUI_OK);
	expect(control, name, &recovery, "native capture released", GetCapture() == NULL, 1);
	expect(control, name, &recovery, "one real click", activation.count, 1);
	expect(control, name, &recovery, "sibling not activated", sibling_activation.count, 0);
	if (pending) send_native_step(context, &right_up);
	pixel_cleanup(&fixture);
}

static int native_capture_only;

static int send_native_key(xui_context context, UINT message, UINT key, UINT state)
{
	UINT scan = MapVirtualKeyW(key, MAPVK_VK_TO_VSC);
	if ( !scan ) return XUI_ERROR_INVALID_STATE;
	SendMessageW(native_window, message, key, (LPARAM)(state | (scan << 16) | 1u));
	return xuiPumpInput(context);
}

static void run_native_key_repeat_case(const control_t* control)
{
	const char* name = "Space repeat after refocus";
	const step_t press = {.name = "press"}, repeat = {.name = "repeat"}, release = {.name = "release"};
	pixel_fixture_t f;
	xui_widget target = NULL, other = NULL;
	activation_t actions = {0}, other_actions = {0};
	if (!pixel_init(&f) || !place_control(&f, control, START, &target, &actions) ||
		!place_control(&f, control, SIBLING, &other, &other_actions) ||
		xuiLayout(f.context) != XUI_OK || xuiSetFocusWidget(f.context, target) != XUI_OK) {
		++g_failures;
		fprintf(stderr, "%s / %s: fixture setup failed\n", control->name, name);
		goto done;
	}
	expect(control, name, &press, "key down", send_native_key(f.context, WM_KEYDOWN, VK_SPACE, 0), XUI_OK);
	expect(control, name, &press, "initial visual pressed", !!(xuiWidgetGetStateId(target) & XUI_WIDGET_STATE_ACTIVE), 1);
	expect(control, name, &repeat, "focus away", xuiSetFocusWidget(f.context, other), XUI_OK);
	expect(control, name, &repeat, "repeat on different target", send_native_key(f.context, WM_KEYDOWN, VK_SPACE, 0x40000000u), XUI_OK);
	expect(control, name, &repeat, "different target not pressed", !!(xuiWidgetGetStateId(other) & XUI_WIDGET_STATE_ACTIVE), 0);
	expect(control, name, &repeat, "focus back", xuiSetFocusWidget(f.context, target), XUI_OK);
	expect(control, name, &repeat, "repeat on original target", send_native_key(f.context, WM_KEYDOWN, VK_SPACE, 0x40000000u), XUI_OK);
	expect(control, name, &repeat, "original target not rearmed", !!(xuiWidgetGetStateId(target) & XUI_WIDGET_STATE_ACTIVE), 0);
	expect(control, name, &release, "key up", send_native_key(f.context, WM_KEYUP, VK_SPACE, 0xC0000000u), XUI_OK);
	expect(control, name, &release, "no stale activation", actions.count + other_actions.count, 0);
	expect(control, name, &press, "fresh key down", send_native_key(f.context, WM_KEYDOWN, VK_SPACE, 0), XUI_OK);
	expect(control, name, &repeat, "hold repeat", send_native_key(f.context, WM_KEYDOWN, VK_SPACE, 0x40000000u), XUI_OK);
	expect(control, name, &release, "fresh key up", send_native_key(f.context, WM_KEYUP, VK_SPACE, 0xC0000000u), XUI_OK);
	expect(control, name, &release, "only fresh press activates", actions.count, 1);
done:
	pixel_cleanup(&f);
}

static int count_native_navigation(xui_widget widget, const xui_event_t* event, void* user)
{
	(void)widget;
	if ( event->iType == XUI_EVENT_KEY_DOWN && event->iKey == XUI_KEY_RIGHT ) ++*(int*)user;
	return XUI_OK;
}

static int run_native_key_repeat(void)
{
	const step_t navigation = {.name = "queued Right repeat"};
	pixel_fixture_t f;
	xui_widget child = NULL;
	int target = 0, parent = 0;
	g_checks = g_failures = 0;
	for (size_t i = 0; i < sizeof(controls) / sizeof(*controls); ++i)
		run_native_key_repeat_case(&controls[i]);
	if (pixel_init(&f)) {
		PIXEL_CHECK(xuiWidgetCreate(f.context, &child) == XUI_OK &&
			xuiWidgetSetRect(child, (xui_rect_t){20, 10, 100, 40}) == XUI_OK &&
			xuiWidgetAddChild(f.root, child) == XUI_OK && xuiWidgetSetFocusable(child, 1) == XUI_OK &&
			xuiLayout(f.context) == XUI_OK && xuiSetFocusWidget(f.context, child) == XUI_OK &&
			xuiGetFocusWidget(f.context) == child);
		PIXEL_CHECK(xuiWidgetSetEventHandler(child, XUI_EVENT_KEY_DOWN, count_native_navigation, &target) == XUI_OK &&
			xuiWidgetSetEventHandler(f.root, XUI_EVENT_KEY_DOWN, count_native_navigation, &parent) == XUI_OK);
		xge_input_event_t key = {.iSize = sizeof(key), .iType = XGE_EVENT_KEY_DOWN,
			.iKey = XGE_KEY_RIGHT, .iFlags = XGE_INPUT_EVENT_FLAG_SYNTHETIC};
		PIXEL_CHECK(xgeInputEventPost(&key) == XGE_OK);
		key.iFlags |= XGE_INPUT_EVENT_FLAG_REPEAT;
		PIXEL_CHECK(xgeInputEventPost(&key) == XGE_OK && xuiPumpInput(f.context) == XUI_OK);
		expect(&controls[0], "navigation", &navigation, "focused key downs", target, 2);
		expect(&controls[0], "navigation", &navigation, "ancestor key downs", parent, 2);
	} else PIXEL_CHECK(0 && "native repeat fixture setup");
	pixel_cleanup(&f);
	return pixel_result("xui_control_win32_key_repeat_test");
}

static void check_native_event_queue(pixel_fixture_t* fixture, const char* name, HWND other)
{
	const control_t* control = &controls[0];
	const step_t down = LEFT_DOWN, right = ADD_RIGHT, partial = DROP_RIGHT, up = LEFT_UP;
	const step_t result = {.name = "mouse event order"};
	const int released[] = {XGE_EVENT_MOUSE_DOWN, XGE_EVENT_MOUSE_DOWN, XGE_EVENT_MOUSE_UP, XGE_EVENT_MOUSE_UP};
	const int cancelled[] = {XGE_EVENT_MOUSE_DOWN, XGE_EVENT_MOUSE_DOWN, XGE_EVENT_MOUSE_CANCEL};
	const int* expected = other ? cancelled : released;
	const int count = other ? 3 : 4;
	xge_input_event_t event;
	int actual = 0;
	while (xgeInputEventGet(&event) == 1) {}
	expect(control, name, &down, "send left down", send_native_message(fixture->context, &down), XUI_OK);
	expect(control, name, &right, "send right down", send_native_message(fixture->context, &right), XUI_OK);
	if (other) {
		SetCapture(other);
		ReleaseCapture();
	} else {
		expect(control, name, &partial, "send right up", send_native_message(fixture->context, &partial), XUI_OK);
		expect(control, name, &up, "send left up", send_native_message(fixture->context, &up), XUI_OK);
	}
	while (xgeInputEventGet(&event) == 1) {
		if (event.iType != XGE_EVENT_MOUSE_DOWN && event.iType != XGE_EVENT_MOUSE_UP &&
			event.iType != XGE_EVENT_MOUSE_CANCEL) continue;
		expect(control, name, &result, "event type", event.iType, actual < count ? expected[actual] : -1);
		if (event.iType == XGE_EVENT_MOUSE_CANCEL) {
			expect(control, name, &result, "no changed button", event.iButton, 0);
			expect(control, name, &result, "empty button mask", event.iButtons == 0, 1);
			expect(control, name, &result, "mouse pointer", event.iPointerId == 0, 1);
			expect(control, name, &result, "native source", !!(event.iFlags & XGE_INPUT_EVENT_FLAG_SYNTHETIC), 0);
		}
		++actual;
	}
	expect(control, name, &result, "event count", actual, count);
}

static int run_native_capture(void)
{
	g_checks = g_failures = 0;
	HWND other = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 20, 20,
		NULL, NULL, GetModuleHandleW(NULL), NULL);
	if (!other) {
		fprintf(stderr, "Could not create alternate capture HWND (%lu)\n", GetLastError());
		return 1;
	}
	run_native_capture_case(other, "actual Win32 capture transfer", 0, 0);
	run_native_capture_case(other, "actual Win32 cancel mode", 0, 1);
	run_native_capture_case(other, "transfer before async input pump", 1, 0);
	pixel_fixture_t fixture;
	if (pixel_init(&fixture)) {
		check_native_event_queue(&fixture, "normal release has no XGE cancel", NULL);
		check_native_event_queue(&fixture, "capture transfer reports exactly one XGE cancel", other);
		const step_t up = NO_ACTIVATE, right_up = RIGHT_UP;
		send_native_step(fixture.context, &up);
		send_native_step(fixture.context, &right_up);
	} else {
		++g_failures;
		fprintf(stderr, "Native event queue fixture setup failed\n");
	}
	pixel_cleanup(&fixture);
	DestroyWindow(other);
	return pixel_result("xui_control_win32_capture_test");
}

static int native_frame(void* user)
{
	int* result = user;
	native_window = (HWND)xgePlatformNativeHandle();
	if (!native_window || !IsWindow(native_window)) {
		fprintf(stderr, "XGE Win32 window unavailable\n");
	} else {
		ShowWindow(native_window, SW_HIDE);
		puts("Controlled Win32 messages through XGE (test proxy renderer)");
		*result = native_capture_only ? 0 : run_matrix();
		if (run_native_capture() != 0) *result = 1;
		if (!native_capture_only && run_native_key_repeat() != 0) *result = 1;
	}
	xgeQuit();
	return XGE_OK;
}
#endif

int main(int argc, char** argv)
{
	if (argc == 1) return run_matrix();
#ifdef _WIN32
	if (argc == 2 && (strcmp(argv[1], "--win32") == 0 || strcmp(argv[1], "--win32-capture") == 0)) {
		int result = 1;
		xge_desc_t desc = {0};
		native_capture_only = strcmp(argv[1], "--win32-capture") == 0;
		desc.iWidth = 640;
		desc.iHeight = 480;
		desc.sTitle = "XUI control chord test";
		desc.iFlags = XGE_INIT_OFFSCREEN;
		desc.iRunMode = XGE_RUN_GAME_LOOP;
		if (xgeInit(&desc) != XGE_OK) {
			fprintf(stderr, "XGE initialization failed\n");
			return 1;
		}
		int status = xgeRun(native_frame, &result);
		xgeUnit();
		return status == XGE_OK ? result : 1;
	}
#endif
	fprintf(stderr, "Unexpected command line\n");
	return 2;
}
