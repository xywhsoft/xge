#define COBJMACROS
#define INITGUID
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "xui_native_accessibility_internal.h"
#include "xui_test_recorder.h"

enum { WIDTH = 420, HEIGHT = 300, TRACKS = 12, FRAMES = 1000000, START = 70 };
enum { FOCUS_ONLY = WM_APP + 1, BLUR, NODE_COUNT, ACTIVE, SCROLL_STATE, MOVE,
	REMOVE, SHRINK, REGROW, CLEAR, CLIP, WARM, VETO, REMOVE_ON_SELECT,
	VIEWPORT_NAME, POINT_BLOCKER, SCROLLBAR_POINT, CLIP_PARENT, POINT_BUDGET, POINT_READS,
	RANGE_FLUSH, RANGE_CALLBACK, RANGE_ROUND_TRIP, RANGE_DISABLED, RANGE_LAYERLESS, RANGE_FRAME, RANGE_FOCUS, RANGE_DPI };
static xui_context context;
static xui_widget timeline, other, blocker, blocker_parent, clip_parent, point_budget;
static int checks, failures, selection_base, frame_base, veto, remove_on_select;
static int frame_callback;
static unsigned point_reads, point_counts;

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "Setup line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define OK(c) REQUIRE((c) == XUI_OK)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr, "Setup line %d: %s (%08lx)\n", \
	__LINE__, #c, (unsigned long)hr_); ExitProcess(2); } } while (0)
#define CHECK(c, name) do { int pass_ = !!(c); ++checks; failures += !pass_; \
	printf("%s: %s\n", pass_ ? "PASS" : "FAIL", name); } while (0)

static void update(void)
{
	OK(xuiLayout(context));
	OK(xuiUpdate(context, 0));
}

static int probe_count(xui_widget widget, void* user)
{
	(void)widget;
	if (!user) return 2;
	++point_counts;
	return 4097;
}

static int probe_node(xui_widget widget, int index, xui_accessible_node_t* node, void* user)
{
	node->iId = (uint64_t)index + 1;
	node->iParentId = index == 0 ? 0 : 1;
	node->iRole = index == 0 ? XUI_ACCESSIBLE_ROLE_GROUP : XUI_ACCESSIBLE_ROLE_TEXT;
	if (user) {
		++point_reads;
		node->sName = "Clipped child";
		node->tBounds = index == 4096 ? (xui_rect_t){120, 40, 210, 74} : (xui_rect_t){1, 1, 1, 1};
	} else {
		node->sName = index == 0 ? "Clipping owner" : "Owner's overflow item";
		node->tBounds = index == 0 ? xuiWidgetGetWorldRect(widget) : (xui_rect_t){165, 175, 20, 20};
	}
	return XUI_OK;
}

static int changing(xui_widget widget, int track, int change, void* user)
{
	(void)user;
	if (change == XUI_TIMELINE_LAYER_CHANGE_SELECT && remove_on_select) {
		remove_on_select = 0;
		OK(xuiTimeLineViewRemoveLayer(widget, track));
	}
	return !veto;
}

static int frame_changing(xui_widget widget, int old_frame, int new_frame, void* user)
{
	(void)old_frame;
	(void)new_frame;
	(void)user;
	if (frame_callback == 1) return 0;
	if (frame_callback == 2) {
		frame_callback = 0;
		OK(xuiTimeLineViewSetCurrentFrame(widget, 1));
	} else if (frame_callback == 3) {
		OK(xuiWidgetSetAccessibilityProvider(widget, NULL, NULL, NULL, NULL));
	}
	return 1;
}

static LRESULT CALLBACK provider_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	switch (message) {
	case FOCUS_ONLY: {
		float x = -1, y = -1;
		OK(xuiTimeLineViewGetOffset(timeline, &x, &y));
		int selections = xuiTimeLineViewGetSelectionChangeCount(timeline) - selection_base;
		int frames = xuiTimeLineViewGetCurrentFrameChangeCount(timeline) - frame_base;
		printf("Native focus: frame=%d, selection=%d, selection delta=%d, playhead delta=%d, offset=(%.0f,%.0f)\n",
			xuiTimeLineViewGetCurrentFrame(timeline), xuiTimeLineViewGetSelectionCount(timeline),
			selections, frames, x, y);
		return xuiGetFocusWidget(context) == timeline && selections == 0 && frames == 0 && x == 0 && y == 0 &&
			xuiTimeLineViewGetSelectionCount(timeline) == 2 && xuiTimeLineViewIsFrameSelected(timeline, 0, 2) &&
			xuiTimeLineViewIsFrameSelected(timeline, 1, 3);
	}
	case BLUR:
		OK(xuiSetFocusWidget(context, other));
		break;
	case NODE_COUNT:
		return xuiWidgetGetAccessibleNodeCount(timeline);
	case RANGE_FRAME:
		return xuiTimeLineViewGetCurrentFrame(timeline);
	case RANGE_FOCUS:
		return xuiGetFocusWidget(context) == other;
	case RANGE_CALLBACK:
		frame_callback = (int)wp;
		break;
	case RANGE_FLUSH:
		break;
	case RANGE_ROUND_TRIP: {
		int frame = xuiTimeLineViewGetCurrentFrame(timeline);
		OK(xuiTimeLineViewSetCurrentFrame(timeline, 10));
		OK(xuiTimeLineViewSetCurrentFrame(timeline, frame));
		break;
	}
	case RANGE_DISABLED:
		OK(xuiWidgetSetEnabled(timeline, !wp));
		break;
	case RANGE_LAYERLESS:
		OK(xuiTimeLineViewClear(timeline));
		break;
	case RANGE_DPI:
		OK(xuiSetVirtualDpi(context, 1.5f));
		break;
	case ACTIVE: {
		xui_timeline_layer_t track;
		return xuiTimeLineViewGetLayer(timeline, (int)wp, &track) == XUI_OK && track.bSelected &&
			xuiTimeLineViewGetCurrentFrame(timeline) == (int)lp &&
			xuiTimeLineViewGetSelectionChangeCount(timeline) == selection_base;
	}
	case SCROLL_STATE: {
		float x = 0, y = 0;
		OK(xuiTimeLineViewGetOffset(timeline, &x, &y));
		printf("Scroll offset=(%.0f,%.0f)\n", x, y);
		return (x > 0 ? 1 : 0) | (y > 0 ? 2 : 0);
	}
	case MOVE:
		OK(xuiTimeLineViewMoveLayer(timeline, TRACKS - 1, 0));
		break;
	case REMOVE:
		OK(xuiTimeLineViewRemoveLayer(timeline, 0));
		break;
	case SHRINK:
		OK(xuiTimeLineViewSetFrameCount(timeline, 9));
		break;
	case REGROW:
		OK(xuiTimeLineViewSetFrameCount(timeline, FRAMES));
		OK(xuiTimeLineViewSetCurrentFrame(timeline, START));
		break;
	case CLEAR:
		OK(xuiTimeLineViewClear(timeline));
		OK(xuiTimeLineViewAddLayer(timeline, "Replacement", NULL));
		break;
	case CLIP:
		OK(xuiWidgetSetRect(timeline, (xui_rect_t){20, HEIGHT - 32, 320, 108}));
		OK(xuiTimeLineViewSetOffset(timeline, 0, 0));
		OK(xuiTimeLineViewSetCurrentFrame(timeline, 0));
		break;
	case CLIP_PARENT:
		OK(xuiWidgetSetRect(clip_parent, (xui_rect_t){0, 0, WIDTH, HEIGHT - 3}));
		break;
	case WARM: {
		update();
		uint32_t before = xuiWidgetGetAccessibilityRevision(timeline);
		for (int i = 0; i < 32; ++i) OK(xuiTimeLineViewSetCurrentFrame(timeline, START));
		update();
		uint32_t delta = xuiWidgetGetAccessibilityRevision(timeline) - before;
		printf("32 identical playhead writes: accessibility revision delta=%lu\n", (unsigned long)delta);
		return delta;
	}
	case VETO:
		veto = (int)wp;
		break;
	case REMOVE_ON_SELECT:
		remove_on_select = 1;
		break;
	case VIEWPORT_NAME:
		OK(xuiWidgetSetAccessibleName(xuiTimeLineViewGetViewportWidget(timeline), wp ? "Named viewport" : NULL));
		break;
	case POINT_BLOCKER:
		if (wp) {
			POINT where = {LOWORD(lp), HIWORD(lp)};
			REQUIRE(ScreenToClient(window, &where));
			OK(xuiWidgetSetRect(blocker, (xui_rect_t){(float)where.x - 5, (float)where.y - 5, 10, 10}));
			OK(xuiWidgetSetLayer(blocker_parent, wp == 3 ? XUI_LAYER_FLOATING : XUI_LAYER_NORMAL, wp == 1 ? 0 : -1));
		}
		OK(xuiWidgetSetVisible(blocker_parent, wp != 0));
		break;
	case SCROLLBAR_POINT: {
		xui_widget bar = xuiScrollFrameGetVScrollBarWidget(xuiTimeLineViewGetFrameWidget(timeline));
		REQUIRE(bar && xuiWidgetGetEffectiveVisible(bar));
		xui_rect_t rect = xuiWidgetGetWorldRect(bar);
		REQUIRE(rect.fW >= 2 && rect.fH >= 2);
		POINT where = {(LONG)(rect.fX + rect.fW / 2), (LONG)(rect.fY + rect.fH / 2)};
		REQUIRE(ClientToScreen(window, &where));
		return MAKELPARAM(where.x, where.y);
	}
	case POINT_BUDGET:
		OK(xuiWidgetSetVisible(point_budget, wp != 0));
		update();
		point_reads = point_counts = 0;
		return 1;
	case POINT_READS:
		printf("Point budget: clipped descendant count calls=%u node reads=%u\n", point_counts, point_reads);
		return point_counts + point_reads;
	default:
		return DefWindowProcW(window, message, wp, lp);
	}
	update();
	return 1;
}

static IUIAutomationElement* find(IUIAutomation* ui, IUIAutomationElement* parent, const wchar_t* name)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* element = NULL;
	VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
	REQUIRE(value.bstrVal);
	HR(IUIAutomation_CreatePropertyCondition(ui, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(parent, TreeScope_Descendants, condition, &element));
	IUIAutomationCondition_Release(condition);
	return element;
}

static IUnknown* pattern(IUIAutomationElement* element, PATTERNID id)
{
	IUnknown* out = NULL;
	HR(IUIAutomationElement_GetCurrentPattern(element, id, &out));
	return out;
}

static int same(IUIAutomation* ui, IUIAutomationElement* a, IUIAutomationElement* b)
{
	BOOL equal = FALSE;
	return a && b && SUCCEEDED(IUIAutomation_CompareElements(ui, a, b, &equal)) && equal;
}

static IUIAutomationElement* element_at(IUIAutomation* ui, POINT point)
{
	IUIAutomationElement* element = NULL;
	HR(IUIAutomation_ElementFromPoint(ui, point, &element));
	return element;
}

static void check_point_name(IUIAutomation* ui, POINT point, const wchar_t* expected, const char* check)
{
	IUIAutomationElement* element = element_at(ui, point);
	BSTR name = NULL;
	if (element) HR(IUIAutomationElement_get_CurrentName(element, &name));
	CHECK(name && !wcscmp(name, expected), check);
	if (name) SysFreeString(name);
	if (element) IUIAutomationElement_Release(element);
}

static int selected(IUIAutomation* ui, IUIAutomationSelectionPattern* selection, IUIAutomationElement* expected)
{
	IUIAutomationElementArray* array = NULL;
	IUIAutomationElement* item = NULL;
	int count = -1;
	HR(IUIAutomationSelectionPattern_GetCurrentSelection(selection, &array));
	REQUIRE(array);
	HR(IUIAutomationElementArray_get_Length(array, &count));
	if (count == 1) HR(IUIAutomationElementArray_GetElement(array, 0, &item));
	int result = same(ui, item, expected);
	if (item) IUIAutomationElement_Release(item);
	IUIAutomationElementArray_Release(array);
	return result;
}

static int focused(IUIAutomationElement* element)
{
	BOOL flag = FALSE;
	return element && SUCCEEDED(IUIAutomationElement_get_CurrentHasKeyboardFocus(element, &flag)) && flag;
}

static int offscreen(IUIAutomationElement* element)
{
	BOOL flag = FALSE;
	HR(IUIAutomationElement_get_CurrentIsOffscreen(element, &flag));
	return flag;
}

static int retired(IUIAutomationElement* element)
{
	BSTR name = NULL;
	HRESULT hr = IUIAutomationElement_get_CurrentName(element, &name);
	SysFreeString(name);
	printf("Retained reference: CurrentName=%08lx\n", (unsigned long)hr);
	return hr == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
}

static volatile LONG property_values, property_maxima, bad_properties;
static volatile LONG expected_value, expected_maximum;

static HRESULT STDMETHODCALLTYPE property_query(IUIAutomationPropertyChangedEventHandler* p,
	REFIID id, void** out)
{
	*out = NULL;
	if (!IsEqualIID(id, &IID_IUnknown) && !IsEqualIID(id, &IID_IUIAutomationPropertyChangedEventHandler))
		return E_NOINTERFACE;
	*out = p;
	return S_OK;
}

static ULONG STDMETHODCALLTYPE property_ref(IUIAutomationPropertyChangedEventHandler* p)
{
	(void)p;
	return 1;
}

static HRESULT STDMETHODCALLTYPE on_range_property(IUIAutomationPropertyChangedEventHandler* p,
	IUIAutomationElement* element, PROPERTYID property, VARIANT next)
{
	(void)p;
	(void)element;
	if (property == UIA_RangeValueValuePropertyId) {
		if (next.vt != VT_R8 || next.dblVal != InterlockedCompareExchange(&expected_value, 0, 0))
			InterlockedIncrement(&bad_properties);
		InterlockedIncrement(&property_values);
	} else if (property == UIA_RangeValueMaximumPropertyId) {
		if (next.vt != VT_R8 || next.dblVal != InterlockedCompareExchange(&expected_maximum, 0, 0))
			InterlockedIncrement(&bad_properties);
		InterlockedIncrement(&property_maxima);
	}
	return S_OK;
}

static IUIAutomationPropertyChangedEventHandlerVtbl range_vtbl = {
	property_query, property_ref, property_ref, on_range_property
};

static void range_events(int values, int maxima, const char* label)
{
	ULONGLONG limit = GetTickCount64() + 1400;
	while ((InterlockedCompareExchange(&property_values, 0, 0) < values ||
		InterlockedCompareExchange(&property_maxima, 0, 0) < maxima) && GetTickCount64() < limit) Sleep(10);
	Sleep(80);
	CHECK(InterlockedCompareExchange(&property_values, 0, 0) == values &&
		InterlockedCompareExchange(&property_maxima, 0, 0) == maxima &&
		!InterlockedCompareExchange(&bad_properties, 0, 0), label);
}

static double range_value(IUIAutomationRangeValuePattern* range)
{
	double value;
	HR(IUIAutomationRangeValuePattern_get_CurrentValue(range, &value));
	return value;
}

static void check_playhead_range(HWND window, IUIAutomation* ui, IUIAutomationElement* root)
{
	IUIAutomationRangeValuePattern* range = (IUIAutomationRangeValuePattern*)pattern(root, UIA_RangeValuePatternId);
	CHECK(range != NULL, "timeline exposes a writable native playhead range");
	if (!range) return;
	IUIAutomation2* automation2 = NULL;
	HR(IUIAutomation_QueryInterface(ui, &IID_IUIAutomation2, (void**)&automation2));
	/* Test the provider's focus behavior without the client's automatic focus. */
	HR(IUIAutomation2_put_AutoSetFocus(automation2, FALSE));
	IUIAutomation2_Release(automation2);
	IUIAutomationSelectionPattern* selection = (IUIAutomationSelectionPattern*)pattern(root, UIA_SelectionPatternId);
	IUIAutomationElement* track = find(ui, root, L"Track 0");
	IUIAutomationElement* original = find(ui, track, L"Track 0, frame 71");
	REQUIRE(track && original && selection);
	double min, max, step;
	BOOL readonly = TRUE;
	HR(IUIAutomationRangeValuePattern_get_CurrentMinimum(range, &min));
	HR(IUIAutomationRangeValuePattern_get_CurrentMaximum(range, &max));
	HR(IUIAutomationRangeValuePattern_get_CurrentSmallChange(range, &step));
	HR(IUIAutomationRangeValuePattern_get_CurrentIsReadOnly(range, &readonly));
	CHECK(min == 1 && max == FRAMES && step == 1 && range_value(range) == START + 1 && !readonly,
		"range follows displayed one-based frame numbers");

	IUIAutomationPropertyChangedEventHandler sink = {.lpVtbl = &range_vtbl};
	PROPERTYID props[] = {UIA_RangeValueValuePropertyId, UIA_RangeValueMaximumPropertyId};
	HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(ui, root, TreeScope_Element, NULL, &sink, props, COUNT(props)));
	REQUIRE(SendMessageW(window, BLUR, 0, 0));
	CHECK(SendMessageW(window, RANGE_FOCUS, 0, 0), "the sibling has focus before native seek");
	InterlockedExchange(&expected_value, FRAMES);
	HR(IUIAutomationRangeValuePattern_SetValue(range, FRAMES));
	REQUIRE(SendMessageW(window, RANGE_FLUSH, 0, 0));
	range_events(1, 0, "seeking reports exactly one playhead value change");
	IUIAutomationElement* tail = find(ui, track, L"Track 0, frame 1000000");
	CHECK(tail && !offscreen(tail) && retired(original), "far seek reveals the new frame and retires the old one");
	CHECK(tail && !focused(tail) && SendMessageW(window, RANGE_FOCUS, 0, 0), "seek leaves input focus on the sibling");
	CHECK(selected(ui, selection, track), "seek preserves the active track");
	CHECK(SendMessageW(window, ACTIVE, 0, FRAMES - 1), "seek preserves frame range selection");
	CHECK(SendMessageW(window, NODE_COUNT, 0, 0) == TRACKS + 2, "seek leaves the node count bounded");
	HR(IUIAutomationRangeValuePattern_SetValue(range, FRAMES));
	const double invalid[] = {0, FRAMES + 1, 71.5, NAN, INFINITY};
	for (size_t i = 0; i < COUNT(invalid); i++)
		CHECK(FAILED(IUIAutomationRangeValuePattern_SetValue(range, invalid[i])), "invalid frame rejected");
	REQUIRE(SendMessageW(window, RANGE_CALLBACK, 1, 0));
	CHECK(FAILED(IUIAutomationRangeValuePattern_SetValue(range, 5)) && range_value(range) == FRAMES,
		"playhead callback can veto a seek");
	REQUIRE(SendMessageW(window, RANGE_CALLBACK, 0, 0) && SendMessageW(window, RANGE_ROUND_TRIP, 0, 0));
	range_events(1, 0, "no notification for rejected, repeated, or net-zero playhead values");

	InterlockedExchange(&expected_value, 9);
	InterlockedExchange(&expected_maximum, 9);
	REQUIRE(SendMessageW(window, SHRINK, 0, 0));
	range_events(2, 1, "shrinking publishes the clamped frame and new maximum once");
	HR(IUIAutomationRangeValuePattern_get_CurrentMaximum(range, &max));
	CHECK(range_value(range) == 9 && max == 9 && selected(ui, selection, track), "bounds change does not change active track");
	HR(IUIAutomation_RemovePropertyChangedEventHandler(ui, root, &sink));
	REQUIRE(SendMessageW(window, RANGE_DPI, 0, 0));
	HR(IUIAutomationRangeValuePattern_SetValue(range, 4));
	IUIAutomationElement* scaled = find(ui, track, L"Track 0, frame 4");
	REQUIRE(scaled);
	RECT bounds;
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(scaled, &bounds));
	IUIAutomationElement* hit = element_at(ui,
		(POINT){bounds.left + (bounds.right - bounds.left) / 2, bounds.top + (bounds.bottom - bounds.top) / 2});
	CHECK(!offscreen(scaled) && same(ui, hit, scaled) && range_value(range) == 4,
		"seek bounds and physical point agree at 150 percent virtual DPI");
	if (hit) IUIAutomationElement_Release(hit);
	IUIAutomationElement_Release(scaled);
	REQUIRE(SendMessageW(window, RANGE_DISABLED, 1, 0));
	HR(IUIAutomationRangeValuePattern_get_CurrentIsReadOnly(range, &readonly));
	CHECK(readonly && FAILED(IUIAutomationRangeValuePattern_SetValue(range, 4)), "disabled timeline rejects native seek");
	REQUIRE(SendMessageW(window, RANGE_DISABLED, 0, 0) && SendMessageW(window, RANGE_CALLBACK, 2, 0));
	CHECK(FAILED(IUIAutomationRangeValuePattern_SetValue(range, 3)) && range_value(range) == 2,
		"a reentrant model seek supersedes the native request");
	REQUIRE(SendMessageW(window, RANGE_LAYERLESS, 0, 0));
	HR(IUIAutomationRangeValuePattern_SetValue(range, 5));
	CHECK(range_value(range) == 5 && SendMessageW(window, NODE_COUNT, 0, 0) == 1,
		"the ruler can seek even with no tracks");
	REQUIRE(SendMessageW(window, RANGE_CALLBACK, 3, 0));
	CHECK(FAILED(IUIAutomationRangeValuePattern_SetValue(range, 6)) && SendMessageW(window, RANGE_FRAME, 0, 0) == 4,
		"replacing the provider in the callback cancels the stale seek");

	if (tail) IUIAutomationElement_Release(tail);
	IUIAutomationElement_Release(original);
	IUIAutomationElement_Release(track);
	IUIAutomationSelectionPattern_Release(selection);
	IUIAutomationRangeValuePattern_Release(range);
}

static int client(HWND window, int range_only)
{
	IUIAutomation* ui = NULL;
	IUIAutomationElement *host = NULL, *root, *first = NULL, *last = NULL, *frame = NULL, *next, *moved, *vetoed;
	IUIAutomationSelectionPattern* selection = NULL;
	IUIAutomationSelectionItemPattern *select_last, *select_vetoed;
	IUIAutomationScrollItemPattern *reveal, *reveal_track;
	RECT bounds;
	POINT origin = {0};
	BOOL multi = TRUE;
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(range_only ? &CLSID_CUIAutomation8 : &CLSID_CUIAutomation,
		NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&ui));
	HR(IUIAutomation_ElementFromHandle(ui, window, &host));
	REQUIRE(host && (root = find(ui, host, L"Audit Timeline")));
	if (range_only) {
		check_playhead_range(window, ui, root);
		goto done;
	}
	HRESULT root_focus = IUIAutomationElement_SetFocus(root);
	CHECK(SUCCEEDED(root_focus) && SendMessageW(window, FOCUS_ONLY, 0, 0), "Win32 UIA root SetFocus is focus-only");
	LRESULT nodes = SendMessageW(window, NODE_COUNT, 0, 0);
	printf("Timeline semantic nodes=%lld, tracks=%d, frame domain=%d\n", (long long)nodes, TRACKS, FRAMES);
	CHECK(nodes == TRACKS + 2, "bounded projection: root + tracks + one frame");
	selection = (IUIAutomationSelectionPattern*)pattern(root, UIA_SelectionPatternId);
	first = find(ui, root, L"Track 0");
	last = find(ui, root, L"Track 11");
	frame = find(ui, root, L"Track 0, frame 71");
	CHECK(selection && first && last, "UIA discovers the track selection model");
	CHECK(frame && focused(frame) && !focused(root) && offscreen(frame), "focus is the offscreen active frame");
	if (!selection || !first || !last || !frame) goto done;

	REQUIRE(SendMessageW(window, BLUR, 0, 0) && !focused(frame));
	HR(IUIAutomationElement_SetFocus(frame));
	CHECK(focused(frame) && SendMessageW(window, FOCUS_ONLY, 0, 0), "frame SetFocus also leaves the model and scroll alone");
	HR(IUIAutomationSelectionPattern_get_CurrentCanSelectMultiple(selection, &multi));
	CHECK(!multi && selected(ui, selection, first), "GetSelection returns only the active track");
	reveal_track = (IUIAutomationScrollItemPattern*)pattern(last, UIA_ScrollItemPatternId);
	REQUIRE(reveal_track);
	int track_before = offscreen(last);
	HRESULT track_reveal = IUIAutomationScrollItemPattern_ScrollIntoView(reveal_track);
	int track_after = offscreen(last);
	LRESULT track_scroll = SendMessageW(window, SCROLL_STATE, 0, 0);
	printf("Track reveal: offscreen %d -> %d, HRESULT=%08lx\n", track_before, track_after, (unsigned long)track_reveal);
	CHECK(track_before && SUCCEEDED(track_reveal) &&
		!track_after && track_scroll == 2 &&
		SendMessageW(window, ACTIVE, 0, START), "track reveal scrolls vertically without changing playhead or selection");
	IUIAutomationScrollItemPattern_Release(reveal_track);
	select_last = (IUIAutomationSelectionItemPattern*)pattern(last, UIA_SelectionItemPatternId);
	REQUIRE(select_last);
	HR(IUIAutomationSelectionItemPattern_Select(select_last));
	CHECK(selected(ui, selection, last) && SendMessageW(window, ACTIVE, TRACKS - 1, START),
		"Select changes only the active track, not the frame range or playhead");
	IUIAutomationElement* container = NULL;
	HR(IUIAutomationSelectionItemPattern_get_CurrentSelectionContainer(select_last, &container));
	CHECK(same(ui, container, root), "the selected track reports TimelineView as its selection container");
	if (container) IUIAutomationElement_Release(container);
	CHECK(retired(frame), "changing active track retires the prior active cell");
	IUIAutomationElement_Release(frame);
	frame = find(ui, last, L"Track 11, frame 71");
	REQUIRE(frame);
	reveal = (IUIAutomationScrollItemPattern*)pattern(frame, UIA_ScrollItemPatternId);
	REQUIRE(reveal);
	int frame_before = offscreen(frame);
	HRESULT frame_reveal = IUIAutomationScrollItemPattern_ScrollIntoView(reveal);
	int frame_after = offscreen(frame);
	LRESULT frame_scroll = SendMessageW(window, SCROLL_STATE, 0, 0);
	printf("Frame reveal: offscreen %d -> %d, HRESULT=%08lx\n", frame_before, frame_after, (unsigned long)frame_reveal);
	CHECK(focused(frame) && frame_before && SUCCEEDED(frame_reveal) && !frame_after && frame_scroll == 3,
		"active frame follows track selection and can reveal on both axes");
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(frame, &bounds));
	CHECK(bounds.right - bounds.left == 10 && bounds.bottom - bounds.top == 20, "revealed frame has exact cell size");
	POINT center = {(bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2};
	IUIAutomationElement* point_element = element_at(ui, center);
	if (point_element) {
		BSTR point_name = NULL;
		CONTROLTYPEID type = 0;
		HR(IUIAutomationElement_get_CurrentName(point_element, &point_name));
		HR(IUIAutomationElement_get_CurrentControlType(point_element, &type));
		printf("Active frame screen point (%ld,%ld): role=%d name='%ls'\n", center.x, center.y,
			(int)type, point_name ? point_name : L"");
		if (point_name) SysFreeString(point_name);
	}
	CHECK(same(ui, frame, point_element), "screen point resolves active frame instead of unnamed viewport");
	if (point_element) IUIAutomationElement_Release(point_element);
	REQUIRE(SendMessageW(window, VIEWPORT_NAME, 1, 0));
	check_point_name(ui, center, L"Named viewport", "an explicitly named implementation child remains discoverable");
	REQUIRE(SendMessageW(window, VIEWPORT_NAME, 0, 0));
	REQUIRE(SendMessageW(window, POINT_BLOCKER, 1, MAKELPARAM(center.x, center.y)));
	check_point_name(ui, center, L"Point blocker", "a later physical branch wins at equal layer and z-index");
	REQUIRE(SendMessageW(window, POINT_BLOCKER, 2, MAKELPARAM(center.x, center.y)));
	point_element = element_at(ui, center);
	CHECK(same(ui, frame, point_element), "a later branch with lower z-index cannot cover the active frame");
	if (point_element) IUIAutomationElement_Release(point_element);
	REQUIRE(SendMessageW(window, POINT_BLOCKER, 3, MAKELPARAM(center.x, center.y)));
	check_point_name(ui, center, L"Point blocker", "a higher layer overrides a lower z-index in that branch");
	REQUIRE(SendMessageW(window, POINT_BLOCKER, 0, 0));
	LRESULT bar_pos = SendMessageW(window, SCROLLBAR_POINT, 0, 0);
	point_element = element_at(ui, (POINT){LOWORD(bar_pos), HIWORD(bar_pos)});
	CONTROLTYPEID bar_type = 0;
	if (point_element) HR(IUIAutomationElement_get_CurrentControlType(point_element, &bar_type));
	CHECK(bar_type == UIA_ScrollBarControlTypeId, "scrollbar remains the target over its painted hit area");
	if (point_element) IUIAutomationElement_Release(point_element);
	REQUIRE(SendMessageW(window, POINT_BUDGET, 1, 0));
	point_element = element_at(ui, center);
	CHECK(same(ui, frame, point_element), "an unrelated clipped provider cannot win the active-frame point");
	if (point_element) IUIAutomationElement_Release(point_element);
	CHECK(SendMessageW(window, POINT_READS, 0, 0) == 0, "fully clipped subtree makes no provider count or node calls");
	POINT owner_point = {175, 185};
	REQUIRE(ClientToScreen(window, &owner_point));
	check_point_name(ui, owner_point, L"Owner's overflow item", "the clip owner's own virtual overflow item can still be hit");
	POINT child_point = {1, 1};
	REQUIRE(ClientToScreen(window, &child_point));
	check_point_name(ui, child_point, L"Clipped child", "a point inside the clip still hits a descendant virtual node");
	REQUIRE(SendMessageW(window, POINT_BUDGET, 0, 0));
	CHECK(SendMessageW(window, WARM, 0, 0) == 0, "32 idempotent playhead writes publish zero revisions");
	REQUIRE(SendMessageW(window, MOVE, 0, 0));
	moved = find(ui, root, L"Track 11");
	next = find(ui, last, L"Track 11, frame 71");
	CHECK(same(ui, last, moved) && same(ui, frame, next) && selected(ui, selection, last),
		"track reorder preserves both retained RuntimeIds and active track");
	if (next) IUIAutomationElement_Release(next);
	if (moved) IUIAutomationElement_Release(moved);

	REQUIRE(SendMessageW(window, SHRINK, 0, 0) && SendMessageW(window, REGROW, 0, 0));
	next = find(ui, last, L"Track 11, frame 71");
	CHECK(retired(frame) && next && !same(ui, frame, next) &&
		IUIAutomationScrollItemPattern_ScrollIntoView(reveal) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE,
		"shrink/regrow never revives the old frame or its action");
	if (next) IUIAutomationElement_Release(next);
	IUIAutomationScrollItemPattern_Release(reveal);
	REQUIRE(SendMessageW(window, CLIP, 0, 0) && ClientToScreen(window, &origin));
	next = find(ui, last, L"Track 11, frame 1");
	REQUIRE(next);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(next, &bounds));
	printf("Clipped active cell relative to client=(%ld,%ld)-(%ld,%ld)\n",
		bounds.left - origin.x, bounds.top - origin.y, bounds.right - origin.x, bounds.bottom - origin.y);
	CHECK(!offscreen(next) && bounds.left == origin.x + 120 && bounds.top == origin.y + HEIGHT - 8 &&
		bounds.right == origin.x + 130 && bounds.bottom == origin.y + HEIGHT, "active cell is clipped by the host viewport");
	REQUIRE(SendMessageW(window, CLIP_PARENT, 0, 0));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(next, &bounds));
	CHECK(bounds.bottom == origin.y + HEIGHT - 3, "added ancestor clip shortens the active frame's accessible bounds");
	POINT clip_point = {(bounds.left + bounds.right) / 2, bounds.bottom - 1};
	point_element = element_at(ui, clip_point);
	CHECK(same(ui, next, point_element), "last visible pixel still hits the clipped frame");
	if (point_element) IUIAutomationElement_Release(point_element);
	clip_point.y++;
	point_element = element_at(ui, clip_point);
	CHECK(!same(ui, next, point_element), "first pixel outside the ancestor clip cannot hit the frame");
	if (point_element) IUIAutomationElement_Release(point_element);
	REQUIRE(SendMessageW(window, REMOVE, 0, 0));
	CHECK(retired(last) && retired(next) &&
		IUIAutomationSelectionItemPattern_Select(select_last) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE,
		"removed track and cell reject retained queries and Select");
	IUIAutomationElement_Release(next);
	IUIAutomationSelectionItemPattern_Release(select_last);
	vetoed = find(ui, root, L"Track 1");
	REQUIRE(vetoed);
	select_vetoed = (IUIAutomationSelectionItemPattern*)pattern(vetoed, UIA_SelectionItemPatternId);
	REQUIRE(select_vetoed && SendMessageW(window, VETO, 1, 0));
	HRESULT refused = IUIAutomationSelectionItemPattern_Select(select_vetoed);
	CHECK(FAILED(refused) && selected(ui, selection, first), "Select honors the pre-change veto");
	REQUIRE(SendMessageW(window, VETO, 0, 0) && SendMessageW(window, REMOVE_ON_SELECT, 0, 0));
	HRESULT removed = IUIAutomationSelectionItemPattern_Select(select_vetoed);
	CHECK(removed == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE && selected(ui, selection, first),
		"Select re-resolves identity after its callback removes the target");
	IUIAutomationSelectionItemPattern_Release(select_vetoed);
	IUIAutomationElement_Release(vetoed);
	REQUIRE(SendMessageW(window, CLEAR, 0, 0));
	next = find(ui, root, L"Replacement");
	CHECK(retired(first) && next && selected(ui, selection, next) && !same(ui, first, next),
		"clear/re-add retires the original track even when the public layer ID is reused");
	if (next) IUIAutomationElement_Release(next);

done:
	if (frame) IUIAutomationElement_Release(frame);
	if (last) IUIAutomationElement_Release(last);
	if (first) IUIAutomationElement_Release(first);
	if (selection) IUIAutomationSelectionPattern_Release(selection);
	IUIAutomationElement_Release(root);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(ui);
	CoUninitialize();
	printf("TimelineView native UIA: %d/%d assertions passed\n", checks - failures, checks);
	return failures != 0;
}

typedef struct timeline_host_t {
	HDESK desktop;
	wchar_t name[64];
	int range_only;
} timeline_host_t;

static DWORD WINAPI run_host(void* user)
{
	timeline_host_t* host = user;
	wchar_t exe[MAX_PATH], command[MAX_PATH + 80];
	REQUIRE(SetThreadDesktop(host->desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	WNDCLASSW wc = {.lpfnWndProc = provider_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"XUI.TimelineUIA"};
	REQUIRE(RegisterClassW(&wc));
	HWND window = CreateWindowW(wc.lpszClassName, L"TimelineView native UIA probe", WS_POPUP,
		42, 37, WIDTH, HEIGHT, NULL, NULL, wc.hInstance, NULL);
	REQUIRE(window);
	xui_widget root;
	xui_test_recorder_t proxy;
	const xui_context_desc_t ctx = {.iSize = sizeof(ctx), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_timeline_view_desc_t desc = {.iSize = sizeof(desc), .iFrameCount = FRAMES,
		.fLayerHeaderWidth = 100, .fFrameWidth = 10, .fRowHeight = 20, .fRulerHeight = 24};
	xuiTestRecorderInit(&proxy);
	OK(xuiCreateEx(&ctx, &context));
	OK(xuiTestRecord(context, &proxy.hooks));
	OK(xuiSetViewportSize(context, WIDTH, HEIGHT));
	OK(xuiWidgetCreate(context, &root));
	OK(xuiSetRootWidget(context, root));
	OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL));
	OK(xuiWidgetCreate(context, &other));
	OK(xuiWidgetAddChild(root, other));
	OK(xuiWidgetSetFocusable(other, 1));
	OK(xuiWidgetSetRect(other, (xui_rect_t){360, 20, 40, 30}));
	OK(xuiWidgetCreate(context, &clip_parent));
	OK(xuiWidgetAddChild(root, clip_parent));
	OK(xuiWidgetSetLayoutType(clip_parent, XUI_LAYOUT_MANUAL));
	OK(xuiWidgetSetOverflow(clip_parent, XUI_OVERFLOW_HIDDEN));
	OK(xuiWidgetSetRect(clip_parent, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	OK(xuiTimeLineViewCreate(context, &timeline, &desc));
	OK(xuiWidgetAddChild(clip_parent, timeline));
	OK(xuiWidgetSetRect(timeline, (xui_rect_t){20, 20, 320, 108}));
	OK(xuiWidgetSetAccessibleName(timeline, "Audit Timeline"));
	OK(xuiWidgetCreate(context, &blocker_parent));
	OK(xuiWidgetAddChild(root, blocker_parent));
	OK(xuiWidgetSetLayoutType(blocker_parent, XUI_LAYOUT_MANUAL));
	OK(xuiWidgetSetRect(blocker_parent, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	OK(xuiWidgetCreate(context, &blocker));
	OK(xuiWidgetAddChild(blocker_parent, blocker));
	OK(xuiWidgetSetLayer(blocker, XUI_LAYER_NORMAL, 100));
	OK(xuiWidgetSetAccessibleName(blocker, "Point blocker"));
	OK(xuiWidgetSetVisible(blocker_parent, 0));
	xui_widget clipped_child;
	OK(xuiWidgetCreate(context, &point_budget));
	OK(xuiWidgetAddChild(root, point_budget));
	OK(xuiWidgetSetLayoutType(point_budget, XUI_LAYOUT_MANUAL));
	OK(xuiWidgetSetRect(point_budget, (xui_rect_t){0, 0, 25, 25}));
	OK(xuiWidgetSetOverflow(point_budget, XUI_OVERFLOW_HIDDEN));
	OK(xuiWidgetSetAccessibilityProvider(point_budget, probe_count, probe_node, NULL, NULL));
	OK(xuiWidgetCreate(context, &clipped_child));
	OK(xuiWidgetAddChild(point_budget, clipped_child));
	OK(xuiWidgetSetRect(clipped_child, (xui_rect_t){0, 0, 100, 100}));
	OK(xuiWidgetSetAccessibilityProvider(clipped_child, probe_count, probe_node, NULL, &point_reads));
	OK(xuiWidgetSetVisible(point_budget, 0));
	for (int i = 0; i < TRACKS; ++i) {
		char name[32];
		snprintf(name, sizeof(name), "Track %d", i);
		OK(xuiTimeLineViewAddLayer(timeline, name, NULL));
	}
	OK(xuiTimeLineViewSetLayerCallbacks(timeline, changing, NULL, NULL));
	OK(xuiTimeLineViewSetCurrentFrameCallbacks(timeline, frame_changing, NULL, NULL));
	OK(xuiTimeLineViewSelectFrame(timeline, 0, 2, 1));
	OK(xuiTimeLineViewSelectFrame(timeline, 1, 3, 1));
	OK(xuiTimeLineViewSetCurrentFrame(timeline, START));
	OK(xuiSetFocusWidget(context, other));
	selection_base = xuiTimeLineViewGetSelectionChangeCount(timeline);
	frame_base = xuiTimeLineViewGetCurrentFrameChangeCount(timeline);
	OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	ShowWindow(window, SW_SHOW);
	SetActiveWindow(window);
	SetFocus(window);
	update();
	DWORD length = GetModuleFileNameW(NULL, exe, COUNT(exe));
	REQUIRE(length > 0 && length < COUNT(exe));
	REQUIRE(swprintf(command, COUNT(command), L"\"%ls\" --client %llu%ls", exe,
		(unsigned long long)(UINT_PTR)window, host->range_only ? L" --range-value" : L"") > 0);
	STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = host->name};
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
	OK(xuiDestroyChecked(context));
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	return status;
}

int main(int argc, char** argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	if ((argc == 3 || argc == 4) && !strcmp(argv[1], "--client")) {
		REQUIRE(argc == 3 || !strcmp(argv[3], "--range-value"));
		return client((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10), argc == 4);
	}
	timeline_host_t host = {.range_only = argc == 2 && !strcmp(argv[1], "--range-value")};
	REQUIRE(argc == 1 || host.range_only);
	REQUIRE(swprintf(host.name, COUNT(host.name), L"XUI-TimelineUIA-%lu", GetCurrentProcessId()) > 0);
	host.desktop = CreateDesktopW(host.name, NULL, NULL, 0, GENERIC_ALL, NULL);
	REQUIRE(host.desktop);
	HANDLE thread = CreateThread(NULL, 0, run_host, &host, 0, NULL);
	REQUIRE(thread && WaitForSingleObject(thread, INFINITE) == WAIT_OBJECT_0);
	DWORD status;
	REQUIRE(GetExitCodeThread(thread, &status));
	CloseHandle(thread);
	REQUIRE(CloseDesktop(host.desktop));
	return (int)status;
}
