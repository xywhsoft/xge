#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "xui_native_accessibility_internal.h"
#include "xui_test_recorder.h"

#define COUNT(a) (sizeof(a) / sizeof(*(a)))
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "Cascader events line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr, \
	"Cascader events line %d: %08lx: %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(2); } } while (0)
#define OK(c) CHECK((c) == XUI_OK)

enum { AUDIT_STEP = WM_APP + 1 };
enum { POS_TREE, POS_SELECTION, FIRST, SECOND, SELECT_REPLACEMENT, CLEAR_RESTORE, CLEAR, REPLACE, FLUSH, CHECK_MODEL,
	INSTALL_CAPACITY, SELECT_CAPACITY_LAST, DPI_150, CHECK_STEADY_LAYOUT,
	DESTROY_OWNER, ATTACH_HIDDEN_OVERLAY, ROUND_TRIP_OVERLAY, SHOW_OVERLAY, HIDE_OVERLAY, DETACH_OVERLAY,
	ATTACH_VISIBLE_OVERLAY, DESTROY_OVERLAY, CANCEL_OVERLAY_SHOW, CREATE_SHOWN_OVERLAY, DETACH_AND_DESTROY_CONTAINER,
	RESET_SELECTION_READS, GET_SELECTION_READS };
enum { WIDTH = 520, HEIGHT = 240 };
static const xui_cascader_item_t items[] = {
	{"Branch A", 1, -1, 0, NULL}, {"Branch B", 2, -1, 0, NULL},
	{"First leaf", 11, 0, XUI_CASCADER_ITEM_LEAF, NULL},
	{"Second leaf", 12, 0, XUI_CASCADER_ITEM_LEAF, NULL},
	{"Other leaf", 21, 1, XUI_CASCADER_ITEM_LEAF, NULL}
};
static HMODULE provider_module;
static ULONGLONG last_step;
static xui_context context;
static xui_widget root, owner, popup, panel, control, overlay_probe;
static uint32_t dpi_layout_generation;
static const char window_class[] = "XUI.Cascader.Events";

static void semantic_event(xui_context ctx, xui_widget widget, const xui_accessibility_event_t* event, void* user)
{
	(void)ctx;
	(void)user;
	if (event->iType != XUI_ACCESSIBLE_EVENT_TREE_CHANGED && event->iType != XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED) return;
	const char* target = widget == owner ? "owner" : widget == panel ? "list" : widget == popup ? "popup" :
		widget == root ? "root" : widget == control ? "control" : "other";
	printf("  provider %s target=%s node=%llu\n", event->iType == XUI_ACCESSIBLE_EVENT_TREE_CHANGED ?
		"structure" : "selection", target, (unsigned long long)event->iNodeId);
}

static int cancel_overlay_show(xui_widget widget, const xui_event_t* event, void* user)
{
	(void)event;
	(void)user;
	if (xuiWidgetGetEffectiveVisible(widget)) return xuiWidgetSetVisible(widget, 0);
	return XUI_OK;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	if (message != AUDIT_STEP) return DefWindowProcA(window, message, wp, lp);
	last_step = GetTickCount64();
	switch (wp) {
	case POS_TREE: {
		xui_widget child;
		OK(xuiWidgetCreate(context, &child));
		OK(xuiWidgetSetAccessibleName(child, "Added control child"));
		OK(xuiWidgetAddChild(control, child));
		break;
	}
	case POS_SELECTION:
		OK(xuiWidgetNotifyAccessibility(control, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED, 1));
		break;
	case FIRST:
	case SECOND: {
		const int path[] = {1, wp == FIRST ? 11 : 12};
		OK(xuiCascaderSetSelectedPath(owner, path, COUNT(path)));
		break;
	}
	case SELECT_REPLACEMENT:
	case CLEAR_RESTORE: {
		const int path[] = {99};
		if (wp == CLEAR_RESTORE) {
			CHECK(xuiCascaderIsOpen(owner) && xuiCascaderGetSelectedLeaf(owner) == 0);
			OK(xuiCascaderClear(owner));
			CHECK(xuiCascaderIsOpen(owner) && xuiCascaderGetSelectedLeaf(owner) == -1);
		}
		OK(xuiCascaderSetSelectedPath(owner, path, COUNT(path)));
		break;
	}
	case CLEAR:
		OK(xuiCascaderClear(owner));
		break;
	case REPLACE: {
		const xui_cascader_item_t replacement = {"First leaf", 99, -1, XUI_CASCADER_ITEM_LEAF, NULL};
		OK(xuiCascaderSetItems(owner, &replacement, 1));
		break;
	}
	case INSTALL_CAPACITY: {
		xui_cascader_item_t full[XUI_CASCADER_ITEM_CAPACITY];
		const int last_branch = XUI_CASCADER_PATH_CAPACITY - 2;
		for (int i = 0; i < (int)COUNT(full); ++i) {
			BOOL branch = i <= last_branch, last = i == (int)COUNT(full) - 1;
			full[i] = (xui_cascader_item_t){branch ? "Capacity branch" : last ? "Capacity last leaf" : "Capacity leaf",
				i + 1, branch ? i - 1 : last_branch, branch ? 0 : XUI_CASCADER_ITEM_LEAF, NULL};
		}
		OK(xuiCascaderSetPopupSize(owner, 56, 60, 60));
		OK(xuiCascaderSetItems(owner, full, COUNT(full)));
		break;
	}
	case SELECT_CAPACITY_LAST: {
		int path[XUI_CASCADER_PATH_CAPACITY];
		for (int i = 0; i < (int)COUNT(path) - 1; ++i) path[i] = i + 1;
		path[COUNT(path) - 1] = XUI_CASCADER_ITEM_CAPACITY;
		OK(xuiCascaderSetSelectedPath(owner, path, COUNT(path)));
		CHECK(xuiCascaderGetSelectedDepth(owner) == (int)COUNT(path));
		CHECK(xuiWidgetGetAccessibleNodeCount(panel) == XUI_CASCADER_ITEM_CAPACITY + 1);
		break;
	}
	case DPI_150: {
		xui_layout_stats_t stats = {.iSize = sizeof(stats)};
		OK(xuiSetVirtualDpi(context, 1.5f));
		OK(xuiLayout(context));
		OK(xuiUpdate(context, 0));
		OK(xuiGetLayoutStats(context, &stats));
		CHECK(xuiGetVirtualDpi(context) == 1.5f && stats.bStabilized);
		dpi_layout_generation = stats.iGeneration;
		return 1;
	}
	case CHECK_STEADY_LAYOUT: {
		xui_layout_stats_t stats = {.iSize = sizeof(stats)};
		OK(xuiRenderPrepare(context));
		OK(xuiUpdate(context, 0));
		OK(xuiGetLayoutStats(context, &stats));
		CHECK(stats.iGeneration == dpi_layout_generation);
		OK(xuiLayout(context));
		OK(xuiGetLayoutStats(context, &stats));
		CHECK(stats.bStabilized && stats.iPassCount == 0);
		printf("  provider steady layout: dpi=%.2f passes=%u\n", xuiGetVirtualDpi(context), stats.iPassCount);
		return 1;
	}
	case CHECK_MODEL:
		return (xuiCascaderGetSelectedLeaf(owner) + 2) | (xuiCascaderIsOpen(owner) ? 0x10000 : 0);
	case DESTROY_OWNER:
		OK(xuiWidgetDestroyChecked(owner));
		break;
	case ATTACH_HIDDEN_OVERLAY:
	case CREATE_SHOWN_OVERLAY:
		OK(xuiWidgetCreate(context, &overlay_probe));
		OK(xuiWidgetSetAccessibleName(overlay_probe, "Raw audit overlay"));
		OK(xuiWidgetSetRect(overlay_probe, (xui_rect_t){10, 20, 24, 24}));
		OK(xuiWidgetSetVisible(overlay_probe, wp == CREATE_SHOWN_OVERLAY));
		OK(xuiOverlayAttach(context, NULL, overlay_probe, XUI_LAYER_FLOATING, 0));
		break;
	case ROUND_TRIP_OVERLAY: {
		xui_call_scope_t scope = {0};
		OK(xuiCallScopeBegin(context, &scope));
		OK(xuiWidgetSetVisible(overlay_probe, 1));
		OK(xuiWidgetSetVisible(overlay_probe, 0));
		OK(xuiCallScopeEnd(&scope));
		break;
	}
	case SHOW_OVERLAY:
	case HIDE_OVERLAY:
		OK(xuiWidgetSetVisible(overlay_probe, wp == SHOW_OVERLAY));
		break;
	case CANCEL_OVERLAY_SHOW:
		OK(xuiWidgetSetEventHandler(overlay_probe, XUI_EVENT_VISIBLE_CHANGED, cancel_overlay_show, NULL));
		OK(xuiWidgetSetVisible(overlay_probe, 1));
		CHECK(!xuiWidgetGetEffectiveVisible(overlay_probe));
		OK(xuiWidgetSetEventHandler(overlay_probe, XUI_EVENT_VISIBLE_CHANGED, NULL, NULL));
		break;
	case DETACH_OVERLAY:
		OK(xuiOverlayDetach(overlay_probe));
		break;
	case ATTACH_VISIBLE_OVERLAY:
		OK(xuiOverlayAttach(context, NULL, overlay_probe, XUI_LAYER_FLOATING, 0));
		break;
	case DESTROY_OVERLAY:
		OK(xuiWidgetDestroyChecked(overlay_probe));
		break;
	case DETACH_AND_DESTROY_CONTAINER: {
		xui_widget container = xuiWidgetGetParent(overlay_probe);
		xui_call_scope_t scope = {0};
		CHECK(container);
		OK(xuiCallScopeBegin(context, &scope));
		OK(xuiOverlayDetach(overlay_probe));
		OK(xuiWidgetDestroyChecked(container));
		OK(xuiCallScopeEnd(&scope));
		OK(xuiWidgetDestroyChecked(overlay_probe));
		break;
	}
	case RESET_SELECTION_READS:
	case GET_SELECTION_READS: {
		typedef unsigned (*read_count_proc)(int);
		union { FARPROC raw; read_count_proc count; } read_count;
		read_count.raw = GetProcAddress(provider_module, "xuiTestNativeSelectionReadCount");
		return read_count.raw ? (LRESULT)read_count.count(wp == RESET_SELECTION_READS) : -1;
	}
	case FLUSH:
		break;
	default:
		CHECK(0);
	}
	OK(xuiUpdate(context, 0));
	return 1;
}

typedef struct { size_t count; LONG data[32]; } runtime_id;
typedef struct { EVENTID event; enum StructureChangeType change; runtime_id sender; } entry;
static SRWLOCK journal_lock = SRWLOCK_INIT;
static entry journal[256];
static size_t used;
static BOOL overflow;

static runtime_id runtime(SAFEARRAY* array)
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
	SAFEARRAY* value = NULL;
	CHECK(element);
	HR(IUIAutomationElement_GetRuntimeId(element, &value));
	runtime_id id = runtime(value);
	SafeArrayDestroy(value);
	CHECK(id.count);
	return id;
}

static int same(runtime_id a, runtime_id b)
{
	return a.count && a.count == b.count && !memcmp(a.data, b.data, a.count * sizeof(*a.data));
}

static void log_id(const char* label, runtime_id id)
{
	printf("%s=", label);
	for (size_t i = 0; i < id.count; ++i) printf("%s%ld", i ? "." : "", id.data[i]);
}

static void record(IUIAutomationElement* sender, EVENTID event, enum StructureChangeType change)
{
	VARIANT value;
	VariantInit(&value);
	entry row = {.event = event, .change = change};
	if (SUCCEEDED(IUIAutomationElement_GetCachedPropertyValue(sender, UIA_RuntimeIdPropertyId, &value)) &&
		value.vt == (VT_ARRAY | VT_I4)) row.sender = runtime(value.parray);
	VariantClear(&value);
	AcquireSRWLockExclusive(&journal_lock);
	if (used == COUNT(journal)) overflow = TRUE;
	else journal[used++] = row;
	ReleaseSRWLockExclusive(&journal_lock);
}

#define SINK(Type, tag) \
	static HRESULT STDMETHODCALLTYPE tag##_query(Type* self, REFIID iid, void** out) { \
		if (!out) return E_POINTER; \
		*out = NULL; \
		if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_##Type)) return E_NOINTERFACE; \
		*out = self; self->lpVtbl->AddRef(self); return S_OK; \
	} \
	static LONG tag##_refs = 1; \
	static ULONG STDMETHODCALLTYPE tag##_add(Type* self) { (void)self; return InterlockedIncrement(&tag##_refs); } \
	static ULONG STDMETHODCALLTYPE tag##_release(Type* self) { (void)self; return InterlockedDecrement(&tag##_refs); }

SINK(IUIAutomationStructureChangedEventHandler, structure)
SINK(IUIAutomationEventHandler, automation)

static HRESULT STDMETHODCALLTYPE structure_event(IUIAutomationStructureChangedEventHandler* self,
	IUIAutomationElement* sender, enum StructureChangeType change, SAFEARRAY* child_id)
{
	(void)self;
	(void)child_id;
	record(sender, UIA_StructureChangedEventId, change);
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE automation_event(IUIAutomationEventHandler* self, IUIAutomationElement* sender, EVENTID event)
{
	(void)self;
	record(sender, event, 0);
	return S_OK;
}

static IUIAutomationStructureChangedEventHandlerVtbl structure_vtbl = {
	structure_query, structure_add, structure_release, structure_event
};
static IUIAutomationEventHandlerVtbl automation_vtbl = {automation_query, automation_add, automation_release, automation_event};
static IUIAutomationStructureChangedEventHandler structure_sink = {&structure_vtbl};
static IUIAutomationEventHandler automation_sink = {&automation_vtbl};

static IUIAutomation *uia;
static IUIAutomationElement *host;
static HWND provider;
static size_t at, end;
static int failures;

static IUIAutomationElement* find(IUIAutomationElement* parent, const wchar_t* name, BOOL required)
{
	VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
	IUIAutomationCondition* by_name;
	IUIAutomationElement* result = NULL;
	CHECK(value.bstrVal);
	HR(IUIAutomation_CreatePropertyCondition(uia, UIA_NamePropertyId, value, &by_name));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(parent, TreeScope_Descendants, by_name, &result));
	IUIAutomationCondition_Release(by_name);
	CHECK(!required || result);
	return result;
}

static void* pattern(IUIAutomationElement* element, PATTERNID id)
{
	IUnknown* result = NULL;
	HR(IUIAutomationElement_GetCurrentPattern(element, id, &result));
	CHECK(result);
	return result;
}

static void step(WPARAM command)
{
	CHECK(SendMessageW(provider, AUDIT_STEP, command, 0) == 1);
}

static void model(int leaf, BOOL open)
{
	CHECK(SendMessageW(provider, AUDIT_STEP, CHECK_MODEL, 0) == ((leaf + 2) | (open ? 0x10000 : 0)));
}

static size_t count_events(EVENTID event, runtime_id target)
{
	size_t count = 0;
	for (size_t i = at; i < end; ++i)
		if (journal[i].event == event && same(journal[i].sender, target) &&
			(event != UIA_StructureChangedEventId || journal[i].change == StructureChangeType_ChildrenInvalidated)) ++count;
	return count;
}

static void report(const char* name, EVENTID awaited, runtime_id target)
{
	ULONGLONG started = GetTickCount64(), quiet = started;
	size_t previous = at;
	for (;;) {
		Sleep(15);
		ULONGLONG now = GetTickCount64();
		AcquireSRWLockShared(&journal_lock);
		end = used;
		CHECK(!overflow);
		ReleaseSRWLockShared(&journal_lock);
		if (end != previous) { previous = end; quiet = now; }
		if (now - started >= 2000 || (now - quiet >= 220 && (!awaited || count_events(awaited, target)))) break;
	}
	printf("%s: %zu event(s)\n", name, end - at);
	for (size_t i = at; i < end; ++i) {
		printf("  UIA id=%d change=%d ", journal[i].event, journal[i].change);
		log_id("sender", journal[i].sender);
		putchar('\n');
		CHECK(journal[i].sender.count);
	}
}

static void expect(const char* name, EVENTID event, runtime_id target, size_t expected)
{
	size_t actual = count_events(event, target);
	if (actual == expected) return;
	printf("  FAIL %s id=%d: expected=%zu actual=%zu ", name, event, expected, actual);
	log_id("sender", target);
	putchar('\n');
	++failures;
}

static void expect_result(const char* name, HRESULT actual, HRESULT expected)
{
	if (actual == expected) return;
	printf("  FAIL %s: expected=%08lx actual=%08lx\n", name, (unsigned long)expected, (unsigned long)actual);
	++failures;
}

static void selection(IUIAutomationSelectionPattern* selected, runtime_id expected)
{
	IUIAutomationElementArray* result = NULL;
	IUIAutomationElement* item;
	int length;
	HR(IUIAutomationSelectionPattern_GetCurrentSelection(selected, &result));
	CHECK(result);
	HR(IUIAutomationElementArray_get_Length(result, &length));
	CHECK(length == (expected.count ? 1 : 0));
	if (length) {
		HR(IUIAutomationElementArray_GetElement(result, 0, &item));
		CHECK(same(identity(item), expected));
		IUIAutomationElement_Release(item);
	}
	IUIAutomationElementArray_Release(result);
}

static void still_named(IUIAutomationElement* parent, const wchar_t* name, runtime_id expected)
{
	IUIAutomationElement* current = find(parent, name, TRUE);
	CHECK(same(identity(current), expected));
	IUIAutomationElement_Release(current);
}

static int run_client(HWND window)
{
	const EVENTID tree = UIA_StructureChangedEventId, sel = UIA_Selection_InvalidatedEventId;
	const EVENTID item_selected = UIA_SelectionItem_ElementSelectedEventId;
	const EVENTID item_removed = UIA_SelectionItem_ElementRemovedFromSelectionEventId;
	const runtime_id none = {0};
	DWORD provider_pid;
	provider = window;
	CHECK(GetWindowThreadProcessId(window, &provider_pid) && provider_pid != GetCurrentProcessId());
	printf("provider pid=%lu client pid=%lu\n", provider_pid, GetCurrentProcessId());
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&uia));
	HR(IUIAutomation_ElementFromHandle(uia, window, &host));
	CHECK(host);
	IUIAutomationElement* combo = find(host, L"Choose a location", TRUE);
	IUIAutomationElement* xui_root = find(host, L"Cascader audit root", TRUE);
	IUIAutomationElement* positive = find(host, L"Event control list", TRUE);
	IUIAutomationElement* radio_group = find(host, L"Event control radio group", TRUE);
	IUIAutomationElement* radio = find(host, L"Select event control", TRUE);
	IUIAutomationExpandCollapsePattern* expand = pattern(combo, UIA_ExpandCollapsePatternId);
	IUIAutomationSelectionItemPattern* select_radio = pattern(radio, UIA_SelectionItemPatternId);
	IUIAutomationCacheRequest* cache;
	HR(IUIAutomation_CreateCacheRequest(uia, &cache));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_RuntimeIdPropertyId));
	HR(IUIAutomation_AddStructureChangedEventHandler(uia, host, TreeScope_Subtree, cache, &structure_sink));
	HR(IUIAutomation_AddAutomationEventHandler(uia, sel, host, TreeScope_Subtree, cache, &automation_sink));
	HR(IUIAutomation_AddAutomationEventHandler(uia, item_selected, radio_group, TreeScope_Subtree, cache, &automation_sink));
	const runtime_id host_id = identity(host), root_id = identity(xui_root), owner_id = identity(combo);
	const runtime_id positive_id = identity(positive), radio_id = identity(radio);
	step(POS_TREE);
	report("positive: real child attachment", tree, positive_id);
	CHECK(count_events(tree, positive_id) == 1);
	IUIAutomationElement* child = find(positive, L"Added control child", TRUE);
	IUIAutomationElement_Release(child);
	at = end;
	step(POS_SELECTION);
	report("positive: explicit list invalidation", sel, positive_id);
	CHECK(count_events(sel, positive_id) == 1);
	at = end;
	HR(IUIAutomationSelectionItemPattern_Select(select_radio));
	step(FLUSH);
	BOOL radio_selected;
	HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(select_radio, &radio_selected));
	CHECK(radio_selected);
	report("positive: real radio selection", item_selected, radio_id);
	CHECK(count_events(item_selected, radio_id) == 1);
	at = end;

	CHECK(!find(host, L"Cascader options", FALSE));
	CHECK(!find(host, L"Cascader audit popup", FALSE));
	HR(IUIAutomationExpandCollapsePattern_Expand(expand));
	step(FLUSH);
	IUIAutomationElement* list = find(host, L"Cascader options", TRUE);
	IUIAutomationElement* native_popup = find(host, L"Cascader audit popup", TRUE);
	IUIAutomationTreeWalker* walker;
	IUIAutomationElement* list_parent;
	HR(IUIAutomation_get_RawViewWalker(uia, &walker));
	HR(IUIAutomationTreeWalker_GetParentElement(walker, list, &list_parent));
	IUIAutomationElement* popup_parent;
	HR(IUIAutomationTreeWalker_GetParentElement(walker, native_popup, &popup_parent));
	CHECK(popup_parent && same(identity(popup_parent), host_id));
	IUIAutomationElement_Release(popup_parent);
	const runtime_id list_id = identity(list), parent_id = identity(list_parent), popup_id = identity(native_popup);
	HR(IUIAutomation_AddAutomationEventHandler(uia, item_selected, list, TreeScope_Subtree, cache, &automation_sink));
	IUIAutomationElement* branch = find(list, L"Branch A", TRUE);
	IUIAutomationElement* other = find(list, L"Branch B", TRUE);
	const runtime_id branch_id = identity(branch), other_id = identity(other);
	log_id("host", host_id); printf(" "); log_id("xui-root", root_id); printf(" "); log_id("owner", owner_id);
	printf(" "); log_id("popup", popup_id); printf(" "); log_id("list-parent", parent_id);
	printf(" "); log_id("list", list_id); printf(" "); log_id("branch-A", branch_id); putchar('\n');
	report("open", tree, list_id);
	expect("open", tree, list_id, 1);
	expect("popup enters the HWND tree", tree, host_id, 1);
	at = end;
	IUIAutomationInvokePattern* invoke_a = pattern(branch, UIA_InvokePatternId);
	IUIAutomationInvokePattern* invoke_b = pattern(other, UIA_InvokePatternId);
	IUIAutomationSelectionPattern* selected = pattern(list, UIA_SelectionPatternId);
	HR(IUIAutomationInvokePattern_Invoke(invoke_a));
	step(FLUSH);
	report("expand Branch A", tree, list_id);
	expect("expand Branch A", tree, list_id, 1);
	expect("expand Branch A", sel, list_id, 0);
	at = end;
	IUIAutomationElement* first = find(list, L"First leaf", TRUE);
	IUIAutomationElement* second = find(list, L"Second leaf", TRUE);
	const runtime_id first_id = identity(first), second_id = identity(second);
	log_id("first", first_id); printf(" "); log_id("second", second_id); putchar('\n');
	IUIAutomationInvokePattern* invoke_first = pattern(first, UIA_InvokePatternId);
	IUIAutomationSelectionItemPattern* select_second = pattern(second, UIA_SelectionItemPatternId);
	still_named(list, L"Branch A", branch_id);
	selection(selected, none);
	step(FIRST);
	report("select first, same columns", item_selected, first_id);
	expect("select first, same columns", tree, list_id, 0);
	expect("select first", sel, list_id, 1);
	expect("select first", sel, owner_id, 1);
	expect("select first exposed row", item_selected, first_id, 1);
	model(2, TRUE);
	selection(selected, first_id);
	at = end;
	step(FIRST);
	report("same selection", 0, none);
	CHECK(at == end);
	at = end;
	HR(IUIAutomationInvokePattern_Invoke(invoke_b));
	step(FLUSH);
	report("selected row leaves exposed columns", tree, list_id);
	expect("switch to Branch B", tree, list_id, 1);
	expect("selected row leaves exposed columns", sel, list_id, 1);
	expect("selected path unchanged", sel, owner_id, 0);
	CHECK(!find(list, L"First leaf", FALSE));
	CHECK(IUIAutomationInvokePattern_Invoke(invoke_first) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	still_named(list, L"Branch A", branch_id);
	still_named(list, L"Branch B", other_id);
	selection(selected, none);
	model(2, TRUE);
	at = end;
	HR(IUIAutomationInvokePattern_Invoke(invoke_a));
	step(FLUSH);
	report("selected row returns to exposed columns", tree, list_id);
	expect("switch to Branch A", tree, list_id, 1);
	expect("selected row returns to exposed columns", sel, list_id, 1);
	expect("selected path unchanged", sel, owner_id, 0);
	still_named(list, L"First leaf", first_id);
	selection(selected, first_id);
	at = end;
	HR(IUIAutomationExpandCollapsePattern_Expand(expand));
	step(FLUSH);
	report("already expanded", 0, none);
	expect("already expanded", tree, list_id, 0);
	still_named(list, L"First leaf", first_id);
	at = end;
	HR(IUIAutomationInvokePattern_Invoke(invoke_b));
	step(FLUSH);
	report("hide previous selection before programmatic change", tree, list_id);
	CHECK(!find(list, L"First leaf", FALSE));
	selection(selected, none);
	at = end;
	step(SECOND);
	report("select second from hidden previous selection", item_selected, second_id);
	expect("newly exposed second row", item_selected, second_id, 1);
	expect("hidden previous row", item_selected, first_id, 0);
	expect("newly exposed column", tree, list_id, 1);
	expect("newly exposed selection", sel, list_id, 1);
	still_named(list, L"First leaf", first_id);
	selection(selected, second_id);
	model(3, TRUE);
	at = end;
	step(FIRST);
	report("replace exposed selection in same columns", item_selected, first_id);
	expect("new exposed row", item_selected, first_id, 1);
	expect("previous exposed row", item_selected, second_id, 0);
	selection(selected, first_id);
	at = end;
	IUIAutomationSelectionItemPattern* select_first = pattern(first, UIA_SelectionItemPatternId);
	CHECK(select_first);
	BOOL available;
	HR(IUIAutomationSelectionPattern_get_CurrentCanSelectMultiple(selected, &available));
	CHECK(!available);
	HR(IUIAutomationSelectionPattern_get_CurrentIsSelectionRequired(selected, &available));
	CHECK(!available);
	IUIAutomationElement* container;
	HR(IUIAutomationSelectionItemPattern_get_CurrentSelectionContainer(select_first, &container));
	CHECK(container && same(identity(container), list_id));
	IUIAutomationElement_Release(container);
	HR(IUIAutomation_AddAutomationEventHandler(uia, item_removed, list, TreeScope_Subtree, cache, &automation_sink));

	expect_result("AddToSelection on the selected row", IUIAutomationSelectionItemPattern_AddToSelection(select_first), S_OK);
	expect_result("RemoveFromSelection on an unselected row", IUIAutomationSelectionItemPattern_RemoveFromSelection(select_second), S_OK);
	expect_result("AddToSelection cannot replace the current row", IUIAutomationSelectionItemPattern_AddToSelection(select_second),
		(HRESULT)UIA_E_INVALIDOPERATION);
	step(FLUSH);
	report("redundant or conflicting selection actions", 0, list_id);
	expect("no invalidation", sel, list_id, 0);
	expect("no selection event", item_selected, first_id, 0);
	expect("no removal event", item_removed, second_id, 0);
	selection(selected, first_id);
	at = end;

	HRESULT status = IUIAutomationSelectionItemPattern_RemoveFromSelection(select_first);
	expect_result("RemoveFromSelection clears the committed row", status, S_OK);
	step(FLUSH);
	report("native removal keeps the expanded column", status == S_OK ? item_removed : 0, first_id);
	expect("removed live row", item_removed, first_id, 1);
	expect("removed row invalidates the list selection", sel, list_id, 1);
	expect("removed row changes owner selection", sel, owner_id, 1);
	expect("removal leaves the column in place", tree, list_id, 0);
	expect("removal leaves the popup open", tree, host_id, 0);
	if (status == S_OK) {
		HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(select_first, &available));
		CHECK(!available);
		still_named(list, L"First leaf", first_id);
		selection(selected, none);
		model(-1, TRUE);
	}
	at = end;

	status = IUIAutomationSelectionItemPattern_AddToSelection(select_second);
	expect_result("AddToSelection selects a row in an empty list", status, S_OK);
	step(FLUSH);
	report("native addition in an empty list", status == S_OK ? item_selected : 0, second_id);
	expect("added single row uses ElementSelected", item_selected, second_id, 1);
	expect("added row invalidates the list selection", sel, list_id, 1);
	expect("added row changes owner selection", sel, owner_id, 1);
	expect("addition leaves the popup open", tree, host_id, 0);
	if (status == S_OK) {
		HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(select_second, &available));
		CHECK(available);
		selection(selected, second_id);
		model(3, TRUE);
	}
	at = end;
	step(FIRST);
	report("restore first selection before the Select scenario", 0, list_id);
	selection(selected, first_id);
	at = end;
	HR(IUIAutomation_AddStructureChangedEventHandler(uia, list, TreeScope_Element, cache, &structure_sink));
	HR(IUIAutomationSelectionItemPattern_Select(select_second));
	step(FLUSH);
	report("UIA Select closes popup", sel, owner_id);
	expect("UIA Select", sel, owner_id, 1);
	expect("UIA Select does not target a closed row", item_selected, second_id, 0);
	expect("popup leaves the HWND tree", tree, host_id, 1);
	expect("no structure event from the hidden popup", tree, popup_id, 0);
	expect("no structure event from the hidden list", tree, list_id, 0);
	HR(IUIAutomation_RemoveStructureChangedEventHandler(uia, list, &structure_sink));
	printf("  close: host-structure=%zu popup-structure=%zu list-parent-structure=%zu list-structure=%zu "
		"list-selection=%zu row-ElementSelected=%zu\n", count_events(tree, host_id), count_events(tree, popup_id),
		count_events(tree, parent_id), count_events(tree, list_id), count_events(sel, list_id), count_events(item_selected, second_id));
	model(3, FALSE);
	CHECK(!find(host, L"Cascader options", FALSE));
	CHECK(!find(host, L"Cascader audit popup", FALSE));
	CHECK(IUIAutomationInvokePattern_Invoke(invoke_first) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	expect_result("retired row add", IUIAutomationSelectionItemPattern_AddToSelection(select_first),
		(HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	expect_result("retired row remove", IUIAutomationSelectionItemPattern_RemoveFromSelection(select_first),
		(HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	IUIAutomationSelectionItemPattern_Release(select_first);
	at = end;
	HR(IUIAutomationExpandCollapsePattern_Expand(expand));
	step(FLUSH);
	report("reopen", tree, list_id);
	expect("reopen", tree, list_id, 1);
	expect("hidden popup reenters the HWND tree", tree, host_id, 1);
	CHECK(same(identity(host), host_id));
	still_named(host, L"Cascader audit root", root_id);
	still_named(host, L"Choose a location", owner_id);
	still_named(host, L"Cascader audit popup", popup_id);
	IUIAutomationElement* reopened = find(host, L"Cascader options", TRUE);
	IUIAutomationElement* reopened_parent;
	HR(IUIAutomationTreeWalker_GetParentElement(walker, reopened, &reopened_parent));
	CHECK(same(identity(reopened), list_id) && same(identity(reopened_parent), parent_id));
	IUIAutomationElement* new_first = find(reopened, L"First leaf", TRUE);
	IUIAutomationElement* new_second = find(reopened, L"Second leaf", TRUE);
	const runtime_id new_first_id = identity(new_first), new_second_id = identity(new_second);
	CHECK(!same(new_first_id, first_id) && !same(new_second_id, second_id));
	log_id("reopened-first", new_first_id); printf(" "); log_id("reopened-second", new_second_id); putchar('\n');
	selection(selected, new_second_id);
	IUIAutomationInvokePattern* invoke_new = pattern(new_first, UIA_InvokePatternId);
	at = end;
	step(REPLACE);
	report("replace open model and clear selected path", tree, list_id);
	expect("replace open model", tree, list_id, 1);
	expect("replace selected model", sel, list_id, 1);
	expect("replace selected model", sel, owner_id, 1);
	model(-1, TRUE);
	still_named(host, L"Cascader audit popup", popup_id);
	still_named(host, L"Cascader options", list_id);
	IUIAutomationElement* replacement = find(reopened, L"First leaf", TRUE);
	const runtime_id replacement_id = identity(replacement);
	CHECK(!same(replacement_id, new_first_id));
	log_id("replacement-first", replacement_id); putchar('\n');
	CHECK(IUIAutomationInvokePattern_Invoke(invoke_new) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	selection(selected, none);
	at = end;
	step(SELECT_REPLACEMENT);
	report("select top-level leaf", sel, list_id);
	expect("select top-level leaf", tree, list_id, 0);
	expect("select top-level leaf", sel, list_id, 1);
	expect("select top-level leaf", sel, owner_id, 1);
	expect("select replacement row", item_selected, replacement_id, 1);
	selection(selected, replacement_id);
	at = end;
	step(CLEAR_RESTORE);
	report("clear and restore original path before update", sel, list_id);
	expect("batched clear and restore", sel, list_id, 1);
	expect("batched clear and restore must not reselect the row", item_selected, replacement_id, 0);
	selection(selected, replacement_id);
	model(0, TRUE);
	at = end;
	step(CLEAR);
	report("clear selection, same columns", sel, list_id);
	expect("clear selection, same columns", tree, list_id, 0);
	expect("clear selection", sel, list_id, 1);
	expect("clear selection", sel, owner_id, 1);
	selection(selected, none);
	model(-1, TRUE);
	at = end;
	step(CLEAR);
	report("clear already-empty selection", 0, none);
	CHECK(at == end);

	at = end;
	step(INSTALL_CAPACITY);
	report("install capacity model", tree, list_id);
	at = end;
	step(SELECT_CAPACITY_LAST);
	IUIAutomationElement* last = find(reopened, L"Capacity last leaf", TRUE);
	const runtime_id last_id = identity(last);
	report("select 128th item at depth 8", item_selected, last_id);
	expect("capacity last row", item_selected, last_id, 1);
	selection(selected, last_id);
	model(XUI_CASCADER_ITEM_CAPACITY - 1, TRUE);
	at = end;
	step(DPI_150);
	RECT dpi_bounds, steady_bounds;
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(last, &dpi_bounds));
	CHECK(dpi_bounds.right > dpi_bounds.left && dpi_bounds.bottom > dpi_bounds.top);
	still_named(reopened, L"Capacity last leaf", last_id);
	selection(selected, last_id);
	step(CHECK_STEADY_LAYOUT);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(last, &steady_bounds));
	CHECK(EqualRect(&dpi_bounds, &steady_bounds));
	report("150% virtual DPI: stable row ID, bounds and layout", 0, none);
	expect("DPI does not select the row again", item_selected, last_id, 0);
	expect("DPI leaves the HWND child set unchanged", tree, host_id, 0);
	at = end;
	if (SendMessageW(provider, AUDIT_STEP, RESET_SELECTION_READS, 0) >= 0) {
		enum { queries = 64 };
		for (int i = 0; i < queries; ++i) selection(selected, last_id);
		LRESULT reads = SendMessageW(provider, AUDIT_STEP, GET_SELECTION_READS, 0);
		printf("native selection reads: %lld in %d warm queries\n", (long long)reads, queries);
		if (reads < 0 || reads > queries * 8) {
			puts("  FAIL native selection reads exceeded the warm budget");
			++failures;
		}
	}

	step(DESTROY_OWNER);
	report("destroy owner with an open popup", tree, host_id);
	expect("owner destruction removes the native popup", tree, host_id, 1);
	CHECK(!find(host, L"Cascader audit popup", FALSE));
	CHECK(!find(host, L"Choose a location", FALSE));
	at = end;

	const struct { UINT command; const char* label; int visible; size_t event_count; } overlay_cases[] = {
		{ATTACH_HIDDEN_OVERLAY, "attach hidden overlay", 0, 0},
		{ROUND_TRIP_OVERLAY, "batched show and hide", 0, 0},
		{CANCEL_OVERLAY_SHOW, "visibility callback cancels overlay show", 0, 0},
		{SHOW_OVERLAY, "show already-attached overlay", 1, 1},
		{HIDE_OVERLAY, "hide native overlay", 0, 1},
		{HIDE_OVERLAY, "hide native overlay again", 0, 0},
		{SHOW_OVERLAY, "show native overlay again", 1, 1},
		{DETACH_OVERLAY, "detach visible overlay", 0, 1},
		{ATTACH_VISIBLE_OVERLAY, "attach visible overlay", 1, 1},
		{DESTROY_OVERLAY, "destroy visible overlay", 0, 1},
		{CREATE_SHOWN_OVERLAY, "create visible overlay", 1, 1},
		{DETACH_AND_DESTROY_CONTAINER, "detach overlay and destroy its container in one batch", 0, 1},
	};
	for (size_t i = 0; i < COUNT(overlay_cases); ++i) {
		step(overlay_cases[i].command);
		report(overlay_cases[i].label, overlay_cases[i].event_count ? tree : 0, host_id);
		expect(overlay_cases[i].label, tree, host_id, overlay_cases[i].event_count);
		for (size_t j = at; j < end; ++j) {
			if (journal[j].event == tree && !same(journal[j].sender, host_id)) {
				printf("  FAIL %s: structure event from a non-host sender\n", overlay_cases[i].label);
				++failures;
			}
		}
		IUIAutomationElement* found = find(host, L"Raw audit overlay", FALSE);
		CHECK((found != NULL) == overlay_cases[i].visible);
		if (found) {
			IUIAutomationElement* found_parent;
			HR(IUIAutomationTreeWalker_GetParentElement(walker, found, &found_parent));
			CHECK(found_parent && same(identity(found_parent), host_id));
			IUIAutomationElement_Release(found_parent);
			IUIAutomationElement_Release(found);
		}
		at = end;
	}

	HR(IUIAutomation_RemoveAllEventHandlers(uia));
	IUIAutomationCacheRequest_Release(cache);
	IUIAutomationSelectionItemPattern_Release(select_radio);
	IUIAutomationSelectionItemPattern_Release(select_second);
	IUIAutomationExpandCollapsePattern_Release(expand);
	IUIAutomationSelectionPattern_Release(selected);
	IUIAutomationInvokePattern* invokes[] = {invoke_a, invoke_b, invoke_first, invoke_new};
	for (size_t i = 0; i < COUNT(invokes); ++i) IUIAutomationInvokePattern_Release(invokes[i]);
	IUIAutomationElement* elements[] = {last, replacement, new_second, new_first, reopened_parent, reopened, second, first,
		other, branch, list_parent, list, native_popup, radio, radio_group, positive, xui_root, combo, host};
	for (size_t i = 0; i < COUNT(elements); ++i) IUIAutomationElement_Release(elements[i]);
	IUIAutomationTreeWalker_Release(walker);
	IUIAutomation_Release(uia);
	CoUninitialize();
	printf("Cascader cross-process UIA: %d event assertion failure(s)\n", failures);
	return failures ? 1 : 0;
}

int main(int argc, char** argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	if (argc == 3 && !strcmp(argv[1], "--client")) return run_client((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10));
	CHECK(argc == 1);
	wchar_t desktop_name[64], exe[MAX_PATH], command[MAX_PATH + 80];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	CHECK(swprintf(desktop_name, COUNT(desktop_name), L"XUI-Cascader-Events-%lu", GetCurrentProcessId()) > 0);
	HDESK desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	CHECK(desktop && SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	WNDCLASSA wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = window_class};
	CHECK(RegisterClassA(&wc));
	RECT size = {0, 0, WIDTH, HEIGHT};
	CHECK(AdjustWindowRect(&size, WS_OVERLAPPEDWINDOW, FALSE));
	HWND window = CreateWindowA(window_class, "Cascader event provider", WS_OVERLAPPEDWINDOW,
		0, 0, size.right - size.left, size.bottom - size.top, NULL, NULL, wc.hInstance, NULL);
	CHECK(window);
	xui_test_recorder_t proxy;
	xuiTestRecorderInit(&proxy);
	OK(xuiTestCreate(&proxy.hooks, NULL, &context));
	OK(xuiSetViewportSize(context, WIDTH, HEIGHT));
	OK(xuiWidgetCreate(context, &root));
	OK(xuiWidgetSetAccessibleName(root, "Cascader audit root"));
	OK(xuiSetRootWidget(context, root));
	const xui_cascader_desc_t desc = {.iSize = sizeof(desc), .arrItems = items, .iItemCount = COUNT(items),
		.sPlaceholder = "Choose a location", .fColumnWidth = 120, .fItemHeight = 28, .fPopupHeight = 60};
	OK(xuiCascaderCreate(context, &owner, &desc));
	OK(xuiWidgetAddChild(root, owner));
	OK(xuiWidgetSetRect(owner, (xui_rect_t){24, 20, 176, 30}));
	popup = xuiCascaderGetPopupWidget(owner);
	panel = xuiCascaderGetPanelWidget(owner);
	OK(xuiWidgetSetAccessibleName(popup, "Cascader audit popup"));
	OK(xuiListViewCreate(context, &control, NULL));
	OK(xuiWidgetSetAccessibleName(control, "Event control list"));
	OK(xuiWidgetAddChild(root, control));
	OK(xuiWidgetSetRect(control, (xui_rect_t){300, 20, 190, 65}));
	xui_widget group, radio;
	OK(xuiRadioGroupCreate(context, &group, NULL));
	OK(xuiWidgetSetAccessibleName(group, "Event control radio group"));
	OK(xuiWidgetAddChild(root, group));
	OK(xuiWidgetSetRect(group, (xui_rect_t){300, 100, 190, 100}));
	xui_radio_desc_t option = {.iSize = sizeof(option), .sText = "Initial control radio", .bChecked = 1};
	OK(xuiRadioGroupAddOption(group, &radio, &option));
	option.sText = "Select event control"; option.bChecked = 0;
	OK(xuiRadioGroupAddOption(group, &radio, &option));
	OK(xuiSetFocusWidget(context, owner));
	OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	ShowWindow(window, SW_SHOW);
	SetActiveWindow(window);
	SetFocus(window);
	OK(xuiUpdate(context, 0));
	OK(xuiSetAccessibilityEventCallback(context, semantic_event, NULL));
	CHECK(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		(LPCWSTR)&xuiCascaderCreate, &provider_module));
	DWORD length = GetModuleFileNameW(provider_module, exe, COUNT(exe));
	CHECK(length && length < COUNT(exe));
	printf("provider %s: %ls\n", provider_module == GetModuleHandleW(NULL) ? "module" : "DLL", exe);
	length = GetModuleFileNameW(NULL, exe, COUNT(exe));
	CHECK(length && length < COUNT(exe));
	CHECK(swprintf(command, COUNT(command), L"\"%ls\" --client %llu", exe, (unsigned long long)(UINT_PTR)window) > 0);
	STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop_name};
	PROCESS_INFORMATION child;
	CHECK(CreateProcessW(exe, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
	CloseHandle(child.hThread);
	DWORD wait, code;
	ULONGLONG start = GetTickCount64();
	last_step = start;
	while ((wait = MsgWaitForMultipleObjects(1, &child.hProcess, FALSE, 50, QS_ALLINPUT)) != WAIT_OBJECT_0) {
		CHECK(wait == WAIT_TIMEOUT || wait == WAIT_OBJECT_0 + 1);
		/* Forty event windows can each wait up to two seconds. Detect a stalled client separately. */
		ULONGLONG now = GetTickCount64();
		if (now - last_step > 45000 || now - start > 120000) {
			TerminateProcess(child.hProcess, 2);
			CHECK(0 && "cross-process UIA client timed out");
		}
		MSG message;
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	CHECK(GetExitCodeProcess(child.hProcess, &code));
	CloseHandle(child.hProcess);
	xuiDestroy(context);
	DestroyWindow(window);
	UnregisterClassA(window_class, wc.hInstance);
	CoUninitialize();
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	return (int)code;
}
