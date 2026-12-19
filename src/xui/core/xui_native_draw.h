#ifndef XUI_NATIVE_DRAW_H
#define XUI_NATIVE_DRAW_H

#include "xui_resource_group.h"

/* Cache, canvas and document paint operations already have a live draw scope.
 * These calls neither begin a new pass nor pin every individual primitive. */
int xuiInternalDrawPoint(xui_draw_context pDraw, float fX, float fY, float fSize, uint32_t iColor);
int xuiInternalDrawLine(xui_draw_context pDraw, float fX0, float fY0, float fX1, float fY1, float fWidth, uint32_t iColor);
int xuiInternalDrawTriangleFill(xui_draw_context pDraw, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, uint32_t iColor);
int xuiInternalDrawTriangleStroke(xui_draw_context pDraw, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, float fWidth, uint32_t iColor);
int xuiInternalDrawRectFill(xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor);
int xuiInternalDrawRectStroke(xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor);
int xuiInternalDrawCircleFill(xui_draw_context pDraw, float fX, float fY, float fRadius, uint32_t iColor);
int xuiInternalDrawCircleStroke(xui_draw_context pDraw, float fX, float fY, float fRadius, float fWidth, uint32_t iColor);
#if XUI_ENABLE_CIRCULAR_PROGRESS || XUI_ENABLE_LOADING
int xuiInternalDrawArc(xui_draw_context draw, float x, float y, float radius, float start, float sweep, float width, uint32_t color);
#endif
#if XUI_ENABLE_CIRCULAR_PROGRESS || XUI_ENABLE_LOADING
int xuiInternalDrawPie(xui_draw_context draw, float x, float y, float radius, float start, float sweep, uint32_t color);
#endif
int xuiInternalDrawClearRect(xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor);
int xuiInternalDrawMeshTriangles(xui_draw_context pDraw, const xui_mesh_vertex_t* pVertices, int iVertexCount, const uint32_t* pIndices, int iIndexCount, uint32_t iFlags);
int xuiInternalDrawSurface(xui_draw_context pDraw, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags);
int xuiInternalDrawSurfaceQuad(xui_draw_context pDraw, xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags);
int xuiInternalDrawText(xui_draw_context pDraw, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags);
int xuiInternalDrawTextSpans(xui_draw_context pDraw, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags, const xui_text_paint_span_t* pSpans, int iSpanCount);
int xuiInternalDrawClipGet(xui_draw_context pDraw, xui_rect_t* pRect, int* pHasClip);
int xuiInternalDrawClipSet(xui_draw_context pDraw, xui_rect_t tRect);
int xuiInternalDrawClipClear(xui_draw_context pDraw);

int xuiInternalXgeSurfaceCreate(xui_resource_group pGroup, xui_surface* ppSurface, const xui_surface_desc_t* pDesc);
int xuiInternalXgeSurfaceCreateRGBA(xui_resource_group pGroup, xui_surface* ppSurface, int iWidth, int iHeight, const void* pPixels, int iStride, uint32_t iFlags);
int xuiInternalXgeSurfaceLoadFile(xui_resource_group pGroup, xui_surface* ppSurface, const char* sPath, uint32_t iFlags);
int xuiInternalXgeSurfaceLoadMemory(xui_resource_group pGroup, xui_surface* ppSurface, const void* pData, int iSize, uint32_t iFlags);
int xuiInternalXgeSurfaceGetDesc(xui_surface pSurface, xui_surface_desc_t* pDesc);
int xuiInternalXgeSurfaceReadRGBA(xui_resource_group pGroup, xui_surface pSurface, void* pPixels, int iStride);
int xuiInternalXgeSurfaceGetGeneration(xui_surface pSurface, uint32_t* pGeneration);
int xuiInternalXgeSurfaceDrawTo(xui_resource_group pGroup, xui_surface pTarget, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags);
int xuiInternalXgeSurfaceClear(xui_resource_group pGroup, xui_surface pTarget, uint32_t iColor);
int xuiInternalXgeFontGetMetrics(xui_font pFont, xui_font_metrics_t* pMetrics);
int xuiInternalXgeFontCreateSized(xui_resource_group pGroup, xui_font* ppFont, xui_font pSource, float fSize);
int xuiInternalXgeFontLoadSystem(xui_resource_group pGroup,xui_font* ppFont,const xui_system_font_desc_t* pDesc);
int xuiInternalXgeTextShape(const xui_text_item_t* pTextItem, xui_text_shape_t* pShape);
int xuiInternalXgeTextMeasure(const xui_text_item_t* pTextItem, xui_vec2_t* pSize);
int xuiInternalXgeTextDraw(xui_resource_group pGroup, xui_surface pTarget, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags);
/* Consecutive parts share one painter-order boundary. A caller passing
 * pending must finish the batch before changing clip or drawing decorations. */
int xuiInternalXgeDrawTextShapePart(xui_draw_context draw,
    const xui_text_shape_t* shape,int start,int end,xui_rect_t rect,
    uint32_t color,uint32_t flags,float offset,const xui_text_paint_span_t* spans,int count,
    xui_rect_t clip_rect,bool* pending);
void xuiInternalXgeFinishTextBatch(void);
int xuiInternalXgeDrawTextShapeRangeSpans(xui_draw_context draw,
    const xui_text_shape_t* shape,int start,int end,xui_rect_t rect,
    uint32_t color,uint32_t flags,float offset,const xui_text_paint_span_t* spans,int count);
int xuiInternalXgeDrawTextShapeRange(xui_draw_context draw,
    const xui_text_shape_t* shape,int start,int end,xui_rect_t rect,uint32_t color,uint32_t flags);
int xuiInternalXgeTextShapeRangeMeasure(const xui_text_shape_t* shape,
    int start,int end,xui_vec2_t* size);
int xuiInternalXgeDrawBegin(xui_resource_group group,xui_draw_context* output,xui_surface target);
int xuiInternalXgeDrawEnd(xui_resource_group pGroup, xui_draw_context pDraw);
int xuiInternalXgeDrawPath(xui_draw_context pDraw, const xui_path_command_t* pCommands, int iCommandCount, const xui_path_style_t* pStyle, float fTolerance);
int xuiInternalXgeDrawSvgPath(xui_draw_context pDraw, const char* sPath, xui_rect_t tViewBox, xui_rect_t tTarget, const xui_path_style_t* pStyle, float fTolerance);

#endif
