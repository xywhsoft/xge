#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "xui_test_proxy.h"

#define CHECK(expr) do { if ( !(expr) ) { fprintf(stderr, "line %d: %s\n", __LINE__, #expr); exit(2); } } while ( 0 )
#define OK(expr) CHECK((expr) == XUI_OK)
#define EXPECT(expr) do { if ( !(expr) ) { fprintf(stderr, "line %d: %s\n", __LINE__, #expr); ++regressions; } } while ( 0 )
#define COUNT(arr) ((int)(sizeof(arr) / sizeof(*(arr))))

enum { LABEL = 1, BINDING, ADMISSION, RESIZE, RESIZE_AFTER_COPY };
typedef unsigned (*fault_proc)(unsigned, void (*)(void));
static fault_proc fault;
static unsigned (*live_labels)(void);
static xui_context context;
static xui_widget cascader, panel, popup;
static int regressions;

static const xui_cascader_item_t initial[] = {
	{"Original branch", 1, -1, 0, NULL},
	{"Original selected", 11, 0, XUI_CASCADER_ITEM_LEAF, NULL},
	{"Original hovered", 12, 0, XUI_CASCADER_ITEM_LEAF, NULL}
};
static const int initial_path[] = {1, 11};
static const xui_cascader_item_t incoming[] = {
	{"Round51 owned first", 21, -1, XUI_CASCADER_ITEM_LEAF, NULL},
	{"Round51 owned second", 22, -1, XUI_CASCADER_ITEM_LEAF, NULL}
};

static xui_accessible_node_t node(int index)
{
	xui_accessible_node_t result = {.iSize = sizeof(result)};
	OK(xuiWidgetGetAccessibleNode(panel, index, &result));
	return result;
}

static uint64_t observed_row;

static void observe_resize(void)
{
	observed_row = node(1).iId;
}

static void constructor_failures(void)
{
	xui_cascader_desc_t desc = {.iSize = sizeof(desc), .arrItems = incoming, .iItemCount = COUNT(incoming)};
	xui_widget widget = NULL;
	OK(xuiCascaderCreate(context, &widget, &desc));
	CHECK(live_labels() == COUNT(incoming));
	OK(xuiWidgetDestroyChecked(widget));
	CHECK(live_labels() == 0);
	const unsigned failures[] = {LABEL, RESIZE_AFTER_COPY, LABEL};
	for ( int i = 0; i < COUNT(failures); ++i ) {
		fault(failures[i], NULL);
		CHECK(xuiCascaderCreate(context, &widget, &desc) == XUI_ERROR_OUT_OF_MEMORY);
		CHECK(widget == NULL && fault(0, NULL) == 1 && live_labels() == 0);
	}
	OK(xuiCascaderCreate(context, &widget, &desc));
	CHECK(live_labels() == COUNT(incoming));
	OK(xuiWidgetDestroyChecked(widget));
	CHECK(live_labels() == 0);
	puts("constructor: label and later resize OOM leave NULL output, free copies, and permit retry");
}

typedef struct callback_state_t {
	size_t refs;
	int holds, drops, calls, leaf;
	unsigned arm;
} callback_state_t;

static bool count_refs(const void* data, size_t* count)
{
	*count = ((const callback_state_t*)data)->refs;
	return true;
}

static bool trace_refs(const void* data, xrtownershipvisitor visit, void* user)
{
	(void)data;
	(void)visit;
	(void)user;
	return true;
}

static bool hold(const void* data)
{
	callback_state_t* state = (callback_state_t*)data;
	++state->refs;
	++state->holds;
	if ( state->arm ) fault(state->arm, NULL);
	return true;
}

static bool drop(const void* data)
{
	callback_state_t* state = (callback_state_t*)data;
	CHECK(state->refs > 1);
	--state->refs;
	++state->drops;
	return true;
}

static void changed(xui_widget widget, int leaf, const int* path, int depth, void* user)
{
	callback_state_t* state = user;
	CHECK(widget == cascader && state->refs > 1 && depth > 0 && path != NULL);
	state->leaf = leaf;
	++state->calls;
}

static void replacement_failures(void)
{
	static const xrtownershipops ops = {count_refs, trace_refs};
	xui_cascader_desc_t desc = {.iSize = sizeof(desc), .arrItems = initial, .iItemCount = COUNT(initial),
		.arrSelectedValues = initial_path, .iSelectedDepth = COUNT(initial_path), .fColumnWidth = 100};
	callback_state_t original = {.refs = 1, .arm = BINDING}, denied = {.refs = 1, .arm = ADMISSION};
	xui_callback_owner_t original_owner = {{&original, &ops}, hold, drop};
	xui_callback_owner_t denied_owner = {{&denied, &ops}, hold, drop};
	xui_widget root;
	OK(xuiWidgetCreate(context, &root));
	OK(xuiWidgetSetRect(root, (xui_rect_t){0, 0, 500, 320}));
	OK(xuiSetRootWidget(context, root));
	OK(xuiCascaderCreate(context, &cascader, &desc));
	OK(xuiWidgetSetRect(cascader, (xui_rect_t){24, 24, 180, 30}));
	OK(xuiWidgetAddChild(root, cascader));
	CHECK(xuiCascaderSetChangeOwned(cascader, changed, &original, &original_owner) == XUI_ERROR_OUT_OF_MEMORY);
	CHECK(fault(0, NULL) == 1 && original.refs == 1 && original.holds == 1 && original.drops == 1);
	original.arm = 0;
	OK(xuiCascaderSetChangeOwned(cascader, changed, &original, &original_owner));
	OK(xuiCascaderOpen(cascader));
	OK(xuiLayout(context));
	OK(xuiDispatchPendingEvents(context));
	panel = xuiCascaderGetPanelWidget(cascader);
	popup = xuiCascaderGetPopupWidget(cascader);
	CHECK(panel && popup && xuiGetFocusWidget(context) == panel);
	xui_rect_t world = xuiWidgetGetWorldRect(panel);
	xui_rect_t row = xuiCascaderGetItemRect(cascader, 1, 2);
	CHECK(row.fW > 0 && row.fH > 0);
	OK(xuiInputPointerMove(context, (int)(world.fX + row.fX + 8), (int)(world.fY + row.fY + 8), 0));
	OK(xuiDispatchPendingEvents(context));
	CHECK(node(2).iState & XUI_ACCESSIBLE_STATE_SELECTED);
	CHECK(node(3).iState & XUI_ACCESSIBLE_STATE_FOCUSED);
	uint64_t ids[] = {node(1).iId, node(2).iId, node(3).iId};
	int change_count = xuiCascaderGetChangeCount(cascader);
	xui_rect_t bounds = xuiPopupGetPopupRect(popup);
	char display[512];
	snprintf(display, sizeof(display), "%s", xuiCascaderGetSelectedText(cascader));

	CHECK(xuiCascaderSetChangeOwned(cascader, changed, &denied, &denied_owner) == XUI_ERROR_INVALID_STATE);
	CHECK(fault(0, NULL) == 1 && original.refs == 2 && original.drops == 1 &&
	      denied.refs == 1 && denied.holds == 1 && denied.drops == 1);
	puts("owned callback: allocation and admission failures balance holds and keep the old callback");

	const unsigned failures[] = {LABEL, RESIZE};
	for ( int attempt = 0; attempt < COUNT(failures); ++attempt ) {
		unsigned mode = failures[attempt];
		fault(mode, mode == RESIZE ? observe_resize : NULL);
		CHECK(xuiCascaderSetItems(cascader, incoming, COUNT(incoming)) == XUI_ERROR_OUT_OF_MEMORY);
		CHECK(fault(0, NULL) == 1 && live_labels() == 0);
		CHECK(xuiCascaderIsOpen(cascader) && xuiGetFocusWidget(context) == panel);
		CHECK(xuiCascaderGetItemCount(cascader) == COUNT(initial) && xuiCascaderGetSelectedLeaf(cascader) == 1);
		CHECK(strcmp(xuiCascaderGetItem(cascader, 2)->sText, initial[2].sText) == 0);
		CHECK(strcmp(xuiCascaderGetSelectedText(cascader), display) == 0);
		CHECK(xuiCascaderGetChangeCount(cascader) == change_count && original.calls == 0 && denied.calls == 0);
		CHECK(node(2).iState & XUI_ACCESSIBLE_STATE_SELECTED);
		CHECK(node(3).iState & XUI_ACCESSIBLE_STATE_FOCUSED);
		xui_rect_t after = xuiPopupGetPopupRect(popup);
		CHECK(after.fX == bounds.fX && after.fY == bounds.fY && after.fW == bounds.fW && after.fH == bounds.fH);
		for ( int i = 0; i < COUNT(ids); ++i ) EXPECT(node(i + 1).iId == ids[i]);
	}
	EXPECT(observed_row == ids[0]);
	int old_focus_action = xuiWidgetPerformAccessibleAction(panel, ids[2], XUI_ACCESSIBLE_ACTION_FOCUS, NULL);
	EXPECT(old_focus_action == XUI_OK);
	puts("replacement rejection: checked old IDs, geometry, hover, selection and label cleanup");

	OK(xuiInputKeyDown(context, XUI_KEY_ENTER, 0));
	OK(xuiInputKeyUp(context, XUI_KEY_ENTER, 0));
	OK(xuiDispatchPendingEvents(context));
	CHECK(!xuiCascaderIsOpen(cascader) && original.calls == 1 && original.leaf == 2 && denied.calls == 0);
	OK(xuiCascaderOpen(cascader));
	uint64_t reopened = node(1).iId;
	CHECK(reopened != ids[0]);
	OK(xuiCascaderSetItems(cascader, incoming, COUNT(incoming)));
	CHECK(live_labels() == COUNT(incoming) && node(1).iId != reopened && node(1).iId != observed_row);
	CHECK(xuiCascaderGetSelectedLeaf(cascader) == -1 && !strcmp(node(1).sName, incoming[0].sText));
	CHECK(xuiWidgetPerformAccessibleAction(panel, reopened, XUI_ACCESSIBLE_ACTION_FOCUS, NULL) == XUI_ERROR_NOT_FOUND);
	OK(xuiWidgetDestroyChecked(cascader));
	CHECK(live_labels() == 0 && original.refs == 1 && original.holds == original.drops && denied.refs == 1);
}

int main(void)
{
	HMODULE module = GetModuleHandleW(L"xge.dll");
	CHECK(module != NULL);
	fault = (fault_proc)GetProcAddress(module, "xuiCascaderTestFault");
	live_labels = (unsigned (*)(void))GetProcAddress(module, "xuiCascaderTestLiveLabels");
	CHECK(fault != NULL && live_labels != NULL);
	static xui_test_proxy_state_t proxy;
	xuiTestProxyInit(&proxy);
	OK(xuiCreate(&context));
	OK(xuiSetProxy(context, &proxy.tProxy));
	OK(xuiInputViewport(context, 500, 320));
	constructor_failures();
	replacement_failures();
	OK(xuiDestroyChecked(context));
	printf("Cascader round 51: %d regressions\n", regressions);
	return regressions != 0;
}
