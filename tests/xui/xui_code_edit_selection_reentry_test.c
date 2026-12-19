#include "xui.h"
#include "xui_test_recorder.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "line %d: %s\n", __LINE__, #c); exit(1); } } while (0)
#define OK(c) REQUIRE((c) == XUI_OK)

enum { FROM_API, FROM_MODEL, FROM_TEXT_CHANGE, DESTROY_EDITOR, FROM_HISTORY };

typedef struct {
	int mode, text_events, count, destroy_status;
	int anchor[8], caret[8];
	xui_code_selection_model selection;
} probe;

static int on_edit(xui_widget widget, const xui_edit_event_t* event, void* user)
{
	probe* p = user;
	if (event->iType == XUI_EDIT_EVENT_TEXT_CHANGED) {
		++p->text_events;
		if (p->mode == FROM_TEXT_CHANGE) OK(xuiEditSetSelection(widget, 5, 2));
	} else if (event->iType == XUI_EDIT_EVENT_SELECTION_CHANGED) {
		REQUIRE(p->count < (int)(sizeof(p->anchor) / sizeof(p->anchor[0])));
		p->anchor[p->count] = event->iSelectionStart;
		p->caret[p->count++] = event->iSelectionEnd;
		if (p->count == 1 && (p->mode == FROM_API || p->mode == FROM_MODEL))
			OK(xuiEditSetSelection(widget, 5, 2));
		if (p->mode == DESTROY_EDITOR) p->destroy_status = xuiWidgetDestroyChecked(widget);
	}
	return XUI_OK;
}

static void on_history(xui_code_document doc, xui_code_range_t range, uint32_t version, void* user)
{
	(void)range;
	(void)version;
	probe* p = user;
	xui_code_selection_t state = {0};
	OK(xuiCodeSelectionGetState(p->selection, &state));
	printf("CodeEdit history: length=%d selection=%d:%d\n",
		xuiCodeDocumentGetLength(doc), state.iAnchorOffset, state.iCaretOffset);
	int at = ++p->count == 1 ? 210 : 216;
	REQUIRE(state.iAnchorOffset == at && state.iCaretOffset == at);
	REQUIRE(xuiCodeDocumentUndo(doc) == XUI_ERROR_BUSY);
}

static void check_history(xui_widget editor)
{
	/* Exercise the committed edit and history, without synthesizing IME events. */
	static char text[65537];
	static const char insert[] = "\xe4\xbd\xa0\xe5\xa5\xbd";
	xui_code_document doc = xuiCodeEditGetDocument(editor);
	xui_code_selection_model selection = xuiCodeEditGetSelection(editor);
	probe p = {.selection = selection};
	xui_code_selection_t state = {0};
	memset(text, 'a', sizeof(text) - 1);
	text[10] = '\t';
	OK(xuiCodeEditSetText(editor, text));
	OK(xuiEditSetSelection(editor, 210, 210));
	OK(xuiCodeEditingInsertText(doc, selection, insert, 0));
	OK(xuiCodeSelectionGetState(selection, &state));
	REQUIRE(state.iAnchorOffset == 216 && state.iCaretOffset == 216);
	OK(xuiCodeEditSetDocumentChangeCallbackOwned(editor, on_history, &p, NULL));
	OK(xuiEditUndo(editor));
	REQUIRE(p.count == 1 && !strcmp(xuiCodeEditGetText(editor), text));
	OK(xuiCodeSelectionGetState(selection, &state));
	REQUIRE(state.iAnchorOffset == 210 && state.iCaretOffset == 210);
	OK(xuiEditRedo(editor));
	REQUIRE(p.count == 2 && !memcmp(xuiCodeEditGetText(editor) + 210, insert, sizeof(insert) - 1));
	OK(xuiCodeSelectionGetState(selection, &state));
	REQUIRE(state.iAnchorOffset == 216 && state.iCaretOffset == 216);
	OK(xuiCodeEditSetDocumentChangeCallbackOwned(editor, NULL, NULL, NULL));

	xui_code_command_context_t other = {.iSize = sizeof(other), .pSelection = selection};
	int handled = 0;
	OK(xuiCodeDocumentCreate(&other.pDocument));
	OK(xuiCodeDocumentInsert(other.pDocument, 0, "other"));
	REQUIRE(xuiCodeCommandExecute(&other, XUI_CODE_COMMAND_UNDO, &handled) == XUI_ERROR_INVALID_ARGUMENT);
	REQUIRE(!handled && xuiCodeDocumentCanUndo(other.pDocument) &&
		!strcmp(xuiCodeDocumentGetText(other.pDocument), "other"));
	xuiCodeDocumentDestroy(other.pDocument);
}

static int run_case(int mode)
{
	const char* names[] = {"Edit API", "selection model", "text callback", "close in selection callback"};
	xui_test_recorder_t proxy;
	xui_context context;
	xui_widget root, editor;
	xui_context_desc_t options = {.iSize = sizeof(options), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_code_edit_desc_t desc = {.iSize = sizeof(desc), .sText = "0123456789\nsecond row"};
	probe p = {.mode = mode, .destroy_status = XUI_ERROR_INVALID_STATE};

	xuiTestRecorderInit(&proxy);
	OK(xuiCreateEx(&options, &context));
	OK(xuiTestRecord(context, &proxy.hooks));
	OK(xuiInputViewport(context, 320, 240));
	OK(xuiWidgetCreate(context, &root));
	OK(xuiSetRootWidget(context, root));
	OK(xuiCodeEditCreate(context, &editor, &desc));
	OK(xuiWidgetAddChild(root, editor));
	OK(xuiWidgetSetRect(editor, (xui_rect_t){4, 4, 250, 155}));
	OK(xuiUpdate(context, 0));
	if (mode == FROM_HISTORY) {
		check_history(editor);
		OK(xuiDestroyChecked(context));
		return 0;
	}
	OK(xuiEditSetEvent(editor, on_edit, &p));
	xui_code_document doc = xuiCodeEditGetDocument(editor);
	xui_code_selection_model selection = xuiCodeEditGetSelection(editor);
	if (mode == FROM_MODEL || mode == FROM_TEXT_CHANGE) {
		OK(xuiCodeSelectionSetRange(selection, doc, 2, 6));
		if (mode == FROM_TEXT_CHANGE) OK(xuiCodeDocumentInsert(doc, 0, "x"));
	} else OK(xuiEditSetSelection(editor, 2, 6));
	OK(xuiUpdate(context, 0));
	OK(xuiUpdate(context, 0));

	int pass;
	if (mode == DESTROY_EDITOR) {
		pass = p.destroy_status == XUI_OK && !xuiWidgetGetChildCount(root) && p.count == 1;
	} else {
		xui_code_selection_t state = {0};
		OK(xuiCodeSelectionGetState(selection, &state));
		pass = state.iAnchorOffset == 5 && state.iCaretOffset == 2;
		if (mode == FROM_TEXT_CHANGE)
			pass = pass && p.text_events == 1 && p.count == 1 && p.anchor[0] == 5 && p.caret[0] == 2;
		else
			pass = pass && p.text_events == 0 && p.count == 2 && p.anchor[0] == 2 && p.caret[0] == 6 &&
				p.anchor[1] == 5 && p.caret[1] == 2;
	}
	printf("CodeEdit %s: text=%d selection=%d", names[mode], p.text_events, p.count);
	for (int i = 0; i < p.count; ++i) printf(" %d:%d", p.anchor[i], p.caret[i]);
	printf(" => %s\n", pass ? "PASS" : "FAIL");
	OK(xuiDestroyChecked(context));
	return !pass;
}

int main(void)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	int failures = 0;
	for (int mode = FROM_API; mode <= FROM_HISTORY; ++mode) failures += run_case(mode);
	printf("CodeEdit selection reentry: 5 cases, %d failed\n", failures);
	return failures ? 2 : 0;
}
