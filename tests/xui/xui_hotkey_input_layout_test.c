#include "xui_control_pixel_test.h"

static int validations, changes;

static int validate(xui_widget w, xui_hotkey_value_t old, xui_hotkey_value_t next,
	char* reason, size_t capacity, void* user)
{
	(void)reason; (void)capacity; (void)user;
	PIXEL_CHECK(old.iKey == xuiHotKeyInputGetValue(w).iKey && next.iKey == 0);
	++validations;
	return 1;
}

static void changed(xui_widget w, xui_hotkey_value_t value, void* user)
{
	(void)user;
	PIXEL_CHECK(!value.iKey && !xuiHotKeyInputGetValue(w).iKey && !xuiHotKeyInputIsCapturing(w));
	++changes;
}

static void click(xui_context ctx, int y)
{
	PIXEL_CHECK(xuiInputPointerDown(ctx, 404, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	PIXEL_CHECK(xuiInputPointerUp(ctx, 404, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(ctx) == XUI_OK);
}

int main(void)
{
	pixel_fixture_t f;
	if (!pixel_init(&f)) return 1;
	xui_widget w = NULL;
	xui_hotkey_input_desc_t desc = {.tValue={XUI_KEY_F25, XUI_MOD_CTRL|XUI_MOD_SHIFT|XUI_MOD_ALT|XUI_MOD_SUPER},
		.iDisplayMode=XUI_HOTKEY_INPUT_KEYCAPS};
	PIXEL_CHECK(xuiHotKeyInputCreate(f.context, &w, &desc) == XUI_OK);
	PIXEL_CHECK(xuiWidgetAddChild(f.root, w) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetRect(w, (xui_rect_t){10,8,410,46}) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetPadding(w, (xui_thickness_t){4,7,12,7}) == XUI_OK);
	PIXEL_CHECK(xuiLayout(f.context) == XUI_OK);
	PIXEL_CHECK(!strcmp(xuiHotKeyInputGetDisplayText(w), "Ctrl + Alt + Shift + Super + F25"));
	pixel_paint(&f, w, 0);
	PIXEL_CHECK(xuiTestSurfaceGetTextDrawCount(f.target) == 5);
	xuiTestRecorderResetTextCounters(&f.proxy);
	for (int i = 0; i < 8; ++i) {
		int width = i % 2 ? 410 : 100;
		PIXEL_CHECK(xuiWidgetSetRect(w, (xui_rect_t){10,8,width,46}) == XUI_OK && xuiLayout(f.context) == XUI_OK);
		int before = xuiTestSurfaceGetTextDrawCount(f.target);
		pixel_paint(&f, w, 0);
		PIXEL_CHECK(xuiTestSurfaceGetTextDrawCount(f.target) == before + (i % 2 ? 5 : 1));
		PIXEL_CHECK(!strcmp(xuiTestSurfaceGetLastText(f.target), "F25"));
		PIXEL_CHECK(xuiTestSurfaceGetLastTextRect(f.target).fW == 36);
	}
	PIXEL_CHECK(!xuiTestRecorderGetTextMeasureCount(&f.proxy));
	PIXEL_CHECK(xuiHotKeyInputSetValue(w, (xui_hotkey_value_t){XUI_KEY_BACKSPACE,XUI_MOD_SHIFT}) == XUI_OK);
	pixel_paint(&f, w, 0);
	PIXEL_CHECK(xuiTestSurfaceGetLastTextRect(f.target).fW == 84);
	PIXEL_CHECK(xuiHotKeyInputSetDisplayMode(w, XUI_HOTKEY_INPUT_TEXT) == XUI_OK);
	pixel_paint(&f, w, 0);
	PIXEL_CHECK(!strcmp(xuiTestSurfaceGetLastText(f.target), "Shift + Backspace"));
	PIXEL_CHECK(xuiHotKeyInputSetValidator(w, validate, NULL) == XUI_OK);
	PIXEL_CHECK(xuiHotKeyInputSetOnChanged(w, changed, NULL) == XUI_OK);
	click(f.context, 14);
	PIXEL_CHECK(!validations && !changes && xuiHotKeyInputIsCapturing(w));
	PIXEL_CHECK(xuiHotKeyInputCancelCapture(w) == XUI_OK);
	PIXEL_CHECK(xuiWidgetSetRect(w, (xui_rect_t){10,8,410,22}) == XUI_OK && xuiLayout(f.context) == XUI_OK);
	click(f.context, 18); /* Eight content pixels cannot display the clear button. */
	PIXEL_CHECK(!validations && !changes && xuiHotKeyInputGetValue(w).iKey == XUI_KEY_BACKSPACE);
	PIXEL_CHECK(xuiWidgetSetRect(w, (xui_rect_t){10,8,410,46}) == XUI_OK && xuiLayout(f.context) == XUI_OK);
	click(f.context, 31);
	PIXEL_CHECK(validations == 1 && changes == 1 && !xuiHotKeyInputGetValue(w).iKey);
	pixel_cleanup(&f);
	return pixel_result("xui_hotkey_input_layout_test");
}
