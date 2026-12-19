/* Actual Windows UI Automation client on an MTA worker, with the provider
 * hosted on its UI STA. Renderer/fonts are the deterministic test proxy. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include "xge.h"
#include "xui_document_ui.h"
#include "../src/xui/accessibility/xui_native_accessibility_internal.h"
#include "xui_test_recorder.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr,"UIA line %d: %s\n",__LINE__,#c); ExitProcess(1); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr,"UIA line %d: HRESULT %08lx: %s\n",__LINE__,(unsigned long)hr_,#c); ExitProcess(1); } } while (0)
enum { CHANGE_MODE=WM_APP+1, UNDO_DOCUMENT, GET_ACTIVATIONS, DESTROY_EDITOR, RECREATE_EDITOR, DESTROY_CONTEXT, GET_CALLBACKS, SAME_DOCUMENT, REPLACE_DOCUMENT, MAKE_ROLE_MATRIX, GET_MATRIX_CLOSED };
enum { MAKE_RADIOS=WM_APP+30, RADIO_SERVER_STATE, RADIO_ENABLE_GROUP, RADIO_MOVE_SECOND,
    RADIO_DESTROY_SECOND, RADIO_ROUND_TRIP, MAKE_CLIPPED_TREE };
enum { CHECK_CARD_MUTATE=WM_APP+40 };
enum { CARD_CHECK, CARD_UNCHECK, CARD_NET_ZERO, CARD_DISABLE, CARD_ENABLE, CARD_HIDE_PRESS,
    CARD_HIDE_ANCESTOR_PRESS, CARD_HIDE_KEY, CARD_CHANGE_HIDDEN, CARD_DESTROY };
enum { MAKE_SCROLL_VIEW=WM_APP+50, SCROLL_SERVER_ENABLE, SCROLL_SERVER_NARROW,
    SCROLL_SERVER_CHANGE_COUNT, SCROLL_SERVER_DESTROY_ON_CHANGE, SCROLL_NOTIFY };
enum { SCROLL_NOTIFY_RESET, SCROLL_NOTIFY_OFFSETS, SCROLL_NOTIFY_NOOP, SCROLL_NOTIFY_WHEEL,
    SCROLL_NOTIFY_NARROW, SCROLL_NOTIFY_RESIZE, SCROLL_NOTIFY_SHORT, SCROLL_NOTIFY_RESTORE_VERTICAL };
enum { MAKE_NESTED_SCROLL=WM_APP+60, NESTED_SCROLL_RESET, NESTED_SCROLL_CHANGE_COUNT };
enum { MAKE_PROGRESS=WM_APP+70, PROGRESS_MODE, PROGRESS_TEXT, PROGRESS_VALUE, PROGRESS_TEXT_STYLE,
    PROGRESS_REFRESH_TEXT, PROGRESS_ROUNDTRIP, PROGRESS_SUBPIXEL_VALUE, PROGRESS_SUBPIXEL_CLAMP };
enum { MAKE_CLIPPED_PAGERS=WM_APP+80, CLIP_PAGERS };
enum { MAKE_ACCORDION=WM_APP+90, MUTATE_ACCORDION, ACCORDION_EXPANDED_INDEX };
enum { MAKE_INVENTORY=WM_APP+100, INVENTORY_SELECTION_STATE, INVENTORY_SELECTION_MODE, INVENTORY_SLOT_COUNT };
enum { MAKE_BUTTON=WM_APP+110, BUTTON_SELECTABLE, BUTTON_ENABLED, BUTTON_CLICKS, DESTROY_BUTTON };
enum { MAKE_BREADCRUMB=WM_APP+120, CLIP_BREADCRUMB, BREADCRUMB_CLICKS, DESTROY_BREADCRUMB };
enum { MAKE_NATIVE_WINDOW=WM_APP+130, COLLAPSE_NATIVE_WINDOW, NATIVE_WINDOW_CHROME,
    NATIVE_WINDOW_SHOW_CLOSE, NATIVE_WINDOW_CLOSES, DESTROY_NATIVE_WINDOW,
    MAKE_COVER_WINDOW, HIDE_COVER_WINDOW, DESTROY_COVER_WINDOW, NATIVE_WINDOW_PROJECTION,
    NATIVE_WINDOW_MAX_POLICY, NATIVE_WINDOW_TOPMOST, NATIVE_WINDOW_ENABLE,
    NATIVE_WINDOW_ROUND_TRIP, NATIVE_WINDOW_MODAL };
enum { MAKE_NATIVE_LIST=WM_APP+150, NATIVE_LIST_HIDE_FOCUS, NATIVE_LIST_FOCUS, NATIVE_LIST_SCROLL, NATIVE_LIST_FINISH };
enum { MAKE_NATIVE_SLIDERS=WM_APP+160, NATIVE_SLIDER_FOCUS, NATIVE_SLIDER_TAB, NATIVE_SLIDER_NO_FOCUS,
    NATIVE_SLIDER_FINISH, NATIVE_RANGE_VALUE_TEST };
enum { SCROLL_FRAME_TEST=WM_APP+170 };
enum { FRAME_CREATE, FRAME_COUNT, FRAME_OFFSETS, FRAME_REVERT, FRAME_NARROW, FRAME_DISABLE,
    FRAME_ENABLE, FRAME_HIDE_WITH_CHANGE, FRAME_DESTROY };
enum { PROBE_ALL, PROBE_PROGRESS, PROBE_LIST, PROBE_SLIDERS, PROBE_RANGE_VALUES, PROBE_CHECK_CARD,
    PROBE_SCROLL_FRAME, PROBE_INVENTORY, PROBE_INVENTORY_EVENTS };
enum { RANGE_VALUES_FIRST, RANGE_VALUES_COALESCE, RANGE_VALUES_BOTH, RANGE_VALUES_CLAMP,
    RANGE_VALUES_LIMIT, RANGE_VALUES_UNLIMIT, RANGE_VALUES_REVERT, RANGE_VALUES_FLUSH, RANGE_VALUES_KEY };
enum { PROGRESS_TEXT_DEFAULT, PROGRESS_TEXT_HIDDEN, PROGRESS_TEXT_FILL_ONLY, PROGRESS_TEXT_OPAQUE };
enum { PROGRESS_REFRESH_LOADING, PROGRESS_REFRESH_EQUIVALENT, PROGRESS_REFRESH_HIDDEN_EDIT,
    PROGRESS_REFRESH_DETERMINATE };
enum { NESTED_KEEP, NESTED_MOVE_TARGET, NESTED_DESTROY_TARGET };
enum { GROUP_FIRST, GROUP_SECOND, GROUP_CARD, STANDALONE, READONLY, PROBE_COUNT };
typedef struct probe_data {
    HWND window; xui_context context; xui_widget editor, matrix; xui_document document;
    int activations, callbacks, matrix_selected, matrix_expanded, matrix_scrolled, matrix_closed, only;
    double matrix_value;
    xui_widget radio_root, group, panel, check_card, items[PROBE_COUNT];
    int group_changes, standalone_changes;
    xui_widget scroll_view;
    int scroll_changes, scroll_destroy_on_change;
    xui_widget scroll_frame, frame_test_view;
    int frame_changes;
    xui_widget outer_scroll, inner_scroll, nested_target;
    int outer_changes, inner_changes, nested_action;
    xui_widget progress;
    xui_widget pager_clips[2];
    int pager_item_x[2], pager_item_width[2];
    xui_widget accordion;
    xui_widget inventory, inventory_focus, button, breadcrumb;
    xui_widget list;
    xui_widget slider_clip, range_slider;
    int breadcrumb_clicks;
    xui_widget xui_window, cover_window;
    xui_msgbox modal_box;
    int window_closes;
} probe_data;
static const char markdown[]="# \xe6\xa0\x87\xe9\xa2\x98\n\n- [ ] todo\n\n[go](https://example.invalid)\n\n| A | B |\n| - | - |\n| x | y |\n";
typedef struct role_probe { const char* name; int role; int control_type; } role_probe;
static const role_probe role_probes[]={
    {"Focused item",XUI_ACCESSIBLE_ROLE_LIST_ITEM,UIA_ListItemControlTypeId},
    {"Tree",XUI_ACCESSIBLE_ROLE_TREE,UIA_TreeControlTypeId},
    {"Tree item",XUI_ACCESSIBLE_ROLE_TREE_ITEM,UIA_TreeItemControlTypeId},
    {"Menu",XUI_ACCESSIBLE_ROLE_MENU,UIA_MenuControlTypeId},
    {"Menu item",XUI_ACCESSIBLE_ROLE_MENU_ITEM,UIA_MenuItemControlTypeId},
    {"Dialog",XUI_ACCESSIBLE_ROLE_DIALOG,UIA_WindowControlTypeId},
    {"Combo",XUI_ACCESSIBLE_ROLE_COMBOBOX,UIA_ComboBoxControlTypeId},
    {"Slider",XUI_ACCESSIBLE_ROLE_SLIDER,UIA_SliderControlTypeId},
    {"Switch",XUI_ACCESSIBLE_ROLE_SWITCH,UIA_CheckBoxControlTypeId},
    {"Radio",XUI_ACCESSIBLE_ROLE_RADIO_BUTTON,UIA_RadioButtonControlTypeId},
    {"Window",XUI_ACCESSIBLE_ROLE_WINDOW,UIA_WindowControlTypeId},
    {"Scroll bar",XUI_ACCESSIBLE_ROLE_SCROLLBAR,UIA_ScrollBarControlTypeId},
    {"Progress",XUI_ACCESSIBLE_ROLE_PROGRESS,UIA_ProgressBarControlTypeId},
    {"Tool bar",XUI_ACCESSIBLE_ROLE_TOOLBAR,UIA_ToolBarControlTypeId},
    {"Separator",XUI_ACCESSIBLE_ROLE_SEPARATOR,UIA_SeparatorControlTypeId},
    {"Grid",XUI_ACCESSIBLE_ROLE_TABLE,UIA_TableControlTypeId},
    {"Grid cell",XUI_ACCESSIBLE_ROLE_CELL,UIA_DataItemControlTypeId},
    {"Embedded",XUI_ACCESSIBLE_ROLE_EMBEDDED_OBJECT,UIA_PaneControlTypeId}
};
static uint64_t role_id(int role)
{
    size_t i;
    for(i=0;i<sizeof(role_probes)/sizeof(role_probes[0]);i++)
        if(role_probes[i].role==role)return (uint64_t)i+2u;
    return 0;
}
enum { SCROLL_H_PERCENT, SCROLL_V_PERCENT, SCROLL_H_VIEW, SCROLL_V_VIEW,
    SCROLL_H_ENABLED, SCROLL_V_ENABLED, SCROLL_PROPERTY_COUNT };
static PROPERTYID scroll_event_ids[SCROLL_PROPERTY_COUNT]={
    UIA_ScrollHorizontalScrollPercentPropertyId,UIA_ScrollVerticalScrollPercentPropertyId,
    UIA_ScrollHorizontalViewSizePropertyId,UIA_ScrollVerticalViewSizePropertyId,
    UIA_ScrollHorizontallyScrollablePropertyId,UIA_ScrollVerticallyScrollablePropertyId
};
typedef struct uia_event_probe {
    IUIAutomationEventHandler event;
    IUIAutomationPropertyChangedEventHandler property;
    LONG refs,selection_events,range_events,range_bad_type,expand_events,radio_selected,radio_removed;
    LONG64 range_latest;
    LONG radio_property_on,radio_property_off,progress_text_events,progress_range_events;
    LONG toggle_on,toggle_off,toggle_unexpected;
    LONG progress_value_events,progress_value_payload;
    LONG progress_value_available_on,progress_value_available_off;
    LONG progress_range_available_on,progress_range_available_off;
    LONG scroll_counts[SCROLL_PROPERTY_COUNT],scroll_bad_type;
    LONG64 scroll_values[SCROLL_PROPERTY_COUNT];
    LONG window_maximized, window_restored, window_topmost, window_not_topmost;
    LONG window_can_maximize, window_cannot_maximize;
    LONG inventory_events[3][2];
    bool inventory_tracking;
} uia_event_probe;

enum { INVENTORY_SELECTED, INVENTORY_ADDED, INVENTORY_REMOVED };
static const EVENTID inventory_event_ids[] = {UIA_SelectionItem_ElementSelectedEventId,
    UIA_SelectionItem_ElementAddedToSelectionEventId, UIA_SelectionItem_ElementRemovedFromSelectionEventId};
#define EVENT_PROBE(type,member,value) ((uia_event_probe*)((char*)(value)-offsetof(uia_event_probe,member)))
static HRESULT STDMETHODCALLTYPE event_probe_query(IUIAutomationEventHandler* value,REFIID iid,void** out)
{
    uia_event_probe* probe=EVENT_PROBE(IUIAutomationEventHandler,event,value);
    if(!out)return E_POINTER;
    *out=NULL;
    if(IsEqualIID(iid,&IID_IUnknown)||IsEqualIID(iid,&IID_IUIAutomationEventHandler))*out=&probe->event;
    else if(IsEqualIID(iid,&IID_IUIAutomationPropertyChangedEventHandler))*out=&probe->property;
    else return E_NOINTERFACE;
    InterlockedIncrement(&probe->refs);return S_OK;
}
static ULONG STDMETHODCALLTYPE event_probe_addref(IUIAutomationEventHandler* value)
{return (ULONG)InterlockedIncrement(&EVENT_PROBE(IUIAutomationEventHandler,event,value)->refs);}
static ULONG STDMETHODCALLTYPE event_probe_release(IUIAutomationEventHandler* value)
{return (ULONG)InterlockedDecrement(&EVENT_PROBE(IUIAutomationEventHandler,event,value)->refs);}
static HRESULT STDMETHODCALLTYPE event_probe_event(IUIAutomationEventHandler* value,IUIAutomationElement* sender,EVENTID event_id)
{
    uia_event_probe* probe=EVENT_PROBE(IUIAutomationEventHandler,event,value);
    if(event_id==UIA_Selection_InvalidatedEventId)InterlockedIncrement(&probe->selection_events);
    if(event_id==UIA_SelectionItem_ElementSelectedEventId)InterlockedIncrement(&probe->radio_selected);
    if(event_id==UIA_SelectionItem_ElementRemovedFromSelectionEventId)InterlockedIncrement(&probe->radio_removed);
    if(probe->inventory_tracking) {
        BSTR name=NULL;
        if(SUCCEEDED(IUIAutomationElement_get_CurrentName(sender,&name)) && name) {
            int slot=!wcscmp(name,L"Slot 2") ? 0 : !wcscmp(name,L"Slot 13") ? 1 : -1;
            for(int i=0;slot>=0 && i<(int)ARRAYSIZE(inventory_event_ids);++i)
                if(event_id==inventory_event_ids[i]) InterlockedIncrement(&probe->inventory_events[i][slot]);
        }
        SysFreeString(name);
    }
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE property_probe_query(IUIAutomationPropertyChangedEventHandler* value,REFIID iid,void** out)
{return event_probe_query(&EVENT_PROBE(IUIAutomationPropertyChangedEventHandler,property,value)->event,iid,out);}
static ULONG STDMETHODCALLTYPE property_probe_addref(IUIAutomationPropertyChangedEventHandler* value)
{return (ULONG)InterlockedIncrement(&EVENT_PROBE(IUIAutomationPropertyChangedEventHandler,property,value)->refs);}
static ULONG STDMETHODCALLTYPE property_probe_release(IUIAutomationPropertyChangedEventHandler* value)
{return (ULONG)InterlockedDecrement(&EVENT_PROBE(IUIAutomationPropertyChangedEventHandler,property,value)->refs);}
static HRESULT STDMETHODCALLTYPE property_probe_event(IUIAutomationPropertyChangedEventHandler* value,
    IUIAutomationElement* sender,PROPERTYID property_id,VARIANT new_value)
{
    uia_event_probe* probe=EVENT_PROBE(IUIAutomationPropertyChangedEventHandler,property,value);(void)sender;
    if(property_id==UIA_RangeValueValuePropertyId) {
        if(new_value.vt==VT_R8) {
            LONG64 bits;
            memcpy(&bits,&new_value.dblVal,sizeof(bits));
            InterlockedExchange64(&probe->range_latest,bits);
            InterlockedIncrement(&probe->range_events);
        } else InterlockedIncrement(&probe->range_bad_type);
    }
    if(property_id==UIA_RangeValueValuePropertyId && new_value.vt==VT_R8 && new_value.dblVal==60.0)
        InterlockedIncrement(&probe->progress_range_events);
    if(property_id==UIA_ValueValuePropertyId) {
        LONG payload=0;
        if(new_value.vt==VT_BSTR && new_value.bstrVal) {
            if(!wcscmp(new_value.bstrVal,L"50%")) InterlockedIncrement(&probe->progress_text_events);
            if(!wcscmp(new_value.bstrVal,L"Loading 50%")) payload=1;
            if(!wcscmp(new_value.bstrVal,L"Ready 60")) payload=2;
            if(!wcscmp(new_value.bstrVal,L"Done 60")) payload=3;
        }
        InterlockedExchange(&probe->progress_value_payload,payload);
        InterlockedIncrement(&probe->progress_value_events);
    }
    if(property_id==UIA_IsValuePatternAvailablePropertyId && new_value.vt==VT_BOOL)
        InterlockedIncrement(new_value.boolVal ? &probe->progress_value_available_on :
            &probe->progress_value_available_off);
    if(property_id==UIA_IsRangeValuePatternAvailablePropertyId && new_value.vt==VT_BOOL)
        InterlockedIncrement(new_value.boolVal ? &probe->progress_range_available_on :
            &probe->progress_range_available_off);
    if(property_id==UIA_ExpandCollapseExpandCollapseStatePropertyId && new_value.vt==VT_I4)
        InterlockedIncrement(&probe->expand_events);
    if(property_id==UIA_SelectionItemIsSelectedPropertyId && new_value.vt==VT_BOOL)
        InterlockedIncrement(new_value.boolVal?&probe->radio_property_on:&probe->radio_property_off);
    if(property_id==UIA_ToggleToggleStatePropertyId) {
        if(new_value.vt==VT_I4 && new_value.lVal==ToggleState_On) InterlockedIncrement(&probe->toggle_on);
        else if(new_value.vt==VT_I4 && new_value.lVal==ToggleState_Off) InterlockedIncrement(&probe->toggle_off);
        else InterlockedIncrement(&probe->toggle_unexpected);
    }
    if(property_id==UIA_WindowWindowVisualStatePropertyId && new_value.vt==VT_I4) {
        if(new_value.lVal==WindowVisualState_Maximized)InterlockedIncrement(&probe->window_maximized);
        if(new_value.lVal==WindowVisualState_Normal)InterlockedIncrement(&probe->window_restored);
    }
    if(property_id==UIA_WindowIsTopmostPropertyId && new_value.vt==VT_BOOL)
        InterlockedIncrement(new_value.boolVal?&probe->window_topmost:&probe->window_not_topmost);
    if(property_id==UIA_WindowCanMaximizePropertyId && new_value.vt==VT_BOOL)
        InterlockedIncrement(new_value.boolVal?&probe->window_can_maximize:&probe->window_cannot_maximize);
    for(int i=0;i<SCROLL_PROPERTY_COUNT;i++) if(property_id==scroll_event_ids[i]) {
        double number;
        LONG64 bits;
        if(i<SCROLL_H_ENABLED && new_value.vt==VT_R8) number=new_value.dblVal;
        else if(i>=SCROLL_H_ENABLED && new_value.vt==VT_BOOL) number=new_value.boolVal!=VARIANT_FALSE;
        else { InterlockedIncrement(&probe->scroll_bad_type); break; }
        memcpy(&bits,&number,sizeof(bits));
        InterlockedExchange64(&probe->scroll_values[i],bits);
        InterlockedIncrement(&probe->scroll_counts[i]);
        break;
    }
    return S_OK;
}
static IUIAutomationEventHandlerVtbl event_probe_vtbl={event_probe_query,event_probe_addref,event_probe_release,event_probe_event};
static IUIAutomationPropertyChangedEventHandlerVtbl property_probe_vtbl={property_probe_query,property_probe_addref,property_probe_release,property_probe_event};
static int role_count(xui_widget widget,void* user)
{(void)widget;(void)user;return (int)(sizeof(role_probes)/sizeof(role_probes[0]))+1;}
static int role_get(xui_widget widget,int index,xui_accessible_node_t* node,void* user)
{
    probe_data* data=user;(void)widget;
    if(index<0 || index>=(int)(sizeof(role_probes)/sizeof(role_probes[0]))+1)return XUI_ERROR_INVALID_ARGUMENT;
    node->iId=(uint64_t)index+1;node->tBounds=(xui_rect_t){0,0,640,480};
    if(!index){
        node->iRole=XUI_ACCESSIBLE_ROLE_LIST;node->sName="Role matrix";
        node->iState|=XUI_ACCESSIBLE_STATE_MULTISELECTABLE|XUI_ACCESSIBLE_STATE_SELECTION_REQUIRED;
        return XUI_OK;
    }
    node->iParentId=1;node->iRole=role_probes[index-1].role;node->sName=role_probes[index-1].name;
    node->iActions=XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS);
    if(index==1){
        node->iState|=XUI_ACCESSIBLE_STATE_FOCUSED|XUI_ACCESSIBLE_STATE_SELECTABLE;
        if(data->matrix_selected)node->iState|=XUI_ACCESSIBLE_STATE_SELECTED;
        node->iActions|=XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_SELECTION)|
            XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW);
    }else if(node->iRole==XUI_ACCESSIBLE_ROLE_TREE_ITEM){
        node->iState|=data->matrix_expanded?XUI_ACCESSIBLE_STATE_EXPANDED:XUI_ACCESSIBLE_STATE_COLLAPSED;
        node->iActions|=XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_EXPAND)|
            XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_COLLAPSE);
    }else if(node->iRole==XUI_ACCESSIBLE_ROLE_SLIDER){
        node->tRange.iSize=sizeof(node->tRange);node->tRange.fMin=0;node->tRange.fMax=10;
        node->tRange.fValue=data->matrix_value;node->tRange.fStep=.5;node->tRange.fPageStep=2;
        node->iActions|=XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_VALUE);
    }else if(node->iRole==XUI_ACCESSIBLE_ROLE_WINDOW){
        node->iActions|=XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_CLOSE);
    }else if(node->iRole==XUI_ACCESSIBLE_ROLE_TABLE){
        node->iRowCount=3;node->iColumnCount=4;
    }else if(node->iRole==XUI_ACCESSIBLE_ROLE_CELL){
        node->iParentId=role_id(XUI_ACCESSIBLE_ROLE_TABLE);
        node->iRow=1;node->iColumn=2;node->iRowCount=1;node->iColumnCount=2;
    }
    return XUI_OK;
}
static int role_action(xui_widget widget,uint64_t id,int action,const void* payload,void* user)
{
    probe_data* data=user;int index=(int)id-2;(void)widget;
    if(action==XUI_ACCESSIBLE_ACTION_FOCUS)return XUI_OK;
    if(index<0 || index>=(int)(sizeof(role_probes)/sizeof(role_probes[0])))return XUI_ERROR_NOT_FOUND;
    if(index==0 && action==XUI_ACCESSIBLE_ACTION_SET_SELECTION){
        data->matrix_selected=1;
        return xuiWidgetNotifyAccessibility(widget,XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED,id);
    }
    if(index==0 && action==XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW){data->matrix_scrolled++;return XUI_OK;}
    if(role_probes[index].role==XUI_ACCESSIBLE_ROLE_TREE_ITEM &&
        (action==XUI_ACCESSIBLE_ACTION_EXPAND || action==XUI_ACCESSIBLE_ACTION_COLLAPSE)){
        data->matrix_expanded=action==XUI_ACCESSIBLE_ACTION_EXPAND;
        return xuiWidgetNotifyAccessibility(widget,XUI_ACCESSIBLE_EVENT_STATE_CHANGED,id);
    }
    if(role_probes[index].role==XUI_ACCESSIBLE_ROLE_SLIDER && action==XUI_ACCESSIBLE_ACTION_SET_VALUE){
        const xui_accessible_value_t* value=payload;
        if(!value || value->iSize<sizeof(*value) || value->iType!=XUI_ACCESSIBLE_VALUE_NUMBER ||
            value->fNumber<0 || value->fNumber>10)return XUI_ERROR_INVALID_ARGUMENT;
        data->matrix_value=value->fNumber;
        return xuiWidgetNotifyAccessibility(widget,XUI_ACCESSIBLE_EVENT_VALUE_CHANGED,id);
    }
    if(role_probes[index].role==XUI_ACCESSIBLE_ROLE_WINDOW && action==XUI_ACCESSIBLE_ACTION_CLOSE){
        data->matrix_closed++;return XUI_OK;
    }
    return XUI_ERROR_UNSUPPORTED;
}
static void activated(xui_widget w, uint64_t id, const char* resource, void* user)
{ probe_data* data=user; (void)w; (void)id; CHECK(!strcmp(resource,"https://example.invalid")); data->activations++; }
static void notified(xui_context context, xui_widget widget, const xui_accessibility_event_t* event, void* user)
{
    probe_data* data=user; (void)context; (void)widget;
    CHECK(event->iSize==sizeof(*event) && event->iType>=XUI_ACCESSIBLE_EVENT_TREE_CHANGED &&
        event->iType<=XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
    data->callbacks++;
}
static void make_editor(probe_data* data)
{
    xui_doc_editor_desc_t desc={0}; desc.iSize=sizeof(desc); desc.iMode=XUI_DOC_VISUAL;
    desc.tView.iSize=sizeof(desc.tView); desc.tView.pDocument=data->document;
    desc.tView.onActivate=activated; desc.tView.pUser=data;
    CHECK(xuiDocumentEditorCreate(data->context,&desc,&data->editor)==XUI_OK);
    CHECK(xuiSetRootWidget(data->context,data->editor)==XUI_OK);
    CHECK(xuiWidgetSetRect(data->editor,(xui_rect_t){0,0,640,480})==XUI_OK);
    CHECK(xuiLayout(data->context)==XUI_OK);
}
static int readonly_radio_count(xui_widget widget,void* user)
{ (void)widget;(void)user;return 1; }
static int readonly_radio_node(xui_widget widget,int index,xui_accessible_node_t* node,void* user)
{
    (void)user;
    CHECK(index==0);
    node->iId=1;node->iRole=XUI_ACCESSIBLE_ROLE_RADIO_BUTTON;node->sName="Read-only radio";
    node->tBounds=xuiWidgetGetWorldRect(widget);
    node->iState|=XUI_ACCESSIBLE_STATE_READONLY|XUI_ACCESSIBLE_STATE_SELECTABLE|
        XUI_ACCESSIBLE_STATE_SELECTED|XUI_ACCESSIBLE_STATE_CHECKED;
    node->iActions=XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_SELECTION);
    return XUI_OK;
}
static int readonly_radio_action(xui_widget widget,uint64_t id,int action,const void* payload,void* user)
{
    (void)widget;(void)id;(void)payload;(void)user;
    CHECK(action!=XUI_ACCESSIBLE_ACTION_SET_SELECTION);
    return action==XUI_ACCESSIBLE_ACTION_FOCUS?XUI_OK:XUI_ERROR_UNSUPPORTED;
}
static void radio_group_changed(xui_widget group,xui_widget selected,int index,void* user)
{
    probe_data* data=user;
    CHECK(GetCurrentThreadId()==GetWindowThreadProcessId(data->window,NULL));
    CHECK(group==data->group && selected==xuiRadioGroupGetSelectedWidget(group));
    CHECK(index==xuiRadioGroupGetSelectedIndex(group));
    ++data->group_changes;
}
static void standalone_radio_changed(xui_widget widget,int checked,void* user)
{
    probe_data* data=user;
    CHECK(GetCurrentThreadId()==GetWindowThreadProcessId(data->window,NULL));
    CHECK(widget==data->items[STANDALONE] && checked==xuiRadioGetChecked(widget));
    ++data->standalone_changes;
}
static void native_scroll_changed(xui_widget widget,float x,float y,void* user)
{
    probe_data* data=user;(void)x;(void)y;
    CHECK(widget==data->scroll_view && GetCurrentThreadId()==GetWindowThreadProcessId(data->window,NULL));
    ++data->scroll_changes;
    if(data->scroll_destroy_on_change) {
        data->scroll_view=NULL;
        xuiWidgetDestroy(widget);
    }
}
static void native_frame_changed(xui_widget widget,float x,float y,void* user)
{
    probe_data* data=user;
    float actual_x,actual_y;
    CHECK(widget==data->scroll_frame && GetCurrentThreadId()==GetWindowThreadProcessId(data->window,NULL));
    CHECK(xuiScrollFrameGetOffset(widget,&actual_x,&actual_y)==XUI_OK && x==actual_x && y==actual_y);
    ++data->frame_changes;
}
static void native_nested_scroll_changed(xui_widget widget,float x,float y,void* user)
{
    probe_data* data=user;(void)x;(void)y;
    if (widget==data->outer_scroll) ++data->outer_changes;
    else {
        CHECK(widget==data->inner_scroll);
        ++data->inner_changes;
        if(data->nested_action==NESTED_MOVE_TARGET) {
            CHECK(xuiWidgetRemoveFromParent(data->nested_target)==XUI_OK);
            CHECK(xuiWidgetAddChild(xuiScrollViewGetContentWidget(data->outer_scroll),data->nested_target)==XUI_OK);
        } else if(data->nested_action==NESTED_DESTROY_TARGET) {
            xuiWidgetDestroy(data->nested_target);
            data->nested_target=NULL;
        }
    }
}
static void breadcrumb_click(xui_widget widget,int index,int value,void* user)
{
    probe_data* data=user;
    CHECK(widget==data->breadcrumb && index==0 && value==42);
    ++data->breadcrumb_clicks;
}

static void make_radios(probe_data* data)
{
    xui_radio_desc_t desc={0};
    xui_widget card=NULL;
    xuiWidgetDestroy(data->matrix);data->matrix=NULL;
    CHECK(xuiWidgetCreate(data->context,&data->radio_root)==XUI_OK);
    CHECK(xuiSetRootWidget(data->context,data->radio_root)==XUI_OK);
    CHECK(xuiWidgetSetRect(data->radio_root,(xui_rect_t){0,0,640,480})==XUI_OK);
    CHECK(xuiRadioGroupCreate(data->context,&data->group,NULL)==XUI_OK);
    CHECK(xuiWidgetSetAccessibleName(data->group,"Native radio group")==XUI_OK);
    CHECK(xuiWidgetAddChild(data->radio_root,data->group)==XUI_OK);
    CHECK(xuiWidgetSetRect(data->group,(xui_rect_t){10,10,280,200})==XUI_OK);
    desc.iSize=sizeof(desc);desc.sText="First group radio";desc.bChecked=1;
    CHECK(xuiRadioGroupAddOption(data->group,&data->items[GROUP_FIRST],&desc)==XUI_OK);
    desc.sText="Second group radio";desc.bChecked=0;
    CHECK(xuiRadioGroupAddOption(data->group,&data->items[GROUP_SECOND],&desc)==XUI_OK);
    CHECK(xuiCheckCardCreate(data->context,&data->items[GROUP_CARD],NULL)==XUI_OK);
    CHECK(xuiWidgetSetAccessibleName(data->items[GROUP_CARD],"Grouped check card")==XUI_OK);
    CHECK(xuiRadioGroupAddCheckCard(data->group,data->items[GROUP_CARD])==XUI_OK);
    CHECK(xuiPanelCreate(data->context,&data->panel,NULL)==XUI_OK);
    CHECK(xuiWidgetSetAccessibleName(data->panel,"Ordinary panel")==XUI_OK);
    CHECK(xuiWidgetAddChild(data->radio_root,data->panel)==XUI_OK);
    CHECK(xuiWidgetSetRect(data->panel,(xui_rect_t){10,220,280,200})==XUI_OK);
    desc.sText="Standalone radio";
    CHECK(xuiRadioCreate(data->context,&data->items[STANDALONE],&desc)==XUI_OK);
    CHECK(xuiWidgetAddChild(data->panel,data->items[STANDALONE])==XUI_OK);
    CHECK(xuiWidgetSetRect(data->items[STANDALONE],(xui_rect_t){0,0,200,40})==XUI_OK);
    CHECK(xuiCheckCardCreate(data->context,&card,NULL)==XUI_OK);
    data->check_card=card;
    CHECK(xuiWidgetSetAccessibleName(card,"Ungrouped check card")==XUI_OK);
    CHECK(xuiWidgetAddChild(data->panel,card)==XUI_OK);
    CHECK(xuiWidgetSetRect(card,(xui_rect_t){0,130,200,40})==XUI_OK);
    CHECK(xuiWidgetCreate(data->context,&data->items[READONLY])==XUI_OK);
    CHECK(xuiWidgetAddChild(data->radio_root,data->items[READONLY])==XUI_OK);
    CHECK(xuiWidgetSetRect(data->items[READONLY],(xui_rect_t){10,280,200,40})==XUI_OK);
    CHECK(xuiWidgetSetAccessibilityProvider(data->items[READONLY],readonly_radio_count,readonly_radio_node,
        readonly_radio_action,data)==XUI_OK);
    CHECK(xuiRadioGroupGetSelectedWidget(data->group)==data->items[GROUP_FIRST]);
    CHECK(xuiRadioGroupSetChange(data->group,radio_group_changed,data)==XUI_OK);
    CHECK(xuiRadioSetChange(data->items[STANDALONE],standalone_radio_changed,data)==XUI_OK);
    CHECK(xuiUpdate(data->context,0)==XUI_OK);
}
static void native_window_closed(xui_widget widget,void* user)
{
    probe_data* data=(probe_data*)user;
    CHECK(widget==data->xui_window && !xuiWindowIsOpen(widget));
    ++data->window_closes;
}

static int check_card_mutate(probe_data* data, WPARAM operation)
{
    xui_context context=data->context;
    xui_widget card=data->check_card;
    switch(operation) {
    case CARD_CHECK: return xuiCheckCardSetChecked(card,1);
    case CARD_UNCHECK: return xuiCheckCardSetChecked(card,0);
    case CARD_NET_ZERO:
        CHECK(xuiCheckCardSetChecked(card,1)==XUI_OK);
        return xuiCheckCardSetChecked(card,0);
    case CARD_DISABLE: return xuiWidgetSetEnabled(card,0);
    case CARD_ENABLE: return xuiWidgetSetEnabled(card,1);
    case CARD_CHANGE_HIDDEN:
        CHECK(xuiWidgetSetVisible(card,0)==XUI_OK);
        CHECK(xuiCheckCardSetChecked(card,0)==XUI_OK && xuiUpdate(context,0)==XUI_OK);
        return xuiWidgetSetVisible(card,1);
    case CARD_DESTROY:
        data->check_card=NULL;
        return xuiWidgetDestroyChecked(card);
    case CARD_HIDE_PRESS:
    case CARD_HIDE_ANCESTOR_PRESS:
    case CARD_HIDE_KEY: {
        xui_widget hide=operation==CARD_HIDE_ANCESTOR_PRESS?data->panel:card;
        const int left=XUI_POINTER_BUTTON_LEFT;
        const int changes=xuiCheckCardGetChangeCount(card);
        CHECK(!xuiCheckCardGetChecked(card));
        CHECK(xuiLayout(context)==XUI_OK);
        xui_rect_t rect=xuiWidgetGetWorldRect(card);
        float x=rect.fX+rect.fW/2, y=rect.fY+rect.fH/2;
        CHECK(rect.fW>0 && rect.fH>0 && xuiHitTest(context,x,y,XUI_WIDGET_HIT_DEFAULT)==card);
        if(operation==CARD_HIDE_KEY) {
            CHECK(xuiSetFocusWidget(context,card)==XUI_OK);
            CHECK(xuiInputKeyDown(context,XUI_KEY_SPACE,0)==XUI_OK);
        } else {
            CHECK(xuiInputPointerDown(context,x,y,left,left)==XUI_OK);
            CHECK(xuiDispatchPendingEvents(context)==XUI_OK && xuiGetPointerCapture(context)==card);
        }
        CHECK(xuiCheckCardGetState(card)&XUI_WIDGET_STATE_ACTIVE);
        CHECK(xuiWidgetSetVisible(hide,0)==XUI_OK);
        CHECK(xuiGetPointerCapture(context)==NULL && !(xuiCheckCardGetState(card)&XUI_WIDGET_STATE_ACTIVE));
        CHECK(xuiWidgetSetVisible(hide,1)==XUI_OK && xuiLayout(context)==XUI_OK);
        if(operation==CARD_HIDE_KEY) {
            CHECK(xuiSetFocusWidget(context,card)==XUI_OK);
            CHECK(xuiInputKeyUp(context,XUI_KEY_SPACE,0)==XUI_OK);
        } else {
            CHECK(xuiInputPointerUp(context,x,y,left,0)==XUI_OK);
            CHECK(xuiDispatchPendingEvents(context)==XUI_OK);
        }
        CHECK(!xuiCheckCardGetChecked(card) && xuiCheckCardGetChangeCount(card)==changes);
        CHECK(!(xuiCheckCardGetState(card)&XUI_WIDGET_STATE_ACTIVE));
        return XUI_OK;
    }
    default: return XUI_ERROR_INVALID_ARGUMENT;
    }
}

static LRESULT CALLBACK window_proc(HWND window,UINT message,WPARAM wp,LPARAM lp)
{
    probe_data* data=(probe_data*)GetWindowLongPtrW(window,GWLP_USERDATA);
    if(data) switch(message) {
    case CHANGE_MODE: return xuiDocumentViewSetMode(data->editor,(uint32_t)wp);
    case UNDO_DOCUMENT: return xuiDocumentUndo(data->document,NULL);
    case SAME_DOCUMENT: return xuiDocumentViewSetDocument(data->editor,data->document);
    case REPLACE_DOCUMENT: {
        xui_doc_desc_t desc={0}; xui_document next=NULL;
        xui_accessible_node_t before={0},after={0};
        before.iSize=after.iSize=sizeof(before);
        CHECK(xuiWidgetGetAccessibleNode(data->editor,0,&before)==XUI_OK);
        desc.iSize=sizeof(desc);desc.iProfile=XUI_DOCUMENT_MARKDOWN;desc.iMarkdownDialect=XUI_MD_GFM;
        CHECK(xuiDocumentCreate(&desc,&next)==XUI_OK);
        CHECK(xuiDocumentLoadMarkdown(next,markdown,sizeof(markdown)-1)==XUI_OK);
        CHECK(xuiDocumentViewSetDocument(data->editor,next)==XUI_OK);
        xuiDocumentRelease(data->document);data->document=next;
        CHECK(xuiLayout(data->context)==XUI_OK);
        CHECK(xuiWidgetGetAccessibleNode(data->editor,0,&after)==XUI_OK);
        CHECK(before.iId==after.iId && before.iRole==after.iRole);
        return 0;
    }
    case MAKE_ROLE_MATRIX:
        if(data->editor){xuiWidgetDestroy(data->editor);data->editor=NULL;}
        CHECK(xuiWidgetCreate(data->context,&data->matrix)==XUI_OK);
        data->matrix_selected=1;data->matrix_expanded=0;data->matrix_scrolled=0;data->matrix_closed=0;data->matrix_value=3.5;
        CHECK(xuiWidgetSetAccessibilityProvider(data->matrix,role_count,role_get,role_action,data)==XUI_OK);
        CHECK(xuiSetRootWidget(data->context,data->matrix)==XUI_OK);
        CHECK(xuiWidgetSetRect(data->matrix,(xui_rect_t){0,0,640,480})==XUI_OK);
        CHECK(xuiWidgetSetFocusable(data->matrix,1)==XUI_OK);
        CHECK(xuiSetFocusWidget(data->context,data->matrix)==XUI_OK);
        CHECK(xuiLayout(data->context)==XUI_OK);
        return 0;
    case GET_ACTIVATIONS: return data->activations;
    case MAKE_RADIOS: make_radios(data);return 0;
    case CHECK_CARD_MUTATE: return check_card_mutate(data,wp);
    case RADIO_SERVER_STATE: {
        int i, mask=0;
        for(i=GROUP_FIRST;i<=STANDALONE;i++) {
            if(data->items[i] && (i==GROUP_CARD ? xuiCheckCardGetChecked(data->items[i]) :
                xuiRadioGetChecked(data->items[i]))) mask|=1<<i;
        }
        CHECK(mask==(int)wp);
        CHECK(data->group_changes==LOWORD(lp) && data->standalone_changes==HIWORD(lp));
        return 0;
    }
    case RADIO_ENABLE_GROUP: return xuiWidgetSetEnabled(data->group,(int)wp);
    case RADIO_MOVE_SECOND:
        if(wp) return xuiRadioGroupAddRadio(data->group,data->items[GROUP_SECOND]);
        CHECK(xuiWidgetRemoveFromParent(data->items[GROUP_SECOND])==XUI_OK);
        return xuiWidgetAddChild(data->panel,data->items[GROUP_SECOND]);
    case RADIO_DESTROY_SECOND:
        xuiWidgetDestroy(data->items[GROUP_SECOND]);data->items[GROUP_SECOND]=NULL;return 0;
    case RADIO_ROUND_TRIP:
        CHECK(xuiRadioSetChecked(data->items[STANDALONE],1)==XUI_OK);
        CHECK(xuiRadioSetChecked(data->items[STANDALONE],0)==XUI_OK);
        return xuiUpdate(data->context,0);
    case MAKE_CLIPPED_TREE: {
        xui_widget clip=NULL,tree=NULL;
        const xui_tree_view_node_t rows[]={
            {.iId=1,.iParent=-1,.sText="Partly clipped tree row",.bEnabled=1},
            {.iId=2,.iParent=-1,.sText="Fully clipped tree row",.bEnabled=1}
        };
        CHECK(xuiWidgetCreate(data->context,&clip)==XUI_OK);
        CHECK(xuiWidgetAddChild(data->radio_root,clip)==XUI_OK);
        CHECK(xuiWidgetSetRect(clip,(xui_rect_t){320,50,70,28})==XUI_OK);
        CHECK(xuiWidgetSetOverflow(clip,XUI_OVERFLOW_CLIP)==XUI_OK);
        CHECK(xuiTreeViewCreate(data->context,&tree,NULL)==XUI_OK);
        CHECK(xuiWidgetAddChild(clip,tree)==XUI_OK);
        CHECK(xuiWidgetSetRect(tree,(xui_rect_t){5,6,200,100})==XUI_OK);
        CHECK(xuiWidgetSetAccessibleName(tree,"Native clipped tree")==XUI_OK);
        CHECK(xuiTreeViewSetMetrics(tree,22,18,6,1)==XUI_OK);
        CHECK(xuiTreeViewSetNodes(tree,rows,2)==XUI_OK);
        return xuiLayout(data->context);
    }
    case MAKE_NATIVE_LIST: {
        const char* rows[32];
        xui_widget root=xuiGetRootWidget(data->context);
        /* The bridge marks all elements in a hidden native host as offscreen. */
        CHECK(SetWindowPos(window,HWND_TOP,0,0,0,0,
            SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW));
        for(int i=0;i<32;++i) rows[i]="List row";
        rows[0]="Native list selection";
        rows[31]="Native list focus target";
        const xui_list_view_desc_t desc={.iSize=sizeof(desc),.arrItems=rows,.iItemCount=32,
            .iSelected=0,.fItemHeight=20};
        CHECK(xuiListViewCreate(data->context,&data->list,&desc)==XUI_OK);
        CHECK(xuiWidgetAddChild(root,data->list)==XUI_OK);
        CHECK(xuiWidgetSetRect(data->list,(xui_rect_t){12,12,200,100})==XUI_OK);
        CHECK(xuiWidgetSetAccessibleName(data->list,"Native focus list")==XUI_OK);
        return xuiLayout(data->context);
    }
    case NATIVE_LIST_HIDE_FOCUS: return xuiListViewSetScroll(data->list,0);
    case NATIVE_LIST_FOCUS: return xuiListViewGetFocusIndex(data->list);
    case NATIVE_LIST_SCROLL: return (LRESULT)xuiListViewGetScroll(data->list);
    case NATIVE_LIST_FINISH:
        ShowWindow(window,SW_HIDE);
        return xuiWidgetDestroyChecked(data->list);
    case MAKE_NATIVE_SLIDERS: {
        const xui_range_slider_desc_t desc={.iSize=sizeof(desc),.fMin=0,.fMax=100,.fStart=50,.fEnd=85,.fStep=1};
        xui_widget root=xuiGetRootWidget(data->context),slider=NULL;
        CHECK(SetWindowPos(window,HWND_TOP,0,0,0,0,
            SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW));
        CHECK(xuiWidgetCreate(data->context,&data->slider_clip)==XUI_OK);
        CHECK(xuiWidgetAddChild(root,data->slider_clip)==XUI_OK);
        CHECK(xuiWidgetSetRect(data->slider_clip,(xui_rect_t){35,55,90,90})==XUI_OK);
        CHECK(xuiWidgetSetOverflow(data->slider_clip,XUI_OVERFLOW_CLIP)==XUI_OK);
        CHECK(xuiSliderCreate(data->context,&slider,NULL)==XUI_OK);
        CHECK(xuiWidgetAddChild(data->slider_clip,slider)==XUI_OK);
        CHECK(xuiWidgetSetAccessibleName(slider,"Native clipped slider")==XUI_OK);
        CHECK(xuiWidgetSetRect(slider,(xui_rect_t){10,10,160,26})==XUI_OK);
        CHECK(xuiRangeSliderCreate(data->context,&data->range_slider,&desc)==XUI_OK);
        CHECK(xuiWidgetAddChild(data->slider_clip,data->range_slider)==XUI_OK);
        CHECK(xuiWidgetSetAccessibleName(data->range_slider,"Native range slider")==XUI_OK);
        CHECK(xuiWidgetSetRect(data->range_slider,(xui_rect_t){10,50,160,26})==XUI_OK);
        return xuiLayout(data->context);
    }
    case NATIVE_SLIDER_FOCUS:
        CHECK(xuiSetFocusWidget(data->context,data->range_slider)==XUI_OK);
        return xuiUpdate(data->context,0);
    case NATIVE_SLIDER_TAB:
        CHECK(xuiInputKeyDown(data->context,XUI_KEY_TAB,(unsigned)wp)==XUI_OK);
        CHECK(xuiDispatchPendingEvents(data->context)==XUI_OK);
        /* The synthetic gesture ends with no modifiers held. */
        CHECK(xuiInputKeyUp(data->context,XUI_KEY_TAB,0)==XUI_OK);
        return xuiUpdate(data->context,0);
    case NATIVE_SLIDER_NO_FOCUS:
        CHECK(xuiWidgetSetFocusable(data->range_slider,0)==XUI_OK);
        return xuiUpdate(data->context,0);
    case NATIVE_SLIDER_FINISH:
        ShowWindow(window,SW_HIDE);
        return xuiWidgetDestroyChecked(data->slider_clip);
    case NATIVE_RANGE_VALUE_TEST:
        switch(wp) {
        case RANGE_VALUES_FIRST:
            CHECK(xuiRangeSliderSetValues(data->range_slider,60,85)==XUI_OK);
            break;
        case RANGE_VALUES_COALESCE:
            CHECK(xuiRangeSliderSetValues(data->range_slider,55,75)==XUI_OK);
            CHECK(xuiRangeSliderSetValues(data->range_slider,65,85)==XUI_OK);
            break;
        case RANGE_VALUES_BOTH:
            CHECK(xuiRangeSliderSetValues(data->range_slider,55,75)==XUI_OK);
            break;
        case RANGE_VALUES_CLAMP:
            CHECK(xuiRangeSliderSetRange(data->range_slider,0,70)==XUI_OK);
            break;
        case RANGE_VALUES_LIMIT:
            CHECK(xuiRangeSliderSetIntervalLimits(data->range_slider,20,0)==XUI_OK);
            break;
        case RANGE_VALUES_UNLIMIT:
            CHECK(xuiRangeSliderSetIntervalLimits(data->range_slider,0,0)==XUI_OK);
            break;
        case RANGE_VALUES_REVERT:
            CHECK(xuiRangeSliderSetValues(data->range_slider,52,64)==XUI_OK);
            CHECK(xuiRangeSliderSetValues(data->range_slider,50,67)==XUI_OK);
            break;
        case RANGE_VALUES_FLUSH: break;
        case RANGE_VALUES_KEY:
            CHECK(xuiSetFocusWidget(data->context,data->range_slider)==XUI_OK);
            CHECK(xuiInputKeyDown(data->context,XUI_KEY_RIGHT,0)==XUI_OK);
            CHECK(xuiDispatchPendingEvents(data->context)==XUI_OK);
            CHECK(xuiInputKeyUp(data->context,XUI_KEY_RIGHT,0)==XUI_OK);
            break;
        default: CHECK(0);
        }
        return xuiUpdate(data->context,0);
    case MAKE_CLIPPED_PAGERS: {
        static const char* names[]={"Native clipped Page","Native clipped Carousel"};
        static const char* item_names[]={"3","Page 3"};
        for(int i=0;i<2;++i) {
            xui_widget *clip=&data->pager_clips[i], pager=NULL;
            xui_accessible_node_t node={.iSize=sizeof(node)};
            int count;
            CHECK(xuiWidgetCreate(data->context,clip)==XUI_OK);
            CHECK(xuiWidgetAddChild(data->radio_root,*clip)==XUI_OK);
            CHECK(xuiWidgetSetRect(*clip,(xui_rect_t){310,330+44*i,300,42+52*i})==XUI_OK);
            CHECK(xuiWidgetSetOverflow(*clip,XUI_OVERFLOW_CLIP)==XUI_OK);
            if(i==0) {
                CHECK(xuiPageCreate(data->context,&pager,NULL)==XUI_OK);
                CHECK(xuiPageSetPageCount(pager,3)==XUI_OK);
            } else {
                CHECK(xuiCarouselCreate(data->context,&pager,NULL)==XUI_OK);
                CHECK(xuiCarouselSetPageCount(pager,3)==XUI_OK);
                CHECK(xuiCarouselSetIndicatorsVisible(pager,1)==XUI_OK);
            }
            CHECK(xuiWidgetAddChild(*clip,pager)==XUI_OK);
            CHECK(xuiWidgetSetRect(pager,(xui_rect_t){4,4,280,32+52*i})==XUI_OK);
            CHECK(xuiWidgetSetAccessibleName(pager,names[i])==XUI_OK);
            CHECK(xuiLayout(data->context)==XUI_OK);
            count=xuiWidgetGetAccessibleNodeCount(pager);
            for(int index=1;index<count;++index) {
                CHECK(xuiWidgetGetAccessibleNode(pager,index,&node)==XUI_OK);
                if(node.sName!=NULL && strcmp(node.sName,item_names[i])==0) {
                    data->pager_item_x[i]=node.tBounds.fX-xuiWidgetGetWorldRect(*clip).fX;
                    data->pager_item_width[i]=node.tBounds.fW;
                    break;
                }
            }
            CHECK(data->pager_item_x[i]>4 && data->pager_item_width[i]>=4);
        }
        return XUI_OK;
    }
    case CLIP_PAGERS:
        for(int i=0;i<2;++i) {
            xui_rect_t rect=xuiWidgetGetRect(data->pager_clips[i]);
            rect.fW=wp==2 ? 300 : data->pager_item_x[i]+(wp==0 ? data->pager_item_width[i]/2 : 0);
            CHECK(xuiWidgetSetRect(data->pager_clips[i],rect)==XUI_OK);
        }
        return xuiLayout(data->context);
    case MAKE_ACCORDION:
        CHECK(xuiAccordionCreate(data->context,&data->accordion,NULL)==XUI_OK);
        CHECK(xuiWidgetAddChild(data->radio_root,data->accordion)==XUI_OK);
        CHECK(xuiWidgetSetRect(data->accordion,(xui_rect_t){300,140,250,130})==XUI_OK);
        CHECK(xuiWidgetSetAccessibleName(data->accordion,"Native accordion")==XUI_OK);
        CHECK(xuiAccordionAddSection(data->accordion,"Removed header",10,0,NULL)==XUI_OK);
        CHECK(xuiAccordionAddSection(data->accordion,"Kept header",20,0,NULL)==XUI_OK);
        return xuiLayout(data->context);
    case MUTATE_ACCORDION:
        CHECK(xuiAccordionRemoveSection(data->accordion,0)==XUI_OK);
        CHECK(xuiAccordionAddSection(data->accordion,"Replacement header",10,0,NULL)==XUI_OK);
        return xuiLayout(data->context);
    case ACCORDION_EXPANDED_INDEX:
        for(int i=0;i<xuiAccordionGetSectionCount(data->accordion);++i) {
            if(xuiAccordionIsExpanded(data->accordion,i))return i;
        }
        return -1;
    case MAKE_INVENTORY: {
        xui_inventory_grid_layout_t layout={.iSize=sizeof(layout)};
        xui_widget root=data->radio_root ? data->radio_root : xuiGetRootWidget(data->context);
        CHECK(xuiInventoryGridCreate(data->context,&data->inventory,NULL)==XUI_OK);
        CHECK(xuiWidgetAddChild(root,data->inventory)==XUI_OK);
        CHECK(xuiWidgetSetRect(data->inventory,(xui_rect_t){315,265,180,70})==XUI_OK);
        CHECK(xuiWidgetSetAccessibleName(data->inventory,"Native non-focusable inventory")==XUI_OK);
        CHECK(xuiInventoryGridGetLayout(data->inventory,&layout)==XUI_OK);
        layout.iColumns=4;layout.fSlotSize=32;layout.fSlotGap=4;
        layout.iSelectionMode=XUI_INVENTORY_SELECTION_SINGLE;
        CHECK(xuiInventoryGridSetLayout(data->inventory,&layout)==XUI_OK);
        CHECK(xuiInventoryGridSetSlotCount(data->inventory,16)==XUI_OK);
        CHECK(xuiWidgetSetFocusable(data->inventory,0)==XUI_OK);
        CHECK(xuiWidgetCreate(data->context,&data->inventory_focus)==XUI_OK);
        CHECK(xuiWidgetAddChild(root,data->inventory_focus)==XUI_OK);
        CHECK(xuiWidgetSetRect(data->inventory_focus,(xui_rect_t){565,265,40,30})==XUI_OK);
        CHECK(xuiWidgetSetFocusable(data->inventory_focus,1)==XUI_OK);
        CHECK(xuiLayout(data->context)==XUI_OK);
        return xuiSetFocusWidget(data->context,data->inventory_focus);
    }
    case INVENTORY_SELECTION_STATE:
        if(wp) return xuiGetFocusWidget(data->context)==data->inventory_focus ?
            xuiInventoryGridGetCurrent(data->inventory) : -2;
        return xuiGetFocusWidget(data->context)==data->inventory_focus &&
            xuiInventoryGridGetCurrent(data->inventory)==12 && xuiInventoryGridGetSelected(data->inventory,12);
    case INVENTORY_SELECTION_MODE: {
        xui_inventory_grid_layout_t layout={.iSize=sizeof(layout)};
        CHECK(xuiInventoryGridGetLayout(data->inventory,&layout)==XUI_OK);
        layout.iSelectionMode=(int)wp;
        return xuiInventoryGridSetLayout(data->inventory,&layout);
    }
    case INVENTORY_SLOT_COUNT:
        return xuiInventoryGridSetSlotCount(data->inventory,(int)wp);
    case SCROLL_FRAME_TEST:
        switch(wp) {
        case FRAME_CREATE: {
            xui_widget root=xuiGetRootWidget(data->context),child=NULL;
            const xui_scroll_frame_desc_t frame={.iSize=sizeof(frame),.fContentWidth=600,.fContentHeight=560,
                .fWheelStep=25,.iPolicyX=XUI_SCROLLBAR_POLICY_HIDDEN,.iPolicyY=XUI_SCROLLBAR_POLICY_HIDDEN};
            const xui_scroll_view_desc_t view={.iSize=sizeof(view),.fContentWidth=600,.fContentHeight=560};
            CHECK(xuiScrollFrameCreate(data->context,&data->scroll_frame,&frame)==XUI_OK);
            CHECK(xuiWidgetSetAccessibleName(data->scroll_frame,"Native standalone scroll frame")==XUI_OK);
            CHECK(xuiWidgetAddChild(root,data->scroll_frame)==XUI_OK);
            CHECK(xuiWidgetSetRect(data->scroll_frame,(xui_rect_t){10,10,200,160})==XUI_OK);
            CHECK(xuiScrollFrameSetChange(data->scroll_frame,native_frame_changed,data)==XUI_OK);
            CHECK(xuiWidgetCreate(data->context,&child)==XUI_OK);
            CHECK(xuiWidgetSetAccessibleName(child,"Standalone frame child")==XUI_OK);
            CHECK(xuiWidgetAddChild(xuiScrollFrameGetViewportWidget(data->scroll_frame),child)==XUI_OK);
            CHECK(xuiWidgetSetRect(child,(xui_rect_t){10,10,60,24})==XUI_OK);
            CHECK(xuiScrollViewCreate(data->context,&data->frame_test_view,&view)==XUI_OK);
            CHECK(xuiWidgetSetAccessibleName(data->frame_test_view,"Native owning scroll view")==XUI_OK);
            CHECK(xuiWidgetSetAccessibleName(xuiScrollViewGetFrameWidget(data->frame_test_view),
                "Native owned scroll frame")==XUI_OK);
            CHECK(xuiWidgetAddChild(root,data->frame_test_view)==XUI_OK);
            CHECK(xuiWidgetSetRect(data->frame_test_view,(xui_rect_t){230,10,200,160})==XUI_OK);
            break;
        }
        case FRAME_COUNT:
            CHECK(xuiUpdate(data->context,0)==XUI_OK);
            return data->frame_changes;
        case FRAME_OFFSETS:
            CHECK(xuiScrollFrameSetOffset(data->scroll_frame,40,100)==XUI_OK);
            CHECK(xuiScrollFrameSetOffset(data->scroll_frame,100,200)==XUI_OK);
            break;
        case FRAME_REVERT:
            CHECK(xuiScrollFrameSetOffset(data->scroll_frame,110,210)==XUI_OK);
            CHECK(xuiScrollFrameSetOffset(data->scroll_frame,100,200)==XUI_OK);
            break;
        case FRAME_NARROW:
            CHECK(xuiScrollFrameSetContentSize(data->scroll_frame,120,560)==XUI_OK);
            break;
        case FRAME_DISABLE: return xuiWidgetSetEnabled(data->scroll_frame,0);
        case FRAME_ENABLE: return xuiWidgetSetEnabled(data->scroll_frame,1);
        case FRAME_HIDE_WITH_CHANGE:
            CHECK(xuiScrollFrameSetOffset(data->scroll_frame,0,340)==XUI_OK);
            CHECK(xuiWidgetSetVisible(data->scroll_frame,0)==XUI_OK);
            break;
        case FRAME_DESTROY:
            xuiWidgetDestroy(data->scroll_frame);
            xuiWidgetDestroy(data->frame_test_view);
            data->scroll_frame=data->frame_test_view=NULL;
            break;
        default: CHECK(0);
        }
        CHECK(xuiLayout(data->context)==XUI_OK);
        return xuiUpdate(data->context,0);
    case MAKE_SCROLL_VIEW: {
        xui_scroll_view_desc_t view={.iSize=sizeof(view),.fContentWidth=600,.fContentHeight=800,
            .fWheelStep=20,.iPolicyX=XUI_SCROLLBAR_POLICY_HIDDEN,.iPolicyY=XUI_SCROLLBAR_POLICY_HIDDEN};
        xui_scrollbar_desc_t bar={.iSize=sizeof(bar),.iOrientation=XUI_ORIENTATION_HORIZONTAL};
        xui_widget scrollbar=NULL, child=NULL;
        CHECK(xuiScrollViewCreate(data->context,&data->scroll_view,&view)==XUI_OK);
        CHECK(xuiWidgetSetAccessibleName(data->scroll_view,"Native scroll view")==XUI_OK);
        CHECK(xuiWidgetAddChild(data->radio_root,data->scroll_view)==XUI_OK);
        CHECK(xuiWidgetSetRect(data->scroll_view,(xui_rect_t){320,100,200,160})==XUI_OK);
        CHECK(xuiWidgetCreate(data->context,&child)==XUI_OK);
        CHECK(xuiWidgetSetAccessibleName(child,"Native scroll child")==XUI_OK);
        CHECK(xuiWidgetAddChild(xuiScrollViewGetContentWidget(data->scroll_view),child)==XUI_OK);
        CHECK(xuiWidgetSetRect(child,(xui_rect_t){360,450,80,24})==XUI_OK);
        CHECK(xuiScrollBarCreate(data->context,&scrollbar,&bar)==XUI_OK);
        CHECK(xuiWidgetSetAccessibleName(scrollbar,"Native horizontal scrollbar")==XUI_OK);
        CHECK(xuiWidgetAddChild(data->radio_root,scrollbar)==XUI_OK);
        CHECK(xuiWidgetSetRect(scrollbar,(xui_rect_t){320,290,200,16})==XUI_OK);
        bar.iOrientation=XUI_ORIENTATION_VERTICAL;
        CHECK(xuiScrollBarCreate(data->context,&scrollbar,&bar)==XUI_OK);
        CHECK(xuiWidgetSetAccessibleName(scrollbar,"Native vertical scrollbar")==XUI_OK);
        CHECK(xuiWidgetAddChild(data->radio_root,scrollbar)==XUI_OK);
        CHECK(xuiWidgetSetRect(scrollbar,(xui_rect_t){530,100,16,160})==XUI_OK);
        CHECK(xuiLayout(data->context)==XUI_OK);
        return xuiScrollViewSetChange(data->scroll_view,native_scroll_changed,data);
    }
    case SCROLL_SERVER_ENABLE: return xuiWidgetSetEnabled(data->scroll_view,(int)wp);
    case SCROLL_SERVER_NARROW:
        CHECK(xuiScrollViewSetContentSize(data->scroll_view,120,800)==XUI_OK);
        return xuiLayout(data->context);
    case SCROLL_SERVER_CHANGE_COUNT: return data->scroll_changes;
    case SCROLL_SERVER_DESTROY_ON_CHANGE: data->scroll_destroy_on_change=1;return XUI_OK;
    case SCROLL_NOTIFY:
        switch(wp) {
        case SCROLL_NOTIFY_RESET:
            CHECK(xuiScrollViewSetContentSize(data->scroll_view,600,800)==XUI_OK);
            CHECK(xuiScrollViewSetOffset(data->scroll_view,0,0)==XUI_OK);
            break;
        case SCROLL_NOTIFY_OFFSETS:
            CHECK(xuiScrollViewSetOffset(data->scroll_view,40,100)==XUI_OK);
            CHECK(xuiScrollViewSetOffset(data->scroll_view,100,320)==XUI_OK);
            break;
        case SCROLL_NOTIFY_NOOP:
            CHECK(xuiScrollViewSetOffset(data->scroll_view,110,330)==XUI_OK);
            CHECK(xuiScrollViewSetOffset(data->scroll_view,100,320)==XUI_OK);
            CHECK(xuiScrollViewSetOffset(data->scroll_view,100,320)==XUI_OK);
            break;
        case SCROLL_NOTIFY_WHEEL:
            CHECK(xuiInputPointerWheel(data->context,350,140,0,-1,0)==XUI_OK);
            CHECK(xuiDispatchPendingEvents(data->context)==XUI_OK);
            break;
        case SCROLL_NOTIFY_NARROW:
            CHECK(xuiScrollViewSetContentSize(data->scroll_view,120,800)==XUI_OK);
            break;
        case SCROLL_NOTIFY_RESIZE:
            CHECK(xuiWidgetSetRect(data->scroll_view,(xui_rect_t){320,100,200,200})==XUI_OK);
            break;
        case SCROLL_NOTIFY_SHORT:
            CHECK(xuiScrollViewSetContentSize(data->scroll_view,120,160)==XUI_OK);
            break;
        case SCROLL_NOTIFY_RESTORE_VERTICAL:
            CHECK(xuiScrollViewSetContentSize(data->scroll_view,120,800)==XUI_OK);
            CHECK(xuiScrollViewSetOffset(data->scroll_view,0,150)==XUI_OK);
            break;
        default: CHECK(0);
        }
        CHECK(xuiLayout(data->context)==XUI_OK);
        return xuiUpdate(data->context,0);
    case MAKE_NESTED_SCROLL: {
        const xui_scroll_view_desc_t desc={.iSize=sizeof(desc),.fContentWidth=1000,
            .fContentHeight=1000,.iPolicyX=XUI_SCROLLBAR_POLICY_HIDDEN,.iPolicyY=XUI_SCROLLBAR_POLICY_HIDDEN};
        xui_widget wide=NULL;
        CHECK(xuiScrollViewCreate(data->context,&data->outer_scroll,&desc)==XUI_OK);
        CHECK(xuiWidgetSetAccessibleName(data->outer_scroll,"Outer native scroll view")==XUI_OK);
        CHECK(xuiWidgetAddChild(data->radio_root,data->outer_scroll)==XUI_OK);
        CHECK(xuiWidgetSetRect(data->outer_scroll,(xui_rect_t){260,140,180,140})==XUI_OK);
        CHECK(xuiScrollViewCreate(data->context,&data->inner_scroll,&desc)==XUI_OK);
        CHECK(xuiWidgetSetAccessibleName(data->inner_scroll,"Inner native scroll view")==XUI_OK);
        CHECK(xuiWidgetAddChild(xuiScrollViewGetContentWidget(data->outer_scroll),data->inner_scroll)==XUI_OK);
        CHECK(xuiWidgetSetRect(data->inner_scroll,(xui_rect_t){500,520,220,160})==XUI_OK);
        CHECK(xuiWidgetCreate(data->context,&data->nested_target)==XUI_OK);
        CHECK(xuiWidgetSetAccessibleName(data->nested_target,"Nested scroll target")==XUI_OK);
        CHECK(xuiWidgetAddChild(xuiScrollViewGetContentWidget(data->inner_scroll),data->nested_target)==XUI_OK);
        CHECK(xuiWidgetSetRect(data->nested_target,(xui_rect_t){480,530,70,24})==XUI_OK);
        CHECK(xuiWidgetCreate(data->context,&wide)==XUI_OK);
        CHECK(xuiWidgetSetAccessibleName(wide,"Oversized scroll target")==XUI_OK);
        CHECK(xuiWidgetAddChild(xuiScrollViewGetContentWidget(data->inner_scroll),wide)==XUI_OK);
        CHECK(xuiWidgetSetRect(wide,(xui_rect_t){230,300,400,300})==XUI_OK);
        CHECK(xuiScrollViewSetChange(data->inner_scroll,native_nested_scroll_changed,data)==XUI_OK);
        CHECK(xuiScrollViewSetChange(data->outer_scroll,native_nested_scroll_changed,data)==XUI_OK);
        return xuiLayout(data->context);
    }
    case NESTED_SCROLL_RESET:
        if(data->nested_action==NESTED_MOVE_TARGET) {
            CHECK(xuiWidgetRemoveFromParent(data->nested_target)==XUI_OK);
            CHECK(xuiWidgetAddChild(xuiScrollViewGetContentWidget(data->inner_scroll),data->nested_target)==XUI_OK);
        }
        CHECK(xuiScrollViewSetOffset(data->inner_scroll,0,0)==XUI_OK);
        CHECK(xuiScrollViewSetOffset(data->outer_scroll,0,0)==XUI_OK);
        data->inner_changes=data->outer_changes=0;
        data->nested_action=(int)wp;
        return XUI_OK;
    case NESTED_SCROLL_CHANGE_COUNT: return wp ? data->outer_changes : data->inner_changes;
    case MAKE_PROGRESS: {
        const xui_progress_desc_t desc={.iSize=sizeof(desc),.fMin=10,.fMax=110,.fValue=35};
        CHECK(xuiProgressCreate(data->context,&data->progress,&desc)==XUI_OK);
        CHECK(xuiWidgetSetAccessibleName(data->progress,"Native progress")==XUI_OK);
        CHECK(xuiWidgetAddChild(xuiGetRootWidget(data->context),data->progress)==XUI_OK);
        CHECK(xuiWidgetSetRect(data->progress,(xui_rect_t){360,20,200,24})==XUI_OK);
        return xuiLayout(data->context);
    }
    case PROGRESS_MODE: return xuiProgressSetIndeterminate(data->progress,(int)wp);
    case PROGRESS_TEXT: return xuiProgressSetTextTemplate(data->progress,wp ? "%1.0f%%" : "");
    case PROGRESS_VALUE:
        CHECK(xuiProgressSetValue(data->progress,(float)wp)==XUI_OK);
        return xuiUpdate(data->context,0);
    case PROGRESS_SUBPIXEL_VALUE: {
        const xui_rect_t before=xuiProgressGetFillRect(data->progress);
        CHECK(xuiProgressSetValue(data->progress,(float)wp/8.0f)==XUI_OK);
        const xui_rect_t after=xuiProgressGetFillRect(data->progress);
        CHECK(before.fW>0 && before.fX==after.fX && before.fY==after.fY &&
            before.fW==after.fW && before.fH==after.fH);
        return xuiUpdate(data->context,0);
    }
    case PROGRESS_SUBPIXEL_CLAMP: {
        const xui_rect_t before=xuiProgressGetFillRect(data->progress);
        CHECK(before.fW>0 && xuiProgressGetValue(data->progress)==110);
        CHECK(xuiProgressSetRange(data->progress,10,109.875f)==XUI_OK);
        CHECK(xuiProgressGetValue(data->progress)==109.875f);
        CHECK(xuiProgressSetRange(data->progress,10,110)==XUI_OK);
        const xui_rect_t after=xuiProgressGetFillRect(data->progress);
        CHECK(before.fX==after.fX && before.fY==after.fY && before.fW==after.fW && before.fH==after.fH);
        return xuiUpdate(data->context,0);
    }
    case PROGRESS_REFRESH_TEXT: {
        const char* templates[]={"Loading %1.0f%%","Loading 50%%","Ready {value}","Done {value}"};
        CHECK(wp<sizeof(templates)/sizeof(templates[0]));
        CHECK(xuiProgressSetTextTemplate(data->progress,templates[wp])==XUI_OK);
        return xuiUpdate(data->context,0);
    }
    case PROGRESS_ROUNDTRIP:
        CHECK(xuiProgressSetTextTemplate(data->progress,"")==XUI_OK);
        CHECK(xuiProgressSetValue(data->progress,70)==XUI_OK);
        CHECK(xuiProgressSetValue(data->progress,60)==XUI_OK);
        CHECK(xuiProgressSetTextTemplate(data->progress,"Done {value}")==XUI_OK);
        return xuiUpdate(data->context,0);
    case PROGRESS_TEXT_STYLE: {
        const xui_style_property_t props[]={
            {.iSize=sizeof(props[0]),.sName="progress.text_color",
                .tValue={.iSize=sizeof(xui_style_value_t),.iType=XUI_STYLE_VALUE_COLOR,
                    .iColor=wp==PROGRESS_TEXT_OPAQUE ? 0x008844ff : 0}},
            {.iSize=sizeof(props[0]),.sName="progress.fill_text_color",
                .tValue={.iSize=sizeof(xui_style_value_t),.iType=XUI_STYLE_VALUE_COLOR,.iColor=0}}
        };
        CHECK((wp==PROGRESS_TEXT_DEFAULT ? xuiWidgetSetInlineStyle(data->progress,NULL,0) :
            xuiWidgetSetInlineStyle(data->progress,props,wp==PROGRESS_TEXT_HIDDEN ? 2 : 1))==XUI_OK);
        return xuiUpdate(data->context,0);
    }
    case MAKE_BUTTON: {
        const xui_button_desc_t desc={.iSize=sizeof(desc),.sText="Native action button"};
        CHECK(xuiButtonCreate(data->context,&data->button,&desc)==XUI_OK);
        CHECK(xuiWidgetAddChild(xuiGetRootWidget(data->context),data->button)==XUI_OK);
        CHECK(xuiWidgetSetRect(data->button,(xui_rect_t){380,52,160,30})==XUI_OK);
        return xuiLayout(data->context);
    }
    case BUTTON_SELECTABLE: return xuiButtonSetSelectable(data->button,(int)wp);
    case BUTTON_ENABLED: return xuiWidgetSetEnabled(data->button,(int)wp);
    case BUTTON_CLICKS: return xuiButtonGetClickCount(data->button);
    case DESTROY_BUTTON: {
        int status=xuiWidgetDestroyChecked(data->button);
        data->button=NULL;
        return status;
    }
    case GET_MATRIX_CLOSED: return data->matrix_closed;
    case GET_CALLBACKS: CHECK(xuiUpdate(data->context,0)==XUI_OK); return data->callbacks;
    case DESTROY_EDITOR: xuiWidgetDestroy(data->editor); data->editor=NULL; return 0;
    case RECREATE_EDITOR: make_editor(data); return 0;
    case MAKE_BREADCRUMB: {
        const xui_breadcrumb_item_t items[]={{"Native parent folder",1,42},{"Native current folder",0,43}};
        const xui_breadcrumb_desc_t desc={.iSize=sizeof(desc),.pItems=items,.iItemCount=2,.fPaddingX=8};
        CHECK(xuiBreadcrumbCreate(data->context,&data->breadcrumb,&desc)==XUI_OK);
        CHECK(xuiWidgetSetAccessibleName(data->breadcrumb,"Native breadcrumb")==XUI_OK);
        CHECK(xuiWidgetAddChild(data->radio_root,data->breadcrumb)==XUI_OK);
        CHECK(xuiWidgetSetRect(data->breadcrumb,(xui_rect_t){310,380,300,38})==XUI_OK);
        CHECK(xuiBreadcrumbSetClick(data->breadcrumb,breadcrumb_click,data)==XUI_OK);
        return xuiLayout(data->context);
    }
    case CLIP_BREADCRUMB:
        CHECK(xuiWidgetSetRect(data->breadcrumb,(xui_rect_t){310,380,wp==1 ? 1 : wp==2 ? 46 : 300,38})==XUI_OK);
        return xuiLayout(data->context);
    case BREADCRUMB_CLICKS: return data->breadcrumb_clicks;
    case DESTROY_BREADCRUMB: return xuiWidgetDestroyChecked(data->breadcrumb);
    case MAKE_NATIVE_WINDOW: {
        const xui_window_desc_t desc={.iSize=sizeof(desc),.sTitle="Native XUI frame"};
        /* ElementFromPoint requires a visible native host, unlike tree queries. */
        CHECK(SetWindowPos(window,HWND_TOPMOST,0,0,0,0,
            SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW));
        CHECK(xuiWindowCreate(data->context,&data->xui_window,&desc)==XUI_OK);
        CHECK(xuiWidgetSetRect(data->xui_window,(xui_rect_t){34,40,250,180})==XUI_OK);
        CHECK(xuiWindowSetClose(data->xui_window,native_window_closed,data)==XUI_OK);
        return xuiLayout(data->context);
    }
    case COLLAPSE_NATIVE_WINDOW:
        CHECK(xuiWindowSetCollapsed(data->xui_window,(int)wp)==XUI_OK);
        return xuiLayout(data->context);
    case NATIVE_WINDOW_CHROME:
        CHECK(xuiWindowSetChrome(data->xui_window,50.0f,2.0f,6.0f,20.0f)==XUI_OK);
        return xuiLayout(data->context);
    case NATIVE_WINDOW_SHOW_CLOSE: return xuiWindowSetShowClose(data->xui_window,(int)wp);
    case NATIVE_WINDOW_CLOSES: return data->window_closes;
    case NATIVE_WINDOW_PROJECTION:
        return xuiInternalNativeAccessibilityBind(data->context,window,
            wp ? (xui_rect_t){9,13,800,600} : (xui_rect_t){0,0,640,480});
    case NATIVE_WINDOW_MAX_POLICY:
        CHECK(xuiWindowSetShowMaximize(data->xui_window,(wp&1)!=0)==XUI_OK);
        CHECK(xuiWindowSetResizable(data->xui_window,(wp&2)!=0)==XUI_OK);
        CHECK(xuiWindowSetShowTitleBar(data->xui_window,(wp&4)!=0)==XUI_OK);
        return XUI_OK;
    case NATIVE_WINDOW_TOPMOST: return xuiWindowSetTopMost(data->xui_window,(int)wp);
    case NATIVE_WINDOW_ENABLE: return xuiWidgetSetEnabled(data->xui_window,(int)wp);
    case NATIVE_WINDOW_ROUND_TRIP:
        CHECK(xuiWindowSetMaximized(data->xui_window,1)==XUI_OK);
        return xuiWindowSetMaximized(data->xui_window,0);
    case NATIVE_WINDOW_MODAL:
        if (wp) {
            const xui_msgbox_desc_t desc={.iSize=sizeof(desc),.sTitle="Native modal message",
                .sMessage="Blocks the underlying XUI window.",.bHasModal=1,.bModal=1};
            CHECK(xuiMsgBoxShow(data->context,&data->modal_box,&desc)==XUI_OK);
            return xuiLayout(data->context);
        }
        CHECK(xuiMsgBoxDestroyChecked(data->modal_box)==XUI_OK);
        data->modal_box=NULL;
        return xuiLayout(data->context);
    case DESTROY_NATIVE_WINDOW:
        ShowWindow(window,SW_HIDE);
        return xuiWidgetDestroyChecked(data->xui_window);
    case MAKE_COVER_WINDOW: {
        const xui_window_desc_t desc={.iSize=sizeof(desc),.sTitle="Native covering frame",.bTopMost=1};
        CHECK(xuiWindowCreate(data->context,&data->cover_window,&desc)==XUI_OK);
        CHECK(xuiWidgetSetRect(data->cover_window,(xui_rect_t){34,40,240,170})==XUI_OK);
        return xuiLayout(data->context);
    }
    case HIDE_COVER_WINDOW: return xuiWidgetSetVisible(data->cover_window,0);
    case DESTROY_COVER_WINDOW: return xuiWidgetDestroyChecked(data->cover_window);
    case DESTROY_CONTEXT: xuiDestroy(data->context); data->context=NULL; data->editor=NULL; return 0;
    default: break;
    }
    return DefWindowProcW(window,message,wp,lp);
}
static IUIAutomationElement* find(IUIAutomation* client,IUIAutomationElement* root,PROPERTYID id,VARIANT value)
{
    IUIAutomationCondition* condition=NULL; IUIAutomationElement* element=NULL;
    HR(IUIAutomation_CreatePropertyCondition(client,id,value,&condition));
    HR(IUIAutomationElement_FindFirst(root,TreeScope_Descendants,condition,&element));
    IUIAutomationCondition_Release(condition); CHECK(element); return element;
}
static IUIAutomationElement* by_type(IUIAutomation* client,IUIAutomationElement* root,int type)
{ VARIANT value; VariantInit(&value); value.vt=VT_I4; value.lVal=type; return find(client,root,UIA_ControlTypePropertyId,value); }
static IUIAutomationElement* by_name(IUIAutomation* client,IUIAutomationElement* root,const wchar_t* name)
{
    VARIANT value; IUIAutomationElement* result; VariantInit(&value); value.vt=VT_BSTR; value.bstrVal=SysAllocString(name);
    CHECK(value.bstrVal); result=find(client,root,UIA_NamePropertyId,value); VariantClear(&value); return result;
}
static void named(IUIAutomationElement* element,const wchar_t* expected)
{ BSTR value=NULL; HR(IUIAutomationElement_get_CurrentName(element,&value)); CHECK(value && !wcscmp(value,expected)); SysFreeString(value); }
static void button_cases(IUIAutomation* client,IUIAutomationElement* host,HWND window)
{
    IUIAutomationElement* button;
    IUIAutomationInvokePattern* invoke=NULL;
    IUIAutomationTogglePattern* toggle=NULL;
    IUnknown* pattern=NULL;
    CONTROLTYPEID type=0;
    enum ToggleState state=ToggleState_Indeterminate;
    BOOL enabled=TRUE;
    CHECK(SendMessageW(window,MAKE_BUTTON,0,0)==XUI_OK);
    button=by_name(client,host,L"Native action button");
    HR(IUIAutomationElement_get_CurrentControlType(button,&type));CHECK(type==UIA_ButtonControlTypeId);
    HR(IUIAutomationElement_GetCurrentPattern(button,UIA_InvokePatternId,(IUnknown**)&invoke));CHECK(invoke);
    HR(IUIAutomationElement_GetCurrentPattern(button,UIA_TogglePatternId,&pattern));CHECK(!pattern);
    HR(IUIAutomationInvokePattern_Invoke(invoke));
    CHECK(SendMessageW(window,BUTTON_CLICKS,0,0)==1);

    CHECK(SendMessageW(window,BUTTON_SELECTABLE,TRUE,0)==XUI_OK);
    HR(IUIAutomationElement_GetCurrentPattern(button,UIA_TogglePatternId,(IUnknown**)&toggle));CHECK(toggle);
    HR(IUIAutomationTogglePattern_get_CurrentToggleState(toggle,&state));CHECK(state==ToggleState_Off);
    HR(IUIAutomationTogglePattern_Toggle(toggle));
    HR(IUIAutomationTogglePattern_get_CurrentToggleState(toggle,&state));CHECK(state==ToggleState_On);
    CHECK(SendMessageW(window,BUTTON_CLICKS,0,0)==2);
    CHECK(SendMessageW(window,BUTTON_ENABLED,FALSE,0)==XUI_OK);
    HR(IUIAutomationElement_get_CurrentIsEnabled(button,&enabled));CHECK(!enabled);
    CHECK(IUIAutomationTogglePattern_Toggle(toggle)==(HRESULT)UIA_E_ELEMENTNOTENABLED);
    CHECK(IUIAutomationInvokePattern_Invoke(invoke)==(HRESULT)UIA_E_ELEMENTNOTENABLED);
    CHECK(SendMessageW(window,BUTTON_CLICKS,0,0)==2);

    CHECK(SendMessageW(window,BUTTON_ENABLED,TRUE,0)==XUI_OK);
    CHECK(SendMessageW(window,BUTTON_SELECTABLE,FALSE,0)==XUI_OK);
    HR(IUIAutomationElement_GetCurrentPattern(button,UIA_TogglePatternId,&pattern));CHECK(!pattern);
    HR(IUIAutomationInvokePattern_Invoke(invoke));
    CHECK(SendMessageW(window,BUTTON_CLICKS,0,0)==3);
    CHECK(SendMessageW(window,DESTROY_BUTTON,0,0)==XUI_OK);
    CHECK(IUIAutomationInvokePattern_Invoke(invoke)==(HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
    IUIAutomationTogglePattern_Release(toggle);
    IUIAutomationInvokePattern_Release(invoke);
    IUIAutomationElement_Release(button);
    puts("Actual UIA Button: Invoke, selectable Toggle, disabled actions and stale provider passed");
}
static void radio_current(IUIAutomationSelectionItemPattern* item,BOOL expected)
{
    BOOL selected=!expected;
    HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(item,&selected));CHECK(selected==expected);
}
static void radio_container(IUIAutomation* client,IUIAutomationSelectionItemPattern* item,
    IUIAutomationElement* expected)
{
    IUIAutomationElement* container=NULL;BOOL same=FALSE;
    HR(IUIAutomationSelectionItemPattern_get_CurrentSelectionContainer(item,&container));
    if(expected) {
        CHECK(container);
        HR(IUIAutomation_CompareElements(client,container,expected,&same));CHECK(same);
        IUIAutomationElement_Release(container);
    } else CHECK(!container);
}
static int group_selection_matches(IUIAutomation* client,IUIAutomationSelectionPattern* group,
    IUIAutomationElement* expected)
{
    IUIAutomationElementArray* selected=NULL;
    IUIAutomationElement* item=NULL;int count=0;BOOL same=FALSE;
    HR(IUIAutomationSelectionPattern_GetCurrentSelection(group,&selected));
    if(selected) HR(IUIAutomationElementArray_get_Length(selected,&count));
    if(expected && count==1) {
        HR(IUIAutomationElementArray_GetElement(selected,0,&item));CHECK(item);
        HR(IUIAutomation_CompareElements(client,item,expected,&same));
        IUIAutomationElement_Release(item);
    } else same=!expected && count==0;
    if(selected) IUIAutomationElementArray_Release(selected);
    return same;
}
static void radio_server_state(HWND window,int mask,int group_changes,int solo_changes)
{
    CHECK(SendMessageW(window,RADIO_SERVER_STATE,(WPARAM)mask,MAKELPARAM(group_changes,solo_changes))==0);
}
static void radio_events(HWND window,uia_event_probe* events,LONG selected,LONG removed,LONG on,LONG off)
{
    DWORD started=GetTickCount();
    (void)SendMessageW(window,GET_CALLBACKS,0,0);
    while(InterlockedCompareExchange(&events->radio_selected,0,0)<selected ||
          InterlockedCompareExchange(&events->radio_removed,0,0)<removed ||
          InterlockedCompareExchange(&events->radio_property_on,0,0)<on ||
          InterlockedCompareExchange(&events->radio_property_off,0,0)<off) {
        if(GetTickCount()-started>=3000) break;
        Sleep(10);
    }
    CHECK(InterlockedCompareExchange(&events->radio_selected,0,0)==selected);
    CHECK(InterlockedCompareExchange(&events->radio_removed,0,0)==removed);
    CHECK(InterlockedCompareExchange(&events->radio_property_on,0,0)==on);
    CHECK(InterlockedCompareExchange(&events->radio_property_off,0,0)==off);
}

static void check_card_cases(IUIAutomation* client,IUIAutomationElement* card,HWND window)
{
    enum { CARD_NATIVE_TOGGLE=-1 };
    const struct { int action, on, off; enum ToggleState final; const char* name; } cases[]={
        {CARD_NATIVE_TOGGLE,1,0,ToggleState_On,"native Toggle"},
        {CARD_CHECK,0,0,ToggleState_On,"unchanged check"},
        {CARD_DISABLE,0,0,ToggleState_On,"disabled without toggling"},
        {CARD_UNCHECK,0,1,ToggleState_Off,"programmatic uncheck while disabled"},
        {CARD_ENABLE,0,0,ToggleState_Off,"enabled without toggling"},
        {CARD_NET_ZERO,0,0,ToggleState_Off,"batched round trip"},
        {CARD_HIDE_PRESS,0,0,ToggleState_Off,"hide and show before pointer up"},
        {CARD_HIDE_ANCESTOR_PRESS,0,0,ToggleState_Off,"hide ancestor before pointer up"},
        {CARD_HIDE_KEY,0,0,ToggleState_Off,"hide and refocus before key up"},
        {CARD_NATIVE_TOGGLE,1,0,ToggleState_On,"fresh native Toggle after cancellations"},
        {CARD_CHANGE_HIDDEN,0,0,ToggleState_Off,"change while hidden then show"}
    };
    IUIAutomationTogglePattern* toggle=NULL;
    uia_event_probe events={0};
    PROPERTYID property=UIA_ToggleToggleStatePropertyId;
    int failures=0;
    HR(IUIAutomationElement_GetCurrentPattern(card,UIA_TogglePatternId,(IUnknown**)&toggle));
    CHECK(toggle);
    events.event.lpVtbl=&event_probe_vtbl;events.property.lpVtbl=&property_probe_vtbl;events.refs=1;
    HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client,card,TreeScope_Element,
        NULL,&events.property,&property,1));
    for(size_t i=0;i<sizeof(cases)/sizeof(cases[0]);i++) {
        enum ToggleState state=ToggleState_Indeterminate;
        LONG on,off,unexpected;
        InterlockedExchange(&events.toggle_on,0);InterlockedExchange(&events.toggle_off,0);
        InterlockedExchange(&events.toggle_unexpected,0);
        if(cases[i].action==CARD_NATIVE_TOGGLE) HR(IUIAutomationTogglePattern_Toggle(toggle));
        else CHECK(SendMessageW(window,CHECK_CARD_MUTATE,cases[i].action,0)==XUI_OK);
        CHECK(SendMessageW(window,GET_CALLBACKS,0,0)>=0);
        if(cases[i].action==CARD_DISABLE) {
            IUIAutomationTogglePattern* disabled_toggle=NULL;
            CHECK(IUIAutomationTogglePattern_Toggle(toggle)==(HRESULT)UIA_E_ELEMENTNOTENABLED);
            HR(IUIAutomationElement_GetCurrentPattern(card,UIA_TogglePatternId,(IUnknown**)&disabled_toggle));
            if(disabled_toggle) IUIAutomationTogglePattern_Release(disabled_toggle);
            else { puts("CheckCard disabled: Toggle pattern missing"); ++failures; }
        }
        HR(IUIAutomationTogglePattern_get_CurrentToggleState(toggle,&state));
        if(state!=cases[i].final) {
            printf("CheckCard %s: current state=%d expected=%d\n",cases[i].name,state,cases[i].final);
            ++failures;
        }
        DWORD started=GetTickCount();
        while((InterlockedCompareExchange(&events.toggle_on,0,0)<cases[i].on ||
               InterlockedCompareExchange(&events.toggle_off,0,0)<cases[i].off) &&
              GetTickCount()-started<2000) Sleep(10);
        Sleep(140);
        on=InterlockedCompareExchange(&events.toggle_on,0,0);
        off=InterlockedCompareExchange(&events.toggle_off,0,0);
        unexpected=InterlockedCompareExchange(&events.toggle_unexpected,0,0);
        printf("CheckCard %s: ToggleState On=%ld Off=%ld invalid=%ld (expected %d/%d/0)\n",
            cases[i].name,on,off,unexpected,cases[i].on,cases[i].off);
        if(on!=cases[i].on || off!=cases[i].off || unexpected!=0) ++failures;
    }
    HR(IUIAutomation_RemovePropertyChangedEventHandler(client,card,&events.property));
    CHECK(SendMessageW(window,CHECK_CARD_MUTATE,CARD_DESTROY,0)==XUI_OK);
    CHECK(IUIAutomationTogglePattern_Toggle(toggle)==(HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
    IUIAutomationTogglePattern_Release(toggle);
    printf("CheckCard native events: %zu cases, %d failures\n",sizeof(cases)/sizeof(cases[0]),failures);
    CHECK(failures==0);
}

static void radio_cases(IUIAutomation* client,IUIAutomationElement* host,HWND window)
{
    static const wchar_t* names[]={L"First group radio",L"Second group radio",L"Grouped check card",
        L"Standalone radio",L"Read-only radio"};
    IUIAutomationElement *group,*elements[PROBE_COUNT],*card,*panel;
    IUIAutomationSelectionItemPattern* items[PROBE_COUNT]={0};
    IUIAutomationSelectionPattern* selection=NULL;
    IUIAutomationInvokePattern* invoke=NULL;
    IUnknown* pattern=NULL;
    uia_event_probe events={0};
    PROPERTYID property_id=UIA_SelectionItemIsSelectedPropertyId;
    int i, present=0, initial_selection;
    BOOL flag=TRUE;
    CHECK(SendMessageW(window,MAKE_RADIOS,0,0)==0);
    group=by_name(client,host,L"Native radio group");
    panel=by_name(client,host,L"Ordinary panel");
    card=by_name(client,panel,L"Ungrouped check card");
    HR(IUIAutomationElement_GetCurrentPattern(group,UIA_SelectionPatternId,(IUnknown**)&selection));CHECK(selection);
    HR(IUIAutomationSelectionPattern_get_CurrentCanSelectMultiple(selection,&flag));CHECK(!flag);
    HR(IUIAutomationSelectionPattern_get_CurrentIsSelectionRequired(selection,&flag));CHECK(!flag);
    for(i=0;i<PROBE_COUNT;i++) {
        CONTROLTYPEID type=0;
        elements[i]=by_name(client,i==STANDALONE?panel:host,names[i]);
        HR(IUIAutomationElement_get_CurrentControlType(elements[i],&type));CHECK(type==UIA_RadioButtonControlTypeId);
        HR(IUIAutomationElement_GetCurrentPattern(elements[i],UIA_TogglePatternId,&pattern));CHECK(!pattern);
        HR(IUIAutomationElement_GetCurrentPattern(elements[i],UIA_SelectionItemPatternId,(IUnknown**)&items[i]));
        present+=items[i]!=NULL;
    }
    HR(IUIAutomationElement_GetCurrentPattern(card,UIA_SelectionItemPatternId,&pattern));CHECK(!pattern);
    HR(IUIAutomationElement_GetCurrentPattern(card,UIA_TogglePatternId,&pattern));CHECK(pattern);
    IUnknown_Release(pattern);pattern=NULL;
    HR(IUIAutomationElement_GetCurrentPattern(elements[STANDALONE],UIA_InvokePatternId,(IUnknown**)&invoke));CHECK(invoke);
    initial_selection=group_selection_matches(client,selection,elements[GROUP_FIRST]);
    printf("Actual UIA Radio: native SelectionItem %d/%d; initial RadioGroup selection identity %d\n",
        present,PROBE_COUNT,initial_selection);fflush(stdout);
    CHECK(present==PROBE_COUNT && initial_selection);

    for(i=0;i<PROBE_COUNT;i++) {
        radio_current(items[i],i==GROUP_FIRST || i==READONLY);
        radio_container(client,items[i],i<=GROUP_CARD?group:NULL);
    }
    CHECK(IUIAutomationSelectionItemPattern_Select(items[READONLY])==(HRESULT)UIA_E_INVALIDOPERATION);
    CHECK(IUIAutomationSelectionItemPattern_AddToSelection(items[READONLY])==(HRESULT)UIA_E_INVALIDOPERATION);
    CHECK(IUIAutomationSelectionItemPattern_RemoveFromSelection(items[READONLY])==(HRESULT)UIA_E_INVALIDOPERATION);
    events.event.lpVtbl=&event_probe_vtbl;events.property.lpVtbl=&property_probe_vtbl;events.refs=1;
    HR(IUIAutomation_AddAutomationEventHandler(client,UIA_SelectionItem_ElementSelectedEventId,host,
        TreeScope_Subtree,NULL,&events.event));
    HR(IUIAutomation_AddAutomationEventHandler(client,UIA_SelectionItem_ElementRemovedFromSelectionEventId,host,
        TreeScope_Subtree,NULL,&events.event));
    HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client,host,TreeScope_Subtree,
        NULL,&events.property,&property_id,1));
    CHECK(SendMessageW(window,RADIO_ROUND_TRIP,0,0)==XUI_OK);
    HR(IUIAutomationSelectionItemPattern_AddToSelection(items[GROUP_FIRST]));
    HR(IUIAutomationSelectionItemPattern_Select(items[GROUP_FIRST]));
    HR(IUIAutomationSelectionItemPattern_RemoveFromSelection(items[GROUP_SECOND]));
    CHECK(IUIAutomationSelectionItemPattern_AddToSelection(items[GROUP_SECOND])==(HRESULT)UIA_E_INVALIDOPERATION);
    radio_server_state(window,1<<GROUP_FIRST,0,0);

    HR(IUIAutomationSelectionItemPattern_Select(items[GROUP_SECOND]));
    radio_server_state(window,1<<GROUP_SECOND,1,0);
    radio_current(items[GROUP_FIRST],FALSE);
    radio_current(items[GROUP_SECOND],TRUE);
    CHECK(group_selection_matches(client,selection,elements[GROUP_SECOND]));
    radio_events(window,&events,1,0,1,1);
    HR(IUIAutomationSelectionItemPattern_RemoveFromSelection(items[GROUP_SECOND]));
    radio_server_state(window,0,2,0);
    CHECK(group_selection_matches(client,selection,NULL));
    radio_events(window,&events,1,1,1,2);
    HR(IUIAutomationSelectionItemPattern_AddToSelection(items[GROUP_CARD]));
    radio_current(items[GROUP_CARD],TRUE);
    CHECK(group_selection_matches(client,selection,elements[GROUP_CARD]));
    radio_events(window,&events,2,1,2,2);

    CHECK(SendMessageW(window,RADIO_ENABLE_GROUP,FALSE,0)==XUI_OK);
    CHECK(IUIAutomationSelectionItemPattern_Select(items[GROUP_FIRST])==(HRESULT)UIA_E_ELEMENTNOTENABLED);
    CHECK(IUIAutomationSelectionItemPattern_AddToSelection(items[GROUP_FIRST])==(HRESULT)UIA_E_ELEMENTNOTENABLED);
    CHECK(IUIAutomationSelectionItemPattern_RemoveFromSelection(items[GROUP_CARD])==(HRESULT)UIA_E_ELEMENTNOTENABLED);
    radio_current(items[GROUP_CARD],TRUE);
    CHECK(SendMessageW(window,RADIO_ENABLE_GROUP,TRUE,0)==XUI_OK);
    radio_server_state(window,1<<GROUP_CARD,3,0);
    HR(IUIAutomationSelectionItemPattern_AddToSelection(items[STANDALONE]));
    radio_current(items[STANDALONE],TRUE);
    CHECK(IUIAutomationSelectionItemPattern_RemoveFromSelection(items[STANDALONE])==(HRESULT)UIA_E_INVALIDOPERATION);
    radio_server_state(window,(1<<GROUP_CARD)|(1<<STANDALONE),3,1);
    radio_events(window,&events,3,1,3,2);
    CHECK(SendMessageW(window,RADIO_ROUND_TRIP,0,0)==XUI_OK);
    radio_events(window,&events,3,2,3,3);
    HR(IUIAutomationInvokePattern_Invoke(invoke));
    radio_server_state(window,(1<<GROUP_CARD)|(1<<STANDALONE),3,2);
    radio_events(window,&events,4,2,4,3);

    CHECK(SendMessageW(window,RADIO_MOVE_SECOND,FALSE,0)==XUI_OK);
    radio_container(client,items[GROUP_SECOND],NULL);
    CHECK(SendMessageW(window,RADIO_MOVE_SECOND,TRUE,0)==XUI_OK);
    radio_container(client,items[GROUP_SECOND],group);
    CHECK(SendMessageW(window,RADIO_DESTROY_SECOND,0,0)==0);
    CHECK(IUIAutomationSelectionItemPattern_Select(items[GROUP_SECOND])==(HRESULT)UIA_E_ELEMENTNOTAVAILABLE);

    HR(IUIAutomation_RemovePropertyChangedEventHandler(client,host,&events.property));
    HR(IUIAutomation_RemoveAutomationEventHandler(client,UIA_SelectionItem_ElementSelectedEventId,host,&events.event));
    HR(IUIAutomation_RemoveAutomationEventHandler(client,UIA_SelectionItem_ElementRemovedFromSelectionEventId,host,&events.event));
    check_card_cases(client,card,window);
    IUIAutomationInvokePattern_Release(invoke);
    for(i=0;i<PROBE_COUNT;i++) {
        IUIAutomationSelectionItemPattern_Release(items[i]);
        IUIAutomationElement_Release(elements[i]);
    }
    IUIAutomationSelectionPattern_Release(selection);
    IUIAutomationElement_Release(card);
    IUIAutomationElement_Release(panel);
    IUIAutomationElement_Release(group);
    puts("Actual UIA Radio: grouped, Panel/standalone, grouped CheckCard, disabled/read-only, events and lifetime passed");
}
static int different_identity(SAFEARRAY* before,SAFEARRAY* after)
{
    LONG low,high,next_low,next_high,index;
    CHECK(before && after && before->cDims==1 && after->cDims==1);
    HR(SafeArrayGetLBound(before,1,&low));HR(SafeArrayGetUBound(before,1,&high));
    HR(SafeArrayGetLBound(after,1,&next_low));HR(SafeArrayGetUBound(after,1,&next_high));
    if(low!=next_low || high!=next_high)return 1;
    for(index=low;index<=high;index++) {
        LONG old_id,new_id;
        HR(SafeArrayGetElement(before,&index,&old_id));HR(SafeArrayGetElement(after,&index,&new_id));
        if(old_id!=new_id)return 1;
    }
    return 0;
}

static void clipped_tree_cases(IUIAutomation* client,IUIAutomationElement* host,HWND window)
{
    IUIAutomationElement *tree,*part,*off;
    IUIAutomationScrollItemPattern* scroll=NULL;
    RECT tree_bounds,part_bounds,off_bounds;
    CHECK(SendMessageW(window,MAKE_CLIPPED_TREE,0,0)==XUI_OK);
    tree=by_name(client,host,L"Native clipped tree");
    part=by_name(client,tree,L"Partly clipped tree row");
    off=by_name(client,tree,L"Fully clipped tree row");
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(tree,&tree_bounds));
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(part,&part_bounds));
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(off,&off_bounds));
    CHECK(tree_bounds.right-tree_bounds.left==65 && tree_bounds.bottom-tree_bounds.top==22);
    CHECK(part_bounds.right==tree_bounds.right && part_bounds.bottom==tree_bounds.bottom);
    CHECK(part_bounds.left>tree_bounds.left && part_bounds.bottom>part_bounds.top);
    CHECK(off_bounds.bottom==off_bounds.top);
    HR(IUIAutomationElement_GetCurrentPattern(off,UIA_ScrollItemPatternId,(IUnknown**)&scroll));CHECK(scroll);
    IUIAutomationScrollItemPattern_Release(scroll);
    IUIAutomationElement_Release(off);IUIAutomationElement_Release(part);IUIAutomationElement_Release(tree);
    puts("Actual UIA TreeView: clipped root and row bounds; offscreen item remains discoverable");
}

static void list_focus_case(IUIAutomation* client,IUIAutomationElement* host,HWND window)
{
    IUIAutomationElement *list,*first,*last;
    IUIAutomationSelectionItemPattern* selection=NULL;
    BOOL selected=FALSE,offscreen=FALSE;
    RECT bounds;
    CHECK(SendMessageW(window,MAKE_NATIVE_LIST,0,0)==XUI_OK);
    list=by_name(client,host,L"Native focus list");
    first=by_name(client,list,L"Native list selection");
    last=by_name(client,list,L"Native list focus target");
    HR(IUIAutomationElement_GetCurrentPattern(first,UIA_SelectionItemPatternId,(IUnknown**)&selection));
    CHECK(selection);
    HR(IUIAutomationElement_SetFocus(last));
    CHECK(SendMessageW(window,NATIVE_LIST_FOCUS,0,0)==31);
    CHECK(SendMessageW(window,NATIVE_LIST_HIDE_FOCUS,0,0)==XUI_OK);
    HR(IUIAutomationElement_get_CurrentIsOffscreen(last,&offscreen));CHECK(offscreen);
    HR(IUIAutomationElement_SetFocus(last));
    HR(IUIAutomationElement_get_CurrentIsOffscreen(last,&offscreen));
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(last,&bounds));
    printf("Native ListView repeated focus: scroll=%ld offscreen=%d height=%ld\n",
        (long)SendMessageW(window,NATIVE_LIST_SCROLL,0,0),(int)offscreen,(long)(bounds.bottom-bounds.top));
    CHECK(!offscreen && bounds.bottom-bounds.top==20);
    HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(selection,&selected));CHECK(selected);
    IUIAutomationSelectionItemPattern_Release(selection);
    IUIAutomationElement_Release(last);IUIAutomationElement_Release(first);IUIAutomationElement_Release(list);
    CHECK(SendMessageW(window,NATIVE_LIST_FINISH,0,0)==XUI_OK);
    puts("Actual UIA ListView: repeated SetFocus reveals the row without changing the selection");
}

typedef struct slider_focus_probe {
    IUIAutomationFocusChangedEventHandler handler;
    LONG refs,start,end;
} slider_focus_probe;

static ULONG STDMETHODCALLTYPE slider_focus_addref(IUIAutomationFocusChangedEventHandler* handler)
{ return (ULONG)InterlockedIncrement(&((slider_focus_probe*)handler)->refs); }
static ULONG STDMETHODCALLTYPE slider_focus_release(IUIAutomationFocusChangedEventHandler* handler)
{ return (ULONG)InterlockedDecrement(&((slider_focus_probe*)handler)->refs); }
static HRESULT STDMETHODCALLTYPE slider_focus_query(IUIAutomationFocusChangedEventHandler* handler,REFIID iid,void** out)
{
    if(!out)return E_POINTER;
    *out=NULL;
    if(!IsEqualIID(iid,&IID_IUnknown) && !IsEqualIID(iid,&IID_IUIAutomationFocusChangedEventHandler))
        return E_NOINTERFACE;
    *out=handler;slider_focus_addref(handler);return S_OK;
}
static HRESULT STDMETHODCALLTYPE slider_focus_changed(IUIAutomationFocusChangedEventHandler* handler,IUIAutomationElement* sender)
{
    slider_focus_probe* probe=(slider_focus_probe*)handler;
    BSTR name=NULL;
    int pid=0;
    if(sender && SUCCEEDED(IUIAutomationElement_get_CachedProcessId(sender,&pid)) &&
       (DWORD)pid==GetCurrentProcessId() &&
       SUCCEEDED(IUIAutomationElement_get_CachedName(sender,&name)) && name) {
        if(!lstrcmpW(name,L"Start"))InterlockedIncrement(&probe->start);
        else if(!lstrcmpW(name,L"End"))InterlockedIncrement(&probe->end);
    }
    SysFreeString(name);
    return S_OK;
}
static IUIAutomationFocusChangedEventHandlerVtbl slider_focus_vtbl={
    slider_focus_query,slider_focus_addref,slider_focus_release,slider_focus_changed
};

static LONG wait_thumb_focus(LONG* count)
{
    DWORD start=GetTickCount();
    LONG result;
    while((result=InterlockedCompareExchange(count,0,0))==0 && GetTickCount()-start<2000)Sleep(5);
    return result;
}

static void slider_cases(IUIAutomation* client,IUIAutomationElement* host,HWND window)
{
    IUIAutomationElement *slider,*range,*start,*end;
    IUIAutomationRangeValuePattern* end_value=NULL;
    IUIAutomationCacheRequest* cache=NULL;
    slider_focus_probe probe={{&slider_focus_vtbl},1,0,0};
    BOOL focused=FALSE,focusable=TRUE,offscreen=FALSE;
    RECT slider_bounds,range_bounds,start_bounds,end_bounds;
    double value=0;
    CHECK(SendMessageW(window,MAKE_NATIVE_SLIDERS,0,0)==XUI_OK);
    slider=by_name(client,host,L"Native clipped slider");range=by_name(client,host,L"Native range slider");
    start=by_name(client,range,L"Start");end=by_name(client,range,L"End");
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(slider,&slider_bounds));
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(range,&range_bounds));
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(start,&start_bounds));
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(end,&end_bounds));
    HR(IUIAutomationElement_get_CurrentIsOffscreen(end,&offscreen));
    printf("Actual UIA slider bounds: slider=%ld range=%ld start=%ld end=%ld offscreen=%d\n",
        slider_bounds.right-slider_bounds.left,range_bounds.right-range_bounds.left,
        start_bounds.right-start_bounds.left,end_bounds.right-end_bounds.left,(int)offscreen);
    const int bounds_match=slider_bounds.right-slider_bounds.left==80 && range_bounds.right-range_bounds.left==80 &&
        start_bounds.right==range_bounds.right && start_bounds.right>start_bounds.left &&
        end_bounds.right==end_bounds.left && offscreen;

    HR(IUIAutomation_CreateCacheRequest(client,&cache));
    HR(IUIAutomationCacheRequest_AddProperty(cache,UIA_NamePropertyId));
    HR(IUIAutomationCacheRequest_AddProperty(cache,UIA_ProcessIdPropertyId));
    HR(IUIAutomation_AddFocusChangedEventHandler(client,cache,&probe.handler));
    CHECK(SendMessageW(window,NATIVE_SLIDER_FOCUS,0,0)==XUI_OK);
    HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(start,&focused));CHECK(focused);
    /* Establish that the subscription is live before measuring intra-widget changes. */
    CHECK(wait_thumb_focus(&probe.start)==1);
    InterlockedExchange(&probe.start,0);
    CHECK(SendMessageW(window,NATIVE_SLIDER_TAB,0,0)==XUI_OK);
    HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(end,&focused));CHECK(focused);
    const LONG end_events=wait_thumb_focus(&probe.end);
    InterlockedExchange(&probe.start,0);
    CHECK(SendMessageW(window,NATIVE_SLIDER_TAB,XUI_MOD_SHIFT,0)==XUI_OK);
    HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(start,&focused));CHECK(focused);
    const LONG start_events=wait_thumb_focus(&probe.start);
    HR(IUIAutomation_RemoveFocusChangedEventHandler(client,&probe.handler));
    CHECK(SendMessageW(window,NATIVE_SLIDER_NO_FOCUS,0,0)==XUI_OK);
    HR(IUIAutomationElement_get_CurrentIsKeyboardFocusable(end,&focusable));
    printf("Actual UIA range focus events: start=%ld end=%ld; keyboard focusable=%d\n",
        start_events,end_events,(int)focusable);
    HR(IUIAutomationElement_GetCurrentPattern(end,UIA_RangeValuePatternId,(IUnknown**)&end_value));CHECK(end_value);
    HR(IUIAutomationRangeValuePattern_SetValue(end_value,80));
    HR(IUIAutomationRangeValuePattern_get_CurrentValue(end_value,&value));CHECK(value==80);
    CHECK(bounds_match && start_events==1 && end_events==1 && !focusable);
    IUIAutomationRangeValuePattern_Release(end_value);IUIAutomationCacheRequest_Release(cache);
    IUIAutomationElement_Release(end);IUIAutomationElement_Release(start);
    IUIAutomationElement_Release(range);IUIAutomationElement_Release(slider);
    CHECK(SendMessageW(window,NATIVE_SLIDER_FINISH,0,0)==XUI_OK);
    puts("Actual UIA sliders: clipped bounds, thumb focus events, and nonfocusable RangeValue passed");
}

static void range_value_expected(uia_event_probe* probes,const LONG counts[2],const double values[2])
{
    DWORD start=GetTickCount();
    while((InterlockedCompareExchange(&probes[0].range_events,0,0)<counts[0] ||
           InterlockedCompareExchange(&probes[1].range_events,0,0)<counts[1]) && GetTickCount()-start<2000)Sleep(5);
    Sleep(60);
    for(int i=0;i<2;++i) {
        const LONG count=InterlockedCompareExchange(&probes[i].range_events,0,0);
        const LONG64 bits=InterlockedCompareExchange64(&probes[i].range_latest,0,0);
        double value;
        memcpy(&value,&bits,sizeof(value));
        printf("Range thumb %d: %ld event(s), last=%g (expected %ld/%g)\n",i,count,value,counts[i],values[i]);
        CHECK(count==counts[i] && (!count || value==values[i]));
    }
}

static void range_value_cases(IUIAutomation* client,IUIAutomationElement* host,HWND window)
{
    static const struct { WPARAM op; LONG counts[2]; double values[2]; } steps[]={
        {RANGE_VALUES_FIRST, {1,0}, {60,85}},
        {RANGE_VALUES_COALESCE, {2,0}, {65,85}},
        {RANGE_VALUES_BOTH, {3,1}, {55,75}},
        {RANGE_VALUES_CLAMP, {3,2}, {55,70}},
        {RANGE_VALUES_LIMIT, {4,2}, {50,70}},
        {RANGE_VALUES_UNLIMIT, {4,2}, {50,70}},
        {RANGE_VALUES_FLUSH, {4,3}, {50,67}},
        {RANGE_VALUES_REVERT, {4,3}, {50,67}},
        {RANGE_VALUES_KEY, {4,4}, {50,68}},
    };
    PROPERTYID property=UIA_RangeValueValuePropertyId;
    IUIAutomationElement *root,*thumbs[2];
    IUIAutomationRangeValuePattern* ranges[2]={0};
    uia_event_probe probes[2]={0};
    CHECK(SendMessageW(window,MAKE_NATIVE_SLIDERS,0,0)==XUI_OK);
    root=by_name(client,host,L"Native range slider");
    thumbs[0]=by_name(client,root,L"Start");thumbs[1]=by_name(client,root,L"End");
    for(int i=0;i<2;++i) {
        HR(IUIAutomationElement_GetCurrentPattern(thumbs[i],UIA_RangeValuePatternId,(IUnknown**)&ranges[i]));
        CHECK(ranges[i]);
        probes[i].event.lpVtbl=&event_probe_vtbl;
        probes[i].property.lpVtbl=&property_probe_vtbl;
        probes[i].refs=1;
        HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client,thumbs[i],TreeScope_Element,NULL,
            &probes[i].property,&property,1));
    }
    for(size_t step=0;step<sizeof(steps)/sizeof(steps[0]);++step) {
        if(steps[step].op==RANGE_VALUES_FLUSH)HR(IUIAutomationRangeValuePattern_SetValue(ranges[1],67));
        CHECK(SendMessageW(window,NATIVE_RANGE_VALUE_TEST,steps[step].op,0)==XUI_OK);
        for(int i=0;i<2;++i) {
            double value;
            HR(IUIAutomationRangeValuePattern_get_CurrentValue(ranges[i],&value));
            CHECK(value==steps[step].values[i]);
        }
        range_value_expected(probes,steps[step].counts,steps[step].values);
    }
    for(int i=0;i<2;++i) {
        HR(IUIAutomation_RemovePropertyChangedEventHandler(client,thumbs[i],&probes[i].property));
        IUIAutomationRangeValuePattern_Release(ranges[i]);IUIAutomationElement_Release(thumbs[i]);
    }
    IUIAutomationElement_Release(root);
    CHECK(SendMessageW(window,NATIVE_SLIDER_FINISH,0,0)==XUI_OK);
    puts("Actual UIA RangeSlider: per-thumb numeric notifications and coalescing passed");
}

static void clipped_pager_cases(IUIAutomation* client,IUIAutomationElement* host,HWND window)
{
    static const wchar_t* names[]={L"Native clipped Page",L"Native clipped Carousel"};
    static const wchar_t* item_names[]={L"3",L"Page 3"};
    IUIAutomationElement *pagers[2], *items[2];
    RECT initial[2];
    int passed[]={1,1};
    CHECK(SendMessageW(window,MAKE_CLIPPED_PAGERS,0,0)==XUI_OK);
    for(int i=0;i<2;++i) {
        pagers[i]=by_name(client,host,names[i]);
        items[i]=by_name(client,pagers[i],item_names[i]);
        HR(IUIAutomationElement_get_CurrentBoundingRectangle(items[i],&initial[i]));
        CHECK(initial[i].right-initial[i].left>=4 && initial[i].bottom>initial[i].top);
    }
    for(int mode=0;mode<3;++mode) {
        CHECK(SendMessageW(window,CLIP_PAGERS,(WPARAM)mode,0)==XUI_OK);
        for(int i=0;i<2;++i) {
            IUIAutomationElement* found=by_name(client,pagers[i],item_names[i]);
            RECT item,pager;
            BOOL same;
            HR(IUIAutomation_CompareElements(client,found,items[i],&same));CHECK(same);
            HR(IUIAutomationElement_get_CurrentBoundingRectangle(found,&item));
            HR(IUIAutomationElement_get_CurrentBoundingRectangle(pagers[i],&pager));
            /* The native host is hidden; UIA reports everything in it offscreen. */
            if(mode==0) {
                passed[i] &= item.left==initial[i].left && item.right==pager.right &&
                    item.right-item.left==(initial[i].right-initial[i].left)/2;
            } else if(mode==1) {
                passed[i] &= item.right==item.left && pager.right==initial[i].left;
            } else {
                passed[i] &= EqualRect(&initial[i],&item);
            }
            IUIAutomationElement_Release(found);
        }
    }
    for(int i=0;i<2;++i) {
        IUIAutomationElement_Release(items[i]);
        IUIAutomationElement_Release(pagers[i]);
    }
    printf("Actual UIA clipped bounds, stable identity and restoration: Page=%s Carousel=%s\n",
        passed[0]?"PASS":"FAIL",passed[1]?"PASS":"FAIL");
    fflush(stdout);
    CHECK(passed[0] && passed[1]);
}

static void accordion_identity_cases(IUIAutomation* client,IUIAutomationElement* host,HWND window)
{
    IUIAutomationElement *root,*removed,*kept,*again,*replacement;
    IUIAutomationExpandCollapsePattern* expand=NULL;
    BSTR name=NULL;
    HRESULT stale;
    BOOL kept_same,replacement_same;
    CHECK(SendMessageW(window,MAKE_ACCORDION,0,0)==XUI_OK);
    root=by_name(client,host,L"Native accordion");
    removed=by_name(client,root,L"Removed header");
    kept=by_name(client,root,L"Kept header");
    HR(IUIAutomationElement_GetCurrentPattern(kept,UIA_ExpandCollapsePatternId,(IUnknown**)&expand));CHECK(expand);
    CHECK(SendMessageW(window,MUTATE_ACCORDION,0,0)==XUI_OK);
    again=by_name(client,root,L"Kept header");
    replacement=by_name(client,root,L"Replacement header");
    stale=IUIAutomationElement_get_CurrentName(removed,&name);
    if(name)SysFreeString(name);
    HR(IUIAutomation_CompareElements(client,kept,again,&kept_same));
    HR(IUIAutomation_CompareElements(client,kept,replacement,&replacement_same));
    printf("Actual UIA Accordion: stale=%08lx kept same=%d replacement aliases kept=%d\n",
        (unsigned long)stale,kept_same,replacement_same);
    fflush(stdout);
    CHECK(stale==(HRESULT)UIA_E_ELEMENTNOTAVAILABLE && kept_same && !replacement_same);
    HR(IUIAutomationExpandCollapsePattern_Expand(expand));
    CHECK(SendMessageW(window,ACCORDION_EXPANDED_INDEX,0,0)==0);
    HR(IUIAutomationExpandCollapsePattern_Collapse(expand));
    CHECK(SendMessageW(window,ACCORDION_EXPANDED_INDEX,0,0)==-1);
    IUIAutomationExpandCollapsePattern_Release(expand);
    IUIAutomationElement_Release(replacement);IUIAutomationElement_Release(again);
    IUIAutomationElement_Release(kept);IUIAutomationElement_Release(removed);IUIAutomationElement_Release(root);
}

static void inventory_selection_cases(IUIAutomation* client,IUIAutomationElement* host,HWND window)
{
    IUIAutomationElement *grid,*item,*other;
    IUIAutomationSelectionItemPattern *selection=NULL,*second=NULL;
    BOOL focusable,selected;
    RECT before,after;
    HRESULT status;
    CHECK(SendMessageW(window,MAKE_INVENTORY,0,0)==XUI_OK);
    grid=by_name(client,host,L"Native non-focusable inventory");
    item=by_name(client,grid,L"Slot 13");
    HR(IUIAutomationElement_get_CurrentIsKeyboardFocusable(grid,&focusable));
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(item,&before));
    CHECK(before.bottom==before.top);
    HR(IUIAutomationElement_GetCurrentPattern(item,UIA_SelectionItemPatternId,(IUnknown**)&selection));CHECK(selection);
    status=IUIAutomationSelectionItemPattern_Select(selection);
    printf("Actual UIA non-focusable InventoryGrid: keyboard focusable=%d Select=%08lx\n",
        focusable,(unsigned long)status);
    fflush(stdout);
    CHECK(!focusable && status==S_OK);
    HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(selection,&selected));CHECK(selected);
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(item,&after));
    CHECK(after.right>after.left && after.bottom>after.top);
    CHECK(SendMessageW(window,INVENTORY_SELECTION_STATE,0,0)==1);

    other=by_name(client,grid,L"Slot 2");
    HR(IUIAutomationElement_GetCurrentPattern(other,UIA_SelectionItemPatternId,(IUnknown**)&second));CHECK(second);
    CHECK(IUIAutomationSelectionItemPattern_AddToSelection(second)==(HRESULT)UIA_E_INVALIDOPERATION);
    CHECK(SendMessageW(window,INVENTORY_SELECTION_MODE,XUI_INVENTORY_SELECTION_MULTI,0)==XUI_OK);
    HRESULT add=IUIAutomationSelectionItemPattern_AddToSelection(second);
    HRESULT repeated=IUIAutomationSelectionItemPattern_AddToSelection(second);
    HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(selection,&selected));
    BOOL firstSelected=selected, secondSelected=FALSE;
    HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(second,&secondSelected));
    HRESULT remove=IUIAutomationSelectionItemPattern_RemoveFromSelection(selection);
    HRESULT alreadyRemoved=IUIAutomationSelectionItemPattern_RemoveFromSelection(selection);
    HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(selection,&selected));
    printf("Actual UIA multi-selection: add=%08lx repeat=%08lx selected=%d/%d remove=%08lx repeat=%08lx remaining first=%d\n",
        (unsigned long)add,(unsigned long)repeated,firstSelected,secondSelected,
        (unsigned long)remove,(unsigned long)alreadyRemoved,selected);
    CHECK(add==S_OK && repeated==S_OK && firstSelected && secondSelected && remove==S_OK && alreadyRemoved==S_OK && !selected);
    HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(second,&selected));CHECK(selected);
    CHECK(SendMessageW(window,INVENTORY_SELECTION_STATE,1,0)==12);
    HR(IUIAutomationSelectionItemPattern_AddToSelection(selection));
    HR(IUIAutomationSelectionItemPattern_Select(second));
    HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(selection,&selected));CHECK(!selected);
    HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(second,&selected));CHECK(selected);
    CHECK(SendMessageW(window,INVENTORY_SELECTION_MODE,XUI_INVENTORY_SELECTION_SINGLE,0)==XUI_OK);
    HR(IUIAutomationSelectionItemPattern_RemoveFromSelection(second));
    HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(second,&selected));CHECK(!selected);
    HR(IUIAutomationSelectionItemPattern_AddToSelection(selection));
    HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(selection,&selected));CHECK(selected);
    IUIAutomationSelectionItemPattern_Release(second);IUIAutomationElement_Release(other);
    IUIAutomationSelectionItemPattern_Release(selection);
    IUIAutomationElement_Release(item);IUIAutomationElement_Release(grid);
}

static LONG inventory_event_count(uia_event_probe* probe,int kind,int slot)
{ return InterlockedCompareExchange(&probe->inventory_events[kind][slot],0,0); }

static bool inventory_event_arrived(uia_event_probe* probe,int kind,int slot,LONG before)
{
    DWORD started=GetTickCount();
    while(inventory_event_count(probe,kind,slot)<=before) {
        if(GetTickCount()-started>500) return false;
        Sleep(10);
    }
    return true;
}

static void inventory_selection_bench(IUIAutomationSelectionPattern* pattern,int size,int repetitions)
{
    LARGE_INTEGER start,end,ticks;
    CHECK(QueryPerformanceFrequency(&ticks) && QueryPerformanceCounter(&start));
    for(int i=0;i<repetitions;++i) {
        IUIAutomationElementArray* items=NULL;
        int length=0;
        HR(IUIAutomationSelectionPattern_GetCurrentSelection(pattern,&items));
        CHECK(items);
        HR(IUIAutomationElementArray_get_Length(items,&length));
        CHECK(length==2);
        for(int j=0;j<length;++j) {
            IUIAutomationElement* item=NULL;
            HR(IUIAutomationElementArray_GetElement(items,j,&item));
            CHECK(item);
            named(item,j ? L"Slot 13" : L"Slot 2");
            IUIAutomationElement_Release(item);
        }
        IUIAutomationElementArray_Release(items);
    }
    CHECK(QueryPerformanceCounter(&end));
    printf("Inventory GetSelection: slots=%d selected=2 calls=%d elapsed_ms=%.2f\n",
        size,repetitions,(end.QuadPart-start.QuadPart)*1000.0/ticks.QuadPart);
}

static void inventory_selection_event_cases(IUIAutomation* client,IUIAutomationElement* host,HWND window)
{
    static uia_event_probe events={.event={&event_probe_vtbl},.refs=1,.inventory_tracking=true};
    IUIAutomationSelectionItemPattern *a=NULL,*b=NULL;
    IUIAutomationSelectionPattern* pattern=NULL;
    CHECK(SendMessageW(window,MAKE_INVENTORY,0,0)==XUI_OK);
    CHECK(SendMessageW(window,INVENTORY_SELECTION_MODE,XUI_INVENTORY_SELECTION_MULTI,0)==XUI_OK);
    IUIAutomationElement* grid=by_name(client,host,L"Native non-focusable inventory");
    IUIAutomationElement* first=by_name(client,grid,L"Slot 2");
    IUIAutomationElement* second=by_name(client,grid,L"Slot 13");
    HR(IUIAutomationElement_GetCurrentPattern(first,UIA_SelectionItemPatternId,(IUnknown**)&a));
    HR(IUIAutomationElement_GetCurrentPattern(second,UIA_SelectionItemPatternId,(IUnknown**)&b));
    HR(IUIAutomationElement_GetCurrentPattern(grid,UIA_SelectionPatternId,(IUnknown**)&pattern));
    CHECK(a && b && pattern);
    for(int i=0;i<(int)ARRAYSIZE(inventory_event_ids);++i)
        HR(IUIAutomation_AddAutomationEventHandler(client,inventory_event_ids[i],grid,TreeScope_Descendants,NULL,&events.event));
    HR(IUIAutomationSelectionItemPattern_Select(a));
    bool select=inventory_event_arrived(&events,INVENTORY_SELECTED,0,0);
    HR(IUIAutomationSelectionItemPattern_AddToSelection(b));
    bool add=inventory_event_arrived(&events,INVENTORY_ADDED,1,0);
    Sleep(100);
    LONG count=inventory_event_count(&events,INVENTORY_ADDED,1);
    HR(IUIAutomationSelectionItemPattern_AddToSelection(b));
    bool quiet=!inventory_event_arrived(&events,INVENTORY_ADDED,1,count);
    HR(IUIAutomationSelectionItemPattern_RemoveFromSelection(a));
    bool remaining=inventory_event_arrived(&events,INVENTORY_SELECTED,1,0);
    HR(IUIAutomationSelectionItemPattern_RemoveFromSelection(b));
    bool remove=inventory_event_arrived(&events,INVENTORY_REMOVED,1,0);
    count=inventory_event_count(&events,INVENTORY_SELECTED,0);
    HR(IUIAutomationSelectionItemPattern_AddToSelection(a));
    bool first_added=inventory_event_arrived(&events,INVENTORY_SELECTED,0,count);
    for(int i=0;i<(int)ARRAYSIZE(inventory_event_ids);++i)
        HR(IUIAutomation_RemoveAutomationEventHandler(client,inventory_event_ids[i],grid,&events.event));
    CHECK(SendMessageW(window,INVENTORY_SELECTION_STATE,1,0)==1);
    HR(IUIAutomationSelectionItemPattern_AddToSelection(b));
    inventory_selection_bench(pattern,16,5);
    CHECK(SendMessageW(window,INVENTORY_SLOT_COUNT,10000,0)==XUI_OK);
    inventory_selection_bench(pattern,10000,5);
    CHECK(SendMessageW(window,INVENTORY_SLOT_COUNT,8,0)==XUI_OK);
    HRESULT absent=IUIAutomationSelectionItemPattern_RemoveFromSelection(b);
    CHECK(SendMessageW(window,INVENTORY_SLOT_COUNT,16,0)==XUI_OK);
    HRESULT retired=IUIAutomationSelectionItemPattern_AddToSelection(b);
    HR(IUIAutomationSelectionItemPattern_RemoveFromSelection(a));
    HR(IUIAutomationSelectionItemPattern_AddToSelection(a));
    IUIAutomationElement* replacement=by_name(client,grid,L"Slot 13");
    IUIAutomationSelectionItemPattern* fresh=NULL;
    HR(IUIAutomationElement_GetCurrentPattern(replacement,UIA_SelectionItemPatternId,(IUnknown**)&fresh));
    CHECK(fresh);
    HR(IUIAutomationSelectionItemPattern_AddToSelection(fresh));
    inventory_selection_bench(pattern,16,1);
    printf("Inventory slot shrink and regrow: absent=%08lx retired=%08lx fresh and retained work\n",
        (unsigned long)absent,(unsigned long)retired);
    IUIAutomationSelectionItemPattern_Release(fresh);
    IUIAutomationElement_Release(replacement);
    printf("Inventory UIA item events: select=%d add=%d duplicate quiet=%d remaining=%d remove=%d first added=%d\n",
        select,add,quiet,remaining,remove,first_added);
    IUIAutomationSelectionPattern_Release(pattern);
    IUIAutomationSelectionItemPattern_Release(b);
    IUIAutomationSelectionItemPattern_Release(a);
    IUIAutomationElement_Release(second);
    IUIAutomationElement_Release(first);
    IUIAutomationElement_Release(grid);
    CHECK(select && add && quiet && remaining && remove && first_added &&
        absent==(HRESULT)UIA_E_ELEMENTNOTAVAILABLE && retired==(HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
}

static void breadcrumb_cases(IUIAutomation* client,IUIAutomationElement* host,HWND window)
{
    IUIAutomationElement *root,*link,*text;
    IUIAutomationInvokePattern* invoke=NULL;
    VARIANT available;
    BSTR name=NULL;
    CONTROLTYPEID type;
    RECT bounds, full;
    BOOL offscreen;
    CHECK(SendMessageW(window,MAKE_BREADCRUMB,0,0)==XUI_OK);
    root=by_name(client,host,L"Native breadcrumb");
    link=by_name(client,root,L"Native parent folder");
    text=by_name(client,root,L"Native current folder");
    HR(IUIAutomationElement_get_CurrentControlType(link,&type));CHECK(type==UIA_HyperlinkControlTypeId);
    HR(IUIAutomationElement_get_CurrentControlType(text,&type));CHECK(type==UIA_TextControlTypeId);
    VariantInit(&available);
    HR(IUIAutomationElement_GetCurrentPropertyValue(text,UIA_IsInvokePatternAvailablePropertyId,&available));
    CHECK(available.vt==VT_BOOL && available.boolVal==VARIANT_FALSE);
    VariantClear(&available);
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(link,&full));CHECK(full.right>full.left);
    HR(IUIAutomationElement_GetCurrentPattern(link,UIA_InvokePatternId,(IUnknown**)&invoke));CHECK(invoke);
    HR(IUIAutomationInvokePattern_Invoke(invoke));CHECK(SendMessageW(window,BREADCRUMB_CLICKS,0,0)==1);

    CHECK(SendMessageW(window,CLIP_BREADCRUMB,2,0)==XUI_OK);
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(link,&bounds));
    CHECK(bounds.left==full.left && bounds.right>bounds.left && bounds.right<full.right);
    CHECK(SendMessageW(window,CLIP_BREADCRUMB,1,0)==XUI_OK);
    HR(IUIAutomationElement_get_CurrentIsOffscreen(link,&offscreen));CHECK(offscreen);
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(link,&bounds));CHECK(bounds.right==bounds.left);
    CHECK(FAILED(IUIAutomationInvokePattern_Invoke(invoke)) && SendMessageW(window,BREADCRUMB_CLICKS,0,0)==1);
    CHECK(SendMessageW(window,CLIP_BREADCRUMB,0,0)==XUI_OK);
    HR(IUIAutomationInvokePattern_Invoke(invoke));CHECK(SendMessageW(window,BREADCRUMB_CLICKS,0,0)==2);
    CHECK(SendMessageW(window,DESTROY_BREADCRUMB,0,0)==XUI_OK);
    CHECK(IUIAutomationElement_get_CurrentName(link,&name)==(HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
    SysFreeString(name);
    IUIAutomationInvokePattern_Release(invoke);
    IUIAutomationElement_Release(text);IUIAutomationElement_Release(link);IUIAutomationElement_Release(root);
    puts("Actual UIA breadcrumb: link Invoke, read-only text, clipping and stale provider passed");
}

static void window_event_count(HWND hwnd,LONG* value,LONG expected,const char* name)
{
    DWORD start=GetTickCount();
    (void)SendMessageW(hwnd,GET_CALLBACKS,0,0);
    while(InterlockedCompareExchange(value,0,0)<expected && GetTickCount()-start<1500)Sleep(10);
    if(InterlockedCompareExchange(value,0,0)!=expected)
        fprintf(stderr,"Window property %s: got %ld, expected %ld\n",name,(long)InterlockedCompareExchange(value,0,0),(long)expected);
    CHECK(InterlockedCompareExchange(value,0,0)==expected);
}
#define WINDOW_EVENTS(member, count) window_event_count(hwnd,&events.member,(count),#member)

static void native_window_pattern_cases(IUIAutomation* client,IUIAutomationElement* host,HWND hwnd,
    IUIAutomationElement* window,IUIAutomationWindowPattern* pattern,RECT full)
{
    PROPERTYID ids[]={UIA_WindowWindowVisualStatePropertyId,UIA_WindowIsTopmostPropertyId,
        UIA_WindowCanMaximizePropertyId,UIA_ExpandCollapseExpandCollapseStatePropertyId};
    uia_event_probe events={.event={&event_probe_vtbl},.property={&property_probe_vtbl},.refs=1};
    IUIAutomationExpandCollapsePattern* expand=NULL;
    enum ExpandCollapseState expanded;
    enum WindowVisualState visual;
    enum WindowInteractionState interaction;
    BOOL value;
    RECT actual;

    HR(IUIAutomationWindowPattern_get_CurrentCanMaximize(pattern,&value));CHECK(value);
    HR(IUIAutomationWindowPattern_get_CurrentCanMinimize(pattern,&value));CHECK(!value);
    CHECK(FAILED(IUIAutomationWindowPattern_SetWindowVisualState(pattern,WindowVisualState_Minimized)));
    HR(IUIAutomationWindowPattern_get_CurrentIsTopmost(pattern,&value));CHECK(!value);
    HR(IUIAutomationElement_GetCurrentPattern(window,UIA_ExpandCollapsePatternId,(IUnknown**)&expand));CHECK(expand);
    (void)SendMessageW(hwnd,GET_CALLBACKS,0,0);
    HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client,window,TreeScope_Element,
        NULL,&events.property,ids,(int)(sizeof(ids)/sizeof(ids[0]))));

    HR(IUIAutomationWindowPattern_SetWindowVisualState(pattern,WindowVisualState_Maximized));
    HR(IUIAutomationWindowPattern_get_CurrentWindowVisualState(pattern,&visual));CHECK(visual==WindowVisualState_Maximized);
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(window,&actual));
    CHECK(actual.right-actual.left>full.right-full.left && actual.bottom-actual.top>full.bottom-full.top);
    WINDOW_EVENTS(window_maximized,1);
    HR(IUIAutomationWindowPattern_SetWindowVisualState(pattern,WindowVisualState_Maximized));
    HR(IUIAutomationExpandCollapsePattern_Collapse(expand));
    HR(IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(expand,&expanded));CHECK(expanded==ExpandCollapseState_Collapsed);
    HR(IUIAutomationWindowPattern_get_CurrentWindowVisualState(pattern,&visual));CHECK(visual==WindowVisualState_Maximized);
    WINDOW_EVENTS(expand_events,1);
    HR(IUIAutomationExpandCollapsePattern_Expand(expand));
    WINDOW_EVENTS(expand_events,2);
    HR(IUIAutomationWindowPattern_SetWindowVisualState(pattern,WindowVisualState_Normal));
    HR(IUIAutomationWindowPattern_get_CurrentWindowVisualState(pattern,&visual));CHECK(visual==WindowVisualState_Normal);
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(window,&actual));CHECK(EqualRect(&full,&actual));
    WINDOW_EVENTS(window_restored,1);
    CHECK(SendMessageW(hwnd,NATIVE_WINDOW_ROUND_TRIP,0,0)==XUI_OK);
    (void)SendMessageW(hwnd,GET_CALLBACKS,0,0);
    Sleep(125);
    WINDOW_EVENTS(window_maximized,1);
    WINDOW_EVENTS(window_restored,1);

    CHECK(SendMessageW(hwnd,NATIVE_WINDOW_TOPMOST,1,0)==XUI_OK);
    HR(IUIAutomationWindowPattern_get_CurrentIsTopmost(pattern,&value));CHECK(value);
    WINDOW_EVENTS(window_topmost,1);
    CHECK(SendMessageW(hwnd,NATIVE_WINDOW_TOPMOST,0,0)==XUI_OK);
    HR(IUIAutomationWindowPattern_get_CurrentIsTopmost(pattern,&value));CHECK(!value);
    WINDOW_EVENTS(window_not_topmost,1);

    CHECK(SendMessageW(hwnd,NATIVE_WINDOW_MAX_POLICY,6,0)==XUI_OK);
    HR(IUIAutomationWindowPattern_get_CurrentCanMaximize(pattern,&value));CHECK(value);
    CHECK(SendMessageW(hwnd,NATIVE_WINDOW_MAX_POLICY,4,0)==XUI_OK);
    HR(IUIAutomationWindowPattern_get_CurrentCanMaximize(pattern,&value));CHECK(!value);
    CHECK(FAILED(IUIAutomationWindowPattern_SetWindowVisualState(pattern,WindowVisualState_Maximized)));
    WINDOW_EVENTS(window_cannot_maximize,1);
    CHECK(SendMessageW(hwnd,NATIVE_WINDOW_MAX_POLICY,5,0)==XUI_OK);
    HR(IUIAutomationWindowPattern_get_CurrentCanMaximize(pattern,&value));CHECK(value);
    WINDOW_EVENTS(window_can_maximize,1);
    CHECK(SendMessageW(hwnd,NATIVE_WINDOW_MAX_POLICY,7,0)==XUI_OK);
    CHECK(SendMessageW(hwnd,NATIVE_WINDOW_ENABLE,0,0)==XUI_OK);
    CHECK(IUIAutomationWindowPattern_SetWindowVisualState(pattern,WindowVisualState_Maximized)==(HRESULT)UIA_E_ELEMENTNOTENABLED);
    CHECK(SendMessageW(hwnd,NATIVE_WINDOW_ENABLE,1,0)==XUI_OK);
    HR(IUIAutomation_RemovePropertyChangedEventHandler(client,window,&events.property));
    IUIAutomationExpandCollapsePattern_Release(expand);

    CHECK(SendMessageW(hwnd,NATIVE_WINDOW_MODAL,1,0)==XUI_OK);
    IUIAutomationElement* dialog=by_name(client,host,L"Native modal message");
    IUIAutomationWindowPattern* modal=NULL;
    HR(IUIAutomationElement_GetCurrentPattern(dialog,UIA_WindowPatternId,(IUnknown**)&modal));CHECK(modal);
    HR(IUIAutomationWindowPattern_get_CurrentIsModal(modal,&value));CHECK(value);
    HR(IUIAutomationWindowPattern_get_CurrentWindowInteractionState(modal,&interaction));
    CHECK(interaction==WindowInteractionState_ReadyForUserInteraction);
    HR(IUIAutomationWindowPattern_get_CurrentWindowInteractionState(pattern,&interaction));
    CHECK(interaction==WindowInteractionState_BlockedByModalWindow);
    CHECK(FAILED(IUIAutomationWindowPattern_SetWindowVisualState(pattern,WindowVisualState_Maximized)));
    IUIAutomationWindowPattern_Release(modal);
    IUIAutomationElement_Release(dialog);
    CHECK(SendMessageW(hwnd,NATIVE_WINDOW_MODAL,0,0)==XUI_OK);
    HR(IUIAutomationWindowPattern_get_CurrentWindowInteractionState(pattern,&interaction));
    CHECK(interaction==WindowInteractionState_ReadyForUserInteraction);
    puts("Actual UIA WindowPattern: maximize, restore, coalesced properties, topmost, expand and modal gating passed");
}
#undef WINDOW_EVENTS

static void native_window_cases(IUIAutomation* client,IUIAutomationElement* host,HWND hwnd)
{
    IUIAutomationElement *window,*hit=NULL,*cover=NULL,*hidden=NULL;
    IUIAutomationCondition* condition=NULL;
    IUIAutomationWindowPattern* pattern=NULL;
    CONTROLTYPEID type;
    RECT full,scaled,collapsed,grown,restored;
    BSTR title=NULL;
    POINT point;
    VARIANT query;
    CHECK(SendMessageW(hwnd,MAKE_NATIVE_WINDOW,0,0)==XUI_OK);
    window=by_name(client,host,L"Native XUI frame");
    HR(IUIAutomationElement_get_CurrentControlType(window,&type));CHECK(type==UIA_WindowControlTypeId);
    HR(IUIAutomationElement_GetCurrentPattern(window,UIA_WindowPatternId,(IUnknown**)&pattern));CHECK(pattern);
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(window,&full));
    point=(POINT){full.left+25,full.top+10};
    CHECK(SendMessageW(hwnd,MAKE_COVER_WINDOW,0,0)==XUI_OK);
    cover=by_name(client,host,L"Native covering frame");
    HR(IUIAutomation_ElementFromPoint(client,point,&hit));CHECK(hit);
    named(hit,L"Native covering frame");
    IUIAutomationElement_Release(hit);hit=NULL;
    CHECK(SendMessageW(hwnd,HIDE_COVER_WINDOW,0,0)==XUI_OK);
    VariantInit(&query);query.vt=VT_BSTR;query.bstrVal=SysAllocString(L"Native covering frame");CHECK(query.bstrVal);
    HR(IUIAutomation_CreatePropertyCondition(client,UIA_NamePropertyId,query,&condition));
    VariantClear(&query);
    HR(IUIAutomationElement_FindFirst(host,TreeScope_Descendants,condition,&hidden));CHECK(!hidden);
    IUIAutomationCondition_Release(condition);
    HR(IUIAutomation_ElementFromPoint(client,point,&hit));CHECK(hit);
    named(hit,L"Native XUI frame");
    IUIAutomationElement_Release(hit);
    IUIAutomationElement_Release(cover);
    CHECK(SendMessageW(hwnd,DESTROY_COVER_WINDOW,0,0)==XUI_OK);
    CHECK(SendMessageW(hwnd,NATIVE_WINDOW_PROJECTION,1,0)==XUI_OK);
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(window,&scaled));
    CHECK(abs((scaled.right-scaled.left)*4-(full.right-full.left)*5)<=4);
    CHECK(abs((scaled.bottom-scaled.top)*4-(full.bottom-full.top)*5)<=4);
    CHECK(scaled.left>full.left && scaled.top>full.top);
    point=(POINT){scaled.left+25,scaled.top+10};
    HR(IUIAutomation_ElementFromPoint(client,point,&hit));CHECK(hit);
    named(hit,L"Native XUI frame");
    IUIAutomationElement_Release(hit);
    CHECK(SendMessageW(hwnd,NATIVE_WINDOW_PROJECTION,0,0)==XUI_OK);
    CHECK(SendMessageW(hwnd,COLLAPSE_NATIVE_WINDOW,1,0)==XUI_OK);
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(window,&collapsed));
    CHECK(collapsed.top==full.top && collapsed.bottom<full.bottom);
    CHECK(SendMessageW(hwnd,NATIVE_WINDOW_CHROME,0,0)==XUI_OK);
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(window,&grown));
    CHECK(grown.top==collapsed.top && grown.bottom>collapsed.bottom && grown.bottom<full.bottom);
    CHECK(SendMessageW(hwnd,COLLAPSE_NATIVE_WINDOW,0,0)==XUI_OK);
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(window,&restored));
    CHECK(EqualRect(&full,&restored));
    native_window_pattern_cases(client,host,hwnd,window,pattern,full);

    CHECK(SendMessageW(hwnd,NATIVE_WINDOW_SHOW_CLOSE,0,0)==XUI_OK);
    CHECK(FAILED(IUIAutomationWindowPattern_Close(pattern)) && SendMessageW(hwnd,NATIVE_WINDOW_CLOSES,0,0)==0);
    CHECK(SendMessageW(hwnd,NATIVE_WINDOW_SHOW_CLOSE,1,0)==XUI_OK);
    HR(IUIAutomationWindowPattern_Close(pattern));CHECK(SendMessageW(hwnd,NATIVE_WINDOW_CLOSES,0,0)==1);
    CHECK(SendMessageW(hwnd,DESTROY_NATIVE_WINDOW,0,0)==XUI_OK);
    CHECK(IUIAutomationElement_get_CurrentName(window,&title)==(HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
    SysFreeString(title);
    IUIAutomationWindowPattern_Release(pattern);
    IUIAutomationElement_Release(window);
    puts("Actual UIA Window: overlay traversal, stacked point hits, 125% projection, caption bounds, Close and stale provider passed");
}

static void scroll_percents(IUIAutomationScrollPattern* pattern,double x,double y)
{
    double horizontal,vertical;
    HR(IUIAutomationScrollPattern_get_CurrentHorizontalScrollPercent(pattern,&horizontal));
    HR(IUIAutomationScrollPattern_get_CurrentVerticalScrollPercent(pattern,&vertical));
    CHECK(horizontal==x && vertical==y);
}

static void scroll_wait_events(uia_event_probe* probe,const LONG expected[SCROLL_PROPERTY_COUNT],const char* phase)
{
    DWORD start=GetTickCount();
    LONG counts[SCROLL_PROPERTY_COUNT];
    for(;;) {
        int same=1,extra=0;
        for(int i=0;i<SCROLL_PROPERTY_COUNT;i++) {
            counts[i]=InterlockedCompareExchange(&probe->scroll_counts[i],0,0);
            same&=counts[i]==expected[i];
            extra|=counts[i]>expected[i];
        }
        if(same) return;
        if(extra || GetTickCount()-start>=2500) {
            fprintf(stderr,"UIA scroll notifications %s: counts %ld,%ld,%ld,%ld,%ld,%ld\n",phase,
                (long)counts[0],(long)counts[1],(long)counts[2],(long)counts[3],(long)counts[4],(long)counts[5]);
            CHECK(0);
        }
        Sleep(10);
    }
}
static void scroll_event_value(uia_event_probe* probe,int property,double expected)
{
    const LONG64 bits=InterlockedCompareExchange64(&probe->scroll_values[property],0,0);
    double value;
    memcpy(&value,&bits,sizeof(value));
    CHECK(fabs(value-expected)<0.000001);
}
static void scroll_notification_cases(IUIAutomation* client,IUIAutomationElement* view,
    IUIAutomationScrollPattern* scroll,HWND window)
{
    uia_event_probe events={0};
    double wheel_percent,resized_percent;
    events.property.lpVtbl=&property_probe_vtbl;
    events.event.lpVtbl=&event_probe_vtbl;
    events.refs=1;
    CHECK(SendMessageW(window,SCROLL_NOTIFY,SCROLL_NOTIFY_RESET,0)==XUI_OK);
    scroll_percents(scroll,0,0);
    LRESULT changes=SendMessageW(window,SCROLL_SERVER_CHANGE_COUNT,0,0);
    HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client,view,TreeScope_Element,NULL,
        &events.property,scroll_event_ids,SCROLL_PROPERTY_COUNT));

    CHECK(SendMessageW(window,SCROLL_NOTIFY,SCROLL_NOTIFY_OFFSETS,0)==XUI_OK);
    scroll_wait_events(&events,(const LONG[]){1,1,0,0,0,0},"coalesced offsets");
    scroll_event_value(&events,SCROLL_H_PERCENT,25);
    scroll_event_value(&events,SCROLL_V_PERCENT,50);
    CHECK(SendMessageW(window,SCROLL_SERVER_CHANGE_COUNT,0,0)==changes);
    CHECK(SendMessageW(window,SCROLL_NOTIFY,SCROLL_NOTIFY_NOOP,0)==XUI_OK);
    Sleep(100);
    scroll_wait_events(&events,(const LONG[]){1,1,0,0,0,0},"reverted offsets");

    CHECK(SendMessageW(window,SCROLL_NOTIFY,SCROLL_NOTIFY_WHEEL,0)==XUI_OK);
    HR(IUIAutomationScrollPattern_get_CurrentVerticalScrollPercent(scroll,&wheel_percent));
    CHECK(wheel_percent>50 && wheel_percent<100);
    scroll_wait_events(&events,(const LONG[]){1,2,0,0,0,0},"wheel");
    scroll_event_value(&events,SCROLL_V_PERCENT,wheel_percent);
    CHECK(SendMessageW(window,SCROLL_SERVER_CHANGE_COUNT,0,0)==changes+1);

    CHECK(SendMessageW(window,SCROLL_NOTIFY,SCROLL_NOTIFY_NARROW,0)==XUI_OK);
    scroll_wait_events(&events,(const LONG[]){2,2,1,0,1,0},"axis disabled");
    scroll_event_value(&events,SCROLL_H_PERCENT,-1);
    scroll_event_value(&events,SCROLL_H_VIEW,100);
    scroll_event_value(&events,SCROLL_H_ENABLED,0);

    CHECK(SendMessageW(window,SCROLL_NOTIFY,SCROLL_NOTIFY_RESIZE,0)==XUI_OK);
    HR(IUIAutomationScrollPattern_get_CurrentVerticalScrollPercent(scroll,&resized_percent));
    CHECK(resized_percent>wheel_percent && resized_percent<100);
    scroll_wait_events(&events,(const LONG[]){2,3,1,1,1,0},"viewport resized");
    scroll_event_value(&events,SCROLL_V_VIEW,25);
    scroll_event_value(&events,SCROLL_V_PERCENT,resized_percent);

    HR(IUIAutomationScrollPattern_SetScrollPercent(scroll,-1,25));
    SendMessageW(window,GET_CALLBACKS,0,0);
    scroll_wait_events(&events,(const LONG[]){2,4,1,1,1,0},"UIA scroll");
    scroll_event_value(&events,SCROLL_V_PERCENT,25);

    CHECK(SendMessageW(window,SCROLL_NOTIFY,SCROLL_NOTIFY_SHORT,0)==XUI_OK);
    scroll_wait_events(&events,(const LONG[]){2,5,1,2,1,1},"vertical axis disabled");
    scroll_event_value(&events,SCROLL_V_PERCENT,-1);
    scroll_event_value(&events,SCROLL_V_VIEW,100);
    scroll_event_value(&events,SCROLL_V_ENABLED,0);

    CHECK(SendMessageW(window,SCROLL_NOTIFY,SCROLL_NOTIFY_RESTORE_VERTICAL,0)==XUI_OK);
    scroll_wait_events(&events,(const LONG[]){2,6,1,3,1,2},"vertical axis restored");
    scroll_event_value(&events,SCROLL_V_PERCENT,25);
    scroll_event_value(&events,SCROLL_V_VIEW,25);
    scroll_event_value(&events,SCROLL_V_ENABLED,1);
    Sleep(100);
    scroll_wait_events(&events,(const LONG[]){2,6,1,3,1,2},"settled");
    CHECK(SendMessageW(window,SCROLL_SERVER_CHANGE_COUNT,0,0)==changes+2);
    CHECK(InterlockedCompareExchange(&events.scroll_bad_type,0,0)==0);
    HR(IUIAutomation_RemovePropertyChangedEventHandler(client,view,&events.property));
    puts("Actual UIA ScrollView notifications: offset, coalescing, wheel, axis, resizing and UIA action passed");
}
static void scroll_frame_cases(IUIAutomation* client,IUIAutomationElement* host,HWND window)
{
    IUIAutomationElement *frame,*child,*view,*owned;
    IUIAutomationScrollPattern* scroll=NULL;
    IUnknown* pattern=NULL;
    uia_event_probe events={0};
    BOOL can_scroll;
    double value;
    CHECK(SendMessageW(window,SCROLL_FRAME_TEST,FRAME_CREATE,0)==XUI_OK);
    frame=by_name(client,host,L"Native standalone scroll frame");
    HR(IUIAutomationElement_GetCurrentPattern(frame,UIA_ScrollPatternId,(IUnknown**)&scroll));
    CHECK(scroll!=NULL && "standalone ScrollFrame must expose ScrollPattern");
    child=by_name(client,frame,L"Standalone frame child");
    HR(IUIAutomationElement_GetCurrentPattern(child,UIA_ScrollItemPatternId,&pattern));CHECK(!pattern);
    view=by_name(client,host,L"Native owning scroll view");
    owned=by_name(client,view,L"Native owned scroll frame");
    HR(IUIAutomationElement_GetCurrentPattern(owned,UIA_ScrollPatternId,&pattern));CHECK(!pattern);
    HR(IUIAutomationElement_GetCurrentPattern(view,UIA_ScrollPatternId,&pattern));CHECK(pattern);
    IUnknown_Release(pattern);
    IUIAutomationElement_Release(owned);IUIAutomationElement_Release(view);IUIAutomationElement_Release(child);

    HR(IUIAutomationScrollPattern_get_CurrentHorizontallyScrollable(scroll,&can_scroll));CHECK(can_scroll);
    HR(IUIAutomationScrollPattern_get_CurrentVerticallyScrollable(scroll,&can_scroll));CHECK(can_scroll);
    HR(IUIAutomationScrollPattern_get_CurrentHorizontalViewSize(scroll,&value));CHECK(fabs(value-100.0/3)<0.000001);
    HR(IUIAutomationScrollPattern_get_CurrentVerticalViewSize(scroll,&value));CHECK(fabs(value-200.0/7)<0.000001);
    scroll_percents(scroll,0,0);
    events.property.lpVtbl=&property_probe_vtbl;events.event.lpVtbl=&event_probe_vtbl;events.refs=1;
    HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client,frame,TreeScope_Element,NULL,
        &events.property,scroll_event_ids,SCROLL_PROPERTY_COUNT));

    HR(IUIAutomationScrollPattern_SetScrollPercent(scroll,50,-1));
    HR(IUIAutomationScrollPattern_SetScrollPercent(scroll,50,-1));
    HR(IUIAutomationScrollPattern_Scroll(scroll,ScrollAmount_NoAmount,ScrollAmount_SmallIncrement));
    scroll_percents(scroll,50,6.25);
    CHECK(SendMessageW(window,SCROLL_FRAME_TEST,FRAME_COUNT,0)==2);
    scroll_wait_events(&events,(const LONG[]){1,1,0,0,0,0},"frame UIA actions");
    scroll_event_value(&events,SCROLL_H_PERCENT,50);
    scroll_event_value(&events,SCROLL_V_PERCENT,6.25);

    CHECK(SendMessageW(window,SCROLL_FRAME_TEST,FRAME_OFFSETS,0)==XUI_OK);
    scroll_wait_events(&events,(const LONG[]){2,2,0,0,0,0},"frame coalesced offsets");
    scroll_event_value(&events,SCROLL_H_PERCENT,25);
    scroll_event_value(&events,SCROLL_V_PERCENT,50);
    CHECK(SendMessageW(window,SCROLL_FRAME_TEST,FRAME_REVERT,0)==XUI_OK);
    CHECK(SendMessageW(window,SCROLL_FRAME_TEST,FRAME_NARROW,0)==XUI_OK);
    scroll_wait_events(&events,(const LONG[]){3,2,1,0,1,0},"frame horizontal axis disabled");
    scroll_event_value(&events,SCROLL_H_PERCENT,-1);
    scroll_event_value(&events,SCROLL_H_VIEW,100);
    scroll_event_value(&events,SCROLL_H_ENABLED,0);
    CHECK(IUIAutomationScrollPattern_SetScrollPercent(scroll,10,0)==(HRESULT)UIA_E_INVALIDOPERATION);
    CHECK(SendMessageW(window,SCROLL_FRAME_TEST,FRAME_DISABLE,0)==XUI_OK);
    CHECK(IUIAutomationScrollPattern_SetScrollPercent(scroll,-1,90)==(HRESULT)UIA_E_ELEMENTNOTENABLED);
    CHECK(SendMessageW(window,SCROLL_FRAME_TEST,FRAME_ENABLE,0)==XUI_OK);
    scroll_percents(scroll,-1,50);
    CHECK(SendMessageW(window,SCROLL_FRAME_TEST,FRAME_COUNT,0)==2);

    CHECK(SendMessageW(window,SCROLL_FRAME_TEST,FRAME_HIDE_WITH_CHANGE,0)==XUI_OK);
    Sleep(100);
    scroll_wait_events(&events,(const LONG[]){3,2,1,0,1,0},"hidden frame suppresses notifications");
    CHECK(InterlockedCompareExchange(&events.scroll_bad_type,0,0)==0);
    HR(IUIAutomation_RemovePropertyChangedEventHandler(client,frame,&events.property));
    CHECK(SendMessageW(window,SCROLL_FRAME_TEST,FRAME_DESTROY,0)==XUI_OK);
    CHECK(IUIAutomationScrollPattern_SetScrollPercent(scroll,-1,0)==(HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
    IUIAutomationScrollPattern_Release(scroll);IUIAutomationElement_Release(frame);
    puts("Actual UIA ScrollFrame: standalone actions, coalesced properties, ownership, hidden state and lifetime passed");
}
static void scroll_view_cases(IUIAutomation* client,IUIAutomationElement* host,HWND window)
{
    const wchar_t* bars[]={L"Native horizontal scrollbar",L"Native vertical scrollbar"};
    const enum OrientationType expected[]={OrientationType_Horizontal,OrientationType_Vertical};
    IUIAutomationElement* view;
    IUIAutomationScrollPattern* scroll=NULL;
    BOOL can_scroll;
    double value;
    VARIANT property_value;
    CHECK(SendMessageW(window,MAKE_SCROLL_VIEW,0,0)==XUI_OK);
    view=by_name(client,host,L"Native scroll view");
    HR(IUIAutomationElement_GetCurrentPattern(view,UIA_ScrollPatternId,(IUnknown**)&scroll));
    CHECK(scroll);
    HR(IUIAutomationScrollPattern_get_CurrentHorizontallyScrollable(scroll,&can_scroll));CHECK(can_scroll);
    HR(IUIAutomationScrollPattern_get_CurrentVerticallyScrollable(scroll,&can_scroll));CHECK(can_scroll);
    HR(IUIAutomationScrollPattern_get_CurrentHorizontalViewSize(scroll,&value));CHECK(value>33.3 && value<33.4);
    HR(IUIAutomationScrollPattern_get_CurrentVerticalViewSize(scroll,&value));CHECK(value==20);
    scroll_percents(scroll,0,0);
    HR(IUIAutomationScrollPattern_SetScrollPercent(scroll,25,50));
    scroll_percents(scroll,25,50);
    CHECK(SendMessageW(window,SCROLL_SERVER_CHANGE_COUNT,0,0)==1);
    HR(IUIAutomationScrollPattern_Scroll(scroll,ScrollAmount_SmallIncrement,ScrollAmount_LargeDecrement));
    scroll_percents(scroll,30,25);
    CHECK(IUIAutomationScrollPattern_SetScrollPercent(scroll,10,101)==E_INVALIDARG);
    scroll_percents(scroll,30,25);
    CHECK(SendMessageW(window,SCROLL_SERVER_CHANGE_COUNT,0,0)==2);
    HR(IUIAutomationScrollPattern_SetScrollPercent(scroll,-1,100));
    scroll_percents(scroll,30,100);
    VariantInit(&property_value);
    HR(IUIAutomationElement_GetCurrentPropertyValue(view,UIA_ScrollVerticalScrollPercentPropertyId,&property_value));
    CHECK(property_value.vt==VT_R8 && property_value.dblVal==100);VariantClear(&property_value);
    {
        IUIAutomationElement* child=by_name(client,view,L"Native scroll child");
        IUIAutomationScrollItemPattern* item=NULL;
        RECT bounds;
        HR(IUIAutomationElement_get_CurrentBoundingRectangle(child,&bounds));
        CHECK(bounds.right==bounds.left || bounds.bottom==bounds.top);
        HR(IUIAutomationElement_GetCurrentPattern(child,UIA_ScrollItemPatternId,(IUnknown**)&item));CHECK(item);
        HR(IUIAutomationScrollItemPattern_ScrollIntoView(item));
        HR(IUIAutomationElement_get_CurrentBoundingRectangle(child,&bounds));
        CHECK(bounds.right-bounds.left==80 && bounds.bottom-bounds.top==24);
        scroll_percents(scroll,60,70.3125);
        HR(IUIAutomationScrollPattern_SetScrollPercent(scroll,30,100));
        IUIAutomationScrollItemPattern_Release(item);IUIAutomationElement_Release(child);
    }
    CHECK(SendMessageW(window,SCROLL_SERVER_ENABLE,FALSE,0)==XUI_OK);
    HR(IUIAutomationScrollPattern_get_CurrentVerticallyScrollable(scroll,&can_scroll));CHECK(can_scroll);
    CHECK(IUIAutomationScrollPattern_SetScrollPercent(scroll,-1,0)==(HRESULT)UIA_E_ELEMENTNOTENABLED);
    scroll_percents(scroll,30,100);
    CHECK(SendMessageW(window,SCROLL_SERVER_ENABLE,TRUE,0)==XUI_OK);
    CHECK(SendMessageW(window,SCROLL_SERVER_NARROW,0,0)==XUI_OK);
    HR(IUIAutomationScrollPattern_get_CurrentHorizontallyScrollable(scroll,&can_scroll));CHECK(!can_scroll);
    HR(IUIAutomationScrollPattern_get_CurrentHorizontalViewSize(scroll,&value));CHECK(value==100);
    scroll_percents(scroll,-1,100);
    CHECK(IUIAutomationScrollPattern_SetScrollPercent(scroll,0,0)==(HRESULT)UIA_E_INVALIDOPERATION);
    scroll_percents(scroll,-1,100);
    HR(IUIAutomationScrollPattern_Scroll(scroll,ScrollAmount_NoAmount,ScrollAmount_SmallDecrement));
    scroll_percents(scroll,-1,96.875);
    for(int i=0;i<2;i++) {
        IUIAutomationElement* bar=by_name(client,host,bars[i]);
        IUnknown* pattern=NULL;
        enum OrientationType orientation;
        HR(IUIAutomationElement_get_CurrentOrientation(bar,&orientation));CHECK(orientation==expected[i]);
        HR(IUIAutomationElement_GetCurrentPattern(bar,UIA_ScrollPatternId,&pattern));CHECK(!pattern);
        HR(IUIAutomationElement_GetCurrentPattern(bar,UIA_RangeValuePatternId,&pattern));CHECK(pattern);
        IUnknown_Release(pattern);IUIAutomationElement_Release(bar);
    }
    scroll_notification_cases(client,view,scroll,window);
    CHECK(SendMessageW(window,SCROLL_SERVER_DESTROY_ON_CHANGE,0,0)==XUI_OK);
    HRESULT result=IUIAutomationScrollPattern_SetScrollPercent(scroll,-1,0);
    CHECK(SUCCEEDED(result) || result==(HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
    CHECK(IUIAutomationScrollPattern_SetScrollPercent(scroll,-1,0)==(HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
    IUIAutomationScrollPattern_Release(scroll);IUIAutomationElement_Release(view);
    puts("Actual UIA ScrollView: axes, percentages, increments, disabled state, lifetime and scrollbar orientation passed");
}
static void nested_scroll_cases(IUIAutomation* client,IUIAutomationElement* host,HWND window)
{
    IUIAutomationScrollItemPattern *item=NULL,*wide_item=NULL;
    IUIAutomationElement *target,*wide;
    RECT bounds;
    CHECK(SendMessageW(window,MAKE_NESTED_SCROLL,0,0)==XUI_OK);
    target=by_name(client,host,L"Nested scroll target");
    wide=by_name(client,host,L"Oversized scroll target");
    HR(IUIAutomationElement_GetCurrentPattern(target,UIA_ScrollItemPatternId,(IUnknown**)&item));CHECK(item);
    HR(IUIAutomationElement_GetCurrentPattern(wide,UIA_ScrollItemPatternId,(IUnknown**)&wide_item));CHECK(wide_item);
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(target,&bounds));
    CHECK(bounds.right==bounds.left || bounds.bottom==bounds.top);
    HR(IUIAutomationScrollItemPattern_ScrollIntoView(item));
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(target,&bounds));
    CHECK(bounds.right-bounds.left==70 && bounds.bottom-bounds.top==24);
    HR(IUIAutomationScrollItemPattern_ScrollIntoView(item));
    CHECK(SendMessageW(window,NESTED_SCROLL_CHANGE_COUNT,0,0)==1);
    CHECK(SendMessageW(window,NESTED_SCROLL_CHANGE_COUNT,1,0)==1);

    CHECK(SendMessageW(window,NESTED_SCROLL_RESET,NESTED_KEEP,0)==XUI_OK);
    HR(IUIAutomationScrollItemPattern_ScrollIntoView(wide_item));
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(wide,&bounds));
    CHECK(bounds.right-bounds.left==180 && bounds.bottom-bounds.top==140);
    HR(IUIAutomationScrollItemPattern_ScrollIntoView(wide_item));
    CHECK(SendMessageW(window,NESTED_SCROLL_CHANGE_COUNT,0,0)==1);
    CHECK(SendMessageW(window,NESTED_SCROLL_CHANGE_COUNT,1,0)==1);

    CHECK(SendMessageW(window,NESTED_SCROLL_RESET,NESTED_MOVE_TARGET,0)==XUI_OK);
    CHECK(IUIAutomationScrollItemPattern_ScrollIntoView(item)==(HRESULT)UIA_E_INVALIDOPERATION);
    CHECK(SendMessageW(window,NESTED_SCROLL_CHANGE_COUNT,0,0)==1);
    CHECK(SendMessageW(window,NESTED_SCROLL_CHANGE_COUNT,1,0)==0);

    CHECK(SendMessageW(window,NESTED_SCROLL_RESET,NESTED_DESTROY_TARGET,0)==XUI_OK);
    CHECK(IUIAutomationScrollItemPattern_ScrollIntoView(item)==(HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
    CHECK(SendMessageW(window,NESTED_SCROLL_CHANGE_COUNT,0,0)==1);
    CHECK(SendMessageW(window,NESTED_SCROLL_CHANGE_COUNT,1,0)==0);
    IUIAutomationScrollItemPattern_Release(wide_item);IUIAutomationElement_Release(wide);
    IUIAutomationScrollItemPattern_Release(item);IUIAutomationElement_Release(target);
    puts("Actual UIA nested scrolling: both views reveal, oversized bounds stay clipped, callback move/destruction stops propagation");
}
static void progress_patterns(IUIAutomationElement* element,int numeric,const wchar_t* text,
    double number)
{
    IUIAutomationValuePattern* value=NULL;
    IUIAutomationRangeValuePattern* range=NULL;
    BOOL readonly=FALSE;
    BSTR current=NULL;
    double minimum=0,maximum=0,actual=0;
    HR(IUIAutomationElement_GetCurrentPattern(element,UIA_ValuePatternId,(IUnknown**)&value));
    HR(IUIAutomationElement_GetCurrentPattern(element,UIA_RangeValuePatternId,(IUnknown**)&range));
    CHECK((value!=NULL)==(text!=NULL) && (range!=NULL)==numeric);
    if(value) {
        HR(IUIAutomationValuePattern_get_CurrentIsReadOnly(value,&readonly));CHECK(readonly);
        CHECK(FAILED(IUIAutomationValuePattern_SetValue(value,L"client edit")));
        HR(IUIAutomationValuePattern_get_CurrentValue(value,&current));
        CHECK(current && !wcscmp(current,text));SysFreeString(current);
        IUIAutomationValuePattern_Release(value);
    }
    if(range) {
        readonly=FALSE;
        HR(IUIAutomationRangeValuePattern_get_CurrentIsReadOnly(range,&readonly));CHECK(readonly);
        CHECK(FAILED(IUIAutomationRangeValuePattern_SetValue(range,100.0)));
        HR(IUIAutomationRangeValuePattern_get_CurrentMinimum(range,&minimum));
        HR(IUIAutomationRangeValuePattern_get_CurrentMaximum(range,&maximum));
        HR(IUIAutomationRangeValuePattern_get_CurrentValue(range,&actual));
        CHECK(minimum==10.0 && maximum==110.0 && actual==number);
        IUIAutomationRangeValuePattern_Release(range);
    }
}
static void progress_refresh_cases(IUIAutomation* client,IUIAutomationElement* element,HWND window)
{
    const struct {
        const char* name;
        UINT message;
        WPARAM argument;
        const wchar_t* text;
        LONG payload;
        double number; /* Negative means RangeValue is absent. */
        int availability;
        int range_events;
        int range_availability;
    } steps[]={
        {"template change",PROGRESS_REFRESH_TEXT,PROGRESS_REFRESH_LOADING,L"Loading 50%",1,-1,0,0,0},
        {"identical template",PROGRESS_REFRESH_TEXT,PROGRESS_REFRESH_LOADING,L"Loading 50%",0,-1,0,0,0},
        {"equivalent display",PROGRESS_REFRESH_TEXT,PROGRESS_REFRESH_EQUIVALENT,L"Loading 50%",0,-1,0,0,0},
        {"visible recolor",PROGRESS_TEXT_STYLE,PROGRESS_TEXT_OPAQUE,L"Loading 50%",0,-1,0,0,0},
        {"style hides Value",PROGRESS_TEXT_STYLE,PROGRESS_TEXT_HIDDEN,NULL,0,-1,-1,0,0},
        {"hidden template edit",PROGRESS_REFRESH_TEXT,PROGRESS_REFRESH_HIDDEN_EDIT,NULL,0,-1,0,0,0},
        {"style reveals Value",PROGRESS_TEXT_STYLE,PROGRESS_TEXT_DEFAULT,L"Ready 60",2,-1,1,0,0},
        {"identical style",PROGRESS_TEXT_STYLE,PROGRESS_TEXT_DEFAULT,L"Ready 60",0,-1,0,0,0},
        {"RangeValue appears",PROGRESS_MODE,0,L"Ready 60",0,60,0,1,1},
        {"determinate template change",PROGRESS_REFRESH_TEXT,PROGRESS_REFRESH_DETERMINATE,L"Done 60",3,60,0,0,0},
        {"coalesced text and number round trip",PROGRESS_ROUNDTRIP,0,L"Done 60",0,60,0,0,0},
        {"empty template hides Value",PROGRESS_TEXT,0,NULL,0,60,-1,0,0},
        {"numeric-only value change",PROGRESS_VALUE,65,NULL,0,65,0,1,0},
        {"same-pixel numeric value change",PROGRESS_SUBPIXEL_VALUE,521,NULL,0,65.125,0,1,0},
        {"move to upper edge",PROGRESS_VALUE,110,NULL,0,110,0,1,0},
        {"same-pixel range clamp",PROGRESS_SUBPIXEL_CLAMP,0,NULL,0,109.875,0,1,0},
        {"RangeValue disappears",PROGRESS_MODE,1,NULL,0,-1,0,0,-1}
    };
    PROPERTYID properties[]={UIA_ValueValuePropertyId,UIA_RangeValueValuePropertyId,
        UIA_IsValuePatternAvailablePropertyId,UIA_IsRangeValuePatternAvailablePropertyId};
    uia_event_probe events={0};
    int passed=1;
    events.property.lpVtbl=&property_probe_vtbl;events.event.lpVtbl=&event_probe_vtbl;events.refs=1;
    CHECK(SendMessageW(window,PROGRESS_MODE,1,0)==XUI_OK);
    CHECK(SendMessageW(window,PROGRESS_TEXT,1,0)==XUI_OK);
    SendMessageW(window,GET_CALLBACKS,0,0);
    progress_patterns(element,0,L"50%",0.0);
    HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client,element,TreeScope_Element,
        NULL,&events.property,properties,(int)(sizeof(properties)/sizeof(properties[0]))));
    for(size_t i=0;i<sizeof(steps)/sizeof(steps[0]);i++) {
        LONG count,payload,range,on,off,range_on,range_off;
        DWORD start;
        InterlockedExchange(&events.progress_value_payload,0);
        CHECK(SendMessageW(window,steps[i].message,steps[i].argument,0)==XUI_OK);
        SendMessageW(window,GET_CALLBACKS,0,0);
        progress_patterns(element,steps[i].number>=0,steps[i].text,steps[i].number);
        start=GetTickCount();
        while(GetTickCount()-start<1000 &&
            ((steps[i].payload && !InterlockedCompareExchange(&events.progress_value_events,0,0)) ||
             (steps[i].availability>0 && !InterlockedCompareExchange(&events.progress_value_available_on,0,0)) ||
             (steps[i].availability<0 && !InterlockedCompareExchange(&events.progress_value_available_off,0,0)) ||
             (steps[i].range_events && !InterlockedCompareExchange(&events.range_events,0,0)) ||
             (steps[i].range_availability>0 && !InterlockedCompareExchange(&events.progress_range_available_on,0,0)) ||
             (steps[i].range_availability<0 && !InterlockedCompareExchange(&events.progress_range_available_off,0,0)))) Sleep(10);
        Sleep(150);
        count=InterlockedExchange(&events.progress_value_events,0);
        payload=InterlockedCompareExchange(&events.progress_value_payload,0,0);
        range=InterlockedExchange(&events.range_events,0);
        on=InterlockedExchange(&events.progress_value_available_on,0);
        off=InterlockedExchange(&events.progress_value_available_off,0);
        range_on=InterlockedExchange(&events.progress_range_available_on,0);
        range_off=InterlockedExchange(&events.progress_range_available_off,0);
        printf("Actual UIA Progress refresh: %s: Value=%ld payload=%ld RangeValue=%ld available=%ld/%ld range available=%ld/%ld\n",
            steps[i].name,(long)count,(long)payload,(long)range,(long)on,(long)off,(long)range_on,(long)range_off);
        passed &= count==(steps[i].payload!=0) && payload==steps[i].payload && range==steps[i].range_events &&
            on==(steps[i].availability>0) && off==(steps[i].availability<0) &&
            range_on==(steps[i].range_availability>0) && range_off==(steps[i].range_availability<0);
        if(steps[i].message==PROGRESS_SUBPIXEL_VALUE || steps[i].message==PROGRESS_SUBPIXEL_CLAMP) {
            LONG64 bits=InterlockedCompareExchange64(&events.range_latest,0,0);
            double latest;
            memcpy(&latest,&bits,sizeof(latest));
            passed &= latest==steps[i].number;
        }
    }
    HR(IUIAutomation_RemovePropertyChangedEventHandler(client,element,&events.property));
    fflush(stdout);
    CHECK(passed);
}

static void progress_cases(IUIAutomation* client,IUIAutomationElement* host,HWND window)
{
    PROPERTYID properties[]={UIA_ValueValuePropertyId,UIA_RangeValueValuePropertyId};
    IUIAutomationElement* element;
    IUIAutomationValuePattern* before=NULL;
    uia_event_probe events={0};
    CONTROLTYPEID type=0;
    BSTR hidden=NULL;
    DWORD started;
    LONG text_events,range_events;
    events.property.lpVtbl=&property_probe_vtbl;events.event.lpVtbl=&event_probe_vtbl;events.refs=1;
    CHECK(SendMessageW(window,MAKE_PROGRESS,0,0)==XUI_OK);
    element=by_name(client,host,L"Native progress");
    HR(IUIAutomationElement_get_CurrentControlType(element,&type));CHECK(type==UIA_ProgressBarControlTypeId);
    progress_patterns(element,1,NULL,35.0);
    CHECK(SendMessageW(window,PROGRESS_MODE,1,0)==XUI_OK);
    progress_patterns(element,0,NULL,0.0);
    CHECK(SendMessageW(window,PROGRESS_MODE,0,0)==XUI_OK);
    CHECK(SendMessageW(window,PROGRESS_TEXT,1,0)==XUI_OK);
    SendMessageW(window,GET_CALLBACKS,0,0);
    HR(IUIAutomationElement_GetCurrentPattern(element,UIA_ValuePatternId,(IUnknown**)&before));
    if(before) progress_patterns(element,1,L"25%",35.0);
    HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client,element,TreeScope_Element,
        NULL,&events.property,properties,(int)(sizeof(properties)/sizeof(properties[0]))));
    CHECK(SendMessageW(window,PROGRESS_VALUE,60,0)==XUI_OK);
    started=GetTickCount();
    do {
        text_events=InterlockedCompareExchange(&events.progress_text_events,0,0);
        range_events=InterlockedCompareExchange(&events.progress_range_events,0,0);
        if(text_events && range_events) break;
        Sleep(10);
    } while(GetTickCount()-started<3000);
    HR(IUIAutomation_RemovePropertyChangedEventHandler(client,element,&events.property));
    printf("Actual UIA Progress: initial Value %s; server update text events %ld, range events %ld\n",
        before ? "present" : "missing",(long)text_events,(long)range_events);
    fflush(stdout);
    CHECK(before && text_events==1 && range_events==1);
    progress_patterns(element,1,L"50%",60.0);
    CHECK(SendMessageW(window,PROGRESS_MODE,1,0)==XUI_OK);
    progress_patterns(element,0,L"50%",0.0);
    CHECK(SendMessageW(window,PROGRESS_MODE,0,0)==XUI_OK);
    CHECK(SendMessageW(window,PROGRESS_TEXT_STYLE,PROGRESS_TEXT_HIDDEN,0)==XUI_OK);
    progress_patterns(element,1,NULL,60.0);
    (void)IUIAutomationValuePattern_get_CurrentValue(before,&hidden);
    CHECK(!hidden || !*hidden);SysFreeString(hidden);
    IUIAutomationValuePattern_Release(before);
    CHECK(SendMessageW(window,PROGRESS_TEXT_STYLE,PROGRESS_TEXT_FILL_ONLY,0)==XUI_OK);
    CHECK(SendMessageW(window,PROGRESS_VALUE,110,0)==XUI_OK);
    progress_patterns(element,1,L"100%",110.0);
    CHECK(SendMessageW(window,PROGRESS_VALUE,10,0)==XUI_OK);
    progress_patterns(element,1,NULL,10.0);
    CHECK(SendMessageW(window,PROGRESS_TEXT_STYLE,PROGRESS_TEXT_DEFAULT,0)==XUI_OK);
    CHECK(SendMessageW(window,PROGRESS_VALUE,60,0)==XUI_OK);
    progress_patterns(element,1,L"50%",60.0);
    CHECK(SendMessageW(window,PROGRESS_TEXT,0,0)==XUI_OK);
    progress_patterns(element,1,NULL,60.0);
    progress_refresh_cases(client,element,window);
    IUIAutomationElement_Release(element);
    puts("Actual UIA Progress: numeric, text-only, simultaneous, silent and hidden-text modes passed");
}
static void role_matrix_cases(IUIAutomation* client,IUIAutomationElement* host,HWND window_handle)
{
    IUIAutomationElement *root=by_name(client,host,L"Role matrix"),*focused=NULL;
    PROPERTYID properties[]={UIA_RangeValueValuePropertyId,UIA_ExpandCollapseExpandCollapseStatePropertyId};
    uia_event_probe events={0};BOOL has_focus=TRUE,focusable=FALSE;size_t i;DWORD started;
    events.event.lpVtbl=&event_probe_vtbl;events.property.lpVtbl=&property_probe_vtbl;events.refs=1;
    HR(IUIAutomation_AddAutomationEventHandler(client,UIA_Selection_InvalidatedEventId,root,
        TreeScope_Subtree,NULL,&events.event));
    HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client,root,TreeScope_Subtree,
        NULL,&events.property,properties,(int)(sizeof(properties)/sizeof(properties[0]))));
    HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(root,&has_focus));CHECK(!has_focus);
    for(i=0;i<sizeof(role_probes)/sizeof(role_probes[0]);i++){
        wchar_t name[64];int chars=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,role_probes[i].name,-1,name,64);
        IUIAutomationElement* element;CONTROLTYPEID type=0;CHECK(chars>0);
        element=by_name(client,host,name);HR(IUIAutomationElement_get_CurrentControlType(element,&type));
        CHECK(type==role_probes[i].control_type);
        HR(IUIAutomationElement_get_CurrentIsKeyboardFocusable(element,&focusable));CHECK(focusable);
        HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(element,&has_focus));CHECK(has_focus==(i==0));
        if(i==0)focused=element;else IUIAutomationElement_Release(element);
    }
    CHECK(focused);
    {
        IUIAutomationSelectionPattern* selection=NULL;IUIAutomationElementArray* selected=NULL;
        BOOL multiple=FALSE,required=FALSE;int length=0;
        HR(IUIAutomationElement_GetCurrentPattern(root,UIA_SelectionPatternId,(IUnknown**)&selection));CHECK(selection);
        HR(IUIAutomationSelectionPattern_get_CurrentCanSelectMultiple(selection,&multiple));CHECK(multiple);
        HR(IUIAutomationSelectionPattern_get_CurrentIsSelectionRequired(selection,&required));CHECK(required);
        HR(IUIAutomationSelectionPattern_GetCurrentSelection(selection,&selected));CHECK(selected);
        HR(IUIAutomationElementArray_get_Length(selected,&length));CHECK(length==1);
        IUIAutomationElementArray_Release(selected);IUIAutomationSelectionPattern_Release(selection);
    }
    {
        IUIAutomationSelectionItemPattern* selection=NULL;IUIAutomationScrollItemPattern* scroll=NULL;
        BOOL selected=FALSE;
        HR(IUIAutomationElement_GetCurrentPattern(focused,UIA_SelectionItemPatternId,(IUnknown**)&selection));CHECK(selection);
        HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(selection,&selected));CHECK(selected);
        HR(IUIAutomationSelectionItemPattern_Select(selection));
        HR(IUIAutomationElement_GetCurrentPattern(focused,UIA_ScrollItemPatternId,(IUnknown**)&scroll));CHECK(scroll);
        HR(IUIAutomationScrollItemPattern_ScrollIntoView(scroll));
        IUIAutomationScrollItemPattern_Release(scroll);IUIAutomationSelectionItemPattern_Release(selection);
    }
    {
        IUIAutomationElement* tree_item=by_name(client,host,L"Tree item");
        IUIAutomationExpandCollapsePattern* expand=NULL;enum ExpandCollapseState state;
        HR(IUIAutomationElement_GetCurrentPattern(tree_item,UIA_ExpandCollapsePatternId,(IUnknown**)&expand));CHECK(expand);
        HR(IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(expand,&state));CHECK(state==ExpandCollapseState_Collapsed);
        HR(IUIAutomationExpandCollapsePattern_Expand(expand));
        HR(IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(expand,&state));CHECK(state==ExpandCollapseState_Expanded);
        HR(IUIAutomationExpandCollapsePattern_Collapse(expand));
        IUIAutomationExpandCollapsePattern_Release(expand);IUIAutomationElement_Release(tree_item);
    }
    {
        IUIAutomationElement* slider=by_name(client,host,L"Slider");IUIAutomationRangeValuePattern* range=NULL;
        double value=0,minimum=0,maximum=0,small=0,large=0;BOOL readonly=TRUE;
        HR(IUIAutomationElement_GetCurrentPattern(slider,UIA_RangeValuePatternId,(IUnknown**)&range));CHECK(range);
        HR(IUIAutomationRangeValuePattern_get_CurrentValue(range,&value));
        HR(IUIAutomationRangeValuePattern_get_CurrentMinimum(range,&minimum));
        HR(IUIAutomationRangeValuePattern_get_CurrentMaximum(range,&maximum));
        HR(IUIAutomationRangeValuePattern_get_CurrentSmallChange(range,&small));
        HR(IUIAutomationRangeValuePattern_get_CurrentLargeChange(range,&large));
        HR(IUIAutomationRangeValuePattern_get_CurrentIsReadOnly(range,&readonly));
        CHECK(value==3.5 && minimum==0 && maximum==10 && small==.5 && large==2 && !readonly);
        HR(IUIAutomationRangeValuePattern_SetValue(range,7.5));
        HR(IUIAutomationRangeValuePattern_get_CurrentValue(range,&value));CHECK(value==7.5);
        IUIAutomationRangeValuePattern_Release(range);IUIAutomationElement_Release(slider);
    }
    {
        IUIAutomationElement* window=by_name(client,host,L"Window");IUIAutomationWindowPattern* pattern=NULL;
        BOOL value=TRUE;enum WindowVisualState visual;enum WindowInteractionState interaction;
        HR(IUIAutomationElement_GetCurrentPattern(window,UIA_WindowPatternId,(IUnknown**)&pattern));CHECK(pattern);
        HR(IUIAutomationWindowPattern_get_CurrentCanMaximize(pattern,&value));CHECK(!value);
        HR(IUIAutomationWindowPattern_get_CurrentCanMinimize(pattern,&value));CHECK(!value);
        HR(IUIAutomationWindowPattern_get_CurrentIsModal(pattern,&value));CHECK(!value);
        HR(IUIAutomationWindowPattern_get_CurrentIsTopmost(pattern,&value));CHECK(!value);
        HR(IUIAutomationWindowPattern_get_CurrentWindowVisualState(pattern,&visual));CHECK(visual==WindowVisualState_Normal);
        HR(IUIAutomationWindowPattern_get_CurrentWindowInteractionState(pattern,&interaction));
        CHECK(interaction==WindowInteractionState_ReadyForUserInteraction);
        HR(IUIAutomationWindowPattern_WaitForInputIdle(pattern,100,&value));CHECK(value);
        HR(IUIAutomationWindowPattern_Close(pattern));
        IUIAutomationWindowPattern_Release(pattern);IUIAutomationElement_Release(window);
    }
    {
        IUIAutomationElement *grid=by_name(client,host,L"Grid"),*cell=by_name(client,host,L"Grid cell");
        IUIAutomationElement *item=NULL,*span_item=NULL,*container=NULL;
        IUIAutomationGridPattern* pattern=NULL;IUIAutomationGridItemPattern* item_pattern=NULL;
        BOOL same=FALSE;int row_count=0,column_count=0,row=0,column=0,row_span=0,column_span=0;
        HR(IUIAutomationElement_GetCurrentPattern(grid,UIA_GridPatternId,(IUnknown**)&pattern));CHECK(pattern);
        HR(IUIAutomationGridPattern_get_CurrentRowCount(pattern,&row_count));CHECK(row_count==3);
        HR(IUIAutomationGridPattern_get_CurrentColumnCount(pattern,&column_count));CHECK(column_count==4);
        HR(IUIAutomationGridPattern_GetItem(pattern,1,2,&item));CHECK(item);
        HR(IUIAutomation_CompareElements(client,item,cell,&same));CHECK(same);
        HR(IUIAutomationGridPattern_GetItem(pattern,1,3,&span_item));CHECK(span_item);
        same=FALSE;HR(IUIAutomation_CompareElements(client,span_item,cell,&same));CHECK(same);
        CHECK(IUIAutomationGridPattern_GetItem(pattern,3,0,&container)==E_INVALIDARG && !container);
        HR(IUIAutomationElement_GetCurrentPattern(cell,UIA_GridItemPatternId,(IUnknown**)&item_pattern));CHECK(item_pattern);
        HR(IUIAutomationGridItemPattern_get_CurrentRow(item_pattern,&row));CHECK(row==1);
        HR(IUIAutomationGridItemPattern_get_CurrentColumn(item_pattern,&column));CHECK(column==2);
        HR(IUIAutomationGridItemPattern_get_CurrentRowSpan(item_pattern,&row_span));CHECK(row_span==1);
        HR(IUIAutomationGridItemPattern_get_CurrentColumnSpan(item_pattern,&column_span));CHECK(column_span==2);
        HR(IUIAutomationGridItemPattern_get_CurrentContainingGrid(item_pattern,&container));CHECK(container);
        same=FALSE;HR(IUIAutomation_CompareElements(client,container,grid,&same));CHECK(same);
        IUIAutomationElement_Release(container);IUIAutomationGridItemPattern_Release(item_pattern);
        IUIAutomationElement_Release(span_item);IUIAutomationElement_Release(item);
        IUIAutomationGridPattern_Release(pattern);IUIAutomationElement_Release(cell);IUIAutomationElement_Release(grid);
    }
    started=GetTickCount();
    while((events.selection_events<1 || events.range_events<1 || events.expand_events<2) &&
        GetTickCount()-started<5000)Sleep(10);
    CHECK(events.selection_events>=1 && events.range_events>=1 && events.expand_events>=2);
    CHECK(SendMessageW(window_handle,GET_MATRIX_CLOSED,0,0)==1);
    HR(IUIAutomation_RemoveAutomationEventHandler(client,UIA_Selection_InvalidatedEventId,root,&events.event));
    HR(IUIAutomation_RemovePropertyChangedEventHandler(client,root,&events.property));
    IUIAutomationElement_Release(focused);IUIAutomationElement_Release(root);
    puts("Actual UIA: roles, virtual focus, Selection/SelectionItem, Window, Grid/GridItem, RangeValue, ExpandCollapse, ScrollItem and events passed");fflush(stdout);
}
static void text_pattern_cases(IUIAutomationElement* document,IUIAutomationElement* heading,
    IUIAutomationTextRange** retained)
{
    IUIAutomationTextPattern* pattern=NULL;
    IUIAutomationTextRange *range=NULL,*clone=NULL,*found=NULL,*child=NULL,*point_range=NULL,*selected=NULL;
    IUIAutomationTextRangeArray *visible=NULL,*selection=NULL;
    IUIAutomationElementArray* children=NULL;
    IUIAutomationElement* enclosing=NULL;
    enum SupportedTextSelection supported=SupportedTextSelection_None;
    RECT bounds={0};POINT point;BSTR text=NULL,needle=NULL;SAFEARRAY* rectangles=NULL;
    VARIANT attribute;BOOL same=FALSE;int length=0,moved=0;
    HR(IUIAutomationElement_GetCurrentPattern(document,UIA_TextPatternId,(IUnknown**)&pattern));CHECK(pattern);
    HR(IUIAutomationTextPattern_get_SupportedTextSelection(pattern,&supported));
    CHECK(supported==SupportedTextSelection_Single);
    HR(IUIAutomationTextPattern_get_DocumentRange(pattern,&range));CHECK(range);
    HR(IUIAutomationTextRange_GetText(range,-1,&text));
    CHECK(text && wcsstr(text,L"\x6807\x9898") && wcsstr(text,L"todo"));
    SysFreeString(text);text=NULL;
    HR(IUIAutomationTextRange_GetText(range,2,&text));CHECK(text && SysStringLen(text)<=2);
    SysFreeString(text);text=NULL;
    HR(IUIAutomationTextRange_Clone(range,&clone));CHECK(clone);
    HR(IUIAutomationTextRange_Compare(range,clone,&same));CHECK(same);
    HR(IUIAutomationTextRange_GetAttributeValue(range,UIA_IsReadOnlyAttributeId,&attribute));
    CHECK(attribute.vt==VT_BOOL && attribute.boolVal==VARIANT_FALSE);VariantClear(&attribute);
    VariantInit(&attribute);attribute.vt=VT_BOOL;attribute.boolVal=VARIANT_FALSE;
    HR(IUIAutomationTextRange_FindAttribute(range,UIA_IsReadOnlyAttributeId,attribute,FALSE,&selected));
    CHECK(selected);IUIAutomationTextRange_Release(selected);selected=NULL;
    needle=SysAllocString(L"\x6807\x9898");CHECK(needle);
    HR(IUIAutomationTextRange_FindText(range,needle,FALSE,FALSE,&found));CHECK(found);
    SysFreeString(needle);needle=NULL;
    HR(IUIAutomationTextRange_GetText(found,-1,&text));CHECK(text && !wcscmp(text,L"\x6807\x9898"));
    SysFreeString(text);text=NULL;
    HR(IUIAutomationTextRange_GetBoundingRectangles(found,&rectangles));
    CHECK(rectangles && rectangles->cDims==1 && rectangles->rgsabound[0].cElements>=4);
    SafeArrayDestroy(rectangles);rectangles=NULL;
    HR(IUIAutomationTextRange_GetEnclosingElement(found,&enclosing));CHECK(enclosing);
    HR(IUIAutomationElement_get_CurrentName(enclosing,&text));CHECK(text && !wcscmp(text,L"Document"));
    SysFreeString(text);text=NULL;IUIAutomationElement_Release(enclosing);enclosing=NULL;
    HR(IUIAutomationTextRange_GetChildren(range,&children));CHECK(children);
    HR(IUIAutomationElementArray_get_Length(children,&length));CHECK(length>0);
    IUIAutomationElementArray_Release(children);children=NULL;
    HR(IUIAutomationTextPattern_RangeFromChild(pattern,heading,&child));CHECK(child);
    HR(IUIAutomationTextRange_GetText(child,-1,&text));CHECK(text && wcsstr(text,L"\x6807\x9898"));
    SysFreeString(text);text=NULL;
    HR(IUIAutomationElement_get_CurrentBoundingRectangle(heading,&bounds));
    point.x=bounds.left+(bounds.right-bounds.left)/2;
    point.y=bounds.top+(bounds.bottom-bounds.top)/2;
    HR(IUIAutomationTextPattern_RangeFromPoint(pattern,point,&point_range));CHECK(point_range);
    HR(IUIAutomationTextRange_ExpandToEnclosingUnit(point_range,TextUnit_Character));
    HR(IUIAutomationTextRange_GetText(point_range,-1,&text));CHECK(text && SysStringLen(text)>0);
    SysFreeString(text);text=NULL;
    HR(IUIAutomationTextRange_Clone(found,&selected));CHECK(selected);
    HR(IUIAutomationTextRange_MoveEndpointByUnit(selected,TextPatternRangeEndpoint_End,
        TextUnit_Character,-1,&moved));CHECK(moved==-1);
    HR(IUIAutomationTextRange_GetText(selected,-1,&text));CHECK(text && !wcscmp(text,L"\x6807"));
    SysFreeString(text);text=NULL;IUIAutomationTextRange_Release(selected);selected=NULL;
    HR(IUIAutomationTextRange_Select(found));
    HR(IUIAutomationTextPattern_GetSelection(pattern,&selection));CHECK(selection);
    HR(IUIAutomationTextRangeArray_get_Length(selection,&length));CHECK(length==1);
    HR(IUIAutomationTextRangeArray_GetElement(selection,0,&selected));CHECK(selected);
    HR(IUIAutomationTextRange_GetText(selected,-1,&text));CHECK(text && !wcscmp(text,L"\x6807\x9898"));
    SysFreeString(text);text=NULL;
    HR(IUIAutomationTextRange_ScrollIntoView(selected,TRUE));
    IUIAutomationTextRange_Release(selected);selected=NULL;
    IUIAutomationTextRangeArray_Release(selection);selection=NULL;
    HR(IUIAutomationTextPattern_GetVisibleRanges(pattern,&visible));CHECK(visible);
    HR(IUIAutomationTextRangeArray_get_Length(visible,&length));CHECK(length==1);
    IUIAutomationTextRangeArray_Release(visible);visible=NULL;
    *retained=clone;clone=NULL;
    IUIAutomationTextRange_Release(point_range);IUIAutomationTextRange_Release(child);
    IUIAutomationTextRange_Release(found);IUIAutomationTextRange_Release(range);
    IUIAutomationTextPattern_Release(pattern);
    puts("Actual UIA: TextPattern UTF-16 text, ranges, search, movement, selection, geometry and children passed");fflush(stdout);
}
static DWORD WINAPI client_thread(void* user)
{
    probe_data* data=user; IUIAutomation* client=NULL; IUIAutomationElement *host=NULL,*document=NULL,*heading=NULL,*task=NULL,*link=NULL,*source=NULL;
    IUIAutomationTogglePattern* toggle=NULL; IUIAutomationInvokePattern* invoke=NULL; IUIAutomationValuePattern* value=NULL;
    IUIAutomationTextRange* retained_text=NULL;
    enum ToggleState state; BSTR text=NULL; HRESULT stale; SAFEARRAY* identity=NULL; BOOL same=FALSE;
    HR(CoInitializeEx(NULL,COINIT_MULTITHREADED));
    HR(CoCreateInstance(&CLSID_CUIAutomation,NULL,CLSCTX_INPROC_SERVER,&IID_IUIAutomation,(void**)&client));
    HR(IUIAutomation_ElementFromHandle(client,data->window,&host)); named(host,L"XUI");
    if(data->only!=PROBE_ALL) {
        if(data->only==PROBE_PROGRESS) progress_cases(client,host,data->window);
        else if(data->only==PROBE_LIST) list_focus_case(client,host,data->window);
        else if(data->only==PROBE_SLIDERS) slider_cases(client,host,data->window);
        else if(data->only==PROBE_SCROLL_FRAME) scroll_frame_cases(client,host,data->window);
        else if(data->only==PROBE_INVENTORY) inventory_selection_cases(client,host,data->window);
        else if(data->only==PROBE_INVENTORY_EVENTS) inventory_selection_event_cases(client,host,data->window);
        else if(data->only==PROBE_CHECK_CARD) {
            CHECK(SendMessageW(data->window,MAKE_RADIOS,0,0)==0);
            IUIAutomationElement* card=by_name(client,host,L"Ungrouped check card");
            check_card_cases(client,card,data->window);
            IUIAutomationElement_Release(card);
        }
        else range_value_cases(client,host,data->window);
        CHECK(SendMessageW(data->window,DESTROY_CONTEXT,0,0)==0);
        IUIAutomationElement_Release(host);IUIAutomation_Release(client);
        CoUninitialize();return 0;
    }
    document=by_type(client,host,UIA_DocumentControlTypeId); named(document,L"Document");
    heading=by_name(client,host,L"\x6807\x9898");
    text_pattern_cases(document,heading,&retained_text);CHECK(retained_text);
    {
        IUIAutomationElement *grid=by_type(client,document,UIA_TableControlTypeId),*cell=NULL,*container=NULL;
        IUIAutomationGridPattern* grid_pattern=NULL;IUIAutomationGridItemPattern* cell_pattern=NULL;
        BOOL same_grid=FALSE;int rows=0,columns=0,row=0,column=0;
        HR(IUIAutomationElement_GetCurrentPattern(grid,UIA_GridPatternId,(IUnknown**)&grid_pattern));CHECK(grid_pattern);
        HR(IUIAutomationGridPattern_get_CurrentRowCount(grid_pattern,&rows));CHECK(rows==2);
        HR(IUIAutomationGridPattern_get_CurrentColumnCount(grid_pattern,&columns));CHECK(columns==2);
        HR(IUIAutomationGridPattern_GetItem(grid_pattern,1,1,&cell));CHECK(cell);
        HR(IUIAutomationElement_GetCurrentPattern(cell,UIA_GridItemPatternId,(IUnknown**)&cell_pattern));CHECK(cell_pattern);
        HR(IUIAutomationGridItemPattern_get_CurrentRow(cell_pattern,&row));CHECK(row==1);
        HR(IUIAutomationGridItemPattern_get_CurrentColumn(cell_pattern,&column));CHECK(column==1);
        HR(IUIAutomationGridItemPattern_get_CurrentContainingGrid(cell_pattern,&container));CHECK(container);
        HR(IUIAutomation_CompareElements(client,container,grid,&same_grid));CHECK(same_grid);
        IUIAutomationElement_Release(container);IUIAutomationGridItemPattern_Release(cell_pattern);
        IUIAutomationElement_Release(cell);IUIAutomationGridPattern_Release(grid_pattern);IUIAutomationElement_Release(grid);
    }
    HR(IUIAutomationElement_GetRuntimeId(heading,&identity)); CHECK(identity && identity->cDims==1);
    task=by_type(client,host,UIA_CheckBoxControlTypeId);
    HR(IUIAutomationElement_GetCurrentPattern(task,UIA_TogglePatternId,(IUnknown**)&toggle)); CHECK(toggle);
    HR(IUIAutomationTogglePattern_get_CurrentToggleState(toggle,&state)); CHECK(state==ToggleState_Off);
    HR(IUIAutomationTogglePattern_Toggle(toggle)); HR(IUIAutomationTogglePattern_get_CurrentToggleState(toggle,&state)); CHECK(state==ToggleState_On);
    CHECK(SendMessageW(data->window,UNDO_DOCUMENT,0,0)==XUI_OK);
    HR(IUIAutomationTogglePattern_get_CurrentToggleState(toggle,&state)); CHECK(state==ToggleState_Off);
    { IUIAutomationElement* again=by_name(client,host,L"\x6807\x9898");
      HR(IUIAutomation_CompareElements(client,heading,again,&same)); CHECK(same); IUIAutomationElement_Release(again); }
    link=by_type(client,host,UIA_HyperlinkControlTypeId); named(link,L"go");
    HR(IUIAutomationElement_GetCurrentPattern(link,UIA_InvokePatternId,(IUnknown**)&invoke)); CHECK(invoke);
    HR(IUIAutomationInvokePattern_Invoke(invoke)); CHECK(SendMessageW(data->window,GET_ACTIVATIONS,0,0)==1);
    puts("Actual UIA: semantic Document/heading/link/task/table nodes, stable identity, Grid, Toggle/Undo and Invoke passed"); fflush(stdout);
    CHECK(SendMessageW(data->window,CHANGE_MODE,XUI_DOC_SOURCE_TEXT,0)==XUI_OK);
    source=by_type(client,host,UIA_EditControlTypeId);
    HR(IUIAutomationElement_GetCurrentPattern(source,UIA_ValuePatternId,(IUnknown**)&value)); CHECK(value);
    HR(IUIAutomationValuePattern_get_CurrentValue(value,&text));
    CHECK(text && wcsstr(text,L"# \x6807\x9898") && wcsstr(text,L"[go](https://example.invalid)")); SysFreeString(text); text=NULL;
    HR(IUIAutomationValuePattern_SetValue(value,L"# \x4f60\x597d \xd83d\xde00\n"));
    HR(IUIAutomationValuePattern_get_CurrentValue(value,&text)); CHECK(text && !wcscmp(text,L"# \x4f60\x597d \xd83d\xde00\n")); SysFreeString(text); text=NULL;
    CHECK(SendMessageW(data->window,UNDO_DOCUMENT,0,0)==XUI_OK);
    CHECK(SendMessageW(data->window,CHANGE_MODE,XUI_DOC_LIVE_MARKDOWN,0)==XUI_OK);
    HR(IUIAutomationValuePattern_get_CurrentValue(value,&text)); CHECK(text && wcsstr(text,L"# \x6807\x9898")); SysFreeString(text); text=NULL;
    puts("Actual UIA: SOURCE/LIVE raw Markdown, UTF-16 CJK/surrogate pair SetValue and shared Undo passed"); fflush(stdout);
    IUIAutomationValuePattern_Release(value); value=NULL;
    IUIAutomationElement_Release(source); source=NULL;
    CHECK(SendMessageW(data->window,CHANGE_MODE,XUI_DOC_VISUAL,0)==XUI_OK);
    HR(IUIAutomationTextRange_GetText(retained_text,-1,&text));
    CHECK(text && wcsstr(text,L"\x6807\x9898"));SysFreeString(text);text=NULL;
    CHECK(SendMessageW(data->window,GET_CALLBACKS,0,0)>0);
    CHECK(SendMessageW(data->window,SAME_DOCUMENT,0,0)==XUI_OK);
    named(heading,L"\x6807\x9898");
    { IUIAutomationElement* again=by_name(client,host,L"\x6807\x9898");
      HR(IUIAutomation_CompareElements(client,heading,again,&same));CHECK(same);IUIAutomationElement_Release(again); }
    CHECK(SendMessageW(data->window,REPLACE_DOCUMENT,0,0)==0);
    stale=IUIAutomationElement_get_CurrentName(document,&text);
    CHECK(stale==(HRESULT)UIA_E_ELEMENTNOTAVAILABLE);if(text)SysFreeString(text);text=NULL;
    stale=IUIAutomationElement_get_CurrentName(heading,&text);
    CHECK(stale==(HRESULT)UIA_E_ELEMENTNOTAVAILABLE);if(text)SysFreeString(text);text=NULL;
    stale=IUIAutomationTextRange_GetText(retained_text,-1,&text);
    CHECK(stale==(HRESULT)UIA_E_ELEMENTNOTAVAILABLE);if(text)SysFreeString(text);text=NULL;
    IUIAutomationTextRange_Release(retained_text);retained_text=NULL;
    stale=IUIAutomationTogglePattern_Toggle(toggle);
    CHECK(stale==(HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
    stale=IUIAutomationInvokePattern_Invoke(invoke);
    CHECK(stale==(HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
    IUIAutomationInvokePattern_Release(invoke);invoke=NULL;
    IUIAutomationTogglePattern_Release(toggle);toggle=NULL;
    IUIAutomationElement_Release(link);link=NULL;IUIAutomationElement_Release(task);task=NULL;
    IUIAutomationElement_Release(heading);IUIAutomationElement_Release(document);
    document=by_type(client,host,UIA_DocumentControlTypeId);named(document,L"Document");
    heading=by_name(client,host,L"\x6807\x9898");
    { SAFEARRAY* next_identity=NULL;
      HR(IUIAutomationElement_GetRuntimeId(heading,&next_identity));CHECK(different_identity(identity,next_identity));
      SafeArrayDestroy(identity);identity=next_identity; }
    { IUIAutomationElement* current_task=by_type(client,host,UIA_CheckBoxControlTypeId);
      IUIAutomationTogglePattern* current_toggle=NULL;
      HR(IUIAutomationElement_GetCurrentPattern(current_task,UIA_TogglePatternId,(IUnknown**)&current_toggle));CHECK(current_toggle);
      HR(IUIAutomationTogglePattern_get_CurrentToggleState(current_toggle,&state));CHECK(state==ToggleState_Off);
      IUIAutomationTogglePattern_Release(current_toggle);IUIAutomationElement_Release(current_task); }
    CHECK(SendMessageW(data->window,GET_ACTIVATIONS,0,0)==1);
    puts("Actual UIA: same Document retains identity; replacement reuses semantic root id but invalidates old nodes/actions and gets new runtime ids");fflush(stdout);
    CHECK(SendMessageW(data->window,DESTROY_EDITOR,0,0)==0);
    CHECK(SendMessageW(data->window,RECREATE_EDITOR,0,0)==0);
    stale=IUIAutomationElement_get_CurrentName(heading,&text); CHECK(stale==(HRESULT)UIA_E_ELEMENTNOTAVAILABLE); if(text)SysFreeString(text);text=NULL;
    { IUIAutomationElement* again=by_name(client,host,L"\x6807\x9898");
      SAFEARRAY* next_identity=NULL;
      HR(IUIAutomationElement_GetRuntimeId(again,&next_identity));CHECK(different_identity(identity,next_identity));
      SafeArrayDestroy(identity);SafeArrayDestroy(next_identity);IUIAutomationElement_Release(again); }
    CHECK(SendMessageW(data->window,MAKE_ROLE_MATRIX,0,0)==0);
    stale=IUIAutomationElement_get_CurrentName(heading,&text);CHECK(stale==(HRESULT)UIA_E_ELEMENTNOTAVAILABLE);if(text)SysFreeString(text);text=NULL;
    role_matrix_cases(client,host,data->window);
    radio_cases(client,host,data->window);
    clipped_tree_cases(client,host,data->window);
    list_focus_case(client,host,data->window);
    scroll_view_cases(client,host,data->window);
    scroll_frame_cases(client,host,data->window);
    nested_scroll_cases(client,host,data->window);
    progress_cases(client,host,data->window);
    button_cases(client,host,data->window);
    clipped_pager_cases(client,host,data->window);
    accordion_identity_cases(client,host,data->window);
    inventory_selection_cases(client,host,data->window);
    breadcrumb_cases(client,host,data->window);
    native_window_cases(client,host,data->window);
    CHECK(SendMessageW(data->window,DESTROY_CONTEXT,0,0)==0);
    stale=IUIAutomationElement_get_CurrentName(document,&text); CHECK(stale==(HRESULT)UIA_E_ELEMENTNOTAVAILABLE); if(text)SysFreeString(text);
    puts("Actual UIA: user callback retained; destroyed widget/context unavailable; recreation has a new identity passed"); fflush(stdout);
    IUIAutomationElement_Release(heading);
    IUIAutomationElement_Release(document); IUIAutomationElement_Release(host); IUIAutomation_Release(client);
    CoUninitialize(); return 0;
}
static DWORD WINAPI rebind_thread(void* user)
{
    HINSTANCE instance=GetModuleHandleW(NULL);xui_context context=NULL;xui_widget root=NULL;HWND window;
    int result=XUI_ERROR_INVALID_STATE;(void)user;
    window=CreateWindowW(L"XUI.NativeAccessibility.Probe",L"XUI rebind",WS_OVERLAPPEDWINDOW,
        0,0,320,240,NULL,NULL,instance,NULL);
    if(!window)return 1;
    if(xuiCreate(&context)==XUI_OK && xuiWidgetCreate(context,&root)==XUI_OK &&
        xuiSetRootWidget(context,root)==XUI_OK && xuiSetViewportSize(context,320,240)==XUI_OK)
        result=xuiInternalNativeAccessibilityBind(context,window,(xui_rect_t){0,0,320,240});
    if(context)xuiDestroy(context);
    DestroyWindow(window);
    return result==XUI_OK?0:1;
}

enum { BAR_CREATE=WM_APP+1, BAR_CENTER, BAR_SNAPSHOT, BAR_MOUSE, BAR_DESTROY };
typedef struct native_bar_probe {
    HDESK desktop;
    HWND window,server;
    HANDLE worker;
    xui_context context;
    xui_widget holder,bar;
    int changes;
    float last;
} native_bar_probe;
typedef struct native_bar_state {
    HWND win_capture;
    int xui_capture,active_part,changes;
    float value,last;
} native_bar_state;
typedef struct native_bar_mouse_command {
    UINT message;
    POINT point;
    native_bar_state state;
} native_bar_mouse_command;

static void native_bar_changed(xui_widget widget,float value,void* user)
{
    native_bar_probe* p=user;
    CHECK(widget==p->bar && xuiScrollBarGetValue(widget)==value);
    ++p->changes;
    p->last=value;
}

static void native_bar_read_state(native_bar_probe* p,native_bar_state* state,int pump)
{
    if(pump) {
        CHECK(xuiPumpInput(p->context)==XUI_OK);
        CHECK(xuiDispatchPendingEvents(p->context)==XUI_OK);
        CHECK(xuiUpdate(p->context,0)==XUI_OK);
    }
    CHECK(!xuiGetPointerCapture(p->context) || xuiGetPointerCapture(p->context)==p->bar);
    *state=(native_bar_state){GetCapture(),xuiGetPointerCapture(p->context)==p->bar,
        xuiScrollBarGetActivePart(p->bar),p->changes,xuiScrollBarGetValue(p->bar),p->last};
}

/* Commands and capture observations run on the XGE window's owning STA. */
static LRESULT CALLBACK native_bar_server(HWND window,UINT message,WPARAM wp,LPARAM lp)
{
    native_bar_probe* p=(native_bar_probe*)GetWindowLongPtrW(window,GWLP_USERDATA);
    if(p) switch(message) {
    case BAR_CREATE: {
        const xui_scrollbar_desc_t desc={.iSize=sizeof(desc),.fMax=100,.fPage=100,.fValue=40,
            .fSmallStep=5,.fLargeStep=25,.iOrientation=(int)wp,.iButtonMode=XUI_SCROLLBAR_BUTTONS_OFF};
        const xui_rect_t rect=wp==XUI_ORIENTATION_VERTICAL ? (xui_rect_t){10,10,20,200} : (xui_rect_t){10,10,200,20};
        p->changes=0;p->last=0;
        CHECK(xuiScrollBarCreate(p->context,&p->bar,&desc)==XUI_OK);
        CHECK(xuiWidgetSetAccessibleName(p->bar,"Standalone scrollbar")==XUI_OK);
        CHECK(xuiWidgetAddChild(p->holder,p->bar)==XUI_OK);
        CHECK(xuiWidgetSetRect(p->bar,rect)==XUI_OK);
        CHECK(xuiScrollBarSetChange(p->bar,native_bar_changed,p)==XUI_OK);
        CHECK(xuiLayout(p->context)==XUI_OK);
        return xuiUpdate(p->context,0);
    }
    case BAR_CENTER: {
        POINT* point=(POINT*)lp;
        xui_rect_t world=xuiWidgetGetWorldRect(p->bar),thumb=xuiScrollBarGetThumbRect(p->bar);
        *point=(POINT){(LONG)(world.fX+thumb.fX+thumb.fW/2),(LONG)(world.fY+thumb.fY+thumb.fH/2)};
        return XUI_OK;
    }
    case BAR_SNAPSHOT:
        native_bar_read_state(p,(native_bar_state*)lp,(int)wp);
        return XUI_OK;
    case BAR_MOUSE: {
        native_bar_mouse_command* command=(native_bar_mouse_command*)lp;
        SendMessageW(p->window,command->message,command->message==WM_LBUTTONUP?0:MK_LBUTTON,
            MAKELPARAM(command->point.x,command->point.y));
        native_bar_read_state(p,&command->state,1);
        return XUI_OK;
    }
    case BAR_DESTROY:
        CHECK(xuiWidgetDestroyChecked(p->bar)==XUI_OK);p->bar=NULL;
        return xuiUpdate(p->context,0);
    default: break;
    }
    return DefWindowProcW(window,message,wp,lp);
}

static native_bar_state native_bar_snapshot(const native_bar_probe* p,int pump)
{
    native_bar_state state;
    CHECK(SendMessageW(p->server,BAR_SNAPSHOT,pump,(LPARAM)&state)==XUI_OK);
    return state;
}

static native_bar_state native_bar_mouse(const native_bar_probe* p,UINT message,POINT point,int vertical,int delta)
{
    if(vertical)point.y+=delta;else point.x+=delta;
    native_bar_mouse_command command={.message=message,.point=point};
    CHECK(SendMessageW(p->server,BAR_MOUSE,0,(LPARAM)&command)==XUI_OK);
    return command.state;
}

static void native_bar_events(uia_event_probe* probe,LONG expected,double value)
{
    DWORD started=GetTickCount();
    while(InterlockedCompareExchange(&probe->range_events,0,0)<expected && GetTickCount()-started<2000)Sleep(5);
    Sleep(60);
    const LONG count=InterlockedCompareExchange(&probe->range_events,0,0);
    const LONG64 bits=InterlockedCompareExchange64(&probe->range_latest,0,0);
    double last;
    memcpy(&last,&bits,sizeof(last));
    printf("  RangeValue events %ld, last VT_R8=%g (expected %ld/%g)\n",count,last,expected,value);
    fflush(stdout);
    CHECK(count==expected && (!count || last==value) && !InterlockedCompareExchange(&probe->range_bad_type,0,0));
}

static double native_bar_range_value(IUIAutomationRangeValuePattern* range)
{
    double value;
    HR(IUIAutomationRangeValuePattern_get_CurrentValue(range,&value));
    return value;
}

static void native_bar_expect_value(double value,native_bar_state state,
    HWND win_capture,int dragging,int changes,double expected)
{
    const int active=dragging?XUI_SCROLLBAR_PART_THUMB:XUI_SCROLLBAR_PART_NONE;
    if(state.value!=expected || value!=expected || state.changes!=changes || (changes && state.last!=expected) ||
        state.win_capture!=win_capture || state.xui_capture!=dragging || state.active_part!=active)
        fprintf(stderr,"ScrollBar: model/UIA=%g/%g callbacks=%d last=%g Win32/XUI capture=%p/%d active=%d (expected %g, %d, %p/%d, %d)\n",
            state.value,value,state.changes,state.last,(void*)state.win_capture,state.xui_capture,state.active_part,
            expected,changes,(void*)win_capture,dragging,active);
    CHECK(state.value==expected && value==expected && state.changes==changes && (!changes || state.last==expected));
    CHECK(state.win_capture==win_capture && state.xui_capture==dragging);
    CHECK(state.active_part==active);
}

static void native_bar_expect(IUIAutomationRangeValuePattern* range,native_bar_state state,
    HWND win_capture,int dragging,int changes,double expected)
{
    native_bar_expect_value(native_bar_range_value(range),state,win_capture,dragging,changes,expected);
}

static void native_bar_drag_case(IUIAutomation* client,IUIAutomationElement* host,const native_bar_probe* p,int vertical)
{
    PROPERTYID property=UIA_RangeValueValuePropertyId;
    /* Keep each sink alive through process exit, including late COM releases. */
    static uia_event_probe probes[2];
    uia_event_probe* probe=&probes[vertical];
    IUIAutomationRangeValuePattern* range=NULL;
    IUIAutomationElement* bar;
    POINT thumb;
    double value;
    BOOL readonly;
    CONTROLTYPEID type;
    enum OrientationType orientation;
    CHECK(SendMessageW(p->server,BAR_CREATE,vertical?XUI_ORIENTATION_VERTICAL:XUI_ORIENTATION_HORIZONTAL,0)==XUI_OK);
    bar=by_name(client,host,L"Standalone scrollbar");
    HR(IUIAutomationElement_get_CurrentControlType(bar,&type));CHECK(type==UIA_ScrollBarControlTypeId);
    HR(IUIAutomationElement_get_CurrentOrientation(bar,&orientation));
    CHECK(orientation==(vertical?OrientationType_Vertical:OrientationType_Horizontal));
    HR(IUIAutomationElement_GetCurrentPattern(bar,UIA_RangeValuePatternId,(IUnknown**)&range));CHECK(range);
    HR(IUIAutomationRangeValuePattern_get_CurrentIsReadOnly(range,&readonly));CHECK(!readonly);
    HR(IUIAutomationRangeValuePattern_get_CurrentMinimum(range,&value));CHECK(value==0);
    HR(IUIAutomationRangeValuePattern_get_CurrentMaximum(range,&value));CHECK(value==100);
    HR(IUIAutomationRangeValuePattern_get_CurrentSmallChange(range,&value));CHECK(value==5);
    HR(IUIAutomationRangeValuePattern_get_CurrentLargeChange(range,&value));CHECK(value==25);
    probe->event.lpVtbl=&event_probe_vtbl;probe->property.lpVtbl=&property_probe_vtbl;probe->refs=1;
    HR(IUIAutomation_AddPropertyChangedEventHandlerNativeArray(client,bar,TreeScope_Element,NULL,&probe->property,&property,1));

    printf("Actual UIA ScrollBar %s:\n",vertical?"vertical":"horizontal");
    CHECK(SendMessageW(p->server,BAR_CENTER,0,(LPARAM)&thumb)==XUI_OK);
    native_bar_expect(range,native_bar_mouse(p,WM_LBUTTONDOWN,thumb,vertical,0),p->window,1,0,40);
    CHECK(IUIAutomationRangeValuePattern_SetValue(range,101)==E_INVALIDARG);
    native_bar_expect(range,native_bar_snapshot(p,0),p->window,1,0,40);
    HR(IUIAutomationRangeValuePattern_SetValue(range,40));
    native_bar_expect(range,native_bar_snapshot(p,1),p->window,1,0,40);
    native_bar_events(probe,0,0);
    native_bar_expect(range,native_bar_mouse(p,WM_MOUSEMOVE,thumb,vertical,10),p->window,1,1,50);
    native_bar_events(probe,1,50);

    HR(IUIAutomationRangeValuePattern_SetValue(range,70));
    native_bar_state adjusted=native_bar_snapshot(p,0);
    double adjusted_value=native_bar_range_value(range);
    (void)native_bar_snapshot(p,1);
    native_bar_events(probe,2,70);
    /* Keep the stale points on the original trajectory, not on the relocated thumb. */
    native_bar_state moved=native_bar_mouse(p,WM_MOUSEMOVE,thumb,vertical,22);
    double moved_value=native_bar_range_value(range);
    native_bar_state released=native_bar_mouse(p,WM_LBUTTONUP,thumb,vertical,25);
    double released_value=native_bar_range_value(range);
    printf("  SetValue / old move / old up: model=%g/%g/%g, UIA=%g/%g/%g, callbacks=%d/%d/%d, Win32 capture=%d/%d/%d, XUI capture=%d/%d/%d\n",
        adjusted.value,moved.value,released.value,adjusted_value,moved_value,released_value,
        adjusted.changes,moved.changes,released.changes,adjusted.win_capture==p->window,moved.win_capture==p->window,
        released.win_capture==p->window,adjusted.xui_capture,moved.xui_capture,released.xui_capture);
    fflush(stdout);
    /* XUI cancels the drag at SetValue; Win32 still holds the native button press until up. */
    native_bar_expect_value(released_value,released,NULL,0,2,70);
    native_bar_expect_value(moved_value,moved,p->window,0,2,70);
    native_bar_expect_value(adjusted_value,adjusted,p->window,0,2,70);
    native_bar_events(probe,2,70);

    CHECK(SendMessageW(p->server,BAR_CENTER,0,(LPARAM)&thumb)==XUI_OK);
    native_bar_expect(range,native_bar_mouse(p,WM_LBUTTONDOWN,thumb,vertical,0),p->window,1,2,70);
    native_bar_expect(range,native_bar_mouse(p,WM_MOUSEMOVE,thumb,vertical,10),p->window,1,3,80);
    native_bar_events(probe,3,80);
    native_bar_expect(range,native_bar_mouse(p,WM_LBUTTONUP,thumb,vertical,10),NULL,0,3,80);
    native_bar_events(probe,3,80);

    HR(IUIAutomation_RemovePropertyChangedEventHandler(client,bar,&probe->property));
    CHECK(SendMessageW(p->server,BAR_DESTROY,0,0)==XUI_OK);
    HRESULT stale=IUIAutomationRangeValuePattern_SetValue(range,50);
    printf("  Retained RangeValue SetValue after destroy: %08lx\n",(unsigned long)stale);
    fflush(stdout);
    CHECK(stale==(HRESULT)UIA_E_ELEMENTNOTAVAILABLE || stale==(HRESULT)UIA_E_INVALIDOPERATION);
    IUIAutomationRangeValuePattern_Release(range);IUIAutomationElement_Release(bar);
}

static DWORD WINAPI native_bar_client(void* user)
{
    const native_bar_probe* p=user;
    IUIAutomation* client=NULL;
    IUIAutomationElement* host=NULL;
    CHECK(SetThreadDesktop(p->desktop));
    HR(CoInitializeEx(NULL,COINIT_MULTITHREADED));
    HR(CoCreateInstance(&CLSID_CUIAutomation,NULL,CLSCTX_INPROC_SERVER,&IID_IUIAutomation,(void**)&client));
    HR(IUIAutomation_ElementFromHandle(client,p->window,&host));named(host,L"XUI");
    native_bar_drag_case(client,host,p,0);
    native_bar_drag_case(client,host,p,1);
    IUIAutomationElement_Release(host);IUIAutomation_Release(client);
    CoUninitialize();return 0;
}

static int native_bar_frame(void* user)
{
    native_bar_probe* p=user;
    if(!p->worker) {
        WNDCLASSW type={.lpfnWndProc=native_bar_server,.hInstance=GetModuleHandleW(NULL),.lpszClassName=L"XUI.Scrollbar.Probe"};
        xui_widget root=NULL;
        RECT client;
        p->window=(HWND)xgePlatformNativeHandle();CHECK(p->window && IsWindow(p->window));
        ShowWindow(p->window,SW_HIDE);
        CHECK(GetClientRect(p->window,&client) && client.right==320 && client.bottom==300);
        CHECK(RegisterClassW(&type));
        p->server=CreateWindowW(type.lpszClassName,L"",0,0,0,0,0,HWND_MESSAGE,NULL,type.hInstance,NULL);CHECK(p->server);
        SetWindowLongPtrW(p->server,GWLP_USERDATA,(LONG_PTR)p);
        CHECK(xuiCreate(&p->context)==XUI_OK && xuiSetViewportSize(p->context,320,300)==XUI_OK);
        CHECK(xuiWidgetCreate(p->context,&root)==XUI_OK && xuiSetRootWidget(p->context,root)==XUI_OK);
        CHECK(xuiWidgetSetLayoutType(root,XUI_LAYOUT_MANUAL)==XUI_OK);
        CHECK(xuiWidgetCreate(p->context,&p->holder)==XUI_OK && xuiWidgetAddChild(root,p->holder)==XUI_OK);
        CHECK(xuiWidgetSetLayoutType(p->holder,XUI_LAYOUT_MANUAL)==XUI_OK);
        CHECK(xuiWidgetSetRect(p->holder,(xui_rect_t){40,40,250,250})==XUI_OK);
        CHECK(xuiPumpInput(p->context)==XUI_OK);
        p->worker=CreateThread(NULL,0,native_bar_client,p,0,NULL);CHECK(p->worker);
    } else if(WaitForSingleObject(p->worker,0)==WAIT_OBJECT_0) {
        xuiDestroy(p->context);DestroyWindow(p->server);xgeQuit();
    }
    return XGE_OK;
}

static DWORD WINAPI native_bar_run(void* user)
{
    native_bar_probe* p=user;
    xge_desc_t desc={.sTitle="Native UIA ScrollBar drag",.iWidth=320,.iHeight=300,
        .iFlags=XGE_INIT_OFFSCREEN,.iRunMode=XGE_RUN_GAME_LOOP};
    DWORD result;
    CHECK(SetThreadDesktop(p->desktop));
    HR(CoInitializeEx(NULL,COINIT_APARTMENTTHREADED));
    CHECK(xgeInit(&desc)==XGE_OK);CHECK(xgeRun(native_bar_frame,p)==XGE_OK);
    CHECK(p->worker && GetExitCodeThread(p->worker,&result) && result==0);CloseHandle(p->worker);
    xgeUnit();CoUninitialize();
    return 0;
}

static int native_bar_main(void)
{
    native_bar_probe p={0};
    wchar_t name[64];
    DWORD result;
    swprintf(name,sizeof(name)/sizeof(name[0]),L"XUI-UIA-ScrollBar-%lu",GetCurrentProcessId());
    p.desktop=CreateDesktopW(name,NULL,NULL,0,GENERIC_ALL,NULL);CHECK(p.desktop);
    HANDLE owner=CreateThread(NULL,0,native_bar_run,&p,0,NULL);CHECK(owner);
    CHECK(WaitForSingleObject(owner,60000)==WAIT_OBJECT_0);
    CHECK(GetExitCodeThread(owner,&result) && result==0);CloseHandle(owner);
    CHECK(CloseDesktop(p.desktop));
    puts("Actual UIA ScrollBar: native capture, RangeValue rejection/no-op/write, event payloads and fresh drag passed");
    return 0;
}

int main(int argc,char** argv)
{
    probe_data data={0}; xui_test_recorder_t proxy; xui_font font=NULL; xui_doc_desc_t desc={0};
    WNDCLASSW type={0}; HANDLE thread; DWORD started=GetTickCount(),result=1; MSG message;
    if(argc==2) {
        if(!strcmp(argv[1],"--scrollbar-drag"))return native_bar_main();
        if(!strcmp(argv[1],"--progress"))data.only=PROBE_PROGRESS;
        else if(!strcmp(argv[1],"--list-focus"))data.only=PROBE_LIST;
        else if(!strcmp(argv[1],"--sliders"))data.only=PROBE_SLIDERS;
        else if(!strcmp(argv[1],"--range-values"))data.only=PROBE_RANGE_VALUES;
        else if(!strcmp(argv[1],"--check-card-events"))data.only=PROBE_CHECK_CARD;
        else if(!strcmp(argv[1],"--scroll-frame"))data.only=PROBE_SCROLL_FRAME;
        else if(!strcmp(argv[1],"--inventory-selection"))data.only=PROBE_INVENTORY;
        else if(!strcmp(argv[1],"--inventory-selection-events"))data.only=PROBE_INVENTORY_EVENTS;
    }
    HR(CoInitializeEx(NULL,COINIT_APARTMENTTHREADED));
    type.lpfnWndProc=window_proc; type.hInstance=GetModuleHandleW(NULL); type.lpszClassName=L"XUI.NativeAccessibility.Probe";
    CHECK(RegisterClassW(&type)); data.window=CreateWindowW(type.lpszClassName,L"XUI Document UIA probe",WS_OVERLAPPEDWINDOW,0,0,800,600,NULL,NULL,type.hInstance,NULL); CHECK(data.window);
    SetWindowLongPtrW(data.window,GWLP_USERDATA,(LONG_PTR)&data);
    xuiTestRecorderInit(&proxy); CHECK(xuiTestCreate(&proxy.hooks, NULL, &data.context)==XUI_OK);
    CHECK(proxy.hooks.fontLoadFile(&proxy.hooks,&font,"test.ttf",14,0)==XUI_OK);
    CHECK(xuiSetDefaultFont(data.context,font)==XUI_OK);
    CHECK(xuiSetViewportSize(data.context,640,480)==XUI_OK); desc.iSize=sizeof(desc); desc.iProfile=XUI_DOCUMENT_MARKDOWN;desc.iMarkdownDialect=XUI_MD_GFM;
    if(data.only!=PROBE_ALL) {
        xui_widget root=NULL;
        CHECK(xuiWidgetCreate(data.context,&root)==XUI_OK);
        CHECK(xuiSetRootWidget(data.context,root)==XUI_OK);
        CHECK(xuiWidgetSetRect(root,(xui_rect_t){0,0,640,480})==XUI_OK);
    } else {
        CHECK(xuiDocumentCreate(&desc,&data.document)==XUI_OK); CHECK(xuiDocumentLoadMarkdown(data.document,markdown,sizeof(markdown)-1)==XUI_OK);
        make_editor(&data);
    }
    CHECK(xuiSetAccessibilityEventCallback(data.context,notified,&data)==XUI_OK);
    CHECK(xuiInternalNativeAccessibilityBind(data.context,data.window,(xui_rect_t){0,0,640,480})==XUI_OK);
    thread=CreateThread(NULL,0,client_thread,&data,0,NULL);CHECK(thread);
    while(WaitForSingleObject(thread,0)==WAIT_TIMEOUT) {
        CHECK(GetTickCount()-started<60000);
        (void)MsgWaitForMultipleObjects(1,&thread,FALSE,50,QS_ALLINPUT);
        while(PeekMessageW(&message,NULL,0,0,PM_REMOVE)){TranslateMessage(&message);DispatchMessageW(&message);}
    }
    CHECK(GetExitCodeThread(thread,&result));CloseHandle(thread);
    CHECK(result==0);
    /* Retire the final XGE group before moving UI ownership to the worker. */
    if(data.context)xuiDestroy(data.context);
    if(data.document)xuiDocumentRelease(data.document);
    proxy.hooks.fontDestroy(&proxy.hooks,font);DestroyWindow(data.window);
    thread=CreateThread(NULL,0,rebind_thread,NULL,0,NULL);CHECK(thread);
    CHECK(WaitForSingleObject(thread,10000)==WAIT_OBJECT_0);
    CHECK(GetExitCodeThread(thread,&result));CloseHandle(thread);CHECK(result==0);
    puts("Native UIA bridge can rebind on a different UI thread after final detach.");
    UnregisterClassW(type.lpszClassName,type.hInstance);CoUninitialize();
    if(data.only==PROBE_ALL) puts("Native UIA bridge integration including TextPattern passed; physical screen-reader acceptance remains incomplete.");
    return 0;
}
