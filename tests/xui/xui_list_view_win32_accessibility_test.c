/* Live UI Automation client for focus and selection of a virtual ListView row. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include "xui_native_accessibility_internal.h"
#include "xui_test_recorder.h"

#include <stdio.h>
#include <wchar.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "ListView UIA line %d: %s\n", __LINE__, #c); ExitProcess(1); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr, "ListView UIA line %d: %08lx: %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(1); } } while (0)
#define OK(c) CHECK((c) == XUI_OK)

enum { ROWS = 1024, TARGET = 52, TOUCH = 42, PREPARE = WM_APP + 1, READ_STATE, SELECT_ROW, REPLACE_NOW, ENABLE_ROW, ALLOW_FOCUS };
enum { SELECTED, FOCUSED, NOTICES, CANCELS, TEXT_READS, SCROLL, FIRST_SELECTED, TARGET_SELECTED, WIDGET_FOCUSED };

static xui_context context;
static xui_widget list, bar;
static int calls, cancels, replacement, text_reads;

typedef struct selection_events_t {
	IUIAutomationEventHandler handler;
	LONG references;
	LONG counts[3][2];
} selection_events_t;

enum { UIA_SELECTED, UIA_ADDED, UIA_REMOVED };
static const EVENTID selection_event_ids[] = {UIA_SelectionItem_ElementSelectedEventId,
	UIA_SelectionItem_ElementAddedToSelectionEventId, UIA_SelectionItem_ElementRemovedFromSelectionEventId};

static ULONG STDMETHODCALLTYPE selection_events_addref(IUIAutomationEventHandler* handler)
{
	return InterlockedIncrement(&((selection_events_t*)handler)->references);
}

static ULONG STDMETHODCALLTYPE selection_events_release(IUIAutomationEventHandler* handler)
{
	return InterlockedDecrement(&((selection_events_t*)handler)->references);
}

static HRESULT STDMETHODCALLTYPE selection_events_query(IUIAutomationEventHandler* handler, REFIID iid, void** out)
{
	*out = NULL;
	if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationEventHandler)) return E_NOINTERFACE;
	*out = handler;
	selection_events_addref(handler);
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE selection_events_handle(IUIAutomationEventHandler* handler,
	IUIAutomationElement* sender, EVENTID id)
{
	BSTR name = NULL;
	if (SUCCEEDED(IUIAutomationElement_get_CurrentName(sender, &name)) && name) {
		int column = !wcscmp(name, L"First row") ? 0 : (!wcscmp(name, L"Original target") ? 1 : -1);
		for (int i = 0; column >= 0 && i < (int)ARRAYSIZE(selection_event_ids); ++i)
			if (id == selection_event_ids[i]) InterlockedIncrement(&((selection_events_t*)handler)->counts[i][column]);
	}
	SysFreeString(name);
	return S_OK;
}

static IUIAutomationEventHandlerVtbl selection_events_vtbl = {selection_events_query,
	selection_events_addref, selection_events_release, selection_events_handle};
static selection_events_t selection_events = {{&selection_events_vtbl}, 1, {{0}}};

static const char* row_text(xui_widget widget, int index, void* user)
{
	(void)widget;
	CHECK(index >= 0 && index < ROWS);
	++text_reads;
	if (index == 0) return "First row";
	return index == TARGET ? (user ? "Replacement target" : "Original target") : "Other row";
}

static void on_select(xui_widget widget, int index, void* user)
{
	(void)user;
	CHECK(widget == list && (index == 0 || index == TARGET));
	++calls;
}

static void replace_on_cancel(xui_widget widget, void* user)
{
	(void)user;
	CHECK(widget == bar);
	++cancels;
	OK(xuiReleasePointerCaptureEx(context, TOUCH, XUI_POINTER_TYPE_TOUCH, bar));
	OK(xuiListViewSetVirtualItems(list, ROWS, row_text, &replacement));
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	if (message == SELECT_ROW) {
		xui_accessible_node_t node = {.iSize = sizeof(node)};
		OK(xuiWidgetGetAccessibleNode(list, TARGET + 1, &node));
		return xuiWidgetPerformAccessibleAction(list, node.iId, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL);
	}
	if (message == REPLACE_NOW) {
		OK(xuiListViewSetVirtualItems(list, ROWS, row_text, &replacement));
		return XUI_OK;
	}
	if (message == ENABLE_ROW) {
		if (wp) return xuiListViewSetEnabledItems(list, NULL, 0);
		int enabled[ROWS];
		for (int i = 0; i < ROWS; ++i) enabled[i] = i != TARGET;
		return xuiListViewSetEnabledItems(list, enabled, ROWS);
	}
	if (message == ALLOW_FOCUS) return xuiWidgetSetFocusable(list, (int)wp);
	if (message == READ_STATE) {
		switch (wp) {
		case SELECTED: return xuiListViewGetSelected(list);
		case FOCUSED: return xuiListViewGetFocusIndex(list);
		case NOTICES: return calls;
		case CANCELS: return cancels;
		case TEXT_READS: return text_reads;
		case SCROLL: return (LRESULT)xuiListViewGetScroll(list);
		case FIRST_SELECTED: return xuiListViewIsItemSelected(list, 0);
		case TARGET_SELECTED: return xuiListViewIsItemSelected(list, TARGET);
		case WIDGET_FOCUSED: return xuiGetFocusWidget(context) == list;
		}
	}
	if (message == PREPARE) {
		OK(xuiWidgetSetFocusable(list, 1));
		OK(xuiWidgetSetCancelAction(bar, NULL, NULL));
		OK(xuiListViewSetSelectionMode(list, (int)wp));
		OK(xuiListViewSetVirtualItems(list, ROWS, row_text, NULL));
		OK(xuiListViewSetSelected(list, 0));
		OK(xuiListViewSetScroll(list, 0));
		OK(xuiLayout(context));
		OK(xuiSetFocusWidget(context, list));
		calls = cancels = 0;
		if (lp) {
			xui_rect_t world = xuiWidgetGetWorldRect(bar);
			xui_rect_t thumb = xuiScrollBarGetThumbRect(bar);
			int x = world.fX + thumb.fX + thumb.fW / 2;
			int y = world.fY + thumb.fY + thumb.fH / 2;
			int left = XUI_POINTER_BUTTON_LEFT;
			OK(xuiInputPointerDownEx(context, TOUCH, XUI_POINTER_TYPE_TOUCH, x, y, left, left));
			OK(xuiDispatchPendingEvents(context));
			CHECK(xuiGetPointerCaptureEx(context, TOUCH, XUI_POINTER_TYPE_TOUCH) == bar &&
				xuiScrollBarGetActivePart(bar) == XUI_SCROLLBAR_PART_THUMB && xuiGetFocusWidget(context) == list);
			OK(xuiWidgetSetCancelAction(bar, replace_on_cancel, NULL));
		}
		return XUI_OK;
	}
	return DefWindowProcW(window, message, wp, lp);
}

static IUIAutomationElement* named(IUIAutomation* client, IUIAutomationElement* root, const wchar_t* name)
{
	VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* element = NULL;
	CHECK(value.bstrVal);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(root, TreeScope_Descendants, condition, &element));
	IUIAutomationCondition_Release(condition);
	CHECK(element);
	return element;
}

static IUIAutomationSelectionItemPattern* selection_pattern(IUIAutomationElement* target)
{
	IUIAutomationSelectionItemPattern* item = NULL;
	HR(IUIAutomationElement_GetCurrentPattern(target, UIA_SelectionItemPatternId, (IUnknown**)&item));
	CHECK(item);
	return item;
}

static HRESULT select_target(IUIAutomationElement* target, BOOL* selected)
{
	IUIAutomationSelectionItemPattern* item = selection_pattern(target);
	HRESULT hr = IUIAutomationSelectionItemPattern_Select(item);
	if (SUCCEEDED(hr)) HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(item, selected));
	IUIAutomationSelectionItemPattern_Release(item);
	return hr;
}

static int interrupted_unchanged(HWND window, const char* mode, const char* action, long status)
{
	int lead = (int)SendMessageW(window, READ_STATE, SELECTED, 0);
	int focused = (int)SendMessageW(window, READ_STATE, FOCUSED, 0);
	int notices = (int)SendMessageW(window, READ_STATE, NOTICES, 0);
	CHECK(SendMessageW(window, READ_STATE, CANCELS, 0) == 1);
	printf("%s %s source replacement: status=%08lx lead=%d focus=%d notifications=%d\n",
		mode, action, (unsigned long)status, lead, focused, notices);
	return lead == 0 && focused == 0 && notices == 0;
}

static int check_selected_elements(IUIAutomationSelectionPattern* selection, HWND window, int expected)
{
	IUIAutomationElementArray* items = NULL;
	int size = -1;
	int before = (int)SendMessageW(window, READ_STATE, TEXT_READS, 0);
	HRESULT hr = IUIAutomationSelectionPattern_GetCurrentSelection(selection, &items);
	if (SUCCEEDED(hr) && items) {
		HR(IUIAutomationElementArray_get_Length(items, &size));
		IUIAutomationElementArray_Release(items);
	}
	int reads = (int)SendMessageW(window, READ_STATE, TEXT_READS, 0) - before;
	printf("GetSelection expected=%d reported=%d virtual reads=%d\n", expected, size, reads);
	return SUCCEEDED(hr) && size == expected && reads <= expected + 2;
}

static int selection_modes(HWND window, IUIAutomation* client, IUIAutomationElement* view)
{
	IUIAutomationSelectionPattern* selection = NULL;
	HR(IUIAutomationElement_GetCurrentPattern(view, UIA_SelectionPatternId, (IUnknown**)&selection));
	CHECK(selection);
	const int modes[] = {XUI_SELECTION_SINGLE, XUI_SELECTION_MULTI, XUI_SELECTION_RANGE};
	const char* labels[] = {"single", "multi", "range"};
	int failures = 0;
	for (int i = 0; i < (int)ARRAYSIZE(modes); ++i) {
		OK(SendMessageW(window, PREPARE, modes[i], 0));
		IUIAutomationElement* first = named(client, view, L"First row");
		IUIAutomationElement* target = named(client, view, L"Original target");
		IUIAutomationSelectionItemPattern* a = selection_pattern(first);
		IUIAutomationSelectionItemPattern* b = selection_pattern(target);
		BOOL multiple = FALSE;
		HR(IUIAutomationSelectionPattern_get_CurrentCanSelectMultiple(selection, &multiple));
		CHECK(!!multiple == (i != 0));
		if (!check_selected_elements(selection, window, 1)) ++failures;
		/* A focusable UIA client may request SetFocus separately from AddToSelection. */
		OK(SendMessageW(window, ALLOW_FOCUS, 0, 0));
		HRESULT add = IUIAutomationSelectionItemPattern_AddToSelection(b);
		HRESULT repeat_add = IUIAutomationSelectionItemPattern_AddToSelection(b);
		if (add != (i ? S_OK : (HRESULT)UIA_E_INVALIDOPERATION) || repeat_add != add ||
			SendMessageW(window, READ_STATE, FIRST_SELECTED, 0) != 1 ||
			SendMessageW(window, READ_STATE, TARGET_SELECTED, 0) != (i != 0)) ++failures;
		if (i && !check_selected_elements(selection, window, 2)) ++failures;
		HRESULT remove = IUIAutomationSelectionItemPattern_RemoveFromSelection(a);
		HRESULT repeat_remove = IUIAutomationSelectionItemPattern_RemoveFromSelection(a);
		if (remove != S_OK || repeat_remove != S_OK || SendMessageW(window, READ_STATE, FIRST_SELECTED, 0) != 0 ||
			SendMessageW(window, READ_STATE, TARGET_SELECTED, 0) != (i != 0)) ++failures;
		HRESULT add_back = IUIAutomationSelectionItemPattern_AddToSelection(i ? a : b);
		if (add_back != S_OK || SendMessageW(window, READ_STATE, TARGET_SELECTED, 0) != 1 ||
			SendMessageW(window, READ_STATE, FIRST_SELECTED, 0) != (i != 0)) ++failures;
		int notices = (int)SendMessageW(window, READ_STATE, NOTICES, 0);
		int focus = (int)SendMessageW(window, READ_STATE, FOCUSED, 0);
		int scroll = (int)SendMessageW(window, READ_STATE, SCROLL, 0);
		if (notices != (i ? 3 : 2) || focus != 0 || scroll != 0 ||
			SendMessageW(window, READ_STATE, WIDGET_FOCUSED, 0) != 0) ++failures;
		printf("%s: add=%08lx/%08lx remove=%08lx/%08lx add back=%08lx notices=%d focus=%d scroll=%d\n",
			labels[i], (unsigned long)add, (unsigned long)repeat_add, (unsigned long)remove,
			(unsigned long)repeat_remove, (unsigned long)add_back, notices, focus, scroll);
		if (i) {
			BOOL selected = FALSE;
			HRESULT select = select_target(target, &selected);
			printf("%s nonfocusable Select: %08lx\n", labels[i], (unsigned long)select);
			if (select != S_OK || !selected || SendMessageW(window, READ_STATE, WIDGET_FOCUSED, 0) != 0 ||
				SendMessageW(window, READ_STATE, FIRST_SELECTED, 0) != 0 ||
				SendMessageW(window, READ_STATE, TARGET_SELECTED, 0) != 1 ||
				!check_selected_elements(selection, window, 1)) ++failures;
		}
		OK(SendMessageW(window, ENABLE_ROW, 0, 0));
		if (IUIAutomationSelectionItemPattern_AddToSelection(b) != (HRESULT)UIA_E_ELEMENTNOTENABLED) ++failures;
		OK(SendMessageW(window, ENABLE_ROW, 1, 0));
		OK(SendMessageW(window, REPLACE_NOW, 0, 0));
		if (IUIAutomationSelectionItemPattern_AddToSelection(b) != (HRESULT)UIA_E_ELEMENTNOTAVAILABLE ||
			IUIAutomationSelectionItemPattern_RemoveFromSelection(b) != (HRESULT)UIA_E_ELEMENTNOTAVAILABLE) ++failures;
		IUIAutomationSelectionItemPattern_Release(b);
		IUIAutomationSelectionItemPattern_Release(a);
		IUIAutomationElement_Release(target);
		IUIAutomationElement_Release(first);
	}
	IUIAutomationSelectionPattern_Release(selection);
	return failures;
}

static int wait_selection_event(int event, int column, LONG before)
{
	DWORD start = GetTickCount();
	while (InterlockedCompareExchange(&selection_events.counts[event][column], 0, 0) <= before) {
		if (GetTickCount() - start > 1000) return 0;
		Sleep(10);
	}
	return 1;
}

static int selection_event_cases(HWND window, IUIAutomation* client, IUIAutomationElement* view)
{
	OK(SendMessageW(window, PREPARE, XUI_SELECTION_MULTI, 0));
	OK(SendMessageW(window, ALLOW_FOCUS, 0, 0));
	IUIAutomationElement* first = named(client, view, L"First row");
	IUIAutomationElement* target = named(client, view, L"Original target");
	IUIAutomationSelectionItemPattern* a = selection_pattern(first);
	IUIAutomationSelectionItemPattern* b = selection_pattern(target);
	for (int i = 0; i < (int)ARRAYSIZE(selection_event_ids); ++i)
		HR(IUIAutomation_AddAutomationEventHandler(client, selection_event_ids[i], view, TreeScope_Descendants,
			NULL, &selection_events.handler));
	int added = SUCCEEDED(IUIAutomationSelectionItemPattern_AddToSelection(b)) && wait_selection_event(UIA_ADDED, 1, 0);
	int one_left = SUCCEEDED(IUIAutomationSelectionItemPattern_RemoveFromSelection(a)) && wait_selection_event(UIA_SELECTED, 1, 0);
	int removed = SUCCEEDED(IUIAutomationSelectionItemPattern_RemoveFromSelection(b)) && wait_selection_event(UIA_REMOVED, 1, 0);
	int first_added = SUCCEEDED(IUIAutomationSelectionItemPattern_AddToSelection(a)) && wait_selection_event(UIA_SELECTED, 0, 0);
	LONG before = InterlockedCompareExchange(&selection_events.counts[UIA_SELECTED][1], 0, 0);
	int selected = SUCCEEDED(IUIAutomationSelectionItemPattern_Select(b)) && wait_selection_event(UIA_SELECTED, 1, before);
	for (int i = 0; i < (int)ARRAYSIZE(selection_event_ids); ++i)
		HR(IUIAutomation_RemoveAutomationEventHandler(client, selection_event_ids[i], view, &selection_events.handler));
	printf("UIA item events: add=%d only remaining=%d remove=%d first added=%d select=%d\n",
		added, one_left, removed, first_added, selected);
	IUIAutomationSelectionItemPattern_Release(b);
	IUIAutomationSelectionItemPattern_Release(a);
	IUIAutomationElement_Release(target);
	IUIAutomationElement_Release(first);
	return !(added && one_left && removed && first_added && selected);
}

static DWORD WINAPI client_thread(void* user)
{
	HWND window = user;
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *view, *target;
	const int modes[] = {XUI_SELECTION_SINGLE, XUI_SELECTION_RANGE};
	int failures = 0;
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	CHECK(host);
	view = named(client, host, L"Virtual ListView audit");
	for (int i = 0; i < (int)ARRAYSIZE(modes); ++i) {
		BOOL offscreen, focusable, selected, focused;
		const char* mode = i ? "range" : "single";
		OK(SendMessageW(window, PREPARE, modes[i], 0));
		target = named(client, view, L"Original target");
		HR(IUIAutomationElement_get_CurrentIsOffscreen(target, &offscreen));
		HR(IUIAutomationElement_get_CurrentIsKeyboardFocusable(target, &focusable));
		CHECK(offscreen && focusable);
		/* A lookup below a flat row must not enumerate every other row. */
		IUIAutomationTreeWalker* walker = NULL;
		IUIAutomationElement* child = NULL;
		HR(IUIAutomation_get_RawViewWalker(client, &walker));
		int start = (int)SendMessageW(window, READ_STATE, TEXT_READS, 0);
		HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, target, &child));
		CHECK(!child);
		HR(IUIAutomationTreeWalker_GetLastChildElement(walker, target, &child));
		CHECK(!child);
		int leaf_reads = (int)SendMessageW(window, READ_STATE, TEXT_READS, 0) - start;
		printf("%s row first/last child: virtual reads=%d\n", mode, leaf_reads);
		CHECK(leaf_reads < 32);
		IUIAutomationTreeWalker_Release(walker);
		HR(select_target(target, &selected));
		CHECK(selected);
		HR(IUIAutomationElement_get_CurrentIsOffscreen(target, &offscreen));
		CHECK(!offscreen && SendMessageW(window, READ_STATE, SELECTED, 0) == TARGET &&
			SendMessageW(window, READ_STATE, FOCUSED, 0) == TARGET && SendMessageW(window, READ_STATE, NOTICES, 0) == 1);
		IUIAutomationElement_Release(target);

		OK(SendMessageW(window, PREPARE, modes[i], 1));
		target = named(client, view, L"Original target");
		HR(IUIAutomationElement_get_CurrentIsOffscreen(target, &offscreen));
		CHECK(offscreen);
		HRESULT hr = IUIAutomationElement_SetFocus(target);
		if (!interrupted_unchanged(window, mode, "UIA SetFocus", hr) || hr != (HRESULT)UIA_E_ELEMENTNOTAVAILABLE) ++failures;
		IUIAutomationElement_Release(target);

		target = named(client, view, L"Replacement target");
		HR(IUIAutomationElement_SetFocus(target));
		HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(target, &focused));
		CHECK(focused && SendMessageW(window, READ_STATE, SELECTED, 0) == 0);
		IUIAutomationElement_Release(target);

		OK(SendMessageW(window, PREPARE, modes[i], 1));
		int status = (int)SendMessageW(window, SELECT_ROW, 0, 0);
		if (!interrupted_unchanged(window, mode, "XUI selection action", status) || status != XUI_ERROR_NOT_FOUND) ++failures;

		OK(SendMessageW(window, PREPARE, modes[i], 1));
		target = named(client, view, L"Original target");
		IUIAutomationSelectionItemPattern* item = selection_pattern(target);
		hr = IUIAutomationSelectionItemPattern_Select(item);
		if (!interrupted_unchanged(window, mode, "UIA SelectionItem.Select", hr) || hr != (HRESULT)UIA_E_ELEMENTNOTAVAILABLE) ++failures;
		IUIAutomationSelectionItemPattern_Release(item);
		IUIAutomationElement_Release(target);
		target = named(client, view, L"Replacement target");
		HR(select_target(target, &selected));
		CHECK(selected && SendMessageW(window, READ_STATE, SELECTED, 0) == TARGET &&
			SendMessageW(window, READ_STATE, FOCUSED, 0) == TARGET);
		IUIAutomationElement_Release(target);

		OK(SendMessageW(window, PREPARE, modes[i], 0));
		target = named(client, view, L"Original target");
		item = selection_pattern(target);
		OK(SendMessageW(window, REPLACE_NOW, 0, 0));
		int before = (int)SendMessageW(window, READ_STATE, TEXT_READS, 0);
		hr = IUIAutomationSelectionItemPattern_get_CurrentIsSelected(item, &selected);
		HRESULT action = IUIAutomationSelectionItemPattern_Select(item);
		int reads = (int)SendMessageW(window, READ_STATE, TEXT_READS, 0) - before;
		printf("%s committed replacement: query=%08lx select=%08lx virtual reads=%d\n",
			mode, (unsigned long)hr, (unsigned long)action, reads);
		/* Windows may use its own cached property value after provider disconnection. */
		if ((FAILED(hr) && hr != (HRESULT)UIA_E_ELEMENTNOTAVAILABLE) ||
			action != (HRESULT)UIA_E_ELEMENTNOTAVAILABLE || reads != 0) ++failures;
		IUIAutomationSelectionItemPattern_Release(item);
		IUIAutomationElement_Release(target);
	}
	failures += selection_modes(window, client, view);
	failures += selection_event_cases(window, client, view);
	IUIAutomationElement_Release(view);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return failures ? 2 : 0;
}

int main(void)
{
	WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"XUI.ListView.UIA.Probe"};
	xui_list_view_desc_t desc = {.iSize = sizeof(desc), .iSelected = -1, .fItemHeight = 20};
	xui_test_recorder_t proxy;
	RECT rect;
	MSG message;
	setvbuf(stdout, NULL, _IONBF, 0);
	/* Desktop readers would otherwise contribute unrelated virtual text reads. */
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	wchar_t name[64];
	swprintf(name, ARRAYSIZE(name), L"XUI-ListView-UIA-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	CHECK(desktop && SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	CHECK(RegisterClassW(&wc));
	HWND window = CreateWindowW(wc.lpszClassName, L"ListView accessibility probe", WS_OVERLAPPEDWINDOW,
		20, 20, 260, 210, NULL, NULL, wc.hInstance, NULL);
	CHECK(window && GetClientRect(window, &rect));
	xuiTestRecorderInit(&proxy);
	OK(xuiTestCreate(&proxy.hooks, NULL, &context));
	OK(xuiSetViewportSize(context, rect.right, rect.bottom));
	OK(xuiListViewCreate(context, &list, &desc));
	OK(xuiSetRootWidget(context, list));
	OK(xuiWidgetSetRect(list, (xui_rect_t){0, 0, rect.right, rect.bottom}));
	OK(xuiWidgetSetAccessibleName(list, "Virtual ListView audit"));
	OK(xuiListViewSetSelect(list, on_select, NULL));
	bar = xuiScrollFrameGetVScrollBarWidget(xuiListViewGetFrameWidget(list));
	CHECK(bar);
	OK(xuiWidgetSetFocusable(bar, 0));
	OK(xuiLayout(context));
	OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, rect.right, rect.bottom}));
	ShowWindow(window, SW_SHOWNOACTIVATE);
	DWORD started = GetTickCount(), result;
	HANDLE thread = CreateThread(NULL, 0, client_thread, window, 0, NULL);
	CHECK(thread);
	while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
		CHECK(GetTickCount() - started < 20000);
		CHECK(MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT) != WAIT_FAILED);
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	CHECK(GetExitCodeThread(thread, &result));
	CloseHandle(thread);
	OK(xuiDestroyChecked(context));
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	return (int)result;
}
