#include "xui.h"
#include "xge.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DEMO_TARGET_W	820
#define DEMO_TARGET_H	420
#define DEMO_XRF_FILE	"build/xui-font-demo.xrf"

typedef struct xui_font_demo_t {
	xui_context pContext;
	xui_surface pTarget;
	xui_font pXrfFont;
	xui_font pTtfFont;
	xui_font pSmallFont;
	xui_font pLargeFont;
	int iFrame;
	int iMaxFrames;
	double fMaxSeconds;
} xui_font_demo_t;

static void __xuiFontUsage(void)
{
	printf("usage: xui_font [--frames N] [--seconds N]\n");
	printf("       no duration option means run until the window is closed.\n");
}

static int __xuiFontParseArgs(xui_font_demo_t* pDemo, int argc, char** argv)
{
	int i;

	if ( pDemo == NULL ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	for ( i = 1; i < argc; i++ ) {
		if ( strcmp(argv[i], "--frames") == 0 ) {
			if ( i + 1 >= argc ) {
				return XGE_ERROR_INVALID_ARGUMENT;
			}
			pDemo->iMaxFrames = atoi(argv[++i]);
			if ( pDemo->iMaxFrames <= 0 ) {
				return XGE_ERROR_INVALID_ARGUMENT;
			}
		} else if ( strncmp(argv[i], "--frames=", 9) == 0 ) {
			pDemo->iMaxFrames = atoi(argv[i] + 9);
			if ( pDemo->iMaxFrames <= 0 ) {
				return XGE_ERROR_INVALID_ARGUMENT;
			}
		} else if ( strcmp(argv[i], "--seconds") == 0 ) {
			if ( i + 1 >= argc ) {
				return XGE_ERROR_INVALID_ARGUMENT;
			}
			pDemo->fMaxSeconds = atof(argv[++i]);
			if ( pDemo->fMaxSeconds <= 0.0 ) {
				return XGE_ERROR_INVALID_ARGUMENT;
			}
		} else if ( strncmp(argv[i], "--seconds=", 10) == 0 ) {
			pDemo->fMaxSeconds = atof(argv[i] + 10);
			if ( pDemo->fMaxSeconds <= 0.0 ) {
				return XGE_ERROR_INVALID_ARGUMENT;
			}
		} else if ( (strcmp(argv[i], "--help") == 0) || (strcmp(argv[i], "-h") == 0) ) {
			__xuiFontUsage();
			return 1;
		} else {
			return XGE_ERROR_INVALID_ARGUMENT;
		}
	}
	return XGE_OK;
}

static void __xuiFontRect(float fX, float fY, float fW, float fH, xui_rect_t* pRect)
{
	pRect->fX = fX;
	pRect->fY = fY;
	pRect->fW = fW;
	pRect->fH = fH;
}

static int __xuiFontFullPath(const char* sPath, char* sOut, int iCapacity)
{
	if ( (sPath == NULL) || (sOut == NULL) || (iCapacity <= 0) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
#if defined(_WIN32) || defined(_WIN64)
	if ( _fullpath(sOut, sPath, (size_t)iCapacity) == NULL ) {
		return XGE_ERROR_FILE_NOT_FOUND;
	}
#else
	if ( strlen(sPath) >= (size_t)iCapacity ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	strcpy(sOut, sPath);
#endif
	return XGE_OK;
}

static const char* __xuiFontFindTtf(void)
{
	static const char* arrPaths[] = {
		"C:\\Windows\\Fonts\\arial.ttf",
		"C:\\Windows\\Fonts\\segoeui.ttf",
		"C:\\Windows\\Fonts\\simhei.ttf",
		"C:\\Windows\\Fonts\\simsun.ttc",
		"C:\\Windows\\Fonts\\msyh.ttc"
	};
	FILE* pFile;
	int i;

	for ( i = 0; i < (int)(sizeof(arrPaths) / sizeof(arrPaths[0])); i++ ) {
		pFile = fopen(arrPaths[i], "rb");
		if ( pFile != NULL ) {
			fclose(pFile);
			return arrPaths[i];
		}
	}
	return NULL;
}

static int __xuiFontCreateXrf(const char* sTtfPath, const char* sXrfPath)
{
	xge_font_t tFont;
	int iRet;

	if ( (sTtfPath == NULL) || (sXrfPath == NULL) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	memset(&tFont, 0, sizeof(tFont));
	iRet = xgeFontLoad(&tFont, sTtfPath, 24.0f);
	if ( iRet != XGE_OK ) {
		return iRet;
	}
	iRet = xgeFontSaveXRF(&tFont, sXrfPath, 32, 95);
	xgeFontFree(&tFont);
	return iRet;
}

static int __xuiFontDrawText(xui_draw_context pDraw, xui_font pFont, const char* sText, float fX, float fY, float fW, float fH, uint32_t iColor, uint32_t iFlags)
{
	xui_rect_t tRect;

	__xuiFontRect(fX, fY, fW, fH, &tRect);
	return xuiDrawText(pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=sText, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((iFlags | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tRect, iColor, iFlags | XUI_TEXT_CLIP);
}

static int __xuiFontDrawPanel(xui_draw_context pDraw, float fX, float fY, float fW, float fH)
{
	xui_rect_t tRect;

	__xuiFontRect(fX, fY, fW, fH, &tRect);
	return xuiDrawBox(pDraw, tRect, 0, XUI_COLOR_RGBA(27, 32, 37, 255), 1.5f, XUI_COLOR_RGBA(80, 92, 103, 255));
}

static int __xuiFontDrawAllContent(xui_font_demo_t* pDemo, xui_draw_context pDraw)
{
	xui_font_metrics_t tMetrics;
	xui_vec2_t tSize;
	xui_rect_t tRect;
	char arrInfo[160];
	int iRet;

	iRet = __xuiFontDrawPanel(pDraw, 24.0f, 24.0f, 366.0f, 148.0f);
	if ( iRet != XGE_OK ) {
		return iRet;
	}
	iRet = __xuiFontDrawPanel(pDraw, 430.0f, 24.0f, 366.0f, 148.0f);
	if ( iRet != XGE_OK ) {
		return iRet;
	}
	iRet = __xuiFontDrawPanel(pDraw, 24.0f, 202.0f, 772.0f, 188.0f);
	if ( iRet != XGE_OK ) {
		return iRet;
	}

	iRet = __xuiFontDrawText(pDraw, pDemo->pXrfFont, "XRF 24px", 48.0f, 44.0f, 318.0f, 32.0f, XUI_COLOR_RGBA(128, 209, 255, 255), XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE);
	if ( iRet != XGE_OK ) {
		return iRet;
	}
	iRet = __xuiFontDrawText(pDraw, pDemo->pXrfFont, "Cached atlas text rendered to an XUI surface.", 48.0f, 84.0f, 318.0f, 62.0f, XUI_COLOR_RGBA(232, 238, 243, 255), XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_TOP);
	if ( iRet != XGE_OK ) {
		return iRet;
	}

	iRet = __xuiFontDrawText(pDraw, pDemo->pTtfFont, "TTF 24px", 454.0f, 44.0f, 318.0f, 32.0f, XUI_COLOR_RGBA(159, 224, 156, 255), XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_UNDERLINE);
	if ( iRet != XGE_OK ) {
		return iRet;
	}
	iRet = __xuiFontDrawText(pDraw, pDemo->pTtfFont, "TrueType font loaded from a file.", 454.0f, 84.0f, 318.0f, 62.0f, XUI_COLOR_RGBA(232, 238, 243, 255), XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_TOP);
	if ( iRet != XGE_OK ) {
		return iRet;
	}

	iRet = xuiFontGetMetrics(pDemo->pTtfFont, &tMetrics);
	if ( iRet != XGE_OK ) {
		return iRet;
	}
	iRet = xuiTextMeasure(&(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pDemo->pTtfFont, .sText="Measured width", .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT}, &tSize);
	if ( iRet != XGE_OK ) {
		return iRet;
	}
	snprintf(arrInfo, sizeof(arrInfo), "TTF metrics: lineHeight %.1f, measured width %.1f", tMetrics.fLineHeight, tSize.fX);
	iRet = __xuiFontDrawText(pDraw, pDemo->pSmallFont, arrInfo, 48.0f, 214.0f, 700.0f, 28.0f, XUI_COLOR_RGBA(183, 190, 198, 255), XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE);
	if ( iRet != XGE_OK ) {
		return iRet;
	}

	iRet = __xuiFontDrawText(pDraw, pDemo->pSmallFont, "Size 16: compact UI labels, loaded from TTF memory", 48.0f, 258.0f, 700.0f, 28.0f, XUI_COLOR_RGBA(236, 240, 244, 255), XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE);
	if ( iRet != XGE_OK ) {
		return iRet;
	}
	iRet = __xuiFontDrawText(pDraw, pDemo->pTtfFont, "Size 24: normal controls and document body text", 48.0f, 296.0f, 700.0f, 36.0f, XUI_COLOR_RGBA(236, 240, 244, 255), XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE);
	if ( iRet != XGE_OK ) {
		return iRet;
	}
	iRet = __xuiFontDrawText(pDraw, pDemo->pLargeFont, "Size 40: large headings", 48.0f, 340.0f, 700.0f, 42.0f, XUI_COLOR_RGBA(255, 211, 122, 255), XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE);
	if ( iRet != XGE_OK ) {
		return iRet;
	}

	__xuiFontRect(48.0f, 246.0f, tSize.fX, 3.0f, &tRect);
	return xuiDrawBox(pDraw, tRect, 0, XUI_COLOR_RGBA(128, 209, 255, 255), 0, 0);
}

static int __xuiFontDrawAll(xui_font_demo_t* pDemo)
{
	xui_draw_context pDraw = NULL;
	int iRet;
	iRet = xuiSurfaceClear(pDemo->pTarget, XUI_COLOR_RGBA(15, 18, 22, 255));
	if ( iRet != XGE_OK ) {
		return iRet;
	}
	iRet = xuiDrawBegin(pDemo->pTarget, &pDraw);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiFontDrawAllContent(pDemo, pDraw);
	int iEnd = xuiDrawReleaseChecked(pDraw);
	return iRet != XUI_OK ? iRet : iEnd;
}

static int __xuiFontCreateAssets(xui_font_demo_t* pDemo)
{
	xui_surface_desc_t tSurfaceDesc;
	xge_resource_t tTtfResource;
	const char* sTtfPath;
	char arrXrfPath[1024];
	int iRet;

	sTtfPath = __xuiFontFindTtf();
	if ( sTtfPath == NULL ) {
		printf("xui_font: no usable system TTF font found\n");
		return XGE_ERROR_FILE_NOT_FOUND;
	}
	iRet = __xuiFontFullPath(DEMO_XRF_FILE, arrXrfPath, (int)sizeof(arrXrfPath));
	if ( iRet != XGE_OK ) {
		printf("xui_font: xrf full path failed: %d\n", iRet);
		return iRet;
	}
	iRet = __xuiFontCreateXrf(sTtfPath, arrXrfPath);
	if ( iRet != XGE_OK ) {
		printf("xui_font: create xrf failed: %d\n", iRet);
		return iRet;
	}

	iRet = xuiContextXgeLoadFont(pDemo->pContext, &pDemo->pXrfFont, arrXrfPath, 0.0f, XUI_FONT_FORMAT_XRF);
	if ( iRet != XGE_OK ) {
		printf("xui_font: xrf fontLoadFile failed: %d\n", iRet);
		return iRet;
	}
	iRet = xuiContextXgeLoadFont(pDemo->pContext, &pDemo->pTtfFont, sTtfPath, 24.0f, XUI_FONT_FORMAT_TTF);
	if ( iRet != XGE_OK ) {
		printf("xui_font: ttf fontLoadFile failed: %d\n", iRet);
		return iRet;
	}
	memset(&tTtfResource, 0, sizeof(tTtfResource));
	iRet = xgeResourceLoad(sTtfPath, &tTtfResource);
	if ( iRet != XGE_OK ) {
		printf("xui_font: ttf resource load failed: %d\n", iRet);
		return iRet;
	}
	iRet = xuiFontLoadMemory(pDemo->pContext, &pDemo->pSmallFont, tTtfResource.pData, tTtfResource.iSize, 16.0f, XUI_FONT_FORMAT_TTF);
	xgeResourceFree(&tTtfResource);
	if ( iRet != XGE_OK ) {
		printf("xui_font: small fontLoadMemory failed: %d\n", iRet);
		return iRet;
	}
	iRet = xuiContextXgeLoadFont(pDemo->pContext, &pDemo->pLargeFont, sTtfPath, 40.0f, XUI_FONT_FORMAT_TTF);
	if ( iRet != XGE_OK ) {
		printf("xui_font: large fontLoadFile failed: %d\n", iRet);
		return iRet;
	}

	memset(&tSurfaceDesc, 0, sizeof(tSurfaceDesc));
	tSurfaceDesc.iKind = XUI_SURFACE_KIND_TEXTURE;
	tSurfaceDesc.iFormat = XUI_SURFACE_FORMAT_RGBA8;
	tSurfaceDesc.iWidth = DEMO_TARGET_W;
	tSurfaceDesc.iHeight = DEMO_TARGET_H;
	tSurfaceDesc.iFlags = XUI_SURFACE_ALPHA_PREMULTIPLIED | XUI_SURFACE_USAGE_TARGET;
	iRet = xuiSurfaceCreate(pDemo->pContext, &pDemo->pTarget, &tSurfaceDesc);
	if ( iRet != XGE_OK ) {
		printf("xui_font: target surfaceCreate failed: %d\n", iRet);
	}
	return iRet;
}

static void __xuiFontDestroyAssets(xui_font_demo_t* pDemo)
{
	if ( pDemo->pTarget ) (void)xuiSurfaceReleaseChecked(pDemo->pTarget);
	if ( pDemo->pLargeFont ) (void)xuiFontReleaseChecked(pDemo->pLargeFont);
	if ( pDemo->pSmallFont ) (void)xuiFontReleaseChecked(pDemo->pSmallFont);
	if ( pDemo->pTtfFont ) (void)xuiFontReleaseChecked(pDemo->pTtfFont);
	if ( pDemo->pXrfFont ) (void)xuiFontReleaseChecked(pDemo->pXrfFont);
}

static int __xuiFontFrame(void* pUser)
{
	xui_font_demo_t* pDemo;
	xui_rect_t tSrc;
	xui_rect_t tDst;
	int iRet;

	pDemo = (xui_font_demo_t*)pUser;
	iRet = xgeBegin();
	if ( iRet != XGE_OK ) {
		return iRet;
	}
	iRet = __xuiFontDrawAll(pDemo);
	if ( iRet != XGE_OK ) {
		return iRet;
	}

	xgeClear(XGE_COLOR_RGBA(10, 12, 15, 255));
	__xuiFontRect(0.0f, 0.0f, (float)DEMO_TARGET_W, (float)DEMO_TARGET_H, &tSrc);
	__xuiFontRect(20.0f, 20.0f, (float)DEMO_TARGET_W, (float)DEMO_TARGET_H, &tDst);
	iRet = xuiContextXgeDrawSurface(pDemo->pContext, pDemo->pTarget, tSrc, tDst, XUI_COLOR_WHITE, XUI_SURFACE_DRAW_SCREEN_SPACE);
	if ( iRet == XGE_OK ) {
		iRet = xgeEnd();
	}
	if ( iRet != XGE_OK ) {
		return iRet;
	}

	pDemo->iFrame++;
	if ( ((pDemo->iMaxFrames > 0) && (pDemo->iFrame >= pDemo->iMaxFrames)) ||
	     ((pDemo->fMaxSeconds > 0.0) && (xgeTimer() >= pDemo->fMaxSeconds)) ) {
		xgeQuit();
	}
	return 0;
}

int main(int argc, char** argv)
{
	xui_font_demo_t tDemo;
	xge_desc_t tDesc;
	int iRet;

	memset(&tDemo, 0, sizeof(tDemo));
	iRet = __xuiFontParseArgs(&tDemo, argc, argv);
	if ( iRet == 1 ) {
		return 0;
	}
	if ( iRet != XGE_OK ) {
		__xuiFontUsage();
		return 1;
	}

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iWidth = 860;
	tDesc.iHeight = 460;
	tDesc.sTitle = "xui_font";
	tDesc.iFlags = XGE_INIT_VSYNC;
	tDesc.iRunMode = XGE_RUN_GAME_LOOP;
	iRet = xgeInit(&tDesc);
	if ( iRet != XGE_OK ) {
		printf("xui_font: xgeInit failed: %d\n", iRet);
		return 1;
	}

	iRet = xuiCreateXge(&tDemo.pContext);
	if ( iRet != XUI_OK ) {
		xgeUnit();
		return 1;
	}
	iRet = __xuiFontCreateAssets(&tDemo);
	if ( iRet != XGE_OK ) {
		__xuiFontDestroyAssets(&tDemo);
		xuiDestroyChecked(tDemo.pContext);
		xgeUnit();
		return 1;
	}

	iRet = xgeRun(__xuiFontFrame, &tDemo);
	__xuiFontDestroyAssets(&tDemo);
	xuiDestroyChecked(tDemo.pContext);
	xgeUnit();
	return (iRet == XGE_OK) ? 0 : 1;
}
