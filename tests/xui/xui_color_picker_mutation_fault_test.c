#include "xui.h"
#include "xui_test_proxy.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

static const uint32_t initial[] = {0x11223344u, 0x88776655u};
static const uint32_t replacement[] = {0xff334455u};
static const uint32_t changed = 0xabcdef30u;
typedef unsigned (*fault_proc)(size_t, unsigned);
static fault_proc damage_fault;
static int failures;
static const char* scenario;

#define CHECK(expr) do { if ( !(expr) ) { \
	fprintf(stderr, "%s:%d: %s\n", scenario, __LINE__, #expr); \
	++failures; \
} } while (0)

typedef struct {
	xui_context context;
	xui_widget picker, panel;
	unsigned owner_value, panel_node, panel_tree, panel_focus, changes;
	int reenter;
	xui_test_proxy_state_t proxy;
} fixture_t;

static void accessible_event(xui_context context, xui_widget widget,
	const xui_accessibility_event_t* event, void* user)
{
	fixture_t* f = user;
	(void)context;
	if ( widget == f->picker && event->iType == XUI_ACCESSIBLE_EVENT_VALUE_CHANGED ) ++f->owner_value;
	if ( widget != f->panel ) return;
	if ( event->iType == XUI_ACCESSIBLE_EVENT_NODE_CHANGED ) ++f->panel_node;
	if ( event->iType == XUI_ACCESSIBLE_EVENT_TREE_CHANGED ) ++f->panel_tree;
	if ( event->iType == XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED ) ++f->panel_focus;
}

static xui_accessible_node_t node(xui_widget widget, const char* name)
{
	int count = xuiWidgetGetAccessibleNodeCount(widget);
	for ( int i = 0; i < count; ++i ) {
		xui_accessible_node_t n = {.iSize = sizeof(n)};
		assert(xuiWidgetGetAccessibleNode(widget, i, &n) == XUI_OK);
		if ( n.sName && strcmp(n.sName, name) == 0 ) return n;
	}
	return (xui_accessible_node_t){0};
}

static void changed_event(xui_widget widget, uint32_t color, void* user)
{
	fixture_t* f = user;
	++f->changes;
	CHECK(widget == f->picker && xuiColorPickerGetColor(widget) == color);
	if ( !f->reenter ) return;
	int reenter = f->reenter;
	f->reenter = 0;
	xui_accessible_node_t hex = node(f->panel, "Hex color");
	CHECK(hex.sValue && strcmp(hex.sValue, "#ABCDEF30") == 0);
	if ( reenter == 2 ) {
		CHECK(xuiColorPickerSetPalette(widget, replacement, 1) == XUI_OK);
		return;
	}
	CHECK(xuiColorPickerSetColor(widget, replacement[0]) == XUI_OK);
	CHECK(xuiColorPickerSetPalette(widget, replacement, 1) == XUI_OK);
	CHECK(xuiColorPickerSetAlphaEnabled(widget, 0) == XUI_OK);
}

static void reset_events(fixture_t* f)
{
	assert(xuiUpdate(f->context, 0.0f) == XUI_OK);
	f->owner_value = f->panel_node = f->panel_tree = f->panel_focus = 0;
}

static void setup(fixture_t* f)
{
	xui_widget root;
	xui_color_picker_desc_t desc = {.iSize = sizeof(desc), .iColor = initial[0],
		.bAlphaEnabled = 1, .arrPalette = initial, .iPaletteCount = 2};
	xuiTestProxyInit(&f->proxy);
	assert(xuiCreate(&f->context) == XUI_OK && xuiSetProxy(f->context, &f->proxy.tProxy) == XUI_OK);
	assert(xuiInputViewport(f->context, 640.0f, 560.0f) == XUI_OK);
	assert(xuiWidgetCreate(f->context, &root) == XUI_OK);
	assert(xuiWidgetSetRect(root, (xui_rect_t){0, 0, 640, 560}) == XUI_OK);
	assert(xuiSetRootWidget(f->context, root) == XUI_OK);
	assert(xuiColorPickerCreate(f->context, &f->picker, &desc) == XUI_OK);
	assert(xuiWidgetSetRect(f->picker, (xui_rect_t){36, 32, 190, 30}) == XUI_OK);
	assert(xuiWidgetAddChild(root, f->picker) == XUI_OK);
	assert(xuiSetAccessibilityEventCallback(f->context, accessible_event, f) == XUI_OK);
	assert(xuiColorPickerSetChange(f->picker, changed_event, f) == XUI_OK);
	assert(xuiColorPickerOpen(f->picker) == XUI_OK && xuiRenderPrepare(f->context) == XUI_OK);
	f->panel = xuiColorPickerGetPanelWidget(f->picker);
	assert(f->panel && xuiGetFocusWidget(f->context) == f->panel);
	reset_events(f);
}

static void start_fault(fixture_t* f, int merge_owner)
{
	xui_rect_t r = xuiWidgetGetWorldRect(f->picker);
	xuiClearDamage(f->context);
	for ( int i = 0; i < 8 - merge_owner; ++i )
		assert(xuiInvalidateRect(f->context, (xui_rect_i_t){600, 400 + i * 4, 1, 1}) == XUI_OK);
	if ( merge_owner )
		assert(xuiInvalidateRect(f->context, (xui_rect_i_t){(int)r.fX + 1, (int)r.fY + 1, 1, 1}) == XUI_OK);
	assert(xuiGetDamageRects(f->context, NULL, 0) == 8);
	assert(damage_fault(16 * sizeof(xui_rect_i_t), 2) == 0);
}

static void finish_fault(int status)
{
	CHECK(status == XUI_ERROR_OUT_OF_MEMORY);
	CHECK(damage_fault(0, 0) > 0);
}

static int covers(xui_context context, xui_widget widget)
{
	xui_rect_i_t rects[16];
	xui_rect_t w = xuiWidgetGetWorldRect(widget);
	int count = xuiGetDamageRects(context, rects, 16);
	for ( int i = 0; i < count && i < 16; ++i ) {
		xui_rect_i_t r = rects[i];
		if ( r.iX <= w.fX && r.iY <= w.fY && r.iX + r.iW >= w.fX + w.fW &&
		     r.iY + r.iH >= w.fY + w.fH ) return 1;
	}
	return 0;
}

static void check_damage(fixture_t* f)
{
	CHECK(covers(f->context, f->picker));
	CHECK(covers(f->context, f->panel));
}

static int dispatch_key(fixture_t* f, int key)
{
	xui_event_t event = {.iSize = sizeof(event), .iType = XUI_EVENT_KEY_DOWN, .iKey = key, .pTarget = f->panel};
	return xuiDispatchEvent(f->context, &event);
}

static void press(fixture_t* f, xui_rect_t bounds, int release)
{
	assert(bounds.fW > 0 && bounds.fH > 0);
	float x = bounds.fX + bounds.fW / 2, y = bounds.fY + bounds.fH / 2;
	assert(xuiInputPointerDown(f->context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	assert(xuiDispatchPendingEvents(f->context) == XUI_OK);
	if ( release ) {
		assert(xuiInputPointerUp(f->context, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
		assert(xuiDispatchPendingEvents(f->context) == XUI_OK);
	}
}

static void begin_edit(fixture_t* f, const char* name, const char* text)
{
	press(f, node(f->panel, name).tBounds, 1);
	for ( ; *text; ++text ) {
		assert(xuiInputText(f->context, (unsigned char)*text) == XUI_OK);
		assert(xuiDispatchPendingEvents(f->context) == XUI_OK);
	}
	reset_events(f);
}

static void check_edit(fixture_t* f, const char* name, const char* text)
{
	xui_accessible_node_t n = node(f->panel, name);
	CHECK(n.iId != 0 && (n.iState & XUI_ACCESSIBLE_STATE_FOCUSED));
	CHECK(n.sValue && strcmp(n.sValue, text) == 0);
	CHECK(xuiGetFocusWidget(f->context) == f->panel && xuiColorPickerIsOpen(f->picker));
}

static void fault_color(int merge_owner)
{
	fixture_t f = {0};
	scenario = merge_owner ? "color/panel damage" : "color/owner damage";
	setup(&f);
	start_fault(&f, merge_owner);
	finish_fault(xuiColorPickerSetHex(f.picker, "#ABCDEF30"));
	CHECK(xuiColorPickerGetColor(f.picker) == initial[0]);
	CHECK(strcmp(xuiColorPickerGetHex(f.picker), "#11223344") == 0);
	CHECK(node(f.panel, "Palette color #11223344").iState & XUI_ACCESSIBLE_STATE_SELECTED);
	CHECK(xuiUpdate(f.context, 0.0f) == XUI_OK);
	CHECK(f.owner_value == 0 && f.panel_node == 0);
	xuiClearDamage(f.context);
	CHECK(xuiColorPickerSetHex(f.picker, "#ABCDEF30") == XUI_OK);
	CHECK(xuiColorPickerGetColor(f.picker) == changed && f.changes == 0);
	check_damage(&f);
	CHECK(xuiUpdate(f.context, 0.0f) == XUI_OK);
	CHECK(f.owner_value == 1 && f.panel_node == 1);
	xuiDestroy(f.context);
}

static void fault_alpha(int mode)
{
	fixture_t f = {0};
	scenario = mode == 0 ? "alpha/pending editor and focus" :
		(mode == 1 ? "alpha/focus without editor" : "alpha/retained drag");
	setup(&f);
	if ( mode == 0 ) {
		begin_edit(&f, "Alpha", "99");
		check_edit(&f, "Alpha", "99");
	} else if ( mode == 1 ) {
		uint64_t alpha = node(f.panel, "Alpha").iId;
		assert(alpha && xuiWidgetPerformAccessibleAction(f.panel, alpha, XUI_ACCESSIBLE_ACTION_FOCUS, NULL) == XUI_OK);
		reset_events(&f);
		check_edit(&f, "Alpha", "68");
	} else {
		press(&f, node(f.panel, "Hue").tBounds, 0);
		assert(xuiGetPointerCaptureEx(f.context, XUI_POINTER_ID_MOUSE, XUI_POINTER_TYPE_MOUSE) == f.panel);
		assert(xuiColorPickerGetActivePart(f.picker) == XUI_COLOR_PICKER_PART_HUE);
		reset_events(&f);
	}
	uint32_t before = xuiColorPickerGetColor(f.picker);
	unsigned changes_before = f.changes;
	start_fault(&f, 1);
	finish_fault(xuiColorPickerSetAlphaEnabled(f.picker, 0));
	CHECK(xuiColorPickerGetAlphaEnabled(f.picker) && xuiColorPickerGetColor(f.picker) == before);
	if ( mode == 2 ) {
		CHECK(xuiGetPointerCaptureEx(f.context, XUI_POINTER_ID_MOUSE, XUI_POINTER_TYPE_MOUSE) == f.panel);
		CHECK(xuiColorPickerGetActivePart(f.picker) == XUI_COLOR_PICKER_PART_HUE);
	} else {
		check_edit(&f, "Alpha", mode == 0 ? "99" : "68");
	}
	CHECK(xuiUpdate(f.context, 0.0f) == XUI_OK);
	CHECK(f.owner_value == 0 && f.panel_tree == 0 && f.panel_focus == 0);
	xuiClearDamage(f.context);
	CHECK(xuiColorPickerSetAlphaEnabled(f.picker, 0) == XUI_OK);
	CHECK(!xuiColorPickerGetAlphaEnabled(f.picker) && xuiColorPickerGetColor(f.picker) == (before | 0xffu));
	CHECK(node(f.panel, "Alpha").iId == 0);
	if ( mode == 2 ) {
		CHECK(xuiGetPointerCaptureEx(f.context, XUI_POINTER_ID_MOUSE, XUI_POINTER_TYPE_MOUSE) == NULL);
		CHECK(xuiColorPickerGetActivePart(f.picker) == XUI_COLOR_PICKER_PART_NONE);
	} else {
		check_edit(&f, "Hex color", "#112233");
	}
	check_damage(&f);
	CHECK(xuiUpdate(f.context, 0.0f) == XUI_OK);
	CHECK(f.owner_value == 1 && f.panel_tree == 1 && f.panel_focus == (unsigned)(mode != 2) && f.changes == changes_before);
	xuiDestroy(f.context);
}

static void fault_palette(void)
{
	fixture_t f = {0};
	scenario = "palette/identity and focus";
	setup(&f);
	xui_accessible_node_t last = node(f.panel, "Palette color #88776655");
	assert(last.iId != 0 && xuiWidgetPerformAccessibleAction(f.panel, last.iId, XUI_ACCESSIBLE_ACTION_FOCUS, NULL) == XUI_OK);
	reset_events(&f);
	start_fault(&f, 1);
	finish_fault(xuiColorPickerSetPalette(f.picker, replacement, 1));
	CHECK(xuiColorPickerGetPaletteCount(f.picker) == 2 && xuiColorPickerGetPaletteColor(f.picker, 1) == initial[1]);
	xui_accessible_node_t after = node(f.panel, "Palette color #88776655");
	CHECK(after.iId == last.iId && (after.iState & XUI_ACCESSIBLE_STATE_FOCUSED));
	CHECK(xuiUpdate(f.context, 0.0f) == XUI_OK);
	CHECK(f.panel_tree == 0 && f.panel_focus == 0);
	xuiClearDamage(f.context);
	CHECK(xuiColorPickerSetPalette(f.picker, replacement, 1) == XUI_OK);
	after = node(f.panel, "Palette color #FF334455");
	CHECK(after.iId != 0 && after.iId != last.iId && (after.iState & XUI_ACCESSIBLE_STATE_FOCUSED));
	CHECK(xuiWidgetPerformAccessibleAction(f.panel, last.iId, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL) == XUI_ERROR_NOT_FOUND);
	CHECK(xuiColorPickerGetColor(f.picker) == initial[0]);
	check_damage(&f);
	CHECK(xuiUpdate(f.context, 0.0f) == XUI_OK);
	CHECK(f.panel_tree == 1 && f.panel_focus == 1 && f.changes == 0);
	xuiDestroy(f.context);
}

static void fault_hue(void)
{
	fixture_t f = {0};
	scenario = "HSV/same RGBA";
	setup(&f);
	assert(xuiColorPickerSetColor(f.picker, 0x80808044u) == XUI_OK);
	reset_events(&f);
	xui_accessible_node_t hue = node(f.panel, "Hue");
	assert(hue.iId != 0 && hue.tRange.fValue == 0);
	start_fault(&f, 1);
	finish_fault(xuiWidgetSetAccessibleNumberValue(f.panel, hue.iId, 180.0));
	CHECK(node(f.panel, "Hue").tRange.fValue == 0);
	CHECK(xuiUpdate(f.context, 0.0f) == XUI_OK);
	CHECK(f.panel_node == 0 && f.owner_value == 0);
	xuiClearDamage(f.context);
	CHECK(xuiWidgetSetAccessibleNumberValue(f.panel, hue.iId, 180.0) == XUI_OK);
	CHECK(fabs(node(f.panel, "Hue").tRange.fValue - 180.0) < 0.001 &&
		xuiColorPickerGetColor(f.picker) == 0x80808044u);
	check_damage(&f);
	CHECK(xuiUpdate(f.context, 0.0f) == XUI_OK);
	CHECK(f.panel_node == 1 && f.owner_value == 0 && f.changes == 0);
	xuiDestroy(f.context);
}

static void fault_commit(int channel, int accessible)
{
	fixture_t f = {0};
	const char* name = channel ? "Red" : "Hex color";
	const char* text = channel ? "99" : "ABCDEF30";
	scenario = accessible ? "channel/accessible replacement" : (channel ? "channel/Enter" : "hex/Enter and reentry");
	setup(&f);
	begin_edit(&f, name, text);
	check_edit(&f, name, text);
	xui_accessible_node_t field = node(f.panel, name);
	start_fault(&f, 0);
	finish_fault(accessible ? xuiWidgetSetAccessibleTextValue(f.panel, field.iId, "200") :
		dispatch_key(&f, XUI_KEY_ENTER));
	CHECK(xuiColorPickerGetColor(f.picker) == initial[0] && f.changes == 0);
	check_edit(&f, name, text);
	CHECK(xuiUpdate(f.context, 0.0f) == XUI_OK);
	CHECK(f.owner_value == 0 && f.panel_node == 0);
	xuiClearDamage(f.context);
	f.reenter = !channel;
	CHECK((accessible ? xuiWidgetSetAccessibleTextValue(f.panel, field.iId, "200") :
		dispatch_key(&f, XUI_KEY_ENTER)) == XUI_OK);
	CHECK(f.changes == 1 && xuiColorPickerGetChangeCount(f.picker) == 1);
	CHECK(xuiColorPickerGetColor(f.picker) == (accessible ? 0xc8223344u :
		(channel ? 0x63223344u : 0xff3344ffu)));
	if ( !channel ) {
		CHECK(xuiColorPickerGetPaletteColor(f.picker, 0) == replacement[0]);
		CHECK(!xuiColorPickerGetAlphaEnabled(f.picker));
	}
	check_damage(&f);
	CHECK(xuiUpdate(f.context, 0.0f) == XUI_OK);
	CHECK(f.owner_value == 1 && f.panel_node == 1);
	xuiDestroy(f.context);
}

static void palette_press_reentry(void)
{
	fixture_t f = {0};
	scenario = "palette press/reentrant replacement";
	setup(&f);
	begin_edit(&f, "Hex color", "ABCDEF30");
	f.reenter = 2;
	press(&f, node(f.panel, "Palette color #11223344").tBounds, 1);
	CHECK(f.changes == 1 && xuiColorPickerGetColor(f.picker) == changed);
	CHECK(xuiColorPickerGetPaletteColor(f.picker, 0) == replacement[0]);
	CHECK(xuiGetFocusWidget(f.context) == f.panel && xuiColorPickerIsOpen(f.picker));
	xuiDestroy(f.context);
}

int main(void)
{
	HMODULE dll = GetModuleHandleA("xge.dll");
	assert(dll);
	damage_fault = (fault_proc)GetProcAddress(dll, "xuiColorPickerTestDamageFault");
	assert(damage_fault);
	fault_color(0);
	fault_color(1);
	fault_alpha(0);
	fault_alpha(1);
	fault_alpha(2);
	fault_palette();
	fault_hue();
	fault_commit(0, 0);
	fault_commit(1, 0);
	fault_commit(1, 1);
	palette_press_reentry();
	printf("ColorPicker damage allocation scenarios: %d failed checks\n", failures);
	return failures ? 1 : 0;
}
