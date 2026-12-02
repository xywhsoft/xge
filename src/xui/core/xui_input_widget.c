#include "xui_config.h"
#if XUI_ENABLE_INPUT
#include "xui_internal.h"
#include "xui_accessibility_text_internal.h"
#include "xui_native_accessibility_internal.h"
#include "xui_pointer_press_internal.h"
#include "xui_text_bidi.h"
#include "xui_text_internal.h"

#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#define XUI_INPUT_PADDING_LEFT	8.0f
#define XUI_INPUT_PADDING_TOP	4.0f
#define XUI_INPUT_PADDING_RIGHT	8.0f
#define XUI_INPUT_PADDING_BOTTOM	4.0f
#define XUI_INPUT_DECORATION_DEFAULT_WIDTH	22.0f

struct xui_input_decoration_t {
	struct xui_input_decoration_t* pNext;
	xui_widget pWidget;
	xui_lifetime_link_t* pLifetimeLinks;
	xui_callback_record_t* pCallbackOwner;
	unsigned iActiveCalls;
	bool bOwnsSurface;
	int iSide;
	int iKind;
	int iVisibleMode;
	float fWidth;
	float fPadding;
	int iIcon;
	char* sText;
	xui_surface pSurface;
	xui_rect_t tSrc;
	uint32_t iColor;
	uint32_t iHoverColor;
	uint32_t iActiveColor;
	uint32_t iDisabledColor;
	xui_input_decoration_click_proc onClick;
	xui_input_decoration_paint_proc onPaint;
	void* pUser;
	xui_rect_t tRect;
};

typedef struct xui_input_history_t {
	char* sRemoved;
	char* sInserted;
	int iRemovedCapacity;
	int iInsertedCapacity;
	int iStart;
	int iRemovedLength;
	int iInsertedLength;
	int iBeforeCursor;
	int iBeforeSelectStart;
	int iBeforeSelectEnd;
	float fBeforeScrollX;
	int iAfterCursor;
	int iAfterSelectStart;
	int iAfterSelectEnd;
	float fAfterScrollX;
	int iMoveStart, iMoveLength, iMoveDestination;
	bool bBeforeCaretTrailing, bAfterCaretTrailing;
} xui_input_history_t;

typedef struct xui_input_text_range xui_input_text_range;
typedef struct xui_input_bidi_layout xui_input_bidi_layout;

typedef struct {
	atomic_uint refs;
	atomic_bool locked;
	xui_widget widget; /* Only the UI thread reads or clears this pointer. */
	xui_input_text_range* ranges;
} xui_input_text_owner;

typedef struct xui_input_data_t {
    int bTextUpdating;
	bool bDecorationUpdating;
	char* sText;
	int iTextCapacity;
	int iTextLength;
	char* sPlaceholder;
	int iPlaceholderCapacity;
	char* sDisplay;
	int iDisplayCapacity;
	char* sScratch;
	int iScratchCapacity;
	char* sImeText;
	int iImeTextCapacity;
	char* sImeDisplay;
	int iImeDisplayCapacity;
	char* sFocusText;
	int iFocusTextCapacity;
	char* arrMenuTitle[XUI_INPUT_MENU_COUNT];
	xui_text_shape_t tTextShape;
	double* pTextShapeAdvances;
	xui_input_bidi_layout* pBidiLayout;
	uint32_t iBidiImeVersion;
	bool bMaybeBidi, bImeMaybeBidi, bCaretTrailing, bBidiBuilding;
	xui_internal_text_chunk_cache_t tTextChunks;
	xui_font pTextShapeFont;
	uint32_t iTextVersion;
	uint32_t iTextShapeVersion;
	uint32_t iTextShapeDpiGeneration;
	int bTextShapeValid;
	xui_widget pMenu;
	xui_input_decoration pLeadingDecoration;
	xui_input_decoration pTrailingDecoration;
	xui_input_decoration pHoverDecoration;
	xui_input_decoration pActiveDecoration;
	xui_font pFont;
	xui_input_change_proc onChange;
	void* pChangeUser;
	xui_internal_input_text_changing_proc onTextChanging;
	int iChangeCount;
	int iCursor;
	int iAnchor;
	int iSelectStart;
	int iSelectEnd;
	int bImeComposing;
	int iImeAnchorStart;
	int iImeAnchorEnd;
	int iImeCursor;
	int iImeSelectionStart;
	int iImeSelectionEnd;
	int iImeAttribute;
	int iDragAnchor;
	int bDragging;
	int bPressPending;
	int bPressInsideSelection;
	int bMovingSelection;
	int iPressCursor;
	float fPressX;
	float fPressY;
	xui_pointer_owner_t tPointerOwner;
	float fScrollX;
	bool bAccessibleScroll;
	int iMaxLength;
	int iTextAlign;
	int bPassword;
	xui_input_text_owner* pAccessibleText;
	int bReadonly;
#if defined(_WIN32)
	bool bTrackingReadonly;
#endif
	int bError;
	xui_input_history_t tUndo;
	xui_input_history_t tRedo;
	int bCanUndo;
	int bCanRedo;
	int bUndoInsertGroup;
	int iUndoInsertEnd;
	uint32_t iTextColor;
	uint32_t iPlaceholderColor;
	uint32_t iDisabledTextColor;
	uint32_t iBackgroundColor;
	uint32_t iHoverBackgroundColor;
	uint32_t iDisabledBackgroundColor;
	uint32_t iBorderColor;
	uint32_t iHoverBorderColor;
	uint32_t iFocusBorderColor;
	uint32_t iDisabledBorderColor;
	uint32_t iErrorBackgroundColor;
	uint32_t iErrorBorderColor;
	uint32_t iSelectionColor;
	uint32_t iCursorColor;
	float fBorderWidth;
	float fLeadingDecorationWidth;
	float fTrailingDecorationWidth;
	xui_rect_t tTextRect;
	xui_rect_t tCursorRect;
} xui_input_data_t;

static int __xuiInputAssignTextBytes(xui_widget pWidget,xui_input_data_t* pData, const char* sText, int iSize);
static int __xuiInputDeleteRange(xui_widget pWidget, xui_input_data_t* pData, int iStart, int iEnd, int bNotify, int bUndo);
static int __xuiInputInsertText(xui_widget pWidget, xui_input_data_t* pData, const char* sInsert, int iInsertSize);
static int __xuiInputMoveSelectionToCursor(xui_widget pWidget, xui_input_data_t* pData, int iTarget);
static int __xuiInputImplAssignTextBytes(xui_widget,xui_input_data_t*,const char*,int,int);
static void __xuiInputTrackTextEdit(xui_input_data_t*, int, int, const char*, int);
static void __xuiInputTrackTextMove(xui_input_data_t*, int, int, int);
static int __xuiInputSetTextInternal(xui_widget,xui_input_data_t*,const char*,int,int);
static int __xuiInputContentMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser);
static int __xuiInputCacheRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser);
static int __xuiInputEditSetText(xui_widget pWidget, const char* sText);

static const xui_internal_edit_adapter_t g_xuiInputEditAdapter = {
	XUI_EDIT_CAP_TEXT | XUI_EDIT_CAP_SELECTION | XUI_EDIT_CAP_CLIPBOARD |
	XUI_EDIT_CAP_UNDO | XUI_EDIT_CAP_READONLY | XUI_EDIT_CAP_CARET_RECT |
	XUI_EDIT_CAP_CONTEXT_MENU | XUI_EDIT_CAP_IME | XUI_EDIT_CAP_FORM_VALUE,
	__xuiInputEditSetText, xuiInputGetText, xuiInputSetSelection, xuiInputGetSelection,
	xuiInputHasSelection, xuiInputSelectAll, xuiInputCopy, xuiInputCut,
	xuiInputPaste, xuiInputDeleteSelection, xuiInputUndo, xuiInputRedo,
	xuiInputCanUndo, xuiInputCanRedo, xuiInputSetReadonly, xuiInputIsReadonly,
	xuiInputGetCursorRect, xuiInputOpenMenu
};

static int __xuiInputMoveCursor(xui_widget pWidget, xui_input_data_t* pData, int iNewCursor, int bExtend);
static int __xuiInputSetSelectionData(xui_input_data_t* pData, int iStart, int iEnd);
static int __xuiInputSyncCursor(xui_widget pWidget, xui_input_data_t* pData);
static xui_input_decoration __xuiInputDecorationHit(xui_widget pWidget, xui_input_data_t* pData, float fWorldX, float fWorldY);
static int __xuiInputDecorationBelongs(xui_input_data_t* pData, xui_input_decoration pDecoration);

static int __xuiInputMenuTextId(int iCommand)
{
	switch ( iCommand ) {
	case XUI_INPUT_MENU_UNDO: return XUI_TR_EDIT_UNDO;
	case XUI_INPUT_MENU_CUT: return XUI_TR_EDIT_CUT;
	case XUI_INPUT_MENU_COPY: return XUI_TR_EDIT_COPY;
	case XUI_INPUT_MENU_PASTE: return XUI_TR_EDIT_PASTE;
	case XUI_INPUT_MENU_DELETE: return XUI_TR_EDIT_DELETE;
	case XUI_INPUT_MENU_SELECT_ALL: return XUI_TR_EDIT_SELECT_ALL;
	case XUI_INPUT_MENU_REDO: return XUI_TR_EDIT_REDO;
	default: return XUI_TR_NONE;
	}
}

static int __xuiInputAlignValid(int iAlign)
{
	return (iAlign == XUI_INPUT_ALIGN_LEFT) ||
	       (iAlign == XUI_INPUT_ALIGN_CENTER) ||
	       (iAlign == XUI_INPUT_ALIGN_RIGHT);
}

static int __xuiInputDescValid(const xui_input_desc_t* pDesc)
{
	if ( pDesc == NULL ) {
		return 1;
	}
	if ( (pDesc->iSize != 0) && (pDesc->iSize < sizeof(*pDesc)) ) {
		return 0;
	}
	if ( (pDesc->iMaxLength < 0) || !__xuiInputAlignValid(pDesc->iTextAlign) ) {
		return 0;
	}
	if ( !isfinite(pDesc->fBorderWidth) || pDesc->fBorderWidth < 0.0f ||
	     pDesc->fBorderWidth > XUI_LAYOUT_UNBOUNDED ) {
		return 0;
	}
	return 1;
}

static int __xuiInputDecorationSideValid(int iSide)
{
	return (iSide == XUI_INPUT_DECORATION_SIDE_LEADING) ||
	       (iSide == XUI_INPUT_DECORATION_SIDE_TRAILING);
}

static int __xuiInputDecorationKindValid(int iKind)
{
	return (iKind >= XUI_INPUT_DECORATION_NONE) &&
	       (iKind <= XUI_INPUT_DECORATION_CUSTOM_PAINT);
}

static int __xuiInputDecorationVisibleModeValid(int iMode)
{
	return (iMode >= XUI_INPUT_DECORATION_VISIBLE_ALWAYS) &&
	       (iMode <= XUI_INPUT_DECORATION_VISIBLE_FOCUSED_NOT_EMPTY);
}

static int __xuiInputDecorationDescValid(const xui_input_decoration_desc_t* pDesc)
{
	if ( pDesc == NULL ) {
		return 0;
	}
	if ( (pDesc->iSize != 0) && (pDesc->iSize < sizeof(*pDesc)) ) {
		return 0;
	}
	if ( !__xuiInputDecorationKindValid(pDesc->iKind) ||
	     !__xuiInputDecorationVisibleModeValid(pDesc->iVisibleMode) ) {
		return 0;
	}
	if ( !isfinite(pDesc->fWidth) || !isfinite(pDesc->fPadding) ||
	     (pDesc->fWidth < 0.0f) || (pDesc->fPadding < 0.0f) ||
	     (pDesc->fWidth > XUI_LAYOUT_UNBOUNDED) ||
	     (pDesc->fPadding > XUI_LAYOUT_UNBOUNDED) ) {
		return 0;
	}
	return 1;
}

static int __xuiInputAlpha(uint32_t iColor)
{
	return (int)(iColor & 0xffu);
}

static uint32_t __xuiInputColorWithAlpha(uint32_t iColor, uint32_t iAlpha)
{
	return (iColor & 0xffffff00u) | (iAlpha & 0xffu);
}

static int __xuiInputTextReserve(char** psText, int* pCapacity, int iCapacity)
{
	return xuiInternalTextBufferReserve(psText, pCapacity, iCapacity);
}

static int __xuiInputStringSize(const char* sText, int* pSize)
{
	size_t iSize;

	if ( pSize == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( sText == NULL ) sText = "";
	iSize = strlen(sText);
	if ( iSize > (size_t)INT_MAX ) return XUI_ERROR_BUFFER_TOO_SMALL;
	*pSize = (int)iSize;
	return XUI_OK;
}

static int __xuiInputStringSet(char** psText, int* pCapacity, const char* sText)
{
	int iNeed;
	int iRet;

	if ( sText == NULL ) {
		sText = "";
	}
	iRet = __xuiInputStringSize(sText, &iNeed);
	if ( iRet != XUI_OK ) return iRet;
	if ( iNeed == INT_MAX ) return XUI_ERROR_BUFFER_TOO_SMALL;
	iNeed++;
	iRet = __xuiInputTextReserve(psText, pCapacity, iNeed);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	memmove(*psText, sText, (size_t)iNeed);
	return XUI_OK;
}

static char* __xuiInputStringDuplicate(const char* sText)
{
	char* sCopy;
	int iCapacity;

	sCopy = NULL;
	iCapacity = 0;
	if ( __xuiInputStringSet(&sCopy, &iCapacity, sText) != XUI_OK ) {
		return NULL;
	}
	return sCopy;
}

static int __xuiInputUtf8Next(const char* sText, int iLen, int iPos)
{
	return xuiInternalTextGraphemeNext(sText, iLen, iPos);
}

static int __xuiInputUtf8Prev(const char* sText, int iLen, int iPos)
{
	return xuiInternalTextGraphemePrev(sText, iLen, iPos);
}

static int __xuiInputUtf8Clamp(const char* sText, int iLen, int iPos)
{
	return xuiInternalTextGraphemeClamp(sText, iLen, iPos);
}

static int __xuiInputUtf8ClampBytes(const char* sText, int iMaxBytes)
{
	int iLen;
	int iPos;
	int iNext;

	if ( sText == NULL || iMaxBytes <= 0 ) {
		return 0;
	}
	iLen = (int)strlen(sText);
	if ( iLen <= iMaxBytes ) {
		return iLen;
	}
	iPos = 0;
	while ( iPos < iLen ) {
		iNext = __xuiInputUtf8Next(sText, iLen, iPos);
		if ( iNext > iMaxBytes ) {
			break;
		}
		iPos = iNext;
	}
	return iPos;
}

static int __xuiInputUtf8CountRange(const char* sText, int iStart, int iEnd)
{
	int iCount;
	int iPos;

	if ( sText == NULL ) {
		return 0;
	}
	if ( iStart < 0 ) {
		iStart = 0;
	}
	if ( iEnd < iStart ) {
		iEnd = iStart;
	}
	iCount = 0;
	iPos = iStart;
	while ( iPos < iEnd && sText[iPos] != '\0' ) {
		iPos = __xuiInputUtf8Next(sText, iEnd, iPos);
		iCount++;
	}
	return iCount;
}

static int __xuiInputPrevWord(xui_input_data_t* pData)
{
	if ( pData == NULL || pData->sText == NULL ) return 0;
	return xuiInternalTextWordPrev(pData->sText, -1, pData->iCursor,
		XUI_INTERNAL_WORD_NATURAL);
}

static int __xuiInputNextWord(xui_input_data_t* pData)
{
	if ( pData == NULL || pData->sText == NULL ) return 0;
	return xuiInternalTextWordNext(pData->sText, -1, pData->iCursor,
		XUI_INTERNAL_WORD_NATURAL);
}

static int __xuiInputSelectWordAt(xui_widget pWidget, xui_input_data_t* pData, int iCursor)
{
	const char* sText;
	int iLen;
	int iStart;
	int iEnd;
	xui_internal_word_kind_t iKind;

	if ( (pWidget == NULL) || (pData == NULL) || (pData->sText == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	sText = pData->sText;
	iLen = (int)strlen(sText);
	if ( iLen <= 0 ) {
		return __xuiInputMoveCursor(pWidget, pData, 0, 0);
	}
	iKind = xuiInternalTextWordRange(sText, iLen, iCursor,
		XUI_INTERNAL_WORD_NATURAL, &iStart, &iEnd);
	if ( iKind == XUI_INTERNAL_WORD_SPACE ) {
		return __xuiInputMoveCursor(pWidget, pData, iCursor, 0);
	}
	return xuiInputSetSelection(pWidget, iStart, iEnd);
}

static int __xuiInputUtf8Encode(uint32_t iCodepoint, char* sText)
{
	if ( sText == NULL ) {
		return 0;
	}
	if ( iCodepoint <= 0x7fu ) {
		sText[0] = (char)iCodepoint;
		return 1;
	}
	if ( iCodepoint <= 0x7ffu ) {
		sText[0] = (char)(0xc0u | ((iCodepoint >> 6) & 0x1fu));
		sText[1] = (char)(0x80u | (iCodepoint & 0x3fu));
		return 2;
	}
	if ( iCodepoint <= 0xffffu ) {
		sText[0] = (char)(0xe0u | ((iCodepoint >> 12) & 0x0fu));
		sText[1] = (char)(0x80u | ((iCodepoint >> 6) & 0x3fu));
		sText[2] = (char)(0x80u | (iCodepoint & 0x3fu));
		return 3;
	}
	if ( iCodepoint <= 0x10ffffu ) {
		sText[0] = (char)(0xf0u | ((iCodepoint >> 18) & 0x07u));
		sText[1] = (char)(0x80u | ((iCodepoint >> 12) & 0x3fu));
		sText[2] = (char)(0x80u | ((iCodepoint >> 6) & 0x3fu));
		sText[3] = (char)(0x80u | (iCodepoint & 0x3fu));
		return 4;
	}
	return 0;
}

static xui_input_data_t* __xuiInputGetData(xui_widget pWidget)
{
    if(xuiInternalWidgetIsValid(pWidget) && pWidget->pContext->bCloseRequested)return NULL;
	xui_context pContext;
	xui_widget_type pType;

	if ( !xuiInternalWidgetIsValid(pWidget) ) {
		return NULL;
	}
	pContext = xuiWidgetGetContext(pWidget);
	pType = xuiWidgetFindType(pContext, "input");
	if ( (pType == NULL) || !xuiWidgetIsType(pWidget, pType) ) {
		return NULL;
	}
	return (xui_input_data_t*)xuiWidgetGetTypeData(pWidget);
}

static int __xuiInputAlive(xui_context pContext, xui_widget pWidget,
	const xui_input_data_t* pExpected)
{
	return xuiInternalContextIsValid(pContext) && !xuiInternalContextDestroyPending(pContext) &&
		xuiInternalWidgetIsValid(pWidget) && __xuiInputGetData(pWidget) == pExpected;
}

static int __xuiInputQueryCursor(xui_widget pWidget, int iX, int iY, void* pUser)
{
	xui_input_data_t* pData;

	if ( !xuiWidgetGetEffectiveEnabled(pWidget) ) {
		return XUI_CURSOR_NOT_ALLOWED;
	}
	pData = (xui_input_data_t*)pUser;
	if ( pData == NULL ) {
		pData = __xuiInputGetData(pWidget);
	}
	return (__xuiInputDecorationHit(pWidget, pData, (float)iX, (float)iY) != NULL) ?
		XUI_CURSOR_ARROW : XUI_CURSOR_IBEAM;
}

static int __xuiInputStyleColor(xui_widget pWidget, const char* sName, uint32_t* pColor)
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

static int __xuiInputStyleFloat(xui_widget pWidget, const char* sName, float* pValue)
{
	xui_style_property_t tProperty;
	int iRet;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty);
	if ( (iRet == XUI_OK) && (tProperty.tValue.iType == XUI_STYLE_VALUE_FLOAT) && (tProperty.tValue.fFloat >= 0.0f) ) {
		*pValue = tProperty.tValue.fFloat;
		return 1;
	}
	return 0;
}

static xui_font __xuiInputStyleFont(xui_widget pWidget, xui_font pBaseFont)
{
	xui_style_property_t tProperty;
	xui_font pFont;
	int iRet;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, "font.name", &tProperty);
	if ( (iRet == XUI_OK) &&
	     (tProperty.tValue.iType == XUI_STYLE_VALUE_STRING) &&
	     (tProperty.tValue.sText != NULL) ) {
		pFont = xuiFindFont(xuiWidgetGetContext(pWidget), tProperty.tValue.sText);
		if ( pFont != NULL ) {
			return pFont;
		}
	}
	return pBaseFont;
}

static xui_font __xuiInputBaseFont(xui_widget pWidget, xui_input_data_t* pData)
{
	return pData->pFont != NULL ? pData->pFont : xuiGetDefaultFont(xuiWidgetGetContext(pWidget));
}

static void __xuiInputResolve(xui_widget pWidget, xui_input_data_t* pData, xui_input_data_t* pResolved)
{
	xui_widget pParent;
	xui_widget_type pNumericType;

	*pResolved = *pData;
	pResolved->pFont = __xuiInputBaseFont(pWidget, pData);
	(void)__xuiInputStyleColor(pWidget, "text.color", &pResolved->iTextColor);
	(void)__xuiInputStyleColor(pWidget, "text.disabled_color", &pResolved->iDisabledTextColor);
	(void)__xuiInputStyleColor(pWidget, "input.text.color", &pResolved->iTextColor);
	(void)__xuiInputStyleColor(pWidget, "input.placeholder.color", &pResolved->iPlaceholderColor);
	(void)__xuiInputStyleColor(pWidget, "input.text.disabled_color", &pResolved->iDisabledTextColor);
	(void)__xuiInputStyleColor(pWidget, "input.background.color", &pResolved->iBackgroundColor);
	(void)__xuiInputStyleColor(pWidget, "input.background.hover_color", &pResolved->iHoverBackgroundColor);
	(void)__xuiInputStyleColor(pWidget, "input.background.disabled_color", &pResolved->iDisabledBackgroundColor);
	(void)__xuiInputStyleColor(pWidget, "input.border.color", &pResolved->iBorderColor);
	(void)__xuiInputStyleColor(pWidget, "input.border.hover_color", &pResolved->iHoverBorderColor);
	(void)__xuiInputStyleColor(pWidget, "input.border.focus_color", &pResolved->iFocusBorderColor);
	pResolved->iDisabledBorderColor = (__xuiInputAlpha(pResolved->iBorderColor) > 120) ?
		__xuiInputColorWithAlpha(pResolved->iBorderColor, 120) : pResolved->iBorderColor;
	(void)__xuiInputStyleColor(pWidget, "input.border.disabled_color", &pResolved->iDisabledBorderColor);
	(void)__xuiInputStyleColor(pWidget, "input.error.background_color", &pResolved->iErrorBackgroundColor);
	(void)__xuiInputStyleColor(pWidget, "input.error.border_color", &pResolved->iErrorBorderColor);
	(void)__xuiInputStyleColor(pWidget, "input.selection.color", &pResolved->iSelectionColor);
	(void)__xuiInputStyleColor(pWidget, "input.cursor.color", &pResolved->iCursorColor);
	(void)__xuiInputStyleFloat(pWidget, "input.border.width", &pResolved->fBorderWidth);
	pResolved->pFont = __xuiInputStyleFont(pWidget, pResolved->pFont);

	/* NumericInput owns the chrome; its editor resolves inherited colors at paint
	 * time so parent class/inline/token changes never get baked into API colors. */
	pParent = xuiWidgetGetParent(pWidget);
	pNumericType = xuiWidgetFindType(xuiWidgetGetContext(pWidget), "numeric_input");
	if ( (pParent != NULL) && (pNumericType != NULL) && xuiWidgetIsType(pParent, pNumericType) ) {
		(void)__xuiInputStyleColor(pParent, "numeric_input.text.color", &pResolved->iTextColor);
		(void)__xuiInputStyleColor(pParent, "numeric_input.text.disabled_color", &pResolved->iDisabledTextColor);
		(void)__xuiInputStyleColor(pParent, "numeric_input.placeholder.color", &pResolved->iPlaceholderColor);
		(void)__xuiInputStyleColor(pParent, "numeric_input.selection.color", &pResolved->iSelectionColor);
		(void)__xuiInputStyleColor(pParent, "numeric_input.cursor.color", &pResolved->iCursorColor);
		pResolved->iBackgroundColor = pResolved->iHoverBackgroundColor = pResolved->iDisabledBackgroundColor = 0;
		pResolved->iErrorBackgroundColor = 0;
		pResolved->iBorderColor = pResolved->iHoverBorderColor = pResolved->iFocusBorderColor = 0;
		pResolved->iDisabledBorderColor = pResolved->iErrorBorderColor = 0;
		pResolved->fBorderWidth = 0.0f;
	}
}

static void __xuiInputSelectionRange(xui_input_data_t* pData, int* pStart, int* pEnd)
{
	int iStart;
	int iEnd;

	iStart = (pData != NULL) ? pData->iSelectStart : 0;
	iEnd = (pData != NULL) ? pData->iSelectEnd : 0;
	if ( iStart > iEnd ) {
		int iTmp = iStart;
		iStart = iEnd;
		iEnd = iTmp;
	}
	if ( pStart != NULL ) {
		*pStart = iStart;
	}
	if ( pEnd != NULL ) {
		*pEnd = iEnd;
	}
}

static int __xuiInputHasSelectionData(xui_input_data_t* pData)
{
	int iStart;
	int iEnd;

	if ( pData == NULL ) {
		return 0;
	}
	__xuiInputSelectionRange(pData, &iStart, &iEnd);
	return iStart != iEnd;
}

static int __xuiInputSetSelectionData(xui_input_data_t* pData, int iStart, int iEnd)
{
	int iLen;

	if ( (pData == NULL) || (pData->sText == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iLen = pData->iTextLength;
	iStart = __xuiInputUtf8Clamp(pData->sText, iLen, iStart);
	iEnd = __xuiInputUtf8Clamp(pData->sText, iLen, iEnd);
	pData->iSelectStart = iStart;
	pData->iSelectEnd = iEnd;
	pData->iCursor = iEnd;
	pData->iAnchor = iStart;
	pData->bCaretTrailing = false;
	return XUI_OK;
}

static int __xuiInputClearSelectionData(xui_input_data_t* pData)
{
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData->iSelectStart = pData->iCursor;
	pData->iSelectEnd = pData->iCursor;
	pData->iAnchor = pData->iCursor;
	return XUI_OK;
}

static int __xuiInputTextEditBegin(xui_widget widget,xui_input_data_t* data,xui_call_scope_t* scope)
{
    if(!widget || !data)return XUI_ERROR_INVALID_ARGUMENT;
    if(data->bTextUpdating)return XUI_ERROR_BUSY;
    int status=xuiCallScopeBegin(widget->pContext,scope);if(status!=XUI_OK)return status;
    data->bTextUpdating=1;return XUI_OK;
}
static int __xuiInputTextEditFinish(xui_input_data_t* data,xui_call_scope_t* scope,int status)
{
    xuiInternalTextChunkCacheCancelEdit(&data->tTextChunks);data->bTextUpdating=0;
    return xuiInternalCallScopeEndRestored(scope,status,xrtTakeError());
}
static int __xuiInputTextEditEnd(xui_widget widget,xui_input_data_t* data,xui_call_scope_t* scope,int status)
{
    if(status==XUI_OK && (!xuiInternalContextIsValid(widget->pContext) || !xuiInternalWidgetIsValid(widget)))status=XUI_ERROR_INVALID_STATE;
    return __xuiInputTextEditFinish(data,scope,status);
}

#include "xui_input_bidi.inl"

static int __xuiInputTextShapeClearOutcome(xui_widget widget,xui_input_data_t* data,int prior,bool chunks)
{
    if(!data)return prior;
    xui_context context=widget->pContext;bool managed=context->pOwnedProxy!=NULL;
    xui_cleanup_receipt_t receipt={0};xuiInternalCleanupStart(&receipt,prior);
    int ready=xuiInternalTextShapeReady(&data->tTextShape,managed);
    if(ready==XUI_OK)ready=__xuiInputBidiReady(data->pBidiLayout,managed);
    if(ready==XUI_OK && chunks)ready=xuiInternalTextChunkCacheReady(&data->tTextChunks,managed);
    if(ready!=XUI_OK){xuiInternalCleanupAdd(&receipt,ready);return xuiInternalCleanupEnd(NULL,&receipt);}
    bool consumed=false,called=false;
    int status=xuiInternalTextShapeFreeOutcome(&data->tTextShape,&consumed,&called);
    if(called)xuiInternalContextCleanupOutcome(context,status,&receipt.status,&receipt.error);
    else xuiInternalCleanupAdd(&receipt,status);
    if(consumed){
        xrtFree(data->pTextShapeAdvances);data->pTextShapeAdvances=NULL;data->pTextShapeFont=NULL;
        data->iTextShapeVersion=data->iTextShapeDpiGeneration=0;data->bTextShapeValid=0;
    }
    __xuiInputBidiCleanup(widget,data,&receipt,false);
    if(chunks)xuiInternalCleanupAdd(&receipt,xuiInternalTextChunkCacheClearChecked(context,&data->tTextChunks));
    return xuiInternalCleanupEnd(NULL,&receipt);
}
static int __xuiInputTextShapeClear(xui_widget widget,xui_input_data_t* data)
{return __xuiInputTextShapeClearOutcome(widget,data,XUI_OK,true);}
static int __xuiInputFullShapeClear(xui_widget widget,xui_input_data_t* data)
{return __xuiInputTextShapeClearOutcome(widget,data,XUI_OK,false);}
static int __xuiInputTextShapeDirty(xui_widget widget,xui_input_data_t* data)
{
    if(!data)return XUI_ERROR_INVALID_ARGUMENT;
    int status=__xuiInputTextShapeClear(widget,data);if(status!=XUI_OK)return status;
    if(++data->iTextVersion==0)data->iTextVersion=1;
    if(!xuiInternalContextIsValid(widget->pContext) || !xuiInternalWidgetIsValid(widget))return XUI_ERROR_INVALID_STATE;
    return XUI_OK;
}
static int __xuiInputPrepareTextEdit(xui_widget widget,xui_input_data_t* data,int start,int oldEnd,int newEnd)
{
    int status=__xuiInputFullShapeClear(widget,data);if(status!=XUI_OK)return status;
    status=xuiInternalTextChunkCachePrepareEdit(widget->pContext,&data->tTextChunks,start,oldEnd,newEnd);
    if(status==XUI_OK && (!xuiInternalContextIsValid(widget->pContext) || !xuiInternalWidgetIsValid(widget))){
        xuiInternalTextChunkCacheCancelEdit(&data->tTextChunks);return XUI_ERROR_INVALID_STATE;
    }
    return status;
}

static void __xuiInputTextShapePatch(xui_widget pWidget, xui_input_data_t* pData,
	int iStart, int iOldEnd, int iNewEnd)
{
	int iRet;
	if ( pData == NULL ) return;
	__xuiInputFullShapeClear(pWidget,pData);
	pData->iTextVersion++;
	if ( pData->iTextVersion == 0 ) pData->iTextVersion = 1;
	if (pWidget==NULL || (!pData->tTextChunks.bValid && pData->tTextChunks.iPreparation!=2)) return;
	if ( pData->bMaybeBidi ) {
		(void)xuiInternalTextChunkCacheClearChecked(pWidget->pContext, &pData->tTextChunks);
		return;
	}
	iRet = xuiInternalTextChunkCachePatch(xuiWidgetGetContext(pWidget),
		&pData->tTextChunks, pData->sText, pData->iTextLength,
		iStart, iOldEnd, iNewEnd);
    if(iRet!=XUI_OK){
        xerror* first=xrtTakeError();xuiInternalContextCleanupOutcome(pWidget->pContext,
            xuiInternalTextChunkCacheClearChecked(pWidget->pContext,&pData->tTextChunks),&iRet,&first);xrtSetErrorTake(first);
    }
}

static int __xuiInputTextChunkEnsure(xui_widget pWidget, xui_input_data_t* pData,
	xui_font pFont)
{
	if ( pWidget == NULL || pData == NULL || pFont == NULL || pData->sText == NULL ||
	     pData->bPassword || pData->bImeComposing ) return XUI_ERROR_UNSUPPORTED;
	return xuiInternalTextChunkCacheEnsure(xuiWidgetGetContext(pWidget),
		&pData->tTextChunks, pFont, pData->sText, pData->iTextLength,
		pWidget->pContext->iDpiGeneration);
}

static void __xuiInputTextChanging(xui_widget pWidget, xui_input_data_t* pData,
	int iStart, int iLength, const char* sInsert, int iInsertLength)
{
	if ( pData->onTextChanging != NULL && pWidget->pEditOwner != NULL &&
	     (iLength != iInsertLength || (iLength > 0 && memcmp(pData->sText + iStart, sInsert, (size_t)iLength) != 0)) )
		pData->onTextChanging(pWidget->pEditOwner, pWidget, pData->bPassword ? NULL : pData->sText);
	if ( iLength == pData->iTextLength || !pData->bMaybeBidi )
		pData->bMaybeBidi = __xuiInputBidiCandidate(sInsert, iInsertLength);
	pData->bCaretTrailing = false;
}

static int __xuiInputImplAssignTextBytes(xui_widget pWidget,xui_input_data_t* pData,const char* sText,int iSize,int iLimit)
{
	int iRet;

	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( sText == NULL ) {
		sText = "";
		iSize = 0;
	} else if ( iSize < 0 ) {
		iRet = __xuiInputStringSize(sText, &iSize);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( iSize == INT_MAX ) return XUI_ERROR_BUFFER_TOO_SMALL;
	if ( (iLimit > 0) && (iSize > iLimit) ) {
		iSize = __xuiInputUtf8ClampBytes(sText, iLimit);
	}
    iRet=__xuiInputTextShapeDirty(pWidget,pData);if(iRet!=XUI_OK)return iRet;
	iRet = __xuiInputTextReserve(&pData->sText, &pData->iTextCapacity, iSize + 1);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	__xuiInputTextChanging(pWidget, pData, 0, pData->iTextLength, sText, iSize);
	__xuiInputTrackTextEdit(pData, 0, pData->iTextLength, sText, iSize);
	if ( iSize > 0 ) {
		memmove(pData->sText, sText, (size_t)iSize);
	}
	pData->sText[iSize] = '\0';
	pData->iTextLength = iSize;
	pData->iCursor = __xuiInputUtf8Clamp(pData->sText, iSize, pData->iCursor);
	pData->iAnchor = __xuiInputUtf8Clamp(pData->sText, iSize, pData->iAnchor);
	pData->iSelectStart = __xuiInputUtf8Clamp(pData->sText, iSize, pData->iSelectStart);
	pData->iSelectEnd = __xuiInputUtf8Clamp(pData->sText, iSize, pData->iSelectEnd);
	return XUI_OK;
}

static int __xuiInputBuildDisplayRange(xui_input_data_t* pData, int iStart, int iEnd, char** psText, int* pCapacity)
{
	int iLen;
	int iCount;
	int iNeed;
	int iRet;

	if ( (pData == NULL) || (pData->sText == NULL) || (psText == NULL) || (pCapacity == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iLen = pData->iTextLength;
	iStart = __xuiInputUtf8Clamp(pData->sText, iLen, iStart);
	iEnd = __xuiInputUtf8Clamp(pData->sText, iLen, iEnd);
	if ( iEnd < iStart ) {
		iEnd = iStart;
	}
	if ( pData->bPassword ) {
		iCount = __xuiInputUtf8CountRange(pData->sText, iStart, iEnd);
		iRet = __xuiInputTextReserve(psText, pCapacity, iCount + 1);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
		if ( iCount > 0 ) {
			memset(*psText, '*', (size_t)iCount);
		}
		(*psText)[iCount] = '\0';
		return XUI_OK;
	}
	iNeed = iEnd - iStart + 1;
	iRet = __xuiInputTextReserve(psText, pCapacity, iNeed);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	if ( iEnd > iStart ) {
		memcpy(*psText, pData->sText + iStart, (size_t)(iEnd - iStart));
	}
	(*psText)[iEnd - iStart] = '\0';
	return XUI_OK;
}

static const char* __xuiInputDisplayAll(xui_input_data_t* pData)
{
	int iLen;

	if ( pData == NULL || pData->sText == NULL ) {
		return "";
	}
	if ( !pData->bPassword ) {
		return pData->sText;
	}
	iLen = pData->iTextLength;
	if ( __xuiInputBuildDisplayRange(pData, 0, iLen, &pData->sDisplay, &pData->iDisplayCapacity) != XUI_OK ) {
		return "";
	}
	return pData->sDisplay;
}

static void __xuiInputImeReset(xui_input_data_t* pData)
{
	if ( pData == NULL ) return;
	pData->bImeComposing = 0;
	pData->bImeMaybeBidi = false;
	pData->iImeAnchorStart = 0;
	pData->iImeAnchorEnd = 0;
	pData->iImeCursor = 0;
	pData->iImeSelectionStart = 0;
	pData->iImeSelectionEnd = 0;
	pData->iImeAttribute = XUI_IME_ATTRIBUTE_NONE;
	if ( pData->sImeText != NULL ) pData->sImeText[0] = '\0';
	if ( pData->sImeDisplay != NULL ) pData->sImeDisplay[0] = '\0';
}

static const char* __xuiInputImeDisplay(xui_input_data_t* pData)
{
	int iTextLength;
	int iImeLength;
	int iNeed;
	int iRet;

	if ( pData == NULL || !pData->bImeComposing || pData->sText == NULL ) {
		return __xuiInputDisplayAll(pData);
	}
	iTextLength = pData->iTextLength;
	iImeLength = (pData->sImeText != NULL) ? (int)strlen(pData->sImeText) : 0;
	if ( pData->iImeAnchorStart < 0 ) pData->iImeAnchorStart = 0;
	if ( pData->iImeAnchorEnd < pData->iImeAnchorStart ) pData->iImeAnchorEnd = pData->iImeAnchorStart;
	if ( pData->iImeAnchorEnd > iTextLength ) pData->iImeAnchorEnd = iTextLength;
	iNeed = pData->iImeAnchorStart + iImeLength + (iTextLength - pData->iImeAnchorEnd) + 1;
	iRet = __xuiInputTextReserve(&pData->sImeDisplay, &pData->iImeDisplayCapacity, iNeed);
	if ( iRet != XUI_OK ) return __xuiInputDisplayAll(pData);
	if ( pData->iImeAnchorStart > 0 ) {
		memcpy(pData->sImeDisplay, pData->sText, (size_t)pData->iImeAnchorStart);
	}
	if ( iImeLength > 0 ) {
		memcpy(pData->sImeDisplay + pData->iImeAnchorStart, pData->sImeText, (size_t)iImeLength);
	}
	memcpy(pData->sImeDisplay + pData->iImeAnchorStart + iImeLength,
		pData->sText + pData->iImeAnchorEnd, (size_t)(iTextLength - pData->iImeAnchorEnd + 1));
	return pData->sImeDisplay;
}

static const char* __xuiInputDisplayPrefix(xui_input_data_t* pData, int iEnd)
{
	if ( pData == NULL || pData->sText == NULL ) {
		return "";
	}
	if ( __xuiInputBuildDisplayRange(pData, 0, iEnd, &pData->sScratch, &pData->iScratchCapacity) != XUI_OK ) {
		return "";
	}
	return pData->sScratch;
}

static xui_vec2_t __xuiInputMeasureText(xui_widget pWidget, xui_font pFont, const char* sText)
{
	xui_vec2_t tSize;
	xui_proxy pProxy;

	tSize.fX = 0.0f;
	tSize.fY = 18.0f;
	if ( (sText == NULL) || (sText[0] == '\0') ) {
		return tSize;
	}
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	if ( (pProxy != NULL) && (pProxy->textMeasure != NULL) && (pFont != NULL) &&
	     (pProxy->textMeasure(pProxy, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=sText, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT}, &tSize) == XUI_OK) &&
	     (tSize.fX >= 0.0f) && (tSize.fY >= 0.0f) ) {
		return tSize;
	}
	tSize.fX = (float)strlen(sText) * 7.0f;
	tSize.fY = 18.0f;
	return tSize;
}

static int __xuiInputTextShapeEnsure(xui_widget pWidget, xui_input_data_t* pData, xui_font pFont)
{
	xui_text_item_t tItem;
	double fAdvance;
	uint32_t iDpiGeneration;
	int i;
	int iRet;

	if ( pWidget == NULL || pData == NULL || pFont == NULL || pData->sText == NULL ||
	     pData->bPassword || pData->bImeComposing || pData->iTextLength <= 0 ) {
		return XUI_ERROR_UNSUPPORTED;
	}
	iDpiGeneration = pWidget->pContext->iDpiGeneration;
	if ( pData->bTextShapeValid && pData->pTextShapeFont == pFont &&
	     pData->iTextShapeVersion == pData->iTextVersion &&
	     pData->iTextShapeDpiGeneration == iDpiGeneration ) return XUI_OK;
    iRet=__xuiInputTextShapeClear(pWidget,pData);if(iRet!=XUI_OK)return iRet;
	memset(&tItem, 0, sizeof(tItem));
	tItem.iSize = sizeof(tItem);
	tItem.pFont = pFont;
	tItem.sText = pData->sText;
	tItem.iTextSize = pData->iTextLength;
	tItem.iFlags = XUI_TEXT_SHAPE_DEFAULT | XUI_TEXT_SHAPE_RETAIN_PAINT;
	iRet = xuiTextShape(xuiWidgetGetContext(pWidget), &tItem, &pData->tTextShape);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalTextShapeCaretFragments(pData->sText, pData->iTextLength, &pData->tTextShape);
	if ( iRet != XUI_OK ) {
		__xuiInputTextShapeClear(pWidget,pData);
		return iRet;
	}
	if ( pData->tTextShape.iClusterCount <= 0 ||
	     (size_t)pData->tTextShape.iClusterCount >= SIZE_MAX / sizeof(*pData->pTextShapeAdvances) ) {
		__xuiInputTextShapeClear(pWidget,pData);
		return XUI_ERROR_UNSUPPORTED;
	}
	pData->pTextShapeAdvances = (double*)xrtMalloc(
		((size_t)pData->tTextShape.iClusterCount + 1u) * sizeof(*pData->pTextShapeAdvances));
	if ( pData->pTextShapeAdvances == NULL ) {
		__xuiInputTextShapeClear(pWidget,pData);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	pData->pTextShapeAdvances[0] = 0.0;
	for ( i = 0; i < pData->tTextShape.iClusterCount; i++ ) {
		const xui_text_cluster_t* pCluster = &pData->tTextShape.pClusters[i];
		if ( !isfinite(pCluster->fAdvance) || pCluster->fAdvance < 0.0f || pCluster->iTextStart < 0 ||
		     pCluster->iTextEnd <= pCluster->iTextStart || pCluster->iTextEnd > pData->iTextLength ||
		     (i > 0 && pCluster->iTextStart != pData->tTextShape.pClusters[i - 1].iTextEnd) ) {
			__xuiInputTextShapeClear(pWidget,pData);
			return XUI_ERROR_INVALID_STATE;
		}
		fAdvance = pData->pTextShapeAdvances[i] + (double)pCluster->fAdvance;
		if ( fAdvance < pData->pTextShapeAdvances[i] ) {
			__xuiInputTextShapeClear(pWidget,pData);
			return XUI_ERROR_INVALID_STATE;
		}
		pData->pTextShapeAdvances[i + 1] = fAdvance;
	}
	pData->pTextShapeFont = pFont;
	pData->iTextShapeVersion = pData->iTextVersion;
	pData->iTextShapeDpiGeneration = iDpiGeneration;
	pData->bTextShapeValid = 1;
	return XUI_OK;
}

static int __xuiInputTextShapeAdvance(xui_widget pWidget, xui_input_data_t* pData,
	xui_font pFont, int iOffset, float* pAdvance)
{
	int iLo;
	int iHi;
	int iRet;
	if ( pAdvance == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*pAdvance = 0.0f;
	if ( __xuiInputTextChunkEnsure(pWidget, pData, pFont) == XUI_OK )
		return xuiInternalTextChunkCacheAdvance(&pData->tTextChunks, iOffset, pAdvance);
	iRet = __xuiInputTextShapeEnsure(pWidget, pData, pFont);
	if ( iRet != XUI_OK ) return iRet;
	if ( iOffset <= 0 ) return XUI_OK;
	if ( iOffset >= pData->iTextLength ) {
		*pAdvance = (float)pData->pTextShapeAdvances[pData->tTextShape.iClusterCount];
		return XUI_OK;
	}
	iLo = 0;
	iHi = pData->tTextShape.iClusterCount;
	while ( iLo < iHi ) {
		int iMid = iLo + (iHi - iLo) / 2;
		if ( pData->tTextShape.pClusters[iMid].iTextEnd <= iOffset ) iLo = iMid + 1;
		else iHi = iMid;
	}
	*pAdvance = (float)pData->pTextShapeAdvances[iLo];
	return XUI_OK;
}

static int __xuiInputTextShapeHitTest(xui_widget pWidget, xui_input_data_t* pData,
	xui_font pFont, float fAdvance, int bGlyph, int* pOffset)
{
	int iLo;
	int iHi;
	int iRet;
	if ( pOffset == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*pOffset = 0;
	if ( __xuiInputTextChunkEnsure(pWidget, pData, pFont) == XUI_OK )
		return xuiInternalTextChunkCacheHitTest(&pData->tTextChunks,
			fAdvance, bGlyph, pOffset);
	iRet = __xuiInputTextShapeEnsure(pWidget, pData, pFont);
	if ( iRet != XUI_OK ) return iRet;
	if ( fAdvance <= 0.0f ) return XUI_OK;
	if ( (double)fAdvance >= pData->pTextShapeAdvances[pData->tTextShape.iClusterCount] ) {
		*pOffset = pData->iTextLength;
		return XUI_OK;
	}
	iLo = 0;
	iHi = pData->tTextShape.iClusterCount;
	while ( iLo < iHi ) {
		int iMid = iLo + (iHi - iLo) / 2;
		if ( pData->pTextShapeAdvances[iMid + 1] <= (double)fAdvance ) iLo = iMid + 1;
		else iHi = iMid;
	}
	if ( iLo >= pData->tTextShape.iClusterCount ) {
		*pOffset = pData->iTextLength;
	} else {
		double fLeft = pData->pTextShapeAdvances[iLo];
		double fRight = pData->pTextShapeAdvances[iLo + 1];
		*pOffset = (bGlyph || (double)fAdvance < (fLeft + fRight) * 0.5) ?
			pData->tTextShape.pClusters[iLo].iTextStart : pData->tTextShape.pClusters[iLo].iTextEnd;
	}
	return XUI_OK;
}

static xui_vec2_t __xuiInputMeasureCurrent(xui_widget pWidget, xui_input_data_t* pData,
	xui_font pFont, const char* sDisplay)
{
	xui_vec2_t tSize;
	const xui_input_bidi_layout* bidi = __xuiInputBidiEnsure(pWidget, pData, pFont, sDisplay);
	if ( bidi ) return (xui_vec2_t){bidi->width, bidi->height};
	if ( __xuiInputTextChunkEnsure(pWidget, pData, pFont) == XUI_OK ) {
		tSize.fX = xuiInternalTextChunkCacheWidth(&pData->tTextChunks);
		tSize.fY = pData->tTextChunks.iChunkCount > 0 ?
			pData->tTextChunks.pChunks[0].tShape.fHeight : 0.0f;
		return tSize;
	}
	if ( !pData->bPassword && !pData->bImeComposing &&
	     __xuiInputTextShapeEnsure(pWidget, pData, pFont) == XUI_OK ) {
		tSize.fX = (float)pData->pTextShapeAdvances[pData->tTextShape.iClusterCount];
		tSize.fY = pData->tTextShape.fHeight;
		return tSize;
	}
	return __xuiInputMeasureText(pWidget, pFont, sDisplay);
}

static float __xuiInputMeasurePrefix(xui_widget pWidget, xui_input_data_t* pData, xui_font pFont, int iEnd)
{
	const char* sPrefix;
	xui_vec2_t tSize;
	float fAdvance;

	if ( __xuiInputTextShapeAdvance(pWidget, pData, pFont, iEnd, &fAdvance) == XUI_OK ) {
		return fAdvance;
	}

	sPrefix = __xuiInputDisplayPrefix(pData, iEnd);
	tSize = __xuiInputMeasureText(pWidget, pFont, sPrefix);
	return tSize.fX;
}

static float __xuiInputMeasureDisplayPrefix(xui_widget pWidget, xui_input_data_t* pData, xui_font pFont, const char* sText, int iEnd)
{
	xui_vec2_t tSize;
	int iLength;
	int iRet;

	if ( pData == NULL || sText == NULL || iEnd <= 0 ) return 0.0f;
	iLength = (int)strlen(sText);
	iEnd = __xuiInputUtf8Clamp(sText, iLength, iEnd);
	iRet = __xuiInputTextReserve(&pData->sScratch, &pData->iScratchCapacity, iEnd + 1);
	if ( iRet != XUI_OK ) return 0.0f;
	memcpy(pData->sScratch, sText, (size_t)iEnd);
	pData->sScratch[iEnd] = '\0';
	tSize = __xuiInputMeasureText(pWidget, pFont, pData->sScratch);
	return tSize.fX;
}

static float __xuiInputCurrentCaretX(xui_widget widget, xui_input_data_t* data,
	xui_font font, const char* display)
{
	int at = data->bImeComposing ? data->iImeAnchorStart + data->iImeCursor : data->iCursor;
	const xui_input_bidi_layout* bidi = __xuiInputBidiEnsure(widget, data, font, display);
	if ( bidi ) return (float)__xuiInputBidiCaretX(bidi, at, data->bImeComposing ? data->iImeCursor > 0 : data->bCaretTrailing);
	return data->bImeComposing ? __xuiInputMeasureDisplayPrefix(widget, data, font, display, at) :
		__xuiInputMeasurePrefix(widget, data, font, at);
}

static float __xuiInputAlignOffset(xui_input_data_t* pData, float fContentW, float fTextW)
{
	if ( (pData == NULL) || (fTextW >= fContentW) ) {
		return 0.0f;
	}
	if ( pData->iTextAlign == XUI_INPUT_ALIGN_CENTER ) {
		return (fContentW - fTextW) * 0.5f;
	}
	if ( pData->iTextAlign == XUI_INPUT_ALIGN_RIGHT ) {
		return fContentW - fTextW;
	}
	return 0.0f;
}

static float __xuiInputAbsFloat(float fValue)
{
	return (fValue < 0.0f) ? -fValue : fValue;
}

static int __xuiInputHasEffectiveFocus(xui_widget pWidget, xui_input_data_t* pData)
{
	xui_context pContext;
	xui_widget pFocus;

	if ( pWidget == NULL ) {
		return 0;
	}
	pContext = xuiWidgetGetContext(pWidget);
	pFocus = xuiGetFocusWidget(pContext);
	if ( pFocus == pWidget ) {
		return 1;
	}
	return (pData != NULL) && (pData->pMenu != NULL) && xuiMenuIsOpen(pData->pMenu);
}

static int __xuiInputDecorationIsVisible(xui_widget pWidget, xui_input_data_t* pData, xui_input_decoration pDecoration)
{
	int bFocused;
	int bNotEmpty;

	if ( (pWidget == NULL) || (pData == NULL) || (pDecoration == NULL) ||
	     (pDecoration->iKind == XUI_INPUT_DECORATION_NONE) ) {
		return 0;
	}
	bFocused = __xuiInputHasEffectiveFocus(pWidget, pData);
	bNotEmpty = (pData->sText != NULL) && (pData->sText[0] != '\0');
	switch ( pDecoration->iVisibleMode ) {
	case XUI_INPUT_DECORATION_VISIBLE_NOT_EMPTY:
		return bNotEmpty;
	case XUI_INPUT_DECORATION_VISIBLE_FOCUSED:
		return bFocused;
	case XUI_INPUT_DECORATION_VISIBLE_FOCUSED_NOT_EMPTY:
		return bFocused && bNotEmpty;
	case XUI_INPUT_DECORATION_VISIBLE_ALWAYS:
	default:
		return 1;
	}
}

static float __xuiInputDecorationWidth(xui_widget pWidget, xui_input_data_t* pData, xui_input_decoration pDecoration)
{
	xui_vec2_t tSize;

	if ( pDecoration == NULL ) {
		return 0.0f;
	}
	if ( pDecoration->fWidth > 0.0f ) {
		return pDecoration->fWidth;
	}
	if ( (pDecoration->iKind == XUI_INPUT_DECORATION_TEXT) &&
	     (pDecoration->sText != NULL) &&
	     (pDecoration->sText[0] != '\0') ) {
		tSize = __xuiInputMeasureText(pWidget, __xuiInputBaseFont(pWidget, pData), pDecoration->sText);
		return tSize.fX + pDecoration->fPadding * 2.0f;
	}
	return XUI_INPUT_DECORATION_DEFAULT_WIDTH;
}

static void __xuiInputDecorationClearRects(xui_input_decoration pDecoration)
{
	while ( pDecoration != NULL ) {
		pDecoration->tRect = (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
		pDecoration = pDecoration->pNext;
	}
}

static void __xuiInputDecorationLayout(xui_widget pWidget, xui_input_data_t* pData, float* pLeadingWidth, float* pTrailingWidth)
{
	xui_input_decoration pDecoration;
	xui_rect_t tWidget;
	float fX;
	float fRight;
	float fY;
	float fH;
	float fWidth;
	float fLeadingWidth;
	float fTrailingWidth;

	if ( pLeadingWidth != NULL ) *pLeadingWidth = 0.0f;
	if ( pTrailingWidth != NULL ) *pTrailingWidth = 0.0f;
	if ( (pWidget == NULL) || (pData == NULL) ) {
		return;
	}
	tWidget = xuiWidgetGetRect(pWidget);
	fY = XUI_INPUT_PADDING_TOP;
	fH = tWidget.fH - XUI_INPUT_PADDING_TOP - XUI_INPUT_PADDING_BOTTOM;
	if ( fH < 0.0f ) fH = 0.0f;
	fX = XUI_INPUT_PADDING_LEFT;
	fLeadingWidth = 0.0f;
	__xuiInputDecorationClearRects(pData->pLeadingDecoration);
	for ( pDecoration = pData->pLeadingDecoration; pDecoration != NULL; pDecoration = pDecoration->pNext ) {
		if ( !__xuiInputDecorationIsVisible(pWidget, pData, pDecoration) ) {
			continue;
		}
		fWidth = __xuiInputDecorationWidth(pWidget, pData, pDecoration);
		if ( fWidth < 0.0f ) fWidth = 0.0f;
		pDecoration->tRect = (xui_rect_t){fX, fY, fWidth, fH};
		fX += fWidth;
		fLeadingWidth += fWidth;
	}

	fRight = tWidget.fW - XUI_INPUT_PADDING_RIGHT;
	fTrailingWidth = 0.0f;
	__xuiInputDecorationClearRects(pData->pTrailingDecoration);
	for ( pDecoration = pData->pTrailingDecoration; pDecoration != NULL; pDecoration = pDecoration->pNext ) {
		if ( !__xuiInputDecorationIsVisible(pWidget, pData, pDecoration) ) {
			continue;
		}
		fWidth = __xuiInputDecorationWidth(pWidget, pData, pDecoration);
		if ( fWidth < 0.0f ) fWidth = 0.0f;
		fRight -= fWidth;
		pDecoration->tRect = (xui_rect_t){fRight, fY, fWidth, fH};
		fTrailingWidth += fWidth;
	}
	if ( pLeadingWidth != NULL ) *pLeadingWidth = fLeadingWidth;
	if ( pTrailingWidth != NULL ) *pTrailingWidth = fTrailingWidth;
}

static int __xuiInputDecorationSyncPadding(xui_widget pWidget, xui_input_data_t* pData)
{
	xui_thickness_t tPadding;
	xui_thickness_t tOld;
	float fLeadingWidth;
	float fTrailingWidth;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiInputDecorationLayout(pWidget, pData, &fLeadingWidth, &fTrailingWidth);
	pData->fLeadingDecorationWidth = fLeadingWidth;
	pData->fTrailingDecorationWidth = fTrailingWidth;
	tPadding = (xui_thickness_t){
		XUI_INPUT_PADDING_LEFT + fLeadingWidth,
		XUI_INPUT_PADDING_TOP,
		XUI_INPUT_PADDING_RIGHT + fTrailingWidth,
		XUI_INPUT_PADDING_BOTTOM
	};
	tOld = xuiWidgetGetPadding(pWidget);
	if ( (__xuiInputAbsFloat(tOld.fLeft - tPadding.fLeft) < 0.01f) &&
	     (__xuiInputAbsFloat(tOld.fTop - tPadding.fTop) < 0.01f) &&
	     (__xuiInputAbsFloat(tOld.fRight - tPadding.fRight) < 0.01f) &&
	     (__xuiInputAbsFloat(tOld.fBottom - tPadding.fBottom) < 0.01f) ) {
		return XUI_OK;
	}
	return xuiWidgetSetPadding(pWidget, tPadding);
}

static float __xuiInputClampTextScroll(float fScroll, float fTextWidth, float fViewportWidth)
{
	if ( fViewportWidth <= 1.0f || fTextWidth <= fViewportWidth ) return 0.0f;
	return fminf(fmaxf(fScroll, 0.0f), fTextWidth - fViewportWidth + 4.0f);
}

static void __xuiInputUpdateTextScroll(xui_widget pWidget, xui_input_data_t* pData, int bFollowCaret)
{
	xui_input_data_t tResolved;
	xui_rect_t tContent;
	xui_vec2_t tDisplaySize;
	float fCursorX;
	const char* sDisplay;

	if ( (pWidget == NULL) || (pData == NULL) || (pData->sText == NULL) ) {
		return;
	}
	if ( bFollowCaret || pData->bImeComposing ) pData->bAccessibleScroll = false;
	(void)__xuiInputDecorationSyncPadding(pWidget, pData);
	__xuiInputResolve(pWidget, pData, &tResolved);
	tContent = xuiWidgetGetContentRect(pWidget);
	if ( tContent.fW <= 1.0f ) {
		pData->fScrollX = 0.0f;
		return;
	}
	sDisplay = __xuiInputDisplayAll(pData);
	if ( pData->bImeComposing ) sDisplay = __xuiInputImeDisplay(pData);
	tDisplaySize = __xuiInputMeasureCurrent(pWidget, pData, tResolved.pFont, sDisplay);
	if ( tDisplaySize.fX <= tContent.fW ) {
		pData->fScrollX = 0.0f;
		return;
	}
	if ( pData->bAccessibleScroll ) {
		pData->fScrollX = __xuiInputClampTextScroll(pData->fScrollX, tDisplaySize.fX, tContent.fW);
		return;
	}
	fCursorX = __xuiInputCurrentCaretX(pWidget, pData, tResolved.pFont, sDisplay);
	if ( fCursorX - pData->fScrollX < 2.0f ) {
		pData->fScrollX = fCursorX - 2.0f;
	}
	if ( fCursorX - pData->fScrollX > tContent.fW - 2.0f ) {
		pData->fScrollX = fCursorX - tContent.fW + 2.0f;
	}
	pData->fScrollX = __xuiInputClampTextScroll(pData->fScrollX, tDisplaySize.fX, tContent.fW);
}

static xui_rect_t __xuiInputCalculateCursorRect(xui_widget pWidget, xui_input_data_t* pData)
{
	xui_input_data_t tResolved;
	xui_rect_t tContent;
	xui_vec2_t tDisplaySize;
	const char* sDisplay;
	float fOffset;
	float fCursorX;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	}
	__xuiInputUpdateTextScroll(pWidget, pData, 0);
	__xuiInputResolve(pWidget, pData, &tResolved);
	tContent = xuiWidgetGetContentRect(pWidget);
	sDisplay = __xuiInputDisplayAll(pData);
	if ( pData->bImeComposing ) sDisplay = __xuiInputImeDisplay(pData);
	tDisplaySize = __xuiInputMeasureCurrent(pWidget, pData, tResolved.pFont, sDisplay);
	fOffset = (tDisplaySize.fX <= tContent.fW && pData->fScrollX <= 0.0f) ? __xuiInputAlignOffset(pData, tContent.fW, tDisplaySize.fX) : 0.0f;
	fCursorX = tContent.fX + fOffset + __xuiInputCurrentCaretX(pWidget, pData, tResolved.pFont, sDisplay) - pData->fScrollX;
	if ( pData->bAccessibleScroll && (fCursorX < tContent.fX || fCursorX >= tContent.fX + tContent.fW) )
		return (xui_rect_t){0};
	if ( fCursorX < tContent.fX ) fCursorX = tContent.fX;
	if ( fCursorX > tContent.fX + tContent.fW ) fCursorX = tContent.fX + tContent.fW;
	return xuiInternalRectFromFloatNearest(fCursorX, tContent.fY + 4.0f, 1.0f,
		(tContent.fH > 8.0f) ? tContent.fH - 8.0f : tContent.fH);
}

static int __xuiInputInvalidateText(xui_widget pWidget)
{
	xui_input_data_t* pData;

	pData = __xuiInputGetData(pWidget);
	if ( pData != NULL ) {
		(void)__xuiInputDecorationSyncPadding(pWidget, pData);
	}
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiInputInvalidatePaint(xui_widget pWidget)
{
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiInputInvalidateCommittedEdit(xui_widget pWidget, xui_input_data_t* pData)
{
	xui_context context = pWidget->pContext;
	int result = __xuiInputInvalidateText(pWidget);
	if ( result != XUI_OK ) return result;
	if ( !__xuiInputAlive(context, pWidget, pData) ) return XUI_ERROR_INVALID_STATE;
	if ( xuiGetFocusWidget(context) == pWidget ) (void)xuiInternalInputRefreshIme(context);
	return __xuiInputAlive(context, pWidget, pData) ? XUI_OK : XUI_ERROR_INVALID_STATE;
}

static void __xuiInputSyncImeMode(xui_widget pWidget, xui_input_data_t* pData)
{
	if ( (pWidget == NULL) || (pData == NULL) ) {
		return;
	}
	(void)xuiWidgetSetImeMode(pWidget, (pData->bPassword || pData->bReadonly) ? XUI_IME_DISABLED : XUI_IME_AUTO);
}

static int __xuiInputSyncCursor(xui_widget pWidget, xui_input_data_t* pData)
{
	xui_context pContext;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiInputUpdateTextScroll(pWidget, pData, 1);
	pContext = xuiWidgetGetContext(pWidget);
	if ( (pContext != NULL) && (xuiGetFocusWidget(pContext) == pWidget) ) {
		(void)xuiInternalInputSyncIme(pContext);
	}
	return __xuiInputInvalidatePaint(pWidget);
}

static void __xuiInputNotifyChange(xui_widget pWidget, xui_input_data_t* pData)
{
	xui_context pContext;
	xui_input_change_proc onChange;

	if ( pData == NULL ) {
		return;
	}
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	pData->iChangeCount++;
	onChange = pData->onChange;
	if ( onChange != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onChange, xui_input_change_proc, pData->pChangeUser, pWidget, (pData->sText != NULL) ? pData->sText : "");
	}
	if ( !__xuiInputAlive(pContext, pWidget, pData) ) return;
	(void)xuiInternalEditEmit(pWidget, XUI_EDIT_EVENT_TEXT_CHANGED,
		(pData->sText != NULL) ? pData->sText : "", pData->iSelectStart,
		pData->iSelectEnd, 0, 0, !pData->bError);
}

static void __xuiInputHistoryFree(xui_input_history_t* pState)
{
	if ( pState == NULL ) return;
	xrtFree(pState->sRemoved);
	xrtFree(pState->sInserted);
	memset(pState, 0, sizeof(*pState));
}

static int __xuiInputHistoryCopy(char** psCopy, int* pCapacity,
	const char* sText, int iLength)
{
	int iRet;
	if ( psCopy == NULL || pCapacity == NULL || iLength < 0 ||
	     (iLength > 0 && sText == NULL) )
		return XUI_ERROR_INVALID_ARGUMENT;
	*psCopy = NULL;
	*pCapacity = 0;
	if ( iLength == 0 ) return XUI_OK;
	iRet = __xuiInputTextReserve(psCopy, pCapacity, iLength);
	if ( iRet != XUI_OK ) return iRet;
	memcpy(*psCopy, sText, (size_t)iLength);
	return XUI_OK;
}

static int __xuiInputHistoryBegin(xui_input_data_t* pData,
	xui_input_history_t* pState, int iStart, int iEnd,
	const char* sInserted, int iInsertedLength)
{
	int iRet;
	if ( pData == NULL || pState == NULL || pData->sText == NULL ||
	     iStart < 0 || iEnd < iStart || iEnd > pData->iTextLength ||
	     iInsertedLength < 0 || (iInsertedLength > 0 && sInserted == NULL) )
		return XUI_ERROR_INVALID_ARGUMENT;
	memset(pState, 0, sizeof(*pState));
	pState->iStart = iStart;
	pState->iRemovedLength = iEnd - iStart;
	pState->iInsertedLength = iInsertedLength;
	pState->iBeforeCursor = pData->iCursor;
	pState->iBeforeSelectStart = pData->iSelectStart;
	pState->iBeforeSelectEnd = pData->iSelectEnd;
	pState->fBeforeScrollX = pData->fScrollX;
	pState->bBeforeCaretTrailing = pData->bCaretTrailing;
	iRet = __xuiInputHistoryCopy(&pState->sRemoved, &pState->iRemovedCapacity,
		pData->sText + iStart, pState->iRemovedLength);
	if ( iRet == XUI_OK ) iRet = __xuiInputHistoryCopy(&pState->sInserted,
		&pState->iInsertedCapacity,
		sInserted, iInsertedLength);
	if ( iRet != XUI_OK ) __xuiInputHistoryFree(pState);
	return iRet;
}

static void __xuiInputHistoryFinish(xui_input_data_t* pData,
	xui_input_history_t* pState)
{
	if ( pData == NULL || pState == NULL ) return;
	pState->iAfterCursor = pData->iCursor;
	pState->iAfterSelectStart = pData->iSelectStart;
	pState->iAfterSelectEnd = pData->iSelectEnd;
	pState->fAfterScrollX = pData->fScrollX;
	pState->bAfterCaretTrailing = pData->bCaretTrailing;
}

static void __xuiInputHistoryClear(xui_input_data_t* pData)
{
	if ( pData == NULL ) return;
	__xuiInputHistoryFree(&pData->tUndo);
	__xuiInputHistoryFree(&pData->tRedo);
	pData->bCanUndo = 0;
	pData->bCanRedo = 0;
	pData->bUndoInsertGroup = 0;
	pData->iUndoInsertEnd = 0;
}

static void __xuiInputHistoryCommit(xui_input_data_t* pData,
	xui_input_history_t* pState)
{
	if ( pData == NULL || pState == NULL ) return;
	__xuiInputHistoryFree(&pData->tUndo);
	pData->tUndo = *pState;
	memset(pState, 0, sizeof(*pState));
	__xuiInputHistoryFree(&pData->tRedo);
	pData->bCanUndo = 1;
	pData->bCanRedo = 0;
}

static int __xuiInputHistoryCoalesceInsert(xui_input_data_t* pData,
	const char* sText, int iTextSize)
{
	int iNewLength;
	int iRet;
	if ( pData == NULL || sText == NULL || iTextSize <= 0 || !pData->bCanUndo )
		return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->tUndo.iRemovedLength != 0 || pData->tUndo.iStart < 0 ||
	     pData->tUndo.iInsertedLength < 0 || pData->iUndoInsertEnd < 0 ||
	     (size_t)pData->tUndo.iStart + (size_t)pData->tUndo.iInsertedLength !=
		(size_t)pData->iUndoInsertEnd )
		return XUI_ERROR_INVALID_STATE;
	if ( pData->tUndo.iInsertedLength > INT_MAX - iTextSize )
		return XUI_ERROR_BUFFER_TOO_SMALL;
	iNewLength = pData->tUndo.iInsertedLength + iTextSize;
	iRet = __xuiInputTextReserve(&pData->tUndo.sInserted,
		&pData->tUndo.iInsertedCapacity, iNewLength);
	if ( iRet != XUI_OK ) return iRet;
	memcpy(pData->tUndo.sInserted + pData->tUndo.iInsertedLength,
		sText, (size_t)iTextSize);
	pData->tUndo.iInsertedLength = iNewLength;
	return XUI_OK;
}

static int __xuiInputImplSetTextInternal(xui_widget pWidget, xui_input_data_t* pData, const char* sText, int bNotify, int bUndo)
{
	xui_input_history_t tHistory;
	const char* sNewText;
	int iNewLength;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	sNewText = (sText != NULL) ? sText : "";
	iRet = __xuiInputStringSize(sNewText, &iNewLength);
	if ( iRet != XUI_OK ) return iRet;
	if ( pData->iMaxLength > 0 && iNewLength > pData->iMaxLength )
		iNewLength = __xuiInputUtf8ClampBytes(sNewText, pData->iMaxLength);
	memset(&tHistory, 0, sizeof(tHistory));
	if ( bUndo ) {
		iRet = __xuiInputHistoryBegin(pData, &tHistory, 0,
			pData->iTextLength, sNewText, iNewLength);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
	}
	iRet = __xuiInputImplAssignTextBytes(pWidget,pData,sNewText,iNewLength,pData->iMaxLength);
	if ( iRet != XUI_OK ) {
		__xuiInputHistoryFree(&tHistory);
		return iRet;
	}
	pData->iCursor = pData->iTextLength;
	(void)__xuiInputClearSelectionData(pData);
	__xuiInputImeReset(pData);
	__xuiInputUpdateTextScroll(pWidget, pData, 1);
	if ( bUndo ) {
		__xuiInputHistoryFinish(pData, &tHistory);
		__xuiInputHistoryCommit(pData, &tHistory);
	} else {
		__xuiInputHistoryClear(pData);
	}
	pData->bUndoInsertGroup = 0;
	pData->iUndoInsertEnd = 0;
	if ( !bNotify ) {
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	}
	iRet = __xuiInputInvalidateText(pWidget);
	if ( iRet != XUI_OK ) return iRet;
	if ( bNotify ) __xuiInputNotifyChange(pWidget, pData);
	return XUI_OK;
}

static void __xuiInputDecorationClickInvalidated(void* pUser)
{
	*(xui_input_decoration*)pUser = NULL;
}

static int __xuiInputDecorationClick(xui_widget pWidget, xui_input_data_t* pData, xui_input_decoration pDecoration)
{
	xui_context pContext;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || (pDecoration == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pContext = xuiWidgetGetContext(pWidget);
	iRet = XUI_OK;
	if ( pDecoration->iKind == XUI_INPUT_DECORATION_CLEAR ) {
		xui_lifetime_link_t tWatch = {0};
		iRet = xuiInternalLifetimeWatch(&pDecoration->pLifetimeLinks, &tWatch,
			__xuiInputDecorationClickInvalidated, &pDecoration);
		if ( iRet != XUI_OK ) return iRet;
		iRet = __xuiInputSetTextInternal(pWidget, pData, "", 1, 1);
		xuiLifetimeUnwatch(&tWatch);
	}
	if ( iRet != XUI_OK || !__xuiInputAlive(pContext, pWidget, pData) ||
	     pDecoration == NULL ) return iRet;
	if ( pDecoration->onClick != NULL ) {
		xui_callback_record_t* pOwner = pDecoration->pCallbackOwner;
		if ( pDecoration->iActiveCalls == UINT_MAX ) return XUI_ERROR_LIMIT_EXCEEDED;
		iRet = xuiInternalCallbackRecordRetain(pOwner);
		if ( iRet != XUI_OK ) {
			xuiInternalContextRecordFailure(pContext, iRet);
			return iRet;
		}
		++pDecoration->iActiveCalls;
		pDecoration->onClick(pWidget, pDecoration, pDecoration->pUser);
		if ( --pDecoration->iActiveCalls == 0 && pDecoration->pWidget == NULL ) xrtFree(pDecoration);
		xerror* pFirst = xrtTakeError();
		if ( pFirst != NULL ) iRet = XUI_ERROR_CALLBACK_FAILED;
		int iReleased = xuiInternalCallbackRecordRelease(pContext, pOwner, iRet, pFirst);
		xuiInternalContextCleanupOutcome(pContext, iReleased, &iRet, &pFirst);
		xrtSetErrorTake(pFirst);
	}
	return iRet;
}

static int __xuiInputImplDeleteRange(xui_widget pWidget, xui_input_data_t* pData, int iStart, int iEnd, int bNotify, int bUndo)
{
	xui_input_history_t tHistory;
	int iLen;
	int iMove;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || (pData->sText == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iLen = pData->iTextLength;
	iStart = __xuiInputUtf8Clamp(pData->sText, iLen, iStart);
	iEnd = __xuiInputUtf8Clamp(pData->sText, iLen, iEnd);
	if ( iStart > iEnd ) {
		int iTmp = iStart;
		iStart = iEnd;
		iEnd = iTmp;
	}
	if ( iStart == iEnd ) {
		return XUI_OK;
	}
    iRet=__xuiInputPrepareTextEdit(pWidget,pData,iStart,iEnd,iStart);if(iRet!=XUI_OK)return iRet;
	memset(&tHistory, 0, sizeof(tHistory));
	if ( bUndo ) {
		iRet = __xuiInputHistoryBegin(pData, &tHistory, iStart, iEnd, NULL, 0);
        if(iRet!=XUI_OK){xuiInternalTextChunkCacheCancelEdit(&pData->tTextChunks);return iRet;}
	}
	__xuiInputTextChanging(pWidget, pData, iStart, iEnd - iStart, NULL, 0);
	__xuiInputTrackTextEdit(pData, iStart, iEnd - iStart, NULL, 0);
	iMove = iLen - iEnd + 1;
	memmove(pData->sText + iStart, pData->sText + iEnd, (size_t)iMove);
	pData->iTextLength = iLen - (iEnd - iStart);
	__xuiInputTextShapePatch(pWidget, pData, iStart, iEnd, iStart);
	pData->iCursor = iStart;
	(void)__xuiInputClearSelectionData(pData);
	__xuiInputUpdateTextScroll(pWidget, pData, 1);
	if ( bUndo ) {
		__xuiInputHistoryFinish(pData, &tHistory);
		__xuiInputHistoryCommit(pData, &tHistory);
	}
	pData->bUndoInsertGroup = 0;
	pData->iUndoInsertEnd = 0;
	iRet = __xuiInputInvalidateText(pWidget);
	if ( iRet != XUI_OK ) return iRet;
	if ( bNotify ) __xuiInputNotifyChange(pWidget, pData);
	return XUI_OK;
}

static int __xuiInputImplInsertText(xui_widget pWidget, xui_input_data_t* pData, const char* sInsert, int iInsertSize)
{
	xui_input_history_t tHistory;
	xui_input_history_t* pGroupedHistory;
	int iStart;
	int iEnd;
	int iLen;
	int iSelected;
	int iAllowed;
	int iNewLen;
	int bGroupable;
	int bReuseUndo;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || (sInsert == NULL) || pData->bReadonly ) {
		return XUI_OK;
	}
	if ( iInsertSize < 0 ) {
		iRet = __xuiInputStringSize(sInsert, &iInsertSize);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( iInsertSize <= 0 ) {
		return XUI_OK;
	}
	__xuiInputSelectionRange(pData, &iStart, &iEnd);
	iLen = pData->iTextLength;
	iSelected = iEnd - iStart;
	if ( pData->iMaxLength > 0 ) {
		iAllowed = pData->iMaxLength - (iLen - iSelected);
		if ( iAllowed <= 0 ) {
			return XUI_OK;
		}
		if ( iInsertSize > iAllowed ) {
			iInsertSize = __xuiInputUtf8ClampBytes(sInsert, iAllowed);
		}
		if ( iInsertSize <= 0 ) {
			return XUI_OK;
		}
	}
	if ( iInsertSize > INT_MAX - 1 - (iLen - iSelected) )
		return XUI_ERROR_BUFFER_TOO_SMALL;
	iNewLen = iLen - iSelected + iInsertSize;
	iRet = __xuiInputTextReserve(&pData->sText, &pData->iTextCapacity, iNewLen + 1);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
    iRet=__xuiInputPrepareTextEdit(pWidget,pData,iStart,iEnd,iStart+iInsertSize);if(iRet!=XUI_OK)return iRet;
	bGroupable = iSelected == 0 &&
		xuiInternalTextGraphemeNext(sInsert, iInsertSize, 0) == iInsertSize;
	bReuseUndo = bGroupable && pData->bUndoInsertGroup &&
		pData->iUndoInsertEnd == iStart;
	memset(&tHistory, 0, sizeof(tHistory));
	pGroupedHistory = NULL;
	if ( bReuseUndo ) {
		iRet = __xuiInputHistoryCoalesceInsert(pData, sInsert, iInsertSize);
		if(iRet!=XUI_OK){xuiInternalTextChunkCacheCancelEdit(&pData->tTextChunks);return iRet;}
		pGroupedHistory = &pData->tUndo;
	} else {
		iRet = __xuiInputHistoryBegin(pData, &tHistory, iStart, iEnd,
			sInsert, iInsertSize);
		if(iRet!=XUI_OK){xuiInternalTextChunkCacheCancelEdit(&pData->tTextChunks);return iRet;}
	}
	__xuiInputTextChanging(pWidget, pData, iStart, iSelected, sInsert, iInsertSize);
	__xuiInputTrackTextEdit(pData, iStart, iSelected, sInsert, iInsertSize);
	memmove(pData->sText + iStart + iInsertSize, pData->sText + iEnd, (size_t)(iLen - iEnd + 1));
	memcpy(pData->sText + iStart, sInsert, (size_t)iInsertSize);
	pData->iTextLength = iNewLen;
	__xuiInputTextShapePatch(pWidget, pData, iStart, iEnd, iStart + iInsertSize);
	pData->iCursor = iStart + iInsertSize;
	(void)__xuiInputClearSelectionData(pData);
	/* The new caret belongs to the last inserted grapheme, not the following run. */
	pData->bCaretTrailing = pData->bMaybeBidi;
	__xuiInputUpdateTextScroll(pWidget, pData, 1);
	pData->bUndoInsertGroup = bGroupable;
	pData->iUndoInsertEnd = bGroupable ? pData->iCursor : 0;
	if ( pGroupedHistory != NULL ) {
		__xuiInputHistoryFinish(pData, pGroupedHistory);
	} else {
		__xuiInputHistoryFinish(pData, &tHistory);
		__xuiInputHistoryCommit(pData, &tHistory);
	}
	iRet = __xuiInputInvalidateCommittedEdit(pWidget, pData);
	if(iRet!=XUI_OK){xuiInternalTextChunkCacheCancelEdit(&pData->tTextChunks);return iRet;}
	__xuiInputNotifyChange(pWidget, pData);
	return XUI_OK;
}

static int __xuiInputImplMoveSelectionToCursor(xui_widget pWidget, xui_input_data_t* pData, int iTarget)
{
	xui_input_history_t tHistory;
	char* sHistoryInserted;
	int iHistoryStart;
	int iHistoryEnd;
	int iHistorySize;
	int iStart;
	int iEnd;
	int iLen;
	int iSelected;
	int iMove;
	int iNewStart;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || (pData->sText == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->bReadonly || pData->bPassword ) {
		return XUI_OK;
	}
	__xuiInputSelectionRange(pData, &iStart, &iEnd);
	if ( iEnd <= iStart ) {
		return XUI_OK;
	}
	iLen = pData->iTextLength;
	iTarget = __xuiInputUtf8Clamp(pData->sText, iLen, iTarget);
	if ( (iTarget >= iStart) && (iTarget <= iEnd) ) {
		return XUI_OK;
	}
    iRet=__xuiInputTextShapeDirty(pWidget,pData);if(iRet!=XUI_OK)return iRet;
	iSelected = iEnd - iStart;
	iRet = __xuiInputTextReserve(&pData->sScratch, &pData->iScratchCapacity, iSelected + 1);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	memcpy(pData->sScratch, pData->sText + iStart, (size_t)iSelected);
	pData->sScratch[iSelected] = '\0';
	if ( iTarget < iStart ) {
		iHistoryStart = iTarget;
		iHistoryEnd = iEnd;
	} else {
		iHistoryStart = iStart;
		iHistoryEnd = iTarget;
	}
	iHistorySize = iHistoryEnd - iHistoryStart;
	sHistoryInserted = (char*)xrtMalloc((size_t)iHistorySize);
	if ( sHistoryInserted == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	if ( iTarget < iStart ) {
		memcpy(sHistoryInserted, pData->sText + iStart, (size_t)iSelected);
		memcpy(sHistoryInserted + iSelected, pData->sText + iTarget,
			(size_t)(iStart - iTarget));
	} else {
		memcpy(sHistoryInserted, pData->sText + iEnd, (size_t)(iTarget - iEnd));
		memcpy(sHistoryInserted + (iTarget - iEnd), pData->sText + iStart,
			(size_t)iSelected);
	}
	iRet = __xuiInputHistoryBegin(pData, &tHistory, iHistoryStart,
		iHistoryEnd, sHistoryInserted, iHistorySize);
	if ( iRet == XUI_OK )
		__xuiInputTextChanging(pWidget, pData, iHistoryStart, iHistorySize, sHistoryInserted, iHistorySize);
	xrtFree(sHistoryInserted);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	iNewStart = (iTarget > iEnd) ? (iTarget - iSelected) : iTarget;
	tHistory.iMoveStart = iStart;
	tHistory.iMoveLength = iSelected;
	tHistory.iMoveDestination = iNewStart;
	__xuiInputTrackTextMove(pData, iStart, iSelected, iNewStart);
	iMove = iLen - iEnd + 1;
	memmove(pData->sText + iStart, pData->sText + iEnd, (size_t)iMove);
	memmove(pData->sText + iNewStart + iSelected, pData->sText + iNewStart, (size_t)(iLen - iSelected - iNewStart + 1));
	memcpy(pData->sText + iNewStart, pData->sScratch, (size_t)iSelected);
	(void)__xuiInputSetSelectionData(pData, iNewStart, iNewStart + iSelected);
	__xuiInputUpdateTextScroll(pWidget, pData, 1);
	__xuiInputHistoryFinish(pData, &tHistory);
	__xuiInputHistoryCommit(pData, &tHistory);
	pData->bUndoInsertGroup = 0;
	pData->iUndoInsertEnd = 0;
	iRet = __xuiInputInvalidateText(pWidget);
	if ( iRet != XUI_OK ) return iRet;
	__xuiInputNotifyChange(pWidget, pData);
	return XUI_OK;
}

static int __xuiInputCopySelection(xui_widget pWidget, xui_input_data_t* pData)
{
	xui_proxy pProxy;
	int iStart;
	int iEnd;
	int iLen;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || pData->bPassword || !__xuiInputHasSelectionData(pData) ) {
		return XUI_OK;
	}
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	if ( (pProxy == NULL) || (pProxy->clipboardSetText == NULL) ) {
		return XUI_OK;
	}
	__xuiInputSelectionRange(pData, &iStart, &iEnd);
	iLen = iEnd - iStart;
	iRet = __xuiInputTextReserve(&pData->sScratch, &pData->iScratchCapacity, iLen + 1);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	memcpy(pData->sScratch, pData->sText + iStart, (size_t)iLen);
	pData->sScratch[iLen] = '\0';
	return pProxy->clipboardSetText(pProxy, pData->sScratch);
}

static int __xuiInputPasteClipboard(xui_widget pWidget, xui_input_data_t* pData)
{
	char* sText;
	int iLen;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || pData->bReadonly ) {
		return XUI_OK;
	}
	sText = NULL;
	iRet = xuiInternalClipboardReadText(xuiWidgetGetContext(pWidget), &sText, &iLen);
	if ( iRet == XUI_ERROR_UNSUPPORTED ) return XUI_OK;
	if ( iRet != XUI_OK ) return iRet;
	for ( iLen = 0; sText[iLen] != '\0'; iLen++ ) {
		if ( (sText[iLen] == '\r') || (sText[iLen] == '\n') ) {
			sText[iLen] = '\0';
			break;
		}
	}
	iRet = __xuiInputInsertText(pWidget, pData, sText, iLen);
	xrtFree(sText);
	return iRet;
}

static int __xuiInputMoveCursorWithAffinity(xui_widget pWidget, xui_input_data_t* pData,
	int iNewCursor, int bExtend, bool trailing)
{
	int iLen;
	int iAnchor;
	int iOldStart;
	int iOldEnd;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || (pData->sText == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iLen = pData->iTextLength;
	iOldStart = pData->iSelectStart;
	iOldEnd = pData->iSelectEnd;
	pData->bUndoInsertGroup = 0;
	pData->iUndoInsertEnd = 0;
	iNewCursor = __xuiInputUtf8Clamp(pData->sText, iLen, iNewCursor);
	pData->bCaretTrailing = trailing;
	if ( bExtend ) {
		iAnchor = __xuiInputHasSelectionData(pData) ? pData->iAnchor : pData->iCursor;
		pData->iAnchor = iAnchor;
		pData->iCursor = iNewCursor;
		pData->iSelectStart = iAnchor;
		pData->iSelectEnd = iNewCursor;
	} else {
		pData->iCursor = iNewCursor;
		(void)__xuiInputClearSelectionData(pData);
	}
	iRet = __xuiInputSyncCursor(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	if ( pData->iSelectStart != iOldStart || pData->iSelectEnd != iOldEnd ) {
		(void)xuiInternalEditEmit(pWidget, XUI_EDIT_EVENT_SELECTION_CHANGED,
			pData->sText, pData->iSelectStart, pData->iSelectEnd, 0, 0, !pData->bError);
	}
	return XUI_OK;
}

static int __xuiInputMoveCursor(xui_widget pWidget, xui_input_data_t* pData, int iNewCursor, int bExtend)
{
	return __xuiInputMoveCursorWithAffinity(pWidget, pData, iNewCursor, bExtend, false);
}

static bool __xuiInputBidiArrow(xui_widget widget, xui_input_data_t* data,
	bool right, bool extend, int* result)
{
	if ( !data->bMaybeBidi || data->bPassword || data->bImeComposing ) return false;
	xui_input_data_t resolved;
	__xuiInputResolve(widget, data, &resolved);
	const xui_input_bidi_layout* bidi = __xuiInputBidiEnsure(widget, data, resolved.pFont, data->sText);
	if ( !bidi ) return false;
	int at = -1;
	bool trailing = data->bCaretTrailing;
	if ( !extend && __xuiInputHasSelectionData(data) ) {
		int a, b, next = 0;
		double left, edge;
		__xuiInputSelectionRange(data, &a, &b);
		if ( __xuiInputBidiNextSpan(bidi, a, b, &next, &left, &edge) ) {
			if ( right ) {
				double x, y;
				while ( __xuiInputBidiNextSpan(bidi, a, b, &next, &x, &y) ) { left = x; edge = y; }
			}
			at = __xuiInputBidiHit(bidi, right ? nextafter(edge, left) : left, &trailing);
		}
		if ( at < 0 ) at = right ? b : a;
	} else at = __xuiInputBidiStep(bidi, data->iCursor, right, &trailing);
	*result = at < 0 ? XUI_OK : __xuiInputMoveCursorWithAffinity(widget, data, at, extend, trailing);
	return true;
}

static int __xuiInputEditSetText(xui_widget pWidget, const char* sText)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	if ( pData == NULL || sText == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiInputSetTextInternal(pWidget, pData, sText, 1, 0);
}

static int __xuiInputCursorFromPoint(xui_widget pWidget, xui_input_data_t* pData, float fX, bool* trailing)
{
	xui_input_data_t tResolved;
	xui_rect_t tContent;
	xui_vec2_t tDisplaySize;
	const char* sDisplay;
	int iLen;
	int iPos;
	int iNext;
	float fQuery;
	float fPrev;
	float fNext;
	float fOffset;
	if ( trailing ) *trailing = false;

	if ( (pWidget == NULL) || (pData == NULL) || (pData->sText == NULL) ) {
		return 0;
	}
	__xuiInputResolve(pWidget, pData, &tResolved);
	tContent = xuiWidgetGetContentRect(pWidget);
	sDisplay = __xuiInputDisplayAll(pData);
	tDisplaySize = __xuiInputMeasureCurrent(pWidget, pData, tResolved.pFont, sDisplay);
	fOffset = (tDisplaySize.fX <= tContent.fW) ? __xuiInputAlignOffset(pData, tContent.fW, tDisplaySize.fX) : 0.0f;
	fQuery = fX - tContent.fX - fOffset + pData->fScrollX;
	const xui_input_bidi_layout* bidi = __xuiInputBidiEnsure(pWidget, pData, tResolved.pFont, sDisplay);
	if ( bidi ) return __xuiInputBidiHit(bidi, fQuery, trailing);
	if ( fQuery <= 0.0f ) {
		return 0;
	}
	if ( __xuiInputTextShapeHitTest(pWidget, pData, tResolved.pFont, fQuery, 0, &iPos) == XUI_OK ) {
		return iPos;
	}
	iLen = pData->iTextLength;
	iPos = 0;
	fPrev = 0.0f;
	while ( iPos < iLen ) {
		iNext = __xuiInputUtf8Next(pData->sText, iLen, iPos);
		fNext = __xuiInputMeasurePrefix(pWidget, pData, tResolved.pFont, iNext);
		if ( fQuery < (fPrev + fNext) * 0.5f ) {
			return iPos;
		}
		iPos = iNext;
		fPrev = fNext;
	}
	return iLen;
}

static int __xuiInputHitSetCursor(xui_widget pWidget, xui_input_data_t* pData, const xui_event_t* pEvent, int bExtend)
{
	xui_rect_t tWorld;
	int iCursor;
	bool trailing;

	if ( (pWidget == NULL) || (pData == NULL) || (pEvent == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	tWorld = xuiWidgetGetWorldRect(pWidget);
	iCursor = __xuiInputCursorFromPoint(pWidget, pData, pEvent->fX - tWorld.fX, &trailing);
	return __xuiInputMoveCursorWithAffinity(pWidget, pData, iCursor, bExtend, trailing);
}

static int __xuiInputDecorationPointInRect(xui_rect_t tRect, float fX, float fY)
{
	return (tRect.fW > 0.0f) && (tRect.fH > 0.0f) &&
	       (fX >= tRect.fX) && (fY >= tRect.fY) &&
	       (fX < tRect.fX + tRect.fW) && (fY < tRect.fY + tRect.fH);
}

static xui_input_decoration __xuiInputDecorationHitList(xui_input_decoration pDecoration, float fX, float fY)
{
	while ( pDecoration != NULL ) {
		if ( __xuiInputDecorationPointInRect(pDecoration->tRect, fX, fY) ) {
			return pDecoration;
		}
		pDecoration = pDecoration->pNext;
	}
	return NULL;
}

static xui_input_decoration __xuiInputDecorationHit(xui_widget pWidget, xui_input_data_t* pData, float fWorldX, float fWorldY)
{
	xui_rect_t tWorld;
	xui_input_decoration pDecoration;
	float fX;
	float fY;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return NULL;
	}
	__xuiInputDecorationLayout(pWidget, pData, NULL, NULL);
	tWorld = xuiWidgetGetWorldRect(pWidget);
	fX = fWorldX - tWorld.fX;
	fY = fWorldY - tWorld.fY;
	pDecoration = __xuiInputDecorationHitList(pData->pLeadingDecoration, fX, fY);
	if ( pDecoration != NULL ) {
		return pDecoration;
	}
	return __xuiInputDecorationHitList(pData->pTrailingDecoration, fX, fY);
}

static int __xuiInputDecorationCanClick(xui_widget pWidget, xui_input_data_t* pData, xui_input_decoration pDecoration)
{
	if ( (pWidget == NULL) || (pData == NULL) || (pDecoration == NULL) ) {
		return 0;
	}
	if ( !xuiWidgetGetEffectiveEnabled(pWidget) || pData->bReadonly ) {
		return 0;
	}
	return (pDecoration->iKind == XUI_INPUT_DECORATION_CLEAR) || (pDecoration->onClick != NULL);
}

static int __xuiInputDecorationSetHover(xui_widget pWidget, xui_input_data_t* pData, xui_input_decoration pDecoration)
{
	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->pHoverDecoration == pDecoration ) {
		return XUI_OK;
	}
	pData->pHoverDecoration = pDecoration;
	return __xuiInputInvalidatePaint(pWidget);
}

static int __xuiInputDrawRectFill(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	if ( __xuiInputAlpha(iColor) == 0 ) {
		return XUI_OK;
	}
	tRect = xuiInternalSnapRect(tRect);
	return (pProxy->drawRectFill != NULL) ? pProxy->drawRectFill(pProxy, pDraw, tRect, iColor) : XUI_OK;
}

static int __xuiInputDrawRectStroke(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	if ( (fWidth <= 0.0f) || (__xuiInputAlpha(iColor) == 0) ) {
		return XUI_OK;
	}
	tRect = xuiInternalStrokeCenterRectInside(tRect, fWidth, NULL);
	return (pProxy->drawRectStroke != NULL) ? pProxy->drawRectStroke(pProxy, pDraw, tRect, xuiInternalSnapSize(fWidth), iColor) : XUI_OK;
}

static const char* __xuiInputDecorationIconAssetName(int iIcon)
{
	switch ( iIcon ) {
	case XUI_INPUT_ICON_SEARCH:
		return "input_search_12";
	case XUI_INPUT_ICON_USER:
		return "input_user_12";
	case XUI_INPUT_ICON_LOCK:
		return "input_lock_12";
	case XUI_INPUT_ICON_EYE:
		return "input_eye_12";
	default:
		return NULL;
	}
}

static const char* __xuiInputDecorationVectorIconName(xui_input_decoration pDecoration)
{
	if ( pDecoration == NULL ) {
		return NULL;
	}
	if ( pDecoration->iKind == XUI_INPUT_DECORATION_CLEAR ) {
		return "close";
	}
	if ( pDecoration->iKind != XUI_INPUT_DECORATION_ICON ) {
		return NULL;
	}
	switch ( pDecoration->iIcon ) {
	case XUI_INPUT_ICON_SEARCH:
		return "search";
	case XUI_INPUT_ICON_USER:
		return "user";
	case XUI_INPUT_ICON_LOCK:
		return "lock";
	case XUI_INPUT_ICON_EYE:
		return "eye";
	default:
		return NULL;
	}
}

static uint32_t __xuiInputDecorationColor(xui_widget pWidget, xui_input_decoration pDecoration, uint32_t iState)
{
	uint32_t iColor;
	uint32_t iExplicit;
	const char* sName;

	if ( pDecoration == NULL ) {
		return XUI_COLOR_RGBA(76, 89, 109, 210);
	}
	iExplicit = pDecoration->iColor;
	iColor = XUI_COLOR_RGBA(76, 89, 109, 210);
	sName = "input.decoration.color";
	if ( (iState & XUI_WIDGET_STATE_DISABLED) != 0 ) {
		iExplicit = pDecoration->iDisabledColor;
		iColor = XUI_COLOR_RGBA(150, 160, 172, 150);
		sName = "input.decoration.disabled_color";
	} else if ( (iState & XUI_WIDGET_STATE_ACTIVE) != 0 ) {
		iExplicit = pDecoration->iActiveColor;
		iColor = XUI_COLOR_RGBA(31, 96, 184, 255);
		sName = "input.decoration.active_color";
	} else if ( (iState & XUI_WIDGET_STATE_HOVER) != 0 ) {
		iExplicit = pDecoration->iHoverColor;
		iColor = XUI_COLOR_RGBA(47, 128, 237, 255);
		sName = "input.decoration.hover_color";
	}
	if ( iExplicit != 0 ) return iExplicit;
	(void)__xuiInputStyleColor(pWidget, sName, &iColor);
	return iColor;
}

static xui_rect_t __xuiInputDecorationSurfaceSrc(xui_proxy pProxy, xui_surface pSurface, xui_rect_t tSrc)
{
	xui_surface_desc_t tDesc;

	if ( (tSrc.fW > 0.0f) && (tSrc.fH > 0.0f) ) {
		return tSrc;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	if ( (pProxy != NULL) && (pProxy->surfaceGetDesc != NULL) &&
	     (pSurface != NULL) &&
	     (pProxy->surfaceGetDesc(pProxy, pSurface, &tDesc) == XUI_OK) ) {
		return (xui_rect_t){0.0f, 0.0f, (float)tDesc.iWidth, (float)tDesc.iHeight};
	}
	return (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
}

static xui_rect_t __xuiInputDecorationCenterRect(xui_rect_t tOuter, float fW, float fH)
{
	if ( fW > tOuter.fW ) fW = tOuter.fW;
	if ( fH > tOuter.fH ) fH = tOuter.fH;
	if ( fW < 0.0f ) fW = 0.0f;
	if ( fH < 0.0f ) fH = 0.0f;
	return (xui_rect_t){
		tOuter.fX + (tOuter.fW - fW) * 0.5f,
		tOuter.fY + (tOuter.fH - fH) * 0.5f,
		fW,
		fH
	};
}

static xui_rect_t __xuiInputDecorationIconRect(xui_input_decoration pDecoration, xui_rect_t tOuter)
{
	float fSize;
	float fMax;

	fSize = 14.0f;
	if ( pDecoration != NULL ) {
		if ( pDecoration->iKind == XUI_INPUT_DECORATION_CLEAR ) {
			fSize = 10.0f;
		} else if ( (pDecoration->iKind == XUI_INPUT_DECORATION_ICON) && (pDecoration->iIcon == XUI_INPUT_ICON_EYE) ) {
			fSize = 15.0f;
		}
	}
	fMax = tOuter.fH - 6.0f;
	if ( fMax < 8.0f ) fMax = tOuter.fH;
	if ( fSize > fMax ) fSize = fMax;
	if ( fSize < 8.0f ) fSize = 8.0f;
	return __xuiInputDecorationCenterRect(tOuter, fSize, fSize);
}

static int __xuiInputDecorationDrawSurface(xui_proxy pProxy, xui_draw_context pDraw, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tRect, uint32_t iColor)
{
	xui_rect_t tDst;

	if ( (pProxy == NULL) || (pProxy->drawSurface == NULL) || (pSurface == NULL) ||
	     (tSrc.fW <= 0.0f) || (tSrc.fH <= 0.0f) ||
	     (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) ||
	     (__xuiInputAlpha(iColor) == 0) ) {
		return XUI_OK;
	}
	tDst = __xuiInputDecorationCenterRect(tRect, tSrc.fW, tSrc.fH);
	return pProxy->drawSurface(pProxy, pDraw, pSurface, tSrc, xuiInternalSnapRect(tDst), iColor, 0);
}

static int __xuiInputDecorationDrawClearFallback(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	xui_rect_t tIcon;
	float fX0;
	float fY0;
	float fX1;
	float fY1;

	if ( (pProxy == NULL) || (pProxy->drawLine == NULL) || (__xuiInputAlpha(iColor) == 0) ) {
		return XUI_OK;
	}
	tIcon = __xuiInputDecorationCenterRect(tRect, 9.5f, 9.5f);
	fX0 = tIcon.fX + 2.0f;
	fY0 = tIcon.fY + 2.0f;
	fX1 = tIcon.fX + tIcon.fW - 2.0f;
	fY1 = tIcon.fY + tIcon.fH - 2.0f;
	(void)pProxy->drawLine(pProxy, pDraw, fX0, fY0, fX1, fY1, 1.2f, iColor);
	return pProxy->drawLine(pProxy, pDraw, fX1, fY0, fX0, fY1, 1.2f, iColor);
}

static uint32_t __xuiInputDecorationState(xui_widget pWidget, xui_input_data_t* pData, xui_input_decoration pDecoration)
{
	uint32_t iState;

	iState = 0u;
	if ( !xuiWidgetGetEffectiveEnabled(pWidget) ) {
		iState |= XUI_WIDGET_STATE_DISABLED;
	}
	if ( pData != NULL && pDecoration != NULL ) {
		if ( pData->pHoverDecoration == pDecoration ) iState |= XUI_WIDGET_STATE_HOVER;
		if ( pData->pActiveDecoration == pDecoration ) iState |= XUI_WIDGET_STATE_ACTIVE;
	}
	return iState;
}

static int __xuiInputDecorationDrawOne(xui_widget pWidget, xui_draw_context pDraw, xui_proxy pProxy, xui_input_data_t* pData, xui_input_decoration pDecoration)
{
	const char* sVectorIcon;
	const char* sAsset;
	xui_surface pAtlas;
	xui_rect_t tSrc;
	xui_rect_t tIconRect;
	uint32_t iState;
	uint32_t iColor;
	int iRet;

	if ( (pWidget == NULL) || (pDraw == NULL) || (pProxy == NULL) || (pData == NULL) || (pDecoration == NULL) ||
	     (pDecoration->tRect.fW <= 0.0f) || (pDecoration->tRect.fH <= 0.0f) ) {
		return XUI_OK;
	}
	iState = __xuiInputDecorationState(pWidget, pData, pDecoration);
	iColor = __xuiInputDecorationColor(pWidget, pDecoration, iState);
	if ( pDecoration->iKind == XUI_INPUT_DECORATION_CUSTOM_PAINT ) {
		return (pDecoration->onPaint != NULL) ?
			pDecoration->onPaint(pWidget, pDecoration, pDraw, pDecoration->tRect, iState, pDecoration->pUser) :
			XUI_OK;
	}
	if ( pDecoration->iKind == XUI_INPUT_DECORATION_TEXT ) {
		xui_font pFont = __xuiInputBaseFont(pWidget, pData);
		if ( (pProxy->drawText != NULL) && (pFont != NULL) &&
		     (pDecoration->sText != NULL) && (pDecoration->sText[0] != '\0') &&
		     (__xuiInputAlpha(iColor) != 0) ) {
			return pProxy->drawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=pDecoration->sText, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, xuiInternalSnapRect(pDecoration->tRect), iColor, XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
		}
		return XUI_OK;
	}
	if ( pDecoration->iKind == XUI_INPUT_DECORATION_TEXTURE ) {
		tSrc = __xuiInputDecorationSurfaceSrc(pProxy, pDecoration->pSurface, pDecoration->tSrc);
		return __xuiInputDecorationDrawSurface(pProxy, pDraw, pDecoration->pSurface, tSrc, pDecoration->tRect, iColor);
	}
	if ( pDecoration->iKind == XUI_INPUT_DECORATION_ICON ) {
		sAsset = __xuiInputDecorationIconAssetName(pDecoration->iIcon);
	} else if ( pDecoration->iKind == XUI_INPUT_DECORATION_CLEAR ) {
		sAsset = "clear_10";
	} else {
		sAsset = NULL;
	}
	sVectorIcon = __xuiInputDecorationVectorIconName(pDecoration);
	if ( (sVectorIcon != NULL) && (pProxy->drawMeshTriangles != NULL) ) {
		xui_painter_t tPainter;

		memset(&tPainter, 0, sizeof(tPainter));
		tPainter.iMagic = XUI_PAINTER_MAGIC;
		tPainter.pContext = xuiWidgetGetContext(pWidget);
		tPainter.pDraw = pDraw;
		tIconRect = __xuiInputDecorationIconRect(pDecoration, pDecoration->tRect);
		iRet = xuiPainterDrawVectorIcon(&tPainter, sVectorIcon, xuiInternalSnapRect(tIconRect), iColor);
		if ( iRet == XUI_OK ) {
			return XUI_OK;
		}
		if ( (iRet != XUI_ERROR_UNSUPPORTED) && (iRet != XUI_ERROR_FILE_NOT_FOUND) ) {
			return iRet;
		}
	}
	if ( sAsset == NULL ) {
		return XUI_OK;
	}
	pAtlas = NULL;
	iRet = xuiBuiltinAssetGetAtlas(xuiWidgetGetContext(pWidget), &pAtlas);
	memset(&tSrc, 0, sizeof(tSrc));
	if ( iRet == XUI_OK ) {
		iRet = xuiBuiltinAssetGetRect(sAsset, &tSrc);
	}
	if ( (iRet == XUI_OK) && (pAtlas != NULL) ) {
		return __xuiInputDecorationDrawSurface(pProxy, pDraw, pAtlas, tSrc, pDecoration->tRect, iColor);
	}
	if ( pDecoration->iKind == XUI_INPUT_DECORATION_CLEAR ) {
		return __xuiInputDecorationDrawClearFallback(pProxy, pDraw, pDecoration->tRect, iColor);
	}
	return XUI_OK;
}

static int __xuiInputDecorationDrawList(xui_widget pWidget, xui_draw_context pDraw, xui_proxy pProxy, xui_input_data_t* pData, xui_input_decoration pDecoration)
{
	int iRet;

	while ( pDecoration != NULL ) {
		iRet = __xuiInputDecorationDrawOne(pWidget, pDraw, pProxy, pData, pDecoration);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
		pDecoration = pDecoration->pNext;
	}
	return XUI_OK;
}

static int __xuiInputImplContentMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	xui_input_data_t* pData;
	xui_input_data_t tResolved;
	xui_font_metrics_t tMetrics;
	xui_proxy pProxy;

	(void)pUser;
	if ( (pWidget == NULL) || (pSize == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiInputGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiInputResolve(pWidget, pData, &tResolved);
	pSize->fX = 180.0f;
	pSize->fY = 20.0f;
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	if ( (pProxy != NULL) && (pProxy->fontGetMetrics != NULL) && (tResolved.pFont != NULL) &&
	     (pProxy->fontGetMetrics(pProxy, tResolved.pFont, &tMetrics) == XUI_OK) &&
	     (tMetrics.fLineHeight > 0.0f) ) {
		pSize->fY = tMetrics.fLineHeight + 4.0f;
	}
	if ( pSize->fY < 22.0f ) {
		pSize->fY = 22.0f;
	}
	if ( (tConstraint.fX >= 0.0f) &&
		(tConstraint.fX < XUI_LAYOUT_UNBOUNDED) &&
		(pSize->fX > tConstraint.fX) ) {
		pSize->fX = tConstraint.fX;
	}
	if ( (tConstraint.fY >= 0.0f) &&
		(tConstraint.fY < XUI_LAYOUT_UNBOUNDED) &&
		(pSize->fY > tConstraint.fY) ) {
		pSize->fY = tConstraint.fY;
	}
	return XUI_OK;
}

static int __xuiInputDrawBidiRange(xui_proxy proxy, xui_draw_context draw, const xui_input_bidi_layout* bidi,
	xui_rect_t content, double origin, int first, int last, int y, int height, uint32_t color)
{
	double left, right;
	int next = 0;
	while ( __xuiInputBidiNextSpan(bidi, first, last, &next, &left, &right) ) {
		left = fmax(content.fX, origin + left);
		right = fmin((double)content.fX + content.fW, origin + right);
		if ( right <= left ) continue;
		int result = __xuiInputDrawRectFill(proxy, draw,
			xuiInternalRectFromFloatNearest((float)left, y, (float)(right - left), height), color);
		if ( result != XUI_OK ) return result;
	}
	return XUI_OK;
}

static int __xuiInputDrawImeRange(xui_widget widget, xui_input_data_t* data, xui_proxy proxy,
	xui_draw_context draw, const xui_input_bidi_layout* bidi, xui_font font, const char* display,
	xui_rect_t content, double origin, int first, int last, int y, int height, uint32_t color)
{
	if ( bidi ) return __xuiInputDrawBidiRange(proxy, draw, bidi, content, origin, first, last, y, height, color);
	double left = fmax(content.fX, origin + __xuiInputMeasureDisplayPrefix(widget, data, font, display, first));
	double right = fmin((double)content.fX + content.fW,
		origin + __xuiInputMeasureDisplayPrefix(widget, data, font, display, last));
	return left < right ? __xuiInputDrawRectFill(proxy, draw,
		xuiInternalRectFromFloatNearest((float)left, y, (float)(right - left), height), color) : XUI_OK;
}

static int __xuiInputDrawSelection(xui_widget pWidget, xui_draw_context pDraw, xui_proxy pProxy,
	xui_input_data_t* pData, xui_input_data_t* pResolved, xui_rect_t tContent, float fOffset,
	const xui_input_bidi_layout* bidi)
{
	xui_rect_t tSel;
	int iStart;
	int iEnd;
	float fX0;
	float fX1;

	if ( !__xuiInputHasSelectionData(pData) ) {
		return XUI_OK;
	}
	__xuiInputSelectionRange(pData, &iStart, &iEnd);
	if ( bidi ) return __xuiInputDrawBidiRange(pProxy, pDraw, bidi, tContent,
		tContent.fX + fOffset - pData->fScrollX, iStart, iEnd, tContent.fY + 3, tContent.fH - 6,
		pResolved->iSelectionColor);
	fX0 = tContent.fX + fOffset + __xuiInputMeasurePrefix(pWidget, pData, pResolved->pFont, iStart) - pData->fScrollX;
	fX1 = tContent.fX + fOffset + __xuiInputMeasurePrefix(pWidget, pData, pResolved->pFont, iEnd) - pData->fScrollX;
	if ( fX0 < tContent.fX ) fX0 = tContent.fX;
	if ( fX1 > tContent.fX + tContent.fW ) fX1 = tContent.fX + tContent.fW;
	if ( fX1 <= fX0 ) {
		return XUI_OK;
	}
	tSel = xuiInternalRectFromFloatNearest(fX0, tContent.fY + 3.0f,
		fX1 - fX0, tContent.fH - 6.0f);
	return __xuiInputDrawRectFill(pProxy, pDraw, tSel, pResolved->iSelectionColor);
}

static int __xuiInputFirstVisibleByte(xui_widget pWidget, xui_input_data_t* pData, xui_font pFont)
{
	int iLen;
	int iPos;
	int iNext;
	float fWidth;

	if ( (pData == NULL) || (pData->sText == NULL) || (pData->fScrollX <= 0.0f) ) {
		return 0;
	}
	if ( __xuiInputTextShapeHitTest(pWidget, pData, pFont, pData->fScrollX, 1, &iPos) == XUI_OK ) {
		return iPos;
	}
	iLen = pData->iTextLength;
	iPos = 0;
	while ( iPos < iLen ) {
		iNext = __xuiInputUtf8Next(pData->sText, iLen, iPos);
		fWidth = __xuiInputMeasurePrefix(pWidget, pData, pFont, iNext);
		if ( fWidth >= pData->fScrollX ) {
			return iPos;
		}
		iPos = iNext;
	}
	return iLen;
}

static int __xuiInputImplCacheRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_input_data_t* pData;
	xui_input_data_t tResolved;
	xui_proxy pProxy;
	xui_rect_t tRect;
	xui_rect_t tContent;
	xui_rect_t tText;
	xui_rect_t tCursor;
	xui_vec2_t tDisplaySize;
	const char* sDisplay;
	const char* sDrawText;
	uint32_t iState;
	uint32_t iBackground;
	uint32_t iBorder;
	uint32_t iText;
	float fOffset;
	int iLen;
	int iDrawStart;
	int bChunked;
	int iRet;

	(void)iStateId;
	(void)pUser;
	if ( (pWidget == NULL) || (pDraw == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiInputGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	if ( pProxy == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	__xuiInputResolve(pWidget, pData, &tResolved);
	iState = xuiInputGetState(pWidget);
	tRect = xuiWidgetGetRect(pWidget);
	tRect.fX = 0.0f;
	tRect.fY = 0.0f;
	tRect = xuiInternalSnapRect(tRect);
	if ( (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) ) {
		return XUI_OK;
	}
	iBackground = tResolved.iBackgroundColor;
	iBorder = tResolved.iBorderColor;
	if ( (iState & XUI_WIDGET_STATE_DISABLED) != 0 ) {
		iBackground = tResolved.iDisabledBackgroundColor;
		iBorder = tResolved.iDisabledBorderColor;
	} else if ( (iState & XUI_INPUT_STATE_ERROR) != 0 ) {
		iBackground = tResolved.iErrorBackgroundColor;
		iBorder = tResolved.iErrorBorderColor;
	} else if ( (iState & XUI_WIDGET_STATE_FOCUS) != 0 ) {
		iBorder = tResolved.iFocusBorderColor;
	} else if ( (iState & XUI_WIDGET_STATE_HOVER) != 0 ) {
		iBackground = tResolved.iHoverBackgroundColor;
		iBorder = tResolved.iHoverBorderColor;
	}
	iRet = __xuiInputDrawRectFill(pProxy, pDraw, tRect, iBackground);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiInputDrawRectStroke(pProxy, pDraw, tRect, tResolved.fBorderWidth, iBorder);
	if ( iRet != XUI_OK ) return iRet;
	__xuiInputUpdateTextScroll(pWidget, pData, 0);
	iRet = __xuiInputDecorationDrawList(pWidget, pDraw, pProxy, pData, pData->pLeadingDecoration);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiInputDecorationDrawList(pWidget, pDraw, pProxy, pData, pData->pTrailingDecoration);
	if ( iRet != XUI_OK ) return iRet;

	tContent = xuiWidgetGetContentRect(pWidget);
	if ( tContent.fW <= 0.0f || tContent.fH <= 0.0f ) {
		return XUI_OK;
	}
	pData->tTextRect = tContent;
	sDisplay = pData->bImeComposing ? __xuiInputImeDisplay(pData) : __xuiInputDisplayAll(pData);
	iLen = (!pData->bImeComposing && !pData->bPassword) ? pData->iTextLength :
		((sDisplay != NULL) ? (int)strlen(sDisplay) : 0);
	tDisplaySize = __xuiInputMeasureCurrent(pWidget, pData, tResolved.pFont, sDisplay);
	const xui_input_bidi_layout* bidi = __xuiInputBidiEnsure(pWidget, pData, tResolved.pFont, sDisplay);
	bChunked = !bidi && pData->tTextChunks.bValid && !pData->bPassword && !pData->bImeComposing;
	fOffset = (tDisplaySize.fX <= tContent.fW && pData->fScrollX <= 0.0f) ? __xuiInputAlignOffset(pData, tContent.fW, tDisplaySize.fX) : 0.0f;
	double origin = (double)tContent.fX + fOffset - pData->fScrollX;
	if ( !pData->bImeComposing ) {
		iRet = __xuiInputDrawSelection(pWidget, pDraw, pProxy, pData, &tResolved, tContent, fOffset, bidi);
		if ( iRet != XUI_OK ) return iRet;
	} else if ( pData->iImeSelectionEnd > pData->iImeSelectionStart ) {
		iRet = __xuiInputDrawImeRange(pWidget, pData, pProxy, pDraw, bidi, tResolved.pFont, sDisplay,
			tContent, origin, pData->iImeAnchorStart + pData->iImeSelectionStart,
			pData->iImeAnchorStart + pData->iImeSelectionEnd, tContent.fY + 3, tContent.fH - 6,
			tResolved.iSelectionColor);
		if ( iRet != XUI_OK ) return iRet;
	}

	if ( (tResolved.pFont != NULL) && (pProxy->drawText != NULL) ) {
		if ( iLen > 0 ) {
			if ( !bidi && !bChunked && !pData->bImeComposing && tDisplaySize.fX > tContent.fW ) {
				iDrawStart = __xuiInputFirstVisibleByte(pWidget, pData, tResolved.pFont);
				(void)__xuiInputBuildDisplayRange(pData, iDrawStart, iLen, &pData->sDisplay, &pData->iDisplayCapacity);
				sDrawText = pData->sDisplay;
			} else {
				iDrawStart = 0;
				sDrawText = sDisplay;
			}
			tText = xuiInternalRectFromFloatNearest(tContent.fX + fOffset,
				tContent.fY, tContent.fW - fOffset, tContent.fH);
			iText = ((iState & XUI_WIDGET_STATE_DISABLED) != 0) ? tResolved.iDisabledTextColor : tResolved.iTextColor;
			if ( (__xuiInputAlpha(iText) != 0) && (tText.fW > 0.0f) && (tText.fH > 0.0f) ) {
				iRet = XUI_ERROR_UNSUPPORTED;
				if ( bidi ) iRet = __xuiInputBidiDraw(pProxy, pDraw, bidi, tResolved.pFont, sDisplay, tContent, origin, iText);
				if ( bChunked ) {
					iRet = xuiInternalTextChunkCacheDraw(pProxy, pDraw,
						&pData->tTextChunks, tContent,
						tContent.fX + fOffset - pData->fScrollX,
						tContent.fY, tContent.fH, iText,
						XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
				}
				if ( iRet == XUI_ERROR_UNSUPPORTED && !bidi && !bChunked &&
				     !pData->bPassword && !pData->bImeComposing &&
				     pProxy->drawTextShapeRange != NULL &&
				     __xuiInputTextShapeEnsure(pWidget, pData, tResolved.pFont) == XUI_OK &&
				     pData->tTextShape.pPaint != NULL ) {
					iRet = pProxy->drawTextShapeRange(pProxy, pDraw, &pData->tTextShape,
						iDrawStart, pData->iTextLength, tText, iText,
						XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
				}
				if ( iRet == XUI_ERROR_UNSUPPORTED ) {
					iRet = pProxy->drawText(pProxy, pDraw,
						&(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=tResolved.pFont,
						.sText=sDrawText, .iTextSize=(int)strlen(sDrawText),
						.iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)},
						tText, iText, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
				}
				if ( iRet != XUI_OK ) return iRet;
			}
		} else if ( !pData->bImeComposing && (pData->sPlaceholder != NULL) && (pData->sPlaceholder[0] != '\0') &&
		            (__xuiInputAlpha(tResolved.iPlaceholderColor) != 0) ) {
			uint32_t iFlags = XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP;
			if ( pData->iTextAlign == XUI_INPUT_ALIGN_CENTER ) iFlags = XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP;
			if ( pData->iTextAlign == XUI_INPUT_ALIGN_RIGHT ) iFlags = XUI_TEXT_ALIGN_RIGHT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP;
			iRet = pProxy->drawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=tResolved.pFont, .sText=pData->sPlaceholder, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((iFlags) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tContent, tResolved.iPlaceholderColor, iFlags);
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	if ( pData->bImeComposing && pData->sImeText != NULL && pData->sImeText[0] != '\0' ) {
		uint32_t color = pData->iImeAttribute == XUI_IME_ATTRIBUTE_INPUT_ERROR ?
			XUI_COLOR_RGBA(220, 38, 38, 255) : tResolved.iCursorColor;
		iRet = __xuiInputDrawImeRange(pWidget, pData, pProxy, pDraw, bidi, tResolved.pFont, sDisplay,
			tContent, origin, pData->iImeAnchorStart, pData->iImeAnchorStart + (int)strlen(pData->sImeText),
			tContent.fY + tContent.fH - 2, 1, color);
		if ( iRet != XUI_OK ) return iRet;
	}
	tCursor = __xuiInputCalculateCursorRect(pWidget, pData);
	pData->tCursorRect = tCursor;
	if ( ((iState & XUI_WIDGET_STATE_FOCUS) != 0) &&
	     ((iState & XUI_WIDGET_STATE_DISABLED) == 0) &&
	     (pData->bImeComposing || !__xuiInputHasSelectionData(pData)) &&
	    xuiInternalCaretBlinkVisible(pWidget) &&
	     (__xuiInputAlpha(tResolved.iCursorColor) != 0) &&
	     (tCursor.fH > 0.0f) &&
	     (pProxy->drawRectFill != NULL) ) {
		iRet = pProxy->drawRectFill(pProxy, pDraw, xuiInternalSnapRect(tCursor), tResolved.iCursorColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiInputUpdateMenu(xui_widget pWidget, xui_input_data_t* pData)
{
	xui_menu_item_t arrItems[9];
	uint32_t iEnabled;
	int bHasSelection;
	int bReadonly;
	int bCanCopy;
	int bAllSelected;
	int iLen;

	if ( (pWidget == NULL) || (pData == NULL) || (pData->pMenu == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	memset(arrItems, 0, sizeof(arrItems));
	bHasSelection = __xuiInputHasSelectionData(pData);
	bReadonly = pData->bReadonly;
	bCanCopy = bHasSelection && !pData->bPassword;
	iLen = pData->iTextLength;
	bAllSelected = bHasSelection && (pData->iSelectStart == 0 || pData->iSelectEnd == 0) &&
	               (pData->iSelectStart == iLen || pData->iSelectEnd == iLen);
	iEnabled = XUI_MENU_ITEM_ENABLED;
	arrItems[0].sText = xuiInputGetMenuTitle(pWidget, XUI_INPUT_MENU_UNDO);
	arrItems[0].sShortcut = "Ctrl+Z";
	arrItems[0].iType = XUI_MENU_ITEM_NORMAL;
	arrItems[0].iState = pData->bCanUndo ? iEnabled : 0u;
	arrItems[0].iValue = XUI_INPUT_MENU_UNDO;
	arrItems[1].sText = xuiInputGetMenuTitle(pWidget, XUI_INPUT_MENU_REDO);
	arrItems[1].sShortcut = "Ctrl+Y";
	arrItems[1].iType = XUI_MENU_ITEM_NORMAL;
	arrItems[1].iState = pData->bCanRedo ? iEnabled : 0u;
	arrItems[1].iValue = XUI_INPUT_MENU_REDO;
	arrItems[2].iType = XUI_MENU_ITEM_SEPARATOR;
	arrItems[3].sText = xuiInputGetMenuTitle(pWidget, XUI_INPUT_MENU_CUT);
	arrItems[3].sShortcut = "Ctrl+X";
	arrItems[3].iType = XUI_MENU_ITEM_NORMAL;
	arrItems[3].iState = (bCanCopy && !bReadonly) ? iEnabled : 0u;
	arrItems[3].iValue = XUI_INPUT_MENU_CUT;
	arrItems[4].sText = xuiInputGetMenuTitle(pWidget, XUI_INPUT_MENU_COPY);
	arrItems[4].sShortcut = "Ctrl+C";
	arrItems[4].iType = XUI_MENU_ITEM_NORMAL;
	arrItems[4].iState = bCanCopy ? iEnabled : 0u;
	arrItems[4].iValue = XUI_INPUT_MENU_COPY;
	arrItems[5].sText = xuiInputGetMenuTitle(pWidget, XUI_INPUT_MENU_PASTE);
	arrItems[5].sShortcut = "Ctrl+V";
	arrItems[5].iType = XUI_MENU_ITEM_NORMAL;
	arrItems[5].iState = !bReadonly ? iEnabled : 0u;
	arrItems[5].iValue = XUI_INPUT_MENU_PASTE;
	arrItems[6].sText = xuiInputGetMenuTitle(pWidget, XUI_INPUT_MENU_DELETE);
	arrItems[6].iType = XUI_MENU_ITEM_NORMAL;
	arrItems[6].iState = (bHasSelection && !bReadonly) ? iEnabled : 0u;
	arrItems[6].iValue = XUI_INPUT_MENU_DELETE;
	arrItems[7].iType = XUI_MENU_ITEM_SEPARATOR;
	arrItems[8].sText = xuiInputGetMenuTitle(pWidget, XUI_INPUT_MENU_SELECT_ALL);
	arrItems[8].sShortcut = "Ctrl+A";
	arrItems[8].iType = XUI_MENU_ITEM_NORMAL;
	arrItems[8].iState = (iLen > 0 && !bAllSelected) ? iEnabled : 0u;
	arrItems[8].iValue = XUI_INPUT_MENU_SELECT_ALL;
	return xuiMenuSetItems(pData->pMenu, arrItems, 9);
}

static void __xuiInputMenuSelect(xui_widget pMenu, int iIndex, int iValue, void* pUser)
{
	xui_context pContext;
	xui_widget pInput;
	xui_input_data_t* pData;

	(void)pMenu;
	(void)iIndex;
	pInput = (xui_widget)pUser;
	if ( pInput == NULL ) {
		return;
	}
	pData = __xuiInputGetData(pInput);
	if ( pData == NULL ) return;
	pContext = xuiWidgetGetContext(pInput);
	if ( xuiSetFocusWidget(pContext, pInput) != XUI_OK ||
	     !__xuiInputAlive(pContext, pInput, pData) ) return;
	switch ( iValue ) {
	case XUI_INPUT_MENU_UNDO:
		(void)xuiInputUndo(pInput);
		break;
	case XUI_INPUT_MENU_REDO:
		(void)xuiInputRedo(pInput);
		break;
	case XUI_INPUT_MENU_CUT:
		(void)xuiInputCut(pInput);
		break;
	case XUI_INPUT_MENU_COPY:
		(void)xuiInputCopy(pInput);
		break;
	case XUI_INPUT_MENU_PASTE:
		(void)xuiInputPaste(pInput);
		break;
	case XUI_INPUT_MENU_DELETE:
		(void)xuiInputDeleteSelection(pInput);
		break;
	case XUI_INPUT_MENU_SELECT_ALL:
		(void)xuiInputSelectAll(pInput);
		break;
	default:
		break;
	}
}

static int __xuiInputHandleKey(xui_widget pWidget, xui_input_data_t* pData, const xui_event_t* pEvent)
{
	const xui_edit_behavior_t* pBehavior;
	xui_context pContext;
	int iLen;
	int iStart;
	int iEnd;
	int iKey;
	int bSkipDefault;
	int bShift;
	int bCtrl;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || (pEvent == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pContext = xuiWidgetGetContext(pWidget);
	iLen = pData->iTextLength;
	iKey = pEvent->iKey;
	bShift = ((pEvent->iModifiers & XUI_MOD_SHIFT) != 0);
	bCtrl = ((pEvent->iModifiers & XUI_MOD_CTRL) != 0);
	pBehavior = xuiInternalEditBehavior(pWidget);
	if ( bCtrl ) {
		iKey = toupper((unsigned char)iKey);
		if ( iKey == 'A' ) {
			(void)xuiInputSelectAll(pWidget);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( iKey == 'C' ) {
			(void)xuiInputCopy(pWidget);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( iKey == 'X' ) {
			(void)xuiInputCut(pWidget);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( iKey == 'V' ) {
			(void)xuiInputPaste(pWidget);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( iKey == 'Z' ) {
			(void)(bShift ? xuiInputRedo(pWidget) : xuiInputUndo(pWidget));
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( iKey == 'Y' ) {
			(void)xuiInputRedo(pWidget);
			return XUI_EVENT_DISPATCH_STOP;
		}
	}
	switch ( pEvent->iKey ) {
	case XUI_KEY_TAB:
		if ( pBehavior != NULL && (pBehavior->iTabBehavior == XUI_EDIT_TAB_INSERT ||
		     pBehavior->iTabBehavior == XUI_EDIT_TAB_INDENT) ) {
			if ( !pData->bReadonly ) (void)__xuiInputInsertText(pWidget, pData, "\t", 1);
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_KEY_ENTER:
		if ( pBehavior != NULL && pBehavior->iEnterBehavior == XUI_EDIT_ENTER_COMMIT ) {
			iRet = xuiInternalEditPrepare(pWidget, XUI_EDIT_EVENT_COMMIT, NULL);
			if ( iRet != XUI_OK ) return iRet;
			if ( !__xuiInputAlive(pContext, pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
			(void)xuiInternalEditEmit(pWidget, XUI_EDIT_EVENT_COMMIT, pData->sText,
				pData->iSelectStart, pData->iSelectEnd, 0, 0, !pData->bError);
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_KEY_ESCAPE:
		if ( pBehavior != NULL && pBehavior->iEscapeBehavior != XUI_EDIT_ESCAPE_DEFAULT ) {
			bSkipDefault = 0;
			iRet = xuiInternalEditPrepare(pWidget, XUI_EDIT_EVENT_CANCEL, &bSkipDefault);
			if ( iRet != XUI_OK ) return iRet;
			if ( !__xuiInputAlive(pContext, pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
			if ( !bSkipDefault && pBehavior->iEscapeBehavior == XUI_EDIT_ESCAPE_REVERT &&
			     pData->sFocusText != NULL && !pData->bReadonly ) {
				iRet = __xuiInputSetTextInternal(pWidget, pData, pData->sFocusText, 1, 0);
				if ( iRet != XUI_OK ) return iRet;
				if ( !__xuiInputAlive(pContext, pWidget, pData) ) {
					return XUI_EVENT_DISPATCH_STOP;
				}
			}
			(void)xuiInternalEditEmit(pWidget, XUI_EDIT_EVENT_CANCEL, pData->sText,
				pData->iSelectStart, pData->iSelectEnd, 0, 0, !pData->bError);
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_KEY_LEFT:
		if ( !bCtrl && __xuiInputBidiArrow(pWidget, pData, false, bShift != 0, &iRet) )
			return iRet == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
		if ( __xuiInputHasSelectionData(pData) && !bShift ) {
			__xuiInputSelectionRange(pData, &iStart, &iEnd);
			return __xuiInputMoveCursor(pWidget, pData, iStart, 0) == XUI_OK ? XUI_EVENT_DISPATCH_STOP : XUI_OK;
		}
		(void)__xuiInputMoveCursor(pWidget, pData,
			bCtrl ? __xuiInputPrevWord(pData) : __xuiInputUtf8Prev(pData->sText, iLen, pData->iCursor), bShift);
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_KEY_RIGHT:
		if ( !bCtrl && __xuiInputBidiArrow(pWidget, pData, true, bShift != 0, &iRet) )
			return iRet == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
		if ( __xuiInputHasSelectionData(pData) && !bShift ) {
			__xuiInputSelectionRange(pData, &iStart, &iEnd);
			return __xuiInputMoveCursor(pWidget, pData, iEnd, 0) == XUI_OK ? XUI_EVENT_DISPATCH_STOP : XUI_OK;
		}
		(void)__xuiInputMoveCursor(pWidget, pData,
			bCtrl ? __xuiInputNextWord(pData) : __xuiInputUtf8Next(pData->sText, iLen, pData->iCursor), bShift);
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_KEY_HOME:
		(void)__xuiInputMoveCursor(pWidget, pData, 0, bShift);
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_KEY_END:
		(void)__xuiInputMoveCursor(pWidget, pData, iLen, bShift);
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_KEY_BACKSPACE:
		if ( pData->bReadonly ) return XUI_EVENT_DISPATCH_STOP;
		if ( __xuiInputHasSelectionData(pData) ) {
			(void)xuiInputDeleteSelection(pWidget);
		} else if ( pData->iCursor > 0 ) {
			(void)__xuiInputDeleteRange(pWidget, pData,
				bCtrl ? __xuiInputPrevWord(pData) : __xuiInputUtf8Prev(pData->sText, iLen, pData->iCursor),
				pData->iCursor, 1, 1);
		}
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_KEY_DELETE:
		if ( pData->bReadonly ) return XUI_EVENT_DISPATCH_STOP;
		if ( __xuiInputHasSelectionData(pData) ) {
			(void)xuiInputDeleteSelection(pWidget);
		} else if ( pData->iCursor < iLen ) {
			(void)__xuiInputDeleteRange(pWidget, pData, pData->iCursor,
				bCtrl ? __xuiInputNextWord(pData) : __xuiInputUtf8Next(pData->sText, iLen, pData->iCursor), 1, 1);
		}
		return XUI_EVENT_DISPATCH_STOP;
	default:
		break;
	}
	return XUI_OK;
}

static int __xuiInputCancelPointer(xui_widget pWidget, xui_input_data_t* pData)
{
	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData->bDragging = 0;
	pData->bPressPending = 0;
	pData->bPressInsideSelection = 0;
	pData->bMovingSelection = 0;
	pData->pActiveDecoration = NULL;
	return xuiInternalPointerOwnerCancel(xuiWidgetGetContext(pWidget), pWidget,
		&pData->tPointerOwner);
}

static int __xuiInputEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_input_data_t* pData;
	xui_context pContext;
	char sText[8];
	int iTextSize;
	xui_rect_t tWorld;
	xui_input_decoration pDecoration;
	xui_input_decoration pActiveDecoration;
	float fX;
	float fY;
	int iCursor;
	int iStart;
	int iEnd;
	int bInsideSelection;
	int bMovingSelection;
	int bPressPending;
	float fDX;
	float fDY;
	int iRet;

	(void)pUser;
	if ( (pWidget == NULL) || (pEvent == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiInputGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pContext = xuiWidgetGetContext(pWidget);
	if ( pData->tPointerOwner.bActive &&
	     (pEvent->iType == XUI_EVENT_POINTER_ENTER ||
	      pEvent->iType == XUI_EVENT_POINTER_LEAVE ||
	      pEvent->iType == XUI_EVENT_POINTER_DOWN ||
	      pEvent->iType == XUI_EVENT_POINTER_MOVE ||
	      pEvent->iType == XUI_EVENT_POINTER_UP) &&
	     !xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ) {
		return XUI_OK;
	}
	switch ( pEvent->iType ) {
	case XUI_EVENT_POINTER_ENTER:
		pDecoration = __xuiInputDecorationHit(pWidget, pData, pEvent->fX, pEvent->fY);
		(void)__xuiInputDecorationSetHover(pWidget, pData, pDecoration);
		return __xuiInputInvalidatePaint(pWidget);
	case XUI_EVENT_POINTER_LEAVE:
		if ( pData->pActiveDecoration == NULL ) {
			pData->pHoverDecoration = NULL;
		}
		return __xuiInputInvalidatePaint(pWidget);
	case XUI_EVENT_FOCUS:
	case XUI_EVENT_BLUR:
		if ( pEvent->iType == XUI_EVENT_FOCUS ) {
			const xui_edit_behavior_t* pBehavior = xuiInternalEditBehavior(pWidget);
			pData->bAccessibleScroll = false;
			iRet = __xuiInputStringSet(&pData->sFocusText, &pData->iFocusTextCapacity, pData->sText);
			if ( iRet != XUI_OK ) return iRet;
			if ( pBehavior != NULL && pBehavior->bSelectAllOnFocus ) {
				iRet = xuiInputSelectAll(pWidget);
				if ( iRet != XUI_OK ) return iRet;
				if ( !__xuiInputAlive(pContext, pWidget, pData) ) {
					return XUI_EVENT_DISPATCH_STOP;
				}
			}
		}
		if ( pEvent->iType == XUI_EVENT_BLUR ) {
			const xui_edit_behavior_t* pBehavior = xuiInternalEditBehavior(pWidget);
			int bCommit = pBehavior != NULL && pBehavior->bCommitOnBlur;
			int bImeComposing;
			iRet = __xuiInputCancelPointer(pWidget, pData);
			if ( iRet != XUI_OK ) return iRet;
			if ( !__xuiInputAlive(pContext, pWidget, pData) ) return XUI_OK;
			bImeComposing = pData->bImeComposing;
			__xuiInputImeReset(pData);
			pData->pHoverDecoration = NULL;
			(void)__xuiInputDecorationSyncPadding(pWidget, pData);
			iRet = __xuiInputInvalidateText(pWidget);
			if ( iRet != XUI_OK ) return iRet;
			/* Destruction still clears IME, but must not reenter a preedit
			 * callback that may have started the destruction. */
			if ( bImeComposing && !(pEvent->iFlags & XUI_INTERNAL_EVENT_BLUR_DESTROY) ) {
				(void)xuiInternalEditEmit(pWidget, XUI_EDIT_EVENT_COMPOSITION_CHANGED,
					"", pData->iSelectStart, pData->iSelectEnd, 0, 0, 1);
				if ( !__xuiInputAlive(pContext, pWidget, pData) ) return XUI_OK;
			}
			if ( bCommit ) {
				iRet = xuiInternalEditPrepare(pWidget, XUI_EDIT_EVENT_COMMIT, NULL);
				if ( iRet != XUI_OK ) return iRet;
				if ( !__xuiInputAlive(pContext, pWidget, pData) ) return XUI_OK;
				(void)xuiInternalEditEmit(pWidget, XUI_EDIT_EVENT_COMMIT,
					pData->sText, pData->iSelectStart, pData->iSelectEnd, 0, 0, !pData->bError);
			}
			return XUI_OK;
		}
		(void)__xuiInputDecorationSyncPadding(pWidget, pData);
		return __xuiInputInvalidateText(pWidget);
	case XUI_EVENT_ENABLED_CHANGED:
	case XUI_EVENT_VISIBLE_CHANGED:
		if ( !xuiWidgetGetEffectiveEnabled(pWidget) ||
		     !xuiWidgetGetEffectiveVisible(pWidget) ) {
			iRet = __xuiInputCancelPointer(pWidget, pData);
			if ( iRet != XUI_OK ) return iRet;
			if ( !__xuiInputAlive(pContext, pWidget, pData) ) return XUI_OK;
			pData->pHoverDecoration = NULL;
			if ( pData->bImeComposing ) __xuiInputImeReset(pData);
		}
		return __xuiInputInvalidatePaint(pWidget);
	case XUI_EVENT_POINTER_DOWN:
		if ( pEvent->iButton == XUI_POINTER_BUTTON_LEFT || pEvent->iButton == 0 ) {
			if ( pData->tPointerOwner.bActive ) return XUI_EVENT_DISPATCH_STOP;
			iRet = xuiSetFocusWidget(pContext, pWidget);
			if ( iRet != XUI_OK ) return iRet;
			if ( !__xuiInputAlive(pContext, pWidget, pData) ) {
				return XUI_EVENT_DISPATCH_STOP;
			}
			(void)__xuiInputDecorationSyncPadding(pWidget, pData);
			pDecoration = __xuiInputDecorationHit(pWidget, pData, pEvent->fX, pEvent->fY);
			if ( __xuiInputDecorationCanClick(pWidget, pData, pDecoration) ) {
				iRet = xuiInternalPointerOwnerBegin(pContext, pWidget, pEvent,
					&pData->tPointerOwner);
				if ( iRet != XUI_OK ) return iRet;
				if ( !__xuiInputAlive(pContext, pWidget, pData) ) {
					return XUI_EVENT_DISPATCH_STOP;
				}
				pData->bDragging = 0;
				pData->bPressPending = 0;
				pData->bPressInsideSelection = 0;
				pData->bMovingSelection = 0;
				pData->pActiveDecoration = pDecoration;
				pData->pHoverDecoration = pDecoration;
				(void)__xuiInputInvalidatePaint(pWidget);
				return XUI_EVENT_DISPATCH_STOP;
			}
			iRet = xuiInternalPointerOwnerBegin(pContext, pWidget, pEvent,
				&pData->tPointerOwner);
			if ( iRet != XUI_OK ) return iRet;
			if ( !__xuiInputAlive(pContext, pWidget, pData) ) {
				return XUI_EVENT_DISPATCH_STOP;
			}
			pData->bDragging = 0;
			pData->bPressPending = 0;
			pData->bPressInsideSelection = 0;
			pData->bMovingSelection = 0;
			tWorld = xuiWidgetGetWorldRect(pWidget);
			iCursor = __xuiInputCursorFromPoint(pWidget, pData, pEvent->fX - tWorld.fX, NULL);
			__xuiInputSelectionRange(pData, &iStart, &iEnd);
			bInsideSelection = (iStart != iEnd) && (iCursor >= iStart) && (iCursor <= iEnd);
			if ( ((pEvent->iModifiers & XUI_MOD_SHIFT) == 0) && bInsideSelection && !pData->bReadonly && !pData->bPassword ) {
				pData->bPressPending = 1;
				pData->bPressInsideSelection = 1;
				pData->iPressCursor = iCursor;
				pData->fPressX = pEvent->fX;
				pData->fPressY = pEvent->fY;
			} else {
				pData->bDragging = 1;
				iRet = __xuiInputHitSetCursor(pWidget, pData, pEvent,
					((pEvent->iModifiers & XUI_MOD_SHIFT) != 0));
				if ( iRet != XUI_OK ) {
					(void)__xuiInputCancelPointer(pWidget, pData);
					return iRet;
				}
				if ( !__xuiInputAlive(pContext, pWidget, pData) ) {
					return XUI_EVENT_DISPATCH_STOP;
				}
				pData->iDragAnchor = pData->iAnchor;
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_POINTER_MOVE:
		pDecoration = __xuiInputDecorationHit(pWidget, pData, pEvent->fX, pEvent->fY);
		(void)__xuiInputDecorationSetHover(pWidget, pData, pDecoration);
		if ( pData->pActiveDecoration != NULL ) {
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pData->bPressPending ) {
			fDX = pEvent->fX - pData->fPressX;
			fDY = pEvent->fY - pData->fPressY;
			if ( (fDX * fDX + fDY * fDY) <= 36.0f ) {
				return XUI_EVENT_DISPATCH_STOP;
			}
			pData->bPressPending = 0;
			if ( pData->bPressInsideSelection ) {
				pData->bMovingSelection = 1;
				return XUI_EVENT_DISPATCH_STOP;
			}
			pData->bDragging = 1;
			(void)__xuiInputHitSetCursor(pWidget, pData, pEvent, 1);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pData->bMovingSelection ) {
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pData->bDragging ) {
			(void)__xuiInputHitSetCursor(pWidget, pData, pEvent, 1);
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_POINTER_UP:
		if ( pEvent->iButton == XUI_POINTER_BUTTON_LEFT || pEvent->iButton == 0 ) {
			if ( !xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ) return XUI_OK;
			if ( pData->pActiveDecoration != NULL ) {
				pActiveDecoration = pData->pActiveDecoration;
				pDecoration = __xuiInputDecorationHit(pWidget, pData, pEvent->fX, pEvent->fY);
				pData->pActiveDecoration = NULL;
				pData->pHoverDecoration = pDecoration;
				iRet = xuiInternalPointerOwnerEnd(pContext, pWidget, pEvent,
					&pData->tPointerOwner);
				if ( iRet != XUI_OK ) return iRet;
				if ( !__xuiInputAlive(pContext, pWidget, pData) ) {
					return XUI_EVENT_DISPATCH_STOP;
				}
				iRet = __xuiInputInvalidatePaint(pWidget);
				if ( iRet != XUI_OK ) return iRet;
				if ( pDecoration == pActiveDecoration ) {
					(void)__xuiInputDecorationClick(pWidget, pData, pActiveDecoration);
				}
				return XUI_EVENT_DISPATCH_STOP;
			}
			bMovingSelection = pData->bMovingSelection;
			bPressPending = pData->bPressPending;
			iCursor = 0;
			if ( bMovingSelection ) {
				tWorld = xuiWidgetGetWorldRect(pWidget);
				iCursor = __xuiInputCursorFromPoint(pWidget, pData, pEvent->fX - tWorld.fX, NULL);
			}
			pData->bPressPending = 0;
			pData->bPressInsideSelection = 0;
			pData->bMovingSelection = 0;
			pData->bDragging = 0;
			iRet = xuiInternalPointerOwnerEnd(pContext, pWidget, pEvent,
				&pData->tPointerOwner);
			if ( iRet != XUI_OK ) return iRet;
			if ( !__xuiInputAlive(pContext, pWidget, pData) ) {
				return XUI_EVENT_DISPATCH_STOP;
			}
			if ( bMovingSelection ) {
				(void)__xuiInputMoveSelectionToCursor(pWidget, pData, iCursor);
			} else if ( bPressPending ) {
				(void)__xuiInputHitSetCursor(pWidget, pData, pEvent, 0);
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	case XUI_EVENT_POINTER_CAPTURE_LOST:
		if ( !xuiInternalPointerOwnerCaptureLost(&pData->tPointerOwner, pEvent) ) {
			return XUI_OK;
		}
		pData->bDragging = 0;
		pData->bPressPending = 0;
		pData->bPressInsideSelection = 0;
		pData->bMovingSelection = 0;
		pData->pActiveDecoration = NULL;
		return XUI_OK;
	case XUI_EVENT_POINTER_DOUBLE_CLICK:
		if ( pEvent->iButton != XUI_POINTER_BUTTON_LEFT && pEvent->iButton != 0 ) return XUI_OK;
		pDecoration = __xuiInputDecorationHit(pWidget, pData, pEvent->fX, pEvent->fY);
		if ( __xuiInputDecorationCanClick(pWidget, pData, pDecoration) ) {
			return XUI_EVENT_DISPATCH_STOP;
		}
		tWorld = xuiWidgetGetWorldRect(pWidget);
		iCursor = __xuiInputCursorFromPoint(pWidget, pData, pEvent->fX - tWorld.fX, NULL);
		(void)__xuiInputSelectWordAt(pWidget, pData, iCursor);
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_EVENT_CONTEXT_MENU:
		iRet = xuiSetFocusWidget(pContext, pWidget);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiInputAlive(pContext, pWidget, pData) ) {
			return XUI_EVENT_DISPATCH_STOP;
		}
		pData->bDragging = 0;
		pData->bPressPending = 0;
		pData->bPressInsideSelection = 0;
		pData->bMovingSelection = 0;
		iRet = __xuiInputCancelPointer(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiInputAlive(pContext, pWidget, pData) ) {
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pEvent->iKey != XUI_KEY_CONTEXT_MENU && !__xuiInputHasSelectionData(pData) ) {
			iRet = __xuiInputHitSetCursor(pWidget, pData, pEvent, 0);
			if ( iRet != XUI_OK ) return iRet;
			if ( !__xuiInputAlive(pContext, pWidget, pData) ) {
				return XUI_EVENT_DISPATCH_STOP;
			}
		}
		if ( pEvent->iKey == XUI_KEY_CONTEXT_MENU ) {
			tWorld = xuiWidgetGetWorldRect(pWidget);
			fX = tWorld.fX + pData->tCursorRect.fX;
			fY = tWorld.fY + pData->tCursorRect.fY + pData->tCursorRect.fH;
		} else {
			fX = pEvent->fX;
			fY = pEvent->fY;
		}
		(void)xuiInputOpenMenu(pWidget, fX, fY);
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_EVENT_KEY_DOWN:
		return __xuiInputHandleKey(pWidget, pData, pEvent);
	case XUI_EVENT_TEXT:
		if ( pData->bReadonly || pData->bImeComposing || ((pEvent->iModifiers & XUI_MOD_CTRL) != 0) ) {
			return XUI_EVENT_DISPATCH_STOP;
		}
		iTextSize = 0;
		if ( pEvent->iTextSize > 0 && pEvent->sText[0] != '\0' ) {
			iTextSize = pEvent->iTextSize;
			if ( iTextSize > (int)sizeof(sText) - 1 ) {
				iTextSize = __xuiInputUtf8ClampBytes(pEvent->sText, (int)sizeof(sText) - 1);
			}
			memcpy(sText, pEvent->sText, (size_t)iTextSize);
		} else if ( pEvent->iCodepoint >= 32u ) {
			iTextSize = __xuiInputUtf8Encode(pEvent->iCodepoint, sText);
		}
		if ( iTextSize > 0 ) {
			sText[iTextSize] = '\0';
			(void)__xuiInputInsertText(pWidget, pData, sText, iTextSize);
		}
		return XUI_EVENT_DISPATCH_STOP;
	case XUI_EVENT_IME_COMPOSITION:
		if ( pData->bReadonly ) {
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pEvent->bCompositionActive ) {
			if ( pEvent->bCompositionReplacementRange ) {
				iTextSize = pData->iTextLength;
				pData->iImeAnchorStart = __xuiInputUtf8Clamp(pData->sText, iTextSize,
					pEvent->iCompositionReplacementStart);
				pData->iImeAnchorEnd = __xuiInputUtf8Clamp(pData->sText, iTextSize,
					pEvent->iCompositionReplacementEnd);
				if ( pData->iImeAnchorEnd < pData->iImeAnchorStart ) {
					pData->iImeAnchorEnd = pData->iImeAnchorStart;
				}
			} else if ( !pData->bImeComposing ) {
				__xuiInputSelectionRange(pData, &pData->iImeAnchorStart, &pData->iImeAnchorEnd);
			}
			iTextSize = pEvent->iTextSize;
			if ( iTextSize < 0 ) iTextSize = (int)strlen(pEvent->sText);
			iRet = __xuiInputTextReserve(&pData->sImeText,
				&pData->iImeTextCapacity, iTextSize + 1);
			if ( iRet != XUI_OK ) {
				__xuiInputImeReset(pData);
				(void)__xuiInputInvalidatePaint(pWidget);
				(void)xuiInternalEditEmit(pWidget, XUI_EDIT_EVENT_COMPOSITION_CHANGED,
					"", pData->iSelectStart, pData->iSelectEnd, 0, 0, 0);
				return iRet;
			}
			if ( iTextSize > 0 ) memcpy(pData->sImeText, pEvent->sText, (size_t)iTextSize);
			pData->sImeText[iTextSize] = '\0';
			pData->bImeComposing = 1;
			pData->bImeMaybeBidi = __xuiInputBidiCandidate(pData->sImeText, iTextSize);
			++pData->iBidiImeVersion;
			pData->iImeAttribute = pEvent->iCompositionAttribute;
			pData->iImeCursor = __xuiInputUtf8Clamp(pData->sImeText, iTextSize, pEvent->iCompositionCursor);
			pData->iImeSelectionStart = __xuiInputUtf8Clamp(pData->sImeText, iTextSize, pEvent->iCompositionSelectionStart);
			pData->iImeSelectionEnd = __xuiInputUtf8Clamp(pData->sImeText, iTextSize, pEvent->iCompositionSelectionEnd);
			if ( pData->iImeSelectionEnd < pData->iImeSelectionStart ) pData->iImeSelectionEnd = pData->iImeSelectionStart;
			iRet = __xuiInputInvalidatePaint(pWidget);
			if ( iRet != XUI_OK ) return iRet;
			(void)xuiInternalEditEmit(pWidget, XUI_EDIT_EVENT_COMPOSITION_CHANGED, pData->sImeText,
				pData->iSelectStart, pData->iSelectEnd, pData->iImeAnchorStart,
				pData->iImeAnchorStart + iTextSize, 1);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pEvent->iTextSize > 0 && pEvent->sText[0] != '\0' ) {
			if ( pEvent->bCompositionReplacementRange ) {
				iTextSize = pData->iTextLength;
				pData->iImeAnchorStart = __xuiInputUtf8Clamp(pData->sText, iTextSize,
					pEvent->iCompositionReplacementStart);
				pData->iImeAnchorEnd = __xuiInputUtf8Clamp(pData->sText, iTextSize,
					pEvent->iCompositionReplacementEnd);
				if ( pData->iImeAnchorEnd < pData->iImeAnchorStart ) {
					pData->iImeAnchorEnd = pData->iImeAnchorStart;
				}
			}
			if ( pEvent->bCompositionReplacementRange || pData->bImeComposing ) {
				bool trailing = pData->iCursor == pData->iImeAnchorEnd && pData->bCaretTrailing;
				(void)__xuiInputSetSelectionData(pData, pData->iImeAnchorStart, pData->iImeAnchorEnd);
				pData->bCaretTrailing = trailing;
			}
			__xuiInputImeReset(pData);
			iRet = __xuiInputInsertText(pWidget, pData, pEvent->sText, pEvent->iTextSize);
			if ( iRet != XUI_OK ) return iRet;
			if ( !__xuiInputAlive(pContext, pWidget, pData) ) {
				return XUI_EVENT_DISPATCH_STOP;
			}
		} else {
			__xuiInputImeReset(pData);
			iRet = __xuiInputInvalidatePaint(pWidget);
			if ( iRet != XUI_OK ) return iRet;
		}
		(void)xuiInternalEditEmit(pWidget, XUI_EDIT_EVENT_COMPOSITION_CHANGED, "",
			pData->iSelectStart, pData->iSelectEnd, 0, 0, 1);
		return XUI_EVENT_DISPATCH_STOP;
	default:
		break;
	}
	return XUI_OK;
}

static xui_rect_t __xuiInputImeRect(xui_widget pWidget, void* pUser)
{
	xui_input_data_t* pData;
	xui_rect_t tWorld;
	xui_rect_t tRect;

	(void)pUser;
	pData = __xuiInputGetData(pWidget);
	memset(&tRect, 0, sizeof(tRect));
	if ( pData == NULL ) {
		return tRect;
	}
	tWorld = xuiWidgetGetWorldRect(pWidget);
	tRect = __xuiInputCalculateCursorRect(pWidget, pData);
	pData->tCursorRect = tRect;
	tRect.fX += tWorld.fX;
	tRect.fY += tWorld.fY;
	return tRect;
}

static void __xuiInputDefaultLayout(xui_layout_t* pLayout)
{
	memset(pLayout, 0, sizeof(*pLayout));
	pLayout->iLayoutType = XUI_LAYOUT_MANUAL;
	pLayout->iWidthMode = XUI_SIZE_CONTENT;
	pLayout->iHeightMode = XUI_SIZE_CONTENT;
	pLayout->iFlowMode = XUI_FLOW_BLOCK;
	pLayout->iDock = XUI_DOCK_FILL;
	pLayout->iOverflow = XUI_OVERFLOW_HIDDEN;
	pLayout->iAlignX = XUI_ALIGN_START;
	pLayout->iAlignY = XUI_ALIGN_START;
	pLayout->iTableRowSpan = 1;
	pLayout->iTableColumnSpan = 1;
	pLayout->iGridColumnCount = 1;
	pLayout->fMaxWidth = XUI_LAYOUT_UNBOUNDED;
	pLayout->fMaxHeight = XUI_LAYOUT_UNBOUNDED;
	pLayout->fShrink = 1.0f;
}

static void __xuiInputDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static int __xuiInputInitEvents(xui_widget pWidget)
{
	int iRet;

	iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_ENTER, __xuiInputEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_LEAVE, __xuiInputEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_MOVE, __xuiInputEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_DOWN, __xuiInputEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_UP, __xuiInputEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_DOUBLE_CLICK, __xuiInputEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_CAPTURE_LOST, __xuiInputEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_CONTEXT_MENU, __xuiInputEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_FOCUS, __xuiInputEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_BLUR, __xuiInputEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_KEY_DOWN, __xuiInputEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_TEXT, __xuiInputEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_IME_COMPOSITION, __xuiInputEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_ENABLED_CHANGED, __xuiInputEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_VISIBLE_CHANGED, __xuiInputEvent, NULL);
	return iRet;
}

static int __xuiInputInitMenu(xui_widget pWidget, xui_input_data_t* pData)
{
	xui_menu_desc_t tDesc;
	int iRet;

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pOwner = pWidget;
	tDesc.pFont = pData->pFont;
	iRet = xuiInternalMenuCreatePart(pWidget,&pData->pMenu,&tDesc);
	if ( iRet != XUI_OK ) {
		pData->pMenu = NULL;
		return iRet;
	}
	iRet = xuiMenuSetSelect(pData->pMenu, __xuiInputMenuSelect, pWidget);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	return __xuiInputUpdateMenu(pWidget, pData);
}

static void __xuiInputDestroy(xui_widget pWidget, void* pTypeData, void* pUser);

static int __xuiInputInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_input_data_t* pData;
	const xui_input_desc_t* pDesc;
	xui_edit_behavior_t tEditBehavior;
	xui_thickness_t tPadding;
	int iRet;

	(void)pUser;
	pData = (xui_input_data_t*)pTypeData;
	pDesc = (const xui_input_desc_t*)pCreateData;
	if ( (pWidget == NULL) || (pData == NULL) || !__xuiInputDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData->pFont = pDesc != NULL ? pDesc->pFont : NULL;
	pData->iMaxLength = (pDesc != NULL) ? pDesc->iMaxLength : 0;
	pData->iTextAlign = (pDesc != NULL) ? pDesc->iTextAlign : XUI_INPUT_ALIGN_LEFT;
	pData->bPassword = (pDesc != NULL) ? (pDesc->bPassword != 0) : 0;
	pData->bReadonly = (pDesc != NULL) ? (pDesc->bReadonly != 0) : 0;
	pData->bError = (pDesc != NULL) ? (pDesc->bError != 0) : 0;
	pData->iTextColor = (pDesc != NULL && pDesc->iTextColor != 0) ? pDesc->iTextColor : XUI_COLOR_RGBA(31, 41, 55, 255);
	pData->iPlaceholderColor = (pDesc != NULL && pDesc->iPlaceholderColor != 0) ? pDesc->iPlaceholderColor : XUI_COLOR_RGBA(135, 148, 166, 255);
	pData->iDisabledTextColor = (pDesc != NULL && pDesc->iDisabledTextColor != 0) ? pDesc->iDisabledTextColor : XUI_COLOR_RGBA(150, 160, 172, 255);
	pData->iBackgroundColor = (pDesc != NULL && pDesc->iBackgroundColor != 0) ? pDesc->iBackgroundColor : XUI_COLOR_RGBA(255, 255, 255, 255);
	pData->iHoverBackgroundColor = (pDesc != NULL && pDesc->iHoverBackgroundColor != 0) ? pDesc->iHoverBackgroundColor : XUI_COLOR_RGBA(249, 252, 255, 255);
	pData->iDisabledBackgroundColor = (pDesc != NULL && pDesc->iDisabledBackgroundColor != 0) ? pDesc->iDisabledBackgroundColor : XUI_COLOR_RGBA(242, 245, 249, 255);
	pData->iBorderColor = (pDesc != NULL && pDesc->iBorderColor != 0) ? pDesc->iBorderColor : XUI_COLOR_RGBA(176, 190, 207, 255);
	pData->iHoverBorderColor = (pDesc != NULL && pDesc->iHoverBorderColor != 0) ? pDesc->iHoverBorderColor : XUI_COLOR_RGBA(105, 166, 226, 255);
	pData->iFocusBorderColor = (pDesc != NULL && pDesc->iFocusBorderColor != 0) ? pDesc->iFocusBorderColor : XUI_COLOR_RGBA(47, 128, 237, 255);
	pData->iErrorBackgroundColor = (pDesc != NULL && pDesc->iErrorBackgroundColor != 0) ? pDesc->iErrorBackgroundColor : XUI_COLOR_RGBA(255, 248, 248, 255);
	pData->iErrorBorderColor = (pDesc != NULL && pDesc->iErrorBorderColor != 0) ? pDesc->iErrorBorderColor : XUI_COLOR_RGBA(220, 72, 72, 255);
	pData->iSelectionColor = (pDesc != NULL && pDesc->iSelectionColor != 0) ? pDesc->iSelectionColor : XUI_COLOR_RGBA(74, 144, 239, 255);
	pData->iCursorColor = (pDesc != NULL && pDesc->iCursorColor != 0) ? pDesc->iCursorColor : XUI_COLOR_RGBA(33, 94, 170, 255);
	pData->fBorderWidth = (pDesc != NULL && pDesc->fBorderWidth > 0.0f) ? pDesc->fBorderWidth : 1.0f;
	iRet = __xuiInputAssignTextBytes(pWidget,pData, (pDesc != NULL) ? pDesc->sText : "", -1);
	if ( iRet != XUI_OK ) goto failed;
	pData->iCursor = pData->iTextLength;
	(void)__xuiInputClearSelectionData(pData);
	iRet = __xuiInputStringSet(&pData->sPlaceholder, &pData->iPlaceholderCapacity, (pDesc != NULL) ? pDesc->sPlaceholder : "");
	if ( iRet != XUI_OK ) goto failed;
	tPadding = (xui_thickness_t){XUI_INPUT_PADDING_LEFT, XUI_INPUT_PADDING_TOP, XUI_INPUT_PADDING_RIGHT, XUI_INPUT_PADDING_BOTTOM};
	(void)xuiWidgetSetPadding(pWidget, tPadding);
	(void)xuiWidgetSetFocusable(pWidget, 1);
	(void)xuiWidgetSetTabStop(pWidget, 1);
	__xuiInputSyncImeMode(pWidget, pData);
	(void)xuiWidgetSetImeCandidateRect(pWidget, __xuiInputImeRect, NULL);
	memset(&tEditBehavior, 0, sizeof(tEditBehavior));
	tEditBehavior.iSize = sizeof(tEditBehavior);
	tEditBehavior.iTabBehavior = XUI_EDIT_TAB_FOCUS;
	tEditBehavior.iEnterBehavior = XUI_EDIT_ENTER_DEFAULT;
	tEditBehavior.iEscapeBehavior = XUI_EDIT_ESCAPE_DEFAULT;
	iRet = xuiInternalEditRegister(pWidget, &g_xuiInputEditAdapter, &tEditBehavior);
	if ( iRet != XUI_OK ) goto failed;
	iRet = __xuiInputInitEvents(pWidget);
	if ( iRet != XUI_OK ) goto failed;
	iRet = __xuiInputInitMenu(pWidget, pData);
	if ( iRet == XUI_OK ) return XUI_OK;

failed:
	/* An unsuccessful stage still owns its partial allocations. Reuse its
	 * cleanup here; the generic chain only destroys completed stages. */
	__xuiInputDestroy(pWidget, pTypeData, pUser);
	return iRet;
}

static void __xuiInputDecorationReleaseFields(xui_context pContext, xui_input_decoration pDecoration,
	int* pStatus, xerror** ppFirst)
{
	xrtFree(pDecoration->sText);
	if ( pDecoration->bOwnsSurface ) {
		int iRelease = xuiSurfaceReleaseChecked(pDecoration->pSurface);
		xuiInternalContextCleanupOutcome(pContext, iRelease, pStatus, ppFirst);
	}
	int iRelease = xuiInternalCallbackRecordRelease(pContext, pDecoration->pCallbackOwner, *pStatus, *ppFirst);
	xuiInternalContextCleanupOutcome(pContext, iRelease, pStatus, ppFirst);
}

static int __xuiInputDecorationFreeList(xui_context pContext, xui_input_decoration pDecoration, int iStatus)
{
	xerror* pFirst = xrtTakeError();
	if ( iStatus == XUI_OK && pFirst != NULL ) iStatus = XUI_ERROR_CALLBACK_FAILED;
	for ( xui_input_decoration pScan = pDecoration; pScan != NULL; pScan = pScan->pNext ) {
		pScan->pWidget = NULL;
	}

	while ( pDecoration != NULL ) {
		xui_input_decoration pNext = pDecoration->pNext;
		xuiInternalLifetimeInvalidateAll(&pDecoration->pLifetimeLinks);
		xuiInternalContextCleanupOutcome(pContext, XUI_OK, &iStatus, &pFirst);
		__xuiInputDecorationReleaseFields(pContext, pDecoration, &iStatus, &pFirst);
		/* A self-removing click still has a callback-epoch view of the
		 * detached shell. Its methods will see that the owner is gone. */
		if ( pDecoration->iActiveCalls == 0 ) xrtFree(pDecoration);
		pDecoration = pNext;
	}
	xrtSetErrorTake(pFirst);
	return iStatus;
}

static void __xuiInputTextOwnerRelease(xui_input_text_owner* owner)
{
	if ( atomic_fetch_sub(&owner->refs, 1) == 1 ) free(owner);
}

static void __xuiInputRevokeAccessibleText(xui_input_data_t* data)
{
	xui_input_text_owner* owner = data->pAccessibleText;
	if ( !owner ) return;
	data->pAccessibleText = NULL;
	owner->widget = NULL;
	__xuiInputTextOwnerRelease(owner);
}

static void __xuiInputDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_input_data_t* pData;
	xui_widget pPopup;
	int i;

	(void)pUser;
	pData = (xui_input_data_t*)pTypeData;
	if ( pData == NULL ) {
		return;
	}
	__xuiInputRevokeAccessibleText(pData);
	if ( pData->pMenu != NULL ) {
		pPopup = xuiMenuGetPopupWidget(pData->pMenu);
		if ( pPopup != NULL ) {
			(void)xuiInternalWidgetDestroyPart(pData->pMenu,pPopup);
		} else {
			(void)xuiInternalWidgetDestroyPart(pWidget,pData->pMenu);
		}
		pData->pMenu = NULL;
	}
	xui_input_decoration pLeading = pData->pLeadingDecoration;
	xui_input_decoration pTrailing = pData->pTrailingDecoration;
	xrtownershipscope tMutation = {0};
	if ( (pLeading != NULL || pTrailing != NULL) && !xrtOwnershipMutationBegin(&tMutation) ) abort();
	pData->pLeadingDecoration = NULL;
	pData->pTrailingDecoration = NULL;
	pData->pHoverDecoration = NULL;
	pData->pActiveDecoration = NULL;
	if ( (pLeading != NULL || pTrailing != NULL) && !xrtOwnershipScopeEnd(&tMutation) ) abort();
	int iRelease = XUI_OK;
	if ( pLeading != NULL ) iRelease = __xuiInputDecorationFreeList(pWidget->pContext, pLeading, iRelease);
	if ( pTrailing != NULL ) iRelease = __xuiInputDecorationFreeList(pWidget->pContext, pTrailing, iRelease);
	if ( iRelease != XUI_OK ) xuiInternalContextRecordFailure(pWidget->pContext, iRelease);
	__xuiInputTextShapeClear(pWidget,pData);
	if ( pData->sText != NULL ) xrtFree(pData->sText);
	if ( pData->sPlaceholder != NULL ) xrtFree(pData->sPlaceholder);
	if ( pData->sDisplay != NULL ) xrtFree(pData->sDisplay);
	if ( pData->sScratch != NULL ) xrtFree(pData->sScratch);
	__xuiInputHistoryFree(&pData->tUndo);
	__xuiInputHistoryFree(&pData->tRedo);
	if ( pData->sImeText != NULL ) xrtFree(pData->sImeText);
	if ( pData->sImeDisplay != NULL ) xrtFree(pData->sImeDisplay);
	if ( pData->sFocusText != NULL ) xrtFree(pData->sFocusText);
	for ( i = 0; i < XUI_INPUT_MENU_COUNT; i++ ) {
		if ( pData->arrMenuTitle[i] != NULL ) {
			xrtFree(pData->arrMenuTitle[i]);
		}
	}
	if ( pWidget != NULL ) (void)__xuiInputCancelPointer(pWidget, pData);
	memset(pData, 0, sizeof(*pData));
}

static void __xuiInputRegisterStyleProperty(xui_context pContext, xui_widget_type pType, const char* sName, int iValueType, uint32_t iDirtyFlags, uint32_t iFlags)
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

static void __xuiInputRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
	uint32_t iPaintDirty = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	uint32_t iLayoutDirty = XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;

	__xuiInputRegisterStyleProperty(pContext, pType, "input.text.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiInputRegisterStyleProperty(pContext, pType, "text.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiInputRegisterStyleProperty(pContext, pType, "text.disabled_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiInputRegisterStyleProperty(pContext, pType, "input.placeholder.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiInputRegisterStyleProperty(pContext, pType, "input.text.disabled_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
	__xuiInputRegisterStyleProperty(pContext, pType, "input.background.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInputRegisterStyleProperty(pContext, pType, "input.background.hover_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInputRegisterStyleProperty(pContext, pType, "input.background.disabled_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInputRegisterStyleProperty(pContext, pType, "input.border.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInputRegisterStyleProperty(pContext, pType, "input.border.hover_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInputRegisterStyleProperty(pContext, pType, "input.border.focus_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInputRegisterStyleProperty(pContext, pType, "input.border.disabled_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInputRegisterStyleProperty(pContext, pType, "input.decoration.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInputRegisterStyleProperty(pContext, pType, "input.decoration.hover_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInputRegisterStyleProperty(pContext, pType, "input.decoration.active_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInputRegisterStyleProperty(pContext, pType, "input.decoration.disabled_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInputRegisterStyleProperty(pContext, pType, "input.error.background_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInputRegisterStyleProperty(pContext, pType, "input.error.border_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInputRegisterStyleProperty(pContext, pType, "input.selection.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInputRegisterStyleProperty(pContext, pType, "input.cursor.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInputRegisterStyleProperty(pContext, pType, "input.border.width", XUI_STYLE_VALUE_FLOAT, iPaintDirty, 0);
	__xuiInputRegisterStyleProperty(pContext, pType, "font.name", XUI_STYLE_VALUE_STRING, iLayoutDirty, XUI_STYLE_PROPERTY_INHERITED);
}

/* Ranges retain offsets and a revocable owner, never a copy of the text. */
struct xui_input_text_range {
	xui_internal_accessible_text_range base;
	atomic_uint refs;
	xui_input_text_owner* owner;
	xui_input_text_range* next;
	xui_input_text_range** previous;
	int first, last;
	bool whole, point, trailing;
};

static const xui_internal_accessible_text_ops g_xuiInputTextOps;

/* Only the list is shared with COM release threads. Endpoint queries and
 * rebasing run on the UI thread; no callbacks run with the list locked. */
static void input_text_lock(xui_input_text_owner* owner)
{
	while ( atomic_exchange_explicit(&owner->locked, true, memory_order_acquire) ) {}
}

static void input_text_unlock(xui_input_text_owner* owner)
{
	atomic_store_explicit(&owner->locked, false, memory_order_release);
}

static void input_text_rebase(xui_input_text_range* range, int start, int end, int inserted)
{
	int new_end = start + inserted;
	int delta = new_end - end;
	if ( range->first == range->last ) {
		int at = range->first;
		if ( at >= start ) at = at <= end ? new_end : at + delta;
		range->first = range->last = at;
		return;
	}
	if ( start == end ) {
		/* Insertions at the ends are outside a nonempty half-open range. */
		if ( range->first >= start ) range->first += inserted;
		if ( range->last > start ) range->last += inserted;
	} else {
		if ( range->first >= end ) range->first += delta;
		else if ( range->first > start ) range->first = start;
		if ( range->last >= end ) range->last += delta;
		else if ( range->last > start ) range->last = new_end;
	}
}

static void __xuiInputTrackTextEdit(xui_input_data_t* data, int start, int removed,
	const char* text, int inserted)
{
	xui_input_text_owner* owner = data->pAccessibleText;
	if ( !owner || atomic_load_explicit(&owner->refs, memory_order_relaxed) == 1 ) return;
	int prefix = 0, suffix = 0, common = removed < inserted ? removed : inserted;
	if ( common > 0 ) {
		const char* old = data->sText + start;
		while ( prefix < common && old[prefix] == text[prefix] ) prefix++;
		if ( prefix == removed && prefix == inserted ) return;
		/* A full assignment may have preserved text at both ends. Do not
		 * mistake matching bytes inside a UTF-8 scalar for a boundary. */
		while ( prefix > 0 && ((prefix < removed && ((unsigned char)old[prefix] & 0xc0) == 0x80) ||
			(prefix < inserted && ((unsigned char)text[prefix] & 0xc0) == 0x80)) ) prefix--;
		while ( suffix < common - prefix && old[removed - suffix - 1] == text[inserted - suffix - 1] ) suffix++;
		while ( suffix > 0 && ((unsigned char)old[removed - suffix] & 0xc0) == 0x80 ) suffix--;
	}
	int length = data->iTextLength - removed + inserted;
	input_text_lock(owner);
	for ( xui_input_text_range* range = owner->ranges; range; range = range->next ) {
		if ( range->whole ) range->last = length;
		else input_text_rebase(range, start + prefix, start + removed - suffix, inserted - prefix - suffix);
	}
	input_text_unlock(owner);
}

static void __xuiInputTrackTextMove(xui_input_data_t* data, int start, int length, int destination)
{
	xui_input_text_owner* owner = data->pAccessibleText;
	if ( !owner || atomic_load_explicit(&owner->refs, memory_order_relaxed) == 1 ) return;
	int end = start + length;
	input_text_lock(owner);
	for ( xui_input_text_range* range = owner->ranges; range; range = range->next ) {
		if ( range->whole ) continue;
		if ( range->first >= start && range->last <= end &&
		     (range->first != range->last || (range->first > start && range->first < end)) ) {
			range->first += destination - start;
			range->last += destination - start;
		} else {
			input_text_rebase(range, start, end, 0);
			input_text_rebase(range, destination, destination, length);
		}
	}
	input_text_unlock(owner);
}

static xui_input_data_t* input_text_data(const xui_input_text_range* range)
{
	xui_input_data_t* data = __xuiInputGetData(range->owner->widget);
	return data && !data->bPassword ? data : NULL;
}

static int input_text_new(xui_input_text_owner* owner, int first, int last, bool whole,
	xui_internal_accessible_text_range** out)
{
	xui_input_text_range* range = malloc(sizeof(*range));
	if ( !range ) return XUI_ERROR_OUT_OF_MEMORY;
	range->base.ops = &g_xuiInputTextOps;
	atomic_init(&range->refs, 1);
	atomic_fetch_add(&owner->refs, 1);
	range->owner = owner;
	range->first = first;
	range->last = last;
	range->whole = whole;
	range->point = range->trailing = false;
	input_text_lock(owner);
	range->next = owner->ranges;
	range->previous = &owner->ranges;
	if ( range->next ) range->next->previous = &range->next;
	owner->ranges = range;
	input_text_unlock(owner);
	*out = &range->base;
	return XUI_OK;
}

static void input_text_retain(xui_internal_accessible_text_range* base)
{
	atomic_fetch_add(&((xui_input_text_range*)base)->refs, 1);
}

static void input_text_release(xui_internal_accessible_text_range* base)
{
	xui_input_text_range* range = (xui_input_text_range*)base;
	if ( atomic_fetch_sub(&range->refs, 1) == 1 ) {
		xui_input_text_owner* owner = range->owner;
		input_text_lock(owner);
		*range->previous = range->next;
		if ( range->next ) range->next->previous = range->previous;
		input_text_unlock(owner);
		__xuiInputTextOwnerRelease(owner);
		free(range);
	}
}

static int input_text_clamp(const xui_input_data_t* data, uint64_t at)
{
	if ( at >= (uint64_t)data->iTextLength ) return data->iTextLength;
	while ( at && ((unsigned char)data->sText[at] & 0xc0) == 0x80 ) --at;
	return (int)at;
}

static void input_text_bounds(const xui_input_data_t* data,
	const xui_input_text_range* range, int* first, int* last)
{
	*first = input_text_clamp(data, (uint64_t)range->first);
	*last = input_text_clamp(data, (uint64_t)range->last);
}

static void input_text_geometry_bounds(const xui_input_data_t* data,
	const xui_input_text_range* range, int* first, int* last)
{
	int a, b;
	input_text_bounds(data, range, &a, &b);
	/* A literal text range can split a grapheme. Painting and editing cannot. */
	*first = __xuiInputUtf8Clamp(data->sText, data->iTextLength, a);
	*last = *first;
	if ( a != b ) {
		int start = __xuiInputUtf8Clamp(data->sText, data->iTextLength, b);
		*last = start == b ? b : __xuiInputUtf8Next(data->sText, data->iTextLength, start);
	}
}

static void input_text_assign(xui_input_text_range* range, int first, int last)
{
	if ( first != range->first || last != range->last ) range->whole = range->point = false;
	range->first = first;
	range->last = last;
}

static int input_text_clone(xui_internal_accessible_text_range* base,
	xui_internal_accessible_text_range** out)
{
	xui_input_text_range* range = (xui_input_text_range*)base;
	*out = NULL;
	if ( !input_text_data(range) ) return XUI_ERROR_INVALID_STATE;
	int result = input_text_new(range->owner, range->first, range->last, range->whole, out);
	if ( result == XUI_OK ) {
		xui_input_text_range* copy = (xui_input_text_range*)*out;
		copy->point = range->point;
		copy->trailing = range->trailing;
	}
	return result;
}

static int input_text_offsets(xui_internal_accessible_text_range* base,
	uint64_t* first, uint64_t* last, uint64_t* length)
{
	xui_input_text_range* range = (xui_input_text_range*)base;
	xui_input_data_t* data = input_text_data(range);
	int a, b;
	if ( !data ) return XUI_ERROR_INVALID_STATE;
	input_text_bounds(data, range, &a, &b);
	*first = (uint64_t)a;
	*last = (uint64_t)b;
	*length = (uint64_t)data->iTextLength;
	return XUI_OK;
}

static int input_text_set_offsets(xui_internal_accessible_text_range* base,
	uint64_t first, uint64_t last)
{
	xui_input_text_range* range = (xui_input_text_range*)base;
	xui_input_data_t* data = input_text_data(range);
	if ( !data ) return XUI_ERROR_INVALID_STATE;
	if ( first > last || last > (uint64_t)data->iTextLength ) return XUI_ERROR_INVALID_ARGUMENT;
	input_text_assign(range, input_text_clamp(data, first), input_text_clamp(data, last));
	return XUI_OK;
}

static int input_text_get(xui_internal_accessible_text_range* base, char* buffer,
	uint64_t capacity, uint64_t* bytes)
{
	xui_input_text_range* range = (xui_input_text_range*)base;
	xui_input_data_t* data = input_text_data(range);
	int a, b;
	*bytes = 0;
	if ( !data ) return XUI_ERROR_INVALID_STATE;
	input_text_bounds(data, range, &a, &b);
	*bytes = (uint64_t)(b - a);
	if ( !buffer ) return XUI_OK;
	if ( capacity <= *bytes ) return XUI_ERROR_BUFFER_TOO_SMALL;
	memcpy(buffer, data->sText + a, (size_t)*bytes);
	buffer[*bytes] = 0;
	return XUI_OK;
}

static int input_text_peers(xui_input_text_range* range,
	xui_internal_accessible_text_range* other, int a[2], int b[2])
{
	xui_input_data_t* data = input_text_data(range);
	if ( !data ) return XUI_ERROR_INVALID_STATE;
	if ( !other || other->ops != &g_xuiInputTextOps ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_input_text_range* peer = (xui_input_text_range*)other;
	if ( peer->owner != range->owner )
		return peer->owner->widget ? XUI_ERROR_INVALID_ARGUMENT : XUI_ERROR_INVALID_STATE;
	input_text_bounds(data, range, a, a + 1);
	input_text_bounds(data, peer, b, b + 1);
	return XUI_OK;
}

static int input_text_compare(xui_internal_accessible_text_range* base,
	xui_internal_accessible_text_range* other, int* equal)
{
	int a[2], b[2];
	int result = input_text_peers((xui_input_text_range*)base, other, a, b);
	if ( result == XUI_OK ) *equal = a[0] == b[0] && a[1] == b[1];
	return result;
}

static int input_text_compare_endpoints(xui_internal_accessible_text_range* base, int edge,
	xui_internal_accessible_text_range* other, int peer_edge, int* order)
{
	int a[2], b[2];
	if ( (unsigned)edge > 1 || (unsigned)peer_edge > 1 ) return XUI_ERROR_INVALID_ARGUMENT;
	int result = input_text_peers((xui_input_text_range*)base, other, a, b);
	if ( result == XUI_OK ) *order = (a[edge] > b[peer_edge]) - (a[edge] < b[peer_edge]);
	return result;
}

static void input_text_assign_edge(xui_input_text_range* range, int a, int b, int edge, int at)
{
	if ( edge == XUI_INTERNAL_TEXT_START ) { a = at; if ( b < a ) b = a; }
	else { b = at; if ( a > b ) a = b; }
	input_text_assign(range, a, b);
}

static int input_text_set_endpoint(xui_internal_accessible_text_range* base, int edge,
	xui_internal_accessible_text_range* other, int peer_edge)
{
	xui_input_text_range* range = (xui_input_text_range*)base;
	int a[2], b[2];
	if ( (unsigned)edge > 1 || (unsigned)peer_edge > 1 ) return XUI_ERROR_INVALID_ARGUMENT;
	int result = input_text_peers(range, other, a, b);
	if ( result == XUI_OK ) input_text_assign_edge(range, a[0], a[1], edge, b[peer_edge]);
	return result;
}

static int input_text_step(const xui_input_data_t* data, int unit, int at, bool forward)
{
	const char* text = data->sText;
	int length = data->iTextLength;
	if ( unit == XUI_INTERNAL_TEXT_GRAPHEME )
		return forward ? __xuiInputUtf8Next(text, length, at) : __xuiInputUtf8Prev(text, length, at);
	if ( unit == XUI_INTERNAL_TEXT_WORD )
		return forward ? xuiInternalTextWordNext(text, length, at, XUI_INTERNAL_WORD_NATURAL) :
			xuiInternalTextWordPrev(text, length, at, XUI_INTERNAL_WORD_NATURAL);
	return forward ? length : 0; /* Input has one visual line and one format run. */
}

static int input_text_unit_start(const xui_input_data_t* data, int unit, int at)
{
	if ( unit == XUI_INTERNAL_TEXT_GRAPHEME )
		return at == data->iTextLength ? input_text_step(data, unit, at, false) :
			__xuiInputUtf8Clamp(data->sText, data->iTextLength, at);
	if ( unit == XUI_INTERNAL_TEXT_WORD ) {
		int first, last;
		if ( xuiInternalTextWordRange(data->sText, data->iTextLength, at,
			XUI_INTERNAL_WORD_NATURAL, &first, &last) == XUI_INTERNAL_WORD_TEXT )
			return first;
		return input_text_step(data, unit, at, false);
	}
	return 0;
}

static int input_text_expand(xui_internal_accessible_text_range* base, int unit)
{
	xui_input_text_range* range = (xui_input_text_range*)base;
	xui_input_data_t* data = input_text_data(range);
	if ( !data ) return XUI_ERROR_INVALID_STATE;
	if ( (unsigned)unit > XUI_INTERNAL_TEXT_ALL ) return XUI_ERROR_INVALID_ARGUMENT;
	int first = input_text_unit_start(data, unit, input_text_clamp(data, (uint64_t)range->first));
	input_text_assign(range, first, input_text_step(data, unit, first, true));
	return XUI_OK;
}

static int input_text_move_common(xui_internal_accessible_text_range* base, int edge,
	int unit, int count, int* moved)
{
	xui_input_text_range* range = (xui_input_text_range*)base;
	xui_input_data_t* data = input_text_data(range);
	int a, b, at;
	*moved = 0;
	if ( !data ) return XUI_ERROR_INVALID_STATE;
	if ( (unsigned)unit > XUI_INTERNAL_TEXT_ALL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !count ) return XUI_OK;
	input_text_bounds(data, range, &a, &b);
	at = edge == XUI_INTERNAL_TEXT_END ? b : a;
	if ( edge < 0 && a != b ) at = input_text_unit_start(data, unit, at);
	while ( *moved != count ) {
		int next = input_text_step(data, unit, at, count > 0);
		if ( next == at || (edge < 0 && a != b && next == data->iTextLength) ) break;
		at = next;
		*moved += count > 0 ? 1 : -1;
	}
	if ( *moved ) {
		if ( edge < 0 ) {
			input_text_assign(range, at, a == b ? at : input_text_step(data, unit, at, true));
		} else input_text_assign_edge(range, a, b, edge, at);
	}
	return XUI_OK;
}

static int input_text_move(xui_internal_accessible_text_range* base, int unit, int count, int* moved)
{
	return input_text_move_common(base, -1, unit, count, moved);
}

static int input_text_move_endpoint(xui_internal_accessible_text_range* base, int edge,
	int unit, int count, int* moved)
{
	if ( (unsigned)edge > 1 ) return XUI_ERROR_INVALID_ARGUMENT;
	return input_text_move_common(base, edge, unit, count, moved);
}

static int input_text_find(xui_internal_accessible_text_range* base, const char* needle,
	uint64_t bytes, int backward, int ignore_case, xui_internal_accessible_text_range** out)
{
	xui_input_text_range* range = (xui_input_text_range*)base;
	xui_input_data_t* data = input_text_data(range);
	int a, b, first = -1, last = -1, result = XUI_OK;
	size_t escaped_bytes, offset = 0;
	xregexconfig config;
	*out = NULL;
	if ( !data ) return XUI_ERROR_INVALID_STATE;
	if ( !needle || !bytes || bytes > SIZE_MAX ) return XUI_ERROR_INVALID_ARGUMENT;
	input_text_bounds(data, range, &a, &b);
	if ( a == b ) return XUI_OK;
	char* escaped = xrtRegexEscape((xstrview){needle, (size_t)bytes}, &escaped_bytes);
	if ( !escaped ) return XUI_ERROR_OUT_OF_MEMORY;
	xrtRegexConfigInit(&config);
	if ( ignore_case ) config.Flags |= XREGEX_IGNORE_CASE;
	xregex* regex = xrtRegexCompileConfig((xstrview){escaped, escaped_bytes}, &config);
	xrtFree(escaped);
	if ( !regex ) return XUI_ERROR_INVALID_STATE;
	xregexmatcher* matcher = xrtRegexMatcherCreate(regex);
	xrtRegexRelease(regex);
	if ( !matcher ) return XUI_ERROR_OUT_OF_MEMORY;
	xstrview text = {data->sText + a, (size_t)(b - a)};
	for (;;) {
		xregexcapture match = {0};
		xregexresult state = xrtRegexMatcherFind(matcher, text, offset);
		if ( state == XREGEX_NONE ) break;
		if ( state != XREGEX_MATCH || !xrtRegexMatcherCapture(matcher, 0, &match) ||
		     !match.Matched || match.Span.Begin >= match.Span.End || match.Span.End > text.Size ) {
			result = XUI_ERROR_INVALID_STATE;
			break;
		}
		int start = a + (int)match.Span.Begin, end = a + (int)match.Span.End;
		if ( input_text_clamp(data, (uint64_t)start) == start &&
		     input_text_clamp(data, (uint64_t)end) == end ) {
			first = start;
			last = end;
			if ( !backward ) break;
		}
		/* Advance by a scalar to preserve overlapping matches, even within one grapheme. */
		offset = match.Span.Begin + 1;
		while ( offset < text.Size && ((unsigned char)data->sText[a + offset] & 0xc0) == 0x80 ) ++offset;
		if ( offset >= text.Size ) break;
	}
	xrtRegexMatcherFree(matcher);
	return result == XUI_OK && first >= 0 ? input_text_new(range->owner, first, last, false, out) : result;
}

static xui_rect_t input_text_content(xui_widget widget)
{
	xui_rect_t world = xuiWidgetGetWorldRect(widget), content = xuiWidgetGetContentRect(widget);
	content.fX += world.fX;
	content.fY += world.fY;
	return content;
}

static xui_rect_t input_text_clip(xui_widget widget, xui_rect_t content)
{
	return xuiInternalRectIntersect(content,
		xuiInternalWidgetVisibleWorldRect(widget, xuiWidgetGetWorldRect(widget)));
}

static xui_rect_t input_text_line(xui_widget widget, xui_input_data_t* data,
	xui_font font, xui_rect_t content)
{
	xui_vec2_t size = __xuiInputMeasureCurrent(widget, data, font, data->sText);
	float x = content.fX - data->fScrollX;
	if ( size.fX <= content.fW && data->fScrollX <= 0 )
		x += __xuiInputAlignOffset(data, content.fW, size.fX);
	return (xui_rect_t){x, content.fY + (content.fH - size.fY) * 0.5f, size.fX, size.fY};
}

static double input_text_bidi_origin(xui_input_data_t* data, const xui_input_bidi_layout* bidi,
	xui_rect_t content)
{
	return (double)content.fX - data->fScrollX +
		(data->fScrollX <= 0 ? __xuiInputAlignOffset(data, content.fW, bidi->width) : 0);
}

static int input_text_rects(xui_internal_accessible_text_range* base,
	xui_rect_t* out, uint64_t capacity, uint64_t* count)
{
	xui_input_text_range* range = (xui_input_text_range*)base;
	xui_input_data_t* data = input_text_data(range), resolved;
	xui_widget widget = range->owner->widget;
	xui_call_scope_t scope = {0};
	int a, b;
	*count = 0;
	if ( !data ) return XUI_ERROR_INVALID_STATE;
	input_text_geometry_bounds(data, range, &a, &b);
	if ( a == b || data->bImeComposing ) return XUI_OK;
	xui_rect_t content = input_text_content(widget);
	xui_rect_t clip = input_text_clip(widget, content);
	if ( clip.fW <= 0 || clip.fH <= 0 ) return XUI_OK;
	int result = __xuiInputTextEditBegin(widget, data, &scope);
	if ( result != XUI_OK ) return result;
	__xuiInputResolve(widget, data, &resolved);
	xui_rect_t box = {0};
	if ( resolved.pFont ) {
		xui_rect_t line = input_text_line(widget, data, resolved.pFont, content);
		const xui_input_bidi_layout* bidi = __xuiInputBidiEnsure(widget, data, resolved.pFont, data->sText);
		if ( bidi ) {
			double origin = input_text_bidi_origin(data, bidi, content), left, right;
			int next = 0;
			while ( __xuiInputBidiNextSpan(bidi, a, b, &next, &left, &right) ) {
				left = fmax(clip.fX, origin + left);
				right = fmin((double)clip.fX + clip.fW, origin + right);
				if ( right <= left ) continue;
				xui_rect_t rect = xuiInternalRectIntersect(clip,
					xuiInternalRectFromFloatNearest((float)left, line.fY, (float)(right - left), line.fH));
				if ( rect.fW > 0 && rect.fH > 0 ) {
					if ( *count < capacity ) out[*count] = rect;
					++*count;
				}
			}
		} else {
			float left = __xuiInputMeasurePrefix(widget, data, resolved.pFont, a);
			float right = __xuiInputMeasurePrefix(widget, data, resolved.pFont, b);
			box = xuiInternalRectIntersect(clip,
				(xui_rect_t){line.fX + left, line.fY, right - left, line.fH});
		}
	}
	result = __xuiInputTextEditEnd(widget, data, &scope, XUI_OK);
	if ( result == XUI_OK && !input_text_data(range) ) result = XUI_ERROR_INVALID_STATE;
	if ( result == XUI_OK && box.fW > 0 && box.fH > 0 ) {
		if ( capacity ) *out = box;
		*count = 1;
	}
	return result;
}

static int input_text_visible_range(xui_widget widget, xui_input_data_t* data,
	int after, bool further, int* first, int* last)
{
	xui_input_data_t resolved;
	xui_call_scope_t scope = {0};
	*first = *last = 0;
	if ( further && !data->bMaybeBidi ) return XUI_ERROR_NOT_FOUND;
	if ( !data->iTextLength || data->bImeComposing ) return further ? XUI_ERROR_NOT_FOUND : XUI_OK;
	xui_rect_t content = input_text_content(widget);
	xui_rect_t clip = input_text_clip(widget, content);
	if ( clip.fW <= 0 || clip.fH <= 0 ) return further ? XUI_ERROR_NOT_FOUND : XUI_OK;
	int result = __xuiInputTextEditBegin(widget, data, &scope);
	if ( result != XUI_OK ) return result;
	__xuiInputResolve(widget, data, &resolved);
	bool found = false;
	if ( resolved.pFont ) {
		xui_rect_t line = input_text_line(widget, data, resolved.pFont, content);
		xui_rect_t visible = xuiInternalRectIntersect(clip, line);
		const xui_input_bidi_layout* bidi = __xuiInputBidiEnsure(widget, data, resolved.pFont, data->sText);
		if ( bidi && visible.fH > 0 ) {
			double origin = input_text_bidi_origin(data, bidi, content);
			found = __xuiInputBidiVisible(bidi, clip.fX - origin, (double)clip.fX + clip.fW - origin,
				after, first, last);
		} else if ( !further && visible.fW > 0 && visible.fH > 0 ) {
			float left = visible.fX - line.fX;
			float right = left + visible.fW;
			if ( left > 0 )
				result = __xuiInputTextShapeHitTest(widget, data, resolved.pFont, left, 1, first);
			if ( result == XUI_OK ) *first = __xuiInputUtf8Clamp(data->sText, data->iTextLength, *first);
			if ( result == XUI_OK && right < line.fW ) {
				result = __xuiInputTextShapeHitTest(widget, data, resolved.pFont,
					nextafterf(right, left), 1, last);
				if ( result == XUI_OK )
					*last = __xuiInputUtf8Next(data->sText, data->iTextLength, *last);
			} else if ( result == XUI_OK ) *last = data->iTextLength;
		}
	}
	if ( further && !found ) result = XUI_ERROR_NOT_FOUND;
	return __xuiInputTextEditEnd(widget, data, &scope, result);
}

static int input_text_select(xui_internal_accessible_text_range* base)
{
	xui_input_text_range* range = (xui_input_text_range*)base;
	xui_input_data_t* data = input_text_data(range);
	xui_widget widget = range->owner->widget;
	int a, b;
	if ( !data ) return XUI_ERROR_INVALID_STATE;
	if ( data->bImeComposing || !xuiInternalAccessibilityCanAct(widget) )
		return XUI_ERROR_UNSUPPORTED;
	input_text_geometry_bounds(data, range, &a, &b);
	uint32_t version = data->iTextVersion;
	int result = xuiWidgetPerformAccessibleSelection(widget, 1, a, b);
	if ( result == XUI_OK && range->point && a == b && (data = input_text_data(range)) != NULL &&
	     data->iTextVersion == version && data->iSelectStart == a && data->iSelectEnd == b &&
	     data->bCaretTrailing != range->trailing ) {
		data->bCaretTrailing = range->trailing;
		result = __xuiInputSyncCursor(widget, data);
	}
	return result;
}

static int input_text_scroll(xui_internal_accessible_text_range* base, int align_top)
{
	xui_input_text_range* range = (xui_input_text_range*)base;
	xui_input_data_t* data = input_text_data(range), resolved;
	xui_widget widget = range->owner->widget;
	xui_call_scope_t scope = {0};
	int first, last;
	if ( !data ) return XUI_ERROR_INVALID_STATE;
	if ( data->bImeComposing || !xuiInternalAccessibilityCanAct(widget) ) return XUI_ERROR_UNSUPPORTED;
	xui_rect_t content = input_text_content(widget);
	xui_rect_t clip = input_text_clip(widget, content);
	if ( clip.fW <= 0 || clip.fH <= 0 ) return XUI_OK;
	input_text_geometry_bounds(data, range, &first, &last);
	int result = __xuiInputTextEditBegin(widget, data, &scope);
	if ( result != XUI_OK ) return result;
	__xuiInputResolve(widget, data, &resolved);
	if ( resolved.pFont ) {
		float width = __xuiInputMeasureCurrent(widget, data, resolved.pFont, data->sText).fX;
		const xui_input_bidi_layout* bidi = __xuiInputBidiEnsure(widget, data, resolved.pFont, data->sText);
		float left, right;
		if ( bidi ) {
			int next = 0;
			double x, y;
			left = (float)__xuiInputBidiCaretX(bidi, first, range->point && range->trailing);
			right = left + 1;
			if ( __xuiInputBidiNextSpan(bidi, first, last, &next, &x, &y) ) {
				left = (float)x;
				right = (float)y;
				while ( __xuiInputBidiNextSpan(bidi, first, last, &next, &x, &y) ) right = (float)y;
			}
		} else {
			float a = __xuiInputMeasurePrefix(widget, data, resolved.pFont, first);
			float b = __xuiInputMeasurePrefix(widget, data, resolved.pFont, last);
			left = a;
			right = first == last ? a + 1 : b;
		}
		float view_left = clip.fX - content.fX, view_right = view_left + clip.fW;
		float scroll = data->fScrollX;
		/* A single line has no vertical choice. For a range wider than the
		 * viewport, show its leading or trailing edge instead. */
		if ( right - left > clip.fW ) scroll = align_top ? left - view_left : right - view_right;
		else if ( left < scroll + view_left ) scroll = left - view_left;
		else if ( right > scroll + view_right ) scroll = right - view_right;
		scroll = __xuiInputClampTextScroll(scroll, width, content.fW);
		if ( scroll != data->fScrollX && input_text_data(range) ) {
			data->fScrollX = scroll;
			data->bAccessibleScroll = true;
			result = __xuiInputInvalidatePaint(widget);
		}
	}
	return __xuiInputTextEditEnd(widget, data, &scope, result);
}

static const xui_internal_accessible_text_ops g_xuiInputTextOps = {
	.retain = input_text_retain, .release = input_text_release, .clone = input_text_clone,
	.getOffsets = input_text_offsets, .setOffsets = input_text_set_offsets, .getText = input_text_get,
	.getRects = input_text_rects, .select = input_text_select, .scrollIntoView = input_text_scroll,
	.compare = input_text_compare, .compareEndpoints = input_text_compare_endpoints,
	.setEndpoint = input_text_set_endpoint, .findText = input_text_find, .expand = input_text_expand,
	.move = input_text_move, .moveEndpoint = input_text_move_endpoint
};

static int __xuiInputCreateTextRange(xui_widget widget, uint64_t id,
	const xui_internal_accessible_text_request* request, xui_internal_accessible_text_range** out)
{
	xui_input_data_t* data = __xuiInputGetData(widget);
	int a = 0, b;
	bool trailing = false;
	if ( !data || id != 1 ) return XUI_ERROR_UNSUPPORTED;
	if ( data->bPassword ) return XUI_ERROR_INVALID_STATE;
	b = data->iTextLength;
	switch ( request->kind ) {
	case XUI_INTERNAL_TEXT_DOCUMENT: break;
	case XUI_INTERNAL_TEXT_SELECTION: __xuiInputSelectionRange(data, &a, &b); break;
	case XUI_INTERNAL_TEXT_CARET: a = b = data->iCursor; trailing = data->bCaretTrailing; break;
	case XUI_INTERNAL_TEXT_VISIBLE:
	case XUI_INTERNAL_TEXT_VISIBLE_NEXT: {
		bool further = request->kind == XUI_INTERNAL_TEXT_VISIBLE_NEXT;
		if ( further && request->child >= (uint64_t)data->iTextLength ) return XUI_ERROR_NOT_FOUND;
		int result = input_text_visible_range(widget, data, further ? (int)request->child : 0, further, &a, &b);
		if ( result != XUI_OK ) return result;
		if ( !__xuiInputAlive(widget->pContext, widget, data) || data->bPassword )
			return XUI_ERROR_INVALID_STATE;
		break;
	}
	case XUI_INTERNAL_TEXT_POINT: {
		xui_rect_t world = xuiWidgetGetWorldRect(widget);
		xui_rect_t visible = input_text_clip(widget, input_text_content(widget));
		xui_call_scope_t scope = {0};
		if ( !isfinite(request->x) || !isfinite(request->y) ) return XUI_ERROR_INVALID_ARGUMENT;
		if ( data->bImeComposing ) return XUI_ERROR_UNSUPPORTED;
		int result = __xuiInputTextEditBegin(widget, data, &scope);
		if ( result != XUI_OK ) return result;
		double x = visible.fW > 0 && visible.fH > 0 ?
			fmax(visible.fX, fmin((double)visible.fX + visible.fW, request->x)) : world.fX;
		a = __xuiInputCursorFromPoint(widget, data, (float)(x - world.fX), &trailing);
		a = b = __xuiInputUtf8Clamp(data->sText, data->iTextLength, a);
		result = __xuiInputTextEditEnd(widget, data, &scope, XUI_OK);
		if ( result != XUI_OK ) return result;
		if ( !__xuiInputAlive(widget->pContext, widget, data) || data->bPassword )
			return XUI_ERROR_INVALID_STATE;
		break;
	}
	default: return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( !data->pAccessibleText ) {
		xui_input_text_owner* owner = malloc(sizeof(*owner));
		if ( !owner ) return XUI_ERROR_OUT_OF_MEMORY;
		atomic_init(&owner->refs, 1);
		atomic_init(&owner->locked, false);
		owner->widget = widget;
		owner->ranges = NULL;
		data->pAccessibleText = owner;
	}
	int result = input_text_new(data->pAccessibleText, a, b, request->kind == XUI_INTERNAL_TEXT_DOCUMENT, out);
	if ( result == XUI_OK && (request->kind == XUI_INTERNAL_TEXT_POINT || request->kind == XUI_INTERNAL_TEXT_CARET) ) {
		xui_input_text_range* point = (xui_input_text_range*)*out;
		point->point = true;
		point->trailing = trailing;
	}
	return result;
}

static int __xuiInputAccessibleNode(xui_widget pWidget, xui_accessible_node_t* pNode)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	(void)xuiInternalAccessibilityEditNode(pWidget, pNode);
	pNode->sName = pData->sPlaceholder;
	if ( pData->bPassword ) {
		pNode->iState |= XUI_ACCESSIBLE_STATE_PROTECTED;
		pNode->sValue = NULL;
		pNode->iTextStart = pNode->iTextEnd = 0;
	} else pNode->iState |= XUI_ACCESSIBLE_STATE_SELECTABLE;
	return XUI_OK;
}

static const xui_internal_accessibility_adapter_t g_xuiInputAccessible = {
	.getNode = __xuiInputAccessibleNode, .performAction = xuiInternalAccessibilityEditAction,
	.createTextRange = __xuiInputCreateTextRange
};

static int __xuiInputDestroyPrepare(xui_widget widget,void* raw,bool* complete)
{
    if(!complete)return XUI_ERROR_INVALID_ARGUMENT;
    *complete=false;xui_input_data_t* data=raw;
    if(data->bTextUpdating || data->bDecorationUpdating)return XUI_STATUS_DEFERRED;
    data->bTextUpdating=1;
    xui_cleanup_receipt_t receipt={0};xuiInternalCleanupStart(&receipt,XUI_OK);
    bool shapeConsumed=false,called=false,chunkComplete=false,waiting=false;
    int status=xuiInternalTextShapeFreeOutcome(&data->tTextShape,&shapeConsumed,&called);
    if(!shapeConsumed && !called && (status==XUI_ERROR_BUSY || status==XUI_STATUS_DEFERRED))waiting=true;
    else if(called)xuiInternalContextCleanupOutcome(widget->pContext,status,&receipt.status,&receipt.error);
    else xuiInternalCleanupAdd(&receipt,status);
    __xuiInputBidiCleanup(widget,data,&receipt,true);
    status=xuiInternalTextChunkCacheDestroyPrepare(widget->pContext,&data->tTextChunks,&chunkComplete);
    if(status==XUI_STATUS_DEFERRED)waiting=true;
    else xuiInternalCleanupAdd(&receipt,status);
    if(shapeConsumed){
        xrtFree(data->pTextShapeAdvances);data->pTextShapeAdvances=NULL;data->pTextShapeFont=NULL;
        data->bTextShapeValid=0;data->iTextShapeVersion=data->iTextShapeDpiGeneration=0;
    }
    *complete=shapeConsumed && chunkComplete && !data->pBidiLayout;data->bTextUpdating=0;
    status=xuiInternalCleanupEnd(NULL,&receipt);
    return status!=XUI_OK ? status:(waiting || !*complete) ? XUI_STATUS_DEFERRED:XUI_OK;
}
static int __xuiInputDestroyReady(xui_widget widget,const void* raw)
{
    const xui_input_data_t* data=raw;bool managed=widget->pContext->pOwnedProxy!=NULL;
    if(data->bTextUpdating || data->bDecorationUpdating)return XUI_ERROR_BUSY;
    int status=xuiInternalTextShapeReady(&data->tTextShape,managed);
    if(status==XUI_OK)status=__xuiInputBidiReady(data->pBidiLayout,managed);
    return status!=XUI_OK ? status:xuiInternalTextChunkCacheReady(&data->tTextChunks,managed);
}
static bool __xuiInputTraceOwnership(xui_widget widget,const void* raw,xrtownershipvisitor visit,void* user)
{
    (void)widget;const xui_input_data_t* data=raw;
    const xui_input_decoration heads[]={data->pLeadingDecoration,data->pTrailingDecoration};
    for (unsigned side=0;side<sizeof(heads)/sizeof(heads[0]);++side) {
        for (xui_input_decoration deco=heads[side];deco;deco=deco->pNext) {
            if (deco->bOwnsSurface && !visit(xuiSurfaceOwnership(deco->pSurface),user))return false;
            if (deco->pCallbackOwner && deco->pCallbackOwner->tOwner.tReference.Data &&
                !visit(deco->pCallbackOwner->tOwner.tReference,user))return false;
        }
    }
    const xui_input_bidi_layout* bidi = data->pBidiLayout;
    for (int i=0;bidi && i<bidi->count;++i)
        if(!xuiInternalTextShapeTraceOwnership(&bidi->runs[i].shape,visit,user))return false;
    return xuiInternalTextShapeTraceOwnership(&data->tTextShape,visit,user) &&
        xuiInternalTextChunkCacheTraceOwnership(&data->tTextChunks,visit,user);
}
XUI_API xui_widget_type xuiInputGetType(xui_context pContext)
{
	xui_widget_type_desc_t tDesc;
	xui_widget_type pType;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return NULL;
	}
	pType = xuiWidgetFindType(pContext, "input");
	if ( pType != NULL ) {
		__xuiInputRegisterStyleProperties(pContext, pType);
		return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "input";
	tDesc.pParent = xuiWidgetGetBaseType();
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY;
	tDesc.iTypeDataSize = sizeof(xui_input_data_t);
	tDesc.onInit = __xuiInputInit;
	tDesc.onDestroy = __xuiInputDestroy;
	tDesc.onContentMeasure = __xuiInputContentMeasure;
	tDesc.onCacheRender = __xuiInputCacheRender;
	tDesc.onQueryCursor = __xuiInputQueryCursor;
	__xuiInputDefaultLayout(&tDesc.tLayout);
	__xuiInputDefaultCachePolicy(&tDesc.tCachePolicy);
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) {
		return NULL;
	}
	__xuiInputRegisterStyleProperties(pContext, pType);
	pType->pAccessibleAdapter = &g_xuiInputAccessible;
	    static const size_t fontOffsets[]={offsetof(xui_input_data_t,pFont)};
    pType->onTraceOwnership=__xuiInputTraceOwnership;pType->onDestroyReady=__xuiInputDestroyReady;pType->onDestroyPrepare=__xuiInputDestroyPrepare;
    pType->pFontOffsets=fontOffsets;pType->iFontSlotCount=sizeof(fontOffsets)/sizeof(fontOffsets[0]);
	pType->iDefaultFontSlot = 1;
    return pType;
}

static int __xuiInputCreateWithOwner(xui_context pContext, xui_widget* ppWidget, const xui_input_desc_t* pDesc,xui_widget pNativeOwner)
{
	xui_widget_type pType;

	if ( ppWidget == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*ppWidget = NULL;
	if ( !__xuiInputDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	pType = xuiInputGetType(pContext);
	if ( pType == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	return (pNativeOwner ? xuiInternalWidgetCreatePart(pNativeOwner,pType,ppWidget,pDesc) : xuiWidgetCreateTyped(pContext,pType,ppWidget,pDesc));
}

XUI_API int xuiInputCreate(xui_context pContext, xui_widget* ppWidget, const xui_input_desc_t* pDesc)
{return __xuiInputCreateWithOwner(pContext,ppWidget,pDesc,NULL);}
int xuiInternalInputCreatePart(xui_widget pOwner,xui_widget* ppWidget,const xui_input_desc_t* pDesc)
{
    if(ppWidget)*ppWidget=NULL;
    if(!xuiInternalWidgetIsValid(pOwner) || !ppWidget)return XUI_ERROR_INVALID_ARGUMENT;
    xui_context context=xuiWidgetGetContext(pOwner);
    xuiInternalOperationEnter(context);
    int status=__xuiInputCreateWithOwner(context,ppWidget,pDesc,pOwner);
    xuiInternalOperationLeave(context);
    return status;
}


XUI_API int xuiInputSetChangeOwned(xui_widget pWidget, xui_input_change_proc onChange, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pWidget, &pData->onChange, onChange != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onChange = onChange;
	pData->pChangeUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiInputSetChange(xui_widget pWidget, xui_input_change_proc onChange, void* pUser)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onChange) )
		return xuiInputSetChangeOwned(pWidget, onChange, pUser, NULL);
	pData->onChange = onChange;
	pData->pChangeUser = pUser;
	return XUI_OK;
}

XUI_API int xuiInputSetText(xui_widget pWidget, const char* sText)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiInputSetTextInternal(pWidget, pData, sText, 0, 0);
}

int xuiInternalInputSetTextChanging(xui_widget pWidget, xui_internal_input_text_changing_proc onChanging)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pData->onTextChanging = onChanging;
	return XUI_OK;
}

XUI_API const char* xuiInputGetText(xui_widget pWidget)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	return (pData != NULL && pData->sText != NULL) ? pData->sText : "";
}

XUI_API int xuiInputSetPlaceholder(xui_widget pWidget, const char* sText)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = __xuiInputStringSet(&pData->sPlaceholder, &pData->iPlaceholderCapacity, sText);
	if ( iRet != XUI_OK ) return iRet;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	return __xuiInputInvalidatePaint(pWidget);
}

XUI_API const char* xuiInputGetPlaceholder(xui_widget pWidget)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	return (pData != NULL && pData->sPlaceholder != NULL) ? pData->sPlaceholder : "";
}

static int __xuiInputImplSetFont(xui_widget pWidget, xui_input_data_t* pData, xui_font pFont)
{
	const uint32_t iDirtyFlags = XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	xui_font_slot_update_t tUpdate = {0};
	xui_context pContext = pWidget->pContext;
	xui_font pDefault;
	xui_widget pMenu;
	int bChanged;
	int iRet;

	iRet = xuiInternalFontSlotPrepare(pContext, &pData->pFont, pFont,
		pWidget->bTypeInitialized != 0, false, &tUpdate);
	if ( iRet != XUI_OK ) return iRet;
	tUpdate.widget = pWidget;
	pDefault = pContext->pDefaultFont;
	bChanged = (pData->pFont != NULL ? pData->pFont : pDefault) != (pFont != NULL ? pFont : pDefault);
	if ( bChanged ) {
		iRet = __xuiInputTextShapeDirty(pWidget, pData);
		if ( iRet != XUI_OK ) return xuiInternalFontSlotEnd(&tUpdate, false, iRet);
	}
	iRet = xuiInternalFontSlotPublish(&tUpdate);
	if ( iRet != XUI_OK ) return xuiInternalFontSlotEnd(&tUpdate, false, iRet);
	pMenu = pData->pMenu;
	if ( pMenu != NULL ) {
		iRet = xuiMenuSetFont(pMenu, pFont);
		if ( iRet != XUI_OK ) {
			/* A failure retiring the old Menu font can arrive after publication. */
			if ( !xuiInternalWidgetIsValid(pMenu) || xuiInternalMenuGetFontOverride(pMenu) != pFont )
				return xuiInternalFontSlotEnd(&tUpdate, false, iRet);
			if ( bChanged && xuiInternalWidgetIsValid(pWidget) ) {
				xerror* pError = xrtTakeError();
				(void)xuiWidgetInvalidate(pWidget, iDirtyFlags);
				xrtSetErrorTake(pError);
			}
			return xuiInternalFontSlotEnd(&tUpdate, true, iRet);
		}
	}
	if ( bChanged ) iRet = __xuiInputInvalidateText(pWidget);
	return xuiInternalFontSlotEnd(&tUpdate, true, iRet);
}

XUI_API int xuiInputSetFont(xui_widget pWidget,xui_font pFont)
{
    xui_input_data_t* pData=__xuiInputGetData(pWidget);if(!pData)return XUI_ERROR_INVALID_ARGUMENT;
    if(pData->pFont==pFont)return XUI_OK;
    xui_call_scope_t scope={0};int status=__xuiInputTextEditBegin(pWidget,pData,&scope);if(status!=XUI_OK)return status;
    status=__xuiInputImplSetFont(pWidget,pData,pFont);
    return __xuiInputTextEditEnd(pWidget,pData,&scope,status);
}

XUI_API xui_font xuiInputGetFont(xui_widget pWidget)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	return (pData != NULL) ? __xuiInputBaseFont(pWidget, pData) : NULL;
}

xui_font xuiInternalInputGetFontOverride(xui_widget pWidget)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	return pData != NULL ? pData->pFont : NULL;
}

static int __xuiInputImplSetMaxLength(xui_widget pWidget, int iMaxLength)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	int iOldMaxLength;
	int iOldTextLength;
	int iRet;
	if ( (pData == NULL) || (iMaxLength < 0) ) return XUI_ERROR_INVALID_ARGUMENT;
	iOldMaxLength = pData->iMaxLength;
	if ( iOldMaxLength == iMaxLength ) return XUI_OK;
	iOldTextLength = pData->iTextLength;
    iRet=__xuiInputImplAssignTextBytes(pWidget,pData,pData->sText,pData->iTextLength,iMaxLength);
    if(iRet!=XUI_OK)return iRet;
    pData->iMaxLength=iMaxLength;
	__xuiInputHistoryClear(pData);
	if ( pData->iTextLength != iOldTextLength ) {
		__xuiInputImeReset(pData);
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	}
	return __xuiInputInvalidateText(pWidget);
}

XUI_API int xuiInputGetMaxLength(xui_widget pWidget)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	return (pData != NULL) ? pData->iMaxLength : 0;
}

XUI_API int xuiInputSetTextAlign(xui_widget pWidget, int iAlign)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	if ( (pData == NULL) || !__xuiInputAlignValid(iAlign) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData->iTextAlign = iAlign;
	return __xuiInputInvalidatePaint(pWidget);
}

XUI_API int xuiInputGetTextAlign(xui_widget pWidget)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	return (pData != NULL) ? pData->iTextAlign : XUI_INPUT_ALIGN_LEFT;
}

static int __xuiInputImplSetPassword(xui_widget pWidget,xui_input_data_t* pData,int bPassword)
{
	int bChanged;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_context pContext = xuiWidgetGetContext(pWidget);
	bChanged = pData->bPassword != (bPassword != 0);
    if(bChanged){int status=__xuiInputTextShapeDirty(pWidget,pData);if(status!=XUI_OK)return status;}
	pData->bPassword = (bPassword != 0);
	if ( bChanged ) {
		pData->bAccessibleScroll = false;
		if ( pData->bPassword ) __xuiInputRevokeAccessibleText(pData);
		if ( pData->bPassword && pData->bImeComposing ) __xuiInputImeReset(pData);
	}
	__xuiInputSyncImeMode(pWidget, pData);
	if ( !__xuiInputAlive(pContext, pWidget, pData) ) return XUI_OK;
	if ( bChanged ) {
#if defined(_WIN32)
		xuiInternalNativeAccessibilityTrackPassword(pWidget, !pData->bPassword);
#endif
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	}
	return __xuiInputInvalidatePaint(pWidget);
}

XUI_API int xuiInputSetPassword(xui_widget pWidget,int bPassword)
{
    xui_input_data_t* pData=__xuiInputGetData(pWidget);xui_call_scope_t scope={0};
    int status=__xuiInputTextEditBegin(pWidget,pData,&scope);if(status!=XUI_OK)return status;
    status=__xuiInputImplSetPassword(pWidget,pData,bPassword);
    return __xuiInputTextEditEnd(pWidget,pData,&scope,status);
}

XUI_API int xuiInputIsPassword(xui_widget pWidget)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	return (pData != NULL) ? pData->bPassword : 0;
}

XUI_API int xuiInputSetReadonly(xui_widget pWidget, int bReadonly)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	xui_call_scope_t tScope = {0};
	xui_context pContext;
	int bOldReadonly;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bReadonly = bReadonly != 0;
	bOldReadonly = pData->bReadonly;
	if ( bOldReadonly == bReadonly ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	iRet = xuiCallScopeBegin(pContext, &tScope);
	if ( iRet != XUI_OK ) return iRet;
#if defined(_WIN32)
	const bool bOuter = !pData->bTrackingReadonly;
	pData->bTrackingReadonly = true;
#endif
	pData->bReadonly = bReadonly;
	if ( pData->bReadonly ) {
		iRet = __xuiInputCancelPointer(pWidget, pData);
	}
	if ( __xuiInputAlive(pContext, pWidget, pData) ) {
		if ( iRet != XUI_OK ) pData->bReadonly = bOldReadonly;
#if defined(_WIN32)
		if ( bOuter ) {
			pData->bTrackingReadonly = false;
			if ( pData->bReadonly != bOldReadonly )
				xuiInternalNativeAccessibilityTrackValueReadonly(pWidget, bOldReadonly != 0);
		}
#endif
		if ( iRet == XUI_OK ) {
			if ( bReadonly ) {
				pData->pHoverDecoration = NULL;
				if ( pData->bImeComposing ) __xuiInputImeReset(pData);
			}
			__xuiInputSyncImeMode(pWidget, pData);
			xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
			iRet = __xuiInputInvalidatePaint(pWidget);
		}
	}
	return xuiInternalCallScopeEndRestored(&tScope, iRet, xrtTakeError());
}

XUI_API int xuiInputIsReadonly(xui_widget pWidget)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	return (pData != NULL) ? pData->bReadonly : 0;
}

XUI_API int xuiInputSetError(xui_widget pWidget, int bError)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	int bNewError;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bNewError = (bError != 0);
	if ( pData->bError == bNewError ) return XUI_OK;
	pData->bError = bNewError;
	iRet = __xuiInputInvalidatePaint(pWidget);
	if ( iRet != XUI_OK ) return iRet;
	(void)xuiInternalEditEmit(pWidget, XUI_EDIT_EVENT_VALIDATION_CHANGED,
		pData->sText, pData->iSelectStart, pData->iSelectEnd, 0, 0, !pData->bError);
	return XUI_OK;
}

XUI_API int xuiInputGetError(xui_widget pWidget)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	return (pData != NULL) ? pData->bError : 0;
}

XUI_API int xuiInputSetSelection(xui_widget pWidget, int iStart, int iEnd)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	int iRet;
	int iOldStart;
	int iOldEnd;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pData->bUndoInsertGroup = 0;
	pData->iUndoInsertEnd = 0;
	iOldStart = pData->iSelectStart;
	iOldEnd = pData->iSelectEnd;
	iRet = __xuiInputSetSelectionData(pData, iStart, iEnd);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiInputSyncCursor(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	if ( pData->iSelectStart != iOldStart || pData->iSelectEnd != iOldEnd ) {
		(void)xuiInternalEditEmit(pWidget, XUI_EDIT_EVENT_SELECTION_CHANGED,
			pData->sText, pData->iSelectStart, pData->iSelectEnd, 0, 0, !pData->bError);
	}
	return XUI_OK;
}

XUI_API int xuiInputGetSelection(xui_widget pWidget, int* pStart, int* pEnd)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiInputSelectionRange(pData, pStart, pEnd);
	return XUI_OK;
}

XUI_API int xuiInputSelectAll(xui_widget pWidget)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiInputSetSelection(pWidget, 0, pData->iTextLength);
}

XUI_API int xuiInputHasSelection(xui_widget pWidget)
{
	return __xuiInputHasSelectionData(__xuiInputGetData(pWidget));
}

XUI_API int xuiInputCopy(xui_widget pWidget)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiInputCopySelection(pWidget, pData);
}

XUI_API int xuiInputCut(xui_widget pWidget)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->bReadonly || pData->bPassword ) return XUI_OK;
	(void)__xuiInputCopySelection(pWidget, pData);
	return xuiInputDeleteSelection(pWidget);
}

XUI_API int xuiInputPaste(xui_widget pWidget)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiInputPasteClipboard(pWidget, pData);
}

XUI_API int xuiInputDeleteSelection(xui_widget pWidget)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	int iStart;
	int iEnd;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->bReadonly || !__xuiInputHasSelectionData(pData) ) return XUI_OK;
	__xuiInputSelectionRange(pData, &iStart, &iEnd);
	return __xuiInputDeleteRange(pWidget, pData, iStart, iEnd, 1, 1);
}

static int __xuiInputApplyHistoryState(xui_widget pWidget,
	xui_input_data_t* pData, const xui_input_history_t* pState, int bRedo)
{
	const char* sInsert;
	int iRemoveLength;
	int iInsertLength;
	int iOldEnd;
	int iNewLength;
	int iLen;
	int iRet;

	if ( pWidget == NULL || pData == NULL || pState == NULL || pData->sText == NULL )
		return XUI_ERROR_INVALID_ARGUMENT;
	iRemoveLength = bRedo ? pState->iRemovedLength : pState->iInsertedLength;
	iInsertLength = bRedo ? pState->iInsertedLength : pState->iRemovedLength;
	sInsert = bRedo ? pState->sInserted : pState->sRemoved;
	if ( pState->iStart < 0 || iRemoveLength < 0 || iInsertLength < 0 ||
	     pState->iStart > pData->iTextLength ||
	     iRemoveLength > pData->iTextLength - pState->iStart ||
	     (iInsertLength > 0 && sInsert == NULL) ) return XUI_ERROR_INVALID_STATE;
	if ( iInsertLength > INT_MAX - 1 - (pData->iTextLength - iRemoveLength) )
		return XUI_ERROR_INVALID_STATE;
	iNewLength = pData->iTextLength - iRemoveLength + iInsertLength;
	iRet = __xuiInputTextReserve(&pData->sText, &pData->iTextCapacity,
		iNewLength + 1);
	if ( iRet != XUI_OK ) return iRet;
	iOldEnd = pState->iStart + iRemoveLength;
	__xuiInputTextChanging(pWidget, pData, pState->iStart, iRemoveLength, sInsert, iInsertLength);
	if ( pState->iMoveLength > 0 )
		__xuiInputTrackTextMove(pData, bRedo ? pState->iMoveStart : pState->iMoveDestination,
			pState->iMoveLength, bRedo ? pState->iMoveDestination : pState->iMoveStart);
	else
		__xuiInputTrackTextEdit(pData, pState->iStart, iRemoveLength, sInsert, iInsertLength);
	memmove(pData->sText + pState->iStart + iInsertLength,
		pData->sText + iOldEnd,
		(size_t)(pData->iTextLength - iOldEnd + 1));
	if ( iInsertLength > 0 ) memcpy(pData->sText + pState->iStart,
		sInsert, (size_t)iInsertLength);
	pData->iTextLength = iNewLength;
	__xuiInputTextShapePatch(pWidget, pData, pState->iStart,
		iOldEnd, pState->iStart + iInsertLength);
	iLen = pData->iTextLength;
	pData->iCursor = __xuiInputUtf8Clamp(pData->sText, iLen,
		bRedo ? pState->iAfterCursor : pState->iBeforeCursor);
	pData->iSelectStart = __xuiInputUtf8Clamp(pData->sText, iLen,
		bRedo ? pState->iAfterSelectStart : pState->iBeforeSelectStart);
	pData->iSelectEnd = __xuiInputUtf8Clamp(pData->sText, iLen,
		bRedo ? pState->iAfterSelectEnd : pState->iBeforeSelectEnd);
	pData->iAnchor = pData->iSelectStart;
	pData->fScrollX = bRedo ? pState->fAfterScrollX : pState->fBeforeScrollX;
	pData->bCaretTrailing = bRedo ? pState->bAfterCaretTrailing : pState->bBeforeCaretTrailing;
	pData->bUndoInsertGroup = 0;
	pData->iUndoInsertEnd = 0;
	__xuiInputUpdateTextScroll(pWidget, pData, 1);
	return XUI_OK;
}

static int __xuiInputNotifyHistoryChange(xui_widget pWidget,xui_input_data_t* pData)
{
    int status=__xuiInputInvalidateCommittedEdit(pWidget,pData);
    if(status!=XUI_OK)return status;
    /* History and text are committed before notifying. A handler may close
     * the widget or context, and the calling scope still owns cleanup. */
    __xuiInputNotifyChange(pWidget,pData);
    return XUI_OK;
}

static int __xuiInputImplUndo(xui_widget pWidget)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	xui_input_history_t tUndo;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !pData->bCanUndo ) return XUI_OK;
    iRet=__xuiInputPrepareTextEdit(pWidget,pData,pData->tUndo.iStart,
        pData->tUndo.iStart+pData->tUndo.iInsertedLength,pData->tUndo.iStart+pData->tUndo.iRemovedLength);
    if(iRet!=XUI_OK)return iRet;
	tUndo = pData->tUndo;
	memset(&pData->tUndo, 0, sizeof(pData->tUndo));
	pData->bCanUndo = 0;
	iRet = __xuiInputApplyHistoryState(pWidget, pData, &tUndo, 0);
	if ( iRet == XUI_OK ) {
		__xuiInputHistoryFree(&pData->tRedo);
		pData->tRedo = tUndo;
		memset(&tUndo, 0, sizeof(tUndo));
		pData->bCanRedo = 1;
	} else {
		pData->tUndo = tUndo;
		memset(&tUndo, 0, sizeof(tUndo));
		pData->bCanUndo = 1;
	}
	__xuiInputHistoryFree(&tUndo);
	if ( iRet != XUI_OK ) return iRet;
	return __xuiInputNotifyHistoryChange(pWidget,pData);
}

static int __xuiInputImplRedo(xui_widget pWidget)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	xui_input_history_t tRedo;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !pData->bCanRedo ) return XUI_OK;
    iRet=__xuiInputPrepareTextEdit(pWidget,pData,pData->tRedo.iStart,
        pData->tRedo.iStart+pData->tRedo.iRemovedLength,pData->tRedo.iStart+pData->tRedo.iInsertedLength);
    if(iRet!=XUI_OK)return iRet;
	tRedo = pData->tRedo;
	memset(&pData->tRedo, 0, sizeof(pData->tRedo));
	pData->bCanRedo = 0;
	iRet = __xuiInputApplyHistoryState(pWidget, pData, &tRedo, 1);
	if ( iRet == XUI_OK ) {
		__xuiInputHistoryFree(&pData->tUndo);
		pData->tUndo = tRedo;
		memset(&tRedo, 0, sizeof(tRedo));
		pData->bCanUndo = 1;
	} else {
		pData->tRedo = tRedo;
		memset(&tRedo, 0, sizeof(tRedo));
		pData->bCanRedo = 1;
	}
	__xuiInputHistoryFree(&tRedo);
	if ( iRet != XUI_OK ) return iRet;
	return __xuiInputNotifyHistoryChange(pWidget,pData);
}

XUI_API int xuiInputCanUndo(xui_widget pWidget)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	return (pData != NULL) ? pData->bCanUndo : 0;
}

XUI_API int xuiInputCanRedo(xui_widget pWidget)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	return (pData != NULL) ? pData->bCanRedo : 0;
}

XUI_API int xuiInputSetColors(xui_widget pWidget, uint32_t iBackground, uint32_t iText, uint32_t iBorder, uint32_t iFocus)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pData->iBackgroundColor = iBackground;
	pData->iHoverBackgroundColor = iBackground;
	pData->iTextColor = iText;
	pData->iBorderColor = iBorder;
	pData->iHoverBorderColor = iFocus;
	pData->iFocusBorderColor = iFocus;
	return __xuiInputInvalidatePaint(pWidget);
}

XUI_API int xuiInputGetColors(xui_widget pWidget, uint32_t* pBackground, uint32_t* pText, uint32_t* pBorder, uint32_t* pFocus)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pBackground != NULL ) *pBackground = pData->iBackgroundColor;
	if ( pText != NULL ) *pText = pData->iTextColor;
	if ( pBorder != NULL ) *pBorder = pData->iBorderColor;
	if ( pFocus != NULL ) *pFocus = pData->iFocusBorderColor;
	return XUI_OK;
}

XUI_API int xuiInputSetErrorColors(xui_widget pWidget, uint32_t iBackground, uint32_t iBorder)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pData->iErrorBackgroundColor = iBackground;
	pData->iErrorBorderColor = iBorder;
	return __xuiInputInvalidatePaint(pWidget);
}

XUI_API int xuiInputGetErrorColors(xui_widget pWidget, uint32_t* pBackground, uint32_t* pBorder)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pBackground != NULL ) *pBackground = pData->iErrorBackgroundColor;
	if ( pBorder != NULL ) *pBorder = pData->iErrorBorderColor;
	return XUI_OK;
}

XUI_API int xuiInputSetExtendedColors(xui_widget pWidget, uint32_t iPlaceholder, uint32_t iDisabledText, uint32_t iHoverBackground, uint32_t iDisabledBackground, uint32_t iHoverBorder, uint32_t iSelection, uint32_t iCursor)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pData->iPlaceholderColor = iPlaceholder;
	pData->iDisabledTextColor = iDisabledText;
	pData->iHoverBackgroundColor = iHoverBackground;
	pData->iDisabledBackgroundColor = iDisabledBackground;
	pData->iHoverBorderColor = iHoverBorder;
	pData->iSelectionColor = iSelection;
	pData->iCursorColor = iCursor;
	return __xuiInputInvalidatePaint(pWidget);
}

XUI_API int xuiInputGetExtendedColors(xui_widget pWidget, uint32_t* pPlaceholder, uint32_t* pDisabledText, uint32_t* pHoverBackground, uint32_t* pDisabledBackground, uint32_t* pHoverBorder, uint32_t* pSelection, uint32_t* pCursor)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pPlaceholder != NULL ) *pPlaceholder = pData->iPlaceholderColor;
	if ( pDisabledText != NULL ) *pDisabledText = pData->iDisabledTextColor;
	if ( pHoverBackground != NULL ) *pHoverBackground = pData->iHoverBackgroundColor;
	if ( pDisabledBackground != NULL ) *pDisabledBackground = pData->iDisabledBackgroundColor;
	if ( pHoverBorder != NULL ) *pHoverBorder = pData->iHoverBorderColor;
	if ( pSelection != NULL ) *pSelection = pData->iSelectionColor;
	if ( pCursor != NULL ) *pCursor = pData->iCursorColor;
	return XUI_OK;
}

XUI_API int xuiInputSetBorderWidth(xui_widget pWidget, float fBorderWidth)
{
	xui_input_data_t* pData;
	if ( !isfinite(fBorderWidth) || fBorderWidth < 0.0f ||
	     fBorderWidth > XUI_LAYOUT_UNBOUNDED ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiInputGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pData->fBorderWidth = fBorderWidth;
	return __xuiInputInvalidatePaint(pWidget);
}

XUI_API float xuiInputGetBorderWidth(xui_widget pWidget)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	return (pData != NULL) ? pData->fBorderWidth : 0.0f;
}

static xui_input_decoration* __xuiInputDecorationListRef(xui_input_data_t* pData, int iSide)
{
	if ( pData == NULL ) {
		return NULL;
	}
	if ( iSide == XUI_INPUT_DECORATION_SIDE_LEADING ) {
		return &pData->pLeadingDecoration;
	}
	if ( iSide == XUI_INPUT_DECORATION_SIDE_TRAILING ) {
		return &pData->pTrailingDecoration;
	}
	return NULL;
}

static int __xuiInputDecorationBelongsToList(xui_input_decoration pHead, xui_input_decoration pDecoration)
{
	while ( pHead != NULL ) {
		if ( pHead == pDecoration ) {
			return 1;
		}
		pHead = pHead->pNext;
	}
	return 0;
}

static xui_input_decoration* __xuiInputDecorationFindRef(
	xui_input_data_t* pData, xui_input_decoration pDecoration)
{
	xui_input_decoration* ppList;
	int iSide;

	if ( pData == NULL || pDecoration == NULL ) return NULL;
	for ( iSide = XUI_INPUT_DECORATION_SIDE_LEADING;
	      iSide <= XUI_INPUT_DECORATION_SIDE_TRAILING; iSide++ ) {
		ppList = __xuiInputDecorationListRef(pData, iSide);
		while ( ppList != NULL && *ppList != NULL ) {
			if ( *ppList == pDecoration ) return ppList;
			ppList = &(*ppList)->pNext;
		}
	}
	return NULL;
}

static int __xuiInputDecorationBelongs(xui_input_data_t* pData, xui_input_decoration pDecoration)
{
	return __xuiInputDecorationFindRef(pData, pDecoration) != NULL;
}

static int __xuiInputDecorationCopyDesc(xui_input_decoration pDecoration, const xui_input_decoration_desc_t* pDesc)
{
	char* sText;

	if ( (pDecoration == NULL) || !__xuiInputDecorationDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	sText = NULL;
	if ( (pDesc->sText != NULL) && (pDesc->sText[0] != '\0') ) {
		sText = __xuiInputStringDuplicate(pDesc->sText);
		if ( sText == NULL ) {
			return XUI_ERROR_OUT_OF_MEMORY;
		}
	}
	pDecoration->iKind = pDesc->iKind;
	pDecoration->iVisibleMode = pDesc->iVisibleMode;
	pDecoration->fWidth = pDesc->fWidth;
	pDecoration->fPadding = pDesc->fPadding;
	pDecoration->iIcon = pDesc->iIcon;
	pDecoration->sText = sText;
	pDecoration->pSurface = pDesc->pSurface;
	pDecoration->tSrc = pDesc->tSrc;
	pDecoration->iColor = pDesc->iColor;
	pDecoration->iHoverColor = pDesc->iHoverColor;
	pDecoration->iActiveColor = pDesc->iActiveColor;
	pDecoration->iDisabledColor = pDesc->iDisabledColor;
	pDecoration->onClick = pDesc->onClick;
	pDecoration->onPaint = pDesc->onPaint;
	pDecoration->pUser = pDesc->pUser;
	pDecoration->tRect = (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	return XUI_OK;
}

static int __xuiInputDecorationEditBegin(xui_widget pWidget, xui_input_data_t* pData, xui_call_scope_t* pScope)
{
	if ( pData->bDecorationUpdating || pData->bTextUpdating == 2 ) return XUI_ERROR_BUSY;
	int iRet = xuiCallScopeBegin(pWidget->pContext, pScope);
	if ( iRet == XUI_OK ) pData->bDecorationUpdating = true;
	return iRet;
}

static int __xuiInputDecorationEditEnd(xui_input_data_t* pData, xui_call_scope_t* pScope, int iRet)
{
	pData->bDecorationUpdating = false;
	return xuiInternalCallScopeEndRestored(pScope, iRet, xrtTakeError());
}

static int __xuiInputDecorationRefresh(xui_context pContext, xui_widget pWidget, xui_input_data_t* pData, int iStatus)
{
	if ( !__xuiInputAlive(pContext, pWidget, pData) ) return iStatus;
	if ( iStatus == XUI_OK ) return __xuiInputInvalidateText(pWidget);
	xerror* pFirst = xrtTakeError();
	(void)__xuiInputInvalidateText(pWidget);
	xrtSetErrorTake(pFirst);
	return iStatus;
}

static int __xuiInputDecorationConfigure(xui_widget pWidget, xui_input_decoration pExisting,
	int iSide, xui_input_decoration* ppDecoration, const xui_input_decoration_desc_t* pDesc,
	const xui_callback_owner_t* pOwner, bool bOwned)
{
	if ( ppDecoration != NULL ) *ppDecoration = NULL;
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	if ( pData == NULL || !__xuiInputDecorationDescValid(pDesc) ||
	     (pExisting != NULL ? !__xuiInputDecorationBelongs(pData, pExisting) : !__xuiInputDecorationSideValid(iSide)) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	xui_call_scope_t tScope = {0};
	int iRet = __xuiInputDecorationEditBegin(pWidget, pData, &tScope);
	if ( iRet != XUI_OK ) return iRet;

	xui_context pContext = pWidget->pContext;
	struct xui_input_decoration_t tPrepared = {0}, tRetired = {0};
	xui_input_decoration pNew = NULL;
	iRet = __xuiInputDecorationCopyDesc(&tPrepared, pDesc);
	if ( iRet == XUI_OK && pExisting == NULL ) {
		pNew = xrtMalloc(sizeof(*pNew));
		if ( pNew == NULL ) iRet = XUI_ERROR_OUT_OF_MEMORY;
	}
	if ( iRet == XUI_OK && bOwned && tPrepared.pSurface != NULL ) {
		xrtownershipref tRef = xuiSurfaceOwnership(tPrepared.pSurface);
		if ( !pContext->pOwnedProxy || !tRef.Data ) iRet = XUI_ERROR_INVALID_ARGUMENT;
		else if ( xuiProxyResourceOwnershipBusy(tRef) ) iRet = XUI_ERROR_BUSY;
		else {
			iRet = xuiInternalSurfaceAdmit(pContext, tPrepared.pSurface);
			tPrepared.bOwnsSurface = iRet == XUI_OK;
		}
	}
	if ( iRet == XUI_OK ) {
		iRet = xuiInternalCallbackRecordCreate(pContext, tPrepared.onClick != NULL || tPrepared.onPaint != NULL,
			pOwner, &tPrepared.pCallbackOwner);
	}
	if ( iRet == XUI_OK && !__xuiInputAlive(pContext, pWidget, pData) ) iRet = XUI_ERROR_INVALID_STATE;
	xrtownershipscope tMutation = {0};
	if ( iRet == XUI_OK && !xrtOwnershipMutationBegin(&tMutation) ) iRet = XUI_ERROR_INVALID_STATE;
	if ( iRet == XUI_OK ) {
		tPrepared.pWidget = pWidget;
		if ( pExisting != NULL ) {
			tRetired = *pExisting;
			tPrepared.iSide = tRetired.iSide;
			tPrepared.pNext = tRetired.pNext;
			tPrepared.pLifetimeLinks = tRetired.pLifetimeLinks;
			tPrepared.iActiveCalls = tRetired.iActiveCalls;
			*pExisting = tPrepared;
			/* Keep capture through release, but do not click a replacement action. */
			if ( pData->pActiveDecoration == pExisting ) pData->pActiveDecoration = NULL;
		} else {
			tPrepared.iSide = iSide;
			xui_input_decoration* ppList = __xuiInputDecorationListRef(pData, iSide);
			while ( *ppList != NULL ) ppList = &(*ppList)->pNext;
			*pNew = tPrepared;
			*ppList = pNew;
			if ( ppDecoration != NULL ) *ppDecoration = pNew;
		}
		if ( !xrtOwnershipScopeEnd(&tMutation) ) abort();
		iRet = __xuiInputInvalidateText(pWidget);
	} else {
		tRetired = tPrepared;
		xrtFree(pNew);
	}

	xerror* pFirst = xrtTakeError();
	if ( iRet == XUI_OK && pFirst != NULL ) iRet = XUI_ERROR_CALLBACK_FAILED;
	__xuiInputDecorationReleaseFields(pContext, &tRetired, &iRet, &pFirst);
	if ( !__xuiInputAlive(pContext, pWidget, pData) ) {
		if ( ppDecoration != NULL ) *ppDecoration = NULL;
		if ( iRet == XUI_OK ) iRet = XUI_ERROR_INVALID_STATE;
	}
	xrtSetErrorTake(pFirst);
	return __xuiInputDecorationEditEnd(pData, &tScope, iRet);
}

XUI_API int xuiInputDecorationAddOwned(xui_widget pWidget, int iSide, xui_input_decoration* ppDecoration,
	const xui_input_decoration_desc_t* pDesc, const xui_callback_owner_t* pOwner)
{
	return __xuiInputDecorationConfigure(pWidget, NULL, iSide, ppDecoration, pDesc, pOwner, true);
}

XUI_API int xuiInputDecorationAdd(xui_widget pWidget, int iSide, xui_input_decoration* ppDecoration,
	const xui_input_decoration_desc_t* pDesc)
{
	return __xuiInputDecorationConfigure(pWidget, NULL, iSide, ppDecoration, pDesc, NULL, false);
}

XUI_API int xuiInputDecorationSetOwned(xui_widget pWidget, xui_input_decoration pDecoration,
	const xui_input_decoration_desc_t* pDesc, const xui_callback_owner_t* pOwner)
{
	if ( pDecoration == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiInputDecorationConfigure(pWidget, pDecoration, 0, NULL, pDesc, pOwner, true);
}

XUI_API int xuiInputDecorationSet(xui_widget pWidget, xui_input_decoration pDecoration,
	const xui_input_decoration_desc_t* pDesc)
{
	if ( pDecoration == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiInputDecorationConfigure(pWidget, pDecoration, 0, NULL, pDesc, NULL, false);
}

XUI_API int xuiInputDecorationRemove(xui_widget pWidget, xui_input_decoration pDecoration)
{
	xui_input_data_t* pData;
	xui_input_decoration* ppList;

	pData = __xuiInputGetData(pWidget);
	if ( (pData == NULL) || (pDecoration == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	ppList = __xuiInputDecorationFindRef(pData, pDecoration);
	if ( ppList == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_call_scope_t tScope = {0};
	int iRet = __xuiInputDecorationEditBegin(pWidget, pData, &tScope);
	if ( iRet != XUI_OK ) return iRet;
	xui_context pContext = pWidget->pContext;
	xrtownershipscope tMutation = {0};
	if ( !xrtOwnershipMutationBegin(&tMutation) ) {
		return __xuiInputDecorationEditEnd(pData, &tScope, XUI_ERROR_INVALID_STATE);
	}
	*ppList = pDecoration->pNext;
	pDecoration->pNext = NULL;
	if ( pData->pHoverDecoration == pDecoration ) pData->pHoverDecoration = NULL;
	if ( pData->pActiveDecoration == pDecoration ) pData->pActiveDecoration = NULL;
	if ( !xrtOwnershipScopeEnd(&tMutation) ) abort();
	iRet = __xuiInputDecorationFreeList(pContext, pDecoration, XUI_OK);
	iRet = __xuiInputDecorationRefresh(pContext, pWidget, pData, iRet);
	return __xuiInputDecorationEditEnd(pData, &tScope, iRet);
}

XUI_API int xuiInputDecorationRemoveFromOwner(xui_input_decoration pDecoration)
{
	if ( pDecoration == NULL || pDecoration->pWidget == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiInputDecorationRemove(pDecoration->pWidget, pDecoration);
}

XUI_API int xuiInputDecorationClear(xui_widget pWidget, int iSide)
{
	xui_input_data_t* pData;
	xui_input_decoration* ppList;

	pData = __xuiInputGetData(pWidget);
	if ( (pData == NULL) || !__xuiInputDecorationSideValid(iSide) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	ppList = __xuiInputDecorationListRef(pData, iSide);
	if ( ppList == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	xui_call_scope_t tScope = {0};
	int iRet = __xuiInputDecorationEditBegin(pWidget, pData, &tScope);
	if ( iRet != XUI_OK ) return iRet;
	xui_context pContext = pWidget->pContext;
	xrtownershipscope tMutation = {0};
	if ( !xrtOwnershipMutationBegin(&tMutation) ) {
		return __xuiInputDecorationEditEnd(pData, &tScope, XUI_ERROR_INVALID_STATE);
	}
	if ( __xuiInputDecorationBelongsToList(*ppList, pData->pHoverDecoration) ) pData->pHoverDecoration = NULL;
	if ( __xuiInputDecorationBelongsToList(*ppList, pData->pActiveDecoration) ) pData->pActiveDecoration = NULL;
	xui_input_decoration pRemoved = *ppList;
	*ppList = NULL;
	if ( !xrtOwnershipScopeEnd(&tMutation) ) abort();
	iRet = __xuiInputDecorationFreeList(pContext, pRemoved, XUI_OK);
	iRet = __xuiInputDecorationRefresh(pContext, pWidget, pData, iRet);
	return __xuiInputDecorationEditEnd(pData, &tScope, iRet);
}

XUI_API int xuiInputDecorationGetCount(xui_widget pWidget, int iSide)
{
	xui_input_data_t* pData;
	xui_input_decoration* ppList;
	xui_input_decoration pScan;
	int iCount;

	pData = __xuiInputGetData(pWidget);
	if ( (pData == NULL) || !__xuiInputDecorationSideValid(iSide) ) {
		return 0;
	}
	ppList = __xuiInputDecorationListRef(pData, iSide);
	if ( ppList == NULL ) {
		return 0;
	}
	iCount = 0;
	for ( pScan = *ppList; pScan != NULL; pScan = pScan->pNext ) {
		++iCount;
	}
	return iCount;
}

XUI_API xui_input_decoration xuiInputDecorationGetAt(xui_widget pWidget, int iSide, int iIndex)
{
	xui_input_data_t* pData;
	xui_input_decoration* ppList;
	xui_input_decoration pScan;
	int i;

	pData = __xuiInputGetData(pWidget);
	if ( (pData == NULL) || !__xuiInputDecorationSideValid(iSide) || (iIndex < 0) ) {
		return NULL;
	}
	ppList = __xuiInputDecorationListRef(pData, iSide);
	if ( ppList == NULL ) {
		return NULL;
	}
	i = 0;
	for ( pScan = *ppList; pScan != NULL; pScan = pScan->pNext ) {
		if ( i == iIndex ) {
			return pScan;
		}
		++i;
	}
	return NULL;
}

static void __xuiInputDecorationReadDesc(xui_input_decoration pDecoration, xui_input_decoration_desc_t* pDesc)
{
	memset(pDesc, 0, sizeof(*pDesc));
	pDesc->iSize = sizeof(*pDesc);
	pDesc->iKind = pDecoration->iKind;
	pDesc->iVisibleMode = pDecoration->iVisibleMode;
	pDesc->fWidth = pDecoration->fWidth;
	pDesc->fPadding = pDecoration->fPadding;
	pDesc->iIcon = pDecoration->iIcon;
	pDesc->sText = pDecoration->sText;
	pDesc->pSurface = pDecoration->pSurface;
	pDesc->tSrc = pDecoration->tSrc;
	pDesc->iColor = pDecoration->iColor;
	pDesc->iHoverColor = pDecoration->iHoverColor;
	pDesc->iActiveColor = pDecoration->iActiveColor;
	pDesc->iDisabledColor = pDecoration->iDisabledColor;
	pDesc->onClick = pDecoration->onClick;
	pDesc->onPaint = pDecoration->onPaint;
	pDesc->pUser = pDecoration->pUser;
}

XUI_API int xuiInputDecorationGetDesc(xui_widget pWidget, xui_input_decoration pDecoration, xui_input_decoration_desc_t* pDesc)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	if ( pData == NULL || pDesc == NULL || !__xuiInputDecorationBelongs(pData, pDecoration) )
		return XUI_ERROR_INVALID_ARGUMENT;
	__xuiInputDecorationReadDesc(pDecoration, pDesc);
	return XUI_OK;
}

XUI_API int xuiInputDecorationDescribe(xui_input_decoration pDecoration, xui_input_decoration_desc_t* pDesc)
{
	if ( pDecoration == NULL || pDesc == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_widget pWidget = pDecoration->pWidget;
	if ( !xuiInternalWidgetIsValid(pWidget) || xuiInternalContextDestroyPending(pWidget->pContext) )
		return XUI_ERROR_INVALID_STATE;
	__xuiInputDecorationReadDesc(pDecoration, pDesc);
	if ( !pDecoration->bOwnsSurface ) pDesc->pSurface = NULL;
	pDesc->onClick = NULL;
	pDesc->onPaint = NULL;
	pDesc->pUser = NULL;
	return XUI_OK;
}

XUI_API xui_rect_t xuiInputDecorationGetRect(xui_widget pWidget, xui_input_decoration pDecoration)
{
	xui_input_data_t* pData;

	pData = __xuiInputGetData(pWidget);
	if ( (pData == NULL) || !__xuiInputDecorationBelongs(pData, pDecoration) ) {
		return (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	}
	(void)__xuiInputDecorationSyncPadding(pWidget, pData);
	__xuiInputDecorationLayout(pWidget, pData, NULL, NULL);
	return pDecoration->tRect;
}

XUI_API int xuiInputDecorationLifetimeWatch(xui_input_decoration pDecoration,
	xui_lifetime_link_t* pLink, xui_lifetime_invalidate_proc onInvalidate, void* pUser)
{
	if ( pDecoration == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_widget pWidget = pDecoration->pWidget;
	if ( !xuiInternalWidgetIsValid(pWidget) || xuiInternalContextDestroyPending(pWidget->pContext) )
		return XUI_ERROR_INVALID_STATE;
	return xuiInternalLifetimeWatch(&pDecoration->pLifetimeLinks, pLink, onInvalidate, pUser);
}

XUI_API int xuiInputDecorationGetBounds(xui_input_decoration pDecoration, xui_rect_t* pRect)
{
	if ( pRect == NULL || pDecoration == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_widget pWidget = pDecoration->pWidget;
	if ( !xuiInternalWidgetIsValid(pWidget) || xuiInternalContextDestroyPending(pWidget->pContext) )
		return XUI_ERROR_INVALID_STATE;
	*pRect = pDecoration->tRect;
	return XUI_OK;
}

XUI_API int xuiInputSetMenuTitle(xui_widget pWidget, int iCommand, const char* sTitle)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	char* sNew;
	if ( (pData == NULL) || (iCommand < 0) || (iCommand >= XUI_INPUT_MENU_COUNT) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( (sTitle == NULL) || (sTitle[0] == '\0') ) {
		if ( pData->arrMenuTitle[iCommand] != NULL ) {
			xrtFree(pData->arrMenuTitle[iCommand]);
			pData->arrMenuTitle[iCommand] = NULL;
		}
		return XUI_OK;
	}
	sNew = __xuiInputStringDuplicate(sTitle);
	if ( sNew == NULL ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	if ( pData->arrMenuTitle[iCommand] != NULL ) xrtFree(pData->arrMenuTitle[iCommand]);
	pData->arrMenuTitle[iCommand] = sNew;
	return XUI_OK;
}

XUI_API const char* xuiInputGetMenuTitle(xui_widget pWidget, int iCommand)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	if ( (pData == NULL) || (iCommand < 0) || (iCommand >= XUI_INPUT_MENU_COUNT) ) {
		return "";
	}
	return (pData->arrMenuTitle[iCommand] != NULL) ? pData->arrMenuTitle[iCommand] : xuiTranslate(xuiWidgetGetContext(pWidget), __xuiInputMenuTextId(iCommand));
}

XUI_API int xuiInputOpenMenu(xui_widget pWidget, float fX, float fY)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || (pData->pMenu == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = __xuiInputUpdateMenu(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	(void)xuiMenuSetSelect(pData->pMenu, __xuiInputMenuSelect, pWidget);
	return xuiMenuOpenAt(pData->pMenu, pWidget, fX, fY);
}

XUI_API xui_widget xuiInputGetMenuWidget(xui_widget pWidget)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	return (pData != NULL) ? pData->pMenu : NULL;
}

XUI_API xui_rect_t xuiInputGetTextRect(xui_widget pWidget)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	return (pData != NULL) ? pData->tTextRect : (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
}

XUI_API xui_rect_t xuiInputGetCursorRect(xui_widget pWidget)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	return (pData != NULL) ? pData->tCursorRect : (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
}

XUI_API uint32_t xuiInputGetState(xui_widget pWidget)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	uint32_t iState;
	if ( pData == NULL ) return 0u;
	iState = xuiWidgetGetInputState(pWidget);
	if ( !xuiWidgetGetEffectiveEnabled(pWidget) ) {
		iState |= XUI_WIDGET_STATE_DISABLED;
	}
	if ( pData->bError ) {
		iState |= XUI_INPUT_STATE_ERROR;
	}
	return iState;
}

XUI_API int xuiInputGetChangeCount(xui_widget pWidget)
{
	xui_input_data_t* pData = __xuiInputGetData(pWidget);
	return (pData != NULL) ? pData->iChangeCount : 0;
}

static int __xuiInputAssignTextBytes(xui_widget pWidget,xui_input_data_t* pData, const char* sText, int iSize)
{
    xui_call_scope_t scope={0};int status=__xuiInputTextEditBegin(pWidget,pData,&scope);
    if(status!=XUI_OK)return status;
    status=__xuiInputImplAssignTextBytes(pWidget,pData,sText,iSize,pData->iMaxLength);
    return __xuiInputTextEditEnd(pWidget,pData,&scope,status);
}

static int __xuiInputDeleteRange(xui_widget pWidget, xui_input_data_t* pData, int iStart, int iEnd, int bNotify, int bUndo)
{
    xui_call_scope_t scope={0};int status=__xuiInputTextEditBegin(pWidget,pData,&scope);
    if(status!=XUI_OK)return status;
    status=__xuiInputImplDeleteRange(pWidget,pData,iStart,iEnd,bNotify,bUndo);
    return __xuiInputTextEditEnd(pWidget,pData,&scope,status);
}

static int __xuiInputInsertText(xui_widget pWidget, xui_input_data_t* pData, const char* sInsert, int iInsertSize)
{
    xui_call_scope_t scope={0};int status=__xuiInputTextEditBegin(pWidget,pData,&scope);
    if(status!=XUI_OK)return status;
    status=__xuiInputImplInsertText(pWidget,pData,sInsert,iInsertSize);
    return __xuiInputTextEditEnd(pWidget,pData,&scope,status);
}

static int __xuiInputMoveSelectionToCursor(xui_widget pWidget, xui_input_data_t* pData, int iTarget)
{
    xui_call_scope_t scope={0};int status=__xuiInputTextEditBegin(pWidget,pData,&scope);
    if(status!=XUI_OK)return status;
    status=__xuiInputImplMoveSelectionToCursor(pWidget,pData,iTarget);
    return __xuiInputTextEditEnd(pWidget,pData,&scope,status);
}

XUI_API int xuiInputUndo(xui_widget pWidget)
{
    xui_input_data_t* pData=__xuiInputGetData(pWidget);xui_call_scope_t scope={0};
    int status=__xuiInputTextEditBegin(pWidget,pData,&scope);if(status!=XUI_OK)return status;
    status=__xuiInputImplUndo(pWidget);
    return __xuiInputTextEditFinish(pData,&scope,status);
}

XUI_API int xuiInputRedo(xui_widget pWidget)
{
    xui_input_data_t* pData=__xuiInputGetData(pWidget);xui_call_scope_t scope={0};
    int status=__xuiInputTextEditBegin(pWidget,pData,&scope);if(status!=XUI_OK)return status;
    status=__xuiInputImplRedo(pWidget);
    return __xuiInputTextEditFinish(pData,&scope,status);
}

XUI_API int xuiInputSetMaxLength(xui_widget pWidget, int iMaxLength)
{
    xui_input_data_t* pData=__xuiInputGetData(pWidget);xui_call_scope_t scope={0};
    int status=__xuiInputTextEditBegin(pWidget,pData,&scope);if(status!=XUI_OK)return status;
    status=__xuiInputImplSetMaxLength(pWidget,iMaxLength);
    return __xuiInputTextEditEnd(pWidget,pData,&scope,status);
}

static int __xuiInputContentMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
    xui_input_data_t* data=__xuiInputGetData(pWidget);if(!data)return XUI_ERROR_INVALID_ARGUMENT;
    if(data->bTextUpdating)return XUI_ERROR_BUSY;
    data->bTextUpdating=2;int status=__xuiInputImplContentMeasure(pWidget,tConstraint,pSize,pUser);data->bTextUpdating=0;return status;
}

static int __xuiInputCacheRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
    xui_input_data_t* data=__xuiInputGetData(pWidget);if(!data)return XUI_ERROR_INVALID_ARGUMENT;
    if(data->bTextUpdating)return XUI_ERROR_BUSY;
    data->bTextUpdating=2;int status=__xuiInputImplCacheRender(pWidget,pDraw,iStateId,pUser);data->bTextUpdating=0;return status;
}

static int __xuiInputSetTextInternal(xui_widget pWidget,xui_input_data_t* pData,const char* sText,int bNotify,int bUndo)
{
    xui_call_scope_t scope={0};int status=__xuiInputTextEditBegin(pWidget,pData,&scope);if(status!=XUI_OK)return status;
    status=__xuiInputImplSetTextInternal(pWidget,pData,sText,bNotify,bUndo);
    return __xuiInputTextEditEnd(pWidget,pData,&scope,status);
}

#endif
