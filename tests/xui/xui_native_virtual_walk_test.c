#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdint.h>
#include <stdio.h>
#include <wchar.h>

#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "Native virtual walk line %d: %s\n", __LINE__, #c); ExitProcess(1); } } while (0)
#define HR(c) CHECK(SUCCEEDED(c))
#define OK(c) CHECK((c) == XUI_OK)

enum { ITEM_COUNT = 512, ROTATE_BY = 24, ROOT_ID = 1000, FIRST_ID = 2000 };
enum { AUDIT_RESET = WM_APP + 1, AUDIT_COUNT, AUDIT_ROTATE, AUDIT_REMOVE };
static uint64_t node_reads;
static int rotated, removed;
static wchar_t walk_name[32];
static char names[ITEM_COUNT][24];

static int count_nodes(xui_widget widget, void* user)
{
	(void)widget; (void)user;
	return 1 + ITEM_COUNT - removed;
}

static int get_node(xui_widget widget, int index, xui_accessible_node_t* node, void* user)
{
	(void)user;
	++node_reads;
	node->tBounds = xuiWidgetGetWorldRect(widget);
	if (!index) {
		node->iId = ROOT_ID;
		node->iRole = XUI_ACCESSIBLE_ROLE_LIST;
		node->sName = "XUI audit virtual list";
		return XUI_OK;
	}
	if (index < 0 || index >= count_nodes(widget, user)) return XUI_ERROR_NOT_FOUND;
	int item = (index - 1 + rotated * ROTATE_BY + removed) % ITEM_COUNT;
	node->iId = FIRST_ID + item;
	node->iParentId = item == 65 ? FIRST_ID + 64 : ROOT_ID;
	node->iRole = XUI_ACCESSIBLE_ROLE_LIST_ITEM;
	node->sName = names[item];
	return XUI_OK;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	switch (message) {
	case AUDIT_RESET: node_reads = 0; return 0;
	case AUDIT_COUNT: return (LRESULT)node_reads;
	case AUDIT_ROTATE: rotated = 1; return 0;
	case AUDIT_REMOVE: removed = 1; return 0;
	default: return DefWindowProcW(window, message, wp, lp);
	}
}

static void named(IUIAutomationElement* element, const wchar_t* name)
{
	BSTR text = NULL;
	CHECK(element != NULL);
	HR(IUIAutomationElement_get_CurrentName(element, &text));
	if (!text || wcscmp(text, name) != 0)
		fprintf(stderr, "Expected '%ls', got '%ls'\n", name, text ? text : L"(null)");
	CHECK(text != NULL && wcscmp(text, name) == 0);
	SysFreeString(text);
}

static void item_name(IUIAutomationElement* element, int item)
{
	swprintf(walk_name, sizeof(walk_name) / sizeof(walk_name[0]), L"Virtual item %d", item);
	named(element, walk_name);
}

static DWORD WINAPI run_client(void* user)
{
	HWND window = user;
	IUIAutomation* automation = NULL;
	IUIAutomationTreeWalker* walker = NULL;
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement *host = NULL, *list = NULL, *item = NULL, *next, *nested = NULL;
	IUIAutomationElement *keep = NULL, *retired = NULL;
	LRESULT forward, backward, resumed;
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&automation));
	HR(IUIAutomation_ElementFromHandle(automation, window, &host));
	HR(IUIAutomation_get_RawViewWalker(automation, &walker));
	VARIANT name = {.vt = VT_BSTR, .bstrVal = SysAllocString(L"XUI audit virtual list")};
	CHECK(name.bstrVal != NULL);
	HR(IUIAutomation_CreatePropertyCondition(automation, UIA_NamePropertyId, name, &condition));
	VariantClear(&name);
	HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, condition, &list));
	IUIAutomationCondition_Release(condition);
	named(list, L"XUI audit virtual list");

	SendMessageW(window, AUDIT_RESET, 0, 0);
	HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, list, &item));
	for (int i = 0; i < ITEM_COUNT; ++i) {
		if (i == 65) continue;
		item_name(item, i);
		if (i == 64) {
			HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, item, &nested));
			item_name(nested, 65);
			IUIAutomationElement_Release(nested);
		}
		if (i == 0) { retired = item; IUIAutomationElement_AddRef(retired); }
		if (i == ROTATE_BY) { keep = item; IUIAutomationElement_AddRef(keep); }
		HR(IUIAutomationTreeWalker_GetNextSiblingElement(walker, item, &next));
		IUIAutomationElement_Release(item);
		item = next;
	}
	named(item, L"Native child");
	IUIAutomationElement_Release(item);
	forward = SendMessageW(window, AUDIT_COUNT, 0, 0);

	SendMessageW(window, AUDIT_RESET, 0, 0);
	HR(IUIAutomationTreeWalker_GetLastChildElement(walker, list, &next));
	named(next, L"Native child");
	HR(IUIAutomationTreeWalker_GetPreviousSiblingElement(walker, next, &item));
	IUIAutomationElement_Release(next);
	for (int i = ITEM_COUNT - 1; i >= 0; --i) {
		if (i == 65) continue;
		item_name(item, i);
		HR(IUIAutomationTreeWalker_GetPreviousSiblingElement(walker, item, &next));
		IUIAutomationElement_Release(item);
		item = next;
	}
	CHECK(item == NULL);
	backward = SendMessageW(window, AUDIT_COUNT, 0, 0);

	/* Move existing IDs and keep one client handle through the reordering. */
	SendMessageW(window, AUDIT_ROTATE, 0, 0);
	HR(IUIAutomationTreeWalker_GetPreviousSiblingElement(walker, keep, &next));
	CHECK(next == NULL);
	SendMessageW(window, AUDIT_RESET, 0, 0);
	for (int i = 0; i < 64; ++i) item_name(keep, ROTATE_BY);
	resumed = SendMessageW(window, AUDIT_COUNT, 0, 0);
	HR(IUIAutomationTreeWalker_GetNextSiblingElement(walker, keep, &next));
	item_name(next, ROTATE_BY + 1);
	IUIAutomationElement_Release(next);
	SendMessageW(window, AUDIT_REMOVE, 0, 0);
	BSTR stale = NULL;
	HRESULT hr = IUIAutomationElement_get_CurrentName(keep, &stale);
	CHECK(FAILED(hr) || stale == NULL || !SysStringLen(stale));
	SysFreeString(stale);
	item_name(retired, 0);

	IUIAutomationElement_Release(retired);
	IUIAutomationElement_Release(keep);
	IUIAutomationElement_Release(list);
	IUIAutomationElement_Release(host);
	IUIAutomationTreeWalker_Release(walker);
	IUIAutomation_Release(automation);
	CoUninitialize();
	printf("Virtual UIA walk, %d items: forward=%lld reverse=%lld moved-id reads=%lld\n",
		ITEM_COUNT, (long long)forward, (long long)backward, (long long)resumed);
	CHECK(forward > 0 && forward <= ITEM_COUNT * 12 && backward > 0 && backward <= ITEM_COUNT * 12 &&
	      resumed > 0 && resumed <= 80);
	return 0;
}

int main(void)
{
	WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.Native.VirtualWalk"};
	HDESK original = GetThreadDesktop(GetCurrentThreadId()), desktop;
	wchar_t desktop_name[64];
	swprintf(desktop_name, sizeof(desktop_name) / sizeof(desktop_name[0]), L"XUI-VirtualWalk-%lu", GetCurrentProcessId());
	desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	CHECK(desktop != NULL && SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	CHECK(RegisterClassW(&wc));
	HWND window = CreateWindowW(wc.lpszClassName, L"XUI virtual list walk", WS_OVERLAPPEDWINDOW,
		0, 0, 420, 270, NULL, NULL, wc.hInstance, NULL);
	CHECK(window != NULL);
	xui_context context;
	xui_widget root, list, child;
	xui_test_proxy_state_t proxy;
	for (int i = 0; i < ITEM_COUNT; ++i) snprintf(names[i], sizeof(names[i]), "Virtual item %d", i);
	xuiTestProxyInit(&proxy);
	OK(xuiCreate(&context));
	OK(xuiSetProxy(context, &proxy.tProxy));
	OK(xuiSetViewportSize(context, 400, 240));
	OK(xuiWidgetCreate(context, &root));
	OK(xuiSetRootWidget(context, root));
	OK(xuiWidgetCreate(context, &list));
	OK(xuiWidgetAddChild(root, list));
	OK(xuiWidgetSetRect(list, (xui_rect_t){6, 6, 350, 200}));
	OK(xuiWidgetSetAccessibilityProvider(list, count_nodes, get_node, NULL, NULL));
	OK(xuiWidgetCreate(context, &child));
	OK(xuiWidgetAddChild(list, child));
	OK(xuiWidgetSetAccessibleName(child, "Native child"));
	OK(xuiWidgetSetRect(child, (xui_rect_t){12, 12, 60, 24}));
	OK(xuiLayout(context));
	OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, 400, 240}));
	ShowWindow(window, SW_SHOWNOACTIVATE);

	HANDLE thread = CreateThread(NULL, 0, run_client, window, 0, NULL);
	CHECK(thread != NULL);
	DWORD started = GetTickCount(), result;
	while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
		MSG message;
		CHECK(GetTickCount() - started < 45000);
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
	return 0;
}
