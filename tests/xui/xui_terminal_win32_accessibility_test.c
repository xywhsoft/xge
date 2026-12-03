#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include "xui_accessibility_text_internal.h"
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"
#include <stdio.h>
#include <string.h>
#include <wchar.h>

enum { ENABLE = 1, DISABLE, CURSOR_ONLY, MUTATE, DESTROY, COLLECT, HISTORY_BUDGET };
static xui_context context;
static xui_widget terminal;
static LONG checks, failures;
static int text_events, selection_events;
static const wchar_t combining[] = L"e\x0301\x0323";
static const wchar_t transcript[] = L"one\ne\x0301\x0323\x754c!\nthree\nfour\nfive";

#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "setup %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define OK(c) REQUIRE((c) == XUI_OK)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr, "line %d: %08lx: %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(2); } } while (0)
#define CHECK(c) do { InterlockedIncrement(&checks); if (!(c)) { fprintf(stderr, "check %d: %s\n", __LINE__, #c); InterlockedIncrement(&failures); } } while (0)

static void history_budget(void)
{
	enum { ROWS = 2048, RECORD = 10 };
	static char output[ROWS * RECORD];
	xui_internal_accessible_text_request request = {.kind = XUI_INTERNAL_TEXT_DOCUMENT};
	xui_internal_accessible_text_range* range = NULL;
	xallocationbudget* budget = NULL;
	xallocationscope scope = {0};
	xallocationbudgetinfo cold = {.Size = sizeof(cold)}, warm = {.Size = sizeof(warm)};
	uint64_t bytes = 0;
	for ( int i = 0; i < ROWS; ++i ) memcpy(output + i * RECORD, "\r\nabcdefgh", RECORD);
	OK(xuiTerminalSetScrollbackLimit(terminal, ROWS + 32));
	OK(xuiTerminalWrite(terminal, output, sizeof(output)));
	OK(xuiTerminalFlush(terminal));
	REQUIRE(xrtAllocationBudgetCreate(1, &budget) && xrtAllocationBudgetEnter(budget, &scope));
	OK(xuiInternalAccessibilityCreateTextRange(terminal, 1, &request, &range));
	CHECK(range->ops->getText(range, NULL, 0, &bytes) == XUI_ERROR_INVALID_STATE);
	REQUIRE(xrtAllocationBudgetLeave(&scope) && xrtAllocationBudgetInfo(budget, &cold));
	xrtErrorFree(xrtTakeError());
	CHECK(cold.Rejections == 1 && cold.LiveBytes == 0);
	OK(range->ops->getText(range, NULL, 0, &bytes));
	CHECK(bytes >= ROWS * (RECORD - 1));
	REQUIRE(xrtAllocationBudgetEnter(budget, &scope));
	for ( int i = 0; i < 32; ++i ) OK(range->ops->getText(range, NULL, 0, &bytes));
	REQUIRE(xrtAllocationBudgetLeave(&scope) && xrtAllocationBudgetInfo(budget, &warm));
	CHECK(warm.Rejections == cold.Rejections && warm.LiveBytes == 0 && warm.PeakBytes == 0);
	printf("Terminal cached history: %llu bytes; 32 warm reads within one-byte XRT budget\n",
		(unsigned long long)bytes);
	range->ops->release(range);
	xrtAllocationBudgetFree(budget);
}

static void events(xui_context ctx, xui_widget widget, const xui_accessibility_event_t* event, void* user)
{
	(void)ctx; (void)user;
	if ( widget != terminal ) return;
	if ( event->iType == XUI_ACCESSIBLE_EVENT_VALUE_CHANGED ) ++text_events;
	if ( event->iType == XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED ) ++selection_events;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	if ( message == WM_APP ) {
		switch ( wp ) {
		case ENABLE: OK(xuiWidgetSetEnabled(terminal, 1)); break;
		case DISABLE: OK(xuiWidgetSetEnabled(terminal, 0)); break;
		case CURSOR_ONLY: OK(xuiTerminalWriteText(terminal, "\x1b[3;1H\x1b[31m")); OK(xuiTerminalFlush(terminal)); break;
		case MUTATE: OK(xuiTerminalWriteText(terminal, "\x1b[3;5H+")); OK(xuiTerminalFlush(terminal)); break;
		case HISTORY_BUDGET: history_budget(); break;
		case DESTROY: xuiWidgetDestroy(terminal); terminal = NULL; break;
		}
		OK(xuiUpdate(context, 0));
		if ( wp == COLLECT ) {
			char selection[64];
			REQUIRE(xuiTerminalGetSelectionText(terminal, selection, sizeof(selection)) >= 0);
			CHECK(strcmp(selection, "e\xCC\x81\xCC\xA3\xE7\x95\x8C") == 0);
			CHECK(selection_events == 1 && text_events == 0);
		} else if ( wp == CURSOR_ONLY ) {
			CHECK(text_events == 0 && selection_events == 1);
		} else if ( wp == MUTATE ) {
			CHECK(text_events == 1);
		}
		return 1;
	}
	return DefWindowProcW(window, message, wp, lp);
}

static IUIAutomationTextRange* first_range(IUIAutomationTextRangeArray* array)
{
	IUIAutomationTextRange* range = NULL;
	int count;
	REQUIRE(array);
	HR(IUIAutomationTextRangeArray_get_Length(array, &count));
	REQUIRE(count == 1);
	HR(IUIAutomationTextRangeArray_GetElement(array, 0, &range));
	REQUIRE(range);
	IUIAutomationTextRangeArray_Release(array);
	return range;
}

static bool range_text(IUIAutomationTextRange* range, const wchar_t* expected, bool exact)
{
	BSTR text = NULL;
	HRESULT hr = IUIAutomationTextRange_GetText(range, -1, &text);
	bool result = SUCCEEDED(hr) && text && (exact ? wcscmp(text, expected) == 0 : wcsstr(text, expected) != NULL);
	if ( !result ) fprintf(stderr, "Unexpected range: hr=%08lx actual=<%ls>, wanted=<%ls>\n",
		(unsigned long)hr, text ? text : L"(null)", expected);
	SysFreeString(text);
	return result;
}

static IUIAutomationTextRange* find(IUIAutomationTextRange* root, const wchar_t* text)
{
	BSTR wanted = SysAllocString(text);
	IUIAutomationTextRange* range = NULL;
	REQUIRE(wanted);
	HR(IUIAutomationTextRange_FindText(root, wanted, FALSE, FALSE, &range));
	SysFreeString(wanted);
	REQUIRE(range);
	return range;
}

static DWORD WINAPI client_thread(void* argument)
{
	HWND window = argument;
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *element = NULL;
	IUIAutomationCondition* condition = NULL;
	IUIAutomationTextPattern* text = NULL;
	IUIAutomationScrollPattern* scroll = NULL;
	VARIANT name = {.vt = VT_BSTR};
	CONTROLTYPEID role = 0;
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	REQUIRE(host);
	REQUIRE((name.bstrVal = SysAllocString(L"Terminal range fixture")) != NULL);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, name, &condition));
	HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, condition, &element));
	REQUIRE(element);
	HR(IUIAutomationElement_get_CurrentControlType(element, &role));
	HRESULT text_hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_TextPatternId,
		&IID_IUIAutomationTextPattern, (void**)&text);
	HRESULT scroll_hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_ScrollPatternId,
		&IID_IUIAutomationScrollPattern, (void**)&scroll);
	printf("Terminal role=%ld TextPattern=%d ScrollPattern=%d\n", (long)role, text != NULL, scroll != NULL);
	CHECK(role == UIA_DocumentControlTypeId);
	CHECK(SUCCEEDED(text_hr) && text);
	CHECK(SUCCEEDED(scroll_hr) && scroll);
	if ( !text || !scroll ) goto done;

	IUIAutomationTextRange *document, *selection, *visible, *row, *hit, *match, *updated;
	IUIAutomationTextRangeArray* ranges = NULL;
	SAFEARRAY* array = NULL;
	double percent, x, y;
	BOOL scrollable;
	enum SupportedTextSelection supported;
	HR(IUIAutomationTextPattern_get_SupportedTextSelection(text, &supported));
	CHECK(supported == SupportedTextSelection_Single);
	HR(IUIAutomationTextPattern_get_DocumentRange(text, &document));
	CHECK(range_text(document, transcript, true));
	HR(IUIAutomationTextPattern_GetSelection(text, &ranges));
	selection = first_range(ranges);
	CHECK(range_text(selection, combining, true));
	HR(IUIAutomationScrollPattern_get_CurrentVerticallyScrollable(scroll, &scrollable));
	CHECK(scrollable);
	HR(IUIAutomationScrollPattern_get_CurrentHorizontallyScrollable(scroll, &scrollable));
	CHECK(!scrollable);
	HR(IUIAutomationScrollPattern_get_CurrentVerticalScrollPercent(scroll, &percent));
	CHECK(percent == 100);
	HR(IUIAutomationTextPattern_GetVisibleRanges(text, &ranges));
	visible = first_range(ranges);
	CHECK(range_text(visible, L"three\nfour\nfive", true));
	IUIAutomationTextRange_Release(visible);
	HR(IUIAutomationTextRange_GetBoundingRectangles(selection, &array));
	CHECK(array && array->rgsabound[0].cElements == 0);
	if ( array ) SafeArrayDestroy(array);

	HR(IUIAutomationScrollPattern_SetScrollPercent(scroll, -1, 0));
	HR(IUIAutomationScrollPattern_get_CurrentVerticalScrollPercent(scroll, &percent));
	CHECK(percent == 0);
	HR(IUIAutomationTextRange_GetBoundingRectangles(selection, &array));
	REQUIRE(array && array->rgsabound[0].cElements == 4);
	double* box;
	HR(SafeArrayAccessData(array, (void**)&box));
	x = box[0] + box[2] * 0.25;
	y = box[1] + box[3] * 0.5;
	CHECK(box[2] == 8 && box[3] == 16);
	HR(SafeArrayUnaccessData(array));
	SafeArrayDestroy(array);
	HR(IUIAutomationTextPattern_RangeFromPoint(text, ((POINT){(LONG)x, (LONG)y}), &hit));
	CHECK(range_text(hit, L"", true));
	HR(IUIAutomationTextRange_ExpandToEnclosingUnit(hit, TextUnit_Character));
	CHECK(range_text(hit, combining, true));
	IUIAutomationTextRange_Release(hit);
	row = find(document, L"four");
	HR(IUIAutomationTextRange_ExpandToEnclosingUnit(row, TextUnit_Line));
	CHECK(range_text(row, L"four\n", true));
	HR(IUIAutomationTextRange_ScrollIntoView(row, FALSE));
	HR(IUIAutomationScrollPattern_get_CurrentVerticalScrollPercent(scroll, &percent));
	CHECK(percent > 0);
	IUIAutomationTextRange_Release(row);

	match = find(document, L"e\x0301\x0323\x754c");
	HR(IUIAutomationTextRange_Select(match));
	REQUIRE(SendMessageW(window, WM_APP, COLLECT, 0) == 1);
	REQUIRE(SendMessageW(window, WM_APP, DISABLE, 0) == 1);
	CHECK(FAILED(IUIAutomationTextRange_Select(match)));
	CHECK(FAILED(IUIAutomationScrollPattern_SetScrollPercent(scroll, -1, 0)));
	REQUIRE(SendMessageW(window, WM_APP, ENABLE, 0) == 1);
	REQUIRE(SendMessageW(window, WM_APP, CURSOR_ONLY, 0) == 1);
	CHECK(range_text(document, transcript, true));
	REQUIRE(SendMessageW(window, WM_APP, MUTATE, 0) == 1);
	BSTR stale = NULL;
	CHECK(IUIAutomationTextRange_GetText(document, -1, &stale) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE && !stale);
	SysFreeString(stale);
	HR(IUIAutomationTextPattern_get_DocumentRange(text, &updated));
	CHECK(range_text(updated, L"five+", false));
	REQUIRE(SendMessageW(window, WM_APP, HISTORY_BUDGET, 0) == 1);
	IUIAutomationTextRange_Release(updated);
	HR(IUIAutomationTextPattern_get_DocumentRange(text, &updated));
	CHECK(range_text(updated, L"abcdefgh", false));
	REQUIRE(SendMessageW(window, WM_APP, DESTROY, 0) == 1);
	stale = NULL;
	CHECK(IUIAutomationTextRange_GetText(updated, -1, &stale) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE && !stale);
	SysFreeString(stale);
	IUIAutomationTextRange_Release(updated);
	IUIAutomationTextRange_Release(match);
	IUIAutomationTextRange_Release(selection);
	IUIAutomationTextRange_Release(document);
done:
	if ( text ) IUIAutomationTextPattern_Release(text);
	if ( scroll ) IUIAutomationScrollPattern_Release(scroll);
	IUIAutomationElement_Release(element);
	IUIAutomationCondition_Release(condition);
	VariantClear(&name);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return 0;
}

int main(void)
{
	wchar_t desktop_name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	swprintf(desktop_name, 64, L"XUI-Terminal-Range-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	REQUIRE(desktop && SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"XUI.Terminal.Range"};
	REQUIRE(RegisterClassW(&wc));
	HWND window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, wc.lpszClassName, L"Terminal fixture",
		WS_POPUP, 0, 0, 300, 160, NULL, NULL, wc.hInstance, NULL);
	REQUIRE(window);
	ShowWindow(window, SW_SHOWNOACTIVATE);
	xui_test_proxy_state_t proxy;
	xuiTestProxyInit(&proxy);
	xui_widget root;
	const xui_context_desc_t ctx = {.iSize = sizeof(ctx), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_terminal_desc_t desc = {.iSize = sizeof(desc), .iColumns = 12, .iRows = 3,
		.iScrollbackLimit = 16, .fCellWidth = 8, .fCellHeight = 16, .fPadding = 2};
	OK(xuiCreateEx(&ctx, &context));
	OK(xuiSetProxy(context, &proxy.tProxy));
	OK(xuiSetViewportSize(context, 300, 160));
	OK(xuiWidgetCreate(context, &root));
	OK(xuiSetRootWidget(context, root));
	OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL));
	OK(xuiTerminalCreate(context, &terminal, &desc));
	OK(xuiWidgetAddChild(root, terminal));
	OK(xuiWidgetSetRect(terminal, (xui_rect_t){20, 20, 100, 52}));
	OK(xuiWidgetSetAccessibleName(terminal, "Terminal range fixture"));
	OK(xuiLayout(context));
	OK(xuiTerminalWriteText(terminal, "one\r\ne\xCC\x81\xCC\xA3\xE7\x95\x8C!\r\nthree\r\nfour\r\nfive"));
	OK(xuiTerminalFlush(terminal));
	OK(xuiTerminalSetSelectionRange(terminal, 1, 0, 1, 1));
	OK(xuiUpdate(context, 0));
	OK(xuiSetAccessibilityEventCallback(context, events, NULL));
	OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, 300, 160}));
	HANDLE thread = CreateThread(NULL, 0, client_thread, window, 0, NULL);
	REQUIRE(thread);
	DWORD start = GetTickCount(), result;
	while ( WaitForSingleObject(thread, 0) == WAIT_TIMEOUT ) {
		MSG message;
		REQUIRE(GetTickCount() - start < 15000);
		(void)MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT);
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	REQUIRE(GetExitCodeThread(thread, &result) && !result);
	CloseHandle(thread);
	xuiDestroy(context);
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("Terminal Win32 Text/Scroll: %ld checks, %ld failures\n", (long)checks, (long)failures);
	return failures ? 1 : 0;
}
