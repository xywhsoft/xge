#ifndef XUI_MENU_WIN32_INTERNAL_H
#define XUI_MENU_WIN32_INTERNAL_H

/* Returns the cascade owned by a virtual opening row, or NULL. */
xui_widget xuiInternalMenuWin32OpenSubmenu(xui_widget pWidget, uint64_t* pItemId);

/* Resolve the highlighted command in an open menu without enumerating its rows. */
bool xuiInternalMenuWin32FocusItem(xui_widget pWidget, uint64_t* pItemId, int* pNodeIndex);

#endif
