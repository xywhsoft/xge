#ifndef XUI_CODE_EDITING_INTERNAL_H
#define XUI_CODE_EDITING_INTERNAL_H

#include "xui.h"

xui_code_range_t xuiInternalCodeEditingClampRange(xui_code_document pDocument, xui_code_range_t tRange);
int xuiInternalCodeEditingInsertText(xui_code_document pDocument, xui_code_selection_model pSelection,
	const char* sText, int bReadonly, const xui_code_range_t* pReplacement);

#endif
