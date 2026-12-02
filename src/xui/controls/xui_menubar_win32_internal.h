#ifndef XUI_MENUBAR_WIN32_INTERNAL_H
#define XUI_MENUBAR_WIN32_INTERNAL_H

/* Called by the XGE input pump for a completed native bare-Alt gesture. */
int xuiInternalMenuBarWin32BareAlt(xui_context pContext);

/* Owning UI thread only. Returns a printable ASCII title mnemonic or zero. */
int xuiInternalMenuBarWin32TitleMnemonic(xui_widget pWidget, uint64_t iNodeId);

#endif
