#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdio.h>
#include <string.h>
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "Carousel UIA line %d: %s\n", __LINE__, #c); ExitProcess(1); } } while (0)
#define HR(c) do { HRESULT hr = (c); if (FAILED(hr)) { fprintf(stderr, "Carousel UIA line %d: HRESULT %08lx: %s\n", __LINE__, (unsigned long)hr, #c); ExitProcess(1); } } while (0)

enum { AUDIT_STATE = WM_APP + 1, AUDIT_KEY, AUDIT_ENABLED, AUDIT_INDICATORS, AUDIT_COUNT, AUDIT_DESTROY,
	AUDIT_MOUSE, AUDIT_CAPTURE, AUDIT_FOCUS, AUDIT_CONTENT_STATE, AUDIT_CLICKS, AUDIT_STRUCTURE };
static xui_context context;
static xui_widget carousel, markers[3], neighbor;
static int changes, clicks, structure_changes, failures, content;
static HDESK desktop;
static const wchar_t* slide_names[] = {L"First slide button", L"Second slide button", L"Third slide button"};

static void result(const char* label, int ok)
{
	printf("Carousel content: %s: %s\n", label, ok ? "passed" : "FAILED");
	if (!ok) ++failures;
}

static void changed(xui_widget widget, int old, int current, void* user)
{
	(void)widget;
	(void)old;
	(void)current;
	(void)user;
	++changes;
}

static void clicked(xui_widget widget, void* user)
{
	(void)widget;
	(void)user;
	++clicks;
}

static void accessibility_changed(xui_context owner, xui_widget widget,
	const xui_accessibility_event_t* event, void* user)
{
	(void)owner;
	(void)user;
	if (widget == carousel && event->iType == XUI_ACCESSIBLE_EVENT_TREE_CHANGED)
		++structure_changes;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	switch (message) {
	case AUDIT_STATE:
		printf("Carousel UIA: current=%d callbacks=%d (expected %d/%d)\n",
			xuiCarouselGetCurrent(carousel), changes, (int)wp, (int)lp);
		CHECK(xuiCarouselGetCurrent(carousel) == (int)wp && changes == (int)lp);
		for (int i = 0; i < 3; ++i) CHECK(xuiWidgetGetEffectiveVisible(markers[i]) == (i == (int)wp));
		return 0;
	case AUDIT_KEY:
		CHECK(xuiInputKeyDown(context, (int)wp, 0) == XUI_OK &&
			xuiInputKeyUp(context, (int)wp, 0) == XUI_OK && xuiDispatchPendingEvents(context) == XUI_OK);
		return 0;
	case AUDIT_ENABLED:
		CHECK(xuiWidgetSetEnabled(carousel, (int)wp) == XUI_OK);
		return 0;
	case AUDIT_INDICATORS:
		CHECK(xuiCarouselSetIndicatorsVisible(carousel, (int)wp) == XUI_OK);
		return 0;
	case AUDIT_COUNT:
		CHECK(xuiCarouselSetPageCount(carousel, (int)wp) == XUI_OK);
		return 0;
	case AUDIT_DESTROY:
		xuiWidgetDestroy(carousel);
		carousel = NULL;
		return 0;
	case AUDIT_MOUSE:
		CHECK((wp ? xuiInputPointerDown(context, 284, 90, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) :
			xuiInputPointerUp(context, 284, 90, XUI_POINTER_BUTTON_LEFT, 0)) == XUI_OK &&
			xuiDispatchPendingEvents(context) == XUI_OK);
		return 0;
	case AUDIT_CAPTURE:
		return xuiGetPointerCapture(context) == carousel;
	case AUDIT_FOCUS:
		return xuiGetFocusWidget(context) == (wp < 3 ? markers[wp] : wp == 3 ? carousel : wp == 4 ? neighbor : NULL);
	case AUDIT_CONTENT_STATE:
		if (wp == 0) CHECK(xuiWidgetSetVisible(markers[1], (int)lp) == XUI_OK);
		else if (wp == 1) CHECK(xuiWidgetRemoveFromParent(markers[1]) == XUI_OK);
		else if (wp == 2) CHECK(xuiCarouselAddPageChild(carousel, 1, markers[1]) == XUI_OK);
		else if (wp == 3) CHECK(xuiCarouselSetCurrent(carousel, (int)lp, 1) == XUI_OK);
		else for (int i = 0; i < 2; ++i) {
			CHECK(xuiWidgetRemoveFromParent(markers[i]) == XUI_OK);
			CHECK(xuiWidgetInsertBefore(xuiCarouselGetPageWidget(carousel, i), markers[i], i == 1 ? neighbor : NULL) == XUI_OK);
		}
		CHECK(xuiLayout(context) == XUI_OK);
		return xuiUpdate(context, 0);
	case AUDIT_CLICKS:
		return clicks;
	case AUDIT_STRUCTURE:
		return structure_changes;
	case WM_LBUTTONDOWN:
	case WM_LBUTTONUP:
		if (!content) break;
		CHECK((message == WM_LBUTTONDOWN ?
			xuiInputPointerDown(context, (short)LOWORD(lp), (short)HIWORD(lp), XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) :
			xuiInputPointerUp(context, (short)LOWORD(lp), (short)HIWORD(lp), XUI_POINTER_BUTTON_LEFT, 0)) == XUI_OK);
		CHECK(xuiDispatchPendingEvents(context) == XUI_OK);
		return 0;
	case WM_KEYDOWN:
	case WM_KEYUP:
		if (!content || wp != VK_TAB) break;
		CHECK((message == WM_KEYDOWN ? xuiInputKeyDown(context, XUI_KEY_TAB, 0) : xuiInputKeyUp(context, XUI_KEY_TAB, 0)) == XUI_OK);
		CHECK(xuiDispatchPendingEvents(context) == XUI_OK);
		return 0;
	}
	return DefWindowProcW(window, message, wp, lp);
}

static IUIAutomationElement* find_named(IUIAutomation* client, IUIAutomationElement* parent, const wchar_t* name)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* element = NULL;
	VARIANT value;

	VariantInit(&value);
	value.vt = VT_BSTR;
	value.bstrVal = SysAllocString(name);
	CHECK(value.bstrVal != NULL);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(parent, TreeScope_Descendants, condition, &element));
	IUIAutomationCondition_Release(condition);
	return element;
}

static void check_selected(IUIAutomation* client, IUIAutomationSelectionPattern* selection,
	IUIAutomationElement** pages, IUIAutomationSelectionItemPattern** items, int current, int count)
{
	IUIAutomationElementArray* array = NULL;
	IUIAutomationElement* selected = NULL;
	BOOL same = FALSE;
	int length = 0;

	HR(IUIAutomationSelectionPattern_GetCurrentSelection(selection, &array));
	CHECK(array != NULL);
	HR(IUIAutomationElementArray_get_Length(array, &length));
	CHECK(length == 1);
	HR(IUIAutomationElementArray_GetElement(array, 0, &selected));
	HR(IUIAutomation_CompareElements(client, selected, pages[current], &same));
	CHECK(same);
	IUIAutomationElement_Release(selected);
	IUIAutomationElementArray_Release(array);
	for (int i = 0; i < count; ++i) {
		BOOL state = FALSE;
		HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(items[i], &state));
		CHECK(!!state == (i == current));
	}
}

static BOOL same_element(IUIAutomation* client, IUIAutomationElement* a, IUIAutomationElement* b)
{
	BOOL same = FALSE;
	if (a && b) HR(IUIAutomation_CompareElements(client, a, b, &same));
	return same;
}

static BOOL named(IUIAutomationElement* element, const wchar_t* name)
{
	BSTR actual = NULL;
	BOOL match = FALSE;
	if (element) {
		HR(IUIAutomationElement_get_CurrentName(element, &actual));
		match = actual && wcscmp(actual, name) == 0;
	}
	SysFreeString(actual);
	return match;
}

static void release_element(IUIAutomationElement* element)
{
	if (element) IUIAutomationElement_Release(element);
}

static BOOL not_found(IUIAutomation* client, IUIAutomationElement* control, const wchar_t* name)
{
	IUIAutomationElement* found = find_named(client, control, name);
	release_element(found);
	return found == NULL;
}

static BOOL unavailable(IUIAutomationElement* element, IUIAutomationInvokePattern* invoke)
{
	BSTR name = NULL;
	HRESULT read, focus, action;
	if (!element || !invoke) return FALSE;
	read = IUIAutomationElement_get_CurrentName(element, &name);
	SysFreeString(name);
	focus = IUIAutomationElement_SetFocus(element);
	action = IUIAutomationInvokePattern_Invoke(invoke);
	printf("  retained Name/SetFocus/Invoke: %08lx/%08lx/%08lx\n",
		(unsigned long)read, (unsigned long)focus, (unsigned long)action);
	return read == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE && focus == read && action == read;
}

static void content_cases(HWND window, IUIAutomation* client, IUIAutomationElement* host, IUIAutomationElement* control,
	IUIAutomationElement** pages)
{
	IUIAutomationTreeWalker* walker = NULL;
	IUIAutomationElement *first = NULL, *last = NULL, *next = NULL, *prev = NULL, *parent = NULL, *leaf = NULL;
	IUIAutomationElement *initial[2], *active, *from_point = NULL, *restored;
	IUIAutomationInvokePattern* invoke[2] = {0};
	POINT point = {52, 48};
	BOOL focused = FALSE;
	int old_clicks, old_structure;

	/* Acquire real providers before parenting under Carousel so the baseline can exercise retained calls too. */
	for (int i = 0; i < 2; ++i) {
		initial[i] = find_named(client, host, slide_names[i]);
		CHECK(initial[i] != NULL);
		HR(IUIAutomationElement_GetCurrentPattern(initial[i], UIA_InvokePatternId, (IUnknown**)&invoke[i]));
		CHECK(invoke[i] != NULL);
	}
	CHECK(SendMessageW(window, AUDIT_CONTENT_STATE, 4, 0) == XUI_OK);
	HR(IUIAutomation_get_RawViewWalker(client, &walker));
	HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, control, &first));
	HR(IUIAutomationTreeWalker_GetLastChildElement(walker, control, &last));
	HR(IUIAutomationTreeWalker_GetNextSiblingElement(walker, pages[2], &next));
	if (next) HR(IUIAutomationTreeWalker_GetPreviousSiblingElement(walker, next, &prev));
	if (last) HR(IUIAutomationTreeWalker_GetParentElement(walker, last, &parent));
	if (last) HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, last, &leaf));
	result("first/last and both directions across the indicator/content boundary",
		same_element(client, first, pages[0]) && same_element(client, next, last) &&
		same_element(client, prev, pages[2]) && same_element(client, parent, control) && named(leaf, slide_names[0]));
	release_element(first); release_element(last); release_element(next);
	release_element(prev); release_element(parent); release_element(leaf);
	active = find_named(client, control, slide_names[0]);
	result("only active slide content is discoverable", same_element(client, active, initial[0]) &&
		not_found(client, control, slide_names[1]) && not_found(client, control, slide_names[2]));

	CHECK(ClientToScreen(window, &point));
	HR(IUIAutomation_ElementFromPoint(client, point, &from_point));
	if (from_point && !same_element(client, active, from_point)) {
		BSTR actual = NULL;
		HR(IUIAutomationElement_get_CurrentName(from_point, &actual));
		printf("  point resolved to '%ls'\n", actual ? actual : L"");
		SysFreeString(actual);
	}
	result("point lookup returns the same active button as traversal", same_element(client, active, from_point));
	release_element(active); release_element(from_point);
	old_clicks = (int)SendMessageW(window, AUDIT_CLICKS, 0, 0);
	SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(52, 48));
	SendMessageW(window, WM_LBUTTONUP, 0, MAKELPARAM(52, 48));
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(initial[0], &focused));
	result("mouse focuses and invokes the active button", focused && SendMessageW(window, AUDIT_FOCUS, 0, 0) &&
		SendMessageW(window, AUDIT_CLICKS, 0, 0) == old_clicks + 1);
	old_structure = (int)SendMessageW(window, AUDIT_STRUCTURE, 0, 0);
	CHECK(SendMessageW(window, AUDIT_CONTENT_STATE, 3, 1) == XUI_OK);
	CHECK(SendMessageW(window, AUDIT_CONTENT_STATE, 3, 1) == XUI_OK);
	result("slide switch publishes one tree invalidation, repeat publishes none",
		SendMessageW(window, AUDIT_STRUCTURE, 0, 0) == old_structure + 1);
	result("blur falls back to the selected indicator after slide switch",
		SendMessageW(window, AUDIT_FOCUS, 3, 0) &&
		SUCCEEDED(IUIAutomationElement_get_CurrentHasKeyboardFocus(pages[1], &focused)) && focused);
	restored = find_named(client, control, slide_names[1]);
	result("inactive slide's retained provider is unavailable", unavailable(initial[0], invoke[0]));
	result("switch replaces the discoverable slide", not_found(client, control, slide_names[0]) &&
		same_element(client, initial[1], restored) && not_found(client, control, slide_names[2]));
	release_element(restored);

	SendMessageW(window, WM_KEYDOWN, VK_TAB, 1);
	SendMessageW(window, WM_KEYUP, VK_TAB, 1);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(initial[1], &focused));
	result("Tab reaches the newly active native element", focused && SendMessageW(window, AUDIT_FOCUS, 1, 0));
	CHECK(SendMessageW(window, AUDIT_CONTENT_STATE, 0, 0) == XUI_OK);
	result("hidden focused child leaves discovery and clears focus", SendMessageW(window, AUDIT_FOCUS, 5, 0) &&
		not_found(client, control, slide_names[1]) && !not_found(client, control, L"Active sibling button"));
	result("hidden child's retained provider is unavailable", unavailable(initial[1], invoke[1]));
	CHECK(SendMessageW(window, AUDIT_CONTENT_STATE, 0, 1) == XUI_OK);
	restored = find_named(client, control, slide_names[1]);
	result("show restores the original provider", same_element(client, initial[1], restored));
	HR(IUIAutomationElement_SetFocus(initial[1]));
	release_element(restored);
	CHECK(SendMessageW(window, AUDIT_CONTENT_STATE, 1, 0) == XUI_OK);
	result("detaching removes the child and clears focus", SendMessageW(window, AUDIT_FOCUS, 5, 0) &&
		not_found(client, control, slide_names[1]) && !not_found(client, control, L"Active sibling button"));
	result("detached child's retained provider is unavailable", unavailable(initial[1], invoke[1]));
	CHECK(SendMessageW(window, AUDIT_CONTENT_STATE, 2, 0) == XUI_OK);
	restored = find_named(client, control, slide_names[1]);
	result("reattachment restores identity and a working Invoke pattern", same_element(client, initial[1], restored) &&
		SUCCEEDED(IUIAutomationInvokePattern_Invoke(invoke[1])) &&
		SendMessageW(window, AUDIT_CLICKS, 0, 0) == old_clicks + 2);
	CHECK(SendMessageW(window, AUDIT_CONTENT_STATE, 3, 0) == XUI_OK);
	release_element(restored);
	for (int i = 0; i < 2; ++i) {
		IUIAutomationInvokePattern_Release(invoke[i]);
		release_element(initial[i]);
	}
	IUIAutomationTreeWalker_Release(walker);
}

static DWORD WINAPI client_thread(void* user)
{
	HWND window = user;
	const wchar_t* names[] = {L"Page 1", L"Page 2", L"Page 3"};
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *control, *container = NULL, *pages[3];
	IUIAutomationSelectionPattern* selection = NULL;
	IUIAutomationSelectionItemPattern* items[3] = {0};
	IUnknown* invoke = NULL;
	CONTROLTYPEID type = 0;
	BOOL flag = FALSE;
	RECT bounds;

	CHECK(SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	CHECK(host != NULL);
	control = find_named(client, host, L"Audit Carousel");
	CHECK(control != NULL);
	HR(IUIAutomationElement_GetCurrentPattern(control, UIA_SelectionPatternId, (IUnknown**)&selection));
	CHECK(selection != NULL);
	HR(IUIAutomationElement_get_CurrentControlType(control, &type));
	CHECK(type == UIA_TabControlTypeId);
	HR(IUIAutomationSelectionPattern_get_CurrentIsSelectionRequired(selection, &flag));
	CHECK(flag);
	HR(IUIAutomationSelectionPattern_get_CurrentCanSelectMultiple(selection, &flag));
	CHECK(!flag);
	for (int i = 0; i < 3; ++i) {
		pages[i] = find_named(client, control, names[i]);
		CHECK(pages[i] != NULL);
		HR(IUIAutomationElement_get_CurrentControlType(pages[i], &type));
		CHECK(type == UIA_TabItemControlTypeId);
		HR(IUIAutomationElement_GetCurrentPattern(pages[i], UIA_SelectionItemPatternId, (IUnknown**)&items[i]));
		CHECK(items[i] != NULL);
	}
	HR(IUIAutomationElement_GetCurrentPattern(pages[1], UIA_InvokePatternId, &invoke));
	CHECK(invoke == NULL);
	HR(IUIAutomationSelectionItemPattern_get_CurrentSelectionContainer(items[1], &container));
	CHECK(container != NULL);
	HR(IUIAutomation_CompareElements(client, container, control, &flag));
	CHECK(flag);
	IUIAutomationElement_Release(container);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(pages[1], &bounds));
	CHECK(bounds.right > bounds.left && bounds.bottom > bounds.top);
	check_selected(client, selection, pages, items, 0, 3);
	if (content) {
		content_cases(window, client, host, control, pages);
		goto release;
	}
	SendMessageW(window, AUDIT_MOUSE, 1, 0);
	CHECK(SendMessageW(window, AUDIT_CAPTURE, 0, 0));
	HR(IUIAutomationSelectionItemPattern_Select(items[1]));
	CHECK(!SendMessageW(window, AUDIT_CAPTURE, 0, 0));
	SendMessageW(window, AUDIT_MOUSE, 0, 0);
	HR(IUIAutomationSelectionItemPattern_Select(items[1]));
	SendMessageW(window, AUDIT_STATE, 1, 1);
	check_selected(client, selection, pages, items, 1, 3);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(pages[1], &flag));
	CHECK(flag);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(control, &flag));
	CHECK(!flag);
	SendMessageW(window, AUDIT_KEY, XUI_KEY_END, 0);
	SendMessageW(window, AUDIT_STATE, 2, 2);
	check_selected(client, selection, pages, items, 2, 3);
	SendMessageW(window, AUDIT_ENABLED, 0, 0);
	CHECK(IUIAutomationSelectionItemPattern_Select(items[0]) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
	SendMessageW(window, AUDIT_STATE, 2, 2);
	SendMessageW(window, AUDIT_ENABLED, 1, 0);
	SendMessageW(window, AUDIT_INDICATORS, 0, 0);
	HR(IUIAutomationElement_get_CurrentIsOffscreen(pages[0], &flag));
	CHECK(flag);
	HR(IUIAutomationSelectionItemPattern_Select(items[0]));
	SendMessageW(window, AUDIT_STATE, 0, 3);
	check_selected(client, selection, pages, items, 0, 3);
	HR(IUIAutomationElement_SetFocus(pages[2]));
	SendMessageW(window, AUDIT_STATE, 2, 4);
	check_selected(client, selection, pages, items, 2, 3);
	SendMessageW(window, AUDIT_COUNT, 1, 0);
	SendMessageW(window, AUDIT_STATE, 0, 4);
	check_selected(client, selection, pages, items, 0, 1);
	CHECK(find_named(client, control, names[2]) == NULL);
	CHECK(IUIAutomationSelectionItemPattern_Select(items[2]) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	SendMessageW(window, AUDIT_DESTROY, 0, 0);
	CHECK(IUIAutomationSelectionItemPattern_Select(items[0]) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);

release:
	for (int i = 0; i < 3; ++i) {
		IUIAutomationSelectionItemPattern_Release(items[i]);
		IUIAutomationElement_Release(pages[i]);
	}
	IUIAutomationSelectionPattern_Release(selection);
	IUIAutomationElement_Release(control);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return 0;
}

int main(int argc, char** argv)
{
	WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.Carousel.UIA.Probe"};
	xui_carousel_desc_t desc = {.iSize = sizeof(desc), .iPageCount = 3, .bShowIndicators = 1};
	xui_test_proxy_state_t proxy;
	xui_widget root;
	HWND window;
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	WCHAR desktop_name[64];
	HANDLE thread;
	MSG message;
	DWORD started, result;
	const char* labels[] = {"First slide button", "Second slide button", "Third slide button"};

	content = argc == 2 && strcmp(argv[1], "--content") == 0;
	swprintf(desktop_name, sizeof(desktop_name) / sizeof(desktop_name[0]), L"XUI-Carousel-UIA-%lu", GetCurrentProcessId());
	desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	CHECK(desktop != NULL && SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	CHECK(RegisterClassW(&wc));
	window = CreateWindowW(wc.lpszClassName, L"Carousel accessibility probe", WS_OVERLAPPEDWINDOW,
		0, 0, 400, 250, NULL, NULL, wc.hInstance, NULL);
	CHECK(window != NULL);
	if (content)
		CHECK(SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW));
	xuiTestProxyInit(&proxy);
	CHECK(xuiCreate(&context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK &&
		xuiSetViewportSize(context, 360, 180) == XUI_OK && xuiWidgetCreate(context, &root) == XUI_OK &&
		xuiSetRootWidget(context, root) == XUI_OK && xuiCarouselCreate(context, &carousel, &desc) == XUI_OK &&
		xuiWidgetAddChild(root, carousel) == XUI_OK && xuiWidgetSetRect(carousel, (xui_rect_t){20, 20, 300, 140}) == XUI_OK &&
		xuiWidgetSetAccessibleName(carousel, "Audit Carousel") == XUI_OK && xuiCarouselSetChange(carousel, changed, NULL) == XUI_OK);
	for (int i = 0; i < 3; ++i) {
		if (content) {
			xui_button_desc_t button = {.iSize = sizeof(button), .sText = labels[i]};
			CHECK(xuiButtonCreate(context, &markers[i], &button) == XUI_OK &&
				xuiWidgetSetAccessibleName(markers[i], labels[i]) == XUI_OK &&
				xuiWidgetSetRect(markers[i], (xui_rect_t){10, 10, 110, 30}) == XUI_OK &&
				xuiButtonSetClick(markers[i], clicked, NULL) == XUI_OK);
		} else CHECK(xuiWidgetCreate(context, &markers[i]) == XUI_OK);
		if (content && i < 2) CHECK(xuiWidgetAddChild(root, markers[i]) == XUI_OK);
		else CHECK(xuiCarouselAddPageChild(carousel, i, markers[i]) == XUI_OK);
	}
	if (content) {
		xui_button_desc_t button = {.iSize = sizeof(button), .sText = "Active sibling button"};
		CHECK(xuiButtonCreate(context, &neighbor, &button) == XUI_OK &&
			xuiWidgetSetAccessibleName(neighbor, button.sText) == XUI_OK &&
			xuiWidgetSetRect(neighbor, (xui_rect_t){135, 10, 110, 30}) == XUI_OK &&
			xuiCarouselAddPageChild(carousel, 1, neighbor) == XUI_OK);
		CHECK(xuiSetAccessibilityEventCallback(context, accessibility_changed, NULL) == XUI_OK);
	}
	CHECK(xuiLayout(context) == XUI_OK &&
		xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, 360, 180}) == XUI_OK);
	started = GetTickCount();
	thread = CreateThread(NULL, 0, client_thread, window, 0, NULL);
	CHECK(thread != NULL);
	while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
		CHECK(GetTickCount() - started < 20000);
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
	if (!content) puts("Carousel UIA: required single selection, Select/SetFocus, keyboard, disabled and hidden indicators, stale providers passed");
	else printf("Carousel UIA content: %d failures\n", failures);
	return failures ? 1 : 0;
}
