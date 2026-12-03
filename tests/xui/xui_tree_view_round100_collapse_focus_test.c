#include "xge.h"
#include "xui.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>

enum { WIDTH = 320, HEIGHT = 220, SELECTED = 101, BRANCH = 203, CHILD = 307, TAIL = 409 };

typedef struct {
	HWND window;
	xui_context context;
	xui_widget tree;
	int select_calls;
} fixture_t;

static int ran, setup_failures, behavior_failures;

#define OK(expr) ((expr) == XUI_OK)
#define REQUIRE(expr) do { if (!(expr)) { \
	++setup_failures; fprintf(stderr, "%s setup line %d: %s\n", label, __LINE__, #expr); goto cleanup; \
} } while (0)

static void expect(const char* label, const char* message, int passed)
{
	if (!passed) {
		++behavior_failures;
		printf("FAIL %s: %s\n", label, message);
	}
}

static void on_select(xui_widget tree, int id, void* user)
{
	(void)tree;
	(void)id;
	++((fixture_t*)user)->select_calls;
}

static int pump(const fixture_t* f)
{
	return OK(xuiProxyXgePumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(f->context));
}

static int click_row(const fixture_t* f, int id, int local_x)
{
	const int index = xuiTreeViewGetVisibleIndexOfId(f->tree, id);
	if (index < 0) return 0;
	const xui_rect_t world = xuiWidgetGetWorldRect(f->tree);
	const xui_rect_t row = xuiTreeViewGetItemRect(f->tree, index);
	const LPARAM position = MAKELPARAM(world.fX + row.fX + local_x, world.fY + row.fY + row.fH / 2);
	SendMessageW(f->window, WM_LBUTTONDOWN, MK_LBUTTON, position);
	if (!pump(f)) return 0;
	SendMessageW(f->window, WM_LBUTTONUP, 0, position);
	return pump(f);
}

static int key(const fixture_t* f, UINT vk, unsigned scan)
{
	const LPARAM data = (LPARAM)((scan << 16) | 1u);
	SendMessageW(f->window, WM_KEYDOWN, vk, data);
	SendMessageW(f->window, WM_KEYUP, vk, data | 0xc0000000u);
	return pump(f);
}

static int read_row(xui_widget tree, int id, xui_accessible_node_t* node)
{
	const int index = xuiTreeViewFindNode(tree, id);
	*node = (xui_accessible_node_t){.iSize = sizeof(*node)};
	return index >= 0 && OK(xuiWidgetGetAccessibleNode(tree, index + 1, node));
}

static int focused_id(xui_widget tree)
{
	return xuiTreeViewGetVisibleNodeId(tree, xuiTreeViewGetFocusIndex(tree));
}

static void run_case(HWND window, const char* label, int selected, int focus, int branch_enabled)
{
	fixture_t f = {.window = window};
	xui_widget root = NULL;
	xui_accessible_node_t before, after, hidden;
	const int target = focus == TAIL ? TAIL : branch_enabled ? BRANCH : selected;
	const xui_tree_view_node_t nodes[] = {
		{.iId = SELECTED, .iParent = -1, .sText = "Unrelated selection", .bEnabled = 1, .bCheckReserved = 1},
		{.iId = BRANCH, .iParent = -1, .sText = "Branch", .bEnabled = branch_enabled,
			.bCheckReserved = 1, .bHasChildren = 1, .bExpanded = 1},
		{.iId = CHILD, .iParent = BRANCH, .sText = "Child", .bEnabled = 1, .bCheckReserved = 1},
		{.iId = TAIL, .iParent = -1, .sText = "Following row", .bEnabled = 1, .bCheckReserved = 1},
	};
	REQUIRE(OK(xuiCreate(&f.context)) && OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) &&
		OK(xuiWidgetCreate(f.context, &root)) && OK(xuiSetRootWidget(f.context, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) && OK(xuiTreeViewCreate(f.context, &f.tree, NULL)) &&
		OK(xuiWidgetAddChild(root, f.tree)) && OK(xuiWidgetSetRect(f.tree, (xui_rect_t){25, 31, 240, 125})) &&
		OK(xuiTreeViewSetMetrics(f.tree, 20, 18, 8, 1)) &&
		OK(xuiTreeViewSetNodes(f.tree, nodes, sizeof(nodes) / sizeof(nodes[0]))) &&
		OK(xuiTreeViewSetSelect(f.tree, on_select, &f)) && OK(xuiLayout(f.context)) && pump(&f));
	REQUIRE(selected < 0 || click_row(&f, selected, 130));
	/* With the test metrics above, the root and child checkbox centers are 33 and 51. */
	REQUIRE(click_row(&f, focus, focus == CHILD ? 51 : 33) &&
		xuiGetFocusWidget(f.context) == f.tree && focused_id(f.tree) == focus &&
		xuiTreeViewGetSelected(f.tree) == selected && xuiTreeViewGetNodeChecked(f.tree, focus) &&
		f.select_calls == (selected >= 0) && read_row(f.tree, target, &before));
	const int notices = xuiTreeViewGetSelectCount(f.tree);
	const int calls = f.select_calls;
	const int tail_index = xuiTreeViewGetVisibleIndexOfId(f.tree, TAIL);
	REQUIRE(OK(xuiTreeViewSetNodeExpanded(f.tree, BRANCH, 0)) && OK(xuiLayout(f.context)) && pump(&f) &&
		read_row(f.tree, target, &after) && read_row(f.tree, CHILD, &hidden));
	const int actual_focus = focused_id(f.tree);
	const int selection_after_collapse = xuiTreeViewGetSelected(f.tree);
	const int expected_target_check = target == TAIL ? 0 : 1;
	const int child_check = xuiTreeViewGetNodeChecked(f.tree, CHILD);
	const int target_checked_before = xuiTreeViewGetNodeChecked(f.tree, target);
	printf("%s: selection=%d focus=%d->%d expected=%d tail-index=%d->%d\n", label,
		selection_after_collapse, focus, actual_focus, target, tail_index,
		xuiTreeViewGetVisibleIndexOfId(f.tree, TAIL));
	expect(label, "collapse did not move focus to the expected row", actual_focus == target &&
		(after.iState & XUI_ACCESSIBLE_STATE_FOCUSED) && before.iId == after.iId);
	expect(label, "collapse did not hide only the child", xuiTreeViewGetVisibleCount(f.tree) == 3 &&
		xuiTreeViewGetVisibleIndexOfId(f.tree, CHILD) == -1 &&
		xuiTreeViewGetVisibleIndexOfId(f.tree, TAIL) == tail_index - 1 &&
		(hidden.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) && !(hidden.iState & XUI_ACCESSIBLE_STATE_FOCUSED));
	REQUIRE(key(&f, VK_SPACE, 0x39));
	printf("%s: Space branch=%d selected-row=%d child=%d tail=%d\n", label,
		xuiTreeViewGetNodeChecked(f.tree, BRANCH), xuiTreeViewGetNodeChecked(f.tree, SELECTED),
		xuiTreeViewGetNodeChecked(f.tree, CHILD), xuiTreeViewGetNodeChecked(f.tree, TAIL));
	expect(label, "Space did not toggle just the expected checkbox",
		xuiTreeViewGetNodeChecked(f.tree, target) == expected_target_check &&
		xuiTreeViewGetNodeChecked(f.tree, target) != target_checked_before &&
		xuiTreeViewGetNodeChecked(f.tree, SELECTED) == (target == SELECTED) &&
		xuiTreeViewGetNodeChecked(f.tree, BRANCH) == (target == BRANCH) &&
		xuiTreeViewGetNodeChecked(f.tree, CHILD) == child_check && !xuiTreeViewGetNodeChecked(f.tree, TAIL));
	if (target == BRANCH) {
		REQUIRE(key(&f, VK_RIGHT, 0x14d));
		expect(label, "Right did not reopen the focused branch", xuiTreeViewGetNodeExpanded(f.tree, BRANCH) &&
			xuiTreeViewGetVisibleIndexOfId(f.tree, CHILD) >= 0 && focused_id(f.tree) == BRANCH);
	}
	expect(label, "focus changes modified selection or notified onSelect", selection_after_collapse == selected &&
		xuiTreeViewGetSelected(f.tree) == selected && xuiTreeViewGetSelectCount(f.tree) == notices && f.select_calls == calls);
cleanup:
	if (f.context && !OK(xuiDestroyChecked(f.context))) ++setup_failures;
}

static int frame(void* user)
{
	(void)user;
	HWND window = (HWND)xgePlatformNativeHandle();
	if (window && IsWindow(window)) {
		ShowWindow(window, SW_HIDE);
		ran = 1;
		run_case(window, "unrelated-selection", SELECTED, CHILD, 1);
		run_case(window, "no-selection", -1, CHILD, 1);
		run_case(window, "surviving-focus", SELECTED, TAIL, 1);
		run_case(window, "disabled-branch", SELECTED, CHILD, 0);
	}
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	char name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	snprintf(name, sizeof(name), "XUI-TreeView-Collapse-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	const xge_desc_t desc = {.iWidth = WIDTH, .iHeight = HEIGHT, .iFlags = XGE_INIT_OFFSCREEN,
		.iRunMode = XGE_RUN_GAME_LOOP, .sTitle = "TreeView collapse focus test"};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("TreeView collapse: behavior failures=%d setup failures=%d ran=%d status=%d\n",
		behavior_failures, setup_failures, ran, status);
	return status != XGE_OK || !ran || setup_failures ? 2 : behavior_failures != 0;
}
