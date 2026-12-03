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
#define EXPECT_CLIP(c) do { if (!(c)) { fprintf(stderr, "Clip audit line %d: %s\n", __LINE__, #c); failed = 1; } } while (0)

enum { AUDIT_OP = WM_APP + 1 };
enum { FLUSH, HIDE, SHOW, CLIP, UNCLIP, REMOVE_FIRST, CLEAR_REPLACE, DESTROY,
	SET_MULTI, SET_SINGLE, ADD_OPEN, SET_EXPANDED, REJECT_ADD, PERFORM_XUI_ACTION,
	MAKE_CLIP_FIXTURE, SET_FIXTURE_CLIP, CLOSE_POPUP, SNAP_LAYOUT, CHECK_LAYOUT };
enum { WIDTH = 400, HEIGHT = 250 };
static const xui_rect_t scaled_view = {16, 12, WIDTH * 5 / 4, HEIGHT * 3 / 2};

typedef struct fixture {
	xui_context context;
	xui_widget accordion;
	xui_widget clip;
	xui_widget popup;
	xui_test_proxy_state_t* proxy;
	xui_layout_stats_t stats;
	int measures;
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

static int appNodeCount(xui_widget widget, void* user)
{
	(void)widget; (void)user;
	return 3;
}

static int appNode(xui_widget widget, int index, xui_accessible_node_t* node, void* user)
{
	(void)user;
	const xui_rect_t world = xuiWidgetGetWorldRect(widget);
	static const char* const names[] = {"App provider", "App overflow item", "App offscreen item"};
	CHECK(index >= 0 && index < 3);
	node->iId = 41 + index;
	node->iParentId = index ? 41 : 0;
	node->iRole = index ? XUI_ACCESSIBLE_ROLE_BUTTON : XUI_ACCESSIBLE_ROLE_GROUP;
	node->sName = names[index];
	node->tBounds = index ? (xui_rect_t){world.fX + 13, world.fY + 3, 84, 12} : world;
	if ( index == 2 ) node->iState = XUI_ACCESSIBLE_STATE_OFFSCREEN;
	return XUI_OK;
}

static void makeClipFixture(fixture* f, HWND window)
{
	xui_widget inner, app, frame, action;
	xui_widget root = xuiGetRootWidget(f->context);
	const xui_window_desc_t frameDesc = {.iSize = sizeof(frameDesc), .sTitle = "Clip audit Window"};
	const xui_button_desc_t button = {.iSize = sizeof(button), .sText = "Popup action"};
	OK(xuiInternalNativeAccessibilityBind(f->context, window, scaled_view));
	OK(xuiWidgetSetRect(f->clip, (xui_rect_t){24, 24, 125, 54}));
	OK(xuiWidgetCreate(f->context, &inner));
	OK(xuiWidgetAddChild(f->clip, inner));
	OK(xuiWidgetSetRect(inner, (xui_rect_t){10, 0, 94, 50}));
	OK(xuiWidgetSetOverflow(inner, XUI_OVERFLOW_HIDDEN));
	OK(xuiWidgetCreate(f->context, &app));
	OK(xuiWidgetAddChild(inner, app));
	OK(xuiWidgetSetRect(app, (xui_rect_t){5, 5, 20, 20}));
	OK(xuiWidgetSetAccessibilityProvider(app, appNodeCount, appNode, NULL, NULL));
	OK(xuiWidgetCreate(f->context, &action));
	OK(xuiWidgetAddChild(root, action));
	OK(xuiWidgetSetRect(action, (xui_rect_t){392, 144, 32, 24}));
	OK(xuiWidgetSetAccessibleName(action, "Viewport edge"));
	OK(xuiWindowCreate(f->context, &frame, &frameDesc));
	OK(xuiWidgetSetRect(frame, (xui_rect_t){212, 20, 140, 108}));
	const xui_popup_desc_t popupDesc = {.iSize = sizeof(popupDesc), .pOwner = app,
		.fContentWidth = 80, .fContentHeight = 28, .iAnchor = XUI_POPUP_ANCHOR_FIXED,
		.iOutsidePolicy = XUI_POPUP_OUTSIDE_IGNORE, .iFocusPolicy = XUI_POPUP_FOCUS_NONE};
	OK(xuiPopupCreate(f->context, &f->popup, &popupDesc));
	OK(xuiWidgetSetAccessibleName(f->popup, "Clip audit Popup"));
	OK(xuiPopupSetAnchorRect(f->popup, (xui_rect_t){232, 26, 0, 0}));
	OK(xuiButtonCreate(f->context, &action, &button));
	OK(xuiWidgetAddChild(xuiPopupGetContentWidget(f->popup), action));
	OK(xuiWidgetSetRect(action, (xui_rect_t){0, 0, 80, 28}));
	OK(xuiPopupSetOpen(f->popup, 1));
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
		OK(xuiWidgetSetRect(f->clip, (xui_rect_t){20, 20, wp == CLIP ? (lp ? 0 : 60) : 310, 190}));
		break;
	case MAKE_CLIP_FIXTURE: makeClipFixture(f, window); break;
	case SET_FIXTURE_CLIP:
		OK(xuiWidgetSetRect(f->clip, (xui_rect_t){24, 24, (int)lp, 54}));
		break;
	case CLOSE_POPUP: OK(xuiPopupSetOpen(f->popup, 0)); break;
	case SNAP_LAYOUT:
		OK(xuiGetLayoutStats(f->context, &f->stats));
		f->measures = f->proxy->iTextMeasureCount;
		return 1;
	case CHECK_LAYOUT: {
		xui_layout_stats_t stats;
		OK(xuiGetLayoutStats(f->context, &stats));
		return stats.iGeneration == f->stats.iGeneration && f->proxy->iTextMeasureCount == f->measures;
	}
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

static void checkFound(IUIAutomation* client, IUIAutomationElement* parent, const wchar_t* name,
	IUIAutomationElement* expected)
{
	IUIAutomationElement* found = findNamed(client, parent, name);
	if ( expected ) CHECK(sameElement(client, found, expected));
	else CHECK(found == NULL);
	if ( found ) IUIAutomationElement_Release(found);
}

static BOOL offscreen(IUIAutomationElement* element)
{
	BOOL value;
	HR(IUIAutomationElement_get_CurrentIsOffscreen(element, &value));
	return value;
}

static int hitMatches(IUIAutomation* client, HWND window, POINT point, IUIAutomationElement* target)
{
	IUIAutomationElement* hit = NULL;
	CHECK(WindowFromPoint(point) == window);
	HR(IUIAutomation_ElementFromPoint(client, point, &hit));
	CHECK(hit != NULL);
	DWORD hostPid = 0;
	int hitPid = 0;
	CHECK(GetWindowThreadProcessId(window, &hostPid));
	HR(IUIAutomationElement_get_CurrentProcessId(hit, &hitPid));
	CHECK((DWORD)hitPid == hostPid);
	int same = sameElement(client, hit, target);
	IUIAutomationElement_Release(hit);
	return same;
}

static RECT boundingRect(IUIAutomationElement* element)
{
	RECT rect;
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(element, &rect));
	return rect;
}

static int emptyRect(RECT rect)
{
	return rect.left == rect.right && rect.top == rect.bottom;
}

static POINT scaledPoint(POINT origin, int x, int y)
{
	return (POINT){origin.x + scaled_view.fX + 5*x/4, origin.y + scaled_view.fY + 3*y/2};
}

static int checkSharedClip(IUIAutomation* client, IUIAutomationElement* host, HWND window)
{
	RECT hostBefore = boundingRect(host);
	CHECK(SendMessageW(window, AUDIT_OP, MAKE_CLIP_FIXTURE, 0));
	RECT hostAfter = boundingRect(host);
	CHECK(EqualRect(&hostBefore, &hostAfter) && !offscreen(host));
	IUIAutomationElement* app = findNamed(client, host, L"App provider");
	CHECK(app);
	IUIAutomationElement* item = findNamed(client, app, L"App overflow item");
	IUIAutomationElement* hidden = findNamed(client, app, L"App offscreen item");
	IUIAutomationElement* edge = findNamed(client, host, L"Viewport edge");
	IUIAutomationElement* frame = findNamed(client, host, L"Clip audit Window");
	IUIAutomationElement* popup = findNamed(client, host, L"Clip audit Popup");
	CHECK(item && hidden && edge && frame && popup);
	IUIAutomationElement* action = findNamed(client, popup, L"Popup action");
	CHECK(action);
	POINT origin = {0};
	CHECK(ClientToScreen(window, &origin));
	const POINT inside = scaledPoint(origin, 64, 36), clippedPoint = scaledPoint(origin, 96, 36);
	const POINT outsideInner = scaledPoint(origin, 132, 36);
	const POINT itemStart = scaledPoint(origin, 52, 32), itemEnd = scaledPoint(origin, 128, 44);
	const POINT edgeStart = scaledPoint(origin, 392, 144), edgeEnd = scaledPoint(origin, 400, 168);
	const RECT expected = {itemStart.x, itemStart.y, itemEnd.x, itemEnd.y};
	const RECT expectedEdge = {edgeStart.x, edgeStart.y, edgeEnd.x, edgeEnd.y};
	CHECK(SendMessageW(window, AUDIT_OP, SNAP_LAYOUT, 0));
	RECT full = boundingRect(item), edgeBounds = boundingRect(edge);
	int failed = 0;
	EXPECT_CLIP(EqualRect(&expected, &full));
	EXPECT_CLIP(!offscreen(item) && offscreen(hidden));
	EXPECT_CLIP(hitMatches(client, window, inside, item));
	EXPECT_CLIP(!hitMatches(client, window, outsideInner, item));
	EXPECT_CLIP(EqualRect(&expectedEdge, &edgeBounds) && !offscreen(edge));
	EXPECT_CLIP(hitMatches(client, window, scaledPoint(origin, 396, 152), edge));
	EXPECT_CLIP(!hitMatches(client, window, scaledPoint(origin, 406, 152), edge));
	CHECK(SendMessageW(window, AUDIT_OP, CHECK_LAYOUT, 0));
	CHECK(SendMessageW(window, AUDIT_OP, SET_FIXTURE_CLIP, 48));
	RECT partial = boundingRect(item), expectedPartial = expected;
	expectedPartial.right = scaledPoint(origin, 72, 32).x;
	EXPECT_CLIP(EqualRect(&expectedPartial, &partial) && !offscreen(item));
	EXPECT_CLIP(hitMatches(client, window, inside, item));
	EXPECT_CLIP(!hitMatches(client, window, clippedPoint, item));
	CHECK(SendMessageW(window, AUDIT_OP, SET_FIXTURE_CLIP, 24));
	RECT empty = boundingRect(item);
	EXPECT_CLIP(emptyRect(empty) && offscreen(item));
	EXPECT_CLIP(!hitMatches(client, window, inside, item));
	checkFound(client, app, L"App overflow item", item);
	CHECK(SendMessageW(window, AUDIT_OP, SET_FIXTURE_CLIP, 125));
	RECT restored = boundingRect(item);
	EXPECT_CLIP(EqualRect(&expected, &restored) && !offscreen(item));
	EXPECT_CLIP(hitMatches(client, window, clippedPoint, item));
	printf("Scaled app item width %ld -> %ld -> %ld -> %ld (expected 95 -> 25 -> 0 -> 95); viewport edge width %ld (expected 10)\n",
		full.right - full.left, partial.right - partial.left, empty.right - empty.left, restored.right - restored.left,
		edgeBounds.right - edgeBounds.left);

	RECT frameBounds = boundingRect(frame), popupBounds = boundingRect(popup), actionBounds = boundingRect(action);
	CHECK(frameBounds.right - frameBounds.left == 175 && frameBounds.bottom - frameBounds.top == 162);
	CHECK(!offscreen(frame) && !offscreen(popup) && !offscreen(action) && !emptyRect(actionBounds));
	POINT actionPoint = {(actionBounds.left + actionBounds.right) / 2, (actionBounds.top + actionBounds.bottom) / 2};
	CHECK(actionPoint.x > popupBounds.left && actionPoint.x < popupBounds.right &&
		actionPoint.y > popupBounds.top && actionPoint.y < popupBounds.bottom &&
		actionPoint.x > frameBounds.left && actionPoint.x < frameBounds.right &&
		actionPoint.y > frameBounds.top && actionPoint.y < frameBounds.bottom);
	CHECK(hitMatches(client, window, actionPoint, action));
	CHECK(SendMessageW(window, AUDIT_OP, SET_FIXTURE_CLIP, 24));
	RECT ownerClipped = boundingRect(popup);
	CHECK(EqualRect(&popupBounds, &ownerClipped) && !offscreen(popup) && hitMatches(client, window, actionPoint, action));
	CHECK(SendMessageW(window, AUDIT_OP, CLOSE_POPUP, 0));
	checkFound(client, host, L"Clip audit Popup", NULL);
	CHECK(hitMatches(client, window, scaledPoint(origin, 228, 28), frame));
	puts("PASS host bounds, Window/Popup overlay geometry and stacking, and no query-time layout or text measurement");
	IUIAutomationElement_Release(action);
	IUIAutomationElement_Release(popup);
	IUIAutomationElement_Release(frame);
	IUIAutomationElement_Release(edge);
	IUIAutomationElement_Release(hidden);
	IUIAutomationElement_Release(item);
	IUIAutomationElement_Release(app);
	return failed;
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
	RECT before, childBefore;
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
	RECT clipped = boundingRect(header[0]), childClipped = boundingRect(content[0]);
	POINT kept = {childBefore.left + 5, childBefore.top + 5};
	POINT removed = {childBefore.right - 5, childBefore.top + 5};
	EXPECT_CLIP(clipped.left == before.left && clipped.right > clipped.left && clipped.right < before.right);
	EXPECT_CLIP(childClipped.left == childBefore.left && childClipped.right == clipped.right &&
		childClipped.top == childBefore.top && childClipped.bottom == childBefore.bottom);
	EXPECT_CLIP(!offscreen(content[0]) && !offscreen(header[0]));
	EXPECT_CLIP(hitMatches(client, window, kept, content[0]));
	EXPECT_CLIP(!hitMatches(client, window, removed, content[0]));
	CHECK(SendMessageW(window, AUDIT_OP, CLIP, 1));
	RECT childEmpty = boundingRect(content[0]);
	EXPECT_CLIP(emptyRect(childEmpty));
	EXPECT_CLIP(offscreen(content[0]) && offscreen(header[0]));
	EXPECT_CLIP(!hitMatches(client, window, kept, content[0]));
	checkFound(client, accordion, L"First action", content[0]);
	checkFound(client, accordion, L"First header", header[0]);
	CHECK(SendMessageW(window, AUDIT_OP, UNCLIP, 0));
	RECT restored = boundingRect(header[0]), childRestored = boundingRect(content[0]);
	EXPECT_CLIP(EqualRect(&before, &restored) && EqualRect(&childBefore, &childRestored));
	EXPECT_CLIP(!offscreen(content[0]) && !offscreen(header[0]));
	EXPECT_CLIP(hitMatches(client, window, removed, content[0]));
	printf("UIA clipped header width %ld -> %ld -> %ld; generic child width %ld -> %ld -> %ld -> %ld\n",
		before.right - before.left, clipped.right - clipped.left, restored.right - restored.left,
		childBefore.right - childBefore.left, childClipped.right - childClipped.left,
		childEmpty.right - childEmpty.left, childRestored.right - childRestored.left);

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
	failed |= checkSharedClip(client, host, window);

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

typedef struct local_client {
	HWND window;
	HDESK desktop;
} local_client;

static DWORD WINAPI clientThread(void* raw)
{
	const local_client* client = raw;
	/* The host moved to this desktop; a new worker can start on the default one. */
	CHECK(SetThreadDesktop(client->desktop));
	return (DWORD)runClient(client->window, 1);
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
		0, 0, 560, 445, NULL, NULL, wc.hInstance, NULL);
	CHECK(window);
	SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)&f);
	ShowWindow(window, SW_SHOWNOACTIVATE);
	SetFocus(window);
	CHECK(GetFocus() == window);

	xuiTestProxyInit(&proxy);
	f.proxy = &proxy;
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
	local_client local = {window, desktop};
	HANDLE client = inProcess ? CreateThread(NULL, 0, clientThread, &local, 0, NULL) : startRemoteClient(window, desktopName);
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
