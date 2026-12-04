#include "xui_config.h"
#if XGE_ENABLE_XUI
#include "xui_internal.h"
#include "xui_callback_hold_internal.h"

#include <stdlib.h>
#include <string.h>

#define XUI_INPUT_CONTEXT_PRESS_SECONDS 0.55f
#define XUI_INPUT_CONTEXT_PRESS_DISTANCE 6.0f

typedef struct xui_input_focus_item_t {
	xui_widget pWidget;
	int iOrder;
	int iTabIndex;
} xui_input_focus_item_t;

static int __xuiInputDispatchEventWithFlags(xui_context pContext, const xui_event_t* pEvent, int* pFlags);
static int __xuiInputSetFocusWidget(xui_context pContext, xui_widget pWidget, uint32_t iFlags);

static int __xuiInputFloatValid(float fValue)
{
	return (fValue == fValue) && (fValue >= -XUI_CONTEXT_MAX_VIEWPORT) && (fValue <= XUI_CONTEXT_MAX_VIEWPORT);
}

static char* __xuiInputStringDuplicate(const char* sText)
{
	char* sCopy;
	size_t iSize;

	if ( sText == NULL ) {
		return NULL;
	}
	iSize = strlen(sText) + 1u;
	sCopy = (char*)xrtMalloc(iSize);
	if ( sCopy == NULL ) {
		return NULL;
	}
	memcpy(sCopy, sText, iSize);
	return sCopy;
}

int xuiInternalClipboardReadProxy(xui_proxy pProxy, char** psText, int* pTextSize)
{
	char sSmall[512];
	char* sText;
	char* sNew;
	int iLength;
	int iRead;
	int iAttempt;

	if ( pProxy == NULL || psText == NULL || pTextSize == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*psText = NULL;
	*pTextSize = 0;
	if ( pProxy->clipboardGetText == NULL ) return XUI_ERROR_UNSUPPORTED;
	memset(sSmall, 0, sizeof(sSmall));
	iLength = pProxy->clipboardGetText(pProxy, sSmall, (int)sizeof(sSmall));
	if ( iLength < 0 ) return iLength;
	sText = (char*)xrtMalloc((size_t)iLength + 1u);
	if ( sText == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	if ( iLength < (int)sizeof(sSmall) ) {
		memcpy(sText, sSmall, (size_t)iLength + 1u);
		*psText = sText;
		*pTextSize = iLength;
		return XUI_OK;
	}
	for ( iAttempt = 0; iAttempt < 4; iAttempt++ ) {
		iRead = pProxy->clipboardGetText(pProxy, sText, iLength + 1);
		if ( iRead < 0 ) {
			xrtFree(sText);
			return iRead;
		}
		if ( iRead <= iLength ) {
			sText[iRead] = '\0';
			*psText = sText;
			*pTextSize = iRead;
			return XUI_OK;
		}
		iLength = iRead;
		sNew = (char*)xrtRealloc(sText, (size_t)iLength + 1u);
		if ( sNew == NULL ) {
			xrtFree(sText);
			return XUI_ERROR_OUT_OF_MEMORY;
		}
		sText = sNew;
	}
	xrtFree(sText);
	return XUI_ERROR;
}

int xuiInternalClipboardReadText(xui_context pContext, char** psText, int* pTextSize)
{
	if ( !xuiInternalContextIsValid(pContext) ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiInternalClipboardReadProxy(xuiInternalContextGetProxy(pContext), psText, pTextSize);
}

static int __xuiInputPositiveFloatValid(float fValue)
{
	return (fValue == fValue) && (fValue >= 0.0f) && (fValue <= XUI_CONTEXT_MAX_VIEWPORT);
}

static int __xuiInputDpiValid(float fValue)
{
	return (fValue == fValue) && (fValue > 0.0f) && (fValue <= 64.0f);
}

static int __xuiInputButtonIndex(int iButton)
{
	switch ( iButton ) {
	case XUI_POINTER_BUTTON_LEFT: return 0;
	case XUI_POINTER_BUTTON_RIGHT: return 1;
	case XUI_POINTER_BUTTON_MIDDLE: return 2;
	default: return -1;
	}
}

static xui_pointer_press_state_t* __xuiInputButtonPress(xui_pointer_state_t* pState, int iButton)
{
	int i = __xuiInputButtonIndex(iButton);
	return pState != NULL && i >= 0 ? &pState->arrPresses[i] : NULL;
}

static int __xuiInputIndexButton(int i)
{
	static const int arrButtons[] = {XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_RIGHT, XUI_POINTER_BUTTON_MIDDLE};
	return arrButtons[i];
}

static void __xuiInputUpdatePrimaryButton(xui_pointer_state_t* pState)
{
	/* Unbuttoned motion and cursor queries keep one target until it releases. */
	xui_pointer_press_state_t* pPress = __xuiInputButtonPress(pState, pState->iPrimaryButton);
	if ( pPress != NULL && pPress->pWidget != NULL ) return;
	pState->iPrimaryButton = 0;
	for ( int i = 0; i < XUI_INPUT_BUTTON_COUNT; i++ ) {
		if ( pState->arrPresses[i].pWidget == NULL ) continue;
		pState->iPrimaryButton = __xuiInputIndexButton(i);
		break;
	}
}

static int __xuiInputCodepointValid(uint32_t iCodepoint)
{
	return (iCodepoint > 0u) &&
	       (iCodepoint <= 0x10FFFFu) &&
	       !((iCodepoint >= 0xD800u) && (iCodepoint <= 0xDFFFu));
}

static uint32_t __xuiInputNormalizeModifiers(uint32_t iModifiers)
{
	return iModifiers & (XUI_MOD_SHIFT | XUI_MOD_CTRL | XUI_MOD_ALT | XUI_MOD_SUPER);
}

static uint64_t __xuiInputEventTypeMask(int iType)
{
	switch ( iType ) {
	case XUI_EVENT_POINTER_ENTER: return XUI_EVENT_MASK_POINTER_ENTER;
	case XUI_EVENT_POINTER_LEAVE: return XUI_EVENT_MASK_POINTER_LEAVE;
	case XUI_EVENT_POINTER_MOVE: return XUI_EVENT_MASK_POINTER_MOVE;
	case XUI_EVENT_POINTER_DOWN: return XUI_EVENT_MASK_POINTER_DOWN;
	case XUI_EVENT_POINTER_UP: return XUI_EVENT_MASK_POINTER_UP;
	case XUI_EVENT_POINTER_CLICK: return XUI_EVENT_MASK_POINTER_CLICK;
	case XUI_EVENT_POINTER_WHEEL: return XUI_EVENT_MASK_POINTER_WHEEL;
	case XUI_EVENT_POINTER_DOUBLE_CLICK: return XUI_EVENT_MASK_DOUBLE_CLICK;
	case XUI_EVENT_CONTEXT_MENU: return XUI_EVENT_MASK_CONTEXT_MENU;
	case XUI_EVENT_KEY_DOWN: return XUI_EVENT_MASK_KEY_DOWN;
	case XUI_EVENT_KEY_UP: return XUI_EVENT_MASK_KEY_UP;
	case XUI_EVENT_TEXT: return XUI_EVENT_MASK_TEXT;
	case XUI_EVENT_HOTKEY: return XUI_EVENT_MASK_HOTKEY;
	case XUI_EVENT_COMMAND: return XUI_EVENT_MASK_COMMAND;
	case XUI_EVENT_FOCUS:
	case XUI_EVENT_BLUR:
		return XUI_EVENT_MASK_FOCUS;
	case XUI_EVENT_POINTER_CAPTURE_LOST:
		return XUI_EVENT_MASK_CAPTURE;
	case XUI_EVENT_DRAG_BEGIN:
	case XUI_EVENT_DRAG_MOVE:
	case XUI_EVENT_DRAG_END:
	case XUI_EVENT_DRAG_CANCEL:
		return XUI_EVENT_MASK_DRAG;
	case XUI_EVENT_IME_COMPOSITION:
		return XUI_EVENT_MASK_IME;
	case XUI_EVENT_BOUNDS_CHANGED:
	case XUI_EVENT_VISIBLE_CHANGED:
	case XUI_EVENT_ENABLED_CHANGED:
		return XUI_EVENT_MASK_STATE;
	default:
		return 0ull;
	}
}

static int __xuiInputTextCopy(char* sDst, int iCapacity, const char* sSrc, int iSize)
{
	int iCopy;

	if ( (sDst == NULL) || (iCapacity <= 0) ) {
		return 0;
	}
	sDst[0] = '\0';
	if ( sSrc == NULL ) {
		return 0;
	}
	if ( iSize < 0 ) {
		iSize = (int)strlen(sSrc);
	}
	iCopy = iSize;
	if ( iCopy > (iCapacity - 1) ) {
		iCopy = iCapacity - 1;
	}
	if ( iCopy > 0 ) {
		memcpy(sDst, sSrc, (size_t)iCopy);
	}
	sDst[iCopy] = '\0';
	return iCopy;
}

/* xui_event_t owns its text buffer. Validate direct public dispatches before
 * any widget can trust iTextSize as a byte count. */
static int __xuiInputEventTextValid(const xui_event_t* pEvent)
{
	int iTextSize;

	if ( pEvent == NULL ) return 0;
	if ( pEvent->iType != XUI_EVENT_TEXT && pEvent->iType != XUI_EVENT_IME_COMPOSITION ) return 1;
	iTextSize = pEvent->iTextSize;
	if ( iTextSize < 0 || iTextSize >= XUI_EVENT_TEXT_CAPACITY ||
	     pEvent->sText[iTextSize] != '\0' ||
	     (iTextSize > 0 && memchr(pEvent->sText, '\0', (size_t)iTextSize) != NULL) ) return 0;
	if ( pEvent->iType != XUI_EVENT_IME_COMPOSITION ) return 1;
	if ( pEvent->iCompositionStart < 0 || pEvent->iCompositionLength < 0 ||
	     pEvent->iCompositionCursor < 0 || pEvent->iCompositionCursor > iTextSize ||
	     pEvent->iCompositionSelectionStart < 0 || pEvent->iCompositionSelectionStart > iTextSize ||
	     pEvent->iCompositionSelectionEnd < pEvent->iCompositionSelectionStart ||
	     pEvent->iCompositionSelectionEnd > iTextSize ) return 0;
	if ( pEvent->bCompositionReplacementRange &&
	     (pEvent->iCompositionReplacementStart < 0 ||
	      pEvent->iCompositionReplacementEnd < pEvent->iCompositionReplacementStart) ) return 0;
	return 1;
}

static void __xuiInputFixEventTextPointers(xui_event_t* pEvents, int iCount)
{
	int i;

	if ( pEvents == NULL ) {
		return;
	}
	for ( i = 0; i < iCount; i++ ) {
		if ( (pEvents[i].iTextSize > 0) && (pEvents[i].sText[0] != '\0') && (pEvents[i].sCommand != NULL) ) {
			pEvents[i].sCommand = pEvents[i].sText;
		}
	}
}

static void __xuiInputCompactEvents(xui_context pContext)
{
	int iUnread;

	if ( pContext->iEventRead <= 0 ) {
		return;
	}
	iUnread = pContext->iEventCount - pContext->iEventRead;
	if ( iUnread > 0 ) {
		memmove(pContext->pEvents, pContext->pEvents + pContext->iEventRead, sizeof(pContext->pEvents[0]) * (size_t)iUnread);
		__xuiInputFixEventTextPointers(pContext->pEvents, iUnread);
	}
	pContext->iEventCount = iUnread;
	pContext->iEventRead = 0;
}

static int __xuiInputReserveEvents(xui_context pContext, int iCapacity)
{
	xui_event_t* pEvents;

	if ( iCapacity <= pContext->iEventCapacity ) {
		return XUI_OK;
	}
	if ( iCapacity < (pContext->iEventCapacity * 2) ) {
		iCapacity = pContext->iEventCapacity * 2;
	}
	if ( pContext->pEvents == pContext->arrInlineEvents ) {
		pEvents = (xui_event_t*)xrtMalloc(sizeof(*pEvents) * (size_t)iCapacity);
		if ( pEvents == NULL ) {
			return XUI_ERROR_OUT_OF_MEMORY;
		}
		memcpy(pEvents, pContext->pEvents, sizeof(*pEvents) * (size_t)pContext->iEventCount);
		__xuiInputFixEventTextPointers(pEvents, pContext->iEventCount);
	} else {
		pEvents = (xui_event_t*)xrtRealloc(pContext->pEvents, sizeof(*pEvents) * (size_t)iCapacity);
		if ( pEvents == NULL ) {
			return XUI_ERROR_OUT_OF_MEMORY;
		}
		__xuiInputFixEventTextPointers(pEvents, pContext->iEventCount);
	}
	pContext->pEvents = pEvents;
	pContext->iEventCapacity = iCapacity;
	return XUI_OK;
}

static int __xuiInputPointerTypeNormalize(int iPointerType)
{
	if ( (iPointerType == XUI_POINTER_TYPE_TOUCH) ||
	     (iPointerType == XUI_POINTER_TYPE_PEN) ) {
		return iPointerType;
	}
	return XUI_POINTER_TYPE_MOUSE;
}

static uint64_t __xuiInputPointerIdNormalize(uint64_t iPointerId, int iPointerType)
{
	iPointerType = __xuiInputPointerTypeNormalize(iPointerType);
	return (iPointerType == XUI_POINTER_TYPE_MOUSE) ? XUI_POINTER_ID_MOUSE : iPointerId;
}

static void __xuiInputPointerStateInit(xui_pointer_state_t* pState, uint64_t iPointerId, int iPointerType)
{
	if ( pState == NULL ) {
		return;
	}
	memset(pState, 0, sizeof(*pState));
	pState->bAllocated = 1;
	pState->iPointerType = __xuiInputPointerTypeNormalize(iPointerType);
	pState->iPointerId = __xuiInputPointerIdNormalize(iPointerId, pState->iPointerType);
}

static int __xuiInputPointerStateReusable(const xui_pointer_state_t* pState)
{
	return (pState != NULL) &&
	       (pState->iPointerType != XUI_POINTER_TYPE_MOUSE) &&
	       (pState->bDown == 0) &&
	       (pState->pPointerCaptureWidget == NULL) &&
	       (pState->iPrimaryButton == 0) &&
	       (pState->pDragWidget == NULL) &&
	       (pState->bContextPressActive == 0);
}

static xui_pointer_state_t* __xuiInputPointerStateFind(xui_context pContext, uint64_t iPointerId, int iPointerType, int bCreate)
{
	xui_pointer_state_t* pReusable;
	xui_pointer_state_t* pState;
	int bWasAllocated;
	int i;

	if ( pContext == NULL ) {
		return NULL;
	}
	iPointerType = __xuiInputPointerTypeNormalize(iPointerType);
	iPointerId = __xuiInputPointerIdNormalize(iPointerId, iPointerType);
	pReusable = NULL;
	for ( i = 0; i < XUI_POINTER_MAX; i++ ) {
		pState = &pContext->arrPointerStates[i];
		if ( pState->bAllocated ) {
			if ( (pState->iPointerId == iPointerId) && (pState->iPointerType == iPointerType) ) {
				return pState;
			}
			if ( (pReusable == NULL) && __xuiInputPointerStateReusable(pState) ) {
				pReusable = pState;
			}
		} else if ( pReusable == NULL ) {
			pReusable = pState;
		}
	}
	if ( !bCreate || (pReusable == NULL) ) {
		return NULL;
	}
	bWasAllocated = pReusable->bAllocated;
	__xuiInputPointerStateInit(pReusable, iPointerId, iPointerType);
	if ( !bWasAllocated && (pContext->iPointerStateCount < XUI_POINTER_MAX) ) {
		pContext->iPointerStateCount++;
	}
	return pReusable;
}

static void __xuiInputPointerStateLoad(xui_context pContext, xui_pointer_state_t* pState)
{
	if ( (pContext == NULL) || (pState == NULL) ) {
		return;
	}
	pContext->iInputPointerId = pState->iPointerId;
	pContext->iInputPointerType = pState->iPointerType;
	pContext->pInputPointerState = pState;
	pContext->pHoverWidget = pState->pHoverWidget;
	pContext->pPointerCaptureWidget = pState->pPointerCaptureWidget;
	pContext->pDragWidget = pState->pDragWidget;
	pContext->pContextPressWidget = pState->pContextPressWidget;
	pContext->fPointerX = pState->fPointerX;
	pContext->fPointerY = pState->fPointerY;
	pContext->fContextPressTime = pState->fContextPressTime;
	pContext->fContextPressStartX = pState->fContextPressStartX;
	pContext->fContextPressStartY = pState->fContextPressStartY;
	pContext->fContextPressLastX = pState->fContextPressLastX;
	pContext->fContextPressLastY = pState->fContextPressLastY;
	pContext->fDragStartX = pState->fDragStartX;
	pContext->fDragStartY = pState->fDragStartY;
	pContext->iPointerButtons = pState->iPointerButtons;
	pContext->iDragButton = pState->iDragButton;
	pContext->bContextPressActive = pState->bContextPressActive;
	pContext->bContextPressMoved = pState->bContextPressMoved;
	pContext->bContextPressFired = pState->bContextPressFired;
	pContext->bDragActive = pState->bDragActive;
}

static void __xuiInputPointerStateStore(xui_context pContext, xui_pointer_state_t* pState)
{
	if ( pContext == NULL || pState == NULL || pContext->pInputPointerState != pState ) {
		return;
	}
	pState->pHoverWidget = pContext->pHoverWidget;
	pState->pPointerCaptureWidget = pContext->pPointerCaptureWidget;
	pState->pDragWidget = pContext->pDragWidget;
	pState->pContextPressWidget = pContext->pContextPressWidget;
	pState->fPointerX = pContext->fPointerX;
	pState->fPointerY = pContext->fPointerY;
	pState->fContextPressTime = pContext->fContextPressTime;
	pState->fContextPressStartX = pContext->fContextPressStartX;
	pState->fContextPressStartY = pContext->fContextPressStartY;
	pState->fContextPressLastX = pContext->fContextPressLastX;
	pState->fContextPressLastY = pContext->fContextPressLastY;
	pState->fDragStartX = pContext->fDragStartX;
	pState->fDragStartY = pContext->fDragStartY;
	pState->iPointerButtons = pContext->iPointerButtons;
	pState->iDragButton = pContext->iDragButton;
	pState->bContextPressActive = pContext->bContextPressActive;
	pState->bContextPressMoved = pContext->bContextPressMoved;
	pState->bContextPressFired = pContext->bContextPressFired;
	pState->bDragActive = pContext->bDragActive;
	pState->bDown = (pContext->iPointerButtons != 0) ? 1 : 0;
}

static int __xuiInputRestoreEventPointer(xui_context pContext, xui_pointer_state_t* pState,
	const xui_event_t* pEvent)
{
	if ( pState == NULL || pState->iPointerId != pEvent->iPointerId ||
	     pState->iPointerType != pEvent->iPointerType ) return 0;
	if ( pState != pContext->pInputPointerState ) __xuiInputPointerStateLoad(pContext, pState);
	return 1;
}

static int __xuiInputEventUsesPointerState(const xui_event_t* pEvent)
{
	if ( pEvent == NULL ) {
		return 0;
	}
	switch ( pEvent->iType ) {
	case XUI_EVENT_POINTER_ENTER:
	case XUI_EVENT_POINTER_LEAVE:
	case XUI_EVENT_POINTER_MOVE:
	case XUI_EVENT_POINTER_DOWN:
	case XUI_EVENT_POINTER_UP:
	case XUI_EVENT_POINTER_CLICK:
	case XUI_EVENT_POINTER_WHEEL:
	case XUI_EVENT_POINTER_CAPTURE_LOST:
	case XUI_EVENT_POINTER_DOUBLE_CLICK:
	case XUI_EVENT_DRAG_BEGIN:
	case XUI_EVENT_DRAG_MOVE:
	case XUI_EVENT_DRAG_END:
	case XUI_EVENT_DRAG_CANCEL:
		return 1;
	default:
		break;
	}
	return (pEvent->iPointerType != XUI_POINTER_TYPE_MOUSE) ||
	       (pEvent->iPointerId != XUI_POINTER_ID_MOUSE) ||
	       (pEvent->iButton != 0);
}

static void __xuiInputInitEvent(xui_event_t* pEvent, int iType, xui_widget pTarget, xui_widget pRelated, xui_context pContext)
{
	memset(pEvent, 0, sizeof(*pEvent));
	pEvent->iSize = sizeof(*pEvent);
	pEvent->iType = iType;
	pEvent->pTarget = pTarget;
	pEvent->pRelated = pRelated;
	pEvent->fX = pContext->fPointerX;
	pEvent->fY = pContext->fPointerY;
	pEvent->iButtons = pContext->iPointerButtons;
	pEvent->iModifiers = pContext->iInputModifiers;
	pEvent->iPointerId = pContext->iInputPointerId;
	pEvent->iPointerType = pContext->iInputPointerType;
}

static int __xuiInputPushEvent(xui_context pContext, const xui_event_t* pEvent)
{
	int iRet;
	xui_event_t* pDst;

	if ( pContext->iEventRead > 0 ) {
		__xuiInputCompactEvents(pContext);
	}
	iRet = __xuiInputReserveEvents(pContext, pContext->iEventCount + 1);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	pDst = &pContext->pEvents[pContext->iEventCount++];
	*pDst = *pEvent;
	if ( pEvent->sCommand == pEvent->sText ) {
		pDst->sCommand = pDst->sText;
	}
	return XUI_OK;
}

static void __xuiInputInitPointerEvent(xui_event_t* pEvent, xui_context pContext, int iType,
	xui_widget pTarget, xui_widget pRelated, int iButton)
{
	xui_pointer_state_t* pState = pContext->pInputPointerState;
	xui_pointer_press_state_t* pPress = __xuiInputButtonPress(pState,
		iButton == 0 && pState != NULL ? pState->iPrimaryButton : iButton);

	__xuiInputInitEvent(pEvent, iType, pTarget, pRelated, pContext);
	pEvent->iButton = iButton;
	pEvent->iClickCount = pPress != NULL ? pPress->iClickCount : 0;
}

static int __xuiInputPushPointerEvent(xui_context pContext, int iType, xui_widget pTarget, xui_widget pRelated, int iButton, float fWheelX, float fWheelY)
{
	xui_event_t tEvent;
	__xuiInputInitPointerEvent(&tEvent, pContext, iType, pTarget, pRelated, iButton);
	tEvent.fWheelX = fWheelX;
	tEvent.fWheelY = fWheelY;
	return __xuiInputPushEvent(pContext, &tEvent);
}

static int __xuiInputSetWidgetFlag(xui_widget pWidget, uint32_t iFlag, int bEnabled)
{
	uint32_t iOldState;
	int iRet;

	if ( pWidget == NULL ) {
		return XUI_OK;
	}
	if ( !xuiInternalWidgetIsValid(pWidget) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iOldState = pWidget->iInputState;
	if ( bEnabled ) {
		pWidget->iInputState |= iFlag;
	} else {
		pWidget->iInputState &= ~iFlag;
	}
	if ( pWidget->iInputState == iOldState ) {
		return XUI_OK;
	}
	iRet = xuiWidgetResolveStyle(pWidget);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_STYLE | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiInputSetHoverWidget(xui_context pContext, xui_widget pWidget)
{
	xui_widget pOldWidget;
	int iRet;

	pOldWidget = pContext->pHoverWidget;
	if ( pOldWidget == pWidget ) {
		return XUI_OK;
	}
	if ( pOldWidget != NULL ) {
		iRet = __xuiInputSetWidgetFlag(pOldWidget, XUI_WIDGET_STATE_HOVER, 0);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
		iRet = __xuiInputPushPointerEvent(pContext, XUI_EVENT_POINTER_LEAVE, pOldWidget, pWidget, 0, 0.0f, 0.0f);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
	}
	pContext->pHoverWidget = pWidget;
	if ( pWidget != NULL ) {
		iRet = __xuiInputSetWidgetFlag(pWidget, XUI_WIDGET_STATE_HOVER, 1);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
		iRet = __xuiInputPushPointerEvent(pContext, XUI_EVENT_POINTER_ENTER, pWidget, pOldWidget, 0, 0.0f, 0.0f);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
	}
	return XUI_OK;
}

static int __xuiInputWidgetHasPress(xui_context pContext, xui_widget pWidget)
{
	for ( int i = 0; i < XUI_POINTER_MAX; i++ ) {
		const xui_pointer_state_t* pState = &pContext->arrPointerStates[i];
		if ( !pState->bAllocated || pState->iPrimaryButton == 0 ) continue;
		for ( int j = 0; j < XUI_INPUT_BUTTON_COUNT; j++ ) {
			if ( pState->arrPresses[j].pWidget == pWidget ) return 1;
		}
	}
	return 0;
}

static int __xuiInputSetPressWidget(xui_context pContext, xui_pointer_state_t* pState,
	xui_pointer_press_state_t* pPress, xui_widget pWidget)
{
	xui_widget pOldWidget = pPress->pWidget;
	int iRet = XUI_OK;
	int iNewRet;
	if ( pOldWidget == pWidget ) return XUI_OK;
	pPress->pWidget = pWidget;
	__xuiInputUpdatePrimaryButton(pState);
	if ( pOldWidget != NULL && !__xuiInputWidgetHasPress(pContext, pOldWidget) ) {
		iRet = __xuiInputSetWidgetFlag(pOldWidget, XUI_WIDGET_STATE_ACTIVE, 0);
	}
	if ( pWidget != NULL ) {
		iNewRet = __xuiInputSetWidgetFlag(pWidget, XUI_WIDGET_STATE_ACTIVE, 1);
		if ( iRet == XUI_OK ) iRet = iNewRet;
	}
	return iRet;
}

static xui_widget __xuiInputFindFocusable(xui_widget pWidget)
{
	xui_widget pScan;

	for ( pScan = pWidget; pScan != NULL; pScan = pScan->pParent ) {
		if ( xuiWidgetGetEffectiveFocusable(pScan) ) {
			return pScan;
		}
	}
	return NULL;
}

static int __xuiInputPointInRect(int fX, int fY, xui_rect_t tRect)
{
	return (fX >= tRect.fX) &&
	       (fY >= tRect.fY) &&
	       (fX < (tRect.fX + tRect.fW)) &&
	       (fY < (tRect.fY + tRect.fH));
}

static int __xuiInputHitTestWidget(xui_context pContext, xui_widget pWidget,
	int fX, int fY, uint32_t iFlags, xui_rect_t tParentClip,
	int bHasClip, xui_widget* pHitResult)
{
	xui_widget pChild;
	xui_widget pHit;
	const xui_widget* ppChildren;
	xui_rect_t tWorldRect;
	xui_rect_t tChildClip;
	int bInsideSelf;
	int bChildHasClip;
	int iChildCount;
	int i;
	int iRet;

	*pHitResult = NULL;
	if ( !xuiInternalWidgetIsValid(pWidget) ) {
		return XUI_OK;
	}
	if ( ((iFlags & XUI_WIDGET_HIT_VISIBLE) != 0) && !pWidget->bVisible ) {
		return XUI_OK;
	}
	if ( ((iFlags & XUI_WIDGET_HIT_ENABLED) != 0) && !pWidget->bEnabled ) {
		return XUI_OK;
	}
	if ( !pWidget->bHitTestVisible ) {
		return XUI_OK;
	}
	if ( bHasClip && !__xuiInputPointInRect(fX, fY, tParentClip) ) {
		return XUI_OK;
	}
	tWorldRect = xuiWidgetGetWorldRect(pWidget);
	bInsideSelf = __xuiInputPointInRect(fX, fY, tWorldRect);
	tChildClip = tParentClip;
	bChildHasClip = bHasClip;
	if ( (pWidget->tLayout.iOverflow == XUI_OVERFLOW_HIDDEN) ||
	     (pWidget->tLayout.iOverflow == XUI_OVERFLOW_CLIP) ) {
		if ( !bInsideSelf ) {
			return XUI_OK;
		}
		tChildClip = bHasClip ? xuiInternalRectIntersect(tParentClip, tWorldRect) : tWorldRect;
		bChildHasClip = 1;
	}
	if ( (iFlags & XUI_WIDGET_HIT_CHILDREN) != 0 ) {
		iRet = xuiInternalStackingChildren(pWidget, &ppChildren, &iChildCount);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
		for ( i = iChildCount - 1; i >= 0; i-- ) {
			pChild = ppChildren[i];
			iRet = __xuiInputHitTestWidget(pContext, pChild, fX, fY, iFlags,
				tChildClip, bChildHasClip, &pHit);
			if ( iRet != XUI_OK ) {
				return iRet;
			}
			if ( pHit != NULL ) {
				*pHitResult = pHit;
				return XUI_OK;
			}
		}
	}
	if ( bInsideSelf && ((iFlags & XUI_WIDGET_HIT_SELF) != 0) ) {
		*pHitResult = pWidget;
	}
	return XUI_OK;
}

static int __xuiInputSetPointer(xui_context pContext, int fX, int fY, uint32_t iButtons)
{
	if ( (fX < -XUI_CONTEXT_MAX_VIEWPORT) || (fY < -XUI_CONTEXT_MAX_VIEWPORT) ||
	     (fX > XUI_CONTEXT_MAX_VIEWPORT) || (fY > XUI_CONTEXT_MAX_VIEWPORT) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	/* Hit testing can lay out and hide a widget, reloading the active pointer record. */
	xui_pointer_state_t* pState = pContext->pInputPointerState;
	pContext->fPointerX = pState->fPointerX = fX;
	pContext->fPointerY = pState->fPointerY = fY;
	pContext->iPointerButtons = pState->iPointerButtons = iButtons;
	pState->bDown = iButtons != 0;
	return XUI_OK;
}

static int __xuiInputInvokeEvent(xui_widget widget,xui_event_t* event,xui_widget_event_proc callback,
    void* user,const xui_callback_owner_t* owner)
{
    if(!owner->onHold)return callback(widget,event,user);
    xui_context context=widget->pContext;bool held=false;
    int result=xuiInternalCallbackHoldIsolated(owner,&held);
    if(result==XUI_OK && (!xuiInternalWidgetIsValid(widget) || context->bCloseRequested || context->bDestroyPending || context->bDestroying))result=XUI_ERROR_INVALID_STATE;
    if(result!=XUI_OK){
        xerror* first=xrtTakeError();
        if(held){int cleanup=xuiInternalCallbackOwnerDropOutcome(context,owner,result,first);xuiInternalContextCleanupOutcome(context,cleanup,&result,&first);}
        xrtSetErrorTake(first);return result;
    }
    result=callback(widget,event,user);
    xerror* first=xrtTakeError();if(result>=0 && first)result=XUI_ERROR_CALLBACK_FAILED;
    int primary=result<0 ? result:XUI_OK;
    int cleanup=xuiInternalCallbackOwnerDropOutcome(context,owner,primary,first);
    xuiInternalContextCleanupOutcome(context,cleanup,&primary,&first);
    if(result>=0 && primary<0)result=primary;
    xrtSetErrorTake(first);return result;
}
static int __xuiInputDispatchToWidget(xui_widget pWidget, xui_event_t* pEvent)
{
	int iRet;
	xui_widget_event_proc onHandler;
	void* pHandlerUser;
	xui_callback_owner_t tOwner = {0};

	if ( !xuiInternalWidgetIsValid(pWidget) ) {
		return XUI_OK;
	}
	pEvent->pCurrentTarget = pWidget;
	if ( (pEvent->iType >= 0) && (pEvent->iType < XUI_WIDGET_EVENT_SLOT_COUNT) ) {
		onHandler = pWidget->arrEventHandlers[pEvent->iType];
		pHandlerUser = pWidget->arrEventUsers[pEvent->iType];
		if ( pWidget->pEventOwners != NULL && pWidget->pEventOwners->pHandlers != NULL )
			tOwner = pWidget->pEventOwners->pHandlers[pEvent->iType];
		if ( onHandler != NULL ) {
			iRet=__xuiInputInvokeEvent(pWidget,pEvent,onHandler,pHandlerUser,&tOwner);
			if ( iRet < 0 ) {
				return iRet;
			}
			if ( (iRet & XUI_EVENT_DISPATCH_STOP) != 0 ) {
				pEvent->iFlags |= XUI_EVENT_DISPATCH_STOP;
				return XUI_OK;
			}
			if ( !xuiInternalWidgetIsValid(pWidget) ) {
				return XUI_OK;
			}
		}
	}
	if ( pWidget->onEvent != NULL ) {
		onHandler = pWidget->onEvent;
		pHandlerUser = pWidget->pEventUser;
		tOwner = pWidget->pEventOwners == NULL ? (xui_callback_owner_t){0} : pWidget->pEventOwners->tPrimary;
		iRet=__xuiInputInvokeEvent(pWidget,pEvent,onHandler,pHandlerUser,&tOwner);
		if ( iRet < 0 ) {
			return iRet;
		}
		if ( (iRet & XUI_EVENT_DISPATCH_STOP) != 0 ) {
			pEvent->iFlags |= XUI_EVENT_DISPATCH_STOP;
		}
	}
	return XUI_OK;
}

static int __xuiInputEventIsKeyboardTargetMessage(int iType)
{
	return (iType == XUI_EVENT_KEY_DOWN) ||
	       (iType == XUI_EVENT_KEY_UP) ||
	       (iType == XUI_EVENT_TEXT) ||
	       (iType == XUI_EVENT_IME_COMPOSITION);
}

static int __xuiInputDispatchPath(const xui_event_t* pSourceEvent, xui_widget* pPath, int iCount, int* pFlags)
{
	xui_event_t tEvent;
	int i;
	int iRet;

	tEvent = *pSourceEvent;
	tEvent.iSize = sizeof(tEvent);
	tEvent.pCurrentTarget = NULL;
	if ( __xuiInputEventIsKeyboardTargetMessage(tEvent.iType) ) {
		tEvent.iPhase = XUI_EVENT_PHASE_TARGET;
		iRet = __xuiInputDispatchToWidget(pPath[0], &tEvent);
		if ( pFlags != NULL ) *pFlags = tEvent.iFlags;
		if ( (iRet != XUI_OK) || ((tEvent.iFlags & XUI_EVENT_DISPATCH_STOP) != 0) ) {
			return iRet;
		}
		for ( i = 1; i < iCount; i++ ) {
			tEvent.iPhase = XUI_EVENT_PHASE_BUBBLE;
			iRet = __xuiInputDispatchToWidget(pPath[i], &tEvent);
			if ( pFlags != NULL ) *pFlags = tEvent.iFlags;
			if ( (iRet != XUI_OK) || ((tEvent.iFlags & XUI_EVENT_DISPATCH_STOP) != 0) ) {
				return iRet;
			}
		}
		if ( pFlags != NULL ) *pFlags = tEvent.iFlags;
		return XUI_OK;
	}
	for ( i = iCount - 1; i > 0; i-- ) {
		tEvent.iPhase = XUI_EVENT_PHASE_CAPTURE;
		iRet = __xuiInputDispatchToWidget(pPath[i], &tEvent);
		if ( pFlags != NULL ) *pFlags = tEvent.iFlags;
		if ( (iRet != XUI_OK) || ((tEvent.iFlags & XUI_EVENT_DISPATCH_STOP) != 0) ) {
			return iRet;
		}
	}
	tEvent.iPhase = XUI_EVENT_PHASE_TARGET;
	iRet = __xuiInputDispatchToWidget(pPath[0], &tEvent);
	if ( pFlags != NULL ) *pFlags = tEvent.iFlags;
	if ( (iRet != XUI_OK) || ((tEvent.iFlags & XUI_EVENT_DISPATCH_STOP) != 0) ) {
		return iRet;
	}
	for ( i = 1; i < iCount; i++ ) {
		tEvent.iPhase = XUI_EVENT_PHASE_BUBBLE;
		iRet = __xuiInputDispatchToWidget(pPath[i], &tEvent);
		if ( pFlags != NULL ) *pFlags = tEvent.iFlags;
		if ( (iRet != XUI_OK) || ((tEvent.iFlags & XUI_EVENT_DISPATCH_STOP) != 0) ) {
			return iRet;
		}
	}
	if ( pFlags != NULL ) *pFlags = tEvent.iFlags;
	return XUI_OK;
}

xui_widget xuiInternalInputFocusParent(xui_widget pWidget)
{
	if ( !xuiInternalWidgetIsValid(pWidget) ) return NULL;
	return pWidget->pOverlayOwner != NULL ? pWidget->pOverlayOwner : pWidget->pParent;
}

int xuiInternalInputFocusContains(xui_widget pRoot, xui_widget pWidget)
{
	xui_widget pSlow = pWidget;
	xui_widget pFast = pWidget;

	for ( ; pWidget != NULL; pWidget = xuiInternalInputFocusParent(pWidget) ) {
		if ( pWidget == pRoot ) return 1;
		pSlow = xuiInternalInputFocusParent(pSlow);
		pFast = xuiInternalInputFocusParent(xuiInternalInputFocusParent(pFast));
		if ( pSlow != NULL && pSlow == pFast ) return 0;
	}
	return 0;
}

xui_widget xuiInternalInputModalRoot(xui_context pContext)
{
	xui_widget pScan;
	xui_widget pModal = NULL;

	if ( !xuiInternalContextIsValid(pContext) || pContext->pOverlayRoot == NULL ) return NULL;
	/* Popup shells are overlay siblings; use the same layer/z/stable order as painting. */
	for ( pScan = pContext->pOverlayRoot->pFirstChild; pScan != NULL; pScan = pScan->pNextSibling ) {
		if ( !pScan->bModalFocus || !xuiWidgetGetEffectiveVisible(pScan) ) continue;
		if ( pModal == NULL || pScan->tLayout.iLayer > pModal->tLayout.iLayer ||
			(pScan->tLayout.iLayer == pModal->tLayout.iLayer &&
			 pScan->tLayout.iZIndex >= pModal->tLayout.iZIndex) ) pModal = pScan;
	}
	return pModal;
}

int xuiInternalInputFocusAllowed(xui_context pContext, xui_widget pWidget)
{
	xui_widget pScan;
	xui_widget pSlow = pWidget;
	xui_widget pFast = pWidget;
	xui_widget pModal;

	if ( !xuiInternalContextIsValid(pContext) || pContext->bDestroyPending || pContext->bDestroying ||
		!xuiInternalWidgetIsValid(pWidget) || pWidget->pContext != pContext ||
		!xuiWidgetGetEffectiveFocusable(pWidget) ) return 0;
	for ( pScan = pWidget; pScan != NULL; pScan = xuiInternalInputFocusParent(pScan) ) {
		if ( !xuiWidgetGetEffectiveVisible(pScan) || !xuiWidgetGetEffectiveEnabled(pScan) ||
			pScan->bInteractionCancelling ) return 0;
		pSlow = xuiInternalInputFocusParent(pSlow);
		pFast = xuiInternalInputFocusParent(xuiInternalInputFocusParent(pFast));
		if ( pSlow != NULL && pSlow == pFast ) return 0;
	}
	pModal = xuiInternalInputModalRoot(pContext);
	return pModal == NULL || xuiInternalInputFocusContains(pModal, pWidget);
}

static int __xuiInputFocusableForTab(xui_widget pWidget)
{
	return (pWidget != NULL) &&
	       pWidget->bTabStop &&
	       xuiInternalInputFocusAllowed(pWidget->pContext, pWidget);
}

static xui_widget __xuiInputFocusScopeRoot(xui_context pContext)
{
	xui_widget pScan;
	xui_widget pModal = xuiInternalInputModalRoot(pContext);

	if ( pContext->pFocusWidget != NULL &&
		(pModal == NULL || xuiInternalInputFocusContains(pModal, pContext->pFocusWidget)) ) {
		for ( pScan = pContext->pFocusWidget; pScan != NULL; pScan = pScan->pParent ) {
			if ( pScan->bFocusScope ) {
				return pScan;
			}
		}
	}
	if ( pModal != NULL ) return pModal;
	return (pContext->pRoot != NULL) ? pContext->pRoot : pContext->pOverlayRoot;
}

static int __xuiInputFocusListReserve(xui_input_focus_item_t** ppItems, int* pCapacity, int iCount)
{
	xui_input_focus_item_t* pItems;
	int iCapacity;

	if ( iCount <= *pCapacity ) {
		return XUI_OK;
	}
	iCapacity = (*pCapacity > 0) ? (*pCapacity * 2) : 16;
	if ( iCapacity < iCount ) {
		iCapacity = iCount;
	}
	if ( *ppItems == NULL ) {
		pItems = (xui_input_focus_item_t*)xrtMalloc(sizeof(*pItems) * (size_t)iCapacity);
		if ( pItems == NULL ) {
			return XUI_ERROR_OUT_OF_MEMORY;
		}
	} else {
		pItems = (xui_input_focus_item_t*)xrtRealloc(*ppItems, sizeof(*pItems) * (size_t)iCapacity);
		if ( pItems == NULL ) {
			return XUI_ERROR_OUT_OF_MEMORY;
		}
	}
	*ppItems = pItems;
	*pCapacity = iCapacity;
	return XUI_OK;
}

static int __xuiInputCollectFocusItems(xui_widget pWidget, xui_input_focus_item_t** ppItems, int* pCount, int* pCapacity, int* pOrder)
{
	xui_widget pChild;
	xui_input_focus_item_t* pItem;
	int iRet;

	if ( pWidget == NULL ) {
		return XUI_OK;
	}
	if ( !pWidget->bVisible || !pWidget->bEnabled ) return XUI_OK;
	if ( __xuiInputFocusableForTab(pWidget) ) {
		iRet = __xuiInputFocusListReserve(ppItems, pCapacity, *pCount + 1);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
		pItem = &(*ppItems)[(*pCount)++];
		pItem->pWidget = pWidget;
		pItem->iOrder = *pOrder;
		pItem->iTabIndex = pWidget->iTabIndex;
	}
	(*pOrder)++;
	for ( pChild = pWidget->pFirstChild; pChild != NULL; pChild = pChild->pNextSibling ) {
		iRet = __xuiInputCollectFocusItems(pChild, ppItems, pCount, pCapacity, pOrder);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
	}
	return XUI_OK;
}

static int __xuiInputFocusItemAfter(const xui_input_focus_item_t* pA, const xui_input_focus_item_t* pB)
{
	int iATab;
	int iBTab;

	iATab = (pA->iTabIndex > 0) ? pA->iTabIndex : 0x7fffffff;
	iBTab = (pB->iTabIndex > 0) ? pB->iTabIndex : 0x7fffffff;
	if ( iATab != iBTab ) {
		return iATab > iBTab;
	}
	return pA->iOrder > pB->iOrder;
}

static void __xuiInputSortFocusItems(xui_input_focus_item_t* pItems, int iCount)
{
	xui_input_focus_item_t tItem;
	int i;
	int j;

	for ( i = 1; i < iCount; i++ ) {
		tItem = pItems[i];
		j = i - 1;
		while ( (j >= 0) && __xuiInputFocusItemAfter(&pItems[j], &tItem) ) {
			pItems[j + 1] = pItems[j];
			j--;
		}
		pItems[j + 1] = tItem;
	}
}

static xui_widget __xuiInputFocusNextInScope(xui_context pContext, int iForward)
{
	xui_input_focus_item_t* pItems;
	xui_widget pScope;
	xui_widget pResult;
	int iCapacity;
	int iCount;
	int iOrder;
	int i;
	int iCurrent;
	int iRet;

	pScope = __xuiInputFocusScopeRoot(pContext);
	if ( pScope == NULL ) {
		return NULL;
	}
	pItems = NULL;
	iCapacity = 0;
	iCount = 0;
	iOrder = 0;
	iRet = __xuiInputCollectFocusItems(pScope, &pItems, &iCount, &iCapacity, &iOrder);
	if ( iRet != XUI_OK ) {
		if ( pItems != NULL ) {
			xrtFree(pItems);
		}
		return NULL;
	}
	if ( iCount <= 0 ) {
		xrtFree(pItems);
		if ( xuiInternalInputModalRoot(pContext) != NULL &&
			xuiInternalInputFocusAllowed(pContext, pScope) ) return pScope;
		return NULL;
	}
	__xuiInputSortFocusItems(pItems, iCount);
	iCurrent = -1;
	for ( i = 0; i < iCount; i++ ) {
		if ( pItems[i].pWidget == pContext->pFocusWidget ) {
			iCurrent = i;
			break;
		}
	}
	if ( iCurrent < 0 ) {
		pResult = iForward ? pItems[0].pWidget : pItems[iCount - 1].pWidget;
	} else if ( iForward ) {
		pResult = pItems[(iCurrent + 1) % iCount].pWidget;
	} else {
		pResult = pItems[(iCurrent + iCount - 1) % iCount].pWidget;
	}
	xrtFree(pItems);
	return pResult;
}

static int __xuiInputWidgetWantsDrag(xui_widget pWidget)
{
	return (pWidget != NULL) && pWidget->bDragEnabled &&
		xuiWidgetGetEffectiveVisible(pWidget) && xuiWidgetGetEffectiveEnabled(pWidget);
}

static float __xuiInputDistanceSquared(float fX0, float fY0, float fX1, float fY1)
{
	float fDX;
	float fDY;

	fDX = fX1 - fX0;
	fDY = fY1 - fY0;
	return (fDX * fDX) + (fDY * fDY);
}

void xuiInternalContextPressCancel(xui_context pContext)
{
	if ( pContext == NULL ) {
		return;
	}
	pContext->bContextPressActive = 0;
	pContext->bContextPressMoved = 0;
	pContext->bContextPressFired = 0;
	pContext->fContextPressTime = 0.0f;
	pContext->pContextPressWidget = NULL;
}

static void __xuiInputCancelCapturedClick(xui_context pContext, int iButton)
{
	xui_pointer_state_t* pState = pContext->pInputPointerState;
	if ( pState == NULL ) return;
	for ( int i = 0; i < XUI_INPUT_BUTTON_COUNT; i++ ) {
		int iPressButton = __xuiInputIndexButton(i);
		if ( pState->arrPresses[i].pWidget == NULL || (iButton != 0 && iButton != iPressButton) ) continue;
		pState->arrPresses[i].bCanceled = true;
		if ( iPressButton == XUI_POINTER_BUTTON_LEFT ) xuiInternalContextPressCancel(pContext);
	}
}

static void __xuiInputContextPressBegin(xui_context pContext, xui_widget pWidget)
{
	if ( pContext == NULL ) {
		return;
	}
	pContext->bContextPressActive = (pWidget != NULL) ? 1 : 0;
	pContext->bContextPressMoved = 0;
	pContext->bContextPressFired = 0;
	pContext->fContextPressTime = 0.0f;
	pContext->fContextPressStartX = pContext->fPointerX;
	pContext->fContextPressStartY = pContext->fPointerY;
	pContext->fContextPressLastX = pContext->fPointerX;
	pContext->fContextPressLastY = pContext->fPointerY;
	pContext->pContextPressWidget = pWidget;
}

static void __xuiInputContextPressMove(xui_context pContext)
{
	float fDistance;

	if ( (pContext == NULL) || (pContext->bContextPressActive == 0) ) {
		return;
	}
	pContext->fContextPressLastX = pContext->fPointerX;
	pContext->fContextPressLastY = pContext->fPointerY;
	if ( pContext->bContextPressFired != 0 ) {
		return;
	}
	fDistance = __xuiInputDistanceSquared(pContext->fContextPressStartX, pContext->fContextPressStartY, pContext->fPointerX, pContext->fPointerY);
	if ( fDistance > (XUI_INPUT_CONTEXT_PRESS_DISTANCE * XUI_INPUT_CONTEXT_PRESS_DISTANCE) ) {
		pContext->bContextPressMoved = 1;
	}
}

static int __xuiInputContextPressUpdateCurrent(xui_context pContext, float fDelta)
{
	xui_event_t tEvent;
	xui_widget pTarget;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( fDelta != fDelta ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( fDelta < 0.0f ) {
		fDelta = 0.0f;
	}
	if ( (pContext->bContextPressActive == 0) ||
	     (pContext->bContextPressMoved != 0) ||
	     (pContext->bContextPressFired != 0) ) {
		return XUI_OK;
	}
	pTarget = pContext->pContextPressWidget;
	if ( (pTarget == NULL) ||
	     !xuiInternalWidgetIsValid(pTarget) ||
	     (pTarget->pContext != pContext) ||
	     !xuiWidgetGetEffectiveVisible(pTarget) ||
	     !xuiWidgetGetEffectiveEnabled(pTarget) ) {
		xuiInternalContextPressCancel(pContext);
		return XUI_OK;
	}
	pContext->fContextPressTime += fDelta;
	if ( pContext->fContextPressTime < XUI_INPUT_CONTEXT_PRESS_SECONDS ) {
		return XUI_OK;
	}
	pContext->bContextPressFired = 1;
	__xuiInputInitEvent(&tEvent, XUI_EVENT_CONTEXT_MENU, pTarget, NULL, pContext);
	tEvent.fX = pContext->fContextPressLastX;
	tEvent.fY = pContext->fContextPressLastY;
	tEvent.iButton = XUI_POINTER_BUTTON_LEFT;
	return xuiDispatchEvent(pContext, &tEvent);
}

int xuiInternalContextPressUpdate(xui_context pContext, float fDelta)
{
	xui_pointer_state_t* pState;
	int i;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( fDelta != fDelta ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	for ( i = 0; i < XUI_POINTER_MAX; i++ ) {
		pState = &pContext->arrPointerStates[i];
		if ( !pState->bAllocated || (pState->bContextPressActive == 0) ) {
			continue;
		}
		__xuiInputPointerStateLoad(pContext, pState);
		iRet = __xuiInputContextPressUpdateCurrent(pContext, fDelta);
		__xuiInputPointerStateStore(pContext, pState);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
	}
	return XUI_OK;
}

static void __xuiInputRetireDrag(xui_context pContext)
{
	pContext->pDragWidget = NULL;
	pContext->bDragActive = 0;
	pContext->iDragButton = 0;
}

static int __xuiInputDragCancel(xui_context pContext)
{
	xui_widget pDragWidget = pContext->pDragWidget;
	xui_pointer_state_t* pState = pContext->pInputPointerState;
	xui_event_t tCancel;
	int bActive = pContext->bDragActive;

	if ( pDragWidget == NULL ) return XUI_OK;
	if ( bActive ) __xuiInputInitPointerEvent(&tCancel, pContext, XUI_EVENT_DRAG_CANCEL,
		pDragWidget, NULL, pContext->iDragButton);
	__xuiInputRetireDrag(pContext);
	if ( !bActive ) return XUI_OK;
	/* DRAG_LEAVE can reload this pointer or start another gesture. Retire and
	 * publish the outgoing one first, and don't rebuild its event afterward. */
	__xuiInputPointerStateStore(pContext, pState);
	xuiInternalDragTransferCancel(pContext);
	if ( xuiInternalContextDestroyPending(pContext) ) return XUI_OK;
	(void)__xuiInputRestoreEventPointer(pContext, pState, &tCancel);
	return xuiInternalWidgetIsValid(pDragWidget) ? __xuiInputPushEvent(pContext, &tCancel) : XUI_OK;
}

static int __xuiInputSubtreeContains(xui_widget pRoot, xui_widget pWidget)
{
	xui_widget pScan;

	if ( pRoot == NULL || pWidget == NULL ) return 0;
	for ( pScan = pWidget; pScan != NULL; pScan = pScan->pParent ) {
		if ( pScan == pRoot ) return 1;
	}
	return 0;
}

void xuiInternalInputForgetSubtreePresses(xui_pointer_state_t* pState, xui_widget pWidget)
{
	for ( int i = 0; i < XUI_INPUT_BUTTON_COUNT; i++ ) {
		xui_pointer_press_state_t* pPress = &pState->arrPresses[i];
		if ( __xuiInputSubtreeContains(pWidget, pPress->pWidget) ) {
			pPress->pWidget->iInputState &= ~XUI_WIDGET_STATE_ACTIVE;
			pPress->pWidget = NULL;
		}
		if ( __xuiInputSubtreeContains(pWidget, pPress->pLastClickWidget) ) pPress->pLastClickWidget = NULL;
	}
	__xuiInputUpdatePrimaryButton(pState);
}

static int __xuiInputDispatchCancelNow(xui_context pContext, xui_pointer_state_t* pState,
	int iType, xui_widget pTarget, int iButton)
{
	xui_event_t tEvent;
	int iRet;

	if ( !xuiInternalWidgetIsValid(pTarget) ) return XUI_OK;
	if ( pState != NULL ) __xuiInputPointerStateStore(pContext, pState);
	__xuiInputInitEvent(&tEvent, iType, pTarget, NULL, pContext);
	tEvent.iButton = iButton;
	iRet = xuiDispatchEvent(pContext, &tEvent);
	if ( pState != NULL && !xuiInternalContextDestroyPending(pContext) ) {
		__xuiInputPointerStateLoad(pContext, pState);
	}
	return iRet;
}

static void __xuiInputCancelRememberError(int* pResult, int iRet)
{
	if ( pResult != NULL && *pResult == XUI_OK && iRet != XUI_OK ) *pResult = iRet;
}

int xuiInternalInputCancelFocusSubtree(xui_context pContext, xui_widget pWidget, int bDestroy)
{
	xui_widget pFocus;
	xui_event_t tEvent;
	int iRet;
	int iResult;

	if ( !xuiInternalContextIsValid(pContext) || !xuiInternalWidgetIsValid(pWidget) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pFocus = pContext->pFocusWidget;
	if ( !__xuiInputSubtreeContains(pWidget, pFocus) ) return XUI_OK;
	iResult = XUI_OK;
	pContext->pFocusWidget = NULL;
	pContext->bImeCompositionActive = 0;
	xuiInternalAccessibilityQueue(pFocus, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	iRet = __xuiInputSetWidgetFlag(pFocus, XUI_WIDGET_STATE_FOCUS, 0);
	__xuiInputCancelRememberError(&iResult, iRet);
	xuiInternalCaretBlinkReset(pContext);
	__xuiInputInitEvent(&tEvent, XUI_EVENT_BLUR, pFocus, NULL, pContext);
	if ( bDestroy ) tEvent.iFlags |= XUI_INTERNAL_EVENT_BLUR_DESTROY;
	iRet = xuiDispatchEvent(pContext, &tEvent);
	__xuiInputCancelRememberError(&iResult, iRet);
	/* Blur handlers may already have installed and started another editor's IME. */
	if ( xuiInternalContextDestroyPending(pContext) || pContext->pFocusWidget != NULL ) return iResult;
	iRet = xuiInternalInputSyncIme(pContext);
	__xuiInputCancelRememberError(&iResult, iRet);
	return iResult;
}

int xuiInternalInputCancelSubtree(xui_context pContext, xui_widget pWidget, int bDestroy)
{
	xui_pointer_state_t* pRestoreState;
	xui_pointer_state_t* pState;
	xui_widget pTarget;
	uint64_t iRestorePointerId;
	int iRestorePointerType;
	int iButton;
	int bDragActive;
	int iRet;
	int iResult;
	int i;

	if ( !xuiInternalContextIsValid(pContext) || !xuiInternalWidgetIsValid(pWidget) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRestorePointerId = pContext->iInputPointerId;
	iRestorePointerType = pContext->iInputPointerType;
	iResult = XUI_OK;
	if ( pContext->onPopupSubtreeUnavailable != NULL ) {
		pContext->onPopupSubtreeUnavailable(pContext, pWidget);
		if ( xuiInternalContextDestroyPending(pContext) ) return XUI_OK;
	}
	for ( i = 0; i < XUI_POINTER_MAX; i++ ) {
		pState = &pContext->arrPointerStates[i];
		if ( !pState->bAllocated ) continue;
		__xuiInputPointerStateLoad(pContext, pState);
		if ( __xuiInputSubtreeContains(pWidget, pContext->pDragWidget) ) {
			pTarget = pContext->pDragWidget;
			iButton = pContext->iDragButton;
			bDragActive = pContext->bDragActive;
			__xuiInputRetireDrag(pContext);
			__xuiInputPointerStateStore(pContext, pState);
			if ( bDragActive ) {
				xuiInternalDragTransferCancel(pContext);
				if ( xuiInternalContextDestroyPending(pContext) ) return iResult;
				iRet = __xuiInputDispatchCancelNow(pContext, pState,
					XUI_EVENT_DRAG_CANCEL, pTarget, iButton);
				__xuiInputCancelRememberError(&iResult, iRet);
				if ( xuiInternalContextDestroyPending(pContext) ) return iResult;
			}
		}
		if ( __xuiInputSubtreeContains(pWidget, pContext->pPointerCaptureWidget) ) {
			pTarget = pContext->pPointerCaptureWidget;
			pContext->pPointerCaptureWidget = NULL;
			__xuiInputCancelCapturedClick(pContext, pState->iCaptureButton);
			pState->iCaptureButton = 0;
			iRet = __xuiInputDispatchCancelNow(pContext, pState,
				XUI_EVENT_POINTER_CAPTURE_LOST, pTarget, 0);
			__xuiInputCancelRememberError(&iResult, iRet);
			if ( xuiInternalContextDestroyPending(pContext) ) return iResult;
		}
		if ( __xuiInputSubtreeContains(pWidget, pContext->pHoverWidget) ) {
			pTarget = pContext->pHoverWidget;
			pContext->pHoverWidget = NULL;
			iRet = __xuiInputSetWidgetFlag(pTarget, XUI_WIDGET_STATE_HOVER, 0);
			__xuiInputCancelRememberError(&iResult, iRet);
			iRet = __xuiInputDispatchCancelNow(pContext, pState,
				XUI_EVENT_POINTER_LEAVE, pTarget, 0);
			__xuiInputCancelRememberError(&iResult, iRet);
			if ( xuiInternalContextDestroyPending(pContext) ) return iResult;
		}
		for ( int j = 0; j < XUI_INPUT_BUTTON_COUNT; j++ ) {
			xui_pointer_press_state_t* pPress = &pState->arrPresses[j];
			if ( __xuiInputSubtreeContains(pWidget, pPress->pWidget) ) {
				iRet = __xuiInputSetPressWidget(pContext, pState, pPress, NULL);
				__xuiInputCancelRememberError(&iResult, iRet);
			}
			if ( __xuiInputSubtreeContains(pWidget, pPress->pLastClickWidget) ) pPress->pLastClickWidget = NULL;
		}
		if ( __xuiInputSubtreeContains(pWidget, pContext->pContextPressWidget) ) {
			xuiInternalContextPressCancel(pContext);
		}
		__xuiInputPointerStateStore(pContext, pState);
	}

	iRet = xuiInternalInputCancelFocusSubtree(pContext, pWidget, bDestroy);
	__xuiInputCancelRememberError(&iResult, iRet);
	if ( xuiInternalContextDestroyPending(pContext) ) return iResult;

	pRestoreState = __xuiInputPointerStateFind(pContext, iRestorePointerId,
		iRestorePointerType, 0);
	if ( pRestoreState != NULL ) __xuiInputPointerStateLoad(pContext, pRestoreState);
	return iResult;
}

static int __xuiInputDragMove(xui_context pContext, xui_widget pRelated)
{
	int iRet;

	if ( pContext->pDragWidget == NULL ) {
		return XUI_OK;
	}
	if ( !pContext->bDragActive ) {
		int iDX = pContext->fPointerX - pContext->fDragStartX;
		int iDY = pContext->fPointerY - pContext->fDragStartY;
		if ( iDX < 0 ) iDX = -iDX;
		if ( iDY < 0 ) iDY = -iDY;
		if ( (iDX < pContext->tInteractionPolicy.iDragWidth) &&
		     (iDY < pContext->tInteractionPolicy.iDragHeight) ) {
			return XUI_OK;
		}
		pContext->bDragActive = 1;
		iRet = __xuiInputPushPointerEvent(pContext, XUI_EVENT_DRAG_BEGIN, pContext->pDragWidget, pRelated, pContext->iDragButton, 0.0f, 0.0f);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
	}
	iRet = __xuiInputPushPointerEvent(pContext, XUI_EVENT_DRAG_MOVE, pContext->pDragWidget, pRelated, pContext->iDragButton, 0.0f, 0.0f);
	if ( iRet != XUI_OK ) return iRet;
	return xuiInternalDragTransferMove(pContext, pContext->fPointerX,
		pContext->fPointerY, pContext->iInputModifiers);
}

static int __xuiInputDragEnd(xui_context pContext, xui_widget pRelated, xui_pointer_press_state_t* pPress)
{
	xui_widget pDragWidget = pContext->pDragWidget;
	xui_pointer_state_t* pState = pContext->pInputPointerState;
	uint64_t iSession = pContext->iDragSessionId;
	xui_event_t tEnd;
	int fStartX = pContext->fDragStartX;
	int fStartY = pContext->fDragStartY;
	int iRet;
	int bSamePointer;

	__xuiInputInitPointerEvent(&tEnd, pContext, XUI_EVENT_DRAG_END, pDragWidget, pRelated, pContext->iDragButton);
	pPress->iClickCount = 0;
	/* DROP can publish fresh input for this or another pointer. Never finish
	 * the old gesture by clearing state after that callback. */
	__xuiInputRetireDrag(pContext);
	__xuiInputPointerStateStore(pContext, pState);
	iRet = xuiInternalDragTransferDrop(pContext, tEnd.fX, tEnd.fY, tEnd.iModifiers);
	if ( xuiInternalContextDestroyPending(pContext) ) return iRet;
	bSamePointer = __xuiInputRestoreEventPointer(pContext, pState, &tEnd);
	if ( iRet != XUI_OK ) {
		/* An unchanged failed transfer can still be retried. A new gesture or
		 * transfer created by the callback takes precedence. */
		if ( bSamePointer && pContext->pDragWidget == NULL && pContext->iPointerButtons == tEnd.iButtons &&
		     pContext->bTransferActive && pContext->iDragSessionId == iSession &&
		     xuiInternalWidgetIsValid(pDragWidget) && xuiWidgetGetEffectiveVisible(pDragWidget) &&
		     xuiWidgetGetEffectiveEnabled(pDragWidget) ) {
			pContext->pDragWidget = pDragWidget;
			pContext->iDragButton = tEnd.iButton;
			pContext->bDragActive = 1;
			pContext->fDragStartX = fStartX;
			pContext->fDragStartY = fStartY;
		}
		return iRet;
	}
	if ( !xuiInternalWidgetIsValid(pDragWidget) ) return XUI_OK;
	if ( tEnd.pRelated != NULL && !xuiInternalWidgetIsValid(tEnd.pRelated) ) tEnd.pRelated = NULL;
	return __xuiInputPushEvent(pContext, &tEnd);
}

static int __xuiInputClickWithinBounds(xui_context pContext, const xui_pointer_press_state_t* pPress,
	xui_widget pWidget, double fNow)
{
	int iDX;
	int iDY;

	if ( pPress->pLastClickWidget != pWidget ||
	     fNow - pPress->fLastClickTime > pContext->tInteractionPolicy.fDoubleClickSeconds ) {
		return 0;
	}
	iDX = pContext->fPointerX - pPress->iLastClickX;
	iDY = pContext->fPointerY - pPress->iLastClickY;
	if ( iDX < 0 ) iDX = -iDX;
	if ( iDY < 0 ) iDY = -iDY;
	return (iDX <= pContext->tInteractionPolicy.iDoubleClickWidth) &&
		(iDY <= pContext->tInteractionPolicy.iDoubleClickHeight);
}

static void __xuiInputClickMoveUpdate(xui_context pContext, xui_pointer_press_state_t* pPress)
{
	int iDX;
	int iDY;

	if ( pPress->bCanceled || pPress->pWidget == NULL ) {
		return;
	}
	iDX = pContext->fPointerX - pPress->iStartX;
	iDY = pContext->fPointerY - pPress->iStartY;
	if ( iDX < 0 ) iDX = -iDX;
	if ( iDY < 0 ) iDY = -iDY;
	if ( (iDX >= pContext->tInteractionPolicy.iDragWidth) ||
	     (iDY >= pContext->tInteractionPolicy.iDragHeight) ) {
		pPress->bCanceled = true;
	}
}

static int __xuiInputHandleClickEvents(xui_context pContext, xui_pointer_press_state_t* pPress,
	xui_widget pWidget, int iButton)
{
	int iRet;

	iRet = __xuiInputPushPointerEvent(pContext, XUI_EVENT_POINTER_CLICK, pWidget, NULL, iButton, 0.0f, 0.0f);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	pPress->pLastClickWidget = pWidget;
	pPress->iLastClickX = pContext->fPointerX;
	pPress->iLastClickY = pContext->fPointerY;
	pPress->fLastClickTime = xrtTimer();
	if ( iButton == XUI_POINTER_BUTTON_RIGHT ) {
		return __xuiInputPushPointerEvent(pContext, XUI_EVENT_CONTEXT_MENU, pWidget, NULL, iButton, 0.0f, 0.0f);
	}
	return XUI_OK;
}

static int __xuiInputPointerMoveCurrent(xui_context pContext, int fX, int fY, uint32_t iButtons)
{
	xui_widget pHitWidget;
	xui_widget pTargetWidget;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = __xuiInputSetPointer(pContext, fX, fY, iButtons);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	if ( pContext->pInputPointerState->iPrimaryButton != 0 ) {
		for ( int i = 0; i < XUI_INPUT_BUTTON_COUNT; i++ ) {
			__xuiInputClickMoveUpdate(pContext, &pContext->pInputPointerState->arrPresses[i]);
		}
	}
	if ( pContext->bContextPressActive != 0 ) {
		__xuiInputContextPressMove(pContext);
	}
	pHitWidget = xuiHitTest(pContext, fX, fY, XUI_WIDGET_HIT_DEFAULT);
	iRet = __xuiInputSetHoverWidget(pContext, pHitWidget);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	iRet = xuiInternalTooltipPointerMove(pContext, pHitWidget);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	if ( pContext->pPointerCaptureWidget != NULL ) {
		pTargetWidget = pContext->pPointerCaptureWidget;
	} else {
		pTargetWidget = xuiGetActiveWidget(pContext);
		if ( pTargetWidget == NULL ) pTargetWidget = pHitWidget;
	}
	if ( pTargetWidget == NULL ) {
		return XUI_OK;
	}
	iRet = __xuiInputDragMove(pContext, pHitWidget);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	return __xuiInputPushPointerEvent(pContext, XUI_EVENT_POINTER_MOVE, pTargetWidget, pHitWidget, 0, 0.0f, 0.0f);
}

static int __xuiInputPointerCanChangeFocus(xui_context pContext)
{
	xui_pointer_state_t* pState;
	int i;

	if ( pContext == NULL ) {
		return 0;
	}
	if ( pContext->iInputPointerType != XUI_POINTER_TYPE_TOUCH ) {
		return 1;
	}
	for ( i = 0; i < XUI_POINTER_MAX; i++ ) {
		pState = &pContext->arrPointerStates[i];
		if ( !pState->bAllocated || !pState->bDown || (pState->iPointerType != XUI_POINTER_TYPE_TOUCH) ) {
			continue;
		}
		if ( pState->iPointerId != pContext->iInputPointerId ) {
			return 0;
		}
	}
	return 1;
}

static int __xuiInputPointerDownCurrent(xui_context pContext, int fX, int fY, int iButton, uint32_t iButtons)
{
	xui_pointer_state_t* pState = pContext->pInputPointerState;
	xui_pointer_press_state_t* pPress = __xuiInputButtonPress(pState, iButton);
	xui_widget pHitWidget;
	xui_widget pFocusWidget;
	int iRet;

	if ( pPress == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iButtons |= (uint32_t)iButton;
	iRet = __xuiInputSetPointer(pContext, fX, fY, iButtons);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	pHitWidget = xuiHitTest(pContext, fX, fY, XUI_WIDGET_HIT_DEFAULT);
	#if XUI_ENABLE_POPUP
	iRet = xuiInternalPopupPrepareOwnerPress(pContext, pHitWidget, (float)fX, (float)fY);
	if ( iRet != XUI_OK || xuiInternalContextDestroyPending(pContext) ) return iRet;
	pHitWidget = xuiHitTest(pContext, fX, fY, XUI_WIDGET_HIT_DEFAULT);
	#endif
	iRet = __xuiInputSetHoverWidget(pContext, pHitWidget);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	xuiInternalTooltipCancel(pContext);
	iRet = __xuiInputSetPressWidget(pContext, pState, pPress, pHitWidget);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	pPress->iStartX = fX;
	pPress->iStartY = fY;
	pPress->bCanceled = false;
	if ( pContext->pDragWidget == NULL && __xuiInputWidgetWantsDrag(pHitWidget) ) {
		pContext->pDragWidget = pHitWidget;
		pContext->bDragActive = 0;
		pContext->iDragButton = iButton;
		pContext->fDragStartX = fX;
		pContext->fDragStartY = fY;
	}
	if ( __xuiInputPointerCanChangeFocus(pContext) &&
	     (!pHitWidget || !(pHitWidget->pType->iFlags & XUI_INTERNAL_WIDGET_TYPE_PRESERVE_POINTER_FOCUS))
#if XUI_ENABLE_POPUP
	     && !xuiInternalPopupBlocksDismissFocus(pHitWidget, (float)fX, (float)fY)
#endif
	     ) {
		pFocusWidget = __xuiInputFindFocusable(pHitWidget);
		__xuiInputPointerStateStore(pContext, pState);
		iRet = __xuiInputSetFocusWidget(pContext, pFocusWidget, XUI_INTERNAL_EVENT_FOCUS_POINTER);
		if ( iRet != XUI_OK || xuiInternalContextDestroyPending(pContext) ) return iRet;
		__xuiInputPointerStateLoad(pContext, pState);
	}
	if ( pHitWidget == NULL || pPress->pWidget != pHitWidget ) {
		pPress->pLastClickWidget = NULL;
		if ( iButton == XUI_POINTER_BUTTON_LEFT ) xuiInternalContextPressCancel(pContext);
		return XUI_OK;
	}
	if ( __xuiInputClickWithinBounds(pContext, pPress, pHitWidget, xrtTimer()) && pPress->iClickCount < 3 ) {
		pPress->iClickCount++;
	} else {
		pPress->iClickCount = 1;
	}
	pPress->pLastClickWidget = NULL;
	if ( iButton == XUI_POINTER_BUTTON_LEFT ) {
		__xuiInputContextPressBegin(pContext, pHitWidget);
	}
	iRet = __xuiInputPushPointerEvent(pContext, XUI_EVENT_POINTER_DOWN, pHitWidget, NULL, iButton, 0.0f, 0.0f);
	if ( iRet == XUI_OK && pPress->iClickCount == 2 ) {
		iRet = __xuiInputPushPointerEvent(pContext, XUI_EVENT_POINTER_DOUBLE_CLICK, pHitWidget, NULL, iButton, 0.0f, 0.0f);
	}
	return iRet;
}

static int __xuiInputPointerUpCurrent(xui_context pContext, int fX, int fY, int iButton, uint32_t iButtons)
{
	xui_pointer_state_t* pState = pContext->pInputPointerState;
	xui_pointer_press_state_t* pPress = __xuiInputButtonPress(pState, iButton);
	xui_widget pHitWidget;
	xui_widget pTargetWidget;
	int bClick;
	int bEndDrag;
	int iRet;
	int iResult = XUI_OK;

	if ( pPress == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iButtons &= ~((uint32_t)iButton);
	iRet = __xuiInputSetPointer(pContext, fX, fY, iButtons);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	pHitWidget = xuiHitTest(pContext, fX, fY, XUI_WIDGET_HIT_DEFAULT);
	iRet = __xuiInputSetHoverWidget(pContext, pHitWidget);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	xuiInternalTooltipCancel(pContext);
	if ( pContext->pPointerCaptureWidget != NULL ) {
		pTargetWidget = pContext->pPointerCaptureWidget;
	} else {
		pTargetWidget = pPress->pWidget != NULL ? pPress->pWidget : pHitWidget;
	}
	__xuiInputClickMoveUpdate(pContext, pPress);
	bEndDrag = pContext->iDragButton == iButton && pContext->bDragActive && pContext->pDragWidget != NULL;
	bClick = pHitWidget != NULL && pPress->pWidget == pHitWidget && !pPress->bCanceled &&
	         !bEndDrag &&
	         !(iButton == XUI_POINTER_BUTTON_LEFT && pContext->bContextPressFired);
	if ( pTargetWidget != NULL ) {
		xui_event_t tUp;
		__xuiInputInitPointerEvent(&tUp, pContext, XUI_EVENT_POINTER_UP, pTargetWidget, pHitWidget, iButton);
		if ( bClick ) tUp.iFlags |= XUI_INTERNAL_EVENT_POINTER_CLICK_PENDING;
		iResult = __xuiInputPushEvent(pContext, &tUp);
	}
	iRet = __xuiInputSetPressWidget(pContext, pState, pPress, NULL);
	__xuiInputCancelRememberError(&iResult, iRet);
	if ( iButton == XUI_POINTER_BUTTON_LEFT ) {
		xuiInternalContextPressCancel(pContext);
	}
	if ( bEndDrag ) {
		iRet = __xuiInputDragEnd(pContext, pHitWidget, pPress);
		__xuiInputCancelRememberError(&iResult, iRet);
		return iResult;
	}
	if ( pContext->iDragButton == iButton ) __xuiInputRetireDrag(pContext);
	if ( iResult == XUI_OK && bClick ) {
		return __xuiInputHandleClickEvents(pContext, pPress, pHitWidget, iButton);
	}
	pPress->iClickCount = 0;
	return iResult;
}

static int __xuiInputPointerWheelCurrent(xui_context pContext, int fX, int fY, float fWheelX, float fWheelY, uint32_t iButtons)
{
	xui_widget pHitWidget;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ||
	     !__xuiInputFloatValid(fWheelX) ||
	     !__xuiInputFloatValid(fWheelY) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = __xuiInputSetPointer(pContext, fX, fY, iButtons);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	xuiInternalContextPressCancel(pContext);
	if ( (pContext->iInputModifiers & XUI_MOD_SHIFT) != 0u ) {
		float fSwap = fWheelX;
		fWheelX = fWheelY;
		fWheelY = fSwap;
	}
	pHitWidget = xuiHitTest(pContext, fX, fY, XUI_WIDGET_HIT_DEFAULT);
	#if XUI_ENABLE_POPUP
	iRet = xuiInternalPopupPrepareOwnerPress(pContext, pHitWidget, (float)fX, (float)fY);
	if ( iRet != XUI_OK || xuiInternalContextDestroyPending(pContext) ) return iRet;
	pHitWidget = xuiHitTest(pContext, fX, fY, XUI_WIDGET_HIT_DEFAULT);
	#endif
	iRet = __xuiInputSetHoverWidget(pContext, pHitWidget);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	xuiInternalTooltipCancel(pContext);
	return __xuiInputPushPointerEvent(pContext, XUI_EVENT_POINTER_WHEEL,
		(pContext->pPointerCaptureWidget != NULL) ? pContext->pPointerCaptureWidget : pHitWidget,
		pHitWidget, 0, fWheelX, fWheelY);
}

static int __xuiInputPointerLeaveCurrent(xui_context pContext)
{
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = __xuiInputDragCancel(pContext);
	if ( iRet != XUI_OK || xuiInternalContextDestroyPending(pContext) ) {
		return iRet;
	}
	xuiInternalTooltipCancel(pContext);
	xuiInternalContextPressCancel(pContext);
	return __xuiInputSetHoverWidget(pContext, NULL);
}

static int __xuiInputPointerMoveExOperation(xui_context pContext, uint64_t iPointerId, int iPointerType, int iX, int iY, uint32_t iButtons)
{
	xui_pointer_state_t* pState;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState = __xuiInputPointerStateFind(pContext, iPointerId, iPointerType, 1);
	if ( pState == NULL ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	__xuiInputPointerStateLoad(pContext, pState);
	iRet = __xuiInputPointerMoveCurrent(pContext, iX, iY, iButtons);
	__xuiInputPointerStateStore(pContext, pState);
	return iRet;
}

XUI_API int xuiInputPointerMoveEx(xui_context pContext, uint64_t iPointerId, int iPointerType, int iX, int iY, uint32_t iButtons)
{
	int iRet;
	xuiInternalOperationEnter(pContext);
	iRet = __xuiInputPointerMoveExOperation(pContext, iPointerId, iPointerType, iX, iY, iButtons);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

static int __xuiInputPointerDownExOperation(xui_context pContext, uint64_t iPointerId, int iPointerType, int iX, int iY, int iButton, uint32_t iButtons)
{
	xui_pointer_state_t* pState;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	xuiInternalCaretBlinkReset(pContext);
	pState = __xuiInputPointerStateFind(pContext, iPointerId, iPointerType, 1);
	if ( pState == NULL ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	__xuiInputPointerStateLoad(pContext, pState);
	iRet = __xuiInputPointerDownCurrent(pContext, iX, iY, iButton, iButtons);
	__xuiInputPointerStateStore(pContext, pState);
	return iRet;
}

XUI_API int xuiInputPointerDownEx(xui_context pContext, uint64_t iPointerId, int iPointerType, int iX, int iY, int iButton, uint32_t iButtons)
{
	int iRet;
	xuiInternalOperationEnter(pContext);
	iRet = __xuiInputPointerDownExOperation(pContext, iPointerId, iPointerType, iX, iY, iButton, iButtons);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

static int __xuiInputPointerUpExOperation(xui_context pContext, uint64_t iPointerId, int iPointerType, int iX, int iY, int iButton, uint32_t iButtons)
{
	xui_pointer_state_t* pState;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState = __xuiInputPointerStateFind(pContext, iPointerId, iPointerType, 1);
	if ( pState == NULL ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	__xuiInputPointerStateLoad(pContext, pState);
	iRet = __xuiInputPointerUpCurrent(pContext, iX, iY, iButton, iButtons);
	if ( xuiInternalContextDestroyPending(pContext) || pState != pContext->pInputPointerState ||
	     pState->iPointerId != __xuiInputPointerIdNormalize(iPointerId, iPointerType) ||
	     pState->iPointerType != __xuiInputPointerTypeNormalize(iPointerType) ) return iRet;
	if ( iRet == XUI_OK && pState->iPointerType != XUI_POINTER_TYPE_MOUSE && pContext->iPointerButtons == 0u ) {
		iRet = __xuiInputSetHoverWidget(pContext, NULL);
	}
	__xuiInputPointerStateStore(pContext, pState);
	return iRet;
}

XUI_API int xuiInputPointerUpEx(xui_context pContext, uint64_t iPointerId, int iPointerType, int iX, int iY, int iButton, uint32_t iButtons)
{
	int iRet;
	xuiInternalOperationEnter(pContext);
	iRet = __xuiInputPointerUpExOperation(pContext, iPointerId, iPointerType, iX, iY, iButton, iButtons);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

static int __xuiInputPointerWheelExOperation(xui_context pContext, uint64_t iPointerId, int iPointerType, int iX, int iY, float fWheelX, float fWheelY, uint32_t iButtons)
{
	xui_pointer_state_t* pState;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState = __xuiInputPointerStateFind(pContext, iPointerId, iPointerType, 1);
	if ( pState == NULL ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	__xuiInputPointerStateLoad(pContext, pState);
	iRet = __xuiInputPointerWheelCurrent(pContext, iX, iY, fWheelX, fWheelY, iButtons);
	__xuiInputPointerStateStore(pContext, pState);
	return iRet;
}

XUI_API int xuiInputPointerWheelEx(xui_context pContext, uint64_t iPointerId, int iPointerType, int iX, int iY, float fWheelX, float fWheelY, uint32_t iButtons)
{
	int iRet;
	xuiInternalOperationEnter(pContext);
	iRet = __xuiInputPointerWheelExOperation(pContext, iPointerId, iPointerType, iX, iY, fWheelX, fWheelY, iButtons);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

static void __xuiInputDiscardPendingPress(xui_context pContext, const xui_pointer_state_t* pState)
{
	uint32_t iButtons = pState->iPointerButtons;
	int i;
	for ( i = 0; i < XUI_INPUT_BUTTON_COUNT; i++ ) {
		if ( pState->arrPresses[i].pWidget != NULL ) iButtons |= (uint32_t)__xuiInputIndexButton(i);
	}

	/* An earlier release ends the search for that button, preserving completed presses. */
	for ( i = pContext->iEventCount; i > pContext->iEventRead && iButtons != 0; ) {
		xui_event_t* pEvent = &pContext->pEvents[--i];
		if ( pEvent->iPointerId != pState->iPointerId || pEvent->iPointerType != pState->iPointerType ) {
			continue;
		}
		switch ( pEvent->iType ) {
		case XUI_EVENT_POINTER_UP:
			iButtons &= ~(uint32_t)pEvent->iButton;
			break;
		case XUI_EVENT_POINTER_DOWN:
		case XUI_EVENT_POINTER_DOUBLE_CLICK:
		case XUI_EVENT_DRAG_BEGIN:
		case XUI_EVENT_DRAG_MOVE:
			if ( (iButtons & (uint32_t)pEvent->iButton) != 0 ) pEvent->iType = XUI_EVENT_NONE;
			break;
		case XUI_EVENT_POINTER_MOVE:
			if ( (iButtons & pEvent->iButtons) != 0 ) pEvent->iType = XUI_EVENT_NONE;
			break;
		default:
			break;
		}
	}
}

static int __xuiInputPointerCancelExOperation(xui_context pContext, uint64_t iPointerId, int iPointerType)
{
	xui_pointer_state_t* pState;
	int iRet;
	int iResult;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState = __xuiInputPointerStateFind(pContext, iPointerId, iPointerType, 0);
	if ( pState == NULL ) {
		return XUI_OK;
	}
	__xuiInputDiscardPendingPress(pContext, pState);
	__xuiInputPointerStateLoad(pContext, pState);
	iResult = xuiSetPointerCaptureEx(pContext, pContext->iInputPointerId, pContext->iInputPointerType, NULL);
	if ( xuiInternalContextDestroyPending(pContext) ) return iResult;
	iRet = __xuiInputDragCancel(pContext);
	__xuiInputCancelRememberError(&iResult, iRet);
	if ( xuiInternalContextDestroyPending(pContext) ) return iResult;
	for ( int i = 0; i < XUI_INPUT_BUTTON_COUNT; i++ ) {
		xui_pointer_press_state_t* pPress = &pState->arrPresses[i];
		if ( pPress->pWidget != NULL || (pContext->iPointerButtons & (uint32_t)__xuiInputIndexButton(i)) != 0 ) {
			pPress->pLastClickWidget = NULL;
			pPress->iClickCount = 0;
		}
		iRet = __xuiInputSetPressWidget(pContext, pState, pPress, NULL);
		__xuiInputCancelRememberError(&iResult, iRet);
	}
	iRet = __xuiInputSetHoverWidget(pContext, NULL);
	__xuiInputCancelRememberError(&iResult, iRet);
	xuiInternalContextPressCancel(pContext);
	pContext->iPointerButtons = 0;
	__xuiInputPointerStateStore(pContext, pState);
	pState->bDown = 0;
	return iResult;
}

XUI_API int xuiInputPointerCancelEx(xui_context pContext, uint64_t iPointerId, int iPointerType)
{
	int iRet;
	xuiInternalOperationEnter(pContext);
	iRet = __xuiInputPointerCancelExOperation(pContext, iPointerId, iPointerType);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

static int __xuiInputCancelAllPointersOperation(xui_context pContext)
{
	uint64_t iPointerId;
	int iPointerType;
	int iRet;
	int i;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	for ( i = 0; i < XUI_POINTER_MAX; i++ ) {
		if ( !pContext->arrPointerStates[i].bAllocated ) {
			continue;
		}
		iPointerId = pContext->arrPointerStates[i].iPointerId;
		iPointerType = pContext->arrPointerStates[i].iPointerType;
		iRet = xuiInputPointerCancelEx(pContext, iPointerId, iPointerType);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
	}
	return xuiInputSetModifiers(pContext, 0u);
}

XUI_API int xuiInputCancelAllPointers(xui_context pContext)
{
	int iRet;
	xuiInternalOperationEnter(pContext);
	iRet = __xuiInputCancelAllPointersOperation(pContext);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiInputPointerMove(xui_context pContext, int iX, int iY, uint32_t iButtons)
{
	return xuiInputPointerMoveEx(pContext, XUI_POINTER_ID_MOUSE, XUI_POINTER_TYPE_MOUSE, iX, iY, iButtons);
}

XUI_API int xuiInputPointerDown(xui_context pContext, int iX, int iY, int iButton, uint32_t iButtons)
{
	return xuiInputPointerDownEx(pContext, XUI_POINTER_ID_MOUSE, XUI_POINTER_TYPE_MOUSE, iX, iY, iButton, iButtons);
}

XUI_API int xuiInputPointerUp(xui_context pContext, int iX, int iY, int iButton, uint32_t iButtons)
{
	return xuiInputPointerUpEx(pContext, XUI_POINTER_ID_MOUSE, XUI_POINTER_TYPE_MOUSE, iX, iY, iButton, iButtons);
}

XUI_API int xuiInputPointerWheel(xui_context pContext, int iX, int iY, float fWheelX, float fWheelY, uint32_t iButtons)
{
	return xuiInputPointerWheelEx(pContext, XUI_POINTER_ID_MOUSE, XUI_POINTER_TYPE_MOUSE, iX, iY, fWheelX, fWheelY, iButtons);
}

static int __xuiInputPointerLeaveOperation(xui_context pContext)
{
	xui_pointer_state_t* pState;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState = __xuiInputPointerStateFind(pContext, XUI_POINTER_ID_MOUSE, XUI_POINTER_TYPE_MOUSE, 1);
	if ( pState == NULL ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	__xuiInputPointerStateLoad(pContext, pState);
	iRet = __xuiInputPointerLeaveCurrent(pContext);
	__xuiInputPointerStateStore(pContext, pState);
	return iRet;
}

XUI_API int xuiInputPointerLeave(xui_context pContext)
{
	int iRet;
	xuiInternalOperationEnter(pContext);
	iRet = __xuiInputPointerLeaveOperation(pContext);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiInputSetModifiers(xui_context pContext, uint32_t iModifiers)
{
	if ( !xuiInternalContextIsValid(pContext) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pContext->iInputModifiers = __xuiInputNormalizeModifiers(iModifiers);
	return XUI_OK;
}

XUI_API uint32_t xuiInputGetModifiers(xui_context pContext)
{
	return xuiInternalContextIsValid(pContext) ? pContext->iInputModifiers : 0u;
}

static int __xuiInputHotkeyMatches(const xui_hotkey_t* pHotkey, int iKey, uint32_t iModifiers)
{
	return (pHotkey != NULL) &&
	       (pHotkey->pWidget != NULL) &&
	       (pHotkey->iKey == iKey) &&
	       (pHotkey->iModifiers == iModifiers);
}

/*
 * Hotkeys are part of the synchronous key routing contract: handlers must be
 * able to consume a key before it reaches the focused control. Do not queue
 * this event, otherwise its result is only known on a later frame.
 */
static int __xuiInputDispatchHotkeyEvent(xui_context pContext, const xui_hotkey_t* pHotkey, int* pFlags)
{
	xui_event_t tEvent;
	int iRet;

	__xuiInputInitEvent(&tEvent, (pHotkey->sCommand != NULL) ? XUI_EVENT_COMMAND : XUI_EVENT_HOTKEY, pHotkey->pWidget, NULL, pContext);
	tEvent.iKey = pHotkey->iKey;
	tEvent.iModifiers = pHotkey->iModifiers;
	tEvent.iCommand = pHotkey->iCommand;
	tEvent.pData = pHotkey->pData;
	if ( pHotkey->sCommand != NULL ) {
		tEvent.iTextSize = __xuiInputTextCopy(tEvent.sText, (int)sizeof(tEvent.sText), pHotkey->sCommand, -1);
		tEvent.sCommand = tEvent.sText;
	}
	if ( pHotkey->onEvent != NULL ) {
		iRet = pHotkey->onEvent(pHotkey->pWidget, &tEvent, pHotkey->pUser);
        if(iRet>=0 && xrtGetError())return XUI_ERROR_CALLBACK_FAILED;
		if ( iRet < 0 ) {
			return iRet;
		}
		if ( (iRet & XUI_EVENT_DISPATCH_STOP) != 0 ) {
			if ( pFlags != NULL ) *pFlags |= XUI_EVENT_DISPATCH_STOP;
			return XUI_OK;
		}
	}
	if(xuiInternalContextDestroyPending(pContext) || !xuiInternalWidgetIsValid(pHotkey->pWidget))return XUI_OK;
    return __xuiInputDispatchEventWithFlags(pContext, &tEvent, pFlags);
}

static int __xuiInputInvokeAction(xui_widget pWidget, int bDefault)
{
	xui_widget pScan;

	for ( pScan = pWidget; pScan != NULL; pScan = pScan->pParent ) {
		if ( bDefault ) {
			if ( pScan->onDefaultAction != NULL ) {
				int result=xuiInternalInvokeDefaultAction(pScan);
				return result==XUI_OK ? 1 : result;
			}
		} else if ( pScan->onCancelAction != NULL ) {
			int result=xuiInternalInvokeCancelAction(pScan);
			return result==XUI_OK ? 1 : result;
		}
	}
	return 0;
}

static int __xuiInputDispatchFocusKeyTarget(xui_context pContext, xui_widget pTarget,
	int iKey, uint32_t iModifiers, int bRepeat, int* pFlags)
{
	xui_event_t tEvent;
	int iRet;

	if ( pTarget == NULL ) {
		if ( pFlags != NULL ) *pFlags = 0;
		return XUI_OK;
	}
	__xuiInputInitEvent(&tEvent, XUI_EVENT_KEY_DOWN, pTarget, NULL, pContext);
	tEvent.iKey = iKey;
	tEvent.iModifiers = iModifiers;
	if ( bRepeat ) tEvent.iFlags |= XUI_INTERNAL_EVENT_KEY_REPEAT;
	tEvent.iPhase = XUI_EVENT_PHASE_TARGET;
	iRet = __xuiInputDispatchToWidget(pTarget, &tEvent);
	if ( pFlags != NULL ) *pFlags = tEvent.iFlags;
	if ( iRet != XUI_OK ) return iRet;
	return XUI_OK;
}

static int __xuiInputDispatchFocusKeyBubble(xui_context pContext, xui_widget pTarget, xui_widget pModal,
	int iKey, uint32_t iModifiers, int bRepeat, int* pFlags)
{
	xui_event_t tEvent;
	xui_widget pWidget;
	xui_widget pNext;
	int bMenuShortcut = 0;
	int iRet;

	if ( pTarget == NULL ) {
		if ( pFlags != NULL ) *pFlags = 0;
		return XUI_OK;
	}
	__xuiInputInitEvent(&tEvent, XUI_EVENT_KEY_DOWN, pTarget, NULL, pContext);
	tEvent.iKey = iKey;
	tEvent.iModifiers = iModifiers;
	if ( bRepeat ) tEvent.iFlags |= XUI_INTERNAL_EVENT_KEY_REPEAT;
#if XUI_ENABLE_MENU
	/* The menu owns ordinary input. Only unhandled shortcuts follow its overlay
	 * ownership, after the focused menu and registered hotkeys have had a turn. */
	bMenuShortcut = ((iModifiers & (XUI_MOD_CTRL | XUI_MOD_ALT | XUI_MOD_SUPER)) != 0u ||
		(iKey >= XUI_KEY_F1 && iKey <= XUI_KEY_F25) ||
		((iModifiers & XUI_MOD_SHIFT) != 0u && (iKey == XUI_KEY_INSERT || iKey == XUI_KEY_DELETE))) &&
		xuiMenuIsOpen(pTarget);
#endif
	for ( pWidget = pTarget->pParent; pWidget != NULL; pWidget = pNext ) {
		if ( xuiInternalContextDestroyPending(pContext) || pTarget != pContext->pFocusWidget ||
			!xuiInternalInputFocusAllowed(pContext, pTarget) ) break;
		if ( bMenuShortcut ) pNext = xuiInternalInputFocusParent(pWidget);
		tEvent.iPhase = XUI_EVENT_PHASE_BUBBLE;
		iRet = __xuiInputDispatchToWidget(pWidget, &tEvent);
		if ( pFlags != NULL ) *pFlags = tEvent.iFlags;
		if ( (iRet != XUI_OK) || ((tEvent.iFlags & XUI_EVENT_DISPATCH_STOP) != 0) ) {
			return iRet;
		}
		if ( bMenuShortcut && (pWidget == pModal || pNext != xuiInternalInputFocusParent(pWidget)) ) break;
		if ( !bMenuShortcut ) pNext = pWidget->pParent;
	}
	if ( pFlags != NULL ) *pFlags = tEvent.iFlags;
	return XUI_OK;
}

static int __xuiInputDispatchHotkeysEx(xui_context context,int key,uint32_t modifiers,uint32_t* output)
{
    int count=0;
    for(int i=0;i<context->iHotkeyCount;++i)
        if(__xuiInputHotkeyMatches(&context->pHotkeys[i],key,modifiers))++count;
    if(!count)return XUI_OK;
    xui_call_scope_t scope={0};int result=xuiCallScopeBegin(context,&scope);
    if(result!=XUI_OK)return result;
    xui_hotkey_t local[8]={0};xui_hotkey_t* snapshot=local;
    if(count>(int)(sizeof(local)/sizeof(local[0]))){
        snapshot=xrtCalloc((size_t)count,sizeof(*snapshot));
        if(!snapshot){result=XUI_ERROR_OUT_OF_MEMORY;goto cleanup;}
    }
    xrtownershipscope mutation={0};
    if(!xrtOwnershipMutationBegin(&mutation)){result=XUI_ERROR_INVALID_STATE;goto cleanup;}
    int selected=0;
    for(int i=0;i<context->iHotkeyCount;++i){
        if(!__xuiInputHotkeyMatches(&context->pHotkeys[i],key,modifiers))continue;
        snapshot[selected]=context->pHotkeys[i];snapshot[selected].sCommand=NULL;
        result=xuiInternalCallbackRecordRetain(snapshot[selected].pOwned);
        if(result!=XUI_OK){snapshot[selected].pOwned=NULL;break;}
        if(context->pHotkeys[i].sCommand){
            snapshot[selected].sCommand=__xuiInputStringDuplicate(context->pHotkeys[i].sCommand);
            if(!snapshot[selected].sCommand){result=XUI_ERROR_OUT_OF_MEMORY;break;}
        }
        ++selected;
    }
    if(!xrtOwnershipScopeEnd(&mutation))abort();
    if(result!=XUI_OK)goto cleanup;
    for(int i=0;i<count;++i){
        if(xuiInternalContextDestroyPending(context))break;
        if(!xuiInternalWidgetIsValid(snapshot[i].pWidget))continue;
        int flags=0;result=__xuiInputDispatchHotkeyEvent(context,&snapshot[i],&flags);
        if(result!=XUI_OK)break;
        if(output){*output|=XUI_INPUT_RESULT_HOTKEY;if(flags&XUI_EVENT_DISPATCH_STOP)*output|=XUI_INPUT_RESULT_CONSUMED;}
        if(flags&XUI_EVENT_DISPATCH_STOP)break;
    }
cleanup: {
    xerror* first=xrtTakeError();if(result==XUI_OK && first)result=XUI_ERROR_CALLBACK_FAILED;
    xuiInternalCallScopeRecordOutcome(&scope,result,first);
    if(snapshot){
        for(int i=0;i<count;++i){
            xrtFree(snapshot[i].sCommand);
            int next=xuiInternalCallbackRecordRelease(context,snapshot[i].pOwned,result,first);
            xuiInternalContextCleanupOutcome(context,next,&result,&first);
        }
        if(snapshot!=local)xrtFree(snapshot);
    }
    result=xuiInternalCallScopeEndOutcome(&scope,result,&first);
    xrtSetErrorTake(first);return result;
}
}

static int __xuiInputKeyDownExOperation(xui_context pContext, int iKey, uint32_t iModifiers,
	int bRepeat, uint32_t* pResult)
{
	xui_event_t tEvent;
	int iFlags;
	xui_widget pOldFocus;
	xui_widget pKeyTarget;
	xui_widget pModal;
	int iRet;
	uint32_t iHotkeyResult;

	if ( pResult != NULL ) {
		*pResult = 0u;
	}
	if ( !xuiInternalContextIsValid(pContext) || (iKey < 0) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	xuiInternalCaretBlinkReset(pContext);
	iModifiers = __xuiInputNormalizeModifiers(iModifiers);
	pContext->iInputModifiers = iModifiers;
	pModal = xuiInternalInputModalRoot(pContext);
	if ( pModal != NULL && !xuiInternalInputFocusAllowed(pContext, pContext->pFocusWidget) &&
		(iKey != XUI_KEY_TAB || (iModifiers & XUI_MOD_CTRL) != 0u) ) {
		/* Tab chooses its own first/last candidate; other keys need a safe modal target. */
		if ( xuiInternalInputFocusAllowed(pContext, pModal) ) (void)xuiSetFocusWidget(pContext, pModal);
		if ( xuiInternalContextDestroyPending(pContext) ) return XUI_OK;
	}
	pKeyTarget = pContext->pFocusWidget;
	if ( !xuiInternalInputFocusAllowed(pContext, pKeyTarget) ) pKeyTarget = NULL;
	/* Focus target first. A focused editor can reserve any key for itself. */
	iFlags = 0;
	iRet = __xuiInputDispatchFocusKeyTarget(pContext, pKeyTarget, iKey, iModifiers, bRepeat, &iFlags);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	if ( (iFlags & XUI_EVENT_DISPATCH_STOP) != 0 ) {
		if ( pResult != NULL ) *pResult |= XUI_INPUT_RESULT_CONSUMED;
		return XUI_OK;
	}
	if ( xuiInternalContextDestroyPending(pContext) || xuiInternalInputModalRoot(pContext) != pModal ) return XUI_OK;
	/* Global hotkeys run between the target and the ancestor bubble route. */
	iHotkeyResult = 0u;
	iRet = __xuiInputDispatchHotkeysEx(pContext, iKey, iModifiers, &iHotkeyResult);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	if ( pResult != NULL ) *pResult |= iHotkeyResult;
	if ( (iHotkeyResult & XUI_INPUT_RESULT_CONSUMED) != 0u ) return XUI_OK;
	if ( xuiInternalContextDestroyPending(pContext) || xuiInternalInputModalRoot(pContext) != pModal ) return XUI_OK;
	if ( pKeyTarget != pContext->pFocusWidget ||
		!xuiInternalInputFocusAllowed(pContext, pKeyTarget) ) pKeyTarget = NULL;
	iFlags = 0;
	iRet = __xuiInputDispatchFocusKeyBubble(pContext, pKeyTarget, pModal, iKey, iModifiers, bRepeat, &iFlags);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	if ( (iFlags & XUI_EVENT_DISPATCH_STOP) != 0 ) {
		if ( pResult != NULL ) {
			*pResult |= XUI_INPUT_RESULT_CONSUMED;
		}
		return XUI_OK;
	}
	if ( xuiInternalContextDestroyPending(pContext) || xuiInternalInputModalRoot(pContext) != pModal ) return XUI_OK;
	if ( (iKey == XUI_KEY_TAB) && ((iModifiers & XUI_MOD_CTRL) == 0u) ) {
		pOldFocus = pContext->pFocusWidget;
		iRet = xuiFocusNext(pContext, ((iModifiers & XUI_MOD_SHIFT) == 0));
		if ( iRet != XUI_OK ) {
			return iRet;
		}
		if ( pResult != NULL ) {
			*pResult |= XUI_INPUT_RESULT_CONSUMED;
			if ( pOldFocus != pContext->pFocusWidget ) {
				*pResult |= XUI_INPUT_RESULT_FOCUS_CHANGED;
			}
		}
		return XUI_OK;
	} else if ( iKey == XUI_KEY_ENTER ) {
		iRet=__xuiInputInvokeAction(pContext->pFocusWidget,1);
		if(iRet<0)return iRet;
		if ( iRet ) {
			if ( pResult != NULL ) {
				*pResult |= XUI_INPUT_RESULT_CONSUMED;
			}
			return XUI_OK;
		}
	} else if ( iKey == XUI_KEY_ESCAPE ) {
		iRet=__xuiInputInvokeAction(pContext->pFocusWidget,0);
		if(iRet<0)return iRet;
		if ( iRet ) {
			if ( pResult != NULL ) {
				*pResult |= XUI_INPUT_RESULT_CONSUMED;
			}
			return XUI_OK;
		}
	} else if ( iKey == XUI_KEY_CONTEXT_MENU || (iKey == XUI_KEY_F10 && iModifiers == XUI_MOD_SHIFT) ) {
		/* Preserve the physical key for handlers, but give the menu event one keyboard identity. */
		if ( !bRepeat && pKeyTarget == pContext->pFocusWidget && xuiInternalInputFocusAllowed(pContext, pKeyTarget) ) {
			xui_rect_t tAnchor = xuiWidgetGetWorldRect(pKeyTarget);
			__xuiInputInitEvent(&tEvent, XUI_EVENT_CONTEXT_MENU, pKeyTarget, NULL, pContext);
			tEvent.iKey = XUI_KEY_CONTEXT_MENU;
			tEvent.iModifiers = iModifiers;
			tEvent.fX = tAnchor.fX;
			tEvent.fY = tAnchor.fY + tAnchor.fH;
			iRet = __xuiInputDispatchEventWithFlags(pContext, &tEvent, &iFlags);
			if ( iRet != XUI_OK ) return iRet;
		}
		if ( pResult != NULL ) {
			*pResult |= XUI_INPUT_RESULT_CONSUMED;
		}
		return XUI_OK;
	}
	return XUI_OK;
}

int xuiInternalInputNativeKeyDown(xui_context pContext, int iKey, uint32_t iModifiers,
	int bRepeat, uint32_t* pResult)
{
	int iRet;
	xuiInternalOperationEnter(pContext);
	iRet = __xuiInputKeyDownExOperation(pContext, iKey, iModifiers, bRepeat, pResult);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiInputKeyDownEx(xui_context pContext, int iKey, uint32_t iModifiers, uint32_t* pResult)
{
	return xuiInternalInputNativeKeyDown(pContext, iKey, iModifiers, 0, pResult);
}

XUI_API int xuiInputKeyDown(xui_context pContext, int iKey, uint32_t iModifiers)
{
	return xuiInputKeyDownEx(pContext, iKey, iModifiers, NULL);
}

static int __xuiInputKeyUpExOperation(xui_context pContext, int iKey, uint32_t iModifiers, uint32_t* pResult)
{
	xui_event_t tEvent;
	int iFlags;
	int iRet;

	if ( pResult != NULL ) {
		*pResult = 0u;
	}
	if ( !xuiInternalContextIsValid(pContext) || (iKey < 0) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iModifiers = __xuiInputNormalizeModifiers(iModifiers);
	pContext->iInputModifiers = iModifiers;
	__xuiInputInitEvent(&tEvent, XUI_EVENT_KEY_UP, pContext->pFocusWidget, NULL, pContext);
	tEvent.iKey = iKey;
	tEvent.iModifiers = iModifiers;
	iFlags = 0;
	iRet = __xuiInputDispatchEventWithFlags(pContext, &tEvent, &iFlags);
	if ( iRet != XUI_OK ) return iRet;
	if ( (iFlags & XUI_EVENT_DISPATCH_STOP) != 0 && pResult != NULL ) {
		*pResult |= XUI_INPUT_RESULT_CONSUMED;
	}
	return XUI_OK;
}

XUI_API int xuiInputKeyUpEx(xui_context pContext, int iKey, uint32_t iModifiers, uint32_t* pResult)
{
	int iRet;
	xuiInternalOperationEnter(pContext);
	iRet = __xuiInputKeyUpExOperation(pContext, iKey, iModifiers, pResult);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiInputKeyUp(xui_context pContext, int iKey, uint32_t iModifiers)
{
	return xuiInputKeyUpEx(pContext, iKey, iModifiers, NULL);
}

static int __xuiInputTextExOperation(xui_context pContext, uint32_t iCodepoint, uint32_t* pResult)
{
	xui_event_t tEvent;
	int iFlags;
	int iRet;

	if ( pResult != NULL ) {
		*pResult = 0u;
	}
	if ( !xuiInternalContextIsValid(pContext) || !__xuiInputCodepointValid(iCodepoint) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	xuiInternalCaretBlinkReset(pContext);
	__xuiInputInitEvent(&tEvent, XUI_EVENT_TEXT, pContext->pFocusWidget, NULL, pContext);
	tEvent.iCodepoint = iCodepoint;
	iFlags = 0;
	iRet = __xuiInputDispatchEventWithFlags(pContext, &tEvent, &iFlags);
	if ( iRet != XUI_OK ) return iRet;
	if ( (iFlags & XUI_EVENT_DISPATCH_STOP) != 0 && pResult != NULL ) {
		*pResult |= XUI_INPUT_RESULT_CONSUMED;
	}
	return XUI_OK;
}

XUI_API int xuiInputTextEx(xui_context pContext, uint32_t iCodepoint, uint32_t* pResult)
{
	int iRet;
	xuiInternalOperationEnter(pContext);
	iRet = __xuiInputTextExOperation(pContext, iCodepoint, pResult);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiInputText(xui_context pContext, uint32_t iCodepoint)
{
	return xuiInputTextEx(pContext, iCodepoint, NULL);
}

static int __xuiInputWidgetImeEnabled(xui_widget pWidget)
{
	if ( (pWidget == NULL) || !xuiWidgetGetEffectiveVisible(pWidget) ||
	     !xuiWidgetGetEffectiveEnabled(pWidget) ) {
		return 0;
	}
	return (pWidget->iImeMode == XUI_IME_ENABLED) ||
	       ((pWidget->iImeMode == XUI_IME_AUTO) && pWidget->bFocusable);
}

static int __xuiInputImeCompositionPush(xui_context pContext, const xui_ime_composition_t* pComposition,
	int iLegacyStart, int iLegacyLength, uint32_t iRangeFlags)
{
	xui_event_t tEvent;
	xui_widget pTarget;
	const char* sText;
	int iTextSize;

	if ( !xuiInternalContextIsValid(pContext) ||
	     (pComposition == NULL) ||
	     (pComposition->iSize < sizeof(*pComposition)) ||
	     (pComposition->sText == NULL) ||
	     (pComposition->iTextSize < -1) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	sText = pComposition->sText;
	iTextSize = pComposition->iTextSize;
	if ( iTextSize < 0 ) iTextSize = (int)strlen(sText);
	if ( pComposition->iCursor < 0 || pComposition->iCursor > iTextSize ||
	     pComposition->iSelectionStart < 0 || pComposition->iSelectionStart > iTextSize ||
	     pComposition->iSelectionEnd < pComposition->iSelectionStart ||
	     pComposition->iSelectionEnd > iTextSize ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pComposition->bReplacementRange &&
	     (pComposition->iReplacementStart < 0 ||
	      pComposition->iReplacementEnd < pComposition->iReplacementStart) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( iTextSize >= (int)sizeof(tEvent.sText) ) return XUI_ERROR_BUFFER_TOO_SMALL;
	pTarget = pContext->pFocusWidget;
	if ( !__xuiInputWidgetImeEnabled(pTarget) ) {
		if ( !pComposition->bActive ) pContext->bImeCompositionActive = 0;
		return XUI_OK;
	}
	__xuiInputInitEvent(&tEvent, XUI_EVENT_IME_COMPOSITION, pTarget, NULL, pContext);
	tEvent.iFlags |= iRangeFlags;
	tEvent.iTextSize = __xuiInputTextCopy(tEvent.sText, (int)sizeof(tEvent.sText), sText, iTextSize);
	tEvent.iCompositionStart = iLegacyStart;
	tEvent.iCompositionLength = iLegacyLength;
	tEvent.bCompositionActive = pComposition->bActive != 0;
	tEvent.iCompositionCursor = pComposition->iCursor;
	tEvent.iCompositionSelectionStart = pComposition->iSelectionStart;
	tEvent.iCompositionSelectionEnd = pComposition->iSelectionEnd;
	tEvent.bCompositionReplacementRange = pComposition->bReplacementRange != 0;
	tEvent.iCompositionReplacementStart = pComposition->iReplacementStart;
	tEvent.iCompositionReplacementEnd = pComposition->iReplacementEnd;
	tEvent.iCompositionAttribute = pComposition->iAttribute;
	{
		int iRet = __xuiInputPushEvent(pContext, &tEvent);
		if ( iRet == XUI_OK ) {
			pContext->bImeCompositionActive = pComposition->bActive != 0;
		}
		return iRet;
	}
}

XUI_API int xuiInputImeCompositionEx(xui_context pContext, const xui_ime_composition_t* pComposition)
{
	int iTextSize;
	int iLegacyLength;

	if ( pComposition == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iTextSize = pComposition->iTextSize;
	if ( iTextSize < 0 && pComposition->sText != NULL ) iTextSize = (int)strlen(pComposition->sText);
	iLegacyLength = pComposition->bActive ? ((iTextSize > 0) ? iTextSize : 1) : 0;
	return __xuiInputImeCompositionPush(pContext, pComposition,
		pComposition->iSelectionStart, iLegacyLength, 0u);
}

int xuiInternalInputImeEditTextComposition(xui_context pContext,
    const xui_ime_composition_t* pComposition)
{
    int bytes, legacy_length;
    if (!pComposition) return XUI_ERROR_INVALID_ARGUMENT;
    bytes = pComposition->iTextSize;
    if (bytes < 0 && pComposition->sText) bytes = (int)strlen(pComposition->sText);
    legacy_length = pComposition->bActive ? (bytes > 0 ? bytes : 1) : 0;
    return __xuiInputImeCompositionPush(pContext, pComposition,
        pComposition->iSelectionStart, legacy_length, XUI_INTERNAL_IME_EDIT_TEXT_RANGE);
}

XUI_API int xuiInputImeComposition(xui_context pContext, const char* sText, int iTextSize, int iCompositionStart, int iCompositionLength)
{
	xui_ime_composition_t tComposition;

	if ( sText == NULL || iTextSize < -1 || iCompositionStart < 0 || iCompositionLength < 0 ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( iTextSize < 0 ) iTextSize = (int)strlen(sText);
	memset(&tComposition, 0, sizeof(tComposition));
	tComposition.iSize = sizeof(tComposition);
	tComposition.sText = sText;
	tComposition.iTextSize = iTextSize;
	tComposition.bActive = iCompositionLength > 0;
	tComposition.iCursor = iTextSize;
	tComposition.iSelectionStart = iCompositionStart;
	tComposition.iSelectionEnd = iCompositionStart;
	if ( tComposition.iSelectionStart > iTextSize ) tComposition.iSelectionStart = iTextSize;
	tComposition.iSelectionEnd = tComposition.iSelectionStart;
	return __xuiInputImeCompositionPush(pContext, &tComposition,
		iCompositionStart, iCompositionLength, 0u);
}

XUI_API int xuiInputViewport(xui_context pContext, int fWidth, int fHeight)
{
	xui_event_t tEvent;
	int fOldWidth;
	int fOldHeight;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ||
	     (fWidth <= 0) || (fHeight <= 0) ||
	     (fWidth > XUI_CONTEXT_MAX_VIEWPORT) || (fHeight > XUI_CONTEXT_MAX_VIEWPORT) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	fOldWidth = pContext->fViewportWidth;
	fOldHeight = pContext->fViewportHeight;
	iRet = xuiSetViewportSize(pContext, fWidth, fHeight);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	if ( (fOldWidth == fWidth) && (fOldHeight == fHeight) ) {
		return XUI_OK;
	}
	__xuiInputInitEvent(&tEvent, XUI_EVENT_VIEWPORT, NULL, NULL, pContext);
	tEvent.fX = fWidth;
	tEvent.fY = fHeight;
	return __xuiInputPushEvent(pContext, &tEvent);
}

XUI_API int xuiInputDpi(xui_context pContext, float fDpiScale)
{
	xui_event_t tEvent;
	float fOldDpiScale;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) || !__xuiInputDpiValid(fDpiScale) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	fOldDpiScale = pContext->fDpiScale;
	iRet = xuiSetVirtualDpi(pContext, fDpiScale);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	if ( fOldDpiScale == fDpiScale ) {
		return XUI_OK;
	}
	__xuiInputInitEvent(&tEvent, XUI_EVENT_DPI, NULL, NULL, pContext);
	tEvent.fX = fDpiScale;
	return __xuiInputPushEvent(pContext, &tEvent);
}

XUI_API int xuiPollEvent(xui_context pContext, xui_event_t* pEvent)
{
	if ( !xuiInternalContextIsValid(pContext) || (pEvent == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	memset(pEvent, 0, sizeof(*pEvent));
	while ( pContext->iEventRead < pContext->iEventCount &&
	        pContext->pEvents[pContext->iEventRead].iType == XUI_EVENT_NONE ) {
		pContext->iEventRead++;
	}
	if ( pContext->iEventRead >= pContext->iEventCount ) {
		pContext->iEventRead = 0;
		pContext->iEventCount = 0;
		return 0;
	}
	*pEvent = pContext->pEvents[pContext->iEventRead++];
	if ( pContext->pEvents[pContext->iEventRead - 1].sCommand == pContext->pEvents[pContext->iEventRead - 1].sText ) {
		pEvent->sCommand = pEvent->sText;
	}
	if ( pContext->iEventRead >= pContext->iEventCount ) {
		pContext->iEventRead = 0;
		pContext->iEventCount = 0;
	}
	return 1;
}

XUI_API int xuiPollEventVisit(xui_context context, xui_event_visit_proc visit,
    void* user, bool* visited)
{
    if ( !visit || !visited ) return XUI_ERROR_INVALID_ARGUMENT;
    xui_call_scope_t scope = {0};
    int status = xuiCallScopeBegin(context, &scope);
    if ( status != XUI_OK ) return status;

    xui_event_t event;
    int count = xuiPollEvent(context, &event);
    if ( count < 0 ) status = count;
    else if ( count > 0 ) status = visit(&event, user);

    status = xuiInternalCallScopeEndRestored(&scope, status, xrtTakeError());
    if ( status == XUI_OK ) *visited = count > 0;
    return status;
}

XUI_API void xuiClearEvents(xui_context pContext)
{
	if ( !xuiInternalContextIsValid(pContext) ) {
		return;
	}
	pContext->iEventCount = 0;
	pContext->iEventRead = 0;
}

static int __xuiInputDispatchEventWithFlags(xui_context pContext, const xui_event_t* pEvent, int* pFlags)
{
	xui_event_t tEvent;
	xui_widget arrInlinePath[64];
	xui_widget* pPath;
	xui_widget pScan;
	xui_widget pTarget;
	xui_pointer_state_t* pPointerState;
	int bPointerEvent;
	int iCount;
	int i;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ||
	     (pEvent == NULL) ||
	     ((pEvent->iSize != 0) && (pEvent->iSize < sizeof(*pEvent))) ||
	     !__xuiInputEventTextValid(pEvent) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pFlags != NULL ) *pFlags = 0;
	tEvent = *pEvent;
	tEvent.iSize = sizeof(tEvent);
	pTarget = tEvent.pTarget;
	if ( (pTarget == NULL) &&
	     ((tEvent.iType == XUI_EVENT_VIEWPORT) || (tEvent.iType == XUI_EVENT_DPI)) ) {
		pTarget = pContext->pRoot;
		tEvent.pTarget = pTarget;
	}
	if ( pTarget == NULL ) {
		return XUI_OK;
	}
	if ( !xuiInternalWidgetIsValid(pTarget) || (pTarget->pContext != pContext) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pPointerState = NULL;
	bPointerEvent = __xuiInputEventUsesPointerState(&tEvent);
	pContext->iWidgetCallbackDepth++;
	if ( bPointerEvent ) {
		pPointerState = __xuiInputPointerStateFind(pContext, tEvent.iPointerId, tEvent.iPointerType, 1);
		if ( pPointerState == NULL ) {
			pContext->iWidgetCallbackDepth--;
			return XUI_ERROR_OUT_OF_MEMORY;
		}
		__xuiInputPointerStateLoad(pContext, pPointerState);
	}
	iCount = 0;
	for ( pScan = pTarget; pScan != NULL; pScan = pScan->pParent ) {
		iCount++;
	}
	if ( iCount <= 0 ) {
		if ( bPointerEvent ) {
			__xuiInputPointerStateStore(pContext, pPointerState);
		}
		pContext->iWidgetCallbackDepth--;
		xuiInternalWidgetDestroyFlush(pContext);
		return XUI_OK;
	}
	pPath = arrInlinePath;
	if ( iCount > (int)(sizeof(arrInlinePath) / sizeof(arrInlinePath[0])) ) {
		pPath = (xui_widget*)xrtMalloc(sizeof(*pPath) * (size_t)iCount);
		if ( pPath == NULL ) {
			if ( bPointerEvent ) {
				__xuiInputPointerStateStore(pContext, pPointerState);
			}
			pContext->iWidgetCallbackDepth--;
			xuiInternalWidgetDestroyFlush(pContext);
			return XUI_ERROR_OUT_OF_MEMORY;
		}
	}
	i = 0;
	for ( pScan = pTarget; pScan != NULL; pScan = pScan->pParent ) {
		pPath[i++] = pScan;
	}
	const xui_event_t* pPreviousEvent = pContext->pInputDispatchEvent;
	pContext->pInputDispatchEvent = bPointerEvent ? &tEvent : NULL;
	iRet = __xuiInputDispatchPath(&tEvent, pPath, iCount, pFlags);
	pContext->pInputDispatchEvent = pPreviousEvent;
	if ( bPointerEvent ) {
		if ( pContext->pInputPointerState == pPointerState ) __xuiInputPointerStateStore(pContext, pPointerState);
		else __xuiInputPointerStateLoad(pContext, pPointerState);
	}
	if ( pPath != arrInlinePath ) {
		xrtFree(pPath);
	}
	pContext->iWidgetCallbackDepth--;
	xuiInternalWidgetDestroyFlush(pContext);
	return iRet;
}

static int __xuiDispatchEventOperation(xui_context pContext, const xui_event_t* pEvent)
{
	int iRet;

	iRet = __xuiInputDispatchEventWithFlags(pContext, pEvent, NULL);
	if ( iRet == XUI_OK && !xuiInternalContextDestroyPending(pContext) &&
	     pEvent != NULL && pEvent->iType == XUI_EVENT_IME_COMPOSITION ) {
		iRet = xuiInternalInputRefreshImePosition(pContext);
	}
	xuiInternalWidgetDestroyFlush(pContext);
	return iRet;
}

XUI_API int xuiDispatchEvent(xui_context pContext, const xui_event_t* pEvent)
{
	int iRet;
	xuiInternalOperationEnter(pContext);
	iRet = __xuiDispatchEventOperation(pContext, pEvent);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

static int __xuiDispatchPendingEventsOperation(xui_context pContext)
{
	xui_event_t tEvent;
	int iPoll;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	for (;;) {
		iPoll = xuiPollEvent(pContext, &tEvent);
		if ( iPoll < 0 ) {
			return iPoll;
		}
		if ( iPoll == 0 ) {
			return XUI_OK;
		}
		iRet = xuiDispatchEvent(pContext, &tEvent);
		if ( xuiInternalContextDestroyPending(pContext) ) return XUI_OK;
		if ( iRet != XUI_OK ) {
			xui_widget pErrorWidget;

			pErrorWidget = tEvent.pTarget;
			if ( (pErrorWidget == NULL) &&
			     ((tEvent.iType == XUI_EVENT_VIEWPORT) || (tEvent.iType == XUI_EVENT_DPI)) ) {
				pErrorWidget = pContext->pRoot;
			}
			xuiInternalReportError(pContext, pErrorWidget, iRet, XUI_ERROR_STAGE_INPUT, 1,
				"event.dispatch", "An event handler failed and the pending event pump continued.");
            if ( xuiInternalContextDestroyPending(pContext) ) return XUI_OK;
		}
	}
}

XUI_API int xuiDispatchPendingEvents(xui_context pContext)
{
	int iRet;
	xuiInternalOperationEnter(pContext);
	iRet = __xuiDispatchPendingEventsOperation(pContext);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

static int __xuiHitTestOperation(xui_context pContext, int fX, int fY, uint32_t iFlags, xui_widget* ppHit)
{
	xui_widget pHit;
	#if XUI_ENABLE_POPUP
	xui_widget pPassthroughRoot;
	#endif
	xui_rect_t tViewportClip;
	int bHasViewportClip;
	int iRet;

	*ppHit = NULL;
	if ( !xuiInternalContextIsValid(pContext) ||
	     (fX < -XUI_CONTEXT_MAX_VIEWPORT) || (fY < -XUI_CONTEXT_MAX_VIEWPORT) ||
	     (fX > XUI_CONTEXT_MAX_VIEWPORT) || (fY > XUI_CONTEXT_MAX_VIEWPORT) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( (pContext->pRoot == NULL) && (pContext->pOverlayRoot == NULL) ) {
		return XUI_OK;
	}
	if ( iFlags == 0 ) {
		iFlags = XUI_WIDGET_HIT_DEFAULT;
	}
	iRet = xuiInternalEnsureLayout(pContext);
	if ( iRet != XUI_OK ) return iRet;
	if ( xuiInternalContextDestroyPending(pContext) ) return XUI_ERROR_INVALID_STATE;
	tViewportClip.fX = 0;
	tViewportClip.fY = 0;
	tViewportClip.fW = pContext->fViewportWidth;
	tViewportClip.fH = pContext->fViewportHeight;
	bHasViewportClip = (tViewportClip.fW > 0) && (tViewportClip.fH > 0);
	iRet = __xuiInputHitTestWidget(pContext, pContext->pOverlayRoot,
		fX, fY, iFlags, tViewportClip, bHasViewportClip, &pHit);
	if ( iRet != XUI_OK ) {
		xuiInternalReportError(pContext, pContext->pOverlayRoot, iRet,
			XUI_ERROR_STAGE_INPUT, 1, "hit_test.stacking",
			"The hit-test stacking order could not be built.");
		return iRet;
	}
	if ( (pHit != NULL) && (pHit != pContext->pOverlayRoot) ) {
		#if XUI_ENABLE_POPUP
		pPassthroughRoot = xuiInternalPopupPointerPassthroughOwner(pContext,
			pHit, (float)fX, (float)fY);
		if ( pPassthroughRoot != NULL ) {
			iRet = __xuiInputHitTestWidget(pContext, pPassthroughRoot,
				fX, fY, iFlags, tViewportClip, bHasViewportClip, &pHit);
			if ( iRet != XUI_OK ) {
				xuiInternalReportError(pContext, pPassthroughRoot, iRet,
					XUI_ERROR_STAGE_INPUT, 1, "hit_test.popup_owner",
					"The popup owner subtree could not be hit tested.");
				return iRet;
			}
		}
		#endif
		*ppHit = pHit;
		return XUI_OK;
	}
	iRet = __xuiInputHitTestWidget(pContext, pContext->pRoot,
		fX, fY, iFlags, tViewportClip, bHasViewportClip, &pHit);
	if ( iRet != XUI_OK ) {
		xuiInternalReportError(pContext, pContext->pRoot, iRet,
			XUI_ERROR_STAGE_INPUT, 1, "hit_test.stacking",
			"The hit-test stacking order could not be built.");
		return iRet;
	}
	*ppHit = pHit;
	return XUI_OK;
}

XUI_API xui_widget xuiHitTest(xui_context pContext, int fX, int fY, uint32_t iFlags)
{
	xui_widget pHit;
	xuiInternalOperationEnter(pContext);
	(void)__xuiHitTestOperation(pContext, fX, fY, iFlags, &pHit);
	if ( xuiInternalContextDestroyPending(pContext) ) pHit = NULL;
	xuiInternalOperationLeave(pContext);
	return pHit;
}

XUI_API xui_widget xuiGetHoverWidget(xui_context pContext)
{
	return xuiInternalContextIsValid(pContext) ? pContext->pHoverWidget : NULL;
}

XUI_API xui_widget xuiGetActiveWidget(xui_context pContext)
{
	xui_pointer_state_t* pState = xuiInternalContextIsValid(pContext) ? pContext->pInputPointerState : NULL;
	if ( pState == NULL ) return NULL;
	xui_pointer_press_state_t* pPress = __xuiInputButtonPress(pState, pState->iPrimaryButton);
	return pPress != NULL ? pPress->pWidget : NULL;
}

XUI_API xui_widget xuiGetFocusWidget(xui_context pContext)
{
	return xuiInternalContextIsValid(pContext) ? pContext->pFocusWidget : NULL;
}

static int __xuiInputSetPointerCaptureCurrent(xui_context pContext, xui_widget pWidget)
{
	xui_pointer_state_t* pState;
	xui_widget pOldWidget;
	xui_event_t tLost;
	int iOldButton;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pWidget != NULL ) {
		if ( !xuiInternalWidgetIsValid(pWidget) ||
		     (pWidget->pContext != pContext) ||
		     !xuiWidgetGetEffectiveVisible(pWidget) ||
		     !xuiWidgetGetEffectiveEnabled(pWidget) ) {
			return XUI_ERROR_INVALID_ARGUMENT;
		}
	}
	pOldWidget = pContext->pPointerCaptureWidget;
	if ( pOldWidget == pWidget ) {
		return XUI_OK;
	}
	pState = pContext->pInputPointerState;
	iOldButton = pState->iCaptureButton;
	pContext->pPointerCaptureWidget = pWidget;
	pState->pPointerCaptureWidget = pWidget;
	pState->iCaptureButton = 0;
	if ( pWidget != NULL ) {
		const xui_event_t* pEvent = pContext->pInputDispatchEvent;
		/* A queued down can dispatch after a different button is already held. */
		if ( pEvent != NULL && pEvent->iPointerId == pState->iPointerId &&
		     pEvent->iPointerType == pState->iPointerType && __xuiInputButtonIndex(pEvent->iButton) >= 0 ) {
			pState->iCaptureButton = pEvent->iButton;
		} else {
			pState->iCaptureButton = iOldButton != 0 ? iOldButton : pState->iPrimaryButton;
		}
	}
	if ( pOldWidget != NULL ) {
		__xuiInputInitPointerEvent(&tLost, pContext, XUI_EVENT_POINTER_CAPTURE_LOST, pOldWidget, pWidget, 0);
		__xuiInputCancelCapturedClick(pContext, iOldButton);
		if ( pContext->pDragWidget == pOldWidget && (iOldButton == 0 || iOldButton == pContext->iDragButton) ) {
			iRet = __xuiInputDragCancel(pContext);
			if ( iRet != XUI_OK || xuiInternalContextDestroyPending(pContext) ) {
				return iRet;
			}
		}
	}
	if ( pWidget != NULL && pState->pPointerCaptureWidget == pWidget ) xuiInternalTooltipCancel(pContext);
	if ( pOldWidget != NULL && xuiInternalWidgetIsValid(pOldWidget) && !xuiInternalContextDestroyPending(pContext) ) {
		if ( tLost.pRelated != NULL && !xuiInternalWidgetIsValid(tLost.pRelated) ) tLost.pRelated = NULL;
		iRet = __xuiInputPushEvent(pContext, &tLost);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
	}
	return XUI_OK;
}

static int __xuiSetPointerCaptureExOperation(xui_context pContext, uint64_t iPointerId, int iPointerType, xui_widget pWidget)
{
	xui_pointer_state_t* pState;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState = __xuiInputPointerStateFind(pContext, iPointerId, iPointerType, 1);
	if ( pState == NULL ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	__xuiInputPointerStateLoad(pContext, pState);
	iRet = __xuiInputSetPointerCaptureCurrent(pContext, pWidget);
	__xuiInputPointerStateStore(pContext, pState);
	return iRet;
}

XUI_API int xuiSetPointerCaptureEx(xui_context pContext, uint64_t iPointerId, int iPointerType, xui_widget pWidget)
{
	int iRet;
	xuiInternalOperationEnter(pContext);
	iRet = __xuiSetPointerCaptureExOperation(pContext, iPointerId, iPointerType, pWidget);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiSetPointerCapture(xui_context pContext, xui_widget pWidget)
{
	if ( !xuiInternalContextIsValid(pContext) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return xuiSetPointerCaptureEx(pContext, pContext->iInputPointerId, pContext->iInputPointerType, pWidget);
}

static int __xuiReleasePointerCaptureExOperation(xui_context pContext, uint64_t iPointerId, int iPointerType, xui_widget pWidget)
{
	xui_pointer_state_t* pState;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( (pWidget != NULL) &&
	     (!xuiInternalWidgetIsValid(pWidget) || (pWidget->pContext != pContext)) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState = __xuiInputPointerStateFind(pContext, iPointerId, iPointerType, 0);
	if ( pState == NULL ) {
		return XUI_OK;
	}
	if ( (pWidget != NULL) && (pState->pPointerCaptureWidget != pWidget) ) {
		return XUI_OK;
	}
	__xuiInputPointerStateLoad(pContext, pState);
	iRet = __xuiInputSetPointerCaptureCurrent(pContext, NULL);
	__xuiInputPointerStateStore(pContext, pState);
	return iRet;
}

XUI_API int xuiReleasePointerCaptureEx(xui_context pContext, uint64_t iPointerId, int iPointerType, xui_widget pWidget)
{
	int iRet;
	xuiInternalOperationEnter(pContext);
	iRet = __xuiReleasePointerCaptureExOperation(pContext, iPointerId, iPointerType, pWidget);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiReleasePointerCapture(xui_context pContext, xui_widget pWidget)
{
	if ( !xuiInternalContextIsValid(pContext) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return xuiReleasePointerCaptureEx(pContext, pContext->iInputPointerId, pContext->iInputPointerType, pWidget);
}

XUI_API xui_widget xuiGetPointerCaptureEx(xui_context pContext, uint64_t iPointerId, int iPointerType)
{
	xui_pointer_state_t* pState;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return NULL;
	}
	pState = __xuiInputPointerStateFind(pContext, iPointerId, iPointerType, 0);
	return (pState != NULL) ? pState->pPointerCaptureWidget : NULL;
}

XUI_API xui_widget xuiGetPointerCapture(xui_context pContext)
{
	return xuiInternalContextIsValid(pContext) ? pContext->pPointerCaptureWidget : NULL;
}

static int __xuiFocusNextOperation(xui_context pContext, int iForward)
{
	xui_widget pNext;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( (pContext->pRoot == NULL) && (pContext->pOverlayRoot == NULL) ) {
		return XUI_OK;
	}
	pNext = __xuiInputFocusNextInScope(pContext, iForward);
	if ( pNext == NULL ) {
		return XUI_OK;
	}
	return xuiSetFocusWidget(pContext, pNext);
}

XUI_API int xuiFocusNext(xui_context pContext, int iForward)
{
	int iRet;
	xuiInternalOperationEnter(pContext);
	iRet = __xuiFocusNextOperation(pContext, iForward);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

static int __xuiSetFocusWidgetOperation(xui_context pContext, xui_widget pWidget, uint32_t iFlags)
{
	xui_widget pOldWidget;
	xui_event_t tEvent;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pWidget != NULL ) {
		if ( !xuiInternalWidgetIsValid(pWidget) ||
		     (pWidget->pContext != pContext) ||
		     !xuiWidgetGetEffectiveFocusable(pWidget) ) {
			return XUI_ERROR_INVALID_ARGUMENT;
		}
		if ( !xuiInternalInputFocusAllowed(pContext, pWidget) ) return XUI_ERROR_INVALID_STATE;
	}
	pOldWidget = pContext->pFocusWidget;
	if ( pOldWidget == pWidget ) {
		return XUI_OK;
	}
	if ( pOldWidget != NULL ) {
		int bEndIme = pContext->bImeCompositionActive && __xuiInputWidgetImeEnabled(pOldWidget);
		if ( bEndIme ) {
			/* Reserve the whole handoff before exposing an end or blur on failure. */
			__xuiInputCompactEvents(pContext);
			iRet = __xuiInputReserveEvents(pContext, pContext->iEventCount + 2 + (pWidget != NULL));
			if ( iRet != XUI_OK ) return iRet;
		}
		iRet = __xuiInputSetWidgetFlag(pOldWidget, XUI_WIDGET_STATE_FOCUS, 0);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
		if ( bEndIme ) {
			/* The composition belongs to the departing editor, even if its
			 * preedit is still queued. Let it end before that editor blurs. */
			__xuiInputInitEvent(&tEvent, XUI_EVENT_IME_COMPOSITION, pOldWidget, NULL, pContext);
			iRet = __xuiInputPushEvent(pContext, &tEvent);
			if ( iRet != XUI_OK ) return iRet;
		}
		__xuiInputInitEvent(&tEvent, XUI_EVENT_BLUR, pOldWidget, pWidget, pContext);
		iRet = __xuiInputPushEvent(pContext, &tEvent);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
		if ( xuiInternalContextDestroyPending(pContext) ) return XUI_OK;
		if ( (pWidget != NULL) && !xuiInternalWidgetIsValid(pWidget) ) pWidget = NULL;
	}
	pContext->bImeCompositionActive = 0;
	pContext->pFocusWidget = pWidget;
	xuiInternalAccessibilityQueue(pOldWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	xuiInternalCaretBlinkReset(pContext);
	iRet = xuiInternalInputSyncIme(pContext);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	if ( xuiInternalContextDestroyPending(pContext) || pContext->pFocusWidget != pWidget ) return XUI_OK;
	if ( pWidget != NULL && !xuiInternalInputFocusAllowed(pContext, pWidget) ) {
		return xuiSetFocusWidget(pContext, NULL);
	}
	if ( pWidget != NULL ) {
		iRet = __xuiInputSetWidgetFlag(pWidget, XUI_WIDGET_STATE_FOCUS, 1);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
		__xuiInputInitEvent(&tEvent, XUI_EVENT_FOCUS, pWidget, pOldWidget, pContext);
		tEvent.iFlags |= iFlags;
		iRet = __xuiInputPushEvent(pContext, &tEvent);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
	}
	return XUI_OK;
}

static int __xuiInputSetFocusWidget(xui_context pContext, xui_widget pWidget, uint32_t iFlags)
{
	int iRet;
	xuiInternalOperationEnter(pContext);
	iRet = __xuiSetFocusWidgetOperation(pContext, pWidget, iFlags);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiSetFocusWidget(xui_context pContext, xui_widget pWidget)
{
	return __xuiInputSetFocusWidget(pContext, pWidget, 0);
}

static int __xuiInputReserveHotkeys(xui_context pContext, int iCapacity)
{
	xui_hotkey_t* pHotkeys;

	if ( iCapacity <= pContext->iHotkeyCapacity ) {
		return XUI_OK;
	}
	if ( iCapacity < (pContext->iHotkeyCapacity * 2) ) {
		iCapacity = pContext->iHotkeyCapacity * 2;
	}
	if ( pContext->pHotkeys == pContext->arrInlineHotkeys ) {
		pHotkeys = (xui_hotkey_t*)xrtMalloc(sizeof(*pHotkeys) * (size_t)iCapacity);
		if ( pHotkeys == NULL ) {
			return XUI_ERROR_OUT_OF_MEMORY;
		}
		memcpy(pHotkeys, pContext->pHotkeys, sizeof(*pHotkeys) * (size_t)pContext->iHotkeyCount);
	} else {
		pHotkeys = (xui_hotkey_t*)xrtRealloc(pContext->pHotkeys, sizeof(*pHotkeys) * (size_t)iCapacity);
		if ( pHotkeys == NULL ) {
			return XUI_ERROR_OUT_OF_MEMORY;
		}
	}
	pContext->pHotkeys = pHotkeys;
	pContext->iHotkeyCapacity = iCapacity;
	return XUI_OK;
}

static int __xuiInputHotkeyFind(xui_context context,xui_widget widget,int key,uint32_t modifiers)
{
    for(int i=0;i<context->iHotkeyCount;++i)
        if(context->pHotkeys[i].pWidget==widget && context->pHotkeys[i].iKey==key && context->pHotkeys[i].iModifiers==modifiers)return i;
    return -1;
}
static int __xuiInputHotkeySet(xui_context context,xui_widget widget,int key,uint32_t modifiers,
    xui_widget_event_proc callback,void* user,int command,const char* name,void* data,const xui_callback_owner_t* owner)
{
    if(!xuiInternalContextIsValid(context) || !xuiInternalWidgetIsValid(widget) || widget->pContext!=context || key<0)
        return XUI_ERROR_INVALID_ARGUMENT;
    xui_call_scope_t scope={0};int result=xuiCallScopeBegin(context,&scope);
    if(result!=XUI_OK)return result;
    xui_callback_record_t* candidate=NULL;char* copy=NULL;
    xui_callback_record_t* retired=NULL;char* previous=NULL;
    result=xuiInternalCallbackRecordCreate(context,callback!=NULL,owner,&candidate);
    if(result!=XUI_OK)goto finish;
    if(!xuiInternalWidgetIsValid(widget) || context->bCloseRequested || context->bDestroyPending || context->bDestroying){result=XUI_ERROR_INVALID_STATE;goto finish;}
    if(name && name[0]){copy=__xuiInputStringDuplicate(name);if(!copy){result=XUI_ERROR_OUT_OF_MEMORY;goto finish;}}
    xrtownershipscope mutation={0};
    if(!xrtOwnershipMutationBegin(&mutation)){result=XUI_ERROR_INVALID_STATE;goto finish;}
    int index=__xuiInputHotkeyFind(context,widget,key,modifiers);
    if(index<0){
        result=__xuiInputReserveHotkeys(context,context->iHotkeyCount+1);
        if(result==XUI_OK){index=context->iHotkeyCount++;memset(&context->pHotkeys[index],0,sizeof(context->pHotkeys[0]));}
    }
    if(result==XUI_OK){
        xui_hotkey_t* slot=&context->pHotkeys[index];retired=slot->pOwned;previous=slot->sCommand;
        slot->pWidget=widget;slot->iKey=key;slot->iModifiers=modifiers;slot->onEvent=callback;slot->pUser=user;
        slot->iCommand=command;slot->sCommand=copy;slot->pData=data;slot->pOwned=candidate;
        copy=NULL;candidate=NULL;
    }
    if(!xrtOwnershipScopeEnd(&mutation))abort();
    if(result==XUI_OK)(void)xuiWidgetSetEventInterest(widget,name && name[0] ? XUI_EVENT_MASK_COMMAND:XUI_EVENT_MASK_HOTKEY,1);
finish: {
    xerror* first=xrtTakeError();if(result==XUI_OK && first)result=XUI_ERROR_CALLBACK_FAILED;
    xuiInternalCallScopeRecordOutcome(&scope,result,first);xrtFree(copy);xrtFree(previous);
    int next=xuiInternalCallbackRecordRelease(context,candidate,result,first);xuiInternalContextCleanupOutcome(context,next,&result,&first);
    next=xuiInternalCallbackRecordRelease(context,retired,result,first);xuiInternalContextCleanupOutcome(context,next,&result,&first);
    result=xuiInternalCallScopeEndOutcome(&scope,result,&first);xrtSetErrorTake(first);return result;
}
}
XUI_API int xuiHotKeyRegisterOwned(xui_context context,xui_widget widget,int key,uint32_t modifiers,
    xui_widget_event_proc callback,void* user,const xui_callback_owner_t* owner)
{return __xuiInputHotkeySet(context,widget,key,modifiers,callback,user,0,NULL,NULL,owner);}
XUI_API int xuiHotKeyRegister(xui_context context,xui_widget widget,int key,uint32_t modifiers,xui_widget_event_proc callback,void* user)
{return xuiHotKeyRegisterOwned(context,widget,key,modifiers,callback,user,NULL);}
XUI_API int xuiHotKeyRegisterCommand(xui_context context,xui_widget widget,int key,uint32_t modifiers,int command,const char* name,void* data)
{return __xuiInputHotkeySet(context,widget,key,modifiers,NULL,NULL,command,name,data,NULL);}
XUI_API int xuiHotKeyUnregister(xui_context context,xui_widget widget,int key,uint32_t modifiers)
{
    if(!xuiInternalContextIsValid(context) || !xuiInternalWidgetIsValid(widget) || widget->pContext!=context || key<0)return XUI_ERROR_INVALID_ARGUMENT;
    xui_call_scope_t scope={0};int result=xuiCallScopeBegin(context,&scope);if(result!=XUI_OK)return result;
    xui_callback_record_t* retired=NULL;char* name=NULL;xrtownershipscope mutation={0};
    if(!xrtOwnershipMutationBegin(&mutation))result=XUI_ERROR_INVALID_STATE;
    else{
        int index=__xuiInputHotkeyFind(context,widget,key,modifiers);
        if(index>=0){
            retired=context->pHotkeys[index].pOwned;name=context->pHotkeys[index].sCommand;
            memmove(&context->pHotkeys[index],&context->pHotkeys[index+1],sizeof(context->pHotkeys[0])*(size_t)(context->iHotkeyCount-index-1));
            memset(&context->pHotkeys[--context->iHotkeyCount],0,sizeof(context->pHotkeys[0]));
        }
        if(!xrtOwnershipScopeEnd(&mutation))abort();
    }
    xerror* first=xrtTakeError();xuiInternalCallScopeRecordOutcome(&scope,result,first);xrtFree(name);
    int next=xuiInternalCallbackRecordRelease(context,retired,result,first);xuiInternalContextCleanupOutcome(context,next,&result,&first);
    result=xuiInternalCallScopeEndOutcome(&scope,result,&first);xrtSetErrorTake(first);return result;
}
int xuiInternalInputClearHotkeys(xui_context context,xui_widget widget,bool subtree)
{
    xui_callback_record_t* retired=NULL;xrtownershipscope mutation={0};
    if(!xrtOwnershipMutationBegin(&mutation))return XUI_ERROR_INVALID_STATE;
    int remaining=0;const int count=context->iHotkeyCount;
    for(int i=0;i<count;++i){
        xui_hotkey_t item=context->pHotkeys[i];bool match=!widget || item.pWidget==widget;
        if(!match && subtree)for(xui_widget scan=item.pWidget;scan;scan=scan->pParent)if(scan==widget){match=true;break;}
        if(match){
            xrtFree(item.sCommand);
            if(item.pOwned){item.pOwned->pNext=retired;retired=item.pOwned;}
        }else context->pHotkeys[remaining++]=item;
    }
    context->iHotkeyCount=remaining;
    memset(&context->pHotkeys[remaining],0,sizeof(context->pHotkeys[0])*(size_t)(count-remaining));
    if(!xrtOwnershipScopeEnd(&mutation))abort();
    int result=XUI_OK;xerror* first=xrtTakeError();if(first)result=XUI_ERROR_CALLBACK_FAILED;
    xuiInternalContextRecordOutcome(context,result,first);
    while(retired){
        xui_callback_record_t* next=retired->pNext;retired->pNext=NULL;
        int status=xuiInternalCallbackRecordRelease(context,retired,result,first);xuiInternalContextCleanupOutcome(context,status,&result,&first);retired=next;
    }
    xrtSetErrorTake(first);return result;
}
XUI_API int xuiHotKeyClearWidget(xui_widget widget)
{
    if(!xuiInternalWidgetIsValid(widget))return XUI_ERROR_INVALID_ARGUMENT;
    xui_context context=widget->pContext;xui_call_scope_t scope={0};int result=xuiCallScopeBegin(context,&scope);if(result!=XUI_OK)return result;
    result=xuiInternalInputClearHotkeys(context,widget,false);xerror* first=xrtTakeError();
    result=xuiInternalCallScopeEndOutcome(&scope,result,&first);xrtSetErrorTake(first);return result;
}

static int __xuiCommandDispatchOperation(xui_context pContext, xui_widget pTarget, int iCommand, const char* sCommand, void* pData)
{
	xui_event_t tEvent;

	if ( !xuiInternalContextIsValid(pContext) ||
	     (pTarget != NULL && (!xuiInternalWidgetIsValid(pTarget) || (pTarget->pContext != pContext))) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiInputInitEvent(&tEvent, XUI_EVENT_COMMAND, pTarget, NULL, pContext);
	tEvent.iCommand = iCommand;
	tEvent.pData = pData;
	if ( sCommand != NULL ) {
		tEvent.iTextSize = __xuiInputTextCopy(tEvent.sText, (int)sizeof(tEvent.sText), sCommand, -1);
		tEvent.sCommand = tEvent.sText;
	}
	return __xuiInputPushEvent(pContext, &tEvent);
}

XUI_API int xuiCommandDispatch(xui_context pContext, xui_widget pTarget, int iCommand, const char* sCommand, void* pData)
{
	int iRet;
	xuiInternalOperationEnter(pContext);
	iRet = __xuiCommandDispatchOperation(pContext, pTarget, iCommand, sCommand, pData);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API xui_widget xuiDebugWidgetInspectAt(xui_context pContext, float fX, float fY, xui_debug_widget_info_t* pInfo)
{
	xui_widget pWidget;

	if ( !__xuiInputFloatValid(fX) || !__xuiInputFloatValid(fY) ) return NULL;
	pWidget = xuiHitTest(pContext, fX, fY, XUI_WIDGET_HIT_DEFAULT);
	if ( (pWidget != NULL) && (pInfo != NULL) ) {
		(void)xuiDebugWidgetInspect(pWidget, pInfo);
	}
	return pWidget;
}

static void __xuiDebugWidgetGone(void* pUser)
{
	*(xui_widget*)pUser = NULL;
}

XUI_API int xuiDebugWidgetInspectAtChecked(xui_context pContext, float fX, float fY,
	uint32_t iFlags, xui_debug_widget_info_t* pInfo)
{
	if ( pInfo == NULL || !__xuiInputFloatValid(fX) || !__xuiInputFloatValid(fY) )
		return XUI_ERROR_INVALID_ARGUMENT;
	size_t iCopySize = pInfo->iSize;
	if ( iCopySize == 0 || iCopySize > sizeof(*pInfo) ) iCopySize = sizeof(*pInfo);
	xui_call_scope_t tScope = {0};
	int iRet = xuiCallScopeBegin(pContext, &tScope);
	if ( iRet != XUI_OK ) return iRet;

	xui_widget pWidget;
	xui_debug_widget_info_t tInfo = {0};
	xui_lifetime_link_t tWidgetLife = {0}, tParentLife = {0};
	tInfo.iSize = sizeof(tInfo);
	iRet = __xuiHitTestOperation(pContext, (int)fX, (int)fY, iFlags, &pWidget);
	if ( iRet == XUI_OK && xuiInternalContextDestroyPending(pContext) )
		iRet = XUI_ERROR_INVALID_STATE;
	if ( iRet == XUI_OK && pWidget != NULL ) {
		iRet = xuiDebugWidgetInspect(pWidget, &tInfo);
		if ( iRet == XUI_OK )
			iRet = xuiWidgetLifetimeWatch(pWidget, &tWidgetLife, __xuiDebugWidgetGone, &tInfo.pWidget);
		if ( iRet == XUI_OK && tInfo.pParent != NULL )
			iRet = xuiWidgetLifetimeWatch(tInfo.pParent, &tParentLife, __xuiDebugWidgetGone, &tInfo.pParent);
	}
	bool bHadWidget = pWidget != NULL;
	bool bHadParent = tInfo.pParent != NULL;
	xerror* pError = xrtTakeError();
	iRet = xuiInternalCallScopeEndOutcome(&tScope, iRet, &pError);
	xuiLifetimeUnwatch(&tWidgetLife);
	xuiLifetimeUnwatch(&tParentLife);
	if ( iRet == XUI_OK && ((bHadWidget && tInfo.pWidget == NULL) ||
	     (bHadParent && tInfo.pParent == NULL)) ) {
		xrtErrorFree(pError);
		pError = NULL;
		iRet = XUI_ERROR_INVALID_STATE;
	}
	xrtSetErrorTake(pError);
	if ( iRet == XUI_OK ) memcpy(pInfo, &tInfo, iCopySize);
	return iRet;
}

#endif
