/* Retain UIA identities across adapter publications, or audit focus versus selection. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define CHECK(c) do { if (!(c)) { printf("ERROR line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { printf("ERROR line %d: %08lx %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(2); } } while (0)
#define OK(c) CHECK((c) == XUI_OK)

enum { PARENT = 0, TARGET = INT_MAX, SIBLING = 87, REPLACEMENT = 125,
	REFRESH = WM_APP + 1, CHECKED, DIRECT_ACTION, SEED_FOCUS, SET_SELECTION, QUERY_SELECTION,
	QUERY_SELECT_COUNT };

typedef struct fixture_t {
	xui_context context;
	xui_widget tree;
	int phase;
	int focus_mode;
	uint64_t target_id, parent_id;
} fixture_t;

static int adapter_count(xui_widget tree, void* user)
{
	(void)tree;
	(void)user;
	return 3;
}

static int adapter_node(xui_widget tree, int index, xui_tree_view_node_t* node, void* user)
{
	const int order[][3] = {{PARENT, TARGET, SIBLING}, {SIBLING, PARENT, TARGET},
		{SIBLING, PARENT, REPLACEMENT}};
	fixture_t* f = user;
	int id = order[f->phase][index];
	(void)tree;
	*node = (xui_tree_view_node_t){.iId = id,
		.iParent = (id == TARGET || id == REPLACEMENT) ? PARENT : -1,
		.sText = id == PARENT ? "Parent" : id == TARGET ? "Target" :
			id == SIBLING ? "Sibling" : "Replacement",
		.bExpanded = id == PARENT && !f->focus_mode, .bEnabled = 1, .bCheckReserved = id != SIBLING};
	return XUI_OK;
}

static xui_accessible_node_t read_node(xui_widget tree, int index)
{
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	OK(xuiWidgetGetAccessibleNode(tree, index, &node));
	return node;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	fixture_t* f = (fixture_t*)GetWindowLongPtrW(window, GWLP_USERDATA);
	if (message == REFRESH) {
		f->phase = (int)wp;
		OK(xuiTreeViewRefreshAdapter(f->tree));
		OK(xuiLayout(f->context));
		int child = f->phase == 1 ? TARGET : REPLACEMENT;
		int pos = xuiTreeViewFindNode(f->tree, child);
		CHECK(pos == 2);
		xui_accessible_node_t node = read_node(f->tree, pos + 1);
		float bounds_y = node.tBounds.fY;
		xui_accessible_node_t parent = read_node(f->tree, 2);
		CHECK(parent.iRole == XUI_ACCESSIBLE_ROLE_TREE_ITEM &&
			node.iRole == XUI_ACCESSIBLE_ROLE_TREE_ITEM && node.iParentId == parent.iId &&
			(parent.iState & XUI_ACCESSIBLE_STATE_EXPANDED) && node.tBounds.fH > 0);
		int snapshot_ok = parent.iId == f->parent_id &&
			(f->phase == 1 ? node.iId == f->target_id : node.iId != f->target_id);
		printf("snapshot phase=%d parent=%llu child=%llu y=%.1f\n", f->phase,
			(unsigned long long)parent.iId, (unsigned long long)node.iId, bounds_y);
		return snapshot_ok;
	}
	if (message == CHECKED) return xuiTreeViewGetNodeChecked(f->tree, (int)wp);
	if (message == DIRECT_ACTION)
		return xuiWidgetPerformAccessibleAction(f->tree, f->target_id, XUI_ACCESSIBLE_ACTION_TOGGLE, NULL);
	if (message == SEED_FOCUS) {
		OK(xuiTreeViewSetSelected(f->tree, TARGET));
		OK(xuiSetFocusWidget(f->context, f->tree));
		return 0;
	}
	if (message == SET_SELECTION) return xuiTreeViewSetSelected(f->tree, (int)wp);
	if (message == QUERY_SELECTION) return xuiTreeViewGetSelected(f->tree);
	if (message == QUERY_SELECT_COUNT) return xuiTreeViewGetSelectCount(f->tree);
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

typedef struct client_args_t {
	HWND window;
	HDESK desktop;
	int focus_mode;
} client_args_t;

static int focus_case(HWND window, IUIAutomationElement* element, const char* label,
	int expected_selection, int target, int select)
{
	IUIAutomationSelectionItemPattern* selection = NULL;
	BOOL focused = FALSE, selected = FALSE, offscreen = TRUE;
	const int before = (int)SendMessageW(window, QUERY_SELECTION, 0, 0);
	const int notices = (int)SendMessageW(window, QUERY_SELECT_COUNT, 0, 0);
	HR(IUIAutomationElement_GetCurrentPattern(element, UIA_SelectionItemPatternId, (IUnknown**)&selection));
	CHECK(selection);
	if (select) HR(IUIAutomationSelectionItemPattern_Select(selection));
	else HR(IUIAutomationElement_SetFocus(element));
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(element, &focused));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(element, &offscreen));
	HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(selection, &selected));
	IUIAutomationSelectionItemPattern_Release(selection);
	const int after = (int)SendMessageW(window, QUERY_SELECTION, 0, 0);
	const int delta = (int)SendMessageW(window, QUERY_SELECT_COUNT, 0, 0) - notices;
	const int passed = focused && !offscreen && after == expected_selection &&
		!!selected == (target == expected_selection) && delta == select;
	printf("%s %s: selected=%d->%d expected=%d native-selected=%d focused=%d offscreen=%d notices=%d\n",
		passed ? "PASS" : "FAIL", label, before, after, expected_selection,
		(int)selected, (int)focused, (int)offscreen, delta);
	return !passed;
}

static int focus_selection(HWND window, IUIAutomation* client, IUIAutomationElement* view)
{
	IUIAutomationElement* sibling = named(client, view, L"Sibling");
	IUIAutomationElement* target = named(client, view, L"Target");
	BOOL offscreen = FALSE;
	int failures = 0;
	OK(SendMessageW(window, SET_SELECTION, PARENT, 0));
	failures += focus_case(window, sibling, "visible focus preserves selection", PARENT, SIBLING, 0);
	OK(SendMessageW(window, SET_SELECTION, PARENT, 0));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(target, &offscreen));
	CHECK(offscreen);
	failures += focus_case(window, target, "collapsed child focus reveals without selecting", PARENT, TARGET, 0);
	const int selection = (int)SendMessageW(window, QUERY_SELECTION, 0, 0);
	failures += focus_case(window, target, "repeated focus is idempotent", selection, TARGET, 0);
	OK(SendMessageW(window, SET_SELECTION, (WPARAM)-1, 0));
	failures += focus_case(window, sibling, "focus preserves empty selection", -1, SIBLING, 0);
	failures += focus_case(window, target, "explicit selection still selects and notifies", TARGET, TARGET, 1);
	IUIAutomationElement_Release(target);
	IUIAutomationElement_Release(sibling);
	printf("TreeView UIA focus: %d/5 passed, %d failed\n", 5 - failures, failures);
	return failures ? 1 : 0;
}

static DWORD WINAPI client_thread(void* user)
{
	const client_args_t* args = user;
	HWND window = args->window;
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *view, *target, *fresh;
	IUIAutomationTogglePattern* toggle = NULL;
	int failures = 0;
	CHECK(SetThreadDesktop(args->desktop));
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	CHECK(host);
	view = named(client, host, L"Round 77 TreeView");
	if (args->focus_mode) {
		const int result = focus_selection(window, client, view);
		IUIAutomationElement_Release(view);
		IUIAutomationElement_Release(host);
		IUIAutomation_Release(client);
		CoUninitialize();
		return result;
	}
	target = named(client, view, L"Target");
	HR(IUIAutomationElement_GetCurrentPattern(target, UIA_TogglePatternId, (IUnknown**)&toggle));
	CHECK(toggle);
	RECT before, retained, live;
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(target, &before));
	(void)SendMessageW(window, SEED_FOCUS, 0, 0);
	if (!SendMessageW(window, REFRESH, 1, 0)) {
		puts("FAIL reorder: XUI node and parent IDs changed");
		++failures;
	}
	fresh = named(client, view, L"Target");
	BOOL same = FALSE, focused = FALSE;
	BSTR name = NULL;
	HR(IUIAutomation_CompareElements(client, target, fresh, &same));
	HR(IUIAutomationElement_get_CurrentName(target, &name));
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(target, &focused));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(target, &retained));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(fresh, &live));
	printf("reorder: same=%d focused=%d top before=%ld retained=%ld live=%ld\n",
		(int)same, (int)focused, before.top, retained.top, live.top);
	if (!same || !name || wcscmp(name, L"Target") != 0 || !focused ||
		live.top <= before.top || !EqualRect(&retained, &live)) {
		puts("FAIL reorder: retained UIA identity, focus or bounds belong to a different row");
		++failures;
	}
	SysFreeString(name);
	IUIAutomationElement_Release(fresh);

	HRESULT action = IUIAutomationTogglePattern_Toggle(toggle);
	int hit_target = (int)SendMessageW(window, CHECKED, TARGET, 0);
	int hit_parent = (int)SendMessageW(window, CHECKED, PARENT, 0);
	printf("reorder: toggle=%08lx target=%d parent=%d\n", (unsigned long)action, hit_target, hit_parent);
	if (action != S_OK || !hit_target || hit_parent) {
		puts("FAIL reorder: retained Toggle did not affect only its target");
		++failures;
	}
	int removed = (int)SendMessageW(window, REFRESH, 2, 0);
	action = IUIAutomationTogglePattern_Toggle(toggle);
	int native_parent = (int)SendMessageW(window, CHECKED, PARENT, 0);
	int native_replacement = (int)SendMessageW(window, CHECKED, REPLACEMENT, 0);
	int direct = (int)SendMessageW(window, DIRECT_ACTION, 0, 0);
	hit_parent = (int)SendMessageW(window, CHECKED, PARENT, 0);
	int hit_replacement = (int)SendMessageW(window, CHECKED, REPLACEMENT, 0);
	printf("remove: toggle=%08lx parent=%d replacement=%d; direct=%d parent=%d replacement=%d\n",
		(unsigned long)action, native_parent, native_replacement, direct, hit_parent, hit_replacement);
	if (!removed || action != (HRESULT)UIA_E_ELEMENTNOTAVAILABLE || direct != XUI_ERROR_NOT_FOUND ||
		native_parent || native_replacement || hit_parent || hit_replacement) {
		puts("FAIL remove: stale actions remained live");
		++failures;
	}
	IUIAutomationTogglePattern_Release(toggle);
	IUIAutomationElement_Release(target);
	IUIAutomationElement_Release(view);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return failures ? 1 : 0;
}

typedef struct owner_args_t {
	HDESK desktop;
	int focus_mode;
} owner_args_t;

static DWORD WINAPI owner_thread(void* user)
{
	const owner_args_t* owner = user;
	HDESK desktop = owner->desktop;
	WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.TreeView.Round77"};
	fixture_t f = {.focus_mode = owner->focus_mode};
	xui_test_proxy_state_t proxy;
	CHECK(SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	CHECK(RegisterClassW(&wc));
	HWND window = CreateWindowW(wc.lpszClassName, L"TreeView accessibility probe", WS_OVERLAPPEDWINDOW,
		20, 20, 260, 210, NULL, NULL, wc.hInstance, NULL);
	RECT rect;
	CHECK(window && GetClientRect(window, &rect));
	SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)&f);
	xuiTestProxyInit(&proxy);
	OK(xuiCreate(&f.context));
	OK(xuiSetProxy(f.context, &proxy.tProxy));
	OK(xuiSetViewportSize(f.context, rect.right, rect.bottom));
	OK(xuiTreeViewCreate(f.context, &f.tree, NULL));
	OK(xuiSetRootWidget(f.context, f.tree));
	OK(xuiWidgetSetRect(f.tree, (xui_rect_t){0, 0, rect.right, rect.bottom}));
	OK(xuiWidgetSetAccessibleName(f.tree, "Round 77 TreeView"));
	OK(xuiTreeViewSetAdapter(f.tree, adapter_count, adapter_node, &f));
	OK(xuiLayout(f.context));
	xui_accessible_node_t root = read_node(f.tree, 0);
	xui_accessible_node_t parent = read_node(f.tree, 1);
	xui_accessible_node_t child = read_node(f.tree, 2);
	CHECK(root.iRole == XUI_ACCESSIBLE_ROLE_TREE && parent.iParentId == root.iId &&
		child.iParentId == parent.iId && child.iId != root.iId && parent.iId != root.iId);
	f.target_id = child.iId;
	f.parent_id = parent.iId;
	OK(xuiInternalNativeAccessibilityBind(f.context, window, (xui_rect_t){0, 0, rect.right, rect.bottom}));
	ShowWindow(window, SW_SHOWNOACTIVATE);
	client_args_t args = {.window = window, .desktop = desktop, .focus_mode = f.focus_mode};
	HANDLE thread = CreateThread(NULL, 0, client_thread, &args, 0, NULL);
	CHECK(thread);
	DWORD started = GetTickCount(), result;
	MSG message;
	while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
		CHECK(GetTickCount() - started < 15000);
		CHECK(MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT) != WAIT_FAILED);
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	CHECK(GetExitCodeThread(thread, &result));
	CloseHandle(thread);
	OK(xuiDestroyChecked(f.context));
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	return result;
}

int main(int argc, char** argv)
{
	wchar_t desktop_name[72];
	DWORD result;
	CHECK(argc == 1 || (argc == 2 && strcmp(argv[1], "--focus") == 0));
	setvbuf(stdout, NULL, _IONBF, 0);
	swprintf(desktop_name, ARRAYSIZE(desktop_name), L"XUI.TreeView.Round77.%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	CHECK(desktop);
	owner_args_t args = {.desktop = desktop, .focus_mode = argc == 2};
	HANDLE owner = CreateThread(NULL, 0, owner_thread, &args, 0, NULL);
	CHECK(owner && WaitForSingleObject(owner, 20000) == WAIT_OBJECT_0);
	CHECK(GetExitCodeThread(owner, &result));
	CloseHandle(owner);
	CHECK(CloseDesktop(desktop));
	return (int)result;
}
