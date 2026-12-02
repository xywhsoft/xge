#include "xge.h"
#include "xui_test_proxy.h"

#include <windows.h>
#include <stdio.h>
#include <wchar.h>

enum { WIDTH = 480, HEIGHT = 320 };

typedef struct msgbox_fixture_t {
	HWND window;
	xui_context context;
	xui_widget invoker;
	xui_msgbox box;
	int results;
	int last_result;
	int reopen_on_result;
} msgbox_fixture_t;

static int checks, failures, ran;

#define CHECK(expr) do { ++checks; if (!(expr)) { ++failures; \
	fprintf(stderr, "MsgBox Win32 keyboard line %d: %s\n", __LINE__, #expr); } } while (0)
#define OK(expr) CHECK((expr) == XUI_OK)

static void pump(msgbox_fixture_t* f)
{
	OK(xuiProxyXgePumpInput(f->context));
	OK(xuiDispatchPendingEvents(f->context));
}

static void tap(msgbox_fixture_t* f, UINT vk, unsigned scan)
{
	SendMessageW(f->window, WM_KEYDOWN, vk, (LPARAM)((scan << 16) | 1u));
	SendMessageW(f->window, WM_KEYUP, vk, (LPARAM)((scan << 16) | 0xc0000001u));
	pump(f);
}

static void on_result(xui_msgbox box, int result, void* user)
{
	msgbox_fixture_t* f = user;
	CHECK(box == f->box && !xuiMsgBoxIsOpen(box) && xuiMsgBoxGetResult(box) == result);
	CHECK(xuiGetFocusWidget(f->context) == f->invoker);
	++f->results;
	f->last_result = result;
	if (f->reopen_on_result) {
		f->reopen_on_result = 0;
		OK(xuiMsgBoxShow(f->context, &f->box, NULL));
	}
}

static void unavailable_default(msgbox_fixture_t* f, int hide)
{
	xui_widget primary = xuiMsgBoxGetButtonWidget(f->box, 0);
	int results = f->results;
	int count = xuiMsgBoxGetResultCount(f->box);

	OK(xuiMsgBoxSetOpen(f->box, 1));
	CHECK(xuiGetFocusWidget(f->context) == primary);
	if (hide) OK(xuiWidgetSetVisible(primary, 0));
	else OK(xuiWidgetSetEnabled(primary, 0));
	CHECK(xuiGetFocusWidget(f->context) != primary);
	tap(f, VK_RETURN, 0x1cu);
	printf("%s default + Enter: open=%d callback delta=%d result=%d\n",
		hide ? "Hidden" : "Disabled", xuiMsgBoxIsOpen(f->box), f->results - results,
		xuiMsgBoxGetResult(f->box));
	CHECK(xuiMsgBoxIsOpen(f->box) && f->results == results && xuiMsgBoxGetResultCount(f->box) == count);
	if (xuiMsgBoxIsOpen(f->box)) {
		/* Tab must still reach the other button, without leaving the modal. */
		tap(f, VK_TAB, 0x0fu);
		CHECK(xuiGetFocusWidget(f->context) == xuiMsgBoxGetButtonWidget(f->box, 1));
		tap(f, VK_RETURN, 0x1cu);
		CHECK(!xuiMsgBoxIsOpen(f->box) && f->results == results + 1 &&
			xuiMsgBoxGetResultCount(f->box) == count + 1 && f->last_result == XUI_MSGBOX_RESULT_CANCEL);
	}
	if (hide) OK(xuiWidgetSetVisible(primary, 1));
	else OK(xuiWidgetSetEnabled(primary, 1));
	OK(xuiMsgBoxSetOpen(f->box, 0));
}

static void repeated_dismissal_after_reopen(msgbox_fixture_t* f, UINT vk, unsigned scan, int window_focus)
{
	xui_msgbox box = f->box;
	xui_widget window = xuiMsgBoxGetWindowWidget(box);
	xui_widget button = xuiMsgBoxGetButtonWidget(box, 0);
	xui_widget backdrop = xuiMsgBoxGetBackdropWidget(box);
	xui_widget focus = window_focus ? window : button;
	int results = f->results;
	int count = xuiMsgBoxGetResultCount(box);
	int expected = vk == VK_ESCAPE ? XUI_MSGBOX_RESULT_CANCEL : XUI_MSGBOX_RESULT_OK;

	OK(xuiMsgBoxShow(f->context, &f->box, NULL));
	if (window_focus) OK(xuiSetFocusWidget(f->context, window));
	CHECK(xuiGetFocusWidget(f->context) == focus);
	f->reopen_on_result = 1;
	SendMessageW(f->window, WM_KEYDOWN, vk, (LPARAM)((scan << 16) | 1u));
	pump(f);
	CHECK(f->box == box && xuiMsgBoxIsOpen(box) && f->reopen_on_result == 0);
	CHECK(f->results == results + 1 && xuiMsgBoxGetResultCount(box) == count + 1 &&
		f->last_result == expected && xuiMsgBoxGetResult(box) == XUI_MSGBOX_RESULT_CLOSE);
	CHECK(xuiGetFocusWidget(f->context) == button && xuiWidgetIsAttachedToContext(backdrop));
	if (window_focus) OK(xuiSetFocusWidget(f->context, window));

	SendMessageW(f->window, WM_KEYDOWN, vk, (LPARAM)((scan << 16) | 0x40000001u));
	pump(f);
	printf("Held %s after result callback reopens (%s focus): open=%d callback delta=%d result=%d\n",
		vk == VK_ESCAPE ? "Escape" : "Enter", window_focus ? "window" : "button",
		xuiMsgBoxIsOpen(box), f->results - results, xuiMsgBoxGetResult(box));
	CHECK(xuiMsgBoxIsOpen(box) && f->results == results + 1 &&
		xuiMsgBoxGetResultCount(box) == count + 1 && xuiMsgBoxGetResult(box) == XUI_MSGBOX_RESULT_CLOSE);
	CHECK(xuiGetFocusWidget(f->context) == focus && xuiWidgetIsAttachedToContext(backdrop));
	SendMessageW(f->window, WM_KEYUP, vk, (LPARAM)((scan << 16) | 0xc0000001u));
	pump(f);
	if (!xuiMsgBoxIsOpen(box)) return; /* Do not cascade from the premature dismissal. */
	CHECK(f->results == results + 1 && xuiGetFocusWidget(f->context) == focus);

	tap(f, vk, scan);
	CHECK(!xuiMsgBoxIsOpen(box) && f->results == results + 2 &&
		xuiMsgBoxGetResultCount(box) == count + 2 && f->last_result == expected);
	CHECK(xuiGetFocusWidget(f->context) == f->invoker && !xuiWidgetIsAttachedToContext(backdrop));
}

static int frame(void* user)
{
	(void)user;
	msgbox_fixture_t f = {0};
	xui_test_proxy_state_t proxy;
	xui_widget root = NULL;
	const xui_context_desc_t context_desc = {.iSize = sizeof(context_desc),
		.iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_msgbox_desc_t box_desc = {.iSize = sizeof(box_desc), .sTitle = "Confirm changes",
		.sMessage = "Apply changes?", .iType = XUI_MSGBOX_ICON_NONE, .iButtons = XUI_MSGBOX_BUTTON_OK_CANCEL,
		.bHasModal = 1, .bModal = 1};

	ran = 1;
	f.window = (HWND)xgePlatformNativeHandle();
	CHECK(f.window && IsWindow(f.window));
	if (failures) goto done;
	xuiTestProxyInit(&proxy);
	OK(xuiCreateEx(&context_desc, &f.context));
	OK(xuiSetProxy(f.context, &proxy.tProxy));
	OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT));
	OK(xuiWidgetCreate(f.context, &root));
	OK(xuiWidgetSetRect(root, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	OK(xuiSetRootWidget(f.context, root));
	OK(xuiWidgetCreate(f.context, &f.invoker));
	OK(xuiWidgetAddChild(root, f.invoker));
	OK(xuiWidgetSetFocusable(f.invoker, 1));
	OK(xuiWidgetSetTabStop(f.invoker, 1));
	OK(xuiSetFocusWidget(f.context, f.invoker));
	OK(xuiMsgBoxCreate(f.context, &f.box, &box_desc));
	OK(xuiMsgBoxSetResult(f.box, on_result, &f));
	if (failures) goto done;

	unavailable_default(&f, 0);
	unavailable_default(&f, 1);

	int results = f.results;
	OK(xuiMsgBoxSetOpen(f.box, 1));
	OK(xuiSetFocusWidget(f.context, xuiMsgBoxGetWindowWidget(f.box)));
	tap(&f, VK_RETURN, 0x1cu);
	CHECK(!xuiMsgBoxIsOpen(f.box) && f.results == results + 1 && f.last_result == XUI_MSGBOX_RESULT_OK);

	OK(xuiMsgBoxSetOpen(f.box, 1));
	tap(&f, VK_SPACE, 0x39u);
	CHECK(!xuiMsgBoxIsOpen(f.box) && f.results == results + 2 && f.last_result == XUI_MSGBOX_RESULT_OK);

	OK(xuiMsgBoxSetOpen(f.box, 1));
	tap(&f, VK_ESCAPE, 0x01u);
	CHECK(!xuiMsgBoxIsOpen(f.box) && f.results == results + 3 && f.last_result == XUI_MSGBOX_RESULT_CANCEL);

	repeated_dismissal_after_reopen(&f, VK_RETURN, 0x1cu, 0);
	repeated_dismissal_after_reopen(&f, VK_RETURN, 0x1cu, 1);
	repeated_dismissal_after_reopen(&f, VK_ESCAPE, 0x01u, 0);

done:
	if (f.box) xuiMsgBoxDestroy(f.box);
	if (f.context) xuiDestroy(f.context);
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	wchar_t name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-MsgBox-Audit-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	const xge_desc_t desc = {.sTitle = "MsgBox Win32 keyboard", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("MsgBox Win32 keyboard: %d checks, %d failures; frame=%d status=%d\n", checks, failures, ran, status);
	return status != XGE_OK || !ran ? 2 : failures != 0;
}
