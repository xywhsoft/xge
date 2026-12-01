#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>

enum { WIDTH = 720, HEIGHT = 520 };

typedef struct fixture_t {
	xui_test_proxy_state_t backend;
	xui_context context;
	xui_surface target;
} fixture_t;

typedef struct title_t {
	const char* text;
	xui_font font;
	int draws;
} title_t;

static title_t titles[] = {{"Inherited title", NULL, 0}, {"Explicit title", NULL, 0}};
static xui_draw_text_proc draw_text;
static int checks, failures;
static const char* phase;

#define CHECK(expr) do { ++checks; if (!(expr)) { \
	printf("%s:%d: %s\n", phase, __LINE__, #expr); ++failures; } } while (0)
#define REQUIRE(expr) do { if (!(expr)) { CHECK(0 && #expr); goto done; } } while (0)

static int capture(xui_proxy proxy, xui_draw_context draw, const xui_text_item_t* item,
	xui_rect_t rect, uint32_t color, uint32_t flags)
{
	if (item != NULL && item->sText != NULL) for (size_t i = 0; i < sizeof(titles)/sizeof(titles[0]); ++i) {
		size_t length = strlen(titles[i].text);
		if (item->iTextSize < 0 ? strcmp(item->sText, titles[i].text) == 0 :
			(size_t)item->iTextSize == length && memcmp(item->sText, titles[i].text, length) == 0) {
			++titles[i].draws;
			titles[i].font = item->pFont;
		}
	}
	return draw_text(proxy, draw, item, rect, color, flags);
}

static int init(fixture_t* f, int font_policy)
{
	xui_context_desc_t desc;
	xui_widget root = NULL;
	xuiTestProxyInit(&f->backend);
	draw_text = f->backend.tProxy.drawText;
	f->backend.tProxy.drawText = capture;
	xuiContextDescDefault(&desc);
	desc.iSystemFontPolicy = font_policy;
	return xuiCreateEx(&desc, &f->context) == XUI_OK &&
		xuiSetProxy(f->context, &f->backend.tProxy) == XUI_OK &&
		xuiSetViewportSize(f->context, WIDTH, HEIGHT) == XUI_OK &&
		xuiInputViewport(f->context, WIDTH, HEIGHT) == XUI_OK &&
		xuiWidgetCreate(f->context, &root) == XUI_OK && xuiSetRootWidget(f->context, root) == XUI_OK &&
		xuiTestSurfaceCreate(&f->backend, &f->target, WIDTH, HEIGHT, XUI_SURFACE_USAGE_TARGET) == XUI_OK;
}

static void cleanup(fixture_t* f, xui_font a, xui_font b)
{
	xui_proxy proxy = &f->backend.tProxy;
	if (f->context != NULL) xuiDestroy(f->context);
	if (f->target != NULL) (void)proxy->surfaceDestroy(proxy, f->target);
	if (a != NULL) (void)proxy->fontDestroy(proxy, a);
	if (b != NULL) (void)proxy->fontDestroy(proxy, b);
}

static int create(fixture_t* f, xui_widget* window, const char* title, xui_font font, int x)
{
	const xui_window_desc_t desc = {.iSize = sizeof(desc), .sTitle = title, .pFont = font};
	return xuiWindowCreate(f->context, window, &desc) == XUI_OK &&
		xuiWidgetSetRect(*window, (xui_rect_t){x, 32, 280, 220}) == XUI_OK;
}

static void paint(fixture_t* f)
{
	for (size_t i = 0; i < sizeof(titles)/sizeof(titles[0]); ++i) {
		titles[i].draws = 0;
		titles[i].font = NULL;
	}
	CHECK(xuiRender(f->context, f->target, NULL, 0) == XUI_OK);
}

static int same(xui_rect_t a, xui_rect_t b)
{
	return a.fX == b.fX && a.fY == b.fY && a.fW == b.fW && a.fH == b.fH;
}

static void font_case(void)
{
	fixture_t f = {0};
	xui_proxy proxy = &f.backend.tProxy;
	xui_widget inherited = NULL, pinned = NULL, focus = NULL;
	xui_font a = NULL, b = NULL;
	xui_theme_t theme = {.iSize = sizeof(theme)};
	xui_rect_t title, button, client;
	phase = "warm title caches";
	REQUIRE(init(&f, XUI_SYSTEM_FONT_DISABLED));
	REQUIRE(proxy->fontLoadFile(proxy, &a, NULL, 14.0f, 0) == XUI_OK && a &&
		proxy->fontLoadFile(proxy, &b, NULL, 25.0f, 0) == XUI_OK && b);
	REQUIRE(xuiSetDefaultFont(f.context, a) == XUI_OK &&
		create(&f, &inherited, titles[0].text, NULL, 12) &&
		create(&f, &pinned, titles[1].text, a, 340));
	paint(&f);
	CHECK(titles[0].draws && titles[0].font == a && titles[1].draws && titles[1].font == a);
	title = xuiWindowGetTitleBarRect(inherited);
	button = xuiWindowGetCloseButtonRect(inherited);
	client = xuiWindowGetClientRect(inherited);
	focus = xuiGetFocusWidget(f.context);
	phase = "warm inherited title follows the Context";
	CHECK(xuiSetDefaultFont(f.context, b) == XUI_OK);
	paint(&f);
	CHECK(titles[0].draws && titles[0].font == b && titles[1].draws == 0);
	CHECK(same(title, xuiWindowGetTitleBarRect(inherited)) &&
		same(button, xuiWindowGetCloseButtonRect(inherited)) &&
		same(client, xuiWindowGetClientRect(inherited)) && xuiGetFocusWidget(f.context) == focus);
	CHECK(xuiWindowGetFont(inherited) == NULL && xuiWindowGetFont(pinned) == a);
	CHECK(xuiSetDefaultFont(f.context, b) == XUI_OK);
	paint(&f);
	CHECK(titles[0].draws == 0 && titles[1].draws == 0);

	phase = "same effective font can be pinned without repaint";
	CHECK(xuiWindowSetFont(inherited, b) == XUI_OK && xuiWindowGetFont(inherited) == b);
	paint(&f);
	CHECK(titles[0].draws == 0);
	CHECK(xuiSetDefaultFont(f.context, a) == XUI_OK);
	paint(&f);
	CHECK(titles[0].draws == 0);

	phase = "NULL really clears the explicit slot";
	CHECK(xuiWindowSetFont(inherited, NULL) == XUI_OK && xuiWindowGetFont(inherited) == NULL);
	paint(&f);
	CHECK(titles[0].draws && titles[0].font == a);
	CHECK(xuiGetTheme(f.context, &theme) == XUI_OK);
	theme.pFont = b;
	CHECK(xuiSetTheme(f.context, &theme) == XUI_OK);
	paint(&f);
	CHECK(titles[0].draws && titles[0].font == b && (!titles[1].draws || titles[1].font == a));
	CHECK(xuiWindowGetFont(inherited) == NULL && xuiWindowGetFont(pinned) == a);
	phase = "caption still dispatches at its original position";
	xui_rect_t world = xuiWidgetGetWorldRect(inherited);
	int x = world.fX + button.fX + button.fW / 2;
	int y = world.fY + button.fY + button.fH / 2;
	CHECK(xuiInputPointerDown(f.context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	CHECK(xuiInputPointerUp(f.context, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
	CHECK(xuiDispatchPendingEvents(f.context) == XUI_OK);
	CHECK(!xuiWindowIsOpen(inherited) && xuiWindowGetCloseCount(inherited) == 1 && xuiWindowIsOpen(pinned));
done:
	cleanup(&f, a, b);
}

static void lazy_case(void)
{
	fixture_t f = {0};
	xui_proxy proxy = &f.backend.tProxy;
	xui_widget window = NULL;
	xui_font named = NULL;
	const xui_style_property_t style = {.iSize = sizeof(style), .sName = "font.name",
		.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_STRING, .sText = "window-probe"}};
	phase = "titleless layout must not load a font";
	REQUIRE(init(&f, XUI_SYSTEM_FONT_AUTO) && create(&f, &window, "", NULL, 12));
	CHECK(xuiWindowSetFont(window, NULL) == XUI_OK);
	CHECK(xuiLayout(f.context) == XUI_OK);
	paint(&f);
	CHECK(f.backend.iSystemFontLoadCount == 0);
	phase = "named title font does not need the fallback";
	REQUIRE(proxy->fontLoadFile(proxy, &named, NULL, 17.0f, 0) == XUI_OK && named);
	CHECK(xuiRegisterFont(f.context, "window-probe", named) == XUI_OK);
	CHECK(xuiWidgetSetInlineStyle(window, &style, 1) == XUI_OK);
	CHECK(xuiWindowSetTitle(window, titles[0].text) == XUI_OK);
	paint(&f);
	CHECK(titles[0].draws && titles[0].font == named && f.backend.iSystemFontLoadCount == 0);
	phase = "first unstyled title loads only when painted";
	CHECK(xuiWidgetSetInlineStyle(window, NULL, 0) == XUI_OK && xuiLayout(f.context) == XUI_OK);
	CHECK(f.backend.iSystemFontLoadCount == 0);
	paint(&f);
	CHECK(titles[0].draws && titles[0].font != NULL && titles[0].font != named &&
		f.backend.iSystemFontLoadCount == 1 && xuiWindowGetFont(window) == NULL);
	paint(&f);
	CHECK(f.backend.iSystemFontLoadCount == 1);
done:
	cleanup(&f, named, NULL);
}

static void collapsed_case(void)
{
	fixture_t f = {0};
	xui_widget window = NULL;
	xui_rect_t normal, small, tall;
	xui_style_property_t style = {.iSize = sizeof(style), .sName = "window.titlebar.height",
		.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_FLOAT, .fFloat = 40.0f}};
	phase = "collapsed frame follows its configured caption";
	REQUIRE(init(&f, XUI_SYSTEM_FONT_DISABLED) && create(&f, &window, "", NULL, 12));
	CHECK(xuiLayout(f.context) == XUI_OK);
	normal = xuiWidgetGetRect(window);
	CHECK(xuiWindowSetCollapsed(window, 1) == XUI_OK && xuiLayout(f.context) == XUI_OK);
	small = xuiWidgetGetRect(window);
	CHECK(xuiWindowSetChrome(window, 50.0f, 2.0f, 6.0f, 20.0f) == XUI_OK && xuiLayout(f.context) == XUI_OK);
	tall = xuiWidgetGetRect(window);
	printf("Collapsed caption: outer height %d -> %d, caption height %d\n",
		small.fH, tall.fH, xuiWindowGetTitleBarRect(window).fH);
	CHECK(tall.fH == 54 && tall.fX == small.fX && tall.fY == small.fY && tall.fW == small.fW &&
		xuiWindowGetTitleBarRect(window).fH == 50 && !xuiWidgetGetVisible(xuiWindowGetClientWidget(window)));
	CHECK(xuiWidgetSetInlineStyle(window, &style, 1) == XUI_OK && xuiLayout(f.context) == XUI_OK);
	CHECK(xuiWidgetGetRect(window).fH == 44 && xuiWindowGetTitleBarRect(window).fH == 40);
	CHECK(xuiWindowSetCollapsed(window, 0) == XUI_OK && xuiLayout(f.context) == XUI_OK);
	CHECK(same(xuiWidgetGetRect(window), normal) && xuiWidgetGetVisible(xuiWindowGetClientWidget(window)));
done:
	cleanup(&f, NULL, NULL);
}

int main(void)
{
	font_case();
	lazy_case();
	collapsed_case();
	printf("Window font and caption geometry: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
