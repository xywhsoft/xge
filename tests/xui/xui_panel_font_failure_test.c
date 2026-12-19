/* Direct, CPU-only coverage of the Panel and its owned title Label. */
#define XRT_MODULE_ALL
#include "extlibs/xrt/xrt.h"
#include "xui.h"
#include "xui_test_recorder.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif

typedef struct panel_fixture_t {
	xui_test_recorder_t tBackend;
	xui_resource_group pGroup;
	xui_context pContext;
	xui_widget pRoot;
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
	xui_context pDestroyContext;
	bool bDestroyPanel;
	xerror* pError;
	int iStatus;
	int iNestedStatus;
	int iDestroyStatus;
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

static int finalizeFont(xui_resource_group pGroup, void* pRaw)
{
	font_probe_t* pProbe = *(font_probe_t**)pRaw;
	(void)pGroup;
	++pProbe->iCalls;
	if ( pProbe->pPanel != NULL ) {
		pProbe->iNestedStatus = xuiPanelSetFont(pProbe->pPanel, pProbe->pReplacement);
		pProbe->pObservedPanel = xuiPanelGetFont(pProbe->pPanel);
		pProbe->pObservedTitle = xuiLabelGetFont(pProbe->pTitle);
		if ( pProbe->bDestroyPanel ) pProbe->iDestroyStatus = xuiWidgetDestroyChecked(pProbe->pPanel);
		if ( pProbe->pDestroyContext != NULL ) xuiDestroy(pProbe->pDestroyContext);
	}
	if ( pProbe->pError != NULL ) xrtSetErrorTake(xrtErrorRef(pProbe->pError));
	return pProbe->iStatus;
}

static xui_font createFont(xui_resource_group pGroup, font_probe_t* pProbe)
{
	xui_font pFont = NULL;
	void* pPayload = NULL;
	assert(xuiFontCreateOwned(pGroup, sizeof(pProbe), finalizeFont, &pFont, &pPayload) == XUI_OK);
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
	xuiTestRecorderInit(&pFixture->tBackend);
	pFixture->iOwnerRefs = 1;
	const xui_callback_owner_t tOwner = {{&pFixture->iOwnerRefs, &tOwnerOps}, holdOwner, dropOwner};
	const xui_context_desc_t tContextDesc = {.iSize = sizeof(tContextDesc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	assert(xuiTestGroupCreate(&pFixture->tBackend.hooks, &tOwner, &pFixture->pGroup) == XUI_OK);
	assert(xuiTestGroupContext(pFixture->pGroup, &tContextDesc, &pFixture->pContext) == XUI_OK);
	assert(xuiPanelCreate(pFixture->pContext, &pFixture->pPanel, NULL) == XUI_OK);
	pFixture->pTitle = xuiPanelGetTitleWidget(pFixture->pPanel);
	assert(pFixture->pTitle != NULL);
}

static void teardown(panel_fixture_t* pFixture)
{
	if ( pFixture->pContext != NULL ) assert(xuiDestroyChecked(pFixture->pContext) == XUI_OK);
	assert(xuiInternalGroupReleaseChecked(pFixture->pGroup) == XUI_OK);
	assert(pFixture->iOwnerRefs == 1);
	assert(!xrtGetError());
}

static void attachPanel(panel_fixture_t* pFixture)
{
	assert(xuiInputViewport(pFixture->pContext, 360, 250) == XUI_OK);
	assert(xuiWidgetCreate(pFixture->pContext, &pFixture->pRoot) == XUI_OK);
	assert(xuiSetRootWidget(pFixture->pContext, pFixture->pRoot) == XUI_OK);
	assert(xuiWidgetSetRect(pFixture->pPanel, (xui_rect_t){20, 30, 240, 160}) == XUI_OK);
	assert(xuiWidgetAddChild(pFixture->pRoot, pFixture->pPanel) == XUI_OK);
}

static void countDestroyed(void* pUser)
{
	++*(int*)pUser;
}

static void rejectedAndNested(void)
{
	panel_fixture_t tFixture = {0}, tForeign = {0};
	font_probe_t tBase = {0}, tCandidate = {0}, tOldTitle = {0}, tNewTitle = {0}, tForeignFont = {0};
	setup(&tFixture);
	setup(&tForeign);
	xui_font pBase = createFont(tFixture.pGroup, &tBase);
	xui_font pCandidate = createFont(tFixture.pGroup, &tCandidate);
	xui_font pOldTitle = createFont(tFixture.pGroup, &tOldTitle);
	xui_font pNewTitle = createFont(tFixture.pGroup, &tNewTitle);
	xui_font pForeign = createFont(tForeign.pGroup, &tForeignFont);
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
	xui_font pBase = createFont(tFixture.pGroup, &tBase);
	xui_font pTitleFont = createFont(tFixture.pGroup, &tTitle);
	xui_font pCandidate = bClear ? NULL : createFont(tFixture.pGroup, &tCandidate);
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

static bool destroyDuringCleanup(bool bTitle, bool bContext, bool bDiagnostic)
{
	panel_fixture_t tFixture = {0};
	font_probe_t tPanel = {0}, tTitle = {0}, tCandidate = {0};
	xui_lifetime_link_t tPanelWatch = {0}, tTitleWatch = {0}, tRootWatch = {0};
	int iPanelDestroyed = 0, iTitleDestroyed = 0, iRootDestroyed = 0;
	font_probe_t* pFirst = bTitle ? &tTitle : &tPanel;
	setup(&tFixture);
	attachPanel(&tFixture);
	assert(xuiWidgetLifetimeWatch(tFixture.pPanel, &tPanelWatch, countDestroyed, &iPanelDestroyed) == XUI_OK);
	assert(xuiWidgetLifetimeWatch(tFixture.pTitle, &tTitleWatch, countDestroyed, &iTitleDestroyed) == XUI_OK);
	assert(xuiWidgetLifetimeWatch(tFixture.pRoot, &tRootWatch, countDestroyed, &iRootDestroyed) == XUI_OK);
	xui_font pPanelFont = createFont(tFixture.pGroup, &tPanel);
	xui_font pTitleFont = createFont(tFixture.pGroup, &tTitle);
	xui_font pCandidate = createFont(tFixture.pGroup, &tCandidate);
	assert(xuiPanelSetFont(tFixture.pPanel, pPanelFont) == XUI_OK);
	assert(xuiLabelSetFont(tFixture.pTitle, pTitleFont) == XUI_OK);
	assert(xuiFontReleaseChecked(pPanelFont) == XUI_OK && xuiFontReleaseChecked(pTitleFont) == XUI_OK);
	assert(tPanel.iCalls == 0 && tTitle.iCalls == 0);
	pFirst->pPanel = tFixture.pPanel;
	pFirst->pTitle = tFixture.pTitle;
	pFirst->pReplacement = pCandidate;
	pFirst->bDestroyPanel = !bContext;
	pFirst->pDestroyContext = bContext ? tFixture.pContext : NULL;
	pFirst->iDestroyStatus = XUI_ERROR_INVALID_STATE;
	if ( bDiagnostic ) {
		pFirst->iStatus = XUI_ERROR_BACKEND_FAILED;
		xrtSetErrorKind(XERR_TYPE);
		pFirst->pError = xrtTakeError();
		assert(pFirst->pError != NULL);
	}
	/* When the Label finalizer goes first, the Panel finalizer still runs.
	 * Its different error must not replace the earlier callback's receipt. */
	if ( bTitle && bDiagnostic ) {
		tPanel.iStatus = XUI_ERROR_INVALID_STATE;
		xrtSetErrorKind(XERR_RANGE);
		tPanel.pError = xrtTakeError();
		assert(tPanel.pError != NULL);
	}
	int iStatus = xuiPanelSetFont(tFixture.pPanel, pCandidate);
	bool bPrimary = iStatus == pFirst->iStatus && xrtGetError() == pFirst->pError;
	xrtClearError();
	bool bPublished = pFirst->pObservedPanel == pCandidate && pFirst->pObservedTitle == pCandidate;
	bool bDestroyed = iPanelDestroyed == 1 && iTitleDestroyed == 1 && iRootDestroyed == bContext;
	if ( !bContext ) bDestroyed = bDestroyed && pFirst->iDestroyStatus == XUI_OK && xuiWidgetGetFirstChild(tFixture.pRoot) == NULL;
	if ( bContext ) tFixture.pContext = NULL; /* The callback relinquished its owner. */
	size_t iRefs = fontRefs(pCandidate);
	bool bCandidateHeld = tCandidate.iCalls == 0;
	assert(xuiFontReleaseChecked(pCandidate) == XUI_OK);
	teardown(&tFixture);
	bool bPass = bPrimary && bPublished && bDestroyed && pFirst->iNestedStatus == XUI_ERROR_BUSY &&
		iPanelDestroyed == 1 && iTitleDestroyed == 1 && iRootDestroyed == 1 &&
		tPanel.iCalls == 1 && tTitle.iCalls == 1 && iRefs == 1 && bCandidateHeld && tCandidate.iCalls == 1;
	printf("%s destroy from old %s font (%s, diagnostic=%d): status=%d primary=%d published=%d destroyed=%d busy=%d old=%d/%d newRefs=%zu\n",
		bPass ? "PASS" : "FAIL", bTitle ? "Label" : "Panel", bContext ? "Context" : "Panel",
		bDiagnostic, iStatus, bPrimary, bPublished, bDestroyed, pFirst->iNestedStatus, tPanel.iCalls, tTitle.iCalls, iRefs);
	xrtErrorFree(tTitle.pError);
	xrtErrorFree(tPanel.pError);
	return bPass;
}

#ifdef _WIN32
typedef unsigned (*damage_fault_proc)(size_t, unsigned);
typedef unsigned (*slot_fault_proc)(unsigned);
enum { FAIL_TITLE = 1u, FAIL_RESTORE = 2u, TITLE_DIAGNOSTIC = 4u };

static void fillDamageList(xui_context pContext)
{
	/* Fill the eight inline slots with disjoint damage away from the Panel. */
	xuiClearDamage(pContext);
	for ( int i = 0; i < 8; ++i )
		assert(xuiInvalidateRect(pContext, (xui_rect_i_t){i * 4, 0, 1, 1}) == XUI_OK);
	assert(xuiGetDamageRects(pContext, NULL, 0) == 8);
}

static bool coversPanel(xui_context pContext, xui_widget pPanel)
{
	xui_rect_i_t aDamage[16];
	int iDamage = xuiGetDamageRects(pContext, aDamage, 16);
	xui_rect_t tPanel = xuiWidgetGetWorldRect(pPanel);
	for ( int i = 0; i < iDamage && i < 16; ++i ) {
		xui_rect_i_t tRect = aDamage[i];
		if ( tRect.iX <= tPanel.fX && tRect.iY <= tPanel.fY &&
			tRect.iX + tRect.iW >= tPanel.fX + tPanel.fW && tRect.iY + tRect.iH >= tPanel.fY + tPanel.fH )
			return true;
	}
	return false;
}

static bool sharedSlotFailure(slot_fault_proc onSlotFault, damage_fault_proc onDamageFault,
	bool bRestoreFails, bool bDiagnostic, bool bDamageFails)
{
	panel_fixture_t tFixture = {0};
	font_probe_t tOld = {0}, tDefault = {0};
	const xui_cache_policy_t tCache = {.iSize = sizeof(tCache), .iPolicy = XUI_CACHE_POLICY_NONE};
	setup(&tFixture);
	attachPanel(&tFixture);
	/* The CPU fixture's mock surfaces are borrowed, not owned cache resources. */
	assert(xuiWidgetSetCachePolicy(tFixture.pPanel, &tCache) == XUI_OK);
	assert(xuiWidgetSetCachePolicy(tFixture.pTitle, &tCache) == XUI_OK);
	xui_font pOld = createFont(tFixture.pGroup, &tOld);
	xui_font pDefault = createFont(tFixture.pGroup, &tDefault);
	assert(xuiSetDefaultFont(tFixture.pContext, pDefault) == XUI_OK);
	assert(xuiPanelSetFont(tFixture.pPanel, pOld) == XUI_OK);
	assert(xuiRenderPrepare(tFixture.pContext) == XUI_OK);
	assert(xuiFontReleaseChecked(pOld) == XUI_OK && fontRefs(pOld) == 2);
	assert(fontRefs(pDefault) == 2 && !xrtGetError());
	xuiClearDamage(tFixture.pContext);
	if ( bDamageFails ) {
		fillDamageList(tFixture.pContext);
		assert(onDamageFault(16 * sizeof(xui_rect_i_t), 2) == 0);
	}

	unsigned iExpectedHits = FAIL_TITLE | (bRestoreFails ? FAIL_RESTORE : 0u);
	assert(onSlotFault(iExpectedHits | (bDiagnostic ? TITLE_DIAGNOSTIC : 0u)) == 0);
	int iStatus = xuiPanelSetFont(tFixture.pPanel, NULL);
	const xerror* pError = xrtGetError();
	bool bPrimary = iStatus == XUI_ERROR_INVALID_STATE &&
		(bDiagnostic ? pError != NULL && xrtErrorKind(pError) == XERR_TYPE : pError == NULL);
	xrtClearError();
	unsigned iHits = onSlotFault(0);
	unsigned iDamageHits = onDamageFault(0, 0);
	bool bPanel = xuiPanelGetFont(tFixture.pPanel) == (bRestoreFails ? NULL : pOld);
	bool bTitleOld = xuiLabelGetFont(tFixture.pTitle) == pOld;
	size_t iOldRefs = fontRefs(pOld);
	bool bDamaged = coversPanel(tFixture.pContext, tFixture.pPanel);
	int iDamage = xuiGetDamageRects(tFixture.pContext, NULL, 0);
	assert(tOld.iCalls == 0 && tDefault.iCalls == 0);
	/* Neither a retry nor an unrelated layout mutation may repair a failed restore. */
	assert(xuiRenderPrepare(tFixture.pContext) == XUI_OK);
	bool bPrepared = xuiLabelGetFont(tFixture.pTitle) == (bRestoreFails ? pDefault : pOld);
	int iRetired = tOld.iCalls;
	bool bPass = iHits == iExpectedHits && iDamageHits == (unsigned)bDamageFails && bPrimary &&
		bPanel && bTitleOld && iOldRefs == (bRestoreFails ? 1u : 2u) && bDamaged == bRestoreFails &&
		iDamage == (bRestoreFails ? 1 : 0) && bPrepared && iRetired == bRestoreFails && fontRefs(pDefault) == 2;
	printf("%s shared slot (restoreFails=%d diagnostic=%d damageFails=%d): hits=%u/%u damageFaults=%u "
		"status=%d primary=%d panel=%d oldTitle=%d oldRefs=%zu damage=%d coversPanel=%d prepared=%d retired=%d\n",
		bPass ? "PASS" : "FAIL", bRestoreFails, bDiagnostic, bDamageFails, iHits, iExpectedHits,
		iDamageHits, iStatus, bPrimary, bPanel, bTitleOld, iOldRefs, iDamage, bDamaged, bPrepared, iRetired);
	assert(xuiFontReleaseChecked(pDefault) == XUI_OK && tDefault.iCalls == 0);
	teardown(&tFixture);
	assert(tOld.iCalls == 1 && tDefault.iCalls == 1);
	return bPass;
}

static bool damageAllocationFailure(damage_fault_proc onFault, bool bTitle, bool bClear, bool bCleanupFailure)
{
	panel_fixture_t tFixture = {0};
	font_probe_t tOld = {0}, tOldTitle = {0}, tCandidate = {0};
	setup(&tFixture);
	attachPanel(&tFixture);
	if ( !bTitle ) assert(xuiPanelSetHeaderHeight(tFixture.pPanel, 0) == XUI_OK);
	assert(xuiLayout(tFixture.pContext) == XUI_OK);
	xui_rect_t tTitle = xuiWidgetGetWorldRect(tFixture.pTitle);
	assert(!bTitle || (tTitle.fW > 0 && tTitle.fH > 0));
	if ( !bTitle ) {
		/* Make the hidden Label's invalidation allocation-free. */
		assert(xuiWidgetSetRect(tFixture.pTitle, (xui_rect_t){0}) == XUI_OK);
		tTitle = xuiWidgetGetWorldRect(tFixture.pTitle);
		assert(tTitle.fW == 0 && tTitle.fH == 0);
	}
	xui_font pOld = createFont(tFixture.pGroup, &tOld);
	xui_font pCandidate = bClear ? NULL : createFont(tFixture.pGroup, &tCandidate);
	assert(xuiPanelSetFont(tFixture.pPanel, pOld) == XUI_OK);
	if ( bCleanupFailure ) {
		xui_font pOldTitle = createFont(tFixture.pGroup, &tOldTitle);
		assert(xuiLabelSetFont(tFixture.pTitle, pOldTitle) == XUI_OK);
		assert(xuiFontReleaseChecked(pOldTitle) == XUI_OK && tOldTitle.iCalls == 0);
		tOldTitle.iStatus = XUI_ERROR_BACKEND_FAILED;
		xrtSetErrorKind(XERR_TYPE);
		tOldTitle.pError = xrtTakeError();
		assert(tOldTitle.pError != NULL);
	}
	assert(xuiFontReleaseChecked(pOld) == XUI_OK && tOld.iCalls == 0);
	fillDamageList(tFixture.pContext);
	/* A second attempt to grow the same list would fail too. */
	assert(onFault(16 * sizeof(xui_rect_i_t), 2) == 0);
	int iStatus = xuiPanelSetFont(tFixture.pPanel, pCandidate);
	unsigned iFired = onFault(0, 0);
	bool bPrimary = iStatus == XUI_ERROR_OUT_OF_MEMORY && xrtGetError() == NULL;
	xrtClearError();
	bool bPublished = xuiPanelGetFont(tFixture.pPanel) == pCandidate && xuiLabelGetFont(tFixture.pTitle) == pCandidate;
	size_t iRefs = pCandidate != NULL ? fontRefs(pCandidate) : 0;
	int iBeforeRetry = xuiGetDamageRects(tFixture.pContext, NULL, 0);
	assert(xuiPanelSetFont(tFixture.pPanel, pCandidate) == XUI_OK && !xrtGetError());
	int iDamage = xuiGetDamageRects(tFixture.pContext, NULL, 0);
	bool bCovered = coversPanel(tFixture.pContext, tFixture.pPanel);
	bool bPass = iFired == 1 && bPrimary && bPublished && bCovered && iBeforeRetry == iDamage &&
		tOld.iCalls == 1 && tOldTitle.iCalls == bCleanupFailure && iRefs == (bClear ? 0u : 3u);
	printf("%s damage allocation (%s, clear=%d cleanupFailure=%d): faults=%u status=%d primary=%d published=%d damage=%d/%d coversPanel=%d old=%d/%d newRefs=%zu\n",
		bPass ? "PASS" : "FAIL", bTitle ? "Label" : "Panel", bClear, bCleanupFailure, iFired, iStatus, bPrimary,
		bPublished, iBeforeRetry, iDamage, bCovered, tOld.iCalls, tOldTitle.iCalls, iRefs);
	if ( pCandidate != NULL ) assert(xuiFontReleaseChecked(pCandidate) == XUI_OK);
	teardown(&tFixture);
	assert(tOld.iCalls == 1 && tCandidate.iCalls == !bClear);
	xrtErrorFree(tOldTitle.pError);
	return bPass;
}

typedef struct title_render_probe_t {
	xui_test_recorder_t tBackend;
	xui_draw_text_proc onDraw;
	xui_surface_draw_to_proc onCompose;
	xui_font pDrawFont;
	xui_surface pTarget;
	xui_surface pComposed[32];
	unsigned iTitleDraws;
	unsigned iComposed;
} title_render_probe_t;

static const char sFaultTitle[] = "Fault title";

static int trackTitleDraw(xui_test_hooks pGroup, xui_draw_context pDraw, const xui_text_item_t* pItem,
	xui_rect_t tRect, uint32_t iColor, uint32_t iFlags)
{
	title_render_probe_t* pProbe = pGroup->pUser;
	int iRet = pProbe->onDraw(pGroup, pDraw, pItem, tRect, iColor, iFlags);
	if ( iRet == XUI_OK && pItem->iTextSize == sizeof(sFaultTitle) - 1 &&
		 memcmp(pItem->sText, sFaultTitle, sizeof(sFaultTitle) - 1) == 0 ) {
		pProbe->pDrawFont = pItem->pFont;
		++pProbe->iTitleDraws;
	}
	return iRet;
}

static int trackTitleCompose(xui_test_hooks pGroup, xui_surface pTarget, xui_surface pSource,
	xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags)
{
	title_render_probe_t* pProbe = pGroup->pUser;
	int iRet = pProbe->onCompose(pGroup, pTarget, pSource, tSrc, tDst, iColor, iFlags);
	if ( iRet == XUI_OK && pTarget == pProbe->pTarget ) {
		assert(pProbe->iComposed < sizeof(pProbe->pComposed) / sizeof(pProbe->pComposed[0]));
		pProbe->pComposed[pProbe->iComposed++] = pSource;
	}
	return iRet;
}

static bool composedTitle(const title_render_probe_t* pProbe, xui_widget pTitle)
{
	xui_surface pCache = xuiWidgetGetCacheSurface(pTitle, xuiWidgetGetStateId(pTitle));
	assert(pCache != NULL);
	for ( unsigned i = 0; i < pProbe->iComposed; ++i ) {
		if ( pProbe->pComposed[i] == pCache ) return true;
	}
	return false;
}

static bool renderAfterDamageFailure(damage_fault_proc onFault, bool bClear)
{
	panel_fixture_t tFixture = {0};
	title_render_probe_t tRender = {0};
	xui_font pOld = NULL, pNew = NULL;
	xuiTestRecorderInit(&tRender.tBackend);
	xui_test_hooks pGroup = &tRender.tBackend.hooks;
	tRender.onDraw = pGroup->drawText;
	tRender.onCompose = pGroup->surfaceDrawTo;
	pGroup->drawText = trackTitleDraw;
	pGroup->surfaceDrawTo = trackTitleCompose;
	assert(xuiCreate(&tFixture.pContext) == XUI_OK && xuiTestRecord(tFixture.pContext, pGroup) == XUI_OK);
	assert(xuiPanelCreate(tFixture.pContext, &tFixture.pPanel, NULL) == XUI_OK);
	tFixture.pTitle = xuiPanelGetTitleWidget(tFixture.pPanel);
	attachPanel(&tFixture);
	assert(xuiPanelSetTitle(tFixture.pPanel, sFaultTitle) == XUI_OK);
	assert(pGroup->fontLoadMemory(pGroup, &pOld, "old", 3, 12, XUI_FONT_FORMAT_TTF) == XUI_OK);
	assert(pGroup->fontLoadMemory(pGroup, &pNew, "new", 3, 20, XUI_FONT_FORMAT_TTF) == XUI_OK);
	if ( bClear ) assert(xuiSetDefaultFont(tFixture.pContext, pNew) == XUI_OK);
	assert(xuiPanelSetFont(tFixture.pPanel, pOld) == XUI_OK);
	assert(xuiTestSurfaceCreate(&tRender.tBackend, &tRender.pTarget, 360, 250, XUI_SURFACE_USAGE_TARGET) == XUI_OK);
	assert(xuiRender(tFixture.pContext, tRender.pTarget, NULL, 0) == XUI_OK);
	assert(tRender.iTitleDraws == 1 && tRender.pDrawFont == pOld && composedTitle(&tRender, tFixture.pTitle));

	fillDamageList(tFixture.pContext);
	tRender.iTitleDraws = tRender.iComposed = 0;
	tRender.pDrawFont = NULL;
	assert(onFault(16 * sizeof(xui_rect_i_t), 2) == 0);
	int iSet = xuiPanelSetFont(tFixture.pPanel, bClear ? NULL : pNew);
	unsigned iFired = onFault(0, 0);
	bool bFault = iFired == 1 && iSet == XUI_ERROR_OUT_OF_MEMORY && !xrtGetError();
	/* No retry, layout call, or extra damage before the ordinary frame. */
	int iRender = xuiRender(tFixture.pContext, tRender.pTarget, NULL, 0);
	bool bDraw = bFault && iRender == XUI_OK && tRender.iTitleDraws == 1 && tRender.pDrawFont == pNew;
	bool bCompose = composedTitle(&tRender, tFixture.pTitle);
	printf("%s first title cache draw (clear=%d): faults=%u set=%d render=%d draws=%u newFont=%d\n",
		bDraw ? "PASS" : "FAIL", bClear, iFired, iSet, iRender, tRender.iTitleDraws, tRender.pDrawFont == pNew);
	printf("%s first title cache composition (clear=%d): titleComposed=%d targetBlits=%u\n",
		bCompose ? "PASS" : "FAIL", bClear, bCompose, tRender.iComposed);

	assert(xuiDestroyChecked(tFixture.pContext) == XUI_OK);
	pGroup->surfaceDestroy(pGroup, tRender.pTarget);
	pGroup->fontDestroy(pGroup, pNew);
	pGroup->fontDestroy(pGroup, pOld);
	return bDraw && bCompose;
}
#endif

int main(int argc, char** argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	if ( argc != 1 && (argc != 2 || strcmp(argv[1], "--alloc-fault") != 0) ) return 2;
	rejectedAndNested();
	bool bPass = true;
	for ( int i = 0; i < 4; ++i ) {
		if ( !cleanupFailure((i & 1) != 0, (i & 2) != 0) ) bPass = false;
	}
	for ( int i = 0; i < 8; ++i ) {
		if ( !destroyDuringCleanup((i & 1) != 0, (i & 2) != 0, (i & 4) != 0) ) bPass = false;
	}
	if ( argc == 2 ) {
#ifdef _WIN32
		HMODULE pDll = GetModuleHandleA("xge.dll");
		damage_fault_proc onFault = (damage_fault_proc)GetProcAddress(pDll, "xuiPanelTestDamageAllocationFault");
		slot_fault_proc onSlotFault = (slot_fault_proc)GetProcAddress(pDll, "xuiPanelTestFontSlotFault");
		if ( onFault == NULL || onSlotFault == NULL ) {
#endif
			fputs("--alloc-fault requires the Panel allocator wrap relink\n", stderr);
			return 2;
#ifdef _WIN32
		}
		for ( int i = 0; i < 4; ++i ) {
			if ( !damageAllocationFailure(onFault, (i & 1) != 0, (i & 2) != 0, false) ) bPass = false;
		}
		if ( !damageAllocationFailure(onFault, true, false, true) ) bPass = false;
		if ( !damageAllocationFailure(onFault, true, true, true) ) bPass = false;
		if ( !renderAfterDamageFailure(onFault, false) ) bPass = false;
		if ( !renderAfterDamageFailure(onFault, true) ) bPass = false;
		for ( int i = 0; i < 4; ++i ) {
			if ( !sharedSlotFailure(onSlotFault, onFault, (i & 1) != 0, (i & 2) != 0, false) ) bPass = false;
		}
		if ( !sharedSlotFailure(onSlotFault, onFault, true, true, true) ) bPass = false;
#endif
	}
	puts("PASS owned font and group teardown balances");
	return bPass ? 0 : 1;
}
