#include "xui.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define FIXTURE "file_dialog_font_fixture"
#define SUB FIXTURE "\\font-subdir"
#define FILE_A "selected-round31.txt"
#define FILE_B "painted-round31.txt"
#define FILTER "Round 31 text"

enum { ROW, PLACE, CRUMB, LABEL, BUTTON, FILTER_TEXT, TEXT_COUNT };
enum { NO_PAINT = -1, ALL_TEXT = (1 << TEXT_COUNT) - 1, REOPEN_TEXT = ALL_TEXT & ~((1 << LABEL) | (1 << BUTTON)) };
static const char* texts[TEXT_COUNT];
static xui_font expected;
static unsigned seen[TEXT_COUNT], wrong[TEXT_COUNT];
static xui_draw_text_proc base_draw;
static int checks, failures;
#define CHECK(e) (++checks, (e) ? 1 : (++failures, fprintf(stderr, "%d: %s\n", __LINE__, #e), 0))
#define REQUIRE(e) do { if (!CHECK(e)) goto cleanup; } while (0)

static int observe(xui_proxy proxy, xui_draw_context draw, const xui_text_item_t* item,
	xui_rect_t rect, uint32_t color, uint32_t flags)
{
	if (item && item->sText) {
		size_t length = item->iTextSize < 0 ? strlen(item->sText) : (size_t)item->iTextSize;
		for (int i = 0; i < TEXT_COUNT; ++i) {
			if (length != strlen(texts[i]) || memcmp(item->sText, texts[i], length) != 0) continue;
			++seen[i];
			if (item->pFont != expected) ++wrong[i];
		}
	}
	return base_draw(proxy, draw, item, rect, color, flags);
}

static int render(xui_context context, xui_surface target, xui_font font,
	const char* phase, int required)
{
	xui_rect_i_t rect = {0, 0, 960, 700};
	expected = font;
	memset(seen, 0, sizeof(seen));
	memset(wrong, 0, sizeof(wrong));
	if (xuiLayout(context) != XUI_OK || xuiRender(context, target, &rect, 1) != XUI_OK) return 0;
	int ok = 1;
	for (int i = 0; i < TEXT_COUNT; ++i) {
		if (wrong[i] == 0 && (required == NO_PAINT ? seen[i] == 0 :
			((required & (1 << i)) == 0 || seen[i] != 0))) continue;
		fprintf(stderr, "%s: %s drawn %u time(s), %u with the wrong font\n",
			phase, texts[i], seen[i], wrong[i]);
		ok = 0;
	}
	return ok;
}

static int find_entry(xui_file_dialog dialog, const char* name)
{
	for (int i = 0; i < xuiFileDialogGetEntryCount(dialog); ++i)
		if (strcmp(xuiFileDialogGetEntryName(dialog, i), name) == 0) return i;
	return -1;
}

static int apply_theme_font(xui_context context, xui_font font)
{
	xui_theme_t theme = {.iSize = sizeof(theme)};
	int status = xuiGetTheme(context, &theme);
	if (status != XUI_OK) return status;
	theme.pFont = font;
	return xuiSetTheme(context, &theme);
}

static void session(xui_context context, xui_surface target, xui_font first, xui_font second,
	xui_font third, int pinned)
{
	xui_file_dialog dialog = NULL, original;
	xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = SUB,
		.sFilter = FILTER "|*.txt", .pFont = pinned ? first : NULL};
	xui_file_dialog_desc_t reuse = {.iSize = sizeof(reuse)};
	xui_widget list, tree, breadcrumb, name, path, button;
	int entry, place, list_focus, place_focus;
	float crumb_width;

	REQUIRE(xuiSetDefaultFont(context, first) == XUI_OK);
	REQUIRE(xuiFileDialogShow(context, &dialog, &desc) == XUI_OK && dialog);
	original = dialog;
	list = xuiFileDialogGetFileListWidget(dialog);
	tree = xuiFileDialogGetRootListWidget(dialog);
	breadcrumb = xuiFileDialogGetPathBreadcrumbWidget(dialog);
	name = xuiFileDialogGetNameInputWidget(dialog);
	path = xuiFileDialogGetPathInputWidget(dialog);
	button = xuiFileDialogGetOkButtonWidget(dialog);
	entry = find_entry(dialog, FILE_A);
	REQUIRE(entry >= 0 && xuiFileDialogSelectIndex(dialog, entry) == XUI_OK);
	CHECK(render(context, target, first, "initial", ALL_TEXT));
	crumb_width = xuiBreadcrumbGetItemRect(breadcrumb, 0).fW;
	CHECK(crumb_width > 0 && xuiGetFocusWidget(context) == list);
	place = xuiTreeViewGetSelected(tree);
	list_focus = xuiListViewGetFocusIndex(list);
	place_focus = xuiTreeViewGetFocusIndex(tree);

	REQUIRE(xuiSetDefaultFont(context, second) == XUI_OK);
	CHECK(render(context, target, pinned ? first : second, "open default change", pinned ? NO_PAINT : ALL_TEXT));
	CHECK(xuiInputGetFont(name) == (pinned ? first : second) &&
		xuiInputGetFont(path) == (pinned ? first : second) &&
		xuiButtonGetFont(button) == (pinned ? first : second));
	CHECK(pinned ? xuiBreadcrumbGetItemRect(breadcrumb, 0).fW == crumb_width :
		xuiBreadcrumbGetItemRect(breadcrumb, 0).fW > crumb_width);
	CHECK(xuiFileDialogIsOpen(dialog) && strcmp(xuiFileDialogGetDirectory(dialog), SUB) == 0 &&
		xuiListViewGetSelected(list) == entry && xuiTreeViewGetSelected(tree) == place &&
		xuiListViewGetFocusIndex(list) == list_focus && xuiTreeViewGetFocusIndex(tree) == place_focus &&
		xuiGetFocusWidget(context) == list && strcmp(xuiInputGetText(name), FILE_A) == 0);
	CHECK(xuiSetDefaultFont(context, second) == XUI_OK);
	CHECK(render(context, target, pinned ? first : second, "unchanged default", NO_PAINT));
	if (!pinned) {
		float width = xuiBreadcrumbGetItemRect(breadcrumb, 0).fW;
		REQUIRE(xuiSetDefaultFont(context, third) == XUI_OK);
		CHECK(render(context, target, third, "same-metrics default change", ALL_TEXT));
		CHECK(xuiBreadcrumbGetItemRect(breadcrumb, 0).fW == width);
	}

	REQUIRE(xuiFileDialogSetOpen(dialog, 0) == XUI_OK);
	REQUIRE(apply_theme_font(context, second) == XUI_OK);
	reuse.pFont = third;
	CHECK(xuiFileDialogShow(context, &dialog, &reuse) == XUI_ERROR_INVALID_STATE &&
		dialog == original && !xuiFileDialogIsOpen(dialog));
	reuse.pFont = NULL;
	REQUIRE(xuiFileDialogShow(context, &dialog, &reuse) == XUI_OK && dialog == original);
	CHECK(render(context, target, pinned ? first : second, "reused after theme change", pinned ? REOPEN_TEXT : ALL_TEXT));
	CHECK(strcmp(xuiFileDialogGetDirectory(dialog), SUB) == 0 &&
		xuiFileDialogGetFileListWidget(dialog) == list && xuiFileDialogGetRootListWidget(dialog) == tree &&
		xuiFileDialogGetPathBreadcrumbWidget(dialog) == breadcrumb &&
		xuiListViewGetSelected(list) == entry && xuiTreeViewGetSelected(tree) == place &&
		xuiGetFocusWidget(context) == list && strcmp(xuiInputGetText(name), FILE_A) == 0);

	if (!pinned) {
		CHECK(apply_theme_font(context, first) == XUI_OK);
		CHECK(render(context, target, first, "open theme change", ALL_TEXT));
		CHECK(xuiBreadcrumbGetItemRect(breadcrumb, 0).fW == crumb_width);
		REQUIRE(xuiSetDefaultFont(context, NULL) == XUI_OK);
		CHECK(render(context, target, NULL, "no default", NO_PAINT) && xuiInputGetFont(name) == NULL);
		REQUIRE(xuiSetDefaultFont(context, first) == XUI_OK);
		CHECK(render(context, target, first, "restored default", ALL_TEXT));
		CHECK(xuiGetFocusWidget(context) == list && xuiListViewGetSelected(list) == entry);
	}
cleanup:
	if (dialog) CHECK(xuiFileDialogDestroyChecked(dialog) == XUI_OK);
}

static int font_drop(xui_proxy proxy, void* payload)
{
	(void)proxy;
	++**(int**)payload;
	return XUI_OK;
}

static void ownership(int pinned)
{
	xui_proxy proxy = NULL;
	xui_context context = NULL;
	xui_font font = NULL;
	xui_file_dialog dialog = NULL;
	int drops = 0;
	void* payload = NULL;
	const xui_context_desc_t context_desc = {.iSize = sizeof(context_desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = SUB};

	REQUIRE(xuiProxyXgeCreate(&proxy) == XUI_OK && proxy && xuiProxyIsOwned(proxy));
	REQUIRE(xuiCreateOwnedEx(proxy, &context_desc, &context) == XUI_OK && context);
	REQUIRE(xuiFontCreateOwned(proxy, sizeof(int*), font_drop, &font, &payload) == XUI_OK && font);
	*(int**)payload = &drops;
	REQUIRE(xuiSetDefaultFont(context, font) == XUI_OK);
	desc.pFont = pinned ? font : NULL;
	REQUIRE(xuiFileDialogCreate(context, &dialog, &desc) == XUI_OK && dialog);
	REQUIRE(xuiSetDefaultFont(context, NULL) == XUI_OK);
	REQUIRE(xuiFontReleaseChecked(font) == XUI_OK);
	font = NULL;
	CHECK(drops == (pinned ? 0 : 1));
cleanup:
	if (dialog) CHECK(xuiFileDialogDestroyChecked(dialog) == XUI_OK);
	if (font) CHECK(xuiFontReleaseChecked(font) == XUI_OK);
	if (context) CHECK(xuiDestroyChecked(context) == XUI_OK);
	if (proxy) CHECK(xuiProxyReleaseChecked(proxy) == XUI_OK);
	CHECK(drops == 1);
}

static int touch(const char* path)
{
	HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
	return file != INVALID_HANDLE_VALUE && CloseHandle(file);
}

int main(void)
{
	xui_test_proxy_state_t proxy;
	xui_context context = NULL;
	xui_widget root = NULL;
	xui_surface target = NULL;
	xui_font fonts[3] = {0};
	xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	int owned_fixture = 0;

	xuiTestProxyInit(&proxy);
	REQUIRE((owned_fixture = CreateDirectoryA(FIXTURE, NULL) != 0));
	REQUIRE(CreateDirectoryA(SUB, NULL) && touch(SUB "\\" FILE_A) && touch(SUB "\\" FILE_B));
	REQUIRE(xuiCreateEx(&desc, &context) == XUI_OK);
	base_draw = proxy.tProxy.drawText;
	proxy.tProxy.drawText = observe;
	REQUIRE(xuiSetProxy(context, &proxy.tProxy) == XUI_OK);
	REQUIRE(xuiSetViewportSize(context, 960, 700) == XUI_OK);
	REQUIRE(xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK);
	REQUIRE(xuiTestSurfaceCreate(&proxy, &target, 960, 700, XUI_SURFACE_USAGE_TARGET) == XUI_OK);
	for (int i = 0; i < 3; ++i)
		REQUIRE(proxy.tProxy.fontLoadMemory(&proxy.tProxy, &fonts[i], "font", 4,
			i == 0 ? 12 : 18, XUI_FONT_FORMAT_TTF) == XUI_OK && fonts[i]);
	texts[ROW] = FILE_B;
	texts[PLACE] = xuiTranslate(context, XUI_TR_FILE_THIS_PC);
	texts[CRUMB] = "font-subdir";
	texts[LABEL] = xuiTranslate(context, XUI_TR_FILE_PATH);
	texts[BUTTON] = xuiTranslate(context, XUI_TR_FILE_OPEN);
	texts[FILTER_TEXT] = FILTER;
	session(context, target, fonts[0], fonts[1], fonts[2], 0);
	session(context, target, fonts[0], fonts[1], fonts[2], 1);
	ownership(0);
	ownership(1);
cleanup:
	if (target) proxy.tProxy.surfaceDestroy(&proxy.tProxy, target);
	if (context) CHECK(xuiDestroyChecked(context) == XUI_OK);
	for (int i = 0; i < 3; ++i)
		if (fonts[i]) proxy.tProxy.fontDestroy(&proxy.tProxy, fonts[i]);
	if (owned_fixture) {
		DeleteFileA(SUB "\\" FILE_A);
		DeleteFileA(SUB "\\" FILE_B);
		RemoveDirectoryA(SUB);
		RemoveDirectoryA(FIXTURE);
	}
	printf("FileDialog default font: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
#else
int main(void)
{
	puts("FileDialog default font test requires Windows");
	return 0;
}
#endif
