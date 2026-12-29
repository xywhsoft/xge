#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdio.h>

#include "xge.h"
#include "xui_test_recorder.h"

enum { WIDTH = 320, HEIGHT = 200 };
#define KEY_FIRST 1u
#define KEY_REPEAT 0x40000001u
#define KEY_RELEASE 0xc0000001u

typedef struct fixture_t {
	HWND pWindow;
	HANDLE pWorker;
	xui_test_recorder_t hooks;
	xui_context pContext;
	xui_widget pOwner, pPanel;
	DWORD iStarted;
	int iChanges;
	int iFailures;
} fixture_t;

#define REQUIRE(c) do { if ( !(c) ) { fprintf(stderr, "Cascader Win32 line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define HR(c) do { HRESULT hr_ = (c); if ( FAILED(hr_) ) { \
	fprintf(stderr, "Cascader UIA line %d: %08lx: %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(2); } } while (0)

static IUIAutomationElement* find_named(IUIAutomation* pClient, IUIAutomationElement* pParent, const wchar_t* sName)
{
	IUIAutomationCondition* pCondition = NULL;
	IUIAutomationElement* pResult = NULL;
	VARIANT tValue;
	VariantInit(&tValue);
	tValue.vt = VT_BSTR;
	tValue.bstrVal = SysAllocString(sName);
	REQUIRE(tValue.bstrVal != NULL);
	HR(IUIAutomation_CreatePropertyCondition(pClient, UIA_NamePropertyId, tValue, &pCondition));
	VariantClear(&tValue);
	HR(IUIAutomationElement_FindFirst(pParent, TreeScope_Descendants, pCondition, &pResult));
	IUIAutomationCondition_Release(pCondition);
	return pResult;
}

static DWORD WINAPI accessibility(void* pUser)
{
	fixture_t* p = pUser;
	IUIAutomation* pClient = NULL;
	IUIAutomationElement *pHost = NULL, *pOwner, *pRow;
	IUIAutomationExpandCollapsePattern* pExpand = NULL;
	IUnknown* pValue = NULL;
	CONTROLTYPEID iRole;
	enum ExpandCollapseState iState;
	RECT tBounds;
	BOOL bFocused;
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&pClient));
	HR(IUIAutomation_ElementFromHandle(pClient, p->pWindow, &pHost));
	REQUIRE(pHost != NULL);
	pOwner = find_named(pClient, pHost, L"Choose region");
	REQUIRE(pOwner != NULL);
	HR(IUIAutomationElement_get_CurrentControlType(pOwner, &iRole));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(pOwner, &tBounds));
	REQUIRE(iRole == UIA_ComboBoxControlTypeId && tBounds.right > tBounds.left && tBounds.bottom > tBounds.top);
	HR(IUIAutomationElement_GetCurrentPattern(pOwner, UIA_ExpandCollapsePatternId, (IUnknown**)&pExpand));
	REQUIRE(pExpand != NULL);
	HR(IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(pExpand, &iState));
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(pOwner, &bFocused));
	REQUIRE(iState == ExpandCollapseState_Collapsed && bFocused);
	HR(IUIAutomationExpandCollapsePattern_Expand(pExpand));
	HR(IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(pExpand, &iState));
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(pOwner, &bFocused));
	REQUIRE(iState == ExpandCollapseState_Expanded && !bFocused);
	HR(IUIAutomationElement_GetCurrentPattern(pOwner, UIA_ValuePatternId, &pValue));
	pRow = find_named(pClient, pHost, L"East choice");
	printf("Cascader UIA: ComboBox bounds, ExpandCollapse and owner focus; committed ValuePattern=%s, expanded row=%s\n",
		pValue != NULL ? "present" : "absent", pRow != NULL ? "present" : "absent");
	HR(IUIAutomationExpandCollapsePattern_Collapse(pExpand));
	HR(IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(pExpand, &iState));
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(pOwner, &bFocused));
	REQUIRE(iState == ExpandCollapseState_Collapsed && bFocused);
	if ( pRow != NULL ) IUIAutomationElement_Release(pRow);
	if ( pValue != NULL ) IUnknown_Release(pValue);
	IUIAutomationExpandCollapsePattern_Release(pExpand);
	IUIAutomationElement_Release(pOwner);
	IUIAutomationElement_Release(pHost);
	IUIAutomation_Release(pClient);
	CoUninitialize();
	return 0;
}

static void changed(xui_widget pOwner, int iLeaf, const int* arrPath, int iDepth, void* pUser)
{
	fixture_t* p = pUser;
	(void)arrPath;
	(void)iDepth;
	++p->iChanges;
	REQUIRE(iLeaf == xuiCascaderGetSelectedLeaf(pOwner));
	REQUIRE(!xuiCascaderIsOpen(pOwner) && xuiGetFocusWidget(p->pContext) == pOwner);
}

static void key(fixture_t* p, UINT iKey, unsigned iScan, unsigned iFlags)
{
	UINT iMessage = iFlags == KEY_RELEASE ? WM_KEYUP : WM_KEYDOWN;
	LPARAM iParam = (LPARAM)((iScan << 16) | iFlags);
	SendMessageW(p->pWindow, iMessage, iKey, iParam);
	/* SendMessage bypasses TranslateMessage. */
	if ( iMessage == WM_KEYDOWN && iKey == VK_SPACE ) SendMessageW(p->pWindow, WM_CHAR, ' ', iParam);
	REQUIRE(xuiPumpInput(p->pContext) == XUI_OK && xuiDispatchPendingEvents(p->pContext) == XUI_OK);
}

static void expect_state(fixture_t* p, const char* sStep, int bOpen, int iLeaf, int iChanges)
{
	int bActualOpen = xuiCascaderIsOpen(p->pOwner);
	int iActualLeaf = xuiCascaderGetSelectedLeaf(p->pOwner);
	xui_widget pFocus = xuiGetFocusWidget(p->pContext);
	if ( bActualOpen == bOpen && iActualLeaf == iLeaf && p->iChanges == iChanges &&
	     pFocus == (bOpen ? p->pPanel : p->pOwner) ) return;
	++p->iFailures;
	fprintf(stderr, "%s: open=%d leaf=%d changes=%d focus=%s (expected %d, %d, %d, %s)\n", sStep,
		bActualOpen, iActualLeaf, p->iChanges, pFocus == p->pPanel ? "panel" : (pFocus == p->pOwner ? "owner" : "other"),
		bOpen, iLeaf, iChanges, bOpen ? "panel" : "owner");
}

static void reset(fixture_t* p)
{
	REQUIRE(xuiCascaderClose(p->pOwner) == XUI_OK && xuiCascaderClear(p->pOwner) == XUI_OK);
	REQUIRE(xuiSetFocusWidget(p->pContext, p->pOwner) == XUI_OK && xuiDispatchPendingEvents(p->pContext) == XUI_OK);
	p->iChanges = 0;
}

static void activation(fixture_t* p, const char* sKey, UINT iKey, unsigned iScan)
{
	char sStep[80];
	reset(p);
	key(p, iKey, iScan, KEY_FIRST);
	snprintf(sStep, sizeof(sStep), "%s first open", sKey);
	expect_state(p, sStep, 1, -1, 0);
	key(p, iKey, iScan, KEY_REPEAT);
	snprintf(sStep, sizeof(sStep), "%s repeat after open", sKey);
	expect_state(p, sStep, 1, -1, 0);
	key(p, iKey, iScan, KEY_RELEASE);

	/* Start the commit half from the same state on fixed and unfixed builds. */
	reset(p);
	key(p, iKey, iScan, KEY_FIRST);
	key(p, iKey, iScan, KEY_RELEASE);
	key(p, VK_DOWN, 0x150u, KEY_FIRST);
	key(p, VK_DOWN, 0x150u, KEY_REPEAT);
	key(p, VK_DOWN, 0x150u, KEY_RELEASE);
	key(p, iKey, iScan, KEY_FIRST);
	snprintf(sStep, sizeof(sStep), "%s fresh commit after repeated Down", sKey);
	expect_state(p, sStep, 0, 2, 1);
	key(p, iKey, iScan, KEY_REPEAT);
	snprintf(sStep, sizeof(sStep), "%s repeat after commit", sKey);
	expect_state(p, sStep, 0, 2, 1);
	key(p, iKey, iScan, KEY_RELEASE);
}

static void toggle(fixture_t* p)
{
	reset(p);
	key(p, VK_F4, 0x3eu, KEY_FIRST);
	expect_state(p, "F4 first open", 1, -1, 0);
	key(p, VK_F4, 0x3eu, KEY_REPEAT);
	expect_state(p, "F4 repeat after open", 1, -1, 0);
	key(p, VK_F4, 0x3eu, KEY_RELEASE);
	reset(p);
	key(p, VK_F4, 0x3eu, KEY_FIRST);
	key(p, VK_F4, 0x3eu, KEY_RELEASE);
	key(p, VK_F4, 0x3eu, KEY_FIRST);
	expect_state(p, "F4 fresh close", 0, -1, 0);
	key(p, VK_F4, 0x3eu, KEY_REPEAT);
	expect_state(p, "F4 repeat after close", 0, -1, 0);
	key(p, VK_F4, 0x3eu, KEY_RELEASE);
}

static void branch_activation(fixture_t* p)
{
	static const xui_cascader_item_t arrItems[] = {
		{"Branch", 1, -1, 0u, NULL},
		{"Leaf", 2, 0, XUI_CASCADER_ITEM_LEAF, NULL}
	};
	reset(p);
	REQUIRE(xuiCascaderSetItems(p->pOwner, arrItems, 2) == XUI_OK);
	key(p, VK_F4, 0x3eu, KEY_FIRST);
	key(p, VK_F4, 0x3eu, KEY_RELEASE);
	key(p, VK_SPACE, 0x39u, KEY_FIRST);
	expect_state(p, "Space first branch activation", 1, -1, 0);
	REQUIRE(xuiCascaderGetColumnCount(p->pOwner) == 2);
	key(p, VK_SPACE, 0x39u, KEY_REPEAT);
	expect_state(p, "Space repeat after branch activation", 1, -1, 0);
	key(p, VK_SPACE, 0x39u, KEY_RELEASE);
	if ( !xuiCascaderIsOpen(p->pOwner) ) return;
	key(p, VK_SPACE, 0x39u, KEY_FIRST);
	expect_state(p, "Space fresh child commit", 0, 1, 1);
	key(p, VK_SPACE, 0x39u, KEY_RELEASE);
}

static void setup(fixture_t* p)
{
	static const xui_cascader_item_t arrItems[] = {
		{"North choice", 1, -1, XUI_CASCADER_ITEM_LEAF, NULL},
		{"East choice", 2, -1, XUI_CASCADER_ITEM_LEAF, NULL},
		{"South choice", 3, -1, XUI_CASCADER_ITEM_LEAF, NULL}
	};
	const xui_cascader_desc_t tDesc = {.iSize = sizeof(tDesc), .arrItems = arrItems, .iItemCount = 3,
		.sPlaceholder = "Choose region"};
	const int iSelected = 2;
	xui_widget pRoot;
	p->pWindow = (HWND)xgePlatformNativeHandle();
	REQUIRE(p->pWindow != NULL && IsWindow(p->pWindow));
	xuiTestRecorderInit(&p->hooks);
	REQUIRE(xuiTestCreate(&p->hooks.hooks, NULL, &p->pContext) == XUI_OK);
	REQUIRE(xuiSetViewportSize(p->pContext, WIDTH, HEIGHT) == XUI_OK);
	REQUIRE(xuiWidgetCreate(p->pContext, &pRoot) == XUI_OK && xuiSetRootWidget(p->pContext, pRoot) == XUI_OK);
	REQUIRE(xuiWidgetSetRect(pRoot, (xui_rect_t){0, 0, WIDTH, HEIGHT}) == XUI_OK);
	REQUIRE(xuiCascaderCreate(p->pContext, &p->pOwner, &tDesc) == XUI_OK);
	REQUIRE(xuiWidgetSetRect(p->pOwner, (xui_rect_t){24, 20, 176, 30}) == XUI_OK);
	REQUIRE(xuiWidgetAddChild(pRoot, p->pOwner) == XUI_OK && xuiCascaderSetChange(p->pOwner, changed, p) == XUI_OK);
	REQUIRE(xuiCascaderSetSelectedPath(p->pOwner, &iSelected, 1) == XUI_OK && xuiCascaderGetSelectedLeaf(p->pOwner) == 1);
	p->pPanel = xuiCascaderGetPanelWidget(p->pOwner);
	REQUIRE(p->pPanel != NULL && xuiSetFocusWidget(p->pContext, p->pOwner) == XUI_OK);
	REQUIRE(xuiLayout(p->pContext) == XUI_OK);
}

static int frame(void* pUser)
{
	fixture_t* p = pUser;
	REQUIRE(GetTickCount() - p->iStarted < 20000);
	if ( p->pContext == NULL ) setup(p);
	REQUIRE(xuiPumpInput(p->pContext) == XUI_OK && xuiDispatchPendingEvents(p->pContext) == XUI_OK);
	REQUIRE(xuiLayout(p->pContext) == XUI_OK);
	if ( p->pWorker == NULL ) {
		/* The host reports UIA focus only while its HWND has keyboard focus. */
		SetFocus(p->pWindow);
		REQUIRE(GetFocus() == p->pWindow);
		p->pWorker = CreateThread(NULL, 0, accessibility, p, 0, NULL);
		REQUIRE(p->pWorker != NULL);
	} else if ( WaitForSingleObject(p->pWorker, 0) == WAIT_OBJECT_0 ) {
		DWORD iResult;
		REQUIRE(GetExitCodeThread(p->pWorker, &iResult) && iResult == 0);
		activation(p, "Enter", VK_RETURN, 0x1cu);
		activation(p, "Space", VK_SPACE, 0x39u);
		toggle(p);
		branch_activation(p);
		xgeQuit();
	}
	return XGE_OK;
}

int main(void)
{
	fixture_t tFixture = {0};
	const xge_desc_t tDesc = {.sTitle = "Cascader Win32 activation", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	tFixture.iStarted = GetTickCount();
	REQUIRE(xgeInit(&tDesc) == XGE_OK);
	REQUIRE(xgeRun(frame, &tFixture) == XGE_OK && tFixture.pWorker != NULL);
	xuiDestroy(tFixture.pContext);
	CloseHandle(tFixture.pWorker);
	xgeUnit();
	printf("Cascader Win32 keyboard: %d failures\n", tFixture.iFailures);
	return tFixture.iFailures != 0;
}
