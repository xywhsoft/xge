#ifndef XUI_TREE_VIEW_CACHE_PROBE_H
#define XUI_TREE_VIEW_CACHE_PROBE_H

/* Force-include only for the scratch native-accessibility object. The test
 * owns the mapping; ordinary SDK builds neither include this nor export it. */
#include <windows.h>
#include <wchar.h>

typedef struct xui_tree_cache_probe {
    unsigned long long publicationVisits, retired, disconnected, stateVisits;
} xui_tree_cache_probe;

static inline void xui_tree_cache_probe_name(wchar_t name[80])
{
    swprintf(name, 80, L"Local\\XUI.TreeView.CacheProbe.%lu", GetCurrentProcessId());
}

static inline xui_tree_cache_probe* xui_tree_cache_probe_open(void)
{
    static xui_tree_cache_probe* probe;
    static int opened;
    if (!opened) {
        wchar_t name[80];
        xui_tree_cache_probe_name(name);
        HANDLE mapping = OpenFileMappingW(FILE_MAP_WRITE, FALSE, name);
        if (mapping) {
            probe = MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, sizeof(*probe));
            CloseHandle(mapping);
        }
        opened = 1;
    }
    return probe;
}

#define XUI_NATIVE_ACCESSIBILITY_TREE_CACHE_TEST_COUNT(field, count) do { \
    xui_tree_cache_probe* probe_ = xui_tree_cache_probe_open(); \
    if (probe_) probe_->field += (count); \
} while (0)

#endif
