/* Link-time drawing substitute for suites that omit the XGE translation unit.
 * Native silhouettes and clip restoration are tested in xui_radius_test.c. */
#include "xui_internal.h"
#include "xui_box.h"
#include "xui_native_draw.h"
#include "xui_xge_features.h"

int xuiInternalDrawBox(xui_proxy proxy, xui_draw_context draw, xui_rect_t rect,
	float radius, uint32_t fill, float width, uint32_t border)
{
	(void)radius;
	if ( !proxy || !draw ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( rect.fW <= 0 || rect.fH <= 0 ) return XUI_OK;
	int status = (fill & 255u) ? proxy->drawRectFill(proxy, draw, rect, fill) : XUI_OK;
	if ( status != XUI_OK || width <= 0 || !(border & 255u) ) return status;
	return proxy->drawRectStroke(proxy, draw, rect, width, border);
}

int xuiInternalFillBoxPart(xui_proxy proxy, xui_draw_context draw, xui_rect_t box,
	xui_rect_t part, float radius, uint32_t fill)
{
	(void)box;
	return xuiInternalDrawBox(proxy, draw, part, radius, fill, 0, 0);
}

int xuiClipboardSetText(xui_context context, const char* text)
{
	xui_proxy owner = xuiInternalContextGetProxy(context);
	if ( !owner ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !owner || !owner->clipboardSetText ) return XUI_ERROR_UNSUPPORTED;
	return owner->clipboardSetText(owner, text);
}

int xuiClipboardGetText(xui_context context, char* text, int capacity)
{
	xui_proxy owner = xuiInternalContextGetProxy(context);
	if ( !owner ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !owner || !owner->clipboardGetText ) return XUI_ERROR_UNSUPPORTED;
	return owner->clipboardGetText(owner, text, capacity);
}

int xuiClipboardGetData(xui_context context, const char* format, void* data, size_t capacity)
{
	xui_proxy owner = xuiInternalContextGetProxy(context);
	if ( !owner ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !owner || !owner->clipboardGetData ) return XUI_ERROR_UNSUPPORTED;
	return owner->clipboardGetData(owner, format, data, capacity);
}

int xuiClipboardSetItems(xui_context context, const xui_clipboard_item_t* items, int count)
{
	xui_proxy owner = xuiInternalContextGetProxy(context);
	if ( !owner ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !owner || !owner->clipboardSetItems ) return XUI_ERROR_UNSUPPORTED;
	return owner->clipboardSetItems(owner, items, count);
}

int xuiInternalClipboardPublish(xui_context context, const xui_clipboard_item_t* items, int count, const xn_transfer_services_v1* services)
{
	xui_proxy owner = xuiInternalContextGetProxy(context);
	if ( !owner || !owner->clipboardSetItemsWithTransfer ) return XUI_ERROR_UNSUPPORTED;
	return owner->clipboardSetItemsWithTransfer(owner, items, count, services);
}

int xuiInternalImeSetEnabled(xui_context context, int enabled)
{
	xui_proxy owner = context ? context->pOwnedProxy : NULL;
	if ( !owner ) owner = xuiInternalContextGetProxy(context);
	if ( !owner || !owner->imeSetEnabled ) return XUI_OK;
	return owner->imeSetEnabled(owner, enabled);
}

int xuiInternalImeSetCandidateRect(xui_context context, xui_rect_t rect)
{
	xui_proxy owner = xuiInternalContextGetProxy(context);
	if ( !owner || !owner->imeSetCandidateRect ) return XUI_OK;
	return owner->imeSetCandidateRect(owner, rect);
}

double xuiInternalClockSeconds(xui_context context)
{
	xui_proxy owner = xuiInternalContextGetProxy(context);
	if ( !owner || !owner->clockSeconds ) return -1.0;
	return owner->clockSeconds(owner);
}

void xuiInternalRequestFrame(xui_context context, float delay)
{
	xui_proxy owner = xuiInternalContextGetProxy(context);
	if ( !owner || !owner->requestFrame ) return;
	owner->requestFrame(owner, delay);
}

int xuiInternalBeginCacheDraw(xui_proxy owner, xui_draw_context* draw, xui_surface target)
{
	return owner->drawBegin(owner, draw, target);
}

int xuiInternalComposeSurface(xui_composition_t* composition, xui_surface source,
	xui_rect_t src, xui_rect_t dst)
{
	xui_proxy proxy = composition->pProxy;
	return proxy->surfaceDrawTo(proxy, composition->pTarget, source, src, dst, XUI_COLOR_WHITE, 0);
}

int xuiInternalComposeEnd(xui_composition_t* composition)
{
	(void)composition;
	return XUI_OK;
}

int xuiInternalXgeDrawBuiltinIcon(xui_proxy proxy, xui_draw_context draw,
	const char* name, xui_rect_t rect, uint32_t color)
{
	(void)proxy;
	(void)draw;
	(void)name;
	(void)rect;
	(void)color;
	return XUI_ERROR_UNSUPPORTED;
}

int xuiInternalDrawPoint(xui_proxy pProxy, xui_draw_context pDraw, float fX, float fY, float fSize, uint32_t iColor)
{
	return pProxy && pProxy->drawPoint ? pProxy->drawPoint(pProxy, pDraw, fX, fY, fSize, iColor) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalDrawLine(xui_proxy pProxy, xui_draw_context pDraw, float fX0, float fY0, float fX1, float fY1, float fWidth, uint32_t iColor)
{
	return pProxy && pProxy->drawLine ? pProxy->drawLine(pProxy, pDraw, fX0, fY0, fX1, fY1, fWidth, iColor) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalDrawTriangleFill(xui_proxy pProxy, xui_draw_context pDraw, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, uint32_t iColor)
{
	return pProxy && pProxy->drawTriangleFill ? pProxy->drawTriangleFill(pProxy, pDraw, tA, tB, tC, iColor) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalDrawTriangleStroke(xui_proxy pProxy, xui_draw_context pDraw, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, float fWidth, uint32_t iColor)
{
	return pProxy && pProxy->drawTriangleStroke ? pProxy->drawTriangleStroke(pProxy, pDraw, tA, tB, tC, fWidth, iColor) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalDrawRectFill(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	return pProxy && pProxy->drawRectFill ? pProxy->drawRectFill(pProxy, pDraw, tRect, iColor) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalDrawRectStroke(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	return pProxy && pProxy->drawRectStroke ? pProxy->drawRectStroke(pProxy, pDraw, tRect, fWidth, iColor) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalDrawCircleFill(xui_proxy pProxy, xui_draw_context pDraw, float fX, float fY, float fRadius, uint32_t iColor)
{
	return pProxy && pProxy->drawCircleFill ? pProxy->drawCircleFill(pProxy, pDraw, fX, fY, fRadius, iColor) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalDrawCircleStroke(xui_proxy pProxy, xui_draw_context pDraw, float fX, float fY, float fRadius, float fWidth, uint32_t iColor)
{
	return pProxy && pProxy->drawCircleStroke ? pProxy->drawCircleStroke(pProxy, pDraw, fX, fY, fRadius, fWidth, iColor) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalDrawClearRect(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	return pProxy && pProxy->drawClearRect ? pProxy->drawClearRect(pProxy, pDraw, tRect, iColor) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalDrawMeshTriangles(xui_proxy pProxy, xui_draw_context pDraw, const xui_mesh_vertex_t* pVertices, int iVertexCount, const uint32_t* pIndices, int iIndexCount, uint32_t iFlags)
{
	return pProxy && pProxy->drawMeshTriangles ? pProxy->drawMeshTriangles(pProxy, pDraw, pVertices, iVertexCount, pIndices, iIndexCount, iFlags) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalDrawSurface(xui_proxy pProxy, xui_draw_context pDraw, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags)
{
	return pProxy && pProxy->drawSurface ? pProxy->drawSurface(pProxy, pDraw, pSurface, tSrc, tDst, iColor, iFlags) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalDrawSurfaceQuad(xui_proxy pProxy, xui_draw_context pDraw, xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags)
{
	return pProxy && pProxy->drawSurfaceQuad ? pProxy->drawSurfaceQuad(pProxy, pDraw, pSurface, pVertices, iFlags) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalDrawText(xui_proxy pProxy, xui_draw_context pDraw, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags)
{
	return pProxy && pProxy->drawText ? pProxy->drawText(pProxy, pDraw, pTextItem, tRect, iColor, iFlags) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalDrawTextSpans(xui_proxy pProxy, xui_draw_context pDraw, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags, const xui_text_paint_span_t* pSpans, int iSpanCount)
{
	return pProxy && pProxy->drawTextSpans ? pProxy->drawTextSpans(pProxy, pDraw, pTextItem, tRect, iColor, iFlags, pSpans, iSpanCount) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalDrawClipGet(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t* pRect, int* pHasClip)
{
	return pProxy && pProxy->drawClipGet ? pProxy->drawClipGet(pProxy, pDraw, pRect, pHasClip) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalDrawClipSet(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect)
{
	return pProxy && pProxy->drawClipSet ? pProxy->drawClipSet(pProxy, pDraw, tRect) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalDrawClipClear(xui_proxy pProxy, xui_draw_context pDraw)
{
	return pProxy && pProxy->drawClipClear ? pProxy->drawClipClear(pProxy, pDraw) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalXgeSurfaceCreate(xui_proxy pProxy, xui_surface* ppSurface, const xui_surface_desc_t* pDesc)
{
	return pProxy && pProxy->surfaceCreate ? pProxy->surfaceCreate(pProxy, ppSurface, pDesc) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalXgeSurfaceCreateRGBA(xui_proxy pProxy, xui_surface* ppSurface, int iWidth, int iHeight, const void* pPixels, int iStride, uint32_t iFlags)
{
	return pProxy && pProxy->surfaceCreateRGBA ? pProxy->surfaceCreateRGBA(pProxy, ppSurface, iWidth, iHeight, pPixels, iStride, iFlags) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalXgeSurfaceLoadFile(xui_proxy pProxy, xui_surface* ppSurface, const char* sPath, uint32_t iFlags)
{
	return pProxy && pProxy->surfaceLoadFile ? pProxy->surfaceLoadFile(pProxy, ppSurface, sPath, iFlags) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalXgeSurfaceLoadMemory(xui_proxy pProxy, xui_surface* ppSurface, const void* pData, int iSize, uint32_t iFlags)
{
	return pProxy && pProxy->surfaceLoadMemory ? pProxy->surfaceLoadMemory(pProxy, ppSurface, pData, iSize, iFlags) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalXgeSurfaceGetDesc(xui_proxy pProxy, xui_surface pSurface, xui_surface_desc_t* pDesc)
{
	return pProxy && pProxy->surfaceGetDesc ? pProxy->surfaceGetDesc(pProxy, pSurface, pDesc) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalXgeSurfaceReadRGBA(xui_proxy pProxy, xui_surface pSurface, void* pPixels, int iStride)
{
	return pProxy && pProxy->surfaceReadRGBA ? pProxy->surfaceReadRGBA(pProxy, pSurface, pPixels, iStride) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalXgeSurfaceGetGeneration(xui_proxy pProxy, xui_surface pSurface, uint32_t* pGeneration)
{
	return pProxy && pProxy->surfaceGetGeneration ? pProxy->surfaceGetGeneration(pProxy, pSurface, pGeneration) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalXgeSurfaceDrawTo(xui_proxy pProxy, xui_surface pTarget, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags)
{
	return pProxy && pProxy->surfaceDrawTo ? pProxy->surfaceDrawTo(pProxy, pTarget, pSurface, tSrc, tDst, iColor, iFlags) : XUI_ERROR_UNSUPPORTED;
}

void xuiInternalXgeSurfaceDestroy(xui_proxy pProxy, xui_surface pSurface)
{
	if ( pProxy && pProxy->surfaceDestroy ) pProxy->surfaceDestroy(pProxy, pSurface);
}

int xuiInternalXgeSurfaceClear(xui_proxy pProxy, xui_surface pTarget, uint32_t iColor)
{
	return pProxy && pProxy->surfaceClear ? pProxy->surfaceClear(pProxy, pTarget, iColor) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalXgeFontGetMetrics(xui_proxy pProxy, xui_font pFont, xui_font_metrics_t* pMetrics)
{
	return pProxy && pProxy->fontGetMetrics ? pProxy->fontGetMetrics(pProxy, pFont, pMetrics) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalXgeFontCreateSized(xui_proxy pProxy, xui_font* ppFont, xui_font pSource, float fSize)
{
	return pProxy && pProxy->fontCreateSized ? pProxy->fontCreateSized(pProxy, ppFont, pSource, fSize) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalXgeFontLoadSystem(xui_proxy pProxy,xui_font* ppFont,const xui_system_font_desc_t* pDesc)
{
	return pProxy && pProxy->fontLoadSystem ? pProxy->fontLoadSystem(pProxy, ppFont, pDesc) : XUI_ERROR_UNSUPPORTED;
}

void xuiInternalXgeFontDestroy(xui_proxy pProxy, xui_font pFont)
{
	if ( pProxy && pProxy->fontDestroy ) pProxy->fontDestroy(pProxy, pFont);
}

int xuiInternalXgeTextShape(xui_proxy pProxy, const xui_text_item_t* pTextItem, xui_text_shape_t* pShape)
{
	return pProxy && pProxy->textShape ? pProxy->textShape(pProxy, pTextItem, pShape) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalXgeTextMeasure(xui_proxy pProxy, const xui_text_item_t* pTextItem, xui_vec2_t* pSize)
{
	return pProxy && pProxy->textMeasure ? pProxy->textMeasure(pProxy, pTextItem, pSize) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalXgeTextDraw(xui_proxy pProxy, xui_surface pTarget, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags)
{
	return pProxy && pProxy->textDraw ? pProxy->textDraw(pProxy, pTarget, pTextItem, tRect, iColor, iFlags) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalXgeDrawTextShapeRangeSpans(xui_proxy proxy,xui_draw_context draw,
    const xui_text_shape_t* shape,int start,int end,xui_rect_t rect,
    uint32_t color,uint32_t flags,float offset,const xui_text_paint_span_t* spans,int count)
{
	return proxy && proxy->drawTextShapeRangeSpans ? proxy->drawTextShapeRangeSpans(proxy, draw, shape, start, end, rect, color, flags, offset, spans, count) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalXgeDrawTextShapeRange(xui_proxy proxy,xui_draw_context draw,
    const xui_text_shape_t* shape,int start,int end,xui_rect_t rect,uint32_t color,uint32_t flags)
{
	return proxy && proxy->drawTextShapeRange ? proxy->drawTextShapeRange(proxy, draw, shape, start, end, rect, color, flags) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalXgeTextShapeRangeMeasure(xui_proxy proxy,const xui_text_shape_t* shape,
    int start,int end,xui_vec2_t* size)
{
	return proxy && proxy->textShapeRangeMeasure ? proxy->textShapeRangeMeasure(proxy, shape, start, end, size) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalXgeDrawBegin(xui_proxy proxy,xui_draw_context* output,xui_surface target)
{
	return proxy && proxy->drawBegin ? proxy->drawBegin(proxy, output, target) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalXgeDrawEnd(xui_proxy pProxy, xui_draw_context pDraw)
{
	return pProxy && pProxy->drawEnd ? pProxy->drawEnd(pProxy, pDraw) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalXgeDrawPath(xui_proxy pProxy, xui_draw_context pDraw, const xui_path_command_t* pCommands, int iCommandCount, const xui_path_style_t* pStyle, float fTolerance)
{
	return pProxy && pProxy->drawPath ? pProxy->drawPath(pProxy, pDraw, pCommands, iCommandCount, pStyle, fTolerance) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalXgeDrawSvgPath(xui_proxy pProxy, xui_draw_context pDraw, const char* sPath, xui_rect_t tViewBox, xui_rect_t tTarget, const xui_path_style_t* pStyle, float fTolerance)
{
	return pProxy && pProxy->drawSvgPath ? pProxy->drawSvgPath(pProxy, pDraw, sPath, tViewBox, tTarget, pStyle, fTolerance) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalXgeZstdDecompress(xui_proxy owner, void* output, int capacity, const void* input, int size, int* written)
{
	return owner && owner->zstdDecompress ? owner->zstdDecompress(owner, output, capacity, input, size, written) : XUI_ERROR_UNSUPPORTED;
}

int xuiInternalXgeLoadSvgIcon(xui_proxy owner, xui_surface* output, const char* path,
	const void* memory, int size, int width, int height)
{
	if ( path ) return owner->surfaceLoadSvgFile(owner, output, path, width, height, 0);
	return owner->surfaceLoadSvgMemory(owner, output, memory, size, width, height, 0);
}
