#include "xge.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

enum { WIDTH = 320, HEIGHT = 200 };
enum { KEY_FIRST = 1u, KEY_REPEAT = 0x40000001u, KEY_RELEASE = 0xc0000001u };

typedef struct fixture_t {
	HWND pWindow;
	xui_context pContext;
	xui_widget pCombo;
	xui_widget pReturn;
	xui_widget pMenu;
	xui_widget pOutside;
	int iSelections;
	int iTextChanges;
	int iDefaults;
	int iCancels;
	int iEditCommits;
	int iEditCancels;
	int iCompositions;
	int iLastIndex;
	int bReopenOnSelect;
	int bFocusOutsideOnSelect;
} fixture_t;

static int iChecks, iFailures, bRan;

#define CHECK(expr) do { ++iChecks; if ( !(expr) ) { ++iFailures; \
	fprintf(stderr, "ComboBox Win32 activation line %d: %s\n", __LINE__, #expr); } } while (0)

static void selected(xui_widget pWidget, int iIndex, int iValue, void* pUser)
{
	fixture_t* p = pUser;
	++p->iSelections;
	p->iLastIndex = iIndex;
	CHECK(iValue == iIndex && xuiComboBoxGetSelected(pWidget) == iIndex);
	CHECK(!xuiComboBoxIsOpen(pWidget) && xuiGetFocusWidget(p->pContext) == p->pReturn);
	if ( p->bFocusOutsideOnSelect ) {
		CHECK(xuiSetFocusWidget(p->pContext, p->pOutside) == XUI_OK);
	}
	if ( p->bReopenOnSelect ) {
		p->bReopenOnSelect = 0;
		CHECK(xuiComboBoxOpen(pWidget) == XUI_OK);
	}
}

static void text_changed(xui_widget pWidget, const char* sText, void* pUser)
{
	fixture_t* p = pUser;
	(void)pWidget;
	(void)sText;
	++p->iTextChanges;
}

static void default_action(xui_widget pWidget, void* pUser)
{
	fixture_t* p = pUser;
	(void)pWidget;
	++p->iDefaults;
}

static void cancel_action(xui_widget pWidget, void* pUser)
{
	fixture_t* p = pUser;
	(void)pWidget;
	++p->iCancels;
}

static int edit_event(xui_widget pWidget, const xui_edit_event_t* pEvent, void* pUser)
{
	fixture_t* p = pUser;
	(void)pWidget;
	if ( pEvent->iType == XUI_EDIT_EVENT_COMMIT ) ++p->iEditCommits;
	if ( pEvent->iType == XUI_EDIT_EVENT_CANCEL ) ++p->iEditCancels;
	if ( pEvent->iType == XUI_EDIT_EVENT_COMPOSITION_CHANGED ) ++p->iCompositions;
	return XUI_OK;
}

static void key(fixture_t* p, UINT iKey, unsigned iScan, unsigned iFlags)
{
	UINT iMessage = iFlags == KEY_RELEASE ? WM_KEYUP : WM_KEYDOWN;
	SendMessageW(p->pWindow, iMessage, iKey, (LPARAM)((iScan << 16) | iFlags));
	/* SendMessage does not call TranslateMessage. Supply the corresponding character. */
	if ( iMessage == WM_KEYDOWN && iKey == VK_SPACE )
		SendMessageW(p->pWindow, WM_CHAR, ' ', (LPARAM)((iScan << 16) | iFlags));
	CHECK(xuiProxyXgePumpInput(p->pContext) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(p->pContext) == XUI_OK);
}

static void reset(fixture_t* p)
{
	CHECK(xuiComboBoxClose(p->pCombo) == XUI_OK);
	CHECK(xuiComboBoxSetSelected(p->pCombo, 0) == XUI_OK);
	CHECK(xuiSetFocusWidget(p->pContext, p->pReturn) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(p->pContext) == XUI_OK);
	p->iSelections = p->iTextChanges = p->iDefaults = p->iCancels = 0;
	p->iEditCommits = p->iEditCancels = p->iCompositions = 0;
	p->iLastIndex = -1;
	p->bReopenOnSelect = 0;
	p->bFocusOutsideOnSelect = 0;
}

static void check_toggles(fixture_t* p)
{
	reset(p);
	key(p, VK_F4, 0x3eu, KEY_FIRST);
	CHECK(xuiComboBoxIsOpen(p->pCombo) && xuiGetFocusWidget(p->pContext) == p->pMenu);
	key(p, VK_F4, 0x3eu, KEY_REPEAT);
	CHECK(xuiComboBoxIsOpen(p->pCombo) && p->iSelections == 0);
	key(p, VK_F4, 0x3eu, KEY_RELEASE);
	key(p, VK_F4, 0x3eu, KEY_FIRST);
	CHECK(!xuiComboBoxIsOpen(p->pCombo) && xuiGetFocusWidget(p->pContext) == p->pReturn);
	key(p, VK_F4, 0x3eu, KEY_REPEAT);
	CHECK(!xuiComboBoxIsOpen(p->pCombo) && p->iSelections == 0 && p->iTextChanges == 0);
	key(p, VK_F4, 0x3eu, KEY_RELEASE);
}

static void check_activation(fixture_t* p, int bEdit, UINT iKey, unsigned iScan)
{
	reset(p);
	if ( !bEdit ) {
		int iBefore = xuiMenuGetSelectCount(p->pMenu);
		key(p, iKey, iScan, KEY_FIRST);
		CHECK(xuiComboBoxIsOpen(p->pCombo));
		key(p, iKey, iScan, KEY_REPEAT);
		CHECK(xuiComboBoxIsOpen(p->pCombo) && xuiMenuGetSelectCount(p->pMenu) == iBefore);
		key(p, iKey, iScan, KEY_RELEASE);
	}
	/* Restore the fixture independently if the opening repeat closed it. */
	CHECK(xuiComboBoxOpen(p->pCombo) == XUI_OK);
	CHECK(xuiMenuGetHoverIndex(p->pMenu) == 0);
	int iMenuCount = xuiMenuGetSelectCount(p->pMenu);
	key(p, VK_DOWN, 0x150u, KEY_FIRST);
	CHECK(xuiMenuGetHoverIndex(p->pMenu) == 1);
	key(p, VK_DOWN, 0x150u, KEY_REPEAT);
	CHECK(xuiMenuGetHoverIndex(p->pMenu) == 2 && p->iSelections == 0);
	key(p, VK_DOWN, 0x150u, KEY_RELEASE);
	key(p, iKey, iScan, KEY_FIRST);
	CHECK(!xuiComboBoxIsOpen(p->pCombo) && xuiGetFocusWidget(p->pContext) == p->pReturn);
	CHECK(p->iSelections == 1 && p->iLastIndex == 2 && p->iTextChanges == 0);
	CHECK(strcmp(xuiComboBoxGetText(p->pCombo), "Third") == 0);
	key(p, iKey, iScan, KEY_REPEAT);
	CHECK(!xuiComboBoxIsOpen(p->pCombo) && p->iSelections == 1 && p->iTextChanges == 0);
	CHECK(p->iDefaults == 0 && xuiMenuGetSelectCount(p->pMenu) == iMenuCount + 1);
	CHECK(xuiComboBoxGetSelected(p->pCombo) == 2 && strcmp(xuiComboBoxGetText(p->pCombo), "Third") == 0);
	key(p, iKey, iScan, KEY_RELEASE);
	if ( bEdit ) {
		key(p, iKey, iScan, KEY_FIRST);
		key(p, iKey, iScan, KEY_RELEASE);
		/* Once released, the editor or containing dialog owns a fresh key. */
		CHECK((iKey == VK_SPACE ? p->iTextChanges : p->iDefaults) == 1);
		CHECK(!xuiComboBoxIsOpen(p->pCombo) && p->iSelections == 1);
	}
}

static void check_escape(fixture_t* p)
{
	reset(p);
	CHECK(xuiComboBoxOpen(p->pCombo) == XUI_OK);
	key(p, VK_DOWN, 0x150u, KEY_FIRST);
	key(p, VK_DOWN, 0x150u, KEY_RELEASE);
	key(p, VK_ESCAPE, 1u, KEY_FIRST);
	CHECK(!xuiComboBoxIsOpen(p->pCombo) && xuiGetFocusWidget(p->pContext) == p->pReturn);
	CHECK(xuiComboBoxGetSelected(p->pCombo) == 0 && p->iSelections == 0 && p->iCancels == 0);
	key(p, VK_ESCAPE, 1u, KEY_REPEAT);
	CHECK(!xuiComboBoxIsOpen(p->pCombo) && p->iCancels == 0);
	key(p, VK_ESCAPE, 1u, KEY_RELEASE);
	key(p, VK_ESCAPE, 1u, KEY_FIRST);
	key(p, VK_ESCAPE, 1u, KEY_RELEASE);
	CHECK(p->iCancels == 1);
}

static void check_interleaved_activation(fixture_t* p, UINT iKey, unsigned iScan, int bEditAction)
{
	int* pAction = iKey == VK_RETURN ? (bEditAction ? &p->iEditCommits : &p->iDefaults) :
		(bEditAction ? &p->iEditCancels : &p->iCancels);
	int iSelections = iKey == VK_RETURN;
	int iStart = -1, iEnd = -1;

	reset(p);
	CHECK(xuiComboBoxOpen(p->pCombo) == XUI_OK && xuiMenuSetHoverIndex(p->pMenu, 1) == XUI_OK);
	key(p, iKey, iScan, KEY_FIRST);
	CHECK(!xuiComboBoxIsOpen(p->pCombo) && xuiGetFocusWidget(p->pContext) == p->pReturn);
	CHECK(p->iSelections == iSelections && *pAction == 0);
	CHECK(xuiInputSetSelection(p->pReturn, 2, 2) == XUI_OK);
	key(p, VK_LEFT, 0x14bu, KEY_FIRST);
	key(p, VK_LEFT, 0x14bu, KEY_RELEASE);
	xuiInputGetSelection(p->pReturn, &iStart, &iEnd);
	CHECK(iStart == 1 && iEnd == 1);
	key(p, iKey, iScan, KEY_REPEAT);
	if ( *pAction != 0 ) fprintf(stderr, "Held %s reached the %s action after Left\n",
		iSelections ? "Enter" : "Escape", bEditAction ? "editor" : "dialog");
	CHECK(*pAction == 0);
	if ( iKey == VK_RETURN ) {
		int* pCancel = bEditAction ? &p->iEditCancels : &p->iCancels;
		int iBefore = *pAction;
		key(p, VK_ESCAPE, 1u, KEY_FIRST);
		key(p, VK_ESCAPE, 1u, KEY_RELEASE);
		CHECK(*pCancel == 1);
		key(p, iKey, iScan, KEY_REPEAT);
		if ( *pAction != iBefore ) fprintf(stderr, "Held Enter reached the %s action after Escape\n",
			bEditAction ? "editor" : "dialog");
		CHECK(*pAction == iBefore);
	}
	CHECK(!xuiComboBoxIsOpen(p->pCombo) && xuiGetFocusWidget(p->pContext) == p->pReturn &&
		p->iSelections == iSelections && p->iTextChanges == 0 &&
		strcmp(xuiComboBoxGetText(p->pCombo), iSelections ? "Second" : "First") == 0);
	key(p, iKey, iScan, KEY_RELEASE);
	int iBefore = *pAction;
	key(p, iKey, iScan, KEY_FIRST);
	key(p, iKey, iScan, KEY_RELEASE);
	CHECK(*pAction == iBefore + 1);
}

static void check_enter_guard_reset(fixture_t* p)
{
	for ( int bRefocus = 0; bRefocus <= 1; ++bRefocus ) {
		reset(p);
		CHECK(xuiComboBoxOpen(p->pCombo) == XUI_OK && xuiMenuSetHoverIndex(p->pMenu, 1) == XUI_OK);
		key(p, VK_RETURN, 0x1cu, KEY_FIRST);
		CHECK(p->iSelections == 1 && p->iEditCommits == 0);
		if ( bRefocus ) {
			CHECK(xuiSetFocusWidget(p->pContext, NULL) == XUI_OK);
			CHECK(xuiSetFocusWidget(p->pContext, p->pReturn) == XUI_OK);
			key(p, VK_RETURN, 0x1cu, KEY_REPEAT);
			CHECK(p->iEditCommits == 0);
			key(p, VK_RETURN, 0x1cu, KEY_RELEASE);
		}
		/* With or without the old release, the next physical press belongs to the editor. */
		key(p, VK_RETURN, 0x1cu, KEY_FIRST);
		key(p, VK_RETURN, 0x1cu, KEY_RELEASE);
		CHECK(p->iEditCommits == 1 && p->iSelections == 1 && p->iDefaults == 0);
	}
}

static void check_overlapping_popup_keys(fixture_t* p)
{
	for ( int bEnterFirst = 0; bEnterFirst <= 1; ++bEnterFirst ) {
		UINT iFirst = bEnterFirst ? VK_RETURN : VK_ESCAPE;
		UINT iSecond = bEnterFirst ? VK_ESCAPE : VK_RETURN;
		unsigned iFirstScan = bEnterFirst ? 0x1cu : 1u;
		unsigned iSecondScan = bEnterFirst ? 1u : 0x1cu;
		const char* arrReplacement[] = {"First", "Second", "Replacement"};

		reset(p);
		CHECK(xuiComboBoxOpen(p->pCombo) == XUI_OK && xuiMenuSetHoverIndex(p->pMenu, 1) == XUI_OK);
		key(p, iFirst, iFirstScan, KEY_FIRST);
		CHECK(!xuiComboBoxIsOpen(p->pCombo) && xuiGetFocusWidget(p->pContext) == p->pReturn);
		CHECK(p->iSelections == bEnterFirst && p->iEditCommits == 0 && p->iEditCancels == 0);

		/* Keep the first key held while reopening and changing the live rows. */
		key(p, VK_F4, 0x3eu, KEY_FIRST);
		key(p, VK_F4, 0x3eu, KEY_RELEASE);
		CHECK(xuiComboBoxIsOpen(p->pCombo) && xuiGetFocusWidget(p->pContext) == p->pMenu);
		CHECK(xuiComboBoxSetItems(p->pCombo, arrReplacement, 3) == XUI_OK);
		CHECK(xuiComboBoxIsOpen(p->pCombo) && xuiGetFocusWidget(p->pContext) == p->pMenu);
		CHECK(xuiMenuSetHoverIndex(p->pMenu, 2) == XUI_OK);
		key(p, iSecond, iSecondScan, KEY_FIRST);
		CHECK(!xuiComboBoxIsOpen(p->pCombo) && xuiGetFocusWidget(p->pContext) == p->pReturn);
		CHECK(p->iSelections == 1 && p->iLastIndex == (bEnterFirst ? 1 : 2));
		CHECK(strcmp(xuiComboBoxGetText(p->pCombo), bEnterFirst ? "Second" : "Replacement") == 0);
		key(p, iSecond, iSecondScan, KEY_REPEAT);
		CHECK(p->iEditCommits == 0 && p->iEditCancels == 0);
		key(p, iSecond, iSecondScan, KEY_RELEASE);
		key(p, iFirst, iFirstScan, KEY_REPEAT);
		if ( p->iEditCommits != 0 || p->iEditCancels != 0 )
			fprintf(stderr, "Held %s reached the editor after a second popup action\n",
				bEnterFirst ? "Enter" : "Escape");
		CHECK(p->iEditCommits == 0 && p->iEditCancels == 0);
		CHECK(p->iSelections == 1 && p->iTextChanges == 0 && p->iDefaults == 0 && p->iCancels == 0);
		key(p, iFirst, iFirstScan, KEY_RELEASE);

		/* Real new presses of both keys must still reach the returned editor. */
		int iCommits = p->iEditCommits, iCancels = p->iEditCancels;
		key(p, VK_RETURN, 0x1cu, KEY_FIRST);
		key(p, VK_RETURN, 0x1cu, KEY_RELEASE);
		key(p, VK_ESCAPE, 1u, KEY_FIRST);
		key(p, VK_ESCAPE, 1u, KEY_RELEASE);
		CHECK(p->iEditCommits == iCommits + 1 && p->iEditCancels == iCancels + 1);
		const char* arrOriginal[] = {"First", "Second", "Third"};
		CHECK(xuiComboBoxSetItems(p->pCombo, arrOriginal, 3) == XUI_OK);
	}
}

static void check_input_boundaries(fixture_t* p)
{
	xui_edit_behavior_t tBehavior = {.iSize = sizeof(tBehavior),
		.iEnterBehavior = XUI_EDIT_ENTER_COMMIT, .iEscapeBehavior = XUI_EDIT_ESCAPE_CANCEL};
	CHECK(xuiEditSetBehavior(p->pCombo, &tBehavior) == XUI_OK);
	CHECK(xuiEditSetEvent(p->pCombo, edit_event, p) == XUI_OK);
	check_interleaved_activation(p, VK_RETURN, 0x1cu, 1);
	check_interleaved_activation(p, VK_ESCAPE, 1u, 1);
	check_enter_guard_reset(p);
	check_overlapping_popup_keys(p);
	reset(p);
	CHECK(xuiComboBoxOpen(p->pCombo) == XUI_OK);
	key(p, VK_RETURN, 0x1cu, KEY_FIRST);
	key(p, VK_RETURN, 0x1cu, KEY_REPEAT);
	key(p, VK_RETURN, 0x1cu, KEY_RELEASE);
	CHECK(p->iEditCommits == 0 && p->iDefaults == 0);
	key(p, VK_RETURN, 0x1cu, KEY_FIRST);
	key(p, VK_RETURN, 0x1cu, KEY_RELEASE);
	CHECK(p->iEditCommits == 1 && p->iDefaults == 0);
	CHECK(xuiComboBoxOpen(p->pCombo) == XUI_OK);
	key(p, VK_ESCAPE, 1u, KEY_FIRST);
	key(p, VK_ESCAPE, 1u, KEY_REPEAT);
	key(p, VK_ESCAPE, 1u, KEY_RELEASE);
	CHECK(p->iEditCancels == 0 && p->iCancels == 0);
	key(p, VK_ESCAPE, 1u, KEY_FIRST);
	key(p, VK_ESCAPE, 1u, KEY_RELEASE);
	CHECK(p->iEditCancels == 1 && p->iCancels == 0);

	for ( int i = 0; i < 3; ++i ) {
		reset(p);
		CHECK(xuiComboBoxOpen(p->pCombo) == XUI_OK && xuiMenuSetHoverIndex(p->pMenu, 1) == XUI_OK);
		CHECK(xuiInputKeyDown(p->pContext, XUI_KEY_SPACE, 0u) == XUI_OK);
		CHECK(xuiDispatchPendingEvents(p->pContext) == XUI_OK && p->iSelections == 1);
		/* There is no translated character or keyup for this logical keydown. */
		if ( i == 0 ) {
			CHECK(xuiSetFocusWidget(p->pContext, NULL) == XUI_OK);
			CHECK(xuiSetFocusWidget(p->pContext, p->pReturn) == XUI_OK);
		} else if ( i == 1 ) {
			key(p, VK_ESCAPE, 1u, KEY_FIRST);
			key(p, VK_ESCAPE, 1u, KEY_RELEASE);
			CHECK(p->iEditCancels == 1);
		} else {
			xui_ime_composition_t tComposition = {.iSize = sizeof(tComposition), .sText = "a", .iTextSize = 1, .bActive = 1,
				.iCursor = 1, .iSelectionStart = 1, .iSelectionEnd = 1};
			CHECK(xuiInputImeCompositionEx(p->pContext, &tComposition) == XUI_OK);
			CHECK(xuiDispatchPendingEvents(p->pContext) == XUI_OK);
			tComposition = (xui_ime_composition_t){.iSize = sizeof(tComposition), .sText = ""};
			CHECK(xuiInputImeCompositionEx(p->pContext, &tComposition) == XUI_OK);
			CHECK(xuiDispatchPendingEvents(p->pContext) == XUI_OK);
			CHECK(p->iCompositions == 2);
		}
		CHECK(xuiInputText(p->pContext, ' ') == XUI_OK && xuiDispatchPendingEvents(p->pContext) == XUI_OK);
		CHECK(p->iTextChanges == 1 && strstr(xuiComboBoxGetText(p->pCombo), " ") != NULL);
	}
}

static void mouse(fixture_t* p, int bDown, float fX, float fY)
{
	CHECK((bDown ? xuiInputPointerDown(p->pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) :
		xuiInputPointerUp(p->pContext, fX, fY, XUI_POINTER_BUTTON_LEFT, 0)) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(p->pContext) == XUI_OK);
}

static void check_pointer(fixture_t* p)
{
	reset(p);
	xui_rect_t tCombo = xuiWidgetGetWorldRect(p->pCombo);
	xui_rect_t tArrow = xuiComboBoxGetButtonRect(p->pCombo);
	float fArrowX = tCombo.fX + tArrow.fX + tArrow.fW * 0.5f;
	float fArrowY = tCombo.fY + tArrow.fY + tArrow.fH * 0.5f;
	int iBefore = xuiMenuGetSelectCount(p->pMenu);

	mouse(p, 1, fArrowX, fArrowY);
	CHECK(xuiComboBoxIsOpen(p->pCombo) && xuiLayout(p->pContext) == XUI_OK);
	xui_rect_t tMenu = xuiWidgetGetWorldRect(p->pMenu);
	xui_rect_t tRow = xuiMenuGetItemRect(p->pMenu, 1);
	float fRowX = tMenu.fX + tRow.fX + tRow.fW * 0.5f;
	float fRowY = tMenu.fY + tRow.fY + tRow.fH * 0.5f;
	mouse(p, 0, fRowX, fRowY);
	CHECK(xuiComboBoxIsOpen(p->pCombo) && p->iSelections == 0 && xuiGetPointerCapture(p->pContext) == NULL);

	mouse(p, 1, fArrowX, fArrowY);
	mouse(p, 0, fArrowX, fArrowY);
	CHECK(!xuiComboBoxIsOpen(p->pCombo) && xuiGetFocusWidget(p->pContext) == p->pReturn);
	CHECK(xuiMenuGetSelectCount(p->pMenu) == iBefore && p->iSelections == 0);

	CHECK(xuiComboBoxOpen(p->pCombo) == XUI_OK && xuiLayout(p->pContext) == XUI_OK);
	mouse(p, 1, fRowX, fRowY);
	CHECK(xuiGetPointerCapture(p->pContext) == p->pMenu && xuiMenuGetHoverIndex(p->pMenu) == 1);
	p->bReopenOnSelect = 1;
	key(p, VK_RETURN, 0x1cu, KEY_FIRST);
	CHECK(xuiComboBoxIsOpen(p->pCombo) && p->iSelections == 1 && p->iLastIndex == 1);
	CHECK(xuiGetPointerCapture(p->pContext) == NULL && xuiLayout(p->pContext) == XUI_OK);
	key(p, VK_RETURN, 0x1cu, KEY_REPEAT);
	key(p, VK_RETURN, 0x1cu, KEY_RELEASE);
	CHECK(xuiComboBoxIsOpen(p->pCombo) && xuiMenuGetSelectCount(p->pMenu) == iBefore + 1);
	mouse(p, 0, fRowX, fRowY);
	CHECK(xuiComboBoxIsOpen(p->pCombo) && p->iSelections == 1 && xuiMenuGetSelectCount(p->pMenu) == iBefore + 1);
	mouse(p, 1, fRowX, fRowY);
	mouse(p, 0, fRowX, fRowY);
	CHECK(!xuiComboBoxIsOpen(p->pCombo) && xuiMenuGetSelectCount(p->pMenu) == iBefore + 2);
	CHECK(p->iSelections == 1 && p->iTextChanges == 0);
}

static void check_clipped_release(fixture_t* p)
{
	reset(p);
	CHECK(xuiComboBoxSetPopupHeight(p->pCombo, 42.0f) == XUI_OK);
	CHECK(xuiComboBoxOpen(p->pCombo) == XUI_OK && xuiLayout(p->pContext) == XUI_OK);
	xui_widget pPopup = xuiComboBoxGetPopupWidget(p->pCombo);
	xui_rect_t tPopup = xuiPopupGetPopupRect(pPopup);
	xui_rect_t tViewport = xuiWidgetGetWorldRect(xuiPopupGetViewportWidget(pPopup));
	xui_rect_t tMenu = xuiWidgetGetWorldRect(p->pMenu);
	xui_rect_t tRow = xuiMenuGetItemRect(p->pMenu, 1);
	int iX = tMenu.fX + tRow.fX + tRow.fW / 2;
	int iRowTop = tMenu.fY + tRow.fY;
	int iRowBottom = iRowTop + tRow.fH;
	int iViewBottom = tViewport.fY + tViewport.fH;
	int iPopupBottom = tPopup.fY + tPopup.fH;
	int iPressY = (iRowTop + iViewBottom) / 2;
	int arrReleaseY[] = {(iViewBottom + iPopupBottom) / 2, (iPopupBottom + iRowBottom) / 2};
	int iBefore = xuiMenuGetSelectCount(p->pMenu);
	CHECK(iRowTop < iPressY && iPressY < iViewBottom && iViewBottom < arrReleaseY[0] &&
	      arrReleaseY[0] < iPopupBottom && iPopupBottom < arrReleaseY[1] && arrReleaseY[1] < iRowBottom);
	for ( int i = 0; i < 2; ++i ) {
		CHECK(xuiHitTest(p->pContext, iX, arrReleaseY[i], XUI_WIDGET_HIT_DEFAULT) != p->pMenu);
		mouse(p, 1, iX, iPressY);
		CHECK(xuiGetPointerCapture(p->pContext) == p->pMenu && xuiMenuGetHoverIndex(p->pMenu) == 1);
		mouse(p, 0, iX, arrReleaseY[i]);
		CHECK(xuiGetPointerCapture(p->pContext) == NULL && xuiComboBoxIsOpen(p->pCombo));
		CHECK(xuiMenuGetSelectCount(p->pMenu) == iBefore && xuiComboBoxGetSelected(p->pCombo) == 0);
	}
	mouse(p, 1, iX, iPressY);
	mouse(p, 0, iX, iPressY);
	CHECK(!xuiComboBoxIsOpen(p->pCombo) && xuiMenuGetSelectCount(p->pMenu) == iBefore + 1);
	CHECK(xuiComboBoxGetSelected(p->pCombo) == 1 && p->iSelections == 1);
}

static void open_for_external_focus(fixture_t* p)
{
	reset(p);
	p->bFocusOutsideOnSelect = 1;
	CHECK(xuiInputSetText(p->pOutside, "Outside") == XUI_OK);
	CHECK(xuiInputSetSelection(p->pOutside, 7, 7) == XUI_OK);
	CHECK(xuiComboBoxOpen(p->pCombo) == XUI_OK);
	CHECK(xuiMenuSetHoverIndex(p->pMenu, 1) == XUI_OK);
}

static void translated_space(fixture_t* p, unsigned iSpaceScan)
{
	MSG tMessage;
	BYTE arrOriginal[256], arrKeyboard[256] = {0};
	int bKey, bText;
	if ( !GetKeyboardState(arrOriginal) ) {
		CHECK(0);
		return;
	}
	CHECK(SetKeyboardState(arrKeyboard));
	CHECK(PostMessageW(p->pWindow, WM_KEYDOWN, VK_SPACE, (LPARAM)((iSpaceScan << 16) | KEY_FIRST)));
	bKey = PeekMessageW(&tMessage, p->pWindow, WM_KEYDOWN, WM_KEYDOWN, PM_REMOVE);
	CHECK(bKey);
	if ( bKey ) {
		TranslateMessage(&tMessage);
		DispatchMessageW(&tMessage);
	}
	bText = PeekMessageW(&tMessage, p->pWindow, WM_CHAR, WM_CHAR, PM_REMOVE);
	CHECK(bText);
	if ( bText ) {
		CHECK(tMessage.wParam == ' ' && ((HIWORD(tMessage.lParam) & 0x1ffu) == iSpaceScan));
		DispatchMessageW(&tMessage);
	}
	CHECK(SetKeyboardState(arrOriginal));
	key(p, VK_SPACE, iSpaceScan, KEY_RELEASE);
}

static void return_to_input(xui_widget button, void* user)
{
	fixture_t* p = user;
	(void)button;
	CHECK(xuiSetFocusWidget(p->pContext, p->pOutside) == XUI_OK);
}

/* Unlike menu selection, a push button transfers focus on Space release.
 * TranslateMessage can place both the first and repeated CHAR after that release. */
static void check_release_focus(fixture_t* p, xui_widget root)
{
	const xui_button_desc_t desc = {.iSize=sizeof(desc), .sText="Return"};
	const unsigned scan = 0x39u;
	xui_widget button = NULL;
	CHECK(xuiButtonCreate(p->pContext, &button, &desc) == XUI_OK);
	if (!button) return;
	CHECK(xuiWidgetSetRect(button, (xui_rect_t){210, 144, 80, 30}) == XUI_OK);
	CHECK(xuiWidgetAddChild(root, button) == XUI_OK && xuiLayout(p->pContext) == XUI_OK);
	CHECK(xuiButtonSetClick(button, return_to_input, p) == XUI_OK);
	for (int delayed = 0; delayed <= 1; ++delayed) {
		CHECK(xuiInputSetText(p->pOutside, "Outside") == XUI_OK);
		CHECK(xuiInputSetSelection(p->pOutside, 0, 7) == XUI_OK);
		CHECK(xuiSetFocusWidget(p->pContext, button) == XUI_OK);
		if (delayed) {
			SendMessageW(p->pWindow, WM_KEYDOWN, VK_SPACE, (LPARAM)((scan << 16) | KEY_FIRST));
			SendMessageW(p->pWindow, WM_KEYDOWN, VK_SPACE, (LPARAM)((scan << 16) | KEY_REPEAT));
		} else {
			key(p, VK_SPACE, scan, KEY_FIRST);
			key(p, VK_SPACE, scan, KEY_REPEAT);
		}
		key(p, VK_SPACE, scan, KEY_RELEASE);
		CHECK(xuiGetFocusWidget(p->pContext) == p->pOutside);
		if (delayed) {
			SendMessageW(p->pWindow, WM_CHAR, ' ', (LPARAM)((scan << 16) | KEY_FIRST));
			SendMessageW(p->pWindow, WM_CHAR, ' ', (LPARAM)((scan << 16) | KEY_REPEAT));
			CHECK(xuiProxyXgePumpInput(p->pContext) == XUI_OK);
		}
		int start = -1, end = -1;
		CHECK(!strcmp(xuiInputGetText(p->pOutside), "Outside"));
		CHECK(xuiInputGetSelection(p->pOutside, &start, &end) == XUI_OK && start == 0 && end == 7);
		key(p, VK_SPACE, scan, KEY_FIRST);
		key(p, VK_SPACE, scan, KEY_REPEAT);
		key(p, VK_SPACE, scan, KEY_RELEASE);
		CHECK(!strcmp(xuiInputGetText(p->pOutside), "  "));
	}
	xuiWidgetDestroy(button);
}

static void check_external_focus(fixture_t* p, xui_widget pRoot)
{
	const xui_input_desc_t tDesc = {.iSize=sizeof(tDesc), .sText="Outside"};
	const unsigned iSpaceScan = 0x39u;
	int iRet = xuiInputCreate(p->pContext, &p->pOutside, &tDesc);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(p->pOutside, (xui_rect_t){24, 144, 176, 30});
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pRoot, p->pOutside);
	if ( iRet == XUI_OK ) iRet = xuiLayout(p->pContext);
	CHECK(iRet == XUI_OK);
	if ( iRet != XUI_OK ) return;

	open_for_external_focus(p);
	key(p, VK_SPACE, iSpaceScan, KEY_FIRST);
	CHECK(p->iSelections == 1 && p->iLastIndex == 1 && xuiGetFocusWidget(p->pContext) == p->pOutside);
	CHECK(strcmp(xuiInputGetText(p->pOutside), "Outside") == 0);
	key(p, VK_SPACE, iSpaceScan, KEY_REPEAT);
	key(p, VK_SPACE, iSpaceScan, KEY_RELEASE);
	CHECK(strcmp(xuiInputGetText(p->pOutside), "Outside") == 0);
	key(p, VK_SPACE, iSpaceScan, KEY_FIRST);
	key(p, VK_SPACE, iSpaceScan, KEY_RELEASE);
	CHECK(strcmp(xuiInputGetText(p->pOutside), "Outside ") == 0);

	/* TranslateMessage may post the character after an already queued key-up. */
	open_for_external_focus(p);
	SendMessageW(p->pWindow, WM_KEYDOWN, VK_SPACE, (LPARAM)((iSpaceScan << 16) | KEY_FIRST));
	CHECK(xuiProxyXgePumpInput(p->pContext) == XUI_OK);
	key(p, VK_SPACE, iSpaceScan, KEY_RELEASE);
	CHECK(p->iSelections == 1 && xuiGetFocusWidget(p->pContext) == p->pOutside);
	SendMessageW(p->pWindow, WM_CHAR, ' ', (LPARAM)KEY_FIRST);
	SendMessageW(p->pWindow, WM_CHAR, ' ', (LPARAM)((0x1eu << 16) | KEY_FIRST));
	xge_input_event_t tSynthetic = {.iSize=sizeof(tSynthetic), .iType=XGE_EVENT_TEXT,
		.iCodepoint=' ', .iScanCode=(int)iSpaceScan};
	CHECK(xgeInputEventPost(&tSynthetic) == XGE_OK);
	CHECK(xuiProxyXgePumpInput(p->pContext) == XUI_OK);
	CHECK(strcmp(xuiInputGetText(p->pOutside), "Outside   ") == 0);
	SendMessageW(p->pWindow, WM_CHAR, ' ', (LPARAM)((iSpaceScan << 16) | KEY_FIRST));
	CHECK(xuiProxyXgePumpInput(p->pContext) == XUI_OK);
	CHECK(strcmp(xuiInputGetText(p->pOutside), "Outside   ") == 0);
	key(p, VK_SPACE, iSpaceScan, KEY_FIRST);
	key(p, VK_SPACE, iSpaceScan, KEY_RELEASE);
	CHECK(strcmp(xuiInputGetText(p->pOutside), "Outside    ") == 0);

	open_for_external_focus(p);
	SendMessageW(p->pWindow, WM_KEYDOWN, VK_SPACE, (LPARAM)((iSpaceScan << 16) | KEY_FIRST));
	key(p, VK_SPACE, iSpaceScan, KEY_RELEASE);
	key(p, VK_SPACE, iSpaceScan, KEY_FIRST);
	key(p, VK_SPACE, iSpaceScan, KEY_RELEASE);
	CHECK(p->iSelections == 1 && strcmp(xuiInputGetText(p->pOutside), "Outside ") == 0);

	open_for_external_focus(p);
	translated_space(p, iSpaceScan);
	CHECK(p->iSelections == 1 && xuiGetFocusWidget(p->pContext) == p->pOutside &&
		strcmp(xuiInputGetText(p->pOutside), "Outside") == 0);
	check_release_focus(p, pRoot);
	xuiWidgetDestroy(p->pOutside);
	p->pOutside = NULL;
	p->bFocusOutsideOnSelect = 0;
}

static void check_mode(fixture_t* p, xui_widget pRoot, int iMode)
{
	const char* arrItems[] = {"First", "Second", "Third"};
	xui_combobox_desc_t tDesc = {.iSize = sizeof(tDesc), .iMode = iMode, .iItemCount = 3, .arrItems = arrItems};
	int bEdit = iMode == XUI_COMBOBOX_MODE_EDIT;
	int iRet = xuiComboBoxCreate(p->pContext, &p->pCombo, &tDesc);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(p->pCombo, (xui_rect_t){24, 20, 176, 30});
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pRoot, p->pCombo);
	if ( iRet == XUI_OK ) iRet = xuiComboBoxSetSelect(p->pCombo, selected, p);
	if ( iRet == XUI_OK ) iRet = xuiComboBoxSetTextChange(p->pCombo, text_changed, p);
	if ( iRet == XUI_OK ) iRet = xuiLayout(p->pContext);
	CHECK(iRet == XUI_OK);
	if ( iRet == XUI_OK ) {
		p->pReturn = bEdit ? xuiComboBoxGetInputWidget(p->pCombo) : p->pCombo;
		p->pMenu = xuiComboBoxGetMenuWidget(p->pCombo);
		check_toggles(p);
		check_activation(p, bEdit, VK_RETURN, 0x1cu);
		check_activation(p, bEdit, VK_SPACE, 0x39u);
		check_escape(p);
		check_pointer(p);
		check_clipped_release(p);
		if ( bEdit ) {
			check_interleaved_activation(p, VK_RETURN, 0x1cu, 0);
			check_interleaved_activation(p, VK_ESCAPE, 1u, 0);
			check_input_boundaries(p);
			check_external_focus(p, pRoot);
		}
	}
	if ( p->pCombo != NULL ) xuiWidgetDestroy(p->pCombo);
	p->pCombo = NULL;
}

static int frame(void* pUser)
{
	xui_test_proxy_state_t tProxy;
	xui_widget pRoot = NULL;
	fixture_t tFixture = {0};
	int iRet;
	(void)pUser;
	bRan = 1;
	tFixture.pWindow = (HWND)xgePlatformNativeHandle();
	CHECK(tFixture.pWindow != NULL && IsWindow(tFixture.pWindow));
	xuiTestProxyInit(&tProxy);
	iRet = xuiCreate(&tFixture.pContext);
	if ( iRet == XUI_OK ) iRet = xuiSetProxy(tFixture.pContext, &tProxy.tProxy);
	if ( iRet == XUI_OK ) iRet = xuiSetViewportSize(tFixture.pContext, WIDTH, HEIGHT);
	if ( iRet == XUI_OK ) iRet = xuiWidgetCreate(tFixture.pContext, &pRoot);
	if ( iRet == XUI_OK ) iRet = xuiSetRootWidget(tFixture.pContext, pRoot);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetDefaultAction(pRoot, default_action, &tFixture);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetCancelAction(pRoot, cancel_action, &tFixture);
	if ( iRet == XUI_OK ) iRet = xuiProxyXgePumpInput(tFixture.pContext);
	CHECK(iRet == XUI_OK);
	if ( iFailures == 0 ) {
		check_mode(&tFixture, pRoot, XUI_COMBOBOX_MODE_SELECT);
		check_mode(&tFixture, pRoot, XUI_COMBOBOX_MODE_EDIT);
	}
	if ( tFixture.pContext != NULL ) xuiDestroy(tFixture.pContext);
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	wchar_t sName[64];
	HDESK pOriginal = GetThreadDesktop(GetCurrentThreadId());
	swprintf(sName, sizeof(sName) / sizeof(sName[0]), L"XUI-ComboBox-Audit-%lu", GetCurrentProcessId());
	HDESK pDesktop = CreateDesktopW(sName, NULL, NULL, 0, GENERIC_ALL, NULL);
	if ( pDesktop == NULL || !SetThreadDesktop(pDesktop) ) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if ( pDesktop != NULL ) CloseDesktop(pDesktop);
		return 2;
	}
	xge_desc_t tDesc = {.sTitle = "ComboBox Win32 activation", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int iRet = xgeInit(&tDesc);
	if ( iRet == XGE_OK ) {
		iRet = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(pOriginal);
	CloseDesktop(pDesktop);
	printf("ComboBox Win32 activation: %d checks, %d failures; frame=%d status=%d\n", iChecks, iFailures, bRan, iRet);
	return iRet != XGE_OK || !bRan ? 2 : iFailures != 0;
}
