#include "xge.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>
#include <windows.h>

enum { WIDTH = 420, HEIGHT = 250 };
static int checks, guard_failures, regressions, completed;
#define REPORT(expr, counter) (++checks, (expr) ? 1 : (++counter, \
	fprintf(stderr, "PropertyGrid projection activation line %d: %s\n", __LINE__, #expr), 0))
#define REQUIRE(expr) do { if (!REPORT(expr, guard_failures)) goto done; } while (0)
#define CHECK(expr) (void)REPORT(expr, regressions)
#define OK(expr) ((expr) == XUI_OK)

typedef struct fixture_t {
	HWND window;
	xui_context context;
	xui_widget grid, view, table;
	int text, toggle, other;
	int validates, redirects, redirect_status;
} fixture_t;

static int key(const fixture_t* f, UINT vk)
{
	const LPARAM packet = ((LPARAM)MapVirtualKeyW(vk, MAPVK_VK_TO_VSC) << 16) | 1;
	SendMessageW(f->window, WM_KEYDOWN, vk, packet);
	if (vk == VK_RETURN) SendMessageW(f->window, WM_CHAR, vk, packet);
	SendMessageW(f->window, WM_KEYUP, vk, packet | (LPARAM)0xc0000000u);
	return OK(xuiProxyXgePumpInput(f->context)) && OK(xuiDispatchPendingEvents(f->context));
}

static int add_property(xui_widget grid, int category, const char* name, const char* value, int type)
{
	const xui_property_desc_t desc = {.sId = name, .sName = name, .sValue = value, .iType = type};
	return xuiPropertyGridAddProperty(grid, category, &desc);
}

static int selected_cell(const fixture_t* f, int property, int expected_row)
{
	int row = -1, column = -1;
	return OK(xuiTableViewGetSelectedCell(f->view, &row, &column)) && row == expected_row &&
		column == 1 && xuiPropertyGridGetVisibleProperty(f->grid, row) == property;
}

static int validate(xui_widget grid, int property, const char* id, const char* value, int type, void* user)
{
	fixture_t* f = user;
	(void)grid;
	(void)id;
	(void)type;
	++f->validates;
	return property != f->text || strcmp(value, "invalid draft") != 0;
}

static void redirect_selection(xui_widget grid, int property, const char* id, const char* value, int type, void* user)
{
	fixture_t* f = user;
	(void)id;
	(void)value;
	(void)type;
	if (property == f->toggle) {
		++f->redirects;
		f->redirect_status = xuiPropertyGridSetSelected(grid, f->other);
	}
}

static void run(HWND window)
{
	fixture_t f = {.window = window};
	xui_test_proxy_state_t proxy;
	xui_widget root, editor;
	int before, category, commits, selections, toggles;
	const xui_property_grid_desc_t desc = {.iSize = sizeof(desc), .iEditMode = XUI_TABLE_GRID_EDIT_DISPLAY};
	xuiTestProxyInit(&proxy);
	REQUIRE(IsWindow(window) && OK(xuiCreate(&f.context)) && OK(xuiSetProxy(f.context, &proxy.tProxy)) &&
		OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)));
	REQUIRE(OK(xuiWidgetCreate(f.context, &root)) && OK(xuiSetRootWidget(f.context, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)));
	REQUIRE(OK(xuiPropertyGridCreate(f.context, &f.grid, &desc)) && OK(xuiWidgetAddChild(root, f.grid)) &&
		OK(xuiWidgetSetRect(f.grid, (xui_rect_t){16, 16, 380, 200})));
	before = xuiPropertyGridAddCategory(f.grid, "before", "Before", 1);
	category = xuiPropertyGridAddCategory(f.grid, "main", "Main", 1);
	REQUIRE(before == 0 && category == 1 &&
		add_property(f.grid, before, "Preceding", "untouched", XUI_TABLE_CELL_TYPE_TEXT) == 0);
	f.text = add_property(f.grid, category, "Draft", "original", XUI_TABLE_CELL_TYPE_TEXT);
	f.toggle = add_property(f.grid, category, "Toggle", "false", XUI_TABLE_CELL_TYPE_BOOL);
	f.other = add_property(f.grid, category, "Other", "untouched", XUI_TABLE_CELL_TYPE_TEXT);
	REQUIRE(f.text == 1 && f.toggle == 2 && f.other == 3 && OK(xuiLayout(f.context)));
	f.view = xuiPropertyGridGetTableView(f.grid);
	f.table = xuiPropertyGridGetTableGrid(f.grid);
	REQUIRE(f.view && f.table && OK(xuiPropertyGridSetValidate(f.grid, validate, &f)) &&
		OK(xuiPropertyGridSetSelected(f.grid, f.text)) && OK(xuiSetFocusWidget(f.context, f.view)));
	selections = xuiPropertyGridGetSelectCount(f.grid);
	commits = xuiTableGridGetCommitCount(f.table);
	toggles = xuiPropertyGridGetToggleCount(f.grid);
	REQUIRE(key(&f, VK_RETURN) && xuiPropertyGridIsEditing(f.grid));
	editor = xuiGetFocusWidget(f.context);
	REQUIRE(editor && editor != f.view && OK(xuiInputSetText(editor, "invalid draft")));

	REQUIRE(xuiPropertyGridSetCategoryExpanded(f.grid, category, 0) == XUI_ERROR_INVALID_STATE &&
		xuiPropertyGridGetCategoryExpanded(f.grid, category) && xuiPropertyGridGetToggleCount(f.grid) == toggles);
	REQUIRE(xuiPropertyGridBeginEdit(f.grid, f.toggle) == 0 && xuiPropertyGridIsEditing(f.grid));
	REQUIRE(xuiGetFocusWidget(f.context) == editor && strcmp(xuiInputGetText(editor), "invalid draft") == 0 &&
		xuiPropertyGridGetSelected(f.grid) == f.text && selected_cell(&f, f.text, 3));
	REQUIRE(f.validates == 2 && xuiTableGridGetCommitCount(f.table) == commits &&
		!xuiPropertyGridGetBool(f.grid, f.toggle, 1) && strcmp(xuiPropertyGridGetValue(f.grid, f.text), "original") == 0);

	REQUIRE(OK(xuiInputSetText(editor, "committed draft")) && xuiPropertyGridBeginEdit(f.grid, f.toggle));
	REQUIRE(!xuiPropertyGridIsEditing(f.grid) && xuiGetFocusWidget(f.context) == f.view &&
		xuiTableGridGetCommitCount(f.table) == commits + 2 && f.validates == 4 &&
		xuiPropertyGridGetBool(f.grid, f.toggle, 0) && selected_cell(&f, f.toggle, 4) &&
		strcmp(xuiPropertyGridGetValue(f.grid, f.text), "committed draft") == 0);
	printf("Immediate toggle: selected property=%d, expected=%d (table cell already moved)\n",
		xuiPropertyGridGetSelected(f.grid), f.toggle);
	CHECK(xuiPropertyGridGetSelected(f.grid) == f.toggle);
	REQUIRE(OK(xuiPropertyGridSetCategoryExpanded(f.grid, before, 0)) && OK(xuiLayout(f.context)));
	CHECK(xuiPropertyGridGetSelected(f.grid) == f.toggle && selected_cell(&f, f.toggle, 3));
	REQUIRE(key(&f, VK_RETURN));
	printf("After collapse and HWND Enter: editing=%d, toggle=%d, commits=%d\n",
		xuiPropertyGridIsEditing(f.grid), xuiPropertyGridGetBool(f.grid, f.toggle, 0), xuiTableGridGetCommitCount(f.table));
	CHECK(!xuiPropertyGridIsEditing(f.grid) && xuiGetFocusWidget(f.context) == f.view &&
		!xuiPropertyGridGetBool(f.grid, f.toggle, 1) && xuiTableGridGetCommitCount(f.table) == commits + 3);
	REQUIRE(xuiPropertyGridGetSelectCount(f.grid) == selections && xuiPropertyGridEndEdit(f.grid, 0));

	/* A successful callback can deliberately select another property. */
	REQUIRE(OK(xuiPropertyGridSetSelected(f.grid, f.text)) &&
		OK(xuiPropertyGridSetChange(f.grid, redirect_selection, &f)) &&
		xuiPropertyGridBeginEdit(f.grid, f.toggle));
	REQUIRE(f.redirects == 1 && OK(f.redirect_status) && xuiPropertyGridGetSelected(f.grid) == f.other &&
		selected_cell(&f, f.other, 4) && xuiPropertyGridGetSelectCount(f.grid) == selections);
	REQUIRE(OK(xuiPropertyGridSetCategoryExpanded(f.grid, before, 1)) && OK(xuiLayout(f.context)) &&
		selected_cell(&f, f.other, 5));
	REQUIRE(key(&f, VK_RETURN) && xuiPropertyGridIsEditing(f.grid));
	editor = xuiGetFocusWidget(f.context);
	REQUIRE(editor && editor != f.view && strcmp(xuiInputGetText(editor), "untouched") == 0 &&
		key(&f, VK_ESCAPE) && !xuiPropertyGridIsEditing(f.grid));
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
	snprintf(name, sizeof(name), "XUI-PropertyGrid-Projection-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 1;
	}
	const xge_desc_t desc = {.sTitle = "PropertyGrid projection activation", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("PropertyGrid Win32 projection activation: %d checks, %d setup/guard failures, %d regressions; completed=%d status=%d\n",
		checks, guard_failures, regressions, completed, status);
	return status != XGE_OK || !completed || guard_failures ? 1 : regressions ? 2 : 0;
}
