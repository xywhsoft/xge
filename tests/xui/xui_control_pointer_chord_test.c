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
CREATE_CONTROL(Radio)
CREATE_CONTROL(Toggle)
#undef CREATE_CONTROL

static const control_t controls[] = {
	{"BUTTON", create_Button, bind_button, NULL, xuiButtonIsSelected},
	{"HYPERLINK", create_Hyperlink, bind_link, NULL, NULL},
	{"CHECKBOX", create_CheckBox, NULL, xuiCheckBoxSetChange, xuiCheckBoxGetCheckState},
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

static int send_native_step(xui_context context, const step_t* step)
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
	return xuiProxyXgePumpInput(context);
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

static int run_matrix(void)
{
	for (size_t i = 0; i < sizeof(controls) / sizeof(controls[0]); ++i) {
		int checks = g_checks, failures = g_failures;
		for (size_t j = 0; j < sizeof(cases) / sizeof(cases[0]); ++j)
			run_case(&controls[i], cases[j].name, cases[j].steps, 0);
		run_case(&controls[i], "right on sibling, left holds capture", sibling_chord, 1);
		printf("%s: %d checks, %d failures\n", controls[i].name, g_checks - checks, g_failures - failures);
	}
	return pixel_result("xui_control_pointer_chord_test");
}

#ifdef _WIN32
static int native_frame(void* user)
{
	int* result = user;
	native_window = (HWND)xgePlatformNativeHandle();
	if (!native_window || !IsWindow(native_window)) {
		fprintf(stderr, "XGE Win32 window unavailable\n");
	} else {
		ShowWindow(native_window, SW_HIDE);
		puts("Controlled Win32 messages through XGE (test proxy renderer)");
		*result = run_matrix();
	}
	xgeQuit();
	return XGE_OK;
}
#endif

int main(int argc, char** argv)
{
	if (argc == 1) return run_matrix();
#ifdef _WIN32
	if (argc == 2 && strcmp(argv[1], "--win32") == 0) {
		int result = 1;
		xge_desc_t desc = {0};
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
