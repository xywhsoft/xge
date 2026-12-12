#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <oleauto.h>
#include <oleacc.h>
#include <uiautomation.h>
#include <stdio.h>
#include <wchar.h>

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define REQUIRE(e) do { if (!(e)) { fprintf(stderr, "Runtime UIA line %d: %s (win32=%lu)\n", __LINE__, #e, GetLastError()); ExitProcess(2); } } while (0)
#define HR(e) do { HRESULT h = (e); if (FAILED(h)) { fprintf(stderr, "Runtime UIA line %d: %s (hr=%08lx)\n", __LINE__, #e, (unsigned long)h); ExitProcess(2); } } while (0)

enum { EDITOR, LIVE, SOURCE, VISUAL, CLIP, TARGETS };
static const wchar_t* const names[TARGETS] = {
    L"RTL Markdown editor", L"Live Markdown", L"Source", L"Visual", L"Clip viewport"
};
static const wchar_t prefix[] = L"XUI-Runtime-";
static volatile LONG provider_pid, events[TARGETS], bad_focus;
static int failures;

static void check(const char* label, int target, int passed)
{
    printf("%s %ls: %s\n", label, names[target], passed ? "PASS" : "FAIL");
    failures += !passed;
}

static int identify(BSTR name, CONTROLTYPEID role)
{
    for (int i = 0; name && i < TARGETS; ++i)
        if (role == (i == EDITOR ? UIA_EditControlTypeId : UIA_ButtonControlTypeId) &&
            !wcscmp(name, names[i])) return i;
    return -1;
}

static ULONG STDMETHODCALLTYPE sink_ref(IUIAutomationFocusChangedEventHandler* self)
{ (void)self; return 1; }

static HRESULT STDMETHODCALLTYPE sink_query(IUIAutomationFocusChangedEventHandler* self, REFIID iid, void** out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationFocusChangedEventHandler))
        return E_NOINTERFACE;
    *out = self;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE sink_focus(IUIAutomationFocusChangedEventHandler* self, IUIAutomationElement* sender)
{
    int pid = 0;
    BSTR name = NULL;
    CONTROLTYPEID role = 0;
    (void)self;
    if (!sender || FAILED(IUIAutomationElement_get_CachedProcessId(sender, &pid)) ||
        pid != InterlockedCompareExchange(&provider_pid, 0, 0)) return S_OK;
    IUIAutomationElement_get_CachedName(sender, &name);
    IUIAutomationElement_get_CachedControlType(sender, &role);
    int target = identify(name, role);
    printf("  focus pid=%d type=%d name=%ls\n", pid, role, name ? name : L"(null)");
    if (target >= 0) {
        BOOL has = FALSE;
        if (FAILED(IUIAutomationElement_get_CachedHasKeyboardFocus(sender, &has)) || !has)
            InterlockedIncrement(&bad_focus);
        InterlockedIncrement(&events[target]);
    } else if (role == UIA_PaneControlTypeId || role == UIA_CustomControlTypeId) {
        /* A spurious client pane after the edit can interrupt its speech. */
        InterlockedIncrement(&bad_focus);
    }
    SysFreeString(name);
    return S_OK;
}

static IUIAutomationFocusChangedEventHandlerVtbl sink_vtbl = {sink_query, sink_ref, sink_ref, sink_focus};
static IUIAutomationFocusChangedEventHandler sink = {&sink_vtbl};

static LONG count(int i)
{ return InterlockedCompareExchange(&events[i], 0, 0); }

static DWORD window_thread(HWND window)
{
    DWORD pid = 0, thread = GetWindowThreadProcessId(window, &pid);
    REQUIRE(thread && pid == (DWORD)provider_pid);
    return thread;
}

static void tab(HWND window)
{
    window_thread(window);
    REQUIRE(PostMessageW(window, WM_KEYDOWN, VK_TAB, 0x000f0001));
    REQUIRE(PostMessageW(window, WM_KEYUP, VK_TAB, 0xc00f0001));
}

static void check_events(HWND window, int late)
{
    LONG before[TARGETS] = {0};
    for (int step = 0; step <= TARGETS; ++step) {
        int target = step % TARGETS, ok = 1;
        if (step) tab(window);
        ULONGLONG end = GetTickCount64() + (step ? 1200 : 4500);
        while (count(target) == before[target] && GetTickCount64() < end) Sleep(10);
        Sleep(90);
        for (int i = 0; i < TARGETS; ++i) {
            LONG now = count(i);
            if (now - before[i] != (i == target)) {
                printf("  step=%d %ls: %ld events, expected %d\n", step, names[i], now - before[i], i == target);
                ok = 0;
            }
            before[i] = now;
        }
        check(late ? (step ? "late Tab" : "restore") : step ? "cold Tab" : "startup", target, ok);
    }
}

static const wchar_t markdown[] = L"## **\x05d0\x05d1&#x5B7;\x05d2** ID42&fjlig; \x05d3\x05d4\r\n## SourceRow";
/* The full Markdown plain-text projection includes a final block separator. */
static const wchar_t rendered[] = L"\x05d0\x05d1\x05b7\x05d2 ID42fj \x05d3\x05d4\nSourceRow\n";

static void check_text(IUIAutomationElement* editor)
{
    IUIAutomationTextPattern* pattern = NULL;
    IUIAutomationTextRange* range = NULL;
    BSTR text = NULL;
    HRESULT hr = IUIAutomationElement_GetCurrentPatternAs(editor, UIA_TextPatternId,
        &IID_IUIAutomationTextPattern, (void**)&pattern);
    if (SUCCEEDED(hr) && pattern) hr = IUIAutomationTextPattern_get_DocumentRange(pattern, &range);
    if (SUCCEEDED(hr) && range) hr = IUIAutomationTextRange_GetText(range, -1, &text);
    int ok = SUCCEEDED(hr) && text && SysStringLen(text) == COUNT(markdown) - 1 && !wcscmp(text, markdown);
    if (!ok) printf("  TextPattern hr=%08lx UTF-16 length=%u expected=%u\n",
        (unsigned long)hr, SysStringLen(text), (unsigned)COUNT(markdown) - 1);
    check("TextPattern.DocumentRange", EDITOR, ok);
    SysFreeString(text);
    if (range) IUIAutomationTextRange_Release(range);
    if (pattern) IUIAutomationTextPattern_Release(pattern);
}

static void select_document(IUIAutomationTextPattern* pattern)
{
    IUIAutomationTextRange* whole = NULL;
    HR(IUIAutomationTextPattern_get_DocumentRange(pattern, &whole));
    REQUIRE(whole);
    HR(IUIAutomationTextRange_Select(whole));
    IUIAutomationTextRange_Release(whole);
}

static int exact_text(IUIAutomationTextRange* range, const wchar_t* expected, size_t length)
{
    BSTR text = NULL;
    HR(IUIAutomationTextRange_GetText(range, -1, &text));
    int same = SysStringLen(text) == length && (!length || !wmemcmp(text, expected, length));
    if (!same) printf("  UTF-16 length=%u expected=%zu\n", SysStringLen(text), length);
    SysFreeString(text);
    return same;
}

static IUIAutomationTextRange* selection_range(IUIAutomationTextPattern* pattern)
{
    IUIAutomationTextRangeArray* selection = NULL;
    IUIAutomationTextRange* range = NULL;
    int count = 0;
    HR(IUIAutomationTextPattern_GetSelection(pattern, &selection));
    REQUIRE(selection);
    HR(IUIAutomationTextRangeArray_get_Length(selection, &count));
    REQUIRE(count == 1);
    HR(IUIAutomationTextRangeArray_GetElement(selection, 0, &range));
    REQUIRE(range);
    IUIAutomationTextRangeArray_Release(selection);
    return range;
}

static void check_caret(IUIAutomationTextPattern* pattern)
{
    IUIAutomationTextRange* line = selection_range(pattern);
    IUIAutomationTextRange* tail = NULL;
    int moved = 0;
    check("initial insertion point", EDITOR, exact_text(line, L"", 0));
    HR(IUIAutomationTextRange_Clone(line, &tail));
    HR(IUIAutomationTextRange_ExpandToEnclosingUnit(line, TextUnit_Line));
    const wchar_t* current = wcschr(markdown, L'\n') + 1;
    check("current line", EDITOR, exact_text(line, current, wcslen(current)));
    HR(IUIAutomationTextRange_MoveEndpointByUnit(tail, TextPatternRangeEndpoint_End,
        TextUnit_Document, 1, &moved));
    check("caret to end", EDITOR, moved == 1 && exact_text(tail, L"SourceRow", COUNT(L"SourceRow") - 1));
    IUIAutomationTextRange_Release(tail);
    IUIAutomationTextRange_Release(line);
}

static void check_projection(IUIAutomationTextPattern* pattern, int mode, int clipped)
{
    IUIAutomationTextRangeArray* visible = NULL;
    int count = 0, row = 0, syntax = 0, nonempty = 0, moved = 0;
    const wchar_t* expected = mode == VISUAL ? rendered : markdown;
    const wchar_t* second = wcschr(expected, L'\n') + 1;
    IUIAutomationTextRange* range = selection_range(pattern);
    check(clipped ? "clipped selection" : "selection", mode, exact_text(range, expected, wcslen(expected)));

    /* Reader line navigation must work even if the second line is offscreen. */
    HR(IUIAutomationTextRange_ExpandToEnclosingUnit(range, TextUnit_Line));
    check("first line", mode, exact_text(range, expected, second - expected));
    HR(IUIAutomationTextRange_Move(range, TextUnit_Line, 1, &moved));
    check("next line", mode, moved == 1 && exact_text(range, second, wcslen(second)));
    SAFEARRAY* rects = NULL;
    LONG low, high;
    HR(IUIAutomationTextRange_GetBoundingRectangles(range, &rects));
    REQUIRE(rects);
    HR(SafeArrayGetLBound(rects, 1, &low));
    HR(SafeArrayGetUBound(rects, 1, &high));
    LONG size = high - low + 1;
    check("second line geometry", mode, clipped ? size == 0 : size > 0 && size % 4 == 0);
    HR(SafeArrayDestroy(rects));
    HR(IUIAutomationTextRange_Move(range, TextUnit_Line, -1, &moved));
    check("previous line", mode, moved == -1 && exact_text(range, expected, second - expected));
    IUIAutomationTextRange_Release(range);

    /* GetSelection is logical; only GetVisibleRanges follows the crop. */
    HR(IUIAutomationTextPattern_GetVisibleRanges(pattern, &visible));
    REQUIRE(visible);
    HR(IUIAutomationTextRangeArray_get_Length(visible, &count));
    for (int i = 0; i < count; ++i) {
        IUIAutomationTextRange* range = NULL;
        HR(IUIAutomationTextRangeArray_GetElement(visible, i, &range));
        BSTR text = NULL;
        HR(IUIAutomationTextRange_GetText(range, -1, &text));
        if (text && *text) {
            nonempty = 1;
            if (wcsstr(text, L"SourceRow")) ++row;
            if (wcsstr(text, L"**")) syntax = 1;
        }
        SysFreeString(text);
        IUIAutomationTextRange_Release(range);
    }
    IUIAutomationTextRangeArray_Release(visible);
    check(clipped ? "clipped ranges" : "visible ranges", mode,
        nonempty && row == !clipped && (clipped || syntax == (mode == SOURCE)));
}

static void await_focus(IUIAutomationElement* element)
{
    ULONGLONG end = GetTickCount64() + 1600;
    BOOL focused = FALSE;
    do {
        HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(element, &focused));
        if (focused) return;
        Sleep(10);
    } while (GetTickCount64() < end);
    REQUIRE(focused);
}

static void check_legacy_focus(HWND window, int expected);

static void activate(HWND window, IUIAutomationElement** controls, int target)
{
    for (int i = LIVE; i <= target; ++i) tab(window);
    await_focus(controls[target]);
    REQUIRE(PostMessageW(window, WM_KEYDOWN, VK_SPACE, 0x00390001));
    REQUIRE(PostMessageW(window, WM_KEYUP, VK_SPACE, 0xc0390001));
    await_focus(controls[EDITOR]);
    check_legacy_focus(window, EDITOR);
}

static void projection_cycle(HWND window, IUIAutomationElement** controls)
{
    IUIAutomationTextPattern* pattern = NULL;
    HR(IUIAutomationElement_GetCurrentPatternAs(controls[EDITOR], UIA_TextPatternId,
        &IID_IUIAutomationTextPattern, (void**)&pattern));
    REQUIRE(pattern);
    check_caret(pattern);
    select_document(pattern);
    for (int mode = LIVE; mode <= SOURCE; ++mode) {
        if (mode == SOURCE) activate(window, controls, SOURCE);
        check_projection(pattern, mode, 0);
        activate(window, controls, CLIP);
        check_projection(pattern, mode, 1);
        activate(window, controls, CLIP);
        check_projection(pattern, mode, 0);
    }
    activate(window, controls, LIVE);
    check_projection(pattern, LIVE, 0);
    activate(window, controls, VISUAL);
    select_document(pattern);
    check_projection(pattern, VISUAL, 0);
    IUIAutomationTextPattern_Release(pattern);
}

/* Narrator can use the MSAA route even when a modern UIA client sees the tree. */
static void check_legacy_focus(HWND window, int expected)
{
    IAccessible *root = NULL, *target = NULL;
    VARIANT current = {0}, self = {.vt = VT_I4, .lVal = CHILDID_SELF};
    BSTR name = NULL;
    HRESULT hr = AccessibleObjectFromWindow(window, OBJID_CLIENT, &IID_IAccessible, (void**)&root);
    if (SUCCEEDED(hr) && root) hr = IAccessible_get_accFocus(root, &current);
    if (SUCCEEDED(hr) && current.vt == VT_DISPATCH && current.pdispVal)
        hr = IDispatch_QueryInterface(current.pdispVal, &IID_IAccessible, (void**)&target);
    if (target) hr = IAccessible_get_accName(target, self, &name);
    else if (root && current.vt == VT_I4) hr = IAccessible_get_accName(root, current, &name);
    int ok = SUCCEEDED(hr) && name && !wcscmp(name, names[expected]);
    if (!ok) printf("  accFocus hr=%08lx type=%d name=%ls\n", (unsigned long)hr,
        current.vt, name ? name : L"(none)");
    check("MSAA focus", expected, ok);
    SysFreeString(name);
    if (target) IAccessible_Release(target);
    VariantClear(&current);
    if (root) IAccessible_Release(root);
}

static void inspect(IUIAutomation* client, HWND window, int projections)
{
    IUIAutomationElement *root = NULL, *controls[TARGETS] = {0};
    IUIAutomationCondition* all = NULL;
    IUIAutomationElementArray* elements = NULL;
    BSTR description = NULL;
    int length = 0;
    GUITHREADINFO info = {.cbSize = sizeof(info)};
    REQUIRE(GetGUIThreadInfo(window_thread(window), &info));
    printf("XGE hwnd=%p thread focus=%p\n", window, info.hwndFocus);
    HR(IUIAutomation_ElementFromHandle(client, window, &root));
    REQUIRE(root);
    IUIAutomationElement_get_CurrentProviderDescription(root, &description);
    printf("Root provider: %ls\n", description ? description : L"(unknown)");
    SysFreeString(description);
    HR(IUIAutomation_CreateTrueCondition(client, &all));
    HR(IUIAutomationElement_FindAll(root, TreeScope_Descendants, all, &elements));
    HR(IUIAutomationElementArray_get_Length(elements, &length));
    printf("UIA descendants: %d\n", length);
    for (int i = 0; i < length; ++i) {
        IUIAutomationElement* element = NULL;
        BSTR name = NULL;
        CONTROLTYPEID role = 0;
        int pid = 0;
        HR(IUIAutomationElementArray_GetElement(elements, i, &element));
        HR(IUIAutomationElement_get_CurrentProcessId(element, &pid));
        HR(IUIAutomationElement_get_CurrentControlType(element, &role));
        HR(IUIAutomationElement_get_CurrentName(element, &name));
        printf("  child pid=%d type=%d name=%ls\n", pid, role, name ? name : L"(null)");
        int target = identify(name, role);
        if (pid == provider_pid && target >= 0) {
            REQUIRE(!controls[target]);
            controls[target] = element;
        } else IUIAutomationElement_Release(element);
        SysFreeString(name);
    }
    int complete = 1;
    for (int i = 0; i < TARGETS; ++i) {
        check("tree", i, controls[i] != NULL);
        if (!controls[i]) complete = 0;
    }
    if (controls[EDITOR]) check_text(controls[EDITOR]);
    else puts("TextPattern unavailable: no editor");
    if (!complete) puts("HasKeyboardFocus cycle unavailable: incomplete control tree");
    for (int step = 0; complete && step <= TARGETS; ++step) {
        int target = step % TARGETS;
        unsigned mask = 0;
        if (step) tab(window);
        ULONGLONG end = GetTickCount64() + 1200;
        do {
            mask = 0;
            for (int i = 0; i < TARGETS; ++i) {
                BOOL focused = FALSE;
                HR(IUIAutomationElement_get_CurrentHasKeyboardFocus(controls[i], &focused));
                if (focused) mask |= 1u << i;
            }
            if (mask == (1u << target)) break;
            Sleep(20);
        } while (GetTickCount64() < end);
        REQUIRE(GetGUIThreadInfo(window_thread(window), &info));
        int ok = info.hwndFocus == window && mask == (1u << target);
        if (!ok) printf("  hwnd=%p focus=%p mask=%x expected=%x\n", window, info.hwndFocus, mask, 1u << target);
        check("HasKeyboardFocus", target, ok);
        check_legacy_focus(window, target);
    }
    if (complete && projections) projection_cycle(window, controls);
    for (int i = 0; i < TARGETS; ++i)
        if (controls[i]) IUIAutomationElement_Release(controls[i]);
    IUIAutomationElementArray_Release(elements);
    IUIAutomationCondition_Release(all);
    IUIAutomationElement_Release(root);
}

static void listen_for_focus(IUIAutomation* client)
{
    IUIAutomationCacheRequest* cache = NULL;
    HR(IUIAutomation_CreateCacheRequest(client, &cache));
    HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_ProcessIdPropertyId));
    HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_NamePropertyId));
    HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_ControlTypePropertyId));
    HR(IUIAutomationCacheRequest_AddProperty(cache, UIA_HasKeyboardFocusPropertyId));
    HR(IUIAutomation_AddFocusChangedEventHandler(client, cache, &sink));
    IUIAutomationCacheRequest_Release(cache);
}

static int listen_and_run(const wchar_t* app, int late)
{
    wchar_t desktop[80], command[MAX_PATH + 32];
    HDESK desk = GetThreadDesktop(GetCurrentThreadId());
    REQUIRE(GetUserObjectInformationW(desk, UOI_NAME, desktop, sizeof(desktop), NULL));
    REQUIRE(!wcsncmp(desktop, prefix, COUNT(prefix) - 1));
    HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    IUIAutomation* client = NULL;
    HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&client));
    if (!late) listen_for_focus(client);
    STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop};
    PROCESS_INFORMATION child;
    REQUIRE(swprintf(command, COUNT(command), L"\"%ls\" --sr-rtl", app) > 0);
    REQUIRE(CreateProcessW(app, command, NULL, NULL, TRUE, CREATE_SUSPENDED | CREATE_NO_WINDOW, NULL, NULL, &startup, &child));
    InterlockedExchange(&provider_pid, (LONG)child.dwProcessId);
    printf("Listening on %ls, XGE pid=%lu\n", desktop, child.dwProcessId);
    REQUIRE(ResumeThread(child.hThread) != (DWORD)-1);
    CloseHandle(child.hThread);
    HWND window = NULL;
    ULONGLONG end = GetTickCount64() + 8000;
    do {
        if (WaitForSingleObject(child.hProcess, 20) != WAIT_TIMEOUT) {
            DWORD code = 0;
            GetExitCodeProcess(child.hProcess, &code);
            fprintf(stderr, "XGE exited before startup: %08lx\n", code);
            return 2;
        }
        window = FindWindowW(L"SOKOLAPP", L"XUI DocumentEditor RTL acceptance");
    } while (!window && GetTickCount64() < end);
    REQUIRE(window);
    window_thread(window);
    /* Do not prime the cold listener with a UIA lookup. The second run
     * deliberately connects to a window that already has a provider. */
    if (late) {
        while ((!IsWindowVisible(window) || !UiaHasServerSideProvider(window)) &&
            GetTickCount64() < end) Sleep(20);
        REQUIRE(IsWindowVisible(window) && UiaHasServerSideProvider(window));
        inspect(client, window, 0);
        /* There is no global foreground window on a private desktop. Model
         * switching back to the app after starting the reader elsewhere. */
        ShowWindowAsync(window, SW_MINIMIZE);
        end = GetTickCount64() + 3000;
        while (!IsIconic(window) && GetTickCount64() < end) Sleep(10);
        REQUIRE(IsIconic(window));
        listen_for_focus(client);
        ShowWindowAsync(window, SW_RESTORE);
    }
    check_events(window, late);
    HR(IUIAutomation_RemoveFocusChangedEventHandler(client, &sink));
    if (bad_focus) {
        fprintf(stderr, "Unexpected pane or unfocused sender: %ld events\n", bad_focus);
        ++failures;
    }
    if (!late) inspect(client, window, 1);
    IUIAutomation_Release(client);
    CoUninitialize();
    window_thread(window);
    REQUIRE(PostMessageW(window, WM_CLOSE, 0, 0));
    REQUIRE(WaitForSingleObject(child.hProcess, 3000) == WAIT_OBJECT_0);
    CloseHandle(child.hProcess);
    printf("Document Win32 runtime UIA: %d failures\n", failures);
    return failures != 0;
}

int wmain(int argc, wchar_t** argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc == 3 && !wcscmp(argv[1], L"--listener")) return listen_and_run(argv[2], 0);
    if (argc == 3 && !wcscmp(argv[1], L"--late-listener")) return listen_and_run(argv[2], 1);
    int late = argc == 3 && !wcscmp(argv[2], L"--late");
    if (argc != 2 && !late) {
        fprintf(stderr, "Usage: xui_document_win32_runtime_uia_test.exe <path-to-xui_document.exe> [--late]\n");
        return 2;
    }
    /* Start UIA's worker threads on the same private desktop as the provider.
     * The outer process owns the job so even a blocked COM call is bounded. */
    wchar_t desktop[80], self[MAX_PATH], app[MAX_PATH], command[2 * MAX_PATH + 32];
    DWORD n = GetFullPathNameW(argv[1], COUNT(app), app, NULL);
    REQUIRE(n && n < COUNT(app) && GetFileAttributesW(app) != INVALID_FILE_ATTRIBUTES);
    n = GetModuleFileNameW(NULL, self, COUNT(self));
    REQUIRE(n && n < COUNT(self));
    REQUIRE(swprintf(desktop, COUNT(desktop), L"%ls%lu-%llu", prefix, GetCurrentProcessId(), GetTickCount64()) > 0);
    HDESK desk = CreateDesktopW(desktop, NULL, NULL, 0, GENERIC_ALL, NULL);
    REQUIRE(desk);
    HANDLE job = CreateJobObjectW(NULL, NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {0};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    REQUIRE(job && SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)));
    STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop};
    PROCESS_INFORMATION child;
    REQUIRE(swprintf(command, COUNT(command), L"\"%ls\" %ls \"%ls\"", self,
        late ? L"--late-listener" : L"--listener", app) > 0);
    REQUIRE(CreateProcessW(self, command, NULL, NULL, TRUE, CREATE_SUSPENDED, NULL, NULL, &startup, &child));
    if (!AssignProcessToJobObject(job, child.hProcess)) {
        fprintf(stderr, "Cannot supervise listener: %lu\n", GetLastError());
        TerminateProcess(child.hProcess, 2);
        return 2;
    }
    REQUIRE(ResumeThread(child.hThread) != (DWORD)-1);
    CloseHandle(child.hThread);
    DWORD result = 2;
    if (WaitForSingleObject(child.hProcess, 40000) == WAIT_OBJECT_0)
        REQUIRE(GetExitCodeProcess(child.hProcess, &result));
    else fprintf(stderr, "Runtime UIA timeout; stopping listener and XGE\n");
    CloseHandle(job);
    CloseHandle(child.hProcess);
    CloseDesktop(desk);
    return (int)result;
}
