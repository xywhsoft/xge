#include "xui.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(expr, message) do { if ( !(expr) ) { \
	printf("tree reveal failure: %s\n", message); iFailed = 1; goto cleanup; \
} } while ( 0 )

static xui_tree_view_node_t treeNode(int iId, int iParent, int bExpanded)
{
	return (xui_tree_view_node_t){.iId = iId, .iParent = iParent,
		.sText = "tree node", .bEnabled = 1, .bExpanded = bExpanded};
}

static int treeFixture(xui_context* ppContext, xui_widget* ppRoot, xui_widget* ppTree)
{
	return xuiCreate(ppContext) == XUI_OK && xuiInputViewport(*ppContext, 520, 200) == XUI_OK &&
		xuiWidgetCreate(*ppContext, ppRoot) == XUI_OK && xuiSetRootWidget(*ppContext, *ppRoot) == XUI_OK &&
		xuiTreeViewCreate(*ppContext, ppTree, NULL) == XUI_OK &&
		xuiWidgetAddChild(*ppRoot, *ppTree) == XUI_OK &&
		xuiWidgetSetRect(*ppTree, (xui_rect_t){10, 10, 260, 150}) == XUI_OK;
}

static int treeClickRow(xui_context pContext, xui_widget pTree, int iRow, float fX)
{
	xui_rect_t tRow = xuiTreeViewGetItemRect(pTree, iRow);
	xui_rect_t tWorld = xuiWidgetGetWorldRect(pTree);
	int iX = (int)(tWorld.fX + tRow.fX + fX);
	int iY = (int)(tWorld.fY + tRow.fY + tRow.fH / 2);
	int iLeft = XUI_POINTER_BUTTON_LEFT;
	return xuiInputPointerDown(pContext, iX, iY, iLeft, iLeft) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiInputPointerUp(pContext, iX, iY, iLeft, 0) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK;
}

static int treeLargeReveal(void)
{
	enum { PREFIX = 18000, ANCHOR, BEFORE, INNER, TARGET, AFTER, OTHER, HIDDEN, SUFFIX, COUNT };
	xui_tree_view_node_t* arrNodes = calloc(COUNT, sizeof(*arrNodes));
	xui_context pContext = NULL;
	xui_widget pRoot;
	xui_widget pTree;
	xui_rect_t tRow;
	xui_rect_t tViewport;
	int iChange;
	int iSelect;
	int iFailed = 0;
	int i;
	CHECK(arrNodes && treeFixture(&pContext, &pRoot, &pTree), "large fixture");
	for ( i = 0; i <= PREFIX; i++ ) arrNodes[i] = treeNode(i, -1, 0);
	arrNodes[PREFIX - 1].bCheckReserved = 1;
	arrNodes[ANCHOR] = treeNode(ANCHOR, -1, 0);
	arrNodes[BEFORE] = treeNode(BEFORE, ANCHOR, 0);
	arrNodes[INNER] = treeNode(INNER, ANCHOR, 0);
	arrNodes[TARGET] = treeNode(TARGET, INNER, 0);
	arrNodes[AFTER] = treeNode(AFTER, INNER, 0);
	arrNodes[OTHER] = treeNode(OTHER, ANCHOR, 0);
	arrNodes[HIDDEN] = treeNode(HIDDEN, OTHER, 0);
	arrNodes[SUFFIX] = treeNode(SUFFIX, -1, 0);
	CHECK(xuiTreeViewSetNodes(pTree, arrNodes, COUNT) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
		xuiTreeViewSetSelected(pTree, PREFIX) == XUI_OK && treeClickRow(pContext, pTree, PREFIX - 1, 30) &&
		xuiTreeViewGetSelected(pTree) == PREFIX && xuiTreeViewGetFocusIndex(pTree) == PREFIX - 1,
		"large tree has distinct selection and checkbox focus before reveal");
	iChange = xuiTreeViewGetChangeCount(pTree);
	iSelect = xuiTreeViewGetSelectCount(pTree);
	CHECK(xuiTreeViewEnsureVisible(pTree, TARGET) == XUI_OK &&
		xuiTreeViewGetNodeExpanded(pTree, ANCHOR) && xuiTreeViewGetNodeExpanded(pTree, INNER) &&
		!xuiTreeViewGetNodeExpanded(pTree, OTHER) && xuiTreeViewGetVisibleIndexOfId(pTree, HIDDEN) == -1 &&
		xuiTreeViewGetVisibleCount(pTree) == COUNT - 1 && xuiTreeViewGetChangeCount(pTree) == iChange + 1,
		"hidden reveal expands only its ancestors as one change");
	for ( i = 0; i < COUNT - 1; i++ ) {
		int iId = i < HIDDEN ? i : SUFFIX;
		CHECK(xuiTreeViewGetVisibleNodeId(pTree, i) == iId && xuiTreeViewGetVisibleIndexOfId(pTree, iId) == i,
			"large reveal preserves preorder and inverse index");
	}
	tViewport = xuiTreeViewGetViewportRect(pTree);
	tRow = xuiTreeViewGetItemRect(pTree, TARGET);
	CHECK(tRow.fY >= tViewport.fY - 0.01f && tRow.fY + tRow.fH <= tViewport.fY + tViewport.fH + 0.01f,
		"reveal scrolls the target, not the end of its branch, into view");
	printf("large reveal: expected focus=%d actual=%d selected=%d visible=%d\n",
		PREFIX - 1, xuiTreeViewGetFocusIndex(pTree), xuiTreeViewGetSelected(pTree), xuiTreeViewGetVisibleCount(pTree));
	CHECK(xuiTreeViewGetSelected(pTree) == PREFIX && xuiTreeViewGetFocusIndex(pTree) == PREFIX - 1 &&
		xuiTreeViewGetSelectCount(pTree) == iSelect, "reveal preserves independent focus and does not select");
	CHECK(xuiTreeViewSetSelected(pTree, TARGET) == XUI_OK && xuiTreeViewGetSelected(pTree) == TARGET &&
		xuiTreeViewSetNodeExpanded(pTree, ANCHOR, 0) == XUI_OK && xuiTreeViewGetSelected(pTree) == ANCHOR &&
		xuiTreeViewGetVisibleIndexOfId(pTree, TARGET) == -1 && xuiTreeViewEnsureVisible(pTree, TARGET) == XUI_OK &&
		xuiTreeViewGetVisibleIndexOfId(pTree, SUFFIX) == COUNT - 2 && xuiTreeViewGetSelectCount(pTree) == iSelect,
		"select revealed node, collapse to parent, then reveal again without a selection callback");
cleanup:
	if ( pContext ) xuiDestroy(pContext);
	free(arrNodes);
	return iFailed;
}

static int treeRejectOversizedReveal(void)
{
	xui_tree_view_node_t arrNodes[] = {treeNode(0, -1, 0), treeNode(1, -1, 0),
		treeNode(2, -1, 0), treeNode(3, 2, 0), treeNode(4, 3, 0)};
	xui_context pContext = NULL;
	xui_widget pRoot;
	xui_widget pTree;
	xui_scroll_model_t tBefore;
	xui_scroll_model_t tAfter;
	int iChange;
	int iFailed = 0;
	CHECK(treeFixture(&pContext, &pRoot, &pTree) && xuiTreeViewSetNodes(pTree, arrNodes, 5) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK && xuiTreeViewSetMetrics(pTree, XUI_LAYOUT_UNBOUNDED / 4, 0, 0, 1) == XUI_OK &&
		xuiTreeViewSetSelected(pTree, 1) == XUI_OK && xuiTreeViewGetScrollSnapshot(pTree, &tBefore) == XUI_OK,
		"oversized reveal fixture");
	iChange = xuiTreeViewGetChangeCount(pTree);
	CHECK(xuiTreeViewEnsureVisible(pTree, 4) == XUI_ERROR_INVALID_STATE &&
		xuiTreeViewGetChangeCount(pTree) == iChange && !xuiTreeViewGetNodeExpanded(pTree, 2) &&
		!xuiTreeViewGetNodeExpanded(pTree, 3) && xuiTreeViewGetVisibleCount(pTree) == 3 &&
		xuiTreeViewGetVisibleIndexOfId(pTree, 4) == -1 && xuiTreeViewGetSelected(pTree) == 1 &&
		xuiTreeViewGetFocusIndex(pTree) == 1 && xuiTreeViewGetScrollSnapshot(pTree, &tAfter) == XUI_OK &&
		tAfter.fContentHeight == tBefore.fContentHeight && tAfter.fScrollY == tBefore.fScrollY,
		"rejected reveal changes neither path nor viewport");
	CHECK(xuiTreeViewSetMetrics(pTree, 24, 0, 0, 1) == XUI_OK && xuiTreeViewEnsureVisible(pTree, 4) == XUI_OK &&
		xuiTreeViewGetVisibleIndexOfId(pTree, 4) == 4, "reveal succeeds after restoring valid metrics");
cleanup:
	if ( pContext ) xuiDestroy(pContext);
	return iFailed;
}

enum { TREE_DRAG_COLLAPSE, TREE_DRAG_REVEAL, TREE_DRAG_APPEND };

typedef struct tree_drag_t {
	xui_context pContext;
	xui_widget pTree;
	xui_data_object pObject;
	int iLeaves;
	int iExpandedAtLeave;
	int iRowsAtLeave;
	int iAppendedAtLeave;
	int iSuffixAtLeave;
	int iChangeAtLeave;
	int iSelectedAtLeave;
	int iFocusAtLeave;
	int iReplaceStatus;
	int iOperation;
} tree_drag_t;

static int treeDragSource(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	tree_drag_t* pDrag = pUser;
	if ( pEvent->iType != XUI_EVENT_DRAG_BEGIN ) return XUI_OK;
	return xuiDragBegin(pDrag->pContext, pWidget, pDrag->pObject, XUI_DRAG_EFFECT_COPY, XUI_DRAG_EFFECT_COPY);
}

static int treeDragTarget(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	tree_drag_t* pDrag = pUser;
	(void)pWidget;
	if ( pEvent->iType == XUI_EVENT_DRAG_LEAVE ) {
		xui_tree_view_node_t arrReplacement[] = {treeNode(10, -1, pDrag->iOperation != TREE_DRAG_REVEAL), treeNode(11, 10, 0)};
		pDrag->iLeaves++;
		pDrag->iExpandedAtLeave = xuiTreeViewGetNodeExpanded(pDrag->pTree, 1);
		if ( pDrag->iOperation == TREE_DRAG_APPEND ) {
			pDrag->iRowsAtLeave = xuiTreeViewGetVisibleCount(pDrag->pTree);
			pDrag->iAppendedAtLeave = xuiTreeViewGetVisibleIndexOfId(pDrag->pTree, 4);
			pDrag->iSuffixAtLeave = xuiTreeViewGetVisibleIndexOfId(pDrag->pTree, 3);
			pDrag->iChangeAtLeave = xuiTreeViewGetChangeCount(pDrag->pTree);
			pDrag->iSelectedAtLeave = xuiTreeViewGetSelected(pDrag->pTree);
			pDrag->iFocusAtLeave = xuiTreeViewGetFocusIndex(pDrag->pTree);
		}
		pDrag->iReplaceStatus = xuiTreeViewSetNodes(pDrag->pTree, arrReplacement, 2);
	} else if ( pEvent->iType == XUI_EVENT_DRAG_ENTER || pEvent->iType == XUI_EVENT_DRAG_OVER ) {
		return xuiDragAccept(pDrag->pContext, XUI_DRAG_EFFECT_COPY);
	}
	return XUI_OK;
}

static int treeDragReplacement(int iOperation)
{
	tree_drag_t tDrag = {.iOperation = iOperation};
	const int bReveal = iOperation == TREE_DRAG_REVEAL;
	const int bAppend = iOperation == TREE_DRAG_APPEND;
	xui_widget pRoot;
	xui_widget pTarget;
	xui_tree_view_node_t arrNodes[] = {treeNode(1, -1, !bReveal), treeNode(2, 1, 0), treeNode(3, -1, 0)};
	xui_rect_t tPressedRow;
	xui_rect_t tWorld;
	const int iLeft = XUI_POINTER_BUTTON_LEFT;
	int iChange;
	int iStatus;
	int iFailed = 0;
	CHECK(treeFixture(&tDrag.pContext, &pRoot, &tDrag.pTree) &&
		xuiWidgetCreate(tDrag.pContext, &pTarget) == XUI_OK && xuiWidgetAddChild(pRoot, pTarget) == XUI_OK &&
		xuiWidgetSetRect(pTarget, (xui_rect_t){320, 10, 100, 100}) == XUI_OK &&
		xuiTreeViewSetNodes(tDrag.pTree, arrNodes, 2 + bAppend) == XUI_OK && xuiLayout(tDrag.pContext) == XUI_OK &&
		xuiWidgetSetHitTestVisible(xuiTreeViewGetFrameWidget(tDrag.pTree), 0) == XUI_OK &&
		xuiWidgetSetDragEnabled(tDrag.pTree, 1) == XUI_OK && xuiWidgetSetDropEnabled(pTarget, 1) == XUI_OK &&
		xuiWidgetSetEventCallback(tDrag.pTree, treeDragSource, &tDrag) == XUI_OK &&
		xuiWidgetSetEventCallback(pTarget, treeDragTarget, &tDrag) == XUI_OK &&
		xuiDataObjectCreateOwned(&tDrag.pObject) == XUI_OK, "drag replacement fixture");
	tPressedRow = xuiTreeViewGetItemRect(tDrag.pTree, bAppend ? 2 : !bReveal);
	tWorld = xuiWidgetGetWorldRect(tDrag.pTree);
	CHECK(xuiInputPointerDown(tDrag.pContext, 85, (int)(tWorld.fY + tPressedRow.fY + tPressedRow.fH / 2), iLeft, iLeft) == XUI_OK &&
		xuiDispatchPendingEvents(tDrag.pContext) == XUI_OK && xuiGetPointerCapture(tDrag.pContext) == tDrag.pTree,
		"capture tree row before drag");
	CHECK(xuiInputPointerMove(tDrag.pContext, 340, 25, iLeft) == XUI_OK &&
		xuiDispatchPendingEvents(tDrag.pContext) == XUI_OK && xuiDragIsActive(tDrag.pContext), "start captured tree drag");
	iChange = xuiTreeViewGetChangeCount(tDrag.pTree);
	if ( bAppend ) iStatus = xuiTreeViewAddNode(tDrag.pTree, 4, 1, "appended child");
	else if ( bReveal ) iStatus = xuiTreeViewEnsureVisible(tDrag.pTree, 2);
	else iStatus = xuiTreeViewSetNodeExpanded(tDrag.pTree, 1, 0);
	printf("%s during drag: status=%d leaves=%d expanded-at-leave=%d replacement rows=%d\n",
		bAppend ? "append" : bReveal ? "reveal" : "collapse", iStatus, tDrag.iLeaves,
		tDrag.iExpandedAtLeave, xuiTreeViewGetVisibleCount(tDrag.pTree));
	if ( bAppend ) {
		printf("append at leave: rows=%d child=%d suffix=%d selection=%d focus=%d change delta=%d\n",
			tDrag.iRowsAtLeave, tDrag.iAppendedAtLeave, tDrag.iSuffixAtLeave, tDrag.iSelectedAtLeave,
			tDrag.iFocusAtLeave, tDrag.iChangeAtLeave - iChange);
		CHECK(tDrag.iRowsAtLeave == 4 && tDrag.iAppendedAtLeave == 2 && tDrag.iSuffixAtLeave == 3 &&
			tDrag.iSelectedAtLeave == 3 && tDrag.iFocusAtLeave == 3 && tDrag.iChangeAtLeave == iChange + 1,
			"drag leave sees the appended child and shifted suffix, focus and revision");
	}
	CHECK(iStatus == XUI_OK && tDrag.iLeaves == 1 && tDrag.iReplaceStatus == XUI_OK &&
		xuiGetPointerCapture(tDrag.pContext) == NULL && !xuiDragIsActive(tDrag.pContext) &&
		xuiTreeViewGetVisibleCount(tDrag.pTree) == 2 - bReveal && xuiTreeViewGetNodeExpanded(tDrag.pTree, 10) == !bReveal &&
		xuiTreeViewGetVisibleIndexOfId(tDrag.pTree, 11) == (bReveal ? -1 : 1) && tDrag.iExpandedAtLeave == (bReveal || bAppend) &&
		(!bAppend || (xuiTreeViewGetNodeCount(tDrag.pTree) == 2 && xuiTreeViewFindNode(tDrag.pTree, 4) == -1 &&
			xuiTreeViewGetChangeCount(tDrag.pTree) == iChange + 2)),
		"drag leave sees the committed operation; its replacement remains authoritative");
cleanup:
	if ( tDrag.pContext ) xuiDestroy(tDrag.pContext);
	if ( tDrag.pObject ) xuiDataObjectRelease(tDrag.pObject);
	return iFailed;
}

enum { KEEP_ROWS, REPLACE_ROWS, SELECT_OTHER, DESTROY_TREE };
static int during_cancel, cancelled, notices;

static void cancel_thumb(xui_widget bar, void* user)
{
	xui_widget tree = user;
	xui_tree_view_node_t rows[20];
	for (int i = 0; i < 20; ++i) rows[i] = treeNode(200 + i, -1, 0);
	if (xuiReleasePointerCaptureEx(xuiWidgetGetContext(tree), 7, XUI_POINTER_TYPE_TOUCH, bar) != XUI_OK) return;
	int result = XUI_OK;
	if (during_cancel == REPLACE_ROWS) result = xuiTreeViewSetNodes(tree, rows, 20);
	if (during_cancel == SELECT_OTHER) result = xuiTreeViewSetSelected(tree, 101);
	if (during_cancel == DESTROY_TREE) result = xuiWidgetDestroyChecked(tree);
	if (result == XUI_OK) ++cancelled;
}

static void selection(xui_widget tree, int id, void* user)
{
	++notices;
}

static int treeThumbReplacement(int operation)
{
	during_cancel = operation;
	cancelled = notices = 0;
	xui_context c = NULL;
	xui_widget root, tree;
	xui_tree_view_node_t rows[20];
	int iFailed = 0;
	CHECK(treeFixture(&c, &root, &tree), "thumb fixture");
	for (int i = 0; i < 20; ++i) rows[i] = treeNode(100 + i, -1, 0);
	xui_widget bar = xuiScrollFrameGetVScrollBarWidget(xuiTreeViewGetFrameWidget(tree));
	CHECK(xuiTreeViewSetNodes(tree, rows, 20) == XUI_OK && xuiWidgetSetFocusable(bar, 0) == XUI_OK &&
		xuiLayout(c) == XUI_OK && xuiSetFocusWidget(c, tree) == XUI_OK &&
		xuiDispatchPendingEvents(c) == XUI_OK, "thumb focus");
	xui_rect_t b = xuiWidgetGetWorldRect(bar), thumb = xuiScrollBarGetThumbRect(bar);
	CHECK(xuiInputPointerDownEx(c, 7, XUI_POINTER_TYPE_TOUCH, b.fX + thumb.fX + thumb.fW / 2,
		b.fY + thumb.fY + thumb.fH / 2, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(c) == XUI_OK && xuiGetPointerCaptureEx(c, 7, XUI_POINTER_TYPE_TOUCH) == bar,
		"thumb capture");
	CHECK(xuiWidgetSetCancelAction(bar, cancel_thumb, tree) == XUI_OK &&
		xuiTreeViewSetSelect(tree, selection, NULL) == XUI_OK, "install observers");
	if (operation == DESTROY_TREE) {
		CHECK(xuiTreeViewSetSelected(tree, 119) == XUI_ERROR_INVALID_STATE && cancelled == 1 &&
			xuiWidgetGetChildCount(root) == 0 && !notices, "programmatic reveal can retire the tree");
	} else {
		int expected = operation == KEEP_ROWS ? 119 : operation == SELECT_OTHER ? 101 : -1;
		CHECK(xuiInputKeyDown(c, XUI_KEY_END, 0) == XUI_OK && cancelled == 1, "End cancels thumb drag");
		CHECK(xuiTreeViewGetSelected(tree) == expected && notices == (operation == KEEP_ROWS) &&
			xuiTreeViewGetFocusIndex(tree) == (expected < 0 ? -1 : expected - 100),
			"End must respect a replacement or a nested selection and suppress stale callbacks");
	}
cleanup:
	xuiDestroy(c);
	return iFailed;
}

int main(void)
{
	int iFailed = treeLargeReveal();
	for (int mode = KEEP_ROWS; mode <= DESTROY_TREE; ++mode) iFailed |= treeThumbReplacement(mode);
	iFailed |= treeRejectOversizedReveal();
	iFailed |= treeDragReplacement(TREE_DRAG_REVEAL);
	iFailed |= treeDragReplacement(TREE_DRAG_COLLAPSE);
	iFailed |= treeDragReplacement(TREE_DRAG_APPEND);
	if ( !iFailed ) printf("xui_tree_view_reveal_test passed\n");
	return iFailed;
}
