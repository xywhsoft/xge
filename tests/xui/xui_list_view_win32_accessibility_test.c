/* Live UI Automation client for focus and selection of a virtual ListView row. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#include <stdio.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "ListView UIA line %d: %s\n", __LINE__, #c); ExitProcess(1); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr, "ListView UIA line %d: %08lx: %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(1); } } while (0)
#define OK(c) CHECK((c) == XUI_OK)

enum { ROWS = 1024, TARGET = 52, TOUCH = 42, PREPARE = WM_APP + 1, READ_STATE, SELECT_ROW, REPLACE_NOW };
enum { SELECTED, FOCUSED, NOTICES, CANCELS, TEXT_READS };

static xui_context context;
static xui_widget list, bar;
static int calls, cancels, replacement, text_reads;

static const char* row_text(xui_widget widget, int index, void* user)
{
	(void)widget;
	CHECK(index >= 0 && index < ROWS);
	++text_reads;
	return index == TARGET ? (user ? "Replacement target" : "Original target") : "Other row";
}

static void on_select(xui_widget widget, int index, void* user)
{
	(void)user;
	CHECK(widget == list && index == TARGET);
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
	if (message == READ_STATE) {
		switch (wp) {
		case SELECTED: return xuiListViewGetSelected(list);
		case FOCUSED: return xuiListViewGetFocusIndex(list);
		case NOTICES: return calls;
		case CANCELS: return cancels;
		case TEXT_READS: return text_reads;
		}
	}
	if (message == PREPARE) {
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
	xui_test_proxy_state_t proxy;
	RECT rect;
	MSG message;
	setvbuf(stdout, NULL, _IONBF, 0);
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	CHECK(RegisterClassW(&wc));
	HWND window = CreateWindowW(wc.lpszClassName, L"ListView accessibility probe", WS_OVERLAPPEDWINDOW,
		20, 20, 260, 210, NULL, NULL, wc.hInstance, NULL);
	CHECK(window && GetClientRect(window, &rect));
	xuiTestProxyInit(&proxy);
	OK(xuiCreate(&context));
	OK(xuiSetProxy(context, &proxy.tProxy));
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
	return (int)result;
}
