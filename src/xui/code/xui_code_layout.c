#include "xui_config.h"
#if XUI_ENABLE_CODE_EDIT
#include "xui_code_document_internal.h"
#include "xui_code_geometry_internal.h"

#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

struct xui_code_layout_snapshot_t {
	xatomic32 iReferences;
	xui_code_layout_line_t* pLines;
	int iLineCount;
	xui_vec2_t tContentSize;
	xui_rect_t tTextRect;
};

static int __xuiCodeLayoutTabColumns(const xui_code_layout_desc_t* pDesc)
{
	return (pDesc != NULL && pDesc->iTabColumns > 0) ? pDesc->iTabColumns : 4;
}

static float __xuiCodeLayoutMetric(float fValue, float fFallback)
{
	return (isfinite((double)fValue) && fValue > 0.0f) ? fValue : fFallback;
}

static int __xuiCodeLayoutGeometryValid(const xui_code_layout_desc_t* pDesc)
{
	if ( pDesc == NULL ) return 0;
	return pDesc->iSize >= sizeof(*pDesc) &&
		xuiCodeInternalRectValid(pDesc->tViewportRect) &&
		isfinite((double)pDesc->fScrollX) &&
		isfinite((double)pDesc->fScrollY) &&
		isfinite((double)pDesc->fMarginWidth) &&
		pDesc->fScrollX >= 0.0f && pDesc->fScrollY >= 0.0f &&
		pDesc->fMarginWidth >= 0.0f;
}

static int __xuiCodeLayoutTextRect(const xui_code_layout_desc_t* pDesc,
	xui_rect_t* pTextRect)
{
	double fMargin;

	if ( pDesc == NULL || pTextRect == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	fMargin = pDesc->fMarginWidth;
	if ( fMargin > pDesc->tViewportRect.fW ) fMargin = pDesc->tViewportRect.fW;
	return xuiCodeInternalRectFromDouble(
		(double)pDesc->tViewportRect.fX + fMargin,
		pDesc->tViewportRect.fY,
		(double)pDesc->tViewportRect.fW - fMargin,
		pDesc->tViewportRect.fH, pTextRect);
}

static int __xuiCodeLayoutNextVisualColumn(int iVisualColumn, char c, int iTabColumns)
{
	int iStep;

	if ( iVisualColumn >= INT_MAX ) return INT_MAX;
	if ( c != '\t' ) return iVisualColumn + 1;
	iStep = iTabColumns - (iVisualColumn % iTabColumns);
	if ( iStep <= 0 ) iStep = iTabColumns;
	return (iVisualColumn > INT_MAX - iStep) ? INT_MAX : iVisualColumn + iStep;
}

static int __xuiCodeLayoutMeasure(xui_code_document pDocument, int iStart, int iEnd,
	int iVisual, int iColumns, int iTabColumns)
{
	while ( iStart < iEnd && iColumns-- > 0 ) {
		char ch;
		iStart = xuiInternalCodeDocumentNextGrapheme(pDocument, iStart, &ch);
		iVisual = __xuiCodeLayoutNextVisualColumn(iVisual, ch, iTabColumns);
	}
	return iVisual;
}

static int __xuiCodeLayoutVisibleLines(const xui_code_layout_desc_t* pDesc, int** ppVisible, int* pCount)
{
	int iLineCount;
	int* pVisible;
	int iRet;

	if ( (pDesc == NULL) || (pDesc->pDocument == NULL) || (ppVisible == NULL) || (pCount == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*ppVisible = NULL;
	*pCount = 0;
	if ( pDesc->iFoldRangeCount < 0 ||
	     (pDesc->iFoldRangeCount > 0 && pDesc->pFoldRanges == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iLineCount = xuiCodeDocumentGetLineCount(pDesc->pDocument);
	if ( pDesc->iFoldRangeCount == 0 ) {
		*pCount = iLineCount;
		return XUI_OK;
	}
	if ( (size_t)((iLineCount > 0) ? iLineCount : 1) >
	     SIZE_MAX / sizeof(*pVisible) ) return XUI_ERROR_LIMIT_EXCEEDED;
	pVisible = (int*)xrtMalloc(sizeof(*pVisible) * (size_t)((iLineCount > 0) ? iLineCount : 1));
	if ( pVisible == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	iRet = xuiCodeFoldBuildVisibleLines(iLineCount, pDesc->pFoldRanges, pDesc->iFoldRangeCount, pVisible, iLineCount, pCount);
	if ( iRet != XUI_OK ) {
		xrtFree(pVisible);
		return iRet;
	}
	*ppVisible = pVisible;
	return XUI_OK;
}

static int __xuiCodeLayoutVisibleLineAt(const int* pVisible, int iCount, int iIndex)
{
	if ( iIndex < 0 || iIndex >= iCount ) return -1;
	return (pVisible != NULL) ? pVisible[iIndex] : iIndex;
}

static int __xuiCodeLayoutFindVisibleIndex(const int* pVisible, int iCount, int iLine)
{
	int iLow;
	int iHigh;
	int iMid;

	if ( iCount <= 0 || iLine < 0 ) return -1;
	if ( pVisible == NULL ) return (iLine < iCount) ? iLine : -1;
	iLow = 0;
	iHigh = iCount - 1;
	while ( iLow <= iHigh ) {
		iMid = iLow + (iHigh - iLow) / 2;
		if ( pVisible[iMid] < iLine ) {
			iLow = iMid + 1;
		} else if ( pVisible[iMid] > iLine ) {
			iHigh = iMid - 1;
		} else {
			return iMid;
		}
	}
	return -1;
}

typedef struct __xui_code_layout_segment_t {
	int iStartOffset;
	int iEndOffset;
	int iStartColumn;
	int iEndColumn;
	int iStartVisual;
	int iEndVisual;
} __xui_code_layout_segment_t;

static int __xuiCodeLayoutWrapColumns(const xui_code_layout_desc_t* pDesc, const xui_rect_t* pTextRect)
{
	float fCharWidth = __xuiCodeLayoutMetric(pDesc->fCharWidth, 8.0f);
	int iColumns;

	if ( !pDesc->bWordWrap ) return 0;
	if ( pTextRect->fW / fCharWidth >= (float)INT_MAX ) return INT_MAX;
	iColumns = (int)(pTextRect->fW / fCharWidth);
	return (iColumns > 0) ? iColumns : 1;
}

static int __xuiCodeLayoutBreakAfter(char ch)
{
	return ch == ' ' || ch == '\t' || ch == '-' || ch == '/' || ch == '\\' ||
		ch == ',' || ch == ';' || ch == ':' || ch == '.';
}

/* The end of the previous segment is the start of the next. Unwrapped
 * queries only need byte bounds, so leave the rest of the line unmeasured. */
static void __xuiCodeLayoutNextSegment(xui_code_document pDocument, int iLineEnd,
	int iTabColumns, int iWrapColumns, __xui_code_layout_segment_t* pSegment)
{
	int iStart = pSegment->iStartOffset = pSegment->iEndOffset;
	int iColumn = pSegment->iStartColumn = pSegment->iEndColumn;
	int iVisual = pSegment->iStartVisual = pSegment->iEndVisual;
	if ( !iWrapColumns ) {
		pSegment->iEndOffset = iLineEnd;
		return;
	}
	int iBreak = -1, iBreakColumn = 0, iBreakVisual = 0;
	int i = iStart;
	bool bContent = false;
	while ( i < iLineEnd ) {
		char ch;
		int iNext = xuiInternalCodeDocumentNextGrapheme(pDocument, i, &ch);
		int iNextVisual = __xuiCodeLayoutNextVisualColumn(iVisual, ch, iTabColumns);
		if ( iNextVisual - pSegment->iStartVisual > iWrapColumns && i > iStart ) {
			if ( iBreak >= 0 ) {
				i = iBreak;
				iColumn = iBreakColumn;
				iVisual = iBreakVisual;
			}
			break;
		}
		i = iNext;
		iColumn++;
		iVisual = iNextVisual;
		if ( bContent && __xuiCodeLayoutBreakAfter(ch) ) {
			iBreak = i;
			iBreakColumn = iColumn;
			iBreakVisual = iVisual;
		}
		if ( ch != ' ' && ch != '\t' ) bContent = true;
	}
	pSegment->iEndOffset = i;
	pSegment->iEndColumn = iColumn;
	pSegment->iEndVisual = iVisual;
}

static int __xuiCodeLayoutFirstSegment(xui_code_document pDocument, int iLine,
	int iTabColumns, int iWrapColumns, __xui_code_layout_segment_t* pSegment, int* pLineEnd)
{
	*pSegment = (__xui_code_layout_segment_t){0};
	int iRet = xuiCodeDocumentGetLineRange(pDocument, iLine, &pSegment->iEndOffset, pLineEnd);
	if ( iRet == XUI_OK ) __xuiCodeLayoutNextSegment(pDocument, *pLineEnd, iTabColumns, iWrapColumns, pSegment);
	return iRet;
}

/* Hit tests seek a visual row. Carets seek a visible logical line and column.
 * At an internal wrap boundary the insertion point belongs to the next row. */
static int __xuiCodeLayoutLocate(const xui_code_layout_desc_t* pDesc,
	const int* pVisible, int iCount, int iWrap, int iIndex, int iColumn,
	int* pRow, int* pLine, __xui_code_layout_segment_t* pSegment)
{
	if ( iCount <= 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	bool bHit = iIndex < 0;
	int iLast = bHit ? iCount - 1 : iIndex;
	if ( bHit && !iWrap && *pRow < iLast ) iLast = *pRow;
	int iTabs = __xuiCodeLayoutTabColumns(pDesc);
	int iRow = iWrap ? 0 : iLast;
	for ( int i = iWrap ? 0 : iLast; i <= iLast; ++i ) {
		int iEnd;
		*pLine = __xuiCodeLayoutVisibleLineAt(pVisible, iCount, i);
		int iRet = __xuiCodeLayoutFirstSegment(pDesc->pDocument, *pLine, iTabs, iWrap, pSegment, &iEnd);
		if ( iRet != XUI_OK ) return iRet;
		for ( ;; ) {
			bool bLast = pSegment->iEndOffset == iEnd;
			if ( (bHit && iRow == *pRow) || (i == iLast &&
			     (bLast || (!bHit && iColumn < pSegment->iEndColumn))) ) {
				*pRow = iRow;
				return XUI_OK;
			}
			if ( iRow == INT_MAX ) return XUI_ERROR_LIMIT_EXCEEDED;
			iRow++;
			if ( bLast ) break;
			__xuiCodeLayoutNextSegment(pDesc->pDocument, iEnd, iTabs, iWrap, pSegment);
		}
	}
	return XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiCodeLayoutGrowLines(xui_code_layout_snapshot pSnapshot, int* pCapacity)
{
	const size_t iMaximum = SIZE_MAX / sizeof(*pSnapshot->pLines);
	const int iLimit = iMaximum > INT_MAX ? INT_MAX : (int)iMaximum;
	if ( *pCapacity >= iLimit ) return XUI_ERROR_LIMIT_EXCEEDED;
	int iNewCapacity = *pCapacity > iLimit / 2 ? iLimit : *pCapacity * 2;
	if ( iNewCapacity == 0 ) iNewCapacity = iLimit < 8 ? iLimit : 8;
	xui_code_layout_line_t* pNew = xrtRealloc(pSnapshot->pLines,
		(size_t)iNewCapacity * sizeof(*pNew));
	if ( pNew == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	pSnapshot->pLines = pNew;
	*pCapacity = iNewCapacity;
	return XUI_OK;
}

static int __xuiCodeLayoutBuildVisibleLines(const xui_code_layout_desc_t* pDesc,
	xui_code_layout_line_t* pLines, int iLineCapacity, int* pLineCount,
	xui_vec2_t* pContentSize, xui_rect_t* pTextRect, xui_code_layout_snapshot pSnapshot)
{
	int* pVisible;
	int iVisibleCount;
	int i;
	int iOut;
	int iRet;
	float fLineHeight;
	float fCharWidth;
	double fContentWidth;
	double fRenderWidth;
	double fY;
	int iTabColumns;
	int iWrapColumns;
	int iVisualRow;
	int iTotalRows;
	int iLineEnd;
	int iVisibleLine;
	__xui_code_layout_segment_t tSegment;
	xui_rect_t tTextRect;

	if ( pLineCount != NULL ) *pLineCount = 0;
	if ( (pDesc == NULL) || (pDesc->pDocument == NULL) || (pLineCount == NULL) ||
	     !__xuiCodeLayoutGeometryValid(pDesc) ||
	     (iLineCapacity < 0) || (pLines == NULL && iLineCapacity > 0) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	fLineHeight = __xuiCodeLayoutMetric(pDesc->fLineHeight, 18.0f);
	fCharWidth = __xuiCodeLayoutMetric(pDesc->fCharWidth, 8.0f);
	iTabColumns = __xuiCodeLayoutTabColumns(pDesc);
	iRet = __xuiCodeLayoutTextRect(pDesc, &tTextRect);
	if ( iRet != XUI_OK ) return iRet;
	iWrapColumns = __xuiCodeLayoutWrapColumns(pDesc, &tTextRect);
	iRet = __xuiCodeLayoutVisibleLines(pDesc, &pVisible, &iVisibleCount);
	if ( iRet != XUI_OK ) return iRet;
	fContentWidth = 0.0;
	if ( !pDesc->bWordWrap ) {
		for ( i = 0; i < iVisibleCount; i++ ) {
			int iStart;
			iVisibleLine = __xuiCodeLayoutVisibleLineAt(pVisible, iVisibleCount, i);
			if ( xuiCodeDocumentGetLineRange(pDesc->pDocument, iVisibleLine, &iStart, &iLineEnd) != XUI_OK ) {
				xrtFree(pVisible);
				return XUI_ERROR_RESOURCE_FAILED;
			}
			double fWidth = (double)__xuiCodeLayoutMeasure(pDesc->pDocument,
				iStart, iLineEnd, 0, INT_MAX, iTabColumns) * fCharWidth;
			if ( !isfinite(fWidth) || fWidth > FLT_MAX ) {
				xrtFree(pVisible);
				return XUI_ERROR_LIMIT_EXCEEDED;
			}
			if ( fWidth > fContentWidth ) fContentWidth = fWidth;
		}
	}
	fRenderWidth = pDesc->bWordWrap ? (double)tTextRect.fW :
		((fContentWidth > tTextRect.fW) ? fContentWidth : (double)tTextRect.fW);
	iOut = 0;
	iVisualRow = 0;
	for ( i = 0; i < iVisibleCount; i++ ) {
		iVisibleLine = __xuiCodeLayoutVisibleLineAt(pVisible, iVisibleCount, i);
		if ( iVisibleLine < 0 ) {
			xrtFree(pVisible);
			return XUI_ERROR_RESOURCE_FAILED;
		}
		iRet = __xuiCodeLayoutFirstSegment(pDesc->pDocument, iVisibleLine,
			iTabColumns, iWrapColumns, &tSegment, &iLineEnd);
		if ( iRet != XUI_OK ) {
			xrtFree(pVisible);
			return iRet;
		}
		for ( ;; ) {
			fY = (double)pDesc->tViewportRect.fY +
				(double)iVisualRow * fLineHeight - pDesc->fScrollY;
			double fTop = floor(fY + 0.5);
			double fBottom = floor(fY + fLineHeight + 0.5);
			if ( pDesc->tViewportRect.fH && fBottom > fTop &&
			     fBottom > pDesc->tViewportRect.fY &&
			     fTop < pDesc->tViewportRect.fY + pDesc->tViewportRect.fH ) {
				if ( iOut == INT_MAX ) {
					xrtFree(pVisible);
					return XUI_ERROR_LIMIT_EXCEEDED;
				}
				if ( iOut >= iLineCapacity && pSnapshot != NULL ) {
					iRet = __xuiCodeLayoutGrowLines(pSnapshot, &iLineCapacity);
					if ( iRet != XUI_OK ) {
						xrtFree(pVisible);
						return iRet;
					}
					pLines = pSnapshot->pLines;
				}
				if ( pLines != NULL && iOut < iLineCapacity ) {
					memset(&pLines[iOut], 0, sizeof(pLines[iOut]));
					pLines[iOut].iSize = sizeof(pLines[iOut]);
					pLines[iOut].iLine = iVisibleLine;
					pLines[iOut].iVisibleIndex = iVisualRow;
					pLines[iOut].iStartOffset = tSegment.iStartOffset;
					pLines[iOut].iEndOffset = tSegment.iEndOffset;
					iRet = xuiCodeInternalRectFromDouble(
						(double)tTextRect.fX -
							(pDesc->bWordWrap ? 0.0 : (double)pDesc->fScrollX),
						fY, fRenderWidth, fLineHeight, &pLines[iOut].tRect);
					if ( iRet != XUI_OK ) {
						xrtFree(pVisible);
						return iRet;
					}
				}
				iOut++;
			}
			if ( iVisualRow == INT_MAX ) {
				xrtFree(pVisible);
				return XUI_ERROR_RESOURCE_FAILED;
			}
			iVisualRow++;
			if ( iWrapColumns <= 0 || tSegment.iEndOffset >= iLineEnd ) break;
			__xuiCodeLayoutNextSegment(pDesc->pDocument, iLineEnd,
				iTabColumns, iWrapColumns, &tSegment);
		}
	}
	iTotalRows = iVisualRow;
	if ( pContentSize != NULL ) {
		double fContentHeight = (double)iTotalRows * fLineHeight;
		if ( fContentWidth > FLT_MAX || fContentHeight > FLT_MAX ) {
			xrtFree(pVisible);
			return XUI_ERROR_LIMIT_EXCEEDED;
		}
		pContentSize->fX = pDesc->bWordWrap ? (float)tTextRect.fW : (float)fContentWidth;
		pContentSize->fY = (float)fContentHeight;
	}
	*pLineCount = iOut;
	if ( pTextRect != NULL ) *pTextRect = tTextRect;
	xrtFree(pVisible);
	return XUI_OK;
}

XUI_API int xuiCodeLayoutBuildVisibleLines(const xui_code_layout_desc_t* pDesc,
	xui_code_layout_line_t* pLines, int iLineCapacity, int* pLineCount,
	xui_vec2_t* pContentSize, xui_rect_t* pTextRect)
{
	return __xuiCodeLayoutBuildVisibleLines(pDesc, pLines, iLineCapacity, pLineCount,
		pContentSize, pTextRect, NULL);
}

XUI_API int xuiCodeLayoutCapture(const xui_code_layout_desc_t* pDesc, xui_code_layout_snapshot* ppSnapshot)
{
	if ( ppSnapshot == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppSnapshot = NULL;
	if ( !__xuiCodeLayoutGeometryValid(pDesc) || pDesc->pDocument == NULL )
		return XUI_ERROR_INVALID_ARGUMENT;
	xui_code_layout_snapshot pSnapshot = xrtMalloc(sizeof(*pSnapshot));
	if ( pSnapshot == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	pSnapshot->pLines = NULL;
	int iRet = __xuiCodeLayoutBuildVisibleLines(pDesc, NULL, 0, &pSnapshot->iLineCount,
		&pSnapshot->tContentSize, &pSnapshot->tTextRect, pSnapshot);
	if ( iRet != XUI_OK ) {
		xrtFree(pSnapshot->pLines);
		xrtFree(pSnapshot);
		return iRet;
	}
	xrtAtomic32Init(&pSnapshot->iReferences, 1);
	*ppSnapshot = pSnapshot;
	return XUI_OK;
}

XUI_API int xuiCodeLayoutSnapshotAddRef(xui_code_layout_snapshot pSnapshot)
{
	if ( pSnapshot == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	uint32_t iRefs = xrtAtomic32Load(&pSnapshot->iReferences, XMEMORY_RELAXED);
	do {
		if ( iRefs == 0 || iRefs == UINT32_MAX ) return XUI_ERROR_LIMIT_EXCEEDED;
	} while ( !xrtAtomic32CompareExchange(&pSnapshot->iReferences, &iRefs, iRefs + 1,
		XMEMORY_RELAXED, XMEMORY_RELAXED) );
	return XUI_OK;
}

XUI_API void xuiCodeLayoutSnapshotRelease(xui_code_layout_snapshot pSnapshot)
{
	if ( pSnapshot != NULL && xrtAtomic32FetchSub(&pSnapshot->iReferences, 1, XMEMORY_ACQ_REL) == 1 ) {
		xrtFree(pSnapshot->pLines);
		xrtFree(pSnapshot);
	}
}

XUI_API int xuiCodeLayoutSnapshotGetGeometry(const struct xui_code_layout_snapshot_t* pSnapshot,
	xui_vec2_t* pContentSize, xui_rect_t* pTextRect)
{
	if ( pSnapshot == NULL || pContentSize == NULL || pTextRect == NULL )
		return XUI_ERROR_INVALID_ARGUMENT;
	*pContentSize = pSnapshot->tContentSize;
	*pTextRect = pSnapshot->tTextRect;
	return XUI_OK;
}

XUI_API int xuiCodeLayoutSnapshotGetLines(const struct xui_code_layout_snapshot_t* pSnapshot,
	const xui_code_layout_line_t** ppLines, size_t* piCount)
{
	if ( pSnapshot == NULL || ppLines == NULL || piCount == NULL )
		return XUI_ERROR_INVALID_ARGUMENT;
	*ppLines = pSnapshot->pLines;
	*piCount = (size_t)pSnapshot->iLineCount;
	return XUI_OK;
}

XUI_API int xuiCodeLayoutHitTest(const xui_code_layout_desc_t* pDesc, float fX, float fY, xui_code_hit_t* pHit)
{
	if ( pHit == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(pHit, 0, sizeof(*pHit));
	pHit->iSize = sizeof(*pHit);
	if ( !__xuiCodeLayoutGeometryValid(pDesc) || !pDesc->pDocument ||
	     !isfinite((double)fX) || !isfinite((double)fY) ) return XUI_ERROR_INVALID_ARGUMENT;

	xui_rect_t tTextRect, tLineRect;
	int iRet = __xuiCodeLayoutTextRect(pDesc, &tTextRect);
	if ( iRet != XUI_OK ) return iRet;
	int* pVisible;
	int iCount, iLine;
	iRet = __xuiCodeLayoutVisibleLines(pDesc, &pVisible, &iCount);
	if ( iRet != XUI_OK ) return iRet;

	/* Invert the same half-up pixel rounding used for the row rectangles.
	 * A point on a shared edge belongs to the row below it. */
	double fHeight = __xuiCodeLayoutMetric(pDesc->fLineHeight, 18.0f);
	double fRow = ceil((floor((double)fY) - pDesc->tViewportRect.fY +
		0.5 + pDesc->fScrollY) / fHeight) - 1.0;
	int iRow = fRow <= 0.0 ? 0 : (fRow >= INT_MAX ? INT_MAX : (int)fRow);
	__xui_code_layout_segment_t tSegment;
	iRet = __xuiCodeLayoutLocate(pDesc, pVisible, iCount,
		__xuiCodeLayoutWrapColumns(pDesc, &tTextRect), -1, 0, &iRow, &iLine, &tSegment);
	xrtFree(pVisible);
	if ( iRet != XUI_OK ) return iRet;

	double fLeft = (double)tTextRect.fX - (pDesc->bWordWrap ? 0.0 : (double)pDesc->fScrollX);
	iRet = xuiCodeInternalRectFromDouble(fLeft, (double)pDesc->tViewportRect.fY +
		iRow * fHeight - pDesc->fScrollY, tTextRect.fW, fHeight, &tLineRect);
	if ( iRet != XUI_OK ) return iRet;

	int iTabs = __xuiCodeLayoutTabColumns(pDesc);
	int iOffset = tSegment.iStartOffset;
	int iColumn = tSegment.iStartColumn;
	int iVisual = tSegment.iStartVisual;
	double fVisual = iVisual + ((double)fX - fLeft) / __xuiCodeLayoutMetric(pDesc->fCharWidth, 8.0f);
	while ( iOffset < tSegment.iEndOffset ) {
		char ch;
		int iNext = xuiInternalCodeDocumentNextGrapheme(pDesc->pDocument, iOffset, &ch);
		int iNextVisual = __xuiCodeLayoutNextVisualColumn(iVisual, ch, iTabs);
		if ( fVisual < ((double)iVisual + iNextVisual) * 0.5 ) break;
		iOffset = iNext;
		iVisual = iNextVisual;
		iColumn++;
	}
	pHit->iPart = (fX < tTextRect.fX) ? 1 : 2;
	pHit->iLine = iLine;
	pHit->iColumn = iColumn;
	pHit->iOffset = iOffset;
	pHit->tLineRect = tLineRect;
	return XUI_OK;
}

XUI_API int xuiCodeLayoutGetCaretRect(const xui_code_layout_desc_t* pDesc, int iLine, int iColumn, xui_rect_t* pRect)
{
	if ( !pRect || !__xuiCodeLayoutGeometryValid(pDesc) || !pDesc->pDocument )
		return XUI_ERROR_INVALID_ARGUMENT;
	memset(pRect, 0, sizeof(*pRect));
	xui_rect_t tTextRect;
	int iRet = __xuiCodeLayoutTextRect(pDesc, &tTextRect);
	if ( iRet != XUI_OK ) return iRet;
	int* pVisible;
	int iCount, iRow;
	iRet = __xuiCodeLayoutVisibleLines(pDesc, &pVisible, &iCount);
	if ( iRet != XUI_OK ) return iRet;

	int iIndex = __xuiCodeLayoutFindVisibleIndex(pVisible, iCount, iLine);
	if ( iColumn < 0 ) iColumn = 0;
	__xui_code_layout_segment_t tSegment;
	iRet = iIndex < 0 ? XUI_ERROR_INVALID_ARGUMENT :
		__xuiCodeLayoutLocate(pDesc, pVisible, iCount,
			__xuiCodeLayoutWrapColumns(pDesc, &tTextRect), iIndex, iColumn, &iRow, &iLine, &tSegment);
	xrtFree(pVisible);
	if ( iRet != XUI_OK ) return iRet;

	int iVisual = __xuiCodeLayoutMeasure(pDesc->pDocument, tSegment.iStartOffset,
		tSegment.iEndOffset, tSegment.iStartVisual, iColumn - tSegment.iStartColumn,
		__xuiCodeLayoutTabColumns(pDesc));
	double fHeight = __xuiCodeLayoutMetric(pDesc->fLineHeight, 18.0f);
	double fWidth = __xuiCodeLayoutMetric(pDesc->fCharWidth, 8.0f);
	return xuiCodeInternalRectFromDouble(
		(double)tTextRect.fX + (iVisual - tSegment.iStartVisual) * fWidth -
			(pDesc->bWordWrap ? 0.0 : (double)pDesc->fScrollX),
		(double)pDesc->tViewportRect.fY + iRow * fHeight - pDesc->fScrollY,
		1.0, fHeight, pRect);
}

#endif
