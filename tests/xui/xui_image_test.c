#include "xui_test_recorder.h"
#include "xui.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_image_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

#define XUI_TEST_SURFACE_MAGIC 0x49535552u
#define XUI_TEST_DRAW_MAGIC 0x49445257u

struct xui_surface_t {
	xui_owned_resource_t owned;
	uint32_t iMagic;
	xui_surface_desc_t tDesc;
	uint32_t iGeneration;
	int iDrawCount;
	xui_surface pLastSurface;
	xui_rect_t tLastSrc;
	xui_rect_t tLastDst;
	uint32_t iLastColor;
	uint32_t iLastFlags;
};

static int g_iSurfaceDrops;
static int finishSurface(xui_resource_group group, void* data)
{
	(void)group;
	(void)data;
	++g_iSurfaceDrops;
	return XUI_OK;
}

static int finishResource(xui_resource_group group, void* data)
{
	(void)group;
	(void)data;
	return XUI_OK;
}


struct xui_draw_context_t {
	xui_owned_draw_t owned;
	uint32_t iMagic;
	xui_surface pTarget;
};

typedef struct xui_image_test_state_t {
	xui_test_hooks_t hooks;
} xui_image_test_state_t;



static int __xuiImageTestSurfaceValid(xui_surface pSurface)
{
	return (pSurface != NULL) && (pSurface->iMagic == XUI_TEST_SURFACE_MAGIC);
}

static int __xuiImageTestDrawValid(xui_draw_context pDraw)
{
	return (pDraw != NULL) && (pDraw->iMagic == XUI_TEST_DRAW_MAGIC) && __xuiImageTestSurfaceValid(pDraw->pTarget);
}

static int __xuiImageTestClipboardSetText(xui_test_hooks hooks, const char* sText)
{
	(void)hooks;
	(void)sText;
	return XUI_OK;
}

static int __xuiImageTestClipboardGetText(xui_test_hooks hooks, char* sText, int iCapacity)
{
	(void)hooks;
	if ( (sText != NULL) && (iCapacity > 0) ) {
		sText[0] = '\0';
	}
	return 0;
}

static int __xuiImageTestImeGetEnabled(xui_test_hooks hooks)
{
	(void)hooks;
	return 0;
}

static int __xuiImageTestImeSetEnabled(xui_test_hooks hooks, int bEnabled)
{
	(void)hooks;
	(void)bEnabled;
	return XUI_OK;
}

static int __xuiImageTestImeSetCandidateRect(xui_test_hooks hooks, xui_rect_t tRect)
{
	(void)hooks;
	(void)tRect;
	return XUI_OK;
}

static int __xuiImageTestSurfaceCreate(xui_test_hooks hooks, xui_surface* ppSurface, const xui_surface_desc_t* pDesc)
{
	xui_surface pSurface;

	(void)hooks;
	if ( (ppSurface == NULL) || (pDesc == NULL) || (pDesc->iWidth <= 0) || (pDesc->iHeight <= 0) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*ppSurface = NULL;
	void* payload = NULL;
	int status = xuiSurfaceCreateOwned(hooks->group, sizeof(*pSurface) - sizeof(pSurface->owned),
		finishSurface, &pSurface, &payload);
	if ( status != XUI_OK ) return status;
	if ( pSurface == NULL ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	pSurface->iMagic = XUI_TEST_SURFACE_MAGIC;
	pSurface->tDesc = *pDesc;
	pSurface->iGeneration = 1;
	*ppSurface = pSurface;
	return XUI_OK;
}

static int __xuiImageTestSurfaceCreateRGBA(xui_test_hooks hooks, xui_surface* ppSurface, int iWidth, int iHeight, const void* pPixels, int iStride, uint32_t iFlags)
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
	return __xuiImageTestSurfaceCreate(hooks, ppSurface, &tDesc);
}

static int __xuiImageTestSurfaceLoadFile(xui_test_hooks hooks, xui_surface* ppSurface, const char* sPath, uint32_t iFlags)
{
	(void)sPath;
	return __xuiImageTestSurfaceCreateRGBA(hooks, ppSurface, 8, 8, NULL, 0, iFlags);
}

static int __xuiImageTestSurfaceLoadMemory(xui_test_hooks hooks, xui_surface* ppSurface, const void* pData, int iSize, uint32_t iFlags)
{
	(void)pData;
	(void)iSize;
	return __xuiImageTestSurfaceCreateRGBA(hooks, ppSurface, 8, 8, NULL, 0, iFlags);
}

static int __xuiImageTestSurfaceUpdateRGBA(xui_test_hooks hooks, xui_surface pSurface, xui_rect_i_t tRect, const void* pPixels, int iStride)
{
	(void)hooks;
	(void)tRect;
	(void)pPixels;
	(void)iStride;
	if ( !__xuiImageTestSurfaceValid(pSurface) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSurface->iGeneration++;
	return XUI_OK;
}

static int __xuiImageTestSurfaceReadRGBA(xui_test_hooks hooks, xui_surface pSurface, void* pPixels, int iStride)
{
	(void)hooks;
	(void)pPixels;
	(void)iStride;
	return __xuiImageTestSurfaceValid(pSurface) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiImageTestSurfaceGetDesc(xui_test_hooks hooks, xui_surface pSurface, xui_surface_desc_t* pDesc)
{
	(void)hooks;
	if ( !__xuiImageTestSurfaceValid(pSurface) || (pDesc == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*pDesc = pSurface->tDesc;
	return XUI_OK;
}

static int __xuiImageTestSurfaceDraw(xui_test_hooks hooks, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags)
{
	(void)hooks;
	(void)tSrc;
	if ( !__xuiImageTestSurfaceValid(pSurface) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSurface->iDrawCount++;
	pSurface->tLastDst = tDst;
	pSurface->iLastColor = iColor;
	pSurface->iLastFlags = iFlags;
	return XUI_OK;
}

static int __xuiImageTestSurfaceClear(xui_test_hooks hooks, xui_surface pTarget, uint32_t iColor)
{
	(void)hooks;
	(void)iColor;
	return __xuiImageTestSurfaceValid(pTarget) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiImageTestSurfaceClearRect(xui_test_hooks hooks, xui_surface pTarget, xui_rect_t tRect, uint32_t iColor)
{
	(void)tRect;
	return __xuiImageTestSurfaceClear(hooks, pTarget, iColor);
}

static int __xuiImageTestSurfaceGetGeneration(xui_test_hooks hooks, xui_surface pSurface, uint32_t* pGeneration)
{
	(void)hooks;
	if ( !__xuiImageTestSurfaceValid(pSurface) || (pGeneration == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*pGeneration = pSurface->iGeneration;
	return XUI_OK;
}

static void __xuiImageTestSurfaceDestroy(xui_test_hooks hooks, xui_surface pSurface)
{
	(void)hooks;
	if ( __xuiImageTestSurfaceValid(pSurface) ) {
		xuiSurfaceReleaseChecked(pSurface);
	}
}

static int __xuiImageTestDrawBegin(xui_test_hooks hooks, xui_draw_context* ppDraw, xui_surface pTarget)
{
	xui_draw_context pDraw;

	(void)hooks;
	if ( (ppDraw == NULL) || !__xuiImageTestSurfaceValid(pTarget) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*ppDraw = NULL;
	void* payload = NULL;
	int status = xuiDrawCreateOwnedEx(hooks->group, pTarget, sizeof(*pDraw) - sizeof(pDraw->owned),
		finishResource, NULL, &pDraw, &payload);
	if ( status != XUI_OK ) return status;
	if ( pDraw == NULL ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	pDraw->iMagic = XUI_TEST_DRAW_MAGIC;
	pDraw->pTarget = pTarget;
	*ppDraw = pDraw;
	return XUI_OK;
}

static int __xuiImageTestDrawEnd(xui_test_hooks hooks, xui_draw_context pDraw)
{
	(void)hooks;
	if ( !__xuiImageTestDrawValid(pDraw) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pDraw->iMagic = 0;
	xuiDrawReleaseChecked(pDraw);
	return XUI_OK;
}

static int __xuiImageTestDrawClearRect(xui_test_hooks hooks, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	(void)hooks;
	(void)tRect;
	(void)iColor;
	return __xuiImageTestDrawValid(pDraw) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiImageTestDrawSurface(xui_test_hooks hooks, xui_draw_context pDraw, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags)
{
	(void)hooks;
	if ( !__xuiImageTestDrawValid(pDraw) || !__xuiImageTestSurfaceValid(pSurface) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pDraw->pTarget->iDrawCount++;
	pDraw->pTarget->pLastSurface = pSurface;
	pDraw->pTarget->tLastSrc = tSrc;
	pDraw->pTarget->tLastDst = tDst;
	pDraw->pTarget->iLastColor = iColor;
	pDraw->pTarget->iLastFlags = iFlags;
	return XUI_OK;
}

static int __xuiImageTestDrawSurfaceQuad(xui_test_hooks hooks, xui_draw_context pDraw, xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags)
{
	(void)hooks;
	(void)pVertices;
	(void)iFlags;
	return (__xuiImageTestDrawValid(pDraw) && __xuiImageTestSurfaceValid(pSurface)) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiImageTestDrawPath(xui_test_hooks hooks, xui_draw_context pDraw, const xui_path_command_t* pCommands, int iCommandCount, const xui_path_style_t* pStyle, float fTolerance)
{
	(void)hooks;
	if ( !__xuiImageTestDrawValid(pDraw) || (pCommands == NULL) ||
	     (iCommandCount <= 0) || (pStyle == NULL) ||
	     (pStyle->iSize < sizeof(*pStyle)) || (fTolerance <= 0.0f) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return XUI_OK;
}

static int __xuiImageTestDrawSvgPath(xui_test_hooks hooks, xui_draw_context pDraw, const char* sPath, xui_rect_t tViewBox, xui_rect_t tTarget, const xui_path_style_t* pStyle, float fTolerance)
{
	(void)hooks;
	if ( !__xuiImageTestDrawValid(pDraw) || (sPath == NULL) || (sPath[0] == '\0') ||
	     (tViewBox.fW <= 0.0f) || (tViewBox.fH <= 0.0f) ||
	     (tTarget.fW <= 0.0f) || (tTarget.fH <= 0.0f) ||
	     (pStyle == NULL) || (pStyle->iSize < sizeof(*pStyle)) ||
	     (fTolerance <= 0.0f) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return XUI_OK;
}

static int __xuiImageTestDrawPoint(xui_test_hooks hooks, xui_draw_context pDraw, float fX, float fY, float fSize, uint32_t iColor)
{
	(void)hooks;
	(void)fX;
	(void)fY;
	(void)fSize;
	(void)iColor;
	return __xuiImageTestDrawValid(pDraw) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiImageTestDrawLine(xui_test_hooks hooks, xui_draw_context pDraw, float fX0, float fY0, float fX1, float fY1, float fWidth, uint32_t iColor)
{
	(void)fX0;
	(void)fY0;
	(void)fX1;
	(void)fY1;
	(void)fWidth;
	return __xuiImageTestDrawPoint(hooks, pDraw, 0.0f, 0.0f, 1.0f, iColor);
}

static int __xuiImageTestDrawTriangleFill(xui_test_hooks hooks, xui_draw_context pDraw, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, uint32_t iColor)
{
	(void)tA;
	(void)tB;
	(void)tC;
	return __xuiImageTestDrawPoint(hooks, pDraw, 0.0f, 0.0f, 1.0f, iColor);
}

static int __xuiImageTestDrawTriangleStroke(xui_test_hooks hooks, xui_draw_context pDraw, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, float fWidth, uint32_t iColor)
{
	(void)fWidth;
	return __xuiImageTestDrawTriangleFill(hooks, pDraw, tA, tB, tC, iColor);
}

static int __xuiImageTestDrawRectFill(xui_test_hooks hooks, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	(void)tRect;
	return __xuiImageTestDrawPoint(hooks, pDraw, 0.0f, 0.0f, 1.0f, iColor);
}

static int __xuiImageTestDrawRectStroke(xui_test_hooks hooks, xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	(void)fWidth;
	return __xuiImageTestDrawRectFill(hooks, pDraw, tRect, iColor);
}

static int __xuiImageTestDrawCircleFill(xui_test_hooks hooks, xui_draw_context pDraw, float fX, float fY, float fRadius, uint32_t iColor)
{
	(void)fRadius;
	return __xuiImageTestDrawPoint(hooks, pDraw, fX, fY, 1.0f, iColor);
}

static int __xuiImageTestDrawCircleStroke(xui_test_hooks hooks, xui_draw_context pDraw, float fX, float fY, float fRadius, float fWidth, uint32_t iColor)
{
	(void)fWidth;
	return __xuiImageTestDrawCircleFill(hooks, pDraw, fX, fY, fRadius, iColor);
}



static int __xuiImageTestDrawText(xui_test_hooks hooks, xui_draw_context pDraw, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags)
{
    xui_font pFont = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->pFont : NULL;
    const char* sText = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->sText : NULL;

	(void)hooks;
	(void)pFont;
	(void)sText;
	(void)tRect;
	(void)iColor;
	(void)iFlags;
	return __xuiImageTestDrawValid(pDraw) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiImageTestSurfaceDrawTo(xui_test_hooks hooks, xui_surface pTarget, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags)
{
	(void)hooks;
	(void)tSrc;
	if ( !__xuiImageTestSurfaceValid(pTarget) || !__xuiImageTestSurfaceValid(pSurface) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pTarget->iDrawCount++;
	pTarget->pLastSurface = pSurface;
	pTarget->tLastDst = tDst;
	pTarget->iLastColor = iColor;
	pTarget->iLastFlags = iFlags;
	return XUI_OK;
}

static int __xuiImageTestSurfaceDrawQuad(xui_test_hooks hooks, xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags)
{
	(void)hooks;
	(void)pVertices;
	(void)iFlags;
	return __xuiImageTestSurfaceValid(pSurface) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiImageTestSurfaceDrawQuadTo(xui_test_hooks hooks, xui_surface pTarget, xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags)
{
	(void)hooks;
	(void)pVertices;
	(void)iFlags;
	return (__xuiImageTestSurfaceValid(pTarget) && __xuiImageTestSurfaceValid(pSurface)) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiImageTestSurfaceGetSampler(xui_test_hooks hooks, xui_surface pSurface, xui_surface_sampler_t* pSampler)
{
	(void)hooks;
	if ( !__xuiImageTestSurfaceValid(pSurface) || (pSampler == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSampler->iMinFilter = XUI_SURFACE_FILTER_NEAREST;
	pSampler->iMagFilter = XUI_SURFACE_FILTER_NEAREST;
	pSampler->iWrapS = XUI_SURFACE_WRAP_CLAMP;
	pSampler->iWrapT = XUI_SURFACE_WRAP_CLAMP;
	return XUI_OK;
}

static int __xuiImageTestSurfaceSetSampler(xui_test_hooks hooks, xui_surface pSurface, const xui_surface_sampler_t* pSampler)
{
	(void)hooks;
	(void)pSampler;
	return __xuiImageTestSurfaceValid(pSurface) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiImageTestShapePoint(xui_test_hooks hooks, xui_surface pTarget, float fX, float fY, float fSize, uint32_t iColor)
{
	(void)hooks;
	(void)fX;
	(void)fY;
	(void)fSize;
	(void)iColor;
	return __xuiImageTestSurfaceValid(pTarget) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiImageTestShapeLine(xui_test_hooks hooks, xui_surface pTarget, float fX0, float fY0, float fX1, float fY1, float fWidth, uint32_t iColor)
{
	(void)fX0;
	(void)fY0;
	(void)fX1;
	(void)fY1;
	(void)fWidth;
	return __xuiImageTestShapePoint(hooks, pTarget, 0.0f, 0.0f, 1.0f, iColor);
}

static int __xuiImageTestShapeTriangleFill(xui_test_hooks hooks, xui_surface pTarget, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, uint32_t iColor)
{
	(void)tA;
	(void)tB;
	(void)tC;
	return __xuiImageTestShapePoint(hooks, pTarget, 0.0f, 0.0f, 1.0f, iColor);
}

static int __xuiImageTestShapeTriangleStroke(xui_test_hooks hooks, xui_surface pTarget, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, float fWidth, uint32_t iColor)
{
	(void)fWidth;
	return __xuiImageTestShapeTriangleFill(hooks, pTarget, tA, tB, tC, iColor);
}

static int __xuiImageTestShapeRectFill(xui_test_hooks hooks, xui_surface pTarget, xui_rect_t tRect, uint32_t iColor)
{
	(void)tRect;
	return __xuiImageTestShapePoint(hooks, pTarget, 0.0f, 0.0f, 1.0f, iColor);
}

static int __xuiImageTestShapeRectStroke(xui_test_hooks hooks, xui_surface pTarget, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	(void)fWidth;
	return __xuiImageTestShapeRectFill(hooks, pTarget, tRect, iColor);
}

static int __xuiImageTestShapeCircleFill(xui_test_hooks hooks, xui_surface pTarget, float fX, float fY, float fRadius, uint32_t iColor)
{
	(void)fRadius;
	return __xuiImageTestShapePoint(hooks, pTarget, fX, fY, 1.0f, iColor);
}

static int __xuiImageTestShapeCircleStroke(xui_test_hooks hooks, xui_surface pTarget, float fX, float fY, float fRadius, float fWidth, uint32_t iColor)
{
	(void)fWidth;
	return __xuiImageTestShapeCircleFill(hooks, pTarget, fX, fY, fRadius, iColor);
}



static int __xuiImageTestFontLoadFile(xui_test_hooks hooks, xui_font* ppFont, const char* sPath, float fSize, uint32_t iFlags)
{
	(void)hooks;
	(void)ppFont;
	(void)sPath;
	(void)fSize;
	(void)iFlags;
	return XUI_ERROR_UNSUPPORTED;
}

static int __xuiImageTestFontLoadMemory(xui_test_hooks hooks, xui_font* ppFont, const void* pData, int iSize, float fSize, uint32_t iFlags)
{
	(void)hooks;
	(void)ppFont;
	(void)pData;
	(void)iSize;
	(void)fSize;
	(void)iFlags;
	return XUI_ERROR_UNSUPPORTED;
}

static int __xuiImageTestFontGetMetrics(xui_test_hooks hooks, xui_font pFont, xui_font_metrics_t* pMetrics)
{
	(void)hooks;
	(void)pFont;
	if ( pMetrics == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	memset(pMetrics, 0, sizeof(*pMetrics));
	return XUI_OK;
}

static void __xuiImageTestFontDestroy(xui_test_hooks hooks, xui_font pFont)
{
	(void)hooks;
	(void)pFont;
}

static int __xuiImageTestTextMeasure(xui_test_hooks hooks, const xui_text_item_t* pTextItem, xui_vec2_t* pSize)
{
    xui_font pFont = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->pFont : NULL;
    const char* sText = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->sText : NULL;

	(void)hooks;
	(void)pFont;
	(void)sText;
	if ( pSize == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSize->fX = 0.0f;
	pSize->fY = 0.0f;
	return XUI_OK;
}

static int __xuiImageTestTextDraw(xui_test_hooks hooks, xui_surface pTarget, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags)
{
    xui_font pFont = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->pFont : NULL;
    const char* sText = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->sText : NULL;

	(void)hooks;
	(void)pFont;
	(void)sText;
	(void)tRect;
	(void)iColor;
	(void)iFlags;
	return __xuiImageTestSurfaceValid(pTarget) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiImageTestZstdDecompress(xui_test_hooks hooks, void* pOutput, int iOutputCapacity, const void* pInput, int iInputSize, int* pOutputSize)
{
	(void)hooks;
	(void)pInput;
	(void)iInputSize;
	if ( (pOutput == NULL) || (iOutputCapacity <= 0) || (pOutputSize == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(pOutput, 0, (size_t)iOutputCapacity);
	*pOutputSize = iOutputCapacity;
	return XUI_OK;
}

static void __xuiImageTestInitHooks(xui_image_test_state_t* pState)
{
	memset(pState, 0, sizeof(*pState));


	pState->hooks.pUser = pState;

	pState->hooks.clipboardSetText = __xuiImageTestClipboardSetText;
	pState->hooks.clipboardGetText = __xuiImageTestClipboardGetText;
	pState->hooks.imeGetEnabled = __xuiImageTestImeGetEnabled;
	pState->hooks.imeSetEnabled = __xuiImageTestImeSetEnabled;
	pState->hooks.imeSetCandidateRect = __xuiImageTestImeSetCandidateRect;
	pState->hooks.surfaceCreate = __xuiImageTestSurfaceCreate;
	pState->hooks.surfaceCreateRGBA = __xuiImageTestSurfaceCreateRGBA;
	pState->hooks.zstdDecompress = __xuiImageTestZstdDecompress;
	pState->hooks.surfaceLoadFile = __xuiImageTestSurfaceLoadFile;
	pState->hooks.surfaceLoadMemory = __xuiImageTestSurfaceLoadMemory;
	pState->hooks.surfaceUpdateRGBA = __xuiImageTestSurfaceUpdateRGBA;
	pState->hooks.surfaceReadRGBA = __xuiImageTestSurfaceReadRGBA;
	pState->hooks.surfaceGetDesc = __xuiImageTestSurfaceGetDesc;
	pState->hooks.surfaceDraw = __xuiImageTestSurfaceDraw;
	pState->hooks.surfaceClear = __xuiImageTestSurfaceClear;
	pState->hooks.surfaceClearRect = __xuiImageTestSurfaceClearRect;
	pState->hooks.surfaceDrawTo = __xuiImageTestSurfaceDrawTo;
	pState->hooks.surfaceDrawQuad = __xuiImageTestSurfaceDrawQuad;
	pState->hooks.surfaceDrawQuadTo = __xuiImageTestSurfaceDrawQuadTo;
	pState->hooks.surfaceGetSampler = __xuiImageTestSurfaceGetSampler;
	pState->hooks.surfaceSetSampler = __xuiImageTestSurfaceSetSampler;
	pState->hooks.surfaceGetGeneration = __xuiImageTestSurfaceGetGeneration;
	pState->hooks.surfaceDestroy = __xuiImageTestSurfaceDestroy;
	pState->hooks.shapePoint = __xuiImageTestShapePoint;
	pState->hooks.shapeLine = __xuiImageTestShapeLine;
	pState->hooks.shapeTriangleFill = __xuiImageTestShapeTriangleFill;
	pState->hooks.shapeTriangleStroke = __xuiImageTestShapeTriangleStroke;
	pState->hooks.shapeRectFill = __xuiImageTestShapeRectFill;
	pState->hooks.shapeRectStroke = __xuiImageTestShapeRectStroke;
	pState->hooks.shapeCircleFill = __xuiImageTestShapeCircleFill;
	pState->hooks.shapeCircleStroke = __xuiImageTestShapeCircleStroke;
	pState->hooks.fontLoadFile = __xuiImageTestFontLoadFile;
	pState->hooks.fontLoadMemory = __xuiImageTestFontLoadMemory;
	pState->hooks.fontGetMetrics = __xuiImageTestFontGetMetrics;
	pState->hooks.fontDestroy = __xuiImageTestFontDestroy;
	pState->hooks.textMeasure = __xuiImageTestTextMeasure;
	pState->hooks.textDraw = __xuiImageTestTextDraw;
	pState->hooks.drawBegin = __xuiImageTestDrawBegin;
	pState->hooks.drawEnd = __xuiImageTestDrawEnd;
	pState->hooks.drawClearRect = __xuiImageTestDrawClearRect;
	pState->hooks.drawSurface = __xuiImageTestDrawSurface;
	pState->hooks.drawSurfaceQuad = __xuiImageTestDrawSurfaceQuad;
	pState->hooks.drawPath = __xuiImageTestDrawPath;
	pState->hooks.drawSvgPath = __xuiImageTestDrawSvgPath;
	pState->hooks.drawPoint = __xuiImageTestDrawPoint;
	pState->hooks.drawLine = __xuiImageTestDrawLine;
	pState->hooks.drawTriangleFill = __xuiImageTestDrawTriangleFill;
	pState->hooks.drawTriangleStroke = __xuiImageTestDrawTriangleStroke;
	pState->hooks.drawRectFill = __xuiImageTestDrawRectFill;
	pState->hooks.drawRectStroke = __xuiImageTestDrawRectStroke;
	pState->hooks.drawCircleFill = __xuiImageTestDrawCircleFill;
	pState->hooks.drawCircleStroke = __xuiImageTestDrawCircleStroke;
	pState->hooks.drawText = __xuiImageTestDrawText;
}

static int __xuiImageRectEq(xui_rect_t tRect, float fX, float fY, float fW, float fH)
{
	return (tRect.fX == fX) && (tRect.fY == fY) && (tRect.fW == fW) && (tRect.fH == fH);
}

int main(void)
{
	xui_image_test_state_t tState;
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pImage;
	xui_widget pTopLeft;
	xui_widget pInvalid;
	xui_surface pSource;
	xui_surface pTarget = NULL;
	xui_surface pCache;
	xui_surface pTopLeftCache;
	xui_image_desc_t tDesc;
	xui_accessible_node_t tAccessible;
	xui_vec2_t tMeasured;
	xui_rect_t tRect;
	int iFailed;
	int iRet;
	int iAlignX;
	int iAlignY;

	pContext = NULL;
	pRoot = NULL;
	pImage = NULL;
	pTopLeft = NULL;
	pInvalid = NULL;
	pSource = NULL;
	pCache = NULL;
	pTopLeftCache = NULL;
	iFailed = 0;
	__xuiImageTestInitHooks(&tState);

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "context create");
	iRet = xuiTestRecord(pContext, &tState.hooks);
	XUI_TEST_CHECK(iRet == XUI_OK, "recorder setup");
	iRet = xuiInputViewport(pContext, 240.0f, 160.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport");

	iRet = tState.hooks.surfaceCreateRGBA(&tState.hooks, &pSource, 64, 32, NULL, 0, XUI_SURFACE_ALPHA_PREMULTIPLIED);
	XUI_TEST_CHECK(iRet == XUI_OK && pSource != NULL, "source create");

	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK && pRoot != NULL, "root create");
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "root set");
	iRet = xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 240.0f, 160.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "root rect");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.iMode = 99;
	pInvalid = pRoot;
	iRet = xuiImageCreate(pContext, &pInvalid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL,
		"invalid image descriptor clears output");
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.iMode = XUI_IMAGE_NATURAL;
	tDesc.iAlignX = XUI_ALIGN_CENTER;
	tDesc.iAlignY = XUI_ALIGN_CENTER;
	tDesc.tSrc.fX = (int)XUI_LAYOUT_UNBOUNDED + 1024;
	pInvalid = pRoot;
	iRet = xuiImageCreate(pContext, &pInvalid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL,
		"out-of-range source descriptor clears output");
	tDesc.tSrc.fX = 0;
	tDesc.tDst.fW = (int)XUI_LAYOUT_UNBOUNDED + 1024;
	pInvalid = pRoot;
	iRet = xuiImageCreate(pContext, &pInvalid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL,
		"out-of-range destination descriptor clears output");
	tDesc.tDst.fW = 0;
	tDesc.tSrc.fH = 12;
	pInvalid = pRoot;
	iRet = xuiImageCreate(pContext, &pInvalid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalid == NULL,
		"mismatched source dimensions clear output");
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pSurface = pSource;
	tDesc.iColor = XUI_COLOR_RGBA(255, 255, 255, 255);
	tDesc.iAlignX = XUI_ALIGN_CENTER;
	tDesc.iAlignY = XUI_ALIGN_CENTER;
	iRet = xuiImageCreate(pContext, &pImage, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pImage != NULL, "image create");
	iRet = xuiWidgetSetRect(pImage, (xui_rect_t){20.0f, 20.0f, 100.0f, 80.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "image rect");
	iRet = xuiWidgetAddChild(pRoot, pImage);
	XUI_TEST_CHECK(iRet == XUI_OK, "image add");
	iRet = xuiWidgetSetAccessibleName(pImage, "Preview image");
	XUI_TEST_CHECK(iRet == XUI_OK, "image accessible name");
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNodeCount(pImage) == 1,
		"image exposes one accessibility node");
	iRet = xuiWidgetGetAccessibleNode(pImage, 0, &tAccessible);
	XUI_TEST_CHECK(iRet == XUI_OK && tAccessible.iRole == XUI_ACCESSIBLE_ROLE_IMAGE &&
		tAccessible.sName != NULL && strcmp(tAccessible.sName, "Preview image") == 0,
		"image accessibility role and name");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pSurface = pSource;
	tDesc.iColor = XUI_COLOR_RGBA(255, 255, 255, 255);
	tDesc.iAlignX = XUI_ALIGN_START;
	tDesc.iAlignY = XUI_ALIGN_START;
	iRet = xuiImageCreate(pContext, &pTopLeft, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pTopLeft != NULL, "top-left image create");
	iRet = xuiWidgetSetRect(pTopLeft, (xui_rect_t){130.0f, 20.0f, 80.0f, 60.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "top-left image rect");
	iRet = xuiWidgetAddChild(pRoot, pTopLeft);
	XUI_TEST_CHECK(iRet == XUI_OK, "top-left image add");
	iRet = xuiImageGetAlign(pTopLeft, &iAlignX, &iAlignY);
	XUI_TEST_CHECK(iRet == XUI_OK && iAlignX == XUI_ALIGN_START && iAlignY == XUI_ALIGN_START, "desc start align get");

	iRet = xuiWidgetMeasureContent(pImage, (xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 64.0f && tMeasured.fY == 32.0f, "natural measure");
	iRet = xuiWidgetMeasureContent(pImage, (xui_vec2_t){30.0f, 20.0f}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 30.0f && tMeasured.fY == 20.0f,
		"finite constraint clamps natural measure");
	iRet = xuiWidgetMeasureContent(pImage, (xui_vec2_t){0.0f, 0.0f}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 0.0f && tMeasured.fY == 0.0f,
		"zero constraint clamps natural measure");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render prepare natural");
	pCache = xuiWidgetGetCacheSurface(pImage, xuiWidgetGetStateId(pImage));
	XUI_TEST_CHECK(pCache != NULL && pCache->iDrawCount > 0, "cache surface natural");
	XUI_TEST_CHECK(__xuiImageRectEq(pCache->tLastSrc, 0.0f, 0.0f, 64.0f, 32.0f), "natural src");
	XUI_TEST_CHECK(__xuiImageRectEq(pCache->tLastDst, 18.0f, 24.0f, 64.0f, 32.0f), "natural dst center");
	pTopLeftCache = xuiWidgetGetCacheSurface(pTopLeft, xuiWidgetGetStateId(pTopLeft));
	XUI_TEST_CHECK(pTopLeftCache != NULL && pTopLeftCache->iDrawCount > 0, "cache surface top-left");
	XUI_TEST_CHECK(__xuiImageRectEq(pTopLeftCache->tLastDst, 0.0f, 0.0f, 64.0f, 32.0f), "desc start dst");
	{
		int iDrawCount = pCache->iDrawCount;
		iRet = tState.hooks.surfaceUpdateRGBA(&tState.hooks, pSource,
			(xui_rect_i_t){0, 0, 1, 1}, NULL, 0);
		XUI_TEST_CHECK(iRet == XUI_OK, "source surface update");
		iRet = xuiUpdate(pContext, 0.016f);
		XUI_TEST_CHECK(iRet == XUI_OK, "update after source surface update");
		XUI_TEST_CHECK((xuiWidgetGetDirtyFlags(pImage) & XUI_WIDGET_DIRTY_LAYOUT) == 0u,
			"pixel-only source change does not invalidate layout");
		iRet = xuiRenderPrepare(pContext);
		XUI_TEST_CHECK(iRet == XUI_OK, "render prepare after source surface update");
		XUI_TEST_CHECK(pCache->iDrawCount > iDrawCount, "source generation invalidates image cache");
		iDrawCount = pCache->iDrawCount;
		XUI_TEST_CHECK(xuiUpdate(pContext, 0.016f) == XUI_OK && xuiRenderPrepare(pContext) == XUI_OK &&
			xuiWidgetGetCacheSurface(pImage, xuiWidgetGetStateId(pImage)) == pCache &&
			pCache->iDrawCount == iDrawCount, "unchanged generation reuses the cache without drawing");
	}
	{
		xui_widget pHost = NULL;
		xui_widget pAuto = NULL;
		const xui_vec2_t tUnbounded = {XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED};
		XUI_TEST_CHECK(xuiWidgetCreate(pContext, &pHost) == XUI_OK &&
			xuiWidgetAddChild(pRoot, pHost) == XUI_OK &&
			xuiWidgetSetRect(pHost, (xui_rect_t){0, 110, 120, 50}) == XUI_OK &&
			xuiWidgetSetLayoutType(pHost, XUI_LAYOUT_OVERLAY) == XUI_OK &&
			xuiImageCreate(pContext, &pAuto, &tDesc) == XUI_OK &&
			xuiWidgetAddChild(pHost, pAuto) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
			__xuiImageRectEq(xuiWidgetGetRect(pAuto), 0, 0, 64, 32), "content-sized natural image before resize");
		pSource->tDesc.iWidth = 48;
		pSource->tDesc.iHeight = 24;
		++pSource->iGeneration;
		XUI_TEST_CHECK(xuiUpdate(pContext, 0.016f) == XUI_OK &&
			xuiWidgetMeasureContent(pAuto, tUnbounded, &tMeasured) == XUI_OK &&
			tMeasured.fX == 48 && tMeasured.fY == 24 && xuiLayout(pContext) == XUI_OK &&
			__xuiImageRectEq(xuiWidgetGetRect(pAuto), 0, 0, 48, 24), "surface resize refreshes content-sized layout");
		XUI_TEST_CHECK(xuiRenderPrepare(pContext) == XUI_OK &&
			__xuiImageRectEq(pCache->tLastSrc, 0, 0, 48, 24), "surface resize refreshes the sampled rectangle");
		pSource->tDesc.iWidth = 64;
		pSource->tDesc.iHeight = 32;
		++pSource->iGeneration;
		XUI_TEST_CHECK(xuiUpdate(pContext, 0.016f) == XUI_OK, "restore the source dimensions");
		XUI_TEST_CHECK(xuiWidgetDestroyChecked(pHost) == XUI_OK, "destroy content-sized image fixture");
	}

	iRet = xuiImageSetSourceRect(pImage, 8.0f, 4.0f, 32.0f, 20.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "source rect");
	iRet = xuiWidgetMeasureContent(pImage, (xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 24.0f && tMeasured.fY == 16.0f, "source measure");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render prepare source");
	XUI_TEST_CHECK(__xuiImageRectEq(pCache->tLastSrc, 8.0f, 4.0f, 24.0f, 16.0f), "source src");
	XUI_TEST_CHECK(__xuiImageRectEq(pCache->tLastDst, 38.0f, 32.0f, 24.0f, 16.0f), "source dst");
	pSource->tDesc.iWidth = 48;
	++pSource->iGeneration;
	XUI_TEST_CHECK(xuiUpdate(pContext, 0.016f) == XUI_OK &&
		(xuiWidgetGetDirtyFlags(pImage) & XUI_WIDGET_DIRTY_LAYOUT) == 0u &&
		xuiWidgetMeasureContent(pImage, (xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tMeasured) == XUI_OK &&
		tMeasured.fX == 24 && tMeasured.fY == 16, "surface resize does not remeasure an explicit crop");
	pSource->tDesc.iWidth = 64;
	++pSource->iGeneration;

	iRet = xuiImageClearSource(pImage);
	XUI_TEST_CHECK(iRet == XUI_OK, "clear source");
	iRet = xuiImageSetMode(pImage, XUI_IMAGE_STRETCH);
	XUI_TEST_CHECK(iRet == XUI_OK, "stretch mode");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render prepare stretch");
	XUI_TEST_CHECK(__xuiImageRectEq(pCache->tLastDst, 0.0f, 0.0f, 100.0f, 80.0f), "stretch dst");

	iRet = xuiImageSetMode(pImage, XUI_IMAGE_CONTAIN);
	XUI_TEST_CHECK(iRet == XUI_OK, "contain mode");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render prepare contain");
	XUI_TEST_CHECK(__xuiImageRectEq(pCache->tLastDst, 0.0f, 15.0f, 100.0f, 50.0f), "contain dst");

	iRet = xuiImageSetMode(pImage, XUI_IMAGE_COVER);
	XUI_TEST_CHECK(iRet == XUI_OK, "cover mode");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render prepare cover");
	XUI_TEST_CHECK(__xuiImageRectEq(pCache->tLastDst, -30.0f, 0.0f, 160.0f, 80.0f), "cover dst");

	iRet = xuiImageSetMode(pImage, XUI_IMAGE_SCALE_DOWN);
	XUI_TEST_CHECK(iRet == XUI_OK, "scale down mode");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render prepare scale down");
	XUI_TEST_CHECK(__xuiImageRectEq(pCache->tLastDst, 18.0f, 24.0f, 64.0f, 32.0f), "scale down dst");

	iRet = xuiImageSetAlign(pImage, XUI_ALIGN_END, XUI_ALIGN_START);
	XUI_TEST_CHECK(iRet == XUI_OK, "align set");
	iRet = xuiImageGetAlign(pImage, &iAlignX, &iAlignY);
	XUI_TEST_CHECK(iRet == XUI_OK && iAlignX == XUI_ALIGN_END && iAlignY == XUI_ALIGN_START, "align get");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render prepare align");
	XUI_TEST_CHECK(__xuiImageRectEq(pCache->tLastDst, 36.0f, 0.0f, 64.0f, 32.0f), "align dst");

	iRet = xuiImageSetCustomRect(pImage, 5.0f, 7.0f, 35.0f, 27.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiImageGetMode(pImage) == XUI_IMAGE_CUSTOM, "custom rect set");
	tRect = xuiImageGetCustomRect(pImage);
	XUI_TEST_CHECK(__xuiImageRectEq(tRect, 5.0f, 7.0f, 30.0f, 20.0f), "custom rect get");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render prepare custom");
	XUI_TEST_CHECK(__xuiImageRectEq(pCache->tLastDst, 5.0f, 7.0f, 30.0f, 20.0f), "custom dst");

	iRet = xuiImageSetTint(pImage, XUI_COLOR_RGBA(120, 190, 255, 220));
	XUI_TEST_CHECK(iRet == XUI_OK && xuiImageGetColor(pImage) == XUI_COLOR_RGBA(120, 190, 255, 220), "tint set");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render prepare tint");
	XUI_TEST_CHECK(pCache->iLastColor == XUI_COLOR_RGBA(120, 190, 255, 220), "tint draw color");

	tRect = xuiImageGetDrawRect(pImage);
	XUI_TEST_CHECK(__xuiImageRectEq(tRect, 5.0f, 7.0f, 30.0f, 20.0f), "draw rect get");
	tRect = xuiImageGetSource(pImage);
	iRet = xuiImageSetSourceRect(pImage, NAN, 0.0f, 10.0f, 10.0f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject non-finite source");
	XUI_TEST_CHECK(__xuiImageRectEq(xuiImageGetSource(pImage), tRect.fX, tRect.fY, tRect.fW, tRect.fH),
	               "invalid source preserves state");
	iRet = xuiImageSetSource(pImage,
		(xui_rect_t){(int)XUI_LAYOUT_UNBOUNDED + 1024, 0, 10, 10});
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT &&
		__xuiImageRectEq(xuiImageGetSource(pImage), tRect.fX, tRect.fY, tRect.fW, tRect.fH),
		"source setter rejects out-of-range coordinates without mutation");
	iRet = xuiImageSetSource(pImage, (xui_rect_t){0, 0, 0, 10});
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT &&
		__xuiImageRectEq(xuiImageGetSource(pImage), tRect.fX, tRect.fY, tRect.fW, tRect.fH),
		"source setter rejects mismatched dimensions without mutation");
	iRet = xuiImageSetCustomRect(pImage, 0.0f, 0.0f, INFINITY, 10.0f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && xuiImageGetMode(pImage) == XUI_IMAGE_CUSTOM,
	               "reject non-finite custom rect");
	iRet = xuiImageSetCustomRect(pImage, XUI_LAYOUT_UNBOUNDED, 0.0f,
		XUI_LAYOUT_UNBOUNDED + 1024.0f, 10.0f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && xuiImageGetMode(pImage) == XUI_IMAGE_CUSTOM,
		"reject custom rect whose edge exceeds geometry range");
	iRet = xuiImageSetSourceRect(pImage, 0.0f, 0.0f, FLT_MIN, 1.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "accept finite extreme fractional source");
	iRet = xuiImageSetMode(pImage, XUI_IMAGE_COVER);
	XUI_TEST_CHECK(iRet == XUI_OK, "cover extreme fractional source");
	tRect = xuiImageGetDrawRect(pImage);
	XUI_TEST_CHECK(__xuiImageRectEq(tRect, 0.0f, 0.0f, 0.0f, 0.0f),
		"overflowing fractional source has safe empty draw geometry");
	iRet = xuiImageSetSourceRect(pImage, 8.0f, 4.0f, 32.0f, 20.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiImageSetMode(pImage, XUI_IMAGE_STRETCH) == XUI_OK &&
		__xuiImageRectEq(xuiImageGetDrawRect(pImage), 0.0f, 0.0f, 100.0f, 80.0f),
		"explicit source has draw geometry with a surface");
	iRet = xuiImageSetSurface(pImage, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiImageGetSurface(pImage) == NULL, "surface clear");
	XUI_TEST_CHECK(__xuiImageRectEq(xuiImageGetSource(pImage), 8.0f, 4.0f, 24.0f, 16.0f) &&
		__xuiImageRectEq(xuiImageGetDrawRect(pImage), 0.0f, 0.0f, 0.0f, 0.0f),
		"without a surface the configured source is retained but there is no draw geometry");
	{
		const xui_thickness_t tInitial = {4, 6, 12, 14};
		const xui_thickness_t tShifted = {12, 14, 4, 6};
		int iDrawCount;
		xui_surface_desc_t tTargetDesc = {0};

		tTargetDesc.iKind = XUI_SURFACE_KIND_TEXTURE;
		tTargetDesc.iFormat = XUI_SURFACE_FORMAT_RGBA8;
		tTargetDesc.iFlags = XUI_SURFACE_USAGE_TARGET;
		tTargetDesc.iWidth = 240;
		tTargetDesc.iHeight = 160;
		XUI_TEST_CHECK(tState.hooks.surfaceCreate(&tState.hooks, &pTarget, &tTargetDesc) == XUI_OK,
			"create padding regression target");
		XUI_TEST_CHECK(xuiWidgetSetPadding(pTopLeft, tInitial) == XUI_OK &&
			xuiImageSetSourceRect(pTopLeft, 8, 4, 32, 20) == XUI_OK &&
			xuiUpdate(pContext, 0.016f) == XUI_OK &&
			xuiRender(pContext, pTarget, NULL, 0) == XUI_OK, "warm cropped image with initial padding");
		pTopLeftCache = xuiWidgetGetCacheSurface(pTopLeft, xuiWidgetGetStateId(pTopLeft));
		XUI_TEST_CHECK(__xuiImageRectEq(xuiWidgetGetContentRect(pTopLeft), 4, 6, 64, 40) &&
			pTopLeftCache != NULL && pTopLeftCache->pLastSurface == pSource &&
			__xuiImageRectEq(pTopLeftCache->tLastSrc, 8, 4, 24, 16) &&
			__xuiImageRectEq(pTopLeftCache->tLastDst, 4, 6, 24, 16), "initial recorded crop and destination");
		iDrawCount = pTopLeftCache->iDrawCount;
		XUI_TEST_CHECK(xuiWidgetSetPadding(pTopLeft, tShifted) == XUI_OK &&
			xuiRender(pContext, pTarget, NULL, 0) == XUI_OK, "render after padding-only image move");
		XUI_TEST_CHECK(__xuiImageRectEq(xuiWidgetGetRect(pTopLeft), 130, 20, 80, 60) &&
			__xuiImageRectEq(xuiWidgetGetContentRect(pTopLeft), 12, 14, 64, 40) &&
			__xuiImageRectEq(xuiImageGetDrawRect(pTopLeft), 12, 14, 24, 16),
			"padding moves the image draw rectangle without resizing outer or content rects");
		XUI_TEST_CHECK(xuiHitTest(pContext, 131, 21, XUI_WIDGET_HIT_DEFAULT) == pTopLeft,
			"image padding does not shrink the widget hit rectangle");
		pTopLeftCache = xuiWidgetGetCacheSurface(pTopLeft, xuiWidgetGetStateId(pTopLeft));
		XUI_TEST_CHECK(pTopLeftCache != NULL, "cache after padding-only image move");
		if ( !__xuiImageRectEq(pTopLeftCache->tLastDst, 12, 14, 24, 16) ) {
			printf("image padding paint: cache draws %d -> %d, recorded dst (%d,%d %dx%d)\n",
				iDrawCount, pTopLeftCache->iDrawCount, pTopLeftCache->tLastDst.fX,
				pTopLeftCache->tLastDst.fY, pTopLeftCache->tLastDst.fW, pTopLeftCache->tLastDst.fH);
		}
		XUI_TEST_CHECK(pTopLeftCache->pLastSurface == pSource &&
			__xuiImageRectEq(pTopLeftCache->tLastSrc, 8, 4, 24, 16) &&
			__xuiImageRectEq(pTopLeftCache->tLastDst, 12, 14, 24, 16),
			"cache records the moved image with the original crop");
		iDrawCount = pTopLeftCache->iDrawCount;
		pTarget->pLastSurface = NULL;
		XUI_TEST_CHECK(xuiUpdate(pContext, 0.016f) == XUI_OK && xuiRender(pContext, pTarget, NULL, 0) == XUI_OK &&
			xuiWidgetGetCacheSurface(pTopLeft, xuiWidgetGetStateId(pTopLeft)) == pTopLeftCache &&
			pTopLeftCache->iDrawCount == iDrawCount && pTarget->pLastSurface == pTopLeftCache &&
			__xuiImageRectEq(pTarget->tLastDst, 130, 20, 80, 60),
			"static frame composites the moved image cache without recording again");
	}
	{
		int iChildren = xuiWidgetGetChildCount(pRoot);
		int iDrops = g_iSurfaceDrops;
		XUI_TEST_CHECK(xuiWidgetDestroyChecked(pTopLeft) == XUI_OK &&
			xuiWidgetGetChildCount(pRoot) == iChildren - 1 && g_iSurfaceDrops == iDrops + 1,
			"destroy detaches the image and releases its cache but not its borrowed surface");
	}

cleanup:
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	if ( pTarget != NULL ) {
		tState.hooks.surfaceDestroy(&tState.hooks, pTarget);
	}
	if ( pSource != NULL ) {
		tState.hooks.surfaceDestroy(&tState.hooks, pSource);
	}
	if ( iFailed ) {
		return 1;
	}
	printf("xui_image_test passed\n");
	return 0;
}
