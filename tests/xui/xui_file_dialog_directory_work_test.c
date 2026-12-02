#include "xui_control_pixel_test.h"

#include <windows.h>

enum { WIDTH = 960, HEIGHT = 700, SMALL = 64, LARGE = 4096, ROW_DRAW_LIMIT = 32 };
typedef struct fixture_t {
	char path[128];
	int count, has_folder, live;
} fixture_t;

static xui_draw_text_proc original_draw;
static int row_draws, saw_last;
static const char* last_name;

static int draw_text(xui_proxy proxy, xui_draw_context target, const xui_text_item_t* item,
	xui_rect_t rect, uint32_t color, uint32_t flags)
{
	if (item && item->sText && (item->iTextSize < 0 || item->iTextSize >= 6) && !strncmp(item->sText, "entry-", 6)) {
		++row_draws;
		if (last_name && (item->iTextSize < 0 ? !strcmp(item->sText, last_name) :
			(size_t)item->iTextSize == strlen(last_name) && !memcmp(item->sText, last_name, (size_t)item->iTextSize))) saw_last = 1;
	}
	return original_draw(proxy, target, item, rect, color, flags);
}

static int work_init(pixel_fixture_t* f)
{
	const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xuiTestProxyInit(&f->proxy);
	original_draw = f->proxy.tProxy.drawText;
	f->proxy.tProxy.drawText = draw_text;
	return xuiCreateEx(&desc, &f->context) == XUI_OK && xuiSetProxy(f->context, &f->proxy.tProxy) == XUI_OK &&
		xuiSetViewportSize(f->context, WIDTH, HEIGHT) == XUI_OK &&
		xuiWidgetCreate(f->context, &f->root) == XUI_OK && xuiSetRootWidget(f->context, f->root) == XUI_OK &&
		xuiTestSurfaceCreate(&f->proxy, &f->target, WIDTH, HEIGHT, XUI_SURFACE_USAGE_TARGET) == XUI_OK &&
		f->proxy.tProxy.fontLoadMemory(&f->proxy.tProxy, &f->font, "fixture", 7, 16, XUI_FONT_FORMAT_TTF) == XUI_OK &&
		xuiSetDefaultFont(f->context, f->font) == XUI_OK;
}

static void entry_name(char* name, size_t size, int index)
{
	snprintf(name, size, "entry-%05d.%s", index, index % 2 ? "bin" : "TXT");
}

static int create_fixture(fixture_t* fixture, int count)
{
	char path[192], name[48];
	snprintf(fixture->path, sizeof(fixture->path), "xui-directory-work-%lu-%d", GetCurrentProcessId(), count);
	if (!CreateDirectoryA(fixture->path, NULL)) return 0;
	fixture->live = 1;
	snprintf(path, sizeof(path), "%s\\first-folder", fixture->path);
	if (!CreateDirectoryA(path, NULL)) return 0;
	fixture->has_folder = 1;
	for (int i = 0; i < count; ++i) {
		entry_name(name, sizeof(name), i);
		snprintf(path, sizeof(path), "%s\\%s", fixture->path, name);
		HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
		if (file == INVALID_HANDLE_VALUE) return 0;
		++fixture->count;
		if (!CloseHandle(file)) return 0;
	}
	return 1;
}

static void remove_fixture(const fixture_t* fixture)
{
	char path[192], name[48];
	int removed = 1;
	if (!fixture->live) return;
	for (int i = 0; i < fixture->count; ++i) {
		entry_name(name, sizeof(name), i);
		snprintf(path, sizeof(path), "%s\\%s", fixture->path, name);
		if (!DeleteFileA(path)) removed = 0;
	}
	if (fixture->has_folder) {
		snprintf(path, sizeof(path), "%s\\first-folder", fixture->path);
		if (!RemoveDirectoryA(path)) removed = 0;
	}
	PIXEL_CHECK(RemoveDirectoryA(fixture->path) && removed);
}

#define REQUIRE(expr) do { int ok = !!(expr); PIXEL_CHECK(ok && #expr); if (!ok) goto done; } while (0)

static int check_directory(const fixture_t* folder)
{
	pixel_fixture_t f = {0};
	xui_file_dialog dialog = NULL;
	const xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = folder->path,
		.iMode = XUI_FILE_DIALOG_MODE_OPEN_FILE, .sFilter = "Text|*.txt"};
	const xui_rect_i_t full = {0, 0, WIDTH, HEIGHT};
	char expected[48];
	int before_scroll = -1;
	const int entries = folder->count / 2 + 1;
	REQUIRE(work_init(&f));
	REQUIRE(xuiFileDialogCreate(f.context, &dialog, &desc) == XUI_OK);
	REQUIRE(xuiFileDialogSetOpen(dialog, 1) == XUI_OK && xuiLayout(f.context) == XUI_OK);
	REQUIRE(xuiFileDialogGetEntryCount(dialog) == entries &&
		!strcmp(xuiFileDialogGetEntryName(dialog, 0), "first-folder"));
	for (int i = 1; i < entries; ++i) {
		entry_name(expected, sizeof(expected), 2 * (i - 1));
		const char* name = xuiFileDialogGetEntryName(dialog, i);
		const char* path = xuiFileDialogGetEntryPath(dialog, i);
		REQUIRE(name && path && !strcmp(name, expected) && GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES);
	}
	REQUIRE(xuiFileDialogRefresh(dialog) == XUI_OK && xuiFileDialogGetEntryCount(dialog) == entries);
	row_draws = saw_last = 0;
	last_name = expected;
	REQUIRE(xuiRender(f.context, f.target, &full, 1) == XUI_OK);
	before_scroll = row_draws;
	PIXEL_CHECK(before_scroll > 0 && before_scroll <= ROW_DRAW_LIMIT && !saw_last);
	row_draws = 0;
	for (int i = 0; i < 5; ++i) {
		REQUIRE(xuiUpdate(f.context, 0.016f) == XUI_OK && xuiRender(f.context, f.target, NULL, 0) == XUI_OK);
	}
	const int warm_draws = row_draws;
	PIXEL_CHECK(warm_draws == 0);
	REQUIRE(xuiListViewEnsureVisible(xuiFileDialogGetFileListWidget(dialog), entries - 1) == XUI_OK);
	row_draws = saw_last = 0;
	REQUIRE(xuiRender(f.context, f.target, &full, 1) == XUI_OK);
	PIXEL_CHECK(saw_last && row_draws > 0 && row_draws <= ROW_DRAW_LIMIT);
	printf("FileDialog directory: files=%d listed=%d top_row_draws=%d warm_row_draws=%d bottom_row_draws=%d\n",
		folder->count, entries, before_scroll, warm_draws, row_draws);
done:
	last_name = NULL;
	if (dialog) PIXEL_CHECK(xuiFileDialogDestroyChecked(dialog) == XUI_OK);
	pixel_cleanup(&f);
	return before_scroll;
}

int main(void)
{
	fixture_t small = {0}, large = {0};
	int small_draws, large_draws;
	REQUIRE(create_fixture(&small, SMALL) && create_fixture(&large, LARGE));
	small_draws = check_directory(&small);
	large_draws = check_directory(&large);
	PIXEL_CHECK(small_draws > 0 && small_draws == large_draws);
done:
	remove_fixture(&large);
	remove_fixture(&small);
	return pixel_result("FileDialog directory work");
}
