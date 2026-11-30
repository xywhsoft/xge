/* Direct, CPU-only coverage of the Panel and its owned title Label. */
#define XRT_MODULE_ALL
#include "extlibs/xrt/xrt.h"
#include "xui.h"
#include "xui_test_proxy.h"
#include <assert.h>
#include <stdio.h>

typedef struct panel_fixture_t {
	xui_test_proxy_state_t tBackend;
	xui_proxy pProxy;
	xui_context pContext;
	xui_widget pPanel;
	xui_widget pTitle;
	size_t iOwnerRefs;
} panel_fixture_t;

typedef struct font_probe_t {
	xui_widget pPanel;
	xui_widget pTitle;
	xui_font pReplacement;
	xui_font pObservedPanel;
	xui_font pObservedTitle;
	xerror* pError;
	int iStatus;
	int iNestedStatus;
	int iCalls;
} font_probe_t;

static bool holdOwner(const void* pRaw)
{
	++*(size_t*)pRaw;
	return true;
}

static bool dropOwner(const void* pRaw)
{
	assert(*(const size_t*)pRaw > 0);
	--*(size_t*)pRaw;
	return true;
}

static bool countOwner(const void* pRaw, size_t* pCount)
{
	*pCount = *(const size_t*)pRaw;
	return *pCount != 0;
}

static bool traceOwner(const void* pRaw, xrtownershipvisitor onVisit, void* pUser)
{
	(void)pRaw;
	(void)onVisit;
	(void)pUser;
	return true;
}

static const xrtownershipops tOwnerOps = {countOwner, traceOwner};

static int finalizeFont(xui_proxy pProxy, void* pRaw)
{
	font_probe_t* pProbe = *(font_probe_t**)pRaw;
	(void)pProxy;
	++pProbe->iCalls;
	if ( pProbe->pPanel != NULL ) {
		pProbe->iNestedStatus = xuiPanelSetFont(pProbe->pPanel, pProbe->pReplacement);
		pProbe->pObservedPanel = xuiPanelGetFont(pProbe->pPanel);
		pProbe->pObservedTitle = xuiLabelGetFont(pProbe->pTitle);
	}
	if ( pProbe->pError != NULL ) xrtSetErrorTake(xrtErrorRef(pProbe->pError));
	return pProbe->iStatus;
}

static xui_font createFont(xui_proxy pProxy, font_probe_t* pProbe)
{
	xui_font pFont = NULL;
	void* pPayload = NULL;
	assert(xuiFontCreateOwned(pProxy, sizeof(pProbe), finalizeFont, &pFont, &pPayload) == XUI_OK);
	*(font_probe_t**)pPayload = pProbe;
	return pFont;
}

static size_t fontRefs(xui_font pFont)
{
	size_t iRefs = 0;
	xrtownershipscope tFreeze = {0};
	xrtownershipref tRef = xuiFontOwnership(pFont);
	assert(xrtOwnershipFreezeTryBegin(&tFreeze));
	assert(tRef.Data && tRef.Ops->Count(tRef.Data, &iRefs));
	assert(xrtOwnershipScopeEnd(&tFreeze));
	return iRefs;
}

static void setup(panel_fixture_t* pFixture)
{
	xuiTestProxyInit(&pFixture->tBackend);
	pFixture->iOwnerRefs = 1;
	const xui_callback_owner_t tOwner = {{&pFixture->iOwnerRefs, &tOwnerOps}, holdOwner, dropOwner};
	const xui_context_desc_t tContextDesc = {.iSize = sizeof(tContextDesc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	assert(xuiProxyCreateOwned(&pFixture->tBackend.tProxy, &tOwner, &pFixture->pProxy) == XUI_OK);
	assert(xuiCreateOwnedEx(pFixture->pProxy, &tContextDesc, &pFixture->pContext) == XUI_OK);
	assert(xuiPanelCreate(pFixture->pContext, &pFixture->pPanel, NULL) == XUI_OK);
	pFixture->pTitle = xuiPanelGetTitleWidget(pFixture->pPanel);
	assert(pFixture->pTitle != NULL);
}

static void teardown(panel_fixture_t* pFixture)
{
	assert(xuiDestroyChecked(pFixture->pContext) == XUI_OK);
	assert(xuiProxyReleaseChecked(pFixture->pProxy) == XUI_OK);
	assert(pFixture->iOwnerRefs == 1);
	assert(!xrtGetError());
}

static void rejectedAndNested(void)
{
	panel_fixture_t tFixture = {0}, tForeign = {0};
	font_probe_t tBase = {0}, tCandidate = {0}, tOldTitle = {0}, tNewTitle = {0}, tForeignFont = {0};
	setup(&tFixture);
	setup(&tForeign);
	xui_font pBase = createFont(tFixture.pProxy, &tBase);
	xui_font pCandidate = createFont(tFixture.pProxy, &tCandidate);
	xui_font pOldTitle = createFont(tFixture.pProxy, &tOldTitle);
	xui_font pNewTitle = createFont(tFixture.pProxy, &tNewTitle);
	xui_font pForeign = createFont(tForeign.pProxy, &tForeignFont);
	assert(xuiPanelSetFont(tFixture.pPanel, pBase) == XUI_OK);
	assert(xuiPanelSetFont(tFixture.pPanel, pForeign) == XUI_ERROR_INVALID_ARGUMENT);
	assert(!xrtGetError() && xuiPanelGetFont(tFixture.pPanel) == pBase && xuiLabelGetFont(tFixture.pTitle) == pBase);
	assert(fontRefs(pBase) == 3 && fontRefs(pForeign) == 1);
	assert(xuiFontReleaseChecked(pForeign) == XUI_OK && tForeignFont.iCalls == 1);
	puts("PASS foreign font rejected before Panel publication");

	assert(xuiLabelSetFont(tFixture.pTitle, pOldTitle) == XUI_OK);
	assert(xuiFontReleaseChecked(pOldTitle) == XUI_OK && tOldTitle.iCalls == 0);
	tOldTitle.pPanel = tFixture.pPanel;
	tOldTitle.pTitle = tFixture.pTitle;
	tOldTitle.pReplacement = pCandidate;
	/* The Label remains in its slot update while finalizing its previous font. */
	int iOuter = xuiLabelSetFont(tFixture.pTitle, pNewTitle);
	assert(iOuter == XUI_OK && !xrtGetError());
	assert(tOldTitle.iCalls == 1 && tOldTitle.iNestedStatus == XUI_ERROR_BUSY);
	assert(tOldTitle.pObservedPanel == pBase && tOldTitle.pObservedTitle == pNewTitle);
	assert(fontRefs(pBase) == 2 && fontRefs(pNewTitle) == 2 && fontRefs(pCandidate) == 1);
	assert(xuiPanelSetFont(tFixture.pPanel, pCandidate) == XUI_OK && !xrtGetError());
	assert(xuiPanelGetFont(tFixture.pPanel) == pCandidate && xuiLabelGetFont(tFixture.pTitle) == pCandidate);
	assert(fontRefs(pCandidate) == 3);
	assert(xuiFontReleaseChecked(pBase) == XUI_OK && tBase.iCalls == 1);
	assert(xuiFontReleaseChecked(pNewTitle) == XUI_OK && tNewTitle.iCalls == 1);
	assert(xuiFontReleaseChecked(pCandidate) == XUI_OK && tCandidate.iCalls == 0);
	teardown(&tFixture);
	assert(tCandidate.iCalls == 1);
	teardown(&tForeign);
	puts("PASS nested Label BUSY rolls back Panel and permits retry");
}

static bool cleanupFailure(bool bDiagnostic, bool bClear)
{
	panel_fixture_t tFixture = {0};
	font_probe_t tBase = {.iStatus = XUI_ERROR_INVALID_STATE};
	font_probe_t tTitle = {.iStatus = XUI_ERROR_BACKEND_FAILED};
	font_probe_t tCandidate = {0};
	setup(&tFixture);
	xui_font pBase = createFont(tFixture.pProxy, &tBase);
	xui_font pTitleFont = createFont(tFixture.pProxy, &tTitle);
	xui_font pCandidate = bClear ? NULL : createFont(tFixture.pProxy, &tCandidate);
	assert(xuiPanelSetFont(tFixture.pPanel, pBase) == XUI_OK);
	assert(xuiLabelSetFont(tFixture.pTitle, pTitleFont) == XUI_OK);
	assert(xuiFontReleaseChecked(pBase) == XUI_OK && tBase.iCalls == 0);
	assert(xuiFontReleaseChecked(pTitleFont) == XUI_OK && tTitle.iCalls == 0);
	if ( bDiagnostic ) {
		xrtSetErrorKind(XERR_TYPE);
		tTitle.pError = xrtTakeError();
		assert(tTitle.pError != NULL);
	}
	xrtSetErrorKind(XERR_RANGE);
	tBase.pError = xrtTakeError();
	assert(tBase.pError != NULL);

	int iStatus = xuiPanelSetFont(tFixture.pPanel, pCandidate);
	bool bPrimary = iStatus == tTitle.iStatus && xrtGetError() == tTitle.pError;
	xrtClearError();
	bool bPanel = xuiPanelGetFont(tFixture.pPanel) == pCandidate;
	bool bTitle = xuiLabelGetFont(tFixture.pTitle) == pCandidate;
	size_t iRefs = pCandidate != NULL ? fontRefs(pCandidate) : 0;
	bool bPass = bPrimary && bPanel && bTitle && tTitle.iCalls == 1 && tBase.iCalls == 1 && iRefs == (bClear ? 0u : 3u);
	printf("%s cleanup (diagnostic=%d clear=%d): status=%d primary=%d panel=%d title=%d oldTitle=%d oldPanel=%d newRefs=%zu\n",
		bPass ? "PASS" : "FAIL", bDiagnostic, bClear, iStatus, bPrimary, bPanel, bTitle, tTitle.iCalls, tBase.iCalls, iRefs);
	/* Neutralize the old Panel font on a failing baseline so teardown still checks ownership. */
	tBase.iStatus = XUI_OK;
	xrtErrorFree(tBase.pError);
	tBase.pError = NULL;
	xrtErrorFree(tTitle.pError);
	if ( pCandidate != NULL ) assert(xuiFontReleaseChecked(pCandidate) == XUI_OK && tCandidate.iCalls == 0);
	teardown(&tFixture);
	assert(tTitle.iCalls == 1 && tBase.iCalls == 1 && tCandidate.iCalls == !bClear);
	return bPass;
}

int main(void)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	rejectedAndNested();
	bool bPass = true;
	for ( int i = 0; i < 4; ++i ) {
		if ( !cleanupFailure((i & 1) != 0, (i & 2) != 0) ) bPass = false;
	}
	puts("PASS owned font and proxy teardown balances");
	return bPass ? 0 : 1;
}
