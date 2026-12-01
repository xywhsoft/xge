#include "xui.h"

#include <stdio.h>

#define CHECK(expr) do { if (!(expr)) { \
	printf("line %d: %s\n", __LINE__, #expr); goto cleanup; \
} } while (0)

typedef struct focus_probe_t {
	xui_widget pRange;
	int iFocusEvents;
} focus_probe_t;

static void on_accessibility(xui_context pContext, xui_widget pWidget,
	const xui_accessibility_event_t* pEvent, void* pUser)
{
	focus_probe_t* pProbe = pUser;
	(void)pContext;
	if (pWidget == pProbe->pRange && pEvent->iType == XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED)
		pProbe->iFocusEvents++;
}

static int key(xui_context pContext, uint32_t iModifiers)
{
	return xuiInputKeyDown(pContext, XUI_KEY_TAB, iModifiers) == XUI_OK &&
		xuiDispatchPendingEvents(pContext) == XUI_OK &&
		xuiInputKeyUp(pContext, XUI_KEY_TAB, iModifiers) == XUI_OK &&
		xuiUpdate(pContext, 0) == XUI_OK;
}

enum { CHECK_SLIDER_CLIP, CHECK_RANGE_CLIP, CHECK_THUMB_FOCUS, CHECK_NO_KEYBOARD_FOCUS };

static int run_case(int iCase)
{
	xui_context pContext = NULL;
	xui_widget pRoot = NULL, pClip = NULL, pSlider = NULL;
	focus_probe_t tProbe = {0};
	xui_rect_t tWorld, tKnob, tClip;
	xui_accessible_node_t tNode = {.iSize = sizeof(tNode)};
	int bPass = 0;
	const xui_range_slider_desc_t tRangeDesc = {
		.iSize = sizeof(tRangeDesc), .fMin = 0, .fMax = 100, .fStart = 50, .fEnd = 85
	};
	CHECK(xuiCreate(&pContext) == XUI_OK && xuiSetViewportSize(pContext, 240, 160) == XUI_OK &&
		xuiWidgetCreate(pContext, &pRoot) == XUI_OK && xuiSetRootWidget(pContext, pRoot) == XUI_OK &&
		xuiWidgetSetRect(pRoot, (xui_rect_t){0, 0, 240, 160}) == XUI_OK &&
		xuiWidgetCreate(pContext, &pClip) == XUI_OK && xuiWidgetAddChild(pRoot, pClip) == XUI_OK &&
		xuiWidgetSetRect(pClip, (xui_rect_t){30, 20, 195, 100}) == XUI_OK &&
		xuiWidgetSetOverflow(pClip, XUI_OVERFLOW_CLIP) == XUI_OK);
	CHECK((iCase == CHECK_SLIDER_CLIP ? xuiSliderCreate(pContext, &pSlider, NULL) :
		xuiRangeSliderCreate(pContext, &pSlider, &tRangeDesc)) == XUI_OK);
	CHECK(xuiWidgetAddChild(pClip, pSlider) == XUI_OK &&
		xuiWidgetSetRect(pSlider, (xui_rect_t){10, 10, 160, 26}) == XUI_OK &&
		xuiLayout(pContext) == XUI_OK);
	tWorld = xuiWidgetGetWorldRect(pSlider);

	if (iCase == CHECK_SLIDER_CLIP || iCase == CHECK_RANGE_CLIP) {
		tKnob = iCase == CHECK_RANGE_CLIP ? xuiRangeSliderGetStartKnobRect(pSlider) :
			(xui_rect_t){0, 0, 0, 0};
		const int iKeep = iCase == CHECK_RANGE_CLIP ? tKnob.fX + tKnob.fW / 2 : 80;
		CHECK(xuiWidgetSetRect(pClip, (xui_rect_t){30, 20, 10 + iKeep, 100}) == XUI_OK &&
			xuiLayout(pContext) == XUI_OK);
		tClip = xuiWidgetGetWorldRect(pClip);
		CHECK(xuiWidgetGetAccessibleNode(pSlider, 0, &tNode) == XUI_OK);
		printf("root bounds width=%d expected=%d\n", tNode.tBounds.fW, iKeep);
		CHECK(tNode.tBounds.fX == tWorld.fX && tNode.tBounds.fW == iKeep &&
			(tNode.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) == 0);
		if (iCase == CHECK_RANGE_CLIP) {
			CHECK(xuiWidgetGetAccessibleNode(pSlider, 1, &tNode) == XUI_OK &&
				tNode.tBounds.fX == tWorld.fX + tKnob.fX && tNode.tBounds.fW == tKnob.fW / 2 &&
				tNode.tBounds.fX + tNode.tBounds.fW == tClip.fX + tClip.fW);
			CHECK(xuiWidgetGetAccessibleNode(pSlider, 2, &tNode) == XUI_OK &&
				tNode.tBounds.fW == 0 && (tNode.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) && tNode.iId == 3);
			CHECK(xuiWidgetSetOverflow(pClip, XUI_OVERFLOW_VISIBLE) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
				xuiWidgetGetAccessibleNode(pSlider, 2, &tNode) == XUI_OK && tNode.iId == 3 && tNode.tBounds.fW > 0 &&
				(tNode.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN) == 0);
		}
		CHECK(xuiWidgetSetOverflow(pClip, XUI_OVERFLOW_CLIP) == XUI_OK &&
			xuiWidgetSetRect(pClip, (xui_rect_t){30, 20, 8, 100}) == XUI_OK && xuiLayout(pContext) == XUI_OK &&
			xuiWidgetGetAccessibleNode(pSlider, 0, &tNode) == XUI_OK && tNode.tBounds.fW == 0 &&
			(tNode.iState & XUI_ACCESSIBLE_STATE_OFFSCREEN));
	} else if (iCase == CHECK_THUMB_FOCUS) {
		tProbe.pRange = pSlider;
		CHECK(xuiSetAccessibilityEventCallback(pContext, on_accessibility, &tProbe) == XUI_OK &&
			xuiSetFocusWidget(pContext, pSlider) == XUI_OK && xuiUpdate(pContext, 0) == XUI_OK);
		tProbe.iFocusEvents = 0;
		CHECK(key(pContext, 0) && xuiGetFocusWidget(pContext) == pSlider &&
			xuiWidgetGetAccessibleNode(pSlider, 2, &tNode) == XUI_OK && (tNode.iState & XUI_ACCESSIBLE_STATE_FOCUSED));
		printf("Tab focus events=%d\n", tProbe.iFocusEvents);
		CHECK(tProbe.iFocusEvents == 1);
		CHECK(key(pContext, XUI_MOD_SHIFT) && xuiWidgetGetAccessibleNode(pSlider, 1, &tNode) == XUI_OK &&
			(tNode.iState & XUI_ACCESSIBLE_STATE_FOCUSED) && tProbe.iFocusEvents == 2);
		CHECK(xuiWidgetPerformAccessibleAction(pSlider, 2, XUI_ACCESSIBLE_ACTION_FOCUS, NULL) == XUI_OK &&
			xuiUpdate(pContext, 0) == XUI_OK && tProbe.iFocusEvents == 2);
	} else {
		CHECK(xuiWidgetSetFocusable(pSlider, 0) == XUI_OK);
		CHECK(xuiWidgetPerformAccessibleAction(pSlider, 3, XUI_ACCESSIBLE_ACTION_FOCUS, NULL) != XUI_OK);
		int iFocusable = 0;
		for (int i = 0; i < 3; ++i) {
			CHECK(xuiWidgetGetAccessibleNode(pSlider, i, &tNode) == XUI_OK);
			if (tNode.iState & XUI_ACCESSIBLE_STATE_FOCUSABLE) ++iFocusable;
		}
		printf("non-focusable range exposes %d keyboard targets; active thumb=%d\n", iFocusable,
			xuiRangeSliderGetActiveThumb(pSlider));
		CHECK(iFocusable == 0 && xuiRangeSliderGetActiveThumb(pSlider) == XUI_RANGE_SLIDER_THUMB_START &&
			(tNode.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS)) == 0 &&
			(tNode.iActions & XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_VALUE)) != 0);
		CHECK(xuiWidgetPerformAccessibleAction(pSlider, 3, XUI_ACCESSIBLE_ACTION_DECREMENT, NULL) == XUI_OK &&
			xuiRangeSliderGetEnd(pSlider) < 85 && xuiGetFocusWidget(pContext) != pSlider);
	}
	bPass = 1;
cleanup:
	if (pContext != NULL) xuiDestroy(pContext);
	return bPass;
}

int main(void)
{
	static const char* names[] = {"Slider clip", "RangeSlider clip", "thumb focus events", "keyboard-disabled thumbs"};
	int iPass = 0;
	for (int i = 0; i < 4; ++i) {
		int bPass = run_case(i);
		printf("%s: %s\n", bPass ? "PASS" : "FAIL", names[i]);
		iPass += bPass;
	}
	return iPass != 4;
}
