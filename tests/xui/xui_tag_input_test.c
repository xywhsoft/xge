#include "xui.h"
#include "xui_test_recorder.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_tag_input_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

static void __xuiTagInputChanged(xui_widget pWidget, int iTagCount, void* pUser)
{
	int* pCount;

	(void)pWidget;
	(void)iTagCount;
	pCount = (int*)pUser;
	if ( pCount != NULL ) {
		(*pCount)++;
	}
}

static void __xuiTagInputDestroyOnChange(xui_widget pWidget, int iTagCount, void* pUser)
{
	int* pCount = (int*)pUser;
	(void)iTagCount;
	if ( pCount != NULL ) (*pCount)++;
	(void)xuiWidgetDestroy(pWidget);
}

typedef struct xui_tag_input_edit_t {
	xui_widget pLastWidget;
	int iCommitCount;
	int bLastValid;
} xui_tag_input_edit_t;

static int __xuiTagInputEditEvent(xui_widget pWidget, const xui_edit_event_t* pEvent, void* pUser)
{
	xui_tag_input_edit_t* pEdit = (xui_tag_input_edit_t*)pUser;

	if ( pEdit == NULL || pEvent == NULL ) return XUI_OK;
	pEdit->pLastWidget = pWidget;
	pEdit->bLastValid = pEvent->bValid;
	if ( pEvent->iType == XUI_EDIT_EVENT_COMMIT ) pEdit->iCommitCount++;
	return XUI_OK;
}

static int __xuiTagInputSetTagsOomPreserves(xui_widget pWidget)
{
	xallocationbudget* pBudget = NULL;
	xallocationscope tScope;
	const char* arrReplacement[2] = {"Replacement", "Other"};
	int iRet;

	if ( pWidget == NULL ) return 0;
	memset(&tScope, 0, sizeof(tScope));
	if ( !xrtAllocationBudgetCreate(1u, &pBudget) ) return 0;
	if ( !xrtAllocationBudgetEnter(pBudget, &tScope) ) {
		xrtAllocationBudgetFree(pBudget);
		return 0;
	}
	iRet = xuiTagInputSetTags(pWidget, arrReplacement, 2);
	(void)xrtAllocationBudgetLeave(&tScope);
	xrtAllocationBudgetFree(pBudget);
	return iRet == XUI_ERROR_OUT_OF_MEMORY && xuiTagInputGetTagCount(pWidget) == 1 &&
		strcmp(xuiTagInputGetTag(pWidget, 0), "Original") == 0;
}

typedef struct tag_fixture_t {
	xui_test_recorder_t hooks;
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pTag;
	xui_widget pInput;
	xui_font pFont;
} tag_fixture_t;

static int tag_fixture_init(tag_fixture_t* p)
{
	xuiTestRecorderInit(&p->hooks);
	return xuiTestCreate(&p->hooks.hooks, NULL, &p->pContext) == XUI_OK &&
		xuiInputViewport(p->pContext, 600, 230) == XUI_OK &&
		p->hooks.hooks.fontLoadMemory(&p->hooks.hooks, &p->pFont, "font", 4, 16, XUI_FONT_FORMAT_TTF) == XUI_OK &&
		xuiSetDefaultFont(p->pContext, p->pFont) == XUI_OK &&
		xuiWidgetCreate(p->pContext, &p->pRoot) == XUI_OK &&
		xuiWidgetSetRect(p->pRoot, (xui_rect_t){0, 0, 600, 230}) == XUI_OK &&
		xuiSetRootWidget(p->pContext, p->pRoot) == XUI_OK &&
		xuiTagInputCreate(p->pContext, &p->pTag, NULL) == XUI_OK &&
		xuiWidgetSetRect(p->pTag, (xui_rect_t){12, 14, 230, 120}) == XUI_OK &&
		xuiWidgetAddChild(p->pRoot, p->pTag) == XUI_OK &&
		(p->pInput = xuiTagInputGetInputWidget(p->pTag)) != NULL;
}

static int tag_key(tag_fixture_t* p, int iKey)
{
	return xuiInputKeyDown(p->pContext, iKey, 0) == XUI_OK &&
		xuiInputKeyUp(p->pContext, iKey, 0) == XUI_OK &&
		xuiDispatchPendingEvents(p->pContext) == XUI_OK;
}

static int tag_composition(tag_fixture_t* p, const char* sText, int bActive)
{
	xui_ime_composition_t t = {0};
	t.iSize = sizeof(t);
	t.sText = sText;
	t.iTextSize = (int)strlen(sText);
	t.iCursor = t.iTextSize;
	t.bActive = bActive;
	return xuiInputImeCompositionEx(p->pContext, &t) == XUI_OK &&
		xuiDispatchPendingEvents(p->pContext) == XUI_OK;
}

typedef struct tag_context_menu_t {
	xui_widget pTarget;
	xui_widget pFocusTarget;
	int iCalls;
	int iIndex;
	int iResult;
	float fX, fY;
} tag_context_menu_t;

static int tag_record_context_menu(xui_widget pWidget, int iIndex, float fX, float fY, void* pUser)
{
	tag_context_menu_t* p = (tag_context_menu_t*)pUser;
	p->pTarget = pWidget;
	p->iCalls++;
	p->iIndex = iIndex;
	p->fX = fX;
	p->fY = fY;
	if ( p->pFocusTarget != NULL ) {
		return xuiSetFocusWidget(xuiWidgetGetContext(pWidget), p->pFocusTarget);
	}
	return p->iResult;
}

static const char* tag_keyboard_context_menu(tag_fixture_t* p)
{
	tag_context_menu_t t = {.iResult = XUI_EVENT_DISPATCH_STOP};
	xui_widget pMenu;
	xui_rect_t tWorld, tTag, tInput;
	float fX, fY;

	if ( xuiTagInputAddTag(p->pTag, "first") != XUI_OK ||
	     xuiTagInputAddTag(p->pTag, "last") != XUI_OK ||
	     xuiTagInputSetContextMenu(p->pTag, tag_record_context_menu, &t) != XUI_OK ||
	     xuiLayout(p->pContext) != XUI_OK || !tag_key(p, XUI_KEY_TAB) ||
	     xuiGetFocusWidget(p->pContext) != p->pInput )
		return "Tab did not focus the embedded editor";
	tWorld = xuiWidgetGetWorldRect(p->pTag);
	tTag = xuiTagInputGetTagRect(p->pTag, 1);
	if ( !tag_key(p, XUI_KEY_CONTEXT_MENU) || t.iCalls != 1 || t.pTarget != p->pTag ||
	     t.iIndex != 1 || t.fX != tWorld.fX + tTag.fX || t.fY != tWorld.fY + tTag.fY + tTag.fH )
		return "menu key did not invoke the TagInput callback at the last tag";
	if ( xuiMenuIsOpen(xuiInputGetMenuWidget(p->pInput)) )
		return "handled menu key also opened the stock editor menu";

	t.iResult = XUI_OK;
	if ( !tag_key(p, XUI_KEY_CONTEXT_MENU) || t.iCalls != 2 ||
	     (pMenu = xuiInputGetMenuWidget(p->pInput)) == NULL || !xuiMenuIsOpen(pMenu) ||
	     xuiMenuClose(pMenu) != XUI_OK )
		return "unhandled keyboard request did not fall back to the editor menu";

	tInput = xuiWidgetGetWorldRect(p->pInput);
	fX = tInput.fX + tInput.fW * 0.5f;
	fY = tInput.fY + tInput.fH * 0.5f;
	if ( xuiInputPointerDown(p->pContext, fX, fY, XUI_POINTER_BUTTON_RIGHT, XUI_POINTER_BUTTON_RIGHT) != XUI_OK ||
	     xuiInputPointerUp(p->pContext, fX, fY, XUI_POINTER_BUTTON_RIGHT, 0) != XUI_OK ||
	     xuiDispatchPendingEvents(p->pContext) != XUI_OK || t.iCalls != 2 || !xuiMenuIsOpen(pMenu) )
		return "right-click in the editor no longer opens only its stock menu";

	if ( xuiMenuClose(pMenu) != XUI_OK || xuiWidgetCreate(p->pContext, &t.pFocusTarget) != XUI_OK ||
	     xuiWidgetAddChild(p->pRoot, t.pFocusTarget) != XUI_OK ||
	     xuiWidgetSetFocusable(t.pFocusTarget, 1) != XUI_OK ||
	     xuiSetFocusWidget(p->pContext, p->pInput) != XUI_OK || !tag_key(p, XUI_KEY_CONTEXT_MENU) ||
	     t.iCalls != 3 || xuiGetFocusWidget(p->pContext) != t.pFocusTarget || xuiMenuIsOpen(pMenu) )
		return "stock menu stole focus back after the callback moved it";
	return NULL;
}

static const char* tag_ime(tag_fixture_t* p)
{
	if ( xuiTagInputAddTag(p->pTag, "keep") != XUI_OK ||
	     xuiLayout(p->pContext) != XUI_OK ||
	     xuiSetFocusWidget(p->pContext, p->pInput) != XUI_OK ||
	     !tag_composition(p, "\xE4\xB8\xAD,", 1) ) return "start composition";
	if ( xuiTagInputGetText(p->pTag)[0] || xuiTagInputGetTagCount(p->pTag) != 1 )
		return "marked delimiter must not change draft or tags";
	if ( !tag_key(p, XUI_KEY_BACKSPACE) || xuiTagInputGetTagCount(p->pTag) != 1 )
		return "Backspace during composition removed a tag";
	if ( xuiTagInputSetText(p->pTag, "draft") != XUI_OK ||
	     !tag_composition(p, "\xE4\xB8\xAD", 1) ||
	     !tag_key(p, XUI_KEY_ENTER) ||
	     xuiTagInputGetTagCount(p->pTag) != 1 ||
	     strcmp(xuiTagInputGetText(p->pTag), "draft") != 0 )
		return "Enter consumed the draft before IME finished";
	if ( !tag_composition(p, "", 0) ||
	     strcmp(xuiTagInputGetText(p->pTag), "draft") != 0 ||
	     xuiTagInputSetText(p->pTag, "") != XUI_OK ||
	     !tag_composition(p, "\xE4\xB8\xAD,", 1) ||
	     !tag_composition(p, "\xE4\xB8\xAD,", 0) ||
	     xuiTagInputGetTagCount(p->pTag) != 2 ||
	     strcmp(xuiTagInputGetTag(p->pTag, 1), "\xE4\xB8\xAD") != 0 ||
	     xuiTagInputGetText(p->pTag)[0] )
		return "cancel or final UTF-8 IME result was not consumed exactly once";
	if ( !tag_key(p, XUI_KEY_BACKSPACE) || xuiTagInputGetTagCount(p->pTag) != 1 )
		return "ordinary Backspace did not resume after composition";
	if ( !tag_composition(p, "\xE4\xB8\xAD", 1) ||
	     xuiEditSetReadonly(p->pTag, 1) != XUI_OK || xuiEditSetReadonly(p->pTag, 0) != XUI_OK ||
	     !tag_key(p, XUI_KEY_BACKSPACE) || xuiTagInputGetTagCount(p->pTag) != 0 )
		return "readonly round trip left the editor stuck in composition";
	return NULL;
}

static const char* tag_paint(tag_fixture_t* p)
{
	xui_widget tag = p->pTag;
	xui_context c = p->pContext;
	const char* labels[] = {"A", "B", "C"};
	if ( xuiWidgetSetRect(tag, (xui_rect_t){12, 14, 86, 32}) != XUI_OK ||
	     xuiTagInputSetTags(tag, labels, 3) != XUI_OK || xuiRenderPrepare(c) != XUI_OK )
		return "initial chip paint";
	xui_surface normal = xuiWidgetGetCacheSurface(tag, 0);
	if ( !normal || xuiTagInputGetTagRect(tag, 1).fY < 32 ||
	     xuiTestSurfaceGetTextDrawCount(normal) != 1 || strcmp(xuiTestSurfaceGetLastText(normal), "A") )
		return "paint visited a fully clipped row";
	if ( xuiWidgetGetCacheStateCount(tag) != 4 || xuiWidgetGetCacheSurface(tag, XUI_WIDGET_STATE_FOCUS) )
		return "unused focus state was painted eagerly";
	if ( xuiSetFocusWidget(c, p->pInput) != XUI_OK || xuiDispatchPendingEvents(c) != XUI_OK ||
	     xuiRenderPrepare(c) != XUI_OK || xuiWidgetGetStateId(tag) != XUI_WIDGET_STATE_FOCUS ||
	     !xuiWidgetGetCacheSurface(tag, XUI_WIDGET_STATE_FOCUS) ) return "focus cache not selected";
	if ( xuiTagInputSetTags(tag, labels + 1, 2) != XUI_OK || xuiRenderPrepare(c) != XUI_OK ||
	     xuiSetFocusWidget(c, NULL) != XUI_OK || xuiDispatchPendingEvents(c) != XUI_OK ||
	     xuiRenderPrepare(c) != XUI_OK || xuiWidgetGetStateId(tag) != 0 ) return "focus cache transition";
	normal = xuiWidgetGetCacheSurface(tag, 0);
	if ( !normal || strcmp(xuiTestSurfaceGetLastText(normal), "B") ) return "normal cache retained an old label";
	if ( xuiWidgetSetRect(tag, (xui_rect_t){12, 14, 86, 45}) != XUI_OK || xuiRenderPrepare(c) != XUI_OK )
		return "partial row resize";
	normal = xuiWidgetGetCacheSurface(tag, 0);
	return normal && !strcmp(xuiTestSurfaceGetLastText(normal), "C") ? NULL : "partly visible row omitted";
}

static const char* tag_reflow(tag_fixture_t* p)
{
	const char* tags[] = {"A long label", "B", "C"};
	xui_widget w = p->pTag;
	if ( xuiTagInputSetTags(w, tags, 3) != XUI_OK || xuiLayout(p->pContext) != XUI_OK ) return "initial tags";
	xui_rect_t first = xuiTagInputGetTagRect(w, 0), second = xuiTagInputGetTagRect(w, 1);
	xuiTestRecorderResetTextCounters(&p->hooks);
	for ( int i = 0; i < 12; ++i ) {
		int width = i % 2 ? 360 : 80;
		if ( xuiWidgetSetRect(w, (xui_rect_t){12, 14, width, 120}) != XUI_OK ||
		     xuiLayout(p->pContext) != XUI_OK ) return "tag resize";
		xui_rect_t tag = xuiTagInputGetTagRect(w, 0), close = xuiTagInputGetCloseRect(w, 0);
		if ( (i % 2 ? tag.fW != first.fW : tag.fW >= first.fW) ||
		     close.fX < tag.fX || close.fX + close.fW > tag.fX + tag.fW ) return "clipped width reused";
	}
	if ( xuiTestRecorderGetTextMeasureCount(&p->hooks) ) return "resize remeasured unchanged tags";
	if ( xuiTagInputRemoveTag(w, 0) != XUI_OK || xuiLayout(p->pContext) != XUI_OK ||
	     xuiTagInputGetTagRect(w, 0).fW != second.fW ) return "remove shifted the wrong width";
	if ( xuiTagInputSetTags(w, tags, 3) != XUI_OK || xuiLayout(p->pContext) != XUI_OK ||
	     xuiTagInputGetTagRect(w, 0).fW != first.fW ) return "replacement reused an old width";
	if ( xuiTagInputSetMaxLength(w, 1) != XUI_OK || xuiLayout(p->pContext) != XUI_OK ||
	     xuiTagInputGetTagRect(w, 0).fW != second.fW ) return "truncated width";
	xui_font font = NULL;
	if ( p->hooks.hooks.fontLoadMemory(&p->hooks.hooks, &font, "font", 4, 28, XUI_FONT_FORMAT_TTF) != XUI_OK )
		return "larger font";
	int resized = xuiTagInputSetFont(w, font) == XUI_OK && xuiLayout(p->pContext) == XUI_OK &&
		xuiTagInputGetTagRect(w, 0).fW > second.fW;
	int restored = xuiTagInputSetFont(w, NULL) == XUI_OK && xuiLayout(p->pContext) == XUI_OK &&
		xuiTagInputGetTagRect(w, 0).fW == second.fW;
	p->hooks.hooks.fontDestroy(&p->hooks.hooks, font);
	if ( !resized || !restored ) return "width after font change";
	return NULL;
}

static const char* tag_geometry(tag_fixture_t* p)
{
	const char* sLong = "ABCDEFGHIJKLMNOPQRSTUVWXYZABCDEFGHIJKLMNOPQRSTUVWXYZ";
	xui_rect_t tTag, tClose, tEdit, tCaret, tWorld;
	float fX, fY;

	if ( xuiWidgetSetRect(p->pTag, (xui_rect_t){12, 14, 58, 120}) != XUI_OK ||
	     xuiTagInputAddTag(p->pTag, sLong) != XUI_OK || xuiLayout(p->pContext) != XUI_OK )
		return "narrow layout setup";
	tTag = xuiTagInputGetTagRect(p->pTag, 0);
	tClose = xuiTagInputGetCloseRect(p->pTag, 0);
	tEdit = xuiTagInputGetInputRect(p->pTag);
	if ( tTag.fX + tTag.fW > 58 || tClose.fW <= 0 || tClose.fX + tClose.fW > 58 ||
	     tEdit.fX + tEdit.fW > 58 || tEdit.fY <= tTag.fY )
		return "long chip, close target or input overflows a narrow control";
	tWorld = xuiWidgetGetWorldRect(p->pTag);
	fX = tWorld.fX + tClose.fX + tClose.fW * 0.5f;
	fY = tWorld.fY + tClose.fY + tClose.fH * 0.5f;
	if ( xuiInputPointerDown(p->pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) != XUI_OK ||
	     xuiDispatchPendingEvents(p->pContext) != XUI_OK || xuiGetPointerCapture(p->pContext) != p->pTag ||
	     xuiInputPointerUp(p->pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, 0) != XUI_OK ||
	     xuiDispatchPendingEvents(p->pContext) != XUI_OK || xuiTagInputGetTagCount(p->pTag) != 0 )
		return "clipped chip cannot be closed on screen";
	if ( xuiLayout(p->pContext) != XUI_OK || xuiSetFocusWidget(p->pContext, p->pInput) != XUI_OK ||
	     xuiTagInputSetText(p->pTag, sLong) != XUI_OK || !tag_key(p, XUI_KEY_END) ||
	     xuiRenderPrepare(p->pContext) != XUI_OK ) return "long draft setup";
	tEdit = xuiWidgetGetContentRect(p->pInput);
	tCaret = xuiEditGetCaretRect(p->pTag);
	if ( tCaret.fX < tEdit.fX + tEdit.fW - 4 || tCaret.fX + tCaret.fW > tEdit.fX + tEdit.fW ||
	     !tag_key(p, XUI_KEY_HOME) || xuiRenderPrepare(p->pContext) != XUI_OK ||
	     xuiEditGetCaretRect(p->pTag).fX != tEdit.fX )
		return "child caret does not follow horizontal scroll from End to Home";
	if ( !tag_key(p, XUI_KEY_END) || xuiRenderPrepare(p->pContext) != XUI_OK )
		return "right caret before widening";
	tCaret = xuiEditGetCaretRect(p->pTag);
	if ( xuiWidgetSetRect(p->pTag, (xui_rect_t){12, 14, 550, 120}) != XUI_OK ||
	     xuiRenderPrepare(p->pContext) != XUI_OK ) return "widening setup";
	tEdit = xuiWidgetGetContentRect(p->pInput);
	if ( xuiEditGetCaretRect(p->pTag).fX <= tCaret.fX ||
	     xuiEditGetCaretRect(p->pTag).fX >= tEdit.fX + tEdit.fW - 4 ||
	     strcmp(xuiTagInputGetText(p->pTag), sLong) != 0 )
		return "widening does not clamp scroll while retaining the draft and caret";
	if ( xuiTagInputSetText(p->pTag, "") != XUI_OK || !tag_composition(p, sLong, 1) ||
	     xuiWidgetSetRect(p->pTag, (xui_rect_t){12, 14, 58, 120}) != XUI_OK ||
	     xuiRenderPrepare(p->pContext) != XUI_OK ) return "resize during IME setup";
	tEdit = xuiWidgetGetContentRect(p->pInput);
	tCaret = xuiEditGetCaretRect(p->pTag);
	if ( tCaret.fX < tEdit.fX + tEdit.fW - 4 || tCaret.fX + tCaret.fW > tEdit.fX + tEdit.fW ||
	     xuiWidgetSetRect(p->pTag, (xui_rect_t){12, 14, 550, 120}) != XUI_OK ||
	     xuiRenderPrepare(p->pContext) != XUI_OK || xuiEditGetCaretRect(p->pTag).fX <= tCaret.fX ||
	     xuiTagInputGetTagCount(p->pTag) != 0 || xuiTagInputGetText(p->pTag)[0] ||
	     !tag_composition(p, sLong, 0) || strcmp(xuiTagInputGetText(p->pTag), sLong) != 0 )
		return "resize moved the marked caret offscreen or modified uncommitted text";
	return NULL;
}

static const char* tag_virtual_dpi(tag_fixture_t* p)
{
	const float scales[] = {1.0f, 1.5f, 2.0f};
	const int left = XUI_POINTER_BUTTON_LEFT;
	if ( xuiWidgetSetRect(p->pTag, (xui_rect_t){12, 14, 95, 170}) != XUI_OK ||
	     xuiTagInputSetText(p->pTag, "draft") != XUI_OK || xuiInputSetSelection(p->pInput, 1, 4) != XUI_OK )
		return "virtual DPI setup";
	for ( size_t dpi = 0; dpi < sizeof(scales) / sizeof(scales[0]); ++dpi ) {
		xui_accessible_node_t node = {.iSize = sizeof(node)};
		xui_rect_t tag, close, world;
		int start, end;
		if ( xuiSetVirtualDpi(p->pContext, scales[dpi]) != XUI_OK ||
		     xuiTagInputAddTag(p->pTag, "A long chip to wrap at each scale") != XUI_OK ||
		     xuiRenderPrepare(p->pContext) != XUI_OK ) return "virtual DPI reflow";
		tag = xuiTagInputGetTagRect(p->pTag, 0);
		close = xuiTagInputGetCloseRect(p->pTag, 0);
		world = xuiWidgetGetWorldRect(p->pTag);
		if ( close.fW <= 0 || close.fH <= 0 || close.fX < tag.fX || close.fY < tag.fY ||
		     close.fX + close.fW > tag.fX + tag.fW || close.fY + close.fH > tag.fY + tag.fH ||
		     xuiTagInputGetInputRect(p->pTag).fY <= tag.fY ||
		     xuiInputGetSelection(p->pInput, &start, &end) != XUI_OK || start != 1 || end != 4 ||
		     strcmp(xuiTagInputGetText(p->pTag), "draft") != 0 ) return "virtual DPI geometry or draft";
		xuiTestRecorderResetTextCounters(&p->hooks);
		for ( int i = 0; i < 64; ++i ) {
			if ( xuiLayout(p->pContext) != XUI_OK ||
			     xuiWidgetGetAccessibleNode(p->pTag, 1, &node) != XUI_OK ||
			     node.tBounds.fX != world.fX + tag.fX || node.tBounds.fY != world.fY + tag.fY ||
			     node.tBounds.fW != tag.fW || node.tBounds.fH != tag.fH ) return "unstable warm accessible bounds";
		}
		int measures = xuiTestRecorderGetTextMeasureCount(&p->hooks);
		printf("tag input virtual DPI: %.0f%%, 64 warm layouts/node queries, %d text measurements\n",
			scales[dpi] * 100.0f, measures);
		if ( measures != 0 ) return "warm layout or accessible queries measured text";
		int x = world.fX + close.fX + close.fW / 2, y = world.fY + close.fY + close.fH / 2;
		if ( xuiInputPointerDown(p->pContext, x, y, left, left) != XUI_OK ||
		     xuiDispatchPendingEvents(p->pContext) != XUI_OK || xuiGetPointerCapture(p->pContext) != p->pTag ||
		     xuiInputPointerUp(p->pContext, x, y, left, 0) != XUI_OK ||
		     xuiDispatchPendingEvents(p->pContext) != XUI_OK || xuiTagInputGetTagCount(p->pTag) != 0 )
			return "virtual DPI close hit";
	}
	return NULL;
}

static const char* tag_accessibility(tag_fixture_t* p)
{
	xui_accessible_node_t tFirst = {.iSize = sizeof(tFirst)};
	xui_accessible_node_t tSecond = {.iSize = sizeof(tSecond)};
	xui_accessible_node_t tAfter = {.iSize = sizeof(tAfter)};
	xui_widget pClip = NULL;

	if ( xuiTagInputAddTag(p->pTag, "same") != XUI_OK || xuiTagInputAddTag(p->pTag, "same") != XUI_OK ||
	     xuiLayout(p->pContext) != XUI_OK || xuiWidgetGetAccessibleNode(p->pTag, 1, &tFirst) != XUI_OK ||
	     xuiWidgetGetAccessibleNode(p->pTag, 2, &tSecond) != XUI_OK ||
	     xuiTagInputRemoveTag(p->pTag, 0) != XUI_OK || xuiLayout(p->pContext) != XUI_OK ||
	     xuiWidgetGetAccessibleNode(p->pTag, 1, &tAfter) != XUI_OK ) return "accessibility setup";
	if ( tAfter.iId != tSecond.iId || tAfter.iId == tFirst.iId ||
	     xuiWidgetPerformAccessibleAction(p->pTag, tFirst.iId, XUI_ACCESSIBLE_ACTION_CLOSE, NULL) != XUI_ERROR_NOT_FOUND )
		return "stale accessible node can remove a different tag";
	if ( xuiWidgetCreate(p->pContext, &pClip) != XUI_OK ||
	     xuiWidgetSetOverflow(pClip, XUI_OVERFLOW_CLIP) != XUI_OK ||
	     xuiWidgetSetRect(pClip, (xui_rect_t){0, 0, 25, 230}) != XUI_OK ||
	     xuiWidgetAddChild(p->pRoot, pClip) != XUI_OK ||
	     xuiWidgetRemoveFromParent(p->pTag) != XUI_OK || xuiWidgetAddChild(pClip, p->pTag) != XUI_OK ||
	     xuiLayout(p->pContext) != XUI_OK || xuiWidgetGetAccessibleNode(p->pTag, 1, &tAfter) != XUI_OK ||
	     tAfter.tBounds.fW <= 0 || tAfter.tBounds.fX + tAfter.tBounds.fW != 25 )
		return "accessible bounds ignore the ancestor clip";
	if ( xuiWidgetSetVisible(p->pTag, 0) != XUI_OK ||
	     xuiWidgetGetAccessibleNode(p->pTag, 1, &tAfter) != XUI_OK ||
	     !(tAfter.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) || tAfter.iActions != 0 ||
	     xuiWidgetPerformAccessibleAction(p->pTag, tAfter.iId, XUI_ACCESSIBLE_ACTION_CLOSE, NULL) != XUI_ERROR_INVALID_ARGUMENT )
		return "hidden tag advertises an unavailable Close action";
	if ( xuiWidgetSetVisible(p->pTag, 1) != XUI_OK ||
	     xuiWidgetPerformAccessibleAction(p->pTag, tAfter.iId, XUI_ACCESSIBLE_ACTION_CLOSE, NULL) != XUI_OK ||
	     xuiTagInputGetTagCount(p->pTag) != 0 ) return "retained node ID no longer works";
	return NULL;
}

static const char* tag_readonly(tag_fixture_t* p)
{
	xui_rect_t t, w;
	if ( xuiTagInputAddTag(p->pTag, "keep") != XUI_OK || xuiLayout(p->pContext) != XUI_OK )
		return "readonly pointer setup";
	t = xuiTagInputGetCloseRect(p->pTag, 0);
	w = xuiWidgetGetWorldRect(p->pTag);
	t.fX += w.fX + 2;
	t.fY += w.fY + 2;
	if ( xuiInputPointerDown(p->pContext, t.fX, t.fY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) != XUI_OK ||
	     xuiDispatchPendingEvents(p->pContext) != XUI_OK || xuiGetPointerCapture(p->pContext) != p->pTag ||
	     xuiEditSetReadonly(p->pTag, 1) != XUI_OK || xuiGetPointerCapture(p->pContext) != NULL ||
	     xuiEditSetReadonly(p->pTag, 0) != XUI_OK ||
	     xuiInputPointerUp(p->pContext, t.fX, t.fY, XUI_POINTER_BUTTON_LEFT, 0) != XUI_OK ||
	     xuiDispatchPendingEvents(p->pContext) != XUI_OK || xuiGetPointerCapture(p->pContext) != NULL ||
	     xuiTagInputGetTagCount(p->pTag) != 1 ) return "switching to readonly during press still removes the tag";
	return NULL;
}

static const char* tag_close_feedback(tag_fixture_t* p)
{
	xui_widget tag = p->pTag;
	xui_context c = p->pContext;
	const int left = XUI_POINTER_BUTTON_LEFT;
	const char* labels[] = {"A", "B"};
	uint32_t hot;
	if ( xuiTagInputSetTags(tag, labels, 2) != XUI_OK || xuiRenderPrepare(c) != XUI_OK ||
	     xuiTagInputGetExtendedColors(tag, NULL, NULL, NULL, NULL, NULL, NULL, NULL, &hot, NULL, NULL) != XUI_OK )
		return "close feedback setup";
	xui_rect_t w = xuiWidgetGetWorldRect(tag), a = xuiTagInputGetCloseRect(tag, 0), b = xuiTagInputGetCloseRect(tag, 1);
	int x = w.fX + a.fX + 2, y = w.fY + a.fY + 2, other = w.fX + b.fX + 2;
	if ( xuiInputPointerDown(c, x, y, left, left) != XUI_OK || xuiDispatchPendingEvents(c) != XUI_OK ||
	     xuiGetPointerCapture(c) != tag || xuiRenderPrepare(c) != XUI_OK ) return "close press";
	xui_surface cache = xuiWidgetGetCacheSurface(tag, xuiWidgetGetStateId(tag));
	if ( !cache || xuiTestSurfaceGetRectFillColorCount(cache, hot) != 1 ) return "missing press highlight";
	xuiTestSurfaceReset(cache);
	if ( xuiInputPointerMove(c, other, y, left) != XUI_OK || xuiDispatchPendingEvents(c) != XUI_OK ||
	     xuiRenderPrepare(c) != XUI_OK ) return "move across close buttons";
	cache = xuiWidgetGetCacheSurface(tag, xuiWidgetGetStateId(tag));
	if ( !cache || xuiTestSurfaceGetRectFillColorCount(cache, hot) ) return "inactive close targets stayed highlighted";
	if ( xuiInputPointerUp(c, other, y, left, 0) != XUI_OK || xuiDispatchPendingEvents(c) != XUI_OK ||
	     xuiRenderPrepare(c) != XUI_OK || xuiTagInputGetTagCount(tag) != 2 ||
	     xuiTestSurfaceGetLastRectFillColorRect(cache, hot).fX != xuiTagInputGetTagRect(tag, 1).fX )
		return "release on sibling changed tags or missed hover";
	return NULL;
}

static const char* tag_escape_close(tag_fixture_t* p)
{
	xui_context c = p->pContext;
	const int left = XUI_POINTER_BUTTON_LEFT;
	if ( xuiTagInputAddTag(p->pTag, "keep") != XUI_OK || xuiTagInputSetText(p->pTag, "draft") != XUI_OK ||
	     xuiSetFocusWidget(c, p->pInput) != XUI_OK || xuiDispatchPendingEvents(c) != XUI_OK ||
	     xuiInputSetSelection(p->pInput, 1, 4) != XUI_OK || xuiRenderPrepare(c) != XUI_OK ) return "Escape setup";
	int start, end;
	xui_rect_t w = xuiWidgetGetWorldRect(p->pTag), r = xuiTagInputGetCloseRect(p->pTag, 0);
	int x = w.fX + r.fX + 2, y = w.fY + r.fY + 2;
	if ( xuiInputPointerDown(c, x, y, left, left) != XUI_OK || xuiDispatchPendingEvents(c) != XUI_OK ||
	     xuiGetPointerCapture(c) != p->pTag || xuiGetFocusWidget(c) != p->pInput ) return "press lost draft focus";
	if ( !tag_key(p, XUI_KEY_ESCAPE) || xuiGetPointerCapture(c) ||
	     xuiInputPointerUp(c, x, y, left, 0) != XUI_OK || xuiDispatchPendingEvents(c) != XUI_OK ||
	     xuiGetFocusWidget(c) != p->pInput || xuiInputGetSelection(p->pInput, &start, &end) != XUI_OK ||
	     start != 1 || end != 4 || xuiTagInputGetTagCount(p->pTag) != 1 || strcmp(xuiTagInputGetText(p->pTag), "draft") )
		return "Escape failed to cancel close independently of the draft";
	return NULL;
}

static const char* tag_missed_release(tag_fixture_t* p)
{
	xui_context context = p->pContext;
	if ( xuiTagInputAddTag(p->pTag, "keep") != XUI_OK || xuiLayout(context) != XUI_OK )
		return "missed-release setup";
	xui_rect_t close = xuiTagInputGetCloseRect(p->pTag, 0);
	xui_rect_t world = xuiWidgetGetWorldRect(p->pTag);
	int x = world.fX + close.fX + close.fW / 2;
	int y = world.fY + close.fY + close.fH / 2;
	const int left = XUI_POINTER_BUTTON_LEFT;
	if ( xuiInputPointerDown(context, x, y, left, left) != XUI_OK ||
	     xuiDispatchPendingEvents(context) != XUI_OK || xuiGetPointerCapture(context) != p->pTag )
		return "close press failed to capture";
	if ( xuiInputPointerMove(context, x, y, 0) != XUI_OK || xuiDispatchPendingEvents(context) != XUI_OK )
		return "move reporting no buttons failed";
	int bReleased = xuiGetPointerCapture(context) == NULL;
	if ( xuiInputPointerUp(context, x, y, left, 0) != XUI_OK || xuiDispatchPendingEvents(context) != XUI_OK ||
	     xuiTagInputGetTagCount(p->pTag) != 1 || !bReleased )
		return "late mouse-up activated a press whose button was already released";
	if ( xuiInputPointerDown(context, x, y, left, left) != XUI_OK ||
	     xuiDispatchPendingEvents(context) != XUI_OK || xuiGetPointerCapture(context) != p->pTag ||
	     xuiInputPointerUp(context, x, y, left, 0) != XUI_OK || xuiDispatchPendingEvents(context) != XUI_OK ||
	     xuiTagInputGetTagCount(p->pTag) != 0 || xuiGetPointerCapture(context) != NULL )
		return "fresh click failed after canceling the stale press";
	return NULL;
}

typedef struct tag_drag_case_t {
	tag_fixture_t* fixture;
	xui_data_object data;
	int leaves;
	int mode;
	int limit_status;
	int retired;
} tag_drag_case_t;

static void tag_drag_retired(void* user)
{
	++((tag_drag_case_t*)user)->retired;
}

static int tag_drag_event(xui_widget widget, const xui_event_t* event, void* user)
{
	tag_drag_case_t* t = user;
	if ( event->pTarget != widget ) return XUI_OK;
	if ( event->iType == XUI_EVENT_DRAG_BEGIN )
		return xuiDragBegin(t->fixture->pContext, widget, t->data, XUI_DRAG_EFFECT_COPY, XUI_DRAG_EFFECT_COPY);
	if ( event->iType == XUI_EVENT_DRAG_LEAVE ) {
		++t->leaves;
		if ( t->mode >= 3 && t->mode <= 5 ) return xuiWidgetDestroyChecked(t->fixture->pTag);
		if ( t->mode == 6 ) {
			t->limit_status = xuiTagInputSetMaxTags(t->fixture->pTag, 3);
			return t->limit_status;
		}
		if ( t->mode == 7 ) {
			t->limit_status = xuiTagInputSetMaxLength(t->fixture->pTag, 3);
			return t->limit_status;
		}
		return xuiTagInputRemoveTag(t->fixture->pTag, 0);
	}
	return XUI_OK;
}

static const char* tag_capture_change(tag_fixture_t* p, int mode)
{
	const char* tags[] = {"Alpha", "Bravo", "Charlie"};
	tag_drag_case_t t = {.fixture = p, .mode = mode, .limit_status = XUI_ERROR_INVALID_STATE};
	xui_lifetime_link_t watch = {0};
	xui_widget other = NULL;
	xui_context context = p->pContext;
	const int left = XUI_POINTER_BUTTON_LEFT;
	const char* error = "capture fixture setup";
	if ( xuiTagInputSetTags(p->pTag, tags, 3) != XUI_OK ||
	     xuiWidgetCreate(context, &other) != XUI_OK || xuiWidgetAddChild(p->pRoot, other) != XUI_OK ||
	     xuiWidgetSetRect(other, (xui_rect_t){380, 60, 110, 80}) != XUI_OK || xuiLayout(context) != XUI_OK )
		goto done;
	if ( mode > 0 && (xuiDataObjectCreateOwned(&t.data) != XUI_OK ||
	     xuiWidgetSetDragEnabled(p->pTag, 1) != XUI_OK || xuiWidgetSetDropEnabled(other, 1) != XUI_OK ||
	     xuiWidgetSetEventHandler(p->pTag, XUI_EVENT_DRAG_BEGIN, tag_drag_event, &t) != XUI_OK ||
	     xuiWidgetSetEventHandler(other, XUI_EVENT_DRAG_LEAVE, tag_drag_event, &t) != XUI_OK) ) goto done;
	if ( mode >= 3 && mode <= 5 && xuiWidgetLifetimeWatch(p->pTag, &watch, tag_drag_retired, &t) != XUI_OK ) goto done;
	xui_rect_t close = xuiTagInputGetCloseRect(p->pTag, 1), world = xuiWidgetGetWorldRect(p->pTag);
	int x = world.fX + close.fX + close.fW / 2, y = world.fY + close.fY + close.fH / 2;
	if ( xuiInputPointerDown(context, x, y, left, left) != XUI_OK ||
	     xuiDispatchPendingEvents(context) != XUI_OK || xuiGetPointerCapture(context) != p->pTag ) goto done;
	if ( mode == 0 ) {
		error = "old release removed a tag or disturbed the new capture";
		if ( xuiInputPointerUp(context, x, y, left, 0) == XUI_OK &&
		     xuiSetPointerCapture(context, other) == XUI_OK && xuiDispatchPendingEvents(context) == XUI_OK &&
		     xuiGetPointerCapture(context) == other && xuiTagInputGetTagCount(p->pTag) == 3 ) error = NULL;
		goto done;
	}
	error = "drag leave fixture did not begin a transfer";
	if ( xuiInputPointerMove(context, 410, 90, left) != XUI_OK || xuiDispatchPendingEvents(context) != XUI_OK ||
	     !xuiDragIsActive(context) ) goto done;
	if ( mode == 1 ) {
		/* Direct dispatch lets the control's capture release trigger the synchronous DragLeave. */
		xui_event_t up = {.iSize = sizeof(up), .iType = XUI_EVENT_POINTER_UP, .pTarget = p->pTag,
			.fX = x, .fY = y, .iButton = left, .iPointerId = XUI_POINTER_ID_MOUSE,
			.iPointerType = XUI_POINTER_TYPE_MOUSE};
		error = "old pointer release removed the chip now occupying the captured slot";
		if ( xuiDispatchEvent(context, &up) != XUI_OK || xuiDispatchPendingEvents(context) != XUI_OK ||
		     t.leaves != 1 || xuiGetPointerCapture(context) != NULL ||
		     xuiTagInputGetTagCount(p->pTag) != 2 || strcmp(xuiTagInputGetTag(p->pTag, 0), "Bravo") != 0 ||
		     strcmp(xuiTagInputGetTag(p->pTag, 1), "Charlie") != 0 ) goto done;
	} else if ( mode == 2 ) {
		error = "explicit removes follow an obsolete index through synchronous DragLeave";
		if ( xuiTagInputRemoveTag(p->pTag, 1) != XUI_OK || xuiDispatchPendingEvents(context) != XUI_OK ||
		     t.leaves != 1 || xuiGetPointerCapture(context) != NULL ||
		     xuiTagInputGetTagCount(p->pTag) != 1 || strcmp(xuiTagInputGetTag(p->pTag, 0), "Charlie") != 0 )
			goto done;
	} else if ( mode <= 5 ) {
		int result;
		if ( mode == 3 ) result = xuiTagInputClearTags(p->pTag);
		else if ( mode == 4 ) result = xuiTagInputSetTags(p->pTag, tags, 2);
		else result = xuiTagInputSetMaxLength(p->pTag, 2);
		printf("tag input capture teardown: mode=%d leaves=%d retired=%d status=%d\n",
			mode, t.leaves, t.retired, result);
		error = "tag setter continued after synchronous retirement";
		if ( t.leaves != 1 || t.retired != 1 || result != XUI_ERROR_NOT_FOUND ||
		     xuiDispatchPendingEvents(context) != XUI_OK || xuiGetPointerCapture(context) != NULL ) goto done;
	} else {
		const char* replacement[] = {"Delta", "Echo", "Foxtrot", "Golf"};
		int result = xuiTagInputSetTags(p->pTag, replacement, mode == 6 ? 4 : 2);
		int count = xuiTagInputGetTagCount(p->pTag);
		const char* first = xuiTagInputGetTag(p->pTag, 0);
		printf("tag input capture limit: mode=%d leaves=%d status=%d count=%d first=%s\n",
			mode, t.leaves, result, count, first ? first : "(none)");
		error = "limit change did not complete during capture release";
		if ( t.leaves != 1 || t.limit_status != XUI_OK || xuiGetPointerCapture(context) != NULL ) goto done;
		if ( mode == 6 ) {
			error = "replacement exceeded the new tag count limit";
			if ( result != XUI_ERROR_BUFFER_TOO_SMALL || xuiTagInputGetMaxTags(p->pTag) != 3 ||
			     count != 3 || strcmp(first, "Alpha") != 0 || xuiTagInputGetChangeCount(p->pTag) != 1 ) goto done;
		} else {
			error = "replacement ignored the new byte limit";
			if ( result != XUI_OK || xuiTagInputGetMaxLength(p->pTag) != 3 || count != 2 ||
			     strcmp(first, "Del") != 0 || strcmp(xuiTagInputGetTag(p->pTag, 1), "Ech") != 0 ||
			     xuiTagInputGetChangeCount(p->pTag) != 3 ) goto done;
		}
	}
	error = NULL;
done:
	xuiLifetimeUnwatch(&watch);
	if ( t.data != NULL ) {
		(void)xuiDragCancel(context);
		xuiDataObjectRelease(t.data);
	}
	return error;
}

static const char* tag_capture_transfer(tag_fixture_t* p) { return tag_capture_change(p, 0); }
static const char* tag_close_reentry(tag_fixture_t* p) { return tag_capture_change(p, 1); }
static const char* tag_remove_reentry(tag_fixture_t* p) { return tag_capture_change(p, 2); }
static const char* tag_clear_retired(tag_fixture_t* p) { return tag_capture_change(p, 3); }
static const char* tag_set_retired(tag_fixture_t* p) { return tag_capture_change(p, 4); }
static const char* tag_limit_retired(tag_fixture_t* p) { return tag_capture_change(p, 5); }
static const char* tag_count_limit_reentry(tag_fixture_t* p) { return tag_capture_change(p, 6); }
static const char* tag_byte_limit_reentry(tag_fixture_t* p) { return tag_capture_change(p, 7); }

static const char* tag_damage_fault(tag_fixture_t* p, int mode)
{
	const char* replacement[] = {"Round 52 replacement", "Second"};
	xui_accessible_node_t before = {.iSize = sizeof(before)}, after = {.iSize = sizeof(after)};
	xui_rect_t oldRect, rect;
	xallocationbudget* budget = NULL;
	xallocationscope scope = {0};
	int changes = 0;
	int result, start, end;
	int count;
	const char* first;
	int clipped = mode == 6;
	if ( (clipped && xuiWidgetSetRect(p->pTag, (xui_rect_t){12, 14, 58, 30}) != XUI_OK) ||
	     xuiTagInputAddTag(p->pTag, "Original") != XUI_OK ||
	     xuiTagInputSetText(p->pTag, "draft") != XUI_OK ||
	     xuiInputSetSelection(p->pInput, 1, 4) != XUI_OK ||
	     xuiTagInputSetChange(p->pTag, __xuiTagInputChanged, &changes) != XUI_OK ||
	     xuiLayout(p->pContext) != XUI_OK ||
	     xuiWidgetGetAccessibleNode(p->pTag, 1, &before) != XUI_OK ) return "damage fault setup";
	oldRect = xuiTagInputGetCloseRect(p->pTag, 0);
	xuiClearDamage(p->pContext);
	/* Fill the fresh context's inline damage list with non-touching points outside TagInput. */
	for ( int i = 0; i < 8 - clipped; ++i ) {
		if ( xuiInvalidateRect(p->pContext, (xui_rect_i_t){500, 10 + 4 * i, 1, 1}) != XUI_OK )
			return "damage fault fill";
	}
	if ( clipped ) {
		xui_rect_t owner = xuiWidgetGetWorldRect(p->pTag), input = xuiWidgetGetWorldRect(p->pInput);
		if ( input.fY <= owner.fY + owner.fH ||
		     xuiInvalidateRect(p->pContext, (xui_rect_i_t){(int)owner.fX + 1, (int)owner.fY + 1, 1, 1}) != XUI_OK )
			return "expected disjoint owner and wrapped editor bounds";
	}
	/* Admit the prepared strings, but not the 16-rectangle damage buffer. */
	size_t bytes = mode == 3 ? sizeof("Round 52 replacement") + sizeof("Second") :
		(mode == 0 ? sizeof("New") : (mode == 4 || clipped ? sizeof("draft") : 1u));
	if ( xuiGetDamageRects(p->pContext, NULL, 0) != 8 || !xrtAllocationBudgetCreate(bytes, &budget) )
		return "damage fault budget setup";
	if ( !xrtAllocationBudgetEnter(budget, &scope) ) {
		xrtAllocationBudgetFree(budget);
		return "damage fault budget enter";
	}
	if ( mode == 0 ) result = xuiTagInputAddTag(p->pTag, "New");
	else if ( mode == 1 ) result = xuiTagInputRemoveTag(p->pTag, 0);
	else if ( mode == 2 ) result = xuiTagInputClearTags(p->pTag);
	else if ( mode == 3 ) result = xuiTagInputSetTags(p->pTag, replacement, 2);
	else if ( mode == 4 || clipped ) result = xuiTagInputCommit(p->pTag);
	else result = xuiTagInputSetMaxLength(p->pTag, 2);
	(void)xrtAllocationBudgetLeave(&scope);
	xrtAllocationBudgetFree(budget);
	count = xuiTagInputGetTagCount(p->pTag);
	first = xuiTagInputGetTag(p->pTag, 0);
	printf("tag input damage failure: mode=%d status=%d count=%d first=%s draft=%s callbacks=%d\n",
		mode, result, count, first ? first : "(none)", xuiTagInputGetText(p->pTag), changes);
	if ( clipped ) {
		if ( result != XUI_OK || count != 2 || strcmp(xuiTagInputGetTag(p->pTag, 1), "draft") != 0 ||
		     *xuiTagInputGetText(p->pTag) || changes != 1 || xuiGetDamageRects(p->pContext, NULL, 0) != 8 )
			return "commit did not cover its disjoint editor damage";
		return NULL;
	}
	rect = xuiTagInputGetCloseRect(p->pTag, 0);
	if ( result != XUI_ERROR_OUT_OF_MEMORY || count != 1 || strcmp(first, "Original") != 0 ||
	     strcmp(xuiTagInputGetText(p->pTag), "draft") != 0 || changes != 0 ||
	     xuiTagInputGetChangeCount(p->pTag) != 1 || xuiTagInputGetMaxLength(p->pTag) != 0 ||
	     xuiInputGetSelection(p->pInput, &start, &end) != XUI_OK || start != 1 || end != 4 ||
	     xuiWidgetGetAccessibleNode(p->pTag, 1, &after) != XUI_OK || after.iId != before.iId ||
	     rect.fX != oldRect.fX || rect.fY != oldRect.fY || rect.fW != oldRect.fW || rect.fH != oldRect.fH ||
	     xuiGetDamageRects(p->pContext, NULL, 0) != 8 ) return "repaint OOM changed tags, draft, geometry or identity";
	xuiClearDamage(p->pContext);
	if ( mode == 0 ) result = xuiTagInputAddTag(p->pTag, "New");
	else if ( mode == 1 ) result = xuiTagInputRemoveTag(p->pTag, 0);
	else if ( mode == 2 ) result = xuiTagInputClearTags(p->pTag);
	else if ( mode == 3 ) result = xuiTagInputSetTags(p->pTag, replacement, 2);
	else if ( mode == 4 ) result = xuiTagInputCommit(p->pTag);
	else result = xuiTagInputSetMaxLength(p->pTag, 2);
	count = xuiTagInputGetTagCount(p->pTag);
	if ( result != XUI_OK || changes != 1 || xuiTagInputGetChangeCount(p->pTag) != 2 ||
	     count != (mode == 1 || mode == 2 ? 0 : (mode == 5 ? 1 : 2)) ||
	     (mode == 4 && (strcmp(xuiTagInputGetTag(p->pTag, 1), "draft") != 0 || *xuiTagInputGetText(p->pTag))) ||
	     (mode == 5 && (strcmp(xuiTagInputGetTag(p->pTag, 0), "Or") != 0 ||
	       strcmp(xuiTagInputGetText(p->pTag), "dr") != 0 || xuiTagInputGetMaxLength(p->pTag) != 2)) )
		return "retry did not apply exactly one mutation";
	return NULL;
}

static const char* tag_add_damage(tag_fixture_t* p) { return tag_damage_fault(p, 0); }
static const char* tag_remove_damage(tag_fixture_t* p) { return tag_damage_fault(p, 1); }
static const char* tag_clear_damage(tag_fixture_t* p) { return tag_damage_fault(p, 2); }
static const char* tag_replace_damage(tag_fixture_t* p) { return tag_damage_fault(p, 3); }
static const char* tag_commit_damage(tag_fixture_t* p) { return tag_damage_fault(p, 4); }
static const char* tag_length_damage(tag_fixture_t* p) { return tag_damage_fault(p, 5); }
static const char* tag_clipped_edit_damage(tag_fixture_t* p) { return tag_damage_fault(p, 6); }

typedef struct tag_rewrite_t {
	int iCalls, iStatus, bSawConsumed;
	const char* sReplacement;
} tag_rewrite_t;

static void tag_rewrite(xui_widget pWidget, int iCount, void* pUser)
{
	tag_rewrite_t* p = (tag_rewrite_t*)pUser;
	(void)iCount;
	p->iCalls++;
	p->bSawConsumed = strcmp(xuiTagInputGetText(pWidget), "first") != 0;
	p->iStatus = xuiTagInputSetText(pWidget, p->sReplacement ? p->sReplacement : "callback draft");
}

static const char* tag_commit_reentry(tag_fixture_t* p)
{
	tag_rewrite_t t = {0};
	if ( xuiTagInputSetChange(p->pTag, tag_rewrite, &t) != XUI_OK ||
	     xuiTagInputSetText(p->pTag, "first") != XUI_OK || xuiTagInputCommit(p->pTag) != XUI_OK ||
	     t.iCalls != 1 || t.iStatus != XUI_OK || !t.bSawConsumed ||
	     strcmp(xuiTagInputGetText(p->pTag), "callback draft") != 0 )
		return "explicit Commit reentry observed or overwrote the old draft";
	return NULL;
}

static const char* tag_delimiter_reentry(tag_fixture_t* p)
{
	tag_rewrite_t t = {0};
	if ( xuiTagInputSetChange(p->pTag, tag_rewrite, &t) != XUI_OK ||
	     xuiTestRecorderSetClipboardText(&p->hooks, "first;stale;tail") != XUI_OK ||
	     xuiEditPaste(p->pTag) != XUI_OK || t.iCalls != 1 || t.iStatus != XUI_OK ||
	     strcmp(xuiTagInputGetText(p->pTag), "callback draft") != 0 ||
	     xuiTagInputGetTagCount(p->pTag) != 1 || strcmp(xuiTagInputGetTag(p->pTag, 0), "first") != 0 )
		return "delimited change callback was locked out or replayed a stale remainder";
	t = (tag_rewrite_t){.sReplacement = "stale;tail"};
	if ( xuiTagInputClearTags(p->pTag) != XUI_OK || xuiTagInputSetText(p->pTag, "") != XUI_OK ||
	     xuiEditPaste(p->pTag) != XUI_OK || t.iCalls != 2 || t.iStatus != XUI_OK ||
	     strcmp(xuiTagInputGetText(p->pTag), "stale;tail") != 0 || xuiTagInputGetTagCount(p->pTag) != 1 )
		return "delimited reentry ignored an explicit write of identical remainder bytes";
	if ( xuiTagInputSetChange(p->pTag, NULL, NULL) != XUI_OK || xuiTagInputSetText(p->pTag, "") != XUI_OK ||
	     xuiTestRecorderSetClipboardText(&p->hooks, ",;  ,raw;  ; , next,  tail") != XUI_OK ||
	     xuiInputPaste(p->pInput) != XUI_OK || xuiUpdate(p->pContext, 0) != XUI_OK ||
	     xuiTagInputGetTagCount(p->pTag) != 3 || strcmp(xuiTagInputGetTag(p->pTag, 1), "raw") != 0 ||
	     strcmp(xuiTagInputGetTag(p->pTag, 2), "next") != 0 || strcmp(xuiTagInputGetText(p->pTag), "  tail") != 0 )
		return "direct child paste was not reconciled on the UI update";
	return NULL;
}

typedef struct tag_disable_on_change_t {
	xui_widget pDisabled;
	int iCalls, iStatus;
} tag_disable_on_change_t;

static void tag_disable_on_change(xui_widget pWidget, int iCount, void* pUser)
{
	tag_disable_on_change_t* p = (tag_disable_on_change_t*)pUser;
	(void)pWidget;
	(void)iCount;
	if ( ++p->iCalls == 1 ) p->iStatus = xuiWidgetSetEnabled(p->pDisabled, 0);
}

static const char* tag_disable_during_paste(tag_fixture_t* p)
{
	tag_disable_on_change_t t = {.pDisabled = p->pRoot};
	if ( xuiTagInputSetChange(p->pTag, tag_disable_on_change, &t) != XUI_OK ||
	     xuiTestRecorderSetClipboardText(&p->hooks, "first;second;tail") != XUI_OK ||
	     xuiEditPaste(p->pTag) != XUI_OK || t.iStatus != XUI_OK ||
	     xuiWidgetGetEffectiveEnabled(p->pTag) )
		return "disable from the change callback failed";
	if ( t.iCalls != 1 || xuiTagInputGetTagCount(p->pTag) != 1 ||
	     strcmp(xuiTagInputGetTag(p->pTag, 0), "first") != 0 ||
	     strcmp(xuiTagInputGetText(p->pTag), "second;tail") != 0 )
		return "paste continued committing tags after effective disable";
	if ( xuiWidgetSetEnabled(p->pRoot, 1) != XUI_OK || xuiUpdate(p->pContext, 0) != XUI_OK ||
	     t.iCalls != 1 || strcmp(xuiTagInputGetText(p->pTag), "second;tail") != 0 )
		return "re-enabling silently resumed the interrupted paste";
	return NULL;
}

static const char* tag_byte_limit(tag_fixture_t* p)
{
	if ( xuiTagInputSetMaxLength(p->pTag, 3) != XUI_OK || xuiLayout(p->pContext) != XUI_OK ||
	     xuiSetFocusWidget(p->pContext, p->pInput) != XUI_OK || xuiTagInputSetText(p->pTag, "ABC") != XUI_OK ||
	     xuiInputText(p->pContext, ';') != XUI_OK || xuiDispatchPendingEvents(p->pContext) != XUI_OK ||
	     xuiTagInputGetTagCount(p->pTag) != 1 || strcmp(xuiTagInputGetTag(p->pTag, 0), "ABC") != 0 ||
	     xuiTagInputGetText(p->pTag)[0] ) return "separator cannot commit a draft exactly at its byte limit";
	return NULL;
}

typedef struct tag_owner_t {
	size_t iRefs;
	int iCalls;
	int iUnbindStatus;
	int bRetainedDuringCall;
	xui_context* ppContext;
} tag_owner_t;

static bool tag_owner_count(const void* pRaw, size_t* pCount)
{
	*pCount = ((const tag_owner_t*)pRaw)->iRefs;
	return true;
}

static bool tag_owner_trace(const void* pRaw, xrtownershipvisitor onVisit, void* pUser)
{
	(void)pRaw;
	(void)onVisit;
	(void)pUser;
	return true;
}

static bool tag_owner_hold(const void* pRaw)
{
	++((tag_owner_t*)pRaw)->iRefs;
	return true;
}

static bool tag_owner_drop(const void* pRaw)
{
	--((tag_owner_t*)pRaw)->iRefs;
	return true;
}

static void tag_close_context(xui_widget pWidget, int iCount, void* pUser)
{
	tag_owner_t* p = (tag_owner_t*)pUser;
	xui_context pContext = *p->ppContext;
	(void)iCount;
	p->iCalls++;
	p->iUnbindStatus = xuiTagInputSetChange(pWidget, NULL, NULL);
	*p->ppContext = NULL;
	xuiDestroy(pContext);
	p->bRetainedDuringCall = p->iRefs > 1;
}

static const char* tag_owned_lifetime(tag_fixture_t* p)
{
	static const xrtownershipops tOps = {tag_owner_count, tag_owner_trace};
	tag_owner_t t = {.iRefs = 1, .ppContext = &p->pContext};
	xui_callback_owner_t tOwner = {{&t, &tOps}, tag_owner_hold, tag_owner_drop};
	int iRet;
	if ( xuiTestRecorderSetClipboardText(&p->hooks, "first;never;tail") != XUI_OK ||
	     xuiTagInputSetChangeOwned(p->pTag, tag_close_context, &t, &tOwner) != XUI_OK )
		return "owned callback setup";
	iRet = xuiEditPaste(p->pTag);
	if ( p->pContext != NULL ) {
		(void)xuiTagInputSetChange(p->pTag, NULL, NULL);
		return "owned callback did not close context";
	}
	if ( iRet != XUI_OK || t.iCalls != 1 || t.iUnbindStatus != XUI_OK ||
	     !t.bRetainedDuringCall || t.iRefs != 1 )
		return "owned callback was not pinned exactly through its return";
	return NULL;
}

static int tag_regressions(const char* sFilter)
{
	static const struct { const char* sName; const char* (*test)(tag_fixture_t*); } arr[] = {
		{"paint", tag_paint}, {"ime", tag_ime}, {"geometry", tag_geometry}, {"reflow", tag_reflow}, {"virtual-dpi", tag_virtual_dpi}, {"accessibility", tag_accessibility},
		{"close-feedback", tag_close_feedback}, {"escape-close", tag_escape_close},
		{"readonly", tag_readonly}, {"missed-release", tag_missed_release}, {"commit-reentry", tag_commit_reentry},
		{"capture-transfer", tag_capture_transfer}, {"close-reentry", tag_close_reentry}, {"remove-reentry", tag_remove_reentry},
		{"clear-retired", tag_clear_retired}, {"set-retired", tag_set_retired}, {"limit-retired", tag_limit_retired},
		{"count-limit-reentry", tag_count_limit_reentry}, {"byte-limit-reentry", tag_byte_limit_reentry},
		{"add-damage", tag_add_damage}, {"remove-damage", tag_remove_damage}, {"clear-damage", tag_clear_damage},
		{"replace-damage", tag_replace_damage}, {"commit-damage", tag_commit_damage}, {"length-damage", tag_length_damage},
		{"clipped-edit-damage", tag_clipped_edit_damage},
		{"delimiter-reentry", tag_delimiter_reentry}, {"disable-during-paste", tag_disable_during_paste},
		{"keyboard-context-menu", tag_keyboard_context_menu}, {"byte-limit", tag_byte_limit},
		{"owned-lifetime", tag_owned_lifetime}
	};
	int iFailed = 0;
	int iRan = 0;
	for ( size_t i = 0; i < sizeof(arr) / sizeof(arr[0]); ++i ) {
		tag_fixture_t t = {0};
		const char* sError;
		if ( sFilter != NULL && strcmp(sFilter, "audit") != 0 && strcmp(sFilter, arr[i].sName) != 0 ) continue;
		iRan++;
		sError = tag_fixture_init(&t) ? arr[i].test(&t) : "fixture creation failed";
		if ( t.pContext != NULL ) xuiDestroy(t.pContext);
		if ( t.pFont != NULL ) t.hooks.hooks.fontDestroy(&t.hooks.hooks, t.pFont);
		printf("tag_input %s: %s\n", arr[i].sName, sError != NULL ? sError : "passed");
		if ( sError != NULL ) iFailed = 1;
	}
	return iFailed || !iRan;
}

int main(int argc, char** argv)
{
	xui_test_recorder_t tState;
	xui_tag_input_edit_t tEdit;
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pTagInput;
	xui_widget pInput;
	xui_widget pProbe;
	xui_widget pProbeInput;
	xui_surface pTarget;
	xui_font pFont;
	xui_tag_input_desc_t tDesc;
	xui_accessible_node_t tNode;
	const char* arrTags[2];
	const char* arrLongTags[1];
	const char* arrMixedTags[4];
	xui_rect_t tRect;
	xui_rect_t tClose;
	xui_rect_i_t tFullRect;
	float fBorderWidth;
	float fTagHeight;
	float fReadBorderWidth;
	float fReadTagHeight;
	int iChanged;
	int iDestroyCount;
	int iFailed;
	int iRet;

	if ( argc > 1 ) return tag_regressions(argv[1]);
	if ( tag_regressions(NULL) != 0 ) return 1;
	pContext = NULL;
	pRoot = NULL;
	pTagInput = NULL;
	pInput = NULL;
	pProbe = NULL;
	pProbeInput = NULL;
	pTarget = NULL;
	pFont = NULL;
	iChanged = 0;
	iDestroyCount = 0;
	iFailed = 0;
	memset(&tEdit, 0, sizeof(tEdit));
	xuiTestRecorderInit(&tState);

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && pContext != NULL, "context create");
	iRet = xuiTestRecord(pContext, &tState.hooks);
	XUI_TEST_CHECK(iRet == XUI_OK, "proxy set");
	iRet = xuiInputViewport(pContext, 360.0f, 120.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "input viewport");
	iRet = tState.hooks.fontLoadMemory(&tState.hooks, &pFont, "font", 4, 16.0f, XUI_FONT_FORMAT_TTF);
	XUI_TEST_CHECK(iRet == XUI_OK && pFont != NULL, "font create");
	iRet = xuiSetDefaultFont(pContext, pFont);
	XUI_TEST_CHECK(iRet == XUI_OK, "default font");

	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK && pRoot != NULL, "root create");
	xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 360.0f, 120.0f});
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "root set");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.fTagHeight = NAN;
	pProbe = pRoot;
	iRet = xuiTagInputCreate(pContext, &pProbe, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pProbe == NULL,
		"invalid metrics clear create output");
	pProbe = pRoot;
	iRet = xuiTagInputCreate(NULL, &pProbe, NULL);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pProbe == NULL,
		"invalid context clears create output");
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.iTagCount = 1;
	pProbe = pRoot;
	iRet = xuiTagInputCreate(pContext, &pProbe, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pProbe == NULL,
		"tag array required for descriptor count");
	tDesc.ppTags = arrTags;
	tDesc.iTagCount = 2;
	tDesc.iMaxTags = 1;
	pProbe = pRoot;
	iRet = xuiTagInputCreate(pContext, &pProbe, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pProbe == NULL,
		"descriptor count respects max tags");
	tDesc.iTagCount = 0;
	tDesc.iMaxTags = XUI_TAG_INPUT_TAG_CAPACITY + 1;
	pProbe = pRoot;
	iRet = xuiTagInputCreate(pContext, &pProbe, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pProbe == NULL,
		"descriptor rejects unsupported max tags");
	arrLongTags[0] = "abcdef";
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.ppTags = arrLongTags;
	tDesc.iTagCount = 1;
	tDesc.iMaxLength = 3;
	iRet = xuiTagInputCreate(pContext, &pProbe, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pProbe != NULL &&
		strcmp(xuiTagInputGetTag(pProbe, 0), "abc") == 0,
		"descriptor tags respect max length");
	arrLongTags[0] = "\x41\xE4\xB8\xAD\x42";
	iRet = xuiTagInputSetTags(pProbe, arrLongTags, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTagInputGetTag(pProbe, 0), "A") == 0,
		"tag truncation preserves utf8 boundary");
	arrLongTags[0] = "e\xCC\x81X";
	iRet = xuiTagInputSetTags(pProbe, arrLongTags, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTagInputGetTag(pProbe, 0), "e\xCC\x81") == 0,
		"tag truncation preserves combining grapheme at exact limit");
	iRet = xuiTagInputSetMaxLength(pProbe, 2);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTagInputGetTagCount(pProbe) == 0,
		"tag truncation removes grapheme that cannot fit byte limit");
	xuiWidgetDestroy(pProbe);
	pProbe = NULL;

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	arrLongTags[0] = "Original";
	tDesc.ppTags = arrLongTags;
	tDesc.iTagCount = 1;
	iRet = xuiTagInputCreate(pContext, &pProbe, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pProbe != NULL, "set tags oom create");
	XUI_TEST_CHECK(__xuiTagInputSetTagsOomPreserves(pProbe),
		"set tags oom preserves existing tags");
	xuiWidgetDestroy(pProbe);
	pProbe = NULL;

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.iMaxTags = 1;
	iRet = xuiTagInputCreate(pContext, &pProbe, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pProbe != NULL, "limited paste create");
	iRet = xuiWidgetAddChild(pRoot, pProbe);
	XUI_TEST_CHECK(iRet == XUI_OK, "limited paste attach");
	pProbeInput = xuiTagInputGetInputWidget(pProbe);
	XUI_TEST_CHECK(pProbeInput != NULL, "limited paste input");
	iRet = xuiTestRecorderSetClipboardText(&tState, "One,Two,");
	if ( iRet == XUI_OK ) iRet = xuiEditPaste(pProbe);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTagInputGetTagCount(pProbe) == 1 &&
		strcmp(xuiTagInputGetTag(pProbe, 0), "One") == 0 &&
		strcmp(xuiTagInputGetText(pProbe), "Two") == 0,
		"limited paste removes committed prefix and preserves pending tag");
	iRet = xuiTagInputRemoveTag(pProbe, 0);
	if ( iRet == XUI_OK ) iRet = xuiTagInputCommit(pProbe);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTagInputGetTagCount(pProbe) == 1 &&
		strcmp(xuiTagInputGetTag(pProbe, 0), "Two") == 0 &&
		strcmp(xuiTagInputGetText(pProbe), "") == 0,
		"pending pasted tag remains committable after capacity frees");
	xuiWidgetDestroy(pProbe);
	pProbe = NULL;

	arrTags[0] = "Tag1";
	arrTags[1] = "Tag2";
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.ppTags = arrTags;
	tDesc.iTagCount = 2;
	tDesc.sPlaceholder = "Please input";
	tDesc.pFont = pFont;
	tDesc.iMaxTags = 8;
	iRet = xuiTagInputCreate(pContext, &pTagInput, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pTagInput != NULL, "taginput create");
	XUI_TEST_CHECK(xuiTagInputGetTagCount(pTagInput) == 2, "initial count");
	XUI_TEST_CHECK(strcmp(xuiTagInputGetTag(pTagInput, 0), "Tag1") == 0, "initial tag");
	XUI_TEST_CHECK(strcmp(xuiTagInputGetPlaceholder(pTagInput), "Please input") == 0, "placeholder");
	XUI_TEST_CHECK(xuiWidgetGetCacheStateCount(pTagInput) == 4, "cache states");
	iRet = xuiWidgetSetRect(pTagInput, (xui_rect_t){10.0f, 10.0f, 320.0f, 38.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "taginput rect");
	iRet = xuiTagInputSetChange(pTagInput, __xuiTagInputChanged, &iChanged);
	XUI_TEST_CHECK(iRet == XUI_OK, "change callback");
	iRet = xuiWidgetAddChild(pRoot, pTagInput);
	XUI_TEST_CHECK(iRet == XUI_OK, "add taginput");
	pInput = xuiTagInputGetInputWidget(pTagInput);
	XUI_TEST_CHECK(pInput != NULL, "input child");
	iRet = xuiTagInputGetVisualMetrics(pTagInput, &fBorderWidth, &fTagHeight);
	XUI_TEST_CHECK(iRet == XUI_OK, "read visual metrics");
	iRet = xuiTagInputSetVisualMetrics(pTagInput, NAN, fTagHeight);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject nan border width");
	iRet = xuiTagInputSetVisualMetrics(pTagInput, fBorderWidth, INFINITY);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "reject infinite tag height");
	iRet = xuiTagInputGetVisualMetrics(pTagInput, &fReadBorderWidth, &fReadTagHeight);
	XUI_TEST_CHECK(iRet == XUI_OK && fReadBorderWidth == fBorderWidth && fReadTagHeight == fTagHeight,
		"invalid metrics preserve state");
	iRet = xuiTagInputSetVisualMetrics(pTagInput, fBorderWidth, 23.5f);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	tRect = xuiTagInputGetTagRect(pTagInput, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && tRect.fH == 24,
		"fractional tag height preserves rounded pixel bounds");
	iRet = xuiTagInputSetVisualMetrics(pTagInput, fBorderWidth, fTagHeight);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore visual metrics");
	iRet = xuiTagInputSetTags(pTagInput, NULL, 1);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && xuiTagInputGetTagCount(pTagInput) == 2,
		"invalid tag array preserves state");

	iRet = xuiTestSurfaceCreate(&tState, &pTarget, 360, 120, XUI_SURFACE_USAGE_TARGET);
	XUI_TEST_CHECK(iRet == XUI_OK && pTarget != NULL, "target create");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout");
	tRect = xuiTagInputGetInputRect(pTagInput);
	XUI_TEST_CHECK(tRect.fW >= 72.0f && tRect.fH > 0.0f, "input rect");
	tClose = xuiTagInputGetCloseRect(pTagInput, 0);
	XUI_TEST_CHECK(tClose.fW > 0.0f && tClose.fH > 0.0f, "close rect");
	tFullRect = (xui_rect_i_t){0, 0, 360, 120};
	xuiTestRecorderResetTextCounters(&tState);
	iRet = xuiRender(pContext, pTarget, &tFullRect, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "render");
	XUI_TEST_CHECK(xuiTestRecorderGetTextMeasureCount(&tState) == 0,
		"render reuses tag geometry measured during layout");
	XUI_TEST_CHECK(xuiWidgetGetCacheSurface(pTagInput, 0) != NULL, "normal cache");
	XUI_TEST_CHECK(tState.iLastTextDrawSize >= 0, "tag text draws use bounded byte lengths");
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNodeCount(pTagInput) == 3, "tag accessibility node count");
	memset(&tNode, 0, sizeof(tNode));
	tNode.iSize = sizeof(tNode);
	iRet = xuiWidgetGetAccessibleNode(pTagInput, 1, &tNode);
	XUI_TEST_CHECK(iRet == XUI_OK && tNode.iRole == XUI_ACCESSIBLE_ROLE_BUTTON &&
		strcmp(tNode.sName, "Tag1") == 0 &&
		(tNode.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_CLOSE)) != 0,
		"tag accessibility exposes close action");
	iRet = xuiWidgetSetEnabled(pRoot, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "disable ancestor");
	XUI_TEST_CHECK((xuiTagInputGetState(pTagInput) & XUI_WIDGET_STATE_DISABLED) != 0,
		"ancestor disabled state is effective");
	iRet = xuiWidgetSetEnabled(pRoot, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "enable ancestor");

	iRet = xuiTagInputSetText(pTagInput, "Alpha");
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTagInputGetText(pTagInput), "Alpha") == 0, "set text");
	iRet = xuiTagInputCommit(pTagInput);
	XUI_TEST_CHECK(iRet == XUI_OK, "commit text");
	XUI_TEST_CHECK(xuiTagInputGetTagCount(pTagInput) == 3 && strcmp(xuiTagInputGetTag(pTagInput, 2), "Alpha") == 0, "commit adds tag");
	XUI_TEST_CHECK(strcmp(xuiTagInputGetText(pTagInput), "") == 0 && iChanged == 1, "commit clears text");

	iRet = xuiSetFocusWidget(pContext, pInput);
	XUI_TEST_CHECK(iRet == XUI_OK, "focus input");
	iRet = xuiInputText(pContext, 'N');
	XUI_TEST_CHECK(iRet == XUI_OK, "text N");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "dispatch N");
	iRet = xuiInputText(pContext, 'e');
	XUI_TEST_CHECK(iRet == XUI_OK, "text e");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "dispatch e");
	iRet = xuiInputText(pContext, 'w');
	XUI_TEST_CHECK(iRet == XUI_OK, "text w");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "dispatch w");
	iRet = xuiInputText(pContext, ',');
	XUI_TEST_CHECK(iRet == XUI_OK, "text comma");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "dispatch comma");
	XUI_TEST_CHECK(xuiTagInputGetTagCount(pTagInput) == 4 && strcmp(xuiTagInputGetTag(pTagInput, 3), "New") == 0, "comma commits");
	XUI_TEST_CHECK(strcmp(xuiTagInputGetText(pTagInput), "") == 0 && iChanged == 2, "comma clears");

	iRet = xuiInputKeyDown(pContext, XUI_KEY_BACKSPACE, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "backspace");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "dispatch backspace");
	XUI_TEST_CHECK(xuiTagInputGetTagCount(pTagInput) == 3 && iChanged == 3, "backspace removes last");

	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout before close");
	tClose = xuiTagInputGetCloseRect(pTagInput, 0);
	iRet = xuiInputPointerMove(pContext, 10.0f + tClose.fX + 2.0f, 10.0f + tClose.fY + 2.0f, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "move close");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "dispatch move close");
	iRet = xuiInputPointerDown(pContext, 10.0f + tClose.fX + 2.0f, 10.0f + tClose.fY + 2.0f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "down close");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "dispatch down close");
	iRet = xuiInputPointerUp(pContext, 10.0f + tClose.fX + 2.0f, 10.0f + tClose.fY + 2.0f, XUI_POINTER_BUTTON_LEFT, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "up close");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "dispatch up close");
	XUI_TEST_CHECK(xuiTagInputGetTagCount(pTagInput) == 2 && strcmp(xuiTagInputGetTag(pTagInput, 0), "Tag2") == 0 && iChanged == 4, "close removes first");

	arrMixedTags[0] = "  Alpha  ";
	arrMixedTags[1] = "   ";
	arrMixedTags[2] = "Beta";
	arrMixedTags[3] = ";";
	iRet = xuiTagInputSetTags(pTagInput, arrMixedTags, 4);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTagInputGetTagCount(pTagInput) == 2 &&
		strcmp(xuiTagInputGetTag(pTagInput, 0), "Alpha") == 0 &&
		strcmp(xuiTagInputGetTag(pTagInput, 1), "Beta") == 0 && iChanged == 5,
		"set tags trims and skips empty tags");
	arrTags[0] = "Alpha";
	arrTags[1] = "Beta";
	iRet = xuiTagInputSetTags(pTagInput, arrTags, 2);
	XUI_TEST_CHECK(iRet == XUI_OK && iChanged == 5, "setting identical tags is silent");
	iRet = xuiTagInputSetMaxLength(pTagInput, 3);
	XUI_TEST_CHECK(iRet == XUI_OK && strcmp(xuiTagInputGetTag(pTagInput, 0), "Alp") == 0 &&
		strcmp(xuiTagInputGetTag(pTagInput, 1), "Bet") == 0 && iChanged == 6,
		"lowering max length constrains existing tags once");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout before capture release");
	tClose = xuiTagInputGetCloseRect(pTagInput, 0);
	iRet = xuiInputPointerDown(pContext, 10.0f + tClose.fX + 2.0f,
		10.0f + tClose.fY + 2.0f, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK, "capture release pointer down");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == pTagInput,
		"tag close captures pointer");

	iRet = xuiWidgetSetEnabled(pRoot, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "disable ancestor during close press");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiGetPointerCapture(pContext) == NULL,
		"ancestor disable releases tag close capture");
	iRet = xuiWidgetSetEnabled(pRoot, 1);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEnabled(pTagInput, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore ancestor and disable tag input");
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "disabled render prepare");
	XUI_TEST_CHECK((xuiTagInputGetState(pTagInput) & XUI_WIDGET_STATE_DISABLED) != 0, "disabled state");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	arrLongTags[0] = "Touch";
	tDesc.ppTags = arrLongTags;
	tDesc.iTagCount = 1;
	iRet = xuiTagInputCreate(pContext, &pProbe, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pProbe != NULL, "multi-touch close create");
	iRet = xuiWidgetSetRect(pProbe, (xui_rect_t){10.0f, 64.0f, 220.0f, 38.0f});
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pRoot, pProbe);
	if ( iRet == XUI_OK ) iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "multi-touch close layout");
	tRect = xuiWidgetGetWorldRect(pProbe);
	tClose = xuiTagInputGetCloseRect(pProbe, 0);
	iRet = xuiInputPointerDownEx(pContext, 401u, XUI_POINTER_TYPE_TOUCH,
		(int)(tRect.fX + tClose.fX + 2.0f),
		(int)(tRect.fY + tClose.fY + 2.0f),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		xuiGetPointerCaptureEx(pContext, 401u, XUI_POINTER_TYPE_TOUCH) == pProbe,
		"first touch owns tag close");
	iRet = xuiInputPointerDownEx(pContext, 402u, XUI_POINTER_TYPE_TOUCH,
		(int)(tRect.fX + tClose.fX + 2.0f),
		(int)(tRect.fY + tClose.fY + 2.0f),
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	if ( iRet == XUI_OK ) iRet = xuiInputPointerUpEx(pContext, 402u,
		XUI_POINTER_TYPE_TOUCH,
		(int)(tRect.fX + tClose.fX + 2.0f),
		(int)(tRect.fY + tClose.fY + 2.0f),
		XUI_POINTER_BUTTON_LEFT, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTagInputGetTagCount(pProbe) == 1 &&
		xuiGetPointerCaptureEx(pContext, 401u, XUI_POINTER_TYPE_TOUCH) == pProbe &&
		xuiGetPointerCaptureEx(pContext, 402u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"unrelated touch cannot remove tag or release close capture");
	iRet = xuiInputPointerUpEx(pContext, 401u, XUI_POINTER_TYPE_TOUCH,
		(int)(tRect.fX + tClose.fX + 2.0f),
		(int)(tRect.fY + tClose.fY + 2.0f),
		XUI_POINTER_BUTTON_LEFT, 0u);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTagInputGetTagCount(pProbe) == 0 &&
		xuiGetPointerCaptureEx(pContext, 401u, XUI_POINTER_TYPE_TOUCH) == NULL,
		"owning touch removes tag and releases close capture");
	xuiWidgetDestroy(pProbe);
	pProbe = NULL;

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	iRet = xuiTagInputCreate(pContext, &pProbe, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pProbe != NULL, "destroy-on-enter create");
	iRet = xuiWidgetAddChild(pRoot, pProbe);
	XUI_TEST_CHECK(iRet == XUI_OK, "destroy-on-enter attach");
	pProbeInput = xuiTagInputGetInputWidget(pProbe);
	XUI_TEST_CHECK(pProbeInput != NULL, "destroy-on-enter input");
	iDestroyCount = 0;
	iRet = xuiTagInputSetChange(pProbe, __xuiTagInputDestroyOnChange, &iDestroyCount);
	if ( iRet == XUI_OK ) iRet = xuiTagInputSetText(pProbe, "EnterDestroy");
	if ( iRet == XUI_OK ) iRet = xuiSetFocusWidget(pContext, pProbeInput);
	if ( iRet == XUI_OK ) iRet = xuiInputKeyDown(pContext, XUI_KEY_ENTER, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && iDestroyCount == 1 &&
		xuiTagInputGetInputWidget(pProbe) == NULL,
		"enter change callback may destroy tag input");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	iRet = xuiTagInputCreate(pContext, &pProbe, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pProbe != NULL, "edit commit create");
	iRet = xuiWidgetAddChild(pRoot, pProbe);
	XUI_TEST_CHECK(iRet == XUI_OK, "edit commit attach");
	pProbeInput = xuiTagInputGetInputWidget(pProbe);
	XUI_TEST_CHECK(pProbeInput != NULL, "edit commit input");
	memset(&tEdit, 0, sizeof(tEdit));
	iRet = xuiEditSetEvent(pProbe, __xuiTagInputEditEvent, &tEdit);
	if ( iRet == XUI_OK ) iRet = xuiTagInputSetText(pProbe, "EnterTag");
	if ( iRet == XUI_OK ) iRet = xuiSetFocusWidget(pContext, pProbeInput);
	if ( iRet == XUI_OK ) iRet = xuiInputKeyDown(pContext, XUI_KEY_ENTER, 0);
	if ( iRet == XUI_OK ) iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTagInputGetTagCount(pProbe) == 1 &&
		strcmp(xuiTagInputGetTag(pProbe, 0), "EnterTag") == 0 &&
		strcmp(xuiTagInputGetText(pProbe), "") == 0 &&
		tEdit.iCommitCount == 1 && tEdit.pLastWidget == pProbe && tEdit.bLastValid,
		"enter commits through unified edit event");
	xuiWidgetDestroy(pProbe);
	pProbe = NULL;

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	arrLongTags[0] = "Accessible";
	tDesc.ppTags = arrLongTags;
	tDesc.iTagCount = 1;
	iRet = xuiTagInputCreate(pContext, &pProbe, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pProbe != NULL, "accessible close create");
	iRet = xuiWidgetAddChild(pRoot, pProbe);
	XUI_TEST_CHECK(iRet == XUI_OK, "accessible close attach");
	iRet = xuiWidgetPerformAccessibleAction(pProbe, 2, XUI_ACCESSIBLE_ACTION_CLOSE, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTagInputGetTagCount(pProbe) == 0 &&
		xuiWidgetGetAccessibleNodeCount(pProbe) == 1, "accessible close removes tag");
	xuiWidgetDestroy(pProbe);
	pProbe = NULL;

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	iRet = xuiTagInputCreate(pContext, &pProbe, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pProbe != NULL, "destroy-on-add create");
	iRet = xuiWidgetAddChild(pRoot, pProbe);
	XUI_TEST_CHECK(iRet == XUI_OK, "destroy-on-add attach");
	iDestroyCount = 0;
	iRet = xuiTagInputSetChange(pProbe, __xuiTagInputDestroyOnChange, &iDestroyCount);
	XUI_TEST_CHECK(iRet == XUI_OK, "destroy-on-add callback");
	iRet = xuiTagInputAddTag(pProbe, "destroy");
	XUI_TEST_CHECK(iRet == XUI_OK && iDestroyCount == 1 &&
		xuiTagInputGetInputWidget(pProbe) == NULL, "change callback may destroy tag input");

	pProbe = NULL;
	iRet = xuiTagInputCreate(pContext, &pProbe, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pProbe != NULL, "destroy-on-delimited create");
	iRet = xuiWidgetAddChild(pRoot, pProbe);
	XUI_TEST_CHECK(iRet == XUI_OK, "destroy-on-delimited attach");
	pProbeInput = xuiTagInputGetInputWidget(pProbe);
	XUI_TEST_CHECK(pProbeInput != NULL, "destroy-on-delimited input");
	iDestroyCount = 0;
	iRet = xuiTagInputSetChange(pProbe, __xuiTagInputDestroyOnChange, &iDestroyCount);
	XUI_TEST_CHECK(iRet == XUI_OK, "destroy-on-delimited callback");
	iRet = xuiInputSetText(pProbeInput, "One");
	XUI_TEST_CHECK(iRet == XUI_OK && iDestroyCount == 0, "programmatic input text is silent");
	iRet = xuiSetFocusWidget(pContext, pProbeInput);
	XUI_TEST_CHECK(iRet == XUI_OK, "focus destroy-on-delimited input");
	iRet = xuiInputText(pContext, ',');
	XUI_TEST_CHECK(iRet == XUI_OK, "queue destroy-on-delimited separator");
	iRet = xuiDispatchPendingEvents(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && iDestroyCount == 1 &&
		xuiTagInputGetInputWidget(pProbe) == NULL, "delimited callback may destroy tag input");

cleanup:
	if ( pTarget != NULL ) {
		tState.hooks.surfaceDestroy(&tState.hooks, pTarget);
	}
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	if ( pFont != NULL ) {
		tState.hooks.fontDestroy(&tState.hooks, pFont);
	}
	if ( iFailed ) {
		return 1;
	}
	printf("xui_tag_input_test passed\n");
	return 0;
}
