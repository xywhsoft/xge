#include "xui_document_ui.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_edit_contract_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

typedef struct xui_edit_contract_state_t {
	xui_widget pLastWidget;
	int iTextChanged;
	int iSelectionChanged;
	int iValidationChanged;
	int bLastValid;
	int iPreedit;
	int iEnd;
	int iCommit;
	int iEndsSeenByCommit;
} xui_edit_contract_state_t;

static int __xuiEditContractEvent(xui_widget pWidget, const xui_edit_event_t* pEvent, void* pUser)
{
	xui_edit_contract_state_t* pState = (xui_edit_contract_state_t*)pUser;
	if ( pState == NULL || pEvent == NULL || pEvent->iSize < sizeof(*pEvent) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState->pLastWidget = pWidget;
	if ( pEvent->iType == XUI_EDIT_EVENT_TEXT_CHANGED ) pState->iTextChanged++;
	if ( pEvent->iType == XUI_EDIT_EVENT_SELECTION_CHANGED ) pState->iSelectionChanged++;
	if ( pEvent->iType == XUI_EDIT_EVENT_COMPOSITION_CHANGED ) {
		if ( pEvent->sText && pEvent->iTextSize == 4 &&
		     memcmp(pEvent->sText, "mark", 4) == 0 ) pState->iPreedit++;
		if ( pEvent->iTextSize == 0 && pEvent->bValid &&
		     pEvent->iCompositionStart == 0 && pEvent->iCompositionEnd == 0 ) pState->iEnd++;
	}
	if ( pEvent->iType == XUI_EDIT_EVENT_COMMIT ) {
		pState->iCommit++;
		pState->iEndsSeenByCommit = pState->iEnd;
	}
	if ( pEvent->iType == XUI_EDIT_EVENT_VALIDATION_CHANGED ) {
		pState->iValidationChanged++;
		pState->bLastValid = pEvent->bValid;
	}
	return XUI_OK;
}

static void __xuiEditContractDestroy(xui_widget* ppWidget)
{
	if ( ppWidget != NULL && *ppWidget != NULL ) {
		xuiWidgetDestroy(*ppWidget);
		*ppWidget = NULL;
	}
}

enum { CUT_BUSY, CUT_HOTKEY, CUT_UNAVAILABLE, CUT_RESELECT, CUT_REPLACE, CUT_LOCK, CUT_PASSWORD, CUT_EMPTY, CUT_LARGE };

static xui_widget cut_widget;
static int cut_case, cut_writes, cut_callback_result;
static unsigned cut_checks, cut_failures;
static char cut_clipboard[384];

static void cut_check(int pass, const char* widget, const char* scenario, const char* check)
{
	++cut_checks;
	if (pass) return;
	++cut_failures;
	fprintf(stderr, "FAIL: %s / %s / %s\n", widget, scenario, check);
}

static int cut_write(xui_proxy proxy, const char* text)
{
	(void)proxy;
	++cut_writes;
	if (cut_case == CUT_BUSY || cut_case == CUT_HOTKEY) return XUI_ERROR_BUSY;
	if (cut_case == CUT_UNAVAILABLE) return XUI_ERROR_UNSUPPORTED;
	if (cut_case == CUT_RESELECT) cut_callback_result = xuiEditSetSelection(cut_widget, 0, 3);
	if (cut_case == CUT_REPLACE) {
		cut_callback_result = xuiEditSetText(cut_widget, "ABCghiXYZ");
		if (cut_callback_result == XUI_OK) cut_callback_result = xuiEditSetSelection(cut_widget, 3, 6);
	}
	if (cut_case == CUT_LOCK) cut_callback_result = xuiEditSetReadonly(cut_widget, 1);
	snprintf(cut_clipboard, sizeof(cut_clipboard), "%s", text);
	return XUI_OK;
}

static int check_cut_contract(void)
{
	const char* scenarios[] = {"clipboard busy", "Ctrl+X with busy clipboard", "clipboard backend unavailable",
		"callback selects different text", "callback replaces text at same offsets", "callback makes editor readonly",
		"password", "empty selection", "large selected slice"};
	char large[327];
	memcpy(large, "ABC", 3);
	memset(large + 3, 'q', 320);
	memcpy(large + 323, "XYZ", 4);
	for (int kind = 0; kind < 2; ++kind) {
		const char* name = kind ? "TextEdit" : "Input";
		for (int mode = CUT_BUSY; mode <= CUT_LARGE; ++mode) {
			if (kind && mode == CUT_PASSWORD) continue;
			xui_test_proxy_state_t proxy;
			xui_context context = NULL;
			xui_widget root = NULL;
			xui_edit_contract_state_t events = {0};
			xuiTestProxyInit(&proxy);
			proxy.tProxy.clipboardSetText = cut_write;
			if (xuiCreate(&context) != XUI_OK || xuiSetProxy(context, &proxy.tProxy) != XUI_OK ||
				xuiWidgetCreate(context, &root) != XUI_OK || xuiSetRootWidget(context, root) != XUI_OK) return 2;
			const char* original = mode == CUT_LARGE ? large : "ABCdefXYZ";
			const xui_input_desc_t input = {.iSize = sizeof(input), .sText = original, .bPassword = mode == CUT_PASSWORD};
			const xui_text_edit_desc_t multi = {.iSize = sizeof(multi), .sText = original};
			if ((kind ? xuiTextEditCreate(context, &cut_widget, &multi) : xuiInputCreate(context, &cut_widget, &input)) != XUI_OK ||
				xuiWidgetAddChild(root, cut_widget) != XUI_OK ||
				xuiWidgetSetRect(cut_widget, (xui_rect_t){0, 0, 180, 50}) != XUI_OK ||
				xuiSetFocusWidget(context, cut_widget) != XUI_OK || xuiDispatchPendingEvents(context) != XUI_OK ||
				xuiEditSetSelection(cut_widget, 3, mode == CUT_EMPTY ? 3 : mode == CUT_LARGE ? 323 : 6) != XUI_OK ||
				xuiEditSetEvent(cut_widget, __xuiEditContractEvent, &events) != XUI_OK) return 2;
			cut_case = mode;
			cut_writes = 0;
			cut_callback_result = XUI_OK;
			strcpy(cut_clipboard, "before");
			int result;
			if (mode == CUT_HOTKEY) {
				if (xuiInputKeyDown(context, 'X', XUI_MOD_CTRL) != XUI_OK ||
					xuiInputKeyUp(context, 'X', XUI_MOD_CTRL) != XUI_OK || xuiDispatchPendingEvents(context) != XUI_OK) return 2;
				result = XUI_OK;
			} else result = xuiEditCut(cut_widget);
			const char* scenario = scenarios[mode];
			if (mode == CUT_LARGE) {
				cut_check(result == XUI_OK && !strcmp(xuiEditGetText(cut_widget), "ABCXYZ"), name, scenario, "text");
				cut_check(cut_writes == 1 && strlen(cut_clipboard) == 320 && !memcmp(cut_clipboard, large + 3, 320),
					name, scenario, "copied exact slice");
				cut_check(events.iTextChanged == 1 && xuiEditUndo(cut_widget) == XUI_OK &&
					!strcmp(xuiEditGetText(cut_widget), large), name, scenario, "normal undo");
				xuiDestroy(context);
				cut_widget = NULL;
				continue;
			}
			const int expected = mode == CUT_BUSY ? XUI_ERROR_BUSY : mode == CUT_UNAVAILABLE ? XUI_ERROR_UNSUPPORTED :
				(mode == CUT_RESELECT || mode == CUT_REPLACE || mode == CUT_LOCK) ? XUI_ERROR_INVALID_STATE : XUI_OK;
			const int changed = mode == CUT_REPLACE;
			const int copied = mode == CUT_RESELECT || mode == CUT_REPLACE || mode == CUT_LOCK;
			int first = -1, last = -1;
			cut_check(result == expected, name, scenario, "result");
			cut_check(cut_callback_result == XUI_OK, name, scenario, "callback completed");
			cut_check(!strcmp(xuiEditGetText(cut_widget), changed ? "ABCghiXYZ" : "ABCdefXYZ"), name, scenario, "text");
			cut_check(xuiEditGetSelection(cut_widget, &first, &last) == XUI_OK && first == (mode == CUT_RESELECT ? 0 : 3) &&
				last == ((mode == CUT_RESELECT || mode == CUT_EMPTY) ? 3 : 6), name, scenario, "selection");
			cut_check(cut_writes == (copied || mode == CUT_BUSY || mode == CUT_HOTKEY || mode == CUT_UNAVAILABLE) &&
				!strcmp(cut_clipboard, copied ? "def" : "before"), name, scenario, "clipboard");
			cut_check(events.iTextChanged == changed && (changed || !xuiEditCanUndo(cut_widget)), name, scenario, "notifications and undo");
			if (mode == CUT_BUSY) {
				cut_case = -1;
				cut_check(xuiEditCut(cut_widget) == XUI_OK && !strcmp(xuiEditGetText(cut_widget), "ABCXYZ") &&
					!strcmp(cut_clipboard, "def"), name, scenario, "retry succeeds after writer returns");
				cut_check(xuiEditUndo(cut_widget) == XUI_OK && !strcmp(xuiEditGetText(cut_widget), "ABCdefXYZ"),
					name, scenario, "successful cut remains undoable");
			}
			xuiDestroy(context);
			cut_widget = NULL;
		}
	}
	printf("Input/TextEdit cut contract: %u/%u checks passed\n", cut_checks - cut_failures, cut_checks);
	return cut_failures != 0;
}

int main(int argc, char** argv)
{
	xui_test_proxy_state_t tProxyState;
	xui_edit_contract_state_t tEventState;
	xui_context pContext = NULL;
	xui_font pFont = NULL;
	xui_widget pWidget = NULL;
	xui_document pDocument = NULL;
	xui_input_desc_t tInput;
	xui_text_edit_desc_t tTextEdit;
	xui_code_edit_desc_t tCodeEdit;
	xui_doc_editor_desc_t tDocumentEditor;
	xui_doc_desc_t tMarkdown;
	xui_document_snapshot pSnapshot = NULL;
	xui_doc_command_state_t tCommand;
	xui_doc_range_t tMatch;
	char sSource[64];
	uint64_t iSourceBytes;
	xui_terminal_desc_t tTerminal;
	xui_numeric_input_desc_t tNumeric;
	xui_tag_input_desc_t tTag;
	xui_combobox_desc_t tCombo;
	xui_edit_behavior_t tBehavior;
	const xui_ime_composition_t tPreedit = {.iSize = sizeof(tPreedit),
		.sText = "mark", .iTextSize = 4, .iCursor = 4, .bActive = 1};
	const char* arrItems[] = {"one", "two"};
	uint32_t iCaps;
	int iStart;
	int iEnd;
	int iFailed = 0;
	int iRet;

	if (argc == 2 && !strcmp(argv[1], "--clipboard-cut")) return check_cut_contract();
	if (argc != 1) return 2;

	memset(&tEventState, 0, sizeof(tEventState));
	xuiTestProxyInit(&tProxyState);
	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && pContext != NULL, "context create");
	iRet = xuiSetProxy(pContext, &tProxyState.tProxy);
	XUI_TEST_CHECK(iRet == XUI_OK, "proxy set");
	iRet = tProxyState.tProxy.fontLoadFile(&tProxyState.tProxy, &pFont, "test.ttf", 14.0f, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && pFont != NULL, "font create");
	XUI_TEST_CHECK(xuiSetDefaultFont(pContext, pFont) == XUI_OK, "default font");

	memset(&tInput, 0, sizeof(tInput));
	tInput.iSize = sizeof(tInput);
	tInput.sText = "abc";
	tInput.pFont = pFont;
	XUI_TEST_CHECK(xuiInputCreate(pContext, &pWidget, &tInput) == XUI_OK, "input create");
	iCaps = xuiEditGetCapabilities(pWidget);
	XUI_TEST_CHECK((iCaps & (XUI_EDIT_CAP_TEXT | XUI_EDIT_CAP_SELECTION | XUI_EDIT_CAP_CLIPBOARD |
		XUI_EDIT_CAP_UNDO | XUI_EDIT_CAP_READONLY | XUI_EDIT_CAP_IME | XUI_EDIT_CAP_FORM_VALUE)) ==
		(XUI_EDIT_CAP_TEXT | XUI_EDIT_CAP_SELECTION | XUI_EDIT_CAP_CLIPBOARD |
		 XUI_EDIT_CAP_UNDO | XUI_EDIT_CAP_READONLY | XUI_EDIT_CAP_IME | XUI_EDIT_CAP_FORM_VALUE),
		"input capabilities");
	XUI_TEST_CHECK(xuiEditSetEvent(pWidget, __xuiEditContractEvent, &tEventState) == XUI_OK, "input event");
	XUI_TEST_CHECK(xuiEditSetText(pWidget, "hello") == XUI_OK && strcmp(xuiEditGetText(pWidget), "hello") == 0,
		"input generic text");
	XUI_TEST_CHECK(tEventState.iTextChanged == 1 && tEventState.pLastWidget == pWidget, "input text event");
	XUI_TEST_CHECK(xuiEditSetSelection(pWidget, 1, 4) == XUI_OK, "input selection set");
	XUI_TEST_CHECK(xuiEditGetSelection(pWidget, &iStart, &iEnd) == XUI_OK && iStart == 1 && iEnd == 4,
		"input selection get");
	XUI_TEST_CHECK(tEventState.iSelectionChanged == 1, "input selection event");
	memset(&tBehavior, 0, sizeof(tBehavior));
	tBehavior.iSize = sizeof(tBehavior);
	tBehavior.iTabBehavior = XUI_EDIT_TAB_INSERT;
	tBehavior.iEnterBehavior = XUI_EDIT_ENTER_COMMIT;
	tBehavior.iEscapeBehavior = XUI_EDIT_ESCAPE_REVERT;
	tBehavior.bSelectAllOnFocus = 1;
	tBehavior.bCommitOnBlur = 1;
	XUI_TEST_CHECK(xuiEditSetBehavior(pWidget, &tBehavior) == XUI_OK, "input behavior set");
	memset(&tBehavior, 0, sizeof(tBehavior));
	tBehavior.iSize = sizeof(tBehavior);
	XUI_TEST_CHECK(xuiEditGetBehavior(pWidget, &tBehavior) == XUI_OK &&
		tBehavior.iTabBehavior == XUI_EDIT_TAB_INSERT && tBehavior.bCommitOnBlur, "input behavior get");
	XUI_TEST_CHECK(xuiSetRootWidget(pContext, pWidget) == XUI_OK &&
		xuiSetFocusWidget(pContext, pWidget) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK,
		"standalone Input takes focus");
	XUI_TEST_CHECK(xuiInputImeCompositionEx(pContext, &tPreedit) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK && tEventState.iPreedit == 1 &&
		tEventState.iEnd == 0 && tEventState.iCommit == 0, "Input publishes its marked text");
	XUI_TEST_CHECK(xuiSetFocusWidget(pContext, NULL) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK &&
		tEventState.iEnd == 1 && tEventState.iCommit == 1 && tEventState.iEndsSeenByCommit == 1 &&
		strcmp(xuiEditGetText(pWidget), "hello") == 0, "Input ends composition before committing on blur");
	XUI_TEST_CHECK(xuiSetFocusWidget(pContext, pWidget) == XUI_OK &&
		xuiSetFocusWidget(pContext, NULL) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK &&
		tEventState.iEnd == 1 && tEventState.iCommit == 2, "later non-composing blur does not publish another end");
	XUI_TEST_CHECK(xuiInputSetError(pWidget, 1) == XUI_OK && tEventState.iValidationChanged == 1 &&
		!tEventState.bLastValid, "input validation event");
	XUI_TEST_CHECK(xuiEditSetReadonly(pWidget, 1) == XUI_OK && xuiEditIsReadonly(pWidget), "input readonly");
	XUI_TEST_CHECK(xuiEditSetText(pWidget, "programmatic") == XUI_OK, "readonly programmatic text");
	__xuiEditContractDestroy(&pWidget);

	memset(&tTextEdit, 0, sizeof(tTextEdit));
	tTextEdit.iSize = sizeof(tTextEdit);
	tTextEdit.sText = "line one\nline two";
	tTextEdit.pFont = pFont;
	XUI_TEST_CHECK(xuiTextEditCreate(pContext, &pWidget, &tTextEdit) == XUI_OK, "text edit create");
	XUI_TEST_CHECK((xuiEditGetCapabilities(pWidget) & XUI_EDIT_CAP_MULTILINE) != 0u, "text edit multiline");
	XUI_TEST_CHECK(xuiEditSetSelection(pWidget, 0, 4) == XUI_OK && xuiEditHasSelection(pWidget), "text edit selection");
	__xuiEditContractDestroy(&pWidget);

	memset(&tCodeEdit, 0, sizeof(tCodeEdit));
	tCodeEdit.iSize = sizeof(tCodeEdit);
	tCodeEdit.sText = "int main(void) {}";
	tCodeEdit.pFont = pFont;
	XUI_TEST_CHECK(xuiCodeEditCreate(pContext, &pWidget, &tCodeEdit) == XUI_OK, "code edit create");
	XUI_TEST_CHECK((xuiEditGetCapabilities(pWidget) & (XUI_EDIT_CAP_CODE | XUI_EDIT_CAP_MULTILINE)) ==
		(XUI_EDIT_CAP_CODE | XUI_EDIT_CAP_MULTILINE), "code edit capabilities");
	XUI_TEST_CHECK(xuiEditSetText(pWidget, "return 0;") == XUI_OK && strcmp(xuiEditGetText(pWidget), "return 0;") == 0,
		"code edit generic text");
	__xuiEditContractDestroy(&pWidget);

	XUI_TEST_CHECK(xuiDocumentCreate(NULL, &pDocument) == XUI_OK, "document create");
	memset(&tDocumentEditor, 0, sizeof(tDocumentEditor));
	tDocumentEditor.iSize = sizeof(tDocumentEditor);
	tDocumentEditor.tView.iSize = sizeof(tDocumentEditor.tView);
	tDocumentEditor.tView.pDocument = pDocument;
	tDocumentEditor.tView.tRenderer.iSize = sizeof(tDocumentEditor.tView.tRenderer);
	tDocumentEditor.tView.tRenderer.tFonts.normal = pFont;
	XUI_TEST_CHECK(xuiDocumentEditorCreate(pContext, &tDocumentEditor, &pWidget) == XUI_OK,
		"document editor create");
	XUI_TEST_CHECK(xuiDocumentEditorInsertText(pWidget, "rich", 4) == XUI_OK,
		"document editor insert");
	XUI_TEST_CHECK((xuiEditGetCapabilities(pWidget) &
		(XUI_EDIT_CAP_TEXT | XUI_EDIT_CAP_SELECTION | XUI_EDIT_CAP_UNDO |
		 XUI_EDIT_CAP_IME | XUI_EDIT_CAP_MULTILINE | XUI_EDIT_CAP_STRUCTURED)) ==
		(XUI_EDIT_CAP_TEXT | XUI_EDIT_CAP_SELECTION | XUI_EDIT_CAP_UNDO |
		 XUI_EDIT_CAP_IME | XUI_EDIT_CAP_MULTILINE | XUI_EDIT_CAP_STRUCTURED),
		"document editor capabilities");
	XUI_TEST_CHECK(xuiEditGetText(pWidget) != NULL && !strcmp(xuiEditGetText(pWidget), "rich\n"),
		"document editor generic text");
	memset(&tCommand, 0, sizeof(tCommand)); tCommand.iSize = sizeof(tCommand);
	XUI_TEST_CHECK(xuiDocumentEditorQueryCommand(pWidget, XUI_DOC_EDIT_BOLD, &tCommand) == XUI_OK &&
		tCommand.bEnabled, "document editor rich command");
	XUI_TEST_CHECK(xuiDocumentViewFind(pWidget, "rich", 4, 0, 1, &tMatch) == XUI_OK,
		"document editor find");
	XUI_TEST_CHECK(xuiEditSetReadonly(pWidget, 1) == XUI_OK && xuiEditIsReadonly(pWidget),
		"document editor readonly");
	XUI_TEST_CHECK(xuiEditSetText(pWidget, "blocked") == XUI_ERROR_INVALID_STATE &&
		!strcmp(xuiEditGetText(pWidget), "rich\n"), "readonly document editor blocks writes");
	XUI_TEST_CHECK(xuiEditSetReadonly(pWidget, 0) == XUI_OK, "document editor writable");
	XUI_TEST_CHECK(xuiEditSetText(pWidget, "updated") == XUI_OK &&
		!strcmp(xuiEditGetText(pWidget), "updated\n"), "document editor generic text replacement");
	XUI_TEST_CHECK(xuiEditCanUndo(pWidget) && xuiEditUndo(pWidget) == XUI_OK &&
		!strcmp(xuiEditGetText(pWidget), "rich\n"), "document editor generic undo");
	__xuiEditContractDestroy(&pWidget);
	xuiDocumentRelease(pDocument); pDocument = NULL;

	memset(&tMarkdown, 0, sizeof(tMarkdown));
	tMarkdown.iSize = sizeof(tMarkdown); tMarkdown.iProfile = XUI_DOCUMENT_MARKDOWN;
	XUI_TEST_CHECK(xuiDocumentCreate(&tMarkdown, &pDocument) == XUI_OK &&
		xuiDocumentLoadMarkdown(pDocument, "# old\n", 6) == XUI_OK, "markdown document create");
	tDocumentEditor.tView.pDocument = pDocument;
	tDocumentEditor.iMode = XUI_DOC_SOURCE_TEXT;
	XUI_TEST_CHECK(xuiDocumentEditorCreate(pContext, &tDocumentEditor, &pWidget) == XUI_OK,
		"markdown source editor create");
	XUI_TEST_CHECK(xuiEditGetText(pWidget) != NULL && !strcmp(xuiEditGetText(pWidget), "# old\n"),
		"markdown generic source text");
	XUI_TEST_CHECK(xuiEditSetText(pWidget, "# next\n") == XUI_OK,
		"markdown generic source replacement");
	XUI_TEST_CHECK(xuiDocumentAcquireSnapshot(pDocument, &pSnapshot) == XUI_OK &&
		xuiDocumentSnapshotCopySource(pSnapshot, sSource, sizeof(sSource), &iSourceBytes) == XUI_OK &&
		!strcmp(sSource, "# next\n"), "markdown source persisted");
	xuiDocumentSnapshotRelease(pSnapshot); pSnapshot = NULL;
	XUI_TEST_CHECK(xuiDocumentViewSetMode(pWidget, XUI_DOC_VISUAL) == XUI_OK &&
		xuiDocumentViewFind(pWidget, "next", 4, 0, 1, &tMatch) == XUI_OK,
		"markdown visual projection and find");
	XUI_TEST_CHECK(xuiEditCanUndo(pWidget) && xuiEditUndo(pWidget) == XUI_OK,
		"markdown shared history after mode switch");
	XUI_TEST_CHECK(xuiDocumentAcquireSnapshot(pDocument, &pSnapshot) == XUI_OK &&
		xuiDocumentSnapshotCopySource(pSnapshot, sSource, sizeof(sSource), &iSourceBytes) == XUI_OK &&
		!strcmp(sSource, "# old\n"), "markdown source restored");
	xuiDocumentSnapshotRelease(pSnapshot); pSnapshot = NULL;
	__xuiEditContractDestroy(&pWidget);
	xuiDocumentRelease(pDocument); pDocument = NULL;

	memset(&tTerminal, 0, sizeof(tTerminal));
	tTerminal.iSize = sizeof(tTerminal);
	tTerminal.pFont = pFont;
	tTerminal.iColumns = 20;
	tTerminal.iRows = 4;
	XUI_TEST_CHECK(xuiTerminalCreate(pContext, &pWidget, &tTerminal) == XUI_OK, "terminal create");
	iCaps = xuiEditGetCapabilities(pWidget);
	XUI_TEST_CHECK((iCaps & XUI_EDIT_CAP_TERMINAL) != 0u && (iCaps & XUI_EDIT_CAP_TEXT) == 0u,
		"terminal capability boundary");
	XUI_TEST_CHECK(xuiEditSetSelection(pWidget, 0, 1) == XUI_OK && xuiEditHasSelection(pWidget),
		"terminal selection adapter");
	__xuiEditContractDestroy(&pWidget);

	memset(&tNumeric, 0, sizeof(tNumeric));
	tNumeric.iSize = sizeof(tNumeric);
	tNumeric.pFont = pFont;
	tNumeric.fMin = 0.0f;
	tNumeric.fMax = 100.0f;
	tNumeric.fStep = 1.0f;
	tNumeric.fValue = 10.0f;
	XUI_TEST_CHECK(xuiNumericInputCreate(pContext, &pWidget, &tNumeric) == XUI_OK, "numeric input create");
	XUI_TEST_CHECK((xuiEditGetCapabilities(pWidget) & XUI_EDIT_CAP_FORM_VALUE) != 0u, "numeric delegate capability");
	XUI_TEST_CHECK(xuiEditSetReadonly(pWidget, 1) == XUI_OK && xuiEditIsReadonly(pWidget), "numeric delegate readonly");
	__xuiEditContractDestroy(&pWidget);

	memset(&tTag, 0, sizeof(tTag));
	tTag.iSize = sizeof(tTag);
	tTag.sText = "draft";
	tTag.pFont = pFont;
	XUI_TEST_CHECK(xuiTagInputCreate(pContext, &pWidget, &tTag) == XUI_OK, "tag input create");
	memset(&tEventState, 0, sizeof(tEventState));
	XUI_TEST_CHECK(xuiEditSetEvent(pWidget, __xuiEditContractEvent, &tEventState) == XUI_OK, "tag event");
	XUI_TEST_CHECK(xuiEditSetText(pWidget, "tag text") == XUI_OK && tEventState.pLastWidget == pWidget,
		"tag delegate event host");
	__xuiEditContractDestroy(&pWidget);

	memset(&tCombo, 0, sizeof(tCombo));
	tCombo.iSize = sizeof(tCombo);
	tCombo.arrItems = arrItems;
	tCombo.iItemCount = 2;
	tCombo.iSelected = 0;
	tCombo.iMode = XUI_COMBOBOX_MODE_EDIT;
	tCombo.pFont = pFont;
	XUI_TEST_CHECK(xuiComboBoxCreate(pContext, &pWidget, &tCombo) == XUI_OK, "editable combo create");
	XUI_TEST_CHECK((xuiEditGetCapabilities(pWidget) & XUI_EDIT_CAP_TEXT) != 0u, "editable combo delegate");
	__xuiEditContractDestroy(&pWidget);

	tCombo.iMode = XUI_COMBOBOX_MODE_SELECT;
	XUI_TEST_CHECK(xuiComboBoxCreate(pContext, &pWidget, &tCombo) == XUI_OK, "select combo create");
	XUI_TEST_CHECK(xuiEditGetCapabilities(pWidget) == 0u, "select combo is not editor");

cleanup:
	__xuiEditContractDestroy(&pWidget);
	if ( pSnapshot != NULL ) xuiDocumentSnapshotRelease(pSnapshot);
	if ( pDocument != NULL ) xuiDocumentRelease(pDocument);
	if ( pContext != NULL ) xuiDestroy(pContext);
	if ( pFont != NULL && tProxyState.tProxy.fontDestroy != NULL ) {
		tProxyState.tProxy.fontDestroy(&tProxyState.tProxy, pFont);
	}
	if ( !iFailed ) printf("xui_edit_contract_test passed\n");
	return iFailed ? 1 : 0;
}
