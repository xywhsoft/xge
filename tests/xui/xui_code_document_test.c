#include "xui.h"

#include <stdio.h>
#include <string.h>

static int g_iFailAllocation = -1;
static int g_bAllocationFailed = 0;

static void* __xuiCodeDocumentTestMalloc(size_t iSize)
{
	if ( g_iFailAllocation >= 0 && g_iFailAllocation-- == 0 ) {
		g_bAllocationFailed = 1;
		return NULL;
	}
	return xrtMalloc(iSize);
}

static void* __xuiCodeDocumentTestRealloc(void* pMemory, size_t iSize)
{
	if ( g_iFailAllocation >= 0 && g_iFailAllocation-- == 0 ) {
		g_bAllocationFailed = 1;
		return NULL;
	}
	return xrtRealloc(pMemory, iSize);
}

#define xrtMalloc __xuiCodeDocumentTestMalloc
#define xrtRealloc __xuiCodeDocumentTestRealloc
#include "../../src/xui/code/xui_code_document.c"
#undef xrtMalloc
#undef xrtRealloc

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_code_document_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

typedef struct xui_code_document_change_test_t {
	int iCount;
	xui_code_range_t tRange;
	uint32_t iVersion;
	int iDiagnostic;
} xui_code_document_change_test_t;

typedef struct xui_code_document_edit_test_t {
	int iCount;
	int iStartOffset;
	int iEndOffset;
	int iNewEndOffset;
	int iStartLine;
	int iEndLine;
	int iNewEndLine;
	int bReset;
} xui_code_document_edit_test_t;

static void __xuiCodeDocumentChange(xui_code_document pDocument, xui_code_range_t tRange, uint32_t iVersion, void* pUser)
{
	xui_code_document_change_test_t* pState;

	(void)pDocument;
	pState = (xui_code_document_change_test_t*)pUser;
	if ( pState == NULL ) return;
	pState->iCount++;
	pState->tRange = tRange;
	pState->iVersion = iVersion;
	if ( pState->iDiagnostic )
		xrtSetErrorInfo(XERR_IO, "code-document-test", pState->iDiagnostic, "new change diagnostic");
}

static void __xuiCodeDocumentEdit(xui_code_document pDocument,
	int iStartOffset, int iEndOffset, int iNewEndOffset,
	int iStartLine, int iEndLine, int iNewEndLine, int bReset, void* pUser)
{
	xui_code_document_edit_test_t* pState;

	(void)pDocument;
	pState = (xui_code_document_edit_test_t*)pUser;
	if ( pState == NULL ) return;
	pState->iCount++;
	pState->iStartOffset = iStartOffset;
	pState->iEndOffset = iEndOffset;
	pState->iNewEndOffset = iNewEndOffset;
	pState->iStartLine = iStartLine;
	pState->iEndLine = iEndLine;
	pState->iNewEndLine = iNewEndLine;
	pState->bReset = bReset;
}

static uint32_t __xuiCodeDocumentRandom(uint32_t* pState)
{
	*pState = *pState * 1664525u + 1013904223u;
	return *pState;
}

static int __xuiCodeDocumentValidateLines(xui_code_document pDocument, const char* sText)
{
	int iExpectedStart;
	int iExpectedLine;
	int iLength;
	int iStart;
	int iEnd;
	int i;

	iLength = (int)strlen(sText);
	iExpectedStart = 0;
	iExpectedLine = 0;
	for ( i = 0; i <= iLength; i++ ) {
		if ( i < iLength && sText[i] != '\n' ) continue;
		if ( xuiCodeDocumentGetLineRange(pDocument, iExpectedLine, &iStart, &iEnd) != XUI_OK ) return 0;
		if ( iStart != iExpectedStart || iEnd != i ) {
			printf("line mismatch line=%d actual=%d..%d expected=%d..%d text=[%s]\n",
				iExpectedLine, iStart, iEnd, iExpectedStart, i, sText);
			return 0;
		}
		iExpectedLine++;
		iExpectedStart = i + 1;
	}
	if ( xuiCodeDocumentGetLineCount(pDocument) != iExpectedLine ) {
		printf("line count mismatch actual=%d expected=%d text=[%s]\n",
			xuiCodeDocumentGetLineCount(pDocument), iExpectedLine, sText);
		return 0;
	}
	return 1;
}

static void __xuiCodeDocumentBuildLargeText(char* sText, int iCapacity)
{
	int i;

	for ( i = 0; i + 1 < iCapacity; i++ ) {
		sText[i] = ((i + 1) % 97 == 0) ? '\n' : (char)('a' + i % 26);
	}
	sText[iCapacity - 1] = '\0';
}

static int __xuiCodeDocumentAllocationRollbackTest(void)
{
	xui_code_document pDocument;
	char sLarge[6000];
	uint32_t iVersion;
	int iFailureCount;
	int iPoint;
	int iRet;
	int bSucceeded;

	__xuiCodeDocumentBuildLargeText(sLarge, (int)sizeof(sLarge));
	iFailureCount = 0;
	bSucceeded = 0;
	for ( iPoint = 0; iPoint < 32; iPoint++ ) {
		pDocument = NULL;
		if ( xuiCodeDocumentCreate(&pDocument) != XUI_OK ||
		     xuiCodeDocumentSetText(pDocument, "stable\ntext") != XUI_OK ) {
			xuiCodeDocumentDestroy(pDocument);
			return 0;
		}
		iVersion = xuiCodeDocumentGetVersion(pDocument);
		g_iFailAllocation = iPoint;
		g_bAllocationFailed = 0;
		iRet = xuiCodeDocumentSetText(pDocument, sLarge);
		g_iFailAllocation = -1;
		if ( iRet == XUI_OK ) {
			bSucceeded = 1;
			xuiCodeDocumentDestroy(pDocument);
			break;
		}
		if ( !g_bAllocationFailed || iRet != XUI_ERROR_OUT_OF_MEMORY ||
		     strcmp(xuiCodeDocumentGetText(pDocument), "stable\ntext") != 0 ||
		     xuiCodeDocumentGetVersion(pDocument) != iVersion ||
		     xuiCodeDocumentGetDirty(pDocument) ||
		     xuiCodeDocumentCanUndo(pDocument) ||
		     !__xuiCodeDocumentValidateLines(pDocument, "stable\ntext") ) {
			printf("set-text rollback failed at allocation %d\n", iPoint);
			xuiCodeDocumentDestroy(pDocument);
			return 0;
		}
		iFailureCount++;
		xuiCodeDocumentDestroy(pDocument);
	}
	if ( !bSucceeded || iFailureCount < 3 ) return 0;

	iFailureCount = 0;
	bSucceeded = 0;
	for ( iPoint = 0; iPoint < 48; iPoint++ ) {
		pDocument = NULL;
		if ( xuiCodeDocumentCreate(&pDocument) != XUI_OK ||
		     xuiCodeDocumentSetText(pDocument, "left\nright") != XUI_OK ) {
			xuiCodeDocumentDestroy(pDocument);
			return 0;
		}
		iVersion = xuiCodeDocumentGetVersion(pDocument);
		g_iFailAllocation = iPoint;
		g_bAllocationFailed = 0;
		iRet = xuiCodeDocumentInsert(pDocument, 5, sLarge);
		g_iFailAllocation = -1;
		if ( iRet == XUI_OK ) {
			bSucceeded = 1;
			xuiCodeDocumentDestroy(pDocument);
			break;
		}
		if ( !g_bAllocationFailed || iRet != XUI_ERROR_OUT_OF_MEMORY ||
		     strcmp(xuiCodeDocumentGetText(pDocument), "left\nright") != 0 ||
		     xuiCodeDocumentGetVersion(pDocument) != iVersion ||
		     xuiCodeDocumentGetDirty(pDocument) ||
		     xuiCodeDocumentCanUndo(pDocument) ||
		     !__xuiCodeDocumentValidateLines(pDocument, "left\nright") ) {
			printf("replace rollback failed at allocation %d\n", iPoint);
			xuiCodeDocumentDestroy(pDocument);
			return 0;
		}
		iFailureCount++;
		xuiCodeDocumentDestroy(pDocument);
	}
	return bSucceeded && iFailureCount >= 5;
}

static int __xuiCodeDocumentSaveSnapshotFailureTest(const char* sPath)
{
	xui_code_document pDocument;
	int iRet;
	int bFailed;

	pDocument = NULL;
	if ( xuiCodeDocumentCreate(&pDocument) != XUI_OK ||
	     xuiCodeDocumentSetText(pDocument, "snapshot must exist before save") != XUI_OK ) {
		xuiCodeDocumentDestroy(pDocument);
		return 0;
	}
	xrtFileDelete((str)sPath);
	g_iFailAllocation = 0;
	g_bAllocationFailed = 0;
	iRet = xuiCodeDocumentSaveTextFile(pDocument, sPath, XENCODING_UTF8);
	g_iFailAllocation = -1;
	bFailed = g_bAllocationFailed && iRet == XUI_ERROR_OUT_OF_MEMORY;
	xuiCodeDocumentDestroy(pDocument);
	return bFailed;
}

static int __xuiCodeDocumentEditObserverTest(void)
{
	xui_code_document pDocument;
	xui_code_document_edit_test_t tEdit;
	int iRet;

	pDocument = NULL;
	memset(&tEdit, 0, sizeof(tEdit));
	iRet = xuiCodeDocumentCreate(&pDocument);
	if ( iRet == XUI_OK ) {
		iRet = xuiInternalCodeDocumentSetEditObserver(pDocument,
			__xuiCodeDocumentEdit, &tEdit);
	}
	if ( iRet == XUI_OK ) iRet = xuiCodeDocumentSetText(pDocument, "aa\nbb\ncc");
	if ( iRet != XUI_OK || tEdit.iCount != 1 || !tEdit.bReset ||
	     tEdit.iStartOffset != 0 || tEdit.iEndOffset != 0 ||
	     tEdit.iNewEndOffset != 8 || tEdit.iStartLine != 0 ||
	     tEdit.iEndLine != 0 || tEdit.iNewEndLine != 2 ) goto failed;
	iRet = xuiCodeDocumentInsert(pDocument, 0, "x\r\ny");
	if ( iRet != XUI_OK || tEdit.iCount != 2 || tEdit.bReset ||
	     tEdit.iStartOffset != 0 || tEdit.iEndOffset != 0 ||
	     tEdit.iNewEndOffset != 3 || tEdit.iStartLine != 0 ||
	     tEdit.iEndLine != 0 || tEdit.iNewEndLine != 1 ) goto failed;
	iRet = xuiCodeDocumentUndo(pDocument);
	if ( iRet != XUI_OK || tEdit.iCount != 3 || tEdit.bReset ||
	     tEdit.iStartOffset != 0 || tEdit.iEndOffset != 3 ||
	     tEdit.iNewEndOffset != 0 || tEdit.iStartLine != 0 ||
	     tEdit.iEndLine != 1 || tEdit.iNewEndLine != 0 ) goto failed;
	iRet = xuiCodeDocumentRedo(pDocument);
	if ( iRet != XUI_OK || tEdit.iCount != 4 || tEdit.bReset ||
	     tEdit.iStartOffset != 0 || tEdit.iEndOffset != 0 ||
	     tEdit.iNewEndOffset != 3 || tEdit.iStartLine != 0 ||
	     tEdit.iEndLine != 0 || tEdit.iNewEndLine != 1 ) goto failed;
	iRet = xuiInternalCodeDocumentSetEditObserver(pDocument, NULL, NULL);
	if ( iRet != XUI_OK ) goto failed;
	iRet = xuiCodeDocumentInsert(pDocument, 0, "z");
	if ( iRet != XUI_OK || tEdit.iCount != 4 ) goto failed;
	xuiCodeDocumentDestroy(pDocument);
	return 1;

failed:
	xuiCodeDocumentDestroy(pDocument);
	return 0;
}

int main(int argc, char** argv)
{
	xui_code_document pDocument;
	xui_code_document_change_test_t tChange;
	xui_code_range_t tEditRange;
	const char* sFile;
	const char* sBadUtf8;
	uint32_t iVersion;
	int iChangeCount;
	int iStart;
	int iEnd;
	int iLine;
	int iColumn;
	int iOffset;
	char cByte;
	char sRange[32];
	char sReference[8192];
	const char* arrInsert[] = {"x", "\n", "ab", "", "q\nr"};
	uint32_t iRandomState;
	int iReferenceLength;
	int iInsertLength;
	int iIteration;
	int iPattern;
	int iFailed;
	int iRet;

	pDocument = NULL;
	iFailed = 0;
	sFile = argc > 1 ? argv[1] : "build/xui_code_document_tmp.txt";
	sBadUtf8 = "\xC3\x28";
	memset(&tChange, 0, sizeof(tChange));

	iRet = xuiCodeDocumentCreate(&pDocument);
	XUI_TEST_CHECK(iRet == XUI_OK && pDocument != NULL, "create document");
	XUI_TEST_CHECK(__xuiCodeDocumentEditObserverTest(),
		"internal edit observer reports reset, edit, undo and redo geometry");
	iRet = xuiCodeDocumentSetChangeCallback(pDocument, __xuiCodeDocumentChange, &tChange);
	XUI_TEST_CHECK(iRet == XUI_OK, "set change callback");
	XUI_TEST_CHECK(strcmp(xuiCodeDocumentGetText(pDocument), "") == 0, "initial text");
	XUI_TEST_CHECK(xuiCodeDocumentGetLength(pDocument) == 0, "initial length");
	XUI_TEST_CHECK(xuiCodeDocumentGetLineCount(pDocument) == 1, "initial line count");

	iRet = xuiCodeDocumentSetText(pDocument, "one\r\ntwo\rthree\n");
	XUI_TEST_CHECK(iRet == XUI_OK, "set text");
	XUI_TEST_CHECK(strcmp(xuiCodeDocumentGetText(pDocument), "one\ntwo\nthree\n") == 0, "newline normalization");
	XUI_TEST_CHECK(xuiCodeDocumentGetLineCount(pDocument) == 4, "line count after set");
	iRet = xuiCodeDocumentGetLineRange(pDocument, 1, &iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == 4 && iEnd == 7, "line range");
	iRet = xuiCodeDocumentOffsetToLineColumn(pDocument, 5, &iLine, &iColumn);
	XUI_TEST_CHECK(iRet == XUI_OK && iLine == 1 && iColumn == 1, "offset to line column");
	iRet = xuiCodeDocumentOffsetToLineColumn(pDocument, 4, &iLine, &iColumn);
	XUI_TEST_CHECK(iRet == XUI_OK && iLine == 1 && iColumn == 0, "line start offset mapping");
	iRet = xuiCodeDocumentLineColumnToOffset(pDocument, 2, 2, &iOffset);
	XUI_TEST_CHECK(iRet == XUI_OK && iOffset == 10, "line column to offset");
	XUI_TEST_CHECK(!xuiCodeDocumentGetDirty(pDocument), "set text clean");

	iRet = xuiCodeDocumentSetTextLength(pDocument, "alpha\r\nbeta\nignored", 12);
	XUI_TEST_CHECK(iRet == XUI_OK, "set text length");
	XUI_TEST_CHECK(strcmp(xuiCodeDocumentGetText(pDocument), "alpha\nbeta\n") == 0, "set text length ignores trailing bytes");
	XUI_TEST_CHECK(xuiCodeDocumentGetLineCount(pDocument) == 3, "line count after set length");
	iVersion = xuiCodeDocumentGetVersion(pDocument);
	iChangeCount = tChange.iCount;
	iRet = xuiCodeDocumentReplace(pDocument, 0, 5, "alpha");
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeDocumentGetVersion(pDocument) == iVersion &&
		tChange.iCount == iChangeCount && !xuiCodeDocumentCanUndo(pDocument),
		"identical replacement is a no-op");

	iRet = xuiCodeDocumentSetText(pDocument, "a\xE4\xBD\xA0" "b\n");
	XUI_TEST_CHECK(iRet == XUI_OK, "set unicode text");
	iRet = xuiCodeDocumentOffsetToLineColumn(pDocument, 4, &iLine, &iColumn);
	XUI_TEST_CHECK(iRet == XUI_OK && iLine == 0 && iColumn == 2, "unicode offset to character column");
	iRet = xuiCodeDocumentOffsetToLineColumn(pDocument, 2, &iLine, &iColumn);
	XUI_TEST_CHECK(iRet == XUI_OK && iLine == 0 && iColumn == 1, "unicode middle byte clamps to character");
	iRet = xuiCodeDocumentLineColumnToOffset(pDocument, 0, 2, &iOffset);
	XUI_TEST_CHECK(iRet == XUI_OK && iOffset == 4, "unicode character column to offset");

	iVersion = xuiCodeDocumentGetVersion(pDocument);
	iRet = xuiCodeDocumentSetText(pDocument, "one\ntwo\nthree\n");
	XUI_TEST_CHECK(iRet == XUI_OK, "reset after unicode mapping");
	iVersion = xuiCodeDocumentGetVersion(pDocument);
	iChangeCount = tChange.iCount;
	iRet = xuiCodeDocumentInsert(pDocument, 0, "zero\n");
	XUI_TEST_CHECK(iRet == XUI_OK, "insert");
	XUI_TEST_CHECK(tChange.iCount == iChangeCount + 1 && tChange.tRange.iStart == 0 && tChange.tRange.iEnd == 5 && tChange.iVersion == xuiCodeDocumentGetVersion(pDocument), "insert change callback");
	XUI_TEST_CHECK(strcmp(xuiCodeDocumentGetText(pDocument), "zero\none\ntwo\nthree\n") == 0, "insert text");
	iRet = xuiCodeDocumentGetLastEditRange(pDocument, &tEditRange);
	XUI_TEST_CHECK(iRet == XUI_OK && tEditRange.iStart == 0 && tEditRange.iEnd == 5, "insert edit range");
	XUI_TEST_CHECK(xuiCodeDocumentGetDirty(pDocument), "insert dirty");
	XUI_TEST_CHECK(xuiCodeDocumentGetVersion(pDocument) == iVersion + 1u, "version after insert");
	XUI_TEST_CHECK(xuiCodeDocumentCanUndo(pDocument), "can undo insert");

	iRet = xuiCodeDocumentDelete(pDocument, 5, 9);
	XUI_TEST_CHECK(iRet == XUI_OK, "delete");
	iRet = xuiCodeDocumentGetLastEditRange(pDocument, &tEditRange);
	XUI_TEST_CHECK(iRet == XUI_OK && tEditRange.iStart == 5 && tEditRange.iEnd == 5, "delete edit range");
	XUI_TEST_CHECK(strcmp(xuiCodeDocumentGetText(pDocument), "zero\ntwo\nthree\n") == 0, "delete text");
	iRet = xuiCodeDocumentReplace(pDocument, 5, 8, "TWO");
	XUI_TEST_CHECK(iRet == XUI_OK, "replace");
	iRet = xuiCodeDocumentGetLastEditRange(pDocument, &tEditRange);
	XUI_TEST_CHECK(iRet == XUI_OK && tEditRange.iStart == 5 && tEditRange.iEnd == 8, "replace edit range");
	XUI_TEST_CHECK(strcmp(xuiCodeDocumentGetText(pDocument), "zero\nTWO\nthree\n") == 0, "replace text");

	iRet = xuiCodeDocumentUndo(pDocument);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeDocumentGetText(pDocument), "zero\ntwo\nthree\n") == 0, "undo replace");
	iRet = xuiCodeDocumentUndo(pDocument);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeDocumentGetText(pDocument), "zero\none\ntwo\nthree\n") == 0, "undo delete");
	iRet = xuiCodeDocumentRedo(pDocument);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeDocumentGetText(pDocument), "zero\ntwo\nthree\n") == 0, "redo delete");

	iRet = xuiCodeDocumentSetDirty(pDocument, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiCodeDocumentGetDirty(pDocument), "set clean");
	iRet = xuiCodeDocumentInsert(pDocument, xuiCodeDocumentGetLength(pDocument), "tail");
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeDocumentGetDirty(pDocument), "dirty after clean edit");
	iRet = xuiCodeDocumentSetText(pDocument, "forced dirty");
	XUI_TEST_CHECK(iRet == XUI_OK, "reset for forced dirty");
	XUI_TEST_CHECK(xuiCodeDocumentSetDirty(pDocument, 1) == XUI_OK &&
		xuiCodeDocumentInsert(pDocument, xuiCodeDocumentGetLength(pDocument), "!") == XUI_OK &&
		xuiCodeDocumentUndo(pDocument) == XUI_OK && xuiCodeDocumentGetDirty(pDocument),
		"explicit dirty survives edit undo");
	XUI_TEST_CHECK(xuiCodeDocumentSetDirty(pDocument, 0) == XUI_OK &&
		!xuiCodeDocumentGetDirty(pDocument), "explicit dirty can be cleared");

	iRet = xuiCodeDocumentSetText(pDocument, "a\nb\nc");
	XUI_TEST_CHECK(iRet == XUI_OK, "reset text");
	iRet = xuiCodeDocumentBeginEdit(pDocument);
	XUI_TEST_CHECK(iRet == XUI_OK, "begin edit");
	iRet = xuiCodeDocumentInsert(pDocument, 1, "1");
	XUI_TEST_CHECK(iRet == XUI_OK, "transaction insert 1");
	iRet = xuiCodeDocumentInsert(pDocument, 3, "2");
	XUI_TEST_CHECK(iRet == XUI_OK, "transaction insert 2");
	iRet = xuiCodeDocumentEndEdit(pDocument);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeDocumentGetText(pDocument), "a1\n2b\nc") == 0, "transaction text");
	XUI_TEST_CHECK(tChange.tRange.iStart == 1 && tChange.tRange.iEnd == 4, "transaction change range");
	iRet = xuiCodeDocumentGetLastEditRange(pDocument, &tEditRange);
	XUI_TEST_CHECK(iRet == XUI_OK && tEditRange.iStart == 1 && tEditRange.iEnd == 4, "transaction edit range");
	iRet = xuiCodeDocumentUndo(pDocument);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeDocumentGetText(pDocument), "a\nb\nc") == 0, "transaction undo");
	XUI_TEST_CHECK(tChange.tRange.iStart == 0 && tChange.tRange.iEnd == xuiCodeDocumentGetLength(pDocument), "undo change callback");

	iRet = xuiCodeDocumentSetText(pDocument, sBadUtf8);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && strstr(xuiCodeDocumentGetLastError(pDocument), "UTF-8") != NULL, "reject invalid utf8");
	XUI_TEST_CHECK(strcmp(xuiCodeDocumentGetText(pDocument), "a\nb\nc") == 0, "invalid utf8 does not mutate");

	iRet = xuiCodeDocumentSetText(pDocument, "");
	XUI_TEST_CHECK(iRet == XUI_OK, "reset for typing coalescing");
	XUI_TEST_CHECK(xuiCodeDocumentInsert(pDocument, 0, "a") == XUI_OK, "typing insert a");
	XUI_TEST_CHECK(xuiCodeDocumentInsert(pDocument, 1, "b") == XUI_OK, "typing insert b");
	XUI_TEST_CHECK(xuiCodeDocumentInsert(pDocument, 2, "c") == XUI_OK, "typing insert c");
	XUI_TEST_CHECK(strcmp(xuiCodeDocumentGetText(pDocument), "abc") == 0, "typing text");
	XUI_TEST_CHECK(xuiCodeDocumentUndo(pDocument) == XUI_OK, "typing undo");
	XUI_TEST_CHECK(strcmp(xuiCodeDocumentGetText(pDocument), "") == 0, "typing coalesced undo");
	XUI_TEST_CHECK(xuiCodeDocumentRedo(pDocument) == XUI_OK, "typing redo");
	XUI_TEST_CHECK(strcmp(xuiCodeDocumentGetText(pDocument), "abc") == 0, "typing coalesced redo");

	XUI_TEST_CHECK(xuiCodeDocumentDelete(pDocument, 2, 3) == XUI_OK, "backspace c");
	XUI_TEST_CHECK(xuiCodeDocumentDelete(pDocument, 1, 2) == XUI_OK, "backspace b");
	XUI_TEST_CHECK(xuiCodeDocumentDelete(pDocument, 0, 1) == XUI_OK, "backspace a");
	XUI_TEST_CHECK(strcmp(xuiCodeDocumentGetText(pDocument), "") == 0, "backspace text");
	XUI_TEST_CHECK(xuiCodeDocumentUndo(pDocument) == XUI_OK, "backspace undo");
	XUI_TEST_CHECK(strcmp(xuiCodeDocumentGetText(pDocument), "abc") == 0, "backspace coalesced undo");

	iRet = xuiCodeDocumentSetText(pDocument, "abcdef");
	XUI_TEST_CHECK(iRet == XUI_OK, "range read reset");
	XUI_TEST_CHECK(xuiCodeDocumentDelete(pDocument, 2, 4) == XUI_OK, "range read creates middle gap");
	XUI_TEST_CHECK(xuiCodeDocumentInsert(pDocument, 2, "CDE") == XUI_OK, "range read inserts before gap");
	iRet = xuiCodeDocumentCopyRange(pDocument, 1, 6, sRange, (int)sizeof(sRange), &iOffset);
	XUI_TEST_CHECK(iRet == XUI_OK && iOffset == 5 && strcmp(sRange, "bCDEe") == 0,
		"copy range spans gap");
	iRet = xuiCodeDocumentGetByte(pDocument, 5, &cByte);
	XUI_TEST_CHECK(iRet == XUI_OK && cByte == 'e', "get byte after gap");

	iRet = xuiCodeDocumentSetText(pDocument, "alpha\nbeta\ngamma\n");
	XUI_TEST_CHECK(iRet == XUI_OK, "random edit reset");
	strcpy(sReference, "alpha\nbeta\ngamma\n");
	iReferenceLength = (int)strlen(sReference);
	iRandomState = 0xC0DE1234u;
	for ( iIteration = 0; iIteration < 1000; iIteration++ ) {
		iStart = (int)(__xuiCodeDocumentRandom(&iRandomState) % (uint32_t)(iReferenceLength + 1));
		iEnd = iStart + (int)(__xuiCodeDocumentRandom(&iRandomState) %
			(uint32_t)(iReferenceLength - iStart + 1));
		iPattern = (int)(__xuiCodeDocumentRandom(&iRandomState) %
			(uint32_t)(sizeof(arrInsert) / sizeof(arrInsert[0])));
		iInsertLength = (int)strlen(arrInsert[iPattern]);
		if ( iReferenceLength - (iEnd - iStart) + iInsertLength >= (int)sizeof(sReference) ) {
			iPattern = 3;
			iInsertLength = 0;
		}
		memmove(sReference + iStart + iInsertLength, sReference + iEnd,
			(size_t)(iReferenceLength - iEnd) + 1u);
		memcpy(sReference + iStart, arrInsert[iPattern], (size_t)iInsertLength);
		iReferenceLength += iInsertLength - (iEnd - iStart);
		iRet = xuiCodeDocumentReplace(pDocument, iStart, iEnd, arrInsert[iPattern]);
		XUI_TEST_CHECK(iRet == XUI_OK, "random edit replace");
		XUI_TEST_CHECK(xuiCodeDocumentGetLength(pDocument) == iReferenceLength &&
			strcmp(xuiCodeDocumentGetText(pDocument), sReference) == 0,
			"random edit text matches reference");
		if ( !__xuiCodeDocumentValidateLines(pDocument, sReference) ) {
			printf("random edit iteration=%d replace=%d..%d insert=[%s]\n",
				iIteration, iStart, iEnd, arrInsert[iPattern]);
			XUI_TEST_CHECK(0, "random edit line index matches reference");
		}
	}

	iRet = xuiCodeDocumentSetText(pDocument, "file\r\ntext");
	XUI_TEST_CHECK(iRet == XUI_OK, "set file text");
	XUI_TEST_CHECK(__xuiCodeDocumentSaveSnapshotFailureTest(sFile),
		"save propagates snapshot allocation failure");
	xrtSetErrorInfo(XERR_IO, "code-document-test", 123, "existing diagnostic");
	const xerror* ambient = xrtGetError();
	XUI_TEST_CHECK(ambient != NULL, "inject existing diagnostic");
	iRet = xuiCodeDocumentInsert(pDocument, xuiCodeDocumentGetLength(pDocument), "!");
	XUI_TEST_CHECK(iRet == XUI_OK, "an existing diagnostic does not fail a detached edit");
	XUI_TEST_CHECK(xuiCodeDocumentGetDirty(pDocument), "file edit is dirty before save");
	XUI_TEST_CHECK(xrtGetError() == ambient, "detached edit preserves the existing diagnostic");
	iRet = xuiCodeDocumentSaveTextFile(pDocument, sFile, XENCODING_UTF8);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiCodeDocumentGetDirty(pDocument),
		"successful save establishes clean baseline");
	XUI_TEST_CHECK(xrtGetError() == ambient, "detached save preserves the existing diagnostic");
	iRet = xuiCodeDocumentUndo(pDocument);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeDocumentGetDirty(pDocument),
		"undo away from saved state is dirty");
	iRet = xuiCodeDocumentRedo(pDocument);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiCodeDocumentGetDirty(pDocument),
		"redo to saved state is clean");
	iRet = xuiCodeDocumentSetText(pDocument, "");
	XUI_TEST_CHECK(iRet == XUI_OK, "clear before load");
	iRet = xuiCodeDocumentLoadTextFile(pDocument, sFile, XENCODING_UTF8);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeDocumentGetText(pDocument), "file\ntext!") == 0 &&
		!xuiCodeDocumentGetDirty(pDocument), "load text file");
	XUI_TEST_CHECK(xrtGetError() == ambient, "detached load and history preserve the existing diagnostic");
	tChange.iDiagnostic = 456;
	iRet = xuiCodeDocumentInsert(pDocument, 0, "x");
	XUI_TEST_CHECK(iRet == XUI_ERROR_CALLBACK_FAILED && xrtErrorCode(xrtGetError()) == 456,
		"a new callback diagnostic is still reported instead of the existing one");
	tChange.iDiagnostic = 0;
	xrtErrorFree(xrtTakeError());
	XUI_TEST_CHECK(__xuiCodeDocumentAllocationRollbackTest(),
		"allocation failures preserve document state");

cleanup:
	xrtFileDelete((str)sFile);
	xuiCodeDocumentDestroy(pDocument);
	if ( iFailed ) return 1;
	printf("xui_code_document_test passed\n");
	return 0;
}
