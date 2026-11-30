#define main xui_tree_reference_main
#include "xui_tree_view_test.c"
#undef main

#include <assert.h>

enum { LIVE, REPLACE, CLEAR, RECURSE, REBIND, DESTROY_TREE, DESTROY_PARENT, DESTROY_CONTEXT, REPLACE_VALUE };
typedef struct adapter_case_t {
	xui_context context;
	xui_widget parent;
	int mode, atNode, done, nodeCalls, recursiveResult, liveMismatch;
	int treeDestroyed, contextDestroyed;
	xvalue* value;
	int valueResult;
} adapter_case_t;

static int adapter_count(xui_widget tree, void* user);
static int adapter_node(xui_widget tree, int index, xui_tree_view_node_t* node, void* user);

static void mutate(xui_widget tree, adapter_case_t* state)
{
	xui_tree_view_node_t node = __xuiTreeViewTestNode(700, -1);
	if (state->done) return;
	state->done = 1;
	switch (state->mode) {
	case REPLACE: (void)xuiTreeViewSetNodes(tree, &node, 1); break;
	case CLEAR: (void)xuiTreeViewClear(tree); break;
	case REPLACE_VALUE: state->valueResult = xuiTreeViewSetNodeValue(tree, 50, state->value); break;
	case RECURSE: state->recursiveResult = xuiTreeViewRefreshAdapter(tree); break;
	case REBIND: state->recursiveResult = xuiTreeViewSetAdapter(tree, NULL, NULL, NULL); break;
	case DESTROY_TREE:
		state->treeDestroyed = 1;
		xuiWidgetDestroy(tree);
		break;
	case DESTROY_PARENT:
		state->treeDestroyed = 1;
		xuiWidgetDestroy(state->parent);
		state->parent = NULL;
		break;
	case DESTROY_CONTEXT:
		state->treeDestroyed = state->contextDestroyed = 1;
		xuiDestroy(state->context);
		break;
	default: break;
	}
}

static int adapter_count(xui_widget tree, void* user)
{
	adapter_case_t* state = (adapter_case_t*)user;
	if (!state->atNode) mutate(tree, state);
	return 2;
}

static int adapter_node(xui_widget tree, int index, xui_tree_view_node_t* node, void* user)
{
	adapter_case_t* state = (adapter_case_t*)user;
	++state->nodeCalls;
	if (state->mode == LIVE && (xuiTreeViewGetNodeCount(tree) != 1 ||
		xuiTreeViewGetNodeById(tree, 50) == NULL)) ++state->liveMismatch;
	if (state->atNode) mutate(tree, state);
	*node = __xuiTreeViewTestNode(100 + index, -1);
	return XUI_OK;
}

static int run_case(int mode, int atNode)
{
	xui_test_proxy_state_t proxy;
	adapter_case_t state = {0};
	xui_widget tree = NULL;
	xui_tree_view_node_t old = __xuiTreeViewTestNode(50, -1);
	xvalue* current = NULL;
	int iFailed = 0, result;
	xuiTestProxyInit(&proxy);
	state.mode = mode;
	state.atNode = atNode;
	XUI_TEST_CHECK(xuiCreate(&state.context) == XUI_OK &&
		xuiSetProxy(state.context, &proxy.tProxy) == XUI_OK &&
		xuiWidgetCreate(state.context, &state.parent) == XUI_OK &&
		xuiTreeViewCreate(state.context, &tree, NULL) == XUI_OK, "adapter fixture");
	(void)xuiSetRootWidget(state.context, state.parent);
	(void)xuiWidgetAddChild(state.parent, tree);
	XUI_TEST_CHECK(xuiTreeViewSetNodes(tree, &old, 1) == XUI_OK, "adapter seed");
	if (mode == REPLACE_VALUE) {
		state.value = xrtValueInt(42);
		XUI_TEST_CHECK(state.value != NULL, "adapter reentry value fixture");
	}
	result = xuiTreeViewSetAdapter(tree, adapter_count, adapter_node, &state);
	if (mode == LIVE || mode == RECURSE || mode == REBIND) {
		XUI_TEST_CHECK(result == XUI_OK && xuiTreeViewGetNodeCount(tree) == 2 &&
			xuiTreeViewGetNodeById(tree, 100) != NULL && xuiTreeViewGetNodeById(tree, 101) != NULL,
			"adapter final transaction");
		XUI_TEST_CHECK(state.liveMismatch == 0, "onNode observed a partially replaced live tree");
		if (mode != LIVE) XUI_TEST_CHECK(state.recursiveResult == XUI_ERROR_INVALID_STATE,
			"recursive adapter refresh/rebind was not rejected");
	} else {
		XUI_TEST_CHECK(result == XUI_ERROR_INVALID_STATE, "invalidated adapter transaction committed");
		XUI_TEST_CHECK(state.nodeCalls == atNode, "adapter continued callbacks after invalidation");
		if (mode == REPLACE) XUI_TEST_CHECK(xuiTreeViewGetNodeCount(tree) == 1 &&
			xuiTreeViewGetNodeById(tree, 700) != NULL, "adapter overwrote callback replacement");
		if (mode == CLEAR) XUI_TEST_CHECK(xuiTreeViewGetNodeCount(tree) == 0, "adapter overwrote callback clear");
		if (mode == REPLACE_VALUE) XUI_TEST_CHECK(state.valueResult == XUI_OK &&
			xuiTreeViewGetNodeValue(tree, 50, &current) == XUI_OK && current == state.value,
			"adapter overwrote callback node value");
	}
cleanup:
	xrtValueRelease(current);
	xrtValueRelease(state.value);
	if (state.context != NULL && !state.contextDestroyed) xuiDestroy(state.context);
	if (!iFailed) printf("adapter case mode=%d atNode=%d passed\n", mode, atNode);
	return !iFailed;
}

enum owner_edge { COUNT_HOLD, COUNT_DROP, FIRST_NODE_HOLD, FIRST_NODE_DROP, LAST_NODE_DROP };
typedef struct adapter_owner_t {
	xui_widget tree;
	size_t refs;
	int isNode, armed, holdCalls, dropCalls, countCalls, nodeCalls;
	int targetHold, targetDrop, mutation;
} adapter_owner_t;

static void owner_replace(adapter_owner_t* state)
{
	xui_tree_view_node_t replacement = __xuiTreeViewTestNode(700, -1);
	state->mutation = xuiTreeViewSetNodes(state->tree, &replacement, 1);
}

static bool owner_hold(const void* identity)
{
	adapter_owner_t* state = (adapter_owner_t*)identity;
	++state->refs;
	if (state->armed && ++state->holdCalls == state->targetHold) owner_replace(state);
	return true;
}

static bool owner_drop(const void* identity)
{
	adapter_owner_t* state = (adapter_owner_t*)identity;
	assert(state->refs > 1);
	--state->refs;
	if (state->armed && ++state->dropCalls == state->targetDrop) owner_replace(state);
	return true;
}

static bool owner_refs(const void* identity, size_t* count)
{
	*count = ((const adapter_owner_t*)identity)->refs;
	return true;
}

static bool owner_trace(const void* identity, xrtownershipvisitor visit, void* user)
{
	(void)identity; (void)visit; (void)user;
	return true;
}

static int owned_count(xui_widget tree, void* user)
{
	adapter_owner_t* state = user;
	assert(tree == state->tree && !state->isNode && state->refs == 3);
	++state->countCalls;
	return 2;
}

static int owned_node(xui_widget tree, int index, xui_tree_view_node_output_t* node, void* user)
{
	adapter_owner_t* state = user;
	assert(tree == state->tree && state->isNode && state->refs == 3);
	++state->nodeCalls;
	node->iId = 100 + index;
	return xuiTreeViewNodeOutputSetText(node, XRT_STR_LITERAL("owned node"));
}

static int run_owner_edge(enum owner_edge edge)
{
	static const xrtownershipops ops = {owner_refs, owner_trace};
	xui_test_proxy_state_t proxy;
	xui_context context = NULL;
	adapter_owner_t count = {.refs = 1, .mutation = XUI_ERROR_INVALID_STATE};
	adapter_owner_t node = {.refs = 1, .isNode = 1, .mutation = XUI_ERROR_INVALID_STATE};
	const xui_callback_owner_t countOwner = {{&count, &ops}, owner_hold, owner_drop};
	const xui_callback_owner_t nodeOwner = {{&node, &ops}, owner_hold, owner_drop};
	int iFailed = 0, result;
	xuiTestProxyInit(&proxy);
	XUI_TEST_CHECK(xuiCreate(&context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK &&
		xuiTreeViewCreate(context, &count.tree, NULL) == XUI_OK, "owned adapter fixture");
	node.tree = count.tree;
	XUI_TEST_CHECK(xuiTreeViewSetAdapterOwned(count.tree, owned_count, &count, &countOwner,
		owned_node, &node, &nodeOwner) == XUI_OK && count.refs == 2 && node.refs == 2,
		"initial owned adapter registration");
	count.countCalls = node.nodeCalls = 0;
	count.targetHold = edge == COUNT_HOLD;
	count.targetDrop = edge == COUNT_DROP;
	node.targetHold = edge == FIRST_NODE_HOLD;
	node.targetDrop = edge == FIRST_NODE_DROP ? 1 : edge == LAST_NODE_DROP ? 2 : 0;
	count.armed = node.armed = 1;
	result = xuiTreeViewRefreshAdapter(count.tree);
	count.armed = node.armed = 0;
	XUI_TEST_CHECK((edge <= COUNT_DROP ? count : node).mutation == XUI_OK, "owner changed live tree");
	XUI_TEST_CHECK(result == XUI_ERROR_INVALID_STATE && xuiTreeViewGetNodeCount(count.tree) == 1 &&
		xuiTreeViewGetNodeById(count.tree, 700) != NULL, "stale owned read cannot publish");
	XUI_TEST_CHECK(count.countCalls == (edge != COUNT_HOLD) &&
		node.nodeCalls == (edge == LAST_NODE_DROP ? 2 : edge == FIRST_NODE_DROP ? 1 : 0),
		"no provider reads after an owner hook invalidates the tree");
	XUI_TEST_CHECK(count.refs == 2 && node.refs == 2 && xuiTreeViewRefreshAdapter(count.tree) == XUI_OK &&
		xuiTreeViewGetNodeCount(count.tree) == 2 && xuiTreeViewGetNodeById(count.tree, 101) != NULL,
		"snapshot refs balance and binding can retry");
	XUI_TEST_CHECK(xuiTreeViewSetAdapter(count.tree, NULL, NULL, NULL) == XUI_OK &&
		count.refs == 1 && node.refs == 1, "both binding owners released");
cleanup:
	if (context != NULL) xuiDestroy(context);
	if (iFailed) printf("owned adapter edge=%d\n", edge);
	return !iFailed;
}

int main(void)
{
	int mode, atNode, failed = 0;
	for (mode = LIVE; mode <= REPLACE_VALUE; ++mode) {
		for (atNode = 0; atNode < 2; ++atNode) {
			failed |= !run_case(mode, atNode);
		}
	}
	for (mode = COUNT_HOLD; mode <= LAST_NODE_DROP; ++mode) {
		failed |= !run_owner_edge((enum owner_edge)mode);
	}
	if (failed) return 1;
	puts("xui_tree_adapter_lifetime_test: 18 raw and 5 owned reentry cases passed");
	return 0;
}
