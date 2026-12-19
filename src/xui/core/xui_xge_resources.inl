/* Public handle operations use the native XGE payload. Only creation needs a
 * Context. A retained Surface or Font can outlive its original widget tree. */
int xuiCreateShared(xui_context pSource, const xui_context_desc_t* pDesc, xui_context* ppContext)
{
	if ( !ppContext ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppContext = NULL;
	xui_proxy pOwner = __xuiContextXgeProxy(pSource);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiInternalCreateXgeContext(pOwner, pDesc, ppContext);
}

int xuiSurfaceCreate(xui_context pContext, xui_surface* ppSurface, const xui_surface_desc_t* pDesc)
{
	if ( !ppSurface ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppSurface = NULL;
	xui_proxy pOwner = __xuiContextXgeProxy(pContext);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiInternalXgeSurfaceCreate(pOwner, ppSurface, pDesc);
}

int xuiSurfaceLoadFile(xui_context pContext, xui_surface* ppSurface, const char* sPath, uint32_t iFlags)
{
	if ( !ppSurface ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppSurface = NULL;
	xui_proxy pOwner = __xuiContextXgeProxy(pContext);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiInternalXgeSurfaceLoadFile(pOwner, ppSurface, sPath, iFlags);
}

int xuiSurfaceLoadMemory(xui_context pContext, xui_surface* ppSurface, const void* pData, int iSize, uint32_t iFlags)
{
	if ( !ppSurface ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppSurface = NULL;
	xui_proxy pOwner = __xuiContextXgeProxy(pContext);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiInternalXgeSurfaceLoadMemory(pOwner, ppSurface, pData, iSize, iFlags);
}

int xuiSurfaceLoadSvgFile(xui_context pContext, xui_surface* ppSurface, const char* sPath, int iWidth, int iHeight, uint32_t iFlags)
{
	if ( !ppSurface ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppSurface = NULL;
	xui_proxy pOwner = __xuiContextXgeProxy(pContext);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
#if XGE_ENABLE_SVG
	return __xuiProxyXgeSurfaceLoadSvgFile(pOwner, ppSurface, sPath, iWidth, iHeight, iFlags);
#else
	(void)sPath; (void)iWidth; (void)iHeight; (void)iFlags;
	return XUI_ERROR_UNSUPPORTED;
#endif
}

int xuiSurfaceLoadSvgMemory(xui_context pContext, xui_surface* ppSurface, const void* pData, int iSize, int iWidth, int iHeight, uint32_t iFlags)
{
	if ( !ppSurface ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppSurface = NULL;
	xui_proxy pOwner = __xuiContextXgeProxy(pContext);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
#if XGE_ENABLE_SVG
	return __xuiProxyXgeSurfaceLoadSvgMemory(pOwner, ppSurface, pData, iSize, iWidth, iHeight, iFlags);
#else
	(void)pData; (void)iSize; (void)iWidth; (void)iHeight; (void)iFlags;
	return XUI_ERROR_UNSUPPORTED;
#endif
}

int xuiFontLoadMemory(xui_context pContext, xui_font* ppFont, const void* pData, int iSize, float fSize, uint32_t iFlags)
{
	if ( !ppFont ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppFont = NULL;
	xui_proxy pOwner = __xuiContextXgeProxy(pContext);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiProxyXgeFontLoadMemory(pOwner, ppFont, pData, iSize, fSize, iFlags);
}

int xuiFontLoadSystem(xui_context pContext, xui_font* ppFont, const xui_system_font_desc_t* pDesc)
{
	if ( !ppFont ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppFont = NULL;
	xui_proxy pOwner = __xuiContextXgeProxy(pContext);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiInternalXgeFontLoadSystem(pOwner, ppFont, pDesc);
}

static xui_proxy __xuiSurfaceOwner(xui_surface pSurface)
{
	if ( !xuiInternalProxyResourceReady(pSurface, XUI_OWNED_SURFACE) ||
	     pSurface->tOwned.onFinalize != __xuiProxyXgeSurfacePayloadFinalize ) return NULL;
	return pSurface->tOwned.pProxy;
}

static xui_proxy __xuiFontOwner(xui_font pFont)
{
	if ( !xuiInternalProxyResourceReady(pFont, XUI_OWNED_FONT) ||
	     pFont->tOwned.onFinalize != __xuiProxyXgeFontPayloadFinalize ) return NULL;
	return pFont->tOwned.pProxy;
}

int xuiSurfaceGetDesc(xui_surface pSurface, xui_surface_desc_t* pDesc)
{
	xui_proxy pOwner = __xuiSurfaceOwner(pSurface);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiInternalXgeSurfaceGetDesc(pOwner, pSurface, pDesc);
}

int xuiSurfaceGetGeneration(xui_surface pSurface, uint32_t* pGeneration)
{
	xui_proxy pOwner = __xuiSurfaceOwner(pSurface);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiInternalXgeSurfaceGetGeneration(pOwner, pSurface, pGeneration);
}

int xuiSurfaceGetSampler(xui_surface pSurface, xui_surface_sampler_t* pSampler)
{
	xui_proxy pOwner = __xuiSurfaceOwner(pSurface);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiProxyXgeSurfaceGetSampler(pOwner, pSurface, pSampler);
}

int xuiSurfaceSetSampler(xui_surface pSurface, const xui_surface_sampler_t* pSampler)
{
	xui_proxy pOwner = __xuiSurfaceOwner(pSurface);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiProxyXgeSurfaceSetSampler(pOwner, pSurface, pSampler);
}

int xuiSurfaceReadRGBA(xui_surface pSurface, void* pPixels, int iStride)
{
	xui_proxy pOwner = __xuiSurfaceOwner(pSurface);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiInternalXgeSurfaceReadRGBA(pOwner, pSurface, pPixels, iStride);
}

int xuiSurfaceUpdateRGBA(xui_surface pSurface, xui_rect_i_t tRect, const void* pPixels, int iStride)
{
	xui_proxy pOwner = __xuiSurfaceOwner(pSurface);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiProxyXgeSurfaceUpdateRGBA(pOwner, pSurface, tRect, pPixels, iStride);
}

int xuiSurfaceClear(xui_surface pTarget, uint32_t iColor)
{
	xui_proxy pOwner = __xuiSurfaceOwner(pTarget);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiInternalXgeSurfaceClear(pOwner, pTarget, iColor);
}

int xuiSurfaceClearRect(xui_surface pTarget, xui_rect_t tRect, uint32_t iColor)
{
	xui_proxy pOwner = __xuiSurfaceOwner(pTarget);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiProxyXgeSurfaceClearRect(pOwner, pTarget, tRect, iColor);
}

int xuiSurfaceGetReadExtent(xui_surface pSurface, xui_surface_read_extent_t* pExtent)
{
	if ( !pExtent ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_surface_desc_t tDesc = {0};
	int iRet = xuiSurfaceGetDesc(pSurface, &tDesc);
	if ( iRet == XUI_OK ) *pExtent = (xui_surface_read_extent_t){tDesc.iWidth, tDesc.iHeight};
	return iRet;
}

int xuiFontCreateSized(xui_font pSource, xui_font* ppFont, float fSize)
{
	if ( !ppFont ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppFont = NULL;
	if ( !isfinite(fSize) || fSize <= 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_proxy pOwner = __xuiFontOwner(pSource);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiInternalXgeFontCreateSized(pOwner, ppFont, pSource, fSize);
}

int xuiFontGetMetrics(xui_font pFont, xui_font_metrics_t* pMetrics)
{
	xui_proxy pOwner = __xuiFontOwner(pFont);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiInternalXgeFontGetMetrics(pOwner, pFont, pMetrics);
}

int xuiTextMeasure(const xui_text_item_t* pTextItem, xui_vec2_t* pSize)
{
	if ( !pTextItem || pTextItem->iSize < sizeof(*pTextItem) ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_proxy pOwner = __xuiFontOwner(pTextItem->pFont);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiInternalXgeTextMeasure(pOwner, pTextItem, pSize);
}

int xuiDrawBegin(xui_surface pTarget, xui_draw_context* ppDraw)
{
	if ( !ppDraw ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppDraw = NULL;
	xui_proxy pOwner = __xuiSurfaceOwner(pTarget);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiInternalXgeDrawBegin(pOwner, ppDraw, pTarget);
}

/* Pin before accessing the native pass. The last owner can be released by
 * the callback, so no access to the Draw is legal after scope exit. */
static int __xuiNativeDrawEnter(xui_draw_context pDraw, xui_draw_scope_t* pScope)
{
	int iRet = xuiDrawCallScopeBegin(pDraw, pScope);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiProxyXgeDrawValid(pDraw) ) {
		(void)xuiDrawCallScopeEnd(pScope);
		return XUI_ERROR_INVALID_STATE;
	}
	return XUI_OK;
}

static int __xuiNativeDrawLeave(xui_draw_scope_t* pScope, int iRet)
{
	xerror* pFirst = iRet == XUI_OK ? NULL : xrtTakeError();
	int iEnd = xuiDrawCallScopeEnd(pScope);
	if ( iRet == XUI_OK ) return iEnd;
	xrtClearError();
	xrtSetErrorTake(pFirst);
	return iRet;
}

XUI_API int xuiDrawBox(xui_draw_context pDraw, xui_rect_t tRect, float fRadius,
	uint32_t iFillColor, float fBorderWidth, uint32_t iBorderColor)
{
	if ( !xuiInternalRadiusValid(fRadius) || !isfinite(fBorderWidth) || fBorderWidth < 0.0f ||
	     fBorderWidth > XUI_LAYOUT_UNBOUNDED ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_draw_scope_t tScope = {0};
	int iRet = __xuiNativeDrawEnter(pDraw, &tScope);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalDrawBox(pDraw->tOwned.tResource.pProxy, pDraw, tRect, fRadius, iFillColor, fBorderWidth, iBorderColor);
	return __xuiNativeDrawLeave(&tScope, iRet);
}

int xuiDrawPoint(xui_draw_context pDraw, float fX, float fY, float fSize, uint32_t iColor)
{
	xui_draw_scope_t tScope = {0};
	int iRet = __xuiNativeDrawEnter(pDraw, &tScope);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalDrawPoint(pDraw->tOwned.tResource.pProxy, pDraw, fX, fY, fSize, iColor);
	return __xuiNativeDrawLeave(&tScope, iRet);
}

int xuiDrawLine(xui_draw_context pDraw, float fX0, float fY0, float fX1, float fY1, float fWidth, uint32_t iColor)
{
	xui_draw_scope_t tScope = {0};
	int iRet = __xuiNativeDrawEnter(pDraw, &tScope);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalDrawLine(pDraw->tOwned.tResource.pProxy, pDraw, fX0, fY0, fX1, fY1, fWidth, iColor);
	return __xuiNativeDrawLeave(&tScope, iRet);
}

int xuiDrawTriangleFill(xui_draw_context pDraw, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, uint32_t iColor)
{
	xui_draw_scope_t tScope = {0};
	int iRet = __xuiNativeDrawEnter(pDraw, &tScope);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalDrawTriangleFill(pDraw->tOwned.tResource.pProxy, pDraw, tA, tB, tC, iColor);
	return __xuiNativeDrawLeave(&tScope, iRet);
}

int xuiDrawTriangleStroke(xui_draw_context pDraw, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, float fWidth, uint32_t iColor)
{
	xui_draw_scope_t tScope = {0};
	int iRet = __xuiNativeDrawEnter(pDraw, &tScope);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalDrawTriangleStroke(pDraw->tOwned.tResource.pProxy, pDraw, tA, tB, tC, fWidth, iColor);
	return __xuiNativeDrawLeave(&tScope, iRet);
}

int xuiDrawRectFill(xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	xui_draw_scope_t tScope = {0};
	int iRet = __xuiNativeDrawEnter(pDraw, &tScope);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalDrawRectFill(pDraw->tOwned.tResource.pProxy, pDraw, tRect, iColor);
	return __xuiNativeDrawLeave(&tScope, iRet);
}

int xuiDrawRectStroke(xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	xui_draw_scope_t tScope = {0};
	int iRet = __xuiNativeDrawEnter(pDraw, &tScope);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalDrawRectStroke(pDraw->tOwned.tResource.pProxy, pDraw, tRect, fWidth, iColor);
	return __xuiNativeDrawLeave(&tScope, iRet);
}

int xuiDrawCircleFill(xui_draw_context pDraw, float fX, float fY, float fRadius, uint32_t iColor)
{
	xui_draw_scope_t tScope = {0};
	int iRet = __xuiNativeDrawEnter(pDraw, &tScope);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalDrawCircleFill(pDraw->tOwned.tResource.pProxy, pDraw, fX, fY, fRadius, iColor);
	return __xuiNativeDrawLeave(&tScope, iRet);
}

int xuiDrawCircleStroke(xui_draw_context pDraw, float fX, float fY, float fRadius, float fWidth, uint32_t iColor)
{
	xui_draw_scope_t tScope = {0};
	int iRet = __xuiNativeDrawEnter(pDraw, &tScope);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalDrawCircleStroke(pDraw->tOwned.tResource.pProxy, pDraw, fX, fY, fRadius, fWidth, iColor);
	return __xuiNativeDrawLeave(&tScope, iRet);
}

int xuiDrawMeshTriangles(xui_draw_context pDraw, const xui_mesh_vertex_t* pVertices, int iVertexCount, const uint32_t* pIndices, int iIndexCount, uint32_t iFlags)
{
	xui_draw_scope_t tScope = {0};
	int iRet = __xuiNativeDrawEnter(pDraw, &tScope);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalDrawMeshTriangles(pDraw->tOwned.tResource.pProxy, pDraw, pVertices, iVertexCount, pIndices, iIndexCount, iFlags);
	return __xuiNativeDrawLeave(&tScope, iRet);
}

int xuiDrawTextSpans(xui_draw_context pDraw, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags, const xui_text_paint_span_t* pSpans, int iSpanCount)
{
	if ( !pTextItem || pTextItem->iSize < sizeof(*pTextItem) ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_draw_scope_t tScope = {0};
	int iRet = __xuiNativeDrawEnter(pDraw, &tScope);
	if ( iRet != XUI_OK ) return iRet;
	if ( __xuiFontOwner(pTextItem->pFont) != pDraw->tOwned.tResource.pProxy )
		iRet = XUI_ERROR_INVALID_ARGUMENT;
	else
		iRet = xuiInternalDrawTextSpans(pDraw->tOwned.tResource.pProxy, pDraw, pTextItem, tRect, iColor, iFlags, pSpans, iSpanCount);
	return __xuiNativeDrawLeave(&tScope, iRet);
}

int xuiDrawClipGet(xui_draw_context pDraw, xui_rect_t* pRect, int* pHasClip)
{
	xui_draw_scope_t tScope = {0};
	int iRet = __xuiNativeDrawEnter(pDraw, &tScope);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalDrawClipGet(pDraw->tOwned.tResource.pProxy, pDraw, pRect, pHasClip);
	return __xuiNativeDrawLeave(&tScope, iRet);
}

int xuiDrawClipSet(xui_draw_context pDraw, xui_rect_t tRect)
{
	xui_draw_scope_t tScope = {0};
	int iRet = __xuiNativeDrawEnter(pDraw, &tScope);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalDrawClipSet(pDraw->tOwned.tResource.pProxy, pDraw, tRect);
	return __xuiNativeDrawLeave(&tScope, iRet);
}

int xuiDrawClipClear(xui_draw_context pDraw)
{
	xui_draw_scope_t tScope = {0};
	int iRet = __xuiNativeDrawEnter(pDraw, &tScope);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalDrawClipClear(pDraw->tOwned.tResource.pProxy, pDraw);
	return __xuiNativeDrawLeave(&tScope, iRet);
}

int xuiDrawClearRect(xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	xui_draw_scope_t tScope = {0};
	int iRet = __xuiNativeDrawEnter(pDraw, &tScope);
	if ( iRet != XUI_OK ) return iRet;
	if ( tRect.fW > 0 && tRect.fH > 0 )
		iRet = xuiInternalDrawClearRect(pDraw->tOwned.tResource.pProxy, pDraw, tRect, iColor);
	return __xuiNativeDrawLeave(&tScope, iRet);
}

int xuiDrawSurface(xui_draw_context pDraw, xui_surface pSurface, xui_rect_t tSrc,
	xui_rect_t tDst, uint32_t iColor, uint32_t iFlags)
{
	xui_draw_scope_t tScope = {0};
	int iRet = __xuiNativeDrawEnter(pDraw, &tScope);
	if ( iRet != XUI_OK ) return iRet;
	xui_proxy pOwner = pDraw->tOwned.tResource.pProxy;
	if ( pSurface == pDraw->tOwned.pTarget || __xuiSurfaceOwner(pSurface) != pOwner )
		iRet = XUI_ERROR_INVALID_ARGUMENT;
	else
		iRet = xuiInternalDrawSurface(pOwner, pDraw, pSurface, tSrc, tDst, iColor, iFlags);
	return __xuiNativeDrawLeave(&tScope, iRet);
}

int xuiDrawSurfaceQuad(xui_draw_context pDraw, xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags)
{
	xui_draw_scope_t tScope = {0};
	int iRet = __xuiNativeDrawEnter(pDraw, &tScope);
	if ( iRet != XUI_OK ) return iRet;
	xui_proxy pOwner = pDraw->tOwned.tResource.pProxy;
	if ( !pVertices || pSurface == pDraw->tOwned.pTarget || __xuiSurfaceOwner(pSurface) != pOwner )
		iRet = XUI_ERROR_INVALID_ARGUMENT;
	else
		iRet = xuiInternalDrawSurfaceQuad(pOwner, pDraw, pSurface, pVertices, iFlags);
	return __xuiNativeDrawLeave(&tScope, iRet);
}

int xuiContextXgeDrawSurfaceQuad(xui_context pContext, xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags)
{
	xui_proxy pOwner = __xuiContextXgeProxy(pContext);
	if ( !pOwner || !pVertices || __xuiSurfaceOwner(pSurface) != pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiProxyXgeSurfaceDrawQuad(pOwner, pSurface, pVertices, iFlags);
}

int xuiDrawText(xui_draw_context pDraw, const xui_text_item_t* pTextItem,
	xui_rect_t tRect, uint32_t iColor, uint32_t iFlags)
{
	if ( !pTextItem || pTextItem->iSize < sizeof(*pTextItem) ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_draw_scope_t tScope = {0};
	int iRet = __xuiNativeDrawEnter(pDraw, &tScope);
	if ( iRet != XUI_OK ) return iRet;
	xui_proxy pOwner = pDraw->tOwned.tResource.pProxy;
	if ( __xuiFontOwner(pTextItem->pFont) != pOwner )
		iRet = XUI_ERROR_INVALID_ARGUMENT;
	else
		iRet = xuiInternalDrawText(pOwner, pDraw, pTextItem, tRect, iColor, iFlags);
	return __xuiNativeDrawLeave(&tScope, iRet);
}

int xuiSurfaceDrawText(xui_surface target, const xui_text_item_t* item, xui_rect_t rect, uint32_t color, uint32_t flags)
{
	xui_proxy owner = __xuiSurfaceOwner(target);
	if ( !owner || !item || item->iSize < sizeof(*item) || __xuiFontOwner(item->pFont) != owner )
		return XUI_ERROR_INVALID_ARGUMENT;
	return xuiInternalXgeTextDraw(owner, target, item, rect, color, flags);
}

static int __xuiShapeOwner(const xui_text_shape_t* shape, xui_proxy* owner)
{
	if ( !shape || shape->iSize < sizeof(*shape) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !shape->pPaint || shape->paintFree != __xuiProxyXgeShapePaintFree ) return XUI_ERROR_UNSUPPORTED;
	const xui_xge_shape_paint* paint = shape->pPaint;
	if ( !__xuiProxyXgeShapePaintDropReady(paint) ) return XUI_ERROR_BUSY;
	*owner = __xuiFontOwner(paint->font);
	return *owner ? XUI_OK : XUI_ERROR_INVALID_STATE;
}

int xuiTextShapeRangeMeasure(const xui_text_shape_t* shape, int start, int end, xui_vec2_t* size)
{
	xui_proxy owner;
	int status = __xuiShapeOwner(shape, &owner);
	if ( status != XUI_OK ) return status;
	return xuiInternalXgeTextShapeRangeMeasure(owner, shape, start, end, size);
}

int xuiDrawTextShapeRangeSpans(xui_draw_context draw, const xui_text_shape_t* shape,
	int start, int end, xui_rect_t rect, uint32_t color, uint32_t flags,
	float offset, const xui_text_paint_span_t* spans, int count)
{
	xui_proxy owner;
	int status = __xuiShapeOwner(shape, &owner);
	if ( status != XUI_OK ) return status;
	xui_draw_scope_t scope = {0};
	status = __xuiNativeDrawEnter(draw, &scope);
	if ( status != XUI_OK ) return status;
	if ( draw->tOwned.tResource.pProxy != owner ) status = XUI_ERROR_INVALID_ARGUMENT;
	else status = xuiInternalXgeDrawTextShapeRangeSpans(owner, draw, shape,
		start, end, rect, color, flags, offset, spans, count);
	return __xuiNativeDrawLeave(&scope, status);
}

int xuiDrawTextShapeRange(xui_draw_context draw, const xui_text_shape_t* shape,
	int start, int end, xui_rect_t rect, uint32_t color, uint32_t flags)
{
	return xuiDrawTextShapeRangeSpans(draw, shape, start, end, rect, color, flags, 0, NULL, 0);
}

int xuiDrawVisitXge(xui_draw_context pDraw, xui_draw_xge_visit_proc onDraw, void* pUser)
{
	if ( !onDraw ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_draw_scope_t tScope = {0};
	int iRet = __xuiNativeDrawEnter(pDraw, &tScope);
	if ( iRet != XUI_OK ) return iRet;
	xge_rect_i_t tClip = xgeClipGetPixels();
	xge_rect_i_t tViewport = xgeViewportGetPixels();
	xge_camera_t tCamera = xgeCameraGet();
	/* Direct XGE writes are invisible to XUI, including partial writes on failure. */
	__xuiProxyXgeDrawMarkDirty(pDraw);
	iRet = onDraw(pDraw, pUser);
	if ( xgePassIsCurrent(&pDraw->tPass) ) {
		xgeCameraSet(&tCamera);
		xgeViewportSetPixels(tViewport);
		if ( tClip.iW > 0 && tClip.iH > 0 ) xgeClipSetPixels(tClip);
		else xgeClipClear();
	} else if ( iRet == XUI_OK ) {
		iRet = XUI_ERROR_INVALID_STATE;
	}
	return __xuiNativeDrawLeave(&tScope, iRet);
}
