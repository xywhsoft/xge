#include "xui.h"

#include <stdbool.h>
#include <string.h>

#define LONG_LABEL_SIZE 321

enum { FAIL_EDITOR_GROWTH = 1, FAIL_EDITOR_LAYOUT, FAIL_MENU_COPY, FAIL_MENU_LAYOUT,
	TRACK_PREVIOUS_VALUE, TRACK_REDACTED, TRACK_PLAINTEXT };

/* Inject failures into this test executable only. */

static int g_iFault;
static int g_bInMenu;
static xui_widget g_pMenu, g_pEditor;

__declspec(dllexport) int xuiComboBoxTestFault(int iFault)
{
	int iOld = g_iFault;
	g_iFault = iFault;
	return iOld;
}

int __real_xuiInternalTextBufferReserve(char** ppBuffer, int* pCapacity, int iRequired);
int __wrap_xuiInternalTextBufferReserve(char** ppBuffer, int* pCapacity, int iRequired)
{
	if ( g_iFault == FAIL_EDITOR_GROWTH && iRequired == LONG_LABEL_SIZE && *pCapacity < iRequired ) {
		g_iFault = 0;
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	return __real_xuiInternalTextBufferReserve(ppBuffer, pCapacity, iRequired);
}

int __real_xuiMenuSetItems(xui_widget pMenu, const xui_menu_item_t* pItems, int iCount);
int __wrap_xuiMenuSetItems(xui_widget pMenu, const xui_menu_item_t* pItems, int iCount)
{
	int iRet;
	g_pMenu = pMenu;
	g_bInMenu++;
	iRet = __real_xuiMenuSetItems(pMenu, pItems, iCount);
	g_bInMenu--;
	return iRet;
}

char* __real_xrtStrDup(const char* sText);
char* __wrap_xrtStrDup(const char* sText)
{
	if ( g_iFault == FAIL_MENU_COPY && g_bInMenu ) {
		g_iFault = 0;
		return NULL;
	}
	return __real_xrtStrDup(sText);
}

int __real_xuiWidgetInvalidate(xui_widget pWidget, uint32_t iFlags);
int __wrap_xuiWidgetInvalidate(xui_widget pWidget, uint32_t iFlags)
{
	if ( ((g_iFault == FAIL_MENU_LAYOUT && g_bInMenu && pWidget == g_pMenu) ||
	      (g_iFault == FAIL_EDITOR_LAYOUT && pWidget == g_pEditor && pWidget != NULL)) &&
	     iFlags == (XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER) ) {
		g_iFault = 0;
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	return __real_xuiWidgetInvalidate(pWidget, iFlags);
}

int __real_xuiInputSetText(xui_widget pInput, const char* sText);
int __wrap_xuiInputSetText(xui_widget pInput, const char* sText)
{
	int iRet;
	if ( g_iFault == FAIL_EDITOR_LAYOUT && sText != NULL && strlen(sText) == LONG_LABEL_SIZE - 1 )
		g_pEditor = pInput;
	iRet = __real_xuiInputSetText(pInput, sText);
	g_pEditor = NULL;
	return iRet;
}

void __real_xuiInternalNativeAccessibilityTrackDualValue(xui_widget pWidget,
	const char* sText, bool bHasRange, double fNumber);
void __wrap_xuiInternalNativeAccessibilityTrackDualValue(xui_widget pWidget,
	const char* sText, bool bHasRange, double fNumber)
{
	if ( g_iFault == TRACK_PREVIOUS_VALUE ) g_iFault = sText == NULL ? TRACK_REDACTED : TRACK_PLAINTEXT;
	__real_xuiInternalNativeAccessibilityTrackDualValue(pWidget, sText, bHasRange, fNumber);
}

#include "xui_test_recorder.h"

#include <stdio.h>


#define CHECK(expr) do { if (!(expr)) { \
	fprintf(stderr, "%s:%d: %s\n", sCase, __LINE__, #expr); \
	iFailed = 1; goto cleanup; \
} } while (0)

static xui_context g_pContext;
static xui_widget g_pCombo, g_pRejectFocus;
static const char* g_sDraft;
static int g_iModeAtFocus, g_bDraftAtFocus, g_iSelects, g_iTextChanges;
static int (*g_onImeEnabled)(xui_test_hooks, int);

static int fail_focus(xui_test_hooks hooks, int bEnabled)
{
	if ( g_pRejectFocus != NULL && xuiGetFocusWidget(g_pContext) == g_pRejectFocus ) {
		g_pRejectFocus = NULL;
		g_iModeAtFocus = xuiComboBoxGetMode(g_pCombo);
		g_bDraftAtFocus = strcmp(xuiInputGetText(xuiComboBoxGetInputWidget(g_pCombo)), g_sDraft) == 0;
		return XUI_ERROR_CALLBACK_FAILED;
	}
	return g_onImeEnabled(hooks, bEnabled);
}

static void on_select(xui_widget pCombo, int iIndex, int iValue, void* pUser)
{
	(void)pCombo; (void)iIndex; (void)iValue; (void)pUser;
	g_iSelects++;
}

static void on_text(xui_widget pCombo, const char* sText, void* pUser)
{
	(void)pCombo; (void)sText; (void)pUser;
	g_iTextChanges++;
}

static int same_rect(xui_rect_t a, xui_rect_t b)
{
	return a.fX == b.fX && a.fY == b.fY && a.fW == b.fW && a.fH == b.fH;
}

static int run_case(const char* sCase)
{
	char sLong[LONG_LABEL_SIZE];
	const char* arrItems[] = {"First", "Second", sLong};
	const char* arrNew[] = {sLong, "New second"};
	const int arrEnabled[] = {0, 1, 1};
	xui_test_recorder_t hooks;
	xui_context pContext = NULL;
	xui_widget pRoot = NULL, pCombo = NULL, pInput, pMenu, pPopup, pOldFocus;
	xui_rect_t tRow, tWorld, tPopup;
	xui_edit_behavior_t tBehavior = {.iSize = sizeof(tBehavior), .iTabBehavior = XUI_EDIT_TAB_INSERT};
	xui_edit_behavior_t tActual = {.iSize = sizeof(tActual)};
	float fX = 0, fY = 0;
	int iFailed = 0, iRet, iOldChanges, iStart, iEnd;
	int bFocusEditor = strcmp(sCase, "focus-editor") == 0;
	int bModePopup = strcmp(sCase, "mode-popup") == 0;
	int bMenuLayout = strcmp(sCase, "menu-layout") == 0;
	int bProtected = strcmp(sCase, "protected") == 0;
	int bSelected = strcmp(sCase, "selected") == 0;
	int bEnter = strcmp(sCase, "focus-enter") == 0 || bModePopup || bFocusEditor;
	int bLeave = strcmp(sCase, "focus-leave") == 0;
	int bFocus = (bEnter && !bModePopup && !bFocusEditor) || bLeave;
	int bPopup = !(bFocus || bFocusEditor || bSelected);
	int bEnabled = strcmp(sCase, "enabled") == 0;
	int iFault = (strcmp(sCase, "editor") == 0 || bModePopup || bFocusEditor || bSelected) ? FAIL_EDITOR_GROWTH :
		(strcmp(sCase, "editor-layout") == 0 ? FAIL_EDITOR_LAYOUT : (bMenuLayout ? FAIL_MENU_LAYOUT : FAIL_MENU_COPY));
	int iOldMode = bEnter ? XUI_COMBOBOX_MODE_SELECT : XUI_COMBOBOX_MODE_EDIT;
	const char* sDraft = bEnter ? "Hidden draft" : "Draft";
	xui_combobox_desc_t tDesc = {.iSize = sizeof(tDesc), .iMode = iOldMode,
		.arrItems = arrItems, .iItemCount = 3, .iSelected = bEnter ? 2 : 0};

	memset(sLong, 'W', sizeof(sLong) - 1);
	sLong[sizeof(sLong) - 1] = '\0';
	xuiTestRecorderInit(&hooks);
	g_onImeEnabled = hooks.hooks.imeSetEnabled;
	hooks.hooks.imeSetEnabled = fail_focus;
	CHECK(xuiTestCreate(&hooks.hooks, NULL, &pContext) == XUI_OK);
	g_pContext = pContext;
	CHECK(xuiInputViewport(pContext, 420, 320) == XUI_OK && xuiWidgetCreate(pContext, &pRoot) == XUI_OK);
	CHECK(xuiWidgetSetRect(pRoot, (xui_rect_t){0, 0, 420, 320}) == XUI_OK && xuiSetRootWidget(pContext, pRoot) == XUI_OK);
	CHECK(xuiComboBoxCreate(pContext, &pCombo, &tDesc) == XUI_OK &&
	      xuiWidgetSetRect(pCombo, (xui_rect_t){24, 20, 176, 30}) == XUI_OK &&
	      xuiWidgetAddChild(pRoot, pCombo) == XUI_OK && xuiLayout(pContext) == XUI_OK);
	g_pCombo = pCombo;
	pInput = xuiComboBoxGetInputWidget(pCombo);
	pMenu = xuiComboBoxGetMenuWidget(pCombo);
	pPopup = xuiComboBoxGetPopupWidget(pCombo);
	CHECK(xuiComboBoxSetSelect(pCombo, on_select, NULL) == XUI_OK &&
	      xuiComboBoxSetTextChange(pCombo, on_text, NULL) == XUI_OK);
	if ( bLeave ) CHECK(xuiEditSetBehavior(pCombo, &tBehavior) == XUI_OK);
	CHECK(xuiSetFocusWidget(pContext, bEnter ? pCombo : pInput) == XUI_OK &&
	      xuiDispatchPendingEvents(pContext) == XUI_OK);
	/* Change the child directly so it has a draft distinct from the selected row. */
	CHECK(xuiInputSetText(pInput, sDraft) == XUI_OK && xuiInputSetSelection(pInput, 1, 3) == XUI_OK);
	if ( bProtected ) {
		CHECK(xuiInputSetPassword(pInput, 1) == XUI_OK && xuiComboBoxTestFault(TRACK_PREVIOUS_VALUE) == 0);
		/* Remove protection in the same batch, before delivering queued events. */
		CHECK(xuiComboBoxSetItems(pCombo, arrNew, 2) == XUI_OK && xuiInputSetPassword(pInput, 0) == XUI_OK &&
		      xuiComboBoxTestFault(0) == TRACK_REDACTED && xuiDispatchPendingEvents(pContext) == XUI_OK);
		CHECK(xuiComboBoxTestFault(TRACK_PREVIOUS_VALUE) == 0 && xuiComboBoxSetSelected(pCombo, 1) == XUI_OK &&
		      xuiComboBoxTestFault(0) == TRACK_PLAINTEXT);
		printf("%s: native previous value redacted when protected, retained otherwise\n", sCase);
		goto cleanup;
	}
	if ( bPopup ) {
		CHECK(xuiComboBoxOpen(pCombo) == XUI_OK && xuiLayout(pContext) == XUI_OK);
		tWorld = xuiWidgetGetWorldRect(pMenu);
		tRow = xuiMenuGetItemRect(pMenu, 1);
		fX = tWorld.fX + tRow.fX + 8.0f;
		fY = tWorld.fY + tRow.fY + tRow.fH * 0.5f;
		CHECK(xuiInputPointerDown(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		      xuiDispatchPendingEvents(pContext) == XUI_OK &&
		      xuiGetPointerCapture(pContext) == pMenu && xuiMenuGetHoverIndex(pMenu) == 1);
		tPopup = xuiPopupGetPopupRect(pPopup);
	}
	pOldFocus = xuiGetFocusWidget(pContext);
	iOldChanges = xuiComboBoxGetChangeCount(pCombo);
	g_iSelects = g_iTextChanges = 0;
	if ( bFocus ) {
		g_sDraft = sDraft;
		g_pRejectFocus = bEnter ? pInput : pCombo;
	}
	else CHECK(xuiComboBoxTestFault(iFault) == 0);
	if ( bEnter || bLeave ) iRet = xuiComboBoxSetMode(pCombo,
		bEnter ? XUI_COMBOBOX_MODE_EDIT : XUI_COMBOBOX_MODE_SELECT);
	else if ( bSelected ) iRet = xuiComboBoxSetSelected(pCombo, 2);
	else if ( bEnabled ) iRet = xuiComboBoxSetEnabledItems(pCombo, arrEnabled, 3);
	else iRet = xuiComboBoxSetItems(pCombo, arrNew, 2);
	if ( bFocus ) CHECK(iRet == XUI_ERROR_CALLBACK_FAILED && g_pRejectFocus == NULL);
	else CHECK(iRet == XUI_ERROR_OUT_OF_MEMORY && xuiComboBoxTestFault(0) == 0);
	CHECK(xuiComboBoxGetMode(pCombo) == iOldMode && xuiGetFocusWidget(pContext) == pOldFocus);
	CHECK(xuiComboBoxGetChangeCount(pCombo) == iOldChanges && g_iSelects == 0 && g_iTextChanges == 0);
	CHECK(xuiComboBoxGetSelected(pCombo) == (bEnter ? 2 : 0) &&
	      xuiComboBoxGetItemCount(pCombo) == 3 && xuiMenuGetItemCount(pMenu) == 3 &&
	      strcmp(xuiComboBoxGetItemText(pCombo, 0), "First") == 0 &&
	      strcmp(xuiMenuGetItem(pMenu, 0)->sText, "First") == 0 &&
	      (xuiMenuGetItem(pMenu, 0)->iState & XUI_MENU_ITEM_ENABLED) != 0);
	CHECK(strcmp(xuiInputGetText(pInput), sDraft) == 0 &&
	      xuiInputGetSelection(pInput, &iStart, &iEnd) == XUI_OK && iStart == 1 && iEnd == 3);
	CHECK(xuiWidgetGetVisible(pInput) == !bEnter && xuiInputIsReadonly(pInput) == bEnter &&
	      xuiWidgetGetHitTestVisible(pInput) == !bEnter && xuiWidgetGetTabStop(pInput) == !bEnter &&
	      xuiWidgetGetFocusable(pInput) == !bEnter && xuiWidgetGetFocusable(pCombo) == bEnter &&
	      xuiWidgetGetTabStop(pCombo) == bEnter);
	if ( bLeave ) CHECK(xuiEditGetBehavior(pCombo, &tActual) == XUI_OK && tActual.iTabBehavior == XUI_EDIT_TAB_INSERT);
	if ( !bPopup && !bSelected ) {
		if ( bFocus ) CHECK(g_iModeAtFocus == iOldMode && g_bDraftAtFocus);
		CHECK(xuiComboBoxSetMode(pCombo, bEnter ? XUI_COMBOBOX_MODE_EDIT : XUI_COMBOBOX_MODE_SELECT) == XUI_OK &&
		      xuiGetFocusWidget(pContext) == (bEnter ? pInput : pCombo));
	} else if ( bSelected ) {
		CHECK(xuiComboBoxSetSelected(pCombo, 2) == XUI_OK && xuiComboBoxGetSelected(pCombo) == 2 &&
		      strcmp(xuiInputGetText(pInput), sLong) == 0);
	} else if ( bMenuLayout ) {
		/* Shared Menu has already cancelled its press by this failure point. */
		CHECK(xuiComboBoxIsOpen(pCombo) && xuiGetPointerCapture(pContext) != pMenu);
		CHECK(xuiInputPointerUp(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		      xuiDispatchPendingEvents(pContext) == XUI_OK && g_iSelects == 0 && xuiComboBoxIsOpen(pCombo));
	} else {
		CHECK(xuiComboBoxGetMenuWidget(pCombo) == pMenu && xuiComboBoxGetPopupWidget(pCombo) == pPopup &&
		      xuiComboBoxIsOpen(pCombo) && xuiGetPointerCapture(pContext) == pMenu &&
		      xuiMenuGetHoverIndex(pMenu) == 1 && same_rect(tPopup, xuiPopupGetPopupRect(pPopup)));
		/* The original up must still complete the original gesture. */
		CHECK(xuiInputPointerUp(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		      xuiDispatchPendingEvents(pContext) == XUI_OK && !xuiComboBoxIsOpen(pCombo) &&
		      xuiGetFocusWidget(pContext) == (bModePopup ? pCombo : pInput) &&
		      xuiComboBoxGetSelected(pCombo) == 1 && g_iSelects == 1 && g_iTextChanges == 0);
	}
	printf("%s: committed state preserved; %s\n", sCase, bMenuLayout ?
		"cancelled Menu press did not select" : (bPopup ? "original gesture completed" : "retry succeeded"));

cleanup:
	g_pRejectFocus = NULL;
	(void)xuiComboBoxTestFault(0);
	if ( pContext != NULL ) xuiDestroy(pContext);
	return iFailed;
}

int main(int argc, char** argv)
{
	if ( argc == 1 ) {
		const char* cases[] = {"focus-editor", "mode-popup", "menu-layout", "protected",
			"selected", "focus-enter", "focus-leave", "enabled", "editor", "editor-layout", "menu"};
		for (size_t i = 0; i < sizeof(cases)/sizeof(*cases); ++i)
			if (run_case(cases[i])) return 1;
		return 0;
	}
	if ( argc != 2 ) return 2;
	return run_case(argv[1]);
}
