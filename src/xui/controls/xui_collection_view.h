#ifndef XUI_COLLECTION_VIEW_H
#define XUI_COLLECTION_VIEW_H

#include "xui_internal.h"

/* ScrollFrame already sets up a clipped, absolute, non-focusable viewport.
 * The caller owns the part from creation through any control-specific setup. */
static inline int xuiCollectionCreateFrame(xui_widget pOwner, xui_widget* ppFrame, xui_widget* ppViewport,
	const xui_scroll_frame_desc_t* pDesc, xui_scroll_frame_change_proc onChange,
	xui_widget_cache_render_proc onRender)
{
	int iRet = xuiInternalScrollFrameCreatePart(pOwner, ppFrame, pDesc);
	if ( iRet != XUI_OK ) return iRet;
	xui_widget pFrame = *ppFrame;
	iRet = xuiInternalWidgetInsertPart(pOwner, pOwner, pFrame, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFlowMode(pFrame, XUI_FLOW_BLOCK);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetSizeMode(pFrame, XUI_SIZE_FILL, XUI_SIZE_FILL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetAlign(pFrame, XUI_ALIGN_STRETCH, XUI_ALIGN_STRETCH);
	if ( iRet != XUI_OK ) return iRet;

	*ppViewport = xuiScrollFrameGetViewportWidget(pFrame);
	if ( !*ppViewport ) return XUI_ERROR_NOT_INITIALIZED;
	xui_cache_policy_t tPolicy = {
		.iSize = sizeof(tPolicy), .iPolicy = XUI_CACHE_POLICY_SELF, .iFlags = XUI_CACHE_CLEAR_ON_UPDATE
	};
	iRet = xuiScrollFrameSetChange(pFrame, onChange, pOwner);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetCachePolicy(*ppViewport, &tPolicy);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetCacheRenderCallback(*ppViewport, onRender, pOwner);
	return iRet;
}

/* A scroll frame consumes the wheel before it bubbles to its owner. Use the
 * dispatched coordinates, not a later pointer position from the input queue.
 * Ignore notifications from other frames changed by an application callback. */
static inline const xui_event_t* xuiCollectionWheel(xui_widget pFrame)
{
	const xui_event_t* pEvent = pFrame->pContext->pInputDispatchEvent;
	if ( !pEvent || pEvent->iType != XUI_EVENT_POINTER_WHEEL ||
	     pEvent->iPointerType != XUI_POINTER_TYPE_MOUSE ) return NULL;
	for ( xui_widget p = pEvent->pTarget; p; p = p->pParent ) {
		if ( p == pFrame ) return pEvent;
	}
	return NULL;
}

static inline bool xuiCollectionContains(xui_rect_t tRect, double fX, double fY)
{
	return fX >= tRect.fX && fX < tRect.fX + tRect.fW &&
	       fY >= tRect.fY && fY < tRect.fY + tRect.fH;
}

static inline xui_rect_t xuiCollectionViewport(xui_widget pFrame, xui_rect_t tViewport)
{
	xui_rect_t tFrame = xuiWidgetGetRect(pFrame);
	tViewport.fX += tFrame.fX;
	tViewport.fY += tFrame.fY;
	return tViewport;
}

static inline int xuiCollectionInvalidate(xui_widget pWidget, xui_widget pViewport, uint32_t iExtra)
{
	uint32_t iPaint = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	if ( pViewport ) {
		int iRet = xuiWidgetInvalidate(pViewport, iPaint);
		if ( iRet != XUI_OK ) return iRet;
	}
	return xuiWidgetInvalidate(pWidget, iExtra | iPaint);
}

static inline int xuiCollectionFill(xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	return (iColor & 0xffu) ? xuiInternalDrawRectFill(pDraw, tRect, iColor) : XUI_OK;
}

static inline int xuiCollectionStroke(xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	if ( fWidth <= 0 || !(iColor & 0xffu) ) return XUI_OK;
	return xuiInternalDrawRectStroke(pDraw, tRect, fWidth, iColor);
}

#endif
