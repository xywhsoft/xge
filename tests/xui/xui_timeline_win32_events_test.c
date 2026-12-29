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
#include "xui_test_recorder.h"

#define COUNT(a) (sizeof(a) / sizeof(*(a)))
#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "Setup line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define HR(c) do { HRESULT hr_; TRACE("begin", #c, 0); hr_ = (c); TRACE("end", #c, hr_); \
	if (FAILED(hr_)) { fprintf(stderr, "Setup line %d: %s (%08lx)\n", __LINE__, #c, (unsigned long)hr_); ExitProcess(2); } } while (0)
#define OK(c) do { int status_; TRACE("begin", #c, 0); status_ = (c); TRACE("end", #c, status_); \
	REQUIRE(status_ == XUI_OK); } while (0)
#define TRACE(stage, operation, result) trace(stage, operation, __LINE__, (long)(result))

enum { WIDTH = 420, HEIGHT = 180, STEP = WM_APP + 1, FRAMES = 100000003, CAP_FRAMES = 107374182,
	INTERIOR = 50000000 };
enum { ENTER, LEAVE, TAIL, ADD_RANGE, REMOVE_RANGE, REORDER, SHRINK, GROW, REMOVE_TRACK,
	REMOVE_LAST, READD, CAP_TAIL, DEEP_FRAME, HIT, MODEL, FLUSH };
static xui_context context;
static xui_widget timeline, sibling;
static HWND provider;
static DWORD provider_pid;
static IUIAutomation* ui;
static int checks, failures;
static const char* side = "provider";
static int tracing;
static const char* const steps[] = {"ENTER", "LEAVE", "TAIL", "ADD_RANGE", "REMOVE_RANGE", "REORDER",
	"SHRINK", "GROW", "REMOVE_TRACK", "REMOVE_LAST", "READD", "CAP_TAIL", "DEEP_FRAME", "HIT", "MODEL", "FLUSH"};

static void trace(const char* stage, const char* operation, int line, long result)
{
	if (!tracing) return;
	char buffer[512];
	int length = snprintf(buffer, sizeof(buffer), "%llu %s pid=%lu tid=%lu line=%d %s %s [%08lx]\n",
		(unsigned long long)GetTickCount64(), side, GetCurrentProcessId(), GetCurrentThreadId(), line,
		stage, operation, (unsigned long)result);
	DWORD written;
	if (length > 0 && (size_t)length < sizeof(buffer))
		WriteFile(GetStdHandle(STD_ERROR_HANDLE), buffer, (DWORD)length, &written, NULL);
}

static LRESULT CALLBACK provider_proc(HWND window, UINT message, WPARAM action, LPARAM param)
{
	if (message != STEP) return DefWindowProcW(window, message, action, param);
	REQUIRE(action < COUNT(steps));
	TRACE("received", steps[action], 0);
	switch (action) {
	case ENTER: OK(xuiSetFocusWidget(context, timeline)); break;
	case LEAVE: OK(xuiSetFocusWidget(context, sibling)); break;
	case TAIL: OK(xuiTimeLineViewSetCurrentFrame(timeline, FRAMES - 1)); break;
	case ADD_RANGE: OK(xuiTimeLineViewSelectRange(timeline, 1, FRAMES - 3, 1, FRAMES - 1, 1)); break;
	case REMOVE_RANGE: OK(xuiTimeLineViewSelectRange(timeline, 1, FRAMES - 3, 1, FRAMES - 1, 0)); break;
	case REORDER: OK(xuiTimeLineViewMoveLayer(timeline, 1, 0)); break;
	case SHRINK: OK(xuiTimeLineViewSetFrameCount(timeline, 8)); break;
	case GROW: OK(xuiTimeLineViewSetFrameCount(timeline, FRAMES)); break;
	case REMOVE_TRACK: case REMOVE_LAST: OK(xuiTimeLineViewRemoveLayer(timeline, 0)); break;
	case READD: OK(xuiTimeLineViewAddLayer(timeline, "Track B", NULL)); break;
	case CAP_TAIL:
		OK(xuiWidgetSetRect(timeline, (xui_rect_t){20, 40, 204, 108}));
		OK(xuiTimeLineViewSetFrameCount(timeline, CAP_FRAMES));
		OK(xuiTimeLineViewSetOffset(timeline, 0, 0));
		OK(xuiTimeLineViewSetCurrentFrame(timeline, CAP_FRAMES - 1));
		break;
	case DEEP_FRAME:
		OK(xuiTimeLineViewSetOffset(timeline, 0, 0));
		OK(xuiTimeLineViewSetCurrentFrame(timeline, INTERIOR));
		OK(xuiTimeLineViewSelectRange(timeline, 0, INTERIOR - 1, 0, INTERIOR + 1, 1));
		break;
	case HIT: {
		xui_timeline_hit_t hit;
		OK(xuiTimeLineViewHitTest(timeline, (float)LOWORD(param) - 20, (float)HIWORD(param) - 40, &hit));
		return hit.iFrame;
	}
	case MODEL: return MAKELRESULT(xuiTimeLineViewGetSelectionCount(timeline), xuiWidgetGetAccessibleNodeCount(timeline));
	case FLUSH: break;
	default: REQUIRE(0);
	}
	OK(xuiLayout(context));
	OK(xuiUpdate(context, 0));
	TRACE("reply", steps[action], 1);
	return 1;
}

typedef struct { size_t count; LONG data[32]; } runtime_id;
typedef struct { EVENTID kind; runtime_id id; wchar_t name[80]; } event_row;
static SRWLOCK journal_lock = SRWLOCK_INIT;
static event_row journal[64];
static size_t used;

static runtime_id read_id(SAFEARRAY* array)
{
	runtime_id id = {0};
	LONG low, high, *data;
	if (!array || SafeArrayGetDim(array) != 1 || FAILED(SafeArrayGetLBound(array, 1, &low)) ||
		FAILED(SafeArrayGetUBound(array, 1, &high)) || high < low || (LONGLONG)high - low >= (LONGLONG)COUNT(id.data) ||
		FAILED(SafeArrayAccessData(array, (void**)&data))) return id;
	id.count = (size_t)((LONGLONG)high - low + 1);
	memcpy(id.data, data, id.count * sizeof(*data));
	SafeArrayUnaccessData(array);
	return id;
}

static runtime_id identity(IUIAutomationElement* element)
{
	SAFEARRAY* array = NULL;
	HR(IUIAutomationElement_GetRuntimeId(element, &array));
	runtime_id result = read_id(array);
	SafeArrayDestroy(array);
	REQUIRE(result.count);
	return result;
}

static int same(runtime_id a, runtime_id b)
{
	return a.count && a.count == b.count && !memcmp(a.data, b.data, a.count * sizeof(*a.data));
}

static HRESULT record(IUIAutomationElement* sender, EVENTID kind)
{
	int pid = 0;
	if (FAILED(IUIAutomationElement_get_CachedProcessId(sender, &pid)) || (DWORD)pid != provider_pid) return S_OK;
	TRACE("callback begin", "record cached event", kind);
	event_row row = {.kind = kind};
	VARIANT value;
	VariantInit(&value);
	if (SUCCEEDED(IUIAutomationElement_GetCachedPropertyValue(sender, UIA_RuntimeIdPropertyId, &value)) &&
		value.vt == (VT_ARRAY | VT_I4)) row.id = read_id(value.parray);
	VariantClear(&value);
	BSTR name = NULL;
	if (SUCCEEDED(IUIAutomationElement_get_CachedName(sender, &name)) && name)
		wcsncpy(row.name, name, COUNT(row.name) - 1);
	SysFreeString(name);
	AcquireSRWLockExclusive(&journal_lock);
	REQUIRE(used < COUNT(journal));
	journal[used++] = row;
	ReleaseSRWLockExclusive(&journal_lock);
	TRACE("callback end", "record cached event", kind);
	return S_OK;
}

#define SINK(Type, tag) \
	static LONG tag##_refs = 1; \
	static ULONG STDMETHODCALLTYPE tag##_add(Type* self) { (void)self; return InterlockedIncrement(&tag##_refs); } \
	static ULONG STDMETHODCALLTYPE tag##_release(Type* self) { (void)self; return InterlockedDecrement(&tag##_refs); } \
	static HRESULT STDMETHODCALLTYPE tag##_query(Type* self, REFIID iid, void** out) { \
		if (!out) return E_POINTER; \
		*out = NULL; \
		if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_##Type)) return E_NOINTERFACE; \
		*out = self; tag##_add(self); return S_OK; \
	}
SINK(IUIAutomationFocusChangedEventHandler, focus)
SINK(IUIAutomationEventHandler, selection)

static HRESULT STDMETHODCALLTYPE on_focus(IUIAutomationFocusChangedEventHandler* self, IUIAutomationElement* sender)
{
	(void)self;
	return record(sender, UIA_AutomationFocusChangedEventId);
}

static HRESULT STDMETHODCALLTYPE on_selection(IUIAutomationEventHandler* self, IUIAutomationElement* sender, EVENTID kind)
{
	(void)self;
	return record(sender, kind);
}

static IUIAutomationFocusChangedEventHandlerVtbl focus_vtbl = {focus_query, focus_add, focus_release, on_focus};
static IUIAutomationEventHandlerVtbl selection_vtbl = {selection_query, selection_add, selection_release, on_selection};
static IUIAutomationFocusChangedEventHandler focus_sink = {&focus_vtbl};
static IUIAutomationEventHandler selection_sink = {&selection_vtbl};

static void check(int condition, const char* label)
{
	++checks;
	failures += !condition;
	printf("%s: %s\n", condition ? "PASS" : "FAIL", label);
}

static LRESULT send_action(WPARAM action, LPARAM param)
{
	DWORD_PTR result;
	TRACE("send", steps[action], 0);
	SetLastError(0);
	LRESULT sent = SendMessageTimeoutW(provider, STEP, action, param, SMTO_ABORTIFHUNG, 2500, &result);
	DWORD error = GetLastError();
	TRACE("receive", steps[action], sent ? (LRESULT)result : (long)error);
	if (!sent) fprintf(stderr, "Provider step %s failed: Win32 error %lu\n", steps[action], error);
	REQUIRE(sent);
	return (LRESULT)result;
}

static LRESULT send_step(WPARAM action) { return send_action(action, 0); }
static void step(WPARAM action) { REQUIRE(send_step(action) == 1); }

static IUIAutomationElement* find(IUIAutomationElement* scope, const wchar_t* name)
{
	IUIAutomationCondition* condition;
	IUIAutomationElement* element = NULL;
	VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
	REQUIRE(value.bstrVal);
	HR(IUIAutomation_CreatePropertyCondition(ui, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(scope, TreeScope_Descendants, condition, &element));
	IUIAutomationCondition_Release(condition);
	REQUIRE(element);
	return element;
}

static IUnknown* pattern(IUIAutomationElement* element, PATTERNID id)
{
	IUnknown* result = NULL;
	HR(IUIAutomationElement_GetCurrentPattern(element, id, &result));
	return result;
}

static int focused(IUIAutomationElement* element)
{
	BOOL result;
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(element, &result));
	return result != FALSE;
}

static int retired(IUIAutomationElement* element)
{
	BSTR name = NULL;
	TRACE("begin", "get_CurrentName on retired element", 0);
	HRESULT result = IUIAutomationElement_get_CurrentName(element, &name);
	TRACE("end", "get_CurrentName on retired element", result);
	SysFreeString(name);
	return result == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
}

static int retired_reveal(IUIAutomationScrollItemPattern* reveal)
{
	TRACE("begin", "ScrollIntoView on retired element", 0);
	HRESULT result = IUIAutomationScrollItemPattern_ScrollIntoView(reveal);
	TRACE("end", "ScrollIntoView on retired element", result);
	return result == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
}

static int frame_bounds(IUIAutomationElement* frame, int frame_index)
{
	BOOL offscreen;
	RECT bounds;
	HR(IUIAutomationElement_get_CurrentIsOffscreen(frame, &offscreen));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(frame, &bounds));
	printf("  frame %d after reveal: IsOffscreen=%d, size=%ldx%ld\n", frame_index + 1, offscreen,
		bounds.right - bounds.left, bounds.bottom - bounds.top);
	if (offscreen || bounds.right - bounds.left != 10 || bounds.bottom - bounds.top != 20) return 0;
	POINT left = {bounds.left, (bounds.top + bounds.bottom) / 2}, right = {bounds.right - 1, left.y};
	REQUIRE(ScreenToClient(provider, &left) && ScreenToClient(provider, &right));
	return send_action(HIT, MAKELPARAM(left.x, left.y)) == frame_index &&
		send_action(HIT, MAKELPARAM(right.x, right.y)) == frame_index;
}

static int selected(IUIAutomationSelectionPattern* selection_pattern, IUIAutomationElement* expected)
{
	IUIAutomationElementArray* array = NULL;
	IUIAutomationElement* element = NULL;
	int count = -1, result;
	HR(IUIAutomationSelectionPattern_GetCurrentSelection(selection_pattern, &array));
	REQUIRE(array);
	HR(IUIAutomationElementArray_get_Length(array, &count));
	if (count == 1 && expected) HR(IUIAutomationElementArray_GetElement(array, 0, &element));
	result = expected ? element && same(identity(element), identity(expected)) : count == 0;
	if (element) IUIAutomationElement_Release(element);
	IUIAutomationElementArray_Release(array);
	return result;
}

static void events(const char* label, IUIAutomationElement* focused_element, IUIAutomationElement* invalidated,
	IUIAutomationElement* selected_element)
{
	TRACE("expect events", label, 0);
	runtime_id targets[3] = {
		focused_element ? identity(focused_element) : (runtime_id){0},
		invalidated ? identity(invalidated) : (runtime_id){0},
		selected_element ? identity(selected_element) : (runtime_id){0}
	};
	const EVENTID kinds[] = {UIA_AutomationFocusChangedEventId, UIA_Selection_InvalidatedEventId,
		UIA_SelectionItem_ElementSelectedEventId};
	const size_t expected = (focused_element != NULL) + (invalidated != NULL) + (selected_element != NULL);
	ULONGLONG start = GetTickCount64(), quiet = start;
	size_t last = 0;
	for (;;) {
		AcquireSRWLockExclusive(&journal_lock);
		ULONGLONG now = GetTickCount64();
		if (last != used) { last = used; quiet = now; }
		if (now - start >= 1800 || (used >= expected && now - quiet >= 250)) break;
		ReleaseSRWLockExclusive(&journal_lock);
		Sleep(15);
	}
	unsigned matched[3] = {0}, extra = 0;
	for (size_t i = 0; i < used; ++i) {
		const event_row* row = &journal[i];
		printf("  event %d on '%ls'\n", row->kind, row->name);
		size_t j;
		for (j = 0; j < COUNT(kinds); ++j)
			if (row->kind == kinds[j] && same(row->id, targets[j])) { ++matched[j]; break; }
		if (j == COUNT(kinds)) ++extra;
	}
	used = 0;
	ReleaseSRWLockExclusive(&journal_lock);
	TRACE("events drained", label, extra);
	printf("  matched focus=%u invalidated=%u selected=%u unexpected=%u\n",
		matched[0], matched[1], matched[2], extra);
	check(!extra && matched[0] == (unsigned)(focused_element != NULL) &&
		matched[1] == (unsigned)(invalidated != NULL) && matched[2] == (unsigned)(selected_element != NULL), label);
}

static void interior_frame(IUIAutomationElement* track, IUIAutomationSelectionPattern* tracks,
	IUIAutomationElement* cap_tail, IUIAutomationScrollItemPattern* reveal_cap, int subscribed)
{
	step(DEEP_FRAME);
	IUIAutomationElement* deep = find(track, L"Track B, frame 50000001");
	runtime_id deep_id = identity(deep);
	if (subscribed) events("move inside a large domain: only active-frame focus changes", deep, NULL, NULL);
	IUIAutomationScrollItemPattern* reveal_deep = (IUIAutomationScrollItemPattern*)pattern(deep, UIA_ScrollItemPatternId);
	REQUIRE(reveal_deep);
	BOOL offscreen;
	HR(IUIAutomationElement_get_CurrentIsOffscreen(deep, &offscreen));
	check(offscreen && retired(cap_tail) && retired_reveal(reveal_cap), "a distant interior frame starts offscreen and retires the old tail");
	HR(IUIAutomationScrollItemPattern_ScrollIntoView(reveal_deep));
	HR(IUIAutomationScrollItemPattern_ScrollIntoView(reveal_deep));
	step(FLUSH);
	if (subscribed) events("repeated interior reveal is focus- and selection-neutral", NULL, NULL, NULL);
	check(frame_bounds(deep, INTERIOR), "a distant interior frame is fully visible and hittable");
	check(send_step(MODEL) == MAKELRESULT(3, 3) && focused(deep) && selected(tracks, track) && same(deep_id, identity(deep)),
		"revealing the active frame preserves its identity, the frame range, and track selection");
	IUIAutomationScrollItemPattern_Release(reveal_deep);
	IUIAutomationElement_Release(deep);
}

static void geometry_client(IUIAutomationElement* root)
{
	/* Match the one-track, narrow-viewport model of the subscribed probe. */
	step(REMOVE_TRACK);
	step(CAP_TAIL);
	IUIAutomationElement* track = find(root, L"Track B");
	IUIAutomationElement* tail = find(track, L"Track B, frame 107374182");
	IUIAutomationSelectionPattern* tracks = (IUIAutomationSelectionPattern*)pattern(root, UIA_SelectionPatternId);
	IUIAutomationScrollItemPattern* reveal = (IUIAutomationScrollItemPattern*)pattern(tail, UIA_ScrollItemPatternId);
	REQUIRE(tracks && reveal);
	interior_frame(track, tracks, tail, reveal, 0);
	IUIAutomationScrollItemPattern_Release(reveal);
	IUIAutomationSelectionPattern_Release(tracks);
	IUIAutomationElement_Release(tail);
	IUIAutomationElement_Release(track);
}

static void subscribed_client(IUIAutomationElement* host, IUIAutomationElement* root)
{
	IUIAutomationElement* control = find(host, L"Focus control");
	IUIAutomationElement* a = find(root, L"Track A");
	IUIAutomationElement* b = find(root, L"Track B");
	IUIAutomationElement* a_first = find(a, L"Track A, frame 1");
	IUIAutomationSelectionPattern* tracks = (IUIAutomationSelectionPattern*)pattern(root, UIA_SelectionPatternId);
	IUIAutomationSelectionItemPattern* select_b = (IUIAutomationSelectionItemPattern*)pattern(b, UIA_SelectionItemPatternId);
	REQUIRE(tracks && select_b);
	IUIAutomationCacheRequest* cache = NULL;
	HR(IUIAutomation_CreateCacheRequest(ui, &cache));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_ProcessIdPropertyId));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_RuntimeIdPropertyId));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_NamePropertyId));
	HR(IUIAutomation_AddFocusChangedEventHandler(ui, cache, &focus_sink));
	const EVENTID ids[] = {UIA_Selection_InvalidatedEventId, UIA_SelectionItem_ElementSelectedEventId,
		UIA_SelectionItem_ElementAddedToSelectionEventId, UIA_SelectionItem_ElementRemovedFromSelectionEventId};
	for (size_t i = 0; i < COUNT(ids); ++i)
		HR(IUIAutomation_AddAutomationEventHandler(ui, ids[i], host, TreeScope_Subtree, cache, &selection_sink));
	Sleep(300);

	step(LEAVE);
	events("native focus subscription positive control", control, NULL, NULL);
	step(ENTER);
	events("focus enters on A's active frame", a_first, NULL, NULL);
	check(focused(a_first) && !focused(root) && selected(tracks, a), "active frame owns focus, active track owns selection");

	HR(IUIAutomationSelectionItemPattern_Select(select_b));
	step(FLUSH);
	IUIAutomationElement* b_first = find(b, L"Track B, frame 1");
	events("native Select(B): frame focus, track invalidation, and B selected", b_first, root, b);
	check(retired(a_first) && focused(b_first) && selected(tracks, b), "track change retires A's frame");
	HR(IUIAutomationSelectionItemPattern_Select(select_b));
	step(FLUSH);
	events("idempotent native Select(B)", NULL, NULL, NULL);

	step(TAIL);
	IUIAutomationElement* tail = find(b, L"Track B, frame 100000003");
	runtime_id tail_id = identity(tail);
	events("scrub to tail: one frame focus and no track selection", tail, NULL, NULL);
	check(retired(b_first) && focused(tail) && HIWORD(send_step(MODEL)) == 4, "a 100-million-frame domain still projects only four nodes");
	IUIAutomationScrollItemPattern* reveal = (IUIAutomationScrollItemPattern*)pattern(tail, UIA_ScrollItemPatternId);
	REQUIRE(reveal);
	BOOL offscreen;
	HR(IUIAutomationElement_get_CurrentIsOffscreen(tail, &offscreen));
	check(offscreen, "tail is initially offscreen");
	HR(IUIAutomationScrollItemPattern_ScrollIntoView(reveal));
	step(FLUSH);
	events("ScrollIntoView is focus- and selection-neutral", NULL, NULL, NULL);
	check(frame_bounds(tail, FRAMES - 1), "native ScrollIntoView exposes the full legal tail frame and agrees with hit testing");

	IUnknown* cell_range = pattern(tail, UIA_RangeValuePatternId);
	IUnknown* root_range = pattern(root, UIA_RangeValuePatternId);
	IUnknown* cell_selection = pattern(tail, UIA_SelectionItemPatternId);
	printf("  native patterns: timeline RangeValue=%s; frame RangeValue=%s SelectionItem=%s\n",
		root_range ? "yes" : "no", cell_range ? "yes" : "no", cell_selection ? "yes" : "no");
	if (cell_range) IUnknown_Release(cell_range);
	if (root_range) IUnknown_Release(root_range);
	if (cell_selection) IUnknown_Release(cell_selection);
	step(ADD_RANGE);
	events("select three frames including the active tail; no false track/focus notification", NULL, NULL, NULL);
	check(LOWORD(send_step(MODEL)) == 3 && selected(tracks, b) && same(tail_id, identity(tail)),
		"frame-range selection is separate from track selection and does not churn tail identity");
	step(ADD_RANGE);
	events("repeat same frame-range edit", NULL, NULL, NULL);
	step(REMOVE_RANGE);
	events("deselect frame range; no false track/focus notification", NULL, NULL, NULL);
	check(LOWORD(send_step(MODEL)) == 0 && selected(tracks, b), "frame-range removal leaves B selected");
	step(ADD_RANGE);
	step(REORDER);
	events("track reorder preserves active track and frame without false notifications", NULL, NULL, NULL);
	IUIAutomationElement* moved = find(b, L"Track B, frame 100000003");
	check(same(tail_id, identity(moved)) && selected(tracks, b), "reordered tail keeps its RuntimeId");
	step(SHRINK);
	IUIAutomationElement* clamped = find(b, L"Track B, frame 8");
	events("shrink clamps focus to the new tail without invalidating track selection", clamped, NULL, NULL);
	check(retired(tail) && retired_reveal(reveal) &&
		LOWORD(send_step(MODEL)) == 0 && selected(tracks, b), "tail retirement invalidates old actions and drops truncated selection");
	step(GROW);
	events("regrow without moving focus", NULL, NULL, NULL);
	step(TAIL);
	IUIAutomationElement* revisit = find(b, L"Track B, frame 100000003");
	events("revisit tail: new active frame receives focus", revisit, NULL, NULL);
	check(retired(clamped) && retired(tail) && !same(tail_id, identity(revisit)) && !LOWORD(send_step(MODEL)),
		"regrow and revisit cannot resurrect a retained tail element or its selection");
	step(REMOVE_TRACK);
	IUIAutomationElement* fallback = find(a, L"Track A, frame 100000003");
	events("remove active track: fallback frame focus and A selected", fallback, root, a);
	check(retired(b) && retired(revisit) && selected(tracks, a), "removed track and frame are unavailable");
	step(REMOVE_LAST);
	events("remove last track: focus root and invalidate selection once", root, root, NULL);
	check(focused(root) && selected(tracks, NULL) && HIWORD(send_step(MODEL)) == 1, "empty timeline has root focus and no selection");
	step(READD);
	IUIAutomationElement* fresh = find(root, L"Track B");
	IUIAutomationElement* fresh_frame = find(fresh, L"Track B, frame 100000003");
	events("re-add a track: new frame focus and new track selected", fresh_frame, root, fresh);
	check(focused(fresh_frame) && selected(tracks, fresh) && retired(b) && retired(tail), "re-added track cannot revive old providers");
	step(CAP_TAIL);
	IUIAutomationElement* cap_tail = find(fresh, L"Track B, frame 107374182");
	events("move to the layout extent limit: new tail gets focus", cap_tail, NULL, NULL);
	IUIAutomationScrollItemPattern* reveal_cap = (IUIAutomationScrollItemPattern*)pattern(cap_tail, UIA_ScrollItemPatternId);
	REQUIRE(reveal_cap);
	HR(IUIAutomationScrollItemPattern_ScrollIntoView(reveal_cap));
	HR(IUIAutomationScrollItemPattern_ScrollIntoView(reveal_cap));
	step(FLUSH);
	events("repeated reveal at the layout extent limit is focus- and selection-neutral", NULL, NULL, NULL);
	check(frame_bounds(cap_tail, CAP_FRAMES - 1), "tail at the layout extent limit is fully visible and hittable");

	interior_frame(fresh, tracks, cap_tail, reveal_cap, 1);

	HR(IUIAutomation_RemoveAllEventHandlers(ui));
	IUIAutomationScrollItemPattern_Release(reveal_cap);
	IUIAutomationScrollItemPattern_Release(reveal);
	IUIAutomationSelectionItemPattern_Release(select_b);
	IUIAutomationSelectionPattern_Release(tracks);
	IUIAutomationCacheRequest_Release(cache);
	IUIAutomationElement* elements[] = {control, a, b, a_first, b_first, tail, moved, clamped, revisit, fallback, fresh, fresh_frame, cap_tail};
	for (size_t i = 0; i < COUNT(elements); ++i) IUIAutomationElement_Release(elements[i]);
}

static int client(HWND window, int geometry_only)
{
	provider = window;
	REQUIRE(GetWindowThreadProcessId(window, &provider_pid) && provider_pid != GetCurrentProcessId());
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&ui));
	IUIAutomationElement* host = NULL;
	HR(IUIAutomation_ElementFromHandle(ui, window, &host));
	REQUIRE(host);
	IUIAutomationElement* root = find(host, L"Audit Timeline");
	if (geometry_only) geometry_client(root);
	else subscribed_client(host, root);
	IUIAutomationElement_Release(root);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(ui);
	CoUninitialize();
	printf("TimelineView offscreen cross-process UIA%s: %d/%d assertions passed\n",
		geometry_only ? " geometry-only" : "", checks - failures, checks);
	return failures != 0;
}

int main(int argc, char** argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	setvbuf(stderr, NULL, _IONBF, 0);
	tracing = GetEnvironmentVariableW(L"XUI_TIMELINE_EVENT_TRACE", NULL, 0) != 0;
	if (argc >= 3 && !strcmp(argv[1], "--client")) {
		int geometry_only = argc == 4 && !strcmp(argv[3], "--geometry-only");
		REQUIRE(argc == 3 || geometry_only);
		side = "client";
		return client((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10), geometry_only);
	}
	int geometry_only = argc == 2 && !strcmp(argv[1], "--geometry-only");
	REQUIRE(argc == 1 || geometry_only);
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	const WNDCLASSW wc = {.lpfnWndProc = provider_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.Timeline.Events"};
	REQUIRE(RegisterClassW(&wc));
	const int x = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) + 64;
	const int y = GetSystemMetrics(SM_YVIRTUALSCREEN);
	const DWORD ex_style = WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW;
	const DWORD style = WS_OVERLAPPEDWINDOW;
	RECT bounds = {0, 0, WIDTH, HEIGHT};
	REQUIRE(AdjustWindowRectEx(&bounds, style, FALSE, ex_style));
	HWND window = CreateWindowExW(ex_style, wc.lpszClassName, L"TimelineView native event host", style,
		x, y, bounds.right - bounds.left, bounds.bottom - bounds.top, NULL, NULL, wc.hInstance, NULL);
	REQUIRE(window);
	xui_test_recorder_t proxy;
	xuiTestRecorderInit(&proxy);
	const xui_context_desc_t ctx = {.iSize = sizeof(ctx), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_timeline_view_desc_t desc = {.iSize = sizeof(desc), .iFrameCount = FRAMES,
		.fLayerHeaderWidth = 100, .fFrameWidth = 10, .fRowHeight = 20, .fRulerHeight = 24};
	xui_widget root;
	OK(xuiCreateEx(&ctx, &context));
	OK(xuiTestRecord(context, &proxy.hooks));
	OK(xuiSetViewportSize(context, WIDTH, HEIGHT));
	OK(xuiWidgetCreate(context, &root));
	OK(xuiSetRootWidget(context, root));
	OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL));
	OK(xuiWidgetCreate(context, &sibling));
	OK(xuiWidgetSetAccessibleName(sibling, "Focus control"));
	OK(xuiWidgetSetFocusable(sibling, 1));
	OK(xuiWidgetAddChild(root, sibling));
	OK(xuiWidgetSetRect(sibling, (xui_rect_t){16, 8, 90, 24}));
	OK(xuiTimeLineViewCreate(context, &timeline, &desc));
	OK(xuiWidgetAddChild(root, timeline));
	OK(xuiWidgetSetRect(timeline, (xui_rect_t){20, 40, 320, 108}));
	OK(xuiWidgetSetAccessibleName(timeline, "Audit Timeline"));
	OK(xuiTimeLineViewAddLayer(timeline, "Track A", NULL));
	OK(xuiTimeLineViewAddLayer(timeline, "Track B", NULL));
	OK(xuiSetFocusWidget(context, timeline));
	OK(xuiLayout(context));
	OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	REQUIRE(SetWindowPos(window, NULL, x, y, 0, 0, SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOSIZE | SWP_SHOWWINDOW));
	REQUIRE(GetWindowRect(window, &bounds) && bounds.left >= x && GetForegroundWindow() != window);
	OK(xuiUpdate(context, 0));
	wchar_t exe[MAX_PATH], command[MAX_PATH + 80];
	HMODULE module = NULL;
	REQUIRE(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		(LPCWSTR)&xuiTimeLineViewHitTest, &module));
	DWORD length = GetModuleFileNameW(module, exe, COUNT(exe));
	REQUIRE(length && length < COUNT(exe));
	printf("Timeline module: %ls\nfixture: cross-process MTA UIA, offscreen non-activating HWND%s\n", exe,
		geometry_only ? ", geometry-only (no event subscriptions)" : "");
	length = GetModuleFileNameW(NULL, exe, COUNT(exe));
	REQUIRE(length && length < COUNT(exe));
	REQUIRE(swprintf(command, COUNT(command), L"\"%ls\" --client %llu%ls", exe, (unsigned long long)(UINT_PTR)window,
		geometry_only ? L" --geometry-only" : L"") > 0);
	STARTUPINFOW startup = {.cb = sizeof(startup)};
	PROCESS_INFORMATION child;
	REQUIRE(CreateProcessW(exe, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
	TRACE("started", "client process", child.dwProcessId);
	CloseHandle(child.hThread);
	ULONGLONG start = GetTickCount64();
	DWORD status, wait;
	while ((wait = MsgWaitForMultipleObjects(1, &child.hProcess, FALSE, 50, QS_ALLINPUT)) != WAIT_OBJECT_0) {
		REQUIRE(wait == WAIT_TIMEOUT || wait == WAIT_OBJECT_0 + 1);
		if (GetForegroundWindow() == window) {
			TerminateProcess(child.hProcess, 2);
			REQUIRE(0 && "provider unexpectedly activated");
		}
		if (GetTickCount64() - start > 40000) {
			TerminateProcess(child.hProcess, 2);
			REQUIRE(0 && "UIA client timed out");
		}
		MSG message;
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	REQUIRE(GetExitCodeProcess(child.hProcess, &status));
	TRACE("exited", "client process", status);
	CloseHandle(child.hProcess);
	REQUIRE(GetForegroundWindow() != window);
	OK(xuiDestroyChecked(context));
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	return (int)status;
}
