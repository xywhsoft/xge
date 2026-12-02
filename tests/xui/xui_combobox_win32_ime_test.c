#include "xge.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

enum { WIDTH = 320, HEIGHT = 200 };

typedef struct fixture_t {
	HWND pWindow;
	xui_context pContext;
	xui_widget pCombo, pInput, pMenu;
	int iCompositionEvents;
	int iPreedits;
	int iTextChanges, iSelections;
	int iMarkStart, iMarkEnd;
	int bDestroyOnEnd;
	char sMarked[32], sLastPreedit[32];
} fixture_t;

static int iChecks, iFailures, iRegressionFailures, bRan, bSetup, bNativeIme;
static const char* sCase = "setup";

#define CHECK(expr) do { ++iChecks; if ( !(expr) ) { ++iFailures; \
	fprintf(stderr, "%s line %d: %s\n", sCase, __LINE__, #expr); } } while (0)

#define CHECK_REGRESSION(expr) do { ++iChecks; if ( !(expr) ) { ++iRegressionFailures; \
	fprintf(stderr, "%s missing composition end, line %d: %s\n", sCase, __LINE__, #expr); } } while (0)

static int edit_event(xui_widget pWidget, const xui_edit_event_t* pEvent, void* pUser)
{
	fixture_t* p = pUser;
	if ( pEvent->iType == XUI_EDIT_EVENT_COMPOSITION_CHANGED ) {
		++p->iCompositionEvents;
		CHECK(pWidget == p->pCombo && pEvent->bValid && pEvent->sText != NULL);
		p->iMarkStart = pEvent->iCompositionStart;
		p->iMarkEnd = pEvent->iCompositionEnd;
		snprintf(p->sMarked, sizeof(p->sMarked), "%s", pEvent->sText != NULL ? pEvent->sText : "");
		if ( pEvent->iTextSize > 0 ) {
			++p->iPreedits;
			memcpy(p->sLastPreedit, p->sMarked, sizeof(p->sLastPreedit));
		}
		else if ( p->bDestroyOnEnd ) {
			p->bDestroyOnEnd = 0;
			CHECK(xuiWidgetDestroyChecked(pWidget) == XUI_OK);
			p->pCombo = NULL;
		}
	}
	return XUI_OK;
}

static void text_changed(xui_widget pWidget, const char* sText, void* pUser)
{
	(void)pWidget;
	(void)sText;
	++((fixture_t*)pUser)->iTextChanges;
}

static void selected(xui_widget pWidget, int iIndex, int iValue, void* pUser)
{
	(void)pWidget;
	(void)iIndex;
	(void)iValue;
	++((fixture_t*)pUser)->iSelections;
}

static void pump(fixture_t* p)
{
	CHECK(xuiProxyXgePumpInput(p->pContext) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(p->pContext) == XUI_OK);
}

static void ime(fixture_t* p, int iType, const char* sText)
{
	int iSize = (int)strlen(sText);
	xge_input_event_t tEvent = {.iSize = sizeof(tEvent), .iType = iType,
		.sText = sText, .iTextSize = iSize, .iCursor = iSize,
		.iSelectStart = iSize, .iSelectEnd = iSize};
	CHECK(xgeInputEventPost(&tEvent) == XGE_OK);
	pump(p);
}

static void f4(fixture_t* p)
{
	SendMessageW(p->pWindow, WM_KEYDOWN, VK_F4, 0x003e0001L);
	SendMessageW(p->pWindow, WM_KEYUP, VK_F4, 0xc03e0001L);
	pump(p);
}

static void reset(fixture_t* p)
{
	CHECK(xuiComboBoxClose(p->pCombo) == XUI_OK);
	CHECK(xuiComboBoxSetText(p->pCombo, "seed") == XUI_OK);
	CHECK(xuiSetFocusWidget(p->pContext, p->pInput) == XUI_OK);
	CHECK(xuiInputSetSelection(p->pInput, 1, 3) == XUI_OK);
	pump(p);
	p->iCompositionEvents = p->iPreedits = p->iTextChanges = p->iSelections = 0;
	p->sMarked[0] = p->sLastPreedit[0] = '\0';
}

static void expect_canceled(fixture_t* p, const char* sSubmitted)
{
	int bMatched = strcmp(p->sLastPreedit, sSubmitted) == 0;
	printf("%s: preedits=%d payload-match=%d composition-events=%d last-bytes=%zu\n",
		sCase, p->iPreedits, bMatched, p->iCompositionEvents, strlen(p->sMarked));
	CHECK(p->iPreedits == 1 && bMatched);
	CHECK_REGRESSION(p->iCompositionEvents == 2 && p->sMarked[0] == '\0' &&
		p->iMarkStart == 0 && p->iMarkEnd == 0);
}

static void check_native_messages(fixture_t* p)
{
	sCase = "Win32 composition messages";
	reset(p);
	SendMessageW(p->pWindow, WM_IME_STARTCOMPOSITION, 0, 0);
	pump(p);
	bNativeIme = p->iCompositionEvents > 0;
	SendMessageW(p->pWindow, WM_IME_ENDCOMPOSITION, 0, 0);
	pump(p);
	if ( bNativeIme ) CHECK(p->iCompositionEvents == 2 && p->iMarkStart == 0 && p->iMarkEnd == 0);

	/* Real HWND blur is a second native cancel path, even without an IMM preedit. */
	ime(p, XGE_EVENT_IME_UPDATE, "blur-mark");
	CHECK(strcmp(p->sMarked, "blur-mark") == 0);
	int iBefore = p->iCompositionEvents;
	SendMessageW(p->pWindow, WM_KILLFOCUS, 0, 0);
	pump(p);
	CHECK(p->iCompositionEvents == iBefore + 1 && p->sMarked[0] == '\0');
	CHECK(strcmp(xuiComboBoxGetText(p->pCombo), "seed") == 0 && p->iTextChanges == 0);
	SendMessageW(p->pWindow, WM_SETFOCUS, 0, 0);
	pump(p);
}

static void check_popup_handoff(fixture_t* p)
{
	int iStart, iEnd;
	sCase = "Win32 F4 while composing";
	reset(p);
	ime(p, XGE_EVENT_IME_UPDATE, "\xe3\x81\x82");
	CHECK(p->iCompositionEvents == 1 && strcmp(p->sMarked, "\xe3\x81\x82") == 0 &&
		p->iMarkStart == 1 && p->iMarkEnd == 4);
	f4(p);
	CHECK(xuiComboBoxIsOpen(p->pCombo) && xuiGetFocusWidget(p->pContext) == p->pMenu);
	expect_canceled(p, "\xe3\x81\x82");
	CHECK(strcmp(xuiComboBoxGetText(p->pCombo), "seed") == 0 && p->iTextChanges == 0 && p->iSelections == 0);
	xuiInputGetSelection(p->pInput, &iStart, &iEnd);
	CHECK(iStart == 1 && iEnd == 3);
	int iAfterOpen = p->iCompositionEvents;
	f4(p);
	CHECK(!xuiComboBoxIsOpen(p->pCombo) && xuiGetFocusWidget(p->pContext) == p->pInput);
	SendMessageW(p->pWindow, WM_IME_ENDCOMPOSITION, 0, 0);
	pump(p);
	CHECK(p->iCompositionEvents == iAfterOpen);

	/* A new owner session still accepts a normal commit with a replacement anchor. */
	ime(p, XGE_EVENT_IME_UPDATE, "new-mark");
	CHECK(strcmp(p->sMarked, "new-mark") == 0 && p->iMarkStart == 1);
	ime(p, XGE_EVENT_IME_COMMIT, "!");
	CHECK(p->iCompositionEvents == iAfterOpen + 2 && p->sMarked[0] == '\0');
	CHECK(strcmp(xuiComboBoxGetText(p->pCombo), "s!d") == 0 && p->iTextChanges == 1 && p->iSelections == 0);
}

static void check_rapid_toggle(fixture_t* p, int bQueued)
{
	sCase = bQueued ? "queued preedit and rapid toggle" : "delivered preedit and rapid toggle";
	reset(p);
	if ( bQueued ) {
		xui_ime_composition_t tComposition = {.iSize = sizeof(tComposition), .sText = "queued",
			.iTextSize = 6, .iCursor = 6, .bActive = 1};
		CHECK(xuiInputImeCompositionEx(p->pContext, &tComposition) == XUI_OK);
	} else {
		ime(p, XGE_EVENT_IME_UPDATE, "delivered");
		CHECK(strcmp(p->sMarked, "delivered") == 0);
	}
	CHECK(xuiComboBoxToggle(p->pCombo) == XUI_OK && xuiGetFocusWidget(p->pContext) == p->pMenu);
	CHECK(xuiComboBoxToggle(p->pCombo) == XUI_OK && xuiGetFocusWidget(p->pContext) == p->pInput);
	CHECK(p->iCompositionEvents == (bQueued ? 0 : 1));
	pump(p);
	expect_canceled(p, bQueued ? "queued" : "delivered");
	CHECK(!xuiComboBoxIsOpen(p->pCombo) && xuiGetFocusWidget(p->pContext) == p->pInput);
	CHECK(strcmp(xuiComboBoxGetText(p->pCombo), "seed") == 0 && p->iTextChanges == 0 && p->iSelections == 0);
	SendMessageW(p->pWindow, WM_CHAR, 'x', 1);
	pump(p);
	CHECK(strcmp(xuiComboBoxGetText(p->pCombo), "sxd") == 0 && p->iTextChanges == 1);
}

static void check_already_ended(fixture_t* p)
{
	sCase = "preedit ended before popup";
	reset(p);
	ime(p, XGE_EVENT_IME_UPDATE, "finished");
	ime(p, XGE_EVENT_IME_END, "");
	CHECK(p->iCompositionEvents == 2 && p->sMarked[0] == '\0');
	f4(p);
	CHECK(xuiComboBoxIsOpen(p->pCombo));
	f4(p);
	CHECK(!xuiComboBoxIsOpen(p->pCombo) && xuiGetFocusWidget(p->pContext) == p->pInput);
	CHECK(p->iCompositionEvents == 2 && p->iTextChanges == 0 && p->iSelections == 0);
}

static void check_destroy_on_end(fixture_t* p)
{
	sCase = "destroy ComboBox from end callback";
	reset(p);
	ime(p, XGE_EVENT_IME_UPDATE, "destroy");
	p->bDestroyOnEnd = 1;
	f4(p);
	expect_canceled(p, "destroy");
	if ( p->iCompositionEvents == 2 ) CHECK(p->pCombo == NULL && !p->bDestroyOnEnd);
	p->bDestroyOnEnd = 0;
}

static int frame(void* pUser)
{
	xui_test_proxy_state_t tProxy;
	xui_widget pRoot = NULL;
	fixture_t tFixture = {0};
	const char* arrItems[] = {"First", "Second"};
	xui_combobox_desc_t tDesc = {.iSize = sizeof(tDesc), .iMode = XUI_COMBOBOX_MODE_EDIT,
		.iItemCount = 2, .arrItems = arrItems};
	(void)pUser;
	bRan = 1;
	tFixture.pWindow = (HWND)xgePlatformNativeHandle();
	CHECK(tFixture.pWindow != NULL && IsWindow(tFixture.pWindow));
	int iImeMode = xgeImeSetMode(XGE_IME_MODE_COMPOSITION);
	CHECK(iImeMode == XGE_OK || iImeMode == XGE_ERROR_UNSUPPORTED);
	xuiTestProxyInit(&tProxy);
	int iRet = xuiCreate(&tFixture.pContext);
	if ( iRet == XUI_OK ) iRet = xuiSetProxy(tFixture.pContext, &tProxy.tProxy);
	if ( iRet == XUI_OK ) iRet = xuiSetViewportSize(tFixture.pContext, WIDTH, HEIGHT);
	if ( iRet == XUI_OK ) iRet = xuiWidgetCreate(tFixture.pContext, &pRoot);
	if ( iRet == XUI_OK ) iRet = xuiSetRootWidget(tFixture.pContext, pRoot);
	if ( iRet == XUI_OK ) iRet = xuiComboBoxCreate(tFixture.pContext, &tFixture.pCombo, &tDesc);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(tFixture.pCombo, (xui_rect_t){24, 20, 176, 30});
	if ( iRet == XUI_OK ) iRet = xuiWidgetAddChild(pRoot, tFixture.pCombo);
	if ( iRet == XUI_OK ) iRet = xuiEditSetEvent(tFixture.pCombo, edit_event, &tFixture);
	if ( iRet == XUI_OK ) iRet = xuiComboBoxSetTextChange(tFixture.pCombo, text_changed, &tFixture);
	if ( iRet == XUI_OK ) iRet = xuiComboBoxSetSelect(tFixture.pCombo, selected, &tFixture);
	if ( iRet == XUI_OK ) iRet = xuiLayout(tFixture.pContext);
	CHECK(iRet == XUI_OK);
	if ( !iFailures ) {
		tFixture.pInput = xuiComboBoxGetInputWidget(tFixture.pCombo);
		tFixture.pMenu = xuiComboBoxGetMenuWidget(tFixture.pCombo);
		CHECK(tFixture.pInput != NULL && tFixture.pMenu != NULL);
	}
	if ( !iFailures ) {
		bSetup = 1;
		check_native_messages(&tFixture);
		check_popup_handoff(&tFixture);
		check_rapid_toggle(&tFixture, 0);
		check_rapid_toggle(&tFixture, 1);
		check_already_ended(&tFixture);
		check_destroy_on_end(&tFixture);
	}
	if ( tFixture.pContext != NULL ) xuiDestroy(tFixture.pContext);
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	wchar_t sName[64];
	HDESK pOriginal = GetThreadDesktop(GetCurrentThreadId());
	swprintf(sName, sizeof(sName) / sizeof(sName[0]), L"XUI-ComboBox-IME-%lu", GetCurrentProcessId());
	HDESK pDesktop = CreateDesktopW(sName, NULL, NULL, 0, GENERIC_ALL, NULL);
	if ( pDesktop == NULL || !SetThreadDesktop(pDesktop) ) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if ( pDesktop != NULL ) CloseDesktop(pDesktop);
		return 2;
	}
	xge_desc_t tDesc = {.sTitle = "ComboBox Win32 IME", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int iRet = xgeInit(&tDesc);
	if ( iRet == XGE_OK ) {
		iRet = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(pOriginal);
	CloseDesktop(pDesktop);
	printf("ComboBox Win32 IME: %d checks, %d lifecycle failures, %d other failures; frame=%d setup=%d status=%d; WM_IME preedit=%d\n",
		iChecks, iRegressionFailures, iFailures, bRan, bSetup, iRet, bNativeIme);
	return iRet != XGE_OK || !bSetup || iFailures ? 2 : iRegressionFailures != 0;
}
