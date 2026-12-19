/* Test executable only. GNU ld redirects external calls to private XUI
 * draw functions here. Native graphics and public handles retain their
 * normal implementation in the SDK and in end-to-end pixel tests. */
#include "xui_test_recorder.h"
#include "xui_internal.h"
#include "xui_box.h"
#include "xui_native_draw.h"
#include "xui_xge_features.h"

extern __typeof__(xuiInternalDrawBox) __real_xuiInternalDrawBox;
extern __typeof__(xuiInternalDrawBox) __wrap_xuiInternalDrawBox;
int __wrap_xuiInternalDrawBox(xui_draw_context draw, xui_rect_t rect,
	float radius, uint32_t fill, float width, uint32_t border)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalDrawGroup(draw));
	if ( !hooks ) return __real_xuiInternalDrawBox(draw, rect, radius, fill, width, border);
	(void)radius;
	if ( !hooks || !draw ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( rect.fW <= 0 || rect.fH <= 0 ) return XUI_OK;
	int status = (fill & 255u) ? hooks->drawRectFill(hooks, draw, rect, fill) : XUI_OK;
	if ( status != XUI_OK || width <= 0 || !(border & 255u) ) return status;
	return hooks->drawRectStroke(hooks, draw, rect, width, border);
}

extern __typeof__(xuiInternalFillBoxPart) __wrap_xuiInternalFillBoxPart;
int __wrap_xuiInternalFillBoxPart(xui_draw_context draw, xui_rect_t box,
	xui_rect_t part, float radius, uint32_t fill)
{
	(void)box;
	return __wrap_xuiInternalDrawBox(draw, part, radius, fill, 0, 0);
}

extern __typeof__(xuiClipboardSetText) __real_xuiClipboardSetText;
extern __typeof__(xuiClipboardSetText) __wrap_xuiClipboardSetText;
int __wrap_xuiClipboardSetText(xui_context context, const char* text)
{
	xui_test_hooks owner = xuiTestContextHooks(context);
	if ( !owner ) return __real_xuiClipboardSetText(context, text);
	if ( !owner->clipboardSetText ) return XUI_ERROR_UNSUPPORTED;
	return owner->clipboardSetText(owner, text);
}

extern __typeof__(xuiClipboardGetText) __real_xuiClipboardGetText;
extern __typeof__(xuiClipboardGetText) __wrap_xuiClipboardGetText;
int __wrap_xuiClipboardGetText(xui_context context, char* text, int capacity)
{
	xui_test_hooks owner = xuiTestContextHooks(context);
	if ( !owner ) return __real_xuiClipboardGetText(context, text, capacity);
	if ( !owner->clipboardGetText ) return XUI_ERROR_UNSUPPORTED;
	return owner->clipboardGetText(owner, text, capacity);
}

extern __typeof__(xuiClipboardGetData) __real_xuiClipboardGetData;
extern __typeof__(xuiClipboardGetData) __wrap_xuiClipboardGetData;
int __wrap_xuiClipboardGetData(xui_context context, const char* format, void* data, size_t capacity)
{
	xui_test_hooks owner = xuiTestContextHooks(context);
	if ( !owner ) return __real_xuiClipboardGetData(context, format, data, capacity);
	if ( !owner->clipboardGetData ) return XUI_ERROR_UNSUPPORTED;
	return owner->clipboardGetData(owner, format, data, capacity);
}

extern __typeof__(xuiClipboardSetItems) __real_xuiClipboardSetItems;
extern __typeof__(xuiClipboardSetItems) __wrap_xuiClipboardSetItems;
int __wrap_xuiClipboardSetItems(xui_context context, const xui_clipboard_item_t* items, int count)
{
	xui_test_hooks owner = xuiTestContextHooks(context);
	if ( !owner ) return __real_xuiClipboardSetItems(context, items, count);
	if ( !owner->clipboardSetItems ) return XUI_ERROR_UNSUPPORTED;
	return owner->clipboardSetItems(owner, items, count);
}

extern __typeof__(xuiInternalClipboardPublish) __real_xuiInternalClipboardPublish;
extern __typeof__(xuiInternalClipboardPublish) __wrap_xuiInternalClipboardPublish;
int __wrap_xuiInternalClipboardPublish(xui_context context, const xui_clipboard_item_t* items, int count, const xn_transfer_services_v1* services)
{
	xui_test_hooks owner = xuiTestContextHooks(context);
	if ( !owner ) return __real_xuiInternalClipboardPublish(context, items, count, services);
	if ( !owner->clipboardSetItemsWithTransfer ) return XUI_ERROR_UNSUPPORTED;
	return owner->clipboardSetItemsWithTransfer(owner, items, count, services);
}

extern __typeof__(xuiInternalImeSetEnabled) __real_xuiInternalImeSetEnabled;
extern __typeof__(xuiInternalImeSetEnabled) __wrap_xuiInternalImeSetEnabled;
int __wrap_xuiInternalImeSetEnabled(xui_context context, int enabled)
{
	xui_test_hooks owner = xuiTestContextHooks(context);
	if ( !owner ) return __real_xuiInternalImeSetEnabled(context, enabled);
	if ( !owner->imeSetEnabled ) return XUI_OK;
	return owner->imeSetEnabled(owner, enabled);
}

extern __typeof__(xuiInternalImeSetCandidateRect) __real_xuiInternalImeSetCandidateRect;
extern __typeof__(xuiInternalImeSetCandidateRect) __wrap_xuiInternalImeSetCandidateRect;
int __wrap_xuiInternalImeSetCandidateRect(xui_context context, xui_rect_t rect)
{
	xui_test_hooks owner = xuiTestContextHooks(context);
	if ( !owner ) return __real_xuiInternalImeSetCandidateRect(context, rect);
	if ( !owner->imeSetCandidateRect ) return XUI_OK;
	return owner->imeSetCandidateRect(owner, rect);
}

extern __typeof__(xuiInternalClockSeconds) __real_xuiInternalClockSeconds;
extern __typeof__(xuiInternalClockSeconds) __wrap_xuiInternalClockSeconds;
double __wrap_xuiInternalClockSeconds(xui_context context)
{
	xui_test_hooks owner = xuiTestContextHooks(context);
	if ( !owner ) return __real_xuiInternalClockSeconds(context);
	if ( !owner->clockSeconds ) return -1.0;
	return owner->clockSeconds(owner);
}

extern __typeof__(xuiInternalRequestFrame) __real_xuiInternalRequestFrame;
extern __typeof__(xuiInternalRequestFrame) __wrap_xuiInternalRequestFrame;
void __wrap_xuiInternalRequestFrame(xui_context context, float delay)
{
	xui_test_hooks owner = xuiTestContextHooks(context);
	if ( !owner ) { __real_xuiInternalRequestFrame(context, delay); return; }
	if ( !owner->requestFrame ) return;
	owner->requestFrame(owner, delay);
}

extern __typeof__(xuiInternalBeginCacheDraw) __real_xuiInternalBeginCacheDraw;
extern __typeof__(xuiInternalBeginCacheDraw) __wrap_xuiInternalBeginCacheDraw;
int __wrap_xuiInternalBeginCacheDraw(xui_resource_group group, xui_draw_context* draw, xui_surface target)
{
	xui_test_hooks owner = xuiTestGroupHooks(group);
	if ( !owner ) return __real_xuiInternalBeginCacheDraw(group, draw, target);
	return owner->drawBegin(owner, draw, target);
}

extern __typeof__(xuiInternalComposeSurface) __real_xuiInternalComposeSurface;
extern __typeof__(xuiInternalComposeSurface) __wrap_xuiInternalComposeSurface;
int __wrap_xuiInternalComposeSurface(xui_composition_t* composition, xui_surface source,
	xui_rect_t src, xui_rect_t dst)
{
	xui_test_hooks hooks = xuiTestGroupHooks(composition->pGroup);
	if ( !hooks ) return __real_xuiInternalComposeSurface(composition, source, src, dst);
	return hooks->surfaceDrawTo(hooks, composition->pTarget, source, src, dst, XUI_COLOR_WHITE, 0);
}

extern __typeof__(xuiInternalComposeEnd) __real_xuiInternalComposeEnd;
extern __typeof__(xuiInternalComposeEnd) __wrap_xuiInternalComposeEnd;
int __wrap_xuiInternalComposeEnd(xui_composition_t* composition)
{
	if ( !xuiTestGroupHooks(composition->pGroup) ) return __real_xuiInternalComposeEnd(composition);
	return XUI_OK;
}

extern __typeof__(xuiInternalXgeDrawBuiltinIcon) __real_xuiInternalXgeDrawBuiltinIcon;
extern __typeof__(xuiInternalXgeDrawBuiltinIcon) __wrap_xuiInternalXgeDrawBuiltinIcon;
int __wrap_xuiInternalXgeDrawBuiltinIcon(xui_draw_context draw,
	const char* name, xui_rect_t rect, uint32_t color)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalDrawGroup(draw));
	if ( !hooks ) return __real_xuiInternalXgeDrawBuiltinIcon(draw, name, rect, color);
	return XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalDrawPoint) __real_xuiInternalDrawPoint;
extern __typeof__(xuiInternalDrawPoint) __wrap_xuiInternalDrawPoint;
int __wrap_xuiInternalDrawPoint(xui_draw_context pDraw, float fX, float fY, float fSize, uint32_t iColor)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalDrawGroup(pDraw));
	if ( !hooks ) return __real_xuiInternalDrawPoint(pDraw, fX, fY, fSize, iColor);
	return hooks->drawPoint ? hooks->drawPoint(hooks, pDraw, fX, fY, fSize, iColor) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalDrawLine) __real_xuiInternalDrawLine;
extern __typeof__(xuiInternalDrawLine) __wrap_xuiInternalDrawLine;
int __wrap_xuiInternalDrawLine(xui_draw_context pDraw, float fX0, float fY0, float fX1, float fY1, float fWidth, uint32_t iColor)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalDrawGroup(pDraw));
	if ( !hooks ) return __real_xuiInternalDrawLine(pDraw, fX0, fY0, fX1, fY1, fWidth, iColor);
	return hooks->drawLine ? hooks->drawLine(hooks, pDraw, fX0, fY0, fX1, fY1, fWidth, iColor) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalDrawTriangleFill) __real_xuiInternalDrawTriangleFill;
extern __typeof__(xuiInternalDrawTriangleFill) __wrap_xuiInternalDrawTriangleFill;
int __wrap_xuiInternalDrawTriangleFill(xui_draw_context pDraw, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, uint32_t iColor)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalDrawGroup(pDraw));
	if ( !hooks ) return __real_xuiInternalDrawTriangleFill(pDraw, tA, tB, tC, iColor);
	return hooks->drawTriangleFill ? hooks->drawTriangleFill(hooks, pDraw, tA, tB, tC, iColor) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalDrawTriangleStroke) __real_xuiInternalDrawTriangleStroke;
extern __typeof__(xuiInternalDrawTriangleStroke) __wrap_xuiInternalDrawTriangleStroke;
int __wrap_xuiInternalDrawTriangleStroke(xui_draw_context pDraw, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, float fWidth, uint32_t iColor)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalDrawGroup(pDraw));
	if ( !hooks ) return __real_xuiInternalDrawTriangleStroke(pDraw, tA, tB, tC, fWidth, iColor);
	return hooks->drawTriangleStroke ? hooks->drawTriangleStroke(hooks, pDraw, tA, tB, tC, fWidth, iColor) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalDrawRectFill) __real_xuiInternalDrawRectFill;
extern __typeof__(xuiInternalDrawRectFill) __wrap_xuiInternalDrawRectFill;
int __wrap_xuiInternalDrawRectFill(xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalDrawGroup(pDraw));
	if ( !hooks ) return __real_xuiInternalDrawRectFill(pDraw, tRect, iColor);
	return hooks->drawRectFill ? hooks->drawRectFill(hooks, pDraw, tRect, iColor) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalDrawRectStroke) __real_xuiInternalDrawRectStroke;
extern __typeof__(xuiInternalDrawRectStroke) __wrap_xuiInternalDrawRectStroke;
int __wrap_xuiInternalDrawRectStroke(xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalDrawGroup(pDraw));
	if ( !hooks ) return __real_xuiInternalDrawRectStroke(pDraw, tRect, fWidth, iColor);
	return hooks->drawRectStroke ? hooks->drawRectStroke(hooks, pDraw, tRect, fWidth, iColor) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalDrawCircleFill) __real_xuiInternalDrawCircleFill;
extern __typeof__(xuiInternalDrawCircleFill) __wrap_xuiInternalDrawCircleFill;
int __wrap_xuiInternalDrawCircleFill(xui_draw_context pDraw, float fX, float fY, float fRadius, uint32_t iColor)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalDrawGroup(pDraw));
	if ( !hooks ) return __real_xuiInternalDrawCircleFill(pDraw, fX, fY, fRadius, iColor);
	return hooks->drawCircleFill ? hooks->drawCircleFill(hooks, pDraw, fX, fY, fRadius, iColor) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalDrawCircleStroke) __real_xuiInternalDrawCircleStroke;
extern __typeof__(xuiInternalDrawCircleStroke) __wrap_xuiInternalDrawCircleStroke;
int __wrap_xuiInternalDrawCircleStroke(xui_draw_context pDraw, float fX, float fY, float fRadius, float fWidth, uint32_t iColor)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalDrawGroup(pDraw));
	if ( !hooks ) return __real_xuiInternalDrawCircleStroke(pDraw, fX, fY, fRadius, fWidth, iColor);
	return hooks->drawCircleStroke ? hooks->drawCircleStroke(hooks, pDraw, fX, fY, fRadius, fWidth, iColor) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalDrawClearRect) __real_xuiInternalDrawClearRect;
extern __typeof__(xuiInternalDrawClearRect) __wrap_xuiInternalDrawClearRect;
int __wrap_xuiInternalDrawClearRect(xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalDrawGroup(pDraw));
	if ( !hooks ) return __real_xuiInternalDrawClearRect(pDraw, tRect, iColor);
	return hooks->drawClearRect ? hooks->drawClearRect(hooks, pDraw, tRect, iColor) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalDrawMeshTriangles) __real_xuiInternalDrawMeshTriangles;
extern __typeof__(xuiInternalDrawMeshTriangles) __wrap_xuiInternalDrawMeshTriangles;
int __wrap_xuiInternalDrawMeshTriangles(xui_draw_context pDraw, const xui_mesh_vertex_t* pVertices, int iVertexCount, const uint32_t* pIndices, int iIndexCount, uint32_t iFlags)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalDrawGroup(pDraw));
	if ( !hooks ) return __real_xuiInternalDrawMeshTriangles(pDraw, pVertices, iVertexCount, pIndices, iIndexCount, iFlags);
	return hooks->drawMeshTriangles ? hooks->drawMeshTriangles(hooks, pDraw, pVertices, iVertexCount, pIndices, iIndexCount, iFlags) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalDrawSurface) __real_xuiInternalDrawSurface;
extern __typeof__(xuiInternalDrawSurface) __wrap_xuiInternalDrawSurface;
int __wrap_xuiInternalDrawSurface(xui_draw_context pDraw, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalDrawGroup(pDraw));
	if ( !hooks ) return __real_xuiInternalDrawSurface(pDraw, pSurface, tSrc, tDst, iColor, iFlags);
	return hooks->drawSurface ? hooks->drawSurface(hooks, pDraw, pSurface, tSrc, tDst, iColor, iFlags) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalDrawSurfaceQuad) __real_xuiInternalDrawSurfaceQuad;
extern __typeof__(xuiInternalDrawSurfaceQuad) __wrap_xuiInternalDrawSurfaceQuad;
int __wrap_xuiInternalDrawSurfaceQuad(xui_draw_context pDraw, xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalDrawGroup(pDraw));
	if ( !hooks ) return __real_xuiInternalDrawSurfaceQuad(pDraw, pSurface, pVertices, iFlags);
	return hooks->drawSurfaceQuad ? hooks->drawSurfaceQuad(hooks, pDraw, pSurface, pVertices, iFlags) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalDrawText) __real_xuiInternalDrawText;
extern __typeof__(xuiInternalDrawText) __wrap_xuiInternalDrawText;
int __wrap_xuiInternalDrawText(xui_draw_context pDraw, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalDrawGroup(pDraw));
	if ( !hooks ) return __real_xuiInternalDrawText(pDraw, pTextItem, tRect, iColor, iFlags);
	return hooks->drawText ? hooks->drawText(hooks, pDraw, pTextItem, tRect, iColor, iFlags) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalDrawTextSpans) __real_xuiInternalDrawTextSpans;
extern __typeof__(xuiInternalDrawTextSpans) __wrap_xuiInternalDrawTextSpans;
int __wrap_xuiInternalDrawTextSpans(xui_draw_context pDraw, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags, const xui_text_paint_span_t* pSpans, int iSpanCount)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalDrawGroup(pDraw));
	if ( !hooks ) return __real_xuiInternalDrawTextSpans(pDraw, pTextItem, tRect, iColor, iFlags, pSpans, iSpanCount);
	return hooks->drawTextSpans ? hooks->drawTextSpans(hooks, pDraw, pTextItem, tRect, iColor, iFlags, pSpans, iSpanCount) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalDrawClipGet) __real_xuiInternalDrawClipGet;
extern __typeof__(xuiInternalDrawClipGet) __wrap_xuiInternalDrawClipGet;
int __wrap_xuiInternalDrawClipGet(xui_draw_context pDraw, xui_rect_t* pRect, int* pHasClip)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalDrawGroup(pDraw));
	if ( !hooks ) return __real_xuiInternalDrawClipGet(pDraw, pRect, pHasClip);
	return hooks->drawClipGet ? hooks->drawClipGet(hooks, pDraw, pRect, pHasClip) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalDrawClipSet) __real_xuiInternalDrawClipSet;
extern __typeof__(xuiInternalDrawClipSet) __wrap_xuiInternalDrawClipSet;
int __wrap_xuiInternalDrawClipSet(xui_draw_context pDraw, xui_rect_t tRect)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalDrawGroup(pDraw));
	if ( !hooks ) return __real_xuiInternalDrawClipSet(pDraw, tRect);
	return hooks->drawClipSet ? hooks->drawClipSet(hooks, pDraw, tRect) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalDrawClipClear) __real_xuiInternalDrawClipClear;
extern __typeof__(xuiInternalDrawClipClear) __wrap_xuiInternalDrawClipClear;
int __wrap_xuiInternalDrawClipClear(xui_draw_context pDraw)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalDrawGroup(pDraw));
	if ( !hooks ) return __real_xuiInternalDrawClipClear(pDraw);
	return hooks->drawClipClear ? hooks->drawClipClear(hooks, pDraw) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalXgeSurfaceCreate) __real_xuiInternalXgeSurfaceCreate;
extern __typeof__(xuiInternalXgeSurfaceCreate) __wrap_xuiInternalXgeSurfaceCreate;
int __wrap_xuiInternalXgeSurfaceCreate(xui_resource_group group, xui_surface* ppSurface, const xui_surface_desc_t* pDesc)
{
	xui_test_hooks hooks = xuiTestGroupHooks(group);
	if ( !hooks ) return __real_xuiInternalXgeSurfaceCreate(group, ppSurface, pDesc);
	return hooks->surfaceCreate ? hooks->surfaceCreate(hooks, ppSurface, pDesc) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalXgeSurfaceCreateRGBA) __real_xuiInternalXgeSurfaceCreateRGBA;
extern __typeof__(xuiInternalXgeSurfaceCreateRGBA) __wrap_xuiInternalXgeSurfaceCreateRGBA;
int __wrap_xuiInternalXgeSurfaceCreateRGBA(xui_resource_group group, xui_surface* ppSurface, int iWidth, int iHeight, const void* pPixels, int iStride, uint32_t iFlags)
{
	xui_test_hooks hooks = xuiTestGroupHooks(group);
	if ( !hooks ) return __real_xuiInternalXgeSurfaceCreateRGBA(group, ppSurface, iWidth, iHeight, pPixels, iStride, iFlags);
	return hooks->surfaceCreateRGBA ? hooks->surfaceCreateRGBA(hooks, ppSurface, iWidth, iHeight, pPixels, iStride, iFlags) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalXgeSurfaceLoadFile) __real_xuiInternalXgeSurfaceLoadFile;
extern __typeof__(xuiInternalXgeSurfaceLoadFile) __wrap_xuiInternalXgeSurfaceLoadFile;
int __wrap_xuiInternalXgeSurfaceLoadFile(xui_resource_group group, xui_surface* ppSurface, const char* sPath, uint32_t iFlags)
{
	xui_test_hooks hooks = xuiTestGroupHooks(group);
	if ( !hooks ) return __real_xuiInternalXgeSurfaceLoadFile(group, ppSurface, sPath, iFlags);
	return hooks->surfaceLoadFile ? hooks->surfaceLoadFile(hooks, ppSurface, sPath, iFlags) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalXgeSurfaceLoadMemory) __real_xuiInternalXgeSurfaceLoadMemory;
extern __typeof__(xuiInternalXgeSurfaceLoadMemory) __wrap_xuiInternalXgeSurfaceLoadMemory;
int __wrap_xuiInternalXgeSurfaceLoadMemory(xui_resource_group group, xui_surface* ppSurface, const void* pData, int iSize, uint32_t iFlags)
{
	xui_test_hooks hooks = xuiTestGroupHooks(group);
	if ( !hooks ) return __real_xuiInternalXgeSurfaceLoadMemory(group, ppSurface, pData, iSize, iFlags);
	return hooks->surfaceLoadMemory ? hooks->surfaceLoadMemory(hooks, ppSurface, pData, iSize, iFlags) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalXgeSurfaceGetDesc) __real_xuiInternalXgeSurfaceGetDesc;
extern __typeof__(xuiInternalXgeSurfaceGetDesc) __wrap_xuiInternalXgeSurfaceGetDesc;
int __wrap_xuiInternalXgeSurfaceGetDesc(xui_surface pSurface, xui_surface_desc_t* pDesc)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalSurfaceGroup(pSurface));
	if ( !hooks ) return __real_xuiInternalXgeSurfaceGetDesc(pSurface, pDesc);
	return hooks->surfaceGetDesc ? hooks->surfaceGetDesc(hooks, pSurface, pDesc) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalXgeSurfaceReadRGBA) __real_xuiInternalXgeSurfaceReadRGBA;
extern __typeof__(xuiInternalXgeSurfaceReadRGBA) __wrap_xuiInternalXgeSurfaceReadRGBA;
int __wrap_xuiInternalXgeSurfaceReadRGBA(xui_resource_group group, xui_surface pSurface, void* pPixels, int iStride)
{
	xui_test_hooks hooks = xuiTestGroupHooks(group);
	if ( !hooks ) return __real_xuiInternalXgeSurfaceReadRGBA(group, pSurface, pPixels, iStride);
	return hooks->surfaceReadRGBA ? hooks->surfaceReadRGBA(hooks, pSurface, pPixels, iStride) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalXgeSurfaceGetGeneration) __real_xuiInternalXgeSurfaceGetGeneration;
extern __typeof__(xuiInternalXgeSurfaceGetGeneration) __wrap_xuiInternalXgeSurfaceGetGeneration;
int __wrap_xuiInternalXgeSurfaceGetGeneration(xui_surface pSurface, uint32_t* pGeneration)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalSurfaceGroup(pSurface));
	if ( !hooks ) return __real_xuiInternalXgeSurfaceGetGeneration(pSurface, pGeneration);
	return hooks->surfaceGetGeneration ? hooks->surfaceGetGeneration(hooks, pSurface, pGeneration) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalXgeSurfaceDrawTo) __real_xuiInternalXgeSurfaceDrawTo;
extern __typeof__(xuiInternalXgeSurfaceDrawTo) __wrap_xuiInternalXgeSurfaceDrawTo;
int __wrap_xuiInternalXgeSurfaceDrawTo(xui_resource_group group, xui_surface pTarget, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags)
{
	xui_test_hooks hooks = xuiTestGroupHooks(group);
	if ( !hooks ) return __real_xuiInternalXgeSurfaceDrawTo(group, pTarget, pSurface, tSrc, tDst, iColor, iFlags);
	return hooks->surfaceDrawTo ? hooks->surfaceDrawTo(hooks, pTarget, pSurface, tSrc, tDst, iColor, iFlags) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalXgeSurfaceDestroy) __real_xuiInternalXgeSurfaceDestroy;
extern __typeof__(xuiInternalXgeSurfaceDestroy) __wrap_xuiInternalXgeSurfaceDestroy;
void __wrap_xuiInternalXgeSurfaceDestroy(xui_resource_group group, xui_surface pSurface)
{
	xui_test_hooks hooks = xuiTestGroupHooks(group);
	if ( !hooks ) { __real_xuiInternalXgeSurfaceDestroy(group, pSurface); return; }
	if ( hooks->surfaceDestroy ) hooks->surfaceDestroy(hooks, pSurface);
}

extern __typeof__(xuiInternalXgeSurfaceClear) __real_xuiInternalXgeSurfaceClear;
extern __typeof__(xuiInternalXgeSurfaceClear) __wrap_xuiInternalXgeSurfaceClear;
int __wrap_xuiInternalXgeSurfaceClear(xui_resource_group group, xui_surface pTarget, uint32_t iColor)
{
	xui_test_hooks hooks = xuiTestGroupHooks(group);
	if ( !hooks ) return __real_xuiInternalXgeSurfaceClear(group, pTarget, iColor);
	return hooks->surfaceClear ? hooks->surfaceClear(hooks, pTarget, iColor) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalXgeFontGetMetrics) __real_xuiInternalXgeFontGetMetrics;
extern __typeof__(xuiInternalXgeFontGetMetrics) __wrap_xuiInternalXgeFontGetMetrics;
int __wrap_xuiInternalXgeFontGetMetrics(xui_font pFont, xui_font_metrics_t* pMetrics)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalFontGroup(pFont));
	if ( !hooks ) return __real_xuiInternalXgeFontGetMetrics(pFont, pMetrics);
	return hooks->fontGetMetrics ? hooks->fontGetMetrics(hooks, pFont, pMetrics) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalXgeFontCreateSized) __real_xuiInternalXgeFontCreateSized;
extern __typeof__(xuiInternalXgeFontCreateSized) __wrap_xuiInternalXgeFontCreateSized;
int __wrap_xuiInternalXgeFontCreateSized(xui_resource_group group, xui_font* ppFont, xui_font pSource, float fSize)
{
	xui_test_hooks hooks = xuiTestGroupHooks(group);
	if ( !hooks ) return __real_xuiInternalXgeFontCreateSized(group, ppFont, pSource, fSize);
	return hooks->fontCreateSized ? hooks->fontCreateSized(hooks, ppFont, pSource, fSize) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalXgeFontLoadSystem) __real_xuiInternalXgeFontLoadSystem;
extern __typeof__(xuiInternalXgeFontLoadSystem) __wrap_xuiInternalXgeFontLoadSystem;
int __wrap_xuiInternalXgeFontLoadSystem(xui_resource_group group, xui_font* ppFont,const xui_system_font_desc_t* pDesc)
{
	xui_test_hooks hooks = xuiTestGroupHooks(group);
	if ( !hooks ) return __real_xuiInternalXgeFontLoadSystem(group, ppFont, pDesc);
	return hooks->fontLoadSystem ? hooks->fontLoadSystem(hooks, ppFont, pDesc) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalXgeFontDestroy) __real_xuiInternalXgeFontDestroy;
extern __typeof__(xuiInternalXgeFontDestroy) __wrap_xuiInternalXgeFontDestroy;
void __wrap_xuiInternalXgeFontDestroy(xui_resource_group group, xui_font pFont)
{
	xui_test_hooks hooks = xuiTestGroupHooks(group);
	if ( !hooks ) { __real_xuiInternalXgeFontDestroy(group, pFont); return; }
	if ( hooks->fontDestroy ) hooks->fontDestroy(hooks, pFont);
}

extern __typeof__(xuiInternalXgeTextShape) __real_xuiInternalXgeTextShape;
extern __typeof__(xuiInternalXgeTextShape) __wrap_xuiInternalXgeTextShape;
int __wrap_xuiInternalXgeTextShape(const xui_text_item_t* pTextItem, xui_text_shape_t* pShape)
{
	xui_test_hooks hooks = xuiTestGroupHooks(pTextItem && pTextItem->pFont ? xuiInternalFontGroup(pTextItem->pFont) : NULL);
	if ( !hooks ) return __real_xuiInternalXgeTextShape(pTextItem, pShape);
	return hooks->textShape ? hooks->textShape(hooks, pTextItem, pShape) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalXgeTextMeasure) __real_xuiInternalXgeTextMeasure;
extern __typeof__(xuiInternalXgeTextMeasure) __wrap_xuiInternalXgeTextMeasure;
int __wrap_xuiInternalXgeTextMeasure(const xui_text_item_t* pTextItem, xui_vec2_t* pSize)
{
	xui_test_hooks hooks = xuiTestGroupHooks(pTextItem && pTextItem->pFont ? xuiInternalFontGroup(pTextItem->pFont) : NULL);
	if ( !hooks ) return __real_xuiInternalXgeTextMeasure(pTextItem, pSize);
	return hooks->textMeasure ? hooks->textMeasure(hooks, pTextItem, pSize) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalXgeTextDraw) __real_xuiInternalXgeTextDraw;
extern __typeof__(xuiInternalXgeTextDraw) __wrap_xuiInternalXgeTextDraw;
int __wrap_xuiInternalXgeTextDraw(xui_resource_group group, xui_surface pTarget, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags)
{
	xui_test_hooks hooks = xuiTestGroupHooks(group);
	if ( !hooks ) return __real_xuiInternalXgeTextDraw(group, pTarget, pTextItem, tRect, iColor, iFlags);
	return hooks->textDraw ? hooks->textDraw(hooks, pTarget, pTextItem, tRect, iColor, iFlags) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalXgeDrawTextShapeRangeSpans) __real_xuiInternalXgeDrawTextShapeRangeSpans;
extern __typeof__(xuiInternalXgeDrawTextShapeRangeSpans) __wrap_xuiInternalXgeDrawTextShapeRangeSpans;
int __wrap_xuiInternalXgeDrawTextShapeRangeSpans(xui_draw_context draw,
    const xui_text_shape_t* shape,int start,int end,xui_rect_t rect,
    uint32_t color,uint32_t flags,float offset,const xui_text_paint_span_t* spans,int count)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalDrawGroup(draw));
	if ( !hooks ) return __real_xuiInternalXgeDrawTextShapeRangeSpans(draw, shape, start, end, rect, color, flags, offset, spans, count);
	return hooks->drawTextShapeRangeSpans ? hooks->drawTextShapeRangeSpans(hooks, draw, shape, start, end, rect, color, flags, offset, spans, count) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalXgeDrawTextShapeRange) __real_xuiInternalXgeDrawTextShapeRange;
extern __typeof__(xuiInternalXgeDrawTextShapeRange) __wrap_xuiInternalXgeDrawTextShapeRange;
int __wrap_xuiInternalXgeDrawTextShapeRange(xui_draw_context draw,
    const xui_text_shape_t* shape,int start,int end,xui_rect_t rect,uint32_t color,uint32_t flags)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalDrawGroup(draw));
	if ( !hooks ) return __real_xuiInternalXgeDrawTextShapeRange(draw, shape, start, end, rect, color, flags);
	return hooks->drawTextShapeRange ? hooks->drawTextShapeRange(hooks, draw, shape, start, end, rect, color, flags) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalXgeTextShapeRangeMeasure) __real_xuiInternalXgeTextShapeRangeMeasure;
extern __typeof__(xuiInternalXgeTextShapeRangeMeasure) __wrap_xuiInternalXgeTextShapeRangeMeasure;
int __wrap_xuiInternalXgeTextShapeRangeMeasure(const xui_text_shape_t* shape,
    int start,int end,xui_vec2_t* size)
{
	xui_test_hooks hooks = xuiTestActiveHooks();
	if ( !hooks ) return __real_xuiInternalXgeTextShapeRangeMeasure(shape, start, end, size);
	return hooks->textShapeRangeMeasure ? hooks->textShapeRangeMeasure(hooks, shape, start, end, size) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalXgeDrawBegin) __real_xuiInternalXgeDrawBegin;
extern __typeof__(xuiInternalXgeDrawBegin) __wrap_xuiInternalXgeDrawBegin;
int __wrap_xuiInternalXgeDrawBegin(xui_resource_group group, xui_draw_context* output,xui_surface target)
{
	xui_test_hooks hooks = xuiTestGroupHooks(group);
	if ( !hooks ) return __real_xuiInternalXgeDrawBegin(group, output, target);
	return hooks->drawBegin ? hooks->drawBegin(hooks, output, target) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalXgeDrawEnd) __real_xuiInternalXgeDrawEnd;
extern __typeof__(xuiInternalXgeDrawEnd) __wrap_xuiInternalXgeDrawEnd;
int __wrap_xuiInternalXgeDrawEnd(xui_resource_group group, xui_draw_context pDraw)
{
	xui_test_hooks hooks = xuiTestGroupHooks(group);
	if ( !hooks ) return __real_xuiInternalXgeDrawEnd(group, pDraw);
	return hooks->drawEnd ? hooks->drawEnd(hooks, pDraw) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalXgeDrawPath) __real_xuiInternalXgeDrawPath;
extern __typeof__(xuiInternalXgeDrawPath) __wrap_xuiInternalXgeDrawPath;
int __wrap_xuiInternalXgeDrawPath(xui_draw_context pDraw, const xui_path_command_t* pCommands, int iCommandCount, const xui_path_style_t* pStyle, float fTolerance)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalDrawGroup(pDraw));
	if ( !hooks ) return __real_xuiInternalXgeDrawPath(pDraw, pCommands, iCommandCount, pStyle, fTolerance);
	return hooks->drawPath ? hooks->drawPath(hooks, pDraw, pCommands, iCommandCount, pStyle, fTolerance) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalXgeDrawSvgPath) __real_xuiInternalXgeDrawSvgPath;
extern __typeof__(xuiInternalXgeDrawSvgPath) __wrap_xuiInternalXgeDrawSvgPath;
int __wrap_xuiInternalXgeDrawSvgPath(xui_draw_context pDraw, const char* sPath, xui_rect_t tViewBox, xui_rect_t tTarget, const xui_path_style_t* pStyle, float fTolerance)
{
	xui_test_hooks hooks = xuiTestGroupHooks(xuiInternalDrawGroup(pDraw));
	if ( !hooks ) return __real_xuiInternalXgeDrawSvgPath(pDraw, sPath, tViewBox, tTarget, pStyle, fTolerance);
	return hooks->drawSvgPath ? hooks->drawSvgPath(hooks, pDraw, sPath, tViewBox, tTarget, pStyle, fTolerance) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalXgeZstdDecompress) __real_xuiInternalXgeZstdDecompress;
extern __typeof__(xuiInternalXgeZstdDecompress) __wrap_xuiInternalXgeZstdDecompress;
int __wrap_xuiInternalXgeZstdDecompress(void* output, int capacity, const void* input, int size, int* written)
{
	xui_test_hooks owner = xuiTestActiveHooks();
	if ( !owner ) return __real_xuiInternalXgeZstdDecompress(output, capacity, input, size, written);
	return owner->zstdDecompress ? owner->zstdDecompress(owner, output, capacity, input, size, written) : XUI_ERROR_UNSUPPORTED;
}

extern __typeof__(xuiInternalXgeLoadSvgIcon) __real_xuiInternalXgeLoadSvgIcon;
extern __typeof__(xuiInternalXgeLoadSvgIcon) __wrap_xuiInternalXgeLoadSvgIcon;
int __wrap_xuiInternalXgeLoadSvgIcon(xui_resource_group group, xui_surface* output, const char* path,
	const void* memory, int size, int width, int height)
{
	xui_test_hooks owner = xuiTestGroupHooks(group);
	if ( !owner ) return __real_xuiInternalXgeLoadSvgIcon(group, output, path, memory, size, width, height);
	if ( path ) return owner->surfaceLoadSvgFile(owner, output, path, width, height, 0);
	return owner->surfaceLoadSvgMemory(owner, output, memory, size, width, height, 0);
}
