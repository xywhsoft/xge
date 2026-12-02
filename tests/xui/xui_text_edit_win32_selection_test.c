#include "xge.h"
#include "xui.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

enum { WIDTH = 400, HEIGHT = 240, LINE_BYTES = 6 };
static const char rows[] =
	"row00\nrow01\nrow02\nrow03\nrow04\nrow05\nrow06\nrow07\nrow08\nrow09\nrow10\nrow11";
static const char wrapped[] =
	"first first first first first first first first first first first first first first  \r\nnext\nlast";

typedef struct {
	HWND host;
	xui_context context;
	xui_widget edit;
	int native;
} fixture;

typedef struct {
	int start, end;
	float x, y;
} selection;

static int checks, failures, setup_failed;

#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr, label) do { ++checks; if (!(expr)) { ++failures; \
	fprintf(stderr, "FAIL [%s]: %s\n", mode, label); \
} else { printf("PASS [%s]: %s\n", mode, label); } } while (0)
#define REQUIRE(expr) do { if (!(expr)) { setup_failed = 1; \
	fprintf(stderr, "TextEdit [%s] setup/dispatch:%d: %s\n", mode, __LINE__, #expr); goto cleanup; \
} } while (0)

static int pump(const fixture* f)
{
	return (!f->native || OK(xuiProxyXgePumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT}))) &&
		OK(xuiDispatchPendingEvents(f->context));
}

static int mouse(const fixture* f, UINT message, int x, int y)
{
	if (f->native) {
		SendMessageW(f->host, message, message == WM_LBUTTONUP ? 0 : MK_LBUTTON, MAKELPARAM(x, y));
	} else {
		int status;
		if (message == WM_LBUTTONDOWN)
			status = xuiInputPointerDown(f->context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
		else if (message == WM_MOUSEMOVE)
			status = xuiInputPointerMove(f->context, x, y, XUI_POINTER_BUTTON_LEFT);
		else
			status = xuiInputPointerUp(f->context, x, y, XUI_POINTER_BUTTON_LEFT, 0);
		if (!OK(status)) return 0;
	}
	return pump(f);
}

static int begin(const fixture* f, int x, int y)
{
	return mouse(f, WM_LBUTTONDOWN, x, y) && xuiGetPointerCapture(f->context) == f->edit &&
		(!f->native || GetCapture() == f->host) && xuiGetFocusWidget(f->context) == f->edit;
}

static int end(const fixture* f, int x, int y)
{
	return mouse(f, WM_LBUTTONUP, x, y) && xuiGetPointerCapture(f->context) == NULL &&
		(!f->native || GetCapture() == NULL);
}

static int sample(const fixture* f, selection* s)
{
	return OK(xuiTextEditGetSelection(f->edit, &s->start, &s->end)) &&
		OK(xuiTextEditGetScroll(f->edit, &s->x, &s->y));
}

static int bounds(const fixture* f, int start, int end_pos)
{
	selection s;
	if (!sample(f, &s)) return 0;
	if (s.start == start && s.end == end_pos) return 1;
	fprintf(stderr, "  selection=[%d,%d], expected=[%d,%d]\n", s.start, s.end, start, end_pos);
	return 0;
}

static int same(selection a, selection b)
{
	if (a.start == b.start && a.end == b.end && a.x == b.x && a.y == b.y) return 1;
	fprintf(stderr, "  selection=[%d,%d] scroll=(%.1f,%.1f), expected=[%d,%d] scroll=(%.1f,%.1f)\n",
		a.start, a.end, a.x, a.y, b.start, b.end, b.x, b.y);
	return 0;
}

static int reset(const fixture* f, float scroll)
{
	return OK(xuiTextEditSetSelection(f->edit, 0, 0)) && OK(xuiTextEditSetScroll(f->edit, 0, scroll)) && pump(f);
}

static void run(int native, const char* font_path)
{
	const char* mode = native ? "Win32" : "XUI queue";
	fixture f = {.host = xgePlatformNativeHandle(), .native = native};
	xui_proxy_t proxy = xuiProxyXge();
	xui_font font = NULL;
	xui_widget root = NULL;
	HWND other = NULL;
	const xui_context_desc_t context = {.iSize = sizeof(context), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_text_edit_desc_t edit = {.iSize = sizeof(edit), .sText = rows};

	REQUIRE(IsWindow(f.host));
	if (native) {
		other = CreateWindowW(L"STATIC", L"TextEdit capture owner", WS_POPUP, 0, 0, 32, 32,
			NULL, NULL, GetModuleHandleW(NULL), NULL);
		SetFocus(f.host);
		REQUIRE(other && GetFocus() == f.host);
	}
	REQUIRE(OK(proxy.fontLoadFile(&proxy, &font, font_path, 14.0f, XUI_FONT_FORMAT_TTF)));
	edit.pFont = font;
	REQUIRE(OK(xuiCreateEx(&context, &f.context)) && OK(xuiSetProxy(f.context, &proxy)) &&
		OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(f.context, &root)) &&
		OK(xuiSetRootWidget(f.context, root)) && OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)) &&
		OK(xuiTextEditCreate(f.context, &f.edit, &edit)) && OK(xuiWidgetAddChild(root, f.edit)) &&
		OK(xuiWidgetSetRect(f.edit, (xui_rect_t){23, 19, 190, 92})) &&
		OK(xuiTextEditSetLineNumbers(f.edit, 1, 36)) && OK(xuiLayout(f.context)) && reset(&f, 0));

	const xui_rect_t area = xuiTextEditGetTextRect(f.edit);
	const xui_rect_t world = xuiWidgetGetWorldRect(f.edit);
	const int line_height = xuiTextEditGetCursorRect(f.edit).fH + 4;
	const int y0 = world.fY + area.fY + line_height / 2;
	const int y1 = y0 + line_height, y2 = y1 + line_height;
	const int text = world.fX + area.fX, right = text + 100, gutter = text - 18;
	const int below = world.fY + area.fY + area.fH + line_height / 2;
	REQUIRE(line_height > 4 && y2 < world.fY + area.fY + area.fH && area.fW > 100);

	REQUIRE(begin(&f, right, y0) && end(&f, right, y0));
	CHECK(bounds(&f, LINE_BYTES - 1, LINE_BYTES - 1), "stationary text click does not extend selection");
	REQUIRE(reset(&f, 0) && begin(&f, text, y0) && end(&f, right, y2));
	CHECK(bounds(&f, 0, 3 * LINE_BYTES - 1), "text release without a move extends to the release point");
	REQUIRE(reset(&f, 0) && begin(&f, right, y2) && mouse(&f, WM_MOUSEMOVE, right, y1));
	CHECK(bounds(&f, 2 * LINE_BYTES - 1, 3 * LINE_BYTES - 1), "backward text drag updates before release");
	REQUIRE(end(&f, text, y0));
	CHECK(bounds(&f, 0, 3 * LINE_BYTES - 1), "backward text release supersedes the last move");

	REQUIRE(reset(&f, 0) && begin(&f, gutter, y1) && end(&f, gutter, y1));
	CHECK(bounds(&f, LINE_BYTES, 2 * LINE_BYTES), "stationary gutter click selects exactly one full line");
	REQUIRE(reset(&f, 0) && begin(&f, gutter, y2) && end(&f, gutter, y0));
	CHECK(bounds(&f, 0, 3 * LINE_BYTES), "backward gutter release includes the newline on the anchor line");

	for (int margin = 0; margin <= 1; ++margin) {
		selection moved, released;
		const int x = margin ? gutter : text;
		const int target = margin ? gutter : right;
		const float start_scroll = line_height + 3;
		REQUIRE(reset(&f, start_scroll) && begin(&f, x, y0) && mouse(&f, WM_MOUSEMOVE, target, below) &&
			sample(&f, &moved) && end(&f, target, below) && sample(&f, &released));
		CHECK(moved.y > start_scroll && moved.start == LINE_BYTES && moved.end >= 4 * LINE_BYTES,
			margin ? "gutter move scrolls and extends from the visible anchor line" :
				"text move scrolls and extends from the visible anchor line");
		CHECK(same(released, moved), margin ? "gutter up at the last move does not scroll twice" :
			"text up at the last move does not scroll twice");
		REQUIRE(reset(&f, start_scroll) && begin(&f, x, y0) && end(&f, target, below) && sample(&f, &released));
		CHECK(same(released, moved), margin ? "out-of-viewport gutter up matches the same drag move" :
			"out-of-viewport text up matches the same drag move");

		REQUIRE(reset(&f, 0) && begin(&f, x, y0));
		if (native) {
			SetCapture(other);
			REQUIRE(GetCapture() == other && pump(&f) && ReleaseCapture());
		} else {
			REQUIRE(OK(xuiReleasePointerCapture(f.context, f.edit)) && pump(&f));
		}
		REQUIRE(!xuiGetPointerCapture(f.context) && sample(&f, &moved) &&
			end(&f, target, below) && sample(&f, &released));
		CHECK(same(released, moved), margin ? "stale gutter up after capture loss changes nothing" :
			"stale text up after capture loss changes nothing");
	}
	CHECK(strcmp(xuiTextEditGetText(f.edit), rows) == 0 && !xuiTextEditCanUndo(f.edit),
		"range gestures neither edit the document nor create undo history");

	REQUIRE(OK(xuiTextEditSetText(f.edit, wrapped)) && OK(xuiTextEditSetWordWrap(f.edit, 1)) &&
		reset(&f, 0) && xuiTextEditGetLineCount(f.edit) >= 5);
	const int next = (int)(strchr(wrapped, '\n') - wrapped) + 1;
	REQUIRE(begin(&f, gutter, y1));
	CHECK(bounds(&f, 0, next), "gutter on a wrapped continuation selects the whole physical line");
	REQUIRE(end(&f, gutter, below + 3 * line_height));
	selection wrap_end;
	REQUIRE(sample(&f, &wrap_end));
	CHECK(wrap_end.y > 0 && bounds(&f, 0, (int)sizeof(wrapped) - 1),
		"gutter release from a wrapped continuation extends through the last physical line");

	REQUIRE(reset(&f, 0) && begin(&f, text, y0) && end(&f, text, y0));
	if (native) {
		SendMessageW(f.host, WM_CHAR, 'X', 1);
	} else {
		REQUIRE(OK(xuiInputText(f.context, 'X')));
	}
	REQUIRE(pump(&f) && reset(&f, 0) && begin(&f, gutter, y1) && end(&f, gutter, y1));
	const char* edited = xuiTextEditGetText(f.edit);
	CHECK(edited[0] == 'X' && strcmp(edited + 1, wrapped) == 0 && bounds(&f, 0, next + 1),
		"typing reflows the physical line without splitting its gutter selection");
	REQUIRE(OK(xuiTextEditUndo(f.edit)));
	CHECK(strcmp(xuiTextEditGetText(f.edit), wrapped) == 0, "undo restores the wrapped document");

	if (!native) {
		REQUIRE(OK(xuiTextEditSetWordWrap(f.edit, 0)) && OK(xuiTextEditSetText(f.edit, rows)) && reset(&f, 0) &&
			OK(xuiInputPointerDown(f.context, gutter, y0, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT)) &&
			OK(xuiInputPointerUp(f.context, gutter, y2, XUI_POINTER_BUTTON_LEFT, 0)) && pump(&f));
		CHECK(!xuiGetPointerCapture(f.context) && bounds(&f, 0, 3 * LINE_BYTES),
			"down and up queued together still use the release location and clear capture");
	}

cleanup:
	if (native && (GetCapture() == f.host || GetCapture() == other)) (void)ReleaseCapture();
	if (other) DestroyWindow(other);
	if (f.context && !OK(xuiDestroyChecked(f.context))) setup_failed = 1;
	if (font) proxy.fontDestroy(&proxy, font);
}

static int frame(void* user)
{
	const char* font_path = user;
	run(1, font_path);
	run(0, font_path);
	xgeQuit();
	return XGE_OK;
}

typedef struct {
	HDESK desktop;
	const char* font_path;
} run_options;

static DWORD WINAPI desktop_run(void* user)
{
	const run_options* options = user;
	const xge_desc_t desc = {.sTitle = "TextEdit Win32 selection", .iWidth = WIDTH, .iHeight = HEIGHT,
		.iFlags = XGE_INIT_OFFSCREEN, .iRunMode = XGE_RUN_GAME_LOOP};
	if (!SetThreadDesktop(options->desktop)) return 2;
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, (void*)options->font_path);
		xgeUnit();
	}
	printf("TextEdit selection: %d checks, %d failures; XGE status=%d\n", checks, failures, status);
	return status != XGE_OK || setup_failed ? 2 : failures != 0;
}

int main(int argc, char** argv)
{
	char name[64], dll[MAX_PATH];
	setvbuf(stdout, NULL, _IONBF, 0);
	HMODULE module = GetModuleHandleW(L"xge.dll");
	DWORD length = module ? GetModuleFileNameA(module, dll, MAX_PATH) : 0;
	if (!length || length >= MAX_PATH) return 2;
	printf("Loaded DLL: %s\n", dll);
	snprintf(name, sizeof(name), "XUI-TextEdit-Selection-%lu", GetCurrentProcessId());
	run_options options = {.desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL),
		.font_path = argc > 1 ? argv[1] : "res/xui/document_web/fonts/KaTeX_Typewriter-Regular.ttf"};
	if (!options.desktop) {
		fprintf(stderr, "Creating private Win32 desktop failed (%lu)\n", GetLastError());
		return 2;
	}
	HANDLE thread = CreateThread(NULL, 0, desktop_run, &options, 0, NULL);
	DWORD exit_code = 2;
	if (!thread || WaitForSingleObject(thread, 30000u) != WAIT_OBJECT_0 || !GetExitCodeThread(thread, &exit_code)) {
		fprintf(stderr, "Running private Win32 window thread failed (%lu)\n", GetLastError());
		return 2;
	}
	CloseHandle(thread);
	if (!CloseDesktop(options.desktop) && GetLastError() != ERROR_BUSY) return 2;
	return (int)exit_code;
}
