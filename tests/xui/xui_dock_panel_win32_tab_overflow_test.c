#include "xge.h"
#include "xui_test_proxy.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <wchar.h>

enum { WIDTH = 640, HEIGHT = 420, TAB_COUNT = 9, TARGET = 6 };

typedef struct {
	HWND window;
	xui_context context;
	xui_widget dock;
	int pane, tabs[TAB_COUNT];
} fixture;

static int checks, failures, ran, setup_failed;
#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr) (++checks, (expr) ? 1 : (++failures, fprintf(stderr, "DockPanel overflow line %d: %s\n", __LINE__, #expr), 0))
#define REQUIRE(expr) do { if (!CHECK(expr)) { setup_failed = 1; goto cleanup; } } while (0)

static int pump(const fixture* f)
{
	return OK(xuiProxyXgePumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(f->context)) && OK(xuiLayout(f->context));
}

static POINT center(xui_widget widget, xui_rect_t rect)
{
	xui_rect_t world = xuiWidgetGetWorldRect(widget);
	return (POINT){world.fX + rect.fX + rect.fW / 2, world.fY + rect.fY + rect.fH / 2};
}

static int click(const fixture* f, POINT p)
{
	LPARAM where = MAKELPARAM(p.x, p.y);
	SendMessageW(f->window, WM_MOUSEMOVE, 0, where);
	SendMessageW(f->window, WM_LBUTTONDOWN, MK_LBUTTON, where);
	if (!pump(f)) return 0;
	SendMessageW(f->window, WM_LBUTTONUP, 0, where);
	return pump(f);
}

static int wheel(const fixture* f, xui_rect_t strip, int delta)
{
	POINT p = center(f->dock, strip);
	if (!ClientToScreen(f->window, &p)) return 0;
	SendMessageW(f->window, WM_MOUSEWHEEL, MAKEWPARAM(0, delta), MAKELPARAM(p.x, p.y));
	return pump(f);
}

static int pane_info(const fixture* f, xui_dock_pane_info_t* pane)
{
	return OK(xuiDockPanelGetPaneInfo(f->dock, f->pane, pane));
}

static int tab_info(const fixture* f, int index, xui_dock_window_info_t* window)
{
	return OK(xuiDockPanelGetWindowInfo(f->dock, f->tabs[index], window));
}

static int choose_tab(const fixture* f, int index)
{
	xui_dock_pane_info_t pane;
	xui_widget menu = xuiDockPanelGetOptionMenu(f->dock);
	const xui_menu_item_t* item;
	xui_rect_t row;
	if (!pane_info(f, &pane) || !menu || pane.tOptionRect.fW <= 0 ||
		!click(f, center(f->dock, pane.tOptionRect)) || !xuiMenuIsOpen(menu)) return 0;
	item = xuiMenuGetItem(menu, index);
	if (!item || item->iValue != XUI_DOCK_PANEL_MENU_WINDOW_BASE + f->tabs[index]) return 0;
	row = xuiMenuGetItemRect(menu, index);
	return row.fW > 0 && row.fH > 0 && click(f, center(menu, row)) && !xuiMenuIsOpen(menu) &&
		GetCapture() == NULL && xuiGetPointerCapture(f->context) == NULL;
}

static void check_revealed(const fixture* f, int index, const char* action)
{
	xui_dock_pane_info_t pane = {0};
	xui_dock_window_info_t tab = {0};
	xui_dock_hit_t hit = {.iSize = sizeof(hit)};
	if (!CHECK(pane_info(f, &pane) && tab_info(f, index, &tab))) return;
	printf("%s: active=%d, visible=[%d,%d), selected tab width=%d\n", action, pane.iActiveIndex,
		pane.iFirstVisibleTab, pane.iFirstVisibleTab + pane.iVisibleTabCount, tab.tTabRect.fW);
	CHECK(pane.iActiveWindow == f->tabs[index] && xuiWidgetGetVisible(tab.pHostWidget));
	CHECK(pane.iFirstVisibleTab <= index && index < pane.iFirstVisibleTab + pane.iVisibleTabCount);
	CHECK(tab.tTabRect.fW > 0 && tab.tTabRect.fH > 0 &&
		OK(xuiDockPanelHitTest(f->dock, tab.tTabRect.fX + 4, tab.tTabRect.fY + tab.tTabRect.fH / 2, &hit)) &&
		hit.iType == XUI_DOCK_PANEL_HIT_PANE_TAB && hit.iWindow == f->tabs[index]);
}

static int frame(void* user)
{
	(void)user;
	static const char* const titles[TAB_COUNT] = {"A", "B", "C", "D",
		"Wide document with a long title 4", "Wide document with a long title 5",
		"Wide document with a long title 6", "Wide document with a long title 7",
		"Wide document with a long title 8"};
	const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_test_proxy_state_t proxy;
	fixture f = {0};
	xui_widget root = NULL;
	xui_dock_pane_info_t initial, scrolled;
	xui_rect_t backward, forward;
	xui_dock_window_info_t target;

	ran = 1;
	f.window = (HWND)xgePlatformNativeHandle();
	REQUIRE(f.window && IsWindow(f.window));
	xuiTestProxyInit(&proxy);
	REQUIRE(OK(xuiCreateEx(&desc, &f.context)) && OK(xuiSetProxy(f.context, &proxy.tProxy)) &&
		OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(f.context, &root)) &&
		OK(xuiSetRootWidget(f.context, root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) &&
		OK(xuiDockPanelCreate(f.context, &f.dock, NULL)) && OK(xuiWidgetAddChild(root, f.dock)) &&
		OK(xuiWidgetSetRect(f.dock, (xui_rect_t){8, 8, 370, 360})));
	for (int i = 0; i < TAB_COUNT; ++i) {
		xui_widget client = NULL;
		REQUIRE(OK(xuiWidgetCreate(f.context, &client)) &&
			OK(xuiDockPanelAddWindow(f.dock, titles[i], client, &f.tabs[i])));
		if (i == 0) {
			REQUIRE(OK(xuiDockPanelDockWindow(f.dock, f.tabs[i], XUI_DOCK_PANEL_REGION_DOCUMENT,
				XUI_DOCK_PANEL_SIDE_FILL, 0.0f, &f.pane)));
		} else {
			REQUIRE(OK(xuiDockPanelDockWindowToPane(f.dock, f.tabs[i], f.pane)));
		}
		REQUIRE(xuiDockPanelGetPaneWindow(f.dock, f.pane, i) == f.tabs[i]);
	}
	REQUIRE(OK(xuiDockPanelSetPaneActiveWindow(f.dock, f.pane, f.tabs[0])) && pump(&f) &&
		pane_info(&f, &initial) && initial.bOverflow && initial.iFirstVisibleTab == 0 &&
		initial.iVisibleTabCount >= 3 && initial.iVisibleTabCount <= TARGET &&
		tab_info(&f, TARGET, &target) && target.tTabRect.fW == 0);

	REQUIRE(choose_tab(&f, TARGET));
	check_revealed(&f, TARGET, "native menu selects a wide hidden tab");
	REQUIRE(choose_tab(&f, 0));
	check_revealed(&f, 0, "native menu selects a hidden tab to the left");

	REQUIRE(OK(xuiDockPanelGetPaneTabScrollRects(f.dock, f.pane, &backward, &forward)) &&
		backward.fW == 0 && forward.fW > 0 && click(&f, center(f.dock, forward)) && pane_info(&f, &scrolled));
	CHECK(scrolled.iFirstVisibleTab == 1 && scrolled.iActiveWindow == f.tabs[0]);
	REQUIRE(wheel(&f, scrolled.tTabStripRect, WHEEL_DELTA) && pane_info(&f, &scrolled));
	CHECK(scrolled.iFirstVisibleTab == 0 && scrolled.iActiveWindow == f.tabs[0]);
	REQUIRE(wheel(&f, scrolled.tTabStripRect, -WHEEL_DELTA) && pane_info(&f, &scrolled));
	CHECK(scrolled.iFirstVisibleTab == 1 && scrolled.iActiveWindow == f.tabs[0]);
	REQUIRE(choose_tab(&f, 0));
	check_revealed(&f, 0, "native menu reselects the active tab after a manual scroll");

	REQUIRE(OK(xuiDockPanelSetTabScrollButtonsVisible(f.dock, 0)) && pump(&f) &&
		OK(xuiDockPanelGetPaneTabScrollRects(f.dock, f.pane, &backward, &forward)) &&
		backward.fW == 0 && forward.fW == 0 && choose_tab(&f, TARGET));
	check_revealed(&f, TARGET, "native menu selects a wide hidden tab with arrows disabled");
	REQUIRE(pane_info(&f, &scrolled));
	CHECK(scrolled.iFirstVisibleTab < TARGET);

	REQUIRE(OK(xuiDockPanelSetTabScrollButtonsVisible(f.dock, 1)) && pump(&f) &&
		choose_tab(&f, TAB_COUNT - 1));
	check_revealed(&f, TAB_COUNT - 1, "native menu selects the last tab");
	REQUIRE(pane_info(&f, &scrolled) &&
		OK(xuiDockPanelGetPaneTabScrollRects(f.dock, f.pane, &backward, &forward)));
	CHECK(scrolled.iFirstVisibleTab + scrolled.iVisibleTabCount == TAB_COUNT && backward.fW > 0 && forward.fW == 0);

	/* Select after queuing a resize, but before the old all-visible tab window is replaced. */
	REQUIRE(OK(xuiWidgetSetRect(f.dock, (xui_rect_t){8, 8, 1200, 360})) && pump(&f) &&
		pane_info(&f, &scrolled) && !scrolled.bOverflow && scrolled.iVisibleTabCount == TAB_COUNT);
	REQUIRE(OK(xuiWidgetSetRect(f.dock, (xui_rect_t){8, 8, 370, 360})) &&
		OK(xuiDockPanelSetPaneActiveWindow(f.dock, f.pane, f.tabs[TARGET])) && pump(&f));
	check_revealed(&f, TARGET, "selection uses the tab window after the pending resize");
cleanup:
	if (f.window && GetCapture() == f.window) ReleaseCapture();
	if (f.context) xuiDestroy(f.context);
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	wchar_t name[64], dll[MAX_PATH];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	swprintf(name, sizeof(name) / sizeof(name[0]), L"XUI-DockPanel-Overflow-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopW(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	if (GetModuleFileNameW(GetModuleHandleW(L"xge.dll"), dll, MAX_PATH)) printf("DLL: %ls\n", dll);
	const xge_desc_t desc = {.sTitle = "DockPanel Win32 tab overflow", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("DockPanel Win32 tab overflow: %d checks, %d failures; frame=%d status=%d\n",
		checks, failures, ran, status);
	return status != XGE_OK || !ran || setup_failed ? 2 : failures != 0;
}
