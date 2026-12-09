#include "xui.h"

#include <limits.h>
#include <stdio.h>

#define XUI_TEST_CHECK(expr, msg) \
	do { \
		if ( !(expr) ) { \
			printf("xui_layout_test failed: %s\n", (msg)); \
			iFailed = 1; \
			goto cleanup; \
		} \
	} while ( 0 )

static int __xuiTestRectEquals(xui_rect_t tRect, float fX, float fY, float fW, float fH)
{
	return (tRect.fX == fX) && (tRect.fY == fY) && (tRect.fW == fW) && (tRect.fH == fH);
}

static xui_thickness_t __xuiTestThickness(float fLeft, float fTop, float fRight, float fBottom)
{
	xui_thickness_t tValue;

	tValue.fLeft = fLeft;
	tValue.fTop = fTop;
	tValue.fRight = fRight;
	tValue.fBottom = fBottom;
	return tValue;
}

static xui_table_track_t __xuiTestTrack(int iSizeMode, float fValue)
{
	xui_table_track_t tTrack;

	tTrack.iSizeMode = iSizeMode;
	tTrack.fValue = fValue;
	tTrack.fMin = 0.0f;
	tTrack.fMax = XUI_LAYOUT_UNBOUNDED;
	tTrack.fWeight = 1.0f;
	tTrack.fShrink = 0.0f;
	return tTrack;
}

static int __xuiTestAttachedArrange(void)
{
	xui_context pContext = NULL;
	xui_widget pRoot = NULL;
	xui_widget pParent = NULL;
	xui_widget pChild = NULL;
	xui_widget pLeaf = NULL;
	xui_vec2_t tMeasured;
	int iFailed = 0;
	int i;
	XUI_TEST_CHECK(xuiCreate(&pContext) == XUI_OK, "subtree context create");
	XUI_TEST_CHECK(xuiWidgetCreate(pContext, &pRoot) == XUI_OK &&
		xuiWidgetCreate(pContext, &pParent) == XUI_OK &&
		xuiWidgetCreate(pContext, &pChild) == XUI_OK &&
		xuiWidgetCreate(pContext, &pLeaf) == XUI_OK, "subtree widget create");
	XUI_TEST_CHECK(xuiSetRootWidget(pContext, pRoot) == XUI_OK &&
		xuiWidgetAddChild(pRoot, pParent) == XUI_OK &&
		xuiWidgetAddChild(pParent, pChild) == XUI_OK &&
		xuiWidgetAddChild(pChild, pLeaf) == XUI_OK, "subtree attach");
	(void)xuiWidgetSetRect(pParent, (xui_rect_t){31, 47, 200, 150});
	(void)xuiWidgetSetRect(pChild, (xui_rect_t){17, 19, 80, 60});
	(void)xuiWidgetSetRect(pLeaf, (xui_rect_t){5, 7, 21, 13});
	XUI_TEST_CHECK(xuiWidgetArrange(pRoot, (xui_rect_t){11, 13, 400, 300}) == XUI_OK,
		"offset root arrange");
	XUI_TEST_CHECK(xuiWidgetArrangeChild(pRoot, pChild, (xui_rect_t){0, 0, 1, 1}) == XUI_ERROR_INVALID_ARGUMENT,
		"subtree arrange accepted a non-parent");
	for ( i = 0; i < 8; i++ ) {
		/* Move the parent without refreshing its cached layout result first. */
		(void)xuiWidgetSetRect(pParent, (xui_rect_t){51 + i, 67 + i, 200, 150});
		(void)xuiWidgetInvalidate(pChild, XUI_WIDGET_DIRTY_LAYOUT);
		XUI_TEST_CHECK(xuiWidgetMeasure(pChild, (xui_vec2_t){200, 150}, &tMeasured) == XUI_OK,
			"mounted child measure");
		XUI_TEST_CHECK(xuiWidgetArrangeChild(pParent, pChild, (xui_rect_t){-19, 23, 90, 70}) == XUI_OK,
			"mounted child arrange");
		XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pChild), -19, 23, 90, 70),
			"subtree local rect drifted");
		XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetWorldRect(pLeaf), 48 + i, 110 + i, 21, 13),
			"subtree descendant world rect drifted");
		XUI_TEST_CHECK(xuiWidgetArrange(pRoot, (xui_rect_t){11, 13, 400, 300}) == XUI_OK,
			"root layout after subtree update");
		XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetWorldRect(pLeaf), 48 + i, 110 + i, 21, 13),
			"root layout reset a mounted subtree to root coordinates");
	}
cleanup:
	if ( pContext != NULL ) xuiDestroy(pContext);
	return !iFailed;
}

static int __xuiTestStableAuthoredRect(void)
{
	xui_context context = NULL;
	xui_widget root = NULL, child = NULL, sibling = NULL;
	int iFailed = 0;
	const int layouts[] = {XUI_LAYOUT_MANUAL, XUI_LAYOUT_OVERLAY, XUI_LAYOUT_FLOW};
	XUI_TEST_CHECK(xuiCreate(&context) == XUI_OK && xuiSetViewportSize(context, 300, 180) == XUI_OK,
		"authored-rect context");
	XUI_TEST_CHECK(xuiWidgetCreate(context, &root) == XUI_OK && xuiWidgetCreate(context, &child) == XUI_OK &&
		xuiWidgetCreate(context, &sibling) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK &&
		xuiWidgetAddChild(root, child) == XUI_OK && xuiWidgetAddChild(root, sibling) == XUI_OK,
		"authored-rect widgets");
	XUI_TEST_CHECK(xuiWidgetSetFlowMode(child, XUI_FLOW_ABSOLUTE) == XUI_OK &&
		xuiWidgetSetRect(sibling, (xui_rect_t){80, 20, 20, 20}) == XUI_OK,
		"authored-rect fixture");
	for (size_t i = 0; i < sizeof(layouts) / sizeof(layouts[0]); ++i) {
		XUI_TEST_CHECK(xuiWidgetSetLayoutType(root, layouts[i]) == XUI_OK &&
			xuiWidgetSetPadding(root, __xuiTestThickness(10, 11, 7, 8)) == XUI_OK &&
			xuiWidgetSetMargin(child, __xuiTestThickness(3, 4, 0, 0)) == XUI_OK &&
			xuiWidgetSetRect(child, (xui_rect_t){22, 28, 40, 30}) == XUI_OK && xuiLayout(context) == XUI_OK,
			"initial authored rectangle");
		XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(child), 35, 43, 40, 30), "initial inset applied once");
		for (int visible = 0; visible < 2; ++visible) {
			XUI_TEST_CHECK(xuiWidgetSetVisible(sibling, visible) == XUI_OK && xuiLayout(context) == XUI_OK &&
				__xuiTestRectEquals(xuiWidgetGetRect(child), 35, 43, 40, 30), "inset accumulated on relayout");
		}
		XUI_TEST_CHECK(xuiWidgetSetPadding(root, __xuiTestThickness(18, 9, 7, 8)) == XUI_OK && xuiLayout(context) == XUI_OK &&
			__xuiTestRectEquals(xuiWidgetGetRect(child), 43, 41, 40, 30), "padding change used stale arranged bounds");
		XUI_TEST_CHECK(xuiWidgetSetRect(child, xuiWidgetGetRect(child)) == XUI_OK && xuiLayout(context) == XUI_OK &&
			__xuiTestRectEquals(xuiWidgetGetRect(child), 64, 54, 40, 30), "same-pixel SetRect failed to change authored bounds");
		XUI_TEST_CHECK(xuiWidgetArrangeChild(root, child, (xui_rect_t){62, 59, 42, 31}) == XUI_OK &&
			__xuiTestRectEquals(xuiWidgetGetRect(child), 62, 59, 42, 31), "parent-local immediate arrange");
		XUI_TEST_CHECK(xuiWidgetSetPadding(root, __xuiTestThickness(17, 8, 7, 8)) == XUI_OK && xuiLayout(context) == XUI_OK &&
			__xuiTestRectEquals(xuiWidgetGetRect(child), 62, 59, 42, 31), "layout displaced a parent-local arrangement");
		XUI_TEST_CHECK(xuiWidgetSetRect(child, (xui_rect_t){62, 59, 42, 31}) == XUI_OK && xuiLayout(context) == XUI_OK &&
			__xuiTestRectEquals(xuiWidgetGetRect(child), 82, 71, 42, 31), "SetRect did not restore content-relative positioning");
	}
	XUI_TEST_CHECK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_ROW) == XUI_OK &&
		xuiWidgetSetSizeMode(child, XUI_SIZE_FILL, XUI_SIZE_FILL) == XUI_OK && xuiLayout(context) == XUI_OK &&
		xuiWidgetGetRect(child).fW > 42, "row did not arrange the child at a different size");
	XUI_TEST_CHECK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK && xuiLayout(context) == XUI_OK &&
		__xuiTestRectEquals(xuiWidgetGetRect(child), 82, 71, 42, 31), "manual layout lost the authored rectangle after a layout change");
cleanup:
	if (context != NULL) xuiDestroy(context);
	return !iFailed;
}

static int __xuiTestManualFill(void)
{
	xui_context context = NULL;
	xui_widget root = NULL, fill = NULL, fixed = NULL;
	int iFailed = 0;
	XUI_TEST_CHECK(xuiCreate(&context) == XUI_OK && xuiSetViewportSize(context, 300, 180) == XUI_OK,
		"manual fill context");
	XUI_TEST_CHECK(xuiWidgetCreate(context, &root) == XUI_OK && xuiWidgetCreate(context, &fill) == XUI_OK &&
		xuiWidgetCreate(context, &fixed) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK &&
		xuiWidgetAddChild(root, fill) == XUI_OK && xuiWidgetAddChild(root, fixed) == XUI_OK, "manual fill widgets");
	XUI_TEST_CHECK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL_FILL) == XUI_OK &&
		xuiWidgetSetPadding(root, __xuiTestThickness(10, 11, 7, 8)) == XUI_OK &&
		xuiWidgetSetMargin(fill, __xuiTestThickness(3, 4, 17, 19)) == XUI_OK &&
		xuiWidgetSetRect(fill, (xui_rect_t){-12, 29, 42, 31}) == XUI_OK &&
		xuiWidgetSetRect(fixed, (xui_rect_t){20, 30, 40, 50}) == XUI_OK &&
		xuiWidgetSetSizeMode(fill, XUI_SIZE_FILL, XUI_SIZE_FILL) == XUI_OK && xuiLayout(context) == XUI_OK,
		"manual fill initial layout");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(fill), 1, 44, 295, 132) &&
		__xuiTestRectEquals(xuiWidgetGetRect(fixed), 30, 41, 40, 50), "manual fill respects offsets and fixed siblings");
	XUI_TEST_CHECK(xuiSetViewportSize(context, 120, 38) == XUI_OK && xuiLayout(context) == XUI_OK &&
		__xuiTestRectEquals(xuiWidgetGetRect(fill), 1, 44, 115, 0), "manual fill can shrink past its origin");
	XUI_TEST_CHECK(xuiWidgetSetSizeMode(fill, XUI_SIZE_CONTENT, XUI_SIZE_FILL) == XUI_OK &&
		xuiSetViewportSize(context, 360, 220) == XUI_OK && xuiLayout(context) == XUI_OK &&
		__xuiTestRectEquals(xuiWidgetGetRect(fill), 1, 44, 42, 172), "manual fill keeps the other authored axis");
	XUI_TEST_CHECK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK && xuiLayout(context) == XUI_OK &&
		__xuiTestRectEquals(xuiWidgetGetRect(fill), 1, 44, 42, 31), "manual mode restores the authored rectangle");
cleanup:
	if ( context != NULL ) xuiDestroy(context);
	return !iFailed;
}

int main(void)
{
	xui_context pContext;
	xui_widget pRoot;
	xui_widget pA;
	xui_widget pB;
	xui_widget pC;
	xui_vec2_t tMeasured;
	xui_table_track_t tTrack;
	int iRet;
	int iFailed;
	int iWidthMode;
	int iHeightMode;
	int iRows;
	int iColumns;
	int iRow;
	int iColumn;
	int iRowSpan;
	int iColumnSpan;
	float fGridItemWidth;
	float fGridItemHeight;

	pContext = NULL;
	pRoot = NULL;
	pA = NULL;
	pB = NULL;
	pC = NULL;
	iFailed = 0;

	iRet = xuiCreate(&pContext);
	XUI_TEST_CHECK((iRet == XUI_OK) && (pContext != NULL), "xuiCreate failed");
	iRet = xuiSetViewportSize(pContext, 300.0f, 100.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set viewport failed");

	iRet = xuiWidgetCreate(pContext, &pRoot);
	XUI_TEST_CHECK((iRet == XUI_OK) && (pRoot != NULL), "root create failed");
	XUI_TEST_CHECK(xuiWidgetGetOverflow(pRoot) == XUI_OVERFLOW_CLIP, "widget overflow is not clipped by default");
	iRet = xuiWidgetCreate(pContext, &pA);
	XUI_TEST_CHECK((iRet == XUI_OK) && (pA != NULL), "A create failed");
	iRet = xuiWidgetCreate(pContext, &pB);
	XUI_TEST_CHECK((iRet == XUI_OK) && (pB != NULL), "B create failed");
	iRet = xuiWidgetCreate(pContext, &pC);
	XUI_TEST_CHECK((iRet == XUI_OK) && (pC != NULL), "C create failed");

	iRet = xuiSetRootWidget(pContext, pRoot);
	XUI_TEST_CHECK(iRet == XUI_OK, "set root failed");
	iRet = xuiWidgetAddChild(pRoot, pA);
	XUI_TEST_CHECK(iRet == XUI_OK, "add A failed");
	iRet = xuiWidgetAddChild(pRoot, pB);
	XUI_TEST_CHECK(iRet == XUI_OK, "add B failed");
	iRet = xuiWidgetAddChild(pRoot, pC);
	XUI_TEST_CHECK(iRet == XUI_OK, "add C failed");

	iRet = xuiWidgetSetLayoutType(pRoot, XUI_LAYOUT_ROW);
	XUI_TEST_CHECK(iRet == XUI_OK, "set row layout failed");
	iRet = xuiWidgetSetPadding(pRoot, __xuiTestThickness(10.0f, 10.0f, 10.0f, 10.0f));
	XUI_TEST_CHECK(iRet == XUI_OK, "set padding failed");
	iRet = xuiWidgetSetGap(pRoot, 5.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set row gap failed");
	iRet = xuiWidgetSetPreferredSize(pA, (xui_vec2_t){50.0f, 20.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "set A preferred failed");
	iRet = xuiWidgetSetPreferredSize(pC, (xui_vec2_t){30.0f, 40.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "set C preferred failed");
	iRet = xuiWidgetSetSizeMode(pB, XUI_SIZE_FILL, XUI_SIZE_FILL);
	XUI_TEST_CHECK(iRet == XUI_OK, "set B fill failed");
	iRet = xuiWidgetGetSizeMode(pB, &iWidthMode, &iHeightMode);
	XUI_TEST_CHECK((iRet == XUI_OK) && (iWidthMode == XUI_SIZE_FILL) && (iHeightMode == XUI_SIZE_FILL), "get B size mode failed");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "row layout failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pRoot), 0.0f, 0.0f, 300.0f, 100.0f), "root arrange failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pA), 10.0f, 10.0f, 50.0f, 20.0f), "row A rect failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pB), 65.0f, 10.0f, 190.0f, 80.0f), "row B rect failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pC), 260.0f, 10.0f, 30.0f, 40.0f), "row C rect failed");

	iRet = xuiWidgetSetLayoutType(pRoot, XUI_LAYOUT_COLUMN);
	XUI_TEST_CHECK(iRet == XUI_OK, "set column layout failed");
	iRet = xuiWidgetSetPadding(pRoot, __xuiTestThickness(0.0f, 0.0f, 0.0f, 0.0f));
	XUI_TEST_CHECK(iRet == XUI_OK, "clear padding failed");
	iRet = xuiWidgetSetGap(pRoot, 4.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set column gap failed");
	iRet = xuiWidgetSetPreferredSize(pA, (xui_vec2_t){40.0f, 10.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "set A column preferred failed");
	iRet = xuiWidgetSetPreferredSize(pC, (xui_vec2_t){30.0f, 20.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "set C column preferred failed");
	iRet = xuiWidgetSetAlign(pC, XUI_ALIGN_END, XUI_ALIGN_START);
	XUI_TEST_CHECK(iRet == XUI_OK, "set C align failed");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "column layout failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pA), 0.0f, 0.0f, 40.0f, 10.0f), "column A rect failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pB), 0.0f, 14.0f, 300.0f, 62.0f), "column B rect failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pC), 270.0f, 80.0f, 30.0f, 20.0f), "column C rect failed");

	iRet = xuiWidgetSetLayoutType(pRoot, XUI_LAYOUT_OVERLAY);
	XUI_TEST_CHECK(iRet == XUI_OK, "set overlay layout failed");
	iRet = xuiWidgetSetAlign(pA, XUI_ALIGN_CENTER, XUI_ALIGN_CENTER);
	XUI_TEST_CHECK(iRet == XUI_OK, "set A center failed");
	iRet = xuiWidgetSetPreferredSize(pA, (xui_vec2_t){50.0f, 20.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "set A overlay preferred failed");
	iRet = xuiWidgetSetMargin(pB, __xuiTestThickness(5.0f, 5.0f, 5.0f, 5.0f));
	XUI_TEST_CHECK(iRet == XUI_OK, "set B margin failed");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "overlay layout failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pA), 125.0f, 40.0f, 50.0f, 20.0f), "overlay A center failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pB), 5.0f, 5.0f, 290.0f, 90.0f), "overlay B fill failed");

	iRet = xuiWidgetMeasure(pA, (xui_vec2_t){XUI_LAYOUT_UNBOUNDED, XUI_LAYOUT_UNBOUNDED}, &tMeasured);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tMeasured.fX == 50.0f) && (tMeasured.fY == 20.0f), "measure A failed");
	iRet = xuiWidgetSetPreferredSize(pA, (xui_vec2_t){60.0f, 20.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "resize A preferred failed");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "overlay relayout failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pA), 120.0f, 40.0f, 60.0f, 20.0f), "overlay relayout center failed");

	iRet = xuiWidgetSetLayoutType(pRoot, XUI_LAYOUT_FLOW);
	XUI_TEST_CHECK(iRet == XUI_OK, "set flow layout failed");
	iRet = xuiWidgetSetGap(pRoot, 5.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set flow gap failed");
	iRet = xuiWidgetSetVisible(pB, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "show B failed");
	iRet = xuiWidgetSetMargin(pA, __xuiTestThickness(0.0f, 0.0f, 0.0f, 0.0f));
	XUI_TEST_CHECK(iRet == XUI_OK, "clear A margin failed");
	iRet = xuiWidgetSetMargin(pB, __xuiTestThickness(0.0f, 0.0f, 0.0f, 0.0f));
	XUI_TEST_CHECK(iRet == XUI_OK, "clear B margin failed");
	iRet = xuiWidgetSetMargin(pC, __xuiTestThickness(0.0f, 0.0f, 0.0f, 0.0f));
	XUI_TEST_CHECK(iRet == XUI_OK, "clear C margin failed");
	iRet = xuiWidgetSetSizeMode(pA, XUI_SIZE_FIXED, XUI_SIZE_FIXED);
	XUI_TEST_CHECK(iRet == XUI_OK, "set A flow size mode failed");
	iRet = xuiWidgetSetSizeMode(pB, XUI_SIZE_FIXED, XUI_SIZE_FIXED);
	XUI_TEST_CHECK(iRet == XUI_OK, "set B flow size mode failed");
	iRet = xuiWidgetSetSizeMode(pC, XUI_SIZE_FIXED, XUI_SIZE_FIXED);
	XUI_TEST_CHECK(iRet == XUI_OK, "set C flow size mode failed");
	iRet = xuiWidgetSetAlign(pA, XUI_ALIGN_START, XUI_ALIGN_START);
	XUI_TEST_CHECK(iRet == XUI_OK, "set A flow align failed");
	iRet = xuiWidgetSetAlign(pB, XUI_ALIGN_START, XUI_ALIGN_START);
	XUI_TEST_CHECK(iRet == XUI_OK, "set B flow align failed");
	iRet = xuiWidgetSetAlign(pC, XUI_ALIGN_START, XUI_ALIGN_START);
	XUI_TEST_CHECK(iRet == XUI_OK, "set C flow align failed");
	iRet = xuiWidgetSetPreferredSize(pA, (xui_vec2_t){80.0f, 10.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "set A flow preferred failed");
	iRet = xuiWidgetSetPreferredSize(pB, (xui_vec2_t){80.0f, 20.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "set B flow preferred failed");
	iRet = xuiWidgetSetPreferredSize(pC, (xui_vec2_t){150.0f, 15.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "set C flow preferred failed");
	iRet = xuiWidgetSetFlowMode(pA, XUI_FLOW_INLINE);
	XUI_TEST_CHECK(iRet == XUI_OK, "set A inline failed");
	iRet = xuiWidgetSetFlowMode(pB, XUI_FLOW_INLINE);
	XUI_TEST_CHECK(iRet == XUI_OK, "set B inline failed");
	iRet = xuiWidgetSetFlowMode(pC, XUI_FLOW_INLINE);
	XUI_TEST_CHECK(iRet == XUI_OK, "set C inline failed");
	XUI_TEST_CHECK(xuiWidgetGetFlowMode(pC) == XUI_FLOW_INLINE, "get C flow mode failed");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "flow layout failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pA), 0.0f, 0.0f, 80.0f, 10.0f), "flow A inline rect failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pB), 85.0f, 0.0f, 80.0f, 20.0f), "flow B inline rect failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pC), 0.0f, 25.0f, 150.0f, 15.0f), "flow C wrap rect failed");
	iRet = xuiWidgetSetFlowMode(pB, XUI_FLOW_BLOCK);
	XUI_TEST_CHECK(iRet == XUI_OK, "set B block failed");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "flow block layout failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pA), 0.0f, 0.0f, 80.0f, 10.0f), "flow block A rect failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pB), 0.0f, 15.0f, 80.0f, 20.0f), "flow block B rect failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pC), 0.0f, 40.0f, 150.0f, 15.0f), "flow block C rect failed");

	iRet = xuiWidgetSetLayoutType(pRoot, XUI_LAYOUT_TABLE);
	XUI_TEST_CHECK(iRet == XUI_OK, "set table layout failed");
	iRet = xuiWidgetSetGap(pRoot, 2.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set table gap failed");
	iRet = xuiWidgetSetTableSize(pRoot, 2, 3);
	XUI_TEST_CHECK(iRet == XUI_OK, "set table size failed");
	iRet = xuiWidgetGetTableSize(pRoot, &iRows, &iColumns);
	XUI_TEST_CHECK((iRet == XUI_OK) && (iRows == 2) && (iColumns == 3), "get table size failed");
	iRet = xuiWidgetSetTableSize(pRoot, INT_MAX, INT_MAX);
	XUI_TEST_CHECK(iRet == XUI_ERROR_LIMIT_EXCEEDED, "oversized table track count was accepted");
	iRet = xuiWidgetGetTableSize(pRoot, &iRows, &iColumns);
	XUI_TEST_CHECK((iRet == XUI_OK) && (iRows == 2) && (iColumns == 3),
		"failed table resize changed the committed track counts");
	tTrack = __xuiTestTrack(XUI_SIZE_FIXED, 40.0f);
	iRet = xuiWidgetSetTableColumn(pRoot, 0, &tTrack);
	XUI_TEST_CHECK(iRet == XUI_OK, "set table column 0 failed");
	tTrack = __xuiTestTrack(XUI_SIZE_CONTENT, 0.0f);
	iRet = xuiWidgetSetTableColumn(pRoot, 1, &tTrack);
	XUI_TEST_CHECK(iRet == XUI_OK, "set table column 1 failed");
	tTrack = __xuiTestTrack(XUI_SIZE_FILL, 0.0f);
	iRet = xuiWidgetSetTableColumn(pRoot, 2, &tTrack);
	XUI_TEST_CHECK(iRet == XUI_OK, "set table column 2 failed");
	tTrack = __xuiTestTrack(XUI_SIZE_FILL, 0.0f);
	iRet = xuiWidgetSetTableRow(pRoot, 1, &tTrack);
	XUI_TEST_CHECK(iRet == XUI_OK, "set table row 1 failed");
	iRet = xuiWidgetGetTableColumn(pRoot, 2, &tTrack);
	XUI_TEST_CHECK((iRet == XUI_OK) && (tTrack.iSizeMode == XUI_SIZE_FILL), "get table column failed");
	iRet = xuiWidgetSetTableCell(pA, 0, 0, 1, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "set A cell failed");
	iRet = xuiWidgetSetTableCell(pB, 0, 1, 1, 1);
	XUI_TEST_CHECK(iRet == XUI_OK, "set B cell failed");
	iRet = xuiWidgetSetTableCell(pC, 1, 0, 1, 3);
	XUI_TEST_CHECK(iRet == XUI_OK, "set C cell failed");
	iRet = xuiWidgetGetTableCell(pC, &iRow, &iColumn, &iRowSpan, &iColumnSpan);
	XUI_TEST_CHECK((iRet == XUI_OK) && (iRow == 1) && (iColumn == 0) && (iRowSpan == 1) && (iColumnSpan == 3), "get C cell failed");
	iRet = xuiWidgetSetFlowMode(pB, XUI_FLOW_INLINE);
	XUI_TEST_CHECK(iRet == XUI_OK, "reset B flow mode failed");
	iRet = xuiWidgetSetPreferredSize(pA, (xui_vec2_t){30.0f, 10.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "set A table preferred failed");
	iRet = xuiWidgetSetPreferredSize(pB, (xui_vec2_t){50.0f, 20.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "set B table preferred failed");
	iRet = xuiWidgetSetPreferredSize(pC, (xui_vec2_t){100.0f, 10.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "set C table preferred failed");
	iRet = xuiWidgetSetSizeMode(pC, XUI_SIZE_FILL, XUI_SIZE_FIXED);
	XUI_TEST_CHECK(iRet == XUI_OK, "set C table fill failed");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "table layout failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pA), 0.0f, 0.0f, 30.0f, 10.0f), "table A rect failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pB), 42.0f, 0.0f, 50.0f, 20.0f), "table B rect failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pC), 0.0f, 22.0f, 300.0f, 10.0f), "table C span rect failed");

	iRet = xuiWidgetSetLayoutType(pRoot, XUI_LAYOUT_DOCK);
	XUI_TEST_CHECK(iRet == XUI_OK, "set dock layout failed");
	iRet = xuiWidgetSetGap(pRoot, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set dock gap failed");
	iRet = xuiWidgetSetDock(pA, XUI_DOCK_LEFT);
	XUI_TEST_CHECK((iRet == XUI_OK) && (xuiWidgetGetDock(pA) == XUI_DOCK_LEFT), "set A dock left failed");
	iRet = xuiWidgetSetDock(pB, XUI_DOCK_TOP);
	XUI_TEST_CHECK(iRet == XUI_OK, "set B dock top failed");
	iRet = xuiWidgetSetDock(pC, XUI_DOCK_FILL);
	XUI_TEST_CHECK(iRet == XUI_OK, "set C dock fill failed");
	iRet = xuiWidgetSetSizeMode(pA, XUI_SIZE_FIXED, XUI_SIZE_FILL);
	XUI_TEST_CHECK(iRet == XUI_OK, "set A dock size mode failed");
	iRet = xuiWidgetSetSizeMode(pB, XUI_SIZE_FILL, XUI_SIZE_FIXED);
	XUI_TEST_CHECK(iRet == XUI_OK, "set B dock size mode failed");
	iRet = xuiWidgetSetSizeMode(pC, XUI_SIZE_FILL, XUI_SIZE_FILL);
	XUI_TEST_CHECK(iRet == XUI_OK, "set C dock size mode failed");
	iRet = xuiWidgetSetPreferredSize(pA, (xui_vec2_t){40.0f, 10.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "set A dock preferred failed");
	iRet = xuiWidgetSetPreferredSize(pB, (xui_vec2_t){10.0f, 20.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "set B dock preferred failed");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "dock layout failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pA), 0.0f, 0.0f, 40.0f, 100.0f), "dock A rect failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pB), 40.0f, 0.0f, 260.0f, 20.0f), "dock B rect failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pC), 40.0f, 20.0f, 260.0f, 80.0f), "dock C rect failed");

	iRet = xuiWidgetSetLayoutType(pRoot, XUI_LAYOUT_GRID);
	XUI_TEST_CHECK(iRet == XUI_OK, "set grid layout failed");
	iRet = xuiWidgetSetGap(pRoot, 5.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set grid gap failed");
	iRet = xuiWidgetSetGridMetrics(pRoot, 2, 40.0f, 20.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set grid metrics failed");
	iRet = xuiWidgetGetGridMetrics(pRoot, &iColumns, &fGridItemWidth, &fGridItemHeight);
	XUI_TEST_CHECK((iRet == XUI_OK) && (iColumns == 2) && (fGridItemWidth == 40.0f) && (fGridItemHeight == 20.0f), "get grid metrics failed");
	iRet = xuiWidgetSetSizeMode(pA, XUI_SIZE_FIXED, XUI_SIZE_FIXED);
	XUI_TEST_CHECK(iRet == XUI_OK, "set A grid size mode failed");
	iRet = xuiWidgetSetSizeMode(pB, XUI_SIZE_FIXED, XUI_SIZE_FIXED);
	XUI_TEST_CHECK(iRet == XUI_OK, "set B grid size mode failed");
	iRet = xuiWidgetSetSizeMode(pC, XUI_SIZE_FIXED, XUI_SIZE_FIXED);
	XUI_TEST_CHECK(iRet == XUI_OK, "set C grid size mode failed");
	iRet = xuiWidgetSetPreferredSize(pA, (xui_vec2_t){10.0f, 10.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "set A grid preferred failed");
	iRet = xuiWidgetSetPreferredSize(pB, (xui_vec2_t){20.0f, 10.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "set B grid preferred failed");
	iRet = xuiWidgetSetPreferredSize(pC, (xui_vec2_t){30.0f, 10.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "set C grid preferred failed");
	iRet = xuiWidgetSetAlign(pA, XUI_ALIGN_START, XUI_ALIGN_START);
	XUI_TEST_CHECK(iRet == XUI_OK, "set A grid align failed");
	iRet = xuiWidgetSetAlign(pB, XUI_ALIGN_START, XUI_ALIGN_START);
	XUI_TEST_CHECK(iRet == XUI_OK, "set B grid align failed");
	iRet = xuiWidgetSetAlign(pC, XUI_ALIGN_START, XUI_ALIGN_START);
	XUI_TEST_CHECK(iRet == XUI_OK, "set C grid align failed");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "grid layout failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pA), 0.0f, 0.0f, 10.0f, 10.0f), "grid A rect failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pB), 45.0f, 0.0f, 20.0f, 10.0f), "grid B rect failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pC), 0.0f, 25.0f, 30.0f, 10.0f), "grid C rect failed");

	iRet = xuiSetViewportSize(pContext, 29.0f, 10.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set fractional distribution viewport failed");
	iRet = xuiWidgetSetLayoutType(pRoot, XUI_LAYOUT_ROW);
	XUI_TEST_CHECK(iRet == XUI_OK, "set snap row layout failed");
	iRet = xuiWidgetSetGap(pRoot, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "clear snap row gap failed");
	iRet = xuiWidgetSetPreferredSize(pA, (xui_vec2_t){0.0f, 0.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "clear A snap preferred failed");
	iRet = xuiWidgetSetPreferredSize(pB, (xui_vec2_t){0.0f, 0.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "clear B snap preferred failed");
	iRet = xuiWidgetSetPreferredSize(pC, (xui_vec2_t){0.0f, 0.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "clear C snap preferred failed");
	iRet = xuiWidgetSetSizeMode(pA, XUI_SIZE_FILL, XUI_SIZE_FILL);
	XUI_TEST_CHECK(iRet == XUI_OK, "set A snap fill failed");
	iRet = xuiWidgetSetSizeMode(pB, XUI_SIZE_FILL, XUI_SIZE_FILL);
	XUI_TEST_CHECK(iRet == XUI_OK, "set B snap fill failed");
	iRet = xuiWidgetSetSizeMode(pC, XUI_SIZE_FILL, XUI_SIZE_FILL);
	XUI_TEST_CHECK(iRet == XUI_OK, "set C snap fill failed");
	iRet = xuiWidgetSetAlign(pA, XUI_ALIGN_STRETCH, XUI_ALIGN_STRETCH);
	XUI_TEST_CHECK(iRet == XUI_OK, "set A snap stretch failed");
	iRet = xuiWidgetSetAlign(pB, XUI_ALIGN_STRETCH, XUI_ALIGN_STRETCH);
	XUI_TEST_CHECK(iRet == XUI_OK, "set B snap stretch failed");
	iRet = xuiWidgetSetAlign(pC, XUI_ALIGN_STRETCH, XUI_ALIGN_STRETCH);
	XUI_TEST_CHECK(iRet == XUI_OK, "set C snap stretch failed");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "snap row layout failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pRoot), 0.0f, 0.0f, 29.0f, 10.0f), "snap root rect failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pA), 0.0f, 0.0f, 10.0f, 10.0f), "snap row A 29/3 rect failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pB), 10.0f, 0.0f, 9.0f, 10.0f), "snap row B 29/3 rect failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pC), 19.0f, 0.0f, 10.0f, 10.0f), "snap row C 29/3 rect failed");

	iRet = xuiSetViewportSize(pContext, 120.0f, 90.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set minimum column viewport failed");
	iRet = xuiWidgetSetLayoutType(pRoot, XUI_LAYOUT_COLUMN);
	XUI_TEST_CHECK(iRet == XUI_OK, "set minimum column layout failed");
	iRet = xuiWidgetSetPadding(pRoot, __xuiTestThickness(0.0f, 0.0f, 0.0f, 0.0f));
	XUI_TEST_CHECK(iRet == XUI_OK, "clear minimum column padding failed");
	iRet = xuiWidgetSetGap(pRoot, 0.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "clear minimum column gap failed");
	iRet = xuiWidgetSetSizeMode(pA, XUI_SIZE_FIXED, XUI_SIZE_FIXED);
	XUI_TEST_CHECK(iRet == XUI_OK, "set minimum content mode failed");
	iRet = xuiWidgetSetSizeMode(pB, XUI_SIZE_FIXED, XUI_SIZE_FIXED);
	XUI_TEST_CHECK(iRet == XUI_OK, "set minimum input mode failed");
	iRet = xuiWidgetSetSizeMode(pC, XUI_SIZE_FIXED, XUI_SIZE_FIXED);
	XUI_TEST_CHECK(iRet == XUI_OK, "set minimum footer mode failed");
	iRet = xuiWidgetSetPreferredSize(pA, (xui_vec2_t){100.0f, 240.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "set minimum content preferred size failed");
	iRet = xuiWidgetSetPreferredSize(pB, (xui_vec2_t){100.0f, 30.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "set minimum input preferred size failed");
	iRet = xuiWidgetSetPreferredSize(pC, (xui_vec2_t){100.0f, 36.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "set minimum footer preferred size failed");
	iRet = xuiWidgetSetMinSize(pA, (xui_vec2_t){0.0f, 0.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "clear minimum content size failed");
	iRet = xuiWidgetSetMinSize(pB, (xui_vec2_t){0.0f, 30.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "set minimum input size failed");
	iRet = xuiWidgetSetMinSize(pC, (xui_vec2_t){0.0f, 36.0f});
	XUI_TEST_CHECK(iRet == XUI_OK, "set minimum footer size failed");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "rigid column layout failed");
	XUI_TEST_CHECK(xuiWidgetGetRect(pA).fH == 240.0f, "rigid content height was compressed");
	XUI_TEST_CHECK(xuiWidgetGetRect(pB).fY == 240.0f && xuiWidgetGetRect(pB).fH == 30.0f,
		"rigid input did not follow overflowing content");
	XUI_TEST_CHECK(xuiWidgetGetRect(pC).fY == 270.0f && xuiWidgetGetRect(pC).fH == 36.0f,
		"rigid footer did not preserve its requested size");
	iRet = xuiWidgetSetSizeMode(pA, XUI_SIZE_FILL, XUI_SIZE_FILL);
	XUI_TEST_CHECK(iRet == XUI_OK, "set remaining content mode failed");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "remaining column layout failed");
	XUI_TEST_CHECK(xuiWidgetGetRect(pA).fH == 24.0f, "fill content did not receive remaining height");
	XUI_TEST_CHECK(xuiWidgetGetRect(pB).fY == 24.0f && xuiWidgetGetRect(pC).fY == 54.0f,
		"fixed controls did not follow fill allocation");
	iRet = xuiSetViewportSize(pContext, 120.0f, 50.0f);
	XUI_TEST_CHECK(iRet == XUI_OK, "set negative remaining viewport failed");
	iRet = xuiLayout(pContext);
	XUI_TEST_CHECK(iRet == XUI_OK, "negative remaining column layout failed");
	XUI_TEST_CHECK(xuiWidgetGetRect(pA).fH == 0.0f, "fill content was not collapsed under rigid overflow");
	XUI_TEST_CHECK(xuiWidgetGetRect(pB).fY == 0.0f && xuiWidgetGetRect(pC).fY == 30.0f,
		"collapsed fill still reserved stack space");

	iRet = xuiWidgetArrange(pA, (xui_rect_t){0, 0, 10, 10});
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "root arrange accepted an attached widget");
	iRet = xuiWidgetArrangeChild(pRoot, pA, (xui_rect_t){0, 0, 10, 10});
	XUI_TEST_CHECK(iRet == XUI_OK, "manual integer arrange failed");
	XUI_TEST_CHECK(__xuiTestRectEquals(xuiWidgetGetRect(pA), 0, 0, 10, 10), "manual integer arrange rect failed");
	iRet = xuiWidgetSetMeasureContainment(pA, XUI_MEASURE_CONTAIN_BOTH);
	XUI_TEST_CHECK(iRet == XUI_OK && xuiWidgetGetMeasureContainment(pA) == XUI_MEASURE_CONTAIN_BOTH,
		"measure containment API failed");
	iRet = xuiWidgetSetMeasureContainment(pA, XUI_MEASURE_CONTAIN_BOTH | 4);
	XUI_TEST_CHECK(iRet == XUI_ERROR_INVALID_ARGUMENT, "invalid measure containment accepted");
	XUI_TEST_CHECK(__xuiTestAttachedArrange(), "attached arrange regression");
	XUI_TEST_CHECK(__xuiTestStableAuthoredRect(), "authored rectangle regression");
	XUI_TEST_CHECK(__xuiTestManualFill(), "manual fill regression");

cleanup:
	if ( pContext != NULL ) {
		xuiDestroy(pContext);
	}
	if ( iFailed ) {
		return 1;
	}
	printf("xui_layout_test passed\n");
	return 0;
}
