#ifndef XUI_COMBOBOX_INTERNAL_H
#define XUI_COMBOBOX_INTERNAL_H

/* The ComboBox owns selection; Menu provides popup layout and navigation. */
void xuiInternalMenuBindComboBox(xui_widget pMenu, xui_widget pCombo);
uint64_t xuiInternalMenuComboSelectedId(xui_widget pMenu);
void xuiInternalMenuComboSelectionChanged(xui_widget pMenu, uint64_t iBefore);
void xuiInternalMenuPruneComboRows(xui_widget pMenu);
int xuiInternalComboBoxSelectPopupItem(xui_widget pCombo, xui_widget pMenu, int iIndex);

#endif
