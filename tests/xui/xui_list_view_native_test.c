#include "xge.h"
#include "xui.h"

#include <stdio.h>
#include <string.h>

enum { SIDE = 240, MAX_VISITS = 64 };
static unsigned char g_pixels[SIDE * SIDE * 4];
static int g_checks, g_failures, g_readbacks;
static float g_dpi;

#define CHECK(expr) do { \
	++g_checks; \
	if (!(expr)) { ++g_failures; fprintf(stderr, "dpi %.2f line %d: %s\n", g_dpi, __LINE__, #expr); } \
} while (0)
#define REQUIRE(expr) do { int status = (expr); CHECK(status == XUI_OK); \
	if (status != XUI_OK) { fprintf(stderr, "%s: %d\n", #expr, status); goto cleanup; } \
} while (0)

typedef struct visits_t {
	int count;
	int indices[MAX_VISITS];
} visits_t;

typedef struct fixture_t {

	xui_context context;
	xui_surface target;
	xui_font font;
	xui_widget root, parent, list;
	visits_t text, paint;
	int handleRows;
	int selects, activations, contexts, activated, badButtons, replaceResult, replaceOnSelect;
	int toggleEnabledOnSelect, toggleResult;
} fixture_t;

static const uint32_t iconColor = XUI_COLOR_RGBA(25, 160, 60, 255);
static const uint32_t selectedIconColor = XUI_COLOR_RGBA(190, 40, 65, 255);

static void visit(visits_t* visits, int index)
{
	if (visits->count < MAX_VISITS) visits->indices[visits->count] = index;
	++visits->count;
}

static const char* row_text(xui_widget widget, int index, void* user)
{
	fixture_t* f = user;
	(void)widget;
	visit(&f->text, index);
	return "Virtual row";
}

static int row_icon(xui_widget widget, int index, xui_draw_context draw, xui_rect_t rect, int state, void* user)
{
	fixture_t* f = user;
	xui_rect_t icon = {rect.fX + 4, rect.fY, 10, rect.fH};
	(void)widget;
	visit(&f->paint, index);
	int result = xuiDrawBox(draw, icon, 0, (state & XUI_LIST_ITEM_SELECTED) ? selectedIconColor : iconColor, 0, 0);
	return result == XUI_OK ? f->handleRows : result;
}

static int clear(xui_widget widget, xui_draw_context draw, uint32_t state, void* user)
{
	(void)user;
	(void)state;
	return xuiDrawBox(draw, xuiWidgetGetContentRect(widget), 0, XUI_COLOR_WHITE, 0, 0);
}

static void select_row(xui_widget widget, int index, void* user)
{
	fixture_t* f = user;
	const char* replacement[] = {"New zero", "New one", "New two", "New three"};
	(void)index;
	++f->selects;
	if (f->toggleEnabledOnSelect) {
		f->toggleEnabledOnSelect = 0;
		f->toggleResult = xuiWidgetSetEnabled(widget, 0);
		if (f->toggleResult == XUI_OK) f->toggleResult = xuiWidgetSetEnabled(widget, 1);
		if (f->toggleResult == XUI_OK) f->toggleResult = xuiSetFocusWidget(f->context, widget);
	}
	if (f->replaceOnSelect) {
		f->replaceOnSelect = 0;
		f->replaceResult = xuiListViewSetItems(widget, replacement, 4);
	}
}

static void activate(xui_widget widget, int index, int button, void* user)
{
	fixture_t* f = user;
	(void)widget;
	if (button != XUI_POINTER_BUTTON_LEFT) ++f->badButtons;
	++f->activations;
	f->activated = index;
}

static int context_menu(xui_widget widget, int index, float x, float y, void* user)
{
	fixture_t* f = user;
	(void)widget;
	(void)index;
	(void)x;
	(void)y;
	++f->contexts;
	return XUI_EVENT_DISPATCH_STOP;
}

static int render(fixture_t* f, int readback)
{
	int result = xuiDispatchPendingEvents(f->context);
	if (result == XUI_OK) result = xuiLayout(f->context);
	if (result == XUI_OK) result = xuiUpdate(f->context, 0.016f);
	if (result == XUI_OK) result = xuiRender(f->context, f->target, NULL, 0);
	if (readback && result == XUI_OK) {
		result = xuiSurfaceReadRGBA(f->target, g_pixels, SIDE * 4);
		if (result == XUI_OK) ++g_readbacks;
	}
	return result;
}

static uint32_t pixel(int x, int y)
{
	const unsigned char* p = g_pixels + (y * SIDE + x) * 4;
	return XUI_COLOR_RGBA(p[0], p[1], p[2], p[3]);
}

static int key(fixture_t* f, int code, uint32_t mods)
{
	int result = xuiInputKeyDown(f->context, code, mods);
	if (result == XUI_OK) result = xuiInputKeyUp(f->context, code, mods);
	if (result == XUI_OK) result = xuiDispatchPendingEvents(f->context);
	return result;
}

static int click(fixture_t* f, int x, int y, int button)
{
	int result = xuiInputPointerDown(f->context, x, y, button, button);
	if (result == XUI_OK) result = xuiDispatchPendingEvents(f->context);
	if (result == XUI_OK) result = xuiInputPointerUp(f->context, x, y, button, 0);
	if (result == XUI_OK) result = xuiDispatchPendingEvents(f->context);
	return result;
}

static int event_at(fixture_t* f, int type, int x, int y, int button)
{
	xui_event_t event = {.iSize = sizeof(event), .iType = type, .pTarget = f->list,
		.fX = x, .fY = y, .iButton = button, .iPointerType = XUI_POINTER_TYPE_MOUSE};
	return xuiDispatchEvent(f->context, &event);
}

static int check_visits(fixture_t* f, int first, int last)
{
	xui_rect_t viewport = xuiListViewGetViewportRect(f->list);
	int count = 0;
	for (int index = first; index <= last; ++index) {
		xui_rect_t row = xuiListViewGetItemRect(f->list, index);
		if (row.fH <= 0 || row.fY >= viewport.fY + viewport.fH || row.fY + row.fH <= viewport.fY) continue;
		CHECK(count < MAX_VISITS && f->paint.indices[count] == index && f->text.indices[count] == index);
		++count;
	}
	printf("dpi=%.2f rows=%d offset=%.2f visible=%d paint=%d text=%d\n", g_dpi,
		xuiListViewGetItemCount(f->list), xuiListViewGetScroll(f->list), count, f->paint.count, f->text.count);
	CHECK(count > 0 && f->paint.count == count && f->text.count == count);
	return count;
}

static void run_case(void)
{
	fixture_t f = {0};
	const int sizes[] = {100, 1000000};
	xui_surface_desc_t target = {.iWidth = SIDE, .iHeight = SIDE, .iKind = XUI_SURFACE_KIND_TEXTURE,
		.iFormat = XUI_SURFACE_FORMAT_RGBA8, .iFlags = XUI_SURFACE_USAGE_TARGET};
	const char* items[] = {"First", "Disabled", "Third", "Fourth", "Fifth", "Sixth", "Seventh", "Last"};
	int enabled[] = {1, 0, 1, 1, 1, 1, 1, 1};
	xui_list_view_desc_t desc = {.iSize = sizeof(desc), .iSelected = -1, .fItemHeight = 16};
	xui_interaction_policy_t policy = {.iSize = sizeof(policy)};
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	xui_event_t secondDown;
	xui_rect_t world, row;
	int x, y, count;

	REQUIRE(xuiCreate(&f.context));
	REQUIRE(xuiSurfaceCreate(f.context, &f.target, &target));
	REQUIRE(xuiContextXgeLoadFont(f.context, &f.font, "C:/Windows/Fonts/segoeui.ttf", 12, XUI_FONT_FORMAT_TTF));

	REQUIRE(xuiInputViewport(f.context, SIDE, SIDE));
	REQUIRE(xuiInputDpi(f.context, g_dpi));
	REQUIRE(xuiGetInteractionPolicy(f.context, &policy));
	policy.fDoubleClickSeconds = 5;
	policy.iDoubleClickWidth = policy.iDoubleClickHeight = 4;
	REQUIRE(xuiSetInteractionPolicy(f.context, &policy));
	REQUIRE(xuiWidgetCreate(f.context, &f.root));
	REQUIRE(xuiSetRootWidget(f.context, f.root));
	REQUIRE(xuiWidgetSetCacheRenderCallback(f.root, clear, &f));
	REQUIRE(xuiWidgetCreate(f.context, &f.parent));
	REQUIRE(xuiWidgetAddChild(f.root, f.parent));
	REQUIRE(xuiWidgetSetRect(f.parent, (xui_rect_t){20, 20, 95, 54}));
	REQUIRE(xuiWidgetSetOverflow(f.parent, XUI_OVERFLOW_CLIP));
	desc.pFont = f.font;
	REQUIRE(xuiListViewCreate(f.context, &f.list, &desc));
	REQUIRE(xuiWidgetAddChild(f.parent, f.list));
	REQUIRE(xuiWidgetSetRect(f.list, (xui_rect_t){8, 8, 135, 66}));
	REQUIRE(xuiListViewSetItemRenderer(f.list, row_icon, &f));
	REQUIRE(xuiListViewSetSelect(f.list, select_row, &f));
	REQUIRE(xuiListViewSetActivate(f.list, activate, &f));
	REQUIRE(xuiListViewSetContextMenu(f.list, context_menu, &f));

	for (int i = 0; i < 2; ++i) {
		xui_rect_t viewport;
		REQUIRE(xuiListViewSetVirtualItems(f.list, sizes[i], row_text, &f));
		REQUIRE(xuiLayout(f.context));
		viewport = xuiListViewGetViewportRect(f.list);
		REQUIRE(xuiListViewSetScroll(f.list, 32));
		f.paint.count = f.text.count = 0;
		REQUIRE(render(&f, 0));
		count = check_visits(&f, 1, 10);
		CHECK(count == (int)viewport.fH / 16 + ((int)viewport.fH % 16 != 0));
		f.paint.count = f.text.count = 0;
		REQUIRE(render(&f, 0));
		CHECK(f.paint.count == 0 && f.text.count == 0);
		REQUIRE(xuiListViewSetScroll(f.list, 17.25f));
		REQUIRE(render(&f, 0));
		check_visits(&f, 0, 10);
		f.paint.count = f.text.count = 0;
		REQUIRE(xuiListViewEnsureVisible(f.list, sizes[i] - 1));
		REQUIRE(render(&f, 0));
		check_visits(&f, sizes[i] - 10, sizes[i] - 1);
	}

	f.handleRows = 1;
	REQUIRE(xuiListViewSetItems(f.list, items, 8));
	REQUIRE(xuiListViewSetEnabledItems(f.list, enabled, 8));
	REQUIRE(xuiSetFocusWidget(f.context, f.list));
	for (int icons = 0; icons < 2; ++icons) {
		REQUIRE(xuiListViewSetItemRenderer(f.list, icons ? row_icon : NULL, icons ? &f : NULL));
		REQUIRE(render(&f, 0));
		REQUIRE(key(&f, XUI_KEY_HOME, 0));
		CHECK(xuiListViewGetSelected(f.list) == 0);
		REQUIRE(render(&f, 0));
		REQUIRE(key(&f, XUI_KEY_DOWN, 0));
		CHECK(!(xuiWidgetGetDirtyFlags(f.list) & XUI_WIDGET_DIRTY_CACHE));
		CHECK(xuiWidgetGetDirtyFlags(xuiListViewGetViewportWidget(f.list)) & XUI_WIDGET_DIRTY_CACHE);
		CHECK(xuiListViewGetSelected(f.list) == 2);
		REQUIRE(key(&f, XUI_KEY_END, 0));
		CHECK(xuiListViewGetSelected(f.list) == 7 && xuiListViewGetScroll(f.list) > 0);
		REQUIRE(key(&f, XUI_KEY_PAGE_UP, 0));
		CHECK(xuiListViewGetSelected(f.list) < 7 && xuiListViewGetSelected(f.list) >= 2);
		REQUIRE(key(&f, XUI_KEY_HOME, 0));
		REQUIRE(key(&f, XUI_KEY_PAGE_DOWN, 0));
		CHECK(xuiListViewGetSelected(f.list) >= 2 && xuiListViewGetSelected(f.list) < 7);
	}

	REQUIRE(key(&f, XUI_KEY_HOME, 0));
	REQUIRE(render(&f, 1));
	world = xuiWidgetGetWorldRect(f.list);
	row = xuiListViewGetItemRect(f.list, 0);
	x = world.fX + row.fX + 6;
	y = world.fY + row.fY + 3;
	CHECK(pixel(x, y) == selectedIconColor);
	CHECK(pixel(x, y + 16) == iconColor);
	CHECK(pixel(x, 73) == iconColor && pixel(x, 74) == XUI_COLOR_WHITE && pixel(x, 75) == XUI_COLOR_WHITE);
	CHECK(pixel(115, y) == XUI_COLOR_WHITE);
	REQUIRE(xuiWidgetGetAccessibleNode(f.list, 3, &node));
	CHECK(node.tBounds.fY + node.tBounds.fH == 74 && (node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) == 0);
	REQUIRE(xuiWidgetGetAccessibleNode(f.list, 4, &node));
	CHECK((node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) != 0 && node.tBounds.fH == 0);

	row = xuiListViewGetItemRect(f.list, 3);
	REQUIRE(click(&f, x, world.fY + row.fY + 1, XUI_POINTER_BUTTON_LEFT));
	CHECK(xuiListViewGetSelected(f.list) == 0);
	REQUIRE(event_at(&f, XUI_EVENT_POINTER_DOUBLE_CLICK, x, world.fY + row.fY + 1, XUI_POINTER_BUTTON_LEFT));
	CHECK(f.activations == 0 && xuiListViewGetSelected(f.list) == 0);
	REQUIRE(xuiListViewSetScroll(f.list, 0));
	REQUIRE(xuiListViewSetSelectionMode(f.list, XUI_SELECTION_RANGE));
	REQUIRE(xuiListViewClearSelection(f.list));
	f.selects = f.activations = 0;
	REQUIRE(click(&f, x, y, XUI_POINTER_BUTTON_RIGHT));
	REQUIRE(click(&f, x, y, XUI_POINTER_BUTTON_RIGHT));
	CHECK(f.contexts == 2 && f.activations == 0 && xuiListViewIsItemSelected(f.list, 0));
	f.selects = 0;
	REQUIRE(xuiInputSetModifiers(f.context, XUI_MOD_CTRL));
	REQUIRE(click(&f, x, y, XUI_POINTER_BUTTON_LEFT));
	CHECK(!xuiListViewIsItemSelected(f.list, 0));
	REQUIRE(click(&f, x, y, XUI_POINTER_BUTTON_LEFT));
	printf("dpi=%.2f ctrl pair selects=%d activations=%d selected=%d\n", g_dpi, f.selects,
		f.activations, xuiListViewGetSelected(f.list));
	CHECK(xuiListViewIsItemSelected(f.list, 0) && f.selects == 2 && f.activations == 1 && f.activated == 0);
	REQUIRE(xuiInputSetModifiers(f.context, 0));

	f.replaceOnSelect = 1;
	count = f.activations;
	REQUIRE(xuiWidgetGetAccessibleNode(f.list, 3, &node));
	REQUIRE(xuiWidgetPerformAccessibleAction(f.list, node.iId, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL));
	CHECK(f.replaceResult == XUI_OK && xuiListViewGetItemCount(f.list) == 4 &&
		strcmp(xuiListViewGetItemText(f.list, 2), "New two") == 0);
	printf("dpi=%.2f accessible replacement activations=%d\n", g_dpi, f.activations - count);
	CHECK(f.activations == count);
	count = f.activations;
	REQUIRE(xuiWidgetGetAccessibleNode(f.list, 3, &node));
	REQUIRE(xuiWidgetPerformAccessibleAction(f.list, node.iId, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL));
	CHECK(f.activated == 2);
	CHECK(f.activations == count + 1);

	REQUIRE(xuiListViewSetItems(f.list, items, 8));
	REQUIRE(xuiListViewSetNotifyRepeatSelect(f.list, 1));
	REQUIRE(xuiListViewSetScroll(f.list, 0));
	REQUIRE(render(&f, 0));
	row = xuiListViewGetItemRect(f.list, 2);
	y = world.fY + row.fY + 3;
	REQUIRE(click(&f, x, y, XUI_POINTER_BUTTON_LEFT));
	f.replaceOnSelect = 1;
	count = f.activations;
	REQUIRE(click(&f, x, y, XUI_POINTER_BUTTON_LEFT));
	CHECK(xuiListViewGetItemCount(f.list) == 4 && f.replaceOnSelect == 0 && f.replaceResult == XUI_OK);
	printf("dpi=%.2f pointer replacement activations=%d\n", g_dpi, f.activations - count);
	CHECK(f.activations == count);

	secondDown = (xui_event_t){.iSize = sizeof(secondDown), .iType = XUI_EVENT_POINTER_DOWN,
		.pTarget = f.list, .fX = x + 0.25f, .fY = y + 0.5f, .iButton = XUI_POINTER_BUTTON_LEFT,
		.iButtons = XUI_POINTER_BUTTON_LEFT, .iClickCount = 2, .iPointerType = XUI_POINTER_TYPE_MOUSE};
	{
		xui_event_t doubleClick = secondDown;
		doubleClick.iType = XUI_EVENT_POINTER_DOUBLE_CLICK;
		count = f.activations;
		REQUIRE(xuiDispatchEvent(f.context, &secondDown));
		REQUIRE(xuiDispatchEvent(f.context, &doubleClick));
		CHECK(f.activations == count + 1 && f.activated == 2);
		count = f.activations;
		REQUIRE(xuiDispatchEvent(f.context, &doubleClick));
		CHECK(f.activations == count);

		count = f.activations;
		f.toggleEnabledOnSelect = 1;
		REQUIRE(xuiDispatchEvent(f.context, &secondDown));
		CHECK(f.toggleEnabledOnSelect == 0 && f.toggleResult == XUI_OK &&
			xuiWidgetGetEffectiveEnabled(f.list) && xuiGetFocusWidget(f.context) == f.list);
		REQUIRE(xuiDispatchEvent(f.context, &doubleClick));
		printf("dpi=%.2f disable/re-enable activations=%d\n", g_dpi, f.activations - count);
		CHECK(f.activations == count);

		count = f.activations;
		REQUIRE(xuiDispatchEvent(f.context, &secondDown));
		REQUIRE(xuiListViewSetItems(f.list, items, 8));
		REQUIRE(xuiDispatchEvent(f.context, &doubleClick));
		CHECK(f.activations == count);
		count = f.activations;
		REQUIRE(xuiDispatchEvent(f.context, &secondDown));
		REQUIRE(xuiDispatchEvent(f.context, &doubleClick));
		CHECK(f.activations == count + 1 && f.activated == 2);
	}
	CHECK(f.badButtons == 0);

cleanup:
	if (f.context) xuiDestroy(f.context);
	if (f.font) xuiFontReleaseChecked(f.font);
	if (f.target) xuiSurfaceReleaseChecked(f.target);
}

static int frame(void* user)
{
	const float dpis[] = {1, 1.25f, 1.5f, 2};
	int result = xgeBegin();
	(void)user;
	if (result == XGE_OK) {
		for (int i = 0; i < 4; ++i) {
			g_dpi = dpis[i];
			run_case();
		}
		result = xgeEnd();
	}
	xgeQuit();
	return result;
}

int main(void)
{
	xge_desc_t desc = {.iWidth = SIDE, .iHeight = SIDE, .iFlags = XGE_INIT_OFFSCREEN,
		.iRunMode = XGE_RUN_GAME_LOOP, .sTitle = "xui_list_view_native_test"};
	int result = xgeInit(&desc);
	if (result == XGE_OK) result = xgeRun(frame, NULL);
	xgeUnit();
	printf("xui_list_view_native_test: backend=%d readbacks=%d checks=%d failures=%d\n",
		result, g_readbacks, g_checks, g_failures);
	return result != XGE_OK || g_readbacks != 4 || g_failures != 0;
}
