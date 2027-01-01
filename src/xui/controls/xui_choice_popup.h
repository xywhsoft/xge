#ifndef XUI_CHOICE_POPUP_H
#define XUI_CHOICE_POPUP_H
#include "xui_choice.h"

typedef struct choice_popup {
	choice_base base;
	xui_widget popup, view, input;
	char* placeholder;
	float height;
	xui_widget_event_proc nextKey, nextInput;
	void *keyUser, *inputUser;
	const char* (*value)(struct choice_popup*);
	int (*remove)(struct choice_popup*, int last);
	/* A point requests hit testing against the same geometry used for painting. */
	int (*content)(struct choice_popup*, xui_draw_context, xui_rect_t, const xui_vec2_t* point);
	int (*key)(struct choice_popup*, const xui_event_t*);
	int (*prepare)(struct choice_popup*);
} choice_popup;

int choicePopupInit(choice_popup* p, const char* placeholder, float height, bool searchable, xui_input_change_proc filter);
void choicePopupDispose(choice_popup* p, bool failed);
int choiceOpen(choice_popup* p, bool open);
int choiceRadius(choice_popup* p, float radius);
int choiceOwnerPaint(xui_widget w, xui_draw_context draw, uint32_t state, void* user);
int choiceOwnerMeasure(xui_widget w, xui_vec2_t limit, xui_vec2_t* size, void* user);
extern const xui_internal_accessibility_adapter_t choiceAccessible;
#endif
