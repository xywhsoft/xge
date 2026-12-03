#include "xge.h"
#include "xui.h"
#include "xui_test_proxy.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { WIDTH = 600, HEIGHT = 340, LAST = XUI_TIMELINE_SELECTION_CAPACITY - 1,
	TIMELINE_WIDTH = 320, HEADER = 100, CELL = 10 };

#define OK(expr) ((expr) == XUI_OK)
#define REQUIRE(expr) do { if (!(expr)) { fprintf(stderr, "Timeline selection setup:%d: %s\n", __LINE__, #expr); goto cleanup; } } while (0)
#define CHECK(expr) do { ++checks; if (!(expr)) { fprintf(stderr, "Timeline selection:%d: %s\n", __LINE__, #expr); ++failures; } } while (0)

static void on_selection(xui_widget widget, void* user)
{
	(void)widget;
	++*(int*)user;
}

static void on_click(xui_widget widget, int layer, int frame, int button, int modifiers, void* user)
{
	(void)widget;
	(void)layer;
	(void)frame;
	(void)button;
	(void)modifiers;
	++*(int*)user;
}

static int pump(xui_context context)
{
	return OK(xuiProxyXgePumpInputRect(context, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(context));
}

static int send_key(HWND window, xui_context context, UINT key, unsigned scan, int repeats, int shift)
{
	BYTE saved[256], state[256] = {0};
	const unsigned bits = 1u | (scan << 16);
	if (!GetKeyboardState(saved)) return 0;
	if (shift) state[VK_SHIFT] = 0x80;
	if (!SetKeyboardState(state)) return 0;
	SendMessageW(window, WM_KEYDOWN, key, bits);
	for (int i = 0; i < repeats; ++i)
		SendMessageW(window, WM_KEYDOWN, key, bits | 0x40000000u);
	SendMessageW(window, WM_KEYUP, key, bits | 0xc0000000u);
	return SetKeyboardState(saved) && pump(context);
}

static int shift_key(HWND window, xui_context context, UINT key, unsigned scan, int repeats)
{
	return send_key(window, context, key, scan, repeats, 1);
}

static int mouse(HWND window, xui_context context, UINT message, WPARAM buttons, LPARAM point)
{
	BYTE saved[256], state[256] = {0};
	if (!GetKeyboardState(saved)) return 0;
	if (buttons & MK_SHIFT) state[VK_SHIFT] = 0x80;
	if (!SetKeyboardState(state)) return 0;
	SendMessageW(window, message, buttons, point);
	int result = pump(context);
	return SetKeyboardState(saved) && result;
}

static int click(HWND window, xui_context context, WPARAM modifiers, LPARAM point)
{
	return mouse(window, context, WM_LBUTTONDOWN, MK_LBUTTON | modifiers, point) &&
		mouse(window, context, WM_LBUTTONUP, modifiers, point);
}

typedef struct context_probe {
	xui_context context;
	xui_timeline_hit_t opening;
	xui_timeline_hit_t command;
	int opens, commands, value;
	int moveFocus, removeLayer, callbackResult;
} context_probe;

static int context_opening(xui_widget timeline, const xui_timeline_hit_t* hit, void* user)
{
	context_probe* probe = user;
	probe->opening = *hit;
	++probe->opens;
	if (probe->moveFocus) probe->callbackResult = xuiSetFocusWidget(probe->context, NULL);
	if (probe->removeLayer) probe->callbackResult = xuiTimeLineViewRemoveLayer(timeline, hit->iLayer);
	return 1;
}

static void context_command(xui_widget timeline, int value, const xui_timeline_hit_t* hit, void* user)
{
	context_probe* probe = user;
	(void)timeline;
	probe->command = *hit;
	probe->value = value;
	++probe->commands;
}

static int clipped_context_menu(HWND window, xui_context context, xui_widget timeline,
	context_probe* probe, int row)
{
	int checks = 0, failures = 0;
	const int target = 2, pointerX = 20 + HEADER + target * CELL + 5, pointerY = 54;
	const float fixedOffset = row * 20 + 40;
	xui_widget popup;
	xui_rect_t anchor;
	float x = 0, y = 0;
	REQUIRE(OK(xuiTimeLineViewSetLayerHeight(timeline, row, 220)) &&
		OK(xuiWidgetSetRect(timeline, (xui_rect_t){20, HEIGHT - 80, TIMELINE_WIDTH, 130})) &&
		OK(xuiLayout(context)) && OK(xuiTimeLineViewSetCurrentFrame(timeline, target)) &&
		OK(xuiTimeLineViewSetOffset(timeline, 0, fixedOffset)) &&
		OK(xuiTimeLineViewGetOffset(timeline, &x, &y)) && x == 0 && y == fixedOffset);
	const int opens = probe->opens;
	const int changes = xuiTimeLineViewGetChangeCount(timeline);
	const int repetitions = 8;
	int anchors = 0, returns = 0;
	for (int i = 0; i < repetitions; ++i) {
		REQUIRE(send_key(window, context, VK_APPS, 0x15d, 0, 0));
		popup = xuiOverlayTop(context);
		if (popup) {
			anchor = xuiPopupGetAnchorRect(popup);
			anchors += anchor.fX == pointerX - 5 && anchor.fY == HEIGHT;
		}
		REQUIRE(send_key(window, context, VK_ESCAPE, 0x01, 0, 0));
		returns += xuiOverlayTop(context) == NULL && xuiGetFocusWidget(context) == timeline;
	}
	CHECK(anchors == repetitions);
	CHECK(returns == repetitions);
	CHECK(probe->opens == opens + repetitions && probe->opening.iLayer == row && probe->opening.iFrame == target);
	CHECK(OK(xuiTimeLineViewGetOffset(timeline, &x, &y)) && x == 0 && y == fixedOffset &&
		xuiTimeLineViewGetChangeCount(timeline) == changes);
	printf("Clipped tall row: %d/%d anchors, TimelineView change delta=%d\n", anchors, repetitions,
		xuiTimeLineViewGetChangeCount(timeline) - changes);

	REQUIRE(OK(xuiWidgetSetRect(timeline, (xui_rect_t){20, HEIGHT - 24, TIMELINE_WIDTH, 130})) &&
		OK(xuiLayout(context)) && send_key(window, context, VK_APPS, 0x15d, 0, 0));
	CHECK(xuiOverlayTop(context) == NULL && probe->opens == opens + repetitions);
	if (xuiOverlayTop(context)) REQUIRE(send_key(window, context, VK_ESCAPE, 0x01, 0, 0));

	REQUIRE(OK(xuiWidgetSetRect(timeline, (xui_rect_t){20, 20, TIMELINE_WIDTH, 130})) &&
		OK(xuiLayout(context)) && OK(xuiTimeLineViewSetOffset(timeline, 0, 0)));
	const int pointerOpens = probe->opens;
	const LPARAM point = MAKELPARAM(pointerX, pointerY);
	REQUIRE(mouse(window, context, WM_RBUTTONDOWN, MK_RBUTTON, point) &&
		mouse(window, context, WM_RBUTTONUP, 0, point));
	popup = xuiOverlayTop(context);
	anchor = popup ? xuiPopupGetAnchorRect(popup) : (xui_rect_t){0};
	CHECK(popup && anchor.fX == pointerX && anchor.fY == pointerY);
	CHECK(probe->opens == pointerOpens + 1 && probe->opening.iLayer == 0 && probe->opening.iFrame == target);
	if (popup) REQUIRE(send_key(window, context, VK_ESCAPE, 0x01, 0, 0));
	printf("Win32 clipped and pointer context menu: %d/%d assertions passed\n", checks - failures, checks);
	return failures ? 1 : 0;
cleanup:
	return 2;
}

static int keyboard_context_menu(HWND window, xui_context context, xui_widget timeline)
{
	const int target = 70, row = 11;
	int checks = 0, failures = 0;
	float x = 0, y = 0;
	context_probe probe = {.context = context};
	xui_timeline_layer_t layer;
	xui_timeline_frame_t frameData;
	xui_widget popup = NULL;
	REQUIRE(OK(xuiTimeLineViewSetContextMenu(timeline, context_opening, context_command, &probe)) &&
		OK(xuiSetFocusWidget(context, timeline)));
	REQUIRE(send_key(window, context, VK_APPS, 0x15d, 1, 0));
	CHECK(probe.opens == 0 && xuiOverlayTop(context) == NULL);
	for (int i = 0; i <= row; ++i) REQUIRE(OK(xuiTimeLineViewAddLayer(timeline, "Track", NULL)));
	REQUIRE(OK(xuiLayout(context)) && OK(xuiTimeLineViewGetLayer(timeline, row, &layer)));
	/* Down changes the active row; reset both scroll axes without changing the target. */
	for (int i = 0; i < row; ++i) REQUIRE(send_key(window, context, VK_DOWN, 0x150, 0, 0));
	REQUIRE(OK(xuiTimeLineViewSetCurrentFrame(timeline, target)) && OK(xuiTimeLineViewSetOffset(timeline, 0, 0)));
	const int selection = xuiTimeLineViewGetSelectionChangeCount(timeline);
	const int playhead = xuiTimeLineViewGetCurrentFrameChangeCount(timeline);
	xui_widget scroll = xuiTimeLineViewGetFrameWidget(timeline);
	xui_rect_t world = xuiWidgetGetWorldRect(scroll);
	xui_rect_t viewport = xuiScrollFrameGetViewportRect(scroll);
	viewport.fX += world.fX;
	viewport.fY += world.fY;

	REQUIRE(send_key(window, context, VK_APPS, 0x15d, 3, 0));
	CHECK(probe.opens == 1 && probe.opening.iFrame == target &&
		probe.opening.iLayer == row && probe.opening.iLayerId == layer.iId);
	CHECK(OK(xuiTimeLineViewGetOffset(timeline, &x, &y)) && x > 0 && y > 0);
	const float cellX = viewport.fX + target * CELL - x;
	const float cellY = viewport.fY + (row + 1) * 20 - y;
	CHECK(cellX >= viewport.fX && cellX + CELL <= viewport.fX + viewport.fW &&
		cellY > viewport.fY && cellY <= viewport.fY + viewport.fH);
	popup = xuiOverlayTop(context);
	CHECK(popup && xuiOverlayGetOwner(popup) == timeline);
	if (popup) {
		xui_rect_t anchor = xuiPopupGetAnchorRect(popup);
		printf("Menu key: offset=(%.1f,%.1f) anchor=(%.1f,%.1f), expected cell=(%.1f,%.1f)\n",
			x, y, (double)anchor.fX, (double)anchor.fY, cellX, cellY);
		CHECK(anchor.fX >= viewport.fX && anchor.fX < viewport.fX + viewport.fW &&
			anchor.fY > viewport.fY && anchor.fY <= viewport.fY + viewport.fH);
		CHECK(fabsf(anchor.fX - cellX) < 0.01f && fabsf(anchor.fY - cellY) < 0.01f);
	}
	REQUIRE(send_key(window, context, VK_ESCAPE, 0x01, 0, 0));
	CHECK(xuiOverlayTop(context) == NULL && xuiGetFocusWidget(context) == timeline && probe.commands == 0);

	REQUIRE(send_key(window, context, VK_F10, 0x44, 3, 1));
	CHECK(probe.opens == 2 && xuiOverlayTop(context) != NULL);
	float warmedX = 0, warmedY = 0;
	CHECK(OK(xuiTimeLineViewGetOffset(timeline, &warmedX, &warmedY)) && warmedX == x && warmedY == y);
	CHECK(xuiTimeLineViewGetSelectionChangeCount(timeline) == selection &&
		xuiTimeLineViewGetCurrentFrameChangeCount(timeline) == playhead);
	REQUIRE(send_key(window, context, VK_RETURN, 0x1c, 1, 0));
	CHECK(probe.commands == 1 && probe.value == XUI_TIMELINE_MENU_FRAME_INSERT &&
		probe.command.iLayerId == layer.iId && probe.command.iFrame == target);
	CHECK(OK(xuiTimeLineViewGetFrame(timeline, row, target, &frameData)) &&
		frameData.iType == XUI_TIMELINE_FRAME_NORMAL);
	CHECK(xuiOverlayTop(context) == NULL && xuiGetFocusWidget(context) == timeline);

	probe.moveFocus = 1;
	REQUIRE(send_key(window, context, VK_APPS, 0x15d, 0, 0));
	CHECK(probe.opens == 3 && OK(probe.callbackResult));
	CHECK(xuiOverlayTop(context) == NULL && xuiGetFocusWidget(context) == NULL);
	if (xuiOverlayTop(context)) REQUIRE(send_key(window, context, VK_ESCAPE, 0x01, 0, 0));
	probe.moveFocus = 0;
	probe.removeLayer = 1;
	REQUIRE(OK(xuiSetFocusWidget(context, timeline)) && send_key(window, context, VK_APPS, 0x15d, 0, 0));
	CHECK(probe.opens == 4 && OK(probe.callbackResult) && xuiTimeLineViewGetLayerCount(timeline) == row);
	CHECK(xuiOverlayTop(context) == NULL && probe.commands == 1);
	probe.removeLayer = 0;
	REQUIRE(send_key(window, context, VK_APPS, 0x15d, 0, 0));
	CHECK(probe.opens == 5 && xuiOverlayTop(context) != NULL && probe.opening.iLayer == row - 1);
	REQUIRE(OK(xuiTimeLineViewRemoveLayer(timeline, row - 1)) && send_key(window, context, VK_RETURN, 0x1c, 0, 0));
	CHECK(xuiOverlayTop(context) == NULL && probe.commands == 1 && xuiGetFocusWidget(context) == timeline);
	const int clipped = clipped_context_menu(window, context, timeline, &probe, row - 2);
	REQUIRE(clipped != 2);
	REQUIRE(OK(xuiTimeLineViewSetContextMenu(timeline, NULL, NULL, NULL)));
	printf("Win32 keyboard context menu: %d/%d assertions passed\n", checks - failures, checks);
	return failures || clipped ? 1 : 0;
cleanup:
	(void)xuiTimeLineViewSetContextMenu(timeline, NULL, NULL, NULL);
	return 2;
}

static int ruler_playhead_visible(xui_widget timeline, const char* key, int frame)
{
	float scroll = 0;
	xui_timeline_hit_t hit;
	if (!OK(xuiTimeLineViewGetOffset(timeline, &scroll, NULL))) return 0;
	float x = HEADER + frame * CELL - scroll;
	int visible = x >= HEADER && x < TIMELINE_WIDTH &&
		OK(xuiTimeLineViewHitTest(timeline, x, 8, &hit)) &&
		hit.iType == XUI_TIMELINE_HIT_PLAYHEAD && hit.iFrame == frame && hit.tRect.fX == x;
	printf("  %s: frame=%d, scroll=%.1f, ruler playhead x=%.1f, visible=%d\n",
		key, xuiTimeLineViewGetCurrentFrame(timeline), scroll, x, visible);
	return visible;
}

static int keyboard_playhead(HWND window, xui_context context, xui_widget timeline, const char* scenario)
{
	const int edge = (TIMELINE_WIDTH - HEADER) / CELL;
	int checks = 0, failures = 0;
	float scroll = 0;
	printf("Win32 keyboard playhead (%s):\n", scenario);
	REQUIRE(OK(xuiTimeLineViewSetOffset(timeline, 0, 0)) &&
		OK(xuiTimeLineViewSetCurrentFrame(timeline, 0)) &&
		click(window, context, 0, MAKELPARAM(20 + HEADER, 20 + 8)) &&
		xuiGetFocusWidget(context) == timeline);
	const int selection = xuiTimeLineViewGetSelectionChangeCount(timeline);

	REQUIRE(send_key(window, context, VK_END, 0x14f, 0, 0));
	CHECK(xuiTimeLineViewGetCurrentFrame(timeline) == LAST);
	CHECK(ruler_playhead_visible(timeline, "End", LAST));

	/* Start Home from a known scrolled view even when End failed to reveal. */
	REQUIRE(OK(xuiTimeLineViewSetOffset(timeline, LAST * CELL, 0)) &&
		OK(xuiTimeLineViewGetOffset(timeline, &scroll, NULL)) && scroll > 0);
	REQUIRE(send_key(window, context, VK_HOME, 0x147, 0, 0));
	CHECK(xuiTimeLineViewGetCurrentFrame(timeline) == 0);
	CHECK(ruler_playhead_visible(timeline, "Home", 0));

	REQUIRE(OK(xuiTimeLineViewSetOffset(timeline, 0, 0)) &&
		OK(xuiTimeLineViewSetCurrentFrame(timeline, edge - 1)));
	REQUIRE(send_key(window, context, VK_RIGHT, 0x14d, 0, 0));
	CHECK(xuiTimeLineViewGetCurrentFrame(timeline) == edge);
	CHECK(ruler_playhead_visible(timeline, "Right", edge));

	REQUIRE(OK(xuiTimeLineViewSetOffset(timeline, edge * CELL, 0)));
	REQUIRE(send_key(window, context, VK_LEFT, 0x14b, 0, 0));
	CHECK(xuiTimeLineViewGetCurrentFrame(timeline) == edge - 1);
	CHECK(ruler_playhead_visible(timeline, "Left", edge - 1));
	CHECK(xuiTimeLineViewGetSelectionCount(timeline) == 0 &&
		xuiTimeLineViewGetSelectionChangeCount(timeline) == selection);
	printf("Win32 keyboard playhead (%s): %d/%d assertions passed\n", scenario, checks - failures, checks);
	return failures ? 1 : 0;
cleanup:
	return 2;
}

static int click_first_cell(HWND window, xui_context context, xui_widget timeline)
{
	const LPARAM point = MAKELPARAM(20 + 100 + 5, 20 + 24 + 10);
	return click(window, context, 0, point) && xuiGetFocusWidget(context) == timeline &&
		xuiTimeLineViewGetCurrentFrame(timeline) == 0 && xuiTimeLineViewGetSelectionCount(timeline) == 1 &&
		xuiTimeLineViewIsFrameSelected(timeline, 0, 0);
}

static LPARAM cell_point(xui_widget timeline, int frame)
{
	for (int x = 100; x < 320; ++x) {
		xui_timeline_hit_t hit;
		if (OK(xuiTimeLineViewHitTest(timeline, (float)x, 34, &hit)) &&
			hit.iLayer == 0 && hit.iFrame == frame) return MAKELPARAM(x + 20, 54);
	}
	return 0;
}

static void destroy_on_selection(xui_widget widget, void* user)
{
	++*(int*)user;
	xuiWidgetDestroy(widget);
}

static int accessible_focus(xui_context context, xui_widget timeline)
{
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	int checks = 0, failures = 0;
	const int selected = xuiTimeLineViewGetSelectionCount(timeline);
	const int before = xuiTimeLineViewGetSelectionChangeCount(timeline);
	if (!OK(xuiSetFocusWidget(context, NULL)) ||
		!OK(xuiWidgetSetAccessibleName(timeline, "Audit Timeline")) ||
		!OK(xuiWidgetGetAccessibleNode(timeline, 0, &node))) return 2;
	CHECK(node.sName && strcmp(node.sName, "Audit Timeline") == 0 &&
		(node.iState & XUI_ACCESSIBLE_STATE_FOCUSABLE) && !(node.iState & XUI_ACCESSIBLE_STATE_FOCUSED));
	printf("XUI accessibility boundary: widget-local nodes=%d, root role=%d, actions=%#x, rows=%d, columns=%d\n",
		xuiWidgetGetAccessibleNodeCount(timeline), node.iRole, (unsigned)node.iActions, node.iRowCount, node.iColumnCount);
	CHECK(OK(xuiWidgetPerformAccessibleAction(timeline, node.iId, XUI_ACCESSIBLE_ACTION_FOCUS, NULL)) &&
		xuiGetFocusWidget(context) == timeline && OK(xuiWidgetGetAccessibleNode(timeline, 0, &node)) &&
		(node.iState & XUI_ACCESSIBLE_STATE_FOCUSED));
	CHECK(xuiTimeLineViewGetSelectionCount(timeline) == selected &&
		xuiTimeLineViewGetSelectionChangeCount(timeline) == before);
	printf("XUI accessible focus: %d/%d assertions passed\n", checks - failures, checks);
	return failures ? 1 : 0;
}

static int pointer_selection(HWND window, xui_context context, xui_widget timeline, int* callback_calls)
{
	int checks = 0, failures = 0, status = 2;
	int before, clicks = 0;
	int destroyed = 0;
	LPARAM first, last, penultimate;
	REQUIRE(OK(xuiTimeLineViewSetOffset(timeline, 0, 0)) && click_first_cell(window, context, timeline));
	first = cell_point(timeline, 0);
	REQUIRE(first && OK(xuiTimeLineViewSetFrameClick(timeline, on_click, NULL, &clicks)));
	*callback_calls = 0;
	before = xuiTimeLineViewGetSelectionChangeCount(timeline);
	for (int i = 0; i < 4; ++i) REQUIRE(click(window, context, 0, first));
	printf("Repeated plain clicks (4): callbacks=%d, change-count delta=%d\n", *callback_calls,
		xuiTimeLineViewGetSelectionChangeCount(timeline) - before);
	CHECK(*callback_calls == 0 && xuiTimeLineViewGetSelectionChangeCount(timeline) == before);
	CHECK(clicks == 4 &&
		xuiTimeLineViewGetSelectionCount(timeline) == 1 && xuiTimeLineViewIsFrameSelected(timeline, 0, 0));

	REQUIRE(shift_key(window, context, VK_END, 0x14f, 0));
	last = cell_point(timeline, LAST);
	penultimate = cell_point(timeline, LAST - 1);
	REQUIRE(last && penultimate && xuiTimeLineViewGetSelectionCount(timeline) == LAST + 1);
	*callback_calls = 0;
	before = xuiTimeLineViewGetSelectionChangeCount(timeline);
	clicks = 0;
	for (int i = 0; i < 4; ++i) REQUIRE(click(window, context, MK_SHIFT, last));
	printf("Repeated Shift+clicks (4): cells=%d, callbacks=%d, change-count delta=%d\n",
		xuiTimeLineViewGetSelectionCount(timeline), *callback_calls,
		xuiTimeLineViewGetSelectionChangeCount(timeline) - before);
	CHECK(*callback_calls == 0 && xuiTimeLineViewGetSelectionChangeCount(timeline) == before);
	CHECK(clicks == 4 &&
		xuiTimeLineViewGetSelectionCount(timeline) == LAST + 1 && xuiTimeLineViewIsFrameSelected(timeline, 0, LAST));

	REQUIRE(OK(xuiTimeLineViewSelectFrame(timeline, 0, LAST, 0)) &&
		OK(xuiTimeLineViewSelectFrame(timeline, 1, LAST, 1)));
	*callback_calls = 0;
	REQUIRE(click(window, context, MK_SHIFT, last));
	CHECK(*callback_calls == 1 && xuiTimeLineViewGetSelectionCount(timeline) == LAST + 1 &&
		xuiTimeLineViewIsFrameSelected(timeline, 0, LAST) && !xuiTimeLineViewIsFrameSelected(timeline, 1, LAST));

	*callback_calls = 0;
	REQUIRE(mouse(window, context, WM_LBUTTONDOWN, MK_LBUTTON | MK_SHIFT, last));
	CHECK(GetCapture() == window && xuiGetPointerCapture(context) == timeline);
	/* The final coordinate comes only from WM_LBUTTONUP. */
	REQUIRE(mouse(window, context, WM_LBUTTONUP, MK_SHIFT, penultimate));
	printf("Release-only Shift drag: cells=%d, callbacks=%d\n",
		xuiTimeLineViewGetSelectionCount(timeline), *callback_calls);
	CHECK(*callback_calls == 1 && xuiTimeLineViewGetSelectionCount(timeline) == LAST &&
		xuiTimeLineViewIsFrameSelected(timeline, 0, LAST - 1) && !xuiTimeLineViewIsFrameSelected(timeline, 0, LAST));
	CHECK(GetCapture() == NULL && xuiGetPointerCapture(context) == NULL);

	REQUIRE(mouse(window, context, WM_LBUTTONDOWN, MK_LBUTTON | MK_SHIFT, last));
	REQUIRE(GetCapture() == window && xuiGetPointerCapture(context) == timeline);
	*callback_calls = 0;
	REQUIRE(ReleaseCapture() && pump(context));
	REQUIRE(mouse(window, context, WM_LBUTTONUP, MK_SHIFT, penultimate));
	CHECK(GetCapture() == NULL && xuiGetPointerCapture(context) == NULL);
	CHECK(*callback_calls == 0 && xuiTimeLineViewGetSelectionCount(timeline) == LAST + 1 &&
		xuiTimeLineViewIsFrameSelected(timeline, 0, LAST));

	REQUIRE(OK(xuiTimeLineViewSetSelectionChange(timeline, destroy_on_selection, &destroyed)));
	REQUIRE(mouse(window, context, WM_LBUTTONDOWN, MK_LBUTTON | MK_SHIFT, penultimate));
	/* Win32 owns its button capture until button-up, even when the widget is destroyed. */
	CHECK(destroyed == 1 && xuiWidgetGetChildCount(xuiGetRootWidget(context)) == 0 &&
		xuiGetPointerCapture(context) == NULL);
	REQUIRE(mouse(window, context, WM_LBUTTONUP, MK_SHIFT, last));
	CHECK(GetCapture() == NULL && xuiGetPointerCapture(context) == NULL);
	printf("Win32 pointer selection: %d/%d assertions passed\n", checks - failures, checks);
	status = failures ? 1 : 0;
cleanup:
	if (GetCapture() == window) (void)ReleaseCapture();
	return status;
}

static int keyboard_focus_only(HWND window, xui_context context, xui_widget timeline);

static int run(HWND window, int menu_only, int focus_only)
{
	const xui_timeline_view_desc_t desc = {.iSize=sizeof(desc), .iFrameCount=LAST + 1,
		.fLayerHeaderWidth=HEADER, .fFrameWidth=CELL, .fRowHeight=20, .fRulerHeight=24};
	xui_test_proxy_state_t proxy;
	xui_context context = NULL;
	xui_widget root, timeline;
	int calls = 0, checks = 0, failures = 0, status = 2, before, access_status, playhead_status;
	float scroll;

	xuiTestProxyInit(&proxy);
	REQUIRE(OK(xuiCreate(&context)) && OK(xuiSetProxy(context, &proxy.tProxy)));
	REQUIRE(OK(xuiInputViewport(context, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(context, &root)) &&
		OK(xuiSetRootWidget(context, root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)));
	REQUIRE(OK(xuiTimeLineViewCreate(context, &timeline, &desc)) && OK(xuiWidgetAddChild(root, timeline)) &&
		OK(xuiWidgetSetRect(timeline, (xui_rect_t){20, 20, TIMELINE_WIDTH, 130})) && OK(xuiLayout(context)));
	if (focus_only) {
		status = keyboard_focus_only(window, context, timeline);
		goto cleanup;
	}
	if (menu_only) {
		status = keyboard_context_menu(window, context, timeline);
		goto cleanup;
	}
	playhead_status = keyboard_playhead(window, context, timeline, "new, no layers");
	REQUIRE(playhead_status != 2);
	REQUIRE(OK(xuiTimeLineViewAddLayer(timeline, "Temporary", NULL)) && OK(xuiLayout(context)));
	int control_status = keyboard_playhead(window, context, timeline, "one layer");
	REQUIRE(control_status != 2);
	REQUIRE(OK(xuiTimeLineViewRemoveLayer(timeline, 0)) && OK(xuiLayout(context)));
	int removed_status = keyboard_playhead(window, context, timeline, "after deleting the last layer");
	REQUIRE(removed_status != 2);
	REQUIRE(OK(xuiTimeLineViewSetOffset(timeline, 0, 0)) &&
		OK(xuiTimeLineViewAddLayer(timeline, "First", NULL)) && OK(xuiTimeLineViewAddLayer(timeline, "Second", NULL)) &&
		OK(xuiLayout(context)) && click_first_cell(window, context, timeline));
	REQUIRE(OK(xuiTimeLineViewSetSelectionChange(timeline, on_selection, &calls)));
	before = xuiTimeLineViewGetSelectionChangeCount(timeline);
	REQUIRE(shift_key(window, context, VK_END, 0x14f, 0) && calls == 1 &&
		xuiTimeLineViewGetCurrentFrame(timeline) == LAST && xuiTimeLineViewGetSelectionCount(timeline) == LAST + 1 &&
		xuiTimeLineViewIsFrameSelected(timeline, 0, LAST) &&
		OK(xuiTimeLineViewGetOffset(timeline, &scroll, NULL)) && scroll > 0);
	calls = 0;
	REQUIRE(shift_key(window, context, VK_RIGHT, 0x14d, 3));
	printf("Shift+Right at end: selection=%d, callbacks=%d, change-count delta=%d\n",
		xuiTimeLineViewGetSelectionCount(timeline), calls, xuiTimeLineViewGetSelectionChangeCount(timeline) - before - 1);
	CHECK(xuiTimeLineViewGetCurrentFrame(timeline) == LAST && xuiTimeLineViewGetSelectionCount(timeline) == LAST + 1);
	CHECK(calls == 0 && xuiTimeLineViewGetSelectionChangeCount(timeline) == before + 1);
	calls = 0;
	REQUIRE(shift_key(window, context, VK_LEFT, 0x14b, 0));
	CHECK(calls == 1 && xuiTimeLineViewGetCurrentFrame(timeline) == LAST - 1 &&
		xuiTimeLineViewGetSelectionCount(timeline) == LAST && !xuiTimeLineViewIsFrameSelected(timeline, 0, LAST));

	REQUIRE(OK(xuiTimeLineViewSetOffset(timeline, 0, 0)) && click_first_cell(window, context, timeline) &&
		shift_key(window, context, VK_RIGHT, 0x14d, 0));
	REQUIRE(OK(xuiTimeLineViewSelectFrame(timeline, 0, 1, 0)) && OK(xuiTimeLineViewSelectFrame(timeline, 1, 1, 1)));
	calls = 0;
	REQUIRE(shift_key(window, context, VK_UP, 0x148, 1));
	printf("Shift+Up at first layer: same-size replacement and repeat callbacks=%d\n", calls);
	CHECK(calls == 1 && xuiTimeLineViewGetSelectionCount(timeline) == 2 &&
		xuiTimeLineViewIsFrameSelected(timeline, 0, 0) && xuiTimeLineViewIsFrameSelected(timeline, 0, 1) &&
		!xuiTimeLineViewIsFrameSelected(timeline, 1, 1));
	printf("Win32 keyboard selection: %d/%d assertions passed\n", checks - failures, checks);
	access_status = accessible_focus(context, timeline);
	REQUIRE(access_status != 2);
	status = pointer_selection(window, context, timeline, &calls);
	if (status == 0 && (failures || access_status || playhead_status || control_status || removed_status)) status = 1;
cleanup:
	if (context) xuiDestroy(context);
	return status;
}

static int keyboard_focus_only(HWND window, xui_context context, xui_widget timeline)
{
	int checks = 0, failures = 0, calls = 0;
	float x = -1, y = -1;

	REQUIRE(OK(xuiTimeLineViewAddLayer(timeline, "Track", NULL)) && OK(xuiLayout(context)));
	REQUIRE(OK(xuiTimeLineViewSelectFrame(timeline, 0, 2, 1)) &&
		OK(xuiTimeLineViewSetCurrentFrame(timeline, 70)) && OK(xuiTimeLineViewSetOffset(timeline, 0, 0)) &&
		OK(xuiTimeLineViewSetSelectionChange(timeline, on_selection, &calls)));
	int selection = xuiTimeLineViewGetSelectionChangeCount(timeline);
	int playhead = xuiTimeLineViewGetCurrentFrameChangeCount(timeline);
	REQUIRE(xuiGetFocusWidget(context) == NULL && send_key(window, context, VK_TAB, 0x0f, 0, 0));
	CHECK(xuiGetFocusWidget(context) == timeline);
	CHECK(OK(xuiTimeLineViewGetOffset(timeline, &x, &y)) && x == 0 && y == 0);
	CHECK(xuiTimeLineViewGetCurrentFrame(timeline) == 70 && xuiTimeLineViewGetCurrentFrameChangeCount(timeline) == playhead);
	CHECK(xuiTimeLineViewIsFrameSelected(timeline, 0, 2) && xuiTimeLineViewGetSelectionCount(timeline) == 1 &&
		xuiTimeLineViewGetSelectionChangeCount(timeline) == selection && calls == 0);
	printf("Private HWND Tab: offsets=(%.0f,%.0f), playhead delta=%d, selection delta=%d, callbacks=%d\n",
		x, y, xuiTimeLineViewGetCurrentFrameChangeCount(timeline) - playhead,
		xuiTimeLineViewGetSelectionChangeCount(timeline) - selection, calls);
	REQUIRE(send_key(window, context, VK_RIGHT, 0x14d, 0, 0));
	CHECK(xuiTimeLineViewGetCurrentFrame(timeline) == 71 && xuiTimeLineViewGetCurrentFrameChangeCount(timeline) == playhead + 1);
	CHECK(xuiTimeLineViewGetSelectionChangeCount(timeline) == selection && calls == 0);
	printf("Private HWND focus-only keyboard: %d/%d assertions passed\n", checks - failures, checks);
	return failures != 0;
cleanup:
	return 2;
}

typedef struct native_run { int result, menu_only, focus_only; } native_run;

static int frame(void* user)
{
	native_run* test = user;
	HWND window = xgePlatformNativeHandle();
	if (window && IsWindow(window)) test->result = run(window, test->menu_only, test->focus_only);
	xgeQuit();
	return XGE_OK;
}

int main(int argc, char** argv)
{
	const xge_desc_t desc = {.iWidth=WIDTH, .iHeight=HEIGHT, .iFlags=XGE_INIT_OFFSCREEN,
		.iRunMode=XGE_RUN_GAME_LOOP, .sTitle="TimelineView keyboard and pointer selection test"};
	char name[64];
	native_run test = {.result = 2, .menu_only = argc == 2 && strcmp(argv[1], "--context-menu") == 0,
		.focus_only = argc == 2 && strcmp(argv[1], "--focus-only") == 0};
	if (argc != 1 && !test.menu_only && !test.focus_only) return 2;
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	snprintf(name, sizeof(name), "XUI-TimelineView-Selection-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private desktop unavailable (%lu)\n", GetLastError());
	} else if (xgeInit(&desc) == XGE_OK) {
		if (xgeRun(frame, &test) != XGE_OK) test.result = 2;
		xgeUnit();
		(void)SetThreadDesktop(original);
	}
	if (desktop) CloseDesktop(desktop);
	return test.result;
}
