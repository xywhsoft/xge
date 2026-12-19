#include "xui_test_recorder.h"
#include "xui_control_pixel_test.h"

enum { HEADER_HEIGHT = 24, ROW_HEIGHT = 24, COLUMN_WIDTH = 300 };

typedef struct table_probe_t {
	xui_widget table;
	xui_font headerFont, bodyFont;
	xui_rect_t header;
	int headerDraws, bodyDraws, counts, cells, merges;
} table_probe_t;

static table_probe_t probes[2];
static xui_draw_text_proc base_draw;

static int track_text(xui_test_hooks proxy, xui_draw_context draw, const xui_text_item_t* item,
	xui_rect_t rect, uint32_t color, uint32_t flags)
{
	const char* text = item->sText;
	if (text && (text[0] == 'H' || text[0] == 'B') && (text[1] == '0' || text[1] == '1') && !text[2]) {
		table_probe_t* p = &probes[text[1] - '0'];
		if (text[0] == 'H') { p->headerFont = item->pFont; ++p->headerDraws; }
		else { p->bodyFont = item->pFont; ++p->bodyDraws; }
	}
	return base_draw(proxy, draw, item, rect, color, flags);
}

static int count_rows(xui_widget widget, void* user)
{
	++((table_probe_t*)user)->counts;
	return 12;
}

static int read_cell(xui_widget widget, int row, int column, xui_table_view_cell_t* cell, void* user)
{
	++((table_probe_t*)user)->cells;
	cell->sText = user == &probes[0] ? "B0" : "B1";
	return XUI_OK;
}

static int read_merge(xui_widget widget, int row, int column, int* rows, int* columns, void* user)
{
	++((table_probe_t*)user)->merges;
	*rows = *columns = 1;
	return XUI_OK;
}

static int track_header(xui_widget widget, int column, const xui_table_view_column_t* desc, xui_draw_context draw,
	xui_rect_t rect, int state, void* user)
{
	((table_probe_t*)user)->header = rect;
	return 0;
}

static void reset_activity(void)
{
	for (int i = 0; i < 2; ++i) {
		xui_widget table = probes[i].table;
		probes[i] = (table_probe_t){.table = table};
	}
}

static void no_work(const table_probe_t* p)
{
	PIXEL_CHECK(!p->headerDraws && !p->bodyDraws && !p->header.fW);
	PIXEL_CHECK(!p->counts && !p->cells && !p->merges);
}

static void check_font(const table_probe_t* p, xui_font font)
{
	PIXEL_CHECK(p->headerDraws > 0 && p->headerFont == font);
	PIXEL_CHECK(p->bodyDraws > 0 && p->bodyFont == font);
}

static void render(pixel_fixture_t* f)
{
	PIXEL_CHECK(xuiRender(f->context, f->target, NULL, 0) == XUI_OK);
}

static xui_rect_t check_geometry(const table_probe_t* p)
{
	xui_rect_t host = xuiWidgetGetWorldRect(p->table);
	xui_rect_t actual = xuiWidgetGetWorldRect(xuiTableViewGetViewportWidget(p->table));
	xui_rect_t viewport = xuiTableViewGetViewportRect(p->table);
	xui_rect_t cell = {0};
	float x = 0, y = 0;
	int row = -1, column = -1;
	PIXEL_CHECK(viewport.fW > 0 && viewport.fH > 0);
	PIXEL_CHECK(viewport.fX == actual.fX - host.fX && viewport.fY == actual.fY - host.fY);
	PIXEL_CHECK(viewport.fW == actual.fW && viewport.fH == actual.fH);
	PIXEL_CHECK(p->header.fX == viewport.fX && p->header.fW == viewport.fW);
	PIXEL_CHECK(p->header.fY + p->header.fH == viewport.fY && p->header.fH == HEADER_HEIGHT);
	PIXEL_CHECK(xuiTableViewGetOffset(p->table, &x, &y) == XUI_OK);
	PIXEL_CHECK(xuiTableViewGetCellRect(p->table, 0, 0, &cell) == XUI_OK &&
		cell.fX == viewport.fX - x && cell.fY == viewport.fY - y && cell.fH == ROW_HEIGHT);
	PIXEL_CHECK(xuiTableViewGetItemAt(p->table, viewport.fX + 2, viewport.fY + 2, &row, &column) == XUI_OK &&
		row == (int)((y + 2) / ROW_HEIGHT) && column == 0);
	PIXEL_CHECK(xuiTableViewGetItemAt(p->table, viewport.fX + viewport.fW, viewport.fY + 2, &row, &column) == XUI_OK &&
		row == -1 && column == -1);
	return viewport;
}

static void click_header(pixel_fixture_t* f, xui_widget table, float x, float y, int sorts)
{
	xui_rect_t host = xuiWidgetGetWorldRect(table);
	int before = xuiTableViewGetSortCount(table);
	PIXEL_CHECK(xuiInputPointerDown(f->context, host.fX + x, host.fY + y,
		XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	PIXEL_CHECK(xuiInputPointerUp(f->context, host.fX + x, host.fY + y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK);
	PIXEL_CHECK(xuiDispatchPendingEvents(f->context) == XUI_OK);
	PIXEL_CHECK(xuiTableViewGetSortCount(table) == before + sorts);
}

int main(void)
{
	pixel_fixture_t f = {0};
	xui_font large = NULL;
	const xui_context_desc_t context = {.iSize = sizeof(context), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_test_hooks proxy = &f.proxy.hooks;
	xui_rect_t compact, full;
	const uint32_t paint = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;

	xuiTestRecorderInit(&f.proxy);
	base_draw = proxy->drawText;
	proxy->drawText = track_text;
	if (xuiCreateEx(&context, &f.context) != XUI_OK || xuiTestRecord(f.context, proxy) != XUI_OK ||
		xuiInputViewport(f.context, 640, 480) != XUI_OK ||
		proxy->fontLoadMemory(proxy, &f.font, "small", 5, 12, XUI_FONT_FORMAT_TTF) != XUI_OK ||
		proxy->fontLoadMemory(proxy, &large, "large", 5, 22, XUI_FONT_FORMAT_TTF) != XUI_OK ||
		xuiTestSurfaceCreate(&f.proxy, &f.target, 640, 480, XUI_SURFACE_USAGE_TARGET) != XUI_OK ||
		xuiWidgetCreate(f.context, &f.root) != XUI_OK ||
		xuiWidgetSetLayoutType(f.root, XUI_LAYOUT_MANUAL) != XUI_OK || xuiSetRootWidget(f.context, f.root) != XUI_OK) {
		PIXEL_CHECK(0 && "fixture initialization");
		goto cleanup;
	}
	for (int i = 0; i < 2; ++i) {
		table_probe_t* p = &probes[i];
		const xui_table_view_column_t column = {.sTitle = i ? "H1" : "H0", .fWidth = COLUMN_WIDTH};
		const xui_table_view_desc_t table = {.iSize = sizeof(table), .arrColumns = &column, .iColumnCount = 1,
			.onCount = count_rows, .onCell = read_cell, .pAdapterUser = p, .pFont = i ? f.font : NULL,
			.fDefaultRowHeight = ROW_HEIGHT, .fHeaderHeight = HEADER_HEIGHT, .iScrollbarMode = XUI_SCROLLBAR_MODE_COMPACT};
		if (xuiTableViewCreate(f.context, &p->table, &table) != XUI_OK ||
			xuiWidgetAddChild(f.root, p->table) != XUI_OK ||
			xuiWidgetSetRect(p->table, (xui_rect_t){20 + i * 220, 32, 180, 120}) != XUI_OK ||
			xuiTableViewSetMergeProvider(p->table, read_merge, p) != XUI_OK ||
			xuiTableViewSetHeaderRenderer(p->table, track_header, p) != XUI_OK) {
			PIXEL_CHECK(0 && "table initialization");
			goto cleanup;
		}
	}

	puts("cold and idle caches");
	render(&f);
	PIXEL_CHECK(probes[0].header.fW > 0 && !probes[0].headerDraws && !probes[0].bodyDraws);
	check_font(&probes[1], f.font);
	compact = check_geometry(&probes[0]);
	reset_activity();
	render(&f);
	no_work(&probes[0]);
	no_work(&probes[1]);

	for (int i = 0; i < 3; ++i) {
		xui_font font = i == 0 ? f.font : i == 1 ? large : NULL;
		printf("Context font: %s\n", i == 0 ? "late install" : i == 1 ? "replacement" : "clear");
		reset_activity();
		PIXEL_CHECK(xuiSetDefaultFont(f.context, font) == XUI_OK);
		PIXEL_CHECK((xuiWidgetGetDirtyFlags(probes[0].table) & paint) == paint);
		PIXEL_CHECK((xuiWidgetGetDirtyFlags(probes[1].table) & paint) == 0);
		PIXEL_CHECK(xuiLayout(f.context) == XUI_OK);
		PIXEL_CHECK(!probes[0].counts && !probes[0].cells && !probes[0].merges);
		render(&f);
		if (font) check_font(&probes[0], font);
		else PIXEL_CHECK(probes[0].header.fW > 0 && !probes[0].headerDraws && !probes[0].bodyDraws);
		printf("  header draws=%d body draws=%d count=%d cells=%d merge=%d\n", probes[0].headerDraws,
			probes[0].bodyDraws, probes[0].counts, probes[0].cells, probes[0].merges);
		/* A warm index reads each visible cell and its span once, with no index rebuild. */
		PIXEL_CHECK(probes[0].counts == 1 && probes[0].cells > 0 && probes[0].merges == probes[0].cells);
		no_work(&probes[1]);
		reset_activity();
		render(&f);
		no_work(&probes[0]);
		no_work(&probes[1]);
	}

	puts("scrollbar reservation with no offset change");
	PIXEL_CHECK(xuiTableViewSetScrollbarMode(probes[0].table, XUI_SCROLLBAR_MODE_FULL) == XUI_OK);
	render(&f);
	full = check_geometry(&probes[0]);
	printf("  compact width=%d full width=%d painted header width=%d\n", compact.fW, full.fW, probes[0].header.fW);
	PIXEL_CHECK(full.fW < compact.fW);
	no_work(&probes[1]);

	puts("padded and scrolled geometry");
	reset_activity();
	PIXEL_CHECK(xuiWidgetSetPadding(probes[0].table, (xui_thickness_t){9, 13, 7, 5}) == XUI_OK);
	PIXEL_CHECK(xuiLayout(f.context) == XUI_OK);
	PIXEL_CHECK(xuiTableViewSetOffset(probes[0].table, 31, 31) == XUI_OK);
	render(&f);
	full = check_geometry(&probes[0]);
	printf("  viewport top=%d painted header bottom=%d\n", full.fY, probes[0].header.fY + probes[0].header.fH);
	click_header(&f, probes[0].table, full.fX + 5, full.fY - 2, 1);
	click_header(&f, probes[0].table, full.fX + full.fW + 2, full.fY - 2, 0);

cleanup:
	pixel_cleanup(&f);
	if (large) proxy->fontDestroy(proxy, large);
	return pixel_result("table_view_default_font");
}
