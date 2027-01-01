static int __xgeTouchPhaseFromSokol(sapp_event_type iType)
{
	switch ( iType ) {
		case SAPP_EVENTTYPE_TOUCHES_BEGAN:
			return XGE_TOUCH_BEGIN;
		case SAPP_EVENTTYPE_TOUCHES_MOVED:
			return XGE_TOUCH_MOVE;
		case SAPP_EVENTTYPE_TOUCHES_ENDED:
			return XGE_TOUCH_END;
		case SAPP_EVENTTYPE_TOUCHES_CANCELLED:
			return XGE_TOUCH_CANCEL;
		default:
			return XGE_TOUCH_NONE;
	}
}

static void __xgeTouchResetStationary(void)
{
	int i;

	for ( i = 0; i < g_xge.iTouchCount; i++ ) {
		if ( g_xge.arrTouches[i].bDown ) {
			g_xge.arrTouches[i].iPhase = XGE_TOUCH_STATIONARY;
			g_xge.arrTouches[i].bChanged = 0;
			g_xge.arrTouches[i].fDX = 0.0f;
			g_xge.arrTouches[i].fDY = 0.0f;
		}
	}
}

static int __xgeTouchFindIndex(uint64_t iId)
{
	int i;

	for ( i = 0; i < g_xge.iTouchCount; i++ ) {
		if ( (g_xge.arrTouches[i].bDown != 0) && (g_xge.arrTouches[i].iId == iId) ) {
			return i;
		}
	}
	return -1;
}

static void __xgeTouchRemoveEnded(void)
{
	int i;

	for ( i = 0; i < g_xge.iTouchCount; ) {
		if ( g_xge.arrTouches[i].bDown == 0 ) {
			g_xge.arrTouches[i] = g_xge.arrTouches[g_xge.iTouchCount - 1];
			g_xge.iTouchCount--;
		} else {
			i++;
		}
	}
}

static void __xgeTouchUpdate(const sapp_event* pEvent)
{
	int i;
	int iIndex;
	int iPhase;
	uint64_t iId;
	xge_touch_point_t* pPoint;
	const sapp_touchpoint* pSokolPoint;

	iPhase = __xgeTouchPhaseFromSokol(pEvent->type);
	/* Retire the previous sample even if no frame has occurred since UP. */
	__xgeTouchRemoveEnded();
	__xgeTouchResetStationary();

	for ( i = 0; (i < pEvent->num_touches) && (i < XGE_TOUCH_MAX); i++ ) {
		pSokolPoint = &pEvent->touches[i];
		/* POINTER_DOWN/UP includes the other fingers, which remain stationary. */
		if ( !pSokolPoint->changed ) {
			continue;
		}
		iId = (uint64_t)pSokolPoint->identifier;
		iIndex = __xgeTouchFindIndex(iId);
		if ( iIndex < 0 ) {
			if ( g_xge.iTouchCount >= XGE_TOUCH_MAX ) {
				continue;
			}
			iIndex = g_xge.iTouchCount++;
			memset(&g_xge.arrTouches[iIndex], 0, sizeof(g_xge.arrTouches[iIndex]));
			g_xge.arrTouches[iIndex].iId = iId;
		}

		pPoint = &g_xge.arrTouches[iIndex];
		/* A newly observed contact has no previous sample. Reporting its absolute
		 * position as a delta makes the first drag jump at the origin. */
		if ( (iPhase == XGE_TOUCH_BEGIN) || (pPoint->bDown == 0) ) {
			pPoint->fDX = 0.0f;
			pPoint->fDY = 0.0f;
		} else {
			pPoint->fDX = pSokolPoint->pos_x - pPoint->fX;
			pPoint->fDY = pSokolPoint->pos_y - pPoint->fY;
		}
		pPoint->fX = pSokolPoint->pos_x;
		pPoint->fY = pSokolPoint->pos_y;
		pPoint->iPhase = iPhase;
		pPoint->bChanged = 1;
		pPoint->bDown = ((iPhase == XGE_TOUCH_END) || (iPhase == XGE_TOUCH_CANCEL)) ? 0 : 1;
	}
}
