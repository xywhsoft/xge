#include "xui.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>

enum { WIDE = 460, NARROW = 350, HEIGHT = 240 };

typedef struct menu_fixture_t {
	xui_test_proxy_state_t proxy;
	xui_context context;
	xui_widget owner, parent, child, selected;
	int calls, index, value;
} menu_fixture_t;

#define CHECK(expr) do { if (!(expr)) { \
	fprintf(stderr, "line %d: %s\n", __LINE__, #expr); return 0; \
} } while (0)
#define OK(expr) CHECK((expr) == XUI_OK)

static void select_item(xui_widget menu, int index, int value, void* user)
{
	menu_fixture_t* f = user;
	f->selected = menu;
	f->index = index;
	f->value = value;
	++f->calls;
}

static int setup(menu_fixture_t* f, int width)
{
	const xui_menu_item_t child[] = {
		{.sText = "First", .iState = XUI_MENU_ITEM_ENABLED, .iValue = 11},
		{.sText = "Disabled"},
		{.iType = XUI_MENU_ITEM_SEPARATOR},
		{.sText = "Last", .iState = XUI_MENU_ITEM_ENABLED, .iValue = 42},
	};
	xuiTestProxyInit(&f->proxy);
	OK(xuiCreate(&f->context));
	OK(xuiSetProxy(f->context, &f->proxy.tProxy));
	OK(xuiInputViewport(f->context, width, HEIGHT));
	OK(xuiWidgetCreate(f->context, &f->owner));
	OK(xuiWidgetSetRect(f->owner, (xui_rect_t){0, 0, width, HEIGHT}));
	OK(xuiWidgetSetFocusable(f->owner, 1));
	OK(xuiSetRootWidget(f->context, f->owner));
	OK(xuiMenuCreate(f->context, &f->parent, NULL));
	OK(xuiMenuCreate(f->context, &f->child, NULL));
	const xui_menu_item_t parent[] = {
		{.sText = "Command", .iState = XUI_MENU_ITEM_ENABLED},
		{.sText = "More", .iType = XUI_MENU_ITEM_SUBMENU,
		 .iState = XUI_MENU_ITEM_ENABLED, .pSubmenu = f->child},
	};
	OK(xuiMenuSetItems(f->parent, parent, 2));
	OK(xuiMenuSetItems(f->child, child, 4));
	OK(xuiMenuSetSelect(f->parent, select_item, f));
	OK(xuiLayout(f->context));
	OK(xuiSetFocusWidget(f->context, f->owner));
	OK(xuiMenuOpenAt(f->parent, f->owner, 185, 48));
	CHECK(xuiGetFocusWidget(f->context) == f->parent && xuiMenuGetHoverIndex(f->parent) == 0);
	return 1;
}

static int key(menu_fixture_t* f, int code)
{
	OK(xuiInputKeyDown(f->context, code, 0));
	OK(xuiInputKeyUp(f->context, code, 0));
	OK(xuiDispatchPendingEvents(f->context));
	return 1;
}

static int check_placement(menu_fixture_t* f, int width)
{
	xui_rect_t world = xuiWidgetGetWorldRect(f->parent);
	xui_rect_t row = xuiMenuGetItemRect(f->parent, 1);
	xui_rect_t popup = xuiPopupGetPopupRect(xuiMenuGetPopupWidget(f->child));
	float left = world.fX + row.fX;
	float right = left + row.fW;
	float top = world.fY + row.fY;
	float child_right = popup.fX + popup.fW;
	int open_left = width == NARROW;

	printf("  viewport %d, parent row x=[%.0f, %.0f] y=%.0f, child x=[%.0f, %.0f] y=%.0f\n",
		width, left, right, top, (double)popup.fX, child_right, (double)popup.fY);
	CHECK(xuiMenuIsOpen(f->parent) && xuiMenuIsOpen(f->child));
	CHECK(xuiGetFocusWidget(f->context) == f->child && xuiMenuGetHoverIndex(f->child) == 0);
	CHECK(popup.fW > 0 && popup.fX >= 0 && child_right <= width && popup.fY == top);
	if (open_left) {
		CHECK(left >= popup.fW && right + popup.fW > width);
		CHECK(child_right >= left - 1 && child_right <= left + 1);
	} else {
		CHECK(right + popup.fW <= width);
		CHECK(popup.fX >= right - 1 && popup.fX <= right + 1);
	}
	return 1;
}

static int run_case(menu_fixture_t* f, int width, int resize)
{
	CHECK(setup(f, width));
	CHECK(key(f, XUI_KEY_DOWN) && xuiMenuGetHoverIndex(f->parent) == 1);
	CHECK(key(f, XUI_KEY_RIGHT));
	OK(xuiLayout(f->context));
	CHECK(check_placement(f, width));
	if (resize) {
		OK(xuiInputViewport(f->context, NARROW, HEIGHT));
		OK(xuiLayout(f->context));
		CHECK(check_placement(f, NARROW));
		OK(xuiInputViewport(f->context, WIDE, HEIGHT));
		OK(xuiLayout(f->context));
		CHECK(check_placement(f, WIDE));
	}
	CHECK(key(f, XUI_KEY_LEFT));
	CHECK(!xuiMenuIsOpen(f->child) && xuiMenuGetHoverIndex(f->parent) == 1 &&
		xuiGetFocusWidget(f->context) == f->parent);
	CHECK(key(f, XUI_KEY_RIGHT));
	CHECK(key(f, XUI_KEY_DOWN) && xuiMenuGetHoverIndex(f->child) == 3);
	CHECK(key(f, XUI_KEY_ENTER));
	CHECK(f->calls == 1 && f->selected == f->child && f->index == 3 && f->value == 42);
	CHECK(!xuiMenuIsOpen(f->child) && !xuiMenuIsOpen(f->parent) &&
		xuiGetFocusWidget(f->context) == f->owner);
	return 1;
}

static int run_left_pointer(menu_fixture_t* f)
{
	CHECK(setup(f, NARROW));
	const xui_rect_t parent = xuiWidgetGetWorldRect(f->parent);
	const xui_rect_t branch = xuiMenuGetItemRect(f->parent, 1);
	const int px = parent.fX + branch.fX + 8;
	const int py = parent.fY + branch.fY + branch.fH / 2;
	OK(xuiInputPointerMove(f->context, px, py, 0));
	OK(xuiDispatchPendingEvents(f->context));
	OK(xuiUpdate(f->context, 0.25f));
	OK(xuiLayout(f->context));
	CHECK(xuiMenuIsOpen(f->parent) && xuiMenuIsOpen(f->child) &&
		xuiMenuGetHoverIndex(f->parent) == 1);
	const xui_rect_t child = xuiWidgetGetWorldRect(f->child);
	const xui_rect_t item = xuiMenuGetItemRect(f->child, 0);
	const int x = child.fX + item.fX + item.fW - 8;
	const int y = child.fY + item.fY + item.fH / 2;
	CHECK(x < parent.fX + branch.fX);
	OK(xuiInputPointerMove(f->context, x, y, 0));
	OK(xuiDispatchPendingEvents(f->context));
	CHECK(xuiMenuIsOpen(f->parent) && xuiMenuIsOpen(f->child) && xuiMenuGetHoverIndex(f->child) == 0);
	OK(xuiInputPointerDown(f->context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
	OK(xuiDispatchPendingEvents(f->context));
	CHECK(f->calls == 0);
	OK(xuiInputPointerUp(f->context, x, y, XUI_POINTER_BUTTON_LEFT, 0));
	OK(xuiDispatchPendingEvents(f->context));
	CHECK(f->calls == 1 && f->selected == f->child && f->value == 11 &&
		!xuiMenuIsOpen(f->parent) && !xuiMenuIsOpen(f->child) &&
		xuiGetFocusWidget(f->context) == f->owner);
	return 1;
}

static int run_copy_failure(menu_fixture_t* f)
{
	CHECK(setup(f, WIDE));
	CHECK(key(f, XUI_KEY_DOWN) && key(f, XUI_KEY_RIGHT));
	OK(xuiLayout(f->context));
	CHECK(xuiMenuIsOpen(f->child) && xuiGetFocusWidget(f->context) == f->child);
	xui_accessible_node_t original = {.iSize = sizeof(original)};
	OK(xuiWidgetGetAccessibleNode(f->parent, 2, &original));
	const xui_menu_item_t replacement[] = {
		{.sText = "Other", .sShortcut = "F2", .iState = XUI_MENU_ITEM_ENABLED},
		{.sText = "Later", .sShortcut = "F3", .iState = XUI_MENU_ITEM_ENABLED},
	};
	/* Cumulative bytes before each of the four label/shortcut copies. */
	const size_t budgets[] = {1, 6, 9, 15};
	for (size_t i = 0; i < sizeof(budgets) / sizeof(budgets[0]); ++i) {
		xallocationbudget* budget = NULL;
		xallocationscope scope = {0};
		xallocationbudgetinfo info = {.Size = sizeof(info)};
		CHECK(xrtAllocationBudgetCreate(budgets[i], &budget));
		if (!xrtAllocationBudgetEnter(budget, &scope)) {
			xrtAllocationBudgetFree(budget);
			CHECK(0);
		}
		const int result = xuiMenuSetItems(f->parent, replacement, 2);
		const int left = xrtAllocationBudgetLeave(&scope);
		xrtErrorFree(xrtTakeError());
		const int got_info = xrtAllocationBudgetInfo(budget, &info);
		xrtAllocationBudgetFree(budget);
		printf("Menu copy failure: budget=%zu peak=%zu live=%zu rejected=%llu status=%d\n",
			budgets[i], info.PeakBytes, info.LiveBytes, (unsigned long long)info.Rejections, result);
		CHECK(left && got_info && info.Rejections == 1 && info.LiveBytes == 0);
		CHECK(info.PeakBytes == (i == 0 ? 0 : budgets[i]));
		CHECK(result == XUI_ERROR_OUT_OF_MEMORY && xuiMenuGetItemCount(f->parent) == 2 &&
			!strcmp(xuiMenuGetItem(f->parent, 0)->sText, "Command") &&
			xuiMenuGetItem(f->parent, 1)->pSubmenu == f->child &&
			xuiMenuGetHoverIndex(f->parent) == 1 && xuiMenuIsOpen(f->child) &&
			xuiGetFocusWidget(f->context) == f->child && f->calls == 0);
		xui_accessible_node_t retained = {.iSize = sizeof(retained)};
		OK(xuiWidgetGetAccessibleNode(f->parent, 2, &retained));
		CHECK(retained.iId == original.iId && (retained.iState & XUI_ACCESSIBLE_STATE_EXPANDED));
	}
	OK(xuiMenuSetItems(f->parent, replacement, 2));
	xui_accessible_node_t replaced = {.iSize = sizeof(replaced)};
	OK(xuiWidgetGetAccessibleNode(f->parent, 2, &replaced));
	CHECK(!xuiMenuIsOpen(f->child) && replaced.iId != original.iId &&
		!strcmp(xuiMenuGetItem(f->parent, 0)->sText, "Other") &&
		f->calls == 0);
	return 1;
}

int main(int argc, char** argv)
{
	if (argc == 2 && !strcmp(argv[1], "--copy-failure")) {
		menu_fixture_t copy = {0};
		int ok = run_copy_failure(&copy);
		if (copy.context) xuiDestroy(copy.context);
		printf("Menu item copy rollback: %s\n", ok ? "passed" : "failed");
		return !ok;
	}
	if (argc != 1) return 2;
	const struct { const char* name; int width, resize; } cases[] = {
		{"right-side fit", WIDE, 0},
		{"left-side fit", NARROW, 0},
		{"open branch follows viewport resize", WIDE, 1},
	};
	int passed = 0;
	const int count = sizeof(cases) / sizeof(cases[0]);
	for (int i = 0; i < count; ++i) {
		menu_fixture_t f = {0};
		int ok = run_case(&f, cases[i].width, cases[i].resize);
		printf("%s: %s\n", ok ? "PASS" : "FAIL", cases[i].name);
		passed += ok;
		if (f.context) xuiDestroy(f.context);
	}
	menu_fixture_t pointer = {0};
	const int pointer_ok = run_left_pointer(&pointer);
	if (pointer.context) xuiDestroy(pointer.context);
	printf("%s: pointer enters and activates left submenu\n", pointer_ok ? "PASS" : "FAIL");
	passed += pointer_ok;
	printf("Menu submenu placement: %d/%d passed\n", passed, count + 1);
	return passed != count + 1;
}
