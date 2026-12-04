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

#define COUNT(a) (sizeof(a) / sizeof(*(a)))
#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "Setup line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr, "Setup line %d: %s (%08lx)\n", \
	__LINE__, #c, (unsigned long)hr_); ExitProcess(2); } } while (0)
#define OK(c) REQUIRE((c) == XUI_OK)

enum { STEP = WM_APP + 1, WIDTH = 480, HEIGHT = 320 };
enum { FOCUS_SIBLING, FOCUS_GRAPH, PICK_B, REPLACE_B_WITH_C, REPLACE_OTHER, REPEAT, REMOVE_C, RECREATE_A, REMOVE_A,
	REBIND_SELECTED, REBIND_SAME_KEYS, REBIND_EMPTY, REBIND_EMPTY_AGAIN, REMOVE_UNDO_A, REDO_A, UNDO_A,
	KEY_DELETE, KEY_UNDO, KEY_REDO, PICK_B_THEN_A, FLUSH, READ_COUNTS, READ_TREE_COUNT, REBIND_FROM_TREE,
	QUOTA_PREPARE, QUOTA_DELETE, QUOTA_REJECT, READ_QUOTA_STATE, READ_CANVAS_COUNT };
typedef enum { MODE_FULL, MODE_HISTORY, MODE_PUBLISH, MODE_QUOTA } test_mode;
static xui_context context;
static xui_widget workflow, canvas, sibling;
static xui_workflow models[5];
static xui_flow_graph graph;
static unsigned queued_focus, queued_selection, queued_tree, queued_canvas;
static BOOL rebind_on_tree, quota_state_unchanged;
static char quota_edge[4096];

static void add_node(xui_flow_graph model, const char* id, const char* name, float x)
{
	const xui_flow_node_desc_t node = {.iSize = sizeof(node), .sId = id, .sTitle = name,
		.sType = "task", .fX = x, .fY = 32, .fW = 80, .fH = 40};
	OK(xuiFlowGraphAddNode(model, &node, NULL));
}

static void observe(xui_context ctx, xui_widget widget, const xui_accessibility_event_t* event, void* data)
{
	(void)ctx;
	(void)data;
	if (widget == canvas) ++queued_canvas;
	if (widget == canvas && event->iType == XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED) ++queued_focus;
	if (widget == canvas && event->iType == XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED) ++queued_selection;
	if (widget == canvas && event->iType == XUI_ACCESSIBLE_EVENT_TREE_CHANGED) {
		++queued_tree;
		if (rebind_on_tree) {
			rebind_on_tree = FALSE;
			OK(xuiWorkflowWidgetSetWorkflow(workflow, models[1], 0));
			graph = xuiFlowGraphWidgetGetGraph(canvas);
			REQUIRE(graph == xuiWorkflowGetGraph(models[1]));
		}
	}
}

static void prepare_quota_undo(void)
{
	xui_flow_port_desc_t port = {.iSize = sizeof(port), .sId = "out", .iDirection = XUI_FLOW_PORT_OUTPUT,
		.iKind = XUI_FLOW_PORT_CONTROL};
	OK(xuiFlowGraphAddPort(graph, xuiFlowGraphFindNode(graph, "a"), &port, NULL));
	port.sId = "in";
	port.iDirection = XUI_FLOW_PORT_INPUT;
	OK(xuiFlowGraphAddPort(graph, xuiFlowGraphFindNode(graph, "b"), &port, NULL));
	memset(quota_edge, 'e', sizeof(quota_edge) - 1);
	const xui_flow_edge_desc_t edge = {.iSize = sizeof(edge), .sId = quota_edge, .iKind = XUI_FLOW_PORT_CONTROL,
		.sFromNode = "a", .sFromPort = "out", .sToNode = "b", .sToPort = "in"};
	OK(xuiFlowGraphAddEdge(graph, &edge, NULL));
	OK(xuiFlowGraphClearSelection(graph));
	OK(xuiFlowGraphSelectEdge(graph, quota_edge, 1));
}

static void reject_quota_undo(void)
{
	xallocationbudget* budget = NULL;
	xallocationscope scope = {0};
	xallocationbudgetinfo info = {.Size = sizeof(info)};
	const uint32_t revision = xuiFlowGraphGetRevision(graph);
	/* Fit the restored edge ID and index key, but not its selection ID. Keep
	 * the update and the native bridge outside the fault scope. */
	REQUIRE(xrtAllocationBudgetCreate(14500, &budget) && xrtAllocationBudgetEnter(budget, &scope));
	const int status = xuiFlowGraphUndo(graph);
	REQUIRE(xrtAllocationBudgetLeave(&scope));
	xrtClearError();
	REQUIRE(xrtAllocationBudgetInfo(budget, &info));
	xrtAllocationBudgetFree(budget);
	printf("Undo quota: status=%d, peak=%zu of %zu bytes, rejections=%u\n", status, info.PeakBytes, info.Limit,
		(unsigned)info.Rejections);
	REQUIRE(status == XUI_ERROR_OUT_OF_MEMORY && info.Rejections == 1 && info.PeakBytes >= 2 * sizeof(quota_edge));
	quota_state_unchanged = xuiFlowGraphGetRevision(graph) == revision && !xuiFlowGraphIsDirty(graph) &&
		xuiFlowGraphCanUndo(graph) && !xuiFlowGraphCanRedo(graph) && xuiFlowGraphGetEdgeCount(graph) == 0 &&
		xuiFlowGraphGetSelectedEdgeCount(graph) == 0 && xuiFlowGraphGetSelectedNodeCount(graph) == 1 &&
		xuiFlowGraphIsNodeSelected(graph, "b") && xuiGetFocusWidget(context) == canvas;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	if (message != STEP) return DefWindowProcW(window, message, wp, lp);
	switch (wp) {
	case FOCUS_SIBLING: OK(xuiSetFocusWidget(context, sibling)); break;
	case FOCUS_GRAPH: OK(xuiSetFocusWidget(context, canvas)); break;
	case PICK_B: OK(xuiFlowGraphSelectNode(graph, "b", 1)); break;
	case REPLACE_B_WITH_C:
		OK(xuiFlowGraphSelectNode(graph, "b", 0));
		OK(xuiFlowGraphSelectNode(graph, "c", 1));
		break;
	case REPLACE_OTHER:
		OK(xuiFlowGraphSelectNode(graph, "a", 0));
		OK(xuiFlowGraphSelectNode(graph, "b", 1));
		break;
	case REPEAT:
		OK(xuiFlowGraphClearSelection(graph));
		OK(xuiFlowGraphSelectNode(graph, "c", 1));
		OK(xuiFlowGraphSelectNode(graph, "b", 1));
		OK(xuiFlowGraphSelectNode(graph, "b", 1));
		break;
	case REMOVE_C: OK(xuiFlowGraphRemoveNode(graph, "c")); break;
	case RECREATE_A:
		OK(xuiFlowGraphRemoveNode(graph, "a"));
		add_node(graph, "a", "Node A", 20);
		OK(xuiFlowGraphSelectNode(graph, "a", 1));
		break;
	case REMOVE_A: OK(xuiFlowGraphRemoveNode(graph, "a")); break;
	case REBIND_SELECTED: case REBIND_SAME_KEYS: case REBIND_EMPTY: case REBIND_EMPTY_AGAIN:
		OK(xuiWorkflowWidgetSetWorkflow(workflow, models[1 + wp - REBIND_SELECTED], 0));
		graph = xuiFlowGraphWidgetGetGraph(canvas);
		break;
	case REMOVE_UNDO_A:
		OK(xuiFlowGraphCommandRemoveNode(graph, "a"));
		OK(xuiFlowGraphUndo(graph));
		break;
	case REDO_A: OK(xuiFlowGraphRedo(graph)); break;
	case UNDO_A: OK(xuiFlowGraphUndo(graph)); break;
	case KEY_DELETE: case KEY_UNDO: case KEY_REDO: case QUOTA_DELETE: {
		const BOOL deleting = wp == KEY_DELETE || wp == QUOTA_DELETE;
		const int key = deleting ? XUI_KEY_DELETE : wp == KEY_UNDO ? 'Z' : 'Y';
		const uint32_t mods = deleting ? 0 : XUI_MOD_CTRL;
		OK(xuiInputKeyDown(context, key, mods));
		OK(xuiInputKeyUp(context, key, mods));
		OK(xuiDispatchPendingEvents(context));
		if (wp == QUOTA_DELETE) {
			REQUIRE(xuiFlowGraphGetEdgeCount(graph) == 0 && xuiFlowGraphCanUndo(graph));
			OK(xuiFlowGraphSelectNode(graph, "b", 1));
			OK(xuiFlowGraphMarkClean(graph));
		}
		break;
	}
	case PICK_B_THEN_A:
		REQUIRE(xuiFlowGraphFindNode(graph, "b") > xuiFlowGraphFindNode(graph, "a"));
		OK(xuiFlowGraphClearSelection(graph));
		OK(xuiFlowGraphSelectNode(graph, "b", 1));
		OK(xuiFlowGraphSelectNode(graph, "a", 1));
		break;
	case REBIND_FROM_TREE:
		rebind_on_tree = TRUE;
		add_node(graph, "trigger", "Unselected trigger", 290);
		OK(xuiFlowGraphSetNodePosition(xuiWorkflowGetGraph(models[1]), "a", 21, 32));
		REQUIRE(xuiFlowGraphGetRevision(graph) == xuiFlowGraphGetRevision(xuiWorkflowGetGraph(models[1])));
		break;
	case QUOTA_PREPARE: prepare_quota_undo(); break;
	case QUOTA_REJECT: reject_quota_undo(); break;
	case READ_QUOTA_STATE: return quota_state_unchanged;
	case READ_CANVAS_COUNT: {
		LRESULT count = queued_canvas;
		queued_canvas = 0;
		return count;
	}
	case FLUSH: break;
	case READ_TREE_COUNT: {
		LRESULT count = queued_tree;
		queued_tree = 0;
		return count;
	}
	case READ_COUNTS: {
		LRESULT counts = queued_focus | (queued_selection << 16);
		queued_focus = queued_selection = 0;
		return counts;
	}
	default: REQUIRE(0);
	}
	OK(xuiUpdate(context, 0));
	return 1;
}

typedef struct { size_t count; LONG data[32]; } runtime_id;
typedef struct { EVENTID kind; runtime_id sender; wchar_t name[48]; } recorded_event;
static SRWLOCK journal_lock = SRWLOCK_INIT;
static recorded_event journal[128];
static size_t used;
static DWORD provider_pid;
static HWND provider;
static IUIAutomation* uia;
static unsigned checks, failures;
static BOOL expect_native_focus;
static ULONGLONG client_start;

static void phase(const char* label)
{
	printf("client +%llu ms: %s\n", (unsigned long long)(GetTickCount64() - client_start), label);
}

static runtime_id read_id(SAFEARRAY* array)
{
	runtime_id id = {0};
	LONG lo, hi, *data;
	if (!array || SafeArrayGetDim(array) != 1 || FAILED(SafeArrayGetLBound(array, 1, &lo)) ||
		FAILED(SafeArrayGetUBound(array, 1, &hi)) || hi < lo || (LONGLONG)hi - lo >= (LONGLONG)COUNT(id.data) ||
		FAILED(SafeArrayAccessData(array, (void**)&data))) return id;
	id.count = (size_t)((LONGLONG)hi - lo + 1);
	memcpy(id.data, data, id.count * sizeof(*data));
	SafeArrayUnaccessData(array);
	return id;
}

static runtime_id identity(IUIAutomationElement* element)
{
	SAFEARRAY* array = NULL;
	HR(IUIAutomationElement_GetRuntimeId(element, &array));
	runtime_id id = read_id(array);
	SafeArrayDestroy(array);
	REQUIRE(id.count);
	return id;
}

static int same(const runtime_id* a, const runtime_id* b)
{
	return a->count && a->count == b->count && !memcmp(a->data, b->data, a->count * sizeof(*a->data));
}

static HRESULT record(IUIAutomationElement* sender, EVENTID kind)
{
	int pid = 0;
	if (FAILED(IUIAutomationElement_get_CachedProcessId(sender, &pid)) || (DWORD)pid != provider_pid) return S_OK;
	recorded_event row = {.kind = kind};
	BSTR name = NULL;
	VARIANT value;
	VariantInit(&value);
	if (SUCCEEDED(IUIAutomationElement_GetCachedPropertyValue(sender, UIA_RuntimeIdPropertyId, &value)) &&
		value.vt == (VT_ARRAY | VT_I4)) row.sender = read_id(value.parray);
	VariantClear(&value);
	if (SUCCEEDED(IUIAutomationElement_get_CachedName(sender, &name)) && name)
		wcsncpy(row.name, name, COUNT(row.name) - 1);
	SysFreeString(name);
	AcquireSRWLockExclusive(&journal_lock);
	REQUIRE(used < COUNT(journal));
	journal[used++] = row;
	ReleaseSRWLockExclusive(&journal_lock);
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
SINK(IUIAutomationStructureChangedEventHandler, structure)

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

static HRESULT STDMETHODCALLTYPE on_structure(IUIAutomationStructureChangedEventHandler* self,
	IUIAutomationElement* sender, enum StructureChangeType change, SAFEARRAY* runtime)
{
	(void)self;
	(void)runtime;
	return record(sender, change == StructureChangeType_ChildrenInvalidated ? UIA_StructureChangedEventId : 0);
}

static IUIAutomationFocusChangedEventHandlerVtbl focus_vtbl = {focus_query, focus_add, focus_release, on_focus};
static IUIAutomationEventHandlerVtbl selection_vtbl = {selection_query, selection_add, selection_release, on_selection};
static IUIAutomationStructureChangedEventHandlerVtbl structure_vtbl = {
	structure_query, structure_add, structure_release, on_structure};
static IUIAutomationFocusChangedEventHandler focus_sink = {&focus_vtbl};
static IUIAutomationEventHandler selection_sink = {&selection_vtbl};
static IUIAutomationStructureChangedEventHandler structure_sink = {&structure_vtbl};

static void check(BOOL condition, const char* label)
{
	++checks;
	if (!condition) ++failures;
	printf("%s: %s\n", condition ? "PASS" : "FAIL", label);
}

static void step(WPARAM action)
{
	DWORD_PTR result;
	REQUIRE(SendMessageTimeoutW(provider, STEP, action, 0, SMTO_ABORTIFHUNG, 2000, &result) && result == 1);
}

static IUIAutomationElement* find(IUIAutomationElement* scope, const wchar_t* name)
{
	IUIAutomationCondition* condition;
	IUIAutomationElement* element = NULL;
	VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
	REQUIRE(value.bstrVal);
	HR(IUIAutomation_CreatePropertyCondition(uia, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(scope, TreeScope_Descendants, condition, &element));
	IUIAutomationCondition_Release(condition);
	REQUIRE(element);
	return element;
}

static IUIAutomationSelectionItemPattern* selection_item(IUIAutomationElement* element)
{
	IUnknown* pattern = NULL;
	HR(IUIAutomationElement_GetCurrentPattern(element, UIA_SelectionItemPatternId, &pattern));
	REQUIRE(pattern);
	return (IUIAutomationSelectionItemPattern*)pattern;
}

static void focus_item(IUIAutomationElement* element, BOOL offscreen)
{
	/* UIA SetFocus may activate the HWND even when it has WS_EX_NOACTIVATE. */
	if (!offscreen) {
		HR(IUIAutomationElement_SetFocus(element));
		return;
	}
	IUIAutomationSelectionItemPattern* pattern = selection_item(element);
	HR(IUIAutomationSelectionItemPattern_Select(pattern));
	IUIAutomationSelectionItemPattern_Release(pattern);
}

static BOOL has_focus(IUIAutomationElement* element)
{
	BOOL focused = FALSE;
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(element, &focused));
	return focused;
}

static BOOL selected(IUIAutomationElement* element)
{
	IUIAutomationSelectionItemPattern* pattern = selection_item(element);
	BOOL result = FALSE;
	HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(pattern, &result));
	IUIAutomationSelectionItemPattern_Release(pattern);
	return result;
}

static void reset(void)
{
	AcquireSRWLockExclusive(&journal_lock);
	used = 0;
	ReleaseSRWLockExclusive(&journal_lock);
	(void)SendMessageW(provider, STEP, READ_COUNTS, 0);
}

typedef struct { unsigned focus, invalidated, structure, other; unsigned xui_focus, xui_selection; } counts;

static counts capture(const char* phase, IUIAutomationElement* focus_target, IUIAutomationElement* graph_root,
	BOOL expect_focus, BOOL expect_selection, BOOL expect_structure)
{
	counts result;
	runtime_id focus_id = focus_target ? identity(focus_target) : (runtime_id){0}, root_id = identity(graph_root);
	ULONGLONG start = GetTickCount64(), quiet = start;
	size_t previous = 0;
	AcquireSRWLockShared(&journal_lock);
	for (;;) {
		result = (counts){0};
		for (size_t i = 0; i < used; ++i) {
			const recorded_event* row = &journal[i];
			if (row->kind == UIA_AutomationFocusChangedEventId && same(&row->sender, &focus_id)) ++result.focus;
			else if (row->kind == UIA_Selection_InvalidatedEventId && same(&row->sender, &root_id)) ++result.invalidated;
			else if (row->kind == UIA_StructureChangedEventId && same(&row->sender, &root_id)) ++result.structure;
			else ++result.other;
		}
		ULONGLONG now = GetTickCount64();
		if (previous != used) { previous = used; quiet = now; }
		if (now - start >= 1250 || (now - quiet >= 220 &&
			(!expect_focus || result.focus) && (!expect_selection || result.invalidated) &&
			(!expect_structure || result.structure))) break;
		ReleaseSRWLockShared(&journal_lock);
		Sleep(15);
		AcquireSRWLockShared(&journal_lock);
	}
	printf("%s: UIA focus=%u invalidated=%u structure=%u other=%u\n", phase, result.focus,
		result.invalidated, result.structure, result.other);
	for (size_t i = 0; i < used; ++i)
		printf("  event %d on '%ls'\n", journal[i].kind, journal[i].name);
	ReleaseSRWLockShared(&journal_lock);
	LRESULT semantic = SendMessageW(provider, STEP, READ_COUNTS, 0);
	result.xui_focus = LOWORD(semantic);
	result.xui_selection = HIWORD(semantic);
	printf("  XUI FlowGraph focus=%u selection=%u\n", result.xui_focus, result.xui_selection);
	reset();
	return result;
}

static void events(const char* label, IUIAutomationElement* focus_target, IUIAutomationElement* graph_root,
	BOOL focus_expected, BOOL selection_expected)
{
	counts got = capture(label, focus_target, graph_root, expect_native_focus && focus_expected, selection_expected, FALSE);
	check(got.xui_focus == (unsigned)focus_expected && got.xui_selection == (unsigned)selection_expected &&
		got.invalidated == (unsigned)selection_expected && !got.other &&
		got.focus == (unsigned)(expect_native_focus && focus_expected), label);
}

static void history_event(const char* label, IUIAutomationElement* root, BOOL changed)
{
	counts got = capture(label, NULL, root, FALSE, FALSE, changed);
	LRESULT tree = SendMessageW(provider, STEP, READ_TREE_COUNT, 0);
	printf("  XUI Workflow canvas tree=%ld\n", (long)tree);
	check(tree == changed && got.structure == (unsigned)changed && !got.invalidated &&
		!got.other && !got.xui_focus && !got.xui_selection, label);
}

static void keyboard_history_event(const char* label, IUIAutomationElement* root, IUIAutomationElement* target)
{
	counts got = capture(label, target, root, expect_native_focus, TRUE, TRUE);
	LRESULT tree = SendMessageW(provider, STEP, READ_TREE_COUNT, 0);
	check(tree == 1 && got.structure == 1 && got.invalidated == 1 && got.xui_focus == 1 &&
		got.xui_selection == 1 && got.focus == (unsigned)expect_native_focus && !got.other, label);
}

static void subscribe_selection(IUIAutomationElement* host, IUIAutomationCacheRequest* cache)
{
	const EVENTID ids[] = {UIA_Selection_InvalidatedEventId, UIA_SelectionItem_ElementSelectedEventId,
		UIA_SelectionItem_ElementAddedToSelectionEventId, UIA_SelectionItem_ElementRemovedFromSelectionEventId,
		UIA_Text_TextSelectionChangedEventId};
	for (size_t i = 0; i < COUNT(ids); ++i)
		HR(IUIAutomation_AddAutomationEventHandler(uia, ids[i], host, TreeScope_Subtree, cache, &selection_sink));
}

static void check_graph_events(IUIAutomationElement* host, IUIAutomationElement* root,
	IUIAutomationCacheRequest* cache, BOOL offscreen)
{
	phase("find graph test elements");
	IUIAutomationElement* control = find(host, L"Focus control");
	IUIAutomationElement* a = find(root, L"Node A");
	IUIAutomationElement* b = find(root, L"Node B");
	IUIAutomationElement* c = find(root, L"Node C");
	phase("AddFocusChangedEventHandler");
	const ULONGLONG registration_start = GetTickCount64();
	HR(IUIAutomation_AddFocusChangedEventHandler(uia, cache, &focus_sink));
	printf("native focus registration: %llu ms\n", (unsigned long long)(GetTickCount64() - registration_start));
	phase("subscribe selection");
	subscribe_selection(host, cache);
	phase("run graph cases");
	Sleep(250);
	reset();

	step(FOCUS_SIBLING);
	counts positive = capture("sibling focus positive control", control, root, TRUE, FALSE, FALSE);
	check(has_focus(control) && positive.focus == 1 && !positive.other && !positive.invalidated,
		"sibling owns the current UIA focus and receives exactly one native callback");
	step(FOCUS_GRAPH);
	events("enter graph: one focus on its selected item A", a, root, TRUE, FALSE);
	check(has_focus(a) && !has_focus(root) && !has_focus(b), "only A reports current UIA focus");

	step(PICK_B);
	events("grow selection: focus B and one graph selection invalidation", b, root, TRUE, TRUE);
	check(has_focus(b) && !has_focus(a) && selected(a) && selected(b), "B is focused; A and B are selected");
	step(REPLACE_B_WITH_C);
	events("same-count A+B to A+C: one graph invalidation and focus C", c, root, TRUE, TRUE);
	check(has_focus(c) && selected(a) && !selected(b) && selected(c), "same-count replacement exposes final membership");
	step(REPLACE_OTHER);
	events("same-count A+C to B+C: one graph invalidation, no false focus", NULL, root, FALSE, TRUE);
	step(REPEAT);
	events("membership round-trip: no selection or focus notification", NULL, root, FALSE, FALSE);
	step(REMOVE_C);
	events("remove focused C: one invalidation and fallback to selected B", b, root, TRUE, TRUE);
	check(has_focus(b) && selected(b), "the remaining selected node reports focus");

	focus_item(a, offscreen);
	step(FLUSH);
	events(offscreen ? "UIA Select(A): one selection invalidation and focus A" :
		"UIA SetFocus(A): one selection invalidation and focus A", a, root, TRUE, TRUE);
	check(has_focus(a) && selected(a) && !selected(b), "UIA action selects and focuses only A");
	IUIAutomationSelectionItemPattern* select_a = selection_item(a);
	HR(IUIAutomationSelectionItemPattern_Select(select_a));
	step(FLUSH);
	events("repeat selection of A: no selection or focus notification", NULL, root, FALSE, FALSE);
	IUIAutomationSelectionItemPattern_Release(select_a);
	runtime_id old_id = identity(a);
	step(RECREATE_A);
	IUIAutomationElement_Release(a);
	a = find(root, L"Node A");
	events("same-key recreation: one invalidation and focus the fresh A", a, root, TRUE, TRUE);
	runtime_id new_id = identity(a);
	check(!same(&old_id, &new_id) && has_focus(a), "same-key recreation focuses a fresh UIA identity");
	step(REMOVE_A);
	events("remove focused A: one invalidation and fallback to the graph", root, root, TRUE, TRUE);
	check(has_focus(root), "the graph reports focus after removing its last selected item");

	step(REBIND_SELECTED);
	IUIAutomationElement* replacement = find(root, L"Node A");
	events("rebind to a selected lifetime: one invalidation and focus A", replacement, root, TRUE, TRUE);
	old_id = new_id;
	new_id = identity(replacement);
	check(!same(&old_id, &new_id) && has_focus(replacement), "rebind focuses a fresh UIA identity");
	step(REBIND_SAME_KEYS);
	IUIAutomationElement_Release(replacement);
	replacement = find(root, L"Node A");
	events("rebind with the same selected key: one invalidation and focus the replacement A", replacement, root, TRUE, TRUE);
	old_id = new_id;
	new_id = identity(replacement);
	check(!same(&old_id, &new_id) && has_focus(replacement), "matching model keys do not retain UIA focus identity");
	step(REBIND_EMPTY);
	events("rebind to empty selection: invalidate once and focus the graph", root, root, TRUE, TRUE);
	check(has_focus(root), "rebind without a selection leaves focus on the graph");
	step(REBIND_EMPTY_AGAIN);
	events("rebind with no selected items on either graph: no false notifications", NULL, root, FALSE, FALSE);

	step(FOCUS_SIBLING);
	(void)capture("return focus to sibling", control, root, expect_native_focus, FALSE, FALSE);
	IUIAutomationElement* newly_selected = find(root, L"Node B");
	focus_item(newly_selected, offscreen);
	step(FLUSH);
	events("UIA focus from outside the graph: one focus and one selection update", newly_selected, root, TRUE, TRUE);
	check(has_focus(newly_selected) && selected(newly_selected), "UIA focuses and selects B from outside the graph");
	IUIAutomationElement_Release(newly_selected);
	IUIAutomationElement_Release(replacement);
	IUIAutomationElement_Release(c);
	IUIAutomationElement_Release(b);
	IUIAutomationElement_Release(a);
	IUIAutomationElement_Release(control);
}

static void check_workflow_history(IUIAutomationElement* root, IUIAutomationCacheRequest* cache)
{
	IUIAutomationElement* selected_b = find(root, L"Node B");
	HR(IUIAutomation_AddStructureChangedEventHandler(uia, root, TreeScope_Element, cache, &structure_sink));
	(void)SendMessageW(provider, STEP, READ_TREE_COUNT, 0);
	IUIAutomationElement* prior = find(root, L"Node A");
	RECT before, after;
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(prior, &before));
	step(REMOVE_UNDO_A);
	history_event("remove and undo before update: one Workflow tree invalidation at unchanged node count", root, TRUE);
	IUIAutomationElement* restored = find(root, L"Node A");
	runtime_id old_id = identity(prior);
	runtime_id new_id = identity(restored);
	check(!same(&old_id, &new_id) &&
		IUIAutomationElement_get_CurrentBoundingRectangle(prior, &after) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE &&
		IUIAutomationElement_get_CurrentBoundingRectangle(restored, &after) == S_OK && EqualRect(&before, &after) &&
		has_focus(selected_b) && selected(selected_b), "Undo restores geometry under a new identity without disturbing B");
	step(REDO_A);
	history_event("redo publishes the removal once", root, TRUE);
	step(UNDO_A);
	history_event("undo publishes the restoration once", root, TRUE);
	step(FLUSH);
	history_event("warm update does not repeat the Workflow tree invalidation", root, FALSE);

	HR(IUIAutomationElement_get_CurrentBoundingRectangle(selected_b, &before));
	step(KEY_DELETE);
	keyboard_history_event("Delete selected B: publish tree, selection and root focus", root, root);
	check(IUIAutomationElement_get_CurrentBoundingRectangle(selected_b, &after) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE &&
		has_focus(root), "keyboard Delete retires B and leaves focus on the canvas");

	step(KEY_UNDO);
	IUIAutomationElement* restored_b = find(root, L"Node B");
	keyboard_history_event("Ctrl+Z: publish tree, selection and restored B focus", root, restored_b);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(restored_b, &after));
	check(EqualRect(&before, &after) && has_focus(restored_b) && selected(restored_b) && !has_focus(root),
		"keyboard Undo restores B's geometry, selection and focus");

	step(KEY_REDO);
	keyboard_history_event("Ctrl+Y: publish tree, selection and root focus", root, root);
	check(IUIAutomationElement_get_CurrentBoundingRectangle(restored_b, &after) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE &&
		has_focus(root), "keyboard Redo retires restored B and leaves focus on the canvas");
	step(FLUSH);
	history_event("warm update does not repeat keyboard history notifications", root, FALSE);
	IUIAutomationElement_Release(restored_b);
	step(KEY_UNDO);
	restored_b = find(root, L"Node B");
	(void)capture("restore B for multi-selection setup", restored_b, root, expect_native_focus, TRUE, TRUE);
	(void)SendMessageW(provider, STEP, READ_TREE_COUNT, 0);
	IUIAutomationElement* picked_a = find(root, L"Node A");
	focus_item(picked_a, TRUE);
	step(FLUSH);
	(void)capture("focus A before the multi-selection", picked_a, root, expect_native_focus, TRUE, FALSE);
	check(has_focus(picked_a) && !has_focus(restored_b), "A is the last item explicitly given focus before multi-selection");
	step(PICK_B_THEN_A);
	(void)capture("multi-selection setup", restored_b, root, FALSE, TRUE, FALSE);
	check(selected(picked_a) && selected(restored_b) && !has_focus(picked_a) && has_focus(restored_b),
		"multi-selection focuses the later graph item B, not the last selected item A");
	IUIAutomationElement_Release(picked_a);
	IUIAutomationElement_Release(restored_b);
	step(KEY_DELETE);
	keyboard_history_event("multi-selection Delete: publish root focus", root, root);
	step(KEY_UNDO);
	picked_a = find(root, L"Node A");
	restored_b = find(root, L"Node B");
	keyboard_history_event("multi-selection Undo: publish focus on B", root, restored_b);
	check(selected(picked_a) && selected(restored_b) && !has_focus(picked_a) && has_focus(restored_b),
		"multi-selection Undo restores both selections and derives focus in graph order");
	IUIAutomationElement_Release(picked_a);
	IUIAutomationElement_Release(restored_b);

	HR(IUIAutomation_RemoveStructureChangedEventHandler(uia, root, &structure_sink));
	IUIAutomationElement_Release(restored);
	IUIAutomationElement_Release(prior);
	IUIAutomationElement_Release(selected_b);
}

static void check_publish_reentry(IUIAutomationElement* root, IUIAutomationCacheRequest* cache)
{
	IUIAutomationElement* b = find(root, L"Node B");
	check(has_focus(b) && selected(b), "original B starts selected and focused");
	HR(IUIAutomation_AddStructureChangedEventHandler(uia, root, TreeScope_Element, cache, &structure_sink));
	(void)SendMessageW(provider, STEP, READ_TREE_COUNT, 0);
	step(REBIND_FROM_TREE);
	IUIAutomationElement* a = find(root, L"Node A");
	RECT old_bounds;
	check(has_focus(a) && selected(a) && IUIAutomationElement_get_CurrentBoundingRectangle(b, &old_bounds) ==
		(HRESULT)UIA_E_ELEMENTNOTAVAILABLE, "reentrant binding is visible immediately and old B has retired");
	history_event("first update: just the original tree notification", root, TRUE);
	step(FLUSH);
	keyboard_history_event("next update: one replacement tree, selection and XUI focus notification", root, a);
	step(FLUSH);
	history_event("warm update: no repeated reentrant publication", root, FALSE);
	IUIAutomationElement_Release(a);
	IUIAutomationElement_Release(b);
}

static void check_rejected_undo(IUIAutomationElement* root, IUIAutomationCacheRequest* cache)
{
	wchar_t edge_name[COUNT(quota_edge)] = {0};
	for (size_t i = 0; i < COUNT(edge_name) - 1; ++i) edge_name[i] = L'e';
	IUIAutomationElement* prior = find(root, edge_name);
	IUIAutomationElement* b = find(root, L"Node B");
	runtime_id old_edge = identity(prior), old_b = identity(b);
	RECT edge_bounds, bounds;
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(prior, &edge_bounds));
	check(has_focus(prior) && selected(prior), "edge starts selected and focused");
	HR(IUIAutomation_AddStructureChangedEventHandler(uia, root, TreeScope_Element, cache, &structure_sink));
	(void)SendMessageW(provider, STEP, READ_TREE_COUNT, 0);
	step(QUOTA_DELETE);
	keyboard_history_event("Delete positive control: one tree, selection and XUI focus event", root, b);
	check(IUIAutomationElement_get_CurrentBoundingRectangle(prior, &bounds) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE &&
		selected(b) && has_focus(b), "Delete retires the edge and selects surviving B");
	(void)SendMessageW(provider, STEP, READ_CANVAS_COUNT, 0);

	step(QUOTA_REJECT);
	step(FLUSH);
	/* Watch both the rejection update and the next warm update in one quiet window. */
	Sleep(1250);
	history_event("rejected Undo: no UIA structure or selection notification and no XUI tree, selection or focus event",
		root, FALSE);
	check(!SendMessageW(provider, STEP, READ_CANVAS_COUNT, 0), "rejected Undo publishes no canvas event of any kind");
	check(SendMessageW(provider, STEP, READ_QUOTA_STATE, 0) == 1, "rejected Undo preserves history, revision and save point");
	IUIAutomationElement* current_b = find(root, L"Node B");
	runtime_id new_b = identity(current_b);
	check(IUIAutomationElement_get_CurrentBoundingRectangle(prior, &bounds) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE &&
		same(&old_b, &new_b) && selected(b) && has_focus(b), "rejected Undo leaves the old edge retired and B's identity and state intact");

	step(KEY_UNDO);
	IUIAutomationElement* restored = find(root, edge_name);
	keyboard_history_event("unlimited retry: one tree, selection and XUI focus event", root, restored);
	runtime_id new_edge = identity(restored);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(restored, &bounds));
	check(!same(&old_edge, &new_edge) && EqualRect(&edge_bounds, &bounds) && selected(restored) && has_focus(restored) &&
		selected(b) && !has_focus(b) &&
		IUIAutomationElement_get_CurrentBoundingRectangle(prior, &bounds) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE,
		"retry restores edge geometry, selection and focus under a fresh identity");
	step(FLUSH);
	history_event("warm update does not repeat retry notifications", root, FALSE);

	HR(IUIAutomation_RemoveStructureChangedEventHandler(uia, root, &structure_sink));
	IUIAutomationElement_Release(restored);
	IUIAutomationElement_Release(current_b);
	IUIAutomationElement_Release(b);
	IUIAutomationElement_Release(prior);
}

static int run_client(HWND window, BOOL offscreen, test_mode mode)
{
	provider = window;
	client_start = GetTickCount64();
	expect_native_focus = mode == MODE_FULL;
	REQUIRE(GetWindowThreadProcessId(window, &provider_pid) && provider_pid != GetCurrentProcessId());
	printf("client pid=%lu provider pid=%lu\n", GetCurrentProcessId(), provider_pid);
	IUIAutomationElement* host = NULL;
	IUIAutomationCacheRequest* cache = NULL;
	phase("initialize UIA client");
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	/* The legacy coclass can stall in system-wide focus registration on the input desktop. */
	HR(CoCreateInstance(&CLSID_CUIAutomation8, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&uia));
	phase("ElementFromHandle");
	HR(IUIAutomation_ElementFromHandle(uia, window, &host));
	REQUIRE(host);
	phase("find Audit FlowGraph");
	IUIAutomationElement* root = find(host, L"Audit FlowGraph");
	HR(IUIAutomation_CreateCacheRequest(uia, &cache));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_ProcessIdPropertyId));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_RuntimeIdPropertyId));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_NamePropertyId));
	if (mode != MODE_FULL) {
		step(REBIND_EMPTY);
		step(FOCUS_GRAPH);
		step(mode == MODE_QUOTA ? QUOTA_PREPARE : PICK_B);
		if (mode == MODE_HISTORY) {
			IUIAutomationElement* b = find(root, L"Node B");
			check(has_focus(b) && selected(b), "B starts selected and focused before Undo");
			IUIAutomationElement_Release(b);
		}
		subscribe_selection(host, cache);
		reset();
	} else {
		check_graph_events(host, root, cache, offscreen);
	}
	phase(mode == MODE_QUOTA ? "run rejected Undo cases" : mode == MODE_PUBLISH ? "run publish reentry cases" : "run history cases");
	if (mode == MODE_QUOTA) check_rejected_undo(root, cache);
	else if (mode == MODE_PUBLISH) check_publish_reentry(root, cache);
	else check_workflow_history(root, cache);
	phase("RemoveAllEventHandlers");
	HR(IUIAutomation_RemoveAllEventHandlers(uia));
	IUIAutomationElement_Release(root);
	IUIAutomationElement_Release(host);
	IUIAutomationCacheRequest_Release(cache);
	IUIAutomation_Release(uia);
	CoUninitialize();
	if (mode != MODE_FULL) {
		printf("Workflow cross-process UIA %s: %u checks, %u failures\n",
			mode == MODE_QUOTA ? "rejected Undo" : mode == MODE_PUBLISH ? "publish reentry" : "history", checks, failures);
		return failures ? 1 : 0;
	}
	printf("FlowGraph cross-process UIA: %u checks, %u failures; native focus callbacks required\n", checks, failures);
	return failures ? 1 : 0;
}

static void create_model(xui_workflow* model, BOOL with_selection)
{
	static const char* ids[] = {"a", "b", "c"};
	static const char* names[] = {"Node A", "Node B", "Node C"};
	OK(xuiWorkflowCreate(model));
	xui_flow_graph g = xuiWorkflowGetGraph(*model);
	REQUIRE(g);
	for (size_t i = 0; i < COUNT(ids); ++i) add_node(g, ids[i], names[i], 20 + 90 * i);
	if (with_selection) OK(xuiFlowGraphSelectNode(g, "a", 1));
}

int main(int argc, char** argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	BOOL client = argc >= 3 && !strcmp(argv[1], "--client");
	BOOL in_popup = FALSE, offscreen = FALSE;
	test_mode mode = MODE_FULL;
	for (int i = client ? 3 : 1; i < argc; ++i) {
		if (!strcmp(argv[i], "--popup") && !in_popup && !client) in_popup = TRUE;
		else if (!strcmp(argv[i], "--offscreen") && !offscreen) offscreen = TRUE;
		else if (!strcmp(argv[i], "--history-only") && mode == MODE_FULL) mode = MODE_HISTORY;
		else if (!strcmp(argv[i], "--publish-reentry-only") && mode == MODE_FULL) mode = MODE_PUBLISH;
		else if (!strcmp(argv[i], "--rejected-undo-only") && mode == MODE_FULL) mode = MODE_QUOTA;
		else REQUIRE(0 && "unknown or repeated option");
	}
	if (client) return run_client((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10), offscreen, mode);
	wchar_t name[64], exe[MAX_PATH], command[MAX_PATH + 100];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	HDESK desktop = NULL;
	int x = 0, y = 0;
	if (offscreen) {
		REQUIRE(GetUserObjectInformationW(original, UOI_NAME, name, sizeof(name), NULL));
		x = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) + 64;
		y = GetSystemMetrics(SM_YVIRTUALSCREEN);
	} else {
		REQUIRE(swprintf(name, COUNT(name), L"XUI-FlowGraph-Events-%lu", GetCurrentProcessId()) > 0);
		desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
		REQUIRE(desktop && SetThreadDesktop(desktop));
	}
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	const WNDCLASSW cls = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.FlowGraph.Events"};
	REQUIRE(RegisterClassW(&cls));
	const DWORD style = offscreen ? WS_OVERLAPPEDWINDOW : WS_POPUP;
	const DWORD ex_style = offscreen ? WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW : 0;
	RECT bounds = {0, 0, WIDTH, HEIGHT};
	REQUIRE(AdjustWindowRectEx(&bounds, style, FALSE, ex_style));
	HWND window = CreateWindowExW(ex_style, cls.lpszClassName, L"FlowGraph event host", style,
		x, y, bounds.right - bounds.left, bounds.bottom - bounds.top, NULL, NULL, cls.hInstance, NULL);
	REQUIRE(window);
	xui_test_proxy_state_t proxy;
	xuiTestProxyInit(&proxy);
	const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	OK(xuiCreateEx(&desc, &context));
	OK(xuiSetProxy(context, &proxy.tProxy));
	OK(xuiSetViewportSize(context, WIDTH, HEIGHT));
	xui_widget root, parent, popup = NULL;
	OK(xuiWidgetCreate(context, &root));
	OK(xuiSetRootWidget(context, root));
	OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL));
	OK(xuiWidgetCreate(context, &sibling));
	OK(xuiWidgetSetAccessibleName(sibling, "Focus control"));
	OK(xuiWidgetSetFocusable(sibling, 1));
	OK(xuiWidgetAddChild(root, sibling));
	OK(xuiWidgetSetRect(sibling, (xui_rect_t){20, 12, 90, 24}));
	parent = root;
	if (in_popup) {
		const xui_popup_desc_t popup_desc = {.iSize = sizeof(popup_desc), .pOwner = sibling,
			.iFocusPolicy = XUI_POPUP_FOCUS_NONE, .fContentWidth = 340, .fContentHeight = 220};
		OK(xuiPopupCreate(context, &popup, &popup_desc));
		OK(xuiWidgetSetAccessibleName(popup, "Audit popup"));
		parent = xuiPopupGetContentWidget(popup);
		REQUIRE(parent);
	}
	for (size_t i = 0; i < COUNT(models); ++i) create_model(&models[i], i < 3);
	graph = xuiWorkflowGetGraph(models[0]);
	const xui_workflow_desc_t workflow_desc = {.iSize = sizeof(workflow_desc), .pWorkflow = models[0]};
	OK(xuiWorkflowWidgetCreate(context, &workflow, &workflow_desc));
	canvas = xuiWorkflowWidgetGetCanvas(workflow);
	REQUIRE(canvas && xuiFlowGraphWidgetGetGraph(canvas) == graph);
	OK(xuiWidgetSetAccessibleName(canvas, "Audit FlowGraph"));
	OK(xuiWidgetAddChild(parent, workflow));
	OK(xuiWidgetSetRect(workflow, (xui_rect_t){0, in_popup ? 0 : 45, 338, 216}));
	if (popup) OK(xuiPopupSetOpen(popup, 1));
	OK(xuiLayout(context));
	OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	if (offscreen) {
		REQUIRE(SetWindowPos(window, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW));
		REQUIRE(GetWindowRect(window, &bounds) && bounds.left >= x && GetForegroundWindow() != window);
	} else {
		ShowWindow(window, SW_SHOW);
		SetActiveWindow(window);
		SetFocus(window);
	}
	OK(xuiUpdate(context, 0));
	OK(xuiSetAccessibilityEventCallback(context, observe, NULL));
	HMODULE dll = GetModuleHandleW(L"xge.dll");
	DWORD len = dll ? GetModuleFileNameW(dll, exe, COUNT(exe)) : 0;
	REQUIRE(len && len < COUNT(exe));
	printf("provider DLL: %ls\nfixture: %s, %s\n", exe, in_popup ? "popup" : "direct host",
		offscreen ? "offscreen, non-activating" : "private desktop");
	len = GetModuleFileNameW(NULL, exe, COUNT(exe));
	REQUIRE(len && len < COUNT(exe));
	REQUIRE(swprintf(command, COUNT(command), L"\"%ls\" --client %llu%ls%ls", exe,
		(unsigned long long)(UINT_PTR)window, offscreen ? L" --offscreen" : L"",
		mode == MODE_QUOTA ? L" --rejected-undo-only" : mode == MODE_HISTORY ? L" --history-only" :
		mode == MODE_PUBLISH ? L" --publish-reentry-only" : L"") > 0);
	STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = name};
	PROCESS_INFORMATION child;
	REQUIRE(CreateProcessW(exe, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
	CloseHandle(child.hThread);
	ULONGLONG start = GetTickCount64();
	DWORD wait, code;
	while ((wait = MsgWaitForMultipleObjects(1, &child.hProcess, FALSE, 50, QS_ALLINPUT)) != WAIT_OBJECT_0) {
		REQUIRE(wait == WAIT_TIMEOUT || wait == WAIT_OBJECT_0 + 1);
		if (GetTickCount64() - start > 35000) {
			TerminateProcess(child.hProcess, 2);
			REQUIRE(0 && "cross-process UIA client timed out");
		}
		MSG message;
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
		if (offscreen && GetForegroundWindow() == window) {
			TerminateProcess(child.hProcess, 2);
			REQUIRE(0 && "offscreen host became foreground");
		}
	}
	REQUIRE(GetExitCodeProcess(child.hProcess, &code));
	CloseHandle(child.hProcess);
	if (offscreen) REQUIRE(GetForegroundWindow() != window);
	OK(xuiDestroyChecked(context));
	for (size_t i = 0; i < COUNT(models); ++i) OK(xuiWorkflowDestroyChecked(models[i]));
	DestroyWindow(window);
	UnregisterClassW(cls.lpszClassName, cls.hInstance);
	CoUninitialize();
	if (desktop) REQUIRE(SetThreadDesktop(original) && CloseDesktop(desktop));
	return (int)code;
}
