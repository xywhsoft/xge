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

static int __xuiProgressParsePercentFormat(const char* sText,
	size_t* pLength, int* pWidth, int* pPrecision, int* pZeroPad,
	char* pConversion)
{
	size_t i;
	int iWidth;
	int iPrecision;
	int bZeroPad;
	char cConversion;

	if ( (sText == NULL) || (sText[0] != '%') || (sText[1] == '%') ) {
		return 0;
	}
	i = 1u;
	bZeroPad = 0;
	if ( sText[i] == '0' ) {
		bZeroPad = 1;
		i++;
	}
	iWidth = 0;
	while ( sText[i] >= '0' && sText[i] <= '9' ) {
		if ( iWidth < 64 ) iWidth = iWidth * 10 + (sText[i] - '0');
		if ( iWidth > 64 ) iWidth = 64;
		i++;
	}
	iPrecision = -1;
	if ( sText[i] == '.' ) {
		i++;
		iPrecision = 0;
		while ( sText[i] >= '0' && sText[i] <= '9' ) {
			if ( iPrecision < 12 ) iPrecision = iPrecision * 10 + (sText[i] - '0');
			if ( iPrecision > 12 ) iPrecision = 12;
			i++;
		}
	}
	cConversion = sText[i];
	if ( cConversion != 'f' && cConversion != 'F' &&
	     cConversion != 'g' && cConversion != 'G' &&
	     cConversion != 'e' && cConversion != 'E' ) {
		return 0;
	}
	if ( pLength != NULL ) *pLength = i + 1u;
	if ( pWidth != NULL ) *pWidth = iWidth;
	if ( pPrecision != NULL ) *pPrecision = iPrecision;
	if ( pZeroPad != NULL ) *pZeroPad = bZeroPad;
	if ( pConversion != NULL ) *pConversion = cConversion;
	return 1;
}

static int __xuiProgressTemplateIsDynamic(const char* sTextTemplate)
{
	size_t i;

	if ( sTextTemplate == NULL ) {
		return 0;
	}
	for ( i = 0u; sTextTemplate[i] != 0; i++ ) {
		if ( sTextTemplate[i] == '{' ) {
			if ( sTextTemplate[i + 1] == '{' ) {
				i++;
				continue;
			}
			if ( strncmp(sTextTemplate + i, "{value}", 7u) == 0 ||
			     strncmp(sTextTemplate + i, "{min}", 5u) == 0 ||
			     strncmp(sTextTemplate + i, "{max}", 5u) == 0 ||
			     strncmp(sTextTemplate + i, "{percent}", 9u) == 0 ) {
				return 1;
			}
			continue;
		}
		if ( sTextTemplate[i] == '}' && sTextTemplate[i + 1] == '}' ) {
			i++;
			continue;
		}
		if ( sTextTemplate[i] != '%' ) {
			continue;
		}
		if ( sTextTemplate[i + 1] == '%' ) {
			i++;
			continue;
		}
		if ( __xuiProgressParsePercentFormat(sTextTemplate + i,
			NULL, NULL, NULL, NULL, NULL) ) return 1;
	}
	return 0;
}

static int __xuiProgressTemplateNeedsFormatting(const char* sTextTemplate)
{
	size_t i;

	if ( sTextTemplate == NULL ) return 0;
	if ( __xuiProgressTemplateIsDynamic(sTextTemplate) ) return 1;
	for ( i = 0u; sTextTemplate[i] != '\0'; i++ ) {
		if ( ((sTextTemplate[i] == '{' || sTextTemplate[i] == '}') &&
		      sTextTemplate[i + 1] == sTextTemplate[i]) ||
		     (sTextTemplate[i] == '%' && sTextTemplate[i + 1] == '%') ) {
			return 1;
		}
	}
	return 0;
}

static char* __xuiProgressCopyText(const char* sText)
{
	return xuiInternalStringDuplicateNullable(sText);
}

typedef struct xui_progress_text_writer_t {
	char* sText;
	size_t iLength;
	size_t iCapacity;
} xui_progress_text_writer_t;


static int __xuiProgressWriterAppend(xui_progress_text_writer_t* pWriter,
	const char* sText, size_t iTextLength)
{
	size_t iNeed;

	if ( pWriter == NULL || (iTextLength > 0u && sText == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( iTextLength > SIZE_MAX - pWriter->iLength - 1u ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	iNeed = pWriter->iLength + iTextLength + 1u;
	if ( pWriter->sText != NULL ) {
		if ( iNeed > pWriter->iCapacity ) return XUI_ERROR_OUT_OF_MEMORY;
		if ( iTextLength > 0u ) {
			memcpy(pWriter->sText + pWriter->iLength, sText, iTextLength);
		}
		pWriter->sText[pWriter->iLength + iTextLength] = '\0';
	}
	pWriter->iLength += iTextLength;
	return XUI_OK;
}

static int __xuiProgressWriterAppendNumber(xui_progress_text_writer_t* pWriter,
	double fValue)
{
	char sNumber[64];
	int iLength;

	iLength = snprintf(sNumber, sizeof(sNumber), "%.9g", fValue);
	if ( iLength < 0 || (size_t)iLength >= sizeof(sNumber) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return __xuiProgressWriterAppend(pWriter, sNumber, (size_t)iLength);
}

int xuiInternalProgressFormatTemplateInto(const xui_progress_value_t* pData,
	char* sOutput, size_t iCapacity, size_t* pLength)
{
	xui_progress_text_writer_t tWriter;
	const char* sTemplate;
	char sFormat[32];
	char sNumber[128];
	size_t iTokenLength;
	size_t i;
	int iRet;
	int iWidth;
	int iPrecision;
	int bZeroPad;
	char cConversion;
	double fRate;
	double fPercent;

	if ( pData == NULL || pData->sTextTemplate == NULL || pLength == NULL ||
	     (sOutput != NULL && iCapacity == 0u) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	memset(&tWriter, 0, sizeof(tWriter));
	tWriter.sText = sOutput;
	tWriter.iCapacity = iCapacity;
	if ( sOutput != NULL ) sOutput[0] = '\0';
	sTemplate = pData->sTextTemplate;
	fRate = pData->fMax != pData->fMin ?
		((double)pData->fValue - (double)pData->fMin) /
		((double)pData->fMax - (double)pData->fMin) : 0.0;
	if ( fRate < 0.0 ) fRate = 0.0;
	if ( fRate > 1.0 ) fRate = 1.0;
	fPercent = fRate * 100.0;

	for ( i = 0u; sTemplate[i] != '\0'; ) {
		if ( sTemplate[i] == '{' ) {
			if ( sTemplate[i + 1] == '{' ) {
				iRet = __xuiProgressWriterAppend(&tWriter, "{", 1u);
				i += 2u;
			} else if ( strncmp(sTemplate + i, "{value}", 7u) == 0 ) {
				iRet = __xuiProgressWriterAppendNumber(&tWriter, pData->fValue);
				i += 7u;
			} else if ( strncmp(sTemplate + i, "{min}", 5u) == 0 ) {
				iRet = __xuiProgressWriterAppendNumber(&tWriter, pData->fMin);
				i += 5u;
			} else if ( strncmp(sTemplate + i, "{max}", 5u) == 0 ) {
				iRet = __xuiProgressWriterAppendNumber(&tWriter, pData->fMax);
				i += 5u;
			} else if ( strncmp(sTemplate + i, "{percent}", 9u) == 0 ) {
				iRet = __xuiProgressWriterAppendNumber(&tWriter, fPercent);
				i += 9u;
			} else {
				iRet = __xuiProgressWriterAppend(&tWriter, sTemplate + i, 1u);
				i++;
			}
			if ( iRet != XUI_OK ) return iRet;
			continue;
		}
		if ( sTemplate[i] == '}' && sTemplate[i + 1] == '}' ) {
			iRet = __xuiProgressWriterAppend(&tWriter, "}", 1u);
			if ( iRet != XUI_OK ) return iRet;
			i += 2u;
			continue;
		}
		if ( sTemplate[i] != '%' ) {
			iRet = __xuiProgressWriterAppend(&tWriter, sTemplate + i, 1u);
			if ( iRet != XUI_OK ) return iRet;
			i++;
			continue;
		}
		if ( sTemplate[i + 1] == '%' ) {
			iRet = __xuiProgressWriterAppend(&tWriter, "%", 1u);
			if ( iRet != XUI_OK ) return iRet;
			i += 2u;
			continue;
		}
		if ( __xuiProgressParsePercentFormat(sTemplate + i, &iTokenLength,
			&iWidth, &iPrecision, &bZeroPad, &cConversion) ) {
			if ( iPrecision >= 0 && iWidth > 0 ) {
				(void)snprintf(sFormat, sizeof(sFormat), "%%%s%d.%d%c",
					bZeroPad ? "0" : "", iWidth, iPrecision, cConversion);
			} else if ( iPrecision >= 0 ) {
				(void)snprintf(sFormat, sizeof(sFormat), "%%.%d%c", iPrecision, cConversion);
			} else if ( iWidth > 0 ) {
				(void)snprintf(sFormat, sizeof(sFormat), "%%%s%d%c",
					bZeroPad ? "0" : "", iWidth, cConversion);
			} else {
				(void)snprintf(sFormat, sizeof(sFormat), "%%%c", cConversion);
			}
			iRet = snprintf(sNumber, sizeof(sNumber), sFormat, fPercent);
			if ( iRet < 0 || (size_t)iRet >= sizeof(sNumber) ) {
				return XUI_ERROR_INVALID_ARGUMENT;
			}
			iRet = __xuiProgressWriterAppend(&tWriter, sNumber, (size_t)iRet);
			if ( iRet != XUI_OK ) return iRet;
			i += iTokenLength;
			continue;
		}
		iRet = __xuiProgressWriterAppend(&tWriter, "%", 1u);
		if ( iRet != XUI_OK ) return iRet;
		i++;
	}
	*pLength = tWriter.iLength;
	return XUI_OK;
}

static int __xuiProgressCapacityForLength(size_t iLength, size_t* pCapacity)
{
	size_t iNeed;
	size_t iCapacity;

	if ( pCapacity == NULL || iLength == SIZE_MAX ) return XUI_ERROR_OUT_OF_MEMORY;
	iNeed = iLength + 1u;
	iCapacity = 64u;
	while ( iCapacity < iNeed ) {
		if ( iCapacity > SIZE_MAX / 2u ) {
			iCapacity = iNeed;
			break;
		}
		iCapacity *= 2u;
	}
	*pCapacity = iCapacity;
	return XUI_OK;
}

static int __xuiProgressBuildDisplayText(const xui_progress_value_t* pData,
	char** psText, size_t* pCapacity)
{
	char* sNew;
	size_t iLength;
	size_t iCapacity;
	int iRet;

	if ( pData == NULL || psText == NULL || pCapacity == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*psText = NULL;
	*pCapacity = 0u;
	if ( pData->sTextTemplate == NULL ) return XUI_OK;
	if ( pData->bTemplateFormatted ) {
		iRet = xuiInternalProgressFormatTemplateInto(pData, NULL, 0u, &iLength);
		if ( iRet != XUI_OK ) return iRet;
	} else {
		iLength = strlen(pData->sTextTemplate);
	}
	if ( pData->bTemplateDynamic ) {
		iRet = __xuiProgressCapacityForLength(iLength, &iCapacity);
		if ( iRet != XUI_OK ) return iRet;
	} else {
		if ( iLength == SIZE_MAX ) return XUI_ERROR_OUT_OF_MEMORY;
		iCapacity = iLength + 1u;
	}
	sNew = (char*)xrtMalloc(iCapacity);
	if ( sNew == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	if ( pData->bTemplateFormatted ) {
		iRet = xuiInternalProgressFormatTemplateInto(pData, sNew, iCapacity, &iLength);
		if ( iRet != XUI_OK ) {
			xrtFree(sNew);
			return iRet;
		}
	} else {
		memcpy(sNew, pData->sTextTemplate, iLength + 1u);
	}
	*psText = sNew;
	*pCapacity = iCapacity;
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
	pPrepared->sTemplate = __xuiProgressCopyText(sTextTemplate);
	if ( sTextTemplate != NULL && pPrepared->sTemplate == NULL ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	pPrepared->bFormatted = __xuiProgressTemplateNeedsFormatting(pPrepared->sTemplate);
	pPrepared->bDynamic = __xuiProgressTemplateIsDynamic(pPrepared->sTemplate);
	tCandidate = *pData;
	tCandidate.sTextTemplate = pPrepared->sTemplate;
	tCandidate.bTemplateFormatted = pPrepared->bFormatted;
	tCandidate.bTemplateDynamic = pPrepared->bDynamic;
	iRet = __xuiProgressBuildDisplayText(&tCandidate, &pPrepared->sDisplay,
		&pPrepared->iDisplayCapacity);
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
	pData->bTemplateFormatted = pPrepared->bFormatted;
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

int xuiInternalProgressPrepareDynamicDisplay(const xui_progress_value_t* pCandidate,
	const xui_progress_value_t* pCurrent, char** psDisplay, size_t* pCapacity,
	int* pReuseCurrent)
{
	char* sDisplay;
	size_t iLength;
	size_t iCapacity;
	int iRet;

	if ( pCandidate == NULL || pCurrent == NULL || psDisplay == NULL ||
	     pCapacity == NULL || pReuseCurrent == NULL ||
	     !pCandidate->bTemplateDynamic ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = xuiInternalProgressFormatTemplateInto(pCandidate, NULL, 0u, &iLength);
	if ( iRet != XUI_OK ) return iRet;
	if ( pCurrent->sDisplayText != NULL && pCurrent->sDisplayText != pCurrent->sPaintingText &&
	     iLength < pCurrent->iDisplayCapacity ) {
		*psDisplay = pCurrent->sDisplayText;
		*pCapacity = pCurrent->iDisplayCapacity;
		*pReuseCurrent = 1;
		return XUI_OK;
	}
	iRet = __xuiProgressCapacityForLength(iLength, &iCapacity);
	if ( iRet != XUI_OK ) return iRet;
	sDisplay = (char*)xrtMalloc(iCapacity);
	if ( sDisplay == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	iRet = xuiInternalProgressFormatTemplateInto(pCandidate, sDisplay, iCapacity,
		&iLength);
	if ( iRet != XUI_OK ) {
		xrtFree(sDisplay);
		return iRet;
	}
	*psDisplay = sDisplay;
	*pCapacity = iCapacity;
	*pReuseCurrent = 0;
	return XUI_OK;
}

#endif
