#include "xui_test_recorder.h"
#include "xui_control_pixel_test.h"

static const char message[] =
	"Message wraps through the dialog and leaves room for actions. "
	"Message wraps through the dialog and leaves room for actions.";
static const char action[] = "Apply selected changes";
static xui_draw_text_proc base_draw;
static xui_font drawn_message, drawn_action;
static int results, last_result;

static int track_draw(xui_test_hooks proxy, xui_draw_context draw, const xui_text_item_t* item,
	xui_rect_t rect, uint32_t color, uint32_t flags)
{
	if ( strncmp(item->sText, "Message", 7) == 0 ) drawn_message = item->pFont;
	if ( strcmp(item->sText, action) == 0 ) drawn_action = item->pFont;
	return base_draw(proxy, draw, item, rect, color, flags);
}

static int init(pixel_fixture_t* f)
{
	const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	memset(f, 0, sizeof(*f));
	xuiTestRecorderInit(&f->proxy);
	xui_test_hooks proxy = &f->proxy.hooks;
	base_draw = proxy->drawText;
	proxy->drawText = track_draw;
	return xuiTestCreate(proxy, &desc, &f->context) == XUI_OK &&
		xuiInputViewport(f->context, 640, 480) == XUI_OK &&
		proxy->fontLoadMemory(proxy, &f->font, "small", 5, 16, XUI_FONT_FORMAT_TTF) == XUI_OK &&
		xuiSetDefaultFont(f->context, f->font) == XUI_OK &&
		xuiTestSurfaceCreate(&f->proxy, &f->target, 640, 480, 0) == XUI_OK &&
		xuiWidgetCreate(f->context, &f->root) == XUI_OK &&
		xuiWidgetSetRect(f->root, (xui_rect_t){0, 0, 640, 480}) == XUI_OK &&
		xuiSetRootWidget(f->context, f->root) == XUI_OK;
}

static void on_result(xui_msgbox box, int value, void* user)
{
	PIXEL_CHECK(box == user && !xuiMsgBoxIsOpen(box) && xuiMsgBoxGetResult(box) == value);
	++results;
	last_result = value;
}

static int rect_equal(xui_rect_t a, xui_rect_t b)
{
	return a.fX == b.fX && a.fY == b.fY && a.fW == b.fW && a.fH == b.fH;
}

static void paint(pixel_fixture_t* f, xui_msgbox box, xui_font expected)
{
	drawn_message = drawn_action = NULL;
	PIXEL_CHECK(xuiRenderPrepare(f->context) == XUI_OK);
	pixel_paint(f, xuiMsgBoxGetContentWidget(box), 0);
	pixel_paint(f, xuiMsgBoxGetButtonWidget(box, 0), 0);
	PIXEL_CHECK(drawn_message == expected && drawn_action == expected);
}

int main(void)
{
	pixel_fixture_t f;
	xui_msgbox box = NULL, pinned = NULL, late = NULL, reused;
	xui_widget invoker = NULL, button, cancel;
	xui_font large = NULL;
	xui_msgbox_colors_t colors = {.iSize = sizeof(colors)};
	xui_theme_t theme = {.iSize = sizeof(theme)};
	xui_layout_stats_t stats = {.iSize = sizeof(stats)};
	const xui_msgbox_button_t buttons[] = {
		{action, 42, XUI_BUTTON_SEMANTIC_PRIMARY},
		{"Discard", XUI_MSGBOX_RESULT_CANCEL, XUI_BUTTON_SEMANTIC_DEFAULT}
	};
	xui_msgbox_desc_t desc = {.iSize = sizeof(desc), .sTitle = "Font audit", .sMessage = message,
		.iType = XUI_MSGBOX_ICON_NONE, .iButtons = XUI_MSGBOX_BUTTON_CUSTOM,
		.pCustomButtons = buttons, .iCustomButtonCount = 2};
	xui_rect_t small_window, small_message, small_button, new_window, new_message, new_button, world;
	int small_lines, new_lines, changes, measures, shapes, x, y;

	if ( !init(&f) ) {
		PIXEL_CHECK(0 && "message box font fixture");
		goto done;
	}
	PIXEL_CHECK(f.proxy.hooks.fontLoadMemory(&f.proxy.hooks, &large, "large", 5, 36,
		XUI_FONT_FORMAT_TTF) == XUI_OK && large);
	PIXEL_CHECK(xuiWidgetCreate(f.context, &invoker) == XUI_OK &&
		xuiWidgetAddChild(f.root, invoker) == XUI_OK && xuiWidgetSetFocusable(invoker, 1) == XUI_OK &&
		xuiSetFocusWidget(f.context, invoker) == XUI_OK);
	PIXEL_CHECK(xuiMsgBoxShow(f.context, &box, &desc) == XUI_OK && box);
	desc.pFont = f.font;
	PIXEL_CHECK(xuiMsgBoxCreate(f.context, &pinned, &desc) == XUI_OK && pinned);
	desc.pFont = NULL;
	if ( !large || !box || !pinned ) goto done;

	button = xuiMsgBoxGetButtonWidget(box, 0);
	cancel = xuiMsgBoxGetButtonWidget(box, 1);
	PIXEL_CHECK(button && cancel && xuiGetFocusWidget(f.context) == button);
	PIXEL_CHECK(xuiMsgBoxSetResult(box, on_result, box) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetEnabled(cancel, 0) == XUI_OK);
	paint(&f, box, f.font);
	small_window = xuiWidgetGetRect(xuiMsgBoxGetWindowWidget(box));
	small_message = xuiMsgBoxGetMessageRect(box);
	small_button = xuiMsgBoxGetButtonRect(box, 0);
	small_lines = xuiMsgBoxGetWrapLineCount(box);
	changes = xuiMsgBoxGetChangeCount(box);

	PIXEL_CHECK(xuiSetDefaultFont(f.context, large) == XUI_OK);
	/* Input must get the new layout even before an update or render. */
	world = xuiWidgetGetWorldRect(button);
	(void)xuiHitTest(f.context, world.fX, world.fY, XUI_WIDGET_HIT_DEFAULT);
	new_window = xuiWidgetGetRect(xuiMsgBoxGetWindowWidget(box));
	new_message = xuiMsgBoxGetMessageRect(box);
	new_button = xuiMsgBoxGetButtonRect(box, 0);
	new_lines = xuiMsgBoxGetWrapLineCount(box);
	PIXEL_CHECK(new_window.fH > small_window.fH && new_message.fH > small_message.fH);
	PIXEL_CHECK(new_button.fW > small_button.fW && new_lines > small_lines);
	PIXEL_CHECK(rect_equal(new_button, xuiWidgetGetRect(button)));
	PIXEL_CHECK(xuiGetLayoutStats(f.context, &stats) == XUI_OK && stats.bStabilized);
	PIXEL_CHECK(xuiMsgBoxIsOpen(box) && xuiGetFocusWidget(f.context) == button &&
		!xuiWidgetGetEnabled(cancel) && xuiMsgBoxGetChangeCount(box) == changes && results == 0);
	paint(&f, box, large);
	measures = xuiTestRecorderGetTextMeasureCount(&f.proxy);
	shapes = xuiTestRecorderGetTextShapeCount(&f.proxy);
	PIXEL_CHECK(xuiUpdate(f.context, 0.0f) == XUI_OK && xuiRenderPrepare(f.context) == XUI_OK &&
		xuiTestRecorderGetTextMeasureCount(&f.proxy) == measures &&
		xuiTestRecorderGetTextShapeCount(&f.proxy) == shapes);

	world = xuiWidgetGetWorldRect(button);
	x = world.fX + world.fW / 2;
	y = world.fY + world.fH / 2;
	PIXEL_CHECK(xuiHitTest(f.context, x, y, XUI_WIDGET_HIT_DEFAULT) == button);
	PIXEL_CHECK(xuiInputPointerMove(f.context, x, y, 0) == XUI_OK && xuiDispatchPendingEvents(f.context) == XUI_OK &&
		xuiInputPointerDown(f.context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(f.context) == XUI_OK &&
		xuiInputPointerUp(f.context, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK && xuiDispatchPendingEvents(f.context) == XUI_OK);
	PIXEL_CHECK(results == 1 && last_result == 42 && xuiMsgBoxGetResultCount(box) == 1 &&
		xuiGetFocusWidget(f.context) == invoker);

	PIXEL_CHECK(xuiMsgBoxShow(f.context, &pinned, NULL) == XUI_OK);
	paint(&f, pinned, f.font);
	PIXEL_CHECK(xuiMsgBoxGetWrapLineCount(pinned) == small_lines &&
		rect_equal(xuiMsgBoxGetButtonRect(pinned, 0), small_button));
	PIXEL_CHECK(xuiMsgBoxSetOpen(pinned, 0) == XUI_OK);

	PIXEL_CHECK(xuiGetTheme(f.context, &theme) == XUI_OK);
	theme.pFont = f.font;
	PIXEL_CHECK(xuiSetTheme(f.context, &theme) == XUI_OK);
	reused = box;
	desc.pFont = f.font;
	PIXEL_CHECK(xuiMsgBoxShow(f.context, &box, &desc) == XUI_ERROR_INVALID_STATE && !xuiMsgBoxIsOpen(box));
	if ( xuiMsgBoxIsOpen(box) ) (void)xuiMsgBoxSetOpen(box, 0);
	desc.pFont = NULL;
	PIXEL_CHECK(xuiMsgBoxShow(f.context, &box, &desc) == XUI_OK && box == reused &&
		xuiMsgBoxGetButtonWidget(box, 0) == button && !xuiWidgetGetEnabled(cancel));
	paint(&f, box, f.font);
	PIXEL_CHECK(xuiMsgBoxGetResult(box) == XUI_MSGBOX_RESULT_CLOSE &&
		xuiMsgBoxGetWrapLineCount(box) == small_lines && rect_equal(xuiWidgetGetRect(xuiMsgBoxGetWindowWidget(box)), small_window));
	/* A caller's explicit child override must survive unrelated dialog styling. */
	PIXEL_CHECK(xuiButtonSetFont(button, large) == XUI_OK && xuiMsgBoxGetColors(box, &colors) == XUI_OK);
	colors.iMessageColor ^= 0x01000000u;
	PIXEL_CHECK(xuiMsgBoxSetColors(box, &colors) == XUI_OK && xuiButtonGetFont(button) == large);
	PIXEL_CHECK(xuiButtonSetFont(button, NULL) == XUI_OK);
	world = small_window;
	world.fX = 20;
	world.fY = 30;
	PIXEL_CHECK(xuiWidgetSetRect(xuiMsgBoxGetWindowWidget(box), world) == XUI_OK && xuiLayout(f.context) == XUI_OK);
	theme.pFont = large;
	PIXEL_CHECK(xuiSetTheme(f.context, &theme) == XUI_OK && xuiRenderPrepare(f.context) == XUI_OK);
	PIXEL_CHECK(xuiMsgBoxGetWrapLineCount(box) == new_lines && xuiGetFocusWidget(f.context) == button);
	world = xuiWidgetGetRect(xuiMsgBoxGetWindowWidget(box));
	PIXEL_CHECK(world.fX == 20 && world.fY == 30);
	PIXEL_CHECK(xuiInputKeyDown(f.context, XUI_KEY_ESCAPE, 0) == XUI_OK && xuiDispatchPendingEvents(f.context) == XUI_OK);
	PIXEL_CHECK(!xuiMsgBoxIsOpen(box) && xuiGetFocusWidget(f.context) == invoker &&
		results == 2 && last_result == XUI_MSGBOX_RESULT_CANCEL && xuiMsgBoxGetResultCount(box) == 2);

	PIXEL_CHECK(xuiSetDefaultFont(f.context, NULL) == XUI_OK && xuiGetDefaultFont(f.context) == NULL);
	PIXEL_CHECK(xuiMsgBoxShow(f.context, &late, &desc) == XUI_OK && late);
	if ( late ) {
		paint(&f, late, NULL);
		PIXEL_CHECK(xuiMsgBoxGetWrapLineCount(late) == 1);
		world = xuiMsgBoxGetMessageRect(late);
		PIXEL_CHECK(xuiSetDefaultFont(f.context, large) == XUI_OK);
		paint(&f, late, large);
		PIXEL_CHECK(xuiMsgBoxGetWrapLineCount(late) > 1 && xuiMsgBoxGetMessageRect(late).fH > world.fH);
		PIXEL_CHECK(xuiSetDefaultFont(f.context, NULL) == XUI_OK);
		paint(&f, late, NULL);
		PIXEL_CHECK(xuiMsgBoxGetWrapLineCount(late) == 1);
	}
	printf("MsgBox geometry: lines=%d->%d, message h=%d->%d, button w=%d->%d\n",
		small_lines, new_lines, small_message.fH, new_message.fH, small_button.fW, new_button.fW);

done:
	if (late) xuiMsgBoxDestroy(late);
	if (pinned) xuiMsgBoxDestroy(pinned);
	if (box) xuiMsgBoxDestroy(box);
	pixel_cleanup(&f);
	if (large) f.proxy.hooks.fontDestroy(&f.proxy.hooks, large);
	return pixel_result("MsgBox default font");
}
