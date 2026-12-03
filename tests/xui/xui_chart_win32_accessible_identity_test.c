#define COBJMACROS
#define INITGUID
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

enum { WIDTH = 420, HEIGHT = 300, WARM = 32, EDIT = WM_APP + 1, REBUILD,
	STALE_LOCAL, VISIBLE, WARM_NOOP, REENTRANT_FOCUS, RESIZE_TAIL, TAIL_MATRIX, TAIL_FOCUS, DESTROY_CHART };
enum { REBUILD_SERIES = 1, REBUILD_SUFFIX };
static xui_context context;
static xui_widget chart;
static xui_test_proxy_state_t proxy;
static uint64_t old_point, old_legend;
static int checks, failures, focus_rebuilds, rebuild_armed;

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "Setup line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define HR(c) do { HRESULT hr = (c); if (FAILED(hr)) { fprintf(stderr, "Setup line %d: %s (%08lx)\n", \
	__LINE__, #c, (unsigned long)hr); ExitProcess(2); } } while (0)

static void check(int pass, const char* label)
{
	++checks;
	if (!pass) ++failures;
	printf("%s: %s\n", pass ? "PASS" : "FAIL", label);
}

static void set_points(const char* label, double x)
{
	const xui_chart_point_t points[] = {{.x = x, .y = 5, .label = label}, {.x = 8, .y = 8, .label = "Second point"}};
	REQUIRE(xuiChartSetSeriesData(chart, 0, points, (int)COUNT(points)) == XUI_OK);
}

static void set_tail_points(int count, int regrown)
{
	xui_chart_point_t points[] = {
		{.x = 1, .y = 2, .label = "Tail prefix"},
		{.x = 2, .y = 3, .label = "Second point"},
		{.x = 3, .y = 4, .label = "Third point"},
		{.x = 4, .y = 5, .label = "Fourth point"},
		{.x = 5, .y = 6, .label = "Fifth point"},
		{.x = 6, .y = 7, .label = "Sixth point"},
		{.x = 7, .y = 8, .label = "Seventh point"},
		{.x = 8, .y = 9, .label = "Eighth point"}
	};
	if (regrown) {
		points[1].label = "Regrown second point";
		points[1].y = 7;
	}
	REQUIRE(count >= 0 && count <= (int)COUNT(points));
	REQUIRE(xuiChartSetSeriesData(chart, 0, points, count) == XUI_OK);
}

static void set_other_points(int count)
{
	const xui_chart_point_t points[] = {
		{.x = 3, .y = 6, .label = "Other prefix"}, {.x = 6, .y = 3, .label = "Other tail"}
	};
	REQUIRE(count >= 0 && count <= (int)COUNT(points));
	REQUIRE(xuiChartSetSeriesData(chart, 1, points, count) == XUI_OK);
}

static void frame(void)
{
	REQUIRE(xuiUpdate(context, 0) == XUI_OK);
}

static uint64_t node_id(int index)
{
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	REQUIRE(xuiWidgetGetAccessibleNode(chart, index, &node) == XUI_OK);
	return node.iId;
}

static void rebuild(void)
{
	REQUIRE(xuiChartClearSeries(chart) == XUI_OK);
	REQUIRE(xuiChartAddSeries(chart, XUI_CHART_SERIES_SCATTER, "Replacement legend", NULL) == XUI_OK);
	set_points("Replacement point", 3);
}

static int rebuild_during_focus(xui_proxy test_proxy, int enabled)
{
	(void)test_proxy;
	if (enabled && rebuild_armed) {
		int mode = rebuild_armed;
		rebuild_armed = 0;
		++focus_rebuilds;
		if (mode == REBUILD_SERIES) rebuild();
		else {
			set_tail_points(1, 1);
			set_tail_points(3, 1);
		}
	}
	return XUI_OK;
}

static int point_action(uint64_t id, int action)
{
	return xuiWidgetPerformAccessibleAction(chart, id, action, NULL);
}

static int tail_matrix(void)
{
	const int sizes[] = {3, 5, 2, 4, 3, 6, 4, 7, 5, 8, 6, 8, 7, 8, 2, 7, 0, 6};
	uint64_t live[8], retired[COUNT(sizes) * COUNT(live)];
	int count = sizes[0], removed = 0, stable = 1, stale = 1, current = 1;
	uint64_t other_prefix = node_id(count + 1), other_tail = node_id(count + 2);
	uint64_t legend = node_id(count + 3), other_legend = node_id(count + 4);
	for (int i = 0; i < count; ++i) live[i] = node_id(i + 1);
	for (size_t step = 1; step < COUNT(sizes); ++step) {
		int next = sizes[step];
		for (int i = next; i < count; ++i) retired[removed++] = live[i];
		set_tail_points(next, 1);
		for (int i = 0; i < next; ++i) {
			uint64_t id = node_id(i + 1);
			if (i < count) stable &= id == live[i];
			current &= point_action(id, XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW) == XUI_OK;
			live[i] = id;
		}
		for (int i = 0; i < removed; ++i)
			stale &= point_action(retired[i], XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW) == XUI_ERROR_NOT_FOUND;
		count = next;
		stable &= other_prefix == node_id(count + 1) && other_tail == node_id(count + 2) &&
			legend == node_id(count + 3) && other_legend == node_id(count + 4);
	}
	set_other_points(1);
	set_other_points(2);
	for (int i = 0; i < count; ++i) stable &= live[i] == node_id(i + 1);
	stable &= other_prefix == node_id(count + 1) &&
		legend == node_id(count + 3) && other_legend == node_id(count + 4);
	stale &= other_tail != node_id(count + 2) &&
		point_action(other_tail, XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW) == XUI_ERROR_NOT_FOUND;
	current &= point_action(node_id(count + 2), XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW) == XUI_OK;
	frame();
	printf("Local resize matrix: %zu resizes, %d removed points; stable=%d stale=%d current=%d\n",
		COUNT(sizes) - 1 + 2, removed + 1, stable, stale, current);
	return stable && stale && current;
}

static LRESULT CALLBACK provider_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	switch (message) {
	case EDIT:
		set_points("Edited point", 4);
		frame();
		return node_id(1) == old_point && node_id(3) == old_legend;
	case REBUILD:
		rebuild();
		frame();
		return 1;
	case STALE_LOCAL: {
		int point = xuiWidgetPerformAccessibleAction(chart, old_point, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL);
		int legend = xuiWidgetPerformAccessibleAction(chart, old_legend, XUI_ACCESSIBLE_ACTION_TOGGLE, NULL);
		printf("Retired local actions: point=%d legend=%d\n", point, legend);
		return point == XUI_ERROR_NOT_FOUND && legend == XUI_ERROR_NOT_FOUND;
	}
	case VISIBLE:
		return xuiChartGetSeriesVisible(chart, 0);
	case WARM_NOOP: {
		frame();
		int revision = (int)xuiWidgetGetAccessibilityRevision(chart);
		int requested = proxy.iFrameRequestCount;
		uint64_t point = node_id(1), legend = node_id(3);
		for (int i = 0; i < WARM; ++i) set_points("Replacement point", 3);
		frame();
		int revisions = (int)xuiWidgetGetAccessibilityRevision(chart) - revision;
		int frames = proxy.iFrameRequestCount - requested;
		printf("%d identical writes: revision delta=%d, frame requests=%d\n", WARM, revisions, frames);
		return revisions == 0 && frames == 0 && point == node_id(1) && legend == node_id(3);
	}
	case REENTRANT_FOCUS: {
		REQUIRE(xuiSetFocusWidget(context, NULL) == XUI_OK);
		/* IME state is synchronized during focus changes; focus events are queued. */
		REQUIRE(xuiWidgetSetImeMode(chart, XUI_IME_ENABLED) == XUI_OK);
		uint64_t point = node_id(1);
		rebuild_armed = REBUILD_SERIES;
		int status = point_action(point, XUI_ACCESSIBLE_ACTION_SET_SELECTION);
		rebuild_armed = 0;
		REQUIRE(xuiWidgetSetImeMode(chart, XUI_IME_DISABLED) == XUI_OK);
		frame();
		printf("Reentrant focus: callback=%d action=%d\n", focus_rebuilds, status);
		return focus_rebuilds == 1 && status == XUI_ERROR_NOT_FOUND && node_id(1) != point;
	}
	case RESIZE_TAIL:
		set_tail_points((int)wp, 1);
		frame();
		return 1;
	case TAIL_MATRIX:
		return tail_matrix();
	case TAIL_FOCUS: {
		REQUIRE(xuiSetFocusWidget(context, NULL) == XUI_OK);
		REQUIRE(xuiWidgetSetImeMode(chart, XUI_IME_ENABLED) == XUI_OK);
		uint64_t prefix = node_id(1), tail = node_id(2);
		uint64_t target = wp ? prefix : tail;
		int callbacks = focus_rebuilds;
		rebuild_armed = REBUILD_SUFFIX;
		int status = point_action(target, XUI_ACCESSIBLE_ACTION_SET_SELECTION);
		rebuild_armed = 0;
		REQUIRE(xuiWidgetSetImeMode(chart, XUI_IME_DISABLED) == XUI_OK);
		frame();
		printf("Reentrant suffix resize (%s): callbacks=%d action=%d\n", wp ? "prefix" : "tail",
			focus_rebuilds - callbacks, status);
		return focus_rebuilds - callbacks == 1 && status == (wp ? XUI_OK : XUI_ERROR_NOT_FOUND) &&
			prefix == node_id(1) && (wp || tail != node_id(2));
	}
	case DESTROY_CHART:
		REQUIRE(xuiWidgetDestroyChecked(chart) == XUI_OK);
		chart = NULL;
		frame();
		return 1;
	default:
		return DefWindowProcW(window, message, wp, lp);
	}
}

static IUIAutomationElement* find(IUIAutomation* ui, IUIAutomationElement* host, const wchar_t* name)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* element = NULL;
	VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
	REQUIRE(value.bstrVal);
	HR(IUIAutomation_CreatePropertyCondition(ui, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, condition, &element));
	IUIAutomationCondition_Release(condition);
	REQUIRE(element);
	return element;
}

static IUnknown* pattern(IUIAutomationElement* element, PATTERNID id)
{
	IUnknown* result = NULL;
	HR(IUIAutomationElement_GetCurrentPattern(element, id, &result));
	if (!result) fprintf(stderr, "Missing pattern %d\n", (int)id);
	REQUIRE(result);
	return result;
}

static int same(IUIAutomation* ui, IUIAutomationElement* a, IUIAutomationElement* b)
{
	BOOL result = FALSE;
	HR(IUIAutomation_CompareElements(ui, a, b, &result));
	return !!result;
}

static int different_runtime_id(SAFEARRAY* old, IUIAutomationElement* current)
{
	SAFEARRAY* fresh = NULL;
	LONG *a, *b;
	HR(IUIAutomationElement_GetRuntimeId(current, &fresh));
	REQUIRE(old && fresh && SafeArrayGetDim(old) == 1 && SafeArrayGetDim(fresh) == 1);
	ULONG count = old->rgsabound[0].cElements;
	int different = count != fresh->rgsabound[0].cElements;
	if (!different) {
		HR(SafeArrayAccessData(old, (void**)&a));
		HR(SafeArrayAccessData(fresh, (void**)&b));
		different = memcmp(a, b, count * sizeof(*a)) != 0;
		HR(SafeArrayUnaccessData(fresh));
		HR(SafeArrayUnaccessData(old));
	}
	HR(SafeArrayDestroy(fresh));
	HR(SafeArrayDestroy(old));
	return different;
}

static int unavailable(IUIAutomationElement* element, const char* label)
{
	BSTR name = NULL;
	RECT bounds;
	HRESULT named = IUIAutomationElement_get_CurrentName(element, &name);
	HRESULT positioned = IUIAutomationElement_get_CurrentBoundingRectangle(element, &bounds);
	printf("%s: Name=%08lx '%ls' Bounds=%08lx\n", label, (unsigned long)named,
		name ? name : L"", (unsigned long)positioned);
	SysFreeString(name);
	return named == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE && positioned == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
}

static void tail_client_run(HWND window, IUIAutomation* ui, IUIAutomationElement* root)
{
	IUIAutomationElement* prefix = find(ui, root, L"Tail prefix");
	IUIAutomationElement* tail = find(ui, root, L"Second point");
	IUIAutomationElement* last = find(ui, root, L"Fourth point");
	IUIAutomationElement* other = find(ui, root, L"Other prefix");
	IUIAutomationElement* legend = find(ui, root, L"Original legend");
	IUIAutomationElement* other_legend = find(ui, root, L"Other legend");
	IUIAutomationScrollItemPattern* reveal = (IUIAutomationScrollItemPattern*)pattern(tail, UIA_ScrollItemPatternId);
	SAFEARRAY* tail_id = NULL;
	HR(IUIAutomationElement_GetRuntimeId(tail, &tail_id));
	REQUIRE(SendMessageW(window, RESIZE_TAIL, 1, 0));
	check(unavailable(tail, "Tail while absent"), "Removed tail is unavailable before growth");
	REQUIRE(SendMessageW(window, RESIZE_TAIL, 3, 0));
	check(unavailable(tail, "Removed and regrown tail"),
		"Tail object stays unavailable after shrinking and regrowing a live series");
	IUIAutomationElement* regrown = find(ui, root, L"Regrown second point");
	check(different_runtime_id(tail_id, regrown), "Regrown point has a different native runtime ID");
	HRESULT stale_reveal = IUIAutomationScrollItemPattern_ScrollIntoView(reveal);
	printf("Retired tail ScrollIntoView=%08lx\n", (unsigned long)stale_reveal);
	check(stale_reveal == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE, "Old tail cannot scroll the regrown point");
	IUIAutomationScrollItemPattern* new_reveal = (IUIAutomationScrollItemPattern*)pattern(regrown, UIA_ScrollItemPatternId);
	check(IUIAutomationScrollItemPattern_ScrollIntoView(new_reveal) == S_OK, "Current tail can scroll into view");

	REQUIRE(SendMessageW(window, RESIZE_TAIL, 6, 0));
	check(unavailable(last, "Old last point after longer growth"), "Growing past the old length cannot revive its last point");
	IUIAutomationElement* same_prefix = find(ui, root, L"Tail prefix");
	IUIAutomationElement* same_other = find(ui, root, L"Other prefix");
	IUIAutomationElement* same_legend = find(ui, root, L"Original legend");
	IUIAutomationElement* same_other_legend = find(ui, root, L"Other legend");
	IUIAutomationElement* same_regrown = find(ui, root, L"Regrown second point");
	check(same(ui, prefix, same_prefix), "Surviving prefix keeps its native identity");
	check(same(ui, other, same_other), "Other series point keeps its native identity");
	check(same(ui, legend, same_legend) && same(ui, other_legend, same_other_legend),
		"Both series legends keep their native identities");
	check(same(ui, regrown, same_regrown), "Pure append preserves a previously regrown point");
	REQUIRE(SendMessageW(window, RESIZE_TAIL, 3, 0));
	check(SendMessageW(window, TAIL_MATRIX, 0, 0), "Local IDs survive or retire exactly as expected across varied resizes");
	check(SendMessageW(window, TAIL_FOCUS, 0, 0), "Focus reentry rejects the removed tail action");
	check(SendMessageW(window, TAIL_FOCUS, 1, 0), "Focus reentry still accepts the retained prefix action");

	IUIAutomationScrollItemPattern_Release(new_reveal);
	IUIAutomationScrollItemPattern_Release(reveal);
	IUIAutomationElement* elements[] = {prefix, tail, last, other, legend, other_legend,
		regrown, same_prefix, same_other, same_legend, same_other_legend, same_regrown};
	for (size_t i = 0; i < COUNT(elements); ++i) IUIAutomationElement_Release(elements[i]);
}

static int client_run(HWND window, int tail_only)
{
	IUIAutomation* ui = NULL;
	IUIAutomationElement* host = NULL;
	RECT before, after;
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&ui));
	HR(IUIAutomation_ElementFromHandle(ui, window, &host));
	REQUIRE(host);
	IUIAutomationElement* root = find(ui, host, L"Chart audit root");
	if (tail_only) {
		tail_client_run(window, ui, root);
		goto release_client;
	}
	IUIAutomationElement* point = find(ui, root, L"Original point");
	IUIAutomationElement* legend = find(ui, root, L"Original legend");
	SAFEARRAY *point_id = NULL, *legend_id = NULL;
	HR(IUIAutomationElement_GetRuntimeId(point, &point_id));
	HR(IUIAutomationElement_GetRuntimeId(legend, &legend_id));
	IUIAutomationScrollItemPattern* reveal = (IUIAutomationScrollItemPattern*)pattern(point, UIA_ScrollItemPatternId);
	IUIAutomationTogglePattern* toggle = (IUIAutomationTogglePattern*)pattern(legend, UIA_TogglePatternId);
	check(!same(ui, point, legend), "Point and legend have different native identities");
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(point, &before));
	check(SendMessageW(window, EDIT, 0, 0), "A same-length data edit preserves local point and legend IDs");
	IUIAutomationElement* edited = find(ui, root, L"Edited point");
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(point, &after));
	check(same(ui, point, edited) && before.left < after.left && after.right > after.left,
		"The same native point follows an in-place geometry change");
	IUIAutomationElement_Release(edited);

	REQUIRE(SendMessageW(window, REBUILD, 0, 0));
	IUIAutomationElement* root_after = find(ui, host, L"Chart audit root");
	IUIAutomationElement* new_point = find(ui, root_after, L"Replacement point");
	IUIAutomationElement* new_legend = find(ui, root_after, L"Replacement legend");
	check(same(ui, root, root_after), "Clear and rebuild does not replace the Chart root");
	check(different_runtime_id(point_id, new_point), "Replacement point has a new native identity");
	check(different_runtime_id(legend_id, new_legend), "Replacement legend has a new native identity");
	check(unavailable(point, "Old point"), "Old point properties are unavailable");
	check(unavailable(legend, "Old legend"), "Old legend properties are unavailable");
	HRESULT stale_reveal = IUIAutomationScrollItemPattern_ScrollIntoView(reveal);
	HRESULT stale_toggle = IUIAutomationTogglePattern_Toggle(toggle);
	printf("Retired native actions: ScrollIntoView=%08lx Toggle=%08lx\n",
		(unsigned long)stale_reveal, (unsigned long)stale_toggle);
	check(stale_reveal == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE, "Old point cannot scroll the replacement");
	check(stale_toggle == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE, "Old legend cannot toggle the replacement");
	check(SendMessageW(window, VISIBLE, 0, 0) == 1, "Old native actions leave replacement visible");
	IUIAutomationTogglePattern* new_toggle = (IUIAutomationTogglePattern*)pattern(new_legend, UIA_TogglePatternId);
	if (!SendMessageW(window, VISIBLE, 0, 0)) HR(IUIAutomationTogglePattern_Toggle(new_toggle));
	check(SendMessageW(window, STALE_LOCAL, 0, 0), "Retired local IDs cannot act on the replacement");
	if (!SendMessageW(window, VISIBLE, 0, 0)) HR(IUIAutomationTogglePattern_Toggle(new_toggle));
	HR(IUIAutomationTogglePattern_Toggle(new_toggle));
	check(!SendMessageW(window, VISIBLE, 0, 0), "Current legend can hide the series");
	HR(IUIAutomationTogglePattern_Toggle(new_toggle));
	check(SendMessageW(window, VISIBLE, 0, 0) == 1, "Current legend can show the series again");
	check(SendMessageW(window, WARM_NOOP, 0, 0), "Unchanged data writes do not invalidate or reissue IDs");
	check(SendMessageW(window, REENTRANT_FOCUS, 0, 0), "A focus callback can rebuild without transferring the old action");
	IUIAutomationElement_Release(new_point);
	IUIAutomationElement_Release(new_legend);
	new_point = find(ui, root_after, L"Replacement point");
	new_legend = find(ui, root_after, L"Replacement legend");

	REQUIRE(SendMessageW(window, DESTROY_CHART, 0, 0));
	check(unavailable(new_point, "Destroyed point"), "Destroying Chart retires its current point");
	check(unavailable(new_legend, "Destroyed legend"), "Destroying Chart retires its current legend");
	IUIAutomationTogglePattern_Release(new_toggle);
	IUIAutomationTogglePattern_Release(toggle);
	IUIAutomationScrollItemPattern_Release(reveal);
	IUIAutomationElement_Release(new_legend);
	IUIAutomationElement_Release(new_point);
	IUIAutomationElement_Release(root_after);
	IUIAutomationElement_Release(legend);
	IUIAutomationElement_Release(point);
release_client:
	IUIAutomationElement_Release(root);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(ui);
	CoUninitialize();
	printf("Chart remote UIA identity: %d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}

int main(int argc, char** argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	int tail_only = !strcmp(argv[argc - 1], "--tail-gap");
	if (argc == 3 + tail_only && !strcmp(argv[1], "--client"))
		return client_run((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10), tail_only);
	REQUIRE(argc == 1 + tail_only);
	char dll[MAX_PATH];
	DWORD length = GetModuleFileNameA(GetModuleHandleW(L"xge.dll"), dll, COUNT(dll));
	REQUIRE(length > 0 && length < COUNT(dll));
	printf("Loaded DLL: %s\n", dll);

	wchar_t desktop_name[64], exe[MAX_PATH], command[MAX_PATH + 100];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	REQUIRE(swprintf(desktop_name, COUNT(desktop_name), L"XUI-ChartIdentity-%lu", GetCurrentProcessId()) > 0);
	HDESK desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	REQUIRE(desktop && SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	WNDCLASSW wc = {.lpfnWndProc = provider_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"XUI.ChartIdentity"};
	REQUIRE(RegisterClassW(&wc));
	HWND window = CreateWindowW(wc.lpszClassName, L"Chart remote UIA provider", WS_POPUP,
		0, 0, WIDTH, HEIGHT, NULL, NULL, wc.hInstance, NULL);
	REQUIRE(window);
	xui_widget root;
	xui_font font;
	xui_context_desc_t context_desc = {.iSize = sizeof(context_desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_chart_desc_t chart_desc = {.iSize = sizeof(chart_desc)};
	xuiTestProxyInit(&proxy);
	proxy.tProxy.imeSetEnabled = rebuild_during_focus;
	xuiTestProxyEnableFrameClock(&proxy, 1);
	REQUIRE(xuiCreateEx(&context_desc, &context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK);
	REQUIRE(proxy.tProxy.fontLoadFile(&proxy.tProxy, &font, "test.ttf", 16, 0) == XUI_OK);
	REQUIRE(xuiSetDefaultFont(context, font) == XUI_OK && xuiSetViewportSize(context, WIDTH, HEIGHT) == XUI_OK);
	REQUIRE(xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK);
	REQUIRE(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK);
	REQUIRE(xuiChartCreate(context, &chart, &chart_desc) == XUI_OK && xuiWidgetAddChild(root, chart) == XUI_OK);
	REQUIRE(xuiChartSetXAxis(chart, XUI_CHART_AXIS_VALUE) == XUI_OK);
	REQUIRE(xuiWidgetSetAccessibleName(chart, "Chart audit root") == XUI_OK);
	REQUIRE(xuiWidgetSetRect(chart, (xui_rect_t){20, 20, WIDTH - 40, HEIGHT - 40}) == XUI_OK);
	REQUIRE(xuiChartSetViewRange(chart, 0, 10, 0, 10) == XUI_OK);
	REQUIRE(xuiChartAddSeries(chart, XUI_CHART_SERIES_SCATTER, "Original legend", NULL) == XUI_OK);
	if (tail_only) {
		set_tail_points(4, 0);
		REQUIRE(xuiChartAddSeries(chart, XUI_CHART_SERIES_SCATTER, "Other legend", NULL) == XUI_OK);
		set_other_points(2);
	} else set_points("Original point", 2);
	REQUIRE(xuiLayout(context) == XUI_OK);
	REQUIRE(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, WIDTH, HEIGHT}) == XUI_OK);
	ShowWindow(window, SW_SHOW);
	SetActiveWindow(window);
	SetFocus(window);
	frame();
	if (!tail_only) {
		old_point = node_id(1);
		old_legend = node_id(3);
	}

	length = GetModuleFileNameW(NULL, exe, COUNT(exe));
	REQUIRE(length > 0 && length < COUNT(exe));
	REQUIRE(swprintf(command, COUNT(command), L"\"%ls\" --client %llu%ls", exe,
		(unsigned long long)(UINT_PTR)window, tail_only ? L" --tail-gap" : L"") > 0);
	STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop_name};
	PROCESS_INFORMATION child;
	REQUIRE(CreateProcessW(exe, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
	CloseHandle(child.hThread);
	ULONGLONG start = GetTickCount64();
	DWORD status, wait;
	while ((wait = MsgWaitForMultipleObjects(1, &child.hProcess, FALSE, 50, QS_ALLINPUT)) != WAIT_OBJECT_0) {
		REQUIRE(wait == WAIT_TIMEOUT || wait == WAIT_OBJECT_0 + 1);
		if (GetTickCount64() - start >= 20000) {
			TerminateProcess(child.hProcess, 2);
			REQUIRE(0 && "remote UIA client timed out");
		}
		MSG message;
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	REQUIRE(GetExitCodeProcess(child.hProcess, &status));
	CloseHandle(child.hProcess);
	REQUIRE(xuiDestroyChecked(context) == XUI_OK);
	proxy.tProxy.fontDestroy(&proxy.tProxy, font);
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	REQUIRE(SetThreadDesktop(original) && CloseDesktop(desktop));
	return (int)status;
}
