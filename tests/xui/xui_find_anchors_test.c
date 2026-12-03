#include "xui.h"

#include <stdio.h>
#include <string.h>

#define RX XUI_FIND_REGEX
#define BACK XUI_FIND_BACKWARD
#define WRAP XUI_FIND_WRAP
#define LINES XUI_FIND_MULTILINE

typedef struct find_case_t {
	const char* sName;
	const char* sText;
	const char* sPattern;
	int iCaret;
	int iRangeStart;
	int iRangeEnd;
	uint32_t iFlags;
	int iStart;
	int iEnd;
} find_case_t;

static int check_find(const find_case_t* pCase, int bLocate)
{
	xui_find_result_t tResult;
	char sError[64];
	int iTextLength = (int)strlen(pCase->sText);
	int bFound = pCase->iStart >= 0;
	int iExpected = bLocate ? bFound : (bFound ? XUI_OK : XUI_ERROR_UNSUPPORTED);
	int iStatus;

	memset(&tResult, 0x7F, sizeof(tResult));
	if ( bLocate ) {
		iStatus = xuiFindLocateText(pCase->sText, iTextLength, pCase->sPattern, pCase->iCaret,
			pCase->iRangeStart, pCase->iRangeEnd, pCase->iFlags, &tResult, sError, sizeof(sError));
	} else {
		iStatus = xuiFindText(pCase->sText, iTextLength, pCase->sPattern, pCase->iCaret,
			pCase->iRangeStart, pCase->iRangeEnd, pCase->iFlags, &tResult, sError, sizeof(sError));
	}
	if ( iStatus == iExpected &&
	     strcmp(sError, !bFound && !bLocate ? "not found" : "") == 0 &&
	     (bFound ? tResult.iSize == sizeof(tResult) &&
	       tResult.iStart == pCase->iStart && tResult.iEnd == pCase->iEnd :
	       tResult.iSize == 0 && tResult.iStart == 0 && tResult.iEnd == 0) &&
	     (!bFound || pCase->sPattern[0] != '(' ||
	       (tResult.iCaptureCount == 2 && tResult.arrCaptures[1].iStart == pCase->iStart &&
	        tResult.arrCaptures[1].iEnd == pCase->iEnd)) ) return 0;
	printf("FAIL %s (%s): status %d span [%d,%d), expected %d [%d,%d); %s\n",
		pCase->sName, bLocate ? "LocateText" : "FindText", iStatus, tResult.iStart, tResult.iEnd,
		iExpected, pCase->iStart, pCase->iEnd, sError);
	return 1;
}

static int check_collect_replace(void)
{
	const char sText[] = "xx ab tail";
	const char sPattern[] = "(ab)$";
	xui_find_matches_t* pMatches = NULL;
	const xui_find_result_t* pItems = NULL;
	size_t iStored = 0;
	char* sOutput = NULL;
	int iLength = 0, iCount = 0, iFailures = 0;

	if ( xuiFindCollectMatches(sText, -1, sPattern, 1, 5, RX | BACK | WRAP, -1,
		&pMatches, NULL, 0) != XUI_OK || xuiFindMatchesCount(pMatches) != 1 ||
	     xuiFindMatchesGet(pMatches, &pItems, &iStored) != XUI_OK || iStored != 1 || pItems == NULL ||
	     pItems[0].iStart != 3 || pItems[0].iEnd != 5 || pItems[0].iCaptureCount != 2 ||
	     pItems[0].arrCaptures[1].iStart != 3 || pItems[0].arrCaptures[1].iEnd != 5 ) {
		puts("FAIL collect at explicit end");
		iFailures++;
	}
	xuiFindMatchesRelease(pMatches);
	if ( xuiFindReplaceAllText(sText, -1, sPattern, "<$1>", 1, 5, RX | BACK | WRAP,
		&sOutput, &iLength, &iCount, NULL, 0) != XUI_OK ||
	     iLength != 12 || iCount != 1 || sOutput == NULL || strcmp(sOutput, "xx <ab> tail") != 0 ) {
		puts("FAIL replace at explicit end");
		iFailures++;
	}
	xuiFindFreeText(sOutput);
	return iFailures;
}

static int check_grapheme_iteration(void)
{
	char sText[] = "e\xCC\x81x";
	const char sPattern[] = "(e\xCC\x81|\xCC\x81x)";
	xui_find_matches_t* pMatches = NULL;
	const xui_find_result_t* pItems = NULL;
	size_t iStored = 0;
	char* sOutput = NULL;
	int iLength = 0, iCount = 0, iFailures = 0;

	/* The stored projection is non-overlapping and owns its offsets and captures. */
	int iRet = xuiFindCollectMatches(sText, -1, sPattern, 0, -1, RX, -1, &pMatches, NULL, 0);
	if ( iRet == XUI_OK ) iRet = xuiFindMatchesAddRef(pMatches);
	if ( iRet == XUI_OK ) {
		xuiFindMatchesRelease(pMatches);
		sText[0] = 'f';
		iRet = xuiFindMatchesGet(pMatches, &pItems, &iStored);
	}
	if ( iRet != XUI_OK || xuiFindMatchesCount(pMatches) != 1 || iStored != 1 || pItems == NULL ||
	     pItems[0].iStart != 0 || pItems[0].iEnd != 3 || pItems[0].iCaptureCount != 2 ||
	     pItems[0].arrCaptures[1].iStart != 0 || pItems[0].arrCaptures[1].iEnd != 3 ) {
		puts("FAIL retained non-overlapping grapheme projection");
		iFailures++;
	}
	xuiFindMatchesRelease(pMatches);
	sText[0] = 'e';
	if ( xuiFindReplaceAllText(sText, -1, "a*", "_", 0, -1, RX,
		&sOutput, &iLength, &iCount, NULL, 0) != XUI_OK ||
	     iLength != 7 || iCount != 3 || sOutput == NULL || strcmp(sOutput, "_e\xCC\x81_x_") != 0 ) {
		puts("FAIL zero-width replace still progresses by grapheme");
		iFailures++;
	}
	xuiFindFreeText(sOutput);
	return iFailures;
}

int main(void)
{
	static const find_case_t arrCases[] = {
		{"backward dollar is not caret", "abc def", "$", 3, 0, -1, RX | BACK, -1, -1},
		{"backward capture is not clipped", "abc def", "(abc)$", 3, 0, -1, RX | BACK, -1, -1},
		{"backward wrap reaches true end", "abc def", "$", 3, 0, -1, RX | BACK | WRAP, 7, 7},
		{"forward wrap cannot create dollar match", "abc def", "(abc)$", 3, 0, -1, RX | WRAP, -1, -1},
		{"forward finds true end", "abc def", "(def)$", 3, 0, -1, RX | WRAP, 4, 7},
		{"backward finds true end at caret", "abc def", "$", 7, 0, -1, RX | BACK, 7, 7},
		{"explicit end bounds backward capture", "abc def", "(bc)$", 3, 1, 3, RX | BACK, 1, 3},
		{"explicit end bounds forward capture", "abc def", "(bc)$", 1, 1, 3, RX, 1, 3},
		{"caret before explicit end is not end", "abc def", "$", 2, 1, 3, RX | BACK, -1, -1},
		{"backward wrap reaches explicit end", "abc def", "$", 2, 1, 3, RX | BACK | WRAP, 3, 3},
		{"empty explicit range has real end", "abc def", "$", 2, 3, 3, RX | BACK, 3, 3},
		{"absolute start survives forward wrap", "abc def", "^abc", 3, 0, -1, RX | WRAP, 0, 3},
		{"range start is not absolute start", "abc def", "^bc", 3, 1, 3, RX | BACK, -1, -1},
		{"multiline end at caret", "ab\nab tail", "(ab)$", 2, 0, -1, RX | BACK | LINES, 0, 2},
		{"multiline backward skips artificial end", "ab\nab tail", "(ab)$", 5, 0, -1, RX | BACK | LINES, 0, 2},
		{"multiline forward wrap finds earlier line", "ab\nab tail", "(ab)$", 5, 0, -1, RX | WRAP | LINES, 0, 2},
		{"newline does not enable multiline by itself", "ab\nab tail", "(ab)$", 2, 0, -1, RX | BACK, -1, -1},
		{"latest overlapping backward match", "ababa", "aba", 5, 0, -1, RX | BACK, 2, 5},
		{"later overlap crossing caret is ineligible", "ababa", "aba", 4, 0, -1, RX | BACK, 0, 3},
		{"continue after a match crossing caret", "abac", "abac|b", 2, 0, -1, RX | BACK, 1, 2},
		{"latest reverse match starts inside a grapheme", "e\xCC\x81x", "(e\xCC\x81|\xCC\x81x)", 4, 0, -1, RX | BACK, 1, 4},
		{"reverse retry after a grapheme match crosses the caret", "e\xCC\x81x", "(e\xCC\x81x|\xCC\x81)", 3, 0, -1, RX | BACK, 1, 3},
		{"forward wrapped retry after a grapheme match crosses the caret", "e\xCC\x81x", "(e\xCC\x81x|\xCC\x81)", 3, 0, -1, RX | WRAP, 1, 3},
		{"reverse still rejects an overlap crossing the caret", "e\xCC\x81x", "(e\xCC\x81|\xCC\x81x)", 3, 0, -1, RX | BACK, 0, 3},
		{"forward byte regex can start within a scalar", "\xC3\xA9", "(\\C)", 1, 0, -1, RX, 1, 2},
		{"reverse byte regex finds the last byte of a scalar", "\xC3\xA9", "(\\C)", 2, 0, -1, RX | BACK, 1, 2},
		{"reverse byte regex wrap finds the last byte of a scalar", "\xC3\xA9", "(\\C)", 0, 0, -1, RX | BACK | WRAP, 1, 2},
		{"reverse byte regex preserves overlapping byte matches", "\xF0\x9F\x98\x80", "(\\C{2})", 4, 0, -1, RX | BACK, 2, 4},
		{"reverse byte regex respects an interior caret", "\xF0\x9F\x98\x80", "(\\C{2})", 3, 0, -1, RX | BACK, 1, 3},
		{"reverse scalar regex still finds an entire scalar", "\xF0\x9F\x98\x80", "(.)", 4, 0, -1, RX | BACK, 0, 4},
		{"forward wrap excludes crossing spans", "xxabc", "abc", 3, 0, -1, RX | WRAP, -1, -1},
		{"UTF-8 interior caret cannot split scalar", "A\xF0\x9F\x98\x80" "B", ".", 3, 0, -1, RX | BACK, 0, 1},
		{"UTF-8 boundary admits a full scalar", "A\xF0\x9F\x98\x80" "B", ".", 5, 0, -1, RX | BACK, 1, 5},
		{"dollar ignores UTF-8 interior caret", "A\xF0\x9F\x98\x80" "B", "$", 3, 0, -1, RX | BACK, -1, -1},
		{"dollar accepts explicit UTF-8 boundary", "A\xF0\x9F\x98\x80" "B", "$", 5, 1, 5, RX | BACK, 5, 5},
		{"reversed range and large caret normalize", "abc def", "(bc)$", 99, 3, 1, RX | BACK, 1, 3},
		{"negative caret clips to range start", "abc def", "$", -5, 1, 3, RX | BACK, -1, -1},
		{"literal dollar wraps backward", "foo $ bar", "$", 2, 0, -1, BACK | WRAP, 4, 5},
		{"literal forward wrap clips at caret", "xxabc", "abc", 3, 0, -1, WRAP, -1, -1},
		{"literal cannot leave explicit range", "foo $ bar", "$", 99, 0, 4, BACK | WRAP, -1, -1},
	};
	int iFailures = 0;

	for ( size_t i = 0; i < sizeof(arrCases) / sizeof(arrCases[0]); i++ ) {
		iFailures += check_find(&arrCases[i], 0);
		iFailures += check_find(&arrCases[i], 1);
	}
	iFailures += check_collect_replace();
	iFailures += check_grapheme_iteration();
	printf("Find anchor checks: %zu, failures: %d\n", 2 * sizeof(arrCases) / sizeof(arrCases[0]) + 4, iFailures);
	return iFailures != 0;
}
