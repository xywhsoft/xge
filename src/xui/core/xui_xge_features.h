#ifndef XUI_XGE_FEATURES_H
#define XUI_XGE_FEATURES_H

#include "xui.h"
#include "xge.h"

/* One lazy pass per final composition, independent of control cache passes. */
typedef struct xui_composition_t {
	xui_proxy pProxy;
	xui_surface pTarget;
	xge_pass_t tPass;
} xui_composition_t;

/* May nest in a host pass. Only the caller that started the cache owns its end. */
int xuiInternalBeginCacheDraw(xui_proxy owner, xui_draw_context* draw, xui_surface target);
int xuiInternalComposeSurface(xui_composition_t* pComposition, xui_surface pSource,
	xui_rect_t tSrc, xui_rect_t tDst);
int xuiInternalComposeEnd(xui_composition_t* pComposition);

int xuiInternalXgeDrawBuiltinIcon(xui_proxy pProxy, xui_draw_context pDraw,
	const char* sName, xui_rect_t tRect, uint32_t iColor);

int xuiInternalCreateXgeContext(xui_proxy proxy,const xui_context_desc_t* desc,xui_context* output);
int xuiInternalXgeZstdDecompress(xui_proxy proxy,void* output,int capacity,
    const void* input,int size,int* outputSize);

#endif
