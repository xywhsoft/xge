#ifndef UI_DESIGN_REGISTRY_H
#define UI_DESIGN_REGISTRY_H

#include "ui_design_model.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UI_DESIGN_CONTROL_CONTAINER 0x00000001u

#define UI_DESIGN_PROPERTY_INLINE 0
#define UI_DESIGN_PROPERTY_COMPLEX 1

struct ui_design_app_t;

typedef struct ui_design_property_def_t {
	const char* sId;
	const char* sName;
	const char* sCategory;
	const char* sDescription;
	const char* sDefaultValue;
	int iType;
	int iFlags;
	int iEditorKind;
	const xui_combobox_item_t* pEnumItems;
	int iEnumCount;
} ui_design_property_def_t;

typedef struct ui_design_control_desc_t {
	ui_design_node_type_t iType;
	const char* sTypeName;
	const char* sTitle;
	const char* sCategory;
	uint32_t iFlags;
	float fDefaultW;
	float fDefaultH;
	const ui_design_property_def_t* pProperties;
	int iPropertyCount;
	int (*onCreate)(struct ui_design_app_t* pApp, ui_design_node_t* pNode, xui_widget* ppWidget);
	int (*onApply)(struct ui_design_app_t* pApp, ui_design_node_t* pNode);
} ui_design_control_desc_t;

int uiDesignRegistryGetCount(void);
const ui_design_control_desc_t* uiDesignRegistryGetAt(int iIndex);
const ui_design_control_desc_t* uiDesignRegistryFind(ui_design_node_type_t iType);
int uiDesignRegistryGetCategoryIndex(const char* sCategory);
int uiDesignRegistryGetCategoryCount(void);
const char* uiDesignRegistryGetCategory(int iIndex);
const ui_design_property_def_t* uiDesignRegistryFindProperty(const ui_design_control_desc_t* pDesc, const char* sId);
int uiDesignRegistryInitNodeProperties(const ui_design_control_desc_t* pDesc, ui_design_node_t* pNode);
xui_widget uiDesignRegistryTableView(const ui_design_node_t* pNode);
int uiDesignRegistryFormatTableWidth(const ui_design_node_t* pNode, int iColumn, float fWidth, char* sText, size_t iCapacity);
int uiDesignRegistryFormatMember(const ui_design_node_t* pNode, const char* sProperty, int iMember, int iField, const char* sValue, char* sText, size_t iCapacity);
int uiDesignRegistryFormatRowOrder(const ui_design_node_t* pNode, int iSource, int iTarget, int bAfter, char* sText, size_t iCapacity);
int uiDesignRegistryBeginCollection(const char** ppText);
int uiDesignRegistryReadCollectionRow(const char** ppText, char* sRow, char** ppFields, int iCapacity);
int uiDesignRegistryWriteCollectionRow(char* sText, size_t iCapacity, size_t* pLength,
	const char* const* ppFields, int iCount);
int uiDesignRegistrySaveDockLayout(ui_design_node_t* pNode);
int uiDesignRegistryRemoveDockWindowFromLayout(ui_design_node_t* pNode, int iWindow);
void uiDesignRegistryClearDockLayout(ui_design_node_t* pNode);
int uiDesignRegistryUpdateDockDefinitions(ui_design_node_t* pNode, const char* sProperty, const char* sValue);
int uiDesignRegistryResolveTableGridEditorConfig(ui_design_node_t* pNode, xui_widget pWidget, int iRow, int iColumn, int iType, xui_table_grid_editor_config_t* pConfig);

#ifdef __cplusplus
}
#endif

#endif
