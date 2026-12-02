#include "xui_internal.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>

#define EXPECT(expr) do { if (!(expr)) { \
	fprintf(stderr, "IconPicker %s:%d: %s\n", __func__, __LINE__, #expr); failed = 1; \
} } while (0)
#define CHECK(expr) do { if (!(expr)) { \
	fprintf(stderr, "IconPicker %s:%d: %s\n", __func__, __LINE__, #expr); failed = 1; goto cleanup; \
} } while (0)

typedef struct fixture_t {
	xui_test_proxy_state_t proxy;
	xui_context context;
	xui_widget root;
	xui_icon_category source, incoming;
	xui_icon selected;
	xui_icon_picker_desc_t desc;
} fixture_t;

static int draw_icon(xui_icon icon, xui_painter painter, xui_rect_t rect,
	const xui_icon_draw_desc_t* desc, void* user)
{
	(void)icon; (void)painter; (void)rect; (void)desc; (void)user;
	return XUI_OK;
}

static int add_icons(xui_icon_category category, const char* name, int count)
{
	xui_icon_custom_desc_t desc = {.iSize = sizeof(desc), .onDraw = draw_icon};
	if (xuiIconCategoryBeginUpdate(category) != XUI_OK) return 0;
	for (int i = 0; i < count; ++i) {
		char label[48];
		xui_icon icon;
		snprintf(label, sizeof(label), "%s-%d", name, i + 1);
		if (xuiIconAddCustom(category, label, &desc, NULL, &icon) != XUI_OK) return 0;
	}
	return xuiIconCategoryEndUpdate(category) == XUI_OK;
}

static int make_category(xui_context context, const char* name, int count, xui_icon_category* out)
{
	return xuiIconCategoryCreate(context, name, NULL, out) == XUI_OK && add_icons(*out, name, count);
}

static int setup(fixture_t* test, int incoming_count)
{
	xuiTestProxyInit(&test->proxy);
	if (xuiCreate(&test->context) != XUI_OK || xuiSetProxy(test->context, &test->proxy.tProxy) != XUI_OK ||
	    xuiInputViewport(test->context, 640, 480) != XUI_OK || xuiWidgetCreate(test->context, &test->root) != XUI_OK ||
	    xuiWidgetSetRect(test->root, (xui_rect_t){0, 0, 640, 480}) != XUI_OK ||
	    xuiSetRootWidget(test->context, test->root) != XUI_OK ||
	    !make_category(test->context, "source", 12, &test->source) ||
	    !make_category(test->context, "incoming", incoming_count, &test->incoming)) return 0;
	test->desc = (xui_icon_picker_desc_t){.iSize = sizeof(test->desc), .pCategory = test->source,
		.iSelectedId = 12, .sPlaceholder = "Choose icon", .iVisibleRows = 2, .iVisibleColumns = 3};
	test->selected = xuiIconFindById(test->source, test->desc.iSelectedId);
	return test->selected != NULL;
}

static int widget_count(xui_context context)
{
	int count = 0;
	for (xui_widget widget = context->pAllWidgets; widget; widget = widget->pContextNext) ++count;
	return count;
}

static int popup_visible(xui_widget picker, int visible)
{
	xui_widget popup = xuiIconPickerGetPopupWidget(picker);
	xui_widget frame = xuiIconPickerGetFrameWidget(picker);
	xui_widget viewport = xuiIconPickerGetViewportWidget(picker);
	xui_widget panel = xuiPopupGetContentWidget(popup);
	return popup && panel && frame && viewport && xuiIconPickerIsOpen(picker) == visible &&
		!!(xuiIconPickerGetState(picker) & XUI_ICON_PICKER_STATE_OPEN) == visible &&
		!!(xuiWidgetGetStateId(picker) & XUI_ICON_PICKER_STATE_OPEN) == visible &&
		xuiWidgetGetVisible(popup) == visible && xuiWidgetGetEffectiveVisible(popup) == visible &&
		xuiWidgetGetEffectiveVisible(panel) == visible && xuiWidgetGetEffectiveVisible(frame) == visible &&
		xuiWidgetGetEffectiveVisible(viewport) == visible;
}

static int constructor(void)
{
	fixture_t test = {0};
	xui_widget picker = NULL;
	xallocationbudget* budget = NULL;
	xallocationscope scope = {0};
	xallocationbudgetinfo info = {.Size = sizeof(info)};
	int active = 0, failed = 0, rejected = 0;
	CHECK(setup(&test, 12));
	CHECK(xuiIconPickerCreate(test.context, &picker, &test.desc) == XUI_OK && picker);
	CHECK(xuiWidgetDestroyChecked(picker) == XUI_OK);
	picker = NULL;
	const int widgets = widget_count(test.context);
	const int children = xuiWidgetGetChildCount(test.root);
	for (size_t limit = 1; limit <= 512u * 1024; limit *= 2) {
		CHECK(xrtAllocationBudgetCreate(limit, &budget));
		CHECK((active = xrtAllocationBudgetEnter(budget, &scope)));
		picker = test.root;
		const int status = xuiIconPickerCreate(test.context, &picker, &test.desc);
		CHECK(xrtAllocationBudgetLeave(&scope));
		active = 0;
		CHECK(xrtAllocationBudgetInfo(budget, &info));
		EXPECT(xuiWidgetGetChildCount(test.root) == children);
		if (status == XUI_OK) break;
		EXPECT(status == XUI_ERROR_OUT_OF_MEMORY && info.Rejections > 0);
		EXPECT(info.LiveBytes == 0 && info.LiveCount == 0);
		EXPECT(widget_count(test.context) == widgets && xuiIconCategoryGetRefCount(test.source) == 1);
		CHECK(picker == NULL);
		++rejected;
		xrtAllocationBudgetFree(budget);
		budget = NULL;
	}
	CHECK(rejected > 1 && picker && picker != test.root && budget && info.PeakBytes > 1);
	const size_t peak = info.PeakBytes;
	CHECK(popup_visible(picker, 0) && xuiIconPickerGetSelectedIcon(picker) == test.selected);
	CHECK(xuiIconCategoryGetRefCount(test.source) == 2);
	CHECK(xuiWidgetDestroyChecked(picker) == XUI_OK);
	picker = NULL;
	CHECK(xrtAllocationBudgetInfo(budget, &info) && info.LiveBytes == 0 && info.LiveCount == 0);
	xrtAllocationBudgetFree(budget);
	budget = NULL;
	CHECK(xrtAllocationBudgetCreate(peak - 1, &budget));
	CHECK((active = xrtAllocationBudgetEnter(budget, &scope)));
	picker = test.root;
	const int status = xuiIconPickerCreate(test.context, &picker, &test.desc);
	CHECK(xrtAllocationBudgetLeave(&scope));
	active = 0;
	CHECK(xrtAllocationBudgetInfo(budget, &info));
	EXPECT(status == XUI_ERROR_OUT_OF_MEMORY && info.Rejections > 0 && info.PeakBytes > 0);
	EXPECT(info.LiveBytes == 0 && info.LiveCount == 0);
	EXPECT(widget_count(test.context) == widgets && xuiWidgetGetChildCount(test.root) == children);
	EXPECT(xuiIconCategoryGetRefCount(test.source) == 1);
	CHECK(picker == NULL);
	CHECK(xuiIconPickerCreate(test.context, &picker, &test.desc) == XUI_OK && picker);
	CHECK(xuiWidgetAddChild(test.root, picker) == XUI_OK);
	CHECK(xuiWidgetSetRect(picker, (xui_rect_t){250, 130, 160, 32}) == XUI_OK && xuiLayout(test.context) == XUI_OK);
	CHECK(xuiIconPickerOpen(picker) == XUI_OK && popup_visible(picker, 1));
	printf("warm constructor: %d rejected limits (1..%zu powers of two, then peak-1=%zu)\n",
		rejected + 1, (size_t)1 << (rejected - 1), peak - 1);
cleanup:
	if (active) (void)xrtAllocationBudgetLeave(&scope);
	if (test.context) xuiDestroy(test.context);
	if (budget) xrtAllocationBudgetFree(budget);
	return failed;
}

static int fill_damage(xui_context context, xui_widget covered)
{
	xuiClearDamage(context);
	if (covered && xuiWidgetInvalidate(covered, XUI_WIDGET_DIRTY_RENDER) != XUI_OK) return 0;
	for (int i = context->iDamageCount; i < context->iDamageCapacity; ++i) {
		if (xuiInvalidateRect(context, (xui_rect_i_t){2 + i * 3, 2, 1, 1}) != XUI_OK) return 0;
	}
	return context->iDamageCount == context->iDamageCapacity && context->iDamageCount > 0;
}

typedef struct publication_t {
	xui_widget picker, viewport;
	int events;
} publication_t;

static void record_publication(xui_context context, xui_widget widget,
	const xui_accessibility_event_t* event, void* user)
{
	publication_t* seen = user;
	(void)context;
	if (widget == seen->picker || widget == seen->viewport) {
		if (event->iType == XUI_ACCESSIBLE_EVENT_NODE_CHANGED || event->iType == XUI_ACCESSIBLE_EVENT_VALUE_CHANGED ||
		    event->iType == XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED || event->iType == XUI_ACCESSIBLE_EVENT_TREE_CHANGED)
			++seen->events;
	}
}

enum fault_t { DAMAGE, POPUP_DAMAGE, GROWTH, DAMAGE_AFTER_GROWTH };

static int replacement(int open, enum fault_t fault)
{
	fixture_t test = {0};
	xui_widget picker = NULL;
	xui_icon_category held_source = NULL;
	xallocationbudget* budget = NULL;
	xallocationscope scope = {0};
	xallocationbudgetinfo info = {.Size = sizeof(info)};
	int active = 0, failed = 0;
	float width, height, next_width, next_height;
	const int count = fault == DAMAGE || fault == POPUP_DAMAGE ? 5 : 257;
	const size_t limit = fault == DAMAGE_AFTER_GROWTH ? 512 * sizeof(xui_icon_id) : 1;
	CHECK(setup(&test, count));
	CHECK(xuiIconPickerCreate(test.context, &picker, &test.desc) == XUI_OK && picker);
	CHECK(xuiWidgetSetRect(picker, (xui_rect_t){250, 130, 160, 32}) == XUI_OK);
	CHECK(xuiWidgetAddChild(test.root, picker) == XUI_OK && xuiLayout(test.context) == XUI_OK);
	CHECK(xuiIconPickerOpen(picker) == XUI_OK && xuiLayout(test.context) == XUI_OK);
	if (!open) CHECK(xuiIconPickerClose(picker) == XUI_OK);
	xui_widget viewport = xuiIconPickerGetViewportWidget(picker);
	xui_widget frame = xuiIconPickerGetFrameWidget(picker);
	publication_t published = {.picker = picker, .viewport = viewport};
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	CHECK(popup_visible(picker, open));
	CHECK(xuiScrollFrameGetContentSize(frame, &width, &height) == XUI_OK);
	if (open) {
		CHECK(xuiWidgetGetAccessibleNode(viewport, 10, &node) == XUI_OK);
		CHECK(xuiWidgetPerformAccessibleAction(viewport, node.iId, XUI_ACCESSIBLE_ACTION_FOCUS, NULL) == XUI_OK);
	}
	const int focus = xuiIconPickerGetFocusIndex(picker);
	const int widgets = widget_count(test.context);
	const int changes = xuiIconPickerGetChangeCount(picker);
	xui_widget focused = xuiGetFocusWidget(test.context);
	CHECK(!open || (focus == 9 && focused == viewport && xuiWidgetGetAccessibleNodeCount(viewport) == 13 &&
		xuiWidgetGetAccessibleNode(viewport, 12, &node) == XUI_OK && node.sName && strcmp(node.sName, "source-12") == 0));
	const uint64_t selected_node = node.iId;
	CHECK(xuiSetAccessibilityEventCallback(test.context, record_publication, &published) == XUI_OK &&
		xuiUpdate(test.context, 0) == XUI_OK);
	published.events = 0;
	/* Hold an inspection reference after unregistering the source. The picker is its other owner. */
	CHECK(xuiIconCategoryAddRef(test.source) == XUI_OK);
	held_source = test.source;
	CHECK(xuiIconCategoryRemove(test.context, "source") == XUI_OK);
	CHECK(xuiIconCategoryGetRefCount(test.source) == 2 && xuiIconCategoryGetRefCount(test.incoming) == 1);
	if (fault != GROWTH) CHECK(fill_damage(test.context, fault == POPUP_DAMAGE ? picker : NULL));
	else xuiClearDamage(test.context);
	CHECK(xrtAllocationBudgetCreate(limit, &budget));
	CHECK((active = xrtAllocationBudgetEnter(budget, &scope)));
	const int status = xuiIconPickerSetCategory(picker, test.incoming);
	CHECK(xrtAllocationBudgetLeave(&scope));
	active = 0;
	CHECK(xrtAllocationBudgetInfo(budget, &info));
	const char* const fault_names[] = {"damage publication", "popup-only damage", "ID growth", "damage after ID staging"};
	printf("replacement %s %s (%zu-byte limit): status=%d peak=%zu rejections=%zu live=%zu/%zu\n",
		open ? "open" : "closed", fault_names[fault], limit, status, info.PeakBytes, info.Rejections,
		info.LiveBytes, info.LiveCount);
	if (fault == DAMAGE_AFTER_GROWTH) EXPECT(info.PeakBytes == limit);
	EXPECT(status == XUI_ERROR_OUT_OF_MEMORY && info.Rejections > 0 && info.LiveBytes == 0 && info.LiveCount == 0);
	EXPECT(xuiIconPickerGetCategory(picker) == test.source && xuiIconCategoryFind(test.context, "source") == NULL);
	EXPECT(xuiIconCategoryGetRefCount(test.source) == 2 && xuiIconCategoryGetRefCount(test.incoming) == 1);
	EXPECT(xuiIconPickerGetSelectedId(picker) == test.desc.iSelectedId && xuiIconPickerGetSelectedIcon(picker) == test.selected);
	EXPECT(xuiIconPickerGetChangeCount(picker) == changes && widget_count(test.context) == widgets);
	EXPECT(popup_visible(picker, open));
	EXPECT(xuiGetFocusWidget(test.context) == focused && xuiIconPickerGetFocusIndex(picker) == focus);
	if (open) EXPECT(xuiWidgetGetAccessibleNodeCount(viewport) == 13 &&
		xuiWidgetGetAccessibleNode(viewport, 12, &node) == XUI_OK && node.iId == selected_node &&
		node.sName && strcmp(node.sName, "source-12") == 0);
	EXPECT(xuiScrollFrameGetContentSize(frame, &next_width, &next_height) == XUI_OK && width == next_width && height == next_height);
	xuiClearDamage(test.context);
	CHECK(xuiUpdate(test.context, 0) == XUI_OK);
	EXPECT(published.events == 0);
	CHECK(xuiIconPickerSetCategory(picker, test.incoming) == XUI_OK);
	CHECK(xuiIconPickerGetCategory(picker) == test.incoming && xuiIconPickerGetSelectedId(picker) == XUI_ICON_ID_INVALID);
	CHECK(xuiIconPickerGetSelectedIcon(picker) == NULL && xuiIconPickerGetChangeCount(picker) == changes);
	CHECK(xuiIconCategoryGetRefCount(test.source) == 1);
	CHECK(xuiIconCategoryRelease(held_source) == XUI_OK);
	held_source = NULL;
	CHECK(xuiIconCategoryGetRefCount(test.incoming) == 2 && popup_visible(picker, 0));
	CHECK(xuiIconPickerOpen(picker) == XUI_OK && popup_visible(picker, 1) && xuiWidgetGetAccessibleNodeCount(viewport) == count + 1);
	CHECK(xuiWidgetGetAccessibleNode(viewport, 1, &node) == XUI_OK && node.sName && strcmp(node.sName, "incoming-1") == 0);
	if (open) CHECK(xuiWidgetPerformAccessibleAction(viewport, selected_node, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL) == XUI_ERROR_NOT_FOUND);
	CHECK(xuiWidgetDestroyChecked(picker) == XUI_OK && xuiIconCategoryGetRefCount(test.incoming) == 1);
cleanup:
	if (active) (void)xrtAllocationBudgetLeave(&scope);
	if (test.context) (void)xuiSetAccessibilityEventCallback(test.context, NULL, NULL);
	if (held_source) (void)xuiIconCategoryRelease(held_source);
	if (test.context) xuiDestroy(test.context);
	if (budget) xrtAllocationBudgetFree(budget);
	return failed;
}

typedef struct close_test_t {
	fixture_t* test;
	xui_widget picker;
	xallocationbudget* budget;
	xallocationscope scope;
	int active, closes, ok;
} close_test_t;

static void grow_on_close(xui_widget popup, int open, void* user)
{
	close_test_t* test = user;
	(void)popup;
	if (open || test->closes++) return;
	test->ok = xuiIconPickerGetCategory(test->picker) == test->test->source &&
		xuiIconCategoryGetRefCount(test->test->incoming) == 2 && add_icons(test->test->incoming, "grown", 252);
	if (test->ok) test->active = xrtAllocationBudgetEnter(test->budget, &test->scope);
}

static void replace_on_close(xui_widget popup, int open, void* user)
{
	close_test_t* test = user;
	(void)popup;
	if (open || test->closes++) return;
	test->ok = xuiIconPickerSetCategory(test->picker, test->test->incoming) == XUI_OK &&
		xuiIconPickerSetCategory(test->picker, test->test->source) == XUI_OK &&
		xuiIconPickerSetSelectedId(test->picker, test->test->desc.iSelectedId) == XUI_OK &&
		xuiIconPickerOpen(test->picker) == XUI_OK;
}

static int close_reentry(int growth)
{
	fixture_t test = {0};
	close_test_t close_test = {.test = &test};
	xallocationbudgetinfo info = {.Size = sizeof(info)};
	int failed = 0;
	CHECK(setup(&test, 5));
	CHECK(xuiIconPickerCreate(test.context, &close_test.picker, &test.desc) == XUI_OK && close_test.picker);
	xui_widget picker = close_test.picker;
	CHECK(xuiWidgetSetRect(picker, (xui_rect_t){250, 130, 160, 32}) == XUI_OK);
	CHECK(xuiWidgetAddChild(test.root, picker) == XUI_OK && xuiLayout(test.context) == XUI_OK);
	CHECK(xuiIconPickerOpen(picker) == XUI_OK && xuiLayout(test.context) == XUI_OK && popup_visible(picker, 1));
	if (growth) CHECK(xrtAllocationBudgetCreate(1, &close_test.budget));
	xui_widget popup = xuiIconPickerGetPopupWidget(picker);
	CHECK(xuiPopupSetChange(popup, growth ? grow_on_close : replace_on_close, &close_test) == XUI_OK);
	const int status = xuiIconPickerSetCategory(picker, test.incoming);
	if (growth) {
		CHECK(close_test.active && xrtAllocationBudgetLeave(&close_test.scope));
		close_test.active = 0;
		CHECK(xrtAllocationBudgetInfo(close_test.budget, &info));
		EXPECT(status == XUI_ERROR_OUT_OF_MEMORY && info.Rejections == 1 && info.LiveBytes == 0 && info.LiveCount == 0);
	} else EXPECT(status == XUI_OK);
	printf("close callback %s: calls=%d status=%d rejections=%zu\n",
		growth ? "grew incoming 5 to 257" : "replaced away and back, then reopened", close_test.closes, status, info.Rejections);
	EXPECT(close_test.ok && close_test.closes == 1);
	EXPECT(xuiIconPickerGetCategory(picker) == test.source && xuiIconCategoryGetRefCount(test.source) == 2 &&
		xuiIconCategoryGetRefCount(test.incoming) == 1);
	EXPECT(xuiIconPickerGetSelectedId(picker) == test.desc.iSelectedId && xuiIconPickerGetSelectedIcon(picker) == test.selected);
	EXPECT(popup_visible(picker, 1) && xuiGetFocusWidget(test.context) == xuiIconPickerGetViewportWidget(picker));
	CHECK(xuiPopupSetChange(popup, NULL, NULL) == XUI_OK);
cleanup:
	if (close_test.active) (void)xrtAllocationBudgetLeave(&close_test.scope);
	if (test.context) xuiDestroy(test.context);
	if (close_test.budget) xrtAllocationBudgetFree(close_test.budget);
	return failed;
}

static int repeated_replacement(void)
{
	fixture_t test = {0};
	xui_widget picker = NULL;
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	int failed = 0;
	CHECK(setup(&test, 257));
	CHECK(xuiIconPickerCreate(test.context, &picker, &test.desc) == XUI_OK && picker);
	CHECK(xuiWidgetSetRect(picker, (xui_rect_t){250, 130, 160, 32}) == XUI_OK);
	CHECK(xuiWidgetAddChild(test.root, picker) == XUI_OK && xuiLayout(test.context) == XUI_OK);
	xui_widget viewport = xuiIconPickerGetViewportWidget(picker);
	int widgets = 0;
	for (int i = 0; i < 128; ++i) {
		xui_icon_category source = (i & 1) ? test.incoming : test.source;
		xui_icon_category next = (i & 1) ? test.source : test.incoming;
		CHECK(xuiIconPickerSetSelectedId(picker, 12) == XUI_OK);
		CHECK(xuiIconPickerOpen(picker) == XUI_OK && popup_visible(picker, 1));
		if (i == 0) widgets = widget_count(test.context);
		CHECK(xuiWidgetGetAccessibleNodeCount(viewport) == xuiIconCategoryGetIconCount(source) + 1);
		CHECK(xuiWidgetGetAccessibleNode(viewport, 12, &node) == XUI_OK && (node.iState & XUI_ACCESSIBLE_STATE_SELECTED));
		const uint64_t old_id = node.iId;
		CHECK(xuiIconPickerSetCategory(picker, source) == XUI_OK && xuiIconPickerGetSelectedId(picker) == 12 && popup_visible(picker, 1));
		CHECK(xuiIconPickerSetCategory(picker, next) == XUI_OK && xuiIconPickerGetCategory(picker) == next);
		CHECK(xuiIconPickerGetSelectedId(picker) == XUI_ICON_ID_INVALID && popup_visible(picker, 0));
		CHECK(xuiIconCategoryGetRefCount(source) == 1 && xuiIconCategoryGetRefCount(next) == 2);
		CHECK(xuiIconPickerOpen(picker) == XUI_OK && popup_visible(picker, 1));
		CHECK(xuiWidgetGetAccessibleNode(viewport, 12, &node) == XUI_OK && node.iId != old_id && !(node.iState & XUI_ACCESSIBLE_STATE_SELECTED));
		CHECK(xuiWidgetPerformAccessibleAction(viewport, old_id, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL) == XUI_ERROR_NOT_FOUND);
		CHECK(xuiIconPickerClose(picker) == XUI_OK && popup_visible(picker, 0) && widget_count(test.context) == widgets);
	}
	CHECK(xuiWidgetDestroyChecked(picker) == XUI_OK && xuiIconCategoryGetRefCount(test.source) == 1);
	puts("128 alternating 12/257-icon replacements with overlapping ID 12 and retired virtual IDs");
cleanup:
	if (test.context) xuiDestroy(test.context);
	return failed;
}

int main(void)
{
	int failed = constructor();
	failed |= replacement(0, DAMAGE);
	failed |= replacement(1, DAMAGE);
	failed |= replacement(1, POPUP_DAMAGE);
	failed |= replacement(1, GROWTH);
	failed |= replacement(0, DAMAGE_AFTER_GROWTH);
	failed |= replacement(1, DAMAGE_AFTER_GROWTH);
	failed |= close_reentry(1);
	failed |= close_reentry(0);
	failed |= repeated_replacement();
	return failed;
}
