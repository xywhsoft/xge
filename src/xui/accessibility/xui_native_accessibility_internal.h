#ifndef XUI_NATIVE_ACCESSIBILITY_INTERNAL_H
#define XUI_NATIVE_ACCESSIBILITY_INTERNAL_H
#include "xui.h"
/* Platform bridge; separate from the application's accessibility callback. */
XUI_API int xuiInternalNativeAccessibilityBind(xui_context, void*, xui_rect_t);
XUI_API void xuiInternalNativeAccessibilityDetach(xui_context);
XUI_API void xuiInternalNativeAccessibilityResetWidget(xui_widget);
XUI_API void xuiInternalNativeAccessibilityNotify(xui_context, xui_widget,
    const xui_accessibility_event_t*);
/* Preserve the pre-update value for coalesced radio selection events. */
void xuiInternalAccessibilityQueueRadioValueChange(xui_widget, int was_checked);
bool xuiInternalAccessibilityHasNodeProvider(xui_widget);
#define XUI_RANGE_SLIDER_ACCESSIBLE_ROOT_ID 1u
#define XUI_RANGE_SLIDER_ACCESSIBLE_START_ID 2u
#define XUI_RANGE_SLIDER_ACCESSIBLE_END_ID 3u
#if defined(_WIN32)
/* An owned window follows HWND focus even before its first activation. */
int xuiInternalNativeAccessibilityBindHost(xui_context, void*, xui_rect_t, bool follows_hwnd_focus);
#if XUI_ENABLE_DOCUMENT_VIEW
/* After the provider count, false delegates; true returns the built-in index or -1. */
bool xuiInternalDocumentViewAccessibleNodeIndex(xui_widget widget, uint64_t id, int* index);
/* After the provider count, resolve only tree and optional naming fields.
 * Geometry, selection, and actions still require a complete node read. */
int xuiInternalDocumentViewAccessibleSummary(xui_widget widget, uint64_t id, int count,
    int* index, bool name, xui_accessible_node_t* node);
int xuiInternalDocumentViewAccessibleGridItem(xui_widget, uint64_t table, int row, int column,
    int* index, uint64_t* id);
/* Visit selected cell anchors of a built-in table in document order. */
typedef int (*xui_native_doc_selection_fn)(uint64_t id, int index, void* user);
int xuiInternalDocumentViewAccessibleGridSelection(xui_widget, uint64_t table,
    xui_native_doc_selection_fn, void* user);
enum xui_native_doc_relation {
    XUI_NATIVE_DOC_FIRST_CHILD,
    XUI_NATIVE_DOC_LAST_CHILD,
    XUI_NATIVE_DOC_NEXT_SIBLING,
    XUI_NATIVE_DOC_PREVIOUS_SIBLING
};
/* False delegates to generic enumeration. A true result with target_index
 * set to -1 means there is no virtual node in that direction. */
bool xuiInternalDocumentViewAccessibleRelation(xui_widget widget, uint64_t source_id,
    int source_index, int count, enum xui_native_doc_relation relation,
    int* target_index, uint64_t* target_id);
#endif
#if XUI_ENABLE_TABLE_VIEW
int xuiInternalTableViewAccessibleNodeIndex(xui_widget, uint64_t id, int* index);
int xuiInternalTableViewNextAccessibleSelection(xui_widget, int after, uint64_t* id, int* index);
/* Built-in grid only; zero is the root. Custom projections use the bridge's
 * ordinary enumeration. World coordinates are already normalized by UIA. */
int xuiInternalTableViewAccessiblePoint(xui_widget, double x, double y, int* index);
/* Logical Grid coordinates include hidden columns. Custom providers delegate. */
int xuiInternalTableViewAccessibleGridItem(xui_widget, int row, int column, int* index, uint64_t* id);
#endif
#if XUI_ENABLE_MESSAGE_LIST
void xuiInternalMessageListFlushTextSelection(xui_widget);
bool xuiInternalAccessibilityQueueMessageTextSelection(xui_widget);
int xuiInternalMessageListAccessibleSelection(xui_widget, uint64_t* id, int* index);
/* Only outer message rows belong to the native List's selection. */
int xuiInternalMessageListAccessibleRow(xui_widget, uint64_t id);
int xuiInternalMessageListAccessibleGridItem(xui_widget, uint64_t table, int table_index,
    int row, int column, int* index, uint64_t* id);
int xuiInternalMessageListAccessibleRelation(xui_widget, uint64_t id, int source_index,
    enum xui_native_doc_relation, int* index, uint64_t* target_id);
#endif
enum {
    XUI_NATIVE_WINDOW_PRESENT = 1u,
    XUI_NATIVE_WINDOW_CAN_MAXIMIZE = 2u,
    XUI_NATIVE_WINDOW_MAXIMIZED = 4u,
    XUI_NATIVE_WINDOW_TOPMOST = 8u,
    XUI_NATIVE_WINDOW_COLLAPSED = 16u
};
unsigned xuiInternalWindowAccessibilityState(xui_widget);
void xuiInternalNativeAccessibilityTrackWindowState(xui_widget, unsigned before);
/* Last bit in the shared pending-event mask; never delivered to application observers. */
#define XUI_INTERNAL_ACCESSIBLE_EVENT_SCROLL_CHANGED 32
#define XUI_INTERNAL_ACCESSIBLE_EVENT_MESSAGE_TEXT_SELECTION 30
bool xuiInternalAccessibilityQueueScrollChange(xui_widget);
bool xuiInternalNativeAccessibilityBound(xui_context);
bool xuiInternalNativeAccessibilityListening(xui_context);
void xuiInternalNativeAccessibilityAnnounce(xui_widget, const char* title, const char* body, bool most_recent);
/* Native Invoke reports separately; user input also raises the event here. */
void xuiInternalNativeAccessibilityPrepareTransientInvoke(xui_widget, uint64_t node_id, bool notify);
#if XUI_ENABLE_MENU
void xuiInternalNativeAccessibilityNotifyMenu(xui_widget, bool opened);
void xuiInternalNativeAccessibilityDirtyMenuGeometry(xui_context);
void xuiInternalNativeAccessibilityFlushMenuGeometry(xui_context);
#endif
#if XUI_ENABLE_MENUBAR
void xuiInternalNativeAccessibilitySyncMenuMode(xui_context);
#endif
static inline bool xuiInternalScrollModelSameAccessibleMetrics(
    const xui_scroll_model_t* a, const xui_scroll_model_t* b)
{
    return a->fScrollX == b->fScrollX && a->fScrollY == b->fScrollY &&
        a->fContentWidth == b->fContentWidth && a->fContentHeight == b->fContentHeight &&
        a->tViewportRect.fW == b->tViewportRect.fW && a->tViewportRect.fH == b->tViewportRect.fH;
}
/* Exposed top-level overlays are children of the native host, not of a widget. */
void xuiInternalNativeAccessibilityQueueOverlayChange(xui_context);
void xuiInternalNativeAccessibilityFlushWindowChanges(xui_context);
/* Retire an inclusive range of virtual IDs without resetting the widget root. */
void xuiInternalNativeAccessibilityRetireVirtualNodes(xui_widget, uint64_t first, uint64_t last);
/* Both values and the live virtual text field ID are already known to the control. */
void xuiInternalNativeAccessibilityNotifyVirtualTextValue(xui_context, xui_widget, uint64_t,
    const char* previous, const char* current);
/* A value-only cell does not implement the Text pattern. */
void xuiInternalNativeAccessibilityNotifyVirtualValue(xui_context, xui_widget, uint64_t,
    const char* previous, const char* current);
void xuiInternalNativeAccessibilityNotifyVirtualNumberValue(xui_context, xui_widget, uint64_t,
    double previous, double current);
void xuiInternalNativeAccessibilityNotifyVirtualToggleState(xui_widget, uint64_t, bool previous, bool current);
void xuiInternalNativeAccessibilityNotifyVirtualEnabledState(xui_widget, uint64_t, bool previous, bool current);
void xuiInternalNativeAccessibilityNotifyVirtualExpandCollapseState(xui_widget, uint64_t, bool previous, bool current);
void xuiInternalNativeAccessibilityTrackRadioSelection(xui_widget, int was_checked);
void xuiInternalNativeAccessibilityTrackToggleState(xui_widget, uint32_t previous_state);
#if XUI_ENABLE_COMBOBOX
void xuiInternalNativeAccessibilityTrackComboExpansion(xui_widget, bool was_open);
#endif
/* Track the first and final child IDs for the next container selection event. */
void xuiInternalNativeAccessibilityTrackVirtualSelection(xui_widget, uint64_t before, uint64_t current, int index);
/* A nonnegative previous index also permits reporting the surviving item when cleared. */
void xuiInternalNativeAccessibilityTrackVirtualSelectionWithRemoval(xui_widget, uint64_t before, int before_index,
    uint64_t current, int index);
#if XUI_ENABLE_ICON_PICKER
int xuiInternalIconPickerModifyAccessibleSelection(xui_widget, uint64_t id, bool add);
int xuiInternalIconPickerResolveAccessibleSelection(xui_widget, uint64_t* id, int* index);
#endif
#if XUI_ENABLE_CASCADER
int xuiInternalCascaderModifyAccessibleSelection(xui_widget, uint64_t id, bool add);
int xuiInternalCascaderResolveAccessibleSelection(xui_widget, uint64_t* id, int* index);
#endif
#if XUI_ENABLE_TREE_VIEW
enum {
    XUI_NATIVE_TREE_ITEM_PRESENT = 1u,
    XUI_NATIVE_TREE_ITEM_ENABLED = 2u,
    XUI_NATIVE_TREE_ITEM_CHECKABLE = 4u,
    XUI_NATIVE_TREE_ITEM_CHECKED = 8u
};
/* A non-NULL model is the previous publication, valid only during tracking. */
unsigned xuiInternalTreeViewAccessibleItemFlags(xui_widget, const void* model, uint64_t id);
void xuiInternalNativeAccessibilityTrackTreeViewItem(xui_widget, uint64_t id, unsigned before);
void xuiInternalNativeAccessibilityTrackTreeViewItems(xui_widget, bool was_enabled);
/* Reconcile the existing cache against the committed model. A NULL previous
 * publication denotes Clear. COM disconnection waits for the update barrier. */
void xuiInternalNativeAccessibilityPublishTreeViewItems(xui_widget, const void* old_model);
void xuiInternalNativeAccessibilityFlushRetiredTreeItems(xui_context);
int xuiInternalTreeViewAccessibleNodeIndex(xui_widget, uint64_t id, int* index);
int xuiInternalTreeViewModifyAccessibleSelection(xui_widget, uint64_t id, bool add);
int xuiInternalTreeViewResolveAccessibleSelection(xui_widget, uint64_t* id, int* index);
#endif
#if XUI_ENABLE_CHART
int xuiInternalChartAccessibleNodeIndex(xui_widget, uint64_t id, int* index);
int xuiInternalChartModifyAccessibleSelection(xui_widget, uint64_t id, bool add);
int xuiInternalChartResolveAccessibleSelection(xui_widget, uint64_t* id, int* index);
#endif
#if XUI_ENABLE_INVENTORY_GRID
int xuiInternalInventoryGridAccessibleNodeIndex(xui_widget, uint64_t id, int* index);
int xuiInternalInventoryGridNextAccessibleSelection(xui_widget, int after, uint64_t* id, int* index);
int xuiInternalInventoryGridModifyAccessibleSelection(xui_widget, uint64_t id, bool add, bool* changed);
#endif
#if XUI_ENABLE_LIST_VIEW
int xuiInternalListViewAccessibleNodeIndex(xui_widget, uint64_t id, int* index);
int xuiInternalListViewNextAccessibleSelection(xui_widget, int after, uint64_t* id, int* index);
int xuiInternalListViewModifyAccessibleSelection(xui_widget, uint64_t id, bool add, bool* changed);
#endif
void xuiInternalNativeAccessibilityTrackDualValue(xui_widget, const char* text,
    bool has_range, double number);
void xuiInternalNativeAccessibilityTrackRangeSliderValues(xui_widget, float start, float end);
void xuiInternalNativeAccessibilityTrackRangeProperties(xui_widget, double min, double max,
    double small_change, double large_change);
/* For a control's own registered root provider. Call while that provider is current. */
void xuiInternalNativeAccessibilityTrackPublishedRange(xui_widget, const xui_accessible_range_t* before,
    bool value_changed, bool bounds_changed);
void xuiInternalNativeAccessibilityTrackValueReadonly(xui_widget, bool was_readonly);
void xuiInternalNativeAccessibilityTrackPassword(xui_widget, bool was_password);
#endif
#endif
