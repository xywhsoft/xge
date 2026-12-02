#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "IconPicker UIA line %d: %s\n", __LINE__, #c); ExitProcess(1); } } while (0)
#define HR(c) do { HRESULT hr = (c); if (FAILED(hr)) { fprintf(stderr, "IconPicker UIA line %d: HRESULT %08lx: %s\n", __LINE__, (unsigned long)hr, #c); ExitProcess(1); } } while (0)

enum { AUDIT_KEY = WM_APP + 1, AUDIT_LAYOUT, AUDIT_STATE, AUDIT_REMOVE, AUDIT_SWITCH, AUDIT_FRACTIONAL_OFFSET,
	AUDIT_DRAIN, AUDIT_SELECTION_FIXTURE, AUDIT_LAYOUT_GENERATION, AUDIT_DPI_150 };
static xui_context context;
static xui_widget picker;
static xui_icon_category source, replacement;
static xui_icon_id ids[12], replacement_id;
static xui_icon_id last_id;
static int change_count;
static int audit_focus;
enum { LARGE_ICON_COUNT = 1024 };
enum { CACHE_SESSIONS = 24 };

static void changed(xui_widget widget, xui_icon_id old_id, xui_icon_id new_id, void* user)
{
	(void)user;
	CHECK(widget == picker && old_id != new_id && new_id == xuiIconPickerGetSelectedId(picker));
	++change_count;
}

static xui_icon_id add_icon(xui_icon_category category, const char* name, const char* display)
{
	xui_icon_desc_t desc = {.iSize = sizeof(desc), .sDisplayName = display};
	xui_icon icon = NULL;
	CHECK(xuiIconAddSvgPath(category, name, "M0 0 L12 0 L12 12 Z",
		(xui_rect_t){0, 0, 12, 12}, NULL, &desc, &icon) == XUI_OK);
	return xuiIconGetId(icon);
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	switch (message) {
	case AUDIT_KEY:
		CHECK(xuiInputKeyDown(context, (int)wp, 0) == XUI_OK && xuiDispatchPendingEvents(context) == XUI_OK);
		CHECK(xuiInputKeyUp(context, (int)wp, 0) == XUI_OK && xuiDispatchPendingEvents(context) == XUI_OK);
		return 0;
	case AUDIT_LAYOUT:
		CHECK(xuiLayout(context) == XUI_OK);
		return 0;
	case AUDIT_DRAIN:
		CHECK(xuiUpdate(context, 0.0f) == XUI_OK);
		return 0;
	case AUDIT_STATE:
		CHECK(xuiIconPickerGetSelectedId(picker) == (xui_icon_id)wp);
		CHECK(xuiIconPickerIsOpen(picker) == (lp & 1));
		CHECK(change_count == lp / 2 && xuiIconPickerGetChangeCount(picker) == change_count);
		return 0;
	case AUDIT_REMOVE:
		/* No layout, render, or update between changing source and the next UIA query. */
		CHECK(xuiIconRemoveById(source, ids[1]) == XUI_OK);
		CHECK(add_icon(source, "added-in-place", "Added in place") > ids[11]);
		return 0;
	case AUDIT_SWITCH:
		CHECK(xuiIconPickerSetCategory(picker, wp ? replacement : NULL) == XUI_OK);
		return 0;
	case AUDIT_FRACTIONAL_OFFSET:
		CHECK(xuiScrollFrameSetOffset(xuiIconPickerGetFrameWidget(picker), 0, 47.75f) == XUI_OK);
		return 0;
	case AUDIT_SELECTION_FIXTURE:
		if (wp == 0) CHECK(xuiIconPickerClearSelection(picker) == XUI_OK);
		else if (wp == 1) CHECK(xuiIconPickerSetSelectedId(picker, last_id) == XUI_OK);
		else CHECK(xuiIconRemoveById(source, wp == 2 ? ids[0] : last_id) == XUI_OK);
		return 0;
	case AUDIT_LAYOUT_GENERATION: {
		xui_layout_stats_t stats = {.iSize = sizeof(stats)};
		CHECK(xuiRenderPrepare(context) == XUI_OK && xuiGetLayoutStats(context, &stats) == XUI_OK && stats.bStabilized);
		return (LRESULT)stats.iGeneration;
	}
	case AUDIT_DPI_150:
		CHECK(xuiSetVirtualDpi(context, 1.5f) == XUI_OK && xuiGetVirtualDpi(context) == 1.5f);
		CHECK(xuiLayout(context) == XUI_OK);
		return 0;
	default:
		return DefWindowProcW(window, message, wp, lp);
	}
}

static IUIAutomationElement* find_named(IUIAutomation* client, IUIAutomationElement* parent, const wchar_t* name)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* element = NULL;
	VARIANT value = {.vt = VT_BSTR};
	value.bstrVal = SysAllocString(name);
	CHECK(value.bstrVal != NULL);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(parent, TreeScope_Descendants, condition, &element));
	IUIAutomationCondition_Release(condition);
	return element;
}

static void* pattern(IUIAutomationElement* element, PATTERNID id)
{
	IUnknown* result = NULL;
	CHECK(element != NULL);
	HR(IUIAutomationElement_GetCurrentPattern(element, id, &result));
	CHECK(result != NULL);
	return result;
}

static void focus_is(IUIAutomationElement* element, BOOL expected)
{
	BOOL focused;
	CHECK(element != NULL);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(element, &focused));
	CHECK(focused == expected);
}

static void bounds_are(IUIAutomationElement* element, BOOL offscreen)
{
	RECT bounds = {0};
	BOOL state;
	HR(IUIAutomationElement_get_CurrentIsOffscreen(element, &state));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(element, &bounds));
	CHECK(state == offscreen);
	if (offscreen) CHECK(bounds.left == bounds.right && bounds.top == bounds.bottom);
	else CHECK(bounds.right > bounds.left && bounds.bottom > bounds.top);
}

static void expand(HWND window, IUIAutomationExpandCollapsePattern* expand_pattern)
{
	HR(IUIAutomationExpandCollapsePattern_Expand(expand_pattern));
	SendMessageW(window, AUDIT_LAYOUT, 0, 0);
}

static DWORD WINAPI client_thread(void* argument)
{
	HWND window = (HWND)argument;
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *combo, *grid, *first, *second, *last, *added, *new_first;
	IUIAutomationExpandCollapsePattern* expand_pattern;
	IUIAutomationSelectionItemPattern* select;
	IUIAutomationSelectionPattern* selection;
	IUIAutomationElementArray* chosen = NULL;
	IUIAutomationScrollItemPattern* reveal;
	IUIAutomationInvokePattern *stale_removed, *stale_session, *stale_source, *invoke;
	CONTROLTYPEID role;
	RECT bounds;
	BOOL flag;
	int chosen_count;

	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	CHECK(host != NULL);
	combo = find_named(client, host, L"Select an icon");
	expand_pattern = pattern(combo, UIA_ExpandCollapsePatternId);
	CHECK(find_named(client, host, L"Icons") == NULL);
	expand(window, expand_pattern);
	grid = find_named(client, host, L"Icons");
	CHECK(grid != NULL);
	HR(IUIAutomationElement_get_CurrentControlType(grid, &role));
	CHECK(role == UIA_ListControlTypeId);
	first = find_named(client, grid, L"First icon");
	second = find_named(client, grid, L"icon-2");
	last = find_named(client, grid, L"icon-12");
	CHECK(first && second && last);
	HR(IUIAutomationElement_get_CurrentControlType(second, &role));
	CHECK(role == UIA_ListItemControlTypeId);
	HR(IUIAutomationElement_get_CurrentIsKeyboardFocusable(second, &flag));
	CHECK(flag);
	focus_is(first, TRUE);
	focus_is(grid, FALSE);
	bounds_are(first, FALSE);
	bounds_are(last, TRUE);
	SendMessageW(window, AUDIT_FRACTIONAL_OFFSET, 0, 0);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(first, &bounds));
	CHECK(bounds.right - bounds.left == 48 && bounds.bottom - bounds.top == 1);
	reveal = pattern(last, UIA_ScrollItemPatternId);
	HR(IUIAutomationScrollItemPattern_ScrollIntoView(reveal));
	bounds_are(last, FALSE);
	bounds_are(first, TRUE);
	focus_is(first, TRUE);
	SendMessageW(window, AUDIT_KEY, XUI_KEY_RIGHT, 0);
	focus_is(first, FALSE);
	focus_is(second, TRUE);
	bounds_are(second, FALSE);
	HR(IUIAutomationElement_SetFocus(last));
	focus_is(last, TRUE);
	bounds_are(last, FALSE);
	SendMessageW(window, AUDIT_KEY, XUI_KEY_HOME, 0);
	focus_is(first, TRUE);

	select = pattern(second, UIA_SelectionItemPatternId);
	HR(IUIAutomationSelectionItemPattern_Select(select));
	HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(select, &flag));
	CHECK(flag);
	selection = pattern(grid, UIA_SelectionPatternId);
	HR(IUIAutomationSelectionPattern_GetCurrentSelection(selection, &chosen));
	CHECK(chosen != NULL);
	HR(IUIAutomationElementArray_get_Length(chosen, &chosen_count));
	CHECK(chosen_count == 1);
	SendMessageW(window, AUDIT_STATE, ids[1], 3);

	stale_removed = pattern(second, UIA_InvokePatternId);
	stale_session = pattern(first, UIA_InvokePatternId);
	SendMessageW(window, AUDIT_REMOVE, 0, 0);
	CHECK(IUIAutomationInvokePattern_Invoke(stale_removed) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(find_named(client, grid, L"icon-2") == NULL);
	added = find_named(client, grid, L"Added in place");
	CHECK(added != NULL);
	focus_is(first, TRUE);
	SendMessageW(window, AUDIT_STATE, XUI_ICON_ID_INVALID, 3);
	HR(IUIAutomationExpandCollapsePattern_Collapse(expand_pattern));
	CHECK(find_named(client, host, L"Icons") == NULL);
	focus_is(combo, TRUE);
	CHECK(IUIAutomationInvokePattern_Invoke(stale_session) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	expand(window, expand_pattern);
	CHECK(IUIAutomationInvokePattern_Invoke(stale_session) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	new_first = find_named(client, grid, L"First icon");
	focus_is(new_first, TRUE);
	HRESULT compared = IUIAutomation_CompareElements(client, first, new_first, &flag);
	CHECK(compared == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE || (SUCCEEDED(compared) && !flag));
	CHECK(IUIAutomationElement_SetFocus(first) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(IUIAutomationScrollItemPattern_ScrollIntoView(reveal) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	stale_source = pattern(new_first, UIA_InvokePatternId);
	SendMessageW(window, AUDIT_SWITCH, 1, 0);
	expand(window, expand_pattern);
	CHECK(IUIAutomationInvokePattern_Invoke(stale_source) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(find_named(client, grid, L"First icon") == NULL);
	IUIAutomationElement_Release(new_first);
	new_first = find_named(client, grid, L"Replacement icon");
	focus_is(new_first, TRUE);
	invoke = pattern(new_first, UIA_InvokePatternId);
	HR(IUIAutomationInvokePattern_Invoke(invoke));
	SendMessageW(window, AUDIT_STATE, replacement_id, 4);
	focus_is(combo, TRUE);
	SendMessageW(window, AUDIT_SWITCH, 0, 0);
	expand(window, expand_pattern);
	focus_is(grid, TRUE);
	CHECK(find_named(client, grid, L"Replacement icon") == NULL);

	IUIAutomationInvokePattern_Release(invoke);
	IUIAutomationInvokePattern_Release(stale_source);
	IUIAutomationInvokePattern_Release(stale_session);
	IUIAutomationInvokePattern_Release(stale_removed);
	IUIAutomationElementArray_Release(chosen);
	IUIAutomationSelectionPattern_Release(selection);
	IUIAutomationSelectionItemPattern_Release(select);
	IUIAutomationScrollItemPattern_Release(reveal);
	IUIAutomationElement_Release(new_first);
	IUIAutomationElement_Release(added);
	IUIAutomationElement_Release(last);
	IUIAutomationElement_Release(second);
	IUIAutomationElement_Release(first);
	IUIAutomationElement_Release(grid);
	IUIAutomationExpandCollapsePattern_Release(expand_pattern);
	IUIAutomationElement_Release(combo);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return 0;
}

static DWORD WINAPI client_thread_large(void* argument)
{
	HWND window = argument;
	IUIAutomation* client = NULL;
	IUIAutomationTreeWalker* walker = NULL;
	IUIAutomationElement *host = NULL, *combo, *grid, *item, *next;
	IUIAutomationExpandCollapsePattern* expand_pattern;

	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	CHECK(host != NULL);
	HR(IUIAutomation_get_RawViewWalker(client, &walker));
	combo = find_named(client, host, L"Select an icon");
	expand_pattern = pattern(combo, UIA_ExpandCollapsePatternId);
	for (int pass = 1; pass <= 2; ++pass) {
		expand(window, expand_pattern);
		grid = find_named(client, host, L"Icons");
		CHECK(grid != NULL);
		ULONGLONG start = GetTickCount64();
		HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, grid, &item));
		for (int i = 1; i <= LARGE_ICON_COUNT; ++i) {
			wchar_t expected[24];
			BSTR name = NULL;
			CHECK(item != NULL);
			if (i == 1) wcscpy(expected, L"First icon");
			else swprintf(expected, sizeof(expected) / sizeof(expected[0]), L"icon-%d", i);
			HR(IUIAutomationElement_get_CurrentName(item, &name));
			CHECK(name != NULL && wcscmp(name, expected) == 0);
			SysFreeString(name);
			HR(IUIAutomationTreeWalker_GetNextSiblingElement(walker, item, &next));
			IUIAutomationElement_Release(item);
			item = next;
		}
		CHECK(item == NULL);
		printf("IconPicker UIA traversal %d: %d named icons in %llu ms\n",
			pass, LARGE_ICON_COUNT, (unsigned long long)(GetTickCount64() - start));
		IUIAutomationElement_Release(grid);
		start = GetTickCount64();
		HR(IUIAutomationExpandCollapsePattern_Collapse(expand_pattern));
		printf("IconPicker UIA close %d: %llu ms\n", pass,
			(unsigned long long)(GetTickCount64() - start));
	}
	IUIAutomationExpandCollapsePattern_Release(expand_pattern);
	IUIAutomationElement_Release(combo);
	IUIAutomationTreeWalker_Release(walker);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return 0;
}

static IUIAutomationElement* single_selection(IUIAutomationSelectionPattern* selection, int expected)
{
	IUIAutomationElementArray* array = NULL;
	IUIAutomationElement* chosen = NULL;
	int length = 0;
	HR(IUIAutomationSelectionPattern_GetCurrentSelection(selection, &array));
	if (array) {
		HR(IUIAutomationElementArray_get_Length(array, &length));
		CHECK(length == expected);
		if (length) HR(IUIAutomationElementArray_GetElement(array, 0, &chosen));
		IUIAutomationElementArray_Release(array);
	}
	CHECK((chosen != NULL) == (expected != 0));
	return chosen;
}

static DWORD WINAPI client_thread_selection_cost(void* argument)
{
	typedef unsigned (*read_count_proc)(int);
	read_count_proc count;
	FARPROC symbol = GetProcAddress(GetModuleHandleW(L"xge.dll"), "xuiTestNativeSelectionReadCount");
	const unsigned queries = 64;
	HWND window = argument;
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *combo, *grid, *chosen, *after;
	IUIAutomationExpandCollapsePattern* expand_pattern;
	IUIAutomationSelectionPattern* selection;
	BSTR name = NULL;
	BOOL equal = FALSE;
	RECT bounds, after_bounds;

	CHECK(symbol != NULL);
	_Static_assert(sizeof(count) == sizeof(symbol), "Windows function pointer size");
	memcpy(&count, &symbol, sizeof(count));
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	SendMessageW(window, AUDIT_DPI_150, 0, 0);
	combo = find_named(client, host, L"Select an icon");
	expand_pattern = pattern(combo, UIA_ExpandCollapsePatternId);
	expand(window, expand_pattern);
	grid = find_named(client, host, L"Icons");
	selection = pattern(grid, UIA_SelectionPatternId);
	SendMessageW(window, AUDIT_SELECTION_FIXTURE, 1, 0);
	chosen = single_selection(selection, 1);
	HR(IUIAutomationElement_get_CurrentName(chosen, &name));
	CHECK(name && wcscmp(name, L"icon-1024") == 0);
	SysFreeString(name);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(chosen, &bounds));
	CHECK(!IsRectEmpty(&bounds));
	LRESULT layout = SendMessageW(window, AUDIT_LAYOUT_GENERATION, 0, 0);
	(void)count(1);
	for (unsigned i = 0; i < queries; ++i) IUIAutomationElement_Release(single_selection(selection, 1));
	unsigned selected_reads = count(1);
	CHECK(SendMessageW(window, AUDIT_LAYOUT_GENERATION, 0, 0) == layout);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(chosen, &after_bounds));
	CHECK(EqualRect(&bounds, &after_bounds));
	SendMessageW(window, AUDIT_SELECTION_FIXTURE, 2, 0);
	after = single_selection(selection, 1);
	HR(IUIAutomation_CompareElements(client, chosen, after, &equal));
	CHECK(equal);
	IUIAutomationElement_Release(after);
	SendMessageW(window, AUDIT_SELECTION_FIXTURE, 3, 0);
	(void)single_selection(selection, 0);
	(void)count(1);
	for (unsigned i = 0; i < queries; ++i) (void)single_selection(selection, 0);
	unsigned empty_reads = count(1);
	HR(IUIAutomationExpandCollapsePattern_Collapse(expand_pattern));
	(void)single_selection(selection, 0);
	IUIAutomationElement_Release(chosen);
	IUIAutomationSelectionPattern_Release(selection);
	IUIAutomationElement_Release(grid);
	IUIAutomationExpandCollapsePattern_Release(expand_pattern);
	IUIAutomationElement_Release(combo);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	printf("IconPicker GetSelection (150%% DPI): %u selected queries=%u node reads, %u empty queries=%u node reads\n",
		queries, selected_reads, queries, empty_reads);
	/* The UIA client also reads fragment metadata outside the provider's selection lookup. */
	CHECK(selected_reads <= 8u * queries && empty_reads <= 3u * queries);
	return 0;
}

static DWORD WINAPI client_thread_cache(void* argument)
{
	HWND window = argument;
	typedef unsigned (*cache_live_proc)(void);
	typedef unsigned (*focus_audit_proc)(int);
	FARPROC symbol = GetProcAddress(GetModuleHandleW(L"xge.dll"), "xuiTestNativeCacheLive");
	cache_live_proc cache_live;
	focus_audit_proc focus_probe = NULL;
	CHECK(symbol != NULL);
	_Static_assert(sizeof(cache_live) == sizeof(symbol), "Windows function pointer size");
	memcpy(&cache_live, &symbol, sizeof(cache_live));
	if (audit_focus) {
		symbol = GetProcAddress(GetModuleHandleW(L"xge.dll"), "xuiTestNativeCacheFocusAudit");
		CHECK(symbol != NULL);
		_Static_assert(sizeof(focus_probe) == sizeof(symbol), "Windows function pointer size");
		memcpy(&focus_probe, &symbol, sizeof(focus_probe));
	}
	IUIAutomation* client = NULL;
	IUIAutomationTreeWalker* walker = NULL;
	IUIAutomationElement *host = NULL, *combo, *grid, *item, *next;
	IUIAutomationExpandCollapsePattern* expand_pattern;
	IUIAutomationInvokePattern* retired = NULL;
	unsigned warmed = 0, last, opened = 0, closed = 0;

	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	CHECK(host != NULL);
	HR(IUIAutomation_get_RawViewWalker(client, &walker));
	combo = find_named(client, host, L"Select an icon");
	expand_pattern = pattern(combo, UIA_ExpandCollapsePatternId);
	for (int pass = 0; pass <= (focus_probe ? 1 : CACHE_SESSIONS); ++pass) {
		if (focus_probe) (void)focus_probe(1);
		expand(window, expand_pattern);
		if (focus_probe) {
			SendMessageW(window, AUDIT_DRAIN, 0, 0);
			opened = focus_probe(-1);
			(void)focus_probe(0);
		}
		grid = find_named(client, host, L"Icons");
		CHECK(grid != NULL);
		HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, grid, &item));
		for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); ++i) {
			CHECK(item != NULL);
			if (i == 0 && pass == 0) retired = pattern(item, UIA_InvokePatternId);
			HR(IUIAutomationTreeWalker_GetNextSiblingElement(walker, item, &next));
			IUIAutomationElement_Release(item);
			item = next;
		}
		CHECK(item == NULL);
		if (focus_probe) (void)focus_probe(1);
		HR(IUIAutomationExpandCollapsePattern_Collapse(expand_pattern));
		if (focus_probe) {
			SendMessageW(window, AUDIT_DRAIN, 0, 0);
			closed = focus_probe(-1);
			(void)focus_probe(0);
		}
		IUIAutomationElement_Release(grid);
		if (!pass) warmed = cache_live();
	}
	CHECK(FAILED(IUIAutomationInvokePattern_Invoke(retired)));
	IUIAutomationInvokePattern_Release(retired);
	last = cache_live();
	if (focus_probe) {
		printf("Native focus dispatch calls: open=%u close=%u\n", opened, closed);
		CHECK(opened == 1 && closed == 1);
	} else {
		printf("IconPicker native cache after warm close and %d further sessions: %u -> %u live allocations\n",
			CACHE_SESSIONS, warmed, last);
		/* The HWND and its reusable providers stay bound throughout the test. */
		CHECK(warmed > 0 && last <= warmed + 4);
	}
	IUIAutomationExpandCollapsePattern_Release(expand_pattern);
	IUIAutomationElement_Release(combo);
	IUIAutomationTreeWalker_Release(walker);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return 0;
}

int main(int argc, char** argv)
{
	WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.IconPicker.UIA.Probe"};
	HDESK original = GetThreadDesktop(GetCurrentThreadId()), desktop;
	WCHAR desktop_name[64];
	HWND window;
	HANDLE thread;
	RECT client_rect;
	MSG message;
	DWORD started, result;
	int large = argc == 2 && strcmp(argv[1], "--large") == 0;
	int selection_cost = argc == 2 && strcmp(argv[1], "--selection-cost") == 0;
	int cache = argc == 2 && strcmp(argv[1], "--cache-lifetime") == 0;
	audit_focus = argc == 2 && strcmp(argv[1], "--focus-dispatch") == 0;
	cache = cache || audit_focus;
	CHECK(argc == 1 || large || cache || selection_cost);
	xui_test_proxy_state_t proxy;
	xui_widget root;
	xui_icon_picker_desc_t desc = {.iSize = sizeof(desc), .sPlaceholder = "Select an icon",
		.iVisibleRows = 2, .iVisibleColumns = 3};

	swprintf(desktop_name, sizeof(desktop_name) / sizeof(desktop_name[0]), L"XUI-IconPicker-UIA-%lu", GetCurrentProcessId());
	desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	CHECK(desktop != NULL && SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	CHECK(RegisterClassW(&wc));
	window = CreateWindowW(wc.lpszClassName, L"IconPicker accessibility probe", WS_OVERLAPPEDWINDOW,
		0, 0, 650, 450, NULL, NULL, wc.hInstance, NULL);
	CHECK(window != NULL && GetClientRect(window, &client_rect));
	xuiTestProxyInit(&proxy);
	CHECK(xuiCreate(&context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK);
	CHECK(xuiSetViewportSize(context, client_rect.right, client_rect.bottom) == XUI_OK);
	CHECK(xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK);
	CHECK(xuiIconCategoryCreate(context, "source", NULL, &source) == XUI_OK);
	CHECK(xuiIconCategoryCreate(context, "replacement", NULL, &replacement) == XUI_OK);
	for (int i = 0; i < (large || selection_cost ? LARGE_ICON_COUNT : 12); ++i) {
		char name[20];
		snprintf(name, sizeof(name), "icon-%d", i + 1);
		xui_icon_id id = add_icon(source, name, i == 0 ? "First icon" : NULL);
		if (i < 12) ids[i] = id;
		last_id = id;
	}
	replacement_id = add_icon(replacement, "replacement-icon", "Replacement icon");
	CHECK(replacement_id == ids[0]);
	desc.pCategory = source;
	CHECK(xuiIconPickerCreate(context, &picker, &desc) == XUI_OK && xuiWidgetAddChild(root, picker) == XUI_OK);
	CHECK(xuiWidgetSetRect(picker, (xui_rect_t){20, 20, 190, 32}) == XUI_OK);
	CHECK(xuiIconPickerSetChange(picker, changed, NULL) == XUI_OK && xuiLayout(context) == XUI_OK);
	CHECK(xuiSetFocusWidget(context, picker) == XUI_OK);
	CHECK(xuiInternalNativeAccessibilityBind(context, window,
		(xui_rect_t){0, 0, client_rect.right, client_rect.bottom}) == XUI_OK);
	ShowWindow(window, SW_SHOWNOACTIVATE);
	thread = CreateThread(NULL, 0, large ? client_thread_large : selection_cost ? client_thread_selection_cost :
		cache ? client_thread_cache : client_thread,
		window, 0, NULL);
	CHECK(thread != NULL);
	started = GetTickCount();
	while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
		CHECK(GetTickCount() - started < (large || cache || selection_cost ? 60000 : 20000));
		(void)MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT);
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	CHECK(GetExitCodeThread(thread, &result) && result == 0);
	CloseHandle(thread);
	xuiDestroy(context);
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	if (!large && !cache && !selection_cost) puts("IconPicker UIA: cells, clipping, focus, actions, mutation and popup lifecycle passed");
	return 0;
}
