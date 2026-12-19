#ifndef XUI_NATIVE_DRAW_H
#define XUI_NATIVE_DRAW_H

#include "xui.h"

/* Cache, canvas and document paint operations already have a live draw scope.
 * These calls neither begin a new pass nor pin every individual primitive. */
int xuiInternalDrawPoint(xui_proxy pProxy, xui_draw_context pDraw, float fX, float fY, float fSize, uint32_t iColor);
int xuiInternalDrawLine(xui_proxy pProxy, xui_draw_context pDraw, float fX0, float fY0, float fX1, float fY1, float fWidth, uint32_t iColor);
int xuiInternalDrawTriangleFill(xui_proxy pProxy, xui_draw_context pDraw, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, uint32_t iColor);
int xuiInternalDrawTriangleStroke(xui_proxy pProxy, xui_draw_context pDraw, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, float fWidth, uint32_t iColor);
int xuiInternalDrawRectFill(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor);
int xuiInternalDrawRectStroke(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor);
int xuiInternalDrawCircleFill(xui_proxy pProxy, xui_draw_context pDraw, float fX, float fY, float fRadius, uint32_t iColor);
int xuiInternalDrawCircleStroke(xui_proxy pProxy, xui_draw_context pDraw, float fX, float fY, float fRadius, float fWidth, uint32_t iColor);
int xuiInternalDrawClearRect(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor);
int xuiInternalDrawMeshTriangles(xui_proxy pProxy, xui_draw_context pDraw, const xui_mesh_vertex_t* pVertices, int iVertexCount, const uint32_t* pIndices, int iIndexCount, uint32_t iFlags);
int xuiInternalDrawSurface(xui_proxy pProxy, xui_draw_context pDraw, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags);
int xuiInternalDrawSurfaceQuad(xui_proxy pProxy, xui_draw_context pDraw, xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags);
int xuiInternalDrawText(xui_proxy pProxy, xui_draw_context pDraw, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags);
int xuiInternalDrawTextSpans(xui_proxy pProxy, xui_draw_context pDraw, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags, const xui_text_paint_span_t* pSpans, int iSpanCount);
int xuiInternalDrawClipGet(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t* pRect, int* pHasClip);
int xuiInternalDrawClipSet(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect);
int xuiInternalDrawClipClear(xui_proxy pProxy, xui_draw_context pDraw);

int xuiInternalXgeSurfaceCreate(xui_proxy pProxy, xui_surface* ppSurface, const xui_surface_desc_t* pDesc);
int xuiInternalXgeSurfaceCreateRGBA(xui_proxy pProxy, xui_surface* ppSurface, int iWidth, int iHeight, const void* pPixels, int iStride, uint32_t iFlags);
int xuiInternalXgeSurfaceLoadFile(xui_proxy pProxy, xui_surface* ppSurface, const char* sPath, uint32_t iFlags);
int xuiInternalXgeSurfaceLoadMemory(xui_proxy pProxy, xui_surface* ppSurface, const void* pData, int iSize, uint32_t iFlags);
int xuiInternalXgeSurfaceGetDesc(xui_proxy pProxy, xui_surface pSurface, xui_surface_desc_t* pDesc);
int xuiInternalXgeSurfaceReadRGBA(xui_proxy pProxy, xui_surface pSurface, void* pPixels, int iStride);
int xuiInternalXgeSurfaceGetGeneration(xui_proxy pProxy, xui_surface pSurface, uint32_t* pGeneration);
int xuiInternalXgeSurfaceDrawTo(xui_proxy pProxy, xui_surface pTarget, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags);
void xuiInternalXgeSurfaceDestroy(xui_proxy pProxy, xui_surface pSurface);
int xuiInternalXgeSurfaceClear(xui_proxy pProxy, xui_surface pTarget, uint32_t iColor);
int xuiInternalXgeFontGetMetrics(xui_proxy pProxy, xui_font pFont, xui_font_metrics_t* pMetrics);
int xuiInternalXgeFontCreateSized(xui_proxy pProxy, xui_font* ppFont, xui_font pSource, float fSize);
int xuiInternalXgeFontLoadSystem(xui_proxy pProxy,xui_font* ppFont,const xui_system_font_desc_t* pDesc);
void xuiInternalXgeFontDestroy(xui_proxy pProxy, xui_font pFont);
int xuiInternalXgeTextShape(xui_proxy pProxy, const xui_text_item_t* pTextItem, xui_text_shape_t* pShape);
int xuiInternalXgeTextMeasure(xui_proxy pProxy, const xui_text_item_t* pTextItem, xui_vec2_t* pSize);
int xuiInternalXgeTextDraw(xui_proxy pProxy, xui_surface pTarget, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags);
int xuiInternalXgeDrawTextShapeRangeSpans(xui_proxy proxy,xui_draw_context draw,
    const xui_text_shape_t* shape,int start,int end,xui_rect_t rect,
    uint32_t color,uint32_t flags,float offset,const xui_text_paint_span_t* spans,int count);
int xuiInternalXgeDrawTextShapeRange(xui_proxy proxy,xui_draw_context draw,
    const xui_text_shape_t* shape,int start,int end,xui_rect_t rect,uint32_t color,uint32_t flags);
int xuiInternalXgeTextShapeRangeMeasure(xui_proxy proxy,const xui_text_shape_t* shape,
    int start,int end,xui_vec2_t* size);
int xuiInternalXgeDrawBegin(xui_proxy proxy,xui_draw_context* output,xui_surface target);
int xuiInternalXgeDrawEnd(xui_proxy pProxy, xui_draw_context pDraw);
int xuiInternalXgeDrawPath(xui_proxy pProxy, xui_draw_context pDraw, const xui_path_command_t* pCommands, int iCommandCount, const xui_path_style_t* pStyle, float fTolerance);
int xuiInternalXgeDrawSvgPath(xui_proxy pProxy, xui_draw_context pDraw, const char* sPath, xui_rect_t tViewBox, xui_rect_t tTarget, const xui_path_style_t* pStyle, float fTolerance);

#endif
