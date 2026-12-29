#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include "xui_document_ui.h"
#include "xui_native_accessibility_internal.h"
#include "xui_test_recorder.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 360, HEIGHT = 240, ROWS = 24, LARGE_ROWS = 4096, DENSE_GRID_ROWS = 32768 };
enum { LIST_TOP = 20, LIST_HEIGHT = 220, CLIP_TOP = 88, CLIP_HEIGHT = 90, REVEAL_ROW = 2 };
enum { COMMAND = WM_APP + 1 };
enum { TEXT_SELECTION, CELL_SELECTION, NO_ROW, CHECK_CELL_TEXT, COLLAPSE, EXPAND, DISABLE, ENABLE,
	CUSTOM_PROVIDER, PREPARE_REVEAL, RESET_REVEAL, PREPARE_NESTED, REPLACE_DOCUMENT, REPLACE_MERGED,
	UPDATE, SELECT_FIRST, POINTER_FIRST, ROUND_TRIP_ROWS, SELECT_RICH,
	SELECT_PLAIN_BODY, SELECT_RICH_BODY, SELECT_RICH_CELL, RESIZE_OBJECT, HIT_OBJECT,
	PREPARE_OBJECT_REVEAL, OBJECT_SCROLL_STATE, CLIP_OBJECT, REPLACE_OBJECT, HIDE_OUTER_VIEWPORT,
	PREPARE_LIMITED_OBJECT, DRAG_PLAIN_LINE, SELECT_DURING_PLAIN_DRAG,
	BODY_POINTER_DOWN, BODY_POINTER_UP, ROUND_TRIP_BODY, CLEAR_BODY, EDIT_PLAIN, EDIT_RICH,
	REPLACE_RICH, CLEAR_ROWS, ADD_BODY, DESTROY_LIST };
enum { SELECTION, DESCENDANTS, NESTED_SCROLL, DOCUMENT_GRID, DENSE_GRID, ROW_EVENTS, OBJECT_BOUNDS,
	BODY_GEOMETRY, BODY_TEXT };
enum { OUTSIDE_BODY = 1, REVERSE_DRAG = 2, SEND_MOVE = 4, TEST_FONT_SIZE = 14 };

static xui_context context;
static xui_widget list, clip_host;
static int failures;
static int row_count = ROWS;
static float object_scroll_state[5];
#if XUI_ENABLE_SCROLL_VIEW
static xui_widget inner, outer;
#endif

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "MessageList UIA line %d: %s\n", __LINE__, #c); failures++; } } while (0)
#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "MessageList UIA setup line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define OK(c) REQUIRE((c) == XUI_OK)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr, "MessageList UIA line %d: %08lx: %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(2); } } while (0)

static void set_document(const char* row_id, const char* markdown)
{
	const xui_doc_desc_t desc = {.iSize = sizeof(desc), .iProfile = XUI_DOCUMENT_MARKDOWN};
	xui_document doc = NULL;
	OK(xuiDocumentCreate(&desc, &doc));
	OK(xuiDocumentLoadMarkdown(doc, markdown, strlen(markdown)));
	OK(xuiMessageListSetNodeDocument(list, row_id, &(xui_message_document_desc_t){
		.iSize = sizeof(xui_message_document_desc_t), .pDocument = doc}));
	xuiDocumentRelease(doc);
}

static int measure_wide_image(xui_document_snapshot snapshot, xui_doc_node_id node,
	float width, float zoom, xui_vec2_t* size, float* baseline, void* user)
{
	(void)snapshot; (void)node; (void)zoom; (void)user;
	*size = (xui_vec2_t){width + 96, 24};
	*baseline = 24;
	return XUI_OK;
}

static void set_wide_image_document(void)
{
	static const char markdown[] = "![Wide image](wide-image)\n";
	const xui_doc_desc_t desc = {.iSize = sizeof(desc), .iProfile = XUI_DOCUMENT_MARKDOWN};
	xui_document doc = NULL;
	OK(xuiDocumentCreate(&desc, &doc));
	OK(xuiDocumentLoadMarkdown(doc, markdown, sizeof(markdown) - 1));
	OK(xuiMessageListSetNodeDocument(list, "document", &(xui_message_document_desc_t){
		.iSize = sizeof(xui_message_document_desc_t), .pDocument = doc,
		.tRenderer = {.iSize = sizeof(xui_doc_renderer_desc_t), .onObjectMeasure = measure_wide_image}}));
	xuiDocumentRelease(doc);
}

static void set_merged_document(void)
{
	xui_document doc = NULL;
	xui_document_transaction txn = NULL;
	xui_doc_node_id table = 0, merged = 0;
	OK(xuiDocumentCreate(NULL, &doc));
	OK(xuiDocumentBeginTransaction(doc, NULL, &txn));
	OK(xuiDocumentTxnInsertTable(txn, XUI_DOCUMENT_ROOT, 0, 2, 3, 0, &table));
	OK(xuiDocumentTxnMergeCells(txn, table, 0, 1, 2, 1, &merged));
	OK(xuiDocumentTxnCommit(txn, NULL));
	xuiDocumentTxnRelease(txn);
	OK(xuiMessageListSetNodeDocument(list, "second-document", &(xui_message_document_desc_t){
		.iSize = sizeof(xui_message_document_desc_t), .pDocument = doc}));
	xuiDocumentRelease(doc);
}

static uint64_t find_id(int ordinal, int role)
{
	int count = xuiWidgetGetAccessibleNodeCountChecked(list);
	for (int i = ordinal; i < count; i++) {
		xui_accessible_node_t node = {.iSize = sizeof(node)};
		OK(xuiWidgetGetAccessibleNode(list, i, &node));
		if (role == 0 || node.iRole == role) return node.iId;
	}
	REQUIRE(0);
	return 0;
}

static int check_plain_line(const char* phase, int flags)
{
	const int reverse = (flags & REVERSE_DRAG) != 0;
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	char text[32] = {0};
	OK(xuiWidgetGetAccessibleNode(list, 1, &node));
	int size = xuiMessageListGetSelectedText(list, text, sizeof(text));
	printf("Plain line %s %s %s: anchor=%d caret=%d size=%d\n", phase,
		(flags & OUTSIDE_BODY) ? "outside" : "inside", reverse ? "reverse" : "forward",
		node.iTextStart, node.iTextEnd, size);
	return size == sizeof("bravo") && !strcmp(text, "bravo") &&
		node.iTextStart == (reverse ? 11 : 6) && node.iTextEnd == (reverse ? 6 : 11);
}

static int check_selection_during_plain_drag(void)
{
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	xui_message_list_metrics_t metrics = {.iSize = sizeof(metrics)};
	OK(xuiMessageListSetScroll(list, 0));
	OK(xuiMessageListGetMetrics(list, &metrics));
	OK(xuiWidgetGetAccessibleNode(list, 1, &node));
	xui_rect_t world = xuiWidgetGetWorldRect(list), content = xuiWidgetGetContentRect(list);
	xui_rect_t bubble = xuiMessageListGetBubbleRect(list, 0);
	float left = world.fX + content.fX + bubble.fX + metrics.fBubblePaddingX;
	float right = left + bubble.fW - 2 * metrics.fBubblePaddingX;
	float y = world.fY + content.fY + bubble.fY + metrics.fBubblePaddingY + TEST_FONT_SIZE + 5;
	OK(xuiInputPointerDown(context, left + 1, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
	OK(xuiDispatchPendingEvents(context));
	REQUIRE(xuiGetPointerCapture(context) == list);
	/* Offset 19 is inside the last UTF-8 scalar, so it must not cancel the drag. */
	int rejected = xuiWidgetPerformAccessibleSelection(list, node.iId, 0, 19);
	int kept_capture = xuiGetPointerCapture(context) == list;
	OK(xuiWidgetPerformAccessibleSelection(list, node.iId, 5, 0));
	int released_capture = xuiGetPointerCapture(context) == NULL;
	OK(xuiInputPointerMove(context, right - 1, y, XUI_POINTER_BUTTON_LEFT));
	OK(xuiDispatchPendingEvents(context));
	OK(xuiInputPointerUp(context, right - 1, y, XUI_POINTER_BUTTON_LEFT, 0));
	OK(xuiDispatchPendingEvents(context));
	OK(xuiWidgetGetAccessibleNode(list, 1, &node));
	char text[32] = {0};
	int size = xuiMessageListGetSelectedText(list, text, sizeof(text));
	printf("Plain accessibility selection during drag: invalid=%d kept=%d released=%d anchor=%d caret=%d text=[%s]\n",
		rejected, kept_capture, released_capture, node.iTextStart, node.iTextEnd, text);
	return rejected == XUI_DOC_ERROR_UTF8 && kept_capture && released_capture &&
		size == sizeof("alpha") && !strcmp(text, "alpha") && node.iTextStart == 5 &&
		node.iTextEnd == 0 && xuiMessageListGetSelected(list) == 0;
}

static int custom_count(xui_widget widget, void* user)
{
	(void)widget;
	(void)user;
	return 2;
}

static int custom_get(xui_widget widget, int index, xui_accessible_node_t* node, void* user)
{
	(void)user;
	node->iId = index ? 50000 : 1;
	node->iParentId = index ? 1 : 0;
	node->iRole = index ? XUI_ACCESSIBLE_ROLE_LIST_ITEM : XUI_ACCESSIBLE_ROLE_LIST;
	node->sName = index ? "Custom row" : "Message selection";
	node->tBounds = xuiWidgetGetWorldRect(widget);
	if (index) node->iState = XUI_ACCESSIBLE_STATE_SELECTED | XUI_ACCESSIBLE_STATE_SELECTABLE;
	return XUI_OK;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM command, LPARAM arg)
{
	if (message != COMMAND) return DefWindowProcW(window, message, command, arg);
	switch (command) {
	case TEXT_SELECTION:
		OK(xuiWidgetPerformAccessibleSelection(list, find_id(1, 0), 0, 5));
		return xuiMessageListSetSelected(list, row_count - 1);
	case CELL_SELECTION:
		OK(xuiWidgetPerformAccessibleAction(list, find_id(2, XUI_ACCESSIBLE_ROLE_CELL),
			XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL));
		return xuiMessageListSetSelected(list, row_count - 1);
	case NO_ROW:
		OK(xuiMessageListSetSelected(list, -1));
		if (arg) {
			char text[16] = {0};
			REQUIRE(xuiMessageListGetSelectedText(list, text, sizeof(text)) == 7 &&
				!strcmp(text, "essage"));
		}
		return XUI_OK;
	case CHECK_CELL_TEXT: {
		char text[32] = {0};
		return xuiMessageListGetSelectedText(list, text, sizeof(text)) > 0 && !strcmp(text, "Item");
	}
	case COLLAPSE:
		return xuiWidgetPerformAccessibleAction(list, find_id(2, 0), XUI_ACCESSIBLE_ACTION_COLLAPSE, NULL);
	case EXPAND:
		return xuiWidgetPerformAccessibleAction(list, find_id(2, 0), XUI_ACCESSIBLE_ACTION_EXPAND, NULL);
	case DISABLE:
		return xuiWidgetSetEnabled(list, 0);
	case ENABLE:
		return xuiWidgetSetEnabled(list, 1);
	case CUSTOM_PROVIDER:
		return xuiWidgetSetAccessibilityProvider(list, custom_count, custom_get, NULL, NULL);
	case PREPARE_REVEAL: {
		OK(xuiWidgetSetOverflow(clip_host, XUI_OVERFLOW_CLIP));
		OK(xuiLayout(context));
		xui_rect_t row = xuiMessageListGetNodeRect(list, REVEAL_ROW);
		const float top = CLIP_TOP - LIST_TOP;
		const float bottom = top + CLIP_HEIGHT;
		REQUIRE(row.fH > 0 && row.fH + 2 < top && row.fH + 2 < LIST_HEIGHT - bottom);
		OK(xuiMessageListSetScroll(list, arg ? row.fY + row.fH + 2 - top : row.fY - bottom - 2));
		return (LRESULT)row.fH;
	}
	case RESET_REVEAL:
		OK(xuiWidgetSetOverflow(clip_host, XUI_OVERFLOW_VISIBLE));
		return xuiMessageListSetScroll(list, 0);
	case REPLACE_DOCUMENT:
		set_document("second-document", "| New header |\n| --- |\n| Replacement |\n");
		return XUI_OK;
	case REPLACE_MERGED:
		set_merged_document();
		return XUI_OK;
	case UPDATE:
		return xuiUpdate(context, 0.0f);
	case BODY_POINTER_DOWN:
	case BODY_POINTER_UP: {
		POINT point = {(int)LOWORD(arg), (int)HIWORD(arg)};
		REQUIRE(ScreenToClient(window, &point));
		if (command == BODY_POINTER_DOWN)
			OK(xuiInputPointerDown(context, point.x, point.y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
		else OK(xuiInputPointerUp(context, point.x, point.y, XUI_POINTER_BUTTON_LEFT, 0));
		return xuiDispatchPendingEvents(context);
	}
	case CLEAR_BODY:
		return xuiMessageListClearTextSelection(list);
	case ROUND_TRIP_BODY: {
		uint64_t id = find_id(3, XUI_ACCESSIBLE_ROLE_DOCUMENT);
		OK(xuiWidgetPerformAccessibleSelection(list, id, 0, 7));
		return xuiWidgetPerformAccessibleSelection(list, id, 0, 6);
	}
	case EDIT_PLAIN:
		return xuiMessageListUpdateNodeText(list, "plain", "updated plain body");
	case EDIT_RICH: {
		const char markdown[] = "Edited **document**\n";
		xui_document doc = xuiMessageListGetNodeDocument(list, "document");
		REQUIRE(doc);
		return xuiDocumentLoadMarkdown(doc, markdown, sizeof(markdown) - 1);
	}
	case REPLACE_RICH:
		set_document("document", "Replacement body\n");
		return XUI_OK;
	case CLEAR_ROWS:
		return xuiMessageListClear(list);
	case ADD_BODY:
		return xuiMessageListAddNode(list, &(xui_message_node_t){.iSize = sizeof(xui_message_node_t),
			.iType = XUI_MESSAGE_NODE_OTHER, .sSender = "New plain row", .sText = "Still live"});
	case DESTROY_LIST:
		xuiWidgetDestroy(list);
		list = NULL;
		return XUI_OK;
	case RESIZE_OBJECT:
		{
			xui_rect_t rect = xuiWidgetGetRect(list);
			rect.fW = (float)arg;
			OK(xuiWidgetSetRect(list, rect));
		}
		return xuiLayout(context);
	case CLIP_OBJECT:
		OK(xuiWidgetSetRect(clip_host, (xui_rect_t){0, 0, (float)arg, HEIGHT}));
		OK(xuiWidgetSetOverflow(clip_host, XUI_OVERFLOW_CLIP));
		return xuiLayout(context);
	case REPLACE_OBJECT:
		set_wide_image_document();
		return XUI_OK;
	case PREPARE_OBJECT_REVEAL:
#if XUI_ENABLE_SCROLL_VIEW
		if (inner) {
			OK(xuiScrollViewSetOffset(outer, 0, 0));
			OK(xuiScrollViewSetOffset(inner, (float)arg, 0));
		}
#endif
		return xuiMessageListScrollToEnd(list);
	case OBJECT_SCROLL_STATE: {
		float offsets[5] = {xuiMessageListGetScroll(list), 0, 0, 0, 0};
#if XUI_ENABLE_SCROLL_VIEW
		if (inner) {
			OK(xuiScrollViewGetOffset(inner, &offsets[1], &offsets[2]));
			OK(xuiScrollViewGetOffset(outer, &offsets[3], &offsets[4]));
		}
#endif
		if (!arg) {
			memcpy(object_scroll_state, offsets, sizeof(offsets));
			return XUI_OK;
		}
		if (arg == 2) return offsets[1] == object_scroll_state[1] && offsets[3] == object_scroll_state[3];
		return !memcmp(object_scroll_state, offsets, sizeof(offsets));
	}
	case HIT_OBJECT: {
		POINT point = {(int)LOWORD(arg), (int)HIWORD(arg)};
		xui_doc_position_t hit = {0};
		REQUIRE(ScreenToClient(window, &point));
		return xuiMessageListHitNodeDocument(list, "document", point.x, point.y, &hit);
	}
	case SELECT_FIRST:
		return xuiMessageListSetSelected(list, 0);
	case SELECT_RICH:
		return xuiMessageListSetSelected(list, 1);
	case SELECT_PLAIN_BODY:
	case SELECT_RICH_BODY:
	case SELECT_RICH_CELL: {
		int rich = command != SELECT_PLAIN_BODY;
		int cell = command == SELECT_RICH_CELL;
		uint64_t id = find_id(rich ? 3 : 1, cell ? XUI_ACCESSIBLE_ROLE_CELL :
			rich ? XUI_ACCESSIBLE_ROLE_DOCUMENT : 0);
		char text[32] = {0};
		const char* expected = cell ? "Item" : rich ? "Before" : arg ? "essage" : "message";
		OK(cell ? xuiWidgetPerformAccessibleAction(list, id, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL) :
			xuiWidgetPerformAccessibleSelection(list, id, arg ? 1 : 0, rich ? 6 : 7));
		REQUIRE(xuiMessageListGetSelected(list) == rich);
		REQUIRE(xuiMessageListGetSelectedText(list, text, sizeof(text)) > 0 && !strcmp(text, expected));
		return XUI_OK;
	}
	case POINTER_FIRST: {
		OK(xuiMessageListSetScroll(list, 0));
		xui_rect_t row = xuiMessageListGetNodeRect(list, 0);
		xui_rect_t world = xuiWidgetGetWorldRect(list), content = xuiWidgetGetContentRect(list);
		float x = row.fX + 5, y = row.fY + row.fH / 2;
		if (arg) {
			xui_message_list_metrics_t metrics = {.iSize = sizeof(metrics)};
			OK(xuiMessageListGetMetrics(list, &metrics));
			xui_rect_t bubble = xuiMessageListGetBubbleRect(list, 0);
			x = bubble.fX + metrics.fBubblePaddingX + 2;
			y = bubble.fY + metrics.fBubblePaddingY + 2;
		}
		x += world.fX + content.fX;
		y += world.fY + content.fY;
		REQUIRE(xuiMessageListGetNodeAt(list, x, y) == 0);
		OK(xuiInputPointerDown(context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
		OK(xuiDispatchPendingEvents(context));
		OK(xuiInputPointerUp(context, x, y, XUI_POINTER_BUTTON_LEFT, 0));
		OK(xuiDispatchPendingEvents(context));
		if (arg) REQUIRE(xuiMessageListGetSelectedText(list, NULL, 0) == 0);
		return xuiMessageListGetSelected(list) == 0 ? XUI_OK : XUI_ERROR_INVALID_STATE;
	}
	case SELECT_DURING_PLAIN_DRAG:
		return check_selection_during_plain_drag();
	case DRAG_PLAIN_LINE: {
		xui_message_list_metrics_t metrics = {.iSize = sizeof(metrics)};
		OK(xuiMessageListSetScroll(list, 0));
		OK(xuiMessageListGetMetrics(list, &metrics));
		xui_rect_t world = xuiWidgetGetWorldRect(list), content = xuiWidgetGetContentRect(list);
		xui_rect_t bubble = xuiMessageListGetBubbleRect(list, 0);
		float left = world.fX + content.fX + bubble.fX + metrics.fBubblePaddingX;
		float right = left + bubble.fW - 2 * metrics.fBubblePaddingX;
		float y = world.fY + content.fY + bubble.fY + metrics.fBubblePaddingY + TEST_FONT_SIZE + 5;
		int reverse = (arg & REVERSE_DRAG) != 0;
		float inset = (arg & OUTSIDE_BODY) ? -3.0f : 1.0f;
		float down = reverse ? right - 1 : left + 1;
		float end = reverse ? left + inset : right - inset;
		REQUIRE(xuiMessageListGetNodeAt(list, down, y) == 0 &&
			xuiMessageListGetNodeAt(list, end, y) == 0);
		OK(xuiInputPointerDown(context, down, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
		OK(xuiDispatchPendingEvents(context));
		REQUIRE(xuiGetPointerCapture(context) == list);
		int matched = 1;
		if (arg & SEND_MOVE) {
			OK(xuiInputPointerMove(context, end, y, XUI_POINTER_BUTTON_LEFT));
			OK(xuiDispatchPendingEvents(context));
			matched = check_plain_line("move", (int)arg);
		}
		OK(xuiInputPointerUp(context, end, y, XUI_POINTER_BUTTON_LEFT, 0));
		OK(xuiDispatchPendingEvents(context));
		REQUIRE(xuiGetPointerCapture(context) == NULL && xuiMessageListGetSelected(list) == 0);
		return check_plain_line("release", (int)arg) && matched;
	}
	case ROUND_TRIP_ROWS:
		OK(xuiMessageListSetSelected(list, row_count - 1));
		return xuiMessageListSetSelected(list, 0);
#if XUI_ENABLE_SCROLL_VIEW
	case HIDE_OUTER_VIEWPORT:
		OK(xuiWidgetSetRect(outer, (xui_rect_t){WIDTH, 15, WIDTH, 82}));
		return xuiLayout(context);
	case PREPARE_LIMITED_OBJECT:
		OK(xuiWidgetSetRect(outer, (xui_rect_t){WIDTH - 32, 15, WIDTH, 82}));
		OK(xuiScrollViewSetContentSize(inner, arg == 1 ? 660 : 320, 480));
		OK(xuiScrollViewSetContentSize(outer, arg == 2 ? 665 : WIDTH - 12, 480));
		OK(xuiLayout(context));
		OK(xuiScrollViewSetOffset(outer, arg == 2 ? 31 : 0, 0));
		OK(xuiScrollViewSetOffset(inner, arg == 1 ? 53 : 0, 0));
		return xuiMessageListScrollToEnd(list);
	case PREPARE_NESTED:
		OK(xuiScrollViewSetOffset(outer, 0, arg ? 480 : 0));
		OK(xuiScrollViewSetOffset(inner, 0, arg ? 480 : 0));
		if (arg) OK(xuiMessageListScrollToEnd(list));
		else OK(xuiMessageListSetScroll(list, 0));
		return xuiMessageListGetNodeRect(list, arg ? 0 : row_count - 1).fH;
#endif
	}
	return XUI_ERROR_INVALID_ARGUMENT;
}

static IUIAutomationElement* find_named(IUIAutomation* client, IUIAutomationElement* host, const wchar_t* name)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* element = NULL;
	VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
	REQUIRE(value.bstrVal);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, condition, &element));
	IUIAutomationCondition_Release(condition);
	REQUIRE(element);
	return element;
}

static IUIAutomationSelectionItemPattern* selection_item(IUIAutomationElement* element)
{
	IUIAutomationSelectionItemPattern* item = NULL;
	HR(IUIAutomationElement_GetCurrentPatternAs(element, UIA_SelectionItemPatternId,
		&IID_IUIAutomationSelectionItemPattern, (void**)&item));
	REQUIRE(item);
	return item;
}

static IUIAutomationScrollItemPattern* scroll_item(IUIAutomationElement* element)
{
	IUIAutomationScrollItemPattern* scroll = NULL;
	HR(IUIAutomationElement_GetCurrentPatternAs(element, UIA_ScrollItemPatternId,
		&IID_IUIAutomationScrollItemPattern, (void**)&scroll));
	REQUIRE(scroll);
	return scroll;
}

static void check_revealed_image(HWND window, IUIAutomation* client, IUIAutomationElement* image,
	const RECT* bounds, LONG width)
{
	BOOL offscreen, same;
	IUIAutomationElement* hit = NULL;
	HR(IUIAutomationElement_get_CurrentIsOffscreen(image, &offscreen));
	CHECK(!offscreen && bounds->right - bounds->left == width && bounds->bottom - bounds->top == 24);
	if (offscreen || IsRectEmpty(bounds)) return;
	POINT point = {(bounds->left + bounds->right) / 2, (bounds->top + bounds->bottom) / 2};
	CHECK(SendMessageW(window, COMMAND, HIT_OBJECT, MAKELPARAM(point.x, point.y)) == XUI_OK);
	HR(IUIAutomation_ElementFromPoint(client, point, &hit));
	REQUIRE(hit);
	HR(IUIAutomation_CompareElements(client, hit, image, &same));
	CHECK(same);
	IUIAutomationElement_Release(hit);
}

static void check_clipped_reveal(HWND window, IUIAutomation* client, IUIAutomationElement* view)
{
	IUIAutomationElement* row = find_named(client, view, L"Clipped row");
	IUIAutomationScrollItemPattern* scroll = NULL;
	POINT origin = {0, 0};
	REQUIRE(ClientToScreen(window, &origin));
	HR(IUIAutomationElement_GetCurrentPatternAs(row, UIA_ScrollItemPatternId,
		&IID_IUIAutomationScrollItemPattern, (void**)&scroll));
	REQUIRE(scroll);
	for (int above = 0; above <= 1; ++above) {
		BOOL offscreen, same;
		RECT before, after, repeated;
		const LONG height = (LONG)SendMessageW(window, COMMAND, PREPARE_REVEAL, above);
		const LONG edge = origin.y + CLIP_TOP + (above ? 0 : CLIP_HEIGHT);
		REQUIRE(height > 0 && height < CLIP_HEIGHT);
		HR(IUIAutomationElement_get_CurrentIsOffscreen(row, &offscreen));
		HR(IUIAutomationElement_get_CurrentBoundingRectangle(row, &before));
		REQUIRE(offscreen && before.bottom == before.top);
		HR(IUIAutomationScrollItemPattern_ScrollIntoView(scroll));
		HR(IUIAutomationElement_get_CurrentIsOffscreen(row, &offscreen));
		HR(IUIAutomationElement_get_CurrentBoundingRectangle(row, &after));
		printf("UIA ScrollIntoView from %s clip: offscreen=%d, visible height=%ld/%ld\n",
			above ? "above" : "below", offscreen, after.bottom - after.top, height);
		CHECK(!offscreen && after.bottom - after.top == height && (above ? after.top : after.bottom) == edge);
		HR(IUIAutomationScrollItemPattern_ScrollIntoView(scroll));
		HR(IUIAutomationElement_get_CurrentBoundingRectangle(row, &repeated));
		CHECK(EqualRect(&after, &repeated));
		IUIAutomationElement* found = find_named(client, view, L"Clipped row");
		HR(IUIAutomation_CompareElements(client, row, found, &same));
		CHECK(same);
		IUIAutomationElement_Release(found);
	}
	OK(SendMessageW(window, COMMAND, RESET_REVEAL, 0));
	IUIAutomationScrollItemPattern_Release(scroll);
	IUIAutomationElement_Release(row);
}

#if XUI_ENABLE_SCROLL_VIEW
static void check_nested_reveal(HWND window, IUIAutomation* client, IUIAutomationElement* view)
{
	for (int above = 0; above <= 1; ++above) {
		const wchar_t* name = above ? L"Plain message" : L"Tail message";
		IUIAutomationElement* row = find_named(client, view, name);
		IUIAutomationScrollItemPattern* scroll = NULL;
		BOOL offscreen, same;
		RECT after, repeated;
		const LONG height = (LONG)SendMessageW(window, COMMAND, PREPARE_NESTED, above);
		REQUIRE(height > 0 && height < 82);
		HR(IUIAutomationElement_get_CurrentIsOffscreen(row, &offscreen));
		REQUIRE(offscreen);
		HR(IUIAutomationElement_GetCurrentPatternAs(row, UIA_ScrollItemPatternId,
			&IID_IUIAutomationScrollItemPattern, (void**)&scroll));
		REQUIRE(scroll);
		HR(IUIAutomationScrollItemPattern_ScrollIntoView(scroll));
		HR(IUIAutomationElement_get_CurrentIsOffscreen(row, &offscreen));
		HR(IUIAutomationElement_get_CurrentBoundingRectangle(row, &after));
		printf("UIA nested ScrollIntoView from %s: offscreen=%d, visible height=%ld/%ld\n",
			above ? "above" : "below", offscreen, after.bottom - after.top, height);
		CHECK(!offscreen && after.bottom - after.top == height);
		HR(IUIAutomationScrollItemPattern_ScrollIntoView(scroll));
		HR(IUIAutomationElement_get_CurrentBoundingRectangle(row, &repeated));
		CHECK(EqualRect(&after, &repeated));
		IUIAutomationElement* found = find_named(client, view, name);
		HR(IUIAutomation_CompareElements(client, row, found, &same));
		CHECK(same);
		IUIAutomationElement_Release(found);
		IUIAutomationScrollItemPattern_Release(scroll);
		IUIAutomationElement_Release(row);
	}

	IUIAutomationElement* image = find_named(client, view, L"Wide image");
	IUIAutomationScrollItemPattern* scroll = scroll_item(image);
	IUIAutomationScrollItemPattern* inherited = scroll_item(view);
	BOOL offscreen;
	RECT bounds, repeated;
	OK(SendMessageW(window, COMMAND, PREPARE_OBJECT_REVEAL, 0));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(view, &offscreen));
	REQUIRE(offscreen);
	HR(IUIAutomationScrollItemPattern_ScrollIntoView(inherited));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(view, &offscreen));
	CHECK(!offscreen);
	HR(IUIAutomationElement_get_CurrentIsOffscreen(image, &offscreen));
	CHECK(offscreen);
	puts("Inherited ScrollIntoView reveals the MessageList, not its virtual image");
	IUIAutomationScrollItemPattern_Release(inherited);

	/* At x=70 the paintable image fits; the renderer's overflow still does not. */
	OK(SendMessageW(window, COMMAND, PREPARE_OBJECT_REVEAL, 70));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(image, &offscreen));
	REQUIRE(offscreen);
	OK(SendMessageW(window, COMMAND, OBJECT_SCROLL_STATE, 0));
	HR(IUIAutomationScrollItemPattern_ScrollIntoView(scroll));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(image, &bounds));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(image, &offscreen));
	int same_x = (int)SendMessageW(window, COMMAND, OBJECT_SCROLL_STATE, 2);
	printf("Nested wide image reveal: offscreen=%d, size=%ldx%ld, horizontal offsets unchanged=%d\n",
		offscreen, bounds.right - bounds.left, bounds.bottom - bounds.top, same_x);
	check_revealed_image(window, client, image, &bounds, 180);
	CHECK(same_x);
	OK(SendMessageW(window, COMMAND, OBJECT_SCROLL_STATE, 0));
	HR(IUIAutomationScrollItemPattern_ScrollIntoView(scroll));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(image, &repeated));
	CHECK(EqualRect(&bounds, &repeated) && SendMessageW(window, COMMAND, OBJECT_SCROLL_STATE, 1));

	OK(SendMessageW(window, COMMAND, RESIZE_OBJECT, 130));
	OK(SendMessageW(window, COMMAND, PREPARE_OBJECT_REVEAL, 0));
	OK(SendMessageW(window, COMMAND, OBJECT_SCROLL_STATE, 0));
	HRESULT result = IUIAutomationScrollItemPattern_ScrollIntoView(scroll);
	int same_offsets = (int)SendMessageW(window, COMMAND, OBJECT_SCROLL_STATE, 1);
	printf("Nested fully body-clipped image: hr=%08lx, offsets unchanged=%d\n",
		(unsigned long)result, same_offsets);
	CHECK(result == (HRESULT)UIA_E_NOTSUPPORTED && same_offsets);

	OK(SendMessageW(window, COMMAND, RESIZE_OBJECT, 320));
	OK(SendMessageW(window, COMMAND, HIDE_OUTER_VIEWPORT, 0));
	OK(SendMessageW(window, COMMAND, PREPARE_OBJECT_REVEAL, 0));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(image, &offscreen));
	REQUIRE(offscreen);
	OK(SendMessageW(window, COMMAND, OBJECT_SCROLL_STATE, 0));
	result = IUIAutomationScrollItemPattern_ScrollIntoView(scroll);
	same_offsets = (int)SendMessageW(window, COMMAND, OBJECT_SCROLL_STATE, 1);
	printf("Nested image behind entirely clipped viewport: hr=%08lx, offsets unchanged=%d\n",
		(unsigned long)result, same_offsets);
	CHECK(result == (HRESULT)UIA_E_NOTSUPPORTED && same_offsets);

	static const char* travel[] = {"insufficient", "inner", "outer"};
	for (int scenario = 0; scenario < 3; ++scenario) {
		OK(SendMessageW(window, COMMAND, PREPARE_LIMITED_OBJECT, scenario));
		/* The outside viewport has a visible strip even though the target starts offscreen. */
		HR(IUIAutomationElement_get_CurrentIsOffscreen(image, &offscreen));
		REQUIRE(offscreen);
		OK(SendMessageW(window, COMMAND, OBJECT_SCROLL_STATE, 0));
		result = IUIAutomationScrollItemPattern_ScrollIntoView(scroll);
		HR(IUIAutomationElement_get_CurrentIsOffscreen(image, &offscreen));
		HR(IUIAutomationElement_get_CurrentBoundingRectangle(image, &bounds));
		same_offsets = (int)SendMessageW(window, COMMAND, OBJECT_SCROLL_STATE, 1);
		printf("Nested sliver with %s horizontal travel: hr=%08lx offscreen=%d width=%ld, offsets unchanged=%d\n",
			travel[scenario], (unsigned long)result, offscreen,
			bounds.right - bounds.left, same_offsets);
		if (!scenario) CHECK(result == (HRESULT)UIA_E_NOTSUPPORTED && offscreen && same_offsets);
		else {
			CHECK(result == S_OK && !offscreen && bounds.right - bounds.left == 32);
			OK(SendMessageW(window, COMMAND, OBJECT_SCROLL_STATE, 0));
			HR(IUIAutomationScrollItemPattern_ScrollIntoView(scroll));
			HR(IUIAutomationElement_get_CurrentBoundingRectangle(image, &repeated));
			CHECK(EqualRect(&bounds, &repeated) && SendMessageW(window, COMMAND, OBJECT_SCROLL_STATE, 1));
		}
	}
	IUIAutomationScrollItemPattern_Release(scroll);
	IUIAutomationElement_Release(image);
}

static xui_widget scroll_host(xui_widget parent, xui_rect_t rect)
{
	xui_widget host;
	OK(xuiScrollViewCreate(context, &host, NULL));
	OK(xuiWidgetAddChild(parent, host));
	OK(xuiWidgetSetRect(host, rect));
	OK(xuiScrollViewSetContentSize(host, rect.fW - 12, 480));
	return host;
}
#endif

static int only_selected(IUIAutomationSelectionPattern* selection, const wchar_t* expected, const char* label)
{
	IUIAutomationElementArray* array = NULL;
	int count = 0, pass;
	BSTR name = NULL;
	HR(IUIAutomationSelectionPattern_GetCurrentSelection(selection, &array));
	if (array) {
		HR(IUIAutomationElementArray_get_Length(array, &count));
		if (count == 1) {
			IUIAutomationElement* entry = NULL;
			HR(IUIAutomationElementArray_GetElement(array, 0, &entry));
			REQUIRE(entry);
			HR(IUIAutomationElement_get_CurrentName(entry, &name));
			IUIAutomationElement_Release(entry);
		}
		IUIAutomationElementArray_Release(array);
	}
	pass = expected ? count == 1 && name && wcscmp(name, expected) == 0 : count == 0;
	printf("%s: selected=%d name=%ls match=%d\n", label, count, name ? name : L"(none)", pass);
	SysFreeString(name);
	return pass;
}

static int is_selected(IUIAutomationSelectionItemPattern* item)
{
	BOOL flag = FALSE;
	HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(item, &flag));
	return !!flag;
}

static IUIAutomationElement* walk(IUIAutomationTreeWalker* walker, IUIAutomationElement* from,
	enum NavigateDirection direction)
{
	IUIAutomationElement* to = NULL;
	switch (direction) {
	case NavigateDirection_Parent: HR(IUIAutomationTreeWalker_GetParentElement(walker, from, &to)); break;
	case NavigateDirection_FirstChild: HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, from, &to)); break;
	case NavigateDirection_LastChild: HR(IUIAutomationTreeWalker_GetLastChildElement(walker, from, &to)); break;
	case NavigateDirection_PreviousSibling: HR(IUIAutomationTreeWalker_GetPreviousSiblingElement(walker, from, &to)); break;
	case NavigateDirection_NextSibling: HR(IUIAutomationTreeWalker_GetNextSiblingElement(walker, from, &to)); break;
	}
	return to;
}

static void expect_relative(IUIAutomation* client, IUIAutomationTreeWalker* walker, IUIAutomationElement* from,
	enum NavigateDirection direction, IUIAutomationElement* expected)
{
	IUIAutomationElement* result = walk(walker, from, direction);
	BOOL same = result == NULL && expected == NULL;
	if (result && expected) HR(IUIAutomation_CompareElements(client, result, expected, &same));
	if (!same) printf("unexpected relationship in direction %d\n", direction);
	CHECK(same);
	if (result) IUIAutomationElement_Release(result);
}

static void check_navigation(HWND window, IUIAutomation* client, IUIAutomationElement* view,
	IUIAutomationElement* first, IUIAutomationElement* tail)
{
	IUIAutomationTreeWalker* walker = NULL;
	IUIAutomationElement *outer, *after, *doc, *head, *table, *last, *row;
	CONTROLTYPEID type;
	HR(IUIAutomation_get_RawViewWalker(client, &walker));
	REQUIRE(walker);
	expect_relative(client, walker, view, NavigateDirection_FirstChild, first);
	expect_relative(client, walker, view, NavigateDirection_LastChild, tail);
	expect_relative(client, walker, tail, NavigateDirection_FirstChild, NULL);
	expect_relative(client, walker, tail, NavigateDirection_NextSibling, NULL);
	expect_relative(client, walker, first, NavigateDirection_PreviousSibling, NULL);

	outer = walk(walker, first, NavigateDirection_NextSibling);
	REQUIRE(outer);
	after = walk(walker, outer, NavigateDirection_NextSibling);
	REQUIRE(after);
	expect_relative(client, walker, after, NavigateDirection_PreviousSibling, outer);
	doc = walk(walker, outer, NavigateDirection_FirstChild);
	REQUIRE(doc);
	HR(IUIAutomationElement_get_CurrentControlType(doc, &type));
	CHECK(type == UIA_DocumentControlTypeId);
	expect_relative(client, walker, outer, NavigateDirection_LastChild, doc);
	expect_relative(client, walker, doc, NavigateDirection_Parent, outer);
	expect_relative(client, walker, doc, NavigateDirection_NextSibling, NULL);
	head = walk(walker, doc, NavigateDirection_FirstChild);
	last = walk(walker, doc, NavigateDirection_LastChild);
	REQUIRE(head && last);
	table = walk(walker, head, NavigateDirection_NextSibling);
	REQUIRE(table);
	HR(IUIAutomationElement_get_CurrentControlType(table, &type));
	CHECK(type == UIA_TableControlTypeId);
	expect_relative(client, walker, table, NavigateDirection_PreviousSibling, head);
	expect_relative(client, walker, table, NavigateDirection_NextSibling, last);
	expect_relative(client, walker, last, NavigateDirection_PreviousSibling, table);
	expect_relative(client, walker, last, NavigateDirection_NextSibling, NULL);
	expect_relative(client, walker, head, NavigateDirection_PreviousSibling, NULL);
	row = walk(walker, table, NavigateDirection_FirstChild);
	REQUIRE(row);
	expect_relative(client, walker, row, NavigateDirection_Parent, table);

	OK(SendMessageW(window, COMMAND, COLLAPSE, 0));
	expect_relative(client, walker, outer, NavigateDirection_FirstChild, NULL);
	expect_relative(client, walker, outer, NavigateDirection_LastChild, NULL);
	expect_relative(client, walker, outer, NavigateDirection_NextSibling, after);
	expect_relative(client, walker, after, NavigateDirection_PreviousSibling, outer);
	OK(SendMessageW(window, COMMAND, EXPAND, 0));
	expect_relative(client, walker, outer, NavigateDirection_FirstChild, doc);
	expect_relative(client, walker, outer, NavigateDirection_NextSibling, after);
	expect_relative(client, walker, view, NavigateDirection_LastChild, tail);
	IUIAutomationElement_Release(row);
	IUIAutomationElement_Release(last);
	IUIAutomationElement_Release(table);
	IUIAutomationElement_Release(head);
	IUIAutomationElement_Release(doc);
	IUIAutomationElement_Release(after);
	IUIAutomationElement_Release(outer);
	IUIAutomationTreeWalker_Release(walker);
	printf("mixed message/document navigation: %d failures so far\n", failures);
}

static void check_object_bounds(HWND window, IUIAutomation* client, IUIAutomationElement* view)
{
	IUIAutomationTreeWalker* walker = NULL;
	IUIAutomationElement* row = find_named(client, view, L"Embedded document");
	IUIAutomationElement* image = find_named(client, row, L"Wide image");
	HR(IUIAutomation_get_RawViewWalker(client, &walker));
	REQUIRE(walker);
	IUIAutomationElement* document = walk(walker, row, NavigateDirection_FirstChild);
	REQUIRE(document);
	LONG previous_width = 0;
	const int widths[] = {320, 220};
	for (size_t i = 0; i < sizeof(widths) / sizeof(widths[0]); ++i) {
		RECT body, object, row_bounds;
		BOOL same, offscreen;
		OK(SendMessageW(window, COMMAND, RESIZE_OBJECT, widths[i]));
		HR(IUIAutomationElement_get_CurrentBoundingRectangle(document, &body));
		HR(IUIAutomationElement_get_CurrentBoundingRectangle(image, &object));
		HR(IUIAutomationElement_get_CurrentBoundingRectangle(row, &row_bounds));
		HR(IUIAutomationElement_get_CurrentIsOffscreen(image, &offscreen));
		REQUIRE(body.right > body.left + 4 && body.right + 2 < row_bounds.right &&
			object.bottom > object.top && object.top >= body.top && object.bottom <= body.bottom);
		if (i) REQUIRE(body.right - body.left < previous_width);
		previous_width = body.right - body.left;
		printf("Embedded image at list width %d: body=%ld px, UIA object=%ld px, overflow=%ld px\n",
			widths[i], previous_width, object.right - object.left, object.right - body.right);
		CHECK(!offscreen && object.left == body.left && object.right == body.right);
		for (int outside = 0; outside <= 1; ++outside) {
			POINT point = {body.right + (outside ? 2 : -2), (object.top + object.bottom) / 2};
			IUIAutomationElement* hit = NULL;
			REQUIRE(SendMessageW(window, COMMAND, HIT_OBJECT, MAKELPARAM(point.x, point.y)) ==
				(outside ? XUI_ERROR_NOT_FOUND : XUI_OK));
			HR(IUIAutomation_ElementFromPoint(client, point, &hit));
			REQUIRE(hit);
			HR(IUIAutomation_CompareElements(client, hit, outside ? row : image, &same));
			printf("  %s body: hit expected %s=%d\n", outside ? "outside" : "inside",
				outside ? "row" : "image", same);
			CHECK(same);
			IUIAutomationElement_Release(hit);
		}
		IUIAutomationElement* current = find_named(client, row, L"Wide image");
		HR(IUIAutomation_CompareElements(client, image, current, &same));
		CHECK(same);
		IUIAutomationElement_Release(current);
	}
	IUIAutomationScrollItemPattern* scroll = scroll_item(image);
	RECT revealed, repeated;
	BOOL offscreen;
	OK(SendMessageW(window, COMMAND, PREPARE_OBJECT_REVEAL, 0));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(image, &offscreen));
	REQUIRE(offscreen);
	HR(IUIAutomationScrollItemPattern_ScrollIntoView(scroll));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(image, &revealed));
	check_revealed_image(window, client, image, &revealed, previous_width);
	OK(SendMessageW(window, COMMAND, OBJECT_SCROLL_STATE, 0));
	HR(IUIAutomationScrollItemPattern_ScrollIntoView(scroll));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(image, &repeated));
	CHECK(EqualRect(&revealed, &repeated) && SendMessageW(window, COMMAND, OBJECT_SCROLL_STATE, 1));

	OK(SendMessageW(window, COMMAND, RESIZE_OBJECT, 130));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(image, &revealed));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(image, &offscreen));
	REQUIRE(offscreen && revealed.right == revealed.left);
	OK(SendMessageW(window, COMMAND, PREPARE_OBJECT_REVEAL, 0));
	OK(SendMessageW(window, COMMAND, OBJECT_SCROLL_STATE, 0));
	HRESULT result = IUIAutomationScrollItemPattern_ScrollIntoView(scroll);
	int same_offsets = (int)SendMessageW(window, COMMAND, OBJECT_SCROLL_STATE, 1);
	printf("Fully body-clipped image: hr=%08lx, offset unchanged=%d\n", (unsigned long)result, same_offsets);
	CHECK(result == (HRESULT)UIA_E_NOTSUPPORTED && same_offsets);
	OK(SendMessageW(window, COMMAND, RESIZE_OBJECT, 220));
	HR(IUIAutomationScrollItemPattern_ScrollIntoView(scroll));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(image, &revealed));
	check_revealed_image(window, client, image, &revealed, previous_width);

	/* The list intersects this clip, but the image is to its right and list scrolling is vertical. */
	OK(SendMessageW(window, COMMAND, CLIP_OBJECT, 80));
	OK(SendMessageW(window, COMMAND, PREPARE_OBJECT_REVEAL, 0));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(image, &offscreen));
	REQUIRE(offscreen);
	OK(SendMessageW(window, COMMAND, OBJECT_SCROLL_STATE, 0));
	result = IUIAutomationScrollItemPattern_ScrollIntoView(scroll);
	same_offsets = (int)SendMessageW(window, COMMAND, OBJECT_SCROLL_STATE, 1);
	printf("Image behind fixed horizontal clip: hr=%08lx, offset unchanged=%d\n", (unsigned long)result, same_offsets);
	CHECK(result == (HRESULT)UIA_E_NOTSUPPORTED && same_offsets);
	OK(SendMessageW(window, COMMAND, CLIP_OBJECT, WIDTH));

	OK(SendMessageW(window, COMMAND, DISABLE, 0));
	OK(SendMessageW(window, COMMAND, OBJECT_SCROLL_STATE, 0));
	CHECK(IUIAutomationScrollItemPattern_ScrollIntoView(scroll) == (HRESULT)UIA_E_ELEMENTNOTENABLED);
	CHECK(SendMessageW(window, COMMAND, OBJECT_SCROLL_STATE, 1));
	OK(SendMessageW(window, COMMAND, ENABLE, 0));
	OK(SendMessageW(window, COMMAND, REPLACE_OBJECT, 0));
	OK(SendMessageW(window, COMMAND, OBJECT_SCROLL_STATE, 0));
	CHECK(IUIAutomationScrollItemPattern_ScrollIntoView(scroll) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(SendMessageW(window, COMMAND, OBJECT_SCROLL_STATE, 1));
	IUIAutomationScrollItemPattern_Release(scroll);
	IUIAutomationElement_Release(document);
	IUIAutomationElement_Release(image);
	IUIAutomationElement_Release(row);
	IUIAutomationTreeWalker_Release(walker);
}

static IUIAutomationElement* required_child(IUIAutomationTreeWalker* walker, IUIAutomationElement* from,
	enum NavigateDirection direction, CONTROLTYPEID expected)
{
	IUIAutomationElement* child = walk(walker, from, direction);
	CONTROLTYPEID type;
	REQUIRE(child);
	HR(IUIAutomationElement_get_CurrentControlType(child, &type));
	if (type != expected) fprintf(stderr, "direction=%d expected type=%d actual type=%d\n", direction, expected, type);
	REQUIRE(type == expected);
	return child;
}

static IUIAutomationElement* document_table(IUIAutomation* client, IUIAutomationElement* view,
	IUIAutomationTreeWalker* walker, const wchar_t* name)
{
	IUIAutomationElement* message = find_named(client, view, name);
	IUIAutomationElement* doc = required_child(walker, message, NavigateDirection_FirstChild, UIA_DocumentControlTypeId);
	IUIAutomationElement* table = required_child(walker, doc, NavigateDirection_FirstChild, UIA_TableControlTypeId);
	IUIAutomationElement_Release(doc);
	IUIAutomationElement_Release(message);
	return table;
}

static IUIAutomationGridPattern* table_grid(IUIAutomationElement* table)
{
	IUIAutomationGridPattern* grid = NULL;
	int rows, cols;
	HR(IUIAutomationElement_GetCurrentPatternAs(table, UIA_GridPatternId, &IID_IUIAutomationGridPattern, (void**)&grid));
	REQUIRE(grid);
	HR(IUIAutomationGridPattern_get_CurrentRowCount(grid, &rows));
	HR(IUIAutomationGridPattern_get_CurrentColumnCount(grid, &cols));
	CHECK(rows == 2 && cols == 1);
	return grid;
}

static IUIAutomationElement* expect_grid_cell(IUIAutomation* client, IUIAutomationTreeWalker* walker,
	IUIAutomationElement* table, IUIAutomationGridPattern* grid, const wchar_t* expected)
{
	IUIAutomationElement* row = required_child(walker, table, NavigateDirection_LastChild, UIA_GroupControlTypeId);
	IUIAutomationElement* tree_cell = required_child(walker, row, NavigateDirection_FirstChild, UIA_DataItemControlTypeId);
	IUIAutomationElement *cell = NULL, *owner = NULL;
	IUIAutomationGridItemPattern* item = NULL;
	BOOL same, belongs;
	VARIANT value;
	IUIAutomationElement_Release(row);
	HR(IUIAutomationGridPattern_GetItem(grid, 1, 0, &cell));
	REQUIRE(cell);
	HR(IUIAutomation_CompareElements(client, cell, tree_cell, &same));
	HR(IUIAutomationElement_GetCurrentPatternAs(cell, UIA_GridItemPatternId,
		&IID_IUIAutomationGridItemPattern, (void**)&item));
	REQUIRE(item);
	HR(IUIAutomationGridItemPattern_get_CurrentContainingGrid(item, &owner));
	REQUIRE(owner);
	HR(IUIAutomation_CompareElements(client, owner, table, &belongs));
	HR(IUIAutomationElement_GetCurrentPropertyValue(cell, UIA_ValueValuePropertyId, &value));
	const wchar_t* actual = value.vt == VT_BSTR && value.bstrVal ? value.bstrVal : L"(none)";
	printf("Grid.GetItem(1,0): expected=%ls actual=%ls same-as-tree=%d containing-grid=%d\n",
		expected, actual, same, belongs);
	CHECK(same && belongs && !wcscmp(actual, expected));
	VariantClear(&value);
	IUIAutomationElement_Release(owner);
	IUIAutomationGridItemPattern_Release(item);
	IUIAutomationElement_Release(cell);
	return tree_cell;
}

static void check_merged_grid(HWND window, IUIAutomation* client, IUIAutomationElement* view,
	IUIAutomationTreeWalker* walker)
{
	OK(SendMessageW(window, COMMAND, REPLACE_MERGED, 0));
	IUIAutomationElement *table = document_table(client, view, walker, L"Second document");
	IUIAutomationElement *anchor = NULL, *covered = NULL, *neighbor = NULL, *missing = NULL;
	IUIAutomationGridPattern* grid = NULL;
	IUIAutomationGridItemPattern* item = NULL;
	BOOL same;
	int span;
	HR(IUIAutomationElement_GetCurrentPatternAs(table, UIA_GridPatternId, &IID_IUIAutomationGridPattern, (void**)&grid));
	REQUIRE(grid);
	HR(IUIAutomationGridPattern_GetItem(grid, 0, 1, &anchor));
	HR(IUIAutomationGridPattern_GetItem(grid, 1, 1, &covered));
	HR(IUIAutomationGridPattern_GetItem(grid, 1, 2, &neighbor));
	REQUIRE(anchor && covered && neighbor);
	HR(IUIAutomation_CompareElements(client, anchor, covered, &same));
	CHECK(same);
	HR(IUIAutomation_CompareElements(client, anchor, neighbor, &same));
	CHECK(!same);
	HR(IUIAutomationElement_GetCurrentPatternAs(covered, UIA_GridItemPatternId,
		&IID_IUIAutomationGridItemPattern, (void**)&item));
	REQUIRE(item);
	HR(IUIAutomationGridItemPattern_get_CurrentRowSpan(item, &span));
	CHECK(span == 2);
	CHECK(FAILED(IUIAutomationGridPattern_GetItem(grid, 2, 1, &missing)) && !missing);
	if (missing) IUIAutomationElement_Release(missing);
	IUIAutomationGridItemPattern_Release(item);
	IUIAutomationElement_Release(neighbor);
	IUIAutomationElement_Release(covered);
	IUIAutomationElement_Release(anchor);
	IUIAutomationGridPattern_Release(grid);
	IUIAutomationElement_Release(table);
}

static void check_document_grid(HWND window, IUIAutomation* client, IUIAutomationElement* view)
{
	IUIAutomationTreeWalker* walker = NULL;
	IUIAutomationElement *first, *later, *second, *cell, *replacement, *new_cell, *found, *stale = NULL;
	IUIAutomationGridPattern *first_grid, *later_grid, *second_grid, *new_grid;
	IUIAutomationScrollItemPattern* scroll = NULL;
	BOOL offscreen, same;
	RECT before, after, repeated;
	HR(IUIAutomation_get_RawViewWalker(client, &walker));
	REQUIRE(walker);
	first = document_table(client, view, walker, L"Embedded document");
	later = required_child(walker, first, NavigateDirection_NextSibling, UIA_TableControlTypeId);
	second = document_table(client, view, walker, L"Second document");
	first_grid = table_grid(first);
	later_grid = table_grid(later);
	second_grid = table_grid(second);
	found = expect_grid_cell(client, walker, first, first_grid, L"First value");
	IUIAutomationElement_Release(found);
	found = expect_grid_cell(client, walker, later, later_grid, L"Later value");
	IUIAutomationElement_Release(found);
	cell = expect_grid_cell(client, walker, second, second_grid, L"Second value");
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(cell, &before));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(cell, &offscreen));
	REQUIRE(offscreen && before.bottom == before.top);
	HR(IUIAutomationElement_GetCurrentPatternAs(cell, UIA_ScrollItemPatternId,
		&IID_IUIAutomationScrollItemPattern, (void**)&scroll));
	REQUIRE(scroll);
	HR(IUIAutomationScrollItemPattern_ScrollIntoView(scroll));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(cell, &offscreen));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(cell, &after));
	printf("Remote document cell reveal: offscreen=%d width=%ld height=%ld\n",
		offscreen, after.right - after.left, after.bottom - after.top);
	CHECK(!offscreen && after.bottom - after.top == 34 && after.right > after.left);
	HR(IUIAutomationScrollItemPattern_ScrollIntoView(scroll));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(cell, &repeated));
	CHECK(EqualRect(&after, &repeated));
	found = expect_grid_cell(client, walker, second, second_grid, L"Second value");
	HR(IUIAutomation_CompareElements(client, cell, found, &same));
	CHECK(same);
	IUIAutomationElement_Release(found);

	OK(SendMessageW(window, COMMAND, REPLACE_DOCUMENT, 0));
	HRESULT old_result = IUIAutomationGridPattern_GetItem(second_grid, 1, 0, &stale);
	printf("Replaced table GetItem: hr=%08lx\n", (unsigned long)old_result);
	CHECK(old_result == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE && !stale);
	if (stale) IUIAutomationElement_Release(stale);
	replacement = document_table(client, view, walker, L"Second document");
	new_grid = table_grid(replacement);
	new_cell = expect_grid_cell(client, walker, replacement, new_grid, L"Replacement");
	HR(IUIAutomation_CompareElements(client, cell, new_cell, &same));
	CHECK(!same);
	found = expect_grid_cell(client, walker, first, first_grid, L"First value");
	IUIAutomationElement_Release(found);
	IUIAutomationElement_Release(new_cell);
	IUIAutomationGridPattern_Release(new_grid);
	IUIAutomationElement_Release(replacement);
	IUIAutomationScrollItemPattern_Release(scroll);
	IUIAutomationElement_Release(cell);
	IUIAutomationGridPattern_Release(second_grid);
	IUIAutomationGridPattern_Release(later_grid);
	IUIAutomationGridPattern_Release(first_grid);
	IUIAutomationElement_Release(second);
	IUIAutomationElement_Release(later);
	IUIAutomationElement_Release(first);
	check_merged_grid(window, client, view, walker);
	IUIAutomationTreeWalker_Release(walker);
}

static int compare_cycles(const void* a, const void* b)
{
	ULONG64 left = *(const ULONG64*)a, right = *(const ULONG64*)b;
	return left < right ? -1 : left > right;
}

static ULONG64 grid_cycles(HANDLE thread, IUIAutomationGridPattern* grid)
{
	ULONG64 start, finish;
	REQUIRE(QueryThreadCycleTime(thread, &start));
	for (int i = 0; i < 16; ++i) {
		IUIAutomationElement* cell = NULL;
		HR(IUIAutomationGridPattern_GetItem(grid, i % 2, 0, &cell));
		REQUIRE(cell);
		IUIAutomationElement_Release(cell);
	}
	REQUIRE(QueryThreadCycleTime(thread, &finish));
	return finish - start;
}

static void check_dense_grid(HWND window, IUIAutomation* client, IUIAutomationElement* view)
{
	IUIAutomationTreeWalker* walker = NULL;
	HR(IUIAutomation_get_RawViewWalker(client, &walker));
	REQUIRE(walker);
	IUIAutomationElement* first = document_table(client, view, walker, L"Embedded document");
	IUIAutomationElement* tail = required_child(walker, view, NavigateDirection_LastChild, UIA_ListItemControlTypeId);
	IUIAutomationElement* message = required_child(walker, tail, NavigateDirection_PreviousSibling, UIA_GroupControlTypeId);
	IUIAutomationElement* document = required_child(walker, message, NavigateDirection_FirstChild, UIA_DocumentControlTypeId);
	IUIAutomationElement* second = required_child(walker, document, NavigateDirection_FirstChild, UIA_TableControlTypeId);
	IUIAutomationGridPattern* early_grid = table_grid(first);
	IUIAutomationGridPattern* late_grid = table_grid(second);
	IUIAutomationElement* cell = expect_grid_cell(client, walker, first, early_grid, L"First value");
	IUIAutomationElement_Release(cell);
	cell = expect_grid_cell(client, walker, second, late_grid, L"Second value");
	IUIAutomationElement_Release(cell);

	HANDLE thread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, GetWindowThreadProcessId(window, NULL));
	REQUIRE(thread);
	ULONG64 early[5], late[5];
	/* Compare CPU work in the same server thread, excluding client and scheduler time. */
	for (int i = 0; i < 5; ++i) {
		if (i % 2) late[i] = grid_cycles(thread, late_grid);
		early[i] = grid_cycles(thread, early_grid);
		if (!(i % 2)) late[i] = grid_cycles(thread, late_grid);
	}
	CloseHandle(thread);
	qsort(early, 5, sizeof(early[0]), compare_cycles);
	qsort(late, 5, sizeof(late[0]), compare_cycles);
	printf("Dense Grid.GetItem across %d messages: early=%llu late=%llu cycles per 16 calls\n",
		DENSE_GRID_ROWS, (unsigned long long)early[2], (unsigned long long)late[2]);
	CHECK(late[2] <= early[2] * 8 + 1000000);
	IUIAutomationGridPattern_Release(late_grid);
	IUIAutomationGridPattern_Release(early_grid);
	IUIAutomationElement_Release(second);
	IUIAutomationElement_Release(document);
	IUIAutomationElement_Release(message);
	IUIAutomationElement_Release(tail);
	IUIAutomationElement_Release(first);
	IUIAutomationTreeWalker_Release(walker);
}

enum { LIST_INVALIDATED, FIRST_SELECTED, TAIL_SELECTED, FIRST_REMOVED, TAIL_REMOVED, RICH_SELECTED,
	OTHER_EVENT, EVENT_COUNT };
static LONG row_events[EVENT_COUNT];
static LONG row_event_refs = 1;
static ULONG STDMETHODCALLTYPE events_add_ref(IUIAutomationEventHandler* handler)
{ (void)handler; return (ULONG)InterlockedIncrement(&row_event_refs); }
static ULONG STDMETHODCALLTYPE events_release(IUIAutomationEventHandler* handler)
{ (void)handler; return (ULONG)InterlockedDecrement(&row_event_refs); }
static HRESULT STDMETHODCALLTYPE events_query(IUIAutomationEventHandler* handler, REFIID iid, void** out)
{
	if (!out) return E_POINTER;
	*out = NULL;
	if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationEventHandler)) return E_NOINTERFACE;
	events_add_ref(handler);
	*out = handler;
	return S_OK;
}
static HRESULT STDMETHODCALLTYPE events_receive(IUIAutomationEventHandler* handler, IUIAutomationElement* sender, EVENTID id)
{
	(void)handler;
	BSTR name = NULL;
	int index = OTHER_EVENT;
	if (sender && SUCCEEDED(IUIAutomationElement_get_CachedName(sender, &name)) && name) {
		if (id == UIA_Selection_InvalidatedEventId && !wcscmp(name, L"Message selection")) index = LIST_INVALIDATED;
		if (id == UIA_SelectionItem_ElementSelectedEventId) {
			if (!wcscmp(name, L"Plain message")) index = FIRST_SELECTED;
			if (!wcscmp(name, L"Tail message")) index = TAIL_SELECTED;
			if (!wcscmp(name, L"Embedded document")) index = RICH_SELECTED;
		}
		if (id == UIA_SelectionItem_ElementRemovedFromSelectionEventId) {
			if (!wcscmp(name, L"Plain message")) index = FIRST_REMOVED;
			if (!wcscmp(name, L"Tail message")) index = TAIL_REMOVED;
		}
	}
	SysFreeString(name);
	InterlockedIncrement(&row_events[index]);
	return S_OK;
}
static IUIAutomationEventHandlerVtbl events_vtbl = {events_query, events_add_ref, events_release, events_receive};
static IUIAutomationEventHandler row_event_sink = {&events_vtbl};

static void check_row_events(HWND window, IUIAutomation* client, IUIAutomationElement* view)
{
	static const EVENTID ids[] = {UIA_Selection_InvalidatedEventId, UIA_SelectionItem_ElementSelectedEventId,
		UIA_SelectionItem_ElementRemovedFromSelectionEventId};
	const struct { const char* name; int command; int item; int invalidated; LPARAM arg; } steps[] = {
		{"first", SELECT_FIRST, FIRST_SELECTED, 1, 0}, {"tail via UIA", -1, TAIL_SELECTED, 1, 0},
		{"clear tail", NO_ROW, TAIL_REMOVED, 1, 0}, {"pointer first", POINTER_FIRST, FIRST_SELECTED, 1, 0},
		{"same row", SELECT_FIRST, -1, 0, 0}, {"same pointer", POINTER_FIRST, -1, 0, 0},
		{"plain body", SELECT_PLAIN_BODY, -1, 1, 0}, {"same plain body", SELECT_PLAIN_BODY, -1, 0, 0},
		{"change plain body", SELECT_PLAIN_BODY, -1, 1, 1},
		{"collapse plain body", POINTER_FIRST, -1, 1, 1}, {"same body click", POINTER_FIRST, -1, 0, 1},
		{"restore plain body", SELECT_PLAIN_BODY, -1, 1, 1},
		{"coalesced round trip", ROUND_TRIP_ROWS, -1, 1, 0},
		{"clear first with retained highlight", NO_ROW, FIRST_REMOVED, 1, 1},
		{"rich row", SELECT_RICH, RICH_SELECTED, 1, 0},
		{"rich body", SELECT_RICH_BODY, -1, 1, 0}, {"same rich body", SELECT_RICH_BODY, -1, 0, 0},
		{"rich cell", SELECT_RICH_CELL, -1, 1, 0}, {"same rich cell", SELECT_RICH_CELL, -1, 0, 0}
	};
	IUIAutomationCacheRequest* cache = NULL;
	IUIAutomationElement* tail = find_named(client, view, L"Tail message");
	IUIAutomationSelectionItemPattern* tail_item = selection_item(tail);
	HR(IUIAutomation_CreateCacheRequest(client, &cache));
	HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_NamePropertyId));
	OK(SendMessageW(window, COMMAND, UPDATE, 0));
	for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); ++i)
		HR(IUIAutomation_AddAutomationEventHandler(client, ids[i], view,
			(i == 0 ? TreeScope_Element : TreeScope_Descendants), cache, &row_event_sink));
	for (size_t i = 0; i < sizeof(steps) / sizeof(steps[0]); ++i) {
		LONG before[EVENT_COUNT], delta[EVENT_COUNT];
		for (int j = 0; j < EVENT_COUNT; ++j) before[j] = InterlockedCompareExchange(&row_events[j], 0, 0);
		if (steps[i].command < 0) HR(IUIAutomationSelectionItemPattern_Select(tail_item));
		else OK(SendMessageW(window, COMMAND, steps[i].command, steps[i].arg));
		OK(SendMessageW(window, COMMAND, UPDATE, 0));
		ULONGLONG started = GetTickCount64();
		while (steps[i].invalidated && GetTickCount64() - started < 1300 &&
		       (InterlockedCompareExchange(&row_events[LIST_INVALIDATED], 0, 0) == before[LIST_INVALIDATED] ||
		       (steps[i].item >= 0 && InterlockedCompareExchange(&row_events[steps[i].item], 0, 0) == before[steps[i].item])))
			Sleep(10);
		Sleep(100);
		for (int j = 0; j < EVENT_COUNT; ++j) delta[j] = InterlockedCompareExchange(&row_events[j], 0, 0) - before[j];
		printf("Row event %s: root=%ld first=%ld tail=%ld removed=%ld/%ld rich=%ld other=%ld\n", steps[i].name,
			delta[LIST_INVALIDATED], delta[FIRST_SELECTED], delta[TAIL_SELECTED], delta[FIRST_REMOVED],
			delta[TAIL_REMOVED], delta[RICH_SELECTED], delta[OTHER_EVENT]);
		CHECK(delta[LIST_INVALIDATED] == steps[i].invalidated);
		for (int j = 1; j < EVENT_COUNT; ++j) CHECK(delta[j] == (j == steps[i].item));
	}
	for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); ++i)
		HR(IUIAutomation_RemoveAutomationEventHandler(client, ids[i], view, &row_event_sink));
	IUIAutomationCacheRequest_Release(cache);
	IUIAutomationSelectionItemPattern_Release(tail_item);
	IUIAutomationElement_Release(tail);
}

static int probe_text_pattern(IUIAutomationElement* element, const char* label)
{
	VARIANT available;
	IUnknown* pattern = NULL;
	HR(IUIAutomationElement_GetCurrentPropertyValue(element, UIA_IsTextPatternAvailablePropertyId, &available));
	HRESULT hr = IUIAutomationElement_GetCurrentPattern(element, UIA_TextPatternId, &pattern);
	printf("%s TextPattern: available=%d provider=%d hr=%08lx\n", label,
		available.vt == VT_BOOL && available.boolVal == VARIANT_TRUE,
		pattern != NULL, (unsigned long)hr);
	int supported = available.vt == VT_BOOL && available.boolVal == VARIANT_TRUE && pattern;
	if (pattern) IUnknown_Release(pattern);
	VariantClear(&available);
	return supported;
}

static void check_body_geometry(HWND window, IUIAutomation* client, IUIAutomationElement* view)
{
	IUIAutomationTreeWalker* walker = NULL;
	IUIAutomationElement* plain = find_named(client, view, L"Plain message");
	IUIAutomationElement* rich = find_named(client, view, L"Embedded document");
	HR(IUIAutomation_get_RawViewWalker(client, &walker));
	REQUIRE(walker);
	IUIAutomationElement* body = required_child(walker, rich, NavigateDirection_FirstChild, UIA_DocumentControlTypeId);
	probe_text_pattern(plain, "Plain row");
	probe_text_pattern(body, "Virtual document body");
	IUIAutomationSelectionItemPattern* item = selection_item(plain);
	CHECK(!is_selected(item));
	for (int flags = 0; flags < 8; ++flags)
		CHECK(SendMessageW(window, COMMAND, DRAG_PLAIN_LINE, flags) == TRUE);
	CHECK(SendMessageW(window, COMMAND, SELECT_DURING_PLAIN_DRAG, 0) == TRUE);
	CHECK(is_selected(item));
	IUIAutomationSelectionItemPattern_Release(item);
	IUIAutomationElement_Release(body);
	IUIAutomationTreeWalker_Release(walker);
	IUIAutomationElement_Release(rich);
	IUIAutomationElement_Release(plain);
}

static IUIAutomationTextPattern* body_pattern(IUIAutomationElement* element)
{
	IUIAutomationTextPattern* pattern = NULL;
	HR(IUIAutomationElement_GetCurrentPatternAs(element, UIA_TextPatternId,
		&IID_IUIAutomationTextPattern, (void**)&pattern));
	REQUIRE(pattern);
	return pattern;
}

static void body_text_is(IUIAutomationTextRange* range, int max, const wchar_t* expected)
{
	BSTR text = NULL;
	HR(IUIAutomationTextRange_GetText(range, max, &text));
	if (!text || wcscmp(text, expected)) {
		fprintf(stderr, "Body text mismatch: got [%ls], expected [%ls]\n", text ? text : L"(null)", expected);
		CHECK(0);
	}
	SysFreeString(text);
}

static IUIAutomationTextRange* body_find(IUIAutomationTextRange* range, const wchar_t* value)
{
	IUIAutomationTextRange* match = NULL;
	BSTR text = SysAllocString(value);
	REQUIRE(text);
	HR(IUIAutomationTextRange_FindText(range, text, FALSE, FALSE, &match));
	SysFreeString(text);
	REQUIRE(match);
	return match;
}

static int body_rect(IUIAutomationTextRange* range, POINT* point)
{
	SAFEARRAY* rects = NULL;
	LONG upper = -1;
	HR(IUIAutomationTextRange_GetBoundingRectangles(range, &rects));
	REQUIRE(rects);
	HR(SafeArrayGetUBound(rects, 1, &upper));
	if (upper >= 3 && point) {
		double* p;
		HR(SafeArrayAccessData(rects, (void**)&p));
		CHECK(p[2] > 0 && p[3] > 0);
		*point = (POINT){(LONG)(p[0] + p[2] / 2), (LONG)(p[1] + p[3] / 2)};
		HR(SafeArrayUnaccessData(rects));
	}
	SafeArrayDestroy(rects);
	return (int)(upper + 1) / 4;
}

static void body_array(IUIAutomationTextPattern* pattern, int visible, const wchar_t* expected)
{
	IUIAutomationTextRangeArray* ranges = NULL;
	int count = -1;
	HR(visible ? IUIAutomationTextPattern_GetVisibleRanges(pattern, &ranges) :
		IUIAutomationTextPattern_GetSelection(pattern, &ranges));
	REQUIRE(ranges);
	HR(IUIAutomationTextRangeArray_get_Length(ranges, &count));
	CHECK(count == (expected != NULL));
	if (expected && count) {
		IUIAutomationTextRange* range = NULL;
		HR(IUIAutomationTextRangeArray_GetElement(ranges, 0, &range));
		body_text_is(range, -1, expected);
		IUIAutomationTextRange_Release(range);
	}
	IUIAutomationTextRangeArray_Release(ranges);
}

static void body_stale(IUIAutomationTextRange* range, const char* phase)
{
	BSTR text = NULL;
	HRESULT hr = IUIAutomationTextRange_GetText(range, -1, &text);
	printf("Retained %s: hr=%08lx\n", phase, (unsigned long)hr);
	CHECK(hr == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE && !text);
	SysFreeString(text);
}

static volatile LONG body_events[3];
static SAFEARRAY *plain_runtime, *rich_runtime;
static IUIAutomation* body_event_client;
static HRESULT STDMETHODCALLTYPE body_receive(IUIAutomationEventHandler* handler, IUIAutomationElement* sender, EVENTID id)
{
	(void)handler;
	SAFEARRAY* runtime = NULL;
	int index = 2;
	if (id == UIA_Text_TextSelectionChangedEventId && sender &&
	    SUCCEEDED(IUIAutomationElement_GetRuntimeId(sender, &runtime)) && runtime) {
		BOOL equal = FALSE;
		if (SUCCEEDED(IUIAutomation_CompareRuntimeIds(body_event_client, runtime, plain_runtime, &equal)) && equal)
			index = 0;
		else if (SUCCEEDED(IUIAutomation_CompareRuntimeIds(body_event_client, runtime, rich_runtime, &equal)) && equal)
			index = 1;
	}
	if (runtime) SafeArrayDestroy(runtime);
	InterlockedIncrement(&body_events[index]);
	return S_OK;
}
static IUIAutomationEventHandlerVtbl body_events_vtbl = {events_query, events_add_ref, events_release, body_receive};
static IUIAutomationEventHandler body_event_sink = {&body_events_vtbl};

static void body_event_count(HWND window, LONG plain, LONG rich, const char* phase)
{
	OK(SendMessageW(window, COMMAND, UPDATE, 0));
	ULONGLONG started = GetTickCount64();
	while (GetTickCount64() - started < 1800 &&
	       (InterlockedCompareExchange(&body_events[0], 0, 0) < plain ||
	        InterlockedCompareExchange(&body_events[1], 0, 0) < rich)) Sleep(10);
	Sleep(120);
	printf("Text selection %s: plain=%ld rich=%ld other=%ld\n", phase,
		body_events[0], body_events[1], body_events[2]);
	CHECK(body_events[0] == plain && body_events[1] == rich && !body_events[2]);
}

static void check_body_text(HWND window, IUIAutomation* client, IUIAutomationElement* view)
{
	static const wchar_t plain_text[] = L"alpha\nbravo\ncharli\x00e9 \xd83d\xde00";
	static const wchar_t rich_text[] = L"Before table\nItem\nPicked cell\nAfter table\n";
	IUIAutomationTreeWalker* walker = NULL;
	IUIAutomationElement* plain = find_named(client, view, L"Plain message");
	IUIAutomationElement* rich = find_named(client, view, L"Embedded document");
	HR(IUIAutomation_get_RawViewWalker(client, &walker));
	IUIAutomationElement* body = required_child(walker, rich, NavigateDirection_FirstChild, UIA_DocumentControlTypeId);
	int plain_supported = probe_text_pattern(plain, "Plain row");
	int rich_supported = probe_text_pattern(body, "Virtual document body");
	CHECK(plain_supported && rich_supported);
	if (!plain_supported || !rich_supported) goto done;
	CHECK(!probe_text_pattern(view, "List root"));
	CHECK(!probe_text_pattern(rich, "Rich outer row"));
	IUIAutomationSelectionItemPattern* item = selection_item(plain);
	IUIAutomationTextPattern* pt = body_pattern(plain);
	IUIAutomationTextPattern* rt = body_pattern(body);
	IUIAutomationTextRange *pd = NULL, *rd = NULL, *copy = NULL, *range = NULL, *point = NULL;
	IUIAutomationElement* enclosing = NULL;
	enum SupportedTextSelection supported;
	BOOL same = FALSE;
	HR(IUIAutomationTextPattern_get_SupportedTextSelection(pt, &supported));
	CHECK(supported == SupportedTextSelection_Single);
	HR(IUIAutomationTextPattern_get_SupportedTextSelection(rt, &supported));
	CHECK(supported == SupportedTextSelection_Single);
	HR(IUIAutomationTextPattern_get_DocumentRange(pt, &pd));
	HR(IUIAutomationTextPattern_get_DocumentRange(rt, &rd));
	body_text_is(pd, -1, plain_text);
	body_text_is(rd, -1, rich_text);
	body_text_is(pd, 20, L"alpha\nbravo\ncharli\x00e9 ");
	body_array(pt, 0, NULL);
	body_array(rt, 0, NULL);
	HR(IUIAutomationTextRange_Clone(pd, &copy));
	HR(IUIAutomationTextRange_Compare(pd, copy, &same));
	CHECK(same);
	enum TextPatternRangeEndpoint start = TextPatternRangeEndpoint_Start, end = TextPatternRangeEndpoint_End;
	CHECK(FAILED(IUIAutomationTextRange_MoveEndpointByRange(copy, start, rd, start)));
	IUIAutomationTextRange_Release(copy);
	IUIAutomationTextRange* bravo = body_find(pd, L"bravo");
	IUIAutomationTextRange* before = body_find(rd, L"Before");
	IUIAutomationTextRange* emoji = body_find(pd, L"\xd83d\xde00");
	body_text_is(emoji, 1, L"");
	body_text_is(emoji, 2, L"\xd83d\xde00");
	IUIAutomationTextRange_Release(emoji);
	POINT plain_point = {0}, rich_point = {0};
	CHECK(body_rect(bravo, &plain_point) == 1);
	CHECK(body_rect(before, &rich_point) == 1);
	const wchar_t* visible_rich = L"Before table\nItem\nPicked cell";
	body_array(pt, 1, plain_text);
	body_array(rt, 1, visible_rich);
	HR(IUIAutomationTextPattern_RangeFromPoint(pt, plain_point, &point));
	body_text_is(point, -1, L"");
	HR(IUIAutomationTextRange_ExpandToEnclosingUnit(point, TextUnit_Line));
	body_text_is(point, -1, L"bravo\n");
	IUIAutomationTextRange_Release(point);
	HR(IUIAutomationTextPattern_RangeFromPoint(rt, rich_point, &point));
	HR(IUIAutomationTextRange_ExpandToEnclosingUnit(point, TextUnit_Line));
	body_text_is(point, -1, L"Before table\n");
	IUIAutomationTextRange_Release(point);
	HR(IUIAutomationTextRange_GetEnclosingElement(before, &enclosing));
	HR(IUIAutomation_CompareElements(client, enclosing, body, &same));
	CHECK(same);
	IUIAutomationElement_Release(enclosing);
	IUIAutomationElement* paragraph = walk(walker, body, NavigateDirection_FirstChild);
	REQUIRE(paragraph);
	HR(IUIAutomationTextPattern_RangeFromChild(rt, paragraph, &range));
	body_text_is(range, -1, L"Before table");
	int moved = 0;
	HR(IUIAutomationTextRange_MoveEndpointByUnit(range, end, TextUnit_Character, -1, &moved));
	CHECK(moved == -1);
	body_text_is(range, -1, L"Before tabl");
	IUIAutomationTextRange_Release(range);
	range = NULL;
	CHECK(FAILED(IUIAutomationTextPattern_RangeFromChild(rt, plain, &range)) && !range);
	IUIAutomationElementArray* children = NULL;
	int child_count = 0;
	HR(IUIAutomationTextRange_GetChildren(rd, &children));
	HR(IUIAutomationElementArray_get_Length(children, &child_count));
	CHECK(child_count >= 2);
	IUIAutomationElementArray_Release(children);
	IUIAutomationElement_Release(paragraph);

	IUIAutomationCacheRequest* cache = NULL;
	body_event_client = client;
	HR(IUIAutomationElement_GetRuntimeId(plain, &plain_runtime));
	HR(IUIAutomationElement_GetRuntimeId(body, &rich_runtime));
	HR(IUIAutomation_CreateCacheRequest(client, &cache));
	HR(IUIAutomation_AddAutomationEventHandler(client, UIA_Text_TextSelectionChangedEventId,
		view, TreeScope_Subtree, cache, &body_event_sink));
	HR(IUIAutomationTextRange_Select(bravo));
	body_event_count(window, 1, 0, "plain selected");
	body_array(pt, 0, L"bravo");
	CHECK(!is_selected(item));
	HR(IUIAutomationTextRange_Select(bravo));
	body_event_count(window, 1, 0, "same range");
	HR(IUIAutomationTextRange_Select(before));
	body_event_count(window, 2, 1, "rich selected, plain cleared");
	body_array(pt, 0, NULL);
	body_array(rt, 0, L"Before");
	OK(SendMessageW(window, COMMAND, ROUND_TRIP_BODY, 0));
	body_event_count(window, 2, 1, "coalesced round trip");
	OK(SendMessageW(window, COMMAND, BODY_POINTER_DOWN, MAKELPARAM(plain_point.x, plain_point.y)));
	OK(SendMessageW(window, COMMAND, BODY_POINTER_UP, MAKELPARAM(rich_point.x, rich_point.y)));
	IUIAutomationTextRangeArray *plain_cross = NULL, *rich_cross = NULL;
	int plain_count = 0, rich_count = 0;
	HR(IUIAutomationTextPattern_GetSelection(pt, &plain_cross));
	HR(IUIAutomationTextPattern_GetSelection(rt, &rich_cross));
	HR(IUIAutomationTextRangeArray_get_Length(plain_cross, &plain_count));
	HR(IUIAutomationTextRangeArray_get_Length(rich_cross, &rich_count));
	CHECK(plain_count == 1 && rich_count == 1);
	if (plain_count == 1 && rich_count == 1) {
		int order;
		HR(IUIAutomationTextRangeArray_GetElement(plain_cross, 0, &range));
		HR(IUIAutomationTextPattern_RangeFromPoint(pt, plain_point, &point));
		HR(IUIAutomationTextRange_CompareEndpoints(range, start, point, start, &order));
		CHECK(order == 0);
		HR(IUIAutomationTextRange_CompareEndpoints(range, end, pd, end, &order));
		CHECK(order == 0);
		IUIAutomationTextRange_Release(point);
		IUIAutomationTextRange_Release(range);
		HR(IUIAutomationTextRangeArray_GetElement(rich_cross, 0, &range));
		HR(IUIAutomationTextPattern_RangeFromPoint(rt, rich_point, &point));
		HR(IUIAutomationTextRange_CompareEndpoints(range, start, rd, start, &order));
		CHECK(order == 0);
		HR(IUIAutomationTextRange_CompareEndpoints(range, end, point, end, &order));
		CHECK(order == 0);
		IUIAutomationTextRange_Release(point);
		IUIAutomationTextRange_Release(range);
	}
	IUIAutomationTextRangeArray_Release(plain_cross);
	IUIAutomationTextRangeArray_Release(rich_cross);
	body_event_count(window, 3, 2, "cross-body drag");
	OK(SendMessageW(window, COMMAND, CLEAR_BODY, 0));
	body_event_count(window, 4, 3, "clear both projected ranges");
	body_array(pt, 0, NULL);
	body_array(rt, 0, NULL);
	HR(IUIAutomation_RemoveAutomationEventHandler(client, UIA_Text_TextSelectionChangedEventId, view, &body_event_sink));
	IUIAutomationCacheRequest_Release(cache);
	SafeArrayDestroy(plain_runtime);
	SafeArrayDestroy(rich_runtime);

	OK(SendMessageW(window, COMMAND, PREPARE_OBJECT_REVEAL, 0));
	CHECK(!body_rect(bravo, NULL) && !body_rect(before, NULL));
	body_array(pt, 1, NULL);
	body_array(rt, 1, NULL);
	HR(IUIAutomationTextRange_ScrollIntoView(before, TRUE));
	CHECK(body_rect(before, NULL) == 1);
	HR(IUIAutomationTextRange_ScrollIntoView(bravo, FALSE));
	CHECK(body_rect(bravo, NULL) == 1);
	OK(SendMessageW(window, COMMAND, EDIT_PLAIN, 0));
	body_stale(pd, "plain edit");
	HR(IUIAutomationTextPattern_get_DocumentRange(pt, &copy));
	body_text_is(copy, -1, L"updated plain body");
	IUIAutomationTextRange_Release(copy);

	OK(SendMessageW(window, COMMAND, COLLAPSE, 0));
	body_stale(rd, "rich fold");
	OK(SendMessageW(window, COMMAND, EXPAND, 0));
	body_stale(rd, "rich unfold");
	HR(IUIAutomationTextPattern_get_DocumentRange(rt, &copy));
	body_text_is(copy, -1, rich_text);
	OK(SendMessageW(window, COMMAND, EDIT_RICH, 0));
	body_stale(copy, "rich edit in place");
	IUIAutomationTextRange_Release(copy);
	HR(IUIAutomationTextPattern_get_DocumentRange(rt, &copy));
	body_text_is(copy, -1, L"Edited document\n");
	OK(SendMessageW(window, COMMAND, REPLACE_RICH, 0));
	body_stale(copy, "rich replacement");
	IUIAutomationTextRange_Release(copy);
	IUIAutomationTextPattern_Release(rt);
	IUIAutomationElement_Release(body);
	body = required_child(walker, rich, NavigateDirection_FirstChild, UIA_DocumentControlTypeId);
	rt = body_pattern(body);
	HR(IUIAutomationTextPattern_get_DocumentRange(rt, &copy));
	body_text_is(copy, -1, L"Replacement body\n");
	OK(SendMessageW(window, COMMAND, CLEAR_ROWS, 0));
	body_stale(copy, "row removal");
	IUIAutomationTextRange_Release(copy);
	OK(SendMessageW(window, COMMAND, ADD_BODY, 0));
	IUIAutomationElement* live = find_named(client, view, L"New plain row");
	IUIAutomationTextPattern* live_pattern = body_pattern(live);
	HR(IUIAutomationTextPattern_get_DocumentRange(live_pattern, &copy));
	body_text_is(copy, -1, L"Still live");
	OK(SendMessageW(window, COMMAND, DESTROY_LIST, 0));
	body_stale(copy, "list destruction");
	IUIAutomationTextRange_Release(copy);
	IUIAutomationTextPattern_Release(live_pattern);
	IUIAutomationElement_Release(live);

	IUIAutomationTextRange_Release(bravo);
	IUIAutomationTextRange_Release(before);
	IUIAutomationTextRange_Release(pd);
	IUIAutomationTextRange_Release(rd);
	IUIAutomationTextPattern_Release(pt);
	IUIAutomationTextPattern_Release(rt);
	IUIAutomationSelectionItemPattern_Release(item);
done:
	IUIAutomationElement_Release(body);
	IUIAutomationTreeWalker_Release(walker);
	IUIAutomationElement_Release(rich);
	IUIAutomationElement_Release(plain);
}

static int client_main(HWND window, int mode, const char* desktop_name)
{
	char desktop[64];
	DWORD server_pid;
	REQUIRE(GetUserObjectInformationA(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, desktop, sizeof(desktop), NULL));
	REQUIRE(!strcmp(desktop, desktop_name) && !strncmp(desktop, "XUI-MessageList-", sizeof("XUI-MessageList-") - 1));
	REQUIRE(GetWindowThreadProcessId(window, &server_pid) && server_pid != GetCurrentProcessId());
	printf("MessageList UIA: server=%lu client=%lu desktop=%s\n", server_pid, GetCurrentProcessId(), desktop);
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *view, *first, *tail, *owner = NULL;
	IUIAutomationSelectionPattern* selection = NULL;
	IUIAutomationSelectionItemPattern *first_item, *tail_item;
	BOOL flag, same;

	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	REQUIRE(host);
	view = find_named(client, host, L"Message selection");
#if XUI_ENABLE_SCROLL_VIEW
	if (mode == NESTED_SCROLL) { check_nested_reveal(window, client, view); goto done; }
#endif
	if (mode == DOCUMENT_GRID) { check_document_grid(window, client, view); goto done; }
	if (mode == DENSE_GRID) { check_dense_grid(window, client, view); goto done; }
	if (mode == ROW_EVENTS) { check_row_events(window, client, view); goto done; }
	if (mode == OBJECT_BOUNDS) { check_object_bounds(window, client, view); goto done; }
	if (mode == BODY_GEOMETRY) { check_body_geometry(window, client, view); goto done; }
	if (mode == BODY_TEXT) { check_body_text(window, client, view); goto done; }
	first = find_named(client, view, L"Plain message");
	if (mode == DESCENDANTS) {
		IUIAutomationTreeWalker* walker = NULL;
		IUIAutomationElement* child = NULL;
		ULONGLONG start;
		HR(IUIAutomation_get_RawViewWalker(client, &walker));
		REQUIRE(walker);
		start = GetTickCount64();
		HR(IUIAutomationTreeWalker_GetFirstChildElement(walker, first, &child));
		printf("dense first-child query on a leaf: %llu ms\n", GetTickCount64() - start);
		CHECK(!child);
		if (child) IUIAutomationElement_Release(child);
		IUIAutomationTreeWalker_Release(walker);
		printf("dense FindFirst: searching %d rows for the last row\n", LARGE_ROWS);
		start = GetTickCount64();
		tail = find_named(client, view, L"Tail message");
		const ULONGLONG elapsed = GetTickCount64() - start;
		printf("dense FindFirst: tail found in %llu ms\n", elapsed);
		CHECK(elapsed < 20000);
		IUIAutomationElement_Release(tail);
		IUIAutomationElement_Release(first);
		goto done;
	}
	tail = find_named(client, view, L"Tail message");
	check_clipped_reveal(window, client, view);
	check_navigation(window, client, view, first, tail);
	first_item = selection_item(first);
	tail_item = selection_item(tail);
	HR(IUIAutomationSelectionItemPattern_get_CurrentSelectionContainer(first_item, &owner));
	REQUIRE(owner);
	HR(IUIAutomation_CompareElements(client, view, owner, &same));
	CHECK(same);
	IUIAutomationElement_Release(owner);
	HR(IUIAutomationElement_GetCurrentPatternAs(view, UIA_SelectionPatternId,
		&IID_IUIAutomationSelectionPattern, (void**)&selection));
	REQUIRE(selection);
	HR(IUIAutomationSelectionPattern_get_CurrentCanSelectMultiple(selection, &flag));
	CHECK(!flag);
	HR(IUIAutomationSelectionPattern_get_CurrentIsSelectionRequired(selection, &flag));
	CHECK(!flag);
	CHECK(only_selected(selection, NULL, "initial"));

	OK(SendMessageW(window, COMMAND, TEXT_SELECTION, 0));
	CHECK(only_selected(selection, L"Tail message", "text highlighted in another row"));
	CHECK(is_selected(tail_item) && !is_selected(first_item));
	OK(SendMessageW(window, COMMAND, CELL_SELECTION, 0));
	CHECK(only_selected(selection, L"Tail message", "inner document cell highlighted"));
	OK(SendMessageW(window, COMMAND, NO_ROW, 0));
	CHECK(only_selected(selection, NULL, "document still selected without any list row"));
	CHECK(SUCCEEDED(IUIAutomationSelectionItemPattern_AddToSelection(first_item)));
	CHECK(only_selected(selection, L"Plain message", "add to empty single selection"));
	CHECK(FAILED(IUIAutomationSelectionItemPattern_AddToSelection(tail_item)));
	CHECK(SUCCEEDED(IUIAutomationSelectionItemPattern_Select(tail_item)));
	CHECK(only_selected(selection, L"Tail message", "replacement selection"));
	CHECK(SendMessageW(window, COMMAND, CHECK_CELL_TEXT, 0));
	OK(SendMessageW(window, COMMAND, COLLAPSE, 0));
	CHECK(only_selected(selection, L"Tail message", "same row after preceding document folds"));
	CHECK(is_selected(tail_item));

	OK(SendMessageW(window, COMMAND, DISABLE, 0));
	HR(IUIAutomationElement_get_CurrentIsEnabled(tail, &flag));
	CHECK(!flag && FAILED(IUIAutomationSelectionItemPattern_RemoveFromSelection(tail_item)));
	OK(SendMessageW(window, COMMAND, ENABLE, 0));
	CHECK(SUCCEEDED(IUIAutomationSelectionItemPattern_RemoveFromSelection(tail_item)));
	CHECK(only_selected(selection, NULL, "remove selected row"));
	OK(SendMessageW(window, COMMAND, CUSTOM_PROVIDER, 0));
	CHECK(only_selected(selection, L"Custom row", "custom provider delegation"));
	IUIAutomationTreeWalker* walker = NULL;
	IUIAutomationElement* custom = find_named(client, view, L"Custom row");
	HR(IUIAutomation_get_RawViewWalker(client, &walker));
	REQUIRE(walker);
	expect_relative(client, walker, view, NavigateDirection_FirstChild, custom);
	expect_relative(client, walker, custom, NavigateDirection_LastChild, NULL);
	IUIAutomationTreeWalker_Release(walker);
	IUIAutomationElement_Release(custom);

	IUIAutomationSelectionItemPattern_Release(tail_item);
	IUIAutomationSelectionItemPattern_Release(first_item);
	IUIAutomationSelectionPattern_Release(selection);
	IUIAutomationElement_Release(tail);
	IUIAutomationElement_Release(first);
done:
	IUIAutomationElement_Release(view);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	printf("MessageList Win32 UIA: %d failures\n", failures);
	return failures ? 1 : 0;
}

int main(int argc, char** argv)
{
	static const char markdown[] = "Before table\n\n| Item |\n| --- |\n| Picked cell |\n\nAfter table\n";
	static const char two_tables[] = "| First header |\n| --- |\n| First value |\n\n"
		"| Later header |\n| --- |\n| Later value |\n";
	WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.MessageList.Selection"};
	xui_test_recorder_t proxy;
	xui_font font = NULL;
	xui_widget root;
	xui_message_node_t* rows;
	HWND window;
	char desktop_name[64], executable[MAX_PATH], command[MAX_PATH + 128];
	PROCESS_INFORMATION child;
	MSG message;
	DWORD started, result;
	int mode = SELECTION;

	setvbuf(stdout, NULL, _IONBF, 0);
	if (argc == 5 && !strcmp(argv[1], "--client"))
		return client_main((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10), atoi(argv[3]), argv[4]);
	if (argc == 2 && !strcmp(argv[1], "--descendants")) { mode = DESCENDANTS; row_count = LARGE_ROWS; }
	else if (argc == 2 && !strcmp(argv[1], "--dense-grid")) { mode = DENSE_GRID; row_count = DENSE_GRID_ROWS; }
	else if (argc == 2 && !strcmp(argv[1], "--row-events")) mode = ROW_EVENTS;
	else if (argc == 2 && !strcmp(argv[1], "--object-bounds")) mode = OBJECT_BOUNDS;
	else if (argc == 2 && !strcmp(argv[1], "--body-geometry")) mode = BODY_GEOMETRY;
	else if (argc == 2 && !strcmp(argv[1], "--body-text")) mode = BODY_TEXT;
#if XUI_ENABLE_SCROLL_VIEW
	else if (argc == 2 && !strcmp(argv[1], "--nested-scroll")) mode = NESTED_SCROLL;
	else if (argc == 2 && !strcmp(argv[1], "--document-grid")) mode = DOCUMENT_GRID;
#endif
	else REQUIRE(argc == 1);
	if (mode == BODY_GEOMETRY || mode == BODY_TEXT) {
		char dll[MAX_PATH];
		HMODULE module = NULL;
		if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		        (LPCWSTR)&xuiMessageListCreate, &module)) return 2;
		DWORD length = GetModuleFileNameA(module, dll, sizeof(dll));
		REQUIRE(length && length < sizeof(dll));
		printf("MessageList module: %s\n", dll);
	}
	rows = calloc((size_t)row_count, sizeof(*rows));
	REQUIRE(rows);
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	snprintf(desktop_name, sizeof(desktop_name), "XUI-MessageList-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	REQUIRE(desktop && SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	REQUIRE(RegisterClassW(&wc));
	window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, wc.lpszClassName, L"Message selection",
		WS_POPUP, 20, 20, WIDTH, HEIGHT, NULL, NULL, wc.hInstance, NULL);
	REQUIRE(window);
	for (int i = 0; i < row_count; i++)
		rows[i] = (xui_message_node_t){.iSize = sizeof(*rows), .iType = XUI_MESSAGE_NODE_OTHER,
			.sText = "message body"};
	rows[0].sSender = "Plain message";
	rows[0].sId = "plain";
	if (mode == BODY_GEOMETRY) rows[0].sText = "alpha\nbravo\ncharli\xc3\xa9";
	if (mode == BODY_TEXT) rows[0].sText = "alpha\nbravo\ncharli\xc3\xa9 \xf0\x9f\x98\x80";
	rows[1] = (xui_message_node_t){.iSize = sizeof(*rows), .iType = XUI_MESSAGE_NODE_AUXILIARY,
		.iFlags = XUI_MESSAGE_NODE_FLAG_COLLAPSIBLE, .sId = "document", .sTitle = "Embedded document"};
	rows[REVEAL_ROW].sSender = "Clipped row";
	rows[row_count - 1].sSender = "Tail message";
	if (mode == DOCUMENT_GRID || mode == DENSE_GRID) rows[row_count - 2] = (xui_message_node_t){.iSize = sizeof(*rows),
		.iType = XUI_MESSAGE_NODE_AUXILIARY, .sId = "second-document", .sTitle = "Second document"};
	xuiTestRecorderInit(&proxy);
	OK(xuiTestCreate(&proxy.hooks, NULL, &context));
	OK(proxy.hooks.fontLoadMemory(&proxy.hooks, &font, NULL, 0, TEST_FONT_SIZE, 0));
	OK(xuiSetDefaultFont(context, font));
	OK(xuiSetViewportSize(context, WIDTH, HEIGHT));
	OK(xuiWidgetCreate(context, &root));
	OK(xuiSetRootWidget(context, root));
	OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL));
	OK(xuiWidgetCreate(context, &clip_host));
	OK(xuiWidgetAddChild(root, clip_host));
	OK(xuiWidgetSetLayoutType(clip_host, XUI_LAYOUT_MANUAL));
	OK(xuiWidgetSetRect(clip_host, (xui_rect_t){0, CLIP_TOP, WIDTH, CLIP_HEIGHT}));
	OK(xuiMessageListCreate(context, &list, NULL));
	OK(xuiWidgetAddChild(clip_host, list));
	OK(xuiWidgetSetRect(list, (xui_rect_t){20, LIST_TOP - CLIP_TOP, 320, LIST_HEIGHT}));
	if (mode == ROW_EVENTS || mode == OBJECT_BOUNDS || mode == BODY_GEOMETRY || mode == BODY_TEXT) {
		OK(xuiWidgetSetRect(clip_host, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
		OK(xuiWidgetSetRect(list, (xui_rect_t){20, LIST_TOP, 320, LIST_HEIGHT}));
	}
#if XUI_ENABLE_SCROLL_VIEW
	if (mode == NESTED_SCROLL || mode == DOCUMENT_GRID) {
		outer = scroll_host(root, (xui_rect_t){0, 15, WIDTH, 82});
		inner = scroll_host(xuiScrollViewGetContentWidget(outer), (xui_rect_t){0, 144, 338, 130});
		OK(xuiWidgetRemoveFromParent(clip_host));
		OK(xuiWidgetAddChild(xuiScrollViewGetContentWidget(inner), clip_host));
		OK(xuiWidgetSetRect(clip_host, (xui_rect_t){0, 160, 320, LIST_HEIGHT}));
		OK(xuiWidgetSetRect(list, (xui_rect_t){0, 0, 320, LIST_HEIGHT}));
		if (mode == NESTED_SCROLL) {
			OK(xuiWidgetSetRect(clip_host, (xui_rect_t){150, 160, 320, LIST_HEIGHT}));
			OK(xuiScrollViewSetContentSize(inner, 520, 480));
		}
	}
#endif
	OK(xuiWidgetSetAccessibleName(list, "Message selection"));
	OK(xuiMessageListSetAutoScroll(list, 0));
	OK(xuiMessageListSetNodes(list, rows, row_count));
	free(rows);
	if (mode == OBJECT_BOUNDS || mode == NESTED_SCROLL) set_wide_image_document();
	else set_document("document", (mode == DOCUMENT_GRID || mode == DENSE_GRID) ? two_tables : markdown);
	if (mode == DOCUMENT_GRID || mode == DENSE_GRID)
		set_document("second-document", "| Second header |\n| --- |\n| Second value |\n");
	OK(xuiLayout(context));
	OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	REQUIRE(SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0,
		SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW));
	DWORD length = GetModuleFileNameA(NULL, executable, MAX_PATH);
	REQUIRE(length && length < MAX_PATH);
	snprintf(command, sizeof(command), "\"%s\" --client %llu %d %s", executable,
		(unsigned long long)(UINT_PTR)window, mode, desktop_name);
	STARTUPINFOA startup = {.cb = sizeof(startup), .lpDesktop = desktop_name};
	REQUIRE(CreateProcessA(executable, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
	CloseHandle(child.hThread);
	started = GetTickCount();
	while (WaitForSingleObject(child.hProcess, 0) == WAIT_TIMEOUT) {
		if (GetTickCount() - started >= 40000) {
			fprintf(stderr, "MessageList UIA client timed out\n");
			REQUIRE(TerminateProcess(child.hProcess, 2));
			REQUIRE(WaitForSingleObject(child.hProcess, 5000) == WAIT_OBJECT_0);
			break;
		}
		REQUIRE(MsgWaitForMultipleObjects(1, &child.hProcess, FALSE, 50, QS_ALLINPUT) != WAIT_FAILED);
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	REQUIRE(GetExitCodeProcess(child.hProcess, &result));
	CloseHandle(child.hProcess);
	xuiDestroy(context);
	proxy.hooks.fontDestroy(&proxy.hooks, font);
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	REQUIRE(SetThreadDesktop(original));
	REQUIRE(CloseDesktop(desktop));
	return (int)result;
}
