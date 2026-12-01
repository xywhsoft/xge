/* Win32: compare real XGE target readback, not draw or cache callbacks. */
#include "xge.h"
#include "xui.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <wchar.h>

enum { WIDTH = 360, HEIGHT = 250, STRIDE = WIDTH * 4 };
typedef unsigned (*damage_fault_proc)(size_t, unsigned);
static unsigned char aOld[HEIGHT][STRIDE], aExpected[HEIGHT][STRIDE], aFirst[HEIGHT][STRIDE];

static bool checkFirstFrame(xui_proxy pProxy, xui_font pOld, xui_font pNew,
	damage_fault_proc onFault, bool bClear)
{
	xui_context pContext = NULL;
	xui_widget pRoot = NULL, pPanel = NULL;
	xui_surface pTarget = NULL;
	const xui_panel_desc_t tPanel = {.iSize = sizeof(tPanel), .sTitle = "Panel Font",
		.fHeaderHeight = 40.0f, .iTitleColor = XUI_COLOR_RGBA(255, 255, 255, 255),
		.iHeaderColor = XUI_COLOR_RGBA(16, 24, 32, 255), .bClipClient = 1};
	const xui_surface_desc_t tTarget = {.iKind = XUI_SURFACE_KIND_TEXTURE,
		.iFormat = XUI_SURFACE_FORMAT_RGBA8, .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XUI_SURFACE_ALPHA_PREMULTIPLIED | XUI_SURFACE_USAGE_TARGET};
	assert(xuiCreate(&pContext) == XUI_OK && xuiSetProxy(pContext, pProxy) == XUI_OK);
	assert(xuiInputViewport(pContext, WIDTH, HEIGHT) == XUI_OK);
	assert(xuiWidgetCreate(pContext, &pRoot) == XUI_OK && xuiSetRootWidget(pContext, pRoot) == XUI_OK);
	assert(xuiPanelCreate(pContext, &pPanel, &tPanel) == XUI_OK);
	assert(xuiWidgetSetRect(pPanel, (xui_rect_t){20, 30, 240, 160}) == XUI_OK);
	assert(xuiWidgetAddChild(pRoot, pPanel) == XUI_OK);
	assert(pProxy->surfaceCreate(pProxy, &pTarget, &tTarget) == XUI_OK);
	assert(pProxy->surfaceClear(pProxy, pTarget, 0) == XUI_OK);
	assert(xuiSetDefaultFont(pContext, pNew) == XUI_OK);

	/* Clean reference, then seed the same target with fully rendered old pixels. */
	assert(xuiPanelSetFont(pPanel, bClear ? NULL : pNew) == XUI_OK);
	assert(xuiRender(pContext, pTarget, NULL, 0) == XUI_OK);
	assert(pProxy->surfaceReadRGBA(pProxy, pTarget, aExpected, STRIDE) == XUI_OK);
	assert(xuiPanelSetFont(pPanel, pOld) == XUI_OK);
	assert(xuiRender(pContext, pTarget, NULL, 0) == XUI_OK);
	assert(pProxy->surfaceReadRGBA(pProxy, pTarget, aOld, STRIDE) == XUI_OK);
	assert(!xuiHasDamage(pContext));

	if ( onFault != NULL ) {
		for ( int i = 0; i < 8; ++i )
			assert(xuiInvalidateRect(pContext, (xui_rect_i_t){i * 4, 0, 1, 1}) == XUI_OK);
		assert(xuiGetDamageRects(pContext, NULL, 0) == 8);
		assert(onFault(16 * sizeof(xui_rect_i_t), 2) == 0);
	}
	int iSet = xuiPanelSetFont(pPanel, bClear ? NULL : pNew);
	unsigned iHits = onFault != NULL ? onFault(0, 0) : 0;
	xui_rect_i_t tDamage = {0};
	int iDamage = xuiGetDamageRects(pContext, &tDamage, 1);
	bool bFullDamage = iDamage == 1 && tDamage.iX == 0 && tDamage.iY == 0 &&
		tDamage.iW == WIDTH && tDamage.iH == HEIGHT;
	bool bPublished = xuiPanelGetFont(pPanel) == (bClear ? NULL : pNew) &&
		xuiLabelGetFont(xuiPanelGetTitleWidget(pPanel)) == pNew;

	/* No retry, prepare, layout, extra invalidation, or supplied render rects. */
	assert(xuiRender(pContext, pTarget, NULL, 0) == XUI_OK);
	assert(pProxy->surfaceReadRGBA(pProxy, pTarget, aFirst, STRIDE) == XUI_OK);
	unsigned iHeaderChanges = 0, iMismatched = 0, iOutsideChanges = 0;
	for ( int y = 0; y < HEIGHT; ++y ) {
		for ( int x = 0; x < WIDTH; ++x ) {
			bool bHeader = y >= 30 && y < 70 && x >= 20 && x < 260;
			bool bChanged = memcmp(&aFirst[y][4 * x], &aOld[y][4 * x], 4) != 0;
			iHeaderChanges += bHeader && bChanged;
			iOutsideChanges += !bHeader && bChanged;
			iMismatched += memcmp(&aFirst[y][4 * x], &aExpected[y][4 * x], 4) != 0;
		}
	}
	bool bFault = onFault == NULL ? iSet == XUI_OK :
		iSet == XUI_ERROR_OUT_OF_MEMORY && iHits == 1 && bFullDamage;
	bool bPass = bFault && bPublished && iHeaderChanges > 100 && iOutsideChanges == 0 && iMismatched == 0;
	printf("%s XGE first-frame RGBA (clear=%d inject=%d): set=%d hits=%u damage=%d full=%d "
		"published=%d headerChanged=%u outsideChanged=%u cleanReferenceMismatch=%u\n",
		bPass ? "PASS" : "FAIL", bClear, onFault != NULL, iSet, iHits, iDamage, bFullDamage,
		bPublished, iHeaderChanges, iOutsideChanges, iMismatched);
	assert(xuiDestroyChecked(pContext) == XUI_OK);
	pProxy->surfaceDestroy(pProxy, pTarget);
	return bPass;
}

typedef struct pixel_run_t {
	const char* sFont;
	damage_fault_proc onFault;
	bool bRan;
	bool bPass;
} pixel_run_t;

static int renderFrame(void* pUser)
{
	pixel_run_t* pRun = pUser;
	xui_proxy_t tProxy = xuiProxyXge();
	xui_font pOld = NULL, pNew = NULL;
	assert(tProxy.fontLoadFile(&tProxy, &pOld, pRun->sFont, 12.0f, XUI_FONT_FORMAT_TTF) == XUI_OK);
	assert(tProxy.fontLoadFile(&tProxy, &pNew, pRun->sFont, 24.0f, XUI_FONT_FORMAT_TTF) == XUI_OK);
	bool bReplace = checkFirstFrame(&tProxy, pOld, pNew, pRun->onFault, false);
	bool bClear = checkFirstFrame(&tProxy, pOld, pNew, pRun->onFault, true);
	tProxy.fontDestroy(&tProxy, pNew);
	tProxy.fontDestroy(&tProxy, pOld);
	pRun->bRan = true;
	pRun->bPass = bReplace && bClear;
	xgeQuit();
	return XGE_OK;
}

int main(int argc, char** argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	if ( argc != 2 && (argc != 3 || strcmp(argv[2], "--alloc-fault") != 0) ) return 2;
	pixel_run_t tRun = {.sFont = argv[1]};
	if ( argc == 3 ) {
		tRun.onFault = (damage_fault_proc)GetProcAddress(GetModuleHandleA("xge.dll"), "xuiPanelTestDamageAllocationFault");
		if ( tRun.onFault == NULL ) return 2;
	}
	wchar_t sDesktop[64];
	HDESK pOriginal = GetThreadDesktop(GetCurrentThreadId());
	swprintf(sDesktop, sizeof(sDesktop) / sizeof(sDesktop[0]), L"XUI-Panel-Pixels-%lu", GetCurrentProcessId());
	HDESK pDesktop = CreateDesktopW(sDesktop, NULL, NULL, 0, GENERIC_ALL, NULL);
	if ( pDesktop == NULL || !SetThreadDesktop(pDesktop) ) {
		fprintf(stderr, "Private Win32 desktop unavailable: %lu\n", GetLastError());
		if ( pDesktop != NULL ) CloseDesktop(pDesktop);
		return 2;
	}
	const xge_desc_t tXge = {.iWidth = WIDTH, .iHeight = HEIGHT, .sTitle = "Panel pixel audit",
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int iStatus = xgeInit(&tXge);
	if ( iStatus == XGE_OK ) {
		iStatus = xgeRun(renderFrame, &tRun);
		xgeUnit();
	}
	SetThreadDesktop(pOriginal);
	CloseDesktop(pDesktop);
	if ( iStatus != XGE_OK || !tRun.bRan ) {
		fprintf(stderr, "XGE render frame did not complete: %d\n", iStatus);
		return 2;
	}
	return tRun.bPass ? 0 : 1;
}
