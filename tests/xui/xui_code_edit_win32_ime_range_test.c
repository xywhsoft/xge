#include "xge.h"
#include "xui.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

enum { WIDTH = 360, HEIGHT = 310, START = 3, END = 7 };
static const char initial[] = "tope\xCC\x81\nline line line line line\nlast";
static const char committed[] = "topXline line line line line\nlast";
static const char typed[] = "tope\xCC\x81\nline line line line line\nZ";
static const char inserted[] = "topZe\xCC\x81\nline line line line line\nlast";
enum { LAST_END = sizeof(initial) - 1, LAST_START = LAST_END - 4 };
enum { ACCEPT, REJECT, CONSUME, REDIRECT, SHRINK };

typedef struct {
	HWND window;
	xui_context context;
	xui_widget edit;
	xui_widget replacement;
	xui_code_document document;
	xui_code_selection_model selection;
	int action, previews, commits, preview_ok, committed_ok, replacement_end;
	int observed, rebound_observed, observer_caret_ok, reentrant_edit, rebind_status;
	int destroy_observed, destroy_status;
	int same_version, replacement_focus;
} fixture;

static int checks, failures, setup_failed, ran;
static unsigned char reference[HEIGHT][WIDTH][4], pixels[HEIGHT][WIDTH][4];

#define OK(expr) ((expr) == XUI_OK)
#define CHECK(expr) do { ++checks; if (!(expr)) { ++failures; \
	fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); \
} else printf("PASS line %d: %s\n", __LINE__, #expr); } while (0)
#define REQUIRE(expr) do { if (!(expr)) { setup_failed = 1; \
	fprintf(stderr, "SETUP line %d: %s\n", __LINE__, #expr); goto cleanup; } } while (0)

static int selection_is(xui_code_selection_model selection, int index, int anchor, int caret)
{
	xui_code_selection_t state = {0};
	return OK(xuiCodeSelectionGetAt(selection, index, &state)) &&
		state.iAnchorOffset == anchor && state.iCaretOffset == caret;
}

static int original_selection(const fixture* f)
{
	return xuiCodeSelectionGetCount(f->selection) == 2 &&
		selection_is(f->selection, 0, LAST_END, LAST_START) && selection_is(f->selection, 1, 2, 1);
}

static int input(xui_widget widget, const xui_code_input_event_t* event,
	xui_code_input_response_t* response, void* user)
{
	(void)widget;
	fixture* f = user;
	if (event->iSource != XUI_CODE_INPUT_SOURCE_IME) return XUI_OK;
	if (event->iPhase == XUI_CODE_INPUT_PREVIEW) {
		++f->previews;
		f->preview_ok = event->tReplacedRange.iStart == START && event->tReplacedRange.iEnd == f->replacement_end &&
			event->tSelectionBefore.iAnchorOffset == LAST_END &&
			event->tSelectionBefore.iCaretOffset == LAST_START && original_selection(f);
		if (f->action == REJECT) return XUI_ERROR_BACKEND_FAILED;
		if (f->action == CONSUME) return xuiCodeInputResponseSetFlags(response, XUI_CODE_INPUT_ACTION_CONSUME);
		if (f->action == REDIRECT) return xuiCodeInputResponseSetSelection(response, LAST_END, LAST_START);
		if (f->action == SHRINK) {
			const xui_code_text_edit_t edit = {.iSize = sizeof(edit), .tRange = {0, LAST_END}, .sText = "a"};
			return xuiCodeInputResponseSetEdits(response, &edit, 1);
		}
	} else if (event->iPhase == XUI_CODE_INPUT_COMMITTED) {
		const int at = f->action == REDIRECT ? LAST_START : START;
		++f->commits;
		f->committed_ok = event->tInsertedRange.iStart == at && event->tInsertedRange.iEnd == at + 1 &&
			event->tSelectionAfter.iAnchorOffset == at + 1 && event->tSelectionAfter.iCaretOffset == at + 1;
	}
	return XUI_OK;
}

static void rebound_observer(xui_code_document document, xui_code_range_t range, uint32_t version, void* user)
{
	(void)document;
	(void)range;
	(void)version;
	++((fixture*)user)->rebound_observed;
}

static void rebind_observer(xui_code_document document, xui_code_range_t range, uint32_t version, void* user)
{
	(void)range;
	(void)version;
	fixture* f = user;
	++f->observed;
	f->observer_caret_ok = selection_is(f->selection, 0, START + 1, START + 1);
	f->reentrant_edit = xuiCodeDocumentReplace(document, 0, 0, "wrong");
	f->rebind_status = xuiCodeEditSetDocumentChangeCallbackOwned(f->edit, rebound_observer, f, NULL);
}

static void destroy_observer(xui_code_document document, xui_code_range_t range, uint32_t version, void* user)
{
	(void)document;
	(void)range;
	(void)version;
	fixture* f = user;
	++f->destroy_observed;
	f->destroy_status = xuiWidgetDestroyChecked(f->edit);
}

static int replace_editor_in_preview(xui_widget widget, const xui_code_input_event_t* event,
	xui_code_input_action_t* action, void* user)
{
	(void)action;
	fixture* f = user;
	if (event->iSource != XUI_CODE_INPUT_SOURCE_IME) return XUI_OK;
	if (event->iPhase == XUI_CODE_INPUT_COMMITTED) { ++f->commits; return XUI_OK; }
	++f->previews;
	xui_code_document replacement = xuiCodeEditGetDocument(f->replacement);
	f->same_version = event->pDocument == f->document && replacement != event->pDocument &&
		event->iDocumentVersion == xuiCodeDocumentGetVersion(replacement);
	f->destroy_status = xuiWidgetDestroyChecked(widget);
	f->replacement_focus = xuiSetFocusWidget(f->context, f->replacement);
	return XUI_OK;
}

static int pump(const fixture* f)
{
	return OK(xuiProxyXgePumpInputRect(f->context, (xui_rect_t){0, 0, WIDTH, HEIGHT})) &&
		OK(xuiDispatchPendingEvents(f->context));
}

static int post_ime(const fixture* f, int type, const char* text, int start, int end)
{
	const int size = (int)strlen(text);
	const xge_input_event_t event = {.iSize = sizeof(event), .iType = type,
		.sText = text, .iTextSize = size, .iCursor = size, .iSelectStart = size, .iSelectEnd = size,
		.bReplacementRange = start >= 0, .iReplacementStart = start, .iReplacementEnd = end};
	return xgeInputEventPost(&event) == XGE_OK && pump(f);
}

static int reset(fixture* f, int action)
{
	const xui_code_selection_t secondary = {.iSize = sizeof(secondary), .iAnchorOffset = 2, .iCaretOffset = 1};
	f->action = action;
	f->replacement_end = END;
	f->previews = f->commits = f->preview_ok = f->committed_ok = 0;
	return OK(xuiCodeEditSetText(f->edit, initial)) &&
		OK(xuiEditSetSelection(f->edit, LAST_END, LAST_START)) &&
		OK(xuiCodeSelectionAdd(f->selection, &secondary)) && original_selection(f);
}

static int render(xui_proxy proxy, xui_context context, xui_surface image,
	unsigned char out[HEIGHT][WIDTH][4])
{
	const xui_rect_i_t full = {0, 0, WIDTH, HEIGHT};
	return OK(proxy->surfaceClear(proxy, image, XUI_COLOR_WHITE)) &&
		OK(xuiRender(context, image, &full, 1)) &&
		OK(proxy->surfaceReadRGBA(proxy, image, &out[0][0][0], WIDTH * 4));
}

static int pixel_delta(int bottom)
{
	int count = 0;
	/* Exclude the original caret on the final line. */
	for (int y = 0; y < bottom; ++y) {
		for (int x = 0; x < WIDTH; ++x) count += memcmp(pixels[y][x], reference[y][x], 4) != 0;
	}
	return count;
}

static int text_is(const fixture* f, const char* expected)
{
	const char* actual = xuiCodeEditGetText(f->edit);
	return actual != NULL && strcmp(actual, expected) == 0;
}

static int frame(void* user)
{
	const xui_context_desc_t options = {.iSize = sizeof(options), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_surface_desc_t surface = {.iWidth = WIDTH, .iHeight = HEIGHT, .iKind = XUI_SURFACE_KIND_TEXTURE,
		.iFormat = XUI_SURFACE_FORMAT_RGBA8, .iFlags = XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	xui_code_edit_desc_t desc = {.iSize = sizeof(desc), .sText = initial};
	xui_proxy_t proxy = xuiProxyXge();
	xui_surface image = NULL;
	xui_widget root = NULL;
	xui_font font = NULL;
	fixture f = {.window = (HWND)xgePlatformNativeHandle()};
	REQUIRE(IsWindow(f.window));
	ShowWindow(f.window, SW_HIDE);
	REQUIRE(!IsWindowVisible(f.window) && proxy.surfaceReadRGBA &&
		OK(proxy.fontLoadFile(&proxy, &font, user, 16.0f, XUI_FONT_FORMAT_TTF)) &&
		OK(proxy.surfaceCreate(&proxy, &image, &surface)) && OK(xuiCreateEx(&options, &f.context)) &&
		OK(xuiSetProxy(f.context, &proxy)) && OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) &&
		OK(xuiWidgetCreate(f.context, &root)) && OK(xuiSetRootWidget(f.context, root)) &&
		OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL)));
	desc.pFont = font;
	REQUIRE(OK(xuiCodeEditCreate(f.context, &f.edit, &desc)) && OK(xuiWidgetAddChild(root, f.edit)) &&
		OK(xuiWidgetSetRect(f.edit, (xui_rect_t){20, 18, 196, 250})) && OK(xuiLayout(f.context)) &&
		OK(xuiSetFocusWidget(f.context, f.edit)) && pump(&f));
	f.document = xuiCodeEditGetDocument(f.edit);
	f.selection = xuiCodeEditGetSelection(f.edit);
	REQUIRE(f.document && f.selection && OK(xuiCodeEditSetInputHandlerOwned(f.edit, input, &f, NULL)));
	ran = 1;
	int first_bottom = 0;
	for (int wrap = 0; wrap < 2; ++wrap) {
		printf("wrap=%d\n", wrap);
		REQUIRE(OK(xuiCodeEditSetWordWrap(f.edit, wrap)) && reset(&f, REJECT) &&
			OK(xuiLayout(f.context)) && render(&proxy, f.context, image, reference));
		xui_rect_t last;
		REQUIRE(OK(xuiCodeEditGetOffsetRect(f.edit, LAST_START, &last)) && last.fY > 20 && last.fY < HEIGHT);
		if (!wrap) first_bottom = last.fY;
		else REQUIRE(last.fY > first_bottom);
		const uint64_t version = xuiCodeDocumentGetVersion(f.document);
		REQUIRE(post_ime(&f, XGE_EVENT_IME_UPDATE, "WWWW", START, END) &&
			render(&proxy, f.context, image, pixels));
		const int preedit = pixel_delta(last.fY - 2);
		CHECK(preedit > 0 && text_is(&f, initial) && original_selection(&f));
		REQUIRE(post_ime(&f, XGE_EVENT_IME_COMMIT, "X", START, END) &&
			post_ime(&f, XGE_EVENT_IME_END, "", -1, -1) && render(&proxy, f.context, image, pixels));
		const int rejected = pixel_delta(last.fY - 2);
		printf("pixel delta: preedit=%d rejected=%d\n", preedit, rejected);
		CHECK(rejected == 0);
		CHECK(f.previews == 1 && f.preview_ok && f.commits == 0);
		CHECK(text_is(&f, initial) && xuiCodeDocumentGetVersion(f.document) == version &&
			!xuiCodeDocumentCanUndo(f.document) && !xuiCodeDocumentCanRedo(f.document));
		CHECK(original_selection(&f));
		SendMessageW(f.window, WM_CHAR, 'Z', 1);
		REQUIRE(pump(&f));
		CHECK(text_is(&f, typed));

		REQUIRE(reset(&f, REJECT) && post_ime(&f, XGE_EVENT_IME_COMMIT, "X", START, END));
		CHECK(f.previews == 1 && f.preview_ok && f.commits == 0 && original_selection(&f) && text_is(&f, initial));

		REQUIRE(reset(&f, CONSUME) && render(&proxy, f.context, image, reference) &&
			post_ime(&f, XGE_EVENT_IME_UPDATE, "WWWW", START, END) && render(&proxy, f.context, image, pixels));
		REQUIRE(post_ime(&f, XGE_EVENT_IME_COMMIT, "X", -1, -1) && render(&proxy, f.context, image, pixels));
		CHECK(f.previews == 1 && f.preview_ok && f.commits == 0 && original_selection(&f) && text_is(&f, initial));
		CHECK(pixel_delta(last.fY - 2) == 0);

		REQUIRE(reset(&f, ACCEPT));
		if (wrap) REQUIRE(post_ime(&f, XGE_EVENT_IME_UPDATE, "WWWW", START, END));
		/* A commit without preedit clamps the boundary before the combining mark. */
		REQUIRE(post_ime(&f, XGE_EVENT_IME_COMMIT, "X", wrap ? -1 : START + 1, wrap ? -1 : END));
		CHECK(f.previews == 1 && f.preview_ok && f.commits == 1 && f.committed_ok);
		CHECK(text_is(&f, committed) && xuiCodeSelectionGetCount(f.selection) == 1 &&
			selection_is(f.selection, 0, START + 1, START + 1));
		CHECK(OK(xuiEditUndo(f.edit)) && text_is(&f, initial) && !xuiCodeDocumentCanUndo(f.document));
		CHECK(OK(xuiEditRedo(f.edit)) && text_is(&f, committed) && !xuiCodeDocumentCanRedo(f.document));

		REQUIRE(reset(&f, REDIRECT) && post_ime(&f, XGE_EVENT_IME_COMMIT, "Z", START, END));
		CHECK(f.previews == 1 && f.preview_ok && f.commits == 1 && f.committed_ok && text_is(&f, typed));

		REQUIRE(reset(&f, SHRINK) && post_ime(&f, XGE_EVENT_IME_COMMIT, "X", START, END));
		CHECK(f.previews == 1 && f.preview_ok && f.commits == 1 && text_is(&f, "aX") &&
			selection_is(f.selection, 0, 2, 2));
		CHECK(OK(xuiEditUndo(f.edit)) && text_is(&f, initial) && !xuiCodeDocumentCanUndo(f.document));

		REQUIRE(reset(&f, ACCEPT));
		f.replacement_end = START;
		const xui_ime_composition_t bad = {.iSize = sizeof(bad), .sText = "Z", .iTextSize = 1,
			.bReplacementRange = 1, .iReplacementStart = START + 2, .iReplacementEnd = START - 1};
		CHECK(xuiInputImeCompositionEx(f.context, &bad) == XUI_ERROR_INVALID_ARGUMENT && pump(&f) &&
			!f.previews && !f.commits && original_selection(&f) && text_is(&f, initial));
		/* An ordered zero-width range inside a UTF-8 sequence lands before the whole grapheme. */
		REQUIRE(post_ime(&f, XGE_EVENT_IME_COMMIT, "Z", START + 2, START + 2));
		CHECK(f.previews == 1 && f.preview_ok && f.commits == 1 && f.committed_ok && text_is(&f, inserted));
	}

	REQUIRE(reset(&f, ACCEPT) && OK(xuiCodeEditSetDocumentChangeCallbackOwned(f.edit, rebind_observer, &f, NULL)) &&
		post_ime(&f, XGE_EVENT_IME_COMMIT, "X", START, END));
	CHECK(f.observed == 1 && f.rebound_observed == 0 && f.observer_caret_ok &&
		f.reentrant_edit == XUI_ERROR_BUSY && f.rebind_status == XUI_OK && text_is(&f, committed));
	REQUIRE(post_ime(&f, XGE_EVENT_IME_COMMIT, "Y", START + 1, START + 1));
	CHECK(f.observed == 1 && f.rebound_observed == 1 && text_is(&f, "topXYline line line line line\nlast"));

	REQUIRE(OK(xuiCodeEditSetDocumentChangeCallbackOwned(f.edit, destroy_observer, &f, NULL)) &&
		post_ime(&f, XGE_EVENT_IME_UPDATE, "WW", START, START + 1) &&
		post_ime(&f, XGE_EVENT_IME_COMMIT, "Z", -1, -1));
	CHECK(f.destroy_observed == 1 && f.destroy_status == XUI_OK &&
		xuiWidgetGetChildCount(root) == 0 && xuiGetFocusWidget(f.context) == NULL);

	/* Documents cannot be rebound on a live CodeEdit. Replace the editor from
	 * a borrowed preview instead, using two distinct, equal-version documents. */
	REQUIRE(OK(xuiCodeEditCreate(f.context, &f.edit, &desc)));
	desc.sText = "replacement untouched";
	REQUIRE(OK(xuiCodeEditCreate(f.context, &f.replacement, &desc)) &&
		OK(xuiWidgetAddChild(root, f.edit)) && OK(xuiWidgetAddChild(root, f.replacement)) &&
		OK(xuiSetFocusWidget(f.context, f.edit)));
	f.document = xuiCodeEditGetDocument(f.edit);
	f.previews = f.commits = 0;
	f.destroy_status = f.replacement_focus = XUI_ERROR_INVALID_STATE;
	REQUIRE(OK(xuiCodeEditSetInputHandler(f.edit, replace_editor_in_preview, &f)) &&
		post_ime(&f, XGE_EVENT_IME_COMMIT, "Z", START, END));
	CHECK(f.previews == 1 && f.commits == 0 && f.same_version && f.destroy_status == XUI_OK &&
		f.replacement_focus == XUI_OK && xuiWidgetGetChildCount(root) == 1 &&
		xuiGetFocusWidget(f.context) == f.replacement);
	CHECK(strcmp(xuiCodeEditGetText(f.replacement), desc.sText) == 0 &&
		!xuiCodeDocumentCanUndo(xuiCodeEditGetDocument(f.replacement)));
cleanup:
	if (f.context && !OK(xuiDestroyChecked(f.context))) setup_failed = 1;
	if (image) proxy.surfaceDestroy(&proxy, image);
	if (font) proxy.fontDestroy(&proxy, font);
	xgeQuit();
	return XGE_OK;
}

int main(int argc, char** argv)
{
	char name[64], dll[MAX_PATH];
	const xge_desc_t desc = {.iWidth = WIDTH, .iHeight = HEIGHT, .iFlags = XGE_INIT_OFFSCREEN,
		.iRunMode = XGE_RUN_GAME_LOOP, .sTitle = "CodeEdit IME range"};
	if (argc != 2) return 2;
	setvbuf(stdout, NULL, _IONBF, 0);
	HMODULE module = GetModuleHandleW(L"xge.dll");
	DWORD length = module ? GetModuleFileNameA(module, dll, MAX_PATH) : 0;
	if (!length || length >= MAX_PATH) return 2;
	printf("Loaded DLL: %s\n", dll);
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	snprintf(name, sizeof(name), "XUI-CodeEdit-IME-Range-%lu", GetCurrentProcessId());
	HDESK desktop = CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (!desktop || !SetThreadDesktop(desktop)) {
		fprintf(stderr, "Private desktop unavailable (%lu)\n", GetLastError());
		if (desktop) CloseDesktop(desktop);
		return 2;
	}
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(frame, argv[1]);
		xgeUnit();
	}
	SetThreadDesktop(original);
	CloseDesktop(desktop);
	printf("CodeEdit Win32 IME range: %d/%d checks passed; ran=%d setup=%d status=%d\n",
		checks - failures, checks, ran, setup_failed, status);
	return status != XGE_OK || !ran || setup_failed ? 2 : failures != 0;
}
