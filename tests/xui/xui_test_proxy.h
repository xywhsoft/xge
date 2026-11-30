#ifndef XUI_TEST_PROXY_H
#define XUI_TEST_PROXY_H

#include "xui.h"

typedef struct xui_test_proxy_state_t {
	xui_proxy_t tProxy;
	xui_clipboard_get_text_proc onClipboardGetText;
	char sClipboard[16384];
	unsigned char arrClipboardRich[65536];
	size_t iClipboardRichSize;
	unsigned char arrClipboardDocument[65536];
	size_t iClipboardDocumentSize;
	unsigned char arrClipboardHtml[65536];
	size_t iClipboardHtmlSize;
	unsigned char arrClipboardPng[65536];
	size_t iClipboardPngSize;
	int iMeshDrawCount;
	int iLastMeshVertexCount;
	int iLastMeshIndexCount;
	int iPathDrawCount;
	int iSvgPathDrawCount;
	int iLastPathCommandCount;
	float fLastPointX;
	float fLastPointY;
	int iSurfaceLoadCount;
	int iZstdDecompressCount;
	int iSvgSurfaceLoadCount;
	int iSurfaceDestroyCount;
	int iTextMeasureCount;
	int iSystemFontLoadCount;
	int iFontDestroyCount;
	int iFailSystemFontLoad;
	uint32_t iLastTextMeasureFlags;
	int iTextShapeCount;
	size_t iTextShapeBytes;
	uint32_t iLastTextShapeFlags;
	uint32_t iLastTextDrawItemFlags;
	int iLastTextDrawSize;
	int iTextShapeRangeDrawCount;
	int bRetainedText;
	size_t iRetainedPaintCreated;
	size_t iRetainedPaintFreed;
	double fClockSeconds;
	float fLastFrameDelay;
	int iFrameRequestCount;
	int iDrawClipGetCount;
	int iDrawClipSetCount;
	int iDrawClipClearCount;
	xui_rect_t tLastDrawClip;
	int bLastDrawClipActive;
	int iFailNextSurfaceCreate;
	int iFailNextDrawEnd;
	int bSurfaceClearUnsupported;
} xui_test_proxy_state_t;

void xuiTestProxyInit(xui_test_proxy_state_t* pState);
void xuiTestProxyEnableFrameClock(xui_test_proxy_state_t* pState, double fClockSeconds);
void xuiTestProxySetClockSeconds(xui_test_proxy_state_t* pState, double fClockSeconds);
void xuiTestProxyFailNextSurfaceCreate(xui_test_proxy_state_t* pState, int iError);
void xuiTestProxyFailNextDrawEnd(xui_test_proxy_state_t* pState, int iError);
void xuiTestProxySetSurfaceClearUnsupported(xui_test_proxy_state_t* pState, int bUnsupported);
void xuiTestProxyFailSystemFontLoad(xui_test_proxy_state_t* pState, int iError);
int xuiTestProxySetClipboardText(xui_test_proxy_state_t* pState, const char* sText);
const char* xuiTestProxyGetClipboardText(xui_test_proxy_state_t* pState);
int xuiTestSurfaceCreate(xui_test_proxy_state_t* pState, xui_surface* ppSurface, int iWidth, int iHeight, uint32_t iFlags);
void xuiTestSurfaceReset(xui_surface pSurface);
int xuiTestSurfaceGetDrawCount(xui_surface pSurface);
int xuiTestSurfaceGetRectFillCount(xui_surface pSurface);
int xuiTestSurfaceGetRectFillColorCount(xui_surface pSurface, uint32_t iColor);
int xuiTestSurfaceGetLastRectFillOrder(xui_surface pSurface, uint32_t iColor);
xui_rect_t xuiTestSurfaceGetLastRectFillColorRect(xui_surface pSurface, uint32_t iColor);
int xuiTestSurfaceGetTextDrawCount(xui_surface pSurface);
const char* xuiTestSurfaceGetLastText(xui_surface pSurface);
xui_rect_t xuiTestSurfaceGetLastRect(xui_surface pSurface);
xui_rect_t xuiTestSurfaceGetLastSrc(xui_surface pSurface);
xui_rect_t xuiTestSurfaceGetLastDst(xui_surface pSurface);
xui_rect_t xuiTestSurfaceGetLastTextRect(xui_surface pSurface);
uint32_t xuiTestSurfaceGetLastColor(xui_surface pSurface);
uint32_t xuiTestSurfaceGetLastTextColor(xui_surface pSurface);
int xuiTestProxyGetMeshDrawCount(xui_test_proxy_state_t* pState);
int xuiTestProxyGetLastMeshVertexCount(xui_test_proxy_state_t* pState);
int xuiTestProxyGetLastMeshIndexCount(xui_test_proxy_state_t* pState);
int xuiTestProxyGetPathDrawCount(xui_test_proxy_state_t* pState);
int xuiTestProxyGetSvgPathDrawCount(xui_test_proxy_state_t* pState);
int xuiTestProxyGetLastPathCommandCount(xui_test_proxy_state_t* pState);
void xuiTestProxyGetLastPoint(xui_test_proxy_state_t* pState, float* pX, float* pY);
int xuiTestProxyGetSurfaceLoadCount(xui_test_proxy_state_t* pState);
int xuiTestProxyGetSvgSurfaceLoadCount(xui_test_proxy_state_t* pState);
int xuiTestProxyGetSurfaceDestroyCount(xui_test_proxy_state_t* pState);
void xuiTestProxyResetTextCounters(xui_test_proxy_state_t* pState);
void xuiTestProxyEnableRetainedText(xui_test_proxy_state_t* pState);
int xuiTestProxyGetTextMeasureCount(xui_test_proxy_state_t* pState);
int xuiTestProxyGetTextShapeCount(xui_test_proxy_state_t* pState);
size_t xuiTestProxyGetTextShapeBytes(xui_test_proxy_state_t* pState);
int xuiTestProxyGetTextShapeRangeDrawCount(xui_test_proxy_state_t* pState);

#endif /* XUI_TEST_PROXY_H */
