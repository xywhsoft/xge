#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include "xui_native_accessibility_internal.h"
#include "xui.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "setup line %d: %s\n", __LINE__, #c); exit(1); } } while (0)
#define OK(c) REQUIRE((c) == XUI_OK)
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "check line %d: %s\n", __LINE__, #c); ++failures; } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr, "UIA line %d: %08lx: %s\n", __LINE__, (unsigned long)hr_, #c); exit(1); } } while (0)

enum { ROWS = 5, COLS = 4, ANCHOR_ROW = 1, ANCHOR_COL = 1, FALLBACK_COL = 3 };
enum { COL_WIDTH = 60, ROW_HEIGHT = 24, WIDTH = 310, HEIGHT = 200 };
enum { STEP = WM_APP + 1, BODY_ORIGIN, HIDE_ANCHOR, CLICK_BLANK, SHOW_ANCHOR, CLICK_ANCHOR };
enum { LAYOUT_EVENT, TABLE_SELECTION, FALLBACK_SELECTED, ANCHOR_SELECTED, BOUNDS_PROP,
	OFFSCREEN_PROP, SELECTED_PROP, EVENT_COUNT };
static xui_context context;
static xui_widget table;
static xui_test_proxy_state_t proxy;
static int failures, calls, last_row, last_col;
static volatile LONG native_events[EVENT_COUNT];
static xui_table_view_column_t columns[COLS] = {
	{.sTitle = "Lead", .fWidth = COL_WIDTH},
	{.sTitle = "Anchor", .fWidth = COL_WIDTH, .bVisibleSet = 1, .bVisible = 1},
	{.sTitle = "Covered", .fWidth = COL_WIDTH},
	{.sTitle = "Fallback", .fWidth = COL_WIDTH},
};

static int count_rows(xui_widget widget, void* user)
{
	(void)widget;
	(void)user;
	return ROWS;
}

static int get_cell(xui_widget widget, int row, int col, xui_table_view_cell_t* cell, void* user)
{
	(void)widget;
	(void)user;
	cell->sText = "Cell";
	if (row == ANCHOR_ROW && col == ANCHOR_COL) {
		cell->sText = "Merged cell";
		cell->iRowSpan = cell->iColSpan = 2;
	} else if (row == ANCHOR_ROW && col == FALLBACK_COL) {
		cell->sText = "Fallback cell";
	}
	return XUI_OK;
}

static void selected(xui_widget widget, int row, int col, int mode, void* user)
{
	(void)widget;
	(void)user;
	CHECK(mode == XUI_TABLE_VIEW_SELECTION_CELL);
	++calls;
	last_row = row;
	last_col = col;
}

static void setup(void)
{
	xui_widget root;
	xui_table_view_desc_t desc = {.iSize = sizeof(desc), .arrColumns = columns, .iColumnCount = COLS,
		.fDefaultRowHeight = ROW_HEIGHT, .fHeaderHeight = ROW_HEIGHT,
		.iSelectionMode = XUI_TABLE_VIEW_SELECTION_CELL};
	xuiTestProxyInit(&proxy);
	OK(xuiCreate(&context));
	OK(xuiSetProxy(context, &proxy.tProxy));
	OK(xuiSetViewportSize(context, WIDTH, HEIGHT));
	OK(xuiWidgetCreate(context, &root));
	OK(xuiSetRootWidget(context, root));
	OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL));
	OK(xuiTableViewCreate(context, &table, &desc));
	OK(xuiWidgetAddChild(root, table));
	OK(xuiWidgetSetRect(table, (xui_rect_t){20, 10, 270, 170}));
	OK(xuiWidgetSetAccessibleName(table, "Merged interaction table"));
	OK(xuiTableViewSetAdapter(table, count_rows, get_cell, NULL));
	OK(xuiTableViewSetSelect(table, selected, NULL));
	OK(xuiLayout(context));
	OK(xuiSetFocusWidget(context, table));
	OK(xuiTableViewSetSelectedCell(table, ANCHOR_ROW + 1, 0));
}

static void key(int code)
{
	OK(xuiInputKeyDown(context, code, 0));
	OK(xuiDispatchPendingEvents(context));
	OK(xuiInputKeyUp(context, code, 0));
	OK(xuiDispatchPendingEvents(context));
}

static xui_accessible_node_t node_at(int row, int col)
{
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	OK(xuiWidgetGetAccessibleNode(table, 1 + row * COLS + col, &node));
	return node;
}

static void check_active(const char* label, int expected_row, int expected_col)
{
	const unsigned mask = XUI_ACCESSIBLE_STATE_SELECTED | XUI_ACCESSIBLE_STATE_FOCUSED;
	int row, col;
	OK(xuiTableViewGetSelectedCell(table, &row, &col));
	unsigned anchor = node_at(ANCHOR_ROW, ANCHOR_COL).iState & mask;
	unsigned target = node_at(expected_row, expected_col).iState & mask;
	printf("%s: selected=(%d,%d), anchor flags=%#x, expected target flags=%#x, callbacks=%d last=(%d,%d)\n",
		label, row, col, anchor, target, calls, last_row, last_col);
	CHECK(row == expected_row && col == expected_col);
	CHECK(xuiGetFocusWidget(context) == table && target == mask);
	CHECK(anchor == (expected_row == ANCHOR_ROW && expected_col == ANCHOR_COL ? mask : 0));
}

static void set_anchor_visible(int visible)
{
	columns[ANCHOR_COL].bVisible = visible;
	OK(xuiTableViewSetColumns(table, columns, COLS));
	OK(xuiLayout(context));
}

static void probe_span(int visible)
{
	xui_rect_t body = xuiTableViewGetViewportRect(table);
	xui_rect_t world = xuiWidgetGetWorldRect(table);
	float offset_x, offset_y;
	int row, col, hover_row, hover_col;
	int x = body.fX + (ANCHOR_COL + visible) * COL_WIDTH + COL_WIDTH / 2;
	int y = body.fY + (ANCHOR_ROW + 1) * ROW_HEIGHT + ROW_HEIGHT / 2;
	int px = world.fX + x, py = world.fY + y;
	int expected_row = visible ? ANCHOR_ROW : -1;
	int expected_col = visible ? ANCHOR_COL : -1;
	OK(xuiTableViewGetOffset(table, &offset_x, &offset_y));
	REQUIRE(offset_x == 0 && offset_y == 0 && x < body.fX + body.fW && y < body.fY + body.fH);
	OK(xuiTableViewGetItemAt(table, x, y, &row, &col));
	OK(xuiInputPointerMove(context, px, py, 0));
	OK(xuiDispatchPendingEvents(context));
	OK(xuiTableViewGetHoverCell(table, &hover_row, &hover_col));
	printf("covered slot with anchor visible=%d: hit=(%d,%d) hover=(%d,%d)\n",
		visible, row, col, hover_row, hover_col);
	CHECK(row == expected_row && col == expected_col);
	CHECK(hover_row == expected_row && hover_col == expected_col);
	OK(xuiInputPointerDown(context, px, py, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
	OK(xuiDispatchPendingEvents(context));
	OK(xuiInputPointerUp(context, px, py, XUI_POINTER_BUTTON_LEFT, 0));
	OK(xuiDispatchPendingEvents(context));
}

static void enter_merge(void)
{
	key(XUI_KEY_RIGHT); /* Enter through a slot covered in both axes. */
	check_active("Right into visible merge", ANCHOR_ROW, ANCHOR_COL);
	CHECK(calls == 1 && last_row == ANCHOR_ROW && last_col == ANCHOR_COL);
}

static void hide_merge(void)
{
	set_anchor_visible(0);
	check_active("hide active anchor", ANCHOR_ROW, FALLBACK_COL);
	CHECK(calls == 1);
	xui_accessible_node_t hidden = node_at(ANCHOR_ROW, ANCHOR_COL);
	CHECK((hidden.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) && hidden.iActions == 0);
}

static void press_blank(void)
{
	probe_span(0);
	check_active("click covered slot after hide", ANCHOR_ROW, FALLBACK_COL);
	CHECK(calls == 1);
	key(XUI_KEY_ENTER);
	check_active("Enter after blank click", ANCHOR_ROW, FALLBACK_COL);
	CHECK(calls == 2 && last_row == ANCHOR_ROW && last_col == FALLBACK_COL);
}

static void click_merge(void)
{
	int before = calls;
	probe_span(1);
	check_active("click covered slot after re-show", ANCHOR_ROW, ANCHOR_COL);
	CHECK(calls == before + 1 && last_row == ANCHOR_ROW && last_col == ANCHOR_COL);
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	if (message == STEP) {
		if (wp == BODY_ORIGIN) {
			xui_rect_t world = xuiWidgetGetWorldRect(table);
			xui_rect_t body = xuiTableViewGetViewportRect(table);
			POINT* origin = (POINT*)lp;
			*origin = (POINT){world.fX + body.fX, world.fY + body.fY};
			return ClientToScreen(window, origin);
		} else if (wp == HIDE_ANCHOR) hide_merge();
		else if (wp == CLICK_BLANK) press_blank();
		else if (wp == SHOW_ANCHOR) set_anchor_visible(1);
		else if (wp == CLICK_ANCHOR) click_merge();
		else return 0;
		OK(xuiUpdate(context, 0));
		return 1;
	}
	return DefWindowProcW(window, message, wp, lp);
}

static IUIAutomationElement* grid_cell(IUIAutomationGridPattern* grid, int row, int col)
{
	IUIAutomationElement* cell = NULL;
	HR(IUIAutomationGridPattern_GetItem(grid, row, col, &cell));
	REQUIRE(cell);
	return cell;
}

static int check_uia_active(const char* label, IUIAutomation* client, IUIAutomationSelectionPattern* selection,
	IUIAutomationElement* target)
{
	IUIAutomationElementArray* items = NULL;
	IUIAutomationElement* item = NULL;
	BOOL same = FALSE, focused = FALSE;
	int count = 0;
	HR(IUIAutomationSelectionPattern_GetCurrentSelection(selection, &items));
	if (items) {
		HR(IUIAutomationElementArray_get_Length(items, &count));
		if (count == 1) {
			HR(IUIAutomationElementArray_GetElement(items, 0, &item));
			HR(IUIAutomation_CompareElements(client, item, target, &same));
			IUIAutomationElement_Release(item);
		}
		IUIAutomationElementArray_Release(items);
	}
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(target, &focused));
	printf("UIA %s: count=%d, target selected=%d focused=%d\n", label, count, !!same, !!focused);
	return count == 1 && same && focused;
}

#define HANDLER(Type, prefix) \
static ULONG STDMETHODCALLTYPE prefix##_ref(Type* self) { (void)self; return 1; } \
static HRESULT STDMETHODCALLTYPE prefix##_query(Type* self, REFIID iid, void** out) \
{ \
	if (!out) return E_POINTER; \
	*out = NULL; \
	if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_##Type)) return E_NOINTERFACE; \
	*out = self; return S_OK; \
}
HANDLER(IUIAutomationEventHandler, event)
HANDLER(IUIAutomationPropertyChangedEventHandler, property)

static HRESULT STDMETHODCALLTYPE on_event(IUIAutomationEventHandler* self, IUIAutomationElement* sender, EVENTID id)
{
	(void)self;
	if (id == UIA_LayoutInvalidatedEventId) InterlockedIncrement(&native_events[LAYOUT_EVENT]);
	else if (id == UIA_Selection_InvalidatedEventId) InterlockedIncrement(&native_events[TABLE_SELECTION]);
	else if (id == UIA_SelectionItem_ElementSelectedEventId) {
		BSTR name = NULL;
		if (SUCCEEDED(IUIAutomationElement_get_CachedName(sender, &name)) && name) {
			if (!wcscmp(name, L"Fallback cell")) InterlockedIncrement(&native_events[FALLBACK_SELECTED]);
			if (!wcscmp(name, L"Merged cell")) InterlockedIncrement(&native_events[ANCHOR_SELECTED]);
		}
		SysFreeString(name);
	}
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_property(IUIAutomationPropertyChangedEventHandler* self,
	IUIAutomationElement* sender, PROPERTYID id, VARIANT value)
{
	(void)self; (void)sender; (void)value;
	if (id == UIA_BoundingRectanglePropertyId) InterlockedIncrement(&native_events[BOUNDS_PROP]);
	if (id == UIA_IsOffscreenPropertyId) InterlockedIncrement(&native_events[OFFSCREEN_PROP]);
	if (id == UIA_SelectionItemIsSelectedPropertyId) InterlockedIncrement(&native_events[SELECTED_PROP]);
	return S_OK;
}

static IUIAutomationEventHandlerVtbl event_vtbl = {event_query, event_ref, event_ref, on_event};
static IUIAutomationPropertyChangedEventHandlerVtbl property_vtbl = {property_query, property_ref, property_ref, on_property};
static IUIAutomationEventHandler event_sink = {&event_vtbl};
static IUIAutomationPropertyChangedEventHandler property_sink = {&property_vtbl};

static int check_events(const char* label, int layout, int selection, int fallback, int anchor)
{
	const LONG expected[] = {layout, selection, fallback, anchor};
	LONG counts[EVENT_COUNT];
	DWORD start = GetTickCount();
	for (;;) {
		int ready = 1;
		for (int i = 0; i < BOUNDS_PROP; ++i)
			if (InterlockedCompareExchange(&native_events[i], 0, 0) < expected[i]) ready = 0;
		if (ready || GetTickCount() - start >= 1500) break;
		Sleep(15);
	}
	Sleep(150);
	for (int i = 0; i < EVENT_COUNT; ++i) counts[i] = InterlockedExchange(&native_events[i], 0);
	/* The bridge reports layout invalidation for TableView, not per-cell geometry deltas. */
	printf("UIA %s events: layout=%ld selection-invalidated=%ld fallback-selected=%ld anchor-selected=%ld"
		" anchor-properties(bounds/offscreen/selected)=%ld/%ld/%ld\n", label,
		counts[LAYOUT_EVENT], counts[TABLE_SELECTION], counts[FALLBACK_SELECTED], counts[ANCHOR_SELECTED],
		counts[BOUNDS_PROP], counts[OFFSCREEN_PROP], counts[SELECTED_PROP]);
	return !memcmp(counts, expected, sizeof(expected));
}

static int check_anchor_geometry(const char* label, IUIAutomationElement* anchor, const RECT* expected)
{
	RECT bounds;
	BOOL offscreen;
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(anchor, &bounds));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(anchor, &offscreen));
	int pass = expected ? !offscreen && EqualRect(&bounds, expected) : offscreen && IsRectEmpty(&bounds);
	printf("UIA %s anchor geometry: bounds=(%ld,%ld)-(%ld,%ld), offscreen=%d: %s\n",
		label, bounds.left, bounds.top, bounds.right, bounds.bottom, !!offscreen, pass ? "PASS" : "FAIL");
	return pass;
}

typedef struct {
	HWND window;
	HDESK desktop;
} client_args_t;

static DWORD WINAPI client_thread(void* raw)
{
	const client_args_t* args = raw;
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *view = NULL, *anchor, *covered, *fallback;
	IUIAutomationCondition* condition = NULL;
	IUIAutomationGridPattern* grid = NULL;
	IUIAutomationSelectionPattern* selection = NULL;
	IUIAutomationCacheRequest* cache = NULL;
	VARIANT name = {.vt = VT_BSTR};
	BOOL same = FALSE, hidden_focused = FALSE;
	int fixed;

	REQUIRE(SetThreadDesktop(args->desktop));
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, args->window, &host));
	REQUIRE(host);
	name.bstrVal = SysAllocString(L"Merged interaction table");
	REQUIRE(name.bstrVal);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, name, &condition));
	VariantClear(&name);
	HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, condition, &view));
	REQUIRE(view);
	IUIAutomationCondition_Release(condition);
	HR(IUIAutomationElement_GetCurrentPatternAs(view, UIA_GridPatternId, &IID_IUIAutomationGridPattern, (void**)&grid));
	HR(IUIAutomationElement_GetCurrentPatternAs(view, UIA_SelectionPatternId, &IID_IUIAutomationSelectionPattern, (void**)&selection));
	REQUIRE(grid && selection);
	anchor = grid_cell(grid, ANCHOR_ROW, ANCHOR_COL);
	covered = grid_cell(grid, ANCHOR_ROW + 1, ANCHOR_COL + 1);
	fallback = grid_cell(grid, ANCHOR_ROW, FALLBACK_COL);
	POINT origin = {0, 0};
	REQUIRE(SendMessageW(args->window, STEP, BODY_ORIGIN, (LPARAM)&origin) == 1);
	RECT bounds = {origin.x + ANCHOR_COL * COL_WIDTH, origin.y + ANCHOR_ROW * ROW_HEIGHT,
		origin.x + (ANCHOR_COL + 2) * COL_WIDTH, origin.y + (ANCHOR_ROW + 2) * ROW_HEIGHT};
	fixed = check_uia_active("before hide", client, selection, anchor);
	fixed &= check_anchor_geometry("before hide", anchor, &bounds);
	HR(IUIAutomation_CreateCacheRequest(client, &cache));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_NamePropertyId));
	HR(IUIAutomation_AddAutomationEventHandler(client, UIA_LayoutInvalidatedEventId, view, TreeScope_Element, cache, &event_sink));
	HR(IUIAutomation_AddAutomationEventHandler(client, UIA_Selection_InvalidatedEventId, view, TreeScope_Element, cache, &event_sink));
	HR(IUIAutomation_AddAutomationEventHandler(client, UIA_SelectionItem_ElementSelectedEventId, view, TreeScope_Descendants, cache, &event_sink));
	PROPERTYID properties[] = {UIA_BoundingRectanglePropertyId, UIA_IsOffscreenPropertyId, UIA_SelectionItemIsSelectedPropertyId};
	HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client, anchor, TreeScope_Element,
		cache, &property_sink, properties, ARRAYSIZE(properties)));

	REQUIRE(SendMessageW(args->window, STEP, HIDE_ANCHOR, 0) == 1);
	IUIAutomationElement_Release(covered);
	covered = grid_cell(grid, ANCHOR_ROW + 1, ANCHOR_COL + 1);
	HR(IUIAutomation_CompareElements(client, anchor, covered, &same));
	printf("UIA hidden merge: covered coordinate same anchor=%d\n", !!same);
	fixed &= same;
	fixed &= check_anchor_geometry("after hide", anchor, NULL);
	fixed &= check_uia_active("after hide", client, selection, fallback);
	fixed &= check_events("hide", 1, 1, 1, 0);
	REQUIRE(SendMessageW(args->window, STEP, CLICK_BLANK, 0) == 1);
	fixed &= check_uia_active("after blank click and Enter", client, selection, fallback);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(anchor, &hidden_focused));
	printf("UIA hidden anchor focused=%d\n", !!hidden_focused);
	fixed &= !hidden_focused;
	REQUIRE(SendMessageW(args->window, STEP, SHOW_ANCHOR, 0) == 1);
	fixed &= check_anchor_geometry("after re-show", anchor, &bounds);
	fixed &= check_uia_active("after re-show without click", client, selection, fallback);
	fixed &= check_events("re-show", 1, 0, 0, 0);
	REQUIRE(SendMessageW(args->window, STEP, CLICK_ANCHOR, 0) == 1);
	fixed &= check_uia_active("after re-show and click", client, selection, anchor);
	fixed &= check_events("click", 0, 1, 0, 1);

	HR(IUIAutomation_RemoveAllEventHandlers(client));
	IUIAutomationCacheRequest_Release(cache);
	IUIAutomationElement_Release(fallback);
	IUIAutomationElement_Release(covered);
	IUIAutomationElement_Release(anchor);
	IUIAutomationSelectionPattern_Release(selection);
	IUIAutomationGridPattern_Release(grid);
	IUIAutomationElement_Release(view);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	printf("UIA merged-anchor contract: %s\n", fixed ? "PASS" : "FAIL");
	return fixed ? 0 : 2;
}

static int run_native(void)
{
	WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.TableView.MergedInteraction"};
	wchar_t desktop_name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	MSG message;
	DWORD result;
	REQUIRE(swprintf(desktop_name, ARRAYSIZE(desktop_name), L"XUI-TableView-Merged-%lu", GetCurrentProcessId()) > 0);
	HDESK desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	REQUIRE(desktop && SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	REQUIRE(RegisterClassW(&wc));
	HWND window = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"TableView merged interaction",
		WS_POPUP, 20, 20, WIDTH, HEIGHT, NULL, NULL, wc.hInstance, NULL);
	REQUIRE(window);
	setup();
	OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	ShowWindow(window, SW_SHOWNOACTIVATE);
	enter_merge();
	OK(xuiUpdate(context, 0));
	client_args_t args = {window, desktop};
	HANDLE thread = CreateThread(NULL, 0, client_thread, &args, 0, NULL);
	REQUIRE(thread);
	DWORD started = GetTickCount();
	while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
		REQUIRE(GetTickCount() - started < 20000);
		REQUIRE(MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT) != WAIT_FAILED);
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	REQUIRE(GetExitCodeThread(thread, &result));
	CloseHandle(thread);
	xuiDestroy(context);
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	return (int)result;
}

int main(int argc, char** argv)
{
	int native = argc == 2 && strcmp(argv[1], "--native") == 0;
	REQUIRE(argc == 1 || native);
	setvbuf(stdout, NULL, _IONBF, 0);
	int result = 0;
	if (native) {
		result = run_native();
	} else {
		setup();
		enter_merge();
		hide_merge();
		press_blank();
		set_anchor_visible(1);
		click_merge();
		xuiDestroy(context);
	}
	printf("TableView merged interaction: %d failures\n", failures);
	return failures ? 2 : result;
}
