#include "xui_test_recorder.h"
#include "xui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_label_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

#define XUI_TEST_SURFACE_MAGIC 0x4c535552u
#define XUI_TEST_DRAW_MAGIC 0x4c445257u
#define XUI_TEST_FONT_MAGIC 0x4c464f4eu

struct xui_surface_t {
	xui_owned_resource_t owned;
	uint32_t iMagic;
	xui_surface_desc_t tDesc;
	uint32_t iGeneration;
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

typedef struct xui_label_test_state_t {
	xui_test_hooks_t hooks;
	int iDrawTextCount;
	int iFontMetricCount;
	int iTextDrawCount;
	int iCommandCount;
	int iUnsizedDrawCount;
	int iLastTextSize;
	xui_widget pDestroyWhileMeasuring;
	uint32_t iLastColor;
	uint32_t iLastFlags;
	xui_rect_t tLastRect;
	char sLastText[128];
} xui_label_test_state_t;

static xui_label_test_state_t* __xuiLabelTestState(xui_test_hooks hooks)
{
	return (hooks != NULL) ? (xui_label_test_state_t*)hooks->pUser : NULL;
}

static int __xuiLabelTestSurfaceValid(xui_surface pSurface)
{
	return (pSurface != NULL) && (pSurface->iMagic == XUI_TEST_SURFACE_MAGIC);
}

static int __xuiLabelTestDrawValid(xui_draw_context pDraw)
{
	return (pDraw != NULL) && (pDraw->iMagic == XUI_TEST_DRAW_MAGIC) && __xuiLabelTestSurfaceValid(pDraw->pTarget);
}

static int __xuiLabelTestFontValid(xui_font pFont)
{
	return (pFont != NULL) && (pFont->iMagic == XUI_TEST_FONT_MAGIC);
}

static xui_style_value_t __xuiLabelTestColor(uint32_t iColor)
{
	xui_style_value_t tValue;

	memset(&tValue, 0, sizeof(tValue));
	tValue.iSize = sizeof(tValue);
	tValue.iType = XUI_STYLE_VALUE_COLOR;
	tValue.iColor = iColor;
	return tValue;
}

static xui_style_value_t __xuiLabelTestInt(int iValue)
{
	xui_style_value_t tValue;

	memset(&tValue, 0, sizeof(tValue));
	tValue.iSize = sizeof(tValue);
	tValue.iType = XUI_STYLE_VALUE_INT;
	tValue.iInt = iValue;
	return tValue;
}

static xui_style_value_t __xuiLabelTestBool(int bValue)
{
	xui_style_value_t tValue;

	memset(&tValue, 0, sizeof(tValue));
	tValue.iSize = sizeof(tValue);
	tValue.iType = XUI_STYLE_VALUE_BOOL;
	tValue.iInt = bValue ? 1 : 0;
	return tValue;
}

static xui_style_value_t __xuiLabelTestFloat(float fValue)
{
	xui_style_value_t tValue;

	memset(&tValue, 0, sizeof(tValue));
	tValue.iSize = sizeof(tValue);
	tValue.iType = XUI_STYLE_VALUE_FLOAT;
	tValue.fFloat = fValue;
	return tValue;
}

static xui_style_value_t __xuiLabelTestString(const char* sText)
{
	xui_style_value_t tValue;

	memset(&tValue, 0, sizeof(tValue));
	tValue.iSize = sizeof(tValue);
	tValue.iType = XUI_STYLE_VALUE_STRING;
	tValue.sText = sText;
	return tValue;
}

static xui_style_value_t __xuiLabelTestToken(const char* sText)
{
	xui_style_value_t tValue;

	memset(&tValue, 0, sizeof(tValue));
	tValue.iSize = sizeof(tValue);
	tValue.iType = XUI_STYLE_VALUE_TOKEN;
	tValue.sText = sText;
	return tValue;
}

static xui_style_property_t __xuiLabelTestProp(const char* sName, xui_style_value_t tValue)
{
	xui_style_property_t tProp;

	memset(&tProp, 0, sizeof(tProp));
	tProp.iSize = sizeof(tProp);
	tProp.sName = sName;
	tProp.tValue = tValue;
	return tProp;
}

static xui_style_desc_t __xuiLabelTestStyle(const xui_style_property_t* pProps, int iCount)
{
	xui_style_desc_t tStyle;

	memset(&tStyle, 0, sizeof(tStyle));
	tStyle.iSize = sizeof(tStyle);
	tStyle.pProperties = pProps;
	tStyle.iPropertyCount = iCount;
	return tStyle;
}

static int __xuiLabelTestClipboardSetText(xui_test_hooks hooks, const char* sText)
{
	(void)hooks;
	(void)sText;
	return XUI_OK;
}

static int __xuiLabelTestClipboardGetText(xui_test_hooks hooks, char* sText, int iCapacity)
{
	(void)hooks;
	if ( (sText != NULL) && (iCapacity > 0) ) {
		sText[0] = '\0';
	}
	return 0;
}

static int __xuiLabelTestImeGetEnabled(xui_test_hooks hooks)
{
	(void)hooks;
	return 0;
}

static int __xuiLabelTestImeSetEnabled(xui_test_hooks hooks, int bEnabled)
{
	(void)hooks;
	(void)bEnabled;
	return XUI_OK;
}

static int __xuiLabelTestImeSetCandidateRect(xui_test_hooks hooks, xui_rect_t tRect)
{
	(void)hooks;
	(void)tRect;
	return XUI_OK;
}

static int __xuiLabelTestSurfaceCreate(xui_test_hooks hooks, xui_surface* ppSurface, const xui_surface_desc_t* pDesc)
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

static int __xuiLabelTestSurfaceCreateRGBA(xui_test_hooks hooks, xui_surface* ppSurface, int iWidth, int iHeight, const void* pPixels, int iStride, uint32_t iFlags)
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
	return __xuiLabelTestSurfaceCreate(hooks, ppSurface, &tDesc);
}

static int __xuiLabelTestSurfaceLoadFile(xui_test_hooks hooks, xui_surface* ppSurface, const char* sPath, uint32_t iFlags)
{
	(void)hooks;
	(void)ppSurface;
	(void)sPath;
	(void)iFlags;
	return XUI_ERROR_UNSUPPORTED;
}

static int __xuiLabelTestSurfaceLoadMemory(xui_test_hooks hooks, xui_surface* ppSurface, const void* pData, int iSize, uint32_t iFlags)
{
	(void)hooks;
	(void)ppSurface;
	(void)pData;
	(void)iSize;
	(void)iFlags;
	return XUI_ERROR_UNSUPPORTED;
}

static int __xuiLabelTestSurfaceUpdateRGBA(xui_test_hooks hooks, xui_surface pSurface, xui_rect_i_t tRect, const void* pPixels, int iStride)
{
	(void)hooks;
	(void)tRect;
	(void)pPixels;
	(void)iStride;
	if ( !__xuiLabelTestSurfaceValid(pSurface) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSurface->iGeneration++;
	return XUI_OK;
}

static int __xuiLabelTestSurfaceReadRGBA(xui_test_hooks hooks, xui_surface pSurface, void* pPixels, int iStride)
{
	(void)hooks;
	if ( !__xuiLabelTestSurfaceValid(pSurface) || (pPixels == NULL) || (iStride <= 0) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return XUI_OK;
}

static int __xuiLabelTestSurfaceGetDesc(xui_test_hooks hooks, xui_surface pSurface, xui_surface_desc_t* pDesc)
{
	(void)hooks;
	if ( !__xuiLabelTestSurfaceValid(pSurface) || (pDesc == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*pDesc = pSurface->tDesc;
	return XUI_OK;
}

static int __xuiLabelTestSurfaceDraw(xui_test_hooks hooks, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags)
{
	(void)hooks;
	(void)tSrc;
	(void)tDst;
	(void)iColor;
	(void)iFlags;
	return __xuiLabelTestSurfaceValid(pSurface) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiLabelTestSurfaceClear(xui_test_hooks hooks, xui_surface pTarget, uint32_t iColor)
{
	(void)hooks;
	(void)iColor;
	if ( !__xuiLabelTestSurfaceValid(pTarget) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pTarget->iGeneration++;
	return XUI_OK;
}

static int __xuiLabelTestSurfaceClearRect(xui_test_hooks hooks, xui_surface pTarget, xui_rect_t tRect, uint32_t iColor)
{
	(void)tRect;
	return __xuiLabelTestSurfaceClear(hooks, pTarget, iColor);
}

static int __xuiLabelTestSurfaceDrawTo(xui_test_hooks hooks, xui_surface pTarget, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags)
{
	(void)hooks;
	(void)tSrc;
	(void)tDst;
	(void)iColor;
	(void)iFlags;
	if ( !__xuiLabelTestSurfaceValid(pTarget) || !__xuiLabelTestSurfaceValid(pSurface) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pTarget->iGeneration++;
	return XUI_OK;
}

static int __xuiLabelTestSurfaceDrawQuad(xui_test_hooks hooks, xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags)
{
	(void)hooks;
	(void)pVertices;
	(void)iFlags;
	return __xuiLabelTestSurfaceValid(pSurface) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiLabelTestSurfaceDrawQuadTo(xui_test_hooks hooks, xui_surface pTarget, xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags)
{
	(void)hooks;
	(void)pVertices;
	(void)iFlags;
	if ( !__xuiLabelTestSurfaceValid(pTarget) || !__xuiLabelTestSurfaceValid(pSurface) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pTarget->iGeneration++;
	return XUI_OK;
}

static int __xuiLabelTestSurfaceGetSampler(xui_test_hooks hooks, xui_surface pSurface, xui_surface_sampler_t* pSampler)
{
	(void)hooks;
	if ( !__xuiLabelTestSurfaceValid(pSurface) || (pSampler == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSampler->iMinFilter = XUI_SURFACE_FILTER_NEAREST;
	pSampler->iMagFilter = XUI_SURFACE_FILTER_NEAREST;
	pSampler->iWrapS = XUI_SURFACE_WRAP_CLAMP;
	pSampler->iWrapT = XUI_SURFACE_WRAP_CLAMP;
	return XUI_OK;
}

static int __xuiLabelTestSurfaceSetSampler(xui_test_hooks hooks, xui_surface pSurface, const xui_surface_sampler_t* pSampler)
{
	(void)hooks;
	(void)pSampler;
	return __xuiLabelTestSurfaceValid(pSurface) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiLabelTestSurfaceGetGeneration(xui_test_hooks hooks, xui_surface pSurface, uint32_t* pGeneration)
{
	(void)hooks;
	if ( !__xuiLabelTestSurfaceValid(pSurface) || (pGeneration == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*pGeneration = pSurface->iGeneration;
	return XUI_OK;
}

static void __xuiLabelTestSurfaceDestroy(xui_test_hooks hooks, xui_surface pSurface)
{
	(void)hooks;
	if ( !__xuiLabelTestSurfaceValid(pSurface) ) {
		return;
	}
	pSurface->iMagic = 0;
	xuiSurfaceReleaseChecked(pSurface);
}

static int __xuiLabelTestShapeOk(xui_test_hooks hooks, xui_surface pTarget)
{
	(void)hooks;
	return __xuiLabelTestSurfaceValid(pTarget) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiLabelTestShapePoint(xui_test_hooks hooks, xui_surface pTarget, float fX, float fY, float fSize, uint32_t iColor)
{
	(void)fX;
	(void)fY;
	(void)fSize;
	(void)iColor;
	return __xuiLabelTestShapeOk(hooks, pTarget);
}

static int __xuiLabelTestShapeLine(xui_test_hooks hooks, xui_surface pTarget, float fX0, float fY0, float fX1, float fY1, float fWidth, uint32_t iColor)
{
	(void)fX0;
	(void)fY0;
	(void)fX1;
	(void)fY1;
	(void)fWidth;
	(void)iColor;
	return __xuiLabelTestShapeOk(hooks, pTarget);
}

static int __xuiLabelTestShapeTriangleFill(xui_test_hooks hooks, xui_surface pTarget, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, uint32_t iColor)
{
	(void)tA;
	(void)tB;
	(void)tC;
	(void)iColor;
	return __xuiLabelTestShapeOk(hooks, pTarget);
}

static int __xuiLabelTestShapeTriangleStroke(xui_test_hooks hooks, xui_surface pTarget, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, float fWidth, uint32_t iColor)
{
	(void)tA;
	(void)tB;
	(void)tC;
	(void)fWidth;
	(void)iColor;
	return __xuiLabelTestShapeOk(hooks, pTarget);
}

static int __xuiLabelTestShapeRectFill(xui_test_hooks hooks, xui_surface pTarget, xui_rect_t tRect, uint32_t iColor)
{
	(void)tRect;
	(void)iColor;
	return __xuiLabelTestShapeOk(hooks, pTarget);
}

static int __xuiLabelTestShapeRectStroke(xui_test_hooks hooks, xui_surface pTarget, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	(void)tRect;
	(void)fWidth;
	(void)iColor;
	return __xuiLabelTestShapeOk(hooks, pTarget);
}

static int __xuiLabelTestShapeCircleFill(xui_test_hooks hooks, xui_surface pTarget, float fX, float fY, float fRadius, uint32_t iColor)
{
	(void)fX;
	(void)fY;
	(void)fRadius;
	(void)iColor;
	return __xuiLabelTestShapeOk(hooks, pTarget);
}

static int __xuiLabelTestShapeCircleStroke(xui_test_hooks hooks, xui_surface pTarget, float fX, float fY, float fRadius, float fWidth, uint32_t iColor)
{
	(void)fX;
	(void)fY;
	(void)fRadius;
	(void)fWidth;
	(void)iColor;
	return __xuiLabelTestShapeOk(hooks, pTarget);
}



static int __xuiLabelTestFontCreate(xui_test_hooks hooks, xui_font* ppFont, float fSize)
{
	xui_font pFont;

	if ( ppFont == NULL ) {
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
	pFont->fSize = (fSize > 0.0f) ? fSize : 16.0f;
	*ppFont = pFont;
	return XUI_OK;
}

static int __xuiLabelTestFontLoadFile(xui_test_hooks hooks, xui_font* ppFont, const char* sPath, float fSize, uint32_t iFlags)
{
	(void)hooks;
	(void)sPath;
	(void)iFlags;
	return __xuiLabelTestFontCreate(hooks, ppFont, fSize);
}

static int __xuiLabelTestFontLoadMemory(xui_test_hooks hooks, xui_font* ppFont, const void* pData, int iSize, float fSize, uint32_t iFlags)
{
	(void)hooks;
	(void)pData;
	(void)iSize;
	(void)iFlags;
	return __xuiLabelTestFontCreate(hooks, ppFont, fSize);
}

static int __xuiLabelTestFontGetMetrics(xui_test_hooks hooks, xui_font pFont, xui_font_metrics_t* pMetrics)
{
	xui_label_test_state_t* pState = __xuiLabelTestState(hooks);
	if ( !__xuiLabelTestFontValid(pFont) || (pMetrics == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pState != NULL ) ++pState->iFontMetricCount;
	if ( pState != NULL && pState->pDestroyWhileMeasuring != NULL ) {
		xui_widget pLabel = pState->pDestroyWhileMeasuring;
		pState->pDestroyWhileMeasuring = NULL;
		xuiWidgetDestroy(pLabel);
	}
	memset(pMetrics, 0, sizeof(*pMetrics));
	pMetrics->fSize = pFont->fSize;
	pMetrics->fAscent = pFont->fSize * 0.8f;
	pMetrics->fDescent = pFont->fSize * 0.2f;
	pMetrics->fLineGap = 0.0f;
	pMetrics->fLineHeight = pFont->fSize;
	return XUI_OK;
}

static void __xuiLabelTestFontDestroy(xui_test_hooks hooks, xui_font pFont)
{
	(void)hooks;
	if ( !__xuiLabelTestFontValid(pFont) ) {
		return;
	}
	pFont->iMagic = 0;
	xuiFontReleaseChecked(pFont);
}

static int __xuiLabelTestTextMeasure(xui_test_hooks hooks, const xui_text_item_t* pTextItem, xui_vec2_t* pSize)
{
    xui_font pFont = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->pFont : NULL;
    const char* sText = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->sText : NULL;

	size_t iLen;

	(void)hooks;
	if ( !__xuiLabelTestFontValid(pFont) || (pSize == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( sText == NULL ) {
		sText = "";
	}
	iLen = strlen(sText);
	pSize->fX = (float)iLen * pFont->fSize * 0.5f;
	pSize->fY = pFont->fSize;
	return XUI_OK;
}

static int shapeLabel(xui_test_hooks hooks, const xui_text_item_t* item, xui_text_shape_t* shape)
{
	(void)hooks;
	const float height = item->pFont->fSize;
	int count = item->iTextSize < 0 ? (int)strlen(item->sText) : item->iTextSize;
	*shape = (xui_text_shape_t){.iSize = sizeof(*shape), .iTextSize = count, .iFlags = item->iFlags,
		.fLineHeight = height, .fHeight = height, .fAscent = height * .8f, .fDescent = height * .2f};
	if ( !count ) return XUI_OK;
	shape->pClusters = xrtCalloc(count, sizeof(*shape->pClusters));
	if ( !shape->pClusters ) return XUI_ERROR_OUT_OF_MEMORY;
	for ( int i = 0; i < count; ) {
		int start = i++;
		while ( i < count && (item->sText[i] & 0xc0) == 0x80 ) ++i;
		xui_text_cluster_t* cluster = &shape->pClusters[shape->iClusterCount++];
		*cluster = (xui_text_cluster_t){.iSize = sizeof(*cluster), .iTextStart = start, .iTextEnd = i,
			.fAdvance = height * .5f};
		shape->fWidth += cluster->fAdvance;
	}
	return XUI_OK;
}

static int __xuiLabelTestTextDraw(xui_test_hooks hooks, xui_surface pTarget, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags)
{
    xui_font pFont = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->pFont : NULL;
    const char* sText = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->sText : NULL;

	xui_label_test_state_t* pState;

	(void)pTarget;
	(void)pFont;
	(void)sText;
	(void)tRect;
	(void)iColor;
	(void)iFlags;
	pState = __xuiLabelTestState(hooks);
	if ( pState != NULL ) {
		pState->iTextDrawCount++;
	}
	return XUI_OK;
}

static int __xuiLabelTestDrawBegin(xui_test_hooks hooks, xui_draw_context* ppDraw, xui_surface pTarget)
{
	xui_draw_context pDraw;

	(void)hooks;
	if ( (ppDraw == NULL) || !__xuiLabelTestSurfaceValid(pTarget) ) {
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

static int __xuiLabelTestDrawEnd(xui_test_hooks hooks, xui_draw_context pDraw)
{
	(void)hooks;
	if ( !__xuiLabelTestDrawValid(pDraw) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pDraw->iMagic = 0;
	xuiDrawReleaseChecked(pDraw);
	return XUI_OK;
}

static int __xuiLabelTestDrawClearRect(xui_test_hooks hooks, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	(void)hooks;
	(void)tRect;
	(void)iColor;
	return __xuiLabelTestDrawValid(pDraw) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiLabelTestDrawSurface(xui_test_hooks hooks, xui_draw_context pDraw, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags)
{
	(void)hooks;
	(void)tSrc;
	(void)tDst;
	(void)iColor;
	(void)iFlags;
	return (__xuiLabelTestDrawValid(pDraw) && __xuiLabelTestSurfaceValid(pSurface)) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiLabelTestDrawSurfaceQuad(xui_test_hooks hooks, xui_draw_context pDraw, xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags)
{
	(void)hooks;
	(void)pVertices;
	(void)iFlags;
	return (__xuiLabelTestDrawValid(pDraw) && __xuiLabelTestSurfaceValid(pSurface)) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiLabelTestDrawPath(xui_test_hooks hooks, xui_draw_context pDraw, const xui_path_command_t* pCommands, int iCommandCount, const xui_path_style_t* pStyle, float fTolerance)
{
	(void)hooks;
	(void)pCommands;
	(void)iCommandCount;
	(void)pStyle;
	(void)fTolerance;
	return __xuiLabelTestDrawValid(pDraw) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiLabelTestDrawSvgPath(xui_test_hooks hooks, xui_draw_context pDraw, const char* sPath, xui_rect_t tViewBox, xui_rect_t tTarget, const xui_path_style_t* pStyle, float fTolerance)
{
	(void)hooks;
	(void)sPath;
	(void)tViewBox;
	(void)tTarget;
	(void)pStyle;
	(void)fTolerance;
	return __xuiLabelTestDrawValid(pDraw) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiLabelTestDrawPoint(xui_test_hooks hooks, xui_draw_context pDraw, float fX, float fY, float fSize, uint32_t iColor)
{
	(void)hooks;
	(void)fX;
	(void)fY;
	(void)fSize;
	(void)iColor;
	return __xuiLabelTestDrawValid(pDraw) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiLabelTestDrawLine(xui_test_hooks hooks, xui_draw_context pDraw, float fX0, float fY0, float fX1, float fY1, float fWidth, uint32_t iColor)
{
	(void)hooks;
	(void)fX0;
	(void)fY0;
	(void)fX1;
	(void)fY1;
	(void)fWidth;
	(void)iColor;
	return __xuiLabelTestDrawValid(pDraw) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiLabelTestDrawTriangleFill(xui_test_hooks hooks, xui_draw_context pDraw, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, uint32_t iColor)
{
	(void)hooks;
	(void)tA;
	(void)tB;
	(void)tC;
	(void)iColor;
	return __xuiLabelTestDrawValid(pDraw) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiLabelTestDrawTriangleStroke(xui_test_hooks hooks, xui_draw_context pDraw, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, float fWidth, uint32_t iColor)
{
	(void)hooks;
	(void)tA;
	(void)tB;
	(void)tC;
	(void)fWidth;
	(void)iColor;
	return __xuiLabelTestDrawValid(pDraw) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiLabelTestDrawRectFill(xui_test_hooks hooks, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	(void)hooks;
	(void)tRect;
	(void)iColor;
	return __xuiLabelTestDrawValid(pDraw) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiLabelTestDrawRectStroke(xui_test_hooks hooks, xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	(void)hooks;
	(void)tRect;
	(void)fWidth;
	(void)iColor;
	return __xuiLabelTestDrawValid(pDraw) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiLabelTestDrawCircleFill(xui_test_hooks hooks, xui_draw_context pDraw, float fX, float fY, float fRadius, uint32_t iColor)
{
	(void)hooks;
	(void)fX;
	(void)fY;
	(void)fRadius;
	(void)iColor;
	return __xuiLabelTestDrawValid(pDraw) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiLabelTestDrawCircleStroke(xui_test_hooks hooks, xui_draw_context pDraw, float fX, float fY, float fRadius, float fWidth, uint32_t iColor)
{
	(void)hooks;
	(void)fX;
	(void)fY;
	(void)fRadius;
	(void)fWidth;
	(void)iColor;
	return __xuiLabelTestDrawValid(pDraw) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}



static int __xuiLabelTestDrawText(xui_test_hooks hooks, xui_draw_context pDraw, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags)
{
    xui_font pFont = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->pFont : NULL;
    const char* sText = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->sText : NULL;

	xui_label_test_state_t* pState;

	if ( !__xuiLabelTestDrawValid(pDraw) || !__xuiLabelTestFontValid(pFont) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState = __xuiLabelTestState(hooks);
	if ( pState != NULL ) {
		int iCopySize = 0;

		pState->iDrawTextCount++;
		pState->iLastColor = iColor;
		pState->iLastFlags = iFlags;
		pState->tLastRect = tRect;
		pState->iLastTextSize = (pTextItem != NULL) ? pTextItem->iTextSize : -1;
		if ( pState->iLastTextSize < 0 ) pState->iUnsizedDrawCount++;
		if ( sText != NULL ) {
			iCopySize = (pState->iLastTextSize >= 0) ? pState->iLastTextSize : (int)strlen(sText);
			if ( iCopySize >= (int)sizeof(pState->sLastText) ) iCopySize = (int)sizeof(pState->sLastText) - 1;
			memcpy(pState->sLastText, sText, (size_t)iCopySize);
		}
		pState->sLastText[iCopySize] = '\0';
	}
	return XUI_OK;
}

static int __xuiLabelTestZstdDecompress(xui_test_hooks hooks, void* pOutput, int iOutputCapacity, const void* pInput, int iInputSize, int* pOutputSize)
{
	(void)hooks;
	(void)pInput;
	(void)iInputSize;
	if ( (pOutput == NULL) || (iOutputCapacity <= 0) || (pOutputSize == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(pOutput, 0, (size_t)iOutputCapacity);
	*pOutputSize = iOutputCapacity;
	return XUI_OK;
}

static xui_test_hooks_t __xuiLabelTestHooks(xui_label_test_state_t* pState)
{
	xui_test_hooks_t hooks;

	memset(&hooks, 0, sizeof(hooks));


	hooks.pUser = pState;

	hooks.clipboardSetText = __xuiLabelTestClipboardSetText;
	hooks.clipboardGetText = __xuiLabelTestClipboardGetText;
	hooks.imeGetEnabled = __xuiLabelTestImeGetEnabled;
	hooks.imeSetEnabled = __xuiLabelTestImeSetEnabled;
	hooks.imeSetCandidateRect = __xuiLabelTestImeSetCandidateRect;
	hooks.surfaceCreate = __xuiLabelTestSurfaceCreate;
	hooks.surfaceCreateRGBA = __xuiLabelTestSurfaceCreateRGBA;
	hooks.zstdDecompress = __xuiLabelTestZstdDecompress;
	hooks.surfaceLoadFile = __xuiLabelTestSurfaceLoadFile;
	hooks.surfaceLoadMemory = __xuiLabelTestSurfaceLoadMemory;
	hooks.surfaceUpdateRGBA = __xuiLabelTestSurfaceUpdateRGBA;
	hooks.surfaceReadRGBA = __xuiLabelTestSurfaceReadRGBA;
	hooks.surfaceGetDesc = __xuiLabelTestSurfaceGetDesc;
	hooks.surfaceDraw = __xuiLabelTestSurfaceDraw;
	hooks.surfaceClear = __xuiLabelTestSurfaceClear;
	hooks.surfaceClearRect = __xuiLabelTestSurfaceClearRect;
	hooks.surfaceDrawTo = __xuiLabelTestSurfaceDrawTo;
	hooks.surfaceDrawQuad = __xuiLabelTestSurfaceDrawQuad;
	hooks.surfaceDrawQuadTo = __xuiLabelTestSurfaceDrawQuadTo;
	hooks.surfaceGetSampler = __xuiLabelTestSurfaceGetSampler;
	hooks.surfaceSetSampler = __xuiLabelTestSurfaceSetSampler;
	hooks.surfaceGetGeneration = __xuiLabelTestSurfaceGetGeneration;
	hooks.surfaceDestroy = __xuiLabelTestSurfaceDestroy;
	hooks.shapePoint = __xuiLabelTestShapePoint;
	hooks.shapeLine = __xuiLabelTestShapeLine;
	hooks.shapeTriangleFill = __xuiLabelTestShapeTriangleFill;
	hooks.shapeTriangleStroke = __xuiLabelTestShapeTriangleStroke;
	hooks.shapeRectFill = __xuiLabelTestShapeRectFill;
	hooks.shapeRectStroke = __xuiLabelTestShapeRectStroke;
	hooks.shapeCircleFill = __xuiLabelTestShapeCircleFill;
	hooks.shapeCircleStroke = __xuiLabelTestShapeCircleStroke;
	hooks.fontLoadFile = __xuiLabelTestFontLoadFile;
	hooks.fontLoadMemory = __xuiLabelTestFontLoadMemory;
	hooks.fontGetMetrics = __xuiLabelTestFontGetMetrics;
	hooks.fontDestroy = __xuiLabelTestFontDestroy;
	hooks.textMeasure = __xuiLabelTestTextMeasure;
	hooks.textShape = shapeLabel;
	hooks.textDraw = __xuiLabelTestTextDraw;
	hooks.drawBegin = __xuiLabelTestDrawBegin;
	hooks.drawEnd = __xuiLabelTestDrawEnd;
	hooks.drawClearRect = __xuiLabelTestDrawClearRect;
	hooks.drawSurface = __xuiLabelTestDrawSurface;
	hooks.drawSurfaceQuad = __xuiLabelTestDrawSurfaceQuad;
	hooks.drawPath = __xuiLabelTestDrawPath;
	hooks.drawSvgPath = __xuiLabelTestDrawSvgPath;
	hooks.drawPoint = __xuiLabelTestDrawPoint;
	hooks.drawLine = __xuiLabelTestDrawLine;
	hooks.drawTriangleFill = __xuiLabelTestDrawTriangleFill;
	hooks.drawTriangleStroke = __xuiLabelTestDrawTriangleStroke;
	hooks.drawRectFill = __xuiLabelTestDrawRectFill;
	hooks.drawRectStroke = __xuiLabelTestDrawRectStroke;
	hooks.drawCircleFill = __xuiLabelTestDrawCircleFill;
	hooks.drawCircleStroke = __xuiLabelTestDrawCircleStroke;
	hooks.drawText = __xuiLabelTestDrawText;
	return hooks;
}

static int __xuiLabelTestCommand(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_label_test_state_t* pState;

	(void)pWidget;
	pState = (xui_label_test_state_t*)pUser;
	if ( (pState != NULL) && (pEvent != NULL) && (pEvent->iType == XUI_EVENT_COMMAND) ) {
		pState->iCommandCount++;
	}
	return XUI_OK;
}

static int __xuiLabelTestSetTextOomPreserves(xui_widget pLabel)
{
	xallocationbudget* pBudget = NULL;
	xallocationscope tScope;
	int iRet;

	memset(&tScope, 0, sizeof(tScope));
	if ( !xrtAllocationBudgetCreate(1u, &pBudget) ) return 0;
	if ( !xrtAllocationBudgetEnter(pBudget, &tScope) ) {
		xrtAllocationBudgetFree(pBudget);
		return 0;
	}
	iRet = xuiLabelSetText(pLabel,
		"This replacement is intentionally longer than the retained label allocation.");
	(void)xrtAllocationBudgetLeave(&tScope);
	xrtAllocationBudgetFree(pBudget);
	return iRet == XUI_ERROR_OUT_OF_MEMORY && strcmp(xuiLabelGetText(pLabel), "Label migration") == 0;
}

static int __xuiLabelTestSetTextReusesCapacity(xui_widget pLabel)
{
	xallocationbudget* pBudget = NULL;
	xallocationscope tScope;
	int iRet;
	int bResult;

	memset(&tScope, 0, sizeof(tScope));
	if ( !xrtAllocationBudgetCreate(1u, &pBudget) ) return 0;
	if ( !xrtAllocationBudgetEnter(pBudget, &tScope) ) {
		xrtAllocationBudgetFree(pBudget);
		return 0;
	}
	iRet = xuiLabelSetText(pLabel, "Label migration extended");
	bResult = iRet == XUI_OK &&
		strcmp(xuiLabelGetText(pLabel), "Label migration extended") == 0;
	if ( !xrtAllocationBudgetLeave(&tScope) ) bResult = 0;
	xrtAllocationBudgetFree(pBudget);
	if ( xuiLabelSetText(pLabel, "Label migration") != XUI_OK ) return 0;
	return bResult;
}

static void __xuiLabelTestForgetWidget(void* pUser)
{
	*(xui_widget*)pUser = NULL;
}

int main(void)
{
	xui_label_test_state_t tState;
	xui_label_desc_t tDesc;
	xui_style_property_t arrProps[8];
	xui_style_desc_t tStyle;
	xui_style_value_t tTokenValue;
	xui_render_stats_t tStats;
	xui_cache_stats_t tCacheStats;
	xui_debug_widget_info_t tInfo;
	xui_accessible_node_t tAccessible;
	xui_lifetime_link_t tWatch = {0};
	xui_rect_t tWorld;
	xui_rect_t tContent;
	xui_vec2_t tMeasure;
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pLabel;
	xui_widget pOverlay;
	xui_widget_type pLabelType;
	xui_font pBodyFont;
	xui_font pHeadlineFont;
	int iRet;
	int iFailed;
	int iDrawBefore;
	int iMetricsBefore;
	int iSurfacesBefore;

	memset(&tState, 0, sizeof(tState));
	memset(&tDesc, 0, sizeof(tDesc));
	memset(&tStats, 0, sizeof(tStats));
	memset(&tCacheStats, 0, sizeof(tCacheStats));
	pContext = NULL;
	pRoot = NULL;
	pLabel = NULL;
	pOverlay = NULL;
	pBodyFont = NULL;
	pHeadlineFont = NULL;
	iFailed = 0;

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK((iRet == XUI_OK) && (pContext != NULL), "context create failed");
	tState.hooks = __xuiLabelTestHooks(&tState);
	iRet = xuiTestRecord(pContext, &tState.hooks);
	XUI_TEST_CHECK(iRet == XUI_OK, "recorder setup failed");
	iRet = xuiSetViewportSize(pContext, 320.0f, 180.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport set failed");

	iRet = tState.hooks.fontLoadMemory(&tState.hooks, &pBodyFont, "body", 4, 16.0f, XUI_FONT_FORMAT_TTF);
	XUI_TEST_CHECK((iRet == XUI_OK) && (pBodyFont != NULL), "body font create failed");
	iRet = tState.hooks.fontLoadMemory(&tState.hooks, &pHeadlineFont, "headline", 8, 24.0f, XUI_FONT_FORMAT_TTF);
	XUI_TEST_CHECK((iRet == XUI_OK) && (pHeadlineFont != NULL), "headline font create failed");
	iRet = xuiSetDefaultFont(pContext, pBodyFont);
	XUI_TEST_CHECK(iRet == XUI_OK, "default font set failed");
	iRet = xuiRegisterFont(pContext, "body", pBodyFont);
	XUI_TEST_CHECK(iRet == XUI_OK, "body font register failed");
	iRet = xuiRegisterFont(pContext, "headline", pHeadlineFont);
	XUI_TEST_CHECK(iRet == XUI_OK, "headline font register failed");

	pLabelType = xuiLabelGetType(pContext);
	XUI_TEST_CHECK((pLabelType != NULL) && (strcmp(xuiWidgetTypeGetName(pLabelType), "label") == 0), "label type register failed");

	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK((iRet == XUI_OK) && (pRoot != NULL), "root create failed");
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "root set failed");
	iRet = xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 320.0f, 180.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "root rect failed");
	iRet = xuiWidgetSetLayoutType(pRoot, XUI_LAYOUT_COLUMN);
	XUI_TEST_CHECK(iRet == XUI_OK, "root layout failed");

	tDesc.iSize = sizeof(tDesc);
	tDesc.sText = "Label migration";
	tDesc.pFont = pBodyFont;
	tDesc.iTextColor = XUI_COLOR_RGBA(10, 20, 30, 255);
	tDesc.iDisabledTextColor = XUI_COLOR_RGBA(100, 110, 120, 255);
	tDesc.iTextFlags = XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_TOP;
	tDesc.iWrapMode = XUI_TEXT_WRAP_NONE;
	tDesc.fLineGap = NAN;
	pOverlay = pRoot;
	iRet = xuiLabelCreate(pContext, &pOverlay, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pOverlay == NULL, "label descriptor rejects nan gap");
	tDesc.fLineGap = 0.0f;
	tDesc.fParagraphGap = INFINITY;
	iRet = xuiLabelCreate(pContext, &pOverlay, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pOverlay == NULL, "label descriptor rejects infinite gap");
	tDesc.fParagraphGap = 0.0f;
	iRet = xuiLabelCreate(pContext, &pLabel, &tDesc);
	XUI_TEST_CHECK((iRet == XUI_OK) && (pLabel != NULL), "label create failed");
	XUI_TEST_CHECK(xuiWidgetIsType(pLabel, pLabelType), "label type check failed");
	XUI_TEST_CHECK(strcmp(xuiLabelGetText(pLabel), "Label migration") == 0, "label text getter failed");
	XUI_TEST_CHECK(xuiLabelGetTextColor(pLabel) == XUI_COLOR_RGBA(10, 20, 30, 255), "label color getter failed");
	XUI_TEST_CHECK((xuiLabelGetTextFlags(pLabel) & XUI_TEXT_CLIP) != 0, "label clip flag failed");
	XUI_TEST_CHECK(xuiLabelGetFont(pLabel) == pBodyFont, "label font getter failed");
	XUI_TEST_CHECK(xuiLabelSetFont(pLabel, pHeadlineFont) == XUI_OK && xuiLabelGetFont(pLabel) == pHeadlineFont, "label font setter failed");
	XUI_TEST_CHECK(xuiLabelSetFont(pLabel, pBodyFont) == XUI_OK, "label font restore failed");
	XUI_TEST_CHECK(xuiLabelSetTextColor(pLabel, XUI_COLOR_RGBA(1, 2, 3, 255)) == XUI_OK &&
		xuiLabelGetTextColor(pLabel) == XUI_COLOR_RGBA(1, 2, 3, 255), "label text color setter failed");
	XUI_TEST_CHECK(xuiLabelSetTextColor(pLabel, XUI_COLOR_RGBA(10, 20, 30, 255)) == XUI_OK, "label text color restore failed");
	XUI_TEST_CHECK(xuiLabelSetDisabledTextColor(pLabel, XUI_COLOR_RGBA(4, 5, 6, 255)) == XUI_OK &&
		xuiLabelGetDisabledTextColor(pLabel) == XUI_COLOR_RGBA(4, 5, 6, 255), "label disabled color setter failed");
	XUI_TEST_CHECK(xuiLabelSetDisabledTextColor(pLabel, XUI_COLOR_RGBA(100, 110, 120, 255)) == XUI_OK, "label disabled color restore failed");
	XUI_TEST_CHECK(xuiLabelSetTextFlags(pLabel, XUI_TEXT_ALIGN_RIGHT | XUI_TEXT_ALIGN_BOTTOM) == XUI_OK &&
		(xuiLabelGetTextFlags(pLabel) & (XUI_TEXT_ALIGN_RIGHT | XUI_TEXT_ALIGN_BOTTOM | XUI_TEXT_CLIP)) ==
		(XUI_TEXT_ALIGN_RIGHT | XUI_TEXT_ALIGN_BOTTOM | XUI_TEXT_CLIP), "label flags setter failed");
	xuiWidgetClearDirty(pLabel, XUI_WIDGET_DIRTY_ALL);
	XUI_TEST_CHECK(xuiLabelSetTextFlags(pLabel,
		XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_TOP | XUI_TEXT_RTL) == XUI_OK &&
		(xuiWidgetGetDirtyFlags(pLabel) & XUI_WIDGET_DIRTY_LAYOUT) != 0,
		"label rtl change invalidates layout");
	XUI_TEST_CHECK(xuiLabelSetTextFlags(pLabel, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_TOP) == XUI_OK, "label flags restore failed");
	XUI_TEST_CHECK(xuiLabelSetWrapMode(pLabel, XUI_TEXT_WRAP_CHAR) == XUI_OK &&
		xuiLabelGetWrapMode(pLabel) == XUI_TEXT_WRAP_CHAR, "label char wrap setter failed");
	XUI_TEST_CHECK(xuiLabelSetWrapMode(pLabel, 999) == XUI_ERROR_INVALID_ARGUMENT, "label invalid wrap rejected");
	XUI_TEST_CHECK(xuiLabelSetWrapMode(pLabel, XUI_TEXT_WRAP_NONE) == XUI_OK, "label wrap restore failed");
	XUI_TEST_CHECK(xuiLabelSetUnderline(pLabel, 1) == XUI_OK && xuiLabelGetUnderline(pLabel), "label underline setter failed");
	XUI_TEST_CHECK(xuiLabelSetUnderline(pLabel, 0) == XUI_OK, "label underline restore failed");
	XUI_TEST_CHECK(xuiLabelSetLineGap(pLabel, 2.0f) == XUI_OK && xuiLabelGetLineGap(pLabel) == 2.0f, "label line gap setter failed");
	XUI_TEST_CHECK(xuiLabelSetLineGap(pLabel, NAN) == XUI_ERROR_INVALID_ARGUMENT &&
		xuiLabelSetLineGap(pLabel, INFINITY) == XUI_ERROR_INVALID_ARGUMENT, "label non-finite line gap rejected");
	XUI_TEST_CHECK(xuiLabelSetLineGap(pLabel, 0.0f) == XUI_OK, "label line gap restore failed");
	XUI_TEST_CHECK(xuiLabelSetParagraphGap(pLabel, 3.0f) == XUI_OK && xuiLabelGetParagraphGap(pLabel) == 3.0f, "label paragraph gap setter failed");
	XUI_TEST_CHECK(xuiLabelSetParagraphGap(pLabel, NAN) == XUI_ERROR_INVALID_ARGUMENT &&
		xuiLabelSetParagraphGap(pLabel, INFINITY) == XUI_ERROR_INVALID_ARGUMENT, "label non-finite paragraph gap rejected");
	XUI_TEST_CHECK(xuiLabelSetParagraphGap(pLabel, 0.0f) == XUI_OK, "label paragraph gap restore failed");
	XUI_TEST_CHECK(xuiLabelSetText(pLabel, "Prefix label") == XUI_OK, "label self-reference setup failed");
	XUI_TEST_CHECK(xuiLabelSetText(pLabel, xuiLabelGetText(pLabel) + 7) == XUI_OK &&
		strcmp(xuiLabelGetText(pLabel), "label") == 0, "label overlapping text update failed");
	XUI_TEST_CHECK(xuiLabelSetText(pLabel, NULL) == XUI_OK && strcmp(xuiLabelGetText(pLabel), "") == 0, "label null text clears failed");
	XUI_TEST_CHECK(xuiLabelSetText(pLabel, "Label migration") == XUI_OK, "label text restore failed");
	XUI_TEST_CHECK(__xuiLabelTestSetTextReusesCapacity(pLabel), "label text reuses geometric capacity");
	XUI_TEST_CHECK(__xuiLabelTestSetTextOomPreserves(pLabel), "label text OOM preserves old value");
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNodeCount(pLabel) == 1, "label accessible node count failed");
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pLabel, 0, &tAccessible) == XUI_OK &&
		tAccessible.iRole == XUI_ACCESSIBLE_ROLE_TEXT && strcmp(tAccessible.sName, "Label migration") == 0,
		"label accessible text failed");
	XUI_TEST_CHECK(xuiWidgetSetAccessibleName(pLabel, "Status caption") == XUI_OK,
		"label accessible name set failed");
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pLabel, 0, &tAccessible) == XUI_OK &&
		strcmp(tAccessible.sName, "Status caption") == 0,
		"label explicit accessible name failed");
	XUI_TEST_CHECK(xuiWidgetSetAccessibleName(pLabel, NULL) == XUI_OK,
		"label accessible name clear failed");
	iRet = xuiWidgetAddChild(pRoot, pLabel);
	XUI_TEST_CHECK(iRet == XUI_OK, "label add failed");

	iRet = xuiWidgetMeasureContent(pLabel, (xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tMeasure);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tMeasure.fX > 0.0f) && (tMeasure.fY == 16.0f), "label measure failed");
	iRet = xuiWidgetMeasureContent(pLabel, (xui_vec2_t){30.0f, 20.0f}, &tMeasure);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tMeasure.fX == 30.0f) && (tMeasure.fY == 16.0f),
		"label measure respects finite constraints");
	iMetricsBefore = tState.iFontMetricCount;
	iRet = xuiWidgetMeasureContent(pLabel, (xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tMeasure);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasure.fX > 30.0f && tMeasure.fY == 16.0f &&
		tState.iFontMetricCount == iMetricsBefore, "alternating constraints reuse the earlier measurement");
	iRet = xuiWidgetMeasureContent(pLabel, (xui_vec2_t){0.0f, 0.0f}, &tMeasure);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tMeasure.fX == 0.0f) && (tMeasure.fY == 0.0f),
		"label measure respects zero constraints");
	XUI_TEST_CHECK(tState.iFontMetricCount == iMetricsBefore, "zero by zero measurement does not touch the font");
	iRet = xuiLabelSetText(pLabel, "Label migration wraps words");
	XUI_TEST_CHECK(iRet == XUI_OK, "label text set failed");
	iRet = xuiLabelSetWrapMode(pLabel, XUI_TEXT_WRAP_WORD);
	XUI_TEST_CHECK(iRet == XUI_OK, "label wrap set failed");
	iRet = xuiWidgetMeasureContent(pLabel, (xui_vec2_t){72.0f, XUI_LAYOUT_UNBOUNDED}, &tMeasure);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tMeasure.fY > 16.0f), "label wrap measure failed");

	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout failed");
	tState.iDrawTextCount = 0;
	tState.iUnsizedDrawCount = 0;
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "render prepare failed");
	iRet = xuiGetRenderStats(pContext, &tStats);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tStats.iUpdatedCaches > 0) && (tState.iDrawTextCount > 0), "label cache render failed");
	XUI_TEST_CHECK(tState.iUnsizedDrawCount == 0 && tState.iLastTextSize >= 0, "label render uses bounded line text");
	XUI_TEST_CHECK(xuiWidgetGetCacheSurface(pLabel, xuiWidgetGetStateId(pLabel)) != NULL, "label cache surface failed");
	XUI_TEST_CHECK(tState.iLastColor == XUI_COLOR_RGBA(10, 20, 30, 255), "label render color failed");
	iRet = xuiWidgetSetEnabled(pRoot, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "parent disable failed");
	tState.iDrawTextCount = 0;
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && tState.iDrawTextCount > 0 &&
		tState.iLastColor == XUI_COLOR_RGBA(100, 110, 120, 255),
		"label inherited disabled color failed");
	tAccessible.iSize = sizeof(tAccessible);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pLabel, 0, &tAccessible) == XUI_OK &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_DISABLED) != 0 && tAccessible.iActions == 0,
		"disabled label remains a passive accessible text node");
	iRet = xuiWidgetSetEnabled(pRoot, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "parent enable failed");

	arrProps[0] = __xuiLabelTestProp("font.name", __xuiLabelTestString("headline"));
	arrProps[1] = __xuiLabelTestProp("text.color", __xuiLabelTestColor(XUI_COLOR_RGBA(220, 80, 10, 255)));
	arrProps[2] = __xuiLabelTestProp("text.disabled_color", __xuiLabelTestColor(XUI_COLOR_RGBA(70, 80, 90, 255)));
	arrProps[3] = __xuiLabelTestProp("text.flags", __xuiLabelTestInt(XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP));
	arrProps[4] = __xuiLabelTestProp("text.wrap", __xuiLabelTestInt(XUI_TEXT_WRAP_WORD));
	arrProps[5] = __xuiLabelTestProp("text.underline", __xuiLabelTestBool(1));
	arrProps[6] = __xuiLabelTestProp("text.line_gap", __xuiLabelTestFloat(2.0f));
	tStyle = __xuiLabelTestStyle(arrProps, 7);
	iRet = xuiStyleSetClass(pContext, "headline-label", &tStyle);
	XUI_TEST_CHECK(iRet == XUI_OK, "style class set failed");
	iRet = xuiWidgetAddStyleClass(pLabel, "headline-label");
	XUI_TEST_CHECK(iRet == XUI_OK, "style class add failed");
	tState.iDrawTextCount = 0;
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "styled render prepare failed");
	XUI_TEST_CHECK((tState.iDrawTextCount > 0) &&
	               (tState.iLastColor == XUI_COLOR_RGBA(220, 80, 10, 255)) &&
	               ((tState.iLastFlags & XUI_TEXT_ALIGN_CENTER) != 0) &&
	               ((tState.iLastFlags & XUI_TEXT_UNDERLINE) != 0), "styled label render failed");
	iRet = xuiWidgetMeasureContent(pLabel, (xui_vec2_t){88.0f, XUI_LAYOUT_UNBOUNDED}, &tMeasure);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tMeasure.fY >= 24.0f), "styled label measure failed");

	iRet = xuiWidgetSetEnabled(pLabel, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "label disable failed");
	tState.iDrawTextCount = 0;
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "disabled render prepare failed");
	XUI_TEST_CHECK((tState.iDrawTextCount > 0) && (tState.iLastColor == XUI_COLOR_RGBA(70, 80, 90, 255)), "disabled color failed");
	iRet = xuiWidgetSetEnabled(pLabel, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "label enable failed");

	tTokenValue = __xuiLabelTestColor(XUI_COLOR_RGBA(9, 120, 240, 255));
	iRet = xuiStyleSetToken(pContext, "skin.label", &tTokenValue);
	XUI_TEST_CHECK(iRet == XUI_OK, "style token set failed");
	arrProps[0] = __xuiLabelTestProp("text.color", __xuiLabelTestToken("skin.label"));
	tStyle = __xuiLabelTestStyle(arrProps, 1);
	iRet = xuiStyleSetClass(pContext, "token-label", &tStyle);
	XUI_TEST_CHECK(iRet == XUI_OK, "token style class set failed");
	xuiWidgetClearStyleClasses(pLabel);
	iRet = xuiWidgetAddStyleClass(pLabel, "token-label");
	XUI_TEST_CHECK(iRet == XUI_OK, "token style class add failed");
	tState.iDrawTextCount = 0;
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "token render prepare failed");
	XUI_TEST_CHECK(tState.iLastColor == XUI_COLOR_RGBA(9, 120, 240, 255), "token color failed");
	tTokenValue = __xuiLabelTestColor(XUI_COLOR_RGBA(30, 200, 90, 255));
	iDrawBefore = tState.iDrawTextCount;
	iRet = xuiStyleSetToken(pContext, "skin.label", &tTokenValue);
	XUI_TEST_CHECK(iRet == XUI_OK, "style token update failed");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tState.iDrawTextCount > iDrawBefore) &&
	               (tState.iLastColor == XUI_COLOR_RGBA(30, 200, 90, 255)), "dynamic skin render failed");

	iRet = xuiWidgetSetEventHandler(pLabel, XUI_EVENT_COMMAND, __xuiLabelTestCommand, &tState);
	XUI_TEST_CHECK(iRet == XUI_OK, "event handler set failed");
	iRet = xuiCommandDispatch(pContext, pLabel, 1001, "label.command", NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "command queue failed");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tState.iCommandCount == 1), "command dispatch failed");

	memset(&tInfo, 0, sizeof(tInfo));
	tInfo.iSize = sizeof(tInfo);
	iRet = xuiDebugWidgetInspect(pLabel, &tInfo);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tInfo.pWidget == pLabel) && !tInfo.bFocusable && !tInfo.bTabStop, "debug inspect failed");
	tWorld = xuiWidgetGetWorldRect(pLabel);
	XUI_TEST_CHECK(tWorld.fW > 2 && tWorld.fH > 2 &&
		xuiHitTest(pContext, tWorld.fX + 1, tWorld.fY + 1, XUI_WIDGET_HIT_DEFAULT) == pRoot,
		"label leaves pointer hit testing to its parent");
	iDrawBefore = tState.iDrawTextCount;
	iMetricsBefore = tState.iFontMetricCount;
	XUI_TEST_CHECK(xuiRenderPrepare(pContext) == XUI_OK && tState.iDrawTextCount == iDrawBefore &&
		tState.iFontMetricCount == iMetricsBefore, "warm label does not measure or redraw");

	/* Fix the outer size to isolate cache changes caused by padding. */
	iRet = xuiWidgetSetLayoutType(pRoot, XUI_LAYOUT_MANUAL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(pLabel, (xui_rect_t){17, 19, 96, 40});
	if ( iRet == XUI_OK ) iRet = xuiLabelSetText(pLabel, "first\nsecond");
	if ( iRet == XUI_OK ) iRet = xuiLabelSetTextFlags(pLabel, XUI_TEXT_ALIGN_RIGHT);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetPadding(pLabel, (xui_thickness_t){0, 0, 12, 8});
	if ( iRet == XUI_OK ) iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiWidgetGetCacheSurface(pLabel, xuiWidgetGetStateId(pLabel)) != NULL &&
		strcmp(tState.sLastText, "second") == 0 && tState.tLastRect.fX == 0 &&
		tState.tLastRect.fY == 16 && tState.tLastRect.fW == 84 && tState.tLastRect.fH == 16,
		"warm fixed label cache draws its second line");
	XUI_TEST_CHECK(xuiRenderPrepare(pContext) == XUI_OK &&
		xuiGetRenderStats(pContext, &tStats) == XUI_OK && tStats.iUpdatedCaches == 0,
		"label cache is quiescent before changing padding");
	iRet = xuiWidgetSetPadding(pLabel, (xui_thickness_t){12, 8, 0, 0});
	if ( iRet == XUI_OK ) iRet = xuiRenderPrepare(pContext);
	tWorld = xuiWidgetGetWorldRect(pLabel);
	tContent = xuiWidgetGetContentRect(pLabel);
	XUI_TEST_CHECK(iRet == XUI_OK && tWorld.fX == 17 && tWorld.fY == 19 && tWorld.fW == 96 && tWorld.fH == 40 &&
		tContent.fX == 12 && tContent.fY == 8 && tContent.fW == 84 && tContent.fH == 32,
		"label padding moves only the content origin");
	XUI_TEST_CHECK(strcmp(tState.sLastText, "second") == 0 && tState.tLastRect.fX == 12 &&
		tState.tLastRect.fY == 24 && tState.tLastRect.fW == 84 && tState.tLastRect.fH == 16 &&
		(tState.iLastFlags & (XUI_TEXT_ALIGN_RIGHT | XUI_TEXT_CLIP)) ==
			(XUI_TEXT_ALIGN_RIGHT | XUI_TEXT_CLIP) &&
		tState.iLastColor == XUI_COLOR_RGBA(30, 200, 90, 255), "padding-only update moves the styled label paint");
	XUI_TEST_CHECK(xuiRenderPrepare(pContext) == XUI_OK &&
		xuiGetRenderStats(pContext, &tStats) == XUI_OK && tStats.iUpdatedCaches == 0,
		"unchanged label frame reuses the shifted cache");
	iRet = xuiWidgetSetPadding(pLabel, (xui_thickness_t){12, 8, 0, 16});
	if ( iRet == XUI_OK ) iRet = xuiRenderPrepare(pContext);
	tContent = xuiWidgetGetContentRect(pLabel);
	XUI_TEST_CHECK(iRet == XUI_OK && tContent.fH == 16 && xuiWidgetGetRect(pLabel).fH == 40 &&
		strcmp(tState.sLastText, "first") == 0 && tState.tLastRect.fX == 12 && tState.tLastRect.fY == 8 &&
		tState.tLastRect.fH == 16, "padding-only height reduction truncates the second label line");
	iDrawBefore = tState.iDrawTextCount;
	XUI_TEST_CHECK(xuiRenderPrepare(pContext) == XUI_OK &&
		xuiGetRenderStats(pContext, &tStats) == XUI_OK && tStats.iUpdatedCaches == 0 &&
		tState.iDrawTextCount == iDrawBefore, "unchanged label frame reuses the truncated cache");

	tDesc.sText = "Overlay label";
	iRet = xuiLabelCreate(pContext, &pOverlay, &tDesc);
	XUI_TEST_CHECK((iRet == XUI_OK) && (pOverlay != NULL), "overlay label create failed");
	iRet = xuiOverlayAttach(pContext, pLabel, pOverlay, 10, 0);
	XUI_TEST_CHECK((iRet == XUI_OK) && (xuiOverlayGetOwner(pOverlay) == pLabel) && (xuiOverlayTop(pContext) == pOverlay), "overlay attach failed");
	iRet = xuiOverlayDetach(pOverlay);
	XUI_TEST_CHECK(iRet == XUI_OK, "overlay detach failed");

	iRet = xuiGetCacheStats(pContext, &tCacheStats);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tCacheStats.iSurfaceCount > 0), "cache stats failed");
	iSurfacesBefore = tCacheStats.iSurfaceCount;
	XUI_TEST_CHECK(xuiWidgetLifetimeWatch(pLabel, &tWatch, __xuiLabelTestForgetWidget, &pLabel) == XUI_OK,
		"watch rendered label");
	xuiWidgetDestroy(pLabel);
	XUI_TEST_CHECK(pLabel == NULL && xuiWidgetGetFirstChild(pRoot) == NULL &&
		xuiGetCacheStats(pContext, &tCacheStats) == XUI_OK && tCacheStats.iSurfaceCount < iSurfacesBefore,
		"destroyed label detaches and releases its cache");
	XUI_TEST_CHECK(xuiWidgetLifetimeWatch(pOverlay, &tWatch, __xuiLabelTestForgetWidget, &pOverlay) == XUI_OK,
		"watch label pending measurement");
	tState.pDestroyWhileMeasuring = pOverlay;
	iRet = xuiWidgetMeasureContent(pOverlay, (xui_vec2_t){80, 40}, &tMeasure);
	XUI_TEST_CHECK(iRet < 0 && pOverlay == NULL && tState.pDestroyWhileMeasuring == NULL,
		"retiring from proxy metrics does not publish the measurement");

cleanup:
	xuiLifetimeUnwatch(&tWatch);
	if ( pOverlay != NULL ) {
		xuiWidgetDestroy(pOverlay);
	}
	if ( pLabel != NULL ) {
		xuiWidgetDestroy(pLabel);
	}
	if ( pRoot != NULL ) {
		xuiWidgetDestroy(pRoot);
	}
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	if ( pBodyFont != NULL ) {
		tState.hooks.fontDestroy(&tState.hooks, pBodyFont);
	}
	if ( pHeadlineFont != NULL ) {
		tState.hooks.fontDestroy(&tState.hooks, pHeadlineFont);
	}
	if ( iFailed ) {
		return 1;
	}
	printf("xui_label_test passed\n");
	return 0;
}
