#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>

static int checks, failures;
static const char* phase;
#define CHECK(e) (++checks, (e) ? 1 : (++failures, printf("%s:%d: %s\n", phase, __LINE__, #e), 0))
#define REQUIRE(e) do { if (!CHECK(e)) goto done; } while (0)

static void combo_case(xui_context context, xui_font small, xui_font large)
{
	const char* items[] = {"First item", "Second item"};
	const xui_combobox_desc_t desc = {.iSize = sizeof(desc), .arrItems = items,
		.iItemCount = 2, .iSelected = 0, .iMode = XUI_COMBOBOX_MODE_EDIT};
	xui_widget combo = NULL, input, menu;
	int start = 0, end = 0;
	phase = "open editable dropdown";
	REQUIRE(xuiSetDefaultFont(context, small) == XUI_OK);
	REQUIRE(xuiComboBoxCreate(context, &combo, &desc) == XUI_OK &&
		xuiWidgetAddChild(xuiGetRootWidget(context), combo) == XUI_OK &&
		xuiWidgetSetRect(combo, (xui_rect_t){30, 20, 250, 36}) == XUI_OK);
	input = xuiComboBoxGetInputWidget(combo);
	menu = xuiComboBoxGetMenuWidget(combo);
	REQUIRE(input && menu && xuiComboBoxOpen(combo) == XUI_OK);
	CHECK(xuiInputGetFont(input) == small && xuiMenuGetFont(menu) == small);
	CHECK(xuiEditSetSelection(input, 1, 3) == XUI_OK);

	phase = "default font change in both owned parts";
	CHECK(xuiSetDefaultFont(context, large) == XUI_OK && xuiRenderPrepare(context) == XUI_OK);
	CHECK(xuiInputGetFont(input) == large && xuiMenuGetFont(menu) == large && xuiComboBoxIsOpen(combo));
	CHECK(xuiEditGetSelection(input, &start, &end) == XUI_OK && start == 1 && end == 3 &&
		strcmp(xuiInputGetText(input), items[0]) == 0 && xuiComboBoxGetSelected(combo) == 0);

	phase = "pin current default and clear";
	CHECK(xuiComboBoxSetFont(combo, large) == XUI_OK && xuiSetDefaultFont(context, small) == XUI_OK);
	CHECK(xuiInputGetFont(input) == large && xuiMenuGetFont(menu) == large);
	CHECK(xuiComboBoxSetFont(combo, NULL) == XUI_OK && xuiComboBoxGetFont(combo) == NULL);
	CHECK(xuiInputGetFont(input) == small && xuiMenuGetFont(menu) == small);
	CHECK(xuiSetDefaultFont(context, large) == XUI_OK && xuiRenderPrepare(context) == XUI_OK);
	CHECK(xuiInputGetFont(input) == large && xuiMenuGetFont(menu) == large && xuiComboBoxIsOpen(combo));
done:
	if (combo) CHECK(xuiWidgetDestroyChecked(combo) == XUI_OK);
}

static void tip_case(xui_context context, xui_font small, xui_font large)
{
	const char text[] = "A reused path notification stays open while the font changes.";
	xui_msgtip inherited = NULL, pinned = NULL;
	xui_msgtip_desc_t desc = {.iSize = sizeof(desc)};
	xui_rect_t initial, fixed, grown;
	phase = "warm inherited and pinned tips";
	REQUIRE(xuiSetDefaultFont(context, small) == XUI_OK);
	REQUIRE(xuiMsgTipCreate(context, &inherited, &desc) == XUI_OK);
	desc.pFont = small;
	REQUIRE(xuiMsgTipCreate(context, &pinned, &desc) == XUI_OK);
	CHECK(xuiMsgTipShow(inherited, XUI_MSGTIP_ICON_NONE, text, 2.0f) == XUI_OK);
	CHECK(xuiMsgTipShow(pinned, XUI_MSGTIP_ICON_NONE, text, 2.0f) == XUI_OK);
	CHECK(xuiUpdate(context, 0.6f) == XUI_OK && xuiRenderPrepare(context) == XUI_OK);
	initial = xuiMsgTipGetTextRect(inherited);
	fixed = xuiMsgTipGetTextRect(pinned);
	CHECK(initial.fH > 0 && fixed.fH == initial.fH);

	phase = "open tip rearranges without a new show or timer reset";
	CHECK(xuiSetDefaultFont(context, large) == XUI_OK &&
		xuiUpdate(context, 0.1f) == XUI_OK && xuiRenderPrepare(context) == XUI_OK);
	grown = xuiMsgTipGetTextRect(inherited);
	printf("Tip text height: %d -> %d (pinned %d)\n", initial.fH, grown.fH, xuiMsgTipGetTextRect(pinned).fH);
	CHECK(grown.fH > initial.fH && xuiMsgTipGetTextRect(pinned).fH == fixed.fH);
	CHECK(xuiMsgTipIsOpen(inherited) && xuiMsgTipGetShowCount(inherited) == 1 &&
		strcmp(xuiMsgTipGetText(inherited), text) == 0);
	CHECK(xuiUpdate(context, 1.4f) == XUI_OK);
	CHECK(!xuiMsgTipIsOpen(inherited) && xuiMsgTipGetExpireCount(inherited) == 1);
done:
	if (pinned != NULL) CHECK(xuiMsgTipDestroyChecked(pinned) == XUI_OK);
	if (inherited != NULL) CHECK(xuiMsgTipDestroyChecked(inherited) == XUI_OK);
}

int main(void)
{
	xui_test_proxy_state_t backend;
	xui_context context = NULL;
	xui_widget root = NULL;
	xui_font small = NULL, large = NULL;
	xui_context_desc_t desc;
	xui_proxy proxy = &backend.tProxy;
	xuiTestProxyInit(&backend);
	xuiContextDescDefault(&desc);
	desc.iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED;
	phase = "setup";
	REQUIRE(xuiCreateEx(&desc, &context) == XUI_OK && xuiSetProxy(context, proxy) == XUI_OK);
	REQUIRE(xuiSetViewportSize(context, 720, 520) == XUI_OK && xuiInputViewport(context, 720, 520) == XUI_OK);
	REQUIRE(xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK);
	REQUIRE(proxy->fontLoadMemory(proxy, &small, "s", 1, 12, XUI_FONT_FORMAT_TTF) == XUI_OK &&
		proxy->fontLoadMemory(proxy, &large, "l", 1, 30, XUI_FONT_FORMAT_TTF) == XUI_OK);
	combo_case(context, small, large);
	tip_case(context, small, large);
done:
	if (context != NULL) xuiDestroy(context);
	if (small != NULL) (void)proxy->fontDestroy(proxy, small);
	if (large != NULL) (void)proxy->fontDestroy(proxy, large);
	printf("Dialog dependency fonts: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
