#ifndef XUI_EDIT_INTERNAL_H
#define XUI_EDIT_INTERNAL_H

#include "xui.h"

/* Auto-scroll by the distance outside the viewport, independently per axis. */
static inline float xuiInternalEditDragDelta(float position, float start, float end)
{
	return position < start ? position - start : position > end ? position - end : 0.0f;
}

typedef enum xui_edit_event_mode_t {
	XUI_EDIT_EVENT_UNOBSERVED = -1,
	XUI_EDIT_EVENT_LEGACY = 0,
	XUI_EDIT_EVENT_METADATA,
	XUI_EDIT_EVENT_CAPTURE_TEXT
} xui_edit_event_mode_t;

xui_edit_event_mode_t xuiInternalEditEventMode(xui_widget host);

/* For plain editors whose selection offsets address the bytes from getText. */
int xuiInternalEditCutPlainText(xui_widget widget, int (*isProtected)(xui_widget));

/* The caller keeps counted, terminated text valid across callback reentry. */
int xuiInternalEditEmitStable(xui_widget widget, int type, const char* text, int textSize,
	int first, int last, int compositionStart, int compositionEnd, int valid);

#endif
