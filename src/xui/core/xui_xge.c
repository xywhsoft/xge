#include "xui_config.h"
#if XGE_ENABLE_XUI
#include "xui_internal.h"
#include "xui_box.h"
#include "xui_resource_group.h"
#include "xui_xge_features.h"
#include "xui_native_accessibility_internal.h"
#include "xge.h"
#include "xge_ime_owner_internal.h"
#include "xge_data_lifetime_internal.h"
#include "xge_transfer_internal_api.h"
#include "xge_graphics_internal.h"
#include "xui_text_item_internal.h"
#if defined(_WIN32) && XUI_ENABLE_MENUBAR
#include "xui_menubar_win32_internal.h"
#endif
#if XUI_ENABLE_DOCUMENT_EDITOR
#include "xui_document_ui.h"
#endif
#if defined(__linux__) && XUI_ENABLE_DOCUMENT
#include "xui_document_internal.h"
#endif

#if defined(_WIN32) || defined(_WIN64)
	#ifndef WIN32_LEAN_AND_MEAN
		#define WIN32_LEAN_AND_MEAN
	#endif
	#ifndef NOMINMAX
		#define NOMINMAX
	#endif
	#include <windows.h>
	#include <imm.h>
#endif

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define XUI_XGE_SURFACE_MAGIC	0x58554953u
#define XUI_XGE_FONT_MAGIC	0x58554946u
#define XUI_XGE_DRAW_MAGIC	0x58554944u
#define XUI_XGE_PI		3.14159265358979323846f
#define XUI_XGE_PI_HALF		1.57079632679489661923f
#define XUI_XGE_PI_TWO		6.28318530717958647692f
#define XUI_XGE_MESH_STACK_VERTICES	160
#define XUI_XGE_PAINT_SPAN_STACK_CAPACITY	128

#define XUI_XGE_KEY_LEFT_SHIFT	340
#define XUI_XGE_KEY_LEFT_CONTROL	341
#define XUI_XGE_KEY_LEFT_ALT	342
#define XUI_XGE_KEY_LEFT_SUPER	343
#define XUI_XGE_KEY_RIGHT_SHIFT	344
#define XUI_XGE_KEY_RIGHT_CONTROL	345
#define XUI_XGE_KEY_RIGHT_ALT	346
#define XUI_XGE_KEY_RIGHT_SUPER	347

typedef struct xui_xge_input_transform_t {
	xui_context pContext;
	xui_rect_t tWindowRect;
	xui_size_t tViewport;
	int bValid;
} xui_xge_input_transform_t;

static xui_xge_input_transform_t g_xuiXgeInputTransform;
static xui_context g_xuiXgeDragContext;
static xui_data_object g_xuiXgeDragData;
static uint64_t g_xuiXgeDragRevision;
static uint32_t __xuiXgeMapModifiers(uint32_t iModifiers);

static int __xuiXgeResult(int iRet)
{
	switch ( iRet ) {
	case XGE_OK: return XUI_OK;
	case XGE_STATUS_DEFERRED: return XUI_STATUS_DEFERRED;
	case XGE_ERROR_BUSY: return XUI_ERROR_BUSY;
	case XGE_ERROR_INVALID_STATE: return XUI_ERROR_INVALID_STATE;
	case XGE_ERROR_CALLBACK_FAILED: return XUI_ERROR_CALLBACK_FAILED;
	case XGE_ERROR_INVALID_ARGUMENT: return XUI_ERROR_INVALID_ARGUMENT;
	case XGE_ERROR_OUT_OF_MEMORY: return XUI_ERROR_OUT_OF_MEMORY;
	case XGE_ERROR_BUFFER_TOO_SMALL: return XUI_ERROR_BUFFER_TOO_SMALL;
	case XGE_ERROR_NOT_FOUND: return XUI_ERROR_NOT_FOUND;
	case XGE_ERROR_UNSUPPORTED: return XUI_ERROR_UNSUPPORTED;
	default: return XUI_ERROR;
	}
}

static int __xuiXgeDragRead(const char* sFormat, void* pOutput,
	size_t iCapacity, size_t* pOutputSize, void* pUser)
{
	return __xuiXgeResult(xgeDataObjectGet((xge_data_object)pUser,
		sFormat, pOutput, iCapacity, pOutputSize));
}

static void __xuiXgeDragRelease(void* pUser)
{
	xgeDataObjectRelease((xge_data_object)pUser);
}

static xge_data_object __xuiXgeDragSource(const void* reference)
{const xge_data_lifetime_t* root=reference;return (xge_data_object)((char*)reference-root->pType->iBodyBytes);}
static bool __xuiXgeDragSourceHold(const void* reference)
{xge_data_object shared=NULL;return xgeDataObjectShareOwned(__xuiXgeDragSource(reference),&shared)==XGE_OK;}
static bool __xuiXgeDragSourceDrop(const void* reference)
{bool consumed=false;int status=xgeDataObjectReleaseOwnerChecked(__xuiXgeDragSource(reference),&consumed);return consumed && status==XGE_OK;}
static int __xuiXgeDragReadOwned(const xstrview* format,xui_data_output_t* output,void* source)
{
    size_t required=0;int status=xgeDataObjectGet(source,format->Data,output->_pDestination,output->iCapacity,&required);
    output->iRequired=required;
    /* Native Owned Get reserves this code for its checked capacity result;
     * user callback nonzero status was already normalized CALLBACK_FAILED. */
    if(status==XGE_ERROR_BUFFER_TOO_SMALL && output->_pDestination && required>output->iCapacity)return XUI_OK;
    return __xuiXgeResult(status);
}
static int __xuiXgeDragDataWrap(xge_data_object pSource,
	xui_data_object* ppData)
{
	xui_data_object pData;
	const char* sFormat;
	int iCount;
	int i;
	int iRet;

	if ( pSource == NULL || ppData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppData = NULL;
	bool owned=xgeDataObjectIsOwned(pSource);
	iRet=owned ? xuiDataObjectCreateOwned(&pData):xuiDataObjectCreate(&pData);
	if ( iRet != XUI_OK ) return iRet;
	iCount = xgeDataObjectFormatCount(pSource);
	iRet = XUI_OK;
	for ( i = 0; i < iCount; i++ ) {
		sFormat = xgeDataObjectFormatAt(pSource, i);
		if ( sFormat == NULL ) continue;
        if(owned){
            xui_callback_owner_t owner={xgeDataObjectOwnership(pSource),__xuiXgeDragSourceHold,__xuiXgeDragSourceDrop};
            iRet=xuiDataObjectSetProviderOwned(pData,sFormat,__xuiXgeDragReadOwned,pSource,&owner);
        }else{
            if(xgeDataObjectAddRef(pSource)!=XGE_OK){iRet=XUI_ERROR_INVALID_ARGUMENT;break;}
            iRet=xuiDataObjectSetProvider(pData,sFormat,__xuiXgeDragRead,__xuiXgeDragRelease,pSource);
            if(iRet!=XUI_OK)xgeDataObjectRelease(pSource);
        }
        if(iRet!=XUI_OK)break;
	}
	if ( iRet != XUI_OK ) {
		xuiDataObjectRelease(pData);
		return iRet;
	}
	*ppData = pData;
	return XUI_OK;
}

static int __xuiXgeDragDataClear(xui_context context,int status)
{
    xui_data_object previous=g_xuiXgeDragData;g_xuiXgeDragData=NULL;
    if(!previous)return status;
    if(g_xuiXgeDragRevision!=UINT64_MAX)++g_xuiXgeDragRevision;
    xerror* first=xrtTakeError();if(status==XUI_OK && first)status=XUI_ERROR_CALLBACK_FAILED;
    int dropped=XUI_OK;bool consumed=true;
    if(xuiDataObjectIsOwned(previous))dropped=xuiDataObjectReleaseOwnerChecked(previous,&consumed);
    else xuiDataObjectRelease(previous);
    xuiInternalContextCleanupOutcome(context,dropped,&status,&first);xrtSetErrorTake(first);
    /* Only caller-managed raw C misuse can violate creator/owner preflight.
     * Keep that actual owner visible instead of silently losing its carrier. */
    if(!consumed && !g_xuiXgeDragData)g_xuiXgeDragData=previous;
    return status;
}
static int __xuiXgeDragEvent(const xge_drag_event_t* event,uint32_t* effect,void* user)
{
    xui_context context=user;xui_xge_input_transform_t* transform=&g_xuiXgeInputTransform;
    if(!effect || !event)return XGE_ERROR_INVALID_ARGUMENT;
    *effect=XGE_DRAG_EFFECT_NONE;
    uint64_t uiThread=xgeInternalTransferThreadId();
    if(uiThread && uiThread!=xrtThreadCurrentId())return XGE_ERROR_BUSY;
    /* Default OS dispatch is creator-thread only. This non-owning native
     * back-link is removed by Detach before physical Context destruction. */
    if(!context || transform->pContext!=context || !transform->bValid ||
       context->bCloseRequested || context->bDestroyPending || context->bDestroying)return XGE_OK;
    xui_call_scope_t scope={0};int status=xuiCallScopeBegin(context,&scope);if(status!=XUI_OK)return status;
    int x=xuiInternalPixelFloor((event->fX-(float)transform->tWindowRect.fX)*(float)transform->tViewport.iW/(float)transform->tWindowRect.fW);
    int y=xuiInternalPixelFloor((event->fY-(float)transform->tWindowRect.fY)*(float)transform->tViewport.iH/(float)transform->tWindowRect.fH);
    int type=0;uint32_t negotiated=0;
    bool entering=event->iType==XGE_DRAG_EVENT_ENTER ||
        (event->iType==XGE_DRAG_EVENT_OVER && (!context->bTransferActive || !context->bTransferExternal));
    if(entering){
        status=__xuiXgeDragDataClear(context,XUI_OK);
        if(status!=XUI_OK)goto finish;
        if(g_xuiXgeDragContext!=context)goto finish;
        if(g_xuiXgeDragRevision==UINT64_MAX){status=XUI_ERROR_INVALID_STATE;goto finish;}
        xui_data_object incoming=NULL;status=__xuiXgeDragDataWrap(event->pData,&incoming);
        if(status!=XUI_OK)goto finish;
        g_xuiXgeDragData=incoming;++g_xuiXgeDragRevision;type=XUI_DRAG_EXTERNAL_ENTER;
    }else if(event->iType==XGE_DRAG_EVENT_OVER)type=XUI_DRAG_EXTERNAL_OVER;
    else if(event->iType==XGE_DRAG_EVENT_LEAVE)type=XUI_DRAG_EXTERNAL_LEAVE;
    else if(event->iType==XGE_DRAG_EVENT_DROP)type=XUI_DRAG_EXTERNAL_DROP;
    else if(event->iType==XGE_DRAG_EVENT_CANCEL)type=XUI_DRAG_EXTERNAL_CANCEL;
    else goto finish;
    if((type==XUI_DRAG_EXTERNAL_LEAVE || type==XUI_DRAG_EXTERNAL_DROP || type==XUI_DRAG_EXTERNAL_CANCEL) &&
       (!context->bTransferActive || !context->bTransferExternal)){
        status=__xuiXgeDragDataClear(context,XUI_OK);goto finish;
    }
    uint64_t revision=g_xuiXgeDragRevision;
    status=xuiDragExternalEvent(context,type,x,y,__xuiXgeMapModifiers(event->iModifiers),
        type==XUI_DRAG_EXTERNAL_ENTER ? g_xuiXgeDragData:NULL,event->iAllowedEffects,event->iSuggestedEffect,&negotiated);
    if((type==XUI_DRAG_EXTERNAL_LEAVE || type==XUI_DRAG_EXTERNAL_DROP || type==XUI_DRAG_EXTERNAL_CANCEL) &&
       g_xuiXgeDragContext==context && g_xuiXgeDragRevision==revision)status=__xuiXgeDragDataClear(context,status);
finish:
    {xerror* first=xrtTakeError();status=xuiInternalCallScopeEndOutcome(&scope,status,&first);xrtSetErrorTake(first);}
    if(status==XUI_OK)*effect=negotiated;
    return status>0 ? XGE_ERROR_CALLBACK_FAILED:status;
}

static double __xuiXgeClockSeconds(xui_resource_group pGroup)
{
	(void)pGroup;
	return xgeTimer();
}

static void __xuiXgeRequestFrame(xui_resource_group pGroup, float fDelaySeconds)
{
	(void)pGroup;
	xgeRenderRequestAfter(fDelaySeconds);
}

struct xui_surface_t {
	xui_owned_resource_t tOwned;
	uint32_t iMagic;
	int iKind;
	int iFormat;
	uint32_t iFlags;
	uint32_t iGeneration;
	/* Loaded images always use source pixels. Only targets have a logical size. */
	union {
		xge_texture_t tTexture;
		struct {
			xge_render_target_t tTarget;
			int iLogicalWidth, iLogicalHeight;
			float fScale;
		};
	};
};

/* A retained glyph run borrows stable font addresses. Keep a previous
 * density alive until its last run and the logical font have both let go. */
typedef struct xui_scaled_font_t {
	size_t refs;
	float scale;
	xge_font_t font, fallback;
} xui_scaled_font_t;

static void __xuiScaledFontRelease(xui_scaled_font_t* scaled)
{
	if ( !scaled || --scaled->refs ) return;
	xgeFontFree(&scaled->font);
	if ( scaled->fallback.iRefCount ) xgeFontFree(&scaled->fallback);
	xrtFree(scaled);
}

struct xui_font_t {
	xui_owned_resource_t tOwned;
	uint32_t iMagic;
	uint32_t iFlags;
	xge_font_t tFont;
	xge_font_t tFallbackFont;
	int bHasFallback;
	xui_scaled_font_t* pScaled;
};
_Static_assert(offsetof(struct xui_font_t,iMagic)==sizeof(xui_owned_resource_t),"owned font payload offset");
_Static_assert(offsetof(struct xui_surface_t,iMagic)==sizeof(xui_owned_resource_t),"owned surface payload offset");

static int __xuiXgeFontPayloadFinalize(xui_resource_group group,void* payload)
{
	(void)group;xui_font font=(xui_font)((xui_owned_resource_t*)payload-1);
	__xuiScaledFontRelease(font->pScaled);
	xgeFontFree(&font->tFont);
	if(font->bHasFallback)xgeFontFree(&font->tFallbackFont);
	font->bHasFallback=0;font->iMagic=0;return XUI_OK;
}
static int __xuiXgeSurfacePayloadFinalize(xui_resource_group group,void* payload)
{
	(void)group;xui_surface surface=(xui_surface)((xui_owned_resource_t*)payload-1);
	if(surface->iFlags & XUI_SURFACE_USAGE_TARGET)xgeRenderTargetFree(&surface->tTarget);
	else xgeTextureFree(&surface->tTexture);
	surface->iMagic=0;return XUI_OK;
}
static xui_font __xuiXgeFontAlloc(xui_resource_group group,int* status)
{
	xui_font font=NULL;
	void* payload=NULL;
	*status=xuiFontCreateOwned(group,sizeof(*font)-sizeof(font->tOwned),__xuiXgeFontPayloadFinalize,&font,&payload);
	return font;
}
/* Failure rollback preserves the original diagnostic. */
static void __xuiXgeFontDiscard(xui_font font)
{
	xerror* primary=xrtTakeError();
	(void)xuiFontReleaseChecked(font);
	xrtClearError();xrtSetErrorTake(primary);
}
static void __xuiXgeSurfaceDiscard(xui_surface surface)
{
	xerror* primary=xrtTakeError();
	(void)xuiSurfaceReleaseChecked(surface);
	xrtClearError();xrtSetErrorTake(primary);
}

struct xui_draw_context_t {
	xui_owned_draw_t tOwned;
	uint32_t iMagic;
	xge_pass_t tPass;
	float fScale;
	int bDirty;
};
static int __xuiXgeDrawPayloadFinalize(xui_resource_group,void*);

static uint32_t __xuiXgeImageFlags(uint32_t iFlags)
{
	(void)iFlags;
	return XGE_IMAGE_PREMULTIPLIED;
}

static uint32_t __xuiXgeDrawFlags(uint32_t iFlags)
{
	uint32_t iDrawFlags;

	iDrawFlags = 0;
	if ( (iFlags & XUI_SURFACE_DRAW_FLIP_X) != 0 ) {
		iDrawFlags |= XGE_DRAW_FLIP_X;
	}
	if ( (iFlags & XUI_SURFACE_DRAW_FLIP_Y) != 0 ) {
		iDrawFlags |= XGE_DRAW_FLIP_Y;
	}
	if ( (iFlags & XUI_SURFACE_DRAW_SCREEN_SPACE) != 0 ) {
		iDrawFlags |= XGE_DRAW_SCREEN_SPACE;
	}
	return iDrawFlags;
}

static uint32_t __xuiXgeSurfaceFlags(uint32_t iFlags)
{
	iFlags &= ~XUI_SURFACE_ALPHA_STRAIGHT;
	iFlags |= XUI_SURFACE_ALPHA_PREMULTIPLIED;
	return iFlags;
}

static xge_sampler_t __xuiXgeSampler(const xui_surface_sampler_t* pSampler)
{
	xge_sampler_t tSampler;

	tSampler = xgeSamplerDefault();
	if ( pSampler == NULL ) {
		return tSampler;
	}
	if ( pSampler->iMinFilter == XUI_SURFACE_FILTER_NEAREST ) {
		tSampler.iMinFilter = XGE_FILTER_NEAREST;
	} else if ( pSampler->iMinFilter == XUI_SURFACE_FILTER_LINEAR ) {
		tSampler.iMinFilter = XGE_FILTER_LINEAR;
	}
	if ( pSampler->iMagFilter == XUI_SURFACE_FILTER_NEAREST ) {
		tSampler.iMagFilter = XGE_FILTER_NEAREST;
	} else if ( pSampler->iMagFilter == XUI_SURFACE_FILTER_LINEAR ) {
		tSampler.iMagFilter = XGE_FILTER_LINEAR;
	}
	if ( pSampler->iWrapS == XUI_SURFACE_WRAP_REPEAT ) {
		tSampler.iWrapS = XGE_WRAP_REPEAT;
	} else if ( pSampler->iWrapS == XUI_SURFACE_WRAP_CLAMP ) {
		tSampler.iWrapS = XGE_WRAP_CLAMP;
	}
	if ( pSampler->iWrapT == XUI_SURFACE_WRAP_REPEAT ) {
		tSampler.iWrapT = XGE_WRAP_REPEAT;
	} else if ( pSampler->iWrapT == XUI_SURFACE_WRAP_CLAMP ) {
		tSampler.iWrapT = XGE_WRAP_CLAMP;
	}
	return tSampler;
}

static xui_surface_sampler_t __xuiXgeSurfaceSampler(xge_sampler_t tSampler)
{
	xui_surface_sampler_t tRet;

	tRet.iMinFilter = (tSampler.iMinFilter == XGE_FILTER_NEAREST) ? XUI_SURFACE_FILTER_NEAREST : XUI_SURFACE_FILTER_LINEAR;
	tRet.iMagFilter = (tSampler.iMagFilter == XGE_FILTER_NEAREST) ? XUI_SURFACE_FILTER_NEAREST : XUI_SURFACE_FILTER_LINEAR;
	tRet.iWrapS = (tSampler.iWrapS == XGE_WRAP_REPEAT) ? XUI_SURFACE_WRAP_REPEAT : XUI_SURFACE_WRAP_CLAMP;
	tRet.iWrapT = (tSampler.iWrapT == XGE_WRAP_REPEAT) ? XUI_SURFACE_WRAP_REPEAT : XUI_SURFACE_WRAP_CLAMP;
	return tRet;
}

static int __xuiXgeAsciiEqualNoCase(const char* sA, const char* sB)
{
	char cA;
	char cB;

	if ( (sA == NULL) || (sB == NULL) ) {
		return 0;
	}
	while ( (*sA != 0) && (*sB != 0) ) {
		cA = *sA++;
		cB = *sB++;
		if ( (cA >= 'A') && (cA <= 'Z') ) {
			cA = (char)(cA + ('a' - 'A'));
		}
		if ( (cB >= 'A') && (cB <= 'Z') ) {
			cB = (char)(cB + ('a' - 'A'));
		}
		if ( cA != cB ) {
			return 0;
		}
	}
	return (*sA == 0) && (*sB == 0);
}

static int __xuiXgeFontUseXrf(const char* sPath, uint32_t iFlags)
{
	const char* sExt;

	if ( (iFlags & XUI_FONT_FORMAT_XRF) != 0 ) {
		return 1;
	}
	if ( (iFlags & XUI_FONT_FORMAT_TTF) != 0 ) {
		return 0;
	}
	if ( sPath == NULL ) {
		return 0;
	}
	sExt = strrchr(sPath, '.');
	return __xuiXgeAsciiEqualNoCase(sExt, ".xrf");
}

static uint32_t __xuiXgeTextFlags(uint32_t iFlags)
{
	uint32_t iTextFlags;

	iTextFlags = XGE_TEXT_SCREEN_SPACE;
	if ( (iFlags & XUI_TEXT_ALIGN_RIGHT) == XUI_TEXT_ALIGN_RIGHT ) {
		iTextFlags |= XGE_TEXT_ALIGN_RIGHT;
	} else if ( (iFlags & XUI_TEXT_ALIGN_CENTER) == XUI_TEXT_ALIGN_CENTER ) {
		iTextFlags |= XGE_TEXT_ALIGN_CENTER;
	}
	if ( (iFlags & XUI_TEXT_ALIGN_BOTTOM) == XUI_TEXT_ALIGN_BOTTOM ) {
		iTextFlags |= XGE_TEXT_ALIGN_BOTTOM;
	} else if ( (iFlags & XUI_TEXT_ALIGN_MIDDLE) == XUI_TEXT_ALIGN_MIDDLE ) {
		iTextFlags |= XGE_TEXT_ALIGN_MIDDLE;
	}
	if ( (iFlags & XUI_TEXT_CLIP) != 0 ) {
		iTextFlags |= XGE_TEXT_CLIP;
	}
	if ( (iFlags & XUI_TEXT_UNDERLINE) != 0 ) {
		iTextFlags |= XGE_TEXT_UNDERLINE;
	}
	return iTextFlags;
}

static int __xuiXgeFontValid(xui_font pFont)
{
	if(!xuiInternalResourceReady(pFont,XUI_OWNED_FONT))return 0;
	return (pFont != NULL) &&
	       (pFont->iMagic == XUI_XGE_FONT_MAGIC) &&
	       (pFont->tFont.iRefCount > 0);
}

static int __xuiXgeSurfaceValid(xui_surface pSurface)
{
	xge_texture pTexture;
	if(!xuiInternalResourceReady(pSurface,XUI_OWNED_SURFACE))return 0;

	if ( (pSurface == NULL) ||
	     (pSurface->iMagic != XUI_XGE_SURFACE_MAGIC) ||
	     (pSurface->iKind != XUI_SURFACE_KIND_TEXTURE) ||
	     (pSurface->iFormat != XUI_SURFACE_FORMAT_RGBA8) ) {
		return 0;
	}
	if ( (pSurface->iFlags & XUI_SURFACE_USAGE_TARGET) != 0 ) {
		pTexture = xgeRenderTargetTexture(&pSurface->tTarget);
		return (pTexture != NULL) && (pTexture->iRefCount > 0);
	}
	return (pSurface != NULL) &&
	       (pSurface->iMagic == XUI_XGE_SURFACE_MAGIC) &&
	       (pSurface->iKind == XUI_SURFACE_KIND_TEXTURE) &&
	       (pSurface->iFormat == XUI_SURFACE_FORMAT_RGBA8) &&
	       (pSurface->tTexture.iRefCount > 0);
}

static int __xuiXgeSurfaceTargetValid(xui_surface pSurface)
{
	return __xuiXgeSurfaceValid(pSurface) &&
	       ((pSurface->iFlags & XUI_SURFACE_USAGE_TARGET) != 0) &&
	       ((pSurface->tTarget.iFlags & XGE_RENDER_TARGET_TEXTURE) != 0);
}

static xge_texture __xuiXgeSurfaceTexture(xui_surface pSurface)
{
	if ( !__xuiXgeSurfaceValid(pSurface) ) {
		return NULL;
	}
	if ( (pSurface->iFlags & XUI_SURFACE_USAGE_TARGET) != 0 ) {
		return xgeRenderTargetTexture(&pSurface->tTarget);
	}
	return &pSurface->tTexture;
}

static int __xuiXgeSurfaceSize(xui_surface pSurface, int* pWidth, int* pHeight)
{
	xge_texture pTexture;

	pTexture = __xuiXgeSurfaceTexture(pSurface);
	if ( pTexture == NULL ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	if ( pWidth != NULL ) {
		*pWidth = pTexture->iWidth;
	}
	if ( pHeight != NULL ) {
		*pHeight = pTexture->iHeight;
	}
	return XGE_OK;
}

static void __xuiXgePremultiplyRGBA(unsigned char* pDst, const unsigned char* pSrc, size_t iCount)
{
	unsigned int iA;
	size_t i;

	for ( i = 0; i < iCount; i++ ) {
		iA = (unsigned int)pSrc[(i * 4) + 3];
		pDst[(i * 4) + 0] = (unsigned char)(((unsigned int)pSrc[(i * 4) + 0] * iA + 127u) / 255u);
		pDst[(i * 4) + 1] = (unsigned char)(((unsigned int)pSrc[(i * 4) + 1] * iA + 127u) / 255u);
		pDst[(i * 4) + 2] = (unsigned char)(((unsigned int)pSrc[(i * 4) + 2] * iA + 127u) / 255u);
		pDst[(i * 4) + 3] = pSrc[(i * 4) + 3];
	}
}

static int __xuiXgeSurfacePackRGBA(const void* pPixels, int iWidth, int iHeight, int iStride, uint32_t iFlags, void** ppPacked, const void** ppOutPixels)
{
	unsigned char* pPacked;
	const unsigned char* pSrc;
	int iRowBytes;
	int bPremultiply;
	int i;

	if ( (ppPacked == NULL) || (ppOutPixels == NULL) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	*ppPacked = NULL;
	*ppOutPixels = NULL;
	if ( (iWidth <= 0) || (iHeight <= 0) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	/* The texture's packed CPU storage uses an int byte count. Validate
	 * before multiplication, input reads, allocation, or the borrowed fast path. */
	if ( iWidth > INT32_MAX / 4 || iHeight > INT32_MAX / (iWidth * 4) ) {
		return XGE_ERROR_OUT_OF_MEMORY;
	}
	if ( pPixels == NULL ) {
		return XGE_OK;
	}
	iRowBytes = iWidth * 4;
	if ( iStride <= 0 ) {
		iStride = iRowBytes;
	}
	if ( iStride < iRowBytes ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	if ( (size_t)(iHeight - 1) > (SIZE_MAX - (size_t)iRowBytes) / (size_t)iStride ) {
		return XGE_ERROR_OUT_OF_MEMORY;
	}
	bPremultiply = ((iFlags & XUI_SURFACE_ALPHA_STRAIGHT) != 0);
	if ( (iStride == iRowBytes) && !bPremultiply ) {
		*ppOutPixels = pPixels;
		return XGE_OK;
	}
	pPacked = (unsigned char*)xrtMalloc((size_t)iRowBytes * (size_t)iHeight);
	if ( pPacked == NULL ) {
		return XGE_ERROR_OUT_OF_MEMORY;
	}
	pSrc = (const unsigned char*)pPixels;
	for ( i = 0; i < iHeight; i++ ) {
		memcpy(pPacked + ((size_t)i * (size_t)iRowBytes), pSrc + ((size_t)i * (size_t)iStride), (size_t)iRowBytes);
	}
	if ( bPremultiply ) {
		__xuiXgePremultiplyRGBA(pPacked, pPacked, (size_t)iWidth * (size_t)iHeight);
	}
	*ppPacked = pPacked;
	*ppOutPixels = pPacked;
	return XGE_OK;
}

static xui_surface __xuiXgeSurfaceAlloc(xui_resource_group pGroup,uint32_t iFlags,int* status)
{
	xui_surface pSurface;

	void* payload=NULL;
	pSurface=NULL;
	*status=xuiSurfaceCreateOwned(pGroup,sizeof(*pSurface)-sizeof(pSurface->tOwned),__xuiXgeSurfacePayloadFinalize,&pSurface,&payload);
	if ( pSurface == NULL ) {
		return NULL;
	}
	pSurface->iMagic = XUI_XGE_SURFACE_MAGIC;
	pSurface->iKind = XUI_SURFACE_KIND_TEXTURE;
	pSurface->iFormat = XUI_SURFACE_FORMAT_RGBA8;
	pSurface->iFlags = __xuiXgeSurfaceFlags(iFlags);
	pSurface->iGeneration = 1u;
	return pSurface;
}

static void __xuiXgeSurfaceBump(xui_surface pSurface)
{
	if ( !__xuiXgeSurfaceValid(pSurface) ) {
		return;
	}
	pSurface->iGeneration++;
	if ( pSurface->iGeneration == 0 ) {
		pSurface->iGeneration = 1u;
	}
}

static void __xuiXgeSurfaceVertexCopy(xge_vertex_t* pDst, const xui_surface_vertex_t* pSrc)
{
	int i;

	for ( i = 0; i < 4; i++ ) {
		pDst[i].fX = pSrc[i].fX;
		pDst[i].fY = pSrc[i].fY;
		pDst[i].fZ = pSrc[i].fZ;
		pDst[i].fW = pSrc[i].fW;
		pDst[i].fU = pSrc[i].fU;
		pDst[i].fV = pSrc[i].fV;
		pDst[i].iColor = pSrc[i].iColor;
	}
}

static uint32_t __xuiXgeSurfaceDrawFlags(xui_surface pSurface, uint32_t iFlags)
{
	uint32_t iDrawFlags;

	iDrawFlags = __xuiXgeDrawFlags(iFlags);
	(void)pSurface;
	return iDrawFlags;
}

#include "xui_xge_scale.inl"

static xge_rect_t __xuiXgeSurfaceSourceRect(xui_surface pSurface, xui_rect_t tSrc)
{
	xge_rect_t tRet;
	int iWidth;
	int iHeight;

	if ( (pSurface->iFlags & XUI_SURFACE_USAGE_TARGET) && pSurface->fScale != 1.0f ) {
		if ( !tSrc.fW ) tSrc.fW = pSurface->iLogicalWidth;
		if ( !tSrc.fH ) tSrc.fH = pSurface->iLogicalHeight;
		tSrc = __xuiScaleRect(tSrc, pSurface->fScale);
		return (xge_rect_t){tSrc.fX, tSrc.fY, tSrc.fW, tSrc.fH};
	}
	tRet.fX = tSrc.fX;
	tRet.fY = tSrc.fY;
	tRet.fW = tSrc.fW;
	tRet.fH = tSrc.fH;
	if ( __xuiXgeSurfaceSize(pSurface, &iWidth, &iHeight) != XGE_OK ) {
		return tRet;
	}
	if ( tRet.fW == 0.0f ) {
		tRet.fW = (float)iWidth;
	}
	if ( tRet.fH == 0.0f ) {
		tRet.fH = (float)iHeight;
	}

	return tRet;
}

static void __xuiXgeSurfaceVertexMapUV(xui_surface pSurface, xge_vertex_t* pVertices, uint32_t iFlags)
{
	int bFlipX;
	int bFlipY;
	int i;

	if ( pVertices == NULL ) {
		return;
	}
	bFlipX = ((iFlags & XUI_SURFACE_DRAW_FLIP_X) != 0);
	bFlipY = ((iFlags & XUI_SURFACE_DRAW_FLIP_Y) != 0);
	(void)pSurface;
	if ( !bFlipX && !bFlipY ) {
		return;
	}
	for ( i = 0; i < 4; i++ ) {
		if ( bFlipX ) {
			pVertices[i].fU = 1.0f - pVertices[i].fU;
		}
		if ( bFlipY ) {
			pVertices[i].fV = 1.0f - pVertices[i].fV;
		}
	}
}

static xge_vec2_t __xuiXgeVec2(xui_vec2_t tPoint, float scale)
{
	xge_vec2_t tRet;

	tRet.fX = tPoint.fX * scale;
	tRet.fY = tPoint.fY * scale;
	return tRet;
}

static xge_rect_t __xuiXgeRect(xui_rect_t tRect)
{
	xge_rect_t tRet;

	tRet.fX = tRect.fX;
	tRet.fY = tRect.fY;
	tRet.fW = tRect.fW;
	tRet.fH = tRect.fH;
	return tRet;
}

static xge_rect_i_t __xuiXgePixelRect(xui_rect_t tRect)
{
	return (xge_rect_i_t){tRect.fX, tRect.fY, tRect.fW, tRect.fH};
}

static int __xuiXgeTargetBegin(xui_resource_group pGroup, xui_surface pTarget, xge_pass_t* pPass)
{
	if ( (pGroup == NULL) || (pPass == NULL) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	(void)pGroup;
	if ( !__xuiXgeSurfaceTargetValid(pTarget) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	int prepare = __xuiScaledTargetPrepare(pTarget);
	if ( prepare != XUI_OK ) return prepare;
	xgePassInit(pPass, &pTarget->tTarget, 0, 0);
	return xgePassBegin(pPass);
}

static int __xuiXgeTargetEnd(xge_pass_t* pass,int primary)
{
    if(!pass)return XGE_ERROR_INVALID_ARGUMENT;
    /* PassEnd owns the single Flush under its ENDING reservation. Preserve
     * the original operation's first diagnostic, including a failed NULL. */
    xerror* first=primary!=XGE_OK ? xrtTakeError():NULL;
    int ended=xgePassEnd(pass);
    if(primary!=XGE_OK){xrtClearError();xrtSetErrorTake(first);return primary;}
    return ended;
}

static int __xuiXgeTargetEndDirty(xge_pass_t* pPass, xui_surface pTarget, int iRet)
{
	iRet = __xuiXgeTargetEnd(pPass, iRet);
	if ( iRet == XGE_OK ) {
		__xuiXgeSurfaceBump(pTarget);
	}
	return iRet;
}

static int __xuiXgeDrawValid(xui_draw_context pDraw)
{
	if(!xuiInternalResourceReady(pDraw,XUI_OWNED_DRAW))return false;
	return (pDraw->iMagic == XUI_XGE_DRAW_MAGIC) &&
	       xgePassIsCurrent(&pDraw->tPass) &&
	       __xuiXgeSurfaceTargetValid(pDraw->tOwned.pTarget);
}

static void __xuiXgeDrawMarkDirty(xui_draw_context pDraw)
{
	/* Every caller admitted this live Draw before entering the renderer. A
	 * second Current query cannot make a reentrant raw-C free safe, and would
	 * miss completed drawing when a managed End became pending in Flush. */
	pDraw->bDirty = 1;
}

static int __xuiXgeClearRectLocal(xui_rect_t tRect, uint32_t iColor)
{
	if ( tRect.fW <= 0.0f || tRect.fH <= 0.0f ) {
		return XGE_OK;
	}
	(void)xgeFlush();
	xgeClipSetPixels(__xuiXgePixelRect(tRect));
	xgeClear(iColor);
	xgeClipClear();
	return XGE_OK;
}

static xge_rect_t __xuiXgeIntersectClip(xge_rect_t tA, xge_rect_t tB)
{
	float fLeft;
	float fTop;
	float fRight;
	float fBottom;

	fLeft = (tA.fX > tB.fX) ? tA.fX : tB.fX;
	fTop = (tA.fY > tB.fY) ? tA.fY : tB.fY;
	fRight = ((tA.fX + tA.fW) < (tB.fX + tB.fW)) ? (tA.fX + tA.fW) : (tB.fX + tB.fW);
	fBottom = ((tA.fY + tA.fH) < (tB.fY + tB.fH)) ? (tA.fY + tA.fH) : (tB.fY + tB.fH);
	if ( (fRight <= fLeft) || (fBottom <= fTop) ) {
		return (xge_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	}
	return (xge_rect_t){fLeft, fTop, fRight - fLeft, fBottom - fTop};
}

static int __xuiXgeClipboardSetText(xui_resource_group pGroup, const char* sText)
{
	xge_clipboard_item_t tItem;
	if ( pGroup == NULL ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	(void)pGroup;
	if ( sText == NULL ) sText = "";
	tItem.sFormat = XGE_CLIPBOARD_FORMAT_TEXT_UTF8;
	tItem.pData = sText;
	tItem.iDataSize = strlen(sText);
	/* Cut must not delete text when the native clipboard rejects the copy. */
	return xgeClipboardSetItems(&tItem, 1);
}

static int __xuiXgeClipboardGetText(xui_resource_group pGroup, char* sText, int iCapacity)
{
	int iLength;
	int iCopy;

	if ( (pGroup == NULL) || (sText == NULL) || (iCapacity <= 0) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	(void)pGroup;
	iLength = xgeClipboardGetData(XGE_CLIPBOARD_FORMAT_TEXT_UTF8,
		sText, (size_t)iCapacity - 1u);
	if ( iLength < 0 ) { sText[0] = 0; return iLength; }
	iCopy = iLength;
	if ( iCopy >= iCapacity ) iCopy = iCapacity - 1;
	sText[iCopy] = 0;
	return iLength;
}

static int __xuiXgeClipboardPublish(xui_resource_group group,const xui_clipboard_item_t* items,int count,const xn_transfer_services_v1* services)
{
    if(!group || !items || count<=0 || count>64)return XUI_ERROR_INVALID_ARGUMENT;
    /* Distinct public C record types are copied as typed fields. This bounded
     * cold stack projection needs no per-copy heap adapter allocation. */
    xge_clipboard_item_t native[64];
    for(int i=0;i<count;++i){native[i].sFormat=items[i].sFormat;native[i].pData=items[i].pData;native[i].iDataSize=items[i].iDataSize;}
    int result=services ? xgeClipboardSetItemsWithTransfer(native,count,services):xgeClipboardSetItems(native,count);
    if(result==XGE_ERROR_BACKEND_FAILED)return XUI_ERROR_BACKEND_FAILED;
    return __xuiXgeResult(result);
}
static int __xuiXgeClipboardSetItems(xui_resource_group group,const xui_clipboard_item_t* items,int count)
{return __xuiXgeClipboardPublish(group,items,count,NULL);}
static int __xuiXgeClipboardSetItemsWithTransfer(xui_resource_group group,const xui_clipboard_item_t* items,int count,const xn_transfer_services_v1* services)
{return __xuiXgeClipboardPublish(group,items,count,services);}

static int __xuiXgeClipboardGetData(xui_resource_group pGroup, const char* sFormat,
	void* pData, size_t iCapacity)
{
	if ( pGroup == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	int result = xgeClipboardGetData(sFormat, pData, iCapacity);
	/* XGE's missing-format and short-buffer codes have different numeric
	 * meanings in XUI. Preserve positive byte counts and shared codes. */
	if ( result == XGE_ERROR_NOT_FOUND || result == XGE_ERROR_BUFFER_TOO_SMALL )
		return __xuiXgeResult(result);
	return result;
}

static int __xuiXgeImeSetEnabled(xui_resource_group pGroup, int bEnabled)
{
	if ( pGroup == NULL ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	(void)pGroup;
	return xgeImeSetEnabled(bEnabled);
}

static int __xuiXgeImeSetCandidateRect(xui_resource_group pGroup, xui_rect_t tRect)
{
	xge_rect_t tXgeRect;
	xui_xge_input_transform_t* pTransform;

	if ( pGroup == NULL ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	(void)pGroup;
	pTransform = &g_xuiXgeInputTransform;
	if ( pTransform->bValid && pTransform->tViewport.iW > 0 &&
	     pTransform->tViewport.iH > 0 ) {
		tXgeRect.fX = pTransform->tWindowRect.fX +
			(float)tRect.fX * (float)pTransform->tWindowRect.fW / (float)pTransform->tViewport.iW;
		tXgeRect.fY = pTransform->tWindowRect.fY +
			(float)tRect.fY * (float)pTransform->tWindowRect.fH / (float)pTransform->tViewport.iH;
		tXgeRect.fW = (float)tRect.fW * (float)pTransform->tWindowRect.fW / (float)pTransform->tViewport.iW;
		tXgeRect.fH = (float)tRect.fH * (float)pTransform->tWindowRect.fH / (float)pTransform->tViewport.iH;
	} else {
		tXgeRect.fX = tRect.fX;
		tXgeRect.fY = tRect.fY;
		tXgeRect.fW = tRect.fW;
		tXgeRect.fH = tRect.fH;
	}
	return xgeImeSetCandidateRect(tXgeRect);
}

int xuiInternalXgeSurfaceCreate(xui_resource_group pGroup, xui_surface* ppSurface, const xui_surface_desc_t* pDesc)
{
	xui_surface pSurface;
	int iRet;
	int iKind;
	int iFormat;

	if ( (pGroup == NULL) || (ppSurface == NULL) || (pDesc == NULL) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	(void)pGroup;
	*ppSurface = NULL;
	iKind = (pDesc->iKind != 0) ? pDesc->iKind : XUI_SURFACE_KIND_TEXTURE;
	iFormat = (pDesc->iFormat != 0) ? pDesc->iFormat : XUI_SURFACE_FORMAT_RGBA8;
	if ( (iKind != XUI_SURFACE_KIND_TEXTURE) || (iFormat != XUI_SURFACE_FORMAT_RGBA8) ||
	     (pDesc->iWidth <= 0) || (pDesc->iHeight <= 0) ||
	     ((pDesc->iFlags & XUI_SURFACE_COMPRESS_MASK) == XUI_SURFACE_COMPRESS_MASK) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	pSurface = __xuiXgeSurfaceAlloc(pGroup,pDesc->iFlags,&iRet);
	if ( pSurface == NULL ) {
		return iRet;
	}
	if ( (pSurface->iFlags & XUI_SURFACE_USAGE_TARGET) != 0 ) {
		iRet = __xuiScaledTargetCreate(pSurface, pDesc->iWidth, pDesc->iHeight);
	} else {
		iRet = xgeTextureCreateRGBAEx(&pSurface->tTexture, pDesc->iWidth, pDesc->iHeight, NULL, pDesc->iFlags & XUI_SURFACE_COMPRESS_MASK);
	}
	if ( iRet != XGE_OK ) {
		__xuiXgeSurfaceDiscard(pSurface);
		return iRet;
	}
	*ppSurface = pSurface;
	return XGE_OK;
}

int xuiInternalXgeSurfaceCreateRGBA(xui_resource_group pGroup, xui_surface* ppSurface, int iWidth, int iHeight, const void* pPixels, int iStride, uint32_t iFlags)
{
	xui_surface pSurface;
	void* pPacked;
	const void* pUploadPixels;
	int iRet;

	if ( (pGroup == NULL) || (ppSurface == NULL) || (iWidth <= 0) || (iHeight <= 0) ||
	     ((iFlags & XUI_SURFACE_COMPRESS_MASK) == XUI_SURFACE_COMPRESS_MASK) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	(void)pGroup;
	*ppSurface = NULL;
	iRet = __xuiXgeSurfacePackRGBA(pPixels, iWidth, iHeight, iStride, iFlags, &pPacked, &pUploadPixels);
	if ( iRet != XGE_OK ) {
		return iRet;
	}
	pSurface = __xuiXgeSurfaceAlloc(pGroup,iFlags,&iRet);
	if ( pSurface == NULL ) {
		if ( pPacked != NULL ) {
			xrtFree(pPacked);
		}
		return iRet;
	}
	if ( (pSurface->iFlags & XUI_SURFACE_USAGE_TARGET) != 0 ) {
		iRet = __xuiScaledTargetCreate(pSurface, iWidth, iHeight);
		if ( iRet == XGE_OK && pUploadPixels ) {
			iRet = __xuiScaledUpdate(pSurface, (xui_rect_i_t){0, 0, iWidth, iHeight}, pUploadPixels, iWidth * 4);
		}
	} else {
		iRet = xgeTextureCreateRGBAEx(&pSurface->tTexture, iWidth, iHeight, pUploadPixels, iFlags & XUI_SURFACE_COMPRESS_MASK);
	}
	if ( pPacked != NULL ) {
		xrtFree(pPacked);
	}
	if ( iRet != XGE_OK ) {
		__xuiXgeSurfaceDiscard(pSurface);
		return iRet;
	}
	*ppSurface = pSurface;
	return XGE_OK;
}

int xuiInternalXgeSurfaceLoadFile(xui_resource_group pGroup, xui_surface* ppSurface, const char* sPath, uint32_t iFlags)
{
	xui_surface pSurface;
	int iRet;

	if ( (pGroup == NULL) || (ppSurface == NULL) || (sPath == NULL) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	if ( (iFlags & XUI_SURFACE_USAGE_TARGET) != 0 ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	(void)pGroup;
	*ppSurface = NULL;
	pSurface = __xuiXgeSurfaceAlloc(pGroup,iFlags,&iRet);
	if ( pSurface == NULL ) {
		return iRet;
	}
	iRet = xgeTextureLoadEx(&pSurface->tTexture, sPath, __xuiXgeImageFlags(iFlags) | (iFlags & XUI_SURFACE_COMPRESS_MASK));
	if ( iRet != XGE_OK ) {
		__xuiXgeSurfaceDiscard(pSurface);
		return iRet;
	}
	*ppSurface = pSurface;
	return XGE_OK;
}

int xuiInternalXgeSurfaceLoadMemory(xui_resource_group pGroup, xui_surface* ppSurface, const void* pData, int iSize, uint32_t iFlags)
{
	xui_surface pSurface;
	int iRet;

	if ( (pGroup == NULL) || (ppSurface == NULL) || (pData == NULL) || (iSize <= 0) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	if ( (iFlags & XUI_SURFACE_USAGE_TARGET) != 0 ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	(void)pGroup;
	*ppSurface = NULL;
	pSurface = __xuiXgeSurfaceAlloc(pGroup,iFlags,&iRet);
	if ( pSurface == NULL ) {
		return iRet;
	}
	iRet = xgeTextureLoadMemoryEx(&pSurface->tTexture, pData, iSize, __xuiXgeImageFlags(iFlags) | (iFlags & XUI_SURFACE_COMPRESS_MASK));
	if ( iRet != XGE_OK ) {
		__xuiXgeSurfaceDiscard(pSurface);
		return iRet;
	}
	*ppSurface = pSurface;
	return XGE_OK;
}

#if XGE_ENABLE_SVG
static int __xuiXgeSurfaceLoadSvgFile(xui_resource_group pGroup, xui_surface* ppSurface, const char* sPath, int iWidth, int iHeight, uint32_t iFlags)
{
	xui_surface pSurface;
	int iRet;

	if ( (pGroup == NULL) || (ppSurface == NULL) || (sPath == NULL) ||
	     (iWidth <= 0) || (iHeight <= 0) ||
	     ((iFlags & XUI_SURFACE_USAGE_TARGET) != 0) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	(void)pGroup;
	*ppSurface = NULL;
	pSurface = __xuiXgeSurfaceAlloc(pGroup,iFlags,&iRet);
	if ( pSurface == NULL ) {
		return iRet;
	}
	iRet = xgeSvgTextureLoadEx(&pSurface->tTexture, sPath, iWidth, iHeight, iFlags & XUI_SURFACE_COMPRESS_MASK);
	if ( iRet != XGE_OK ) {
		__xuiXgeSurfaceDiscard(pSurface);
		return iRet;
	}
	*ppSurface = pSurface;
	return XGE_OK;
}

static int __xuiXgeSurfaceLoadSvgMemory(xui_resource_group pGroup, xui_surface* ppSurface, const void* pData, int iSize, int iWidth, int iHeight, uint32_t iFlags)
{
	xui_surface pSurface;
	int iRet;

	if ( (pGroup == NULL) || (ppSurface == NULL) || (pData == NULL) ||
	     (iSize <= 0) || (iWidth <= 0) || (iHeight <= 0) ||
	     ((iFlags & XUI_SURFACE_USAGE_TARGET) != 0) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	(void)pGroup;
	*ppSurface = NULL;
	pSurface = __xuiXgeSurfaceAlloc(pGroup,iFlags,&iRet);
	if ( pSurface == NULL ) {
		return iRet;
	}
	iRet = xgeSvgTextureLoadMemoryEx(&pSurface->tTexture, pData, iSize, iWidth, iHeight, iFlags & XUI_SURFACE_COMPRESS_MASK);
	if ( iRet != XGE_OK ) {
		__xuiXgeSurfaceDiscard(pSurface);
		return iRet;
	}
	*ppSurface = pSurface;
	return XGE_OK;
}


#endif
static int __xuiXgeSurfaceUpdateRGBA(xui_resource_group pGroup, xui_surface pSurface, xui_rect_i_t tRect, const void* pPixels, int iStride)
{
	xge_texture pTexture;
	int iRet;

	if ( pGroup == NULL ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	(void)pGroup;
	if ( !__xuiXgeSurfaceValid(pSurface) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	pTexture = __xuiXgeSurfaceTexture(pSurface);
	if ( pTexture == NULL ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	if ( pSurface->iFlags & XUI_SURFACE_USAGE_TARGET )
		iRet = __xuiScaledUpdate(pSurface, tRect, pPixels, iStride);
	else
		iRet = xgeTextureUpdateRGBA(pTexture, tRect.iX, tRect.iY, tRect.iW, tRect.iH, pPixels, iStride);
	if ( iRet == XGE_OK ) {
		__xuiXgeSurfaceBump(pSurface);
	}
	return iRet;
}

int xuiInternalXgeSurfaceReadRGBA(xui_resource_group pGroup, xui_surface pSurface, void* pPixels, int iStride)
{
	xge_texture pTexture;

	if ( pGroup == NULL ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	(void)pGroup;
	if ( !__xuiXgeSurfaceValid(pSurface) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	if ( (pSurface->iFlags & XUI_SURFACE_USAGE_TARGET) != 0 ) {
		return __xuiReadLogical(pSurface, pPixels, iStride);
	}
	pTexture = __xuiXgeSurfaceTexture(pSurface);
	if ( pTexture == NULL ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	return xgeTextureReadPixels(pTexture, pPixels, iStride);
}

int xuiInternalXgeSurfaceGetDesc(xui_surface pSurface, xui_surface_desc_t* pDesc)
{
	if ( (pDesc == NULL) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}

	if ( !__xuiXgeSurfaceValid(pSurface) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	memset(pDesc, 0, sizeof(*pDesc));
	pDesc->iKind = pSurface->iKind;
	pDesc->iFormat = pSurface->iFormat;
	if ( pSurface->iFlags & XUI_SURFACE_USAGE_TARGET ) {
		pDesc->iWidth = pSurface->iLogicalWidth;
		pDesc->iHeight = pSurface->iLogicalHeight;
	} else {
		(void)__xuiXgeSurfaceSize(pSurface, &pDesc->iWidth, &pDesc->iHeight);
	}
	pDesc->iFlags = pSurface->iFlags;
	return XGE_OK;
}

static int __xuiXgeSurfaceDraw(xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags)
{
	xge_draw_t tDraw;
	xge_texture pTexture;

	if ( !__xuiXgeSurfaceValid(pSurface) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	if ( tDst.fW <= 0.0f || tDst.fH <= 0.0f ) {
		return XGE_OK;
	}
	if ( XGE_COLOR_GET_A(iColor) == 0 ) {
		return XGE_OK;
	}
	pTexture = __xuiXgeSurfaceTexture(pSurface);
	if ( pTexture == NULL ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	memset(&tDraw, 0, sizeof(tDraw));
	tDraw.pTexture = pTexture;
	tDraw.tSrc = __xuiXgeSurfaceSourceRect(pSurface, tSrc);
	tDraw.tDst.fX = tDst.fX;
	tDraw.tDst.fY = tDst.fY;
	tDraw.tDst.fW = tDst.fW;
	tDraw.tDst.fH = tDst.fH;
	tDraw.iColor = iColor;
	tDraw.iFlags = __xuiXgeSurfaceDrawFlags(pSurface, iFlags);
	xgeDrawEx(&tDraw);
	return XGE_OK;
}

int xuiInternalXgeSurfaceClear(xui_resource_group pGroup, xui_surface pTarget, uint32_t iColor)
{
	xge_pass_t tPass;
	int iRet;

	if ( pGroup == NULL ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	(void)pGroup;
	if ( !__xuiXgeSurfaceTargetValid(pTarget) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	(void)xgeFlush();
	int prepare = __xuiScaledTargetPrepare(pTarget);
	if ( prepare != XUI_OK ) return prepare;
	xgePassInit(&tPass, &pTarget->tTarget, XGE_PASS_CLEAR_COLOR, iColor);
	iRet = xgePassBegin(&tPass);
	if ( iRet != XGE_OK ) {
		return iRet;
	}
	iRet = xgePassEnd(&tPass);
	if ( iRet == XGE_OK ) {
		__xuiXgeSurfaceBump(pTarget);
	}
	return iRet;
}

static int __xuiXgeSurfaceClearRect(xui_resource_group pGroup, xui_surface pTarget, xui_rect_t tRect, uint32_t iColor)
{
	xge_pass_t tPass;
	int iRet;

	iRet = __xuiXgeTargetBegin(pGroup, pTarget, &tPass);
	if ( iRet != XGE_OK ) {
		return iRet;
	}
	iRet = __xuiXgeClearRectLocal(__xuiScaleRect(tRect, pTarget->fScale), iColor);
	return __xuiXgeTargetEndDirty(&tPass, pTarget, iRet);
}

int xuiInternalXgeSurfaceDrawTo(xui_resource_group pGroup, xui_surface pTarget, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags)
{
	xge_pass_t tPass;
	int iRet;

	if ( pGroup == NULL ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	if ( !__xuiXgeSurfaceTargetValid(pTarget) || !__xuiXgeSurfaceValid(pSurface) || (pTarget == pSurface) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	if ( tDst.fW <= 0.0f || tDst.fH <= 0.0f ) {
		return XGE_OK;
	}
	if ( XGE_COLOR_GET_A(iColor) == 0 ) {
		return XGE_OK;
	}
	(void)xgeFlush();
	int prepare = __xuiScaledTargetPrepare(pTarget);
	if ( prepare != XUI_OK ) return prepare;
	xgePassInit(&tPass, &pTarget->tTarget, 0, 0);
	iRet = xgePassBegin(&tPass);
	if ( iRet != XGE_OK ) {
		return iRet;
	}
	iRet = __xuiXgeSurfaceDraw(pSurface, tSrc, __xuiScaleRect(tDst, pTarget->fScale), iColor, iFlags | XUI_SURFACE_DRAW_SCREEN_SPACE);
	if ( iRet == XGE_OK ) {
		iRet = xgeFlush();
	}
	if ( xgePassEnd(&tPass) != XGE_OK && iRet == XGE_OK ) {
		iRet = XGE_ERROR_BACKEND_FAILED;
	}
	if ( iRet == XGE_OK ) {
		__xuiXgeSurfaceBump(pTarget);
	}
	return iRet;
}

/* The final pass is opened only when a visible cache actually contributes.
 * Its target stays live for the render operation. Never combine cache updates
 * or legacy callbacks with this pass. */
int xuiInternalComposeSurface(xui_composition_t* pComposition, xui_surface pSource,
	xui_rect_t tSrc, xui_rect_t tDst)
{
	xui_resource_group pGroup = pComposition->pGroup;
	xui_surface pTarget = pComposition->pTarget;
	if ( !pGroup ) return XUI_ERROR_NOT_INITIALIZED;
	if ( pTarget == pSource || !__xuiXgeSurfaceValid(pSource) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( tDst.fW <= 0 || tDst.fH <= 0 ) return XUI_OK;
	if ( !pComposition->tPass.bActive ) {
		int iRet = __xuiXgeTargetBegin(pGroup, pTarget, &pComposition->tPass);
		if ( iRet != XGE_OK ) return iRet;
	}
	float scale = pTarget->fScale;
	xui_rect_t pixels = __xuiScaleRect(tDst, scale);
	if ( scale != (int)scale &&
	     (tSrc.fW != pSource->iLogicalWidth || tSrc.fH != pSource->iLogicalHeight) ) {
		/* Each cache texel grid starts at local zero. At fractional density
		 * its rounded width can differ from the snapped world width by one
		 * pixel. Slicing source and destination separately then changes the
		 * sampling ratio. Keep the full quad and scissor just this damage. */
		if ( !pixels.fW || !pixels.fH ) return XUI_OK;
		xui_rect_t world = {tDst.fX - tSrc.fX, tDst.fY - tSrc.fY,
			pSource->iLogicalWidth, pSource->iLogicalHeight};
		int result = xgeFlush();
		if ( result != XGE_OK ) return result;
		xgeClipSetPixels(__xuiXgePixelRect(pixels));
		result = __xuiXgeSurfaceDraw(pSource, (xui_rect_t){0}, __xuiScaleRect(world, scale),
			XUI_COLOR_WHITE, XUI_SURFACE_DRAW_SCREEN_SPACE);
		int flushed = xgeFlush();
		xgeClipClear();
		return result == XGE_OK ? flushed : result;
	}
	return __xuiXgeSurfaceDraw(pSource, tSrc, pixels, XUI_COLOR_WHITE, XUI_SURFACE_DRAW_SCREEN_SPACE);
}

int xuiInternalComposeEnd(xui_composition_t* pComposition)
{
	if ( !pComposition->tPass.bActive ) return XUI_OK;
	return __xuiXgeTargetEndDirty(&pComposition->tPass, pComposition->pTarget, XGE_OK);
}

static int __xuiXgeSurfaceDrawQuad(xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags, float scale)
{
	xge_vertex_t arrVertices[4];
	xge_texture pTexture;

	if ( (pVertices == NULL) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}

	if ( !__xuiXgeSurfaceValid(pSurface) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	if ( (XGE_COLOR_GET_A(pVertices[0].iColor) == 0) &&
	     (XGE_COLOR_GET_A(pVertices[1].iColor) == 0) &&
	     (XGE_COLOR_GET_A(pVertices[2].iColor) == 0) &&
	     (XGE_COLOR_GET_A(pVertices[3].iColor) == 0) ) {
		return XGE_OK;
	}
	pTexture = __xuiXgeSurfaceTexture(pSurface);
	if ( pTexture == NULL ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	(void)xgeFlush();
	if ( pTexture->iBackendId == 0 ) {
		return XGE_ERROR_NOT_INITIALIZED;
	}
	__xuiXgeSurfaceVertexCopy(arrVertices, pVertices);
	if ( scale != 1.0f ) {
		for ( int i = 0; i < 4; ++i ) {
			arrVertices[i].fX *= scale;
			arrVertices[i].fY *= scale;
		}
	}
	__xuiXgeSurfaceVertexMapUV(pSurface, arrVertices, iFlags);
	xgeDrawQuad3D(pTexture, arrVertices, __xuiXgeDrawFlags(iFlags & XUI_SURFACE_DRAW_SCREEN_SPACE));
	return XGE_OK;
}

static int __xuiXgeSurfaceGetSampler(xui_resource_group pGroup, xui_surface pSurface, xui_surface_sampler_t* pSampler)
{
	xge_texture pTexture;

	if ( (pGroup == NULL) || (pSampler == NULL) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	(void)pGroup;
	pTexture = __xuiXgeSurfaceTexture(pSurface);
	if ( pTexture == NULL ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	*pSampler = __xuiXgeSurfaceSampler(xgeTextureGetSampler(pTexture));
	return XGE_OK;
}

static int __xuiXgeSurfaceSetSampler(xui_resource_group pGroup, xui_surface pSurface, const xui_surface_sampler_t* pSampler)
{
	xge_texture pTexture;
	xge_sampler_t tSampler;
	int iRet;

	if ( (pGroup == NULL) || (pSampler == NULL) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	(void)pGroup;
	pTexture = __xuiXgeSurfaceTexture(pSurface);
	if ( pTexture == NULL ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	tSampler = __xuiXgeSampler(pSampler);
	iRet = xgeTextureSetSampler(pTexture, &tSampler);
	if ( iRet == XGE_OK ) {
		__xuiXgeSurfaceBump(pSurface);
	}
	return iRet;
}

int xuiInternalXgeSurfaceGetGeneration(xui_surface pSurface, uint32_t* pGeneration)
{
	if ( (pGeneration == NULL) || !__xuiXgeSurfaceValid(pSurface) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}

	*pGeneration = pSurface->iGeneration;
	return XGE_OK;
}

static int __xuiXgeFontLoadFile(xui_resource_group pGroup, xui_font* ppFont, const char* sPath, float fSize, uint32_t iFlags)
{
	xui_font pFont;
	int iRet;
	int bUseXrf;

	if ( (pGroup == NULL) || (ppFont == NULL) || (sPath == NULL) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	(void)pGroup;
	*ppFont = NULL;
	pFont = __xuiXgeFontAlloc(pGroup,&iRet);
	if ( pFont == NULL ) {
		return iRet;
	}
	bUseXrf = __xuiXgeFontUseXrf(sPath, iFlags);
	if ( bUseXrf ) {
		iRet = xgeFontLoadXRF(&pFont->tFont, sPath);
	} else {
		if ( fSize <= 0.0f ) {
			__xuiXgeFontDiscard(pFont);
			return XGE_ERROR_INVALID_ARGUMENT;
		}
		iRet = xgeFontLoad(&pFont->tFont, sPath, fSize);
	}
	if ( iRet != XGE_OK ) {
		__xuiXgeFontDiscard(pFont);
		return iRet;
	}
	if ( !bUseXrf && xgeFontFallbackGet(&pFont->tFallbackFont, fSize) == XGE_OK ) {
		xgeFontSetFallback(&pFont->tFont, &pFont->tFallbackFont);
		pFont->bHasFallback = 1;
	}
	pFont->iMagic = XUI_XGE_FONT_MAGIC;
	pFont->iFlags = iFlags;
	*ppFont = pFont;
	return XGE_OK;
}

static int __xuiXgeFontLoadMemory(xui_resource_group pGroup, xui_font* ppFont, const void* pData, int iSize, float fSize, uint32_t iFlags)
{
	xui_font pFont;
	int iRet;

	if ( (pGroup == NULL) || (ppFont == NULL) || (pData == NULL) || (iSize <= 0) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	(void)pGroup;
	*ppFont = NULL;
	pFont = __xuiXgeFontAlloc(pGroup,&iRet);
	if ( pFont == NULL ) {
		return iRet;
	}
	if ( (iFlags & XUI_FONT_FORMAT_XRF) != 0 ) {
		iRet = xgeFontLoadXRFMemory(&pFont->tFont, pData, iSize);
	} else {
		if ( fSize <= 0.0f ) {
			__xuiXgeFontDiscard(pFont);
			return XGE_ERROR_INVALID_ARGUMENT;
		}
		iRet = xgeFontLoadMemory(&pFont->tFont, pData, iSize, fSize);
	}
	if ( iRet != XGE_OK ) {
		__xuiXgeFontDiscard(pFont);
		return iRet;
	}
	if ( (iFlags & XUI_FONT_FORMAT_XRF) == 0 && xgeFontFallbackGet(&pFont->tFallbackFont, fSize) == XGE_OK ) {
		xgeFontSetFallback(&pFont->tFont, &pFont->tFallbackFont);
		pFont->bHasFallback = 1;
	}
	pFont->iMagic = XUI_XGE_FONT_MAGIC;
	pFont->iFlags = iFlags;
	*ppFont = pFont;
	return XGE_OK;
}

int xuiInternalXgeFontLoadSystem(xui_resource_group pGroup,xui_font* ppFont,const xui_system_font_desc_t* pDesc)
{
	xge_system_font_desc_t desc={0};
	xui_font font;
	int status;
	if(!pGroup || !ppFont || !pDesc || pDesc->iSize<sizeof(*pDesc) || pDesc->iFlags!=0)
		return XGE_ERROR_INVALID_ARGUMENT;
	*ppFont=NULL;
	font=__xuiXgeFontAlloc(pGroup,&status);
	if(!font)return status;
	desc.iSize=sizeof(desc);
	desc.iRole=XGE_SYSTEM_FONT_UI;
	desc.fPixelSize=pDesc->fSize;
	status=xgeFontLoadSystem(&font->tFont,&desc);
	if(status!=XGE_OK){__xuiXgeFontDiscard(font);return status;}
	if(xgeFontFallbackGet(&font->tFallbackFont,font->tFont.fSize)==XGE_OK){
		xgeFontSetFallback(&font->tFont,&font->tFallbackFont);
		font->bHasFallback=1;
	}
	font->iMagic=XUI_XGE_FONT_MAGIC;
	font->iFlags=XUI_FONT_FORMAT_TTF;
	*ppFont=font;
	return XGE_OK;
}

static int __xuiFontMetricsAtScale(xui_font pFont, float scale, xui_font_metrics_t* pMetrics)
{
	xge_font_metrics_t tMetrics;
	int iRet;

	if ( !__xuiXgeFontValid(pFont) || (pMetrics == NULL) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}

	memset(&tMetrics, 0, sizeof(tMetrics));
	tMetrics.iSize = sizeof(tMetrics);
	xge_font font;
	iRet = __xuiFontAtScale(pFont, scale, &font);
	if ( iRet != XGE_OK ) return iRet;
	iRet = xgeFontGetMetrics(font, &tMetrics);
	if ( iRet != XGE_OK ) return iRet;
	pMetrics->fSize = tMetrics.fPixelSize;
	pMetrics->fAscent = tMetrics.fAscent;
	pMetrics->fDescent = tMetrics.fDescent;
	pMetrics->fLineGap = tMetrics.fLineGap;
	pMetrics->fLineHeight = tMetrics.fLineHeight;
	pMetrics->fUnderlinePosition = tMetrics.fUnderlinePosition;
	pMetrics->fUnderlineThickness = tMetrics.fUnderlineThickness;
	pMetrics->fStrikePosition = tMetrics.fStrikePosition;
	pMetrics->fStrikeThickness = tMetrics.fStrikeThickness;
	return XGE_OK;
}

int xuiInternalXgeFontGetMetrics(xui_font font, xui_font_metrics_t* metrics)
{
	return __xuiFontMetricsAtScale(font, 1.0f, metrics);
}

int xuiFontGetPixelMetrics(xui_font font, xui_font_metrics_t* metrics)
{
	if ( !__xuiXgeFontValid(font) ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiFontMetricsAtScale(font, font->tOwned.pGroup->fRenderScale, metrics);
}

int xuiInternalXgeZstdDecompress(void* pOutput, int iOutputCapacity, const void* pInput, int iInputSize, int* pOutputSize)
{

	return xgeZstdDecompress(pOutput, iOutputCapacity, pInput, iInputSize, pOutputSize);
}

int xuiInternalXgeFontCreateSized(xui_resource_group pGroup, xui_font* ppFont, xui_font pSource, float fSize)
{
	xui_font pFont;
	int iRet;
	if ( pGroup == NULL || ppFont == NULL || !__xuiXgeFontValid(pSource) || fSize <= 0.0f )
		return XGE_ERROR_INVALID_ARGUMENT;
	*ppFont = NULL;
	pFont = __xuiXgeFontAlloc(pGroup,&iRet);
	if ( pFont == NULL ) return iRet;
	iRet = xgeFontCreateSized(&pFont->tFont, &pSource->tFont, fSize);
	if ( iRet != XGE_OK ) { __xuiXgeFontDiscard(pFont); return iRet; }
	if ( pSource->bHasFallback ) {
		iRet = xgeFontCreateSized(&pFont->tFallbackFont, &pSource->tFallbackFont, fSize);
		if ( iRet != XGE_OK ) {
			__xuiXgeFontDiscard(pFont);
			return iRet;
		}
		xgeFontSetFallback(&pFont->tFont, &pFont->tFallbackFont);
		pFont->bHasFallback = 1;
	}
	pFont->iMagic = XUI_XGE_FONT_MAGIC;
	pFont->iFlags = pSource->iFlags;
	*ppFont = pFont;
	return XGE_OK;
}

static int __xuiXgeTextDesc(const xui_text_item_t* item, xge_text_shape_desc_t* desc)
{
    xui_text_item_t normalized;int result=__xuiTextItemNormalize(item,&normalized);
    if(result!=XUI_OK)return result;
    if(!__xuiXgeFontValid(normalized.pFont))return XGE_ERROR_INVALID_ARGUMENT;
    if(!XGE_ENABLE_HARFBUZZ && (normalized.sContext || normalized.iScript || normalized.sLanguage ||
        (normalized.iFlags & XUI_TEXT_SHAPE_RTL)))return XUI_ERROR_UNSUPPORTED;
    memset(desc,0,sizeof(*desc));desc->iSize=sizeof(*desc);
    desc->pFont=&normalized.pFont->tFont;desc->sText=normalized.sText;desc->iTextSize=normalized.iTextSize;
    desc->sContext=normalized.sContext;desc->iContextSize=normalized.iContextSize;desc->iContextOffset=normalized.iContextOffset;
    desc->iScript=normalized.iScript;desc->sLanguage=normalized.sLanguage;
    if(normalized.iFlags & XUI_TEXT_SHAPE_KERNING)desc->iFlags|=XGE_TEXT_SHAPE_KERNING;
    if(normalized.iFlags & XUI_TEXT_SHAPE_EMOJI)desc->iFlags|=XGE_TEXT_SHAPE_EMOJI;
    if(normalized.iFlags & XUI_TEXT_SHAPE_RTL)desc->iFlags|=XGE_TEXT_SHAPE_RTL;
    desc->iEmojiPresentation=XGE_EMOJI_PRESENTATION_AUTO;desc->iEmojiLinePolicy=XGE_EMOJI_LINE_STABLE;desc->fEmojiScale=1;
    return XGE_OK;
}
static int __xuiXgeTextRangeMeasure(const xui_text_item_t*,xui_vec2_t*);
static int __xuiXgeTextRangeShape(const xui_text_item_t*,xui_text_shape_t*);
static int __xuiXgeTextRangeDraw(xui_draw_context,const xui_text_item_t*,xui_rect_t,uint32_t,uint32_t,const xui_text_paint_span_t*,int);
static int __xuiXgeTextRangeSurfaceDraw(xui_resource_group,xui_surface,const xui_text_item_t*,xui_rect_t,uint32_t,uint32_t);
int xuiInternalXgeTextMeasure(const xui_text_item_t* pTextItem, xui_vec2_t* pSize)
{
    xge_text_shape_desc_t desc;xge_glyph_run_t run={0};int result;
    if(!pSize)return XGE_ERROR_INVALID_ARGUMENT;
    memset(pSize,0,sizeof(*pSize));result=__xuiXgeTextDesc(pTextItem,&desc);
    if(result!=XGE_OK)return result;
    if(pTextItem->iFlags & XUI_TEXT_SHAPE_RANGE)return __xuiXgeTextRangeMeasure(pTextItem,pSize);
    result=xgeTextShape(&desc,&run);
    if(result==XGE_OK){pSize->fX=(float)xuiInternalPixelCeil(run.fWidth);pSize->fY=(float)xuiInternalPixelCeil(run.fHeight);}
    xgeGlyphRunFree(&run);return result;
}

static int __xuiXgeOwnedDrawBegin(xui_resource_group,xui_draw_context*,xui_surface);
int xuiInternalXgeDrawEnd(xui_resource_group,xui_draw_context);
static int __xuiXgeDrawEndOutcome(xui_resource_group,xui_draw_context,int);
int xuiInternalXgeTextDraw(xui_resource_group pGroup, xui_surface pTarget, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags)
{
    xge_text_shape_desc_t desc;xui_draw_context draw;int result;
    if(!pGroup || !__xuiXgeSurfaceTargetValid(pTarget))return XGE_ERROR_INVALID_ARGUMENT;
    result=__xuiXgeTextDesc(pTextItem,&desc);if(result!=XGE_OK)return result;
    if(pTextItem->iFlags & XUI_TEXT_SHAPE_RANGE)return __xuiXgeTextRangeSurfaceDraw(pGroup,pTarget,pTextItem,tRect,iColor,iFlags);
    if(tRect.fW<=0 || tRect.fH<=0)return XGE_OK;
    result=__xuiXgeOwnedDrawBegin(pGroup,&draw,pTarget);if(result!=XGE_OK)return result;
    result=xuiInternalDrawText(draw,pTextItem,tRect,iColor,iFlags);
    return __xuiXgeDrawEndOutcome(pGroup,draw,result);
}

int xuiInternalXgeDrawEnd(xui_resource_group pGroup, xui_draw_context pDraw)
{
	if (!pGroup || xuiInternalDrawGroup(pDraw)!=pGroup) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiDrawReleaseChecked(pDraw);
}

static int __xuiXgeDrawEndOutcome(xui_resource_group group,xui_draw_context draw,int primary)
{
    xerror* first=primary!=XGE_OK ? xrtTakeError():NULL;
    int ended=xuiInternalXgeDrawEnd(group,draw);
    if(primary!=XGE_OK){xrtClearError();xrtSetErrorTake(first);return primary;}
    return ended;
}
static bool __xuiXgeDrawPayloadReady(const void* payload)
{
    const struct xui_draw_context_t* draw=(const void*)((const xui_owned_draw_t*)payload-1);
    /* Constructor rollback before Begin has no semantic pass to consume. */
    return !draw->tPass.bActive || xgePassIsCurrent(&draw->tPass);
}
static int __xuiXgeDrawPayloadFinalize(xui_resource_group group,void* payload)
{
	(void)group;
	xui_draw_context draw=(xui_draw_context)((xui_owned_draw_t*)payload-1);
	int status=XUI_OK;
	if(draw->tPass.bActive)status=__xuiXgeTargetEnd(&draw->tPass,XGE_OK);
	/* Preparation completes End before target finalization. This privileged
	 * generation update uses the known owned payload, even while claimed. */
	xui_surface target=draw->tOwned.pTarget;
	if(status==XUI_OK && draw->bDirty && target && target->iMagic==XUI_XGE_SURFACE_MAGIC){
		if(++target->iGeneration==0)target->iGeneration=1;
	}
	draw->iMagic=0;return status;
}
static int __xuiXgeOwnedDrawBegin(xui_resource_group group,xui_draw_context* output,xui_surface target)
{
	if(!output || !__xuiXgeSurfaceTargetValid(target) ||
	   !xuiInternalResourceReady(target,XUI_OWNED_SURFACE) || xuiInternalSurfaceGroup(target)!=group)return XUI_ERROR_INVALID_ARGUMENT;
	xui_draw_context draw=NULL;void* payload=NULL;
	int status=xuiDrawCreateOwnedEx(group,target,sizeof(*draw)-sizeof(draw->tOwned),__xuiXgeDrawPayloadFinalize,__xuiXgeDrawPayloadReady,&draw,&payload);
	if(status!=XUI_OK)return status;
	(void)payload;draw->iMagic=XUI_XGE_DRAW_MAGIC;
	status=__xuiXgeTargetBegin(group,target,&draw->tPass);
	if(status!=XUI_OK){
		xerror* first=xrtTakeError();(void)xuiDrawReleaseChecked(draw);xrtClearError();xrtSetErrorTake(first);return status;
	}
	draw->fScale=target->fScale;
	*output=draw;return XUI_OK;
}

int xuiInternalXgeDrawBegin(xui_resource_group group,xui_draw_context* output,xui_surface target)
{
	if(!xgePassIsIdle())return XUI_ERROR_BUSY;
	return __xuiXgeOwnedDrawBegin(group,output,target);
}

int xuiClipboardSetText(xui_context context, const char* text)
{
	xui_resource_group owner = xuiInternalContextGroup(context);
	return owner ? __xuiXgeClipboardSetText(owner, text) : XUI_ERROR_INVALID_ARGUMENT;
}

int xuiClipboardGetText(xui_context context, char* text, int capacity)
{
	xui_resource_group owner = xuiInternalContextGroup(context);
	return owner ? __xuiXgeClipboardGetText(owner, text, capacity) : XUI_ERROR_INVALID_ARGUMENT;
}

int xuiClipboardGetData(xui_context context, const char* format, void* data, size_t capacity)
{
	xui_resource_group owner = xuiInternalContextGroup(context);
	return owner ? __xuiXgeClipboardGetData(owner, format, data, capacity) : XUI_ERROR_INVALID_ARGUMENT;
}

int xuiClipboardSetItems(xui_context context, const xui_clipboard_item_t* items, int count)
{
	xui_resource_group owner = xuiInternalContextGroup(context);
	return owner ? __xuiXgeClipboardSetItems(owner, items, count) : XUI_ERROR_INVALID_ARGUMENT;
}

int xuiInternalClipboardPublish(xui_context context, const xui_clipboard_item_t* items, int count, const xn_transfer_services_v1* services)
{
	xui_resource_group owner = xuiInternalContextGroup(context);
	return owner ? __xuiXgeClipboardSetItemsWithTransfer(owner, items, count, services) : XUI_ERROR_UNSUPPORTED;
}

/* Offscreen and inactive contexts keep their own focus and candidate
 * geometry. Only the current input client may change the host IME. */
static xui_context g_xuiXgeImeTextContext;

int xuiInternalImeSetEnabled(xui_context context, int enabled)
{
	if ( !context || context != g_xuiXgeImeTextContext ) return XUI_OK;
	return __xuiXgeImeSetEnabled(context->pGroup, enabled);
}

int xuiInternalImeSetCandidateRect(xui_context context, xui_rect_t rect)
{
	if ( !context || context != g_xuiXgeImeTextContext ) return XUI_OK;
	return __xuiXgeImeSetCandidateRect(context->pGroup, rect);
}

double xuiInternalClockSeconds(xui_context context)
{
	xui_resource_group owner = xuiInternalContextGroup(context);
	return owner ? __xuiXgeClockSeconds(owner) : -1.0;
}

void xuiInternalRequestFrame(xui_context context, float delay)
{
	xui_resource_group owner = xuiInternalContextGroup(context);
	if ( owner ) __xuiXgeRequestFrame(owner, delay);
}

int xuiInternalBeginCacheDraw(xui_resource_group owner, xui_draw_context* draw, xui_surface target)
{
	return __xuiXgeOwnedDrawBegin(owner, draw, target);
}

int xuiInternalDrawClearRect(xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	int iRet;

	if ( !__xuiXgeDrawValid(pDraw) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}

	iRet = __xuiXgeClearRectLocal(__xuiScaleRect(tRect, pDraw->fScale), iColor);
	if ( iRet == XGE_OK ) {
		__xuiXgeDrawMarkDirty(pDraw);
	}
	return iRet;
}

int xuiInternalDrawSurface(xui_draw_context pDraw, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags)
{
	int iRet;

	if ( !__xuiXgeDrawValid(pDraw) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	iRet = __xuiXgeSurfaceDraw(pSurface, tSrc, __xuiScaleRect(tDst, pDraw->fScale), iColor, iFlags | XUI_SURFACE_DRAW_SCREEN_SPACE);
	if ( iRet == XGE_OK && tDst.fW > 0 && tDst.fH > 0 && XGE_COLOR_GET_A(iColor) != 0 ) {
		__xuiXgeDrawMarkDirty(pDraw);
	}
	return iRet;
}

int xuiInternalDrawSurfaceQuad(xui_draw_context pDraw, xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags)
{
	int iRet;

	if ( !__xuiXgeDrawValid(pDraw) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	iRet = __xuiXgeSurfaceDrawQuad(pSurface, pVertices, iFlags | XUI_SURFACE_DRAW_SCREEN_SPACE, pDraw->fScale);
	if ( iRet == XGE_OK ) {
		__xuiXgeDrawMarkDirty(pDraw);
	}
	return iRet;
}

int xuiInternalDrawMeshTriangles(xui_draw_context pDraw, const xui_mesh_vertex_t* pVertices, int iVertexCount, const uint32_t* pIndices, int iIndexCount, uint32_t iFlags)
{
	xge_shape_vertex_t arrStackVertices[XUI_XGE_MESH_STACK_VERTICES];
	xge_shape_vertex_t* pXgeVertices;
	int bHeapVertices;
	int iRet;
	int i;

	(void)iFlags;
	if ( !__xuiXgeDrawValid(pDraw) || (pVertices == NULL) ||
	     (iVertexCount <= 0) || (pIndices == NULL) || (iIndexCount <= 0) || ((iIndexCount % 3) != 0) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	if ( iVertexCount > (INT32_MAX / (int)sizeof(*pXgeVertices)) ) {
		return XGE_ERROR_OUT_OF_MEMORY;
	}
	for ( i = 0; i < iVertexCount; i++ ) {
		if ( XGE_COLOR_GET_A(pVertices[i].iColor) != 0 ) {
			break;
		}
	}
	if ( i == iVertexCount ) {
		return XGE_OK;
	}
	bHeapVertices = iVertexCount > XUI_XGE_MESH_STACK_VERTICES;
	if ( bHeapVertices ) {
		pXgeVertices = (xge_shape_vertex_t*)xrtMalloc((size_t)iVertexCount * sizeof(*pXgeVertices));
		if ( pXgeVertices == NULL ) {
			return XGE_ERROR_OUT_OF_MEMORY;
		}
	} else {
		pXgeVertices = arrStackVertices;
	}
	for ( i = 0; i < iVertexCount; i++ ) {
		pXgeVertices[i].fX = pVertices[i].fX * pDraw->fScale;
		pXgeVertices[i].fY = pVertices[i].fY * pDraw->fScale;
		pXgeVertices[i].iColor = pVertices[i].iColor;
	}
	iRet = xgeShapeMeshFillPx(pXgeVertices, iVertexCount, pIndices, iIndexCount);
	if ( bHeapVertices ) {
		xrtFree(pXgeVertices);
	}
	if ( iRet == XGE_OK ) {
		__xuiXgeDrawMarkDirty(pDraw);
	}
	return iRet;
}

#if XGE_ENABLE_SHAPE_EX
static int __xuiXgePathAppend(xge_shape_ex pShape, const xui_path_command_t* pCommands, int iCommandCount)
{
	int i;
	int iRet;

	if ( (pShape == NULL) || (pCommands == NULL) || (iCommandCount <= 0) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	iRet = XGE_OK;
	for ( i = 0; (i < iCommandCount) && (iRet == XGE_OK); i++ ) {
		const xui_path_command_t* pCommand = &pCommands[i];
		if ( pCommand->iCommand == XUI_PATH_CMD_MOVE ) {
			iRet = xgeShapeExMoveTo(pShape, pCommand->arrPoints[0].fX, pCommand->arrPoints[0].fY);
		} else if ( pCommand->iCommand == XUI_PATH_CMD_LINE ) {
			iRet = xgeShapeExLineTo(pShape, pCommand->arrPoints[0].fX, pCommand->arrPoints[0].fY);
		} else if ( pCommand->iCommand == XUI_PATH_CMD_QUAD ) {
			iRet = xgeShapeExQuadTo(pShape,
				pCommand->arrPoints[0].fX, pCommand->arrPoints[0].fY,
				pCommand->arrPoints[1].fX, pCommand->arrPoints[1].fY);
		} else if ( pCommand->iCommand == XUI_PATH_CMD_CUBIC ) {
			iRet = xgeShapeExCubicTo(pShape,
				pCommand->arrPoints[0].fX, pCommand->arrPoints[0].fY,
				pCommand->arrPoints[1].fX, pCommand->arrPoints[1].fY,
				pCommand->arrPoints[2].fX, pCommand->arrPoints[2].fY);
		} else if ( pCommand->iCommand == XUI_PATH_CMD_CLOSE ) {
			iRet = xgeShapeExClose(pShape);
		} else {
			iRet = XGE_ERROR_INVALID_ARGUMENT;
		}
	}
	return iRet;
}

static int __xuiXgePathStyle(xge_shape_ex pShape, const xui_path_style_t* pStyle)
{
	int iJoin;
	int iCap;
	int iRet;

	if ( (pShape == NULL) || (pStyle == NULL) || (pStyle->iSize < sizeof(*pStyle)) ||
	     ((pStyle->iFillRule != XUI_PATH_FILL_NON_ZERO) && (pStyle->iFillRule != XUI_PATH_FILL_EVEN_ODD)) ||
	     ((pStyle->iLineJoin != XUI_PATH_JOIN_MITER) && (pStyle->iLineJoin != XUI_PATH_JOIN_BEVEL) && (pStyle->iLineJoin != XUI_PATH_JOIN_ROUND)) ||
	     ((pStyle->iLineCap != XUI_PATH_CAP_BUTT) && (pStyle->iLineCap != XUI_PATH_CAP_SQUARE) && (pStyle->iLineCap != XUI_PATH_CAP_ROUND)) ||
	     (pStyle->fStrokeWidth < 0.0f) || (pStyle->iDashCount < 0) ||
	     ((pStyle->iDashCount > 0) && (pStyle->pDashPattern == NULL)) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	iJoin = XGE_SHAPE_EX_JOIN_MITER;
	if ( pStyle->iLineJoin == XUI_PATH_JOIN_BEVEL ) iJoin = XGE_SHAPE_EX_JOIN_BEVEL;
	else if ( pStyle->iLineJoin == XUI_PATH_JOIN_ROUND ) iJoin = XGE_SHAPE_EX_JOIN_ROUND;
	iCap = XGE_SHAPE_EX_CAP_BUTT;
	if ( pStyle->iLineCap == XUI_PATH_CAP_SQUARE ) iCap = XGE_SHAPE_EX_CAP_SQUARE;
	else if ( pStyle->iLineCap == XUI_PATH_CAP_ROUND ) iCap = XGE_SHAPE_EX_CAP_ROUND;
	iRet = xgeShapeExFillColor(pShape, pStyle->iFillColor);
	if ( iRet == XGE_OK ) iRet = xgeShapeExFillRule(pShape, pStyle->iFillRule == XUI_PATH_FILL_EVEN_ODD ? XGE_SHAPE_EX_FILL_EVEN_ODD : XGE_SHAPE_EX_FILL_NON_ZERO);
	if ( iRet == XGE_OK ) iRet = xgeShapeExStrokeColor(pShape, pStyle->iStrokeColor);
	if ( iRet == XGE_OK ) iRet = xgeShapeExStrokeWidth(pShape, pStyle->fStrokeWidth);
	if ( iRet == XGE_OK ) iRet = xgeShapeExStrokeJoin(pShape, iJoin);
	if ( iRet == XGE_OK ) iRet = xgeShapeExStrokeCap(pShape, iCap);
	if ( iRet == XGE_OK ) iRet = xgeShapeExStrokeDash(pShape, pStyle->pDashPattern, pStyle->iDashCount, pStyle->fDashOffset);
	return iRet;
}

int xuiInternalXgeDrawPath(xui_draw_context pDraw, const xui_path_command_t* pCommands, int iCommandCount, const xui_path_style_t* pStyle, float fTolerance)
{
	xge_shape_ex pShape;
	int iRet;

	if ( !__xuiXgeDrawValid(pDraw) || (pCommands == NULL) ||
	     (iCommandCount <= 0) || (pStyle == NULL) || (fTolerance <= 0.0f) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}

	pShape = NULL;
	iRet = xgeShapeExCreate(&pShape);
	if ( iRet == XGE_OK ) iRet = __xuiXgePathAppend(pShape, pCommands, iCommandCount);
	if ( iRet == XGE_OK ) iRet = __xuiXgePathStyle(pShape, pStyle);
	if ( iRet == XGE_OK && pDraw->fScale != 1.0f ) {
		xge_shape_ex_matrix_t matrix = {.fA = pDraw->fScale, .fD = pDraw->fScale};
		iRet = xgeShapeExTransformSet(pShape, &matrix);
	}
	if ( iRet == XGE_OK ) iRet = xgeShapeExDrawPx(pShape, fTolerance / pDraw->fScale);
	xgeShapeExDestroy(pShape);
	if ( iRet == XGE_OK ) __xuiXgeDrawMarkDirty(pDraw);
	return iRet;
}

int xuiInternalXgeDrawSvgPath(xui_draw_context pDraw, const char* sPath, xui_rect_t tViewBox, xui_rect_t tTarget, const xui_path_style_t* pStyle, float fTolerance)
{
	xge_shape_ex_matrix_t tMatrix;
	xge_shape_ex pShape;
	float fScaleX;
	float fScaleY;
	float fScale;
	int iRet;

	if ( !__xuiXgeDrawValid(pDraw) || (sPath == NULL) ||
	     (tViewBox.fW <= 0.0f) || (tViewBox.fH <= 0.0f) ||
	     (pStyle == NULL) || (fTolerance <= 0.0f) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	if ( tTarget.fW <= 0.0f || tTarget.fH <= 0.0f ) return XGE_OK;

	tTarget = __xuiScaleRect(tTarget, pDraw->fScale);
	if ( tTarget.fW <= 0 || tTarget.fH <= 0 ) return XUI_OK;
	fScaleX = (float)tTarget.fW / (float)tViewBox.fW;
	fScaleY = (float)tTarget.fH / (float)tViewBox.fH;
	fScale = (fScaleX < fScaleY) ? fScaleX : fScaleY;
	tMatrix.fA = fScale;
	tMatrix.fB = 0.0f;
	tMatrix.fC = 0.0f;
	tMatrix.fD = fScale;
	tMatrix.fE = tTarget.fX + ((tTarget.fW - (tViewBox.fW * fScale)) * 0.5f) - (tViewBox.fX * fScale);
	tMatrix.fF = tTarget.fY + ((tTarget.fH - (tViewBox.fH * fScale)) * 0.5f) - (tViewBox.fY * fScale);
	pShape = NULL;
	iRet = xgeShapeExCreate(&pShape);
	if ( iRet == XGE_OK ) iRet = xgeShapeExAppendSvgPath(pShape, sPath);
	if ( iRet == XGE_OK ) iRet = __xuiXgePathStyle(pShape, pStyle);
	if ( iRet == XGE_OK ) iRet = xgeShapeExTransformSet(pShape, &tMatrix);
	if ( iRet == XGE_OK ) iRet = xgeShapeExDrawPx(pShape, fTolerance / fScale);
	xgeShapeExDestroy(pShape);
	if ( iRet == XGE_OK ) __xuiXgeDrawMarkDirty(pDraw);
	return iRet;
}


#else
int xuiInternalXgeDrawPath(xui_draw_context pDraw, const xui_path_command_t* pCommands, int iCommandCount, const xui_path_style_t* pStyle, float fTolerance)
{
	return XUI_ERROR_UNSUPPORTED;
}

int xuiInternalXgeDrawSvgPath(xui_draw_context pDraw, const char* sPath, xui_rect_t tViewBox, xui_rect_t tTarget, const xui_path_style_t* pStyle, float fTolerance)
{
	return XUI_ERROR_UNSUPPORTED;
}

#endif
int xuiInternalDrawPoint(xui_draw_context pDraw, float fX, float fY, float fSize, uint32_t iColor)
{
	if ( !__xuiXgeDrawValid(pDraw) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	if ( fSize <= 0.0f ) return XGE_OK;
	if ( XGE_COLOR_GET_A(iColor) == 0 ) {
		return XGE_OK;
	}

	xgeShapePointPx(fX * pDraw->fScale, fY * pDraw->fScale, fSize * pDraw->fScale, iColor);
	__xuiXgeDrawMarkDirty(pDraw);
	return XGE_OK;
}

int xuiInternalDrawLine(xui_draw_context pDraw, float fX0, float fY0, float fX1, float fY1, float fWidth, uint32_t iColor)
{
	if ( !__xuiXgeDrawValid(pDraw) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	if ( fWidth <= 0.0f ) return XGE_OK;
	if ( XGE_COLOR_GET_A(iColor) == 0 ) {
		return XGE_OK;
	}

	xgeShapeLinePx(fX0 * pDraw->fScale, fY0 * pDraw->fScale, fX1 * pDraw->fScale, fY1 * pDraw->fScale, fWidth * pDraw->fScale, iColor);
	__xuiXgeDrawMarkDirty(pDraw);
	return XGE_OK;
}

int xuiInternalDrawTriangleFill(xui_draw_context pDraw, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, uint32_t iColor)
{
	if ( !__xuiXgeDrawValid(pDraw) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	if ( XGE_COLOR_GET_A(iColor) == 0 ) {
		return XGE_OK;
	}

	xgeShapeTriangleFillPx(__xuiXgeVec2(tA, pDraw->fScale), __xuiXgeVec2(tB, pDraw->fScale), __xuiXgeVec2(tC, pDraw->fScale), iColor);
	__xuiXgeDrawMarkDirty(pDraw);
	return XGE_OK;
}

int xuiInternalDrawTriangleStroke(xui_draw_context pDraw, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, float fWidth, uint32_t iColor)
{
	if ( !__xuiXgeDrawValid(pDraw) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	if ( fWidth <= 0.0f ) return XGE_OK;
	if ( XGE_COLOR_GET_A(iColor) == 0 ) {
		return XGE_OK;
	}

	xgeShapeTriangleStrokePx(__xuiXgeVec2(tA, pDraw->fScale), __xuiXgeVec2(tB, pDraw->fScale), __xuiXgeVec2(tC, pDraw->fScale), fWidth * pDraw->fScale, iColor);
	__xuiXgeDrawMarkDirty(pDraw);
	return XGE_OK;
}

int xuiInternalDrawRectFill(xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	if ( !__xuiXgeDrawValid(pDraw) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	if ( tRect.fW <= 0.0f || tRect.fH <= 0.0f ) return XGE_OK;
	if ( XGE_COLOR_GET_A(iColor) == 0 ) {
		return XGE_OK;
	}

	xgeShapeRectFillPixels(__xuiXgePixelRect(__xuiScaleRect(tRect, pDraw->fScale)), iColor);
	__xuiXgeDrawMarkDirty(pDraw);
	return XGE_OK;
}

int xuiInternalDrawRectStroke(xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	if ( !__xuiXgeDrawValid(pDraw) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	if ( tRect.fW <= 0.0f || tRect.fH <= 0.0f ) return XGE_OK;
	if ( fWidth <= 0.0f ) return XGE_OK;
	if ( XGE_COLOR_GET_A(iColor) == 0 ) {
		return XGE_OK;
	}

	{
		int iWidth = xuiInternalSnapSize(fWidth * pDraw->fScale);
		xgeShapeRectBorderPixels(__xuiXgePixelRect(__xuiScaleRect(tRect, pDraw->fScale)),
			(xge_edges_i_t){iWidth, iWidth, iWidth, iWidth}, iColor);
	}
	__xuiXgeDrawMarkDirty(pDraw);
	return XGE_OK;
}

/* The seven standard glyphs use the same 24-unit design grid in all profiles. */
int xuiInternalXgeDrawBuiltinIcon(xui_draw_context pDraw,
	const char* sName, xui_rect_t tRect, uint32_t iColor)
{
	if ( !__xuiXgeDrawValid(pDraw) ) return XUI_ERROR_INVALID_ARGUMENT;
	tRect = __xuiScaleRect(tRect, pDraw->fScale);
	const float s = (tRect.fW < tRect.fH ? tRect.fW : tRect.fH) / 24.0f;
	const float x = tRect.fX + tRect.fW * 0.5f, y = tRect.fY + tRect.fH * 0.5f;
	const float w = s < 0.5f ? 1.0f : 2.0f * s;
	const float pi = 3.14159265f;
	if ( strcmp(sName, "check") == 0 ) {
		xgeShapeLinePx(x-8*s, y, x-3*s, y+5*s, w, iColor);
		xgeShapeLinePx(x-3*s, y+5*s, x+8*s, y-6*s, w, iColor);
	} else if ( strcmp(sName, "close") == 0 ) {
		xgeShapeLinePx(x-6*s, y-6*s, x+6*s, y+6*s, w, iColor);
		xgeShapeLinePx(x-6*s, y+6*s, x+6*s, y-6*s, w, iColor);
	} else if ( strcmp(sName, "chevron_down") == 0 ) {
		xgeShapeLinePx(x-6*s, y-3*s, x, y+3*s, w, iColor);
		xgeShapeLinePx(x, y+3*s, x+6*s, y-3*s, w, iColor);
	} else if ( strcmp(sName, "search") == 0 ) {
		xgeShapeCircleStrokePx(x-2*s, y-2*s, 8*s, w, iColor);
		xgeShapeLinePx(x+4*s, y+4*s, x+10*s, y+10*s, w, iColor);
	} else if ( strcmp(sName, "user") == 0 ) {
		xgeShapeCircleStrokePx(x, y-4*s, 4*s, w, iColor);
		xgeShapeArcPx(x, y+11*s, 8*s, pi+0.25f, 2*pi-0.25f, w, iColor);
	} else if ( strcmp(sName, "lock") == 0 ) {
		xgeShapeArcPx(x, y-4*s, 5*s, pi, 2*pi, w, iColor);
		xgeShapeLinePx(x-5*s, y-4*s, x-5*s, y-s, w, iColor);
		xgeShapeLinePx(x+5*s, y-4*s, x+5*s, y-s, w, iColor);
		xgeShapeRoundRectStrokePx((xge_rect_t){x-7*s, y-2*s, 14*s, 12*s}, 2*s, w, iColor);
	} else if ( strcmp(sName, "eye") == 0 ) {
		xgeShapeEllipseStrokePx(x, y, 10*s, 7*s, w, iColor);
		xgeShapeCircleStrokePx(x, y, 3*s, w, iColor);
	} else {
		return XUI_ERROR_UNSUPPORTED;
	}
	__xuiXgeDrawMarkDirty(pDraw);
	return XUI_OK;
}

/* Native controls share this path for backgrounds, borders and focus rings.
 * Only legacy Draw handles need the old rectangular callbacks. */
int xuiInternalDrawBox(xui_draw_context pDraw, xui_rect_t tRect,
	float fRadius, uint32_t iFill, float fWidth, uint32_t iBorder)
{
	if ( !pDraw ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( tRect.fW <= 0 || tRect.fH <= 0 ) return XUI_OK;
	int bFill = XGE_COLOR_GET_A(iFill) != 0;
	int bBorder = fWidth > 0.0f && XGE_COLOR_GET_A(iBorder) != 0;
	if ( !bFill && !bBorder ) return XUI_OK;
	if ( !__xuiXgeDrawValid(pDraw) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pDraw->fScale != 1.0f ) {
		tRect = __xuiScaleRect(tRect, pDraw->fScale);
		fWidth *= pDraw->fScale;
		if ( fRadius > 0 ) fRadius *= pDraw->fScale;
	}
	int iWidth = bBorder ? xuiInternalSnapSize(fWidth) : 0;
	if ( fRadius == 0.0f ) {
		xge_rect_i_t tPixels = __xuiXgePixelRect(tRect);
		if ( bFill ) xgeShapeRectFillPixels(tPixels, iFill);
		if ( bBorder ) xgeShapeRectBorderPixels(tPixels,
			(xge_edges_i_t){iWidth, iWidth, iWidth, iWidth}, iBorder);
	} else {
		xgeShapeRoundRectDrawPx(__xuiXgeRect(tRect), xuiInternalBoxRadius(tRect, fRadius),
			iFill, (float)iWidth, iBorder);
	}
	__xuiXgeDrawMarkDirty(pDraw);
	return XUI_OK;
}

/* Reveal a portion of the outer silhouette without allocating a mask.
 * Keep a straight internal edge even for a one-pixel progress value. */
int xuiInternalFillBoxPart(xui_draw_context pDraw, xui_rect_t tBox,
	xui_rect_t tPart, float fRadius, uint32_t iFill)
{
	if ( !pDraw ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( fRadius == 0.0f )
		return xuiInternalDrawBox(pDraw, tPart, 0.0f, iFill, 0, 0);
	if ( !__xuiXgeDrawValid(pDraw) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !XGE_COLOR_GET_A(iFill) ) return XUI_OK;
	xge_rect_i_t tOld = xgeClipGetPixels();
	int bClipped = tOld.iW > 0 && tOld.iH > 0;
	xui_rect_t tClip = __xuiScaleRect(xuiInternalRectIntersect(tBox, tPart), pDraw->fScale);
	tBox = __xuiScaleRect(tBox, pDraw->fScale);
	if ( fRadius > 0 ) fRadius *= pDraw->fScale;
	if ( bClipped ) {
		tClip = xuiInternalRectIntersect(tClip, (xui_rect_t){tOld.iX, tOld.iY, tOld.iW, tOld.iH});
	}
	if ( tClip.fW <= 0 || tClip.fH <= 0 ) return XUI_OK;
	xgeClipSetPixels(__xuiXgePixelRect(tClip));
	xgeShapeRoundRectFillPx(__xuiXgeRect(tBox), xuiInternalBoxRadius(tBox, fRadius), iFill);
	if ( bClipped ) xgeClipSetPixels(tOld);
	else xgeClipClear();
	__xuiXgeDrawMarkDirty(pDraw);
	return XUI_OK;
}

int xuiInternalDrawCircleFill(xui_draw_context pDraw, float fX, float fY, float fRadius, uint32_t iColor)
{
	if ( !__xuiXgeDrawValid(pDraw) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	if ( fRadius <= 0.0f ) return XGE_OK;
	if ( XGE_COLOR_GET_A(iColor) == 0 ) {
		return XGE_OK;
	}

	xgeShapeCircleFillPx(fX * pDraw->fScale, fY * pDraw->fScale, fRadius * pDraw->fScale, iColor);
	__xuiXgeDrawMarkDirty(pDraw);
	return XGE_OK;
}

int xuiInternalDrawCircleStroke(xui_draw_context pDraw, float fX, float fY, float fRadius, float fWidth, uint32_t iColor)
{
	if ( !__xuiXgeDrawValid(pDraw) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	if ( fRadius <= 0.0f ) return XGE_OK;
	if ( fWidth <= 0.0f ) return XGE_OK;
	if ( XGE_COLOR_GET_A(iColor) == 0 ) {
		return XGE_OK;
	}

	xgeShapeCircleStrokePx(fX * pDraw->fScale, fY * pDraw->fScale, fRadius * pDraw->fScale, fWidth * pDraw->fScale, iColor);
	__xuiXgeDrawMarkDirty(pDraw);
	return XGE_OK;
}

#if XUI_ENABLE_CIRCULAR_PROGRESS || XUI_ENABLE_LOADING
int xuiInternalDrawArc(xui_draw_context draw, float x, float y, float radius, float start, float sweep, float width, uint32_t color)
{
	if ( !__xuiXgeDrawValid(draw) ) return XGE_ERROR_INVALID_ARGUMENT;
	if ( radius <= 0 || width <= 0 || !sweep || !XGE_COLOR_GET_A(color) ) return XGE_OK;
	float scale = draw->fScale;
	xgeShapeArcPx(x * scale, y * scale, radius * scale, start, start + sweep, width * scale, color);
	__xuiXgeDrawMarkDirty(draw);
	return XGE_OK;
}
#endif

#if XUI_ENABLE_CIRCULAR_PROGRESS || XUI_ENABLE_LOADING
int xuiInternalDrawPie(xui_draw_context draw, float x, float y, float radius, float start, float sweep, uint32_t color)
{
	if ( !__xuiXgeDrawValid(draw) ) return XGE_ERROR_INVALID_ARGUMENT;
	if ( radius <= 0 || !sweep || !XGE_COLOR_GET_A(color) ) return XGE_OK;
	float scale = draw->fScale;
	x *= scale;
	y *= scale;
	radius *= scale;
	if (sweep < 3.14159265f) {
		xgeShapePieFillPx(x, y, radius, radius, start, start + sweep, color);
	} else {
		/* The convex pie helper feathers both radii. A semicircle joining a
		 * stroke needs a hard diameter. Reflex sectors also need a fan whose
		 * origin is the actual centre, not the mean of the boundary vertices. */
		enum { chunk = 32 };
		xge_shape_vertex_t vertices[3 + 2 * chunk];
		uint32_t indices[9 * chunk];
		int count = (int)fminf(1024, ceilf(sweep * sqrtf(fmaxf(4, radius))));
		vertices[0] = (xge_shape_vertex_t){x, y, color};
		for (int base = 0; base < count; base += chunk) {
			int n = count - base > chunk ? chunk : count - base;
			for (int i = 0; i <= n; ++i) {
				float a = start + sweep * ((float)(base + i) / count);
				float dx = cosf(a), dy = sinf(a);
				uint32_t k = 1 + i * 2;
				vertices[k] = (xge_shape_vertex_t){x + radius * dx, y + radius * dy, color};
				vertices[k+1] = (xge_shape_vertex_t){x + (radius+1) * dx, y + (radius+1) * dy, 0};
				if (i == n) break;
				uint32_t tri[] = {0,k,k+2, k,k+1,k+2, k+1,k+3,k+2};
				memcpy(indices + i * 9, tri, sizeof(tri));
			}
			int rc = xgeShapeMeshFillPx(vertices, 3 + 2 * n, indices, 9 * n);
			if (rc != XGE_OK) return rc;
		}
	}
	__xuiXgeDrawMarkDirty(draw);
	return XGE_OK;
}
#endif

int xuiInternalDrawText(xui_draw_context pDraw, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags)
{
    return xuiInternalDrawTextSpans(pDraw,pTextItem,tRect,iColor,iFlags,NULL,0);
}

int xuiInternalDrawTextSpans(xui_draw_context pDraw, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags, const xui_text_paint_span_t* pSpans, int iSpanCount)
{

	xge_text_shape_desc_t tDesc;
	xge_glyph_run_t tRun;
	xge_text_paint_span_t sSmall[XUI_XGE_PAINT_SPAN_STACK_CAPACITY];
	xge_text_paint_span_t* pXgeSpans;
	xge_rect_t tOldClip;
	xge_rect_t tClip;
	int bOldClip = 0;
	int bClip = 0;
	int i;
	int iRet;
	int iTextWidth;
	int iTextHeight;
	float fTextX, fTextY;

    if(!__xuiXgeDrawValid(pDraw) || iSpanCount<0 || (iSpanCount>0 && !pSpans))return XGE_ERROR_INVALID_ARGUMENT;
    iRet=__xuiXgeTextDesc(pTextItem,&tDesc);if(iRet!=XGE_OK)return iRet;
    if(pTextItem->iFlags & XUI_TEXT_SHAPE_RANGE)return __xuiXgeTextRangeDraw(pDraw,pTextItem,tRect,iColor,iFlags,pSpans,iSpanCount);
    if(!tDesc.iTextSize || tRect.fW<=0 || tRect.fH<=0 || !XGE_COLOR_GET_A(iColor))return XGE_OK;
	if ( pDraw->fScale != 1.0f ) {
		iRet = __xuiFontAtScale(pTextItem->pFont, pDraw->fScale, &tDesc.pFont);
		if ( iRet != XUI_OK ) return iRet;
		tRect = __xuiScaleRect(tRect, pDraw->fScale);
	}
    /* Direction comes solely from the shared item, never from paint flags. */
    iFlags=(iFlags & ~XUI_TEXT_RTL) | ((pTextItem->iFlags & XUI_TEXT_SHAPE_RTL)?XUI_TEXT_RTL:0);
	pXgeSpans = sSmall;
	if ( iSpanCount > (int)(sizeof(sSmall) / sizeof(sSmall[0])) ) {
		pXgeSpans = (xge_text_paint_span_t*)xrtMalloc(sizeof(*pXgeSpans) * (size_t)iSpanCount);
		if ( pXgeSpans == NULL ) return XGE_ERROR_OUT_OF_MEMORY;
	}
	for ( i = 0; i < iSpanCount; i++ ) {
		pXgeSpans[i].iSize = sizeof(*pXgeSpans);
		pXgeSpans[i].iStart = pSpans[i].iStart;
		pXgeSpans[i].iEnd = pSpans[i].iEnd;
		pXgeSpans[i].iColor = pSpans[i].iColor;
	}
	memset(&tRun,0,sizeof(tRun));
	iRet = xgeTextShape(&tDesc, &tRun);
	if ( iRet == XGE_OK ) {
		iTextWidth = xuiInternalPixelCeil(tRun.fWidth);
		iTextHeight = xuiInternalPixelCeil(tRun.fHeight);
		if ( (iFlags & XUI_TEXT_CLIP) != 0 ) {
			tOldClip = xgeClipGet();
			bOldClip = tOldClip.fW > 0.0f && tOldClip.fH > 0.0f;
			tClip = __xuiXgeRect(tRect);
			if ( bOldClip ) {
				float fLeft = fmaxf(tClip.fX, tOldClip.fX);
				float fTop = fmaxf(tClip.fY, tOldClip.fY);
				float fRight = fminf(tClip.fX + tClip.fW, tOldClip.fX + tOldClip.fW);
				float fBottom = fminf(tClip.fY + tClip.fH, tOldClip.fY + tOldClip.fH);
				tClip.fX = fLeft;
				tClip.fY = fTop;
				tClip.fW = fRight - fLeft;
				tClip.fH = fBottom - fTop;
			}
			if ( tClip.fW > 0.0f && tClip.fH > 0.0f ) {
				xgeFlush();
				xgeClipSet(tClip);
				bClip = 1;
			}
		}
		/* XUI rectangles are integer half-open pixel bounds. Align the rasterized
		 * pixel extent, not the fractional logical advance: snapping a fractional
		 * origin afterwards can otherwise push the last glyph column outside the
		 * unchanged right or bottom clip edge. */
		fTextX = (float)tRect.fX + pTextItem->fDrawOffsetX * pDraw->fScale;
		fTextY = (float)tRect.fY;
		if ( (iFlags & XUI_TEXT_ALIGN_RIGHT) == XUI_TEXT_ALIGN_RIGHT )
			fTextX += (float)(tRect.fW - iTextWidth);
		else if ( iFlags & XUI_TEXT_ALIGN_CENTER )
			fTextX += (float)xuiInternalPixelFloor((float)(tRect.fW - iTextWidth) * 0.5f);
		if ( (iFlags & XUI_TEXT_ALIGN_BOTTOM) == XUI_TEXT_ALIGN_BOTTOM )
			fTextY += (float)(tRect.fH - iTextHeight);
		else if ( iFlags & XUI_TEXT_ALIGN_MIDDLE )
			fTextY += (float)xuiInternalPixelFloor((float)(tRect.fH - iTextHeight) * 0.5f);
		if ( (iFlags & XUI_TEXT_CLIP) == 0 || bClip ) {
			/* Match the existing clipped-text submission boundaries even
			 * when the caller's viewport clip needs no item-edge clip. */
			if ( (iFlags & XUI_TEXT_CLIP) == 0 ) xgeFlush();
			xgeGlyphRunDrawSpans(&tRun, fTextX, fTextY, iColor,
				XGE_DRAW_SCREEN_SPACE | (pTextItem->fDrawOffsetX!=0 ? XGE_DRAW_TEXT_SUBPIXEL_X : 0), pXgeSpans, iSpanCount);
			if ( iFlags & XUI_TEXT_UNDERLINE ) {
				xge_font_metrics_t metrics; int first = 0;
				if ( xgeFontGetMetrics(tDesc.pFont, &metrics) == XGE_OK ) {
					float baseline = fTextY + tRun.fAscent;
					while ( first < tRun.iGlyphCount ) {
						float width = 0;
						while ( first < tRun.iGlyphCount && !(tRun.pGlyphs[first].iFlags & XGE_GLYPH_POSITION_LINE_BREAK) ) width += tRun.pGlyphs[first++].fAdvanceX;
						xgeShapeLinePx(fTextX,baseline+metrics.fUnderlinePosition,fTextX+width,baseline+metrics.fUnderlinePosition,metrics.fUnderlineThickness,iColor);
						if ( first < tRun.iGlyphCount ) first++;
						baseline += tRun.fLineHeight;
					}
				}
			}
			if ( (iFlags & XUI_TEXT_CLIP) == 0 ) xgeFlush();
		}
		if ( bClip ) {
			xgeFlush();
			if ( bOldClip ) xgeClipSet(tOldClip);
			else xgeClipClear();
		}
		xgeGlyphRunFree(&tRun);
		__xuiXgeDrawMarkDirty(pDraw);
	}
	if ( pXgeSpans != sSmall ) xrtFree(pXgeSpans);
	return iRet;
}

int xuiInternalDrawClipGet(xui_draw_context pDraw, xui_rect_t* pRect, int* pHasClip)
{
	xge_rect_i_t tClip;

	if ( !__xuiXgeDrawValid(pDraw) || (pRect == NULL) || (pHasClip == NULL) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}

	tClip = xgeClipGetPixels();
	*pHasClip = ((tClip.iW > 0) && (tClip.iH > 0)) ? 1 : 0;
	pRect->fX = tClip.iX;
	pRect->fY = tClip.iY;
	pRect->fW = tClip.iW;
	pRect->fH = tClip.iH;
	if ( pDraw->fScale != 1.0f ) *pRect = __xuiScaleRect(*pRect, 1.0f / pDraw->fScale);
	return XGE_OK;
}

int xuiInternalDrawClipSet(xui_draw_context pDraw, xui_rect_t tRect)
{
	if ( !__xuiXgeDrawValid(pDraw) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}

	(void)xgeFlush();
	xgeClipSetPixels(__xuiXgePixelRect(__xuiScaleRect(tRect, pDraw->fScale)));
	return XGE_OK;
}

int xuiInternalDrawClipClear(xui_draw_context pDraw)
{
	if ( !__xuiXgeDrawValid(pDraw) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}

	(void)xgeFlush();
	xgeClipClear();
	return XGE_OK;
}

static uint32_t __xuiXgeInputModifiers(void)
{
	uint32_t iModifiers = 0u;
	if ( xgeKeyDown(XUI_XGE_KEY_LEFT_SHIFT) || xgeKeyDown(XUI_XGE_KEY_RIGHT_SHIFT) ) iModifiers |= XUI_MOD_SHIFT;
	if ( xgeKeyDown(XUI_XGE_KEY_LEFT_CONTROL) || xgeKeyDown(XUI_XGE_KEY_RIGHT_CONTROL) ) iModifiers |= XUI_MOD_CTRL;
	if ( xgeKeyDown(XUI_XGE_KEY_LEFT_ALT) || xgeKeyDown(XUI_XGE_KEY_RIGHT_ALT) ) iModifiers |= XUI_MOD_ALT;
	if ( xgeKeyDown(XUI_XGE_KEY_LEFT_SUPER) || xgeKeyDown(XUI_XGE_KEY_RIGHT_SUPER) ) iModifiers |= XUI_MOD_SUPER;
	return iModifiers;
}

static uint32_t __xuiXgeMapModifiers(uint32_t iModifiers)
{
	uint32_t iResult;

	iResult = 0u;
	if ( (iModifiers & XGE_KEY_MOD_SHIFT) != 0u ) iResult |= XUI_MOD_SHIFT;
	if ( (iModifiers & XGE_KEY_MOD_CTRL) != 0u ) iResult |= XUI_MOD_CTRL;
	if ( (iModifiers & XGE_KEY_MOD_ALT) != 0u ) iResult |= XUI_MOD_ALT;
	if ( (iModifiers & XGE_KEY_MOD_SUPER) != 0u ) iResult |= XUI_MOD_SUPER;
	return iResult;
}

static int __xuiXgeMapCursor(int iCursor)
{
	switch ( iCursor ) {
	case XUI_CURSOR_IBEAM: return XGE_CURSOR_IBEAM;
	case XUI_CURSOR_HAND: return XGE_CURSOR_HAND;
	case XUI_CURSOR_RESIZE_EW: return XGE_CURSOR_RESIZE_EW;
	case XUI_CURSOR_RESIZE_NS: return XGE_CURSOR_RESIZE_NS;
	case XUI_CURSOR_RESIZE_NESW: return XGE_CURSOR_RESIZE_NESW;
	case XUI_CURSOR_RESIZE_NWSE: return XGE_CURSOR_RESIZE_NWSE;
	case XUI_CURSOR_MOVE: return XGE_CURSOR_MOVE;
	case XUI_CURSOR_NOT_ALLOWED: return XGE_CURSOR_NOT_ALLOWED;
	case XUI_CURSOR_ARROW:
	default: return XGE_CURSOR_ARROW;
	}
}

static int __xuiXgeMapKey(int iKey)
{
	if ( iKey >= XGE_KEY_F1 && iKey <= XGE_KEY_F25 ) return XUI_KEY_F1 + (iKey - XGE_KEY_F1);
	switch ( iKey ) {
	case XGE_KEY_ESCAPE: return XUI_KEY_ESCAPE;
	/* Keep physical key identity in XGE; UI commands share Enter semantics. */
	case XGE_KEY_ENTER:
	case XGE_KEY_KP_ENTER: return XUI_KEY_ENTER;
	case XGE_KEY_TAB: return XUI_KEY_TAB;
	case XGE_KEY_BACKSPACE: return XUI_KEY_BACKSPACE;
	case XGE_KEY_INSERT: return XUI_KEY_INSERT;
	case XGE_KEY_DELETE: return XUI_KEY_DELETE;
	case XGE_KEY_RIGHT: return XUI_KEY_RIGHT;
	case XGE_KEY_LEFT: return XUI_KEY_LEFT;
	case XGE_KEY_DOWN: return XUI_KEY_DOWN;
	case XGE_KEY_UP: return XUI_KEY_UP;
	case XGE_KEY_PAGE_UP: return XUI_KEY_PAGE_UP;
	case XGE_KEY_PAGE_DOWN: return XUI_KEY_PAGE_DOWN;
	case XGE_KEY_HOME: return XUI_KEY_HOME;
	case XGE_KEY_END: return XUI_KEY_END;
	case XGE_KEY_MENU: return XUI_KEY_CONTEXT_MENU;
	default: break;
	}
	return (iKey >= 32 && iKey <= 126) ? iKey : 0;
}

typedef struct xui_xge_ime_ui_t {
	xui_context pContext;
	xui_widget pPopup;
	xui_widget pList;
	int iPageStart;
	int bSyncing;
	int bCanSelect;
} xui_xge_ime_ui_t;

#define XUI_XGE_IME_TEXT_WINDOW_BYTES (64 * 1024)

static xui_xge_ime_ui_t g_xuiXgeImeUi;
static char* g_xuiXgeImeSnapshotText;
static int g_xuiXgeImeSnapshotCapacity;

#ifdef _WIN32
/* XGE has one native input queue. The route belongs to its bound XUI context. */
typedef struct xui_xge_space_route_t {
	uint64_t iFocusOwner;
	int iScanCode;
	bool bHeld;
	uint32_t arrPending[2];
} xui_xge_space_route_t;

static xui_xge_space_route_t g_xuiXgeSpaceRoute;

static void __xuiXgeResetSpaceRoute(void)
{
	g_xuiXgeSpaceRoute = (xui_xge_space_route_t){0};
}

static bool __xuiXgeHasNativeScan(const xge_input_event_t* pEvent)
{
	return pEvent->iScanCode > 0 && !(pEvent->iFlags & XGE_INPUT_EVENT_FLAG_SYNTHETIC);
}

#if XUI_ENABLE_MENUBAR
/* Win32 scan codes have eight scan bits plus the extended-key bit. Track
 * held keys in queue order, not the end-of-frame snapshot from xgeKeyDown. */
static struct {
	uint8_t arrDown[0x200 / 8];
	unsigned int iDownCount;
	int iAltScan;
} g_xuiXgeBareAlt;

static void __xuiXgeResetBareAlt(void)
{
	memset(&g_xuiXgeBareAlt, 0, sizeof(g_xuiXgeBareAlt));
}

static bool __xuiXgeBareAlt(const xge_input_event_t* pEvent, uint32_t iModifiers)
{
	switch ( pEvent->iType ) {
	case XGE_EVENT_WINDOW_BLUR:
	case XGE_EVENT_WINDOW_FOCUS:
		__xuiXgeResetBareAlt();
		return false;
	case XGE_EVENT_MOUSE_DOWN:
	case XGE_EVENT_MOUSE_UP:
	case XGE_EVENT_MOUSE_WHEEL:
	case XGE_EVENT_MOUSE_CANCEL:
	case XGE_EVENT_TOUCH_BEGIN:
	case XGE_EVENT_TOUCH_END:
		g_xuiXgeBareAlt.iAltScan = 0;
		return false;
	case XGE_EVENT_KEY_DOWN:
	case XGE_EVENT_KEY_UP:
		break;
	default:
		return false;
	}

	int iScan = pEvent->iScanCode;
	if ( !__xuiXgeHasNativeScan(pEvent) || iScan >= 0x200 ) {
		g_xuiXgeBareAlt.iAltScan = 0;
		return false;
	}
	bool bAlt = pEvent->iKey == XGE_KEY_LEFT_ALT || pEvent->iKey == XGE_KEY_RIGHT_ALT;
	bool bArmed = bAlt && g_xuiXgeBareAlt.iAltScan == iScan;
	bool bDown = pEvent->iType == XGE_EVENT_KEY_DOWN;
	uint8_t* pByte = &g_xuiXgeBareAlt.arrDown[iScan / 8];
	uint8_t iBit = (uint8_t)(1u << (iScan % 8));
	if ( bDown ) {
		bool bRepeat = (pEvent->iFlags & XGE_INPUT_EVENT_FLAG_REPEAT) != 0u;
		if ( bAlt && iModifiers == XUI_MOD_ALT &&
		     (bRepeat ? bArmed : g_xuiXgeBareAlt.iDownCount == 0) ) {
			g_xuiXgeBareAlt.iAltScan = iScan;
		} else {
			g_xuiXgeBareAlt.iAltScan = 0;
		}
		if ( !(*pByte & iBit) ) {
			*pByte |= iBit;
			++g_xuiXgeBareAlt.iDownCount;
		}
		return false;
	}
	g_xuiXgeBareAlt.iAltScan = 0;
	if ( *pByte & iBit ) {
		*pByte &= (uint8_t)~iBit;
		--g_xuiXgeBareAlt.iDownCount;
	}
	return bArmed && iModifiers == 0u;
}
#endif

static bool __xuiXgeSpaceRepeat(const xge_input_event_t* pEvent)
{
	return (pEvent->iFlags & XGE_INPUT_EVENT_FLAG_REPEAT) != 0u;
}

static void __xuiXgeRememberSpace(const xge_input_event_t* pEvent, uint64_t iFocusOwner)
{
	uint32_t* pPending = &g_xuiXgeSpaceRoute.arrPending[__xuiXgeSpaceRepeat(pEvent)];
	g_xuiXgeSpaceRoute.iFocusOwner = iFocusOwner;
	g_xuiXgeSpaceRoute.iScanCode = pEvent->iScanCode;
	g_xuiXgeSpaceRoute.bHeld = true;
	if ( *pPending != UINT32_MAX ) ++*pPending;
}

static bool __xuiXgeConsumeSpaceText(const xge_input_event_t* pEvent, uint64_t iFocusOwner)
{
	if ( !__xuiXgeHasNativeScan(pEvent) ||
	     pEvent->iScanCode != g_xuiXgeSpaceRoute.iScanCode ) return false;
	uint32_t* pPending = &g_xuiXgeSpaceRoute.arrPending[__xuiXgeSpaceRepeat(pEvent)];
	if ( *pPending == 0 ) return false;
	--*pPending;
	/* Button activation may transfer focus on key-up, after key-down
	 * was consumed but before TranslateMessage's WM_CHAR is dispatched. */
	return pEvent->iCodepoint == ' ' && g_xuiXgeSpaceRoute.iFocusOwner != iFocusOwner;
}
#endif

static void __xuiXgeImeFocusChanged(xui_context context)
{
	if (g_xuiXgeImeTextContext == context)
		xgeInternalImeSetFocusOwner(context->iImeOwner);
}

static int __xuiXgeImeSnapshotReserve(int iCapacity)
{
	char* sNew;
	int iNewCapacity;

	if ( iCapacity <= g_xuiXgeImeSnapshotCapacity ) return XUI_OK;
	iNewCapacity = (g_xuiXgeImeSnapshotCapacity > 0) ?
		g_xuiXgeImeSnapshotCapacity : 4096;
	while ( iNewCapacity < iCapacity ) iNewCapacity *= 2;
	sNew = (char*)xrtRealloc(g_xuiXgeImeSnapshotText, (size_t)iNewCapacity);
	if ( sNew == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	g_xuiXgeImeSnapshotText = sNew;
	g_xuiXgeImeSnapshotCapacity = iNewCapacity;
	return XUI_OK;
}

static void __xuiXgeApplyInteractionPolicy(xui_context pContext)
{
	if ( (pContext == NULL) || pContext->bInteractionPolicyUserSet || pContext->bInteractionPolicyPlatformSet ) return;
#ifdef _WIN32
	{
		xui_interaction_policy_t tPolicy;
		UINT iLines = 0;
		UINT iHoverTime = 0;
		UINT iBlinkTime;

		memset(&tPolicy, 0, sizeof(tPolicy));
		tPolicy.iSize = sizeof(tPolicy);
		tPolicy.fDoubleClickSeconds = 0.50f;
		tPolicy.iDoubleClickWidth = 4;
		tPolicy.iDoubleClickHeight = 4;
		tPolicy.iDragWidth = 4;
		tPolicy.iDragHeight = 4;
		tPolicy.iWheelScrollLines = 3;
		tPolicy.fTooltipInitialDelay = 0.35f;
		tPolicy.fCaretBlinkSeconds = 0.53f;
		tPolicy.fDoubleClickSeconds = (float)GetDoubleClickTime() / 1000.0f;
		tPolicy.iDoubleClickWidth = GetSystemMetrics(SM_CXDOUBLECLK);
		tPolicy.iDoubleClickHeight = GetSystemMetrics(SM_CYDOUBLECLK);
		tPolicy.iDragWidth = GetSystemMetrics(SM_CXDRAG);
		tPolicy.iDragHeight = GetSystemMetrics(SM_CYDRAG);
		if ( SystemParametersInfoA(SPI_GETWHEELSCROLLLINES, 0, &iLines, 0) && (iLines != WHEEL_PAGESCROLL) ) {
			tPolicy.iWheelScrollLines = (iLines <= 100u) ? (int)iLines : 3;
		}
		if ( SystemParametersInfoA(SPI_GETMOUSEHOVERTIME, 0, &iHoverTime, 0) && (iHoverTime <= 60000u) ) {
			tPolicy.fTooltipInitialDelay = (float)iHoverTime / 1000.0f;
		}
		iBlinkTime = GetCaretBlinkTime();
		if ( iBlinkTime <= 10000u ) tPolicy.fCaretBlinkSeconds = (float)iBlinkTime / 1000.0f;
		pContext->tInteractionPolicy = tPolicy;
	}
#endif
	pContext->bInteractionPolicyPlatformSet = 1;
}

static void __xuiXgeImeTextWindow(int iLength, int iSelectionStart,
	int iSelectionEnd, int* pStart, int* pEnd, int* pLocalStart, int* pLocalEnd)
{
	int iSelectionLength;
	int iWindowStart;
	int iWindowEnd;
	int iBefore;

	if ( iSelectionStart < 0 ) iSelectionStart = 0;
	if ( iSelectionEnd < iSelectionStart ) iSelectionEnd = iSelectionStart;
	if ( iSelectionStart > iLength ) iSelectionStart = iLength;
	if ( iSelectionEnd > iLength ) iSelectionEnd = iLength;
	iSelectionLength = iSelectionEnd - iSelectionStart;
	if ( iLength <= XUI_XGE_IME_TEXT_WINDOW_BYTES ) {
		iWindowStart = 0;
		iWindowEnd = iLength;
	} else if ( iSelectionLength > XUI_XGE_IME_TEXT_WINDOW_BYTES ) {
		iWindowStart = iSelectionEnd - XUI_XGE_IME_TEXT_WINDOW_BYTES / 2;
		if ( iWindowStart < 0 ) iWindowStart = 0;
		iWindowEnd = iWindowStart + XUI_XGE_IME_TEXT_WINDOW_BYTES;
		if ( iWindowEnd > iLength ) {
			iWindowEnd = iLength;
			iWindowStart = iWindowEnd - XUI_XGE_IME_TEXT_WINDOW_BYTES;
		}
		iSelectionStart = iSelectionEnd;
	} else {
		iBefore = (XUI_XGE_IME_TEXT_WINDOW_BYTES - iSelectionLength) / 2;
		iWindowStart = iSelectionStart - iBefore;
		if ( iWindowStart < 0 ) iWindowStart = 0;
		iWindowEnd = iWindowStart + XUI_XGE_IME_TEXT_WINDOW_BYTES;
		if ( iWindowEnd > iLength ) {
			iWindowEnd = iLength;
			iWindowStart = iWindowEnd - XUI_XGE_IME_TEXT_WINDOW_BYTES;
		}
	}
	*pStart = iWindowStart;
	*pEnd = iWindowEnd;
	*pLocalStart = iSelectionStart - iWindowStart;
	*pLocalEnd = iSelectionEnd - iWindowStart;
	if ( *pLocalStart < 0 || *pLocalStart > iWindowEnd - iWindowStart ) {
		*pLocalStart = iSelectionEnd - iWindowStart;
	}
	if ( *pLocalEnd < *pLocalStart || *pLocalEnd > iWindowEnd - iWindowStart ) {
		*pLocalEnd = *pLocalStart;
	}
}

#if XUI_ENABLE_CODE_EDIT
static int __xuiXgeCodeDocumentBoundary(xui_code_document pDocument,
	int iOffset, int iLength, int bForward)
{
	char cByte;

	if ( iOffset <= 0 ) return 0;
	if ( iOffset >= iLength ) return iLength;
	while ( iOffset > 0 && iOffset < iLength &&
	        xuiCodeDocumentGetByte(pDocument, iOffset, &cByte) == XUI_OK &&
	        (((unsigned char)cByte & 0xC0u) == 0x80u) ) {
		iOffset += bForward ? 1 : -1;
	}
	return iOffset;
}


#endif
static int __xuiXgeTextBoundary(const char* sText, int iOffset, int iLength,
	int bForward)
{
	if ( sText == NULL || iOffset <= 0 ) return 0;
	if ( iOffset >= iLength ) return iLength;
	while ( iOffset > 0 && iOffset < iLength &&
	        (((unsigned char)sText[iOffset] & 0xC0u) == 0x80u) ) {
		iOffset += bForward ? 1 : -1;
	}
	return iOffset;
}

#if XUI_ENABLE_POPUP && XUI_ENABLE_LIST_VIEW
static void __xuiXgeImeCandidateSelected(xui_widget pWidget, int iIndex, void* pUser)
{
	xui_xge_ime_ui_t* pUi;
	int iCandidate;

	(void)pWidget;
	pUi = (xui_xge_ime_ui_t*)pUser;
	if ( pUi == NULL || pUi->bSyncing || !pUi->bCanSelect || iIndex < 0 ) return;
	iCandidate = pUi->iPageStart + iIndex;
	if ( xgeImeCandidateSelect(iCandidate) == XGE_OK ) {
		(void)xgeImeCandidateFinalize();
	}
}

static void __xuiXgeImeCandidateClose(xui_context pContext)
{
	if ( g_xuiXgeImeUi.pContext != pContext ) return;
	if ( g_xuiXgeImeUi.pPopup != NULL ) {
		(void)xuiPopupSetOpen(g_xuiXgeImeUi.pPopup, 0);
	}
}

static int __xuiXgeImeCandidateEnsure(xui_context pContext)
{
	xui_popup_desc_t tPopup;
	xui_list_view_desc_t tList;
	xui_widget pContent;
	xui_widget pFocus;
	int iRet;

	if ( pContext == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pFocus = xuiGetFocusWidget(pContext);
	if ( pFocus == NULL ) return XUI_ERROR_NOT_INITIALIZED;
	if ( g_xuiXgeImeUi.pContext == pContext &&
	     g_xuiXgeImeUi.pPopup != NULL && g_xuiXgeImeUi.pList != NULL ) return XUI_OK;
	if ( g_xuiXgeImeUi.pContext != NULL &&
	     g_xuiXgeImeUi.pContext != pContext &&
	     g_xuiXgeImeUi.pPopup != NULL ) {
		xuiWidgetDestroy(g_xuiXgeImeUi.pPopup);
	}
	memset(&g_xuiXgeImeUi, 0, sizeof(g_xuiXgeImeUi));
	g_xuiXgeImeUi.pContext = pContext;
	memset(&tPopup, 0, sizeof(tPopup));
	tPopup.iSize = sizeof(tPopup);
	tPopup.pOwner = pFocus;
	tPopup.fContentWidth = 280.0f;
	tPopup.fContentHeight = 28.0f;
	tPopup.fMaxHeight = 280.0f;
	tPopup.iAnchor = XUI_POPUP_ANCHOR_BOTTOM_LEFT;
	tPopup.iDirection = XUI_POPUP_DIRECTION_RIGHT_DOWN;
	tPopup.iOutsidePolicy = XUI_POPUP_OUTSIDE_IGNORE;
	tPopup.iOwnerPolicy = XUI_POPUP_OWNER_PASSTHROUGH;
	tPopup.iEscapePolicy = XUI_POPUP_ESCAPE_IGNORE;
	tPopup.iFocusPolicy = XUI_POPUP_FOCUS_NONE;
	tPopup.bConsumeInside = 1;
	tPopup.iScrollbarMode = XUI_SCROLLBAR_MODE_COMPACT;
	tPopup.fPadding = 0.0f;
	tPopup.fBorderWidth = 1.0f;
	tPopup.fShadowSize = 5.0f;
	tPopup.iPanelColor = XUI_COLOR_RGBA(248, 250, 252, 255);
	tPopup.iBorderColor = XUI_COLOR_RGBA(148, 163, 184, 255);
	tPopup.iShadowColor = XUI_COLOR_RGBA(15, 23, 42, 70);
	iRet = xuiPopupCreate(pContext, &g_xuiXgeImeUi.pPopup, &tPopup);
	if ( iRet != XUI_OK ) goto fail;
	pContent = xuiPopupGetContentWidget(g_xuiXgeImeUi.pPopup);
	if ( pContent == NULL ) {
		iRet = XUI_ERROR_NOT_INITIALIZED;
		goto fail;
	}
	memset(&tList, 0, sizeof(tList));
	tList.iSize = sizeof(tList);
	tList.pFont = xuiGetDefaultFont(pContext);
	tList.fItemHeight = 28.0f;
	tList.fPadding = 8.0f;
	tList.iSelectionMode = XUI_SELECTION_SINGLE;
	tList.iSelected = -1;
	tList.iScrollbarMode = XUI_SCROLLBAR_MODE_COMPACT;
	tList.iBackgroundColor = XUI_COLOR_RGBA(248, 250, 252, 255);
	tList.iBorderColor = XUI_COLOR_RGBA(0, 0, 0, 0);
	tList.iHoverColor = XUI_COLOR_RGBA(226, 232, 240, 255);
	tList.iSelectedColor = XUI_COLOR_RGBA(47, 128, 237, 255);
	tList.iTextColor = XUI_COLOR_RGBA(30, 41, 59, 255);
	iRet = xuiListViewCreate(pContext, &g_xuiXgeImeUi.pList, &tList);
	if ( iRet != XUI_OK ) goto fail;
	iRet = xuiWidgetAddChild(pContent, g_xuiXgeImeUi.pList);
	if ( iRet != XUI_OK ) goto fail;
	(void)xuiWidgetSetFocusable(g_xuiXgeImeUi.pList, 0);
	(void)xuiWidgetSetTabStop(g_xuiXgeImeUi.pList, 0);
	iRet = xuiListViewSetSelect(g_xuiXgeImeUi.pList,
		__xuiXgeImeCandidateSelected, &g_xuiXgeImeUi);
	if ( iRet != XUI_OK ) goto fail;
	return XUI_OK;

fail:
	if ( g_xuiXgeImeUi.pPopup != NULL ) {
		xuiWidgetDestroy(g_xuiXgeImeUi.pPopup);
	}
	memset(&g_xuiXgeImeUi, 0, sizeof(g_xuiXgeImeUi));
	return iRet;
}

static int __xuiXgeImeCandidateSync(xui_context pContext)
{
	xge_ime_candidate_info_t tInfo;
	xui_resource_group pGroup;
	xui_font pFont;
	xui_widget pFocus;
	xui_rect_t tAnchor;
	xui_vec2_t tMeasure;
	char** arrText;
	const char** arrItems;
	char* sCandidate;
	int iCandidateLength;
	int iFirst;
	int iCount;
	int iRows;
	int i;
	int iRet;
	float fWidth;

	if ( xgeImeGetMode() != XGE_IME_MODE_FULL ) {
		__xuiXgeImeCandidateClose(pContext);
		return XUI_OK;
	}
	memset(&tInfo, 0, sizeof(tInfo));
	tInfo.iSize = sizeof(tInfo);
	iRet = xgeImeCandidateGetInfo(&tInfo);
	if ( iRet != XGE_OK || !tInfo.bVisible || tInfo.iCount <= 0 ) {
		__xuiXgeImeCandidateClose(pContext);
		return (iRet == XGE_OK || iRet == XGE_ERROR_UNSUPPORTED) ? XUI_OK : iRet;
	}
	iRet = __xuiXgeImeCandidateEnsure(pContext);
	if ( iRet != XUI_OK ) return iRet;
	pFocus = xuiGetFocusWidget(pContext);
	if ( pFocus == NULL ) {
		__xuiXgeImeCandidateClose(pContext);
		return XUI_OK;
	}
	iFirst = tInfo.iPageStart;
	iCount = tInfo.iPageSize;
	if ( iFirst < 0 || iFirst >= tInfo.iCount ) iFirst = 0;
	if ( iCount <= 0 || iFirst + iCount > tInfo.iCount ) iCount = tInfo.iCount - iFirst;
	if ( iCount > 64 ) iCount = 64;
	arrText = (char**)xrtMalloc(sizeof(*arrText) * (size_t)iCount);
	arrItems = (const char**)xrtMalloc(sizeof(*arrItems) * (size_t)iCount);
	if ( arrText == NULL || arrItems == NULL ) {
		if ( arrText != NULL ) xrtFree(arrText);
		if ( arrItems != NULL ) xrtFree(arrItems);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	memset(arrText, 0, sizeof(*arrText) * (size_t)iCount);
	pGroup = xuiInternalContextGroup(pContext);
	pFont = xuiGetDefaultFont(pContext);
	fWidth = 180.0f;
	for ( i = 0; i < iCount; i++ ) {
		iCandidateLength = xgeImeCandidateGetText(iFirst + i, NULL, 0);
		if ( iCandidateLength < 0 ) iCandidateLength = 0;
		arrText[i] = (char*)xrtMalloc((size_t)iCandidateLength + 24u);
		if ( arrText[i] == NULL ) {
			iRet = XUI_ERROR_OUT_OF_MEMORY;
			goto cleanup;
		}
		sCandidate = arrText[i] + 16;
		(void)xgeImeCandidateGetText(iFirst + i, sCandidate, iCandidateLength + 1);
		snprintf(arrText[i], 16u, "%d  ", i + 1);
		memmove(arrText[i] + strlen(arrText[i]), sCandidate, (size_t)iCandidateLength + 1u);
		arrItems[i] = arrText[i];
		memset(&tMeasure, 0, sizeof(tMeasure));
		if ( pGroup != NULL && pFont != NULL &&
		     xuiInternalXgeTextMeasure(&(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=arrItems[i], .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT}, &tMeasure) == XUI_OK &&
		     tMeasure.fX + 28.0f > fWidth ) fWidth = tMeasure.fX + 28.0f;
	}
	if ( fWidth > 480.0f ) fWidth = 480.0f;
	iRows = (iCount < 10) ? iCount : 10;
	g_xuiXgeImeUi.bSyncing = 1;
	g_xuiXgeImeUi.iPageStart = iFirst;
	g_xuiXgeImeUi.bCanSelect = tInfo.bCanSelect;
	iRet = xuiListViewSetItems(g_xuiXgeImeUi.pList, arrItems, iCount);
	if ( iRet == XUI_OK ) {
		(void)xuiWidgetSetEnabled(g_xuiXgeImeUi.pList, tInfo.bCanSelect);
		(void)xuiListViewSetSelected(g_xuiXgeImeUi.pList,
			(tInfo.iSelection >= iFirst && tInfo.iSelection < iFirst + iCount) ?
			tInfo.iSelection - iFirst : -1);
		(void)xuiWidgetSetRect(g_xuiXgeImeUi.pList,
			(xui_rect_t){0.0f, 0.0f, fWidth, (float)iRows * 28.0f});
		(void)xuiPopupSetOwner(g_xuiXgeImeUi.pPopup, pFocus);
		(void)xuiPopupSetContentSize(g_xuiXgeImeUi.pPopup, fWidth, (float)iRows * 28.0f);
		tAnchor = xuiHasImeCandidateRect(pContext) ?
			xuiGetImeCandidateRect(pContext) : xuiWidgetGetWorldRect(pFocus);
		(void)xuiPopupSetAnchorRect(g_xuiXgeImeUi.pPopup, tAnchor);
		(void)xuiPopupSetOpen(g_xuiXgeImeUi.pPopup, 1);
	}
	g_xuiXgeImeUi.bSyncing = 0;

cleanup:
	for ( i = 0; i < iCount; i++ ) {
		if ( arrText[i] != NULL ) xrtFree(arrText[i]);
	}
	xrtFree(arrItems);
	xrtFree(arrText);
	return iRet;
}


#endif
static void __xuiXgeDetachIme(xui_context pContext)
{
	if ( g_xuiXgeImeTextContext == pContext ) {
#ifdef _WIN32
		__xuiXgeResetSpaceRoute();
#if XUI_ENABLE_MENUBAR
		__xuiXgeResetBareAlt();
#endif
#endif
		(void)xgeImeSetCandidatePresenterReady(0);
		(void)xgeImeSetTextClient(NULL);
		pContext->onImeFocusChanged = NULL;
		xgeInternalImeSetFocusOwner(0);
		g_xuiXgeImeTextContext = NULL;
	}
	if ( g_xuiXgeImeUi.pContext == pContext ) {
		memset(&g_xuiXgeImeUi, 0, sizeof(g_xuiXgeImeUi));
	}
	if ( g_xuiXgeInputTransform.pContext == pContext ) {
		memset(&g_xuiXgeInputTransform, 0, sizeof(g_xuiXgeInputTransform));
	}
	if ( g_xuiXgeDragContext == pContext ) {
		(void)xgeDragEventCallbackSet(NULL, NULL);
		g_xuiXgeDragContext = NULL;
        (void)__xuiXgeDragDataClear(pContext,XUI_OK);
	}
	if ( g_xuiXgeImeSnapshotText != NULL ) {
		xrtFree(g_xuiXgeImeSnapshotText);
		g_xuiXgeImeSnapshotText = NULL;
		g_xuiXgeImeSnapshotCapacity = 0;
	}
}

static int __xuiXgeImeTextSnapshot(void* pUser, xge_ime_text_snapshot_t* pSnapshot)
{
	xui_context pContext;
	xui_widget pFocus;
	xui_code_document pDocument;
#if XUI_ENABLE_CODE_EDIT
	xui_code_selection_model pSelection;
#endif
	const char* sText;
	int iDocumentLength;
	int iWindowStart;
	int iWindowEnd;
	int iLocalStart;
	int iLocalEnd;
	int iCopyLength;
	int iRet;
	int iStart;
	int iEnd;
	uint64_t iDocumentRevision = 0;
	uint64_t iOwner;

	(void)pUser;
	pContext = g_xuiXgeImeTextContext;
	if ( pContext == NULL || pSnapshot == NULL ) return XGE_ERROR_NOT_INITIALIZED;
	pDocument = NULL;
#if XUI_ENABLE_CODE_EDIT
	pSelection = NULL;
#endif
	pFocus = xuiGetFocusWidget(pContext);
	iOwner = pContext->iImeOwner;
	if ( pFocus == NULL || xuiWidgetGetImeMode(pFocus) == XUI_IME_DISABLED ) return XGE_ERROR_NOT_INITIALIZED;
	sText = "";
	iDocumentLength = 0;
	iWindowStart = 0;
	iWindowEnd = 0;
	iLocalStart = 0;
	iLocalEnd = 0;
	iStart = 0;
	iEnd = 0;
	if ( 0 ) {}
#if XUI_ENABLE_INPUT
	else if ( xuiWidgetIsType(pFocus, xuiInputGetType(pContext)) ) {
		sText = xuiInputGetText(pFocus);
		if ( xuiInputGetSelection(pFocus, &iStart, &iEnd) != XUI_OK ) return XGE_ERROR;
		iDocumentLength = (sText != NULL) ? (int)strlen(sText) : 0;
	}
#endif
#if XUI_ENABLE_TEXT_EDIT
	else if ( xuiWidgetIsType(pFocus, xuiTextEditGetType(pContext)) ) {
		sText = xuiTextEditGetText(pFocus);
		if ( xuiTextEditGetSelection(pFocus, &iStart, &iEnd) != XUI_OK ) return XGE_ERROR;
		iDocumentLength = (sText != NULL) ? (int)strlen(sText) : 0;
	}
#endif
#if XUI_ENABLE_CODE_EDIT
	else if ( xuiWidgetIsType(pFocus, xuiCodeEditGetType(pContext)) ) {
		pDocument = xuiCodeEditGetDocument(pFocus);
		pSelection = xuiCodeEditGetSelection(pFocus);
		if ( pDocument == NULL || pSelection == NULL ) return XGE_ERROR_NOT_INITIALIZED;
		if ( xuiCodeSelectionGetRange(pSelection, &iStart, &iEnd) != XUI_OK ) return XGE_ERROR;
		iDocumentLength = xuiCodeDocumentGetLength(pDocument);
		__xuiXgeImeTextWindow(iDocumentLength, iStart, iEnd,
			&iWindowStart, &iWindowEnd, &iLocalStart, &iLocalEnd);
		iWindowStart = __xuiXgeCodeDocumentBoundary(pDocument,
			iWindowStart, iDocumentLength, 1);
		iWindowEnd = __xuiXgeCodeDocumentBoundary(pDocument,
			iWindowEnd, iDocumentLength, 0);
		iLocalStart = iStart - iWindowStart;
		iLocalEnd = iEnd - iWindowStart;
		if ( iLocalStart < 0 || iLocalEnd > iWindowEnd - iWindowStart ) {
			iLocalStart = iEnd - iWindowStart;
			iLocalEnd = iLocalStart;
		}
		iCopyLength = iWindowEnd - iWindowStart;
		iRet = __xuiXgeImeSnapshotReserve(iCopyLength + 1);
		if ( iRet != XUI_OK ) return XGE_ERROR_OUT_OF_MEMORY;
		iRet = xuiCodeDocumentCopyRange(pDocument, iWindowStart, iWindowEnd,
			g_xuiXgeImeSnapshotText, g_xuiXgeImeSnapshotCapacity, NULL);
		if ( iRet != XUI_OK ) return XGE_ERROR;
		sText = g_xuiXgeImeSnapshotText;
	}
#endif
	#if XUI_ENABLE_DOCUMENT_EDITOR
	else if (xuiWidgetIsType(pFocus, xuiDocumentEditorGetType(pContext))) {
		iRet = xuiInternalDocumentImeText(pFocus, &sText, &iDocumentLength,
			&iStart, &iEnd, &iDocumentRevision);
		if (iRet != XUI_OK) return iRet == XUI_ERROR_OUT_OF_MEMORY ? XGE_ERROR_OUT_OF_MEMORY : XGE_ERROR_UNSUPPORTED;
	}
	#endif
	else {
		return XGE_ERROR_UNSUPPORTED;
	}
	if ( pDocument == NULL ) {
		__xuiXgeImeTextWindow(iDocumentLength, iStart, iEnd,
			&iWindowStart, &iWindowEnd, &iLocalStart, &iLocalEnd);
		if ( iWindowStart != 0 || iWindowEnd != iDocumentLength ) {
			iWindowStart = __xuiXgeTextBoundary(sText, iWindowStart, iDocumentLength, 0);
			iWindowEnd = __xuiXgeTextBoundary(sText, iWindowEnd, iDocumentLength, 1);
			iLocalStart = iStart - iWindowStart;
			iLocalEnd = iEnd - iWindowStart;
			if ( iLocalStart < 0 || iLocalEnd > iWindowEnd - iWindowStart ) {
				iLocalStart = iEnd - iWindowStart;
				iLocalEnd = iLocalStart;
			}
			iCopyLength = iWindowEnd - iWindowStart;
			iRet = __xuiXgeImeSnapshotReserve(iCopyLength + 1);
			if ( iRet != XUI_OK ) return XGE_ERROR_OUT_OF_MEMORY;
			if ( iCopyLength > 0 ) memcpy(g_xuiXgeImeSnapshotText,
				sText + iWindowStart, (size_t)iCopyLength);
			g_xuiXgeImeSnapshotText[iCopyLength] = '\0';
			sText = g_xuiXgeImeSnapshotText;
		}
	}
	memset(pSnapshot, 0, sizeof(*pSnapshot));
	pSnapshot->iSize = sizeof(*pSnapshot);
	pSnapshot->sText = (sText != NULL) ? sText : "";
	pSnapshot->iTextSize = iWindowEnd - iWindowStart;
	pSnapshot->iSelectionStart = iLocalStart;
	pSnapshot->iSelectionEnd = iLocalEnd;
	pSnapshot->iDocumentOffset = iWindowStart;
	pSnapshot->iDocumentSize = iDocumentLength;
#if XUI_ENABLE_CODE_EDIT
	pSnapshot->iRevision = (pDocument != NULL) ? xuiCodeDocumentGetVersion(pDocument) : 0u;
#endif
	if (iDocumentRevision) pSnapshot->iRevision = (uint32_t)iDocumentRevision;
	if (pContext->iImeOwner != iOwner || xuiGetFocusWidget(pContext) != pFocus)
		return XGE_ERROR_NOT_INITIALIZED;
	xgeInternalImeSetSnapshotOwner(iOwner);
	return XGE_OK;
}

#include "xui_xge_shape_paint.inl"

int xuiInternalXgeTextShape(const xui_text_item_t* pTextItem, xui_text_shape_t* pShape)
{
    xge_text_shape_desc_t tDesc;xge_glyph_run_t tRun={0};xui_text_cluster_t* pCluster;
    const char* sText;
    int i,iCount,iRet;
    if(!pShape)return XGE_ERROR_INVALID_ARGUMENT;
    memset(pShape,0,sizeof(*pShape));iRet=__xuiXgeTextDesc(pTextItem,&tDesc);if(iRet!=XGE_OK)return iRet;
    if(pTextItem->iFlags & XUI_TEXT_SHAPE_RANGE)return __xuiXgeTextRangeShape(pTextItem,pShape);
    sText=tDesc.sText;
    pShape->iSize=sizeof(*pShape);pShape->iFlags=pTextItem->iFlags;pShape->iTextSize=tDesc.iTextSize;
    iRet=xgeTextShape(&tDesc,&tRun);if(iRet!=XGE_OK)return iRet;
	pShape->fWidth = tRun.fWidth;
	pShape->fHeight = tRun.fHeight;
	pShape->fAscent = tRun.fAscent;
	pShape->fDescent = tRun.fDescent;
	pShape->fLineHeight = tRun.fLineHeight;
	iCount = 0;
	for ( i = 0; i < tRun.iGlyphCount; i++ ) {
		if ( i == 0 || tRun.pGlyphs[i].iCluster != tRun.pGlyphs[i - 1].iCluster ) iCount++;
	}
	if ( iCount > 0 ) {
		pShape->pClusters = (xui_text_cluster_t*)xrtCalloc((size_t)iCount, sizeof(*pShape->pClusters));
		if ( pShape->pClusters == NULL ) {
			xgeGlyphRunFree(&tRun);
			return XGE_ERROR_OUT_OF_MEMORY;
		}
	}
	pShape->iClusterCount = iCount;
	iCount = -1;
	for ( i = 0; i < tRun.iGlyphCount; i++ ) {
		xge_glyph_position_t* pGlyph = &tRun.pGlyphs[i];
		if ( i == 0 || pGlyph->iCluster != tRun.pGlyphs[i - 1].iCluster ) {
			iCount++;
			pCluster = &pShape->pClusters[iCount];
			pCluster->iSize = sizeof(*pCluster);
			pCluster->iTextStart = (int)pGlyph->iCluster;
			pCluster->iTextEnd = (int)pGlyph->iClusterEnd;
			/* XGE deliberately omits CR before LF. XUI caret clusters still
			 * cover the original CRLF bytes as one zero-width control. */
			if ((pGlyph->iFlags & XGE_GLYPH_POSITION_LINE_BREAK) && pCluster->iTextStart > 0 &&
				sText[pCluster->iTextStart] == '\n' && sText[pCluster->iTextStart - 1] == '\r')
				pCluster->iTextStart--;
			pCluster->fOffsetX = pGlyph->fOffsetX;
			pCluster->fOffsetY = pGlyph->fOffsetY;
		} else {
			pCluster = &pShape->pClusters[iCount];
			if ((int)pGlyph->iClusterEnd > pCluster->iTextEnd) pCluster->iTextEnd = (int)pGlyph->iClusterEnd;
		}
		pCluster->fAdvance += pGlyph->fAdvanceX;
		if ( (pGlyph->iFlags & XGE_GLYPH_POSITION_LINE_BREAK) != 0 ) pCluster->iFlags |= XUI_TEXT_CLUSTER_LINE_BREAK;
		if ( pGlyph->iItemKind == XGE_TEXT_ITEM_EMOJI ) pCluster->iFlags |= XUI_TEXT_CLUSTER_EMOJI;
	}
	if ( tRun.iCaretCount > 0 ) {
		pShape->pCarets = xrtCalloc((size_t)tRun.iCaretCount, sizeof(*pShape->pCarets));
		if ( !pShape->pCarets ) {
			xrtFree(pShape->pClusters); xgeGlyphRunFree(&tRun);
			memset(pShape, 0, sizeof(*pShape)); pShape->iSize = sizeof(*pShape);
			return XGE_ERROR_OUT_OF_MEMORY;
		}
		pShape->iCaretCount = tRun.iCaretCount;
		for ( i = 0; i < tRun.iCaretCount; i++ ) {
			pShape->pCarets[i].iSize = sizeof(*pShape->pCarets);
			pShape->pCarets[i].iTextOffset = (int)tRun.pCarets[i].iTextOffset;
			pShape->pCarets[i].fAdvance = tRun.pCarets[i].fAdvance;
		}
	}
	if((pTextItem->iFlags & XUI_TEXT_SHAPE_RETAIN_PAINT) && tRun.iGlyphCount){
		xui_xge_shape_paint* paint=xrtCalloc(1,sizeof(*paint));
		int retain=paint ? xuiFontAddRef(pTextItem->pFont):XUI_OK;
		if(!paint || retain!=XUI_OK){
			xrtFree(paint);xgeGlyphRunFree(&tRun);xuiTextShapeFree(pShape);
			return retain!=XUI_OK ? retain:XUI_ERROR_OUT_OF_MEMORY;
		}
		paint->run=tRun;paint->font=pTextItem->pFont;paint->iCreatorThread=xrtThreadCurrentId();
		pShape->pPaint=paint;pShape->paintFree=__xuiXgeShapePaintFree;
		pShape->paintFreeChecked=__xuiXgeShapePaintFreeChecked;
		pShape->pPaintOwnership=&__xuiXgeShapePaintOwnership;
		pShape->iPaintBytes=sizeof(*paint)+xgeGlyphRunRetainedBytes(&tRun);
		float scale = paint->font->tOwned.pGroup->fRenderScale;
		if ( scale != 1.0f ) {
			iRet = __xuiXgeScaledPaint(paint, &tDesc, scale);
			if ( iRet != XUI_OK ) {
				xuiTextShapeFree(pShape);
				return iRet;
			}
			pShape->iPaintBytes += sizeof(*paint->pixels) + xgeGlyphRunRetainedBytes(&paint->pixels->run);
		}
	}else xgeGlyphRunFree(&tRun);
	return XUI_OK;
}

#include "xui_xge_text_range.inl"

static int __xuiXgeBindImeTextClient(xui_context pContext)
{
	xge_ime_text_client_t tClient;
	xui_context previous = NULL;
	int iRet;

	if ( pContext == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( g_xuiXgeImeTextContext != pContext ) {
		if ( g_xuiXgeImeTextContext != NULL ) {
			xui_ime_composition_t cancel = {0};
			previous = g_xuiXgeImeTextContext;
			xuiInternalOperationEnter(previous);
			cancel.iSize = sizeof(cancel); cancel.sText = "";
			(void)xuiInputImeCompositionEx(previous, &cancel);
			xuiInternalInputInvalidateImeOwner(previous);
			previous->onImeFocusChanged = NULL;
			(void)xgeImeSetCandidatePresenterReady(0);
			(void)xuiInternalContextSetImeDetach(previous, NULL);
		}
#ifdef _WIN32
		__xuiXgeResetSpaceRoute();
#if XUI_ENABLE_MENUBAR
		__xuiXgeResetBareAlt();
#endif
#endif
		g_xuiXgeImeTextContext = pContext;
		pContext->onImeFocusChanged = __xuiXgeImeFocusChanged;
		xuiInternalInputInvalidateImeOwner(pContext);
		__xuiXgeImeFocusChanged(pContext);
		(void)xuiInternalContextSetImeDetach(pContext, __xuiXgeDetachIme);
		if (previous) xuiInternalOperationLeave(previous);
		if (xuiInternalContextDestroyPending(pContext)) return XUI_OK;
		memset(&tClient, 0, sizeof(tClient));
		tClient.iSize = sizeof(tClient);
		tClient.onSnapshot = __xuiXgeImeTextSnapshot;
		iRet = xgeImeSetTextClient(&tClient);
		if ( iRet != XGE_OK && iRet != XGE_ERROR_UNSUPPORTED && iRet != XGE_ERROR_NOT_INITIALIZED ) return iRet;
		iRet = xuiInternalInputSyncIme(pContext);
		if ( iRet != XUI_OK || xuiInternalContextDestroyPending(pContext) ) return iRet;
	}
#if XUI_ENABLE_POPUP && XUI_ENABLE_LIST_VIEW
	if ( xgeImeGetMode() == XGE_IME_MODE_FULL ) {
		iRet = __xuiXgeImeCandidateEnsure(pContext);
		(void)xgeImeSetCandidatePresenterReady(iRet == XUI_OK);
		if ( iRet != XUI_OK && iRet != XUI_ERROR_NOT_INITIALIZED ) return iRet;
	} else {
		(void)xgeImeSetCandidatePresenterReady(0);
	}

#endif
	return XUI_OK;
}

static int __xuiXgeImeComposition(xui_context context,
    const xui_ime_composition_t* composition)
{
#if XUI_ENABLE_DOCUMENT_EDITOR
    xui_widget focus = xuiGetFocusWidget(context);
    if (focus && xuiWidgetIsType(focus, xuiDocumentEditorGetType(context)))
        return xuiInternalInputImeEditTextComposition(context, composition);
#endif
    return xuiInputImeCompositionEx(context, composition);
}

static int __xuiXgePumpQueuedInput(xui_context pContext,
	xui_rect_t tWindowRect, xui_size_t tViewport)
{
	xge_input_event_t tInput;
	xui_ime_composition_t tComposition;
	uint32_t iModifiers;
	uint32_t iResult;
	int iX;
	int iY;
	int iMapped;
	int bUpdateCursor;
	int iRet;

	if ( pContext == NULL || tWindowRect.fW <= 0.0f || tWindowRect.fH <= 0.0f ||
	     tViewport.iW <= 0 || tViewport.iH <= 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiXgeApplyInteractionPolicy(pContext);
	iRet = __xuiXgeBindImeTextClient(pContext);
	if ( iRet != XUI_OK ) return iRet;
	if (xuiInternalContextDestroyPending(pContext)) return XUI_OK;
	iRet = xuiDispatchPendingEvents(pContext);
	if (iRet != XUI_OK || xuiInternalContextDestroyPending(pContext)) return iRet;
	iModifiers = __xuiXgeInputModifiers();
	iRet = xuiInputSetModifiers(pContext, iModifiers);
	if ( iRet != XUI_OK ) return iRet;
	memset(&tInput, 0, sizeof(tInput));
	while ( (iRet = xgeInputEventGet(&tInput)) > 0 ) {
		/* Copy provenance before callbacks can consume another engine event. */
		uint64_t owner = xgeInternalInputImeOwner();
		if ((tInput.iFlags & XGE_INPUT_EVENT_FLAG_NATIVE_IME) &&
			(tInput.iType == XGE_EVENT_IME_START || tInput.iType == XGE_EVENT_IME_UPDATE ||
			 tInput.iType == XGE_EVENT_IME_COMMIT || tInput.iType == XGE_EVENT_IME_END) &&
			(!owner || owner != pContext->iImeOwner)) continue;
		bUpdateCursor = 0;
		iModifiers = __xuiXgeMapModifiers(tInput.iModifiers);
		iRet = xuiInputSetModifiers(pContext, iModifiers);
		if ( iRet != XUI_OK ) return iRet;
		iX = xuiInternalPixelFloor((tInput.fX - (float)tWindowRect.fX) *
			(float)tViewport.iW / (float)tWindowRect.fW);
		iY = xuiInternalPixelFloor((tInput.fY - (float)tWindowRect.fY) *
			(float)tViewport.iH / (float)tWindowRect.fH);
#if defined(_WIN32) && XUI_ENABLE_MENUBAR
		if ( g_xuiXgeImeTextContext == pContext && __xuiXgeBareAlt(&tInput, iModifiers) ) {
			/* Route the gesture directly; do not synthesize a public Alt or F10 key. */
			iRet = xuiInternalMenuBarWin32BareAlt(pContext);
			if ( iRet != XUI_OK ) return iRet;
			if ( xuiInternalContextDestroyPending(pContext) ) return XUI_OK;
		}
#endif
		switch ( tInput.iType ) {
		case XGE_EVENT_MOUSE_MOVE:
			iRet = xuiInputPointerMove(pContext, iX, iY, tInput.iButtons);
			bUpdateCursor = 1;
			break;
		case XGE_EVENT_MOUSE_DOWN:
			iRet = xuiInputPointerDown(pContext, iX, iY, tInput.iButton, tInput.iButtons);
			bUpdateCursor = 1;
			break;
		case XGE_EVENT_MOUSE_UP:
			iRet = xuiInputPointerUp(pContext, iX, iY, tInput.iButton, tInput.iButtons);
			bUpdateCursor = 1;
			break;
		case XGE_EVENT_MOUSE_WHEEL:
			iRet = xuiInputPointerWheel(pContext, iX, iY, tInput.fDX, tInput.fDY, tInput.iButtons);
			bUpdateCursor = 1;
			break;
		case XGE_EVENT_MOUSE_LEAVE:
			iRet = xuiInputPointerLeave(pContext);
			break;
		case XGE_EVENT_MOUSE_CANCEL:
			iRet = xuiInputPointerCancelEx(pContext, XUI_POINTER_ID_MOUSE, XUI_POINTER_TYPE_MOUSE);
			break;
		case XGE_EVENT_WINDOW_BLUR:
#ifdef _WIN32
			if ( g_xuiXgeImeTextContext == pContext ) __xuiXgeResetSpaceRoute();
#endif
			memset(&tComposition, 0, sizeof(tComposition));
			tComposition.iSize = sizeof(tComposition);
			tComposition.sText = "";
			iRet = __xuiXgeImeComposition(pContext, &tComposition);
			xuiInternalInputInvalidateImeOwner(pContext);
			if (iRet == XUI_OK) iRet = xuiInputCancelAllPointers(pContext);
			if ( iRet == XUI_OK ) iRet = xuiInputPointerLeave(pContext);
			break;
		case XGE_EVENT_WINDOW_FOCUS:
			iRet = xuiInputSetModifiers(pContext, 0u);
			break;
		case XGE_EVENT_TOUCH_BEGIN:
			iRet = xuiInputPointerDownEx(pContext, tInput.iPointerId, XUI_POINTER_TYPE_TOUCH,
				iX, iY, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT);
			break;
		case XGE_EVENT_TOUCH_MOVE:
			iRet = xuiInputPointerMoveEx(pContext, tInput.iPointerId, XUI_POINTER_TYPE_TOUCH,
				iX, iY, XUI_POINTER_BUTTON_LEFT);
			break;
		case XGE_EVENT_TOUCH_END:
			iRet = xuiInputPointerUpEx(pContext, tInput.iPointerId, XUI_POINTER_TYPE_TOUCH,
				iX, iY, XUI_POINTER_BUTTON_LEFT, 0u);
			break;
		case XGE_EVENT_TOUCH_CANCEL:
			iRet = xuiInputPointerCancelEx(pContext, tInput.iPointerId, XUI_POINTER_TYPE_TOUCH);
			break;
		case XGE_EVENT_KEY_DOWN: {
			iMapped = __xuiXgeMapKey(tInput.iKey);
			if ( iMapped == 0 ) break;
#ifdef _WIN32
			const bool bNativeSpace = g_xuiXgeImeTextContext == pContext &&
				iMapped == XUI_KEY_SPACE && __xuiXgeHasNativeScan(&tInput);
			const uint64_t iFocusOwner = pContext->iImeOwner;
			if ( bNativeSpace ) {
				if ( !__xuiXgeSpaceRepeat(&tInput) ) {
					__xuiXgeResetSpaceRoute();
				} else if ( g_xuiXgeSpaceRoute.bHeld &&
				            g_xuiXgeSpaceRoute.iFocusOwner != iFocusOwner &&
				            g_xuiXgeSpaceRoute.iScanCode == tInput.iScanCode ) {
					__xuiXgeRememberSpace(&tInput, g_xuiXgeSpaceRoute.iFocusOwner);
					xgeInputConsumeKey(tInput.iKey);
					break;
				}
			}
#endif
			iResult = 0u;
			iRet = xuiInternalInputNativeKeyDown(pContext, iMapped, iModifiers,
				(tInput.iFlags & XGE_INPUT_EVENT_FLAG_REPEAT) != 0u, &iResult);
			if ( iRet != XUI_OK ) return iRet;
			if ( (iResult & XUI_INPUT_RESULT_CONSUMED) != 0u ) {
				xgeInputConsumeKey(tInput.iKey);
#ifdef _WIN32
				if ( bNativeSpace && (iModifiers & (XUI_MOD_CTRL | XUI_MOD_ALT | XUI_MOD_SUPER)) == 0u &&
				     g_xuiXgeImeTextContext == pContext )
					__xuiXgeRememberSpace(&tInput, iFocusOwner);
#endif
			}
			break;
		}
		case XGE_EVENT_KEY_UP:
			iMapped = __xuiXgeMapKey(tInput.iKey);
			if ( iMapped == 0 ) break;
#ifdef _WIN32
			/* Key-up may already have been queued when TranslateMessage posts the character. */
			if ( g_xuiXgeImeTextContext == pContext &&
			     iMapped == XUI_KEY_SPACE && __xuiXgeHasNativeScan(&tInput) &&
			     g_xuiXgeSpaceRoute.iScanCode == tInput.iScanCode )
				g_xuiXgeSpaceRoute.bHeld = false;
#endif
			iResult = 0u;
			iRet = xuiInputKeyUpEx(pContext, iMapped, iModifiers, &iResult);
			if ( iRet != XUI_OK ) return iRet;
			if ( (iResult & XUI_INPUT_RESULT_CONSUMED) != 0u ) xgeInputConsumeKey(tInput.iKey);
			break;
		case XGE_EVENT_TEXT:
#ifdef _WIN32
			if ( g_xuiXgeImeTextContext == pContext &&
			     __xuiXgeConsumeSpaceText(&tInput, pContext->iImeOwner) ) break;
#endif
			if ( (iModifiers & (XUI_MOD_CTRL | XUI_MOD_ALT)) != 0u ) break;
			iRet = xuiInputTextEx(pContext, tInput.iCodepoint, NULL);
			if ( iRet != XUI_OK ) return iRet;
			break;
		case XGE_EVENT_IME_START:
			memset(&tComposition, 0, sizeof(tComposition));
			tComposition.iSize = sizeof(tComposition);
			tComposition.sText = "";
			tComposition.bActive = 1;
			tComposition.bReplacementRange = tInput.bReplacementRange;
			tComposition.iReplacementStart = tInput.iReplacementStart;
			tComposition.iReplacementEnd = tInput.iReplacementEnd;
			tComposition.iAttribute = tInput.iAttribute;
			iRet = __xuiXgeImeComposition(pContext, &tComposition);
			break;
		case XGE_EVENT_IME_UPDATE:
			memset(&tComposition, 0, sizeof(tComposition));
			tComposition.iSize = sizeof(tComposition);
			tComposition.sText = (tInput.sText != NULL) ? tInput.sText : "";
			tComposition.iTextSize = tInput.iTextSize;
			tComposition.bActive = 1;
			tComposition.iCursor = tInput.iCursor;
			tComposition.iSelectionStart = tInput.iSelectStart;
			tComposition.iSelectionEnd = tInput.iSelectEnd;
			tComposition.bReplacementRange = tInput.bReplacementRange;
			tComposition.iReplacementStart = tInput.iReplacementStart;
			tComposition.iReplacementEnd = tInput.iReplacementEnd;
			tComposition.iAttribute = tInput.iAttribute;
			iRet = __xuiXgeImeComposition(pContext, &tComposition);
			break;
		case XGE_EVENT_IME_COMMIT:
			memset(&tComposition, 0, sizeof(tComposition));
			tComposition.iSize = sizeof(tComposition);
			tComposition.sText = (tInput.sText != NULL) ? tInput.sText : "";
			tComposition.iTextSize = tInput.iTextSize;
			tComposition.iCursor = tInput.iCursor;
			tComposition.iSelectionStart = tInput.iSelectStart;
			tComposition.iSelectionEnd = tInput.iSelectEnd;
			tComposition.bReplacementRange = tInput.bReplacementRange;
			tComposition.iReplacementStart = tInput.iReplacementStart;
			tComposition.iReplacementEnd = tInput.iReplacementEnd;
			tComposition.iAttribute = tInput.iAttribute;
			iRet = __xuiXgeImeComposition(pContext, &tComposition);
			break;
		case XGE_EVENT_IME_END:
			memset(&tComposition, 0, sizeof(tComposition));
			tComposition.iSize = sizeof(tComposition);
			tComposition.sText = "";
			iRet = __xuiXgeImeComposition(pContext, &tComposition);
			break;
		case XGE_EVENT_IME_CANDIDATE_START:
		case XGE_EVENT_IME_CANDIDATE_UPDATE:
#if XUI_ENABLE_POPUP && XUI_ENABLE_LIST_VIEW
			iRet = __xuiXgeImeCandidateSync(pContext);
			if ( iRet != XUI_OK ) return iRet;
#endif
			break;
		case XGE_EVENT_IME_CANDIDATE_END:
#if XUI_ENABLE_POPUP && XUI_ENABLE_LIST_VIEW
			__xuiXgeImeCandidateClose(pContext);
#endif
			break;
		default:
			break;
		}
		if ( iRet != XUI_OK ) return iRet;
		if ( tInput.iType == XGE_EVENT_MOUSE_LEAVE || tInput.iType == XGE_EVENT_MOUSE_CANCEL ||
			tInput.iType == XGE_EVENT_WINDOW_BLUR ) {
			(void)xgeSetCursor(XGE_CURSOR_ARROW);
		} else if ( bUpdateCursor != 0 ) {
			(void)xgeSetCursor(__xuiXgeMapCursor(xuiQueryCursor(pContext, iX, iY)));
		}
		iRet = xuiDispatchPendingEvents(pContext);
		if ( iRet != XUI_OK ) return iRet;
		if (xuiInternalContextDestroyPending(pContext)) return XUI_OK;
	}
	if ( iRet < 0 ) return iRet;
	iModifiers = __xuiXgeInputModifiers();
	iRet = xuiInputSetModifiers(pContext, iModifiers);
	if ( iRet != XUI_OK ) return iRet;
#if XUI_ENABLE_POPUP && XUI_ENABLE_LIST_VIEW
	/* TSF can publish the list before the corresponding preedit. Use the
	 * final local caret without refreshing the list or reopening the popup. */
	xui_widget popup = g_xuiXgeImeUi.pPopup;
	if ( g_xuiXgeImeUi.pContext == pContext && popup && !g_xuiXgeImeUi.bSyncing &&
	     xuiHasImeCandidateRect(pContext) && xuiPopupIsOpen(popup) &&
	     xuiPopupGetOwner(popup) == xuiGetFocusWidget(pContext) ) {
		iRet = xuiPopupSetAnchorRect(popup, xuiGetImeCandidateRect(pContext));
		if ( iRet != XUI_OK || xuiInternalContextDestroyPending(pContext) ) return iRet;
	}
#endif
	iRet = xgeImeRefreshTextClient();
	if ( iRet != XGE_OK && iRet != XGE_ERROR_UNSUPPORTED && iRet != XGE_ERROR_NOT_INITIALIZED ) return iRet;
	return XUI_OK;
}

XUI_API int xuiPumpKeyboard(xui_context pContext)
{
	return xuiPumpInput(pContext);
}

XUI_API int xuiPumpInputRect(xui_context context,xui_rect_t window)
{
    if(window.fW<=0 || window.fH<=0)return XUI_ERROR_INVALID_ARGUMENT;
    xui_call_scope_t scope={0};int status=xuiCallScopeBegin(context,&scope);if(status!=XUI_OK)return status;
    uint64_t uiThread=xgeInternalTransferThreadId(),current=xrtThreadCurrentId();
    /* Measuring text does not require a dispatch thread. Installing the
     * input back-link requires a native or initialized manual host. */
    if(uiThread && uiThread!=current){status=XUI_ERROR_BUSY;goto finish;}
    if(!uiThread){status=XUI_ERROR_NOT_INITIALIZED;goto finish;}
    xui_size_t viewport=xuiGetViewportSize(context);
    if(g_xuiXgeDragContext!=context){
        if(g_xuiXgeDragRevision==UINT64_MAX){status=XUI_ERROR_INVALID_STATE;goto finish;}
        status=__xuiXgeDragDataClear(context,XUI_OK);if(status!=XUI_OK)goto finish;
        if(context->bCloseRequested || context->bDestroyPending || context->bDestroying){status=XUI_ERROR_INVALID_STATE;goto finish;}
        status=xgeDragEventCallbackSetCheckedOwned(__xuiXgeDragEvent,context,NULL);if(status!=XGE_OK)goto finish;
        g_xuiXgeDragContext=context;++g_xuiXgeDragRevision;
    }
    g_xuiXgeInputTransform.pContext=context;g_xuiXgeInputTransform.tWindowRect=window;
    g_xuiXgeInputTransform.tViewport=viewport;g_xuiXgeInputTransform.bValid=1;
#if defined(_WIN32)
    /* A missing provider must not disable keyboard/mouse input. Diagnose
     * transitions only: this path also runs on every steady-state frame. */
    HWND hwnd=(HWND)xgePlatformNativeHandle();
    if(hwnd){
        static _Thread_local int lastBindStatus;
        int bound=xuiInternalNativeAccessibilityBindHost(context,hwnd,window,true);
        if(bound!=XUI_OK && bound!=lastBindStatus){
            char message[128];
            snprintf(message,sizeof(message),"XUI: UI Automation bind failed (HWND=%p, thread=%lu, status=%d)\n",
                (void*)hwnd,GetCurrentThreadId(),bound);
            OutputDebugStringA(message);
        }
        lastBindStatus=bound;
    }
#endif
    status=xuiInternalContextDestroyPending(context) ? XUI_OK:__xuiXgePumpQueuedInput(context,window,viewport);
finish:
    {xerror* first=xrtTakeError();status=xuiInternalCallScopeEndOutcome(&scope,status,&first);xrtSetErrorTake(first);}
    return status;
}

XUI_API int xuiPumpInput(xui_context pContext)
{
	int iFramebufferWidth;
	int iFramebufferHeight;

	if ( pContext == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iFramebufferWidth = xgeGetWidth();
	iFramebufferHeight = xgeGetHeight();
	if ( iFramebufferWidth <= 0 || iFramebufferHeight <= 0 ) return XUI_ERROR_NOT_INITIALIZED;
	return xuiPumpInputRect(pContext,
		(xui_rect_t){0.0f, 0.0f, (float)iFramebufferWidth, (float)iFramebufferHeight});
}

/* Compatibility entry points for existing C applications. */
int xuiInternalXgeReleaseGroup(void)
{return xgeInternalGraphicsOwnerRelease()==XGE_OK ? XUI_OK:XUI_ERROR_INVALID_STATE;}

static int __xuiXgeAcquireGroup(xui_resource_group* output)
{
    int admission=xgeInternalGraphicsOwnerAcquire();
    if(admission!=XGE_OK)return admission==XGE_ERROR_OUT_OF_MEMORY ? XUI_ERROR_OUT_OF_MEMORY:
        admission==XGE_ERROR_INVALID_STATE ? XUI_ERROR_INVALID_STATE:XUI_ERROR_BUSY;
    int result=xuiInternalGroupAllocate(output);
    if(result!=XUI_OK)(void)xgeInternalGraphicsOwnerRelease();
    return result;
}

int xuiCreateXge(xui_context* output)
{
    return xuiCreateXgeEx(NULL,output);
}

int xuiCreateXgeEx(const xui_context_desc_t* desc,xui_context* output)
{
    if(!output)return XUI_ERROR_INVALID_ARGUMENT;
    *output=NULL;
    xui_resource_group group=NULL;
    int result=__xuiXgeAcquireGroup(&group);
    if(result!=XUI_OK)return result;
    result=xuiInternalCreateXgeContext(group,desc,output);
    (void)xuiInternalGroupReleaseChecked(group);
    return result;
}

static xui_resource_group __xuiContextXgeGroup(xui_context context)
{
    xui_resource_group group=xuiInternalLiveGroup(context);
    return group && xuiInternalGroupCreator(group) ? group:NULL;
}

int xuiContextXgeLoadFont(xui_context context,xui_font* output,const char* path,float size,uint32_t flags)
{
    if(!output)return XUI_ERROR_INVALID_ARGUMENT;
    *output=NULL;
    return __xuiXgeFontLoadFile(__xuiContextXgeGroup(context),output,path,size,flags);
}

int xuiContextXgeCreateSurfaceRGBA(xui_context context,xui_surface* output,int width,int height,
    const void* pixels,int stride,uint32_t flags)
{
    if(!output)return XUI_ERROR_INVALID_ARGUMENT;
    *output=NULL;
    return xuiInternalXgeSurfaceCreateRGBA(__xuiContextXgeGroup(context),output,width,height,pixels,stride,flags);
}

int xuiContextXgeReadSurfaceRGBA(xui_context context,xui_surface surface,void* pixels,int stride)
{
    xui_resource_group group=__xuiContextXgeGroup(context);
    if(!group || !surface || xuiInternalSurfaceGroup(surface)!=group)return XUI_ERROR_INVALID_ARGUMENT;
    return xuiInternalXgeSurfaceReadRGBA(group,surface,pixels,stride);
}

int xuiContextXgeClearSurface(xui_context context,xui_surface target,uint32_t color)
{
    xui_resource_group group=__xuiContextXgeGroup(context);
    if(!group || (target && xuiInternalSurfaceGroup(target)!=group))return XUI_ERROR_INVALID_ARGUMENT;
    return xuiInternalXgeSurfaceClear(group,target,color);
}

int xuiContextXgeDrawSurface(xui_context context,xui_surface surface,xui_rect_t source,
    xui_rect_t destination,uint32_t color,uint32_t flags)
{
    xui_resource_group group=__xuiContextXgeGroup(context);
    if(!group || xuiInternalSurfaceGroup(surface)!=group){
        if(context && !xrtGetError()){
            xrtSetErrorInfo(XERR_ARGUMENT,"xui.surface",XUI_ERROR_INVALID_ARGUMENT,
                !group
                ? "xuiContextXgeDrawSurface failed with status -2: a live context is required."
                : "xuiContextXgeDrawSurface failed with status -2: the surface and context must share an XGE resource group.");
        }
        return XUI_ERROR_INVALID_ARGUMENT;
    }
    return __xuiXgeSurfaceDraw(surface,source,destination,color,flags);
}

#include "xui_xge_resources.inl"

int xuiInternalXgeLoadSvgIcon(xui_resource_group group,xui_surface* output,const char* path,
    const void* memory,int size,int width,int height)
{
#if XGE_ENABLE_SVG
    if(path)return __xuiXgeSurfaceLoadSvgFile(group,output,path,width,height,0);
    return __xuiXgeSurfaceLoadSvgMemory(group,output,memory,size,width,height,0);
#else
    (void)group;(void)output;(void)path;(void)memory;(void)size;(void)width;(void)height;
    return XUI_ERROR_UNSUPPORTED;
#endif
}

#endif
