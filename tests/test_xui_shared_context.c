/* No window or graphics device: the Context must preserve resource identity. */
#include "xui_internal.h"
#include <assert.h>

int main(void)
{
    xui_context first = NULL, second = NULL, other = NULL;
    assert(xuiCreate(&first) == XUI_OK);
    xui_resource_group group = xuiInternalContextGroup(first);
    assert(group && xuiInternalGroupReady(group));
    assert(xuiCreateShared(first, NULL, &second) == XUI_OK);
    assert(xuiCreate(&other) == XUI_OK);
    assert(xuiInternalContextGroup(second) == group);
    assert(xuiInternalContextGroup(other) != group);
    assert(xuiDestroyChecked(first) == XUI_OK);
    assert(xuiInternalGroupReady(group) && xuiInternalContextGroup(second) == group);
    assert(xuiDestroyChecked(second) == XUI_OK);
    assert(xuiDestroyChecked(other) == XUI_OK);
    return 0;
}
