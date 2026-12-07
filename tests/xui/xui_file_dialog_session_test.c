#include "xge.h"
#include "xui.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define FIXTURE "file_dialog_session_fixture"
#define SUB FIXTURE "\\sub"
#define FILE_A FIXTURE "\\alpha.txt"
#define FILE_B SUB "\\inside.txt"
#define MISSING FIXTURE "\\missing"

static int checks, failures;
#define CHECK(e) (++checks, (e) ? 1 : (++failures, fprintf(stderr, "%d: %s\n", __LINE__, #e), 0))
#define REQUIRE(e) do { if (!CHECK(e)) goto cleanup; } while (0)

typedef struct result_log {
	xui_context context;
	xui_file_dialog* dialog;
	int reopen, status, count, result, stable;
	char path[256];
} result_log;

static void result(xui_file_dialog dialog, int code, const char* path, void* user)
{
	result_log* log = user;
	++log->count;
	log->result = code;
	snprintf(log->path, sizeof(log->path), "%s", path);
	if (log->reopen) {
		log->reopen = 0;
		xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .bModal = 1, .sInitialDir = SUB,
			.sFileName = "inside.txt", .onResult = result, .pResultUser = log};
		log->stable = !xuiFileDialogIsOpen(dialog) && !strcmp(xuiFileDialogGetResultPath(dialog), FILE_A);
		log->status = xuiFileDialogShow(log->context, log->dialog, &desc);
		log->stable = log->stable && !strcmp(path, FILE_A);
	}
}

static int post_key(int type, int code, uint32_t modifiers, uint32_t flags)
{
	xge_input_event_t event = {.iSize = sizeof(event), .iType = type, .iKey = code,
		.iFlags = XGE_INPUT_EVENT_FLAG_SYNTHETIC | flags, .iModifiers = modifiers};
	return xgeInputEventPost(&event) == XGE_OK;
}

static int pump_keys(xui_context context, int code)
{
	int status = xuiProxyXgePumpInputRect(context, (xui_rect_t){0, 0, 800, 560});
	if (status != XUI_OK) fprintf(stderr, "XGE key %d pump status %d\n", code, status);
	return status == XUI_OK;
}

static int key(xui_context context, int code, uint32_t modifiers)
{
	return post_key(XGE_EVENT_KEY_DOWN, code, modifiers, 0) &&
		post_key(XGE_EVENT_KEY_UP, code, modifiers, 0) && pump_keys(context, code);
}

static int focus_in(xui_context context, xui_widget window)
{
	for (xui_widget widget = xuiGetFocusWidget(context); widget; widget = xuiWidgetGetParent(widget))
		if (widget == window) return 1;
	return 0;
}

static int find_entry(xui_file_dialog dialog, const char* name)
{
	for (int i = 0; i < xuiFileDialogGetEntryCount(dialog); ++i)
		if (!strcmp(xuiFileDialogGetEntryName(dialog, i), name)) return i;
	return -1;
}

static int click_at(xui_context context, float x, float y)
{
	return xuiInputPointerDown(context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(context) == XUI_OK &&
		xuiInputPointerUp(context, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiDispatchPendingEvents(context) == XUI_OK;
}

static int click_path_space(xui_context context, xui_file_dialog dialog)
{
	if (xuiLayout(context) != XUI_OK) return 0;
	xui_rect_t rect = xuiWidgetGetWorldRect(xuiFileDialogGetPathBreadcrumbWidget(dialog));
	return click_at(context, rect.fX + rect.fW - 3.0f, rect.fY + rect.fH / 2.0f);
}

static int click_widget(xui_context context, xui_widget widget)
{
	if (!widget || xuiLayout(context) != XUI_OK) return 0;
	xui_rect_t rect = xuiWidgetGetWorldRect(widget);
	return click_at(context, rect.fX + rect.fW / 2.0f, rect.fY + rect.fH / 2.0f);
}

static void keyboard(xui_context context)
{
	xui_file_dialog dialog = NULL;
	result_log log = {.context = context, .dialog = &dialog};
	xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = FIXTURE,
		.onResult = result, .pResultUser = &log};
	REQUIRE(xuiOpenFileDialog(context, &dialog, &desc) == XUI_OK);
	xui_widget list = xuiFileDialogGetFileListWidget(dialog);
	xui_widget path = xuiFileDialogGetPathInputWidget(dialog);
	CHECK(xuiGetFocusWidget(context) == list);
	REQUIRE(xuiSetFocusWidget(context, list) == XUI_OK);
	REQUIRE(key(context, XGE_KEY_DOWN, 0));
	CHECK(xuiListViewGetSelected(list) == find_entry(dialog, "sub"));
	REQUIRE(key(context, XGE_KEY_KP_ENTER, 0));
	CHECK(!strcmp(xuiFileDialogGetDirectory(dialog), SUB) && log.count == 0);
	CHECK(xuiGetFocusWidget(context) == list);
	REQUIRE(key(context, 'D', XGE_KEY_MOD_ALT));
	CHECK(xuiWidgetGetVisible(path) && xuiGetFocusWidget(context) == path && xuiInputHasSelection(path));
	REQUIRE(xuiWidgetGetVisible(path) || click_path_space(context, dialog));
	REQUIRE(xuiInputSetText(path, MISSING) == XUI_OK);
	CHECK(key(context, XGE_KEY_ENTER, 0));
	CHECK(!strcmp(xuiFileDialogGetDirectory(dialog), SUB) && xuiInputGetError(path) &&
		xuiGetFocusWidget(context) == path && log.count == 0);
	REQUIRE(xuiInputSetText(path, FIXTURE) == XUI_OK && key(context, XGE_KEY_KP_ENTER, 0));
	CHECK(!strcmp(xuiFileDialogGetDirectory(dialog), FIXTURE) && !xuiWidgetGetVisible(path) &&
		xuiWidgetGetVisible(xuiFileDialogGetPathBreadcrumbWidget(dialog)) && log.count == 0);
	CHECK(xuiGetFocusWidget(context) == list);
	REQUIRE(key(context, XGE_KEY_ESCAPE, 0));
	CHECK(!xuiFileDialogIsOpen(dialog) && log.count == 1 && log.result == XUI_FILE_DIALOG_RESULT_CANCEL);
	REQUIRE(xuiFileDialogSetOpen(dialog, 1) == XUI_OK);
	CHECK(xuiGetFocusWidget(context) == list && xuiFileDialogGetResult(dialog) == XUI_FILE_DIALOG_RESULT_NONE);
	REQUIRE(xuiSetFocusWidget(context, list) == XUI_OK);
	REQUIRE(key(context, XGE_KEY_TAB, XGE_KEY_MOD_SHIFT));
	CHECK(xuiGetFocusWidget(context) != list && focus_in(context, xuiFileDialogGetWindowWidget(dialog)));
	REQUIRE(key(context, XGE_KEY_TAB, 0));
	CHECK(xuiGetFocusWidget(context) == list);
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
}

static void save_activation(xui_context context, int enter_key)
{
	xui_file_dialog dialog = NULL;
	result_log log = {0};
	xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = FIXTURE,
		.sFileName = "draft.txt", .onResult = result, .pResultUser = &log};
	REQUIRE(xuiSaveFileDialog(context, &dialog, &desc) == XUI_OK);
	xui_widget list = xuiFileDialogGetFileListWidget(dialog);
	xui_widget name = xuiFileDialogGetNameInputWidget(dialog);
	int alpha = find_entry(dialog, "alpha.txt");
	REQUIRE(alpha >= 0 && xuiGetFocusWidget(context) == name);
	if (enter_key) {
		for (int i = 0; i < 12 && xuiGetFocusWidget(context) != list; ++i)
			REQUIRE(key(context, XGE_KEY_TAB, XGE_KEY_MOD_SHIFT));
		REQUIRE(xuiGetFocusWidget(context) == list);
		REQUIRE(key(context, XGE_KEY_END, 0));
	} else {
		REQUIRE(xuiLayout(context) == XUI_OK);
		xui_rect_t world = xuiWidgetGetWorldRect(list);
		xui_rect_t row = xuiListViewGetItemRect(list, alpha);
		float x = world.fX + row.fX + row.fW / 2.0f;
		float y = world.fY + row.fY + row.fH / 2.0f;
		REQUIRE(click_at(context, x, y));
		REQUIRE(xuiListViewGetSelected(list) == alpha &&
			xuiFileDialogGetOverwriteMsgBox(dialog) == NULL);
		REQUIRE(click_at(context, x, y));
	}
	REQUIRE(xuiListViewGetSelected(list) == alpha && !strcmp(xuiInputGetText(name), "alpha.txt"));
	if (enter_key) {
		REQUIRE(xuiFileDialogGetOverwriteMsgBox(dialog) == NULL);
		REQUIRE(post_key(XGE_EVENT_KEY_DOWN, enter_key, 0, 0) && pump_keys(context, enter_key));
	}
	xui_msgbox overwrite = xuiFileDialogGetOverwriteMsgBox(dialog);
	int opened = overwrite && xuiMsgBoxIsOpen(overwrite);
	printf("save activation (%s): overwrite confirmation %s\n",
		enter_key == XGE_KEY_ENTER ? "Enter" : enter_key ? "keypad Enter" : "double-click",
		opened ? "open" : "absent");
	if (enter_key) {
		REQUIRE(post_key(XGE_EVENT_KEY_DOWN, enter_key, 0, XGE_INPUT_EVENT_FLAG_REPEAT) &&
			pump_keys(context, enter_key));
		REQUIRE(post_key(XGE_EVENT_KEY_UP, enter_key, 0, 0) && pump_keys(context, enter_key));
		REQUIRE(xuiFileDialogIsOpen(dialog) && log.count == 0 && (!opened || xuiMsgBoxIsOpen(overwrite)));
	}
	if (!CHECK(opened)) {
		/* Continue through the Save button to check the known-good route in the baseline. */
		if (!click_widget(context, xuiFileDialogGetOkButtonWidget(dialog))) goto cleanup;
		overwrite = xuiFileDialogGetOverwriteMsgBox(dialog);
	}
	REQUIRE(overwrite && xuiMsgBoxIsOpen(overwrite));
	CHECK(xuiFileDialogIsOpen(dialog) && xuiFileDialogGetResult(dialog) == XUI_FILE_DIALOG_RESULT_NONE &&
		log.count == 0);
	REQUIRE(click_widget(context, xuiMsgBoxGetButtonWidget(overwrite, 1)));
	CHECK(!xuiMsgBoxIsOpen(overwrite) && xuiFileDialogIsOpen(dialog) && log.count == 0);
	CHECK(xuiListViewGetSelected(list) == alpha && !strcmp(xuiInputGetText(name), "alpha.txt"));
	REQUIRE(click_widget(context, xuiFileDialogGetOkButtonWidget(dialog)) && xuiMsgBoxIsOpen(overwrite));
	REQUIRE(enter_key ? key(context, enter_key, 0) :
		click_widget(context, xuiMsgBoxGetButtonWidget(overwrite, 0)));
	CHECK(!xuiFileDialogIsOpen(dialog) && log.count == 1 &&
		log.result == XUI_FILE_DIALOG_RESULT_OK && !strcmp(log.path, FILE_A));
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
}

static void reuse(xui_context context)
{
	xui_file_dialog dialog = NULL;
	result_log log = {.context = context, .dialog = &dialog, .reopen = 1};
	xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .bModal = 1, .sInitialDir = FIXTURE,
		.sFileName = "alpha.txt", .onResult = result, .pResultUser = &log};
	REQUIRE(xuiFileDialogShow(context, &dialog, &desc) == XUI_OK);
	xui_file_dialog original = dialog;
	CHECK(!strcmp(xuiInputGetText(xuiFileDialogGetNameInputWidget(dialog)), "alpha.txt"));
	REQUIRE(xuiFileDialogCommit(dialog) == XUI_OK);
	REQUIRE(log.count == 1 && log.stable && log.status == XUI_OK && dialog == original && xuiFileDialogIsOpen(dialog));
	CHECK(xuiGetFocusWidget(context) == xuiFileDialogGetFileListWidget(dialog));
	CHECK(!strcmp(xuiFileDialogGetDirectory(dialog), SUB));
	CHECK(xuiFileDialogGetResult(dialog) == XUI_FILE_DIALOG_RESULT_NONE && !xuiFileDialogGetResultPath(dialog)[0]);
	CHECK(!strcmp(xuiInputGetText(xuiFileDialogGetNameInputWidget(dialog)), "inside.txt"));
	CHECK(xuiFileDialogCommit(dialog) == XUI_OK && !xuiFileDialogIsOpen(dialog) &&
		log.count == 2 && log.result == XUI_FILE_DIALOG_RESULT_OK && !strcmp(log.path, FILE_B));
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
}

typedef struct validation_navigation {
	result_log result_log;
	int reuse, count, status;
} validation_navigation;

static int navigate_on_validation(xui_widget widget, const xui_edit_event_t* event, void* user)
{
	validation_navigation* probe = user;
	result_log* log = &probe->result_log;
	(void)widget;
	if (event->iType != XUI_EDIT_EVENT_VALIDATION_CHANGED || ++probe->count != 1) return XUI_OK;
	if (probe->reuse) {
		xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sFileName = "",
			.onResult = result, .pResultUser = log};
		probe->status = xuiFileDialogSetOpen(*log->dialog, 0);
		if (probe->status == XUI_OK) probe->status = xuiFileDialogShow(log->context, log->dialog, &desc);
	} else {
		probe->status = xuiFileDialogSetDirectory(*log->dialog, SUB);
	}
	return XUI_OK;
}

static void validation_supersedes_submit(xui_context context, int reuse_dialog)
{
	xui_file_dialog dialog = NULL;
	validation_navigation probe = {.result_log = {.context = context, .dialog = &dialog}, .reuse = reuse_dialog};
	result_log* log = &probe.result_log;
	xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = FIXTURE,
		.onResult = result, .pResultUser = log};
	REQUIRE(xuiOpenFileDialog(context, &dialog, &desc) == XUI_OK);
	xui_widget name = xuiFileDialogGetNameInputWidget(dialog);
	xui_widget list = xuiFileDialogGetFileListWidget(dialog);
	REQUIRE(xuiFileDialogSelectIndex(dialog, find_entry(dialog, "alpha.txt")) == XUI_OK);
	REQUIRE(xuiInputSetError(name, 1) == XUI_OK && xuiEditSetEvent(name, navigate_on_validation, &probe) == XUI_OK);
	int status = xuiFileDialogCommit(dialog);
	printf("validation %s: submit=%d nested=%d open=%d results=%d path='%s'\n",
		reuse_dialog ? "reuse" : "navigation", status, probe.status, xuiFileDialogIsOpen(dialog), log->count, log->path);
	CHECK(status == XUI_OK && probe.count == 1 && probe.status == XUI_OK);
	CHECK(!strcmp(xuiFileDialogGetDirectory(dialog), reuse_dialog ? FIXTURE : SUB));
	CHECK(xuiListViewGetSelected(list) == -1 && !xuiInputGetText(name)[0]);
	CHECK(xuiFileDialogGetResult(dialog) == XUI_FILE_DIALOG_RESULT_NONE && !xuiFileDialogGetResultPath(dialog)[0]);
	REQUIRE(xuiFileDialogIsOpen(dialog) && log->count == 0);
	REQUIRE(xuiFileDialogSelectIndex(dialog, find_entry(dialog, reuse_dialog ? "alpha.txt" : "inside.txt")) == XUI_OK);
	CHECK(xuiFileDialogCommit(dialog) == XUI_OK && !xuiFileDialogIsOpen(dialog) && log->count == 1 &&
		log->result == XUI_FILE_DIALOG_RESULT_OK && !strcmp(log->path, reuse_dialog ? FILE_A : FILE_B));
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
}

static void blocked_modeless(xui_context context)
{
	xui_file_dialog modal = NULL, modeless = NULL;
	xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = FIXTURE};
	REQUIRE(xuiOpenFileDialog(context, &modal, &desc) == XUI_OK);
	xui_widget window = xuiFileDialogGetWindowWidget(modal);
	xui_widget focus = xuiGetFocusWidget(context);
	REQUIRE(focus_in(context, window));
	CHECK(xuiFileDialogShow(context, &modeless, &desc) == XUI_ERROR_INVALID_STATE && modeless == NULL);
	CHECK(xuiGetFocusWidget(context) == focus && xuiFileDialogIsOpen(modal));
	REQUIRE(modeless == NULL && xuiFileDialogCreate(context, &modeless, &desc) == XUI_OK);
	CHECK(xuiFileDialogShow(context, &modeless, &desc) == XUI_ERROR_INVALID_STATE && !xuiFileDialogIsOpen(modeless));
	CHECK(xuiGetFocusWidget(context) == focus && xuiFileDialogIsOpen(modal));
	REQUIRE(xuiFileDialogCancel(modal) == XUI_OK);
	CHECK(xuiFileDialogShow(context, &modeless, &desc) == XUI_OK && xuiFileDialogIsOpen(modeless));
	CHECK(xuiGetFocusWidget(context) == xuiFileDialogGetFileListWidget(modeless));
cleanup:
	if (modeless) xuiFileDialogDestroy(modeless);
	if (modal) xuiFileDialogDestroy(modal);
}

enum { REOPEN = 1, DESTROY_WINDOW, DESTROY_CONTEXT };

typedef struct owner_probe {
	xui_context* context;
	xui_file_dialog* dialog;
	size_t refs;
	int action, status, invalidated;
} owner_probe;

static bool hold(const void* raw) { ++((owner_probe*)raw)->refs; return true; }
static bool count(const void* raw, size_t* out) { *out = ((const owner_probe*)raw)->refs; return *out != 0; }
static bool trace(const void* raw, xrtownershipvisitor visit, void* user)
{
	(void)raw; (void)visit; (void)user;
	return true;
}

static bool drop(const void* raw)
{
	owner_probe* probe = (owner_probe*)raw;
	--probe->refs;
	int action = probe->action;
	probe->action = 0;
	if (action == REOPEN) {
		xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sTitle = "Reentrant", .bModal = 1};
		probe->status = xuiFileDialogShow(*probe->context, probe->dialog, &desc);
	} else if (action == DESTROY_WINDOW) {
		probe->status = xuiWidgetDestroyChecked(xuiFileDialogGetWindowWidget(*probe->dialog));
	} else if (action == DESTROY_CONTEXT) {
		xuiDestroy(*probe->context);
		*probe->context = NULL;
	}
	return true;
}

static void invalidated(void* raw)
{
	owner_probe* probe = raw;
	++probe->invalidated;
	*probe->dialog = NULL;
}

static void show_owner_drop(xui_proxy proxy, xui_font font, int action)
{
	xui_context context = NULL;
	xui_file_dialog dialog = NULL;
	result_log log = {0};
	owner_probe probe = {.context = &context, .dialog = &dialog, .refs = 1};
	xui_lifetime_link_t watch = {0};
	static const xrtownershipops ops = {count, trace};
	xui_callback_owner_t owner = {{&probe, &ops}, hold, drop};
	xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = FIXTURE, .pFont = font};
	REQUIRE(xuiCreate(&context) == XUI_OK && xuiSetProxy(context, proxy) == XUI_OK);
	REQUIRE(xuiSetViewportSize(context, 800, 560) == XUI_OK);
	REQUIRE(xuiFileDialogCreate(context, &dialog, &desc) == XUI_OK);
	REQUIRE(xuiFileDialogLifetimeWatch(dialog, &watch, invalidated, &probe) == XUI_OK);
	REQUIRE(xuiFileDialogSetResultOwned(dialog, result, &log, &owner) == XUI_OK && probe.refs == 2);
	probe.action = action;
	int status = xuiFileDialogShow(context, &dialog, &desc);
	CHECK(probe.refs == 1 && !probe.action);
	if (action == REOPEN) {
		CHECK(status == XUI_ERROR_BUSY && probe.status == XUI_OK && dialog && xuiFileDialogIsOpen(dialog));
		CHECK(dialog && xuiFileDialogIsModal(dialog));
	} else {
		CHECK(status == XUI_ERROR_INVALID_STATE && probe.invalidated == 1 && !dialog);
	}
cleanup:
	probe.action = 0;
	if (dialog) xuiFileDialogDestroy(dialog);
	if (context) xuiDestroy(context);
}

static void refresh_tree(xui_context context)
{
	xui_file_dialog dialog = NULL;
	xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = FIXTURE};
	REQUIRE(xuiOpenFileDialog(context, &dialog, &desc) == XUI_OK);
	xui_widget tree = xuiFileDialogGetRootListWidget(dialog);
	int computer = -1;
	for (int i = 0; i < xuiTreeViewGetNodeCount(tree); ++i) {
		const xui_tree_view_node_t* node = xuiTreeViewGetNode(tree, i);
		if (!strcmp(node->sText, xuiTranslate(context, XUI_TR_FILE_THIS_PC))) computer = node->iId;
	}
	REQUIRE(computer >= 0 && xuiTreeViewGetNodeExpanded(tree, computer));
	REQUIRE(xuiTreeViewSetNodeExpanded(tree, computer, 0) == XUI_OK);
	REQUIRE(xuiTreeViewSetMetrics(tree, 80, 0, 0, 0) == XUI_OK && xuiLayout(context) == XUI_OK);
	REQUIRE(xuiTreeViewSetSelected(tree, computer) == XUI_OK && xuiSetFocusWidget(context, tree) == XUI_OK);
	REQUIRE(xuiTreeViewSetScroll(tree, 21) == XUI_OK && xuiTreeViewGetScroll(tree) == 21);
	int visible = xuiTreeViewGetVisibleCount(tree);
	REQUIRE(xuiFileDialogSetDirectory(dialog, SUB) == XUI_OK && !xuiTreeViewGetNodeExpanded(tree, computer));
	REQUIRE(xuiTreeViewSetSelected(tree, computer) == XUI_OK && xuiTreeViewSetScroll(tree, 21) == XUI_OK);
	REQUIRE(xuiFileDialogRefresh(dialog) == XUI_OK && xuiLayout(context) == XUI_OK);
	CHECK(!xuiTreeViewGetNodeExpanded(tree, computer) && xuiTreeViewGetVisibleCount(tree) == visible);
	CHECK(xuiTreeViewGetScroll(tree) == 21);
	CHECK(xuiTreeViewGetSelected(tree) == computer && xuiGetFocusWidget(context) == tree);
	CHECK(!strcmp(xuiFileDialogGetDirectory(dialog), SUB) && find_entry(dialog, "inside.txt") >= 0);
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
}

static xui_draw_surface_proc original_surface;
static xui_rect_t icons[2], bounds[2];
static int draws[2];

static int observe_surface(xui_proxy proxy, xui_draw_context draw, xui_surface surface,
	xui_rect_t src, xui_rect_t dst, uint32_t color, uint32_t flags)
{
	for (int i = 0; i < 2; ++i) if (src.fX == icons[i].fX && src.fY == icons[i].fY &&
		src.fW == icons[i].fW && src.fH == icons[i].fH) {
		bounds[i] = dst;
		++draws[i];
	}
	return original_surface(proxy, draw, surface, src, dst, color, flags);
}

static void render_rows(xui_context context, xui_surface target, float dpi)
{
	xui_file_dialog dialog = NULL;
	xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = FIXTURE};
	xui_rect_i_t rect = {0, 0, 800, 560};
	REQUIRE(xuiSetVirtualDpi(context, dpi) == XUI_OK);
	REQUIRE(xuiOpenFileDialog(context, &dialog, &desc) == XUI_OK);
	REQUIRE(xuiListViewSetMetrics(xuiFileDialogGetFileListWidget(dialog), 10, 0, 0) == XUI_OK);
	REQUIRE(xuiTreeViewSetMetrics(xuiFileDialogGetRootListWidget(dialog), 11, 0, 0, 0) == XUI_OK);
	memset(draws, 0, sizeof(draws));
	REQUIRE(xuiRender(context, target, &rect, 1) == XUI_OK);
	for (int i = 0; i < 2; ++i) {
		float row_height = i == 0 ? 10.0f : 11.0f;
		CHECK(draws[i] == 1);
		CHECK(bounds[i].fW > 0 && bounds[i].fW == bounds[i].fH &&
			bounds[i].fY >= 0 && bounds[i].fY + bounds[i].fH <= row_height);
	}
	memset(draws, 0, sizeof(draws));
	CHECK(xuiRender(context, target, &rect, 1) == XUI_OK && !draws[0] && !draws[1]);
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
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
	xui_font font = NULL;
	int owned_fixture = 0, engine_ready = 0;
	xge_desc_t engine = {.iRunMode = XGE_RUN_MANUAL};
	xuiTestProxyInit(&proxy);
	REQUIRE((owned_fixture = CreateDirectoryA(FIXTURE, NULL) != 0));
	REQUIRE(CreateDirectoryA(SUB, NULL) && touch(FILE_A) && touch(FILE_B));
	REQUIRE((engine_ready = xgeInit(&engine) == XGE_OK));
	REQUIRE(xuiCreate(&context) == XUI_OK);
	original_surface = proxy.tProxy.drawSurface;
	proxy.tProxy.drawSurface = observe_surface;
	REQUIRE(xuiSetProxy(context, &proxy.tProxy) == XUI_OK);
	REQUIRE(xuiSetViewportSize(context, 800, 560) == XUI_OK);
	REQUIRE(proxy.tProxy.fontLoadMemory(&proxy.tProxy, &font, "body", 4, 18, XUI_FONT_FORMAT_TTF) == XUI_OK);
	REQUIRE(xuiSetDefaultFont(context, font) == XUI_OK);
	REQUIRE(xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK);
	keyboard(context);
	save_activation(context, XGE_KEY_ENTER);
	save_activation(context, XGE_KEY_KP_ENTER);
	save_activation(context, 0);
	reuse(context);
	validation_supersedes_submit(context, 0);
	validation_supersedes_submit(context, 1);
	blocked_modeless(context);
	refresh_tree(context);
	REQUIRE(xuiBuiltinAssetGetRect("file_dialog_folder", &icons[0]) == XUI_OK);
	REQUIRE(xuiBuiltinAssetGetRect("file_dialog_user", &icons[1]) == XUI_OK);
	REQUIRE(xuiTestSurfaceCreate(&proxy, &target, 800, 560, XUI_SURFACE_USAGE_TARGET) == XUI_OK);
	const float dpis[] = {1, 1.25f, 1.5f, 2};
	for (size_t i = 0; i < sizeof(dpis) / sizeof(*dpis); ++i) render_rows(context, target, dpis[i]);
	CHECK(xgeInputEventPendingCount() == 0);
	for (int action = REOPEN; action <= DESTROY_CONTEXT; ++action) show_owner_drop(&proxy.tProxy, font, action);
cleanup:
	if (target) proxy.tProxy.surfaceDestroy(&proxy.tProxy, target);
	if (context) xuiDestroy(context);
	if (font) proxy.tProxy.fontDestroy(&proxy.tProxy, font);
	if (engine_ready) xgeUnit();
	if (owned_fixture) {
		DeleteFileA(FILE_B);
		DeleteFileA(FILE_A);
		RemoveDirectoryA(SUB);
		RemoveDirectoryA(FIXTURE);
	}
	printf("file_dialog_session: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
#else
int main(void) { return 77; }
#endif
