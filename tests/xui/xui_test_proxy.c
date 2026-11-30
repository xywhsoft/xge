#include "xui_test_proxy.h"

#include <limits.h>
#include <string.h>

#define XUI_TEST_SURFACE_MAGIC 0x54535552u
#define XUI_TEST_DRAW_MAGIC 0x54445257u
#define XUI_TEST_FONT_MAGIC 0x54464f4eu

struct xui_surface_t {
	uint32_t iMagic;
	xui_surface_desc_t tDesc;
	uint32_t iGeneration;
	int iDrawCount;
	int iRectFillCount;
	int iTextDrawCount;
	int iClearCount;
	xui_rect_t tLastRect;
	xui_rect_t tLastSrc;
	xui_rect_t tLastDst;
	xui_rect_t tLastTextRect;
	uint32_t iLastColor;
	char sLastText[256];
	/* Mixed Document messages use distinct selection colors after theme fills. */
	uint32_t arrRectFillCountColors[32];
	int arrRectFillColorCounts[32];
	int arrRectFillLastOrders[32];
	xui_rect_t arrRectFillLastRects[32];
	uint32_t iLastTextColor;
	uint32_t iLastFlags;
	uint32_t iLastTextFlags;
};

struct xui_draw_context_t {
	uint32_t iMagic;
	xui_surface pTarget;
	xui_rect_t tClip;
	int bHasClip;
};

struct xui_font_t {
	uint32_t iMagic;
	float fSize;
};

static int __xuiTestSurfaceValid(xui_surface pSurface)
{
	return (pSurface != NULL) && (pSurface->iMagic == XUI_TEST_SURFACE_MAGIC);
}

static int __xuiTestDrawValid(xui_draw_context pDraw)
{
	return (pDraw != NULL) && (pDraw->iMagic == XUI_TEST_DRAW_MAGIC) && __xuiTestSurfaceValid(pDraw->pTarget);
}

static int __xuiTestFontValid(xui_font pFont)
{
	return (pFont != NULL) && (pFont->iMagic == XUI_TEST_FONT_MAGIC);
}

static int __xuiTestClipboardSetText(xui_proxy pProxy, const char* sText)
{
	xui_test_proxy_state_t* pState;

	if ( pProxy == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState = (xui_test_proxy_state_t*)pProxy->pUser;
	if ( pState == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( sText == NULL ) {
		sText = "";
	}
	strncpy(pState->sClipboard, sText, sizeof(pState->sClipboard) - 1u);
	pState->sClipboard[sizeof(pState->sClipboard) - 1u] = '\0';
	pState->iClipboardRichSize = 0u;
	pState->iClipboardDocumentSize = 0u;
	pState->iClipboardHtmlSize = 0u;
	pState->iClipboardPngSize = 0u;
	return XUI_OK;
}

static int __xuiTestClipboardGetText(xui_proxy pProxy, char* sText, int iCapacity)
{
	xui_test_proxy_state_t* pState;
	int iLen;

	if ( pProxy == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState = (xui_test_proxy_state_t*)pProxy->pUser;
	if ( pState == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pState->onClipboardGetText != NULL ) {
		return pState->onClipboardGetText(pProxy, sText, iCapacity);
	}
	if ( (sText != NULL) && (iCapacity > 0) ) {
		strncpy(sText, pState->sClipboard, (size_t)iCapacity - 1u);
		sText[iCapacity - 1] = '\0';
	}
	iLen = (int)strlen(pState->sClipboard);
	return iLen;
}

static int __xuiTestClipboardSetItems(xui_proxy pProxy,
	const xui_clipboard_item_t* pItems, int iItemCount)
{
	xui_test_proxy_state_t* pState;
	int i;
	if ( pProxy == NULL || pItems == NULL || iItemCount <= 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	pState = (xui_test_proxy_state_t*)pProxy->pUser;
	if ( pState == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pState->sClipboard[0] = 0;
	pState->iClipboardRichSize = 0u;
	pState->iClipboardDocumentSize = 0u;
	pState->iClipboardHtmlSize = 0u;
	pState->iClipboardPngSize = 0u;
	for ( i = 0; i < iItemCount; i++ ) {
		if ( pItems[i].sFormat == NULL || (pItems[i].pData == NULL && pItems[i].iDataSize != 0u) )
			return XUI_ERROR_INVALID_ARGUMENT;
		if ( strcmp(pItems[i].sFormat, XUI_CLIPBOARD_FORMAT_TEXT_UTF8) == 0 ) {
			size_t iCopy = pItems[i].iDataSize;
			if ( iCopy >= sizeof(pState->sClipboard) ) iCopy = sizeof(pState->sClipboard) - 1u;
			if ( iCopy > 0u ) memcpy(pState->sClipboard, pItems[i].pData, iCopy);
			pState->sClipboard[iCopy] = 0;
		} else if ( strcmp(pItems[i].sFormat, XUI_CLIPBOARD_FORMAT_RICH_DOCUMENT) == 0 ) {
			if ( pItems[i].iDataSize > sizeof(pState->arrClipboardRich) ) return XUI_ERROR_BUFFER_TOO_SMALL;
			if ( pItems[i].iDataSize > 0u ) memcpy(pState->arrClipboardRich, pItems[i].pData, pItems[i].iDataSize);
			pState->iClipboardRichSize = pItems[i].iDataSize;
		} else if ( strcmp(pItems[i].sFormat, XUI_CLIPBOARD_FORMAT_DOCUMENT_FRAGMENT) == 0 ) {
			if ( pItems[i].iDataSize > sizeof(pState->arrClipboardDocument) ) return XUI_ERROR_BUFFER_TOO_SMALL;
			if ( pItems[i].iDataSize > 0u ) memcpy(pState->arrClipboardDocument, pItems[i].pData, pItems[i].iDataSize);
			pState->iClipboardDocumentSize = pItems[i].iDataSize;
		} else if ( strcmp(pItems[i].sFormat, XUI_CLIPBOARD_FORMAT_HTML) == 0 ) {
			if ( pItems[i].iDataSize > sizeof(pState->arrClipboardHtml) ) return XUI_ERROR_BUFFER_TOO_SMALL;
			if ( pItems[i].iDataSize > 0u ) memcpy(pState->arrClipboardHtml, pItems[i].pData, pItems[i].iDataSize);
			pState->iClipboardHtmlSize = pItems[i].iDataSize;
		} else if ( strcmp(pItems[i].sFormat, XUI_CLIPBOARD_FORMAT_IMAGE_PNG) == 0 ) {
			if ( pItems[i].iDataSize > sizeof(pState->arrClipboardPng) ) return XUI_ERROR_BUFFER_TOO_SMALL;
			if ( pItems[i].iDataSize > 0u ) memcpy(pState->arrClipboardPng, pItems[i].pData, pItems[i].iDataSize);
			pState->iClipboardPngSize = pItems[i].iDataSize;
		}
	}
	return XUI_OK;
}

static int __xuiTestClipboardGetData(xui_proxy pProxy, const char* sFormat,
	void* pData, size_t iCapacity)
{
	xui_test_proxy_state_t* pState;
	const void* pSource;
	size_t iSize;
	if ( pProxy == NULL || sFormat == NULL || (pData == NULL && iCapacity != 0u) ) return XUI_ERROR_INVALID_ARGUMENT;
	pState = (xui_test_proxy_state_t*)pProxy->pUser;
	if ( pState == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( strcmp(sFormat, XUI_CLIPBOARD_FORMAT_TEXT_UTF8) == 0 ) {
		pSource = pState->sClipboard; iSize = strlen(pState->sClipboard);
	} else if ( strcmp(sFormat, XUI_CLIPBOARD_FORMAT_RICH_DOCUMENT) == 0 && pState->iClipboardRichSize > 0u ) {
		pSource = pState->arrClipboardRich; iSize = pState->iClipboardRichSize;
	} else if ( strcmp(sFormat, XUI_CLIPBOARD_FORMAT_DOCUMENT_FRAGMENT) == 0 && pState->iClipboardDocumentSize > 0u ) {
		pSource = pState->arrClipboardDocument; iSize = pState->iClipboardDocumentSize;
	} else if ( strcmp(sFormat, XUI_CLIPBOARD_FORMAT_HTML) == 0 && pState->iClipboardHtmlSize > 0u ) {
		pSource = pState->arrClipboardHtml; iSize = pState->iClipboardHtmlSize;
	} else if ( strcmp(sFormat, XUI_CLIPBOARD_FORMAT_IMAGE_PNG) == 0 && pState->iClipboardPngSize > 0u ) {
		pSource = pState->arrClipboardPng; iSize = pState->iClipboardPngSize;
	} else return XUI_ERROR_FILE_NOT_FOUND;
	if ( iSize > (size_t)INT_MAX ) return XUI_ERROR_BUFFER_TOO_SMALL;
	if ( pData != NULL && iCapacity > 0u ) memcpy(pData, pSource, iCapacity < iSize ? iCapacity : iSize);
	return (int)iSize;
}

static int __xuiTestImeGetEnabled(xui_proxy pProxy)
{
	(void)pProxy;
	return 0;
}

static int __xuiTestImeSetEnabled(xui_proxy pProxy, int bEnabled)
{
	(void)pProxy;
	(void)bEnabled;
	return XUI_OK;
}

static int __xuiTestImeSetCandidateRect(xui_proxy pProxy, xui_rect_t tRect)
{
	(void)pProxy;
	(void)tRect;
	return XUI_OK;
}

static int __xuiTestGetCaps(xui_proxy pProxy, xui_proxy_caps_t* pCaps)
{
	(void)pProxy;
	if ( pCaps == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	memset(pCaps, 0, sizeof(*pCaps));
	pCaps->iSize = sizeof(*pCaps);
	pCaps->iCaps = XUI_PROXY_CAP_SURFACE_TARGET | XUI_PROXY_CAP_SURFACE_READ |
	               XUI_PROXY_CAP_SURFACE_QUAD | XUI_PROXY_CAP_SURFACE_CLEAR_RECT |
	               XUI_PROXY_CAP_SURFACE_SAMPLER | XUI_PROXY_CAP_DRAW_CONTEXT |
	               XUI_PROXY_CAP_SHAPE | XUI_PROXY_CAP_FONT_TTF |
	               XUI_PROXY_CAP_FONT_XRF | XUI_PROXY_CAP_TEXT |
	               XUI_PROXY_CAP_MESH_TRIANGLES | XUI_PROXY_CAP_PATH_FILL |
	               XUI_PROXY_CAP_PATH_STROKE | XUI_PROXY_CAP_PATH_DASH |
	               XUI_PROXY_CAP_PATH_AA | XUI_PROXY_CAP_SVG_SURFACE |
	               XUI_PROXY_CAP_TEXT_CONTEXT | XUI_PROXY_CAP_TEXT_SCRIPT |
	               XUI_PROXY_CAP_TEXT_LANGUAGE | XUI_PROXY_CAP_TEXT_RTL;
	pCaps->iSurfaceFormat = XUI_SURFACE_FORMAT_RGBA8;
	pCaps->iInternalAlpha = XUI_SURFACE_ALPHA_PREMULTIPLIED;
	pCaps->tDefaultSampler.iMinFilter = XUI_SURFACE_FILTER_NEAREST;
	pCaps->tDefaultSampler.iMagFilter = XUI_SURFACE_FILTER_NEAREST;
	pCaps->tDefaultSampler.iWrapS = XUI_SURFACE_WRAP_CLAMP;
	pCaps->tDefaultSampler.iWrapT = XUI_SURFACE_WRAP_CLAMP;
	return XUI_OK;
}

static int __xuiTestSurfaceCreate(xui_proxy pProxy, xui_surface* ppSurface, const xui_surface_desc_t* pDesc)
{
	xui_surface pSurface;
	xui_test_proxy_state_t* pState;

	if ( (ppSurface == NULL) || (pDesc == NULL) || (pDesc->iWidth <= 0) || (pDesc->iHeight <= 0) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*ppSurface = NULL;
	pState = (pProxy != NULL) ? (xui_test_proxy_state_t*)pProxy->pUser : NULL;
	if ( (pState != NULL) && (pState->iFailNextSurfaceCreate != 0) ) {
		int iError = pState->iFailNextSurfaceCreate;
		pState->iFailNextSurfaceCreate = 0;
		return iError;
	}
	pSurface = (xui_surface)xrtCalloc(1, sizeof(*pSurface));
	if ( pSurface == NULL ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	pSurface->iMagic = XUI_TEST_SURFACE_MAGIC;
	pSurface->tDesc = *pDesc;
	pSurface->iGeneration = 1;
	*ppSurface = pSurface;
	return XUI_OK;
}

static int __xuiTestSurfaceCreateRGBA(xui_proxy pProxy, xui_surface* ppSurface, int iWidth, int iHeight, const void* pPixels, int iStride, uint32_t iFlags)
{
	xui_surface_desc_t tDesc;

	(void)pPixels;
	(void)iStride;
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iKind = XUI_SURFACE_KIND_TEXTURE;
	tDesc.iFormat = XUI_SURFACE_FORMAT_RGBA8;
	tDesc.iWidth = iWidth;
	tDesc.iHeight = iHeight;
	tDesc.iFlags = iFlags;
	return __xuiTestSurfaceCreate(pProxy, ppSurface, &tDesc);
}

static int __xuiTestZstdDecompress(xui_proxy pProxy, void* pOutput, int iOutputCapacity, const void* pInput, int iInputSize, int* pOutputSize)
{
	xui_test_proxy_state_t* pState;

	if ( (pOutput == NULL) || (iOutputCapacity <= 0) || (pInput == NULL) || (iInputSize <= 0) || (pOutputSize == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState = (xui_test_proxy_state_t*)pProxy->pUser;
	if ( pState != NULL ) pState->iZstdDecompressCount++;
	memset(pOutput, 0, (size_t)iOutputCapacity);
	*pOutputSize = iOutputCapacity;
	return XUI_OK;
}

static int __xuiTestSurfaceLoadFile(xui_proxy pProxy, xui_surface* ppSurface, const char* sPath, uint32_t iFlags)
{
	xui_test_proxy_state_t* pState;

	(void)sPath;
	pState = (xui_test_proxy_state_t*)pProxy->pUser;
	if ( pState != NULL ) pState->iSurfaceLoadCount++;
	return __xuiTestSurfaceCreateRGBA(pProxy, ppSurface, 8, 8, NULL, 0, iFlags);
}

static int __xuiTestSurfaceLoadMemory(xui_proxy pProxy, xui_surface* ppSurface, const void* pData, int iSize, uint32_t iFlags)
{
	xui_test_proxy_state_t* pState;

	(void)pData;
	(void)iSize;
	pState = (xui_test_proxy_state_t*)pProxy->pUser;
	if ( pState != NULL ) pState->iSurfaceLoadCount++;
	return __xuiTestSurfaceCreateRGBA(pProxy, ppSurface, 8, 8, NULL, 0, iFlags);
}

static int __xuiTestSurfaceLoadSvgFile(xui_proxy pProxy, xui_surface* ppSurface, const char* sPath, int iWidth, int iHeight, uint32_t iFlags)
{
	xui_test_proxy_state_t* pState;

	(void)sPath;
	pState = (xui_test_proxy_state_t*)pProxy->pUser;
	if ( pState != NULL ) pState->iSvgSurfaceLoadCount++;
	return __xuiTestSurfaceCreateRGBA(pProxy, ppSurface, iWidth, iHeight, NULL, 0, iFlags);
}

static int __xuiTestSurfaceLoadSvgMemory(xui_proxy pProxy, xui_surface* ppSurface, const void* pData, int iSize, int iWidth, int iHeight, uint32_t iFlags)
{
	xui_test_proxy_state_t* pState;

	(void)pData;
	(void)iSize;
	pState = (xui_test_proxy_state_t*)pProxy->pUser;
	if ( pState != NULL ) pState->iSvgSurfaceLoadCount++;
	return __xuiTestSurfaceCreateRGBA(pProxy, ppSurface, iWidth, iHeight, NULL, 0, iFlags);
}

static int __xuiTestSurfaceUpdateRGBA(xui_proxy pProxy, xui_surface pSurface, xui_rect_i_t tRect, const void* pPixels, int iStride)
{
	(void)pProxy;
	(void)tRect;
	(void)pPixels;
	(void)iStride;
	if ( !__xuiTestSurfaceValid(pSurface) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSurface->iGeneration++;
	return XUI_OK;
}

static int __xuiTestSurfaceReadRGBA(xui_proxy pProxy, xui_surface pSurface, void* pPixels, int iStride)
{
	(void)pProxy;
	if ( !__xuiTestSurfaceValid(pSurface) || pPixels == NULL ||
		pSurface->tDesc.iWidth <= 0 || pSurface->tDesc.iHeight <= 0 ||
		pSurface->tDesc.iWidth > INT_MAX / 4 ||
		iStride < pSurface->tDesc.iWidth * 4 ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(pPixels, 0, (size_t)iStride * (size_t)pSurface->tDesc.iHeight);
	return XUI_OK;
}

static int __xuiTestSurfaceGetDesc(xui_proxy pProxy, xui_surface pSurface, xui_surface_desc_t* pDesc)
{
	(void)pProxy;
	if ( !__xuiTestSurfaceValid(pSurface) || (pDesc == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*pDesc = pSurface->tDesc;
	return XUI_OK;
}

static int __xuiTestSurfaceDraw(xui_proxy pProxy, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags)
{
	(void)pProxy;
	if ( !__xuiTestSurfaceValid(pSurface) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSurface->iDrawCount++;
	pSurface->tLastSrc = tSrc;
	pSurface->tLastDst = tDst;
	pSurface->iLastColor = iColor;
	pSurface->iLastFlags = iFlags;
	return XUI_OK;
}

static int __xuiTestSurfaceClear(xui_proxy pProxy, xui_surface pTarget, uint32_t iColor)
{
	xui_test_proxy_state_t* pState;

	pState = (pProxy != NULL) ? (xui_test_proxy_state_t*)pProxy->pUser : NULL;
	if ( (pState != NULL) && pState->bSurfaceClearUnsupported ) return XUI_ERROR_UNSUPPORTED;
	if ( !__xuiTestSurfaceValid(pTarget) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pTarget->iClearCount++;
	pTarget->iLastColor = iColor;
	return XUI_OK;
}

static int __xuiTestSurfaceClearRect(xui_proxy pProxy, xui_surface pTarget, xui_rect_t tRect, uint32_t iColor)
{
	(void)tRect;
	return __xuiTestSurfaceClear(pProxy, pTarget, iColor);
}

static int __xuiTestSurfaceDrawTo(xui_proxy pProxy, xui_surface pTarget, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags)
{
	(void)pProxy;
	if ( !__xuiTestSurfaceValid(pTarget) || !__xuiTestSurfaceValid(pSurface) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pTarget->iDrawCount++;
	pTarget->tLastSrc = tSrc;
	pTarget->tLastDst = tDst;
	pTarget->iLastColor = iColor;
	pTarget->iLastFlags = iFlags;
	return XUI_OK;
}

static int __xuiTestSurfaceDrawQuad(xui_proxy pProxy, xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags)
{
	(void)pProxy;
	(void)pVertices;
	(void)iFlags;
	if ( !__xuiTestSurfaceValid(pSurface) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSurface->iDrawCount++;
	return XUI_OK;
}

static int __xuiTestSurfaceDrawQuadTo(xui_proxy pProxy, xui_surface pTarget, xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags)
{
	(void)pProxy;
	(void)pVertices;
	(void)iFlags;
	if ( !__xuiTestSurfaceValid(pTarget) || !__xuiTestSurfaceValid(pSurface) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pTarget->iDrawCount++;
	return XUI_OK;
}

static int __xuiTestSurfaceGetSampler(xui_proxy pProxy, xui_surface pSurface, xui_surface_sampler_t* pSampler)
{
	(void)pProxy;
	if ( !__xuiTestSurfaceValid(pSurface) || (pSampler == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSampler->iMinFilter = XUI_SURFACE_FILTER_NEAREST;
	pSampler->iMagFilter = XUI_SURFACE_FILTER_NEAREST;
	pSampler->iWrapS = XUI_SURFACE_WRAP_CLAMP;
	pSampler->iWrapT = XUI_SURFACE_WRAP_CLAMP;
	return XUI_OK;
}

static int __xuiTestSurfaceSetSampler(xui_proxy pProxy, xui_surface pSurface, const xui_surface_sampler_t* pSampler)
{
	(void)pProxy;
	(void)pSampler;
	return __xuiTestSurfaceValid(pSurface) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiTestSurfaceGetGeneration(xui_proxy pProxy, xui_surface pSurface, uint32_t* pGeneration)
{
	(void)pProxy;
	if ( !__xuiTestSurfaceValid(pSurface) || (pGeneration == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*pGeneration = pSurface->iGeneration;
	return XUI_OK;
}

static void __xuiTestSurfaceDestroy(xui_proxy pProxy, xui_surface pSurface)
{
	xui_test_proxy_state_t* pState;

	pState = (pProxy != NULL) ? (xui_test_proxy_state_t*)pProxy->pUser : NULL;
	if ( __xuiTestSurfaceValid(pSurface) ) {
		if ( pState != NULL ) pState->iSurfaceDestroyCount++;
		pSurface->iMagic = 0;
		xrtFree(pSurface);
	}
}

static int __xuiTestDrawBegin(xui_proxy pProxy, xui_draw_context* ppDraw, xui_surface pTarget)
{
	xui_draw_context pDraw;

	(void)pProxy;
	if ( (ppDraw == NULL) || !__xuiTestSurfaceValid(pTarget) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*ppDraw = NULL;
	pDraw = (xui_draw_context)xrtCalloc(1, sizeof(*pDraw));
	if ( pDraw == NULL ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	pDraw->iMagic = XUI_TEST_DRAW_MAGIC;
	pDraw->pTarget = pTarget;
	*ppDraw = pDraw;
	return XUI_OK;
}

static int __xuiTestDrawEnd(xui_proxy pProxy, xui_draw_context pDraw)
{
	xui_test_proxy_state_t* pState;
	int iError;

	if ( !__xuiTestDrawValid(pDraw) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState = (pProxy != NULL) ? (xui_test_proxy_state_t*)pProxy->pUser : NULL;
	iError = (pState != NULL) ? pState->iFailNextDrawEnd : 0;
	if ( pState != NULL ) pState->iFailNextDrawEnd = 0;
	pDraw->iMagic = 0;
	xrtFree(pDraw);
	return (iError != 0) ? iError : XUI_OK;
}

static int __xuiTestDrawClearRect(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	(void)pProxy;
	(void)tRect;
	if ( !__xuiTestDrawValid(pDraw) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pDraw->pTarget->iClearCount++;
	pDraw->pTarget->iLastColor = iColor;
	return XUI_OK;
}

static int __xuiTestDrawSurface(xui_proxy pProxy, xui_draw_context pDraw, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags)
{
	(void)pProxy;
	if ( !__xuiTestDrawValid(pDraw) || !__xuiTestSurfaceValid(pSurface) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pDraw->pTarget->iDrawCount++;
	pDraw->pTarget->tLastSrc = tSrc;
	pDraw->pTarget->tLastDst = tDst;
	pDraw->pTarget->iLastColor = iColor;
	pDraw->pTarget->iLastFlags = iFlags;
	return XUI_OK;
}

static int __xuiTestDrawSurfaceQuad(xui_proxy pProxy, xui_draw_context pDraw, xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags)
{
	(void)pProxy;
	(void)pVertices;
	(void)iFlags;
	if ( !__xuiTestDrawValid(pDraw) || !__xuiTestSurfaceValid(pSurface) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pDraw->pTarget->iDrawCount++;
	return XUI_OK;
}

static int __xuiTestDrawMeshTriangles(xui_proxy pProxy, xui_draw_context pDraw, const xui_mesh_vertex_t* pVertices, int iVertexCount, const uint32_t* pIndices, int iIndexCount, uint32_t iFlags)
{
	xui_test_proxy_state_t* pState;

	(void)iFlags;
	if ( !__xuiTestDrawValid(pDraw) || (pVertices == NULL) || (iVertexCount <= 0) ||
	     (pIndices == NULL) || (iIndexCount <= 0) || ((iIndexCount % 3) != 0) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState = (xui_test_proxy_state_t*)pProxy->pUser;
	if ( pState != NULL ) {
		pState->iMeshDrawCount++;
		pState->iLastMeshVertexCount = iVertexCount;
		pState->iLastMeshIndexCount = iIndexCount;
	}
	pDraw->pTarget->iDrawCount++;
	return XUI_OK;
}

static int __xuiTestDrawPath(xui_proxy pProxy, xui_draw_context pDraw, const xui_path_command_t* pCommands, int iCommandCount, const xui_path_style_t* pStyle, float fTolerance)
{
	xui_test_proxy_state_t* pState;

	if ( !__xuiTestDrawValid(pDraw) || (pCommands == NULL) || (iCommandCount <= 0) ||
	     (pStyle == NULL) || (pStyle->iSize < sizeof(*pStyle)) || (fTolerance <= 0.0f) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState = (xui_test_proxy_state_t*)pProxy->pUser;
	if ( pState != NULL ) {
		pState->iPathDrawCount++;
		pState->iLastPathCommandCount = iCommandCount;
	}
	pDraw->pTarget->iDrawCount++;
	return XUI_OK;
}

static int __xuiTestDrawSvgPath(xui_proxy pProxy, xui_draw_context pDraw, const char* sPath, xui_rect_t tViewBox, xui_rect_t tTarget, const xui_path_style_t* pStyle, float fTolerance)
{
	xui_test_proxy_state_t* pState;

	if ( !__xuiTestDrawValid(pDraw) || (sPath == NULL) || (sPath[0] == '\0') ||
	     (tViewBox.fW <= 0.0f) || (tViewBox.fH <= 0.0f) ||
	     (tTarget.fW <= 0.0f) || (tTarget.fH <= 0.0f) ||
	     (pStyle == NULL) || (pStyle->iSize < sizeof(*pStyle)) || (fTolerance <= 0.0f) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState = (xui_test_proxy_state_t*)pProxy->pUser;
	if ( pState != NULL ) pState->iSvgPathDrawCount++;
	pDraw->pTarget->iDrawCount++;
	pDraw->pTarget->tLastDst = tTarget;
	pDraw->pTarget->iLastColor = pStyle->iFillColor;
	return XUI_OK;
}

static int __xuiTestDrawClipGet(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t* pRect, int* pHasClip)
{
	xui_test_proxy_state_t* pState;
	if ( !__xuiTestDrawValid(pDraw) || (pRect == NULL) || (pHasClip == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pState = (xui_test_proxy_state_t*)pProxy->pUser;
	if ( pState != NULL ) pState->iDrawClipGetCount++;
	*pRect = pDraw->tClip;
	*pHasClip = pDraw->bHasClip;
	return XUI_OK;
}

static int __xuiTestDrawClipSet(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect)
{
	xui_test_proxy_state_t* pState;
	if ( !__xuiTestDrawValid(pDraw) || (tRect.fW < 0.0f) || (tRect.fH < 0.0f) ) return XUI_ERROR_INVALID_ARGUMENT;
	pState = (xui_test_proxy_state_t*)pProxy->pUser;
	pDraw->tClip = tRect;
	pDraw->bHasClip = 1;
	if ( pState != NULL ) {
		pState->iDrawClipSetCount++;
		pState->tLastDrawClip = tRect;
		pState->bLastDrawClipActive = 1;
	}
	return XUI_OK;
}

static int __xuiTestDrawClipClear(xui_proxy pProxy, xui_draw_context pDraw)
{
	xui_test_proxy_state_t* pState;
	if ( !__xuiTestDrawValid(pDraw) ) return XUI_ERROR_INVALID_ARGUMENT;
	pState = (xui_test_proxy_state_t*)pProxy->pUser;
	memset(&pDraw->tClip, 0, sizeof(pDraw->tClip));
	pDraw->bHasClip = 0;
	if ( pState != NULL ) {
		pState->iDrawClipClearCount++;
		pState->bLastDrawClipActive = 0;
	}
	return XUI_OK;
}

static int __xuiTestDrawRectFill(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	int iSlot;

	(void)pProxy;
	if ( !__xuiTestDrawValid(pDraw) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pDraw->pTarget->iDrawCount++;
	pDraw->pTarget->iRectFillCount++;
	for ( iSlot = 0; iSlot < (int)(sizeof(pDraw->pTarget->arrRectFillCountColors) / sizeof(pDraw->pTarget->arrRectFillCountColors[0])); iSlot++ ) {
		if ( pDraw->pTarget->arrRectFillCountColors[iSlot] == iColor ) {
			pDraw->pTarget->arrRectFillColorCounts[iSlot]++;
			pDraw->pTarget->arrRectFillLastOrders[iSlot] = pDraw->pTarget->iRectFillCount;
			pDraw->pTarget->arrRectFillLastRects[iSlot] = tRect;
			break;
		}
		if ( pDraw->pTarget->arrRectFillCountColors[iSlot] == 0u ) {
			pDraw->pTarget->arrRectFillCountColors[iSlot] = iColor;
			pDraw->pTarget->arrRectFillColorCounts[iSlot] = 1;
			pDraw->pTarget->arrRectFillLastOrders[iSlot] = pDraw->pTarget->iRectFillCount;
			pDraw->pTarget->arrRectFillLastRects[iSlot] = tRect;
			break;
		}
	}
	pDraw->pTarget->tLastRect = tRect;
	pDraw->pTarget->iLastColor = iColor;
	return XUI_OK;
}

static int __xuiTestDrawPoint(xui_proxy pProxy, xui_draw_context pDraw, float fX, float fY, float fSize, uint32_t iColor)
{
	xui_test_proxy_state_t* pState = (pProxy != NULL) ? (xui_test_proxy_state_t*)pProxy->pUser : NULL;
	if ( pState != NULL ) {
		pState->fLastPointX = fX;
		pState->fLastPointY = fY;
	}
	(void)fSize;
	return __xuiTestDrawRectFill(pProxy, pDraw, (xui_rect_t){0.0f, 0.0f, 1.0f, 1.0f}, iColor);
}

static int __xuiTestDrawLine(xui_proxy pProxy, xui_draw_context pDraw, float fX0, float fY0, float fX1, float fY1, float fWidth, uint32_t iColor)
{
	(void)fX0;
	(void)fY0;
	(void)fX1;
	(void)fY1;
	(void)fWidth;
	return __xuiTestDrawPoint(pProxy, pDraw, 0.0f, 0.0f, 1.0f, iColor);
}

static int __xuiTestDrawTriangleFill(xui_proxy pProxy, xui_draw_context pDraw, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, uint32_t iColor)
{
	(void)tA;
	(void)tB;
	(void)tC;
	return __xuiTestDrawPoint(pProxy, pDraw, 0.0f, 0.0f, 1.0f, iColor);
}

static int __xuiTestDrawTriangleStroke(xui_proxy pProxy, xui_draw_context pDraw, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, float fWidth, uint32_t iColor)
{
	(void)fWidth;
	return __xuiTestDrawTriangleFill(pProxy, pDraw, tA, tB, tC, iColor);
}

static int __xuiTestDrawRectStroke(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	(void)fWidth;
	return __xuiTestDrawRectFill(pProxy, pDraw, tRect, iColor);
}

static int __xuiTestDrawCircleFill(xui_proxy pProxy, xui_draw_context pDraw, float fX, float fY, float fRadius, uint32_t iColor)
{
	(void)fX;
	(void)fY;
	(void)fRadius;
	return __xuiTestDrawPoint(pProxy, pDraw, 0.0f, 0.0f, 1.0f, iColor);
}

static int __xuiTestDrawCircleStroke(xui_proxy pProxy, xui_draw_context pDraw, float fX, float fY, float fRadius, float fWidth, uint32_t iColor)
{
	(void)fWidth;
	return __xuiTestDrawCircleFill(pProxy, pDraw, fX, fY, fRadius, iColor);
}



static int __xuiTestDrawText(xui_proxy pProxy, xui_draw_context pDraw, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags)
{
    xui_font pFont = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->pFont : NULL;
    const char* sText = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->sText : NULL;

	if ( !__xuiTestDrawValid(pDraw) || !__xuiTestFontValid(pFont) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pProxy != NULL && pProxy->pUser != NULL ) {
		((xui_test_proxy_state_t*)pProxy->pUser)->iLastTextDrawItemFlags = pTextItem->iFlags;
		((xui_test_proxy_state_t*)pProxy->pUser)->iLastTextDrawSize = pTextItem->iTextSize;
	}
	pDraw->pTarget->iDrawCount++;
	pDraw->pTarget->iTextDrawCount++;
	pDraw->pTarget->tLastTextRect = tRect;
	pDraw->pTarget->iLastTextColor = iColor;
	pDraw->pTarget->iLastTextFlags = iFlags;
	if ( sText != NULL ) {
		strncpy(pDraw->pTarget->sLastText, sText, sizeof(pDraw->pTarget->sLastText) - 1u);
		pDraw->pTarget->sLastText[sizeof(pDraw->pTarget->sLastText) - 1u] = '\0';
	} else {
		pDraw->pTarget->sLastText[0] = '\0';
	}
	return XUI_OK;
}

static int __xuiTestShapeRectFill(xui_proxy pProxy, xui_surface pTarget, xui_rect_t tRect, uint32_t iColor)
{
	int iSlot;

	(void)pProxy;
	if ( !__xuiTestSurfaceValid(pTarget) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pTarget->iDrawCount++;
	pTarget->iRectFillCount++;
	for ( iSlot = 0; iSlot < (int)(sizeof(pTarget->arrRectFillCountColors) / sizeof(pTarget->arrRectFillCountColors[0])); iSlot++ ) {
		if ( pTarget->arrRectFillCountColors[iSlot] == iColor ) {
			pTarget->arrRectFillColorCounts[iSlot]++;
			pTarget->arrRectFillLastOrders[iSlot] = pTarget->iRectFillCount;
			pTarget->arrRectFillLastRects[iSlot] = tRect;
			break;
		}
		if ( pTarget->arrRectFillCountColors[iSlot] == 0u ) {
			pTarget->arrRectFillCountColors[iSlot] = iColor;
			pTarget->arrRectFillColorCounts[iSlot] = 1;
			pTarget->arrRectFillLastOrders[iSlot] = pTarget->iRectFillCount;
			pTarget->arrRectFillLastRects[iSlot] = tRect;
			break;
		}
	}
	pTarget->tLastRect = tRect;
	pTarget->iLastColor = iColor;
	return XUI_OK;
}

static int __xuiTestShapePoint(xui_proxy pProxy, xui_surface pTarget, float fX, float fY, float fSize, uint32_t iColor)
{
	(void)fX;
	(void)fY;
	(void)fSize;
	return __xuiTestShapeRectFill(pProxy, pTarget, (xui_rect_t){0.0f, 0.0f, 1.0f, 1.0f}, iColor);
}

static int __xuiTestShapeLine(xui_proxy pProxy, xui_surface pTarget, float fX0, float fY0, float fX1, float fY1, float fWidth, uint32_t iColor)
{
	(void)fX0;
	(void)fY0;
	(void)fX1;
	(void)fY1;
	(void)fWidth;
	return __xuiTestShapePoint(pProxy, pTarget, 0.0f, 0.0f, 1.0f, iColor);
}

static int __xuiTestShapeTriangleFill(xui_proxy pProxy, xui_surface pTarget, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, uint32_t iColor)
{
	(void)tA;
	(void)tB;
	(void)tC;
	return __xuiTestShapePoint(pProxy, pTarget, 0.0f, 0.0f, 1.0f, iColor);
}

static int __xuiTestShapeTriangleStroke(xui_proxy pProxy, xui_surface pTarget, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, float fWidth, uint32_t iColor)
{
	(void)fWidth;
	return __xuiTestShapeTriangleFill(pProxy, pTarget, tA, tB, tC, iColor);
}

static int __xuiTestShapeRectStroke(xui_proxy pProxy, xui_surface pTarget, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	(void)fWidth;
	return __xuiTestShapeRectFill(pProxy, pTarget, tRect, iColor);
}

static int __xuiTestShapeCircleFill(xui_proxy pProxy, xui_surface pTarget, float fX, float fY, float fRadius, uint32_t iColor)
{
	(void)fX;
	(void)fY;
	(void)fRadius;
	return __xuiTestShapePoint(pProxy, pTarget, 0.0f, 0.0f, 1.0f, iColor);
}

static int __xuiTestShapeCircleStroke(xui_proxy pProxy, xui_surface pTarget, float fX, float fY, float fRadius, float fWidth, uint32_t iColor)
{
	(void)fWidth;
	return __xuiTestShapeCircleFill(pProxy, pTarget, fX, fY, fRadius, iColor);
}



static int __xuiTestFontLoadFile(xui_proxy pProxy, xui_font* ppFont, const char* sPath, float fSize, uint32_t iFlags)
{
	xui_font pFont;

	(void)pProxy;
	(void)sPath;
	(void)iFlags;
	if ( ppFont == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*ppFont = NULL;
	pFont = (xui_font)xrtCalloc(1, sizeof(*pFont));
	if ( pFont == NULL ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	pFont->iMagic = XUI_TEST_FONT_MAGIC;
	pFont->fSize = (fSize > 0.0f) ? fSize : 16.0f;
	*ppFont = pFont;
	return XUI_OK;
}

static int __xuiTestFontLoadMemory(xui_proxy pProxy, xui_font* ppFont, const void* pData, int iSize, float fSize, uint32_t iFlags)
{
	(void)pData;
	(void)iSize;
	return __xuiTestFontLoadFile(pProxy, ppFont, NULL, fSize, iFlags);
}

static int __xuiTestFontLoadSystem(xui_proxy pProxy,xui_font* ppFont,const xui_system_font_desc_t* pDesc)
{
	xui_test_proxy_state_t* state=pProxy ? (xui_test_proxy_state_t*)pProxy->pUser:NULL;
	if(!state || !ppFont || !pDesc || pDesc->iSize<sizeof(*pDesc))return XUI_ERROR_INVALID_ARGUMENT;
	state->iSystemFontLoadCount++;
	if(state->iFailSystemFontLoad){
		int result=state->iFailSystemFontLoad;
		state->iFailSystemFontLoad=0;
		*ppFont=NULL;
		return result;
	}
	return __xuiTestFontLoadFile(pProxy,ppFont,NULL,pDesc->fSize,0);
}

static int __xuiTestFontGetMetrics(xui_proxy pProxy, xui_font pFont, xui_font_metrics_t* pMetrics)
{
	(void)pProxy;
	if ( !__xuiTestFontValid(pFont) || (pMetrics == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	memset(pMetrics, 0, sizeof(*pMetrics));
	pMetrics->fSize = pFont->fSize;
	pMetrics->fAscent = pFont->fSize * 0.8f;
	pMetrics->fDescent = pFont->fSize * 0.2f;
	pMetrics->fLineHeight = pFont->fSize;
	pMetrics->fUnderlinePosition = pFont->fSize * .1f;
	pMetrics->fUnderlineThickness = 1;
	pMetrics->fStrikePosition = -pMetrics->fAscent * .35f;
	pMetrics->fStrikeThickness = 1;
	return XUI_OK;
}

static void __xuiTestFontDestroy(xui_proxy pProxy, xui_font pFont)
{
	xui_test_proxy_state_t* state=pProxy ? (xui_test_proxy_state_t*)pProxy->pUser:NULL;
	if ( __xuiTestFontValid(pFont) ) {
		if(state)state->iFontDestroyCount++;
		pFont->iMagic = 0;
		xrtFree(pFont);
	}
}

static int __xuiTestTextMeasure(xui_proxy pProxy, const xui_text_item_t* pTextItem, xui_vec2_t* pSize)
{
    xui_font pFont = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->pFont : NULL;
    const char* sText = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->sText : NULL;
	xui_test_proxy_state_t* pState = (pProxy != NULL) ? (xui_test_proxy_state_t*)pProxy->pUser : NULL;

	int iLen;

	if ( !__xuiTestFontValid(pFont) || (pSize == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pState != NULL ) {
		pState->iTextMeasureCount++;
		pState->iLastTextMeasureFlags = pTextItem->iFlags;
	}
	iLen = (sText != NULL) ? (int)strlen(sText) : 0;
	pSize->fX = (float)iLen * pFont->fSize * 0.5f;
	pSize->fY = pFont->fSize;
	return XUI_OK;
}

static int __xuiTestDrawTextSpans(xui_proxy pProxy, xui_draw_context pDraw, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags, const xui_text_paint_span_t* pSpans, int iSpanCount)
{
    int iTextSize = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->iTextSize : 0;

	(void)iTextSize;
	if ( iSpanCount < 0 || (iSpanCount > 0 && pSpans == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iSpanCount > 0 ) iColor = pSpans[iSpanCount - 1].iColor;
	return __xuiTestDrawText(pProxy, pDraw, pTextItem, tRect, iColor, iFlags);
}

static int __xuiTestFontCreateSized(xui_proxy pProxy, xui_font* ppFont, xui_font pSource, float fSize)
{
	if ( !__xuiTestFontValid(pSource) || fSize <= 0.0f ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiTestFontLoadFile(pProxy, ppFont, NULL, fSize, 0);
}

static void __xuiTestRetainedPaintFree(void* pPaint)
{
	xui_test_proxy_state_t* pState = *(xui_test_proxy_state_t**)pPaint;
	pState->iRetainedPaintFreed++;
	xrtFree(pPaint);
}

static int __xuiTestTextShape(xui_proxy pProxy, const xui_text_item_t* pTextItem, xui_text_shape_t* pShape)
{
    xui_font pFont = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->pFont : NULL;
    const char* sText = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->sText : NULL;
    int iTextSize = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->iTextSize : 0;
    uint32_t iFlags = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->iFlags : 0;

	int iAt;
	int iNext;
	int iCount;
	int i;
	xui_test_proxy_state_t* pState = (pProxy != NULL) ? (xui_test_proxy_state_t*)pProxy->pUser : NULL;
	if ( !__xuiTestFontValid(pFont) || sText == NULL || iTextSize < -1 || pShape == NULL )
		return XUI_ERROR_INVALID_ARGUMENT;
	if ( pState != NULL ) pState->iTextShapeCount++;
	if ( pState != NULL ) pState->iLastTextShapeFlags = iFlags;
	if ( iTextSize < 0 ) iTextSize = (int)strlen(sText);
	if ( pState != NULL ) pState->iTextShapeBytes += (size_t)iTextSize;
	memset(pShape, 0, sizeof(*pShape));
	pShape->iSize = sizeof(*pShape);
	pShape->iFlags = iFlags;
	pShape->iTextSize = iTextSize;
	pShape->fAscent = pFont->fSize * 0.8f;
	pShape->fDescent = pFont->fSize * 0.2f;
	pShape->fLineHeight = pFont->fSize;
	pShape->fHeight = pFont->fSize;
	iCount = 0;
	for ( iAt = 0; iAt < iTextSize; iAt = iNext ) {
		unsigned char c = (unsigned char)sText[iAt];
		iNext = iAt + (c < 0x80u ? 1 : (c < 0xe0u ? 2 : (c < 0xf0u ? 3 : 4)));
		if ( iNext > iTextSize ) iNext = iTextSize;
		iCount++;
	}
	if ( iCount > 0 ) {
		pShape->pClusters = (xui_text_cluster_t*)xrtCalloc((size_t)iCount, sizeof(*pShape->pClusters));
		if ( pShape->pClusters == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	}
	pShape->iClusterCount = iCount;
	for ( iAt = 0, i = 0; iAt < iTextSize; iAt = iNext, i++ ) {
		unsigned char c = (unsigned char)sText[iAt];
		iNext = iAt + (c < 0x80u ? 1 : (c < 0xe0u ? 2 : (c < 0xf0u ? 3 : 4)));
		if ( iNext > iTextSize ) iNext = iTextSize;
		pShape->pClusters[i].iSize = sizeof(pShape->pClusters[i]);
		pShape->pClusters[i].iTextStart = iAt;
		pShape->pClusters[i].iTextEnd = iNext;
		pShape->pClusters[i].fAdvance = pFont->fSize * 0.5f;
		pShape->fWidth += pShape->pClusters[i].fAdvance;
	}
	if ( pState != NULL && pState->bRetainedText &&
	     (iFlags & XUI_TEXT_SHAPE_RETAIN_PAINT) != 0 ) {
		xui_test_proxy_state_t** ppPaintOwner = xrtMalloc(sizeof(*ppPaintOwner));
		if ( ppPaintOwner == NULL ) {
			xrtFree(pShape->pClusters);
			memset(pShape, 0, sizeof(*pShape));
			return XUI_ERROR_OUT_OF_MEMORY;
		}
		*ppPaintOwner = pState;
		pShape->pPaint = ppPaintOwner;
		pShape->iPaintBytes = sizeof(*ppPaintOwner);
		pShape->paintFree = __xuiTestRetainedPaintFree;
		pState->iRetainedPaintCreated++;
	}
	return XUI_OK;
}

static int __xuiTestDrawTextShapeRange(xui_proxy pProxy, xui_draw_context pDraw,
	const xui_text_shape_t* pShape, int iStart, int iEnd, xui_rect_t tRect,
	uint32_t iColor, uint32_t iFlags)
{
	xui_test_proxy_state_t* pState = (pProxy != NULL) ? (xui_test_proxy_state_t*)pProxy->pUser : NULL;
	if ( !__xuiTestDrawValid(pDraw) || pShape == NULL || pShape->pPaint == NULL ||
	     iStart < 0 || iEnd < iStart || iEnd > pShape->iTextSize ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pState != NULL ) pState->iTextShapeRangeDrawCount++;
	pDraw->pTarget->iDrawCount++;
	pDraw->pTarget->iTextDrawCount++;
	pDraw->pTarget->tLastTextRect = tRect;
	pDraw->pTarget->iLastTextColor = iColor;
	pDraw->pTarget->iLastTextFlags = iFlags;
	return XUI_OK;
}

static int __xuiTestDrawTextShapeRangeSpans(xui_proxy pProxy,
	xui_draw_context pDraw, const xui_text_shape_t* pShape,
	int iStart, int iEnd, xui_rect_t tRect, uint32_t iColor,
	uint32_t iFlags, float fDrawOffsetX,
	const xui_text_paint_span_t* pSpans, int iSpanCount)
{
	int i;

	if ( iSpanCount < 0 || (iSpanCount > 0 && pSpans == NULL) ||
	     fDrawOffsetX < -0.5f || fDrawOffsetX > 0.5f ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	for ( i = 0; i < iSpanCount; i++ ) {
		if ( pSpans[i].iSize < sizeof(pSpans[i]) ||
		     pSpans[i].iStart < iStart || pSpans[i].iEnd < pSpans[i].iStart ||
		     pSpans[i].iEnd > iEnd ||
		     (i > 0 && pSpans[i].iStart < pSpans[i - 1].iEnd) ) {
			return XUI_ERROR_INVALID_ARGUMENT;
		}
	}
	return __xuiTestDrawTextShapeRange(pProxy, pDraw, pShape,
		iStart, iEnd, tRect, iColor, iFlags);
}

static int __xuiTestTextDraw(xui_proxy pProxy, xui_surface pTarget, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags)
{
    xui_font pFont = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->pFont : NULL;
    const char* sText = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->sText : NULL;

	if ( !__xuiTestSurfaceValid(pTarget) || !__xuiTestFontValid(pFont) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pProxy != NULL && pProxy->pUser != NULL ) {
		((xui_test_proxy_state_t*)pProxy->pUser)->iLastTextDrawItemFlags = pTextItem->iFlags;
		((xui_test_proxy_state_t*)pProxy->pUser)->iLastTextDrawSize = pTextItem->iTextSize;
	}
	pTarget->iDrawCount++;
	pTarget->iTextDrawCount++;
	pTarget->tLastTextRect = tRect;
	pTarget->iLastTextColor = iColor;
	pTarget->iLastTextFlags = iFlags;
	if ( sText != NULL ) {
		strncpy(pTarget->sLastText, sText, sizeof(pTarget->sLastText) - 1u);
		pTarget->sLastText[sizeof(pTarget->sLastText) - 1u] = '\0';
	} else {
		pTarget->sLastText[0] = '\0';
	}
	return XUI_OK;
}

static double __xuiTestClockSeconds(xui_proxy pProxy)
{
	xui_test_proxy_state_t* pState = (xui_test_proxy_state_t*)pProxy->pUser;
	return (pState != NULL) ? pState->fClockSeconds : 0.0;
}

static void __xuiTestRequestFrame(xui_proxy pProxy, float fDelaySeconds)
{
	xui_test_proxy_state_t* pState = (xui_test_proxy_state_t*)pProxy->pUser;
	if ( pState == NULL ) return;
	pState->fLastFrameDelay = fDelaySeconds;
	pState->iFrameRequestCount++;
}

void xuiTestProxyInit(xui_test_proxy_state_t* pState)
{
	if ( pState == NULL ) {
		return;
	}
	memset(pState, 0, sizeof(*pState));
	pState->tProxy.iSize = sizeof(pState->tProxy);
	pState->tProxy.iVersion = XUI_PROXY_VERSION;
	pState->tProxy.pUser = pState;
	pState->tProxy.getCaps = __xuiTestGetCaps;
	pState->tProxy.clipboardSetText = __xuiTestClipboardSetText;
	pState->tProxy.clipboardGetText = __xuiTestClipboardGetText;
	pState->tProxy.clipboardSetItems = __xuiTestClipboardSetItems;
	pState->tProxy.clipboardGetData = __xuiTestClipboardGetData;
	pState->tProxy.imeGetEnabled = __xuiTestImeGetEnabled;
	pState->tProxy.imeSetEnabled = __xuiTestImeSetEnabled;
	pState->tProxy.imeSetCandidateRect = __xuiTestImeSetCandidateRect;
	pState->tProxy.surfaceCreate = __xuiTestSurfaceCreate;
	pState->tProxy.surfaceCreateRGBA = __xuiTestSurfaceCreateRGBA;
	pState->tProxy.zstdDecompress = __xuiTestZstdDecompress;
	pState->tProxy.surfaceLoadFile = __xuiTestSurfaceLoadFile;
	pState->tProxy.surfaceLoadMemory = __xuiTestSurfaceLoadMemory;
	pState->tProxy.surfaceLoadSvgFile = __xuiTestSurfaceLoadSvgFile;
	pState->tProxy.surfaceLoadSvgMemory = __xuiTestSurfaceLoadSvgMemory;
	pState->tProxy.surfaceUpdateRGBA = __xuiTestSurfaceUpdateRGBA;
	pState->tProxy.surfaceReadRGBA = __xuiTestSurfaceReadRGBA;
	pState->tProxy.surfaceGetDesc = __xuiTestSurfaceGetDesc;
	pState->tProxy.surfaceDraw = __xuiTestSurfaceDraw;
	pState->tProxy.surfaceClear = __xuiTestSurfaceClear;
	pState->tProxy.surfaceClearRect = __xuiTestSurfaceClearRect;
	pState->tProxy.surfaceDrawTo = __xuiTestSurfaceDrawTo;
	pState->tProxy.surfaceDrawQuad = __xuiTestSurfaceDrawQuad;
	pState->tProxy.surfaceDrawQuadTo = __xuiTestSurfaceDrawQuadTo;
	pState->tProxy.surfaceGetSampler = __xuiTestSurfaceGetSampler;
	pState->tProxy.surfaceSetSampler = __xuiTestSurfaceSetSampler;
	pState->tProxy.surfaceGetGeneration = __xuiTestSurfaceGetGeneration;
	pState->tProxy.surfaceDestroy = __xuiTestSurfaceDestroy;
	pState->tProxy.shapePoint = __xuiTestShapePoint;
	pState->tProxy.shapeLine = __xuiTestShapeLine;
	pState->tProxy.shapeTriangleFill = __xuiTestShapeTriangleFill;
	pState->tProxy.shapeTriangleStroke = __xuiTestShapeTriangleStroke;
	pState->tProxy.shapeRectFill = __xuiTestShapeRectFill;
	pState->tProxy.shapeRectStroke = __xuiTestShapeRectStroke;
	pState->tProxy.shapeCircleFill = __xuiTestShapeCircleFill;
	pState->tProxy.shapeCircleStroke = __xuiTestShapeCircleStroke;
	pState->tProxy.fontLoadFile = __xuiTestFontLoadFile;
	pState->tProxy.fontLoadMemory = __xuiTestFontLoadMemory;
	pState->tProxy.fontLoadSystem = __xuiTestFontLoadSystem;
	pState->tProxy.fontGetMetrics = __xuiTestFontGetMetrics;
	pState->tProxy.fontDestroy = __xuiTestFontDestroy;
	pState->tProxy.fontCreateSized = __xuiTestFontCreateSized;
	pState->tProxy.textMeasure = __xuiTestTextMeasure;
	pState->tProxy.textDraw = __xuiTestTextDraw;
	pState->tProxy.drawBegin = __xuiTestDrawBegin;
	pState->tProxy.drawEnd = __xuiTestDrawEnd;
	pState->tProxy.drawClearRect = __xuiTestDrawClearRect;
	pState->tProxy.drawSurface = __xuiTestDrawSurface;
	pState->tProxy.drawSurfaceQuad = __xuiTestDrawSurfaceQuad;
	pState->tProxy.drawMeshTriangles = __xuiTestDrawMeshTriangles;
	pState->tProxy.drawPath = __xuiTestDrawPath;
	pState->tProxy.drawSvgPath = __xuiTestDrawSvgPath;
	pState->tProxy.drawPoint = __xuiTestDrawPoint;
	pState->tProxy.drawLine = __xuiTestDrawLine;
	pState->tProxy.drawTriangleFill = __xuiTestDrawTriangleFill;
	pState->tProxy.drawTriangleStroke = __xuiTestDrawTriangleStroke;
	pState->tProxy.drawRectFill = __xuiTestDrawRectFill;
	pState->tProxy.drawRectStroke = __xuiTestDrawRectStroke;
	pState->tProxy.drawCircleFill = __xuiTestDrawCircleFill;
	pState->tProxy.drawCircleStroke = __xuiTestDrawCircleStroke;
	pState->tProxy.drawText = __xuiTestDrawText;
	pState->tProxy.drawTextSpans = __xuiTestDrawTextSpans;
	pState->tProxy.drawClipGet = __xuiTestDrawClipGet;
	pState->tProxy.drawClipSet = __xuiTestDrawClipSet;
	pState->tProxy.drawClipClear = __xuiTestDrawClipClear;
	pState->tProxy.textShape = __xuiTestTextShape;
}

void xuiTestProxyFailSystemFontLoad(xui_test_proxy_state_t* pState,int iError)
{
	if(pState)pState->iFailSystemFontLoad=iError;
}

void xuiTestProxyEnableFrameClock(xui_test_proxy_state_t* pState, double fClockSeconds)
{
	if ( pState == NULL ) return;
	pState->fClockSeconds = fClockSeconds;
	pState->tProxy.clockSeconds = __xuiTestClockSeconds;
	pState->tProxy.requestFrame = __xuiTestRequestFrame;
}

void xuiTestProxySetClockSeconds(xui_test_proxy_state_t* pState, double fClockSeconds)
{
	if ( pState != NULL ) pState->fClockSeconds = fClockSeconds;
}

void xuiTestProxyFailNextSurfaceCreate(xui_test_proxy_state_t* pState, int iError)
{
	if ( pState == NULL ) return;
	pState->iFailNextSurfaceCreate = iError;
}

void xuiTestProxyFailNextDrawEnd(xui_test_proxy_state_t* pState, int iError)
{
	if ( pState == NULL ) return;
	pState->iFailNextDrawEnd = iError;
}

void xuiTestProxySetSurfaceClearUnsupported(xui_test_proxy_state_t* pState, int bUnsupported)
{
	if ( pState == NULL ) return;
	pState->bSurfaceClearUnsupported = bUnsupported ? 1 : 0;
}

int xuiTestProxySetClipboardText(xui_test_proxy_state_t* pState, const char* sText)
{
	if ( pState == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return __xuiTestClipboardSetText(&pState->tProxy, sText);
}

const char* xuiTestProxyGetClipboardText(xui_test_proxy_state_t* pState)
{
	return (pState != NULL) ? pState->sClipboard : "";
}

int xuiTestSurfaceCreate(xui_test_proxy_state_t* pState, xui_surface* ppSurface, int iWidth, int iHeight, uint32_t iFlags)
{
	if ( pState == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return __xuiTestSurfaceCreateRGBA(&pState->tProxy, ppSurface, iWidth, iHeight, NULL, 0, iFlags);
}

void xuiTestSurfaceReset(xui_surface pSurface)
{
	if ( __xuiTestSurfaceValid(pSurface) ) {
		pSurface->iDrawCount = 0;
		pSurface->iRectFillCount = 0;
		memset(pSurface->arrRectFillCountColors, 0, sizeof(pSurface->arrRectFillCountColors));
		memset(pSurface->arrRectFillColorCounts, 0, sizeof(pSurface->arrRectFillColorCounts));
		memset(pSurface->arrRectFillLastOrders, 0, sizeof(pSurface->arrRectFillLastOrders));
		memset(pSurface->arrRectFillLastRects, 0, sizeof(pSurface->arrRectFillLastRects));
		pSurface->iTextDrawCount = 0;
		pSurface->iClearCount = 0;
		memset(&pSurface->tLastRect, 0, sizeof(pSurface->tLastRect));
		memset(&pSurface->tLastSrc, 0, sizeof(pSurface->tLastSrc));
		memset(&pSurface->tLastDst, 0, sizeof(pSurface->tLastDst));
		memset(&pSurface->tLastTextRect, 0, sizeof(pSurface->tLastTextRect));
		memset(pSurface->sLastText, 0, sizeof(pSurface->sLastText));
		pSurface->iLastColor = 0;
		pSurface->iLastTextColor = 0;
		pSurface->iLastFlags = 0;
		pSurface->iLastTextFlags = 0;
	}
}

int xuiTestSurfaceGetDrawCount(xui_surface pSurface)
{
	return __xuiTestSurfaceValid(pSurface) ? pSurface->iDrawCount : 0;
}

int xuiTestSurfaceGetRectFillCount(xui_surface pSurface)
{
	return __xuiTestSurfaceValid(pSurface) ? pSurface->iRectFillCount : 0;
}

int xuiTestSurfaceGetRectFillColorCount(xui_surface pSurface, uint32_t iColor)
{
	int iSlot;

	if ( !__xuiTestSurfaceValid(pSurface) ) return 0;
	for ( iSlot = 0; iSlot < (int)(sizeof(pSurface->arrRectFillCountColors) / sizeof(pSurface->arrRectFillCountColors[0])); iSlot++ ) {
		if ( pSurface->arrRectFillCountColors[iSlot] == iColor ) return pSurface->arrRectFillColorCounts[iSlot];
	}
	for ( iSlot = 0; iSlot < (int)(sizeof(pSurface->arrRectFillCountColors) / sizeof(pSurface->arrRectFillCountColors[0])); iSlot++ ) {
		if ( pSurface->arrRectFillCountColors[iSlot] == 0u ) {
			pSurface->arrRectFillCountColors[iSlot] = iColor;
			pSurface->arrRectFillColorCounts[iSlot] = 0;
			return 0;
		}
	}
	return 0;
}

int xuiTestSurfaceGetLastRectFillOrder(xui_surface pSurface, uint32_t iColor)
{
	int iSlot;
	if ( !__xuiTestSurfaceValid(pSurface) ) return 0;
	for ( iSlot = 0; iSlot < (int)(sizeof(pSurface->arrRectFillCountColors) / sizeof(pSurface->arrRectFillCountColors[0])); iSlot++ ) {
		if ( pSurface->arrRectFillCountColors[iSlot] == iColor )
			return pSurface->arrRectFillLastOrders[iSlot];
	}
	return 0;
}

xui_rect_t xuiTestSurfaceGetLastRectFillColorRect(xui_surface pSurface, uint32_t iColor)
{
	int iSlot;
	if ( __xuiTestSurfaceValid(pSurface) ) {
		for ( iSlot = 0; iSlot < (int)(sizeof(pSurface->arrRectFillCountColors) / sizeof(pSurface->arrRectFillCountColors[0])); iSlot++ ) {
			if ( pSurface->arrRectFillCountColors[iSlot] == iColor ) {
				return pSurface->arrRectFillLastRects[iSlot];
			}
		}
	}
	return (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
}

int xuiTestSurfaceGetTextDrawCount(xui_surface pSurface)
{
	return __xuiTestSurfaceValid(pSurface) ? pSurface->iTextDrawCount : 0;
}

const char* xuiTestSurfaceGetLastText(xui_surface pSurface)
{
	return __xuiTestSurfaceValid(pSurface) ? pSurface->sLastText : NULL;
}

xui_rect_t xuiTestSurfaceGetLastRect(xui_surface pSurface)
{
	xui_rect_t tRect;

	memset(&tRect, 0, sizeof(tRect));
	return __xuiTestSurfaceValid(pSurface) ? pSurface->tLastRect : tRect;
}

xui_rect_t xuiTestSurfaceGetLastSrc(xui_surface pSurface)
{
	xui_rect_t tRect;

	memset(&tRect, 0, sizeof(tRect));
	return __xuiTestSurfaceValid(pSurface) ? pSurface->tLastSrc : tRect;
}

xui_rect_t xuiTestSurfaceGetLastDst(xui_surface pSurface)
{
	xui_rect_t tRect;

	memset(&tRect, 0, sizeof(tRect));
	return __xuiTestSurfaceValid(pSurface) ? pSurface->tLastDst : tRect;
}

xui_rect_t xuiTestSurfaceGetLastTextRect(xui_surface pSurface)
{
	xui_rect_t tRect;

	memset(&tRect, 0, sizeof(tRect));
	return __xuiTestSurfaceValid(pSurface) ? pSurface->tLastTextRect : tRect;
}

uint32_t xuiTestSurfaceGetLastColor(xui_surface pSurface)
{
	return __xuiTestSurfaceValid(pSurface) ? pSurface->iLastColor : 0;
}

uint32_t xuiTestSurfaceGetLastTextColor(xui_surface pSurface)
{
	return __xuiTestSurfaceValid(pSurface) ? pSurface->iLastTextColor : 0;
}

int xuiTestProxyGetMeshDrawCount(xui_test_proxy_state_t* pState)
{
	return (pState != NULL) ? pState->iMeshDrawCount : 0;
}

int xuiTestProxyGetLastMeshVertexCount(xui_test_proxy_state_t* pState)
{
	return (pState != NULL) ? pState->iLastMeshVertexCount : 0;
}

int xuiTestProxyGetLastMeshIndexCount(xui_test_proxy_state_t* pState)
{
	return (pState != NULL) ? pState->iLastMeshIndexCount : 0;
}

int xuiTestProxyGetPathDrawCount(xui_test_proxy_state_t* pState)
{
	return (pState != NULL) ? pState->iPathDrawCount : 0;
}

int xuiTestProxyGetSvgPathDrawCount(xui_test_proxy_state_t* pState)
{
	return (pState != NULL) ? pState->iSvgPathDrawCount : 0;
}

int xuiTestProxyGetLastPathCommandCount(xui_test_proxy_state_t* pState)
{
	return (pState != NULL) ? pState->iLastPathCommandCount : 0;
}

void xuiTestProxyGetLastPoint(xui_test_proxy_state_t* pState, float* pX, float* pY)
{
	if ( pX != NULL ) *pX = (pState != NULL) ? pState->fLastPointX : 0.0f;
	if ( pY != NULL ) *pY = (pState != NULL) ? pState->fLastPointY : 0.0f;
}

int xuiTestProxyGetSurfaceLoadCount(xui_test_proxy_state_t* pState)
{
	return (pState != NULL) ? pState->iSurfaceLoadCount : 0;
}

int xuiTestProxyGetSvgSurfaceLoadCount(xui_test_proxy_state_t* pState)
{
	return (pState != NULL) ? pState->iSvgSurfaceLoadCount : 0;
}

int xuiTestProxyGetSurfaceDestroyCount(xui_test_proxy_state_t* pState)
{
	return (pState != NULL) ? pState->iSurfaceDestroyCount : 0;
}

void xuiTestProxyResetTextCounters(xui_test_proxy_state_t* pState)
{
	if ( pState == NULL ) return;
	pState->iTextMeasureCount = 0;
	pState->iTextShapeCount = 0;
	pState->iTextShapeBytes = 0;
	pState->iLastTextShapeFlags = 0;
	pState->iLastTextDrawItemFlags = 0;
	pState->iLastTextDrawSize = -1;
	pState->iTextShapeRangeDrawCount = 0;
}

void xuiTestProxyEnableRetainedText(xui_test_proxy_state_t* pState)
{
	if ( pState == NULL ) return;
	pState->bRetainedText = 1;
	pState->tProxy.drawTextShapeRange = __xuiTestDrawTextShapeRange;
	pState->tProxy.drawTextShapeRangeSpans = __xuiTestDrawTextShapeRangeSpans;
}

int xuiTestProxyGetTextMeasureCount(xui_test_proxy_state_t* pState)
{
	return (pState != NULL) ? pState->iTextMeasureCount : 0;
}

int xuiTestProxyGetTextShapeCount(xui_test_proxy_state_t* pState)
{
	return (pState != NULL) ? pState->iTextShapeCount : 0;
}

size_t xuiTestProxyGetTextShapeBytes(xui_test_proxy_state_t* pState)
{
	return (pState != NULL) ? pState->iTextShapeBytes : 0u;
}

int xuiTestProxyGetTextShapeRangeDrawCount(xui_test_proxy_state_t* pState)
{
	return (pState != NULL) ? pState->iTextShapeRangeDrawCount : 0;
}
