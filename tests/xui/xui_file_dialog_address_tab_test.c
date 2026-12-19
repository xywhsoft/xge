#include "xui.h"
#include "xui_test_recorder.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <stdio.h>
#include <string.h>

#define FIXTURE "file_dialog_address_tab_fixture"
#define CHILD FIXTURE "\\child"
#define MISSING FIXTURE "\\missing"
#define OK(c) ((c) == XUI_OK)
#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "FileDialog address control:%d: %s\n", __LINE__, #c); goto cleanup; } } while (0)
#define CHECK(c) do { if (!(c)) { ++failures; fprintf(stderr, "FileDialog address Tab:%d: %s\n", __LINE__, #c); } } while (0)

typedef struct result_t {
	int count, code;
	char path[128];
} result_t;

static int failures;

static void result(xui_file_dialog dialog, int code, const char* path, void* user)
{
	result_t* entry = user;
	(void)dialog;
	++entry->count;
	entry->code = code;
	snprintf(entry->path, sizeof(entry->path), "%s", path ? path : "");
}

static int key(xui_context context, int code, uint32_t modifiers)
{
	return OK(xuiInputKeyDown(context, code, modifiers)) && OK(xuiDispatchPendingEvents(context)) &&
		OK(xuiInputKeyUp(context, code, modifiers)) && OK(xuiDispatchPendingEvents(context));
}

static int enter_address(xui_context context, xui_widget address, const char* text)
{
	if (!key(context, 'D', XUI_MOD_ALT) || xuiGetFocusWidget(context) != address ||
	    !xuiInputHasSelection(address)) return 0;
	for (const char* p = text; *p; ++p)
		if (!OK(xuiInputText(context, (unsigned char)*p))) return 0;
	return OK(xuiDispatchPendingEvents(context)) && !strcmp(xuiInputGetText(address), text);
}

static int focus_in(xui_context context, xui_widget window)
{
	for (xui_widget focus = xuiGetFocusWidget(context); focus; focus = xuiWidgetGetParent(focus))
		if (focus == window) return 1;
	return 0;
}

static int invalid_case(xui_context context, uint32_t modifiers)
{
	xui_file_dialog dialog = NULL;
	result_t log = {0};
	xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = FIXTURE, .onResult = result, .pResultUser = &log};
	int passed = 0, left_address;
	REQUIRE(OK(xuiSelectFolderDialog(context, &dialog, &desc)));
	xui_widget address = xuiFileDialogGetPathInputWidget(dialog);
	xui_widget accept = xuiFileDialogGetOkButtonWidget(dialog);
	REQUIRE(enter_address(context, address, MISSING));
	REQUIRE(!xuiInputGetError(address));
	REQUIRE(key(context, XUI_KEY_TAB, modifiers));
	left_address = xuiGetFocusWidget(context) != address;
	CHECK(!left_address && xuiWidgetGetVisible(address) && xuiInputGetError(address) &&
		!strcmp(xuiInputGetText(address), MISSING) && !strcmp(xuiFileDialogGetDirectory(dialog), FIXTURE));
	if (left_address) {
		/* Follow the old focus route to the ordinary accept button. */
		for (int step = 0; step < 24 && xuiGetFocusWidget(context) != accept; ++step)
			REQUIRE(key(context, XUI_KEY_TAB, modifiers));
		REQUIRE(xuiGetFocusWidget(context) == accept);
	}
	REQUIRE(key(context, XUI_KEY_ENTER, 0));
	printf("invalid %s: focus left address=%d, open=%d, callbacks=%d, result=%d, result path='%s'\n",
		modifiers ? "Shift+Tab" : "Tab", left_address, xuiFileDialogIsOpen(dialog), log.count, log.code, log.path);
	CHECK(xuiFileDialogIsOpen(dialog) && log.count == 0 && xuiFileDialogGetResult(dialog) == XUI_FILE_DIALOG_RESULT_NONE);
	if (xuiFileDialogIsOpen(dialog)) {
		REQUIRE(key(context, XUI_KEY_ESCAPE, 0));
		REQUIRE(!xuiFileDialogIsOpen(dialog) && log.count == 1 && log.code == XUI_FILE_DIALOG_RESULT_CANCEL);
	}
	passed = 1;
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
	return passed;
}

static int valid_case(xui_context context, uint32_t modifiers)
{
	xui_file_dialog dialog = NULL;
	result_t log = {0};
	xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = FIXTURE, .onResult = result, .pResultUser = &log};
	int passed = 0;
	REQUIRE(OK(xuiSelectFolderDialog(context, &dialog, &desc)));
	xui_widget address = xuiFileDialogGetPathInputWidget(dialog);
	REQUIRE(enter_address(context, address, CHILD));
	REQUIRE(key(context, XUI_KEY_TAB, modifiers));
	REQUIRE(!strcmp(xuiFileDialogGetDirectory(dialog), CHILD) && !xuiWidgetGetVisible(address) &&
		xuiWidgetGetVisible(xuiFileDialogGetPathBreadcrumbWidget(dialog)) &&
		focus_in(context, xuiFileDialogGetWindowWidget(dialog)) && xuiGetFocusWidget(context) != address &&
		xuiFileDialogIsOpen(dialog) && log.count == 0);
	printf("valid %s: address committed, focus advanced, no result callback\n", modifiers ? "Shift+Tab" : "Tab");
	passed = 1;
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
	return passed;
}

int main(void)
{
	xui_test_recorder_t proxy;
	xui_context context = NULL;
	xui_widget root;
	int fixture = 0, child = 0, code = 1;
	REQUIRE((fixture = !!CreateDirectoryA(FIXTURE, NULL)));
	REQUIRE((child = !!CreateDirectoryA(CHILD, NULL)));
	xuiTestRecorderInit(&proxy);
	REQUIRE(OK(xuiCreate(&context)) && OK(xuiTestRecord(context, &proxy.hooks)) && OK(xuiInputViewport(context, 900, 620)));
	REQUIRE(OK(xuiWidgetCreate(context, &root)) && OK(xuiSetRootWidget(context, root)) && OK(xuiLayout(context)));
	REQUIRE(valid_case(context, 0) && valid_case(context, XUI_MOD_SHIFT));
	REQUIRE(invalid_case(context, 0) && invalid_case(context, XUI_MOD_SHIFT));
	printf("FileDialog address Tab: %d mismatches\n", failures);
	code = failures ? 2 : 0;
cleanup:
	if (context) xuiDestroy(context);
	if (child) RemoveDirectoryA(CHILD);
	if (fixture) RemoveDirectoryA(FIXTURE);
	return code;
}
