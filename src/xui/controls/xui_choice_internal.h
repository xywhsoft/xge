#ifndef XUI_CHOICE_INTERNAL_H
#define XUI_CHOICE_INTERNAL_H

#include "xui.h"

/* A RadioGroup can suppress a stop without changing the option's request. */
enum {
	XUI_INTERNAL_TAB_STOP_REQUESTED = 1,
	XUI_INTERNAL_TAB_STOP_ACTIVE = 2,
	XUI_INTERNAL_TAB_STOP_DEFAULT = XUI_INTERNAL_TAB_STOP_REQUESTED | XUI_INTERNAL_TAB_STOP_ACTIVE
};

#if XUI_ENABLE_RADIO_GROUP
int xuiInternalRadioGroupMoveSelection(xui_widget pWidget, int iDirection);
int xuiInternalRadioGroupRemoveOption(xui_widget pGroup, xui_widget pOption, int bNotify);
int xuiInternalRadioGroupSyncTabStops(xui_widget pGroup);
int xuiInternalRadioGroupTabStopChanged(xui_widget pWidget);
void xuiInternalRadioGroupOptionFocusableChanged(xui_widget pWidget);
void xuiInternalRadioGroupOptionParentChanged(xui_widget pWidget,
	xui_widget pOldParent, xui_widget pNewParent);
int xuiInternalCheckCardNotifyFromGroup(xui_widget pWidget);
#endif

#endif
