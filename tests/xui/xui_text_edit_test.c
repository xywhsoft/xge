#include "xui.h"
#include "xui_test_proxy.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define XUI_TEST_KEY_BACKSPACE	XUI_KEY_BACKSPACE
#define XUI_TEST_KEY_DELETE	XUI_KEY_DELETE

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_text_edit_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

typedef struct xui_text_edit_change_t {
	int iCount;
	char sText[256];
} xui_text_edit_change_t;

static void __xuiTextEditTestChanged(xui_widget pWidget, const char* sText, void* pUser)
{
	xui_text_edit_change_t* pChange;

	(void)pWidget;
	pChange = (xui_text_edit_change_t*)pUser;
	if ( pChange == NULL ) return;
	pChange->iCount++;
	if ( sText == NULL ) sText = "";
	strncpy(pChange->sText, sText, sizeof(pChange->sText) - 1u);
	pChange->sText[sizeof(pChange->sText) - 1u] = '\0';
}

static int __xuiTextEditTestRender(xui_context pContext, xui_surface pTarget)
{
	xui_rect_i_t tFullRect;

	tFullRect = (xui_rect_i_t){0, 0, 520, 320};
	return xuiRender(pContext, pTarget, &tFullRect, 1);
}

static int __xuiTextEditTestDispatchText(xui_context pContext, uint32_t iCodepoint)
{
	int iRet;

	iRet = xuiInputText(pContext, iCodepoint);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiTextEditTestDispatchKey(xui_context pContext, int iKey, uint32_t iModifiers)
{
	int iRet;

	iRet = xuiInputKeyDown(pContext, iKey, iModifiers);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiTextEditTestDispatchIme(xui_context pContext, const char* sText)
{
	int iRet;

	iRet = xuiInputImeComposition(pContext, sText, -1, 0, 0);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiTextEditTestDispatchImePreedit(xui_context pContext, const char* sText)
{
	int iRet;

	iRet = xuiInputImeComposition(pContext, sText, -1, 0, (int)strlen(sText));
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiTextEditTestEnqueueImeRange(xui_context pContext, const char* sText,
	int bActive, int iStart, int iEnd)
{
	xui_ime_composition_t tComposition;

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
	return xuiInputImeCompositionEx(pContext, &tComposition);
}

static int __xuiTextEditTestDispatchImeRange(xui_context pContext, const char* sText,
	int bActive, int iStart, int iEnd)
{
	int iRet = __xuiTextEditTestEnqueueImeRange(pContext, sText, bActive, iStart, iEnd);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiTextEditTestRightClick(xui_context pContext, float fX, float fY)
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

static int __xuiTextEditTestClick(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = xuiInputPointerDown(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInputPointerUp(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiTextEditTestDrag(xui_context pContext, float fX0, float fY0, float fX1, float fY1)
{
	int iRet;

	iRet = xuiInputPointerDown(pContext, fX0, fY0, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInputPointerMove(pContext, fX1, fY1, XUI_POINTER_BUTTON_LEFT);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInputPointerUp(pContext, fX1, fY1, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiTextEditTestLongPress(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = xuiInputPointerDown(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiUpdate(pContext, 0.60f);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInputPointerUp(pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet != XUI_OK ) return iRet;
	return xuiDispatchPendingEvents(pContext);
}

static int __xuiTextEditTestDoubleClick(xui_context pContext, float fX, float fY)
{
	int iRet;

	iRet = __xuiTextEditTestClick(pContext, fX, fY);
	if ( iRet != XUI_OK ) return iRet;
	return __xuiTextEditTestClick(pContext, fX, fY);
}

static int __xuiTextEditTestClickMenuItem(xui_context pContext, xui_widget pMenu, int iIndex)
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

typedef struct {
	int preedit;
	int ended;
	int changed;
} text_edit_ime_observer_t;

static int observe_ime_end(xui_widget widget, const xui_edit_event_t* event, void* user)
{
	(void)widget;
	text_edit_ime_observer_t* watch = user;
	if ( event->iType == XUI_EDIT_EVENT_TEXT_CHANGED ) ++watch->changed;
	if ( event->iType == XUI_EDIT_EVENT_COMPOSITION_CHANGED ) {
		if ( event->iTextSize ) ++watch->preedit;
		else if ( event->iCompositionStart == 0 && event->iCompositionEnd == 0 ) ++watch->ended;
	}
	return XUI_OK;
}

static const char* text_edit_cache_text(xui_widget widget)
{
	xui_surface cache = xuiWidgetGetCacheSurface(widget, xuiWidgetGetStateId(widget));
	const char* text = cache ? xuiTestSurfaceGetLastText(cache) : NULL;
	return text ? text : "";
}

static int test_rejected_ime_commit(void)
{
	static const char initial[] = "top\nabc";
	xui_test_proxy_state_t proxy;
	text_edit_ime_observer_t watch = {0};
	xui_context pContext = NULL;
	xui_widget root = NULL, edit = NULL;
	xui_surface target = NULL;
	xui_font font = NULL;
	xallocationbudget* budget = NULL;
	xallocationscope scope = {0};
	int in_budget = 0, iFailed = 0, checks = 0, fails = 0;
	xui_context_desc_t context = {.iSize = sizeof(context), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_text_edit_desc_t desc = {.iSize = sizeof(desc), .sText = initial};
	char large_commit[2048];
	memset(large_commit, 'x', sizeof(large_commit) - 1);
	large_commit[sizeof(large_commit) - 1] = '\0';
	xuiTestProxyInit(&proxy);
	xuiTestProxyEnableFrameClock(&proxy, 0.0);
	XUI_TEST_CHECK(xuiCreateEx(&context, &pContext) == XUI_OK &&
		xuiSetProxy(pContext, &proxy.tProxy) == XUI_OK &&
		proxy.tProxy.fontLoadFile(&proxy.tProxy, &font, "test.ttf", 14.0f, 0) == XUI_OK &&
		xuiWidgetCreate(pContext, &root) == XUI_OK && xuiSetRootWidget(pContext, root) == XUI_OK &&
		xuiInputViewport(pContext, 520, 320) == XUI_OK &&
		xuiWidgetSetRect(root, (xui_rect_t){0, 0, 520, 320}) == XUI_OK &&
		xuiTestSurfaceCreate(&proxy, &target, 520, 320, XUI_SURFACE_USAGE_TARGET) == XUI_OK,
		"IME rejection fixture");
	desc.pFont = font;
	XUI_TEST_CHECK(xuiTextEditCreate(pContext, &edit, &desc) == XUI_OK &&
		xuiWidgetAddChild(root, edit) == XUI_OK &&
		xuiWidgetSetRect(edit, (xui_rect_t){20, 20, 220, 120}) == XUI_OK &&
		xuiSetFocusWidget(pContext, edit) == XUI_OK && xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiEditSetEvent(edit, observe_ime_end, &watch) == XUI_OK, "focus TextEdit for IME rejection");

#define CHECK_IME(expr) do { \
	++checks; \
	if ( !(expr) ) { \
		++fails; \
		fprintf(stderr, "IME rejection wrap=%d cause=%d line %d: %s\n", wrap, cause, __LINE__, #expr); \
	} \
} while ( 0 )
	for ( int wrap = 0; wrap < 2; ++wrap ) {
		for ( int cause = 0; cause < 4; ++cause ) {
			const int len = (int)sizeof(initial) - 1;
			const int limit = cause < 2 ? len + cause : 0;
			const int explicit_range = cause == 3;
			const int selection_start = explicit_range ? 4 : len;
			XUI_TEST_CHECK(xuiTextEditSetWordWrap(edit, wrap) == XUI_OK &&
				xuiTextEditSetMaxLength(edit, limit) == XUI_OK &&
				xuiTextEditSetText(edit, initial) == XUI_OK &&
				xuiTextEditSetSelection(edit, len, selection_start) == XUI_OK &&
				__xuiTextEditTestRender(pContext, target) == XUI_OK &&
				!strcmp(text_edit_cache_text(edit), "abc") && !xuiTextEditCanUndo(edit),
				"render committed text before IME");
			const xui_rect_t caret = xuiTextEditGetCursorRect(edit);
			watch = (text_edit_ime_observer_t){0};
			const int preedit = explicit_range ? __xuiTextEditTestDispatchImeRange(pContext, "pending", 1, 0, 4) :
				__xuiTextEditTestDispatchImePreedit(pContext, "pending");
			XUI_TEST_CHECK(preedit == XUI_OK &&
				__xuiTextEditTestRender(pContext, target) == XUI_OK, "render active preedit");
			XUI_TEST_CHECK(!strcmp(text_edit_cache_text(edit), explicit_range ? "pendingabc" : "abcpending") &&
				watch.preedit == 1, "cache contains active preedit");
			const char* commit = cause < 2 ? "\xC3\xA9" : large_commit;
			const int pending = explicit_range ? __xuiTextEditTestEnqueueImeRange(pContext, commit, 0, 0, 4) :
				xuiInputImeComposition(pContext, commit, -1, 0, 0);
			XUI_TEST_CHECK(pending == XUI_OK, "enqueue IME commit");
			xui_event_t event = {0};
			XUI_TEST_CHECK(xuiPollEvent(pContext, &event) == 1 && event.iType == XUI_EVENT_IME_COMPOSITION &&
				event.pTarget == edit && !event.bCompositionActive, "read the generated commit event");
			if ( cause >= 2 ) {
				XUI_TEST_CHECK(xrtAllocationBudgetCreate(1, &budget), "create edit allocation budget");
				in_budget = xrtAllocationBudgetEnter(budget, &scope);
				XUI_TEST_CHECK(in_budget, "enter edit allocation budget");
			}
			const int status = xuiDispatchEvent(pContext, &event);
			xrtErrorFree(xrtTakeError());
			if ( in_budget ) {
				XUI_TEST_CHECK(xrtAllocationBudgetLeave(&scope), "leave edit allocation budget");
				in_budget = 0;
				xrtAllocationBudgetFree(budget);
				budget = NULL;
			}
			CHECK_IME(status == (cause >= 2 ? XUI_ERROR_OUT_OF_MEMORY : XUI_OK));
			int start = -1, end = -1;
			CHECK_IME(!strcmp(xuiTextEditGetText(edit), initial) && !xuiTextEditCanUndo(edit) &&
				xuiTextEditGetSelection(edit, &start, &end) == XUI_OK && start == selection_start && end == len);
			CHECK_IME(watch.changed == 0 && watch.preedit == 1 && watch.ended == 1);
			XUI_TEST_CHECK(__xuiTextEditTestRender(pContext, target) == XUI_OK, "render after rejected IME");
			const char* painted = text_edit_cache_text(edit);
			printf("wrap=%d cause=%d: status=%d ended=%d painted='%s' caret=%d,%d\n",
				wrap, cause, status, watch.ended, painted, xuiTextEditGetCursorRect(edit).fX,
				xuiTextEditGetCursorRect(edit).fY);
			CHECK_IME(!strcmp(painted, "abc"));
			CHECK_IME(xuiTextEditGetCursorRect(edit).fX == caret.fX &&
				xuiTextEditGetCursorRect(edit).fY == caret.fY);
			if ( cause == 0 )
				XUI_TEST_CHECK(__xuiTextEditTestDispatchKey(pContext, XUI_KEY_BACKSPACE, 0) == XUI_OK &&
					xuiInputKeyUp(pContext, XUI_KEY_BACKSPACE, 0) == XUI_OK &&
					xuiDispatchPendingEvents(pContext) == XUI_OK, "make room for the next input");
			const char* typed = explicit_range ? "top\nZ" : cause == 0 ? "top\nabZ" : "top\nabcZ";
			CHECK_IME(__xuiTextEditTestDispatchText(pContext, 'Z') == XUI_OK &&
				!strcmp(xuiTextEditGetText(edit), typed) &&
				xuiTextEditCanUndo(edit) && watch.ended == 1);
			if ( cause >= 2 ) {
				CHECK_IME(__xuiTextEditTestDispatchImePreedit(pContext, "retry") == XUI_OK &&
					__xuiTextEditTestDispatchIme(pContext, large_commit) == XUI_OK &&
					!strncmp(xuiTextEditGetText(edit), typed, strlen(typed)) &&
					!strcmp(xuiTextEditGetText(edit) + strlen(typed), large_commit) && watch.ended == 2);
			}
		}
	}
#undef CHECK_IME
cleanup:
	if ( in_budget ) (void)xrtAllocationBudgetLeave(&scope);
	if ( budget ) xrtAllocationBudgetFree(budget);
	if ( target ) proxy.tProxy.surfaceDestroy(&proxy.tProxy, target);
	if ( pContext ) xuiDestroy(pContext);
	if ( font ) proxy.tProxy.fontDestroy(&proxy.tProxy, font);
	printf("TextEdit rejected IME commit: %d/%d checks passed; setup=%s\n",
		checks - fails, checks, iFailed ? "failed" : "ok");
	return iFailed ? 2 : fails ? 1 : 0;
}

static int __xuiTextEditCheckHiddenScroll(void)
{
	xui_test_proxy_state_t proxy;
	xui_context ui=NULL;
	xui_widget root=NULL,host=NULL,editor=NULL;
	xui_font font=NULL;
	float x=0,y=0;
	int start=0,end=0,iFailed=0;
	const xui_text_edit_desc_t desc={.iSize=sizeof(desc),
		.sText="012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789\n"
			"line 2\nline 3\nline 4\nline 5\nline 6\nline 7\nline 8\nline 9\nline 10\n"
			"line 11\nline 12\nline 13\nline 14\nline 15\nline 16\nline 17\n"};
	xuiTestProxyInit(&proxy);
	XUI_TEST_CHECK(xuiCreate(&ui)==XUI_OK && xuiSetProxy(ui,&proxy.tProxy)==XUI_OK &&
		proxy.tProxy.fontLoadFile(&proxy.tProxy,&font,"textedit.ttf",14.0f,0)==XUI_OK &&
		xuiSetDefaultFont(ui,font)==XUI_OK && xuiInputViewport(ui,900,600)==XUI_OK &&
		xuiWidgetCreate(ui,&root)==XUI_OK && xuiSetRootWidget(ui,root)==XUI_OK &&
		xuiWidgetCreate(ui,&host)==XUI_OK && xuiWidgetAddChild(root,host)==XUI_OK &&
		xuiWidgetSetRect(host,(xui_rect_t){0,0,890,590})==XUI_OK &&
		xuiTextEditCreate(ui,&editor,&desc)==XUI_OK && xuiWidgetAddChild(host,editor)==XUI_OK &&
		xuiWidgetSetSizeMode(editor,XUI_SIZE_FIXED,XUI_SIZE_FIXED)==XUI_OK &&
		xuiWidgetSetRect(editor,(xui_rect_t){0,0,850,430})==XUI_OK &&
		xuiWidgetSetPreferredSize(editor,(xui_vec2_t){850,430})==XUI_OK &&
		xuiLayout(ui)==XUI_OK && xuiTextEditSetSelection(editor,1,6)==XUI_OK,"hidden TextEdit fixture");
	XUI_TEST_CHECK(xuiWidgetSetVisible(host,0)==XUI_OK &&
		xuiTextEditSetScroll(editor,45,75)==XUI_OK && xuiTextEditSetScroll(editor,NAN,0)==XUI_ERROR_INVALID_ARGUMENT &&
		xuiWidgetSetPreferredSize(editor,(xui_vec2_t){220,104})==XUI_OK &&
		xuiWidgetSetRect(editor,(xui_rect_t){0,0,220,104})==XUI_OK &&
		xuiWidgetSetVisible(host,1)==XUI_OK && xuiLayout(ui)==XUI_OK &&
		xuiTextEditGetScroll(editor,&x,&y)==XUI_OK && xuiTextEditGetSelection(editor,&start,&end)==XUI_OK,
		"resize the hidden editor and reveal it");
	printf("TextEdit first reveal: viewport %dx%d offset %.0f/%.0f selection %d/%d\n",
		xuiWidgetGetRect(editor).fW,xuiWidgetGetRect(editor).fH,x,y,start,end);
	XUI_TEST_CHECK(xuiWidgetGetRect(editor).fW==220 && xuiWidgetGetRect(editor).fH==104 &&
		x==45 && y==75 && start==1 && end==6,"first reveal restores both offsets and keeps the selection");
	XUI_TEST_CHECK(xuiWidgetSetVisible(host,0)==XUI_OK &&
		xuiTextEditSetScroll(editor,50,80)==XUI_OK && xuiTextEditSetScroll(editor,0,0)==XUI_OK &&
		xuiWidgetSetVisible(host,1)==XUI_OK && xuiLayout(ui)==XUI_OK &&
		xuiTextEditGetScroll(editor,&x,&y)==XUI_OK && x==0 && y==0,"explicit zero replaces a pending offset");
cleanup:
	if ( ui ) xuiDestroy(ui);
	if ( font ) proxy.tProxy.fontDestroy(&proxy.tProxy,font);
	return iFailed;
}

int main(int argc, char** argv)
{
	xui_test_proxy_state_t tState;
	xui_text_edit_change_t tChange;
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pTextEdit;
	xui_widget pProbe;
	xui_widget pFindWindow;
	xui_widget pMenu;
	xui_widget pHScrollBar;
	xui_widget pVScrollBar;
	xui_widget pHitWidget;
	xui_surface pTarget;
	xui_surface pTextEditCache;
	xui_font pFont;
	xui_scroll_model_t* pScrollModel;
	xui_text_edit_desc_t tDesc;
	xui_find_options_t tFind;
	const xui_menu_item_t* pItem;
	const char* sNiHao;
	const char* sEmojiText;
	xui_rect_t tTextRect;
	xui_rect_t tWorldRect;
	xui_rect_t tScrollBarRect;
	xui_rect_t tScrollBarWorld;
	xui_rect_t tScrollBarThumb;
	xui_rect_t tIncrementalCursor;
	xui_rect_t tRebuiltCursor;
	xui_vec2_t tNatural;
	xui_vec2_t tMeasured;
	char sLongPaste[12001];
	float fScrollX;
	float fScrollY;
	float fScrollBeforeX;
	float fScrollBeforeY;
	float fBorderWidth;
	float fLineGap;
	uint32_t iLineTextColor;
	uint32_t iLineBackgroundColor;
	uint32_t iLineBorderColor;
	uint32_t iFindResultColor;
	uint32_t iFindActiveColor;
	int iStart;
	int iEnd;
	int iWrapInitialLines;
	int iWrapIncrementalLines;
	int iWrapRebuiltLines;
	int iReplaceCount;
	int iFailed;
	int iRet;
	int i;

	if ( argc == 2 && !strcmp(argv[1], "--rejected-ime") ) return test_rejected_ime_commit();
	if ( argc == 2 && !strcmp(argv[1], "--hidden-scroll") ) return __xuiTextEditCheckHiddenScroll();
	if ( argc != 1 ) return 2;
	if ( __xuiTextEditCheckHiddenScroll() ) return 1;

	pContext = NULL;
	pRoot = NULL;
	pTextEdit = NULL;
	pProbe = NULL;
	pFindWindow = NULL;
	pMenu = NULL;
	pHScrollBar = NULL;
	pVScrollBar = NULL;
	pHitWidget = NULL;
	pTarget = NULL;
	pTextEditCache = NULL;
	pFont = NULL;
	pScrollModel = NULL;
	iReplaceCount = 0;
	iFailed = 0;
	fScrollBeforeY = 0.0f;
	sNiHao = "\xE4\xBD\xA0\xE5\xA5\xBD";
	sEmojiText = "A"
		"\xF0\x9F\x91\xA8\xE2\x80\x8D"
		"\xF0\x9F\x91\xA9\xE2\x80\x8D"
		"\xF0\x9F\x91\xA7\xE2\x80\x8D"
		"\xF0\x9F\x91\xA6"
		"B";
	memset(&tChange, 0, sizeof(tChange));
	xuiTestProxyInit(&tState);

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && pContext != NULL, "context create");
	iRet = xuiSetProxy(pContext, &tState.tProxy);
	XUI_TEST_CHECK(iRet == XUI_OK, "proxy set");
	iRet = tState.tProxy.fontLoadFile(&tState.tProxy, &pFont, "test.ttf", 14.0f, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && pFont != NULL, "font create");
	iRet = xuiSetDefaultFont(pContext, pFont);
	XUI_TEST_CHECK(iRet == XUI_OK, "default font");
	iRet = xuiInputViewport(pContext, 520.0f, 320.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.fLineGap = NAN;
	pProbe = (xui_widget)pContext;
	iRet = xuiTextEditCreate(pContext, &pProbe, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pProbe == NULL,
		"invalid descriptor clears output");
	tDesc.fLineGap = 0.0f;
	pProbe = (xui_widget)pContext;
	iRet = xuiTextEditCreate(NULL, &pProbe, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pProbe == NULL,
		"invalid context clears output");

	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK && pRoot != NULL, "root create");
	xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 520.0f, 320.0f});
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "set root");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sText = "one\ntwo";
	tDesc.sPlaceholder = "请输入多行文本";
	tDesc.pFont = pFont;
	tDesc.iMaxLength = 128;
	tDesc.bWordWrap = 1;
	tDesc.bLineNumbers = 1;
	tDesc.fLineNumberWidth = 44.0f;
	iRet = xuiTextEditCreate(pContext, &pTextEdit, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pTextEdit != NULL, "textedit create");
	iRet = xuiWidgetMeasure(pTextEdit,
		(xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tNatural);
	XUI_TEST_CHECK(iRet == XUI_OK && tNatural.fX > 140.0f && tNatural.fY > 60.0f,
		"textedit intrinsic viewport exceeds finite constraint");
	iRet = xuiWidgetMeasure(pTextEdit, (xui_vec2_t){140.0f, 60.0f}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 140.0f && tMeasured.fY == 60.0f,
		"textedit finite measure constraint");
	iRet = xuiWidgetMeasure(pTextEdit,
		(xui_vec2_t){140.0f, XUI_LAYOUT_UNBOUNDED}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 140.0f &&
		tMeasured.fY == tNatural.fY, "textedit single-axis measure constraint");
	xuiWidgetSetRect(pTextEdit, (xui_rect_t){24.0f, 24.0f, 320.0f, 150.0f});
	iRet = xuiWidgetAddChild(pRoot, pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "add textedit");
	iRet = xuiTextEditSetChange(pTextEdit, __xuiTextEditTestChanged, &tChange);
	XUI_TEST_CHECK(iRet == XUI_OK, "change callback");

	iRet = xuiTestSurfaceCreate(&tState, &pTarget, 520, 320, XUI_SURFACE_USAGE_TARGET);
	XUI_TEST_CHECK(iRet == XUI_OK && pTarget != NULL, "target create");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout");
	iRet = xuiUpdate(pContext, 0.016f);
	XUI_TEST_CHECK(iRet == XUI_OK, "update");
	iRet = __xuiTextEditTestRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "render");

	XUI_TEST_CHECK(strcmp(xuiTextEditGetText(pTextEdit), "one\ntwo") == 0, "initial text");
	XUI_TEST_CHECK(strcmp(xuiTextEditGetPlaceholder(pTextEdit), "请输入多行文本") == 0, "placeholder");
	XUI_TEST_CHECK(xuiTextEditGetMaxLength(pTextEdit) == 128, "max length");
	XUI_TEST_CHECK(xuiTextEditGetLineCount(pTextEdit) >= 2, "line count");
	XUI_TEST_CHECK(xuiTextEditGetWordWrap(pTextEdit) == 1, "word wrap");
	XUI_TEST_CHECK(xuiTextEditGetLineNumbers(pTextEdit) == 1, "line numbers enabled");
	XUI_TEST_CHECK(xuiTextEditGetLineNumberWidth(pTextEdit) == 44.0f, "line number width");
	iRet = xuiTextEditSetLineNumberColors(pTextEdit, 0u, 0u, 0u);
	if ( iRet == XUI_OK ) iRet = xuiTextEditGetLineNumberColors(pTextEdit,
		&iLineTextColor, &iLineBackgroundColor, &iLineBorderColor);
	XUI_TEST_CHECK(iRet == XUI_OK && iLineTextColor == 0u &&
		iLineBackgroundColor == 0u && iLineBorderColor == 0u,
		"line number colors accept transparent values");
	iRet = xuiTextEditSetLineNumbers(pTextEdit, 0, NAN);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && xuiTextEditGetLineNumbers(pTextEdit) == 1 &&
		xuiTextEditGetLineNumberWidth(pTextEdit) == 44.0f, "line number NaN preserves state");
	iRet = xuiTextEditSetLineNumbers(pTextEdit, 0, INFINITY);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && xuiTextEditGetLineNumbers(pTextEdit) == 1 &&
		xuiTextEditGetLineNumberWidth(pTextEdit) == 44.0f, "line number infinity preserves state");
	iRet = xuiTextEditGetVisualMetrics(pTextEdit, &fBorderWidth, &fLineGap);
	XUI_TEST_CHECK(iRet == XUI_OK, "get visual metrics");
	iRet = xuiTextEditSetVisualMetrics(pTextEdit, NAN, fLineGap);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "visual border NaN rejected");
	iRet = xuiTextEditSetVisualMetrics(pTextEdit, fBorderWidth, INFINITY);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "visual line gap infinity rejected");
	XUI_TEST_CHECK(xuiTextEditGetVisualMetrics(pTextEdit, &fScrollX, &fScrollY) == XUI_OK &&
		fScrollX == fBorderWidth && fScrollY == fLineGap, "invalid visual metrics preserve state");
	iRet = xuiTextEditSetFont(pTextEdit, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTextEditGetFont(pTextEdit) == pFont,
		"null font restores default font");
	tTextRect = xuiTextEditGetTextRect(pTextEdit);
	XUI_TEST_CHECK(tTextRect.fX >= 50.0f, "line number gutter shifts text rect");
	tWorldRect = xuiWidgetGetWorldRect(pTextEdit);
	XUI_TEST_CHECK(xuiQueryCursor(pContext,
		(int)(tWorldRect.fX + tTextRect.fX - 22.0f), (int)(tWorldRect.fY + tTextRect.fY + 8.0f)) == XUI_CURSOR_ARROW,
		"textedit line number gutter uses arrow cursor");
	XUI_TEST_CHECK(xuiQueryCursor(pContext,
		(int)(tWorldRect.fX + tTextRect.fX + 8.0f), (int)(tWorldRect.fY + tTextRect.fY + 8.0f)) == XUI_CURSOR_IBEAM,
		"textedit text area uses ibeam cursor");
	iRet = xuiWidgetSetEnabled(pRoot, 0);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		(xuiTextEditGetState(pTextEdit) & XUI_WIDGET_STATE_DISABLED) != 0u,
		"textedit inherits disabled state from parent");
	XUI_TEST_CHECK(xuiQueryCursor(pContext,
		(int)(tWorldRect.fX + tTextRect.fX + 8.0f), (int)(tWorldRect.fY + tTextRect.fY + 8.0f)) != XUI_CURSOR_IBEAM,
		"effectively disabled textedit does not expose ibeam cursor");
	iRet = xuiWidgetSetEnabled(pRoot, 1);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		(xuiTextEditGetState(pTextEdit) & XUI_WIDGET_STATE_DISABLED) == 0u,
		"textedit restores enabled state with parent");
	iRet = xuiTextEditSetText(pTextEdit, "one\ntwo\nthree");
	XUI_TEST_CHECK(iRet == XUI_OK, "line gutter selection text");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "line gutter selection layout");
	tTextRect = xuiTextEditGetTextRect(pTextEdit);
	iRet = __xuiTextEditTestDrag(pContext,
		tWorldRect.fX + tTextRect.fX - 22.0f, tWorldRect.fY + tTextRect.fY + 8.0f,
		tWorldRect.fX + tTextRect.fX - 22.0f, tWorldRect.fY + tTextRect.fY + 24.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "textedit gutter drag");
	iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == 0 && iEnd == 8,
		"textedit gutter drag selects complete lines");
	iRet = xuiTextEditSetSelection(pTextEdit, 0, 0);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerDownEx(pContext, 1101u,
		XUI_POINTER_TYPE_TOUCH,
		(int)(tWorldRect.fX + tTextRect.fX - 22.0f),
		(int)(tWorldRect.fY + tTextRect.fY + 8.0f),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == 0 && iEnd == 4 &&
		xuiGetPointerCaptureEx(pContext, 1101u, XUI_POINTER_TYPE_TOUCH) == pTextEdit,
		"textedit owner touch captures gutter line selection");
	iRet = xuiInputPointerDownEx(pContext, 1102u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorldRect.fX + tTextRect.fX - 22.0f),
		(int)(tWorldRect.fY + tTextRect.fY + 40.0f),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerMoveEx(pContext, 1102u,
		XUI_POINTER_TYPE_TOUCH,
		(int)(tWorldRect.fX + tTextRect.fX - 22.0f),
		(int)(tWorldRect.fY + tTextRect.fY + 40.0f),
		XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUpEx(pContext, 1102u,
		XUI_POINTER_TYPE_TOUCH,
		(int)(tWorldRect.fX + tTextRect.fX - 22.0f),
		(int)(tWorldRect.fY + tTextRect.fY + 40.0f),
		XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == 0 && iEnd == 4 &&
		xuiGetPointerCaptureEx(pContext, 1101u, XUI_POINTER_TYPE_TOUCH) == pTextEdit &&
		xuiGetPointerCaptureEx(pContext, 1102u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"unrelated touch cannot change gutter selection or end owner capture");
	iRet = xuiInputPointerMoveEx(pContext, 1101u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorldRect.fX + tTextRect.fX - 22.0f),
		(int)(tWorldRect.fY + tTextRect.fY + 24.0f),
		XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == 0 && iEnd == 8,
		"textedit owner touch extends gutter line selection");
	iRet = xuiInputPointerUpEx(pContext, 1101u, XUI_POINTER_TYPE_TOUCH,
		(int)(tWorldRect.fX + tTextRect.fX - 22.0f),
		(int)(tWorldRect.fY + tTextRect.fY + 24.0f),
		XUI_POINTER_BUTTON_LEFT, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 1101u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"textedit owner touch releases gutter line selection capture");
	iRet = xuiTextEditSetText(pTextEdit, "one\ntwo");
	if ( iRet == XUI_OK ) iRet = xuiTextEditSetSelection(pTextEdit, 7, 7);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore initial text after gutter selection");

	iRet = xuiSetFocusWidget(pContext, pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetFocusWidget(pContext) == pTextEdit, "focus textedit");
	iRet = __xuiTextEditTestDispatchText(pContext, '!');
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "one\ntwo!") == 0, "type exclaim");
	iRet = __xuiTextEditTestDispatchKey(pContext, XUI_KEY_ENTER, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "one\ntwo!\n") == 0, "enter newline");
	iRet = __xuiTextEditTestDispatchText(pContext, 'A');
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "one\ntwo!\nA") == 0, "type after newline");
	XUI_TEST_CHECK(tChange.iCount >= 3 && strcmp(tChange.sText, "one\ntwo!\nA") == 0, "change callback text");
	iRet = __xuiTextEditTestDispatchKey(pContext, 'A', XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTextEditHasSelection(pTextEdit), "ctrl a select all");
	iRet = __xuiTextEditTestDispatchText(pContext, 'a');
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "one\ntwo!\nA") == 0, "ctrl text suppressed");
	iRet = xuiInputSetModifiers(pContext, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK, "clear modifiers after ctrl text");

	iRet = xuiTextEditSetText(pTextEdit, "ab cd");
	XUI_TEST_CHECK(iRet == XUI_OK, "set word text");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "word layout");
	iRet = xuiUpdate(pContext, 0.016f);
	XUI_TEST_CHECK(iRet == XUI_OK, "word update");
	iRet = __xuiTextEditTestRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "word render");
	tWorldRect = xuiWidgetGetWorldRect(pTextEdit);
	tTextRect = xuiTextEditGetTextRect(pTextEdit);
	iRet = __xuiTextEditTestDoubleClick(pContext, tWorldRect.fX + tTextRect.fX + 25.0f, tWorldRect.fY + tTextRect.fY + tTextRect.fH * 0.25f);
	XUI_TEST_CHECK(iRet == XUI_OK, "double click word");
	iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == 3 && iEnd == 5, "double click selects word");
	iRet = xuiTextEditSetSelection(pTextEdit, 5, 5);
	XUI_TEST_CHECK(iRet == XUI_OK, "cursor after double click");
	iRet = __xuiTextEditTestDispatchKey(pContext, XUI_KEY_LEFT, XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK, "ctrl left");
	iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == 3 && iEnd == 3, "ctrl left word cursor");
	iRet = __xuiTextEditTestDispatchKey(pContext, XUI_KEY_RIGHT, XUI_MOD_CTRL | XUI_MOD_SHIFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "shift ctrl right");
	iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == 3 && iEnd == 5, "shift ctrl right selection");
	iRet = __xuiTextEditTestDispatchKey(pContext, XUI_TEST_KEY_DELETE, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "ab ") == 0, "delete selection by key");
	iRet = xuiTextEditSetText(pTextEdit, "ab cd");
	XUI_TEST_CHECK(iRet == XUI_OK, "reset word text for backspace");
	iRet = __xuiTextEditTestDispatchKey(pContext, XUI_TEST_KEY_BACKSPACE, XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "ab ") == 0, "ctrl backspace word delete");
	iRet = xuiTextEditSetText(pTextEdit, "ab cd");
	XUI_TEST_CHECK(iRet == XUI_OK, "reset word text for delete");
	iRet = xuiTextEditSetSelection(pTextEdit, 0, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "cursor to beginning");
	iRet = __xuiTextEditTestDispatchKey(pContext, XUI_TEST_KEY_DELETE, XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "cd") == 0, "ctrl delete word delete");

	xuiWidgetSetRect(pTextEdit, (xui_rect_t){24.0f, 24.0f, 48.0f, 150.0f});
	iRet = xuiTextEditSetLineNumbers(pTextEdit, 0, 44.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "wrapped reflow hide line numbers");
	iRet = xuiTextEditSetWordWrap(pTextEdit, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "wrapped reflow enable wrap");
	iRet = xuiTextEditSetText(pTextEdit, "tail");
	XUI_TEST_CHECK(iRet == XUI_OK, "wrapped reflow set text");
	iRet = xuiTextEditSetSelection(pTextEdit, 0, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "wrapped reflow cursor");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "wrapped reflow layout");
	iRet = xuiUpdate(pContext, 0.016f);
	XUI_TEST_CHECK(iRet == XUI_OK, "wrapped reflow update");
	iRet = __xuiTextEditTestRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "wrapped reflow render");
	iWrapInitialLines = xuiTextEditGetLineCount(pTextEdit);
	iRet = xuiTestProxySetClipboardText(&tState,
		"aa aa aa aa aa aa aa aa aa aa aa aa aa aa aa aa aa aa aa aa ");
	XUI_TEST_CHECK(iRet == XUI_OK, "wrapped reflow clipboard text");
	iRet = xuiTextEditPaste(pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "wrapped reflow incremental paste");
	iWrapIncrementalLines = xuiTextEditGetLineCount(pTextEdit);
	XUI_TEST_CHECK(iWrapIncrementalLines > iWrapInitialLines,
		"wrapped reflow changes visual line count incrementally");
	iRet = __xuiTextEditTestRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "wrapped reflow incremental render");
	tIncrementalCursor = xuiTextEditGetCursorRect(pTextEdit);
	iRet = xuiTextEditSetWordWrap(pTextEdit, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "wrapped reflow disable wrap for rebuild");
	iRet = xuiTextEditSetWordWrap(pTextEdit, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "wrapped reflow restore wrap for rebuild");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "wrapped reflow rebuild layout");
	iRet = xuiUpdate(pContext, 0.016f);
	XUI_TEST_CHECK(iRet == XUI_OK, "wrapped reflow rebuild update");
	iRet = __xuiTextEditTestRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "wrapped reflow rebuild render");
	iWrapRebuiltLines = xuiTextEditGetLineCount(pTextEdit);
	tRebuiltCursor = xuiTextEditGetCursorRect(pTextEdit);
	XUI_TEST_CHECK(iWrapIncrementalLines == iWrapRebuiltLines,
		"wrapped incremental line count matches full rebuild");
	XUI_TEST_CHECK(tIncrementalCursor.fX == tRebuiltCursor.fX &&
		tIncrementalCursor.fY == tRebuiltCursor.fY &&
		tIncrementalCursor.fH == tRebuiltCursor.fH,
		"wrapped incremental cursor matches full rebuild");
	iWrapInitialLines = iWrapRebuiltLines;
	iRet = xuiTextEditSetSelection(pTextEdit, 0, 30);
	XUI_TEST_CHECK(iRet == XUI_OK, "wrapped reflow delete selection");
	iRet = xuiTextEditDeleteSelection(pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "wrapped reflow incremental delete");
	iWrapIncrementalLines = xuiTextEditGetLineCount(pTextEdit);
	XUI_TEST_CHECK(iWrapIncrementalLines < iWrapInitialLines,
		"wrapped reflow delete reduces visual lines incrementally");
	tIncrementalCursor = xuiTextEditGetCursorRect(pTextEdit);
	iRet = xuiTextEditSetWordWrap(pTextEdit, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "wrapped delete disable wrap for rebuild");
	iRet = xuiTextEditSetWordWrap(pTextEdit, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "wrapped delete restore wrap for rebuild");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "wrapped delete rebuild layout");
	iRet = xuiUpdate(pContext, 0.016f);
	XUI_TEST_CHECK(iRet == XUI_OK, "wrapped delete rebuild update");
	iRet = __xuiTextEditTestRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "wrapped delete rebuild render");
	iWrapRebuiltLines = xuiTextEditGetLineCount(pTextEdit);
	tRebuiltCursor = xuiTextEditGetCursorRect(pTextEdit);
	XUI_TEST_CHECK(iWrapIncrementalLines == iWrapRebuiltLines,
		"wrapped delete line count matches full rebuild");
	XUI_TEST_CHECK(tIncrementalCursor.fX == tRebuiltCursor.fX &&
		tIncrementalCursor.fY == tRebuiltCursor.fY &&
		tIncrementalCursor.fH == tRebuiltCursor.fH,
		"wrapped delete cursor matches full rebuild");
	xuiWidgetSetRect(pTextEdit, (xui_rect_t){24.0f, 24.0f, 320.0f, 150.0f});
	iRet = xuiTextEditSetLineNumbers(pTextEdit, 1, 44.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "wrapped reflow restore line numbers");

	iRet = xuiTextEditSetText(pTextEdit, "ab \xE4\xBD\xA0\xE5\xA5\xBD cd");
	XUI_TEST_CHECK(iRet == XUI_OK, "set Unicode word text");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "Unicode word layout");
	iRet = __xuiTextEditTestRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "Unicode word render");
	tWorldRect = xuiWidgetGetWorldRect(pTextEdit);
	tTextRect = xuiTextEditGetTextRect(pTextEdit);
	iRet = __xuiTextEditTestDoubleClick(pContext, tWorldRect.fX + tTextRect.fX + 32.0f,
		tWorldRect.fY + tTextRect.fY + tTextRect.fH * 0.25f);
	XUI_TEST_CHECK(iRet == XUI_OK, "double click Unicode word");
	iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == 6 && iEnd == 9,
		"double click selects one natural Han word");
	iRet = xuiTextEditSetSelection(pTextEdit, 0, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "Unicode word cursor start");
	iRet = __xuiTextEditTestDispatchKey(pContext, XUI_KEY_RIGHT, XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK, "Unicode ctrl right");
	iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == 3 && iEnd == 3,
		"Unicode ctrl right enters first Han word");
	iRet = xuiTextEditSetText(pTextEdit, sEmojiText);
	XUI_TEST_CHECK(iRet == XUI_OK, "set emoji text");
	iRet = xuiTextEditSetSelection(pTextEdit, 8, 8);
	XUI_TEST_CHECK(iRet == XUI_OK, "set textedit cursor inside emoji");
	iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == 1 && iEnd == 1, "textedit emoji cursor clamps to cluster start");
	iRet = __xuiTextEditTestDispatchKey(pContext, XUI_KEY_RIGHT, XUI_MOD_SHIFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "textedit select emoji with right");
	iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == 1 && iEnd == 26, "textedit right selects complete emoji");
	iRet = __xuiTextEditTestDispatchKey(pContext, XUI_TEST_KEY_DELETE, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "AB") == 0, "textedit delete removes complete emoji");
	iRet = xuiTextEditSetText(pTextEdit, sEmojiText);
	XUI_TEST_CHECK(iRet == XUI_OK, "reset textedit emoji text");
	iRet = xuiTextEditSetMaxLength(pTextEdit, 2);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "A") == 0,
		"max length truncates at UTF-8 grapheme boundary");
	iRet = xuiTextEditSetMaxLength(pTextEdit, 128);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore max length after UTF-8 truncation");
	iRet = xuiTextEditSetText(pTextEdit, sEmojiText);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore textedit emoji after max length test");
	iRet = xuiTextEditSetSelection(pTextEdit, 26, 26);
	XUI_TEST_CHECK(iRet == XUI_OK, "textedit cursor after emoji");
	iRet = __xuiTextEditTestDispatchKey(pContext, XUI_TEST_KEY_BACKSPACE, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "AB") == 0, "textedit backspace removes complete emoji");
	iRet = xuiTextEditSetText(pTextEdit, "");
	XUI_TEST_CHECK(iRet == XUI_OK, "clear textedit before astral emoji input");
	iRet = __xuiTextEditTestDispatchText(pContext, 0x1F600u);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		strcmp(xuiTextEditGetText(pTextEdit), "\xF0\x9F\x98\x80") == 0,
		"textedit text event inserts astral emoji");
	iRet = __xuiTextEditTestDispatchKey(pContext, XUI_TEST_KEY_BACKSPACE, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTextEditGetText(pTextEdit)[0] == '\0',
		"textedit backspace deletes astral emoji");
	iRet = xuiTextEditSetText(pTextEdit, "abcd");
	XUI_TEST_CHECK(iRet == XUI_OK, "set drag move text");
	iRet = xuiTextEditSetSelection(pTextEdit, 1, 3);
	XUI_TEST_CHECK(iRet == XUI_OK, "select drag move range");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "drag move layout");
	iRet = xuiUpdate(pContext, 0.016f);
	XUI_TEST_CHECK(iRet == XUI_OK, "drag move update");
	tWorldRect = xuiWidgetGetWorldRect(pTextEdit);
	tTextRect = xuiTextEditGetTextRect(pTextEdit);
	iRet = __xuiTextEditTestDrag(pContext,
		tWorldRect.fX + tTextRect.fX + 12.0f,
		tWorldRect.fY + tTextRect.fY + 10.0f,
		tWorldRect.fX + tTextRect.fX + 60.0f,
		tWorldRect.fY + tTextRect.fY + 10.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "adbc") == 0, "selection drag moves text");
	iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == 2 && iEnd == 4, "selection follows moved text");
	iRet = xuiTextEditSetText(pTextEdit, "one\ntwo!\nA");
	XUI_TEST_CHECK(iRet == XUI_OK, "restore edit text");

	iRet = xuiTextEditSelectAll(pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTextEditHasSelection(pTextEdit), "select all");
	iRet = xuiTextEditCopy(pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTestProxyGetClipboardText(&tState), "one\ntwo!\nA") == 0, "copy");
	iRet = xuiTextEditCut(pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "") == 0, "cut");
	XUI_TEST_CHECK(xuiTextEditCanUndo(pTextEdit), "can undo cut");
	iRet = xuiTextEditUndo(pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "one\ntwo!\nA") == 0, "undo cut");
	XUI_TEST_CHECK(xuiTextEditCanRedo(pTextEdit), "can redo cut");
	iRet = xuiTextEditRedo(pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "") == 0, "redo cut");
	for ( i = 0; i < 80 && iRet == XUI_OK; i++ ) {
		iRet = __xuiTextEditTestDispatchText(pContext, 'a');
	}
	XUI_TEST_CHECK(iRet == XUI_OK && strlen(xuiTextEditGetText(pTextEdit)) == 80u,
		"coalesced typing grows history buffer");
	iRet = xuiTextEditUndo(pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTextEditGetText(pTextEdit)[0] == '\0',
		"coalesced typing remains one undo group");
	iRet = xuiTextEditRedo(pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK && strlen(xuiTextEditGetText(pTextEdit)) == 80u,
		"coalesced typing redo restores full group");
	iRet = xuiTextEditSetText(pTextEdit, "");
	XUI_TEST_CHECK(iRet == XUI_OK, "clear coalesced typing text");
	iRet = __xuiTextEditTestDispatchImePreedit(pContext, "nihao");
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "") == 0, "IME preedit does not commit text");
	iRet = __xuiTextEditTestRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "") == 0, "IME preedit render keeps document unchanged");
	iRet = __xuiTextEditTestDispatchImePreedit(pContext, "nihao\ncandidate");
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "") == 0, "IME multiline preedit does not commit text");
	iRet = __xuiTextEditTestRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "") == 0, "IME multiline preedit renders as virtual text");
	iRet = __xuiTextEditTestDispatchIme(pContext, sNiHao);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), sNiHao) == 0, "IME committed text");
	iRet = xuiTextEditSetText(pTextEdit, "seed");
	if ( iRet == XUI_OK ) iRet = __xuiTextEditTestDispatchImePreedit(pContext, "pending");
	if ( iRet == XUI_OK ) iRet = xuiTextEditSetText(pTextEdit, "A");
	if ( iRet == XUI_OK ) iRet = __xuiTextEditTestDispatchText(pContext, 'B');
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "AB") == 0,
		"programmatic text replacement cancels stale IME composition");
	iRet = xuiTextEditSetText(pTextEdit, "prefix");
	if ( iRet == XUI_OK ) iRet = xuiTextEditSetText(pTextEdit, xuiTextEditGetText(pTextEdit) + 2);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "efix") == 0,
		"programmatic text replacement accepts an aliased source");
	iRet = xuiTextEditSetText(pTextEdit, "");
	XUI_TEST_CHECK(iRet == XUI_OK, "clear IME text");
	iRet = xuiTextEditSetText(pTextEdit, "12345");
	XUI_TEST_CHECK(iRet == XUI_OK, "IME replacement seed text");
	iRet = xuiTextEditSetSelection(pTextEdit, 1, 4);
	XUI_TEST_CHECK(iRet == XUI_OK, "IME replacement selection");
	iRet = __xuiTextEditTestDispatchImePreedit(pContext, "replace");
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "12345") == 0, "IME replacement preedit leaves document unchanged");
	iRet = __xuiTextEditTestRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "IME replacement preedit renders");
	iRet = __xuiTextEditTestDispatchIme(pContext, "X");
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "1X5") == 0, "IME commit replaces captured selection");
	iRet = xuiTextEditUndo(pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "12345") == 0, "IME commit is one undo operation");
	iRet = xuiTextEditSetSelection(pTextEdit, 5, 5);
	XUI_TEST_CHECK(iRet == XUI_OK, "explicit IME range starts without matching selection");
	iRet = __xuiTextEditTestDispatchImeRange(pContext, "replace", 1, 1, 4);
	XUI_TEST_CHECK(iRet == XUI_OK, "explicit IME range preedit");
	iRet = xuiTextEditSetSelection(pTextEdit, 0, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "move selection during explicit IME range");
	iRet = __xuiTextEditTestDispatchImeRange(pContext, "X", 0, 1, 4);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "1X5") == 0,
		"explicit IME range replaces original selection");
	iRet = xuiTextEditSetText(pTextEdit, "");
	XUI_TEST_CHECK(iRet == XUI_OK, "clear IME replacement text");

	iRet = xuiTestProxySetClipboardText(&tState, "x\r\ny");
	XUI_TEST_CHECK(iRet == XUI_OK, "set clipboard");
	iRet = xuiTextEditPaste(pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "x\ny") == 0, "paste multiline");
	memset(sLongPaste, 'm', sizeof(sLongPaste) - 1u);
	sLongPaste[4095] = '\r';
	sLongPaste[4096] = '\n';
	sLongPaste[sizeof(sLongPaste) - 1u] = '\0';
	iRet = xuiTextEditSetMaxLength(pTextEdit, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "remove text edit max length before long paste");
	iRet = xuiTestProxySetClipboardText(&tState, sLongPaste);
	XUI_TEST_CHECK(iRet == XUI_OK, "set long multiline clipboard");
	iRet = xuiTextEditSelectAll(pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "select all before long multiline paste");
	iRet = xuiTextEditPaste(pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK && strlen(xuiTextEditGetText(pTextEdit)) == sizeof(sLongPaste) - 2u &&
		xuiTextEditGetText(pTextEdit)[4095] == '\n' && xuiTextEditGetText(pTextEdit)[4096] == 'm',
		"paste long multiline text and normalize CRLF");
	iRet = xuiTextEditSetMaxLength(pTextEdit, 128);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore text edit max length after long paste");
	iRet = xuiTextEditSetText(pTextEdit, "line01\nline02\nline03\nline04\nline05\nline06\nline07\nline08\nline09\nline10\nline11\nline12");
	XUI_TEST_CHECK(iRet == XUI_OK, "set scroll text");
	iRet = xuiTextEditSetScroll(pTextEdit, 0.0f, 80.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set scroll");
	iRet = xuiTextEditGetScroll(pTextEdit, &fScrollX, &fScrollY);
	XUI_TEST_CHECK(iRet == XUI_OK && fScrollY > 0.0f, "get scroll");
	pScrollModel = xuiTextEditGetScrollModel(pTextEdit);
	XUI_TEST_CHECK(pScrollModel != NULL, "textedit scroll model");
	iRet = xuiScrollModelGetOffset(pScrollModel, &fScrollX, &fScrollY);
	XUI_TEST_CHECK(iRet == XUI_OK && fScrollY > 0.0f, "textedit scroll model offset");
	xui_scroll_model_t tScrollSnapshot;
	iRet = xuiTextEditGetScrollSnapshot(pTextEdit, &tScrollSnapshot);
	XUI_TEST_CHECK(iRet == XUI_OK && tScrollSnapshot.fScrollY == fScrollY &&
		tScrollSnapshot.tViewportRect.fH > 0.0f, "textedit scroll snapshot matches the arranged model");
	pHScrollBar = xuiTextEditGetHScrollBarWidget(pTextEdit);
	pVScrollBar = xuiTextEditGetVScrollBarWidget(pTextEdit);
	XUI_TEST_CHECK(pHScrollBar != NULL && pVScrollBar != NULL, "textedit internal scrollbars");
	XUI_TEST_CHECK(xuiWidgetGetParent(pHScrollBar) == pTextEdit && xuiWidgetGetParent(pVScrollBar) == pTextEdit, "textedit scrollbar parent");
	XUI_TEST_CHECK(!xuiWidgetGetVisible(pHScrollBar) && xuiWidgetGetVisible(pVScrollBar), "textedit vertical scrollbar visible");
	XUI_TEST_CHECK(xuiScrollBarGetValue(pVScrollBar) == fScrollY, "textedit vertical scrollbar value");
	tScrollBarRect = xuiWidgetGetRect(pVScrollBar);
	XUI_TEST_CHECK(tScrollBarRect.fW > 0.0f && tScrollBarRect.fX > 0.0f, "textedit vertical scrollbar rect");
	iRet = xuiTextEditSetText(pTextEdit, "short");
	XUI_TEST_CHECK(iRet == XUI_OK, "set short scroll text");
	iRet = xuiTextEditSetScroll(pTextEdit, 0.0f, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "reset short scroll");
	XUI_TEST_CHECK(tScrollSnapshot.fScrollY == fScrollY, "old textedit snapshot retains its scroll");
	XUI_TEST_CHECK(!xuiWidgetGetVisible(pHScrollBar) && !xuiWidgetGetVisible(pVScrollBar), "textedit scrollbars hidden for short content");
	iRet = xuiTextEditSetWordWrap(pTextEdit, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "disable wrap for horizontal scrollbar");
	iRet = xuiTextEditSetText(pTextEdit, "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz\nline01\nline02\nline03\nline04\nline05\nline06\nline07\nline08\nline09\nline10\nline11\nline12");
	XUI_TEST_CHECK(iRet == XUI_OK, "set both scrollbar text");
	iRet = xuiTextEditSetScroll(pTextEdit, 24.0f, 12.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set both scrollbar scroll");
	iRet = xuiTextEditGetScroll(pTextEdit, &fScrollX, &fScrollY);
	XUI_TEST_CHECK(iRet == XUI_OK && fScrollX == 24.0f && fScrollY > 0.0f, "textedit both scrollbar scroll values");
	fScrollBeforeX = fScrollX;
	fScrollBeforeY = fScrollY;
	iRet = xuiTextEditSetScroll(pTextEdit, NAN, fScrollY);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "textedit scroll NaN rejected");
	iRet = xuiTextEditScrollBy(pTextEdit, 0.0f, INFINITY);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "textedit scroll delta infinity rejected");
	iRet = xuiTextEditGetScroll(pTextEdit, &fScrollX, &fScrollY);
	XUI_TEST_CHECK(iRet == XUI_OK && fScrollX == fScrollBeforeX && fScrollY == fScrollBeforeY,
		"invalid textedit scroll preserves offsets");
	fScrollBeforeY = fScrollY;
	XUI_TEST_CHECK(xuiWidgetGetVisible(pHScrollBar) && xuiWidgetGetVisible(pVScrollBar), "textedit both scrollbars visible");
	XUI_TEST_CHECK(xuiScrollBarGetValue(pHScrollBar) == fScrollX && xuiScrollBarGetValue(pVScrollBar) == fScrollY, "textedit scrollbar values");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "textedit scrollbar layout");
	tWorldRect = xuiWidgetGetWorldRect(pTextEdit);
	tTextRect = xuiTextEditGetTextRect(pTextEdit);
	fScrollBeforeX = fScrollX;
	iRet = __xuiTextEditTestClick(pContext,
		tWorldRect.fX + tTextRect.fX + tTextRect.fW * 0.5f,
		tWorldRect.fY + tTextRect.fY + 8.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "textedit horizontally scrolled click");
	iRet = xuiTextEditGetScroll(pTextEdit, &fScrollX, &fScrollY);
	XUI_TEST_CHECK(iRet == XUI_OK && fScrollX == fScrollBeforeX,
		"textedit pointer down preserves horizontal scroll");
	fScrollBeforeY = fScrollY;
	float fBarMax = 0.0f;
	XUI_TEST_CHECK(xuiScrollBarGetRange(pVScrollBar, NULL, &fBarMax, NULL) == XUI_OK &&
		fScrollBeforeY < fBarMax, "textedit vertical scrollbar has room to drag");
	tScrollBarWorld = xuiWidgetGetWorldRect(pVScrollBar);
	tScrollBarThumb = xuiScrollBarGetThumbRect(pVScrollBar);
	pHitWidget = xuiHitTest(pContext, tScrollBarWorld.fX + tScrollBarThumb.fX + tScrollBarThumb.fW * 0.5f, tScrollBarWorld.fY + tScrollBarThumb.fY + tScrollBarThumb.fH * 0.5f, XUI_WIDGET_HIT_DEFAULT);
	XUI_TEST_CHECK(pHitWidget == pVScrollBar, "textedit vertical scrollbar thumb hit");
	XUI_TEST_CHECK(xuiQueryCursor(pContext,
		(int)(tScrollBarWorld.fX + tScrollBarThumb.fX + tScrollBarThumb.fW * 0.5f),
		(int)(tScrollBarWorld.fY + tScrollBarThumb.fY + tScrollBarThumb.fH * 0.5f)) == XUI_CURSOR_ARROW,
		"textedit scrollbar uses arrow cursor");
	iRet = xuiInputPointerDown(pContext, tScrollBarWorld.fX + tScrollBarThumb.fX + tScrollBarThumb.fW * 0.5f, tScrollBarWorld.fY + tScrollBarThumb.fY + tScrollBarThumb.fH * 0.5f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "textedit vertical scrollbar thumb down input");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pVScrollBar, "textedit vertical scrollbar thumb down");
	xui_rect_t tBarBefore = xuiWidgetGetWorldRect(pVScrollBar);
	iRet = xuiInputPointerMove(pContext, tScrollBarWorld.fX + tScrollBarThumb.fX + tScrollBarThumb.fW * 0.5f, tScrollBarWorld.fY + tScrollBarThumb.fY + tScrollBarThumb.fH * 0.5f + 36.0f, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pVScrollBar,
		"textedit layout preserves vertical thumb capture");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "textedit vertical scrollbar thumb drag");
	xui_rect_t tBarAfter = xuiWidgetGetWorldRect(pVScrollBar);
	XUI_TEST_CHECK(tBarAfter.fX == tBarBefore.fX && tBarAfter.fY == tBarBefore.fY &&
		tBarAfter.fW == tBarBefore.fW && tBarAfter.fH == tBarBefore.fH,
		"textedit vertical scrollbar stays in place after layout");
	iRet = xuiInputPointerUp(pContext, tScrollBarWorld.fX + tScrollBarThumb.fX + tScrollBarThumb.fW * 0.5f, tScrollBarWorld.fY + tScrollBarThumb.fY + tScrollBarThumb.fH * 0.5f + 36.0f, XUI_POINTER_BUTTON_LEFT, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "textedit vertical scrollbar thumb up input");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL, "textedit vertical scrollbar thumb up");
	iRet = xuiTextEditGetScroll(pTextEdit, &fScrollX, &fScrollY);
	XUI_TEST_CHECK(iRet == XUI_OK && fScrollY > fScrollBeforeY && fScrollY == xuiScrollBarGetValue(pVScrollBar) &&
		fScrollX == fScrollBeforeX, "textedit vertical scrollbar updates only vertical scroll");
	iRet = xuiTextEditSetScroll(pTextEdit, -5.0f, -7.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "textedit negative scroll clamps");
	iRet = xuiTextEditGetScroll(pTextEdit, &fScrollX, &fScrollY);
	XUI_TEST_CHECK(iRet == XUI_OK && fScrollX == 0.0f && fScrollY == 0.0f, "textedit scroll clamped");
	iRet = xuiTextEditSetWordWrap(pTextEdit, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore wrap before drag auto scroll");
	iRet = xuiTextEditSetText(pTextEdit,
		"line00\nline01\nline02\nline03\nline04\nline05\nline06\nline07\nline08\nline09\n"
		"line10\nline11\nline12\nline13\nline14\nline15\nline16\nline17\nline18\nline19\n");
	XUI_TEST_CHECK(iRet == XUI_OK, "textedit drag auto scroll text");
	iRet = xuiTextEditSetScroll(pTextEdit, 0.0f, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "textedit drag auto scroll setup");
	iRet = xuiTextEditSetSelection(pTextEdit, 0, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "textedit drag auto scroll clear selection");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "textedit drag auto scroll layout");
	tWorldRect = xuiWidgetGetWorldRect(pTextEdit);
	tTextRect = xuiTextEditGetTextRect(pTextEdit);
	iRet = __xuiTextEditTestDrag(pContext,
		tWorldRect.fX + tTextRect.fX + 8.0f,
		tWorldRect.fY + tTextRect.fY + 8.0f,
		tWorldRect.fX + tTextRect.fX + 8.0f,
		tWorldRect.fY + tTextRect.fY + tTextRect.fH + 80.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "textedit drag auto scroll pointer");
	iRet = xuiTextEditGetScroll(pTextEdit, &fScrollX, &fScrollY);
	XUI_TEST_CHECK(iRet == XUI_OK && fScrollY > 0.0f, "textedit drag auto scroll updates vertical scroll");
	iRet = xuiTextEditSetWordWrap(pTextEdit, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore wrap before find");

	iRet = xuiTextEditSetText(pTextEdit, "alpha beta alpha\nbeta alpha");
	XUI_TEST_CHECK(iRet == XUI_OK, "find text set");
	iRet = xuiTextEditSetSelection(pTextEdit, 0, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "find cursor start");
	memset(&tFind, 0, sizeof(tFind));
	tFind.iSize = sizeof(tFind);
	tFind.sPattern = "alpha";
	tFind.iFlags = XUI_FIND_CASE_SENSITIVE;
	tFind.iSize = 1;
	iRet = xuiTextEditFindNext(pTextEdit, &tFind);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT,
		"undersized find options rejected");
	tFind.iSize = sizeof(tFind);
	iRet = xuiTextEditFindNext(pTextEdit, &tFind);
	XUI_TEST_CHECK(iRet == XUI_OK, "find next first");
	iRet = xuiTextEditGetExtendedColors(pTextEdit, NULL, NULL, NULL, NULL, NULL,
		NULL, NULL, &iFindResultColor, &iFindActiveColor);
	if ( iRet == XUI_OK ) iRet = xuiUpdate(pContext, 0.016f);
	if ( iRet == XUI_OK ) iRet = __xuiTextEditTestRender(pContext, pTarget);
	pTextEditCache = xuiWidgetGetCacheSurface(pTextEdit, xuiWidgetGetStateId(pTextEdit));
	XUI_TEST_CHECK(iRet == XUI_OK && pTextEditCache != NULL &&
		xuiTestSurfaceGetRectFillColorCount(pTextEditCache, iFindActiveColor) > 0,
		"find active highlight rendered");
	iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == 0 && iEnd == 5, "find next selects first");
	iRet = xuiTextEditFindNext(pTextEdit, &tFind);
	XUI_TEST_CHECK(iRet == XUI_OK, "find next second");
	iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == 11 && iEnd == 16, "find next selects second");
	iRet = xuiTextEditFindPrevious(pTextEdit, &tFind);
	XUI_TEST_CHECK(iRet == XUI_OK, "find previous");
	iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == 0 && iEnd == 5, "find previous selects first");

	iRet = xuiTextEditSetSelection(pTextEdit, 11, 27);
	XUI_TEST_CHECK(iRet == XUI_OK, "selection find range");
	tFind.iFlags = XUI_FIND_CASE_SENSITIVE | XUI_FIND_SELECTION;
	iRet = xuiTextEditFindNext(pTextEdit, &tFind);
	XUI_TEST_CHECK(iRet == XUI_OK, "selection find first");
	iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == 11 && iEnd == 16, "selection find selects first");
	iRet = xuiTextEditFindNext(pTextEdit, &tFind);
	XUI_TEST_CHECK(iRet == XUI_OK, "selection find second");
	iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == 22 && iEnd == 27, "selection find stays in range");
	iRet = xuiTextEditClearFind(pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "clear find");

	/* Explicit ranges must win even when the caller supplies the selection flag. */
	tFind.iRangeStart = 11;
	tFind.iRangeEnd = 16;
	iRet = xuiTextEditSetSelection(pTextEdit, 0, 0);
	if ( iRet == XUI_OK ) iRet = xuiTextEditFindNext(pTextEdit, &tFind);
	if ( iRet == XUI_OK ) iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == 11 && iEnd == 16, "explicit selection range works with a collapsed caret");
	tFind.sPattern = "beta";
	tFind.iRangeStart = 0;
	tFind.iRangeEnd = 5;
	iRet = xuiTextEditFindNext(pTextEdit, &tFind);
	XUI_TEST_CHECK(iRet == XUI_ERROR_UNSUPPORTED, "new explicit range wins over a previous scoped search");
	iRet = xuiTextEditSetSelection(pTextEdit, 0, 0);
	if ( iRet == XUI_OK ) iRet = xuiTextEditOpenFind(pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiInputGetText(xuiGetFocusWidget(pContext)), "beta") == 0,
		"find window keeps the authored phrase after a scoped search with no matches");
	XUI_TEST_CHECK(xuiTextEditFindNext(pTextEdit, NULL) == XUI_ERROR_UNSUPPORTED,
		"find window keeps the scoped range after the caret collapses");
	iRet = xuiWindowSetOpen(xuiTextEditGetFindWindow(pTextEdit), 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "close range test find window");
	tFind.iFlags = XUI_FIND_CASE_SENSITIVE;
	tFind.sPattern = "alpha";
	tFind.iRangeStart = 17;
	tFind.iRangeEnd = -1;
	iRet = xuiTextEditFindNext(pTextEdit, &tFind);
	if ( iRet == XUI_OK ) iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == 22 && iEnd == 27, "open-ended explicit range searches only the suffix");
	tFind.iRangeStart = 0;
	tFind.iRangeEnd = 0;
	XUI_TEST_CHECK(xuiTextEditClearFind(pTextEdit) == XUI_OK, "clear range test find state");
	puts("TextEdit find ranges: explicit bounds, suffix, and native window scope passed.");

	tFind.iFlags = XUI_FIND_CASE_SENSITIVE;
	iRet = xuiTextEditSetSelection(pTextEdit, 0, 0);
	if ( iRet == XUI_OK ) iRet = xuiTextEditFindNext(pTextEdit, &tFind);
	if ( pTextEditCache != NULL ) xuiTestSurfaceReset(pTextEditCache);
	if ( iRet == XUI_OK ) iRet = xuiTextEditSetText(pTextEdit, "replacement");
	if ( iRet == XUI_OK ) iRet = xuiUpdate(pContext, 0.016f);
	if ( iRet == XUI_OK ) iRet = __xuiTextEditTestRender(pContext, pTarget);
	pTextEditCache = xuiWidgetGetCacheSurface(pTextEdit, xuiWidgetGetStateId(pTextEdit));
	XUI_TEST_CHECK(iRet == XUI_OK && pTextEditCache != NULL &&
		xuiTestSurfaceGetRectFillColorCount(pTextEditCache, iFindActiveColor) == 0,
		"programmatic text replacement clears stale find highlights");

	iRet = xuiTextEditSetText(pTextEdit, "cat dog cat");
	XUI_TEST_CHECK(iRet == XUI_OK, "replace text set");
	iRet = xuiTextEditSetSelection(pTextEdit, 0, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "replace cursor start");
	memset(&tFind, 0, sizeof(tFind));
	tFind.iSize = sizeof(tFind);
	tFind.sPattern = "cat";
	tFind.sReplacement = "fox";
	tFind.iFlags = XUI_FIND_CASE_SENSITIVE;
	iRet = xuiTextEditFindNext(pTextEdit, &tFind);
	XUI_TEST_CHECK(iRet == XUI_OK, "replace find current");
	iRet = xuiTextEditReplaceCurrent(pTextEdit, &tFind);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "fox dog cat") == 0, "replace current text");
	iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == 0 && iEnd == 3, "replace current selection");
	if ( pTextEditCache != NULL ) xuiTestSurfaceReset(pTextEditCache);
	if ( iRet == XUI_OK ) iRet = xuiUpdate(pContext, 0.016f);
	if ( iRet == XUI_OK ) iRet = __xuiTextEditTestRender(pContext, pTarget);
	pTextEditCache = xuiWidgetGetCacheSurface(pTextEdit,
		xuiWidgetGetStateId(pTextEdit));
	XUI_TEST_CHECK(iRet == XUI_OK && pTextEditCache != NULL &&
		xuiTestSurfaceGetRectFillColorCount(pTextEditCache,
			iFindResultColor) > 0,
		"replace current preserves remaining match highlights");
	iRet = xuiTextEditReplaceAll(pTextEdit, &tFind, &iReplaceCount);
	XUI_TEST_CHECK(iRet == XUI_OK && iReplaceCount == 1 && strcmp(xuiTextEditGetText(pTextEdit), "fox dog fox") == 0, "replace all remaining");

	iRet = xuiTextEditSetText(pTextEdit, "cat cat outside");
	if ( iRet == XUI_OK ) iRet = xuiTextEditSetSelection(pTextEdit, 0, 7);
	memset(&tFind, 0, sizeof(tFind));
	tFind.iSize = sizeof(tFind);
	tFind.sPattern = "cat";
	tFind.sReplacement = "kitten";
	tFind.iFlags = XUI_FIND_CASE_SENSITIVE | XUI_FIND_SELECTION;
	if ( iRet == XUI_OK ) iRet = xuiTextEditFindNext(pTextEdit, &tFind);
	if ( iRet == XUI_OK ) iRet = xuiTextEditReplaceCurrent(pTextEdit, &tFind);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		strcmp(xuiTextEditGetText(pTextEdit), "kitten cat outside") == 0,
		"selection replace current grows tracked range");
	if ( iRet == XUI_OK ) iRet = xuiTextEditFindNext(pTextEdit, NULL);
	if ( iRet == XUI_OK ) iRet = xuiTextEditGetSelection(pTextEdit,
		&iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == 7 && iEnd == 10,
		"selection find uses grown replacement range");

	iRet = xuiTextEditSetText(pTextEdit, "cat catcat");
	if ( iRet == XUI_OK ) iRet = xuiTextEditSetSelection(pTextEdit, 0, 7);
	memset(&tFind, 0, sizeof(tFind));
	tFind.iSize = sizeof(tFind);
	tFind.sPattern = "cat";
	tFind.sReplacement = "";
	tFind.iFlags = XUI_FIND_CASE_SENSITIVE | XUI_FIND_SELECTION;
	if ( iRet == XUI_OK ) iRet = xuiTextEditReplaceAll(pTextEdit, &tFind,
		&iReplaceCount);
	XUI_TEST_CHECK(iRet == XUI_OK && iReplaceCount == 2 &&
		strcmp(xuiTextEditGetText(pTextEdit), " cat") == 0,
		"selection replace all shrinks tracked range");
	if ( iRet == XUI_OK ) iRet = xuiTextEditFindNext(pTextEdit, NULL);
	XUI_TEST_CHECK(iRet == XUI_ERROR_UNSUPPORTED,
		"selection find excludes text shifted behind shrunken range");

	iRet = xuiTextEditSetText(pTextEdit, "int a = 1;\nint b = 2;\n");
	XUI_TEST_CHECK(iRet == XUI_OK, "regex replace text set");
	memset(&tFind, 0, sizeof(tFind));
	tFind.iSize = sizeof(tFind);
	tFind.sPattern = "int ([a-z]) = ([0-9]);";
	tFind.sReplacement = "long $1 = $2;";
	tFind.iFlags = XUI_FIND_CASE_SENSITIVE | XUI_FIND_REGEX;
	iRet = xuiTextEditReplaceAll(pTextEdit, &tFind, &iReplaceCount);
	XUI_TEST_CHECK(iRet == XUI_OK && iReplaceCount == 2 && strcmp(xuiTextEditGetText(pTextEdit), "long a = 1;\nlong b = 2;\n") == 0, "regex replace all");

	iRet = xuiTextEditSetText(pTextEdit, "a\nb");
	XUI_TEST_CHECK(iRet == XUI_OK, "escape find text set");
	iRet = xuiTextEditSetSelection(pTextEdit, 0, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "escape find cursor start");
	memset(&tFind, 0, sizeof(tFind));
	tFind.iSize = sizeof(tFind);
	tFind.sPattern = "a\\nb";
	tFind.iFlags = XUI_FIND_CASE_SENSITIVE | XUI_FIND_ESCAPE;
	iRet = xuiTextEditFindNext(pTextEdit, &tFind);
	XUI_TEST_CHECK(iRet == XUI_OK, "escape find");
	iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == 0 && iEnd == 3, "escape find selection");

	iRet = xuiTextEditSetText(pTextEdit, "find me");
	XUI_TEST_CHECK(iRet == XUI_OK, "hotkey find text set");
	iRet = xuiSetFocusWidget(pContext, pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "focus before find hotkey");
	iRet = __xuiTextEditTestDispatchKey(pContext, 'F', XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK, "ctrl f dispatch");
	pFindWindow = xuiTextEditGetFindWindow(pTextEdit);
	XUI_TEST_CHECK(pFindWindow != NULL && xuiWindowIsOpen(pFindWindow), "ctrl f opens find window");
	iRet = __xuiTextEditTestDispatchKey(pContext, 'H', XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiWindowGetTitle(pFindWindow), "Replace") == 0, "ctrl h in find input opens replace");
	iRet = __xuiTextEditTestDispatchKey(pContext, 'F', XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiWindowGetTitle(pFindWindow), "Find") == 0, "ctrl f in find input opens find");
	iRet = __xuiTextEditTestDispatchKey(pContext, XUI_KEY_ESCAPE, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiWindowIsOpen(pFindWindow) && xuiGetFocusWidget(pContext) == pTextEdit, "escape in find window closes and restores focus");
	iRet = xuiSetFocusWidget(pContext, pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "focus before replace hotkey");
	iRet = __xuiTextEditTestDispatchKey(pContext, 'H', XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK, "ctrl h dispatch");
	pFindWindow = xuiTextEditGetFindWindow(pTextEdit);
	XUI_TEST_CHECK(pFindWindow != NULL && xuiWindowIsOpen(pFindWindow), "ctrl h opens replace window");
	iRet = xuiWindowSetOpen(pFindWindow, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiWindowIsOpen(pFindWindow), "close find window");
	iRet = xuiSetFocusWidget(pContext, pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore textedit focus after find window");

	iRet = xuiTextEditSetText(pTextEdit, "find one find two");
	XUI_TEST_CHECK(iRet == XUI_OK, "find window f3 text");
	iRet = xuiTextEditSetSelection(pTextEdit, 0, 4);
	XUI_TEST_CHECK(iRet == XUI_OK, "find window f3 seed selection");
	iRet = xuiTextEditOpenFind(pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetFocusWidget(pContext) != pTextEdit, "find input focused for f3");
	iRet = __xuiTextEditTestDispatchKey(pContext, XUI_KEY_F3, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "f3 in find input");
	iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == 9 && iEnd == 13, "f3 in find input selects next");
	iRet = __xuiTextEditTestDispatchKey(pContext, XUI_KEY_F3, XUI_MOD_SHIFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "shift f3 in find input");
	iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == 0 && iEnd == 4, "shift f3 in find input selects previous");
	iRet = xuiInputSetModifiers(pContext, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK, "clear modifiers after shift f3 in find input");
	iRet = xuiWindowSetOpen(pFindWindow, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "close find window after f3");
	iRet = xuiSetFocusWidget(pContext, pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore textedit focus after f3 window");

	XUI_TEST_CHECK(strcmp(xuiTextEditGetMenuTitle(pTextEdit, XUI_INPUT_MENU_COPY), "Copy") == 0, "default menu title");
	iRet = xuiSetLanguage(pContext, XUI_LANGUAGE_ZH);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetMenuTitle(pTextEdit, XUI_INPUT_MENU_COPY), "复制") == 0, "localized menu title");
	iRet = xuiSetLanguage(pContext, XUI_LANGUAGE_EN);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetMenuTitle(pTextEdit, XUI_INPUT_MENU_COPY), "Copy") == 0, "restore English menu title");
	iRet = xuiTextEditSetMenuTitle(pTextEdit, XUI_INPUT_MENU_COPY, "复制文本");
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetMenuTitle(pTextEdit, XUI_INPUT_MENU_COPY), "复制文本") == 0, "custom menu title");
	iRet = xuiTextEditSetMenuTitle(pTextEdit, XUI_INPUT_MENU_COPY, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetMenuTitle(pTextEdit, XUI_INPUT_MENU_COPY), "Copy") == 0, "reset menu title");

	iRet = xuiTextEditSetLineNumbers(pTextEdit, 0, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTextEditGetLineNumbers(pTextEdit) == 0, "line numbers disabled for menu visual check");
	iRet = xuiTextEditSetText(pTextEdit, "menu\ntext");
	XUI_TEST_CHECK(iRet == XUI_OK, "set menu text");
	iRet = xuiTextEditSelectAll(pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "select all menu text");
	iRet = xuiTextEditCut(pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "") == 0, "cut menu text");
	iRet = xuiTextEditUndo(pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "menu\ntext") == 0 && xuiTextEditCanRedo(pTextEdit), "undo menu cut leaves redo");
	iRet = xuiTextEditSelectAll(pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "select all menu text after undo");
	pMenu = xuiTextEditGetMenuWidget(pTextEdit);
	XUI_TEST_CHECK(pMenu != NULL, "menu widget");
	iRet = xuiTextEditOpenMenu(pTextEdit, 70.0f, 64.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiMenuIsOpen(pMenu), "open menu");
	pTextEditCache = xuiWidgetGetCacheSurface(pTextEdit, xuiWidgetGetStateId(pTextEdit));
	if ( pTextEditCache != NULL ) {
		xuiTestSurfaceReset(pTextEditCache);
	}
	iRet = xuiWidgetInvalidate(pTextEdit, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	XUI_TEST_CHECK(iRet == XUI_OK, "invalidate menu selection cache");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "menu layout");
	iRet = xuiUpdate(pContext, 0.016f);
	XUI_TEST_CHECK(iRet == XUI_OK, "menu update");
	iRet = __xuiTextEditTestRender(pContext, pTarget);
	XUI_TEST_CHECK(iRet == XUI_OK, "menu render");
	pTextEditCache = xuiWidgetGetCacheSurface(pTextEdit, xuiWidgetGetStateId(pTextEdit));
	XUI_TEST_CHECK(pTextEditCache != NULL && xuiTestSurfaceGetRectFillColorCount(pTextEditCache, XUI_COLOR_RGBA(74, 144, 239, 255)) > 0, "selection visible while menu is focused");
	XUI_TEST_CHECK(xuiMenuGetItemCount(pMenu) == 9, "menu item count");
	pItem = xuiMenuGetItem(pMenu, 1);
	XUI_TEST_CHECK(pItem != NULL && pItem->iType == XUI_MENU_ITEM_NORMAL && pItem->iValue == XUI_INPUT_MENU_REDO &&
		pItem->sText != NULL && strcmp(pItem->sText, "Redo") == 0 &&
		pItem->sShortcut != NULL && strcmp(pItem->sShortcut, "Ctrl+Y") == 0 &&
		(pItem->iState & XUI_MENU_ITEM_ENABLED) != 0u, "redo item");
	pItem = xuiMenuGetItem(pMenu, 2);
	XUI_TEST_CHECK(pItem != NULL && pItem->iType == XUI_MENU_ITEM_SEPARATOR, "first separator");
	pItem = xuiMenuGetItem(pMenu, 7);
	XUI_TEST_CHECK(pItem != NULL && pItem->iType == XUI_MENU_ITEM_SEPARATOR, "second separator");
	pItem = xuiMenuGetItem(pMenu, 4);
	XUI_TEST_CHECK(pItem != NULL && pItem->sText != NULL && strcmp(pItem->sText, "Copy") == 0 && (pItem->iState & XUI_MENU_ITEM_ENABLED) != 0u, "copy item");
	pItem = xuiMenuGetItem(pMenu, 8);
	XUI_TEST_CHECK(pItem != NULL && (pItem->iState & XUI_MENU_ITEM_ENABLED) == 0u, "select all disabled when all selected");
	iRet = __xuiTextEditTestClickMenuItem(pContext, pMenu, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "") == 0, "menu redo");
	iRet = xuiTextEditUndo(pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "menu\ntext") == 0, "restore after menu redo");
	iRet = xuiTextEditSelectAll(pTextEdit);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore selection after menu redo");

	iRet = xuiTextEditSetReadonly(pTextEdit, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTextEditIsReadonly(pTextEdit), "readonly set");
	XUI_TEST_CHECK((xuiTextEditGetState(pTextEdit) & XUI_TEXT_EDIT_STATE_READONLY) != 0u, "readonly state");
	iRet = xuiTextEditOpenMenu(pTextEdit, 72.0f, 66.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "open readonly menu");
	pItem = xuiMenuGetItem(pMenu, 3);
	XUI_TEST_CHECK(pItem != NULL && (pItem->iState & XUI_MENU_ITEM_ENABLED) == 0u, "readonly cut disabled");
	pItem = xuiMenuGetItem(pMenu, 4);
	XUI_TEST_CHECK(pItem != NULL && (pItem->iState & XUI_MENU_ITEM_ENABLED) != 0u, "readonly copy enabled");
	pItem = xuiMenuGetItem(pMenu, 5);
	XUI_TEST_CHECK(pItem != NULL && (pItem->iState & XUI_MENU_ITEM_ENABLED) == 0u, "readonly paste disabled");
	pItem = xuiMenuGetItem(pMenu, 6);
	XUI_TEST_CHECK(pItem != NULL && (pItem->iState & XUI_MENU_ITEM_ENABLED) == 0u, "readonly delete disabled");
	iRet = xuiTextEditSetReadonly(pTextEdit, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "readonly clear");

	iRet = xuiMenuClose(pMenu);
	XUI_TEST_CHECK(iRet == XUI_OK, "close menu");
	iRet = xuiTextEditSetText(pTextEdit, "menu");
	XUI_TEST_CHECK(iRet == XUI_OK, "reset menu text");
	iRet = xuiTextEditSetSelection(pTextEdit, 0, 4);
	XUI_TEST_CHECK(iRet == XUI_OK, "selection for right menu");
	iRet = __xuiTextEditTestRightClick(pContext, 40.0f, 42.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiMenuIsOpen(pMenu), "right click opens menu");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "right menu layout");
	pItem = xuiMenuGetItem(pMenu, 6);
	XUI_TEST_CHECK(pItem != NULL && (pItem->iState & XUI_MENU_ITEM_ENABLED) != 0u, "delete enabled");
	iRet = __xuiTextEditTestRightClick(pContext, 30.0f, 34.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiMenuIsOpen(pMenu), "right click owner closes menu");
	iRet = xuiTextEditSetSelection(pTextEdit, 0, 4);
	XUI_TEST_CHECK(iRet == XUI_OK, "selection for long press menu");
	tWorldRect = xuiWidgetGetWorldRect(pTextEdit);
	tTextRect = xuiTextEditGetTextRect(pTextEdit);
	iRet = __xuiTextEditTestLongPress(pContext,
		tWorldRect.fX + tTextRect.fX + 24.0f,
		tWorldRect.fY + tTextRect.fY + 10.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiMenuIsOpen(pMenu), "long press opens menu");
	iRet = xuiMenuClose(pMenu);
	XUI_TEST_CHECK(iRet == XUI_OK, "close long press menu");
	iRet = __xuiTextEditTestRightClick(pContext, 40.0f, 42.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiMenuIsOpen(pMenu), "right click opens menu again");
	iRet = __xuiTextEditTestClickMenuItem(pContext, pMenu, 6);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTextEditGetText(pTextEdit), "") == 0, "menu delete");
	iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
	XUI_TEST_CHECK(iRet == XUI_OK && iStart == iEnd, "selection cleared");

	iRet = xuiTextEditSetText(pTextEdit, "capture");
	XUI_TEST_CHECK(iRet == XUI_OK, "capture release text");
	iRet = xuiTextEditSetLineNumbers(pTextEdit, 0, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "capture release hide line numbers");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "capture release layout");
	tWorldRect = xuiWidgetGetWorldRect(pTextEdit);
	tTextRect = xuiTextEditGetTextRect(pTextEdit);
	iRet = xuiInputPointerDown(pContext, tWorldRect.fX + tTextRect.fX + 8.0f,
		tWorldRect.fY + tTextRect.fY + 8.0f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "capture release pointer down input");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pTextEdit,
		"textedit captures selection pointer");
	iRet = xuiWidgetSetEnabled(pTextEdit, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "disable captured textedit");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL,
		"disable releases textedit pointer capture");
	iRet = xuiWidgetSetEnabled(pTextEdit, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "reenable textedit");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "dispatch reenable textedit");

	{
		float fRowHeight;
		float fOffset;
		float fTextX;
		float fTop;
		float fBottom;
		int iNarrowRows;
		int iTopOffset;
		int iBottomOffset;
		int bTopMatches;
		int bBottomMatches;

		iRet = xuiWidgetSetPadding(pTextEdit, (xui_thickness_t){8.0f, 12.0f, 8.0f, 12.0f});
		if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(pTextEdit, (xui_rect_t){24.0f, 24.0f, 88.0f, 60.0f});
		if ( iRet == XUI_OK ) iRet = xuiTextEditSetText(pTextEdit,
			"alpha beta gamma delta epsilon zeta eta theta iota kappa lambda mu nu xi omicron pi rho sigma tau");
		if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
		XUI_TEST_CHECK(iRet == XUI_OK, "wrapped padding narrow layout");
		iNarrowRows = xuiTextEditGetLineCount(pTextEdit);
		pVScrollBar = xuiTextEditGetVScrollBarWidget(pTextEdit);
		iRet = xuiScrollBarGetSteps(pVScrollBar, &fRowHeight, NULL);
		XUI_TEST_CHECK(iRet == XUI_OK && fRowHeight > 8.0f, "wrapped padding row height");
		iRet = xuiWidgetSetRect(pTextEdit, (xui_rect_t){24.0f, 24.0f, 126.0f, 2.0f * fRowHeight + 24.0f});
		if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
		XUI_TEST_CHECK(iRet == XUI_OK && xuiTextEditGetLineCount(pTextEdit) < iNarrowRows,
			"wrapped padding resize reflows text");
		fOffset = 2.0f * fRowHeight;
		iRet = xuiTextEditSetScroll(pTextEdit, 0.0f, fOffset);
		XUI_TEST_CHECK(iRet == XUI_OK, "wrapped padding scroll setup");
		(void)xuiTextEditGetCursorRect(pTextEdit);
		tTextRect = xuiTextEditGetTextRect(pTextEdit);
		tWorldRect = xuiWidgetGetWorldRect(pTextEdit);
		tScrollBarRect = xuiWidgetGetRect(pVScrollBar);
		XUI_TEST_CHECK(xuiWidgetGetVisible(pVScrollBar) && tTextRect.fH == 2.0f * fRowHeight &&
			tTextRect.fX + tTextRect.fW == tScrollBarRect.fX && xuiScrollBarGetValue(pVScrollBar) == fOffset,
			"wrapped padding two full visual rows beside the vertical scrollbar");
		fTextX = tWorldRect.fX + tTextRect.fX + 8.0f;
		fTop = tWorldRect.fY + tTextRect.fY;
		fBottom = fTop + tTextRect.fH;
		iRet = __xuiTextEditTestClick(pContext, fTextX, fTop + fRowHeight * 0.5f);
		if ( iRet == XUI_OK ) iRet = xuiTextEditGetSelection(pTextEdit, &iTopOffset, &iEnd);
		XUI_TEST_CHECK(iRet == XUI_OK && iTopOffset == iEnd && iTopOffset > 0, "wrapped padding top row hit");
		iRet = __xuiTextEditTestClick(pContext, fTextX, fBottom - fRowHeight * 0.5f);
		if ( iRet == XUI_OK ) iRet = xuiTextEditGetSelection(pTextEdit, &iBottomOffset, &iEnd);
		XUI_TEST_CHECK(iRet == XUI_OK && iBottomOffset == iEnd && iBottomOffset > iTopOffset,
			"wrapped padding bottom row hit");

		iRet = __xuiTextEditTestClick(pContext, fTextX, fTop - 2.0f);
		if ( iRet == XUI_OK ) iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
		if ( iRet == XUI_OK ) iRet = xuiTextEditGetScroll(pTextEdit, NULL, &fScrollY);
		XUI_TEST_CHECK(iRet == XUI_OK, "wrapped top padding click dispatch");
		bTopMatches = iStart == iTopOffset && iEnd == iTopOffset && fScrollY == fOffset;
		if ( !bTopMatches ) printf("wrapped top padding: expected offset %d at scroll %.1f, got [%d,%d] at %.1f\n",
			iTopOffset, fOffset, iStart, iEnd, fScrollY);

		iRet = xuiTextEditSetSelection(pTextEdit, iTopOffset, iTopOffset);
		if ( iRet == XUI_OK ) iRet = xuiTextEditSetScroll(pTextEdit, 0.0f, fOffset);
		if ( iRet == XUI_OK ) iRet = xuiInputSetModifiers(pContext, XUI_MOD_SHIFT);
		if ( iRet == XUI_OK ) iRet = __xuiTextEditTestClick(pContext, fTextX, fBottom);
		if ( iRet == XUI_OK ) iRet = xuiInputSetModifiers(pContext, 0);
		if ( iRet == XUI_OK ) iRet = xuiTextEditGetSelection(pTextEdit, &iStart, &iEnd);
		if ( iRet == XUI_OK ) iRet = xuiTextEditGetScroll(pTextEdit, NULL, &fScrollY);
		XUI_TEST_CHECK(iRet == XUI_OK, "wrapped bottom padding shift-click dispatch");
		bBottomMatches = iStart == iTopOffset && iEnd == iBottomOffset && fScrollY == fOffset;
		if ( !bBottomMatches ) printf("wrapped bottom padding: expected [%d,%d] at scroll %.1f, got [%d,%d] at %.1f\n",
			iTopOffset, iBottomOffset, fOffset, iStart, iEnd, fScrollY);
		XUI_TEST_CHECK(bTopMatches && bBottomMatches, "wrapped padding hits stay on the visible rows");
	}

cleanup:
	if ( pTarget != NULL ) {
		tState.tProxy.surfaceDestroy(&tState.tProxy, pTarget);
	}
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	if ( pFont != NULL ) {
		tState.tProxy.fontDestroy(&tState.tProxy, pFont);
	}
	if ( iFailed == 0 ) {
		printf("xui_text_edit_test passed\n");
	}
	return iFailed ? 1 : 0;
}
