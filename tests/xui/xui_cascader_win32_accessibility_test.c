#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdio.h>

#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "Cascader UIA line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { \
	fprintf(stderr, "Cascader UIA line %d: %08lx: %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(2); } } while (0)
#define OK(c) CHECK((c) == XUI_OK)

enum { WIDTH = 400, HEIGHT = 240 };
enum { AUDIT_KEY = WM_APP + 1, AUDIT_POINTER, AUDIT_REPLACE, AUDIT_STATE };
enum { BRANCH, OTHER, FIRST, DISABLED, MIDDLE, LAST, OTHER_LEAF };
static const xui_cascader_item_t options[] = {
	{"Branch A", 1, -1, 0, NULL}, {"Branch B", 2, -1, 0, NULL},
	{"First leaf", 11, BRANCH, XUI_CASCADER_ITEM_LEAF, NULL},
	{"Blocked leaf", 12, BRANCH, XUI_CASCADER_ITEM_LEAF | XUI_CASCADER_ITEM_DISABLED, NULL},
	{"Middle leaf", 13, BRANCH, XUI_CASCADER_ITEM_LEAF, NULL},
	{"Last leaf", 14, BRANCH, XUI_CASCADER_ITEM_LEAF, NULL},
	{"Other leaf", 21, OTHER, XUI_CASCADER_ITEM_LEAF, NULL}
};
static xui_context context;
static xui_widget owner, panel;
static int changes;

static void changed(xui_widget widget, int leaf, const int* path, int depth, void* user)
{
	(void)user;
	CHECK(widget == owner && !xuiCascaderIsOpen(owner) && xuiGetFocusWidget(context) == owner);
	CHECK(xuiCascaderGetSelectedLeaf(owner) == leaf && path[depth - 1] == xuiCascaderGetItem(owner, leaf)->iValue);
	++changes;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	switch (message) {
	case AUDIT_KEY:
		OK(xuiInputKeyDown(context, (int)wp, 0));
		OK(xuiInputKeyUp(context, (int)wp, 0));
		OK(xuiDispatchPendingEvents(context));
		return 1;
	case AUDIT_POINTER: {
		xui_rect_t row = xuiCascaderGetItemRect(owner, 0, (int)wp);
		xui_rect_t world = xuiWidgetGetWorldRect(panel);
		OK(xuiInputPointerMove(context, (int)(world.fX + row.fX + 8), (int)(world.fY + row.fY + 8), 0));
		OK(xuiDispatchPendingEvents(context));
		return 1;
	}
	case AUDIT_REPLACE: {
		const xui_cascader_item_t replacement = {"Replacement choice", 99, -1, XUI_CASCADER_ITEM_LEAF, NULL};
		CHECK(xuiCascaderIsOpen(owner));
		OK(xuiCascaderSetItems(owner, &replacement, 1));
		OK(xuiLayout(context));
		return 1;
	}
	case AUDIT_STATE:
		CHECK(xuiCascaderGetSelectedLeaf(owner) + 1 == (int)wp && changes == (int)lp);
		return 1;
	default:
		return DefWindowProcW(window, message, wp, lp);
	}
}

static IUIAutomationElement* find_named(IUIAutomation* client, IUIAutomationElement* parent, const wchar_t* name)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* result = NULL;
	VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
	CHECK(value.bstrVal != NULL);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(parent, TreeScope_Descendants, condition, &result));
	IUIAutomationCondition_Release(condition);
	return result;
}

static void* pattern(IUIAutomationElement* element, PATTERNID id)
{
	IUnknown* result = NULL;
	CHECK(element != NULL);
	HR(IUIAutomationElement_GetCurrentPattern(element, id, &result));
	return result;
}

static void expect_focus(IUIAutomationElement* element, BOOL expected)
{
	BOOL focused;
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(element, &focused));
	CHECK(!!focused == !!expected);
}

static void expect_visibility(IUIAutomationElement* element, BOOL expected)
{
	BOOL offscreen;
	RECT bounds;
	HR(IUIAutomationElement_get_CurrentIsOffscreen(element, &offscreen));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(element, &bounds));
	CHECK(!!offscreen != !!expected);
	CHECK((bounds.right > bounds.left && bounds.bottom > bounds.top) == !!expected);
}

static void expect_retired(IUIAutomationInvokePattern* invoke)
{
	HRESULT result = IUIAutomationInvokePattern_Invoke(invoke);
	if (result != (HRESULT)UIA_E_ELEMENTNOTAVAILABLE)
		fprintf(stderr, "Retired Cascader row Invoke returned %08lx\n", (unsigned long)result);
	CHECK(result == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
}

static void expect_replaced_identity(IUIAutomation* client, IUIAutomationElement* old, IUIAutomationElement* fresh)
{
	BOOL same = TRUE;
	HRESULT result = IUIAutomation_CompareElements(client, old, fresh, &same);
	CHECK(result == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE || (SUCCEEDED(result) && !same));
}

static DWORD WINAPI run_client(void* user)
{
	HWND window = user;
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *combo, *list, *branch, *other, *first, *blocked, *middle, *last, *fresh, *replacement;
	IUIAutomationElement *live_list, *replaced_list;
	IUIAutomationExpandCollapsePattern* expand;
	IUIAutomationInvokePattern *invoke_branch, *invoke_other, *invoke_first, *invoke_fresh;
	IUIAutomationScrollItemPattern* scroll;
	IUIAutomationSelectionItemPattern* select;
	BOOL enabled, same, selected;
	CONTROLTYPEID role;
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	CHECK(host != NULL);
	combo = find_named(client, host, L"Choose a location");
	CHECK(combo != NULL && find_named(client, host, L"Branch A") == NULL);
	expand = pattern(combo, UIA_ExpandCollapsePatternId);
	CHECK(expand != NULL);
	HR(IUIAutomationExpandCollapsePattern_Expand(expand));
	branch = find_named(client, host, L"Branch A");
	CHECK(branch != NULL && "expanded Cascader row missing from native tree");
	list = find_named(client, host, L"Cascader options");
	CHECK(list != NULL && find_named(client, host, L"First leaf") == NULL);
	HR(IUIAutomationElement_get_CurrentControlType(branch, &role));
	CHECK(role == UIA_ListItemControlTypeId);
	expect_visibility(branch, TRUE);
	expect_focus(branch, TRUE);
	expect_focus(list, FALSE);
	invoke_branch = pattern(branch, UIA_InvokePatternId);
	CHECK(invoke_branch != NULL && pattern(branch, UIA_SelectionItemPatternId) == NULL);
	HR(IUIAutomationInvokePattern_Invoke(invoke_branch));
	first = find_named(client, list, L"First leaf");
	blocked = find_named(client, list, L"Blocked leaf");
	middle = find_named(client, list, L"Middle leaf");
	last = find_named(client, list, L"Last leaf");
	CHECK(first != NULL && blocked != NULL && middle != NULL && last != NULL);
	expect_focus(first, TRUE);
	expect_visibility(first, TRUE);
	expect_visibility(blocked, TRUE);
	HR(IUIAutomationElement_get_CurrentIsEnabled(blocked, &enabled));
	CHECK(!enabled && pattern(blocked, UIA_InvokePatternId) == NULL);
	expect_visibility(last, FALSE);
	CHECK(SendMessageW(window, AUDIT_KEY, XUI_KEY_DOWN, 0));
	expect_focus(middle, TRUE);
	expect_visibility(middle, TRUE);
	scroll = pattern(last, UIA_ScrollItemPatternId);
	CHECK(scroll != NULL);
	HR(IUIAutomationScrollItemPattern_ScrollIntoView(scroll));
	expect_visibility(last, TRUE);
	expect_focus(middle, TRUE);
	HR(IUIAutomationElement_SetFocus(last));
	expect_focus(last, TRUE);
	CHECK(SendMessageW(window, AUDIT_POINTER, OTHER, 0));
	other = find_named(client, list, L"Branch B");
	CHECK(other != NULL);
	expect_focus(other, TRUE);
	invoke_other = pattern(other, UIA_InvokePatternId);
	invoke_first = pattern(first, UIA_InvokePatternId);
	CHECK(invoke_other != NULL && invoke_first != NULL);
	HR(IUIAutomationInvokePattern_Invoke(invoke_other));
	CHECK(find_named(client, list, L"First leaf") == NULL);
	expect_retired(invoke_first);
	HR(IUIAutomationInvokePattern_Invoke(invoke_branch));
	IUIAutomationElement_Release(last);
	last = find_named(client, list, L"Last leaf");
	select = pattern(last, UIA_SelectionItemPatternId);
	CHECK(select != NULL);
	HR(IUIAutomationSelectionItemPattern_Select(select));
	CHECK(SendMessageW(window, AUDIT_STATE, LAST + 1, 1));
	expect_focus(combo, TRUE);
	expect_retired(invoke_branch);
	HR(IUIAutomationExpandCollapsePattern_Expand(expand));
	fresh = find_named(client, host, L"Branch A");
	CHECK(fresh != NULL);
	expect_replaced_identity(client, branch, fresh);
	expect_retired(invoke_branch);
	IUIAutomationSelectionItemPattern_Release(select);
	IUIAutomationElement_Release(last);
	last = find_named(client, host, L"Last leaf");
	select = pattern(last, UIA_SelectionItemPatternId);
	CHECK(select != NULL);
	HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(select, &selected));
	CHECK(selected);
	invoke_fresh = pattern(fresh, UIA_InvokePatternId);
	live_list = find_named(client, host, L"Cascader options");
	CHECK(live_list != NULL);
	CHECK(invoke_fresh != NULL && SendMessageW(window, AUDIT_REPLACE, 0, 0));
	replacement = find_named(client, host, L"Replacement choice");
	replaced_list = find_named(client, host, L"Cascader options");
	CHECK(replacement != NULL && replaced_list != NULL);
	expect_focus(replacement, TRUE);
	expect_replaced_identity(client, fresh, replacement);
	HR(IUIAutomation_CompareElements(client, live_list, replaced_list, &same));
	CHECK(same);
	expect_retired(invoke_fresh);
	CHECK(SendMessageW(window, AUDIT_STATE, 0, 1));
	CHECK(SendMessageW(window, AUDIT_KEY, XUI_KEY_ENTER, 0));
	CHECK(SendMessageW(window, AUDIT_STATE, 1, 2));

	IUIAutomationInvokePattern_Release(invoke_fresh);
	IUIAutomationInvokePattern_Release(invoke_first);
	IUIAutomationInvokePattern_Release(invoke_other);
	IUIAutomationInvokePattern_Release(invoke_branch);
	IUIAutomationSelectionItemPattern_Release(select);
	IUIAutomationScrollItemPattern_Release(scroll);
	IUIAutomationExpandCollapsePattern_Release(expand);
	IUIAutomationElement* elements[] = {replaced_list, live_list, replacement, fresh, last, middle, blocked, first, other, branch, list, combo, host};
	for (size_t i = 0; i < sizeof(elements) / sizeof(*elements); ++i) IUIAutomationElement_Release(elements[i]);
	IUIAutomation_Release(client);
	CoUninitialize();
	puts("PASS: Cascader native rows, focus and scrolling, disabled state, branch and leaf actions, retired identities");
	return 0;
}

int main(void)
{
	wchar_t desktop_name[64];
	swprintf(desktop_name, sizeof(desktop_name) / sizeof(*desktop_name), L"XUI-Cascader-%lu", GetCurrentProcessId());
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	HDESK desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	CHECK(desktop != NULL && SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"XUI.Cascader.Audit"};
	CHECK(RegisterClassW(&wc));
	RECT size = {0, 0, WIDTH, HEIGHT};
	CHECK(AdjustWindowRect(&size, WS_OVERLAPPEDWINDOW, FALSE));
	HWND window = CreateWindowW(wc.lpszClassName, L"Cascader audit", WS_OVERLAPPEDWINDOW, 0, 0,
		size.right - size.left, size.bottom - size.top, NULL, NULL, wc.hInstance, NULL);
	CHECK(window != NULL);
	xui_test_proxy_state_t proxy;
	xui_widget root;
	const xui_cascader_desc_t desc = {.iSize = sizeof(desc), .arrItems = options, .iItemCount = sizeof(options) / sizeof(*options),
		.sPlaceholder = "Choose a location", .fItemHeight = 28, .fColumnWidth = 120, .fPopupHeight = 60};
	xuiTestProxyInit(&proxy);
	OK(xuiCreate(&context));
	OK(xuiSetProxy(context, &proxy.tProxy));
	OK(xuiSetViewportSize(context, WIDTH, HEIGHT));
	OK(xuiWidgetCreate(context, &root));
	OK(xuiSetRootWidget(context, root));
	OK(xuiCascaderCreate(context, &owner, &desc));
	OK(xuiWidgetAddChild(root, owner));
	OK(xuiWidgetSetRect(owner, (xui_rect_t){24, 20, 176, 30}));
	OK(xuiCascaderSetChange(owner, changed, NULL));
	panel = xuiCascaderGetPanelWidget(owner);
	OK(xuiSetFocusWidget(context, owner));
	OK(xuiLayout(context));
	OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	ShowWindow(window, SW_SHOWNOACTIVATE);

	HANDLE thread = CreateThread(NULL, 0, run_client, window, 0, NULL);
	CHECK(thread != NULL);
	DWORD start = GetTickCount(), result;
	while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
		MSG message;
		CHECK(GetTickCount() - start < 20000);
		(void)MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT);
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
		OK(xuiLayout(context));
	}
	CHECK(GetExitCodeThread(thread, &result) && result == 0);
	CloseHandle(thread);
	xuiDestroy(context);
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	return 0;
}
