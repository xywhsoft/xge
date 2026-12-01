/* Compile into the diagnostic DLL, or force-include in the bridge only. */
#include <stdlib.h>

#if defined(XUI_NATIVE_CACHE_INTERCEPT)
void* xuiTestNativeCacheCalloc(size_t count, size_t size);
void xuiTestNativeCacheFree(void* ptr);
#define calloc xuiTestNativeCacheCalloc
#define free xuiTestNativeCacheFree
#else
#include <windows.h>

static SRWLOCK lock = SRWLOCK_INIT;
static void* allocations[8192];
static unsigned live;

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
