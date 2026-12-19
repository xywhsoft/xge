#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include "xui_accessibility_text_internal.h"
#include "xui_native_accessibility_internal.h"
#include "xui_test_recorder.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

enum { ENABLE = 1, DISABLE, CURSOR_ONLY, MUTATE, DESTROY, COLLECT, HISTORY_BUDGET,
	PREEDIT_INTACT, CANCEL_PREEDIT, CLIP_VIEW };
static xui_context context;
static xui_widget clip, terminal;
static LONG checks, failures;
static int text_events, selection_events;
static int preedits, composition_ends, input_bytes;
static const wchar_t combining[] = L"e\x0301\x0323";
static const wchar_t transcript[] = L"one\ne\x0301\x0323\x754c!\nthree\nfour\nfive";
static const wchar_t clipped_transcript[] = L"row00\nrow01\nrow02\nrow03\nrow04\nrow05\n"
	L"row06\nrow07\nrow08\nrow09\nrow10\nrow11";
static const char preedit_text[] = "\xE3\x81\x82";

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

static int composition_event(xui_widget widget, const xui_edit_event_t* event, void* user)
{
	(void)user;
	if ( widget == terminal && event->iType == XUI_EDIT_EVENT_COMPOSITION_CHANGED ) {
		REQUIRE(event->bValid);
		if ( event->iTextSize == 0 ) ++composition_ends;
		else {
			REQUIRE(event->iTextSize == sizeof(preedit_text) - 1 &&
				memcmp(event->sText, preedit_text, sizeof(preedit_text) - 1) == 0);
			++preedits;
		}
	}
	return XUI_OK;
}

static void input(xui_widget widget, const uint8_t* bytes, int size, void* user)
{
	(void)widget; (void)bytes; (void)user;
	input_bytes += size;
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
		case CLIP_VIEW: {
			int top = LOWORD(lp), bottom = HIWORD(lp);
			OK(xuiWidgetSetRect(clip, (xui_rect_t){20, 20 + top, 100, 52 - top - bottom}));
			OK(xuiWidgetSetRect(terminal, (xui_rect_t){0, -top, 100, 52}));
			OK(xuiLayout(context));
			break;
		}
		case DESTROY: xuiWidgetDestroy(terminal); terminal = NULL; break;
		case PREEDIT_INTACT:
			OK(xuiUpdate(context, 0));
			return preedits == 1 && composition_ends == 0 && input_bytes == 0 &&
				selection_events == 0 && text_events == 0 && xuiGetFocusWidget(context) == terminal;
		case CANCEL_PREEDIT: {
			const xui_ime_composition_t cancel = {.iSize = sizeof(cancel), .sText = ""};
			OK(xuiInputImeCompositionEx(context, &cancel));
			OK(xuiDispatchPendingEvents(context));
			OK(xuiUpdate(context, 0));
			return preedits == 1 && composition_ends == 1 && input_bytes == 0 &&
				selection_events == 0 && text_events == 0;
		}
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

static void clipped_scroll(HWND window, IUIAutomationTextRange* document, IUIAutomationScrollPattern* scroll)
{
	const struct {
		const char* label;
		const wchar_t* text;
		int top, bottom;
		BOOL align_top;
		double initial, percent, y;
	} cases[] = {
		{"unclipped-top", L"e\x0301\x0323\x754c!", 0, 0, TRUE, 0, 56.25, 20},
		{"clipped-top", L"three", 20, 0, TRUE, 0, 43.75, 40},
		{"clipped-bottom", L"three", 0, 20, FALSE, 100, 56.25, 36},
		{"clipped-both-first-row", L"three\nfour", 19, 9, TRUE, 0, 46.875, 39},
		{"clipped-both-last-row", L"\x754c!\nthree", 9, 19, FALSE, 100, 53.125, 37},
		{"unclipped-bottom", L"three", 0, 0, FALSE, 100, 0, 54},
	};
	POINT origin = {0};
	REQUIRE(ClientToScreen(window, &origin));
	for ( unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i ) {
		REQUIRE(SendMessageW(window, WM_APP, CLIP_VIEW, MAKELPARAM(cases[i].top, cases[i].bottom)) == 1);
		HR(IUIAutomationScrollPattern_SetScrollPercent(scroll, -1, cases[i].initial));
		IUIAutomationTextRange* range = find(document, cases[i].text);
		HR(IUIAutomationTextRange_ScrollIntoView(range, cases[i].align_top));
		double percent;
		HR(IUIAutomationScrollPattern_get_CurrentVerticalScrollPercent(scroll, &percent));
		SAFEARRAY* boxes = NULL;
		HR(IUIAutomationTextRange_GetBoundingRectangles(range, &boxes));
		REQUIRE(boxes && boxes->rgsabound[0].cElements % 4 == 0);
		unsigned long count = boxes->rgsabound[0].cElements / 4;
		double y = -1, height = 0;
		if ( count ) {
			double* coords;
			HR(SafeArrayAccessData(boxes, (void**)&coords));
			unsigned long at = cases[i].align_top ? 0 : (count - 1) * 4;
			y = coords[at + 1] - origin.y;
			height = coords[at + 3];
			HR(SafeArrayUnaccessData(boxes));
		}
		printf("%s: scroll=%.3f%% (want %.3f%%), rectangles=%lu, edge row y=%.0f h=%.0f (want %.0f/16)\n",
			cases[i].label, percent, cases[i].percent, count, y, height, cases[i].y);
		CHECK(percent == cases[i].percent);
		CHECK(count > 0 && y == cases[i].y && height == 16);
		CHECK(range_text(range, cases[i].text, true));
		SafeArrayDestroy(boxes);
		IUIAutomationTextRange_Release(range);
	}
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
	clipped_scroll(window, document, scroll);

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

static bool row_rect(IUIAutomationTextRange* range, POINT origin, double scale, int y, int height)
{
	SAFEARRAY* array = NULL;
	HR(IUIAutomationTextRange_GetBoundingRectangles(range, &array));
	REQUIRE(array);
	bool matches = false;
	ULONG count = array->rgsabound[0].cElements;
	if ( count == 4 ) {
		double* box;
		HR(SafeArrayAccessData(array, (void**)&box));
		matches = box[0] == origin.x + 32 * scale && box[1] == origin.y + y * scale &&
			box[2] == 40 * scale && box[3] == height * scale;
		if ( !matches ) fprintf(stderr, "Range rectangle relative to binding: (%g,%g,%g,%g), expected (%g,%g,%g,%g)\n",
			box[0] - origin.x, box[1] - origin.y, box[2], box[3], 32 * scale, y * scale,
			40 * scale, height * scale);
		HR(SafeArrayUnaccessData(array));
	} else fprintf(stderr, "Range rectangle has %lu coordinates, expected 4\n", (unsigned long)count);
	SafeArrayDestroy(array);
	return matches;
}

static void hit_digit(IUIAutomationTextPattern* text, POINT origin, double scale, int y, const wchar_t* digit)
{
	IUIAutomationTextRange* hit = NULL;
	/* The last digit is the fifth cell, starting at logical x = 32 + 4 * 8. */
	const POINT point = {origin.x + (LONG)(68 * scale), origin.y + (LONG)(y * scale)};
	HR(IUIAutomationTextPattern_RangeFromPoint(text, point, &hit));
	REQUIRE(hit);
	CHECK(range_text(hit, L"", true));
	HR(IUIAutomationTextRange_ExpandToEnclosingUnit(hit, TextUnit_Character));
	CHECK(range_text(hit, digit, true));
	IUIAutomationTextRange_Release(hit);
}

static bool visible_text(IUIAutomationTextPattern* text, const wchar_t* expected)
{
	IUIAutomationTextRangeArray* ranges = NULL;
	HR(IUIAutomationTextPattern_GetVisibleRanges(text, &ranges));
	IUIAutomationTextRange* visible = first_range(ranges);
	bool matches = range_text(visible, expected, true);
	IUIAutomationTextRange_Release(visible);
	return matches;
}

static int clipped_client(HWND window, const char* desktop_name, int scale_percent)
{
	const double scale = scale_percent / 100.0;
	DWORD provider_pid;
	char actual_desktop[64];
	REQUIRE(GetWindowThreadProcessId(window, &provider_pid) && provider_pid != GetCurrentProcessId());
	REQUIRE(GetUserObjectInformationA(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME,
		actual_desktop, sizeof(actual_desktop), NULL) && strcmp(actual_desktop, desktop_name) == 0);
	POINT origin = {0};
	REQUIRE(ClientToScreen(window, &origin));
	origin.x += 12;
	origin.y += 8;
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *element = NULL;
	IUIAutomationCondition* condition = NULL;
	IUIAutomationTextPattern* text = NULL;
	IUIAutomationScrollPattern* scroll = NULL;
	VARIANT name = {.vt = VT_BSTR, .bstrVal = SysAllocString(L"Terminal range fixture")};
	REQUIRE(name.bstrVal);
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, name, &condition));
	HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, condition, &element));
	REQUIRE(element);
	HR(IUIAutomationElement_GetCurrentPatternAs(element, UIA_TextPatternId, &IID_IUIAutomationTextPattern, (void**)&text));
	HR(IUIAutomationElement_GetCurrentPatternAs(element, UIA_ScrollPatternId, &IID_IUIAutomationScrollPattern, (void**)&scroll));
	REQUIRE(text && scroll);
	IUIAutomationTextRange *document = NULL, *row4, *row5, *row7, *span;
	IUIAutomationTextRangeArray* ranges = NULL;
	double percent;
	CHECK(SendMessageW(window, WM_APP, PREEDIT_INTACT, 0) == 1);
	HR(IUIAutomationTextPattern_get_DocumentRange(text, &document));
	CHECK(range_text(document, clipped_transcript, true));
	/* 66 of 128 logical pixels gives partial rows with integral screen bounds at all test scales. */
	const double partial_scroll = 51.5625;
	HR(IUIAutomationScrollPattern_SetScrollPercent(scroll, -1, partial_scroll));
	HR(IUIAutomationScrollPattern_get_CurrentVerticalScrollPercent(scroll, &percent));
	CHECK(percent == partial_scroll);
	CHECK(visible_text(text, L"row05\nrow06\nrow07"));
	row4 = find(document, L"row04");
	row5 = find(document, L"row05");
	row7 = find(document, L"row07");
	CHECK(row_rect(row5, origin, scale, 40, 12)); /* Top 4 logical pixels clipped. */
	CHECK(row_rect(row7, origin, scale, 68, 4)); /* Only the first 4 logical pixels of row07 remain. */
	hit_digit(text, origin, scale, 41, L"5");
	hit_digit(text, origin, scale, 71, L"7");

	span = find(document, L"row04\nrow05\nrow06");
	HR(IUIAutomationTextRange_ScrollIntoView(span, TRUE));
	CHECK(row_rect(row4, origin, scale, 40, 16));
	CHECK(visible_text(text, L"row04\nrow05"));
	hit_digit(text, origin, scale, 44, L"4");
	HR(IUIAutomationTextRange_ScrollIntoView(span, FALSE));
	IUIAutomationTextRange* row6 = find(document, L"row06");
	CHECK(row_rect(row6, origin, scale, 56, 16));
	CHECK(visible_text(text, L"row05\nrow06"));
	hit_digit(text, origin, scale, 68, L"6");
	HR(IUIAutomationTextRange_ScrollIntoView(span, FALSE));
	CHECK(row_rect(row6, origin, scale, 56, 16));

	CHECK(range_text(document, clipped_transcript, true));
	HR(IUIAutomationTextPattern_GetSelection(text, &ranges));
	IUIAutomationTextRange* selection = first_range(ranges);
	CHECK(range_text(selection, L"row01", true));
	CHECK(SendMessageW(window, WM_APP, PREEDIT_INTACT, 0) == 1);
	CHECK(SendMessageW(window, WM_APP, CANCEL_PREEDIT, 0) == 1);
	CHECK(range_text(document, clipped_transcript, true));
	IUIAutomationTextRange_Release(selection);
	IUIAutomationTextRange_Release(span);
	IUIAutomationTextRange_Release(row4);
	IUIAutomationTextRange_Release(row5);
	IUIAutomationTextRange_Release(row6);
	IUIAutomationTextRange_Release(row7);
	IUIAutomationTextRange_Release(document);
	IUIAutomationScrollPattern_Release(scroll);
	IUIAutomationTextPattern_Release(text);
	IUIAutomationElement_Release(element);
	IUIAutomationCondition_Release(condition);
	VariantClear(&name);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	printf("Terminal Win32 clipped viewport (cross-process, %d%% mapping): %ld checks, %ld failures\n",
		scale_percent, (long)checks, (long)failures);
	return failures ? 1 : 0;
}

static DWORD run_clipped_process(HWND window, wchar_t* desktop, int scale_percent)
{
	wchar_t exe[MAX_PATH], command[MAX_PATH + 128];
	DWORD length = GetModuleFileNameW(NULL, exe, MAX_PATH);
	REQUIRE(length > 0 && length < MAX_PATH);
	REQUIRE(swprintf(command, sizeof(command) / sizeof(command[0]), L"\"%ls\" --clipped-client %llu %ls %d",
		exe, (unsigned long long)(UINT_PTR)window, desktop, scale_percent) > 0);
	STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop};
	PROCESS_INFORMATION child;
	REQUIRE(CreateProcessW(exe, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
	CloseHandle(child.hThread);
	DWORD start = GetTickCount(), result = 2;
	while ( WaitForSingleObject(child.hProcess, 0) == WAIT_TIMEOUT ) {
		if ( GetTickCount() - start >= 15000 ) {
			fputs("Terminal clipped viewport client timed out\n", stderr);
			TerminateProcess(child.hProcess, 2);
			WaitForSingleObject(child.hProcess, 1000);
			break;
		}
		(void)MsgWaitForMultipleObjects(1, &child.hProcess, FALSE, 50, QS_ALLINPUT);
		MSG message;
		while ( PeekMessageW(&message, NULL, 0, 0, PM_REMOVE) ) DispatchMessageW(&message);
	}
	REQUIRE(GetExitCodeProcess(child.hProcess, &result));
	CloseHandle(child.hProcess);
	return result;
}

static int viewport_percent(const char* arg)
{
	if ( strcmp(arg, "125") == 0 ) return 125;
	if ( strcmp(arg, "150") == 0 ) return 150;
	if ( strcmp(arg, "200") == 0 ) return 200;
	return 0;
}

int main(int argc, char** argv)
{
	if ( argc == 5 && strcmp(argv[1], "--clipped-client") == 0 ) {
		const int scale_percent = viewport_percent(argv[4]);
		REQUIRE(scale_percent);
		return clipped_client((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10), argv[3], scale_percent);
	}
	const bool clipped = (argc == 2 || argc == 3) && strcmp(argv[1], "--clipped-viewport") == 0;
	const int scale_percent = argc == 3 ? viewport_percent(argv[2]) : 200;
	REQUIRE(argc == 1 || (clipped && scale_percent));
	const int physical_width = 320 * scale_percent / 100, physical_height = 200 * scale_percent / 100;
	wchar_t desktop_name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	swprintf(desktop_name, 64, L"XUI-Terminal-Range-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	REQUIRE(desktop && SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"XUI.Terminal.Range"};
	REQUIRE(RegisterClassW(&wc));
	HWND window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, wc.lpszClassName, L"Terminal fixture",
		WS_POPUP, clipped ? 70 : 0, clipped ? 90 : 0, clipped ? physical_width + 32 : 300,
		clipped ? physical_height + 32 : 160,
		NULL, NULL, wc.hInstance, NULL);
	REQUIRE(window);
	ShowWindow(window, SW_SHOWNOACTIVATE);
	xui_test_recorder_t proxy;
	xuiTestRecorderInit(&proxy);
	xui_widget root;
	const xui_context_desc_t ctx = {.iSize = sizeof(ctx), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_terminal_desc_t desc = {.iSize = sizeof(desc), .iColumns = clipped ? 16 : 12, .iRows = clipped ? 4 : 3,
		.iScrollbackLimit = 16, .fCellWidth = 8, .fCellHeight = 16, .fPadding = 2};
	OK(xuiCreateEx(&ctx, &context));
	OK(xuiTestRecord(context, &proxy.hooks));
	OK(xuiSetViewportSize(context, clipped ? 320 : 300, clipped ? 200 : 160));
	OK(xuiWidgetCreate(context, &root));
	OK(xuiSetRootWidget(context, root));
	OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL));
	OK(xuiWidgetCreate(context, &clip));
	OK(xuiWidgetAddChild(root, clip));
	OK(xuiWidgetSetLayoutType(clip, XUI_LAYOUT_MANUAL));
	OK(xuiWidgetSetOverflow(clip, XUI_OVERFLOW_CLIP));
	OK(xuiTerminalCreate(context, &terminal, &desc));
	OK(xuiWidgetAddChild(clip, terminal));
	if ( clipped ) {
		OK(xuiWidgetSetRect(clip, (xui_rect_t){30, 40, 140, 32}));
		OK(xuiWidgetSetRect(terminal, (xui_rect_t){0, -20, 132, 68}));
	} else {
		OK(xuiWidgetSetRect(clip, (xui_rect_t){20, 20, 100, 52}));
		OK(xuiWidgetSetRect(terminal, (xui_rect_t){0, 0, 100, 52}));
	}
	OK(xuiWidgetSetAccessibleName(terminal, "Terminal range fixture"));
	OK(xuiLayout(context));
	OK(xuiTerminalWriteText(terminal, clipped ?
		"row00\r\nrow01\r\nrow02\r\nrow03\r\nrow04\r\nrow05\r\nrow06\r\nrow07\r\nrow08\r\nrow09\r\nrow10\r\nrow11" :
		"one\r\ne\xCC\x81\xCC\xA3\xE7\x95\x8C!\r\nthree\r\nfour\r\nfive"));
	OK(xuiTerminalFlush(terminal));
	OK(xuiTerminalSetSelectionRange(terminal, 1, 0, 1, clipped ? 5 : 1));
	OK(xuiUpdate(context, 0));
	OK(xuiSetAccessibilityEventCallback(context, events, NULL));
	DWORD result;
	if ( clipped ) {
		const xui_ime_composition_t composition = {.iSize = sizeof(composition), .sText = preedit_text,
			.iTextSize = sizeof(preedit_text) - 1, .iCursor = sizeof(preedit_text) - 1, .bActive = 1};
		OK(xuiEditSetEvent(terminal, composition_event, NULL));
		OK(xuiTerminalSetInputCallback(terminal, input, NULL));
		OK(xuiSetFocusWidget(context, terminal));
		OK(xuiDispatchPendingEvents(context));
		OK(xuiInputImeCompositionEx(context, &composition));
		OK(xuiDispatchPendingEvents(context));
		OK(xuiUpdate(context, 0));
		REQUIRE(preedits == 1 && !composition_ends && !input_bytes);
		OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){12, 8, physical_width, physical_height}));
		result = run_clipped_process(window, desktop_name, scale_percent);
	} else {
		OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, 300, 160}));
		HANDLE thread = CreateThread(NULL, 0, client_thread, window, 0, NULL);
		REQUIRE(thread);
		DWORD start = GetTickCount();
		while ( WaitForSingleObject(thread, 0) == WAIT_TIMEOUT ) {
			MSG message;
			REQUIRE(GetTickCount() - start < 15000);
			(void)MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT);
			while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
		}
		REQUIRE(GetExitCodeThread(thread, &result) && !result);
		CloseHandle(thread);
	}
	xuiDestroy(context);
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	if ( clipped ) return (int)result;
	printf("Terminal Win32 Text/Scroll: %ld checks, %ld failures\n", (long)checks, (long)failures);
	return failures ? 1 : 0;
}
