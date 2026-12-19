#include "xui.h"
#include "xui_test_recorder.h"

#include <stdio.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_builtin_asset_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

static int __xuiBuiltinAssetRectEq(xui_rect_t tRect, float fX, float fY, float fW, float fH)
{
	return (tRect.fX == fX) && (tRect.fY == fY) && (tRect.fW == fW) && (tRect.fH == fH);
}

static int __xuiBuiltinAssetNullSurface(xui_test_hooks hooks,
	xui_surface* ppSurface, int iWidth, int iHeight, const void* pPixels,
	int iStride, uint32_t iFlags)
{
	(void)hooks;
	(void)iWidth;
	(void)iHeight;
	(void)pPixels;
	(void)iStride;
	(void)iFlags;
	if ( ppSurface != NULL ) *ppSurface = NULL;
	return XUI_OK;
}

static int __xuiBuiltinAssetTestBackendFailures(void)
{
	xui_test_recorder_t tState;
	xui_context pContext;
	xui_surface pAtlas;
	int iFailed;
	int iRet;

	pContext = NULL;
	pAtlas = NULL;
	iFailed = 0;
	xuiTestRecorderInit(&tState);
	tState.hooks.surfaceCreateRGBA = __xuiBuiltinAssetNullSurface;

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && pContext != NULL,
		"backend context create");
	iRet = xuiTestRecord(pContext, &tState.hooks);
	XUI_TEST_CHECK(iRet == XUI_OK, "backend proxy set");
	pAtlas = (xui_surface)&tState;
	XUI_TEST_CHECK(xuiBuiltinAssetGetAtlas(pContext, &pAtlas) ==
		XUI_ERROR_BACKEND_FAILED && pAtlas == NULL,
		"atlas rejects successful null surface output");
	XUI_TEST_CHECK(tState.iZstdDecompressCount == 1,
		"failed atlas create decodes once");

cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	return iFailed;
}

int main(void)
{
	xui_test_recorder_t tState;
	xui_context pContext;
	xui_surface pAtlas;
	xui_surface pAtlasAgain;
	xui_surface pTarget;
	xui_painter pPainter;
	xui_rect_t tRect;
	xui_rect_t tLastSrc;
	xui_surface_desc_t tAtlasDesc;
	xui_resource_desc_t tResourceDesc;
	xui_resource pReservedResource;
	int iWidth;
	int iHeight;
	int iFailed;
	int iRet;

	pContext = NULL;
	pAtlas = NULL;
	pAtlasAgain = NULL;
	pTarget = NULL;
	pPainter = NULL;
	pReservedResource = NULL;
	iFailed = 0;
	xuiTestRecorderInit(&tState);
	if ( __xuiBuiltinAssetTestBackendFailures() != 0 ) return 1;

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && pContext != NULL, "context create");

	XUI_TEST_CHECK(xuiBuiltinAssetGetCount() == 64, "asset count");
	XUI_TEST_CHECK(strcmp(xuiBuiltinAssetGetName(0), "msgbox_info") == 0, "first asset name");
	XUI_TEST_CHECK(strcmp(xuiBuiltinAssetGetName(49), "file_dialog_refresh") == 0, "file dialog refresh name");
	XUI_TEST_CHECK(strcmp(xuiBuiltinAssetGetName(54), "virtual_joystick_knob_active") == 0, "virtual joystick last legacy asset name");
	XUI_TEST_CHECK(strcmp(xuiBuiltinAssetGetName(63), "file_dialog_drive") == 0, "last asset name");
	XUI_TEST_CHECK(xuiBuiltinAssetGetName(-1) == NULL, "invalid negative name");
	XUI_TEST_CHECK(xuiBuiltinAssetGetName(64) == NULL, "invalid overflow name");
	XUI_TEST_CHECK(xuiBuiltinAssetGetAtlasSize(&iWidth, &iHeight) == XUI_OK, "atlas size");
	XUI_TEST_CHECK(iWidth == 1024 && iHeight == 640, "atlas dimensions");
	XUI_TEST_CHECK(xuiBuiltinAssetGetAtlasSize(NULL, NULL) == XUI_ERROR_INVALID_ARGUMENT, "atlas size invalid args");
	XUI_TEST_CHECK(xuiBuiltinAssetGetRect("button_badge", &tRect) == XUI_OK, "button badge rect");
	XUI_TEST_CHECK(__xuiBuiltinAssetRectEq(tRect, 0.0f, 72.0f, 16.0f, 16.0f), "button badge rect value");
	XUI_TEST_CHECK(xuiBuiltinAssetGetRect("file_dialog_image", &tRect) == XUI_OK, "file dialog image rect");
	XUI_TEST_CHECK(__xuiBuiltinAssetRectEq(tRect, 144.0f, 220.0f, 16.0f, 16.0f), "file dialog image rect value");
	XUI_TEST_CHECK(xuiBuiltinAssetGetRect("file_dialog_refresh", &tRect) == XUI_OK, "file dialog refresh rect");
	XUI_TEST_CHECK(__xuiBuiltinAssetRectEq(tRect, 198.0f, 220.0f, 16.0f, 16.0f), "file dialog refresh rect value");
	XUI_TEST_CHECK(xuiBuiltinAssetGetRect("file_dialog_user", &tRect) == XUI_OK, "file dialog user rect");
	XUI_TEST_CHECK(__xuiBuiltinAssetRectEq(tRect, 216.0f, 220.0f, 16.0f, 16.0f), "file dialog user rect value");
	XUI_TEST_CHECK(xuiBuiltinAssetGetRect("file_dialog_drive", &tRect) == XUI_OK, "file dialog drive rect");
	XUI_TEST_CHECK(__xuiBuiltinAssetRectEq(tRect, 360.0f, 220.0f, 16.0f, 16.0f), "file dialog drive rect value");
	XUI_TEST_CHECK(xuiBuiltinAssetGetRect("virtual_joystick_base", &tRect) == XUI_OK, "virtual joystick base rect");
	XUI_TEST_CHECK(__xuiBuiltinAssetRectEq(tRect, 512.0f, 0.0f, 256.0f, 256.0f), "virtual joystick base rect value");
	XUI_TEST_CHECK(xuiBuiltinAssetGetRect("virtual_joystick_knob_active", &tRect) == XUI_OK, "virtual joystick knob active rect");
	XUI_TEST_CHECK(__xuiBuiltinAssetRectEq(tRect, 896.0f, 258.0f, 128.0f, 128.0f), "virtual joystick knob active rect value");
	XUI_TEST_CHECK(xuiBuiltinAssetGetRectByIndex(16, &tRect) == XUI_OK, "input search by index");
	XUI_TEST_CHECK(__xuiBuiltinAssetRectEq(tRect, 76.0f, 72.0f, 12.0f, 12.0f), "input search rect value");
	XUI_TEST_CHECK(xuiBuiltinAssetGetRect("missing", &tRect) == XUI_ERROR_FILE_NOT_FOUND, "missing rect");
	XUI_TEST_CHECK(xuiBuiltinAssetGetRect(NULL, &tRect) == XUI_ERROR_INVALID_ARGUMENT, "rect invalid name");
	XUI_TEST_CHECK(xuiBuiltinAssetGetRectByIndex(64, &tRect) == XUI_ERROR_INVALID_ARGUMENT, "rect invalid index");
	XUI_TEST_CHECK(xuiBuiltinAssetGetAtlas(NULL, &pAtlas) == XUI_ERROR_INVALID_ARGUMENT, "atlas requires a context");

	iRet = xuiTestRecord(pContext, &tState.hooks);
	XUI_TEST_CHECK(iRet == XUI_OK, "proxy set");
	memset(&tResourceDesc, 0, sizeof(tResourceDesc));
	tResourceDesc.iSize = sizeof(tResourceDesc);
	tResourceDesc.sName = "__xui_builtin_atlas";
	tResourceDesc.iKind = XUI_RESOURCE_USER;
	tResourceDesc.pHandle = &tState;
	XUI_TEST_CHECK(xuiResourceSet(pContext, &pReservedResource,
		&tResourceDesc) == XUI_OK, "reserved resource collision setup");
	pAtlas = (xui_surface)&tState;
	XUI_TEST_CHECK(xuiBuiltinAssetGetAtlas(pContext, &pAtlas) ==
		XUI_ERROR_RESOURCE_FAILED && pAtlas == NULL,
		"atlas rejects reserved name with wrong resource kind");
	XUI_TEST_CHECK(xuiResourceRemove(pReservedResource) == XUI_OK,
		"reserved resource collision cleanup");
	pReservedResource = NULL;
	XUI_TEST_CHECK(xuiBuiltinAssetGetAtlas(pContext, &pAtlas) == XUI_OK && pAtlas != NULL, "atlas load");
	XUI_TEST_CHECK(tState.iZstdDecompressCount == 1,
		"atlas Zstd decode");
	XUI_TEST_CHECK(tState.iSurfaceLoadCount == 0, "atlas bypasses encoded image loader");
	memset(&tAtlasDesc, 0, sizeof(tAtlasDesc));
	XUI_TEST_CHECK(tState.hooks.surfaceGetDesc(&tState.hooks, pAtlas, &tAtlasDesc) == XUI_OK, "atlas surface desc");
	XUI_TEST_CHECK(tAtlasDesc.iWidth == 1024 && tAtlasDesc.iHeight == 640, "atlas surface dimensions");
	XUI_TEST_CHECK(xuiBuiltinAssetGetAtlas(pContext, &pAtlasAgain) == XUI_OK, "atlas load cached");
	XUI_TEST_CHECK(pAtlasAgain == pAtlas, "atlas cache identity");
	XUI_TEST_CHECK(tState.iZstdDecompressCount == 1,
		"atlas decode cached");

	iRet = xuiTestSurfaceCreate(&tState, &pTarget, 128, 64, XUI_SURFACE_USAGE_TARGET);
	XUI_TEST_CHECK(iRet == XUI_OK && pTarget != NULL, "target create");
	iRet = xuiPainterBegin(pContext, pTarget, &pPainter);
	XUI_TEST_CHECK(iRet == XUI_OK && pPainter != NULL, "painter begin");
	iRet = xuiPainterDrawSurface(pPainter, pAtlas, tRect, (xui_rect_t){10.0f, 12.0f, 12.0f, 12.0f}, XUI_COLOR_WHITE, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "draw builtin asset");
	iRet = xuiPainterEnd(pPainter);
	pPainter = NULL;
	XUI_TEST_CHECK(iRet == XUI_OK, "painter end");
	XUI_TEST_CHECK(xuiTestSurfaceGetDrawCount(pTarget) == 1, "draw count");
	tLastSrc = xuiTestSurfaceGetLastSrc(pTarget);
	XUI_TEST_CHECK(__xuiBuiltinAssetRectEq(tLastSrc, 76.0f, 72.0f, 12.0f, 12.0f), "draw src rect");

cleanup:
	if ( pPainter != NULL ) {
		xuiPainterEnd(pPainter);
	}
	if ( pTarget != NULL ) {
		tState.hooks.surfaceDestroy(&tState.hooks, pTarget);
	}
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	if ( iFailed ) {
		return 1;
	}
	printf("xui_builtin_asset_test passed\n");
	return 0;
}
