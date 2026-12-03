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

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "ComboBox UIA line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { \
	fprintf(stderr, "ComboBox UIA line %d: %08lx: %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(2); } } while (0)
#define OK(c) CHECK((c) == XUI_OK)
#define RELEASE(p) IUnknown_Release((IUnknown*)(p))

enum { WIDTH = 400, HEIGHT = 240 };
enum { FIRST, DIVIDER, DISABLED, SECOND, LAST };
enum { AUDIT_HOVER = WM_APP + 1, AUDIT_REPLACE, AUDIT_STATE };
static const xui_combobox_item_t options[] = {
	{.sText="First choice", .iValue=10, .bEnabled=1},
	{.bSeparator=1},
	{.sText="Disabled choice", .iValue=20},
	{.sText="Second choice", .iValue=30, .bEnabled=1},
	{.sText="Last choice", .iValue=40, .bEnabled=1},
};
static const xui_combobox_item_t replacement[] = {
	{.sText="Replacement choice", .iValue=99, .bEnabled=1}
};
static xui_context context;
static xui_widget combo, menu;
static int commits, list_events, reopen_on_select;

static void on_select(xui_widget widget, int index, int value, void* user)
{
	(void)user;
	CHECK(widget == combo && xuiComboBoxGetSelected(combo) == index);
	CHECK(xuiComboBoxGetSelectedValue(combo) == value);
	++commits;
	if (reopen_on_select) {
		OK(xuiComboBoxClose(combo));
		OK(xuiComboBoxOpen(combo));
	}
}

static void on_event(xui_context ctx, xui_widget widget, const xui_accessibility_event_t* event, void* user)
{
	(void)ctx;
	(void)user;
	if (widget == menu && event->iType == XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED) ++list_events;
}

static void setup(xui_test_proxy_state_t* proxy)
{
	xui_widget root;
	const xui_combobox_desc_t desc = {.iSize=sizeof(desc), .arrItemData=options,
		.iItemCount=sizeof(options)/sizeof(*options), .iSelected=FIRST,
		.sPlaceholder="Choose a value", .fItemHeight=25, .fPopupMaxHeight=160};
	xuiTestProxyInit(proxy);
	OK(xuiCreate(&context));
	OK(xuiSetProxy(context, &proxy->tProxy));
	OK(xuiSetViewportSize(context, WIDTH, HEIGHT));
	OK(xuiWidgetCreate(context, &root));
	OK(xuiSetRootWidget(context, root));
	OK(xuiComboBoxCreate(context, &combo, &desc));
	OK(xuiWidgetAddChild(root, combo));
	OK(xuiWidgetSetRect(combo, (xui_rect_t){24, 20, 176, 30}));
	OK(xuiComboBoxSetSelect(combo, on_select, NULL));
	menu = xuiComboBoxGetMenuWidget(combo);
	CHECK(menu != NULL);
	OK(xuiWidgetSetAccessibleName(xuiComboBoxGetPopupWidget(combo), "Popup chrome"));
	OK(xuiSetFocusWidget(context, combo));
	OK(xuiLayout(context));
}

static xui_accessible_node_t node(xui_widget widget, int index)
{
	xui_accessible_node_t value = {.iSize=sizeof(value)};
	OK(xuiWidgetGetAccessibleNode(widget, index, &value));
	return value;
}

static int run_model(void)
{
	xui_test_proxy_state_t proxy;
	setup(&proxy);
	OK(xuiComboBoxOpen(combo));
	OK(xuiLayout(context));
	CHECK(node(menu, 0).iRole == XUI_ACCESSIBLE_ROLE_LIST);
	CHECK(xuiWidgetGetAccessibleNodeCount(menu) == 6);
	CHECK(node(menu, DIVIDER+1).iRole == XUI_ACCESSIBLE_ROLE_SEPARATOR);
	CHECK(node(menu, FIRST+1).iState & XUI_ACCESSIBLE_STATE_SELECTED);
	OK(xuiSetAccessibilityEventCallback(context, on_event, NULL));
	OK(xuiMenuSetHoverIndex(menu, SECOND));
	OK(xuiUpdate(context, 0));
	xui_accessible_node_t second = node(menu, SECOND+1), disabled = node(menu, DISABLED+1);
	CHECK(second.iRole == XUI_ACCESSIBLE_ROLE_LIST_ITEM &&
		(second.iState & XUI_ACCESSIBLE_STATE_FOCUSED) && !(second.iState & XUI_ACCESSIBLE_STATE_SELECTED));
	CHECK(list_events == 0);
	CHECK(xuiWidgetPerformAccessibleAction(menu, disabled.iId, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL) != XUI_OK);
	CHECK(xuiWidgetPerformAccessibleAction(menu, second.iId, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL) != XUI_OK);
	OK(xuiWidgetPerformAccessibleAction(menu, second.iId, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL));
	OK(xuiUpdate(context, 0));
	printf("model list selection events after one commit: %d\n", list_events);
	CHECK((node(menu, SECOND+1).iState & XUI_ACCESSIBLE_STATE_SELECTED) && list_events == 1);
	CHECK(xuiComboBoxIsOpen(combo) && commits == 1 && !strcmp(xuiComboBoxGetText(combo), "Second choice"));
	OK(xuiWidgetPerformAccessibleAction(menu, second.iId, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL));
	OK(xuiUpdate(context, 0));
	CHECK(commits == 1 && list_events == 1);
	int enabled[] = {1, 1, 0, 0, 1};
	OK(xuiComboBoxSetEnabledItems(combo, enabled, 5));
	OK(xuiUpdate(context, 0));
	CHECK(xuiComboBoxGetSelected(combo) == -1 && list_events == 2);
	CHECK(node(menu, SECOND+1).iId == second.iId && !(node(menu, SECOND+1).iState & XUI_ACCESSIBLE_STATE_SELECTED));
	OK(xuiComboBoxSetItemData(combo, options, 5));
	OK(xuiComboBoxClose(combo));
	CHECK(xuiWidgetGetAccessibleNodeCount(menu) == 0);
	OK(xuiComboBoxOpen(combo));
	CHECK(xuiWidgetPerformAccessibleAction(menu, second.iId, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL) == XUI_ERROR_NOT_FOUND);
	second = node(menu, SECOND+1);
	reopen_on_select = 1;
	OK(xuiWidgetPerformAccessibleAction(menu, second.iId, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL));
	CHECK(commits == 2 && xuiComboBoxIsOpen(combo) && node(menu, SECOND+1).iId != second.iId);
	reopen_on_select = 0;
	OK(xuiComboBoxClose(combo));
	OK(xuiComboBoxSetMode(combo, XUI_COMBOBOX_MODE_EDIT));
	OK(xuiComboBoxOpen(combo));
	OK(xuiComboBoxSetText(combo, "Typed text"));
	CHECK(xuiComboBoxGetSelected(combo) == -1 && !(node(menu, SECOND+1).iState & XUI_ACCESSIBLE_STATE_SELECTED));
	OK(xuiWidgetPerformAccessibleAction(menu, node(menu, FIRST+1).iId, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL));
	CHECK(commits == 3 && !strcmp(xuiComboBoxGetText(combo), "First choice"));
	uint64_t before = node(menu, FIRST+1).iId;
	OK(xuiComboBoxSetItemData(combo, replacement, 1));
	CHECK(node(menu, FIRST+1).iId != before);
	CHECK(xuiWidgetPerformAccessibleAction(menu, before, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL) == XUI_ERROR_NOT_FOUND);
	xuiDestroy(context);
	puts("PASS: provider roles, commit vs hover, disabled/activation guards, events, reentry, editable and replacement");
	return 0;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	switch (message) {
	case AUDIT_HOVER:
		OK(xuiMenuSetHoverIndex(menu, (int)wp));
		OK(xuiLayout(context));
		return 1;
	case AUDIT_REPLACE:
		OK(xuiComboBoxSetItemData(combo, replacement, 1));
		OK(xuiLayout(context));
		return 1;
	case AUDIT_STATE:
		CHECK(xuiComboBoxGetSelected(combo) == (int)wp && commits == (int)lp && xuiComboBoxIsOpen(combo));
		return 1;
	default:
		return DefWindowProcW(window, message, wp, lp);
	}
}

static IUIAutomationElement* find_named(IUIAutomation* client, IUIAutomationElement* parent,
	enum TreeScope scope, const wchar_t* name, int count)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElementArray* elements = NULL;
	IUIAutomationElement* result = NULL;
	VARIANT value = {.vt=VT_BSTR, .bstrVal=SysAllocString(name)};
	int actual;
	CHECK(value.bstrVal != NULL);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindAll(parent, scope, condition, &elements));
	HR(IUIAutomationElementArray_get_Length(elements, &actual));
	if (actual != count) fwprintf(stderr, L"Name '%ls': got %d, expected %d\n", name, actual, count);
	CHECK(actual == count);
	if (actual) HR(IUIAutomationElementArray_GetElement(elements, 0, &result));
	RELEASE(elements);
	RELEASE(condition);
	return result;
}

static void* pattern(IUIAutomationElement* element, PATTERNID id)
{
	IUnknown* result = NULL;
	HR(IUIAutomationElement_GetCurrentPattern(element, id, &result));
	return result;
}

static void same_element(IUIAutomation* client, IUIAutomationElement* a, IUIAutomationElement* b, BOOL expected)
{
	BOOL same = FALSE;
	CHECK(a != NULL && b != NULL);
	HR(IUIAutomation_CompareElements(client, a, b, &same));
	CHECK(!!same == !!expected);
}

typedef struct { size_t count; LONG data[16]; } runtime_id;

static runtime_id identity(IUIAutomationElement* element)
{
	runtime_id id = {0};
	SAFEARRAY* array = NULL;
	LONG low, high, *data;
	HR(IUIAutomationElement_GetRuntimeId(element, &array));
	CHECK(array && SafeArrayGetDim(array) == 1);
	HR(SafeArrayGetLBound(array, 1, &low));
	HR(SafeArrayGetUBound(array, 1, &high));
	CHECK(high >= low && (LONGLONG)high - low < (LONGLONG)(sizeof(id.data)/sizeof(*id.data)));
	id.count = (size_t)((LONGLONG)high - low + 1);
	HR(SafeArrayAccessData(array, (void**)&data));
	memcpy(id.data, data, id.count * sizeof(*data));
	HR(SafeArrayUnaccessData(array));
	HR(SafeArrayDestroy(array));
	return id;
}

static void expect_selection(IUIAutomation* client, IUIAutomationSelectionPattern* selection, IUIAutomationElement* expected)
{
	IUIAutomationElementArray* items = NULL;
	int count;
	HR(IUIAutomationSelectionPattern_GetCurrentSelection(selection, &items));
	HR(IUIAutomationElementArray_get_Length(items, &count));
	CHECK(count == !!expected);
	if (expected) {
		IUIAutomationElement* item = NULL;
		HR(IUIAutomationElementArray_GetElement(items, 0, &item));
		same_element(client, item, expected, TRUE);
		RELEASE(item);
	}
	RELEASE(items);
}

static int provider_only;
static DWORD WINAPI run_client(void* user)
{
	HWND window = user;
	IUIAutomation *client = NULL;
	IUIAutomationElement *host = NULL, *owner, *list, *first, *second, *disabled, *parent = NULL, *fresh, *fresh_list, *new_row;
	IUIAutomationTreeWalker *raw = NULL;
	IUIAutomationExpandCollapsePattern* expand;
	IUIAutomationSelectionPattern* selection;
	IUIAutomationSelectionItemPattern *select, *blocked, *fresh_select;
	CONTROLTYPEID role;
	BOOL flag;
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	CHECK(host != NULL);
	owner = find_named(client, host, TreeScope_Descendants, L"Choose a value", 1);
	find_named(client, host, TreeScope_Descendants, L"ComboBox options", 0);
	expand = pattern(owner, UIA_ExpandCollapsePatternId);
	CHECK(expand != NULL);
	HR(IUIAutomationExpandCollapsePattern_Expand(expand));
	/* Assert the old exposed role as well, so the A-side failure identifies the topology gap. */
	first = find_named(client, host, TreeScope_Descendants, L"First choice", 1);
	HR(IUIAutomationElement_get_CurrentControlType(first, &role));
	printf("open first row control type=%d (ListItem=%d)\n", role, UIA_ListItemControlTypeId);
	CHECK(role == UIA_ListItemControlTypeId);
	list = find_named(client, host, TreeScope_Descendants, L"ComboBox options", 1);
	HR(IUIAutomationElement_get_CurrentControlType(list, &role));
	CHECK(role == UIA_ListControlTypeId);
	second = find_named(client, list, TreeScope_Children, L"Second choice", 1);
	disabled = find_named(client, list, TreeScope_Children, L"Disabled choice", 1);
	selection = pattern(list, UIA_SelectionPatternId);
	select = pattern(second, UIA_SelectionItemPatternId);
	blocked = pattern(disabled, UIA_SelectionItemPatternId);
	CHECK(selection != NULL && select != NULL && blocked != NULL && pattern(second, UIA_InvokePatternId) == NULL);
	HR(IUIAutomationSelectionPattern_get_CurrentCanSelectMultiple(selection, &flag));
	CHECK(!flag);
	HR(IUIAutomationSelectionPattern_get_CurrentIsSelectionRequired(selection, &flag));
	CHECK(!flag);
	HR(IUIAutomationSelectionItemPattern_get_CurrentSelectionContainer(select, &parent));
	same_element(client, parent, list, TRUE);
	RELEASE(parent);
	parent = NULL;
	if (!provider_only) {
		HR(IUIAutomation_get_RawViewWalker(client, &raw));
		HR(IUIAutomationTreeWalker_GetParentElement(raw, list, &parent));
		same_element(client, parent, owner, TRUE);
		RELEASE(parent);
		parent = find_named(client, owner, TreeScope_Children, L"ComboBox options", 1);
		same_element(client, parent, list, TRUE);
		RELEASE(parent);
		parent = NULL;
		HR(IUIAutomationTreeWalker_GetLastChildElement(raw, owner, &parent));
		same_element(client, parent, list, TRUE);
		RELEASE(parent);
		find_named(client, host, TreeScope_Descendants, L"Popup chrome", 0);
	}
	expect_selection(client, selection, first);
	CHECK(SendMessageW(window, AUDIT_HOVER, SECOND, 0));
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(second, &flag));
	CHECK(flag);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(list, &flag));
	CHECK(!flag);
	HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(select, &flag));
	CHECK(!flag);
	expect_selection(client, selection, first);
	CHECK(IUIAutomationSelectionItemPattern_Select(blocked) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
	if (!provider_only)
		CHECK(IUIAutomationSelectionItemPattern_AddToSelection(select) == (HRESULT)UIA_E_INVALIDOPERATION);
	HR(IUIAutomationSelectionItemPattern_Select(select));
	CHECK(SendMessageW(window, AUDIT_STATE, SECOND, 1));
	expect_selection(client, selection, second);
	if (!provider_only) {
		HR(IUIAutomationSelectionItemPattern_RemoveFromSelection(select));
		CHECK(SendMessageW(window, AUDIT_STATE, (WPARAM)-1, 1));
		expect_selection(client, selection, NULL);
		HR(IUIAutomationSelectionItemPattern_AddToSelection(select));
		CHECK(SendMessageW(window, AUDIT_STATE, SECOND, 2));
		expect_selection(client, selection, second);
	}
	runtime_id before = identity(second);
	HR(IUIAutomationExpandCollapsePattern_Collapse(expand));
	find_named(client, host, TreeScope_Descendants, L"ComboBox options", 0);
	CHECK(IUIAutomationSelectionItemPattern_Select(select) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	HR(IUIAutomationExpandCollapsePattern_Expand(expand));
	fresh_list = find_named(client, host, TreeScope_Descendants, L"ComboBox options", 1);
	fresh = find_named(client, fresh_list, TreeScope_Children, L"Second choice", 1);
	runtime_id after = identity(fresh);
	CHECK(before.count != after.count || memcmp(before.data, after.data, before.count * sizeof(*before.data)) != 0);
	CHECK(IUIAutomationSelectionItemPattern_Select(select) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	fresh_select = pattern(fresh, UIA_SelectionItemPatternId);
	CHECK(fresh_select != NULL && SendMessageW(window, AUDIT_REPLACE, 0, 0));
	CHECK(IUIAutomationSelectionItemPattern_Select(fresh_select) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	new_row = find_named(client, fresh_list, TreeScope_Children, L"Replacement choice", 1);
	CHECK(new_row != NULL);
	IUnknown* refs[] = {(IUnknown*)new_row, (IUnknown*)fresh_select, (IUnknown*)fresh, (IUnknown*)fresh_list,
		(IUnknown*)raw, (IUnknown*)blocked, (IUnknown*)select, (IUnknown*)selection, (IUnknown*)disabled,
		(IUnknown*)second, (IUnknown*)first, (IUnknown*)list, (IUnknown*)expand, (IUnknown*)owner, (IUnknown*)host, (IUnknown*)client};
	for (size_t i = 0; i < sizeof(refs)/sizeof(*refs); ++i) if (refs[i]) RELEASE(refs[i]);
	CoUninitialize();
	puts(provider_only ? "PASS: Win32 list provider, focus, selection, disabled, and retired rows" :
		"PASS: Win32 ComboBox-owned list, unique exposure, focus, single-choice Add/Remove/Select, and retired rows");
	return 0;
}

int main(int argc, char** argv)
{
	if (argc == 2 && !strcmp(argv[1], "--model")) return run_model();
	provider_only = argc == 2 && !strcmp(argv[1], "--provider");
	CHECK(argc == 1 || provider_only);
	wchar_t name[64];
	swprintf(name, sizeof(name)/sizeof(*name), L"XUI-ComboBox-%lu", GetCurrentProcessId());
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	CHECK(desktop != NULL && SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	WNDCLASSW wc = {.lpfnWndProc=window_proc, .hInstance=GetModuleHandleW(NULL), .lpszClassName=L"XUI.ComboBox.Audit"};
	CHECK(RegisterClassW(&wc));
	RECT size = {0, 0, WIDTH, HEIGHT};
	CHECK(AdjustWindowRect(&size, WS_OVERLAPPEDWINDOW, FALSE));
	HWND window = CreateWindowW(wc.lpszClassName, L"ComboBox audit", WS_OVERLAPPEDWINDOW, 0, 0,
		size.right-size.left, size.bottom-size.top, NULL, NULL, wc.hInstance, NULL);
	CHECK(window != NULL);
	xui_test_proxy_state_t proxy;
	setup(&proxy);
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
	CHECK(SetThreadDesktop(original));
	CloseDesktop(desktop);
	return 0;
}
