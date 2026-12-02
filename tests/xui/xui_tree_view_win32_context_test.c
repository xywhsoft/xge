#include "xge.h"
#include "xui.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

enum { WIDTH = 320, HEIGHT = 280, COUNT = 18, FIRST = 100, FOCUSED = 102, LAST = FIRST + COUNT - 1 };

typedef struct fixture_t {
	HWND window;
	xui_context context;
	xui_widget tree;
	int ids[COUNT];
	int calls, id, index;
	int select_calls, reorder_on_select, refresh_status;
	float x, y;
} fixture_t;

static int ran, failures, behavior_failures;

#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr) ((expr) ? 1 : (++failures, fprintf(stderr, "TreeView context line %d: %s\n", __LINE__, #expr), 0))
#define REQUIRE(expr) do { if (!CHECK(expr)) goto cleanup; } while (0)

static int get_count(xui_widget tree, void* user)
{
	(void)tree;
	(void)user;
	return COUNT;
}

static int get_node(xui_widget tree, int index, xui_tree_view_node_t* node, void* user)
{
	(void)tree;
	const int id = ((fixture_t*)user)->ids[index];
	*node = (xui_tree_view_node_t){.iId = id, .iParent = -1, .sText = "Tree row",
		.bEnabled = 1, .bCheckReserved = id == FOCUSED};
	return XUI_OK;
}

static int on_context(xui_widget tree, int id, int index, float x, float y, void* user)
{
	(void)tree;
	fixture_t* f = user;
	++f->calls;
	f->id = id;
	f->index = index;
	f->x = x;
	f->y = y;
	return XUI_EVENT_DISPATCH_STOP;
}

static void on_select(xui_widget tree, int id, void* user)
{
	fixture_t* f = user;
	++f->select_calls;
	if (f->reorder_on_select && id == FIRST) {
		f->reorder_on_select = 0;
		f->ids[0] = f->ids[1];
		f->ids[1] = id;
		f->refresh_status = xuiTreeViewRefreshAdapter(tree);
	}
}

static int pump(const fixture_t* f)
{
	return OK(xuiProxyXgePumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(f->context));
}

static int key(const fixture_t* f, UINT vk, unsigned scan)
{
	const LPARAM data = (LPARAM)((scan << 16) | 1u);
	SendMessageW(f->window, WM_KEYDOWN, vk, data);
	SendMessageW(f->window, WM_KEYUP, vk, data | 0xc0000000u);
	return pump(f);
}

static int mouse(const fixture_t* f, UINT message, WPARAM buttons, POINT at)
{
	SendMessageW(f->window, message, buttons, MAKELPARAM(at.x, at.y));
	return pump(f);
}

static POINT item_point(const fixture_t* f, int index, int x, int y)
{
	const xui_rect_t world = xuiWidgetGetWorldRect(f->tree);
	const xui_rect_t row = xuiTreeViewGetItemRect(f->tree, index);
	return (POINT){world.fX + row.fX + x, world.fY + row.fY + y};
}

static int scroll_wheel(const fixture_t* f, int delta)
{
	const xui_rect_t world = xuiWidgetGetWorldRect(f->tree);
	POINT at = {world.fX + 70, world.fY + 35};
	return mouse(f, WM_MOUSEMOVE, 0, at) && ClientToScreen(f->window, &at) &&
		mouse(f, WM_MOUSEWHEEL, MAKEWPARAM(0, delta), at);
}

static void keyboard_menu(fixture_t* f, const char* label, int id, int hidden_side)
{
	const int index = xuiTreeViewGetVisibleIndexOfId(f->tree, id);
	const xui_rect_t view = xuiTreeViewGetViewportRect(f->tree);
	const xui_rect_t before = xuiTreeViewGetItemRect(f->tree, index);
	const float offset = xuiTreeViewGetScroll(f->tree);
	const int selection = xuiTreeViewGetSelected(f->tree);
	const int notices = xuiTreeViewGetSelectCount(f->tree);
	const int select_calls = f->select_calls;
	const xui_rect_t world = xuiWidgetGetWorldRect(f->tree);
	if (!CHECK(index >= 0 && xuiTreeViewGetFocusIndex(f->tree) == index &&
		(hidden_side < 0 ? before.fY + before.fH <= view.fY :
		 hidden_side > 0 ? before.fY >= view.fY + view.fH :
		 before.fY >= view.fY && before.fY + before.fH <= view.fY + view.fH))) return;
	f->calls = 0;
	if (!CHECK(key(f, VK_APPS, 0x15d))) return;
	const xui_rect_t after = xuiTreeViewGetItemRect(f->tree, index);
	const float expected_x = world.fX + after.fX, expected_y = world.fY + after.fY + after.fH;
	printf("%s: row=%d index=%d y=%d->%d scroll=%g->%g anchor=(%g,%g) expected=(%g,%g) selection=%d->%d callbacks=%d\n",
		label, f->id, f->index, before.fY, after.fY, offset, xuiTreeViewGetScroll(f->tree),
		f->x, f->y, expected_x, expected_y, selection, xuiTreeViewGetSelected(f->tree), f->select_calls - select_calls);
	if (!CHECK(f->calls == 1 && f->id == id && f->index == index &&
		xuiTreeViewGetFocusIndex(f->tree) == index && xuiGetFocusWidget(f->context) == f->tree &&
		after.fY >= view.fY && after.fY + after.fH <= view.fY + view.fH &&
		((xuiTreeViewGetScroll(f->tree) != offset) == (hidden_side != 0)))) return;
	if (f->x != expected_x || f->y != expected_y) {
		++behavior_failures;
		printf("FAIL %s: keyboard anchor did not follow the row after reveal\n", label);
	}
	if (xuiTreeViewGetSelected(f->tree) != selection || xuiTreeViewGetSelectCount(f->tree) != notices ||
		f->select_calls != select_calls) {
		++behavior_failures;
		printf("FAIL %s: keyboard menu changed selection or notified onSelect\n", label);
	}
}

static void run(HWND window)
{
	fixture_t f = {.window = window};
	xui_widget root = NULL;
	for (int i = 0; i < COUNT; ++i) f.ids[i] = FIRST + i;
	REQUIRE(OK(xuiCreate(&f.context)) && OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) &&
		OK(xuiWidgetCreate(f.context, &root)) && OK(xuiSetRootWidget(f.context, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) && OK(xuiTreeViewCreate(f.context, &f.tree, NULL)) &&
		OK(xuiWidgetAddChild(root, f.tree)) && OK(xuiWidgetSetRect(f.tree, (xui_rect_t){37, 86, 160, 73})) &&
		OK(xuiTreeViewSetMetrics(f.tree, 20, 18, 8, 1)) && OK(xuiTreeViewSetAdapter(f.tree, get_count, get_node, &f)) &&
		OK(xuiTreeViewSetContextMenu(f.tree, on_context, &f)) && OK(xuiTreeViewSetSelect(f.tree, on_select, &f)) &&
		OK(xuiLayout(f.context)) &&
		OK(xuiSetFocusWidget(f.context, f.tree)) && pump(&f));
	ran = 1;

	REQUIRE(key(&f, VK_HOME, 0x147));
	keyboard_menu(&f, "visible", FIRST, 0);
	REQUIRE(scroll_wheel(&f, -WHEEL_DELTA) && scroll_wheel(&f, -WHEEL_DELTA));
	keyboard_menu(&f, "wheel-above", FIRST, -1);
	REQUIRE(key(&f, VK_END, 0x14f) && scroll_wheel(&f, WHEEL_DELTA) && scroll_wheel(&f, WHEEL_DELTA));
	keyboard_menu(&f, "wheel-below", LAST, 1);

	REQUIRE(key(&f, VK_HOME, 0x147));
	const int focus_index = xuiTreeViewGetVisibleIndexOfId(f.tree, FOCUSED);
	const POINT checkbox = item_point(&f, focus_index, 30, 10);
	REQUIRE(mouse(&f, WM_LBUTTONDOWN, MK_LBUTTON, checkbox) && mouse(&f, WM_LBUTTONUP, 0, checkbox) &&
		xuiTreeViewGetNodeChecked(f.tree, FOCUSED) && xuiTreeViewGetFocusIndex(f.tree) == focus_index &&
		xuiTreeViewGetSelected(f.tree) == FIRST);
	memmove(f.ids + focus_index, f.ids + focus_index + 1, (COUNT - focus_index - 1) * sizeof(f.ids[0]));
	f.ids[COUNT - 1] = FOCUSED;
	const float before_refresh = xuiTreeViewGetScroll(f.tree);
	REQUIRE(OK(xuiTreeViewRefreshAdapter(f.tree)) && OK(xuiLayout(f.context)) &&
		xuiTreeViewGetScroll(f.tree) == before_refresh && xuiTreeViewGetSelected(f.tree) == FIRST);
	keyboard_menu(&f, "adapter-reorder", FOCUSED, 1);

	/* Selection scrolls the partial row; its callback then moves the clicked ID. */
	REQUIRE(OK(xuiTreeViewSetSelected(f.tree, FOCUSED)) && OK(xuiTreeViewSetScroll(f.tree, 9.0f)));
	const POINT click = item_point(&f, 0, 70, 14);
	const int notices = xuiTreeViewGetSelectCount(f.tree);
	const int select_calls = f.select_calls;
	f.reorder_on_select = 1;
	f.calls = 0;
	REQUIRE(mouse(&f, WM_RBUTTONDOWN, MK_RBUTTON, click) && mouse(&f, WM_RBUTTONUP, 0, click));
	printf("mouse: row=%d index=%d anchor=(%g,%g) click=(%ld,%ld) scroll=%g\n",
		f.id, f.index, f.x, f.y, click.x, click.y, xuiTreeViewGetScroll(f.tree));
	CHECK(!f.reorder_on_select && OK(f.refresh_status) && f.select_calls == select_calls + 1 &&
		f.calls == 1 && f.id == FIRST && f.index == 1 && f.x == click.x && f.y == click.y &&
		xuiTreeViewGetSelected(f.tree) == FIRST && xuiTreeViewGetSelectCount(f.tree) == notices + 1 &&
		xuiTreeViewGetScroll(f.tree) == 0.0f);

	const xui_rect_t world = xuiWidgetGetWorldRect(f.tree);
	f.calls = 0;
	REQUIRE(OK(xuiTreeViewSetSelected(f.tree, -1)) && key(&f, VK_APPS, 0x15d));
	printf("no row: row=%d anchor=(%g,%g)\n", f.id, f.x, f.y);
	CHECK(f.calls == 1 && f.id == -1 && f.index == -1 && f.x == world.fX && f.y == world.fY + world.fH);
cleanup:
	if (f.context) CHECK(OK(xuiDestroyChecked(f.context)));
}

static int frame(void* user)
{
	(void)user;
	HWND window = (HWND)xgePlatformNativeHandle();
	if (CHECK(window && IsWindow(window))) {
		ShowWindow(window, SW_HIDE);
		run(window);
	}
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	char name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	snprintf(name, sizeof(name), "XUI-TreeView-Context-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	const xge_desc_t desc = {.iWidth = WIDTH, .iHeight = HEIGHT, .iFlags = XGE_INIT_OFFSCREEN,
		.iRunMode = XGE_RUN_GAME_LOOP, .sTitle = "TreeView context test"};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("TreeView context: behavior failures=%d other failures=%d ran=%d status=%d\n",
		behavior_failures, failures, ran, status);
	return status != XGE_OK || !ran || failures ? 2 : behavior_failures != 0;
}
