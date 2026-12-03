#include "xui.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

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
	     (!bFound || (pCase->iFlags & RX) == 0 ||
	       (tResult.iCaptureCount >= 1 && tResult.arrCaptures[0].iStart == pCase->iStart &&
	        tResult.arrCaptures[0].iEnd == pCase->iEnd)) &&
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

static int check_adjacent_empty_matches(void)
{
	static const struct {
		const char* sText;
		const char* sPattern;
		const char* sOutput;
		int iRangeStart, iRangeEnd, iCount;
		int arrSpans[4][2];
	} arrCases[] = {
		{"aa", "aa|b*", "<aa><>", 0, -1, 2, {{0, 2}, {2, 2}}},
		{"xaay", "aa|b*", "x<aa><>y", 1, 3, 2, {{1, 3}, {3, 3}}},
		{"aax", "aa|b*", "<aa><>x<>", 0, -1, 3, {{0, 2}, {2, 2}, {3, 3}}},
		{"aa", "a*", "<aa><>", 0, -1, 2, {{0, 2}, {2, 2}}},
		{"aa", "a*?", "<>a<>a<>", 0, -1, 3, {{0, 0}, {1, 1}, {2, 2}}},
		{"aba", "ab|a?", "<ab><a><>", 0, -1, 3, {{0, 2}, {2, 3}, {3, 3}}},
		{"aA", "(?i)AA|b*", "<aA><>", 0, -1, 2, {{0, 2}, {2, 2}}},
		{"e\xCC\x81x", "x|b*", "<>e\xCC\x81<x><>", 0, -1, 3, {{0, 0}, {3, 4}, {4, 4}}},
	};
	const uint32_t iFlags = RX | BACK | WRAP | XUI_FIND_CASE_SENSITIVE;
	int iFailures = 0;

	for ( size_t i = 0; i < sizeof(arrCases) / sizeof(arrCases[0]); i++ ) {
		const char* sText = arrCases[i].sText;
		const char* sPattern = arrCases[i].sPattern;
		int iStart = arrCases[i].iRangeStart, iEnd = arrCases[i].iRangeEnd;
		int iExpected = arrCases[i].iCount, iCount = -1, iLength = -1;
		xui_find_result_t arrResults[4];
		xui_find_matches_t* pMatches = NULL;
		const xui_find_result_t* pItems = NULL;
		size_t iStored = 0;
		char* sOutput = NULL;
		char sError[64];
		int iRet = xuiFindCollectText(sText, -1, sPattern, iStart, iEnd, iFlags,
			arrResults, 4, &iCount, sError, sizeof(sError));
		if ( iRet != XUI_OK || sError[0] != '\0' || iCount != iExpected ) {
			printf("FAIL CollectText %s on '%s': status %d, count %d/%d; %s\n",
				sPattern, sText, iRet, iCount, iExpected, sError);
			iFailures++;
		} else for ( int j = 0; j < iExpected; j++ ) {
			int iBegin = arrCases[i].arrSpans[j][0], iPast = arrCases[i].arrSpans[j][1];
			const xui_find_result_t* pResult = &arrResults[j];
			if ( pResult->iSize != sizeof(*pResult) || pResult->iCaptureCount != 1 ||
			     pResult->iStart != iBegin || pResult->iEnd != iPast ||
			     pResult->arrCaptures[0].iStart != iBegin || pResult->arrCaptures[0].iEnd != iPast ) {
				printf("FAIL CollectText %s on '%s': item %d [%d,%d), captures %d\n",
					sPattern, sText, j, pResult->iStart, pResult->iEnd, pResult->iCaptureCount);
				iFailures++;
			}
		}
		iRet = xuiFindCollectMatches(sText, -1, sPattern, iStart, iEnd, iFlags, -1,
			&pMatches, sError, sizeof(sError));
		if ( iRet != XUI_OK || sError[0] != '\0' || xuiFindMatchesCount(pMatches) != iExpected ||
		     xuiFindMatchesGet(pMatches, &pItems, &iStored) != XUI_OK || iStored != (size_t)iExpected ||
		     iCount != iExpected || memcmp(pItems, arrResults, iStored * sizeof(*pItems)) != 0 ) {
			printf("FAIL CollectMatches %s on '%s': status %d, stored %zu/%d; %s\n",
				sPattern, sText, iRet, iStored, iExpected, sError);
			iFailures++;
		}
		xuiFindMatchesRelease(pMatches);
		iRet = xuiFindReplaceAllText(sText, -1, sPattern, "<$0$1>", iStart, iEnd, iFlags,
			&sOutput, &iLength, &iCount, sError, sizeof(sError));
		if ( iRet != XUI_OK || sError[0] != '\0' || iCount != iExpected || sOutput == NULL ||
		     iLength != (int)strlen(arrCases[i].sOutput) || strcmp(sOutput, arrCases[i].sOutput) != 0 ) {
			printf("FAIL ReplaceAllText %s on '%s': status %d, count %d/%d, output '%s'; %s\n",
				sPattern, sText, iRet, iCount, iExpected, sOutput != NULL ? sOutput : "(null)", sError);
			iFailures++;
		}
		xuiFindFreeText(sOutput);
	}
	return iFailures;
}

static int check_empty_match_retry_budget(void)
{
	int bSawRejection = 0;

	for ( size_t iBytes = 1; iBytes <= 1024 * 1024; iBytes *= 2 ) {
		xallocationbudget* pBudget;
		xallocationscope tScope = { 0 };
		xallocationbudgetinfo tInfo = { .Size = sizeof(tInfo) };
		xui_find_matches_t* pMatches = NULL;
		char sError[64];
		int iRet, iCount, bClean, bPublished;

		if ( !xrtAllocationBudgetCreate(iBytes, &pBudget) ) break;
		if ( !xrtAllocationBudgetEnter(pBudget, &tScope) ) {
			xrtAllocationBudgetFree(pBudget);
			break;
		}
		xrtClearError();
		iRet = xuiFindCollectMatches("aa", 2, "aa|b*", 0, -1, RX, -1,
			&pMatches, sError, sizeof(sError));
		bPublished = pMatches != NULL;
		iCount = bPublished ? xuiFindMatchesCount(pMatches) : 0;
		xuiFindMatchesRelease(pMatches);
		bClean = xrtAllocationBudgetLeave(&tScope) && xrtAllocationBudgetInfo(pBudget, &tInfo) &&
			tInfo.LiveBytes == 0 && tInfo.LiveCount == 0;
		xrtAllocationBudgetFree(pBudget);
		if ( bClean && iRet == XUI_OK && iCount == 2 && bSawRejection && sError[0] == '\0' ) return 0;
		if ( !bClean || iRet != XUI_ERROR_OUT_OF_MEMORY || bPublished || tInfo.Rejections == 0 ) {
			printf("FAIL retry allocation budget %zu: status %d, count %d; %s\n", iBytes, iRet, iCount, sError);
			return 1;
		}
		bSawRejection = 1;
	}
	puts("FAIL no successful retry allocation budget");
	return 1;
}

static int measure_reverse_byte_suffix(void)
{
	enum { BYTES = 1024, ITERATIONS = 16 };
	static const char* const arrPatterns[] = {"(.)", "(.|\\C)"};
	char sText[BYTES];
	for (int i = 0; i < BYTES; i += 4) memcpy(sText + i, "\xF0\x9F\x98\x80", 4);
	for (int i = 0; i < 2; ++i) {
		int iExpectedStart = BYTES - (i == 0 ? 4 : 1);
		clock_t iStart = clock();
		for (int j = 0; j < ITERATIONS; ++j) {
			xui_find_result_t tResult;
			char sError[64];
			if (xuiFindText(sText, BYTES, arrPatterns[i], BYTES, 0, BYTES, RX | BACK,
				&tResult, sError, sizeof(sError)) != XUI_OK ||
				tResult.iStart != iExpectedStart || tResult.iEnd != BYTES) {
				fprintf(stderr, "Unexpected reverse match for %s\n", arrPatterns[i]);
				return 1;
			}
		}
		printf("%s: %d bytes, %d searches, last span [%d,%d), %.3f ms\n",
			arrPatterns[i], BYTES, ITERATIONS, iExpectedStart, BYTES,
			1000.0 * (double)(clock() - iStart) / CLOCKS_PER_SEC);
	}
	return 0;
}

static int measure_reverse_scalar_suffix(void)
{
	enum { MAX_LINES = 4096, ITERATIONS = 12 };
	static const char sLine[] = "needle12\n";
	static const char sPattern[] = "(needle[0-9]+)";
	const int iLineBytes = (int)sizeof(sLine) - 1;
	char sText[MAX_LINES * (sizeof(sLine) - 1)];

	for ( int i = 0; i < MAX_LINES; ++i ) memcpy(sText + i * iLineBytes, sLine, (size_t)iLineBytes);
	for ( int iLines = 256; iLines <= MAX_LINES; iLines *= 4 ) {
		int iLength = iLines * iLineBytes;
		int iStart = iLength - iLineBytes, iEnd = iLength - 1;
		clock_t iTime = clock();
		for ( int i = 0; i < ITERATIONS; ++i ) {
			xui_find_result_t tMatch;
			int iRet = xuiFindLocateText(sText, iLength, sPattern, iLength, 0, -1,
				RX | BACK | XUI_FIND_CASE_SENSITIVE, &tMatch, NULL, 0);
			if ( iRet != 1 || tMatch.iStart != iStart || tMatch.iEnd != iEnd ||
			     tMatch.iCaptureCount != 2 || tMatch.arrCaptures[1].iStart != iStart ||
			     tMatch.arrCaptures[1].iEnd != iEnd ) {
				fprintf(stderr, "Unexpected reverse scalar match for %d lines (status %d)\n", iLines, iRet);
				return 1;
			}
		}
		printf("%s: %d lines, %d bytes, %d searches, last span [%d,%d), %.3f ms\n",
			sPattern, iLines, iLength, ITERATIONS, iStart, iEnd,
			1000.0 * (double)(clock() - iTime) / CLOCKS_PER_SEC);
	}
	memset(sText + iLineBytes, 'x', sizeof(sText) - (size_t)iLineBytes);
	for ( int iRangeStart = 0; iRangeStart <= iLineBytes; iRangeStart += iLineBytes ) {
		int iExpected = iRangeStart == 0;
		clock_t iTime = clock();
		for ( int i = 0; i < ITERATIONS; ++i ) {
			xui_find_result_t tMatch;
			int iRet = xuiFindLocateText(sText, (int)sizeof(sText), sPattern, (int)sizeof(sText),
				iRangeStart, -1, RX | BACK | XUI_FIND_CASE_SENSITIVE, &tMatch, NULL, 0);
			if ( iRet != iExpected || (iExpected && (tMatch.iStart != 0 || tMatch.iEnd != iLineBytes - 1)) ) {
				fprintf(stderr, "Unexpected reverse scalar %s result (status %d)\n",
					iExpected ? "fallback" : "miss", iRet);
				return 1;
			}
		}
		printf("%s: %zu bytes, %d %s searches, %.3f ms\n", sPattern, sizeof(sText), ITERATIONS,
			iExpected ? "fallback" : "miss", 1000.0 * (double)(clock() - iTime) / CLOCKS_PER_SEC);
	}
	return 0;
}

int main(int argc, char** argv)
{
	if (argc == 2 && !strcmp(argv[1], "--mixed-perf")) return measure_reverse_byte_suffix();
	if (argc == 2 && !strcmp(argv[1], "--reverse-perf")) return measure_reverse_scalar_suffix();
	if (argc != 1) return 2;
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
		{"forward terminal empty after a consuming alternative", "aa", "aa|b*", 2, 0, -1, RX, 2, 2},
		{"backward terminal empty after a consuming alternative", "aa", "aa|b*", 2, 0, -1, RX | BACK, 2, 2},
		{"backward cannot promote explicit end above caret", "aa", "aa|b*", 1, 0, -1, RX | BACK, 1, 1},
		{"backward explicit end with consumed prefix", "xaay", "aa|b*", 3, 1, 3, RX | BACK, 3, 3},
		{"backward empty range with consumed prefix", "aa", "aa|b*", 2, 2, 2, RX | BACK, 2, 2},
		{"forward earlier start is not recreated", "aa", "^a|b*", 1, 0, -1, RX, 1, 1},
		{"forward retry keeps word assertion context", "aa", "^aa|\\b", 2, 0, -1, RX, 2, 2},
		{"backward wrap can reach a true word boundary", "aa", "^aa|\\b", 1, 1, -1, RX | BACK | WRAP, 2, 2},
		{"backward whole-word rejects an empty match inside a word", "aa", "aa|b*", 1, 0, -1, RX | BACK | XUI_FIND_WHOLE_WORD, -1, -1},
		{"forward terminal empty with a real capture", "aa", "(aa|b*)", 2, 0, -1, RX, 2, 2},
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
		{"reverse mixed regex retries after a full scalar", "\xF0\x9F\x98\x80", "(.|\\C)", 4, 0, -1, RX | BACK, 3, 4},
		{"reverse mixed regex retries after a clipped scalar", "\xF0\x9F\x98\x80", "(.|\\C)", 3, 0, -1, RX | BACK, 2, 3},
		{"reverse mixed regex wraps into a scalar", "\xC3\xA9", "(.|\\C)", 0, 0, -1, RX | BACK | WRAP, 1, 2},
		{"forward wrap retries after a clipped scalar", "\xF0\x9F\x98\x80", "(.|\\C{2})", 3, 0, -1, RX | WRAP, 1, 3},
		{"reverse mixed regex keeps group zero", "\xC3\xA9", ".|\\C", 2, 0, -1, RX | BACK, 1, 2},
		{"reverse byte branch follows an empty match at scalar start", "\xC3\xA9", "(^|\\C)", 2, 0, -1, RX | BACK, 1, 2},
		{"reverse quoted byte escape stays scalar", "\xC3\xA9", "(.|\\Q\\C\\E)", 2, 0, -1, RX | BACK, 0, 2},
		{"reverse escaped byte escape stays scalar", "\xC3\xA9", "(.|\\\\C)", 2, 0, -1, RX | BACK, 0, 2},
		{"reverse byte suffix retains document anchor", "head\n0123456789012345678901234567890123456789\nend", "(^head|\\CZ)", 48, 0, -1, RX | BACK, 0, 4},
		{"reverse byte suffix falls back for a long earlier match", "A0123456789012345678901234567890123456789B", "(A.{40}B|\\CZ)", 42, 0, -1, RX | BACK, 0, 42},
		{"reverse byte suffix preserves an end anchor after the caret", "head\n0123456789012345678901234567890123456789\nend", "(end$|\\CZ)", 46, 0, -1, RX | BACK, -1, -1},
		{"reverse scalar regex still finds an entire scalar", "\xF0\x9F\x98\x80", "(.)", 4, 0, -1, RX | BACK, 0, 4},
		{"reverse scalar suffix retains the absolute start", "head\n0123456789012345678901234567890123456789\nend", "(^head)", 49, 0, -1, RX | BACK, 0, 4},
		{"reverse scalar suffix leaves full context for line anchors", "head\n0123456789012345678901234567890123456789\nend", "(^end$)", 49, 0, -1, RX | BACK | LINES, 46, 49},
		{"reverse scalar suffix preserves long earlier matches", "A0123456789012345678901234567890123456789B", "(A.{40}B)", 42, 0, -1, RX | BACK, 0, 42},
		{"reverse scalar suffix preserves zero-width wrap", "head\n0123456789012345678901234567890123456789\nend", "$", 0, 0, -1, RX | BACK | WRAP, 49, 49},
		{"reverse scalar suffix can start inside a UTF-8 scalar", "\xF0\x9F\x98\x80" "0123456789012345678901234567n\xC3\xA9", "(.)", 35, 0, -1, RX | BACK, 33, 35},
		{"reverse scalar suffix respects the caret but preserves its context", "head\n0123456789012345678901234567890123456789\nend!", "(end)$", 49, 0, -1, RX | BACK, -1, -1},
		{"reverse scalar suffix rejects a word boundary created by the probe", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "(a)\\b", 35, 0, -1, RX | BACK, -1, -1},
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
	iFailures += check_adjacent_empty_matches();
	iFailures += check_empty_match_retry_budget();
	printf("Find anchor and iteration failures: %d\n", iFailures);
	return iFailures != 0;
}
