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

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "Accordion UIA line %d: %s\n", __LINE__, #c); exit(1); } } while (0)
#define HR(c) do { HRESULT hr = (c); if (FAILED(hr)) { fprintf(stderr, "Accordion UIA line %d: %#lx: %s\n", __LINE__, (unsigned long)hr, #c); exit(1); } } while (0)
#define OK(c) CHECK((c) == XUI_OK)
#define STALE(c) CHECK((c) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE)

enum { AUDIT_OP = WM_APP + 1 };
enum { FLUSH, HIDE, SHOW, CLIP, UNCLIP, REMOVE_FIRST, CLEAR_REPLACE, DESTROY,
	SET_MULTI, SET_SINGLE, ADD_OPEN, SET_EXPANDED, REJECT_ADD, PERFORM_XUI_ACTION };
enum { WIDTH = 400, HEIGHT = 250 };

typedef struct fixture {
	xui_context context;
	xui_widget accordion;
	xui_widget clip;
	int select_count;
	int last_index;
	int last_id;
} fixture;

static void onSelect(xui_widget widget, int index, int id, void* raw)
{
	fixture* f = raw;
	CHECK(widget == f->accordion);
	++f->select_count;
	f->last_index = index;
	f->last_id = id;
}

static void addSection(fixture* f, const char* title, const char* content, int expanded)
{
	xui_widget child;
	const xui_button_desc_t button = {.iSize = sizeof(button), .sText = content};
	int index = xuiAccordionGetSectionCount(f->accordion);
	OK(xuiAccordionAddSection(f->accordion, title, 7, expanded, NULL));
	OK(xuiButtonCreate(f->context, &child, &button));
	OK(xuiWidgetSetPreferredSize(child, (xui_vec2_t){100, 24}));
	OK(xuiAccordionAddSectionChild(f->accordion, index, child));
}

static LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	fixture* f = (fixture*)GetWindowLongPtrW(window, GWLP_USERDATA);
	if ( message != AUDIT_OP ) return DefWindowProcW(window, message, wp, lp);
	switch ( wp ) {
	case FLUSH: break;
	case HIDE: OK(xuiWidgetSetVisible(f->accordion, 0)); break;
	case SHOW: OK(xuiWidgetSetVisible(f->accordion, 1)); break;
	case CLIP:
	case UNCLIP:
		OK(xuiWidgetSetRect(f->clip, (xui_rect_t){20, 20, wp == CLIP ? 60 : 310, 190}));
		break;
	case REMOVE_FIRST: OK(xuiAccordionRemoveSection(f->accordion, 0)); break;
	case CLEAR_REPLACE:
		OK(xuiAccordionClear(f->accordion));
		addSection(f, "Second header", "Second action", 1);
		break;
	case DESTROY: OK(xuiWidgetDestroyChecked(f->accordion)); break;
	case SET_MULTI: OK(xuiAccordionSetMode(f->accordion, XUI_ACCORDION_MODE_MULTIPLE)); break;
	case SET_SINGLE: OK(xuiAccordionSetMode(f->accordion, XUI_ACCORDION_MODE_SINGLE)); break;
	case ADD_OPEN: addSection(f, "Third header", "Third action", 1); break;
	case SET_EXPANDED: OK(xuiAccordionSetExpanded(f->accordion, 1, (int)lp)); break;
	case PERFORM_XUI_ACTION: {
		xui_accessible_node_t header = {.iSize = sizeof(header)};
		OK(xuiWidgetGetAccessibleNode(f->accordion, 2, &header));
		OK(xuiWidgetPerformAccessibleAction(f->accordion, header.iId,
			lp ? XUI_ACCESSIBLE_ACTION_EXPAND : XUI_ACCESSIBLE_ACTION_COLLAPSE, NULL));
		break;
	}
	case REJECT_ADD: {
		xallocationbudget* budget = NULL;
		xallocationscope scope = {0};
		xui_widget rejected = f->accordion;
		CHECK(xrtAllocationBudgetCreate(1, &budget) && xrtAllocationBudgetEnter(budget, &scope));
		int result = xuiAccordionAddSection(f->accordion, "Rejected section", 7, 1, &rejected);
		CHECK(xrtAllocationBudgetLeave(&scope));
		xrtAllocationBudgetFree(budget);
		CHECK(result == XUI_ERROR_OUT_OF_MEMORY && rejected == NULL);
		break;
	}
	default: CHECK(0);
	}
	OK(xuiUpdate(f->context, 0));
	OK(xuiLayout(f->context));
	OK(xuiDispatchPendingEvents(f->context));
	/* FLUSH also snapshots the synchronous XUI callback without sharing memory with the client. */
	if ( wp == FLUSH && lp ) {
		CHECK(f->select_count == (int)lp && f->last_id == 7);
		return f->last_index + 1;
	}
	return 1;
}

typedef struct event_probe {
	IUIAutomationPropertyChangedEventHandler property;
	IUIAutomationStructureChangedEventHandler structure;
	LONG refs;
	LONG expanded;
	LONG collapsed;
	LONG invalidated;
	LONG unexpected;
} event_probe;

#define HANDLER_METHODS(Type, member, label) \
static HRESULT STDMETHODCALLTYPE label##Query(Type* self, REFIID iid, void** out) \
{ \
	if (!out) return E_POINTER; \
	*out = NULL; \
	if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_##Type)) return E_NOINTERFACE; \
	*out = self; \
	InterlockedIncrement(&CONTAINING_RECORD(self, event_probe, member)->refs); \
	return S_OK; \
} \
static ULONG STDMETHODCALLTYPE label##AddRef(Type* self) \
{ return InterlockedIncrement(&CONTAINING_RECORD(self, event_probe, member)->refs); } \
static ULONG STDMETHODCALLTYPE label##Release(Type* self) \
{ return InterlockedDecrement(&CONTAINING_RECORD(self, event_probe, member)->refs); }

HANDLER_METHODS(IUIAutomationPropertyChangedEventHandler, property, property)
HANDLER_METHODS(IUIAutomationStructureChangedEventHandler, structure, structure)

static HRESULT STDMETHODCALLTYPE onProperty(IUIAutomationPropertyChangedEventHandler* self,
	IUIAutomationElement* sender, PROPERTYID id, VARIANT value)
{
	event_probe* p = CONTAINING_RECORD(self, event_probe, property);
	(void)sender;
	if ( id != UIA_ExpandCollapseExpandCollapseStatePropertyId || value.vt != VT_I4 )
		InterlockedIncrement(&p->unexpected);
	else if ( value.lVal == ExpandCollapseState_Expanded )
		InterlockedIncrement(&p->expanded);
	else if ( value.lVal == ExpandCollapseState_Collapsed )
		InterlockedIncrement(&p->collapsed);
	else
		InterlockedIncrement(&p->unexpected);
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE onStructure(IUIAutomationStructureChangedEventHandler* self,
	IUIAutomationElement* sender, enum StructureChangeType change, SAFEARRAY* runtimeId)
{
	event_probe* p = CONTAINING_RECORD(self, event_probe, structure);
	(void)sender;
	(void)runtimeId;
	if ( change == StructureChangeType_ChildrenInvalidated ) InterlockedIncrement(&p->invalidated);
	else InterlockedIncrement(&p->unexpected);
	return S_OK;
}

static IUIAutomationPropertyChangedEventHandlerVtbl propertyVtbl = {propertyQuery, propertyAddRef, propertyRelease, onProperty};
static IUIAutomationStructureChangedEventHandlerVtbl structureVtbl = {structureQuery, structureAddRef, structureRelease, onStructure};

static LONG count(LONG* value) { return InterlockedCompareExchange(value, 0, 0); }

static IUIAutomationElement* findNamed(IUIAutomation* client, IUIAutomationElement* parent, const wchar_t* name)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* result = NULL;
	VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
	CHECK(value.bstrVal);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(parent, TreeScope_Descendants, condition, &result));
	IUIAutomationCondition_Release(condition);
	return result;
}

static int sameElement(IUIAutomation* client, IUIAutomationElement* first, IUIAutomationElement* second)
{
	BOOL same;
	CHECK(first && second);
	HR(IUIAutomation_CompareElements(client, first, second, &same));
	return same != FALSE;
}

static IUIAutomationElement* sectionBranch(IUIAutomation* client, IUIAutomationTreeWalker* walker,
	IUIAutomationElement* accordion, IUIAutomationElement* element)
{
	IUIAutomationElement_AddRef(element);
	for ( int depth = 0; depth < 4; ++depth ) {
		IUIAutomationElement* parent = NULL;
		HR(IUIAutomationTreeWalker_GetParentElement(walker, element, &parent));
		CHECK(parent);
		if ( sameElement(client, parent, accordion) ) {
			IUIAutomationElement_Release(parent);
			return element;
		}
		IUIAutomationElement_Release(element);
		element = parent;
	}
	IUIAutomationElement_Release(element);
	return NULL;
}

static void checkSectionBranches(IUIAutomation* client, IUIAutomationElement* accordion,
	IUIAutomationElement* header[2], IUIAutomationElement* content[2])
{
	IUIAutomationTreeWalker* walker = NULL;
	IUIAutomationElement* branches[2];
	HR(IUIAutomation_get_RawViewWalker(client, &walker));
	CHECK(walker);
	for ( int i = 0; i < 2; ++i ) {
		IUIAutomationElement* headerBranch = sectionBranch(client, walker, accordion, header[i]);
		CHECK(sameElement(client, headerBranch, header[i]));
		IUIAutomationElement_Release(headerBranch);
		branches[i] = sectionBranch(client, walker, accordion, content[i]);
		CHECK(branches[i] && !sameElement(client, branches[i], content[i]) &&
			!sameElement(client, branches[i], header[0]) && !sameElement(client, branches[i], header[1]));
	}
	CHECK(!sameElement(client, branches[0], branches[1]));
	IUIAutomationElement_Release(branches[0]);
	IUIAutomationElement_Release(branches[1]);
	IUIAutomationTreeWalker_Release(walker);
	puts("PASS raw UIA tree: two virtual headers and two distinct widget section branches");
}

static void checkNewIdentity(IUIAutomationElement* replacement, SAFEARRAY* previous)
{
	SAFEARRAY* current = NULL;
	LONG oldMin, oldMax, newMin, newMax;
	int distinct = 0;
	CHECK(replacement && previous);
	HR(IUIAutomationElement_GetRuntimeId(replacement, &current));
	CHECK(current);
	HR(SafeArrayGetLBound(previous, 1, &oldMin));
	HR(SafeArrayGetUBound(previous, 1, &oldMax));
	HR(SafeArrayGetLBound(current, 1, &newMin));
	HR(SafeArrayGetUBound(current, 1, &newMax));
	if ( oldMax - oldMin != newMax - newMin ) distinct = 1;
	for ( LONG i = 0; !distinct && i <= oldMax - oldMin; ++i ) {
		LONG oldIndex = oldMin + i, newIndex = newMin + i, oldPart, newPart;
		HR(SafeArrayGetElement(previous, &oldIndex, &oldPart));
		HR(SafeArrayGetElement(current, &newIndex, &newPart));
		distinct = oldPart != newPart;
	}
	CHECK(distinct);
	HR(SafeArrayDestroy(current));
	HR(SafeArrayDestroy(previous));
}

static void checkState(IUIAutomationExpandCollapsePattern* pattern, enum ExpandCollapseState expected)
{
	enum ExpandCollapseState value;
	HR(IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(pattern, &value));
	CHECK(value == expected);
}

static void checkFocus(IUIAutomationElement* element, BOOL expected)
{
	BOOL focused;
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(element, &focused));
	CHECK(focused == expected);
}

static void checkStale(IUIAutomationElement* element)
{
	BOOL value;
	STALE(IUIAutomationElement_get_CurrentIsOffscreen(element, &value));
	STALE(IUIAutomationElement_SetFocus(element));
}

static void checkFound(IUIAutomation* client, IUIAutomationElement* accordion, const wchar_t* name,
	IUIAutomationElement* expected)
{
	IUIAutomationElement* found = findNamed(client, accordion, name);
	if ( expected ) CHECK(sameElement(client, found, expected));
	else CHECK(found == NULL);
	if ( found ) IUIAutomationElement_Release(found);
}

static void checkEvents(HWND window, event_probe probes[3], LONG previous[5], LONG firstUp, LONG firstDown,
	LONG secondUp, LONG secondDown, LONG tree, int mayDuplicate, int* failed)
{
	LONG* counters[] = {&probes[0].expanded, &probes[0].collapsed, &probes[1].expanded,
		&probes[1].collapsed, &probes[2].invalidated};
	const LONG expected[] = {firstUp, firstDown, secondUp, secondDown, tree};
	LONG delta[5];
	DWORD started = GetTickCount();
	CHECK(SendMessageW(window, AUDIT_OP, FLUSH, 0));
	for ( ;; ) {
		int pending = 0;
		for ( int i = 0; i < 5; ++i ) pending |= count(counters[i]) - previous[i] < expected[i];
		if ( !pending || GetTickCount() - started >= 1200 ) break;
		Sleep(10);
	}
	Sleep(60);
	for ( int i = 0; i < 5; ++i ) {
		LONG current = count(counters[i]);
		delta[i] = current - previous[i];
		previous[i] = current;
		/* Only in-process COM actions can hit both local and RPC delivery on Win10. */
		LONG max = expected[i] * (mayDuplicate && i < 4 ? 2 : 1);
		*failed |= delta[i] < expected[i] || delta[i] > max;
	}
	printf("UIA event deltas: first +%ld/-%ld, second +%ld/-%ld, tree %ld (expected at least +%ld/-%ld, +%ld/-%ld, %ld)\n",
		delta[0], delta[1], delta[2], delta[3], delta[4],
		firstUp, firstDown, secondUp, secondDown, tree);
	for ( int i = 0; i < 3; ++i ) *failed |= count(&probes[i].unexpected) != 0;
}

static int runClient(HWND window, int inProcess)
{
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *accordion, *header[2], *content[2], *replacement, *newContent;
	IUIAutomationExpandCollapsePattern* pattern[2] = {NULL, NULL};
	static event_probe probes[3];
	PROPERTYID property = UIA_ExpandCollapseExpandCollapseStatePropertyId;
	RECT before, clipped, restored, childBefore, childClipped;
	SAFEARRAY *oldHeaderId = NULL, *oldContentId = NULL;
	LONG previous[5] = {0};
	int failed = 0;
	puts(inProcess ? "UIA client: in-process diagnostic" : "UIA client: separate process (exact-once callbacks)");
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	CHECK(host);
	accordion = findNamed(client, host, L"Accordion UIA audit");
	CHECK(accordion);
	CHECK(SendMessageW(window, AUDIT_OP, FLUSH, 0));
	header[0] = findNamed(client, accordion, L"First header");
	header[1] = findNamed(client, accordion, L"Second header");
	for ( int i = 0; i < 2; ++i ) {
		CHECK(header[i]);
		HR(IUIAutomationElement_GetCurrentPattern(header[i], UIA_ExpandCollapsePatternId, (IUnknown**)&pattern[i]));
		CHECK(pattern[i]);
		checkState(pattern[i], ExpandCollapseState_Collapsed);
		probes[i].property.lpVtbl = &propertyVtbl;
		probes[i].refs = 1;
		HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client, header[i], TreeScope_Element,
			NULL, &probes[i].property, &property, 1));
	}
	probes[2].structure.lpVtbl = &structureVtbl;
	probes[2].refs = 1;
	HR(IUIAutomation_AddStructureChangedEventHandler(client, accordion, TreeScope_Element, NULL, &probes[2].structure));
	checkFound(client, accordion, L"First action", NULL);
	checkFound(client, accordion, L"Second action", NULL);
	HR(IUIAutomationElement_SetFocus(header[0]));
	checkFocus(header[0], TRUE);
	checkFocus(header[1], FALSE);
	checkFocus(accordion, FALSE);
	checkEvents(window, probes, previous, 0, 0, 0, 0, 0, 0, &failed);
	HR(IUIAutomationExpandCollapsePattern_Expand(pattern[0]));
	CHECK(SendMessageW(window, AUDIT_OP, FLUSH, 1) == 1);
	checkState(pattern[0], ExpandCollapseState_Expanded);
	content[0] = findNamed(client, accordion, L"First action");
	CHECK(content[0]);
	checkFound(client, accordion, L"Second action", NULL);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(content[0], &childBefore));
	CHECK(childBefore.right > childBefore.left && childBefore.bottom > childBefore.top);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(header[0], &before));
	CHECK(before.right > before.left && before.bottom > before.top);
	checkEvents(window, probes, previous, 1, 0, 0, 0, 1, inProcess, &failed);
	HR(IUIAutomationExpandCollapsePattern_Expand(pattern[0]));
	CHECK(SendMessageW(window, AUDIT_OP, FLUSH, 1) == 1);
	checkEvents(window, probes, previous, 0, 0, 0, 0, 0, 0, &failed);

	CHECK(SendMessageW(window, AUDIT_OP, CLIP, 0));
	checkFound(client, accordion, L"First action", content[0]);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(content[0], &childClipped));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(header[0], &clipped));
	CHECK(SendMessageW(window, AUDIT_OP, UNCLIP, 0));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(header[0], &restored));
	printf("UIA clipped header native width %ld -> %ld -> %ld; generic child width %ld -> %ld\n",
		before.right - before.left, clipped.right - clipped.left, restored.right - restored.left,
		childBefore.right - childBefore.left, childClipped.right - childClipped.left);
	failed |= clipped.left != before.left || clipped.right <= clipped.left ||
		clipped.right >= before.right || !EqualRect(&before, &restored);

	HR(IUIAutomationElement_SetFocus(content[0]));
	checkFocus(content[0], TRUE);
	checkFocus(header[0], FALSE);
	HR(IUIAutomationExpandCollapsePattern_Expand(pattern[1]));
	CHECK(SendMessageW(window, AUDIT_OP, FLUSH, 2) == 2);
	checkState(pattern[0], ExpandCollapseState_Collapsed);
	checkState(pattern[1], ExpandCollapseState_Expanded);
	checkFocus(header[1], TRUE);
	checkFound(client, accordion, L"First action", NULL);
	checkStale(content[0]);
	content[1] = findNamed(client, accordion, L"Second action");
	CHECK(content[1]);
	checkEvents(window, probes, previous, 0, 1, 1, 0, 1, inProcess, &failed);

	HR(IUIAutomationExpandCollapsePattern_Collapse(pattern[1]));
	CHECK(SendMessageW(window, AUDIT_OP, FLUSH, 3) == 2);
	checkState(pattern[1], ExpandCollapseState_Collapsed);
	checkFound(client, accordion, L"Second action", NULL);
	checkStale(content[1]);
	checkEvents(window, probes, previous, 0, 0, 0, 1, 1, inProcess, &failed);
	HR(IUIAutomationExpandCollapsePattern_Expand(pattern[1]));
	CHECK(SendMessageW(window, AUDIT_OP, FLUSH, 4) == 2);
	checkFound(client, accordion, L"Second action", content[1]);
	checkEvents(window, probes, previous, 0, 0, 1, 0, 1, inProcess, &failed);

	CHECK(SendMessageW(window, AUDIT_OP, SET_MULTI, 0));
	HR(IUIAutomationExpandCollapsePattern_Expand(pattern[0]));
	CHECK(SendMessageW(window, AUDIT_OP, FLUSH, 5) == 1);
	checkFound(client, accordion, L"First action", content[0]);
	checkFound(client, accordion, L"Second action", content[1]);
	checkSectionBranches(client, accordion, header, content);
	checkEvents(window, probes, previous, 1, 0, 0, 0, 1, inProcess, &failed);
	CHECK(SendMessageW(window, AUDIT_OP, SET_SINGLE, 0));
	checkState(pattern[1], ExpandCollapseState_Collapsed);
	checkStale(content[1]);
	checkEvents(window, probes, previous, 0, 0, 0, 1, 1, 0, &failed);
	CHECK(SendMessageW(window, AUDIT_OP, ADD_OPEN, 0));
	checkState(pattern[0], ExpandCollapseState_Collapsed);
	checkStale(content[0]);
	newContent = findNamed(client, accordion, L"Third action");
	CHECK(newContent);
	IUIAutomationElement_Release(newContent);
	checkEvents(window, probes, previous, 0, 1, 0, 0, 1, 0, &failed);
	CHECK(SendMessageW(window, AUDIT_OP, SET_EXPANDED, 1));
	checkState(pattern[1], ExpandCollapseState_Expanded);
	checkEvents(window, probes, previous, 0, 0, 1, 0, 1, 0, &failed);
	CHECK(SendMessageW(window, AUDIT_OP, SET_EXPANDED, 0));
	checkState(pattern[1], ExpandCollapseState_Collapsed);
	checkEvents(window, probes, previous, 0, 0, 0, 1, 1, 0, &failed);
	CHECK(SendMessageW(window, AUDIT_OP, PERFORM_XUI_ACTION, 1));
	CHECK(SendMessageW(window, AUDIT_OP, FLUSH, 6) == 2);
	checkState(pattern[1], ExpandCollapseState_Expanded);
	checkEvents(window, probes, previous, 0, 0, 1, 0, 1, 0, &failed);
	CHECK(SendMessageW(window, AUDIT_OP, PERFORM_XUI_ACTION, 0));
	CHECK(SendMessageW(window, AUDIT_OP, FLUSH, 7) == 2);
	checkState(pattern[1], ExpandCollapseState_Collapsed);
	checkEvents(window, probes, previous, 0, 0, 0, 1, 1, 0, &failed);
	CHECK(SendMessageW(window, AUDIT_OP, REJECT_ADD, 0));
	checkFound(client, accordion, L"Rejected section", NULL);
	checkEvents(window, probes, previous, 0, 0, 0, 0, 0, 0, &failed);

	HR(IUIAutomation_RemoveStructureChangedEventHandler(client, accordion, &probes[2].structure));
	for ( int i = 0; i < 2; ++i )
		HR(IUIAutomation_RemovePropertyChangedEventHandler(client, header[i], &probes[i].property));
	HR(IUIAutomationExpandCollapsePattern_Expand(pattern[1]));
	CHECK(SendMessageW(window, AUDIT_OP, FLUSH, 8) == 2);
	CHECK(SendMessageW(window, AUDIT_OP, HIDE, 0));
	checkFound(client, host, L"Accordion UIA audit", NULL);
	checkStale(accordion);
	checkStale(header[1]);
	checkStale(content[1]);
	STALE(IUIAutomationExpandCollapsePattern_Collapse(pattern[1]));
	CHECK(SendMessageW(window, AUDIT_OP, SHOW, 0));
	checkFound(client, host, L"Accordion UIA audit", accordion);
	checkFound(client, accordion, L"Second header", header[1]);
	checkFound(client, accordion, L"Second action", content[1]);
	checkState(pattern[1], ExpandCollapseState_Expanded);

	CHECK(SendMessageW(window, AUDIT_OP, REMOVE_FIRST, 0));
	checkStale(header[0]);
	STALE(IUIAutomationExpandCollapsePattern_Expand(pattern[0]));
	checkStale(content[0]);
	checkFound(client, accordion, L"Second header", header[1]);
	checkFound(client, accordion, L"Second action", content[1]);
	HR(IUIAutomationElement_GetRuntimeId(header[1], &oldHeaderId));
	HR(IUIAutomationElement_GetRuntimeId(content[1], &oldContentId));
	CHECK(SendMessageW(window, AUDIT_OP, CLEAR_REPLACE, 0));
	checkStale(header[1]);
	checkStale(content[1]);
	STALE(IUIAutomationExpandCollapsePattern_Collapse(pattern[1]));
	replacement = findNamed(client, accordion, L"Second header");
	newContent = findNamed(client, accordion, L"Second action");
	checkNewIdentity(replacement, oldHeaderId);
	checkNewIdentity(newContent, oldContentId);
	CHECK(SendMessageW(window, AUDIT_OP, DESTROY, 0));
	checkStale(accordion);
	checkStale(replacement);
	checkStale(newContent);
	puts("PASS native UIA traversal, header focus handoff, hide/show, remove, clear/replacement, and destroy");

	IUIAutomationElement_Release(newContent);
	IUIAutomationElement_Release(replacement);
	for ( int i = 0; i < 2; ++i ) {
		IUIAutomationExpandCollapsePattern_Release(pattern[i]);
		IUIAutomationElement_Release(content[i]);
		IUIAutomationElement_Release(header[i]);
	}
	IUIAutomationElement_Release(accordion);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return failed ? 1 : 0;
}

static DWORD WINAPI clientThread(void* raw)
{
	return (DWORD)runClient(raw, 1);
}

static HANDLE startRemoteClient(HWND window, wchar_t* desktopName)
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

int main(int argc, char** argv)
{
	if ( argc == 3 && strcmp(argv[1], "--remote-client") == 0 ) {
		setvbuf(stdout, NULL, _IONBF, 0);
		return runClient((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10), 0);
	}
	const int inProcess = argc == 2 && strcmp(argv[1], "--in-process") == 0;
	CHECK(argc == 1 || inProcess);
	fixture f = {0};
	xui_test_proxy_state_t proxy;
	xui_widget root;
	WNDCLASSW wc = {.lpfnWndProc = windowProc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"XUI.Accordion.UIA.Probe"};
	wchar_t desktopName[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	swprintf(desktopName, sizeof(desktopName) / sizeof(desktopName[0]), L"XUI-Accordion-UIA-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(desktopName, NULL, NULL, 0, GENERIC_ALL, NULL);
	CHECK(desktop && SetThreadDesktop(desktop));
	setvbuf(stdout, NULL, _IONBF, 0);
	CHECK(ImmDisableIME(0));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	CHECK(RegisterClassW(&wc));
	HWND window = CreateWindowW(wc.lpszClassName, L"Accordion accessibility audit", WS_OVERLAPPEDWINDOW,
		0, 0, WIDTH + 40, HEIGHT + 60, NULL, NULL, wc.hInstance, NULL);
	CHECK(window);
	SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)&f);
	ShowWindow(window, SW_SHOWNOACTIVATE);
	SetFocus(window);
	CHECK(GetFocus() == window);

	xuiTestProxyInit(&proxy);
	OK(xuiCreate(&f.context));
	OK(xuiSetProxy(f.context, &proxy.tProxy));
	OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT));
	OK(xuiWidgetCreate(f.context, &root));
	OK(xuiSetRootWidget(f.context, root));
	OK(xuiWidgetCreate(f.context, &f.clip));
	OK(xuiWidgetAddChild(root, f.clip));
	OK(xuiWidgetSetOverflow(f.clip, XUI_OVERFLOW_CLIP));
	OK(xuiWidgetSetRect(f.clip, (xui_rect_t){20, 20, 310, 190}));
	OK(xuiAccordionCreate(f.context, &f.accordion, NULL));
	OK(xuiAccordionSetMode(f.accordion, XUI_ACCORDION_MODE_SINGLE));
	OK(xuiWidgetSetAccessibleName(f.accordion, "Accordion UIA audit"));
	OK(xuiWidgetAddChild(f.clip, f.accordion));
	OK(xuiWidgetSetRect(f.accordion, (xui_rect_t){0, 0, 300, 180}));
	addSection(&f, "First header", "First action", 0);
	addSection(&f, "Second header", "Second action", 0);
	OK(xuiAccordionSetSelect(f.accordion, onSelect, &f));
	OK(xuiLayout(f.context));
	OK(xuiInternalNativeAccessibilityBind(f.context, window, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	OK(xuiDispatchPendingEvents(f.context));

	DWORD started = GetTickCount(), result;
	HANDLE client = inProcess ? CreateThread(NULL, 0, clientThread, window, 0, NULL) : startRemoteClient(window, desktopName);
	MSG message;
	CHECK(client);
	while ( WaitForSingleObject(client, 0) == WAIT_TIMEOUT ) {
		if ( GetTickCount() - started >= 45000 ) {
			if ( !inProcess ) (void)TerminateProcess(client, 1);
			fprintf(stderr, "Accordion UIA client timed out\n");
			exit(1);
		}
		(void)MsgWaitForMultipleObjects(1, &client, FALSE, 50, QS_ALLINPUT);
		while ( PeekMessageW(&message, NULL, 0, 0, PM_REMOVE) ) DispatchMessageW(&message);
	}
	if ( inProcess ) CHECK(GetExitCodeThread(client, &result));
	else CHECK(GetExitCodeProcess(client, &result));
	CloseHandle(client);
	OK(xuiDestroyChecked(f.context));
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	return (int)result;
}
