#include "xge.h"
#include "xui_document_ui.h"
#include "xui_test_recorder.h"

#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
#include <string.h>

enum { WIDE = 480, NARROW = 344, HEIGHT = 560, LEFT = 12, TOP = 16 };

static const char* const ids[] = {"upper", "lower"};
static const char* const bodies[] = {
	"Alpha one two three four five six seven eight nine ten eleven twelve thirteen fourteen "
	"fifteen sixteen seventeen eighteen nineteen twenty twentyone twentytwo twentythree.",
	"Omega red orange yellow green blue indigo violet black white gray silver gold copper bronze "
	"teal coral pink burgundy lavender ivory beige ochre sage navy azure cobalt lime crimson "
	"plum lilac amber salmon apricot olive aqua mint cyan magenta maroon ruby jade."
};
static const char middle[] = "intervening plain row";

typedef struct {
	HWND window;
	xui_context context;
	xui_widget root, list;
	xui_test_recorder_t proxy;
	xui_message_list_metrics_t metrics;
	int sizes, moves, capture_changes, activations;
	int size_ok, capture_at_size;
} fixture;

static int ran, failures, setup_failures;

#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr) do { if (!(expr)) { \
	fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); ++failures; \
} } while (0)
#define REQUIRE(expr) do { if (!(expr)) { \
	fprintf(stderr, "SETUP line %d: %s\n", __LINE__, #expr); ++setup_failures; goto done; \
} } while (0)

static LRESULT CALLBACK observe(HWND window, UINT message, WPARAM wparam, LPARAM lparam,
	UINT_PTR id, DWORD_PTR data)
{
	fixture* f = (fixture*)data;
	(void)id;
	if (message == WM_MOUSEMOVE) ++f->moves;
	if (message == WM_CAPTURECHANGED) ++f->capture_changes;
	LRESULT result = DefSubclassProc(window, message, wparam, lparam);
	if (message == WM_SIZE && wparam != SIZE_MINIMIZED) {
		RECT client;
		++f->sizes;
		f->capture_at_size = GetCapture() == window && xuiGetPointerCapture(f->context) == f->list;
		f->size_ok = GetClientRect(window, &client) &&
			client.right == LOWORD(lparam) && client.bottom == HIWORD(lparam) &&
			OK(xuiInputViewport(f->context, client.right, client.bottom)) &&
			OK(xuiWidgetSetRect(f->root, (xui_rect_t){0, 0, client.right, client.bottom})) &&
			OK(xuiWidgetSetRect(f->list, (xui_rect_t){LEFT, TOP,
				client.right - LEFT, client.bottom - TOP}));
	}
	return result;
}

static int resize_client(fixture* f, int width)
{
	RECT outer, before, after;
	int sizes = f->sizes;
	if (!GetWindowRect(f->window, &outer) || !GetClientRect(f->window, &before)) return 0;
	if (before.right == LEFT + width && before.bottom == TOP + HEIGHT) return f->size_ok;
	return SetWindowPos(f->window, NULL, 0, 0,
		outer.right - outer.left + LEFT + width - before.right,
		outer.bottom - outer.top + TOP + HEIGHT - before.bottom,
		SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) && GetClientRect(f->window, &after) &&
		after.right == LEFT + width && after.bottom == TOP + HEIGHT && f->sizes > sizes && f->size_ok;
}

static int pump(fixture* f)
{
	RECT client;
	return GetClientRect(f->window, &client) &&
		OK(xuiPumpInputRect(f->context, (xui_rect_t){0, 0, (float)client.right, (float)client.bottom})) &&
		OK(xuiDispatchPendingEvents(f->context));
}

static void mouse(fixture* f, UINT message, POINT point)
{
	SendMessageW(f->window, message, message == WM_LBUTTONUP ? 0 : MK_LBUTTON,
		MAKELPARAM(point.x, point.y));
}

static int copy_key(fixture* f)
{
	BYTE saved[256], state[256];
	if (!GetKeyboardState(saved)) return 0;
	memcpy(state, saved, sizeof(state));
	state[VK_CONTROL] = state[VK_LCONTROL] = 0x80;
	if (!SetKeyboardState(state)) return 0;
	SendMessageW(f->window, WM_KEYDOWN, 'C', 0x002e0001);
	SendMessageW(f->window, WM_KEYUP, 'C', 0xc02e0001);
	int ok = pump(f);
	return SetKeyboardState(saved) && ok;
}

static POINT body_point(fixture* f, int row, int x, int y)
{
	xui_rect_t world = xuiWidgetGetWorldRect(f->list);
	xui_rect_t content = xuiWidgetGetContentRect(f->list);
	xui_rect_t bubble = xuiMessageListGetBubbleRect(f->list, row);
	return (POINT){(LONG)(world.fX + content.fX + bubble.fX + f->metrics.fBubblePaddingX + x),
		(LONG)(world.fY + content.fY + bubble.fY + f->metrics.fBubblePaddingY + y)};
}

static int hit(fixture* f, int doc, POINT point, xui_doc_position_t* pos)
{
	int status = xuiMessageListHitNodeDocument(f->list, ids[doc], point.x, point.y, pos);
	if (OK(status) && pos->iKind == XUI_DOC_POSITION_TEXT && pos->iOffset > 0 && pos->iOffset < strlen(bodies[doc]))
		return 1;
	xui_rect_t world = xuiWidgetGetWorldRect(f->list);
	fprintf(stderr, "Hit %s at (%ld,%ld) in %dx%d: status=%d kind=%d offset=%llu scroll=%.0f\n",
		ids[doc], point.x, point.y, (int)world.fW, (int)world.fH, status, pos->iKind,
		(unsigned long long)pos->iOffset, xuiMessageListGetScroll(f->list));
	return 0;
}

static int same_position(const xui_doc_position_t* a, const xui_doc_position_t* b)
{
	return a->iSize == b->iSize && a->iDocumentId == b->iDocumentId && a->iRevision == b->iRevision &&
		a->iKind == b->iKind && a->iNodeId == b->iNodeId && a->iOffset == b->iOffset && a->iAffinity == b->iAffinity;
}

static int root_gap(const xui_doc_position_t* pos, const xui_doc_position_t* endpoint, uint64_t offset)
{
	return pos->iDocumentId == endpoint->iDocumentId && pos->iRevision == endpoint->iRevision &&
		pos->iKind == XUI_DOC_POSITION_GAP && pos->iNodeId == XUI_DOCUMENT_ROOT && pos->iOffset == offset;
}

static void gesture(fixture* f, int mixed, int reverse, HWND steal)
{
	const int rows[] = {0, 1 + mixed};
	const int from = reverse, to = 1 - from;
	const int old_width = reverse ? NARROW : WIDE, new_width = reverse ? WIDE : NARROW;
	xui_doc_position_t ends[2] = {{0}}, old_hit = {0}, move_hit = {0};
	xui_doc_range_t ranges[2] = {0};
	POINT press, move, release;
	char expected[512], selected[512] = {0};
	int size_events, move_events, capture_events, length, bytes;

	/* Establish both hit oracles before starting the native gesture. */
	REQUIRE(resize_client(f, NARROW) && OK(xuiUpdate(f->context, .016f)));
	float narrow_y = xuiMessageListGetBubbleRect(f->list, rows[1]).fY;
	release = body_point(f, rows[to], 43, reverse ? 56 : 8);
	move = release;
	if (mixed) move.x += 27;
	REQUIRE(resize_client(f, new_width) && OK(xuiUpdate(f->context, .016f)));
	REQUIRE(hit(f, to, release, &ends[to]));
	REQUIRE(resize_client(f, old_width) && OK(xuiUpdate(f->context, .016f)) && pump(f));
	REQUIRE((reverse || xuiMessageListGetBubbleRect(f->list, rows[1]).fY < narrow_y) &&
		hit(f, to, release, &old_hit) && hit(f, to, move, &move_hit) &&
		old_hit.iOffset != ends[to].iOffset && move_hit.iOffset != ends[to].iOffset);
	press = body_point(f, rows[from], 29, 8);
	REQUIRE(hit(f, from, press, &ends[from]) && ends[from].iDocumentId != ends[to].iDocumentId);
	REQUIRE(OK(xuiMessageListClearTextSelection(f->list)));

	mouse(f, WM_LBUTTONDOWN, press);
	REQUIRE(pump(f));
	CHECK(GetCapture() == f->window && xuiGetPointerCapture(f->context) == f->list);
	mouse(f, WM_MOUSEMOVE, move);
	REQUIRE(pump(f));
	CHECK(OK(xuiMessageListGetNodeDocumentSelection(f->list, ids[to], &ranges[to])) &&
		same_position(to ? &ranges[to].tCaret : &ranges[to].tAnchor, &move_hit));
	CHECK(OK(xuiMessageListGetNodeDocumentSelection(f->list, ids[from], &ranges[from])) &&
		same_position(from ? &ranges[from].tCaret : &ranges[from].tAnchor, &ends[from]));

	size_events = f->sizes;
	move_events = f->moves;
	capture_events = f->capture_changes;
	REQUIRE(resize_client(f, new_width) && f->sizes == size_events + 1);
	CHECK(f->capture_at_size && GetCapture() == f->window && xuiGetPointerCapture(f->context) == f->list);
	if (steal) {
		SetCapture(steal); /* Win32 delivers WM_CAPTURECHANGED to the XGE HWND. */
		REQUIRE(GetCapture() == steal && pump(f));
		CHECK(!xuiGetPointerCapture(f->context));
	}
	/* On normal release, nothing warms the resized layout before button-up. */
	mouse(f, WM_LBUTTONUP, release);
	CHECK(GetCapture() == steal && f->capture_changes == capture_events + 1 && f->moves == move_events);
	REQUIRE(pump(f));
	xui_size_t viewport = xuiGetViewportSize(f->context);
	CHECK(xuiGetPointerCapture(f->context) == NULL && xuiMessageListGetScroll(f->list) == 0 &&
		viewport.iW == LEFT + new_width && viewport.iH == TOP + HEIGHT &&
		xuiWidgetGetWorldRect(f->list).fW == new_width && f->activations == 0);
	for (int i = 0; i < 2; ++i) CHECK(OK(xuiMessageListGetNodeDocumentSelection(f->list, ids[i], &ranges[i])));
	printf("%s %s WM_SIZE %d->%d%s: anchor=%llu move=%llu old-up=%llu fresh-up=%llu actual=%llu\n",
		mixed ? "mixed" : "adjacent", reverse ? "reverse" : "forward", old_width, new_width, steal ? " (capture stolen)" : "",
		(unsigned long long)ends[from].iOffset, (unsigned long long)move_hit.iOffset,
		(unsigned long long)old_hit.iOffset, (unsigned long long)ends[to].iOffset,
		(unsigned long long)(to ? ranges[to].tCaret.iOffset : ranges[to].tAnchor.iOffset));
	if (steal) ends[to] = move_hit;
	CHECK(same_position(&ranges[0].tAnchor, &ends[0]) && same_position(&ranges[1].tCaret, &ends[1]) &&
		root_gap(&ranges[0].tCaret, &ends[0], 1) && root_gap(&ranges[1].tAnchor, &ends[1], 0));
	length = snprintf(expected, sizeof(expected), "%s\n\n%s%s%.*s", bodies[0] + ends[0].iOffset,
		mixed ? middle : "", mixed ? "\n" : "", (int)ends[1].iOffset, bodies[1]);
	REQUIRE(length > 0 && length < (int)sizeof(expected));
	bytes = xuiMessageListGetSelectedText(f->list, selected, sizeof(selected));
	CHECK(bytes == length + 1 && memcmp(selected, expected, (size_t)length + 1) == 0);
	REQUIRE(OK(xuiTestRecorderSetClipboardText(&f->proxy, "copy sentinel")) && copy_key(f));
	CHECK(strcmp(xuiTestRecorderGetClipboardText(&f->proxy), expected) == 0);
	printf("  expected %d selected bytes, returned %d including NUL; capture during WM_SIZE=%d\n",
		length, bytes, f->capture_at_size);
done:
	if (GetCapture() == f->window || (steal && GetCapture() == steal)) ReleaseCapture();
}

static void activate(xui_widget widget, xui_doc_node_id node, const char* resource, void* user)
{
	(void)widget;
	(void)node;
	(void)resource;
	++((fixture*)user)->activations;
}

static void run_case(HWND window, int mixed)
{
	fixture f = {.window = window, .metrics.iSize = sizeof(f.metrics)};
	xui_font font = NULL;
	xui_document docs[2] = {NULL, NULL};
	xui_message_node_t nodes[3] = {{0}};
	const xui_context_desc_t ctx = {.iSize = sizeof(ctx), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_doc_desc_t doc = {.iSize = sizeof(doc), .iProfile = XUI_DOCUMENT_MARKDOWN};
	const xui_message_list_desc_t list = {.iSize = sizeof(list), .arrNodes = nodes, .iNodeCount = 2 + mixed};
	HWND other = NULL;
	int subscribed = 0;
	for (int i = 0; i < list.iNodeCount; ++i)
		nodes[i] = (xui_message_node_t){.iSize = sizeof(nodes[i]), .iType = XUI_MESSAGE_NODE_OTHER, .sSender = "Agent"};
	nodes[0].sId = ids[0];
	nodes[1 + mixed].sId = ids[1];
	if (mixed) nodes[1].sText = middle;
	SetFocus(window);
	REQUIRE(GetFocus() == window);
	xuiTestRecorderInit(&f.proxy);
	REQUIRE(OK(xuiCreateEx(&ctx, &f.context)) && OK(xuiTestRecord(f.context, &f.proxy.hooks)) &&
		OK(f.proxy.hooks.fontLoadMemory(&f.proxy.hooks, &font, NULL, 0, 16, 0)) &&
		OK(xuiSetDefaultFont(f.context, font)) && OK(xuiWidgetCreate(f.context, &f.root)) &&
		OK(xuiSetRootWidget(f.context, f.root)) && OK(xuiWidgetSetLayoutType(f.root, XUI_LAYOUT_MANUAL)) &&
		OK(xuiMessageListCreate(f.context, &f.list, &list)) && OK(xuiWidgetAddChild(f.root, f.list)) &&
		OK(xuiMessageListSetAutoScroll(f.list, 0)) && OK(xuiMessageListGetMetrics(f.list, &f.metrics)));
	REQUIRE(SetWindowSubclass(window, observe, 1, (DWORD_PTR)&f));
	subscribed = 1;
	REQUIRE(resize_client(&f, WIDE + 1));
	for (int i = 0; i < 2; ++i) {
		char markdown[512];
		int length = snprintf(markdown, sizeof(markdown), "[%s](https://example.tests/xge/rich)\n", bodies[i]);
		REQUIRE(length > 0 && length < (int)sizeof(markdown) && OK(xuiDocumentCreate(&doc, &docs[i])) &&
			OK(xuiDocumentLoadMarkdown(docs[i], markdown, (size_t)length)) &&
			OK(xuiMessageListSetNodeDocument(f.list, ids[i], &(xui_message_document_desc_t){
				.iSize = sizeof(xui_message_document_desc_t), .pDocument = docs[i], .onActivate = activate, .pUser = &f})));
	}
	REQUIRE(OK(xuiMessageListSetScroll(f.list, 0)));
	if (mixed) {
		other = CreateWindowExW(0, L"STATIC", L"Capture peer", WS_POPUP, 0, 0, 1, 1,
			NULL, NULL, GetModuleHandleW(NULL), NULL);
		REQUIRE(other);
		gesture(&f, mixed, 0, other);
	}
	gesture(&f, mixed, 0, NULL);
	gesture(&f, mixed, 1, NULL);
done:
	if (subscribed) RemoveWindowSubclass(window, observe, 1);
	if (other) DestroyWindow(other);
	if (f.context) CHECK(OK(xuiDestroyChecked(f.context)));
	for (int i = 0; i < 2; ++i) if (docs[i]) xuiDocumentRelease(docs[i]);
	if (font) f.proxy.hooks.fontDestroy(&f.proxy.hooks, font);
}

static int frame(void* user)
{
	HWND window = (HWND)xgePlatformNativeHandle();
	(void)user;
	if (window && IsWindow(window)) {
		ran = 1;
		run_case(window, 0);
		run_case(window, 1);
	}
	xgeQuit();
	return XGE_OK;
}

static DWORD WINAPI run_desktop(void* data)
{
	if (!SetThreadDesktop((HDESK)data)) {
		fprintf(stderr, "Cannot attach to private Win32 desktop (%lu)\n", GetLastError());
		return 2;
	}
	const xge_desc_t desc = {.sTitle = "MessageList Win32 reflow", .iWidth = LEFT + WIDE, .iHeight = TOP + HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN | XGE_INIT_RESIZABLE, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	printf("MessageList Win32 reflow: %d failures, %d setup failures; frame=%d status=%d\n",
		failures, setup_failures, ran, status);
	return status != XGE_OK || !ran || setup_failures ? 2 : failures != 0;
}

int main(void)
{
	char name[64], dll[MAX_PATH];
	DWORD result = 2;
	HMODULE module = NULL;
	if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
	        (LPCWSTR)&xuiMessageListCreate, &module)) return 2;
	DWORD length = GetModuleFileNameA(module, dll, sizeof(dll));
	if (!length || length >= sizeof(dll)) return 2;
	printf("MessageList module: %s\n", dll);
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	snprintf(name, sizeof(name), "XUI-MessageList-Reflow-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(original)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	HANDLE thread = CreateThread(NULL, 0, run_desktop, desktop, 0, NULL);
	if (!thread || WaitForSingleObject(thread, 30000) != WAIT_OBJECT_0 || !GetExitCodeThread(thread, &result)) {
		fprintf(stderr, "Private Win32 desktop worker failed or timed out\n");
		return 2;
	}
	CloseHandle(thread);
	if (!CloseDesktop(desktop)) {
		DWORD error = GetLastError();
		if (error != ERROR_BUSY) {
			fprintf(stderr, "Closing the private Win32 desktop failed (%lu)\n", error);
			return 2;
		}
		/* Backend helper threads can retain the desktop until process exit. */
		puts("Private desktop cleanup deferred to process exit");
	}
	return (int)result;
}
