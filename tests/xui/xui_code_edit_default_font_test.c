#include "xui.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>

enum { BODY, PINNED, ASSIST, MENU, DRAW_COUNT };
static const char* const labels[] = {"probe", "fixed", "call(value)", "CodeEdit audit command"};
static struct {
	xui_font font;
	xui_rect_t rect;
	uint32_t color;
	int count;
} paints[DRAW_COUNT];
static xui_draw_text_proc base_draw;
static xui_draw_text_spans_proc base_spans;
static xui_text_shape_proc base_shape;
static xui_font wide_font;
static const char* phase;
static int failures;

#define CHECK(expr) do { if (!(expr)) { ++failures; printf("%s:%d: %s\n", phase, __LINE__, #expr); } } while (0)
#define REQUIRE(expr) do { if (!(expr)) { CHECK(expr); goto done; } } while (0)

static void record(const xui_text_item_t* item, xui_rect_t rect, uint32_t color)
{
	if (!item || !item->sText) return;
	size_t n = item->iTextSize < 0 ? strlen(item->sText) : (size_t)item->iTextSize;
	for (int i = 0; i < DRAW_COUNT; ++i) {
		if (strlen(labels[i]) != n || memcmp(item->sText, labels[i], n)) continue;
		paints[i].font = item->pFont;
		paints[i].rect = rect;
		paints[i].color = color;
		++paints[i].count;
	}
}

static int draw(xui_proxy proxy, xui_draw_context target, const xui_text_item_t* item,
	xui_rect_t rect, uint32_t color, uint32_t flags)
{
	record(item, rect, color);
	return base_draw(proxy, target, item, rect, color, flags);
}

static int spans(xui_proxy proxy, xui_draw_context target, const xui_text_item_t* item,
	xui_rect_t rect, uint32_t color, uint32_t flags, const xui_text_paint_span_t* paint, int count)
{
	record(item, rect, color);
	return base_spans(proxy, target, item, rect, color, flags, paint, count);
}

static int shape(xui_proxy proxy, const xui_text_item_t* item, xui_text_shape_t* result)
{
	int status = base_shape(proxy, item, result);
	/* W is unusually wide in A, while measured M remains the normal width. */
	if (status == XUI_OK && item->pFont == wide_font && item->sText[0] == 'W') {
		result->fWidth *= 4.0f;
		for (int i = 0; i < result->iClusterCount; ++i) result->pClusters[i].fAdvance *= 4.0f;
	}
	return status;
}

static int signature(xui_widget editor, int offset, xui_code_signature_help_t* help, void* user)
{
	(void)editor;
	(void)offset;
	(void)user;
	help->iSize = sizeof(*help);
	help->sLabel = labels[ASSIST];
	return XUI_OK;
}

static int create_editor(xui_context ctx, xui_widget root, xui_widget* editor,
	const char* text, int x, int y)
{
	const xui_code_edit_desc_t desc = {.iSize = sizeof(desc), .sText = text,
		.bShowLineNumbers = 1};
	return xuiCodeEditCreate(ctx, editor, &desc) == XUI_OK &&
		xuiWidgetSetRect(*editor, (xui_rect_t){x, y, 180, 110}) == XUI_OK &&
		xuiWidgetAddChild(root, *editor) == XUI_OK;
}

static xui_rect_t snapshot(xui_widget editor)
{
	xui_rect_t start = {0}, caret = {0};
	xui_code_edit_text_hit_t hit = {0};
	CHECK(xuiCodeEditGetOffsetRect(editor, 0, &start) == XUI_OK);
	CHECK(xuiEditSetSelection(editor, 2, 2) == XUI_OK);
	caret = xuiEditGetCaretRect(editor);
	xui_rect_t world = xuiWidgetGetWorldRect(editor);
	caret.fX += world.fX;
	caret.fY += world.fY;
	CHECK(xuiCodeEditHitTestText(editor, caret.fX + 1, caret.fY + 2, &hit) == XUI_OK);
	CHECK(hit.bInsideText && hit.iByteOffset == 2 && hit.iClusterStart == 2);
	CHECK(hit.tCharacterRect.fX == caret.fX && hit.tCharacterRect.fH == caret.fH);
	CHECK(hit.tLineRect.fX == start.fX && hit.tLineRect.fH == caret.fH);
	caret.fX -= start.fX;
	return caret;
}

static float max_x(xui_widget editor)
{
	xui_scroll_model_t scroll = {0};
	float max = -1;
	CHECK(xuiCodeEditGetScrollSnapshot(editor, &scroll) == XUI_OK);
	CHECK(xuiScrollModelGetMaxOffset(&scroll, &max, NULL) == XUI_OK);
	return max;
}

int main(void)
{
	const xui_context_desc_t desc = {.iSize = sizeof(desc),
		.iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_test_proxy_state_t proxy;
	xui_context ctx = NULL;
	xui_widget root = NULL, body = NULL, pinned = NULL, range = NULL;
	xui_font a = NULL, b = NULL;
	xui_theme_t theme = {0};
	const uint32_t color = XUI_COLOR_RGBA(20, 70, 90, 255);
	const xui_style_property_t style = {.iSize = sizeof(style), .sName = "codeedit.text.color",
		.tValue = {.iSize = sizeof(xui_style_value_t), .iType = XUI_STYLE_VALUE_COLOR, .iColor = color}};
	xuiTestProxyInit(&proxy);
	base_draw = proxy.tProxy.drawText;
	base_spans = proxy.tProxy.drawTextSpans;
	base_shape = proxy.tProxy.textShape;
	proxy.tProxy.drawText = draw;
	proxy.tProxy.drawTextSpans = spans;
	proxy.tProxy.textShape = shape;
	phase = "warm editors at default A and pin the second editor to A";
	REQUIRE(xuiCreateEx(&desc, &ctx) == XUI_OK && xuiSetProxy(ctx, &proxy.tProxy) == XUI_OK &&
		xuiInputViewport(ctx, 640, 320) == XUI_OK &&
		proxy.tProxy.fontLoadFile(&proxy.tProxy, &a, "A.ttf", 16, 0) == XUI_OK &&
		proxy.tProxy.fontLoadFile(&proxy.tProxy, &b, "B.ttf", 32, 0) == XUI_OK);
	wide_font = a;
	REQUIRE(xuiSetDefaultFont(ctx, a) == XUI_OK &&
		xuiWidgetCreate(ctx, &root) == XUI_OK &&
		xuiWidgetSetRect(root, (xui_rect_t){0, 0, 640, 320}) == XUI_OK &&
		xuiSetRootWidget(ctx, root) == XUI_OK &&
		create_editor(ctx, root, &body, "probe", 10, 10) &&
		create_editor(ctx, root, &pinned, "fixed", 205, 10) &&
		create_editor(ctx, root, &range, "WWWWWWWW", 10, 180));
	REQUIRE(xuiCodeEditSetFont(pinned, a) == XUI_OK &&
		xuiStyleSetDefault(ctx, &style, 1) == XUI_OK &&
		xuiCodeProviderSetSignature(xuiCodeEditGetProviders(body), signature, NULL) == XUI_OK &&
		xuiCodeEditRequestSignatureHelp(body) == XUI_OK &&
		xuiCodeEditIsSignatureHelpOpen(body));
	REQUIRE(xuiRenderPrepare(ctx) == XUI_OK);
	CHECK(paints[BODY].count && paints[BODY].font == a && paints[BODY].color == color);
	CHECK(paints[PINNED].count && paints[PINNED].font == a);
	CHECK(paints[ASSIST].count && paints[ASSIST].font == a);
	CHECK(xuiWidgetGetCacheSurface(body, 0) != NULL);
	xui_rect_t old = snapshot(body);
	xui_rect_t fixed = snapshot(pinned);
	float old_max = max_x(range);
	CHECK(old_max > 0 && xuiCodeEditSetScroll(range, old_max, 0) == XUI_OK);
	REQUIRE(xuiRenderPrepare(ctx) == XUI_OK);

	phase = "SetDefaultFont switches already-warm body and open assist, but not pinned editor";
	CHECK(xuiSetDefaultFont(ctx, b) == XUI_OK);
	memset(paints, 0, sizeof(paints));
	/* Render before any geometry query or manual invalidation can refresh it. */
	REQUIRE(xuiRenderPrepare(ctx) == XUI_OK);
	CHECK(paints[BODY].count && paints[BODY].font == b && paints[BODY].color == color);
	CHECK(paints[ASSIST].count && paints[ASSIST].font == b);
	CHECK(!paints[PINNED].count || paints[PINNED].font == a);
	CHECK(xuiCodeEditGetFont(body) == NULL && xuiCodeEditGetFont(pinned) == a);
	CHECK(xuiMenuGetFont(xuiCodeEditGetMenuWidget(body)) == b &&
		xuiMenuGetFont(xuiCodeEditGetMenuWidget(pinned)) == a);
	xui_rect_t newer = snapshot(body);
	xui_rect_t unchanged = snapshot(pinned);
	CHECK(newer.fX > old.fX && newer.fH > old.fH);
	CHECK(unchanged.fX == fixed.fX && unchanged.fH == fixed.fH);
	CHECK(paints[BODY].rect.fW == 5 * newer.fX / 2);
	float new_max = max_x(range);
	float scroll_x = -1;
	CHECK(new_max == 0 && xuiCodeEditGetScroll(range, &scroll_x, NULL) == XUI_OK && scroll_x == 0);
	printf("Default switch: two-glyph caret advance %d -> %d, row height %d -> %d, max X %.0f -> %.0f\n",
		old.fX, newer.fX, old.fH, newer.fH, old_max, new_max);

	phase = "clear override and switch Context theme back to A";
	REQUIRE(xuiCodeEditSetFont(pinned, NULL) == XUI_OK &&
		xuiCodeEditGetFont(pinned) == NULL &&
		xuiMenuGetFont(xuiCodeEditGetMenuWidget(pinned)) == b &&
		xuiRenderPrepare(ctx) == XUI_OK &&
		xuiGetTheme(ctx, &theme) == XUI_OK);
	theme.pFont = a;
	CHECK(xuiSetTheme(ctx, &theme) == XUI_OK);
	memset(paints, 0, sizeof(paints));
	REQUIRE(xuiRenderPrepare(ctx) == XUI_OK);
	CHECK(paints[BODY].count && paints[BODY].font == a && paints[BODY].color == color);
	CHECK(paints[PINNED].count && paints[PINNED].font == a);
	CHECK(paints[ASSIST].count && paints[ASSIST].font == a);
	CHECK(xuiMenuGetFont(xuiCodeEditGetMenuWidget(pinned)) == a && max_x(range) == old_max);
	phase = "remove default and restore it without touching the editors";
	CHECK(xuiSetDefaultFont(ctx, NULL) == XUI_OK);
	memset(paints, 0, sizeof(paints));
	REQUIRE(xuiRenderPrepare(ctx) == XUI_OK);
	CHECK(!paints[BODY].count && !paints[PINNED].count && !paints[ASSIST].count);
	CHECK(xuiSetDefaultFont(ctx, b) == XUI_OK);
	REQUIRE(xuiRenderPrepare(ctx) == XUI_OK);
	CHECK(paints[BODY].count && paints[BODY].font == b);
	CHECK(paints[PINNED].count && paints[PINNED].font == b);
	CHECK(paints[ASSIST].count && paints[ASSIST].font == b);

	phase = "open owned menu and reflow a wrapped line on the next default change";
	REQUIRE(xuiCodeEditSetWordWrap(range, 1) == XUI_OK &&
		xuiCodeEditSetMenuTitle(body, XUI_CODE_COMMAND_SELECT_ALL, labels[MENU]) == XUI_OK &&
		xuiCodeEditOpenMenu(body, 10, 30) == XUI_OK && xuiRenderPrepare(ctx) == XUI_OK);
	xui_widget menu = xuiCodeEditGetMenuWidget(body);
	xui_widget popup = xuiMenuGetPopupWidget(menu);
	REQUIRE(popup != NULL && xuiMenuIsOpen(menu));
	CHECK(paints[MENU].count && paints[MENU].font == b);
	xui_rect_t menu_old = xuiPopupGetPopupRect(popup);
	xui_rect_t unwrapped = {0}, wrapped = {0};
	xui_code_edit_text_hit_t hit = {0};
	CHECK(xuiCodeEditGetOffsetRect(range, 6, &unwrapped) == XUI_OK);
	CHECK(xuiSetDefaultFont(ctx, a) == XUI_OK);
	memset(paints, 0, sizeof(paints));
	REQUIRE(xuiRenderPrepare(ctx) == XUI_OK);
	CHECK(xuiMenuIsOpen(menu) && paints[MENU].count && paints[MENU].font == a);
	CHECK(xuiPopupGetPopupRect(popup).fW < menu_old.fW);
	CHECK(xuiCodeEditGetOffsetRect(range, 6, &wrapped) == XUI_OK && wrapped.fY > unwrapped.fY);
	CHECK(xuiCodeEditHitTestText(range, wrapped.fX + 1, wrapped.fY + 2, &hit) == XUI_OK &&
		hit.bInsideText && hit.iByteOffset == 6 && hit.iVisualLine > 0 && max_x(range) == 0);
done:
	phase = "cleanup";
	if (ctx) CHECK(xuiDestroyChecked(ctx) == XUI_OK);
	if (a) proxy.tProxy.fontDestroy(&proxy.tProxy, a);
	if (b) proxy.tProxy.fontDestroy(&proxy.tProxy, b);
	return failures != 0;
}
