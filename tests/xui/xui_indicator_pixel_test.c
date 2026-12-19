#include "xui_control_pixel_test.h"

static void count_cancel(xui_widget widget, void* user)
{
	(void)widget;
	++*(int*)user;
}

static void keyboard_cases(pixel_fixture_t* f, xui_widget widget,
	int (*get_checked)(xui_widget), uint32_t (*get_state)(xui_widget))
{
	uint32_t result = 0;
	int cancels = 0;

	PIXEL_CHECK(xuiWidgetSetCancelAction(f->root, count_cancel, &cancels) == XUI_OK);
	PIXEL_CHECK(xuiSetFocusWidget(f->context, widget) == XUI_OK);
	PIXEL_CHECK(xuiInputKeyDown(f->context, XUI_KEY_SPACE, 0) == XUI_OK);
	PIXEL_CHECK((get_state(widget) & XUI_WIDGET_STATE_ACTIVE) != 0);
	PIXEL_CHECK(xuiInputKeyDown(f->context, XUI_KEY_SPACE, 0) == XUI_OK);
	PIXEL_CHECK(!get_checked(widget));
	PIXEL_CHECK(xuiInputKeyDownEx(f->context, XUI_KEY_ESCAPE, 0, &result) == XUI_OK);
	PIXEL_CHECK((result & XUI_INPUT_RESULT_CONSUMED) != 0 && cancels == 1);
	PIXEL_CHECK((get_state(widget) & XUI_WIDGET_STATE_ACTIVE) == 0);
	/* A repeat from the same held key must not rearm the canceled press. */
	PIXEL_CHECK(xuiInputKeyDown(f->context, XUI_KEY_SPACE, 0) == XUI_OK);
	PIXEL_CHECK((get_state(widget) & XUI_WIDGET_STATE_ACTIVE) == 0);
	PIXEL_CHECK(xuiInputKeyUp(f->context, XUI_KEY_SPACE, 0) == XUI_OK);
	PIXEL_CHECK(!get_checked(widget));
	PIXEL_CHECK(xuiInputKeyDown(f->context, XUI_KEY_SPACE, 0) == XUI_OK);
	PIXEL_CHECK(xuiInputKeyDown(f->context, XUI_KEY_SPACE, 0) == XUI_OK);
	PIXEL_CHECK(!get_checked(widget));
	PIXEL_CHECK(xuiInputKeyUp(f->context, XUI_KEY_SPACE, 0) == XUI_OK);
	PIXEL_CHECK(get_checked(widget));
	PIXEL_CHECK(xuiSetFocusWidget(f->context, NULL) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetCancelAction(f->root, NULL, NULL) == XUI_OK);
}

static void toggle_layout_cases(pixel_fixture_t* f, xui_widget toggle)
{
	xui_surface surface = NULL;
	xui_vec2_t constraint = {500, 100}, with_text, without_text;
	xui_rect_t src = {0, 0, 8, 8};

	/* Manual layout fixes the child's size, so use a measuring parent here. */
	PIXEL_CHECK(xuiWidgetSetLayoutType(f->root, XUI_LAYOUT_COLUMN) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetSizeMode(toggle, XUI_SIZE_CONTENT, XUI_SIZE_CONTENT) == XUI_OK);
	PIXEL_CHECK(xuiToggleSetInnerText(toggle, "Long inner label", "On") == XUI_OK);
	PIXEL_CHECK(xuiWidgetMeasure(toggle, constraint, &with_text) == XUI_OK);
	PIXEL_CHECK(xuiToggleUseBuiltinAtlas(toggle, 1) == XUI_OK);
	PIXEL_CHECK(xuiWidgetMeasure(toggle, constraint, &without_text) == XUI_OK);
	PIXEL_CHECK(without_text.fX < with_text.fX);
	PIXEL_CHECK(xuiToggleUseBuiltinAtlas(toggle, 0) == XUI_OK);
	PIXEL_CHECK(xuiWidgetMeasure(toggle, constraint, &without_text) == XUI_OK);
	PIXEL_CHECK(without_text.fX == with_text.fX);

	PIXEL_CHECK(xuiTestSurfaceCreate(&f->proxy, &surface, 8, 8, 0) == XUI_OK);
	if (surface) {
		PIXEL_CHECK(xuiToggleSetIndicatorSurface(toggle, surface, src, NULL, src) == XUI_OK);
		PIXEL_CHECK(xuiWidgetMeasure(toggle, constraint, &without_text) == XUI_OK);
		PIXEL_CHECK(without_text.fX < with_text.fX);
		PIXEL_CHECK(xuiToggleSetIndicatorSurface(toggle, NULL, src, NULL, src) == XUI_OK);
		PIXEL_CHECK(xuiWidgetMeasure(toggle, constraint, &without_text) == XUI_OK);
		PIXEL_CHECK(without_text.fX == with_text.fX);
		f->proxy.hooks.surfaceDestroy(&f->proxy.hooks, surface);
	}

	PIXEL_CHECK(xuiWidgetSetLayoutType(f->root, XUI_LAYOUT_MANUAL) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetRect(toggle, (xui_rect_t){0, 0, 32, 25}) == XUI_OK);
	xuiTestRecorderResetTextCounters(&f->proxy);
	pixel_paint(f, toggle, 0);
	PIXEL_CHECK(xuiTestRecorderGetTextMeasureCount(&f->proxy) == 0);
	pixel_rect(xuiToggleGetTrackRect(toggle), 0, 1.25f, 32, 22.5f);
	PIXEL_CHECK(xuiWidgetSetRect(toggle, (xui_rect_t){0, 0, 300, 25}) == XUI_OK);
	xuiTestRecorderResetTextCounters(&f->proxy);
	pixel_paint(f, toggle, 0);
	PIXEL_CHECK(xuiTestRecorderGetTextMeasureCount(&f->proxy) == 2);
	PIXEL_CHECK(xuiToggleGetTrackRect(toggle).fW > 64);
}

static void dpi_cases(pixel_fixture_t* f, xui_widget checkbox, xui_widget radio, xui_widget toggle)
{
	const float dpis[] = {1.0f, 1.25f, 1.5f, 2.0f, 1.0f};
	xui_rect_i_t damage = {0, 0, 640, 480};
	xui_surface target = NULL;
	size_t i;

	PIXEL_CHECK(xuiTestSurfaceCreate(&f->proxy, &target, 640, 480, XUI_SURFACE_USAGE_TARGET) == XUI_OK);
	if (!target) return;
	PIXEL_CHECK(xuiCheckBoxSetIndicatorSize(checkbox, 17.5f) == XUI_OK);
	PIXEL_CHECK(xuiRadioSetIndicatorSize(radio, 17.5f) == XUI_OK);
	PIXEL_CHECK(xuiToggleSetChecked(toggle, 1) == XUI_OK);
	PIXEL_CHECK(xuiToggleSetInnerText(toggle, "0", "1") == XUI_OK);
	PIXEL_CHECK(xuiCheckBoxSetTextFlags(checkbox, XUI_TEXT_RTL) == XUI_OK);
	PIXEL_CHECK(xuiRadioSetTextFlags(radio, XUI_TEXT_RTL) == XUI_OK);
	PIXEL_CHECK(xuiToggleSetTextFlags(toggle, XUI_TEXT_RTL) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetRect(toggle, (xui_rect_t){0, 80, 120, 34}) == XUI_OK);
	for (i = 0; i < sizeof(dpis) / sizeof(dpis[0]); ++i) {
		PIXEL_CHECK(xuiInputDpi(f->context, dpis[i]) == XUI_OK);
		PIXEL_CHECK(xuiGetVirtualDpi(f->context) == dpis[i]);
		PIXEL_CHECK(xuiRender(f->context, target, &damage, 1) == XUI_OK);
		pixel_rect(xuiCheckBoxGetIndicatorRect(checkbox), 102.5f, 8.25f, 17.5f, 17.5f);
		pixel_rect(xuiCheckBoxGetTextRect(checkbox), 0, 0, 102, 34);
		pixel_rect(xuiRadioGetIndicatorRect(radio), 102.5f, 8.25f, 17.5f, 17.5f);
		pixel_rect(xuiRadioGetTextRect(radio), 0, 0, 102, 34);
		pixel_rect(xuiToggleGetTrackRect(toggle), 55.5f, 5.75f, 64.5f, 22.5f);
		pixel_rect(xuiToggleGetThumbRect(toggle), 60, 10.25f, 13.5f, 13.5f);
		pixel_rect(xuiToggleGetInnerTextRect(toggle), 75, 5.75f, 42.5f, 22.5f);
		pixel_rect(xuiToggleGetTextRect(toggle), 0, 0, 55, 34);
	}
	f->proxy.hooks.surfaceDestroy(&f->proxy.hooks, target);
}

static void cache_error(xui_context context, const xui_error_info_t* error, void* user)
{
	xui_widget* failed = user;
	PIXEL_CHECK(error->iCode == XUI_ERROR_OUT_OF_MEMORY);
	PIXEL_CHECK(error->iStage == XUI_ERROR_STAGE_CACHE && error->bRecoverable);
	*failed = error->pWidget;
}

static void cache_failure_case(pixel_fixture_t* f, xui_widget widget)
{
	xui_rect_t bounds = xuiWidgetGetRect(widget);
	uint32_t state = xuiWidgetGetStateId(widget);
	xui_widget failed = NULL;
	xui_surface cache;
	bounds.fW += 5;
	PIXEL_CHECK(xuiWidgetSetRect(widget, bounds) == XUI_OK);
	PIXEL_CHECK(xuiSetErrorCallback(f->context, cache_error, &failed) == XUI_OK);
	xuiTestRecorderFailNextSurfaceCreate(&f->proxy, XUI_ERROR_OUT_OF_MEMORY);
	PIXEL_CHECK(xuiRenderPrepare(f->context) == XUI_OK);
	PIXEL_CHECK(failed == widget);
	PIXEL_CHECK(xuiWidgetGetStateId(widget) == state);
	failed = NULL;
	PIXEL_CHECK(xuiRenderPrepare(f->context) == XUI_OK);
	PIXEL_CHECK(failed == NULL);
	PIXEL_CHECK(xuiSetErrorCallback(f->context, NULL, NULL) == XUI_OK);
	cache = xuiWidgetGetCacheSurface(widget, state);
	PIXEL_CHECK(cache != NULL && xuiTestSurfaceGetDrawCount(cache) > 0);
}

int main(void)
{
	pixel_fixture_t f;
	xui_widget checkbox = NULL, radio = NULL, toggle = NULL;
	xui_checkbox_desc_t cd = {0};
	xui_radio_desc_t rd = {0};
	xui_toggle_desc_t td = {0};
	const int widths[] = {0, 1, 2, 63, 64, 101};
	const int heights[] = {0, 1, 2, 17, 18, 19, 33, 34};
	const float sizes[] = {0.5f, 1.5f, 17.0f, 17.5f, 18.5f};
	size_t wi, hi, si;
	int checked;
	if (!pixel_init(&f)) return 1;
	cd.iSize = sizeof(cd); cd.sText = "Label";
	rd.iSize = sizeof(rd); rd.sText = "Label";
	td.iSize = sizeof(td); td.sText = "Label";
	PIXEL_CHECK(xuiCheckBoxCreate(f.context, &checkbox, &cd) == XUI_OK);
	PIXEL_CHECK(xuiRadioCreate(f.context, &radio, &rd) == XUI_OK);
	PIXEL_CHECK(xuiToggleCreate(f.context, &toggle, &td) == XUI_OK);
	if (!checkbox || !radio || !toggle) { pixel_cleanup(&f); return 1; }
	PIXEL_CHECK(xuiWidgetAddChild(f.root, checkbox) == XUI_OK);
	PIXEL_CHECK(xuiWidgetAddChild(f.root, radio) == XUI_OK);
	PIXEL_CHECK(xuiWidgetAddChild(f.root, toggle) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetPadding(checkbox, (xui_thickness_t){0}) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetPadding(radio, (xui_thickness_t){0}) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetPadding(toggle, (xui_thickness_t){0}) == XUI_OK);
	PIXEL_CHECK(xuiCheckBoxSetGap(checkbox, 0.5f) == XUI_OK);
	PIXEL_CHECK(xuiRadioSetGap(radio, 0.5f) == XUI_OK);
	PIXEL_CHECK(xuiToggleSetGap(toggle, 0.5f) == XUI_OK);
	PIXEL_CHECK(xuiToggleSetTrackSize(toggle, 64.5f, 22.5f) == XUI_OK);
	PIXEL_CHECK(xuiToggleSetThumbSize(toggle, 13.5f) == XUI_OK);
	PIXEL_CHECK(xuiToggleSetInnerText(toggle, "0", "1") == XUI_OK);
	PIXEL_CHECK(xuiToggleSetInnerTextMetrics(toggle, 2.5f, 1.5f) == XUI_OK);
	for (wi = 0; wi < sizeof(widths) / sizeof(widths[0]); wi++) {
		for (hi = 0; hi < sizeof(heights) / sizeof(heights[0]); hi++) {
			float w = (float)widths[wi], h = (float)heights[hi];
			xui_rect_t rect = {-3, -5, widths[wi], heights[hi]};
			PIXEL_CHECK(xuiWidgetSetRect(checkbox, rect) == XUI_OK);
			PIXEL_CHECK(xuiWidgetSetRect(radio, rect) == XUI_OK);
			PIXEL_CHECK(xuiWidgetSetRect(toggle, rect) == XUI_OK);
			for (si = 0; si < sizeof(sizes) / sizeof(sizes[0]); si++) {
				float size = fminf(w, fminf(h, fmaxf(1.0f, sizes[si])));
				float available = w - size;
				float gap = fminf(0.5f, available);
				PIXEL_CHECK(xuiCheckBoxSetIndicatorSize(checkbox, sizes[si]) == XUI_OK);
				PIXEL_CHECK(xuiRadioSetIndicatorSize(radio, sizes[si]) == XUI_OK);
				pixel_paint(&f, checkbox, 0);
				pixel_paint(&f, radio, 0);
				pixel_rect(xuiCheckBoxGetIndicatorRect(checkbox), 0, (h - size) * 0.5f, size, size);
				pixel_rect(xuiRadioGetIndicatorRect(radio), 0, (h - size) * 0.5f, size, size);
				pixel_rect(xuiCheckBoxGetTextRect(checkbox), size + gap, 0, available - gap, h);
				pixel_rect(xuiRadioGetTextRect(radio), size + gap, 0, available - gap, h);
			}
			for (checked = 0; checked <= 1; checked++) {
				float tw = fminf(64.5f, w), th = fminf(22.5f, h);
				float maxThumb = fminf(tw, th);
				float limitedThumb = fmaxf(1, th - 4);
				float thumb;
				float maxInset;
				float inset;
				float ty = (h - th) * 0.5f;
				float tx;
				float innerStart;
				float innerEnd;
				float innerAvailable;
				float innerPadding;
				float innerGap;
				float ix;
				float iw;
				float available;
				float gap;
				if (maxThumb > limitedThumb) maxThumb = limitedThumb;
				if (maxThumb < 0) maxThumb = 0;
				thumb = fminf(13.5f, maxThumb);
				inset = fmaxf(1, (th - thumb) * 0.5f);
				maxInset = fmaxf(0, (tw - thumb) * 0.5f);
				if (inset > maxInset) inset = maxInset;
				tx = checked ? tw - inset - thumb : inset;
				innerStart = checked ? 0 : tx + thumb;
				innerEnd = checked ? tx : tw;
				innerAvailable = fmaxf(0, innerEnd - innerStart);
				innerPadding = fminf(2.5f, innerAvailable);
				innerAvailable -= innerPadding;
				innerGap = fminf(1.5f, innerAvailable);
				ix = checked ? innerStart + innerPadding : innerStart + innerGap;
				iw = checked ? innerEnd - innerGap - ix : innerEnd - innerPadding - ix;
				available = w - tw;
				gap = fminf(0.5f, available);
				PIXEL_CHECK(xuiToggleSetChecked(toggle, checked) == XUI_OK);
				pixel_paint(&f, toggle, checked ? XUI_TOGGLE_STATE_CHECKED : 0);
				pixel_rect(xuiToggleGetTrackRect(toggle), 0, ty, tw, th);
				pixel_rect(xuiToggleGetThumbRect(toggle), tx, ty + (th - thumb) * 0.5f, thumb, thumb);
				pixel_rect(xuiToggleGetInnerTextRect(toggle), ix, ty, iw, th);
				pixel_rect(xuiToggleGetTextRect(toggle), tw + gap, 0, available - gap, h);
			}
		}
	}
	PIXEL_CHECK(xuiToggleSetChecked(toggle, 0) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetRect(checkbox, (xui_rect_t){0, 0, 120, 34}) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetRect(radio, (xui_rect_t){0, 40, 120, 34}) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetRect(toggle, (xui_rect_t){0, 80, 120, 34}) == XUI_OK);
	PIXEL_CHECK(xuiLayout(f.context) == XUI_OK);
	keyboard_cases(&f, checkbox, xuiCheckBoxGetChecked, xuiCheckBoxGetState);
	keyboard_cases(&f, radio, xuiRadioGetChecked, xuiRadioGetState);
	keyboard_cases(&f, toggle, xuiToggleGetChecked, xuiToggleGetState);
	PIXEL_CHECK(xuiToggleSetChecked(toggle, 0) == XUI_OK);
	toggle_layout_cases(&f, toggle);
	dpi_cases(&f, checkbox, radio, toggle);
	cache_failure_case(&f, checkbox);
	cache_failure_case(&f, radio);
	cache_failure_case(&f, toggle);
	pixel_cleanup(&f);
	return pixel_result("xui_indicator_pixel_test");
}
