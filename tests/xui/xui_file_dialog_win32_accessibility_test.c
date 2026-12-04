#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <imm.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

enum { WIDTH = 900, HEIGHT = 620 };
enum { OPEN_DIALOG = WM_APP + 1, EDIT_ADDRESS, GET_BOUNDS, CHECK_CANCEL, DESTROY_DIALOG,
	PREPARE_NAVIGATION, CHECK_REFRESH, CHECK_PARENT, CHECK_TOOLTIP, PREPARE_SAVE, CHECK_SAVE,
	ENTER_ADDRESS, CHECK_TRANSITION, FOCUS_REFRESH, CHECK_REFRESH_FOCUS, CHECK_DESELECTION, CHECK_SUBMIT,
	PREPARE_RENAME, COMMIT_RENAMED, CHECK_RENAMED, CHECK_RESTORED };
enum { ADDRESS, NAME, FILTER, FIELD_COUNT, UP_BUTTON = FIELD_COUNT, REFRESH_BUTTON, FILE_LIST, PLACES, PART_COUNT };
enum { BAD_ADDRESS, CHILD_ADDRESS, SHELL_ADDRESS, ROOT_ADDRESS };
enum { RENAME_OPEN, RENAME_SAVE, RENAME_SELECTED, RENAME_CURRENT };

static const char* const markers[] = {"Audit address", "Audit name", "Audit filter", "Audit up", "Audit refresh",
	"Audit files", "Audit places"};
static const wchar_t* const wide_markers[] = {L"Audit address", L"Audit name", L"Audit filter", L"Audit up", L"Audit refresh",
	L"Audit files", L"Audit places"};
static const wchar_t* const field_names[][FIELD_COUNT] = {
	{L"Path", L"File", L"Type"}, {L"Path", L"File", L"Type"}, {L"Chemin", L"Dossier", NULL}
};
static const wchar_t* const cancel_names[] = {L"Cancel", L"Cancel", L"Annuler"};
static const wchar_t* const navigation_names[][2] = {
	{L"Up one level", L"Refresh"}, {L"Up one level", L"Refresh"}, {L"Dossier parent", L"Actualiser"}
};
static const int modes[] = {XUI_FILE_DIALOG_MODE_OPEN_FILE, XUI_FILE_DIALOG_MODE_SAVE_FILE,
	XUI_FILE_DIALOG_MODE_SELECT_FOLDER};
static char directory[80], child[100], moved_child[100], added[128];
static char file_in_root[MAX_PATH], file_in_child[MAX_PATH], missing[MAX_PATH];
static const char added_name[] = "newly-added-folder";
static const char save_name[] = "uia-draft.txt";
static int owns_directory, owns_child, owns_added, owns_file_in_root, owns_file_in_child;
static int child_moved;
static xui_context context;
static xui_widget owner, fields[PART_COUNT];
static xui_file_dialog dialog;
static int results, cancelled, focus_restored, checks, failures;
static int result_code;
static char result_path[MAX_PATH];

#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "FileDialog UIA setup line %d: %s\n", __LINE__, #c); exit(1); } } while (0)
#define OK(c) REQUIRE((c) == XUI_OK)
#define HR(c) do { HRESULT h_ = (c); if (FAILED(h_)) { fprintf(stderr, "FileDialog UIA line %d: %08lx: %s\n", __LINE__, (unsigned long)h_, #c); exit(1); } } while (0)
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; fprintf(stderr, "FileDialog UIA line %d: %s\n", __LINE__, #c); } } while (0)

static void remove_fixture(void)
{
	if (child_moved) MoveFileExA(moved_child, child, 0);
	if (owns_file_in_root) DeleteFileA(file_in_root);
	if (owns_file_in_child) DeleteFileA(file_in_child);
	if (owns_added) RemoveDirectoryA(added);
	if (owns_child) RemoveDirectoryA(child);
	if (owns_directory) RemoveDirectoryA(directory);
}

static int create_fixture_file(const char* path)
{
	HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
	return file != INVALID_HANDLE_VALUE && CloseHandle(file);
}

static int listed(const char* name)
{
	int count = xuiFileDialogGetEntryCount(dialog);
	for (int i = 0; i < count; ++i) {
		const char* entry = xuiFileDialogGetEntryName(dialog, i);
		if (entry && !strcmp(entry, name)) return 1;
	}
	return 0;
}

static int same_path(const char* actual, const char* expected)
{
	char current[MAX_PATH], want[MAX_PATH];
	DWORD current_len = GetFullPathNameA(actual, MAX_PATH, current, NULL);
	DWORD want_len = GetFullPathNameA(expected, MAX_PATH, want, NULL);
	return current_len > 0 && current_len < MAX_PATH && want_len > 0 && want_len < MAX_PATH &&
		lstrcmpiA(current, want) == 0;
}

static int at_directory(const char* expected)
{
	return same_path(xuiFileDialogGetDirectory(dialog), expected);
}

static void on_result(xui_file_dialog current, int code, const char* path, void* user)
{
	(void)user;
	++results;
	result_code = code;
	snprintf(result_path, sizeof(result_path), "%s", path ? path : "");
	cancelled = current == dialog && !xuiFileDialogIsOpen(current) &&
		code == XUI_FILE_DIALOG_RESULT_CANCEL && (!path || !*path);
	focus_restored = owner != NULL && xuiGetFocusWidget(context) == owner;
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp)
{
	switch (message) {
	case OPEN_DIALOG: {
		const xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = directory,
			.iMode = modes[wp], .bModal = 1, .sTitle = "FileDialog audit", .onResult = on_result,
			.sFilter = "Text files|*.txt|All files|*.*"};
		OK(xuiWidgetSetEnabled(owner, 1));
		OK(xuiSetFocusWidget(context, owner));
		REQUIRE(xuiGetFocusWidget(context) == owner);
		OK(xuiSetLanguage(context, wp == 2 ? XUI_LANGUAGE_FR : XUI_LANGUAGE_EN));
		OK(xuiFileDialogCreate(context, &dialog, &desc));
		fields[ADDRESS] = xuiFileDialogGetPathInputWidget(dialog);
		fields[NAME] = xuiFileDialogGetNameInputWidget(dialog);
		fields[FILTER] = xuiFileDialogGetFilterComboWidget(dialog);
		fields[UP_BUTTON] = xuiFileDialogGetUpButtonWidget(dialog);
		fields[REFRESH_BUTTON] = xuiFileDialogGetRefreshButtonWidget(dialog);
		fields[FILE_LIST] = xuiFileDialogGetFileListWidget(dialog);
		fields[PLACES] = xuiFileDialogGetRootListWidget(dialog);
		for (int i = 0; i < PART_COUNT; ++i) OK(xuiWidgetSetAccessibleDescription(fields[i], markers[i]));
		results = cancelled = focus_restored = 0;
		result_code = XUI_FILE_DIALOG_RESULT_NONE;
		result_path[0] = 0;
		OK(xuiFileDialogSetOpen(dialog, 1));
		OK(xuiLayout(context));
		if (lp == 1) OK(xuiWidgetSetEnabled(owner, 0));
		if (lp == 2) {
			OK(xuiWidgetDestroyChecked(owner));
			owner = NULL;
		}
		return 1;
	}
	case EDIT_ADDRESS:
		OK(xuiInputKeyDown(context, 'D', XUI_MOD_ALT));
		OK(xuiDispatchPendingEvents(context));
		OK(xuiInputKeyUp(context, 'D', XUI_MOD_ALT));
		OK(xuiDispatchPendingEvents(context));
		OK(xuiLayout(context));
		return 1;
	case GET_BOUNDS: {
		xui_rect_t rect = xuiWidgetGetWorldRect(fields[wp]);
		POINT origin = {0};
		REQUIRE(ClientToScreen(hwnd, &origin));
		*(RECT*)lp = (RECT){origin.x + (LONG)rect.fX, origin.y + (LONG)rect.fY,
			origin.x + (LONG)(rect.fX + rect.fW), origin.y + (LONG)(rect.fY + rect.fH)};
		return 1;
	}
	case PREPARE_NAVIGATION:
		if (owns_added) {
			REQUIRE(RemoveDirectoryA(added));
			owns_added = 0;
		}
		OK(xuiFileDialogSetDirectory(dialog, child));
		OK(xuiLayout(context));
		REQUIRE(at_directory(child) && !listed(added_name));
		REQUIRE((owns_added = !!CreateDirectoryA(added, NULL)));
		return !listed(added_name);
	case CHECK_REFRESH:
		return xuiFileDialogIsOpen(dialog) && at_directory(child) && listed(added_name);
	case CHECK_PARENT:
		return xuiFileDialogIsOpen(dialog) && at_directory(directory) && listed("child");
	case ENTER_ADDRESS:
		OK(xuiInputKeyDown(context, XUI_KEY_ENTER, 0));
		OK(xuiDispatchPendingEvents(context));
		OK(xuiInputKeyUp(context, XUI_KEY_ENTER, 0));
		OK(xuiDispatchPendingEvents(context));
		OK(xuiLayout(context));
		return 1;
	case CHECK_TRANSITION: {
		int selected = xuiListViewGetSelected(fields[FILE_LIST]);
		int editing = xuiWidgetGetEffectiveVisible(fields[ADDRESS]);
		CHECK(xuiFileDialogIsOpen(dialog) && !results && xuiGetFocusWidget(context) ==
			fields[wp == BAD_ADDRESS ? ADDRESS : FILE_LIST]);
		if (wp == BAD_ADDRESS) {
			CHECK(editing && xuiInputGetError(fields[ADDRESS]) && at_directory(directory));
			CHECK(selected >= 0 && !strcmp(xuiFileDialogGetEntryName(dialog, selected), "same.txt") &&
				!strcmp(xuiInputGetText(fields[NAME]), "same.txt"));
		} else {
			CHECK(!editing && !xuiInputGetError(fields[ADDRESS]) && selected == -1 && !xuiInputGetText(fields[NAME])[0]);
			CHECK(wp == SHELL_ADDRESS ? (!xuiFileDialogGetDirectory(dialog)[0] && !listed("same.txt")) :
				(at_directory(wp == CHILD_ADDRESS ? child : directory) && listed("same.txt")));
		}
		return 1;
	}
	case FOCUS_REFRESH:
		OK(xuiSetFocusWidget(context, fields[REFRESH_BUTTON]));
		return 1;
	case CHECK_REFRESH_FOCUS:
		OK(xuiLayout(context));
		CHECK(xuiGetFocusWidget(context) == fields[REFRESH_BUTTON]);
		return 1;
	case CHECK_DESELECTION:
		CHECK(xuiFileDialogIsOpen(dialog) && at_directory(directory) &&
			xuiListViewGetSelected(fields[FILE_LIST]) == -1);
		CHECK(!strcmp(xuiInputGetText(fields[NAME]), wp == 1 ? save_name : ""));
		return 1;
	case CHECK_SUBMIT: {
		int open = xuiFileDialogIsOpen(dialog);
		printf("Selection removal mode=%d: open=%d callbacks=%d directory='%s' result='%s'\n",
			modes[wp], open, results, xuiFileDialogGetDirectory(dialog), result_path);
		if (wp == 0) {
			CHECK(open && !results && xuiFileDialogGetResult(dialog) == XUI_FILE_DIALOG_RESULT_NONE && at_directory(directory));
		} else {
			char expected[MAX_PATH];
			snprintf(expected, sizeof(expected), "%s\\%s", directory, save_name);
			CHECK(!open && results == 1 && result_code == XUI_FILE_DIALOG_RESULT_OK && focus_restored &&
				same_path(result_path, wp == 1 ? expected : directory));
		}
		return 1;
	}
	case PREPARE_RENAME: {
		if (wp == RENAME_CURRENT) OK(xuiFileDialogSetDirectory(dialog, child));
		int selected = xuiListViewGetSelected(fields[FILE_LIST]);
		const char* path = wp == RENAME_CURRENT ? xuiFileDialogGetDirectory(dialog) :
			xuiFileDialogGetEntryPath(dialog, selected);
		char tip[512];
		REQUIRE(path && same_path(path, child));
		snprintf(tip, sizeof(tip), xuiTranslate(context, XUI_TR_FILE_PATH_NOT_EXIST_FMT), path);
		REQUIRE(MultiByteToWideChar(CP_UTF8, 0, tip, -1, (wchar_t*)lp, 512));
		return 1;
	}
	case COMMIT_RENAMED: {
		int status = xuiFileDialogCommit(dialog);
		CHECK(status == XUI_ERROR_FILE_NOT_FOUND);
		CHECK(xuiInputGetError(fields[NAME]) == (wp >= RENAME_SELECTED));
		OK(xuiInputSetError(fields[NAME], 0));
		xrtClearError();
		return 1;
	}
	case CHECK_RENAMED: {
		int selected = xuiListViewGetSelected(fields[FILE_LIST]);
		CHECK(xrtGetError() == NULL);
		xrtClearError();
		OK(xuiLayout(context));
		CHECK(xuiFileDialogIsOpen(dialog) && !results && !xuiFileDialogGetResultPath(dialog)[0] &&
			xuiFileDialogGetResult(dialog) == XUI_FILE_DIALOG_RESULT_NONE);
		CHECK(at_directory(wp == RENAME_CURRENT ? child : directory) &&
			(wp == RENAME_CURRENT ? selected == -1 : selected >= 0 &&
			 !strcmp(xuiFileDialogGetEntryName(dialog, selected), "child")));
		CHECK(!strcmp(xuiInputGetText(fields[NAME]),
			wp == RENAME_SAVE ? save_name : wp == RENAME_CURRENT ? "" : "child"));
		CHECK(xuiGetFocusWidget(context) == xuiFileDialogGetOkButtonWidget(dialog) &&
			!xuiInputGetError(fields[ADDRESS]) && xuiInputGetError(fields[NAME]) == (wp >= RENAME_SELECTED));
		return 1;
	}
	case CHECK_RESTORED:
		CHECK(at_directory(child) == (wp != RENAME_SELECTED));
		if (wp >= RENAME_SELECTED) {
			CHECK(!xuiFileDialogIsOpen(dialog) && results == 1 && result_code == XUI_FILE_DIALOG_RESULT_OK &&
				focus_restored && same_path(result_path, child) &&
				same_path(xuiFileDialogGetResultPath(dialog), child));
		} else {
			CHECK(xuiFileDialogIsOpen(dialog) && !results && xuiListViewGetSelected(fields[FILE_LIST]) == -1 &&
				listed("same.txt") && !strcmp(xuiInputGetText(fields[NAME]), wp == RENAME_SAVE ? save_name : ""));
		}
		return 1;
	case CHECK_TOOLTIP: {
		const xui_tooltip_desc_t* tooltip = xuiWidgetGetTooltip(fields[wp]);
		wchar_t text[80];
		return tooltip && tooltip->sText && MultiByteToWideChar(CP_UTF8, 0, tooltip->sText, -1, text, 80) &&
			!wcscmp(text, (const wchar_t*)lp);
	}
	case PREPARE_SAVE:
		OK(xuiInputSetText(fields[NAME], save_name));
		return 1;
	case CHECK_SAVE: {
		int open = xuiFileDialogIsOpen(dialog);
		int path_visible = xuiWidgetGetEffectiveVisible(fields[ADDRESS]);
		int path_error = xuiInputGetError(fields[ADDRESS]);
		const char* edit = xuiInputGetText(fields[ADDRESS]);
		printf("Save Invoke (%s): open=%d results=%d code=%d directory='%s' address='%s' visible=%d error=%d path='%s'\n",
			wp ? "corrected" : "invalid", open, results, result_code, xuiFileDialogGetDirectory(dialog),
			edit, path_visible, path_error, result_path);
		if (wp) {
			char expected[MAX_PATH];
			snprintf(expected, sizeof(expected), "%s\\%s", child, save_name);
			CHECK(!open && results == 1 && result_code == XUI_FILE_DIALOG_RESULT_OK && focus_restored);
			CHECK(at_directory(child) && same_path(result_path, expected) &&
				same_path(xuiFileDialogGetResultPath(dialog), expected));
		} else {
			CHECK(open && results == 0 && xuiFileDialogGetResult(dialog) == XUI_FILE_DIALOG_RESULT_NONE);
			CHECK(path_visible && path_error && !strcmp(edit, (const char*)lp));
			CHECK(at_directory(directory) && !strcmp(xuiInputGetText(fields[NAME]), save_name));
		}
		return open;
	}
	case CHECK_CANCEL: {
		int has_focus = owner != NULL && xuiGetFocusWidget(context) == owner;
		printf("Cancel Invoke: callbacks=%d closed=%d owner focus in callback=%d after Invoke=%d\n",
			results, !xuiFileDialogIsOpen(dialog), focus_restored, has_focus);
		return results == 1 && cancelled && !xuiFileDialogIsOpen(dialog) &&
			(wp ? (!focus_restored && !has_focus) : (focus_restored && has_focus));
	}
	case DESTROY_DIALOG:
		OK(xuiFileDialogDestroyChecked(dialog));
		dialog = NULL;
		return 1;
	default:
		return DefWindowProcW(hwnd, message, wp, lp);
	}
}

static IUIAutomationElement* find(IUIAutomation* client, IUIAutomationElement* parent,
	PROPERTYID id, const wchar_t* value)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* element = NULL;
	VARIANT property = {.vt = VT_BSTR, .bstrVal = SysAllocString(value)};
	REQUIRE(property.bstrVal);
	HR(IUIAutomation_CreatePropertyCondition(client, id, property, &condition));
	VariantClear(&property);
	HR(IUIAutomationElement_FindFirst(parent, TreeScope_Descendants, condition, &element));
	IUIAutomationCondition_Release(condition);
	return element;
}

static void check_absent(IUIAutomation* client, IUIAutomationElement* parent, PROPERTYID id, const wchar_t* value)
{
	IUIAutomationElement* found = find(client, parent, id, value);
	CHECK(!found);
	if (found) IUIAutomationElement_Release(found);
}

static IUIAutomationElement* check_field(HWND hwnd, IUIAutomation* client, IUIAutomationElement* box,
	int mode, int field, BOOL expected_focus, BOOL expected_readonly, const wchar_t* expected_value)
{
	IUIAutomationElement* element = find(client, box, UIA_HelpTextPropertyId, wide_markers[field]);
	IUIAutomationValuePattern* value = NULL;
	BSTR name = NULL, content = NULL;
	BOOL focused, offscreen, focusable, readonly;
	CONTROLTYPEID role;
	RECT actual, wanted;
	REQUIRE(element);
	HR(IUIAutomationElement_get_CurrentName(element, &name));
	HR(IUIAutomationElement_get_CurrentControlType(element, &role));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(element, &actual));
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(element, &focused));
	HR(IUIAutomationElement_get_CurrentIsOffscreen(element, &offscreen));
	HR(IUIAutomationElement_get_CurrentIsKeyboardFocusable(element, &focusable));
	REQUIRE(SendMessageW(hwnd, GET_BOUNDS, (WPARAM)field, (LPARAM)&wanted) == 1);
	printf("mode=%d %s: Name='%ls' wanted='%ls' bounds=%s focus=%d\n", modes[mode], markers[field],
		name ? name : L"", field_names[mode][field], EqualRect(&actual, &wanted) ? "match" : "different", focused);
	CHECK(name && !wcscmp(name, field_names[mode][field]));
	CHECK(role == (field == FILTER ? UIA_ComboBoxControlTypeId : UIA_EditControlTypeId));
	CHECK(actual.right > actual.left && actual.bottom > actual.top && EqualRect(&actual, &wanted));
	CHECK(!offscreen && focusable && !!focused == !!expected_focus);
	if (field == FILTER) {
		IUIAutomationExpandCollapsePattern* expand = NULL;
		enum ExpandCollapseState state;
		HR(IUIAutomationElement_GetCurrentPatternAs(element, UIA_ExpandCollapsePatternId,
			&IID_IUIAutomationExpandCollapsePattern, (void**)&expand));
		REQUIRE(expand);
		HR(IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(expand, &state));
		CHECK(state == ExpandCollapseState_Collapsed);
		IUIAutomationExpandCollapsePattern_Release(expand);
	} else {
		HR(IUIAutomationElement_GetCurrentPatternAs(element, UIA_ValuePatternId, &IID_IUIAutomationValuePattern, (void**)&value));
		REQUIRE(value);
		HR(IUIAutomationValuePattern_get_CurrentValue(value, &content));
		HR(IUIAutomationValuePattern_get_CurrentIsReadOnly(value, &readonly));
		CHECK(!expected_value || (content && !wcscmp(content, expected_value)));
		CHECK(!!readonly == !!expected_readonly);
		IUIAutomationValuePattern_Release(value);
	}
	SysFreeString(content);
	SysFreeString(name);
	return element;
}

static void invoke_button(IUIAutomationElement* button)
{
	IUIAutomationInvokePattern* invoke = NULL;
	REQUIRE(button);
	HR(IUIAutomationElement_GetCurrentPatternAs(button, UIA_InvokePatternId, &IID_IUIAutomationInvokePattern, (void**)&invoke));
	REQUIRE(invoke);
	HR(IUIAutomationInvokePattern_Invoke(invoke));
	IUIAutomationInvokePattern_Release(invoke);
}

static void invoke_cancel(IUIAutomation* client, IUIAutomationElement* box, const wchar_t* name)
{
	IUIAutomationElement* cancel = find(client, box, UIA_NamePropertyId, name);
	invoke_button(cancel);
	IUIAutomationElement_Release(cancel);
}

static void check_navigation(HWND hwnd, IUIAutomation* client, IUIAutomationElement* box, int mode)
{
	REQUIRE(SendMessageW(hwnd, PREPARE_NAVIGATION, 0, 0) == 1);
	for (int field = REFRESH_BUTTON; field >= UP_BUTTON; --field) {
		IUIAutomationElement* button = find(client, box, UIA_HelpTextPropertyId, wide_markers[field]);
		BSTR name = NULL;
		CONTROLTYPEID role;
		BOOL enabled, focusable;
		RECT bounds, expected;
		REQUIRE(button);
		HR(IUIAutomationElement_get_CurrentName(button, &name));
		HR(IUIAutomationElement_get_CurrentControlType(button, &role));
		HR(IUIAutomationElement_get_CurrentIsEnabled(button, &enabled));
		HR(IUIAutomationElement_get_CurrentIsKeyboardFocusable(button, &focusable));
		HR(IUIAutomationElement_get_CurrentBoundingRectangle(button, &bounds));
		REQUIRE(SendMessageW(hwnd, GET_BOUNDS, field, (LPARAM)&expected) == 1);
		const wchar_t* wanted = navigation_names[mode][field - UP_BUTTON];
		printf("mode=%d %s: Name='%ls', expected='%ls'\n", modes[mode], markers[field], name ? name : L"", wanted);
		CHECK(name && !wcscmp(name, wanted));
		CHECK(SendMessageW(hwnd, CHECK_TOOLTIP, field, (LPARAM)wanted) == 1);
		CHECK(role == UIA_ButtonControlTypeId && enabled && focusable);
		CHECK(bounds.right > bounds.left && bounds.bottom > bounds.top && EqualRect(&bounds, &expected));
		invoke_button(button);
		CHECK(SendMessageW(hwnd, field == UP_BUTTON ? CHECK_PARENT : CHECK_REFRESH, 0, 0) == 1);
		SysFreeString(name);
		IUIAutomationElement_Release(button);
	}
}

static void invoke_save_at(IUIAutomation* client, IUIAutomationElement* host, const char* path)
{
	IUIAutomationElement* box = find(client, host, UIA_NamePropertyId, L"FileDialog audit");
	REQUIRE(box);
	IUIAutomationElement* address = find(client, box, UIA_HelpTextPropertyId, wide_markers[ADDRESS]);
	IUIAutomationElement* save = find(client, box, UIA_NamePropertyId, L"Save");
	IUIAutomationValuePattern* value = NULL;
	wchar_t wide_path[MAX_PATH];
	REQUIRE(address && save && MultiByteToWideChar(CP_UTF8, 0, path, -1, wide_path, MAX_PATH));
	HR(IUIAutomationElement_GetCurrentPatternAs(address, UIA_ValuePatternId,
		&IID_IUIAutomationValuePattern, (void**)&value));
	REQUIRE(value);
	HR(IUIAutomationValuePattern_SetValue(value, wide_path));
	invoke_button(save);
	IUIAutomationValuePattern_Release(value);
	IUIAutomationElement_Release(address);
	IUIAutomationElement_Release(save);
	IUIAutomationElement_Release(box);
}

static void begin_save_edit(HWND hwnd)
{
	REQUIRE(SendMessageW(hwnd, OPEN_DIALOG, 1, 0) == 1);
	REQUIRE(SendMessageW(hwnd, PREPARE_SAVE, 0, 0) == 1);
	REQUIRE(SendMessageW(hwnd, EDIT_ADDRESS, 0, 0) == 1);
}

static void check_save_address(HWND hwnd, IUIAutomation* client, IUIAutomationElement* host)
{
	begin_save_edit(hwnd);
	invoke_save_at(client, host, missing);
	if (!SendMessageW(hwnd, CHECK_SAVE, 0, (LPARAM)missing)) {
		/* Still test a valid address on a DLL that prematurely ended the first session. */
		REQUIRE(SendMessageW(hwnd, DESTROY_DIALOG, 0, 0) == 1);
		begin_save_edit(hwnd);
	}
	invoke_save_at(client, host, child);
	SendMessageW(hwnd, CHECK_SAVE, 1, 0);
	REQUIRE(SendMessageW(hwnd, DESTROY_DIALOG, 0, 0) == 1);
}

static IUIAutomationSelectionItemPattern* selection_item(IUIAutomationElement* row)
{
	IUIAutomationSelectionItemPattern* pattern = NULL;
	REQUIRE(row);
	HR(IUIAutomationElement_GetCurrentPatternAs(row, UIA_SelectionItemPatternId,
		&IID_IUIAutomationSelectionItemPattern, (void**)&pattern));
	REQUIRE(pattern);
	return pattern;
}

static IUIAutomationSelectionItemPattern* select_row(IUIAutomationElement* row)
{
	IUIAutomationSelectionItemPattern* item = selection_item(row);
	BOOL selected = FALSE;
	HR(IUIAutomationSelectionItemPattern_Select(item));
	HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(item, &selected));
	CHECK(selected);
	return item;
}

static void check_selection(IUIAutomation* client, IUIAutomationElement* list, IUIAutomationElement* row)
{
	IUIAutomationSelectionPattern* pattern = NULL;
	IUIAutomationElementArray* items = NULL;
	int count = 0;
	HR(IUIAutomationElement_GetCurrentPatternAs(list, UIA_SelectionPatternId,
		&IID_IUIAutomationSelectionPattern, (void**)&pattern));
	REQUIRE(pattern);
	HR(IUIAutomationSelectionPattern_GetCurrentSelection(pattern, &items));
	if (items) HR(IUIAutomationElementArray_get_Length(items, &count));
	CHECK(count == (row != NULL));
	if (row && count == 1) {
		IUIAutomationElement* current = NULL;
		BOOL equal = FALSE;
		HR(IUIAutomationElementArray_GetElement(items, 0, &current));
		HR(IUIAutomation_CompareElements(client, current, row, &equal));
		CHECK(equal);
		IUIAutomationElement_Release(current);
	}
	if (items) IUIAutomationElementArray_Release(items);
	IUIAutomationSelectionPattern_Release(pattern);
}

static void check_focus(IUIAutomationElement* element, const char* step)
{
	BOOL focused = FALSE;
	HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(element, &focused));
	if (!focused) fprintf(stderr, "Expected UIA keyboard focus: %s\n", step);
	CHECK(focused);
}

static void enter_address(HWND hwnd, IUIAutomationElement* address, const char* path)
{
	IUIAutomationValuePattern* value = NULL;
	wchar_t text[MAX_PATH];
	REQUIRE(address && MultiByteToWideChar(CP_UTF8, 0, path, -1, text, MAX_PATH));
	HR(IUIAutomationElement_GetCurrentPatternAs(address, UIA_ValuePatternId,
		&IID_IUIAutomationValuePattern, (void**)&value));
	REQUIRE(value);
	HR(IUIAutomationValuePattern_SetValue(value, text));
	IUIAutomationValuePattern_Release(value);
	REQUIRE(SendMessageW(hwnd, ENTER_ADDRESS, 0, 0) == 1);
}

static void check_retired(IUIAutomationElement* row, IUIAutomationSelectionItemPattern* item)
{
	BSTR name = NULL;
	CHECK(IUIAutomationElement_get_CurrentName(row, &name) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(IUIAutomationSelectionItemPattern_Select(item) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	CHECK(IUIAutomationSelectionItemPattern_RemoveFromSelection(item) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
	SysFreeString(name);
}

static void check_selection_transitions(HWND hwnd, IUIAutomation* client, IUIAutomationElement* host)
{
	const int first_check = checks, first_failure = failures;
	REQUIRE(SendMessageW(hwnd, OPEN_DIALOG, 0, 0) == 1);
	IUIAutomationElement* box = find(client, host, UIA_NamePropertyId, L"FileDialog audit");
	REQUIRE(box);
	IUIAutomationElement* list = find(client, box, UIA_HelpTextPropertyId, wide_markers[FILE_LIST]);
	IUIAutomationElement* places = find(client, box, UIA_HelpTextPropertyId, wide_markers[PLACES]);
	REQUIRE(list && places);
	IUIAutomationElement* computer = find(client, places, UIA_NamePropertyId, L"This PC");
	REQUIRE(computer);
	const char* paths[] = {missing, child, "", directory};
	IUIAutomationElement* row = find(client, list, UIA_NamePropertyId, L"same.txt");
	IUIAutomationSelectionItemPattern* item = select_row(row);
	SAFEARRAY* root_id = NULL;
	HR(IUIAutomationElement_GetRuntimeId(row, &root_id));
	REQUIRE(root_id);
	check_focus(row, "selected root file");
	check_selection(client, list, row);
	for (int step = BAD_ADDRESS; step <= ROOT_ADDRESS; ++step) {
		if (step != CHILD_ADDRESS) REQUIRE(SendMessageW(hwnd, EDIT_ADDRESS, 0, 0) == 1);
		IUIAutomationElement* address = find(client, box, UIA_HelpTextPropertyId, wide_markers[ADDRESS]);
		REQUIRE(address);
		check_focus(address, "address edit");
		enter_address(hwnd, address, paths[step]);
		REQUIRE(SendMessageW(hwnd, CHECK_TRANSITION, step, 0) == 1);
		if (step == BAD_ADDRESS) {
			check_focus(address, "rejected address");
			check_selection(client, list, row);
		} else {
			check_absent(client, box, UIA_HelpTextPropertyId, wide_markers[ADDRESS]);
			check_focus(list, "file list after address Enter");
			if (row) {
				check_retired(row, item);
				IUIAutomationSelectionItemPattern_Release(item);
				IUIAutomationElement_Release(row);
			}
			check_selection(client, list, NULL);
			row = find(client, list, UIA_NamePropertyId, L"same.txt");
			if (step == CHILD_ADDRESS) {
				SAFEARRAY* child_id = NULL;
				BOOL same_id = TRUE;
				item = select_row(row);
				HR(IUIAutomationElement_GetRuntimeId(row, &child_id));
				REQUIRE(child_id);
				HR(IUIAutomation_CompareRuntimeIds(client, root_id, child_id, &same_id));
				CHECK(!same_id);
				SafeArrayDestroy(child_id);
				check_focus(row, "selected child file");
				check_selection(client, list, row);
			} else if (step == SHELL_ADDRESS) {
				CHECK(row == NULL);
				if (row) IUIAutomationElement_Release(row);
				row = NULL;
			}
		}
		IUIAutomationElement_Release(address);
	}
	item = select_row(row);
	SafeArrayDestroy(root_id);
	IUIAutomationElement* refresh = find(client, box, UIA_HelpTextPropertyId, wide_markers[REFRESH_BUTTON]);
	REQUIRE(refresh && SendMessageW(hwnd, FOCUS_REFRESH, 0, 0) == 1);
	check_focus(refresh, "Refresh before Invoke");
	invoke_button(refresh);
	REQUIRE(SendMessageW(hwnd, CHECK_REFRESH_FOCUS, 0, 0) == 1);
	check_retired(row, item);
	check_focus(refresh, "Refresh after Invoke");
	check_selection(client, list, NULL);
	IUIAutomationElement* still_computer = find(client, places, UIA_NamePropertyId, L"This PC");
	BOOL same = FALSE;
	REQUIRE(still_computer);
	HR(IUIAutomation_CompareElements(client, still_computer, computer, &same));
	CHECK(same);
	IUIAutomationElement_Release(still_computer);
	IUIAutomationSelectionItemPattern_Release(item);
	IUIAutomationElement_Release(row);
	IUIAutomationElement_Release(refresh);
	IUIAutomationElement_Release(computer);
	IUIAutomationElement_Release(places);
	IUIAutomationElement_Release(list);
	invoke_cancel(client, box, cancel_names[0]);
	CHECK(SendMessageW(hwnd, CHECK_CANCEL, 0, 0) == 1);
	IUIAutomationElement* invoker = find(client, host, UIA_NamePropertyId, L"Audit invoker");
	REQUIRE(invoker);
	check_focus(invoker, "invoker after Cancel Invoke");
	IUIAutomationElement_Release(invoker);
	IUIAutomationElement_Release(box);
	REQUIRE(SendMessageW(hwnd, DESTROY_DIALOG, 0, 0) == 1);
	printf("Directory/shell identity and focus: %d checks, %d failures\n", checks - first_check, failures - first_failure);
}

static void check_remove_selection(HWND hwnd, IUIAutomation* client, IUIAutomationElement* host)
{
	const int first_check = checks, first_failure = failures;
	const wchar_t* const confirms[] = {L"Open", L"Save", L"Selectionner"};
	for (int mode = 0; mode < 3; ++mode) {
		REQUIRE(SendMessageW(hwnd, OPEN_DIALOG, mode, 0) == 1);
		if (mode == 1) REQUIRE(SendMessageW(hwnd, PREPARE_SAVE, 0, 0) == 1);
		IUIAutomationElement* box = find(client, host, UIA_NamePropertyId, L"FileDialog audit");
		REQUIRE(box);
		IUIAutomationElement* list = find(client, box, UIA_HelpTextPropertyId, wide_markers[FILE_LIST]);
		REQUIRE(list);
		IUIAutomationElement* row = find(client, list, UIA_NamePropertyId, mode == 0 ? L"same.txt" : L"child");
		IUIAutomationSelectionItemPattern* item = select_row(row);
		check_selection(client, list, row);
		HR(IUIAutomationSelectionItemPattern_RemoveFromSelection(item));
		HR(IUIAutomationSelectionItemPattern_RemoveFromSelection(item));
		BOOL selected = TRUE;
		HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(item, &selected));
		CHECK(!selected);
		check_selection(client, list, NULL);
		REQUIRE(SendMessageW(hwnd, CHECK_DESELECTION, mode, 0) == 1);
		IUIAutomationElement* ok = find(client, box, UIA_NamePropertyId, confirms[mode]);
		invoke_button(ok);
		REQUIRE(SendMessageW(hwnd, CHECK_SUBMIT, mode, 0) == 1);
		IUIAutomationElement_Release(ok);
		IUIAutomationSelectionItemPattern_Release(item);
		IUIAutomationElement_Release(row);
		IUIAutomationElement_Release(list);
		IUIAutomationElement_Release(box);
		REQUIRE(SendMessageW(hwnd, DESTROY_DIALOG, 0, 0) == 1);
	}
	printf("Native selection removal: %d checks, %d failures\n", checks - first_check, failures - first_failure);
}

static void check_renamed_folders(HWND hwnd, IUIAutomation* client, IUIAutomationElement* host)
{
	const wchar_t* const confirms[] = {L"Open", L"Save", L"Selectionner"};
	const char* const targets[] = {"Open", "Save", "Select Folder (selected)", "Select Folder (current)"};
	for (int target = RENAME_OPEN; target <= RENAME_CURRENT; ++target) {
		const int first_check = checks, first_failure = failures;
		int mode = target == RENAME_CURRENT ? RENAME_SELECTED : target;
		REQUIRE(SendMessageW(hwnd, OPEN_DIALOG, mode, 0) == 1);
		if (target == RENAME_SAVE) REQUIRE(SendMessageW(hwnd, PREPARE_SAVE, 0, 0) == 1);
		IUIAutomationElement* box = find(client, host, UIA_NamePropertyId, L"FileDialog audit");
		REQUIRE(box);
		IUIAutomationElement* ok = find(client, box, UIA_NamePropertyId, confirms[mode]);
		REQUIRE(ok);
		if (target != RENAME_CURRENT) {
			IUIAutomationElement* list = find(client, box, UIA_HelpTextPropertyId, wide_markers[FILE_LIST]);
			REQUIRE(list);
			IUIAutomationElement* row = find(client, list, UIA_NamePropertyId, L"child");
			IUIAutomationSelectionItemPattern* item = select_row(row);
			check_selection(client, list, row);
			IUIAutomationSelectionItemPattern_Release(item);
			IUIAutomationElement_Release(row);
			IUIAutomationElement_Release(list);
		}
		wchar_t tip_name[512];
		REQUIRE(SendMessageW(hwnd, PREPARE_RENAME, target, (LPARAM)tip_name) == 1);
		HR(IUIAutomationElement_SetFocus(ok));
		REQUIRE((child_moved = !!MoveFileExA(child, moved_child, 0)));
		REQUIRE(GetFileAttributesA(child) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND);
		REQUIRE(SendMessageW(hwnd, COMMIT_RENAMED, target, 0) == 1);
		check_absent(client, host, UIA_NamePropertyId, tip_name);
		invoke_button(ok);
		REQUIRE(SendMessageW(hwnd, CHECK_RENAMED, target, 0) == 1);
		IUIAutomationElement* tip = find(client, host, UIA_NamePropertyId, tip_name);
		CHECK(tip != NULL);
		if (tip) IUIAutomationElement_Release(tip);
		REQUIRE(MoveFileExA(moved_child, child, 0));
		child_moved = 0;
		invoke_button(ok);
		REQUIRE(SendMessageW(hwnd, CHECK_RESTORED, target, 0) == 1);
		check_absent(client, host, UIA_NamePropertyId, tip_name);
		IUIAutomationElement_Release(ok);
		IUIAutomationElement_Release(box);
		REQUIRE(SendMessageW(hwnd, DESTROY_DIALOG, 0, 0) == 1);
		printf("Renamed folder %s: %d checks, %d failures\n", targets[target],
			checks - first_check, failures - first_failure);
	}
}

static DWORD WINAPI client_thread(void* user)
{
	HWND hwnd = user;
	IUIAutomation* client = NULL;
	IUIAutomationElement* host = NULL;
	wchar_t wide_directory[80];
	REQUIRE(SetThreadDesktop(GetThreadDesktop(GetWindowThreadProcessId(hwnd, NULL))));
	REQUIRE(MultiByteToWideChar(CP_UTF8, 0, directory, -1, wide_directory, 80));
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, hwnd, &host));
	REQUIRE(host);
	for (int mode = 0; mode < 3; ++mode) {
		REQUIRE(SendMessageW(hwnd, OPEN_DIALOG, (WPARAM)mode, 0) == 1);
		IUIAutomationElement* box = find(client, host, UIA_NamePropertyId, L"FileDialog audit");
		REQUIRE(box);
		check_absent(client, box, UIA_HelpTextPropertyId, wide_markers[ADDRESS]);
		IUIAutomationElement* name = check_field(hwnd, client, box, mode, NAME, mode == 1, mode == 2, NULL);
		if (mode == 2) check_absent(client, box, UIA_HelpTextPropertyId, wide_markers[FILTER]);
		else {
			IUIAutomationElement* filter = check_field(hwnd, client, box, mode, FILTER, FALSE, FALSE, NULL);
			IUIAutomationElement_Release(filter);
		}
		REQUIRE(SendMessageW(hwnd, EDIT_ADDRESS, 0, 0) == 1);
		IUIAutomationElement* address = check_field(hwnd, client, box, mode, ADDRESS, TRUE, FALSE, wide_directory);
		IUIAutomationElement_Release(address);
		check_navigation(hwnd, client, box, mode);
		invoke_cancel(client, box, cancel_names[mode]);
		CHECK(SendMessageW(hwnd, CHECK_CANCEL, 0, 0) == 1);
		check_absent(client, host, UIA_NamePropertyId, L"FileDialog audit");
		REQUIRE(SendMessageW(hwnd, DESTROY_DIALOG, 0, 0) == 1);
		BSTR stale = NULL;
		CHECK(IUIAutomationElement_get_CurrentName(name, &stale) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE);
		SysFreeString(stale);
		IUIAutomationElement_Release(name);
		IUIAutomationElement_Release(box);
	}
	check_save_address(hwnd, client, host);
	check_selection_transitions(hwnd, client, host);
	check_remove_selection(hwnd, client, host);
	check_renamed_folders(hwnd, client, host);
	/* An invoker disabled or destroyed during the modal session cannot take focus. */
	for (LPARAM action = 1; action <= 2; ++action) {
		REQUIRE(SendMessageW(hwnd, OPEN_DIALOG, 0, action) == 1);
		IUIAutomationElement* box = find(client, host, UIA_NamePropertyId, L"FileDialog audit");
		REQUIRE(box);
		invoke_cancel(client, box, cancel_names[0]);
		CHECK(SendMessageW(hwnd, CHECK_CANCEL, 1, 0) == 1);
		REQUIRE(SendMessageW(hwnd, DESTROY_DIALOG, 0, 0) == 1);
		IUIAutomationElement_Release(box);
	}
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return failures ? 2 : 0;
}

int main(void)
{
	wchar_t desktop_name[64];
	const DWORD pid = GetCurrentProcessId();
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	const WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.FileDialog.UIA.Probe"};
	const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_test_proxy_state_t proxy;
	xui_widget root;
	xui_font font = NULL;
	DWORD result;
	setvbuf(stdout, NULL, _IONBF, 0);
	snprintf(directory, sizeof(directory), "file_dialog_uia_fixture_%lu", (unsigned long)pid);
	REQUIRE(!atexit(remove_fixture) && (owns_directory = !!CreateDirectoryA(directory, NULL)));
	snprintf(child, sizeof(child), "%s\\child", directory);
	snprintf(moved_child, sizeof(moved_child), "%s\\moved-child", directory);
	snprintf(added, sizeof(added), "%s\\%s", child, added_name);
	snprintf(missing, sizeof(missing), "%s\\missing", directory);
	snprintf(file_in_root, sizeof(file_in_root), "%s\\same.txt", directory);
	snprintf(file_in_child, sizeof(file_in_child), "%s\\same.txt", child);
	REQUIRE((owns_child = !!CreateDirectoryA(child, NULL)));
	REQUIRE((owns_file_in_root = create_fixture_file(file_in_root)));
	REQUIRE((owns_file_in_child = create_fixture_file(file_in_child)));
	swprintf(desktop_name, sizeof(desktop_name) / sizeof(*desktop_name), L"XUI-FileDialog-UIA-%lu", pid);
	HDESK desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	REQUIRE(desktop && SetThreadDesktop(desktop) && ImmDisableIME(0));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	REQUIRE(RegisterClassW(&wc));
	HWND hwnd = CreateWindowW(wc.lpszClassName, L"FileDialog accessibility audit", WS_POPUP,
		12, 12, WIDTH, HEIGHT, NULL, NULL, wc.hInstance, NULL);
	REQUIRE(hwnd);
	ShowWindow(hwnd, SW_SHOWNOACTIVATE);
	SetFocus(hwnd);
	REQUIRE(GetFocus() == hwnd);
	xuiTestProxyInit(&proxy);
	OK(xuiCreateEx(&desc, &context));
	OK(xuiSetProxy(context, &proxy.tProxy));
	OK(xuiInputViewport(context, WIDTH, HEIGHT));
	OK(proxy.tProxy.fontLoadMemory(&proxy.tProxy, &font, "uia", 3, 16, XUI_FONT_FORMAT_TTF));
	OK(xuiSetDefaultFont(context, font));
	OK(xuiWidgetCreate(context, &root));
	OK(xuiSetRootWidget(context, root));
	OK(xuiWidgetCreate(context, &owner));
	OK(xuiWidgetAddChild(root, owner));
	OK(xuiWidgetSetRect(owner, (xui_rect_t){12, 12, 100, 30}));
	OK(xuiWidgetSetFocusable(owner, 1));
	OK(xuiWidgetSetAccessibleName(owner, "Audit invoker"));
	OK(xuiSetFocusWidget(context, owner));
	OK(xuiLayout(context));
	OK(xuiInternalNativeAccessibilityBind(context, hwnd, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	const DWORD started = GetTickCount();
	HANDLE thread = CreateThread(NULL, 0, client_thread, hwnd, 0, NULL);
	REQUIRE(thread);
	while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
		MSG msg;
		REQUIRE(GetTickCount() - started < 20000);
		MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT);
		while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
	}
	REQUIRE(GetExitCodeThread(thread, &result));
	CloseHandle(thread);
	OK(xuiDestroyChecked(context));
	proxy.tProxy.fontDestroy(&proxy.tProxy, font);
	DestroyWindow(hwnd);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	REQUIRE(SetThreadDesktop(original) && CloseDesktop(desktop));
	printf("FileDialog Win32 UIA: %d checks, %d failures\n", checks, failures);
	return (int)result;
}
