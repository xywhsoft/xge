#include "xui.h"

#include <stdio.h>
#include <string.h>

#define CHECK(expr, message) do { \
	if ( !(expr) ) { fprintf(stderr, "%s: %s\n", test->name, message); goto cleanup; } \
} while (0)

enum { SELECTED = 10, BRANCH = 20, FOCUSED = 30, DECOY = 40, COUNT = 12 };

typedef struct adapter_t {
	const xui_tree_view_node_t* nodes;
	int count;
} adapter_t;

typedef enum focus_state_t { RETAINED, HIDDEN, DISABLED, REMOVED } focus_state_t;

typedef struct test_t {
	const char* name;
	focus_state_t focus;
	int initial_selection;
	int retain_selection;
} test_t;

static int get_count(xui_widget tree, void* user)
{
	(void)tree;
	return ((adapter_t*)user)->count;
}

static int get_node(xui_widget tree, int index, xui_tree_view_node_t* node, void* user)
{
	(void)tree;
	*node = ((adapter_t*)user)->nodes[index];
	return XUI_OK;
}

static xui_tree_view_node_t make_node(int id, int parent, int expanded)
{
	return (xui_tree_view_node_t){.iId = id, .iParent = parent, .sText = "Item",
		.bEnabled = 1, .bExpanded = expanded, .bCheckReserved = 1};
}

static int click_child_checkbox(xui_context context, xui_widget tree)
{
	xui_rect_t row = xuiTreeViewGetItemRect(tree, xuiTreeViewGetVisibleIndexOfId(tree, FOCUSED));
	xui_rect_t world = xuiWidgetGetWorldRect(tree);
	float x = world.fX + row.fX + 48; /* Checkbox center for the fixture's 18px indent. */
	float y = world.fY + row.fY + row.fH / 2;
	int left = XUI_POINTER_BUTTON_LEFT;
	return xuiInputPointerDown(context, x, y, left, left) == XUI_OK &&
		xuiDispatchPendingEvents(context) == XUI_OK &&
		xuiInputPointerUp(context, x, y, left, 0) == XUI_OK &&
		xuiDispatchPendingEvents(context) == XUI_OK;
}

static int press_space(xui_context context)
{
	return xuiInputKeyDown(context, XUI_KEY_SPACE, 0) == XUI_OK &&
		xuiDispatchPendingEvents(context) == XUI_OK &&
		xuiInputKeyUp(context, XUI_KEY_SPACE, 0) == XUI_OK &&
		xuiDispatchPendingEvents(context) == XUI_OK;
}

static int check_refresh(const test_t* test)
{
	xui_tree_view_node_t before[COUNT] = {make_node(SELECTED, -1, 0),
		make_node(BRANCH, -1, 1), make_node(FOCUSED, BRANCH, 0), make_node(DECOY, -1, 0)};
	xui_tree_view_node_t after[COUNT];
	adapter_t adapter = {before, COUNT};
	xui_context context = NULL;
	xui_widget root = NULL;
	xui_widget tree = NULL;
	const int initial_selection = test->initial_selection ? SELECTED : -1;
	const int expected_selection = test->retain_selection ? SELECTED : -1;
	const int expected_focus = test->focus == RETAINED ? FOCUSED : expected_selection;
	int count = 0;
	int pass = 0;

	for ( int i = 4; i < COUNT; ++i ) before[i] = make_node(100 + i, -1, 0);
	/* Move the focused child to a different index and give its old index to another row. */
	after[count++] = before[3];
	after[count++] = before[4];
	if ( test->retain_selection ) after[count++] = before[0];
	after[count] = before[1];
	after[count++].bExpanded = test->focus != HIDDEN;
	if ( test->focus != REMOVED ) {
		after[count] = before[2];
		after[count++].bEnabled = test->focus != DISABLED;
	}
	for ( int i = 5; i < COUNT; ++i ) after[count++] = before[i];

	CHECK(xuiCreate(&context) == XUI_OK && xuiInputViewport(context, 320, 220) == XUI_OK &&
		xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK &&
		xuiTreeViewCreate(context, &tree, NULL) == XUI_OK && xuiWidgetAddChild(root, tree) == XUI_OK &&
		xuiWidgetSetRect(tree, (xui_rect_t){10, 10, 260, 150}) == XUI_OK &&
		xuiTreeViewSetMetrics(tree, 20, 18, 8, 1) == XUI_OK &&
		xuiTreeViewSetAdapter(tree, get_count, get_node, &adapter) == XUI_OK && xuiLayout(context) == XUI_OK &&
		xuiTreeViewSetSelected(tree, initial_selection) == XUI_OK && click_child_checkbox(context, tree),
		"set selection and click a separate checkbox to give its row keyboard focus");
	CHECK(xuiGetFocusWidget(context) == tree && xuiTreeViewGetFocusIndex(tree) == 2 &&
		xuiTreeViewGetSelected(tree) == initial_selection && xuiTreeViewGetNodeChecked(tree, FOCUSED) &&
		xuiTreeViewSetScroll(tree, 12) == XUI_OK && xuiTreeViewGetScroll(tree) == 12,
		"fixture has independent focus, checkbox state, and nonzero scroll");
	const int notices = xuiTreeViewGetSelectCount(tree);

	adapter = (adapter_t){after, count};
	CHECK(xuiTreeViewRefreshAdapter(tree) == XUI_OK && xuiLayout(context) == XUI_OK &&
		xuiTreeViewGetNodeCount(tree) == count && xuiTreeViewGetVisibleNodeId(tree, 0) == DECOY &&
		xuiTreeViewGetSelected(tree) == expected_selection && xuiTreeViewGetScroll(tree) == 12 &&
		xuiGetFocusWidget(context) == tree && xuiTreeViewGetSelectCount(tree) == notices,
		"adapter commits its rows and preserves valid selection, scroll and widget focus without a select callback");
	const int focus_index = xuiTreeViewGetFocusIndex(tree);
	const int focus_id = xuiTreeViewGetVisibleNodeId(tree, focus_index);
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	int node_index = expected_focus >= 0 ? xuiTreeViewFindNode(tree, expected_focus) + 1 : 0;
	CHECK(xuiWidgetGetAccessibleNode(tree, node_index, &node) == XUI_OK && press_space(context),
		"query accessible focus and apply the next keyboard action");
	int toggled = -1;
	for ( int i = 0; i < count; ++i ) {
		if ( !xuiTreeViewGetNodeChecked(tree, after[i].iId) ) continue;
		CHECK(toggled < 0, "Space toggles at most one checkbox");
		toggled = after[i].iId;
	}
	printf("%s: selected=%d focused=%d (row %d) Space toggled=%d\n",
		test->name, expected_selection, focus_id, focus_index, toggled);
	CHECK(focus_id == expected_focus && toggled == expected_focus &&
		(node.iState & XUI_ACCESSIBLE_STATE_FOCUSED) != 0,
		"refresh must retain a visible enabled focus ID independently of selection, or fall back to selection");
	CHECK(xuiTreeViewGetSelected(tree) == expected_selection && xuiTreeViewGetSelectCount(tree) == notices,
		"Space changes only the focused checkbox, not row selection");
	pass = 1;

cleanup:
	if ( context != NULL && xuiDestroyChecked(context) != XUI_OK ) pass = 0;
	return pass;
}

int main(int argc, char** argv)
{
	static const test_t tests[] = {
		{"reorder", RETAINED, 1, 1},
		{"selection-removed", RETAINED, 1, 0},
		{"no-selection", RETAINED, 0, 0},
		{"focus-hidden", HIDDEN, 1, 1},
		{"focus-disabled", DISABLED, 1, 1},
		{"focus-removed", REMOVED, 1, 1},
		{"both-removed", REMOVED, 1, 0},
	};
	int pass = 1;
	int count = 0;
	for ( size_t i = 0; i < sizeof(tests) / sizeof(*tests); ++i ) {
		if ( argc == 2 && strcmp(argv[1], tests[i].name) != 0 ) continue;
		pass &= check_refresh(&tests[i]);
		count++;
	}
	return count == 0 || argc > 2 ? 2 : !pass;
}
