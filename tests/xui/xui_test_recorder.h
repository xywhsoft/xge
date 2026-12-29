#ifndef XUI_TEST_RECORDER_H
#define XUI_TEST_RECORDER_H

#include "../../src/xui/core/xui_resource_group.h"

/* Deterministic white-box observations and fault injection. These hooks are
 * linked only into tests. No installed API can select or replace a renderer. */
typedef struct xui_test_hooks_t xui_test_hooks_t;
typedef xui_test_hooks_t* xui_test_hooks;

typedef int (*xui_clipboard_set_text_proc)(xui_test_hooks hooks, const char* sText);
typedef int (*xui_clipboard_get_text_proc)(xui_test_hooks hooks, char* sText, int iCapacity);
typedef int (*xui_clipboard_set_items_proc)(xui_test_hooks hooks,
	const xui_clipboard_item_t* pItems, int iItemCount);
typedef int (*xui_clipboard_set_items_with_transfer_proc)(xui_test_hooks proxy,
    const xui_clipboard_item_t* items,int count,const xn_transfer_services_v1* services);
typedef int (*xui_clipboard_get_data_proc)(xui_test_hooks hooks, const char* sFormat,
	void* pData, size_t iCapacity);
typedef int (*xui_ime_get_enabled_proc)(xui_test_hooks hooks);
typedef int (*xui_ime_set_enabled_proc)(xui_test_hooks hooks, int bEnabled);
typedef int (*xui_ime_set_candidate_rect_proc)(xui_test_hooks hooks, xui_rect_t tRect);
typedef int (*xui_surface_create_proc)(xui_test_hooks hooks, xui_surface* ppSurface, const xui_surface_desc_t* pDesc);
typedef int (*xui_surface_create_rgba_proc)(xui_test_hooks hooks, xui_surface* ppSurface, int iWidth, int iHeight, const void* pPixels, int iStride, uint32_t iFlags);
typedef int (*xui_surface_load_file_proc)(xui_test_hooks hooks, xui_surface* ppSurface, const char* sPath, uint32_t iFlags);
typedef int (*xui_surface_load_memory_proc)(xui_test_hooks hooks, xui_surface* ppSurface, const void* pData, int iSize, uint32_t iFlags);
typedef int (*xui_surface_load_svg_file_proc)(xui_test_hooks hooks, xui_surface* ppSurface, const char* sPath, int iWidth, int iHeight, uint32_t iFlags);
typedef int (*xui_surface_load_svg_memory_proc)(xui_test_hooks hooks, xui_surface* ppSurface, const void* pData, int iSize, int iWidth, int iHeight, uint32_t iFlags);
typedef int (*xui_surface_update_rgba_proc)(xui_test_hooks hooks, xui_surface pSurface, xui_rect_i_t tRect, const void* pPixels, int iStride);
typedef int (*xui_surface_read_rgba_proc)(xui_test_hooks hooks, xui_surface pSurface, void* pPixels, int iStride);
typedef int (*xui_surface_get_desc_proc)(xui_test_hooks hooks, xui_surface pSurface, xui_surface_desc_t* pDesc);
typedef int (*xui_surface_draw_proc)(xui_test_hooks hooks, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags);
typedef int (*xui_surface_clear_proc)(xui_test_hooks hooks, xui_surface pTarget, uint32_t iColor);
typedef int (*xui_surface_clear_rect_proc)(xui_test_hooks hooks, xui_surface pTarget, xui_rect_t tRect, uint32_t iColor);
typedef int (*xui_surface_draw_to_proc)(xui_test_hooks hooks, xui_surface pTarget, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags);
typedef int (*xui_surface_draw_quad_proc)(xui_test_hooks hooks, xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags);
typedef int (*xui_surface_draw_quad_to_proc)(xui_test_hooks hooks, xui_surface pTarget, xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags);
typedef int (*xui_surface_get_sampler_proc)(xui_test_hooks hooks, xui_surface pSurface, xui_surface_sampler_t* pSampler);
typedef int (*xui_surface_set_sampler_proc)(xui_test_hooks hooks, xui_surface pSurface, const xui_surface_sampler_t* pSampler);
typedef int (*xui_surface_get_generation_proc)(xui_test_hooks hooks, xui_surface pSurface, uint32_t* pGeneration);
typedef void (*xui_surface_destroy_proc)(xui_test_hooks hooks, xui_surface pSurface);
typedef int (*xui_shape_point_proc)(xui_test_hooks hooks, xui_surface pTarget, float fX, float fY, float fSize, uint32_t iColor);
typedef int (*xui_shape_line_proc)(xui_test_hooks hooks, xui_surface pTarget, float fX0, float fY0, float fX1, float fY1, float fWidth, uint32_t iColor);
typedef int (*xui_shape_triangle_fill_proc)(xui_test_hooks hooks, xui_surface pTarget, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, uint32_t iColor);
typedef int (*xui_shape_triangle_stroke_proc)(xui_test_hooks hooks, xui_surface pTarget, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, float fWidth, uint32_t iColor);
typedef int (*xui_shape_rect_fill_proc)(xui_test_hooks hooks, xui_surface pTarget, xui_rect_t tRect, uint32_t iColor);
typedef int (*xui_shape_rect_stroke_proc)(xui_test_hooks hooks, xui_surface pTarget, xui_rect_t tRect, float fWidth, uint32_t iColor);
typedef int (*xui_shape_circle_fill_proc)(xui_test_hooks hooks, xui_surface pTarget, float fX, float fY, float fRadius, uint32_t iColor);
typedef int (*xui_shape_circle_stroke_proc)(xui_test_hooks hooks, xui_surface pTarget, float fX, float fY, float fRadius, float fWidth, uint32_t iColor);
typedef int (*xui_font_load_file_proc)(xui_test_hooks hooks, xui_font* ppFont, const char* sPath, float fSize, uint32_t iFlags);
typedef int (*xui_font_load_memory_proc)(xui_test_hooks hooks, xui_font* ppFont, const void* pData, int iSize, float fSize, uint32_t iFlags);
typedef int (*xui_font_load_system_proc)(xui_test_hooks hooks, xui_font* ppFont, const xui_system_font_desc_t* pDesc);
typedef int (*xui_font_get_metrics_proc)(xui_test_hooks hooks, xui_font pFont, xui_font_metrics_t* pMetrics);
typedef void (*xui_font_destroy_proc)(xui_test_hooks hooks, xui_font pFont);
typedef int (*xui_font_create_sized_proc)(xui_test_hooks hooks, xui_font* ppFont, xui_font pSource, float fSize);
typedef int (*xui_text_measure_proc)(xui_test_hooks hooks, const xui_text_item_t* pTextItem, xui_vec2_t* pSize);
typedef int (*xui_text_draw_proc)(xui_test_hooks hooks, xui_surface pTarget, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags);
typedef int (*xui_draw_begin_proc)(xui_test_hooks hooks, xui_draw_context* ppDraw, xui_surface pTarget);
typedef int (*xui_draw_end_proc)(xui_test_hooks hooks, xui_draw_context pDraw);
typedef int (*xui_draw_clear_rect_proc)(xui_test_hooks hooks, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor);
typedef int (*xui_draw_surface_proc)(xui_test_hooks hooks, xui_draw_context pDraw, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags);
typedef int (*xui_draw_surface_quad_proc)(xui_test_hooks hooks, xui_draw_context pDraw, xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags);
typedef int (*xui_draw_mesh_triangles_proc)(xui_test_hooks hooks, xui_draw_context pDraw, const xui_mesh_vertex_t* pVertices, int iVertexCount, const uint32_t* pIndices, int iIndexCount, uint32_t iFlags);
typedef int (*xui_draw_path_proc)(xui_test_hooks hooks, xui_draw_context pDraw, const xui_path_command_t* pCommands, int iCommandCount, const xui_path_style_t* pStyle, float fTolerance);
typedef int (*xui_draw_svg_path_proc)(xui_test_hooks hooks, xui_draw_context pDraw, const char* sPath, xui_rect_t tViewBox, xui_rect_t tTarget, const xui_path_style_t* pStyle, float fTolerance);
typedef int (*xui_draw_point_proc)(xui_test_hooks hooks, xui_draw_context pDraw, float fX, float fY, float fSize, uint32_t iColor);
typedef int (*xui_draw_line_proc)(xui_test_hooks hooks, xui_draw_context pDraw, float fX0, float fY0, float fX1, float fY1, float fWidth, uint32_t iColor);
typedef int (*xui_draw_triangle_fill_proc)(xui_test_hooks hooks, xui_draw_context pDraw, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, uint32_t iColor);
typedef int (*xui_draw_triangle_stroke_proc)(xui_test_hooks hooks, xui_draw_context pDraw, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, float fWidth, uint32_t iColor);
typedef int (*xui_draw_rect_fill_proc)(xui_test_hooks hooks, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor);
typedef int (*xui_draw_rect_stroke_proc)(xui_test_hooks hooks, xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor);
typedef int (*xui_draw_circle_fill_proc)(xui_test_hooks hooks, xui_draw_context pDraw, float fX, float fY, float fRadius, uint32_t iColor);
typedef int (*xui_draw_circle_stroke_proc)(xui_test_hooks hooks, xui_draw_context pDraw, float fX, float fY, float fRadius, float fWidth, uint32_t iColor);
typedef int (*xui_draw_text_proc)(xui_test_hooks hooks, xui_draw_context pDraw, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags);
typedef int (*xui_draw_text_spans_proc)(xui_test_hooks hooks, xui_draw_context pDraw, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags,
	const xui_text_paint_span_t* pSpans, int iSpanCount);
typedef int (*xui_draw_clip_get_proc)(xui_test_hooks hooks, xui_draw_context pDraw, xui_rect_t* pRect, int* pHasClip);
typedef int (*xui_draw_clip_set_proc)(xui_test_hooks hooks, xui_draw_context pDraw, xui_rect_t tRect);
typedef int (*xui_draw_clip_clear_proc)(xui_test_hooks hooks, xui_draw_context pDraw);
typedef int (*xui_text_shape_proc)(xui_test_hooks hooks, const xui_text_item_t* pTextItem, xui_text_shape_t* pShape);
typedef int (*xui_draw_text_shape_range_proc)(xui_test_hooks hooks, xui_draw_context pDraw,
	const xui_text_shape_t* pShape, int iStart, int iEnd, xui_rect_t tRect,
	uint32_t iColor, uint32_t iFlags);
typedef int (*xui_text_shape_range_measure_proc)(xui_test_hooks hooks,
	const xui_text_shape_t* pShape, int iStart, int iEnd, xui_vec2_t* pSize);
typedef int (*xui_draw_text_shape_range_spans_proc)(xui_test_hooks hooks, xui_draw_context pDraw,
	const xui_text_shape_t* pShape, int iStart, int iEnd, xui_rect_t tRect,
	uint32_t iColor, uint32_t iFlags, float fDrawOffsetX,
	const xui_text_paint_span_t* pSpans, int iSpanCount);
typedef int (*xui_zstd_decompress_proc)(xui_test_hooks hooks, void* pOutput, int iOutputCapacity,
	const void* pInput, int iInputSize, int* pOutputSize);
typedef double (*xui_clock_seconds_proc)(xui_test_hooks hooks);
typedef void (*xui_request_frame_proc)(xui_test_hooks hooks, float fDelaySeconds);

struct xui_test_hooks_t {
	void* pUser;
	xui_resource_group group;
	xui_callback_owner_t lifetime;
	xui_test_hooks next;
	xui_clipboard_set_text_proc clipboardSetText;
	xui_clipboard_get_text_proc clipboardGetText;
	xui_ime_get_enabled_proc imeGetEnabled;
	xui_ime_set_enabled_proc imeSetEnabled;
	xui_ime_set_candidate_rect_proc imeSetCandidateRect;
	xui_surface_create_proc surfaceCreate;
	xui_surface_create_rgba_proc surfaceCreateRGBA;
	xui_surface_load_file_proc surfaceLoadFile;
	xui_surface_load_memory_proc surfaceLoadMemory;
	xui_surface_load_svg_file_proc surfaceLoadSvgFile;
	xui_surface_load_svg_memory_proc surfaceLoadSvgMemory;
	xui_surface_update_rgba_proc surfaceUpdateRGBA;
	xui_surface_read_rgba_proc surfaceReadRGBA;
	xui_surface_get_desc_proc surfaceGetDesc;
	xui_surface_draw_proc surfaceDraw;
	xui_surface_clear_proc surfaceClear;
	xui_surface_clear_rect_proc surfaceClearRect;
	xui_surface_draw_to_proc surfaceDrawTo;
	xui_surface_draw_quad_proc surfaceDrawQuad;
	xui_surface_draw_quad_to_proc surfaceDrawQuadTo;
	xui_surface_get_sampler_proc surfaceGetSampler;
	xui_surface_set_sampler_proc surfaceSetSampler;
	xui_surface_get_generation_proc surfaceGetGeneration;
	xui_surface_destroy_proc surfaceDestroy;
	xui_surface_destroy_proc onFinalizeSurface;
	xui_shape_point_proc shapePoint;
	xui_shape_line_proc shapeLine;
	xui_shape_triangle_fill_proc shapeTriangleFill;
	xui_shape_triangle_stroke_proc shapeTriangleStroke;
	xui_shape_rect_fill_proc shapeRectFill;
	xui_shape_rect_stroke_proc shapeRectStroke;
	xui_shape_circle_fill_proc shapeCircleFill;
	xui_shape_circle_stroke_proc shapeCircleStroke;
	xui_font_load_file_proc fontLoadFile;
	xui_font_load_memory_proc fontLoadMemory;
	xui_font_get_metrics_proc fontGetMetrics;
	xui_font_destroy_proc fontDestroy;
	xui_text_measure_proc textMeasure;
	xui_text_draw_proc textDraw;
	xui_draw_begin_proc drawBegin;
	xui_draw_end_proc drawEnd;
	xui_draw_end_proc onEnd;
	xui_draw_clear_rect_proc drawClearRect;
	xui_draw_surface_proc drawSurface;
	xui_draw_surface_quad_proc drawSurfaceQuad;
	xui_draw_mesh_triangles_proc drawMeshTriangles;
	xui_draw_path_proc drawPath;
	xui_draw_svg_path_proc drawSvgPath;
	xui_draw_point_proc drawPoint;
	xui_draw_line_proc drawLine;
	xui_draw_triangle_fill_proc drawTriangleFill;
	xui_draw_triangle_stroke_proc drawTriangleStroke;
	xui_draw_rect_fill_proc drawRectFill;
	xui_draw_rect_stroke_proc drawRectStroke;
	xui_draw_circle_fill_proc drawCircleFill;
	xui_draw_circle_stroke_proc drawCircleStroke;
	xui_draw_text_proc drawText;
	xui_draw_text_spans_proc drawTextSpans;
	xui_draw_clip_get_proc drawClipGet;
	xui_draw_clip_set_proc drawClipSet;
	xui_draw_clip_clear_proc drawClipClear;
	xui_text_shape_proc textShape;
	xui_draw_text_shape_range_proc drawTextShapeRange;
	xui_text_shape_range_measure_proc textShapeRangeMeasure;
	xui_draw_text_shape_range_spans_proc drawTextShapeRangeSpans;
	xui_clipboard_set_items_proc clipboardSetItems;
	xui_clipboard_get_data_proc clipboardGetData;
	xui_font_create_sized_proc fontCreateSized;
	xui_zstd_decompress_proc zstdDecompress;
	xui_clock_seconds_proc clockSeconds;
	xui_request_frame_proc requestFrame;
	xui_clipboard_set_items_with_transfer_proc clipboardSetItemsWithTransfer;
	xui_font_load_system_proc fontLoadSystem;
};

int xuiTestCreate(xui_test_hooks hooks, const xui_context_desc_t* desc, xui_context* output);
int xuiTestGroupCreate(xui_test_hooks hooks, const xui_callback_owner_t* lifetime, xui_resource_group* output);
int xuiTestGroupContext(xui_resource_group group, const xui_context_desc_t* desc, xui_context* output);
int xuiTestRecord(xui_context context, xui_test_hooks hooks);
xui_test_hooks xuiTestContextHooks(xui_context context);
xui_test_hooks xuiTestActiveHooks(void);
xui_test_hooks xuiTestGroupHooks(xui_resource_group group);


typedef struct xui_test_recorder_t {
	xui_test_hooks_t hooks;
	xui_clipboard_get_text_proc onClipboardGetText;
	char sClipboard[16384];
	unsigned char arrClipboardRich[65536];
	size_t iClipboardRichSize;
	unsigned char arrClipboardDocument[65536];
	size_t iClipboardDocumentSize;
	unsigned char arrClipboardHtml[65536];
	size_t iClipboardHtmlSize;
	unsigned char arrClipboardPng[65536];
	size_t iClipboardPngSize;
	int iMeshDrawCount;
	int iLastMeshVertexCount;
	int iLastMeshIndexCount;
	int iPathDrawCount;
	int iSvgPathDrawCount;
	int iLastPathCommandCount;
	float fLastPointX;
	float fLastPointY;
	int iSurfaceLoadCount;
	int iZstdDecompressCount;
	int iSvgSurfaceLoadCount;
	int iSurfaceDestroyCount;
	int iTextMeasureCount;
	int iSystemFontLoadCount;
	int iFontDestroyCount;
	int iFailSystemFontLoad;
	uint32_t iLastTextMeasureFlags;
	int iTextShapeCount;
	size_t iTextShapeBytes;
	uint32_t iLastTextShapeFlags;
	uint32_t iLastTextDrawItemFlags;
	int iLastTextDrawSize;
	int iTextShapeRangeDrawCount;
	int bRetainedText;
	int bGraphemeClusters;
	size_t iRetainedPaintCreated;
	size_t iRetainedPaintFreed;
	double fClockSeconds;
	float fLastFrameDelay;
	int iFrameRequestCount;
	int iDrawClipGetCount;
	int iDrawClipSetCount;
	int iDrawClipClearCount;
	xui_rect_t tLastDrawClip;
	int bLastDrawClipActive;
	int iFailNextSurfaceCreate;
	int iFailNextDrawEnd;
	int bSurfaceClearUnsupported;
} xui_test_recorder_t;

/* Private retained records in the fixtures hold no owning graph edges. */
static inline bool xuiTestPaintReady(const void* paint) { return paint != NULL; }
static inline bool xuiTestPaintTrace(const void* paint, xrtownershipvisitor visit, void* user)
{
	(void)visit; (void)user;
	return paint != NULL;
}
#define XUI_TEST_PAINT_OWNER(drop) \
	static int drop##Checked(void* paint) { drop(paint); return XUI_OK; } \
	static const xui_text_paint_ownership_v1_t drop##Ops = { \
		sizeof(xui_text_paint_ownership_v1_t), XUI_TEXT_PAINT_OWNERSHIP_V1_TAG, \
		xuiTestPaintReady, xuiTestPaintTrace, drop##Checked \
	}

void xuiTestRecorderInit(xui_test_recorder_t* pState);
void xuiTestRecorderEnableFrameClock(xui_test_recorder_t* pState, double fClockSeconds);
void xuiTestRecorderSetClockSeconds(xui_test_recorder_t* pState, double fClockSeconds);
void xuiTestRecorderFailNextSurfaceCreate(xui_test_recorder_t* pState, int iError);
void xuiTestRecorderFailNextDrawEnd(xui_test_recorder_t* pState, int iError);
void xuiTestRecorderSetSurfaceClearUnsupported(xui_test_recorder_t* pState, int bUnsupported);
void xuiTestRecorderFailSystemFontLoad(xui_test_recorder_t* pState, int iError);
int xuiTestRecorderSetClipboardText(xui_test_recorder_t* pState, const char* sText);
const char* xuiTestRecorderGetClipboardText(xui_test_recorder_t* pState);
int xuiTestSurfaceCreate(xui_test_recorder_t* pState, xui_surface* ppSurface, int iWidth, int iHeight, uint32_t iFlags);
void xuiTestSurfaceReset(xui_surface pSurface);
int xuiTestSurfaceGetDrawCount(xui_surface pSurface);
int xuiTestSurfaceGetRectFillCount(xui_surface pSurface);
int xuiTestSurfaceGetRectFillColorCount(xui_surface pSurface, uint32_t iColor);
int xuiTestSurfaceGetLastRectFillOrder(xui_surface pSurface, uint32_t iColor);
xui_rect_t xuiTestSurfaceGetLastRectFillColorRect(xui_surface pSurface, uint32_t iColor);
int xuiTestSurfaceGetTextDrawCount(xui_surface pSurface);
const char* xuiTestSurfaceGetLastText(xui_surface pSurface);
xui_rect_t xuiTestSurfaceGetLastRect(xui_surface pSurface);
xui_rect_t xuiTestSurfaceGetLastSrc(xui_surface pSurface);
xui_rect_t xuiTestSurfaceGetLastDst(xui_surface pSurface);
xui_rect_t xuiTestSurfaceGetLastTextRect(xui_surface pSurface);
uint32_t xuiTestSurfaceGetLastColor(xui_surface pSurface);
uint32_t xuiTestSurfaceGetLastTextColor(xui_surface pSurface);
int xuiTestRecorderGetMeshDrawCount(xui_test_recorder_t* pState);
int xuiTestRecorderGetLastMeshVertexCount(xui_test_recorder_t* pState);
int xuiTestRecorderGetLastMeshIndexCount(xui_test_recorder_t* pState);
int xuiTestRecorderGetPathDrawCount(xui_test_recorder_t* pState);
int xuiTestRecorderGetSvgPathDrawCount(xui_test_recorder_t* pState);
int xuiTestRecorderGetLastPathCommandCount(xui_test_recorder_t* pState);
void xuiTestRecorderGetLastPoint(xui_test_recorder_t* pState, float* pX, float* pY);
int xuiTestRecorderGetSurfaceLoadCount(xui_test_recorder_t* pState);
int xuiTestRecorderGetSvgSurfaceLoadCount(xui_test_recorder_t* pState);
int xuiTestRecorderGetSurfaceDestroyCount(xui_test_recorder_t* pState);
int xuiTestTextBytes(const xui_text_item_t* item);
void xuiTestRecorderResetTextCounters(xui_test_recorder_t* pState);
void xuiTestRecorderEnableRetainedText(xui_test_recorder_t* pState);
int xuiTestRecorderGetTextMeasureCount(xui_test_recorder_t* pState);
int xuiTestRecorderGetTextShapeCount(xui_test_recorder_t* pState);
size_t xuiTestRecorderGetTextShapeBytes(xui_test_recorder_t* pState);
int xuiTestRecorderGetTextShapeRangeDrawCount(xui_test_recorder_t* pState);

#endif /* XUI_TEST_RECORDER_H */
