#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <imm.h>
#include <oleauto.h>
#include <uiautomation.h>

#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "DockPanel UIA line %d: %s\n", __LINE__, #c); exit(1); } } while (0)
#define HR(c) do { HRESULT hr = (c); if (FAILED(hr)) { fprintf(stderr, "DockPanel UIA line %d: %#lx: %s\n", __LINE__, (unsigned long)hr, #c); exit(1); } } while (0)
#define OK(c) CHECK((c) == XUI_OK)

enum { AUDIT_OP = WM_APP + 1, WIDTH = 400, HEIGHT = 250 };
enum { RAIL_LEFT, RAIL_TOP, RAIL_RIGHT, RAIL_BOTTOM, RAIL_CLOSED, RAIL_OPEN, SECOND_DOCUMENT };

static const char dockName[] = "DockPanel UIA audit";
static const char toolName[] = "Audit Tools";
static const char firstName[] = "Audit Document One";
static const char secondName[] = "Audit Document Two";

typedef struct fixture {
	xui_context context;
	xui_widget dock;
	int tool, pane, first, second;
	RECT rail;
} fixture;

static void flush(const fixture* f)
{
	OK(xuiUpdate(f->context, 0));
	OK(xuiLayout(f->context));
	OK(xuiDispatchPendingEvents(f->context));
}

static LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	if (message != AUDIT_OP) return DefWindowProcW(window, message, wp, lp);
	const fixture* f = (const fixture*)GetWindowLongPtrW(window, GWLP_USERDATA);
	switch (wp) {
	case RAIL_LEFT: return f->rail.left;
	case RAIL_TOP: return f->rail.top;
	case RAIL_RIGHT: return f->rail.right;
	case RAIL_BOTTOM: return f->rail.bottom;
	case RAIL_CLOSED:
	case RAIL_OPEN:
	case SECOND_DOCUMENT: {
		xui_dock_window_info_t info;
		flush(f);
		OK(xuiDockPanelGetWindowInfo(f->dock, f->tool, &info));
		CHECK(info.iState == XUI_DOCK_PANEL_WINDOW_AUTO_HIDE);
		CHECK(xuiDockPanelGetAutoHideExpandedWindow(f->dock) == (wp == RAIL_OPEN ? f->tool : -1));
		CHECK(xuiDockPanelGetPaneActiveWindow(f->dock, f->pane) ==
			(wp == SECOND_DOCUMENT ? f->second : f->first));
		return 1;
	}
	default: CHECK(0); return 0;
	}
}

static IUIAutomationElement* findNamed(IUIAutomation* client, IUIAutomationElement* parent,
	enum TreeScope scope, const wchar_t* name)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* element = NULL;
	VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
	CHECK(value.bstrVal);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	HR(VariantClear(&value));
	HR(IUIAutomationElement_FindFirst(parent, scope, condition, &element));
	IUIAutomationCondition_Release(condition);
	if (!element) {
		fprintf(stderr, "DockPanel UIA: missing element '%ls'\n", name);
		exit(1);
	}
	return element;
}

static IUIAutomationElement* findTab(IUIAutomation* client, IUIAutomationElement* dock, const wchar_t* name)
{
	IUIAutomationElement* element = findNamed(client, dock, TreeScope_Children, name);
	CONTROLTYPEID type;
	UIA_HWND nativeWindow;
	HR(IUIAutomationElement_get_CurrentControlType(element, &type));
	HR(IUIAutomationElement_get_CurrentNativeWindowHandle(element, &nativeWindow));
	CHECK(type == UIA_TabItemControlTypeId && !nativeWindow);
	return element;
}

static void* getPattern(IUIAutomationElement* element, PATTERNID id, REFIID iid)
{
	void* pattern = NULL;
	HR(IUIAutomationElement_GetCurrentPatternAs(element, id, iid, &pattern));
	if (!pattern) {
		fprintf(stderr, "DockPanel UIA: missing pattern %d\n", id);
		exit(1);
	}
	return pattern;
}

static void checkSelected(IUIAutomationSelectionItemPattern* pattern, BOOL expected)
{
	BOOL selected;
	HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(pattern, &selected));
	CHECK(selected == expected);
}

static void checkRailState(IUIAutomationExpandCollapsePattern* expansion,
	IUIAutomationSelectionItemPattern* selection, enum ExpandCollapseState expected)
{
	enum ExpandCollapseState current;
	HR(IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(expansion, &current));
	CHECK(current == expected);
	checkSelected(selection, expected == ExpandCollapseState_Expanded);
}

static void checkCollapsedBounds(HWND window, IUIAutomationElement* rail)
{
	RECT actual, expected = {
		(LONG)SendMessageW(window, AUDIT_OP, RAIL_LEFT, 0), (LONG)SendMessageW(window, AUDIT_OP, RAIL_TOP, 0),
		(LONG)SendMessageW(window, AUDIT_OP, RAIL_RIGHT, 0), (LONG)SendMessageW(window, AUDIT_OP, RAIL_BOTTOM, 0)
	};
	BOOL offscreen;
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(rail, &actual));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(rail, &offscreen));
	CHECK(!offscreen && !IsRectEmpty(&actual));
	if (!EqualRect(&actual, &expected)) {
		fprintf(stderr, "DockPanel UIA: collapsed bounds (%ld,%ld,%ld,%ld), expected rail (%ld,%ld,%ld,%ld)\n",
			actual.left, actual.top, actual.right, actual.bottom, expected.left, expected.top, expected.right, expected.bottom);
		exit(1);
	}
}

static void checkRailId(IUIAutomation* client, IUIAutomationElement* dock, SAFEARRAY* initial)
{
	IUIAutomationElement* rail = findTab(client, dock, L"Audit Tools");
	SAFEARRAY* current = NULL;
	BOOL same;
	HR(IUIAutomationElement_GetRuntimeId(rail, &current));
	CHECK(current);
	HR(IUIAutomation_CompareRuntimeIds(client, initial, current, &same));
	CHECK(same);
	HR(SafeArrayDestroy(current));
	IUIAutomationElement_Release(rail);
}

static int runClient(HWND window)
{
	IUIAutomation* client = NULL;
	IUIAutomationElement* host = NULL;
	SAFEARRAY* initial = NULL;
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	CHECK(host);
	IUIAutomationElement* dock = findNamed(client, host, TreeScope_Descendants, L"DockPanel UIA audit");
	IUIAutomationElement* rail = findTab(client, dock, L"Audit Tools");
	IUIAutomationExpandCollapsePattern* expansion = getPattern(rail, UIA_ExpandCollapsePatternId,
		&IID_IUIAutomationExpandCollapsePattern);
	IUIAutomationSelectionItemPattern* selection = getPattern(rail, UIA_SelectionItemPatternId,
		&IID_IUIAutomationSelectionItemPattern);
	HR(IUIAutomationElement_GetRuntimeId(rail, &initial));
	CHECK(initial && SendMessageW(window, AUDIT_OP, RAIL_CLOSED, 0));
	checkRailState(expansion, selection, ExpandCollapseState_Collapsed);
	checkCollapsedBounds(window, rail);

	HR(IUIAutomationExpandCollapsePattern_Expand(expansion));
	CHECK(SendMessageW(window, AUDIT_OP, RAIL_OPEN, 0));
	checkRailState(expansion, selection, ExpandCollapseState_Expanded);
	checkRailId(client, dock, initial);
	HR(IUIAutomationExpandCollapsePattern_Collapse(expansion));
	CHECK(SendMessageW(window, AUDIT_OP, RAIL_CLOSED, 0));
	checkRailState(expansion, selection, ExpandCollapseState_Collapsed);
	checkCollapsedBounds(window, rail);
	checkRailId(client, dock, initial);
	puts("PASS auto-hide rail: virtual tab, collapsed bounds, Expand/Collapse, stable RuntimeId, and tool selection");

	IUIAutomationElement* first = findTab(client, dock, L"Audit Document One");
	IUIAutomationElement* second = findTab(client, dock, L"Audit Document Two");
	IUIAutomationSelectionItemPattern* firstSelection = getPattern(first, UIA_SelectionItemPatternId,
		&IID_IUIAutomationSelectionItemPattern);
	IUIAutomationSelectionItemPattern* secondSelection = getPattern(second, UIA_SelectionItemPatternId,
		&IID_IUIAutomationSelectionItemPattern);
	IUIAutomationInvokePattern* firstInvoke = getPattern(first, UIA_InvokePatternId, &IID_IUIAutomationInvokePattern);
	checkSelected(firstSelection, TRUE);
	checkSelected(secondSelection, FALSE);
	HR(IUIAutomationSelectionItemPattern_Select(secondSelection));
	CHECK(SendMessageW(window, AUDIT_OP, SECOND_DOCUMENT, 0));
	checkSelected(firstSelection, FALSE);
	checkSelected(secondSelection, TRUE);
	HR(IUIAutomationInvokePattern_Invoke(firstInvoke));
	CHECK(SendMessageW(window, AUDIT_OP, RAIL_CLOSED, 0));
	checkSelected(firstSelection, TRUE);
	checkSelected(secondSelection, FALSE);
	puts("PASS document tabs: SelectionItem.Select and Invoke each change the active model tab");

	IUIAutomationInvokePattern_Release(firstInvoke);
	IUIAutomationSelectionItemPattern_Release(secondSelection);
	IUIAutomationSelectionItemPattern_Release(firstSelection);
	IUIAutomationElement_Release(second);
	IUIAutomationElement_Release(first);
	HR(SafeArrayDestroy(initial));
	IUIAutomationSelectionItemPattern_Release(selection);
	IUIAutomationExpandCollapsePattern_Release(expansion);
	IUIAutomationElement_Release(rail);
	IUIAutomationElement_Release(dock);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return 0;
}

static HANDLE startClient(HWND window, wchar_t* desktopName)
{
	wchar_t executable[MAX_PATH], command[MAX_PATH + 80];
	STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktopName};
	PROCESS_INFORMATION child;
	DWORD length = GetModuleFileNameW(NULL, executable, MAX_PATH);
	CHECK(length > 0 && length < MAX_PATH);
	CHECK(swprintf(command, sizeof(command) / sizeof(command[0]), L"\"%ls\" --remote-client %llu",
		executable, (unsigned long long)(UINT_PTR)window) > 0);
	CHECK(CreateProcessW(executable, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
	CloseHandle(child.hThread);
	return child.hProcess;
}

static void makeFixture(fixture* f, HWND window, xui_test_proxy_state_t* proxy)
{
	xui_widget root, content;
	xui_dock_window_info_t info;
	POINT origin = {0};
	xuiTestProxyInit(proxy);
	OK(xuiCreate(&f->context));
	OK(xuiSetProxy(f->context, &proxy->tProxy));
	OK(xuiSetViewportSize(f->context, WIDTH, HEIGHT));
	OK(xuiWidgetCreate(f->context, &root));
	OK(xuiSetRootWidget(f->context, root));
	OK(xuiDockPanelCreate(f->context, &f->dock, NULL));
	OK(xuiWidgetAddChild(root, f->dock));
	OK(xuiWidgetSetRect(f->dock, (xui_rect_t){20, 16, 350, 210}));
	OK(xuiWidgetSetAccessibleName(f->dock, dockName));
	OK(xuiWidgetCreate(f->context, &content));
	OK(xuiDockPanelAddWindow(f->dock, firstName, content, &f->first));
	OK(xuiDockPanelDockWindow(f->dock, f->first, XUI_DOCK_PANEL_REGION_DOCUMENT,
		XUI_DOCK_PANEL_SIDE_FILL, 0.25f, &f->pane));
	OK(xuiWidgetCreate(f->context, &content));
	OK(xuiDockPanelAddWindow(f->dock, secondName, content, &f->second));
	OK(xuiDockPanelDockWindowToPane(f->dock, f->second, f->pane));
	OK(xuiDockPanelSetPaneActiveWindow(f->dock, f->pane, f->first));
	OK(xuiWidgetCreate(f->context, &content));
	OK(xuiDockPanelAddWindow(f->dock, toolName, content, &f->tool));
	OK(xuiDockPanelDockWindow(f->dock, f->tool, XUI_DOCK_PANEL_REGION_LEFT, XUI_DOCK_PANEL_SIDE_FILL, 0.25f, NULL));
	OK(xuiDockPanelAutoHideWindow(f->dock, f->tool));
	OK(xuiInternalNativeAccessibilityBind(f->context, window, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	flush(f);

	/* The model rail rectangle is in DockPanel coordinates, not screen coordinates. */
	OK(xuiDockPanelGetWindowInfo(f->dock, f->tool, &info));
	CHECK(ClientToScreen(window, &origin));
	const xui_rect_t dock = xuiWidgetGetWorldRect(f->dock), rail = info.tAutoHideRect;
	f->rail = (RECT){origin.x + (LONG)(dock.fX + rail.fX), origin.y + (LONG)(dock.fY + rail.fY),
		origin.x + (LONG)(dock.fX + rail.fX + rail.fW), origin.y + (LONG)(dock.fY + rail.fY + rail.fH)};
	CHECK(!IsRectEmpty(&f->rail));
}

int main(int argc, char** argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	if (argc == 3 && strcmp(argv[1], "--remote-client") == 0)
		return runClient((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10));
	CHECK(argc == 1);
	fixture f = {0};
	xui_test_proxy_state_t proxy;
	WNDCLASSW wc = {.lpfnWndProc = windowProc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"XUI.DockPanel.UIA.Probe"};
	wchar_t desktopName[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	CHECK(swprintf(desktopName, sizeof(desktopName) / sizeof(desktopName[0]), L"XUI-DockPanel-UIA-%lu", GetCurrentProcessId()) > 0);
	HDESK desktop = CreateDesktopW(desktopName, NULL, NULL, 0, GENERIC_ALL, NULL);
	CHECK(desktop && SetThreadDesktop(desktop));
	CHECK(ImmDisableIME(0));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	CHECK(RegisterClassW(&wc));
	HWND window = CreateWindowW(wc.lpszClassName, L"DockPanel accessibility audit", WS_OVERLAPPEDWINDOW,
		0, 0, 480, 350, NULL, NULL, wc.hInstance, NULL);
	CHECK(window);
	SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)&f);
	ShowWindow(window, SW_SHOWNOACTIVATE);
	makeFixture(&f, window, &proxy);

	HANDLE client = startClient(window, desktopName);
	DWORD started = GetTickCount(), result;
	for (;;) {
		DWORD wait = MsgWaitForMultipleObjects(1, &client, FALSE, 50, QS_ALLINPUT);
		if (wait == WAIT_OBJECT_0) break;
		CHECK(wait == WAIT_OBJECT_0 + 1 || wait == WAIT_TIMEOUT);
		if (GetTickCount() - started >= 15000) {
			CHECK(TerminateProcess(client, 1));
			fprintf(stderr, "DockPanel UIA client timed out\n");
			break;
		}
		MSG message;
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	CHECK(WaitForSingleObject(client, 1000) == WAIT_OBJECT_0 && GetExitCodeProcess(client, &result));
	CloseHandle(client);
	OK(xuiDestroyChecked(f.context));
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	return (int)result;
}
