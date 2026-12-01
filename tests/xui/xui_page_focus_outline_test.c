#include "xge.h"
#include "xui.h"

#include <stdio.h>

enum { WIDTH = 400, HEIGHT = 64 };
#define FOCUS_COLOR XUI_COLOR_RGBA(0, 255, 0, 255)

static int check_outline(xui_context context, xui_proxy proxy, xui_surface target,
	const char* stage, int expected, int* failed)
{
	xui_rect_i_t damage = {0, 0, WIDTH, HEIGHT};
	unsigned char pixels[WIDTH * HEIGHT * 4];
	int count = 0;
	int result = xuiRender(context, target, &damage, 1);

	if ( result != XUI_OK ) return result;
	result = proxy->surfaceReadRGBA(proxy, target, pixels, WIDTH * 4);
	if ( result != XUI_OK ) return result;
	/* All other paint is grayscale, so this also detects an antialiased outline. */
	for ( size_t i = 0; i < sizeof(pixels); i += 4 ) {
		if ( pixels[i + 1] > pixels[i] + 24 && pixels[i + 1] > pixels[i + 2] + 24 ) count++;
	}
	if ( expected ? count < 100 : count != 0 ) {
		printf("%s: expected focus outline %s, found %d focus-colored pixels\n",
			stage, expected ? "present" : "absent", count);
		(*failed)++;
	}
	return XUI_OK;
}

static int run_cases(int* failed)
{
	xui_proxy_t proxy = xuiProxyXge();
	xui_context context = NULL;
	xui_widget root, page;
	xui_surface target = NULL;
	xui_page_desc_t page_desc = {.iSize = sizeof(page_desc), .iPageCount = 3};
	xui_page_item_info_t next = {.iSize = sizeof(next)};
	xui_surface_desc_t surface_desc = {
		.iWidth = WIDTH, .iHeight = HEIGHT, .iKind = XUI_SURFACE_KIND_TEXTURE,
		.iFormat = XUI_SURFACE_FORMAT_RGBA8,
		.iFlags = XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED
	};
	xui_rect_t world;
	float x, y;
	int index, result;

#define TRY(expr) do { result = (expr); if ( result != XUI_OK ) { \
	printf("%s returned %d\n", #expr, result); goto cleanup; } } while (0)
#define CHECK(expr) do { if ( !(expr) ) { \
	printf("interaction failed: %s\n", #expr); result = XUI_ERROR_INVALID_STATE; goto cleanup; } } while (0)
#define INPUT(expr) do { TRY(expr); TRY(xuiDispatchPendingEvents(context)); } while (0)
#define IMAGE(name, focused) TRY(check_outline(context, &proxy, target, name, focused, failed))
	TRY(xuiCreate(&context));
	TRY(xuiSetProxy(context, &proxy));
	TRY(xuiInputViewport(context, WIDTH, HEIGHT));
	TRY(xuiWidgetCreate(context, &root));
	TRY(xuiSetRootWidget(context, root));
	TRY(xuiPageCreate(context, &page, &page_desc));
	TRY(xuiWidgetAddChild(root, page));
	TRY(xuiWidgetSetRect(page, (xui_rect_t){12, 12, 360, 32}));
	TRY(xuiPageSetColors(page, XUI_COLOR_WHITE, XUI_COLOR_RGBA(0, 0, 0, 255), XUI_COLOR_RGBA(0, 0, 0, 255),
		XUI_COLOR_RGBA(190, 190, 190, 255), XUI_COLOR_RGBA(135, 135, 135, 255),
		XUI_COLOR_RGBA(90, 90, 90, 255), XUI_COLOR_WHITE, XUI_COLOR_RGBA(75, 75, 75, 255)));
	TRY(xuiPageSetFocusColor(page, FOCUS_COLOR));
	TRY(proxy.surfaceCreate(&proxy, &target, &surface_desc));
	TRY(xuiLayout(context));
	index = xuiPageGetItemCount(page) - 1;
	TRY(xuiPageGetItemInfo(page, index, &next));
	CHECK(next.iType == XUI_PAGE_ITEM_NEXT && next.bEnabled);
	world = xuiWidgetGetWorldRect(page);
	x = world.fX + next.tRect.fX + next.tRect.fW * 0.5f;
	y = world.fY + next.tRect.fY + next.tRect.fH * 0.5f;

	IMAGE("unfocused", 0);
	INPUT(xuiSetFocusWidget(context, page));
	IMAGE("focused", 1);
	INPUT(xuiInputPointerMove(context, x, y, 0));
	CHECK(xuiPageGetHoverItem(page) == index && xuiGetFocusWidget(context) == page);
	IMAGE("focused while hovered", 1);
	INPUT(xuiSetFocusWidget(context, NULL));
	CHECK(xuiPageGetHoverItem(page) == index);
	IMAGE("blurred while hovered", 0);
	INPUT(xuiSetFocusWidget(context, page));
	CHECK(xuiPageGetHoverItem(page) == index);
	IMAGE("refocused while hovered", 1);
	INPUT(xuiInputPointerDown(context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
	CHECK(xuiPageGetActiveItem(page) == index && xuiGetPointerCapture(context) == page);
	IMAGE("focused while pressed", 1);
	INPUT(xuiInputPointerUp(context, x, y, XUI_POINTER_BUTTON_LEFT, 0));
	CHECK(xuiGetPointerCapture(context) == NULL && xuiPageGetCurrent(page) == 2);
	INPUT(xuiWidgetSetEnabled(page, 0));
	CHECK(xuiGetFocusWidget(context) == NULL);
	IMAGE("disabled", 0);

cleanup:
	if ( context != NULL ) xuiDestroy(context);
	if ( target != NULL ) proxy.surfaceDestroy(&proxy, target);
	return result;
#undef IMAGE
#undef INPUT
#undef CHECK
#undef TRY
}

static int frame(void* user)
{
	int result = xgeBegin();
	if ( result == XGE_OK ) {
		int end_result;
		result = run_cases((int*)user);
		end_result = xgeEnd();
		if ( result == XUI_OK ) result = end_result;
	}
	xgeQuit();
	return result;
}

int main(void)
{
	xge_desc_t desc = {0};
	int failed = 0;
	int result;

	desc.iWidth = WIDTH;
	desc.iHeight = HEIGHT;
	desc.iFlags = XGE_INIT_OFFSCREEN;
	desc.iRunMode = XGE_RUN_GAME_LOOP;
	desc.sTitle = "xui_page_focus_outline_test";
	result = xgeInit(&desc);
	if ( result == XGE_OK ) result = xgeRun(frame, &failed);
	xgeUnit();
	printf("xui_page_focus_outline_test: result=%d failed=%d\n", result, failed);
	return result == XGE_OK && failed == 0 ? 0 : 1;
}
