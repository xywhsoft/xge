#include "xui.h"
#include "xui_test_recorder.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_code_edit_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

typedef struct xui_code_edit_completion_test_t {
	int iCalls;
	char sPrefix[32];
} xui_code_edit_completion_test_t;

typedef struct xui_code_edit_input_test_t {
	int iPreviewCalls;
	int iCommittedCalls;
	int bConsumeComma;
	int bCompleteDot;
	int iLastSource;
} xui_code_edit_input_test_t;

static int __xuiCodeEditInputHandler(xui_widget_t* pWidget,
	const xui_code_input_event_t* pEvent, xui_code_input_action_t* pAction, void* pUser)
{
	xui_code_edit_input_test_t* pState = (xui_code_edit_input_test_t*)pUser;
	(void)pWidget;
	if ( pEvent == NULL || pAction == NULL || pState == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pState->iLastSource = pEvent->iSource;
	if ( pEvent->iPhase == XUI_CODE_INPUT_PREVIEW ) {
		pState->iPreviewCalls++;
		if ( pState->bConsumeComma && pEvent->iTextSize == 1 && pEvent->sText[0] == ',' ) {
			pAction->iFlags |= XUI_CODE_INPUT_ACTION_CONSUME;
		}
	} else if ( pEvent->iPhase == XUI_CODE_INPUT_COMMITTED ) {
		pState->iCommittedCalls++;
		if ( pState->bCompleteDot && pEvent->iTextSize == 1 && pEvent->sText[0] == '.' ) {
			pAction->iFlags |= XUI_CODE_INPUT_ACTION_SHOW_COMPLETION;
		}
	}
	return XUI_OK;
}

static int __xuiCodeEditSignatureProvider(xui_widget_t* pWidget, int iOffset,
	xui_code_signature_help_t* pHelp, void* pUser)
{
	static xui_code_signature_parameter_t arrParameters[2];
	(void)pWidget;
	(void)iOffset;
	(void)pUser;
	memset(arrParameters, 0, sizeof(arrParameters));
	arrParameters[0].iSize = sizeof(arrParameters[0]);
	arrParameters[0].sLabel = "left";
	arrParameters[0].tLabelRange = (xui_code_range_t){5, 9};
	arrParameters[1].iSize = sizeof(arrParameters[1]);
	arrParameters[1].sLabel = "right";
	arrParameters[1].tLabelRange = (xui_code_range_t){11, 16};
	pHelp->iSize = sizeof(*pHelp);
	pHelp->sLabel = "call(left, right)";
	pHelp->sDocumentation = "test signature";
	pHelp->pParameters = arrParameters;
	pHelp->iParameterCount = 2;
	pHelp->iActiveParameter = 1;
	return XUI_OK;
}

static int __xuiCodeEditCompletionProvider(xui_widget_t* pWidget, int iOffset, const char* sPrefix,
	xui_code_completion_item_t* pItems, int iItemCapacity, int* pItemCount, void* pUser)
{
	static const char* arrLabel[] = {"printf", "private", "property"};
	xui_code_edit_completion_test_t* pState;
	int i;
	int iCount;

	(void)pWidget;
	(void)iOffset;
	if ( pItemCount == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pState = (xui_code_edit_completion_test_t*)pUser;
	if ( pState != NULL ) {
		pState->iCalls++;
		strncpy(pState->sPrefix, (sPrefix != NULL) ? sPrefix : "", sizeof(pState->sPrefix) - 1u);
		pState->sPrefix[sizeof(pState->sPrefix) - 1u] = '\0';
	}
	iCount = (int)(sizeof(arrLabel) / sizeof(arrLabel[0]));
	if ( pItems != NULL && iItemCapacity > 0 ) {
		if ( iCount > iItemCapacity ) iCount = iItemCapacity;
		for ( i = 0; i < iCount; i++ ) {
			memset(&pItems[i], 0, sizeof(pItems[i]));
			pItems[i].iSize = sizeof(pItems[i]);
			pItems[i].sLabel = arrLabel[i];
			pItems[i].sInsertText = arrLabel[i];
			pItems[i].sDetail = "test completion";
			pItems[i].iKind = 1;
			pItems[i].iSortOrder = i;
			pItems[i].sFilterText = arrLabel[i];
			pItems[i].sSortText = arrLabel[i];
			pItems[i].sCommitCharacters = (i == 1) ? "(." : "";
		}
	}
	*pItemCount = iCount;
	return XUI_OK;
}

static int __xuiCodeEditDispatchText(xui_context pContext, uint32_t iCodepoint)
{
	int iRet;

	iRet = xuiInputText(pContext, iCodepoint);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiCodeEditDispatchKey(xui_context pContext, int iKey, uint32_t iModifiers)
{
	int iRet;

	iRet = xuiInputKeyDown(pContext, iKey, iModifiers);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiCodeEditDispatchIme(xui_context pContext, const char* sText, int iCompositionLength)
{
	int iRet;

	iRet = xuiInputImeComposition(pContext, sText, (int)strlen(sText), 0, iCompositionLength);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiCodeEditDispatchImeRange(xui_context pContext, const char* sText,
	int bActive, int iStart, int iEnd)
{
	xui_ime_composition_t tComposition;
	int iRet;

	memset(&tComposition, 0, sizeof(tComposition));
	tComposition.iSize = sizeof(tComposition);
	tComposition.sText = sText;
	tComposition.iTextSize = (int)strlen(sText);
	tComposition.bActive = bActive;
	tComposition.iCursor = tComposition.iTextSize;
	tComposition.iSelectionStart = tComposition.iTextSize;
	tComposition.iSelectionEnd = tComposition.iTextSize;
	tComposition.bReplacementRange = 1;
	tComposition.iReplacementStart = iStart;
	tComposition.iReplacementEnd = iEnd;
	iRet = xuiInputImeCompositionEx(pContext, &tComposition);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiCodeEditPointerDown(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = xuiInputPointerDown(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiCodeEditPointerMove(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = xuiInputPointerMove(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiCodeEditPointerUp(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = xuiInputPointerUp(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiCodeEditDoubleClick(xui_context pContext, float fX, float fY, uint32_t iModifiers)
{
	int iRet;

	iRet = xuiInputSetModifiers(pContext, iModifiers);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiCodeEditPointerDown(pContext, fX, fY);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiCodeEditPointerUp(pContext, fX, fY);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiCodeEditPointerDown(pContext, fX, fY);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiCodeEditPointerUp(pContext, fX, fY);
	if ( iRet != XUI_OK ) return iRet;
	return xuiInputSetModifiers(pContext, 0u);
}

static int __xuiCodeEditRightClick(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = xuiInputPointerDown(pContext, fX, fY, XUI_POINTER_BUTTON_RIGHT, XUI_POINTER_BUTTON_RIGHT);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInputPointerUp(pContext, fX, fY, XUI_POINTER_BUTTON_RIGHT, 0);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiCodeEditWheel(xui_context pContext, float fX, float fY, float fWheelX, float fWheelY)
{
	int iRet;

	iRet = xuiInputPointerWheel(pContext, fX, fY, fWheelX, fWheelY, 0);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static xui_widget __xuiCodeEditFindChildByType(xui_widget pWidget, xui_widget_type pType)
{
	xui_widget pChild;
	xui_widget pFound;

	if ( pWidget == NULL || pType == NULL ) return NULL;
	for ( pChild = xuiWidgetGetFirstChild(pWidget); pChild != NULL; pChild = xuiWidgetGetNextSibling(pChild) ) {
		if ( xuiWidgetIsType(pChild, pType) ) return pChild;
		pFound = __xuiCodeEditFindChildByType(pChild, pType);
		if ( pFound != NULL ) return pFound;
	}
	return NULL;
}

static xui_widget __xuiCodeEditFindCheckByText(xui_widget pWidget, xui_widget_type pCheckType, const char* sText)
{
	xui_widget pChild;
	xui_widget pFound;
	const char* sChildText;

	if ( pWidget == NULL || pCheckType == NULL || sText == NULL ) return NULL;
	for ( pChild = xuiWidgetGetFirstChild(pWidget); pChild != NULL; pChild = xuiWidgetGetNextSibling(pChild) ) {
		if ( xuiWidgetIsType(pChild, pCheckType) ) {
			sChildText = xuiCheckBoxGetText(pChild);
			if ( sChildText != NULL && strcmp(sChildText, sText) == 0 ) return pChild;
		}
		pFound = __xuiCodeEditFindCheckByText(pChild, pCheckType, sText);
		if ( pFound != NULL ) return pFound;
	}
	return NULL;
}

static int __xuiCodeEditClickMenuItem(xui_context pContext, xui_widget pMenu, int iIndex)
{
	xui_rect_t tWorld;
	xui_rect_t tItem;
	float fX;
	float fY;
	int iRet;

	tWorld = xuiWidgetGetWorldRect(pMenu);
	tItem = xuiMenuGetItemRect(pMenu, iIndex);
	fX = tWorld.fX + tItem.fX + tItem.fW * 0.5f;
	fY = tWorld.fY + tItem.fY + tItem.fH * 0.5f;
	iRet = xuiInputPointerDown(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInputPointerUp(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, 0u);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static xui_style_property_t __xuiCodeEditStyleColorProp(const char* sName, uint32_t iColor)
{
	xui_style_property_t tProperty;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	tProperty.sName = sName;
	tProperty.iDirtyFlags = XUI_WIDGET_DIRTY_STYLE | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	tProperty.tValue.iSize = sizeof(tProperty.tValue);
	tProperty.tValue.iType = XUI_STYLE_VALUE_COLOR;
	tProperty.tValue.iColor = iColor;
	return tProperty;
}

static int __xuiCodeEditCustomMarginRender(xui_widget pWidget, int iMarginId, int iLine, xui_draw_context pDraw, xui_rect_t tRect, void* pUser)
{
	int* pCount;

	(void)pWidget;
	(void)iMarginId;
	(void)iLine;
	(void)pDraw;
	(void)tRect;
	pCount = (int*)pUser;
	if ( pCount != NULL ) (*pCount)++;
	return XUI_OK;
}

static int __xuiCodeEditCustomMarginEvent(xui_widget pWidget, int iMarginId, int iLine, int iEvent, xui_rect_t tRect, void* pUser)
{
	int* pCount;

	(void)pWidget;
	(void)tRect;
	if ( iMarginId != 20 || iLine != 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iEvent != XUI_EVENT_POINTER_DOWN && iEvent != XUI_EVENT_POINTER_UP ) return XUI_OK;
	pCount = (int*)pUser;
	if ( pCount != NULL ) (*pCount)++;
	return XUI_OK;
}

static int __xuiCodeEditHostCommand(xui_widget pWidget, int iCommand, const void* pCommandData, int* pHandled, void* pUser)
{
	int* pSeen;

	(void)pWidget;
	pSeen = (int*)pUser;
	if ( (iCommand != XUI_CODE_COMMAND_USER_BASE + 1 && iCommand != XUI_CODE_COMMAND_FIND_NEXT && iCommand != XUI_CODE_COMMAND_GOTO_LINE) ||
	     pCommandData != NULL ) return XUI_ERROR_UNSUPPORTED;
	if ( pSeen != NULL ) (*pSeen)++;
	if ( pHandled != NULL ) *pHandled = 1;
	return XUI_OK;
}

static int __xuiCodeEditHostCommandEnabled(xui_widget pWidget, int iCommand, int* pEnabled, void* pUser)
{
	(void)pWidget;
	(void)pUser;
	if ( pEnabled == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iCommand == XUI_CODE_COMMAND_FIND_NEXT || iCommand == XUI_CODE_COMMAND_GOTO_LINE ) {
		*pEnabled = 1;
		return XUI_OK;
	}
	if ( iCommand == XUI_CODE_COMMAND_REPLACE_NEXT ) {
		*pEnabled = 0;
		return XUI_OK;
	}
	return XUI_ERROR_UNSUPPORTED;
}

typedef struct xui_code_edit_find_activate_t {
	int iCount;
	xui_widget pEditor;
	int iStart;
	int iEnd;
} xui_code_edit_find_activate_t;

typedef struct xui_code_edit_diagnostic_hover_t {
	int iEnterCount;
	int iLeaveCount;
	int iLastIndex;
	char sLastMessage[64];
} xui_code_edit_diagnostic_hover_t;

static void __xuiCodeEditDiagnosticHover(xui_widget pWidget, const xui_code_diagnostic_hit_t* pHit, void* pUser)
{
	xui_code_edit_diagnostic_hover_t* pState = (xui_code_edit_diagnostic_hover_t*)pUser;
	(void)pWidget;
	if ( pState == NULL ) return;
	if ( pHit == NULL ) {
		pState->iLeaveCount++;
		pState->iLastIndex = -1;
		pState->sLastMessage[0] = '\0';
		return;
	}
	pState->iEnterCount++;
	pState->iLastIndex = pHit->iIndex;
	strncpy(pState->sLastMessage, pHit->tDiagnostic.sMessage != NULL ? pHit->tDiagnostic.sMessage : "", sizeof(pState->sLastMessage) - 1u);
	pState->sLastMessage[sizeof(pState->sLastMessage) - 1u] = '\0';
}

static void __xuiCodeEditFindActivated(xui_code_find_scope pScope, xui_widget pEditor, const xui_code_find_result_t* pResult, void* pUser)
{
	xui_code_edit_find_activate_t* pState;

	(void)pScope;
	pState = (xui_code_edit_find_activate_t*)pUser;
	if ( pState == NULL || pResult == NULL ) return;
	pState->iCount++;
	pState->pEditor = pEditor;
	pState->iStart = pResult->iStart;
	pState->iEnd = pResult->iEnd;
}

enum { IME_CONSUMED, IME_REJECTED, IME_UPDATE_OOM };

typedef struct {
	int scenario, previews, starts, ends, changes, valid_end;
} ime_failure_watch_t;

static int code_ime_observe(xui_widget widget, const xui_edit_event_t* event, void* user)
{
	(void)widget;
	ime_failure_watch_t* watch = user;
	if ( event->iType == XUI_EDIT_EVENT_TEXT_CHANGED ) ++watch->changes;
	if ( event->iType == XUI_EDIT_EVENT_COMPOSITION_CHANGED ) {
		if ( event->iTextSize ) ++watch->starts;
		else if ( event->iCompositionStart == 0 && event->iCompositionEnd == 0 ) {
			++watch->ends;
			watch->valid_end = event->bValid;
		}
	}
	return XUI_OK;
}

static int code_ime_preview(xui_widget widget, const xui_code_input_event_t* event,
	xui_code_input_response_t* response, void* user)
{
	(void)widget;
	ime_failure_watch_t* watch = user;
	if ( event->iPhase != XUI_CODE_INPUT_PREVIEW || event->iSource != XUI_CODE_INPUT_SOURCE_IME )
		return XUI_OK;
	++watch->previews;
	if ( watch->scenario == IME_REJECTED ) return XUI_ERROR_BACKEND_FAILED;
	if ( watch->scenario == IME_CONSUMED ) return xuiCodeInputResponseSetFlags(response, XUI_CODE_INPUT_ACTION_CONSUME);
	return XUI_OK;
}

static uint32_t code_ime_cache_color(xui_widget widget)
{
	xui_surface cache = xuiWidgetGetCacheSurface(widget, xuiWidgetGetStateId(widget));
	return cache ? xuiTestSurfaceGetLastTextColor(cache) : 0;
}

static int test_interrupted_ime(void)
{
	static const char initial[] = "alpha\nbeta";
	const int caret = (int)sizeof(initial) - 1;
	const uint32_t ime_color = XUI_COLOR_RGBA(213, 43, 110, 255);
	const xui_style_property_t style = __xuiCodeEditStyleColorProp("codeedit.ime.color", ime_color);
	const xui_rect_i_t full = {0, 0, 520, 320};
	xui_context_desc_t context = {.iSize = sizeof(context), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_code_edit_desc_t desc = {.iSize = sizeof(desc), .sText = initial};
	xui_test_recorder_t proxy;
	xui_context ctx = NULL;
	xui_widget root = NULL, edit = NULL;
	xui_surface target = NULL;
	xui_font font = NULL;
	xallocationbudget* budget = NULL;
	xallocationscope scope = {0};
	ime_failure_watch_t watch = {0};
	int in_budget = 0, iFailed = 0, checks = 0, failed = 0;
	char oversized[2048];
	memset(oversized, 'w', sizeof(oversized) - 1);
	oversized[sizeof(oversized) - 1] = '\0';
	xuiTestRecorderInit(&proxy);
	xuiTestRecorderEnableFrameClock(&proxy, 0);
	XUI_TEST_CHECK(xuiTestCreate(&proxy.hooks, &context, &ctx) == XUI_OK &&
		proxy.hooks.fontLoadFile(&proxy.hooks, &font, "test.ttf", 14, 0) == XUI_OK &&
		xuiSetDefaultFont(ctx, font) == XUI_OK &&
		xuiWidgetCreate(ctx, &root) == XUI_OK && xuiSetRootWidget(ctx, root) == XUI_OK &&
		xuiWidgetSetRect(root, (xui_rect_t){0, 0, 520, 320}) == XUI_OK &&
		xuiInputViewport(ctx, 520, 320) == XUI_OK &&
		xuiTestSurfaceCreate(&proxy, &target, 520, 320, XUI_SURFACE_USAGE_TARGET) == XUI_OK,
		"create IME interruption fixture");
	XUI_TEST_CHECK(xuiCodeEditCreate(ctx, &edit, &desc) == XUI_OK &&
		xuiWidgetAddChild(root, edit) == XUI_OK &&
		xuiWidgetSetRect(edit, (xui_rect_t){20, 20, 320, 140}) == XUI_OK &&
		xuiWidgetSetInlineStyle(edit, &style, 1) == XUI_OK &&
		xuiLayout(ctx) == XUI_OK && xuiSetFocusWidget(ctx, edit) == XUI_OK &&
		xuiDispatchPendingEvents(ctx) == XUI_OK && xuiEditSetEvent(edit, code_ime_observe, &watch) == XUI_OK &&
		xuiCodeEditSetInputHandlerOwned(edit, code_ime_preview, &watch, NULL) == XUI_OK, "focus CodeEdit");
	xui_code_document doc = xuiCodeEditGetDocument(edit);
	xui_code_selection_model sel = xuiCodeEditGetSelection(edit);
	XUI_TEST_CHECK(doc && sel, "CodeEdit document and selection");

#define CHECK_IME(expr) do { \
	++checks; \
	if ( !(expr) ) { \
		++failed; \
		fprintf(stderr, "CodeEdit IME wrap=%d scenario=%d line %d: %s\n", wrap, scenario, __LINE__, #expr); \
	} \
} while ( 0 )
	for ( int wrap = 0; wrap < 2; ++wrap ) {
		for ( int scenario = IME_CONSUMED; scenario <= IME_UPDATE_OOM; ++scenario ) {
			XUI_TEST_CHECK(xuiCodeEditSetWordWrap(edit, wrap) == XUI_OK &&
				xuiCodeEditSetText(edit, initial) == XUI_OK &&
				xuiCodeSelectionSetRange(sel, doc, caret, caret) == XUI_OK &&
				xuiUpdate(ctx, 0) == XUI_OK && xuiLayout(ctx) == XUI_OK &&
				xuiRender(ctx, target, &full, 1) == XUI_OK && !xuiCodeDocumentCanUndo(doc),
				"initialize document and baseline paint");
			const uint32_t original = code_ime_cache_color(edit);
			const uint32_t version = xuiCodeDocumentGetVersion(doc);
			const xui_rect_t original_candidate = xuiGetImeCandidateRect(ctx);
			watch = (ime_failure_watch_t){.scenario = scenario};
			XUI_TEST_CHECK(original != 0 && original != ime_color &&
				__xuiCodeEditDispatchIme(ctx, "waiting", 7) == XUI_OK &&
				xuiRender(ctx, target, &full, 1) == XUI_OK &&
				code_ime_cache_color(edit) == ime_color && watch.starts == 1 && watch.ends == 0 &&
				xuiHasImeCandidateRect(ctx) && xuiGetImeCandidateRect(ctx).fX > original_candidate.fX,
				"cache contains active preedit");
			const int active = scenario == IME_UPDATE_OOM;
			XUI_TEST_CHECK(xuiInputImeComposition(ctx, active ? oversized : "Q", -1, 0, active) == XUI_OK,
				"queue composition event");
			xui_event_t event = {0};
			XUI_TEST_CHECK(xuiPollEvent(ctx, &event) == 1 && event.iType == XUI_EVENT_IME_COMPOSITION &&
				event.pTarget == edit && event.bCompositionActive == active, "read composition event");
			if ( active ) {
				XUI_TEST_CHECK(xrtAllocationBudgetCreate(1, &budget), "create allocation budget");
				in_budget = xrtAllocationBudgetEnter(budget, &scope);
				XUI_TEST_CHECK(in_budget, "enter allocation budget");
			}
			const int status = xuiDispatchEvent(ctx, &event);
			if ( in_budget ) {
				XUI_TEST_CHECK(xrtAllocationBudgetLeave(&scope), "leave allocation budget");
				in_budget = 0;
				xrtAllocationBudgetFree(budget);
				budget = NULL;
			}
			xrtErrorFree(xrtTakeError());
			CHECK_IME(status == (active ? XUI_ERROR_OUT_OF_MEMORY :
				scenario == IME_REJECTED ? XUI_ERROR_BACKEND_FAILED : XUI_OK));
			CHECK_IME(watch.starts == 1 && watch.ends == 1 && watch.valid_end == !active &&
				watch.changes == 0 && watch.previews == !active);
			int start = -1, end = -1;
			CHECK_IME(xuiCodeSelectionGetRange(sel, &start, &end) == XUI_OK && start == caret && end == caret &&
				xuiCodeDocumentGetVersion(doc) == version && !xuiCodeDocumentCanUndo(doc) &&
				!strcmp(xuiCodeEditGetText(edit), initial));
			const xui_rect_t candidate = xuiGetImeCandidateRect(ctx);
			CHECK_IME(xuiHasImeCandidateRect(ctx) && candidate.fX == original_candidate.fX &&
				candidate.fY == original_candidate.fY);
			XUI_TEST_CHECK(xuiRender(ctx, target, &full, 1) == XUI_OK, "paint after interrupted IME");
			const uint32_t painted = code_ime_cache_color(edit);
			printf("wrap=%d scenario=%d status=%d ends=%d preedit-painted=%d\n",
				wrap, scenario, status, watch.ends, painted == ime_color);
			CHECK_IME(painted == original);
			CHECK_IME(__xuiCodeEditDispatchText(ctx, 'Z') == XUI_OK && xuiUpdate(ctx, 0) == XUI_OK &&
				!strcmp(xuiCodeEditGetText(edit), "alpha\nbetaZ") && watch.changes == 1 && watch.ends == 1);
			const int ends_before_cancel = watch.ends;
			CHECK_IME(__xuiCodeEditDispatchIme(ctx, "", 0) == XUI_OK &&
				watch.ends == ends_before_cancel);
			watch.scenario = IME_UPDATE_OOM; /* The provider accepts the retry. */
			CHECK_IME(__xuiCodeEditDispatchIme(ctx, "next", 4) == XUI_OK &&
				__xuiCodeEditDispatchIme(ctx, "N", 0) == XUI_OK &&
				!strcmp(xuiCodeEditGetText(edit), "alpha\nbetaZN") && watch.ends == 2);
		}
	}
#undef CHECK_IME
cleanup:
	if ( in_budget ) (void)xrtAllocationBudgetLeave(&scope);
	if ( budget ) xrtAllocationBudgetFree(budget);
	if ( target ) proxy.hooks.surfaceDestroy(&proxy.hooks, target);
	if ( ctx ) xuiDestroy(ctx);
	if ( font ) proxy.hooks.fontDestroy(&proxy.hooks, font);
	printf("CodeEdit interrupted IME: %d/%d checks passed; setup=%s\n",
		checks - failed, checks, iFailed ? "failed" : "ok");
	return iFailed ? 2 : failed ? 1 : 0;
}

static int __xuiCodeEditCheckHiddenScroll(void)
{
	xui_test_recorder_t tState;
	xui_context pContext = NULL;
	xui_widget pRoot = NULL, pHost = NULL, pEdit = NULL;
	xui_font pFont = NULL;
	int iFailed = 0;
	float fScrollX = 0.0f, fScrollY = 0.0f;
	xui_code_edit_desc_t tDesc = {
		.iSize = sizeof(tDesc),
		.sText = "012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789\n"
			"Line 2\nLine 3\nLine 4\nLine 5\nLine 6\nLine 7\nLine 8\n"
			"Line 9\nLine 10\nLine 11\nLine 12\nLine 13\nLine 14\nLine 15\n"
	};
	xuiTestRecorderInit(&tState);
	XUI_TEST_CHECK(xuiTestCreate(&tState.hooks, NULL, &pContext) == XUI_OK &&
		tState.hooks.fontLoadFile(&tState.hooks, &pFont, "codeedit.ttf", 14.0f, 0) == XUI_OK &&
		xuiSetDefaultFont(pContext, pFont) == XUI_OK && xuiInputViewport(pContext, 900, 600) == XUI_OK &&
		xuiWidgetCreate(pContext, &pRoot) == XUI_OK && xuiSetRootWidget(pContext, pRoot) == XUI_OK &&
		xuiWidgetCreate(pContext, &pHost) == XUI_OK && xuiWidgetAddChild(pRoot, pHost) == XUI_OK &&
		xuiWidgetSetRect(pHost, (xui_rect_t){0, 0, 890, 590}) == XUI_OK &&
		xuiCodeEditCreate(pContext, &pEdit, &tDesc) == XUI_OK &&
		xuiWidgetAddChild(pHost, pEdit) == XUI_OK &&
		xuiWidgetSetSizeMode(pEdit, XUI_SIZE_FIXED, XUI_SIZE_FIXED) == XUI_OK &&
		xuiWidgetSetRect(pEdit, (xui_rect_t){0, 0, 850, 430}) == XUI_OK &&
		xuiWidgetSetPreferredSize(pEdit, (xui_vec2_t){850, 430}) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK, "hidden CodeEdit fixture");
	XUI_TEST_CHECK(xuiWidgetSetVisible(pHost, 0) == XUI_OK &&
		xuiCodeEditSetScroll(pEdit, 40.0f, 70.0f) == XUI_OK &&
		xuiWidgetSetPreferredSize(pEdit, (xui_vec2_t){210, 110}) == XUI_OK &&
		xuiWidgetSetRect(pEdit, (xui_rect_t){0, 0, 210, 110}) == XUI_OK &&
		xuiWidgetSetVisible(pHost, 1) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		xuiCodeEditGetScroll(pEdit, &fScrollX, &fScrollY) == XUI_OK, "hidden editor resize and reveal");
	printf("CodeEdit first reveal: viewport %dx%d, offset %.0f/%.0f\n",
		xuiWidgetGetRect(pEdit).fW, xuiWidgetGetRect(pEdit).fH, fScrollX, fScrollY);
	XUI_TEST_CHECK(xuiWidgetGetRect(pEdit).fW == 210 && xuiWidgetGetRect(pEdit).fH == 110 &&
		fScrollX == 40.0f && fScrollY == 70.0f, "resize before reveal preserves offset");
	XUI_TEST_CHECK(xuiCodeEditSetScroll(pEdit, NAN, 0.0f) == XUI_ERROR_INVALID_ARGUMENT &&
		xuiCodeEditGetScroll(pEdit, &fScrollX, &fScrollY) == XUI_OK &&
		fScrollX == 40.0f && fScrollY == 70.0f, "invalid request preserves offset");
	XUI_TEST_CHECK(xuiWidgetSetVisible(pHost, 0) == XUI_OK &&
		xuiCodeEditSetScroll(pEdit, 60.0f, 80.0f) == XUI_OK &&
		xuiCodeEditSetScroll(pEdit, 0.0f, 0.0f) == XUI_OK &&
		xuiWidgetSetVisible(pHost, 1) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		xuiCodeEditGetScroll(pEdit, &fScrollX, &fScrollY) == XUI_OK &&
		fScrollX == 0.0f && fScrollY == 0.0f, "reset cancels hidden offset");
cleanup:
	if ( pContext ) xuiDestroy(pContext);
	if ( pFont ) tState.hooks.fontDestroy(&tState.hooks, pFont);
	return iFailed;
}

int main(int argc, char** argv)
{
	if ( argc == 2 && !strcmp(argv[1], "--interrupted-ime") ) return test_interrupted_ime();
	if ( argc == 2 && !strcmp(argv[1], "--hidden-scroll") ) return __xuiCodeEditCheckHiddenScroll();
	if ( argc != 1 ) return 2;
	if ( __xuiCodeEditCheckHiddenScroll() ) return 1;

	xui_test_recorder_t tState;
	xui_code_edit_find_activate_t tFindActivate;
	xui_code_edit_diagnostic_hover_t tDiagnosticHover;
	xui_context pContext;
	xui_widget_type pType;
	xui_widget pRoot;
	xui_widget pCodeEdit;
	xui_widget pBracketEdit;
	xui_widget pHScrollBar;
	xui_widget pVScrollBar;
	xui_widget pHitWidget;
	xui_widget pTabIndentEdit;
	xui_widget pToyEdit;
	xui_widget pPanel;
	xui_widget pPanelEdit;
	xui_widget pTabs;
	xui_widget pTabEditA;
	xui_widget pTabEditB;
	xui_widget pDock;
	xui_widget pDockEdit;
	xui_widget pDebuggerEdit;
	xui_widget pFindWindow;
	xui_widget pFindClient;
	xui_widget pFindChild;
	xui_widget pFindResultTable;
	xui_widget pScopeCheck;
	xui_widget pMenu;
	xui_surface pTarget;
	xui_surface pCodeCache;
	xui_surface pBracketCache;
	xui_font pFont;
	xui_code_edit_desc_t tDesc;
	xui_code_edit_desc_t tBracketDesc;
	xui_panel_desc_t tPanelDesc;
	xui_tabs_desc_t tTabsDesc;
	xui_dock_panel_desc_t tDockDesc;
	xui_dock_window_info_t tDockInfo;
	xui_code_selection_t tSelection;
	xui_code_edit_text_hit_t tTextHit;
	xui_code_style_t tStyle;
	xui_style_property_t tProperty;
	xui_style_property_t arrStyleProperties[2];
	xui_style_property_t arrBracketStyleProperties[3];
	xui_rect_t tImeRect;
	xui_rect_t tScrollBarRect;
	xui_rect_t tScrollBarWorld;
	xui_rect_t tScrollBarThumb;
	xui_rect_t tFindWindowRect;
	xui_rect_t tMinimapRect;
	xui_rect_t tHorizontalRect;
	xui_rect_t tEditorContentRect;
	xui_rect_t tRangeRect;
	xui_rect_t tBracketRect;
	xui_rect_t tBracketOffsetRect;
	xui_rect_t tBracketWorldRect;
	xui_code_range_t tRange;
	xui_code_fold_range_t tFoldRange;
	xui_code_diagnostic_t tDiagnostic;
	xui_code_diagnostic_t arrDiagnostics[40];
	xui_code_diagnostic_hit_t tDiagnosticHit;
	xui_code_virtual_text_t tVirtualText;
	xui_code_edit_completion_test_t tCompletionState;
	xui_code_edit_input_test_t tInputState;
	xui_code_completion_item_t arrAsyncCompletion[2];
	xui_code_text_edit_t arrTextEdits[2];
	xui_code_placeholder_t arrPlaceholders[2];
	xui_code_placeholder_t tActivePlaceholder;
	xui_code_hover_t tHint;
	xui_code_signature_parameter_t tSignatureParameter;
	xui_code_signature_help_t tSignatureHelp;
	xui_code_margin_desc_t tCustomMargin;
	xui_code_margin_info_t tMargin;
	xui_code_language_t tToyLanguage;
	xui_code_regex_rule_t tToyRule;
	xui_code_token_t arrToyTokens[8];
	xui_code_indicator_t arrIndicators[4];
	xui_find_options_t tFind;
	xui_code_find_result_t tFindResult;
	xui_code_find_scope pFindScope;
	xui_code_theme pOverrideTheme;
	xui_scroll_model_t* pScrollModel;
	xui_layout_t tLayout;
	xui_cache_policy_t tCachePolicy;
	xui_vec2_t tNatural;
	xui_vec2_t tMeasured;
	char sLongText[2048];
	const char* arrTabItems[2];
	int iMarginCount;
	int iCustomMarginCallbackCount;
	int iOverflowMarginCallbackCount;
	int iSelectStart;
	int iSelectEnd;
	int iLine;
	int iColumn;
	int iTokenCount;
	int iTextDrawCount;
	int iHostCommandSeen;
	int iCompletionCalls;
	int iDockWindow;
	int iDockPane;
	int iLongTextOffset;
	int iLongLine;
	int bLineNumberAutoWidth;
	int iLineChange;
	uint32_t iCurrentLineColor;
	uint32_t iReadonlyBackgroundColor;
	uint32_t iImeColor;
	uint32_t iDiagnosticColor;
	uint32_t iBracketBackgroundColor;
	uint32_t iBracketBorderColor;
	uint32_t iBracketUnmatchedColor;
	uint32_t iCompletionVersion;
	uint32_t iLineNumberAlign;
	float fTextOriginX;
	float fLineNumberX;
	float fPointerCharWidth;
	float fDiagnosticX;
	float fDiagnosticY;
	float fImeInitialX;
	float fScrollX;
	float fScrollY;
	float fScrollBefore;
	float fInlineContentHeightBefore;
	float fInlineContentHeightAfter;
	float fToyTextOriginX;
	float fLineNumberPadding;
	int iFailed;
	int iRet;

	pContext = NULL;
	pRoot = NULL;
	pCodeEdit = NULL;
	pBracketEdit = NULL;
	pHScrollBar = NULL;
	pVScrollBar = NULL;
	pTabIndentEdit = NULL;
	pToyEdit = NULL;
	pPanel = NULL;
	pPanelEdit = NULL;
	pTabs = NULL;
	pTabEditA = NULL;
	pTabEditB = NULL;
	pDock = NULL;
	pDockEdit = NULL;
	pDebuggerEdit = NULL;
	pFindWindow = NULL;
	pFindClient = NULL;
	pFindChild = NULL;
	pFindResultTable = NULL;
	pScopeCheck = NULL;
	pMenu = NULL;
	pTarget = NULL;
	pCodeCache = NULL;
	pBracketCache = NULL;
	pFont = NULL;
	pOverrideTheme = NULL;
	pFindScope = NULL;
	pScrollModel = NULL;
	memset(&tFindActivate, 0, sizeof(tFindActivate));
	memset(&tDiagnosticHover, 0, sizeof(tDiagnosticHover));
	memset(&tCompletionState, 0, sizeof(tCompletionState));
	memset(&tInputState, 0, sizeof(tInputState));
	tDiagnosticHover.iLastIndex = -1;
	iHostCommandSeen = 0;
	iDockWindow = -1;
	iDockPane = -1;
	iCustomMarginCallbackCount = 0;
	iCurrentLineColor = XUI_COLOR_RGBA(91, 141, 239, 96);
	iReadonlyBackgroundColor = XUI_COLOR_RGBA(236, 241, 248, 255);
	iImeColor = XUI_COLOR_RGBA(22, 104, 214, 255);
	iDiagnosticColor = XUI_COLOR_RGBA(201, 31, 47, 255);
	iBracketBackgroundColor = XUI_COLOR_RGBA(29, 126, 214, 71);
	iBracketBorderColor = XUI_COLOR_RGBA(18, 94, 181, 233);
	iBracketUnmatchedColor = XUI_COLOR_RGBA(215, 38, 61, 249);
	iFailed = 0;
	xuiTestRecorderInit(&tState);
	xuiTestRecorderEnableFrameClock(&tState, 1.0);
	fPointerCharWidth = 14.0f * 0.5f;

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "context create");
	iRet = xuiTestRecord(pContext, &tState.hooks);
	XUI_TEST_CHECK(iRet == XUI_OK, "proxy set");
	iRet = tState.hooks.fontLoadFile(&tState.hooks, &pFont, "codeedit.ttf", 14.0f, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && pFont != NULL, "font create");
	iRet = xuiSetDefaultFont(pContext, pFont);
	XUI_TEST_CHECK(iRet == XUI_OK, "default font");
	iRet = xuiInputViewport(pContext, 640.0f, 480.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport set");
	pType = xuiCodeEditGetType(pContext);
	XUI_TEST_CHECK(pType != NULL && strcmp(xuiWidgetTypeGetName(pType), "codeedit") == 0, "type register");
	XUI_TEST_CHECK(xuiCodeEditGetType(pContext) == pType, "type reuse");
	XUI_TEST_CHECK(xuiStyleFindProperty(pContext, "codeedit.whitespace.color") != 0u, "codeedit style property registered");
	XUI_TEST_CHECK(xuiStyleFindProperty(pContext, "codeedit.diagnostic.error.color") != 0u, "codeedit diagnostic style property registered");
	XUI_TEST_CHECK(xuiStyleFindProperty(pContext, "codeedit.change.modified.color") != 0u &&
		xuiStyleFindProperty(pContext, "codeedit.change.added.color") != 0u &&
		xuiStyleFindProperty(pContext, "codeedit.change.deleted.color") != 0u,
		"codeedit change style properties registered");
	XUI_TEST_CHECK(xuiStyleFindProperty(pContext, "codeedit.bracket_match.background_color") != 0u &&
		xuiStyleFindProperty(pContext, "codeedit.bracket_match.border_color") != 0u &&
		xuiStyleFindProperty(pContext, "codeedit.bracket_unmatched.border_color") != 0u,
		"codeedit bracket style properties registered");

	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK && pRoot != NULL, "root create");
	xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 640.0f, 480.0f});
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "root set");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pFont = pFont;
	tDesc.sText = "int main(void) {\n\treturn 0;\n}\n";
	tDesc.sLanguage = "c";
	tDesc.bReadonly = 1;
	tDesc.bShowLineNumbers = 1;
	tDesc.bShowFoldMargin = 1;
	tDesc.bShowMarkerMargin = 1;
	tDesc.bShowDiagnosticMargin = 1;
	tDesc.iTabColumns = 4;
	tDesc.iIndentColumns = 4;
	iRet = xuiCodeEditCreate(pContext, &pCodeEdit, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pCodeEdit != NULL, "create");
	iRet = xuiWidgetMeasure(pCodeEdit,
		(xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tNatural);
	XUI_TEST_CHECK(iRet == XUI_OK && tNatural.fX > 140.0f && tNatural.fY > 90.0f,
		"codeedit intrinsic viewport exceeds finite constraint");
	iRet = xuiWidgetMeasure(pCodeEdit, (xui_vec2_t){140.0f, 90.0f}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 140.0f && tMeasured.fY == 90.0f,
		"codeedit finite measure constraint");
	iRet = xuiWidgetMeasure(pCodeEdit,
		(xui_vec2_t){140.0f, XUI_LAYOUT_UNBOUNDED}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 140.0f &&
		tMeasured.fY == tNatural.fY, "codeedit single-axis measure constraint");
	tLayout = xuiWidgetGetLayout(pCodeEdit);
	XUI_TEST_CHECK(tLayout.iOverflow == XUI_OVERFLOW_HIDDEN && tLayout.iWidthMode == XUI_SIZE_CONTENT && tLayout.iHeightMode == XUI_SIZE_CONTENT, "default layout applied");
	tCachePolicy = xuiWidgetGetCachePolicy(pCodeEdit);
	XUI_TEST_CHECK(tCachePolicy.iPolicy == XUI_CACHE_POLICY_SELF && (tCachePolicy.iFlags & XUI_CACHE_CLEAR_ON_UPDATE) != 0, "default cache policy applied");
	xuiWidgetSetRect(pCodeEdit, (xui_rect_t){20.0f, 30.0f, 300.0f, 220.0f});
	iRet = xuiWidgetAddChild(pRoot, pCodeEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "add child");
	iRet = xuiCodeAnnotationSetMarker(xuiCodeEditGetAnnotations(pCodeEdit), 1, XUI_CODE_MARKER_BOOKMARK, 0u, "mark", 0u);
	XUI_TEST_CHECK(iRet == XUI_OK, "margin marker set");
	memset(&tDiagnostic, 0, sizeof(tDiagnostic));
	tDiagnostic.iSize = sizeof(tDiagnostic);
	tDiagnostic.tRange.iStart = 18;
	tDiagnostic.tRange.iEnd = 24;
	tDiagnostic.iSeverity = XUI_CODE_DIAGNOSTIC_ERROR;
	tDiagnostic.sMessage = "diagnostic";
	iRet = xuiCodeAnnotationSetDiagnostics(xuiCodeEditGetAnnotations(pCodeEdit), &tDiagnostic, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "margin diagnostic set");
	memset(&tFoldRange, 0, sizeof(tFoldRange));
	tFoldRange.iSize = sizeof(tFoldRange);
	tFoldRange.iStartLine = 0;
	tFoldRange.iEndLine = 2;
	tFoldRange.iFlags = XUI_CODE_FOLD_HEADER;
	iRet = xuiCodeFoldStateSetRanges(xuiCodeEditGetFoldState(pCodeEdit), &tFoldRange, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "margin fold set");
	memset(&tCustomMargin, 0, sizeof(tCustomMargin));
	tCustomMargin.iSize = sizeof(tCustomMargin);
	tCustomMargin.iId = 20;
	tCustomMargin.iKind = XUI_CODE_MARGIN_CUSTOM;
	tCustomMargin.fWidth = 10.0f;
	tCustomMargin.iFlags = XUI_CODE_MARGIN_VISIBLE;
	tCustomMargin.onRender = __xuiCodeEditCustomMarginRender;
	tCustomMargin.onEvent = __xuiCodeEditCustomMarginEvent;
	tCustomMargin.pUser = &iCustomMarginCallbackCount;
	iRet = xuiCodeMarginModelAdd(xuiCodeEditGetMargins(pCodeEdit), &tCustomMargin);
	XUI_TEST_CHECK(iRet == XUI_OK, "custom margin add");
	iRet = xuiTestSurfaceCreate(&tState, &pTarget, 640, 480, XUI_SURFACE_USAGE_TARGET);
	XUI_TEST_CHECK(iRet == XUI_OK && pTarget != NULL, "target create");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout");
	iRet = xuiUpdate(pContext, 0.016f);
	XUI_TEST_CHECK(iRet == XUI_OK, "update");
	iRet = xuiRender(pContext, pTarget, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "render initial");
	pCodeCache = xuiWidgetGetCacheSurface(pCodeEdit, xuiWidgetGetStateId(pCodeEdit));
	XUI_TEST_CHECK(pCodeCache != NULL, "codeedit cache surface");
	XUI_TEST_CHECK(xuiTestSurfaceGetRectFillCount(pCodeCache) > 0, "render rect fills");
	XUI_TEST_CHECK(xuiTestSurfaceGetTextDrawCount(pCodeCache) >= 6, "render text and margins");
	tRangeRect = xuiTestSurfaceGetLastTextRect(pCodeCache);
	XUI_TEST_CHECK(strcmp(xuiTestSurfaceGetLastText(pCodeCache), "4") == 0 &&
		tRangeRect.fY == 60.0f,
		"line numbers share the glyph-centered vertical offset");
	XUI_TEST_CHECK(iCustomMarginCallbackCount > 0, "custom margin render callback");
	iRet = xuiCodeMarginModelGetTotalWidth(xuiCodeEditGetMargins(pCodeEdit), &fTextOriginX);
	XUI_TEST_CHECK(iRet == XUI_OK, "diagnostic text origin");
	fLineNumberX = 20.0f;
	iMarginCount = xuiCodeMarginModelGetCount(xuiCodeEditGetMargins(pCodeEdit));
	for ( iLine = 0; iLine < iMarginCount; iLine++ ) {
		iRet = xuiCodeMarginModelGet(xuiCodeEditGetMargins(pCodeEdit), iLine, &tMargin);
		XUI_TEST_CHECK(iRet == XUI_OK, "margin cursor geometry");
		if ( tMargin.iKind == XUI_CODE_MARGIN_LINE_NUMBER ) {
			fLineNumberX += tMargin.fWidth * 0.5f;
			break;
		}
		fLineNumberX += tMargin.fWidth;
	}
	XUI_TEST_CHECK(iLine < iMarginCount, "line number margin found");
	XUI_TEST_CHECK(tMargin.fWidth < 44.0f,
		"line number margin automatically fits the current line count");
	iRet = xuiCodeEditGetLineNumberLayout(pCodeEdit,
		&bLineNumberAutoWidth, &fLineNumberPadding, &iLineNumberAlign);
	XUI_TEST_CHECK(iRet == XUI_OK && bLineNumberAutoWidth == 1 &&
		fLineNumberPadding == 2.0f && iLineNumberAlign == XUI_TEXT_ALIGN_RIGHT,
		"line number layout defaults to automatic right aligned 2px padding");
	iRet = xuiCodeEditSetLineNumberLayout(pCodeEdit, 1, 2.0f,
		XUI_TEXT_ALIGN_RIGHT);
	XUI_TEST_CHECK(iRet == XUI_OK, "line number layout accepts compact padding");
	iRet = xuiCodeEditSetLineNumberLayout(pCodeEdit, 1, 2.0f,
		XUI_TEXT_ALIGN_RIGHT);
	XUI_TEST_CHECK(iRet == XUI_OK, "line number layout restores default padding");
	XUI_TEST_CHECK(xuiQueryCursor(pContext, (int)fLineNumberX, 39) == XUI_CURSOR_ARROW,
		"codeedit margin uses arrow cursor");
	XUI_TEST_CHECK(xuiQueryCursor(pContext, (int)(20.0f + fTextOriginX + 8.0f), 39) == XUI_CURSOR_IBEAM,
		"codeedit text area uses ibeam cursor");
	fDiagnosticX = 20.0f + fTextOriginX + 4.0f + fPointerCharWidth * 5.0f;
	fDiagnosticY = 30.0f + 4.0f + 18.0f + 9.0f;
	memset(&tDiagnosticHit, 0, sizeof(tDiagnosticHit));
	iRet = xuiCodeEditHitTestDiagnostic(pCodeEdit, fDiagnosticX, fDiagnosticY, &tDiagnosticHit);
	XUI_TEST_CHECK(iRet == XUI_OK && tDiagnosticHit.iIndex == 0 && strcmp(tDiagnosticHit.tDiagnostic.sMessage, "diagnostic") == 0 && tDiagnosticHit.tRect.fW > 0.0f, "diagnostic hit test");
	iRet = xuiCodeEditHitTestDiagnostic(pCodeEdit, fDiagnosticX + 120.0f, fDiagnosticY, &tDiagnosticHit);
	XUI_TEST_CHECK(iRet == XUI_ERROR_UNSUPPORTED, "diagnostic hit test outside range");
	iRet = xuiCodeEditSetDiagnosticHover(pCodeEdit, __xuiCodeEditDiagnosticHover, &tDiagnosticHover);
	XUI_TEST_CHECK(iRet == XUI_OK, "diagnostic hover callback set");
	iRet = xuiInputPointerMove(pContext, fDiagnosticX, fDiagnosticY, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && tDiagnosticHover.iEnterCount == 1 && tDiagnosticHover.iLastIndex == 0 && strcmp(tDiagnosticHover.sLastMessage, "diagnostic") == 0, "diagnostic hover enter notification");
	iRet = xuiInputPointerMove(pContext, fDiagnosticX + 1.0f, fDiagnosticY, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && tDiagnosticHover.iEnterCount == 1, "diagnostic hover does not repeat within range");
	iRet = xuiInputPointerMove(pContext, fDiagnosticX + 120.0f, fDiagnosticY, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && tDiagnosticHover.iLeaveCount == 1 && tDiagnosticHover.iLastIndex == -1, "diagnostic hover leave notification");
	for ( iLine = 0; iLine < (int)(sizeof(arrDiagnostics) / sizeof(arrDiagnostics[0])); iLine++ ) {
		memset(&arrDiagnostics[iLine], 0, sizeof(arrDiagnostics[iLine]));
		arrDiagnostics[iLine].iSize = sizeof(arrDiagnostics[iLine]);
		arrDiagnostics[iLine].tRange.iStart = 18;
		arrDiagnostics[iLine].tRange.iEnd = 24;
		arrDiagnostics[iLine].iSeverity = XUI_CODE_DIAGNOSTIC_ERROR;
		arrDiagnostics[iLine].sMessage = "bulk diagnostic";
	}
	iRet = xuiCodeAnnotationSetDiagnostics(xuiCodeEditGetAnnotations(pCodeEdit),
		arrDiagnostics, (int)(sizeof(arrDiagnostics) / sizeof(arrDiagnostics[0])));
	if ( iRet == XUI_OK ) iRet = xuiWidgetInvalidate(pCodeEdit,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet == XUI_OK ) iRet = xuiRender(pContext, pTarget, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "bulk diagnostics render with reusable scratch");
	memset(&tDiagnosticHit, 0, sizeof(tDiagnosticHit));
	iRet = xuiCodeEditHitTestDiagnostic(pCodeEdit, fDiagnosticX, fDiagnosticY,
		&tDiagnosticHit);
	XUI_TEST_CHECK(iRet == XUI_OK && tDiagnosticHit.iIndex == 0 &&
		strcmp(tDiagnosticHit.tDiagnostic.sMessage, "bulk diagnostic") == 0,
		"bulk diagnostics hit test with reusable scratch");
	iTokenCount = xuiCodeTokenBufferGetCount(xuiCodeEditGetTokenBuffer(pCodeEdit));
	XUI_TEST_CHECK(iTokenCount > 0, "render populates token buffer");
	arrStyleProperties[0] = __xuiCodeEditStyleColorProp("codeedit.current_line.color", iCurrentLineColor);
	arrStyleProperties[1] = __xuiCodeEditStyleColorProp("codeedit.readonly.background_color", iReadonlyBackgroundColor);
	iRet = xuiWidgetSetInlineStyle(pCodeEdit, arrStyleProperties, 2);
	XUI_TEST_CHECK(iRet == XUI_OK, "base render inline styles set");
	xuiTestSurfaceReset(pCodeCache);
	(void)xuiTestSurfaceGetRectFillColorCount(pCodeCache, iCurrentLineColor);
	(void)xuiTestSurfaceGetRectFillColorCount(pCodeCache, iReadonlyBackgroundColor);
	iRet = xuiRender(pContext, pTarget, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "base render styled");
	pCodeCache = xuiWidgetGetCacheSurface(pCodeEdit, xuiWidgetGetStateId(pCodeEdit));
	XUI_TEST_CHECK(xuiTestSurfaceGetRectFillColorCount(pCodeCache, iCurrentLineColor) > 0, "current line renders");
	XUI_TEST_CHECK(xuiTestSurfaceGetRectFillColorCount(pCodeCache, iReadonlyBackgroundColor) > 0, "readonly background renders");
	iRet = xuiWidgetSetInlineStyle(pCodeEdit, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "base render inline styles clear");
	tProperty = __xuiCodeEditStyleColorProp("codeedit.diagnostic.error.color", iDiagnosticColor);
	iRet = xuiWidgetSetInlineStyle(pCodeEdit, &tProperty, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "diagnostic inline style set");
	xuiTestSurfaceReset(pCodeCache);
	iRet = xuiRender(pContext, pTarget, NULL, 0);
	pCodeCache = xuiWidgetGetCacheSurface(pCodeEdit, xuiWidgetGetStateId(pCodeEdit));
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTestSurfaceGetRectFillColorCount(pCodeCache, iDiagnosticColor) > 0, "diagnostic underline renders");
	iRet = xuiWidgetSetInlineStyle(pCodeEdit, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "diagnostic inline style clear");
	XUI_TEST_CHECK(xuiWidgetIsType(pCodeEdit, pType), "widget type");
	XUI_TEST_CHECK(xuiCodeEditGetDocument(pCodeEdit) != NULL, "document handle");
	XUI_TEST_CHECK(xuiCodeEditGetSelection(pCodeEdit) != NULL, "selection handle");
	XUI_TEST_CHECK(xuiCodeEditGetTheme(pCodeEdit) != NULL, "theme handle");
	XUI_TEST_CHECK(xuiCodeEditGetFoldState(pCodeEdit) != NULL, "fold state handle");
	XUI_TEST_CHECK(xuiCodeEditGetAnnotations(pCodeEdit) != NULL, "annotation handle");
	XUI_TEST_CHECK(xuiCodeEditGetTokenBuffer(pCodeEdit) != NULL, "token buffer handle");
	XUI_TEST_CHECK(xuiCodeEditGetProviders(pCodeEdit) != NULL, "provider handle");
	XUI_TEST_CHECK(xuiCodeEditGetMargins(pCodeEdit) != NULL, "margin handle");
	XUI_TEST_CHECK(xuiCodeEditGetCommandMap(pCodeEdit) != NULL, "command map handle");
	XUI_TEST_CHECK(xuiCodeEditGetLanguageRegistry(pCodeEdit) != NULL, "language registry handle");
	pMenu = xuiCodeEditGetMenuWidget(pCodeEdit);
	XUI_TEST_CHECK(pMenu != NULL, "menu handle");
	XUI_TEST_CHECK(strcmp(xuiCodeEditGetText(pCodeEdit), "int main(void) {\n\treturn 0;\n}\n") == 0, "initial text");
	XUI_TEST_CHECK(xuiCodeEditIsReadonly(pCodeEdit) == 1, "readonly initial");
	XUI_TEST_CHECK(xuiWidgetGetImeMode(pCodeEdit) == XUI_IME_DISABLED, "initial readonly code editor disables IME");
	XUI_TEST_CHECK(xuiCodeEditGetDisplayOptions(pCodeEdit) == 0u, "display options initial");

	memset(&tBracketDesc, 0, sizeof(tBracketDesc));
	tBracketDesc.iSize = sizeof(tBracketDesc);
	tBracketDesc.pFont = pFont;
	tBracketDesc.sText = "{ /* ([)] */ }\n";
	tBracketDesc.sLanguage = "c";
	iRet = xuiCodeEditCreate(pContext, &pBracketEdit, &tBracketDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pBracketEdit != NULL &&
		xuiCodeEditGetBracketMatching(pBracketEdit) == 1,
		"bracket matching enabled by default");
	xuiWidgetSetRect(pBracketEdit, (xui_rect_t){330.0f, 30.0f, 280.0f, 120.0f});
	iRet = xuiWidgetAddChild(pRoot, pBracketEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "bracket editor add child");
	arrBracketStyleProperties[0] = __xuiCodeEditStyleColorProp(
		"codeedit.bracket_match.background_color", iBracketBackgroundColor);
	arrBracketStyleProperties[1] = __xuiCodeEditStyleColorProp(
		"codeedit.bracket_match.border_color", iBracketBorderColor);
	arrBracketStyleProperties[2] = __xuiCodeEditStyleColorProp(
		"codeedit.bracket_unmatched.border_color", iBracketUnmatchedColor);
	iRet = xuiWidgetSetInlineStyle(pBracketEdit, arrBracketStyleProperties, 3);
	if ( iRet == XUI_OK ) iRet = xuiCodeSelectionSetRange(
		xuiCodeEditGetSelection(pBracketEdit),
		xuiCodeEditGetDocument(pBracketEdit), 1, 1);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	if ( iRet == XUI_OK ) iRet = xuiUpdate(pContext, 0.016f);
	if ( iRet == XUI_OK ) iRet = xuiRender(pContext, pTarget, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "syntax-aware bracket match render");
	pBracketCache = xuiWidgetGetCacheSurface(pBracketEdit,
		xuiWidgetGetStateId(pBracketEdit));
	XUI_TEST_CHECK(pBracketCache != NULL &&
		xuiTestSurfaceGetRectFillColorCount(pBracketCache,
			iBracketBackgroundColor) == 2 &&
		xuiTestSurfaceGetRectFillColorCount(pBracketCache,
			iBracketBorderColor) == 2 &&
		xuiTestSurfaceGetRectFillColorCount(pBracketCache,
			iBracketUnmatchedColor) == 0,
		"brackets in comments do not disturb syntax-aware matching");

	iRet = xuiCodeEditSetText(pBracketEdit, "([)]");
	if ( iRet == XUI_OK ) iRet = xuiCodeSelectionSetRange(
		xuiCodeEditGetSelection(pBracketEdit),
		xuiCodeEditGetDocument(pBracketEdit), 1, 1);
	if ( iRet == XUI_OK ) iRet = xuiUpdate(pContext, 0.016f);
	xuiTestSurfaceReset(pBracketCache);
	if ( iRet == XUI_OK ) iRet = xuiRender(pContext, pTarget, NULL, 0);
	pBracketCache = xuiWidgetGetCacheSurface(pBracketEdit,
		xuiWidgetGetStateId(pBracketEdit));
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiTestSurfaceGetRectFillColorCount(pBracketCache,
			iBracketBackgroundColor) == 0 &&
		xuiTestSurfaceGetRectFillColorCount(pBracketCache,
			iBracketUnmatchedColor) == 1,
		"mixed invalid nesting renders one unmatched bracket");
	iRet = xuiCodeEditSetLanguage(pBracketEdit, "");
	if ( iRet == XUI_OK ) iRet = xuiCodeEditSetText(pBracketEdit, "[plain]");
	if ( iRet == XUI_OK ) iRet = xuiCodeSelectionSetRange(
		xuiCodeEditGetSelection(pBracketEdit),
		xuiCodeEditGetDocument(pBracketEdit), 1, 1);
	if ( iRet == XUI_OK ) iRet = xuiUpdate(pContext, 0.016f);
	xuiTestSurfaceReset(pBracketCache);
	if ( iRet == XUI_OK ) iRet = xuiRender(pContext, pTarget, NULL, 0);
	pBracketCache = xuiWidgetGetCacheSurface(pBracketEdit,
		xuiWidgetGetStateId(pBracketEdit));
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiTestSurfaceGetRectFillColorCount(pBracketCache,
			iBracketBackgroundColor) == 2 &&
		xuiTestSurfaceGetRectFillColorCount(pBracketCache,
			iBracketBorderColor) == 2,
		"plain language matches raw bracket bytes");
	tBracketRect = xuiTestSurfaceGetLastRectFillColorRect(pBracketCache,
		iBracketBorderColor);
	iRet = xuiCodeEditGetOffsetRect(pBracketEdit, 6, &tBracketOffsetRect);
	tBracketWorldRect = xuiWidgetGetWorldRect(pBracketEdit);
	XUI_TEST_CHECK(iRet == XUI_OK && tBracketRect.fX ==
		(tBracketOffsetRect.fX - tBracketWorldRect.fX),
		"bracket decoration uses the cluster origin without a local offset");
	iRet = xuiCodeEditSetBracketMatching(pBracketEdit, 0);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiCodeEditGetBracketMatching(pBracketEdit) == 0,
		"bracket matching runtime disable");
	xuiTestSurfaceReset(pBracketCache);
	iRet = xuiRender(pContext, pTarget, NULL, 0);
	pBracketCache = xuiWidgetGetCacheSurface(pBracketEdit,
		xuiWidgetGetStateId(pBracketEdit));
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiTestSurfaceGetRectFillColorCount(pBracketCache,
			iBracketBackgroundColor) == 0 &&
		xuiTestSurfaceGetRectFillColorCount(pBracketCache,
			iBracketBorderColor) == 0 &&
		xuiTestSurfaceGetRectFillColorCount(pBracketCache,
			iBracketUnmatchedColor) == 0,
		"disabled bracket matching draws no decoration");
	iRet = xuiCodeEditSetBracketMatching(pBracketEdit, 1);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiCodeEditGetBracketMatching(pBracketEdit) == 1,
		"bracket matching runtime re-enable");
	xuiWidgetDestroy(pBracketEdit);
	pBracketEdit = NULL;
	pBracketCache = NULL;
	tBracketDesc.iFlags = (int)XUI_CODE_EDIT_DISABLE_BRACKET_MATCH;
	iRet = xuiCodeEditCreate(pContext, &pBracketEdit, &tBracketDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pBracketEdit != NULL &&
		xuiCodeEditGetBracketMatching(pBracketEdit) == 0,
		"bracket matching descriptor disable flag");
	xuiWidgetDestroy(pBracketEdit);
	pBracketEdit = NULL;

	iRet = xuiCodeMarginModelGetCount(xuiCodeEditGetMargins(pCodeEdit));
	XUI_TEST_CHECK(iRet == 6, "default margin count");
	iRet = xuiCodeMarginModelGet(xuiCodeEditGetMargins(pCodeEdit), 0, &tMargin);
	XUI_TEST_CHECK(iRet == XUI_OK && tMargin.iKind == XUI_CODE_MARGIN_CHANGE, "change margin");
	iRet = xuiCodeMarginModelGetTotalWidth(xuiCodeEditGetMargins(pCodeEdit), &fTextOriginX);
	XUI_TEST_CHECK(iRet == XUI_OK && fTextOriginX > 0.0f, "margin total width");
	pHScrollBar = xuiCodeEditGetHScrollBarWidget(pCodeEdit);
	pVScrollBar = xuiCodeEditGetVScrollBarWidget(pCodeEdit);
	XUI_TEST_CHECK(pHScrollBar != NULL && pVScrollBar != NULL, "codeedit initial internal scrollbars");
	XUI_TEST_CHECK(xuiWidgetGetParent(pHScrollBar) == pCodeEdit && xuiWidgetGetParent(pVScrollBar) == pCodeEdit, "codeedit initial scrollbar parent");
	XUI_TEST_CHECK(!xuiWidgetGetVisible(pHScrollBar) && !xuiWidgetGetVisible(pVScrollBar), "codeedit scrollbars hidden for short content");
	iRet = __xuiCodeEditPointerDown(pContext, fLineNumberX, 39.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit line gutter pointer down");
	iRet = __xuiCodeEditPointerMove(pContext, fLineNumberX, 57.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit line gutter pointer move");
	iRet = xuiCodeDocumentGetLineRange(xuiCodeEditGetDocument(pCodeEdit), 2, &iLine, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit line gutter expected range");
	iRet = xuiCodeSelectionGetRange(xuiCodeEditGetSelection(pCodeEdit), &iSelectStart, &iSelectEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iSelectStart == 0 && iSelectEnd == iLine,
		"codeedit gutter drag selects complete lines");
	iRet = __xuiCodeEditPointerUp(pContext, fLineNumberX, 57.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit line gutter pointer up");
	iRet = xuiInputPointerDownEx(pContext, 1201u, XUI_POINTER_TYPE_TOUCH,
		(int)fLineNumberX, 39, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiCodeSelectionGetRange(
		xuiCodeEditGetSelection(pCodeEdit), &iSelectStart, &iSelectEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iSelectStart == 0 && iSelectEnd > 0 &&
		xuiGetPointerCaptureEx(pContext, 1201u, XUI_POINTER_TYPE_TOUCH) == pCodeEdit,
		"codeedit owner touch captures line gutter selection");
	iLine = iSelectEnd;
	iRet = xuiInputPointerDownEx(pContext, 1202u, XUI_POINTER_TYPE_TOUCH,
		(int)fLineNumberX, 75, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerMoveEx(pContext, 1202u,
		XUI_POINTER_TYPE_TOUCH, (int)fLineNumberX, 75, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUpEx(pContext, 1202u,
		XUI_POINTER_TYPE_TOUCH, (int)fLineNumberX, 75, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiCodeSelectionGetRange(
		xuiCodeEditGetSelection(pCodeEdit), &iSelectStart, &iSelectEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iSelectStart == 0 && iSelectEnd == iLine &&
		xuiGetPointerCaptureEx(pContext, 1201u, XUI_POINTER_TYPE_TOUCH) == pCodeEdit &&
		xuiGetPointerCaptureEx(pContext, 1202u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"unrelated touch cannot change codeedit gutter selection or release owner");
	iRet = xuiInputPointerMoveEx(pContext, 1201u, XUI_POINTER_TYPE_TOUCH,
		(int)fLineNumberX, 57, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiCodeDocumentGetLineRange(
		xuiCodeEditGetDocument(pCodeEdit), 2, &iLine, NULL);
	if ( iRet == XUI_OK ) iRet = xuiCodeSelectionGetRange(
		xuiCodeEditGetSelection(pCodeEdit), &iSelectStart, &iSelectEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iSelectStart == 0 && iSelectEnd == iLine,
		"codeedit owner touch extends gutter selection");
	iRet = xuiInputPointerUpEx(pContext, 1201u, XUI_POINTER_TYPE_TOUCH,
		(int)fLineNumberX, 57, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 1201u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"codeedit owner touch releases gutter selection capture");
	iMarginCount = xuiCodeCommandMapGetCount(xuiCodeEditGetCommandMap(pCodeEdit));
	XUI_TEST_CHECK(iMarginCount > 0, "command map defaults");
	iCustomMarginCallbackCount = 0;
	iRet = __xuiCodeEditPointerDown(pContext, 20.0f + fTextOriginX - 5.0f, 30.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && iCustomMarginCallbackCount == 1, "custom margin pointer down event");
	iRet = __xuiCodeEditPointerUp(pContext, 20.0f + fTextOriginX - 5.0f, 30.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && iCustomMarginCallbackCount == 2, "custom margin pointer up event");
	iOverflowMarginCallbackCount = 0;
	for ( iLine = 21; iLine <= 30; iLine++ ) {
		tCustomMargin.iId = iLine;
		tCustomMargin.fWidth = 1.0f;
		tCustomMargin.onRender = (iLine == 30) ? __xuiCodeEditCustomMarginRender : NULL;
		tCustomMargin.onEvent = NULL;
		tCustomMargin.pUser = &iOverflowMarginCallbackCount;
		iRet = xuiCodeMarginModelAdd(xuiCodeEditGetMargins(pCodeEdit), &tCustomMargin);
		XUI_TEST_CHECK(iRet == XUI_OK, "extended custom margin add");
	}
	iRet = xuiWidgetInvalidate(pCodeEdit,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet == XUI_OK ) iRet = xuiRender(pContext, pTarget, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && iOverflowMarginCallbackCount > 0,
		"codeedit renders custom margins beyond former fixed capacity");
	for ( iLine = 21; iLine <= 30; iLine++ ) {
		iRet = xuiCodeMarginModelRemove(xuiCodeEditGetMargins(pCodeEdit), iLine);
		XUI_TEST_CHECK(iRet == XUI_OK, "extended custom margin remove");
	}
	iRet = xuiCodeFoldStateGetRange(xuiCodeEditGetFoldState(pCodeEdit), 0, &tFoldRange);
	XUI_TEST_CHECK(iRet == XUI_OK && (tFoldRange.iFlags & XUI_CODE_FOLD_COLLAPSED) == 0u, "fold margin initially expanded");
	iRet = __xuiCodeEditPointerDown(pContext, 20.0f + 4.0f + 16.0f + 7.0f, 30.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "fold margin pointer down");
	iRet = xuiCodeFoldStateGetRange(xuiCodeEditGetFoldState(pCodeEdit), 0, &tFoldRange);
	XUI_TEST_CHECK(iRet == XUI_OK && (tFoldRange.iFlags & XUI_CODE_FOLD_COLLAPSED) != 0u, "fold margin toggles collapsed");
	iRet = __xuiCodeEditPointerUp(pContext, 20.0f + 4.0f + 16.0f + 7.0f, 30.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "fold margin pointer up");
	iRet = __xuiCodeEditPointerDown(pContext, 20.0f + 4.0f + 16.0f + 7.0f, 30.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "fold margin expand pointer down");
	iRet = xuiCodeFoldStateGetRange(xuiCodeEditGetFoldState(pCodeEdit), 0, &tFoldRange);
	XUI_TEST_CHECK(iRet == XUI_OK && (tFoldRange.iFlags & XUI_CODE_FOLD_COLLAPSED) == 0u, "fold margin toggles expanded");
	iRet = __xuiCodeEditPointerUp(pContext, 20.0f + 4.0f + 16.0f + 7.0f, 30.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "fold margin expand pointer up");
	iRet = __xuiCodeEditPointerDown(pContext, 20.0f + 4.0f + 8.0f, 30.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "marker margin pointer down consumes event");
	iRet = __xuiCodeEditPointerUp(pContext, 20.0f + 4.0f + 8.0f, 30.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "marker margin pointer up");

	iRet = xuiCodeEditSetReadonly(pCodeEdit, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeEditIsReadonly(pCodeEdit) == 0, "readonly set");
	iRet = xuiCodeEditSetText(pCodeEdit, "alpha\r\nbeta");
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pCodeEdit), "alpha\nbeta") == 0, "set text");
	iRet = xuiCodeDocumentGetLastEditRange(xuiCodeEditGetDocument(pCodeEdit), &tRange);
	XUI_TEST_CHECK(iRet == XUI_OK && tRange.iStart == 0 && tRange.iEnd == 10, "document edit range");
	iRet = xuiCodeEditSetText(pCodeEdit, "\xC3\x28");
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && strstr(xuiCodeEditGetLastError(pCodeEdit), "UTF-8") != NULL, "codeedit invalid utf8 error");
	iRet = xuiCodeEditSetText(pCodeEdit, "alpha\nbeta");
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeEditGetLastError(pCodeEdit)[0] == '\0', "codeedit error clears after set text");
	iRet = xuiCodeEditGetLineChange(pCodeEdit, 0, &iLineChange);
	XUI_TEST_CHECK(iRet == XUI_OK && iLineChange == XUI_CODE_LINE_CHANGE_NONE,
		"clean document starts without line changes");
	iRet = xuiCodeDocumentReplace(xuiCodeEditGetDocument(pCodeEdit), 0, 1, "A");
	if ( iRet == XUI_OK ) iRet = xuiCodeEditGetLineChange(pCodeEdit, 0, &iLineChange);
	XUI_TEST_CHECK(iRet == XUI_OK && iLineChange == XUI_CODE_LINE_CHANGE_MODIFIED,
		"same-line edit records a modified line");
	iRet = xuiCodeDocumentSetDirty(xuiCodeEditGetDocument(pCodeEdit), 0);
	if ( iRet == XUI_OK ) iRet = xuiCodeEditGetLineChange(pCodeEdit, 0, &iLineChange);
	XUI_TEST_CHECK(iRet == XUI_OK && iLineChange == XUI_CODE_LINE_CHANGE_NONE,
		"new save baseline clears line changes");
	iRet = xuiCodeEditSetText(pCodeEdit, "alpha\nbeta");
	if ( iRet == XUI_OK ) iRet = xuiCodeDocumentInsert(
		xuiCodeEditGetDocument(pCodeEdit), 0, "new\n");
	if ( iRet == XUI_OK ) iRet = xuiCodeEditGetLineChange(pCodeEdit, 0, &iLineChange);
	XUI_TEST_CHECK(iRet == XUI_OK && iLineChange == XUI_CODE_LINE_CHANGE_ADDED,
		"whole-line insertion records an added line");
	iRet = xuiCodeEditSetText(pCodeEdit, "alpha\nbeta");
	if ( iRet == XUI_OK ) iRet = xuiCodeDocumentDelete(
		xuiCodeEditGetDocument(pCodeEdit), 5, 6);
	if ( iRet == XUI_OK ) iRet = xuiCodeEditGetLineChange(pCodeEdit, 0, &iLineChange);
	XUI_TEST_CHECK(iRet == XUI_OK && iLineChange == XUI_CODE_LINE_CHANGE_DELETED,
		"line deletion records a deletion marker on the surviving line");
	iRet = xuiCodeEditSetText(pCodeEdit, "alpha\nbeta");
	XUI_TEST_CHECK(iRet == XUI_OK, "line change test restores document");
	iRet = xuiSetFocusWidget(pContext, pCodeEdit);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetFocusWidget(pContext) == pCodeEdit, "focus codeedit");
	XUI_TEST_CHECK(xuiWidgetGetImeMode(pCodeEdit) == XUI_IME_ENABLED && xuiHasImeCandidateRect(pContext), "ime enabled on focus");
	tImeRect = xuiGetImeCandidateRect(pContext);
	XUI_TEST_CHECK(tImeRect.fX >= 20.0f && tImeRect.fY >= 30.0f && tImeRect.fW > 0.0f && tImeRect.fH > 0.0f, "ime candidate rect");
	fImeInitialX = tImeRect.fX;
	iRet = xuiCodeSelectionSetRange(xuiCodeEditGetSelection(pCodeEdit), xuiCodeEditGetDocument(pCodeEdit), 5, 5);
	XUI_TEST_CHECK(iRet == XUI_OK, "caret set");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "caret IME layout refresh");
	tImeRect = xuiGetImeCandidateRect(pContext);
	XUI_TEST_CHECK(tImeRect.fX > fImeInitialX, "IME candidate rect follows caret");
	iRet = __xuiCodeEditDispatchText(pContext, '!');
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pCodeEdit), "alpha!\nbeta") == 0, "text event insert");
	iRet = __xuiCodeEditDispatchKey(pContext, XUI_KEY_BACKSPACE, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pCodeEdit), "alpha\nbeta") == 0, "key command delete back");
	iRet = __xuiCodeEditDispatchText(pContext, 0x4F60u);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pCodeEdit), "alpha\xE4\xBD\xA0\nbeta") == 0, "unicode text event insert");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "unicode layout");
	iRet = xuiRender(pContext, pTarget, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "unicode render");
	XUI_TEST_CHECK(tState.iFrameRequestCount > 0 && tState.fLastFrameDelay > 0.40f &&
		tState.fLastFrameDelay <= 0.53f, "focused caret schedules on-demand frame");
	xuiTestRecorderSetClockSeconds(&tState, 1.54);
	iRet = xuiUpdate(pContext, 0.016f);
	XUI_TEST_CHECK(iRet == XUI_OK, "caret monotonic clock update");
	tState.iFrameRequestCount = 0;
	iRet = xuiRender(pContext, pTarget, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && tState.iFrameRequestCount > 0 &&
		tState.fLastFrameDelay > 0.40f && tState.fLastFrameDelay <= 0.53f,
		"caret reschedules after monotonic toggle");
	iRet = __xuiCodeEditDispatchKey(pContext, XUI_KEY_BACKSPACE, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pCodeEdit), "alpha\nbeta") == 0, "unicode backspace deletes character");
	iRet = xuiCodeEditSetText(pCodeEdit, "A\xE4\xBD\xA0\xF0\x9F\x99\x82" "B");
	XUI_TEST_CHECK(iRet == XUI_OK, "shaped hit-test text");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "shaped hit-test layout");
	iRet = xuiRender(pContext, pTarget, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "shaped hit-test render");
	iRet = xuiCodeEditGetOffsetRect(pCodeEdit, 1, &tRangeRect);
	XUI_TEST_CHECK(iRet == XUI_OK, "shaped hit-test first cluster rect");
	{
		xui_rect_t tNextRect;
		xui_interaction_policy_t tHitTestPolicy;
		float fMidpoint;
		iRet = xuiGetInteractionPolicy(pContext, &tHitTestPolicy);
		XUI_TEST_CHECK(iRet == XUI_OK, "shaped hit-test interaction policy");
		tHitTestPolicy.iDoubleClickWidth = 1;
		tHitTestPolicy.iDoubleClickHeight = 1;
		iRet = xuiSetInteractionPolicy(pContext, &tHitTestPolicy);
		XUI_TEST_CHECK(iRet == XUI_OK, "shaped hit-test isolates single clicks");
		iRet = xuiCodeEditGetOffsetRect(pCodeEdit, 4, &tNextRect);
		XUI_TEST_CHECK(iRet == XUI_OK && tNextRect.fX > tRangeRect.fX, "shaped hit-test CJK boundary rect");
		fMidpoint = (tRangeRect.fX + tNextRect.fX) * 0.5f;
		iRet = __xuiCodeEditPointerDown(pContext, fMidpoint - 1.0f, tRangeRect.fY + 4.0f);
		if ( iRet == XUI_OK ) iRet = __xuiCodeEditPointerUp(pContext, fMidpoint - 1.0f, tRangeRect.fY + 4.0f);
		XUI_TEST_CHECK(iRet == XUI_OK, "shaped hit-test leading click");
		iRet = xuiCodeSelectionGetState(xuiCodeEditGetSelection(pCodeEdit), &tSelection);
		XUI_TEST_CHECK(iRet == XUI_OK && tSelection.iCaretOffset == 1, "shaped hit-test leading cluster boundary");
		iRet = __xuiCodeEditPointerDown(pContext, fMidpoint + 1.0f, tRangeRect.fY + 4.0f);
		if ( iRet == XUI_OK ) iRet = __xuiCodeEditPointerUp(pContext, fMidpoint + 1.0f, tRangeRect.fY + 4.0f);
		XUI_TEST_CHECK(iRet == XUI_OK, "shaped hit-test trailing click");
		iRet = xuiCodeSelectionGetState(xuiCodeEditGetSelection(pCodeEdit), &tSelection);
		XUI_TEST_CHECK(iRet == XUI_OK && tSelection.iCaretOffset == 4, "shaped hit-test trailing cluster boundary");
		iRet = xuiCodeEditSetText(pCodeEdit, "\tA");
		XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeEditSetTabColumns(pCodeEdit, 8) == XUI_OK, "tab layout cache invalidation setup");
		iRet = xuiCodeEditGetOffsetRect(pCodeEdit, 1, &tNextRect);
		XUI_TEST_CHECK(iRet == XUI_OK && tNextRect.fX > tRangeRect.fX, "tab layout cache invalidated");
		(void)xuiCodeEditSetTabColumns(pCodeEdit, 4);
	}
	iRet = xuiCodeEditSetText(pCodeEdit, "alpha\nbeta");
	XUI_TEST_CHECK(iRet == XUI_OK, "restore text after shaped hit-test");
	{
		xui_rect_t tClickRect;
		xui_rect_t tDragRect;

		iRet = xuiCodeEditGetOffsetRect(pCodeEdit, 1, &tClickRect);
		XUI_TEST_CHECK(iRet == XUI_OK, "Shift-click initial caret rect");
		iRet = __xuiCodeEditPointerDown(pContext, tClickRect.fX, tClickRect.fY + 4.0f);
		if ( iRet == XUI_OK ) iRet = __xuiCodeEditPointerUp(pContext, tClickRect.fX, tClickRect.fY + 4.0f);
		if ( iRet == XUI_OK ) iRet = __xuiCodeEditDispatchKey(pContext, XUI_KEY_RIGHT, 0);
		if ( iRet == XUI_OK ) iRet = xuiCodeSelectionGetState(xuiCodeEditGetSelection(pCodeEdit), &tSelection);
		XUI_TEST_CHECK(iRet == XUI_OK && tSelection.iAnchorOffset == 2 && tSelection.iCaretOffset == 2,
			"keyboard moves caret away from last click");

		iRet = xuiCodeEditGetOffsetRect(pCodeEdit, 4, &tClickRect);
		if ( iRet == XUI_OK ) iRet = xuiCodeEditGetOffsetRect(pCodeEdit, 8, &tDragRect);
		if ( iRet == XUI_OK ) iRet = xuiInputSetModifiers(pContext, XUI_MOD_SHIFT);
		if ( iRet == XUI_OK ) iRet = __xuiCodeEditPointerDown(pContext, tClickRect.fX, tClickRect.fY + 4.0f);
		if ( iRet == XUI_OK ) iRet = xuiCodeSelectionGetState(xuiCodeEditGetSelection(pCodeEdit), &tSelection);
		XUI_TEST_CHECK(iRet == XUI_OK && tSelection.iAnchorOffset == 2 && tSelection.iCaretOffset == 4,
			"Shift-click extends from the keyboard caret");
		iRet = __xuiCodeEditPointerMove(pContext, tDragRect.fX, tDragRect.fY + 4.0f);
		if ( iRet == XUI_OK ) iRet = __xuiCodeEditPointerUp(pContext, tDragRect.fX, tDragRect.fY + 4.0f);
		if ( iRet == XUI_OK ) iRet = xuiInputSetModifiers(pContext, 0u);
		if ( iRet == XUI_OK ) iRet = xuiCodeSelectionGetState(xuiCodeEditGetSelection(pCodeEdit), &tSelection);
		XUI_TEST_CHECK(iRet == XUI_OK && tSelection.iAnchorOffset == 2 && tSelection.iCaretOffset == 8,
			"drag after Shift-click keeps the same selection anchor");

		iRet = __xuiCodeEditPointerDown(pContext, tDragRect.fX, tDragRect.fY + 4.0f);
		if ( iRet == XUI_OK ) iRet = __xuiCodeEditPointerUp(pContext, tClickRect.fX, tClickRect.fY + 4.0f);
		if ( iRet == XUI_OK ) iRet = xuiCodeSelectionGetState(xuiCodeEditGetSelection(pCodeEdit), &tSelection);
		XUI_TEST_CHECK(iRet == XUI_OK && tSelection.iAnchorOffset == 8 && tSelection.iCaretOffset == 4 &&
			xuiGetPointerCapture(pContext) == NULL, "backward selection uses release without a move");

		iRet = __xuiCodeEditPointerDown(pContext, tClickRect.fX, tClickRect.fY + 4.0f);
		if ( iRet == XUI_OK ) iRet = __xuiCodeEditPointerMove(pContext, tDragRect.fX, tDragRect.fY + 4.0f);
		if ( iRet == XUI_OK ) iRet = xuiRenderPrepare(pContext);
		if ( iRet == XUI_OK ) iRet = __xuiCodeEditPointerMove(pContext, tDragRect.fX + 1, tDragRect.fY + 4.0f);
		XUI_TEST_CHECK(iRet == XUI_OK && !(xuiWidgetGetDirtyFlags(pCodeEdit) & XUI_WIDGET_DIRTY_CACHE),
			"drag within the same caret stop keeps the paint cache");
		if ( iRet == XUI_OK ) iRet = __xuiCodeEditPointerUp(pContext, tClickRect.fX, tClickRect.fY + 4.0f);
		if ( iRet == XUI_OK ) iRet = xuiCodeSelectionGetState(xuiCodeEditGetSelection(pCodeEdit), &tSelection);
		XUI_TEST_CHECK(iRet == XUI_OK && tSelection.iAnchorOffset == 4 && tSelection.iCaretOffset == 4,
			"release back at the anchor supersedes the last move");

		iRet = xuiCodeSelectionSetRange(xuiCodeEditGetSelection(pCodeEdit),
			xuiCodeEditGetDocument(pCodeEdit), 5, 3);
		if ( iRet == XUI_OK ) iRet = xuiCodeEditGetOffsetRect(pCodeEdit, 1, &tClickRect);
		if ( iRet == XUI_OK ) iRet = xuiInputSetModifiers(pContext, XUI_MOD_SHIFT);
		if ( iRet == XUI_OK ) iRet = __xuiCodeEditPointerDown(pContext, tClickRect.fX, tClickRect.fY + 4.0f);
		if ( iRet == XUI_OK ) iRet = __xuiCodeEditPointerUp(pContext, tClickRect.fX, tClickRect.fY + 4.0f);
		if ( iRet == XUI_OK ) iRet = xuiInputSetModifiers(pContext, 0u);
		if ( iRet == XUI_OK ) iRet = xuiCodeSelectionGetState(xuiCodeEditGetSelection(pCodeEdit), &tSelection);
		XUI_TEST_CHECK(iRet == XUI_OK && tSelection.iAnchorOffset == 5 && tSelection.iCaretOffset == 1,
			"Shift-click preserves an existing backward selection anchor");
	}
	iRet = xuiCodeEditSetText(pCodeEdit, "12345");
	XUI_TEST_CHECK(iRet == XUI_OK, "explicit IME range seed text");
	iRet = xuiCodeSelectionSetRange(xuiCodeEditGetSelection(pCodeEdit),
		xuiCodeEditGetDocument(pCodeEdit), 5, 5);
	XUI_TEST_CHECK(iRet == XUI_OK, "explicit IME range starts without matching selection");
	iRet = __xuiCodeEditDispatchImeRange(pContext, "replace", 1, 1, 4);
	XUI_TEST_CHECK(iRet == XUI_OK, "explicit IME range preedit");
	iRet = xuiCodeSelectionSetRange(xuiCodeEditGetSelection(pCodeEdit),
		xuiCodeEditGetDocument(pCodeEdit), 0, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "move selection during explicit IME range");
	iRet = __xuiCodeEditDispatchImeRange(pContext, "X", 0, 1, 4);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pCodeEdit), "1X5") == 0,
		"explicit IME range replaces original selection");
	iRet = xuiCodeEditSetText(pCodeEdit, "alpha\nbeta");
	XUI_TEST_CHECK(iRet == XUI_OK, "restore text after explicit IME range");
	iRet = xuiCodeSelectionSetRange(xuiCodeEditGetSelection(pCodeEdit),
		xuiCodeEditGetDocument(pCodeEdit), 5, 5);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore caret after explicit IME range");
	iRet = __xuiCodeEditDispatchIme(pContext,
		"\xF0\x9F\x91\xA8\xE2\x80\x8D"
		"\xF0\x9F\x91\xA9\xE2\x80\x8D"
		"\xF0\x9F\x91\xA7\xE2\x80\x8D"
		"\xF0\x9F\x91\xA6", 0);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		strcmp(xuiCodeEditGetText(pCodeEdit),
			"alpha"
			"\xF0\x9F\x91\xA8\xE2\x80\x8D"
			"\xF0\x9F\x91\xA9\xE2\x80\x8D"
			"\xF0\x9F\x91\xA7\xE2\x80\x8D"
			"\xF0\x9F\x91\xA6"
			"\nbeta") == 0,
		"emoji IME inserts complete cluster");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "emoji layout");
	iRet = xuiRender(pContext, pTarget, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "emoji render");
	iRet = __xuiCodeEditDispatchKey(pContext, XUI_KEY_BACKSPACE, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pCodeEdit), "alpha\nbeta") == 0,
		"emoji backspace deletes complete cluster");
	iRet = __xuiCodeEditDispatchText(pContext, 0x1F600u);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		strcmp(xuiCodeEditGetText(pCodeEdit), "alpha\xF0\x9F\x98\x80\nbeta") == 0,
		"codeedit text event inserts astral emoji");
	iRet = __xuiCodeEditDispatchKey(pContext, XUI_KEY_BACKSPACE, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pCodeEdit), "alpha\nbeta") == 0,
		"codeedit backspace deletes astral emoji");
	iRet = xuiCodeEditSetText(pCodeEdit, "alpha\nbeta");
	XUI_TEST_CHECK(iRet == XUI_OK, "unicode text reset");
	iRet = xuiCodeSelectionSetRange(xuiCodeEditGetSelection(pCodeEdit), xuiCodeEditGetDocument(pCodeEdit), 5, 5);
	XUI_TEST_CHECK(iRet == XUI_OK, "tab caret reset");
	iRet = __xuiCodeEditDispatchKey(pContext, XUI_KEY_TAB, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pCodeEdit), "alpha\t\nbeta") == 0, "key command tab default");
	iRet = xuiCodeEditSetText(pCodeEdit, "\t\talpha\nbeta");
	XUI_TEST_CHECK(iRet == XUI_OK, "auto indent text reset");
	iRet = xuiCodeSelectionSetRange(xuiCodeEditGetSelection(pCodeEdit), xuiCodeEditGetDocument(pCodeEdit), 7, 7);
	XUI_TEST_CHECK(iRet == XUI_OK, "auto indent caret set");
	iRet = __xuiCodeEditDispatchKey(pContext, XUI_KEY_ENTER, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pCodeEdit), "\t\talpha\n\t\t\nbeta") == 0, "enter inherits tab indent");
	iRet = xuiCodeSelectionGetState(xuiCodeEditGetSelection(pCodeEdit), &tSelection);
	XUI_TEST_CHECK(iRet == XUI_OK && tSelection.iCaretOffset == 10, "enter caret after inherited indent");
	iRet = xuiCodeEditSetText(pCodeEdit, "    alpha\nbeta");
	XUI_TEST_CHECK(iRet == XUI_OK, "auto space indent text reset");
	iRet = xuiCodeSelectionSetRange(xuiCodeEditGetSelection(pCodeEdit), xuiCodeEditGetDocument(pCodeEdit), 9, 9);
	XUI_TEST_CHECK(iRet == XUI_OK, "auto space indent caret set");
	iRet = __xuiCodeEditDispatchKey(pContext, XUI_KEY_ENTER, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pCodeEdit), "    alpha\n    \nbeta") == 0, "enter inherits space indent");
	iRet = xuiCodeEditSetText(pCodeEdit, "    alpha\n    beta");
	XUI_TEST_CHECK(iRet == XUI_OK, "outdent text reset");
	iRet = xuiCodeSelectionSetRange(xuiCodeEditGetSelection(pCodeEdit), xuiCodeEditGetDocument(pCodeEdit), 0, xuiCodeDocumentGetLength(xuiCodeEditGetDocument(pCodeEdit)));
	XUI_TEST_CHECK(iRet == XUI_OK, "outdent range set");
	iRet = xuiCommandDispatch(pContext, pCodeEdit, XUI_CODE_COMMAND_OUTDENT, NULL, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "outdent dispatch");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pCodeEdit), "alpha\nbeta") == 0, "outdent command removes spaces");
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pFont = pFont;
	tDesc.sText = "tab";
	tDesc.iTabColumns = 4;
	tDesc.iIndentColumns = 4;
	tDesc.iFlags = XUI_CODE_EDIT_INDENT_WITH_TABS;
	iRet = xuiCodeEditCreate(pContext, &pTabIndentEdit, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pTabIndentEdit != NULL, "tab indent codeedit create");
	iRet = xuiCodeSelectionGotoOffset(xuiCodeEditGetSelection(pTabIndentEdit), xuiCodeEditGetDocument(pTabIndentEdit), 3, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "tab indent caret");
	iRet = xuiCommandDispatch(pContext, pTabIndentEdit, XUI_CODE_COMMAND_INSERT_TAB, NULL, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "tab indent dispatch");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pTabIndentEdit), "tab\t") == 0, "tab indent policy");
	iRet = xuiCodeEditSetText(pTabIndentEdit, "wide");
	XUI_TEST_CHECK(iRet == XUI_OK, "expand tabs text reset");
	iRet = xuiCodeSelectionGotoOffset(xuiCodeEditGetSelection(pTabIndentEdit), xuiCodeEditGetDocument(pTabIndentEdit), 4, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "expand tabs caret");
	iRet = xuiCodeEditSetIndentColumns(pTabIndentEdit, 3);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeEditGetIndentColumns(pTabIndentEdit) == 3, "indent columns set");
	iRet = xuiCodeEditSetExpandTabs(pTabIndentEdit, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeEditGetExpandTabs(pTabIndentEdit) == 1, "expand tabs enabled");
	iRet = xuiCommandDispatch(pContext, pTabIndentEdit, XUI_CODE_COMMAND_INSERT_TAB, NULL, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "expand tabs dispatch");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pTabIndentEdit), "wide   ") == 0, "expand tabs inserts spaces");
	iRet = xuiCodeEditSetText(pTabIndentEdit, "raw");
	XUI_TEST_CHECK(iRet == XUI_OK, "raw tab text reset");
	iRet = xuiCodeSelectionGotoOffset(xuiCodeEditGetSelection(pTabIndentEdit), xuiCodeEditGetDocument(pTabIndentEdit), 3, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "raw tab caret");
	iRet = xuiCodeEditSetExpandTabs(pTabIndentEdit, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeEditGetExpandTabs(pTabIndentEdit) == 0, "expand tabs disabled");
	iRet = xuiCommandDispatch(pContext, pTabIndentEdit, XUI_CODE_COMMAND_INSERT_TAB, NULL, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "raw tab dispatch");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pTabIndentEdit), "raw\t") == 0, "raw tab after disabling expand");
	iRet = xuiCodeEditSetText(pCodeEdit, "l00\nl01\nl02\nl03\nl04\nl05\nl06\nl07\nl08\nl09\nl10\nl11\nl12\n");
	XUI_TEST_CHECK(iRet == XUI_OK, "page key text reset");
	iRet = xuiCodeSelectionGotoLineColumn(xuiCodeEditGetSelection(pCodeEdit), xuiCodeEditGetDocument(pCodeEdit), 0, 0, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "page key caret set");
	iRet = __xuiCodeEditDispatchKey(pContext, XUI_KEY_PAGE_DOWN, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "page down key");
	iRet = xuiCodeSelectionGetState(xuiCodeEditGetSelection(pCodeEdit), &tSelection);
	XUI_TEST_CHECK(iRet == XUI_OK, "page down state");
	iRet = xuiCodeDocumentOffsetToLineColumn(xuiCodeEditGetDocument(pCodeEdit), tSelection.iCaretOffset, &iLine, &iColumn);
	XUI_TEST_CHECK(iRet == XUI_OK && iLine == 11 && iColumn == 0, "page down viewport target");
	iRet = __xuiCodeEditDispatchKey(pContext, XUI_KEY_PAGE_UP, XUI_MOD_SHIFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "shift page up key");
	iRet = xuiCodeSelectionGetState(xuiCodeEditGetSelection(pCodeEdit), &tSelection);
	XUI_TEST_CHECK(iRet == XUI_OK, "shift page up state");
	iRet = xuiCodeDocumentOffsetToLineColumn(xuiCodeEditGetDocument(pCodeEdit), tSelection.iCaretOffset, &iLine, &iColumn);
	XUI_TEST_CHECK(iRet == XUI_OK && iLine == 0 && iColumn == 0 && tSelection.iAnchorOffset != tSelection.iCaretOffset, "shift page up selection");
	iRet = xuiInputKeyUp(pContext, XUI_KEY_PAGE_UP, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "shift page up key release");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "shift page up release dispatch");
	iRet = xuiCodeEditSetText(pCodeEdit, "alpha    \nbeta");
	XUI_TEST_CHECK(iRet == XUI_OK, "restore text after page key");
	iRet = xuiCodeEditSetText(pCodeEdit, "foo foo food");
	XUI_TEST_CHECK(iRet == XUI_OK, "replace plain text reset");
	iRet = xuiCodeEditReplaceAllPlain(pCodeEdit, "foo", "bar", XUI_CODE_SEARCH_WHOLE_WORD, &iMarginCount);
	XUI_TEST_CHECK(iRet == XUI_OK && iMarginCount == 2 && strcmp(xuiCodeEditGetText(pCodeEdit), "bar bar food") == 0, "codeedit plain replace all");
	iRet = xuiCodeSelectionGetRange(xuiCodeEditGetSelection(pCodeEdit), &iSelectStart, &iSelectEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iSelectStart == 0 && iSelectEnd == 7, "plain replace selection range");
	iRet = xuiCodeAnnotationGetIndicatorsAt(xuiCodeEditGetAnnotations(pCodeEdit), 1, arrIndicators, 4, &iMarginCount);
	XUI_TEST_CHECK(iRet == XUI_OK && iMarginCount == 1 && arrIndicators[0].iIndicator == XUI_CODE_INDICATOR_SEARCH_RESULT, "plain replace indicators");
	iRet = xuiCodeEditSetText(pCodeEdit, "int a = 1;\nint b = 2;\n");
	XUI_TEST_CHECK(iRet == XUI_OK, "replace regex text reset");
	iRet = xuiCodeEditReplaceAllRegex(pCodeEdit, "int ([a-z]) = ([0-9]);", "long $1 = $2;", XUI_CODE_SEARCH_CASE_SENSITIVE, &iMarginCount);
	XUI_TEST_CHECK(iRet == XUI_OK && iMarginCount == 2 && strcmp(xuiCodeEditGetText(pCodeEdit), "long a = 1;\nlong b = 2;\n") == 0, "codeedit regex replace all");
	iRet = xuiCodeSelectionGetRange(xuiCodeEditGetSelection(pCodeEdit), &iSelectStart, &iSelectEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iSelectStart == 0 && iSelectEnd == xuiCodeDocumentGetLength(xuiCodeEditGetDocument(pCodeEdit)), "regex replace selection range");
	iRet = xuiCodeEditSetText(pCodeEdit, "alpha    \nbeta");
	XUI_TEST_CHECK(iRet == XUI_OK, "restore text after replace");
	iRet = xuiCodeEditSetText(pCodeEdit, "alpha beta alpha\nbeta alpha");
	XUI_TEST_CHECK(iRet == XUI_OK, "find api text reset");
	iRet = xuiCodeSelectionSetRange(xuiCodeEditGetSelection(pCodeEdit), xuiCodeEditGetDocument(pCodeEdit), 0, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "find api caret start");
	memset(&tFind, 0, sizeof(tFind));
	tFind.iSize = sizeof(tFind);
	tFind.sPattern = "alpha";
	tFind.iFlags = XUI_FIND_CASE_SENSITIVE;
	iRet = xuiCodeEditFindAll(pCodeEdit, &tFind, &iMarginCount);
	XUI_TEST_CHECK(iRet == XUI_OK && iMarginCount == 3 && xuiCodeEditGetFindResultCount(pCodeEdit) == 3, "codeedit find all");
	iRet = xuiCodeAnnotationGetIndicatorsAt(xuiCodeEditGetAnnotations(pCodeEdit), 1, arrIndicators, 4, &iMarginCount);
	XUI_TEST_CHECK(iRet == XUI_OK && iMarginCount == 1 && arrIndicators[0].iIndicator == XUI_CODE_INDICATOR_SEARCH_RESULT, "codeedit find indicators");
	iRet = xuiCodeEditFindNext(pCodeEdit, &tFind);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit find next");
	iRet = xuiCodeSelectionGetRange(xuiCodeEditGetSelection(pCodeEdit), &iSelectStart, &iSelectEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iSelectStart == 0 && iSelectEnd == 5, "codeedit find next selection");
	iRet = xuiCodeEditFindNext(pCodeEdit, &tFind);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit find next second");
	iRet = xuiCodeSelectionGetRange(xuiCodeEditGetSelection(pCodeEdit), &iSelectStart, &iSelectEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iSelectStart == 11 && iSelectEnd == 16, "codeedit find next second selection");
	iRet = xuiCodeEditFindPrevious(pCodeEdit, &tFind);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit find previous");
	iRet = xuiCodeSelectionGetRange(xuiCodeEditGetSelection(pCodeEdit), &iSelectStart, &iSelectEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iSelectStart == 0 && iSelectEnd == 5, "codeedit find previous selection");
	iRet = xuiCodeEditGetFindResult(pCodeEdit, 1, &tFindResult);
	XUI_TEST_CHECK(iRet == XUI_OK && tFindResult.iStart == 11 && tFindResult.iLine == 0 && strstr(tFindResult.sPreview, "alpha beta") != NULL, "codeedit find result details");

	iRet = xuiCodeSelectionSetRange(xuiCodeEditGetSelection(pCodeEdit), xuiCodeEditGetDocument(pCodeEdit), 11, 27);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit selection find range");
	tFind.iFlags = XUI_FIND_CASE_SENSITIVE | XUI_FIND_SELECTION;
	iRet = xuiCodeEditFindNext(pCodeEdit, &tFind);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit selection find first");
	iRet = xuiCodeSelectionGetRange(xuiCodeEditGetSelection(pCodeEdit), &iSelectStart, &iSelectEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iSelectStart == 11 && iSelectEnd == 16, "codeedit selection find first range");
	iRet = xuiCodeEditFindNext(pCodeEdit, &tFind);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit selection find second");
	iRet = xuiCodeSelectionGetRange(xuiCodeEditGetSelection(pCodeEdit), &iSelectStart, &iSelectEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iSelectStart == 22 && iSelectEnd == 27, "codeedit selection find stays in selection");

	iRet = xuiCodeEditSetText(pCodeEdit, "cat dog cat");
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit replace current text");
	iRet = xuiCodeSelectionSetRange(xuiCodeEditGetSelection(pCodeEdit), xuiCodeEditGetDocument(pCodeEdit), 0, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit replace current caret");
	memset(&tFind, 0, sizeof(tFind));
	tFind.iSize = sizeof(tFind);
	tFind.sPattern = "cat";
	tFind.sReplacement = "fox";
	tFind.iFlags = XUI_FIND_CASE_SENSITIVE;
	iRet = xuiCodeEditFindNext(pCodeEdit, &tFind);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit replace find current");
	iRet = xuiCodeEditReplaceCurrent(pCodeEdit, &tFind);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pCodeEdit), "fox dog cat") == 0, "codeedit replace current");
	iRet = xuiCodeEditReplaceAll(pCodeEdit, &tFind, &iMarginCount);
	XUI_TEST_CHECK(iRet == XUI_OK && iMarginCount == 1 && strcmp(xuiCodeEditGetText(pCodeEdit), "fox dog fox") == 0, "codeedit replace all find api");

	iRet = xuiCodeEditSetText(pCodeEdit, "int a = 1;\nint b = 2;\n");
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit regex replace text");
	memset(&tFind, 0, sizeof(tFind));
	tFind.iSize = sizeof(tFind);
	tFind.sPattern = "int ([a-z]) = ([0-9]);";
	tFind.sReplacement = "long $1 = $2;";
	tFind.iFlags = XUI_FIND_CASE_SENSITIVE | XUI_FIND_REGEX;
	iRet = xuiCodeEditReplaceAll(pCodeEdit, &tFind, &iMarginCount);
	XUI_TEST_CHECK(iRet == XUI_OK && iMarginCount == 2 && strcmp(xuiCodeEditGetText(pCodeEdit), "long a = 1;\nlong b = 2;\n") == 0, "codeedit regex replace find api");
	iRet = xuiCodeEditSetText(pCodeEdit, "a\nb");
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit escape find text");
	memset(&tFind, 0, sizeof(tFind));
	tFind.iSize = sizeof(tFind);
	tFind.sPattern = "a\\nb";
	tFind.iFlags = XUI_FIND_CASE_SENSITIVE | XUI_FIND_ESCAPE;
	iRet = xuiCodeEditFindNext(pCodeEdit, &tFind);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit escape find");
	iRet = xuiCodeSelectionGetRange(xuiCodeEditGetSelection(pCodeEdit), &iSelectStart, &iSelectEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iSelectStart == 0 && iSelectEnd == 3, "codeedit escape find selection");

	iRet = xuiCodeEditSetText(pCodeEdit, "头 alpha\n尾 alpha\nalpha");
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit authored range text");
	iRet = xuiCodeSelectionSetRange(xuiCodeEditGetSelection(pCodeEdit), xuiCodeEditGetDocument(pCodeEdit), 0, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit authored range with a collapsed caret");
	tFind = (xui_find_options_t){.iSize=sizeof(tFind),.sPattern="alpha",.iFlags=XUI_FIND_SELECTION,
		.iRangeStart=10,.iRangeEnd=19};
	iRet = xuiCodeEditFindAll(pCodeEdit, &tFind, &iMarginCount);
	XUI_TEST_CHECK(iRet == XUI_OK && iMarginCount == 1, "codeedit explicit bounds work with the selection flag");
	iRet = xuiCodeEditGetFindResult(pCodeEdit, 0, &tFindResult);
	XUI_TEST_CHECK(iRet == XUI_OK && tFindResult.iStart == 14 && tFindResult.iEnd == 19, "codeedit range uses UTF-8 offsets");
	tFind.iFlags = 0;
	tFind.iRangeStart = 20;
	tFind.iRangeEnd = 0;
	iRet = xuiCodeEditFindAll(pCodeEdit, &tFind, &iMarginCount);
	XUI_TEST_CHECK(iRet == XUI_OK && iMarginCount == 1, "codeedit open-ended bounds search the suffix");
	iRet = xuiCodeEditGetFindResult(pCodeEdit, 0, &tFindResult);
	XUI_TEST_CHECK(iRet == XUI_OK && tFindResult.iStart == 20 && tFindResult.iEnd == 25, "codeedit suffix ignores preceding matches");
	tFind.iFlags = XUI_FIND_SELECTION;
	tFind.iRangeStart = 10;
	tFind.iRangeEnd = 19;
	iRet = xuiCodeEditOpenFindWithOptions(pCodeEdit, 1, &tFind);
	pFindWindow = xuiCodeEditGetFindWindow(pCodeEdit);
	XUI_TEST_CHECK(iRet == XUI_OK && pFindWindow != NULL && xuiWindowIsOpen(pFindWindow) &&
		xuiCodeEditGetFindResultCount(pCodeEdit) == 1, "codeedit native replace window uses the authored bounds without a prior search");
	iRet = xuiCodeEditGetFindResult(pCodeEdit, 0, &tFindResult);
	XUI_TEST_CHECK(iRet == XUI_OK && tFindResult.iStart == 14 && tFindResult.iEnd == 19, "codeedit replace window ignores earlier and later matches");
	xui_find_options_t tResetFind = {.iSize=sizeof(tResetFind),.sPattern=""};
	XUI_TEST_CHECK(xuiCodeEditOpenFindWithOptions(pCodeEdit, 0, &tResetFind) == XUI_OK,
		"reset find window settings before testing unscoped shortcuts");
	XUI_TEST_CHECK(xuiWindowSetOpen(pFindWindow, 0) == XUI_OK, "codeedit close authored range window");
	puts("CodeEdit find ranges: explicit bounds, suffix, and native window passed.");

	iRet = xuiCodeEditSetText(pCodeEdit, "find me");
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit hotkey find text");
	iRet = xuiSetFocusWidget(pContext, pCodeEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit focus before find hotkey");
	iRet = __xuiCodeEditDispatchKey(pContext, 'F', XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit ctrl f");
	pFindWindow = xuiCodeEditGetFindWindow(pCodeEdit);
	XUI_TEST_CHECK(pFindWindow != NULL && xuiWindowIsOpen(pFindWindow), "codeedit ctrl f opens find window");
	tFindWindowRect = xuiWidgetGetRect(pFindWindow);
	XUI_TEST_CHECK(tFindWindowRect.fW >= 620.0f && tFindWindowRect.fH >= 384.0f, "codeedit find window expanded");
	pFindClient = xuiWindowGetClientWidget(pFindWindow);
	pFindResultTable = __xuiCodeEditFindChildByType(pFindClient, xuiTableViewGetType(pContext));
	XUI_TEST_CHECK(pFindResultTable != NULL && xuiTableViewGetColumnCount(pFindResultTable) == 2, "codeedit find result table local columns");
	iRet = __xuiCodeEditDispatchKey(pContext, 'H', XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiWindowGetTitle(pFindWindow), "Replace") == 0, "codeedit ctrl h in find input opens replace");
	iRet = __xuiCodeEditDispatchKey(pContext, 'F', XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiWindowGetTitle(pFindWindow), "Find") == 0, "codeedit ctrl f in find input opens find");
	iRet = __xuiCodeEditDispatchKey(pContext, XUI_KEY_ESCAPE, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiWindowIsOpen(pFindWindow) && xuiGetFocusWidget(pContext) == pCodeEdit, "codeedit escape in find window closes and restores focus");
	iRet = xuiSetFocusWidget(pContext, pCodeEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit focus before replace hotkey");
	iRet = __xuiCodeEditDispatchKey(pContext, 'H', XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit ctrl h");
	pFindWindow = xuiCodeEditGetFindWindow(pCodeEdit);
	XUI_TEST_CHECK(pFindWindow != NULL && xuiWindowIsOpen(pFindWindow), "codeedit ctrl h opens replace window");
	iRet = xuiWindowSetOpen(pFindWindow, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit close find window");

	iRet = xuiCodeEditSetText(pCodeEdit, "find one find two");
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit find window f3 text");
	iRet = xuiCodeSelectionSetRange(xuiCodeEditGetSelection(pCodeEdit), xuiCodeEditGetDocument(pCodeEdit), 0, 4);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit find window f3 seed selection");
	iRet = xuiCodeEditOpenFind(pCodeEdit);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetFocusWidget(pContext) != pCodeEdit, "codeedit find input focused for f3");
	iRet = __xuiCodeEditDispatchKey(pContext, XUI_KEY_F3, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit f3 in find input");
	iRet = xuiCodeSelectionGetRange(xuiCodeEditGetSelection(pCodeEdit), &iSelectStart, &iSelectEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iSelectStart == 9 && iSelectEnd == 13, "codeedit f3 in find input selects next");
	iRet = __xuiCodeEditDispatchKey(pContext, XUI_KEY_F3, XUI_MOD_SHIFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit shift f3 in find input");
	iRet = xuiCodeSelectionGetRange(xuiCodeEditGetSelection(pCodeEdit), &iSelectStart, &iSelectEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iSelectStart == 0 && iSelectEnd == 4, "codeedit shift f3 in find input selects previous");
	iRet = xuiInputSetModifiers(pContext, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit clear modifiers after shift f3 in find input");
	iRet = xuiWindowSetOpen(pFindWindow, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit close find window after f3");
	iRet = xuiSetFocusWidget(pContext, pCodeEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit restore focus after f3 window");

	iRet = xuiCodeEditSetText(pCodeEdit, "main alpha\n");
	XUI_TEST_CHECK(iRet == XUI_OK, "scope main text");
	iRet = xuiCodeEditSetText(pTabIndentEdit, "other alpha\nalpha");
	XUI_TEST_CHECK(iRet == XUI_OK, "scope second text");
	iRet = xuiCodeFindScopeCreate(&pFindScope);
	XUI_TEST_CHECK(iRet == XUI_OK && pFindScope != NULL, "find scope create");
	iRet = xuiCodeFindScopeAddEditorNamed(pFindScope, pCodeEdit, "main.c");
	XUI_TEST_CHECK(iRet == XUI_OK, "find scope add main");
	iRet = xuiCodeFindScopeAddEditorNamed(pFindScope, pTabIndentEdit, "other.c");
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeFindScopeGetEditorCount(pFindScope) == 2, "find scope add second");
	XUI_TEST_CHECK(strcmp(xuiCodeFindScopeGetEditorName(pFindScope, 0), "main.c") == 0 && strcmp(xuiCodeFindScopeGetEditorName(pFindScope, 1), "other.c") == 0, "find scope editor names");
	iRet = xuiCodeFindScopeSetActivate(pFindScope, __xuiCodeEditFindActivated, &tFindActivate);
	XUI_TEST_CHECK(iRet == XUI_OK, "find scope activate callback");
	memset(&tFind, 0, sizeof(tFind));
	tFind.iSize = sizeof(tFind);
	tFind.sPattern = "alpha";
	tFind.iFlags = XUI_FIND_CASE_SENSITIVE;
	iRet = xuiCodeFindScopeFindAll(pFindScope, &tFind, &iMarginCount);
	XUI_TEST_CHECK(iRet == XUI_OK && iMarginCount == 3 && xuiCodeFindScopeGetResultCount(pFindScope) == 3, "find scope all");
	iRet = xuiCodeFindScopeGetResult(pFindScope, 1, &tFindResult);
	XUI_TEST_CHECK(iRet == XUI_OK && tFindResult.pEditor == pTabIndentEdit && tFindResult.iStart == 6, "find scope result editor");
	XUI_TEST_CHECK(strcmp(xuiCodeFindScopeGetResultEditorName(pFindScope, 1), "other.c") == 0, "find scope result editor name");
	iRet = xuiCodeEditOpenFind(pCodeEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "find scope open find window");
	pFindWindow = xuiCodeEditGetFindWindow(pCodeEdit);
	pFindClient = xuiWindowGetClientWidget(pFindWindow);
	pFindChild = __xuiCodeEditFindChildByType(pFindClient, xuiInputGetType(pContext));
	pFindResultTable = __xuiCodeEditFindChildByType(pFindClient, xuiTableViewGetType(pContext));
	pScopeCheck = __xuiCodeEditFindCheckByText(pFindClient, xuiCheckBoxGetType(pContext), "Scope");
	XUI_TEST_CHECK(pFindChild != NULL && pFindResultTable != NULL && pScopeCheck != NULL, "find scope window controls");
	iRet = xuiCheckBoxSetChecked(pScopeCheck, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "find scope checkbox check");
	iRet = xuiInputSetText(pFindChild, "");
	XUI_TEST_CHECK(iRet == XUI_OK, "find scope clear input");
	iRet = __xuiCodeEditDispatchText(pContext, 'a');
	XUI_TEST_CHECK(iRet == XUI_OK, "find scope type a");
	iRet = __xuiCodeEditDispatchText(pContext, 'l');
	XUI_TEST_CHECK(iRet == XUI_OK, "find scope type l");
	iRet = __xuiCodeEditDispatchText(pContext, 'p');
	XUI_TEST_CHECK(iRet == XUI_OK, "find scope type p");
	iRet = __xuiCodeEditDispatchText(pContext, 'h');
	XUI_TEST_CHECK(iRet == XUI_OK, "find scope type h");
	iRet = __xuiCodeEditDispatchText(pContext, 'a');
	XUI_TEST_CHECK(iRet == XUI_OK, "find scope type final a");
	/* Find input is debounced by the native update loop. */
	iRet = xuiUpdate(pContext, 0.04f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTableViewGetRowCount(pFindResultTable) == 0, "find scope remains pending before deadline");
	iRet = xuiUpdate(pContext, 0.05f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTableViewGetColumnCount(pFindResultTable) == 3 && xuiTableViewGetRowCount(pFindResultTable) == 3, "find scope result table columns");
	iRet = xuiWindowSetOpen(pFindWindow, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "find scope close find window");
	iRet = xuiCodeFindScopeActivateResult(pFindScope, 2);
	XUI_TEST_CHECK(iRet == XUI_OK && tFindActivate.iCount == 1 && tFindActivate.pEditor == pTabIndentEdit, "find scope activate");
	iRet = xuiCodeSelectionGetRange(xuiCodeEditGetSelection(pTabIndentEdit), &iSelectStart, &iSelectEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iSelectStart == 12 && iSelectEnd == 17, "find scope activated selection");
	xuiCodeFindScopeDestroy(pFindScope);
	pFindScope = NULL;
	iRet = xuiCodeEditSetText(pCodeEdit, "alpha    \nbeta");
	XUI_TEST_CHECK(iRet == XUI_OK, "restore text after find api");
	iRet = xuiSetFocusWidget(pContext, pCodeEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore focus after find api");
	iRet = xuiCommandDispatch(pContext, pCodeEdit, XUI_CODE_COMMAND_SELECT_ALL, NULL, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "command dispatch select all");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "dispatch command event");
	iRet = xuiCodeSelectionGetState(xuiCodeEditGetSelection(pCodeEdit), &tSelection);
	XUI_TEST_CHECK(iRet == XUI_OK && tSelection.iAnchorOffset == 0 && tSelection.iCaretOffset == xuiCodeDocumentGetLength(xuiCodeEditGetDocument(pCodeEdit)), "command selected all");
	iRet = xuiCodeEditSetReadonly(pCodeEdit, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "readonly enable");
	XUI_TEST_CHECK(xuiWidgetGetImeMode(pCodeEdit) == XUI_IME_DISABLED && !xuiHasImeCandidateRect(pContext),
		"focused readonly code editor releases the candidate rectangle and disables IME");
	iRet = __xuiCodeEditDispatchText(pContext, '?');
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pCodeEdit), "alpha    \nbeta") == 0, "readonly blocks text event");
	iRet = xuiCodeEditSetReadonly(pCodeEdit, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "readonly disable for ime");
	XUI_TEST_CHECK(xuiWidgetGetImeMode(pCodeEdit) == XUI_IME_ENABLED && xuiHasImeCandidateRect(pContext),
		"focused code editor restores IME when editable again");
	iRet = xuiCodeSelectionSetRange(xuiCodeEditGetSelection(pCodeEdit), xuiCodeEditGetDocument(pCodeEdit), 5, 5);
	XUI_TEST_CHECK(iRet == XUI_OK, "ime caret set");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "ime caret layout refresh");
	fImeInitialX = xuiGetImeCandidateRect(pContext).fX;
	tProperty = __xuiCodeEditStyleColorProp("codeedit.ime.color", iImeColor);
	iRet = xuiWidgetSetInlineStyle(pCodeEdit, &tProperty, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "ime inline style set");
	iRet = __xuiCodeEditDispatchIme(pContext, "pre", 3);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pCodeEdit), "alpha    \nbeta") == 0, "ime preedit leaves text unchanged");
	tImeRect = xuiGetImeCandidateRect(pContext);
	XUI_TEST_CHECK(tImeRect.fX > fImeInitialX,
		"IME candidate rect refreshes after preedit state changes");
	pCodeCache = xuiWidgetGetCacheSurface(pCodeEdit, xuiWidgetGetStateId(pCodeEdit));
	xuiTestSurfaceReset(pCodeCache);
	iRet = xuiRender(pContext, pTarget, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTestSurfaceGetLastTextColor(pCodeCache) == iImeColor, "ime preedit renders");
	iRet = __xuiCodeEditDispatchIme(pContext, "", 0);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pCodeEdit), "alpha    \nbeta") == 0, "ime cancel leaves text unchanged");
	iRet = __xuiCodeEditDispatchIme(pContext, "Z", 0);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pCodeEdit), "alphaZ    \nbeta") == 0, "ime commit inserts text");
	iRet = xuiWidgetSetInlineStyle(pCodeEdit, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "ime inline style clear");
	iRet = xuiCodeEditSetText(pCodeEdit, "abcdef\nxyz");
	XUI_TEST_CHECK(iRet == XUI_OK, "pointer text reset");
	iRet = __xuiCodeEditPointerDown(pContext, 20.0f + fTextOriginX + 4.0f + fPointerCharWidth * 2.0f, 30.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetFocusWidget(pContext) == pCodeEdit && xuiGetPointerCapture(pContext) == pCodeEdit, "pointer down focuses and captures");
	iRet = xuiCodeSelectionGetState(xuiCodeEditGetSelection(pCodeEdit), &tSelection);
	XUI_TEST_CHECK(iRet == XUI_OK && tSelection.iCaretOffset == 2, "pointer down caret");
	iRet = __xuiCodeEditPointerMove(pContext, 20.0f + fTextOriginX + 4.0f + fPointerCharWidth * 5.0f, 30.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "pointer drag move");
	iRet = xuiCodeSelectionGetRange(xuiCodeEditGetSelection(pCodeEdit), &iSelectStart, &iSelectEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iSelectStart == 2 && iSelectEnd == 5, "pointer drag range");
	iRet = __xuiCodeEditPointerMove(pContext, -500.0f, -500.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "pointer drag outside top left");
	iRet = xuiCodeSelectionGetRange(xuiCodeEditGetSelection(pCodeEdit), &iSelectStart, &iSelectEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iSelectStart == 0 && iSelectEnd == 2, "pointer drag clamps to start");
	iRet = __xuiCodeEditPointerMove(pContext, 5000.0f, 5000.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "pointer drag outside bottom right");
	iRet = xuiCodeSelectionGetRange(xuiCodeEditGetSelection(pCodeEdit), &iSelectStart, &iSelectEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iSelectStart == 2 && iSelectEnd == xuiCodeDocumentGetLength(xuiCodeEditGetDocument(pCodeEdit)), "pointer drag clamps to end");
	iRet = xuiInputPointerMove(pContext, 5000.0f, 5000.0f, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL, "pointer drag lost button releases capture");
	pCodeCache = xuiWidgetGetCacheSurface(pCodeEdit, xuiWidgetGetStateId(pCodeEdit));
	xuiTestSurfaceReset(pCodeCache);
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit vertical scrollbar layout after drag");
	iRet = xuiRender(pContext, pTarget, NULL, 0);
	pCodeCache = xuiWidgetGetCacheSurface(pCodeEdit, xuiWidgetGetStateId(pCodeEdit));
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTestSurfaceGetRectFillCount(pCodeCache) >= 2, "render selection fill");
	iRet = __xuiCodeEditPointerUp(pContext, 20.0f + fTextOriginX + 4.0f + fPointerCharWidth * 5.0f, 30.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL, "pointer up releases capture");
	{
		xui_interaction_policy_t tPolicy;
		xuiInteractionPolicyDefault(&tPolicy);
		iRet = xuiSetInteractionPolicy(pContext, &tPolicy);
		XUI_TEST_CHECK(iRet == XUI_OK, "restore interaction policy before double click");
	}
	iRet = __xuiCodeEditDoubleClick(pContext, 20.0f + fTextOriginX + 4.0f + fPointerCharWidth * 2.0f, 30.0f + 9.0f, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK, "double click word");
	iRet = xuiCodeSelectionGetRange(xuiCodeEditGetSelection(pCodeEdit), &iSelectStart, &iSelectEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iSelectStart == 0 && iSelectEnd == 6, "double click selects word");
	iRet = __xuiCodeEditDoubleClick(pContext, 20.0f + fTextOriginX + 4.0f + 8.0f * 1.0f, 30.0f + 18.0f + 9.0f, XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK, "ctrl double click line");
	iRet = xuiCodeSelectionGetRange(xuiCodeEditGetSelection(pCodeEdit), &iSelectStart, &iSelectEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iSelectStart == 7 && iSelectEnd == 10, "ctrl double click selects line");
	iRet = xuiCodeSelectionSetRange(xuiCodeEditGetSelection(pCodeEdit), xuiCodeEditGetDocument(pCodeEdit), 2, 5);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore selection before menu");
	iRet = xuiCodeEditOpenMenu(pCodeEdit, 80.0f, 90.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiMenuIsOpen(pMenu), "open menu api");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "menu layout");
	XUI_TEST_CHECK(xuiMenuGetItemCount(pMenu) == 15, "menu item count");
	XUI_TEST_CHECK(xuiMenuGetItem(pMenu, 2)->iType == XUI_MENU_ITEM_SEPARATOR && xuiMenuGetItem(pMenu, 9)->iType == XUI_MENU_ITEM_SEPARATOR, "menu separators");
	XUI_TEST_CHECK((xuiMenuGetItem(pMenu, 3)->iState & XUI_MENU_ITEM_ENABLED) != 0u, "cut enabled with selection");
	iRet = __xuiCodeEditClickMenuItem(pContext, pMenu, 6);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pCodeEdit), "abf\nxyz") == 0, "menu delete selection");
	iRet = xuiCodeSelectionGetRange(xuiCodeEditGetSelection(pCodeEdit), &iSelectStart, &iSelectEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iSelectStart == iSelectEnd, "menu delete clears selection");
	iRet = xuiCodeEditSetText(pCodeEdit, "readonly");
	XUI_TEST_CHECK(iRet == XUI_OK, "readonly menu text");
	iRet = xuiCodeSelectionSetRange(xuiCodeEditGetSelection(pCodeEdit), xuiCodeEditGetDocument(pCodeEdit), 0, 4);
	XUI_TEST_CHECK(iRet == XUI_OK, "readonly menu selection");
	iRet = xuiCodeEditSetReadonly(pCodeEdit, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "readonly menu enable");
	iRet = xuiCodeEditOpenMenu(pCodeEdit, 82.0f, 92.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "readonly menu open");
	XUI_TEST_CHECK((xuiMenuGetItem(pMenu, 3)->iState & XUI_MENU_ITEM_ENABLED) == 0u, "readonly cut disabled");
	XUI_TEST_CHECK((xuiMenuGetItem(pMenu, 4)->iState & XUI_MENU_ITEM_ENABLED) != 0u, "readonly copy enabled");
	XUI_TEST_CHECK((xuiMenuGetItem(pMenu, 5)->iState & XUI_MENU_ITEM_ENABLED) == 0u, "readonly paste disabled");
	iRet = xuiMenuClose(pMenu);
	XUI_TEST_CHECK(iRet == XUI_OK, "close menu");
	iRet = xuiCodeEditSetReadonly(pCodeEdit, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "readonly menu disable");
	iRet = __xuiCodeEditRightClick(pContext, 20.0f + fTextOriginX + 12.0f, 30.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiMenuIsOpen(pMenu), "right click opens menu");
	iRet = xuiMenuClose(pMenu);
	XUI_TEST_CHECK(iRet == XUI_OK, "close right menu before scroll");
	iRet = xuiCodeEditSetText(pCodeEdit, "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz\nline1\nline2\nline3\nline4\nline5\nline6\nline7\nline8\nline9\nline10\nline11\nline12\nline13\nline14\n");
	XUI_TEST_CHECK(iRet == XUI_OK, "scroll range text");
	iRet = xuiCodeEditSetScroll(pCodeEdit, 16.0f, 18.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set scroll");
	iRet = xuiCodeEditGetScroll(pCodeEdit, &fScrollX, &fScrollY);
	XUI_TEST_CHECK(iRet == XUI_OK && fScrollX == 16.0f && fScrollY == 18.0f, "get scroll");
	pScrollModel = xuiCodeEditGetScrollModel(pCodeEdit);
	XUI_TEST_CHECK(pScrollModel != NULL, "codeedit scroll model");
	iRet = xuiScrollModelGetOffset(pScrollModel, &fScrollX, &fScrollY);
	XUI_TEST_CHECK(iRet == XUI_OK && fScrollX == 16.0f && fScrollY == 18.0f, "scroll model offset");
	xui_scroll_model_t tScrollSnapshot;
	iRet = xuiCodeEditGetScrollSnapshot(pCodeEdit, &tScrollSnapshot);
	XUI_TEST_CHECK(iRet == XUI_OK && tScrollSnapshot.fScrollX == fScrollX &&
		tScrollSnapshot.fScrollY == fScrollY && tScrollSnapshot.tViewportRect.fH > 0.0f,
		"codeedit scroll snapshot matches the arranged model");
	XUI_TEST_CHECK(xuiCodeEditGetScrollSnapshot(NULL, &tScrollSnapshot) == XUI_ERROR_INVALID_ARGUMENT &&
		tScrollSnapshot.fScrollY == fScrollY, "invalid codeedit snapshot leaves output intact");
	pHScrollBar = xuiCodeEditGetHScrollBarWidget(pCodeEdit);
	pVScrollBar = xuiCodeEditGetVScrollBarWidget(pCodeEdit);
	XUI_TEST_CHECK(pHScrollBar != NULL && pVScrollBar != NULL, "codeedit internal scrollbars");
	XUI_TEST_CHECK(xuiWidgetGetParent(pHScrollBar) == pCodeEdit && xuiWidgetGetParent(pVScrollBar) == pCodeEdit, "codeedit scrollbar parent");
	XUI_TEST_CHECK(xuiWidgetGetVisible(pHScrollBar) && xuiWidgetGetVisible(pVScrollBar), "codeedit scrollbars visible");
	XUI_TEST_CHECK(xuiScrollBarGetValue(pHScrollBar) == 16.0f && xuiScrollBarGetValue(pVScrollBar) == 18.0f, "codeedit scrollbar values");
	tScrollBarRect = xuiWidgetGetRect(pHScrollBar);
	XUI_TEST_CHECK(tScrollBarRect.fH > 0.0f && tScrollBarRect.fY > 0.0f, "codeedit horizontal scrollbar rect");
	tScrollBarRect = xuiWidgetGetRect(pVScrollBar);
	XUI_TEST_CHECK(tScrollBarRect.fW > 0.0f && tScrollBarRect.fX > 0.0f, "codeedit vertical scrollbar rect");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit scrollbar layout before input");
	tScrollBarWorld = xuiWidgetGetWorldRect(pVScrollBar);
	tScrollBarThumb = xuiScrollBarGetThumbRect(pVScrollBar);
	pHitWidget = xuiHitTest(pContext, tScrollBarWorld.fX + tScrollBarThumb.fX + tScrollBarThumb.fW * 0.5f, tScrollBarWorld.fY + tScrollBarThumb.fY + tScrollBarThumb.fH * 0.5f, XUI_WIDGET_HIT_DEFAULT);
	XUI_TEST_CHECK(pHitWidget == pVScrollBar, "codeedit vertical scrollbar thumb hit");
	iRet = __xuiCodeEditPointerDown(pContext, tScrollBarWorld.fX + tScrollBarThumb.fX + tScrollBarThumb.fW * 0.5f, tScrollBarWorld.fY + tScrollBarThumb.fY + tScrollBarThumb.fH * 0.5f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pVScrollBar, "codeedit vertical scrollbar thumb down");
	iRet = __xuiCodeEditPointerMove(pContext, tScrollBarWorld.fX + tScrollBarThumb.fX + tScrollBarThumb.fW * 0.5f, tScrollBarWorld.fY + tScrollBarThumb.fY + tScrollBarThumb.fH * 0.5f + 36.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit vertical scrollbar thumb drag");
	iRet = __xuiCodeEditPointerUp(pContext, tScrollBarWorld.fX + tScrollBarThumb.fX + tScrollBarThumb.fW * 0.5f, tScrollBarWorld.fY + tScrollBarThumb.fY + tScrollBarThumb.fH * 0.5f + 36.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL, "codeedit vertical scrollbar thumb up");
	iRet = xuiCodeEditGetScroll(pCodeEdit, &fScrollX, &fScrollY);
	XUI_TEST_CHECK(iRet == XUI_OK && fScrollY > 18.0f, "codeedit vertical scrollbar updates scroll");
	pCodeCache = xuiWidgetGetCacheSurface(pCodeEdit, xuiWidgetGetStateId(pCodeEdit));
	xuiTestSurfaceReset(pCodeCache);
	iRet = xuiRender(pContext, pTarget, NULL, 0);
	pCodeCache = xuiWidgetGetCacheSurface(pCodeEdit, xuiWidgetGetStateId(pCodeEdit));
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTestSurfaceGetTextDrawCount(pCodeCache) > 0, "codeedit vertical scrollbar keeps text visible");
	iRet = xuiCodeEditSetScroll(pCodeEdit, -5.0f, -7.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "negative scroll clamps");
	iRet = xuiCodeEditGetScroll(pCodeEdit, &fScrollX, &fScrollY);
	XUI_TEST_CHECK(iRet == XUI_OK && fScrollX == 0.0f && fScrollY == 0.0f, "scroll clamped");
	iRet = __xuiCodeEditWheel(pContext, 40.0f, 42.0f, 1.0f, -1.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "wheel event");
	iRet = xuiCodeEditGetScroll(pCodeEdit, &fScrollX, &fScrollY);
	XUI_TEST_CHECK(iRet == XUI_OK && fScrollX == 32.0f && fScrollY == 48.0f, "wheel updates scroll");
	iRet = xuiCodeEditSetText(pCodeEdit,
		"abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz\n"
		"a\nb\nc\nd\ne\nf\ng\nh\ni\n");
	XUI_TEST_CHECK(iRet == XUI_OK, "scrolled click regression text");
	iRet = xuiCodeEditSetScroll(pCodeEdit, 160.0f, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "scrolled click regression setup");
	iRet = xuiCodeEditGetScroll(pCodeEdit, &fScrollBefore, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && fScrollBefore > 0.0f,
		"scrolled click regression offset established");
	memset(&tTextHit, 0, sizeof(tTextHit));
	tTextHit.iSize = sizeof(tTextHit);
	iRet = xuiCodeEditHitTestText(pCodeEdit,
		20.0f + fTextOriginX + 4.0f + 56.0f, 30.0f + 9.0f, &tTextHit);
	XUI_TEST_CHECK(iRet == XUI_OK && tTextHit.iByteOffset > 0,
		"scrolled click regression hit test");
	iRet = __xuiCodeEditPointerDown(pContext,
		20.0f + fTextOriginX + 4.0f + 56.0f, 30.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "scrolled click regression pointer down");
	iRet = xuiCodeSelectionGetState(xuiCodeEditGetSelection(pCodeEdit), &tSelection);
	XUI_TEST_CHECK(iRet == XUI_OK && tSelection.iCaretOffset == tTextHit.iByteOffset,
		"scrolled click regression caret matches hit");
	iRet = xuiCodeEditGetScroll(pCodeEdit, &fScrollX, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && fScrollX == fScrollBefore,
		"scrolled click preserves horizontal scroll");
	iRet = __xuiCodeEditPointerUp(pContext,
		20.0f + fTextOriginX + 4.0f + 56.0f, 30.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "scrolled click regression pointer up");
	iRet = xuiCodeEditSetText(pCodeEdit, "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz\n\n");
	XUI_TEST_CHECK(iRet == XUI_OK, "caret follow text");
	iRet = xuiCodeEditSetScroll(pCodeEdit, 160.0f, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "caret follow scroll setup");
	iRet = __xuiCodeEditPointerDown(pContext, 20.0f + fTextOriginX + 4.0f, 30.0f + 18.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "caret follow pointer down");
	iRet = __xuiCodeEditPointerUp(pContext, 20.0f + fTextOriginX + 4.0f, 30.0f + 18.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "caret follow pointer up");
	iRet = xuiCodeEditGetScroll(pCodeEdit, &fScrollX, &fScrollY);
	XUI_TEST_CHECK(iRet == XUI_OK && fScrollX == 0.0f, "caret follow resets horizontal scroll");
	iRet = xuiCodeEditSetText(pCodeEdit,
		"line00\nline01\nline02\nline03\nline04\nline05\nline06\nline07\nline08\nline09\n"
		"line10\nline11\nline12\nline13\nline14\nline15\nline16\nline17\nline18\nline19\n"
		"line20\nline21\nline22\nline23\nline24\nline25\nline26\nline27\nline28\nline29\n");
	XUI_TEST_CHECK(iRet == XUI_OK, "drag auto scroll text");
	iRet = xuiCodeEditSetScroll(pCodeEdit, 0.0f, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "drag auto scroll setup");
	iRet = xuiCodeMarginModelGetTotalWidth(
		xuiCodeEditGetMargins(pCodeEdit), &fTextOriginX);
	XUI_TEST_CHECK(iRet == XUI_OK, "drag auto scroll refreshes automatic margin width");
	iRet = __xuiCodeEditPointerDown(pContext, 20.0f + fTextOriginX + 4.0f, 30.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "drag auto scroll pointer down");
	iRet = __xuiCodeEditPointerMove(pContext, 20.0f + fTextOriginX + 4.0f, 30.0f + 260.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "drag auto scroll pointer move");
	iRet = xuiCodeEditGetScroll(pCodeEdit, &fScrollX, &fScrollY);
	XUI_TEST_CHECK(iRet == XUI_OK && fScrollY > 0.0f, "drag auto scroll updates vertical scroll");
	fScrollBefore = fScrollY;
	iRet = __xuiCodeEditPointerUp(pContext, 20.0f + fTextOriginX + 4.0f, 30.0f + 260.0f);
	if ( iRet == XUI_OK ) iRet = xuiCodeEditGetScroll(pCodeEdit, NULL, &fScrollY);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL && fScrollY == fScrollBefore,
		"stationary release does not repeat drag auto scroll");
	iRet = xuiCodeEditSetScroll(pCodeEdit, 0.0f, 0.0f);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerDownEx(pContext, 1301u,
		XUI_POINTER_TYPE_TOUCH, (int)(20.0f + fTextOriginX + 4.0f), 39,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiCodeSelectionGetRange(
		xuiCodeEditGetSelection(pCodeEdit), &iSelectStart, &iSelectEnd);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 1301u, XUI_POINTER_TYPE_TOUCH) == pCodeEdit,
		"codeedit owner touch captures text selection");
	iLine = iSelectStart;
	iColumn = iSelectEnd;
	iRet = xuiInputPointerDownEx(pContext, 1302u, XUI_POINTER_TYPE_TOUCH,
		(int)(20.0f + fTextOriginX + 64.0f), 57,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerMoveEx(pContext, 1302u,
		XUI_POINTER_TYPE_TOUCH, (int)(20.0f + fTextOriginX + 84.0f), 57,
		XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUpEx(pContext, 1302u,
		XUI_POINTER_TYPE_TOUCH, (int)(20.0f + fTextOriginX + 84.0f), 57,
		XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiCodeSelectionGetRange(
		xuiCodeEditGetSelection(pCodeEdit), &iSelectStart, &iSelectEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iSelectStart == iLine && iSelectEnd == iColumn &&
		xuiGetPointerCaptureEx(pContext, 1301u, XUI_POINTER_TYPE_TOUCH) == pCodeEdit &&
		xuiGetPointerCaptureEx(pContext, 1302u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"unrelated touch cannot change codeedit text selection or release owner");
	iRet = xuiInputPointerMoveEx(pContext, 1301u, XUI_POINTER_TYPE_TOUCH,
		(int)(20.0f + fTextOriginX + 64.0f), 57, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiCodeSelectionGetRange(
		xuiCodeEditGetSelection(pCodeEdit), &iSelectStart, &iSelectEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iSelectEnd > iSelectStart,
		"codeedit owner touch extends text selection");
	iRet = xuiInputPointerUpEx(pContext, 1301u, XUI_POINTER_TYPE_TOUCH,
		(int)(20.0f + fTextOriginX + 64.0f), 57, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 1301u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"codeedit owner touch releases text selection capture");
	iRet = xuiInputPointerDownEx(pContext, 1303u, XUI_POINTER_TYPE_TOUCH,
		(int)(20.0f + fTextOriginX + 4.0f), 39,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiCodeEditSetReadonly(pCodeEdit, 1);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 1303u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"codeedit readonly transition cancels owner capture");
	iRet = xuiCodeEditSetReadonly(pCodeEdit, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit readonly transition restore");
	iRet = xuiInputPointerDownEx(pContext, 1304u, XUI_POINTER_TYPE_TOUCH,
		(int)(20.0f + fTextOriginX + 4.0f), 39,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEnabled(pCodeEdit, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 1304u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"codeedit disable transition cancels owner capture");
	iRet = xuiWidgetSetEnabled(pCodeEdit, 1);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit disable transition restore");
	iRet = xuiCodeEditSetDisplayOptions(pCodeEdit, XUI_CODE_EDIT_SHOW_WHITESPACE | XUI_CODE_EDIT_SHOW_EOL | XUI_CODE_EDIT_SHOW_INDENT_GUIDES);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeEditGetDisplayOptions(pCodeEdit) == (XUI_CODE_EDIT_SHOW_WHITESPACE | XUI_CODE_EDIT_SHOW_EOL | XUI_CODE_EDIT_SHOW_INDENT_GUIDES), "display options set");
	tProperty = __xuiCodeEditStyleColorProp("codeedit.whitespace.color", XUI_COLOR_RGBA(23, 98, 201, 255));
	iRet = xuiWidgetSetInlineStyle(pCodeEdit, &tProperty, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit inline style set");
	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pCodeEdit, "codeedit.whitespace.color", &tProperty);
	XUI_TEST_CHECK(iRet == XUI_OK && tProperty.tValue.iColor == XUI_COLOR_RGBA(23, 98, 201, 255), "codeedit style resolves");
	iRet = xuiCodeEditSetScroll(pCodeEdit, 0.0f, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "display render scroll reset");
	iRet = xuiCodeEditSetText(pCodeEdit, "    a b\tc");
	XUI_TEST_CHECK(iRet == XUI_OK, "display render text");
	pCodeCache = xuiWidgetGetCacheSurface(pCodeEdit, xuiWidgetGetStateId(pCodeEdit));
	xuiTestSurfaceReset(pCodeCache);
	iRet = xuiRender(pContext, pTarget, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "display options render");
	pCodeCache = xuiWidgetGetCacheSurface(pCodeEdit, xuiWidgetGetStateId(pCodeEdit));
	iTextDrawCount = xuiTestSurfaceGetTextDrawCount(pCodeCache);
	XUI_TEST_CHECK(iTextDrawCount >= 4, "whitespace and eol markers draw");
	XUI_TEST_CHECK(xuiTestSurfaceGetRectFillCount(pCodeCache) > 0, "indent guides draw");
	XUI_TEST_CHECK(xuiTestSurfaceGetLastTextColor(pCodeCache) == XUI_COLOR_RGBA(23, 98, 201, 255), "display marker style color");
	iRet = xuiWidgetSetInlineStyle(pCodeEdit, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit inline style clear");
	iRet = xuiCodeEditSetDisplayOptions(pCodeEdit, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeEditGetDisplayOptions(pCodeEdit) == 0u, "display options clear");
	iRet = xuiCodeEditSetScroll(pCodeEdit, 0.0f, 18.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "scroll hit test setup");
	iRet = xuiCodeEditSetText(pCodeEdit, "line0\nline1\nline2\nline3\nline4\nline5\nline6\nline7\nline8\nline9\nline10\nline11\nline12\nline13\nline14\n");
	XUI_TEST_CHECK(iRet == XUI_OK, "scroll hit text");
	iRet = xuiCodeSelectionGotoLineColumn(xuiCodeEditGetSelection(pCodeEdit), xuiCodeEditGetDocument(pCodeEdit), 2, 5, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "ensure visible caret set");
	iRet = xuiCodeEditEnsureCaretVisible(pCodeEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "ensure visible caret");
	iRet = xuiCodeEditSetScroll(pCodeEdit, 0.0f, 18.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "scroll hit restore");
	iRet = __xuiCodeEditPointerDown(pContext, 20.0f + fTextOriginX + 4.0f, 30.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "scroll hit pointer down");
	iRet = xuiCodeSelectionGetState(xuiCodeEditGetSelection(pCodeEdit), &tSelection);
	XUI_TEST_CHECK(iRet == XUI_OK && tSelection.iCaretOffset == 6, "scroll affects hit test");
	iRet = __xuiCodeEditPointerUp(pContext, 20.0f + fTextOriginX + 4.0f, 30.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "scroll hit pointer up");
	iRet = xuiCodeEditSetText(pCodeEdit, "\ta\n");
	XUI_TEST_CHECK(iRet == XUI_OK, "tab visual text");
	iRet = xuiCodeEditSetScroll(pCodeEdit, 0.0f, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "tab visual scroll reset");
	iRet = xuiCodeMarginModelGetTotalWidth(
		xuiCodeEditGetMargins(pCodeEdit), &fTextOriginX);
	XUI_TEST_CHECK(iRet == XUI_OK, "tab visual refreshes automatic margin width");
	iRet = xuiCodeEditSetTabColumns(pCodeEdit, 4);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeEditGetTabColumns(pCodeEdit) == 4, "tab columns set four");
	iRet = __xuiCodeEditPointerDown(pContext, 20.0f + fTextOriginX + 4.0f + 8.0f * 1.0f, 30.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "tab visual pointer four front");
	iRet = xuiCodeSelectionGetState(xuiCodeEditGetSelection(pCodeEdit), &tSelection);
	XUI_TEST_CHECK(iRet == XUI_OK && tSelection.iCaretOffset == 0, "tab visual hit four front");
	iRet = __xuiCodeEditPointerUp(pContext, 20.0f + fTextOriginX + 4.0f + 8.0f * 1.0f, 30.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "tab visual pointer four front up");
	iRet = __xuiCodeEditPointerDown(pContext, 20.0f + fTextOriginX + 4.0f + 8.0f * 3.0f, 30.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "tab visual pointer four");
	iRet = xuiCodeSelectionGetState(xuiCodeEditGetSelection(pCodeEdit), &tSelection);
	XUI_TEST_CHECK(iRet == XUI_OK && tSelection.iCaretOffset == 1, "tab visual hit four columns");
	iRet = __xuiCodeEditPointerUp(pContext, 20.0f + fTextOriginX + 4.0f + 8.0f * 3.0f, 30.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "tab visual pointer four up");
	iRet = xuiCodeEditSetTabColumns(pCodeEdit, 2);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeEditGetTabColumns(pCodeEdit) == 2, "tab columns set two");
	iRet = __xuiCodeEditPointerDown(pContext, 20.0f + fTextOriginX + 4.0f + 8.0f * 0.25f, 30.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "tab visual pointer two front");
	iRet = xuiCodeSelectionGetState(xuiCodeEditGetSelection(pCodeEdit), &tSelection);
	XUI_TEST_CHECK(iRet == XUI_OK && tSelection.iCaretOffset == 0, "tab visual hit two front");
	iRet = __xuiCodeEditPointerUp(pContext, 20.0f + fTextOriginX + 4.0f + 8.0f * 0.25f, 30.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "tab visual pointer two front up");
	iRet = __xuiCodeEditPointerDown(pContext, 20.0f + fTextOriginX + 4.0f + 8.0f * 1.5f, 30.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "tab visual pointer two");
	iRet = xuiCodeSelectionGetState(xuiCodeEditGetSelection(pCodeEdit), &tSelection);
	XUI_TEST_CHECK(iRet == XUI_OK && tSelection.iCaretOffset == 1, "tab visual hit two columns");
	iRet = __xuiCodeEditPointerUp(pContext, 20.0f + fTextOriginX + 4.0f + 8.0f * 1.5f, 30.0f + 9.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "tab visual pointer two up");
	memset(&tStyle, 0, sizeof(tStyle));
	tStyle.iSize = sizeof(tStyle);
	tStyle.iForeground = XUI_COLOR_RGBA(201, 47, 119, 255);
	iRet = xuiCodeThemeSetStyle(xuiCodeEditGetTheme(pCodeEdit), XUI_CODE_STYLE_TYPE, &tStyle);
	XUI_TEST_CHECK(iRet == XUI_OK, "set type style");
	iRet = xuiCodeEditSetScroll(pCodeEdit, 0.0f, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "token render scroll reset");
	iRet = xuiCodeEditSetText(pCodeEdit, "int");
	XUI_TEST_CHECK(iRet == XUI_OK, "token render text");
	iRet = xuiRender(pContext, pTarget, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "token render");
	pCodeCache = xuiWidgetGetCacheSurface(pCodeEdit, xuiWidgetGetStateId(pCodeEdit));
	XUI_TEST_CHECK(xuiCodeTokenBufferGetCount(xuiCodeEditGetTokenBuffer(pCodeEdit)) == 1, "token buffer updated after set text");
	XUI_TEST_CHECK(xuiTestSurfaceGetLastTextColor(pCodeCache) == XUI_COLOR_RGBA(201, 47, 119, 255), "token color rendered");
	iLongTextOffset = 0;
	for ( iLongLine = 0; iLongLine < 140 && iLongTextOffset < (int)sizeof(sLongText) - 5; iLongLine++ ) {
		iLongTextOffset += snprintf(sLongText + iLongTextOffset, sizeof(sLongText) - (size_t)iLongTextOffset, "int\n");
	}
	iRet = xuiCodeEditSetText(pCodeEdit, sLongText);
	XUI_TEST_CHECK(iRet == XUI_OK, "long token text set");
	iRet = xuiCodeEditSetScroll(pCodeEdit, 0.0f, 72.0f * 18.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "long token text scroll");
	xuiTestSurfaceReset(pCodeCache);
	iRet = xuiRender(pContext, pTarget, NULL, 0);
	iTokenCount = xuiCodeTokenBufferGetCount(xuiCodeEditGetTokenBuffer(pCodeEdit));
	XUI_TEST_CHECK(iRet == XUI_OK && iTokenCount > 0 && iTokenCount < 140, "long token buffer populated visible range");
	XUI_TEST_CHECK(xuiTestSurfaceGetLastTextColor(pCodeCache) == XUI_COLOR_RGBA(201, 47, 119, 255), "scrolled token color rendered");
	tProperty = __xuiCodeEditStyleColorProp("codeedit.syntax.type.color", XUI_COLOR_RGBA(34, 177, 76, 255));
	iRet = xuiWidgetSetInlineStyle(pCodeEdit, &tProperty, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "syntax inline style set");
	xuiTestSurfaceReset(pCodeCache);
	iRet = xuiRender(pContext, pTarget, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTestSurfaceGetLastTextColor(pCodeCache) == XUI_COLOR_RGBA(34, 177, 76, 255), "syntax inline style overrides token");
	iRet = xuiWidgetSetInlineStyle(pCodeEdit, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "syntax inline style clear");
	iRet = xuiCodeThemeCreate(&pOverrideTheme);
	XUI_TEST_CHECK(iRet == XUI_OK && pOverrideTheme != NULL, "override theme create");
	memset(&tStyle, 0, sizeof(tStyle));
	tStyle.iSize = sizeof(tStyle);
	tStyle.iForeground = XUI_COLOR_RGBA(12, 144, 88, 255);
	iRet = xuiCodeThemeSetStyle(pOverrideTheme, XUI_CODE_STYLE_TYPE, &tStyle);
	XUI_TEST_CHECK(iRet == XUI_OK, "override theme style");
	iRet = xuiCodeEditSetTheme(pCodeEdit, pOverrideTheme);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit set theme");
	xuiTestSurfaceReset(pCodeCache);
	iRet = xuiRender(pContext, pTarget, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTestSurfaceGetLastTextColor(pCodeCache) == XUI_COLOR_RGBA(12, 144, 88, 255), "codeedit theme override render");
	memset(&tStyle, 0, sizeof(tStyle));
	tStyle.iSize = sizeof(tStyle);
	tStyle.iForeground = XUI_COLOR_RGBA(88, 12, 144, 255);
	iRet = xuiCodeEditSetStyle(pCodeEdit, XUI_CODE_STYLE_TYPE, &tStyle);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit set style");
	xuiTestSurfaceReset(pCodeCache);
	iRet = xuiRender(pContext, pTarget, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTestSurfaceGetLastTextColor(pCodeCache) == XUI_COLOR_RGBA(88, 12, 144, 255), "codeedit style override render");

	memset(&tPanelDesc, 0, sizeof(tPanelDesc));
	tPanelDesc.iSize = sizeof(tPanelDesc);
	tPanelDesc.sTitle = "Source";
	tPanelDesc.pFont = pFont;
	tPanelDesc.fHeaderHeight = 24.0f;
	iRet = xuiPanelCreate(pContext, &pPanel, &tPanelDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pPanel != NULL, "panel create for codeedit");
	xuiWidgetSetRect(pPanel, (xui_rect_t){20.0f, 260.0f, 220.0f, 160.0f});
	iRet = xuiWidgetAddChild(pRoot, pPanel);
	XUI_TEST_CHECK(iRet == XUI_OK, "panel add to root");
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pFont = pFont;
	tDesc.sText = "panel();\n";
	tDesc.sLanguage = "c";
	tDesc.bShowLineNumbers = 1;
	iRet = xuiCodeEditCreate(pContext, &pPanelEdit, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pPanelEdit != NULL, "panel codeedit create");
	iRet = xuiPanelAddChild(pPanel, pPanelEdit);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiWidgetGetParent(pPanelEdit) == xuiPanelGetClientWidget(pPanel), "panel codeedit parent");

	arrTabItems[0] = "main.c";
	arrTabItems[1] = "util.c";
	memset(&tTabsDesc, 0, sizeof(tTabsDesc));
	tTabsDesc.iSize = sizeof(tTabsDesc);
	tTabsDesc.arrItems = arrTabItems;
	tTabsDesc.iItemCount = 2;
	tTabsDesc.iSelected = 0;
	tTabsDesc.pFont = pFont;
	tTabsDesc.fTabWidth = 96.0f;
	tTabsDesc.fTabHeight = 28.0f;
	iRet = xuiTabsCreate(pContext, &pTabs, &tTabsDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pTabs != NULL, "tabs create for codeedit");
	xuiWidgetSetRect(pTabs, (xui_rect_t){260.0f, 260.0f, 220.0f, 160.0f});
	iRet = xuiWidgetAddChild(pRoot, pTabs);
	XUI_TEST_CHECK(iRet == XUI_OK, "tabs add to root");
	tDesc.sText = "int a;\n";
	iRet = xuiCodeEditCreate(pContext, &pTabEditA, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pTabEditA != NULL, "tab codeedit a create");
	tDesc.sText = "int b;\n";
	iRet = xuiCodeEditCreate(pContext, &pTabEditB, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pTabEditB != NULL, "tab codeedit b create");
	iRet = xuiTabsAddPageChild(pTabs, 0, pTabEditA);
	XUI_TEST_CHECK(iRet == XUI_OK, "tab add codeedit a");
	iRet = xuiTabsAddPageChild(pTabs, 1, pTabEditB);
	XUI_TEST_CHECK(iRet == XUI_OK, "tab add codeedit b");
	iRet = xuiCodeSelectionSetRange(xuiCodeEditGetSelection(pTabEditA), xuiCodeEditGetDocument(pTabEditA), 1, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "tab a selection");
	iRet = xuiCodeSelectionSetRange(xuiCodeEditGetSelection(pTabEditB), xuiCodeEditGetDocument(pTabEditB), 4, 4);
	XUI_TEST_CHECK(iRet == XUI_OK, "tab b selection");
	iRet = xuiCodeEditSetScroll(pTabEditA, 12.0f, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "tab a scroll");
	iRet = xuiCodeEditSetScroll(pTabEditB, 0.0f, 18.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "tab b scroll");
	XUI_TEST_CHECK(strcmp(xuiCodeEditGetText(pTabEditA), "int a;\n") == 0 && strcmp(xuiCodeEditGetText(pTabEditB), "int b;\n") == 0, "tab documents independent");
	iRet = xuiCodeEditGetScroll(pTabEditA, &fScrollX, &fScrollY);
	XUI_TEST_CHECK(iRet == XUI_OK && fScrollX == 12.0f && fScrollY == 0.0f, "tab a scroll independent");
	iRet = xuiCodeEditGetScroll(pTabEditB, &fScrollX, &fScrollY);
	XUI_TEST_CHECK(iRet == XUI_OK && fScrollX == 0.0f && fScrollY == 18.0f, "tab b scroll independent");

	memset(&tDockDesc, 0, sizeof(tDockDesc));
	tDockDesc.iSize = sizeof(tDockDesc);
	tDockDesc.pFont = pFont;
	iRet = xuiDockPanelCreate(pContext, &pDock, &tDockDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pDock != NULL, "dock create for codeedit");
	xuiWidgetSetRect(pDock, (xui_rect_t){500.0f, 260.0f, 120.0f, 160.0f});
	iRet = xuiWidgetAddChild(pRoot, pDock);
	XUI_TEST_CHECK(iRet == XUI_OK, "dock add to root");
	tDesc.sText = "dock();\n";
	iRet = xuiCodeEditCreate(pContext, &pDockEdit, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pDockEdit != NULL, "dock codeedit create");
	iRet = xuiDockPanelAddWindow(pDock, "dock.c", pDockEdit, &iDockWindow);
	XUI_TEST_CHECK(iRet == XUI_OK && iDockWindow >= 0, "dock codeedit window");
	iRet = xuiDockPanelDockWindow(pDock, iDockWindow, XUI_DOCK_PANEL_REGION_DOCUMENT, XUI_DOCK_PANEL_SIDE_FILL, 0.0f, &iDockPane);
	XUI_TEST_CHECK(iRet == XUI_OK && iDockPane >= 0, "dock codeedit document pane");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "integration layout");
	iRet = xuiDockPanelGetWindowInfo(pDock, iDockWindow, &tDockInfo);
	XUI_TEST_CHECK(iRet == XUI_OK && tDockInfo.pClientWidget == pDockEdit && xuiWidgetGetVisible(tDockInfo.pHostWidget), "dock codeedit visible host");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pFont = pFont;
	tDesc.sText = "int debug_line(void) {\n\treturn 1;\n}\n";
	tDesc.sLanguage = "c";
	tDesc.bReadonly = 1;
	tDesc.bShowLineNumbers = 1;
	tDesc.bShowMarkerMargin = 1;
	tDesc.bShowDiagnosticMargin = 1;
	iRet = xuiCodeEditCreate(pContext, &pDebuggerEdit, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pDebuggerEdit != NULL, "debugger codeedit create");
	xuiWidgetSetRect(pDebuggerEdit, (xui_rect_t){20.0f, 425.0f, 300.0f, 48.0f});
	iRet = xuiWidgetAddChild(pRoot, pDebuggerEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "debugger codeedit add");
	iRet = xuiCodeAnnotationSetMarker(xuiCodeEditGetAnnotations(pDebuggerEdit), 0, XUI_CODE_MARKER_BREAKPOINT, 0u, "breakpoint", 0u);
	XUI_TEST_CHECK(iRet == XUI_OK, "debugger breakpoint marker");
	iRet = xuiCodeAnnotationSetMarker(xuiCodeEditGetAnnotations(pDebuggerEdit), 1, XUI_CODE_MARKER_EXECUTION_LINE, 0u, "current", 0u);
	XUI_TEST_CHECK(iRet == XUI_OK, "debugger execution marker");
	memset(&tDiagnostic, 0, sizeof(tDiagnostic));
	tDiagnostic.iSize = sizeof(tDiagnostic);
	tDiagnostic.tRange.iStart = 4;
	tDiagnostic.tRange.iEnd = 14;
	tDiagnostic.iSeverity = XUI_CODE_DIAGNOSTIC_WARNING;
	tDiagnostic.sMessage = "watch value unavailable";
	iRet = xuiCodeAnnotationSetDiagnostics(xuiCodeEditGetAnnotations(pDebuggerEdit), &tDiagnostic, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "debugger diagnostic");
	iRet = xuiSetFocusWidget(pContext, pDebuggerEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "debugger focus");
	iRet = __xuiCodeEditDispatchText(pContext, '!');
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pDebuggerEdit), "int debug_line(void) {\n\treturn 1;\n}\n") == 0, "debugger readonly blocks text");
	iRet = xuiCodeSelectionSetRange(xuiCodeEditGetSelection(pDebuggerEdit), xuiCodeEditGetDocument(pDebuggerEdit), 0, 3);
	XUI_TEST_CHECK(iRet == XUI_OK, "debugger copy selection");
	iRet = xuiCommandDispatch(pContext, pDebuggerEdit, XUI_CODE_COMMAND_COPY, NULL, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "debugger copy dispatch");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "debugger copy event");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "debugger layout");
	iRet = xuiCodeAnnotationGetMarkers(xuiCodeEditGetAnnotations(pDebuggerEdit), 0, NULL, 0, &iMarginCount);
	XUI_TEST_CHECK(iRet == XUI_OK && iMarginCount == 1, "debugger breakpoint readable");
	XUI_TEST_CHECK(xuiCodeAnnotationGetDiagnosticCount(xuiCodeEditGetAnnotations(pDebuggerEdit)) == 1, "debugger diagnostic readable");

	iRet = xuiCodeProviderSetCommand(xuiCodeEditGetProviders(pCodeEdit), __xuiCodeEditHostCommand, &iHostCommandSeen);
	XUI_TEST_CHECK(iRet == XUI_OK, "host command provider set");
	iRet = xuiCodeProviderSetCommandEnabled(xuiCodeEditGetProviders(pCodeEdit), __xuiCodeEditHostCommandEnabled, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "host command enabled provider set");
	iRet = xuiCodeEditOpenMenu(pCodeEdit, 88.0f, 98.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "host command menu open");
	XUI_TEST_CHECK((xuiMenuGetItem(pMenu, 10)->iState & XUI_MENU_ITEM_ENABLED) != 0u, "find menu enabled internally");
	XUI_TEST_CHECK((xuiMenuGetItem(pMenu, 11)->iState & XUI_MENU_ITEM_ENABLED) != 0u, "replace menu enabled internally");
	XUI_TEST_CHECK((xuiMenuGetItem(pMenu, 12)->iState & XUI_MENU_ITEM_ENABLED) != 0u, "goto menu enabled by provider");
	iRet = __xuiCodeEditClickMenuItem(pContext, pMenu, 10);
	pFindWindow = xuiCodeEditGetFindWindow(pCodeEdit);
	XUI_TEST_CHECK(iRet == XUI_OK && iHostCommandSeen == 0 && pFindWindow != NULL && xuiWindowIsOpen(pFindWindow), "find menu opens internal window");
	iRet = xuiWindowSetOpen(pFindWindow, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "close internal find window from menu");
	iRet = xuiMenuClose(pMenu);
	XUI_TEST_CHECK(iRet == XUI_OK, "host command menu close");
	iRet = xuiCodeCommandMapBind(xuiCodeEditGetCommandMap(pCodeEdit), 'S', XUI_MOD_CTRL, XUI_CODE_COMMAND_USER_BASE + 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "host save command bind");
	iRet = xuiSetFocusWidget(pContext, pCodeEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "host command focus");
	iRet = __xuiCodeEditDispatchKey(pContext, 'S', XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK && iHostCommandSeen == 1, "host command routed through provider");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pFont = pFont;
	tDesc.sText = "one\ntwo\n";
	tDesc.sLanguage = "c";
	tDesc.iTabColumns = 4;
	tDesc.iIndentColumns = 4;
	iRet = xuiCodeEditCreate(pContext, &pToyEdit, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pToyEdit != NULL, "toy codeedit create");
	XUI_TEST_CHECK(strcmp(xuiCodeEditGetLanguage(pToyEdit), "c") == 0, "toy initial language");
	xuiWidgetSetRect(pToyEdit, (xui_rect_t){340.0f, 30.0f, 260.0f, 120.0f});
	iRet = xuiWidgetAddChild(pRoot, pToyEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "toy codeedit add child");
	memset(&tToyLanguage, 0, sizeof(tToyLanguage));
	tToyLanguage.iSize = sizeof(tToyLanguage);
	tToyLanguage.sId = "toy";
	tToyLanguage.sName = "Toy";
	tToyLanguage.sLineComment = "#";
	iRet = xuiCodeLanguageRegistryRegister(xuiCodeEditGetLanguageRegistry(pToyEdit), &tToyLanguage);
	XUI_TEST_CHECK(iRet == XUI_OK, "toy language register on widget");
	iRet = xuiCodeEditSetLanguage(pToyEdit, "missing");
	XUI_TEST_CHECK(iRet == XUI_ERROR_UNSUPPORTED && strstr(xuiCodeEditGetLastError(pToyEdit), "language") != NULL, "missing language rejected");
	iRet = xuiCodeEditSetLanguage(pToyEdit, "toy");
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetLanguage(pToyEdit), "toy") == 0, "toy language set");
	iRet = xuiCodeSelectionSetRange(xuiCodeEditGetSelection(pToyEdit), xuiCodeEditGetDocument(pToyEdit), 0, xuiCodeDocumentGetLength(xuiCodeEditGetDocument(pToyEdit)));
	XUI_TEST_CHECK(iRet == XUI_OK, "toy select all");
	iRet = xuiCommandDispatch(pContext, pToyEdit, XUI_CODE_COMMAND_TOGGLE_LINE_COMMENT, NULL, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "toy toggle comment command dispatch");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pToyEdit), "#one\n#two\n") == 0, "toy line comment metadata");
	iRet = xuiCodeEditSetText(pToyEdit, "123 abc");
	XUI_TEST_CHECK(iRet == XUI_OK, "toy plain language text");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "toy plain language layout");
	iRet = xuiRender(pContext, pTarget, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiCodeTokenBufferGetCount(xuiCodeEditGetTokenBuffer(pToyEdit)) == 0,
		"language without lexer renders as plain text");
	memset(&tToyRule, 0, sizeof(tToyRule));
	tToyRule.iSize = sizeof(tToyRule);
	tToyRule.sName = "number";
	tToyRule.sPattern = "[0-9]+";
	tToyRule.iTokenKind = XUI_CODE_TOKEN_NUMBER;
	tToyRule.iStyle = XUI_CODE_TOKEN_NUMBER;
	tToyLanguage.iLexerType = XUI_CODE_LEXER_REGEX;
	tToyLanguage.pRegexRules = &tToyRule;
	tToyLanguage.iRegexRuleCount = 1;
	iRet = xuiCodeLanguageRegistryRegister(
		xuiCodeEditGetLanguageRegistry(pToyEdit), &tToyLanguage);
	XUI_TEST_CHECK(iRet == XUI_OK, "toy regex language replace");
	iRet = xuiCodeEditSetLanguage(pToyEdit, "toy");
	XUI_TEST_CHECK(iRet == XUI_OK, "toy regex language reactivate");
	iRet = xuiRender(pContext, pTarget, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "toy regex language render");
	iRet = xuiCodeTokenBufferGetTokens(xuiCodeEditGetTokenBuffer(pToyEdit),
		xuiCodeDocumentGetVersion(xuiCodeEditGetDocument(pToyEdit)),
		arrToyTokens, 8, &iTokenCount);
	XUI_TEST_CHECK(iRet == XUI_OK && iTokenCount == 2 &&
		arrToyTokens[0].iKind == XUI_CODE_TOKEN_NUMBER &&
		arrToyTokens[0].iStartOffset == 0 && arrToyTokens[0].iEndOffset == 3,
		"selected regex language drives codeedit tokens");
	tToyLanguage.sId = "toy-language-identifier-longer-than-thirty-one-bytes";
	tToyLanguage.sName = "Long Toy";
	iRet = xuiCodeLanguageRegistryRegister(
		xuiCodeEditGetLanguageRegistry(pToyEdit), &tToyLanguage);
	XUI_TEST_CHECK(iRet == XUI_OK, "long language id register");
	iRet = xuiCodeEditSetLanguage(pToyEdit, tToyLanguage.sId);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		strcmp(xuiCodeEditGetLanguage(pToyEdit), tToyLanguage.sId) == 0,
		"language id is not truncated");
	iRet = xuiCodeEditSetLanguage(pToyEdit, "");
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetLanguage(pToyEdit), "") == 0,
		"empty language selects plain text");
	iRet = xuiRender(pContext, pTarget, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiCodeTokenBufferGetCount(xuiCodeEditGetTokenBuffer(pToyEdit)) == 0,
		"plain language clears stale syntax tokens");

	iRet = xuiCodeEditSetText(pToyEdit, "value = ");
	XUI_TEST_CHECK(iRet == XUI_OK, "inline completion reset text");
	xuiWidgetSetRect(pToyEdit, (xui_rect_t){340.0f, 30.0f, 260.0f, 36.0f});
	pScrollModel = xuiCodeEditGetScrollModel(pToyEdit);
	iRet = xuiScrollModelGetContentSize(pScrollModel, NULL, &fInlineContentHeightBefore);
	XUI_TEST_CHECK(iRet == XUI_OK, "inline completion base content height");
	iRet = xuiCodeSelectionSetRange(xuiCodeEditGetSelection(pToyEdit), xuiCodeEditGetDocument(pToyEdit), 8, 8);
	XUI_TEST_CHECK(iRet == XUI_OK, "inline completion caret");
	memset(&tVirtualText, 0, sizeof(tVirtualText));
	tVirtualText.iSize = sizeof(tVirtualText);
	tVirtualText.iKind = XUI_CODE_VIRTUAL_TEXT_INLINE_COMPLETION;
	tVirtualText.iOffset = 8;
	tVirtualText.sText = "call()\nnext()";
	iRet = xuiCodeEditSetVirtualText(pToyEdit, &tVirtualText);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeEditHasInlineCompletion(pToyEdit) &&
		strcmp(xuiCodeEditGetInlineCompletion(pToyEdit), "call()\nnext()") == 0 &&
		strcmp(xuiCodeEditGetText(pToyEdit), "value = ") == 0, "inline completion remains transient");
	memset(&tVirtualText, 0, sizeof(tVirtualText));
	iRet = xuiCodeEditGetVirtualText(pToyEdit, &tVirtualText);
	XUI_TEST_CHECK(iRet == XUI_OK && tVirtualText.iKind == XUI_CODE_VIRTUAL_TEXT_INLINE_COMPLETION &&
		tVirtualText.iOffset == 8 && strcmp(tVirtualText.sText, "call()\nnext()") == 0,
		"generic virtual text query");
	pScrollModel = xuiCodeEditGetScrollModel(pToyEdit);
	iRet = xuiScrollModelGetContentSize(pScrollModel, NULL, &fInlineContentHeightAfter);
	XUI_TEST_CHECK(iRet == XUI_OK && fInlineContentHeightAfter > fInlineContentHeightBefore,
		"multiline inline completion adds transient display rows");
	iRet = xuiSetFocusWidget(pContext, pToyEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "inline completion focus");
	iRet = xuiInputSetModifiers(pContext, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK, "inline completion clear modifiers");
	iRet = __xuiCodeEditDispatchText(pContext, 'c');
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeEditHasInlineCompletion(pToyEdit) &&
		strcmp(xuiCodeEditGetInlineCompletion(pToyEdit), "all()\nnext()") == 0 &&
		strcmp(xuiCodeEditGetText(pToyEdit), "value = c") == 0,
		"matching input advances inline completion");
	iRet = __xuiCodeEditDispatchText(pContext, 'a');
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeEditHasInlineCompletion(pToyEdit) &&
		strcmp(xuiCodeEditGetInlineCompletion(pToyEdit), "ll()\nnext()") == 0 &&
		strcmp(xuiCodeEditGetText(pToyEdit), "value = ca") == 0,
		"matching input keeps multiline inline completion");
	iRet = __xuiCodeEditDispatchKey(pContext, XUI_KEY_TAB, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiCodeEditHasInlineCompletion(pToyEdit) &&
		strcmp(xuiCodeEditGetText(pToyEdit), "value = call()\nnext()") == 0, "tab accepts inline completion");
	memset(&tVirtualText, 0, sizeof(tVirtualText));
	tVirtualText.iSize = sizeof(tVirtualText);
	tVirtualText.iKind = XUI_CODE_VIRTUAL_TEXT_INLINE_COMPLETION;
	tVirtualText.iOffset = xuiCodeDocumentGetLength(xuiCodeEditGetDocument(pToyEdit));
	tVirtualText.sText = "discarded";
	iRet = xuiCodeEditSetVirtualText(pToyEdit, &tVirtualText);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeEditHasInlineCompletion(pToyEdit), "inline completion set for escape");
	iRet = __xuiCodeEditDispatchKey(pContext, XUI_KEY_ESCAPE, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiCodeEditHasInlineCompletion(pToyEdit) &&
		strcmp(xuiCodeEditGetText(pToyEdit), "value = call()\nnext()") == 0, "escape clears inline completion");

	/* A punctuation input at a collapsed caret must be a pure insertion. This
	 * guards the editor core against replacing a following blank line or other
	 * suffix text when an application opens its own completion popup. */
	iRet = xuiCodeEditSetText(pToyEdit, "cyou\n\n# next\n");
	XUI_TEST_CHECK(iRet == XUI_OK, "punctuation preservation text");
	iRet = xuiCodeSelectionGotoOffset(xuiCodeEditGetSelection(pToyEdit),
		xuiCodeEditGetDocument(pToyEdit), 4, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "punctuation preservation caret");
	iRet = xuiSetFocusWidget(pContext, pToyEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "punctuation preservation focus");
	iRet = __xuiCodeEditDispatchKey(pContext, '.', 0u);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		strcmp(xuiCodeEditGetText(pToyEdit), "cyou\n\n# next\n") == 0,
		"printable key down preserves following document suffix");
	iRet = __xuiCodeEditDispatchText(pContext, '.');
	XUI_TEST_CHECK(iRet == XUI_OK &&
		strcmp(xuiCodeEditGetText(pToyEdit), "cyou.\n\n# next\n") == 0,
		"punctuation insert preserves following document suffix");

	iRet = xuiCodeProviderSetCompletion(xuiCodeEditGetProviders(pToyEdit),
		__xuiCodeEditCompletionProvider, &tCompletionState);
	XUI_TEST_CHECK(iRet == XUI_OK, "completion provider set");
	iRet = xuiCodeEditSetText(pToyEdit, "pr");
	XUI_TEST_CHECK(iRet == XUI_OK, "completion text");
	iRet = xuiCodeSelectionGotoOffset(xuiCodeEditGetSelection(pToyEdit),
		xuiCodeEditGetDocument(pToyEdit), 2, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "completion caret");
	iRet = xuiSetFocusWidget(pContext, pToyEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "completion focus");
	iRet = xuiInputSetModifiers(pContext, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK, "completion modifiers");
	iRet = xuiCodeEditShowCompletion(pToyEdit);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeEditIsCompletionOpen(pToyEdit) &&
		xuiCodeEditGetCompletionCount(pToyEdit) == 3 &&
		xuiCodeEditGetCompletionSelected(pToyEdit) == 0 &&
		xuiGetFocusWidget(pContext) == pToyEdit &&
		strcmp(tCompletionState.sPrefix, "pr") == 0,
		"manual completion opens without stealing focus");
	iCompletionCalls = tCompletionState.iCalls;
	iRet = __xuiCodeEditDispatchText(pContext, 'i');
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeEditIsCompletionOpen(pToyEdit) &&
		xuiCodeEditGetCompletionCount(pToyEdit) == 2 &&
		tCompletionState.iCalls == iCompletionCalls,
		"completion filters retained candidates without provider request");
	iRet = __xuiCodeEditDispatchKey(pContext, XUI_KEY_BACKSPACE, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeEditIsCompletionOpen(pToyEdit) &&
		xuiCodeEditGetCompletionCount(pToyEdit) == 3 &&
		tCompletionState.iCalls == iCompletionCalls &&
		strcmp(xuiCodeEditGetText(pToyEdit), "pr") == 0,
		"completion backspace restores retained candidates locally");
	fToyTextOriginX = 0.0f;
	XUI_TEST_CHECK(xuiCodeMarginModelGetTotalWidth(xuiCodeEditGetMargins(pToyEdit),
		&fToyTextOriginX) == XUI_OK, "completion pointer text origin");
	iRet = __xuiCodeEditPointerDown(pContext,
		340.0f + fToyTextOriginX + 4.0f, 40.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "completion outside pointer down");
	iRet = __xuiCodeEditPointerUp(pContext,
		340.0f + fToyTextOriginX + 4.0f, 40.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "completion outside pointer up");
	iRet = xuiCodeSelectionGetRange(xuiCodeEditGetSelection(pToyEdit),
		&iSelectStart, &iSelectEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiCodeEditIsCompletionOpen(pToyEdit) &&
		iSelectStart == iSelectEnd && iSelectEnd < 2,
		"clicking CodeEdit closes completion and moves caret in one click");
	iRet = xuiCodeSelectionGotoOffset(xuiCodeEditGetSelection(pToyEdit),
		xuiCodeEditGetDocument(pToyEdit), 2, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeEditShowCompletion(pToyEdit) == XUI_OK,
		"completion reopens after pointer passthrough");
	iRet = __xuiCodeEditDispatchKey(pContext, XUI_KEY_END, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeEditGetCompletionSelected(pToyEdit) == 2,
		"completion end selects last item");
	iRet = __xuiCodeEditDispatchKey(pContext, XUI_KEY_HOME, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeEditGetCompletionSelected(pToyEdit) == 0,
		"completion home selects first item");
	iRet = __xuiCodeEditDispatchKey(pContext, XUI_KEY_DOWN, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeEditGetCompletionSelected(pToyEdit) == 1 &&
		strcmp(xuiCodeEditGetInlineCompletion(pToyEdit), "ivate") == 0,
		"completion keyboard selection");
	iRet = __xuiCodeEditDispatchKey(pContext, XUI_KEY_ENTER, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiCodeEditIsCompletionOpen(pToyEdit) &&
		strcmp(xuiCodeEditGetText(pToyEdit), "private") == 0,
		"completion enter commits selected item");

	iRet = xuiCodeEditSetText(pToyEdit, "pr");
	XUI_TEST_CHECK(iRet == XUI_OK, "completion character text");
	iRet = xuiCodeSelectionGotoOffset(xuiCodeEditGetSelection(pToyEdit),
		xuiCodeEditGetDocument(pToyEdit), 2, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "completion character caret");
	XUI_TEST_CHECK(xuiCodeEditShowCompletion(pToyEdit) == XUI_OK,
		"completion character opens");
	XUI_TEST_CHECK(__xuiCodeEditDispatchKey(pContext, XUI_KEY_DOWN, 0u) == XUI_OK,
		"completion character selection");
	iRet = __xuiCodeEditDispatchText(pContext, '(');
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiCodeEditIsCompletionOpen(pToyEdit) &&
		strcmp(xuiCodeEditGetText(pToyEdit), "private(") == 0,
		"completion character commits item and character");
	XUI_TEST_CHECK(xuiCodeDocumentUndo(xuiCodeEditGetDocument(pToyEdit)) == XUI_OK &&
		strcmp(xuiCodeEditGetText(pToyEdit), "pr") == 0,
		"completion character is one undo transaction");

	iRet = xuiCodeEditSetText(pToyEdit, "p");
	XUI_TEST_CHECK(iRet == XUI_OK, "automatic completion text");
	iRet = xuiCodeSelectionGotoOffset(xuiCodeEditGetSelection(pToyEdit),
		xuiCodeEditGetDocument(pToyEdit), 1, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "automatic completion caret");
	iRet = xuiCodeEditSetCompletionOptions(pToyEdit, 1, 2, 16, 0.05f);
	XUI_TEST_CHECK(iRet == XUI_OK, "automatic completion options");
	iRet = __xuiCodeEditDispatchText(pContext, 'r');
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiCodeEditIsCompletionOpen(pToyEdit),
		"automatic completion is debounced");
	iRet = xuiUpdate(pContext, 0.03f);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiCodeEditIsCompletionOpen(pToyEdit),
		"automatic completion waits for delay");
	iRet = xuiUpdate(pContext, 0.03f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeEditIsCompletionOpen(pToyEdit) &&
		strcmp(tCompletionState.sPrefix, "pr") == 0,
		"automatic completion opens after delay");
	iRet = __xuiCodeEditDispatchKey(pContext, XUI_KEY_ESCAPE, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiCodeEditIsCompletionOpen(pToyEdit),
		"completion escape closes session");

	iRet = xuiCodeEditSetText(pToyEdit, "as");
	XUI_TEST_CHECK(iRet == XUI_OK, "async completion text");
	iRet = xuiCodeSelectionGotoOffset(xuiCodeEditGetSelection(pToyEdit),
		xuiCodeEditGetDocument(pToyEdit), 2, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "async completion caret");
	iCompletionVersion = xuiCodeDocumentGetVersion(xuiCodeEditGetDocument(pToyEdit));
	memset(arrAsyncCompletion, 0, sizeof(arrAsyncCompletion));
	arrAsyncCompletion[0].iSize = sizeof(arrAsyncCompletion[0]);
	arrAsyncCompletion[0].sLabel = "assert";
	arrAsyncCompletion[0].sInsertText = "assert";
	arrAsyncCompletion[0].sCommitCharacters = "(";
	arrAsyncCompletion[1].iSize = sizeof(arrAsyncCompletion[1]);
	arrAsyncCompletion[1].sLabel = "async";
	arrAsyncCompletion[1].sInsertText = "async";
	arrAsyncCompletion[1].sCommitCharacters = "(";
	iRet = xuiCodeEditApplyCompletionItems(
		pToyEdit, iCompletionVersion, 2, arrAsyncCompletion, 2);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeEditIsCompletionOpen(pToyEdit) &&
		xuiCodeEditGetCompletionCount(pToyEdit) == 2,
		"async completion result applies to current request");
	(void)xuiCodeEditCancelCompletion(pToyEdit);
	iRet = __xuiCodeEditDispatchText(pContext, 'x');
	XUI_TEST_CHECK(iRet == XUI_OK, "async completion advances document");
	iRet = xuiCodeEditApplyCompletionItems(
		pToyEdit, iCompletionVersion, 2, arrAsyncCompletion, 2);
	XUI_TEST_CHECK(iRet == XUI_ERROR_UNSUPPORTED &&
		!xuiCodeEditIsCompletionOpen(pToyEdit),
		"stale async completion result is rejected");

	/* Text automation receives committed UTF-8 input without assigning language
	 * semantics to individual characters. The host decides what each input does. */
	iRet = xuiCodeEditSetCompletionOptions(pToyEdit, 0, 1, 16, 0.05f);
	XUI_TEST_CHECK(iRet == XUI_OK, "automation disables built-in auto completion");
	tInputState.bCompleteDot = 1;
	tInputState.bConsumeComma = 1;
	iRet = xuiCodeEditSetInputHandler(pToyEdit, __xuiCodeEditInputHandler, &tInputState);
	XUI_TEST_CHECK(iRet == XUI_OK, "automation input handler set");
	iRet = xuiCodeEditSetText(pToyEdit, "obj");
	XUI_TEST_CHECK(iRet == XUI_OK, "automation text");
	iRet = xuiCodeSelectionGotoOffset(xuiCodeEditGetSelection(pToyEdit),
		xuiCodeEditGetDocument(pToyEdit), 3, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "automation caret");
	iRet = xuiSetFocusWidget(pContext, pToyEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "automation focus");
	iRet = __xuiCodeEditDispatchText(pContext, '.');
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pToyEdit), "obj.") == 0 &&
		tInputState.iPreviewCalls == 1 && tInputState.iCommittedCalls == 1 &&
		xuiCodeEditIsCompletionOpen(pToyEdit) && strcmp(tCompletionState.sPrefix, "") == 0,
		"committed dot requests completion through generic input action");
	(void)xuiCodeEditCancelCompletion(pToyEdit);
	iRet = __xuiCodeEditDispatchText(pContext, ',');
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pToyEdit), "obj.") == 0 &&
		tInputState.iPreviewCalls == 2 && tInputState.iCommittedCalls == 1,
		"preview input action consumes comma without a committed event");
	iRet = xuiTestRecorderSetClipboardText(&tState, "paste");
	XUI_TEST_CHECK(iRet == XUI_OK, "automation paste clipboard");
	iRet = __xuiCodeEditDispatchKey(pContext, 'V', XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pToyEdit), "obj.paste") == 0 &&
		tInputState.iLastSource == XUI_CODE_INPUT_SOURCE_PASTE &&
		tInputState.iPreviewCalls == 3 && tInputState.iCommittedCalls == 2,
		"paste uses the generic input event pipeline");
	iRet = xuiCodeEditSetInputHandler(pToyEdit, NULL, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "automation input handler clear");

	iRet = xuiCodeEditSetText(pToyEdit, "abcdef");
	XUI_TEST_CHECK(iRet == XUI_OK, "batch edit text");
	memset(arrTextEdits, 0, sizeof(arrTextEdits));
	arrTextEdits[0].iSize = sizeof(arrTextEdits[0]);
	arrTextEdits[0].tRange = (xui_code_range_t){1, 2};
	arrTextEdits[0].sText = "B";
	arrTextEdits[1].iSize = sizeof(arrTextEdits[1]);
	arrTextEdits[1].tRange = (xui_code_range_t){4, 6};
	arrTextEdits[1].sText = "EF";
	iRet = xuiCodeEditApplyTextEdits(pToyEdit, arrTextEdits, 2, 6, 6);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pToyEdit), "aBcdEF") == 0,
		"batch text edits apply in one transaction");
	iRet = xuiCodeDocumentUndo(xuiCodeEditGetDocument(pToyEdit));
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pToyEdit), "abcdef") == 0,
		"batch text edits undo together");

	memset(arrPlaceholders, 0, sizeof(arrPlaceholders));
	arrPlaceholders[0].iSize = sizeof(arrPlaceholders[0]);
	arrPlaceholders[0].iIndex = 1;
	arrPlaceholders[0].tRange = (xui_code_range_t){1, 2};
	arrPlaceholders[1].iSize = sizeof(arrPlaceholders[1]);
	arrPlaceholders[1].iIndex = 2;
	arrPlaceholders[1].tRange = (xui_code_range_t){4, 6};
	iRet = xuiCodeEditSetPlaceholders(pToyEdit, arrPlaceholders, 2, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "placeholder session set");
	memset(&arrTextEdits[0], 0, sizeof(arrTextEdits[0]));
	arrTextEdits[0].iSize = sizeof(arrTextEdits[0]);
	arrTextEdits[0].tRange = (xui_code_range_t){1, 2};
	arrTextEdits[0].sText = "LONG";
	iRet = xuiCodeEditApplyTextEdits(pToyEdit, arrTextEdits, 1, 5, 5);
	XUI_TEST_CHECK(iRet == XUI_OK, "placeholder edit applies");
	iRet = xuiCodeEditMovePlaceholder(pToyEdit, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "placeholder moves forward");
	memset(&tActivePlaceholder, 0, sizeof(tActivePlaceholder));
	iRet = xuiCodeEditGetActivePlaceholder(pToyEdit, &tActivePlaceholder);
	XUI_TEST_CHECK(iRet == XUI_OK && tActivePlaceholder.iIndex == 2 &&
		tActivePlaceholder.tRange.iStart == 7 && tActivePlaceholder.tRange.iEnd == 9,
		"placeholder ranges track preceding edits");
	(void)xuiCodeEditClearPlaceholders(pToyEdit);

	iRet = xuiCodeProviderSetSignature(xuiCodeEditGetProviders(pToyEdit),
		__xuiCodeEditSignatureProvider, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "signature provider set");
	iRet = xuiCodeEditRequestSignatureHelp(pToyEdit);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeEditIsSignatureHelpOpen(pToyEdit) &&
		xuiGetFocusWidget(pContext) == pToyEdit, "signature popup opens without stealing focus");
	iRet = __xuiCodeEditDispatchKey(pContext, XUI_KEY_ESCAPE, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiCodeEditIsSignatureHelpOpen(pToyEdit),
		"escape closes signature popup");
	memset(&tSignatureHelp, 0, sizeof(tSignatureHelp));
	tSignatureHelp.iSize = sizeof(uint32_t);
	tSignatureHelp.sLabel = "call(value)";
	tSignatureHelp.iActiveParameter = -1;
	iRet = xuiCodeEditShowSignatureHelp(pToyEdit, &tSignatureHelp);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT &&
		!xuiCodeEditIsSignatureHelpOpen(pToyEdit),
		"short direct signature descriptor rejected");
	memset(&tSignatureParameter, 0, sizeof(tSignatureParameter));
	tSignatureParameter.iSize = sizeof(tSignatureParameter);
	tSignatureParameter.tLabelRange = (xui_code_range_t){5, 50};
	memset(&tSignatureHelp, 0, sizeof(tSignatureHelp));
	tSignatureHelp.iSize = sizeof(tSignatureHelp);
	tSignatureHelp.sLabel = "call(value)";
	tSignatureHelp.pParameters = &tSignatureParameter;
	tSignatureHelp.iParameterCount = 1;
	tSignatureHelp.iActiveParameter = 0;
	iRet = xuiCodeEditShowSignatureHelp(pToyEdit, &tSignatureHelp);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT &&
		!xuiCodeEditIsSignatureHelpOpen(pToyEdit),
		"invalid direct signature range rejected");
	memset(&tHint, 0, sizeof(tHint));
	tHint.iSize = sizeof(uint32_t);
	tHint.tRange = (xui_code_range_t){1, 2};
	tHint.sText = "short";
	iRet = xuiCodeEditShowHint(pToyEdit, &tHint);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && !xuiCodeEditIsHintOpen(pToyEdit),
		"short direct hint descriptor rejected");
	memset(&tHint, 0, sizeof(tHint));
	tHint.iSize = sizeof(tHint);
	tHint.tRange = (xui_code_range_t){2, 1};
	tHint.sText = "invalid range";
	iRet = xuiCodeEditShowHint(pToyEdit, &tHint);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && !xuiCodeEditIsHintOpen(pToyEdit),
		"invalid direct hint range rejected");
	tHint.tRange = (xui_code_range_t){1, 2};
	tHint.sText = "automation hint";
	tHint.sContentType = "text/plain";
	iRet = xuiCodeEditShowHint(pToyEdit, &tHint);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiCodeEditIsHintOpen(pToyEdit), "hint popup opens");
	iRet = xuiCodeEditGetOffsetRect(pToyEdit, 1, &tRangeRect);
	XUI_TEST_CHECK(iRet == XUI_OK && tRangeRect.fH > 0.0f, "offset anchor rect query");
	XUI_TEST_CHECK(xuiCodeEditCloseHint(pToyEdit) == XUI_OK && !xuiCodeEditIsHintOpen(pToyEdit),
		"hint popup closes");

	iRet = xuiCodeEditSetText(pToyEdit, "aa\nbb\ncc\n");
	XUI_TEST_CHECK(iRet == XUI_OK, "tracked edit text reset");
	iRet = xuiCodeAnnotationSetMarker(xuiCodeEditGetAnnotations(pToyEdit), 2,
		XUI_CODE_MARKER_BOOKMARK, 0u, "tracked", 0u);
	XUI_TEST_CHECK(iRet == XUI_OK, "tracked edit marker set");
	iRet = xuiCodeAnnotationSetIndicator(xuiCodeEditGetAnnotations(pToyEdit), 77,
		XUI_CODE_INDICATOR_UNDERLINE, 6, 8, 0u, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK, "tracked edit indicator set");
	memset(&tDiagnostic, 0, sizeof(tDiagnostic));
	tDiagnostic.iSize = sizeof(tDiagnostic);
	tDiagnostic.tRange = (xui_code_range_t){6, 8};
	tDiagnostic.iSeverity = XUI_CODE_DIAGNOSTIC_WARNING;
	tDiagnostic.sMessage = "tracked";
	iRet = xuiCodeAnnotationSetDiagnostics(xuiCodeEditGetAnnotations(pToyEdit),
		&tDiagnostic, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "tracked edit diagnostic set");
	memset(&tFoldRange, 0, sizeof(tFoldRange));
	tFoldRange.iSize = sizeof(tFoldRange);
	tFoldRange.iStartLine = 1;
	tFoldRange.iEndLine = 2;
	tFoldRange.iFlags = XUI_CODE_FOLD_HEADER;
	iRet = xuiCodeFoldStateSetRanges(xuiCodeEditGetFoldState(pToyEdit), &tFoldRange, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "tracked edit fold set");
	memset(arrPlaceholders, 0, sizeof(arrPlaceholders));
	arrPlaceholders[0].iSize = sizeof(arrPlaceholders[0]);
	arrPlaceholders[0].iIndex = 1;
	arrPlaceholders[0].tRange = (xui_code_range_t){6, 8};
	iRet = xuiCodeEditSetPlaceholders(pToyEdit, arrPlaceholders, 1, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "tracked edit placeholder set");
	iRet = xuiCodeSelectionSetRange(xuiCodeEditGetSelection(pToyEdit),
		xuiCodeEditGetDocument(pToyEdit), 0, 0);
	if ( iRet == XUI_OK ) iRet = xuiSetFocusWidget(pContext, pToyEdit);
	if ( iRet == XUI_OK ) iRet = __xuiCodeEditDispatchText(pContext, 'X');
	if ( iRet == XUI_OK ) iRet = __xuiCodeEditDispatchKey(pContext, XUI_KEY_ENTER, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pToyEdit),
		"X\naa\nbb\ncc\n") == 0, "typing and newline edit tracked text");
	iRet = xuiCodeAnnotationGetMarkers(xuiCodeEditGetAnnotations(pToyEdit),
		3, NULL, 0, &iMarginCount);
	XUI_TEST_CHECK(iRet == XUI_OK && iMarginCount == 1,
		"typing and newline shift marker line");
	iRet = xuiCodeAnnotationGetIndicatorsAt(xuiCodeEditGetAnnotations(pToyEdit),
		8, arrIndicators, 4, &iTokenCount);
	XUI_TEST_CHECK(iRet == XUI_OK && iTokenCount == 1 &&
		arrIndicators[0].tRange.iStart == 8 && arrIndicators[0].tRange.iEnd == 10,
		"typing and newline shift indicator range");
	iRet = xuiCodeAnnotationGetDiagnosticsAt(xuiCodeEditGetAnnotations(pToyEdit),
		8, &tDiagnostic, 1, &iTokenCount);
	XUI_TEST_CHECK(iRet == XUI_OK && iTokenCount == 1 &&
		tDiagnostic.tRange.iStart == 8 && tDiagnostic.tRange.iEnd == 10,
		"typing and newline shift diagnostic range");
	iRet = xuiCodeFoldStateGetRange(xuiCodeEditGetFoldState(pToyEdit), 0, &tFoldRange);
	XUI_TEST_CHECK(iRet == XUI_OK && tFoldRange.iStartLine == 2 &&
		tFoldRange.iEndLine == 3, "typing and newline shift fold range");
	iRet = xuiCodeEditGetActivePlaceholder(pToyEdit, &tActivePlaceholder);
	XUI_TEST_CHECK(iRet == XUI_OK && tActivePlaceholder.tRange.iStart == 8 &&
		tActivePlaceholder.tRange.iEnd == 10,
		"typing and newline shift placeholder range");
	iRet = xuiCodeDocumentUndo(xuiCodeEditGetDocument(pToyEdit));
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pToyEdit),
		"aa\nbb\ncc\n") == 0, "tracked edit undo text");
	iRet = xuiCodeAnnotationGetDiagnosticsAt(xuiCodeEditGetAnnotations(pToyEdit),
		6, &tDiagnostic, 1, &iTokenCount);
	XUI_TEST_CHECK(iRet == XUI_OK && iTokenCount == 1 &&
		tDiagnostic.tRange.iStart == 6 && tDiagnostic.tRange.iEnd == 8,
		"undo restores diagnostic geometry");
	iRet = xuiCodeFoldStateGetRange(xuiCodeEditGetFoldState(pToyEdit), 0, &tFoldRange);
	XUI_TEST_CHECK(iRet == XUI_OK && tFoldRange.iStartLine == 1 &&
		tFoldRange.iEndLine == 2, "undo restores fold geometry");
	iRet = xuiCodeDocumentRedo(xuiCodeEditGetDocument(pToyEdit));
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiCodeEditGetText(pToyEdit),
		"X\naa\nbb\ncc\n") == 0, "tracked edit redo text");
	iRet = xuiCodeAnnotationGetDiagnosticsAt(xuiCodeEditGetAnnotations(pToyEdit),
		8, &tDiagnostic, 1, &iTokenCount);
	XUI_TEST_CHECK(iRet == XUI_OK && iTokenCount == 1 &&
		tDiagnostic.tRange.iStart == 8 && tDiagnostic.tRange.iEnd == 10,
		"redo restores diagnostic geometry");
	iRet = xuiCodeDocumentSetText(xuiCodeEditGetDocument(pToyEdit), "reset");
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiCodeAnnotationGetDiagnosticCount(xuiCodeEditGetAnnotations(pToyEdit)) == 0 &&
		xuiCodeFoldStateGetCount(xuiCodeEditGetFoldState(pToyEdit)) == 0 &&
		xuiCodeEditGetActivePlaceholder(pToyEdit, &tActivePlaceholder) == XUI_ERROR_UNSUPPORTED,
		"direct full document reset clears tracked editor state");

	iRet = xuiCodeEditSetText(pToyEdit,
		"line00_abcdefghijklmnopqrstuvwxyz_abcdefghijklmnopqrstuvwxyz_abcdefghijklmnopqrstuvwxyz_abcdefghijklmnopqrstuvwxyz\n"
		"line01\nline02\nline03\nline04\nline05\nline06\nline07\n"
		"line08\nline09\nline10\nline11\nline12\nline13\nline14\nline15\n");
	XUI_TEST_CHECK(iRet == XUI_OK, "minimap text");
	iRet = xuiCodeEditSetMinimap(pToyEdit, 1, 64.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "minimap enable");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "minimap layout");
	tMinimapRect = xuiCodeEditGetMinimapRect(pToyEdit);
	tHorizontalRect = xuiWidgetGetRect(xuiCodeEditGetHScrollBarWidget(pToyEdit));
	tEditorContentRect = xuiWidgetGetContentRect(pToyEdit);
	XUI_TEST_CHECK(tMinimapRect.fW == 64.0f && tMinimapRect.fH == tEditorContentRect.fH &&
		(xuiCodeEditGetDisplayOptions(pToyEdit) & XUI_CODE_EDIT_SHOW_MINIMAP) != 0,
		"minimap reserves right viewport");
	XUI_TEST_CHECK(!xuiWidgetGetVisible(xuiCodeEditGetVScrollBarWidget(pToyEdit)),
		"minimap replaces vertical scrollbar");
	XUI_TEST_CHECK(xuiWidgetGetVisible(xuiCodeEditGetHScrollBarWidget(pToyEdit)) &&
		tHorizontalRect.fX + tHorizontalRect.fW == tMinimapRect.fX,
		"horizontal scrollbar ends flush at minimap");
	XUI_TEST_CHECK(xuiQueryCursor(pContext,
		(int)(340.0f + tMinimapRect.fX + tMinimapRect.fW * 0.5f),
		(int)(30.0f + tMinimapRect.fY + tMinimapRect.fH * 0.5f)) == XUI_CURSOR_ARROW,
		"codeedit minimap uses arrow cursor");
	(void)xuiWidgetInvalidate(pToyEdit, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	iRet = xuiRender(pContext, pTarget, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "minimap render");
	pCodeCache = xuiWidgetGetCacheSurface(pToyEdit, xuiWidgetGetStateId(pToyEdit));
	XUI_TEST_CHECK(pCodeCache != NULL, "minimap cache surface");
	tRangeRect = xuiTestSurfaceGetLastRect(pCodeCache);
	XUI_TEST_CHECK(xuiTestSurfaceGetLastColor(pCodeCache) == XUI_COLOR_RGBA(37, 99, 235, 116) &&
		tRangeRect.fX == tMinimapRect.fX + 1.0f &&
		tRangeRect.fW == tMinimapRect.fW - 1.0f,
		"minimap viewport is translucent and preserves divider");
	iRet = xuiCodeEditSetScroll(pToyEdit, 0.0f, 0.0f);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerDownEx(pContext, 1401u,
		XUI_POINTER_TYPE_TOUCH,
		(int)(340.0f + tMinimapRect.fX + tMinimapRect.fW * 0.5f),
		(int)(30.0f + tMinimapRect.fY + tMinimapRect.fH * 0.25f),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiCodeEditGetScroll(pToyEdit, NULL, &fScrollBefore);
	XUI_TEST_CHECK(iRet == XUI_OK && fScrollBefore > 0.0f &&
		xuiGetPointerCaptureEx(pContext, 1401u, XUI_POINTER_TYPE_TOUCH) == pToyEdit,
		"codeedit owner touch captures minimap drag");
	iRet = xuiInputPointerDownEx(pContext, 1402u, XUI_POINTER_TYPE_TOUCH,
		(int)(340.0f + tMinimapRect.fX + tMinimapRect.fW * 0.5f),
		(int)(30.0f + tMinimapRect.fY + tMinimapRect.fH - 2.0f),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerMoveEx(pContext, 1402u,
		XUI_POINTER_TYPE_TOUCH,
		(int)(340.0f + tMinimapRect.fX + tMinimapRect.fW * 0.5f),
		(int)(30.0f + tMinimapRect.fY + tMinimapRect.fH - 2.0f),
		XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUpEx(pContext, 1402u,
		XUI_POINTER_TYPE_TOUCH,
		(int)(340.0f + tMinimapRect.fX + tMinimapRect.fW * 0.5f),
		(int)(30.0f + tMinimapRect.fY + tMinimapRect.fH - 2.0f),
		XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiCodeEditGetScroll(pToyEdit, NULL, &fScrollY);
	XUI_TEST_CHECK(iRet == XUI_OK && fScrollY == fScrollBefore &&
		xuiGetPointerCaptureEx(pContext, 1401u, XUI_POINTER_TYPE_TOUCH) == pToyEdit &&
		xuiGetPointerCaptureEx(pContext, 1402u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"unrelated touch cannot scroll minimap or release owner");
	iRet = xuiInputPointerMoveEx(pContext, 1401u, XUI_POINTER_TYPE_TOUCH,
		(int)(340.0f + tMinimapRect.fX + tMinimapRect.fW * 0.5f),
		(int)(30.0f + tMinimapRect.fY + tMinimapRect.fH - 2.0f),
		XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiCodeEditGetScroll(pToyEdit, NULL, &fScrollY);
	XUI_TEST_CHECK(iRet == XUI_OK && fScrollY > fScrollBefore,
		"codeedit owner touch scrolls minimap");
	iRet = xuiRenderPrepare(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerMoveEx(pContext, 1401u, XUI_POINTER_TYPE_TOUCH,
		(int)(340.0f + tMinimapRect.fX + 2.0f), (int)(30.0f + tMinimapRect.fY + tMinimapRect.fH - 2.0f),
		XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && !(xuiWidgetGetDirtyFlags(pToyEdit) & XUI_WIDGET_DIRTY_CACHE),
		"horizontal minimap move keeps the paint cache");
	iRet = xuiInputPointerUpEx(pContext, 1401u, XUI_POINTER_TYPE_TOUCH,
		(int)(340.0f + tMinimapRect.fX + tMinimapRect.fW * 0.5f),
		(int)(30.0f + tMinimapRect.fY + 2.0f),
		XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiCodeEditGetScroll(pToyEdit, NULL, &fScrollY);
	XUI_TEST_CHECK(iRet == XUI_OK && fScrollY < fScrollBefore &&
		xuiGetPointerCaptureEx(pContext, 1401u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"minimap uses final touch position and releases capture");

	/* Exercise both embedded bars with padding, including a layout while captured. */
	iRet = xuiCodeEditSetMinimap(pToyEdit, 0, 0.0f);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(pToyEdit, (xui_rect_t){340, 30, 260, 120});
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetPadding(pToyEdit, (xui_thickness_t){13, 9, 7, 5});
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "codeedit padded scrollbar layout");
	for ( int iAxis = 0; iAxis < 2; ++iAxis ) {
		xui_widget pBar = iAxis == 0 ? xuiCodeEditGetHScrollBarWidget(pToyEdit) : xuiCodeEditGetVScrollBarWidget(pToyEdit);
		iRet = xuiCodeEditSetScroll(pToyEdit, 0.0f, 0.0f);
		if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
		XUI_TEST_CHECK(iRet == XUI_OK && xuiWidgetGetVisible(pBar), "codeedit padded scrollbar visible");
		xui_rect_t tContent = xuiWidgetGetContentRect(pToyEdit);
		xui_rect_t tBefore = xuiWidgetGetRect(pBar);
		XUI_TEST_CHECK(iAxis == 0 ? tBefore.fX == tContent.fX && tBefore.fY + tBefore.fH == tContent.fY + tContent.fH
			: tBefore.fY == tContent.fY && tBefore.fX + tBefore.fW == tContent.fX + tContent.fW,
			"codeedit padded scrollbar aligns to the content edge");
		xui_rect_t tWorld = xuiWidgetGetWorldRect(pBar);
		xui_rect_t tThumb = xuiScrollBarGetThumbRect(pBar);
		xui_rect_t tTrack = xuiScrollBarGetTrackRect(pBar);
		XUI_TEST_CHECK(iAxis == 0 ? tTrack.fW > tThumb.fW : tTrack.fH > tThumb.fH,
			"codeedit padded scrollbar thumb has travel");
		float fX = tWorld.fX + tThumb.fX + 0.5f * tThumb.fW;
		float fY = tWorld.fY + tThumb.fY + 0.5f * tThumb.fH;
		iRet = __xuiCodeEditPointerDown(pContext, fX, fY);
		XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pBar,
			"codeedit padded scrollbar thumb down");
		iRet = xuiWidgetInvalidate(pToyEdit, XUI_WIDGET_DIRTY_LAYOUT);
		if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
		if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
		xui_rect_t tAfter = xuiWidgetGetRect(pBar);
		XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pBar &&
			tBefore.fX == tAfter.fX && tBefore.fY == tAfter.fY && tBefore.fW == tAfter.fW && tBefore.fH == tAfter.fH,
			"codeedit padded scrollbar tracks stay still while captured");
		if ( iAxis == 0 ) fX += 24.0f;
		else fY += 24.0f;
		iRet = __xuiCodeEditPointerMove(pContext, fX, fY);
		XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pBar,
			"codeedit padded scrollbar thumb moves while captured");
		iRet = __xuiCodeEditPointerUp(pContext, fX, fY);
		if ( iRet == XUI_OK ) iRet = xuiCodeEditGetScroll(pToyEdit, &fScrollX, &fScrollY);
		XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL &&
			(iAxis == 0 ? fScrollX > 0.0f && fScrollX == xuiScrollBarGetValue(pBar) && fScrollY == 0.0f
				: fScrollY > 0.0f && fScrollY == xuiScrollBarGetValue(pBar) && fScrollX == 0.0f),
			"codeedit padded scrollbar updates only its axis");
	}

cleanup:
	if ( pFindScope != NULL ) xuiCodeFindScopeDestroy(pFindScope);
	if ( pBracketEdit != NULL ) { xuiWidgetDestroy(pBracketEdit); pBracketEdit = NULL; }
	if ( pTabIndentEdit != NULL ) { xuiWidgetDestroy(pTabIndentEdit); pTabIndentEdit = NULL; }
	if ( pTarget != NULL ) tState.hooks.surfaceDestroy(&tState.hooks, pTarget);
	xuiDestroy(pContext);
	xuiCodeThemeDestroy(pOverrideTheme);
	if ( pFont != NULL ) tState.hooks.fontDestroy(&tState.hooks, pFont);
	if ( iFailed ) return 1;
	printf("xui_code_edit_test passed\n");
	return 0;
}
