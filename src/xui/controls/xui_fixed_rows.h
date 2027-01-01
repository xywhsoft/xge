#ifndef XUI_FIXED_ROWS_H
#define XUI_FIXED_ROWS_H

#include "xui_collection_view.h"

/* Round the same boundary for both neighbours. Subtract scroll in double
 * before snapping so large virtual indices keep their low pixels. */
static inline int xuiFixedPixelEdge(double fPosition)
{
	double fEdge = fPosition + 0.5;
	int iEdge = (int)fEdge;
	return iEdge - (iEdge > fEdge);
}

static inline int xuiFixedRowEdge(int i, float fHeight, double fOffset)
{
	return xuiFixedPixelEdge((double)i * fHeight - fOffset);
}

static inline xui_rect_t xuiFixedRowRect(int x, int y, int w, float fHeight, int i, float fOffset)
{
	int iTop = xuiFixedRowEdge(i, fHeight, fOffset);
	return (xui_rect_t){x, y + iTop, w, xuiFixedRowEdge(i + 1, fHeight, fOffset) - iTop};
}

/* Heights are at least one pixel. Rounding can move the hit by one row. */
static inline int xuiFixedRowIndex(int iCount, float fHeight, double fOffset, double fY)
{
	if ( iCount <= 0 || fHeight < 1 || !(fY >= -fOffset) ) return -1;
	double fIndex = (fY + fOffset) / fHeight;
	int i = fIndex >= iCount ? iCount : (int)fIndex;
	if ( fY < xuiFixedRowEdge(i, fHeight, fOffset) ) --i;
	else if ( i < iCount && fY >= xuiFixedRowEdge(i + 1, fHeight, fOffset) ) ++i;
	return i < iCount ? i : -1;
}

/* Page by full rows after snapping. Clamp before adding a large virtual index. */
static inline int xuiFixedRowPage(int count, float height, int viewport, int current, int step)
{
	int rows = xuiFixedRowIndex(count, height, 0, viewport);
	if ( rows < 0 ) rows = count;
	if ( rows < 1 ) rows = 1;
	if ( step < 0 ) return current < rows ? 0 : current - rows;
	return rows >= count - current ? count - 1 : current + rows;
}

static inline int xuiFixedRowHit(xui_widget pFrame, int iCount, float fHeight, float fY)
{
	float fOffset = 0;
	if ( !pFrame || fY < 0 ) return -1;
	(void)xuiScrollFrameGetOffset(pFrame, NULL, &fOffset);
	return xuiFixedRowIndex(iCount, fHeight, fOffset, fY);
}

/* Even a one-pixel row must keep the selection and focus inside its own bounds. */
static inline xui_rect_t xuiFixedRowHighlight(xui_rect_t row)
{
	int w = row.fW > 6 ? row.fW - 6 : 1;
	int h = row.fH > 4 ? row.fH - 4 : 1;
	return (xui_rect_t){row.fX + (row.fW - w) / 2, row.fY + (row.fH - h) / 2, w, h};
}

static inline int xuiFixedRowFill(xui_draw_context draw, xui_rect_t row, int state,
	uint32_t normal, uint32_t hover, uint32_t selected)
{
	if ( !(state & (XUI_LIST_ITEM_SELECTED | XUI_LIST_ITEM_HOVER)) ) return xuiCollectionFill(draw, row, normal);
	return xuiCollectionFill(draw, xuiFixedRowHighlight(row), state & XUI_LIST_ITEM_SELECTED ? selected : hover);
}

static inline int xuiFixedRowFocus(xui_widget widget, xui_draw_context draw, xui_rect_t row, int state, uint32_t color)
{
	if ( (state & (XUI_LIST_ITEM_FOCUS | XUI_LIST_ITEM_DISABLED)) != XUI_LIST_ITEM_FOCUS ||
	     xuiGetFocusWidget(xuiWidgetGetContext(widget)) != widget ) return XUI_OK;
	return xuiCollectionStroke(draw, xuiFixedRowHighlight(row), 1, color);
}

static inline int xuiFixedRowDrawFrame(xui_widget pWidget, xui_draw_context pDraw, float fBorder,
	uint32_t iBackground, uint32_t iBorder, uint32_t iFocus)
{
	xui_rect_t tRect = xuiWidgetGetRect(pWidget);
	tRect.fX = tRect.fY = 0;
	tRect = xuiInternalSnapRect(tRect);
	int iRet = xuiCollectionFill(pDraw, tRect, iBackground);
	if ( iRet == XUI_OK ) iRet = xuiCollectionStroke(pDraw, tRect, fBorder, iBorder);
	if ( iRet == XUI_OK && xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget &&
	     xuiWidgetGetEffectiveEnabled(pWidget) )
		iRet = xuiCollectionStroke(pDraw, tRect, fBorder, iFocus);
	return iRet;
}

static inline xui_rect_t xuiFixedRowViewport(xui_widget pFrame)
{
	return pFrame ? xuiCollectionViewport(pFrame, xuiScrollFrameGetViewportRect(pFrame)) : (xui_rect_t){0};
}

static inline xui_rect_t xuiFixedRowItemRect(xui_widget frame, int count, float height, int index)
{
	if ( index < 0 || index >= count ) return (xui_rect_t){0};
	xui_rect_t view = xuiFixedRowViewport(frame);
	float offset = 0;
	(void)xuiScrollFrameGetOffset(frame, NULL, &offset);
	return xuiFixedRowRect(view.fX, view.fY, view.fW, height, index, offset);
}

static inline int xuiFixedRowHitLocal(xui_widget frame, int count, float height, float x, float y)
{
	xui_rect_t view = xuiFixedRowViewport(frame);
	return xuiCollectionContains(view, x, y) ? xuiFixedRowHit(frame, count, height, y - view.fY) : -1;
}

static inline int xuiFixedRowHitWorld(xui_widget pFrame, xui_widget pViewport, int iCount,
	float fHeight, float fX, float fY)
{
	if ( !pViewport || fHeight <= 0 ) return -1;
	xui_rect_t tView = xuiWidgetGetWorldRect(pViewport);
	/* Captured input can bypass the ancestor clip hit test. */
	if ( !xuiCollectionContains(xuiInternalWidgetVisibleWorldRect(pViewport, tView), fX, fY) ) return -1;
	return xuiFixedRowHit(pFrame, iCount, fHeight, fY - tView.fY);
}

static inline int xuiFixedRowInvalidatePair(xui_widget pWidget, xui_widget pViewport, xui_widget pFrame,
	int iCount, float fHeight, int iOld, int iNew)
{
	if ( !pViewport ) return xuiCollectionInvalidate(pWidget, NULL, 0);
	xui_rect_t tView = xuiWidgetGetRect(pViewport);
	float fOffset = 0;
	if ( fHeight <= 0 || tView.fW <= 0 || tView.fH <= 0 ) return XUI_OK;
	(void)xuiScrollFrameGetOffset(pFrame, NULL, &fOffset);
	/* Neighbours share a snapped edge. Keep distant rows as separate damage. */
	bool adjacent = iOld >= 0 && iOld < iCount && iNew >= 0 && iNew < iCount &&
		(iOld + 1 == iNew || iNew + 1 == iOld);
	if ( adjacent && iNew < iOld ) iOld = iNew;
	for ( int j = 0; j < (adjacent ? 1 : 2); ++j ) {
		int i = j ? iNew : iOld;
		if ( i < 0 || i >= iCount ) continue;
		int top = xuiFixedRowEdge(i, fHeight, fOffset);
		int bottom = xuiFixedRowEdge(i + (adjacent ? 2 : 1), fHeight, fOffset);
		if ( top < 0 ) top = 0;
		if ( bottom > tView.fH ) bottom = tView.fH;
		if ( bottom <= top ) continue;
		int iRet = xuiWidgetInvalidateRect(pViewport, (xui_rect_t){0, top, tView.fW, bottom - top},
			XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

/* Explicit frame requests can cancel a drag and call out, but do not send
 * the scroll notification that normally refreshes the row cache. */
static inline int xuiFixedRowScroll(xui_widget pWidget, xui_widget pFrame,
	float fOffset, const xui_rect_t* pReveal, xui_scroll_frame_change_proc onChange)
{
	xui_context pContext = xuiWidgetGetContext(pWidget);
	float fBefore, fAfter;
	int iRet = xuiScrollFrameGetOffset(pFrame, NULL, &fBefore);
	if ( iRet != XUI_OK ) return iRet;
	/* Before layout a zero-height frame would scroll past the requested row.
	 * Anchor the top whenever the row cannot fit, including repeated reveals. */
	if ( pReveal && pReveal->fH > xuiScrollFrameGetViewportRect(pFrame).fH ) {
		fOffset = pReveal->fY;
		pReveal = NULL;
	}
	xuiInternalOperationEnter(pContext);
	iRet = pReveal ? xuiScrollFrameEnsureRectVisible(pFrame, *pReveal) :
		xuiScrollFrameSetOffset(pFrame, 0, fOffset);
	if ( iRet == XUI_OK && !xuiInternalContextDestroyPending(pContext) &&
	     xuiInternalWidgetIsValid(pWidget) && xuiInternalWidgetIsValid(pFrame) &&
	     xuiScrollFrameGetOffset(pFrame, NULL, &fAfter) == XUI_OK && fBefore != fAfter )
		onChange(pFrame, 0, fAfter, pWidget);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

#endif
