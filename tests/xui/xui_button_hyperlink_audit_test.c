#include "xui_control_pixel_test.h"

typedef struct control_t {
	const char* name;
	int role;
	int (*create)(xui_context, xui_widget*);
	int (*setText)(xui_widget, const char*);
	int (*setClick)(xui_widget, void (*)(xui_widget, void*), void*);
	int (*setOwned)(xui_widget, void (*)(xui_widget, void*), void*, const xui_callback_owner_t*);
	uint32_t (*state)(xui_widget);
} control_t;

static int create_button(xui_context ctx, xui_widget* out)
{
	return xuiButtonCreate(ctx, out, NULL);
}

static int create_link(xui_context ctx, xui_widget* out)
{
	return xuiHyperlinkCreate(ctx, out, NULL);
}

static const control_t controls[] = {
	{"BUTTON", XUI_ACCESSIBLE_ROLE_BUTTON, create_button, xuiButtonSetText,
		xuiButtonSetClick, xuiButtonSetClickOwned, xuiButtonGetState},
	{"HYPERLINK", XUI_ACCESSIBLE_ROLE_LINK, create_link, xuiHyperlinkSetText,
		xuiHyperlinkSetClick, xuiHyperlinkSetClickOwned, xuiHyperlinkGetState},
};

static void count_click(xui_widget widget, void* raw)
{
	++*(int*)raw;
}

static int stop_child_pointer(xui_widget widget, const xui_event_t* event, void* raw)
{
	if (event->iPhase != XUI_EVENT_PHASE_TARGET) return XUI_OK;
	if (event->iType == XUI_EVENT_POINTER_CLICK) ++*(int*)raw;
	return XUI_EVENT_DISPATCH_STOP;
}

static int count_left_pointer(xui_widget widget, const xui_event_t* event, void* raw)
{
	if (event->iPhase == XUI_EVENT_PHASE_TARGET && event->iButton == XUI_POINTER_BUTTON_LEFT)
		++*(int*)raw;
	return XUI_OK;
}

static void pointer(pixel_fixture_t* f, int down, int x, int y, int button, unsigned buttons)
{
	PIXEL_CHECK((down ? xuiInputPointerDown : xuiInputPointerUp)(f->context, x, y, button, buttons) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
}

static void interaction(pixel_fixture_t* f, const control_t* control, xui_widget host, xui_widget widget)
{
	int clicks = 0, childClicks = 0;
	xui_widget child = NULL;
	const unsigned left = XUI_POINTER_BUTTON_LEFT;
	xui_rect_t world = xuiWidgetGetWorldRect(widget);
	int x = world.fX + world.fW - 4, y = world.fY + world.fH / 2;
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	uint32_t result = 0;

	PIXEL_CHECK(control->setClick(widget, count_click, &clicks) == XUI_OK);
	PIXEL_CHECK(xuiSetFocusWidget(f->context, NULL) == XUI_OK &&
		xuiInputKeyDown(f->context, XUI_KEY_TAB, 0) == XUI_OK &&
		xuiGetFocusWidget(f->context) == widget);
	PIXEL_CHECK(xuiInputKeyDown(f->context, XUI_KEY_SPACE, 0) == XUI_OK &&
		xuiInputKeyDown(f->context, XUI_KEY_SPACE, 0) == XUI_OK &&
		(control->state(widget) & XUI_WIDGET_STATE_ACTIVE) != 0 && clicks == 0);
	PIXEL_CHECK(xuiInputKeyUp(f->context, XUI_KEY_SPACE, 0) == XUI_OK && clicks == 1);
	PIXEL_CHECK(xuiInputKeyDown(f->context, XUI_KEY_ENTER, 0) == XUI_OK && clicks == 2);

	pointer(f, 1, x, y, XUI_POINTER_BUTTON_RIGHT, XUI_POINTER_BUTTON_RIGHT);
	pointer(f, 0, x, y, XUI_POINTER_BUTTON_RIGHT, 0);
	PIXEL_CHECK(clicks == 2 && xuiGetPointerCapture(f->context) == NULL);
	pointer(f, 1, x, y, left, left);
	PIXEL_CHECK(xuiGetPointerCapture(f->context) == widget);
	pointer(f, 0, x, world.fY + world.fH + 4, left, 0);
	PIXEL_CHECK(clicks == 2 && xuiGetPointerCapture(f->context) == NULL);
	pointer(f, 1, x, y, left, left);
	PIXEL_CHECK(xuiInputPointerCancelEx(f->context, XUI_POINTER_ID_MOUSE,
		XUI_POINTER_TYPE_MOUSE) == XUI_OK && xuiDispatchPendingEvents(f->context) == XUI_OK);
	pointer(f, 0, x, y, left, 0);
	PIXEL_CHECK(clicks == 2 && xuiGetPointerCapture(f->context) == NULL);

	PIXEL_CHECK(xuiWidgetCreate(f->context, &child) == XUI_OK && child != NULL);
	if (child == NULL) return;
	PIXEL_CHECK(xuiWidgetSetRect(child, (xui_rect_t){8, 4, 42, 20}) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetFocusable(child, 1) == XUI_OK);
	PIXEL_CHECK(xuiWidgetAddChild(widget, child) == XUI_OK && xuiLayout(f->context) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetEventHandler(child, XUI_EVENT_POINTER_DOWN, stop_child_pointer, &childClicks) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetEventHandler(child, XUI_EVENT_POINTER_CLICK, stop_child_pointer, &childClicks) == XUI_OK);
	xui_rect_t childRect = xuiWidgetGetWorldRect(child);
	int cx = childRect.fX + childRect.fW / 2, cy = childRect.fY + childRect.fH / 2;
	PIXEL_CHECK(xuiHitTest(f->context, cx, cy, XUI_WIDGET_HIT_DEFAULT) == child);
	pointer(f, 1, cx, cy, left, left);
	PIXEL_CHECK(xuiGetPointerCapture(f->context) == NULL);
	pointer(f, 0, cx, cy, left, 0);
	PIXEL_CHECK(childClicks == 1 && clicks == 2);
	PIXEL_CHECK(xuiSetFocusWidget(f->context, child) == XUI_OK);
	PIXEL_CHECK(xuiInputKeyDownEx(f->context, XUI_KEY_SPACE, 0, &result) == XUI_OK &&
		(result & XUI_INPUT_RESULT_CONSUMED) == 0);
	PIXEL_CHECK(xuiInputKeyUp(f->context, XUI_KEY_SPACE, 0) == XUI_OK && clicks == 2);
	PIXEL_CHECK(xuiWidgetDestroyChecked(child) == XUI_OK);

	PIXEL_CHECK(xuiWidgetSetAccessibleName(widget, "Explicit name") == XUI_OK &&
		xuiWidgetGetAccessibleNode(widget, 0, &node) == XUI_OK &&
		node.iRole == control->role && node.sName && strcmp(node.sName, "Explicit name") == 0);
	if (control->role == XUI_ACCESSIBLE_ROLE_BUTTON) {
		PIXEL_CHECK(xuiButtonSetSelectable(widget, 1) == XUI_OK &&
			xuiWidgetPerformAccessibleAction(widget, 1, XUI_ACCESSIBLE_ACTION_TOGGLE, NULL) == XUI_OK &&
			xuiWidgetGetAccessibleNode(widget, 0, &node) == XUI_OK &&
			(node.iState & XUI_ACCESSIBLE_STATE_CHECKED) != 0 && clicks == 3);
	} else {
		PIXEL_CHECK(xuiWidgetPerformAccessibleAction(widget, 1, XUI_ACCESSIBLE_ACTION_TOGGLE, NULL) == XUI_ERROR_UNSUPPORTED);
		PIXEL_CHECK(xuiWidgetPerformAccessibleAction(widget, 1, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL) == XUI_OK && clicks == 3);
	}
	PIXEL_CHECK(xuiWidgetSetEnabled(host, 0) == XUI_OK &&
		xuiWidgetGetAccessibleNode(widget, 0, &node) == XUI_OK &&
		(node.iState & XUI_ACCESSIBLE_STATE_DISABLED) != 0 &&
		xuiWidgetPerformAccessibleAction(widget, 1, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL) == XUI_ERROR_INVALID_ARGUMENT);
	PIXEL_CHECK(xuiWidgetSetEnabled(host, 1) == XUI_OK && xuiWidgetSetVisible(host, 0) == XUI_OK &&
		xuiWidgetGetAccessibleNode(widget, 0, &node) == XUI_OK &&
		(node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) != 0 &&
		xuiWidgetPerformAccessibleAction(widget, 1, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL) == XUI_ERROR_INVALID_ARGUMENT);
	PIXEL_CHECK(xuiWidgetSetVisible(host, 1) == XUI_OK && xuiDispatchPendingEvents(f->context) == XUI_OK && clicks == 3);
	PIXEL_CHECK(control->setClick(widget, NULL, NULL) == XUI_OK);
}

static void button_keyboard_cancel(pixel_fixture_t* f, xui_widget host, xui_widget button)
{
	int clicks = 0, cancels = 0;
	uint32_t result = 0;
	PIXEL_CHECK(xuiWidgetSetFocusScope(host, 1) == XUI_OK &&
		xuiWidgetSetCancelAction(host, count_click, &cancels) == XUI_OK &&
		xuiButtonSetClick(button, count_click, &clicks) == XUI_OK &&
		xuiSetFocusWidget(f->context, button) == XUI_OK);
	PIXEL_CHECK(xuiInputKeyDown(f->context, XUI_KEY_SPACE, 0) == XUI_OK &&
		(xuiButtonGetState(button) & XUI_WIDGET_STATE_ACTIVE) != 0);
	PIXEL_CHECK(xuiInputKeyDownEx(f->context, XUI_KEY_ESCAPE, 0, &result) == XUI_OK &&
		(result & XUI_INPUT_RESULT_CONSUMED) != 0 && cancels == 1 && clicks == 0);
	PIXEL_CHECK((xuiButtonGetState(button) & XUI_WIDGET_STATE_ACTIVE) == 0);
	for (int repeat = 0; repeat < 4; ++repeat) {
		PIXEL_CHECK(xuiInputKeyDown(f->context, XUI_KEY_SPACE, 0) == XUI_OK &&
			(xuiButtonGetState(button) & XUI_WIDGET_STATE_ACTIVE) == 0);
	}
	PIXEL_CHECK(xuiInputKeyUp(f->context, XUI_KEY_SPACE, 0) == XUI_OK && clicks == 0);
	PIXEL_CHECK(xuiInputKeyDown(f->context, XUI_KEY_SPACE, 0) == XUI_OK &&
		(xuiButtonGetState(button) & XUI_WIDGET_STATE_ACTIVE) != 0 &&
		xuiInputKeyUp(f->context, XUI_KEY_SPACE, 0) == XUI_OK && clicks == 1 && cancels == 1);
	PIXEL_CHECK(xuiButtonSetClick(button, NULL, NULL) == XUI_OK &&
		xuiWidgetSetCancelAction(host, NULL, NULL) == XUI_OK && xuiWidgetSetFocusScope(host, 0) == XUI_OK);
}

static void dpi_and_cache(pixel_fixture_t* f, const control_t* control, xui_widget widget)
{
	const float dpi[] = {1.0f, 1.25f, 1.5f, 2.0f, 1.0f};
	for (size_t i = 0; i < sizeof(dpi) / sizeof(dpi[0]); ++i) {
		xui_vec2_t size;
		PIXEL_CHECK(xuiSetVirtualDpi(f->context, dpi[i]) == XUI_OK && xuiLayout(f->context) == XUI_OK);
		PIXEL_CHECK(xuiWidgetMeasureContent(widget, (xui_vec2_t){300, 60}, &size) == XUI_OK &&
			size.fX > 0 && size.fX <= 300 && size.fY > 0 && size.fY <= 60);
		xuiTestRecorderResetTextCounters(&f->proxy);
		PIXEL_CHECK(xuiRenderPrepare(f->context) == XUI_OK);
		xui_surface cache = xuiWidgetGetCacheSurface(widget, xuiWidgetGetStateId(widget));
		PIXEL_CHECK(cache != NULL);
		if (cache == NULL) continue;
		xui_rect_t content = xuiWidgetGetContentRect(widget);
		xui_rect_t text = xuiTestSurfaceGetLastTextRect(cache);
		PIXEL_CHECK(xuiTestSurfaceGetTextDrawCount(cache) > 0 &&
			text.fX >= content.fX && text.fY >= content.fY &&
			text.fW > 0 && text.fH > 0 &&
			text.fX + text.fW <= content.fX + content.fW &&
			text.fY + text.fH <= content.fY + content.fH);
		PIXEL_CHECK(xuiTestRecorderGetTextMeasureCount(&f->proxy) == 0 &&
			xuiTestRecorderGetTextShapeCount(&f->proxy) == (control->role == XUI_ACCESSIBLE_ROLE_LINK));
		int draws = xuiTestSurfaceGetDrawCount(cache);
		xuiTestRecorderResetTextCounters(&f->proxy);
		PIXEL_CHECK(xuiRenderPrepare(f->context) == XUI_OK &&
			xuiWidgetGetCacheSurface(widget, xuiWidgetGetStateId(widget)) == cache &&
			xuiTestSurfaceGetDrawCount(cache) == draws &&
			xuiTestRecorderGetTextMeasureCount(&f->proxy) == 0 &&
			xuiTestRecorderGetTextShapeCount(&f->proxy) == 0);
		xui_rect_t world = xuiWidgetGetWorldRect(widget);
		int x = world.fX + world.fW / 2, y = world.fY + world.fH / 2;
		PIXEL_CHECK(xuiHitTest(f->context, x, y, XUI_WIDGET_HIT_DEFAULT) == widget);
		if (control->role == XUI_ACCESSIBLE_ROLE_LINK)
			PIXEL_CHECK(xuiQueryCursor(f->context, x, y) == XUI_CURSOR_HAND);
	}
}

typedef struct owner_t {
	const control_t* control;
	int refs, calls, failures;
	int reject;
} owner_t;

static bool hold(const void* raw)
{
	owner_t* owner = (owner_t*)raw;
	if (owner->reject || !owner->refs) return false;
	++owner->refs;
	return true;
}

static bool drop(const void* raw)
{
	owner_t* owner = (owner_t*)raw;
	return --owner->refs >= 0;
}

static bool refs(const void* raw, size_t* out)
{
	const owner_t* owner = raw;
	*out = (size_t)owner->refs;
	return owner->refs > 0;
}

static bool trace(const void* raw, xrtownershipvisitor visit, void* user)
{
	return true;
}

static const xrtownershipops owner_ops = {refs, trace};

static void destroy_from_click(xui_widget widget, void* raw)
{
	owner_t* owner = raw;
	++owner->calls;
	if (owner->refs != 2) ++owner->failures;
	if (owner->control->setClick(widget, NULL, NULL) != XUI_OK) ++owner->failures;
	if (xuiWidgetDestroyChecked(widget) < XUI_OK) ++owner->failures;
	if (owner->refs != 1) ++owner->failures;
}

static void lifetime(pixel_fixture_t* f, const control_t* control, xui_widget host, xui_widget widget)
{
	owner_t owner = {.control = control, .refs = 1};
	owner_t failing = {.control = control, .refs = 1, .reject = 1};
	xui_callback_owner_t good = {{&owner, &owner_ops}, hold, drop};
	xui_callback_owner_t bad = {{&failing, &owner_ops}, hold, drop};
	int surfaces = xuiTestRecorderGetSurfaceDestroyCount(&f->proxy);
	PIXEL_CHECK(control->setOwned(widget, destroy_from_click, &owner, &good) == XUI_OK &&
		owner.refs == 2 && drop(&owner));
	PIXEL_CHECK(control->setOwned(widget, destroy_from_click, &failing, &bad) != XUI_OK &&
		owner.refs == 1 && failing.refs == 1);
	xrtClearError();
	PIXEL_CHECK(xuiWidgetPerformAccessibleAction(widget, 1, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL) == XUI_OK &&
		owner.calls == 1 && owner.failures == 0 && owner.refs == 0 && failing.calls == 0);
	if (xuiWidgetGetFirstChild(host) == widget)
		PIXEL_CHECK(control->setClick(widget, NULL, NULL) == XUI_OK);
	PIXEL_CHECK(xuiWidgetGetChildCount(host) == 0 && xuiRenderPrepare(f->context) == XUI_OK &&
		xuiTestRecorderGetSurfaceDestroyCount(&f->proxy) > surfaces);
}

static int finalize_resource(xui_resource_group group, void* raw)
{
	int* drops = *(int**)raw;
	++*drops;
	return XUI_OK;
}

static void managed_resources(const control_t* control)
{
	xui_test_recorder_t source;
	owner_t backend = {.refs = 1};
	xui_callback_owner_t binding = {{&backend, &owner_ops}, hold, drop};
	xui_resource_group group = NULL;
	xui_context context = NULL;
	xui_widget widget = NULL;
	xui_font font = NULL;
	xui_surface surface = NULL;
	void* payload = NULL;
	int fontDrops = 0, surfaceDrops = 0;

	xuiTestRecorderInit(&source);
	source.hooks.fontLoadSystem = NULL;
	PIXEL_CHECK(xuiTestGroupCreate(&source.hooks, &binding, &group) == XUI_OK && group);
	if (!group) return;
	PIXEL_CHECK(xuiTestGroupContext(group,NULL,&context) == XUI_OK && context);
	if (!context) goto cleanup;
	PIXEL_CHECK(control->create(context, &widget) == XUI_OK && widget);
	if (!widget) goto cleanup;
	PIXEL_CHECK(xuiFontCreateOwned(group, sizeof(int*), finalize_resource, &font, &payload) == XUI_OK && font);
	if (!font) goto cleanup;
	*(int**)payload = &fontDrops;
	if (control->role == XUI_ACCESSIBLE_ROLE_BUTTON) {
		const uint32_t states[] = {0, XUI_WIDGET_STATE_HOVER, XUI_WIDGET_STATE_ACTIVE,
			XUI_WIDGET_STATE_FOCUS, XUI_WIDGET_STATE_DISABLED, XUI_BUTTON_STATE_CHECKED};
		PIXEL_CHECK(xuiButtonSetFont(widget, font) == XUI_OK);
		PIXEL_CHECK(xuiSurfaceCreateOwned(group, sizeof(int*), finalize_resource, &surface, &payload) == XUI_OK && surface);
		if (!surface) goto cleanup;
		*(int**)payload = &surfaceDrops;
		PIXEL_CHECK(xuiButtonSetIcon(widget, surface, (xui_rect_t){0}) == XUI_OK &&
			xuiButtonSetBadgeSurface(widget, surface, (xui_rect_t){0}) == XUI_OK);
		xui_nine_patch_t patch = {.iSize = sizeof(patch), .pSurface = surface};
		for (size_t i = 0; i < sizeof(states) / sizeof(states[0]); ++i)
			PIXEL_CHECK(xuiButtonSetPatch(widget, states[i], &patch) == XUI_OK);
		PIXEL_CHECK(xuiSurfaceReleaseChecked(surface) == XUI_OK && surfaceDrops == 0);
		surface = NULL;
		PIXEL_CHECK(xuiButtonClearPatch(widget, XUI_WIDGET_STATE_FOCUS) == XUI_OK && surfaceDrops == 0);
	} else {
		PIXEL_CHECK(xuiHyperlinkSetFont(widget, font) == XUI_OK);
	}
	PIXEL_CHECK(xuiFontReleaseChecked(font) == XUI_OK && fontDrops == 0);
	font = NULL;
	PIXEL_CHECK(xuiWidgetDestroyChecked(widget) == XUI_OK && fontDrops == 1 &&
		surfaceDrops == (control->role == XUI_ACCESSIBLE_ROLE_BUTTON));
cleanup:
	if (font) xuiFontReleaseChecked(font);
	if (surface) xuiSurfaceReleaseChecked(surface);
	if (context) PIXEL_CHECK(xuiDestroyChecked(context) == XUI_OK);
	PIXEL_CHECK(xuiInternalGroupReleaseChecked(group) == XUI_OK && backend.refs == 1);
}

static void audit(const control_t* control)
{
	pixel_fixture_t f;
	xui_widget host = NULL, widget = NULL;
	int before = g_checks, failures = g_failures;
	if (!pixel_init(&f)) {
		PIXEL_CHECK(0 && "fixture setup");
		pixel_cleanup(&f);
		return;
	}
	PIXEL_CHECK(xuiWidgetCreate(f.context, &host) == XUI_OK && host);
	PIXEL_CHECK(control->create(f.context, &widget) == XUI_OK && widget);
	if (host && widget) {
		PIXEL_CHECK(xuiWidgetSetFocusable(host, 0) == XUI_OK);
		PIXEL_CHECK(xuiWidgetSetRect(host, (xui_rect_t){0, 0, 240, 100}) == XUI_OK &&
			xuiWidgetSetRect(widget, (xui_rect_t){16, 10, 132, 36}) == XUI_OK &&
			xuiWidgetAddChild(f.root, host) == XUI_OK && xuiWidgetAddChild(host, widget) == XUI_OK);
		PIXEL_CHECK(control->setText(widget, "Opens settings") == XUI_OK && xuiLayout(f.context) == XUI_OK);
		interaction(&f, control, host, widget);
		if (control->role == XUI_ACCESSIBLE_ROLE_BUTTON) button_keyboard_cancel(&f, host, widget);
		dpi_and_cache(&f, control, widget);
		lifetime(&f, control, host, widget);
	}
	pixel_cleanup(&f);
	managed_resources(control);
	printf("%s audit: %d checks, %d failures\n", control->name, g_checks - before, g_failures - failures);
}

/* Opt-in reproduction on a plain Widget: no Button/Hyperlink handler is involved. */
static int probe_shared_input(void)
{
	pixel_fixture_t f;
	int clicks = 0;
	if (!pixel_init(&f)) { pixel_cleanup(&f); return 1; }
	const unsigned left = XUI_POINTER_BUTTON_LEFT, right = XUI_POINTER_BUTTON_RIGHT;
	PIXEL_CHECK(xuiWidgetSetEventHandler(f.root, XUI_EVENT_POINTER_CLICK, count_left_pointer, &clicks) == XUI_OK);
	pointer(&f, 1, 30, 30, left, left);
	pointer(&f, 0, 30, 30, left, 0);
	PIXEL_CHECK(clicks == 1);
	pointer(&f, 1, 30, 30, left, left);
	pointer(&f, 1, 30, 30, right, left | right);
	pointer(&f, 0, 30, 30, right, left);
	pointer(&f, 0, 30, 30, left, 0);
	PIXEL_CHECK(clicks == 2);
	pixel_cleanup(&f);
	return pixel_result("shared mixed-button input probe");
}

int main(int argc, char** argv)
{
	if (argc == 2 && strcmp(argv[1], "--probe-shared-input") == 0) return probe_shared_input();
	for (size_t i = 0; i < sizeof(controls) / sizeof(controls[0]); ++i) audit(controls + i);
	return pixel_result("xui_button_hyperlink_audit_test");
}
