#ifndef XUI_CHOICE_FIXTURE_H
#define XUI_CHOICE_FIXTURE_H
#include "xui_control_fixture.h"

static int changed;
static void onChange(xui_widget widget, void* user)
{
	CHECK(widget == w && user == &changed);
	++changed;
}

static inline void click(float x, float y)
{
	OK(xuiInputPointerDown(ui, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
	OK(xuiDispatchPendingEvents(ui));
	OK(xuiInputPointerUp(ui, x, y, XUI_POINTER_BUTTON_LEFT, 0));
	OK(xuiDispatchPendingEvents(ui));
}

static inline void key(int code, int modifiers)
{
	OK(xuiInputKeyDown(ui, code, modifiers));
	OK(xuiDispatchPendingEvents(ui));
	OK(xuiInputKeyUp(ui, code, modifiers));
	OK(xuiDispatchPendingEvents(ui));
}

#if XUI_ENABLE_INPUT
static inline void typeQuery(xui_widget input, const char* query)
{
	CHECK(input && xuiGetFocusWidget(ui)==input);
	for (const char* p=query; *p; ++p) {
		OK(xuiInputText(ui,*p));
		OK(xuiDispatchPendingEvents(ui));
	}
	CHECK(!strcmp(xuiInputGetText(input),query));
}
#endif

#if XUI_ENABLE_LIST_VIEW
static inline void clickList(xui_widget list, int i)
{
	xui_rect_t box = xuiWidgetGetWorldRect(list), row = xuiListViewGetItemRect(list, i);
	CHECK(row.fW > 0 && row.fH > 0);
	click(box.fX+row.fX+14, box.fY+row.fY+row.fH/2);
}
#endif
#endif
