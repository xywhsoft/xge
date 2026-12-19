#include "xui_config.h"
#if XGE_ENABLE_XUI
#include "xui_internal.h"
#include "xui_proxy_resource.h"
#include "xui_callback_hold_internal.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#define XUI_ICON_CATEGORY_MAGIC 0x58494341u
#define XUI_ICON_MAGIC 0x5849434Fu
#define XUI_ICON_CATEGORY_DESTROYING_MAGIC (XUI_ICON_CATEGORY_MAGIC ^ 1u)
#define XUI_ICON_DESTROYING_MAGIC (XUI_ICON_MAGIC ^ 1u)
#define XUI_ICON_PENDING_MAGIC (XUI_ICON_MAGIC ^ 2u)
#define XUI_ICON_DEFAULT_SIZE 16.0f
#define XUI_ICON_DEFAULT_CACHE_CAPACITY 4
#define XUI_ICON_MAX_CACHE_CAPACITY 64
#define XUI_ICON_ALIAS_DEPTH_MAX 32
#define XUI_ICON_CUSTOM_OWNED_TAG UINT32_MAX

typedef struct xui_icon_owned_callback_t {
    void* pUser;
    xui_callback_owner_t tOwner;
} xui_icon_owned_callback_t;
typedef struct xui_icon_custom_owned_t {
    xui_icon_owned_callback_t draw,measure,prepare,destroy;
} xui_icon_custom_owned_t;

typedef struct xui_icon_cache_entry_t {
	xui_surface pSurface;
	int iPixelWidth;
	int iPixelHeight;
	float fLogicalWidth;
	float fLogicalHeight;
	uint32_t iDpiGeneration;
	uint32_t iLastUse;
} xui_icon_cache_entry_t;

struct xui_icon_category_t {
	uint32_t iMagic;
	xui_context pContext;
	xui_icon_category pNextAll;
	char* sName;
	xmap mapIcons;
	xarray arrIcons;
	xui_icon_category_desc_t tDesc;
	uint32_t iGeneration;
	int iRefCount;
	int iIconCount;
	int iUpdateDepth;
	int bUpdateDirty;
	int bRegistered;
	xui_lifetime_link_t* pLifetimeLinks;
};

struct xui_icon_t {
	uint32_t iMagic;
	xui_context pContext;
	xui_icon_category pCategory;
	xui_icon pNextAll;
	xui_icon_id iId;
	char* sName;
	char* sDisplayName;
	char* sTags;
	uint32_t iFlags;
	void* pUser;
	xvalue* pUserValue;
	int iSourceType;
	uint32_t iGeneration;
	int iRefCount;
	int bRegistered;
	char* sPath;
	void* pMemory;
	int iMemorySize;
	xui_rect_t tSource;
	xui_rect_t tViewBox;
	xui_path_style_t tPathStyle;
	float* pDashPattern;
	xui_surface pSurface;
	int bOwnSurface;
	xui_icon pAlias;
	xui_icon_custom_desc_t tCustom;
	xatomicptr onLoadSvg;
	xui_icon_cache_entry_t* pCache;
	int iCacheCount;
	int iCacheCapacity;
	uint32_t iCacheClock;
	xui_lifetime_link_t* pLifetimeLinks;
};

/* Only the private cached descriptor uses the tag. Legacy public descriptors
 * are normalized to sizeof by their constructor and cannot spoof it. This
 * reuses existing storage; ordinary Icons do not grow for custom callbacks. */
static xui_icon_custom_owned_t* __xuiIconCustomOwned(xui_icon icon)
{return icon->tCustom.iSize==XUI_ICON_CUSTOM_OWNED_TAG ? icon->tCustom.pUser:NULL;}
static void __xuiIconCustomFinalize(xui_icon icon);
static void __xuiIconCreationGone(void* raw){*(bool*)raw=true;}

static int __xuiIconContextValid(xui_context pContext)
{
	return (pContext != NULL) && (pContext->iMagic == XUI_CONTEXT_MAGIC);
}

/* Read-only metadata stays available to the physical custom finalizer.
 * Mutations, new retains and watches require the ordinary active magic. */
static int __xuiIconCategoryMemoryValid(xui_icon_category category)
{return category && (category->iMagic==XUI_ICON_CATEGORY_MAGIC || category->iMagic==XUI_ICON_CATEGORY_DESTROYING_MAGIC) && __xuiIconContextValid(category->pContext);}
static int __xuiIconMemoryValid(xui_icon icon)
{return icon && (icon->iMagic==XUI_ICON_MAGIC || icon->iMagic==XUI_ICON_DESTROYING_MAGIC) && __xuiIconContextValid(icon->pContext);}
static int __xuiIconCategoryValid(xui_icon_category pCategory)
{
	return (pCategory != NULL) &&
	       (pCategory->iMagic == XUI_ICON_CATEGORY_MAGIC) &&
	       __xuiIconContextValid(pCategory->pContext);
}

static int __xuiIconValid(xui_icon pIcon)
{
	return (pIcon != NULL) &&
	       (pIcon->iMagic == XUI_ICON_MAGIC) &&
	       __xuiIconContextValid(pIcon->pContext);
}

int xuiInternalIconCategoryBelongsToContext(xui_icon_category pCategory, xui_context pContext)
{
	return __xuiIconCategoryValid(pCategory) && __xuiIconContextValid(pContext) &&
		pCategory->pContext == pContext;
}

static int __xuiIconFloatPositive(float fValue)
{
	return (fValue == fValue) && (fValue > 0.0f) && (fValue < XUI_CONTEXT_MAX_VIEWPORT);
}

static int __xuiIconFloatNonNegative(float fValue)
{
	return (fValue == fValue) && (fValue >= 0.0f) &&
	       (fValue <= XUI_CONTEXT_MAX_VIEWPORT);
}

static int __xuiIconFloatCoordinate(float fValue)
{
	return (fValue == fValue) && (fValue >= -XUI_CONTEXT_MAX_VIEWPORT) &&
	       (fValue <= XUI_CONTEXT_MAX_VIEWPORT);
}

static int __xuiIconSourceRectValid(xui_rect_t tRect)
{
	if ( !__xuiIconFloatCoordinate(tRect.fX) ||
	     !__xuiIconFloatCoordinate(tRect.fY) ||
	     !__xuiIconFloatNonNegative(tRect.fW) ||
	     !__xuiIconFloatNonNegative(tRect.fH) ) return 0;
	return ((tRect.fW == 0.0f) == (tRect.fH == 0.0f));
}

static int __xuiIconDrawRectValid(xui_rect_t tRect)
{
	return __xuiIconFloatCoordinate(tRect.fX) &&
	       __xuiIconFloatCoordinate(tRect.fY) &&
	       __xuiIconFloatPositive(tRect.fW) &&
	       __xuiIconFloatPositive(tRect.fH);
}

static int __xuiIconStringEqual(const char* sA, const char* sB)
{
	if ( sA == sB ) return 1;
	if ( sA == NULL || sB == NULL ) return 0;
	return strcmp(sA, sB) == 0;
}

static char* __xuiIconStringDuplicate(const char* sText)
{
	return xuiInternalStringDuplicateNullable(sText);
}

static void* __xuiIconMemoryDuplicate(const void* pData, int iSize)
{
	void* pCopy;

	if ( (pData == NULL) || (iSize <= 0) ) {
		return NULL;
	}
	pCopy = xrtMalloc((size_t)iSize);
	if ( pCopy != NULL ) {
		memcpy(pCopy, pData, (size_t)iSize);
	}
	return pCopy;
}

static int __xuiIconFitModeValid(int iFitMode)
{
	return (iFitMode >= XUI_IMAGE_NATURAL) && (iFitMode <= XUI_IMAGE_CUSTOM);
}

static int __xuiIconCategoryDescValid(const xui_icon_category_desc_t* pDesc)
{
	if ( (pDesc == NULL) || (pDesc->iSize < sizeof(*pDesc)) ) {
		return 0;
	}
	if ( (pDesc->iSizeMode != XUI_ICON_SIZE_FIXED) &&
	     (pDesc->iSizeMode != XUI_ICON_SIZE_UNRESTRICTED) ) {
		return 0;
	}
	if ( (pDesc->iSizeMode == XUI_ICON_SIZE_FIXED) &&
	     (!__xuiIconFloatPositive(pDesc->fWidth) ||
	      !__xuiIconFloatPositive(pDesc->fHeight)) ) {
		return 0;
	}
	if ( (pDesc->iSizeMode == XUI_ICON_SIZE_UNRESTRICTED) &&
	     (!__xuiIconFloatNonNegative(pDesc->fWidth) ||
	      !__xuiIconFloatNonNegative(pDesc->fHeight)) ) return 0;
	if ( !__xuiIconFitModeValid(pDesc->iFitMode) ) {
		return 0;
	}
	if ( (pDesc->iCacheCapacity < 0) ||
	     (pDesc->iCacheCapacity > XUI_ICON_MAX_CACHE_CAPACITY) ) {
		return 0;
	}
	return 1;
}

static int __xuiIconCategoryDescEqual(const xui_icon_category_desc_t* pA,
	const xui_icon_category_desc_t* pB)
{
	return pA->iSizeMode == pB->iSizeMode &&
	       pA->fWidth == pB->fWidth && pA->fHeight == pB->fHeight &&
	       pA->iFitMode == pB->iFitMode &&
	       pA->iCacheCapacity == pB->iCacheCapacity;
}

static int __xuiIconPathStyleValid(const xui_path_style_t* pStyle)
{
	int i;

	if ( pStyle == NULL ) return 1;
	if ( pStyle->iSize < sizeof(*pStyle) ||
	     (pStyle->iFillRule != XUI_PATH_FILL_NON_ZERO &&
	      pStyle->iFillRule != XUI_PATH_FILL_EVEN_ODD) ||
	     (pStyle->iLineJoin != XUI_PATH_JOIN_MITER &&
	      pStyle->iLineJoin != XUI_PATH_JOIN_BEVEL &&
	      pStyle->iLineJoin != XUI_PATH_JOIN_ROUND) ||
	     (pStyle->iLineCap != XUI_PATH_CAP_BUTT &&
	      pStyle->iLineCap != XUI_PATH_CAP_SQUARE &&
	      pStyle->iLineCap != XUI_PATH_CAP_ROUND) ||
	     !__xuiIconFloatNonNegative(pStyle->fStrokeWidth) ||
	     !__xuiIconFloatCoordinate(pStyle->fDashOffset) ||
	     pStyle->iDashCount < 0 ||
	     (pStyle->iDashCount > 0 && pStyle->pDashPattern == NULL) ||
	     (size_t)pStyle->iDashCount > (size_t)INT_MAX / sizeof(float) ) return 0;
	for ( i = 0; i < pStyle->iDashCount; i++ ) {
		if ( !__xuiIconFloatPositive(pStyle->pDashPattern[i]) ) return 0;
	}
	return 1;
}

static int __xuiIconDescValid(const xui_icon_desc_t* pDesc)
{
	return (pDesc == NULL) || (pDesc->iSize >= sizeof(*pDesc));
}

static int __xuiIconDrawDescValid(const xui_icon_draw_desc_t* pDesc)
{
	return (pDesc == NULL) ||
	       ((pDesc->iSize >= sizeof(*pDesc)) &&
	        ((pDesc->iFitMode == -1) || __xuiIconFitModeValid(pDesc->iFitMode)));
}

static int __xuiIconCacheCapacity(xui_icon pIcon)
{
	if ( __xuiIconCategoryValid(pIcon->pCategory) ) {
		if ( pIcon->pCategory->tDesc.iCacheCapacity > 0 ) {
			return pIcon->pCategory->tDesc.iCacheCapacity;
		}
	}
	return XUI_ICON_DEFAULT_CACHE_CAPACITY;
}

static void __xuiIconDestroySurface(xui_icon pIcon, xui_surface pSurface)
{
	xui_proxy pProxy;

	if ( (pIcon == NULL) || (pSurface == NULL) ||
	     !__xuiIconContextValid(pIcon->pContext) ||
	     !pIcon->pContext->bHasProxy ) {
		return;
	}
    if(pIcon->pContext->pOwnedProxy){
        /* The bound backend's synchronous Surface producer owns one creator-
         * affine reference; finalizer status and owner consumption are separate.
         * Normal slots receiving an external Surface acquire their own AddRef. */
        (void)xuiInternalSurfaceRelease(pIcon->pContext,pSurface);return;
    }
	pProxy = xuiInternalContextGetProxy(pIcon->pContext);
	if ( pProxy->surfaceDestroy != NULL ) {
		xuiInternalXgeSurfaceDestroy(pProxy, pSurface);
	}
}

static void __xuiIconClearCache(xui_icon pIcon)
{
	int i;
	xui_icon_cache_entry_t* pCache;
	int iCount;

	if ( pIcon == NULL ) {
		return;
	}
	/* Detach before entering any backend finalizer. Reentrant clear must see
	 * empty slots, and a replacement cache created there belongs to the Icon,
	 * not to this retiring array. Active readers need their own protocol. */
	pCache = pIcon->pCache;
	iCount = pIcon->iCacheCount;
	pIcon->pCache = NULL;
	pIcon->iCacheCount = 0;
	pIcon->iCacheCapacity = 0;
	pIcon->iCacheClock = 0;
	for ( i = 0; i < iCount; i++ ) {
		__xuiIconDestroySurface(pIcon, pCache[i].pSurface);
	}
	xrtFree(pCache);
}

static void __xuiIconClearLoadedSurface(xui_icon pIcon)
{
	if ( pIcon != NULL ) {
		xui_surface pSurface = pIcon->pSurface;
		int bOwnSurface = pIcon->bOwnSurface;
		pIcon->pSurface = NULL;
		pIcon->bOwnSurface = 0;
		if ( pSurface != NULL && bOwnSurface ) __xuiIconDestroySurface(pIcon, pSurface);
	}
}

static void __xuiIconUnlinkAll(xui_icon pIcon)
{
	xui_icon pScan;
	xui_icon pPrev;
	xui_context pContext;

	if ( (pIcon == NULL) || !__xuiIconContextValid(pIcon->pContext) ) {
		return;
	}
	pContext = pIcon->pContext;
	pPrev = NULL;
	for ( pScan = pContext->pIcons; pScan != NULL; pScan = pScan->pNextAll ) {
		if ( pScan == pIcon ) {
			if ( pPrev != NULL ) {
				pPrev->pNextAll = pScan->pNextAll;
			} else {
				pContext->pIcons = pScan->pNextAll;
			}
			return;
		}
		pPrev = pScan;
	}
}

static void __xuiIconCategoryUnlinkAll(xui_icon_category pCategory)
{
	xui_icon_category pScan;
	xui_icon_category pPrev;
	xui_context pContext;

	if ( (pCategory == NULL) || !__xuiIconContextValid(pCategory->pContext) ) {
		return;
	}
	pContext = pCategory->pContext;
	pPrev = NULL;
	for ( pScan = pContext->pIconCategories; pScan != NULL; pScan = pScan->pNextAll ) {
		if ( pScan == pCategory ) {
			if ( pPrev != NULL ) {
				pPrev->pNextAll = pScan->pNextAll;
			} else {
				pContext->pIconCategories = pScan->pNextAll;
			}
			return;
		}
		pPrev = pScan;
	}
}

static void __xuiIconReleaseOwner(xui_icon pIcon);

static void __xuiIconDestroyOne(xui_icon pIcon)
{
	if ( pIcon == NULL ) {
		return;
	}
	xui_context pContext = pIcon->pContext;
	if ( pIcon->iMagic == XUI_ICON_PENDING_MAGIC ) --pContext->iPendingIcons;
	else if ( pIcon->iMagic != XUI_ICON_MAGIC ) return;
	pIcon->iMagic = XUI_ICON_DESTROYING_MAGIC;
	__xuiIconUnlinkAll(pIcon);
	xuiInternalRetireUserValue(pContext, &pIcon->pUserValue);
	xuiInternalLifetimeInvalidateAll(&pIcon->pLifetimeLinks);
	__xuiIconClearCache(pIcon);
	if ( (pIcon->iSourceType == XUI_ICON_SOURCE_SURFACE) &&
	     (pIcon->pSurface != NULL) && pIcon->bOwnSurface ) {
		__xuiIconDestroySurface(pIcon, pIcon->pSurface);
	}
	if ( (pIcon->iSourceType == XUI_ICON_SOURCE_RASTER_FILE) ||
	     (pIcon->iSourceType == XUI_ICON_SOURCE_RASTER_MEMORY) ) {
		__xuiIconClearLoadedSurface(pIcon);
	}
	xui_icon pAlias = pIcon->pAlias;
	pIcon->pAlias = NULL;
	__xuiIconReleaseOwner(pAlias);
	if ( pIcon->iSourceType == XUI_ICON_SOURCE_CUSTOM ) {
		if(__xuiIconCustomOwned(pIcon))__xuiIconCustomFinalize(pIcon);
		else if(pIcon->tCustom.onDestroy)pIcon->tCustom.onDestroy(pIcon,pIcon->tCustom.pUser);
	}
	if ( pIcon->sName != NULL ) xrtFree(pIcon->sName);
	if ( pIcon->sDisplayName != NULL ) xrtFree(pIcon->sDisplayName);
	if ( pIcon->sTags != NULL ) xrtFree(pIcon->sTags);
	if ( pIcon->sPath != NULL ) xrtFree(pIcon->sPath);
	if ( pIcon->pMemory != NULL ) xrtFree(pIcon->pMemory);
	if ( pIcon->pDashPattern != NULL ) xrtFree(pIcon->pDashPattern);
	pIcon->iMagic = 0;
	xrtFree(pIcon);
}

static void __xuiIconReleaseOwner(xui_icon pIcon)
{
	if ( !__xuiIconValid(pIcon) ) {
		return;
	}
	if ( --pIcon->iRefCount != 0 ) return;
	if ( xuiInternalUserValueReady(pIcon->pUserValue) ) {
		__xuiIconDestroyOne(pIcon);
		return;
	}
	/* An in-flight operation or a category can consume a reference even
	 * when a C reader is still active. Keep the carrier in the Context's
	 * ownership list until the reader ends, without allocating a queue node. */
	pIcon->iMagic = XUI_ICON_PENDING_MAGIC;
	++pIcon->pContext->iPendingIcons;
}

static bool __xuiIconReleaseReady(xui_icon pIcon)
{
	for ( ; pIcon != NULL && pIcon->iRefCount == 1; pIcon = pIcon->pAlias )
		if ( !xuiInternalUserValueReady(pIcon->pUserValue) ) return false;
	return true;
}

bool xuiInternalContextDrainIcons(xui_context context)
{
	for ( xui_icon icon = context->pIcons; icon != NULL; icon = icon->pNextAll ) {
		if ( icon->iMagic == XUI_ICON_PENDING_MAGIC && xuiInternalUserValueReady(icon->pUserValue) ) {
			__xuiIconDestroyOne(icon);
			return true;
		}
	}
	return false;
}

static void __xuiIconCategoryDestroyOne(xui_icon_category pCategory)
{
	uint32_t i;

	if ( pCategory == NULL ) {
		return;
	}
	if ( pCategory->iMagic != XUI_ICON_CATEGORY_MAGIC ) return;
	pCategory->iMagic = XUI_ICON_CATEGORY_DESTROYING_MAGIC;
	__xuiIconCategoryUnlinkAll(pCategory);
	xuiInternalLifetimeInvalidateAll(&pCategory->pLifetimeLinks);
	for ( i = 1; i <= pCategory->arrIcons.Count; i++ ) {
		xui_icon* ppIcon;

		ppIcon = (xui_icon*)xuiXrtArrayGet(&pCategory->arrIcons, i);
		if ( (ppIcon != NULL) && (*ppIcon != NULL) ) {
			xui_icon pIcon;

			pIcon = *ppIcon;
			*ppIcon = NULL;
			pIcon->bRegistered = 0;
			pIcon->pCategory = NULL;
			__xuiIconReleaseOwner(pIcon);
		}
	}
	pCategory->iIconCount = 0;
	xrtMapUnit(&pCategory->mapIcons);
	xrtArrayUnit(&pCategory->arrIcons);
	if ( pCategory->sName != NULL ) xrtFree(pCategory->sName);
	pCategory->iMagic = 0;
	xrtFree(pCategory);
}

static void __xuiIconCategoryReleaseOwner(xui_icon_category pCategory)
{
	if ( !__xuiIconCategoryValid(pCategory) ) {
		return;
	}
	pCategory->iRefCount--;
	if ( pCategory->iRefCount <= 0 ) {
		__xuiIconCategoryDestroyOne(pCategory);
	}
}

/* Callback-bearing operations retain their carrier and the Context until all
 * native readers finish. An alias root retains its immutable target chain.
 * This protects physical lifetime; cache mutation during a callback still
 * requires the corresponding mutation protocol. */
int xuiInternalIconOperationBegin(xui_icon icon,xui_call_scope_t* scope)
{
    if(!__xuiIconValid(icon))return XUI_ERROR_INVALID_ARGUMENT;
    int status=xuiCallScopeBegin(icon->pContext,scope);
    if(status!=XUI_OK)return status;
    status=xuiIconAddRef(icon);
    return status==XUI_OK ? status:xuiInternalCallScopeEndRestored(scope,status,xrtTakeError());
}
static int __xuiIconCategoryOperationBegin(xui_icon_category category,xui_call_scope_t* scope)
{
    if(!__xuiIconCategoryValid(category))return XUI_ERROR_INVALID_ARGUMENT;
    int status=xuiCallScopeBegin(category->pContext,scope);
    if(status!=XUI_OK)return status;
    status=xuiIconCategoryAddRef(category);
    return status==XUI_OK ? status:xuiInternalCallScopeEndRestored(scope,status,xrtTakeError());
}
static xerror* __xuiIconOperationSeal(xui_call_scope_t* scope,int status)
{
    xerror* first=xrtTakeError();
    if(status!=XUI_OK || first!=scope->_pFirstError || scope->iResult!=XUI_OK)
        xuiInternalCallScopeRecordOutcome(scope,status,first);
    return first;
}
static int __xuiIconOperationFinish(xui_call_scope_t* scope,int status,xerror* first)
{
    xerror* tail=xrtTakeError();
    if(tail!=scope->_pFirstError || scope->iResult!=XUI_OK)
        xuiInternalCallScopeRecordOutcome(scope,XUI_OK,tail);
    xrtErrorFree(tail);
    /* EndOutcome keeps the original owned diagnostic for a failed native
     * return, even when ending the scope retires its independent reference. */
    return xuiInternalCallScopeEndRestored(scope,status,first);
}
int xuiInternalIconOperationEnd(xui_icon icon,xui_call_scope_t* scope,int status)
{
    xerror* first=__xuiIconOperationSeal(scope,status);
    __xuiIconReleaseOwner(icon);
    return __xuiIconOperationFinish(scope,status,first);
}
static int __xuiIconCategoryOperationEnd(xui_icon_category category,xui_call_scope_t* scope,int status)
{
    xerror* first=__xuiIconOperationSeal(scope,status);
    __xuiIconCategoryReleaseOwner(category);
    return __xuiIconOperationFinish(scope,status,first);
}

static void __xuiIconCustomDrop(xui_context context,xui_icon_custom_owned_t* group,int* status,xerror** first)
{
    if(!group)return;
    xui_icon_owned_callback_t* slots[]={&group->draw,&group->measure,&group->prepare,&group->destroy};
    for(size_t i=0;i<4;++i){
        int next=xuiInternalCallbackOwnerDropOutcome(context,&slots[i]->tOwner,*status,*first);
        xerror* error=xrtTakeError();
        if(next!=XUI_OK || error){
            if(*status==XUI_OK){*status=next!=XUI_OK?next:XUI_ERROR_CALLBACK_FAILED;*first=error;}
            else xrtErrorFree(error);
        }
    }
    xrtFree(group);
}
static void __xuiIconCustomFinalize(xui_icon icon)
{
    xui_context context=icon->pContext;xui_icon_custom_owned_t* group=__xuiIconCustomOwned(icon);
    icon->tCustom.iSize=sizeof(icon->tCustom);icon->tCustom.pUser=NULL;
    /* Cleanup admission accepts a closing Context and isolates inherited TLS.
     * Its enclosing native destructor still owns the carrier if admission
     * fails. Every acquired owner is consumed once on all paths. */
    xui_call_scope_t scope={0};int status=xuiInternalCleanupCallScopeBegin(context,&scope);
    if(status==XUI_OK && icon->tCustom.onDestroy)
        icon->tCustom.onDestroy(icon,group->destroy.pUser);
    xerror* first=xrtTakeError();
    if(status==XUI_OK && first)status=XUI_ERROR_CALLBACK_FAILED;
    if(scope.pContext)xuiInternalCallScopeRecordOutcome(&scope,status,first);
    else xuiInternalContextRecordOutcome(context,status,first);
    __xuiIconCustomDrop(context,group,&status,&first);
    if(scope.pContext)status=xuiInternalCallScopeEndOutcome(&scope,status,&first);
    (void)status;xrtSetErrorTake(first);
}

static void __xuiIconCategoryChanged(xui_icon_category pCategory)
{
	if ( !__xuiIconCategoryValid(pCategory) ) {
		return;
	}
	if ( pCategory->iUpdateDepth > 0 ) {
		pCategory->bUpdateDirty = 1;
		return;
	}
	pCategory->iGeneration++;
	if ( pCategory->iGeneration == 0 ) pCategory->iGeneration = 1;
	pCategory->pContext->iIconGeneration++;
	if ( pCategory->pContext->iIconGeneration == 0 ) {
		pCategory->pContext->iIconGeneration = 1;
	}
	xuiInternalContextBumpGeneration(pCategory->pContext);
	(void)xuiInternalContextInvalidateAll(pCategory->pContext);
}

static void __xuiIconChanged(xui_icon pIcon, int bClearCache)
{
	if ( !__xuiIconValid(pIcon) ) {
		return;
	}
	if ( bClearCache ) {
		__xuiIconClearCache(pIcon);
		if ( (pIcon->iSourceType == XUI_ICON_SOURCE_RASTER_FILE) ||
		     (pIcon->iSourceType == XUI_ICON_SOURCE_RASTER_MEMORY) ) {
			__xuiIconClearLoadedSurface(pIcon);
		}
	}
	pIcon->iGeneration++;
	if ( pIcon->iGeneration == 0 ) pIcon->iGeneration = 1;
	if ( __xuiIconCategoryValid(pIcon->pCategory) ) {
		__xuiIconCategoryChanged(pIcon->pCategory);
	} else {
		xuiInternalContextBumpGeneration(pIcon->pContext);
		(void)xuiInternalContextInvalidateAll(pIcon->pContext);
	}
}

static uint32_t __xuiIconColorMultiply(uint32_t iA, uint32_t iB)
{
	uint32_t iR;
	uint32_t iG;
	uint32_t iBlue;
	uint32_t iAlpha;

	iR = ((((iA >> 24) & 0xFFu) * ((iB >> 24) & 0xFFu)) + 127u) / 255u;
	iG = ((((iA >> 16) & 0xFFu) * ((iB >> 16) & 0xFFu)) + 127u) / 255u;
	iBlue = ((((iA >> 8) & 0xFFu) * ((iB >> 8) & 0xFFu)) + 127u) / 255u;
	iAlpha = (((iA & 0xFFu) * (iB & 0xFFu)) + 127u) / 255u;
	return (iR << 24) | (iG << 16) | (iBlue << 8) | iAlpha;
}

static int __xuiIconGetSurfaceDesc(xui_icon pIcon, xui_surface pSurface, xui_surface_desc_t* pDesc)
{
	xui_proxy pProxy;
	int iRet;

	if ( !__xuiIconValid(pIcon) || pSurface == NULL || pDesc == NULL )
		return XUI_ERROR_INVALID_ARGUMENT;
	if ( !pIcon->pContext->bHasProxy ) return XUI_ERROR_NOT_INITIALIZED;
	pProxy = xuiInternalContextGetProxy(pIcon->pContext);
	if ( pProxy->surfaceGetDesc == NULL ) {
		return XUI_ERROR_UNSUPPORTED;
	}
	memset(pDesc, 0, sizeof(*pDesc));
	iRet = xuiInternalXgeSurfaceGetDesc(pProxy, pSurface, pDesc);
	if ( iRet == XUI_OK && (pDesc->iWidth <= 0 || pDesc->iHeight <= 0) )
		return XUI_ERROR_BACKEND_FAILED;
	return iRet;
}

static int __xuiIconEnsureRasterSurface(xui_icon pIcon)
{
	xui_proxy pProxy;
	xui_surface pSurface;
	int iRet;

	if ( pIcon->pSurface != NULL ) {
		return XUI_OK;
	}
	if ( !pIcon->pContext->bHasProxy ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	pProxy = xuiInternalContextGetProxy(pIcon->pContext);
	pSurface = NULL;
	if ( pIcon->iSourceType == XUI_ICON_SOURCE_RASTER_FILE ) {
		if ( pProxy->surfaceLoadFile == NULL ) return XUI_ERROR_UNSUPPORTED;
		iRet = xuiInternalXgeSurfaceLoadFile(pProxy, &pSurface, pIcon->sPath, 0);
	} else {
		if ( pProxy->surfaceLoadMemory == NULL ) return XUI_ERROR_UNSUPPORTED;
		iRet = xuiInternalXgeSurfaceLoadMemory(pProxy, &pSurface, pIcon->pMemory,
			pIcon->iMemorySize, 0);
	}
	if ( iRet != XUI_OK || pSurface == NULL ) {
		if ( pSurface != NULL ) __xuiIconDestroySurface(pIcon, pSurface);
		return (iRet != XUI_OK) ? iRet : XUI_ERROR_BACKEND_FAILED;
	}
	pIcon->pSurface = pSurface;
	pIcon->bOwnSurface = 1;
	return XUI_OK;
}

static int __xuiIconPixelSize(xui_icon pIcon, float fWidth, float fHeight, int* pWidth, int* pHeight)
{
	float fDpi;

	if ( !__xuiIconFloatPositive(fWidth) || !__xuiIconFloatPositive(fHeight) ||
	     (pWidth == NULL) || (pHeight == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	fDpi = pIcon->pContext->fDpiScale;
	if ( !__xuiIconFloatPositive(fDpi) ) fDpi = 1.0f;
	*pWidth = xuiInternalPixelCeil(fWidth * fDpi);
	*pHeight = xuiInternalPixelCeil(fHeight * fDpi);
	if ( *pWidth < 1 ) *pWidth = 1;
	if ( *pHeight < 1 ) *pHeight = 1;
	return XUI_OK;
}

static xui_icon_cache_entry_t* __xuiIconFindCache(xui_icon pIcon, int iWidth, int iHeight)
{
	int i;

	for ( i = 0; i < pIcon->iCacheCount; i++ ) {
		if ( (pIcon->pCache[i].iPixelWidth == iWidth) &&
		     (pIcon->pCache[i].iPixelHeight == iHeight) &&
		     (pIcon->pCache[i].iDpiGeneration == pIcon->pContext->iDpiGeneration) ) {
			pIcon->iCacheClock++;
			if ( pIcon->iCacheClock == 0 ) pIcon->iCacheClock = 1;
			pIcon->pCache[i].iLastUse = pIcon->iCacheClock;
			return &pIcon->pCache[i];
		}
	}
	return NULL;
}

static int __xuiIconLoadSvgSurface(xui_icon pIcon, int iWidth, int iHeight, xui_surface* ppSurface)
{
	xui_proxy pProxy;
	int iRet;

	if ( (ppSurface == NULL) || !pIcon->pContext->bHasProxy ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	*ppSurface = NULL;
	pProxy = xuiInternalContextGetProxy(pIcon->pContext);
    if(pIcon->pContext->bXgeDefault){
        iRet=xuiInternalXgeLoadSvgIcon(pProxy,ppSurface,pIcon->sPath,pIcon->pMemory,pIcon->iMemorySize,iWidth,iHeight);
    } else if((pIcon->pContext->tProxyCaps.iCaps & XUI_PROXY_CAP_SVG_SURFACE)==0){
        return XUI_ERROR_UNSUPPORTED;
    } else if ( pIcon->iSourceType == XUI_ICON_SOURCE_SVG_FILE ) {
		if ( pProxy->surfaceLoadSvgFile == NULL ) return XUI_ERROR_UNSUPPORTED;
		iRet = pProxy->surfaceLoadSvgFile(pProxy, ppSurface, pIcon->sPath,
			iWidth, iHeight, 0);
	} else {
		if ( pProxy->surfaceLoadSvgMemory == NULL ) return XUI_ERROR_UNSUPPORTED;
		iRet = pProxy->surfaceLoadSvgMemory(pProxy, ppSurface, pIcon->pMemory,
			pIcon->iMemorySize, iWidth, iHeight, 0);
	}
	if ( iRet != XUI_OK || *ppSurface == NULL ) {
		if ( *ppSurface != NULL ) __xuiIconDestroySurface(pIcon, *ppSurface);
		*ppSurface = NULL;
		return (iRet != XUI_OK) ? iRet : XUI_ERROR_BACKEND_FAILED;
	}
	return XUI_OK;
}

static int __xuiIconEnsureSvgCache(xui_icon pIcon, int iWidth, int iHeight,
	float fLogicalWidth, float fLogicalHeight, xui_icon_cache_entry_t** ppEntry)
{
	xui_icon_cache_entry_t* pEntry;
	xui_icon_cache_entry_t* pNewCache;
	xui_surface pSurface;
	int iCapacity;
	int iReplace;
	int i;
	int iRet;

	if ( ppEntry == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppEntry = NULL;
	pEntry = __xuiIconFindCache(pIcon, iWidth, iHeight);
	if ( pEntry != NULL ) {
		*ppEntry = pEntry;
		return XUI_OK;
	}
    /* Keep the separately selected SVG loader indirect in optimized builds. */
    int (*loadSvg)(xui_icon,int,int,xui_surface*)=
        (int (*)(xui_icon,int,int,xui_surface*))xrtAtomicPtrLoad(&pIcon->onLoadSvg,XMEMORY_RELAXED);
    if(!loadSvg)return XUI_ERROR_UNSUPPORTED;
    iRet=loadSvg(pIcon,iWidth,iHeight,&pSurface);
	if ( iRet != XUI_OK ) return iRet;
	if ( pSurface == NULL ) return XUI_ERROR_BACKEND_FAILED;
	iCapacity = __xuiIconCacheCapacity(pIcon);
	if ( iCapacity <= 0 ) {
		__xuiIconDestroySurface(pIcon, pSurface);
		return XUI_ERROR_UNSUPPORTED;
	}
	if ( pIcon->iCacheCapacity != iCapacity ) {
		pNewCache = (xui_icon_cache_entry_t*)xrtMalloc(sizeof(*pNewCache) * (size_t)iCapacity);
		if ( pNewCache == NULL ) {
			__xuiIconDestroySurface(pIcon, pSurface);
			return XUI_ERROR_OUT_OF_MEMORY;
		}
		memset(pNewCache, 0, sizeof(*pNewCache) * (size_t)iCapacity);
		if ( pIcon->pCache != NULL ) {
			int iCopyCount;

			iCopyCount = pIcon->iCacheCount;
			if ( iCopyCount > iCapacity ) iCopyCount = iCapacity;
			memcpy(pNewCache, pIcon->pCache, sizeof(*pNewCache) * (size_t)iCopyCount);
			for ( i = iCopyCount; i < pIcon->iCacheCount; i++ ) {
				__xuiIconDestroySurface(pIcon, pIcon->pCache[i].pSurface);
			}
			xrtFree(pIcon->pCache);
			pIcon->iCacheCount = iCopyCount;
		}
		pIcon->pCache = pNewCache;
		pIcon->iCacheCapacity = iCapacity;
	}
	if ( pIcon->iCacheCount < pIcon->iCacheCapacity ) {
		iReplace = pIcon->iCacheCount++;
	} else {
		iReplace = 0;
		for ( i = 1; i < pIcon->iCacheCount; i++ ) {
			if ( pIcon->pCache[i].iLastUse < pIcon->pCache[iReplace].iLastUse ) {
				iReplace = i;
			}
		}
		__xuiIconDestroySurface(pIcon, pIcon->pCache[iReplace].pSurface);
	}
	pIcon->iCacheClock++;
	if ( pIcon->iCacheClock == 0 ) pIcon->iCacheClock = 1;
	pEntry = &pIcon->pCache[iReplace];
	memset(pEntry, 0, sizeof(*pEntry));
	pEntry->pSurface = pSurface;
	pEntry->iPixelWidth = iWidth;
	pEntry->iPixelHeight = iHeight;
	pEntry->fLogicalWidth = fLogicalWidth;
	pEntry->fLogicalHeight = fLogicalHeight;
	pEntry->iDpiGeneration = pIcon->pContext->iDpiGeneration;
	pEntry->iLastUse = pIcon->iCacheClock;
	*ppEntry = pEntry;
	return XUI_OK;
}

static int __xuiIconIntrinsicSizeDepth(xui_icon pIcon, xui_vec2_t* pSize, int iDepth)
{
	xui_surface pSurface;
	xui_surface_desc_t tSurfaceDesc;
	int iRet;

	if ( !__xuiIconValid(pIcon) || (pSize == NULL) || (iDepth > XUI_ICON_ALIAS_DEPTH_MAX) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSize->fX = 0.0f;
	pSize->fY = 0.0f;
	switch ( pIcon->iSourceType ) {
	case XUI_ICON_SOURCE_SVG_PATH:
		if ( __xuiIconFloatPositive(pIcon->tViewBox.fW) &&
		     __xuiIconFloatPositive(pIcon->tViewBox.fH) ) {
			pSize->fX = pIcon->tViewBox.fW;
			pSize->fY = pIcon->tViewBox.fH;
			return XUI_OK;
		}
		break;
	case XUI_ICON_SOURCE_RASTER_FILE:
	case XUI_ICON_SOURCE_RASTER_MEMORY:
		iRet = __xuiIconEnsureRasterSurface(pIcon);
		if ( iRet != XUI_OK ) return iRet;
		pSurface = pIcon->pSurface;
		goto surface_size;
	case XUI_ICON_SOURCE_SURFACE:
		pSurface = pIcon->pSurface;
		goto surface_size;
	case XUI_ICON_SOURCE_RESOURCE:
		{
			xui_resource pResource;

			pResource = xuiResourceFind(pIcon->pContext, pIcon->sPath);
			if ( (pResource == NULL) ||
			     (xuiResourceGetKind(pResource) != XUI_RESOURCE_SURFACE) ) {
				return XUI_ERROR_RESOURCE_FAILED;
			}
			pSurface = (xui_surface)xuiResourceGetHandle(pResource);
		}
		if ( pSurface == NULL ) {
			return XUI_ERROR_RESOURCE_FAILED;
		}
surface_size:
		if ( __xuiIconFloatPositive(pIcon->tSource.fW) &&
		     __xuiIconFloatPositive(pIcon->tSource.fH) ) {
			pSize->fX = pIcon->tSource.fW;
			pSize->fY = pIcon->tSource.fH;
			return XUI_OK;
		}
		iRet = __xuiIconGetSurfaceDesc(pIcon, pSurface, &tSurfaceDesc);
		if ( iRet != XUI_OK ) return iRet;
		pSize->fX = (float)tSurfaceDesc.iWidth;
		pSize->fY = (float)tSurfaceDesc.iHeight;
		return XUI_OK;
	case XUI_ICON_SOURCE_SVG_FILE:
	case XUI_ICON_SOURCE_SVG_MEMORY:
		if ( pIcon->iCacheCount > 0 ) {
			pSize->fX = pIcon->pCache[0].fLogicalWidth;
			pSize->fY = pIcon->pCache[0].fLogicalHeight;
			return XUI_OK;
		}
		break;
	case XUI_ICON_SOURCE_ALIAS:
		return __xuiIconIntrinsicSizeDepth(pIcon->pAlias, pSize, iDepth + 1);
	case XUI_ICON_SOURCE_CUSTOM:
		if ( pIcon->tCustom.onMeasure != NULL ) {
			xui_icon_custom_owned_t* owned=__xuiIconCustomOwned(pIcon);
			iRet = pIcon->tCustom.onMeasure(pIcon, pSize,
				owned?owned->measure.pUser:pIcon->tCustom.pUser);
			if ( iRet == XUI_OK &&
			     (!__xuiIconFloatPositive(pSize->fX) ||
			      !__xuiIconFloatPositive(pSize->fY)) )
				return XUI_ERROR_BACKEND_FAILED;
			return iRet;
		}
		break;
	default:
		break;
	}
	if ( __xuiIconCategoryValid(pIcon->pCategory) &&
	     (pIcon->pCategory->tDesc.iSizeMode == XUI_ICON_SIZE_FIXED) ) {
		pSize->fX = pIcon->pCategory->tDesc.fWidth;
		pSize->fY = pIcon->pCategory->tDesc.fHeight;
		return XUI_OK;
	}
	return XUI_ERROR_UNSUPPORTED;
}

typedef struct xui_icon_rect_t {
	float fX, fY, fW, fH;
} xui_icon_rect_t;

static xui_icon_rect_t __xuiIconCenteredRect(xui_icon_rect_t tOuter, float fWidth, float fHeight)
{
	xui_icon_rect_t tRect;

	tRect.fW = fWidth;
	tRect.fH = fHeight;
	tRect.fX = tOuter.fX + (tOuter.fW - fWidth) * 0.5f;
	tRect.fY = tOuter.fY + (tOuter.fH - fHeight) * 0.5f;
	return tRect;
}

static xui_icon_rect_t __xuiIconFitRect(xui_icon_rect_t tOuter, xui_vec2_t tSource, int iFitMode)
{
	float fScale;
	float fScaleX;
	float fScaleY;

	if ( !__xuiIconFloatPositive(tSource.fX) ||
	     !__xuiIconFloatPositive(tSource.fY) ||
	     (iFitMode == XUI_IMAGE_STRETCH) ||
	     (iFitMode == XUI_IMAGE_CUSTOM) ) {
		return tOuter;
	}
	if ( iFitMode == XUI_IMAGE_NATURAL ) {
		return __xuiIconCenteredRect(tOuter, tSource.fX, tSource.fY);
	}
	fScaleX = tOuter.fW / tSource.fX;
	fScaleY = tOuter.fH / tSource.fY;
	if ( iFitMode == XUI_IMAGE_COVER ) {
		fScale = (fScaleX > fScaleY) ? fScaleX : fScaleY;
	} else {
		fScale = (fScaleX < fScaleY) ? fScaleX : fScaleY;
		if ( (iFitMode == XUI_IMAGE_SCALE_DOWN) && (fScale > 1.0f) ) {
			fScale = 1.0f;
		}
	}
	return __xuiIconCenteredRect(tOuter, tSource.fX * fScale, tSource.fY * fScale);
}

static int __xuiIconResolveDrawRect(xui_icon pIcon, xui_rect_t tRect, const xui_icon_draw_desc_t* pDesc, xui_rect_t* pDrawRect)
{
	xui_vec2_t tSourceSize;
	xui_icon_rect_t tLayout;
	xui_icon_category_desc_t* pCategoryDesc;
	uint32_t iFlags;
	int iFitMode;
	int iRet;

	if ( pDrawRect == NULL || !__xuiIconDrawRectValid(tRect) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	tLayout = (xui_icon_rect_t){tRect.fX, tRect.fY, tRect.fW, tRect.fH};
	iFlags = (pDesc != NULL) ? pDesc->iFlags : 0u;
	iFitMode = (pDesc != NULL) ? pDesc->iFitMode : -1;
	pCategoryDesc = __xuiIconCategoryValid(pIcon->pCategory) ? &pIcon->pCategory->tDesc : NULL;
	if ( (pCategoryDesc != NULL) &&
	     (pCategoryDesc->iSizeMode == XUI_ICON_SIZE_FIXED) &&
	     ((iFlags & XUI_ICON_DRAW_IGNORE_CATEGORY_SIZE) == 0) ) {
		tLayout = __xuiIconCenteredRect(tLayout, pCategoryDesc->fWidth, pCategoryDesc->fHeight);
	}
	if ( (iFlags & XUI_ICON_DRAW_USE_SOURCE_SIZE) != 0 ) {
		iRet = __xuiIconIntrinsicSizeDepth(pIcon, &tSourceSize, 0);
		if ( iRet == XUI_OK ) {
			tLayout = __xuiIconCenteredRect(tLayout, tSourceSize.fX, tSourceSize.fY);
		}
	}
	if ( iFitMode < 0 ) {
		iFitMode = (pCategoryDesc != NULL) ? pCategoryDesc->iFitMode : XUI_IMAGE_CONTAIN;
	}
	iRet = __xuiIconIntrinsicSizeDepth(pIcon, &tSourceSize, 0);
	if ( iRet != XUI_OK ) {
		tSourceSize.fX = tLayout.fW;
		tSourceSize.fY = tLayout.fH;
	}
	tLayout = __xuiIconFitRect(tLayout, tSourceSize, iFitMode);
	*pDrawRect = xuiInternalRectFromFloatNearest(tLayout.fX, tLayout.fY, tLayout.fW, tLayout.fH);
	return XUI_OK;
}

static int __xuiIconPrepareDepth(xui_icon pIcon, float fWidth, float fHeight, int iDepth)
{
	xui_icon_cache_entry_t* pEntry;
	int iPixelWidth;
	int iPixelHeight;
	int iRet;

	if ( !__xuiIconValid(pIcon) || (iDepth > XUI_ICON_ALIAS_DEPTH_MAX) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( __xuiIconCategoryValid(pIcon->pCategory) &&
	     (pIcon->pCategory->tDesc.iSizeMode == XUI_ICON_SIZE_FIXED) ) {
		fWidth = pIcon->pCategory->tDesc.fWidth;
		fHeight = pIcon->pCategory->tDesc.fHeight;
	}
	if ( !__xuiIconFloatPositive(fWidth) || !__xuiIconFloatPositive(fHeight) ) {
		xui_vec2_t tSize;

		iRet = __xuiIconIntrinsicSizeDepth(pIcon, &tSize, 0);
		if ( iRet != XUI_OK ) {
			fWidth = XUI_ICON_DEFAULT_SIZE;
			fHeight = XUI_ICON_DEFAULT_SIZE;
		} else {
			fWidth = tSize.fX;
			fHeight = tSize.fY;
		}
	}
	switch ( pIcon->iSourceType ) {
	case XUI_ICON_SOURCE_RASTER_FILE:
	case XUI_ICON_SOURCE_RASTER_MEMORY:
		return __xuiIconEnsureRasterSurface(pIcon);
	case XUI_ICON_SOURCE_SVG_FILE:
	case XUI_ICON_SOURCE_SVG_MEMORY:
		iRet = __xuiIconPixelSize(pIcon, fWidth, fHeight, &iPixelWidth, &iPixelHeight);
		if ( iRet != XUI_OK ) return iRet;
		return __xuiIconEnsureSvgCache(pIcon, iPixelWidth, iPixelHeight, fWidth, fHeight, &pEntry);
	case XUI_ICON_SOURCE_ALIAS:
		return __xuiIconPrepareDepth(pIcon->pAlias, fWidth, fHeight, iDepth + 1);
	case XUI_ICON_SOURCE_CUSTOM:
		if ( pIcon->tCustom.onPrepare != NULL ) {
			xui_icon_custom_owned_t* owned=__xuiIconCustomOwned(pIcon);
			iRet = __xuiIconPixelSize(pIcon, fWidth, fHeight, &iPixelWidth, &iPixelHeight);
			if ( iRet != XUI_OK ) return iRet;
			return pIcon->tCustom.onPrepare(pIcon, iPixelWidth, iPixelHeight, owned?owned->prepare.pUser:pIcon->tCustom.pUser);
		}
		break;
	default:
		break;
	}
	return XUI_OK;
}

static int __xuiIconSurfaceAndSource(xui_icon pIcon, xui_surface* ppSurface, xui_rect_t* pSource)
{
	xui_surface_desc_t tDesc;
	xui_surface pSurface;
	int iRet;

	if ( (ppSurface == NULL) || (pSource == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( (pIcon->iSourceType == XUI_ICON_SOURCE_RASTER_FILE) ||
	     (pIcon->iSourceType == XUI_ICON_SOURCE_RASTER_MEMORY) ) {
		iRet = __xuiIconEnsureRasterSurface(pIcon);
		if ( iRet != XUI_OK ) return iRet;
		pSurface = pIcon->pSurface;
	} else if ( pIcon->iSourceType == XUI_ICON_SOURCE_SURFACE ) {
		pSurface = pIcon->pSurface;
	} else {
		xui_resource pResource;

		pResource = xuiResourceFind(pIcon->pContext, pIcon->sPath);
		if ( (pResource == NULL) ||
		     (xuiResourceGetKind(pResource) != XUI_RESOURCE_SURFACE) ) {
			return XUI_ERROR_RESOURCE_FAILED;
		}
		pSurface = (xui_surface)xuiResourceGetHandle(pResource);
	}
	if ( pSurface == NULL ) return XUI_ERROR_RESOURCE_FAILED;
	*pSource = pIcon->tSource;
	if ( !__xuiIconFloatPositive(pSource->fW) || !__xuiIconFloatPositive(pSource->fH) ) {
		iRet = __xuiIconGetSurfaceDesc(pIcon, pSurface, &tDesc);
		if ( iRet != XUI_OK ) return iRet;
		pSource->fX = 0.0f;
		pSource->fY = 0.0f;
		pSource->fW = tDesc.iWidth;
		pSource->fH = tDesc.iHeight;
	}
	*ppSurface = pSurface;
	return XUI_OK;
}

static int __xuiIconDrawDepth(xui_painter pPainter, xui_icon pIcon, xui_rect_t tRect, const xui_icon_draw_desc_t* pDesc, int iDepth, int bResolveRect)
{
	xui_icon_draw_desc_t tAliasDesc;
	xui_icon_cache_entry_t* pEntry;
	xui_path_style_t tStyle;
	xui_surface pSurface;
	xui_surface_desc_t tSurfaceDesc;
	xui_rect_t tSource;
	xui_rect_t tDrawRect;
	uint32_t iColor;
	int iPixelWidth;
	int iPixelHeight;
	int iRet;

	if ( !__xuiIconValid(pIcon) || (pPainter == NULL) ||
	     (pPainter->iMagic != XUI_PAINTER_MAGIC) ||
	     (pPainter->pContext != pIcon->pContext) ||
	     (iDepth > XUI_ICON_ALIAS_DEPTH_MAX) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	tDrawRect = tRect;
	if ( bResolveRect ) {
		iRet = __xuiIconResolveDrawRect(pIcon, tRect, pDesc, &tDrawRect);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( (tDrawRect.fW <= 0) || (tDrawRect.fH <= 0) ) return XUI_OK;
	iColor = (pDesc != NULL) ? pDesc->iColor : XUI_COLOR_WHITE;
	switch ( pIcon->iSourceType ) {
	case XUI_ICON_SOURCE_SVG_PATH:
		tStyle = pIcon->tPathStyle;
		tStyle.iFillColor = __xuiIconColorMultiply(tStyle.iFillColor, iColor);
		tStyle.iStrokeColor = __xuiIconColorMultiply(tStyle.iStrokeColor, iColor);
		return xuiPainterDrawSvgPath(pPainter, pIcon->sPath, pIcon->tViewBox, tDrawRect, &tStyle, 0.25f);
	case XUI_ICON_SOURCE_SVG_FILE:
	case XUI_ICON_SOURCE_SVG_MEMORY:
		iRet = __xuiIconPixelSize(pIcon, tDrawRect.fW, tDrawRect.fH, &iPixelWidth, &iPixelHeight);
		if ( iRet != XUI_OK ) return iRet;
		iRet = __xuiIconEnsureSvgCache(pIcon, iPixelWidth, iPixelHeight,
			tDrawRect.fW, tDrawRect.fH, &pEntry);
		if ( iRet != XUI_OK ) return iRet;
		iRet = __xuiIconGetSurfaceDesc(pIcon, pEntry->pSurface, &tSurfaceDesc);
		if ( iRet != XUI_OK ) return iRet;
		tSource = (xui_rect_t){0, 0, tSurfaceDesc.iWidth, tSurfaceDesc.iHeight};
		return xuiPainterDrawSurface(pPainter, pEntry->pSurface, tSource, tDrawRect, iColor, 0);
	case XUI_ICON_SOURCE_RASTER_FILE:
	case XUI_ICON_SOURCE_RASTER_MEMORY:
	case XUI_ICON_SOURCE_SURFACE:
	case XUI_ICON_SOURCE_RESOURCE:
		iRet = __xuiIconSurfaceAndSource(pIcon, &pSurface, &tSource);
		if ( iRet != XUI_OK ) return iRet;
		return xuiPainterDrawSurface(pPainter, pSurface, tSource, tDrawRect, iColor, 0);
	case XUI_ICON_SOURCE_ALIAS:
		if ( !__xuiIconValid(pIcon->pAlias) ) return XUI_ERROR_RESOURCE_FAILED;
		if ( pDesc != NULL ) {
			tAliasDesc = *pDesc;
		} else {
			xuiIconDrawDescDefault(&tAliasDesc);
		}
		tAliasDesc.iFlags |= XUI_ICON_DRAW_IGNORE_CATEGORY_SIZE;
		return __xuiIconDrawDepth(pPainter, pIcon->pAlias, tDrawRect, &tAliasDesc, iDepth + 1, 0);
	case XUI_ICON_SOURCE_CUSTOM:
		if ( pIcon->tCustom.onDraw == NULL ) return XUI_ERROR_UNSUPPORTED;
		{
			xui_icon_custom_owned_t* owned=__xuiIconCustomOwned(pIcon);
			return pIcon->tCustom.onDraw(pIcon,pPainter,tDrawRect,pDesc,owned?owned->draw.pUser:pIcon->tCustom.pUser);
		}
	default:
		return XUI_ERROR_UNSUPPORTED;
	}
}

static int __xuiIconRegister(xui_icon_category pCategory, const char* sName, int iSourceType, const xui_icon_desc_t* pDesc, xui_icon* ppIcon)
{
	xui_icon pIcon;
	xui_icon* ppSlot;
	uint32_t* pExistingId;
	uint32_t* pStoredId;
	uint32_t iId;
	int iRet;

	if ( ppIcon != NULL ) *ppIcon = NULL;
	if ( !__xuiIconCategoryValid(pCategory) || (sName == NULL) || (sName[0] == '\0') ||
	     !__xuiIconDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pCategory->pContext->bDestroying || pCategory->pContext->bDestroyPending || pCategory->pContext->bCloseRequested )
		return XUI_ERROR_INVALID_STATE;
	pExistingId = (uint32_t*)xuiXrtMapGet(&pCategory->mapIcons, (void*)sName, (uint32_t)strlen(sName));
	if ( pExistingId != NULL ) return XUI_ERROR_ALREADY_INITIALIZED;
	pIcon = (xui_icon)xrtMalloc(sizeof(*pIcon));
	if ( pIcon == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	memset(pIcon, 0, sizeof(*pIcon));
	pIcon->sName = __xuiIconStringDuplicate(sName);
	if ( pIcon->sName == NULL ) {
		xrtFree(pIcon);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	if ( (pDesc != NULL) && (pDesc->sDisplayName != NULL) ) {
		pIcon->sDisplayName = __xuiIconStringDuplicate(pDesc->sDisplayName);
		if ( pIcon->sDisplayName == NULL ) {
			xrtFree(pIcon->sName);
			xrtFree(pIcon);
			return XUI_ERROR_OUT_OF_MEMORY;
		}
	}
	if ( (pDesc != NULL) && (pDesc->sTags != NULL) ) {
		pIcon->sTags = __xuiIconStringDuplicate(pDesc->sTags);
		if ( pIcon->sTags == NULL ) {
			if ( pIcon->sDisplayName != NULL ) xrtFree(pIcon->sDisplayName);
			xrtFree(pIcon->sName);
			xrtFree(pIcon);
			return XUI_ERROR_OUT_OF_MEMORY;
		}
	}
	pIcon->iMagic = XUI_ICON_MAGIC;
	pIcon->pContext = pCategory->pContext;
	pIcon->pCategory = pCategory;
	pIcon->iSourceType = iSourceType;
	pIcon->iFlags = (pDesc != NULL) ? pDesc->iFlags : 0u;
	pIcon->pUser = (pDesc != NULL) ? pDesc->pUser : NULL;
	pIcon->iGeneration = 1;
	pIcon->iRefCount = 1;
	pIcon->bRegistered = 1;
	iId = xuiXrtArrayAppendSpace(&pCategory->arrIcons, 1u);
	if ( iId == 0u ) {
		pIcon->iMagic = 0;
		if ( pIcon->sTags != NULL ) xrtFree(pIcon->sTags);
		if ( pIcon->sDisplayName != NULL ) xrtFree(pIcon->sDisplayName);
		xrtFree(pIcon->sName);
		xrtFree(pIcon);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	pIcon->iId = iId;
	ppSlot = (xui_icon*)xuiXrtArrayGet(&pCategory->arrIcons, iId);
	*ppSlot = pIcon;
	pStoredId = (uint32_t*)xuiXrtMapGetOrAdd(&pCategory->mapIcons, (void*)sName, (uint32_t)strlen(sName), NULL);
	if ( pStoredId == NULL ) {
		*ppSlot = NULL;
		pIcon->bRegistered = 0;
		pIcon->pCategory = NULL;
		pIcon->iMagic = 0;
		if ( pIcon->sTags != NULL ) xrtFree(pIcon->sTags);
		if ( pIcon->sDisplayName != NULL ) xrtFree(pIcon->sDisplayName);
		xrtFree(pIcon->sName);
		xrtFree(pIcon);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	*pStoredId = iId;
	pIcon->pNextAll = pIcon->pContext->pIcons;
	pIcon->pContext->pIcons = pIcon;
	pCategory->iIconCount++;
	__xuiIconCategoryChanged(pCategory);
	iRet = XUI_OK;
	if ( ppIcon != NULL ) *ppIcon = pIcon;
	return iRet;
}

static void __xuiIconRollbackRegistration(xui_icon pIcon)
{
	xui_icon_category pCategory;
	xui_icon* ppSlot;

	if ( !__xuiIconValid(pIcon) || !__xuiIconCategoryValid(pIcon->pCategory) ) return;
	pCategory = pIcon->pCategory;
	(void)xuiXrtMapRemove(&pCategory->mapIcons, pIcon->sName, (uint32_t)strlen(pIcon->sName));
	ppSlot = (xui_icon*)xuiXrtArrayGet(&pCategory->arrIcons, pIcon->iId);
	if ( ppSlot != NULL ) *ppSlot = NULL;
	if ( pCategory->iIconCount > 0 ) pCategory->iIconCount--;
	pIcon->bRegistered = 0;
	pIcon->pCategory = NULL;
	__xuiIconDestroyOne(pIcon);
	__xuiIconCategoryChanged(pCategory);
}

XUI_API void xuiIconCategoryDescDefault(xui_icon_category_desc_t* pDesc)
{
	if ( pDesc == NULL ) return;
	memset(pDesc, 0, sizeof(*pDesc));
	pDesc->iSize = sizeof(*pDesc);
	pDesc->iSizeMode = XUI_ICON_SIZE_FIXED;
	pDesc->fWidth = XUI_ICON_DEFAULT_SIZE;
	pDesc->fHeight = XUI_ICON_DEFAULT_SIZE;
	pDesc->iFitMode = XUI_IMAGE_CONTAIN;
	pDesc->iCacheCapacity = XUI_ICON_DEFAULT_CACHE_CAPACITY;
}

XUI_API void xuiIconDescDefault(xui_icon_desc_t* pDesc)
{
	if ( pDesc == NULL ) return;
	memset(pDesc, 0, sizeof(*pDesc));
	pDesc->iSize = sizeof(*pDesc);
}

XUI_API void xuiIconDrawDescDefault(xui_icon_draw_desc_t* pDesc)
{
	if ( pDesc == NULL ) return;
	memset(pDesc, 0, sizeof(*pDesc));
	pDesc->iSize = sizeof(*pDesc);
	pDesc->iColor = XUI_COLOR_WHITE;
	pDesc->iFitMode = -1;
}

bool xuiInternalContextIconValuesReady(xui_context context)
{
    for ( xui_icon icon = context->pIcons; icon != NULL; icon = icon->pNextAll )
        if ( !xuiInternalUserValueReady(icon->pUserValue) ) return false;
    return true;
}

int xuiInternalContextPrepareIconValues(xui_context context,bool* complete)
{
    *complete = true;
    int result = XUI_OK;
    xerror* first = NULL;
    for ( xui_icon icon = context->pIcons; icon != NULL; ) {
        xui_icon next = icon->pNextAll;
        if ( !xuiInternalUserValueReady(icon->pUserValue) ) {
            *complete = false;
        } else if ( icon->pUserValue != NULL ) {
            /* A value destructor can release a retained peer. Watch the
             * continuation across that callback and resume from the list if
             * the peer was removed. The Context is already logically closed. */
            bool bNextGone = false;
            xui_lifetime_link_t watch = {0};
            if ( next != NULL && xuiInternalLifetimeWatch(&next->pLifetimeLinks, &watch,
                    __xuiIconCreationGone, &bNextGone) != XUI_OK ) abort();
            xuiInternalRetireUserValue(context, &icon->pUserValue);
            xuiLifetimeUnwatch(&watch);
            xuiInternalContextCleanupOutcome(context, XUI_OK, &result, &first);
            if ( bNextGone ) next = context->pIcons;
        }
        icon = next;
    }
    xrtSetErrorTake(first);
    return result != XUI_OK ? result : *complete ? XUI_OK : XUI_STATUS_DEFERRED;
}

bool xuiInternalContextTraceIcons(xui_context context,xrtownershipvisitor visit,void* user)
{
    if(!context || !visit)return false;
    /* This Context physically owns every Icon carrier, including unregistered
     * alias-retained instances. Visit each actual Surface owner exactly once;
     * category/alias handles do not duplicate the Surface ownership slot. */
    for(xui_icon icon=context->pIcons;icon;icon=icon->pNextAll){
        if(icon->pUserValue && !visit(xrtValueOwnership(icon->pUserValue),user))return false;
        if(context->pOwnedProxy){
            if(icon->bOwnSurface && icon->pSurface && !visit(xuiSurfaceOwnership(icon->pSurface),user))return false;
            for(int i=0;i<icon->iCacheCount;++i)
                if(icon->pCache[i].pSurface && !visit(xuiSurfaceOwnership(icon->pCache[i].pSurface),user))return false;
        }
        xui_icon_custom_owned_t* group=__xuiIconCustomOwned(icon);
        if(group){
            const xui_callback_owner_t* owners[]={&group->draw.tOwner,&group->measure.tOwner,&group->prepare.tOwner,&group->destroy.tOwner};
            for(size_t i=0;i<4;++i)if(owners[i]->onHold && !visit(owners[i]->tReference,user))return false;
        }
    }
    return true;
}

static void __xuiIconContextDestroyObjects(xui_context pContext)
{
	if ( pContext == NULL ) return;
	while ( pContext->pIconCategories != NULL ) {
		xui_icon_category pCategory;

		pCategory = pContext->pIconCategories;
		pCategory->bRegistered = 0;
		__xuiIconCategoryDestroyOne(pCategory);
	}
	while ( pContext->pIcons != NULL ) {
		__xuiIconDestroyOne(pContext->pIcons);
	}
}

XUI_API int xuiIconCategoryCreate(xui_context pContext, const char* sName, const xui_icon_category_desc_t* pDesc, xui_icon_category* ppCategory)
{
	xui_icon_category_desc_t tDefaultDesc;
	xui_icon_category pCategory;
	xui_icon_category* ppSlot;
	void* pOld;
	uint32_t iSlot;

	if ( ppCategory != NULL ) *ppCategory = NULL;
	if ( !__xuiIconContextValid(pContext) || (sName == NULL) || (sName[0] == '\0') ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pContext->bDestroying || pContext->bDestroyPending || pContext->bCloseRequested )
		return XUI_ERROR_INVALID_STATE;
	if ( xuiXrtMapGetPtr(&pContext->mapIconCategories, (void*)sName, (uint32_t)strlen(sName)) != NULL ) {
		return XUI_ERROR_ALREADY_INITIALIZED;
	}
	if ( pDesc == NULL ) {
		xuiIconCategoryDescDefault(&tDefaultDesc);
		pDesc = &tDefaultDesc;
	}
	if ( !__xuiIconCategoryDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	pCategory = (xui_icon_category)xrtMalloc(sizeof(*pCategory));
	if ( pCategory == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	memset(pCategory, 0, sizeof(*pCategory));
	pCategory->sName = __xuiIconStringDuplicate(sName);
	if ( pCategory->sName == NULL ) {
		xrtFree(pCategory);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	pCategory->iMagic = XUI_ICON_CATEGORY_MAGIC;
	pCategory->pContext = pContext;
	pCategory->tDesc = *pDesc;
	pCategory->tDesc.iSize = sizeof(pCategory->tDesc);
	if ( pCategory->tDesc.iCacheCapacity == 0 ) {
		pCategory->tDesc.iCacheCapacity = XUI_ICON_DEFAULT_CACHE_CAPACITY;
	}
	pCategory->iGeneration = 1;
	pCategory->iRefCount = 1;
	pCategory->bRegistered = 1;
	xuiXrtMapInit(&pCategory->mapIcons, sizeof(uint32_t));
	xuiXrtArrayInit(&pCategory->arrIcons, sizeof(xui_icon));
	iSlot = xuiXrtArrayAppendSpace(&pContext->arrIconCategories, 1u);
	if ( iSlot == 0u ) {
		pCategory->iMagic = 0;
		xrtMapUnit(&pCategory->mapIcons);
		xrtArrayUnit(&pCategory->arrIcons);
		xrtFree(pCategory->sName);
		xrtFree(pCategory);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	ppSlot = (xui_icon_category*)xuiXrtArrayGet(&pContext->arrIconCategories, iSlot);
	*ppSlot = pCategory;
	pOld = NULL;
	if ( !xuiXrtMapSetPtr(&pContext->mapIconCategories, (void*)sName, (uint32_t)strlen(sName), pCategory, &pOld) ) {
		*ppSlot = NULL;
		pCategory->iMagic = 0;
		xrtMapUnit(&pCategory->mapIcons);
		xrtArrayUnit(&pCategory->arrIcons);
		xrtFree(pCategory->sName);
		xrtFree(pCategory);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	pCategory->pNextAll = pContext->pIconCategories;
	pContext->pIconCategories = pCategory;
	pContext->onDestroyIcons = __xuiIconContextDestroyObjects;
	pContext->iIconGeneration++;
	xuiInternalContextBumpGeneration(pContext);
	if ( ppCategory != NULL ) *ppCategory = pCategory;
	return XUI_OK;
}

XUI_API xui_icon_category xuiIconCategoryFind(xui_context pContext, const char* sName)
{
	if ( !__xuiIconContextValid(pContext) || (sName == NULL) || (sName[0] == '\0') ) {
		return NULL;
	}
	return (xui_icon_category)xuiXrtMapGetPtr(&pContext->mapIconCategories, (void*)sName, (uint32_t)strlen(sName));
}

static int __xuiIconCategoryRemove(xui_context pContext, const char* sName)
{
	xui_icon_category pCategory;
	uint32_t i;

	pCategory = xuiIconCategoryFind(pContext, sName);
	if ( pCategory == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	(void)xuiXrtMapRemove(&pContext->mapIconCategories, (void*)sName, (uint32_t)strlen(sName));
	for ( i = 1; i <= pContext->arrIconCategories.Count; i++ ) {
		xui_icon_category* ppCategory;

		ppCategory = (xui_icon_category*)xuiXrtArrayGet(&pContext->arrIconCategories, i);
		if ( (ppCategory != NULL) && (*ppCategory == pCategory) ) {
			*ppCategory = NULL;
			break;
		}
	}
	pCategory->bRegistered = 0;
	pContext->iIconGeneration++;
	xuiInternalContextBumpGeneration(pContext);
	(void)xuiInternalContextInvalidateAll(pContext);
	__xuiIconCategoryReleaseOwner(pCategory);
	return XUI_OK;
}

static void __xuiIconCategoryClear(xui_context pContext)
{
	uint32_t i;

	if ( !__xuiIconContextValid(pContext) ) return;
	for ( i = 1; i <= pContext->arrIconCategories.Count; i++ ) {
		xui_icon_category* ppCategory;

		ppCategory = (xui_icon_category*)xuiXrtArrayGet(&pContext->arrIconCategories, i);
		if ( (ppCategory != NULL) && (*ppCategory != NULL) ) {
			xui_icon_category pCategory;

			pCategory = *ppCategory;
			*ppCategory = NULL;
			pCategory->bRegistered = 0;
			__xuiIconCategoryReleaseOwner(pCategory);
		}
	}
	xrtMapUnit(&pContext->mapIconCategories);
	xuiXrtMapInit(&pContext->mapIconCategories, sizeof(void*));
	xrtArrayUnit(&pContext->arrIconCategories);
	xuiXrtArrayInit(&pContext->arrIconCategories, sizeof(xui_icon_category));
	pContext->iIconGeneration++;
	xuiInternalContextBumpGeneration(pContext);
	(void)xuiInternalContextInvalidateAll(pContext);
}

XUI_API int xuiIconCategoryGetCount(xui_context pContext)
{
	xui_icon_category pCategory;
	int iCount;

	if ( !__xuiIconContextValid(pContext) ) return 0;
	iCount = 0;
	for ( pCategory = pContext->pIconCategories; pCategory != NULL; pCategory = pCategory->pNextAll ) {
		if ( pCategory->bRegistered ) iCount++;
	}
	return iCount;
}

XUI_API xui_icon_category xuiIconCategoryGetAt(xui_context pContext, int iIndex)
{
	uint32_t i;
	int iActive;

	if ( !__xuiIconContextValid(pContext) || (iIndex < 0) ) return NULL;
	iActive = 0;
	for ( i = 1; i <= pContext->arrIconCategories.Count; i++ ) {
		xui_icon_category* ppCategory;

		ppCategory = (xui_icon_category*)xuiXrtArrayGet(&pContext->arrIconCategories, i);
		if ( (ppCategory != NULL) && (*ppCategory != NULL) ) {
			if ( iActive == iIndex ) return *ppCategory;
			iActive++;
		}
	}
	return NULL;
}

XUI_API int xuiIconCategoryAddRef(xui_icon_category pCategory)
{
	if ( !__xuiIconCategoryValid(pCategory) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pCategory->iRefCount == INT_MAX ) return XUI_ERROR_LIMIT_EXCEEDED;
	pCategory->iRefCount++;
	return XUI_OK;
}

static int __xuiIconCategoryRelease(xui_icon_category pCategory)
{
	if ( !__xuiIconCategoryValid(pCategory) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pCategory->bRegistered && (pCategory->iRefCount <= 1) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiIconCategoryReleaseOwner(pCategory);
	return XUI_OK;
}

XUI_API int xuiIconCategoryGetRefCount(xui_icon_category pCategory)
{
	return __xuiIconCategoryValid(pCategory) ? pCategory->iRefCount : 0;
}

XUI_API const char* xuiIconCategoryGetName(xui_icon_category pCategory)
{
	return __xuiIconCategoryMemoryValid(pCategory) ? pCategory->sName : NULL;
}

XUI_API uint32_t xuiIconCategoryGetGeneration(xui_icon_category pCategory)
{
	return __xuiIconCategoryValid(pCategory) ? pCategory->iGeneration : 0u;
}

XUI_API int xuiIconCategorySetDesc(xui_icon_category pCategory, const xui_icon_category_desc_t* pDesc)
{
	xui_icon_category_desc_t tDesc;
	uint32_t i;

	if ( !__xuiIconCategoryValid(pCategory) || !__xuiIconCategoryDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	tDesc = *pDesc;
	tDesc.iSize = sizeof(tDesc);
	if ( tDesc.iCacheCapacity == 0 )
		tDesc.iCacheCapacity = XUI_ICON_DEFAULT_CACHE_CAPACITY;
	xui_call_scope_t scope={0};
	int status=__xuiIconCategoryOperationBegin(pCategory,&scope);
	if(status!=XUI_OK)return status;
	if ( __xuiIconCategoryDescEqual(&pCategory->tDesc, &tDesc) )
		return __xuiIconCategoryOperationEnd(pCategory,&scope,XUI_OK);
	pCategory->tDesc = tDesc;
	for ( i = 1; i <= pCategory->arrIcons.Count; i++ ) {
		xui_icon* ppIcon;

		ppIcon = (xui_icon*)xuiXrtArrayGet(&pCategory->arrIcons, i);
		if ( (ppIcon != NULL) && (*ppIcon != NULL) ) {
			xui_icon icon=*ppIcon;xui_call_scope_t reading={0};
			status=xuiInternalIconOperationBegin(icon,&reading);
			if(status!=XUI_OK)break;
			__xuiIconClearCache(icon);
			status=xuiInternalIconOperationEnd(icon,&reading,XUI_OK);
			if(status!=XUI_OK || pCategory->pContext->bCloseRequested ||
			   pCategory->pContext->bDestroyPending)break;
		}
	}
	__xuiIconCategoryChanged(pCategory);
	return __xuiIconCategoryOperationEnd(pCategory,&scope,status);
}

XUI_API int xuiIconCategoryGetDesc(xui_icon_category pCategory, xui_icon_category_desc_t* pDesc)
{
	if ( !__xuiIconCategoryValid(pCategory) || (pDesc == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*pDesc = pCategory->tDesc;
	return XUI_OK;
}

XUI_API int xuiIconCategoryBeginUpdate(xui_icon_category pCategory)
{
	if ( !__xuiIconCategoryValid(pCategory) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pCategory->iUpdateDepth == INT_MAX ) return XUI_ERROR_LIMIT_EXCEEDED;
	pCategory->iUpdateDepth++;
	return XUI_OK;
}

XUI_API int xuiIconCategoryEndUpdate(xui_icon_category pCategory)
{
	if ( !__xuiIconCategoryValid(pCategory) || (pCategory->iUpdateDepth <= 0) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pCategory->iUpdateDepth--;
	if ( (pCategory->iUpdateDepth == 0) && pCategory->bUpdateDirty ) {
		pCategory->bUpdateDirty = 0;
		__xuiIconCategoryChanged(pCategory);
	}
	return XUI_OK;
}

XUI_API int xuiIconCategoryGetIconCount(xui_icon_category pCategory)
{
	return __xuiIconCategoryValid(pCategory) ? pCategory->iIconCount : 0;
}

XUI_API uint32_t xuiIconCategoryGetIconSlotCount(xui_icon_category pCategory)
{
	return __xuiIconCategoryValid(pCategory) ? pCategory->arrIcons.Count : 0u;
}

XUI_API xui_icon xuiIconCategoryGetIconAt(xui_icon_category pCategory, int iIndex)
{
	uint32_t i;
	int iActive;

	if ( !__xuiIconCategoryValid(pCategory) || (iIndex < 0) ) return NULL;
	iActive = 0;
	for ( i = 1; i <= pCategory->arrIcons.Count; i++ ) {
		xui_icon* ppIcon;

		ppIcon = (xui_icon*)xuiXrtArrayGet(&pCategory->arrIcons, i);
		if ( (ppIcon != NULL) && (*ppIcon != NULL) ) {
			if ( iActive == iIndex ) return *ppIcon;
			iActive++;
		}
	}
	return NULL;
}

static int __xuiIconCategoryPreload(xui_icon_category pCategory, float fWidth, float fHeight)
{
	uint32_t i;
	int iRet;

	if ( !__xuiIconCategoryValid(pCategory) ||
	     !__xuiIconFloatNonNegative(fWidth) ||
	     !__xuiIconFloatNonNegative(fHeight) ) return XUI_ERROR_INVALID_ARGUMENT;
	for ( i = 1; i <= pCategory->arrIcons.Count; i++ ) {
		xui_icon* ppIcon;

		ppIcon = (xui_icon*)xuiXrtArrayGet(&pCategory->arrIcons, i);
		if ( (ppIcon != NULL) && (*ppIcon != NULL) ) {
			iRet = xuiIconPrepare(*ppIcon, fWidth, fHeight);
			if ( iRet != XUI_OK ) return iRet;
		}
	}
	return XUI_OK;
}

XUI_API int xuiIconAddSvgPath(xui_icon_category pCategory, const char* sName, const char* sPath, xui_rect_t tViewBox, const xui_path_style_t* pStyle, const xui_icon_desc_t* pDesc, xui_icon* ppIcon)
{
	xui_path_style_t tDefaultStyle;
	xui_icon pIcon;
	int iRet;

	if ( ppIcon != NULL ) *ppIcon = NULL;
	if ( sPath == NULL || sPath[0] == '\0' ||
	     !__xuiIconDrawRectValid(tViewBox) ||
	     !__xuiIconPathStyleValid(pStyle) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = __xuiIconRegister(pCategory, sName, XUI_ICON_SOURCE_SVG_PATH, pDesc, &pIcon);
	if ( iRet != XUI_OK ) return iRet;
	pIcon->sPath = __xuiIconStringDuplicate(sPath);
	if ( pIcon->sPath == NULL ) {
		__xuiIconRollbackRegistration(pIcon);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	if ( pStyle == NULL ) {
		memset(&tDefaultStyle, 0, sizeof(tDefaultStyle));
		tDefaultStyle.iSize = sizeof(tDefaultStyle);
		tDefaultStyle.iFillColor = XUI_COLOR_WHITE;
		tDefaultStyle.iStrokeColor = XUI_COLOR_WHITE;
		tDefaultStyle.iFillRule = XUI_PATH_FILL_NON_ZERO;
		tDefaultStyle.iLineJoin = XUI_PATH_JOIN_MITER;
		tDefaultStyle.iLineCap = XUI_PATH_CAP_BUTT;
		pStyle = &tDefaultStyle;
	}
	pIcon->tViewBox = tViewBox;
	pIcon->tPathStyle = *pStyle;
	pIcon->tPathStyle.iSize = sizeof(pIcon->tPathStyle);
	if ( (pStyle->pDashPattern != NULL) && (pStyle->iDashCount > 0) ) {
		pIcon->pDashPattern = (float*)__xuiIconMemoryDuplicate(
			pStyle->pDashPattern,
			(int)((size_t)pStyle->iDashCount * sizeof(float)));
		if ( pIcon->pDashPattern == NULL ) {
			__xuiIconRollbackRegistration(pIcon);
			return XUI_ERROR_OUT_OF_MEMORY;
		}
		pIcon->tPathStyle.pDashPattern = pIcon->pDashPattern;
	}
	if ( ppIcon != NULL ) *ppIcon = pIcon;
	return XUI_OK;
}

XUI_API int xuiIconAddSvgFile(xui_icon_category pCategory, const char* sName, const char* sPath, const xui_icon_desc_t* pDesc, xui_icon* ppIcon)
{
	xui_icon pIcon;
	int iRet;

	if ( ppIcon != NULL ) *ppIcon = NULL;
	if ( (sPath == NULL) || (sPath[0] == '\0') ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = __xuiIconRegister(pCategory, sName, XUI_ICON_SOURCE_SVG_FILE, pDesc, &pIcon);
	if ( iRet != XUI_OK ) return iRet;
	xrtAtomicPtrInit(&pIcon->onLoadSvg,(void*)__xuiIconLoadSvgSurface);
	pIcon->sPath = __xuiIconStringDuplicate(sPath);
	if ( pIcon->sPath == NULL ) {
		__xuiIconRollbackRegistration(pIcon);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	if ( ppIcon != NULL ) *ppIcon = pIcon;
	return XUI_OK;
}

static int __xuiIconAddMemory(xui_icon_category pCategory, const char* sName, const void* pData, int iSize, int iSourceType, const xui_icon_desc_t* pDesc, xui_icon* ppIcon)
{
	xui_icon pIcon;
	int iRet;

	if ( ppIcon != NULL ) *ppIcon = NULL;
	if ( (pData == NULL) || (iSize <= 0) ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = __xuiIconRegister(pCategory, sName, iSourceType, pDesc, &pIcon);
	if ( iRet != XUI_OK ) return iRet;
	pIcon->pMemory = __xuiIconMemoryDuplicate(pData, iSize);
	if ( pIcon->pMemory == NULL ) {
		__xuiIconRollbackRegistration(pIcon);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	pIcon->iMemorySize = iSize;
	if ( ppIcon != NULL ) *ppIcon = pIcon;
	return XUI_OK;
}

XUI_API int xuiIconAddSvgMemory(xui_icon_category pCategory, const char* sName, const void* pData, int iSize, const xui_icon_desc_t* pDesc, xui_icon* ppIcon)
{
    xui_icon icon=NULL;
    if(ppIcon)*ppIcon=NULL;
    int result=__xuiIconAddMemory(pCategory,sName,pData,iSize,XUI_ICON_SOURCE_SVG_MEMORY,pDesc,&icon);
    if(result==XUI_OK){
        xrtAtomicPtrInit(&icon->onLoadSvg,(void*)__xuiIconLoadSvgSurface);
        if(ppIcon)*ppIcon=icon;
    }
    return result;
}

XUI_API int xuiIconAddRasterFile(xui_icon_category pCategory, const char* sName, const char* sPath, const xui_icon_desc_t* pDesc, xui_icon* ppIcon)
{
	xui_icon pIcon;
	int iRet;

	if ( ppIcon != NULL ) *ppIcon = NULL;
	if ( (sPath == NULL) || (sPath[0] == '\0') ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = __xuiIconRegister(pCategory, sName, XUI_ICON_SOURCE_RASTER_FILE, pDesc, &pIcon);
	if ( iRet != XUI_OK ) return iRet;
	pIcon->sPath = __xuiIconStringDuplicate(sPath);
	if ( pIcon->sPath == NULL ) {
		__xuiIconRollbackRegistration(pIcon);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	if ( ppIcon != NULL ) *ppIcon = pIcon;
	return XUI_OK;
}

XUI_API int xuiIconAddRasterMemory(xui_icon_category pCategory, const char* sName, const void* pData, int iSize, const xui_icon_desc_t* pDesc, xui_icon* ppIcon)
{
	return __xuiIconAddMemory(pCategory, sName, pData, iSize, XUI_ICON_SOURCE_RASTER_MEMORY, pDesc, ppIcon);
}

static inline int __xuiIconAddSurface(xui_icon_category pCategory, const char* sName, xui_surface pSurface, xui_rect_t tSource, uint32_t iSurfaceFlags, bool requireOwned, const xui_icon_desc_t* pDesc, xui_icon* ppIcon)
{
	xui_icon pIcon;
	int iRet;

	if ( ppIcon != NULL ) *ppIcon = NULL;
	if ( pSurface == NULL || !__xuiIconSourceRectValid(tSource) ||
	     (iSurfaceFlags & ~XUI_ICON_SURFACE_TAKE_OWNERSHIP) != 0u ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
    if(!__xuiIconCategoryValid(pCategory))return XUI_ERROR_INVALID_ARGUMENT;
    xui_context context=pCategory->pContext;
    if(requireOwned && !context->pOwnedProxy)return XUI_ERROR_INVALID_ARGUMENT;
    bool retained=false;
    if(context->pOwnedProxy){
        if(iSurfaceFlags&XUI_ICON_SURFACE_TAKE_OWNERSHIP){
            if(xuiSurfaceGetProxy(pSurface)!=context->pOwnedProxy ||
               !xuiInternalProxyResourceReady(pSurface,XUI_OWNED_SURFACE))return XUI_ERROR_INVALID_ARGUMENT;
        }else{
            iRet=xuiInternalSurfaceAdmit(context,pSurface);if(iRet!=XUI_OK)return iRet;retained=true;
        }
    }
	iRet = __xuiIconRegister(pCategory, sName, XUI_ICON_SOURCE_SURFACE, pDesc, &pIcon);
    if(iRet!=XUI_OK){
        xerror* first=xrtTakeError();
        if(retained)(void)xuiInternalSurfaceRelease(context,pSurface);
        xrtClearError();xrtSetErrorTake(first);return iRet;
    }
	pIcon->pSurface = pSurface;
	pIcon->tSource = tSource;
    pIcon->bOwnSurface=context->pOwnedProxy || (iSurfaceFlags&XUI_ICON_SURFACE_TAKE_OWNERSHIP);
	if ( ppIcon != NULL ) *ppIcon = pIcon;
	return XUI_OK;
}

XUI_API int xuiIconAddSurface(xui_icon_category pCategory, const char* sName, xui_surface pSurface, xui_rect_t tSource, uint32_t iSurfaceFlags, const xui_icon_desc_t* pDesc, xui_icon* ppIcon)
{
    return __xuiIconAddSurface(pCategory,sName,pSurface,tSource,iSurfaceFlags,false,pDesc,ppIcon);
}

XUI_API int xuiIconAddSurfaceShared(xui_icon_category pCategory, const char* sName, xui_surface pSurface, xui_rect_t tSource, const xui_icon_desc_t* pDesc, xui_icon* ppIcon)
{
    return __xuiIconAddSurface(pCategory,sName,pSurface,tSource,0,true,pDesc,ppIcon);
}

XUI_API int xuiIconAddResource(xui_icon_category pCategory, const char* sName, xui_resource pResource, xui_rect_t tSource, const xui_icon_desc_t* pDesc, xui_icon* ppIcon)
{
	xui_icon pIcon;
	const char* sResourceName;
	int iRet;

	if ( ppIcon != NULL ) *ppIcon = NULL;
	sResourceName = xuiResourceGetName(pResource);
	if ( !__xuiIconCategoryValid(pCategory) ||
	     (sResourceName == NULL) ||
	     (xuiResourceFind(pCategory->pContext, sResourceName) != pResource) ||
	     (xuiResourceGetKind(pResource) != XUI_RESOURCE_SURFACE) ||
	     (xuiResourceGetHandle(pResource) == NULL) ||
	     !__xuiIconSourceRectValid(tSource) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = __xuiIconRegister(pCategory, sName, XUI_ICON_SOURCE_RESOURCE, pDesc, &pIcon);
	if ( iRet != XUI_OK ) return iRet;
	pIcon->sPath = __xuiIconStringDuplicate(sResourceName);
	if ( pIcon->sPath == NULL ) {
		__xuiIconRollbackRegistration(pIcon);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	pIcon->tSource = tSource;
	if ( ppIcon != NULL ) *ppIcon = pIcon;
	return XUI_OK;
}

XUI_API int xuiIconAddAlias(xui_icon_category pCategory, const char* sName, xui_icon pTarget, const xui_icon_desc_t* pDesc, xui_icon* ppIcon)
{
	xui_icon pIcon;
	int iRet;

	if ( ppIcon != NULL ) *ppIcon = NULL;
	if ( !__xuiIconValid(pTarget) || !__xuiIconCategoryValid(pCategory) ||
	     (pTarget->pContext != pCategory->pContext) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = __xuiIconRegister(pCategory, sName, XUI_ICON_SOURCE_ALIAS, pDesc, &pIcon);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiIconAddRef(pTarget);
	if ( iRet != XUI_OK ) {
		__xuiIconRollbackRegistration(pIcon);
		return iRet;
	}
	pIcon->pAlias = pTarget;
	if ( ppIcon != NULL ) *ppIcon = pIcon;
	return XUI_OK;
}

XUI_API int xuiIconAddCustom(xui_icon_category pCategory, const char* sName, const xui_icon_custom_desc_t* pCustom, const xui_icon_desc_t* pDesc, xui_icon* ppIcon)
{
	xui_icon pIcon;
	int iRet;

	if ( ppIcon != NULL ) *ppIcon = NULL;
	if ( (pCustom == NULL) || (pCustom->iSize < sizeof(*pCustom)) ||
	     (pCustom->onDraw == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = __xuiIconRegister(pCategory, sName, XUI_ICON_SOURCE_CUSTOM, pDesc, &pIcon);
	if ( iRet != XUI_OK ) return iRet;
	pIcon->tCustom = *pCustom;
	pIcon->tCustom.iSize = sizeof(pIcon->tCustom);
	if ( ppIcon != NULL ) *ppIcon = pIcon;
	return XUI_OK;
}

XUI_API int xuiIconAddCustomOwned(xui_icon_category category,const char* name,
    xui_icon_custom_draw_proc draw,void* drawUser,const xui_callback_owner_t* drawOwner,
    xui_icon_custom_measure_proc measure,void* measureUser,const xui_callback_owner_t* measureOwner,
    xui_icon_custom_prepare_proc prepare,void* prepareUser,const xui_callback_owner_t* prepareOwner,
    xui_icon_custom_destroy_proc destroy,void* destroyUser,const xui_callback_owner_t* destroyOwner,
    const xui_icon_desc_t* descriptor,xui_icon* output)
{
    if(output)*output=NULL;
    const xui_callback_owner_t* owners[]={drawOwner,measureOwner,prepareOwner,destroyOwner};
    const bool present[]={draw!=NULL,measure!=NULL,prepare!=NULL,destroy!=NULL};
    if(!draw || !name || !*name || !__xuiIconDescValid(descriptor))return XUI_ERROR_INVALID_ARGUMENT;
    for(size_t i=0;i<4;++i)
        if(!xuiInternalCallbackOwnerRawValid(owners[i]) || (!present[i] && owners[i] && owners[i]->onHold))return XUI_ERROR_INVALID_ARGUMENT;
    xui_call_scope_t scope={0};int status=__xuiIconCategoryOperationBegin(category,&scope);
    if(status!=XUI_OK)return status;
    xui_context context=category->pContext;
    bool registered=category->bRegistered;
    xui_icon_custom_owned_t* group=xrtCalloc(1,sizeof(*group));
    if(!group)return __xuiIconCategoryOperationEnd(category,&scope,XUI_ERROR_OUT_OF_MEMORY);
    xui_icon_owned_callback_t* slots[]={&group->draw,&group->measure,&group->prepare,&group->destroy};
    void* users[]={drawUser,measureUser,prepareUser,destroyUser};bool held[4]={false};
    for(size_t i=0;i<4;++i){slots[i]->pUser=users[i];if(owners[i])slots[i]->tOwner=*owners[i];}
    for(size_t i=0;i<4;++i){
        status=xuiInternalCallbackHoldFresh(&slots[i]->tOwner,&held[i]);
        if(status!=XUI_OK)break;
        if((registered && !category->bRegistered) || context->bCloseRequested || context->bDestroyPending || context->bDestroying){status=XUI_ERROR_INVALID_STATE;break;}
    }
    xui_icon icon=NULL;
    if(status==XUI_OK)status=__xuiIconRegister(category,name,XUI_ICON_SOURCE_CUSTOM,descriptor,&icon);
    if(status==XUI_OK){
        xrtownershipscope mutation={0};
        if(!xrtOwnershipMutationBegin(&mutation))status=XUI_ERROR_INVALID_STATE;
        else{
            icon->tCustom=(xui_icon_custom_desc_t){XUI_ICON_CUSTOM_OWNED_TAG,measure,prepare,draw,destroy,group};
            if(!xrtOwnershipScopeEnd(&mutation))abort();
            /* Hold may queue a state callback that retires the just-created
             * model when the outermost native receipt ends. Observe physical
             * expiry before handing a borrowed registry result to the caller. */
            bool gone=false;xui_lifetime_link_t watch={0};
            status=xuiIconLifetimeWatch(icon,&watch,__xuiIconCreationGone,&gone);
            if(status!=XUI_OK){
                xerror* first=xrtTakeError();xuiInternalCallScopeRecordOutcome(&scope,status,first);
                __xuiIconRollbackRegistration(icon);xrtClearError();xrtSetErrorTake(first);
                return __xuiIconCategoryOperationEnd(category,&scope,status);
            }
            status=__xuiIconCategoryOperationEnd(category,&scope,XUI_OK);
            if(!gone)xuiLifetimeUnwatch(&watch);
            if(gone){if(status==XUI_OK){status=XUI_ERROR_INVALID_STATE;xrtClearError();}}
            else if(output)*output=icon;
            return status;
        }
    }
    xerror* first=xrtTakeError();xuiInternalCallScopeRecordOutcome(&scope,status,first);
    if(icon)__xuiIconRollbackRegistration(icon);
    xrtClearError();
    for(size_t i=0;i<4;++i)if(!held[i])slots[i]->tOwner=(xui_callback_owner_t){0};
    __xuiIconCustomDrop(context,group,&status,&first);
    xrtSetErrorTake(first);
    return __xuiIconCategoryOperationEnd(category,&scope,status);
}

XUI_API xui_icon xuiIconFind(xui_icon_category pCategory, const char* sName)
{
	uint32_t* pId;

	if ( !__xuiIconCategoryValid(pCategory) || (sName == NULL) || (sName[0] == '\0') ) {
		return NULL;
	}
	pId = (uint32_t*)xuiXrtMapGet(&pCategory->mapIcons, (void*)sName, (uint32_t)strlen(sName));
	return (pId != NULL) ? xuiIconFindById(pCategory, *pId) : NULL;
}

XUI_API xui_icon xuiIconFindById(xui_icon_category pCategory, xui_icon_id iId)
{
	xui_icon* ppIcon;

	if ( !__xuiIconCategoryValid(pCategory) || (iId == XUI_ICON_ID_INVALID) ||
	     (iId > pCategory->arrIcons.Count) ) {
		return NULL;
	}
	ppIcon = (xui_icon*)xuiXrtArrayGet(&pCategory->arrIcons, iId);
	return (ppIcon != NULL) ? *ppIcon : NULL;
}

static int __xuiIconRemoveById(xui_icon_category pCategory, xui_icon_id iId, bool* accepted)
{
	xui_icon pIcon;
	xui_icon* ppIcon;

	pIcon = xuiIconFindById(pCategory, iId);
	if ( pIcon == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !__xuiIconReleaseReady(pIcon) ) return XUI_ERROR_BUSY;
	if ( accepted != NULL ) *accepted = true;
	(void)xuiXrtMapRemove(&pCategory->mapIcons, pIcon->sName, (uint32_t)strlen(pIcon->sName));
	ppIcon = (xui_icon*)xuiXrtArrayGet(&pCategory->arrIcons, iId);
	if ( ppIcon != NULL ) *ppIcon = NULL;
	if ( pCategory->iIconCount > 0 ) pCategory->iIconCount--;
	pIcon->bRegistered = 0;
	pIcon->pCategory = NULL;
	__xuiIconCategoryChanged(pCategory);
	__xuiIconReleaseOwner(pIcon);
	return XUI_OK;
}

XUI_API int xuiIconRemove(xui_icon_category pCategory, const char* sName)
{
	xui_icon pIcon;

	pIcon = xuiIconFind(pCategory, sName);
	return (pIcon != NULL) ? xuiIconRemoveById(pCategory, pIcon->iId) : XUI_ERROR_INVALID_ARGUMENT;
}

static void __xuiIconClear(xui_icon_category pCategory)
{
	uint32_t i;

	if ( !__xuiIconCategoryValid(pCategory) ) return;
	for ( i = 1; i <= pCategory->arrIcons.Count; i++ ) {
		xui_icon* ppIcon;

		ppIcon = (xui_icon*)xuiXrtArrayGet(&pCategory->arrIcons, i);
		if ( (ppIcon != NULL) && (*ppIcon != NULL) ) {
			xui_icon pIcon;

			pIcon = *ppIcon;
			*ppIcon = NULL;
			pIcon->bRegistered = 0;
			pIcon->pCategory = NULL;
			__xuiIconReleaseOwner(pIcon);
		}
	}
	pCategory->iIconCount = 0;
	xrtMapUnit(&pCategory->mapIcons);
	xuiXrtMapInit(&pCategory->mapIcons, sizeof(uint32_t));
	__xuiIconCategoryChanged(pCategory);
}

XUI_API int xuiIconAddRef(xui_icon pIcon)
{
	if ( !__xuiIconValid(pIcon) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pIcon->iRefCount == INT_MAX ) return XUI_ERROR_LIMIT_EXCEEDED;
	pIcon->iRefCount++;
	return XUI_OK;
}

static int __xuiIconRelease(xui_icon pIcon)
{
	if ( !__xuiIconValid(pIcon) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pIcon->bRegistered && (pIcon->iRefCount <= 1) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( !__xuiIconReleaseReady(pIcon) ) return XUI_ERROR_BUSY;
	__xuiIconReleaseOwner(pIcon);
	return XUI_OK;
}

XUI_API int xuiIconGetRefCount(xui_icon pIcon)
{
	return __xuiIconValid(pIcon) ? pIcon->iRefCount : 0;
}

XUI_API xui_icon_id xuiIconGetId(xui_icon pIcon)
{
	return __xuiIconMemoryValid(pIcon) ? pIcon->iId : XUI_ICON_ID_INVALID;
}

XUI_API const char* xuiIconGetName(xui_icon pIcon)
{
	return __xuiIconMemoryValid(pIcon) ? pIcon->sName : NULL;
}

XUI_API const char* xuiIconGetDisplayName(xui_icon pIcon)
{
	if ( !__xuiIconMemoryValid(pIcon) ) return NULL;
	return (pIcon->sDisplayName != NULL) ? pIcon->sDisplayName : pIcon->sName;
}

XUI_API const char* xuiIconGetTags(xui_icon pIcon)
{
	return __xuiIconMemoryValid(pIcon) ? pIcon->sTags : NULL;
}

XUI_API int xuiIconGetSourceType(xui_icon pIcon)
{
	return __xuiIconMemoryValid(pIcon) ? pIcon->iSourceType : 0;
}

XUI_API uint32_t xuiIconGetGeneration(xui_icon pIcon)
{
	return __xuiIconMemoryValid(pIcon) ? pIcon->iGeneration : 0u;
}

XUI_API void* xuiIconGetUser(xui_icon pIcon)
{
	return __xuiIconMemoryValid(pIcon) ? pIcon->pUser : NULL;
}

XUI_API int xuiIconSetUserValue(xui_icon pIcon, xvalue* pValue)
{
    xui_call_scope_t scope = {0};
    int status = xuiInternalIconOperationBegin(pIcon, &scope);
    if ( status != XUI_OK ) return status;
    status = xuiInternalSetUserValue(pIcon->pContext, &pIcon->pUserValue, pValue);
    return xuiInternalIconOperationEnd(pIcon, &scope, status);
}

XUI_API int xuiIconGetUserValue(xui_icon pIcon, xvalue** ppValue)
{
    if ( ppValue == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
    *ppValue = NULL;
    if ( !__xuiIconValid(pIcon) ) return XUI_ERROR_INVALID_ARGUMENT;
    xui_context context = pIcon->pContext;
    if ( context->pOwnedProxy != NULL && !xuiInternalProxyCreator(context->pOwnedProxy) )
        return XUI_ERROR_BUSY;
    if ( context->bCloseRequested ) return XUI_ERROR_INVALID_STATE;
    return xuiInternalGetUserValue(context, &pIcon->pUserValue, ppValue);
}

XUI_API uint32_t xuiIconGetFlags(xui_icon pIcon)
{
	return __xuiIconMemoryValid(pIcon) ? pIcon->iFlags : 0u;
}

XUI_API int xuiIconSetMetadata(xui_icon pIcon, const xui_icon_desc_t* pDesc)
{
	char* sDisplayName;
	char* sTags;

	if ( !__xuiIconValid(pIcon) || (pDesc == NULL) || !__xuiIconDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( __xuiIconStringEqual(pIcon->sDisplayName, pDesc->sDisplayName) &&
	     __xuiIconStringEqual(pIcon->sTags, pDesc->sTags) &&
	     pIcon->iFlags == pDesc->iFlags && pIcon->pUser == pDesc->pUser ) {
		return XUI_OK;
	}
	sDisplayName = __xuiIconStringDuplicate(pDesc->sDisplayName);
	if ( (pDesc->sDisplayName != NULL) && (sDisplayName == NULL) ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	sTags = __xuiIconStringDuplicate(pDesc->sTags);
	if ( (pDesc->sTags != NULL) && (sTags == NULL) ) {
		if ( sDisplayName != NULL ) xrtFree(sDisplayName);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	if ( pIcon->sDisplayName != NULL ) xrtFree(pIcon->sDisplayName);
	if ( pIcon->sTags != NULL ) xrtFree(pIcon->sTags);
	pIcon->sDisplayName = sDisplayName;
	pIcon->sTags = sTags;
	pIcon->iFlags = pDesc->iFlags;
	pIcon->pUser = pDesc->pUser;
	__xuiIconChanged(pIcon, 0);
	return XUI_OK;
}

XUI_API int xuiIconTouch(xui_icon pIcon)
{
	xui_call_scope_t scope={0};int status=xuiInternalIconOperationBegin(pIcon,&scope);
	if(status!=XUI_OK)return status;
	__xuiIconChanged(pIcon, 1);
	return xuiInternalIconOperationEnd(pIcon,&scope,XUI_OK);
}

XUI_API int xuiIconGetIntrinsicSize(xui_icon pIcon, xui_vec2_t* pSize)
{
	if ( pSize != NULL ) {
		pSize->fX = 0.0f;
		pSize->fY = 0.0f;
	}
    xui_call_scope_t scope={0};int status=xuiInternalIconOperationBegin(pIcon,&scope);
    if(status!=XUI_OK)return status;
    status=__xuiIconIntrinsicSizeDepth(pIcon,pSize,0);
    return xuiInternalIconOperationEnd(pIcon,&scope,status);
}

XUI_API int xuiIconPrepare(xui_icon pIcon, float fWidth, float fHeight)
{
	if ( !__xuiIconFloatNonNegative(fWidth) ||
	     !__xuiIconFloatNonNegative(fHeight) ) return XUI_ERROR_INVALID_ARGUMENT;
    xui_call_scope_t scope={0};int status=xuiInternalIconOperationBegin(pIcon,&scope);
    if(status!=XUI_OK)return status;
    status=__xuiIconPrepareDepth(pIcon,fWidth,fHeight,0);
    return xuiInternalIconOperationEnd(pIcon,&scope,status);
}

XUI_API int xuiIconDraw(xui_painter pPainter, xui_icon pIcon, xui_rect_t tRect, const xui_icon_draw_desc_t* pDesc)
{
	if ( !__xuiIconDrawDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
    xui_call_scope_t scope={0};int status=xuiInternalIconOperationBegin(pIcon,&scope);
    if(status!=XUI_OK)return status;
    status=__xuiIconDrawDepth(pPainter,pIcon,tRect,pDesc,0,1);
    return xuiInternalIconOperationEnd(pIcon,&scope,status);
}

XUI_API int xuiIconCategoryPreload(xui_icon_category category,float width,float height)
{
    xui_call_scope_t scope={0};int status=__xuiIconCategoryOperationBegin(category,&scope);
    if(status!=XUI_OK)return status;
    status=__xuiIconCategoryPreload(category,width,height);
    return __xuiIconCategoryOperationEnd(category,&scope,status);
}

XUI_API int xuiIconDrawById(xui_painter pPainter, xui_icon_category pCategory, xui_icon_id iId, xui_rect_t tRect, const xui_icon_draw_desc_t* pDesc)
{
	xui_icon pIcon;

	pIcon = xuiIconFindById(pCategory, iId);
	return (pIcon != NULL) ? xuiIconDraw(pPainter, pIcon, tRect, pDesc) : XUI_ERROR_INVALID_ARGUMENT;
}

XUI_API int xuiIconDrawByName(xui_painter pPainter, xui_icon_category pCategory, const char* sName, xui_rect_t tRect, const xui_icon_draw_desc_t* pDesc)
{
	xui_icon pIcon;

	pIcon = xuiIconFind(pCategory, sName);
	return (pIcon != NULL) ? xuiIconDraw(pPainter, pIcon, tRect, pDesc) : XUI_ERROR_INVALID_ARGUMENT;
}


/* A custom finalizer can request Context destruction. Keep the canonical
 * native receipt until the releasing body has finished reading its arrays,
 * strings and callback tail. No native object layout, registry or heap pin
 * is added; read-only and non-destructive paths retain their existing cost. */
XUI_API int xuiIconCategoryRemove(xui_context context,const char* name)
{
    xui_call_scope_t scope={0};int status=xuiCallScopeBegin(context,&scope);
    if(status!=XUI_OK)return status;
    status=__xuiIconCategoryRemove(context,name);
    return xuiInternalCallScopeEndRestored(&scope,status,xrtTakeError());
}
XUI_API void xuiIconCategoryClear(xui_context context)
{
    xui_call_scope_t scope={0};if(xuiCallScopeBegin(context,&scope)!=XUI_OK)return;
    __xuiIconCategoryClear(context);
    (void)xuiInternalCallScopeEndRestored(&scope,XUI_OK,xrtTakeError());
}
XUI_API int xuiIconCategoryRelease(xui_icon_category category)
{
    if(!__xuiIconCategoryValid(category))return XUI_ERROR_INVALID_ARGUMENT;
    xui_call_scope_t scope={0};int status=xuiCallScopeBegin(category->pContext,&scope);
    if(status!=XUI_OK)return status;
    status=__xuiIconCategoryRelease(category);
    return xuiInternalCallScopeEndRestored(&scope,status,xrtTakeError());
}
XUI_API int xuiIconRemoveById(xui_icon_category category,xui_icon_id id)
{
    if(!__xuiIconCategoryValid(category))return XUI_ERROR_INVALID_ARGUMENT;
    xui_call_scope_t scope={0};int status=xuiCallScopeBegin(category->pContext,&scope);
    if(status!=XUI_OK)return status;
    status=__xuiIconRemoveById(category,id,NULL);
    return xuiInternalCallScopeEndRestored(&scope,status,xrtTakeError());
}
XUI_API void xuiIconClear(xui_icon_category category)
{
    if(!__xuiIconCategoryValid(category))return;
    xui_call_scope_t scope={0};if(xuiCallScopeBegin(category->pContext,&scope)!=XUI_OK)return;
    /* A finalizer may unregister this category or clear the Context registry.
     * The Context receipt alone does not retain the category's array. Keep
     * one temporary native reference until the complete clear body returns. */
    int status=xuiIconCategoryAddRef(category);
    if(status!=XUI_OK){
        xrtSetErrorKind(status==XUI_ERROR_LIMIT_EXCEEDED ? XERR_RANGE:XERR_STATE);
        (void)xuiInternalCallScopeEndRestored(&scope,status,xrtTakeError());return;
    }
    __xuiIconClear(category);
    /* Seal a new body diagnostic before consuming the temporary reference.
     * Entry ambient errors are not new failures. Final cleanup may itself
     * invoke a destructor, whose failure must not replace the first error. */
    xerror* first=xrtTakeError();
    if(first!=scope._pFirstError || scope.iResult!=XUI_OK)
        xuiInternalCallScopeRecordOutcome(&scope,XUI_OK,first);
    __xuiIconCategoryReleaseOwner(category);
    xrtErrorFree(first);
    (void)xuiInternalCallScopeEndRestored(&scope,XUI_OK,xrtTakeError());
}
XUI_API int xuiIconRelease(xui_icon icon)
{
    if(!__xuiIconValid(icon))return XUI_ERROR_INVALID_ARGUMENT;
    xui_call_scope_t scope={0};int status=xuiCallScopeBegin(icon->pContext,&scope);
    if(status!=XUI_OK)return status;
    status=__xuiIconRelease(icon);
    return xuiInternalCallScopeEndRestored(&scope,status,xrtTakeError());
}

/* Caller-owned observer storage; no allocation or native owning edge. */
XUI_API int xuiIconCategoryLifetimeWatch(xui_icon_category category,xui_lifetime_link_t* link,xui_lifetime_invalidate_proc invalidate,void* user)
{
    if(!__xuiIconCategoryMemoryValid(category) || !link || !invalidate)return XUI_ERROR_INVALID_ARGUMENT;
    xui_context context=category->pContext;
    if(context->pOwnedProxy && !xuiInternalProxyCreator(context->pOwnedProxy))return XUI_ERROR_BUSY;
    if(category->iMagic!=XUI_ICON_CATEGORY_MAGIC || context->bDestroying || context->bDestroyPending || context->bCloseRequested)return XUI_ERROR_INVALID_STATE;
    return xuiInternalLifetimeWatch(&category->pLifetimeLinks,link,invalidate,user);
}
XUI_API int xuiIconLifetimeWatch(xui_icon icon,xui_lifetime_link_t* link,xui_lifetime_invalidate_proc invalidate,void* user)
{
    if(!__xuiIconMemoryValid(icon) || !link || !invalidate)return XUI_ERROR_INVALID_ARGUMENT;
    xui_context context=icon->pContext;
    if(context->pOwnedProxy && !xuiInternalProxyCreator(context->pOwnedProxy))return XUI_ERROR_BUSY;
    if(icon->iMagic!=XUI_ICON_MAGIC || context->bDestroying || context->bDestroyPending || context->bCloseRequested)return XUI_ERROR_INVALID_STATE;
    return xuiInternalLifetimeWatch(&icon->pLifetimeLinks,link,invalidate,user);
}

struct xui_icon_reference_t {
	xui_lifetime_link_t tLink;
	void* pTarget;
	uint64_t iCreator;
	bool bCategory;
	bool bClosing;
};

static void __xuiIconReferenceInvalidate(void* user)
{
	xui_icon_reference_t* reference = user;
	reference->pTarget = NULL;
}

static int __xuiIconReferenceRetain(void* target, bool category, xui_icon_reference_t** out)
{
	if ( !out ) return XUI_ERROR_INVALID_ARGUMENT;
	*out = NULL;
	if ( !target ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_icon_reference_t* reference = xrtCalloc(1, sizeof(*reference));
	if ( !reference ) return XUI_ERROR_OUT_OF_MEMORY;
	reference->pTarget = target;
	reference->bCategory = category;
	reference->iCreator = xrtThreadCurrentId();
	int status = category ?
		xuiIconCategoryLifetimeWatch(target, &reference->tLink, __xuiIconReferenceInvalidate, reference) :
		xuiIconLifetimeWatch(target, &reference->tLink, __xuiIconReferenceInvalidate, reference);
	if ( status == XUI_OK ) {
		status = category ? xuiIconCategoryAddRef(target) : xuiIconAddRef(target);
		if ( status != XUI_OK ) xuiLifetimeUnwatch(&reference->tLink);
	}
	if ( status == XUI_OK ) *out = reference;
	else xrtFree(reference);
	return status;
}

XUI_API int xuiIconRetainReference(xui_icon icon, xui_icon_reference_t** out)
{
	return __xuiIconReferenceRetain(icon, false, out);
}

XUI_API int xuiIconCategoryRetainReference(xui_icon_category category, xui_icon_reference_t** out)
{
	return __xuiIconReferenceRetain(category, true, out);
}

XUI_API bool xuiIconReferenceIsLive(const xui_icon_reference_t* reference)
{
	return reference && reference->iCreator == xrtThreadCurrentId() && reference->pTarget && !reference->bClosing;
}

XUI_API int xuiIconReferenceReleaseOwnerChecked(xui_icon_reference_t* reference, bool* consumed)
{
	if ( !consumed ) return XUI_ERROR_INVALID_ARGUMENT;
	*consumed = false;
	if ( !reference ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( reference->iCreator != xrtThreadCurrentId() || reference->bClosing ) return XUI_ERROR_BUSY;
	if ( !reference->pTarget ) {
		*consumed = true;
		xrtFree(reference);
		return XUI_OK;
	}
	void* target = reference->pTarget;
	xui_context context = reference->bCategory ? ((xui_icon_category)target)->pContext : ((xui_icon)target)->pContext;
	xui_call_scope_t scope = {0};
	int status = xuiInternalCleanupCallScopeBegin(context, &scope);
	if ( status != XUI_OK ) return status;
	if ( !reference->bCategory && !__xuiIconReleaseReady(target) )
		return xuiInternalCallScopeEndRestored(&scope,XUI_ERROR_BUSY,NULL);
	reference->bClosing = true;
	*consumed = true;
	xuiLifetimeUnwatch(&reference->tLink);
	status = reference->bCategory ? __xuiIconCategoryRelease(target) : __xuiIconRelease(target);
	xrtFree(reference);
	return xuiInternalCallScopeEndRestored(&scope, status, xrtTakeError());
}

XUI_API int xuiIconReferenceRelease(xui_icon_reference_t* reference)
{
	bool consumed;
	return xuiIconReferenceReleaseOwnerChecked(reference, &consumed);
}

XUI_API int xuiIconCategoryRemoveOwnerChecked(xui_icon_category category,bool* accepted)
{
    if(!accepted)return XUI_ERROR_INVALID_ARGUMENT;
    *accepted=false;
    if(!__xuiIconCategoryValid(category))return XUI_ERROR_INVALID_ARGUMENT;
    xui_call_scope_t scope={0};int status=xuiCallScopeBegin(category->pContext,&scope);
    if(status!=XUI_OK)return status;
    if(category->bRegistered){
        if(xuiIconCategoryFind(category->pContext,category->sName)!=category)status=XUI_ERROR_INVALID_STATE;
        else{*accepted=true;status=__xuiIconCategoryRemove(category->pContext,category->sName);}
    }else *accepted=true;
    return xuiInternalCallScopeEndRestored(&scope,status,xrtTakeError());
}
XUI_API int xuiIconRemoveOwnerChecked(xui_icon icon,bool* accepted)
{
    if(!accepted)return XUI_ERROR_INVALID_ARGUMENT;
    *accepted=false;
    if(!__xuiIconValid(icon))return XUI_ERROR_INVALID_ARGUMENT;
    xui_call_scope_t scope={0};int status=xuiCallScopeBegin(icon->pContext,&scope);
    if(status!=XUI_OK)return status;
    if(icon->bRegistered){
        xui_icon_category category=icon->pCategory;
        if(!__xuiIconCategoryValid(category) || xuiIconFindById(category,icon->iId)!=icon)status=XUI_ERROR_INVALID_STATE;
        else status=__xuiIconRemoveById(category,icon->iId,accepted);
    }else *accepted=true;
    return xuiInternalCallScopeEndRestored(&scope,status,xrtTakeError());
}

#endif
