#include "xui.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>

static int checks;

#define CHECK(expr) do { \
	++checks; \
	if (!(expr)) { fprintf(stderr, "line %d: %s\n", __LINE__, #expr); goto cleanup; } \
} while (0)

static int run_picker(int color, int held)
{
	xui_context context = NULL;
	xui_widget root = NULL, picker = NULL, panel = NULL;
	xui_test_proxy_state_t proxy;
	const xui_context_desc_t options = {.iSize = sizeof(options), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	int passed = 0;

	xuiTestProxyInit(&proxy);
	CHECK(xuiCreateEx(&options, &context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK);
	CHECK(xuiSetViewportSize(context, 640, 480) == XUI_OK);
	CHECK(xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK);
	CHECK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL) == XUI_OK);
	CHECK((color ? xuiColorPickerCreate(context, &picker, NULL) : xuiDatePickerCreate(context, &picker, NULL)) == XUI_OK);
	panel = color ? xuiColorPickerGetPanelWidget(picker) : xuiDatePickerGetPanelWidget(picker);
	CHECK(panel != NULL);
	if (held) {
		CHECK(xuiWidgetSetRect(picker, (xui_rect_t){16, 16, 150, 32}) == XUI_OK);
		CHECK(xuiWidgetAddChild(root, picker) == XUI_OK && xuiLayout(context) == XUI_OK);
		CHECK((color ? xuiColorPickerOpen(picker) : xuiDatePickerOpen(picker)) == XUI_OK);
		CHECK(xuiLayout(context) == XUI_OK);
		xui_rect_t world = xuiWidgetGetWorldRect(panel);
		xui_rect_t hit = color ? xuiColorPickerGetSvRect(picker) : xuiDatePickerGetNextRect(picker, 0);
		CHECK(hit.fW > 0 && hit.fH > 0);
		int x = (int)(world.fX + hit.fX + hit.fW / 2), y = (int)(world.fY + hit.fY + hit.fH / 2);
		CHECK(xuiInputPointerDown(context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
		CHECK(xuiDispatchPendingEvents(context) == XUI_OK && xuiGetPointerCapture(context) == panel);
		CHECK(xuiWidgetDestroyChecked(picker) == XUI_OK);
		CHECK(xuiGetPointerCapture(context) == NULL && xuiGetFocusWidget(context) != panel);
		CHECK(xuiInputPointerUp(context, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
		CHECK(xuiDispatchPendingEvents(context) == XUI_OK && xuiUpdate(context, 0) == XUI_OK);
	}

	int result = xuiDestroyChecked(context);
	if (result == XUI_OK) context = NULL;
	CHECK(result == XUI_OK);
	passed = 1;
cleanup:
	if (context) (void)xuiDestroyChecked(context);
	return passed;
}

int main(int argc, char** argv)
{
	const int date = argc == 1 || (argc == 2 && strcmp(argv[1], "--date") == 0);
	const int color = argc == 1 || (argc == 2 && strcmp(argv[1], "--color") == 0);
	if (!date && !color) return 2;
	setvbuf(stdout, NULL, _IONBF, 0);
	if (date) {
		puts("DatePicker: retire a detached popup and a captured popup");
		if (!run_picker(0, 0) || !run_picker(0, 1)) return 1;
	}
	if (color) {
		puts("ColorPicker: retire a detached popup and a captured popup");
		if (!run_picker(1, 0) || !run_picker(1, 1)) return 1;
	}
	printf("Picker popup retirement: %d checks passed\n", checks);
	return 0;
}
