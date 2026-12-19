#include "xui.h"
#include "xui_test_recorder.h"

#include <stdio.h>
#include <string.h>
#include <windows.h>

#define LONG_LINE_BYTES (256 * 1024)
#define PATCH_SHAPE_LIMIT (64 * 1024)

#define CHECK(expr, message) \
	do { \
		if ( !(expr) ) { \
			printf("xui_code_edit_long_line_test failed: %s\n", (message)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

static char* __buildLongLine(void)
{
	static const char sPattern[] = "value_123 + other_value; ";
	char* sText;
	int i;

	sText = (char*)xrtMalloc((size_t)LONG_LINE_BYTES + 1u);
	if ( sText == NULL ) return NULL;
	for ( i = 0; i < LONG_LINE_BYTES; i++ ) {
		sText[i] = sPattern[i % ((int)sizeof(sPattern) - 1)];
	}
	sText[LONG_LINE_BYTES] = '\0';
	return sText;
}

static double __nowMs(void)
{
	LARGE_INTEGER tFrequency;
	LARGE_INTEGER tCounter;

	QueryPerformanceFrequency(&tFrequency);
	QueryPerformanceCounter(&tCounter);
	return (double)tCounter.QuadPart * 1000.0 / (double)tFrequency.QuadPart;
}

int main(void)
{
	xui_test_recorder_t tState;
	xui_code_edit_desc_t tDesc;
	xui_context pContext = NULL;
	xui_widget pRoot = NULL;
	xui_widget pCodeEdit = NULL;
	xui_surface pTarget = NULL;
	xui_font pFont = NULL;
	xui_code_document pDocument;
	xui_code_selection_model pSelection;
	xui_code_selection_t tInputSelection;
	xui_code_selection_t tScrollSelection;
	xui_code_edit_text_hit_t tHit = {0};
	xui_code_edit_text_hit_t tLeftHit = {0};
	xui_code_edit_text_hit_t tRightHit = {0};
	xui_code_edit_text_hit_t tGutterHit = {0};
	xui_rect_t tLineStart;
	xui_rect_t tLineEnd;
	char* sText = NULL;
	char* sScrollRepro = NULL;
	char sHitRepro[4096 + 1 + 72 + 1];
	char sInserted[2];
	size_t iInitialShapeBytes;
	size_t iPatchShapeBytes;
	size_t iPaintFreedBefore;
	float fScrollX;
	float fScrollBefore;
	float fScrollAfter;
	float fMarginWidth;
	float fTextLeft;
	float fHitY;
	double fStartMs;
	double fDispatchMs;
	double fRenderMs;
	double fDocumentMs;
	double fSelectionMs;
	double fEnsureMs;
	int iInsertOffset;
	int iDragAnchor;
	int iRet;
	int iFailed = 0;

	memset(&tState, 0, sizeof(tState));
	xuiTestRecorderInit(&tState);
	xuiTestRecorderEnableRetainedText(&tState);
	sText = __buildLongLine();
	CHECK(sText != NULL, "allocate long line");
	iRet = xuiCreate(&pContext);
	CHECK(iRet == XUI_OK && pContext != NULL, "create context");
	iRet = xuiTestRecord(pContext, &tState.hooks);
	CHECK(iRet == XUI_OK, "set proxy");
	iRet = tState.hooks.fontLoadFile(&tState.hooks, &pFont,
		"codeedit_long_line.ttf", 14.0f, 0);
	CHECK(iRet == XUI_OK && pFont != NULL, "load font");
	CHECK(xuiSetDefaultFont(pContext, pFont) == XUI_OK, "set default font");
	CHECK(xuiInputViewport(pContext, 900.0f, 300.0f) == XUI_OK, "set viewport");
	CHECK(xuiWidgetCreate(pContext, &pRoot) == XUI_OK && pRoot != NULL,
		"create root");
	xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 900.0f, 300.0f});
	CHECK(xuiSetRootWidget(pContext, pRoot) == XUI_OK, "set root");
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pFont = pFont;
	tDesc.sText = sText;
	tDesc.sLanguage = "c";
	tDesc.iTabColumns = 4;
	tDesc.iIndentColumns = 4;
	CHECK(xuiCodeEditCreate(pContext, &pCodeEdit, &tDesc) == XUI_OK &&
		pCodeEdit != NULL, "create code edit");
	xuiWidgetSetRect(pCodeEdit, (xui_rect_t){8.0f, 8.0f, 884.0f, 284.0f});
	CHECK(xuiWidgetAddChild(pRoot, pCodeEdit) == XUI_OK, "attach code edit");
	CHECK(xuiTestSurfaceCreate(&tState, &pTarget, 900, 300,
		XUI_SURFACE_USAGE_TARGET) == XUI_OK && pTarget != NULL,
		"create target");
	CHECK(xuiLayout(pContext) == XUI_OK, "initial layout");
	CHECK(xuiUpdate(pContext, 0.016f) == XUI_OK, "initial update");
	CHECK(xuiRender(pContext, pTarget, NULL, 0) == XUI_OK, "initial render");
	iInitialShapeBytes = xuiTestRecorderGetTextShapeBytes(&tState);
	CHECK(iInitialShapeBytes >= LONG_LINE_BYTES,
		"initial render must build the complete chunk cache");
	CHECK(xuiTestRecorderGetTextShapeRangeDrawCount(&tState) > 0,
		"initial render must draw retained chunk ranges");

	xuiTestRecorderResetTextCounters(&tState);
	CHECK(xuiCodeEditSetScroll(pCodeEdit, 500000.0f, 0.0f) == XUI_OK,
		"set distant horizontal scroll");
	CHECK(xuiCodeEditGetScroll(pCodeEdit, &fScrollX, NULL) == XUI_OK,
		"read horizontal scroll");
	CHECK(fScrollX > 100000.0f, "long line must expose its full scroll width");
	CHECK(xuiUpdate(pContext, 0.016f) == XUI_OK, "scroll update");
	CHECK(xuiRender(pContext, pTarget, NULL, 0) == XUI_OK, "scroll render");
	CHECK(xuiTestRecorderGetTextShapeBytes(&tState) < 4096u,
		"scrolling an unchanged line must not reshape it");
	pDocument = xuiCodeEditGetDocument(pCodeEdit);
	pSelection = xuiCodeEditGetSelection(pCodeEdit);
	iInsertOffset = LONG_LINE_BYTES / 2;
	CHECK(xuiCodeSelectionGotoOffset(pSelection, pDocument, iInsertOffset, 0) == XUI_OK,
		"move caret into long line");
	CHECK(xuiSetFocusWidget(pContext, pCodeEdit) == XUI_OK, "focus code edit");
	xuiTestRecorderResetTextCounters(&tState);
	iPaintFreedBefore = tState.iRetainedPaintFreed;
	fStartMs = __nowMs();
	iRet = xuiInputText(pContext, (uint32_t)'Z');
	fDispatchMs = __nowMs() - fStartMs;
	if ( iRet != XUI_OK ) printf("xuiInputText returned %d\n", iRet);
	CHECK(iRet == XUI_OK, "dispatch text input synchronously");
	CHECK(xuiCodeDocumentGetLength(pDocument) == LONG_LINE_BYTES + 1,
		"input must update document length before returning");
	CHECK(xuiCodeDocumentCopyRange(pDocument, iInsertOffset,
		iInsertOffset + 1, sInserted, (int)sizeof(sInserted), NULL) == XUI_OK &&
		sInserted[0] == 'Z', "inserted text must be preserved");
	CHECK(xuiCodeSelectionGetState(pSelection, &tInputSelection) == XUI_OK &&
		tInputSelection.iAnchorOffset == iInsertOffset + 1 &&
		tInputSelection.iCaretOffset == iInsertOffset + 1,
		"input must advance the collapsed selection");
	CHECK(tState.iRetainedPaintFreed > iPaintFreedBefore, "input must release replaced retained paint");
	fStartMs = __nowMs();
	CHECK(xuiUpdate(pContext, 0.016f) == XUI_OK, "edit update");
	CHECK(xuiRender(pContext, pTarget, NULL, 0) == XUI_OK, "edit render");
	fRenderMs = __nowMs() - fStartMs;
	iPatchShapeBytes = xuiTestRecorderGetTextShapeBytes(&tState);
	CHECK(iPatchShapeBytes > 0u && iPatchShapeBytes < PATCH_SHAPE_LIMIT,
		"editing one location must reshape only neighbouring chunks");
	CHECK(xuiTestRecorderGetTextShapeRangeDrawCount(&tState) > 0,
		"edit render must draw retained chunk ranges");
	fStartMs = __nowMs();
	CHECK(xuiCodeDocumentInsert(pDocument, iInsertOffset + 1, "Q") == XUI_OK,
		"direct document insert");
	fDocumentMs = __nowMs() - fStartMs;
	fStartMs = __nowMs();
	CHECK(xuiCodeSelectionGotoOffset(pSelection, pDocument,
		iInsertOffset + 2, 0) == XUI_OK, "selection update");
	fSelectionMs = __nowMs() - fStartMs;
	fStartMs = __nowMs();
	CHECK(xuiCodeEditEnsureCaretVisible(pCodeEdit) == XUI_OK,
		"ensure caret visible");
	fEnsureMs = __nowMs() - fStartMs;

	/* The sampled extent must not replace a previously measured long line.
	 * This used to reset scrollX to zero before pointer hit testing. */
	sScrollRepro = (char*)xrtMalloc(2050u + 12288u + 1u);
	CHECK(sScrollRepro != NULL, "allocate horizontal scroll regression text");
	memset(sScrollRepro, '\n', 2050u);
	memset(sScrollRepro + 2050, 'A', 12288u);
	sScrollRepro[2050 + 12288] = '\0';
	CHECK(xuiCodeEditSetText(pCodeEdit, sScrollRepro) == XUI_OK,
		"set horizontal scroll regression text");
	pDocument = xuiCodeEditGetDocument(pCodeEdit);
	pSelection = xuiCodeEditGetSelection(pCodeEdit);
	CHECK(xuiCodeSelectionGotoOffset(pSelection, pDocument,
		xuiCodeDocumentGetLength(pDocument), 0) == XUI_OK,
		"move caret to unsampled longest line");
	CHECK(xuiCodeEditEnsureCaretVisible(pCodeEdit) == XUI_OK,
		"measure unsampled longest line");
	CHECK(xuiCodeEditSetScroll(pCodeEdit, 50000.0f, 100000.0f) == XUI_OK,
		"set distant scroll for pointer regression");
	CHECK(xuiCodeEditGetScroll(pCodeEdit, &fScrollBefore, NULL) == XUI_OK &&
		fScrollBefore > 10000.0f, "pointer regression must start scrolled");
	CHECK(xuiCodeDocumentInsert(pDocument, 0, "x") == XUI_OK,
		"change version outside unsampled longest line");
	CHECK(xuiInputPointerDown(pContext, 450.0f, 270.0f,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK,
		"queue horizontally scrolled pointer down");
	CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK,
		"dispatch horizontally scrolled pointer down");
	memset(&tScrollSelection, 0, sizeof(tScrollSelection));
	CHECK(xuiCodeSelectionGetState(pSelection, &tScrollSelection) == XUI_OK,
		"read horizontally scrolled pointer selection");
	iDragAnchor = tScrollSelection.iCaretOffset;
	CHECK(xuiCodeEditHitTestText(pCodeEdit, 450.0f, 270.0f, &tHit) == XUI_OK &&
		tHit.iLine == 2050 && tHit.iByteOffset == iDragAnchor &&
		iDragAnchor > 5000 && tScrollSelection.iAnchorOffset == iDragAnchor,
		"scrolled pointer down must agree with the text hit and collapse selection");
	CHECK(xuiCodeEditGetScroll(pCodeEdit, &fScrollAfter, NULL) == XUI_OK &&
		fScrollAfter > fScrollBefore - 0.01f &&
		fScrollAfter < fScrollBefore + 0.01f,
		"pointer down must preserve horizontal scroll");
	CHECK(xuiInputPointerMove(pContext, 1200.0f, 270.0f,
		XUI_POINTER_BUTTON_LEFT) == XUI_OK,
		"queue horizontal drag auto scroll");
	CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK,
		"dispatch horizontal drag auto scroll");
	CHECK(xuiCodeEditGetScroll(pCodeEdit, &fScrollAfter, NULL) == XUI_OK &&
		fScrollAfter > fScrollBefore,
		"horizontal drag must advance scroll");
	CHECK(xuiCodeSelectionGetState(pSelection, &tScrollSelection) == XUI_OK &&
		tScrollSelection.iAnchorOffset == iDragAnchor &&
		tScrollSelection.iCaretOffset > iDragAnchor,
		"horizontal drag must extend the selection without moving the anchor");
	CHECK(xuiInputPointerUp(pContext, 1200.0f, 270.0f,
		XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK,
		"queue horizontal drag end");
	CHECK(xuiDispatchPendingEvents(pContext) == XUI_OK,
		"dispatch horizontal drag end");

	/* A long first row permits scrolling the shorter second row past the gutter. */
	memset(sHitRepro, 'A', 4096);
	sHitRepro[4096] = '\n';
	memset(sHitRepro + 4097, 'B', 72);
	sHitRepro[4097 + 72] = '\0';
	CHECK(xuiCodeEditSetText(pCodeEdit, sHitRepro) == XUI_OK &&
		xuiCodeEditSetDefaultMargins(pCodeEdit, 1, 0, 0, 0) == XUI_OK,
		"set scrolled hit fixture with line number gutter");
	CHECK(xuiCodeEditSetScroll(pCodeEdit, 160.0f, 0.0f) == XUI_OK,
		"scroll the second row partially past the gutter");
	CHECK(xuiCodeEditGetTextOffsetRect(pCodeEdit, 4097, &tLineStart) == XUI_OK &&
		xuiCodeEditGetTextOffsetRect(pCodeEdit, 4097 + 72, &tLineEnd) == XUI_OK &&
		xuiCodeMarginModelGetTotalWidth(xuiCodeEditGetMargins(pCodeEdit), &fMarginWidth) == XUI_OK &&
		fMarginWidth > 2.0f, "get scrolled row and gutter geometry");
	fTextLeft = xuiWidgetGetWorldRect(pCodeEdit).fX + fMarginWidth;
	fHitY = tLineStart.fY + tLineStart.fH * 0.5f;
	CHECK(tLineStart.fX < fTextLeft && tLineEnd.fX > fTextLeft + 8.0f,
		"second row must span the left text clip boundary");
	CHECK(xuiCodeEditHitTestText(pCodeEdit, fTextLeft + 1.0f, fHitY, &tLeftHit) == XUI_OK &&
		xuiCodeEditHitTestText(pCodeEdit, tLineEnd.fX + 8.0f, fHitY, &tRightHit) == XUI_OK &&
		xuiCodeEditHitTestText(pCodeEdit, fTextLeft - 2.0f, fHitY, &tGutterHit) == XUI_OK,
		"hit visible text, trailing whitespace, and gutter on the scrolled row");
	printf("scrolled hit: line_x=%d expected_x=%d inside_left=%d inside_right=%d inside_gutter=%d\n",
		tLeftHit.tLineRect.fX, tLineStart.fX, tLeftHit.bInsideText,
		tRightHit.bInsideText, tGutterHit.bInsideText);
	CHECK(tLeftHit.iLine == 1 && tLeftHit.bInsideText &&
		tLeftHit.iClusterStart >= 4097 && tLeftHit.iClusterEnd <= 4097 + 72 &&
		tLeftHit.iClusterStart < tLeftHit.iClusterEnd,
		"scrolled glyph to the left of the unscrolled origin must hit text");
	CHECK(!tRightHit.bInsideText && tRightHit.iByteOffset == 4097 + 72,
		"space after the visible end must be outside text and clamp to row end");
	CHECK(!tGutterHit.bInsideText, "text hidden by gutter must not hit as visible text");
	CHECK(tLeftHit.tLineRect.fX == tLineStart.fX &&
		tLeftHit.tLineRect.fX + tLeftHit.tLineRect.fW == tLineEnd.fX,
		"line bounds must use scrolled context coordinates like offset rectangles");
cleanup:
	if ( sScrollRepro != NULL ) xrtFree(sScrollRepro);
	if ( sText != NULL ) xrtFree(sText);
	if ( pTarget != NULL && tState.hooks.surfaceDestroy != NULL ) {
		tState.hooks.surfaceDestroy(&tState.hooks, pTarget);
	}
	if ( pContext != NULL ) {
		iRet = xuiDestroyChecked(pContext);
		if ( !iFailed && (iRet != XUI_OK || tState.iRetainedPaintCreated != tState.iRetainedPaintFreed) ) {
			printf("xui_code_edit_long_line_test failed: context close=%d, retained paint created=%zu freed=%zu\n",
				iRet, tState.iRetainedPaintCreated, tState.iRetainedPaintFreed);
			return 1;
		}
	}
	if ( !iFailed ) {
		printf("xui_code_edit_long_line_test passed: initial_shape_bytes=%zu patch_shape_bytes=%zu scroll_x=%.1f dispatch_ms=%.3f render_ms=%.3f document_ms=%.3f selection_ms=%.3f ensure_ms=%.3f retained_paint=%zu\n",
			iInitialShapeBytes, iPatchShapeBytes, fScrollX, fDispatchMs, fRenderMs,
			fDocumentMs, fSelectionMs, fEnsureMs, tState.iRetainedPaintFreed);
	}
	return iFailed ? 1 : 0;
}
