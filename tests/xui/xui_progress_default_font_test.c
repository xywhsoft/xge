#include "xui.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>

typedef struct paint_sample_t {
	xui_font font;
	int draws;
	int mixed_fonts;
} paint_sample_t;

static xui_draw_text_proc draw_text;
static paint_sample_t inherited, fixed;
static int failures;

#define CHECK(expr) do { \
	if (!(expr)) { \
		fprintf(stderr, "line %d: %s\n", __LINE__, #expr); \
		++failures; \
	} \
} while (0)

static int record_text(xui_proxy proxy, xui_draw_context draw, const xui_text_item_t* item,
	xui_rect_t rect, uint32_t color, uint32_t flags)
{
	paint_sample_t* sample = NULL;
	if (strcmp(item->sText, "Loading 40%") == 0) sample = &inherited;
	if (strcmp(item->sText, "Fixed 40%") == 0) sample = &fixed;
	if (sample != NULL) {
		if (sample->draws != 0 && sample->font != item->pFont) sample->mixed_fonts = 1;
		sample->font = item->pFont;
		++sample->draws;
	}
	return draw_text(proxy, draw, item, rect, color, flags);
}

static int frame(xui_context context)
{
	inherited = (paint_sample_t){0};
	fixed = (paint_sample_t){0};
	return xuiUpdate(context, 0) == XUI_OK && xuiRenderPrepare(context) == XUI_OK;
}

static int accessible_value(xui_widget progress, const char* expected)
{
	xui_accessible_node_t node = {.iSize = sizeof(node)};
	return xuiWidgetGetAccessibleNode(progress, 0, &node) == XUI_OK &&
		node.iRole == XUI_ACCESSIBLE_ROLE_PROGRESS && node.tRange.iSize == sizeof(node.tRange) &&
		node.tRange.fMin == 0 && node.tRange.fMax == 100 && node.tRange.fValue == 40 &&
		(expected != NULL ? node.sValue != NULL && strcmp(node.sValue, expected) == 0 : node.sValue == NULL);
}

static int add_progress(xui_context context, xui_widget root, xui_widget* progress,
	xui_font font, const char* text, int y)
{
	const xui_progress_desc_t desc = {.iSize = sizeof(desc), .sText = text, .pFont = font,
		.fMax = 100, .fValue = 40};
	return xuiProgressCreate(context, progress, &desc) == XUI_OK &&
		xuiWidgetSetRect(*progress, (xui_rect_t){10, y, 220, 32}) == XUI_OK &&
		xuiWidgetAddChild(root, *progress) == XUI_OK;
}

int main(void)
{
	xui_test_proxy_state_t state;
	xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_context context = NULL;
	xui_widget root = NULL, progress = NULL, explicit_progress = NULL;
	xui_font first = NULL, second = NULL;
	xui_surface cache;
	const char* display;
	uint32_t revision;
	int result;

	xuiTestProxyInit(&state);
	draw_text = state.tProxy.drawText;
	state.tProxy.drawText = record_text;
	if (xuiCreateEx(&desc, &context) != XUI_OK || xuiSetProxy(context, &state.tProxy) != XUI_OK ||
	    xuiInputViewport(context, 300, 150) != XUI_OK ||
	    state.tProxy.fontLoadMemory(&state.tProxy, &first, "first", 5, 16, XUI_FONT_FORMAT_TTF) != XUI_OK ||
	    state.tProxy.fontLoadMemory(&state.tProxy, &second, "second", 6, 26, XUI_FONT_FORMAT_TTF) != XUI_OK ||
	    xuiSetDefaultFont(context, first) != XUI_OK || xuiWidgetCreate(context, &root) != XUI_OK ||
	    xuiSetRootWidget(context, root) != XUI_OK ||
	    xuiWidgetSetRect(root, (xui_rect_t){0, 0, 300, 150}) != XUI_OK ||
	    !add_progress(context, root, &progress, NULL, "Loading {value}%%", 10) ||
	    !add_progress(context, root, &explicit_progress, first, "Fixed {value}%%", 52) ||
	    !frame(context)) {
		CHECK(0 && "progress setup and initial paint");
		goto done;
	}
	display = xuiProgressGetDisplayText(progress);
	CHECK(display != NULL && strcmp(display, "Loading 40%") == 0);
	CHECK(inherited.draws == 2 && inherited.font == first && !inherited.mixed_fonts);
	CHECK(fixed.draws == 2 && fixed.font == first && !fixed.mixed_fonts);
	CHECK(accessible_value(progress, "Loading 40%"));
	revision = xuiWidgetGetAccessibilityRevision(progress);

	CHECK(xuiSetDefaultFont(context, second) == XUI_OK && frame(context));
	printf("Default replacement: inherited draws=%d, font=%s, explicit draws=%d\n",
		inherited.draws, inherited.font == second ? "second" : inherited.font == first ? "first" : "none",
		fixed.draws);
	CHECK(inherited.draws == 2 && inherited.font == second && !inherited.mixed_fonts && fixed.draws == 0);
	CHECK(xuiProgressGetFont(progress) == second && xuiProgressGetFont(explicit_progress) == first);
	CHECK(accessible_value(progress, "Loading 40%") && xuiWidgetGetAccessibilityRevision(progress) == revision);
	CHECK(frame(context) && inherited.draws == 0 && fixed.draws == 0);

	xuiTestSurfaceReset(xuiWidgetGetCacheSurface(progress, xuiWidgetGetStateId(progress)));
	CHECK(xuiSetDefaultFont(context, NULL) == XUI_OK && frame(context));
	cache = xuiWidgetGetCacheSurface(progress, xuiWidgetGetStateId(progress));
	result = accessible_value(progress, NULL);
	printf("Default removed: track/fill draws=%d, accessible text absent=%d, revision delta=%lu\n",
		xuiTestSurfaceGetRectFillCount(cache), result,
		(unsigned long)(xuiWidgetGetAccessibilityRevision(progress) - revision));
	++revision;
	CHECK(result && accessible_value(explicit_progress, "Fixed 40%"));
	CHECK(xuiTestSurfaceGetRectFillCount(cache) == 2 && xuiTestSurfaceGetTextDrawCount(cache) == 0);
	CHECK(xuiProgressGetFont(progress) == NULL && inherited.draws == 0 && fixed.draws == 0);
	CHECK(xuiWidgetGetAccessibilityRevision(progress) == revision && frame(context) &&
		xuiWidgetGetAccessibilityRevision(progress) == revision);

	CHECK(xuiSetDefaultFont(context, second) == XUI_OK && frame(context));
	++revision;
	CHECK(inherited.draws == 2 && inherited.font == second && !inherited.mixed_fonts && fixed.draws == 0);
	CHECK(accessible_value(progress, "Loading 40%") && xuiWidgetGetAccessibilityRevision(progress) == revision);
	CHECK(xuiProgressGetDisplayText(progress) == display);
	CHECK(frame(context) && inherited.draws == 0 && fixed.draws == 0 &&
		xuiWidgetGetAccessibilityRevision(progress) == revision);

done:
	if (context != NULL) xuiDestroy(context);
	if (second != NULL) state.tProxy.fontDestroy(&state.tProxy, second);
	if (first != NULL) state.tProxy.fontDestroy(&state.tProxy, first);
	printf("xui_progress_default_font_test: %d failures\n", failures);
	return failures != 0;
}
