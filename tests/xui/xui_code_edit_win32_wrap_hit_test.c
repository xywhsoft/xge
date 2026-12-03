#include "xge.h"
#include "xui.h"
#include "xui_test_proxy.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>

enum { WIDTH = 320, HEIGHT = 230, WRAP_OFFSET = 3 };

typedef struct fixture_t {
	HWND window;
	xui_context context;
	xui_widget editor;
	xui_font font;
	xui_test_proxy_state_t proxy;
} fixture_t;

static int failures, setup_failures, ran;

#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr) do { if (!(expr)) { ++failures; \
	fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); } } while (0)
#define REQUIRE(expr) do { if (!(expr)) { ++setup_failures; \
	fprintf(stderr, "SETUP line %d: %s\n", __LINE__, #expr); goto cleanup; } } while (0)

static int mouse(const fixture_t* f, UINT msg, WPARAM buttons, POINT point)
{
	SendMessageW(f->window, msg, buttons, MAKELPARAM(point.x, point.y));
	return OK(xuiProxyXgePumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(f->context));
}

static void selection(const fixture_t* f, const char* label, int anchor, int caret)
{
	xui_code_selection_t state = {0};
	CHECK(OK(xuiCodeSelectionGetState(xuiCodeEditGetSelection(f->editor), &state)));
	printf("%s: anchor=%d caret=%d (expected %d,%d)\n", label,
		state.iAnchorOffset, state.iCaretOffset, anchor, caret);
	CHECK(state.iAnchorOffset == anchor && state.iCaretOffset == caret);
}

static void caret_at(const fixture_t* f, const char* label, int x, int y)
{
	xui_rect_t caret = xuiEditGetCaretRect(f->editor);
	xui_rect_t world = xuiWidgetGetWorldRect(f->editor);
	caret.fX += world.fX;
	caret.fY += world.fY;
	printf("%s: caret=(%d,%d) expected=(%d,%d)\n", label, caret.fX, caret.fY, x, y);
	CHECK(caret.fX == x && caret.fY == y);
}

static xui_code_edit_text_hit_t hit(const fixture_t* f, const char* label, POINT point)
{
	xui_code_edit_text_hit_t result = {.iSize = sizeof(result)};
	CHECK(OK(xuiCodeEditHitTestText(f->editor, (float)point.x, (float)point.y, &result)));
	printf("%s: byte=%d cluster=[%d,%d) trailing=%d inside=%d row=%d char=(%d,%d,%d,%d)\n",
		label, result.iByteOffset, result.iClusterStart, result.iClusterEnd,
		result.bTrailing, result.bInsideText, result.iVisualLine,
		result.tCharacterRect.fX, result.tCharacterRect.fY,
		result.tCharacterRect.fW, result.tCharacterRect.fH);
	return result;
}

static void run(HWND window)
{
	fixture_t f = {.window = window};
	xui_widget root = NULL;
	xui_rect_t last_glyph, next_row, next_glyph, down_target, canonical;
	float scroll_y;
	xui_code_edit_desc_t desc = {.iSize = sizeof(desc),
		.sText = "ab-cdefghijklmnopqrstuvwxyz0123456789\nsecond logical line", .bWordWrap = 1};
	xuiTestProxyInit(&f.proxy);
	REQUIRE(OK(xuiCreate(&f.context)) && OK(xuiSetProxy(f.context, &f.proxy.tProxy)) &&
		OK(f.proxy.tProxy.fontLoadFile(&f.proxy.tProxy, &f.font, "test.ttf", 16.0f, 0)));
	desc.pFont = f.font;
	REQUIRE(OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) &&
		OK(xuiWidgetCreate(f.context, &root)) && OK(xuiSetRootWidget(f.context, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) &&
		OK(xuiCodeEditCreate(f.context, &f.editor, &desc)) && OK(xuiWidgetAddChild(root, f.editor)) &&
		OK(xuiWidgetSetRect(f.editor, (xui_rect_t){28, 19, 152, 150})) &&
		OK(xuiWidgetSetPadding(f.editor, (xui_thickness_t){7, 5, 9, 3})) && OK(xuiLayout(f.context)));
	REQUIRE(OK(xuiCodeEditGetOffsetRect(f.editor, WRAP_OFFSET - 1, &last_glyph)) &&
		OK(xuiCodeEditGetOffsetRect(f.editor, WRAP_OFFSET, &next_row)) &&
		OK(xuiCodeEditGetOffsetRect(f.editor, WRAP_OFFSET + 1, &next_glyph)) &&
		OK(xuiCodeEditGetOffsetRect(f.editor, WRAP_OFFSET * 2, &down_target)) &&
		last_glyph.fY + last_glyph.fH == next_row.fY && next_glyph.fY == next_row.fY &&
		down_target.fY == next_row.fY &&
		next_glyph.fX - next_row.fX >= 4);
	ran = 1;

	const int width = next_glyph.fX - next_row.fX;
	const int end_x = last_glyph.fX + width;
	REQUIRE(down_target.fX == end_x);
	const POINT trailing = {last_glyph.fX + width - 1, last_glyph.fY + last_glyph.fH / 2};
	const POINT blank = {last_glyph.fX + width * 5, trailing.y};
	const POINT next = {next_row.fX + 1, next_row.fY + next_row.fH / 2};
	const POINT drag_from = {next_glyph.fX, next.y};
	xui_code_edit_text_hit_t a = hit(&f, "trailing hyphen", trailing);
	CHECK(a.iByteOffset == WRAP_OFFSET && a.iClusterStart == WRAP_OFFSET - 1 &&
		a.iClusterEnd == WRAP_OFFSET && a.bTrailing && a.bInsideText && a.iVisualLine == 0);
	CHECK(a.tCharacterRect.fX == last_glyph.fX && a.tCharacterRect.fY == last_glyph.fY &&
		a.tCharacterRect.fW == width && a.tCharacterRect.fH == last_glyph.fH);
	a = hit(&f, "blank after hyphen", blank);
	CHECK(a.iByteOffset == WRAP_OFFSET && !a.bInsideText && a.iVisualLine == 0 &&
		a.tCharacterRect.fY == last_glyph.fY);
	a = hit(&f, "leading next row", next);
	CHECK(a.iByteOffset == WRAP_OFFSET && a.iClusterStart == WRAP_OFFSET &&
		a.iClusterEnd == WRAP_OFFSET + 1 && !a.bTrailing && a.bInsideText && a.iVisualLine == 1 &&
		a.tCharacterRect.fX == next_row.fX && a.tCharacterRect.fY == next_row.fY && a.tCharacterRect.fW == width);

	REQUIRE(mouse(&f, WM_LBUTTONDOWN, MK_LBUTTON, blank));
	selection(&f, "native blank click", WRAP_OFFSET, WRAP_OFFSET);
	caret_at(&f, "blank click stays on row end", end_x, last_glyph.fY);
	REQUIRE(mouse(&f, WM_LBUTTONUP, 0, blank));
	caret_at(&f, "released caret stays on row end", end_x, last_glyph.fY);
	CHECK(OK(xuiCodeEditGetOffsetRect(f.editor, WRAP_OFFSET, &canonical)) &&
		canonical.fX == next_row.fX && canonical.fY == next_row.fY);
	REQUIRE(OK(xuiInputKeyDown(f.context, XUI_KEY_DOWN, 0)) &&
		OK(xuiInputKeyUp(f.context, XUI_KEY_DOWN, 0)));
	selection(&f, "Down starts from the clicked row end", WRAP_OFFSET * 2, WRAP_OFFSET * 2);
	REQUIRE(mouse(&f, WM_LBUTTONDOWN, MK_LBUTTON, drag_from));
	selection(&f, "native next row click", WRAP_OFFSET + 1, WRAP_OFFSET + 1);
	REQUIRE(mouse(&f, WM_MOUSEMOVE, MK_LBUTTON, blank));
	selection(&f, "native drag to prior row blank", WRAP_OFFSET + 1, WRAP_OFFSET);
	caret_at(&f, "drag into prior row end", end_x, last_glyph.fY);
	REQUIRE(mouse(&f, WM_MOUSEMOVE, MK_LBUTTON, next));
	selection(&f, "native drag to next row start at same byte", WRAP_OFFSET + 1, WRAP_OFFSET);
	caret_at(&f, "drag back into next row start", next_row.fX, next_row.fY);
	REQUIRE(mouse(&f, WM_LBUTTONUP, 0, next));
	CHECK(xuiGetPointerCapture(f.context) == NULL);

	REQUIRE(mouse(&f, WM_LBUTTONDOWN, MK_LBUTTON, trailing) && mouse(&f, WM_LBUTTONUP, 0, trailing));
	selection(&f, "native trailing glyph click", WRAP_OFFSET, WRAP_OFFSET);
	caret_at(&f, "trailing glyph click stays on row end", end_x, last_glyph.fY);
	REQUIRE(OK(xuiEditSetSelection(f.editor, WRAP_OFFSET, WRAP_OFFSET)));
	caret_at(&f, "programmatic selection uses the default row", next_row.fX, next_row.fY);

	REQUIRE(OK(xuiWidgetSetRect(f.editor, (xui_rect_t){28, 19, 152, 27})) && OK(xuiLayout(f.context)) &&
		OK(xuiCodeEditSetScroll(f.editor, 0, 0)) &&
		OK(xuiCodeEditGetOffsetRect(f.editor, WRAP_OFFSET, &canonical)) && canonical.fY >= 19 + 27);
	REQUIRE(mouse(&f, WM_LBUTTONDOWN, MK_LBUTTON, blank) && mouse(&f, WM_LBUTTONUP, 0, blank));
	selection(&f, "native row-end click with continuation offscreen", WRAP_OFFSET, WRAP_OFFSET);
	CHECK(OK(xuiCodeEditGetScroll(f.editor, NULL, &scroll_y)));
	printf("row-end click with continuation offscreen: scrollY=%.1f (expected 0)\n", scroll_y);
	CHECK(scroll_y == 0.0f);

cleanup:
	if (f.context) CHECK(OK(xuiDestroyChecked(f.context)));
	if (f.font) f.proxy.tProxy.fontDestroy(&f.proxy.tProxy, f.font);
}

static int frame(void* user)
{
	(void)user;
	HWND window = (HWND)xgePlatformNativeHandle();
	if (window && IsWindow(window)) {
		ShowWindow(window, SW_HIDE);
		run(window);
	}
	xgeQuit();
	return XGE_OK;
}

int main(void)
{
	char name[64];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	snprintf(name, sizeof(name), "XUI-CodeEdit-WrapHit-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private Win32 desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	const xge_desc_t desc = {.iWidth = WIDTH, .iHeight = HEIGHT, .iFlags = XGE_INIT_OFFSCREEN,
		.iRunMode = XGE_RUN_GAME_LOOP, .sTitle = "CodeEdit wrap hit test"};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, NULL);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("CodeEdit Win32 wrap hit: failures=%d setup_failures=%d ran=%d status=%d\n",
		failures, setup_failures, ran, status);
	return status != XGE_OK || !ran || setup_failures ? 2 : failures != 0;
}
