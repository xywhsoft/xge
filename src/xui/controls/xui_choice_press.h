#ifndef XUI_CHOICE_PRESS_H
#define XUI_CHOICE_PRESS_H

#include "xui_internal.h"
#include "xui_choice_internal.h"
#include "xui_pointer_press_internal.h"

enum {
	XUI_CHOICE_TOGGLE,
	XUI_CHOICE_RADIO,
	XUI_CHOICE_CARD,
	XUI_CHOICE_ACTION
};

typedef struct xui_choice_press_t {
	/* Positive while armed, negative after Escape until that key is released. */
	int iActivationKey;
	uint32_t iFocusGeneration;
	bool bPointerFocus;
	xui_pointer_press_t tPointer;
} xui_choice_press_t;

static inline uint32_t xuiInternalChoiceInputState(xui_widget widget, const xui_choice_press_t* press)
{
	uint32_t state = xuiWidgetGetInputState(widget) & ~XUI_WIDGET_STATE_ACTIVE;
	if ( press->tPointer.tOwner.bActive ||
	     (press->iActivationKey > 0 && press->iFocusGeneration == widget->pContext->iFocusGeneration) )
		state |= XUI_WIDGET_STATE_ACTIVE;
	return state;
}

static inline uint32_t xuiInternalChoiceStateId(uint32_t state, uint32_t valueMask)
{
	uint32_t value = state & valueMask;
	if ( state & XUI_WIDGET_STATE_DISABLED ) return value | XUI_WIDGET_STATE_DISABLED;
	if ( state & XUI_WIDGET_STATE_ACTIVE ) state &= ~XUI_WIDGET_STATE_HOVER;
	return value | (state & (XUI_WIDGET_STATE_ACTIVE | XUI_WIDGET_STATE_HOVER | XUI_WIDGET_STATE_FOCUS));
}

/* A pointer click keeps the plain hover/press fill. Keyboard focus is an overlay. */
static inline int xuiInternalChoiceSetVisualState(xui_widget widget, const xui_choice_press_t* press, uint32_t state)
{
	if ( press->bPointerFocus && (state & (XUI_WIDGET_STATE_ACTIVE | XUI_WIDGET_STATE_HOVER)) )
		state &= ~XUI_WIDGET_STATE_FOCUS;
	return xuiWidgetSetStateId(widget, state);
}

static inline bool xuiInternalChoicePointerTarget(xui_widget pWidget, const xui_event_t* pEvent, int iKind)
{
	if ( pEvent->iButton != XUI_POINTER_BUTTON_LEFT && (iKind == XUI_CHOICE_CARD || pEvent->iButton != 0) ) return false;
	if ( pEvent->pTarget == pWidget ) return true;
	if ( (iKind != XUI_CHOICE_CARD && iKind != XUI_CHOICE_ACTION) ||
	     pEvent->iPhase != XUI_EVENT_PHASE_BUBBLE ) return false;
	for ( xui_widget p = pEvent->pTarget; p; p = xuiWidgetGetParent(p) ) {
		if ( p == pWidget ) return true;
	}
	return false;
}

/* Keep event propagation separate from the control's state and value changes.
 * On key-up the pressed visual must be cleared before notifying observers. */
static inline int xuiInternalChoicePressEvent(xui_widget pWidget, const xui_event_t* pEvent,
	xui_choice_press_t* pPress, int iKind, bool* pSync, bool* pActivate)
{
	xui_pointer_press_t* pPointer = &pPress->tPointer;
	bool bCard = iKind == XUI_CHOICE_CARD;
	int iRet;
	*pSync = *pActivate = false;
	if ( xuiInternalPressChildNotification(pWidget, pEvent) ) return XUI_OK;
	xui_context context = pWidget->pContext;
	for ( xui_widget p = pWidget; p; p = p->pParent ) {
		if ( p->bEnabled && p->bVisible ) continue;
		pPress->iActivationKey = 0;
		iRet = xuiInternalPointerPressCancel(context, pWidget, pPointer);
		*pSync = iRet == XUI_OK;
		return iRet;
	}
	/* A round trip can put an old blur after a new key-down, or an old
	 * key-up before the blur. Only the same focus interval can activate. */
	if ( pPress->iActivationKey && pPress->iFocusGeneration != context->iFocusGeneration ) {
		pPress->iActivationKey = 0;
		*pSync = pEvent->iType == XUI_EVENT_KEY_UP;
	}
	switch ( pEvent->iType ) {
	case XUI_EVENT_FOCUS:
		if ( !pPress->iActivationKey ) pPress->bPointerFocus = (pEvent->iFlags & XUI_INTERNAL_EVENT_FOCUS_POINTER) != 0;
		*pSync = true;
		return XUI_OK;
	case XUI_EVENT_BLUR:
		if ( context->pFocusWidget != pWidget ) pPress->iActivationKey = 0;
		*pSync = true;
		return XUI_OK;
	case XUI_EVENT_ENABLED_CHANGED:
	case XUI_EVENT_VISIBLE_CHANGED:
		pPress->iActivationKey = 0;
		/* fall through */
	case XUI_EVENT_POINTER_ENTER:
	case XUI_EVENT_POINTER_LEAVE:
	case XUI_EVENT_POINTER_MOVE:
		*pSync = true;
		return XUI_OK;
	case XUI_EVENT_POINTER_CAPTURE_LOST:
		*pSync = xuiInternalPointerPressCaptureLost(pPointer, pEvent);
		return XUI_OK;
	case XUI_EVENT_POINTER_DOWN:
	case XUI_EVENT_POINTER_UP:
	case XUI_EVENT_POINTER_CLICK:
		if ( !xuiInternalChoicePointerTarget(pWidget, pEvent, iKind) ) return XUI_OK;
		if ( pEvent->iType == XUI_EVENT_POINTER_CLICK ) {
			*pActivate = xuiInternalPointerPressAcceptClick(pPointer, pEvent);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pEvent->iType == XUI_EVENT_POINTER_DOWN ) {
			if ( pPointer->tOwner.bActive )
				return xuiInternalPointerPressMatches(pPointer, pEvent) ? XUI_EVENT_DISPATCH_STOP : XUI_OK;
			iRet = xuiInternalPointerPressBegin(context, pWidget, pEvent, pPointer);
			if ( iRet == XUI_OK ) pPress->bPointerFocus = true;
			else
				(void)xuiInternalPointerPressCancel(context, pWidget, pPointer);
		} else {
			if ( !xuiInternalPointerPressMatches(pPointer, pEvent) ) return XUI_OK;
			iRet = xuiInternalPointerPressEnd(context, pWidget, pEvent, pPointer);
		}
		if ( iRet != XUI_OK ) return iRet;
		*pSync = true;
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_EVENT_KEY_DOWN:
		if ( pEvent->pTarget != pWidget ) return XUI_OK;
		if ( pEvent->iKey == XUI_KEY_SPACE || (bCard && pEvent->iKey == XUI_KEY_ENTER) ) {
			if ( !pPress->iActivationKey && !(pEvent->iFlags & XUI_INTERNAL_EVENT_KEY_REPEAT) ) {
				pPress->bPointerFocus = false;
				pPress->iActivationKey = pEvent->iKey;
				pPress->iFocusGeneration = context->iFocusGeneration;
				*pSync = true;
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pEvent->iKey == XUI_KEY_ESCAPE && pPress->iActivationKey > 0 ) {
			/* Suppress repeats until key-up, leaving Escape to the focus scope. */
			pPress->iActivationKey = -pPress->iActivationKey;
			*pSync = true;
			return XUI_OK;
		}
#if XUI_ENABLE_RADIO_GROUP
		if ( iKind == XUI_CHOICE_RADIO || bCard ) {
			int iKey = pEvent->iKey;
			int iDirection = (iKey == XUI_KEY_LEFT || iKey == XUI_KEY_UP) ? -1 :
				(iKey == XUI_KEY_RIGHT || iKey == XUI_KEY_DOWN) ? 1 : 0;
			if ( !iDirection ) return XUI_OK;
			iRet = xuiInternalRadioGroupMoveSelection(pWidget, iDirection);
			if ( iRet == XUI_ERROR_UNSUPPORTED ) return XUI_OK;
			if ( iRet != XUI_OK ) return iRet;
			return XUI_EVENT_DISPATCH_STOP;
		}
#endif
		return XUI_OK;
	case XUI_EVENT_KEY_UP:
		if ( pEvent->pTarget != pWidget ) return XUI_OK;
		if ( !pPress->iActivationKey || (pEvent->iKey != pPress->iActivationKey &&
		     pEvent->iKey != -pPress->iActivationKey) )
			return !bCard && pEvent->iKey == XUI_KEY_SPACE ? XUI_EVENT_DISPATCH_STOP : XUI_OK;
		*pSync = *pActivate = pPress->iActivationKey > 0;
		pPress->iActivationKey = 0;
		return XUI_EVENT_DISPATCH_STOP;
	default:
		return XUI_OK;
	}
}

#endif
