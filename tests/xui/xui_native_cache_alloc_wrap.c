/* Compile into the diagnostic DLL, or force-include in the bridge only. */
#include <stdlib.h>

#if defined(XUI_NATIVE_CACHE_INTERCEPT)
#define COBJMACROS
#define INITGUID
#include <windows.h>
void* xuiTestNativeCacheCalloc(size_t count, size_t size);
void xuiTestNativeCacheFree(void* ptr);
FARPROC WINAPI xuiTestNativeCacheGetProcAddress(HMODULE module, LPCSTR name);
#define calloc xuiTestNativeCacheCalloc
#define free xuiTestNativeCacheFree
#define GetProcAddress xuiTestNativeCacheGetProcAddress
#else
#include <windows.h>
#include <uiautomation.h>
#include <string.h>

#if defined(XUI_AUDIT_SELECTION_COST)
#include "xui.h"
static LONG selection_reads;
int __real_xuiWidgetGetAccessibleNode(xui_widget widget, int index, xui_accessible_node_t* node);

int __wrap_xuiWidgetGetAccessibleNode(xui_widget widget, int index, xui_accessible_node_t* node)
{
    InterlockedIncrement(&selection_reads);
    return __real_xuiWidgetGetAccessibleNode(widget, index, node);
}

__declspec(dllexport) unsigned xuiTestNativeSelectionReadCount(int reset)
{
    if (reset) return (unsigned)InterlockedExchange(&selection_reads, 0);
    return (unsigned)InterlockedCompareExchange(&selection_reads, 0, 0);
}
#endif

static SRWLOCK lock = SRWLOCK_INIT;
static void* allocations[8192];
static unsigned live;
static LONG focus_audit, focus_events;
static BOOL (WINAPI *uia_listening)(void);
static HRESULT (WINAPI *uia_event)(IRawElementProviderSimple*, EVENTID);

static BOOL WINAPI listening_probe(void)
{
    return InterlockedCompareExchange(&focus_audit, 0, 0) || uia_listening();
}

static HRESULT WINAPI event_probe(IRawElementProviderSimple* node, EVENTID id)
{
    if (id == UIA_AutomationFocusChangedEventId && InterlockedCompareExchange(&focus_audit, 0, 0))
        InterlockedIncrement(&focus_events);
    return uia_event(node, id);
}

FARPROC WINAPI xuiTestNativeCacheGetProcAddress(HMODULE module, LPCSTR name)
{
    FARPROC address = GetProcAddress(module, name);
    if (!address) return NULL;
    if (strcmp(name, "UiaClientsAreListening") == 0) {
        BOOL (WINAPI *probe)(void) = listening_probe;
        _Static_assert(sizeof(probe) == sizeof(address), "Windows function pointer size");
        memcpy(&uia_listening, &address, sizeof(address));
        memcpy(&address, &probe, sizeof(address));
    } else if (strcmp(name, "UiaRaiseAutomationEvent") == 0) {
        HRESULT (WINAPI *probe)(IRawElementProviderSimple*, EVENTID) = event_probe;
        _Static_assert(sizeof(probe) == sizeof(address), "Windows function pointer size");
        memcpy(&uia_event, &address, sizeof(address));
        memcpy(&address, &probe, sizeof(address));
    }
    return address;
}

__declspec(dllexport) unsigned xuiTestNativeCacheFocusAudit(int enabled)
{
    if (enabled >= 0) {
        InterlockedExchange(&focus_events, 0);
        InterlockedExchange(&focus_audit, enabled != 0);
    }
    return (unsigned)InterlockedCompareExchange(&focus_events, 0, 0);
}

void* xuiTestNativeCacheCalloc(size_t count, size_t size)
{
    void* ptr = calloc(count, size);
    if (!ptr) return NULL;
    AcquireSRWLockExclusive(&lock);
    if (live >= sizeof(allocations) / sizeof(allocations[0])) abort();
    allocations[live++] = ptr;
    ReleaseSRWLockExclusive(&lock);
    return ptr;
}

void xuiTestNativeCacheFree(void* ptr)
{
    if (!ptr) return;
    AcquireSRWLockExclusive(&lock);
    for (unsigned i = 0; i < live; ++i) {
        if (allocations[i] != ptr) continue;
        allocations[i] = allocations[--live];
        break;
    }
    ReleaseSRWLockExclusive(&lock);
    free(ptr);
}

__declspec(dllexport) unsigned xuiTestNativeCacheLive(void)
{
    AcquireSRWLockShared(&lock);
    unsigned result = live;
    ReleaseSRWLockShared(&lock);
    return result;
}
#endif
