#include "xui.h"

#include <float.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_code_layout_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

int main(void)
{
	xui_code_document pDocument;
	xui_code_layout_desc_t tDesc;
	xui_code_layout_line_t arrLines[8];
	xui_code_fold_range_t tFold;
	xui_code_hit_t tHit;
	xui_vec2_t tContent;
	xui_rect_t tTextRect;
	xui_rect_t tCaret;
	char sLongLine[4097];
	char sManyLines[1025];
	const char* sGraphemeLine;
	int iCount;
	int iFailed;
	int iRet;
	int i;

	pDocument = NULL;
	iFailed = 0;

	iRet = xuiCodeDocumentCreate(&pDocument);
	XUI_TEST_CHECK(iRet == XUI_OK, "document create");
	iRet = xuiCodeDocumentSetText(pDocument, "alpha\nbeta\ngamma\ndelta\n");
	XUI_TEST_CHECK(iRet == XUI_OK, "document text");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pDocument = pDocument;
	tDesc.tViewportRect = (xui_rect_t){10.0f, 20.0f, 200.0f, 48.0f};
	tDesc.fLineHeight = 16.0f;
	tDesc.fCharWidth = 8.0f;
	tDesc.fMarginWidth = 40.0f;

	iRet = xuiCodeLayoutBuildVisibleLines(&tDesc, arrLines, 8, &iCount, &tContent, &tTextRect);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout visible lines");
	XUI_TEST_CHECK(iCount == 3, "half-open viewport line count");
	XUI_TEST_CHECK(arrLines[0].iLine == 0 && arrLines[0].tRect.fX == 50.0f && arrLines[0].tRect.fY == 20.0f, "first line rect");
	XUI_TEST_CHECK((int)tContent.fY == 80, "content height");
	XUI_TEST_CHECK(tTextRect.fX == 50.0f && tTextRect.fW == 160.0f, "text rect");
	tDesc.fScrollY = 16.0f;
	iRet = xuiCodeLayoutBuildVisibleLines(&tDesc, arrLines, 8, &iCount, NULL, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && iCount == 3 && arrLines[0].iLine == 1 &&
		arrLines[0].tRect.fY == 20,
		"line touching viewport top is excluded");
	tDesc.fScrollY = 0.0f;

	iRet = xuiCodeLayoutHitTest(&tDesc, 66.0f, 37.0f, &tHit);
	XUI_TEST_CHECK(iRet == XUI_OK && tHit.iLine == 1 && tHit.iOffset == 8, "hit test text");
	iRet = xuiCodeLayoutGetCaretRect(&tDesc, 2, 2, &tCaret);
	XUI_TEST_CHECK(iRet == XUI_OK && tCaret.fX == 66.0f && tCaret.fY == 52.0f, "caret rect");

	memset(&tFold, 0, sizeof(tFold));
	tFold.iSize = sizeof(tFold);
	tFold.iStartLine = 0;
	tFold.iEndLine = 2;
	tFold.iFlags = XUI_CODE_FOLD_COLLAPSED | XUI_CODE_FOLD_HEADER;
	tDesc.pFoldRanges = &tFold;
	tDesc.iFoldRangeCount = 1;
	iRet = xuiCodeLayoutBuildVisibleLines(&tDesc, arrLines, 8, &iCount, &tContent, &tTextRect);
	XUI_TEST_CHECK(iRet == XUI_OK, "folded layout");
	XUI_TEST_CHECK(iCount == 3 && arrLines[0].iLine == 0 && arrLines[1].iLine == 3, "fold hides inner lines");
	iRet = xuiCodeLayoutGetCaretRect(&tDesc, 1, 0, &tCaret);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "hidden caret rejected");

	tDesc.fScrollY = 16.0f;
	iRet = xuiCodeLayoutHitTest(&tDesc, 50.0f, 20.0f, &tHit);
	XUI_TEST_CHECK(iRet == XUI_OK && tHit.iLine == 3, "scroll hit test");

	tDesc.pFoldRanges = NULL;
	tDesc.iFoldRangeCount = 0;
	tDesc.fScrollY = 0.0f;
	tDesc.iTabColumns = 4;
	iRet = xuiCodeDocumentSetText(pDocument, "a\tb\n");
	XUI_TEST_CHECK(iRet == XUI_OK, "tab document text");
	iRet = xuiCodeLayoutBuildVisibleLines(&tDesc, arrLines, 8, &iCount, &tContent, &tTextRect);
	XUI_TEST_CHECK(iRet == XUI_OK && (int)tContent.fX == 40, "tab content width");
	iRet = xuiCodeLayoutGetCaretRect(&tDesc, 0, 2, &tCaret);
	XUI_TEST_CHECK(iRet == XUI_OK && tCaret.fX == 82.0f, "tab caret rect");
	iRet = xuiCodeLayoutHitTest(&tDesc, 82.0f, 20.0f, &tHit);
	XUI_TEST_CHECK(iRet == XUI_OK && tHit.iLine == 0 && tHit.iColumn == 2 && tHit.iOffset == 2, "tab hit test");

	tDesc.tViewportRect.fW = 88.0f;
	tDesc.bWordWrap = 1;
	iRet = xuiCodeDocumentSetText(pDocument, "alpha beta gamma");
	XUI_TEST_CHECK(iRet == XUI_OK, "wrapped document text");
	iRet = xuiCodeLayoutBuildVisibleLines(&tDesc, arrLines, 8, &iCount, &tContent, &tTextRect);
	XUI_TEST_CHECK(iRet == XUI_OK && iCount == 3, "wrapped visual line count");
	XUI_TEST_CHECK(arrLines[0].iStartOffset == 0 && arrLines[0].iEndOffset == 6, "first wrap segment");
	XUI_TEST_CHECK(arrLines[1].iStartOffset == 6 && arrLines[1].iEndOffset == 11, "second wrap segment");
	XUI_TEST_CHECK((int)tContent.fX == 48 && (int)tContent.fY == 48, "wrapped content size");
	iRet = xuiCodeLayoutHitTest(&tDesc, 66.0f, 37.0f, &tHit);
	XUI_TEST_CHECK(iRet == XUI_OK && tHit.iLine == 0 && tHit.iColumn == 8 && tHit.iOffset == 8,
		"wrapped hit test");
	iRet = xuiCodeLayoutGetCaretRect(&tDesc, 0, 8, &tCaret);
	XUI_TEST_CHECK(iRet == XUI_OK && tCaret.fX == 66.0f && tCaret.fY == 36.0f, "wrapped caret rect");

	sGraphemeLine = "A"
		"\xF0\x9F\x91\xA8\xE2\x80\x8D"
		"\xF0\x9F\x91\xA9\xE2\x80\x8D"
		"\xF0\x9F\x91\xA7\xE2\x80\x8D"
		"\xF0\x9F\x91\xA6"
		"B";
	tDesc.tViewportRect.fW = 200.0f;
	tDesc.tViewportRect.fH = 48.0f;
	tDesc.bWordWrap = 0;
	iRet = xuiCodeDocumentSetText(pDocument, sGraphemeLine);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeDocumentGetLength(pDocument) == 27,
		"grapheme document text");
	iRet = xuiCodeLayoutBuildVisibleLines(&tDesc, arrLines, 8, &iCount, &tContent, &tTextRect);
	XUI_TEST_CHECK(iRet == XUI_OK && iCount == 1 && (int)tContent.fX == 24,
		"grapheme content width");
	iRet = xuiCodeLayoutGetCaretRect(&tDesc, 0, 2, &tCaret);
	XUI_TEST_CHECK(iRet == XUI_OK && tCaret.fX == 66.0f && tCaret.fY == 20.0f,
		"grapheme caret rect");
	iRet = xuiCodeLayoutHitTest(&tDesc, 66.0f, 20.0f, &tHit);
	XUI_TEST_CHECK(iRet == XUI_OK && tHit.iColumn == 2 && tHit.iOffset == 26,
		"grapheme hit test");

	tDesc.tViewportRect.fW = 56.0f;
	tDesc.bWordWrap = 1;
	iRet = xuiCodeLayoutBuildVisibleLines(&tDesc, arrLines, 8, &iCount, &tContent, &tTextRect);
	XUI_TEST_CHECK(iRet == XUI_OK && iCount == 2, "grapheme wrapped line count");
	XUI_TEST_CHECK(arrLines[0].iStartOffset == 0 && arrLines[0].iEndOffset == 26 &&
		arrLines[1].iStartOffset == 26 && arrLines[1].iEndOffset == 27,
		"grapheme wrap boundaries");
	iRet = xuiCodeLayoutGetCaretRect(&tDesc, 0, 2, &tCaret);
	XUI_TEST_CHECK(iRet == XUI_OK && tCaret.fX == 50.0f && tCaret.fY == 36.0f,
		"grapheme wrapped caret rect");
	iRet = xuiCodeLayoutHitTest(&tDesc, 50.0f, 37.0f, &tHit);
	XUI_TEST_CHECK(iRet == XUI_OK && tHit.iColumn == 2 && tHit.iOffset == 26,
		"grapheme wrapped hit test");

	for ( i = 0; i < 4096; i++ ) sLongLine[i] = 'x';
	sLongLine[4096] = '\0';
	iRet = xuiCodeDocumentSetText(pDocument, sLongLine);
	XUI_TEST_CHECK(iRet == XUI_OK, "long wrapped document text");
	tDesc.tViewportRect.fW = 48.0f;
	tDesc.tViewportRect.fH = 4096.0f * 16.0f;
	iRet = xuiCodeLayoutBuildVisibleLines(&tDesc, NULL, 0, &iCount, &tContent, &tTextRect);
	XUI_TEST_CHECK(iRet == XUI_OK && iCount == 4096 && (int)tContent.fY == 4096 * 16,
		"long wrapped layout remains linear");
	for ( i = 0; i < 512; i++ ) {
		sManyLines[i * 2] = 'x';
		sManyLines[i * 2 + 1] = '\n';
	}
	sManyLines[1024] = '\0';
	iRet = xuiCodeDocumentSetText(pDocument, sManyLines);
	XUI_TEST_CHECK(iRet == XUI_OK, "many-line document text");
	tDesc.tViewportRect = (xui_rect_t){10, 20, 200, 16};
	tDesc.fMarginWidth = 0.0f;
	tDesc.fScrollY = 511.0f * 16.0f;
	tDesc.bWordWrap = 0;
	iRet = xuiCodeLayoutHitTest(&tDesc, 10.0f, 20.0f, &tHit);
	XUI_TEST_CHECK(iRet == XUI_OK && tHit.iLine == 511 && tHit.iOffset == 1022,
		"high-line hit uses direct visible index");
	iRet = xuiCodeLayoutGetCaretRect(&tDesc, 511, 1, &tCaret);
	XUI_TEST_CHECK(iRet == XUI_OK && tCaret.fX == 18 && tCaret.fY == 20,
		"high-line caret uses direct visible index");

	iRet = xuiCodeLayoutBuildVisibleLines(&tDesc, NULL, -1, &iCount, NULL, NULL);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && iCount == 0,
		"negative line capacity rejected");
	iRet = xuiCodeLayoutBuildVisibleLines(&tDesc, NULL, 1, &iCount, NULL, NULL);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && iCount == 0,
		"missing line output rejected");
	tDesc.pFoldRanges = NULL;
	tDesc.iFoldRangeCount = 1;
	iRet = xuiCodeLayoutBuildVisibleLines(&tDesc, NULL, 0, &iCount, NULL, NULL);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "missing fold ranges rejected");
	tDesc.iFoldRangeCount = 0;
	tDesc.iSize = sizeof(tDesc) - 1u;
	iRet = xuiCodeLayoutBuildVisibleLines(&tDesc, NULL, 0, &iCount, NULL, NULL);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && iCount == 0,
		"undersized layout descriptor rejected");
	tDesc.iSize = sizeof(tDesc);
	tDesc.fScrollY = -1.0f;
	iRet = xuiCodeLayoutBuildVisibleLines(&tDesc, NULL, 0, &iCount, NULL, NULL);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && iCount == 0,
		"negative scroll rejected");
	tDesc.fScrollY = 0.0f;
	tDesc.tViewportRect = (xui_rect_t){INT_MAX, 0, 1, 1};
	iRet = xuiCodeLayoutBuildVisibleLines(&tDesc, NULL, 0, &iCount, NULL, NULL);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && iCount == 0,
		"overflowing integer viewport rejected");
	tDesc.tViewportRect = (xui_rect_t){10, 20, 200, 48};
	tDesc.bWordWrap = 0;
	tDesc.fMarginWidth = 40.6f;
	tDesc.fCharWidth = 8.0f;
	iRet = xuiCodeDocumentSetText(pDocument, "xy");
	XUI_TEST_CHECK(iRet == XUI_OK, "fractional margin document text");
	iRet = xuiCodeLayoutBuildVisibleLines(&tDesc, arrLines, 8, &iCount,
		&tContent, &tTextRect);
	XUI_TEST_CHECK(iRet == XUI_OK && iCount == 1 && tTextRect.fX == 51 &&
		tTextRect.fW == 159 && arrLines[0].tRect.fX == 51,
		"fractional margin snaps shared text edge");
	iRet = xuiCodeLayoutGetCaretRect(&tDesc, 0, 0, &tCaret);
	XUI_TEST_CHECK(iRet == XUI_OK && tCaret.fX == tTextRect.fX,
		"fractional margin caret shares text edge");
	tDesc.fMarginWidth = -1.0f;
	iRet = xuiCodeLayoutHitTest(&tDesc, 51.0f, 20.0f, &tHit);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT,
		"negative margin rejected");
	tDesc.fMarginWidth = 40.0f;
	tDesc.fCharWidth = FLT_MAX;
	iRet = xuiCodeLayoutBuildVisibleLines(&tDesc, NULL, 0, &iCount,
		&tContent, NULL);
	XUI_TEST_CHECK(iRet == XUI_ERROR_LIMIT_EXCEEDED,
		"overflowing content metric rejected");

	/* Fractional metrics must use the same half-open pixel rows for paint and hits. */
	tDesc.fMarginWidth = 0;
	tDesc.fLineHeight = 10.25f;
	tDesc.fCharWidth = 8;
	tDesc.tViewportRect = (xui_rect_t){-7, -3, 64, 31};
	tDesc.iTabColumns = 4;
	for ( int wrap = 0; wrap <= 1; ++wrap ) {
		tDesc.bWordWrap = wrap;
		XUI_TEST_CHECK(xuiCodeDocumentSetText(pDocument, wrap ?
			"0123456789abcdefghijklmnopqrstuv" : "01234567\n89abcdef\nghijklmn\nopqrstuv") == XUI_OK,
			"four visual rows");
		for ( int step = 0; step <= 42; ++step ) {
			tDesc.fScrollY = step * .25f;
			iRet = xuiCodeLayoutBuildVisibleLines(&tDesc, arrLines, 8, &iCount, &tContent, NULL);
			XUI_TEST_CHECK(iRet == XUI_OK && iCount >= 3 && iCount <= 4, "fractional row count");
			for ( int j = 0; j < iCount; ++j ) {
				xui_rect_t row = arrLines[j].tRect;
				XUI_TEST_CHECK(row.fY < 28 && row.fY + row.fH > -3 &&
					(!j || arrLines[j - 1].tRect.fY + arrLines[j - 1].tRect.fH == row.fY),
					"only intersecting pixels are reported");
				for ( int edge = 0; edge <= 1; ++edge ) {
					float y = edge ? row.fY + row.fH - .25f : row.fY;
					XUI_TEST_CHECK(xuiCodeLayoutHitTest(&tDesc, -7, y, &tHit) == XUI_OK &&
						tHit.iOffset == arrLines[j].iStartOffset && tHit.tLineRect.fY == row.fY &&
						xuiCodeLayoutGetCaretRect(&tDesc, tHit.iLine, tHit.iColumn, &tCaret) == XUI_OK &&
						tCaret.fY == row.fY && tCaret.fH == row.fH, "hit and caret share both row edges");
				}
			}
		}
	}
	tDesc.bWordWrap = 0;
	tDesc.fScrollY = 0;
	tDesc.fScrollX = .25f;
	XUI_TEST_CHECK(xuiCodeDocumentSetText(pDocument, "\tx") == XUI_OK &&
		xuiCodeLayoutHitTest(&tDesc, 8.5f, 0, &tHit) == XUI_OK && tHit.iColumn == 0 &&
		xuiCodeLayoutHitTest(&tDesc, 9.0f, 0, &tHit) == XUI_OK && tHit.iColumn == 1,
		"tab uses its actual midpoint without rounding to a cell first");
	/* Insert the base separately so the document gap splits a grapheme. */
	XUI_TEST_CHECK(xuiCodeDocumentSetText(pDocument, "\xCC\x81\tz") == XUI_OK &&
		xuiCodeDocumentReplace(pDocument, 0, 0, "a") == XUI_OK &&
		xuiCodeLayoutHitTest(&tDesc, 1, 0, &tHit) == XUI_OK && tHit.iColumn == 1 && tHit.iOffset == 3 &&
		xuiCodeLayoutGetCaretRect(&tDesc, 0, 1, &tCaret) == XUI_OK && tCaret.fX == 1,
		"edited grapheme spans the gap");

cleanup:
	xuiCodeDocumentDestroy(pDocument);
	if ( iFailed ) return 1;
	printf("xui_code_layout_test passed\n");
	return 0;
}
