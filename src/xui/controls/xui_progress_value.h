#ifndef XUI_PROGRESS_VALUE_H
#define XUI_PROGRESS_VALUE_H

#include "xui_internal.h"

/* Numeric state and the formatted text snapshot shared by both progress controls. */
typedef struct xui_progress_value_t {
	char* sTextTemplate;
	char* sDisplayText;
	char* sPaintingText;
	size_t iDisplayCapacity;
	float fMin;
	float fMax;
	float fValue;
	int bTemplateFormatted;
	int bTemplateDynamic;
} xui_progress_value_t;

typedef struct xui_progress_prepared_text_t {
	char* sTemplate;
	char* sDisplay;
	size_t iDisplayCapacity;
	int bFormatted;
	int bDynamic;
} xui_progress_prepared_text_t;

float xuiInternalProgressClampFloat(float fValue, float fMin, float fMax);
void xuiInternalProgressNormalizeRange(float* pMin, float* pMax);
float xuiInternalProgressRateData(const xui_progress_value_t* pData);
int xuiInternalProgressFormatTemplateInto(const xui_progress_value_t* pData,
	char* sOutput, size_t iCapacity, size_t* pLength);
void xuiInternalProgressPreparedTextClear(xui_progress_prepared_text_t* pPrepared);
int xuiInternalProgressPrepareText(const xui_progress_value_t* pData,
	const char* sTextTemplate, xui_progress_prepared_text_t* pPrepared);
void xuiInternalProgressReleaseDisplayText(xui_progress_value_t* pData);
void xuiInternalProgressCommitPreparedText(xui_progress_value_t* pData,
	xui_progress_prepared_text_t* pPrepared);
int xuiInternalProgressSetTextTemplateData(xui_progress_value_t* pData,
	const char* sTextTemplate);
int xuiInternalProgressPrepareDynamicDisplay(const xui_progress_value_t* pCandidate,
	const xui_progress_value_t* pCurrent, char** psDisplay, size_t* pCapacity,
	int* pReuseCurrent);

#endif
