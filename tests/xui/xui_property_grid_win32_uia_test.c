#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "line %d: %s\n", __LINE__, #c); ExitProcess(1); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr, "line %d: %08lx %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(1); } } while (0)
#define OK(c) REQUIRE((c) == XUI_OK)
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

enum { COMMAND = WM_APP + 1, STATE };
enum { START_EDIT, CANCEL_EDIT, COMMIT_EDIT, TARGET_CLOSE, TARGET_OPEN, ARM_REENTRY, REUSE };
enum { SELECTED, CALLS, EDITING, REENTRY_READS, TOGGLES, SELECTION_ROW };
static xui_context context;
static xui_widget property_grid, view;
static int checks, failures, calls, reentry, reentry_reads;

static int add(int category, const char* name, const char* value)
{
	const xui_property_desc_t desc = {.sId = name, .sName = name, .sValue = value, .iType = XUI_TABLE_CELL_TYPE_TEXT};
	return xuiPropertyGridAddProperty(property_grid, category, &desc);
}

static void selected(xui_widget widget, int property, const char* id, void* user)
{
	(void)user;
	++calls;
	if (!reentry) return;
	reentry = 0;
	REQUIRE(property == 1 && !strcmp(id, "Target"));
	OK(xuiPropertyGridSetCategoryExpanded(widget, 0, 0));
	for (int i = 0; i < 32; ++i) {
		xui_accessible_node_t node = {.iSize = sizeof(node)};
		REQUIRE(xuiPropertyGridGetVisibleProperty(widget, 2) == property);
		OK(xuiWidgetGetAccessibleNode(view, 6, &node));
		REQUIRE(!strcmp(node.sName, "committed") && node.iRow == 2 && node.iColumn == 1);
		++reentry_reads;
	}
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	if (message == STATE) {
		switch (wp) {
		case SELECTED: return xuiPropertyGridGetSelected(property_grid);
		case CALLS: return calls;
		case EDITING: return xuiPropertyGridIsEditing(property_grid);
		case REENTRY_READS: return reentry_reads;
		case TOGGLES: return xuiPropertyGridGetToggleCount(property_grid);
		case SELECTION_ROW: {
			int row;
			OK(xuiTableViewGetSelectedCell(view, &row, NULL));
			return row;
		}
		}
	}
	if (message == COMMAND) {
		switch (wp) {
		case START_EDIT:
			REQUIRE(xuiPropertyGridBeginEdit(property_grid, 1));
			break;
		case CANCEL_EDIT: case COMMIT_EDIT:
			REQUIRE(xuiPropertyGridEndEdit(property_grid, wp == COMMIT_EDIT));
			break;
		case TARGET_CLOSE: case TARGET_OPEN:
			OK(xuiPropertyGridSetCategoryExpanded(property_grid, 1, wp == TARGET_OPEN));
			break;
		case ARM_REENTRY: reentry = 1; break;
		case REUSE:
			OK(xuiPropertyGridClear(property_grid));
			REQUIRE(xuiPropertyGridAddCategory(property_grid, "before", "Replacement category", 1) == 0);
			REQUIRE(xuiPropertyGridAddCategory(property_grid, "target", "Replacement target", 1) == 1);
			REQUIRE(add(0, "Replacement one", "new one") == 0 && add(1, "Replacement two", "new two") == 1);
			break;
		}
		OK(xuiLayout(context));
		return 0;
	}
	return DefWindowProcW(window, message, wp, lp);
}

static IUIAutomationElement* cell(IUIAutomationGridPattern* grid, int row, int column)
{
	IUIAutomationElement* result = NULL;
	HR(IUIAutomationGridPattern_GetItem(grid, row, column, &result));
	REQUIRE(result);
	return result;
}

static UINT read_name(IUIAutomationElement* element, const wchar_t* expected)
{
	BSTR name = NULL;
	HRESULT status = IUIAutomationElement_get_CurrentName(element, &name);
	UINT match = status == S_OK && name && !wcscmp(name, expected);
	SysFreeString(name);
	return match;
}

static int focused(IUIAutomationElement* element)
{
	BOOL result = FALSE;
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(element, &result));
	return result;
}

static void* pattern(IUIAutomationElement* element, PATTERNID id)
{
	IUnknown* result = NULL;
	HR(IUIAutomationElement_GetCurrentPattern(element, id, &result));
	return result;
}

static IUIAutomationElement* find(IUIAutomation* client, IUIAutomationElement* host, PROPERTYID property, VARIANT value)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* element = NULL;
	HR(IUIAutomation_CreatePropertyCondition(client, property, value, &condition));
	HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, condition, &element));
	IUIAutomationCondition_Release(condition);
	REQUIRE(element);
	return element;
}

static DWORD WINAPI client_thread(void* user)
{
	HWND window = user;
	IUIAutomation* automation = NULL;
	IUIAutomationElement* host = NULL;
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&automation));
	HR(IUIAutomation_ElementFromHandle(automation, window, &host));
	VARIANT name = {.vt = VT_BSTR, .bstrVal = SysAllocString(L"PropertyGrid audit table")};
	IUIAutomationElement* table = find(automation, host, UIA_NamePropertyId, name);
	VariantClear(&name);
	IUIAutomationGridPattern* grid = pattern(table, UIA_GridPatternId);
	REQUIRE(grid);
	IUIAutomationElement* category = cell(grid, 2, 0);
	IUIAutomationElement* label = cell(grid, 3, 0);
	IUIAutomationElement* value = cell(grid, 3, 1);
	IUIAutomationGridItemPattern* item = pattern(value, UIA_GridItemPatternId);
	IUIAutomationSelectionItemPattern* select = pattern(value, UIA_SelectionItemPatternId);
	IUIAutomationInvokePattern* invoke = pattern(value, UIA_InvokePatternId);
	IUIAutomationScrollItemPattern* scroll = pattern(value, UIA_ScrollItemPatternId);
	IUIAutomationInvokePattern* category_invoke = pattern(category, UIA_InvokePatternId);
	REQUIRE(item && select && invoke && scroll && category_invoke &&
		read_name(label, L"Target") && read_name(value, L"draft source"));
	IUnknown* expand = pattern(category, UIA_ExpandCollapsePatternId);
	printf("category ExpandCollapse available: %d\n", expand != NULL);
	if (expand) IUnknown_Release(expand);
	IUIAutomationSelectionItemPattern* label_select = pattern(label, UIA_SelectionItemPatternId);
	REQUIRE(label_select && !pattern(label, UIA_InvokePatternId));
	CHECK(IUIAutomationSelectionItemPattern_Select(label_select) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
	IUIAutomationSelectionItemPattern_Release(label_select);
	HR(IUIAutomationElement_SetFocus(value));
	CHECK(focused(value));
	for (int commit = 0; commit <= 1; ++commit) {
		SendMessageW(window, COMMAND, START_EDIT, 0);
		IUIAutomationElement* editor = find(automation, host, UIA_ControlTypePropertyId,
			(VARIANT){.vt = VT_I4, .lVal = UIA_EditControlTypeId});
		IUIAutomationValuePattern* edit_value = pattern(editor, UIA_ValuePatternId);
		REQUIRE(edit_value);
		CHECK(focused(editor) && !focused(value) && SendMessageW(window, STATE, EDITING, 0));
		const wchar_t* draft = commit ? L"committed" : L"discard";
		BSTR input = SysAllocString(draft);
		REQUIRE(input);
		HR(IUIAutomationValuePattern_SetValue(edit_value, input));
		SysFreeString(input);
		BSTR current = NULL;
		HR(IUIAutomationValuePattern_get_CurrentValue(edit_value, &current));
		CHECK(current && !wcscmp(current, draft));
		SysFreeString(current);
		SendMessageW(window, COMMAND, commit ? COMMIT_EDIT : CANCEL_EDIT, 0);
		CHECK(focused(value) && !SendMessageW(window, STATE, EDITING, 0) &&
			read_name(value, commit ? L"committed" : L"draft source"));
		IUIAutomationValuePattern_Release(edit_value);
		IUIAutomationElement_Release(editor);
	}
	printf("editor: SetFocus -> editor Value -> cancel/commit -> value focus\n");
	SendMessageW(window, COMMAND, ARM_REENTRY, 0);
	HR(IUIAutomationSelectionItemPattern_Select(select));
	REQUIRE(SendMessageW(window, STATE, REENTRY_READS, 0) == 32);
	LRESULT calls_before_warm = SendMessageW(window, STATE, CALLS, 0);
	int row, warm = 1;
	ULONGLONG start = GetTickCount64();
	for (int i = 0; i < 128; ++i) {
		HR(IUIAutomationGridItemPattern_get_CurrentRow(item, &row));
		UINT named = read_name(value, L"committed");
		warm &= row == 2 && named;
	}
	printf("retained target after reentrant collapse: row=%d, 128 warm read pairs=%llu ms\n",
		row, (unsigned long long)(GetTickCount64() - start));
	CHECK(warm && read_name(label, L"Target") && read_name(category, L"Target category"));
	CHECK(SendMessageW(window, STATE, CALLS, 0) == calls_before_warm);
	IUIAutomationElement* moved = cell(grid, 2, 1);
	BOOL same = FALSE;
	HR(IUIAutomation_CompareElements(automation, value, moved, &same));
	CHECK(same && focused(moved));
	IUIAutomationElement_Release(moved);
	HR(IUIAutomationInvokePattern_Invoke(invoke));
	LRESULT selected_property = SendMessageW(window, STATE, SELECTED, 0);
	printf("retained Invoke after row move: selected property=%lld (target=1)\n", (long long)selected_property);
	CHECK(selected_property == 1);
	SendMessageW(window, COMMAND, TARGET_CLOSE, 0);
	LRESULT calls_at_close = SendMessageW(window, STATE, CALLS, 0);
	LRESULT toggles_at_close = SendMessageW(window, STATE, TOGGLES, 0);
	HRESULT h = IUIAutomationInvokePattern_Invoke(invoke);
	printf("retained Invoke under collapsed category: %08lx\n", (unsigned long)h);
	CHECK(h == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(IUIAutomationSelectionItemPattern_Select(select) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(IUIAutomationElement_SetFocus(value) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(IUIAutomationScrollItemPattern_ScrollIntoView(scroll) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(SendMessageW(window, STATE, CALLS, 0) == calls_at_close &&
		SendMessageW(window, STATE, TOGGLES, 0) == toggles_at_close);
	h = IUIAutomationInvokePattern_Invoke(category_invoke);
	LRESULT category_row = SendMessageW(window, STATE, SELECTION_ROW, 0);
	printf("retained collapsed category Invoke: %08lx, row=%lld (target=1), toggled=%d\n",
		(unsigned long)h, (long long)category_row, SendMessageW(window, STATE, TOGGLES, 0) != toggles_at_close);
	CHECK(h == S_OK && category_row == 1);
	SendMessageW(window, COMMAND, TARGET_OPEN, 0);
	CHECK(read_name(value, L"committed"));
	SendMessageW(window, COMMAND, REUSE, 0);
	CHECK(IUIAutomationInvokePattern_Invoke(invoke) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(!read_name(category, L"Replacement target"));
	IUIAutomationInvokePattern_Release(category_invoke);
	IUIAutomationScrollItemPattern_Release(scroll);
	IUIAutomationInvokePattern_Release(invoke);
	IUIAutomationSelectionItemPattern_Release(select);
	IUIAutomationGridItemPattern_Release(item);
	IUIAutomationElement_Release(value);
	IUIAutomationElement_Release(label);
	IUIAutomationElement_Release(category);
	IUIAutomationGridPattern_Release(grid);
	IUIAutomationElement_Release(table);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(automation);
	CoUninitialize();
	return failures ? 2 : 0;
}

int main(void)
{
	const WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.PropertyGrid.UIA.Audit"};
	xui_test_proxy_state_t proxy;
	xui_widget root;
	const xui_property_grid_desc_t desc = {.iSize = sizeof(desc), .iEditMode = XUI_TABLE_GRID_EDIT_DISPLAY};
	setvbuf(stdout, NULL, _IONBF, 0);
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	REQUIRE(RegisterClassW(&wc));
	HWND window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, wc.lpszClassName, L"PropertyGrid UIA audit",
		WS_POPUP, -10000, -10000, 420, 290, NULL, NULL, wc.hInstance, NULL);
	REQUIRE(window);
	xuiTestProxyInit(&proxy);
	OK(xuiCreate(&context));
	OK(xuiSetProxy(context, &proxy.tProxy));
	OK(xuiSetViewportSize(context, 420, 290));
	OK(xuiWidgetCreate(context, &root));
	OK(xuiSetRootWidget(context, root));
	OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL));
	OK(xuiPropertyGridCreate(context, &property_grid, &desc));
	OK(xuiWidgetAddChild(root, property_grid));
	OK(xuiWidgetSetRect(property_grid, (xui_rect_t){12, 12, 380, 260}));
	view = xuiPropertyGridGetTableView(property_grid);
	REQUIRE(view);
	OK(xuiWidgetSetAccessibleName(view, "PropertyGrid audit table"));
	REQUIRE(xuiPropertyGridAddCategory(property_grid, "before", "Before category", 1) == 0);
	REQUIRE(xuiPropertyGridAddCategory(property_grid, "target", "Target category", 1) == 1);
	REQUIRE(xuiPropertyGridAddCategory(property_grid, "after", "After category", 1) == 2);
	REQUIRE(add(0, "Before", "before source") == 0 && add(1, "Target", "draft source") == 1 &&
		add(1, "Other", "other source") == 2 && add(2, "After", "after source") == 3);
	OK(xuiPropertyGridSetSelect(property_grid, selected, NULL));
	OK(xuiLayout(context));
	OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, 420, 290}));
	ShowWindow(window, SW_SHOWNOACTIVATE);
	HANDLE client = CreateThread(NULL, 0, client_thread, window, 0, NULL);
	REQUIRE(client);
	ULONGLONG start = GetTickCount64();
	while (WaitForSingleObject(client, 0) == WAIT_TIMEOUT) {
		MSG message;
		REQUIRE(GetTickCount64() - start < 20000);
		REQUIRE(MsgWaitForMultipleObjects(1, &client, FALSE, 50, QS_ALLINPUT) != WAIT_FAILED);
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	DWORD result;
	REQUIRE(GetExitCodeThread(client, &result));
	CloseHandle(client);
	xuiDestroy(context);
	DestroyWindow(window);
	CoUninitialize();
	printf("PropertyGrid Win32 UIA: %d checks, %d regressions\n", checks, failures);
	return (int)result;
}
