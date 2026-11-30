#include "xge_ime_owner_internal.h"

#if defined(_WIN32) || defined(_WIN64)
static void __xgeImeWin32AbortComposition(void);
#endif

void xgeInternalImeSetFocusOwner(uint64_t owner)
{
#if defined(_WIN32) || defined(_WIN64)
	if ( g_xge.iImeFocusOwner != owner ) __xgeImeWin32AbortComposition();
#endif
	g_xge.iImeFocusOwner = owner;
}
void xgeInternalImeSetSnapshotOwner(uint64_t owner) { g_xge.iImeSnapshotOwner = owner; }
uint64_t xgeInternalInputImeOwner(void) { return g_xge.iInputImeOwner; }

static void __xgeInputQueueItemFree(xge_input_queue_item_t* pItem)
{
	if ( pItem == NULL ) return;
	if ( pItem->sHeapText != NULL ) {
		xrtFree(pItem->sHeapText);
		pItem->sHeapText = NULL;
	}
	memset(pItem, 0, sizeof(*pItem));
}

static int __xgeInputEventQueueReserve(int iCapacity)
{
	xge_input_queue_item_t* pNew;
	int iNewCapacity;
	int i;

	if ( iCapacity <= g_xge.iInputEventQueueCapacity ) return 1;
	iNewCapacity = (g_xge.iInputEventQueueCapacity > 0) ? g_xge.iInputEventQueueCapacity * 2 : XGE_INPUT_EVENT_QUEUE_INITIAL_CAPACITY;
	while ( iNewCapacity < iCapacity ) iNewCapacity *= 2;
	pNew = (xge_input_queue_item_t*)xrtMalloc(sizeof(*pNew) * (size_t)iNewCapacity);
	if ( pNew == NULL ) return 0;
	memset(pNew, 0, sizeof(*pNew) * (size_t)iNewCapacity);
	for ( i = 0; i < g_xge.iInputEventQueueCount; i++ ) {
		int iOld = (g_xge.iInputEventQueueHead + i) % g_xge.iInputEventQueueCapacity;
		pNew[i] = g_xge.pInputEventQueue[iOld];
		/* tEvent.sText points at the item's inline storage for short text.
		 * Rebase it after moving the item, before releasing the old queue. */
		if ( pNew[i].sHeapText == NULL ) {
			pNew[i].tEvent.sText = pNew[i].sInlineText;
		}
	}
	if ( g_xge.pInputEventQueue != NULL ) xrtFree(g_xge.pInputEventQueue);
	g_xge.pInputEventQueue = pNew;
	g_xge.iInputEventQueueHead = 0;
	g_xge.iInputEventQueueCapacity = iNewCapacity;
	return 1;
}

static int __xgeInputEventQueuePushOwned(const xge_input_event_t* pEvent, uint64_t owner)
{
	xge_input_queue_item_t* pItem;
	const char* sText;
	int iTextSize;
	int iTail;

	if ( pEvent == NULL ) return 0;
	if ( !__xgeInputEventQueueReserve(g_xge.iInputEventQueueCount + 1) ) {
		g_xge.iInputEventDroppedCount++;
		return 0;
	}
	iTail = (g_xge.iInputEventQueueHead + g_xge.iInputEventQueueCount) % g_xge.iInputEventQueueCapacity;
	pItem = &g_xge.pInputEventQueue[iTail];
	__xgeInputQueueItemFree(pItem);
	pItem->tEvent = *pEvent;
	pItem->tEvent.iSize = sizeof(pItem->tEvent);
	pItem->tEvent.iSequence = ++g_xge.iInputEventSequence;
	pItem->iImeOwner = owner;
	if ( pItem->tEvent.fTime <= 0.0 ) pItem->tEvent.fTime = xrtTimer();
	sText = pEvent->sText;
	iTextSize = pEvent->iTextSize;
	if ( sText == NULL ) {
		sText = "";
		iTextSize = 0;
	} else if ( iTextSize < 0 ) {
		iTextSize = (int)strlen(sText);
	}
	if ( (iTextSize < 0) || (iTextSize > (1024 * 1024)) ) {
		g_xge.iInputEventDroppedCount++;
		return 0;
	}
	pItem->tEvent.iTextSize = iTextSize;
	if ( iTextSize < XGE_INPUT_EVENT_INLINE_TEXT_CAPACITY ) {
		if ( iTextSize > 0 ) memcpy(pItem->sInlineText, sText, (size_t)iTextSize);
		pItem->sInlineText[iTextSize] = '\0';
		pItem->tEvent.sText = pItem->sInlineText;
	} else {
		pItem->sHeapText = (char*)xrtMalloc((size_t)iTextSize + 1u);
		if ( pItem->sHeapText == NULL ) {
			__xgeInputQueueItemFree(pItem);
			g_xge.iInputEventDroppedCount++;
			return 0;
		}
		memcpy(pItem->sHeapText, sText, (size_t)iTextSize);
		pItem->sHeapText[iTextSize] = '\0';
		pItem->tEvent.sText = pItem->sHeapText;
	}
	g_xge.iInputEventQueueCount++;
	return 1;
}

static int __xgeInputEventQueuePush(const xge_input_event_t* pEvent)
{
	return __xgeInputEventQueuePushOwned(pEvent, 0);
}

static void __xgeInputEventQueueReset(void)
{
	int i;

	for ( i = 0; i < g_xge.iInputEventQueueCount; i++ ) {
		int iIndex = (g_xge.iInputEventQueueHead + i) % g_xge.iInputEventQueueCapacity;
		__xgeInputQueueItemFree(&g_xge.pInputEventQueue[iIndex]);
	}
	g_xge.iInputEventQueueHead = 0;
	g_xge.iInputEventQueueCount = 0;
}

static void __xgeInputEventQueueUnit(void)
{
	__xgeInputEventQueueReset();
	if ( g_xge.pInputEventQueue != NULL ) {
		xrtFree(g_xge.pInputEventQueue);
		g_xge.pInputEventQueue = NULL;
	}
	if ( g_xge.sInputEventText != NULL ) {
		xrtFree(g_xge.sInputEventText);
		g_xge.sInputEventText = NULL;
	}
	g_xge.iInputEventQueueCapacity = 0;
}

static int __xgeImeQueueReserve(int iCapacity)
{
	xge_ime_queue_item_t* pNew;
	int iNewCapacity;

	if ( iCapacity <= g_xge.iImeQueueCapacity ) return 1;
	iNewCapacity = (g_xge.iImeQueueCapacity > 0) ? g_xge.iImeQueueCapacity * 2 : 16;
	while ( iNewCapacity < iCapacity ) iNewCapacity *= 2;
	pNew = (xge_ime_queue_item_t*)xrtRealloc(g_xge.pImeQueue, sizeof(*pNew) * (size_t)iNewCapacity);
	if ( pNew == NULL ) return 0;
	memset(pNew + g_xge.iImeQueueCapacity, 0, sizeof(*pNew) * (size_t)(iNewCapacity - g_xge.iImeQueueCapacity));
	g_xge.pImeQueue = pNew;
	g_xge.iImeQueueCapacity = iNewCapacity;
	return 1;
}

static int __xgeImeQueuePushOwnedRangeAttribute(int iType, const char* sText, int iTextSize,
	int iCursor, int iSelectStart, int iSelectEnd,
	int bReplacementRange, int iReplacementStart, int iReplacementEnd,
	int iAttribute, uint64_t owner)
{
	xge_ime_queue_item_t* pItem;
	xge_input_event_t tInput;
	char* sCopy;

	if ( sText == NULL ) sText = "";
	if ( iTextSize < 0 ) iTextSize = (int)strlen(sText);
	if ( iTextSize < 0 || iTextSize > (1024 * 1024) ) return 0;
	if ( !__xgeImeQueueReserve(g_xge.iImeQueueCount + 1) ) return 0;
	sCopy = (char*)xrtMalloc((size_t)iTextSize + 1u);
	if ( sCopy == NULL ) return 0;
	if ( iTextSize > 0 ) memcpy(sCopy, sText, (size_t)iTextSize);
	sCopy[iTextSize] = '\0';
	memset(&tInput, 0, sizeof(tInput));
	tInput.iSize = sizeof(tInput);
	tInput.iType = iType;
	tInput.iFlags = XGE_INPUT_EVENT_FLAG_NATIVE_IME;
	tInput.sText = sText;
	tInput.iTextSize = iTextSize;
	tInput.iCursor = (iCursor >= 0) ? iCursor : iTextSize;
	tInput.iSelectStart = (iSelectStart >= 0) ? iSelectStart : tInput.iCursor;
	tInput.iSelectEnd = (iSelectEnd >= 0) ? iSelectEnd : tInput.iCursor;
	tInput.bReplacementRange = bReplacementRange != 0;
	tInput.iReplacementStart = iReplacementStart;
	tInput.iReplacementEnd = iReplacementEnd;
	tInput.iAttribute = iAttribute;
	if ( !__xgeInputEventQueuePushOwned(&tInput, owner) ) {
		xrtFree(sCopy);
		return 0;
	}
	pItem = &g_xge.pImeQueue[g_xge.iImeQueueCount++];
	pItem->tInfo = (xge_ime_event_info_t){
		.iSize = sizeof(pItem->tInfo), .iType = iType,
		.iSequence = g_xge.iInputEventSequence, .iTextSize = iTextSize,
		.iCursor = tInput.iCursor, .iSelectStart = tInput.iSelectStart,
		.iSelectEnd = tInput.iSelectEnd, .bReplacementRange = tInput.bReplacementRange,
		.iReplacementStart = iReplacementStart, .iReplacementEnd = iReplacementEnd,
		.iAttribute = iAttribute
	};
	pItem->sText = sCopy;
	return 1;
}

static int __xgeImeQueuePushOwnedRange(int iType, const char* sText, int iTextSize,
	int iCursor, int iSelectStart, int iSelectEnd,
	int bReplacementRange, int iReplacementStart, int iReplacementEnd, uint64_t owner)
{
	return __xgeImeQueuePushOwnedRangeAttribute(iType, sText, iTextSize,
		iCursor, iSelectStart, iSelectEnd, bReplacementRange,
		iReplacementStart, iReplacementEnd, XGE_IME_ATTRIBUTE_NONE, owner);
}

static int __xgeImeQueuePushRange(int iType, const char* sText, int iTextSize,
	int iCursor, int iSelectStart, int iSelectEnd,
	int bReplacementRange, int iReplacementStart, int iReplacementEnd)
{
	return __xgeImeQueuePushOwnedRange(iType, sText, iTextSize,
		iCursor, iSelectStart, iSelectEnd, bReplacementRange,
		iReplacementStart, iReplacementEnd, g_xge.iImeFocusOwner);
}

static int __xgeImeQueuePush(int iType, const char* sText, int iTextSize,
	int iCursor, int iSelectStart, int iSelectEnd)
{
	return __xgeImeQueuePushRange(iType, sText, iTextSize,
		iCursor, iSelectStart, iSelectEnd, 0, 0, 0);
}


#if defined(_WIN32) || defined(_WIN64)
#include "xge_ime_win32_tsf.c"
#endif

int xgeKeyDown(int iKey)
{
	if ( (iKey < 0) || (iKey >= XGE_KEY_COUNT) ) {
		return 0;
	}
	if ( g_xge.arrKeyConsumed[iKey] ) {
		return 0;
	}
	return g_xge.arrKeyDown[iKey] ? 1 : 0;
}

int xgeKeyPressed(int iKey)
{
	if ( (iKey < 0) || (iKey >= XGE_KEY_COUNT) ) {
		return 0;
	}
	if ( g_xge.arrKeyConsumed[iKey] ) {
		return 0;
	}
	return g_xge.arrKeyPressed[iKey] ? 1 : 0;
}

int xgeKeyRepeated(int iKey)
{
	if ( (iKey < 0) || (iKey >= XGE_KEY_COUNT) ) {
		return 0;
	}
	if ( g_xge.arrKeyConsumed[iKey] ) {
		return 0;
	}
	return g_xge.arrKeyRepeated[iKey] ? 1 : 0;
}

int xgeKeyReleased(int iKey)
{
	if ( (iKey < 0) || (iKey >= XGE_KEY_COUNT) ) {
		return 0;
	}
	if ( g_xge.arrKeyConsumed[iKey] ) {
		return 0;
	}
	return g_xge.arrKeyReleased[iKey] ? 1 : 0;
}

void xgeInputConsumeKey(int iKey)
{
	if ( (iKey < 0) || (iKey >= XGE_KEY_COUNT) ) {
		return;
	}
	g_xge.arrKeyConsumed[iKey] = 1;
}

int xgeInputKeyConsumed(int iKey)
{
	if ( (iKey < 0) || (iKey >= XGE_KEY_COUNT) ) {
		return 0;
	}
	return g_xge.arrKeyConsumed[iKey] ? 1 : 0;
}

void xgeMouseGet(float* pX, float* pY)
{
	if ( pX != NULL ) {
		*pX = g_xge.fMouseX;
	}
	if ( pY != NULL ) {
		*pY = g_xge.fMouseY;
	}
}

void xgeMouseGetDelta(float* pDX, float* pDY)
{
	if ( pDX != NULL ) {
		*pDX = g_xge.fMouseDX;
	}
	if ( pDY != NULL ) {
		*pDY = g_xge.fMouseDY;
	}
}

void xgeMouseGetWheel(float* pX, float* pY)
{
	if ( pX != NULL ) {
		*pX = g_xge.fMouseWheelX;
	}
	if ( pY != NULL ) {
		*pY = g_xge.fMouseWheelY;
	}
}

int xgeMouseDown(int iButton)
{
	return (g_xge.iMouseButtons & (unsigned int)iButton) ? 1 : 0;
}

uint32_t xgeTextGet(void)
{
	return __xgeTextPop();
}

/* Remove a queue item and transfer its counted text to the caller. */
static char* __xgeImeQueueTake(int iIndex)
{
	xge_ime_queue_item_t* pItem = &g_xge.pImeQueue[iIndex];
	char* sText = pItem->sText;
	g_xge.iImeQueueCount--;
	int iTrailing = g_xge.iImeQueueCount - iIndex;
	if ( iTrailing > 0 ) {
		memmove(pItem, pItem + 1, sizeof(*pItem) * (size_t)iTrailing);
	}
	memset(&g_xge.pImeQueue[g_xge.iImeQueueCount], 0, sizeof(*g_xge.pImeQueue));
	return sText;
}

static void __xgeInputDiscardLegacyIme(uint64_t iSequence)
{
	int iCount = g_xge.iImeQueueCount;
	if ( iCount == 0 ) return;
	uint64_t iLatest = g_xge.iInputEventSequence;
	uint64_t iAge = iLatest - iSequence;
	uint64_t iHeadAge = iLatest - g_xge.pImeQueue[0].tInfo.iSequence;
	if ( iHeadAge < iAge ) return;
	if ( iHeadAge == iAge ) {
		xrtFree(__xgeImeQueueTake(0));
		return;
	}

	/* The ordered queue resets each frame. Older legacy events may still
	 * precede the matching sequence. Unsigned ages also handle wraparound. */
	int iLow = 1;
	int iHigh = iCount;
	while ( iLow < iHigh ) {
		int iMid = iLow + (iHigh - iLow) / 2;
		if ( iLatest - g_xge.pImeQueue[iMid].tInfo.iSequence > iAge ) iLow = iMid + 1;
		else iHigh = iMid;
	}
	if ( iLow < iCount && g_xge.pImeQueue[iLow].tInfo.iSequence == iSequence ) {
		xrtFree(__xgeImeQueueTake(iLow));
	}
}

static void __xgeInputEventConsume(xge_input_queue_item_t* pItem)
{
	int iType = pItem->tEvent.iType;
	uint32_t iCodepoint = pItem->tEvent.iCodepoint;
	uint64_t iSequence = pItem->tEvent.iSequence;
	uint32_t iFlags = pItem->tEvent.iFlags;
	g_xge.iInputImeOwner = pItem->iImeOwner;
	__xgeInputQueueItemFree(pItem);
	g_xge.iInputEventQueueHead = (g_xge.iInputEventQueueHead + 1) % g_xge.iInputEventQueueCapacity;
	g_xge.iInputEventQueueCount--;
	if ( (iType == XGE_EVENT_TEXT) && (g_xge.iTextQueueCount > 0) &&
	     (g_xge.arrTextQueue[g_xge.iTextQueueHead] == iCodepoint) ) {
		(void)__xgeTextPop();
	} else if ( (iFlags & (XGE_INPUT_EVENT_FLAG_NATIVE_IME | XGE_INPUT_EVENT_FLAG_SYNTHETIC)) ==
	            XGE_INPUT_EVENT_FLAG_NATIVE_IME ) {
		__xgeInputDiscardLegacyIme(iSequence);
	}
}

int xgeInputEventGet(xge_input_event_t* pEvent)
{
	if ( pEvent == NULL ) return XGE_ERROR_INVALID_ARGUMENT;
	if ( g_xge.sInputEventText != NULL ) {
		xrtFree(g_xge.sInputEventText);
		g_xge.sInputEventText = NULL;
	}
	memset(pEvent, 0, sizeof(*pEvent));
	pEvent->iSize = sizeof(*pEvent);
	pEvent->sText = "";
	g_xge.iInputImeOwner = 0;
	if ( g_xge.iInputEventQueueCount <= 0 ) return 0;
	xge_input_queue_item_t* pItem = &g_xge.pInputEventQueue[g_xge.iInputEventQueueHead];
	*pEvent = pItem->tEvent;
	int iTextSize = pEvent->iTextSize;
	const char* sText = pEvent->sText;
	if ( pItem->sHeapText != NULL ) {
		g_xge.sInputEventText = pItem->sHeapText;
		pItem->sHeapText = NULL;
		pEvent->sText = g_xge.sInputEventText;
	} else if ( (sText != NULL) && (iTextSize > 0) ) {
		memcpy(g_xge.sInputEventInlineText, sText, (size_t)iTextSize);
		g_xge.sInputEventInlineText[iTextSize] = '\0';
		pEvent->sText = g_xge.sInputEventInlineText;
	} else {
		g_xge.sInputEventInlineText[0] = '\0';
		pEvent->sText = g_xge.sInputEventInlineText;
	}
	__xgeInputEventConsume(pItem);
	return 1;
}

int xgeInputEventPost(const xge_input_event_t* pEvent)
{
	xge_input_event_t tEvent;

	if ( pEvent == NULL ) return XGE_ERROR_INVALID_ARGUMENT;
	if ( !g_xge.bInitialized ) return XGE_ERROR_NOT_INITIALIZED;
	if ( (pEvent->iSize != 0u) && (pEvent->iSize < sizeof(*pEvent)) ) return XGE_ERROR_INVALID_ARGUMENT;
	switch ( pEvent->iType ) {
	case XGE_EVENT_KEY_DOWN:
	case XGE_EVENT_KEY_UP:
	case XGE_EVENT_TEXT:
	case XGE_EVENT_MOUSE_DOWN:
	case XGE_EVENT_MOUSE_UP:
	case XGE_EVENT_MOUSE_MOVE:
	case XGE_EVENT_MOUSE_WHEEL:
	case XGE_EVENT_MOUSE_CANCEL:
	case XGE_EVENT_TOUCH_BEGIN:
	case XGE_EVENT_TOUCH_MOVE:
	case XGE_EVENT_TOUCH_END:
	case XGE_EVENT_TOUCH_CANCEL:
	case XGE_EVENT_IME_START:
	case XGE_EVENT_IME_UPDATE:
	case XGE_EVENT_IME_COMMIT:
	case XGE_EVENT_IME_END:
	case XGE_EVENT_IME_CANDIDATE_START:
	case XGE_EVENT_IME_CANDIDATE_UPDATE:
	case XGE_EVENT_IME_CANDIDATE_END:
		break;
	default:
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	tEvent = *pEvent;
	if ( (tEvent.sText == NULL) && (tEvent.iTextSize > 0) ) return XGE_ERROR_INVALID_ARGUMENT;
	if ( tEvent.iTextSize > (1024 * 1024) ) return XGE_ERROR_INVALID_ARGUMENT;
	tEvent.iSize = sizeof(tEvent);
	tEvent.iFlags |= XGE_INPUT_EVENT_FLAG_SYNTHETIC;
	return __xgeInputEventQueuePush(&tEvent) ? XGE_OK : XGE_ERROR_OUT_OF_MEMORY;
}

int xgeInputEventRead(xge_input_event_info_t* pInfo, void* pText, size_t iCapacity)
{
	if ( pInfo == NULL || (pText == NULL && iCapacity != 0) ) return XGE_ERROR_INVALID_ARGUMENT;
	int iRet = __xgeGraphicsWindowAccess(&g_xgeGraphicsLifetime);
	if ( iRet != XGE_OK ) return iRet;
	if ( g_xge.iInputEventQueueCount <= 0 ) {
		*pInfo = (xge_input_event_info_t){ .iSize = sizeof(*pInfo) };
		g_xge.iInputImeOwner = 0;
		return XGE_INPUT_READ_EMPTY;
	}
	xge_input_queue_item_t* pItem = &g_xge.pInputEventQueue[g_xge.iInputEventQueueHead];
	const xge_input_event_t* e = &pItem->tEvent;
	*pInfo = (xge_input_event_info_t){
		.iSize = sizeof(*pInfo), .iType = e->iType, .iFlags = e->iFlags,
		.iSequence = e->iSequence, .fTime = e->fTime,
		.iKey = e->iKey, .iNativeKey = e->iNativeKey, .iScanCode = e->iScanCode,
		.iModifiers = e->iModifiers, .iPointerId = e->iPointerId,
		.iButton = e->iButton, .iButtons = e->iButtons,
		.fX = e->fX, .fY = e->fY, .fDX = e->fDX, .fDY = e->fDY,
		.iCodepoint = e->iCodepoint, .iTextSize = e->iTextSize,
		.iCursor = e->iCursor, .iSelectStart = e->iSelectStart, .iSelectEnd = e->iSelectEnd,
		.bReplacementRange = e->bReplacementRange, .iReplacementStart = e->iReplacementStart,
		.iReplacementEnd = e->iReplacementEnd, .iAttribute = e->iAttribute
	};
	size_t iBytes = (size_t)e->iTextSize;
	if ( iBytes > iCapacity ) return XGE_INPUT_READ_NEED_BUFFER;
	if ( iBytes != 0 ) memcpy(pText, e->sText, iBytes);
	__xgeInputEventConsume(pItem);
	return XGE_INPUT_READ_READY;
}

int xgeInputEventPostData(const xge_input_event_info_t* pInfo, const void* pText, size_t iTextSize)
{
	if ( pInfo == NULL || (pText == NULL && iTextSize != 0) ||
	     (pInfo->iSize != 0 && pInfo->iSize < sizeof(*pInfo)) ||
	     iTextSize > (1024 * 1024) ) return XGE_ERROR_INVALID_ARGUMENT;
	int iRet = __xgeGraphicsWindowAccess(&g_xgeGraphicsLifetime);
	if ( iRet != XGE_OK ) return iRet;
	xge_input_event_t event = {
		.iSize = sizeof(event), .iType = pInfo->iType, .iFlags = pInfo->iFlags, .fTime = pInfo->fTime,
		.iKey = pInfo->iKey, .iNativeKey = pInfo->iNativeKey, .iScanCode = pInfo->iScanCode,
		.iModifiers = pInfo->iModifiers, .iPointerId = pInfo->iPointerId,
		.iButton = pInfo->iButton, .iButtons = pInfo->iButtons,
		.fX = pInfo->fX, .fY = pInfo->fY, .fDX = pInfo->fDX, .fDY = pInfo->fDY,
		.iCodepoint = pInfo->iCodepoint, .sText = (const char*)pText, .iTextSize = (int)iTextSize,
		.iCursor = pInfo->iCursor, .iSelectStart = pInfo->iSelectStart, .iSelectEnd = pInfo->iSelectEnd,
		.bReplacementRange = pInfo->bReplacementRange, .iReplacementStart = pInfo->iReplacementStart,
		.iReplacementEnd = pInfo->iReplacementEnd, .iAttribute = pInfo->iAttribute
	};
	return xgeInputEventPost(&event);
}

int xgeInputEventPendingCount(void)
{
	return g_xge.iInputEventQueueCount;
}

uint64_t xgeInputEventDroppedCount(void)
{
	return g_xge.iInputEventDroppedCount;
}

int xgeImeEventGet(xge_ime_event_t* pEvent)
{
	if ( pEvent == NULL ) return XGE_ERROR_INVALID_ARGUMENT;
	if ( g_xge.sImeEventText != NULL ) {
		xrtFree(g_xge.sImeEventText);
		g_xge.sImeEventText = NULL;
	}
	memset(pEvent, 0, sizeof(*pEvent));
	pEvent->iSize = sizeof(*pEvent);
	pEvent->sText = "";
	if ( g_xge.iImeQueueCount <= 0 ) {
		return 0;
	}
	const xge_ime_event_info_t tInfo = g_xge.pImeQueue[0].tInfo;
	g_xge.sImeEventText = __xgeImeQueueTake(0);
	pEvent->iType = tInfo.iType;
	pEvent->sText = (g_xge.sImeEventText != NULL) ? g_xge.sImeEventText : "";
	pEvent->iTextSize = tInfo.iTextSize;
	pEvent->iCursor = tInfo.iCursor;
	pEvent->iSelectStart = tInfo.iSelectStart;
	pEvent->iSelectEnd = tInfo.iSelectEnd;
	pEvent->bReplacementRange = tInfo.bReplacementRange;
	pEvent->iReplacementStart = tInfo.iReplacementStart;
	pEvent->iReplacementEnd = tInfo.iReplacementEnd;
	pEvent->iAttribute = tInfo.iAttribute;
	return 1;
}

int xgeImeEventRead(xge_ime_event_info_t* pInfo, void* pText, size_t iCapacity)
{
	if ( pInfo == NULL || (pText == NULL && iCapacity != 0) ) return XGE_ERROR_INVALID_ARGUMENT;
	int iRet = __xgeGraphicsWindowAccess(&g_xgeGraphicsLifetime);
	if ( iRet != XGE_OK ) return iRet;
	if ( g_xge.iImeQueueCount == 0 ) {
		*pInfo = (xge_ime_event_info_t){ .iSize = sizeof(*pInfo) };
		return XGE_INPUT_READ_EMPTY;
	}
	const xge_ime_queue_item_t* pItem = &g_xge.pImeQueue[0];
	*pInfo = pItem->tInfo;
	size_t iBytes = (size_t)pInfo->iTextSize;
	if ( iBytes > iCapacity ) return XGE_INPUT_READ_NEED_BUFFER;
	if ( iBytes != 0 ) memcpy(pText, pItem->sText, iBytes);
	xrtFree(__xgeImeQueueTake(0));
	return XGE_INPUT_READ_READY;
}

int xgeImeGetEnabled(void)
{
#if defined(_WIN32) || defined(_WIN64)
	return g_xgeWin32Ime.bEnabled ? 1 : 0;
#else
	return 1;
#endif
}

int xgeImeSetEnabled(int bEnabled)
{
#if defined(_WIN32) || defined(_WIN64)
	if ( g_xge.bInitialized == 0 ) {
		return XGE_ERROR_NOT_INITIALIZED;
	}
	if ( !bEnabled ) __xgeImeWin32AbortComposition();
	g_xgeWin32Ime.bEnabled = bEnabled ? 1 : 0;
	__xgeTsfSetFocus(g_xgeWin32Ime.bEnabled && GetFocus() == g_xgeWin32Ime.hWnd);
	return XGE_OK;
#else
	(void)bEnabled;
	return XGE_ERROR_UNSUPPORTED;
#endif
}

int xgeImeGetMode(void)
{
	return g_xge.iImeMode;
}

int xgeImeSetMode(int iMode)
{
	if ( iMode < XGE_IME_MODE_NATIVE || iMode > XGE_IME_MODE_FULL ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
#if defined(_WIN32) || defined(_WIN64)
	if ( g_xge.bInitialized == 0 ) return XGE_ERROR_NOT_INITIALIZED;
	if ( g_xge.iImeMode != iMode ) __xgeImeWin32AbortComposition();
	g_xge.iImeMode = iMode;
	if ( !g_xge.bSokolRunning ) return XGE_OK;
	g_xgeWin32Ime.iMode = iMode;
	__xgeTsfSetFocus(g_xgeWin32Ime.bEnabled && GetFocus() == g_xgeWin32Ime.hWnd);
	return (iMode == XGE_IME_MODE_NATIVE || g_xgeWin32Ime.bTsfInitialized) ? XGE_OK : XGE_ERROR_UNSUPPORTED;
#else
	g_xge.iImeMode = iMode;
	return (iMode == XGE_IME_MODE_NATIVE) ? XGE_OK : XGE_ERROR_UNSUPPORTED;
#endif
}

int xgeImeSetCandidatePresenterReady(int bReady)
{
#if defined(_WIN32) || defined(_WIN64)
	return __xgeImeWin32SetCandidatePresenterReady(bReady);
#else
	(void)bReady;
	return XGE_ERROR_UNSUPPORTED;
#endif
}

int xgeImeSetCandidateRect(xge_rect_t tRect)
{
	if ( tRect.fW < 0.0f || tRect.fH < 0.0f ) return XGE_ERROR_INVALID_ARGUMENT;
#if defined(_WIN32) || defined(_WIN64)
	return __xgeImeWin32SetCandidateRect(tRect);
#else
	(void)tRect;
	return XGE_ERROR_UNSUPPORTED;
#endif
}

int xgeImeGetCandidateRect(xge_rect_t* pRect)
{
	if ( pRect == NULL ) return XGE_ERROR_INVALID_ARGUMENT;
#if defined(_WIN32) || defined(_WIN64)
	if ( !g_xgeWin32Ime.bHasCandidateRect ) return XGE_ERROR_FILE_NOT_FOUND;
	*pRect = g_xgeWin32Ime.tCandidateRect;
	return XGE_OK;
#else
	memset(pRect, 0, sizeof(*pRect));
	return XGE_ERROR_UNSUPPORTED;
#endif
}

int xgeImeSetTextClient(const xge_ime_text_client_t* pClient)
{
#if defined(_WIN32) || defined(_WIN64)
	return __xgeImeWin32SetTextClient(pClient);
#else
	(void)pClient;
	return XGE_ERROR_UNSUPPORTED;
#endif
}

int xgeImeSetTextClientOwned(xge_ime_text_output_proc proc, void* user,
	const xge_callback_owner_t* owner)
{
#if defined(_WIN32) || defined(_WIN64)
	return __xgeImeWin32SetTextClientOwned(proc, user, owner);
#else
	(void)proc; (void)user; (void)owner;
	return XGE_ERROR_UNSUPPORTED;
#endif
}

#if !defined(_WIN32) && !defined(_WIN64)
int xgeImeTextOutputSet(xge_ime_text_output_t* output, const char* text,
	int textSize, int selectionStart, int selectionEnd,
	int documentOffset, int documentSize, uint32_t revision)
{
	(void)output; (void)text; (void)textSize; (void)selectionStart; (void)selectionEnd;
	(void)documentOffset; (void)documentSize; (void)revision;
	return XGE_ERROR_UNSUPPORTED;
}
#endif

int xgeImeRefreshTextClient(void)
{
#if defined(_WIN32) || defined(_WIN64)
	return __xgeImeWin32RefreshTextClient();
#else
	return XGE_ERROR_UNSUPPORTED;
#endif
}

int xgeImeCandidateGetInfo(xge_ime_candidate_info_t* pInfo)
{
	if ( pInfo == NULL ) return XGE_ERROR_INVALID_ARGUMENT;
#if defined(_WIN32) || defined(_WIN64)
	return __xgeImeWin32CandidateGetInfo(pInfo);
#else
	memset(pInfo, 0, sizeof(*pInfo));
	pInfo->iSize = sizeof(*pInfo);
	return XGE_ERROR_UNSUPPORTED;
#endif
}

int xgeImeCandidateGetText(int iIndex, char* sText, int iCapacity)
{
#if defined(_WIN32) || defined(_WIN64)
	return __xgeImeWin32CandidateGetText(iIndex, sText, iCapacity);
#else
	(void)iIndex; (void)sText; (void)iCapacity;
	return XGE_ERROR_UNSUPPORTED;
#endif
}

int xgeImeCandidateSelect(int iIndex)
{
#if defined(_WIN32) || defined(_WIN64)
	return __xgeImeWin32CandidateSelect(iIndex);
#else
	(void)iIndex;
	return XGE_ERROR_UNSUPPORTED;
#endif
}

int xgeImeCandidateFinalize(void)
{
#if defined(_WIN32) || defined(_WIN64)
	return __xgeImeWin32CandidateFinalize();
#else
	return XGE_ERROR_UNSUPPORTED;
#endif
}

int xgeTouchGetCount(void)
{
	return g_xge.iTouchCount;
}

int xgeTouchGet(int iIndex, xge_touch_point_t* pPoint)
{
	if ( (iIndex < 0) || (iIndex >= g_xge.iTouchCount) || (pPoint == NULL) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	*pPoint = g_xge.arrTouches[iIndex];
	return XGE_OK;
}

int xgeTouchFind(uint64_t iId, xge_touch_point_t* pPoint)
{
	int iIndex;

	if ( pPoint == NULL ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	iIndex = __xgeTouchFindIndex(iId);
	if ( iIndex < 0 ) {
		return XGE_ERROR_FILE_NOT_FOUND;
	}
	*pPoint = g_xge.arrTouches[iIndex];
	return XGE_OK;
}

int xgeGamepadConnected(int iGamepad)
{
	if ( (iGamepad < 0) || (iGamepad >= XGE_GAMEPAD_MAX) ) {
		return 0;
	}
	return g_xge.arrGamepads[iGamepad].bConnected ? 1 : 0;
}

int xgeGamepadGetState(int iGamepad, xge_gamepad_state_t* pState)
{
	if ( (iGamepad < 0) || (iGamepad >= XGE_GAMEPAD_MAX) || (pState == NULL) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	*pState = g_xge.arrGamepads[iGamepad];
	return XGE_OK;
}

int xgeGamepadButtonDown(int iGamepad, uint32_t iButton)
{
	if ( (iGamepad < 0) || (iGamepad >= XGE_GAMEPAD_MAX) ) {
		return 0;
	}
	return (g_xge.arrGamepads[iGamepad].iButtons & iButton) ? 1 : 0;
}

int xgeGamepadButtonPressed(int iGamepad, uint32_t iButton)
{
	if ( (iGamepad < 0) || (iGamepad >= XGE_GAMEPAD_MAX) ) {
		return 0;
	}
	return (g_xge.arrGamepads[iGamepad].iButtonsPressed & iButton) ? 1 : 0;
}

int xgeGamepadButtonReleased(int iGamepad, uint32_t iButton)
{
	if ( (iGamepad < 0) || (iGamepad >= XGE_GAMEPAD_MAX) ) {
		return 0;
	}
	return (g_xge.arrGamepads[iGamepad].iButtonsReleased & iButton) ? 1 : 0;
}

float xgeGamepadAxis(int iGamepad, int iAxis)
{
	if ( (iGamepad < 0) || (iGamepad >= XGE_GAMEPAD_MAX) || (iAxis < 0) || (iAxis >= XGE_GAMEPAD_AXIS_COUNT) ) {
		return 0.0f;
	}
	return g_xge.arrGamepads[iGamepad].arrAxes[iAxis];
}

int xgeGamepadSetConnected(int iGamepad, int bConnected)
{
	xge_event_t tEvent;
	int bWasConnected;

	if ( (iGamepad < 0) || (iGamepad >= XGE_GAMEPAD_MAX) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	bConnected = bConnected ? 1 : 0;
	bWasConnected = g_xge.arrGamepads[iGamepad].bConnected ? 1 : 0;
	if ( bWasConnected == bConnected ) {
		return XGE_OK;
	}
	g_xge.tPlatformRuntime.iGamepadEventCount++;
	memset(&g_xge.arrGamepads[iGamepad], 0, sizeof(g_xge.arrGamepads[iGamepad]));
	g_xge.arrGamepads[iGamepad].bConnected = bConnected;
	memset(&tEvent, 0, sizeof(tEvent));
	tEvent.iType = bConnected ? XGE_EVENT_GAMEPAD_CONNECTED : XGE_EVENT_GAMEPAD_DISCONNECTED;
	tEvent.iParam1 = iGamepad;
	tEvent.pData = &g_xge.arrGamepads[iGamepad];
	xgeSceneDispatchEvent(&tEvent);
	return XGE_OK;
}

int xgeGamepadSetState(int iGamepad, const xge_gamepad_state_t* pState)
{
	xge_gamepad_state_t* pDst;
	uint32_t iOldButtons;
	uint32_t iNewButtons;

	if ( (iGamepad < 0) || (iGamepad >= XGE_GAMEPAD_MAX) || (pState == NULL) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	if ( pState->bConnected == 0 ) {
		return xgeGamepadSetConnected(iGamepad, 0);
	}
	if ( g_xge.arrGamepads[iGamepad].bConnected == 0 ) {
		xgeGamepadSetConnected(iGamepad, 1);
	}
	pDst = &g_xge.arrGamepads[iGamepad];
	iOldButtons = pDst->iButtons;
	iNewButtons = pState->iButtons;
	pDst->bConnected = 1;
	g_xge.tPlatformRuntime.iGamepadEventCount++;
	pDst->iButtons = iNewButtons;
	pDst->iButtonsPressed |= (iNewButtons & ~iOldButtons);
	pDst->iButtonsReleased |= (iOldButtons & ~iNewButtons);
	memcpy(pDst->arrAxes, pState->arrAxes, sizeof(pDst->arrAxes));
	return XGE_OK;
}
