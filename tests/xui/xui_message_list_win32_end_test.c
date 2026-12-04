#include "xge.h"
#include "xui.h"
#include "xui_document_ui.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 420, HEIGHT = 280, ROWS = 4096, TAIL = ROWS - 1 };
static const char* font_path;
static int ran, setup_failures, failures;

typedef struct {
	int selects, last_selected, rendered, last_rendered;
} events_t;

#define OK(expr) ((expr) == XUI_OK)
#define REQUIRE(expr) do { if (!(expr)) { \
	++setup_failures; printf("SETUP line %d: %s\n", __LINE__, #expr); goto cleanup; \
} } while (0)
#define CHECK(expr) do { if (!(expr)) { \
	++failures; printf("FAIL line %d: %s\n", __LINE__, #expr); \
} } while (0)

static int at_end_pixel(float offset, float end)
{
	return fabsf(offset - end) <= 1.0f;
}

static int pump(xui_context context)
{
	return OK(xuiProxyXgePumpInputRect(context, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(context));
}

static int native_key(HWND window, xui_context context, WPARAM key, LPARAM data)
{
	SendMessageW(window, WM_KEYDOWN, key, data);
	SendMessageW(window, WM_KEYUP, key, data | 0xc0000000u);
	return pump(context);
}

static int end_key(HWND window, xui_context context)
{
	return native_key(window, context, VK_END, 0x014f0001);
}

static int page_key(HWND window, xui_context context, int down)
{
	return native_key(window, context, down ? VK_NEXT : VK_PRIOR, down ? 0x01510001 : 0x01490001);
}

static float end_offset(xui_widget list, xui_message_list_metrics_t metrics)
{
	const xui_rect_t row = xuiMessageListGetNodeRect(list, TAIL);
	return row.fY + row.fH + metrics.fPaddingY - xuiWidgetGetContentRect(list).fH;
}

static uint64_t row_id(xui_widget list, int index)
{
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	return index >= 0 && OK(xuiWidgetGetAccessibleNode(list, index + 1, &node)) ? node.iId : 0;
}

static void on_event(xui_widget list, const xui_message_list_event_t* event, void* user)
{
	(void)list;
	if (event->iEvent == XUI_MESSAGE_EVENT_SELECT) {
		events_t* events = user;
		++events->selects;
		events->last_selected = event->iIndex;
	}
}

static int on_render(xui_widget list, int index, const xui_message_node_t* node,
	xui_draw_context draw, xui_rect_t rect, int state, void* user)
{
	events_t* events = user;
	(void)list; (void)node; (void)draw; (void)rect; (void)state;
	++events->rendered;
	events->last_rendered = index;
	return 1;
}

typedef struct {
	xui_widget list;
	int calls, status;
} arrange_t;

static int replace_on_arrange(xui_widget widget, xui_rect_t rect, void* user)
{
	arrange_t* state = user;
	const xui_message_node_t replacement = {.iSize = sizeof(replacement),
		.iType = XUI_MESSAGE_NODE_OTHER, .sText = "Replacement"};
	(void)widget; (void)rect;
	if (++state->calls != 1) return XUI_OK;
	state->status = xuiMessageListSetNodes(state->list, &replacement, 1);
	return state->status;
}

static int make_scroll_host(xui_widget parent, xui_rect_t rect, xui_widget* host)
{
	return OK(xuiScrollViewCreate(xuiWidgetGetContext(parent), host, NULL)) &&
		OK(xuiWidgetAddChild(parent, *host)) && OK(xuiWidgetSetRect(*host, rect)) &&
		OK(xuiScrollViewSetContentSize(*host, 380, 320));
}

static void nested_mixed_keys(HWND window, xui_context context, xui_widget root)
{
	const xui_message_node_t rows[] = {
		{.iSize = sizeof(rows[0]), .iType = XUI_MESSAGE_NODE_OTHER, .sId = "rich"},
		{.iSize = sizeof(rows[0]), .iType = XUI_MESSAGE_NODE_OTHER, .sId = "plain", .sText = "Plain body"},
	};
	const xui_doc_desc_t doc_desc = {.iSize = sizeof(doc_desc), .iProfile = XUI_DOCUMENT_MARKDOWN};
	const xui_accessible_selection_t range = {.iSize = sizeof(range), .iAnchor = 0, .iCaret = 8};
	xui_document document = NULL;
	xui_widget outer = NULL, inner = NULL, list = NULL;
	xui_accessible_node_t nodes[2] = {{.iSize = sizeof(nodes[0])}, {.iSize = sizeof(nodes[0])}};
	int ordinals[2], found = 0;
	events_t events = {0};
	arrange_t arrange = {0};
	float start_inner_x, start_inner_y, start_outer_x, start_outer_y, inner_x, inner_y, outer_x, outer_y;
	char selected[32];
	REQUIRE(make_scroll_host(root, (xui_rect_t){20, 20, 300, 96}, &outer) &&
		make_scroll_host(xuiScrollViewGetContentWidget(outer), (xui_rect_t){0, 100, 270, 116}, &inner) &&
		OK(xuiMessageListCreate(context, &list, NULL)) &&
		OK(xuiWidgetAddChild(xuiScrollViewGetContentWidget(inner), list)) &&
		OK(xuiWidgetSetRect(list, (xui_rect_t){10, 100, 238, 180})) &&
		OK(xuiMessageListSetNodes(list, rows, 2)) && OK(xuiDocumentCreate(&doc_desc, &document)) &&
		OK(xuiDocumentLoadMarkdown(document, "Document body\n", 14)) &&
		OK(xuiMessageListSetNodeDocument(list, "rich", &(xui_message_document_desc_t){
			.iSize = sizeof(xui_message_document_desc_t), .pDocument = document})) &&
		OK(xuiMessageListSetEvent(list, on_event, &events)) && OK(xuiLayout(context)) && pump(context));
	for (int i = 1, count = xuiWidgetGetAccessibleNodeCountChecked(list); i < count; ++i) {
		xui_accessible_node_t node = {.iSize = sizeof(node)};
		REQUIRE(OK(xuiWidgetGetAccessibleNode(list, i, &node)));
		if (node.iRole != XUI_ACCESSIBLE_ROLE_LIST_ITEM || node.iParentId != 1) continue;
		REQUIRE(found < 2);
		ordinals[found] = i;
		nodes[found++] = node;
	}
	REQUIRE(found == 2 && nodes[0].iId && nodes[1].iId &&
		OK(xuiWidgetPerformAccessibleAction(list, nodes[0].iId, XUI_ACCESSIBLE_ACTION_SET_SELECTION, &range)) &&
		xuiMessageListGetSelectedText(list, selected, sizeof(selected)) == 9 && !strcmp(selected, "Document"));
	for (int key = 0; key < 3; ++key) {
		const int down = key != 0;
		const WPARAM vk = key == 2 ? VK_END : down ? VK_DOWN : VK_UP;
		const LPARAM scan = key == 2 ? 0x014f0001 : down ? 0x01500001 : 0x01480001;
		const int start = 1 - down, target = down;
		const int direction = down ? 1 : -1;
		const xui_rect_t row = xuiMessageListGetNodeRect(list, target);
		xui_accessible_node_t before = {.iSize = sizeof(before)}, after = {.iSize = sizeof(after)};
		REQUIRE(OK(xuiScrollViewSetOffset(inner, 7, down ? 0 : 320)) &&
			OK(xuiScrollViewSetOffset(outer, 5, down ? 0 : 320)) &&
			OK(xuiWidgetPerformAccessibleAction(list, nodes[start].iId, XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW, NULL)) &&
			OK(xuiScrollViewGetOffset(inner, &inner_x, &inner_y)) &&
			OK(xuiScrollViewSetOffset(inner, 46, inner_y)) &&
			(!down || OK(xuiScrollViewSetOffset(outer, 5, 114))) &&
			OK(xuiMessageListSetSelected(list, start)) && OK(xuiSetFocusWidget(context, list)) && pump(context) &&
			OK(xuiScrollViewGetOffset(inner, &start_inner_x, &start_inner_y)) &&
			OK(xuiScrollViewGetOffset(outer, &start_outer_x, &start_outer_y)) &&
			OK(xuiWidgetGetAccessibleNode(list, ordinals[target], &before)) && before.tBounds.fH < row.fH);
		const int selects = events.selects;
		REQUIRE(native_key(window, context, vk, scan) &&
			OK(xuiWidgetGetAccessibleNode(list, ordinals[target], &after)) &&
			OK(xuiScrollViewGetOffset(inner, &inner_x, &inner_y)) && OK(xuiScrollViewGetOffset(outer, &outer_x, &outer_y)));
		printf("nested mixed %s: visible %d -> %d/%d px, inner %.0f -> %.0f, outer %.0f -> %.0f\n",
			key == 2 ? "End to plain" : down ? "Down to plain" : "Up to document", before.tBounds.fH, after.tBounds.fH, (int)row.fH,
			start_inner_y, inner_y, start_outer_y, outer_y);
		CHECK(after.tBounds.fH == row.fH && !(after.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN));
		CHECK((outer_y - start_outer_y) * direction > 0 && (down ? inner_y > start_inner_y : inner_y == start_inner_y));
		CHECK(inner_x == start_inner_x && outer_x == start_outer_x);
		if (down) CHECK(after.tBounds.fW > 0 && after.tBounds.fW < row.fW);
		CHECK(after.iId == nodes[target].iId && (after.iState & XUI_ACCESSIBLE_STATE_SELECTED) &&
			xuiMessageListGetSelected(list) == target && xuiGetFocusWidget(context) == list &&
			events.selects == selects + 1 && events.last_selected == target);
		CHECK(xuiMessageListGetSelectedText(list, selected, sizeof(selected)) == 9 && !strcmp(selected, "Document"));
		REQUIRE(native_key(window, context, vk, scan));
		float repeat_x, repeat_y;
		CHECK(OK(xuiScrollViewGetOffset(inner, &repeat_x, &repeat_y)) && repeat_x == inner_x && repeat_y == inner_y);
		CHECK(OK(xuiScrollViewGetOffset(outer, &repeat_x, &repeat_y)) && repeat_x == outer_x && repeat_y == outer_y &&
			events.selects == selects + 1);
	}
	REQUIRE(OK(xuiScrollViewSetOffset(inner, 0, 0)) && OK(xuiScrollViewSetOffset(outer, 0, 0)) &&
		OK(xuiWidgetPerformAccessibleAction(list, nodes[0].iId, XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW, NULL)) &&
		OK(xuiScrollViewSetOffset(outer, 0, 114)) &&
		OK(xuiMessageListSetSelected(list, 0)) && OK(xuiScrollViewGetOffset(outer, &start_outer_x, &start_outer_y)));
	const int selects = events.selects;
	arrange.list = list;
	REQUIRE(OK(xuiWidgetSetLayoutCompleteCallback(list, replace_on_arrange, &arrange)));
	/* Inject and dispatch before a separate layout pass can run the callback. */
	REQUIRE(native_key(window, context, VK_DOWN, 0x01500001));
	REQUIRE(OK(xuiScrollViewGetOffset(outer, &outer_x, &outer_y)));
	printf("nested layout reentry: callback=%d status=%d, selected=%d, select events=%d, outer %.0f -> %.0f\n",
		arrange.calls, arrange.status, xuiMessageListGetSelected(list), events.selects - selects, start_outer_y, outer_y);
	CHECK(arrange.calls > 0 && OK(arrange.status) && xuiMessageListGetNodeCount(list) == 1);
	CHECK(xuiMessageListGetSelected(list) == -1 && events.selects == selects && outer_y == start_outer_y);
cleanup:
	if (list) (void)xuiWidgetSetLayoutCompleteCallback(list, NULL, NULL);
	if (outer) (void)xuiWidgetDestroy(outer);
	if (document) xuiDocumentRelease(document);
}

static int frame(void* user)
{
	(void)user;
	HWND window = (HWND)xgePlatformNativeHandle();
	xui_context context = NULL;
	xui_widget root = NULL, host = NULL, list = NULL;
	xui_font font = NULL;
	xui_surface target = NULL;
	xui_proxy_t proxy = xuiProxyXge();
	xui_message_node_t* rows = calloc(ROWS, sizeof(*rows));
	xui_message_list_metrics_t metrics = {.iSize = sizeof(metrics)};
	const xui_message_list_desc_t desc = {.iSize = sizeof(desc), .bAutoScroll = 1};
	const xui_surface_desc_t surface = {XUI_SURFACE_KIND_TEXTURE, XUI_SURFACE_FORMAT_RGBA8,
		WIDTH, HEIGHT, XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	const xui_rect_i_t full = {0, 0, WIDTH, HEIGHT};
	const POINT view_point = {100, 105};
	POINT wheel_point = view_point;
	events_t events = {0};
	uint64_t tail_id, reading_id;
	float expected, before, reading;
	int reading_index = -1, reading_y = view_point.y;
	RECT client;
	REQUIRE(window && IsWindow(window) && rows);
	ShowWindow(window, SW_HIDE);
	REQUIRE(!IsWindowVisible(window) && GetClientRect(window, &client) &&
		client.right == WIDTH && client.bottom == HEIGHT);
	for (int i = 0; i < ROWS; ++i) {
		rows[i] = (xui_message_node_t){.iSize = sizeof(*rows), .iType = XUI_MESSAGE_NODE_OTHER,
			.sText = "message body"};
	}
	rows[TAIL].sId = "stream";
	REQUIRE(OK(xuiCreate(&context)) && OK(xuiSetProxy(context, &proxy)) &&
		OK(proxy.fontLoadFile(&proxy, &font, font_path, 16, XUI_FONT_FORMAT_TTF)) &&
		OK(xuiSetDefaultFont(context, font)) && OK(xuiSetViewportSize(context, WIDTH, HEIGHT)) &&
		OK(xuiWidgetCreate(context, &root)) && OK(xuiSetRootWidget(context, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) && OK(xuiWidgetCreate(context, &host)) &&
		OK(xuiWidgetSetLayoutType(host, XUI_LAYOUT_MANUAL)) && OK(xuiWidgetAddChild(root, host)) &&
		OK(xuiWidgetSetRect(host, (xui_rect_t){0, 0, WIDTH, HEIGHT})) && OK(xuiMessageListCreate(context, &list, &desc)) &&
		OK(xuiWidgetAddChild(host, list)) && OK(xuiWidgetSetRect(list, (xui_rect_t){28, 32, 350, 164})) &&
		OK(xuiMessageListSetNodes(list, rows, ROWS)) && OK(xuiMessageListGetMetrics(list, &metrics)) &&
		OK(xuiMessageListSetEvent(list, on_event, &events)) && OK(xuiLayout(context)) &&
		OK(xuiSetFocusWidget(context, list)) && OK(xuiMessageListSetScroll(list, 0)) && pump(context));
	tail_id = row_id(list, TAIL);
	expected = end_offset(list, metrics);
	REQUIRE(tail_id && expected > 10000 && metrics.fPaddingY > 0.5f &&
		xuiMessageListGetNodeRect(list, TAIL).fH < xuiWidgetGetContentRect(list).fH);
	ran = 1;
	REQUIRE(end_key(window, context));
	before = xuiMessageListGetScroll(list);
	printf("short End: scroll=%.3f end=%.3f selected=%d\n", before, expected, xuiMessageListGetSelected(list));
	CHECK(at_end_pixel(before, expected));
	CHECK(xuiMessageListGetSelected(list) == TAIL && events.selects == 1);
	REQUIRE(OK(xuiMessageListAppendNodeText(list, "stream", "\nsecond line\nthird line")));
	expected = end_offset(list, metrics);
	float appended = xuiMessageListGetScroll(list);
	printf("short append: scroll=%.3f end=%.3f\n", appended, expected);
	CHECK(appended > before && at_end_pixel(appended, expected));

	/* Start the reading check at the end on both DLLs, even if the key failed. */
	REQUIRE(OK(xuiMessageListScrollToEnd(list)) && ClientToScreen(window, &wheel_point));
	CHECK(xuiMessageListGetScroll(list) == appended);
	SendMessageW(window, WM_MOUSEWHEEL, MAKEWPARAM(0, 5 * WHEEL_DELTA), MAKELPARAM(wheel_point.x, wheel_point.y));
	REQUIRE(pump(context));
	reading = xuiMessageListGetScroll(list);
	for (; reading_y < view_point.y + 20; ++reading_y) {
		reading_index = xuiMessageListGetNodeAt(list, view_point.x, reading_y);
		if (reading_index >= 0) break;
	}
	reading_id = row_id(list, reading_index);
	REQUIRE(reading > 0 && reading < expected - 0.5f && reading_id && reading_index < TAIL);
	REQUIRE(OK(xuiMessageListAppendNodeText(list, "stream",
		"\n04\n05\n06\n07\n08\n09\n10\n11\n12\n13\n14\n15\n16\n17\n18\n19\n20\n21\n22\n23\n24\n25\n26\n27\n28\n29\n30")));
	printf("wheel/reading append: scroll=%.3f before=%.3f row=%d\n", xuiMessageListGetScroll(list), reading, reading_index);
	CHECK(xuiMessageListGetScroll(list) == reading &&
		xuiMessageListGetNodeAt(list, view_point.x, reading_y) == reading_index && row_id(list, reading_index) == reading_id);
	expected = end_offset(list, metrics);
	REQUIRE(xuiMessageListGetNodeRect(list, TAIL).fH > xuiWidgetGetContentRect(list).fH && end_key(window, context));
	before = xuiMessageListGetScroll(list);
	printf("oversized End: scroll=%.3f end=%.3f selected=%d\n", before, expected, xuiMessageListGetSelected(list));
	CHECK(at_end_pixel(before, expected) && xuiMessageListGetSelected(list) == TAIL && events.selects == 1);
	REQUIRE(OK(xuiMessageListAppendNodeText(list, "stream", "\nthe last streamed line")));
	expected = end_offset(list, metrics);
	appended = xuiMessageListGetScroll(list);
	printf("oversized append: scroll=%.3f end=%.3f\n", appended, expected);
	CHECK(appended > before && at_end_pixel(appended, expected));
	CHECK(row_id(list, TAIL) == tail_id && row_id(list, reading_index) == reading_id && events.selects == 1);
	REQUIRE(OK(proxy.surfaceCreate(&proxy, &target, &surface)) &&
		OK(xuiMessageListSetNodeRenderer(list, on_render, &events)) && OK(xuiRender(context, target, &full, 1)));
	CHECK(events.rendered > 0 && events.rendered <= 8 && events.last_rendered == TAIL);
	printf("virtual paint: %d row callbacks of %d, last=%d; stable IDs=%llu/%llu\n", events.rendered,
		ROWS, events.last_rendered, (unsigned long long)reading_id, (unsigned long long)tail_id);
	REQUIRE(OK(xuiMessageListScrollToEnd(list)));
	CHECK(xuiMessageListGetScroll(list) == appended);

	const int page_start = 5;
	const xui_rect_t page_row = xuiMessageListGetNodeRect(list, page_start);
	const float pitch = xuiMessageListGetNodeRect(list, page_start + 1).fY - page_row.fY;
	const xui_rect_t content = xuiWidgetGetContentRect(list);
	const int clip_height = (int)floorf(pitch * 0.875f);
	REQUIRE(clip_height > 0 && content.fH > pitch * 2 &&
		OK(xuiWidgetSetOverflow(host, XUI_OVERFLOW_CLIP)) &&
		OK(xuiWidgetSetRect(host, (xui_rect_t){0, 0, WIDTH,
			xuiWidgetGetWorldRect(list).fY + content.fY + clip_height})) &&
		OK(xuiLayout(context)));
	for (int down = 0; down <= 1; ++down) {
		const int target_row = page_start + (down ? 1 : -1);
		xui_accessible_node_t node = {.iSize = sizeof(node)};
		REQUIRE(OK(xuiMessageListSetSelected(list, page_start)) &&
			OK(xuiMessageListSetScroll(list, page_row.fY)) && page_key(window, context, down));
		int selected = xuiMessageListGetSelected(list);
		printf("clipped native Page%s: height %d of %d, row %d -> %d (expected %d)\n",
			down ? "Down" : "Up", clip_height, content.fH, page_start, selected, target_row);
		CHECK(selected == target_row && xuiGetFocusWidget(context) == list);
		CHECK(OK(xuiWidgetGetAccessibleNode(list, target_row + 1, &node)) &&
			(node.iState & XUI_ACCESSIBLE_STATE_SELECTED) && !(node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN));
	}
	nested_mixed_keys(window, context, root);
cleanup:
	if (target) proxy.surfaceDestroy(&proxy, target);
	if (context && !OK(xuiDestroyChecked(context))) ++setup_failures;
	if (font) proxy.fontDestroy(&proxy, font);
	free(rows);
	xgeQuit();
	return XGE_OK;
}

int main(int argc, char** argv)
{
	if (argc != 2) return 2;
	font_path = argv[1];
	char name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	snprintf(name, sizeof(name), "XUI-MessageList-End-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	const xge_desc_t desc = {.iWidth = WIDTH, .iHeight = HEIGHT, .iFlags = XGE_INIT_OFFSCREEN,
		.iRunMode = XGE_RUN_GAME_LOOP, .sTitle = "MessageList End and append test"};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("MessageList Win32 End: %d failures, %d setup failures; frame=%d status=%d\n",
		failures, setup_failures, ran, status);
	return status != XGE_OK || !ran || setup_failures ? 2 : failures != 0;
}
