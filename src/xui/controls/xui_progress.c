#include "xui_config.h"
#if XUI_ENABLE_PROGRESS
#include "xui_internal.h"
#include "xui_box.h"
#include "xui_progress_value.h"
#include "xui_native_accessibility_internal.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define XUI_PROGRESS_ANIMATION_FRAME_SECONDS (1.0f / 60.0f)
#define XUI_PROGRESS_MAX_TILE_PIECES 16384u

enum {
	XUI_PROGRESS_TEXT_UNOBSERVED,
	XUI_PROGRESS_TEXT_HIDDEN,
	XUI_PROGRESS_TEXT_EXPOSED
};

typedef struct xui_progress_data_t {
	xui_progress_value_t tValue;
	xui_font pFont;
	float fTrackRadius;
	uint32_t iTrackColor;
	uint32_t iFillColor;
	uint32_t iTextColor;
	uint32_t iFillTextColor;
	uint32_t iTextFlags;
	int iFillDirection;
	int iFillPatchMode;
	xui_nine_patch_t tTrackPatch;
	xui_nine_patch_t tFillPatch;
	uint32_t iTrackSurfaceGeneration;
	uint32_t iFillSurfaceGeneration;
	uint32_t iUpdatingPatchMask;
	float fMarqueePhase;
	float fMarqueeInterval;
	int bHasTrackPatch;
	int bHasFillPatch;
	int bTrackSurfaceGenerationValid;
	int bFillSurfaceGenerationValid;
	int bIndeterminate;
	int iAccessibleTextState;
} xui_progress_data_t;

typedef struct xui_progress_resolved_t {
	xui_font pFont;
	uint32_t iTrackColor;
	uint32_t iFillColor;
	uint32_t iTextColor;
	uint32_t iFillTextColor;
	uint32_t iTextFlags;
	int iFillDirection;
	int iFillPatchMode;
} xui_progress_resolved_t;

static uint32_t __xuiProgressColorAlpha(uint32_t iColor)
{
	return iColor & 0xffu;
}

static int __xuiProgressDirectionValid(int iDirection)
{
	return (iDirection == XUI_PROGRESS_LEFT_TO_RIGHT) ||
	       (iDirection == XUI_PROGRESS_RIGHT_TO_LEFT) ||
	       (iDirection == XUI_PROGRESS_BOTTOM_TO_TOP) ||
	       (iDirection == XUI_PROGRESS_TOP_TO_BOTTOM);
}

static int __xuiProgressPatchModeValid(int iMode)
{
	return (iMode == XUI_PROGRESS_FILL_STRETCH) ||
	       (iMode == XUI_PROGRESS_FILL_REVEAL);
}

static int __xuiProgressFloatValid(float fValue)
{
	return isfinite(fValue);
}

static int __xuiProgressGeometryIntValid(int iValue)
{
	const int iBound = (int)XUI_LAYOUT_UNBOUNDED;
	return iValue >= -iBound && iValue <= iBound;
}

static int __xuiProgressNonNegativeGeometryIntValid(int iValue)
{
	return iValue >= 0 && iValue <= (int)XUI_LAYOUT_UNBOUNDED;
}

static int __xuiProgressSourceRectValid(xui_rect_t tRect)
{
	const int64_t iBound = (int64_t)XUI_LAYOUT_UNBOUNDED;
	int64_t iRight;
	int64_t iBottom;

	if ( !__xuiProgressGeometryIntValid(tRect.fX) ||
	     !__xuiProgressGeometryIntValid(tRect.fY) ||
	     !__xuiProgressNonNegativeGeometryIntValid(tRect.fW) ||
	     !__xuiProgressNonNegativeGeometryIntValid(tRect.fH) ) {
		return 0;
	}
	iRight = (int64_t)tRect.fX + (int64_t)tRect.fW;
	iBottom = (int64_t)tRect.fY + (int64_t)tRect.fH;
	return ((tRect.fW == 0) == (tRect.fH == 0)) &&
	       iRight >= -iBound && iRight <= iBound &&
	       iBottom >= -iBound && iBottom <= iBound;
}

static int __xuiProgressRectEqual(xui_rect_t tA, xui_rect_t tB)
{
	return tA.fX == tB.fX && tA.fY == tB.fY &&
	       tA.fW == tB.fW && tA.fH == tB.fH;
}

static int __xuiProgressPatchEqual(const xui_nine_patch_t* pA,
	const xui_nine_patch_t* pB)
{
	return pA != NULL && pB != NULL &&
	       pA->pSurface == pB->pSurface &&
	       __xuiProgressRectEqual(pA->tSrc, pB->tSrc) &&
	       pA->tSlice.fLeft == pB->tSlice.fLeft &&
	       pA->tSlice.fTop == pB->tSlice.fTop &&
	       pA->tSlice.fRight == pB->tSlice.fRight &&
	       pA->tSlice.fBottom == pB->tSlice.fBottom &&
	       pA->iColor == pB->iColor &&
	       pA->iMode == pB->iMode;
}

static int __xuiProgressPatchValid(const xui_nine_patch_t* pPatch)
{
	int64_t iHorizontalSlice;
	int64_t iVerticalSlice;

	if ( pPatch == NULL ) {
		return 1;
	}
	if ( (pPatch->iSize != 0) && (pPatch->iSize < sizeof(*pPatch)) ) {
		return 0;
	}
	if ( (pPatch->pSurface == NULL) ||
	     !__xuiProgressSourceRectValid(pPatch->tSrc) ||
	     !__xuiProgressNonNegativeGeometryIntValid(pPatch->tSlice.fLeft) ||
	     !__xuiProgressNonNegativeGeometryIntValid(pPatch->tSlice.fTop) ||
	     !__xuiProgressNonNegativeGeometryIntValid(pPatch->tSlice.fRight) ||
	     !__xuiProgressNonNegativeGeometryIntValid(pPatch->tSlice.fBottom) ) {
		return 0;
	}
	iHorizontalSlice = (int64_t)pPatch->tSlice.fLeft +
		(int64_t)pPatch->tSlice.fRight;
	iVerticalSlice = (int64_t)pPatch->tSlice.fTop +
		(int64_t)pPatch->tSlice.fBottom;
	if ( iHorizontalSlice > (int64_t)XUI_LAYOUT_UNBOUNDED ||
	     iVerticalSlice > (int64_t)XUI_LAYOUT_UNBOUNDED ) return 0;
	return (pPatch->iMode == XUI_NINE_PATCH_STRETCH) ||
	       (pPatch->iMode == XUI_NINE_PATCH_TILE);
}

static int __xuiProgressDescValid(const xui_progress_desc_t* pDesc)
{
	if ( pDesc == NULL ) {
		return 1;
	}
	if ( (pDesc->iSize != 0) && (pDesc->iSize < sizeof(*pDesc)) ) {
		return 0;
	}
	if ( !__xuiProgressFloatValid(pDesc->fMin) ||
	     !__xuiProgressFloatValid(pDesc->fMax) ||
	     !__xuiProgressFloatValid(pDesc->fValue) ) {
		return 0;
	}
	if ( (pDesc->iFillDirection != 0) && !__xuiProgressDirectionValid(pDesc->iFillDirection) ) {
		return 0;
	}
	if ( (pDesc->iFillPatchMode != 0) && !__xuiProgressPatchModeValid(pDesc->iFillPatchMode) ) {
		return 0;
	}
	if ( (pDesc->bHasTrackPatch && !__xuiProgressPatchValid(&pDesc->tTrackPatch)) ||
	     (pDesc->bHasFillPatch && !__xuiProgressPatchValid(&pDesc->tFillPatch)) ) {
		return 0;
	}
	return 1;
}

static xui_progress_data_t* __xuiProgressGetData(xui_widget pWidget)
{
	xui_context pContext;
	xui_widget_type pType;

	if ( !xuiInternalWidgetIsValid(pWidget) ) {
		return NULL;
	}
	pContext = xuiWidgetGetContext(pWidget);
	pType = xuiWidgetFindType(pContext, "progress");
	if ( (pType == NULL) || !xuiWidgetIsType(pWidget, pType) ) {
		return NULL;
	}
	return (xui_progress_data_t*)xuiWidgetGetTypeData(pWidget);
}

static int __xuiProgressStyleColor(xui_widget pWidget, const char* sName, uint32_t* pColor)
{
	xui_style_property_t tProperty;
	int iRet;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty);
	if ( (iRet == XUI_OK) && (tProperty.tValue.iType == XUI_STYLE_VALUE_COLOR) ) {
		*pColor = tProperty.tValue.iColor;
		return 1;
	}
	return 0;
}

static int __xuiProgressStyleInt(xui_widget pWidget, const char* sName, int* pValue)
{
	xui_style_property_t tProperty;
	int iRet;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty);
	if ( (iRet == XUI_OK) &&
	     ((tProperty.tValue.iType == XUI_STYLE_VALUE_INT) || (tProperty.tValue.iType == XUI_STYLE_VALUE_BOOL)) ) {
		*pValue = tProperty.tValue.iInt;
		return 1;
	}
	return 0;
}

static uint32_t __xuiProgressResolveTextColor(xui_widget pWidget, uint32_t iColor)
{
	(void)__xuiProgressStyleColor(pWidget, "text.color", &iColor);
	(void)__xuiProgressStyleColor(pWidget, "progress.text_color", &iColor);
	return iColor;
}

static xui_font __xuiProgressResolveFont(xui_widget pWidget, xui_font pBaseFont, int bEnsureDefault)
{
	xui_style_property_t tProperty;
	xui_context pContext = xuiWidgetGetContext(pWidget);
	xui_font pFont;
	int iRet;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, "font.name", &tProperty);
	if ( (iRet == XUI_OK) &&
	     (tProperty.tValue.iType == XUI_STYLE_VALUE_STRING) &&
	     (tProperty.tValue.sText != NULL) ) {
		pFont = xuiFindFont(pContext, tProperty.tValue.sText);
		if ( pFont != NULL ) {
			return pFont;
		}
	}
	return pBaseFont != NULL ? pBaseFont : (bEnsureDefault ? xuiGetDefaultFont(pContext) : pContext->pDefaultFont);
}

static uint32_t __xuiProgressResolveTextFlags(xui_widget pWidget, uint32_t iFlags)
{
	int iValue;
	if ( __xuiProgressStyleInt(pWidget, "text.flags", &iValue) ) iFlags = (uint32_t)iValue;
	if ( __xuiProgressStyleInt(pWidget, "progress.text_flags", &iValue) ) iFlags = (uint32_t)iValue;
	return iFlags | XUI_TEXT_CLIP;
}

static int __xuiProgressResolveDirection(xui_widget pWidget, int iDefault)
{
	int iValue;
	if ( __xuiProgressStyleInt(pWidget, "progress.fill_direction", &iValue) && __xuiProgressDirectionValid(iValue) ) {
		return iValue;
	}
	return __xuiProgressDirectionValid(iDefault) ? iDefault : XUI_PROGRESS_LEFT_TO_RIGHT;
}

static int __xuiProgressDirectionVertical(int iDirection)
{
	return iDirection == XUI_PROGRESS_BOTTOM_TO_TOP || iDirection == XUI_PROGRESS_TOP_TO_BOTTOM;
}

static void __xuiProgressResolve(xui_widget pWidget, const xui_progress_data_t* pData, xui_progress_resolved_t* pResolved)
{
	int iValue;

	memset(pResolved, 0, sizeof(*pResolved));
	pResolved->pFont = __xuiProgressResolveFont(pWidget, pData->pFont, 1);
	pResolved->iTrackColor = pData->iTrackColor;
	pResolved->iFillColor = pData->iFillColor;
	pResolved->iTextColor = __xuiProgressResolveTextColor(pWidget, pData->iTextColor);
	pResolved->iFillTextColor = pData->iFillTextColor;
	pResolved->iTextFlags = __xuiProgressResolveTextFlags(pWidget, pData->iTextFlags);
	pResolved->iFillDirection = __xuiProgressResolveDirection(pWidget, pData->iFillDirection);
	pResolved->iFillPatchMode = pData->iFillPatchMode;

	(void)__xuiProgressStyleColor(pWidget, "progress.track_color", &pResolved->iTrackColor);
	(void)__xuiProgressStyleColor(pWidget, "progress.fill_color", &pResolved->iFillColor);
	(void)__xuiProgressStyleColor(pWidget, "progress.fill_text_color", &pResolved->iFillTextColor);
	if ( __xuiProgressStyleInt(pWidget, "progress.fill_patch_mode", &iValue) && __xuiProgressPatchModeValid(iValue) ) {
		pResolved->iFillPatchMode = iValue;
	}
	if ( !__xuiProgressPatchModeValid(pResolved->iFillPatchMode) ) {
		pResolved->iFillPatchMode = XUI_PROGRESS_FILL_STRETCH;
	}
}

static xui_rect_t __xuiProgressSurfaceSrc(xui_surface pSurface, xui_rect_t tSrc)
{
	xui_surface_desc_t tDesc;

	if ( (tSrc.fW == 0) && (tSrc.fH == 0) ) {
		memset(&tDesc, 0, sizeof(tDesc));
		if ((xuiInternalXgeSurfaceGetDesc(pSurface, &tDesc) == XUI_OK) && (tDesc.iWidth > 0) && (tDesc.iHeight > 0) && (tDesc.iWidth <= (int)XUI_LAYOUT_UNBOUNDED) && (tDesc.iHeight <= (int)XUI_LAYOUT_UNBOUNDED)) {
			tSrc.fX = 0.0f;
			tSrc.fY = 0.0f;
			tSrc.fW = (float)tDesc.iWidth;
			tSrc.fH = (float)tDesc.iHeight;
		}
	}
	return tSrc;
}

static void __xuiProgressScaleFixed(float fTotal, float* pA, float* pB, float* pMid)
{
	float fSum;

	fSum = *pA + *pB;
	if ( fSum > fTotal ) {
		if ( fSum > 0.0f ) {
			*pA = (*pA) * fTotal / fSum;
			*pB = fTotal - *pA;
		} else {
			*pA = 0.0f;
			*pB = 0.0f;
		}
		*pMid = 0.0f;
	} else {
		*pMid = fTotal - fSum;
	}
}

static int __xuiProgressDrawSurfacePiece(xui_draw_context pDraw, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor)
{
	if ( (tSrc.fW <= 0.0f) || (tSrc.fH <= 0.0f) || (tDst.fW <= 0.0f) || (tDst.fH <= 0.0f) ||
	     (__xuiProgressColorAlpha(iColor) == 0) ) {
		return XUI_OK;
	}
	return xuiInternalDrawSurface(pDraw, pSurface, tSrc, tDst, iColor, 0);
}

static int __xuiProgressDrawTilePiece(xui_draw_context pDraw, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor)
{
	xui_rect_t tTileSrc;
	xui_rect_t tTileDst;
	double fColumns;
	double fRows;
	float fX;
	float fY;
	float fW;
	float fH;
	uint32_t iColumn;
	uint32_t iRow;
	uint32_t iColumns;
	uint32_t iRows;
	int iRet;

	if ( (tSrc.fW <= 0.0f) || (tSrc.fH <= 0.0f) ||
	     (tDst.fW <= 0.0f) || (tDst.fH <= 0.0f) ||
	     (__xuiProgressColorAlpha(iColor) == 0) ) {
		return XUI_OK;
	}
	fColumns = ceil((double)tDst.fW / (double)tSrc.fW);
	fRows = ceil((double)tDst.fH / (double)tSrc.fH);
	if ( !isfinite(fColumns) || !isfinite(fRows) ||
	     (fColumns <= 0.0) || (fRows <= 0.0) ||
	     (fColumns > (double)XUI_PROGRESS_MAX_TILE_PIECES) ||
	     (fRows > (double)XUI_PROGRESS_MAX_TILE_PIECES) ||
	     (fColumns * fRows > (double)XUI_PROGRESS_MAX_TILE_PIECES) ) {
		return __xuiProgressDrawSurfacePiece(pDraw, pSurface,
			tSrc, tDst, iColor);
	}
	iColumns = (uint32_t)fColumns;
	iRows = (uint32_t)fRows;
	for ( iRow = 0u; iRow < iRows; iRow++ ) {
		fY = (float)((double)iRow * (double)tSrc.fH);
		fH = tSrc.fH;
		if ( fY + fH > tDst.fH ) {
			fH = tDst.fH - fY;
		}
		for ( iColumn = 0u; iColumn < iColumns; iColumn++ ) {
			fX = (float)((double)iColumn * (double)tSrc.fW);
			fW = tSrc.fW;
			if ( fX + fW > tDst.fW ) {
				fW = tDst.fW - fX;
			}
			tTileSrc = tSrc;
			tTileDst = tDst;
			tTileSrc.fW = fW;
			tTileSrc.fH = fH;
			tTileDst.fX += fX;
			tTileDst.fY += fY;
			tTileDst.fW = fW;
			tTileDst.fH = fH;
			iRet = __xuiProgressDrawSurfacePiece(pDraw, pSurface, tTileSrc, tTileDst, iColor);
			if ( iRet != XUI_OK ) {
				return iRet;
			}
		}
	}
	return XUI_OK;
}

static int __xuiProgressDrawNinePatch(xui_draw_context pDraw, const xui_nine_patch_t* pPatch, xui_rect_t tDst)
{
	xui_rect_t tSrc;
	xui_rect_t arrSrc[9];
	xui_rect_t arrDst[9];
	float arrSrcX[4];
	float arrSrcY[4];
	float arrDstX[4];
	float arrDstY[4];
	float fSrcLeft;
	float fSrcTop;
	float fSrcRight;
	float fSrcBottom;
	float fDstLeft;
	float fDstTop;
	float fDstRight;
	float fDstBottom;
	float fMidW;
	float fMidH;
	int x;
	int y;
	int iIndex;
	int bTile;
	int iRet;

	if ((pDraw == NULL) || (pPatch == NULL) || (pPatch->pSurface == NULL) || (tDst.fW <= 0.0f) || (tDst.fH <= 0.0f)) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	tSrc = __xuiProgressSurfaceSrc(pPatch->pSurface, pPatch->tSrc);
	if ( (tSrc.fW <= 0.0f) || (tSrc.fH <= 0.0f) ) {
		return XUI_OK;
	}
	fSrcLeft = pPatch->tSlice.fLeft;
	fSrcTop = pPatch->tSlice.fTop;
	fSrcRight = pPatch->tSlice.fRight;
	fSrcBottom = pPatch->tSlice.fBottom;
	if ( fSrcLeft + fSrcRight > tSrc.fW ) {
		fSrcRight = tSrc.fW - fSrcLeft;
		if ( fSrcRight < 0.0f ) {
			fSrcRight = 0.0f;
			fSrcLeft = tSrc.fW;
		}
	}
	if ( fSrcTop + fSrcBottom > tSrc.fH ) {
		fSrcBottom = tSrc.fH - fSrcTop;
		if ( fSrcBottom < 0.0f ) {
			fSrcBottom = 0.0f;
			fSrcTop = tSrc.fH;
		}
	}
	fDstLeft = fSrcLeft;
	fDstTop = fSrcTop;
	fDstRight = fSrcRight;
	fDstBottom = fSrcBottom;
	__xuiProgressScaleFixed(tDst.fW, &fDstLeft, &fDstRight, &fMidW);
	__xuiProgressScaleFixed(tDst.fH, &fDstTop, &fDstBottom, &fMidH);
	arrSrcX[0] = tSrc.fX;
	arrSrcX[1] = tSrc.fX + fSrcLeft;
	arrSrcX[2] = tSrc.fX + tSrc.fW - fSrcRight;
	arrSrcX[3] = tSrc.fX + tSrc.fW;
	arrSrcY[0] = tSrc.fY;
	arrSrcY[1] = tSrc.fY + fSrcTop;
	arrSrcY[2] = tSrc.fY + tSrc.fH - fSrcBottom;
	arrSrcY[3] = tSrc.fY + tSrc.fH;
	arrDstX[0] = tDst.fX;
	arrDstX[1] = tDst.fX + fDstLeft;
	arrDstX[2] = tDst.fX + tDst.fW - fDstRight;
	arrDstX[3] = tDst.fX + tDst.fW;
	arrDstY[0] = tDst.fY;
	arrDstY[1] = tDst.fY + fDstTop;
	arrDstY[2] = tDst.fY + tDst.fH - fDstBottom;
	arrDstY[3] = tDst.fY + tDst.fH;
	for ( y = 0; y < 3; y++ ) {
		for ( x = 0; x < 3; x++ ) {
			iIndex = y * 3 + x;
			arrSrc[iIndex] = (xui_rect_t){arrSrcX[x], arrSrcY[y], arrSrcX[x + 1] - arrSrcX[x], arrSrcY[y + 1] - arrSrcY[y]};
			arrDst[iIndex] = (xui_rect_t){arrDstX[x], arrDstY[y], arrDstX[x + 1] - arrDstX[x], arrDstY[y + 1] - arrDstY[y]};
		}
	}
	for ( iIndex = 0; iIndex < 9; iIndex++ ) {
		bTile = (pPatch->iMode == XUI_NINE_PATCH_TILE) && (iIndex != 0) && (iIndex != 2) && (iIndex != 6) && (iIndex != 8);
		if ( bTile ) {
			iRet = __xuiProgressDrawTilePiece(pDraw, pPatch->pSurface, arrSrc[iIndex], arrDst[iIndex], pPatch->iColor);
		} else {
			iRet = __xuiProgressDrawSurfacePiece(pDraw, pPatch->pSurface, arrSrc[iIndex], arrDst[iIndex], pPatch->iColor);
		}
		if ( iRet != XUI_OK ) {
			return iRet;
		}
	}
	return XUI_OK;
}

static int __xuiProgressPatchIsRevealSimple(const xui_nine_patch_t* pPatch)
{
	return (pPatch != NULL) &&
	       (pPatch->tSlice.fLeft <= 0.0f) &&
	       (pPatch->tSlice.fTop <= 0.0f) &&
	       (pPatch->tSlice.fRight <= 0.0f) &&
	       (pPatch->tSlice.fBottom <= 0.0f);
}

static int __xuiProgressDrawRevealPatch(xui_draw_context pDraw, const xui_nine_patch_t* pPatch, xui_rect_t tFill, int iDirection, float fRate)
{
	xui_rect_t tSrc;

	if ( (pPatch == NULL) || (pPatch->pSurface == NULL) || (tFill.fW <= 0.0f) || (tFill.fH <= 0.0f) || (fRate <= 0.0f) ) {
		return XUI_OK;
	}
	tSrc = __xuiProgressSurfaceSrc(pPatch->pSurface, pPatch->tSrc);
	if ( (tSrc.fW <= 0.0f) || (tSrc.fH <= 0.0f) ) {
		return XUI_OK;
	}
	if ( fRate < 1.0f ) {
		int bVertical = __xuiProgressDirectionVertical(iDirection);
		int iLength = bVertical ? tSrc.fH : tSrc.fW;
		int iCrop = (int)((double)iLength * fRate + 0.5);

		/* A nonempty destination needs a texel; anchor the rounded crop to the fill edge. */
		if ( iCrop < 1 ) iCrop = 1;
		if ( bVertical ) {
			if ( iDirection == XUI_PROGRESS_BOTTOM_TO_TOP ) tSrc.fY += iLength - iCrop;
			tSrc.fH = iCrop;
		} else {
			if ( iDirection == XUI_PROGRESS_RIGHT_TO_LEFT ) tSrc.fX += iLength - iCrop;
			tSrc.fW = iCrop;
		}
	}
	return __xuiProgressDrawSurfacePiece(pDraw, pPatch->pSurface, tSrc, tFill, pPatch->iColor);
}

static void __xuiProgressNormalizePatch(xui_nine_patch_t* pPatch)
{
	if ( pPatch == NULL ) {
		return;
	}
	if ( pPatch->iSize == 0 ) {
		pPatch->iSize = sizeof(*pPatch);
	}
	if ( pPatch->iColor == 0 ) {
		pPatch->iColor = XUI_COLOR_WHITE;
	}
}

static int __xuiProgressReadSurfaceGeneration(xui_widget pWidget, xui_surface pSurface, uint32_t* pGeneration)
{

	if ( (pWidget == NULL) || (pSurface == NULL) || (pGeneration == NULL) ) {
		return 0;
	}
	return (xuiInternalXgeSurfaceGetGeneration(pSurface, pGeneration) == XUI_OK);
}

static int __xuiProgressUpdatePatchGeneration(xui_widget pWidget, int bHasPatch,
	const xui_nine_patch_t* pPatch, uint32_t* pGeneration, int* pGenerationValid)
{
	uint32_t iGeneration;
	int bValid;

	if ( !bHasPatch || (pPatch == NULL) || (pPatch->pSurface == NULL) ) {
		*pGenerationValid = 0;
		return 0;
	}
	bValid = __xuiProgressReadSurfaceGeneration(pWidget, pPatch->pSurface, &iGeneration);
	if ( !bValid ) {
		*pGenerationValid = 0;
		return 0;
	}
	if ( *pGenerationValid && (*pGeneration == iGeneration) ) {
		return 0;
	}
	*pGeneration = iGeneration;
	*pGenerationValid = 1;
	return 1;
}

static xui_rect_t __xuiProgressContentRect(xui_widget pWidget)
{
	return xuiInternalSnapRect(xuiWidgetGetContentRect(pWidget));
}

static xui_rect_t __xuiProgressFillRect(xui_rect_t tContent, float fRate, int iFillDirection)
{
	xui_rect_t tFill = tContent;
	float fEdge;

	if ( (tContent.fW <= 0.0f) || (tContent.fH <= 0.0f) || (fRate <= 0.0f) ) {
		return (xui_rect_t){tContent.fX, tContent.fY, 0.0f, 0.0f};
	}
	if ( fRate >= 1.0f ) {
		return tContent;
	}
	if ( iFillDirection == XUI_PROGRESS_RIGHT_TO_LEFT ) {
		fEdge = xuiInternalSnapPixel(tContent.fX + tContent.fW * (1.0f - fRate));
		tFill.fX = fEdge;
		tFill.fW = (tContent.fX + tContent.fW) - fEdge;
	} else if ( iFillDirection == XUI_PROGRESS_BOTTOM_TO_TOP ) {
		fEdge = xuiInternalSnapPixel(tContent.fY + tContent.fH * (1.0f - fRate));
		tFill.fY = fEdge;
		tFill.fH = (tContent.fY + tContent.fH) - fEdge;
	} else if ( iFillDirection == XUI_PROGRESS_TOP_TO_BOTTOM ) {
		fEdge = xuiInternalSnapPixel(tContent.fY + tContent.fH * fRate);
		tFill.fH = fEdge - tContent.fY;
	} else {
		fEdge = xuiInternalSnapPixel(tContent.fX + tContent.fW * fRate);
		tFill.fW = fEdge - tContent.fX;
	}
	if ( tFill.fW < 0.0f ) {
		tFill.fW = 0.0f;
	}
	if ( tFill.fH < 0.0f ) {
		tFill.fH = 0.0f;
	}
	return tFill;
}

static xui_rect_t __xuiProgressMarqueeRect(xui_rect_t tContent, float fPhase, int iFillDirection)
{
	xui_rect_t tFill;
	xui_rect_t tEmpty = {tContent.fX, tContent.fY, 0, 0};
	float fLength;
	float fSegment;
	float fStart;
	float fEnd;
	int iLength;
	int iStart;
	int iEnd;
	int bVertical;

	if ( (tContent.fW <= 0) || (tContent.fH <= 0) ) return tEmpty;
	tFill = tContent;
	bVertical = __xuiProgressDirectionVertical(iFillDirection);
	iLength = bVertical ? tContent.fH : tContent.fW;
	fLength = (float)iLength;
	fSegment = fLength * 0.3f;
	if ( fSegment < 1.0f ) fSegment = 1.0f;
	if ( fSegment > fLength ) fSegment = fLength;
	fStart = fPhase * (fLength + fSegment) - fSegment;
	fEnd = fStart + fSegment;
	if ( fStart < 0.0f ) fStart = 0.0f;
	if ( fEnd > fLength ) fEnd = fLength;
	iStart = xuiInternalSnapPixel(fStart);
	iEnd = xuiInternalSnapPixel(fEnd);
	if ( iEnd > iLength ) iEnd = iLength;
	if ( iEnd <= iStart ) return tEmpty;
	if ( bVertical ) {
		tFill.fY += iFillDirection == XUI_PROGRESS_BOTTOM_TO_TOP ? iLength - iEnd : iStart;
		tFill.fH = iEnd - iStart;
	} else {
		tFill.fX += iFillDirection == XUI_PROGRESS_RIGHT_TO_LEFT ? iLength - iEnd : iStart;
		tFill.fW = iEnd - iStart;
	}
	return tFill;
}

static xui_rect_t __xuiProgressIntersectRect(xui_rect_t tA, xui_rect_t tB)
{
	float fLeft = fmaxf(tA.fX, tB.fX);
	float fTop = fmaxf(tA.fY, tB.fY);
	float fRight = fminf(tA.fX + tA.fW, tB.fX + tB.fW);
	float fBottom = fminf(tA.fY + tA.fH, tB.fY + tB.fH);

	if ( (fRight <= fLeft) || (fBottom <= fTop) ) {
		return (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	}
	return (xui_rect_t){fLeft, fTop, fRight - fLeft, fBottom - fTop};
}

static int __xuiProgressDrawFillText(xui_draw_context pDraw,
	xui_font pFont, const char* sText, xui_rect_t tContent, xui_rect_t tFill,
	uint32_t iColor, uint32_t iTextFlags)
{
	xui_rect_t tOldClip;
	xui_rect_t tClip;
	int bHadOldClip;
	int iRet;
	int iRestore;

	memset(&tOldClip, 0, sizeof(tOldClip));
	bHadOldClip = 0;
	iRet = xuiInternalDrawClipGet(pDraw, &tOldClip, &bHadOldClip);
	if ( iRet != XUI_OK ) return iRet;
	tClip = bHadOldClip ? __xuiProgressIntersectRect(tFill, tOldClip) : tFill;
	if ( (tClip.fW <= 0.0f) || (tClip.fH <= 0.0f) ) return XUI_OK;
	iRet = xuiInternalDrawClipSet(pDraw, xuiInternalSnapRect(tClip));
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalDrawText(pDraw,
		&(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont,
		.sText=sText, .iTextSize=-1,
		.iFlags=XUI_TEXT_SHAPE_DEFAULT |
			((iTextFlags & XUI_TEXT_RTL) ? XUI_TEXT_SHAPE_RTL : 0)},
		tContent, iColor, iTextFlags);
	iRestore = bHadOldClip ? xuiInternalDrawClipSet(pDraw, tOldClip) :
		xuiInternalDrawClipClear(pDraw);
	return (iRet != XUI_OK) ? iRet : iRestore;
}

static int __xuiProgressContentMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	xui_progress_data_t* pData;

	if ( (pWidget == NULL) || (pSize == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = (xui_progress_data_t*)pUser;
	if ( pData == NULL ) {
		pData = __xuiProgressGetData(pWidget);
	}
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( __xuiProgressDirectionVertical(__xuiProgressResolveDirection(pWidget, pData->iFillDirection)) ) {
		pSize->fX = 12.0f;
		pSize->fY = 120.0f;
	} else {
		pSize->fX = 120.0f;
		pSize->fY = 12.0f;
	}
	if ( (tConstraint.fX >= 0.0f) &&
	     (tConstraint.fX < XUI_LAYOUT_UNBOUNDED) &&
	     (pSize->fX > tConstraint.fX) ) pSize->fX = tConstraint.fX;
	if ( (tConstraint.fY >= 0.0f) &&
	     (tConstraint.fY < XUI_LAYOUT_UNBOUNDED) &&
	     (pSize->fY > tConstraint.fY) ) pSize->fY = tConstraint.fY;
	return XUI_OK;
}

static int __xuiProgressCacheRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_progress_data_t* pData;
	xui_progress_resolved_t tResolved;
	xui_rect_t tContent;
	xui_rect_t tFill;
	float fRate;
	int iRet;
	int bFillVisible;

	(void)iStateId;
	(void)pUser;
	if ( (pWidget == NULL) || (pDraw == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiProgressGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiProgressResolve(pWidget, pData, &tResolved);
	tContent = __xuiProgressContentRect(pWidget);
	if ( (tContent.fW <= 0.0f) || (tContent.fH <= 0.0f) ) {
		return XUI_OK;
	}
	float fRadius = (pData->bHasTrackPatch || pData->bHasFillPatch) ? 0.0f :
		xuiInternalStyleRadius(pWidget, "progress.track.radius", pData->fTrackRadius);
	if ( pData->bHasTrackPatch ) {
		iRet = __xuiProgressDrawNinePatch(pDraw, &pData->tTrackPatch, tContent);
	} else if ( __xuiProgressColorAlpha(tResolved.iTrackColor) != 0 ) {
		iRet = xuiInternalDrawBox(pDraw, tContent, fRadius, tResolved.iTrackColor, 0, 0);
	} else {
		iRet = XUI_OK;
	}
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	fRate = pData->bIndeterminate ? 1.0f : xuiInternalProgressRateData(&pData->tValue);
	tFill = pData->bIndeterminate ?
		__xuiProgressMarqueeRect(tContent, pData->fMarqueePhase, tResolved.iFillDirection) :
		__xuiProgressFillRect(tContent, fRate, tResolved.iFillDirection);
	bFillVisible = (tFill.fW > 0.0f) && (tFill.fH > 0.0f);
	if ( pData->bHasFillPatch && bFillVisible ) {
		if ( (tResolved.iFillPatchMode == XUI_PROGRESS_FILL_REVEAL) && __xuiProgressPatchIsRevealSimple(&pData->tFillPatch) ) {
			iRet = __xuiProgressDrawRevealPatch(pDraw, &pData->tFillPatch, tFill, tResolved.iFillDirection, fRate);
		} else {
			iRet = __xuiProgressDrawNinePatch(pDraw, &pData->tFillPatch, tFill);
		}
	} else if ( bFillVisible && (__xuiProgressColorAlpha(tResolved.iFillColor) != 0) ) {
		iRet = xuiInternalFillBoxPart(pDraw, tContent, tFill, fRadius, tResolved.iFillColor);
	}
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	if ( !tResolved.pFont || !pData->tValue.sDisplayText || !pData->tValue.sDisplayText[0] ) return XUI_OK;
	/* A synchronous repaint can replace the dynamic label. Keep its bytes
	 * stable through both passes and skip a stale second pass. */
	if ( pData->tValue.sPaintingText ) return XUI_ERROR_BUSY;
	char* text = pData->tValue.sPaintingText = pData->tValue.sDisplayText;
	if ( __xuiProgressColorAlpha(tResolved.iTextColor) ) {
		xui_text_item_t item = {.iSize=sizeof(item), .pFont=tResolved.pFont, .sText=text, .iTextSize=-1,
			.iFlags=XUI_TEXT_SHAPE_DEFAULT | ((tResolved.iTextFlags & XUI_TEXT_RTL) ? XUI_TEXT_SHAPE_RTL : 0)};
		iRet = xuiInternalDrawText(pDraw, &item, tContent, tResolved.iTextColor, tResolved.iTextFlags);
	}
	if ( iRet == XUI_OK && text == pData->tValue.sDisplayText && bFillVisible &&
	     __xuiProgressColorAlpha(tResolved.iFillTextColor) &&
	     (pData->bHasFillPatch || __xuiProgressColorAlpha(tResolved.iFillColor)) ) {
		iRet = __xuiProgressDrawFillText(pDraw, tResolved.pFont, text, tContent, tFill,
			tResolved.iFillTextColor, tResolved.iTextFlags);
	}
	pData->tValue.sPaintingText = NULL;
	if ( text != pData->tValue.sDisplayText ) xrtFree(text);
	return iRet;
}

static int __xuiProgressInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_progress_data_t* pData;
	const xui_progress_desc_t* pDesc;
	xui_theme_t tTheme;
	xui_context pContext;
	float fMin;
	float fMax;
	int iRet;

	(void)pUser;
	pData = (xui_progress_data_t*)pTypeData;
	pDesc = (const xui_progress_desc_t*)pCreateData;
	if ( (pWidget == NULL) || (pData == NULL) || !__xuiProgressDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pContext = xuiWidgetGetContext(pWidget);
	memset(&tTheme, 0, sizeof(tTheme));
	tTheme.iSize = sizeof(tTheme);
	(void)xuiGetTheme(pContext, &tTheme);
	fMin = (pDesc != NULL) ? pDesc->fMin : 0.0f;
	fMax = (pDesc != NULL) ? pDesc->fMax : 1.0f;
	if ( (pDesc == NULL) || ((fMin == 0.0f) && (fMax == 0.0f)) ) {
		fMin = 0.0f;
		fMax = 1.0f;
	}
	xuiInternalProgressNormalizeRange(&fMin, &fMax);
	pData->pFont = (pDesc != NULL) ? pDesc->pFont : NULL;
	pData->tValue.fMin = fMin;
	pData->tValue.fMax = fMax;
	pData->tValue.fValue = xuiInternalProgressClampFloat((pDesc != NULL) ? pDesc->fValue : 0.0f, pData->tValue.fMin, pData->tValue.fMax);
	pData->iTrackColor = (pDesc != NULL && pDesc->iTrackColor != 0) ? pDesc->iTrackColor : XUI_COLOR_RGBA(216, 236, 248, 255);
	pData->iFillColor = (pDesc != NULL && pDesc->iFillColor != 0) ? pDesc->iFillColor : XUI_COLOR_RGBA(46, 124, 214, 255);
	pData->iTextColor = (pDesc != NULL && pDesc->iTextColor != 0) ? pDesc->iTextColor : ((tTheme.iTextColor != 0) ? tTheme.iTextColor : XUI_COLOR_RGBA(36, 52, 70, 255));
	pData->iFillTextColor = (pDesc != NULL && pDesc->iFillTextColor != 0) ? pDesc->iFillTextColor : XUI_COLOR_WHITE;
	pData->iTextFlags = ((pDesc != NULL && pDesc->iTextFlags != 0) ? pDesc->iTextFlags : (XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP)) | XUI_TEXT_CLIP;
	pData->iFillDirection = (pDesc != NULL && pDesc->iFillDirection != 0) ? pDesc->iFillDirection : XUI_PROGRESS_LEFT_TO_RIGHT;
	pData->iFillPatchMode = (pDesc != NULL && pDesc->iFillPatchMode != 0) ? pDesc->iFillPatchMode : XUI_PROGRESS_FILL_STRETCH;
	pData->fMarqueePhase = 0.5f;
	pData->fMarqueeInterval = 1.5f;
	if ( (pDesc != NULL) && pDesc->bHasTrackPatch ) {
		pData->tTrackPatch = pDesc->tTrackPatch;
		__xuiProgressNormalizePatch(&pData->tTrackPatch);
		pData->bHasTrackPatch = 1;
	}
	if ( (pDesc != NULL) && pDesc->bHasFillPatch ) {
		pData->tFillPatch = pDesc->tFillPatch;
		__xuiProgressNormalizePatch(&pData->tFillPatch);
		pData->bHasFillPatch = 1;
	}
	pData->bTrackSurfaceGenerationValid = __xuiProgressReadSurfaceGeneration(pWidget,
		pData->bHasTrackPatch ? pData->tTrackPatch.pSurface : NULL,
		&pData->iTrackSurfaceGeneration);
	pData->bFillSurfaceGenerationValid = __xuiProgressReadSurfaceGeneration(pWidget,
		pData->bHasFillPatch ? pData->tFillPatch.pSurface : NULL,
		&pData->iFillSurfaceGeneration);
	iRet = xuiInternalProgressSetTextTemplateData(&pData->tValue, (pDesc != NULL) ? pDesc->sText : NULL);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	iRet = xuiWidgetSetFocusable(pWidget, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pWidget, 0);
	return iRet;
}

static void __xuiProgressRequestAnimationFrame(xui_widget pWidget,
	float fDelaySeconds)
{

	if ( !xuiInternalWidgetIsValid(pWidget) ) return;
	xuiInternalRequestFrame(xuiWidgetGetContext(pWidget), fDelaySeconds);
}

static const char* __xuiProgressAccessibleText(xui_widget pWidget,
	const xui_progress_data_t* pData, int* pDirection, int* pMarqueeOccluded)
{
	xui_font pFont;
	xui_rect_t tContent;
	xui_rect_t tFill;
	uint32_t iColor;
	int iDirection;

	if ( pDirection != NULL ) *pDirection = __xuiProgressResolveDirection(pWidget, pData->iFillDirection);
	if ( pData->tValue.sDisplayText == NULL || pData->tValue.sDisplayText[0] == '\0' ) return NULL;
	pFont = __xuiProgressResolveFont(pWidget, pData->pFont, 1);
	if ( pFont == NULL ) return NULL;
	if ( __xuiProgressColorAlpha(__xuiProgressResolveTextColor(pWidget, pData->iTextColor)) != 0 ) return pData->tValue.sDisplayText;
	iColor = pData->iFillTextColor;
	(void)__xuiProgressStyleColor(pWidget, "progress.fill_text_color", &iColor);
	if ( __xuiProgressColorAlpha(iColor) == 0 ) return NULL;
	if ( !pData->bHasFillPatch ) {
		iColor = pData->iFillColor;
		(void)__xuiProgressStyleColor(pWidget, "progress.fill_color", &iColor);
		if ( __xuiProgressColorAlpha(iColor) == 0 ) return NULL;
	}
	iDirection = pDirection != NULL ? *pDirection : __xuiProgressResolveDirection(pWidget, pData->iFillDirection);
	tContent = __xuiProgressContentRect(pWidget);
	if ( pData->bIndeterminate ) {
		tFill = __xuiProgressMarqueeRect(tContent, pData->fMarqueePhase, iDirection);
		if ( pMarqueeOccluded != NULL && tContent.fW > 0 && tContent.fH > 0 &&
		     (tFill.fW <= 0 || tFill.fH <= 0) ) *pMarqueeOccluded = 1;
	} else {
		tFill = __xuiProgressFillRect(tContent, xuiInternalProgressRateData(&pData->tValue), iDirection);
	}
	if ( tFill.fW <= 0 || tFill.fH <= 0 ) return NULL;
	return pData->tValue.sDisplayText;
}

static int __xuiProgressAccessibleTextState(xui_widget pWidget, const xui_progress_data_t* pData, int* pMarqueeOccluded)
{
	if ( !xuiWidgetGetEffectiveVisible(pWidget) ) return XUI_PROGRESS_TEXT_HIDDEN;
	if ( xuiInternalAccessibilityHasNodeProvider(pWidget) ) return XUI_PROGRESS_TEXT_UNOBSERVED;
	return __xuiProgressAccessibleText(pWidget, pData, NULL, pMarqueeOccluded) != NULL ?
		XUI_PROGRESS_TEXT_EXPOSED : XUI_PROGRESS_TEXT_HIDDEN;
}

static void __xuiProgressTrackValue(xui_widget pWidget, const xui_progress_data_t* pData)
{
#if defined(_WIN32)
	int iBefore = pData->iAccessibleTextState;
	if ( iBefore == XUI_PROGRESS_TEXT_UNOBSERVED ) {
		if ( !xuiInternalNativeAccessibilityListening(pWidget->pContext) ) return;
		iBefore = __xuiProgressAccessibleTextState(pWidget, pData, NULL);
	}
	xuiInternalNativeAccessibilityTrackDualValue(pWidget,
		iBefore == XUI_PROGRESS_TEXT_EXPOSED ? pData->tValue.sDisplayText : NULL,
		!pData->bIndeterminate, pData->tValue.fValue);
#else
	(void)pWidget;
	(void)pData;
#endif
}

static bool __xuiProgressTextNeedsNotification(int iBefore, int iAfter, int bDisplayChanged)
{
	return (iAfter == XUI_PROGRESS_TEXT_EXPOSED &&
		(bDisplayChanged || iBefore == XUI_PROGRESS_TEXT_HIDDEN)) ||
		(iBefore == XUI_PROGRESS_TEXT_EXPOSED && iAfter == XUI_PROGRESS_TEXT_HIDDEN);
}

static void __xuiProgressRefreshAccessibleText(xui_widget pWidget, xui_progress_data_t* pData)
{
	int iBefore = pData->iAccessibleTextState;
	int bMarqueeOccluded = 0;
	int iAfter = __xuiProgressAccessibleTextState(pWidget, pData, &bMarqueeOccluded);
	/* Temporary occlusion by the moving fill does not change the announced text. */
	if ( bMarqueeOccluded && iBefore == XUI_PROGRESS_TEXT_EXPOSED ) return;
	if ( __xuiProgressTextNeedsNotification(iBefore, iAfter, 0) ) {
		__xuiProgressTrackValue(pWidget, pData);
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
	}
	pData->iAccessibleTextState = iAfter;
}

static void __xuiProgressQueueValueChange(xui_widget pWidget, xui_progress_data_t* pData)
{
	/* Existing numeric notifications also carry the current text, if exposed. */
	pData->iAccessibleTextState = __xuiProgressAccessibleTextState(pWidget, pData, NULL);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
}

static void __xuiProgressCommitTextChange(xui_widget pWidget, xui_progress_data_t* pData,
	xui_progress_prepared_text_t* pPrepared)
{
	xui_progress_data_t tCandidate = *pData;
	int iAfter;
	bool bNotify;
	int bDisplayChanged = pPrepared->sDisplay != NULL && pPrepared->sDisplay[0] != '\0' &&
		(pData->tValue.sDisplayText == NULL || strcmp(pPrepared->sDisplay, pData->tValue.sDisplayText) != 0);
	tCandidate.tValue.sDisplayText = pPrepared->sDisplay;
	iAfter = __xuiProgressAccessibleTextState(pWidget, &tCandidate, NULL);
	bNotify = __xuiProgressTextNeedsNotification(pData->iAccessibleTextState, iAfter, bDisplayChanged);
	if ( bNotify ) __xuiProgressTrackValue(pWidget, pData);
	xuiInternalProgressCommitPreparedText(&pData->tValue, pPrepared);
	pData->iAccessibleTextState = iAfter;
	if ( bNotify ) xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
}

static int __xuiProgressUpdate(xui_widget pWidget, float fDelta, void* pUser)
{
	xui_progress_data_t* pData;
	double fPhase;
	int bTrackChanged;
	int bFillChanged;
	int bAnimationChanged;
	int bAnimate;

	pData = (xui_progress_data_t*)pUser;
	if ( __xuiProgressGetData(pWidget) != pData ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	bTrackChanged = __xuiProgressUpdatePatchGeneration(pWidget,
		pData->bHasTrackPatch, &pData->tTrackPatch,
		&pData->iTrackSurfaceGeneration, &pData->bTrackSurfaceGenerationValid);
	bFillChanged = __xuiProgressUpdatePatchGeneration(pWidget,
		pData->bHasFillPatch, &pData->tFillPatch,
		&pData->iFillSurfaceGeneration, &pData->bFillSurfaceGenerationValid);
	bAnimationChanged = 0;
	bAnimate = pData->bIndeterminate && xuiWidgetGetEffectiveVisible(pWidget);
	if ( bAnimate ) {
		__xuiProgressRequestAnimationFrame(pWidget,
			XUI_PROGRESS_ANIMATION_FRAME_SECONDS);
	}
	if ( bAnimate && isfinite(fDelta) && (fDelta > 0.0f) &&
	     (pData->fMarqueeInterval > 0.0f) ) {
		fPhase = fmod((double)pData->fMarqueePhase +
			(double)fDelta / (double)pData->fMarqueeInterval, 1.0);
		if ( fPhase < 0.0 ) fPhase += 1.0;
		if ( isfinite(fPhase) && (pData->fMarqueePhase != (float)fPhase) ) {
			xui_rect_t tContent = __xuiProgressContentRect(pWidget);
			int iDirection = __xuiProgressResolveDirection(pWidget, pData->iFillDirection);
			bAnimationChanged = !__xuiProgressRectEqual(
				__xuiProgressMarqueeRect(tContent, pData->fMarqueePhase, iDirection),
				__xuiProgressMarqueeRect(tContent, (float)fPhase, iDirection));
			pData->fMarqueePhase = (float)fPhase;
		}
	}
	__xuiProgressRefreshAccessibleText(pWidget, pData);
	if ( !bTrackChanged && !bFillChanged && !bAnimationChanged ) {
		return XUI_OK;
	}
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static void __xuiProgressDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_progress_data_t* pData;

	(void)pWidget;
	(void)pUser;
	pData = (xui_progress_data_t*)pTypeData;
	if ( pData == NULL ) {
		return;
	}
	if ( pData->tValue.sTextTemplate != NULL ) {
		xrtFree(pData->tValue.sTextTemplate);
	}
	if ( pData->tValue.sDisplayText != NULL ) {
		xrtFree(pData->tValue.sDisplayText);
	}
	memset(pData, 0, sizeof(*pData));
}

static void __xuiProgressDefaultLayout(xui_layout_t* pLayout)
{
	memset(pLayout, 0, sizeof(*pLayout));
	pLayout->iLayoutType = XUI_LAYOUT_MANUAL;
	pLayout->iWidthMode = XUI_SIZE_CONTENT;
	pLayout->iHeightMode = XUI_SIZE_CONTENT;
	pLayout->iFlowMode = XUI_FLOW_BLOCK;
	pLayout->iDock = XUI_DOCK_FILL;
	pLayout->iOverflow = XUI_OVERFLOW_VISIBLE;
	pLayout->iAlignX = XUI_ALIGN_START;
	pLayout->iAlignY = XUI_ALIGN_START;
	pLayout->iTableRowSpan = 1;
	pLayout->iTableColumnSpan = 1;
	pLayout->iGridColumnCount = 1;
	pLayout->fMaxWidth = XUI_LAYOUT_UNBOUNDED;
	pLayout->fMaxHeight = XUI_LAYOUT_UNBOUNDED;
	pLayout->fShrink = 1.0f;
}

static void __xuiProgressDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static void __xuiProgressRegisterStyleProperty(xui_context pContext, xui_widget_type pType, const char* sName, int iValueType, uint32_t iDirtyFlags, uint32_t iFlags)
{
	xui_style_property_info_t tInfo;

	if ( xuiStyleFindProperty(pContext, sName) != 0 ) {
		return;
	}
	memset(&tInfo, 0, sizeof(tInfo));
	tInfo.iSize = sizeof(tInfo);
	tInfo.sName = sName;
	tInfo.iValueType = iValueType;
	tInfo.iDirtyFlags = iDirtyFlags;
	tInfo.iFlags = iFlags;
	tInfo.pWidgetType = pType;
	(void)xuiStyleRegisterProperty(pContext, &tInfo, NULL);
}

static void __xuiProgressRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
	__xuiProgressRegisterStyleProperty(pContext, pType, "progress.track.radius", XUI_STYLE_VALUE_FLOAT, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER, 0);
	__xuiProgressRegisterStyleProperty(pContext, pType, "text.color", XUI_STYLE_VALUE_COLOR, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER, XUI_STYLE_PROPERTY_INHERITED);
	__xuiProgressRegisterStyleProperty(pContext, pType, "text.flags", XUI_STYLE_VALUE_INT, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER, XUI_STYLE_PROPERTY_INHERITED);
	__xuiProgressRegisterStyleProperty(pContext, pType, "font.name", XUI_STYLE_VALUE_STRING, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER, XUI_STYLE_PROPERTY_INHERITED);
	__xuiProgressRegisterStyleProperty(pContext, pType, "progress.track_color", XUI_STYLE_VALUE_COLOR, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER, 0);
	__xuiProgressRegisterStyleProperty(pContext, pType, "progress.fill_color", XUI_STYLE_VALUE_COLOR, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER, 0);
	__xuiProgressRegisterStyleProperty(pContext, pType, "progress.text_color", XUI_STYLE_VALUE_COLOR, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER, 0);
	__xuiProgressRegisterStyleProperty(pContext, pType, "progress.fill_text_color", XUI_STYLE_VALUE_COLOR, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER, 0);
	__xuiProgressRegisterStyleProperty(pContext, pType, "progress.text_flags", XUI_STYLE_VALUE_INT, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER, 0);
	__xuiProgressRegisterStyleProperty(pContext, pType, "progress.fill_direction", XUI_STYLE_VALUE_INT, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER, 0);
	__xuiProgressRegisterStyleProperty(pContext, pType, "progress.fill_patch_mode", XUI_STYLE_VALUE_INT, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER, 0);
}

static int __xuiProgressAccessibleNode(xui_widget pWidget, xui_accessible_node_t* pNode)
{
	xui_progress_data_t* pData;
	int iDirection;

	pData = __xuiProgressGetData(pWidget);
	if ( (pData == NULL) || (pNode == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pNode->iRole = XUI_ACCESSIBLE_ROLE_PROGRESS;
	pNode->iState |= XUI_ACCESSIBLE_STATE_READONLY;
	pNode->sValue = __xuiProgressAccessibleText(pWidget, pData, &iDirection, NULL);
	if ( pData->iAccessibleTextState == XUI_PROGRESS_TEXT_UNOBSERVED ) {
		pData->iAccessibleTextState = pNode->sValue != NULL && xuiWidgetGetEffectiveVisible(pWidget) ?
			XUI_PROGRESS_TEXT_EXPOSED : XUI_PROGRESS_TEXT_HIDDEN;
	}
	if ( __xuiProgressDirectionVertical(iDirection) ) {
		pNode->iState |= XUI_ACCESSIBLE_STATE_VERTICAL;
	}
	if ( !pData->bIndeterminate ) {
		pNode->tRange.iSize = sizeof(pNode->tRange);
		pNode->tRange.fValue = pData->tValue.fValue;
		pNode->tRange.fMin = pData->tValue.fMin;
		pNode->tRange.fMax = pData->tValue.fMax;
	}
	return XUI_OK;
}

static const xui_internal_accessibility_adapter_t g_xuiProgressAccessible = {
	.getNode = __xuiProgressAccessibleNode,
	.performAction = NULL
};

XUI_API xui_widget_type xuiProgressGetType(xui_context pContext)
{
	xui_widget_type_desc_t tDesc;
	xui_widget_type pType;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return NULL;
	}
	pType = xuiWidgetFindType(pContext, "progress");
	if ( pType != NULL ) {
		__xuiProgressRegisterStyleProperties(pContext, pType);
		pType->pAccessibleAdapter = &g_xuiProgressAccessible;
	return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "progress";
	tDesc.pParent = xuiWidgetGetBaseType();
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY;
	tDesc.iTypeDataSize = sizeof(xui_progress_data_t);
	tDesc.onInit = __xuiProgressInit;
	tDesc.onDestroy = __xuiProgressDestroy;
	tDesc.onContentMeasure = __xuiProgressContentMeasure;
	tDesc.onCacheRender = __xuiProgressCacheRender;
	tDesc.onUpdate = __xuiProgressUpdate;
	__xuiProgressDefaultLayout(&tDesc.tLayout);
	__xuiProgressDefaultCachePolicy(&tDesc.tCachePolicy);
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) {
		return NULL;
	}
	__xuiProgressRegisterStyleProperties(pContext, pType);
	pType->pAccessibleAdapter = &g_xuiProgressAccessible;
	    static const size_t fontOffsets[]={offsetof(xui_progress_data_t,pFont)};
    pType->pFontOffsets=fontOffsets;pType->iFontSlotCount=sizeof(fontOffsets)/sizeof(fontOffsets[0]);
	pType->iDefaultFontSlot = 1;

	    static const size_t surfaceOffsets[]={offsetof(xui_progress_data_t,tTrackPatch.pSurface),offsetof(xui_progress_data_t,tFillPatch.pSurface)};
    pType->pSurfaceOffsets=surfaceOffsets;pType->iSurfaceSlotCount=sizeof(surfaceOffsets)/sizeof(surfaceOffsets[0]);
    return pType;
}

XUI_API int xuiProgressCreate(xui_context pContext, xui_widget* ppWidget, const xui_progress_desc_t* pDesc)
{
	xui_widget_type pType;

	if ( ppWidget == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*ppWidget = NULL;
	if ( !xuiInternalContextIsValid(pContext) || !__xuiProgressDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pType = xuiProgressGetType(pContext);
	if ( pType == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	return xuiWidgetCreateTyped(pContext, pType, ppWidget, pDesc);
}

static bool __xuiProgressNumericPaintChanges(xui_widget pWidget,
	const xui_progress_data_t* pData, const xui_progress_data_t* pCandidate)
{
	xui_widget pParent;
	xui_rect_t tContent;
	int iDirection;

	/* A reveal texture samples the unsnapped ratio, and custom painters can read raw values. */
	if ( pData->tValue.bTemplateDynamic || pData->bHasFillPatch || pData->bIndeterminate ||
	     pWidget->onCacheRender != __xuiProgressCacheRender ) return true;
	iDirection = __xuiProgressResolveDirection(pWidget, pData->iFillDirection);
	tContent = __xuiProgressContentRect(pWidget);
	if ( !__xuiProgressRectEqual(__xuiProgressFillRect(tContent, xuiInternalProgressRateData(&pData->tValue), iDirection),
	     __xuiProgressFillRect(tContent, xuiInternalProgressRateData(&pCandidate->tValue), iDirection)) ) return true;
	/* A subtree-cache painter can also use this control's raw value or range. */
	for ( pParent = pWidget->pParent; pParent != NULL; pParent = pParent->pParent ) {
		if ( pParent->onCacheRender != NULL &&
		     (pParent->tCachePolicy.iPolicy == XUI_CACHE_POLICY_SUBTREE ||
		      pParent->tCachePolicy.iPolicy == XUI_CACHE_POLICY_AUTO) ) return true;
	}
	return false;
}

static int __xuiProgressCommitNumericChange(xui_widget pWidget, xui_progress_data_t* pData,
	const xui_progress_data_t* pCandidate)
{
	char* sNewDisplay = NULL;
	size_t iNewCapacity = 0u;
	size_t iFormattedLength;
	int bReuseDisplay = 0;
	int iRet;

	if ( pData->tValue.bTemplateDynamic ) {
		iRet = xuiInternalProgressPrepareDynamicDisplay(&pCandidate->tValue, &pData->tValue,
			&sNewDisplay, &iNewCapacity, &bReuseDisplay);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( __xuiProgressNumericPaintChanges(pWidget, pData, pCandidate) ) {
		iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		if ( iRet != XUI_OK ) {
			if ( !bReuseDisplay && sNewDisplay != NULL ) xrtFree(sNewDisplay);
			return iRet;
		}
	}
	__xuiProgressTrackValue(pWidget, pData);
	if ( pData->tValue.bTemplateDynamic ) {
		if ( bReuseDisplay ) {
			iRet = xuiInternalProgressFormatTemplateInto(&pCandidate->tValue, sNewDisplay,
				iNewCapacity, &iFormattedLength);
			if ( iRet != XUI_OK ) return iRet;
		} else {
			xuiInternalProgressReleaseDisplayText(&pData->tValue);
			pData->tValue.sDisplayText = sNewDisplay;
			pData->tValue.iDisplayCapacity = iNewCapacity;
		}
	}
	pData->tValue.fMin = pCandidate->tValue.fMin;
	pData->tValue.fMax = pCandidate->tValue.fMax;
	pData->tValue.fValue = pCandidate->tValue.fValue;
	__xuiProgressQueueValueChange(pWidget, pData);
	return XUI_OK;
}

XUI_API int xuiProgressSetRange(xui_widget pWidget, float fMin, float fMax)
{
	xui_progress_data_t* pData = __xuiProgressGetData(pWidget);
	xui_progress_data_t tCandidate;

	if ( pData == NULL || !__xuiProgressFloatValid(fMin) || !__xuiProgressFloatValid(fMax) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	xuiInternalProgressNormalizeRange(&fMin, &fMax);
	if ( pData->tValue.fMin == fMin && pData->tValue.fMax == fMax ) return XUI_OK;
	tCandidate = *pData;
	tCandidate.tValue.fMin = fMin;
	tCandidate.tValue.fMax = fMax;
	tCandidate.tValue.fValue = xuiInternalProgressClampFloat(pData->tValue.fValue, fMin, fMax);
	return __xuiProgressCommitNumericChange(pWidget, pData, &tCandidate);
}

XUI_API int xuiProgressGetRange(xui_widget pWidget, float* pMin, float* pMax)
{
	xui_progress_data_t* pData;

	pData = __xuiProgressGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pMin != NULL ) {
		*pMin = pData->tValue.fMin;
	}
	if ( pMax != NULL ) {
		*pMax = pData->tValue.fMax;
	}
	return XUI_OK;
}

XUI_API int xuiProgressSetValue(xui_widget pWidget, float fValue)
{
	xui_progress_data_t* pData = __xuiProgressGetData(pWidget);
	xui_progress_data_t tCandidate;

	if ( (pData == NULL) || !__xuiProgressFloatValid(fValue) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	fValue = xuiInternalProgressClampFloat(fValue, pData->tValue.fMin, pData->tValue.fMax);
	if ( pData->tValue.fValue == fValue ) {
		return XUI_OK;
	}
	tCandidate = *pData;
	tCandidate.tValue.fValue = fValue;
	return __xuiProgressCommitNumericChange(pWidget, pData, &tCandidate);
}

XUI_API float xuiProgressGetValue(xui_widget pWidget)
{
	xui_progress_data_t* pData;

	pData = __xuiProgressGetData(pWidget);
	return (pData != NULL) ? pData->tValue.fValue : 0.0f;
}

XUI_API float xuiProgressGetRate(xui_widget pWidget)
{
	xui_progress_data_t* pData;

	pData = __xuiProgressGetData(pWidget);
	return xuiInternalProgressRateData(&pData->tValue);
}

XUI_API int xuiProgressSetIndeterminate(xui_widget pWidget, int bIndeterminate)
{
	xui_progress_data_t* pData;
	int iRet;

	pData = __xuiProgressGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bIndeterminate = bIndeterminate ? 1 : 0;
	if ( pData->bIndeterminate == bIndeterminate ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	__xuiProgressTrackValue(pWidget, pData);
	pData->bIndeterminate = bIndeterminate;
	if ( bIndeterminate ) pData->fMarqueePhase = 0.5f;
	__xuiProgressQueueValueChange(pWidget, pData);
	if ( bIndeterminate ) {
		__xuiProgressRequestAnimationFrame(pWidget, 0.0f);
	}
	return XUI_OK;
}

XUI_API int xuiProgressGetIndeterminate(xui_widget pWidget)
{
	xui_progress_data_t* pData;

	pData = __xuiProgressGetData(pWidget);
	return (pData != NULL) ? pData->bIndeterminate : 0;
}

XUI_API int xuiProgressSetMarqueeInterval(xui_widget pWidget, float fSeconds)
{
	xui_progress_data_t* pData;

	pData = __xuiProgressGetData(pWidget);
	if ( (pData == NULL) || !__xuiProgressFloatValid(fSeconds) || (fSeconds <= 0.0f) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->fMarqueeInterval == fSeconds ) return XUI_OK;
	pData->fMarqueeInterval = fSeconds;
	if ( pData->bIndeterminate ) {
		__xuiProgressRequestAnimationFrame(pWidget, 0.0f);
	}
	return XUI_OK;
}

XUI_API float xuiProgressGetMarqueeInterval(xui_widget pWidget)
{
	xui_progress_data_t* pData;

	pData = __xuiProgressGetData(pWidget);
	return (pData != NULL) ? pData->fMarqueeInterval : 0.0f;
}

XUI_API int xuiProgressSetText(xui_widget pWidget, xui_font pFont, const char* sText)
{
	xui_progress_data_t* pData;
	xui_progress_prepared_text_t tPrepared;
	int bTextSame;
	int iRet;

	pData = __xuiProgressGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bTextSame = ((pData->tValue.sTextTemplate == NULL) && (sText == NULL)) ||
		((pData->tValue.sTextTemplate != NULL) && (sText != NULL) &&
		 strcmp(pData->tValue.sTextTemplate, sText) == 0);
	if ( bTextSame ) {
		return xuiProgressSetFont(pWidget, pFont);
	}
    xui_font_slot_update_t fontUpdate={0};
    int fontStatus=xuiInternalFontSlotPrepare(pWidget->pContext,&pData->pFont,pFont,pWidget->bTypeInitialized!=0,false,&fontUpdate);
    if(fontStatus!=XUI_OK)return fontStatus;
    fontUpdate.widget=pWidget;
	iRet = xuiInternalProgressPrepareText(&pData->tValue, sText, &tPrepared);
	if ( iRet != XUI_OK ) return xuiInternalFontSlotEnd(&fontUpdate,true,iRet);
	iRet = xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		xuiInternalProgressPreparedTextClear(&tPrepared);
		return xuiInternalFontSlotEnd(&fontUpdate,true,iRet);
	}
    fontStatus=xuiInternalFontSlotPublish(&fontUpdate);
    if(fontStatus!=XUI_OK){xuiInternalProgressPreparedTextClear(&tPrepared);return xuiInternalFontSlotEnd(&fontUpdate,true,fontStatus);}
	__xuiProgressCommitTextChange(pWidget, pData, &tPrepared);
	return xuiInternalFontSlotEnd(&fontUpdate,true,XUI_OK);
}

XUI_API int xuiProgressSetTextTemplate(xui_widget pWidget, const char* sTextTemplate)
{
	xui_progress_data_t* pData;
	xui_progress_prepared_text_t tPrepared;
	int iRet;

	pData = __xuiProgressGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( ((pData->tValue.sTextTemplate == NULL) && (sTextTemplate == NULL)) ||
	     ((pData->tValue.sTextTemplate != NULL) && (sTextTemplate != NULL) && (strcmp(pData->tValue.sTextTemplate, sTextTemplate) == 0)) ) {
		return XUI_OK;
	}
	iRet = xuiInternalProgressPrepareText(&pData->tValue, sTextTemplate, &tPrepared);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		xuiInternalProgressPreparedTextClear(&tPrepared);
		return iRet;
	}
	__xuiProgressCommitTextChange(pWidget, pData, &tPrepared);
	return XUI_OK;
}

XUI_API const char* xuiProgressGetTextTemplate(xui_widget pWidget)
{
	xui_progress_data_t* pData;

	pData = __xuiProgressGetData(pWidget);
	return (pData != NULL) ? pData->tValue.sTextTemplate : NULL;
}

XUI_API const char* xuiProgressGetDisplayText(xui_widget pWidget)
{
	xui_progress_data_t* pData;

	pData = __xuiProgressGetData(pWidget);
	return (pData != NULL) ? pData->tValue.sDisplayText : NULL;
}

XUI_API int xuiProgressSetFont(xui_widget pWidget, xui_font pFont)
{
	xui_progress_data_t* pData;
	int iRet;

	pData = __xuiProgressGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
    xui_font_slot_update_t fontUpdate={0};
    int fontStatus=xuiInternalFontSlotPrepare(pWidget->pContext,&pData->pFont,pFont,pWidget->bTypeInitialized!=0,false,&fontUpdate);
    if(fontStatus!=XUI_OK)return fontStatus;
    fontUpdate.widget=pWidget;
	if ( pData->pFont == pFont ) {
		return xuiInternalFontSlotEnd(&fontUpdate,true,XUI_OK);
	}
	iRet = xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return xuiInternalFontSlotEnd(&fontUpdate,true,iRet);
	fontStatus=xuiInternalFontSlotPublish(&fontUpdate);
    if(fontStatus!=XUI_OK)return xuiInternalFontSlotEnd(&fontUpdate,true,fontStatus);
	return xuiInternalFontSlotEnd(&fontUpdate,true,XUI_OK);
}

XUI_API xui_font xuiProgressGetFont(xui_widget pWidget)
{
	xui_progress_data_t* pData;

	pData = __xuiProgressGetData(pWidget);
	if ( pData == NULL ) return NULL;
	return pData->pFont != NULL ? pData->pFont : xuiGetDefaultFont(xuiWidgetGetContext(pWidget));
}

XUI_API int xuiProgressSetTextColor(xui_widget pWidget, uint32_t iColor)
{
	xui_progress_data_t* pData;
	int iRet;

	pData = __xuiProgressGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->iTextColor == iColor ) {
		return XUI_OK;
	}
	iRet = xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->iTextColor = iColor;
	return XUI_OK;
}

XUI_API uint32_t xuiProgressGetTextColor(xui_widget pWidget)
{
	xui_progress_data_t* pData;

	pData = __xuiProgressGetData(pWidget);
	return (pData != NULL) ? pData->iTextColor : 0;
}

XUI_API int xuiProgressSetFillTextColor(xui_widget pWidget, uint32_t iColor)
{
	xui_progress_data_t* pData;
	int iRet;

	pData = __xuiProgressGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->iFillTextColor == iColor ) {
		return XUI_OK;
	}
	iRet = xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->iFillTextColor = iColor;
	return XUI_OK;
}

XUI_API uint32_t xuiProgressGetFillTextColor(xui_widget pWidget)
{
	xui_progress_data_t* pData;

	pData = __xuiProgressGetData(pWidget);
	return (pData != NULL) ? pData->iFillTextColor : 0;
}

XUI_API int xuiProgressSetTextFlags(xui_widget pWidget, uint32_t iTextFlags)
{
	xui_progress_data_t* pData;
	int iRet;

	pData = __xuiProgressGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iTextFlags |= XUI_TEXT_CLIP;
	if ( pData->iTextFlags == iTextFlags ) {
		return XUI_OK;
	}
	iRet = xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->iTextFlags = iTextFlags;
	return XUI_OK;
}

XUI_API uint32_t xuiProgressGetTextFlags(xui_widget pWidget)
{
	xui_progress_data_t* pData;

	pData = __xuiProgressGetData(pWidget);
	return (pData != NULL) ? pData->iTextFlags : 0;
}

XUI_API int xuiProgressSetTrackRadius(xui_widget pWidget, float fRadius)
{
	xui_progress_data_t* pData = __xuiProgressGetData(pWidget);
	return xuiInternalSetRadius(pWidget, pData ? &pData->fTrackRadius : NULL, fRadius);
}

XUI_API float xuiProgressGetTrackRadius(xui_widget pWidget)
{
	xui_progress_data_t* pData = __xuiProgressGetData(pWidget);
	return pData ? pData->fTrackRadius : 0.0f;
}

XUI_API int xuiProgressSetColors(xui_widget pWidget, uint32_t iTrack, uint32_t iFill)
{
	xui_progress_data_t* pData;
	int iRet;

	pData = __xuiProgressGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( (pData->iTrackColor == iTrack) && (pData->iFillColor == iFill) ) {
		return XUI_OK;
	}
	iRet = xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->iTrackColor = iTrack;
	pData->iFillColor = iFill;
	return XUI_OK;
}

XUI_API uint32_t xuiProgressGetTrackColor(xui_widget pWidget)
{
	xui_progress_data_t* pData;

	pData = __xuiProgressGetData(pWidget);
	return (pData != NULL) ? pData->iTrackColor : 0;
}

XUI_API uint32_t xuiProgressGetFillColor(xui_widget pWidget)
{
	xui_progress_data_t* pData;

	pData = __xuiProgressGetData(pWidget);
	return (pData != NULL) ? pData->iFillColor : 0;
}

XUI_API int xuiProgressSetFillDirection(xui_widget pWidget, int iFillDirection)
{
	xui_progress_data_t* pData;
	int bOldVertical;
	int iRet;

	if ( !__xuiProgressDirectionValid(iFillDirection) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiProgressGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->iFillDirection == iFillDirection ) {
		return XUI_OK;
	}
	bOldVertical = __xuiProgressDirectionVertical(__xuiProgressResolveDirection(pWidget, pData->iFillDirection));
	iRet = xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE |
		XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->iFillDirection = iFillDirection;
	if ( bOldVertical != __xuiProgressDirectionVertical(__xuiProgressResolveDirection(pWidget, iFillDirection)) ) {
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
	}
	return XUI_OK;
}

XUI_API int xuiProgressGetFillDirection(xui_widget pWidget)
{
	xui_progress_data_t* pData;

	pData = __xuiProgressGetData(pWidget);
	return (pData != NULL) ? pData->iFillDirection : XUI_PROGRESS_LEFT_TO_RIGHT;
}

static int __xuiProgressSetPatchOperation(xui_widget pWidget, const xui_nine_patch_t* pPatch,
	xui_nine_patch_t* pCurrent, int* pHasPatch, uint32_t* pGeneration, int* pGenerationValid)
{
	xui_nine_patch_t tPatch = {0};
	xui_surface_slot_update_t tSurfaceUpdate = {.widget = pWidget};
	uint32_t iGeneration = 0u;
	int bGenerationValid = 0;
	int bChanged = 1;
	int iRet;

	if ( pPatch != NULL ) {
		tPatch = *pPatch;
		__xuiProgressNormalizePatch(&tPatch);
	}
	iRet = xuiInternalSurfaceSlotPrepare(pWidget->pContext, &pCurrent->pSurface,
		tPatch.pSurface, pWidget->bTypeInitialized != 0, false, &tSurfaceUpdate);
	if ( iRet != XUI_OK ) return iRet;
	if ( !xuiInternalWidgetIsValid(pWidget) || xuiInternalContextDestroyPending(pWidget->pContext) ) {
		return xuiInternalSurfaceSlotEnd(&tSurfaceUpdate, true, XUI_ERROR_INVALID_STATE);
	}
	if ( pPatch != NULL ) {
		if ( *pHasPatch && __xuiProgressPatchEqual(pCurrent, &tPatch) ) {
			iGeneration = *pGeneration;
			bGenerationValid = *pGenerationValid;
			bChanged = __xuiProgressUpdatePatchGeneration(pWidget, 1, &tPatch, &iGeneration, &bGenerationValid);
		} else {
			bGenerationValid = __xuiProgressReadSurfaceGeneration(pWidget, tPatch.pSurface, &iGeneration);
		}
		if ( xrtGetError() != NULL ) {
			return xuiInternalSurfaceSlotEnd(&tSurfaceUpdate, true, XUI_ERROR_CALLBACK_FAILED);
		}
		if ( !xuiInternalWidgetIsValid(pWidget) || xuiInternalContextDestroyPending(pWidget->pContext) ) {
			return xuiInternalSurfaceSlotEnd(&tSurfaceUpdate, true, XUI_ERROR_INVALID_STATE);
		}
		if ( !bChanged ) return xuiInternalSurfaceSlotEnd(&tSurfaceUpdate, true, XUI_OK);
	}
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet == XUI_OK ) iRet = xuiInternalSurfaceSlotPublish(&tSurfaceUpdate);
	if ( iRet == XUI_OK ) {
		*pCurrent = tPatch;
		*pHasPatch = (pPatch != NULL);
		*pGeneration = iGeneration;
		*pGenerationValid = bGenerationValid;
	}
	return xuiInternalSurfaceSlotEnd(&tSurfaceUpdate, true, iRet);
}

static int __xuiProgressSetPatch(xui_widget pWidget, const xui_nine_patch_t* pPatch, int bFill)
{
	xui_progress_data_t* pData = __xuiProgressGetData(pWidget);
	xui_call_scope_t tScope = {0};
	uint32_t iPatchBit = bFill ? 2u : 1u;
	int* pHasPatch;
	int iRet;

	if ( pData == NULL || !__xuiProgressPatchValid(pPatch) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( (pData->iUpdatingPatchMask & iPatchBit) != 0u ) return XUI_ERROR_BUSY;
	pHasPatch = bFill ? &pData->bHasFillPatch : &pData->bHasTrackPatch;
	if ( pPatch == NULL && !*pHasPatch ) return XUI_OK;
	/* Borrowed group slots do not open their own diagnostic receipt. */
	iRet = xuiCallScopeBegin(pWidget->pContext, &tScope);
	if ( iRet != XUI_OK ) return iRet;
	pData->iUpdatingPatchMask |= iPatchBit;
	iRet = __xuiProgressSetPatchOperation(pWidget, pPatch,
		bFill ? &pData->tFillPatch : &pData->tTrackPatch, pHasPatch,
		bFill ? &pData->iFillSurfaceGeneration : &pData->iTrackSurfaceGeneration,
		bFill ? &pData->bFillSurfaceGenerationValid : &pData->bTrackSurfaceGenerationValid);
	pData->iUpdatingPatchMask &= ~iPatchBit;
	return xuiInternalCallScopeEndRestored(&tScope, iRet, xrtTakeError());
}

XUI_API int xuiProgressSetTrackPatch(xui_widget pWidget, const xui_nine_patch_t* pPatch)
{
	return __xuiProgressSetPatch(pWidget, pPatch, 0);
}

XUI_API int xuiProgressClearTrackPatch(xui_widget pWidget)
{
	return xuiProgressSetTrackPatch(pWidget, NULL);
}

XUI_API int xuiProgressHasTrackPatch(xui_widget pWidget)
{
	xui_progress_data_t* pData;

	pData = __xuiProgressGetData(pWidget);
	return (pData != NULL) ? pData->bHasTrackPatch : 0;
}

XUI_API int xuiProgressGetTrackPatch(xui_widget pWidget, xui_nine_patch_t* pPatch)
{
	xui_progress_data_t* pData;

	pData = __xuiProgressGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pPatch != NULL ) {
		if ( pData->bHasTrackPatch ) {
			*pPatch = pData->tTrackPatch;
		} else {
			memset(pPatch, 0, sizeof(*pPatch));
		}
	}
	return XUI_OK;
}

XUI_API int xuiProgressSetFillPatch(xui_widget pWidget, const xui_nine_patch_t* pPatch)
{
	return __xuiProgressSetPatch(pWidget, pPatch, 1);
}

XUI_API int xuiProgressClearFillPatch(xui_widget pWidget)
{
	return xuiProgressSetFillPatch(pWidget, NULL);
}

XUI_API int xuiProgressHasFillPatch(xui_widget pWidget)
{
	xui_progress_data_t* pData;

	pData = __xuiProgressGetData(pWidget);
	return (pData != NULL) ? pData->bHasFillPatch : 0;
}

XUI_API int xuiProgressGetFillPatch(xui_widget pWidget, xui_nine_patch_t* pPatch)
{
	xui_progress_data_t* pData;

	pData = __xuiProgressGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pPatch != NULL ) {
		if ( pData->bHasFillPatch ) {
			*pPatch = pData->tFillPatch;
		} else {
			memset(pPatch, 0, sizeof(*pPatch));
		}
	}
	return XUI_OK;
}

XUI_API int xuiProgressSetFillPatchMode(xui_widget pWidget, int iMode)
{
	xui_progress_data_t* pData;
	int iRet;

	if ( !__xuiProgressPatchModeValid(iMode) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiProgressGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->iFillPatchMode == iMode ) {
		return XUI_OK;
	}
	iRet = xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->iFillPatchMode = iMode;
	return XUI_OK;
}

XUI_API int xuiProgressGetFillPatchMode(xui_widget pWidget)
{
	xui_progress_data_t* pData;

	pData = __xuiProgressGetData(pWidget);
	return (pData != NULL) ? pData->iFillPatchMode : XUI_PROGRESS_FILL_STRETCH;
}

XUI_API xui_rect_t xuiProgressGetFillRect(xui_widget pWidget)
{
	xui_progress_data_t* pData;
	xui_rect_t tContent;
	int iDirection;

	pData = __xuiProgressGetData(pWidget);
	if ( pData == NULL ) {
		return (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	}
	iDirection = __xuiProgressResolveDirection(pWidget, pData->iFillDirection);
	tContent = __xuiProgressContentRect(pWidget);
	return pData->bIndeterminate ?
		__xuiProgressMarqueeRect(tContent, pData->fMarqueePhase, iDirection) :
		__xuiProgressFillRect(tContent, xuiInternalProgressRateData(&pData->tValue), iDirection);
}

#endif
