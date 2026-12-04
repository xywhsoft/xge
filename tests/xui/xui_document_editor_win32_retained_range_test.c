#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "xui_document_ui.h"
#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define REQUIRE(e) do { if (!(e)) { \
    fprintf(stderr, "DocumentEditor retained range setup line %d: %s\n", __LINE__, #e); ExitProcess(2); \
} } while (0)
#define HR(e) do { HRESULT h_ = (e); if (FAILED(h_)) { \
    fprintf(stderr, "DocumentEditor retained range line %d: %08lx (%s)\n", \
        __LINE__, (unsigned long)h_, #e); ExitProcess(2); \
} } while (0)

enum { JOIN_PARAGRAPHS = WM_APP + 1, PUBLISH, UNDO, REDO, REVISION };
static const char original[] = "Keep these several wrapped words and then abcde\n\nfghij\n\nlater\n";
static const char joined[] = "Keep these several wrapped words and then abcZhij\n\nlater\n";
static const wchar_t needle[] = L"these several wrapped words";
static xui_context context;
static xui_widget editor;
static xui_document document;
static unsigned checks, failures;

static void check(int passed, const char* label)
{
    ++checks;
    if (!passed) { ++failures; fprintf(stderr, "FAIL: %s\n", label); }
}

static int source_is(const char* expected)
{
    xui_document_snapshot snapshot;
    char actual[sizeof(original)];
    uint64_t bytes;
    REQUIRE(xuiDocumentAcquireSnapshot(document, &snapshot) == XUI_OK);
    REQUIRE(xuiDocumentSnapshotCopySource(snapshot, actual, sizeof(actual), &bytes) == XUI_OK);
    xuiDocumentSnapshotRelease(snapshot);
    return bytes == strlen(expected) && memcmp(actual, expected, (size_t)bytes) == 0;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
    switch (message) {
    case JOIN_PARAGRAPHS: {
        xui_document_snapshot snapshot;
        xui_doc_range_t a, b;
        uint64_t found;
        REQUIRE(xuiDocumentAcquireSnapshot(document, &snapshot) == XUI_OK);
        REQUIRE(xuiDocumentSnapshotFind(snapshot, XUI_DOC_SEMANTIC, "abcde", 5, NULL,
            &a, 1, &found) == XUI_OK && found == 1);
        REQUIRE(xuiDocumentSnapshotFind(snapshot, XUI_DOC_SEMANTIC, "fghij", 5, NULL,
            &b, 1, &found) == XUI_OK && found == 1);
        xuiDocumentSnapshotRelease(snapshot);
        a.tAnchor.iOffset += 3;
        a.tCaret = b.tAnchor;
        a.tCaret.iOffset += 2;
        REQUIRE(xuiDocumentViewSetSelection(editor, &a) == XUI_OK);
        REQUIRE(xuiDocumentEditorInsertText(editor, "Z", 1) == XUI_OK);
        return xuiDocumentHasPrepare(document) && source_is(original);
    }
    case PUBLISH: {
        ULONGLONG start = GetTickCount64();
        int result;
        do {
            result = xuiDocumentEditorFlush(editor);
            if (result != XUI_DOC_ERROR_BUSY) break;
            Sleep(1);
        } while (GetTickCount64() - start < 5000);
        REQUIRE(result == XUI_OK);
        return !xuiDocumentHasPrepare(document) && source_is(joined);
    }
    case UNDO:
        REQUIRE(xuiDocumentEditorExecute(editor, XUI_DOC_EDIT_UNDO) == XUI_OK);
        return source_is(original);
    case REDO:
        REQUIRE(xuiDocumentEditorExecute(editor, XUI_DOC_EDIT_REDO) == XUI_OK);
        return source_is(joined);
    case REVISION:
        return (LRESULT)xuiDocumentGetRevision(document);
    default:
        return DefWindowProcW(window, message, wp, lp);
    }
}

static int text_is(IUIAutomationTextRange* range, const wchar_t* expected)
{
    BSTR actual = NULL;
    HR(IUIAutomationTextRange_GetText(range, -1, &actual));
    int same = actual && wcscmp(actual, expected) == 0;
    if (!same) fprintf(stderr, "UIA range text: got %lu UTF-16 units, expected %zu\n",
        (unsigned long)SysStringLen(actual), wcslen(expected));
    SysFreeString(actual);
    return same;
}

static int selection_matches(IUIAutomationTextPattern* text)
{
    IUIAutomationTextRangeArray* selections = NULL;
    int count;
    HR(IUIAutomationTextPattern_GetSelection(text, &selections));
    REQUIRE(selections);
    HR(IUIAutomationTextRangeArray_get_Length(selections, &count));
    int same = 0;
    if (count == 1) {
        IUIAutomationTextRange* selected = NULL;
        HR(IUIAutomationTextRangeArray_GetElement(selections, 0, &selected));
        REQUIRE(selected);
        same = text_is(selected, needle);
        IUIAutomationTextRange_Release(selected);
    }
    IUIAutomationTextRangeArray_Release(selections);
    return same;
}

static int spans_wrapped_rows(IUIAutomationTextRange* range)
{
    SAFEARRAY* rects = NULL;
    LONG low, high;
    double* coordinates;
    int wrapped = 0;
    HR(IUIAutomationTextRange_GetBoundingRectangles(range, &rects));
    REQUIRE(rects);
    HR(SafeArrayGetLBound(rects, 1, &low));
    HR(SafeArrayGetUBound(rects, 1, &high));
    HR(SafeArrayAccessData(rects, (void**)&coordinates));
    for (LONG i = 4; i + 3 <= high - low; i += 4)
        if (coordinates[i + 1] != coordinates[1]) wrapped = 1;
    HR(SafeArrayUnaccessData(rects));
    HR(SafeArrayDestroy(rects));
    return wrapped;
}

static int client(HWND window)
{
    IUIAutomation* automation = NULL;
    IUIAutomationElement *host = NULL, *element = NULL;
    IUIAutomationCondition* named = NULL;
    IUIAutomationTextPattern* text = NULL;
    IUIAutomationTextRange *whole = NULL, *retained = NULL, *clone = NULL;
    VARIANT name = {.vt = VT_BSTR, .bstrVal = SysAllocString(L"Audit DocumentEditor")};
    BSTR query = SysAllocString(needle);
    LRESULT revision = SendMessageW(window, REVISION, 0, 0);
    REQUIRE(name.bstrVal && query && revision > 0);
    HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER,
        &IID_IUIAutomation, (void**)&automation));
    HR(IUIAutomation_ElementFromHandle(automation, window, &host));
    REQUIRE(host);
    HR(IUIAutomation_CreatePropertyCondition(automation, UIA_NamePropertyId, name, &named));
    HR(IUIAutomationElement_FindFirst(host, TreeScope_Descendants, named, &element));
    REQUIRE(element);
    HR(IUIAutomationElement_GetCurrentPattern(element, UIA_TextPatternId, (IUnknown**)&text));
    REQUIRE(text);
    HR(IUIAutomationTextPattern_get_DocumentRange(text, &whole));
    REQUIRE(whole);
    HR(IUIAutomationTextRange_FindText(whole, query, FALSE, FALSE, &retained));
    REQUIRE(retained);
    HR(IUIAutomationTextRange_Clone(retained, &clone));
    REQUIRE(clone);
    check(text_is(retained, needle), "committed range has exact text");
    check(spans_wrapped_rows(retained), "committed range spans multiple visual rows");

    REQUIRE(SendMessageW(window, JOIN_PARAGRAPHS, 0, 0) == 1);
    check(SendMessageW(window, REVISION, 0, 0) == revision, "join is still provisional");
    check(text_is(retained, needle), "retained range follows the preview");
    HR(IUIAutomationTextRange_Select(retained));
    check(selection_matches(text), "native selection matches the retained range before publication");
    check(SendMessageW(window, REVISION, 0, 0) == revision, "native selection did not publish the edit");

    check(SendMessageW(window, PUBLISH, 0, 0) == 1, "published join has exact Markdown");
    check(SendMessageW(window, REVISION, 0, 0) == revision + 1, "join published exactly one revision");
    check(text_is(retained, needle) && text_is(clone, needle), "both retained ranges follow publication");
    check(spans_wrapped_rows(retained), "published range still spans multiple visual rows");
    check(selection_matches(text), "native selection survives publication without selecting again");
    HR(IUIAutomationTextRange_Select(clone));
    check(selection_matches(text), "the clone can still select after publication");
    check(SendMessageW(window, UNDO, 0, 0) == 1, "Undo restores the exact original Markdown");
    check(SendMessageW(window, REDO, 0, 0) == 1, "Redo restores the exact joined Markdown");

    printf("DocumentEditor Win32 retained range: %u checks, %u failures\n", checks, failures);
    IUIAutomationTextRange_Release(clone);
    IUIAutomationTextRange_Release(retained);
    IUIAutomationTextRange_Release(whole);
    IUIAutomationTextPattern_Release(text);
    IUIAutomationElement_Release(element);
    IUIAutomationCondition_Release(named);
    IUIAutomationElement_Release(host);
    IUIAutomation_Release(automation);
    VariantClear(&name);
    SysFreeString(query);
    CoUninitialize();
    return failures != 0;
}

int main(int argc, char** argv)
{
    if (argc == 3 && !strcmp(argv[1], "--client"))
        return client((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10));
    REQUIRE(argc == 1);
    HDESK original_desktop = GetThreadDesktop(GetCurrentThreadId());
    wchar_t desktop_name[64], executable[MAX_PATH], command[MAX_PATH + 80];
    REQUIRE(swprintf(desktop_name, COUNT(desktop_name), L"XUI-DocEditorRange-%lu", GetCurrentProcessId()) > 0);
    HDESK desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
    REQUIRE(desktop && SetThreadDesktop(desktop));
    HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
    WNDCLASSW wc = {.lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL),
        .lpszClassName = L"XUI.DocumentEditor.RetainedRange"};
    REQUIRE(RegisterClassW(&wc));
    HWND window = CreateWindowW(wc.lpszClassName, L"DocumentEditor retained range",
        WS_OVERLAPPEDWINDOW, 0, 0, 380, 420, NULL, NULL, wc.hInstance, NULL);
    RECT bounds;
    REQUIRE(window && GetClientRect(window, &bounds));
    xui_test_proxy_state_t proxy;
    xui_font font;
    xuiTestProxyInit(&proxy);
    REQUIRE(xuiCreate(&context) == XUI_OK && xuiSetProxy(context, &proxy.tProxy) == XUI_OK);
    REQUIRE(proxy.tProxy.fontLoadFile(&proxy.tProxy, &font, "test.ttf", 16, 0) == XUI_OK);
    REQUIRE(xuiSetDefaultFont(context, font) == XUI_OK &&
        xuiSetViewportSize(context, bounds.right, bounds.bottom) == XUI_OK);
    xui_doc_desc_t doc = {.iSize = sizeof(doc), .iProfile = XUI_DOCUMENT_MARKDOWN};
    REQUIRE(xuiDocumentCreate(&doc, &document) == XUI_OK);
    REQUIRE(xuiDocumentLoadMarkdown(document, original, sizeof(original) - 1) == XUI_OK);
    REQUIRE(xuiDocumentClearHistory(document) == XUI_OK);
    xui_doc_editor_desc_t desc = {.iSize = sizeof(desc), .iMode = XUI_DOC_VISUAL,
        .iAsyncSourceThresholdBytes = 1, .tView = {.iSize = sizeof(desc.tView), .pDocument = document}};
    xui_widget root;
    REQUIRE(xuiWidgetCreate(context, &root) == XUI_OK && xuiSetRootWidget(context, root) == XUI_OK);
    REQUIRE(xuiDocumentEditorCreate(context, &desc, &editor) == XUI_OK);
    REQUIRE(xuiWidgetAddChild(root, editor) == XUI_OK);
    REQUIRE(xuiWidgetSetAccessibleName(editor, "Audit DocumentEditor") == XUI_OK);
    REQUIRE(xuiWidgetSetRect(editor, (xui_rect_t){10, 10, 160, 310}) == XUI_OK);
    REQUIRE(xuiLayout(context) == XUI_OK && xuiUpdate(context, 0.0f) == XUI_OK);
    REQUIRE(xuiInternalNativeAccessibilityBind(context, window,
        (xui_rect_t){0, 0, bounds.right, bounds.bottom}) == XUI_OK);
    ShowWindow(window, SW_SHOWNOACTIVATE);

    DWORD length = GetModuleFileNameW(NULL, executable, COUNT(executable));
    REQUIRE(length > 0 && length < COUNT(executable));
    REQUIRE(swprintf(command, COUNT(command), L"\"%ls\" --client %llu", executable,
        (unsigned long long)(UINT_PTR)window) > 0);
    STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop_name};
    PROCESS_INFORMATION child;
    REQUIRE(CreateProcessW(executable, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
    CloseHandle(child.hThread);
    ULONGLONG start = GetTickCount64();
    DWORD wait, result;
    while ((wait = MsgWaitForMultipleObjects(1, &child.hProcess, FALSE, 50, QS_ALLINPUT)) != WAIT_OBJECT_0) {
        REQUIRE(wait == WAIT_TIMEOUT || wait == WAIT_OBJECT_0 + 1);
        if (GetTickCount64() - start >= 20000) {
            (void)TerminateProcess(child.hProcess, 2);
            REQUIRE(0 && "remote UIA client timed out");
        }
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
    REQUIRE(GetExitCodeProcess(child.hProcess, &result));
    CloseHandle(child.hProcess);
    xuiDestroy(context);
    xuiDocumentRelease(document);
    proxy.tProxy.fontDestroy(&proxy.tProxy, font);
    DestroyWindow(window);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    CoUninitialize();
    REQUIRE(SetThreadDesktop(original_desktop) && CloseDesktop(desktop));
    return (int)result;
}
