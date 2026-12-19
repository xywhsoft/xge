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
	return __xuiProxyXgeSurfaceCreate(pOwner, ppSurface, pDesc);
}

int xuiSurfaceLoadFile(xui_context pContext, xui_surface* ppSurface, const char* sPath, uint32_t iFlags)
{
	if ( !ppSurface ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppSurface = NULL;
	xui_proxy pOwner = __xuiContextXgeProxy(pContext);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiProxyXgeSurfaceLoadFile(pOwner, ppSurface, sPath, iFlags);
}

int xuiSurfaceLoadMemory(xui_context pContext, xui_surface* ppSurface, const void* pData, int iSize, uint32_t iFlags)
{
	if ( !ppSurface ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppSurface = NULL;
	xui_proxy pOwner = __xuiContextXgeProxy(pContext);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiProxyXgeSurfaceLoadMemory(pOwner, ppSurface, pData, iSize, iFlags);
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
	return __xuiProxyXgeFontLoadSystem(pOwner, ppFont, pDesc);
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
	return __xuiProxyXgeSurfaceGetDesc(pOwner, pSurface, pDesc);
}

int xuiSurfaceGetGeneration(xui_surface pSurface, uint32_t* pGeneration)
{
	xui_proxy pOwner = __xuiSurfaceOwner(pSurface);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiProxyXgeSurfaceGetGeneration(pOwner, pSurface, pGeneration);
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
	return __xuiProxyXgeSurfaceReadRGBA(pOwner, pSurface, pPixels, iStride);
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
	return __xuiProxyXgeSurfaceClear(pOwner, pTarget, iColor);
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
	return __xuiProxyXgeFontCreateSized(pOwner, ppFont, pSource, fSize);
}

int xuiFontGetMetrics(xui_font pFont, xui_font_metrics_t* pMetrics)
{
	xui_proxy pOwner = __xuiFontOwner(pFont);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiProxyXgeFontGetMetrics(pOwner, pFont, pMetrics);
}

int xuiTextMeasure(const xui_text_item_t* pTextItem, xui_vec2_t* pSize)
{
	if ( !pTextItem || pTextItem->iSize < sizeof(*pTextItem) ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_proxy pOwner = __xuiFontOwner(pTextItem->pFont);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiProxyXgeTextMeasure(pOwner, pTextItem, pSize);
}

int xuiDrawBegin(xui_surface pTarget, xui_draw_context* ppDraw)
{
	if ( !ppDraw ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppDraw = NULL;
	xui_proxy pOwner = __xuiSurfaceOwner(pTarget);
	if ( !pOwner ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiProxyXgeManualDrawBegin(pOwner, ppDraw, pTarget);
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

int xuiDrawClearRect(xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	xui_draw_scope_t tScope = {0};
	int iRet = __xuiNativeDrawEnter(pDraw, &tScope);
	if ( iRet != XUI_OK ) return iRet;
	if ( tRect.fW > 0 && tRect.fH > 0 )
		iRet = __xuiProxyXgeDrawClearRect(pDraw->tOwned.tResource.pProxy, pDraw, tRect, iColor);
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
		iRet = __xuiProxyXgeDrawSurface(pOwner, pDraw, pSurface, tSrc, tDst, iColor, iFlags);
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
		iRet = __xuiProxyXgeDrawSurfaceQuad(pOwner, pDraw, pSurface, pVertices, iFlags);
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
		iRet = __xuiProxyXgeDrawText(pOwner, pDraw, pTextItem, tRect, iColor, iFlags);
	return __xuiNativeDrawLeave(&tScope, iRet);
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
