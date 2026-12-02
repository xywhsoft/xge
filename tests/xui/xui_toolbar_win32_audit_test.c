#include "xge.h"
#include "xui_test_proxy.h"

#include <windows.h>
#include <stdio.h>
#include <string.h>

enum { WIDTH = 400, HEIGHT = 300, AXIS = 150, CROSS = 36, TOGGLE = 3, MORE = 7 };

typedef struct fixture_t {
	xui_test_proxy_state_t proxy;
	xui_context ctx;
	xui_widget root, bar, before, after, overflow_menu;
	HWND window;
	RECT client;
	int selected, last, last_value, overflow, first, count, hotkeys;
	int menus, menu_index, menu_value, bubbled_menus;
	int overflow_commits, overflow_index, overflow_value, overflow_commit_on_more;
	float menu_x, menu_y;
	xui_widget menu_target;
	xui_draw_begin_proc draw_begin;
	xui_draw_end_proc draw_end;
	xui_data_object drag_data;
	int draw_depth, drag_leaves;
} fixture_t;

static int checks, failures, ran;
#define CHECK(expr) do { ++checks; if (!(expr)) { ++failures; \
	fprintf(stderr, "Toolbar Win32 line %d: %s\n", __LINE__, #expr); } } while (0)
#define OK(expr) CHECK((expr) == XUI_OK)

static void select_item(xui_widget bar, int index, int value, void* user)
{
	fixture_t* f = user;
	f->last = index;
	f->last_value = value;
	++f->selected;
}

static void select_more(xui_widget bar, int first, int count, void* user)
{
	fixture_t* f = user;
	f->first = first;
	f->count = count;
	++f->overflow;
}

static int context_item(xui_widget bar, int index, int value, float x, float y, void* user)
{
	fixture_t* f = user;
	++f->menus;
	f->menu_index = index;
	f->menu_value = value;
	f->menu_x = x;
	f->menu_y = y;
	return XUI_EVENT_DISPATCH_STOP;
}

static int context_bubble(xui_widget widget, const xui_event_t* event, void* user)
{
	fixture_t* f = user;
	if (event->iPhase == XUI_EVENT_PHASE_BUBBLE) {
		++f->bubbled_menus;
		f->menu_target = event->pTarget;
	}
	return XUI_OK;
}

static int shortcut(xui_widget widget, const xui_event_t* event, void* user)
{
	++((fixture_t*)user)->hotkeys;
	return XUI_EVENT_DISPATCH_STOP;
}

static int draw_begin(xui_proxy proxy, xui_draw_context* draw, xui_surface surface)
{
	fixture_t* f = proxy->pUser;
	int status = f->draw_begin(proxy, draw, surface);
	if (status == XUI_OK) ++f->draw_depth;
	return status;
}

static int draw_end(xui_proxy proxy, xui_draw_context draw)
{
	fixture_t* f = proxy->pUser;
	--f->draw_depth;
	return f->draw_end(proxy, draw);
}

static int pump(fixture_t* f)
{
	int status = xuiProxyXgePumpInput(f->ctx);
	return status == XUI_OK ? xuiDispatchPendingEvents(f->ctx) : status;
}

static void key(fixture_t* f, UINT vk, UINT scan, UINT modifier)
{
	BYTE old[256], state[256];
	if (!GetKeyboardState(old)) { CHECK(0); return; }
	memcpy(state, old, sizeof(state));
	state[VK_SHIFT] = state[VK_CONTROL] = state[VK_MENU] = state[VK_LWIN] = state[VK_RWIN] = 0;
	if (modifier) state[modifier] = 0x80;
	if (!SetKeyboardState(state)) { CHECK(0); return; }
	SendMessageW(f->window, WM_KEYDOWN, vk, 1 | (scan << 16));
	SendMessageW(f->window, WM_KEYUP, vk, 1 | (scan << 16) | 0xc0000000u);
	CHECK(SetKeyboardState(old));
	OK(pump(f));
}

static void mouse(fixture_t* f, UINT msg, WPARAM buttons, xui_rect_t hit)
{
	xui_rect_t world = xuiWidgetGetWorldRect(f->bar);
	int x = (int)(world.fX + hit.fX + hit.fW / 2);
	int y = (int)(world.fY + hit.fY + hit.fH / 2);
	SendMessageW(f->window, msg, buttons,
		MAKELPARAM(MulDiv(x, f->client.right, WIDTH), MulDiv(y, f->client.bottom, HEIGHT)));
	OK(pump(f));
}

static int resize_bar(fixture_t* f, int vertical, int axis)
{
	int status = xuiWidgetSetRect(f->bar, (xui_rect_t){40, 50,
		vertical ? CROSS : axis, vertical ? axis : CROSS});
	return status == XUI_OK ? xuiLayout(f->ctx) : status;
}

static int focused(fixture_t* f, int child)
{
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	return xuiGetFocusWidget(f->ctx) == f->bar &&
		xuiWidgetGetAccessibleNode(f->bar, child, &node) == XUI_OK &&
		(node.iState & XUI_ACCESSIBLE_STATE_FOCUSED) != 0;
}

static void open_overflow_menu(xui_widget bar, int first, int count, void* user)
{
	fixture_t* f = user;
	xui_menu_item_t items[XUI_TOOLBAR_ITEM_CAPACITY] = {0};
	const xui_rect_t world = xuiWidgetGetWorldRect(bar), more = xuiToolbarGetOverflowRect(bar);
	select_more(bar, first, count, user);
	if (count <= 0 || count > XUI_TOOLBAR_ITEM_CAPACITY) { CHECK(0); return; }
	for (int i = 0; i < count; ++i) {
		const xui_toolbar_item_t* item = xuiToolbarGetItem(bar, first + i);
		if (!item) { CHECK(0); return; }
		items[i].sText = item->sText;
		items[i].iValue = item->iValue;
		items[i].iType = item->iType == XUI_TOOLBAR_ITEM_SEPARATOR ? XUI_MENU_ITEM_SEPARATOR :
			item->iType == XUI_TOOLBAR_ITEM_TOGGLE ? XUI_MENU_ITEM_CHECK : XUI_MENU_ITEM_NORMAL;
		if (item->iState & XUI_TOOLBAR_ITEM_ENABLED) items[i].iState |= XUI_MENU_ITEM_ENABLED;
		if (item->iState & XUI_TOOLBAR_ITEM_CHECKED) items[i].iState |= XUI_MENU_ITEM_CHECKED;
	}
	int status = xuiMenuSetItems(f->overflow_menu, items, count);
	OK(status);
	if (status == XUI_OK)
		OK(xuiMenuOpenAt(f->overflow_menu, bar, world.fX + more.fX, world.fY + more.fY + more.fH));
}

static void commit_overflow_item(xui_widget menu, int index, int value, void* user)
{
	fixture_t* f = user;
	++f->overflow_commits;
	f->overflow_index = index;
	f->overflow_value = value;
	f->overflow_commit_on_more = focused(f, MORE);
	CHECK(!xuiMenuIsOpen(menu));
}

static void overflow_menu_acceptance(fixture_t* f)
{
	xui_surface target = NULL;
	OK(xuiMenuCreate(f->ctx, &f->overflow_menu, NULL));
	if (!f->overflow_menu) return;
	OK(xuiMenuSetSelect(f->overflow_menu, commit_overflow_item, f));
	OK(xuiToolbarSetOverflow(f->bar, 1, 24, open_overflow_menu, f));
	OK(xuiTestSurfaceCreate(&f->proxy, &target, WIDTH, HEIGHT, XUI_SURFACE_USAGE_TARGET));
	for (int vertical = 0; vertical <= 1; ++vertical) {
		const int opens = f->overflow, commits = f->overflow_commits, selections = f->selected;
		OK(xuiToolbarSetOrientation(f->bar, vertical ? XUI_ORIENTATION_VERTICAL : XUI_ORIENTATION_HORIZONTAL));
		OK(resize_bar(f, vertical, 88));
		CHECK(xuiToolbarGetOverflowFirst(f->bar) == 1 && xuiToolbarGetOverflowCount(f->bar) == 5);
		OK(xuiSetFocusWidget(f->ctx, f->bar));
		key(f, VK_END, 0x14f, 0);
		CHECK(focused(f, MORE));
		key(f, VK_RETURN, 0x1c, 0);
		CHECK(f->overflow == opens + 1 && f->first == 1 && f->count == 5);
		const xui_widget menu = f->overflow_menu, popup = xuiMenuGetPopupWidget(menu);
		CHECK(popup && xuiPopupIsOpen(popup) && xuiMenuIsOpen(menu) && xuiMenuGetOwner(menu) == f->bar);
		CHECK(xuiGetFocusWidget(f->ctx) == menu && xuiWidgetGetEffectiveVisible(menu));
		CHECK(xuiMenuGetItemCount(menu) == 5 && xuiMenuGetHoverIndex(menu) == 2);
		OK(xuiRenderPrepare(f->ctx));
		const xui_rect_t world = xuiWidgetGetWorldRect(menu), row = xuiMenuGetItemRect(menu, 2);
		const float x = world.fX + row.fX + row.fW / 2, y = world.fY + row.fY + row.fH / 2;
		CHECK(row.fW > 0 && row.fH > 0 && xuiHitTest(f->ctx, x, y, XUI_WIDGET_HIT_DEFAULT) == menu);
		if (target) {
			OK(xuiRender(f->ctx, target, NULL, 0));
			const xui_surface cache = xuiWidgetGetCacheSurface(menu, xuiWidgetGetStateId(menu));
			CHECK(cache && xuiTestSurfaceGetDrawCount(cache) > 0);
		}
		key(f, VK_DOWN, 0x150, 0);
		CHECK(xuiMenuGetHoverIndex(menu) == 3 && xuiGetFocusWidget(f->ctx) == menu);
		key(f, VK_UP, 0x148, 0);
		CHECK(xuiMenuGetHoverIndex(menu) == 2);
		key(f, VK_UP, 0x148, 0);
		CHECK(xuiMenuGetHoverIndex(menu) == 4 && f->overflow_commits == commits);
		key(f, VK_ESCAPE, 0x01, 0);
		CHECK(!xuiMenuIsOpen(menu) && !xuiWidgetGetEffectiveVisible(menu) && focused(f, MORE));
		CHECK(xuiHitTest(f->ctx, x, y, XUI_WIDGET_HIT_DEFAULT) != menu && f->overflow_commits == commits);

		const xui_rect_t more = xuiToolbarGetOverflowRect(f->bar);
		mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, more);
		mouse(f, WM_LBUTTONUP, 0, more);
		CHECK(f->overflow == opens + 2 && xuiMenuIsOpen(menu) && xuiGetFocusWidget(f->ctx) == menu);
		CHECK(xuiMenuGetHoverIndex(menu) == 2 && xuiGetPointerCapture(f->ctx) == NULL);
		key(f, VK_END, 0x14f, 0);
		CHECK(xuiMenuGetHoverIndex(menu) == 4);
		key(f, VK_RETURN, 0x1c, 0);
		CHECK(f->overflow_commits == commits + 1 && f->overflow_index == 4 && f->overflow_value == 105);
		CHECK(!xuiMenuIsOpen(menu) && f->overflow_commit_on_more && focused(f, MORE) && f->selected == selections);
		key(f, VK_TAB, 0xf, 0);
		CHECK(xuiGetFocusWidget(f->ctx) == f->after);
	}
	if (target) f->proxy.tProxy.surfaceDestroy(&f->proxy.tProxy, target);
	OK(xuiToolbarSetOverflow(f->bar, 1, 24, select_more, f));
	OK(xuiWidgetDestroyChecked(f->overflow_menu));
}

enum overflow_transition { HIDE_BAR, HIDE_PARENT, DETACH_BAR, WIDEN_BAR, FIT_BY_STYLE,
	DISABLE_MORE, CHANGE_RANGE, REPLACE_ITEMS, DESTROY_BAR };

static int style_axis_size(fixture_t* f, int vertical, float size);

static void overflow_menu_lifecycle(fixture_t* f, const xui_toolbar_item_t items[6])
{
	xui_widget parent = NULL;
	xui_toolbar_item_t replacement[6];
	memcpy(replacement, items, sizeof(replacement));
	replacement[5].iValue = 205;
	OK(xuiWidgetCreate(f->ctx, &parent));
	if (!parent) return;
	OK(xuiWidgetSetRect(parent, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	OK(xuiWidgetAddChild(f->root, parent));
	OK(xuiWidgetRemoveFromParent(f->bar));
	OK(xuiWidgetAddChild(parent, f->bar));
	OK(xuiMenuCreate(f->ctx, &f->overflow_menu, NULL));
	if (!f->overflow_menu) return;
	const xui_widget menu = f->overflow_menu, popup = xuiMenuGetPopupWidget(menu);
	OK(xuiMenuSetSelect(menu, commit_overflow_item, f));
	OK(xuiToolbarSetOrientation(f->bar, XUI_ORIENTATION_HORIZONTAL));
	for (enum overflow_transition action = HIDE_BAR; action <= DESTROY_BAR; ++action) {
		static const char* const names[] = {"hide", "ancestor hide", "detach", "widen", "style fit",
			"disable overflow", "changed range", "replace items", "destroy"};
		const int start_checks = checks, start_failures = failures;
		const int opens = f->overflow, commits = f->overflow_commits;
		OK(xuiToolbarSetOverflow(f->bar, 1, 24, open_overflow_menu, f));
		OK(resize_bar(f, 0, 88));
		OK(xuiSetFocusWidget(f->ctx, f->bar));
		key(f, VK_END, 0x14f, 0);
		CHECK(focused(f, MORE));
		key(f, VK_RETURN, 0x1c, 0);
		CHECK(f->overflow == opens + 1 && f->first == 1 && f->count == 5);
		CHECK(xuiMenuIsOpen(menu) && xuiGetFocusWidget(f->ctx) == menu);
		OK(xuiLayout(f->ctx));
		const xui_rect_t world = xuiWidgetGetWorldRect(menu), row = xuiMenuGetItemRect(menu, 2);
		const float x = world.fX + row.fX + row.fW / 2, y = world.fY + row.fY + row.fH / 2;
		CHECK(row.fW > 0 && row.fH > 0 && xuiHitTest(f->ctx, x, y, XUI_WIDGET_HIT_DEFAULT) == menu);

		switch (action) {
		case HIDE_BAR: OK(xuiWidgetSetVisible(f->bar, 0)); break;
		case HIDE_PARENT: OK(xuiWidgetSetVisible(parent, 0)); break;
		case DETACH_BAR: OK(xuiWidgetRemoveFromParent(f->bar)); break;
		case WIDEN_BAR: OK(resize_bar(f, 0, 230)); break;
		case FIT_BY_STYLE: OK(style_axis_size(f, 0, 8)); break;
		case DISABLE_MORE: OK(xuiToolbarSetOverflow(f->bar, 0, 24, open_overflow_menu, f)); break;
		case CHANGE_RANGE: OK(resize_bar(f, 0, AXIS)); break;
		case REPLACE_ITEMS: OK(xuiToolbarSetItems(f->bar, replacement, 6)); break;
		case DESTROY_BAR: OK(xuiWidgetDestroyChecked(f->bar)); f->bar = NULL; break;
		}
		OK(xuiLayout(f->ctx));
		if (action >= WIDEN_BAR && action <= REPLACE_ITEMS) {
			const int count = action == REPLACE_ITEMS ? 5 : action == CHANGE_RANGE ? 2 : 0;
			CHECK(xuiToolbarGetOverflowCount(f->bar) == count);
			CHECK(xuiGetFocusWidget(f->ctx) == f->bar && focused(f, MORE) == (action == CHANGE_RANGE));
		} else {
			CHECK(xuiMenuGetOwner(menu) == NULL && (!f->bar || xuiGetFocusWidget(f->ctx) != f->bar));
		}
		CHECK(!xuiMenuIsOpen(menu) && !xuiPopupIsOpen(popup) && !xuiWidgetGetEffectiveVisible(menu));
		CHECK(xuiGetFocusWidget(f->ctx) != menu && xuiGetPointerCapture(f->ctx) == NULL);
		CHECK(xuiHitTest(f->ctx, x, y, XUI_WIDGET_HIT_DEFAULT) != menu);
		key(f, VK_RETURN, 0x1c, 0);
		CHECK(f->overflow_commits == commits);
		if (action == CHANGE_RANGE)
			CHECK(f->overflow == opens + 2 && f->first == 4 && f->count == 2 && xuiMenuIsOpen(menu));
		if (action == REPLACE_ITEMS) {
			key(f, VK_END, 0x14f, 0);
			key(f, VK_RETURN, 0x1c, 0);
			const xui_menu_item_t* last = xuiMenuGetItem(menu, 4);
			CHECK(f->overflow == opens + 2 && xuiMenuIsOpen(menu) && last && last->iValue == 205);
			OK(xuiToolbarSetItems(f->bar, items, 6));
		}
		if (xuiMenuIsOpen(menu)) OK(xuiMenuClose(menu));
		if (action == HIDE_BAR) OK(xuiWidgetSetVisible(f->bar, 1));
		if (action == HIDE_PARENT) OK(xuiWidgetSetVisible(parent, 1));
		if (action == DETACH_BAR) OK(xuiWidgetAddChild(parent, f->bar));
		if (action == FIT_BY_STYLE) OK(xuiWidgetSetInlineStyle(f->bar, NULL, 0));
		printf("Toolbar overflow %s: %d checks, %d failures\n", names[action],
			checks - start_checks, failures - start_failures);
	}
	OK(xuiWidgetDestroyChecked(menu));
	OK(xuiWidgetDestroyChecked(parent));
}

static void invoke_more(fixture_t* f)
{
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	OK(xuiWidgetGetAccessibleNode(f->bar, MORE, &node));
	CHECK(node.iRole == XUI_ACCESSIBLE_ROLE_BUTTON);
	OK(xuiWidgetPerformAccessibleAction(f->bar, node.iId, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL));
}

enum { OPEN_COMMAND_POPUP = WM_APP + 37 };

typedef struct overflow_handoff_t {
	fixture_t* f;
	xui_widget popup, replacement;
	int deferred;
} overflow_handoff_t;

static void hand_off_overflow_command(xui_widget menu, int index, int value, void* user)
{
	overflow_handoff_t* handoff = user;
	fixture_t* f = handoff->f;
	commit_overflow_item(menu, index, value, f);
	if (handoff->deferred) {
		CHECK(PostMessageW(f->window, OPEN_COMMAND_POPUP, 0, 0));
	} else {
		const xui_rect_t world = xuiWidgetGetWorldRect(f->bar);
		OK(xuiMenuOpenAt(handoff->replacement, f->bar, world.fX, world.fY + world.fH));
	}
}

static void overflow_command_focus(fixture_t* f)
{
	overflow_handoff_t handoff = {.f = f};
	const xui_menu_item_t row = {.sText = "Follow-up command", .iState = XUI_MENU_ITEM_ENABLED};
	OK(xuiMenuCreate(f->ctx, &f->overflow_menu, NULL));
	OK(xuiMenuCreate(f->ctx, &handoff.replacement, NULL));
	OK(xuiPopupCreate(f->ctx, &handoff.popup, NULL));
	if (!f->overflow_menu || !handoff.replacement || !handoff.popup) goto cleanup;
	const xui_widget menu = f->overflow_menu;
	OK(xuiPopupSetOwner(handoff.popup, f->bar));
	OK(xuiMenuSetItems(handoff.replacement, &row, 1));
	OK(xuiMenuSetSelect(menu, hand_off_overflow_command, &handoff));
	OK(xuiToolbarSetOrientation(f->bar, XUI_ORIENTATION_HORIZONTAL));
	OK(xuiToolbarSetOverflow(f->bar, 1, 24, open_overflow_menu, f));
	for (int invoke = 0; invoke <= 1; ++invoke) {
		for (handoff.deferred = 0; handoff.deferred <= 1; ++handoff.deferred) {
			const int start_checks = checks, start_failures = failures;
			const int opens = f->overflow, commits = f->overflow_commits, selected = f->selected;
			const xui_widget followup = handoff.deferred ? handoff.popup : handoff.replacement;
			OK(resize_bar(f, 0, 88));
			OK(xuiSetFocusWidget(f->ctx, f->bar));
			key(f, VK_HOME, 0x147, 0);
			CHECK(focused(f, 1));
			if (invoke) {
				/* Invoke is a separate action; there is no preceding Focus on More. */
				invoke_more(f);
			} else {
				OK(resize_bar(f, 0, 48));
				CHECK(xuiToolbarGetOverflowFirst(f->bar) == 0 && focused(f, MORE));
				key(f, VK_RETURN, 0x1c, 0);
			}
			CHECK(f->overflow == opens + 1 && xuiMenuIsOpen(menu) && xuiGetFocusWidget(f->ctx) == menu);
			key(f, VK_END, 0x14f, 0);
			key(f, VK_RETURN, 0x1c, 0);
			CHECK(!xuiMenuIsOpen(menu) && f->overflow_commits == commits + 1 && f->overflow_value == 105);
			CHECK(f->overflow_commit_on_more);
			if (handoff.deferred) {
				MSG message;
				CHECK(!xuiPopupIsOpen(handoff.popup) && xuiGetFocusWidget(f->ctx) == f->bar);
				if (PeekMessageW(&message, f->window, OPEN_COMMAND_POPUP, OPEN_COMMAND_POPUP, PM_REMOVE)) {
					OK(xuiPopupSetOpen(handoff.popup, 1));
				} else {
					CHECK(0);
				}
			}
			CHECK(xuiGetFocusWidget(f->ctx) == followup);
			/* Reveal an ordinary command while More still exists. The follow-up
			 * belongs to the command, not to the retired overflow activation. */
			OK(resize_bar(f, 0, AXIS));
			CHECK(xuiToolbarGetOverflowFirst(f->bar) == 4 && xuiGetFocusWidget(f->ctx) == followup);
			key(f, VK_ESCAPE, 0x01, 0);
			CHECK(!xuiPopupIsOpen(handoff.popup) && !xuiMenuIsOpen(handoff.replacement));
			CHECK(focused(f, MORE));
			key(f, VK_RETURN, 0x1c, 0);
			CHECK(f->overflow == opens + 2 && f->selected == selected && xuiMenuIsOpen(menu));
			if (xuiMenuIsOpen(menu)) OK(xuiMenuClose(menu));
			printf("Toolbar %s with %s: %d checks, %d failures (direct commands: %d)\n",
				invoke ? "More Invoke" : "More keyboard fallback",
				handoff.deferred ? "deferred popup" : "replacement menu",
				checks - start_checks, failures - start_failures, f->selected - selected);
		}
	}
cleanup:
	OK(xuiToolbarSetOverflow(f->bar, 1, 24, select_more, f));
	if (handoff.popup) OK(xuiWidgetDestroyChecked(handoff.popup));
	if (handoff.replacement) OK(xuiWidgetDestroyChecked(handoff.replacement));
	if (f->overflow_menu) OK(xuiWidgetDestroyChecked(f->overflow_menu));
	f->overflow_menu = NULL;
}

static int customize_overflow_command(xui_widget bar, int index, int value, float x, float y, void* user)
{
	int dispatch = context_item(bar, index, value, x, y, user);
	int status = xuiToolbarSetItemEnabled(bar, 5, 0);
	return status == XUI_OK ? dispatch : status;
}

static void overflow_command_customization(fixture_t* f)
{
	OK(xuiMenuCreate(f->ctx, &f->overflow_menu, NULL));
	if (!f->overflow_menu) return;
	const xui_widget menu = f->overflow_menu, popup = xuiMenuGetPopupWidget(menu);
	OK(xuiMenuSetSelect(menu, commit_overflow_item, f));
	OK(xuiToolbarSetOverflow(f->bar, 1, 24, open_overflow_menu, f));
	OK(xuiToolbarSetContextMenu(f->bar, customize_overflow_command, f));
	OK(xuiToolbarSetOrientation(f->bar, XUI_ORIENTATION_HORIZONTAL));
	OK(resize_bar(f, 0, 88));
	OK(xuiSetFocusWidget(f->ctx, f->bar));
	key(f, VK_END, 0x14f, 0);
	int opens = f->overflow, commits = f->overflow_commits;
	key(f, VK_RETURN, 0x1c, 0);
	CHECK(f->overflow == opens + 1 && f->first == 1 && f->count == 5);
	CHECK(xuiMenuIsOpen(menu) && xuiPopupIsOpen(popup));
	OK(resize_bar(f, 0, 92));
	OK(xuiToolbarSetItemEnabled(f->bar, 5, 1)); /* No state change. */
	OK(xuiToolbarSetItemEnabled(f->bar, 0, 0)); /* Outside the popup's range. */
	CHECK(xuiMenuIsOpen(menu) && xuiGetFocusWidget(f->ctx) == menu);
	OK(xuiToolbarSetItemEnabled(f->bar, 0, 1));
	key(f, VK_END, 0x14f, 0);
	CHECK(xuiMenuGetHoverIndex(menu) == 4);

	const xui_rect_t world = xuiWidgetGetWorldRect(f->bar), first = xuiToolbarGetItemRect(f->bar, 0);
	const xui_event_t context = {.iSize = sizeof(context), .iType = XUI_EVENT_CONTEXT_MENU,
		.pTarget = f->bar, .fX = world.fX + first.fX + first.fW / 2,
		.fY = world.fY + first.fY + first.fH / 2};
	const int menus = f->menus, bubbled = f->bubbled_menus;
	/* Dispatch the hook directly so outside-click dismissal cannot mask a stale menu. */
	OK(xuiDispatchEvent(f->ctx, &context));
	CHECK(f->menus == menus + 1 && f->menu_index == 0 && f->menu_value == 100 && f->bubbled_menus == bubbled);
	CHECK(!xuiToolbarIsItemEnabled(f->bar, 5) && xuiToolbarGetOverflowFirst(f->bar) == 1 &&
		xuiToolbarGetOverflowCount(f->bar) == 5);
	CHECK(!xuiMenuIsOpen(menu) && !xuiPopupIsOpen(popup) && focused(f, MORE));
	key(f, VK_RETURN, 0x1c, 0);
	CHECK(f->overflow_commits == commits);
	CHECK(f->overflow == opens + 2 && xuiMenuIsOpen(menu));
	if (!xuiMenuIsOpen(menu)) invoke_more(f);
	const xui_menu_item_t* last = xuiMenuGetItem(menu, 4);
	CHECK(last && last->iValue == 105 && !(last->iState & XUI_MENU_ITEM_ENABLED));
	key(f, VK_END, 0x14f, 0);
	CHECK(xuiMenuGetHoverIndex(menu) == 3);

	OK(xuiToolbarSetItemEnabled(f->bar, 5, 1));
	CHECK(!xuiMenuIsOpen(menu) && focused(f, MORE));
	if (xuiMenuIsOpen(menu)) OK(xuiMenuClose(menu));
	commits = f->overflow_commits;
	key(f, VK_RETURN, 0x1c, 0);
	key(f, VK_END, 0x14f, 0);
	key(f, VK_RETURN, 0x1c, 0);
	CHECK(f->overflow_commits == commits + 1 && f->overflow_index == 4 && f->overflow_value == 105);
	CHECK(!xuiMenuIsOpen(menu) && f->overflow_commit_on_more && focused(f, MORE));

	/* A closed shell reopened independently is no longer the tracked More menu. */
	invoke_more(f);
	OK(xuiMenuClose(menu));
	OK(xuiMenuOpenAt(menu, f->bar, 12, 28));
	OK(xuiToolbarSetItemEnabled(f->bar, 5, 0));
	CHECK(xuiMenuIsOpen(menu) && xuiGetFocusWidget(f->ctx) == menu);
	OK(xuiMenuClose(menu));
	OK(xuiToolbarSetItemEnabled(f->bar, 5, 1));
	OK(xuiToolbarSetContextMenu(f->bar, context_item, f));
	OK(xuiToolbarSetOverflow(f->bar, 1, 24, select_more, f));
	OK(xuiWidgetDestroyChecked(menu));
	f->overflow_menu = NULL;
}

static void open_unfocused_popup(xui_widget bar, int first, int count, void* user)
{
	xui_widget popup = user;
	OK(xuiPopupSetOwner(popup, bar));
	OK(xuiPopupSetOpen(popup, 1));
}

static void retire_closed_popup(xui_widget popup, int open, void* user)
{
	if (!open) {
		*(int*)user += 1;
		OK(xuiWidgetDestroyChecked(popup));
	}
}

static void overflow_popup_identity(fixture_t* f)
{
	xui_widget context_menu = NULL;
	const xui_menu_item_t context_item = {.sText = "Context command", .iState = XUI_MENU_ITEM_ENABLED};
	OK(xuiMenuCreate(f->ctx, &context_menu, NULL));
	OK(xuiMenuCreate(f->ctx, &f->overflow_menu, NULL));
	if (!context_menu || !f->overflow_menu) return;
	const xui_widget menu = f->overflow_menu;
	OK(xuiMenuSetItems(context_menu, &context_item, 1));
	OK(xuiToolbarSetOverflow(f->bar, 1, 24, select_more, f));
	OK(resize_bar(f, 0, 88));
	OK(xuiMenuOpenAt(context_menu, f->bar, 12, 28));
	invoke_more(f);
	OK(resize_bar(f, 0, 230));
	CHECK(xuiMenuIsOpen(context_menu) && xuiGetFocusWidget(f->ctx) == context_menu);

	OK(xuiToolbarSetOverflow(f->bar, 1, 24, open_overflow_menu, f));
	OK(resize_bar(f, 0, 88));
	invoke_more(f);
	CHECK(xuiMenuIsOpen(menu) && xuiMenuIsOpen(context_menu));
	OK(resize_bar(f, 0, 92));
	CHECK(xuiToolbarGetOverflowFirst(f->bar) == 1 && xuiMenuIsOpen(menu));
	OK(resize_bar(f, 0, 230));
	CHECK(!xuiMenuIsOpen(menu) && xuiMenuIsOpen(context_menu));
	OK(xuiMenuClose(context_menu));

	OK(resize_bar(f, 0, 88));
	invoke_more(f);
	CHECK(xuiMenuIsOpen(menu));
	OK(xuiMenuClose(menu));
	OK(xuiMenuOpenAt(menu, f->bar, 12, 28));
	OK(resize_bar(f, 0, 230));
	CHECK(xuiMenuIsOpen(menu) && xuiGetFocusWidget(f->ctx) == menu);
	OK(xuiMenuClose(menu));

	OK(resize_bar(f, 0, 88));
	invoke_more(f);
	CHECK(xuiMenuIsOpen(menu));
	OK(xuiWidgetDestroyChecked(menu));
	f->overflow_menu = NULL;
	OK(resize_bar(f, 0, 230));
	CHECK(xuiToolbarGetOverflowCount(f->bar) == 0);
	OK(xuiWidgetDestroyChecked(context_menu));

	xui_widget raw = NULL;
	int retired = 0;
	OK(xuiPopupCreate(f->ctx, &raw, NULL));
	if (!raw) return;
	OK(xuiPopupSetFocusPolicy(raw, XUI_POPUP_FOCUS_NONE, NULL));
	OK(xuiPopupSetChange(raw, retire_closed_popup, &retired));
	OK(xuiToolbarSetOverflow(f->bar, 1, 24, open_unfocused_popup, raw));
	OK(resize_bar(f, 0, 88));
	OK(xuiSetFocusWidget(f->ctx, f->bar));
	invoke_more(f);
	CHECK(xuiPopupIsOpen(raw) && xuiGetFocusWidget(f->ctx) == f->bar);
	OK(resize_bar(f, 0, 230));
	CHECK(retired == 1 && xuiGetFocusWidget(f->ctx) == f->bar);
	if (!retired) OK(xuiPopupSetOpen(raw, 0));
	OK(xuiToolbarSetOverflow(f->bar, 1, 24, select_more, f));
}

static void keyboard(fixture_t* f, int vertical)
{
	const UINT next = vertical ? VK_DOWN : VK_RIGHT, prev = vertical ? VK_UP : VK_LEFT;
	const UINT next_scan = vertical ? 0x150 : 0x14d, prev_scan = vertical ? 0x148 : 0x14b;
	int calls, menus = f->overflow, hotkeys = f->hotkeys, checked;

	OK(xuiSetFocusWidget(f->ctx, f->before));
	key(f, VK_TAB, 0xf, 0);
	CHECK(xuiGetFocusWidget(f->ctx) == f->bar);
	key(f, VK_HOME, 0x147, 0);
	CHECK(focused(f, 1));
	key(f, next, next_scan, VK_CONTROL);
	CHECK(f->hotkeys == hotkeys + 1 && focused(f, 1));
	key(f, VK_HOME, 0x147, 0);
	calls = f->selected;
	key(f, next, next_scan, 0);
	CHECK(focused(f, TOGGLE + 1) && f->selected == calls);
	hotkeys = f->hotkeys;
	checked = xuiToolbarGetItemChecked(f->bar, TOGGLE);
	key(f, VK_SPACE, 0x39, VK_CONTROL);
	CHECK(f->hotkeys == hotkeys + 1 && f->selected == calls &&
		xuiToolbarGetItemChecked(f->bar, TOGGLE) == checked);
	mouse(f, WM_MOUSEMOVE, 0, xuiToolbarGetItemRect(f->bar, 0));
	CHECK(xuiToolbarGetHoverIndex(f->bar) == 0 && focused(f, TOGGLE + 1));
	calls = f->selected;
	checked = xuiToolbarGetItemChecked(f->bar, TOGGLE);
	key(f, VK_SPACE, 0x39, 0);
	CHECK(f->selected == calls + 1 && f->last == TOGGLE &&
		xuiToolbarGetItemChecked(f->bar, TOGGLE) != checked);
	key(f, next, next_scan, 0);
	CHECK(focused(f, MORE));
	key(f, next, next_scan, 0);
	CHECK(focused(f, 1));
	key(f, prev, prev_scan, 0);
	CHECK(focused(f, MORE));
	key(f, prev, prev_scan, 0);
	CHECK(focused(f, TOGGLE + 1));
	key(f, VK_END, 0x14f, 0);
	hotkeys = f->hotkeys;
	key(f, VK_RETURN, 0x1c, VK_CONTROL);
	CHECK(f->hotkeys == hotkeys + 1 && focused(f, MORE) && f->overflow == menus);
	menus = f->overflow;
	key(f, VK_RETURN, 0x1c, 0);
	CHECK(focused(f, MORE) && f->overflow == menus + 1 && f->first == 4 && f->count == 2);
	key(f, VK_TAB, 0xf, 0);
	CHECK(xuiGetFocusWidget(f->ctx) == f->after);
	key(f, VK_TAB, 0xf, VK_SHIFT);
	CHECK(focused(f, MORE));
}

static void context_menus(fixture_t* f)
{
	xui_widget child = NULL;
	const xui_rect_t world = xuiWidgetGetWorldRect(f->bar);
	const xui_rect_t first = xuiToolbarGetItemRect(f->bar, 0);
	const xui_rect_t toggle = xuiToolbarGetItemRect(f->bar, TOGGLE);
	const xui_rect_t more = xuiToolbarGetOverflowRect(f->bar);
	const int menus = f->menus, bubbled = f->bubbled_menus;
	const int selected = f->selected, overflow = f->overflow;

	OK(xuiSetFocusWidget(f->ctx, f->bar));
	OK(xuiToolbarSetHoverIndex(f->bar, TOGGLE));
	mouse(f, WM_MOUSEMOVE, 0, first);
	key(f, VK_APPS, 0x15d, 0);
	CHECK(f->menus == menus + 1 && f->menu_index == TOGGLE && f->menu_value == 103 &&
		f->menu_x == world.fX + toggle.fX && f->menu_y == world.fY + toggle.fY + toggle.fH &&
		xuiToolbarGetHoverIndex(f->bar) == 0 && focused(f, TOGGLE + 1));
	key(f, VK_END, 0x14f, 0);
	key(f, VK_APPS, 0x15d, 0);
	CHECK(f->menus == menus + 2 && f->menu_index == -1 && f->menu_value == 0 &&
		f->menu_x == world.fX + more.fX && f->menu_y == world.fY + more.fY + more.fH && focused(f, MORE));
	mouse(f, WM_RBUTTONDOWN, MK_RBUTTON, first);
	mouse(f, WM_RBUTTONUP, 0, first);
	CHECK(f->menus == menus + 3 && f->menu_index == 0 && f->menu_value == 100 &&
		f->menu_x >= world.fX + first.fX && f->menu_x < world.fX + first.fX + first.fW &&
		f->menu_y >= world.fY + first.fY && f->menu_y < world.fY + first.fY + first.fH);
	CHECK(f->bubbled_menus == bubbled);

	OK(xuiWidgetCreate(f->ctx, &child));
	if (!child) return;
	OK(xuiWidgetSetRect(child, first));
	OK(xuiWidgetSetFocusable(child, 1));
	OK(xuiWidgetAddChild(f->bar, child));
	OK(xuiLayout(f->ctx));
	CHECK(xuiHitTest(f->ctx, world.fX + first.fX + first.fW / 2,
		world.fY + first.fY + first.fH / 2, XUI_WIDGET_HIT_DEFAULT) == child);
	OK(xuiSetFocusWidget(f->ctx, child));
	key(f, VK_APPS, 0x15d, 0);
	CHECK(f->menus == menus + 3 && f->bubbled_menus == bubbled + 1 && f->menu_target == child);
	mouse(f, WM_RBUTTONDOWN, MK_RBUTTON, first);
	mouse(f, WM_RBUTTONUP, 0, first);
	CHECK(f->menus == menus + 3 && f->bubbled_menus == bubbled + 2 && f->menu_target == child);
	CHECK(f->selected == selected && f->overflow == overflow && xuiGetPointerCapture(f->ctx) == NULL);
	OK(xuiWidgetDestroyChecked(child));
}

static int pressed(fixture_t* f, int more)
{
	return more ? (xuiToolbarGetState(f->bar) & XUI_TOOLBAR_STATE_OVERFLOW_ACTIVE) != 0 :
		xuiToolbarGetActiveIndex(f->bar) == TOGGLE;
}

static int style_axis_size(fixture_t* f, int vertical, float size)
{
	const xui_style_property_t prop = {.iSize = sizeof(prop),
		.sName = vertical ? "toolbar.item.height" : "toolbar.item.width",
		.tValue = {.iSize = sizeof(prop.tValue), .iType = XUI_STYLE_VALUE_FLOAT, .fFloat = size}};
	return xuiWidgetSetInlineStyle(f->bar, &prop, 1);
}

static int same_bounds(xui_rect_t a, xui_rect_t b)
{
	return a.fX == b.fX && a.fY == b.fY && a.fW == b.fW && a.fH == b.fH;
}

static void capture(fixture_t* f, int vertical, int more)
{
	xui_rect_t hit = more ? xuiToolbarGetOverflowRect(f->bar) : xuiToolbarGetItemRect(f->bar, TOGGLE);
	int* calls = more ? &f->overflow : &f->selected;
	int initial = *calls;
	CHECK(hit.fW > 0 && hit.fH > 0);
	mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, hit);
	CHECK(GetCapture() == f->window && xuiGetPointerCapture(f->ctx) == f->bar);
	mouse(f, WM_RBUTTONDOWN, MK_LBUTTON | MK_RBUTTON, hit);
	mouse(f, WM_RBUTTONUP, MK_LBUTTON, hit);
	mouse(f, WM_MBUTTONDOWN, MK_LBUTTON | MK_MBUTTON, hit);
	mouse(f, WM_MBUTTONUP, MK_LBUTTON, hit);
	CHECK(GetCapture() == f->window && xuiGetPointerCapture(f->ctx) == f->bar && *calls == initial);
	OK(resize_bar(f, vertical, AXIS - 2));
	CHECK(xuiGetPointerCapture(f->ctx) == f->bar && pressed(f, more));
	OK(resize_bar(f, vertical, AXIS));
	mouse(f, WM_LBUTTONUP, 0, hit);
	CHECK(GetCapture() == NULL && xuiGetPointerCapture(f->ctx) == NULL && *calls == initial + 1);

	initial = *calls;
	mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, hit);
	SendMessageW(f->window, WM_CANCELMODE, 0, 0);
	OK(pump(f));
	CHECK(GetCapture() == NULL && xuiGetPointerCapture(f->ctx) == NULL);
	mouse(f, WM_LBUTTONUP, 0, hit);
	CHECK(*calls == initial);

	mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, hit);
	CHECK(xuiGetPointerCapture(f->ctx) == f->bar);
	OK(resize_bar(f, vertical, more ? 230 : 68));
	/* Check logical capture before any toolbar geometry query or next input. */
	CHECK(xuiGetPointerCapture(f->ctx) == NULL && !pressed(f, more));
	OK(resize_bar(f, vertical, AXIS));
	mouse(f, WM_LBUTTONUP, 0, hit);
	CHECK(*calls == initial && GetCapture() == NULL && xuiGetPointerCapture(f->ctx) == NULL);

	initial = *calls;
	mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, hit);
	xui_rect_t bounds = xuiWidgetGetWorldRect(f->bar);
	OK(style_axis_size(f, vertical, more ? 18 : 52));
	OK(xuiLayout(f->ctx));
	CHECK(same_bounds(bounds, xuiWidgetGetWorldRect(f->bar)) && xuiGetPointerCapture(f->ctx) == f->bar);
	OK(xuiRenderPrepare(f->ctx));
	CHECK(xuiGetPointerCapture(f->ctx) == NULL && !pressed(f, more));
	OK(xuiWidgetSetInlineStyle(f->bar, NULL, 0));
	OK(xuiRenderPrepare(f->ctx));
	mouse(f, WM_LBUTTONUP, 0, hit);
	CHECK(*calls == initial && GetCapture() == NULL && xuiGetPointerCapture(f->ctx) == NULL);

	initial = *calls;
	mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, hit);
	mouse(f, WM_LBUTTONUP, 0, hit);
	CHECK(*calls == initial + 1);
}

static void overflow_capture_range(fixture_t* f, int vertical)
{
	enum { RELEASE, PREPARE, RESIZE, RESIZE_BY = 20 };
	const int start_checks = checks, start_failures = failures;
	const xui_rect_t more = xuiToolbarGetOverflowRect(f->bar);
	const int first = xuiToolbarGetOverflowFirst(f->bar);
	const int count = xuiToolbarGetOverflowCount(f->bar);
	const int selected = f->selected;
	const int first_open = f->overflow;
	const int first_commit = xuiToolbarGetOverflowSelectCount(f->bar);
	int stale_opens = 0;
	CHECK(more.fW > 0 && more.fH > 0 && first == 4 && count == 2);

	/* A layout that keeps the same hidden commands must not cancel the press. */
	mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, more);
	OK(style_axis_size(f, vertical, 34));
	OK(xuiRenderPrepare(f->ctx));
	CHECK(same_bounds(more, xuiToolbarGetOverflowRect(f->bar)) &&
		xuiToolbarGetOverflowFirst(f->bar) == first && xuiToolbarGetOverflowCount(f->bar) == count);
	CHECK(GetCapture() == f->window && xuiGetPointerCapture(f->ctx) == f->bar && pressed(f, 1));
	mouse(f, WM_LBUTTONUP, 0, more);
	CHECK(f->overflow == first_open + 1 && f->first == first && f->count == count);
	CHECK(xuiToolbarGetOverflowSelectCount(f->bar) == first_commit + 1);
	OK(xuiWidgetSetInlineStyle(f->bar, NULL, 0));
	OK(xuiRenderPrepare(f->ctx));

	for (int mode = RELEASE; mode <= RESIZE; ++mode) {
		const int opens = f->overflow;
		const int commits = xuiToolbarGetOverflowSelectCount(f->bar);
		xui_rect_t hit = more;
		/* The first four pixels of the old button overlap the shrunken button. */
		if (mode == RESIZE) {
			if (vertical) hit.fH -= RESIZE_BY;
			else hit.fW -= RESIZE_BY;
		}
		mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, hit);
		CHECK(GetCapture() == f->window && xuiGetPointerCapture(f->ctx) == f->bar && pressed(f, 1));
		if (mode == RESIZE) OK(resize_bar(f, vertical, AXIS - RESIZE_BY));
		else OK(style_axis_size(f, vertical, 40));
		if (mode != RELEASE) {
			if (mode == PREPARE) OK(xuiRenderPrepare(f->ctx));
			CHECK(xuiGetPointerCapture(f->ctx) == NULL && !pressed(f, 1));
		}
		mouse(f, WM_LBUTTONUP, 0, hit);
		stale_opens += f->overflow - opens;
		CHECK(f->overflow == opens && xuiToolbarGetOverflowSelectCount(f->bar) == commits);
		CHECK(GetCapture() == NULL && xuiGetPointerCapture(f->ctx) == NULL && !pressed(f, 1));
		xui_rect_t moved = more;
		if (mode == RESIZE) {
			if (vertical) moved.fY -= RESIZE_BY;
			else moved.fX -= RESIZE_BY;
		}
		CHECK(same_bounds(moved, xuiToolbarGetOverflowRect(f->bar)));
		CHECK(xuiToolbarGetOverflowFirst(f->bar) == first - 1 && xuiToolbarGetOverflowCount(f->bar) == count + 1);
		const int fresh_opens = f->overflow;
		mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, hit);
		mouse(f, WM_LBUTTONUP, 0, hit);
		CHECK(f->overflow == fresh_opens + 1 && f->first == first - 1 && f->count == count + 1);
		if (mode == RESIZE) OK(resize_bar(f, vertical, AXIS));
		else OK(xuiWidgetSetInlineStyle(f->bar, NULL, 0));
		OK(xuiRenderPrepare(f->ctx));
	}
	CHECK(f->selected == selected);
	printf("Toolbar %s More capture range: %d checks, %d failures (%d stale opens)\n",
		vertical ? "vertical" : "horizontal", checks - start_checks, failures - start_failures, stale_opens);
}

static void overflow_resize_child(fixture_t* f, int vertical)
{
	xui_widget button = NULL;
	const int start_checks = checks, start_failures = failures;
	const int opens = f->overflow, selected = f->selected;
	const xui_rect_t more = xuiToolbarGetOverflowRect(f->bar);
	OK(xuiButtonCreate(f->ctx, &button, NULL));
	if (!button) return;
	OK(xuiWidgetSetRect(button, (xui_rect_t){5, 5, 16, 16}));
	OK(xuiWidgetAddChild(f->bar, button));
	OK(xuiLayout(f->ctx));
	mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, more);
	CHECK(GetCapture() == f->window && xuiGetPointerCapture(f->ctx) == f->bar && pressed(f, 1));
	OK(resize_bar(f, vertical, 230));
	CHECK(xuiGetPointerCapture(f->ctx) == NULL && !pressed(f, 1));
	OK(xuiWidgetSetRect(button, more));
	OK(xuiLayout(f->ctx));
	const xui_rect_t world = xuiWidgetGetWorldRect(f->bar);
	CHECK(xuiHitTest(f->ctx, world.fX + more.fX + more.fW / 2,
		world.fY + more.fY + more.fH / 2, XUI_WIDGET_HIT_DEFAULT) == button);
	mouse(f, WM_LBUTTONUP, 0, more);
	CHECK(GetCapture() == NULL && xuiGetPointerCapture(f->ctx) == NULL && xuiButtonGetClickCount(button) == 0);
	CHECK(f->overflow == opens && f->selected == selected);
	mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, more);
	CHECK(xuiGetFocusWidget(f->ctx) == button && xuiGetPointerCapture(f->ctx) == button);
	mouse(f, WM_LBUTTONUP, 0, more);
	CHECK(xuiButtonGetClickCount(button) == 1 && GetCapture() == NULL && xuiGetPointerCapture(f->ctx) == NULL);
	CHECK(f->overflow == opens && f->selected == selected);
	OK(xuiWidgetDestroyChecked(button));
	OK(resize_bar(f, vertical, AXIS));
	printf("Toolbar %s resize into child: %d checks, %d failures\n", vertical ? "vertical" : "horizontal",
		checks - start_checks, failures - start_failures);
}

static uint32_t reflow_color(void)
{
	return XUI_COLOR_RGBA(12, 58, 94, 255);
}

static int drag_begin(xui_widget widget, const xui_event_t* event, void* user)
{
	fixture_t* f = user;
	return xuiDragBegin(f->ctx, widget, f->drag_data, XUI_DRAG_EFFECT_COPY, XUI_DRAG_EFFECT_COPY);
}

static int drag_leave(xui_widget widget, const xui_event_t* event, void* user)
{
	fixture_t* f = user;
	const xui_style_property_t prop = {.iSize = sizeof(prop), .sName = "toolbar.background.color",
		.tValue = {.iSize = sizeof(prop.tValue), .iType = XUI_STYLE_VALUE_COLOR, .iColor = reflow_color()}};
	++f->drag_leaves;
	CHECK(f->draw_depth == 0);
	return xuiWidgetSetInlineStyle(f->bar, &prop, 1);
}

static void drag_to_after(fixture_t* f, xui_rect_t hit)
{
	const xui_rect_t bounds = xuiWidgetGetWorldRect(f->bar);
	const xui_rect_t drop = xuiWidgetGetWorldRect(f->after);
	mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, hit);
	mouse(f, WM_MOUSEMOVE, MK_LBUTTON,
		(xui_rect_t){drop.fX - bounds.fX, drop.fY - bounds.fY, drop.fW, drop.fH});
	CHECK(xuiGetPointerCapture(f->ctx) == f->bar && xuiDragIsActive(f->ctx));
}

static void style_reflow_during_drag(fixture_t* f)
{
	OK(xuiToolbarSetOrientation(f->bar, XUI_ORIENTATION_HORIZONTAL));
	OK(resize_bar(f, 0, AXIS));
	OK(xuiWidgetSetDragEnabled(f->bar, 1));
	OK(xuiWidgetSetDropEnabled(f->after, 1));
	OK(xuiWidgetSetEventHandler(f->bar, XUI_EVENT_DRAG_BEGIN, drag_begin, f));
	OK(xuiWidgetSetEventHandler(f->after, XUI_EVENT_DRAG_LEAVE, drag_leave, f));
	OK(xuiDataObjectCreate(&f->drag_data));
	if (!f->drag_data) return;
	const xui_rect_t bounds = xuiWidgetGetWorldRect(f->bar);
	const xui_rect_t hit = xuiToolbarGetItemRect(f->bar, TOGGLE);
	const int calls = f->selected;
	drag_to_after(f, hit);
	OK(style_axis_size(f, 0, 52));
	OK(xuiRenderPrepare(f->ctx));
	CHECK(f->drag_leaves == 1 && !xuiDragIsActive(f->ctx) && f->draw_depth == 0);
	CHECK(xuiGetPointerCapture(f->ctx) == NULL && !pressed(f, 0));
	CHECK(same_bounds(bounds, xuiWidgetGetWorldRect(f->bar)) &&
		same_bounds(hit, xuiToolbarGetItemRect(f->bar, TOGGLE)));
	xui_surface cache = xuiWidgetGetCacheSurface(f->bar, xuiWidgetGetStateId(f->bar));
	CHECK(cache && xuiTestSurfaceGetRectFillColorCount(cache, reflow_color()) == 1);
	mouse(f, WM_LBUTTONUP, 0, hit);
	CHECK(f->selected == calls && xuiGetPointerCapture(f->ctx) == NULL);
	OK(xuiWidgetSetInlineStyle(f->bar, NULL, 0));
	OK(xuiWidgetSetDragEnabled(f->bar, 0));
	OK(xuiWidgetSetDropEnabled(f->after, 0));
}

typedef struct item_reentry_t {
	xui_widget bar;
	const xui_toolbar_item_t* items;
	int count, leaves, result;
} item_reentry_t;

static int replace_items_on_drag_leave(xui_widget widget, const xui_event_t* event, void* user)
{
	item_reentry_t* reentry = user;
	++reentry->leaves;
	reentry->result = xuiToolbarSetItems(reentry->bar, reentry->items, reentry->count);
	return reentry->result;
}

static void disable_pressed_item_reentry(fixture_t* f)
{
	const xui_toolbar_item_t original = {.sText = "Original", .iValue = 201,
		.iState = XUI_TOOLBAR_ITEM_ENABLED};
	const xui_toolbar_item_t replacement = {.sText = "Replacement", .iValue = 202,
		.iState = XUI_TOOLBAR_ITEM_ENABLED};
	if (!f->drag_data) OK(xuiDataObjectCreate(&f->drag_data));
	if (!f->drag_data) return;
	OK(xuiToolbarSetOrientation(f->bar, XUI_ORIENTATION_HORIZONTAL));
	OK(resize_bar(f, 0, AXIS));
	OK(xuiWidgetSetDragEnabled(f->bar, 1));
	OK(xuiWidgetSetDropEnabled(f->after, 1));
	OK(xuiWidgetSetEventHandler(f->bar, XUI_EVENT_DRAG_BEGIN, drag_begin, f));
	for (int mode = 0; mode < 3; ++mode) {
		item_reentry_t reentry = {f->bar, mode == 0 ? &replacement : mode == 1 ? NULL : &original,
			mode == 1 ? 0 : 1, 0, XUI_ERROR_INVALID_STATE};
		OK(xuiToolbarSetItems(f->bar, &original, 1));
		OK(xuiWidgetSetEventHandler(f->after, XUI_EVENT_DRAG_LEAVE, replace_items_on_drag_leave, &reentry));
		OK(xuiLayout(f->ctx));
		const xui_rect_t hit = xuiToolbarGetItemRect(f->bar, 0);
		const int calls = f->selected, changes = xuiToolbarGetChangeCount(f->bar);
		drag_to_after(f, hit);
		CHECK(xuiToolbarGetActiveIndex(f->bar) == 0);
		OK(xuiToolbarSetItemEnabled(f->bar, 0, 0));
		CHECK(reentry.leaves == 1 && reentry.result == XUI_OK);
		CHECK(xuiGetPointerCapture(f->ctx) == NULL && !xuiDragIsActive(f->ctx) &&
			xuiToolbarGetActiveIndex(f->bar) == -1);
		CHECK(xuiToolbarGetItemCount(f->bar) == reentry.count);
		CHECK(xuiToolbarGetChangeCount(f->bar) == changes + 1);
		CHECK(xuiToolbarIsItemEnabled(f->bar, 0) == (mode == 0));
		mouse(f, WM_LBUTTONUP, 0, hit);
		CHECK(f->selected == calls && GetCapture() == NULL);
		if (mode == 0) {
			mouse(f, WM_LBUTTONDOWN, MK_LBUTTON, hit);
			mouse(f, WM_LBUTTONUP, 0, hit);
			CHECK(f->selected == calls + 1 && f->last == 0 && f->last_value == replacement.iValue);
		}
		OK(xuiWidgetSetEventHandler(f->after, XUI_EVENT_DRAG_LEAVE, NULL, NULL));
	}
	OK(xuiWidgetSetDragEnabled(f->bar, 0));
	OK(xuiWidgetSetDropEnabled(f->after, 0));
}

static void benchmark(fixture_t* f)
{
	enum { EVENTS = 4000, TRIALS = 5 };
	xui_toolbar_item_t items[XUI_TOOLBAR_ITEM_CAPACITY] = {0};
	xui_layout_stats_t stats = {.iSize = sizeof(stats)};
	LARGE_INTEGER hz, start, end;
	if (!QueryPerformanceFrequency(&hz)) { CHECK(0); return; }
	for (int i = 0; i < XUI_TOOLBAR_ITEM_CAPACITY; ++i) items[i].iState = XUI_TOOLBAR_ITEM_ENABLED;
	OK(xuiToolbarSetItems(f->bar, items, XUI_TOOLBAR_ITEM_CAPACITY));
	OK(xuiToolbarSetOrientation(f->bar, XUI_ORIENTATION_HORIZONTAL));
	OK(resize_bar(f, 0, AXIS));
	OK(xuiSetFocusWidget(f->ctx, f->bar));
	OK(pump(f));
	for (int t = 0; t < TRIALS; ++t) {
		int status = XUI_OK, passes = 0;
		QueryPerformanceCounter(&start);
		for (int i = 0; i < EVENTS && status == XUI_OK; ++i) {
			status = xuiInputKeyDown(f->ctx, (i & 1) ? XUI_KEY_LEFT : XUI_KEY_RIGHT, 0);
			if (status == XUI_OK) status = xuiDispatchPendingEvents(f->ctx);
			if (status == XUI_OK) status = xuiLayout(f->ctx);
			if (status == XUI_OK) status = xuiGetLayoutStats(f->ctx, &stats);
			passes += stats.iPassCount;
		}
		QueryPerformanceCounter(&end);
		CHECK(status == XUI_OK && passes == 0);
		printf("roving: %.3f ms, %d arrange passes (%d events, %d items)\n",
			(end.QuadPart - start.QuadPart) * 1000.0 / hz.QuadPart, passes, EVENTS, XUI_TOOLBAR_ITEM_CAPACITY);
	}
}

static int add_tab_stop(fixture_t* f, xui_widget* child, int y)
{
	return xuiWidgetCreate(f->ctx, child) == XUI_OK &&
		xuiWidgetSetRect(*child, (xui_rect_t){40, y, 100, 20}) == XUI_OK &&
		xuiWidgetSetFocusable(*child, 1) == XUI_OK && xuiWidgetSetTabStop(*child, 1) == XUI_OK &&
		xuiWidgetAddChild(f->root, *child) == XUI_OK;
}

static int frame(void* user)
{
	const xui_toolbar_item_t items[] = {
		{.sText = "One", .iState = XUI_TOOLBAR_ITEM_ENABLED, .iValue = 100},
		{.iType = XUI_TOOLBAR_ITEM_SEPARATOR},
		{.sText = "Disabled"},
		{.sText = "Toggle", .iType = XUI_TOOLBAR_ITEM_TOGGLE, .iState = XUI_TOOLBAR_ITEM_ENABLED, .iValue = 103},
		{.sText = "Later", .iState = XUI_TOOLBAR_ITEM_ENABLED},
		{.sText = "Last", .iState = XUI_TOOLBAR_ITEM_ENABLED, .iValue = 105},
	};
	const xui_toolbar_desc_t desc = {.iSize = sizeof(desc), .pItems = items, .iItemCount = 6};
	fixture_t f = {0};
	f.window = (HWND)xgePlatformNativeHandle();
	if (f.window) ShowWindow(f.window, SW_HIDE);
	xuiTestProxyInit(&f.proxy);
	f.draw_begin = f.proxy.tProxy.drawBegin;
	f.draw_end = f.proxy.tProxy.drawEnd;
	f.proxy.tProxy.drawBegin = draw_begin;
	f.proxy.tProxy.drawEnd = draw_end;
	if (!f.window || IsWindowVisible(f.window) || !GetClientRect(f.window, &f.client) ||
		f.client.right <= 0 || f.client.bottom <= 0 ||
		xuiCreate(&f.ctx) != XUI_OK || xuiSetProxy(f.ctx, &f.proxy.tProxy) != XUI_OK ||
		xuiSetViewportSize(f.ctx, WIDTH, HEIGHT) != XUI_OK || xuiWidgetCreate(f.ctx, &f.root) != XUI_OK ||
		xuiSetRootWidget(f.ctx, f.root) != XUI_OK || !add_tab_stop(&f, &f.before, 5) ||
		xuiToolbarCreate(f.ctx, &f.bar, &desc) != XUI_OK || xuiWidgetAddChild(f.root, f.bar) != XUI_OK ||
		!add_tab_stop(&f, &f.after, 240) || xuiWidgetSetTabStop(f.bar, 1) != XUI_OK ||
		xuiToolbarSetItemSize(f.bar, 32, 32, 8) != XUI_OK ||
		xuiToolbarSetSelect(f.bar, select_item, &f) != XUI_OK ||
		xuiToolbarSetOverflow(f.bar, 1, 24, select_more, &f) != XUI_OK) goto cleanup;
	OK(xuiHotKeyRegister(f.ctx, f.root, XUI_KEY_RIGHT, XUI_MOD_CTRL, shortcut, &f));
	OK(xuiHotKeyRegister(f.ctx, f.root, XUI_KEY_DOWN, XUI_MOD_CTRL, shortcut, &f));
	OK(xuiHotKeyRegister(f.ctx, f.root, XUI_KEY_SPACE, XUI_MOD_CTRL, shortcut, &f));
	OK(xuiHotKeyRegister(f.ctx, f.root, XUI_KEY_ENTER, XUI_MOD_CTRL, shortcut, &f));
	OK(xuiToolbarSetContextMenu(f.bar, context_item, &f));
	OK(xuiWidgetSetEventHandler(f.root, XUI_EVENT_CONTEXT_MENU, context_bubble, &f));
	for (int vertical = 0; vertical <= 1; ++vertical) {
		OK(xuiToolbarSetOrientation(f.bar, vertical ? XUI_ORIENTATION_VERTICAL : XUI_ORIENTATION_HORIZONTAL));
		OK(resize_bar(&f, vertical, AXIS));
		OK(pump(&f));
		CHECK(xuiToolbarGetOverflowFirst(f.bar) == 4 && xuiToolbarGetOverflowCount(f.bar) == 2);
		keyboard(&f, vertical);
		capture(&f, vertical, 0);
		capture(&f, vertical, 1);
		overflow_capture_range(&f, vertical);
		overflow_resize_child(&f, vertical);
		context_menus(&f);
	}
	const int prior_checks = checks, prior_failures = failures;
	overflow_menu_acceptance(&f);
	printf("Toolbar overflow menu: %d checks, %d failures\n", checks - prior_checks, failures - prior_failures);
	style_reflow_during_drag(&f);
	benchmark(&f);
	const int reentry_checks = checks, reentry_failures = failures;
	disable_pressed_item_reentry(&f);
	printf("Toolbar item replacement during capture release: %d checks, %d failures\n",
		checks - reentry_checks, failures - reentry_failures);
	OK(xuiToolbarSetItems(f.bar, items, 6));
	overflow_command_focus(&f);
	const int customization_checks = checks, customization_failures = failures;
	overflow_command_customization(&f);
	printf("Toolbar overflow command customization: %d checks, %d failures\n",
		checks - customization_checks, failures - customization_failures);
	const int identity_checks = checks, identity_failures = failures;
	overflow_popup_identity(&f);
	printf("Toolbar overflow popup identity: %d checks, %d failures\n",
		checks - identity_checks, failures - identity_failures);
	overflow_menu_lifecycle(&f, items);
	ran = 1;
cleanup:
	if (!ran) fprintf(stderr, "Toolbar Win32 fixture setup failed\n");
	if (f.ctx) xuiDestroy(f.ctx);
	if (f.drag_data) xuiDataObjectRelease(f.drag_data);
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	WCHAR name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-Toolbar-Audit-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	const xge_desc_t desc = {.sTitle = "Toolbar Win32 audit", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) { status = xgeRun(frame, NULL); xgeUnit(); }
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("Toolbar Win32: %d checks, %d failures; ran=%d, status=%d\n", checks, failures, ran, status);
	return status != XGE_OK || !ran ? 2 : failures != 0;
}
