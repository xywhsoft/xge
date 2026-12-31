#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <uiautomation.h>
#include "xge.h"
#include "xui_control_pixel_test.h"

#define CHECK(expr) do { \
	++g_checks; \
	if (!(expr)) { ++g_failures; printf("line %d: %s\n", __LINE__, #expr); } \
} while (0)
#define OK(expr) CHECK((expr) == XUI_OK)

enum { REPS = 128, WIDTH = 640, HEIGHT = 480 };

static void configured_toggle(xui_widget toggle)
{
	OK(xuiToggleSetTrackSize(toggle, 40, 20));
	OK(xuiToggleSetThumbSize(toggle, 100));
	OK(xuiToggleSetInnerText(toggle, "Offline", "On"));
	OK(xuiToggleSetInnerTextMetrics(toggle, 4, 2));
	OK(xuiToggleSetGap(toggle, 6));
}

static void geometry_and_work(pixel_fixture_t* f, xui_widget box, xui_widget toggle)
{
	xui_vec2_t size = {0};
	const xui_vec2_t open = {400, 100}, capped = {24, 20}, width_only = {24, 100};
	xui_font tall = NULL;
	int box_work, toggle_work, paint_work;

	configured_toggle(toggle);
	OK(xuiCheckBoxSetIndicatorSize(box, 24));
	OK(xuiWidgetMeasureContent(toggle, open, &size));
	CHECK(size.fX == 144 && size.fY == 24); /* (16+56+8+2)+6+56 */
	OK(xuiWidgetSetRect(toggle, (xui_rect_t){8, 50, size.fX, size.fY}));
	OK(xuiLayout(f->context));
	OK(xuiToggleSetChecked(toggle, 1));
	for (int rtl = 0; rtl < 2; ++rtl) {
		OK(xuiToggleSetTextFlags(toggle, rtl ? XUI_TEXT_RTL : 0));
		for (int on = 0; on < 2; ++on) {
			OK(xuiToggleSetChecked(toggle, on));
			int trailing = rtl ? !on : on;
			float x = rtl ? 62 : 0;
			pixel_rect(xuiToggleGetTrackRect(toggle), x, 2, 82, 20);
			xuiTestSurfaceReset(f->target);
			pixel_paint(f, toggle, on ? XUI_TOGGLE_STATE_CHECKED : 0);
			pixel_rect(xuiToggleGetTrackRect(toggle), x, 2, 82, 20);
			pixel_rect(xuiToggleGetThumbRect(toggle), x + (trailing ? 64 : 2), 4, 16, 16);
			pixel_rect(xuiToggleGetTextRect(toggle), rtl ? 0 : 88, 0, 56, 24);
			CHECK(xuiTestSurfaceGetTextDrawCount(f->target) == 2);
			CHECK(strcmp(xuiTestSurfaceGetLastText(f->target), "Caption") == 0);
		}
	}
	/* A height cap alone must not hide a width dependency (and vice versa). */
	OK(f->proxy.hooks.fontLoadMemory(&f->proxy.hooks, &tall, "tall", 4, 32, XUI_FONT_FORMAT_TTF));
	OK(xuiCheckBoxSetFont(box, tall));
	OK(xuiToggleSetFont(toggle, tall));
	OK(xuiWidgetMeasureContent(box, width_only, &size));
	CHECK(size.fX == 24 && size.fY == 32);
	OK(xuiWidgetMeasureContent(toggle, width_only, &size));
	CHECK(size.fX == 24 && size.fY == 32);
	OK(xuiWidgetMeasureContent(box, (xui_vec2_t){400, 20}, &size));
	CHECK(size.fX == 144 && size.fY == 20);
	OK(xuiWidgetMeasureContent(toggle, (xui_vec2_t){400, 20}, &size));
	CHECK(size.fX == 256 && size.fY == 20);
	OK(xuiCheckBoxSetFont(box, NULL));
	OK(xuiToggleSetFont(toggle, NULL));
	if (tall) f->proxy.hooks.fontDestroy(&f->proxy.hooks, tall);

	xuiTestRecorderResetTextCounters(&f->proxy);
	for (int i = 0; i < REPS; ++i) {
		OK(xuiWidgetMeasureContent(box, capped, &size));
		CHECK(size.fX == 24 && size.fY == 20);
	}
	box_work = xuiTestRecorderGetTextMeasureCount(&f->proxy);
	CHECK(box_work == 0);
	xuiTestRecorderResetTextCounters(&f->proxy);
	for (int i = 0; i < REPS; ++i) {
		OK(xuiWidgetMeasureContent(toggle, capped, &size));
		CHECK(size.fX == 24 && size.fY == 20);
	}
	toggle_work = xuiTestRecorderGetTextMeasureCount(&f->proxy);
	CHECK(toggle_work == 0);

	/* Wider than the base track, but the 54-unit minimum already fills it. */
	OK(xuiToggleSetThumbSize(toggle, 16));
	OK(xuiWidgetSetRect(toggle, (xui_rect_t){8, 50, 50, 24}));
	xuiTestRecorderResetTextCounters(&f->proxy);
	for (int i = 0; i < REPS; ++i) {
		pixel_paint(f, toggle, XUI_TOGGLE_STATE_CHECKED);
		pixel_rect(xuiToggleGetTrackRect(toggle), 0, 2, 50, 20);
	}
	paint_work = xuiTestRecorderGetTextMeasureCount(&f->proxy);
	CHECK(paint_work == 0);
	printf("%d operations each; textMeasure: Checkbox capped=%d, Toggle capped=%d, Toggle saturated paint=%d\n",
		REPS, box_work, toggle_work, paint_work);
}

static void style_and_cache(pixel_fixture_t* f, xui_widget widget, int toggle)
{
	const uint32_t base = 0x203040ff, hot = 0x305070ff, down = 0x407020ff, off = 0x606060ff;
	const uint32_t flags[] = {0, XUI_WIDGET_STATE_HOVER, XUI_WIDGET_STATE_ACTIVE,
		XUI_WIDGET_STATE_HOVER, XUI_WIDGET_STATE_DISABLED, XUI_WIDGET_STATE_HOVER, 0};
	const uint32_t colors[] = {base, hot, down, hot, off, hot, base};
	xui_style_property_t prop = {.iSize = sizeof(prop), .sName = "text.color",
		.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_COLOR, .iColor = base}};
	xui_style_desc_t normal = {.iSize = sizeof(normal), .pProperties = &prop, .iPropertyCount = 1};
	xui_state_style_desc_t state = {.iSize = sizeof(state), .sClass = "audit-choice",
		.iStateMask = XUI_WIDGET_STATE_ACTIVE, .pProperties = &prop, .iPropertyCount = 1};
	xui_rect_t rect = xuiWidgetGetRect(widget);
	int x = (int)rect.fX + 5, y = (int)rect.fY + 5;
	xui_render_stats_t stats = {.iSize = sizeof(stats)};
	xui_rect_i_t damage = {0, 0, WIDTH, HEIGHT};
	int updates = 0, paint_calls;
	xui_surface target = NULL;
	OK(xuiTestSurfaceCreate(&f->proxy, &target, WIDTH, HEIGHT, XUI_SURFACE_USAGE_TARGET));
	if (!target) return;

	OK(xuiStyleSetClass(f->context, state.sClass, &normal));
	/* Earlier registered state rules win when both selectors match. */
	prop.tValue.iColor = down;
	OK(xuiStyleSetStateClass(f->context, &state));
	state.iStateMask = XUI_WIDGET_STATE_HOVER;
	prop.tValue.iColor = hot;
	OK(xuiStyleSetStateClass(f->context, &state));
	OK(xuiWidgetAddStyleClass(widget, state.sClass));
	OK(toggle ? xuiToggleSetDisabledTextColor(widget, off) : xuiCheckBoxSetDisabledTextColor(widget, off));
	OK(xuiWidgetSetRect(widget, (xui_rect_t){x - 5, y - 5, 220, 24}));
	OK(toggle ? xuiToggleSetChecked(widget, 0) : xuiCheckBoxSetCheckState(widget, XUI_CHECKBOX_CHECK_STATE_MIXED));
	for (int i = 0; i < (int)(sizeof(flags) / sizeof(flags[0])); ++i) {
		const uint32_t value = toggle ? (i > 2 ? XUI_TOGGLE_STATE_CHECKED : 0) :
			(i > 2 ? XUI_CHECKBOX_STATE_CHECKED : XUI_CHECKBOX_STATE_MIXED);
		switch (i) {
		case 1: OK(xuiInputPointerMove(f->context, x, y, 0)); break;
		case 2: OK(xuiInputPointerDown(f->context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT)); break;
		case 3: OK(xuiInputPointerUp(f->context, x, y, XUI_POINTER_BUTTON_LEFT, 0)); break;
		case 4: OK(xuiWidgetSetEnabled(widget, 0)); break;
		case 5: OK(xuiWidgetSetEnabled(widget, 1)); OK(xuiInputPointerMove(f->context, 500, 400, 0));
			OK(xuiInputPointerMove(f->context, x, y, 0)); break;
		case 6: OK(xuiInputPointerMove(f->context, 500, 400, 0)); OK(xuiSetFocusWidget(f->context, NULL)); break;
		}
		OK(xuiDispatchPendingEvents(f->context));
		OK(xuiRender(f->context, target, &damage, 1));
		if (xuiWidgetGetStateId(widget) != (flags[i] | value))
			printf("%s phase %d: state=%#x expected=%#x input=%#x at %d,%d\n",
				toggle ? "Toggle" : "Checkbox", i, xuiWidgetGetStateId(widget), flags[i] | value,
				xuiWidgetGetInputState(widget), x, y);
		CHECK(xuiWidgetGetStateId(widget) == (flags[i] | value));
		xui_surface cache = xuiWidgetGetCacheSurface(widget, flags[i] | value);
		CHECK(cache && xuiTestSurfaceGetLastTextColor(cache) == colors[i]);
	}
	xuiTestRecorderResetTextCounters(&f->proxy);
	for (int i = 0; i < REPS; ++i) {
		OK(xuiRender(f->context, target, &damage, 1));
		OK(xuiGetRenderStats(f->context, &stats));
		updates += stats.iUpdatedCaches;
	}
	paint_calls = xuiTestRecorderGetTextMeasureCount(&f->proxy);
	CHECK(updates == 0 && paint_calls == 0);
	printf("%s: %d steady renders, %d updated caches, %d textMeasure calls\n",
		toggle ? "Toggle" : "Checkbox", REPS, updates, paint_calls);
	f->proxy.hooks.surfaceDestroy(&f->proxy.hooks, target);
}

static int add_choices(pixel_fixture_t* f, xui_widget parent, xui_widget* box, xui_widget* toggle)
{
	const xui_checkbox_desc_t cb = {.iSize = sizeof(cb), .sText = "Caption"};
	const xui_toggle_desc_t sw = {.iSize = sizeof(sw), .sText = "Caption"};
	return xuiCheckBoxCreate(f->context, box, &cb) == XUI_OK &&
		xuiToggleCreate(f->context, toggle, &sw) == XUI_OK &&
		xuiWidgetAddChild(parent, *box) == XUI_OK && xuiWidgetAddChild(parent, *toggle) == XUI_OK &&
		xuiWidgetSetPadding(*box, (xui_thickness_t){0}) == XUI_OK &&
		xuiWidgetSetPadding(*toggle, (xui_thickness_t){0}) == XUI_OK &&
		xuiWidgetSetRect(*box, (xui_rect_t){8, 10, 220, 24}) == XUI_OK &&
		xuiWidgetSetRect(*toggle, (xui_rect_t){8, 50, 220, 24}) == XUI_OK;
}

typedef struct change_t {
	int toggle, calls, value, refs, holds, drops, final_drop, in_callback;
	xui_widget destroy_parent;
} change_t;

static bool hold_change(const void* raw)
{
	change_t* c = (change_t*)raw;
	++c->holds;
	++c->refs;
	return true;
}

static bool drop_change(const void* raw)
{
	change_t* c = (change_t*)raw;
	++c->drops;
	if (--c->refs == 0) {
		++c->final_drop;
		CHECK(!c->in_callback);
	}
	return true;
}

static bool count_change(const void* raw, size_t* count)
{
	*count = (size_t)((const change_t*)raw)->refs;
	return *count != 0;
}

static bool trace_change(const void* raw, xrtownershipvisitor visit, void* user)
{
	(void)raw; (void)visit; (void)user;
	return true;
}

static void changed(xui_widget widget, int value, void* user)
{
	change_t* c = user;
	++c->calls;
	c->value = value;
	CHECK((c->toggle ? xuiToggleGetChecked(widget) : xuiCheckBoxGetCheckState(widget)) == value);
	if (c->toggle) pixel_rect(xuiToggleGetThumbRect(widget), value ? 20 : 4, 5, 14, 14);
}

static void replace_on_change(xui_widget widget, int value, void* user)
{
	change_t* c = user;
	c->in_callback = 1;
	changed(widget, value, user);
	CHECK(c->refs == 2);
	if (c->destroy_parent) xuiWidgetDestroy(c->destroy_parent);
	else OK(c->toggle ? xuiToggleSetChange(widget, changed, c) : xuiCheckBoxSetChange(widget, changed, c));
	CHECK(c->refs >= 1 && c->final_drop == 0);
	c->in_callback = 0;
}

static void owned_cases(pixel_fixture_t* f)
{
	static const xrtownershipops ops = {count_change, trace_change};
	for (int destroy = 0; destroy < 2; ++destroy) {
		for (int toggle = 0; toggle < 2; ++toggle) {
			xui_widget parent = NULL, cb = NULL, sw = NULL;
			OK(xuiWidgetCreate(f->context, &parent));
			if (!parent) return;
			OK(xuiWidgetSetRect(parent, (xui_rect_t){0, 0, 300, 100}));
			OK(xuiWidgetAddChild(f->root, parent));
			CHECK(add_choices(f, parent, &cb, &sw));
			xui_widget w = toggle ? sw : cb;
			if (!w) return;
			change_t c = {.toggle = toggle, .refs = 1, .destroy_parent = destroy ? parent : NULL};
			const xui_callback_owner_t owner = {{&c, &ops}, hold_change, drop_change};
			const int action = XUI_ACCESSIBLE_ACTION_TOGGLE;
			xui_accessible_node_t node = {.iSize = sizeof(node)};
			OK(xuiWidgetGetAccessibleNode(w, 0, &node));
			OK(toggle ? xuiToggleSetChangeOwned(w, replace_on_change, &c, &owner) :
				xuiCheckBoxSetChangeOwned(w, replace_on_change, &c, &owner));
			CHECK(drop_change(&c) && c.refs == 1);
			OK(xuiWidgetPerformAccessibleAction(w, node.iId, action, NULL));
			CHECK(c.calls == 1 && c.value == 1 && c.holds == 2 && c.drops == 3 && c.final_drop == 1);
			if (!destroy) {
				OK(xuiWidgetPerformAccessibleAction(w, node.iId, action, NULL));
				CHECK(c.calls == 2 && c.value == 0 && c.holds == 2 && c.drops == 3);
				xuiWidgetDestroy(parent);
			}
			CHECK(xuiWidgetGetFirstChild(f->root) == NULL);
		}
	}
}

static int direct_cases(void)
{
	pixel_fixture_t f = {0};
	xui_widget cb = NULL, sw = NULL;
	int ok = pixel_init(&f) && add_choices(&f, f.root, &cb, &sw);
	CHECK(ok);
	if (ok) {
		int before = g_failures;
		geometry_and_work(&f, cb, sw);
		printf("Geometry/measure failures: %d\n", g_failures - before);
		before = g_failures;
		style_and_cache(&f, cb, 0);
		style_and_cache(&f, sw, 1);
		printf("Style/cache failures: %d\n", g_failures - before);
		xuiWidgetDestroy(cb);
		xuiWidgetDestroy(sw);
		before = g_failures;
		owned_cases(&f);
		printf("Owned callback failures: %d\n", g_failures - before);
	}
	pixel_cleanup(&f);
	return ok;
}

typedef struct native_fixture_t {
	pixel_fixture_t f;
	HWND window;
	RECT client;
	xui_widget box, toggle;
	change_t box_change, toggle_change;
	HANDLE disabled;
	DWORD owner_thread;
} native_fixture_t;

enum { DISABLE_TOGGLE = WM_APP + 1 };

static void pump(native_fixture_t* n)
{
	OK(xuiPumpInput(n->f.context));
	OK(xuiDispatchPendingEvents(n->f.context));
}

static void mouse(native_fixture_t* n, UINT message, WPARAM buttons, int x, int y)
{
	SendMessageW(n->window, message, buttons,
		MAKELPARAM(MulDiv(x, n->client.right, WIDTH), MulDiv(y, n->client.bottom, HEIGHT)));
	pump(n);
}

static void key(native_fixture_t* n, UINT message, UINT vk, int repeat)
{
	DWORD data = 1u | (MapVirtualKeyW(vk, MAPVK_VK_TO_VSC) << 16);
	if (message == WM_KEYUP) data |= 0xc0000000u;
	else if (repeat) data |= 0x40000000u;
	SendMessageW(n->window, message, vk, data);
	pump(n);
}

static void cancel_dialog(xui_widget widget, void* user)
{
	(void)widget;
	++*(int*)user;
}

static int bubble_escape(xui_widget widget, const xui_event_t* event, void* user)
{
	if (event->iPhase != XUI_EVENT_PHASE_BUBBLE || event->pTarget == widget || event->iKey != XUI_KEY_ESCAPE)
		return XUI_OK;
	++*(int*)user;
	return XUI_EVENT_DISPATCH_STOP;
}

static void dialog_escape(native_fixture_t* n, int use_handler)
{
	int cancels = 0;
	if (use_handler) OK(xuiWidgetSetEventHandler(n->f.root, XUI_EVENT_KEY_DOWN, bubble_escape, &cancels));
	else OK(xuiWidgetSetCancelAction(n->f.root, cancel_dialog, &cancels));
	for (int i = 0; i < 2; ++i) {
		xui_widget control = i ? n->toggle : n->box;
		uint32_t (*state)(xui_widget) = i ? xuiToggleGetState : xuiCheckBoxGetState;
		change_t* change = i ? &n->toggle_change : &n->box_change;
		int calls = change->calls;
		OK(xuiSetFocusWidget(n->f.context, control));
		key(n, WM_KEYDOWN, VK_SPACE, 0);
		CHECK(state(control) & XUI_WIDGET_STATE_ACTIVE);
		key(n, WM_KEYDOWN, VK_ESCAPE, 0);
		key(n, WM_KEYUP, VK_ESCAPE, 0);
		CHECK(cancels == i + 1 && !(state(control) & XUI_WIDGET_STATE_ACTIVE));
		key(n, WM_KEYDOWN, VK_SPACE, 1);
		CHECK(!(state(control) & XUI_WIDGET_STATE_ACTIVE));
		key(n, WM_KEYUP, VK_SPACE, 0);
		CHECK(change->calls == calls);
		key(n, WM_KEYDOWN, VK_SPACE, 0);
		key(n, WM_KEYUP, VK_SPACE, 0);
		CHECK(change->calls == calls + 1);
	}
	if (use_handler) OK(xuiWidgetSetEventHandler(n->f.root, XUI_EVENT_KEY_DOWN, NULL, NULL));
	else OK(xuiWidgetSetCancelAction(n->f.root, NULL, NULL));
}

static void keyboard_mouse(native_fixture_t* n)
{
	xui_context c = n->f.context;
	OK(xuiCheckBoxSetAutoThreeState(n->box, 1));
	OK(xuiSetFocusWidget(c, n->box));
	key(n, WM_KEYDOWN, VK_SPACE, 0);
	key(n, WM_KEYDOWN, VK_SPACE, 1);
	CHECK(n->box_change.calls == 0 && (xuiCheckBoxGetState(n->box) & XUI_WIDGET_STATE_ACTIVE));
	key(n, WM_KEYUP, VK_SPACE, 0);
	CHECK(n->box_change.calls == 1 && n->box_change.value == XUI_CHECKBOX_CHECK_STATE_CHECKED);
	mouse(n, WM_MOUSEMOVE, 0, 70, 20);
	mouse(n, WM_LBUTTONDOWN, MK_LBUTTON, 70, 20);
	mouse(n, WM_LBUTTONUP, 0, 70, 20);
	CHECK(n->box_change.calls == 2 && n->box_change.value == XUI_CHECKBOX_CHECK_STATE_MIXED);
	CHECK(!xuiCheckBoxGetChecked(n->box));
	mouse(n, WM_RBUTTONDOWN, MK_RBUTTON, 70, 20);
	mouse(n, WM_RBUTTONUP, 0, 70, 20);
	CHECK(n->box_change.calls == 2 && !(xuiCheckBoxGetState(n->box) & XUI_WIDGET_STATE_ACTIVE));
	mouse(n, WM_LBUTTONDOWN, MK_LBUTTON, 70, 20);
	OK(xuiWidgetSetEnabled(n->box, 0));
	mouse(n, WM_LBUTTONUP, 0, 70, 20);
	CHECK(n->box_change.calls == 2 && xuiWidgetGetStateId(n->box) ==
		(XUI_CHECKBOX_STATE_MIXED | XUI_WIDGET_STATE_DISABLED));
	OK(xuiWidgetSetEnabled(n->box, 1));
	OK(xuiCheckBoxSetAutoThreeState(n->box, 0));
	mouse(n, WM_LBUTTONDOWN, MK_LBUTTON, 70, 20);
	mouse(n, WM_LBUTTONUP, 0, 70, 20);
	CHECK(n->box_change.calls == 3 && n->box_change.value == XUI_CHECKBOX_CHECK_STATE_CHECKED);

	key(n, WM_KEYDOWN, VK_TAB, 0);
	key(n, WM_KEYUP, VK_TAB, 0);
	CHECK(xuiGetFocusWidget(c) == n->toggle);
	key(n, WM_KEYDOWN, VK_SPACE, 0);
	CHECK(xuiToggleGetState(n->toggle) & XUI_WIDGET_STATE_ACTIVE);
	key(n, WM_KEYDOWN, VK_ESCAPE, 0);
	key(n, WM_KEYUP, VK_ESCAPE, 0);
	key(n, WM_KEYDOWN, VK_SPACE, 1);
	key(n, WM_KEYUP, VK_SPACE, 0);
	CHECK(n->toggle_change.calls == 0 && !(xuiToggleGetState(n->toggle) & XUI_WIDGET_STATE_ACTIVE));
	key(n, WM_KEYDOWN, VK_SPACE, 0);
	key(n, WM_KEYUP, VK_SPACE, 0);
	CHECK(n->toggle_change.calls == 1 && n->toggle_change.value == 1);
	mouse(n, WM_LBUTTONDOWN, MK_LBUTTON, 60, 60);
	mouse(n, WM_MOUSEMOVE, MK_LBUTTON, 300, 100);
	mouse(n, WM_LBUTTONUP, 0, 300, 100);
	CHECK(n->toggle_change.calls == 1 && !(xuiToggleGetState(n->toggle) & XUI_WIDGET_STATE_ACTIVE));
	mouse(n, WM_LBUTTONDOWN, MK_LBUTTON, 60, 60);
	mouse(n, WM_LBUTTONUP, 0, 60, 60);
	CHECK(n->toggle_change.calls == 2 && n->toggle_change.value == 0);
}

static IUIAutomationElement* named(IUIAutomation* uia, IUIAutomationElement* root, const wchar_t* name)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* element = NULL;
	VARIANT v;
	VariantInit(&v);
	v.vt = VT_BSTR;
	v.bstrVal = SysAllocString(name);
	if (v.bstrVal && SUCCEEDED(IUIAutomation_CreatePropertyCondition(uia, UIA_NamePropertyId, v, &condition))) {
		CHECK(SUCCEEDED(IUIAutomationElement_FindFirst(root, TreeScope_Descendants, condition, &element)));
		IUIAutomationCondition_Release(condition);
	}
	VariantClear(&v);
	return element;
}

static void uia_state(IUIAutomationTogglePattern* pattern, enum ToggleState expected)
{
	enum ToggleState state = ToggleState_Off;
	CHECK(IUIAutomationTogglePattern_get_CurrentToggleState(pattern, &state) == S_OK && state == expected);
}

static DWORD WINAPI uia_client(void* user)
{
	native_fixture_t* n = user;
	IUIAutomation* uia = NULL;
	IUIAutomationElement* root = NULL;
	HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
	CHECK(SUCCEEDED(hr));
	if (FAILED(hr)) return 1;
	CHECK(SUCCEEDED(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER,
		&IID_IUIAutomation, (void**)&uia)) && uia);
	if (uia) CHECK(SUCCEEDED(IUIAutomation_ElementFromHandle(uia, n->window, &root)) && root);
	for (int i = 0; root && i < 2; ++i) {
		IUIAutomationElement* element = named(uia, root, i ? L"Audit Toggle" : L"Audit Checkbox");
		IUIAutomationTogglePattern* toggle = NULL;
		CONTROLTYPEID type = 0;
		BOOL enabled = TRUE;
		CHECK(element != NULL);
		if (!element) continue;
		CHECK(IUIAutomationElement_get_CurrentControlType(element, &type) == S_OK && type == UIA_CheckBoxControlTypeId);
		CHECK(IUIAutomationElement_get_CurrentIsEnabled(element, &enabled) == S_OK && enabled);
		CHECK(IUIAutomationElement_GetCurrentPattern(element, UIA_TogglePatternId, (IUnknown**)&toggle) == S_OK && toggle);
		if (toggle && !i) {
			uia_state(toggle, ToggleState_Indeterminate);
			CHECK(IUIAutomationTogglePattern_Toggle(toggle) == S_OK);
			uia_state(toggle, ToggleState_Off);
			CHECK(IUIAutomationTogglePattern_Toggle(toggle) == S_OK);
			uia_state(toggle, ToggleState_On);
		} else if (toggle) {
			uia_state(toggle, ToggleState_Off);
			CHECK(IUIAutomationTogglePattern_Toggle(toggle) == S_OK);
			uia_state(toggle, ToggleState_On);
			if (PostThreadMessageW(n->owner_thread, DISABLE_TOGGLE, 0, 0) &&
				WaitForSingleObject(n->disabled, 5000) == WAIT_OBJECT_0) {
				CHECK(IUIAutomationElement_get_CurrentIsEnabled(element, &enabled) == S_OK && !enabled);
				CHECK(IUIAutomationTogglePattern_Toggle(toggle) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
			} else CHECK(0);
		}
		if (toggle) IUIAutomationTogglePattern_Release(toggle);
		IUIAutomationElement_Release(element);
	}
	if (root) IUIAutomationElement_Release(root);
	if (uia) IUIAutomation_Release(uia);
	CoUninitialize();
	return 0;
}

static int native_ran;

static int native_frame(void* unused)
{
	native_fixture_t n = {.toggle_change = {.toggle = 1}};
	(void)unused;
	n.window = (HWND)xgePlatformNativeHandle();
	if (n.window) ShowWindow(n.window, SW_HIDE);
	CHECK(n.window && GetClientRect(n.window, &n.client));
	if (!n.window || !n.client.right || !n.client.bottom || !pixel_init(&n.f) ||
		!add_choices(&n.f, n.f.root, &n.box, &n.toggle)) goto finish;
	OK(xuiCheckBoxSetChange(n.box, changed, &n.box_change));
	OK(xuiToggleSetChange(n.toggle, changed, &n.toggle_change));
	OK(xuiLayout(n.f.context));
	pump(&n);
	int start = g_checks, failed = g_failures;
	keyboard_mouse(&n);
	printf("Win32 keyboard/mouse: %d checks, %d failures\n", g_checks - start, g_failures - failed);
	start = g_checks;
	failed = g_failures;
	dialog_escape(&n, 0);
	printf("Win32 dialog Escape: %d checks, %d failures\n", g_checks - start, g_failures - failed);
	start = g_checks;
	failed = g_failures;
	dialog_escape(&n, 1);
	printf("Win32 ancestor Escape: %d checks, %d failures\n", g_checks - start, g_failures - failed);
	start = g_checks;
	failed = g_failures;
	OK(xuiWidgetSetAccessibleName(n.box, "Audit Checkbox"));
	OK(xuiWidgetSetAccessibleName(n.toggle, "Audit Toggle"));
	OK(xuiCheckBoxSetAutoThreeState(n.box, 1));
	OK(xuiCheckBoxSetCheckState(n.box, XUI_CHECKBOX_CHECK_STATE_MIXED));
	OK(xuiToggleSetChecked(n.toggle, 0));
	CHECK(n.box_change.calls == 5 && n.toggle_change.calls == 4);
	pump(&n);
	n.owner_thread = GetCurrentThreadId();
	n.disabled = CreateEventW(NULL, FALSE, FALSE, NULL);
	HANDLE worker = n.disabled ? CreateThread(NULL, 0, uia_client, &n, 0, NULL) : NULL;
	CHECK(worker != NULL);
	if (worker) {
		DWORD started = GetTickCount(), result = 1;
		MSG msg;
		while (WaitForSingleObject(worker, 0) == WAIT_TIMEOUT) {
			if (GetTickCount() - started > 20000) {
				fputs("UIA client timed out\n", stderr);
				ExitProcess(2);
			}
			(void)MsgWaitForMultipleObjects(1, &worker, FALSE, 50, QS_ALLINPUT);
			while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
				if (!msg.hwnd && msg.message == DISABLE_TOGGLE) {
					OK(xuiWidgetSetEnabled(n.toggle, 0));
					SetEvent(n.disabled);
				} else DispatchMessageW(&msg);
			}
		}
		CHECK(GetExitCodeThread(worker, &result) && result == 0);
		CloseHandle(worker);
	}
	if (n.disabled) CloseHandle(n.disabled);
	CHECK(n.box_change.calls == 7 && n.box_change.value == XUI_CHECKBOX_CHECK_STATE_CHECKED);
	CHECK(n.toggle_change.calls == 5 && xuiToggleGetChecked(n.toggle));
	printf("Native UIA: %d checks, %d failures (including setup)\n", g_checks - start, g_failures - failed);
	native_ran = 1;
finish:
	pixel_cleanup(&n.f);
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	if (!direct_cases()) return pixel_result("Checkbox/Toggle round 25");
	WCHAR name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-Choices-Audit-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	HRESULT com = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
	const xge_desc_t settings = {.sTitle = "Checkbox and Toggle audit", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = FAILED(com) ? -1 : xgeInit(&settings);
	if (status == XGE_OK) { status = xgeRun(native_frame, NULL); xgeUnit(); }
	if (SUCCEEDED(com)) CoUninitialize();
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	if (!native_ran || status != XGE_OK) {
		fprintf(stderr, "Win32 fixture did not complete (status %d)\n", status);
		return 2;
	}
	return pixel_result("Checkbox/Toggle round 25");
}
