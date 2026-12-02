#include "xge.h"
#include "xui.h"
#include "xui_test_proxy.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>

enum { WIDTH = 600, HEIGHT = 340, LAST = XUI_TIMELINE_SELECTION_CAPACITY - 1 };

#define OK(expr) ((expr) == XUI_OK)
#define REQUIRE(expr) do { if (!(expr)) { fprintf(stderr, "Timeline selection setup:%d: %s\n", __LINE__, #expr); goto cleanup; } } while (0)
#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "Timeline selection:%d: %s\n", __LINE__, #expr); ++failures; } } while (0)

static void on_selection(xui_widget widget, void* user)
{
	(void)widget;
	++*(int*)user;
}

static int pump(xui_context context)
{
	return OK(xuiProxyXgePumpInputRect(context, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(context));
}

static int shift_key(HWND window, xui_context context, UINT key, unsigned scan, int repeats)
{
	BYTE saved[256], state[256] = {0};
	const unsigned bits = 1u | (scan << 16);
	if (!GetKeyboardState(saved)) return 0;
	state[VK_SHIFT] = 0x80;
	if (!SetKeyboardState(state)) return 0;
	SendMessageW(window, WM_KEYDOWN, key, bits);
	for (int i = 0; i < repeats; ++i)
		SendMessageW(window, WM_KEYDOWN, key, bits | 0x40000000u);
	SendMessageW(window, WM_KEYUP, key, bits | 0xc0000000u);
	return SetKeyboardState(saved) && pump(context);
}

static int click_first_cell(HWND window, xui_context context, xui_widget timeline)
{
	const LPARAM point = MAKELPARAM(20 + 100 + 5, 20 + 24 + 10);
	SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, point);
	if (!pump(context)) return 0;
	SendMessageW(window, WM_LBUTTONUP, 0, point);
	return pump(context) && xuiGetFocusWidget(context) == timeline &&
		xuiTimeLineViewGetCurrentFrame(timeline) == 0 && xuiTimeLineViewGetSelectionCount(timeline) == 1 &&
		xuiTimeLineViewIsFrameSelected(timeline, 0, 0);
}

static int run(HWND window)
{
	const xui_timeline_view_desc_t desc = {.iSize=sizeof(desc), .iFrameCount=LAST + 1,
		.fLayerHeaderWidth=100, .fFrameWidth=10, .fRowHeight=20, .fRulerHeight=24};
	xui_test_proxy_state_t proxy;
	xui_context context = NULL;
	xui_widget root, timeline;
	int calls = 0, failures = 0, status = 2, before;
	float scroll;

	xuiTestProxyInit(&proxy);
	REQUIRE(OK(xuiCreate(&context)) && OK(xuiSetProxy(context, &proxy.tProxy)));
	REQUIRE(OK(xuiInputViewport(context, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(context, &root)) &&
		OK(xuiSetRootWidget(context, root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)));
	REQUIRE(OK(xuiTimeLineViewCreate(context, &timeline, &desc)) && OK(xuiWidgetAddChild(root, timeline)) &&
		OK(xuiWidgetSetRect(timeline, (xui_rect_t){20, 20, 320, 130})) &&
		OK(xuiTimeLineViewAddLayer(timeline, "First", NULL)) && OK(xuiTimeLineViewAddLayer(timeline, "Second", NULL)) &&
		OK(xuiLayout(context)) && click_first_cell(window, context, timeline));
	REQUIRE(OK(xuiTimeLineViewSetSelectionChange(timeline, on_selection, &calls)));
	before = xuiTimeLineViewGetSelectionChangeCount(timeline);
	REQUIRE(shift_key(window, context, VK_END, 0x14f, 0) && calls == 1 &&
		xuiTimeLineViewGetCurrentFrame(timeline) == LAST && xuiTimeLineViewGetSelectionCount(timeline) == LAST + 1 &&
		xuiTimeLineViewIsFrameSelected(timeline, 0, LAST) &&
		OK(xuiTimeLineViewGetOffset(timeline, &scroll, NULL)) && scroll > 0);
	calls = 0;
	REQUIRE(shift_key(window, context, VK_RIGHT, 0x14d, 3));
	printf("Shift+Right at end: selection=%d, callbacks=%d, change-count delta=%d\n",
		xuiTimeLineViewGetSelectionCount(timeline), calls, xuiTimeLineViewGetSelectionChangeCount(timeline) - before - 1);
	CHECK(xuiTimeLineViewGetCurrentFrame(timeline) == LAST && xuiTimeLineViewGetSelectionCount(timeline) == LAST + 1);
	CHECK(calls == 0 && xuiTimeLineViewGetSelectionChangeCount(timeline) == before + 1);
	calls = 0;
	REQUIRE(shift_key(window, context, VK_LEFT, 0x14b, 0));
	CHECK(calls == 1 && xuiTimeLineViewGetCurrentFrame(timeline) == LAST - 1 &&
		xuiTimeLineViewGetSelectionCount(timeline) == LAST && !xuiTimeLineViewIsFrameSelected(timeline, 0, LAST));

	REQUIRE(OK(xuiTimeLineViewSetOffset(timeline, 0, 0)) && click_first_cell(window, context, timeline) &&
		shift_key(window, context, VK_RIGHT, 0x14d, 0));
	REQUIRE(OK(xuiTimeLineViewSelectFrame(timeline, 0, 1, 0)) && OK(xuiTimeLineViewSelectFrame(timeline, 1, 1, 1)));
	calls = 0;
	REQUIRE(shift_key(window, context, VK_UP, 0x148, 1));
	printf("Shift+Up at first layer: same-size replacement and repeat callbacks=%d\n", calls);
	CHECK(calls == 1 && xuiTimeLineViewGetSelectionCount(timeline) == 2 &&
		xuiTimeLineViewIsFrameSelected(timeline, 0, 0) && xuiTimeLineViewIsFrameSelected(timeline, 0, 1) &&
		!xuiTimeLineViewIsFrameSelected(timeline, 1, 1));
	status = failures ? 1 : 0;
cleanup:
	if (context) xuiDestroy(context);
	return status;
}

static int frame(void* user)
{
	HWND window = xgePlatformNativeHandle();
	if (window && IsWindow(window)) *(int*)user = run(window);
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	const xge_desc_t desc = {.iWidth=WIDTH, .iHeight=HEIGHT, .iFlags=XGE_INIT_OFFSCREEN,
		.iRunMode=XGE_RUN_GAME_LOOP, .sTitle="TimelineView keyboard selection test"};
	char name[64];
	int result = 2;
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	snprintf(name, sizeof(name), "XUI-TimelineView-Selection-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private desktop unavailable (%lu)\n", GetLastError());
	} else if (xgeInit(&desc) == XGE_OK) {
		if (xgeRun(frame, &result) != XGE_OK) result = 2;
		xgeUnit();
		(void)SetThreadDesktop(original);
	}
	if (desktop) CloseDesktop(desktop);
	return result;
}
