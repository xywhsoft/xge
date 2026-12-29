/* Check MenuBar's native type, topology, and retained UIA elements and patterns. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include "xui_native_accessibility_internal.h"
#include "xui_test_recorder.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "MenuBar UIA line %d: %s\n", __LINE__, #c); ExitProcess(1); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr, "MenuBar UIA line %d: HRESULT %08lx: %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(1); } } while (0)

enum { READY = WM_APP + 1, MUTATE, READ_STATE, FOCUS_TITLE };
enum { UNCHANGED, DISABLE, NON_ASCII_MNEMONIC, APPEND, REPLACE, CLEAR_REPOPULATE, INSTALL_POPUP, RETARGET_POPUP,
	EVENT_PROBE_READY, EVENT_PROBE_DISABLE, EVENT_PROBE_RESTORE, EVENT_PROBE_NOOP,
	EXPAND_PROBE_INSTALL, EXPAND_PROBE_ARM, EXPAND_PROBE_OPEN, EXPAND_PROBE_SWITCH, EXPAND_PROBE_MENU_CLOSE,
	EXPAND_PROBE_FLUSH, EXPAND_PROBE_DRAIN, POPUP_PROBE_CONTEXT_OPEN, POPUP_PROBE_CONTEXT_DESTROY,
	MODE_PROBE_F10, MODE_PROBE_DISABLE, GEOMETRY_MOVE, GEOMETRY_CLIP, GEOMETRY_RESTORE,
	GEOMETRY_OPEN, GEOMETRY_MOVE_HWND, GEOMETRY_CLOSE,
	MENU_FOCUS_ANCHOR, MENU_FOCUS_CONTROL, MENU_FOCUS_CONTEXT, MENU_FOCUS_BAR, MENU_FOCUS_KEY, MENU_FOCUS_OPEN_AGAIN,
	MENU_REVEAL_AT, MENU_REVEAL_OWNER, MENU_REVEAL_BAR, MENU_REVEAL_DISABLED,
	MENU_REVEAL_SCROLL_TOP, MENU_REVEAL_REOPEN, MENU_REVEAL_CLOSE, MENU_SHORTCUT_OPEN, MENU_SHORTCUT_KEY,
	TITLE_BOUNDS_RESIZE };
enum { CALLS, VALUE, INDEX, HOVER, ORIGINAL_OPEN, REPLACEMENT_OPEN, BAR_FOCUSED, MENU_REVEAL_STATE, MENU_SHORTCUT_VALUE };
enum { BAR_X = 17, BAR_Y = 13, BAR_WIDTH = 340, BAR_HEIGHT = 28 };
enum { ACCESS_KEY_MISMATCH = 16 };
enum { ENABLE_EVENT_MISMATCH = 32 };
enum { EXPAND_EVENT_MISMATCH = 64 };
enum { POPUP_TREE_MISMATCH = 128 };
enum { POPUP_EVENTS_MISMATCH = 256 };
enum { MODE_EVENTS_MISMATCH = 512 };
enum { GEOMETRY_EVENTS_MISMATCH = 1024 };
enum { MENU_FOCUS_STATE_MISMATCH = 2048 };
enum { MENU_REVEAL_MISMATCH = 4096 };
enum { CONTENT_VIEW_MISMATCH = 8192 };
enum { MENU_SHORTCUT_MISMATCH = 16384, MENU_SCROLL_EVENTS_MISMATCH = 32768 };
enum { TITLE_BOUNDS_MISMATCH = 65536 };
enum { MENU_FOCUS_EVENT_MISMATCH = 131072, MENU_FOCUS_DELIVERY_UNAVAILABLE = 262144 };
enum { MENU_REVEAL_INDEX = 20, MENU_REVEAL_COUNT = 22 };

static xui_context context;
static xui_widget bar, bar_clip, original_menu, replacement_menu, standalone_menu, nested_menu;
static xui_widget focus_anchor, focus_control, focus_context_menu;
static xui_widget reveal_menu;
static int shortcut_value;
static const xui_menu_item_t focus_items[] = {
	{.sText = "Focus first", .iType = XUI_MENU_ITEM_NORMAL, .iState = XUI_MENU_ITEM_ENABLED},
	{.sText = "Focus disabled", .iType = XUI_MENU_ITEM_NORMAL},
	{.sText = "Focus last", .iType = XUI_MENU_ITEM_NORMAL, .iState = XUI_MENU_ITEM_ENABLED}
};
static int calls, value, index;
static const xui_menubar_item_t initial[] = {
	{.sText = "&Export", .iState = XUI_MENUBAR_ITEM_ENABLED, .iValue = 10},
	{.sText = "Help && Support", .iState = XUI_MENUBAR_ITEM_ENABLED, .iValue = 20}
};
static const xui_menubar_item_t revised[] = {
	{.sText = "&Delete draft", .iState = XUI_MENUBAR_ITEM_ENABLED, .iValue = 30},
	{.sText = "Help && Support", .iState = XUI_MENUBAR_ITEM_ENABLED, .iValue = 20},
	{.sText = "&About", .iState = XUI_MENUBAR_ITEM_ENABLED, .iValue = 40}
};

static void on_select(xui_widget widget, int item, int selected, void* user)
{
	CHECK(widget == bar && user == NULL);
	++calls;
	index = item;
	value = selected;
}

static void on_shortcut_select(xui_widget widget, int item, int selected, void* user)
{
	CHECK(widget == focus_context_menu && item == 0 && user == NULL);
	shortcut_value = selected;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	if (message == WM_ACTIVATE) CHECK(LOWORD(wp) == WA_INACTIVE);
	if (message == READY) return 1;
	if (message == FOCUS_TITLE) {
		if (wp) {
			CHECK(xuiMenuBarSetHoverIndex(bar, -1) == XUI_OK);
		} else {
			xui_accessible_node_t title = {.iSize = sizeof(title)};
			CHECK(xuiWidgetGetAccessibleNode(bar, 1, &title) == XUI_OK);
			CHECK(xuiWidgetPerformAccessibleAction(bar, title.iId, XUI_ACCESSIBLE_ACTION_FOCUS, NULL) == XUI_OK);
		}
		CHECK(xuiUpdate(context, 0.0f) == XUI_OK);
		return 1;
	}
	if (message == MUTATE) {
		switch (wp) {
		case UNCHANGED: CHECK(xuiMenuBarSetItems(bar, initial, 2) == XUI_OK); break;
		case DISABLE: {
			xui_menubar_item_t titles[] = {initial[0], initial[1]};
			titles[0].iState = 0;
			titles[0].iMnemonic = 'x';
			CHECK(xuiMenuBarSetItems(bar, titles, 2) == XUI_OK);
			break;
		}
		case NON_ASCII_MNEMONIC: CHECK(xuiMenuBarSetItemMnemonic(bar, 0, 0xe9) == XUI_OK); break;
		case APPEND: CHECK(xuiMenuBarAddItem(bar, "&About", NULL, 40) == XUI_OK); break;
		case CLEAR_REPOPULATE: CHECK(xuiMenuBarClear(bar) == XUI_OK); /* fall through */
		case REPLACE: CHECK(xuiMenuBarSetItems(bar, revised, 3) == XUI_OK); break;
		case INSTALL_POPUP: {
			const xui_menubar_item_t title = {.sText = "&Options", .pMenu = original_menu,
				.iState = XUI_MENUBAR_ITEM_ENABLED};
			CHECK(xuiMenuBarSetItems(bar, &title, 1) == XUI_OK);
			break;
		}
		case RETARGET_POPUP: CHECK(xuiMenuBarSetItemMenu(bar, 0, replacement_menu) == XUI_OK); break;
		case EVENT_PROBE_READY: CHECK(xuiWidgetSetAccessibleName(bar, "MenuBar events armed") == XUI_OK); break;
		case EVENT_PROBE_DISABLE: CHECK(xuiMenuBarSetItemEnabled(bar, 0, 0) == XUI_OK); break;
		case EVENT_PROBE_RESTORE: CHECK(xuiMenuBarSetItems(bar, initial, 2) == XUI_OK); break;
		case EVENT_PROBE_NOOP:
			CHECK(xuiMenuBarSetItemEnabled(bar, 0, 1) == XUI_OK && xuiMenuBarSetItems(bar, initial, 2) == XUI_OK);
			CHECK(xuiWidgetSetAccessibleName(bar, "MenuBar events drained") == XUI_OK);
			break;
		case EXPAND_PROBE_INSTALL: {
			const xui_menubar_item_t titles[] = {
				{.sText = "&Options", .pMenu = original_menu, .iState = XUI_MENUBAR_ITEM_ENABLED},
				{.sText = "&Tools", .pMenu = replacement_menu, .iState = XUI_MENUBAR_ITEM_ENABLED},
				initial[1]
			};
			CHECK(xuiMenuBarSetItems(bar, titles, 3) == XUI_OK);
			break;
		}
		case EXPAND_PROBE_ARM: CHECK(xuiWidgetSetAccessibleName(bar, "MenuBar events armed") == XUI_OK); break;
		case EXPAND_PROBE_OPEN:
			CHECK(xuiMenuBarOpenItem(bar, 0) == XUI_OK);
			CHECK(xuiMenuBarOpenItem(bar, 0) == XUI_OK); /* no change */
			break;
		case EXPAND_PROBE_SWITCH: CHECK(xuiMenuBarOpenItem(bar, 1) == XUI_OK); break;
		case EXPAND_PROBE_MENU_CLOSE: CHECK(xuiMenuClose(replacement_menu) == XUI_OK); break;
		case EXPAND_PROBE_FLUSH: break;
		case EXPAND_PROBE_DRAIN:
			CHECK(xuiMenuBarClose(bar) == XUI_OK); /* already collapsed */
			CHECK(xuiWidgetSetAccessibleName(bar, "MenuBar events drained") == XUI_OK);
			break;
		case POPUP_PROBE_CONTEXT_OPEN:
			CHECK(xuiMenuOpenAt(standalone_menu, NULL, 20, 70) == XUI_OK);
			break;
		case POPUP_PROBE_CONTEXT_DESTROY:
			CHECK(xuiMenuClose(standalone_menu) == XUI_OK && xuiMenuClose(standalone_menu) == XUI_OK);
			xuiWidgetDestroy(standalone_menu);
			xuiWidgetDestroy(nested_menu);
			standalone_menu = nested_menu = NULL;
			break;
		case MODE_PROBE_F10:
			CHECK(xuiInputKeyDown(context, XUI_KEY_F10, 0) == XUI_OK);
			CHECK(xuiInputKeyUp(context, XUI_KEY_F10, 0) == XUI_OK);
			CHECK(xuiDispatchPendingEvents(context) == XUI_OK);
			break;
		case MODE_PROBE_DISABLE:
			CHECK(xuiWidgetSetEnabled(bar, 0) == XUI_OK);
			CHECK(xuiUpdate(context, 0.0f) == XUI_OK);
			CHECK(xuiWidgetSetEnabled(bar, 1) == XUI_OK);
			break;
		case GEOMETRY_MOVE:
			CHECK(xuiWidgetSetRect(bar_clip, (xui_rect_t){9, 7, 420, 240}) == XUI_OK);
			break;
		case GEOMETRY_CLIP:
			CHECK(xuiWidgetSetRect(bar_clip, (xui_rect_t){9, 7, BAR_X - 2, 240}) == XUI_OK);
			break;
		case GEOMETRY_RESTORE:
			CHECK(xuiWidgetSetRect(bar_clip, (xui_rect_t){9, 7, 420, 240}) == XUI_OK);
			break;
		case GEOMETRY_OPEN:
			CHECK(xuiMenuBarOpenItem(bar, 0) == XUI_OK);
			break;
		case GEOMETRY_MOVE_HWND: {
			RECT rect;
			CHECK(GetWindowRect(window, &rect) && SetWindowPos(window, NULL, rect.left + 19, rect.top + 11,
				0, 0, SWP_NOACTIVATE | SWP_NOSIZE | SWP_NOZORDER));
			break;
		}
		case GEOMETRY_CLOSE:
			CHECK(xuiMenuBarClose(bar) == XUI_OK);
			break;
		case TITLE_BOUNDS_RESIZE:
			CHECK(lp > 0 && lp <= BAR_WIDTH);
			CHECK(xuiWidgetSetRect(bar, (xui_rect_t){BAR_X, BAR_Y, (float)lp, BAR_HEIGHT}) == XUI_OK);
			break;
		case MENU_FOCUS_ANCHOR:
			CHECK(xuiSetFocusWidget(context, focus_anchor) == XUI_OK);
			break;
		case MENU_FOCUS_CONTROL:
			CHECK(xuiSetFocusWidget(context, focus_control) == XUI_OK);
			break;
		case MENU_FOCUS_CONTEXT:
			CHECK(xuiMenuOpenAt(focus_context_menu, focus_anchor, 75, 55) == XUI_OK);
			break;
		case MENU_FOCUS_BAR:
			CHECK(xuiMenuSetItems(replacement_menu, focus_items, 3) == XUI_OK);
			CHECK(xuiMenuBarOpenItem(bar, 0) == XUI_OK);
			break;
		case MENU_FOCUS_OPEN_AGAIN:
			CHECK(xuiMenuBarOpenItem(bar, 0) == XUI_OK);
			break;
		case MENU_FOCUS_KEY:
			CHECK(xuiInputKeyDown(context, (int)lp, 0) == XUI_OK);
			CHECK(xuiInputKeyUp(context, (int)lp, 0) == XUI_OK);
			CHECK(xuiDispatchPendingEvents(context) == XUI_OK);
			break;
		case MENU_REVEAL_AT: case MENU_REVEAL_OWNER: case MENU_REVEAL_BAR: case MENU_REVEAL_DISABLED: {
			xui_menu_item_t items[MENU_REVEAL_COUNT];
			const int disabled = wp == MENU_REVEAL_DISABLED;
			reveal_menu = wp == MENU_REVEAL_BAR ? replacement_menu : focus_context_menu;
			for (int j = 0; j < MENU_REVEAL_COUNT; ++j)
				items[j] = (xui_menu_item_t){.iType = XUI_MENU_ITEM_NORMAL, .sText = "Skipped command"};
			items[MENU_REVEAL_INDEX].sText = "Reveal target";
			items[MENU_REVEAL_INDEX + 1].sText = "Reveal final";
			if (!disabled) items[MENU_REVEAL_INDEX].iState = items[MENU_REVEAL_INDEX + 1].iState = XUI_MENU_ITEM_ENABLED;
			CHECK(xuiMenuSetItems(reveal_menu, items, MENU_REVEAL_COUNT) == XUI_OK);
			CHECK(xuiPopupSetMaxSize(xuiMenuGetPopupWidget(reveal_menu), 0, 90) == XUI_OK);
			CHECK(xuiSetFocusWidget(context, focus_anchor) == XUI_OK);
			if (wp == MENU_REVEAL_BAR) CHECK(xuiMenuBarOpenItem(bar, 0) == XUI_OK);
			else if (wp == MENU_REVEAL_OWNER) CHECK(xuiMenuOpenForOwner(reveal_menu, focus_anchor) == XUI_OK);
			else CHECK(xuiMenuOpenAt(reveal_menu, focus_anchor, 75, 55) == XUI_OK);
			break;
		}
		case MENU_REVEAL_SCROLL_TOP:
			CHECK(xuiPopupSetScroll(xuiMenuGetPopupWidget(reveal_menu), 0, 0) == XUI_OK);
			break;
		case MENU_REVEAL_REOPEN:
			CHECK(xuiMenuOpenAt(reveal_menu, focus_anchor, 75, 55) == XUI_OK);
			break;
		case MENU_REVEAL_CLOSE:
			CHECK(xuiMenuClose(reveal_menu) == XUI_OK);
			reveal_menu = NULL;
			break;
		case MENU_SHORTCUT_OPEN: {
			const xui_menu_item_t items[] = {
				{.sText = "Shortcut ready", .sShortcut = "Ctrl+K", .iType = XUI_MENU_ITEM_NORMAL,
					.iValue = 78, .iState = XUI_MENU_ITEM_ENABLED},
				{.sText = "Shortcut annotation", .sShortcut = "Touch gesture", .iType = XUI_MENU_ITEM_NORMAL,
					.iState = XUI_MENU_ITEM_ENABLED},
				{.sText = "Shortcut disabled", .sShortcut = "F5", .iType = XUI_MENU_ITEM_NORMAL},
				{.sText = "Shortcut absent", .iType = XUI_MENU_ITEM_NORMAL, .iState = XUI_MENU_ITEM_ENABLED}
			};
			shortcut_value = 0;
			CHECK(xuiMenuSetItems(focus_context_menu, items, 4) == XUI_OK);
			CHECK(xuiMenuSetSelect(focus_context_menu, on_shortcut_select, NULL) == XUI_OK);
			CHECK(xuiMenuOpenAt(focus_context_menu, focus_anchor, 65, 55) == XUI_OK);
			break;
		}
		case MENU_SHORTCUT_KEY:
			CHECK(xuiInputKeyDown(context, 'K', XUI_MOD_CTRL) == XUI_OK);
			CHECK(xuiInputKeyUp(context, 'K', XUI_MOD_CTRL) == XUI_OK);
			CHECK(xuiDispatchPendingEvents(context) == XUI_OK);
			break;
		default: CHECK(0);
		}
		CHECK(xuiLayout(context) == XUI_OK);
		if (wp >= EVENT_PROBE_READY) CHECK(xuiUpdate(context, 0.0f) == XUI_OK);
		return 1;
	}
	if (message == READ_STATE) {
		switch (wp) {
		case CALLS: return calls;
		case VALUE: return value;
		case INDEX: return index;
		case HOVER: return xuiMenuBarGetHoverIndex(bar);
		case ORIGINAL_OPEN: return xuiMenuIsOpen(original_menu);
		case REPLACEMENT_OPEN: return xuiMenuIsOpen(replacement_menu);
		case BAR_FOCUSED: return xuiGetFocusWidget(context) == bar;
		case MENU_SHORTCUT_VALUE: return shortcut_value;
		case MENU_REVEAL_STATE: {
			xui_scroll_model_t scroll = {.iSize = sizeof(scroll)};
			const int hover = xuiMenuGetHoverIndex(reveal_menu);
			CHECK(xuiMenuIsOpen(reveal_menu));
			CHECK(xuiPopupGetScrollSnapshot(xuiMenuGetPopupWidget(reveal_menu), &scroll) == XUI_OK);
			const xui_rect_t row = xuiMenuGetItemRect(reveal_menu, MENU_REVEAL_INDEX);
			CHECK(row.fY > scroll.tViewportRect.fH && row.fH > 0 && scroll.tViewportRect.fH >= row.fH);
			if (hover < 0) return scroll.fScrollY == 0 ? 2 : -1;
			CHECK(hover == MENU_REVEAL_INDEX);
			return row.fY >= scroll.fScrollY && row.fY + row.fH <= scroll.fScrollY + scroll.tViewportRect.fH;
		}
		}
	}
	return DefWindowProcW(window, message, wp, lp);
}

static IUIAutomationCondition* name_condition(IUIAutomation* client, const wchar_t* name)
{
	IUIAutomationCondition* condition = NULL;
	VARIANT property = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
	CHECK(property.bstrVal != NULL);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, property, &condition));
	VariantClear(&property);
	return condition;
}

static IUIAutomationElement* find_optional(IUIAutomation* client, IUIAutomationElement* parent,
	const wchar_t* name, enum TreeScope scope)
{
	IUIAutomationCondition* condition = name_condition(client, name);
	IUIAutomationElement* result = NULL;
	HR(IUIAutomationElement_FindFirst(parent, scope, condition, &result));
	IUIAutomationCondition_Release(condition);
	return result;
}

static IUIAutomationElement* find(IUIAutomation* client, IUIAutomationElement* parent,
	const wchar_t* name, enum TreeScope scope)
{
	IUIAutomationElement* result = find_optional(client, parent, name, scope);
	CHECK(result != NULL);
	return result;
}

static int control_type(IUIAutomationElement* element)
{
	CONTROLTYPEID type;
	HR(IUIAutomationElement_get_CurrentControlType(element, &type));
	return type;
}

typedef struct property_sink_t {
	IUIAutomationPropertyChangedEventHandler handler;
	LONG refs, armed, drained, disabled, enabled, sibling, bad_payload;
	LONG options_expanded, options_collapsed, tools_expanded, tools_collapsed, unexpected_sender;
} property_sink_t;

static ULONG STDMETHODCALLTYPE sink_addref(IUIAutomationPropertyChangedEventHandler* p)
{ return (ULONG)InterlockedIncrement(&((property_sink_t*)p)->refs); }

static ULONG STDMETHODCALLTYPE sink_release(IUIAutomationPropertyChangedEventHandler* p)
{ return (ULONG)InterlockedDecrement(&((property_sink_t*)p)->refs); }

static HRESULT STDMETHODCALLTYPE sink_query(IUIAutomationPropertyChangedEventHandler* p, REFIID iid, void** out)
{
	if (!out) return E_POINTER;
	*out = NULL;
	if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationPropertyChangedEventHandler)) return E_NOINTERFACE;
	*out = p;
	sink_addref(p);
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_property(IUIAutomationPropertyChangedEventHandler* p,
	IUIAutomationElement* sender, PROPERTYID property, VARIANT value)
{
	property_sink_t* sink = (property_sink_t*)p;
	BSTR name = NULL;
	if (property == UIA_NamePropertyId && value.vt == VT_BSTR && value.bstrVal) {
		if (!wcscmp(value.bstrVal, L"MenuBar events armed")) InterlockedIncrement(&sink->armed);
		if (!wcscmp(value.bstrVal, L"MenuBar events drained")) InterlockedIncrement(&sink->drained);
	} else if (property == UIA_ExpandCollapseExpandCollapseStatePropertyId) {
		if (FAILED(IUIAutomationElement_get_CachedName(sender, &name)) || !name) {
			InterlockedIncrement(&sink->unexpected_sender);
		} else if (value.vt != VT_I4 || (value.lVal != ExpandCollapseState_Expanded &&
			value.lVal != ExpandCollapseState_Collapsed)) {
			InterlockedIncrement(&sink->bad_payload);
		} else if (!wcscmp(name, L"Options")) {
			InterlockedIncrement(value.lVal == ExpandCollapseState_Expanded ? &sink->options_expanded : &sink->options_collapsed);
		} else if (!wcscmp(name, L"Tools")) {
			InterlockedIncrement(value.lVal == ExpandCollapseState_Expanded ? &sink->tools_expanded : &sink->tools_collapsed);
		} else InterlockedIncrement(&sink->unexpected_sender);
	} else if (property == UIA_IsEnabledPropertyId &&
		SUCCEEDED(IUIAutomationElement_get_CachedName(sender, &name)) && name) {
		if (!wcscmp(name, L"Export")) {
			if (value.vt != VT_BOOL) InterlockedIncrement(&sink->bad_payload);
			else InterlockedIncrement(value.boolVal == VARIANT_TRUE ? &sink->enabled : &sink->disabled);
		} else if (!wcscmp(name, L"Help & Support")) InterlockedIncrement(&sink->sibling);
	}
	SysFreeString(name);
	return S_OK;
}

static IUIAutomationPropertyChangedEventHandlerVtbl sink_vtbl = {sink_query, sink_addref, sink_release, on_property};
static property_sink_t enable_events = {.handler = {&sink_vtbl}, .refs = 1};
static property_sink_t expand_events = {.handler = {&sink_vtbl}, .refs = 1};

typedef struct menu_event_sink_t {
	IUIAutomationEventHandler handler;
	LONG refs, original_open, original_close, replacement_open, replacement_close, bad;
	LONG context_open, context_close, child_open, child_close, cascades_closed, context_order, child_order;
	LONG mode_event_count, mode_bad_sender, mode_events[24];
} menu_event_sink_t;

static ULONG STDMETHODCALLTYPE menu_events_addref(IUIAutomationEventHandler* p)
{ return (ULONG)InterlockedIncrement(&((menu_event_sink_t*)p)->refs); }

static ULONG STDMETHODCALLTYPE menu_events_release(IUIAutomationEventHandler* p)
{ return (ULONG)InterlockedDecrement(&((menu_event_sink_t*)p)->refs); }

static HRESULT STDMETHODCALLTYPE menu_events_query(IUIAutomationEventHandler* p, REFIID iid, void** out)
{
	if (!out) return E_POINTER;
	*out = NULL;
	if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationEventHandler)) return E_NOINTERFACE;
	*out = p;
	menu_events_addref(p);
	return S_OK;
}

static void record_mode_event(menu_event_sink_t* sink, LONG event)
{
	const LONG index = InterlockedIncrement(&sink->mode_event_count) - 1;
	if (index < (LONG)(sizeof(sink->mode_events) / sizeof(sink->mode_events[0])))
		InterlockedExchange(&sink->mode_events[index], event);
}

static HRESULT STDMETHODCALLTYPE on_menu_event(IUIAutomationEventHandler* p, IUIAutomationElement* sender, EVENTID id)
{
	menu_event_sink_t* sink = (menu_event_sink_t*)p;
	BSTR name = NULL;
	CONTROLTYPEID role = 0;
	BOOL offscreen = FALSE;
	const BOOL opening = id == UIA_MenuOpenedEventId;
	if (id == UIA_MenuModeStartEventId || id == UIA_MenuModeEndEventId) {
		if (FAILED(IUIAutomationElement_get_CachedControlType(sender, &role)) || role != UIA_PaneControlTypeId ||
		    FAILED(IUIAutomationElement_get_CachedName(sender, &name)) || !name || wcscmp(name, L"XUI"))
			InterlockedIncrement(&sink->mode_bad_sender);
		SysFreeString(name);
		record_mode_event(sink, id == UIA_MenuModeStartEventId ? 'S' : 'E');
		return S_OK;
	}
	if ((opening || id == UIA_MenuClosedEventId) &&
	    SUCCEEDED(IUIAutomationElement_get_CachedName(sender, &name)) && name &&
	    SUCCEEDED(IUIAutomationElement_get_CachedControlType(sender, &role)) && role == UIA_MenuControlTypeId &&
	    (opening || (SUCCEEDED(IUIAutomationElement_get_CachedIsOffscreen(sender, &offscreen)) && offscreen))) {
		if (!wcscmp(name, L"Original popup")) {
			record_mode_event(sink, opening ? 'O' : 'C');
			InterlockedIncrement(opening ? &sink->original_open : &sink->original_close);
		} else if (!wcscmp(name, L"Replacement popup")) {
			record_mode_event(sink, opening ? 'o' : 'c');
			InterlockedIncrement(opening ? &sink->replacement_open : &sink->replacement_close);
		} else if (!wcscmp(name, L"Context popup")) {
			if (opening) InterlockedIncrement(&sink->context_open);
			else {
				InterlockedExchange(&sink->context_order, InterlockedIncrement(&sink->cascades_closed));
				InterlockedIncrement(&sink->context_close);
			}
		} else if (!wcscmp(name, L"Nested popup")) {
			if (opening) InterlockedIncrement(&sink->child_open);
			else {
				InterlockedExchange(&sink->child_order, InterlockedIncrement(&sink->cascades_closed));
				InterlockedIncrement(&sink->child_close);
			}
		} else InterlockedIncrement(&sink->bad);
	} else InterlockedIncrement(&sink->bad);
	SysFreeString(name);
	return S_OK;
}

static IUIAutomationEventHandlerVtbl menu_events_vtbl = {
	menu_events_query, menu_events_addref, menu_events_release, on_menu_event
};
static menu_event_sink_t menu_events = {.handler = {&menu_events_vtbl}, .refs = 1};

static LONG event_count(LONG* counter)
{ return InterlockedCompareExchange(counter, 0, 0); }

static int wait_for_count(LONG* counter, LONG count, DWORD timeout_ms)
{
	DWORD started = GetTickCount();
	while (event_count(counter) < count && GetTickCount() - started < timeout_ms) Sleep(10);
	return event_count(counter) >= count;
}

static int wait_for_event(LONG* counter, DWORD timeout_ms)
{ return wait_for_count(counter, 1, timeout_ms); }

static int check_enabled_events(HWND window, IUIAutomation* client, IUIAutomationElement* bar_element,
	IUIAutomationElement* title)
{
	PROPERTYID props[] = {UIA_IsEnabledPropertyId, UIA_NamePropertyId};
	IUIAutomationCacheRequest* cache = NULL;
	BOOL enabled;
	HR(IUIAutomation_CreateCacheRequest(client, &cache));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_NamePropertyId));
	HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client, bar_element, TreeScope_Subtree,
		cache, &enable_events.handler, props, (int)(sizeof(props) / sizeof(props[0]))));
	CHECK(SendMessageW(window, MUTATE, EVENT_PROBE_READY, 0) == 1);
	CHECK(wait_for_event(&enable_events.armed, 3000));
	CHECK(SendMessageW(window, MUTATE, EVENT_PROBE_DISABLE, 0) == 1);
	HR(IUIAutomationElement_get_CurrentIsEnabled(title, &enabled));
	CHECK(!enabled);
	(void)wait_for_event(&enable_events.disabled, 1500);
	CHECK(SendMessageW(window, MUTATE, EVENT_PROBE_RESTORE, 0) == 1);
	HR(IUIAutomationElement_get_CurrentIsEnabled(title, &enabled));
	CHECK(enabled);
	(void)wait_for_event(&enable_events.enabled, 1500);
	CHECK(SendMessageW(window, MUTATE, EVENT_PROBE_NOOP, 0) == 1);
	CHECK(wait_for_event(&enable_events.drained, 3000));
	HR(IUIAutomation_RemovePropertyChangedEventHandler(client, bar_element, &enable_events.handler));
	IUIAutomationCacheRequest_Release(cache);
	const LONG disabled = event_count(&enable_events.disabled), restored = event_count(&enable_events.enabled);
	const LONG sibling = event_count(&enable_events.sibling), bad_payload = event_count(&enable_events.bad_payload);
	printf("MenuBar UIA title events: disabled=%ld enabled=%ld sibling=%ld bad_payload=%ld\n",
		disabled, restored, sibling, bad_payload);
	return disabled == 1 && restored == 1 && sibling == 0 && bad_payload == 0 ? 0 : ENABLE_EVENT_MISMATCH;
}

typedef struct geometry_sink_t {
	IUIAutomationPropertyChangedEventHandler handler;
	LONG refs, bounds, offscreen, bad;
	double rect[4];
	LONG hidden;
} geometry_sink_t;

static ULONG STDMETHODCALLTYPE geometry_addref(IUIAutomationPropertyChangedEventHandler* p)
{ return (ULONG)InterlockedIncrement(&((geometry_sink_t*)p)->refs); }

static ULONG STDMETHODCALLTYPE geometry_release(IUIAutomationPropertyChangedEventHandler* p)
{ return (ULONG)InterlockedDecrement(&((geometry_sink_t*)p)->refs); }

static HRESULT STDMETHODCALLTYPE geometry_query(IUIAutomationPropertyChangedEventHandler* p, REFIID iid, void** out)
{
	if (!out) return E_POINTER;
	*out = NULL;
	if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationPropertyChangedEventHandler)) return E_NOINTERFACE;
	*out = p;
	geometry_addref(p);
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_geometry(IUIAutomationPropertyChangedEventHandler* p,
	IUIAutomationElement* sender, PROPERTYID property, VARIANT value)
{
	geometry_sink_t* sink = (geometry_sink_t*)p;
	(void)sender;
	if (property == UIA_BoundingRectanglePropertyId) {
		LONG first = -1, last = -1;
		if (value.vt != (VT_ARRAY | VT_R8) || !value.parray || SafeArrayGetDim(value.parray) != 1 ||
		    FAILED(SafeArrayGetLBound(value.parray, 1, &first)) || FAILED(SafeArrayGetUBound(value.parray, 1, &last)) ||
		    first != 0 || last != 3) InterlockedIncrement(&sink->bad);
		else for (LONG i = 0; i < 4; ++i)
			if (FAILED(SafeArrayGetElement(value.parray, &i, &sink->rect[i]))) InterlockedIncrement(&sink->bad);
		InterlockedIncrement(&sink->bounds);
	} else if (property == UIA_IsOffscreenPropertyId) {
		if (value.vt != VT_BOOL) InterlockedIncrement(&sink->bad);
		else InterlockedExchange(&sink->hidden, value.boolVal == VARIANT_TRUE);
		InterlockedIncrement(&sink->offscreen);
	}
	return S_OK;
}

static IUIAutomationPropertyChangedEventHandlerVtbl geometry_vtbl = {
	geometry_query, geometry_addref, geometry_release, on_geometry
};
static geometry_sink_t bar_geometry = {.handler = {&geometry_vtbl}, .refs = 1};
static geometry_sink_t title_geometry = {.handler = {&geometry_vtbl}, .refs = 1};
static geometry_sink_t popup_geometry = {.handler = {&geometry_vtbl}, .refs = 1};
static geometry_sink_t row_geometry = {.handler = {&geometry_vtbl}, .refs = 1};
static geometry_sink_t scroll_geometry = {.handler = {&geometry_vtbl}, .refs = 1};

static RECT watch_geometry(IUIAutomation* client, IUIAutomationElement* element, geometry_sink_t* sink)
{
	PROPERTYID ids[] = {UIA_BoundingRectanglePropertyId, UIA_IsOffscreenPropertyId};
	RECT rect;
	BOOL hidden;
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(element, &rect));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(element, &hidden));
	CHECK(rect.right > rect.left && rect.bottom > rect.top && !hidden);
	HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client, element, TreeScope_Element,
		NULL, &sink->handler, ids, (int)(sizeof(ids) / sizeof(ids[0]))));
	return rect;
}

static int geometry_matches(geometry_sink_t* sink, LONG bounds, LONG offscreen, BOOL hidden, RECT rect)
{
	return wait_for_count(&sink->bounds, bounds, 1500) &&
		(!offscreen || wait_for_count(&sink->offscreen, offscreen, 1500)) &&
		event_count(&sink->bounds) == bounds && event_count(&sink->offscreen) == offscreen && !event_count(&sink->bad) &&
		(!offscreen || event_count(&sink->hidden) == hidden) &&
		sink->rect[0] == (double)rect.left && sink->rect[1] == (double)rect.top &&
		sink->rect[2] == (double)(rect.right - rect.left) && sink->rect[3] == (double)(rect.bottom - rect.top);
}

static int check_geometry_events(HWND window, IUIAutomation* client, IUIAutomationElement* menubar, IUIAutomationElement* title)
{
	RECT rect, moved_bar = watch_geometry(client, menubar, &bar_geometry);
	RECT moved_title = watch_geometry(client, title, &title_geometry);
	OffsetRect(&moved_bar, 9, 7);
	OffsetRect(&moved_title, 9, 7);
	CHECK(SendMessageW(window, MUTATE, GEOMETRY_MOVE, 0) == 1);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(menubar, &rect));
	CHECK(EqualRect(&rect, &moved_bar));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(title, &rect));
	CHECK(EqualRect(&rect, &moved_title));
	int moved = geometry_matches(&bar_geometry, 1, 0, FALSE, moved_bar) & geometry_matches(&title_geometry, 1, 0, FALSE, moved_title);
	CHECK(SendMessageW(window, MUTATE, GEOMETRY_CLIP, 0) == 1);
	BOOL offscreen = FALSE;
	HR(IUIAutomationElement_get_CurrentIsOffscreen(menubar, &offscreen));
	CHECK(offscreen);
	int clipped = geometry_matches(&bar_geometry, 2, 1, TRUE, (RECT){0}) & geometry_matches(&title_geometry, 2, 1, TRUE, (RECT){0});
	CHECK(SendMessageW(window, MUTATE, GEOMETRY_RESTORE, 0) == 1);
	int restored = geometry_matches(&bar_geometry, 3, 2, FALSE, moved_bar) & geometry_matches(&title_geometry, 3, 2, FALSE, moved_title);
	CHECK(SendMessageW(window, MUTATE, GEOMETRY_RESTORE, 0) == 1);
	Sleep(50);
	int noop = event_count(&bar_geometry.bounds) == 3 && event_count(&title_geometry.bounds) == 3 &&
		event_count(&bar_geometry.offscreen) == 2 && event_count(&title_geometry.offscreen) == 2;
	HR(IUIAutomation_RemovePropertyChangedEventHandler(client, menubar, &bar_geometry.handler));
	HR(IUIAutomation_RemovePropertyChangedEventHandler(client, title, &title_geometry.handler));
	CHECK(SendMessageW(window, MUTATE, GEOMETRY_OPEN, 0) == 1);
	IUIAutomationElement* popup = find(client, title, L"Replacement popup", TreeScope_Children);
	IUIAutomationElement* row = find(client, popup, L"Example command", TreeScope_Children);
	RECT moved_popup = watch_geometry(client, popup, &popup_geometry);
	RECT moved_row = watch_geometry(client, row, &row_geometry);
	OffsetRect(&moved_popup, 19, 11);
	OffsetRect(&moved_row, 19, 11);
	CHECK(SendMessageW(window, MUTATE, GEOMETRY_MOVE_HWND, 0) == 1);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(popup, &rect));
	CHECK(EqualRect(&rect, &moved_popup));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(row, &rect));
	CHECK(EqualRect(&rect, &moved_row));
	int host_move = geometry_matches(&popup_geometry, 1, 0, FALSE, moved_popup) & geometry_matches(&row_geometry, 1, 0, FALSE, moved_row);
	CHECK(SendMessageW(window, MUTATE, GEOMETRY_CLOSE, 0) == 1);
	int closed = geometry_matches(&popup_geometry, 2, 1, TRUE, (RECT){0}) & geometry_matches(&row_geometry, 2, 1, TRUE, (RECT){0});
	HR(IUIAutomation_RemovePropertyChangedEventHandler(client, popup, &popup_geometry.handler));
	HR(IUIAutomation_RemovePropertyChangedEventHandler(client, row, &row_geometry.handler));
	IUIAutomationElement_Release(row);
	IUIAutomationElement_Release(popup);
	printf("Menu UIA geometry: move=%d clip=%d restore=%d no-op=%d HWND-move=%d close=%d\n",
		moved, clipped, restored, noop, host_move, closed);
	return moved && clipped && restored && noop && host_move && closed ? 0 : GEOMETRY_EVENTS_MISMATCH;
}

enum focus_target {
	FOCUS_FIRST, FOCUS_LAST, FOCUS_ANCHOR, FOCUS_CONTROL, FOCUS_TITLE_NODE, FOCUS_BAR_NODE,
	FOCUS_DISABLED, FOCUS_POPUP, FOCUS_UNEXPECTED, FOCUS_TARGET_COUNT
};

static const char* const focus_labels[] = {
	"first", "last", "anchor", "control", "title", "bar", "disabled", "popup", "unexpected"
};

typedef struct menu_focus_sink_t {
	IUIAutomationFocusChangedEventHandler handler;
	LONG refs, counts[FOCUS_TARGET_COUNT];
	DWORD provider_pid;
} menu_focus_sink_t;

static ULONG STDMETHODCALLTYPE menu_focus_addref(IUIAutomationFocusChangedEventHandler* p)
{ return (ULONG)InterlockedIncrement(&((menu_focus_sink_t*)p)->refs); }
static ULONG STDMETHODCALLTYPE menu_focus_release(IUIAutomationFocusChangedEventHandler* p)
{ return (ULONG)InterlockedDecrement(&((menu_focus_sink_t*)p)->refs); }

static HRESULT STDMETHODCALLTYPE menu_focus_query(IUIAutomationFocusChangedEventHandler* p, REFIID iid, void** out)
{
	if (!out) return E_POINTER;
	*out = NULL;
	if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationFocusChangedEventHandler))
		return E_NOINTERFACE;
	*out = p;
	menu_focus_addref(p);
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_menu_focus(IUIAutomationFocusChangedEventHandler* p, IUIAutomationElement* sender)
{
	menu_focus_sink_t* sink = (menu_focus_sink_t*)p;
	int pid;
	if (FAILED(IUIAutomationElement_get_CachedProcessId(sender, &pid)) || (DWORD)pid != sink->provider_pid)
		return S_OK;

	BSTR name = NULL;
	enum focus_target target = FOCUS_UNEXPECTED;
	(void)IUIAutomationElement_get_CachedName(sender, &name);
	if (name) {
		if (!wcscmp(name, L"Focus first")) target = FOCUS_FIRST;
		else if (!wcscmp(name, L"Focus last")) target = FOCUS_LAST;
		else if (!wcscmp(name, L"Focus disabled")) target = FOCUS_DISABLED;
		else if (!wcscmp(name, L"Focus return target")) target = FOCUS_ANCHOR;
		else if (!wcscmp(name, L"Focus delivery control")) target = FOCUS_CONTROL;
		else if (!wcscmp(name, L"Export") || !wcscmp(name, L"Options")) target = FOCUS_TITLE_NODE;
		else if (!wcscmp(name, L"MenuBar identity probe") || !wcscmp(name, L"MenuBar events drained"))
			target = FOCUS_BAR_NODE;
		else if (!wcscmp(name, L"Focus popup") || !wcscmp(name, L"Replacement popup"))
			target = FOCUS_POPUP;
	}
	InterlockedIncrement(&sink->counts[target]);
	SysFreeString(name);
	return S_OK;
}

static IUIAutomationFocusChangedEventHandlerVtbl menu_focus_vtbl = {
	menu_focus_query, menu_focus_addref, menu_focus_release, on_menu_focus
};
static menu_focus_sink_t menu_focus_events = {.handler = {&menu_focus_vtbl}, .refs = 1};

static BOOL has_focus(IUIAutomationElement* element)
{
	BOOL focused;
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(element, &focused));
	return focused;
}

static int focus_events_match(LONG* expected, enum focus_target target)
{
	menu_focus_sink_t* sink = &menu_focus_events;
	if (target != FOCUS_TARGET_COUNT) {
		++expected[target];
		(void)wait_for_count(&sink->counts[target], expected[target], 1200);
	}
	/* Delivery is asynchronous even though each mutation flushes XUI before returning. */
	Sleep(100);
	int match = 1;
	for (int i = 0; i < FOCUS_TARGET_COUNT; ++i) {
		const LONG actual = event_count(&sink->counts[i]);
		if (actual != expected[i]) {
			printf(" %s=%ld (expected %ld)", focus_labels[i], actual, expected[i]);
			match = 0;
		}
	}
	return match;
}

static int check_focus_step(const char* group, const char* step, int state, LONG* expected, enum focus_target target)
{
	printf("Menu UIA focus %s %s: state=%d;", group, step, state);
	const int events = expected ? focus_events_match(expected, target) : 0;
	printf(" events=%s\n", !expected ? "not verified" : !events ? "mismatch" :
		target == FOCUS_TARGET_COUNT ? "none" : focus_labels[target]);
	return (state ? 0 : MENU_FOCUS_STATE_MISMATCH) |
		(expected && !events ? MENU_FOCUS_EVENT_MISMATCH : 0);
}

static int check_menu_focus(HWND window, IUIAutomation* client, IUIAutomationElement* host,
	IUIAutomationElement* menubar, IUIAutomationElement* title, IUIAutomationElement* restore,
	int from_bar, LONG* expected)
{
	const char* group = from_bar ? "bar popup" : "context popup";
	CHECK(SendMessageW(window, MUTATE, from_bar ? MENU_FOCUS_BAR : MENU_FOCUS_CONTEXT, 0) == 1);
	const wchar_t* popup_name = from_bar ? L"Replacement popup" : L"Focus popup";
	IUIAutomationElement* popup = find(client, host, popup_name, TreeScope_Descendants);
	IUIAutomationElement* first = find(client, popup, L"Focus first", TreeScope_Children);
	IUIAutomationElement* last = find(client, popup, L"Focus last", TreeScope_Children);
	IUIAutomationElement* disabled = find(client, popup, L"Focus disabled", TreeScope_Children);
	int result = check_focus_step(group, "open", has_focus(first) && !has_focus(last) &&
		!has_focus(popup) && !has_focus(disabled) && !has_focus(menubar) && !has_focus(title) && !has_focus(restore),
		expected, FOCUS_FIRST);

	CHECK(SendMessageW(window, MUTATE, MENU_FOCUS_KEY, XUI_KEY_DOWN) == 1);
	result |= check_focus_step(group, "Down skips disabled", has_focus(last) && !has_focus(first) &&
		!has_focus(disabled), expected, FOCUS_LAST);

	if (from_bar) {
		CHECK(SendMessageW(window, MUTATE, MENU_FOCUS_OPEN_AGAIN, 0) == 1);
		result |= check_focus_step(group, "open again", has_focus(last) && !has_focus(first),
			expected, FOCUS_TARGET_COUNT);
	}

	CHECK(SendMessageW(window, MUTATE, MENU_FOCUS_KEY, XUI_KEY_UP) == 1);
	result |= check_focus_step(group, "Up skips disabled", has_focus(first) && !has_focus(last) &&
		!has_focus(disabled), expected, FOCUS_FIRST);

	CHECK(SendMessageW(window, MUTATE, MENU_FOCUS_KEY, XUI_KEY_HOME) == 1);
	result |= check_focus_step(group, "Home at first", has_focus(first) && !has_focus(last),
		expected, FOCUS_TARGET_COUNT);

	CHECK(SendMessageW(window, MUTATE, MENU_FOCUS_KEY, XUI_KEY_ESCAPE) == 1);
	IUIAutomationElement* remaining = find_optional(client, host, popup_name, TreeScope_Descendants);
	result |= check_focus_step(group, "Escape", !remaining && has_focus(restore) &&
		!has_focus(menubar) && !has_focus(title), expected, FOCUS_ANCHOR);
	if (remaining) IUIAutomationElement_Release(remaining);

	IUIAutomationElement_Release(disabled);
	IUIAutomationElement_Release(last);
	IUIAutomationElement_Release(first);
	IUIAutomationElement_Release(popup);
	return result;
}

static int check_title_focus(HWND window, IUIAutomationElement* menubar,
	IUIAutomationElement* title, IUIAutomationElement* restore, LONG* expected)
{
	CHECK(SendMessageW(window, FOCUS_TITLE, 0, 0) == 1);
	int result = check_focus_step("title", "focus action", has_focus(title) && !has_focus(menubar) &&
		!has_focus(restore), expected, FOCUS_TITLE_NODE);
	CHECK(SendMessageW(window, FOCUS_TITLE, 0, 0) == 1);
	result |= check_focus_step("title", "repeat focus action", has_focus(title) && !has_focus(menubar),
		expected, FOCUS_TARGET_COUNT);
	CHECK(SendMessageW(window, FOCUS_TITLE, 1, 0) == 1);
	result |= check_focus_step("title", "clear highlight", has_focus(menubar) && !has_focus(title),
		expected, FOCUS_BAR_NODE);
	CHECK(SendMessageW(window, FOCUS_TITLE, 1, 0) == 1);
	result |= check_focus_step("title", "clear again", has_focus(menubar) && !has_focus(title),
		expected, FOCUS_TARGET_COUNT);
	return result;
}

static int check_focus_events(HWND window, IUIAutomation* client, IUIAutomationElement* host,
	IUIAutomationElement* menubar, IUIAutomationElement* title)
{
	IUIAutomationCacheRequest* request = NULL;
	IUIAutomationElement* restore = find(client, host, L"Focus return target", TreeScope_Descendants);
	IUIAutomationElement* control = find(client, host, L"Focus delivery control", TreeScope_Descendants);
	LONG expected[FOCUS_TARGET_COUNT] = {0};
	menu_focus_sink_t* sink = &menu_focus_events;
	CHECK(GetWindowThreadProcessId(window, &sink->provider_pid) && sink->provider_pid);
	CHECK(SendMessageW(window, MUTATE, MENU_FOCUS_CONTROL, 0) == 1 && has_focus(control));
	HR(IUIAutomation_CreateCacheRequest(client, &request));
	HR(IUIAutomationCacheRequest_AddProperty(request, UIA_NamePropertyId));
	HR(IUIAutomationCacheRequest_AddProperty(request, UIA_ProcessIdPropertyId));
	puts("Menu UIA focus: registering system-wide handler");
	const DWORD started = GetTickCount();
	const HRESULT registration = IUIAutomation_AddFocusChangedEventHandler(client, request, &sink->handler);
	printf("Menu UIA focus: registration HRESULT=%08lx in %lu ms\n",
		(unsigned long)registration, GetTickCount() - started);
	CHECK(SendMessageW(window, MUTATE, MENU_FOCUS_ANCHOR, 0) == 1 && has_focus(restore));
	printf("Menu UIA focus control before MenuBar checks:");
	const int ready = SUCCEEDED(registration) && focus_events_match(expected, FOCUS_ANCHOR);
	printf(" delivery=%s\n", ready ? "observed" : "not verified");
	LONG* counts = ready ? expected : NULL;
	int result = ready ? 0 : MENU_FOCUS_DELIVERY_UNAVAILABLE;
	result |= check_menu_focus(window, client, host, menubar, title, restore, 0, counts);
	result |= check_menu_focus(window, client, host, menubar, title, restore, 1, counts);
	result |= check_title_focus(window, menubar, title, restore, counts);

	CHECK(SendMessageW(window, MUTATE, MENU_FOCUS_CONTROL, 0) == 1 && has_focus(control));
	if (ready) {
		printf("Menu UIA focus control after MenuBar checks:");
		const int delivered = focus_events_match(expected, FOCUS_CONTROL);
		printf(" delivery=%s\n", event_count(&sink->counts[FOCUS_CONTROL]) ? "observed" : "not verified");
		if (!event_count(&sink->counts[FOCUS_CONTROL])) result |= MENU_FOCUS_DELIVERY_UNAVAILABLE;
		else if (!delivered) result |= MENU_FOCUS_EVENT_MISMATCH;
	}
	if (SUCCEEDED(registration)) HR(IUIAutomation_RemoveFocusChangedEventHandler(client, &sink->handler));
	IUIAutomationCacheRequest_Release(request);
	IUIAutomationElement_Release(control);
	IUIAutomationElement_Release(restore);
	return result;
}

static int check_access_key(IUIAutomationElement* element, const char* label, const wchar_t* expected)
{
	BSTR key = NULL;
	HR(IUIAutomationElement_get_CurrentAccessKey(element, &key));
	const wchar_t* actual = key ? key : L"";
	const BOOL matches = wcscmp(actual, expected) == 0;
	printf("MenuBar UIA: %s AccessKey=\"%ls\" (expected \"%ls\")\n", label, actual, expected);
	SysFreeString(key);
	return matches ? 0 : ACCESS_KEY_MISMATCH;
}

static void check_retired_access_key(IUIAutomationElement* element)
{
	BSTR key = NULL;
	HRESULT hr = IUIAutomationElement_get_CurrentAccessKey(element, &key);
	SysFreeString(key);
	CHECK(hr == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
}

static BOOL same_element(IUIAutomation* client, IUIAutomationElement* a, IUIAutomationElement* b)
{
	BOOL same;
	HR(IUIAutomation_CompareElements(client, a, b, &same));
	return same;
}

static int current_geometry_matches(IUIAutomationElement* element, BOOL hidden, RECT expected)
{
	RECT bounds;
	BOOL offscreen;
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(element, &bounds));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(element, &offscreen));
	const int matches = offscreen == hidden && EqualRect(&bounds, &expected);
	if (!matches)
		printf("MenuBar UIA bounds: width=%ld offscreen=%d (expected width=%ld offscreen=%d)\n",
			bounds.right - bounds.left, !!offscreen, expected.right - expected.left, !!hidden);
	return matches;
}

static IUIAutomationElement* raw_parent(IUIAutomation* client, IUIAutomationElement* element)
{
	IUIAutomationTreeWalker* walker = NULL;
	IUIAutomationElement* parent = NULL;
	HR(IUIAutomation_get_RawViewWalker(client, &walker));
	HR(IUIAutomationTreeWalker_GetParentElement(walker, element, &parent));
	CHECK(parent != NULL);
	IUIAutomationTreeWalker_Release(walker);
	return parent;
}

static int check_bar(HWND window, IUIAutomation* client, IUIAutomationElement* menubar,
	IUIAutomationElement* title)
{
	int type = control_type(menubar);
	POINT origin = {0, 0};
	RECT bar_rect, title_rect;
	BSTR help = NULL, bar_key = NULL, title_key = NULL;
	BOOL focusable, title_focusable, bar_control, bar_content, title_content;
	IUIAutomationElement* parent = raw_parent(client, title);
	IUIAutomationElement* content_parent = NULL;
	IUIAutomationElement* bar_parent = NULL;
	IUIAutomationTreeWalker* content_walker = NULL;
	CHECK(same_element(client, parent, menubar));
	IUIAutomationElement_Release(parent);
	bar_parent = raw_parent(client, menubar);
	HR(IUIAutomation_get_ContentViewWalker(client, &content_walker));
	HR(IUIAutomationTreeWalker_GetParentElement(content_walker, title, &content_parent));
	CHECK(content_parent != NULL);
	HR(IUIAutomationElement_get_CurrentIsControlElement(menubar, &bar_control));
	HR(IUIAutomationElement_get_CurrentIsContentElement(menubar, &bar_content));
	HR(IUIAutomationElement_get_CurrentIsContentElement(title, &title_content));
	int skipped_bar = same_element(client, content_parent, bar_parent);
	printf("MenuBar UIA content view: bar control=%d content=%d, title content=%d, skips bar=%d\n",
		!!bar_control, !!bar_content, !!title_content, skipped_bar);
	IUIAutomationElement_Release(content_parent);
	IUIAutomationElement_Release(bar_parent);
	IUIAutomationTreeWalker_Release(content_walker);
	CHECK(control_type(title) == UIA_MenuItemControlTypeId);
	CHECK(ClientToScreen(window, &origin));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(menubar, &bar_rect));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(title, &title_rect));
	CHECK(bar_rect.left == origin.x + BAR_X && bar_rect.top == origin.y + BAR_Y);
	CHECK(bar_rect.right - bar_rect.left == BAR_WIDTH && bar_rect.bottom - bar_rect.top == BAR_HEIGHT);
	CHECK(title_rect.left >= bar_rect.left && title_rect.right <= bar_rect.right && title_rect.right > title_rect.left);
	CHECK(title_rect.top >= bar_rect.top && title_rect.bottom <= bar_rect.bottom && title_rect.bottom > title_rect.top);
	HR(IUIAutomationElement_get_CurrentHelpText(menubar, &help));
	CHECK(help && wcscmp(help, L"MenuBar audit description") == 0);
	HR(IUIAutomationElement_get_CurrentAccessKey(menubar, &bar_key));
	HR(IUIAutomationElement_get_CurrentAccessKey(title, &title_key));
	HR(IUIAutomationElement_get_CurrentIsKeyboardFocusable(menubar, &focusable));
	HR(IUIAutomationElement_get_CurrentIsKeyboardFocusable(title, &title_focusable));
	printf("MenuBar UIA: root type=%d (expected %d); title type=%d; bounds and help text verified\n",
		type, UIA_MenuBarControlTypeId, UIA_MenuItemControlTypeId);
	printf("MenuBar UIA: access keys root=\"%ls\" title=\"%ls\"; keyboard focusable root=%d title=%d\n",
		bar_key ? bar_key : L"", title_key ? title_key : L"", !!focusable, !!title_focusable);
	CHECK(focusable && title_focusable);
	SysFreeString(title_key);
	SysFreeString(bar_key);
	SysFreeString(help);
	const int content_matches = bar_control && !bar_content && title_content && skipped_bar;
	return (type == UIA_MenuBarControlTypeId ? 0 : 4) | (content_matches ? 0 : CONTENT_VIEW_MISMATCH);
}

static int check_initial_reveal(HWND window, IUIAutomation* client, IUIAutomationElement* host, int watch_scroll)
{
	const UINT cases[] = {MENU_REVEAL_AT, MENU_REVEAL_OWNER, MENU_REVEAL_BAR, MENU_REVEAL_DISABLED};
	const char* names[] = {"point", "owner", "bar", "all disabled"};
	int result = 0;
	for (unsigned j = 0; j < sizeof(cases) / sizeof(cases[0]); ++j) {
		int disabled = cases[j] == MENU_REVEAL_DISABLED;
		BOOL offscreen, menu_content, row_content;
		CHECK(SendMessageW(window, MUTATE, cases[j], 0) == 1);
		const LRESULT local = SendMessageW(window, READ_STATE, MENU_REVEAL_STATE, 0);
		IUIAutomationElement* menu = find(client, host,
			cases[j] == MENU_REVEAL_BAR ? L"Replacement popup" : L"Focus popup", TreeScope_Descendants);
		IUIAutomationElement* row = find(client, menu, L"Reveal target", TreeScope_Children);
		HR(IUIAutomationElement_get_CurrentIsOffscreen(row, &offscreen));
		HR(IUIAutomationElement_get_CurrentIsContentElement(menu, &menu_content));
		HR(IUIAutomationElement_get_CurrentIsContentElement(row, &row_content));
		CHECK(menu_content && row_content);
		int focused = !!has_focus(row);
		printf("Menu initial reveal %s: local=%ld offscreen=%d focused=%d\n",
			names[j], (long)local, !!offscreen, focused);
		if (local != (disabled ? 2 : 1) || !!offscreen != disabled || focused == disabled)
			result |= MENU_REVEAL_MISMATCH;
		if (cases[j] == MENU_REVEAL_AT) {
			RECT visible = {0};
			if (watch_scroll) visible = watch_geometry(client, row, &scroll_geometry);
			CHECK(SendMessageW(window, MUTATE, MENU_REVEAL_SCROLL_TOP, 0) == 1);
			HR(IUIAutomationElement_get_CurrentIsOffscreen(row, &offscreen));
			CHECK(offscreen);
			int clipped = 1, noop = 1;
			if (watch_scroll) {
				clipped = geometry_matches(&scroll_geometry, 1, 1, TRUE, (RECT){0});
				CHECK(SendMessageW(window, MUTATE, MENU_REVEAL_SCROLL_TOP, 0) == 1);
				Sleep(50);
				noop = event_count(&scroll_geometry.bounds) == 1 && event_count(&scroll_geometry.offscreen) == 1;
			}
			CHECK(SendMessageW(window, MUTATE, MENU_REVEAL_REOPEN, 0) == 1);
			HR(IUIAutomationElement_get_CurrentIsOffscreen(row, &offscreen));
			const LRESULT reopened = SendMessageW(window, READ_STATE, MENU_REVEAL_STATE, 0);
			if (watch_scroll) {
				const int restored = geometry_matches(&scroll_geometry, 2, 2, FALSE, visible);
				HR(IUIAutomation_RemovePropertyChangedEventHandler(client, row, &scroll_geometry.handler));
				printf("Menu scroll geometry: clipped=%d no-op=%d restored=%d\n", clipped, noop, restored);
				if (!clipped || !noop || !restored) result |= MENU_SCROLL_EVENTS_MISMATCH;
			}
			printf("Menu initial reveal same-open: local=%ld offscreen=%d\n", (long)reopened, !!offscreen);
			if (reopened != 1 || offscreen || !has_focus(row)) result |= MENU_REVEAL_MISMATCH;
		}
		IUIAutomationElement_Release(row);
		IUIAutomationElement_Release(menu);
		CHECK(SendMessageW(window, MUTATE, MENU_REVEAL_CLOSE, 0) == 1);
	}
	return result;
}

static int check_accelerator(IUIAutomationElement* element, const wchar_t* expected)
{
	BSTR key = NULL;
	HR(IUIAutomationElement_get_CurrentAcceleratorKey(element, &key));
	const wchar_t* actual = key ? key : L"";
	const int matches = wcscmp(actual, expected) == 0;
	printf("Menu UIA accelerator: \"%ls\" expected \"%ls\"\n", actual, expected);
	SysFreeString(key);
	return matches;
}

static int check_menu_shortcuts(HWND window, IUIAutomation* client, IUIAutomationElement* host, IUIAutomationElement* menubar)
{
	int matches = check_access_key(menubar, "menu bar entry", L"ALT") == 0;
	matches &= check_accelerator(menubar, L"");
	CHECK(SendMessageW(window, MUTATE, MENU_SHORTCUT_OPEN, 0) == 1);
	IUIAutomationElement* menu = find(client, host, L"Focus popup", TreeScope_Descendants);
	const wchar_t* names[] = {L"Shortcut ready", L"Shortcut annotation", L"Shortcut disabled", L"Shortcut absent"};
	const wchar_t* expected[] = {L"Ctrl+K", L"", L"F5", L""};
	matches &= check_accelerator(menu, L"");
	for (unsigned j = 0; j < sizeof(names) / sizeof(names[0]); ++j) {
		IUIAutomationElement* item = find(client, menu, names[j], TreeScope_Children);
		matches &= check_accelerator(item, expected[j]);
		if (j == 1) {
			BSTR help = NULL;
			HR(IUIAutomationElement_get_CurrentHelpText(item, &help));
			CHECK(help && !wcscmp(help, L"Touch gesture"));
			SysFreeString(help);
		}
		IUIAutomationElement_Release(item);
	}
	CHECK(SendMessageW(window, MUTATE, MENU_SHORTCUT_KEY, 0) == 1);
	CHECK(SendMessageW(window, READ_STATE, MENU_SHORTCUT_VALUE, 0) == 78);
	IUIAutomationElement_Release(menu);
	return matches ? 0 : MENU_SHORTCUT_MISMATCH;
}

static IUIAutomationElement* connect_host(IUIAutomation* client, HWND window)
{
	for (int attempt = 1; ; ++attempt) {
		DWORD_PTR ready = 0;
		IUIAutomationElement* host = NULL;
		CHECK(SendMessageTimeoutW(window, READY, 0, 0, SMTO_ABORTIFHUNG, 5000, &ready) && ready == 1);
		HRESULT hr = IUIAutomation_ElementFromHandle(client, window, &host);
		if (SUCCEEDED(hr)) {
			CHECK(host != NULL);
			return host;
		}
		if (host) IUIAutomationElement_Release(host);
		fprintf(stderr, "MenuBar UIA: ElementFromHandle attempt %d: HRESULT %08lx\n", attempt, (unsigned long)hr);
		if (hr != E_FAIL || attempt == 3) ExitProcess(1);
		Sleep(50);
	}
}

static IUIAutomationInvokePattern* invoke_pattern(IUIAutomationElement* element)
{
	IUIAutomationInvokePattern* pattern = NULL;
	HR(IUIAutomationElement_GetCurrentPattern(element, UIA_InvokePatternId, (IUnknown**)&pattern));
	CHECK(pattern != NULL);
	return pattern;
}

static void check_selection(HWND window, int expected_calls, int expected_index, int expected_value)
{
	CHECK(SendMessageW(window, READ_STATE, CALLS, 0) == expected_calls);
	CHECK(SendMessageW(window, READ_STATE, INDEX, 0) == expected_index);
	CHECK(SendMessageW(window, READ_STATE, VALUE, 0) == expected_value);
}

static int check_popup(IUIAutomation* client, IUIAutomationElement* host,
	IUIAutomationElement* title, const wchar_t* menu_name)
{
	IUIAutomationElement* menu = find(client, host, menu_name, TreeScope_Descendants);
	IUIAutomationElement* command = find(client, menu, L"Example command", TreeScope_Children);
	IUIAutomationElement* parent = raw_parent(client, command);
	IUIAutomationElement *first = NULL, *last = NULL, *previous = NULL, *next = NULL;
	IUIAutomationTreeWalker* walker = NULL;
	IUIAutomationElementArray* occurrences = NULL;
	IUIAutomationCondition* condition = name_condition(client, menu_name);
	int count = 0;
	int matches;
	CHECK(control_type(menu) == UIA_MenuControlTypeId);
	CHECK(control_type(command) == UIA_MenuItemControlTypeId);
	CHECK(same_element(client, parent, menu));
	IUIAutomationElement_Release(parent);
	parent = raw_parent(client, menu);
	HR(IUIAutomation_get_RawViewWalker(client, &walker));
	HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, title, &first));
	HR(IUIAutomationTreeWalker_GetLastChildElement(walker, title, &last));
	HR(IUIAutomationTreeWalker_GetPreviousSiblingElement(walker, menu, &previous));
	HR(IUIAutomationTreeWalker_GetNextSiblingElement(walker, menu, &next));
	HR(IUIAutomationElement_FindAll(host, TreeScope_Descendants, condition, &occurrences));
	HR(IUIAutomationElementArray_get_Length(occurrences, &count));
	matches = count == 1 && same_element(client, parent, title) && first && last &&
		same_element(client, first, menu) && same_element(client, last, menu) && !previous && !next;
	printf("MenuBar UIA: %ls type=%d; popup parent=%s (type=%d); only title child=%d; occurrences=%d\n",
		menu_name, UIA_MenuControlTypeId, same_element(client, parent, title) ? "title" : "other",
		control_type(parent), matches, count);
	IUIAutomationElementArray_Release(occurrences);
	IUIAutomationCondition_Release(condition);
	if (next) IUIAutomationElement_Release(next);
	if (previous) IUIAutomationElement_Release(previous);
	if (last) IUIAutomationElement_Release(last);
	if (first) IUIAutomationElement_Release(first);
	IUIAutomationTreeWalker_Release(walker);
	IUIAutomationElement_Release(parent);
	IUIAutomationElement_Release(command);
	IUIAutomationElement_Release(menu);
	return matches ? 0 : POPUP_TREE_MISMATCH;
}

static void check_popup_state(IUIAutomationExpandCollapsePattern* pattern, enum ExpandCollapseState expected)
{
	enum ExpandCollapseState state;
	HR(IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(pattern, &state));
	CHECK(state == expected);
}

static int check_cascade_events(HWND window, IUIAutomation* client, IUIAutomationElement* host)
{
	IUIAutomationExpandCollapsePattern* expand = NULL;
	CHECK(SendMessageW(window, MUTATE, POPUP_PROBE_CONTEXT_OPEN, 0) == 1);
	IUIAutomationElement* outer = find(client, host, L"Context popup", TreeScope_Descendants);
	IUIAutomationElement* branch = find(client, outer, L"Branch", TreeScope_Children);
	HR(IUIAutomationElement_GetCurrentPattern(branch, UIA_ExpandCollapsePatternId, (IUnknown**)&expand));
	CHECK(expand != NULL);
	int delivered = wait_for_event(&menu_events.context_open, 1500);
	HR(IUIAutomationExpandCollapsePattern_Expand(expand));
	CHECK(SendMessageW(window, MUTATE, EXPAND_PROBE_FLUSH, 0) == 1);
	IUIAutomationElement* inner = find(client, branch, L"Nested popup", TreeScope_Children);
	if (delivered) delivered = wait_for_event(&menu_events.child_open, 1500);
	CHECK(SendMessageW(window, MUTATE, POPUP_PROBE_CONTEXT_DESTROY, 0) == 1);
	if (delivered) delivered = wait_for_event(&menu_events.context_close, 1500) &&
		wait_for_event(&menu_events.child_close, 1500);
	CHECK(find_optional(client, host, L"Context popup", TreeScope_Descendants) == NULL);
	CHECK(find_optional(client, host, L"Nested popup", TreeScope_Descendants) == NULL);
	CHECK(IUIAutomationElement_SetFocus(outer) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(IUIAutomationElement_SetFocus(inner) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	IUIAutomationElement_Release(inner);
	IUIAutomationExpandCollapsePattern_Release(expand);
	IUIAutomationElement_Release(branch);
	IUIAutomationElement_Release(outer);
	const LONG context_order = event_count(&menu_events.context_order), child_order = event_count(&menu_events.child_order);
	printf("MenuBar UIA cascade events: context %ld/%ld, nested %ld/%ld, close order nested=%ld context=%ld\n",
		event_count(&menu_events.context_open), event_count(&menu_events.context_close),
		event_count(&menu_events.child_open), event_count(&menu_events.child_close), child_order, context_order);
	return delivered && child_order == 1 && context_order == 2 && event_count(&menu_events.context_open) == 1 &&
		event_count(&menu_events.context_close) == 1 && event_count(&menu_events.child_open) == 1 &&
		event_count(&menu_events.child_close) == 1;
}

static int check_expand_events(HWND window, IUIAutomation* client, IUIAutomationElement* host,
	IUIAutomationElement* menubar)
{
	PROPERTYID props[] = {UIA_ExpandCollapseExpandCollapseStatePropertyId, UIA_NamePropertyId};
	IUIAutomationCacheRequest* cache = NULL;
	IUIAutomationExpandCollapsePattern *options_pattern = NULL, *tools_pattern = NULL;
	CHECK(SendMessageW(window, MUTATE, EXPAND_PROBE_INSTALL, 0) == 1);
	IUIAutomationElement* options = find(client, menubar, L"Options", TreeScope_Children);
	IUIAutomationElement* tools = find(client, menubar, L"Tools", TreeScope_Children);
	HR(IUIAutomationElement_GetCurrentPattern(options, UIA_ExpandCollapsePatternId, (IUnknown**)&options_pattern));
	HR(IUIAutomationElement_GetCurrentPattern(tools, UIA_ExpandCollapsePatternId, (IUnknown**)&tools_pattern));
	CHECK(options_pattern && tools_pattern);
	HR(IUIAutomation_CreateCacheRequest(client, &cache));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_NamePropertyId));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_ControlTypePropertyId));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_IsOffscreenPropertyId));
	HR(IUIAutomation_AddAutomationEventHandler(client, UIA_MenuOpenedEventId, host, TreeScope_Subtree,
		cache, &menu_events.handler));
	HR(IUIAutomation_AddAutomationEventHandler(client, UIA_MenuClosedEventId, host, TreeScope_Subtree,
		cache, &menu_events.handler));
	HR(IUIAutomation_AddAutomationEventHandler(client, UIA_MenuModeStartEventId, host, TreeScope_Subtree,
		cache, &menu_events.handler));
	HR(IUIAutomation_AddAutomationEventHandler(client, UIA_MenuModeEndEventId, host, TreeScope_Subtree,
		cache, &menu_events.handler));
	HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client, menubar, TreeScope_Subtree,
		cache, &expand_events.handler, props, (int)(sizeof(props) / sizeof(props[0]))));
	CHECK(SendMessageW(window, MUTATE, EXPAND_PROBE_ARM, 0) == 1);
	CHECK(wait_for_event(&expand_events.armed, 3000));
	check_popup_state(options_pattern, ExpandCollapseState_Collapsed);
	check_popup_state(tools_pattern, ExpandCollapseState_Collapsed);

	HR(IUIAutomationExpandCollapsePattern_Expand(options_pattern));
	CHECK(SendMessageW(window, MUTATE, EXPAND_PROBE_FLUSH, 0) == 1);
	check_popup_state(options_pattern, ExpandCollapseState_Expanded);
	int delivered = wait_for_event(&expand_events.options_expanded, 1500);
	int popup_delivered = wait_for_event(&menu_events.original_open, 1500);
	HR(IUIAutomationExpandCollapsePattern_Collapse(options_pattern));
	CHECK(SendMessageW(window, MUTATE, EXPAND_PROBE_FLUSH, 0) == 1);
	check_popup_state(options_pattern, ExpandCollapseState_Collapsed);
	if (delivered) delivered = wait_for_event(&expand_events.options_collapsed, 1500);
	if (popup_delivered) popup_delivered = wait_for_event(&menu_events.original_close, 1500);

	CHECK(SendMessageW(window, MUTATE, EXPAND_PROBE_OPEN, 0) == 1);
	check_popup_state(options_pattern, ExpandCollapseState_Expanded);
	if (delivered) delivered = wait_for_count(&expand_events.options_expanded, 2, 1500);
	if (popup_delivered) popup_delivered = wait_for_count(&menu_events.original_open, 2, 1500);
	CHECK(SendMessageW(window, MUTATE, EXPAND_PROBE_SWITCH, 0) == 1);
	check_popup_state(options_pattern, ExpandCollapseState_Collapsed);
	check_popup_state(tools_pattern, ExpandCollapseState_Expanded);
	if (delivered) delivered = wait_for_count(&expand_events.options_collapsed, 2, 1500) &&
		wait_for_event(&expand_events.tools_expanded, 1500);
	if (popup_delivered) popup_delivered = wait_for_count(&menu_events.original_close, 2, 1500) &&
		wait_for_event(&menu_events.replacement_open, 1500);
	CHECK(SendMessageW(window, MUTATE, EXPAND_PROBE_MENU_CLOSE, 0) == 1);
	check_popup_state(tools_pattern, ExpandCollapseState_Collapsed);
	if (delivered) delivered = wait_for_event(&expand_events.tools_collapsed, 1500);
	if (popup_delivered) popup_delivered = wait_for_event(&menu_events.replacement_close, 1500);
	CHECK(SendMessageW(window, MUTATE, EXPAND_PROBE_DRAIN, 0) == 1);
	CHECK(wait_for_event(&expand_events.drained, 3000));
	HR(IUIAutomation_RemovePropertyChangedEventHandler(client, menubar, &expand_events.handler));
	CHECK(SendMessageW(window, MUTATE, MODE_PROBE_F10, 0) == 1);
	CHECK(SendMessageW(window, MUTATE, MODE_PROBE_F10, 0) == 1);
	CHECK(SendMessageW(window, MUTATE, MODE_PROBE_F10, 0) == 1);
	CHECK(SendMessageW(window, MUTATE, EXPAND_PROBE_OPEN, 0) == 1);
	CHECK(SendMessageW(window, MUTATE, MODE_PROBE_DISABLE, 0) == 1);
	int cascade_delivered = check_cascade_events(window, client, host);
	const char expected_mode[] = "SOCESOCocESESOCE";
	char actual_mode[sizeof(menu_events.mode_events) / sizeof(menu_events.mode_events[0]) + 1] = {0};
	int mode_delivered = wait_for_event(&menu_events.mode_events[sizeof(expected_mode) - 2], 1500);
	HR(IUIAutomation_RemoveAutomationEventHandler(client, UIA_MenuModeStartEventId, host, &menu_events.handler));
	HR(IUIAutomation_RemoveAutomationEventHandler(client, UIA_MenuModeEndEventId, host, &menu_events.handler));
	for (size_t i = 0; i < sizeof(actual_mode) - 1; ++i)
		actual_mode[i] = (char)event_count(&menu_events.mode_events[i]);
	const LONG mode_bad = event_count(&menu_events.mode_bad_sender);
	printf("MenuBar UIA mode sequence: %s (expected %s), bad sender=%ld\n", actual_mode, expected_mode, mode_bad);
	HR(IUIAutomation_RemoveAutomationEventHandler(client, UIA_MenuOpenedEventId, host, &menu_events.handler));
	HR(IUIAutomation_RemoveAutomationEventHandler(client, UIA_MenuClosedEventId, host, &menu_events.handler));
	IUIAutomationCacheRequest_Release(cache);
	IUIAutomationExpandCollapsePattern_Release(tools_pattern);
	IUIAutomationExpandCollapsePattern_Release(options_pattern);
	IUIAutomationElement_Release(tools);
	IUIAutomationElement_Release(options);

	const LONG options_open = event_count(&expand_events.options_expanded);
	const LONG options_close = event_count(&expand_events.options_collapsed);
	const LONG tools_open = event_count(&expand_events.tools_expanded);
	const LONG tools_close = event_count(&expand_events.tools_collapsed);
	const LONG unexpected = event_count(&expand_events.unexpected_sender);
	const LONG bad = event_count(&expand_events.bad_payload);
	printf("MenuBar UIA ExpandCollapse events: Options expanded=%ld collapsed=%ld; Tools expanded=%ld collapsed=%ld; "
		"unexpected sender=%ld bad payload=%ld\n", options_open, options_close, tools_open, tools_close, unexpected, bad);
	const LONG original_open = event_count(&menu_events.original_open);
	const LONG original_close = event_count(&menu_events.original_close);
	const LONG replacement_open = event_count(&menu_events.replacement_open);
	const LONG replacement_close = event_count(&menu_events.replacement_close);
	const LONG bad_menu = event_count(&menu_events.bad);
	printf("MenuBar UIA popup events: Original %ld/%ld, Replacement %ld/%ld, bad=%ld\n",
		original_open, original_close, replacement_open, replacement_close, bad_menu);
	int result = delivered && options_open == 2 && options_close == 2 && tools_open == 1 && tools_close == 1 &&
		unexpected == 0 && bad == 0 ? 0 : EXPAND_EVENT_MISMATCH;
	if (!popup_delivered || original_open != 3 || original_close != 3 || replacement_open != 1 ||
	    replacement_close != 1 || !cascade_delivered || bad_menu) result |= POPUP_EVENTS_MISMATCH;
	if (!mode_delivered || strcmp(actual_mode, expected_mode) || mode_bad) result |= MODE_EVENTS_MISMATCH;
	return result;
}

static int check_popup_retarget(HWND window, IUIAutomation* client, IUIAutomationElement* host,
	IUIAutomationElement* menubar)
{
	IUIAutomationElement* title;
	IUIAutomationExpandCollapsePattern* pattern = NULL;
	int result;
	CHECK(SendMessageW(window, MUTATE, INSTALL_POPUP, 0) == 1);
	title = find(client, menubar, L"Options", TreeScope_Children);
	result = check_access_key(title, "submenu title", L"Alt+O");
	HR(IUIAutomationElement_GetCurrentPattern(title, UIA_ExpandCollapsePatternId, (IUnknown**)&pattern));
	CHECK(pattern != NULL);
	CHECK(find_optional(client, host, L"Original popup", TreeScope_Descendants) == NULL);
	check_popup_state(pattern, ExpandCollapseState_Collapsed);
	HR(IUIAutomationExpandCollapsePattern_Expand(pattern));
	CHECK(SendMessageW(window, READ_STATE, ORIGINAL_OPEN, 0));
	check_popup_state(pattern, ExpandCollapseState_Expanded);
	result |= check_popup(client, host, title, L"Original popup");
	HR(IUIAutomationExpandCollapsePattern_Collapse(pattern));
	CHECK(!SendMessageW(window, READ_STATE, ORIGINAL_OPEN, 0));
	check_popup_state(pattern, ExpandCollapseState_Collapsed);
	CHECK(find_optional(client, host, L"Original popup", TreeScope_Descendants) == NULL);
	CHECK(SendMessageW(window, MUTATE, RETARGET_POPUP, 0) == 1);
	HRESULT hr = IUIAutomationExpandCollapsePattern_Expand(pattern);
	IUIAutomationExpandCollapsePattern_Release(pattern);
	IUIAutomationElement_Release(title);
	if (hr == S_OK) {
		CHECK(SendMessageW(window, READ_STATE, REPLACEMENT_OPEN, 0));
		puts("MenuBar UIA: retained Options Expand opened its replacement submenu");
		return result | 2;
	}
	CHECK(hr == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(!SendMessageW(window, READ_STATE, REPLACEMENT_OPEN, 0));
	title = find(client, menubar, L"Options", TreeScope_Children);
	pattern = NULL;
	HR(IUIAutomationElement_GetCurrentPattern(title, UIA_ExpandCollapsePatternId, (IUnknown**)&pattern));
	CHECK(pattern != NULL);
	HR(IUIAutomationExpandCollapsePattern_Expand(pattern));
	CHECK(SendMessageW(window, READ_STATE, REPLACEMENT_OPEN, 0));
	check_popup_state(pattern, ExpandCollapseState_Expanded);
	result |= check_popup(client, host, title, L"Replacement popup");
	HR(IUIAutomationExpandCollapsePattern_Collapse(pattern));
	CHECK(!SendMessageW(window, READ_STATE, REPLACEMENT_OPEN, 0));
	check_popup_state(pattern, ExpandCollapseState_Collapsed);
	CHECK(find_optional(client, host, L"Replacement popup", TreeScope_Descendants) == NULL);
	IUIAutomationExpandCollapsePattern_Release(pattern);
	IUIAutomationElement_Release(title);
	puts("MenuBar UIA: submenu retarget retired old Expand; fresh Expand and Collapse work");
	return result;
}

static int run_client(HWND window)
{
	IUIAutomation* client = NULL;
	IUIAutomationElement *host, *menubar, *old, *help, *other, *replacement;
	IUIAutomationInvokePattern *old_invoke, *help_invoke, *new_invoke;
	BSTR name = NULL;
	BOOL enabled, same = FALSE;
	DWORD result = 0;

	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	host = connect_host(client, window);
	menubar = find(client, host, L"MenuBar identity probe", TreeScope_Descendants);
	old = find(client, menubar, L"Export", TreeScope_Children);
	help = find(client, menubar, L"Help & Support", TreeScope_Children);
	result = (DWORD)check_bar(window, client, menubar, old);
	result |= (DWORD)check_access_key(old, "parsed title", L"Alt+E");
	result |= (DWORD)check_access_key(help, "escaped ampersand", L"");
	old_invoke = invoke_pattern(old);
	help_invoke = invoke_pattern(help);
	result |= (DWORD)check_enabled_events(window, client, menubar, old);

	CHECK(SendMessageW(window, MUTATE, UNCHANGED, 0) == 1);
	HR(IUIAutomationInvokePattern_Invoke(old_invoke));
	check_selection(window, 1, 0, 10);
	CHECK(SendMessageW(window, MUTATE, DISABLE, 0) == 1);
	HR(IUIAutomationElement_get_CurrentIsEnabled(old, &enabled));
	CHECK(!enabled);
	result |= (DWORD)check_access_key(old, "retained disabled title with explicit override", L"Alt+X");
	CHECK(SendMessageW(window, MUTATE, NON_ASCII_MNEMONIC, 0) == 1);
	result |= (DWORD)check_access_key(old, "non-ASCII key code", L"");
	CHECK(SendMessageW(window, MUTATE, UNCHANGED, 0) == 1);
	HR(IUIAutomationElement_get_CurrentIsEnabled(old, &enabled));
	CHECK(enabled);
	result |= (DWORD)check_access_key(old, "retained title returned to parsed mnemonic", L"Alt+E");
	CHECK(SendMessageW(window, MUTATE, APPEND, 0) == 1);
	other = find(client, menubar, L"About", TreeScope_Children);
	IUIAutomationElement_Release(other);
	HR(IUIAutomationInvokePattern_Invoke(old_invoke));
	check_selection(window, 2, 0, 10);

	CHECK(SendMessageW(window, MUTATE, REPLACE, 0) == 1);
	replacement = find(client, menubar, L"Delete draft", TreeScope_Children);
	result |= (DWORD)check_access_key(replacement, "replacement title", L"Alt+D");
	HRESULT name_hr = IUIAutomationElement_get_CurrentName(old, &name);
	HRESULT stale_hr = IUIAutomationInvokePattern_Invoke(old_invoke);
	if (stale_hr == S_OK) {
		check_selection(window, 3, 0, 30);
		CHECK(name_hr == S_OK && name != NULL && wcscmp(name, L"Delete draft") == 0);
		puts("MenuBar UIA: retained Export element read Delete draft and its retained Invoke ran value=30");
		result |= 2;
	} else {
		CHECK(name_hr == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE && stale_hr == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
		check_retired_access_key(old);
		CHECK(IUIAutomationElement_SetFocus(old) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
		CHECK(SendMessageW(window, READ_STATE, HOVER, 0) == -1);
		check_selection(window, 2, 0, 10);
		other = find(client, menubar, L"Help & Support", TreeScope_Children);
		HR(IUIAutomation_CompareElements(client, help, other, &same));
		CHECK(same);
		IUIAutomationElement_Release(other);
		HR(IUIAutomationInvokePattern_Invoke(help_invoke));
		check_selection(window, 3, 1, 20);
		new_invoke = invoke_pattern(replacement);
		HR(IUIAutomationInvokePattern_Invoke(new_invoke));
		check_selection(window, 4, 0, 30);
		CHECK(SendMessageW(window, MUTATE, CLEAR_REPOPULATE, 0) == 1);
		check_retired_access_key(replacement);
		CHECK(IUIAutomationInvokePattern_Invoke(new_invoke) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
		CHECK(IUIAutomationInvokePattern_Invoke(help_invoke) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
		check_selection(window, 4, 0, 30);
		IUIAutomationInvokePattern_Release(new_invoke);
		other = find(client, menubar, L"Delete draft", TreeScope_Children);
		new_invoke = invoke_pattern(other);
		HR(IUIAutomationInvokePattern_Invoke(new_invoke));
		check_selection(window, 5, 0, 30);
		IUIAutomationInvokePattern_Release(new_invoke);
		IUIAutomationElement_Release(other);
		puts("MenuBar UIA: no-op, state/mnemonic edit, append and unchanged sibling kept identity");
		puts("MenuBar UIA: replacement and clear retired old elements; fresh Invoke works");
	}
	SysFreeString(name);
	IUIAutomationElement_Release(replacement);
	IUIAutomationInvokePattern_Release(help_invoke);
	IUIAutomationInvokePattern_Release(old_invoke);
	IUIAutomationElement_Release(help);
	IUIAutomationElement_Release(old);
	result |= (DWORD)check_expand_events(window, client, host, menubar);
	result |= (DWORD)check_popup_retarget(window, client, host, menubar);
	/* Exercise widget focus without asking the UIA client to activate a native window. */
	CHECK(SendMessageW(window, FOCUS_TITLE, 0, 0) == 1);
	CHECK(SendMessageW(window, READ_STATE, BAR_FOCUSED, 0) && SendMessageW(window, READ_STATE, HOVER, 0) == 0);
	other = find(client, menubar, L"Options", TreeScope_Children);
	BOOL bar_focused, title_focused;
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(menubar, &bar_focused));
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(other, &title_focused));
	printf("MenuBar UIA: title focus action highlighted title; HasKeyboardFocus root=%d title=%d\n",
		!!bar_focused, !!title_focused);
	if (bar_focused || !title_focused) result |= 8;
	CHECK(SendMessageW(window, FOCUS_TITLE, 1, 0) == 1);
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(menubar, &bar_focused));
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(other, &title_focused));
	CHECK(bar_focused && !title_focused);
	result |= (DWORD)check_geometry_events(window, client, menubar, other);
	result |= (DWORD)check_focus_events(window, client, host, menubar, other);
	result |= (DWORD)check_initial_reveal(window, client, host, 0);
	IUIAutomationElement_Release(other);
	IUIAutomationElement_Release(menubar);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return (int)result;
}

static int run_focus_client(HWND window)
{
	IUIAutomation* client = NULL;
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	IUIAutomationElement* host = connect_host(client, window);
	IUIAutomationElement* menubar = find(client, host, L"MenuBar identity probe", TreeScope_Descendants);
	IUIAutomationElement* title = find(client, menubar, L"Export", TreeScope_Children);
	const int result = check_focus_events(window, client, host, menubar, title);
	IUIAutomationElement_Release(title);
	IUIAutomationElement_Release(menubar);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return result;
}

static int run_shortcut_client(HWND window)
{
	IUIAutomation* client = NULL;
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	IUIAutomationElement* host = connect_host(client, window);
	IUIAutomationElement* menubar = find(client, host, L"MenuBar identity probe", TreeScope_Descendants);
	int result = check_initial_reveal(window, client, host, 1);
	result |= check_menu_shortcuts(window, client, host, menubar);
	IUIAutomationElement_Release(menubar);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return result;
}

static int run_title_bounds_client(HWND window)
{
	IUIAutomation* client = NULL;
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	IUIAutomationElement* host = connect_host(client, window);
	IUIAutomationElement* menubar = find(client, host, L"MenuBar identity probe", TreeScope_Descendants);
	IUIAutomationElement* first = find(client, menubar, L"Export", TreeScope_Children);
	IUIAutomationElement* second = find(client, menubar, L"Help & Support", TreeScope_Children);
	RECT bar_bounds, actual;
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(menubar, &bar_bounds));
	const RECT full_first = watch_geometry(client, first, &title_geometry);
	const RECT full_second = watch_geometry(client, second, &row_geometry);
	RECT partial = full_first;
	partial.right = partial.left + (partial.right - partial.left) / 2;
	const LONG width = partial.right - bar_bounds.left;
	CHECK(width > 0 && width < BAR_WIDTH && partial.right > partial.left && full_second.left >= full_first.right);

	CHECK(SendMessageW(window, MUTATE, TITLE_BOUNDS_RESIZE, width) == 1);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(menubar, &actual));
	CHECK(actual.left == bar_bounds.left && actual.right == partial.right &&
		actual.top == bar_bounds.top && actual.bottom == bar_bounds.bottom);
	const int partial_ok = current_geometry_matches(first, FALSE, partial);
	const int hidden_ok = current_geometry_matches(second, TRUE, (RECT){0});
	const int narrow_events = geometry_matches(&title_geometry, 1, 0, FALSE, partial) &
		geometry_matches(&row_geometry, 1, 1, TRUE, (RECT){0});
	const LONG first_bounds = event_count(&title_geometry.bounds), first_hidden = event_count(&title_geometry.offscreen);
	const LONG second_bounds = event_count(&row_geometry.bounds), second_hidden = event_count(&row_geometry.offscreen);
	CHECK(SendMessageW(window, MUTATE, TITLE_BOUNDS_RESIZE, width) == 1);
	Sleep(50);
	const int no_op = event_count(&title_geometry.bounds) == first_bounds && event_count(&title_geometry.offscreen) == first_hidden &&
		event_count(&row_geometry.bounds) == second_bounds && event_count(&row_geometry.offscreen) == second_hidden;

	CHECK(SendMessageW(window, MUTATE, TITLE_BOUNDS_RESIZE, BAR_WIDTH) == 1);
	const int restored = current_geometry_matches(first, FALSE, full_first) &&
		current_geometry_matches(second, FALSE, full_second);
	IUIAutomationElement* fresh_first = find(client, menubar, L"Export", TreeScope_Children);
	IUIAutomationElement* fresh_second = find(client, menubar, L"Help & Support", TreeScope_Children);
	const int identity = same_element(client, first, fresh_first) && same_element(client, second, fresh_second);
	const int restore_events = geometry_matches(&title_geometry, 2, 0, FALSE, full_first) &
		geometry_matches(&row_geometry, 2, 2, FALSE, full_second);
	HR(IUIAutomation_RemovePropertyChangedEventHandler(client, first, &title_geometry.handler));
	HR(IUIAutomation_RemovePropertyChangedEventHandler(client, second, &row_geometry.handler));
	printf("MenuBar UIA own width: partial=%d hidden=%d narrow-events=%d no-op=%d restored=%d identity=%d restore-events=%d\n",
		partial_ok, hidden_ok, narrow_events, no_op, restored, identity, restore_events);
	IUIAutomationElement_Release(fresh_second);
	IUIAutomationElement_Release(fresh_first);
	IUIAutomationElement_Release(second);
	IUIAutomationElement_Release(first);
	IUIAutomationElement_Release(menubar);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return partial_ok && hidden_ok && narrow_events && no_op && restored && identity && restore_events ?
		0 : TITLE_BOUNDS_MISMATCH;
}

static HANDLE start_client(HWND window, const wchar_t* mode)
{
	wchar_t executable[MAX_PATH], command[MAX_PATH + 80];
	STARTUPINFOW startup = {.cb = sizeof(startup)};
	PROCESS_INFORMATION child;
	DWORD length = GetModuleFileNameW(NULL, executable, MAX_PATH);
	CHECK(length > 0 && length < MAX_PATH);
	CHECK(swprintf(command, sizeof(command) / sizeof(command[0]), L"\"%ls\" --uia-client %llu%ls",
		executable, (unsigned long long)(UINT_PTR)window, mode) > 0);
	CHECK(CreateProcessW(executable, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
	CloseHandle(child.hThread);
	return child.hProcess;
}

int main(int argc, char** argv)
{
	if ((argc == 3 || argc == 4) && strcmp(argv[1], "--uia-client") == 0) {
		setvbuf(stdout, NULL, _IONBF, 0);
		HWND window = (HWND)(UINT_PTR)strtoull(argv[2], NULL, 10);
		if (argc == 3) return run_client(window);
		if (strcmp(argv[3], "--title-bounds") == 0) return run_title_bounds_client(window);
		if (strcmp(argv[3], "--focus") == 0) return run_focus_client(window);
		CHECK(strcmp(argv[3], "--shortcuts") == 0);
		return run_shortcut_client(window);
	}
	const int shortcut_only = argc == 2 && strcmp(argv[1], "--shortcuts") == 0;
	const int title_bounds_only = argc == 2 && strcmp(argv[1], "--title-bounds") == 0;
	const int focus_only = argc == 2 && strcmp(argv[1], "--focus") == 0;
	CHECK(argc == 1 || shortcut_only || title_bounds_only || focus_only);
	const xui_menu_item_t menu_item = {.sText = "Example command", .iType = XUI_MENU_ITEM_NORMAL,
		.iState = XUI_MENU_ITEM_ENABLED};
	WNDCLASSW wc = {0};
	HWND window;
	HANDLE child;
	DWORD started, result;
	MSG message;
	xui_test_recorder_t proxy;
	xui_widget root = NULL;
	int offscreen = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) + 32;

	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	wc.lpfnWndProc = window_proc;
	wc.hInstance = GetModuleHandleW(NULL);
	wc.lpszClassName = L"XUI.MenuBar.UIA.Probe";
	CHECK(RegisterClassW(&wc));
	window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"MenuBar UIA probe",
		WS_POPUP, offscreen, 0, 420, 240, NULL, NULL, wc.hInstance, NULL);
	CHECK(window != NULL);
	xuiTestRecorderInit(&proxy);
	CHECK(xuiTestCreate(&proxy.hooks, NULL, &context) == XUI_OK);
	CHECK(xuiSetViewportSize(context, 420, 240) == XUI_OK && xuiWidgetCreate(context, &root) == XUI_OK);
	CHECK(xuiSetRootWidget(context, root) == XUI_OK && xuiMenuBarCreate(context, &bar, NULL) == XUI_OK);
	CHECK(xuiWidgetCreate(context, &bar_clip) == XUI_OK && xuiWidgetAddChild(root, bar_clip) == XUI_OK);
	CHECK(xuiWidgetSetLayoutType(bar_clip, XUI_LAYOUT_MANUAL) == XUI_OK && xuiWidgetSetRect(bar_clip, (xui_rect_t){0, 0, 420, 240}) == XUI_OK);
	CHECK(xuiWidgetSetOverflow(bar_clip, XUI_OVERFLOW_CLIP) == XUI_OK);
	CHECK(xuiWidgetAddChild(bar_clip, bar) == XUI_OK && xuiWidgetSetAccessibleName(bar, "MenuBar identity probe") == XUI_OK);
	CHECK(xuiWidgetSetAccessibleDescription(bar, "MenuBar audit description") == XUI_OK);
	CHECK(xuiWidgetSetRect(bar, (xui_rect_t){BAR_X, BAR_Y, BAR_WIDTH, BAR_HEIGHT}) == XUI_OK);
	CHECK(xuiMenuBarSetItems(bar, initial, 2) == XUI_OK && xuiMenuBarSetSelect(bar, on_select, NULL) == XUI_OK);
	CHECK(xuiMenuCreate(context, &original_menu, NULL) == XUI_OK && xuiMenuSetItems(original_menu, &menu_item, 1) == XUI_OK);
	CHECK(xuiMenuCreate(context, &replacement_menu, NULL) == XUI_OK && xuiMenuSetItems(replacement_menu, &menu_item, 1) == XUI_OK);
	if (shortcut_only || focus_only) CHECK(xuiMenuBarSetItemMenu(bar, 0, replacement_menu) == XUI_OK);
	CHECK(xuiWidgetSetAccessibleName(original_menu, "Original popup") == XUI_OK);
	CHECK(xuiWidgetSetAccessibleName(replacement_menu, "Replacement popup") == XUI_OK);
	CHECK(xuiMenuCreate(context, &standalone_menu, NULL) == XUI_OK);
	CHECK(xuiMenuCreate(context, &nested_menu, NULL) == XUI_OK && xuiMenuSetItems(nested_menu, &menu_item, 1) == XUI_OK);
	const xui_menu_item_t branch_item = {.sText = "Branch", .iType = XUI_MENU_ITEM_SUBMENU,
		.iState = XUI_MENU_ITEM_ENABLED, .pSubmenu = nested_menu};
	CHECK(xuiMenuSetItems(standalone_menu, &branch_item, 1) == XUI_OK);
	CHECK(xuiWidgetSetAccessibleName(standalone_menu, "Context popup") == XUI_OK);
	CHECK(xuiWidgetSetAccessibleName(nested_menu, "Nested popup") == XUI_OK);
	CHECK(xuiButtonCreate(context, &focus_anchor, NULL) == XUI_OK && xuiWidgetAddChild(root, focus_anchor) == XUI_OK);
	CHECK(xuiWidgetSetRect(focus_anchor, (xui_rect_t){16, 184, 144, 28}) == XUI_OK);
	CHECK(xuiWidgetSetAccessibleName(focus_anchor, "Focus return target") == XUI_OK);
	CHECK(xuiButtonCreate(context, &focus_control, NULL) == XUI_OK && xuiWidgetAddChild(root, focus_control) == XUI_OK);
	CHECK(xuiWidgetSetRect(focus_control, (xui_rect_t){170, 184, 144, 28}) == XUI_OK);
	CHECK(xuiWidgetSetAccessibleName(focus_control, "Focus delivery control") == XUI_OK);
	CHECK(xuiMenuCreate(context, &focus_context_menu, NULL) == XUI_OK);
	CHECK(xuiMenuSetItems(focus_context_menu, focus_items, 3) == XUI_OK);
	CHECK(xuiWidgetSetAccessibleName(focus_context_menu, "Focus popup") == XUI_OK);
	CHECK(xuiLayout(context) == XUI_OK);
	CHECK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, 420, 240}) == XUI_OK);
	ShowWindow(window, SW_SHOWNOACTIVATE);
	CHECK(IsWindowVisible(window));
	CHECK(GetForegroundWindow() != window);
	/* System-wide UIA focus registration alone can exceed 20 seconds. */
	const DWORD client_timeout = shortcut_only || title_bounds_only ? 20000 : 60000;
	started = GetTickCount();
	child = start_client(window, shortcut_only ? L" --shortcuts" : title_bounds_only ? L" --title-bounds" : focus_only ? L" --focus" : L"");
	while (WaitForSingleObject(child, 0) == WAIT_TIMEOUT) {
		if (GetTickCount() - started >= client_timeout) {
			(void)TerminateProcess(child, 1);
			CHECK(!"UIA client timed out");
		}
		(void)MsgWaitForMultipleObjects(1, &child, FALSE, 50, QS_ALLINPUT);
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	CHECK(GetExitCodeProcess(child, &result));
	CHECK(GetForegroundWindow() != window);
	puts("MenuBar UIA: probe never activated its host");
	CloseHandle(child);
	xuiDestroy(context);
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	return (int)result;
}
