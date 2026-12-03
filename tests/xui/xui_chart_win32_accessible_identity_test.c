#define COBJMACROS
#define INITGUID
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

enum { WIDTH = 420, HEIGHT = 300, WARM = 32, EDIT = WM_APP + 1, REBUILD,
	STALE_LOCAL, VISIBLE, WARM_NOOP, REENTRANT_FOCUS, RESIZE_TAIL, TAIL_MATRIX, TAIL_FOCUS, DESTROY_CHART,
	SELECTION_STEP };
enum { REBUILD_SERIES = 1, REBUILD_SUFFIX };
enum { MODE_IDENTITY, MODE_TAIL, MODE_SELECTION, MODE_TRANSITIONS, MODE_REENTRY_GAP };
static const char* const mode_names[] = {"identity", "tail-gap", "selection", "transitions", "reentry-gap"};
static const wchar_t* const mode_args[] = {L"", L" --tail-gap", L" --selection", L" --transitions", L" --reentry-gap"};
enum { FLUSH_SELECTION, CLIP_SELECTION, CLEAR_SELECTION_FOCUS, FOCUS_LEGEND, SELECTION_SCALE,
	SPARSE_PIE, ZERO_PIE, POSITIVE_PIE, PRESENTATION, HIDE_SHOW, ZERO_RESTORE,
	RETIRE_REGROW, SWITCH_RETIRE, REENTER_SHOW, REENTER_FALLBACK };
enum { LARGE_SERIES = 100000 };
static xui_context context;
static xui_widget chart;
static xui_test_proxy_state_t proxy;
static uint64_t old_point, old_legend;
static int checks, failures, focus_rebuilds, rebuild_armed;
static int transition_reentry, transition_calls;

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

static void set_pie(int positive)
{
	const xui_chart_point_t points[] = {
		{.value = 0, .label = "Zero slice"}, {.value = 2, .label = "First slice"},
		{.value = -2, .label = "Negative slice"}, {.value = positive ? 4 : 0, .label = "Last slice"}
	};
	REQUIRE(xuiChartSetSeriesData(chart, 1, points, (int)COUNT(points)) == XUI_OK);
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

static void reenter_selection_tree(xui_context ctx, xui_widget widget,
	const xui_accessibility_event_t* event, void* user)
{
	(void)ctx;
	(void)user;
	if (widget != chart || event->iType != XUI_ACCESSIBLE_EVENT_TREE_CHANGED || !transition_reentry) return;
	int step = transition_reentry;
	transition_reentry = 0;
	++transition_calls;
	if (step == REENTER_SHOW) REQUIRE(xuiChartSetSeriesVisible(chart, 0, 1) == XUI_OK);
	else {
		const xui_chart_point_t points[4] = {[3] = {.value = 4, .label = "Last slice"}};
		REQUIRE(xuiChartSetSeriesData(chart, 1, points, (int)COUNT(points)) == XUI_OK);
	}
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
	case SELECTION_STEP:
		switch (wp) {
		case FLUSH_SELECTION: break;
		case CLIP_SELECTION:
			REQUIRE(xuiChartSetViewRange(chart, 0, 4, 0, 6) == XUI_OK);
			break;
		case CLEAR_SELECTION_FOCUS:
			REQUIRE(xuiSetFocusWidget(context, NULL) == XUI_OK);
			break;
		case FOCUS_LEGEND:
			REQUIRE(point_action(node_id(3), XUI_ACCESSIBLE_ACTION_FOCUS) == XUI_OK);
			break;
		case SPARSE_PIE:
			REQUIRE(xuiChartAddSeries(chart, XUI_CHART_SERIES_PIE, "Pie legend", NULL) == XUI_OK);
			set_pie(1);
			break;
		case ZERO_PIE:
			set_pie(0);
			break;
		case POSITIVE_PIE:
			set_pie(1);
			break;
		case HIDE_SHOW:
			REQUIRE(xuiChartSetSeriesVisible(chart, 0, 0) == XUI_OK);
			REQUIRE(xuiChartSetSeriesVisible(chart, 0, 1) == XUI_OK);
			break;
		case ZERO_RESTORE:
			set_pie(0);
			REQUIRE(xuiChartSetSeriesVisible(chart, 0, 1) == XUI_OK);
			set_pie(1);
			break;
		case RETIRE_REGROW:
			set_tail_points(1, 1);
			set_tail_points(2, 1);
			break;
		case SWITCH_RETIRE:
			REQUIRE(!xuiWidgetGetEffectiveFocusable(chart));
			REQUIRE(point_action(node_id(2), XUI_ACCESSIBLE_ACTION_SET_SELECTION) == XUI_OK);
			set_tail_points(1, 1);
			break;
		case REENTER_SHOW:
		case REENTER_FALLBACK:
			REQUIRE(xuiSetAccessibilityEventCallback(context, reenter_selection_tree, NULL) == XUI_OK);
			transition_reentry = (int)wp;
			transition_calls = 0;
			if (wp == REENTER_SHOW) REQUIRE(xuiChartSetSeriesVisible(chart, 0, 0) == XUI_OK);
			else set_tail_points(0, 1);
			break;
		case PRESENTATION:
			REQUIRE(xuiChartSetLegendVisible(chart, lp != 0) == XUI_OK);
			REQUIRE(xuiChartSetTooltipVisible(chart, lp != 0) == XUI_OK);
			break;
		case SELECTION_SCALE: {
			xui_chart_point_t* points = calloc(LARGE_SERIES, sizeof(*points));
			REQUIRE(points);
			for (int i = 0; i < LARGE_SERIES; ++i) points[i].x = i;
			points[LARGE_SERIES - 1].label = "Far selection";
			REQUIRE(xuiChartSetSeriesData(chart, 0, points, LARGE_SERIES) == XUI_OK);
			free(points);
			REQUIRE(point_action(node_id(LARGE_SERIES), XUI_ACCESSIBLE_ACTION_SET_SELECTION) == XUI_OK);
			break;
		}
		default: REQUIRE(0);
		}
		frame();
		if (wp == REENTER_SHOW || wp == REENTER_FALLBACK) {
			REQUIRE(transition_calls == 1 && !transition_reentry);
			REQUIRE(xuiSetAccessibilityEventCallback(context, NULL, NULL) == XUI_OK);
		}
		REQUIRE(xuiDispatchPendingEvents(context) == XUI_OK);
		return 1;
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

enum { INVALIDATED, SELECTED_POINT, REMOVED_POINT, OTHER_EVENT, EVENT_COUNT };
static const EVENTID selection_event_ids[] = {UIA_Selection_InvalidatedEventId,
	UIA_SelectionItem_ElementSelectedEventId, UIA_SelectionItem_ElementRemovedFromSelectionEventId};
static SRWLOCK selection_lock = SRWLOCK_INIT;
static LONG selection_events[EVENT_COUNT];
static SAFEARRAY* selection_senders[COUNT(selection_event_ids)];

static ULONG STDMETHODCALLTYPE selection_ref(IUIAutomationEventHandler* self)
{ (void)self; return 1; }

static HRESULT STDMETHODCALLTYPE selection_query(IUIAutomationEventHandler* self, REFIID iid, void** out)
{
	if (!out) return E_POINTER;
	*out = NULL;
	if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationEventHandler)) return E_NOINTERFACE;
	*out = self;
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_selection(IUIAutomationEventHandler* self,
	IUIAutomationElement* sender, EVENTID event)
{
	(void)self;
	VARIANT id = {0};
	size_t code;
	for (code = 0; code < COUNT(selection_event_ids); ++code) {
		if (selection_event_ids[code] == event) break;
	}
	if (code != OTHER_EVENT &&
		(FAILED(IUIAutomationElement_GetCachedPropertyValue(sender, UIA_RuntimeIdPropertyId, &id)) ||
		 id.vt != (VT_ARRAY | VT_I4) || !id.parray)) code = OTHER_EVENT;
	AcquireSRWLockExclusive(&selection_lock);
	if (++selection_events[code] == 1 && code != OTHER_EVENT) {
		selection_senders[code] = id.parray;
		id.vt = VT_EMPTY;
	}
	ReleaseSRWLockExclusive(&selection_lock);
	VariantClear(&id);
	return S_OK;
}

static IUIAutomationEventHandlerVtbl selection_vtable = {selection_query, selection_ref, selection_ref, on_selection};
static IUIAutomationEventHandler selection_sink = {&selection_vtable};

static void listen_selection(IUIAutomation* ui, IUIAutomationElement* root, int enable)
{
	IUIAutomationCacheRequest* cache = NULL;
	if (enable) {
		HR(IUIAutomation_CreateCacheRequest(ui, &cache));
		HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_RuntimeIdPropertyId));
	}
	for (size_t i = 0; i < COUNT(selection_event_ids); ++i) {
		EVENTID event = selection_event_ids[i];
		if (enable) HR(IUIAutomation_AddAutomationEventHandler(ui, event, root, TreeScope_Subtree, cache, &selection_sink));
		else HR(IUIAutomation_RemoveAutomationEventHandler(ui, event, root, &selection_sink));
	}
	if (cache) IUIAutomationCacheRequest_Release(cache);
}

static int sender_matches(IUIAutomation* ui, SAFEARRAY* actual, IUIAutomationElement* expected)
{
	if (!actual || !expected) return 0;
	SAFEARRAY* id = NULL;
	BOOL equal = FALSE;
	HR(IUIAutomationElement_GetRuntimeId(expected, &id));
	HR(IUIAutomation_CompareRuntimeIds(ui, actual, id, &equal));
	SafeArrayDestroy(id);
	return equal != FALSE;
}

static void expect_selection_events(HWND window, IUIAutomation* ui, IUIAutomationElement* root,
	int invalidated, int item, IUIAutomationElement* sender, const char* label)
{
	REQUIRE(SendMessageW(window, SELECTION_STEP, FLUSH_SELECTION, 0));
	ULONGLONG start = GetTickCount64();
	while (invalidated && GetTickCount64() - start < 1200) {
		AcquireSRWLockShared(&selection_lock);
		int received = selection_events[INVALIDATED] && (item < 0 || selection_events[item]);
		ReleaseSRWLockShared(&selection_lock);
		if (received) break;
		Sleep(10);
	}
	Sleep(150);
	LONG counts[EVENT_COUNT];
	SAFEARRAY* senders[COUNT(selection_senders)];
	AcquireSRWLockExclusive(&selection_lock);
	memcpy(counts, selection_events, sizeof(counts));
	memcpy(senders, selection_senders, sizeof(senders));
	memset(selection_events, 0, sizeof(selection_events));
	memset(selection_senders, 0, sizeof(selection_senders));
	ReleaseSRWLockExclusive(&selection_lock);
	int exact = (!invalidated || sender_matches(ui, senders[INVALIDATED], root)) &&
		(item < 0 || sender_matches(ui, senders[item], sender));
	printf("  UIA: invalidated=%ld selected=%ld removed=%ld other=%ld exact-senders=%d\n",
		counts[INVALIDATED], counts[SELECTED_POINT], counts[REMOVED_POINT], counts[OTHER_EVENT], exact);
	check(counts[INVALIDATED] == invalidated && counts[SELECTED_POINT] == (item == SELECTED_POINT) &&
		counts[REMOVED_POINT] == (item == REMOVED_POINT) && counts[OTHER_EVENT] == 0 && exact, label);
	for (size_t i = 0; i < COUNT(senders); ++i) if (senders[i]) SafeArrayDestroy(senders[i]);
}

static IUIAutomationElement* current_selection(IUIAutomationSelectionPattern* selection, int* count)
{
	IUIAutomationElementArray* items = NULL;
	IUIAutomationElement* item = NULL;
	*count = 0;
	HR(IUIAutomationSelectionPattern_GetCurrentSelection(selection, &items));
	if (!items) return NULL;
	HR(IUIAutomationElementArray_get_Length(items, count));
	if (*count == 1) HR(IUIAutomationElementArray_GetElement(items, 0, &item));
	IUIAutomationElementArray_Release(items);
	return item;
}

static int selection_is(IUIAutomation* ui, IUIAutomationSelectionPattern* selection, IUIAutomationElement* target)
{
	int count;
	IUIAutomationElement* chosen = current_selection(selection, &count);
	int match = target ? count == 1 && chosen && same(ui, chosen, target) : count == 0;
	if (chosen) IUIAutomationElement_Release(chosen);
	return match;
}

static int item_selected(IUIAutomationSelectionItemPattern* item)
{
	BOOL value = FALSE;
	HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(item, &value));
	return value != FALSE;
}

static void selection_client_run(HWND window, IUIAutomation* ui, IUIAutomationElement* root)
{
	CONTROLTYPEID type = 0;
	IUIAutomationSelectionPattern* selection = NULL;
	HR(IUIAutomationElement_get_CurrentControlType(root, &type));
	HR(IUIAutomationElement_GetCurrentPattern(root, UIA_SelectionPatternId, (IUnknown**)&selection));
	check(type == UIA_GroupControlTypeId, "Chart root remains a Group");
	check(selection != NULL, "Chart Group exposes the native Selection pattern");
	IUIAutomationElement* legend = find(ui, root, L"Original legend");
	IUIAutomationTogglePattern* toggle = (IUIAutomationTogglePattern*)pattern(legend, UIA_TogglePatternId);
	IUnknown* legend_selection = NULL;
	HRESULT legend_result = IUIAutomationElement_GetCurrentPattern(legend, UIA_SelectionItemPatternId, &legend_selection);
	check(!legend_selection && (SUCCEEDED(legend_result) || legend_result == (HRESULT)UIA_E_NOTSUPPORTED),
		"Legend supports Toggle but not SelectionItem");
	if (legend_selection) IUnknown_Release(legend_selection);
	if (!selection) {
		IUIAutomationTogglePattern_Release(toggle);
		IUIAutomationElement_Release(legend);
		return;
	}
	IUIAutomationElement* first = find(ui, root, L"Original point");
	IUIAutomationElement* second = find(ui, root, L"Second point");
	IUIAutomationSelectionItemPattern* a = (IUIAutomationSelectionItemPattern*)pattern(first, UIA_SelectionItemPatternId);
	IUIAutomationSelectionItemPattern* b = (IUIAutomationSelectionItemPattern*)pattern(second, UIA_SelectionItemPatternId);
	IUIAutomationElement* container = NULL;
	BOOL multiple = TRUE, required = TRUE, offscreen = FALSE;
	HR(IUIAutomationSelectionPattern_get_CurrentCanSelectMultiple(selection, &multiple));
	HR(IUIAutomationSelectionPattern_get_CurrentIsSelectionRequired(selection, &required));
	check(!multiple && !required && selection_is(ui, selection, NULL), "Chart starts with optional, empty single selection");
	HR(IUIAutomationSelectionItemPattern_get_CurrentSelectionContainer(a, &container));
	check(container && same(ui, container, root), "Native point reports the exact Chart root as SelectionContainer");
	if (container) IUIAutomationElement_Release(container);
	HR(IUIAutomationSelectionItemPattern_AddToSelection(a));
	check(item_selected(a) && !item_selected(b) && selection_is(ui, selection, first), "Add selects an item into an empty Chart");
	check(IUIAutomationSelectionItemPattern_AddToSelection(b) == (HRESULT)UIA_E_INVALIDOPERATION &&
		selection_is(ui, selection, first), "Add rejects a different item while a selection exists");
	HR(IUIAutomationSelectionItemPattern_RemoveFromSelection(b));
	check(selection_is(ui, selection, first), "Removing an unselected item leaves the selection unchanged");
	REQUIRE(SendMessageW(window, SELECTION_STEP, FLUSH_SELECTION, 0));

	listen_selection(ui, root, 1);
	HR(IUIAutomationSelectionItemPattern_Select(b));
	check(!item_selected(a) && item_selected(b) && selection_is(ui, selection, second), "Select replaces the previous item");
	expect_selection_events(window, ui, root, 1, SELECTED_POINT, second, "Select reports the new item and invalidates its Chart once");
	HR(IUIAutomationSelectionItemPattern_Select(b));
	HR(IUIAutomationSelectionItemPattern_AddToSelection(b));
	expect_selection_events(window, ui, root, 0, -1, NULL, "Restating selection emits no duplicate event");
	REQUIRE(SendMessageW(window, SELECTION_STEP, CLIP_SELECTION, 0));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(second, &offscreen));
	check(offscreen && selection_is(ui, selection, second), "A plotted but clipped point stays selected and reports IsOffscreen");
	HR(IUIAutomationSelectionItemPattern_RemoveFromSelection(b));
	check(!item_selected(b) && selection_is(ui, selection, NULL), "Remove clears the optional selection");
	expect_selection_events(window, ui, root, 1, REMOVED_POINT, second, "Remove reports its live item and invalidates its Chart once");
	listen_selection(ui, root, 0);

	REQUIRE(SendMessageW(window, SELECTION_STEP, FOCUS_LEGEND, 0));
	check(selection_is(ui, selection, NULL), "Focusing the legend does not select it");
	REQUIRE(SendMessageW(window, SELECTION_STEP, CLEAR_SELECTION_FOCUS, 0));
	REQUIRE(SendMessageW(window, SELECTION_STEP, PRESENTATION, 0));
	BOOL focusable = TRUE;
	HR(IUIAutomationElement_get_CurrentIsKeyboardFocusable(second, &focusable));
	HR(IUIAutomationSelectionItemPattern_Select(b));
	check(!focusable && selection_is(ui, selection, second), "Select works when the Chart is not keyboard focusable");
	HR(IUIAutomationSelectionItemPattern_RemoveFromSelection(b));
	REQUIRE(SendMessageW(window, SELECTION_STEP, PRESENTATION, 1));
	HR(IUIAutomationSelectionItemPattern_AddToSelection(b));
	HR(IUIAutomationTogglePattern_Toggle(toggle));
	check(selection_is(ui, selection, NULL), "Hiding the selected series removes its point from selection");
	HR(IUIAutomationTogglePattern_Toggle(toggle));
	check(selection_is(ui, selection, NULL), "Showing a series does not resurrect its former selection");
	HR(IUIAutomationSelectionItemPattern_AddToSelection(b));
	REQUIRE(SendMessageW(window, RESIZE_TAIL, 1, 0));
	check(selection_is(ui, selection, NULL) && IUIAutomationSelectionItemPattern_Select(b) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE,
		"Retiring the selected point clears selection and invalidates old SelectionItem actions");

	REQUIRE(SendMessageW(window, SELECTION_STEP, SPARSE_PIE, 0));
	IUIAutomationElement* slice = find(ui, root, L"Last slice");
	IUIAutomationSelectionItemPattern* slice_item = (IUIAutomationSelectionItemPattern*)pattern(slice, UIA_SelectionItemPatternId);
	HR(IUIAutomationSelectionItemPattern_AddToSelection(slice_item));
	HR(IUIAutomationTogglePattern_Toggle(toggle));
	check(selection_is(ui, selection, slice) && item_selected(slice_item), "Sparse pie selection survives a preceding series changing its provider index");
	HR(IUIAutomationTogglePattern_Toggle(toggle));
	REQUIRE(SendMessageW(window, SELECTION_STEP, ZERO_PIE, 0));
	check(selection_is(ui, selection, NULL), "A pie slice that becomes zero is no longer selected");
	IUIAutomationSelectionItemPattern_Release(slice_item);
	IUIAutomationElement_Release(slice);

	REQUIRE(SendMessageW(window, SELECTION_STEP, SELECTION_SCALE, 0));
	LARGE_INTEGER frequency, start, end;
	REQUIRE(QueryPerformanceFrequency(&frequency) && QueryPerformanceCounter(&start));
	int matches = 1;
	for (int i = 0; i < WARM; ++i) {
		int count;
		BSTR name = NULL;
		IUIAutomationElement* far_point = current_selection(selection, &count);
		if (far_point) HR(IUIAutomationElement_get_CurrentName(far_point, &name));
		matches &= count == 1 && name && !wcscmp(name, L"Far selection");
		SysFreeString(name);
		if (far_point) IUIAutomationElement_Release(far_point);
	}
	REQUIRE(QueryPerformanceCounter(&end));
	printf("  %d native selection/read pairs over %d points: %.3f ms\n", WARM, LARGE_SERIES,
		1000.0 * (end.QuadPart - start.QuadPart) / frequency.QuadPart);
	check(matches, "Native GetSelection returns the last point of a large series without client enumeration");

	IUIAutomationTogglePattern_Release(toggle);
	IUIAutomationSelectionItemPattern_Release(a);
	IUIAutomationSelectionItemPattern_Release(b);
	IUIAutomationElement_Release(first);
	IUIAutomationElement_Release(second);
	IUIAutomationElement_Release(legend);
	IUIAutomationSelectionPattern_Release(selection);
}

static void transitions_client_run(HWND window, IUIAutomation* ui, IUIAutomationElement* root, int gap)
{
	IUIAutomationSelectionPattern* selection = (IUIAutomationSelectionPattern*)pattern(root, UIA_SelectionPatternId);
	IUIAutomationElement* second = find(ui, root, L"Second point");
	IUIAutomationElement* legend = find(ui, root, L"Original legend");
	IUIAutomationSelectionItemPattern* b = (IUIAutomationSelectionItemPattern*)pattern(second, UIA_SelectionItemPatternId);
	IUIAutomationTogglePattern* toggle = (IUIAutomationTogglePattern*)pattern(legend, UIA_TogglePatternId);
	REQUIRE(SendMessageW(window, SELECTION_STEP, SPARSE_PIE, 0));
	IUIAutomationElement* slice = find(ui, root, L"Last slice");
	IUIAutomationElement* first_slice = find(ui, root, L"First slice");
	IUIAutomationSelectionItemPattern* pie = (IUIAutomationSelectionItemPattern*)pattern(slice, UIA_SelectionItemPatternId);

	listen_selection(ui, root, 1);
	if (gap) {
		HR(IUIAutomationSelectionItemPattern_Select(b));
		expect_selection_events(window, ui, root, 1, SELECTED_POINT, second, "Reentry control: second point is selected");
		REQUIRE(SendMessageW(window, SELECTION_STEP, REENTER_FALLBACK, 0));
		check(selection_is(ui, selection, slice), "Tree callback changes the pending fallback to the last slice");
		expect_selection_events(window, ui, root, 1, SELECTED_POINT, slice,
			"Tree callback should report the final fallback, not the now-hidden first slice");
		goto cleanup;
	}

	HR(IUIAutomationSelectionItemPattern_AddToSelection(b));
	expect_selection_events(window, ui, root, 1, SELECTED_POINT, second, "Listener control: Add reports the selected point");
	HR(IUIAutomationTogglePattern_Toggle(toggle));
	check(selection_is(ui, selection, NULL) &&
		IUIAutomationSelectionItemPattern_Select(b) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE,
		"Hidden selected point is absent and unavailable");
	expect_selection_events(window, ui, root, 1, -1, NULL, "Hide gives one root invalidation, no hidden sender");
	HR(IUIAutomationTogglePattern_Toggle(toggle));
	check(selection_is(ui, selection, NULL), "Showing a point does not reselect it");
	expect_selection_events(window, ui, root, 0, -1, NULL, "Showing without selecting is silent");

	HR(IUIAutomationSelectionItemPattern_AddToSelection(b));
	expect_selection_events(window, ui, root, 1, SELECTED_POINT, second, "Listener control: before batched hide/show");
	REQUIRE(SendMessageW(window, SELECTION_STEP, HIDE_SHOW, 0));
	check(!item_selected(b) && selection_is(ui, selection, NULL), "Hide/show preserves row identity, not selection");
	expect_selection_events(window, ui, root, 1, REMOVED_POINT, second,
		"Batched hide/show reports removal from the same exposed point");

	HR(IUIAutomationSelectionItemPattern_AddToSelection(b));
	expect_selection_events(window, ui, root, 1, SELECTED_POINT, second, "Listener control: before reentrant show");
	REQUIRE(SendMessageW(window, SELECTION_STEP, REENTER_SHOW, 0));
	check(!item_selected(b) && selection_is(ui, selection, NULL), "Tree callback re-exposes a now-unselected point");
	expect_selection_events(window, ui, root, 1, REMOVED_POINT, second,
		"Reentrant show sends one removal from the original point");

	HR(IUIAutomationSelectionItemPattern_AddToSelection(pie));
	expect_selection_events(window, ui, root, 1, SELECTED_POINT, slice, "Listener control: sparse pie");
	HR(IUIAutomationTogglePattern_Toggle(toggle));
	check(item_selected(pie) && selection_is(ui, selection, slice), "A surviving selection can move provider index");
	expect_selection_events(window, ui, root, 0, -1, NULL, "Index movement alone is silent");
	REQUIRE(SendMessageW(window, SELECTION_STEP, ZERO_RESTORE, 0));
	check(!item_selected(pie) && selection_is(ui, selection, NULL), "Positive/zero/positive preserves slice ID, not selection");
	expect_selection_events(window, ui, root, 1, REMOVED_POINT, slice,
		"Batched pie zero/restore reports removal from the same slice at its new index");
	HR(IUIAutomationSelectionItemPattern_AddToSelection(pie));
	expect_selection_events(window, ui, root, 1, SELECTED_POINT, slice, "Listener control: before zeroing selected pie slice");
	REQUIRE(SendMessageW(window, SELECTION_STEP, ZERO_PIE, 0));
	check(selection_is(ui, selection, NULL) &&
		IUIAutomationSelectionItemPattern_Select(pie) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE,
		"Zero-valued slice is absent and unavailable");
	expect_selection_events(window, ui, root, 1, -1, NULL, "Persistent pie zero gives only a root invalidation");
	REQUIRE(SendMessageW(window, SELECTION_STEP, POSITIVE_PIE, 0));
	expect_selection_events(window, ui, root, 0, -1, NULL, "Positive slice returns unselected");

	HR(IUIAutomationSelectionItemPattern_Select(b));
	expect_selection_events(window, ui, root, 1, SELECTED_POINT, second, "Listener control: before focused hide");
	HR(IUIAutomationTogglePattern_Toggle(toggle));
	check(selection_is(ui, selection, first_slice), "Focused hide selects the first available point");
	expect_selection_events(window, ui, root, 1, SELECTED_POINT, first_slice,
		"Focused hide reports only the real fallback item plus root invalidation");
	REQUIRE(SendMessageW(window, SELECTION_STEP, CLEAR_SELECTION_FOCUS, 0));
	HR(IUIAutomationTogglePattern_Toggle(toggle));
	IUIAutomationSelectionItemPattern* first_pie =
		(IUIAutomationSelectionItemPattern*)pattern(first_slice, UIA_SelectionItemPatternId);
	HR(IUIAutomationSelectionItemPattern_RemoveFromSelection(first_pie));
	expect_selection_events(window, ui, root, 1, REMOVED_POINT, first_slice,
		"Removal still works after the surviving point moves to a different index");
	IUIAutomationSelectionItemPattern_Release(first_pie);

	HR(IUIAutomationSelectionItemPattern_AddToSelection(b));
	expect_selection_events(window, ui, root, 1, SELECTED_POINT, second, "Listener control: before tail retirement");
	SAFEARRAY* second_id = NULL;
	HR(IUIAutomationElement_GetRuntimeId(second, &second_id));
	REQUIRE(SendMessageW(window, SELECTION_STEP, RETIRE_REGROW, 0));
	IUIAutomationElement* regrown = find(ui, root, L"Regrown second point");
	check(selection_is(ui, selection, NULL) && !sender_matches(ui, second_id, regrown) &&
		IUIAutomationSelectionItemPattern_Select(b) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE,
		"Tail replacement at the same index cannot inherit an old selection");
	SafeArrayDestroy(second_id);
	expect_selection_events(window, ui, root, 1, -1, NULL, "Retire/regrow does not report removal on the replacement row");
	IUIAutomationSelectionItemPattern* fresh = (IUIAutomationSelectionItemPattern*)pattern(regrown, UIA_SelectionItemPatternId);
	IUIAutomationElement* prefix = find(ui, root, L"Tail prefix");
	IUIAutomationSelectionItemPattern* head = (IUIAutomationSelectionItemPattern*)pattern(prefix, UIA_SelectionItemPatternId);
	REQUIRE(SendMessageW(window, SELECTION_STEP, PRESENTATION, 0));
	HR(IUIAutomationSelectionItemPattern_AddToSelection(head));
	expect_selection_events(window, ui, root, 1, SELECTED_POINT, prefix, "Listener control: select the surviving prefix");
	REQUIRE(SendMessageW(window, SELECTION_STEP, SWITCH_RETIRE, 0));
	check(selection_is(ui, selection, NULL) && !item_selected(head) &&
		IUIAutomationSelectionItemPattern_Select(fresh) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE,
		"The original prefix survives; the transient selection is retired");
	expect_selection_events(window, ui, root, 1, REMOVED_POINT, prefix,
		"A switch then retirement in one batch reports removal from the surviving original selection");
	HR(IUIAutomationSelectionItemPattern_AddToSelection(head));
	expect_selection_events(window, ui, root, 1, SELECTED_POINT, prefix, "Listener control: before full rebuild");
	REQUIRE(SendMessageW(window, REBUILD, 0, 0));
	check(selection_is(ui, selection, NULL) &&
		IUIAutomationSelectionItemPattern_Select(head) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE,
		"Clearing and rebuilding all series retires the selected ID");
	expect_selection_events(window, ui, root, 1, -1, NULL, "Full rebuild gives one root invalidation, no retired sender");
	IUIAutomationSelectionItemPattern_Release(head);
	IUIAutomationElement_Release(prefix);
	IUIAutomationSelectionItemPattern_Release(fresh);
	IUIAutomationElement_Release(regrown);

cleanup:
	listen_selection(ui, root, 0);
	IUIAutomationTogglePattern_Release(toggle);
	IUIAutomationSelectionItemPattern_Release(b);
	IUIAutomationSelectionItemPattern_Release(pie);
	IUIAutomationElement_Release(second);
	IUIAutomationElement_Release(first_slice);
	IUIAutomationElement_Release(slice);
	IUIAutomationElement_Release(legend);
	IUIAutomationSelectionPattern_Release(selection);
}

static int client_run(HWND window, int mode)
{
	IUIAutomation* ui = NULL;
	IUIAutomationElement* host = NULL;
	RECT before, after;
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&ui));
	HR(IUIAutomation_ElementFromHandle(ui, window, &host));
	REQUIRE(host);
	IUIAutomationElement* root = find(ui, host, L"Chart audit root");
	if (mode == MODE_SELECTION) {
		selection_client_run(window, ui, root);
		goto release_client;
	}
	if (mode == MODE_TRANSITIONS || mode == MODE_REENTRY_GAP) {
		transitions_client_run(window, ui, root, mode == MODE_REENTRY_GAP);
		goto release_client;
	}
	if (mode == MODE_TAIL) {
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
	printf("Chart remote UIA %s: %d checks, %d failures\n", mode_names[mode], checks, failures);
	return failures ? 1 : 0;
}

int main(int argc, char** argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	int mode = MODE_IDENTITY;
	for (size_t i = 1; i < COUNT(mode_names); ++i)
		if (!strncmp(argv[argc - 1], "--", 2) && !strcmp(argv[argc - 1] + 2, mode_names[i])) mode = (int)i;
	int extra = mode != MODE_IDENTITY;
	if (argc == 3 + extra && !strcmp(argv[1], "--client"))
		return client_run((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10), mode);
	REQUIRE(argc == 1 + extra);
	char dll[MAX_PATH];
	DWORD length = GetModuleFileNameA(GetModuleHandleW(L"xge.dll"), dll, COUNT(dll));
	REQUIRE(length > 0 && length < COUNT(dll));
	printf("Loaded DLL: %s\n", dll);

	wchar_t desktop_name[64], exe[MAX_PATH], command[MAX_PATH + 100];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	HDESK desktop = NULL;
	if (mode == MODE_IDENTITY || mode == MODE_TAIL) {
		REQUIRE(swprintf(desktop_name, COUNT(desktop_name), L"XUI-ChartIdentity-%lu", GetCurrentProcessId()) > 0);
		desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
		REQUIRE(desktop && SetThreadDesktop(desktop));
	}
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	WNDCLASSW wc = {.lpfnWndProc = provider_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"XUI.ChartIdentity"};
	REQUIRE(RegisterClassW(&wc));
	int x = desktop ? 0 : GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) + 64;
	int y = desktop ? 0 : GetSystemMetrics(SM_YVIRTUALSCREEN);
	HWND window = CreateWindowExW(desktop ? 0 : WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
		wc.lpszClassName, L"Chart remote UIA provider", WS_POPUP, x, y, WIDTH, HEIGHT, NULL, NULL, wc.hInstance, NULL);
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
	if (mode == MODE_TAIL) {
		set_tail_points(4, 0);
		REQUIRE(xuiChartAddSeries(chart, XUI_CHART_SERIES_SCATTER, "Other legend", NULL) == XUI_OK);
		set_other_points(2);
	} else set_points("Original point", 2);
	REQUIRE(xuiLayout(context) == XUI_OK);
	REQUIRE(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, WIDTH, HEIGHT}) == XUI_OK);
	if (desktop) {
		ShowWindow(window, SW_SHOW);
		SetActiveWindow(window);
		SetFocus(window);
	} else {
		RECT rect;
		REQUIRE(SetWindowPos(window, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW));
		REQUIRE(GetWindowRect(window, &rect) && rect.left >= x && GetForegroundWindow() != window);
	}
	frame();
	if (mode == MODE_IDENTITY) {
		old_point = node_id(1);
		old_legend = node_id(3);
	}

	length = GetModuleFileNameW(NULL, exe, COUNT(exe));
	REQUIRE(length > 0 && length < COUNT(exe));
	REQUIRE(swprintf(command, COUNT(command), L"\"%ls\" --client %llu%ls", exe,
		(unsigned long long)(UINT_PTR)window,
		mode_args[mode]) > 0);
	STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop ? desktop_name : NULL};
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
	/* UIA can still own a helper window or desktop association; the process exits here. */
	if (desktop && !SetThreadDesktop(original))
		fprintf(stderr, "Private desktop detach deferred to process exit: %lu\n", GetLastError());
	else if (desktop && !CloseDesktop(desktop))
		fprintf(stderr, "Private desktop handle close deferred to process exit: %lu\n", GetLastError());
	return (int)status;
}
