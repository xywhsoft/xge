/* Exercise TableView's merged-cell geometry and grid lookup through UIA. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <wchar.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "TableView merged bounds line %d: %s\n", __LINE__, #c); ExitProcess(1); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr, "TableView merged bounds line %d: %08lx: %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(1); } } while (0)
#define OK(c) CHECK((c) == XUI_OK)

enum { ROWS = 100000, COLS = 5, ANCHOR_ROW = 9, ANCHOR_COL = 2 };
enum { MERGE_SPAN = 2, COVERED_ROW = ANCHOR_ROW + 1, COVERED_COL = ANCHOR_COL + 1 };
enum { WARM_HITS = 4, WARM_LOOKUPS = 2, MAX_READS_PER_HIT = 16, PROBE_ROW = ROWS - 4, ADVANCE_ROWS = 2 };
enum { SCENE = WM_APP + 1 };
enum { CLIP_TOP_LEFT, CLIP_BOTTOM_RIGHT, SCROLLED_OUT, HIDDEN_ANCHOR, SWAP_PROVIDER, RESET_MERGES };

typedef struct {
	xui_rect_t body, cell;
	POINT origin;
	POINT in_body, in_header, covered;
	LONG cell_left_on_screen;
} geometry_t;

static xui_context context;
static xui_widget table;
static volatile LONG cell_reads;
static int swap_provider;
static const xui_table_view_column_t columns[COLS] = {
	{.sTitle = "Lead", .fWidth = 72},
	{.sTitle = "Hidden", .fWidth = 80, .bVisibleSet = 1},
	{.sTitle = "Anchor", .fWidth = 90},
	{.sTitle = "Covered", .fWidth = 88},
	{.sTitle = "Tail", .fWidth = 92},
};

static int row_count(xui_widget widget, void* user)
{
	(void)widget;
	(void)user;
	return ROWS;
}

static int custom_count(xui_widget widget, void* user)
{
	(void)widget;
	(void)user;
	return 2;
}

static int custom_get(xui_widget widget, int index, xui_accessible_node_t* node, void* user)
{
	(void)user;
	if (index == 0) {
		node->iId = 1;
		node->iRole = XUI_ACCESSIBLE_ROLE_TABLE;
		node->sName = "TableView merged bounds";
		node->tBounds = xuiWidgetGetWorldRect(widget);
		node->iRowCount = 1;
		node->iColumnCount = 1;
	} else {
		node->iId = 9001;
		/* A virtual cell with no explicit parent belongs to the widget root. */
		node->iRole = XUI_ACCESSIBLE_ROLE_CELL;
		node->sName = "Custom cell";
		node->iRow = node->iColumn = 0;
		node->iRowCount = node->iColumnCount = 1;
	}
	return XUI_OK;
}

static int get_cell(xui_widget widget, int row, int column, xui_table_view_cell_t* cell, void* user)
{
	(void)user;
	InterlockedIncrement(&cell_reads);
	if (swap_provider && row == 60 && column == 0) {
		swap_provider = 0;
		OK(xuiWidgetSetAccessibilityProvider(widget, custom_count, custom_get, NULL, NULL));
	}
	cell->sText = "Ordinary cell";
	if (row == ANCHOR_ROW && column == ANCHOR_COL) {
		cell->sText = "Merged anchor";
		cell->iRowSpan = cell->iColSpan = MERGE_SPAN;
	} else if (row == COVERED_ROW && column == COVERED_COL) {
		cell->sText = "Covered coordinate";
		cell->iColSpan = MERGE_SPAN;
	}
	return XUI_OK;
}

static POINT body_hit(geometry_t* g, int x, int y, int expected_row, int expected_column)
{
	int row, column;
	OK(xuiTableViewGetItemAt(table, x, y, &row, &column));
	CHECK(row == expected_row && column == expected_column);
	return (POINT){g->origin.x + x, g->origin.y + y};
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	if (message == SCENE) {
		if (wp == RESET_MERGES) {
			OK(xuiTableViewRefreshAdapter(table));
			return XUI_OK;
		}
		if (wp == SWAP_PROVIDER) {
			OK(xuiTableViewRefreshAdapter(table));
			swap_provider = 1;
			return XUI_OK;
		}
		geometry_t* g = (geometry_t*)lp;
		xui_rect_t world, content;
		float offset_x;
		xui_table_view_column_t arranged[COLS] = {columns[0], columns[1], columns[2], columns[3], columns[4]};
		if (wp == CLIP_BOTTOM_RIGHT) {
			arranged[0] = columns[4];
			arranged[4] = columns[0];
		}
		if (wp == HIDDEN_ANCHOR) arranged[ANCHOR_COL].bVisibleSet = 1;
		OK(xuiTableViewSetColumns(table, arranged, COLS));
		OK(xuiLayout(context));
		OK(xuiTableViewSetOffset(table,
			wp == CLIP_BOTTOM_RIGHT ? 24 : wp == SCROLLED_OUT ? 0 : 78.5f,
			wp == CLIP_BOTTOM_RIGHT ? 118.5f : wp == SCROLLED_OUT ? 0 : 230.5f));
		world = xuiWidgetGetWorldRect(table);
		g->origin = (POINT){world.fX, world.fY};
		CHECK(ClientToScreen(window, &g->origin));
		g->body = xuiTableViewGetViewportRect(table);
		OK(xuiTableViewGetCellRect(table, ANCHOR_ROW, ANCHOR_COL, &g->cell));
		OK(xuiTableViewGetCellContentRect(table, ANCHOR_ROW, ANCHOR_COL, &content));
		OK(xuiTableViewGetOffset(table, &offset_x, NULL));
		/* GetCellRect truncates in table-local coordinates, which can be negative. */
		g->cell_left_on_screen = g->origin.x - world.fX +
			(LONG)(world.fX + g->body.fX + content.fX - offset_x);
		if (wp == CLIP_TOP_LEFT) {
			CHECK(g->cell.fX < g->body.fX && g->cell.fY < g->body.fY);
			g->in_body = body_hit(g, g->body.fX + 8, g->body.fY + 5, ANCHOR_ROW, ANCHOR_COL);
			g->in_header = body_hit(g, g->body.fX + 8, g->body.fY - 4, -1, -1);
			g->covered = body_hit(g, g->cell_left_on_screen - g->origin.x + columns[ANCHOR_COL].fWidth + 8,
				g->body.fY + 24, ANCHOR_ROW, ANCHOR_COL);
		} else if (wp == CLIP_BOTTOM_RIGHT) {
			CHECK(g->cell.fX + g->cell.fW > g->body.fX + g->body.fW &&
				g->cell.fY + g->cell.fH > g->body.fY + g->body.fH);
			g->in_body = body_hit(g, g->cell.fX + 8, g->cell.fY + 4, ANCHOR_ROW, ANCHOR_COL);
		}
		return XUI_OK;
	}
	return DefWindowProcW(window, message, wp, lp);
}

static IUIAutomationElement* grid_cell(IUIAutomationGridPattern* grid, int row, int col)
{
	IUIAutomationElement* element = NULL;
	HR(IUIAutomationGridPattern_GetItem(grid, row, col, &element));
	CHECK(element);
	return element;
}

static int hits_element(IUIAutomation* client, IUIAutomationElement* element, POINT point, LONG* reads)
{
	IUIAutomationElement* hit = NULL;
	BOOL same = FALSE;
	LONG before = reads ? InterlockedCompareExchange(&cell_reads, 0, 0) : 0;
	HR(IUIAutomation_ElementFromPoint(client, point, &hit));
	if (reads) *reads = InterlockedCompareExchange(&cell_reads, 0, 0) - before;
	CHECK(hit);
	HR(IUIAutomation_CompareElements(client, element, hit, &same));
	IUIAutomationElement_Release(hit);
	return !!same;
}

static int check_covered_grid_item(IUIAutomation* client, IUIAutomationGridPattern* grid,
	IUIAutomationElement* anchor)
{
	IUIAutomationElement* covered = grid_cell(grid, COVERED_ROW, COVERED_COL);
	IUIAutomationGridItemPattern* item = NULL;
	BSTR name = NULL;
	BOOL same = FALSE;
	int row, column, row_span, column_span, named;
	/* A covered coordinate belongs to the anchor's UIA GridItem. */
	HR(IUIAutomation_CompareElements(client, anchor, covered, &same));
	HR(IUIAutomationElement_GetCurrentPatternAs(covered, UIA_GridItemPatternId,
		&IID_IUIAutomationGridItemPattern, (void**)&item));
	CHECK(item);
	HR(IUIAutomationGridItemPattern_get_CurrentRow(item, &row));
	HR(IUIAutomationGridItemPattern_get_CurrentColumn(item, &column));
	HR(IUIAutomationGridItemPattern_get_CurrentRowSpan(item, &row_span));
	HR(IUIAutomationGridItemPattern_get_CurrentColumnSpan(item, &column_span));
	HR(IUIAutomationElement_get_CurrentName(covered, &name));
	named = name && wcscmp(name, L"Merged anchor") == 0;
	printf("Grid.GetItem(%d,%d): row=%d column=%d span=%dx%d same-anchor=%d name=%ls\n",
		COVERED_ROW, COVERED_COL, row, column, row_span, column_span, !!same, name ? name : L"(unnamed)");
	SysFreeString(name);
	IUIAutomationGridItemPattern_Release(item);
	IUIAutomationElement_Release(covered);
	return same && row == ANCHOR_ROW && column == ANCHOR_COL &&
		row_span == MERGE_SPAN && column_span == MERGE_SPAN && named;
}

static int check_warmed_hits(IUIAutomation* client, IUIAutomationElement* anchor, POINT point, int rows)
{
	LONG max_reads = 0;
	int all_hit = 1;
	/* The caller has already hit this slot. Allow provider rereads, not a grid walk. */
	for (int i = 0; i < WARM_HITS; ++i) {
		LONG reads;
		all_hit &= hits_element(client, anchor, point, &reads);
		max_reads = max(max_reads, reads);
	}
	printf("warmed ElementFromPoint: rows=%d hits=%d all-anchor=%d max-cell-reads=%ld budget=%d\n",
		rows, WARM_HITS, all_hit, max_reads, MAX_READS_PER_HIT);
	return all_hit && max_reads <= MAX_READS_PER_HIT;
}

static int check_grid_anchor(IUIAutomationElement* element, int expected_row, int expected_column,
	const wchar_t* expected_name)
{
	IUIAutomationGridItemPattern* item = NULL;
	BSTR name = NULL;
	int row, column, valid;
	HR(IUIAutomationElement_GetCurrentPatternAs(element, UIA_GridItemPatternId,
		&IID_IUIAutomationGridItemPattern, (void**)&item));
	CHECK(item);
	HR(IUIAutomationGridItemPattern_get_CurrentRow(item, &row));
	HR(IUIAutomationGridItemPattern_get_CurrentColumn(item, &column));
	HR(IUIAutomationElement_get_CurrentName(element, &name));
	valid = row == expected_row && column == expected_column && name && wcscmp(name, expected_name) == 0;
	SysFreeString(name);
	IUIAutomationGridItemPattern_Release(item);
	return valid;
}

static int check_grid_lookup_cost(HWND window, IUIAutomation* client, IUIAutomationGridPattern* grid)
{
	OK(SendMessageW(window, SCENE, RESET_MERGES, 0));
	LONG before = InterlockedCompareExchange(&cell_reads, 0, 0);
	IUIAutomationElement* anchor = grid_cell(grid, PROBE_ROW, COLS - 1);
	LONG cold_reads = InterlockedCompareExchange(&cell_reads, 0, 0) - before;
	const LONG cold_budget = (PROBE_ROW + 1) * COLS + MAX_READS_PER_HIT;
	printf("cold Grid.GetItem(%d,%d): cell reads=%ld prefix budget=%ld\n",
		PROBE_ROW, COLS - 1, cold_reads, cold_budget);
	LONG max_reads = 0;
	int all_same = 1;
	for (int i = 0; i < WARM_LOOKUPS; i++) {
		LONG before = InterlockedCompareExchange(&cell_reads, 0, 0);
		IUIAutomationElement* cell = grid_cell(grid, PROBE_ROW, COLS - 1);
		LONG reads = InterlockedCompareExchange(&cell_reads, 0, 0) - before;
		BOOL same = FALSE;
		HR(IUIAutomation_CompareElements(client, anchor, cell, &same));
		IUIAutomationElement_Release(cell);
		max_reads = max(max_reads, reads);
		all_same &= !!same;
	}
	printf("warmed Grid.GetItem(%d,%d): lookups=%d same-cell=%d max-cell-reads=%ld budget=%d\n",
		PROBE_ROW, COLS - 1, WARM_LOOKUPS, all_same, max_reads, MAX_READS_PER_HIT);
	all_same &= check_grid_anchor(anchor, PROBE_ROW, COLS - 1, L"Ordinary cell");
	IUIAutomationElement_Release(anchor);

	/* Extending a warm prefix by two rows must not rescan the preceding cells. */
	before = InterlockedCompareExchange(&cell_reads, 0, 0);
	IUIAutomationElement* next = grid_cell(grid, PROBE_ROW + ADVANCE_ROWS, COLS - 1);
	LONG additional = InterlockedCompareExchange(&cell_reads, 0, 0) - before;
	const LONG advance_budget = ADVANCE_ROWS * COLS + MAX_READS_PER_HIT;
	printf("extend Grid.GetItem by %d rows: cell reads=%ld extension budget=%ld\n",
		ADVANCE_ROWS, additional, advance_budget);
	all_same &= check_grid_anchor(next, PROBE_ROW + ADVANCE_ROWS, COLS - 1, L"Ordinary cell");
	IUIAutomationElement_Release(next);
	return all_same && cold_reads > 0 && cold_reads <= cold_budget &&
		max_reads <= MAX_READS_PER_HIT && additional <= advance_budget;
}

static int check_visible(IUIAutomationElement* anchor, const geometry_t* g, const char* label)
{
	RECT bounds;
	BOOL offscreen;
	RECT expected = {
		max(g->cell_left_on_screen, g->origin.x + g->body.fX),
		g->origin.y + max(g->cell.fY, g->body.fY),
		min(g->cell_left_on_screen + g->cell.fW, g->origin.x + g->body.fX + g->body.fW),
		g->origin.y + min(g->cell.fY + g->cell.fH, g->body.fY + g->body.fH),
	};
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(anchor, &bounds));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(anchor, &offscreen));
	printf("%s: table-local rect=(%ld,%ld)-(%ld,%ld), expected=(%ld,%ld)-(%ld,%ld), offscreen=%d\n",
		label, bounds.left - g->origin.x, bounds.top - g->origin.y,
		bounds.right - g->origin.x, bounds.bottom - g->origin.y,
		expected.left - g->origin.x, expected.top - g->origin.y,
		expected.right - g->origin.x, expected.bottom - g->origin.y, !!offscreen);
	return !offscreen && EqualRect(&bounds, &expected);
}

static int check_offscreen(IUIAutomationElement* element, const char* label)
{
	RECT bounds;
	BOOL offscreen;
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(element, &bounds));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(element, &offscreen));
	printf("%s: empty=%d, offscreen=%d\n", label, !!IsRectEmpty(&bounds), !!offscreen);
	return offscreen && IsRectEmpty(&bounds);
}

static DWORD WINAPI client_thread(void* user)
{
	HWND window = user;
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *view = NULL, *anchor, *hidden, *tail, *custom = NULL;
	IUIAutomationGridPattern* grid = NULL;
	IUIAutomationCondition* condition = NULL;
	VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(L"TableView merged bounds")};
	geometry_t g = {0};
	int rows, body, header, covered, fixed, tail_anchor, delegated;

	CHECK(value.bstrVal);
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	CHECK(host);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, condition, &view));
	CHECK(view);
	IUIAutomationCondition_Release(condition);
	HR(IUIAutomationElement_GetCurrentPatternAs(view, UIA_GridPatternId, &IID_IUIAutomationGridPattern, (void**)&grid));
	CHECK(grid);
	HR(IUIAutomationGridPattern_get_CurrentRowCount(grid, &rows));
	CHECK(rows == ROWS);
	CHECK(FAILED(IUIAutomationGridPattern_GetItem(grid, rows, 0, &custom)) && !custom);
	anchor = grid_cell(grid, ANCHOR_ROW, ANCHOR_COL);
	hidden = grid_cell(grid, ANCHOR_ROW, 1);

	OK(SendMessageW(window, SCENE, CLIP_TOP_LEFT, (LPARAM)&g));
	fixed = check_visible(anchor, &g, "top/left clip");
	body = hits_element(client, anchor, g.in_body, NULL);
	header = hits_element(client, anchor, g.in_header, NULL);
	covered = hits_element(client, anchor, g.covered, NULL);
	printf("anchor hits: body=%d header=%d covered-slot=%d (expected 1/0/1)\n", body, header, covered);
	fixed &= body && !header && covered;
	fixed &= check_warmed_hits(client, anchor, g.covered, rows);
	fixed &= check_covered_grid_item(client, grid, anchor);
	tail = grid_cell(grid, COVERED_ROW, COLS - 1);
	tail_anchor = check_grid_anchor(tail, COVERED_ROW, COVERED_COL, L"Covered coordinate");
	printf("overlapped span tail keeps its logical anchor: %d\n", tail_anchor);
	fixed &= tail_anchor;
	IUIAutomationElement_Release(tail);
	fixed &= check_offscreen(hidden, "hidden column");

	OK(SendMessageW(window, SCENE, CLIP_BOTTOM_RIGHT, (LPARAM)&g));
	fixed &= check_visible(anchor, &g, "bottom/right clip after column reorder");
	body = hits_element(client, anchor, g.in_body, NULL);
	printf("reordered anchor body hit=%d\n", body);
	fixed &= body;

	OK(SendMessageW(window, SCENE, SCROLLED_OUT, (LPARAM)&g));
	fixed &= check_offscreen(anchor, "scrolled-out anchor");
	OK(SendMessageW(window, SCENE, HIDDEN_ANCHOR, (LPARAM)&g));
	fixed &= check_offscreen(anchor, "hidden anchor with a visible covered column");
	fixed &= check_grid_lookup_cost(window, client, grid);

	OK(SendMessageW(window, SCENE, SWAP_PROVIDER, 0));
	CHECK(FAILED(IUIAutomationGridPattern_GetItem(grid, 62, 0, &custom)) && !custom);
	custom = grid_cell(grid, 0, 0);
	delegated = check_grid_anchor(custom, 0, 0, L"Custom cell");
	IUIAutomationGridItemPattern* custom_item = NULL;
	IUIAutomationElement* custom_owner = NULL;
	BOOL same_owner = FALSE;
	HR(IUIAutomationElement_GetCurrentPatternAs(custom, UIA_GridItemPatternId,
		&IID_IUIAutomationGridItemPattern, (void**)&custom_item));
	CHECK(custom_item);
	HR(IUIAutomationGridItemPattern_get_CurrentContainingGrid(custom_item, &custom_owner));
	CHECK(custom_owner);
	HR(IUIAutomation_CompareElements(client, view, custom_owner, &same_owner));
	delegated &= !!same_owner;
	IUIAutomationElement_Release(custom_owner);
	IUIAutomationGridItemPattern_Release(custom_item);
	printf("lookup interrupted by provider swap: stale result rejected; custom grid delegated=%d\n", delegated);
	fixed &= delegated;
	IUIAutomationElement_Release(custom);

	IUIAutomationElement_Release(hidden);
	IUIAutomationElement_Release(anchor);
	IUIAutomationGridPattern_Release(grid);
	IUIAutomationElement_Release(view);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return fixed ? 0 : 2;
}

int main(void)
{
	WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.TableView.MergedBounds"};
	xui_table_view_desc_t desc = {.iSize = sizeof(desc), .arrColumns = columns, .iColumnCount = COLS,
		.fDefaultRowHeight = 24.75f, .fHeaderHeight = 24, .iScrollbarMode = XUI_SCROLLBAR_MODE_FULL};
	xui_test_proxy_state_t proxy;
	xui_widget root;
	HWND window;
	HANDLE thread;
	MSG message;
	DWORD started, result;

	setvbuf(stdout, NULL, _IONBF, 0);
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	CHECK(RegisterClassW(&wc));
	window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, wc.lpszClassName, L"TableView merged bounds",
		WS_POPUP, 20, 20, 340, 240, NULL, NULL, wc.hInstance, NULL);
	CHECK(window);
	xuiTestProxyInit(&proxy);
	OK(xuiCreate(&context));
	OK(xuiSetProxy(context, &proxy.tProxy));
	OK(xuiSetViewportSize(context, 340, 240));
	OK(xuiWidgetCreate(context, &root));
	OK(xuiSetRootWidget(context, root));
	OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL));
	OK(xuiTableViewCreate(context, &table, &desc));
	OK(xuiWidgetAddChild(root, table));
	OK(xuiWidgetSetRect(table, (xui_rect_t){30, 20, 210, 155}));
	OK(xuiWidgetSetAccessibleName(table, "TableView merged bounds"));
	OK(xuiTableViewSetAdapter(table, row_count, get_cell, NULL));
	OK(xuiLayout(context));
	OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, 340, 240}));
	CHECK(SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0,
		SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW));
	thread = CreateThread(NULL, 0, client_thread, window, 0, NULL);
	CHECK(thread);
	started = GetTickCount();
	while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
		CHECK(GetTickCount() - started < 20000);
		CHECK(MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT) != WAIT_FAILED);
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	CHECK(GetExitCodeThread(thread, &result));
	CloseHandle(thread);
	xuiDestroy(context);
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	return (int)result;
}
