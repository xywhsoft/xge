#include "xui_style_basic_test.h"

static void indicator_layout(pixel_fixture_t* f, xui_widget w, int radio)
{
	xui_rect_t (*indicator)(xui_widget) = radio ? xuiRadioGetIndicatorRect : xuiCheckBoxGetIndicatorRect;
	xui_rect_t (*text)(xui_widget) = radio ? xuiRadioGetTextRect : xuiCheckBoxGetTextRect;
	xui_vec2_t size;
	/* Queries must work before the first paint and after a change without a redraw. */
	pixel_rect(indicator(w), 4, 11, 18, 18);
	pixel_rect(text(w), 30, 3, 206, 34);
	xui_style_property_t props[] = {basic_color("choice.indicator.size", 0),
		basic_color("choice.indicator.gap", 0), basic_color("text.flags", 0)};
	props[0].tValue.iType = props[1].tValue.iType = XUI_STYLE_VALUE_FLOAT;
	props[0].tValue.fFloat = 20;
	props[1].tValue.fFloat = 3;
	props[2].tValue.iType = XUI_STYLE_VALUE_INT;
	props[2].tValue.iInt = XUI_TEXT_RTL;
	PIXEL_CHECK(xuiWidgetSetInlineStyle(w, props, 3) == XUI_OK);
	pixel_rect(text(w), 4, 3, 209, 34);
	pixel_rect(indicator(w), 216, 10, 20, 20);
	basic_paint(f, w, XUI_WIDGET_STATE_FOCUS);
	pixel_rect(xuiTestSurfaceGetLastTextRect(f->target), 4, 3, 209, 34);
	PIXEL_CHECK(xuiWidgetSetRect(w, (xui_rect_t){10, 10, 22, 24}) == XUI_OK);
	pixel_rect(indicator(w), 4, 5, 14, 14);
	pixel_rect(text(w), 4, 3, 0, 18);
	xuiTestRecorderResetTextCounters(&f->proxy);
	PIXEL_CHECK(xuiWidgetMeasureContent(w, (xui_vec2_t){23, 24}, &size) == XUI_OK &&
		size.fX == 23 && size.fY == 24 && xuiTestRecorderGetTextMeasureCount(&f->proxy) == 0);
	PIXEL_CHECK(xuiWidgetMeasureContent(w, (xui_vec2_t){240, 24}, &size) == XUI_OK &&
		size.fX > 23 && size.fY == 24 && xuiTestRecorderGetTextMeasureCount(&f->proxy) > 0);
	/* Padding consumes the entire control. Even the focus outline has no anchor. */
	PIXEL_CHECK(xuiWidgetSetRect(w, (xui_rect_t){10, 10, 8, 6}) == XUI_OK);
	basic_paint(f, w, XUI_WIDGET_STATE_FOCUS | (radio ? XUI_RADIO_STATE_CHECKED : XUI_CHECKBOX_STATE_MIXED));
	PIXEL_CHECK(basic_count == 0);
	PIXEL_CHECK(xuiWidgetSetInlineStyle(w, NULL, 0) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetRect(w, (xui_rect_t){10, 10, 240, 40}) == XUI_OK);
	pixel_rect(text(w), 30, 3, 206, 34);
}

static void choice_cases(pixel_fixture_t* f, xui_widget w, int radio)
{
	const uint32_t checked = XUI_CHECKBOX_STATE_CHECKED;
	int fill = radio ? BASIC_CIRCLE : BASIC_FILL;
	int border = radio ? BASIC_RING : BASIC_STROKE;
	basic_case(f, w, "choice.background.color", 0, fill);
	basic_case(f, w, "choice.background.hover_color", XUI_WIDGET_STATE_HOVER, fill);
	basic_case(f, w, "choice.background.active_color", XUI_WIDGET_STATE_ACTIVE, fill);
	basic_case(f, w, "choice.background.disabled_color", XUI_WIDGET_STATE_DISABLED, fill);
	basic_case(f, w, "choice.border.color", 0, border);
	basic_case(f, w, "choice.border.hover_color", XUI_WIDGET_STATE_HOVER, border);
	basic_case(f, w, "choice.border.disabled_color", XUI_WIDGET_STATE_DISABLED, border);
	basic_case(f, w, "choice.accent.color", checked, fill);
	basic_case(f, w, "choice.accent.hover_color", checked | XUI_WIDGET_STATE_HOVER, fill);
	basic_case(f, w, "choice.accent.active_color", checked | XUI_WIDGET_STATE_ACTIVE, fill);
	basic_case(f, w, "choice.focus.color", XUI_WIDGET_STATE_FOCUS, border);
	basic_case(f, w, "choice.focus.color", XUI_WIDGET_STATE_FOCUS | XUI_WIDGET_STATE_HOVER, border);
	basic_case(f, w, "choice.focus.color", XUI_WIDGET_STATE_FOCUS | XUI_WIDGET_STATE_ACTIVE | checked, border);
	basic_case(f, w, radio ? "radio.dot.color" : "checkbox.check.color", checked, radio ? BASIC_CIRCLE : BASIC_LINE);
	basic_case(f, w, radio ? "radio.dot.disabled_color" : "checkbox.check.disabled_color", checked | XUI_WIDGET_STATE_DISABLED, radio ? BASIC_CIRCLE : BASIC_LINE);
	basic_case(f, w, "choice.text.color", 0, BASIC_TEXT);
	basic_case(f, w, "choice.text.disabled_color", XUI_WIDGET_STATE_DISABLED, BASIC_TEXT);
	basic_case(f, w, "text.color", 0, BASIC_TEXT);
	basic_case(f, w, "text.disabled_color", XUI_WIDGET_STATE_DISABLED, BASIC_TEXT);
	basic_cached_case(f, w, "choice.background.color", fill);
}

static xui_style_property_t choice_float(const char* key, float value)
{
	xui_style_property_t p = {0};
	p.iSize = sizeof(p);
	p.sName = key;
	p.tValue.iSize = sizeof(p.tValue);
	p.tValue.iType = XUI_STYLE_VALUE_FLOAT;
	p.tValue.fFloat = value;
	return p;
}

static void radio_state_cases(pixel_fixture_t* f, xui_widget radio)
{
	const uint32_t normal = 0x182736ffu;
	const uint32_t disabled = 0x394857ffu;
	const uint32_t dot = 0x5a6978ffu;
	xui_style_property_t p[2];

	p[0] = basic_color("choice.background.color", normal);
	p[1] = basic_color("choice.background.disabled_color", disabled);
	PIXEL_CHECK(xuiWidgetSetInlineStyle(radio, p, 2) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetEnabled(radio, 0) == XUI_OK);
	basic_paint(f, radio, 0);
	PIXEL_CHECK(basic_seen(BASIC_CIRCLE, normal) > 0);
	PIXEL_CHECK(basic_seen(BASIC_CIRCLE, disabled) == 0);
	basic_paint(f, radio, XUI_WIDGET_STATE_DISABLED);
	PIXEL_CHECK(basic_seen(BASIC_CIRCLE, disabled) > 0);
	PIXEL_CHECK(xuiWidgetSetEnabled(radio, 1) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetInlineStyle(radio, NULL, 0) == XUI_OK);

	p[0] = basic_color("radio.dot.color", dot);
	p[1] = choice_float("radio.dot.scale", 0.0f);
	PIXEL_CHECK(xuiWidgetSetInlineStyle(radio, p, 2) == XUI_OK);
	basic_paint(f, radio, XUI_RADIO_STATE_CHECKED);
	PIXEL_CHECK(basic_seen(BASIC_CIRCLE, dot) == 0);
	PIXEL_CHECK(xuiWidgetSetInlineStyle(radio, NULL, 0) == XUI_OK);
}

static void toggle_layout(pixel_fixture_t* f, xui_widget w)
{
	xui_style_property_t p = choice_float("toggle.track.width", 100);
	p.iDirtyFlags = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	pixel_rect(xuiToggleGetTrackRect(w), 4, 9, 38, 22);
	pixel_rect(xuiToggleGetThumbRect(w), 8, 13, 14, 14);
	pixel_rect(xuiToggleGetTextRect(w), 50, 3, 186, 34);
	PIXEL_CHECK(xuiToggleSetInnerText(w, "Offline", "On") == XUI_OK);
	xuiTestRecorderResetTextCounters(&f->proxy);
	pixel_rect(xuiToggleGetInnerTextRect(w), 24, 9, 58, 22);
	for (int i = 0; i < xuiWidgetGetCacheStateCount(w); ++i)
		basic_paint(f, w, xuiWidgetGetCacheStateId(w, i));
	/* Painting the opposite value must not move the public thumb. */
	pixel_rect(xuiToggleGetThumbRect(w), 8, 13, 14, 14);
	PIXEL_CHECK(xuiToggleSetChecked(w, 1) == XUI_OK);
	pixel_rect(xuiToggleGetThumbRect(w), 70, 13, 14, 14);
	pixel_rect(xuiToggleGetInnerTextRect(w), 10, 9, 58, 22);
	PIXEL_CHECK(xuiTestRecorderGetTextMeasureCount(&f->proxy) == 2);
	PIXEL_CHECK(xuiToggleSetTextFlags(w, XUI_TEXT_RTL) == XUI_OK && xuiWidgetSetInlineStyle(w, &p, 1) == XUI_OK);
	pixel_rect(xuiToggleGetTrackRect(w), 136, 9, 100, 22);
	pixel_rect(xuiToggleGetThumbRect(w), 140, 13, 14, 14);
	pixel_rect(xuiToggleGetTextRect(w), 4, 3, 124, 34);
	p.tValue.fFloat = 120;
	PIXEL_CHECK(xuiWidgetSetInlineStyle(w, &p, 1) == XUI_OK);
	pixel_rect(xuiToggleGetTrackRect(w), 116, 9, 120, 22);
	PIXEL_CHECK(xuiWidgetSetRect(w, (xui_rect_t){10, 10, 48, 20}) == XUI_OK);
	pixel_rect(xuiToggleGetTrackRect(w), 4, 3, 40, 14);
	pixel_rect(xuiToggleGetThumbRect(w), 6, 5, 10, 10);
	PIXEL_CHECK(xuiToggleUseBuiltinAtlas(w, 1) == XUI_OK);
	pixel_rect(xuiToggleGetInnerTextRect(w), 0, 0, 0, 0);
	PIXEL_CHECK(xuiToggleUseBuiltinAtlas(w, 0) == XUI_OK && xuiWidgetSetInlineStyle(w, NULL, 0) == XUI_OK);
	PIXEL_CHECK(xuiToggleSetChecked(w, 0) == XUI_OK && xuiToggleSetInnerText(w, NULL, NULL) == XUI_OK);
	PIXEL_CHECK(xuiToggleSetTextFlags(w, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE) == XUI_OK &&
		xuiWidgetSetRect(w, (xui_rect_t){10, 10, 240, 40}) == XUI_OK);
}

static void toggle_state_cases(pixel_fixture_t* f, xui_widget toggle)
{
	const uint32_t normal = 0x183756ffu;
	const uint32_t disabled = 0x395877ffu;
	xui_style_property_t p[2];

	p[0] = basic_color("toggle.track.color", normal);
	p[1] = basic_color("toggle.track.disabled_color", disabled);
	PIXEL_CHECK(xuiWidgetSetInlineStyle(toggle, p, 2) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetEnabled(toggle, 0) == XUI_OK);
	basic_paint(f, toggle, 0);
	PIXEL_CHECK(basic_seen(BASIC_FILL, normal) > 0);
	PIXEL_CHECK(basic_seen(BASIC_FILL, disabled) == 0);
	basic_paint(f, toggle, XUI_WIDGET_STATE_DISABLED);
	PIXEL_CHECK(basic_seen(BASIC_FILL, disabled) > 0);
	PIXEL_CHECK(xuiWidgetSetEnabled(toggle, 1) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetInlineStyle(toggle, NULL, 0) == XUI_OK);
}

int main(void)
{
	pixel_fixture_t f;
	xui_widget checkbox = NULL, radio = NULL, toggle = NULL;
	xui_checkbox_desc_t cd = {0}; xui_radio_desc_t rd = {0}; xui_toggle_desc_t td = {0};
	const char* keys[] = {"toggle.track.color", "toggle.track.hover_color", "toggle.track.active_color",
		"toggle.track.border_color", "toggle.thumb.color", "toggle.thumb.border_color", "toggle.track.disabled_color",
		"toggle.track.disabled_border_color", "toggle.thumb.disabled_color", "toggle.thumb.disabled_border_color"};
	const uint32_t states[] = {0, XUI_WIDGET_STATE_HOVER, XUI_WIDGET_STATE_ACTIVE, 0, 0, 0,
		XUI_WIDGET_STATE_DISABLED, XUI_WIDGET_STATE_DISABLED, XUI_WIDGET_STATE_DISABLED, XUI_WIDGET_STATE_DISABLED};
	const int kinds[] = {BASIC_FILL, BASIC_FILL, BASIC_FILL, BASIC_STROKE, BASIC_FILL, BASIC_STROKE,
		BASIC_FILL, BASIC_STROKE, BASIC_FILL, BASIC_STROKE};
	size_t i;
	if (!basic_init(&f)) return 1;
	cd.iSize = sizeof(cd); cd.sText = "Check"; cd.iTextColor = 0x115533ffu;
	rd.iSize = sizeof(rd); rd.sText = "Radio"; rd.iTextColor = 0x335511ffu;
	td.iSize = sizeof(td); td.sText = "Toggle"; td.iTextColor = 0x553311ffu;
	PIXEL_CHECK(xuiCheckBoxCreate(f.context, &checkbox, &cd) == XUI_OK);
	PIXEL_CHECK(xuiRadioCreate(f.context, &radio, &rd) == XUI_OK);
	PIXEL_CHECK(xuiToggleCreate(f.context, &toggle, &td) == XUI_OK);
	basic_attach(&f, checkbox); basic_attach(&f, radio); basic_attach(&f, toggle);
	indicator_layout(&f, checkbox, 0); indicator_layout(&f, radio, 1);
	choice_cases(&f, checkbox, 0); choice_cases(&f, radio, 1);
	radio_state_cases(&f, radio);
	toggle_layout(&f, toggle);
	toggle_state_cases(&f, toggle);
	for (i = 0; i < sizeof(keys) / sizeof(*keys); ++i) basic_case(&f, toggle, keys[i], states[i], kinds[i]);
	basic_case(&f, toggle, "choice.focus.color", XUI_WIDGET_STATE_FOCUS, BASIC_STROKE);
	basic_case(&f, toggle, "choice.focus.color", XUI_WIDGET_STATE_FOCUS | XUI_WIDGET_STATE_HOVER, BASIC_STROKE);
	basic_case(&f, toggle, "choice.focus.color", XUI_WIDGET_STATE_FOCUS | XUI_WIDGET_STATE_ACTIVE | XUI_TOGGLE_STATE_CHECKED, BASIC_STROKE);
	basic_case(&f, toggle, "choice.accent.color", XUI_TOGGLE_STATE_CHECKED, BASIC_FILL);
	basic_case(&f, toggle, "choice.accent.hover_color", XUI_TOGGLE_STATE_CHECKED | XUI_WIDGET_STATE_HOVER, BASIC_FILL);
	basic_case(&f, toggle, "choice.accent.active_color", XUI_TOGGLE_STATE_CHECKED | XUI_WIDGET_STATE_ACTIVE, BASIC_FILL);
	basic_case(&f, toggle, "choice.text.color", 0, BASIC_TEXT);
	basic_case(&f, toggle, "text.disabled_color", XUI_WIDGET_STATE_DISABLED, BASIC_TEXT);
	PIXEL_CHECK(xuiToggleSetInnerText(toggle, "Off", "On") == XUI_OK);
	PIXEL_CHECK(xuiToggleSetTrackSize(toggle, 90, 24) == XUI_OK);
	basic_case(&f, toggle, "toggle.inner_text.unchecked_color", 0, BASIC_TEXT);
	basic_case(&f, toggle, "toggle.inner_text.checked_color", XUI_TOGGLE_STATE_CHECKED, BASIC_TEXT);
	basic_case(&f, toggle, "choice.text.disabled_color", XUI_WIDGET_STATE_DISABLED, BASIC_TEXT);
	basic_cached_case(&f, toggle, "toggle.track.color", BASIC_FILL);
	pixel_cleanup(&f);
	return pixel_result("xui_style_basic_choices_test");
}
