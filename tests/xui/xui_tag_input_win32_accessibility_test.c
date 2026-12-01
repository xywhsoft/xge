#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <imm.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "TagInput UIA setup line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define HR(c) REQUIRE(SUCCEEDED(c))
#define OK(c) REQUIRE((c) == XUI_OK)
#define CHECK(c) do { ++checks; if (!(c)) { fprintf(stderr, "TagInput UIA line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

enum { AUDIT_MODEL = WM_APP + 1, AUDIT_READONLY, AUDIT_ENABLE, AUDIT_REMOVE, AUDIT_DESTROY };
static xui_context context;
static xui_widget tag_input, editor;
static int checks, failures, changes;

static void changed(xui_widget widget, int count, void* user)
{
	(void)widget;
	(void)count;
	(void)user;
	++changes;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	switch (message) {
	case AUDIT_MODEL:
		CHECK(xuiTagInputGetTagCount(tag_input) == (int)wp &&
			changes == (int)lp && strcmp(xuiTagInputGetText(tag_input), "draft") == 0);
		if (wp == 2) CHECK(strcmp(xuiTagInputGetTag(tag_input, 0), "Beta") == 0 &&
			strcmp(xuiTagInputGetTag(tag_input, 1), "Gamma") == 0);
		if (wp == 1) CHECK(strcmp(xuiTagInputGetTag(tag_input, 0), "Gamma") == 0);
		return 0;
	case AUDIT_READONLY: OK(xuiEditSetReadonly(tag_input, wp != 0)); return 0;
	case AUDIT_ENABLE: OK(xuiWidgetSetEnabled(tag_input, wp != 0)); return 0;
	case AUDIT_REMOVE: OK(xuiTagInputRemoveTag(tag_input, (int)wp)); return 0;
	case AUDIT_DESTROY: xuiWidgetDestroy(tag_input); tag_input = NULL; return 0;
	}
	return DefWindowProcW(window, message, wp, lp);
}

static IUIAutomationElement* find_named(IUIAutomation* client, IUIAutomationElement* parent, const wchar_t* name)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* result = NULL;
	VARIANT value = {0};
	value.vt = VT_BSTR;
	value.bstrVal = SysAllocString(name);
	REQUIRE(value.bstrVal != NULL);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(parent, TreeScope_Descendants, condition, &result));
	IUIAutomationCondition_Release(condition);
	return result;
}

static IUIAutomationInvokePattern* query_invoke(IUIAutomationElement* element)
{
	IUIAutomationInvokePattern* pattern = NULL;
	HR(IUIAutomationElement_GetCurrentPattern(element, UIA_InvokePatternId, (IUnknown**)&pattern));
	return pattern;
}

static DWORD WINAPI client_thread(void* user)
{
	HWND window = user;
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *group, *edit, *first, *middle, *last, *element;
	IUIAutomationValuePattern* value = NULL;
	IUIAutomationInvokePattern *remove_first, *remove_middle, *remove_last, *blocked;
	CONTROLTYPEID role = 0;
	BOOL flag = FALSE;
	BSTR text = NULL;
	RECT outer, left, right;

	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	REQUIRE(host != NULL);
	group = find_named(client, host, L"Audit tags");
	REQUIRE(group != NULL);
	edit = find_named(client, group, L"Draft editor");
	first = find_named(client, group, L"Alpha");
	middle = find_named(client, group, L"Beta");
	last = find_named(client, group, L"Gamma");
	REQUIRE(edit && first && middle && last);
	HR(IUIAutomationElement_get_CurrentControlType(group, &role)); CHECK(role == UIA_GroupControlTypeId);
	HR(IUIAutomationElement_get_CurrentControlType(first, &role)); CHECK(role == UIA_ButtonControlTypeId);
	HR(IUIAutomationElement_GetCurrentPattern(edit, UIA_ValuePatternId, (IUnknown**)&value));
	REQUIRE(value != NULL);
	HR(IUIAutomationElement_SetFocus(group));
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(edit, &flag)); CHECK(flag);
	HR(IUIAutomationValuePattern_SetValue(value, L"draft"));
	HR(IUIAutomationValuePattern_get_CurrentValue(value, &text));
	CHECK(text && wcscmp(text, L"draft") == 0);
	SysFreeString(text);
	SendMessageW(window, AUDIT_MODEL, 3, 0);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(group, &outer));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(first, &left));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(last, &right));
	CHECK(left.left >= outer.left && left.right <= right.left && right.right <= outer.right);
	CHECK(left.bottom > left.top && right.bottom > right.top);

	remove_first = query_invoke(first);
	remove_middle = query_invoke(middle);
	remove_last = query_invoke(last);
	CHECK(remove_first != NULL);
	CHECK(remove_middle != NULL);
	CHECK(remove_last != NULL);
	SendMessageW(window, AUDIT_READONLY, 1, 0);
	HR(IUIAutomationValuePattern_get_CurrentIsReadOnly(value, &flag)); CHECK(flag);
	blocked = query_invoke(middle);
	CHECK(blocked == NULL);
	if (blocked) IUIAutomationInvokePattern_Release(blocked);
	if (remove_middle) CHECK(FAILED(IUIAutomationInvokePattern_Invoke(remove_middle)));
	SendMessageW(window, AUDIT_MODEL, 3, 0);
	SendMessageW(window, AUDIT_READONLY, 0, 0);
	SendMessageW(window, AUDIT_ENABLE, 0, 0);
	blocked = query_invoke(middle);
	CHECK(blocked == NULL);
	if (blocked) IUIAutomationInvokePattern_Release(blocked);
	if (remove_middle) CHECK(IUIAutomationInvokePattern_Invoke(remove_middle) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
	SendMessageW(window, AUDIT_MODEL, 3, 0);
	SendMessageW(window, AUDIT_ENABLE, 1, 0);

	if (remove_first) {
		CHECK(SUCCEEDED(IUIAutomationInvokePattern_Invoke(remove_first)));
		CHECK(IUIAutomationInvokePattern_Invoke(remove_first) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	} else {
		SendMessageW(window, AUDIT_REMOVE, 0, 0);
	}
	element = find_named(client, group, L"Alpha");
	CHECK(element == NULL);
	if (element) IUIAutomationElement_Release(element);
	SendMessageW(window, AUDIT_MODEL, 2, 1);
	HR(IUIAutomationElement_get_CurrentName(middle, &text));
	CHECK(text && wcscmp(text, L"Beta") == 0);
	SysFreeString(text);
	if (remove_middle) {
		CHECK(SUCCEEDED(IUIAutomationInvokePattern_Invoke(remove_middle)));
		CHECK(IUIAutomationInvokePattern_Invoke(remove_middle) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	} else {
		SendMessageW(window, AUDIT_REMOVE, 0, 0);
	}
	SendMessageW(window, AUDIT_MODEL, 1, 2);
	SendMessageW(window, AUDIT_DESTROY, 0, 0);
	if (remove_last) CHECK(IUIAutomationInvokePattern_Invoke(remove_last) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);

	if (remove_first) IUIAutomationInvokePattern_Release(remove_first);
	if (remove_middle) IUIAutomationInvokePattern_Release(remove_middle);
	if (remove_last) IUIAutomationInvokePattern_Release(remove_last);
	IUIAutomationValuePattern_Release(value);
	IUIAutomationElement_Release(first); IUIAutomationElement_Release(middle); IUIAutomationElement_Release(last);
	IUIAutomationElement_Release(edit); IUIAutomationElement_Release(group); IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return 0;
}

int main(void)
{
	const char* tags[] = {"Alpha", "Beta", "Gamma"};
	WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.TagInput.UIA.Probe"};
	xui_tag_input_desc_t desc = {.iSize = sizeof(desc), .iMaxTags = 8};
	xui_test_proxy_state_t proxy;
	xui_widget root;
	HWND window;
	HDESK original = GetThreadDesktop(GetCurrentThreadId()), desktop;
	WCHAR desktop_name[64];
	HANDLE thread;
	MSG message;
	DWORD started, result;

	swprintf(desktop_name, sizeof(desktop_name) / sizeof(desktop_name[0]), L"XUI-TagInput-UIA-%lu", GetCurrentProcessId());
	desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	REQUIRE(desktop != NULL && SetThreadDesktop(desktop));
	REQUIRE(ImmDisableIME(0));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	REQUIRE(RegisterClassW(&wc));
	window = CreateWindowW(wc.lpszClassName, L"Tag input accessibility probe", WS_OVERLAPPEDWINDOW,
		0, 0, 530, 245, NULL, NULL, wc.hInstance, NULL);
	REQUIRE(window != NULL);
	ShowWindow(window, SW_SHOWNOACTIVATE);
	xuiTestProxyInit(&proxy);
	OK(xuiCreate(&context)); OK(xuiSetProxy(context, &proxy.tProxy));
	OK(xuiSetViewportSize(context, 500, 200));
	OK(xuiWidgetCreate(context, &root)); OK(xuiSetRootWidget(context, root));
	OK(xuiTagInputCreate(context, &tag_input, &desc)); OK(xuiWidgetAddChild(root, tag_input));
	OK(xuiWidgetSetRect(tag_input, (xui_rect_t){14, 18, 448, 104}));
	OK(xuiWidgetSetAccessibleName(tag_input, "Audit tags"));
	editor = xuiTagInputGetInputWidget(tag_input);
	REQUIRE(editor != NULL);
	OK(xuiWidgetSetAccessibleName(editor, "Draft editor"));
	OK(xuiTagInputSetTags(tag_input, tags, 3));
	OK(xuiTagInputSetChange(tag_input, changed, NULL));
	OK(xuiLayout(context));
	OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, 500, 200}));
	started = GetTickCount();
	thread = CreateThread(NULL, 0, client_thread, window, 0, NULL);
	REQUIRE(thread != NULL);
	while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
		REQUIRE(GetTickCount() - started < 20000);
		(void)MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT);
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	REQUIRE(GetExitCodeThread(thread, &result) && result == 0);
	CloseHandle(thread);
	xuiDestroy(context); DestroyWindow(window); UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize(); SetThreadDesktop(original); CloseDesktop(desktop);
	printf("TagInput UIA: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
