/* Native XGE keyboard messages and a system UIA client on a separate thread. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <uiautomation.h>
#include "xge.h"
#include "xui.h"

#include <stdio.h>
#include <wchar.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "TableView mode line %d: %s\n", __LINE__, #c); ExitProcess(1); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr, "TableView mode line %d: %08lx: %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(1); } } while (0)
#define OK(c) CHECK((c) == XUI_OK)

enum { WIDTH = 330, HEIGHT = 180, ROWS = 3 };
enum { HIDDEN, FIRST, SECOND, COLUMNS };
enum { SET_ROW = WM_APP + 1, SET_CELL_MODE, PRESS_KEY, GET_STATE };

typedef struct state_t {
	int row, column, calls, last_row, last_column, last_mode;
	float offset_x;
} state_t;

static xui_context ui;
static xui_widget table;
static WNDPROC xge_window_proc;
static state_t state;
static int result = 1;
static const xui_table_view_column_t columns[COLUMNS] = {
	{.sTitle = "Hidden", .fWidth = 70, .bVisibleSet = 1},
	{.sTitle = "First", .fWidth = 100},
	{.sTitle = "Second", .fWidth = 100},
};
static const char* const names[ROWS][COLUMNS] = {
	{"Hidden 0", "First 0", "Second 0"},
	{"Hidden 1", "First 1", "Second 1"},
	{"Hidden 2", "First 2", "Second 2"},
};

static int row_count(xui_widget widget, void* user)
{
	return ROWS;
}

static int get_cell(xui_widget widget, int row, int column, xui_table_view_cell_t* cell, void* user)
{
	CHECK(row >= 0 && row < ROWS && column >= 0 && column < COLUMNS);
	cell->sText = names[row][column];
	cell->bDisabled = (row >= 1 && column == FIRST) || (row == 2 && column == SECOND);
	return XUI_OK;
}

static void on_select(xui_widget widget, int row, int column, int mode, void* user)
{
	CHECK(widget == table);
	++state.calls;
	state.last_row = row;
	state.last_column = column;
	state.last_mode = mode;
}

static void pump_input(void)
{
	OK(xuiPumpInput(ui));
	OK(xuiDispatchPendingEvents(ui));
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	switch (message) {
	case SET_ROW:
		OK(xuiTableViewSetSelectedRow(table, (int)wp));
		OK(xuiSetFocusWidget(ui, table));
		OK(xuiTableViewSetOffset(table, wp == 0 ? 35 : 0, 0));
		return 0;
	case SET_CELL_MODE:
		OK(xuiTableViewSetSelectionMode(table, XUI_TABLE_VIEW_SELECTION_CELL));
		return 0;
	case PRESS_KEY: {
		LPARAM data = 1 | (lp << 16);
		SendMessageW(window, WM_KEYDOWN, wp, data);
		pump_input();
		SendMessageW(window, WM_KEYUP, wp, data | 0xc0000000u);
		pump_input();
		return 0;
	}
	case GET_STATE:
		CHECK(xuiGetFocusWidget(ui) == table);
		OK(xuiTableViewGetSelectedCell(table, &state.row, &state.column));
		OK(xuiTableViewGetOffset(table, &state.offset_x, NULL));
		*(state_t*)lp = state;
		return 0;
	}
	return CallWindowProcW(xge_window_proc, window, message, wp, lp);
}

static state_t read_state(HWND window)
{
	state_t snapshot;
	SendMessageW(window, GET_STATE, 0, (LPARAM)&snapshot);
	return snapshot;
}

static IUIAutomationElement* find_table(IUIAutomation* client, HWND window)
{
	IUIAutomationElement *host = NULL, *view = NULL;
	IUIAutomationCondition* condition = NULL;
	VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(L"Selection mode table")};
	CHECK(value.bstrVal);
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	CHECK(host);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, condition, &view));
	IUIAutomationCondition_Release(condition);
	IUIAutomationElement_Release(host);
	CHECK(view);
	return view;
}

static int check_native_selection(IUIAutomation* client, IUIAutomationSelectionPattern* selection,
	IUIAutomationElement* expected)
{
	IUIAutomationElementArray* items = NULL;
	IUIAutomationElement* item = NULL;
	BOOL same = FALSE;
	int count;
	HR(IUIAutomationSelectionPattern_GetCurrentSelection(selection, &items));
	CHECK(items);
	HR(IUIAutomationElementArray_get_Length(items, &count));
	if (count == 1 && expected) {
		HR(IUIAutomationElementArray_GetElement(items, 0, &item));
		HR(IUIAutomation_CompareElements(client, item, expected, &same));
		IUIAutomationElement_Release(item);
	}
	IUIAutomationElementArray_Release(items);
	printf("  UIA selection count=%d expected element=%d\n", count, !!same);
	return expected ? !!same : count == 0;
}

static DWORD WINAPI client_thread(void* user)
{
	HWND window = user;
	IUIAutomation* client = NULL;
	IUIAutomationElement* view;
	IUIAutomationGridPattern* grid = NULL;
	IUIAutomationSelectionPattern* selection = NULL;
	int failed = 0;

	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	view = find_table(client, window);
	HR(IUIAutomationElement_GetCurrentPattern(view, UIA_GridPatternId, (IUnknown**)&grid));
	HR(IUIAutomationElement_GetCurrentPattern(view, UIA_SelectionPatternId, (IUnknown**)&selection));
	CHECK(grid && selection);
	for (int row = 0; row < ROWS; ++row) {
		int column = row == 0 ? FIRST : row == 1 ? SECOND : -1;
		IUIAutomationElement *anchor = NULL, *target = NULL;
		BOOL anchor_focused, target_focused = FALSE;
		SendMessageW(window, SET_ROW, row, 0);
		state_t before = read_state(window);
		CHECK(before.row == row && before.column == -1);
		CHECK(row != 0 || before.offset_x > 0);
		HR(IUIAutomationGridPattern_GetItem(grid, row, FIRST, &anchor));
		CHECK(anchor);
		HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(anchor, &anchor_focused));
		CHECK(anchor_focused);
		if (column >= 0) {
			BSTR name = NULL;
			HR(IUIAutomationGridPattern_GetItem(grid, row, column, &target));
			CHECK(target);
			HR(IUIAutomationElement_get_CurrentName(target, &name));
			CHECK(name && !wcscmp(name, row == 0 ? L"First 0" : L"Second 1"));
			SysFreeString(name);
		}

		SendMessageW(window, SET_CELL_MODE, 0, 0);
		state_t switched = read_state(window);
		CHECK(switched.calls == before.calls);
		HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(anchor, &anchor_focused));
		if (target) HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(target, &target_focused));
		int native_selection = check_native_selection(client, selection, target);
		SendMessageW(window, PRESS_KEY, VK_RETURN, 0x1c);
		state_t activated = read_state(window);
		printf("row %d: mode switch selected=%d,%d UIA focus(anchor/target)=%d/%d Enter delta=%d target=%d,%d mode=%d offset=%g->%g\n",
			row, switched.row, switched.column, !!anchor_focused, !!target_focused,
			activated.calls - switched.calls, activated.last_row, activated.last_column, activated.last_mode,
			before.offset_x, switched.offset_x);
		int matched = switched.row == (target ? row : -1) && switched.column == column &&
			native_selection && !!anchor_focused == (row == 0) &&
			(target ? target_focused && activated.calls == switched.calls + 1 &&
			 activated.last_row == row && activated.last_column == column &&
			 activated.last_mode == XUI_TABLE_VIEW_SELECTION_CELL : activated.calls == switched.calls);
		if (row == 0) {
			SendMessageW(window, PRESS_KEY, VK_RIGHT, 0x14d);
			state_t moved = read_state(window);
			matched &= switched.offset_x == 0 && moved.row == row && moved.column == SECOND &&
				moved.calls == activated.calls + 1 && moved.last_mode == XUI_TABLE_VIEW_SELECTION_CELL;
		}
		printf("%s row-to-cell-%d\n", matched ? "PASS" : "FAIL", row);
		failed |= !matched;
		if (target) IUIAutomationElement_Release(target);
		IUIAutomationElement_Release(anchor);
	}
	IUIAutomationSelectionPattern_Release(selection);
	IUIAutomationGridPattern_Release(grid);
	IUIAutomationElement_Release(view);
	IUIAutomation_Release(client);
	CoUninitialize();
	return failed ? 2 : 0;
}

static int frame(void* user)
{
	HWND window = (HWND)xgePlatformNativeHandle();
	xui_widget root;
	const xui_table_view_desc_t desc = {.iSize = sizeof(desc), .arrColumns = columns,
		.iColumnCount = COLUMNS, .fDefaultRowHeight = 24, .fHeaderHeight = 24,
		.iSelectionMode = XUI_TABLE_VIEW_SELECTION_ROW, .iSelectedRow = -1, .iSelectedColumn = -1};
	CHECK(window && IsWindow(window));
	ShowWindow(window, SW_HIDE);
	SetFocus(window);
	CHECK(GetFocus() == window);
	OK(xuiCreate(&ui));
	OK(xuiSetViewportSize(ui, WIDTH, HEIGHT));
	OK(xuiWidgetCreate(ui, &root));
	OK(xuiSetRootWidget(ui, root));
	OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL));
	OK(xuiTableViewCreate(ui, &table, &desc));
	OK(xuiWidgetAddChild(root, table));
	OK(xuiWidgetSetRect(table, (xui_rect_t){10, 10, 160, 142}));
	OK(xuiWidgetSetAccessibleName(table, "Selection mode table"));
	OK(xuiTableViewSetAdapter(table, row_count, get_cell, NULL));
	OK(xuiTableViewSetSelect(table, on_select, NULL));
	OK(xuiLayout(ui));
	pump_input();
	/* Keep the native UIA provider on the normal XGE window procedure chain. */
	xge_window_proc = (WNDPROC)SetWindowLongPtrW(window, GWLP_WNDPROC, (LONG_PTR)window_proc);
	CHECK(xge_window_proc);
	HANDLE thread = CreateThread(NULL, 0, client_thread, window, 0, NULL);
	DWORD started = GetTickCount(), exit_code;
	CHECK(thread);
	while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
		MSG message;
		CHECK(GetTickCount() - started < 20000);
		CHECK(MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT) != WAIT_FAILED);
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	CHECK(GetExitCodeThread(thread, &exit_code));
	CloseHandle(thread);
	SetWindowLongPtrW(window, GWLP_WNDPROC, (LONG_PTR)xge_window_proc);
	xuiDestroy(ui);
	result = (int)exit_code;
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	WCHAR name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	swprintf(name, ARRAYSIZE(name), L"XUI-TableView-Mode-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	CHECK(desktop && SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	const xge_desc_t desc = {.sTitle = "TableView selection mode test", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	CHECK(xgeInit(&desc) == XGE_OK);
	int status = xgeRun(frame, NULL);
	xgeUnit();
	CoUninitialize();
	if (SetThreadDesktop(original)) CloseDesktop(desktop);
	CHECK(status == XGE_OK);
	return result;
}
