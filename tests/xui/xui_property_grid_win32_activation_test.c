#include "xge.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>
#include <windows.h>

enum { WIDTH = 420, HEIGHT = 250 };
enum { KEY_PRESS = 1u, KEY_HELD = 0x40000001u, KEY_RELEASE = 0xc0000001u };

static int checks, guard_failures, regressions, completed;
#define REPORT(expr, counter) (++checks, (expr) ? 1 : (++counter, \
	fprintf(stderr, "PropertyGrid activation line %d: %s\n", __LINE__, #expr), 0))
#define REQUIRE(expr) do { if (!REPORT(expr, guard_failures)) goto done; } while (0)
#define CHECK(expr) (void)REPORT(expr, regressions)
#define OK(expr) ((expr) == XUI_OK)

typedef struct fixture_t {
	HWND window;
	xui_context context;
	xui_widget grid, view;
} fixture_t;

static int send_key(const fixture_t* f, UINT vk, unsigned flags)
{
	const UINT scan = vk == VK_DOWN ? 0x150u : MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
	const LPARAM packet = ((LPARAM)scan << 16) | flags;
	SendMessageW(f->window, flags == KEY_RELEASE ? WM_KEYUP : WM_KEYDOWN, vk, packet);
	/* SendMessage bypasses TranslateMessage, including activation's WM_CHAR. */
	if (flags != KEY_RELEASE && (vk == VK_RETURN || vk == VK_SPACE))
		SendMessageW(f->window, WM_CHAR, vk, packet);
	return OK(xuiProxyXgePumpInput(f->context)) && OK(xuiDispatchPendingEvents(f->context));
}

static int add_property(xui_widget grid, int category, const char* name, const char* value, int type)
{
	const xui_property_desc_t desc = {.sId = name, .sName = name, .sValue = value, .iType = type};
	return xuiPropertyGridAddProperty(grid, category, &desc);
}

static int cell_selected(const fixture_t* f, int expected_row, int expected_column)
{
	int row = -1, column = -1;
	return OK(xuiTableViewGetSelectedCell(f->view, &row, &column)) &&
		row == expected_row && column == expected_column;
}

static void run(HWND window)
{
	fixture_t f = {.window = window};
	xui_test_proxy_state_t proxy;
	xui_widget root, table, editor;
	int group, text, boolean, toggles, commits;
	const xui_property_grid_desc_t desc = {.iSize = sizeof(desc),
		.iEditMode = XUI_TABLE_GRID_EDIT_DISPLAY};
	xuiTestProxyInit(&proxy);
	REQUIRE(IsWindow(window) && OK(xuiCreate(&f.context)) && OK(xuiSetProxy(f.context, &proxy.tProxy)) &&
		OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)));
	REQUIRE(OK(xuiWidgetCreate(f.context, &root)) && OK(xuiSetRootWidget(f.context, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)));
	REQUIRE(OK(xuiPropertyGridCreate(f.context, &f.grid, &desc)) && OK(xuiWidgetAddChild(root, f.grid)) &&
		OK(xuiWidgetSetRect(f.grid, (xui_rect_t){16, 16, 380, 200})));
	group = xuiPropertyGridAddCategory(f.grid, "group", "Group", 1);
	text = add_property(f.grid, group, "Text", "original", XUI_TABLE_CELL_TYPE_TEXT);
	boolean = add_property(f.grid, group, "Boolean", "false", XUI_TABLE_CELL_TYPE_BOOL);
	REQUIRE(group == 0 && text == 0 && boolean == 1 && OK(xuiLayout(f.context)));
	f.view = xuiPropertyGridGetTableView(f.grid);
	table = xuiPropertyGridGetTableGrid(f.grid);
	REQUIRE(f.view && table && OK(xuiSetFocusWidget(f.context, f.view)) &&
		OK(xuiTableViewSetSelectedCell(f.view, 0, 0)) && cell_selected(&f, 0, 0));

	const UINT activation[] = {VK_RETURN, VK_SPACE};
	for (int i = 0; i < 2; ++i) {
		unsigned vk = activation[i];
		toggles = xuiPropertyGridGetToggleCount(f.grid);
		REQUIRE(send_key(&f, vk, KEY_PRESS) && xuiPropertyGridGetCategoryExpanded(f.grid, group) == 0 &&
			xuiPropertyGridGetToggleCount(f.grid) == toggles + 1 && cell_selected(&f, 0, 0));
		REQUIRE(send_key(&f, vk, KEY_HELD));
		CHECK(xuiPropertyGridGetCategoryExpanded(f.grid, group) == 0 &&
			xuiPropertyGridGetToggleCount(f.grid) == toggles + 1 && cell_selected(&f, 0, 0));
		REQUIRE(send_key(&f, vk, KEY_HELD) && send_key(&f, vk, KEY_RELEASE));
		CHECK(xuiPropertyGridGetCategoryExpanded(f.grid, group) == 0 &&
			xuiPropertyGridGetToggleCount(f.grid) == toggles + 1);
		toggles = xuiPropertyGridGetToggleCount(f.grid);
		REQUIRE(send_key(&f, vk, KEY_PRESS) && send_key(&f, vk, KEY_RELEASE) &&
			xuiPropertyGridGetCategoryExpanded(f.grid, group) == 1 &&
			xuiPropertyGridGetToggleCount(f.grid) == toggles + 1);
	}

	/* The category intercepts Down, but ordinary arrow-key repeats must still work. */
	REQUIRE(send_key(&f, VK_DOWN, KEY_PRESS) && xuiPropertyGridGetSelected(f.grid) == text && cell_selected(&f, 1, 1));
	REQUIRE(send_key(&f, VK_DOWN, KEY_HELD) && xuiPropertyGridGetSelected(f.grid) == boolean &&
		cell_selected(&f, 2, 1) && send_key(&f, VK_DOWN, KEY_RELEASE));
	commits = xuiTableGridGetCommitCount(table);
	REQUIRE(send_key(&f, VK_SPACE, KEY_PRESS) && !xuiPropertyGridIsEditing(f.grid) &&
		strcmp(xuiPropertyGridGetValue(f.grid, boolean), "true") == 0 && xuiTableGridGetCommitCount(table) == commits + 1);
	REQUIRE(send_key(&f, VK_SPACE, KEY_HELD));
	CHECK(strcmp(xuiPropertyGridGetValue(f.grid, boolean), "true") == 0 &&
		xuiTableGridGetCommitCount(table) == commits + 1);
	REQUIRE(send_key(&f, VK_SPACE, KEY_RELEASE));

	REQUIRE(OK(xuiPropertyGridSetSelected(f.grid, text)) && send_key(&f, VK_RETURN, KEY_PRESS) &&
		xuiPropertyGridIsEditing(f.grid) && send_key(&f, VK_RETURN, KEY_RELEASE));
	editor = xuiGetFocusWidget(f.context);
	REQUIRE(editor && editor != f.view && OK(xuiInputSetText(editor, "saved")) &&
		OK(xuiInputSetSelection(editor, 5, 5)));
	/* Space repeats still type normally once a text editor owns focus. */
	REQUIRE(send_key(&f, VK_SPACE, KEY_PRESS) && send_key(&f, VK_SPACE, KEY_HELD) && send_key(&f, VK_SPACE, KEY_RELEASE));
	REQUIRE(!strcmp(xuiInputGetText(editor), "saved  "));
	commits = xuiTableGridGetCommitCount(table);
	REQUIRE(send_key(&f, VK_RETURN, KEY_PRESS) && !xuiPropertyGridIsEditing(f.grid) &&
		xuiGetFocusWidget(f.context) == f.view && !strcmp(xuiPropertyGridGetValue(f.grid, text), "saved  ") &&
		xuiTableGridGetCommitCount(table) == commits + 1);
	REQUIRE(send_key(&f, VK_RETURN, KEY_HELD));
	CHECK(!xuiPropertyGridIsEditing(f.grid) && xuiGetFocusWidget(f.context) == f.view &&
		xuiTableGridGetCommitCount(table) == commits + 1);
	REQUIRE(send_key(&f, VK_RETURN, KEY_RELEASE));
	/* Reset the old DLL's unintended editor so both versions finish the same checks. */
	REQUIRE(xuiPropertyGridEndEdit(f.grid, 0));
	REQUIRE(send_key(&f, VK_RETURN, KEY_PRESS) && xuiPropertyGridIsEditing(f.grid) &&
		send_key(&f, VK_RETURN, KEY_RELEASE) && send_key(&f, VK_ESCAPE, KEY_PRESS) &&
		send_key(&f, VK_ESCAPE, KEY_RELEASE) && !xuiPropertyGridIsEditing(f.grid) &&
		xuiTableGridGetCommitCount(table) == commits + 1);
	completed = 1;
done:
	if (f.context) xuiDestroy(f.context);
}

static int frame(void* user)
{
	(void)user;
	run((HWND)xgePlatformNativeHandle());
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	char name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	snprintf(name, sizeof(name), "XUI-PropertyGrid-Activation-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 1;
	}
	const xge_desc_t desc = {.sTitle = "PropertyGrid activation", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("PropertyGrid Win32 activation: %d checks, %d setup/guard failures, %d regressions; completed=%d status=%d\n",
		checks, guard_failures, regressions, completed, status);
	return status != XGE_OK || !completed || guard_failures ? 1 : regressions ? 2 : 0;
}
