#include "xge.h"
#include "xui.h"
#include "src/xui/core/xui_xrt_port.h"
#include "xui_test_recorder.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <float.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_inventory_grid_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

typedef struct xui_inventory_grid_test_state_t {
	size_t iCallbackRefs;
	size_t iPeakCallbackRefs;
	int iSelects;
	int iLastSelect;
	int iActivates;
	int iLastActivate;
	int iContexts;
	int iLastContext;
	int iDrags;
	int iLastDrag;
	int iDrops;
	int iDropCalls;
	int iDropAccept;
	int iLastDropFrom;
	int iLastDropTo;
	int iLastDropMode;
	int iSplits;
	int iLastSplitSlot;
	int iLastSplitCount;
	int iTooltips;
	int iLastTooltipSlot;
	int iRenders;
	int iAnimationRenders;
	int iAnimationSlot;
	uint32_t iAnimationFlags;
	uint32_t iAnimationTint;
} xui_inventory_grid_test_state_t;

static bool __xuiInventoryGridTestCallbackCount(const void* raw, size_t* count)
{
	*count = ((const xui_inventory_grid_test_state_t*)raw)->iCallbackRefs;
	return true;
}

static bool __xuiInventoryGridTestCallbackTrace(const void* raw, xrtownershipvisitor visit, void* user)
{
	(void)raw;
	(void)visit;
	(void)user;
	return true;
}

static bool __xuiInventoryGridTestCallbackHold(const void* raw)
{
	xui_inventory_grid_test_state_t* state = (xui_inventory_grid_test_state_t*)raw;
	if ( ++state->iCallbackRefs > state->iPeakCallbackRefs ) state->iPeakCallbackRefs = state->iCallbackRefs;
	return true;
}

static bool __xuiInventoryGridTestCallbackDrop(const void* raw)
{
	--((xui_inventory_grid_test_state_t*)raw)->iCallbackRefs;
	return true;
}

typedef struct inventory_icon_probe {
	xui_widget grid;
	int releases;
	bool verifyClear;
} inventory_icon_probe;

typedef struct inventory_icon_trace {
	const void* first;
	const void* second;
	int visits;
} inventory_icon_trace;

static bool __xuiInventoryVisitIcon(xrtownershipref value, void* user)
{
	inventory_icon_trace* trace = user;
	if ( value.Data == trace->first || value.Data == trace->second ) trace->visits++;
	return true;
}

static int __xuiInventoryIconFinalize(xui_resource_group group, void* payload)
{
	(void)group;
	inventory_icon_probe* probe = *(inventory_icon_probe**)payload;
	probe->releases++;
	if ( probe->verifyClear ) {
		probe->verifyClear = false;
		xui_surface icon = NULL;
		if ( xuiInventoryGridGetSlotIcon(probe->grid, 1, &icon, NULL, NULL) != XUI_OK || icon != NULL ) {
			return XUI_ERROR_INVALID_STATE;
		}
		return xuiInventoryGridSetSlotCount(probe->grid, 1);
	}
	return XUI_OK;
}

static int __xuiInventoryNewTestIcon(xui_resource_group group, inventory_icon_probe* probe, xui_surface* output)
{
	void* payload = NULL;
	int status = xuiSurfaceCreateOwned(group, sizeof(probe), __xuiInventoryIconFinalize, output, &payload);
	if ( status == XUI_OK ) *(inventory_icon_probe**)payload = probe;
	return status;
}

static int __xuiInventoryCheckOwnedIcons(void)
{
	static const xrtownershipops ops = {__xuiInventoryGridTestCallbackCount, __xuiInventoryGridTestCallbackTrace};
	xui_inventory_grid_test_state_t state = {.iCallbackRefs = 1};
	const xui_callback_owner_t owner = {{&state, &ops}, __xuiInventoryGridTestCallbackHold, __xuiInventoryGridTestCallbackDrop};
	xui_test_recorder_t backend;
	xuiTestRecorderInit(&backend);
	xui_resource_group group = NULL;
	xui_test_recorder_t other;
	xuiTestRecorderInit(&other);
	xui_resource_group otherGroup = NULL;
	xui_context ui = NULL;
	xui_surface first = NULL, second = NULL;
	inventory_icon_probe probe = {0};
	int iFailed = 0;
	XUI_TEST_CHECK(xuiTestGroupCreate(&backend.hooks, &owner, &group) == XUI_OK, "create icon owner group");
	xui_context_desc_t config = {.iSize=sizeof(config), .iSystemFontPolicy=XUI_SYSTEM_FONT_DISABLED};
	XUI_TEST_CHECK(xuiTestGroupContext(group, &config, &ui) == XUI_OK, "create owned icon context");
	XUI_TEST_CHECK(__xuiInventoryNewTestIcon(group, &probe, &first) == XUI_OK &&
		__xuiInventoryNewTestIcon(group, &probe, &second) == XUI_OK, "create independently owned icons");
	xui_inventory_slot_t slots[2] = {{.iSize=sizeof(slots[0]),.pIcon=first},
		{.iSize=sizeof(slots[0]),.pIcon=second}};
	xui_inventory_grid_desc_t desc = {.iSize=sizeof(desc),.iSlotCount=2,.arrSlots=slots};
	XUI_TEST_CHECK(xuiInventoryGridCreate(ui, &probe.grid, &desc) == XUI_OK, "descriptor retains each icon");
	inventory_icon_trace trace = {xuiSurfaceOwnership(first).Data, xuiSurfaceOwnership(second).Data, 0};
	XUI_TEST_CHECK(xuiContextTraceOwnership(ui, __xuiInventoryVisitIcon, &trace) && trace.visits == 2,
		"ownership graph sees both slots");
	XUI_TEST_CHECK(xuiSurfaceReleaseChecked(first) == XUI_OK, "drop first caller icon reference");
	first = NULL;
	XUI_TEST_CHECK(xuiSurfaceReleaseChecked(second) == XUI_OK, "drop second caller icon reference");
	second = NULL;
	XUI_TEST_CHECK(probe.releases == 0, "grid keeps icons after caller drops");

#if defined(XRT_FEATURE_MEMORY_DEBUG)
	XUI_TEST_CHECK(xrtMemDebugEnabled() || xrtMemDebugEnable(true), "enable icon allocation fault injection");
	XUI_TEST_CHECK(xrtMemDebugFailAfter(0), "reject clear-all icon retirement storage");
	int status = xuiInventoryGridClearAll(probe.grid);
	xrtMemDebugFailClear();
	XUI_TEST_CHECK(status == XUI_ERROR_OUT_OF_MEMORY && probe.releases == 0 &&
		xuiInventoryGridGetSlotCount(probe.grid) == 2, "failed clear retains all icons");
	xrtClearError();
#endif
	probe.verifyClear = true;
	XUI_TEST_CHECK(xuiInventoryGridClearAll(probe.grid) == XUI_OK && probe.releases == 2 &&
		xuiInventoryGridGetSlotCount(probe.grid) == 1, "icon finalizer observes committed clear and can resize");
	XUI_TEST_CHECK(xuiTestGroupCreate(&other.hooks, &owner, &otherGroup) == XUI_OK &&
		__xuiInventoryNewTestIcon(otherGroup, &probe, &second) == XUI_OK, "create mismatched group icon");
	XUI_TEST_CHECK(xuiInventoryGridSetSlotIcon(probe.grid, 0, second, (xui_rect_t){0}, 0) == XUI_ERROR_INVALID_ARGUMENT,
		"reject an icon from another owned group");
	xui_animation_object_t* animation = (xui_animation_object_t*)0x1234;
	XUI_TEST_CHECK(xuiInventoryGridSetSlotAnimation(probe.grid, 0, animation, 11, 1.5f, 0) == XUI_OK,
		"set a caller-supplied native animation");
	xui_inventory_slot_desc_t slot = {.iSize=sizeof(slot), .tSettings={.iItemId=47,.iCount=2},
		.sText="Original",.sHotkey="F1",.iAnimationFlags=8,.fAnimationScale=1.25f,
		.iAnimationTint=XUI_COLOR_RGBA(20, 40, 60, 255)};
	XUI_TEST_CHECK(xuiInventoryGridSetSlotDescriptor(probe.grid, 0, &slot) == XUI_OK,
		"commit combined slot descriptor");
	XUI_TEST_CHECK(xuiInventoryGridGetSlotAnimation(probe.grid, 0, NULL, NULL, NULL) == animation,
		"descriptor edits preserve raw animation objects");
	slot.pIcon = second;
	slot.sText = "Foreign icon";
	slot.tSettings.iItemId = 99;
	slot.iAnimationFlags = 19;
	XUI_TEST_CHECK(xuiInventoryGridSetSlotDescriptor(probe.grid, 0, &slot) == XUI_ERROR_INVALID_ARGUMENT,
		"reject a complete descriptor with a foreign icon");
	xrtClearError();
	slot.pIcon = NULL;
	slot.fAnimationScale = NAN;
	XUI_TEST_CHECK(xuiInventoryGridSetSlotDescriptor(probe.grid, 0, &slot) == XUI_ERROR_INVALID_ARGUMENT,
		"reject invalid animation geometry before changing the slot");
	xui_inventory_slot_desc_t snapshot = {.iSize=1,.tSettings={.iItemId=90}};
	XUI_TEST_CHECK(xuiInventoryGridGetSlotDescriptor(probe.grid, 0, &snapshot) == XUI_ERROR_INVALID_ARGUMENT &&
		snapshot.tSettings.iItemId == 90, "short output descriptor is untouched");
	snapshot.iSize = sizeof(snapshot);
	XUI_TEST_CHECK(xuiInventoryGridGetSlotDescriptor(probe.grid, 0, &snapshot) == XUI_OK &&
		snapshot.tSettings.iItemId == 47 && snapshot.tSettings.iCount == 2 &&
		strcmp(snapshot.sText, "Original") == 0 && strcmp(snapshot.sHotkey, "F1") == 0 &&
		snapshot.pIcon == NULL && snapshot.iAnimationFlags == 8 && snapshot.fAnimationScale == 1.25f &&
		snapshot.iAnimationTint == XUI_COLOR_RGBA(20, 40, 60, 255), "invalid descriptors leave every field unchanged");
	XUI_TEST_CHECK(xuiSurfaceReleaseChecked(second) == XUI_OK && probe.releases == 3, "foreign icon was not retained");
	second = NULL;
	XUI_TEST_CHECK(xuiInventoryGridSetSlotCount(probe.grid, 100000) == XUI_OK, "large grid grows without owner recursion");
	XUI_TEST_CHECK(__xuiInventoryNewTestIcon(group, &probe, &first) == XUI_OK,
		"create the last icon in the large grid");
	slot.pIcon = first;
	slot.fAnimationScale = 1.0f;
	XUI_TEST_CHECK(xuiInventoryGridSetSlotDescriptor(probe.grid, 99999, &slot) == XUI_OK,
		"install last icon by descriptor in large grid");
	XUI_TEST_CHECK(xuiSurfaceReleaseChecked(first) == XUI_OK, "drop last caller icon reference");
	first = NULL;
	XUI_TEST_CHECK(xuiWidgetDestroyChecked(probe.grid) == XUI_OK && probe.releases == 4, "destroy large owned grid on bounded stack");

cleanup:
	if ( first != NULL ) (void)xuiSurfaceReleaseChecked(first);
	if ( second != NULL ) (void)xuiSurfaceReleaseChecked(second);
	if ( ui != NULL ) (void)xuiDestroyChecked(ui);
	if ( group != NULL ) (void)xuiInternalGroupReleaseChecked(group);
	if ( otherGroup != NULL ) (void)xuiInternalGroupReleaseChecked(otherGroup);
	return !iFailed && state.iCallbackRefs == 1;
}

typedef struct inventory_painter_probe_t {
	xui_widget grid;
	xui_callback_owner_t owner;
	size_t references;
	int holds;
	int calls;
	bool withdrawOnHold;
	bool installOnDrop;
	bool detachOnDraw;
	bool failDrop;
} inventory_painter_probe_t;

static bool __xuiInventoryPainterCount(const void* data, size_t* count)
{
	*count = ((const inventory_painter_probe_t*)data)->references;
	return true;
}

static int __xuiInventoryProbePainter(xui_widget grid, int index, const xui_inventory_slot_t* slot,
	xui_draw_context draw, xui_rect_t bounds, uint32_t state, uint32_t flags, uint32_t tint, void* user)
{
	(void)slot; (void)draw; (void)bounds; (void)state; (void)flags; (void)tint;
	inventory_painter_probe_t* probe = user;
	assert(probe->grid == grid);
	++probe->calls;
	if ( probe->detachOnDraw ) {
		size_t references = probe->references;
		probe->detachOnDraw = false;
		assert(xuiInventoryGridClearSlotAnimation(grid, index) == XUI_OK);
		assert(probe->references == references);
	}
	return XUI_OK;
}

static bool __xuiInventoryPainterHold(const void* data)
{
	inventory_painter_probe_t* probe = (inventory_painter_probe_t*)data;
	++probe->references;
	++probe->holds;
	if ( probe->withdrawOnHold ) {
		probe->withdrawOnHold = false;
		assert(xuiInventoryGridClearAll(probe->grid) == XUI_OK);
	}
	return true;
}

static bool __xuiInventoryPainterDrop(const void* data)
{
	inventory_painter_probe_t* probe = (inventory_painter_probe_t*)data;
	--probe->references;
	if ( probe->installOnDrop ) {
		probe->installOnDrop = false;
		assert(xuiInventoryGridSetSlotAnimationLayerOwned(probe->grid, 0, __xuiInventoryProbePainter,
			probe, &probe->owner, 17, 1, 0) == XUI_OK);
	}
	return !probe->failDrop;
}

static int __xuiInventoryCheckSlotPainters(void)
{
	inventory_painter_probe_t probe = {.references=1};
	static const xrtownershipops ops = {__xuiInventoryPainterCount,__xuiInventoryGridTestCallbackTrace};
	probe.owner = (xui_callback_owner_t){{&probe,&ops},__xuiInventoryPainterHold,__xuiInventoryPainterDrop};
	xui_test_recorder_t backend;
	xuiTestRecorderInit(&backend);
	xui_context context = NULL;
	xui_surface target = NULL;
	xui_context_desc_t config = {.iSize=sizeof(config),.iSystemFontPolicy=XUI_SYSTEM_FONT_DISABLED};
	int iFailed = 0;
	int present = -1;
	uint32_t flags = 0;
	float scale = 0;
	XUI_TEST_CHECK(xuiCreateEx(&config,&context) == XUI_OK &&
		xuiTestRecord(context,&backend.hooks) == XUI_OK &&
		xuiInventoryGridCreate(context,&probe.grid,NULL) == XUI_OK &&
		xuiInventoryGridSetSlotCount(probe.grid,8) == XUI_OK, "create slot animation test grid");
#if defined(XRT_FEATURE_MEMORY_DEBUG)
	for (int budget=0; budget<2; ++budget) {
		XUI_TEST_CHECK(xrtMemDebugEnabled() || xrtMemDebugEnable(true), "enable painter allocation fault injection");
		XUI_TEST_CHECK(xrtMemDebugFailAfter(budget), "reject painter owner or first index allocation");
		int status = xuiInventoryGridSetSlotAnimationLayerOwned(probe.grid, 1, __xuiInventoryProbePainter,
			&probe, &probe.owner, 1, 1, 0);
		bool injected = xrtMemDebugFailTriggered();
		xrtMemDebugFailClear();
		xrtClearError();
		XUI_TEST_CHECK(status == XUI_ERROR_OUT_OF_MEMORY && injected && probe.references == 1 &&
			xuiInventoryGridGetSlotAnimationLayer(probe.grid,1,&present,NULL,NULL,NULL) == XUI_OK &&
			present == 0, "allocation failure publishes no painter or owner");
	}
#endif
	const int order[] = {6,2,0,5,4};
	for (size_t i=0;i<sizeof(order)/sizeof(order[0]);++i) {
		int index = order[i];
		XUI_TEST_CHECK(xuiInventoryGridSetSlotAnimationLayerOwned(probe.grid,index,__xuiInventoryProbePainter,
			&probe,&probe.owner,(uint32_t)(index+11),1.25f,0) == XUI_OK, "install sparse painter");
	}
	XUI_TEST_CHECK(probe.references == 6, "each painter owns an independent registration");
	inventory_icon_trace trace = {&probe,NULL,0};
	XUI_TEST_CHECK(xuiContextTraceOwnership(context,__xuiInventoryVisitIcon,&trace) && trace.visits == 5,
		"ownership graph visits each registered painter");
	XUI_TEST_CHECK(xuiInventoryGridSetSlotCount(probe.grid,3) == XUI_OK && probe.references == 3,
		"shrink retires only removed indices");
	XUI_TEST_CHECK(xuiInventoryGridSetSlotCount(probe.grid,8) == XUI_OK &&
		xuiInventoryGridGetSlotAnimationLayer(probe.grid,6,&present,NULL,NULL,NULL) == XUI_OK && present == 0,
		"growing again does not revive a retired callback");
	XUI_TEST_CHECK(xuiInventoryGridGetSlotAnimationLayer(probe.grid,2,&present,&flags,&scale,NULL) == XUI_OK &&
		present == 1 && flags == 13 && scale == 1.25f, "a retained index keeps its style");

	probe.withdrawOnHold = true;
	XUI_TEST_CHECK(xuiInventoryGridSetSlotAnimationLayerOwned(probe.grid,2,__xuiInventoryProbePainter,
		&probe,&probe.owner,1,1,0) == XUI_ERROR_INVALID_STATE && probe.references == 1,
		"Hold may clear the grid without resurrecting the previous slot");
	xrtClearError();
	XUI_TEST_CHECK(xuiInventoryGridSetSlotAnimationLayerOwned(probe.grid,0,__xuiInventoryProbePainter,
		&probe,&probe.owner,1,1,0) == XUI_OK, "attach a test painter again");
	probe.installOnDrop = true;
	XUI_TEST_CHECK(xuiInventoryGridClearAll(probe.grid) == XUI_OK && probe.references == 2 &&
		xuiInventoryGridGetSlotAnimationLayer(probe.grid,0,&present,&flags,NULL,NULL) == XUI_OK &&
		present == 1 && flags == 17, "Drop can attach a different painter after publication");

	XUI_TEST_CHECK(xuiWidgetSetRect(probe.grid,(xui_rect_t){0,0,160,100}) == XUI_OK &&
		xuiSetRootWidget(context,probe.grid) == XUI_OK && xuiSetViewportSize(context,160,100) == XUI_OK &&
		xuiLayout(context) == XUI_OK &&
		backend.hooks.surfaceCreateRGBA(&backend.hooks,&target,160,100,NULL,0,XUI_SURFACE_USAGE_TARGET) == XUI_OK,
		"configure CPU render of a retained slot painter");
	int holds = probe.holds;
	probe.detachOnDraw = true;
	XUI_TEST_CHECK(xuiRender(context,target,NULL,0) == XUI_OK && probe.calls == 1 &&
		probe.references == 1 && probe.holds == holds, "paint keeps a private pin without an owner Hold");
	XUI_TEST_CHECK(xuiInventoryGridSetSlotAnimationLayerOwned(probe.grid,0,__xuiInventoryProbePainter,
		&probe,&probe.owner,0,1,0) == XUI_OK, "install a painter with status-only retiring failure");
	probe.failDrop = true;
	XUI_TEST_CHECK(xuiInventoryGridClearSlot(probe.grid,0) == XUI_ERROR_CALLBACK_FAILED &&
		xuiInventoryGridGetSlotAnimationLayer(probe.grid,0,&present,NULL,NULL,NULL) == XUI_OK &&
		present == 0 && probe.references == 1, "Drop failure propagates after committed removal");
	probe.failDrop = false;
	xrtClearError();
	XUI_TEST_CHECK(xuiInventoryGridSetSlotAnimationLayerOwned(probe.grid,0,__xuiInventoryProbePainter,
		&probe,&probe.owner,0,1,0) == XUI_OK &&
		xuiWidgetDestroyChecked(probe.grid) == XUI_OK && probe.references == 1, "widget releases last painter");

cleanup:
	if (target != NULL) backend.hooks.surfaceDestroy(&backend.hooks,target);
	if (context != NULL) (void)xuiDestroyChecked(context);
	return !iFailed && probe.references == 1;
}

static int __xuiInventoryCheckScrollSnapshot(void)
{
	xui_context context = NULL;
	xui_widget grid = NULL;
	int iFailed = 0;
	XUI_TEST_CHECK(xuiCreate(&context) == XUI_OK && xuiInventoryGridCreate(context, &grid, NULL) == XUI_OK,
		"create grid for scroll snapshot");
	XUI_TEST_CHECK(xuiSetRootWidget(context, grid) == XUI_OK && xuiSetViewportSize(context, 80, 50) == XUI_OK &&
		xuiWidgetSetRect(grid, (xui_rect_t){0, 0, 80, 50}) == XUI_OK, "set scroll viewport");
	xui_inventory_grid_layout_t layout;
	XUI_TEST_CHECK(xuiInventoryGridGetLayout(grid, &layout) == XUI_OK, "read scroll layout");
	layout.iColumns = 4;
	XUI_TEST_CHECK(xuiInventoryGridSetLayout(grid, &layout) == XUI_OK &&
		xuiInventoryGridSetMetrics(grid, 20, 4, 0, 1, 1) == XUI_OK &&
		xuiInventoryGridSetSlotCount(grid, 40) == XUI_OK && xuiLayout(context) == XUI_OK, "configure scroll grid");
	xui_scroll_model_t initial, actual;
	XUI_TEST_CHECK(xuiInventoryGridGetScrollSnapshot(grid, &initial) == XUI_OK && initial.fScrollX == 0 &&
		initial.fScrollY == 0 && initial.tViewportRect.fW == 80 && initial.tViewportRect.fH == 50, "snapshot arranged viewport");
	float maxX = 0, maxY = 0;
	XUI_TEST_CHECK(xuiScrollModelGetMaxOffset(&initial, &maxX, &maxY) == XUI_OK && maxX > 0 && maxY > 100,
		"snapshot contains both scroll limits");
	int before = xuiInventoryGridGetChangeCount(grid);
	XUI_TEST_CHECK(xuiInventoryGridSetScrollOffset(grid, -10, 100000) == XUI_OK &&
		xuiInventoryGridGetScrollSnapshot(grid, &actual) == XUI_OK && actual.fScrollX == 0 && actual.fScrollY == maxY &&
		xuiInventoryGridGetChangeCount(grid) == before + 1, "absolute scroll clamps and counts the change");
	XUI_TEST_CHECK(xuiInventoryGridSetScrollOffset(grid, -10, 100000) == XUI_OK &&
		xuiInventoryGridGetChangeCount(grid) == before + 1, "same clamped offset is a no-op");
	XUI_TEST_CHECK(xuiInventoryGridScrollBy(grid, FLT_MAX, -FLT_MAX) == XUI_ERROR_INVALID_ARGUMENT &&
		xuiInventoryGridGetScrollSnapshot(grid, &actual) == XUI_OK && actual.fScrollX == 0 && actual.fScrollY == maxY,
		"out-of-range finite deltas leave scrolling intact");
	XUI_TEST_CHECK(xuiInventoryGridScrollBy(grid, XUI_LAYOUT_UNBOUNDED, -XUI_LAYOUT_UNBOUNDED) == XUI_OK &&
		xuiInventoryGridGetScrollSnapshot(grid, &actual) == XUI_OK && actual.fScrollX == maxX && actual.fScrollY == 0,
		"largest supported deltas clamp to the scroll range");
	XUI_TEST_CHECK(xuiInventoryGridSetScrollOffset(grid, NAN, 0) == XUI_ERROR_INVALID_ARGUMENT &&
		xuiInventoryGridGetScrollSnapshot(grid, &actual) == XUI_OK && actual.fScrollX == maxX && actual.fScrollY == 0,
		"nonfinite offset leaves scrolling intact");
	XUI_TEST_CHECK(xuiInventoryGridEnsureContentRectVisible(grid, (xui_rect_t){0, 120, 8, 12}) == XUI_OK &&
		xuiInventoryGridGetScrollSnapshot(grid, &actual) == XUI_OK && actual.fScrollX == 0 && actual.fScrollY == 82,
		"reveal content-space rectangle");

	XUI_TEST_CHECK(xuiInventoryGridSetScrollOffset(grid, 0, maxY) == XUI_OK &&
		xuiInventoryGridSetSlotCount(grid, 80) == XUI_OK && xuiSetViewportSize(context, 80, 110) == XUI_OK &&
		xuiWidgetSetRect(grid, (xui_rect_t){0, 0, 80, 110}) == XUI_OK && xuiLayout(context) == XUI_OK &&
		xuiInventoryGridGetScrollSnapshot(grid, &actual) == XUI_OK && actual.tViewportRect.fH == 110 &&
		actual.fScrollY == maxY, "simultaneous viewport and content growth preserve a valid offset");
	XUI_TEST_CHECK(xuiInventoryGridSetSlotCount(grid, 0) == XUI_OK &&
		xuiInventoryGridGetScrollSnapshot(grid, &actual) == XUI_OK && actual.fScrollX == 0 && actual.fScrollY == 0,
		"empty model resets offset");
	XUI_TEST_CHECK(initial.tViewportRect.fH == 50 && initial.fScrollY == 0, "old snapshot is independent");

cleanup:
	if ( context != NULL ) (void)xuiDestroyChecked(context);
	return !iFailed;
}

typedef struct xui_inventory_grid_reentry_state_t {
	int iCalls;
	int iNewSlotCount;
} xui_inventory_grid_reentry_state_t;

static int __xuiInventoryGridTestDispatch(xui_context pContext)
{
	return xuiDispatchPendingEvents(pContext);
}

static void __xuiInventoryGridTestSelect(xui_widget pWidget, int iSlot, void* pUser)
{
	xui_inventory_grid_test_state_t* pState;

	(void)pWidget;
	pState = (xui_inventory_grid_test_state_t*)pUser;
	if ( pState != NULL ) {
		pState->iSelects++;
		pState->iLastSelect = iSlot;
	}
}

static void __xuiInventoryGridTestActivate(xui_widget pWidget, int iSlot, int iButton, void* pUser)
{
	xui_inventory_grid_test_state_t* pState;

	(void)pWidget;
	(void)iButton;
	pState = (xui_inventory_grid_test_state_t*)pUser;
	if ( pState != NULL ) {
		pState->iActivates++;
		pState->iLastActivate = iSlot;
	}
}

static void __xuiInventoryGridTestContext(xui_widget pWidget, int iSlot, float fX, float fY, void* pUser)
{
	xui_inventory_grid_test_state_t* pState;

	(void)pWidget;
	(void)fX;
	(void)fY;
	pState = (xui_inventory_grid_test_state_t*)pUser;
	if ( pState != NULL ) {
		pState->iContexts++;
		pState->iLastContext = iSlot;
	}
}

static int __xuiInventoryGridTestDrag(xui_widget pWidget, int iSlot, void* pUser)
{
	xui_inventory_grid_test_state_t* pState;

	(void)pWidget;
	pState = (xui_inventory_grid_test_state_t*)pUser;
	if ( pState != NULL ) {
		pState->iDrags++;
		pState->iLastDrag = iSlot;
	}
	return 1;
}

static int __xuiInventoryGridTestDisablingDrag(xui_widget pWidget, int iSlot, void* pUser)
{
	int* pCalls = (int*)pUser;

	(void)iSlot;
	if ( pCalls != NULL ) {
		(*pCalls)++;
	}
	(void)xuiWidgetSetEnabled(pWidget, 0);
	return 1;
}

static int __xuiInventoryGridTestDrop(xui_widget pWidget, int iFromSlot, int iToSlot, int iDropMode, void* pUser)
{
	xui_inventory_grid_test_state_t* pState;

	(void)pWidget;
	pState = (xui_inventory_grid_test_state_t*)pUser;
	if ( pState != NULL ) {
		pState->iDropCalls++;
		pState->iLastDropFrom = iFromSlot;
		pState->iLastDropTo = iToSlot;
		pState->iLastDropMode = iDropMode;
		if ( !pState->iDropAccept ) {
			return 0;
		}
		pState->iDrops++;
	}
	return 1;
}

static void __xuiInventoryGridTestSplit(xui_widget pWidget, int iSlot, int iCount, void* pUser)
{
	xui_inventory_grid_test_state_t* pState;

	(void)pWidget;
	pState = (xui_inventory_grid_test_state_t*)pUser;
	if ( pState != NULL ) {
		pState->iSplits++;
		pState->iLastSplitSlot = iSlot;
		pState->iLastSplitCount = iCount;
	}
}

static int __xuiInventoryGridTestTooltip(xui_widget pWidget, int iSlot, const xui_inventory_slot_t* pSlot, char* sBuffer, int iCapacity, void* pUser)
{
	xui_inventory_grid_test_state_t* pState;

	(void)pWidget;
	pState = (xui_inventory_grid_test_state_t*)pUser;
	if ( pState != NULL ) {
		pState->iTooltips++;
		pState->iLastTooltipSlot = iSlot;
	}
	if ( (sBuffer != NULL) && (iCapacity > 0) && (pSlot != NULL) ) {
		snprintf(sBuffer, (size_t)iCapacity, "Tooltip item=%d count=%d", pSlot->iItemId, pSlot->iCount);
		sBuffer[iCapacity - 1] = '\0';
	}
	return XUI_OK;
}

static xstrview __xuiInventoryGridTestOwnedTooltip(xui_widget widget, int index, const xui_inventory_slot_t* slot, void* user)
{
	const int capacity = 96;
	char* text = xrtMalloc(capacity);
	if ( text == NULL ) return (xstrview){0};
	(void)__xuiInventoryGridTestTooltip(widget, index, slot, text, capacity, user);
	return (xstrview){text, strlen(text)};
}

static int __xuiInventoryGridTestRender(xui_widget pWidget, int iSlot, const xui_inventory_slot_t* pSlot, xui_draw_context_t* pDraw, xui_rect_t tRect, uint32_t iState, void* pUser)
{
	xui_inventory_grid_test_state_t* pState;

	(void)pWidget;
	(void)iSlot;
	(void)pSlot;
	(void)pDraw;
	(void)tRect;
	(void)iState;
	pState = (xui_inventory_grid_test_state_t*)pUser;
	if ( pState != NULL ) {
		pState->iRenders++;
	}
	return 0;
}

static int __xuiInventoryGridTestAnimationRender(xui_widget pWidget, int iSlot, const xui_inventory_slot_t* pSlot, xui_animation_object_t* pAnimation, xui_draw_context_t* pDraw, xui_rect_t tRect, uint32_t iState, uint32_t iFlags, uint32_t iTint, void* pUser)
{
	xui_inventory_grid_test_state_t* pState;

	(void)pWidget;
	(void)pSlot;
	(void)pAnimation;
	(void)pDraw;
	(void)tRect;
	(void)iState;
	pState = (xui_inventory_grid_test_state_t*)pUser;
	if ( pState != NULL ) {
		pState->iAnimationRenders++;
		pState->iAnimationSlot = iSlot;
		pState->iAnimationFlags = iFlags;
		pState->iAnimationTint = iTint;
	}
	return XUI_OK;
}

static int __xuiInventoryGridTestAnimationLayer(xui_widget widget, int index, const xui_inventory_slot_t* slot,
	xui_draw_context_t* draw, xui_rect_t rect, uint32_t state, uint32_t flags, uint32_t tint, void* user)
{
	return __xuiInventoryGridTestAnimationRender(widget, index, slot, NULL, draw, rect, state, flags, tint, user);
}

static int __xuiInventoryGridTestMinCountFilter(xui_widget pWidget, int iSlot, const xui_inventory_slot_t* pSlot, void* pUser)
{
	int* pMinCount;

	(void)pWidget;
	(void)iSlot;
	pMinCount = (int*)pUser;
	if ( (pSlot == NULL) || (pMinCount == NULL) ) return 0;
	return pSlot->iCount >= *pMinCount;
}

static int __xuiInventoryGridTestMutatingFilter(xui_widget pWidget, int iSlot, const xui_inventory_slot_t* pSlot, void* pUser)
{
	xui_inventory_grid_reentry_state_t* pState = (xui_inventory_grid_reentry_state_t*)pUser;
	(void)iSlot;
	(void)pSlot;
	if ( pState != NULL && pState->iCalls++ == 0 ) {
		(void)xuiInventoryGridSetSlotCount(pWidget, pState->iNewSlotCount);
	}
	return 1;
}

static int __xuiInventoryGridTestNonReflexiveCompare(xui_widget pWidget, int iLeft, const xui_inventory_slot_t* pLeft,
	int iRight, const xui_inventory_slot_t* pRight, void* pUser)
{
	(void)pWidget;
	(void)iLeft;
	(void)pLeft;
	(void)iRight;
	(void)pRight;
	(void)pUser;
	return -1;
}

static void __xuiInventoryGridTestMutatingSelect(xui_widget pWidget, int iSlot, void* pUser)
{
	xui_inventory_grid_reentry_state_t* pState = (xui_inventory_grid_reentry_state_t*)pUser;

	(void)iSlot;
	if ( (pState != NULL) && (pState->iCalls++ == 0) ) {
		(void)xuiInventoryGridSetSlotCount(pWidget, pState->iNewSlotCount);
	}
}

static int __xuiInventoryGridTestDestroyingFilter(xui_widget pWidget, int iSlot, const xui_inventory_slot_t* pSlot, void* pUser)
{
	int* pCalls = (int*)pUser;
	(void)iSlot;
	(void)pSlot;
	if ( pCalls != NULL && (*pCalls)++ == 0 ) xuiWidgetDestroy(pWidget);
	return 1;
}

static int __xuiInventoryGridTestDestroyingContextFilter(xui_widget pWidget, int iSlot, const xui_inventory_slot_t* pSlot, void* pUser)
{
	xui_context pContext = (xui_context)pUser;
	(void)pWidget;
	(void)iSlot;
	(void)pSlot;
	xuiDestroy(pContext);
	return 1;
}

static int __xuiInventoryGridTestDestroyingCompare(xui_widget pWidget, int iSlotA, const xui_inventory_slot_t* pSlotA,
	int iSlotB, const xui_inventory_slot_t* pSlotB, void* pUser)
{
	int* pCalls = (int*)pUser;
	(void)iSlotA;
	(void)pSlotA;
	(void)iSlotB;
	(void)pSlotB;
	if ( pCalls != NULL && (*pCalls)++ == 0 ) xuiWidgetDestroy(pWidget);
	return 0;
}

static void __xuiInventoryGridTestDestroyingSplit(xui_widget pWidget, int iSlot, int iCount, void* pUser)
{
	int* pCalls = (int*)pUser;
	(void)iSlot;
	(void)iCount;
	if ( pCalls != NULL ) (*pCalls)++;
	xuiWidgetDestroy(pWidget);
}

static void __xuiInventoryGridTestSlot(xui_inventory_slot_t* pSlot, int iSlotId, int iItemId, int iCount, const char* sText, const char* sHotkey, uint32_t iQualityColor)
{
	memset(pSlot, 0, sizeof(*pSlot));
	pSlot->iSize = sizeof(*pSlot);
	pSlot->iSlotId = iSlotId;
	pSlot->iItemId = iItemId;
	pSlot->iCount = iCount;
	pSlot->iMaxCount = 99;
	pSlot->iQualityColor = iQualityColor;
	pSlot->iIconTint = XUI_COLOR_WHITE;
	pSlot->fDurabilityRate = 0.75f;
	if ( sText != NULL ) {
		strncpy(pSlot->sText, sText, sizeof(pSlot->sText) - 1u);
		pSlot->sText[sizeof(pSlot->sText) - 1u] = '\0';
	}
	if ( sHotkey != NULL ) {
		strncpy(pSlot->sHotkey, sHotkey, sizeof(pSlot->sHotkey) - 1u);
		pSlot->sHotkey[sizeof(pSlot->sHotkey) - 1u] = '\0';
	}
}

static int __xuiInventoryAuditCreate(xui_context* context, xui_widget* grid, int count,
	float width, float height, int columns, xui_test_hooks group)
{
	xui_inventory_grid_desc_t desc = {.iSize = sizeof(desc), .iSlotCount = count};
	xui_inventory_grid_layout_t layout;
	if (xuiCreate(context) != XUI_OK || (group != NULL && xuiTestRecord(*context, group) != XUI_OK) ||
		xuiInventoryGridCreate(*context, grid, &desc) != XUI_OK ||
		xuiInventoryGridGetLayout(*grid, &layout) != XUI_OK) return 0;
	layout.iColumns = columns;
	return xuiSetRootWidget(*context, *grid) == XUI_OK && xuiSetViewportSize(*context, width, height) == XUI_OK &&
		xuiWidgetSetRect(*grid, (xui_rect_t){0, 0, width, height}) == XUI_OK &&
		xuiInventoryGridSetLayout(*grid, &layout) == XUI_OK &&
		xuiInventoryGridSetMetrics(*grid, 20, 4, 0, 2, 1) == XUI_OK;
}

static int __xuiInventoryAuditDrop(void)
{
	xui_context context = NULL;
	xui_widget grid = NULL;
	xui_inventory_grid_test_state_t state = {.iDropAccept = 1};
	xui_inventory_slot_t slot;
	int iFailed = 0;
	XUI_TEST_CHECK(__xuiInventoryAuditCreate(&context, &grid, 4, 100, 40, 4, NULL) &&
		xuiInventoryGridSetDropCallback(grid, __xuiInventoryGridTestDrop, &state) == XUI_OK &&
		xuiLayout(context) == XUI_OK, "set up audit drag");
	__xuiInventoryGridTestSlot(&slot, 3, 3, 1, "Disabled", NULL, 0);
	slot.iFlags |= XUI_INVENTORY_SLOT_DISABLED;
	XUI_TEST_CHECK(xuiInventoryGridSetSlot(grid, 3, &slot) == XUI_OK, "disable a possible drop target");
	const int releaseX[] = {56, 45, 101, 80, 8};
	for (int i = 0; i < (int)(sizeof(releaseX) / sizeof(releaseX[0])); ++i) {
		XUI_TEST_CHECK(xuiInputPointerDown(context, 8, 8, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
			__xuiInventoryGridTestDispatch(context) == XUI_OK &&
			xuiInputPointerMove(context, 32, 8, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
			__xuiInventoryGridTestDispatch(context) == XUI_OK &&
			xuiInventoryGridGetDropTarget(grid) == 1, "drag previews the last move");
		XUI_TEST_CHECK(xuiInputPointerUp(context, releaseX[i], 8, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
			__xuiInventoryGridTestDispatch(context) == XUI_OK, "release without an intervening move");
		XUI_TEST_CHECK(state.iDropCalls == 1 && state.iLastDropTo == 2 &&
			xuiInventoryGridGetActiveSlot(grid) == -1 && xuiGetPointerCapture(context) == NULL,
			"drop uses release position and rejects outside, gap, disabled and source slots");
	}
cleanup:
	if (context != NULL) (void)xuiDestroyChecked(context);
	return !iFailed;
}

static int __xuiInventoryAuditKeyboard(void)
{
	xui_context context = NULL;
	xui_widget grid = NULL;
	int iFailed = 0;
	xui_inventory_slot_t slot;
	XUI_TEST_CHECK(__xuiInventoryAuditCreate(&context, &grid, 8, 100, 80, 4, NULL) &&
		xuiLayout(context) == XUI_OK && xuiSetFocusWidget(context, grid) == XUI_OK,
		"set up audit keyboard");
	__xuiInventoryGridTestSlot(&slot, 7, 7, 1, "Disabled", NULL, 0);
	slot.iFlags |= XUI_INVENTORY_SLOT_DISABLED;
	XUI_TEST_CHECK(xuiInventoryGridSetSlot(grid, 7, &slot) == XUI_OK &&
		xuiInventoryGridSetCurrent(grid, 1, 0) == XUI_OK &&
		xuiInputKeyDown(context, XUI_KEY_PAGE_DOWN, 0) == XUI_OK &&
		__xuiInventoryGridTestDispatch(context) == XUI_OK &&
		xuiInventoryGridGetCurrent(grid) == 6, "page down reaches the last enabled slot");
	__xuiInventoryGridTestSlot(&slot, 0, 0, 1, "Disabled", NULL, 0);
	slot.iFlags |= XUI_INVENTORY_SLOT_DISABLED;
	XUI_TEST_CHECK(xuiInventoryGridSetSlot(grid, 0, &slot) == XUI_OK &&
		xuiInputKeyDown(context, XUI_KEY_PAGE_UP, 0) == XUI_OK &&
		__xuiInventoryGridTestDispatch(context) == XUI_OK &&
		xuiInventoryGridGetCurrent(grid) == 1, "page up reaches the first enabled slot");
cleanup:
	if (context != NULL) (void)xuiDestroyChecked(context);
	return !iFailed;
}

typedef struct inventory_clip_probe_t {
	xui_test_hooks group;
	xui_rect_t expected;
	int calls;
	int badClips;
} inventory_clip_probe_t;

static xui_draw_begin_proc g_inventoryAuditDrawBegin;
static xui_rect_t g_inventoryAuditInitialClip;

static int __xuiInventoryAuditDrawBegin(xui_test_hooks group, xui_draw_context* draw, xui_surface target)
{
	int status = g_inventoryAuditDrawBegin(group, draw, target);
	if (status == XUI_OK && g_inventoryAuditInitialClip.fW > 0) {
		status = group->drawClipSet(group, *draw, g_inventoryAuditInitialClip);
		if (status != XUI_OK) {
			(void)group->drawEnd(group, *draw);
			*draw = NULL;
		}
	}
	return status;
}

static int __xuiInventoryAuditPaint(xui_widget grid, int slot, const xui_inventory_slot_t* item,
	xui_draw_context draw, xui_rect_t rect, uint32_t state, void* user)
{
	inventory_clip_probe_t* probe = user;
	xui_rect_t clip;
	int active = 0;
	probe->calls++;
	if (probe->group->drawClipGet(probe->group, draw, &clip, &active) != XUI_OK || !active ||
		clip.fX != probe->expected.fX || clip.fY != probe->expected.fY ||
		clip.fW != probe->expected.fW || clip.fH != probe->expected.fH) probe->badClips++;
	return XUI_OK;
}

static int __xuiInventoryAuditClip(void)
{
	xui_context context = NULL;
	xui_widget grid = NULL;
	xui_test_recorder_t group;
	xuiTestRecorderInit(&group);
	g_inventoryAuditDrawBegin = group.hooks.drawBegin;
	group.hooks.drawBegin = __xuiInventoryAuditDrawBegin;
	inventory_clip_probe_t probe = {.group = &group.hooks};
	int iFailed = 0;
	int callbacks = 0;
	const float scales[] = {1, 1.25f, 2};
	XUI_TEST_CHECK(__xuiInventoryAuditCreate(&context, &grid, 10000, 90, 55, 4, &group.hooks) &&
		xuiWidgetSetPadding(grid, (xui_thickness_t){7, 5, 11, 8}) == XUI_OK &&
		xuiInventoryGridSetRenderCallback(grid, __xuiInventoryAuditPaint, &probe) == XUI_OK,
		"set up audit paint clip");
	for (int i = 0; i < 3; ++i) {
		XUI_TEST_CHECK(xuiSetVirtualDpi(context, scales[i]) == XUI_OK && xuiLayout(context) == XUI_OK &&
			xuiInventoryGridSetScrollOffset(grid, 5.25f, 11.5f + i) == XUI_OK, "arrange fractional scroll and scale");
		probe.expected = xuiWidgetGetContentRect(grid);
		probe.calls = probe.badClips = 0;
		const int before = group.iDrawClipClearCount;
		XUI_TEST_CHECK(xuiRenderPrepare(context) == XUI_OK &&
			probe.calls > 0 && probe.calls <= 12 && probe.badClips == 0 &&
			group.iDrawClipClearCount > before, "partial slots use and restore the content clip at each DPI");
		xui_inventory_hit_t hit;
		XUI_TEST_CHECK(xuiInventoryGridHitTest(grid, probe.expected.fX + 1, probe.expected.fY + 1, &hit) == XUI_OK &&
			hit.iSlot == 0 && xuiInventoryGridHitTest(grid, probe.expected.fX - 1, probe.expected.fY + 1, &hit) == XUI_OK &&
			hit.iSlot == -1, "hit uses the same pixel viewport at each DPI");
		callbacks = probe.calls;
		printf("InventoryGrid DPI %.2f: %d slot callbacks for 10000 slots\n", scales[i], probe.calls);
	}
	probe.calls = probe.badClips = 0;
	XUI_TEST_CHECK(xuiInventoryGridSetSlotCount(grid, 100) == XUI_OK && xuiLayout(context) == XUI_OK &&
		xuiRenderPrepare(context) == XUI_OK && probe.calls == callbacks && probe.badClips == 0,
		"slot painter work is unchanged between 100 and 10000 slots");
	printf("InventoryGrid DPI 2.00: %d slot callbacks for 100 slots\n", probe.calls);

	g_inventoryAuditInitialClip = (xui_rect_t){10, 0, 40, 26};
	probe.expected = (xui_rect_t){10, 5, 40, 21};
	probe.calls = probe.badClips = 0;
	XUI_TEST_CHECK(xuiInventoryGridSetScrollOffset(grid, 5.25f, 13) == XUI_OK &&
		xuiRenderPrepare(context) == XUI_OK && probe.calls > 0 && probe.badClips == 0 &&
		group.bLastDrawClipActive && group.tLastDrawClip.fX == 10 && group.tLastDrawClip.fY == 0 &&
		group.tLastDrawClip.fW == 40 && group.tLastDrawClip.fH == 26, "intersect and restore an existing draw clip");
cleanup:
	g_inventoryAuditInitialClip = (xui_rect_t){0};
	if (context != NULL) (void)xuiDestroyChecked(context);
	return !iFailed;
}

static int __xuiInventoryAuditRange(void)
{
	xui_context context = NULL;
	xui_widget grid = NULL;
	xui_inventory_visible_range_t range;
	int iFailed = 0;
	XUI_TEST_CHECK(__xuiInventoryAuditCreate(&context, &grid, 10001, 15, 50, 4, NULL) &&
		xuiLayout(context) == XUI_OK &&
		xuiInventoryGridSetScrollOffset(grid, 25, XUI_LAYOUT_UNBOUNDED) == XUI_OK,
		"arrange final short row and horizontal scroll");
	XUI_TEST_CHECK(xuiInventoryGridGetVisibleRange(grid, &range) == XUI_OK &&
		range.iTotalRows == 2501 && range.iFirstRow == 2498 && range.iLastRow == 2499 &&
		range.iRowCount == 2 && range.iFirstColumn == 1 && range.iLastColumn == 1 &&
		range.iSlotCount == 2 && range.iLastSlot == 9997, "trailing row has no slot in the visible column");
	XUI_TEST_CHECK(xuiWidgetSetPadding(grid, (xui_thickness_t){5, 0, 10, 0}) == XUI_OK &&
		xuiLayout(context) == XUI_OK && xuiInventoryGridSetScrollOffset(grid, 26, 0) == XUI_OK &&
		xuiInventoryGridGetVisibleRange(grid, &range) == XUI_OK && range.iSlotCount == 0,
		"zero-width content has no visible slots");
cleanup:
	if (context != NULL) (void)xuiDestroyChecked(context);
	return !iFailed;
}

static int __xuiInventoryAuditA11y(void)
{
	xui_context context = NULL;
	xui_widget grid = NULL;
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	int iFailed = 0;
	XUI_TEST_CHECK(__xuiInventoryAuditCreate(&context, &grid, 16, 96, 30, 4, NULL) &&
		xuiLayout(context) == XUI_OK && xuiInventoryGridSetCurrent(grid, 12, 0) == XUI_OK &&
		xuiInventoryGridSetScrollOffset(grid, 0, 0) == XUI_OK, "set up scrolled-away current slot");
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(grid, 13, &node) == XUI_OK &&
		(node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) != 0, "current slot starts offscreen");
	XUI_TEST_CHECK(xuiWidgetPerformAccessibleAction(grid, 14, XUI_ACCESSIBLE_ACTION_FOCUS, NULL) == XUI_OK &&
		xuiWidgetGetAccessibleNode(grid, 13, &node) == XUI_OK &&
		(node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) == 0 &&
		(node.iState & XUI_ACCESSIBLE_STATE_FOCUSED) != 0, "focusing the current slot brings it back onscreen");
cleanup:
	if (context != NULL) (void)xuiDestroyChecked(context);
	return !iFailed;
}

static int __xuiInventoryAuditAncestor(void)
{
	xui_context context = NULL;
	xui_widget grid = NULL;
	xui_widget root = NULL;
	xui_widget clip = NULL;
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	xui_inventory_grid_test_state_t state = {.iDropAccept = 1};
	int iFailed = 0;
	XUI_TEST_CHECK(__xuiInventoryAuditCreate(&context, &grid, 4, 100, 40, 4, NULL) &&
		xuiWidgetCreate(context, &root) == XUI_OK && xuiWidgetCreate(context, &clip) == XUI_OK &&
		xuiSetRootWidget(context, root) == XUI_OK && xuiWidgetAddChild(root, clip) == XUI_OK &&
		xuiWidgetAddChild(clip, grid) == XUI_OK && xuiWidgetSetOverflow(clip, XUI_OVERFLOW_CLIP) == XUI_OK &&
		xuiWidgetSetRect(clip, (xui_rect_t){0, 0, 55, 40}) == XUI_OK && xuiLayout(context) == XUI_OK,
		"set up ancestor-clipped grid");
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(grid, 3, &node) == XUI_OK &&
		(node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) == 0 && node.tBounds.fX == 48 && node.tBounds.fW == 7 &&
		xuiWidgetGetAccessibleNode(grid, 4, &node) == XUI_OK &&
		(node.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) != 0 && node.tBounds.fW == 0,
		"accessible bounds honor ancestor clipping");
	XUI_TEST_CHECK(xuiInventoryGridSetDropCallback(grid, __xuiInventoryGridTestDrop, &state) == XUI_OK &&
		xuiInputPointerDown(context, 8, 8, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		__xuiInventoryGridTestDispatch(context) == XUI_OK &&
		xuiInputPointerMove(context, 32, 8, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		__xuiInventoryGridTestDispatch(context) == XUI_OK && xuiInventoryGridGetDropTarget(grid) == 1 &&
		xuiInputPointerMove(context, 65, 8, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		__xuiInventoryGridTestDispatch(context) == XUI_OK && xuiInventoryGridGetDropTarget(grid) == -1 &&
		xuiInputPointerUp(context, 65, 8, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		__xuiInventoryGridTestDispatch(context) == XUI_OK && state.iDropCalls == 0,
		"captured drag cannot preview or drop onto ancestor-clipped pixels");
cleanup:
	if (context != NULL) (void)xuiDestroyChecked(context);
	return !iFailed;
}

static int __xuiInventoryAuditFractionalHit(void)
{
	xui_context context = NULL;
	xui_widget grid = NULL;
	int iFailed = 0;
	const float scales[] = {1.0f, 1.25f, 2.0f};
	XUI_TEST_CHECK(__xuiInventoryAuditCreate(&context, &grid, 25, 85, 85, 5, NULL) &&
		xuiInventoryGridSetMetrics(grid, 20.1f, 1.3f, 0.1f, 2, 1) == XUI_OK,
		"set up fractional hit geometry");
	for (int i = 0; i < 3; ++i) {
		float offset = i == 0 ? 0.1f : (i == 1 ? 1.25f : 5.5f);
		XUI_TEST_CHECK(xuiSetVirtualDpi(context, scales[i]) == XUI_OK && xuiLayout(context) == XUI_OK &&
			xuiInventoryGridSetScrollOffset(grid, offset, offset) == XUI_OK,
			"apply fractional hit scroll and DPI");
		xui_rect_t rects[25];
		for (int slot = 0; slot < 25; ++slot) {
			XUI_TEST_CHECK(xuiInventoryGridGetSlotRect(grid, slot, &rects[slot]) == XUI_OK, "read fractional slot rect");
		}
		for (int slot = 6; slot <= 18; ++slot) {
			if (slot % 5 == 0 || slot % 5 == 4) continue;
			xui_rect_t r = rects[slot];
			xui_inventory_hit_t hit;
			float x = r.fX + r.fW / 2.0f, y = r.fY + r.fH / 2.0f;
			float right = r.fX + r.fW, bottom = r.fY + r.fH;
			const float points[][2] = {
				{r.fX, y}, {nextafterf(right, -INFINITY), y},
				{x, r.fY}, {x, nextafterf(bottom, -INFINITY)},
				{nextafterf(r.fX, -INFINITY), y}, {right, y},
				{x, nextafterf(r.fY, -INFINITY)}, {x, bottom}
			};
			for (int j = 0; j < 8; ++j) {
				int expected = -1;
				for (int k = 0; k < 25; ++k) {
					xui_rect_t t = rects[k];
					if (points[j][0] >= t.fX && points[j][0] < t.fX + t.fW &&
					    points[j][1] >= t.fY && points[j][1] < t.fY + t.fH) {
						expected = k;
						break;
					}
				}
				int status = xuiInventoryGridHitTest(grid, points[j][0], points[j][1], &hit);
				if (status != XUI_OK || hit.iSlot != expected) {
					printf("DPI %.2f slot %d rect (%d,%d %dx%d) point (%.9g,%.9g): hit %d, expected %d, status %d\n",
						scales[i], slot, r.fX, r.fY, r.fW, r.fH, points[j][0], points[j][1],
						status == XUI_OK ? hit.iSlot : -1, expected, status);
					XUI_TEST_CHECK(0, "fractional hit uses the half-open slot rectangle on both axes");
				}
			}
		}
	}
	XUI_TEST_CHECK(xuiInventoryGridSetScrollOffset(grid, 0.1f, 0.1f) == XUI_OK, "reset pointer hit geometry");
	xui_rect_t r;
	XUI_TEST_CHECK(xuiInventoryGridGetSlotRect(grid, 6, &r) == XUI_OK &&
		xuiInputPointerDown(context, r.fX, r.fY + r.fH / 2, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		__xuiInventoryGridTestDispatch(context) == XUI_OK &&
		xuiInventoryGridGetSelected(grid, 6) && xuiInventoryGridGetActiveSlot(grid) == 6 &&
		xuiGetPointerCapture(context) == grid &&
		xuiInputPointerUp(context, r.fX, r.fY + r.fH / 2, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		__xuiInventoryGridTestDispatch(context) == XUI_OK && xuiGetPointerCapture(context) == NULL,
		"an integer edge press selects and captures the painted slot");
cleanup:
	if (context != NULL) (void)xuiDestroyChecked(context);
	return !iFailed;
}

typedef struct inventory_capture_probe_t {
	xui_widget next;
	int calls;
	int status;
} inventory_capture_probe_t;

static int __xuiInventoryAuditTransferOnDrag(xui_widget grid, int slot, void* user)
{
	inventory_capture_probe_t* probe = user;
	probe->calls++;
	probe->status = xuiSetPointerCapture(xuiWidgetGetContext(grid), probe->next);
	return 1;
}

static void __xuiInventoryAuditTransferOnSelect(xui_widget grid, int slot, void* user)
{
	(void)__xuiInventoryAuditTransferOnDrag(grid, slot, user);
}

static int __xuiInventoryAuditCapture(int transfer)
{
	xui_context context = NULL;
	xui_widget grid = NULL, root = NULL;
	inventory_capture_probe_t probe = {0};
	xui_inventory_grid_test_state_t state = {.iDropAccept = 1};
	int iFailed = 0;
	XUI_TEST_CHECK(__xuiInventoryAuditCreate(&context, &grid, 4, 100, 40, 4, NULL) &&
		xuiWidgetCreate(context, &root) == XUI_OK && xuiWidgetCreate(context, &probe.next) == XUI_OK &&
		xuiSetRootWidget(context, root) == XUI_OK && xuiWidgetAddChild(root, grid) == XUI_OK &&
		xuiWidgetAddChild(root, probe.next) == XUI_OK &&
		xuiWidgetSetRect(probe.next, (xui_rect_t){0, 30, 100, 10}) == XUI_OK &&
		xuiInventoryGridSetActivateCallback(grid, __xuiInventoryGridTestActivate, &state) == XUI_OK &&
		xuiInventoryGridSetDropCallback(grid, __xuiInventoryGridTestDrop, &state) == XUI_OK &&
		xuiLayout(context) == XUI_OK, "set up capture transfer");
	if (transfer == 1) {
		XUI_TEST_CHECK(xuiInventoryGridSetSelectCallback(grid, __xuiInventoryAuditTransferOnSelect, &probe) == XUI_OK,
			"register capture-transferring selection callback");
	} else if (transfer == 2) {
		XUI_TEST_CHECK(xuiInventoryGridSetDragCallback(grid, __xuiInventoryAuditTransferOnDrag, &probe) == XUI_OK,
			"register capture-transferring drag callback");
	}
	if (transfer != 0) {
		xui_event_t event = {.iSize = sizeof(event), .pTarget = grid,
			.iType = XUI_EVENT_POINTER_DOWN, .iPointerType = XUI_POINTER_TYPE_MOUSE,
			.iButton = XUI_POINTER_BUTTON_LEFT, .iButtons = XUI_POINTER_BUTTON_LEFT, .fX = 8, .fY = 8};
		XUI_TEST_CHECK(xuiDispatchEvent(context, &event) == XUI_OK, "dispatch callback capture press");
		if (transfer == 2) {
			XUI_TEST_CHECK(xuiGetPointerCapture(context) == grid && xuiInventoryGridGetActiveSlot(grid) == 0,
				"grid owns capture before drag callback");
			event.iType = XUI_EVENT_POINTER_MOVE;
			event.iButton = 0;
			event.fX = 32;
			XUI_TEST_CHECK(xuiDispatchEvent(context, &event) == XUI_OK, "dispatch callback capture move");
		}
		XUI_TEST_CHECK(probe.calls == 1 && probe.status == XUI_OK && xuiGetPointerCapture(context) == probe.next &&
			xuiInventoryGridGetCurrent(grid) == 0 && xuiInventoryGridGetSelected(grid, 0) &&
			xuiInventoryGridGetActiveSlot(grid) == -1 && xuiInventoryGridGetDragSource(grid) == -1 &&
			xuiInventoryGridGetDropTarget(grid) == -1,
			"capture transfer in a callback clears the gesture without undoing selection");
	} else {
		XUI_TEST_CHECK(xuiInputPointerDown(context, 8, 8, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
			__xuiInventoryGridTestDispatch(context) == XUI_OK && xuiGetPointerCapture(context) == grid &&
			xuiInputPointerMove(context, 32, 8, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
			__xuiInventoryGridTestDispatch(context) == XUI_OK && xuiInventoryGridGetDropTarget(grid) == 1 &&
			xuiInputPointerUp(context, 32, 8, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
			xuiSetPointerCapture(context, probe.next) == XUI_OK &&
			__xuiInventoryGridTestDispatch(context) == XUI_OK, "queue a release before capture transfers");
		XUI_TEST_CHECK(state.iActivates == 0 && state.iDropCalls == 0 &&
			xuiInventoryGridGetActiveSlot(grid) == -1 && xuiInventoryGridGetDragSource(grid) == -1 &&
			xuiGetPointerCapture(context) == probe.next, "a queued release cannot commit after capture transfers");
	}
cleanup:
	if (context != NULL) (void)xuiDestroyChecked(context);
	return !iFailed;
}

static int __xuiInventoryAuditUnfocusable(int metadata)
{
	xui_context context = NULL;
	xui_widget grid = NULL;
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	xui_inventory_grid_test_state_t state = {0};
	int iFailed = 0;
	const uint32_t focus = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS);
	XUI_TEST_CHECK(__xuiInventoryAuditCreate(&context, &grid, 16, 96, 30, 4, NULL) &&
		xuiLayout(context) == XUI_OK && xuiWidgetSetFocusable(grid, 0) == XUI_OK &&
		xuiInventoryGridSetSelectCallback(grid, __xuiInventoryGridTestSelect, &state) == XUI_OK,
		"set up non-focusable inventory");
	if (metadata) {
		XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(grid, 0, &node) == XUI_OK &&
			(node.iState & XUI_ACCESSIBLE_STATE_FOCUSABLE) == 0 && (node.iActions & focus) == 0 &&
			xuiWidgetGetAccessibleNode(grid, 13, &node) == XUI_OK &&
			(node.iState & XUI_ACCESSIBLE_STATE_FOCUSABLE) == 0 && (node.iActions & focus) == 0 &&
			(node.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_SELECTION)) != 0,
			"non-focusable inventory exposes selection but not focus");
	} else {
		XUI_TEST_CHECK(xuiWidgetPerformAccessibleAction(grid, 14, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL) == XUI_OK &&
			xuiGetFocusWidget(context) == NULL && xuiInventoryGridGetCurrent(grid) == 12 &&
			xuiInventoryGridGetSelected(grid, 12) && state.iSelects == 1 && state.iLastSelect == 12 &&
			xuiWidgetGetAccessibleNode(grid, 13, &node) == XUI_OK &&
			(node.iState & XUI_ACCESSIBLE_STATE_SELECTED) != 0 &&
			(node.iState & (XUI_ACCESSIBLE_STATE_FOCUSED | XUI_ACCESSIBLE_STATE_OFFSCREEN)) == 0,
			"accessible selection reveals the slot without forcing keyboard focus");
	}
cleanup:
	if (context != NULL) (void)xuiDestroyChecked(context);
	return !iFailed;
}

enum { INVENTORY_PIXEL_W = 85, INVENTORY_PIXEL_H = 60 };

static int __xuiInventoryAuditReadPixels(void)
{
	xui_context context = NULL;
	xui_widget grid = NULL;
	xui_surface surface = NULL;

	int iFailed = 0;
	const float scales[] = {1.0f, 1.25f, 2.0f};
	const unsigned char color[] = {32, 184, 92, 255};
	xui_inventory_grid_colors_t colors = {.iSize = sizeof(colors),
		.iEmptyColor = XUI_COLOR_RGBA(32, 184, 92, 255)};
	xui_surface_desc_t desc = {XUI_SURFACE_KIND_TEXTURE, XUI_SURFACE_FORMAT_RGBA8,
		INVENTORY_PIXEL_W, INVENTORY_PIXEL_H, XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	xui_rect_i_t clip = {0, 0, INVENTORY_PIXEL_W, INVENTORY_PIXEL_H};
	unsigned char pixels[INVENTORY_PIXEL_H][INVENTORY_PIXEL_W][4];
	XUI_TEST_CHECK(__xuiInventoryAuditCreate(&context, &grid, 20, INVENTORY_PIXEL_W, INVENTORY_PIXEL_H, 5, NULL) &&
		xuiWidgetSetPadding(grid, (xui_thickness_t){7, 5, 11, 8}) == XUI_OK &&
		xuiInventoryGridSetMetrics(grid, 20.1f, 4.3f, 0.1f, 2, 0) == XUI_OK &&
		xuiInventoryGridSetColors(grid, &colors) == XUI_OK &&
		xuiSurfaceCreate(context, &surface, &desc) == XUI_OK, "set up native inventory readback");
	for (int i = 0; i < 3; ++i) {
		XUI_TEST_CHECK(xuiSetVirtualDpi(context, scales[i]) == XUI_OK && xuiLayout(context) == XUI_OK &&
			xuiInventoryGridSetScrollOffset(grid, 5.25f, 10.5f + i) == XUI_OK &&
			xuiSurfaceClear(surface, 0) == XUI_OK &&
			xuiRender(context, surface, &clip, 1) == XUI_OK &&
			xuiSurfaceReadRGBA(surface, pixels, INVENTORY_PIXEL_W * 4) == XUI_OK,
			"read native grid pixels after fractional scrolling");
		xui_rect_t rects[20];
		for (int k = 0; k < 20; ++k) {
			XUI_TEST_CHECK(xuiInventoryGridGetSlotRect(grid, k, &rects[k]) == XUI_OK, "read native slot rect");
		}
		xui_rect_t viewport = xuiWidgetGetContentRect(grid);
		int painted = 0;
		for (int y = 0; y < INVENTORY_PIXEL_H; ++y) {
			for (int x = 0; x < INVENTORY_PIXEL_W; ++x) {
				int expected = 0;
				if (x >= viewport.fX && x < viewport.fX + viewport.fW &&
				    y >= viewport.fY && y < viewport.fY + viewport.fH) {
					for (int k = 0; k < 20; ++k) {
						xui_rect_t t = rects[k];
						if (x >= t.fX && x < t.fX + t.fW && y >= t.fY && y < t.fY + t.fH) {
							expected = 1;
							break;
						}
					}
				}
				int actual = memcmp(pixels[y][x], color, sizeof(color)) == 0;
				if (actual != expected) {
					printf("Native DPI %.2f pixel (%d,%d): rgba=%u,%u,%u,%u, expected slot=%d\n",
						scales[i], x, y, pixels[y][x][0], pixels[y][x][1], pixels[y][x][2], pixels[y][x][3], expected);
					XUI_TEST_CHECK(0, "native slot pixels match the clipped half-open geometry");
				}
				painted += actual;
			}
		}
		XUI_TEST_CHECK(painted > 0, "native readback has visible slots");
		printf("InventoryGrid native DPI %.2f: %d of %d pixels are visible slots\n",
			scales[i], painted, INVENTORY_PIXEL_W * INVENTORY_PIXEL_H);
	}
cleanup:
	if (context != NULL) (void)xuiDestroyChecked(context);
	if (surface != NULL) xuiSurfaceReleaseChecked(surface);
	return !iFailed;
}

static int __xuiInventoryAuditNativeFrame(void* user)
{
	int status = xgeBegin();
	if (status == XGE_OK) {
		*(int*)user = __xuiInventoryAuditReadPixels();
		status = xgeEnd();
	}
	xgeQuit();
	return status;
}

static int __xuiInventoryAuditNativePixels(void)
{
#ifdef _WIN32
	char name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	snprintf(name, sizeof(name), "XUI-Inventory-Audit-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (desktop == NULL || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop != NULL) CloseDesktop(desktop);
		return 2;
	}
#endif
	xge_desc_t desc = {.iWidth = INVENTORY_PIXEL_W, .iHeight = INVENTORY_PIXEL_H,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP, .sTitle = "InventoryGrid readback"};
	int passed = 0;
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(__xuiInventoryAuditNativeFrame, &passed);
		xgeUnit();
	}
#ifdef _WIN32
	SetThreadDesktop(original);
	CloseDesktop(desktop);
#endif
	if (status != XGE_OK) fprintf(stderr, "InventoryGrid native backend status=%d\n", status);
	return status != XGE_OK ? 2 : !passed;
}

typedef struct inventory_split_probe_t {
	int calls;
	int nestedStatus;
	int openStatus;
} inventory_split_probe_t;

static void __xuiInventoryAuditReopenSplit(xui_widget grid, int slot, int count, void* user)
{
	inventory_split_probe_t* probe = user;
	if (++probe->calls != 1) return;
	probe->nestedStatus = xuiInventoryGridCommitSplitPopup(grid);
	probe->openStatus = xuiInventoryGridOpenSplitPopup(grid, 1, 24, 4);
}

static int __xuiInventoryAuditSplit(void)
{
	xui_context context = NULL;
	xui_widget grid = NULL;
	xui_inventory_slot_t slot;
	inventory_split_probe_t probe = {.openStatus = XUI_ERROR_INVALID_STATE};
	int iFailed = 0;
	XUI_TEST_CHECK(__xuiInventoryAuditCreate(&context, &grid, 2, 320, 180, 2, NULL) &&
		xuiLayout(context) == XUI_OK, "set up audit split");
	__xuiInventoryGridTestSlot(&slot, 0, 10, 8, "First", NULL, 0);
	XUI_TEST_CHECK(xuiInventoryGridSetSlot(grid, 0, &slot) == XUI_OK, "add first stack");
	__xuiInventoryGridTestSlot(&slot, 1, 11, 6, "Second", NULL, 0);
	XUI_TEST_CHECK(xuiInventoryGridSetSlot(grid, 1, &slot) == XUI_OK &&
		xuiInventoryGridSetSplitCallback(grid, __xuiInventoryAuditReopenSplit, &probe) == XUI_OK &&
		xuiInventoryGridOpenSplitPopup(grid, 0, 8, 4) == XUI_OK &&
		xuiInventoryGridCommitSplitPopup(grid) == XUI_OK &&
		probe.calls == 1 && probe.nestedStatus == XUI_ERROR_INVALID_STATE && probe.openStatus == XUI_OK &&
		xuiInventoryGridIsSplitPopupOpen(grid) && xuiInventoryGridGetSplitSlot(grid) == 1 &&
		xuiInventoryGridGetSplitCount(grid) == 3, "split rejects recursive commit and keeps the callback's replacement");
cleanup:
	if (context != NULL) (void)xuiDestroyChecked(context);
	return !iFailed;
}

int main(int argc, char** argv)
{
	if (argc == 2 && strcmp(argv[1], "existing") != 0) {
		if (strcmp(argv[1], "drop") == 0) return !__xuiInventoryAuditDrop();
		if (strcmp(argv[1], "keyboard") == 0) return !__xuiInventoryAuditKeyboard();
		if (strcmp(argv[1], "clip") == 0) return !__xuiInventoryAuditClip();
		if (strcmp(argv[1], "range") == 0) return !__xuiInventoryAuditRange();
		if (strcmp(argv[1], "a11y") == 0) return !__xuiInventoryAuditA11y();
		if (strcmp(argv[1], "ancestor") == 0) return !__xuiInventoryAuditAncestor();
		if (strcmp(argv[1], "split") == 0) return !__xuiInventoryAuditSplit();
		if (strcmp(argv[1], "fractional-hit") == 0) return !__xuiInventoryAuditFractionalHit();
		if (strcmp(argv[1], "queued-capture") == 0) return !__xuiInventoryAuditCapture(0);
		if (strcmp(argv[1], "select-capture") == 0) return !__xuiInventoryAuditCapture(1);
		if (strcmp(argv[1], "drag-capture") == 0) return !__xuiInventoryAuditCapture(2);
		if (strcmp(argv[1], "unfocusable-metadata") == 0) return !__xuiInventoryAuditUnfocusable(1);
		if (strcmp(argv[1], "unfocusable-selection") == 0) return !__xuiInventoryAuditUnfocusable(0);
		if (strcmp(argv[1], "native-pixels") == 0) return __xuiInventoryAuditNativePixels();
		return 2;
	}
	xui_test_recorder_t tProxyState;
	xui_inventory_grid_test_state_t tState;
	xui_context pContext;
	xui_context pTempContext;
	xui_widget pRoot;
	xui_widget pGrid;
	xui_widget pChild;
	xui_widget pTempGrid;
	xui_surface pTarget;
	xui_surface pIcon;
	xui_surface pCache;
	xui_font pFont;
	xui_font pAltFont;
	xui_inventory_grid_desc_t tDesc;
	xui_inventory_grid_layout_t tLayout;
	xui_inventory_grid_layout_t tCompactLayout;
	xui_inventory_grid_colors_t tColors;
	xui_style_property_t arrStyle[3];
	xui_inventory_slot_t tSlot;
	xui_inventory_slot_t tOutSlot;
	xui_accessible_node_t tAccessible;
	xui_inventory_hit_t tHit;
	xui_inventory_visible_range_t tVisibleRange;
	xui_inventory_visible_range_t tPaintRange;
	xui_inventory_slot_query_t tQuery;
	xui_inventory_gamepad_profile_t tGamepadProfile;
	xui_inventory_grid_reentry_state_t tReentry;
	xui_event_t tPointer;
	xui_rect_t tSlot0;
	xui_rect_t tSlot2;
	xui_rect_t tSlot5;
	xui_rect_t tSlot4;
	xui_rect_t tSlot6;
	xui_rect_t tStyledSlot4;
	xui_rect_t tWorld;
	xui_rect_t tTooltipRect;
	xui_rect_i_t tFullRect;
	xui_vec2_t tNatural;
	xui_vec2_t tMeasured;
	xui_scroll_model_t* pScroll;
	xui_widget pSplitInput;
	xui_widget pSplitPopup;
	xui_widget pSplitContent;
	xui_widget pSplitTitle;
	xui_widget pSplitCancel;
	xui_widget pSplitOk;
	xui_animation_object_t* pAnimation;
	xvalue* pXsonValue;
	xvalue* pSavedXsonValue;
	xvalue* pKind;
	xvalue* pSlots;
	const char* sKind;
	const char* sXsonPath;
	uint32_t iAnimationFlags;
	uint32_t iAnimationTint;
	float fAnimationScale;
	float fScrollX;
	float fScrollY;
	char sXson[32768];
	int arrQuerySlots[32];
	int iQueryCount;
	int iMinCount;
	int iMeshDrawBefore;
	int iCallbackCalls;
	int iChangeBefore;
	int iCurrentBefore;
	int iActivatesBefore;
	int iSelectedCount;
	int i;
	int iFailed;
	int iRet;

	pContext = NULL;
	pTempContext = NULL;
	pRoot = NULL;
	pGrid = NULL;
	pChild = NULL;
	pTempGrid = NULL;
	pTarget = NULL;
	pIcon = NULL;
	pCache = NULL;
	pFont = NULL;
	pAltFont = NULL;
	pXsonValue = NULL;
	pSavedXsonValue = NULL;
	sXsonPath = "build\\xui_inventory_grid_state.xson";
	iFailed = 0;
	memset(&tState, 0, sizeof(tState));
	tState.iDropAccept = 1;
	xuiTestRecorderInit(&tProxyState);

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && pContext != NULL, "context create");
	iRet = xuiTestRecord(pContext, &tProxyState.hooks);
	XUI_TEST_CHECK(iRet == XUI_OK, "group set");
	iRet = tProxyState.hooks.fontLoadMemory(&tProxyState.hooks, &pFont, "inventorygrid", 13, 13.0f, XUI_FONT_FORMAT_TTF);
	XUI_TEST_CHECK(iRet == XUI_OK && pFont != NULL, "font create");
	iRet = tProxyState.hooks.fontLoadMemory(&tProxyState.hooks, &pAltFont,
		"inventorygrid-alt", 17, 15.0f, XUI_FONT_FORMAT_TTF);
	XUI_TEST_CHECK(iRet == XUI_OK && pAltFont != NULL, "alternate font create");
	iRet = xuiSetDefaultFont(pContext, pFont);
	XUI_TEST_CHECK(iRet == XUI_OK, "default font");
	iRet = xuiInputViewport(pContext, 360.0f, 240.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "viewport");
	iRet = xuiTestSurfaceCreate(&tProxyState, &pIcon, 24, 24, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && pIcon != NULL, "icon surface create");

	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK && pRoot != NULL, "root create");
	(void)xuiWidgetSetRect(pRoot, (xui_rect_t){0.0f, 0.0f, 360.0f, 240.0f});
	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "root set");

	__xuiInventoryGridTestSlot(&tSlot, 0, 1, 1, "Invalid", "", XUI_COLOR_WHITE);
	tSlot.iSize = sizeof(tSlot) - 1u;
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.arrSlots = &tSlot;
	tDesc.iSlotCount = 1;
	pTempGrid = pRoot;
	iRet = xuiInventoryGridCreate(pContext, &pTempGrid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && pTempGrid == NULL, "descriptor rejects malformed initial slot");
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pFont = pAltFont;
	XUI_TEST_CHECK(xuiInventoryGridCreate(pContext, &pTempGrid, &tDesc) == XUI_OK && pTempGrid != NULL,
		"create custom-font inventory");
	pSplitPopup = xuiInventoryGridGetSplitPopupWidget(pTempGrid);
	pSplitContent = (pSplitPopup != NULL) ? xuiPopupGetContentWidget(pSplitPopup) : NULL;
	pSplitTitle = (pSplitContent != NULL) ? xuiWidgetGetFirstChild(pSplitContent) : NULL;
	pSplitInput = (pSplitTitle != NULL) ? xuiWidgetGetNextSibling(pSplitTitle) : NULL;
	pSplitCancel = (pSplitInput != NULL) ? xuiWidgetGetNextSibling(pSplitInput) : NULL;
	pSplitOk = (pSplitCancel != NULL) ? xuiWidgetGetNextSibling(pSplitCancel) : NULL;
	XUI_TEST_CHECK(pSplitTitle != NULL && pSplitInput != NULL && pSplitCancel != NULL && pSplitOk != NULL &&
		xuiLabelGetFont(pSplitTitle) == pAltFont && xuiNumericInputGetFont(pSplitInput) == pAltFont &&
		xuiButtonGetFont(pSplitCancel) == pAltFont && xuiButtonGetFont(pSplitOk) == pAltFont,
		"split popup inherits inventory descriptor font");
	xuiWidgetDestroy(pTempGrid);
	pTempGrid = NULL;
	pSplitPopup = NULL;
	pSplitContent = NULL;
	pSplitTitle = NULL;
	pSplitInput = NULL;
	pSplitCancel = NULL;
	pSplitOk = NULL;

	memset(&tLayout, 0, sizeof(tLayout));
	tLayout.iSize = sizeof(tLayout);
	tLayout.iColumns = 4;
	tLayout.iSelectionMode = XUI_INVENTORY_SELECTION_MULTI;
	tLayout.fSlotSize = 36.0f;
	tLayout.fSlotGap = 4.0f;
	tLayout.fPadding = 6.0f;
	tLayout.fIconPadding = 7.0f;
	tLayout.fBorderWidth = 1.0f;
	tLayout.fWheelStep = 40.0f;
	tLayout.fDragThreshold = 4.0f;
	memset(&tColors, 0, sizeof(tColors));
	tColors.iSize = sizeof(tColors);
	tColors.iSelectedColor = XUI_COLOR_RGBA(44, 126, 214, 255);
	tColors.iDropColor = XUI_COLOR_RGBA(40, 170, 110, 255);
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pFont = pFont;
	tDesc.iSlotCount = 24;
	tDesc.tLayout = tLayout;
	tDesc.tColors = tColors;
	tDesc.bHasLayout = 1;
	tDesc.bHasColors = 1;
	iRet = xuiInventoryGridCreate(pContext, &pGrid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pGrid != NULL, "inventory create");
	iRet = xuiWidgetMeasure(pGrid,
		(xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tNatural);
	XUI_TEST_CHECK(iRet == XUI_OK && tNatural.fX > 100.0f && tNatural.fY > 80.0f,
		"inventory intrinsic viewport exceeds finite constraint");
	iRet = xuiWidgetMeasure(pGrid, (xui_vec2_t){100.0f, 80.0f}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 100.0f && tMeasured.fY == 80.0f,
		"inventory finite measure constraint");
	iRet = xuiWidgetMeasure(pGrid,
		(xui_vec2_t){100.0f, XUI_LAYOUT_UNBOUNDED}, &tMeasured);
	XUI_TEST_CHECK(iRet == XUI_OK && tMeasured.fX == 100.0f &&
		tMeasured.fY == tNatural.fY, "inventory single-axis measure constraint");
	XUI_TEST_CHECK(xuiInventoryGridGetType(pContext) != NULL, "inventory type");
	{
		const char* arrPaintOnlyProperties[] = {
			"inventory.icon.padding",
			"inventory.border.width",
			"inventory.wheel.step",
			"inventory.drag.threshold",
			"font.name"
		};
		xui_style_property_info_t tPropertyInfo;
		uint32_t iPropertyId;

		for ( i = 0; i < (int)(sizeof(arrPaintOnlyProperties) /
			sizeof(arrPaintOnlyProperties[0])); i++ ) {
			iPropertyId = xuiStyleFindProperty(pContext, arrPaintOnlyProperties[i]);
			memset(&tPropertyInfo, 0, sizeof(tPropertyInfo));
			tPropertyInfo.iSize = sizeof(tPropertyInfo);
			iRet = xuiStyleGetPropertyInfo(pContext, iPropertyId, &tPropertyInfo);
			XUI_TEST_CHECK(iPropertyId != 0u && iRet == XUI_OK &&
				(tPropertyInfo.iDirtyFlags & XUI_WIDGET_DIRTY_LAYOUT) == 0u &&
				(tPropertyInfo.iDirtyFlags & XUI_WIDGET_DIRTY_CACHE) != 0u,
				"inventory paint-only style avoids relayout");
		}
	}
	XUI_TEST_CHECK(xuiInventoryGridGetFont(pGrid) == pFont, "inventory font from descriptor");
	XUI_TEST_CHECK(xuiInventoryGridSetFont(pGrid, NULL) == XUI_OK && xuiInventoryGridGetFont(pGrid) == pFont, "inventory default font");
	XUI_TEST_CHECK(xuiInventoryGridSetFont(pGrid, pFont) == XUI_OK && xuiInventoryGridGetFont(pGrid) == pFont, "inventory explicit font");
	(void)xuiWidgetSetRect(pGrid, (xui_rect_t){20.0f, 20.0f, 180.0f, 120.0f});
	iRet = xuiWidgetAddChild(pRoot, pGrid);
	XUI_TEST_CHECK(iRet == XUI_OK, "add inventory");
	iRet = xuiWidgetCreate(pContext, &pChild);
	XUI_TEST_CHECK(iRet == XUI_OK && pChild != NULL, "inventory descendant create");
	XUI_TEST_CHECK(xuiWidgetSetHitTestVisible(pChild, 0) == XUI_OK &&
		xuiWidgetAddChild(pGrid, pChild) == XUI_OK, "inventory descendant add");

	iRet = xuiInventoryGridSetSelectCallback(pGrid, __xuiInventoryGridTestSelect, &tState);
	XUI_TEST_CHECK(iRet == XUI_OK, "select callback");
	iRet = xuiInventoryGridSetActivateCallback(pGrid, __xuiInventoryGridTestActivate, &tState);
	XUI_TEST_CHECK(iRet == XUI_OK, "activate callback");
	iRet = xuiInventoryGridSetContextCallback(pGrid, __xuiInventoryGridTestContext, &tState);
	XUI_TEST_CHECK(iRet == XUI_OK, "context callback");
	static const xrtownershipops tCallbackOps = {__xuiInventoryGridTestCallbackCount, __xuiInventoryGridTestCallbackTrace};
	const xui_callback_owner_t tCallbackOwner = {{&tState, &tCallbackOps},
		__xuiInventoryGridTestCallbackHold, __xuiInventoryGridTestCallbackDrop};
	tState.iCallbackRefs = 1;
	iRet = xuiInventoryGridSetDragCallbackOwned(pGrid, __xuiInventoryGridTestDrag, &tState, &tCallbackOwner);
	XUI_TEST_CHECK(iRet == XUI_OK, "drag callback");
	iRet = xuiInventoryGridSetDropCallbackOwned(pGrid, __xuiInventoryGridTestDrop, &tState, &tCallbackOwner);
	XUI_TEST_CHECK(iRet == XUI_OK, "drop callback");
	iRet = xuiInventoryGridSetSplitCallback(pGrid, __xuiInventoryGridTestSplit, &tState);
	XUI_TEST_CHECK(iRet == XUI_OK, "split callback");
	iRet = xuiInventoryGridSetTooltipCallbackOwned(pGrid, __xuiInventoryGridTestOwnedTooltip, &tState, &tCallbackOwner);
	XUI_TEST_CHECK(iRet == XUI_OK, "tooltip callback");
	XUI_TEST_CHECK(tState.iCallbackRefs == 4, "grid holds each callback");
	iRet = xuiInventoryGridSetRenderCallback(pGrid, __xuiInventoryGridTestRender, &tState);
	XUI_TEST_CHECK(iRet == XUI_OK, "render callback");
	iRet = xuiInventoryGridSetAnimationRenderCallback(pGrid, __xuiInventoryGridTestAnimationRender, &tState);
	XUI_TEST_CHECK(iRet == XUI_OK, "animation render callback");

	__xuiInventoryGridTestSlot(&tSlot, 0, 100, 12, "Sword", "1", XUI_COLOR_RGBA(90, 176, 118, 255));
	tSlot.pIcon = pIcon;
	tSlot.tIconSrc = (xui_rect_t){0.0f, 0.0f, 24.0f, 24.0f};
	tSlot.iFlags |= XUI_INVENTORY_SLOT_DURABILITY | XUI_INVENTORY_SLOT_COOLDOWN;
	tSlot.fCooldownRate = 0.35f;
	iRet = xuiInventoryGridSetSlot(pGrid, 0, &tSlot);
	XUI_TEST_CHECK(iRet == XUI_OK, "set slot 0");
	__xuiInventoryGridTestSlot(&tSlot, 2, 102, 1, "Shield", "2", XUI_COLOR_RGBA(94, 148, 220, 255));
	tSlot.iFlags |= XUI_INVENTORY_SLOT_COOLDOWN | XUI_INVENTORY_SLOT_COOLDOWN_RADIAL;
	tSlot.fCooldownRate = 0.66f;
	iRet = xuiInventoryGridSetSlot(pGrid, 2, &tSlot);
	XUI_TEST_CHECK(iRet == XUI_OK, "set slot 2");
	__xuiInventoryGridTestSlot(&tSlot, 5, 100, 20, "Potion", "5", XUI_COLOR_RGBA(208, 142, 74, 255));
	iRet = xuiInventoryGridSetSlot(pGrid, 5, &tSlot);
	XUI_TEST_CHECK(iRet == XUI_OK, "set slot 5");
	__xuiInventoryGridTestSlot(&tSlot, 23, 123, 3, "Gem", "Q", XUI_COLOR_RGBA(162, 106, 220, 255));
	tSlot.pIcon = pIcon;
	tSlot.tIconSrc = (xui_rect_t){0.0f, 0.0f, 24.0f, 24.0f};
	tSlot.iFlags |= XUI_INVENTORY_SLOT_COOLDOWN | XUI_INVENTORY_SLOT_COOLDOWN_RADIAL;
	tSlot.fCooldownRate = 0.5f;
	iRet = xuiInventoryGridSetSlot(pGrid, 23, &tSlot);
	XUI_TEST_CHECK(iRet == XUI_OK, "set slot 23");
	__xuiInventoryGridTestSlot(&tSlot, 6, 0, 0, NULL, NULL, 0u);
	tSlot.iFlags |= XUI_INVENTORY_SLOT_LOCKED;
	iRet = xuiInventoryGridSetSlot(pGrid, 6, &tSlot);
	XUI_TEST_CHECK(iRet == XUI_OK, "set locked slot");
	__xuiInventoryGridTestSlot(&tSlot, 1, 201, 1, NULL, NULL, XUI_COLOR_WHITE);
	memset(tSlot.sText, 'a', sizeof(tSlot.sText));
	tSlot.sText[sizeof(tSlot.sText) - 2u] = (char)0xE4;
	tSlot.sText[sizeof(tSlot.sText) - 1u] = '\0';
	XUI_TEST_CHECK(xuiInventoryGridSetSlot(pGrid, 1, &tSlot) == XUI_OK, "set truncated utf8 slot");
	XUI_TEST_CHECK(xuiInventoryGridGetSlot(pGrid, 1, &tOutSlot) == XUI_OK &&
		strlen(tOutSlot.sText) == sizeof(tOutSlot.sText) - 2u &&
		(unsigned char)tOutSlot.sText[sizeof(tOutSlot.sText) - 3u] == (unsigned char)'a', "slot text trims incomplete utf8");
	XUI_TEST_CHECK(xuiInventoryGridClearSlot(pGrid, 1) == XUI_OK, "clear truncated utf8 slot");

	XUI_TEST_CHECK(xuiInventoryGridGetSlotCount(pGrid) == 24, "slot count");
	iRet = xuiInventoryGridGetSlot(pGrid, 0, &tOutSlot);
	XUI_TEST_CHECK(iRet == XUI_OK && tOutSlot.iItemId == 100 && tOutSlot.iCount == 12 && strcmp(tOutSlot.sHotkey, "1") == 0, "slot roundtrip");
	iRet = xuiInventoryGridGetLayout(pGrid, &tLayout);
	XUI_TEST_CHECK(iRet == XUI_OK && tLayout.iColumns == 4 && tLayout.iSelectionMode == XUI_INVENTORY_SELECTION_MULTI, "layout roundtrip");
	iRet = xuiInventoryGridGetColors(pGrid, &tColors);
	XUI_TEST_CHECK(iRet == XUI_OK && tColors.iSelectedColor == XUI_COLOR_RGBA(44, 126, 214, 255), "colors roundtrip");

	iChangeBefore = xuiInventoryGridGetChangeCount(pGrid);
	iRet = xuiInventoryGridSetSlot(pGrid, 0, &tOutSlot);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiInventoryGridGetChangeCount(pGrid) == iChangeBefore, "identical slot is idempotent");
	tSlot = tOutSlot;
	tSlot.iSize = sizeof(tSlot) - 1u;
	XUI_TEST_CHECK(xuiInventoryGridSetSlot(pGrid, 0, &tSlot) == XUI_ERROR_INVALID_ARGUMENT, "undersized slot rejected");
	tSlot = tOutSlot;
	tSlot.fCooldownRate = NAN;
	XUI_TEST_CHECK(xuiInventoryGridSetSlot(pGrid, 0, &tSlot) == XUI_ERROR_INVALID_ARGUMENT, "nan slot rate rejected");
	tSlot = tOutSlot;
	tSlot.tIconSrc.fW = INFINITY;
	XUI_TEST_CHECK(xuiInventoryGridSetSlot(pGrid, 0, &tSlot) == XUI_ERROR_INVALID_ARGUMENT, "infinite icon rect rejected");
	tColors.iSize = sizeof(tColors) - 1u;
	XUI_TEST_CHECK(xuiInventoryGridSetColors(pGrid, &tColors) == XUI_ERROR_INVALID_ARGUMENT, "undersized colors rejected");
	iRet = xuiInventoryGridGetLayout(pGrid, &tLayout);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout before invalid input");
	tLayout.iSelectionMode = 999;
	XUI_TEST_CHECK(xuiInventoryGridSetLayout(pGrid, &tLayout) == XUI_ERROR_INVALID_ARGUMENT, "invalid selection mode rejected");
	XUI_TEST_CHECK(xuiInventoryGridSetMetrics(pGrid, NAN, 1.0f, 1.0f, 1.0f, 1.0f) == XUI_ERROR_INVALID_ARGUMENT, "nan metrics rejected");
	XUI_TEST_CHECK(xuiInventoryGridHitTest(pGrid, NAN, 10.0f, &tHit) == XUI_ERROR_INVALID_ARGUMENT, "nan hit coordinate rejected");
	XUI_TEST_CHECK(xuiInventoryGridSetSlotAnimation(pGrid, 0, NULL, 0u, NAN, 0u) == XUI_ERROR_INVALID_ARGUMENT, "nan animation scale rejected");

	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout");
	xuiWidgetClearDirty(pGrid, XUI_WIDGET_DIRTY_ALL);
	XUI_TEST_CHECK(xuiInventoryGridSetFont(pGrid, pAltFont) == XUI_OK &&
		(xuiWidgetGetDirtyFlags(pGrid) & XUI_WIDGET_DIRTY_LAYOUT) == 0u &&
		(xuiWidgetGetDirtyFlags(pGrid) & XUI_WIDGET_DIRTY_CACHE) != 0u,
		"inventory font change invalidates paint without relayout");
	XUI_TEST_CHECK(xuiInventoryGridSetFont(pGrid, pFont) == XUI_OK,
		"restore inventory font");
	xuiWidgetClearDirty(pGrid, XUI_WIDGET_DIRTY_ALL);
	XUI_TEST_CHECK(xuiInventoryGridSetMetrics(pGrid, 36.0f, 4.0f, 6.0f, 8.0f, 2.0f) == XUI_OK &&
		(xuiWidgetGetDirtyFlags(pGrid) & XUI_WIDGET_DIRTY_LAYOUT) == 0u &&
		(xuiWidgetGetDirtyFlags(pGrid) & XUI_WIDGET_DIRTY_CACHE) != 0u,
		"icon and border metrics invalidate paint without relayout");
	XUI_TEST_CHECK(xuiInventoryGridSetMetrics(pGrid, 36.0f, 4.0f, 6.0f, 7.0f, 1.0f) == XUI_OK,
		"restore paint-only inventory metrics");
	xuiWidgetClearDirty(pGrid, XUI_WIDGET_DIRTY_ALL);
	XUI_TEST_CHECK(xuiInventoryGridSetMetrics(pGrid, 37.0f, 4.0f, 6.0f, 7.0f, 1.0f) == XUI_OK &&
		(xuiWidgetGetDirtyFlags(pGrid) & XUI_WIDGET_DIRTY_LAYOUT) != 0u,
		"slot geometry metric still invalidates layout");
	XUI_TEST_CHECK(xuiInventoryGridSetMetrics(pGrid, 36.0f, 4.0f, 6.0f, 7.0f, 1.0f) == XUI_OK,
		"restore inventory geometry metrics");
	XUI_TEST_CHECK(xuiInventoryGridGetLayout(pGrid, &tLayout) == XUI_OK,
		"get layout before interaction-only update");
	tLayout.fWheelStep = 41.0f;
	tLayout.fDragThreshold = 5.0f;
	xuiWidgetClearDirty(pGrid, XUI_WIDGET_DIRTY_ALL);
	XUI_TEST_CHECK(xuiInventoryGridSetLayout(pGrid, &tLayout) == XUI_OK &&
		xuiWidgetGetDirtyFlags(pGrid) == 0u,
		"interaction-only layout update avoids visual invalidation");
	tLayout.fWheelStep = 40.0f;
	tLayout.fDragThreshold = 4.0f;
	XUI_TEST_CHECK(xuiInventoryGridSetLayout(pGrid, &tLayout) == XUI_OK,
		"restore interaction metrics");
	XUI_TEST_CHECK(xuiInventoryGridGetLayout(pGrid, &tCompactLayout) == XUI_OK,
		"get compact inventory layout");
	tCompactLayout.iColumns = 8;
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pFont = pFont;
	tDesc.iSlotCount = 3;
	tDesc.tLayout = tCompactLayout;
	tDesc.bHasLayout = 1;
	XUI_TEST_CHECK(xuiInventoryGridCreate(pContext, &pTempGrid, &tDesc) == XUI_OK && pTempGrid != NULL,
		"create compact fixed-column inventory");
	XUI_TEST_CHECK(xuiWidgetSetRect(pTempGrid, (xui_rect_t){20.0f, 160.0f, 320.0f, 60.0f}) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pTempGrid) == XUI_OK && xuiLayout(pContext) == XUI_OK,
		"layout compact fixed-column inventory");
	XUI_TEST_CHECK(xuiInventoryGridGetVisibleRange(pTempGrid, &tVisibleRange) == XUI_OK &&
		tVisibleRange.iTotalColumns == 3 && tVisibleRange.iTotalRows == 1,
		"fixed columns clamp to populated slot count");
	xuiWidgetDestroy(pTempGrid);
	pTempGrid = NULL;
	XUI_TEST_CHECK(xuiLayout(pContext) == XUI_OK, "layout after compact inventory destroy");
	tCompactLayout.iColumns = 3;
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pFont = pFont;
	tDesc.iSlotCount = 3;
	tDesc.tLayout = tCompactLayout;
	tDesc.bHasLayout = 1;
	XUI_TEST_CHECK(xuiInventoryGridCreate(pContext, &pTempGrid, &tDesc) == XUI_OK && pTempGrid != NULL,
		"create context reentry inventory");
	XUI_TEST_CHECK(xuiWidgetSetRect(pTempGrid, (xui_rect_t){200.0f, 160.0f, 150.0f, 60.0f}) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pTempGrid) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		xuiInventoryGridGetSlotRect(pTempGrid, 2, &tSlot2) == XUI_OK,
		"layout context reentry inventory");
	memset(&tReentry, 0, sizeof(tReentry));
	tReentry.iNewSlotCount = 1;
	XUI_TEST_CHECK(xuiInventoryGridSetSelectCallback(pTempGrid, __xuiInventoryGridTestMutatingSelect, &tReentry) == XUI_OK &&
		xuiInventoryGridSetContextCallback(pTempGrid, __xuiInventoryGridTestContext, &tState) == XUI_OK,
		"set context reentry callbacks");
	i = tState.iContexts;
	tWorld = xuiWidgetGetWorldRect(pTempGrid);
	memset(&tPointer, 0, sizeof(tPointer));
	tPointer.iSize = sizeof(tPointer);
	tPointer.iType = XUI_EVENT_CONTEXT_MENU;
	tPointer.pTarget = pTempGrid;
	tPointer.iPointerType = XUI_POINTER_TYPE_MOUSE;
	tPointer.iButton = XUI_POINTER_BUTTON_RIGHT;
	tPointer.fX = tWorld.fX + tSlot2.fX + 8.0f;
	tPointer.fY = tWorld.fY + tSlot2.fY + 8.0f;
	XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tPointer) == XUI_OK && tReentry.iCalls == 1 &&
		xuiInventoryGridGetSlotCount(pTempGrid) == 1 && tState.iContexts == i,
		"selection reentry suppresses stale context target");
	xuiWidgetDestroy(pTempGrid);
	pTempGrid = NULL;
	XUI_TEST_CHECK(xuiLayout(pContext) == XUI_OK, "layout after context reentry inventory destroy");
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNodeCount(pGrid) == 25, "accessible root and slot count");
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pGrid, 0, &tAccessible) == XUI_OK &&
		tAccessible.iRole == XUI_ACCESSIBLE_ROLE_LIST && tAccessible.iRowCount == 6 &&
		tAccessible.iColumnCount == 4 &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_MULTISELECTABLE) != 0u,
		"accessible multi-selection inventory root");
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pGrid, 1, &tAccessible) == XUI_OK &&
		tAccessible.iRole == XUI_ACCESSIBLE_ROLE_LIST_ITEM && strcmp(tAccessible.sName, "Sword") == 0 &&
		strcmp(tAccessible.sValue, "12") == 0 && tAccessible.iRow == 0 && tAccessible.iColumn == 0 &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_SELECTABLE) != 0u &&
		(tAccessible.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE)) != 0u,
		"accessible inventory slot");
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pGrid, 7, &tAccessible) == XUI_OK &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_DISABLED) != 0u &&
		xuiWidgetPerformAccessibleAction(pGrid, 8u, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL) == XUI_ERROR_INVALID_STATE,
		"accessible locked slot rejects action");
	XUI_TEST_CHECK(xuiWidgetPerformAccessibleAction(pGrid, 4u, XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL) == XUI_OK &&
		xuiInventoryGridGetSelected(pGrid, 2) && xuiInventoryGridGetCurrent(pGrid) == 2,
		"accessible slot selection");
	XUI_TEST_CHECK(xuiInventoryGridClearSelection(pGrid) == XUI_OK && xuiInventoryGridGetCurrent(pGrid) == -1,
		"clear accessible selection");
	iRet = xuiInventoryGridGetSlotRect(pGrid, 0, &tSlot0);
	XUI_TEST_CHECK(iRet == XUI_OK && tSlot0.fW == 36.0f && tSlot0.fH == 36.0f, "slot rect 0");
	iRet = xuiInventoryGridGetSlotRect(pGrid, 2, &tSlot2);
	XUI_TEST_CHECK(iRet == XUI_OK && tSlot2.fX > tSlot0.fX, "slot rect 2");
	iRet = xuiInventoryGridGetSlotRect(pGrid, 5, &tSlot5);
	XUI_TEST_CHECK(iRet == XUI_OK && tSlot5.fY > tSlot0.fY, "slot rect 5");
	iRet = xuiInventoryGridGetSlotRect(pGrid, 4, &tSlot4);
	XUI_TEST_CHECK(iRet == XUI_OK && tSlot4.fY > tSlot0.fY, "slot rect 4 fixed columns");
	iRet = xuiInventoryGridGetSlotRect(pGrid, 6, &tSlot6);
	XUI_TEST_CHECK(iRet == XUI_OK && tSlot6.fY > tSlot0.fY, "slot rect 6 fixed columns");

	iRet = xuiInventoryGridGetLayout(pGrid, &tLayout);
	XUI_TEST_CHECK(iRet == XUI_OK, "get layout before auto");
	tLayout.iColumns = 0;
	iRet = xuiInventoryGridSetLayout(pGrid, &tLayout);
	XUI_TEST_CHECK(iRet == XUI_OK, "set auto columns");
	(void)xuiWidgetSetRect(pGrid, (xui_rect_t){20.0f, 20.0f, 220.0f, 120.0f});
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout auto columns");
	iRet = xuiInventoryGridGetLayout(pGrid, &tLayout);
	XUI_TEST_CHECK(iRet == XUI_OK && tLayout.iColumns == 0, "get auto columns");
	iRet = xuiInventoryGridGetSlotRect(pGrid, 4, &tStyledSlot4);
	XUI_TEST_CHECK(iRet == XUI_OK && tStyledSlot4.fY == tSlot0.fY, "slot rect 4 auto columns");
	tLayout.iColumns = 4;
	iRet = xuiInventoryGridSetLayout(pGrid, &tLayout);
	XUI_TEST_CHECK(iRet == XUI_OK, "restore fixed columns");
	(void)xuiWidgetSetRect(pGrid, (xui_rect_t){20.0f, 20.0f, 180.0f, 120.0f});
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout fixed columns");
	memset(arrStyle, 0, sizeof(arrStyle));
	arrStyle[0].iSize = sizeof(arrStyle[0]);
	arrStyle[0].sName = "inventory.columns";
	arrStyle[0].tValue.iSize = sizeof(arrStyle[0].tValue);
	arrStyle[0].tValue.iType = XUI_STYLE_VALUE_INT;
	arrStyle[0].tValue.iInt = 5;
	arrStyle[1].iSize = sizeof(arrStyle[1]);
	arrStyle[1].sName = "inventory.slot.size";
	arrStyle[1].tValue.iSize = sizeof(arrStyle[1].tValue);
	arrStyle[1].tValue.iType = XUI_STYLE_VALUE_FLOAT;
	arrStyle[1].tValue.fFloat = 30.0f;
	arrStyle[2].iSize = sizeof(arrStyle[2]);
	arrStyle[2].sName = "inventory.background.color";
	arrStyle[2].tValue.iSize = sizeof(arrStyle[2].tValue);
	arrStyle[2].tValue.iType = XUI_STYLE_VALUE_COLOR;
	arrStyle[2].tValue.iColor = XUI_COLOR_RGBA(12, 34, 56, 255);
	iRet = xuiWidgetSetInlineStyle(pGrid, arrStyle, 3);
	XUI_TEST_CHECK(iRet == XUI_OK, "inline style set");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout inline style");
	iRet = xuiInventoryGridGetSlotRect(pGrid, 4, &tStyledSlot4);
	XUI_TEST_CHECK(iRet == XUI_OK && tStyledSlot4.fW == 30.0f && tStyledSlot4.fY == tSlot0.fY, "inline style metrics");
	iRet = xuiWidgetSetInlineStyle(pGrid, NULL, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "inline style clear");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout after style clear");
	tWorld = xuiWidgetGetWorldRect(pGrid);
	iRet = xuiInventoryGridHitTest(pGrid, tWorld.fX + tSlot0.fX + 18.0f, tWorld.fY + tSlot0.fY + 18.0f, &tHit);
	if ( !(iRet == XUI_OK && tHit.iSlot == 0 && tHit.iPart == XUI_INVENTORY_HIT_ICON) ) {
		printf("hit debug: ret=%d slot=%d part=%d world=(%d,%d,%d,%d) slot0=(%d,%d,%d,%d)\n",
			iRet, tHit.iSlot, tHit.iPart, tWorld.fX, tWorld.fY, tWorld.fW, tWorld.fH, tSlot0.fX, tSlot0.fY, tSlot0.fW, tSlot0.fH);
	}
	XUI_TEST_CHECK(iRet == XUI_OK && tHit.iSlot == 0 && tHit.iPart == XUI_INVENTORY_HIT_ICON, "hit icon");
	iCurrentBefore = xuiInventoryGridGetCurrent(pGrid);
	memset(&tPointer, 0, sizeof(tPointer));
	tPointer.iSize = sizeof(tPointer);
	tPointer.iType = XUI_EVENT_POINTER_DOWN;
	tPointer.pTarget = pChild;
	tPointer.iPointerType = XUI_POINTER_TYPE_MOUSE;
	tPointer.iButton = XUI_POINTER_BUTTON_LEFT;
	tPointer.iButtons = XUI_POINTER_BUTTON_LEFT;
	tPointer.fX = tWorld.fX + tSlot2.fX + 8.0f;
	tPointer.fY = tWorld.fY + tSlot2.fY + 8.0f;
	XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tPointer) == XUI_OK &&
		xuiInventoryGridGetCurrent(pGrid) == iCurrentBefore && xuiInventoryGridGetActiveSlot(pGrid) == -1,
		"descendant pointer event does not drive inventory");

	iRet = xuiInputPointerMove(pContext, tWorld.fX + tSlot0.fX + 8.0f, tWorld.fY + tSlot0.fY + 8.0f, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK, "pointer move");
	XUI_TEST_CHECK(xuiInventoryGridGetHoverSlot(pGrid) == 0, "hover slot");
	XUI_TEST_CHECK(xuiInventoryGridGetTooltipVisible(pGrid) != 0, "tooltip visible default");
	iRet = xuiUpdate(pContext, 0.22f);
	XUI_TEST_CHECK(iRet == XUI_OK, "tooltip update");
	tTooltipRect = xuiWidgetTooltipGetRect(pContext);
	XUI_TEST_CHECK(xuiWidgetTooltipIsOpen(pContext) != 0 && xuiWidgetTooltipGetOwner(pContext) == pGrid, "tooltip opens");
	XUI_TEST_CHECK(xuiInventoryGridGetTooltipSlot(pGrid) == 0 && tState.iTooltips > 0 && tState.iLastTooltipSlot == 0, "tooltip slot callback");
	XUI_TEST_CHECK(tState.iCallbackRefs == 4 && tState.iPeakCallbackRefs == 5, "tooltip invocation owns a temporary reference");
	XUI_TEST_CHECK(xuiInventoryGridSetTooltipCallback(pGrid, __xuiInventoryGridTestTooltip, &tState) == XUI_OK &&
		tState.iCallbackRefs == 3, "legacy tooltip retires the managed registration");
	XUI_TEST_CHECK(tTooltipRect.fW >= 200.0f && tTooltipRect.fH >= 58.0f, "tooltip rect");
	iRet = xuiInventoryGridSetTooltipVisible(pGrid, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiInventoryGridGetTooltipVisible(pGrid) == 0 && xuiInventoryGridGetTooltipSlot(pGrid) == -1, "tooltip hide");
	XUI_TEST_CHECK(xuiWidgetTooltipIsOpen(pContext) == 0, "tooltip closed");
	iRet = xuiInventoryGridSetTooltipVisible(pGrid, 1);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiInventoryGridGetTooltipVisible(pGrid) != 0, "tooltip show");
	iRet = xuiInputPointerDown(pContext, tWorld.fX + tSlot0.fX + 8.0f, tWorld.fY + tSlot0.fY + 8.0f, XUI_POINTER_BUTTON_LEFT, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK, "left down");
	XUI_TEST_CHECK(xuiInventoryGridGetCurrent(pGrid) == 0 && xuiInventoryGridGetSelected(pGrid, 0), "left select");
	iRet = xuiInputPointerUp(pContext, tWorld.fX + tSlot0.fX + 8.0f, tWorld.fY + tSlot0.fY + 8.0f, XUI_POINTER_BUTTON_LEFT, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK, "left up");
	XUI_TEST_CHECK(tState.iActivates == 1 && tState.iLastActivate == 0, "click activate");
	iActivatesBefore = tState.iActivates;
	iRet = xuiInputPointerDown(pContext, tWorld.fX + tSlot6.fX + 8.0f, tWorld.fY + tSlot6.fY + 8.0f, XUI_POINTER_BUTTON_LEFT, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK &&
		xuiInventoryGridGetActiveSlot(pGrid) == -1 && xuiGetPointerCapture(pContext) == NULL,
		"locked slot remains hoverable but does not capture");
	iRet = xuiInputPointerUp(pContext, tWorld.fX + tSlot6.fX + 8.0f, tWorld.fY + tSlot6.fY + 8.0f, XUI_POINTER_BUTTON_LEFT, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK &&
		tState.iActivates == iActivatesBefore, "locked slot does not activate");
	i = tState.iContexts;
	iRet = xuiInputPointerDown(pContext, tWorld.fX + tSlot6.fX + 8.0f, tWorld.fY + tSlot6.fY + 8.0f, XUI_POINTER_BUTTON_RIGHT, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK,
		"locked slot right down");
	iRet = xuiInputPointerUp(pContext, tWorld.fX + tSlot6.fX + 8.0f, tWorld.fY + tSlot6.fY + 8.0f, XUI_POINTER_BUTTON_RIGHT, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK &&
		tState.iContexts == i + 1 && tState.iLastContext == 6,
		"locked slot preserves context actions");
	iRet = xuiInputPointerDown(pContext, tWorld.fX + tSlot0.fX + 8.0f, tWorld.fY + tSlot0.fY + 8.0f, XUI_POINTER_BUTTON_LEFT, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK &&
		xuiGetPointerCapture(pContext) == pGrid, "capture before lost mouse button");
	iRet = xuiInputPointerMove(pContext, tWorld.fX + tSlot0.fX + 10.0f, tWorld.fY + tSlot0.fY + 10.0f, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK &&
		xuiGetPointerCapture(pContext) == NULL && xuiInventoryGridGetActiveSlot(pGrid) == -1,
		"lost mouse button cancels inventory capture");
	iCurrentBefore = xuiInventoryGridGetCurrent(pGrid);
	XUI_TEST_CHECK(xuiWidgetSetEnabled(pRoot, 0) == XUI_OK, "disable inventory ancestor");
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pGrid, 0, &tAccessible) == XUI_OK &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_DISABLED) != 0u,
		"accessible inventory reflects disabled ancestor");
	memset(&tPointer, 0, sizeof(tPointer));
	tPointer.iSize = sizeof(tPointer);
	tPointer.iType = XUI_EVENT_POINTER_DOWN;
	tPointer.pTarget = pGrid;
	tPointer.iPointerType = XUI_POINTER_TYPE_MOUSE;
	tPointer.iButton = XUI_POINTER_BUTTON_LEFT;
	tPointer.iButtons = XUI_POINTER_BUTTON_LEFT;
	tPointer.fX = tWorld.fX + tSlot2.fX + 8.0f;
	tPointer.fY = tWorld.fY + tSlot2.fY + 8.0f;
	XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tPointer) == XUI_OK && xuiInventoryGridGetCurrent(pGrid) == iCurrentBefore && xuiInventoryGridGetActiveSlot(pGrid) == -1, "effective disabled state blocks pointer input");
	XUI_TEST_CHECK(xuiWidgetSetEnabled(pRoot, 1) == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK,
		"restore inventory ancestor");
	XUI_TEST_CHECK(xuiWidgetSetVisible(pRoot, 0) == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK,
		"hide inventory ancestor");
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pGrid, 0, &tAccessible) == XUI_OK &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) != 0u && tAccessible.iActions == 0,
		"hidden inventory root is offscreen and inert");
	memset(&tAccessible, 0, sizeof(tAccessible));
	tAccessible.iSize = sizeof(tAccessible);
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNode(pGrid, 1, &tAccessible) == XUI_OK &&
		(tAccessible.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) != 0u && tAccessible.iActions == 0,
		"hidden inventory slot is offscreen and inert");
	XUI_TEST_CHECK(xuiWidgetPerformAccessibleAction(pGrid, 2u, XUI_ACCESSIBLE_ACTION_ACTIVATE, NULL) != XUI_OK,
		"hidden inventory rejects accessibility action");
	iCurrentBefore = xuiInventoryGridGetCurrent(pGrid);
	XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tPointer) == XUI_OK &&
		xuiInventoryGridGamepadButton(pGrid, XUI_INVENTORY_GAMEPAD_BUTTON_RIGHT, 1, 0u) == XUI_OK &&
		xuiInventoryGridGetCurrent(pGrid) == iCurrentBefore && xuiInventoryGridGetActiveSlot(pGrid) == -1,
		"hidden inventory blocks direct pointer and gamepad input");
	XUI_TEST_CHECK(xuiWidgetSetVisible(pRoot, 1) == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK,
		"show inventory ancestor");

	iRet = xuiInputSetModifiers(pContext, XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK, "set ctrl");
	iRet = xuiInputPointerDown(pContext, tWorld.fX + tSlot2.fX + 8.0f, tWorld.fY + tSlot2.fY + 8.0f, XUI_POINTER_BUTTON_LEFT, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK, "ctrl down");
	iRet = xuiInputPointerUp(pContext, tWorld.fX + tSlot2.fX + 8.0f, tWorld.fY + tSlot2.fY + 8.0f, XUI_POINTER_BUTTON_LEFT, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK, "ctrl up");
	iRet = xuiInputSetModifiers(pContext, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK, "clear ctrl");
	XUI_TEST_CHECK(xuiInventoryGridGetSelected(pGrid, 0) && xuiInventoryGridGetSelected(pGrid, 2), "ctrl multi select");
	iRet = xuiInventoryGridGetLayout(pGrid, &tLayout);
	XUI_TEST_CHECK(iRet == XUI_OK, "get layout before single selection");
	tLayout.iSelectionMode = XUI_INVENTORY_SELECTION_SINGLE;
	xuiWidgetClearDirty(pGrid, XUI_WIDGET_DIRTY_ALL);
	iRet = xuiInventoryGridSetLayout(pGrid, &tLayout);
	XUI_TEST_CHECK(iRet == XUI_OK &&
		(xuiWidgetGetDirtyFlags(pGrid) & XUI_WIDGET_DIRTY_LAYOUT) == 0u &&
		(xuiWidgetGetDirtyFlags(pGrid) & XUI_WIDGET_DIRTY_CACHE) != 0u &&
		!xuiInventoryGridGetSelected(pGrid, 0) && xuiInventoryGridGetSelected(pGrid, 2),
		"single mode collapses prior multi selection without relayout");
	tLayout.iSelectionMode = XUI_INVENTORY_SELECTION_MULTI;
	XUI_TEST_CHECK(xuiInventoryGridSetLayout(pGrid, &tLayout) == XUI_OK, "restore multi selection mode");
	XUI_TEST_CHECK(xuiInventoryGridSetSelected(pGrid, 0, 1, 1) == XUI_OK && xuiInventoryGridGetSelected(pGrid, 0), "programmatic selection");
	iChangeBefore = xuiInventoryGridGetChangeCount(pGrid);
	i = tState.iSelects;
	XUI_TEST_CHECK(xuiInventoryGridSetSelected(pGrid, 0, 1, 1) == XUI_OK &&
		xuiInventoryGridGetChangeCount(pGrid) == iChangeBefore && tState.iSelects == i,
		"identical programmatic selection is idempotent");
	XUI_TEST_CHECK(xuiInventoryGridSetSelected(pGrid, 6, 1, 1) == XUI_OK && !xuiInventoryGridGetSelected(pGrid, 6), "locked slot cannot be selected");
	XUI_TEST_CHECK(xuiInventoryGridSetCurrent(pGrid, 2, 0) == XUI_OK, "vertical navigation starts above locked slot");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_DOWN, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK &&
		xuiInventoryGridGetCurrent(pGrid) == 10,
		"keyboard down skips locked slot within the same column");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_UP, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK &&
		xuiInventoryGridGetCurrent(pGrid) == 2,
		"keyboard up skips locked slot within the same column");
	XUI_TEST_CHECK(xuiInventoryGridGamepadButton(pGrid, XUI_INVENTORY_GAMEPAD_BUTTON_DOWN, 1, 0u) == XUI_OK &&
		xuiInventoryGridGetCurrent(pGrid) == 10,
		"gamepad down skips locked slot within the same column");
	XUI_TEST_CHECK(xuiInventoryGridGamepadButton(pGrid, XUI_INVENTORY_GAMEPAD_BUTTON_UP, 1, 0u) == XUI_OK &&
		xuiInventoryGridGetCurrent(pGrid) == 2,
		"gamepad up skips locked slot within the same column");
	XUI_TEST_CHECK(xuiInventoryGridSetCurrent(pGrid, 2, 0) == XUI_OK, "keyboard current start");
	iRet = xuiInputSetModifiers(pContext, XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK, "set ctrl for keyboard navigation");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_RIGHT, XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK &&
		xuiInventoryGridGetCurrent(pGrid) == 3 && !xuiInventoryGridGetSelected(pGrid, 3),
		"ctrl arrow moves focus without selection");
	iActivatesBefore = tState.iActivates;
	iRet = xuiInputKeyDown(pContext, XUI_KEY_SPACE, XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK &&
		xuiInventoryGridGetSelected(pGrid, 3) && tState.iActivates == iActivatesBefore,
		"ctrl space toggles selection without activation");
	iRet = xuiInputKeyDown(pContext, 'A', XUI_MOD_CTRL);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK, "ctrl a dispatch");
	iSelectedCount = 0;
	for ( i = 0; i < xuiInventoryGridGetSlotCount(pGrid); i++ ) {
		if ( xuiInventoryGridGetSelected(pGrid, i) ) iSelectedCount++;
	}
	XUI_TEST_CHECK(iSelectedCount == 23 && !xuiInventoryGridGetSelected(pGrid, 6), "ctrl a selects every enabled slot");
	XUI_TEST_CHECK(xuiInputSetModifiers(pContext, 0u) == XUI_OK, "clear keyboard ctrl");
	XUI_TEST_CHECK(xuiInventoryGridGetSlot(pGrid, 0, &tOutSlot) == XUI_OK, "get first slot for home test");
	tSlot = tOutSlot;
	tSlot.iFlags |= XUI_INVENTORY_SLOT_DISABLED;
	XUI_TEST_CHECK(xuiInventoryGridSetSlot(pGrid, 0, &tSlot) == XUI_OK && xuiInventoryGridSetCurrent(pGrid, 5, 0) == XUI_OK, "disable first slot");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_HOME, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK && xuiInventoryGridGetCurrent(pGrid) == 1,
		"home skips disabled first slot");
	XUI_TEST_CHECK(xuiInventoryGridSetSlot(pGrid, 0, &tOutSlot) == XUI_OK, "restore first slot");
	XUI_TEST_CHECK(xuiInventoryGridGetSlot(pGrid, 23, &tOutSlot) == XUI_OK, "get last slot for end test");
	tSlot = tOutSlot;
	tSlot.iFlags |= XUI_INVENTORY_SLOT_DISABLED;
	XUI_TEST_CHECK(xuiInventoryGridSetSlot(pGrid, 23, &tSlot) == XUI_OK && xuiInventoryGridSetCurrent(pGrid, 5, 0) == XUI_OK, "disable last slot");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_END, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK && xuiInventoryGridGetCurrent(pGrid) == 22,
		"end skips disabled last slot");
	XUI_TEST_CHECK(xuiInventoryGridSetSlot(pGrid, 23, &tOutSlot) == XUI_OK, "restore last slot");
	XUI_TEST_CHECK(xuiInventoryGridSetCurrent(pGrid, 2, 0) == XUI_OK, "restore keyboard current");

	iRet = xuiInputKeyDown(pContext, XUI_KEY_RIGHT, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK, "key right");
	XUI_TEST_CHECK(xuiInventoryGridGetCurrent(pGrid) == 3, "key move current");
	iRet = xuiInputKeyDown(pContext, XUI_KEY_SPACE, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK, "space activate");
	XUI_TEST_CHECK(tState.iActivates >= 2 && tState.iLastActivate == 3, "key activate");

	iRet = xuiInputPointerDown(pContext, tWorld.fX + tSlot2.fX + 8.0f, tWorld.fY + tSlot2.fY + 8.0f, XUI_POINTER_BUTTON_RIGHT, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK, "right down");
	iRet = xuiInputPointerUp(pContext, tWorld.fX + tSlot2.fX + 8.0f, tWorld.fY + tSlot2.fY + 8.0f, XUI_POINTER_BUTTON_RIGHT, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK, "right up context");
	XUI_TEST_CHECK(tState.iContexts >= 1 && tState.iLastContext == 2, "context callback");

	iRet = xuiInventoryGridGetGamepadProfile(pGrid, &tGamepadProfile);
	XUI_TEST_CHECK(iRet == XUI_OK && tGamepadProfile.iRightButton == XUI_INVENTORY_GAMEPAD_BUTTON_RIGHT, "gamepad profile default");
	iRet = xuiInventoryGridSetCurrent(pGrid, 0, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "gamepad current start");
	iRet = xuiInventoryGridGamepadButton(pGrid, tGamepadProfile.iRightButton, 1, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiInventoryGridGetCurrent(pGrid) == 1, "gamepad right");
	iRet = xuiInventoryGridGamepadButton(pGrid, tGamepadProfile.iDownButton, 1, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiInventoryGridGetCurrent(pGrid) == 5, "gamepad down");
	iRet = xuiInventoryGridGamepadButton(pGrid, tGamepadProfile.iAcceptButton, 1, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && tState.iLastActivate == 5, "gamepad accept");
	iRet = xuiInventoryGridGamepadButton(pGrid, tGamepadProfile.iContextButton, 1, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && tState.iLastContext == 5, "gamepad context");
	tGamepadProfile.iRightButton = 99;
	tGamepadProfile.iFlags |= XUI_INVENTORY_GAMEPAD_WRAP_ROWS;
	iRet = xuiInventoryGridSetGamepadProfile(pGrid, &tGamepadProfile);
	XUI_TEST_CHECK(iRet == XUI_OK, "gamepad set profile");
	iRet = xuiInventoryGridSetCurrent(pGrid, 3, 0);
	XUI_TEST_CHECK(iRet == XUI_OK, "gamepad wrap start");
	iRet = xuiInventoryGridGamepadButton(pGrid, XUI_INVENTORY_GAMEPAD_BUTTON_RIGHT, 1, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiInventoryGridGetCurrent(pGrid) == 3, "gamepad old button ignored");
	iRet = xuiInventoryGridGamepadButton(pGrid, 99, 1, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiInventoryGridGetCurrent(pGrid) == 0, "gamepad custom wrap");
	iRet = xuiInventoryGridSetGamepadProfile(pGrid, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK, "gamepad reset profile");
	iRet = xuiInventoryGridGetGamepadProfile(pGrid, &tGamepadProfile);
	XUI_TEST_CHECK(iRet == XUI_OK && tGamepadProfile.iRightButton == XUI_INVENTORY_GAMEPAD_BUTTON_RIGHT, "gamepad reset profile get");

	iRet = xuiInventoryGridOpenSplitPopup(pGrid, 2, tWorld.fX + tSlot2.fX + 8.0f, tWorld.fY + tSlot2.fY + 8.0f);
	XUI_TEST_CHECK(iRet != XUI_OK && !xuiInventoryGridIsSplitPopupOpen(pGrid), "split rejects single count");
	iRet = xuiInventoryGridOpenSplitPopup(pGrid, 5, tWorld.fX + tSlot5.fX + 8.0f, tWorld.fY + tSlot5.fY + 8.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiInventoryGridIsSplitPopupOpen(pGrid), "split opens stack");
	XUI_TEST_CHECK(xuiInventoryGridGetSplitSlot(pGrid) == 5 && xuiInventoryGridGetSplitCount(pGrid) == 10, "split default count");
	XUI_TEST_CHECK(xuiInventoryGridCloseSplitPopup(pGrid) == XUI_OK && !xuiInventoryGridIsSplitPopupOpen(pGrid), "split close api");
	iRet = xuiInventoryGridOpenSplitPopup(pGrid, 5, tWorld.fX + tSlot5.fX + 8.0f, tWorld.fY + tSlot5.fY + 8.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiInventoryGridIsSplitPopupOpen(pGrid), "split reopens after close");
	pSplitPopup = xuiInventoryGridGetSplitPopupWidget(pGrid);
	pSplitInput = xuiInventoryGridGetSplitInputWidget(pGrid);
	XUI_TEST_CHECK(pSplitPopup != NULL && pSplitInput != NULL, "split popup widgets");
	iRet = xuiNumericInputSetValue(pSplitInput, 7.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "split set count");
	iRet = xuiInventoryGridCommitSplitPopup(pGrid);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiInventoryGridIsSplitPopupOpen(pGrid), "split commit closes");
	XUI_TEST_CHECK(tState.iSplits == 1 && tState.iLastSplitSlot == 5 && tState.iLastSplitCount == 7, "split callback fired");
	iRet = xuiInventoryGridOpenSplitPopup(pGrid, 5, tWorld.fX + tSlot5.fX + 8.0f, tWorld.fY + tSlot5.fY + 8.0f);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiInventoryGridIsSplitPopupOpen(pGrid), "split opens for gamepad cancel");
	iRet = xuiInventoryGridGamepadButton(pGrid, tGamepadProfile.iCancelButton, 1, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && !xuiInventoryGridIsSplitPopupOpen(pGrid), "gamepad cancel closes split");
	XUI_TEST_CHECK(tState.iSplits == 1, "gamepad cancel does not split");

	iRet = xuiInputPointerDown(pContext, tWorld.fX + tSlot0.fX + 8.0f, tWorld.fY + tSlot0.fY + 8.0f, XUI_POINTER_BUTTON_LEFT, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK, "drag down");
	iRet = xuiInputPointerMove(pContext, tWorld.fX + tSlot5.fX + 18.0f, tWorld.fY + tSlot5.fY + 18.0f, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK, "drag move");
	XUI_TEST_CHECK(xuiInventoryGridGetDragSource(pGrid) == 0 && xuiInventoryGridGetDropTarget(pGrid) == 5, "drag target");
	iRet = xuiInputPointerUp(pContext, tWorld.fX + tSlot5.fX + 18.0f, tWorld.fY + tSlot5.fY + 18.0f, XUI_POINTER_BUTTON_LEFT, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK, "drag up");
	XUI_TEST_CHECK(tState.iDrags >= 1 && tState.iLastDrag == 0 && tState.iDropCalls == 1 && tState.iDrops == 1 && tState.iLastDropFrom == 0 && tState.iLastDropTo == 5 && tState.iLastDropMode == XUI_INVENTORY_DROP_STACK, "drag drop callback");
	tState.iDropAccept = 0;
	iRet = xuiInputPointerDown(pContext, tWorld.fX + tSlot2.fX + 8.0f, tWorld.fY + tSlot2.fY + 8.0f, XUI_POINTER_BUTTON_LEFT, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK, "reject drag down");
	iRet = xuiInputPointerMove(pContext, tWorld.fX + tSlot5.fX + 18.0f, tWorld.fY + tSlot5.fY + 18.0f, XUI_POINTER_BUTTON_LEFT);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK, "reject drag move");
	iRet = xuiInputPointerUp(pContext, tWorld.fX + tSlot5.fX + 18.0f, tWorld.fY + tSlot5.fY + 18.0f, XUI_POINTER_BUTTON_LEFT, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK, "reject drag up");
	iRet = xuiInventoryGridGetSlot(pGrid, 2, &tOutSlot);
	XUI_TEST_CHECK(iRet == XUI_OK && tOutSlot.iItemId == 102, "rejected source unchanged");
	iRet = xuiInventoryGridGetSlot(pGrid, 5, &tOutSlot);
	XUI_TEST_CHECK(iRet == XUI_OK && tOutSlot.iItemId == 100, "rejected target unchanged");
	XUI_TEST_CHECK(tState.iDropCalls == 2 && tState.iDrops == 1, "rejected drop not accepted");
	XUI_TEST_CHECK(tState.iCallbackRefs == 3, "drag and drop have released their invocation references");
	tState.iDropAccept = 1;

	iCallbackCalls = 0;
	XUI_TEST_CHECK(xuiInventoryGridSetDragCallback(pGrid, __xuiInventoryGridTestDisablingDrag, &iCallbackCalls) == XUI_OK,
		"set disabling drag callback");
	XUI_TEST_CHECK(tState.iCallbackRefs == 2, "legacy drag retires the managed registration");
	memset(&tPointer, 0, sizeof(tPointer));
	tPointer.iSize = sizeof(tPointer);
	tPointer.pTarget = pGrid;
	tPointer.iType = XUI_EVENT_POINTER_DOWN;
	tPointer.iPointerId = 2001;
	tPointer.iPointerType = XUI_POINTER_TYPE_TOUCH;
	tPointer.iButton = XUI_POINTER_BUTTON_LEFT;
	tPointer.iButtons = XUI_POINTER_BUTTON_LEFT;
	tPointer.fX = tWorld.fX + tSlot0.fX + 8.0f;
	tPointer.fY = tWorld.fY + tSlot0.fY + 8.0f;
	XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tPointer) == XUI_OK && xuiInventoryGridGetActiveSlot(pGrid) == 0,
		"reentrant drag starts pointer sequence");
	tPointer.iType = XUI_EVENT_POINTER_MOVE;
	tPointer.fX = tWorld.fX + tSlot5.fX + 18.0f;
	tPointer.fY = tWorld.fY + tSlot5.fY + 18.0f;
	XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tPointer) == XUI_OK && iCallbackCalls == 1 &&
		!xuiWidgetGetEffectiveEnabled(pGrid) && xuiInventoryGridGetActiveSlot(pGrid) == -1 &&
		xuiInventoryGridGetDragSource(pGrid) == -1 &&
		xuiGetPointerCaptureEx(pContext, 2001, XUI_POINTER_TYPE_TOUCH) == NULL,
		"drag callback disable cancels pointer before drag state commits");
	XUI_TEST_CHECK(xuiWidgetSetEnabled(pGrid, 1) == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK &&
		xuiInventoryGridSetDragCallback(pGrid, __xuiInventoryGridTestDrag, &tState) == XUI_OK,
		"restore inventory after reentrant drag");

	memset(&tPointer, 0, sizeof(tPointer));
	tPointer.iSize = sizeof(tPointer);
	tPointer.pTarget = pGrid;
	tPointer.iType = XUI_EVENT_POINTER_DOWN;
	tPointer.iPointerId = 1001;
	tPointer.iPointerType = XUI_POINTER_TYPE_TOUCH;
	tPointer.iButton = XUI_POINTER_BUTTON_LEFT;
	tPointer.iButtons = XUI_POINTER_BUTTON_LEFT;
	tPointer.fX = tWorld.fX + tSlot0.fX + 8.0f;
	tPointer.fY = tWorld.fY + tSlot0.fY + 8.0f;
	XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tPointer) == XUI_OK && xuiInventoryGridGetActiveSlot(pGrid) == 0, "touch owns drag sequence");
	tPointer.iPointerId = 1002;
	tPointer.fX = tWorld.fX + tSlot2.fX + 8.0f;
	tPointer.fY = tWorld.fY + tSlot2.fY + 8.0f;
	XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tPointer) == XUI_OK && xuiInventoryGridGetActiveSlot(pGrid) == 0, "second touch cannot steal drag");
	tPointer.iType = XUI_EVENT_POINTER_CAPTURE_LOST;
	XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tPointer) == XUI_OK && xuiInventoryGridGetActiveSlot(pGrid) == 0, "unrelated capture loss ignored");
	tPointer.iType = XUI_EVENT_POINTER_MOVE;
	tPointer.iPointerId = 1001;
	tPointer.iButtons = 0;
	tPointer.fX = tWorld.fX + tSlot5.fX + 18.0f;
	tPointer.fY = tWorld.fY + tSlot5.fY + 18.0f;
	XUI_TEST_CHECK(xuiDispatchEvent(pContext, &tPointer) == XUI_OK && xuiInventoryGridGetDragSource(pGrid) == 0, "owning touch continues drag");
	iRet = xuiReleasePointerCaptureEx(pContext, 1001, XUI_POINTER_TYPE_TOUCH, pGrid);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK && xuiInventoryGridGetActiveSlot(pGrid) == -1 && xuiInventoryGridGetDragSource(pGrid) == -1, "matching capture loss cancels drag");

	iRet = xuiInventoryGridSetSlotAnimation(pGrid, 0, (xui_animation_object_t*)0x1234, 7u, 1.25f, XUI_COLOR_RGBA(200, 210, 255, 255));
	XUI_TEST_CHECK(iRet == XUI_OK, "set animation");
	pAnimation = xuiInventoryGridGetSlotAnimation(pGrid, 0, &iAnimationFlags, &fAnimationScale, &iAnimationTint);
	XUI_TEST_CHECK(pAnimation == (xui_animation_object_t*)0x1234 && iAnimationFlags == 7u && fAnimationScale > 1.2f && iAnimationTint == XUI_COLOR_RGBA(200, 210, 255, 255), "get animation");
	iRet = xuiInventoryGridToXValue(pGrid, &pXsonValue);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiXrtValueIsObject(pXsonValue), "xson value");
	pSlots = xuiXrtValueObjectGet(pXsonValue, "slots", 0);
	XUI_TEST_CHECK(xuiXrtValueIsArray(pSlots) && xrtValueCount(pSlots) == 24u, "xson slot array");
	xrtValueRelease(pXsonValue);
	pXsonValue = NULL;
	iRet = xuiInventoryGridExportXSON(pGrid, sXson, (int)sizeof(sXson));
	XUI_TEST_CHECK(iRet > 0 && iRet < (int)sizeof(sXson) && strstr(sXson, "xui.inventorygrid") != NULL && strstr(sXson, "Potion") != NULL && strstr(sXson, "animation") != NULL, "export xson");
	iRet = xuiInventoryGridSaveXSONFile(pGrid, sXsonPath);
	XUI_TEST_CHECK(iRet == XUI_OK, "save xson file");
	pSavedXsonValue = xrtXlonParseFile(sXsonPath);
	pKind = xuiXrtValueIsObject(pSavedXsonValue) ? xuiXrtValueObjectGet(pSavedXsonValue, "kind", 0) : NULL;
	sKind = xuiXrtValueIsText(pKind) ? xuiXrtValueGetText(pKind) : NULL;
	XUI_TEST_CHECK(sKind != NULL && strcmp(sKind, "xui.inventorygrid") == 0, "saved xson parses");
	xrtValueRelease(pSavedXsonValue);
	pSavedXsonValue = NULL;
	iRet = xuiInventoryGridClearSlotAnimation(pGrid, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiInventoryGridGetSlotAnimation(pGrid, 0, NULL, NULL, NULL) == NULL, "clear animation");

	iRet = xuiInventoryGridEnsureSlotVisible(pGrid, 23);
	XUI_TEST_CHECK(iRet == XUI_OK, "ensure visible");
	pScroll = xuiInventoryGridGetScrollModel(pGrid);
	XUI_TEST_CHECK(pScroll != NULL, "scroll model");
	fScrollY = 0.0f;
	iRet = xuiScrollModelGetOffset(pScroll, NULL, &fScrollY);
	XUI_TEST_CHECK(iRet == XUI_OK && fScrollY > 0.0f, "scroll offset");
	XUI_TEST_CHECK(xuiInventoryGridGetLayout(pGrid, &tLayout) == XUI_OK, "get layout for horizontal wheel");
	tLayout.iColumns = 8;
	XUI_TEST_CHECK(xuiInventoryGridSetLayout(pGrid, &tLayout) == XUI_OK,
		"enable horizontal inventory overflow without pre-layout");
	XUI_TEST_CHECK(xuiScrollModelSetOffset(pScroll, 0.0f, 0.0f) == XUI_OK, "reset inventory scroll");
	XUI_TEST_CHECK(xuiInputSetModifiers(pContext, XUI_MOD_SHIFT) == XUI_OK, "set shift wheel modifier");
	iRet = xuiInputPointerWheel(pContext, tWorld.fX + 8.0f, tWorld.fY + 8.0f, 0.0f, -1.0f, 0u);
	XUI_TEST_CHECK(iRet == XUI_OK && __xuiInventoryGridTestDispatch(pContext) == XUI_OK, "shift wheel dispatch");
	fScrollX = 0.0f;
	XUI_TEST_CHECK(xuiScrollModelGetOffset(pScroll, &fScrollX, NULL) == XUI_OK && fScrollX > 0.0f,
		"shift wheel synchronizes pending layout and scrolls horizontally");
	XUI_TEST_CHECK(xuiInputSetModifiers(pContext, 0u) == XUI_OK, "clear shift wheel modifier");
	tLayout.iColumns = 4;
	XUI_TEST_CHECK(xuiInventoryGridSetLayout(pGrid, &tLayout) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		xuiScrollModelSetOffset(pScroll, 0.0f, 0.0f) == XUI_OK, "restore inventory columns and scroll");
	XUI_TEST_CHECK(xuiInventoryGridEnsureSlotVisible(pGrid, 23) == XUI_OK, "restore animated slot visibility");
	iRet = xuiInventoryGridSetSlotAnimation(pGrid, 23, (xui_animation_object_t*)0x2345, 9u, 1.0f, XUI_COLOR_RGBA(92, 166, 255, 190));
	XUI_TEST_CHECK(iRet == XUI_OK, "set visible animation");

	memset(&tQuery, 0, sizeof(tQuery));
	tQuery.iSize = sizeof(tQuery);
	tQuery.iFlags = XUI_INVENTORY_QUERY_EXCLUDE_EMPTY;
	tQuery.iSortMode = XUI_INVENTORY_SORT_COUNT;
	iRet = xuiInventoryGridQuerySlots(pGrid, &tQuery, arrQuerySlots, (int)(sizeof(arrQuerySlots) / sizeof(arrQuerySlots[0])), &iQueryCount);
	XUI_TEST_CHECK(iRet == XUI_OK && iQueryCount == 4, "query non-empty count");
	XUI_TEST_CHECK(arrQuerySlots[0] == 2 && arrQuerySlots[1] == 23 && arrQuerySlots[2] == 0 && arrQuerySlots[3] == 5, "query count sort");
	tQuery.iFlags = XUI_INVENTORY_QUERY_EXCLUDE_EMPTY | XUI_INVENTORY_QUERY_CASE_INSENSITIVE;
	tQuery.iSortMode = XUI_INVENTORY_SORT_TEXT;
	tQuery.iRequiredFlags = XUI_INVENTORY_SLOT_COOLDOWN;
	tQuery.iRejectedFlags = 0u;
	tQuery.sTextContains = NULL;
	iRet = xuiInventoryGridQuerySlots(pGrid, &tQuery, arrQuerySlots, 2, &iQueryCount);
	XUI_TEST_CHECK(iRet == XUI_OK && iQueryCount == 3 && arrQuerySlots[0] == 23 && arrQuerySlots[1] == 2, "query capacity and text sort");
	tQuery.iRequiredFlags = 0u;
	tQuery.sTextContains = "s";
	iRet = xuiInventoryGridQuerySlots(pGrid, &tQuery, arrQuerySlots, (int)(sizeof(arrQuerySlots) / sizeof(arrQuerySlots[0])), &iQueryCount);
	XUI_TEST_CHECK(iRet == XUI_OK && iQueryCount == 2 && arrQuerySlots[0] == 2 && arrQuerySlots[1] == 0, "query text contains");
	iMinCount = 10;
	memset(&tQuery, 0, sizeof(tQuery));
	tQuery.iSize = sizeof(tQuery);
	tQuery.iFlags = XUI_INVENTORY_QUERY_EXCLUDE_EMPTY | XUI_INVENTORY_QUERY_SORT_DESCENDING;
	tQuery.iSortMode = XUI_INVENTORY_SORT_COUNT;
	tQuery.onFilter = __xuiInventoryGridTestMinCountFilter;
	tQuery.pFilterUser = &iMinCount;
	iRet = xuiInventoryGridQuerySlots(pGrid, &tQuery, arrQuerySlots, (int)(sizeof(arrQuerySlots) / sizeof(arrQuerySlots[0])), &iQueryCount);
	XUI_TEST_CHECK(iRet == XUI_OK && iQueryCount == 2 && arrQuerySlots[0] == 5 && arrQuerySlots[1] == 0, "query callback filter");
	arrQuerySlots[0] = 0;
	arrQuerySlots[1] = 2;
	arrQuerySlots[2] = 5;
	iRet = xuiInventoryGridSortSlots(pGrid, arrQuerySlots, 3, XUI_INVENTORY_SORT_COUNT, XUI_INVENTORY_QUERY_SORT_DESCENDING, NULL, NULL);
	XUI_TEST_CHECK(iRet == XUI_OK && arrQuerySlots[0] == 5 && arrQuerySlots[1] == 0 && arrQuerySlots[2] == 2, "sort existing slots");

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pFont = pFont;
	tDesc.iSlotCount = 4;
	iRet = xuiInventoryGridCreate(pContext, &pTempGrid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pTempGrid != NULL, "create query mutation grid");
	memset(&tReentry, 0, sizeof(tReentry));
	tReentry.iNewSlotCount = 1;
	memset(&tQuery, 0, sizeof(tQuery));
	tQuery.iSize = sizeof(tQuery);
	tQuery.onFilter = __xuiInventoryGridTestMutatingFilter;
	tQuery.pFilterUser = &tReentry;
	iRet = xuiInventoryGridQuerySlots(pTempGrid, &tQuery, arrQuerySlots, 32, &iQueryCount);
	XUI_TEST_CHECK(iRet == XUI_OK && iQueryCount == 4 && tReentry.iCalls == 4 && xuiInventoryGridGetSlotCount(pTempGrid) == 1, "query traverses immutable snapshot during mutation");
	xuiWidgetDestroy(pTempGrid);
	pTempGrid = NULL;

	iRet = xuiInventoryGridCreate(pContext, &pTempGrid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pTempGrid != NULL, "create owned query grid");
	__xuiInventoryGridTestSlot(&tSlot, 0, 500, 2, "Old", "1", XUI_COLOR_WHITE);
	tSlot.pAnimation = (xui_animation_object_t*)0x2345;
	XUI_TEST_CHECK(xuiInventoryGridSetSlot(pTempGrid, 0, &tSlot) == XUI_OK, "set slot with native animation");
	xui_inventory_slot_content_t content = { .tSettings = { .iItemId = 501, .iCount = 5, .iMaxCount = 20 },
		.sText = "Potion", .sHotkey = "2" };
	XUI_TEST_CHECK(xuiInventoryGridSetSlotContent(pTempGrid, 0, &content) == XUI_OK &&
		xuiInventoryGridGetSlot(pTempGrid, 0, &tOutSlot) == XUI_OK && tOutSlot.pAnimation == tSlot.pAnimation,
		"content update preserves native animation");
	XUI_TEST_CHECK(xuiInventoryGridGetSlotContent(pTempGrid, 0, &content) == XUI_OK &&
		content.tSettings.iCount == 5 && strcmp(content.sText, "Potion") == 0 && strcmp(content.sHotkey, "2") == 0,
		"content read returns scalar settings and text");

	xui_inventory_indices snapshot = NULL;
	memset(&tQuery, 0, sizeof(tQuery));
	tQuery.iSize = sizeof(tQuery);
	tQuery.iFlags = XUI_INVENTORY_QUERY_EXCLUDE_EMPTY;
	tQuery.sTextContains = "Pot";
#if defined(XRT_FEATURE_MEMORY_DEBUG)
	xmemdebugsnapshot beforeQuery, afterQuery;
	XUI_TEST_CHECK(xrtMemDebugEnabled() || xrtMemDebugEnable(true), "measure native allocations");
	xrtMemDebugSnapshot(&beforeQuery);
	iRet = xuiInventoryGridQuerySlotsOwned(pTempGrid, &tQuery, &snapshot);
	xrtMemDebugSnapshot(&afterQuery);
	XUI_TEST_CHECK(iRet == XUI_OK && afterQuery.AllocCount == beforeQuery.AllocCount + 1 &&
		xuiInventoryIndicesAddRef(snapshot) == XUI_OK, "query immutable indices and retain");
	XUI_TEST_CHECK(xrtMemDebugFailAfter(0), "install allocation failure");
	xui_inventory_indices failed = snapshot;
	iRet = xuiInventoryGridQuerySlotsOwned(pTempGrid, &tQuery, &failed);
	xrtMemDebugFailClear();
	XUI_TEST_CHECK(iRet == XUI_ERROR_OUT_OF_MEMORY && failed == NULL, "failed query clears its output");
	xrtErrorFree(xrtTakeError());
#else
	XUI_TEST_CHECK(xuiInventoryGridQuerySlotsOwned(pTempGrid, &tQuery, &snapshot) == XUI_OK &&
		xuiInventoryIndicesAddRef(snapshot) == XUI_OK, "query immutable indices and retain");
#endif
	xuiInventoryIndicesRelease(snapshot);
	const int inputSlots[] = {2, 0, 1};
	xui_inventory_indices sorted = NULL;
	XUI_TEST_CHECK(xuiInventoryGridSortSlotsOwned(pTempGrid, inputSlots, 3, XUI_INVENTORY_SORT_CUSTOM, 0u,
		__xuiInventoryGridTestNonReflexiveCompare, NULL, &sorted) == XUI_OK, "nonreflexive compare terminates");
	xuiWidgetDestroy(pTempGrid);
	pTempGrid = NULL;
	const int* indices = NULL;
	size_t length = 0;
	XUI_TEST_CHECK(xuiInventoryIndicesGet(snapshot, &indices, &length) == XUI_OK &&
		length == 1 && indices[0] == 0, "result outlives grid and initial reference");
	xuiInventoryIndicesRelease(snapshot);
	XUI_TEST_CHECK(xuiInventoryIndicesGet(sorted, &indices, &length) == XUI_OK && length == 3 &&
		indices[0] >= 0 && indices[0] < 3 && indices[1] >= 0 && indices[1] < 3 && indices[2] >= 0 && indices[2] < 3 &&
		indices[0] != indices[1] && indices[0] != indices[2] && indices[1] != indices[2], "sort returns a permutation");
	xuiInventoryIndicesRelease(sorted);

	tDesc.iSlotCount = 2;
	iRet = xuiInventoryGridCreate(pContext, &pTempGrid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pTempGrid != NULL, "create query destroy grid");
	iCallbackCalls = 0;
	memset(&tQuery, 0, sizeof(tQuery));
	tQuery.iSize = sizeof(tQuery);
	tQuery.onFilter = __xuiInventoryGridTestDestroyingFilter;
	tQuery.pFilterUser = &iCallbackCalls;
	iQueryCount = 77;
	iRet = xuiInventoryGridQuerySlots(pTempGrid, &tQuery, arrQuerySlots, 32, &iQueryCount);
	pTempGrid = NULL;
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && iQueryCount == 0 && iCallbackCalls == 1, "query aborts safely when callback destroys grid");

	tDesc.iSlotCount = 3;
	iRet = xuiInventoryGridCreate(pContext, &pTempGrid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pTempGrid != NULL, "create sort destroy grid");
	arrQuerySlots[0] = 2;
	arrQuerySlots[1] = 0;
	arrQuerySlots[2] = 1;
	iCallbackCalls = 0;
	iRet = xuiInventoryGridSortSlots(pTempGrid, arrQuerySlots, 3, XUI_INVENTORY_SORT_CUSTOM, 0u, __xuiInventoryGridTestDestroyingCompare, &iCallbackCalls);
	pTempGrid = NULL;
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && iCallbackCalls == 1 && arrQuerySlots[0] == 2 && arrQuerySlots[1] == 0 && arrQuerySlots[2] == 1, "destroyed comparator leaves caller order unchanged");

	tDesc.iSlotCount = 1;
	iRet = xuiInventoryGridCreate(pContext, &pTempGrid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pTempGrid != NULL, "create clear-all grid");
	__xuiInventoryGridTestSlot(&tSlot, 0, 900, 2, "Clear me", "", XUI_COLOR_WHITE);
	XUI_TEST_CHECK(xuiInventoryGridSetSlot(pTempGrid, 0, &tSlot) == XUI_OK &&
		xuiInventoryGridSetSelected(pTempGrid, 0, 1, 0) == XUI_OK, "prepare clear-all grid");
	XUI_TEST_CHECK(xuiInventoryGridClearAll(pTempGrid) == XUI_OK &&
		xuiInventoryGridGetSlot(pTempGrid, 0, &tOutSlot) == XUI_OK &&
		(tOutSlot.iFlags & XUI_INVENTORY_SLOT_EMPTY) != 0u && xuiInventoryGridGetCurrent(pTempGrid) == -1,
		"clear-all resets slots and selection");
	xuiWidgetDestroy(pTempGrid);
	pTempGrid = NULL;

	iRet = xuiInventoryGridCreate(pContext, &pTempGrid, &tDesc);
	XUI_TEST_CHECK(iRet == XUI_OK && pTempGrid != NULL, "create split destroy grid");
	__xuiInventoryGridTestSlot(&tSlot, 0, 901, 10, "Stack", "", XUI_COLOR_WHITE);
	XUI_TEST_CHECK(xuiInventoryGridSetSlot(pTempGrid, 0, &tSlot) == XUI_OK, "set split destroy slot");
	iCallbackCalls = 0;
	XUI_TEST_CHECK(xuiInventoryGridSetSplitCallback(pTempGrid, __xuiInventoryGridTestDestroyingSplit, &iCallbackCalls) == XUI_OK, "set destroying split callback");
	XUI_TEST_CHECK(xuiInventoryGridOpenSplitPopup(pTempGrid, 0, 10.0f, 10.0f) == XUI_OK, "open split destroy popup");
	iRet = xuiInventoryGridCommitSplitPopup(pTempGrid);
	pTempGrid = NULL;
	XUI_TEST_CHECK(iRet == XUI_OK && iCallbackCalls == 1, "split callback may destroy grid safely");

	XUI_TEST_CHECK(xuiCreateShared(pContext, NULL, &pTempContext) == XUI_OK && pTempContext != NULL, "create context destroy query context");
	XUI_TEST_CHECK(xuiInventoryGridCreate(pTempContext, &pTempGrid, &tDesc) == XUI_OK && pTempGrid != NULL, "create context destroy query grid");
	memset(&tQuery, 0, sizeof(tQuery));
	tQuery.iSize = sizeof(tQuery);
	tQuery.onFilter = __xuiInventoryGridTestDestroyingContextFilter;
	tQuery.pFilterUser = pTempContext;
	iQueryCount = 77;
	iRet = xuiInventoryGridQuerySlots(pTempGrid, &tQuery, arrQuerySlots, 32, &iQueryCount);
	pTempGrid = NULL;
	pTempContext = NULL;
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT && iQueryCount == 0, "query aborts safely when callback destroys context");

	iRet = xuiTestSurfaceCreate(&tProxyState, &pTarget, 360, 240, XUI_SURFACE_USAGE_TARGET);
	XUI_TEST_CHECK(iRet == XUI_OK && pTarget != NULL, "target create");
	memset(arrStyle, 0, sizeof(arrStyle));
	arrStyle[0].iSize = sizeof(arrStyle[0]);
	arrStyle[0].sName = "inventory.background.color";
	arrStyle[0].tValue.iSize = sizeof(arrStyle[0].tValue);
	arrStyle[0].tValue.iType = XUI_STYLE_VALUE_COLOR;
	arrStyle[0].tValue.iColor = XUI_COLOR_RGBA(12, 34, 56, 255);
	iRet = xuiWidgetSetInlineStyle(pGrid, arrStyle, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "render inline color");
	tFullRect = (xui_rect_i_t){0, 0, 360, 240};
	iMeshDrawBefore = xuiTestRecorderGetMeshDrawCount(&tProxyState);
	tState.iAnimationRenders = 0;
	iRet = xuiRender(pContext, pTarget, &tFullRect, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "render");
	pCache = xuiWidgetGetCacheSurface(pGrid, 0);
	XUI_TEST_CHECK(pCache != NULL, "grid cache");
	XUI_TEST_CHECK(tState.iRenders > 0, "custom render called");
	XUI_TEST_CHECK(tState.iAnimationRenders > 0 && tState.iAnimationSlot == 23 && tState.iAnimationFlags == 9u && tState.iAnimationTint == XUI_COLOR_RGBA(92, 166, 255, 190), "animation render callback called");
	XUI_TEST_CHECK(xuiTestSurfaceGetRectFillCount(pCache) > 0, "cache drew shapes");
	XUI_TEST_CHECK(xuiTestSurfaceGetRectFillColorCount(pCache, XUI_COLOR_RGBA(12, 34, 56, 255)) > 0, "style color rendered");
	XUI_TEST_CHECK(xuiTestSurfaceGetTextDrawCount(pCache) > 0, "cache drew text");
	XUI_TEST_CHECK(xuiTestRecorderGetMeshDrawCount(&tProxyState) > iMeshDrawBefore, "radial cooldown mesh rendered");
	XUI_TEST_CHECK(xuiTestRecorderGetLastMeshVertexCount(&tProxyState) >= 4, "radial cooldown mesh vertices");
	XUI_TEST_CHECK(xuiTestRecorderGetLastMeshIndexCount(&tProxyState) >= 6, "radial cooldown mesh indices");
	xuiTestSurfaceReset(pCache);
	iRet = xuiRenderPrepare(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiTestSurfaceGetDrawCount(pCache) == 0,
		"unchanged borrowed slot icon reuses cache");
	iRet = tProxyState.hooks.surfaceUpdateRGBA(&tProxyState.hooks, pIcon,
		(xui_rect_i_t){0, 0, 1, 1}, NULL, 0);
	if ( iRet == XUI_OK ) iRet = xuiRenderPrepare(pContext);
	pCache = xuiWidgetGetCacheSurface(pGrid, 0);
	XUI_TEST_CHECK(iRet == XUI_OK && pCache != NULL && xuiTestSurfaceGetDrawCount(pCache) > 0,
		"borrowed slot icon generation rebuilds cache");

	iRet = xuiInventoryGridSetSlotCount(pGrid, 10000);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiInventoryGridGetSlotCount(pGrid) == 10000, "large slot count");
	XUI_TEST_CHECK(xuiWidgetGetAccessibleNodeCount(pGrid) == 10001, "large accessible slot count");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "layout large inventory");
	iRet = xuiInventoryGridGetVisibleRange(pGrid, &tVisibleRange);
	XUI_TEST_CHECK(iRet == XUI_OK, "visible range query");
	XUI_TEST_CHECK(tVisibleRange.iTotalColumns == 4 && tVisibleRange.iTotalRows == 2500, "large range totals");
	XUI_TEST_CHECK(tVisibleRange.iSlotCount > 0 && tVisibleRange.iSlotCount < 10000 && tVisibleRange.iColumnCount <= 4, "large range virtualized");
	tState.iRenders = 0;
	iRet = xuiRender(pContext, pTarget, &tFullRect, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "render large inventory");
	iRet = xuiInventoryGridGetLastPaintRange(pGrid, &tPaintRange);
	XUI_TEST_CHECK(iRet == XUI_OK, "last paint range");
	XUI_TEST_CHECK(tPaintRange.iPaintSlotCount == xuiInventoryGridGetLastPaintSlotCount(pGrid), "paint count api");
	XUI_TEST_CHECK(tPaintRange.iPaintSlotCount == tState.iRenders, "paint count matches render callback");
	XUI_TEST_CHECK(tPaintRange.iPaintSlotCount > 0 && tPaintRange.iPaintSlotCount < 100, "large render skips offscreen slots");
	iRet = xuiInventoryGridEnsureSlotVisible(pGrid, 9999);
	XUI_TEST_CHECK(iRet == XUI_OK, "ensure large last visible");
	iRet = xuiInventoryGridGetVisibleRange(pGrid, &tVisibleRange);
	XUI_TEST_CHECK(iRet == XUI_OK && tVisibleRange.iFirstSlot <= 9999 && tVisibleRange.iLastSlot >= 9999, "large visible range includes last slot");

	const uint32_t iPaintTint = XUI_COLOR_RGBA(15, 90, 180, 255);
	XUI_TEST_CHECK(xuiInventoryGridSetSlotCount(pGrid, 2) == XUI_OK &&
		xuiInventoryGridEnsureSlotVisible(pGrid, 0) == XUI_OK, "prepare owned render slots");
	XUI_TEST_CHECK(xuiInventoryGridSetSlotAnimation(pGrid, 0, (xui_animation_object_t*)0x2345, 9u, 1.0f, 0u) == XUI_OK &&
		xuiInventoryGridSetSlotAnimationStyle(pGrid, 0, 21u, 0.5f, iPaintTint) == XUI_OK &&
		xuiInventoryGridGetSlotAnimation(pGrid, 0, NULL, NULL, NULL) == (xui_animation_object_t*)0x2345,
		"animation style preserves the legacy payload");
	int iPaintActive = 0;
	uint32_t iPaintFlags = 0;
	float fPaintScale = 0.0f;
	uint32_t iReadPaintTint = 0;
	XUI_TEST_CHECK(xuiInventoryGridGetSlotAnimationStyle(pGrid, 0, &iPaintActive, &iPaintFlags, &fPaintScale, &iReadPaintTint) == XUI_OK &&
		iPaintActive && iPaintFlags == 21u && fPaintScale == 0.5f && iReadPaintTint == iPaintTint, "animation style round trip");
	XUI_TEST_CHECK(xuiInventoryGridSetRenderCallbackOwned(pGrid, __xuiInventoryGridTestRender, &tState, &tCallbackOwner) == XUI_OK &&
		xuiInventoryGridSetAnimationLayerOwned(pGrid, __xuiInventoryGridTestAnimationLayer, &tState, &tCallbackOwner) == XUI_OK &&
		tState.iCallbackRefs == 4, "grid owns both render callbacks");
	tState.iRenders = 0;
	tState.iAnimationRenders = 0;
	XUI_TEST_CHECK(xuiRender(pContext, pTarget, &tFullRect, 1) == XUI_OK && tState.iRenders > 0 && tState.iAnimationRenders == 1 &&
		tState.iAnimationSlot == 0 && tState.iAnimationFlags == 21u && tState.iAnimationTint == iPaintTint &&
		tState.iCallbackRefs == 4, "render invokes owned layers with retained payloads");
	XUI_TEST_CHECK(xuiInventoryGridSetRenderCallback(pGrid, NULL, NULL) == XUI_OK &&
		xuiInventoryGridSetAnimationRenderCallback(pGrid, NULL, NULL) == XUI_OK && tState.iCallbackRefs == 2,
		"legacy clear retires both managed registrations");

cleanup:
	if ( pTempGrid != NULL ) {
		xuiWidgetDestroy(pTempGrid);
	}
	if ( pTempContext != NULL ) {
		xuiDestroy(pTempContext);
	}
	if ( pXsonValue != NULL ) {
		xrtValueRelease(pXsonValue);
	}
	if ( pSavedXsonValue != NULL ) {
		xrtValueRelease(pSavedXsonValue);
	}
	if ( sXsonPath != NULL ) {
		remove(sXsonPath);
	}
	if ( pTarget != NULL ) {
		tProxyState.hooks.surfaceDestroy(&tProxyState.hooks, pTarget);
	}
	if ( pIcon != NULL ) {
		tProxyState.hooks.surfaceDestroy(&tProxyState.hooks, pIcon);
	}
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	if ( pFont != NULL ) {
		tProxyState.hooks.fontDestroy(&tProxyState.hooks, pFont);
	}
	if ( pAltFont != NULL ) {
		tProxyState.hooks.fontDestroy(&tProxyState.hooks, pAltFont);
	}
	if ( iFailed || tState.iCallbackRefs != 1 ) {
		if ( !iFailed ) printf("xui_inventory_grid_test failed: callback registration left after context destruction\n");
		return 1;
	}
	if ( !__xuiInventoryCheckOwnedIcons() ) return 1;
	if ( !__xuiInventoryCheckSlotPainters() ) return 1;
	if ( !__xuiInventoryCheckScrollSnapshot() ) return 1;
	if ( argc == 1 && (!__xuiInventoryAuditDrop() || !__xuiInventoryAuditKeyboard() ||
	     !__xuiInventoryAuditClip() || !__xuiInventoryAuditRange() || !__xuiInventoryAuditA11y() ||
	     !__xuiInventoryAuditAncestor() || !__xuiInventoryAuditSplit()) ) return 1;
	printf("xui_inventory_grid_test passed\n");
	return 0;
}
