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
#if defined(_WIN32)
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
bool xuiInternalAccessibilityQueueScrollChange(xui_widget);
bool xuiInternalNativeAccessibilityListening(xui_context);
void xuiInternalNativeAccessibilityTrackRadioSelection(xui_widget, int was_checked);
void xuiInternalNativeAccessibilityTrackProgressValue(xui_widget, const char* text,
    bool has_range, double number);
#endif
#endif
