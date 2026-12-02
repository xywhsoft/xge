#include "xui.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include "xge.h"
#include <windows.h>
#include <wchar.h>
static HWND g_window;
#endif

enum { WIDTH = 560, HEIGHT = 360 };

typedef struct fixture_t {
	xui_test_proxy_state_t proxy;
	xui_context context;
	xui_widget root, bar, file, edit, recent, deep;
	xui_widget selected;
	int calls, direct_calls, value, reentry, reentry_status, settled;
	int owner_keys, parent_keys, hotkeys, bad_route;
} fixture_t;

static void direct_selected(xui_widget menu, int index, int value, void* user)
{
	fixture_t* f = user;
	(void)menu;
	(void)index;
	(void)value;
	++f->direct_calls;
}

static void selected(xui_widget menu, int index, int value, void* user)
{
	fixture_t* f = user;
	(void)index;
	f->selected = menu;
	f->value = value;
	++f->calls;
	if (f->reentry == 1 && f->calls == 1) {
		f->settled = !xuiMenuIsOpen(f->file) && !xuiMenuIsOpen(f->recent) &&
			!xuiMenuIsOpen(f->deep) && xuiGetFocusWidget(f->context) == f->root;
		f->reentry_status = xuiMenuOpenAt(f->file, f->root, 54, 70);
		if (f->reentry_status == XUI_OK) f->reentry_status = xuiMenuCommitHover(f->file);
	} else if (f->reentry == 2) {
		f->settled = xuiGetPointerCapture(f->context) == NULL &&
			xuiGetFocusWidget(f->context) == f->root;
		f->reentry_status = xuiMenuBarOpenItem(f->bar, 1);
	}
}

static int setup(fixture_t* f)
{
	xui_menu_item_t file[] = {
		{.sText = "New", .sShortcut = "F2", .iType = XUI_MENU_ITEM_NORMAL,
			.iState = XUI_MENU_ITEM_ENABLED, .iValue = 10},
		{.sText = "Disabled", .iType = XUI_MENU_ITEM_NORMAL},
		{.iType = XUI_MENU_ITEM_SEPARATOR},
		{.sText = "Recent", .iType = XUI_MENU_ITEM_SUBMENU, .iState = XUI_MENU_ITEM_ENABLED},
	};
	xui_menu_item_t recent[] = {
		{.sText = "Projects", .iType = XUI_MENU_ITEM_SUBMENU, .iState = XUI_MENU_ITEM_ENABLED},
	};
	const xui_menu_item_t leaf = {.sText = "Open", .iType = XUI_MENU_ITEM_NORMAL,
		.iState = XUI_MENU_ITEM_ENABLED, .iValue = 42};
	xui_menubar_item_t bar[] = {
		{.sText = "&File", .iState = XUI_MENUBAR_ITEM_ENABLED},
		{.sText = "&Edit", .iState = XUI_MENUBAR_ITEM_ENABLED},
		{.sText = "&View", .iState = XUI_MENUBAR_ITEM_ENABLED, .iValue = 3},
	};
	xuiTestProxyInit(&f->proxy);
	if (xuiCreate(&f->context) || xuiSetProxy(f->context, &f->proxy.tProxy) ||
	    xuiInputViewport(f->context, WIDTH, HEIGHT) || xuiWidgetCreate(f->context, &f->root) ||
	    xuiWidgetSetRect(f->root, (xui_rect_t){0, 0, WIDTH, HEIGHT}) ||
	    xuiWidgetSetFocusable(f->root, 1) || xuiSetRootWidget(f->context, f->root) ||
	    xuiMenuBarCreate(f->context, &f->bar, NULL) || xuiWidgetAddChild(f->root, f->bar) ||
	    xuiWidgetSetRect(f->bar, (xui_rect_t){20, 12, 420, 30}) ||
	    xuiMenuCreate(f->context, &f->file, NULL) || xuiMenuCreate(f->context, &f->edit, NULL) ||
	    xuiMenuCreate(f->context, &f->recent, NULL) || xuiMenuCreate(f->context, &f->deep, NULL)) return 0;
	file[3].pSubmenu = f->recent;
	recent[0].pSubmenu = f->deep;
	bar[0].pMenu = f->file;
	bar[1].pMenu = f->edit;
	return !xuiMenuSetItems(f->file, file, 4) && !xuiMenuSetItems(f->edit, &leaf, 1) &&
		!xuiMenuSetItems(f->recent, recent, 1) && !xuiMenuSetItems(f->deep, &leaf, 1) &&
		!xuiMenuBarSetItems(f->bar, bar, 3) &&
		!xuiMenuSetSelect(f->file, direct_selected, f) &&
		!xuiMenuBarSetSelect(f->bar, selected, f) &&
		!xuiLayout(f->context) && !xuiSetFocusWidget(f->context, f->root);
}

static int key_ex(fixture_t* f, int code, uint32_t mods)
{
#ifdef _WIN32
	if (g_window) {
		BYTE original[256], state[256];
		UINT vk;
		switch (code) {
		case 'A': vk = 'A'; break;
		case XUI_KEY_F2: vk = VK_F2; break;
		case XUI_KEY_F3: vk = VK_F3; break;
		case XUI_KEY_F10: vk = VK_F10; break;
		case XUI_KEY_BACKSPACE: vk = VK_BACK; break;
		case XUI_KEY_DELETE: vk = VK_DELETE; break;
		case XUI_KEY_DOWN: vk = VK_DOWN; break;
		case XUI_KEY_LEFT: vk = VK_LEFT; break;
		case XUI_KEY_RIGHT: vk = VK_RIGHT; break;
		case XUI_KEY_HOME: vk = VK_HOME; break;
		case XUI_KEY_END: vk = VK_END; break;
		case XUI_KEY_ENTER: vk = VK_RETURN; break;
		case XUI_KEY_ESCAPE: vk = VK_ESCAPE; break;
		default: return XUI_ERROR_INVALID_ARGUMENT;
		}
		UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
		if ((vk >= VK_END && vk <= VK_DOWN) || vk == VK_DELETE) scan |= 0x100u;
		if (!GetKeyboardState(original)) return XUI_ERROR_INVALID_STATE;
		memcpy(state, original, sizeof(state));
		state[VK_CONTROL] = (mods & XUI_MOD_CTRL) ? 0x80 : 0;
		state[VK_SHIFT] = (mods & XUI_MOD_SHIFT) ? 0x80 : 0;
		if (!SetKeyboardState(state)) return XUI_ERROR_INVALID_STATE;
		SendMessageW(g_window, WM_KEYDOWN, vk, 1 | (scan << 16));
		SendMessageW(g_window, WM_KEYUP, vk, 1 | (scan << 16) | 0xc0000000u);
		if (!SetKeyboardState(original)) return XUI_ERROR_INVALID_STATE;
		return xuiProxyXgePumpInput(f->context);
	}
#endif
	int ret = xuiInputKeyDown(f->context, code, mods);
	if (ret == XUI_OK) ret = xuiInputKeyUp(f->context, code, mods);
	return ret == XUI_OK ? xuiDispatchPendingEvents(f->context) : ret;
}

static int key(fixture_t* f, int code) { return key_ex(f, code, 0); }

enum { MOVE, DOWN, UP, RIGHT_DOWN, RIGHT_UP, LOST };

static int mouse(fixture_t* f, int action, xui_widget widget, int index, int held)
{
	xui_rect_t rect = index < 0 ? (xui_rect_t){500, 310, 2, 2} :
		widget == f->bar ? xuiMenuBarGetItemRect(widget, index) : xuiMenuGetItemRect(widget, index);
	xui_rect_t world = index < 0 ? (xui_rect_t){0} : xuiWidgetGetWorldRect(widget);
	int x = (int)(world.fX + rect.fX + rect.fW * 0.5f);
	int y = (int)(world.fY + rect.fY + rect.fH * 0.5f);
	int left = XUI_POINTER_BUTTON_LEFT, right = XUI_POINTER_BUTTON_RIGHT;
	int ret;

#ifdef _WIN32
	if (g_window) {
		static const UINT messages[] = {WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_LBUTTONUP,
			WM_RBUTTONDOWN, WM_RBUTTONUP, WM_CANCELMODE};
		RECT client;
		if (!GetClientRect(g_window, &client)) return XUI_ERROR_INVALID_STATE;
		SendMessageW(g_window, messages[action],
			(held || action == DOWN ? MK_LBUTTON : 0) | (action == RIGHT_DOWN ? MK_RBUTTON : 0),
			MAKELPARAM(MulDiv(x, client.right, WIDTH), MulDiv(y, client.bottom, HEIGHT)));
		return xuiProxyXgePumpInput(f->context);
	}
#endif
	switch (action) {
	case MOVE: ret = xuiInputPointerMove(f->context, x, y, held ? left : 0); break;
	case DOWN: ret = xuiInputPointerDown(f->context, x, y, left, left); break;
	case UP: ret = xuiInputPointerUp(f->context, x, y, left, 0); break;
	case RIGHT_DOWN: ret = xuiInputPointerDown(f->context, x, y, right, right | (held ? left : 0)); break;
	case RIGHT_UP: ret = xuiInputPointerUp(f->context, x, y, right, held ? left : 0); break;
	default: ret = xuiSetPointerCapture(f->context, NULL); break;
	}
	return ret == XUI_OK ? xuiDispatchPendingEvents(f->context) : ret;
}

#define CHECK(expr) do { if (!(expr)) { \
	fprintf(stderr, "line %d: %s\n", __LINE__, #expr); return 0; \
} } while (0)
#define OK(expr) CHECK((expr) == XUI_OK)

static int tracking(fixture_t* f)
{
	OK(mouse(f, DOWN, f->bar, 0, 0));
	OK(mouse(f, UP, f->file, 0, 0));
	CHECK(xuiMenuIsOpen(f->file) && f->calls == 0);
	OK(mouse(f, MOVE, f->bar, 1, 0));
	CHECK(!xuiMenuIsOpen(f->file) && xuiMenuIsOpen(f->edit));
	OK(mouse(f, DOWN, f->bar, 1, 0));
	OK(mouse(f, UP, f->bar, 1, 0));
	CHECK(!xuiMenuIsOpen(f->edit) && !xuiMenuBarIsOpen(f->bar) && f->calls == 0);
	return 1;
}

static int stationary(fixture_t* f)
{
	OK(mouse(f, MOVE, f->bar, 1, 0));
	OK(xuiMenuBarOpenItem(f->bar, 1));
	OK(key(f, XUI_KEY_LEFT));
	CHECK(xuiMenuIsOpen(f->file) && !xuiMenuIsOpen(f->edit));
	OK(xuiUpdate(f->context, 0.016f));
	CHECK(xuiMenuIsOpen(f->file) && !xuiMenuIsOpen(f->edit));
	return 1;
}

static int command_drag(fixture_t* f)
{
	OK(mouse(f, DOWN, f->bar, 2, 0));
	CHECK(xuiGetPointerCapture(f->context) == f->bar);
	OK(mouse(f, MOVE, f->bar, 0, 1));
	OK(xuiUpdate(f->context, 0.016f));
	CHECK(!xuiMenuBarIsOpen(f->bar) && f->calls == 0);
	OK(mouse(f, UP, f->bar, 0, 0));
	CHECK(xuiGetPointerCapture(f->context) == NULL && xuiMenuBarGetActiveIndex(f->bar) == -1);
	return 1;
}

static int command_dismissal(fixture_t* f)
{
	OK(mouse(f, DOWN, f->bar, 2, 0));
	CHECK(xuiGetPointerCapture(f->context) == f->bar);
	OK(key(f, XUI_KEY_ESCAPE));
	CHECK(xuiGetPointerCapture(f->context) == NULL && xuiMenuBarGetActiveIndex(f->bar) == -1);
	OK(mouse(f, UP, f->bar, 2, 0));
	CHECK(f->calls == 0 && xuiGetFocusWidget(f->context) == f->root);
	OK(mouse(f, DOWN, f->bar, 0, 0));
	OK(mouse(f, UP, f->bar, 0, 0));
	CHECK(xuiMenuIsOpen(f->file));
	OK(mouse(f, RIGHT_DOWN, f->bar, 0, 0));
	OK(mouse(f, RIGHT_UP, f->bar, 0, 0));
	CHECK(!xuiMenuIsOpen(f->file) && f->calls == 0 && xuiGetFocusWidget(f->context) == f->root);
	return 1;
}

static int capture(fixture_t* f)
{
	OK(mouse(f, DOWN, f->bar, 0, 0));
	OK(mouse(f, UP, f->bar, 0, 0));
	OK(mouse(f, DOWN, f->file, 0, 0));
	OK(mouse(f, RIGHT_DOWN, f->file, 0, 1));
	OK(mouse(f, RIGHT_UP, f->file, 0, 1));
	CHECK(xuiGetPointerCapture(f->context) == f->file && f->calls == 0);
#ifdef _WIN32
	if (g_window) CHECK(GetCapture() == g_window);
#endif
	OK(mouse(f, LOST, f->file, 0, 1));
#ifdef _WIN32
	if (g_window) CHECK(GetCapture() != g_window);
#endif
	OK(mouse(f, UP, f->file, 0, 0));
	CHECK(xuiGetPointerCapture(f->context) == NULL && f->calls == 0 && xuiMenuIsOpen(f->file));
	OK(mouse(f, DOWN, f->file, 0, 0));
	OK(mouse(f, UP, f->file, 0, 0));
	CHECK(f->calls == 1 && f->selected == f->file && f->value == 10 && !xuiMenuIsOpen(f->file));
	return 1;
}

static int bar_mixed_release(fixture_t* f)
{
	int bPreserved;
	OK(mouse(f, DOWN, f->bar, 2, 0));
	OK(mouse(f, RIGHT_DOWN, f->bar, 2, 1));
	OK(mouse(f, RIGHT_UP, f->bar, 2, 1));
	bPreserved = f->calls == 0 && xuiGetPointerCapture(f->context) == f->bar;
	OK(mouse(f, UP, f->bar, 2, 0));
	CHECK(bPreserved && f->calls == 1 && f->value == 3 && xuiGetPointerCapture(f->context) == NULL);
	return 1;
}

static int queued_release(fixture_t* f, int bBar)
{
	xui_widget w = bBar ? f->bar : f->file;
	const int index = bBar ? 2 : 0;
	if (!bBar) OK(xuiMenuBarOpenItem(f->bar, 0));
	const xui_rect_t r = bBar ? xuiMenuBarGetItemRect(w, index) : xuiMenuGetItemRect(w, index);
	const xui_rect_t world = xuiWidgetGetWorldRect(w);
	const int x = world.fX + r.fX + r.fW / 2, y = world.fY + r.fY + r.fH / 2;
	OK(xuiInputPointerDown(f->context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
	OK(xuiDispatchPendingEvents(f->context));
	CHECK(xuiGetPointerCapture(f->context) == w);
	/* Queue the release through XUI in both modes, without dispatching before transfer. */
	OK(xuiInputPointerUp(f->context, x, y, XUI_POINTER_BUTTON_LEFT, 0));
	OK(xuiSetPointerCapture(f->context, f->root));
	OK(xuiDispatchPendingEvents(f->context));
	CHECK(f->calls == 0 && xuiGetPointerCapture(f->context) == f->root);
	OK(xuiReleasePointerCapture(f->context, f->root));
	if (!bBar) {
		CHECK(xuiMenuIsOpen(f->file));
		OK(xuiMenuBarClose(f->bar));
	} else {
		CHECK(xuiMenuBarGetActiveIndex(f->bar) == -1 && xuiGetFocusWidget(f->context) == f->root);
	}
	OK(mouse(f, DOWN, f->bar, 2, 0));
	OK(mouse(f, UP, f->bar, 2, 0));
	CHECK(f->calls == 1 && f->value == 3);
	return 1;
}

static int menu_queued_release(fixture_t* f) { return queued_release(f, 0); }
static int bar_queued_release(fixture_t* f) { return queued_release(f, 1); }

static int keyboard(fixture_t* f)
{
	OK(key(f, XUI_KEY_F10));
	OK(key(f, XUI_KEY_DOWN));
	CHECK(xuiGetFocusWidget(f->context) == f->bar && xuiMenuIsOpen(f->file));
	OK(key(f, XUI_KEY_DOWN));
	CHECK(xuiMenuGetHoverIndex(f->file) == 3);
	OK(key(f, XUI_KEY_RIGHT));
	OK(key(f, XUI_KEY_RIGHT));
	CHECK(xuiMenuIsOpen(f->deep) && xuiGetFocusWidget(f->context) == f->deep);
	OK(key(f, XUI_KEY_LEFT));
	CHECK(!xuiMenuIsOpen(f->deep) && xuiGetFocusWidget(f->context) == f->recent);
	OK(key(f, XUI_KEY_LEFT));
	CHECK(!xuiMenuIsOpen(f->recent) && xuiGetFocusWidget(f->context) == f->bar);
	OK(key(f, XUI_KEY_HOME));
	OK(key(f, XUI_KEY_RIGHT));
	CHECK(!xuiMenuIsOpen(f->file) && xuiMenuIsOpen(f->edit));
	OK(key(f, XUI_KEY_LEFT));
	OK(key(f, XUI_KEY_F2));
	CHECK(f->calls == 1 && f->selected == f->file && f->value == 10 &&
		xuiGetFocusWidget(f->context) == f->root);
	return 1;
}

static int open_deep(fixture_t* f)
{
	OK(xuiMenuBarOpenItem(f->bar, 0));
	OK(key(f, XUI_KEY_END));
	OK(key(f, XUI_KEY_RIGHT));
	OK(key(f, XUI_KEY_RIGHT));
	CHECK(xuiMenuIsOpen(f->deep) && xuiGetFocusWidget(f->context) == f->deep);
	return 1;
}

static int disable_open_submenu_row(fixture_t* f)
{
	int closed, restored;

	OK(xuiMenuSetSelect(f->file, selected, f));
	OK(xuiMenuOpenAt(f->file, f->root, 54, 70));
	OK(key(f, XUI_KEY_END));
	OK(key(f, XUI_KEY_RIGHT));
	OK(key(f, XUI_KEY_RIGHT));
	CHECK(xuiMenuIsOpen(f->deep) && xuiGetFocusWidget(f->context) == f->deep);
	OK(xuiMenuSetHoverIndex(f->file, 0));
	CHECK(xuiMenuGetHoverIndex(f->file) == 0 && xuiGetFocusWidget(f->context) == f->deep);
	OK(xuiMenuSetItemState(f->file, 3, XUI_MENU_ITEM_ENABLED, 0));
	closed = !xuiMenuIsOpen(f->recent) && !xuiMenuIsOpen(f->deep);
	restored = xuiGetFocusWidget(f->context) == f->file;
	OK(key(f, XUI_KEY_ENTER));
	if (!closed || !restored || f->calls != 1 || f->selected != f->file || f->value != 10) {
		fprintf(stderr, "disabled anchor: chain closed=%d, focus restored=%d, calls=%d, value=%d\n",
			closed, restored, f->calls, f->value);
		return 0;
	}
	return 1;
}

static int disable_other_highlighted_row(fixture_t* f)
{
	int kept_open, kept_focus;

	CHECK(open_deep(f));
	OK(xuiMenuSetHoverIndex(f->file, 0));
	CHECK(xuiMenuGetHoverIndex(f->file) == 0 && xuiGetFocusWidget(f->context) == f->deep);
	OK(xuiMenuSetItemState(f->file, 0, XUI_MENU_ITEM_ENABLED, 0));
	CHECK(xuiMenuGetHoverIndex(f->file) == 3);
	kept_open = xuiMenuIsOpen(f->recent) && xuiMenuIsOpen(f->deep);
	kept_focus = xuiGetFocusWidget(f->context) == f->deep;
	OK(key(f, XUI_KEY_ENTER));
	if (!kept_open || !kept_focus || f->calls != 1 || f->selected != f->deep || f->value != 42) {
		fprintf(stderr, "disabled other row: chain open=%d, focus kept=%d, calls=%d, value=%d\n",
			kept_open, kept_focus, f->calls, f->value);
		return 0;
	}
	return 1;
}

static void replace_on_popup_close(xui_widget popup, int open, void* user)
{
	fixture_t* f = user;
	const xui_menu_item_t rows[] = {
		{.sText = "First", .iState = XUI_MENU_ITEM_ENABLED, .iValue = 70},
		{.iType = XUI_MENU_ITEM_SEPARATOR},
		{.iType = XUI_MENU_ITEM_SEPARATOR},
		{.sText = "Replacement", .iState = XUI_MENU_ITEM_ENABLED, .iValue = 77},
	};
	(void)popup;
	if (open) return;
	++f->settled;
	f->reentry_status = xuiMenuSetItems(f->file, rows, 4);
	if (f->reentry_status == XUI_OK) f->reentry_status = xuiMenuSetHoverIndex(f->file, 3);
}

static int disable_during_popup_replacement(fixture_t* f)
{
	OK(xuiMenuSetSelect(f->file, selected, f));
	OK(xuiMenuOpenAt(f->file, f->root, 54, 70));
	OK(key(f, XUI_KEY_END));
	OK(key(f, XUI_KEY_RIGHT));
	CHECK(xuiMenuGetHoverIndex(f->file) == 3 && xuiGetFocusWidget(f->context) == f->recent);
	OK(xuiPopupSetChange(xuiMenuGetPopupWidget(f->recent), replace_on_popup_close, f));
	OK(xuiMenuSetItemState(f->file, 3, XUI_MENU_ITEM_ENABLED, 0));
	CHECK(f->settled == 1 && f->reentry_status == XUI_OK && !xuiMenuIsOpen(f->recent));
	OK(key(f, XUI_KEY_ENTER));
	CHECK(f->calls == 1 && f->value == 77);
	return 1;
}

static int begin_menu_drag(xui_widget menu, const xui_event_t* event, void* user)
{
	fixture_t* f = user;
	xui_data_object data = NULL;
	int status = xuiDataObjectCreate(&data);
	(void)event;
	if (status == XUI_OK) {
		status = xuiDragBegin(f->context, menu, data, XUI_DRAG_EFFECT_COPY, XUI_DRAG_EFFECT_COPY);
		xuiDataObjectRelease(data);
	}
	return status;
}

static int replace_on_drag_leave(xui_widget target, const xui_event_t* event, void* user)
{
	fixture_t* f = user;
	const xui_menu_item_t row = {.sText = "Replacement", .iState = XUI_MENU_ITEM_ENABLED, .iValue = 77};
	(void)target;
	(void)event;
	++f->settled;
	return xuiMenuSetItems(f->file, &row, 1);
}

static int disable_during_capture_replacement(fixture_t* f)
{
	OK(xuiMenuSetSelect(f->file, selected, f));
	OK(xuiMenuOpenAt(f->file, f->root, 54, 70));
	OK(xuiWidgetSetDragEnabled(f->file, 1));
	OK(xuiWidgetSetDropEnabled(f->file, 1));
	OK(xuiWidgetSetEventHandler(f->file, XUI_EVENT_DRAG_BEGIN, begin_menu_drag, f));
	OK(xuiWidgetSetEventHandler(f->file, XUI_EVENT_DRAG_LEAVE, replace_on_drag_leave, f));
	OK(mouse(f, DOWN, f->file, 0, 0));
	CHECK(xuiGetPointerCapture(f->context) == f->file);
	OK(mouse(f, MOVE, f->file, 3, 1));
	CHECK(xuiDragIsActive(f->context));
	OK(xuiMenuSetItemState(f->file, 0, XUI_MENU_ITEM_ENABLED, 0));
	if (f->settled != 1 || xuiDragIsActive(f->context) || xuiGetPointerCapture(f->context) != NULL)
		fprintf(stderr, "capture replacement: leaves=%d, active=%d, captured=%d\n", f->settled,
			xuiDragIsActive(f->context), xuiGetPointerCapture(f->context) != NULL);
	CHECK(f->settled == 1 && !xuiDragIsActive(f->context) && xuiGetPointerCapture(f->context) == NULL);
	OK(key(f, XUI_KEY_ENTER));
	CHECK(f->calls == 1 && f->value == 77);
	return 1;
}

static int hotkey(xui_widget w, const xui_event_t* event, void* user)
{
	fixture_t* f = user;
	(void)w;
	if (event->iKey == XUI_KEY_F2) ++f->hotkeys;
	return XUI_EVENT_DISPATCH_STOP;
}

static int nested_shortcuts(fixture_t* f)
{
	CHECK(open_deep(f));
	OK(key(f, XUI_KEY_F2));
	CHECK(f->calls == 1 && f->selected == f->file && f->value == 10);
	CHECK(!xuiMenuIsOpen(f->deep) && !xuiMenuBarIsOpen(f->bar) && xuiGetFocusWidget(f->context) == f->root);

	OK(xuiHotKeyRegister(f->context, f->root, XUI_KEY_F2, 0, hotkey, f));
	CHECK(open_deep(f));
	OK(key(f, XUI_KEY_F2));
	CHECK(f->calls == 1 && f->hotkeys == 1 && xuiMenuIsOpen(f->deep));
	const xui_menu_item_t leaf = {.sText = "Leaf", .sShortcut = "F2", .iType = XUI_MENU_ITEM_NORMAL,
		.iState = XUI_MENU_ITEM_ENABLED, .iValue = 76};
	OK(xuiMenuSetItems(f->deep, &leaf, 1));
	OK(key(f, XUI_KEY_F2));
	CHECK(f->calls == 2 && f->hotkeys == 1 && f->selected == f->deep && f->value == 76);
	CHECK(!xuiMenuIsOpen(f->deep) && !xuiMenuBarIsOpen(f->bar));

	CHECK(open_deep(f));
	OK(key(f, XUI_KEY_F10));
	CHECK(!xuiMenuIsOpen(f->deep) && !xuiMenuBarIsOpen(f->bar) && xuiGetFocusWidget(f->context) == f->root);
	return 1;
}

static int submenu_shortcut_consumed(fixture_t* f)
{
	const xui_menu_item_t item = {.sText = "Open submenu", .sShortcut = "F2", .iType = XUI_MENU_ITEM_SUBMENU,
		.iState = XUI_MENU_ITEM_ENABLED, .pSubmenu = f->recent};
	OK(xuiMenuSetItems(f->file, &item, 1));
	OK(xuiHotKeyRegister(f->context, f->root, XUI_KEY_F2, 0, hotkey, f));
	OK(xuiMenuOpenAt(f->file, f->root, 54, 70));
	CHECK(xuiGetFocusWidget(f->context) == f->file);
	OK(key(f, XUI_KEY_F2));
	CHECK(xuiMenuIsOpen(f->recent) && xuiGetFocusWidget(f->context) == f->recent);
	CHECK(f->hotkeys == 0 && f->calls == 0);
	return 1;
}

static int owner_key(xui_widget w, const xui_event_t* event, void* user)
{
	fixture_t* f = user;
	if (event->iPhase != XUI_EVENT_PHASE_BUBBLE || event->pTarget != f->file ||
	    event->pCurrentTarget != w) ++f->bad_route;
	++f->owner_keys;
	return event->iKey == XUI_KEY_F3 ? XUI_EVENT_DISPATCH_STOP : XUI_OK;
}

static int parent_key(xui_widget w, const xui_event_t* event, void* user)
{
	fixture_t* f = user;
	(void)w;
	if (event->iPhase == XUI_EVENT_PHASE_BUBBLE) ++f->parent_keys;
	return XUI_OK;
}

static int owner_shortcuts(fixture_t* f)
{
	xui_widget owner;
	OK(xuiWidgetCreate(f->context, &owner));
	OK(xuiWidgetAddChild(f->root, owner));
	OK(xuiWidgetSetEventHandler(owner, XUI_EVENT_KEY_DOWN, owner_key, f));
	OK(xuiWidgetSetEventHandler(f->root, XUI_EVENT_KEY_DOWN, parent_key, f));
	OK(xuiMenuOpenAt(f->file, owner, 54, 70));
	CHECK(xuiGetFocusWidget(f->context) == f->file);
	OK(key(f, XUI_KEY_F3));
	CHECK(f->owner_keys == 1 && f->parent_keys == 0 && f->bad_route == 0);
	OK(key_ex(f, XUI_KEY_LEFT, XUI_MOD_CTRL));
	CHECK(f->owner_keys == 2 && f->parent_keys == 1 && f->bad_route == 0);
	OK(key_ex(f, XUI_KEY_DELETE, XUI_MOD_SHIFT));
	CHECK(f->owner_keys == 3 && f->parent_keys == 2 && f->bad_route == 0);
	OK(key_ex(f, 'A', XUI_MOD_SHIFT));
	OK(key(f, XUI_KEY_BACKSPACE));
	OK(key(f, XUI_KEY_LEFT));
	CHECK(xuiMenuIsOpen(f->file) && f->owner_keys == 3 && f->parent_keys == 2);
	return 1;
}

static int modal_owner_boundary(fixture_t* f)
{
	xui_widget modal, inside;
	xui_popup_desc_t desc = {.iSize = sizeof(desc), .pOwner = f->root,
		.bModal = 1, .fContentWidth = 240, .fContentHeight = 200};
	OK(xuiPopupCreate(f->context, &modal, &desc));
	OK(xuiWidgetCreate(f->context, &inside));
	OK(xuiWidgetAddChild(xuiPopupGetContentWidget(modal), inside));
	OK(xuiWidgetSetEventHandler(inside, XUI_EVENT_KEY_DOWN, owner_key, f));
	OK(xuiWidgetSetEventHandler(f->root, XUI_EVENT_KEY_DOWN, parent_key, f));
	OK(xuiPopupSetOpen(modal, 1));
	OK(xuiMenuOpenAt(f->file, inside, 54, 70));
	CHECK(xuiGetFocusWidget(f->context) == f->file);
	OK(key_ex(f, XUI_KEY_LEFT, XUI_MOD_CTRL));
	CHECK(f->owner_keys == 1 && f->parent_keys == 0 && f->bad_route == 0 && xuiPopupIsOpen(modal));
	OK(key(f, XUI_KEY_ESCAPE));
	CHECK(!xuiMenuIsOpen(f->file) && xuiPopupIsOpen(modal));
	return 1;
}

static int dismissal(fixture_t* f)
{
	for (int outside = 0; outside < 2; ++outside) {
		OK(key(f, XUI_KEY_F10));
		OK(key(f, XUI_KEY_DOWN));
		OK(key(f, XUI_KEY_END));
		OK(key(f, XUI_KEY_RIGHT));
		OK(key(f, XUI_KEY_RIGHT));
		CHECK(xuiMenuIsOpen(f->deep));
		if (outside) {
			OK(mouse(f, DOWN, NULL, -1, 0));
			OK(mouse(f, UP, NULL, -1, 0));
		} else {
			OK(key(f, XUI_KEY_ESCAPE));
		}
		CHECK(!xuiMenuIsOpen(f->file) && !xuiMenuIsOpen(f->recent) && !xuiMenuIsOpen(f->deep) &&
			xuiGetFocusWidget(f->context) == f->root && f->calls == 0);
	}
	return 1;
}

static int reentry(fixture_t* f)
{
	f->reentry = 1;
	OK(key(f, XUI_KEY_F10));
	OK(key(f, XUI_KEY_DOWN));
	OK(key(f, XUI_KEY_END));
	OK(key(f, XUI_KEY_RIGHT));
	OK(key(f, XUI_KEY_RIGHT));
	OK(key(f, XUI_KEY_ENTER));
	CHECK(f->settled && (f->reentry_status == XUI_OK || f->reentry_status == XUI_EVENT_DISPATCH_STOP) &&
		f->calls == 1 && f->selected == f->deep && f->value == 42 && f->direct_calls == 1);
	return 1;
}

static int command_reentry(fixture_t* f)
{
	f->reentry = 2;
	OK(mouse(f, DOWN, f->bar, 2, 0));
	OK(mouse(f, UP, f->bar, 2, 0));
	CHECK(f->calls == 1 && f->settled && f->reentry_status == XUI_OK && xuiMenuIsOpen(f->edit));
	OK(key(f, XUI_KEY_ESCAPE));
	CHECK(!xuiMenuIsOpen(f->edit) && xuiGetFocusWidget(f->context) == f->root);
	return 1;
}

static int run(void)
{
	const struct { const char* name; int (*test)(fixture_t*); } cases[] = {
		{"pointer tracking without update and same-item toggle", tracking},
		{"stationary pointer does not override keyboard tracking", stationary},
		{"drag off a direct command does not open a dropdown or retain capture", command_drag},
		{"Escape cancels a held command; right press dismisses without activation", command_dismissal},
		{"mixed buttons; capture loss and recovery", capture},
		{"right release does not activate a left-pressed bar command", bar_mixed_release},
		{"queued menu release does not commit after capture transfers", menu_queued_release},
		{"queued bar release does not commit after capture transfers", bar_queued_release},
		{"three-level keyboard navigation, disabled rows and root shortcut", keyboard},
		{"disabling a non-highlighted submenu row closes its branch", disable_open_submenu_row},
		{"disabling a different highlighted row preserves the open branch", disable_other_highlighted_row},
		{"popup close can replace the row without carrying over the old highlight update", disable_during_popup_replacement},
		{"capture cancellation can replace the row without disabling the replacement", disable_during_capture_replacement},
		{"submenu falls back to parent shortcuts after global hotkeys", nested_shortcuts},
		{"shortcut opening a submenu does not also fire a global hotkey", submenu_shortcut_consumed},
		{"context menu forwards only unhandled shortcuts to its owner", owner_shortcuts},
		{"owned menu shortcuts do not cross the modal boundary", modal_owner_boundary},
		{"Escape and outside dismissal restore focus synchronously", dismissal},
		{"leaf callback reopens the same menu without stale forwarding", reentry},
		{"direct-command callback opens a new bar session", command_reentry},
	};
	int failures = 0;
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
		fixture_t f = {0};
		int ready = setup(&f);
		int passed = ready && cases[i].test(&f);
		printf("%s: %s\n", passed ? "PASS" : "FAIL", cases[i].name);
		failures += !passed;
		if (f.context) xuiDestroy(f.context);
		if (!ready) return 2;
	}
	return failures != 0;
}

#ifdef _WIN32
static int native_frame(void* result)
{
	g_window = (HWND)xgePlatformNativeHandle();
	int local = g_window && GetWindowThreadProcessId(g_window, NULL) == GetCurrentThreadId();
	if (local) {
		ShowWindow(g_window, SW_HIDE);
	}
	if (local && !IsWindowVisible(g_window)) {
		*(int*)result = run();
	} else {
		fprintf(stderr, "Hidden XGE Win32 HWND unavailable\n");
		*(int*)result = 2;
	}
	xgeQuit();
	return XGE_OK;
}
#endif

int main(int argc, char** argv)
{
	if (argc == 1) return run();
#ifdef _WIN32
	if (argc == 2 && strcmp(argv[1], "--win32") == 0) {
		int result = 1;
		WCHAR name[64];
		HDESK original = GetThreadDesktop(GetCurrentThreadId());
		swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-Menu-Audit-%lu", GetCurrentProcessId());
		HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
		if (!desktop || !SetThreadDesktop(desktop)) {
			fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
			if (desktop) CloseDesktop(desktop);
			return 2;
		}
		xge_desc_t desc = {.iWidth = WIDTH, .iHeight = HEIGHT, .sTitle = "XUI menu audit",
			.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
		int status = xgeInit(&desc);
		if (status == XGE_OK) {
			status = xgeRun(native_frame, &result);
			xgeUnit();
		}
		/* XGE can leave a thread-owned helper HWND until process exit. */
		if (SetThreadDesktop(original)) CloseDesktop(desktop);
		return status == XGE_OK ? result : 2;
	}
#else
	(void)argv;
#endif
	return 2;
}
