#include "xui_test_recorder.h"

#include <limits.h>
#include "xui_internal.h"
#include "xui_unicode_core.h"
#include "xui_xge_features.h"
#include <string.h>

#define XUI_TEST_SURFACE_MAGIC 0x54535552u
#define XUI_TEST_DRAW_MAGIC 0x54445257u
#define XUI_TEST_FONT_MAGIC 0x54464f4eu


/* Hooks are borrowed for the lifetime of the test's resource group. They
 * never retain a Context. A surviving Surface/Font can seed the next Context. */
static _Thread_local xui_test_hooks recorders;

xui_test_hooks xuiTestGroupHooks(xui_resource_group group)
{
	for ( xui_test_hooks it = recorders; it; it = it->next )
		if ( it->group == group ) return it;
	return NULL;
}

static int finishRecording(xui_resource_group parent, void* payload)
{
	(void)parent;
	xui_test_hooks* slot = &recorders;
	while ( *slot ) {
		xui_test_hooks hooks = *slot;
		if ( xuiInternalResourcePayload(hooks->group) == payload ) {
			*slot = hooks->next;
			hooks->next = NULL;
			hooks->group = NULL;
			xui_callback_owner_t lifetime = hooks->lifetime;
			hooks->lifetime = (xui_callback_owner_t){0};
			if ( lifetime.onDrop && !lifetime.onDrop(lifetime.tReference.Data) )
				return XUI_ERROR_CALLBACK_FAILED;
			return XUI_OK;
		}
		slot = &hooks->next;
	}
	return XUI_ERROR_INVALID_STATE;
}

xui_test_hooks xuiTestContextHooks(xui_context context)
{
	return context ? xuiTestGroupHooks(xuiInternalContextGroup(context)) : NULL;
}

int xuiTestRecord(xui_context context, xui_test_hooks hooks)
{
	xui_resource_group group = xuiInternalContextGroup(context);
	if ( !group || !hooks ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( group == hooks->group ) return XUI_OK;
	if ( hooks->group || group->tResource.onFinalize ) return XUI_ERROR_INVALID_STATE;
	group->tResource.onFinalize = finishRecording;
	hooks->group = group;
	hooks->next = recorders;
	recorders = hooks;
	return XUI_OK;
}

int xuiTestCreate(xui_test_hooks hooks, const xui_context_desc_t* desc, xui_context* output)
{
	if ( !hooks || !output ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( hooks->group ) return xuiInternalCreateXgeContext(hooks->group, desc, output);
	int status = xuiCreateEx(desc, output);
	if ( status != XUI_OK ) return status;
	status = xuiTestRecord(*output, hooks);
	if ( status != XUI_OK ) {
		xuiDestroy(*output);
		*output = NULL;
	}
	return status;
}

/* Fault tests retain their recorder payload until the last real owner
 * drops. The lifetime hook belongs to the test and is never published. */
int xuiTestGroupCreate(xui_test_hooks hooks, const xui_callback_owner_t* lifetime, xui_resource_group* output)
{
	if ( !hooks || !output || !lifetime || !lifetime->onHold || !lifetime->onDrop )
		return XUI_ERROR_INVALID_ARGUMENT;
	*output = NULL;
	xui_context seed = NULL;
	int status = xuiTestCreate(hooks, NULL, &seed);
	if ( status != XUI_OK ) return status;
	if ( hooks->lifetime.onDrop || !lifetime->onHold(lifetime->tReference.Data) ) {
		xuiDestroy(seed);
		return XUI_ERROR_BUSY;
	}
	hooks->lifetime = *lifetime;
	status = xuiInternalGroupAddRef(hooks->group);
	if ( status == XUI_OK ) *output = hooks->group;
	xuiDestroy(seed);
	return status;
}

int xuiTestGroupContext(xui_resource_group group, const xui_context_desc_t* desc, xui_context* output)
{
	return xuiInternalCreateXgeContext(group, desc, output);
}

/* Tests can construct a retained font or target before the first window.
 * A temporary Context establishes the real XGE owner and drops immediately. */
static int prepareGroup(xui_test_hooks hooks, xui_context* seed)
{
	if ( !hooks ) return XUI_ERROR_INVALID_ARGUMENT;
	*seed = NULL;
	return hooks->group ? XUI_OK : xuiTestCreate(hooks, NULL, seed);
}

xui_test_hooks xuiTestActiveHooks(void)
{
	return recorders;
}

struct xui_surface_t {
	xui_owned_resource_t owned;
	xui_test_recorder_t* recorder;
	uint32_t iMagic;
	xui_surface_desc_t tDesc;
	uint32_t iGeneration;
	int iDrawCount;
	int iRectFillCount;
	int iTextDrawCount;
	int iClearCount;
	xui_rect_t tLastRect;
	xui_rect_t tLastSrc;
	xui_rect_t tLastDst;
	xui_rect_t tLastTextRect;
	uint32_t iLastColor;
	char sLastText[256];
	/* Mixed Document messages use distinct selection colors after theme fills. */
	uint32_t arrRectFillCountColors[32];
	int arrRectFillColorCounts[32];
	int arrRectFillLastOrders[32];
	xui_rect_t arrRectFillLastRects[32];
	uint32_t iLastTextColor;
	uint32_t iLastFlags;
	uint32_t iLastTextFlags;
};

static int finishSurface(xui_resource_group group, void* data)
{
	(void)group;
	xui_test_recorder_t* state = *(xui_test_recorder_t**)data;
	if ( state ) state->iSurfaceDestroyCount++;
	xui_test_hooks hooks = xuiTestGroupHooks(group);
	if ( hooks && hooks->onFinalizeSurface ) {
		xui_surface surface = (xui_surface)((xui_owned_resource_t*)data - 1);
		hooks->onFinalizeSurface(hooks, surface);
	}
	return XUI_OK;
}


struct xui_draw_context_t {
	xui_owned_draw_t owned;
	xui_test_recorder_t* recorder;
	uint32_t iMagic;
	xui_surface pTarget;
	xui_rect_t tClip;
	int bHasClip;
};

static int observeEnd(xui_test_hooks hooks, xui_draw_context draw)
{
	(void)draw;
	xui_test_recorder_t* state = hooks->pUser;
	int status = state->iFailNextDrawEnd;
	state->iFailNextDrawEnd = 0;
	return status;
}

static int finishDraw(xui_resource_group group, void* data)
{
	/* Cache cleanup can end an owned Draw independently of the initiating
	 * paint call. Count the actual finalizer once in both cases. */
	xui_test_hooks hooks = xuiTestGroupHooks(group);
	xui_draw_context draw = (xui_draw_context)((xui_owned_draw_t*)data - 1);
	return hooks && hooks->onEnd ? hooks->onEnd(hooks, draw) : XUI_OK;
}


struct xui_font_t {
	xui_owned_resource_t owned;
	xui_test_recorder_t* recorder;
	uint32_t iMagic;
	float fSize;
};

static int finishFont(xui_resource_group group, void* data)
{
	(void)group;
	xui_test_recorder_t* state = *(xui_test_recorder_t**)data;
	if ( state ) state->iFontDestroyCount++;
	return XUI_OK;
}


static int __xuiTestSurfaceValid(xui_surface pSurface)
{
	return (pSurface != NULL) && (pSurface->iMagic == XUI_TEST_SURFACE_MAGIC);
}

static int __xuiTestDrawValid(xui_draw_context pDraw)
{
	return (pDraw != NULL) && (pDraw->iMagic == XUI_TEST_DRAW_MAGIC) && __xuiTestSurfaceValid(pDraw->pTarget);
}

static int __xuiTestFontValid(xui_font pFont)
{
	return (pFont != NULL) && (pFont->iMagic == XUI_TEST_FONT_MAGIC);
}

static int __xuiTestClipboardSetText(xui_test_hooks hooks, const char* sText)
{
	xui_test_recorder_t* pState;

	if ( hooks == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState = (xui_test_recorder_t*)hooks->pUser;
	if ( pState == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( sText == NULL ) {
		sText = "";
	}
	strncpy(pState->sClipboard, sText, sizeof(pState->sClipboard) - 1u);
	pState->sClipboard[sizeof(pState->sClipboard) - 1u] = '\0';
	pState->iClipboardRichSize = 0u;
	pState->iClipboardDocumentSize = 0u;
	pState->iClipboardHtmlSize = 0u;
	pState->iClipboardPngSize = 0u;
	return XUI_OK;
}

static int __xuiTestClipboardGetText(xui_test_hooks hooks, char* sText, int iCapacity)
{
	xui_test_recorder_t* pState;
	int iLen;

	if ( hooks == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState = (xui_test_recorder_t*)hooks->pUser;
	if ( pState == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pState->onClipboardGetText != NULL ) {
		return pState->onClipboardGetText(hooks, sText, iCapacity);
	}
	if ( (sText != NULL) && (iCapacity > 0) ) {
		strncpy(sText, pState->sClipboard, (size_t)iCapacity - 1u);
		sText[iCapacity - 1] = '\0';
	}
	iLen = (int)strlen(pState->sClipboard);
	return iLen;
}

static int __xuiTestClipboardSetItems(xui_test_hooks hooks,
	const xui_clipboard_item_t* pItems, int iItemCount)
{
	xui_test_recorder_t* pState;
	int i;
	if ( hooks == NULL || pItems == NULL || iItemCount <= 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	pState = (xui_test_recorder_t*)hooks->pUser;
	if ( pState == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pState->sClipboard[0] = 0;
	pState->iClipboardRichSize = 0u;
	pState->iClipboardDocumentSize = 0u;
	pState->iClipboardHtmlSize = 0u;
	pState->iClipboardPngSize = 0u;
	for ( i = 0; i < iItemCount; i++ ) {
		if ( pItems[i].sFormat == NULL || (pItems[i].pData == NULL && pItems[i].iDataSize != 0u) )
			return XUI_ERROR_INVALID_ARGUMENT;
		if ( strcmp(pItems[i].sFormat, XUI_CLIPBOARD_FORMAT_TEXT_UTF8) == 0 ) {
			size_t iCopy = pItems[i].iDataSize;
			if ( iCopy >= sizeof(pState->sClipboard) ) iCopy = sizeof(pState->sClipboard) - 1u;
			if ( iCopy > 0u ) memcpy(pState->sClipboard, pItems[i].pData, iCopy);
			pState->sClipboard[iCopy] = 0;
		} else if ( strcmp(pItems[i].sFormat, XUI_CLIPBOARD_FORMAT_RICH_DOCUMENT) == 0 ) {
			if ( pItems[i].iDataSize > sizeof(pState->arrClipboardRich) ) return XUI_ERROR_BUFFER_TOO_SMALL;
			if ( pItems[i].iDataSize > 0u ) memcpy(pState->arrClipboardRich, pItems[i].pData, pItems[i].iDataSize);
			pState->iClipboardRichSize = pItems[i].iDataSize;
		} else if ( strcmp(pItems[i].sFormat, XUI_CLIPBOARD_FORMAT_DOCUMENT_FRAGMENT) == 0 ) {
			if ( pItems[i].iDataSize > sizeof(pState->arrClipboardDocument) ) return XUI_ERROR_BUFFER_TOO_SMALL;
			if ( pItems[i].iDataSize > 0u ) memcpy(pState->arrClipboardDocument, pItems[i].pData, pItems[i].iDataSize);
			pState->iClipboardDocumentSize = pItems[i].iDataSize;
		} else if ( strcmp(pItems[i].sFormat, XUI_CLIPBOARD_FORMAT_HTML) == 0 ) {
			if ( pItems[i].iDataSize > sizeof(pState->arrClipboardHtml) ) return XUI_ERROR_BUFFER_TOO_SMALL;
			if ( pItems[i].iDataSize > 0u ) memcpy(pState->arrClipboardHtml, pItems[i].pData, pItems[i].iDataSize);
			pState->iClipboardHtmlSize = pItems[i].iDataSize;
		} else if ( strcmp(pItems[i].sFormat, XUI_CLIPBOARD_FORMAT_IMAGE_PNG) == 0 ) {
			if ( pItems[i].iDataSize > sizeof(pState->arrClipboardPng) ) return XUI_ERROR_BUFFER_TOO_SMALL;
			if ( pItems[i].iDataSize > 0u ) memcpy(pState->arrClipboardPng, pItems[i].pData, pItems[i].iDataSize);
			pState->iClipboardPngSize = pItems[i].iDataSize;
		}
	}
	return XUI_OK;
}

static int __xuiTestClipboardGetData(xui_test_hooks hooks, const char* sFormat,
	void* pData, size_t iCapacity)
{
	xui_test_recorder_t* pState;
	const void* pSource;
	size_t iSize;
	if ( hooks == NULL || sFormat == NULL || (pData == NULL && iCapacity != 0u) ) return XUI_ERROR_INVALID_ARGUMENT;
	pState = (xui_test_recorder_t*)hooks->pUser;
	if ( pState == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( strcmp(sFormat, XUI_CLIPBOARD_FORMAT_TEXT_UTF8) == 0 ) {
		pSource = pState->sClipboard; iSize = strlen(pState->sClipboard);
	} else if ( strcmp(sFormat, XUI_CLIPBOARD_FORMAT_RICH_DOCUMENT) == 0 && pState->iClipboardRichSize > 0u ) {
		pSource = pState->arrClipboardRich; iSize = pState->iClipboardRichSize;
	} else if ( strcmp(sFormat, XUI_CLIPBOARD_FORMAT_DOCUMENT_FRAGMENT) == 0 && pState->iClipboardDocumentSize > 0u ) {
		pSource = pState->arrClipboardDocument; iSize = pState->iClipboardDocumentSize;
	} else if ( strcmp(sFormat, XUI_CLIPBOARD_FORMAT_HTML) == 0 && pState->iClipboardHtmlSize > 0u ) {
		pSource = pState->arrClipboardHtml; iSize = pState->iClipboardHtmlSize;
	} else if ( strcmp(sFormat, XUI_CLIPBOARD_FORMAT_IMAGE_PNG) == 0 && pState->iClipboardPngSize > 0u ) {
		pSource = pState->arrClipboardPng; iSize = pState->iClipboardPngSize;
	} else return XUI_ERROR_FILE_NOT_FOUND;
	if ( iSize > (size_t)INT_MAX ) return XUI_ERROR_BUFFER_TOO_SMALL;
	if ( pData != NULL && iCapacity > 0u ) memcpy(pData, pSource, iCapacity < iSize ? iCapacity : iSize);
	return (int)iSize;
}

static int __xuiTestImeGetEnabled(xui_test_hooks hooks)
{
	(void)hooks;
	return 0;
}

static int __xuiTestImeSetEnabled(xui_test_hooks hooks, int bEnabled)
{
	(void)hooks;
	(void)bEnabled;
	return XUI_OK;
}

static int __xuiTestImeSetCandidateRect(xui_test_hooks hooks, xui_rect_t tRect)
{
	(void)hooks;
	(void)tRect;
	return XUI_OK;
}

static int __xuiTestSurfaceCreate(xui_test_hooks hooks, xui_surface* ppSurface, const xui_surface_desc_t* pDesc)
{
	xui_surface pSurface;
	xui_test_recorder_t* pState;

	if ( (ppSurface == NULL) || (pDesc == NULL) || (pDesc->iWidth <= 0) || (pDesc->iHeight <= 0) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*ppSurface = NULL;
	pState = (hooks != NULL) ? (xui_test_recorder_t*)hooks->pUser : NULL;
	if ( (pState != NULL) && (pState->iFailNextSurfaceCreate != 0) ) {
		int iError = pState->iFailNextSurfaceCreate;
		pState->iFailNextSurfaceCreate = 0;
		return iError;
	}
	void* payload = NULL;
	xui_context seed;
	int status = prepareGroup(hooks, &seed);
	if ( status != XUI_OK ) return status;
	status = xuiSurfaceCreateOwned(hooks->group, sizeof(*pSurface) - sizeof(xui_owned_resource_t),
		finishSurface, &pSurface, &payload);
	if ( seed ) xuiDestroy(seed);
	if ( status != XUI_OK ) return status;
	pSurface->recorder = hooks->pUser;
	pSurface->iMagic = XUI_TEST_SURFACE_MAGIC;
	pSurface->tDesc = *pDesc;
	pSurface->iGeneration = 1;
	*ppSurface = pSurface;
	return XUI_OK;
}

static int __xuiTestSurfaceCreateRGBA(xui_test_hooks hooks, xui_surface* ppSurface, int iWidth, int iHeight, const void* pPixels, int iStride, uint32_t iFlags)
{
	xui_surface_desc_t tDesc;

	(void)pPixels;
	(void)iStride;
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iKind = XUI_SURFACE_KIND_TEXTURE;
	tDesc.iFormat = XUI_SURFACE_FORMAT_RGBA8;
	tDesc.iWidth = iWidth;
	tDesc.iHeight = iHeight;
	tDesc.iFlags = iFlags;
	return __xuiTestSurfaceCreate(hooks, ppSurface, &tDesc);
}

static int __xuiTestZstdDecompress(xui_test_hooks hooks, void* pOutput, int iOutputCapacity, const void* pInput, int iInputSize, int* pOutputSize)
{
	xui_test_recorder_t* pState;

	if ( (pOutput == NULL) || (iOutputCapacity <= 0) || (pInput == NULL) || (iInputSize <= 0) || (pOutputSize == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState = (xui_test_recorder_t*)hooks->pUser;
	if ( pState != NULL ) pState->iZstdDecompressCount++;
	memset(pOutput, 0, (size_t)iOutputCapacity);
	*pOutputSize = iOutputCapacity;
	return XUI_OK;
}

static int __xuiTestSurfaceLoadFile(xui_test_hooks hooks, xui_surface* ppSurface, const char* sPath, uint32_t iFlags)
{
	xui_test_recorder_t* pState;

	(void)sPath;
	pState = (xui_test_recorder_t*)hooks->pUser;
	if ( pState != NULL ) pState->iSurfaceLoadCount++;
	return __xuiTestSurfaceCreateRGBA(hooks, ppSurface, 8, 8, NULL, 0, iFlags);
}

static int __xuiTestSurfaceLoadMemory(xui_test_hooks hooks, xui_surface* ppSurface, const void* pData, int iSize, uint32_t iFlags)
{
	xui_test_recorder_t* pState;

	(void)pData;
	(void)iSize;
	pState = (xui_test_recorder_t*)hooks->pUser;
	if ( pState != NULL ) pState->iSurfaceLoadCount++;
	return __xuiTestSurfaceCreateRGBA(hooks, ppSurface, 8, 8, NULL, 0, iFlags);
}

static int __xuiTestSurfaceLoadSvgFile(xui_test_hooks hooks, xui_surface* ppSurface, const char* sPath, int iWidth, int iHeight, uint32_t iFlags)
{
	xui_test_recorder_t* pState;

	(void)sPath;
	pState = (xui_test_recorder_t*)hooks->pUser;
	if ( pState != NULL ) pState->iSvgSurfaceLoadCount++;
	return __xuiTestSurfaceCreateRGBA(hooks, ppSurface, iWidth, iHeight, NULL, 0, iFlags);
}

static int __xuiTestSurfaceLoadSvgMemory(xui_test_hooks hooks, xui_surface* ppSurface, const void* pData, int iSize, int iWidth, int iHeight, uint32_t iFlags)
{
	xui_test_recorder_t* pState;

	(void)pData;
	(void)iSize;
	pState = (xui_test_recorder_t*)hooks->pUser;
	if ( pState != NULL ) pState->iSvgSurfaceLoadCount++;
	return __xuiTestSurfaceCreateRGBA(hooks, ppSurface, iWidth, iHeight, NULL, 0, iFlags);
}

static int __xuiTestSurfaceUpdateRGBA(xui_test_hooks hooks, xui_surface pSurface, xui_rect_i_t tRect, const void* pPixels, int iStride)
{
	(void)hooks;
	(void)tRect;
	(void)pPixels;
	(void)iStride;
	if ( !__xuiTestSurfaceValid(pSurface) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSurface->iGeneration++;
	return XUI_OK;
}

static int __xuiTestSurfaceReadRGBA(xui_test_hooks hooks, xui_surface pSurface, void* pPixels, int iStride)
{
	(void)hooks;
	if ( !__xuiTestSurfaceValid(pSurface) || pPixels == NULL ||
		pSurface->tDesc.iWidth <= 0 || pSurface->tDesc.iHeight <= 0 ||
		pSurface->tDesc.iWidth > INT_MAX / 4 ||
		iStride < pSurface->tDesc.iWidth * 4 ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(pPixels, 0, (size_t)iStride * (size_t)pSurface->tDesc.iHeight);
	return XUI_OK;
}

static int __xuiTestSurfaceGetDesc(xui_test_hooks hooks, xui_surface pSurface, xui_surface_desc_t* pDesc)
{
	(void)hooks;
	if ( !__xuiTestSurfaceValid(pSurface) || (pDesc == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*pDesc = pSurface->tDesc;
	return XUI_OK;
}

static int __xuiTestSurfaceDraw(xui_test_hooks hooks, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags)
{
	(void)hooks;
	if ( !__xuiTestSurfaceValid(pSurface) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSurface->iDrawCount++;
	pSurface->tLastSrc = tSrc;
	pSurface->tLastDst = tDst;
	pSurface->iLastColor = iColor;
	pSurface->iLastFlags = iFlags;
	return XUI_OK;
}

static int __xuiTestSurfaceClear(xui_test_hooks hooks, xui_surface pTarget, uint32_t iColor)
{
	xui_test_recorder_t* pState;

	pState = (hooks != NULL) ? (xui_test_recorder_t*)hooks->pUser : NULL;
	if ( (pState != NULL) && pState->bSurfaceClearUnsupported ) return XUI_ERROR_UNSUPPORTED;
	if ( !__xuiTestSurfaceValid(pTarget) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pTarget->iClearCount++;
	pTarget->iLastColor = iColor;
	return XUI_OK;
}

static int __xuiTestSurfaceClearRect(xui_test_hooks hooks, xui_surface pTarget, xui_rect_t tRect, uint32_t iColor)
{
	(void)tRect;
	return __xuiTestSurfaceClear(hooks, pTarget, iColor);
}

static int __xuiTestSurfaceDrawTo(xui_test_hooks hooks, xui_surface pTarget, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags)
{
	(void)hooks;
	if ( !__xuiTestSurfaceValid(pTarget) || !__xuiTestSurfaceValid(pSurface) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pTarget->iDrawCount++;
	pTarget->tLastSrc = tSrc;
	pTarget->tLastDst = tDst;
	pTarget->iLastColor = iColor;
	pTarget->iLastFlags = iFlags;
	return XUI_OK;
}

static int __xuiTestSurfaceDrawQuad(xui_test_hooks hooks, xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags)
{
	(void)hooks;
	(void)pVertices;
	(void)iFlags;
	if ( !__xuiTestSurfaceValid(pSurface) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSurface->iDrawCount++;
	return XUI_OK;
}

static int __xuiTestSurfaceDrawQuadTo(xui_test_hooks hooks, xui_surface pTarget, xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags)
{
	(void)hooks;
	(void)pVertices;
	(void)iFlags;
	if ( !__xuiTestSurfaceValid(pTarget) || !__xuiTestSurfaceValid(pSurface) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pTarget->iDrawCount++;
	return XUI_OK;
}

static int __xuiTestSurfaceGetSampler(xui_test_hooks hooks, xui_surface pSurface, xui_surface_sampler_t* pSampler)
{
	(void)hooks;
	if ( !__xuiTestSurfaceValid(pSurface) || (pSampler == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSampler->iMinFilter = XUI_SURFACE_FILTER_NEAREST;
	pSampler->iMagFilter = XUI_SURFACE_FILTER_NEAREST;
	pSampler->iWrapS = XUI_SURFACE_WRAP_CLAMP;
	pSampler->iWrapT = XUI_SURFACE_WRAP_CLAMP;
	return XUI_OK;
}

static int __xuiTestSurfaceSetSampler(xui_test_hooks hooks, xui_surface pSurface, const xui_surface_sampler_t* pSampler)
{
	(void)hooks;
	(void)pSampler;
	return __xuiTestSurfaceValid(pSurface) ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
}

static int __xuiTestSurfaceGetGeneration(xui_test_hooks hooks, xui_surface pSurface, uint32_t* pGeneration)
{
	(void)hooks;
	if ( !__xuiTestSurfaceValid(pSurface) || (pGeneration == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*pGeneration = pSurface->iGeneration;
	return XUI_OK;
}

static void __xuiTestSurfaceDestroy(xui_test_hooks hooks, xui_surface pSurface)
{
	(void)hooks;
	if ( __xuiTestSurfaceValid(pSurface) ) (void)xuiSurfaceReleaseChecked(pSurface);
}

static int __xuiTestDrawBegin(xui_test_hooks hooks, xui_draw_context* ppDraw, xui_surface pTarget)
{
	xui_draw_context pDraw;

	(void)hooks;
	if ( (ppDraw == NULL) || !__xuiTestSurfaceValid(pTarget) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*ppDraw = NULL;
	void* payload = NULL;
	if ( !hooks || !hooks->group ) return XUI_ERROR_INVALID_STATE;
	int status = xuiDrawCreateOwnedEx(hooks->group, pTarget, sizeof(*pDraw) - sizeof(xui_owned_draw_t),
		finishDraw, NULL, &pDraw, &payload);
	if ( status != XUI_OK ) return status;
	pDraw->recorder = hooks->pUser;
	pDraw->iMagic = XUI_TEST_DRAW_MAGIC;
	pDraw->pTarget = pTarget;
	*ppDraw = pDraw;
	return XUI_OK;
}

static int __xuiTestDrawEnd(xui_test_hooks hooks, xui_draw_context pDraw)
{
	(void)hooks;
	if ( !__xuiTestDrawValid(pDraw) ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiDrawReleaseChecked(pDraw);
}

static int __xuiTestDrawClearRect(xui_test_hooks hooks, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	(void)hooks;
	(void)tRect;
	if ( !__xuiTestDrawValid(pDraw) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pDraw->pTarget->iClearCount++;
	pDraw->pTarget->iLastColor = iColor;
	return XUI_OK;
}

static int __xuiTestDrawSurface(xui_test_hooks hooks, xui_draw_context pDraw, xui_surface pSurface, xui_rect_t tSrc, xui_rect_t tDst, uint32_t iColor, uint32_t iFlags)
{
	(void)hooks;
	if ( !__xuiTestDrawValid(pDraw) || !__xuiTestSurfaceValid(pSurface) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pDraw->pTarget->iDrawCount++;
	pDraw->pTarget->tLastSrc = tSrc;
	pDraw->pTarget->tLastDst = tDst;
	pDraw->pTarget->iLastColor = iColor;
	pDraw->pTarget->iLastFlags = iFlags;
	return XUI_OK;
}

static int __xuiTestDrawSurfaceQuad(xui_test_hooks hooks, xui_draw_context pDraw, xui_surface pSurface, const xui_surface_vertex_t* pVertices, uint32_t iFlags)
{
	(void)hooks;
	(void)pVertices;
	(void)iFlags;
	if ( !__xuiTestDrawValid(pDraw) || !__xuiTestSurfaceValid(pSurface) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pDraw->pTarget->iDrawCount++;
	return XUI_OK;
}

static int __xuiTestDrawMeshTriangles(xui_test_hooks hooks, xui_draw_context pDraw, const xui_mesh_vertex_t* pVertices, int iVertexCount, const uint32_t* pIndices, int iIndexCount, uint32_t iFlags)
{
	xui_test_recorder_t* pState;

	(void)iFlags;
	if ( !__xuiTestDrawValid(pDraw) || (pVertices == NULL) || (iVertexCount <= 0) ||
	     (pIndices == NULL) || (iIndexCount <= 0) || ((iIndexCount % 3) != 0) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState = (xui_test_recorder_t*)hooks->pUser;
	if ( pState != NULL ) {
		pState->iMeshDrawCount++;
		pState->iLastMeshVertexCount = iVertexCount;
		pState->iLastMeshIndexCount = iIndexCount;
	}
	pDraw->pTarget->iDrawCount++;
	return XUI_OK;
}

static int __xuiTestDrawPath(xui_test_hooks hooks, xui_draw_context pDraw, const xui_path_command_t* pCommands, int iCommandCount, const xui_path_style_t* pStyle, float fTolerance)
{
	xui_test_recorder_t* pState;

	if ( !__xuiTestDrawValid(pDraw) || (pCommands == NULL) || (iCommandCount <= 0) ||
	     (pStyle == NULL) || (pStyle->iSize < sizeof(*pStyle)) || (fTolerance <= 0.0f) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState = (xui_test_recorder_t*)hooks->pUser;
	if ( pState != NULL ) {
		pState->iPathDrawCount++;
		pState->iLastPathCommandCount = iCommandCount;
	}
	pDraw->pTarget->iDrawCount++;
	return XUI_OK;
}

static int __xuiTestDrawSvgPath(xui_test_hooks hooks, xui_draw_context pDraw, const char* sPath, xui_rect_t tViewBox, xui_rect_t tTarget, const xui_path_style_t* pStyle, float fTolerance)
{
	xui_test_recorder_t* pState;

	if ( !__xuiTestDrawValid(pDraw) || (sPath == NULL) || (sPath[0] == '\0') ||
	     (tViewBox.fW <= 0.0f) || (tViewBox.fH <= 0.0f) ||
	     (tTarget.fW <= 0.0f) || (tTarget.fH <= 0.0f) ||
	     (pStyle == NULL) || (pStyle->iSize < sizeof(*pStyle)) || (fTolerance <= 0.0f) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pState = (xui_test_recorder_t*)hooks->pUser;
	if ( pState != NULL ) pState->iSvgPathDrawCount++;
	pDraw->pTarget->iDrawCount++;
	pDraw->pTarget->tLastDst = tTarget;
	pDraw->pTarget->iLastColor = pStyle->iFillColor;
	return XUI_OK;
}

static int __xuiTestDrawClipGet(xui_test_hooks hooks, xui_draw_context pDraw, xui_rect_t* pRect, int* pHasClip)
{
	xui_test_recorder_t* pState;
	if ( !__xuiTestDrawValid(pDraw) || (pRect == NULL) || (pHasClip == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pState = (xui_test_recorder_t*)hooks->pUser;
	if ( pState != NULL ) pState->iDrawClipGetCount++;
	*pRect = pDraw->tClip;
	*pHasClip = pDraw->bHasClip;
	return XUI_OK;
}

static int __xuiTestDrawClipSet(xui_test_hooks hooks, xui_draw_context pDraw, xui_rect_t tRect)
{
	xui_test_recorder_t* pState;
	if ( !__xuiTestDrawValid(pDraw) || (tRect.fW < 0.0f) || (tRect.fH < 0.0f) ) return XUI_ERROR_INVALID_ARGUMENT;
	pState = (xui_test_recorder_t*)hooks->pUser;
	pDraw->tClip = tRect;
	pDraw->bHasClip = 1;
	if ( pState != NULL ) {
		pState->iDrawClipSetCount++;
		pState->tLastDrawClip = tRect;
		pState->bLastDrawClipActive = 1;
	}
	return XUI_OK;
}

static int __xuiTestDrawClipClear(xui_test_hooks hooks, xui_draw_context pDraw)
{
	xui_test_recorder_t* pState;
	if ( !__xuiTestDrawValid(pDraw) ) return XUI_ERROR_INVALID_ARGUMENT;
	pState = (xui_test_recorder_t*)hooks->pUser;
	memset(&pDraw->tClip, 0, sizeof(pDraw->tClip));
	pDraw->bHasClip = 0;
	if ( pState != NULL ) {
		pState->iDrawClipClearCount++;
		pState->bLastDrawClipActive = 0;
	}
	return XUI_OK;
}

static int __xuiTestDrawRectFill(xui_test_hooks hooks, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	int iSlot;

	(void)hooks;
	if ( !__xuiTestDrawValid(pDraw) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pDraw->pTarget->iDrawCount++;
	pDraw->pTarget->iRectFillCount++;
	for ( iSlot = 0; iSlot < (int)(sizeof(pDraw->pTarget->arrRectFillCountColors) / sizeof(pDraw->pTarget->arrRectFillCountColors[0])); iSlot++ ) {
		if ( pDraw->pTarget->arrRectFillCountColors[iSlot] == iColor ) {
			pDraw->pTarget->arrRectFillColorCounts[iSlot]++;
			pDraw->pTarget->arrRectFillLastOrders[iSlot] = pDraw->pTarget->iRectFillCount;
			pDraw->pTarget->arrRectFillLastRects[iSlot] = tRect;
			break;
		}
		if ( pDraw->pTarget->arrRectFillCountColors[iSlot] == 0u ) {
			pDraw->pTarget->arrRectFillCountColors[iSlot] = iColor;
			pDraw->pTarget->arrRectFillColorCounts[iSlot] = 1;
			pDraw->pTarget->arrRectFillLastOrders[iSlot] = pDraw->pTarget->iRectFillCount;
			pDraw->pTarget->arrRectFillLastRects[iSlot] = tRect;
			break;
		}
	}
	pDraw->pTarget->tLastRect = tRect;
	pDraw->pTarget->iLastColor = iColor;
	return XUI_OK;
}

static int __xuiTestDrawPoint(xui_test_hooks hooks, xui_draw_context pDraw, float fX, float fY, float fSize, uint32_t iColor)
{
	xui_test_recorder_t* pState = (hooks != NULL) ? (xui_test_recorder_t*)hooks->pUser : NULL;
	if ( pState != NULL ) {
		pState->fLastPointX = fX;
		pState->fLastPointY = fY;
	}
	(void)fSize;
	return __xuiTestDrawRectFill(hooks, pDraw, (xui_rect_t){0.0f, 0.0f, 1.0f, 1.0f}, iColor);
}

static int __xuiTestDrawLine(xui_test_hooks hooks, xui_draw_context pDraw, float fX0, float fY0, float fX1, float fY1, float fWidth, uint32_t iColor)
{
	(void)fX0;
	(void)fY0;
	(void)fX1;
	(void)fY1;
	(void)fWidth;
	return __xuiTestDrawPoint(hooks, pDraw, 0.0f, 0.0f, 1.0f, iColor);
}

static int __xuiTestDrawTriangleFill(xui_test_hooks hooks, xui_draw_context pDraw, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, uint32_t iColor)
{
	(void)tA;
	(void)tB;
	(void)tC;
	return __xuiTestDrawPoint(hooks, pDraw, 0.0f, 0.0f, 1.0f, iColor);
}

static int __xuiTestDrawTriangleStroke(xui_test_hooks hooks, xui_draw_context pDraw, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, float fWidth, uint32_t iColor)
{
	(void)fWidth;
	return __xuiTestDrawTriangleFill(hooks, pDraw, tA, tB, tC, iColor);
}

static int __xuiTestDrawRectStroke(xui_test_hooks hooks, xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	(void)fWidth;
	return __xuiTestDrawRectFill(hooks, pDraw, tRect, iColor);
}

static int __xuiTestDrawCircleFill(xui_test_hooks hooks, xui_draw_context pDraw, float fX, float fY, float fRadius, uint32_t iColor)
{
	(void)fX;
	(void)fY;
	(void)fRadius;
	return __xuiTestDrawPoint(hooks, pDraw, 0.0f, 0.0f, 1.0f, iColor);
}

static int __xuiTestDrawCircleStroke(xui_test_hooks hooks, xui_draw_context pDraw, float fX, float fY, float fRadius, float fWidth, uint32_t iColor)
{
	(void)fWidth;
	return __xuiTestDrawCircleFill(hooks, pDraw, fX, fY, fRadius, iColor);
}



static int __xuiTestDrawText(xui_test_hooks hooks, xui_draw_context pDraw, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags)
{
    xui_font pFont = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->pFont : NULL;
    const char* sText = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->sText : NULL;

	if ( !__xuiTestDrawValid(pDraw) || !__xuiTestFontValid(pFont) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( hooks != NULL && hooks->pUser != NULL ) {
		((xui_test_recorder_t*)hooks->pUser)->iLastTextDrawItemFlags = pTextItem->iFlags;
		((xui_test_recorder_t*)hooks->pUser)->iLastTextDrawSize = pTextItem->iTextSize;
	}
	pDraw->pTarget->iDrawCount++;
	pDraw->pTarget->iTextDrawCount++;
	pDraw->pTarget->tLastTextRect = tRect;
	pDraw->pTarget->iLastTextColor = iColor;
	pDraw->pTarget->iLastTextFlags = iFlags;
	if ( sText != NULL ) {
		strncpy(pDraw->pTarget->sLastText, sText, sizeof(pDraw->pTarget->sLastText) - 1u);
		pDraw->pTarget->sLastText[sizeof(pDraw->pTarget->sLastText) - 1u] = '\0';
	} else {
		pDraw->pTarget->sLastText[0] = '\0';
	}
	return XUI_OK;
}

static int __xuiTestShapeRectFill(xui_test_hooks hooks, xui_surface pTarget, xui_rect_t tRect, uint32_t iColor)
{
	int iSlot;

	(void)hooks;
	if ( !__xuiTestSurfaceValid(pTarget) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pTarget->iDrawCount++;
	pTarget->iRectFillCount++;
	for ( iSlot = 0; iSlot < (int)(sizeof(pTarget->arrRectFillCountColors) / sizeof(pTarget->arrRectFillCountColors[0])); iSlot++ ) {
		if ( pTarget->arrRectFillCountColors[iSlot] == iColor ) {
			pTarget->arrRectFillColorCounts[iSlot]++;
			pTarget->arrRectFillLastOrders[iSlot] = pTarget->iRectFillCount;
			pTarget->arrRectFillLastRects[iSlot] = tRect;
			break;
		}
		if ( pTarget->arrRectFillCountColors[iSlot] == 0u ) {
			pTarget->arrRectFillCountColors[iSlot] = iColor;
			pTarget->arrRectFillColorCounts[iSlot] = 1;
			pTarget->arrRectFillLastOrders[iSlot] = pTarget->iRectFillCount;
			pTarget->arrRectFillLastRects[iSlot] = tRect;
			break;
		}
	}
	pTarget->tLastRect = tRect;
	pTarget->iLastColor = iColor;
	return XUI_OK;
}

static int __xuiTestShapePoint(xui_test_hooks hooks, xui_surface pTarget, float fX, float fY, float fSize, uint32_t iColor)
{
	(void)fX;
	(void)fY;
	(void)fSize;
	return __xuiTestShapeRectFill(hooks, pTarget, (xui_rect_t){0.0f, 0.0f, 1.0f, 1.0f}, iColor);
}

static int __xuiTestShapeLine(xui_test_hooks hooks, xui_surface pTarget, float fX0, float fY0, float fX1, float fY1, float fWidth, uint32_t iColor)
{
	(void)fX0;
	(void)fY0;
	(void)fX1;
	(void)fY1;
	(void)fWidth;
	return __xuiTestShapePoint(hooks, pTarget, 0.0f, 0.0f, 1.0f, iColor);
}

static int __xuiTestShapeTriangleFill(xui_test_hooks hooks, xui_surface pTarget, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, uint32_t iColor)
{
	(void)tA;
	(void)tB;
	(void)tC;
	return __xuiTestShapePoint(hooks, pTarget, 0.0f, 0.0f, 1.0f, iColor);
}

static int __xuiTestShapeTriangleStroke(xui_test_hooks hooks, xui_surface pTarget, xui_vec2_t tA, xui_vec2_t tB, xui_vec2_t tC, float fWidth, uint32_t iColor)
{
	(void)fWidth;
	return __xuiTestShapeTriangleFill(hooks, pTarget, tA, tB, tC, iColor);
}

static int __xuiTestShapeRectStroke(xui_test_hooks hooks, xui_surface pTarget, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	(void)fWidth;
	return __xuiTestShapeRectFill(hooks, pTarget, tRect, iColor);
}

static int __xuiTestShapeCircleFill(xui_test_hooks hooks, xui_surface pTarget, float fX, float fY, float fRadius, uint32_t iColor)
{
	(void)fX;
	(void)fY;
	(void)fRadius;
	return __xuiTestShapePoint(hooks, pTarget, 0.0f, 0.0f, 1.0f, iColor);
}

static int __xuiTestShapeCircleStroke(xui_test_hooks hooks, xui_surface pTarget, float fX, float fY, float fRadius, float fWidth, uint32_t iColor)
{
	(void)fWidth;
	return __xuiTestShapeCircleFill(hooks, pTarget, fX, fY, fRadius, iColor);
}



static int __xuiTestFontLoadFile(xui_test_hooks hooks, xui_font* ppFont, const char* sPath, float fSize, uint32_t iFlags)
{
	xui_font pFont;

	(void)hooks;
	(void)sPath;
	(void)iFlags;
	if ( ppFont == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*ppFont = NULL;
	void* payload = NULL;
	xui_context seed;
	int status = prepareGroup(hooks, &seed);
	if ( status != XUI_OK ) return status;
	status = xuiFontCreateOwned(hooks->group, sizeof(*pFont) - sizeof(xui_owned_resource_t),
		finishFont, &pFont, &payload);
	if ( seed ) xuiDestroy(seed);
	if ( status != XUI_OK ) return status;
	pFont->recorder = hooks->pUser;
	pFont->iMagic = XUI_TEST_FONT_MAGIC;
	pFont->fSize = (fSize > 0.0f) ? fSize : 16.0f;
	*ppFont = pFont;
	return XUI_OK;
}

static int __xuiTestFontLoadMemory(xui_test_hooks hooks, xui_font* ppFont, const void* pData, int iSize, float fSize, uint32_t iFlags)
{
	(void)pData;
	(void)iSize;
	return __xuiTestFontLoadFile(hooks, ppFont, NULL, fSize, iFlags);
}

static int __xuiTestFontLoadSystem(xui_test_hooks hooks,xui_font* ppFont,const xui_system_font_desc_t* pDesc)
{
	xui_test_recorder_t* state=hooks ? (xui_test_recorder_t*)hooks->pUser:NULL;
	if(!state || !ppFont || !pDesc || pDesc->iSize<sizeof(*pDesc))return XUI_ERROR_INVALID_ARGUMENT;
	state->iSystemFontLoadCount++;
	if(state->iFailSystemFontLoad){
		int result=state->iFailSystemFontLoad;
		state->iFailSystemFontLoad=0;
		*ppFont=NULL;
		return result;
	}
	return __xuiTestFontLoadFile(hooks,ppFont,NULL,pDesc->fSize,0);
}

static int __xuiTestFontGetMetrics(xui_test_hooks hooks, xui_font pFont, xui_font_metrics_t* pMetrics)
{
	(void)hooks;
	if ( !__xuiTestFontValid(pFont) || (pMetrics == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	memset(pMetrics, 0, sizeof(*pMetrics));
	pMetrics->fSize = pFont->fSize;
	pMetrics->fAscent = pFont->fSize * 0.8f;
	pMetrics->fDescent = pFont->fSize * 0.2f;
	pMetrics->fLineHeight = pFont->fSize;
	pMetrics->fUnderlinePosition = pFont->fSize * .1f;
	pMetrics->fUnderlineThickness = 1;
	pMetrics->fStrikePosition = -pMetrics->fAscent * .35f;
	pMetrics->fStrikeThickness = 1;
	return XUI_OK;
}

static void __xuiTestFontDestroy(xui_test_hooks hooks, xui_font pFont)
{
	(void)hooks;
	if ( __xuiTestFontValid(pFont) ) (void)xuiFontReleaseChecked(pFont);
}

static int __xuiTestTextMeasure(xui_test_hooks hooks, const xui_text_item_t* pTextItem, xui_vec2_t* pSize)
{
    xui_font pFont = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->pFont : NULL;
    const char* sText = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->sText : NULL;
	xui_test_recorder_t* pState = (hooks != NULL) ? (xui_test_recorder_t*)hooks->pUser : NULL;

	int iLen;

	if ( !__xuiTestFontValid(pFont) || (pSize == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pState != NULL ) {
		pState->iTextMeasureCount++;
		pState->iLastTextMeasureFlags = pTextItem->iFlags;
	}
	iLen = (sText != NULL) ? (int)strlen(sText) : 0;
	pSize->fX = (float)iLen * pFont->fSize * 0.5f;
	pSize->fY = pFont->fSize;
	return XUI_OK;
}

static int __xuiTestDrawTextSpans(xui_test_hooks hooks, xui_draw_context pDraw, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags, const xui_text_paint_span_t* pSpans, int iSpanCount)
{
    int iTextSize = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->iTextSize : 0;

	(void)iTextSize;
	if ( iSpanCount < 0 || (iSpanCount > 0 && pSpans == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iSpanCount > 0 ) iColor = pSpans[iSpanCount - 1].iColor;
	return __xuiTestDrawText(hooks, pDraw, pTextItem, tRect, iColor, iFlags);
}

static int __xuiTestFontCreateSized(xui_test_hooks hooks, xui_font* ppFont, xui_font pSource, float fSize)
{
	if ( !__xuiTestFontValid(pSource) || fSize <= 0.0f ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiTestFontLoadFile(hooks, ppFont, NULL, fSize, 0);
}

static void __xuiTestRetainedPaintFree(void* pPaint)
{
	xui_test_recorder_t* pState = *(xui_test_recorder_t**)pPaint;
	pState->iRetainedPaintFreed++;
	xrtFree(pPaint);
}

XUI_TEST_PAINT_OWNER(__xuiTestRetainedPaintFree);

static int __xuiTestTextShape(xui_test_hooks hooks, const xui_text_item_t* pTextItem, xui_text_shape_t* pShape)
{
    xui_font pFont = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->pFont : NULL;
    const char* sText = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->sText : NULL;
    int iTextSize = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->iTextSize : 0;
    uint32_t iFlags = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->iFlags : 0;

	int iAt;
	int iNext;
	int iCount;
	int i;
	xui_test_recorder_t* pState = (hooks != NULL) ? (xui_test_recorder_t*)hooks->pUser : NULL;
	if ( !__xuiTestFontValid(pFont) || sText == NULL || iTextSize < -1 || pShape == NULL )
		return XUI_ERROR_INVALID_ARGUMENT;
	if ( pState != NULL ) pState->iTextShapeCount++;
	if ( pState != NULL ) pState->iLastTextShapeFlags = iFlags;
	if ( iTextSize < 0 ) iTextSize = (int)strlen(sText);
	if ( pState != NULL ) pState->iTextShapeBytes += (size_t)iTextSize;
	memset(pShape, 0, sizeof(*pShape));
	pShape->iSize = sizeof(*pShape);
	pShape->iFlags = iFlags;
	pShape->iTextSize = iTextSize;
	pShape->fAscent = pFont->fSize * 0.8f;
	pShape->fDescent = pFont->fSize * 0.2f;
	pShape->fLineHeight = pFont->fSize;
	pShape->fHeight = pFont->fSize;
	iCount = 0;
	for ( iAt = 0; iAt < iTextSize; iAt = iNext ) {
		unsigned char c = (unsigned char)sText[iAt];
		iNext = pState && pState->bGraphemeClusters ? xuiInternalTextGraphemeNext(sText, iTextSize, iAt) :
			iAt + (c < 0x80u ? 1 : (c < 0xe0u ? 2 : (c < 0xf0u ? 3 : 4)));
		if ( iNext > iTextSize ) iNext = iTextSize;
		iCount++;
	}
	if ( iCount > 0 ) {
		pShape->pClusters = (xui_text_cluster_t*)xrtCalloc((size_t)iCount, sizeof(*pShape->pClusters));
		if ( pShape->pClusters == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	}
	pShape->iClusterCount = iCount;
	for ( iAt = 0, i = 0; iAt < iTextSize; iAt = iNext, i++ ) {
		unsigned char c = (unsigned char)sText[iAt];
		iNext = pState && pState->bGraphemeClusters ? xuiInternalTextGraphemeNext(sText, iTextSize, iAt) :
			iAt + (c < 0x80u ? 1 : (c < 0xe0u ? 2 : (c < 0xf0u ? 3 : 4)));
		if ( iNext > iTextSize ) iNext = iTextSize;
		pShape->pClusters[i].iSize = sizeof(pShape->pClusters[i]);
		pShape->pClusters[i].iTextStart = iAt;
		pShape->pClusters[i].iTextEnd = iNext;
		pShape->pClusters[i].fAdvance = pFont->fSize * 0.5f;
		/* Coalescing caret stops must preserve the scalar fixture's width. */
		if ( pState && pState->bGraphemeClusters ) {
			for ( int at = iAt + 1; at < iNext; ++at )
				if ( ((unsigned char)sText[at] & 0xc0u) != 0x80u )
					pShape->pClusters[i].fAdvance += pFont->fSize * 0.5f;
		}
		pShape->fWidth += pShape->pClusters[i].fAdvance;
	}
	if ( pState != NULL && pState->bRetainedText &&
	     (iFlags & XUI_TEXT_SHAPE_RETAIN_PAINT) != 0 ) {
		xui_test_recorder_t** ppPaintOwner = xrtMalloc(sizeof(*ppPaintOwner));
		if ( ppPaintOwner == NULL ) {
			xrtFree(pShape->pClusters);
			memset(pShape, 0, sizeof(*pShape));
			return XUI_ERROR_OUT_OF_MEMORY;
		}
		*ppPaintOwner = pState;
		pShape->pPaint = ppPaintOwner;
		pShape->iPaintBytes = sizeof(*ppPaintOwner);
		pShape->paintFree = __xuiTestRetainedPaintFree;
		pShape->pPaintOwnership = &__xuiTestRetainedPaintFreeOps;
		pState->iRetainedPaintCreated++;
	}
	return XUI_OK;
}

static int __xuiTestRangeMeasure(xui_test_hooks hooks,
	const xui_text_shape_t* shape, int start, int end, xui_vec2_t* size)
{
	(void)hooks;
	if ( !shape || !size || start < 0 || start > end || end > shape->iTextSize )
		return XUI_ERROR_INVALID_ARGUMENT;
	*size = (xui_vec2_t){0, shape->fHeight};
	for ( int i = 0; i < shape->iClusterCount; ++i ) {
		const xui_text_cluster_t* item = &shape->pClusters[i];
		if ( item->iTextEnd <= start ) continue;
		if ( item->iTextStart >= end ) break;
		if ( item->iTextStart < start || item->iTextEnd > end ) return XUI_ERROR_INVALID_ARGUMENT;
		size->fX += item->fAdvance;
	}
	return XUI_OK;
}

static int __xuiTestDrawTextShapeRange(xui_test_hooks hooks, xui_draw_context pDraw,
	const xui_text_shape_t* pShape, int iStart, int iEnd, xui_rect_t tRect,
	uint32_t iColor, uint32_t iFlags)
{
	xui_test_recorder_t* pState = (hooks != NULL) ? (xui_test_recorder_t*)hooks->pUser : NULL;
	if ( !__xuiTestDrawValid(pDraw) || pShape == NULL || pShape->pPaint == NULL ||
	     iStart < 0 || iEnd < iStart || iEnd > pShape->iTextSize ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pState != NULL ) pState->iTextShapeRangeDrawCount++;
	pDraw->pTarget->iDrawCount++;
	pDraw->pTarget->iTextDrawCount++;
	pDraw->pTarget->tLastTextRect = tRect;
	pDraw->pTarget->iLastTextColor = iColor;
	pDraw->pTarget->iLastTextFlags = iFlags;
	return XUI_OK;
}

static int __xuiTestDrawTextShapeRangeSpans(xui_test_hooks hooks,
	xui_draw_context pDraw, const xui_text_shape_t* pShape,
	int iStart, int iEnd, xui_rect_t tRect, uint32_t iColor,
	uint32_t iFlags, float fDrawOffsetX,
	const xui_text_paint_span_t* pSpans, int iSpanCount)
{
	int i;

	if ( iSpanCount < 0 || (iSpanCount > 0 && pSpans == NULL) ||
	     fDrawOffsetX < -0.5f || fDrawOffsetX > 0.5f ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	for ( i = 0; i < iSpanCount; i++ ) {
		if ( pSpans[i].iSize < sizeof(pSpans[i]) ||
		     pSpans[i].iStart < iStart || pSpans[i].iEnd < pSpans[i].iStart ||
		     pSpans[i].iEnd > iEnd ||
		     (i > 0 && pSpans[i].iStart < pSpans[i - 1].iEnd) ) {
			return XUI_ERROR_INVALID_ARGUMENT;
		}
	}
	return __xuiTestDrawTextShapeRange(hooks, pDraw, pShape,
		iStart, iEnd, tRect, iColor, iFlags);
}

static int __xuiTestTextDraw(xui_test_hooks hooks, xui_surface pTarget, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags)
{
    xui_font pFont = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->pFont : NULL;
    const char* sText = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->sText : NULL;

	if ( !__xuiTestSurfaceValid(pTarget) || !__xuiTestFontValid(pFont) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( hooks != NULL && hooks->pUser != NULL ) {
		((xui_test_recorder_t*)hooks->pUser)->iLastTextDrawItemFlags = pTextItem->iFlags;
		((xui_test_recorder_t*)hooks->pUser)->iLastTextDrawSize = pTextItem->iTextSize;
	}
	pTarget->iDrawCount++;
	pTarget->iTextDrawCount++;
	pTarget->tLastTextRect = tRect;
	pTarget->iLastTextColor = iColor;
	pTarget->iLastTextFlags = iFlags;
	if ( sText != NULL ) {
		strncpy(pTarget->sLastText, sText, sizeof(pTarget->sLastText) - 1u);
		pTarget->sLastText[sizeof(pTarget->sLastText) - 1u] = '\0';
	} else {
		pTarget->sLastText[0] = '\0';
	}
	return XUI_OK;
}

static double __xuiTestClockSeconds(xui_test_hooks hooks)
{
	xui_test_recorder_t* pState = (xui_test_recorder_t*)hooks->pUser;
	return (pState != NULL) ? pState->fClockSeconds : 0.0;
}

static void __xuiTestRequestFrame(xui_test_hooks hooks, float fDelaySeconds)
{
	xui_test_recorder_t* pState = (xui_test_recorder_t*)hooks->pUser;
	if ( pState == NULL ) return;
	pState->fLastFrameDelay = fDelaySeconds;
	pState->iFrameRequestCount++;
}

void xuiTestRecorderInit(xui_test_recorder_t* pState)
{
	if ( pState == NULL ) {
		return;
	}
	memset(pState, 0, sizeof(*pState));


	pState->hooks.pUser = pState;

	pState->hooks.clipboardSetText = __xuiTestClipboardSetText;
	pState->hooks.clipboardGetText = __xuiTestClipboardGetText;
	pState->hooks.clipboardSetItems = __xuiTestClipboardSetItems;
	pState->hooks.clipboardGetData = __xuiTestClipboardGetData;
	pState->hooks.imeGetEnabled = __xuiTestImeGetEnabled;
	pState->hooks.imeSetEnabled = __xuiTestImeSetEnabled;
	pState->hooks.imeSetCandidateRect = __xuiTestImeSetCandidateRect;
	pState->hooks.surfaceCreate = __xuiTestSurfaceCreate;
	pState->hooks.surfaceCreateRGBA = __xuiTestSurfaceCreateRGBA;
	pState->hooks.zstdDecompress = __xuiTestZstdDecompress;
	pState->hooks.surfaceLoadFile = __xuiTestSurfaceLoadFile;
	pState->hooks.surfaceLoadMemory = __xuiTestSurfaceLoadMemory;
	pState->hooks.surfaceLoadSvgFile = __xuiTestSurfaceLoadSvgFile;
	pState->hooks.surfaceLoadSvgMemory = __xuiTestSurfaceLoadSvgMemory;
	pState->hooks.surfaceUpdateRGBA = __xuiTestSurfaceUpdateRGBA;
	pState->hooks.surfaceReadRGBA = __xuiTestSurfaceReadRGBA;
	pState->hooks.surfaceGetDesc = __xuiTestSurfaceGetDesc;
	pState->hooks.surfaceDraw = __xuiTestSurfaceDraw;
	pState->hooks.surfaceClear = __xuiTestSurfaceClear;
	pState->hooks.surfaceClearRect = __xuiTestSurfaceClearRect;
	pState->hooks.surfaceDrawTo = __xuiTestSurfaceDrawTo;
	pState->hooks.surfaceDrawQuad = __xuiTestSurfaceDrawQuad;
	pState->hooks.surfaceDrawQuadTo = __xuiTestSurfaceDrawQuadTo;
	pState->hooks.surfaceGetSampler = __xuiTestSurfaceGetSampler;
	pState->hooks.surfaceSetSampler = __xuiTestSurfaceSetSampler;
	pState->hooks.surfaceGetGeneration = __xuiTestSurfaceGetGeneration;
	pState->hooks.surfaceDestroy = __xuiTestSurfaceDestroy;
	pState->hooks.shapePoint = __xuiTestShapePoint;
	pState->hooks.shapeLine = __xuiTestShapeLine;
	pState->hooks.shapeTriangleFill = __xuiTestShapeTriangleFill;
	pState->hooks.shapeTriangleStroke = __xuiTestShapeTriangleStroke;
	pState->hooks.shapeRectFill = __xuiTestShapeRectFill;
	pState->hooks.shapeRectStroke = __xuiTestShapeRectStroke;
	pState->hooks.shapeCircleFill = __xuiTestShapeCircleFill;
	pState->hooks.shapeCircleStroke = __xuiTestShapeCircleStroke;
	pState->hooks.fontLoadFile = __xuiTestFontLoadFile;
	pState->hooks.fontLoadMemory = __xuiTestFontLoadMemory;
	pState->hooks.fontLoadSystem = __xuiTestFontLoadSystem;
	pState->hooks.fontGetMetrics = __xuiTestFontGetMetrics;
	pState->hooks.fontDestroy = __xuiTestFontDestroy;
	pState->hooks.fontCreateSized = __xuiTestFontCreateSized;
	pState->hooks.textMeasure = __xuiTestTextMeasure;
	pState->hooks.textDraw = __xuiTestTextDraw;
	pState->hooks.drawBegin = __xuiTestDrawBegin;
	pState->hooks.drawEnd = __xuiTestDrawEnd;
	pState->hooks.onEnd = observeEnd;
	pState->hooks.drawClearRect = __xuiTestDrawClearRect;
	pState->hooks.drawSurface = __xuiTestDrawSurface;
	pState->hooks.drawSurfaceQuad = __xuiTestDrawSurfaceQuad;
	pState->hooks.drawMeshTriangles = __xuiTestDrawMeshTriangles;
	pState->hooks.drawPath = __xuiTestDrawPath;
	pState->hooks.drawSvgPath = __xuiTestDrawSvgPath;
	pState->hooks.drawPoint = __xuiTestDrawPoint;
	pState->hooks.drawLine = __xuiTestDrawLine;
	pState->hooks.drawTriangleFill = __xuiTestDrawTriangleFill;
	pState->hooks.drawTriangleStroke = __xuiTestDrawTriangleStroke;
	pState->hooks.drawRectFill = __xuiTestDrawRectFill;
	pState->hooks.drawRectStroke = __xuiTestDrawRectStroke;
	pState->hooks.drawCircleFill = __xuiTestDrawCircleFill;
	pState->hooks.drawCircleStroke = __xuiTestDrawCircleStroke;
	pState->hooks.drawText = __xuiTestDrawText;
	pState->hooks.drawTextSpans = __xuiTestDrawTextSpans;
	pState->hooks.drawClipGet = __xuiTestDrawClipGet;
	pState->hooks.drawClipSet = __xuiTestDrawClipSet;
	pState->hooks.drawClipClear = __xuiTestDrawClipClear;
	pState->hooks.textShape = __xuiTestTextShape;
	pState->hooks.textShapeRangeMeasure = __xuiTestRangeMeasure;
}

void xuiTestRecorderFailSystemFontLoad(xui_test_recorder_t* pState,int iError)
{
	if(pState)pState->iFailSystemFontLoad=iError;
}

void xuiTestRecorderEnableFrameClock(xui_test_recorder_t* pState, double fClockSeconds)
{
	if ( pState == NULL ) return;
	pState->fClockSeconds = fClockSeconds;
	pState->hooks.clockSeconds = __xuiTestClockSeconds;
	pState->hooks.requestFrame = __xuiTestRequestFrame;
}

void xuiTestRecorderSetClockSeconds(xui_test_recorder_t* pState, double fClockSeconds)
{
	if ( pState != NULL ) pState->fClockSeconds = fClockSeconds;
}

void xuiTestRecorderFailNextSurfaceCreate(xui_test_recorder_t* pState, int iError)
{
	if ( pState == NULL ) return;
	pState->iFailNextSurfaceCreate = iError;
}

void xuiTestRecorderFailNextDrawEnd(xui_test_recorder_t* pState, int iError)
{
	if ( pState == NULL ) return;
	pState->iFailNextDrawEnd = iError;
}

void xuiTestRecorderSetSurfaceClearUnsupported(xui_test_recorder_t* pState, int bUnsupported)
{
	if ( pState == NULL ) return;
	pState->bSurfaceClearUnsupported = bUnsupported ? 1 : 0;
}

int xuiTestRecorderSetClipboardText(xui_test_recorder_t* pState, const char* sText)
{
	if ( pState == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return __xuiTestClipboardSetText(&pState->hooks, sText);
}

const char* xuiTestRecorderGetClipboardText(xui_test_recorder_t* pState)
{
	return (pState != NULL) ? pState->sClipboard : "";
}

int xuiTestSurfaceCreate(xui_test_recorder_t* pState, xui_surface* ppSurface, int iWidth, int iHeight, uint32_t iFlags)
{
	if ( pState == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return __xuiTestSurfaceCreateRGBA(&pState->hooks, ppSurface, iWidth, iHeight, NULL, 0, iFlags);
}

void xuiTestSurfaceReset(xui_surface pSurface)
{
	if ( __xuiTestSurfaceValid(pSurface) ) {
		pSurface->iDrawCount = 0;
		pSurface->iRectFillCount = 0;
		memset(pSurface->arrRectFillCountColors, 0, sizeof(pSurface->arrRectFillCountColors));
		memset(pSurface->arrRectFillColorCounts, 0, sizeof(pSurface->arrRectFillColorCounts));
		memset(pSurface->arrRectFillLastOrders, 0, sizeof(pSurface->arrRectFillLastOrders));
		memset(pSurface->arrRectFillLastRects, 0, sizeof(pSurface->arrRectFillLastRects));
		pSurface->iTextDrawCount = 0;
		pSurface->iClearCount = 0;
		memset(&pSurface->tLastRect, 0, sizeof(pSurface->tLastRect));
		memset(&pSurface->tLastSrc, 0, sizeof(pSurface->tLastSrc));
		memset(&pSurface->tLastDst, 0, sizeof(pSurface->tLastDst));
		memset(&pSurface->tLastTextRect, 0, sizeof(pSurface->tLastTextRect));
		memset(pSurface->sLastText, 0, sizeof(pSurface->sLastText));
		pSurface->iLastColor = 0;
		pSurface->iLastTextColor = 0;
		pSurface->iLastFlags = 0;
		pSurface->iLastTextFlags = 0;
	}
}

int xuiTestSurfaceGetDrawCount(xui_surface pSurface)
{
	return __xuiTestSurfaceValid(pSurface) ? pSurface->iDrawCount : 0;
}

int xuiTestSurfaceGetRectFillCount(xui_surface pSurface)
{
	return __xuiTestSurfaceValid(pSurface) ? pSurface->iRectFillCount : 0;
}

int xuiTestSurfaceGetRectFillColorCount(xui_surface pSurface, uint32_t iColor)
{
	int iSlot;

	if ( !__xuiTestSurfaceValid(pSurface) ) return 0;
	for ( iSlot = 0; iSlot < (int)(sizeof(pSurface->arrRectFillCountColors) / sizeof(pSurface->arrRectFillCountColors[0])); iSlot++ ) {
		if ( pSurface->arrRectFillCountColors[iSlot] == iColor ) return pSurface->arrRectFillColorCounts[iSlot];
	}
	for ( iSlot = 0; iSlot < (int)(sizeof(pSurface->arrRectFillCountColors) / sizeof(pSurface->arrRectFillCountColors[0])); iSlot++ ) {
		if ( pSurface->arrRectFillCountColors[iSlot] == 0u ) {
			pSurface->arrRectFillCountColors[iSlot] = iColor;
			pSurface->arrRectFillColorCounts[iSlot] = 0;
			return 0;
		}
	}
	return 0;
}

int xuiTestSurfaceGetLastRectFillOrder(xui_surface pSurface, uint32_t iColor)
{
	int iSlot;
	if ( !__xuiTestSurfaceValid(pSurface) ) return 0;
	for ( iSlot = 0; iSlot < (int)(sizeof(pSurface->arrRectFillCountColors) / sizeof(pSurface->arrRectFillCountColors[0])); iSlot++ ) {
		if ( pSurface->arrRectFillCountColors[iSlot] == iColor )
			return pSurface->arrRectFillLastOrders[iSlot];
	}
	return 0;
}

xui_rect_t xuiTestSurfaceGetLastRectFillColorRect(xui_surface pSurface, uint32_t iColor)
{
	int iSlot;
	if ( __xuiTestSurfaceValid(pSurface) ) {
		for ( iSlot = 0; iSlot < (int)(sizeof(pSurface->arrRectFillCountColors) / sizeof(pSurface->arrRectFillCountColors[0])); iSlot++ ) {
			if ( pSurface->arrRectFillCountColors[iSlot] == iColor ) {
				return pSurface->arrRectFillLastRects[iSlot];
			}
		}
	}
	return (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
}

int xuiTestSurfaceGetTextDrawCount(xui_surface pSurface)
{
	return __xuiTestSurfaceValid(pSurface) ? pSurface->iTextDrawCount : 0;
}

const char* xuiTestSurfaceGetLastText(xui_surface pSurface)
{
	return __xuiTestSurfaceValid(pSurface) ? pSurface->sLastText : NULL;
}

xui_rect_t xuiTestSurfaceGetLastRect(xui_surface pSurface)
{
	xui_rect_t tRect;

	memset(&tRect, 0, sizeof(tRect));
	return __xuiTestSurfaceValid(pSurface) ? pSurface->tLastRect : tRect;
}

xui_rect_t xuiTestSurfaceGetLastSrc(xui_surface pSurface)
{
	xui_rect_t tRect;

	memset(&tRect, 0, sizeof(tRect));
	return __xuiTestSurfaceValid(pSurface) ? pSurface->tLastSrc : tRect;
}

xui_rect_t xuiTestSurfaceGetLastDst(xui_surface pSurface)
{
	xui_rect_t tRect;

	memset(&tRect, 0, sizeof(tRect));
	return __xuiTestSurfaceValid(pSurface) ? pSurface->tLastDst : tRect;
}

xui_rect_t xuiTestSurfaceGetLastTextRect(xui_surface pSurface)
{
	xui_rect_t tRect;

	memset(&tRect, 0, sizeof(tRect));
	return __xuiTestSurfaceValid(pSurface) ? pSurface->tLastTextRect : tRect;
}

uint32_t xuiTestSurfaceGetLastColor(xui_surface pSurface)
{
	return __xuiTestSurfaceValid(pSurface) ? pSurface->iLastColor : 0;
}

uint32_t xuiTestSurfaceGetLastTextColor(xui_surface pSurface)
{
	return __xuiTestSurfaceValid(pSurface) ? pSurface->iLastTextColor : 0;
}

int xuiTestRecorderGetMeshDrawCount(xui_test_recorder_t* pState)
{
	return (pState != NULL) ? pState->iMeshDrawCount : 0;
}

int xuiTestRecorderGetLastMeshVertexCount(xui_test_recorder_t* pState)
{
	return (pState != NULL) ? pState->iLastMeshVertexCount : 0;
}

int xuiTestRecorderGetLastMeshIndexCount(xui_test_recorder_t* pState)
{
	return (pState != NULL) ? pState->iLastMeshIndexCount : 0;
}

int xuiTestRecorderGetPathDrawCount(xui_test_recorder_t* pState)
{
	return (pState != NULL) ? pState->iPathDrawCount : 0;
}

int xuiTestRecorderGetSvgPathDrawCount(xui_test_recorder_t* pState)
{
	return (pState != NULL) ? pState->iSvgPathDrawCount : 0;
}

int xuiTestRecorderGetLastPathCommandCount(xui_test_recorder_t* pState)
{
	return (pState != NULL) ? pState->iLastPathCommandCount : 0;
}

void xuiTestRecorderGetLastPoint(xui_test_recorder_t* pState, float* pX, float* pY)
{
	if ( pX != NULL ) *pX = (pState != NULL) ? pState->fLastPointX : 0.0f;
	if ( pY != NULL ) *pY = (pState != NULL) ? pState->fLastPointY : 0.0f;
}

int xuiTestRecorderGetSurfaceLoadCount(xui_test_recorder_t* pState)
{
	return (pState != NULL) ? pState->iSurfaceLoadCount : 0;
}

int xuiTestRecorderGetSvgSurfaceLoadCount(xui_test_recorder_t* pState)
{
	return (pState != NULL) ? pState->iSvgSurfaceLoadCount : 0;
}

int xuiTestRecorderGetSurfaceDestroyCount(xui_test_recorder_t* pState)
{
	return (pState != NULL) ? pState->iSurfaceDestroyCount : 0;
}

void xuiTestRecorderResetTextCounters(xui_test_recorder_t* pState)
{
	if ( pState == NULL ) return;
	pState->iTextMeasureCount = 0;
	pState->iTextShapeCount = 0;
	pState->iTextShapeBytes = 0;
	pState->iLastTextShapeFlags = 0;
	pState->iLastTextDrawItemFlags = 0;
	pState->iLastTextDrawSize = -1;
	pState->iTextShapeRangeDrawCount = 0;
}

void xuiTestRecorderEnableRetainedText(xui_test_recorder_t* pState)
{
	if ( pState == NULL ) return;
	pState->bRetainedText = 1;
	pState->hooks.drawTextShapeRange = __xuiTestDrawTextShapeRange;
	pState->hooks.drawTextShapeRangeSpans = __xuiTestDrawTextShapeRangeSpans;
}

int xuiTestRecorderGetTextMeasureCount(xui_test_recorder_t* pState)
{
	return (pState != NULL) ? pState->iTextMeasureCount : 0;
}

int xuiTestRecorderGetTextShapeCount(xui_test_recorder_t* pState)
{
	return (pState != NULL) ? pState->iTextShapeCount : 0;
}

size_t xuiTestRecorderGetTextShapeBytes(xui_test_recorder_t* pState)
{
	return (pState != NULL) ? pState->iTextShapeBytes : 0u;
}

int xuiTestRecorderGetTextShapeRangeDrawCount(xui_test_recorder_t* pState)
{
	return (pState != NULL) ? pState->iTextShapeRangeDrawCount : 0;
}
