#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include "xui_document_ui.h"
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 360, HEIGHT = 240, ROWS = 24, TAIL = ROWS - 1 };
enum { COMMAND = WM_APP + 1 };
enum { TEXT_SELECTION, CELL_SELECTION, NO_ROW, CHECK_CELL_TEXT, COLLAPSE, DISABLE, ENABLE, CUSTOM_PROVIDER };

static xui_context context;
static xui_widget list;
static int failures;

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "MessageList UIA line %d: %s\n", __LINE__, #c); failures++; } } while (0)
#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "MessageList UIA setup line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define OK(c) REQUIRE((c) == XUI_OK)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr, "MessageList UIA line %d: %08lx: %s\n", __LINE__, (unsigned long)hr_, #c); ExitProcess(2); } } while (0)

static uint64_t find_id(int ordinal, int role)
{
	int count = xuiWidgetGetAccessibleNodeCountChecked(list);
	for (int i = ordinal; i < count; i++) {
		xui_accessible_node_t node = {.iSize = sizeof(node)};
		OK(xuiWidgetGetAccessibleNode(list, i, &node));
		if (role == 0 || node.iRole == role) return node.iId;
	}
	REQUIRE(0);
	return 0;
}

static int custom_count(xui_widget widget, void* user)
{
	(void)widget;
	(void)user;
	return 2;
}

static int custom_get(xui_widget widget, int index, xui_accessible_node_t* node, void* user)
{
	(void)user;
	node->iId = index ? 50000 : 1;
	node->iParentId = index ? 1 : 0;
	node->iRole = index ? XUI_ACCESSIBLE_ROLE_LIST_ITEM : XUI_ACCESSIBLE_ROLE_LIST;
	node->sName = index ? "Custom row" : "Message selection";
	node->tBounds = xuiWidgetGetWorldRect(widget);
	if (index) node->iState = XUI_ACCESSIBLE_STATE_SELECTED | XUI_ACCESSIBLE_STATE_SELECTABLE;
	return XUI_OK;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM command, LPARAM arg)
{
	if (message != COMMAND) return DefWindowProcW(window, message, command, arg);
	switch (command) {
	case TEXT_SELECTION:
		OK(xuiWidgetPerformAccessibleSelection(list, find_id(1, 0), 0, 5));
		return xuiMessageListSetSelected(list, TAIL);
	case CELL_SELECTION:
		OK(xuiWidgetPerformAccessibleAction(list, find_id(2, XUI_ACCESSIBLE_ROLE_CELL),
			XUI_ACCESSIBLE_ACTION_SET_SELECTION, NULL));
		return xuiMessageListSetSelected(list, TAIL);
	case NO_ROW:
		return xuiMessageListSetSelected(list, -1);
	case CHECK_CELL_TEXT: {
		char text[32] = {0};
		return xuiMessageListGetSelectedText(list, text, sizeof(text)) > 0 && !strcmp(text, "Item");
	}
	case COLLAPSE:
		return xuiWidgetPerformAccessibleAction(list, find_id(2, 0), XUI_ACCESSIBLE_ACTION_COLLAPSE, NULL);
	case DISABLE:
		return xuiWidgetSetEnabled(list, 0);
	case ENABLE:
		return xuiWidgetSetEnabled(list, 1);
	case CUSTOM_PROVIDER:
		return xuiWidgetSetAccessibilityProvider(list, custom_count, custom_get, NULL, NULL);
	}
	return XUI_ERROR_INVALID_ARGUMENT;
}

static IUIAutomationElement* find_named(IUIAutomation* client, IUIAutomationElement* host, const wchar_t* name)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* element = NULL;
	VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
	REQUIRE(value.bstrVal);
	HR(IUIAutomation_CreatePropertyCondition(client, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, condition, &element));
	IUIAutomationCondition_Release(condition);
	REQUIRE(element);
	return element;
}

static IUIAutomationSelectionItemPattern* selection_item(IUIAutomationElement* element)
{
	IUIAutomationSelectionItemPattern* item = NULL;
	HR(IUIAutomationElement_GetCurrentPatternAs(element, UIA_SelectionItemPatternId,
		&IID_IUIAutomationSelectionItemPattern, (void**)&item));
	REQUIRE(item);
	return item;
}

static int only_selected(IUIAutomationSelectionPattern* selection, const wchar_t* expected, const char* label)
{
	IUIAutomationElementArray* array = NULL;
	int count = 0, pass;
	BSTR name = NULL;
	HR(IUIAutomationSelectionPattern_GetCurrentSelection(selection, &array));
	if (array) {
		HR(IUIAutomationElementArray_get_Length(array, &count));
		if (count == 1) {
			IUIAutomationElement* entry = NULL;
			HR(IUIAutomationElementArray_GetElement(array, 0, &entry));
			REQUIRE(entry);
			HR(IUIAutomationElement_get_CurrentName(entry, &name));
			IUIAutomationElement_Release(entry);
		}
		IUIAutomationElementArray_Release(array);
	}
	pass = expected ? count == 1 && name && wcscmp(name, expected) == 0 : count == 0;
	printf("%s: selected=%d name=%ls match=%d\n", label, count, name ? name : L"(none)", pass);
	SysFreeString(name);
	return pass;
}

static int is_selected(IUIAutomationSelectionItemPattern* item)
{
	BOOL flag = FALSE;
	HR(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(item, &flag));
	return !!flag;
}

static DWORD WINAPI client_thread(void* user)
{
	HWND window = user;
	IUIAutomation* client = NULL;
	IUIAutomationElement *host = NULL, *view, *first, *tail, *owner = NULL;
	IUIAutomationSelectionPattern* selection = NULL;
	IUIAutomationSelectionItemPattern *first_item, *tail_item;
	BOOL flag, same;

	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
	HR(IUIAutomation_ElementFromHandle(client, window, &host));
	REQUIRE(host);
	view = find_named(client, host, L"Message selection");
	first = find_named(client, view, L"Plain message");
	tail = find_named(client, view, L"Tail message");
	first_item = selection_item(first);
	tail_item = selection_item(tail);
	HR(IUIAutomationSelectionItemPattern_get_CurrentSelectionContainer(first_item, &owner));
	REQUIRE(owner);
	HR(IUIAutomation_CompareElements(client, view, owner, &same));
	CHECK(same);
	IUIAutomationElement_Release(owner);
	HR(IUIAutomationElement_GetCurrentPatternAs(view, UIA_SelectionPatternId,
		&IID_IUIAutomationSelectionPattern, (void**)&selection));
	REQUIRE(selection);
	HR(IUIAutomationSelectionPattern_get_CurrentCanSelectMultiple(selection, &flag));
	CHECK(!flag);
	HR(IUIAutomationSelectionPattern_get_CurrentIsSelectionRequired(selection, &flag));
	CHECK(!flag);
	CHECK(only_selected(selection, NULL, "initial"));

	OK(SendMessageW(window, COMMAND, TEXT_SELECTION, 0));
	CHECK(only_selected(selection, L"Tail message", "text highlighted in another row"));
	CHECK(is_selected(tail_item) && !is_selected(first_item));
	OK(SendMessageW(window, COMMAND, CELL_SELECTION, 0));
	CHECK(only_selected(selection, L"Tail message", "inner document cell highlighted"));
	OK(SendMessageW(window, COMMAND, NO_ROW, 0));
	CHECK(only_selected(selection, NULL, "document still selected without any list row"));
	CHECK(SUCCEEDED(IUIAutomationSelectionItemPattern_AddToSelection(first_item)));
	CHECK(only_selected(selection, L"Plain message", "add to empty single selection"));
	CHECK(FAILED(IUIAutomationSelectionItemPattern_AddToSelection(tail_item)));
	CHECK(SUCCEEDED(IUIAutomationSelectionItemPattern_Select(tail_item)));
	CHECK(only_selected(selection, L"Tail message", "replacement selection"));
	CHECK(SendMessageW(window, COMMAND, CHECK_CELL_TEXT, 0));
	OK(SendMessageW(window, COMMAND, COLLAPSE, 0));
	CHECK(only_selected(selection, L"Tail message", "same row after preceding document folds"));
	CHECK(is_selected(tail_item));

	OK(SendMessageW(window, COMMAND, DISABLE, 0));
	HR(IUIAutomationElement_get_CurrentIsEnabled(tail, &flag));
	CHECK(!flag && FAILED(IUIAutomationSelectionItemPattern_RemoveFromSelection(tail_item)));
	OK(SendMessageW(window, COMMAND, ENABLE, 0));
	CHECK(SUCCEEDED(IUIAutomationSelectionItemPattern_RemoveFromSelection(tail_item)));
	CHECK(only_selected(selection, NULL, "remove selected row"));
	OK(SendMessageW(window, COMMAND, CUSTOM_PROVIDER, 0));
	CHECK(only_selected(selection, L"Custom row", "custom provider delegation"));

	IUIAutomationSelectionItemPattern_Release(tail_item);
	IUIAutomationSelectionItemPattern_Release(first_item);
	IUIAutomationSelectionPattern_Release(selection);
	IUIAutomationElement_Release(tail);
	IUIAutomationElement_Release(first);
	IUIAutomationElement_Release(view);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(client);
	CoUninitialize();
	return failures ? 1 : 0;
}

int main(void)
{
	static const char markdown[] = "| Item |\n| --- |\n| Picked cell |\n";
	const xui_doc_desc_t doc_desc = {.iSize = sizeof(doc_desc), .iProfile = XUI_DOCUMENT_MARKDOWN};
	WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"XUI.MessageList.Selection"};
	xui_test_proxy_state_t proxy;
	xui_font font = NULL;
	xui_widget root;
	xui_document document = NULL;
	xui_message_node_t* rows = calloc(ROWS, sizeof(*rows));
	HWND window;
	HANDLE thread;
	MSG message;
	DWORD started, result;

	setvbuf(stdout, NULL, _IONBF, 0);
	REQUIRE(rows);
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	REQUIRE(RegisterClassW(&wc));
	window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, wc.lpszClassName, L"Message selection",
		WS_POPUP, 20, 20, WIDTH, HEIGHT, NULL, NULL, wc.hInstance, NULL);
	REQUIRE(window);
	for (int i = 0; i < ROWS; i++)
		rows[i] = (xui_message_node_t){.iSize = sizeof(*rows), .iType = XUI_MESSAGE_NODE_OTHER,
			.sText = "message body"};
	rows[0].sSender = "Plain message";
	rows[1] = (xui_message_node_t){.iSize = sizeof(*rows), .iType = XUI_MESSAGE_NODE_AUXILIARY,
		.iFlags = XUI_MESSAGE_NODE_FLAG_COLLAPSIBLE, .sId = "document", .sTitle = "Embedded document"};
	rows[TAIL].sSender = "Tail message";
	xuiTestProxyInit(&proxy);
	OK(xuiCreate(&context));
	OK(xuiSetProxy(context, &proxy.tProxy));
	OK(proxy.tProxy.fontLoadMemory(&proxy.tProxy, &font, NULL, 0, 14, 0));
	OK(xuiSetDefaultFont(context, font));
	OK(xuiSetViewportSize(context, WIDTH, HEIGHT));
	OK(xuiWidgetCreate(context, &root));
	OK(xuiSetRootWidget(context, root));
	OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL));
	OK(xuiMessageListCreate(context, &list, NULL));
	OK(xuiWidgetAddChild(root, list));
	OK(xuiWidgetSetRect(list, (xui_rect_t){20, 20, 320, 180}));
	OK(xuiWidgetSetAccessibleName(list, "Message selection"));
	OK(xuiMessageListSetAutoScroll(list, 0));
	OK(xuiMessageListSetNodes(list, rows, ROWS));
	free(rows);
	OK(xuiDocumentCreate(&doc_desc, &document));
	OK(xuiDocumentLoadMarkdown(document, markdown, sizeof(markdown) - 1));
	OK(xuiMessageListSetNodeDocument(list, "document", &(xui_message_document_desc_t){
		.iSize = sizeof(xui_message_document_desc_t), .pDocument = document}));
	xuiDocumentRelease(document);
	OK(xuiLayout(context));
	OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	REQUIRE(SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0,
		SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW));
	thread = CreateThread(NULL, 0, client_thread, window, 0, NULL);
	REQUIRE(thread);
	started = GetTickCount();
	while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
		REQUIRE(GetTickCount() - started < 30000);
		REQUIRE(MsgWaitForMultipleObjects(1, &thread, FALSE, 50, QS_ALLINPUT) != WAIT_FAILED);
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	REQUIRE(GetExitCodeThread(thread, &result));
	CloseHandle(thread);
	xuiDestroy(context);
	proxy.tProxy.fontDestroy(&proxy.tProxy, font);
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	printf("MessageList Win32 row selection: %d failures\n", failures);
	return (int)result;
}
