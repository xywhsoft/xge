#ifndef UI_DESIGN_CANVAS_H
#define UI_DESIGN_CANVAS_H

#include "ui_design_app.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UI_DESIGN_ARTBOARD_WIDTH 900.0f
#define UI_DESIGN_ARTBOARD_HEIGHT 600.0f
#define UI_DESIGN_ZOOM_MIN 0.25f
#define UI_DESIGN_ZOOM_MAX 4.0f

int uiDesignCanvasCreate(ui_design_app_t* pApp);
int uiDesignCanvasWorldToDesign(ui_design_app_t* pApp, float fWorldX, float fWorldY, float* pDesignX, float* pDesignY);
int uiDesignCanvasGetSplitPaneRect(ui_design_app_t* pApp, const ui_design_node_t* pNode, int iPane, xui_rect_t* pRect);
int uiDesignCanvasFindDropTarget(ui_design_app_t* pApp, float fX, float fY, int iExclude, int* pPane, xui_rect_t* pHost);
int uiDesignCanvasGetSlotRect(ui_design_app_t* pApp, const ui_design_node_t* pNode, int iSlot, xui_rect_t* pRect);
void uiDesignCanvasFinishNativeEdit(ui_design_app_t* pApp);
void uiDesignCanvasClearLayoutTracks(ui_design_app_t* pApp);
int uiDesignCanvasSetZoom(ui_design_app_t* pApp, float fZoom, float fAnchorWorldX, float fAnchorWorldY, int bKeepAnchor);
int uiDesignCanvasZoomFit(ui_design_app_t* pApp);
int uiDesignCanvasDropTool(ui_design_app_t* pApp, ui_design_node_type_t iType, float fWorldX, float fWorldY);
void uiDesignCanvasRevealDropSlot(ui_design_app_t* pApp, float fWorldX, float fWorldY, int iExclude);
int uiDesignCanvasPlaceToolRect(ui_design_app_t* pApp, ui_design_node_type_t iType, xui_rect_t tDesignRect, int* pId);
int uiDesignCanvasSelectRect(ui_design_app_t* pApp, xui_rect_t tDesignRect);

#ifdef __cplusplus
}
#endif

#endif
