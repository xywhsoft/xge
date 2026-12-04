#include "xge.h"
#include "xui.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

enum { WIDTH = 420, HEIGHT = 280, ROWS = 4096, TAIL = ROWS - 1 };
static const char* font_path;
static int ran, setup_failures, failures;

typedef struct {
	int selects, rendered, last_rendered;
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

static int end_key(HWND window, xui_context context)
{
	const LPARAM data = 0x014f0001;
	SendMessageW(window, WM_KEYDOWN, VK_END, data);
	SendMessageW(window, WM_KEYUP, VK_END, data | 0xc0000000u);
	return pump(context);
}

static int page_key(HWND window, xui_context context, int down)
{
	const WPARAM key = down ? VK_NEXT : VK_PRIOR;
	const LPARAM data = down ? 0x01510001 : 0x01490001;
	SendMessageW(window, WM_KEYDOWN, key, data);
	SendMessageW(window, WM_KEYUP, key, data | 0xc0000000u);
	return pump(context);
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
	if (event->iEvent == XUI_MESSAGE_EVENT_SELECT) ++((events_t*)user)->selects;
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
