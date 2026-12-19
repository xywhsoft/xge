#include "xui_test_recorder.h"
#include "xui.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_button_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

#define XUI_TEST_SURFACE_MAGIC 0x42535552u
#define XUI_TEST_DRAW_MAGIC 0x42445257u
#define XUI_TEST_FONT_MAGIC 0x42464f4eu

struct xui_surface_t {
	xui_owned_resource_t owned;
	uint32_t iMagic;
	xui_surface_desc_t tDesc;
	uint32_t iGeneration;
	uint32_t iLastFillColor;
	int iFillCount;
};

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

struct xui_font_t {
	xui_owned_resource_t owned;
	uint32_t iMagic;
	float fSize;
};

typedef struct xui_button_test_state_t {
	xui_test_hooks_t hooks;
	int iDrawTextCount;
	int iTextMeasureCount;
	uint32_t iLastTextMeasureFlags;
	int iDrawSurfaceCount;
	int iOutOfBoundsSurfaceCount;
	int iFillCount;
	int iStrokeCount;
	int iCircleCount;
	char sLastText[128];
} xui_button_test_state_t;

static int __xuiButtonTestSurfaceValid(xui_surface pSurface)
{
	return (pSurface != NULL) && (pSurface->iMagic == XUI_TEST_SURFACE_MAGIC);
}

static int __xuiButtonTestDrawValid(xui_draw_context pDraw)
{
	return (pDraw != NULL) && (pDraw->iMagic == XUI_TEST_DRAW_MAGIC) && __xuiButtonTestSurfaceValid(pDraw->pTarget);
}

static int __xuiButtonTestFontValid(xui_font pFont)
{
	return (pFont != NULL) && (pFont->iMagic == XUI_TEST_FONT_MAGIC);
}

static xui_button_test_state_t* __xuiButtonTestState(xui_test_hooks hooks)
{
	return (hooks != NULL) ? (xui_button_test_state_t*)hooks->pUser : NULL;
}

static int __xuiButtonTestClipboardSetText(xui_test_hooks hooks, const char* sText)
{
	(void)hooks;
	(void)sText;
	return XUI_OK;
}

static int __xuiButtonTestClipboardGetText(xui_test_hooks hooks, char* sText, int iCapacity)
{
	(void)hooks;
	if ( (sText != NULL) && (iCapacity > 0) ) {
		sText[0] = '\0';
	}
	return 0;
}

static int __xuiButtonTestImeGetEnabled(xui_test_hooks hooks)
{
	(void)hooks;
	return 0;
}

static int __xuiButtonTestImeSetEnabled(xui_test_hooks hooks, int bEnabled)
{
	(void)hooks;
	(void)bEnabled;
	return XUI_OK;
}

static int __xuiButtonTestImeSetCandidateRect(xui_test_hooks hooks, xui_rect_t tRect)
{
	(void)hooks;
	(void)tRect;
	return XUI_OK;
}

static int __xuiButtonTestSurfaceCreate(xui_test_hooks hooks, xui_surface* ppSurface, const xui_surface_desc_t* pDesc)
{
	xui_surface pSurface;

	(void)hooks;
	if ( (ppSurface == NULL) || (pDesc == NULL) || (pDesc->iWidth <= 0) || (pDesc->iHeight <= 0) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*ppSurface = NULL;
	void* payload = NULL;
	int status = xuiSurfaceCreateOwned(hooks->group, sizeof(*pSurface) - sizeof(pSurface->owned),
		finishResource, &pSurface, &payload);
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

static int __xuiButtonTestSurfaceCreateRGBA(xui_test_hooks hooks, xui_surface* ppSurface, int iWidth, int iHeight, const void* pPixels, int iStride, uint32_t iFlags)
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
	return __xuiButtonTestSurfaceCreate(hooks, ppSurface, &tDesc);
}

static int __xuiButtonTestSurfaceUnsupported(xui_test_hooks hooks, xui_surface* ppSurface, const char* sPath, uint32_t iFlags)
{
	(void)hooks;
	(void)ppSurface;
	(void)sPath;
	(void)iFlags;
	return XUI_ERROR_UNSUPPORTED;
}

static int __xuiButtonTestSurfaceLoadMemory(xui_test_hooks hooks, xui_surface* ppSurface, const void* pData, int iSize, uint32_t iFlags)
{
	(void)pData;
	(void)iSize;
	return __xuiButtonTestSurfaceCreateRGBA(hooks, ppSurface, 8, 8, NULL, 0, iFlags);
}

static int __xuiButtonTestSurfaceUpdateRGBA(xui_test_hooks hooks, xui_surface pSurface, xui_rect_i_t tRect, const void* pPixels, int iStride)
{
	(void)hooks;
	(void)tRect;
	(void)pPixels;
	(void)iStride;
	if ( !__xuiButtonTestSurfaceValid(pSurface) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSurface->iGeneration++;
	return XUI_OK;
}

static int __xuiButtonTestSurfaceReadRGBA(xui_test_hooks hooks, xui_surface pSurface, void* pPixels, int iStride)
{
	(void)hooks;
	(void)pPixels;
	(void)iStride;
	return __xuiButtonTestSurfaceValid(pSurface) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiButtonTestSurfaceGetDesc(xui_test_hooks hooks, xui_surface pSurface, xui_surface_desc_t* pDesc)
{
	(void)hooks;
	if ( !__xuiButtonTestSurfaceValid(pSurface) || (pDesc == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*pDesc = pSurface->tDesc;
	return XUI_OK;
}

static int __xuiButtonTestSurfaceDraw(xui_test_hooks hooks, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags)
{
	xui_button_test_state_t* pState;

	(void)tDst;
	(void)iColor;
	(void)iFlags;
	if ( !__xuiButtonTestSurfaceValid(pSurface) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState = __xuiButtonTestState(hooks);
	if ( pState != NULL ) {
		pState->iDrawSurfaceCount++;
		if ( (tSrc.fX < 0.0f) || (tSrc.fY < 0.0f) ||
		     (tSrc.fX + tSrc.fW > (float)pSurface->tDesc.iWidth) ||
		     (tSrc.fY + tSrc.fH > (float)pSurface->tDesc.iHeight) ) {
			pState->iOutOfBoundsSurfaceCount++;
		}
	}
	return XUI_OK;
}

static int __xuiButtonTestSurfaceClear(xui_test_hooks hooks, xui_surface pTarget, uint32_t iColor)
{
	(void)hooks;
	(void)iColor;
	if ( !__xuiButtonTestSurfaceValid(pTarget) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pTarget->iGeneration++;
	return XUI_OK;
}

static int __xuiButtonTestSurfaceClearRect(xui_test_hooks hooks, xui_surface pTarget, xui_rect_t tRect, uint32_t iColor)
{
	(void)tRect;
	return __xuiButtonTestSurfaceClear(hooks, pTarget, iColor);
}

static int __xuiButtonTestSurfaceDrawTo(xui_test_hooks hooks, xui_surface pTarget, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags)
{
	if ( !__xuiButtonTestSurfaceValid(pTarget) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return __xuiButtonTestSurfaceDraw(hooks, pSurface, tSrc, tDst, iColor, iFlags);
}

static int __xuiButtonTestSurfaceDrawQuad(xui_test_hooks hooks, xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags)
{
	(void)pVertices;
	return __xuiButtonTestSurfaceDraw(hooks, pSurface, (xui_rect_t){0, 0, 1, 1}, (xui_rect_t){0, 0, 1, 1}, XUI_COLOR_WHITE, iFlags);
}

static int __xuiButtonTestSurfaceDrawQuadTo(xui_test_hooks hooks, xui_surface pTarget, xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags)
{
	(void)pTarget;
	return __xuiButtonTestSurfaceDrawQuad(hooks, pSurface, pVertices, iFlags);
}

static int __xuiButtonTestSurfaceGetSampler(xui_test_hooks hooks, xui_surface pSurface, xui_surface_sampler_t* pSampler)
{
	(void)hooks;
	if ( !__xuiButtonTestSurfaceValid(pSurface) || (pSampler == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSampler->iMinFilter = XUI_SURFACE_FILTER_NEAREST;
	pSampler->iMagFilter = XUI_SURFACE_FILTER_NEAREST;
	pSampler->iWrapS = XUI_SURFACE_WRAP_CLAMP;
	pSampler->iWrapT = XUI_SURFACE_WRAP_CLAMP;
	return XUI_OK;
}

static int __xuiButtonTestSurfaceSetSampler(xui_test_hooks hooks, xui_surface pSurface, const xui_surface_sampler_t* pSampler)
{
	(void)hooks;
	(void)pSampler;
	return __xuiButtonTestSurfaceValid(pSurface) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiButtonTestSurfaceGetGeneration(xui_test_hooks hooks, xui_surface pSurface, uint32_t* pGeneration)
{
	(void)hooks;
	if ( !__xuiButtonTestSurfaceValid(pSurface) || (pGeneration == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*pGeneration = pSurface->iGeneration;
	return XUI_OK;
}

static void __xuiButtonTestSurfaceDestroy(xui_test_hooks hooks, xui_surface pSurface)
{
	(void)hooks;
	if ( __xuiButtonTestSurfaceValid(pSurface) ) {
		pSurface->iMagic = 0;
		xuiSurfaceReleaseChecked(pSurface);
	}
}

static int __xuiButtonTestDrawBegin(xui_test_hooks hooks, xui_draw_context* ppDraw, xui_surface pTarget)
{
	xui_draw_context pDraw;

	(void)hooks;
	if ( (ppDraw == NULL) || !__xuiButtonTestSurfaceValid(pTarget) ) {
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

static int __xuiButtonTestDrawEnd(xui_test_hooks hooks, xui_draw_context pDraw)
{
	(void)hooks;
	if ( !__xuiButtonTestDrawValid(pDraw) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pDraw->pTarget->iGeneration++;
	pDraw->iMagic = 0;
	xuiDrawReleaseChecked(pDraw);
	return XUI_OK;
}

static int __xuiButtonTestDrawClearRect(xui_test_hooks hooks, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	(void)hooks;
	(void)tRect;
	(void)iColor;
	return __xuiButtonTestDrawValid(pDraw) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiButtonTestDrawSurface(xui_test_hooks hooks, xui_draw_context pDraw, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags)
{
	if ( !__xuiButtonTestDrawValid(pDraw) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return __xuiButtonTestSurfaceDraw(hooks, pSurface, tSrc, tDst, iColor, iFlags);
}

static int __xuiButtonTestDrawSurfaceQuad(xui_test_hooks hooks, xui_draw_context pDraw, xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags)
{
	if ( !__xuiButtonTestDrawValid(pDraw) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return __xuiButtonTestSurfaceDrawQuad(hooks, pSurface, pVertices, iFlags);
}

static int __xuiButtonTestDrawPath(xui_test_hooks hooks, xui_draw_context pDraw, const xui_path_command_t* pCommands, int iCommandCount, const xui_path_style_t* pStyle, float fTolerance)
{
	(void)hooks;
	(void)pCommands;
	(void)iCommandCount;
	(void)pStyle;
	(void)fTolerance;
	return __xuiButtonTestDrawValid(pDraw) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiButtonTestDrawSvgPath(xui_test_hooks hooks, xui_draw_context pDraw, const char* sPath, xui_rect_t tViewBox, xui_rect_t tTarget, const xui_path_style_t* pStyle, float fTolerance)
{
	(void)hooks;
	(void)sPath;
	(void)tViewBox;
	(void)tTarget;
	(void)pStyle;
	(void)fTolerance;
	return __xuiButtonTestDrawValid(pDraw) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiButtonTestShapePointTarget(xui_test_hooks hooks, xui_surface pTarget, float fX, float fY, float fSize, uint32_t iColor)
{
	(void)hooks;
	(void)fX;
	(void)fY;
	(void)fSize;
	(void)iColor;
	return __xuiButtonTestSurfaceValid(pTarget) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiButtonTestShapeLineTarget(xui_test_hooks hooks, xui_surface pTarget, float fX0, float fY0, float fX1, float fY1, float fWidth, uint32_t iColor)
{
	(void)hooks;
	(void)fX0;
	(void)fY0;
	(void)fX1;
	(void)fY1;
	(void)fWidth;
	(void)iColor;
	return __xuiButtonTestSurfaceValid(pTarget) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiButtonTestShapeTriangleFillTarget(xui_test_hooks hooks, xui_surface pTarget, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, uint32_t iColor)
{
	(void)hooks;
	(void)tA;
	(void)tB;
	(void)tC;
	(void)iColor;
	return __xuiButtonTestSurfaceValid(pTarget) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiButtonTestShapeTriangleStrokeTarget(xui_test_hooks hooks, xui_surface pTarget, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, float fWidth, uint32_t iColor)
{
	(void)hooks;
	(void)tA;
	(void)tB;
	(void)tC;
	(void)fWidth;
	(void)iColor;
	return __xuiButtonTestSurfaceValid(pTarget) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiButtonTestShapeRectFillTarget(xui_test_hooks hooks, xui_surface pTarget, xui_rect_t tRect, uint32_t iColor)
{
	(void)hooks;
	(void)tRect;
	(void)iColor;
	return __xuiButtonTestSurfaceValid(pTarget) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiButtonTestShapeRectStrokeTarget(xui_test_hooks hooks, xui_surface pTarget, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	(void)hooks;
	(void)tRect;
	(void)fWidth;
	(void)iColor;
	return __xuiButtonTestSurfaceValid(pTarget) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiButtonTestShapeCircleFillTarget(xui_test_hooks hooks, xui_surface pTarget, float fX, float fY, float fRadius, uint32_t iColor)
{
	(void)hooks;
	(void)fX;
	(void)fY;
	(void)fRadius;
	(void)iColor;
	return __xuiButtonTestSurfaceValid(pTarget) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiButtonTestShapeCircleStrokeTarget(xui_test_hooks hooks, xui_surface pTarget, float fX, float fY, float fRadius, float fWidth, uint32_t iColor)
{
	(void)hooks;
	(void)fX;
	(void)fY;
	(void)fRadius;
	(void)fWidth;
	(void)iColor;
	return __xuiButtonTestSurfaceValid(pTarget) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}



static int __xuiButtonTestDrawPoint(xui_test_hooks hooks, xui_draw_context pDraw, float fX, float fY, float fSize, uint32_t iColor)
{
	(void)hooks;
	(void)fX;
	(void)fY;
	(void)fSize;
	(void)iColor;
	return __xuiButtonTestDrawValid(pDraw) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiButtonTestDrawLine(xui_test_hooks hooks, xui_draw_context pDraw, float fX0, float fY0, float fX1, float fY1, float fWidth, uint32_t iColor)
{
	(void)hooks;
	(void)fX0;
	(void)fY0;
	(void)fX1;
	(void)fY1;
	(void)fWidth;
	(void)iColor;
	return __xuiButtonTestDrawValid(pDraw) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiButtonTestDrawTriangleFill(xui_test_hooks hooks, xui_draw_context pDraw, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, uint32_t iColor)
{
	(void)hooks;
	(void)tA;
	(void)tB;
	(void)tC;
	(void)iColor;
	return __xuiButtonTestDrawValid(pDraw) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiButtonTestDrawTriangleStroke(xui_test_hooks hooks, xui_draw_context pDraw, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, float fWidth, uint32_t iColor)
{
	(void)hooks;
	(void)tA;
	(void)tB;
	(void)tC;
	(void)fWidth;
	(void)iColor;
	return __xuiButtonTestDrawValid(pDraw) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiButtonTestShapeRectFill(xui_test_hooks hooks, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	xui_button_test_state_t* pState;

	(void)tRect;
	if ( !__xuiButtonTestDrawValid(pDraw) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pDraw->pTarget->iLastFillColor = iColor;
	pDraw->pTarget->iFillCount++;
	pState = __xuiButtonTestState(hooks);
	if ( pState != NULL ) {
		pState->iFillCount++;
	}
	return XUI_OK;
}

static int __xuiButtonTestShapeRectStroke(xui_test_hooks hooks, xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	xui_button_test_state_t* pState;

	(void)tRect;
	(void)fWidth;
	(void)iColor;
	if ( !__xuiButtonTestDrawValid(pDraw) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState = __xuiButtonTestState(hooks);
	if ( pState != NULL ) {
		pState->iStrokeCount++;
	}
	return XUI_OK;
}

static int __xuiButtonTestShapeCircleFill(xui_test_hooks hooks, xui_draw_context pDraw, float fX, float fY, float fRadius, uint32_t iColor)
{
	xui_button_test_state_t* pState;

	(void)fX;
	(void)fY;
	(void)fRadius;
	(void)iColor;
	if ( !__xuiButtonTestDrawValid(pDraw) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState = __xuiButtonTestState(hooks);
	if ( pState != NULL ) {
		pState->iCircleCount++;
	}
	return XUI_OK;
}

static int __xuiButtonTestShapeCircleStroke(xui_test_hooks hooks, xui_draw_context pDraw, float fX, float fY, float fRadius, float fWidth, uint32_t iColor)
{
	(void)fX;
	(void)fY;
	(void)fRadius;
	(void)fWidth;
	(void)iColor;
	return __xuiButtonTestShapeCircleFill(hooks, pDraw, 0.0f, 0.0f, 1.0f, XUI_COLOR_WHITE);
}



static int __xuiButtonTestDrawText(xui_test_hooks hooks, xui_draw_context pDraw, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags)
{
    xui_font pFont = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->pFont : NULL;
    const char* sText = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->sText : NULL;

	xui_button_test_state_t* pState;

	(void)tRect;
	(void)iColor;
	(void)iFlags;
	if ( !__xuiButtonTestDrawValid(pDraw) || !__xuiButtonTestFontValid(pFont) || (sText == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState = __xuiButtonTestState(hooks);
	if ( pState != NULL ) {
		pState->iDrawTextCount++;
		strncpy(pState->sLastText, sText, sizeof(pState->sLastText) - 1);
		pState->sLastText[sizeof(pState->sLastText) - 1] = '\0';
	}
	return XUI_OK;
}

static int __xuiButtonTestTextMeasure(xui_test_hooks hooks, const xui_text_item_t* pTextItem, xui_vec2_t* pSize)
{
    xui_font pFont = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->pFont : NULL;
    const char* sText = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->sText : NULL;

	if ( !__xuiButtonTestFontValid(pFont) || (sText == NULL) || (pSize == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( __xuiButtonTestState(hooks) != NULL ) {
		__xuiButtonTestState(hooks)->iTextMeasureCount++;
		__xuiButtonTestState(hooks)->iLastTextMeasureFlags = pTextItem->iFlags;
	}
	pSize->fX = (float)strlen(sText) * 8.0f;
	pSize->fY = pFont->fSize;
	return XUI_OK;
}

static int __xuiButtonTestFontLoadFile(xui_test_hooks hooks, xui_font* ppFont, const char* sPath, float fSize, uint32_t iFlags)
{
	xui_font pFont;

	(void)hooks;
	(void)sPath;
	(void)iFlags;
	if ( (ppFont == NULL) || (fSize <= 0.0f) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*ppFont = NULL;
	void* payload = NULL;
	int status = xuiFontCreateOwned(hooks->group, sizeof(*pFont) - sizeof(pFont->owned),
		finishResource, &pFont, &payload);
	if ( status != XUI_OK ) return status;
	if ( pFont == NULL ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	pFont->iMagic = XUI_TEST_FONT_MAGIC;
	pFont->fSize = fSize;
	*ppFont = pFont;
	return XUI_OK;
}

static int __xuiButtonTestFontLoadMemory(xui_test_hooks hooks, xui_font* ppFont, const void* pData, int iSize, float fSize, uint32_t iFlags)
{
	(void)pData;
	(void)iSize;
	return __xuiButtonTestFontLoadFile(hooks, ppFont, "", fSize, iFlags);
}

static int __xuiButtonTestFontGetMetrics(xui_test_hooks hooks, xui_font pFont, xui_font_metrics_t* pMetrics)
{
	(void)hooks;
	if ( !__xuiButtonTestFontValid(pFont) || (pMetrics == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	memset(pMetrics, 0, sizeof(*pMetrics));
	pMetrics->fSize = pFont->fSize;
	pMetrics->fAscent = pFont->fSize * 0.8f;
	pMetrics->fDescent = pFont->fSize * 0.2f;
	pMetrics->fLineHeight = pFont->fSize;
	return XUI_OK;
}

static void __xuiButtonTestFontDestroy(xui_test_hooks hooks, xui_font pFont)
{
	(void)hooks;
	if ( __xuiButtonTestFontValid(pFont) ) {
		pFont->iMagic = 0;
		xuiFontReleaseChecked(pFont);
	}
}

static int __xuiButtonTestTextDraw(xui_test_hooks hooks, xui_surface pTarget, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags)
{
    xui_font pFont = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->pFont : NULL;
    const char* sText = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->sText : NULL;

	(void)hooks;
	(void)sText;
	(void)tRect;
	(void)iColor;
	(void)iFlags;
	if ( !__xuiButtonTestSurfaceValid(pTarget) || !__xuiButtonTestFontValid(pFont) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return XUI_OK;
}

static int __xuiButtonTestZstdDecompress(xui_test_hooks hooks, void* pOutput, int iOutputCapacity, const void* pInput, int iInputSize, int* pOutputSize)
{
	(void)hooks;
	(void)pInput;
	(void)iInputSize;
	if ( (pOutput == NULL) || (iOutputCapacity <= 0) || (pOutputSize == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(pOutput, 0, (size_t)iOutputCapacity);
	*pOutputSize = iOutputCapacity;
	return XUI_OK;
}

static void __xuiButtonTestInitHooks(xui_button_test_state_t* pState)
{
	xui_test_hooks_t* hooks;

	memset(pState, 0, sizeof(*pState));
	hooks = &pState->hooks;


	hooks->pUser = pState;

	hooks->clipboardSetText = __xuiButtonTestClipboardSetText;
	hooks->clipboardGetText = __xuiButtonTestClipboardGetText;
	hooks->imeGetEnabled = __xuiButtonTestImeGetEnabled;
	hooks->imeSetEnabled = __xuiButtonTestImeSetEnabled;
	hooks->imeSetCandidateRect = __xuiButtonTestImeSetCandidateRect;
	hooks->surfaceCreate = __xuiButtonTestSurfaceCreate;
	hooks->surfaceCreateRGBA = __xuiButtonTestSurfaceCreateRGBA;
	hooks->zstdDecompress = __xuiButtonTestZstdDecompress;
	hooks->surfaceLoadFile = __xuiButtonTestSurfaceUnsupported;
	hooks->surfaceLoadMemory = __xuiButtonTestSurfaceLoadMemory;
	hooks->surfaceUpdateRGBA = __xuiButtonTestSurfaceUpdateRGBA;
	hooks->surfaceReadRGBA = __xuiButtonTestSurfaceReadRGBA;
	hooks->surfaceGetDesc = __xuiButtonTestSurfaceGetDesc;
	hooks->surfaceDraw = __xuiButtonTestSurfaceDraw;
	hooks->surfaceClear = __xuiButtonTestSurfaceClear;
	hooks->surfaceClearRect = __xuiButtonTestSurfaceClearRect;
	hooks->surfaceDrawTo = __xuiButtonTestSurfaceDrawTo;
	hooks->surfaceDrawQuad = __xuiButtonTestSurfaceDrawQuad;
	hooks->surfaceDrawQuadTo = __xuiButtonTestSurfaceDrawQuadTo;
	hooks->surfaceGetSampler = __xuiButtonTestSurfaceGetSampler;
	hooks->surfaceSetSampler = __xuiButtonTestSurfaceSetSampler;
	hooks->surfaceGetGeneration = __xuiButtonTestSurfaceGetGeneration;
	hooks->surfaceDestroy = __xuiButtonTestSurfaceDestroy;
	hooks->shapePoint = __xuiButtonTestShapePointTarget;
	hooks->shapeLine = __xuiButtonTestShapeLineTarget;
	hooks->shapeTriangleFill = __xuiButtonTestShapeTriangleFillTarget;
	hooks->shapeTriangleStroke = __xuiButtonTestShapeTriangleStrokeTarget;
	hooks->shapeRectFill = __xuiButtonTestShapeRectFillTarget;
	hooks->shapeRectStroke = __xuiButtonTestShapeRectStrokeTarget;
	hooks->shapeCircleFill = __xuiButtonTestShapeCircleFillTarget;
	hooks->shapeCircleStroke = __xuiButtonTestShapeCircleStrokeTarget;
	hooks->fontLoadFile = __xuiButtonTestFontLoadFile;
	hooks->fontLoadMemory = __xuiButtonTestFontLoadMemory;
	hooks->fontGetMetrics = __xuiButtonTestFontGetMetrics;
	hooks->fontDestroy = __xuiButtonTestFontDestroy;
	hooks->textMeasure = __xuiButtonTestTextMeasure;
	hooks->textDraw = __xuiButtonTestTextDraw;
	hooks->drawBegin = __xuiButtonTestDrawBegin;
	hooks->drawEnd = __xuiButtonTestDrawEnd;
	hooks->drawClearRect = __xuiButtonTestDrawClearRect;
	hooks->drawSurface = __xuiButtonTestDrawSurface;
	hooks->drawSurfaceQuad = __xuiButtonTestDrawSurfaceQuad;
	hooks->drawPath = __xuiButtonTestDrawPath;
	hooks->drawSvgPath = __xuiButtonTestDrawSvgPath;
	hooks->drawPoint = __xuiButtonTestDrawPoint;
	hooks->drawLine = __xuiButtonTestDrawLine;
	hooks->drawTriangleFill = __xuiButtonTestDrawTriangleFill;
	hooks->drawTriangleStroke = __xuiButtonTestDrawTriangleStroke;
	hooks->drawRectFill = __xuiButtonTestShapeRectFill;
	hooks->drawRectStroke = __xuiButtonTestShapeRectStroke;
	hooks->drawCircleFill = __xuiButtonTestShapeCircleFill;
	hooks->drawCircleStroke = __xuiButtonTestShapeCircleStroke;
	hooks->drawText = __xuiButtonTestDrawText;
}

static void __xuiButtonTestClick(xui_widget pWidget, void* pUser)
{
	int* pCount;

	(void)pWidget;
	pCount = (int*)pUser;
	(*pCount)++;
}

static void __xuiButtonTestDestroyClick(xui_widget pWidget, void* pUser)
{
	int* pCount = (int*)pUser;
	(*pCount)++;
	xuiWidgetDestroy(pWidget);
}

static int __xuiButtonTestConsumePointer(xui_widget pWidget,
	const xui_event_t* pEvent, void* pUser)
{
	(void)pWidget;
	(void)pEvent;
	(void)pUser;
	return XUI_EVENT_DISPATCH_STOP;
}

static int __xuiButtonTestClickAt(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = xuiInputPointerMove(pContext, fX, fY, 0);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInputPointerDown(pContext, fX, fY,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInputPointerUp(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

int main(void)
{
	xui_button_test_state_t tState;
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pButton;
	xui_widget pContentButton;
	xui_widget pContentChild;
	xui_widget pDestroyButton;
	xui_widget pInvalidButton;
	xui_surface pIcon;
	xui_surface pFocusSurface;
	xui_button_desc_t tDesc;
	xui_button_desc_t tBadDesc;
	xui_surface_desc_t tSurfaceDesc;
	xui_nine_patch_t tPatch;
	xui_nine_patch_t tOversizedPatch;
	xui_style_property_info_t tPropertyInfo;
	xui_vec2_t tMeasured;
	xui_rect_t tRect;
	xui_rect_t tContentChildWorld;
	uint32_t iPropertyId;
	xui_font pFont = NULL;
	char sLongText[192];
	int iFailed;
	int iRet;
	int iClickCount;
	int iContentClickCount;
	int iDestroyClickCount;
	int iMeasureCount;

	pContext = NULL;
	pRoot = NULL;
	pButton = NULL;
	pContentButton = NULL;
	pContentChild = NULL;
	pDestroyButton = NULL;
	pInvalidButton = NULL;
	pIcon = NULL;
	pFocusSurface = NULL;
	iFailed = 0;
	iClickCount = 0;
	iContentClickCount = 0;
	iDestroyClickCount = 0;
	__xuiButtonTestInitHooks(&tState);


	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "context create");
	iRet = xuiTestRecord(pContext, &tState.hooks);
	XUI_TEST_CHECK(iRet == XUI_OK, "recorder setup");
	XUI_TEST_CHECK(tState.hooks.fontLoadFile(&tState.hooks, &pFont, "mock.ttf", 16, 0) == XUI_OK, "font");
	(void)xuiSetDefaultFont(pContext, pFont);
	iRet = xuiInputViewport(pContext, 240.0f, 120.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport");

	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK && pRoot != NULL, "root create");
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "root set");
	iRet = xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 240.0f, 120.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "root rect");

	memset(&tBadDesc, 0, sizeof(tBadDesc));
	tBadDesc.iSize = sizeof(tBadDesc);
	tBadDesc.fBorderWidth = NAN;
	pInvalidButton = pRoot;
	iRet = xuiButtonCreate(pContext, &pInvalidButton, &tBadDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pInvalidButton == NULL,
		"invalid descriptor clears output");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sText = "Press";
	tDesc.pFont = pFont;
	tDesc.iTextColor = XUI_COLOR_RGBA(12, 24, 40, 255);
	iRet = xuiButtonCreate(pContext, &pButton, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pButton != NULL, "button create");
	iPropertyId = xuiStyleFindProperty(pContext, "text.flags");
	memset(&tPropertyInfo, 0, sizeof(tPropertyInfo));
	tPropertyInfo.iSize = sizeof(tPropertyInfo);
	iRet = xuiStyleGetPropertyInfo(pContext, iPropertyId, &tPropertyInfo);
	XUI_TEST_CHECK(iPropertyId != 0 && iRet == XUI_OK &&
		(tPropertyInfo.iDirtyFlags & XUI_WIDGET_DIRTY_LAYOUT) != 0,
		"button registers text flags as layout affecting");
	iRet = xuiWidgetSetRect(pButton, (xui_rect_t){20.0f, 20.0f, 120.0f, 38.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "button rect");
	iRet = xuiWidgetAddChild(pRoot, pButton);
	XUI_TEST_CHECK(iRet == XUI_OK, "button add");
	iRet = xuiButtonSetClick(pButton, __xuiButtonTestClick, &iClickCount);
	XUI_TEST_CHECK(iRet == XUI_OK, "click set");
	iRet = xuiWidgetMeasureContent(pButton,
		(xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 40.0f && tMeasured.fY == 16.0f,
		"button intrinsic content measure");
	iRet = xuiWidgetMeasureContent(pButton, (xui_vec2_t){24.0f, 10.0f}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 24.0f && tMeasured.fY == 10.0f,
		"button content measure respects tight constraints");
	XUI_TEST_CHECK(strcmp(xuiButtonGetText(pButton), "Press") == 0, "text get");
	XUI_TEST_CHECK(xuiWidgetGetCacheStateCount(pButton) >= 6, "cache state count");

	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "initial render prepare");
	XUI_TEST_CHECK(tState.iDrawTextCount > 0, "button text rendered");
	XUI_TEST_CHECK(tState.iTextMeasureCount == 1, "button text measured once across cache states");
	XUI_TEST_CHECK(tState.iFillCount > 0, "button fill rendered");
	XUI_TEST_CHECK(xuiWidgetGetCacheSurface(pButton, xuiWidgetGetStateId(pButton)) != NULL, "button cache surface");
	iMeasureCount = tState.iTextMeasureCount;
	iRet = xuiWidgetInvalidate(pButton, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet == XUI_OK ) iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && tState.iTextMeasureCount == iMeasureCount,
		"cache rebuild reuses button text measurement");
	memset(sLongText, 'B', sizeof(sLongText) - 1u);
	sLongText[sizeof(sLongText) - 1u] = '\0';
	xuiWidgetClearDirty(pButton, XUI_WIDGET_DIRTY_ALL);
	iRet = xuiButtonSetText(pButton, sLongText);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiButtonGetText(pButton), sLongText) == 0 &&
		(xuiWidgetGetDirtyFlags(pButton) & XUI_WIDGET_DIRTY_LAYOUT) != 0u,
		"long button text grows shared buffer");
	xuiWidgetClearDirty(pButton, XUI_WIDGET_DIRTY_ALL);
	iRet = xuiButtonSetText(pButton, sLongText);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiWidgetGetDirtyFlags(pButton) == 0u,
		"idempotent button text stays clean");
	iRet = xuiButtonSetText(pButton, xuiButtonGetText(pButton) + 1);
	XUI_TEST_CHECK(iRet == XUI_OK && strlen(xuiButtonGetText(pButton)) == sizeof(sLongText) - 2u,
		"grown self-aliased button text update");
	iRet = xuiButtonSetText(pButton, "Press");
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiButtonGetText(pButton), "Press") == 0,
		"restore button text");
	xuiWidgetClearDirty(pButton, XUI_WIDGET_DIRTY_ALL);
	iRet = xuiButtonSetTextFlags(pButton, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_RTL);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		(xuiWidgetGetDirtyFlags(pButton) & XUI_WIDGET_DIRTY_LAYOUT) != 0,
		"button rtl change invalidates layout");
	iRet = xuiWidgetMeasure(pButton, (xui_vec2_t){240.0f, 120.0f}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		(tState.iLastTextMeasureFlags & XUI_TEXT_SHAPE_RTL) != 0,
		"button rtl reaches text measurement");

	memset(&tSurfaceDesc, 0, sizeof(tSurfaceDesc));
	tSurfaceDesc.iKind = XUI_SURFACE_KIND_TEXTURE;
	tSurfaceDesc.iFormat = XUI_SURFACE_FORMAT_RGBA8;
	tSurfaceDesc.iWidth = 32;
	tSurfaceDesc.iHeight = 32;
	iRet = tState.hooks.surfaceCreate(&tState.hooks, &pIcon, &tSurfaceDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pIcon != NULL, "icon surface create");
	iRet = xuiButtonSetIcon(pButton, pIcon, (xui_rect_t){NAN, 0.0f, 32.0f, 32.0f});
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject nan icon source position");
	iRet = xuiButtonSetIcon(pButton, pIcon, (xui_rect_t){0.0f, 0.0f, 32.0f, 32.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "icon set");
	iRet = xuiButtonSetIcon(pButton, pIcon, (xui_rect_t){0, 0, -1, 32});
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject negative icon source width");
	iRet = xuiButtonSetIconLayout(pButton, XUI_BUTTON_ICON_RIGHT, 18.0f, 5.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "icon layout");
	xuiWidgetClearDirty(pButton, XUI_WIDGET_DIRTY_ALL);
	iRet = xuiButtonSetIconLayout(pButton, XUI_BUTTON_ICON_RIGHT, 18.0f, 5.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiWidgetGetDirtyFlags(pButton) == 0,
		"unchanged icon layout avoids cache rebuild");
	iRet = xuiButtonSetIconColor(pButton, XUI_COLOR_RGBA(31, 71, 111, 255));
	if ( iRet == XUI_OK ) {
		iRet = xuiButtonSetTextColor(pButton, XUI_COLOR_RGBA(42, 82, 122, 255));
	}
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiButtonGetTextColor(pButton) == XUI_COLOR_RGBA(42, 82, 122, 255) &&
		xuiButtonGetIconColor(pButton) == XUI_COLOR_RGBA(31, 71, 111, 255),
		"text color does not overwrite explicit icon color");
	memset(&tPatch, 0, sizeof(tPatch));
	tPatch.iSize = sizeof(tPatch);
	tPatch.pSurface = pIcon;
	tPatch.tSrc = (xui_rect_t){0.0f, 0.0f, 32.0f, 32.0f};
	tPatch.tSlice = (xui_thickness_t){8.0f, 8.0f, 8.0f, 8.0f};
	tPatch.iColor = XUI_COLOR_WHITE;
	tPatch.iMode = XUI_NINE_PATCH_TILE;
	iRet = xuiButtonSetPatch(pButton, 0, &tPatch);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiButtonHasPatch(pButton, 0), "patch set");
	iRet = xuiButtonSetBadgeVisible(pButton, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiButtonGetBadgeVisible(pButton), "badge set");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "patched render prepare");
	XUI_TEST_CHECK(tState.iDrawSurfaceCount > 0, "surface pieces rendered");
	XUI_TEST_CHECK(tState.iCircleCount > 0, "badge rendered");
	tOversizedPatch = tPatch;
	tOversizedPatch.tSlice = (xui_thickness_t){40.0f, 40.0f, 8.0f, 8.0f};
	iRet = xuiButtonSetPatch(pButton, 0, &tOversizedPatch);
	tState.iOutOfBoundsSurfaceCount = 0;
	if ( iRet == XUI_OK ) iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && tState.iOutOfBoundsSurfaceCount == 0,
		"oversized nine-patch slices stay inside source surface");
	iRet = xuiButtonSetPatch(pButton, 0, &tPatch);
	if ( iRet == XUI_OK ) iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore regular patch");
	tState.iDrawSurfaceCount = 0;
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && tState.iDrawSurfaceCount == 0,
		"unchanged borrowed surface reuses button caches");
	iRet = tState.hooks.surfaceUpdateRGBA(&tState.hooks, pIcon,
		(xui_rect_i_t){0, 0, 1, 1}, NULL, 0);
	if ( iRet == XUI_OK ) iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && tState.iDrawSurfaceCount > 0,
		"borrowed surface generation rebuilds button caches");

	iRet = xuiButtonCreate(pContext, &pContentButton, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pContentButton != NULL, "content button create");
	iRet = xuiWidgetSetRect(pContentButton, (xui_rect_t){150.0f, 72.0f, 70.0f, 38.0f});
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pRoot, pContentButton);
	if ( iRet == XUI_OK ) iRet = xuiButtonSetClick(pContentButton,
		__xuiButtonTestClick, &iContentClickCount);
	XUI_TEST_CHECK(iRet == XUI_OK, "content button attach");
	iRet = xuiWidgetCreate(pContext, &pContentChild);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(pContentChild,
		(xui_rect_t){4.0f, 4.0f, 32.0f, 20.0f});
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pContentChild, 1);
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pContentButton, pContentChild);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "content child attach");
	tContentChildWorld = xuiWidgetGetWorldRect(pContentChild);
	XUI_TEST_CHECK(xuiHitTest(pContext,
		tContentChildWorld.fX + tContentChildWorld.fW * 0.5f,
		tContentChildWorld.fY + tContentChildWorld.fH * 0.5f,
		XUI_WIDGET_HIT_DEFAULT) == pContentChild,
		"plain button content child receives pointer target");
	iRet = __xuiButtonTestClickAt(pContext,
		tContentChildWorld.fX + tContentChildWorld.fW * 0.5f,
		tContentChildWorld.fY + tContentChildWorld.fH * 0.5f);
	XUI_TEST_CHECK(iRet == XUI_OK && iContentClickCount == 1,
		"plain content child click bubbles to button");
	iRet = xuiWidgetSetEventHandler(pContentChild, XUI_EVENT_POINTER_DOWN,
		__xuiButtonTestConsumePointer, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pContentChild,
		XUI_EVENT_POINTER_UP, __xuiButtonTestConsumePointer, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pContentChild,
		XUI_EVENT_POINTER_CLICK, __xuiButtonTestConsumePointer, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "interactive content child handlers");
	iRet = __xuiButtonTestClickAt(pContext,
		tContentChildWorld.fX + tContentChildWorld.fW * 0.5f,
		tContentChildWorld.fY + tContentChildWorld.fH * 0.5f);
	XUI_TEST_CHECK(iRet == XUI_OK && iContentClickCount == 1 &&
		xuiGetPointerCapture(pContext) == NULL,
		"interactive content child suppresses button activation");
	iRet = xuiSetFocusWidget(pContext, pContentChild);
	if ( iRet == XUI_OK ) iRet = xuiInputKeyDown(pContext, XUI_KEY_SPACE, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputKeyUp(pContext, XUI_KEY_SPACE, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && iContentClickCount == 1,
		"focused content child space does not activate button");
	xuiWidgetDestroy(pContentButton);
	pContentButton = NULL;
	pContentChild = NULL;

	iRet = xuiInputPointerMove(pContext, 40.0f, 35.0f, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "pointer move");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "dispatch move");
	XUI_TEST_CHECK((xuiButtonGetState(pButton) & XUI_WIDGET_STATE_HOVER) != 0, "hover state");
	iRet = xuiInputPointerDown(pContext, 40, 35, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pButton,
		"button captures mouse before transfer");
	iRet = xuiSetPointerCapture(pContext, pRoot);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pRoot,
		"transfer button mouse capture to root");
	iRet = xuiInputPointerUp(pContext, 40, 35, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiButtonGetClickCount(pButton) == 0 && iClickCount == 0,
		"release inside after capture transfer cannot click button");
	XUI_TEST_CHECK(xuiReleasePointerCapture(pContext, pRoot) == XUI_OK, "release root mouse capture");

	iRet = xuiInputPointerDown(pContext, 40.0f, 35.0f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "pointer down");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "dispatch down");
	XUI_TEST_CHECK(xuiGetPointerCapture(pContext) == pButton, "pointer capture");
	XUI_TEST_CHECK((xuiButtonGetState(pButton) & XUI_WIDGET_STATE_ACTIVE) != 0, "active state");
	XUI_TEST_CHECK(xuiWidgetGetStateId(pButton) == XUI_WIDGET_STATE_ACTIVE, "active visual state");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "active render prepare");
	XUI_TEST_CHECK(xuiWidgetGetCacheSurface(pButton, xuiWidgetGetStateId(pButton)) != NULL, "active cache surface");
	iRet = xuiInputPointerUp(pContext, 40.0f, 35.0f, XUI_POINTER_BUTTON_LEFT, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "pointer up");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "dispatch up");
	XUI_TEST_CHECK(xuiGetPointerCapture(pContext) == NULL, "capture release");
	XUI_TEST_CHECK(xuiButtonGetClickCount(pButton) == 1 && iClickCount == 1, "click count");
	iRet = xuiInputPointerDownEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH,
		40, 35, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH) == pButton,
		"first touch owns button press");
	iRet = xuiInputPointerDownEx(pContext, 502u, XUI_POINTER_TYPE_TOUCH,
		40, 35, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUpEx(pContext, 502u,
		XUI_POINTER_TYPE_TOUCH, 40, 35, XUI_POINTER_BUTTON_LEFT, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiButtonGetClickCount(pButton) == 1 &&
		iClickCount == 1 &&
		xuiGetPointerCaptureEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH) == pButton &&
		(xuiButtonGetState(pButton) & XUI_WIDGET_STATE_ACTIVE) != 0,
		"unrelated touch cannot click or release button press");
	iRet = xuiInputPointerUpEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH,
		40, 35, XUI_POINTER_BUTTON_LEFT, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiButtonGetClickCount(pButton) == 2 &&
		iClickCount == 2 &&
		xuiGetPointerCaptureEx(pContext, 501u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"owning touch completes one button click");
	iRet = xuiButtonClearPatch(pButton, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "clear patch");
	iRet = xuiButtonSetBadgeVisible(pButton, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "hide badge");
	iRet = xuiButtonSetColors(
		pButton,
		XUI_COLOR_RGBA(210, 60, 72, 255),
		XUI_COLOR_RGBA(224, 86, 96, 255),
		XUI_COLOR_RGBA(172, 42, 54, 255),
		XUI_COLOR_RGBA(255, 222, 80, 255),
		XUI_COLOR_RGBA(150, 156, 166, 130));
	XUI_TEST_CHECK(iRet == XUI_OK, "focus colors");
	iRet = xuiInputPointerMove(pContext, 220.0f, 100.0f, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "pointer move out");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "dispatch move out");
	XUI_TEST_CHECK((xuiButtonGetState(pButton) & XUI_WIDGET_STATE_FOCUS) != 0, "focus state after click");
	XUI_TEST_CHECK((xuiButtonGetState(pButton) & XUI_WIDGET_STATE_HOVER) == 0, "hover cleared after move out");
	XUI_TEST_CHECK(xuiWidgetGetStateId(pButton) == XUI_WIDGET_STATE_FOCUS, "focus visual state");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "focus render prepare");
	pFocusSurface = xuiWidgetGetCacheSurface(pButton, XUI_WIDGET_STATE_FOCUS);
	XUI_TEST_CHECK(pFocusSurface != NULL, "focus cache surface");
	XUI_TEST_CHECK(pFocusSurface->iFillCount > 0, "focus cache fill");
	XUI_TEST_CHECK(pFocusSurface->iLastFillColor == XUI_COLOR_RGBA(210, 60, 72, 255), "focus cache uses normal fill");

	iRet = xuiButtonSetSelectable(pButton, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "selectable");
	iRet = xuiButtonSetSelected(pButton, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiButtonIsSelected(pButton), "selected");
	XUI_TEST_CHECK((xuiButtonGetState(pButton) & XUI_BUTTON_STATE_CHECKED) != 0, "checked state");
	XUI_TEST_CHECK(xuiWidgetGetStateId(pButton) ==
		(XUI_BUTTON_STATE_CHECKED | XUI_WIDGET_STATE_FOCUS),
		"focused checked button keeps focus visual state");

	iRet = xuiSetFocusWidget(pContext, pButton);
	XUI_TEST_CHECK(iRet == XUI_OK, "focus");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_SPACE, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "space down");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "dispatch space down");
	XUI_TEST_CHECK((xuiButtonGetState(pButton) & XUI_WIDGET_STATE_ACTIVE) != 0, "keyboard active");
	iRet = xuiInputKeyUp(pContext, XUI_KEY_SPACE, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "space up");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "dispatch space up");
	XUI_TEST_CHECK(xuiButtonGetClickCount(pButton) == 3 && iClickCount == 3, "keyboard click");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_SPACE, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "space down before blur");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && (xuiButtonGetState(pButton) & XUI_WIDGET_STATE_ACTIVE) != 0,
	               "active before blur");
	iRet = xuiSetFocusWidget(pContext, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "clear focus during keyboard press");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && (xuiButtonGetState(pButton) & XUI_WIDGET_STATE_ACTIVE) == 0,
	               "blur cancels keyboard active");
	iRet = xuiInputKeyUp(pContext, XUI_KEY_SPACE, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "space up after blur");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiButtonGetClickCount(pButton) == 3 && iClickCount == 3,
	               "blurred keyboard press does not click");
	iRet = xuiButtonSetIconLayout(pButton, XUI_BUTTON_ICON_LEFT, NAN, 4.0f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject nan icon size");
	iRet = xuiButtonSetIconLayout(pButton, XUI_BUTTON_ICON_LEFT, FLT_MAX, 4.0f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject out-of-range icon size");
	iRet = xuiButtonSetStateVisual(pButton, 0, XUI_COLOR_WHITE, INFINITY, XUI_COLOR_RGBA(0, 0, 0, 255));
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject infinite state border");
	iRet = xuiButtonSetBorder(pButton, NAN, XUI_COLOR_RGBA(0, 0, 0, 255));
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject nan border");
	iRet = xuiButtonSetBadgeOffset(pButton, INFINITY, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject infinite badge offset");
	iRet = xuiButtonSetBadgeOffset(pButton, FLT_MAX, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject out-of-range badge offset");
	iRet = xuiButtonSetBadgeSize(pButton, NAN);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject nan badge size");
	tPatch.tSlice.fLeft = -1;
	iRet = xuiButtonSetPatch(pButton, 0, &tPatch);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject negative patch slice");
	tPatch.tSlice.fLeft = 8.0f;
	tPatch.tSrc.fW = -1;
	iRet = xuiButtonSetPatch(pButton, 0, &tPatch);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject negative patch source width");
	tPatch.tSrc.fW = 32.0f;
	tPatch.tSrc.fX = NAN;
	iRet = xuiButtonSetPatch(pButton, 0, &tPatch);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject nan patch source position");

	iRet = xuiButtonCreate(pContext, &pDestroyButton, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pDestroyButton != NULL, "destroy callback button create");
	iRet = xuiWidgetAddChild(pRoot, pDestroyButton);
	if ( iRet == XUI_OK ) iRet = xuiButtonSetClick(pDestroyButton, __xuiButtonTestDestroyClick, &iDestroyClickCount);
	if ( iRet == XUI_OK ) iRet = xuiSetFocusWidget(pContext, pDestroyButton);
	if ( iRet == XUI_OK ) iRet = xuiInputKeyDown(pContext, XUI_KEY_SPACE, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputKeyUp(pContext, XUI_KEY_SPACE, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && iDestroyClickCount == 1,
		"space click callback may destroy button");
	pDestroyButton = NULL;

	iRet = xuiWidgetSetEnabled(pButton, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "disable");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiWidgetGetStateId(pButton) == XUI_WIDGET_STATE_DISABLED,
		"disabled state change synchronizes visual state");
	XUI_TEST_CHECK((xuiButtonGetState(pButton) & XUI_WIDGET_STATE_DISABLED) != 0, "disabled state");
	iRet = xuiWidgetSetEnabled(pButton, 1);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEnabled(pRoot, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiWidgetGetStateId(pButton) == XUI_WIDGET_STATE_DISABLED,
		"ancestor disable synchronizes button visual state");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "disabled render prepare");
	tRect = xuiWidgetGetRect(pButton);
	XUI_TEST_CHECK(tRect.fX == 20.0f && tRect.fY == 20.0f && tRect.fW == 120.0f && tRect.fH == 38.0f, "button rect stable");

cleanup:
	if (pFont) xuiFontReleaseChecked(pFont);
	if ( pIcon != NULL ) {
		tState.hooks.surfaceDestroy(&tState.hooks, pIcon);
	}
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	if ( iFailed ) {
		return 1;
	}
	printf("xui_button_test passed\n");
	return 0;
}
