#include "xui_config.h"
#if XUI_ENABLE_PROGRESS || XUI_ENABLE_CIRCULAR_PROGRESS
#include "xui_progress_value.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

float xuiInternalProgressClampFloat(float fValue, float fMin, float fMax)
{
	if ( fValue < fMin ) {
		return fMin;
	}
	if ( fValue > fMax ) {
		return fMax;
	}
	return fValue;
}

void xuiInternalProgressNormalizeRange(float* pMin, float* pMax)
{
	float fSwap;

	if ( (*pMax) < (*pMin) ) {
		fSwap = *pMin;
		*pMin = *pMax;
		*pMax = fSwap;
	}
	if ( (*pMax) == (*pMin) ) {
		*pMax = (*pMin) + 1.0f;
		if ( !isfinite(*pMax) || (*pMax == *pMin) ) {
			*pMax = nextafterf(*pMin, INFINITY);
			if ( !isfinite(*pMax) ) {
				*pMax = *pMin;
				*pMin = nextafterf(*pMax, -INFINITY);
			}
		}
	}
}

float xuiInternalProgressRateData(const xui_progress_value_t* pData)
{
	double fRate;

	if ( (pData == NULL) || (pData->fMax == pData->fMin) ) {
		return 0.0f;
	}
	fRate = ((double)pData->fValue - (double)pData->fMin) /
		((double)pData->fMax - (double)pData->fMin);
	if ( fRate <= 0.0 ) return 0.0f;
	if ( fRate >= 1.0 ) return 1.0f;
	return (float)fRate;
}

static int __xuiProgressFormatPercent(const char* s, double fPercent,
	char* sNumber, size_t iCapacity, size_t* pToken)
{
	size_t i = 1;
	int iWidth = 0, iPrecision = -1;
	char sFormat[7];
	int iFormat = 0;
	sFormat[iFormat++] = '%';
	if ( s[i] == '0' ) {
		sFormat[iFormat++] = '0';
		i++;
	}
	while ( s[i] >= '0' && s[i] <= '9' ) {
		iWidth = iWidth * 10 + (s[i++] - '0');
		if ( iWidth > 64 ) iWidth = 64;
	}
	if ( s[i] == '.' ) {
		i++;
		iPrecision = 0;
		while ( s[i] >= '0' && s[i] <= '9' ) {
			iPrecision = iPrecision * 10 + (s[i++] - '0');
			if ( iPrecision > 12 ) iPrecision = 12;
		}
	}
	if ( !s[i] || !strchr("fFgGeE", s[i]) ) return 0;
	/* Only pass a validated conversion. Negative precision via * means unspecified. */
	sFormat[iFormat++] = '*';
	sFormat[iFormat++] = '.';
	sFormat[iFormat++] = '*';
	sFormat[iFormat++] = s[i];
	sFormat[iFormat] = '\0';
	*pToken = i + 1;
	return snprintf(sNumber, iCapacity, sFormat, iWidth, iPrecision, fPercent);
}

/* Format short labels in one pass. Keep counting past the local buffer so
 * unusually long labels can still reuse the widget's existing allocation. */
static int __xuiProgressFormat(const xui_progress_value_t* pData,
	char* sOutput, size_t iCapacity, xui_progress_prepared_text_t* pPrepared)
{
	const char* s = pData->sTextTemplate;
	size_t iLength = 0;
	double fRate = pData->fMax != pData->fMin ?
		((double)pData->fValue - pData->fMin) / ((double)pData->fMax - pData->fMin) : 0.0;
	double fPercent = fRate < 0.0 ? 0.0 : fRate >= 1.0 ? 100.0 : fRate * 100.0;

	pPrepared->bDynamic = 0;
	while ( *s ) {
		char sNumber[128];
		const char* sPart = s;
		size_t iPart = 1, iToken = 1;
		int iNumber = 0;
		if ( (*s == '{' || *s == '}' || *s == '%') && s[1] == *s ) {
			iToken = 2;
		} else if ( *s == '%' ) {
			iNumber = __xuiProgressFormatPercent(s, fPercent, sNumber, sizeof(sNumber), &iToken);
		} else if ( *s == '{' ) {
			double fValue;
			if ( strncmp(s, "{value}", 7) == 0 ) {
				fValue = pData->fValue;
				iToken = 7;
			} else if ( strncmp(s, "{min}", 5) == 0 ) {
				fValue = pData->fMin;
				iToken = 5;
			} else if ( strncmp(s, "{max}", 5) == 0 ) {
				fValue = pData->fMax;
				iToken = 5;
			} else if ( strncmp(s, "{percent}", 9) == 0 ) {
				fValue = fPercent;
				iToken = 9;
			}
			if ( iToken > 1 ) iNumber = snprintf(sNumber, sizeof(sNumber), "%.9g", fValue);
		} else {
			while ( s[iToken] && s[iToken] != '{' && s[iToken] != '}' && s[iToken] != '%' ) iToken++;
			iPart = iToken;
		}
		if ( iNumber != 0 ) {
			if ( iNumber < 0 || (size_t)iNumber >= sizeof(sNumber) ) return XUI_ERROR_INVALID_ARGUMENT;
			pPrepared->bDynamic = 1;
			sPart = sNumber;
			iPart = (size_t)iNumber;
		}
		if ( iPart > SIZE_MAX - iLength - 1 ) return XUI_ERROR_OUT_OF_MEMORY;
		if ( iLength + iPart < iCapacity ) memcpy(sOutput + iLength, sPart, iPart);
		iLength += iPart;
		s += iToken;
	}
	if ( iLength < iCapacity ) sOutput[iLength] = '\0';
	pPrepared->iLength = iLength;
	return XUI_OK;
}

static size_t __xuiProgressCapacityForLength(size_t iLength)
{
	size_t iCapacity = 64;
	while ( iCapacity <= iLength ) {
		if ( iCapacity > SIZE_MAX / 2 ) return iLength + 1;
		iCapacity *= 2;
	}
	return iCapacity;
}

static int __xuiProgressWriteDisplay(const xui_progress_value_t* pData,
	xui_progress_prepared_text_t* pPrepared, char* sDisplay, size_t iCapacity)
{
	if ( pPrepared->iLength < sizeof(pPrepared->sLocal) ) {
		memcpy(sDisplay, pPrepared->sLocal, pPrepared->iLength + 1);
		return XUI_OK;
	}
	int iRet = __xuiProgressFormat(pData, sDisplay, iCapacity, pPrepared);
	if ( iRet != XUI_OK ) return iRet;
	return pPrepared->iLength < iCapacity ? XUI_OK : XUI_ERROR_OUT_OF_MEMORY;
}

static int __xuiProgressPrepareDisplay(const xui_progress_value_t* pData,
	xui_progress_prepared_text_t* pPrepared, bool bReuse)
{
	int iRet = __xuiProgressFormat(pData, pPrepared->sLocal,
		sizeof(pPrepared->sLocal), pPrepared);
	if ( iRet != XUI_OK ) return iRet;

	/* Keep the old bytes intact until invalidation and accessibility tracking succeed. */
	if ( bReuse && pData->sDisplayText != pData->sPaintingText &&
	     pPrepared->iLength < pData->iDisplayCapacity ) {
		pPrepared->bDisplayChanged = pPrepared->iLength >= sizeof(pPrepared->sLocal) ||
			strcmp(pData->sDisplayText, pPrepared->sLocal) != 0;
		return XUI_OK;
	}
	pPrepared->bDisplayChanged = true;
	size_t iCapacity = pPrepared->bDynamic ?
		__xuiProgressCapacityForLength(pPrepared->iLength) : pPrepared->iLength + 1;
	char* sDisplay = (char*)xrtMalloc(iCapacity);
	if ( !sDisplay ) return XUI_ERROR_OUT_OF_MEMORY;
	iRet = __xuiProgressWriteDisplay(pData, pPrepared, sDisplay, iCapacity);
	if ( iRet != XUI_OK ) {
		xrtFree(sDisplay);
		return iRet;
	}
	pPrepared->sDisplay = sDisplay;
	pPrepared->iDisplayCapacity = iCapacity;
	return XUI_OK;
}

void xuiInternalProgressPreparedTextClear(xui_progress_prepared_text_t* pPrepared)
{
	if ( pPrepared == NULL ) return;
	if ( pPrepared->sTemplate != NULL ) xrtFree(pPrepared->sTemplate);
	if ( pPrepared->sDisplay != NULL ) xrtFree(pPrepared->sDisplay);
	memset(pPrepared, 0, sizeof(*pPrepared));
}

int xuiInternalProgressPrepareText(const xui_progress_value_t* pData,
	const char* sTextTemplate, xui_progress_prepared_text_t* pPrepared)
{
	xui_progress_value_t tCandidate;
	int iRet;

	if ( pData == NULL || pPrepared == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(pPrepared, 0, sizeof(*pPrepared));
	if ( sTextTemplate == NULL ) return XUI_OK;
	pPrepared->sTemplate = xuiInternalStringDuplicateNullable(sTextTemplate);
	if ( !pPrepared->sTemplate ) return XUI_ERROR_OUT_OF_MEMORY;
	tCandidate = *pData;
	tCandidate.sTextTemplate = pPrepared->sTemplate;
	iRet = __xuiProgressPrepareDisplay(&tCandidate, pPrepared, false);
	if ( iRet != XUI_OK ) xuiInternalProgressPreparedTextClear(pPrepared);
	return iRet;
}

void xuiInternalProgressReleaseDisplayText(xui_progress_value_t* pData)
{
	if ( pData->sDisplayText != NULL && pData->sDisplayText != pData->sPaintingText ) {
		xrtFree(pData->sDisplayText);
	}
}

void xuiInternalProgressCommitPreparedText(xui_progress_value_t* pData,
	xui_progress_prepared_text_t* pPrepared)
{
	if ( pData == NULL || pPrepared == NULL ) return;
	if ( pData->sTextTemplate != NULL ) xrtFree(pData->sTextTemplate);
	xuiInternalProgressReleaseDisplayText(pData);
	pData->sTextTemplate = pPrepared->sTemplate;
	pData->sDisplayText = pPrepared->sDisplay;
	pData->iDisplayCapacity = pPrepared->iDisplayCapacity;
	pData->bTemplateDynamic = pPrepared->bDynamic;
	memset(pPrepared, 0, sizeof(*pPrepared));
}

int xuiInternalProgressSetTextTemplateData(xui_progress_value_t* pData,
	const char* sTextTemplate)
{
	xui_progress_prepared_text_t tPrepared;
	int iRet;

	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = xuiInternalProgressPrepareText(pData, sTextTemplate, &tPrepared);
	if ( iRet != XUI_OK ) return iRet;
	xuiInternalProgressCommitPreparedText(pData, &tPrepared);
	return XUI_OK;
}

int xuiInternalProgressPrepareNumeric(const xui_progress_value_t* pCandidate,
	xui_progress_prepared_text_t* pPrepared)
{
	pPrepared->sTemplate = NULL;
	pPrepared->sDisplay = NULL;
	pPrepared->bDisplayChanged = false;
	if ( !pCandidate->bTemplateDynamic ) return XUI_OK;
	return __xuiProgressPrepareDisplay(pCandidate, pPrepared, true);
}

int xuiInternalProgressCommitNumeric(xui_progress_value_t* pCurrent,
	const xui_progress_value_t* pCandidate, xui_progress_prepared_text_t* pPrepared)
{
	if ( pPrepared->sDisplay ) {
		xuiInternalProgressReleaseDisplayText(pCurrent);
		pCurrent->sDisplayText = pPrepared->sDisplay;
		pCurrent->iDisplayCapacity = pPrepared->iDisplayCapacity;
		pPrepared->sDisplay = NULL;
	} else if ( pPrepared->bDisplayChanged ) {
		int iRet = __xuiProgressWriteDisplay(pCandidate, pPrepared,
			pCurrent->sDisplayText, pCurrent->iDisplayCapacity);
		if ( iRet != XUI_OK ) return iRet;
	}
	pCurrent->fMin = pCandidate->fMin;
	pCurrent->fMax = pCandidate->fMax;
	pCurrent->fValue = pCandidate->fValue;
	return XUI_OK;
}

#endif
