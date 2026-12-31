#include "xui_config.h"
#if XUI_ENABLE_TOAST
#include "xui_internal.h"
#include "xui_box.h"
#include "xui_callback_hold_internal.h"
#include "xui_native_accessibility_internal.h"
#include "xui_text_internal.h"
#include "xui_owned_manager.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#define XUI_TOAST_MAGIC 0x58544F41u

typedef struct xui_toast_item_t {
	int iId;
	int iType;
	uint64_t iAccessibleBase;
	char* sTitle;
	char* sMessage;
	float fDuration;
	float fElapsed;
	float fHeight;
	xui_rect_t tRect;
	xui_rect_t tIconRect;
	xui_rect_t tTitleRect;
	xui_rect_t tMessageRect;
	xui_rect_t tCloseRect;
	xui_toast_click_proc onClick;
	xui_callback_owner_t tClickOwner;
	void* pUser;
	int bClosing;
	int bAnnouncementCommitted;
	int iCloseReason;
	int iMessageLineCount;
} xui_toast_item_t;

typedef struct xui_toast_item_view_t {
	xui_toast pToast;
	int iSlot;
	int iPressedKey;
	uint32_t iFocusGeneration;
	int iPressedId;
} xui_toast_item_view_t;

typedef struct xui_toast_press_t {
	uint64_t iPointerId;
	int iPointerType;
	int iSlot;
	int iPressedId;
	int bPressedClose;
} xui_toast_press_t;

typedef struct xui_toast_model_t {
	xui_toast pOwner;
	uint64_t iExpectedRevision;
	xui_context pContext;
	xui_font pFont;
	xui_widget arrWidgets[XUI_TOAST_VISIBLE_CAPACITY];
	xui_toast_item_t arrActive[XUI_TOAST_VISIBLE_CAPACITY];
	xui_toast_item_t arrPending[XUI_TOAST_QUEUE_CAPACITY];
	xui_toast_metrics_t tMetrics;
	xui_toast_colors_t tColors;
	int iNextId;
	int iPlacement;
	int iDirection;
	int iActiveCount;
	int iPendingCount;
	unsigned iHoverMask;
	unsigned iHoverCloseMask;
	xui_rect_t tLayoutRootRect;
	xui_font pLayoutFont; /* Identity only; the Context or explicit slot owns the font. */
	int iShowCount;
	int iCloseCount;
	int iExpireCount;
	int iDropCount;
	int iChangeCount;

	float fRadius;
} xui_toast_model_t;

struct xui_toast_t {
	uint32_t iMagic;
	xui_owned_manager_t tOwned;
	uint64_t iRevision;
	xui_text_layout pParagraphLayout;
	xui_widget pPartsOwner;
	xui_lifetime_link_t tPartsWatch;
	bool bOwnedFont;
	int iCallbackDepth,bDestroyPending;
	bool bUpdating;
	xui_toast_press_t arrPresses[XUI_POINTER_MAX];
	int arrLayoutIds[XUI_TOAST_VISIBLE_CAPACITY];
	uint64_t arrAccessibleBases[XUI_TOAST_VISIBLE_CAPACITY];
	unsigned iAccessibleCloseMask;
	xui_widget pKeyboardWidget;
	xui_widget pKeyboardReturn;
	xui_lifetime_link_t tKeyboardReturnWatch;
	xui_toast_close_proc onClose;
	xui_callback_owner_t tCloseOwner;
	void* pCloseUser;
	xui_toast_model_t tModel;
};

static int __xuiToastValid(xui_toast_model_t* pToast)
{
	return (pToast != NULL) && (pToast->pOwner->iMagic == XUI_TOAST_MAGIC) && xuiInternalManagerAlive(&pToast->pOwner->tOwned);
}
static bool __xuiToastModelCurrent(xui_toast_model_t* model)
{return __xuiToastValid(model) && (model==&model->pOwner->tModel || model->iExpectedRevision==model->pOwner->iRevision);}
static int __xuiToastChange(xui_toast_model_t* model)
{
    if(!__xuiToastValid(model))return XUI_ERROR_INVALID_STATE;
    if(model->pOwner->iRevision==UINT64_MAX)return XUI_ERROR_LIMIT_EXCEEDED;
    xrtownershipscope mutation={0};if(!xrtOwnershipMutationBegin(&mutation))return XUI_ERROR_INVALID_STATE;
    ++model->pOwner->iRevision;if(!xrtOwnershipScopeEnd(&mutation))abort();return XUI_OK;
}
static int __xuiToastPublishCandidate(xui_toast_model_t* model,xui_toast_model_t* candidate)
{
    if(!__xuiToastValid(model) || candidate->pOwner!=model->pOwner)return XUI_ERROR_INVALID_STATE;
    if(candidate->iExpectedRevision!=model->pOwner->iRevision)return XUI_ERROR_BUSY;
    if(model->pOwner->iRevision==UINT64_MAX)return XUI_ERROR_LIMIT_EXCEEDED;
    xrtownershipscope mutation={0};if(!xrtOwnershipMutationBegin(&mutation))return XUI_ERROR_INVALID_STATE;
    ++model->pOwner->iRevision;candidate->iExpectedRevision=model->pOwner->iRevision;
    *model=*candidate;if(!xrtOwnershipScopeEnd(&mutation))abort();return XUI_OK;
}

#define XUI_TOAST_STATUS_RETURN(...) do { int value=(__VA_ARGS__); return xuiInternalManagerScopeEnd(&managerCall,value); } while(0)
#define XUI_TOAST_VALUE_RETURN(Type,...) do { Type value=(__VA_ARGS__); (void)xuiInternalManagerScopeEnd(&managerCall,XUI_OK); return value; } while(0)
#define XUI_TOAST_NATIVE_RETURN(...) do { int value=(__VA_ARGS__); int ended=managerCall.self ? xuiInternalManagerScopeEnd(&managerCall,value<0 ? value:XUI_OK):XUI_OK; return ended!=XUI_OK ? ended:value; } while(0)
#define XUI_TOAST_ID_RETURN(...) do { int value=(__VA_ARGS__); int ended=xuiInternalManagerScopeEnd(&managerCall,value<0 ? XUI_ERROR:XUI_OK); return ended==XUI_OK ? value:-1; } while(0)
static const xui_owned_manager_ops_t g_xuiToastOwnedOps;
static void __xuiToastInvalidated(void* raw){*(bool*)raw=false;}
static int __xuiToastConstructorEnd(xui_call_scope_t* scope,int status,xui_lifetime_link_t* watch,bool* alive,xui_toast owner,xui_toast* output)
{
    xerror* first=xrtTakeError();if(status==XUI_OK && first)status=XUI_ERROR_CALLBACK_FAILED;
    if(status==XUI_OK && *alive && owner->tModel.pContext->bCloseRequested)status=XUI_ERROR_INVALID_STATE;
    if(status!=XUI_OK && *alive){(void)xuiInternalManagerRequestClose(&owner->tOwned);xrtClearError();}
    status=xuiInternalCallScopeEndOutcome(scope,status,&first);xuiLifetimeUnwatch(watch);
    if(status==XUI_OK && !*alive)status=XUI_ERROR_INVALID_STATE;
    if(status==XUI_OK)*output=owner;
    xrtSetErrorTake(first);return status;
}
static uint32_t __xuiToastStyleColor(xui_widget pWidget, const char* sName, uint32_t iBase)
{
	xui_style_property_t tProperty;
	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	if ( xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty) == XUI_OK &&
		tProperty.tValue.iType == XUI_STYLE_VALUE_COLOR ) return tProperty.tValue.iColor;
	return iBase;
}

static void __xuiToastResolveColors(xui_widget pWidget, xui_toast_model_t* pToast, xui_toast_colors_t* pColors)
{
	*pColors = pToast->tColors;
	pColors->iBackgroundColor = __xuiToastStyleColor(pWidget, "toast.background.color", pColors->iBackgroundColor);
	pColors->iBorderColor = __xuiToastStyleColor(pWidget, "toast.border.color", pColors->iBorderColor);
	pColors->iTextColor = __xuiToastStyleColor(pWidget, "toast.text.color", pColors->iTextColor);
	pColors->iMutedTextColor = __xuiToastStyleColor(pWidget, "toast.text.muted_color", pColors->iMutedTextColor);
	pColors->iShadowColor = __xuiToastStyleColor(pWidget, "toast.shadow.color", pColors->iShadowColor);
	pColors->iInfoColor = __xuiToastStyleColor(pWidget, "toast.info.color", pColors->iInfoColor);
	pColors->iSuccessColor = __xuiToastStyleColor(pWidget, "toast.success.color", pColors->iSuccessColor);
	pColors->iWarningColor = __xuiToastStyleColor(pWidget, "toast.warning.color", pColors->iWarningColor);
	pColors->iErrorColor = __xuiToastStyleColor(pWidget, "toast.error.color", pColors->iErrorColor);
	pColors->iCloseColor = __xuiToastStyleColor(pWidget, "toast.close.color", pColors->iCloseColor);
	pColors->iCloseHoverColor = __xuiToastStyleColor(pWidget, "toast.close.hover_color", pColors->iCloseHoverColor);
}

static void __xuiToastRegisterColors(xui_context pContext, xui_widget_type pType)
{
	xuiInternalRegisterRadius(pContext, pType, "toast.radius");
	static const char* arrNames[] = {
		"toast.background.color",
		"toast.border.color",
		"toast.text.color",
		"toast.text.muted_color",
		"toast.shadow.color",
		"toast.info.color",
		"toast.success.color",
		"toast.warning.color",
		"toast.error.color",
		"toast.close.color",
		"toast.close.hover_color",
		"toast.icon.background.color",
		"toast.progress.color"
	};
	xui_style_property_info_t tInfo;
	size_t i;
	memset(&tInfo, 0, sizeof(tInfo));
	tInfo.iSize = sizeof(tInfo);
	tInfo.pWidgetType = pType;
	tInfo.iValueType = XUI_STYLE_VALUE_COLOR;
	tInfo.iDirtyFlags = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	for ( i = 0; i < sizeof(arrNames) / sizeof(arrNames[0]); ++i ) {
		tInfo.sName = arrNames[i];
		(void)xuiStyleRegisterProperty(pContext, &tInfo, NULL);
	}
}

static float __xuiToastMin(float fA, float fB)
{
	return (fA < fB) ? fA : fB;
}

static float __xuiToastMax(float fA, float fB)
{
	return (fA > fB) ? fA : fB;
}

static float __xuiToastClamp(float fValue, float fMin, float fMax)
{
	if ( fMax < fMin ) return fMin;
	if ( fValue < fMin ) return fMin;
	if ( fValue > fMax ) return fMax;
	return fValue;
}

static int __xuiToastRectSame(xui_rect_t tA, xui_rect_t tB)
{
	return (tA.fX == tB.fX) && (tA.fY == tB.fY) &&
	       (tA.fW == tB.fW) && (tA.fH == tB.fH);
}

static int __xuiToastPointInRect(xui_rect_t tRect, float fX, float fY)
{
	return (fX >= tRect.fX) && (fY >= tRect.fY) && (fX < tRect.fX + tRect.fW) && (fY < tRect.fY + tRect.fH);
}

static void __xuiToastCountAdd(int* pCount, int iAmount)
{
	if ( pCount == NULL || iAmount <= 0 || *pCount >= INT_MAX ) return;
	if ( iAmount >= INT_MAX - *pCount ) *pCount = INT_MAX;
	else *pCount += iAmount;
}

static int __xuiToastFloatValid(float fValue)
{
	return (fValue == fValue) && (fValue >= 0.0f) && (fValue <= XUI_LAYOUT_UNBOUNDED);
}

static uint32_t __xuiToastColorWithAlpha(uint32_t iColor, uint32_t iAlpha)
{
	return (iColor & 0xFFFFFF00u) | (((iColor & 0xFFu) * (iAlpha & 0xFFu) + 127u) / 255u);
}

static uint32_t __xuiToastAlpha(uint32_t iColor)
{
	return iColor & 0xffu;
}

static int __xuiToastTypeValid(int iType)
{
	return (iType >= XUI_TOAST_TYPE_INFO) && (iType <= XUI_TOAST_TYPE_ERROR);
}

static int __xuiToastPlacementValid(int iPlacement)
{
	return (iPlacement >= XUI_TOAST_PLACEMENT_TOP_RIGHT) &&
	       (iPlacement <= XUI_TOAST_PLACEMENT_BOTTOM_CENTER);
}

static int __xuiToastDirectionValid(int iDirection)
{
	return (iDirection == XUI_TOAST_DIRECTION_AUTO) ||
	       (iDirection == XUI_TOAST_DIRECTION_DOWN) ||
	       (iDirection == XUI_TOAST_DIRECTION_UP);
}

static int __xuiToastBottomPlacement(int iPlacement)
{
	return iPlacement == XUI_TOAST_PLACEMENT_BOTTOM_LEFT ||
	       iPlacement == XUI_TOAST_PLACEMENT_BOTTOM_CENTER ||
	       iPlacement == XUI_TOAST_PLACEMENT_BOTTOM_RIGHT;
}

static int __xuiToastDirection(xui_toast_model_t* pToast)
{
	if ( !__xuiToastValid(pToast) ) {
		return XUI_TOAST_DIRECTION_DOWN;
	}
	if ( pToast->iDirection == XUI_TOAST_DIRECTION_DOWN || pToast->iDirection == XUI_TOAST_DIRECTION_UP ) {
		return pToast->iDirection;
	}
	if ( __xuiToastBottomPlacement(pToast->iPlacement) ) {
		return XUI_TOAST_DIRECTION_UP;
	}
	return XUI_TOAST_DIRECTION_DOWN;
}

static int __xuiToastItemRetire(xui_toast_model_t* model,xui_toast_item_t* item,int primary)
{
    if(!item)return primary;
    xui_context context=model->pContext;
    xui_cleanup_receipt_t receipt={0};xuiInternalCleanupStart(&receipt,primary);
    /* Local operation failure is Own; only an actual consuming Drop failure
     * propagates All. Preserve an explicitly failed NULL diagnostic before
     * arbitrary cleanup can allocate a secondary error. */
    if(receipt.status!=XUI_OK)xuiInternalCallScopeRecordOutcome(context->pCallScopes,receipt.status,receipt.error);
    xrtownershipscope mutation={0};if(!xrtOwnershipMutationBegin(&mutation))abort();
    xui_toast_item_t retired=*item;memset(item,0,sizeof(*item));
    if(!xrtOwnershipScopeEnd(&mutation))abort();
    xrtFree(retired.sTitle);xrtFree(retired.sMessage);
    xuiInternalCleanupAdd(&receipt,xuiInternalCallbackOwnerDropOutcome(context,&retired.tClickOwner,receipt.status,receipt.error));
    return xuiInternalCleanupEnd(NULL,&receipt);
}

static void __xuiToastItemMove(xui_toast_item_t* pDst, xui_toast_item_t* pSrc)
{
	if ( (pDst == NULL) || (pSrc == NULL) ) {
		return;
	}
	*pDst = *pSrc;
	memset(pSrc, 0, sizeof(*pSrc));
}

static int __xuiToastItemTake(xui_toast_item_t* arrItems, int* pCount,
	int iIndex, xui_toast_item_t* pItem)
{
	int i;

	if ( arrItems == NULL || pCount == NULL || pItem == NULL ||
	     iIndex < 0 || iIndex >= *pCount ) {
		return 0;
	}
	memset(pItem, 0, sizeof(*pItem));
	__xuiToastItemMove(pItem, &arrItems[iIndex]);
	for ( i = iIndex; i + 1 < *pCount; i++ ) {
		__xuiToastItemMove(&arrItems[i], &arrItems[i + 1]);
	}
	(*pCount)--;
	return 1;
}

static void __xuiToastDefaultMetrics(xui_toast_metrics_t* pMetrics)
{
	memset(pMetrics, 0, sizeof(*pMetrics));
	pMetrics->iSize = sizeof(*pMetrics);
	pMetrics->fWidth = 320.0f;
	pMetrics->fMinWidth = 180.0f;
	pMetrics->fMinHeight = 58.0f;
	pMetrics->fMargin = 18.0f;
	pMetrics->fGap = 8.0f;
	pMetrics->fPaddingX = 14.0f;
	pMetrics->fPaddingY = 10.0f;
	pMetrics->fIconSize = 28.0f;
	pMetrics->fIconGap = 10.0f;
	pMetrics->fCloseSize = 16.0f;
	pMetrics->fProgressHeight = 2.0f;
	pMetrics->iMaxVisible = 0;
}

static void __xuiToastDefaultColors(xui_toast_colors_t* pColors)
{
	memset(pColors, 0, sizeof(*pColors));
	pColors->iSize = sizeof(*pColors);
	pColors->iBackgroundColor = XUI_COLOR_RGBA(247, 252, 255, 246);
	pColors->iBorderColor = XUI_COLOR_RGBA(128, 174, 207, 210);
	pColors->iTextColor = XUI_COLOR_RGBA(31, 58, 82, 255);
	pColors->iMutedTextColor = XUI_COLOR_RGBA(92, 112, 130, 255);
	pColors->iShadowColor = XUI_COLOR_RGBA(6, 22, 42, 48);
	pColors->iInfoColor = XUI_COLOR_RGBA(78, 159, 220, 255);
	pColors->iSuccessColor = XUI_COLOR_RGBA(43, 184, 150, 255);
	pColors->iWarningColor = XUI_COLOR_RGBA(231, 156, 45, 255);
	pColors->iErrorColor = XUI_COLOR_RGBA(216, 76, 90, 255);
	pColors->iCloseColor = XUI_COLOR_RGBA(96, 126, 148, 255);
	pColors->iCloseHoverColor = XUI_COLOR_RGBA(31, 58, 82, 255);
}

static int __xuiToastMetricsValid(const xui_toast_metrics_t* pMetrics)
{
	if ( pMetrics == NULL ) return 0;
	if ( (pMetrics->iSize != 0) && (pMetrics->iSize < sizeof(*pMetrics)) ) return 0;
	return __xuiToastFloatValid(pMetrics->fWidth) &&
	       __xuiToastFloatValid(pMetrics->fMinWidth) &&
	       __xuiToastFloatValid(pMetrics->fMinHeight) &&
	       __xuiToastFloatValid(pMetrics->fMargin) &&
	       __xuiToastFloatValid(pMetrics->fGap) &&
	       __xuiToastFloatValid(pMetrics->fPaddingX) &&
	       __xuiToastFloatValid(pMetrics->fPaddingY) &&
	       __xuiToastFloatValid(pMetrics->fIconSize) &&
	       __xuiToastFloatValid(pMetrics->fIconGap) &&
	       __xuiToastFloatValid(pMetrics->fCloseSize) &&
	       __xuiToastFloatValid(pMetrics->fProgressHeight) &&
	       (pMetrics->fMinWidth >= 32.0f) &&
	       (pMetrics->fWidth >= pMetrics->fMinWidth) &&
	       (pMetrics->fMinHeight >= 24.0f) &&
	       (pMetrics->fProgressHeight <= pMetrics->fMinHeight) &&
	       (pMetrics->iMaxVisible >= 0) &&
	       (pMetrics->iMaxVisible <= XUI_TOAST_VISIBLE_CAPACITY);
}

static int __xuiToastColorsValid(const xui_toast_colors_t* pColors)
{
	if ( pColors == NULL ) return 0;
	return (pColors->iSize == 0) || (pColors->iSize >= sizeof(*pColors));
}

static int __xuiToastDescValid(const xui_toast_desc_t* pDesc)
{
	if ( pDesc == NULL ) return 1;
	if ( (pDesc->iSize != 0) && (pDesc->iSize < sizeof(*pDesc)) ) return 0;
	if ( !__xuiToastPlacementValid(pDesc->iPlacement) ||
	     !__xuiToastDirectionValid(pDesc->iDirection) ) return 0;
	if ( pDesc->bHasMetrics && !__xuiToastMetricsValid(&pDesc->tMetrics) ) return 0;
	if ( pDesc->bHasColors && !__xuiToastColorsValid(&pDesc->tColors) ) return 0;
	return 1;
}

static xui_font __xuiToastFont(xui_toast_model_t* pToast)
{
	return pToast->pFont != NULL ? pToast->pFont : pToast->pContext->pDefaultFont;
}

static uint32_t __xuiToastTypeColor(const xui_toast_colors_t* pColors, int iType)
{
	if ( pColors == NULL ) return 0;
	switch ( iType ) {
	case XUI_TOAST_TYPE_SUCCESS:
		return pColors->iSuccessColor;
	case XUI_TOAST_TYPE_WARNING:
		return pColors->iWarningColor;
	case XUI_TOAST_TYPE_ERROR:
		return pColors->iErrorColor;
	case XUI_TOAST_TYPE_INFO:
	default:
		return pColors->iInfoColor;
	}
}

static const char* __xuiToastIconName(int iType)
{
	switch ( iType ) {
	case XUI_TOAST_TYPE_SUCCESS:
		return "property_check_12";
	case XUI_TOAST_TYPE_WARNING:
		return "msgbox_war";
	case XUI_TOAST_TYPE_ERROR:
		return "msgbox_error";
	case XUI_TOAST_TYPE_INFO:
	default:
		return "msgbox_info";
	}
}

static xui_rect_t __xuiToastRootRect(xui_toast_model_t* pToast)
{
	xui_widget pRoot = xuiGetRootWidget(pToast->pContext);
	xui_size_t tViewport = xuiGetViewportSize(pToast->pContext);
	xui_rect_t tBounds = {0, 0, tViewport.iW, tViewport.iH};
	if ( pRoot != NULL ) {
		xui_rect_t tRect = xuiWidgetGetRect(pRoot);
		if ( tRect.fW > 0 && tRect.fH > 0 ) return xuiInternalRectIntersect(tRect, tBounds);
	}
	return tBounds;
}

static int __xuiToastMeasureText(xui_toast_model_t* pToast, xui_font pFont, const char* sText,
	float fWidth, float fHeight, xui_vec2_t* pSize, int* pLineCount)
{
	xui_text_layout_desc_t tDesc;
	xui_text_layout pLayout;
	int iRet;

    if(!__xuiToastModelCurrent(pToast))return XUI_ERROR_BUSY;
    uint64_t before=pToast->pOwner->iRevision;
	if ( !__xuiToastValid(pToast) || (pSize == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pSize->fX = 0.0f;
	pSize->fY = 0.0f;
	if ( pLineCount != NULL ) *pLineCount = 0;
	if ( sText == NULL ) sText = "";
	if ( fWidth <= 0.0f || fHeight <= 0.0f || sText[0] == 0 ) {
		return XUI_OK;
	}
	if ( pFont == NULL ) {
		pSize->fX = __xuiToastMin((float)strlen(sText) * 7.0f, fWidth);
		pSize->fY = __xuiToastMin(18.0f, fHeight);
		if ( pLineCount != NULL ) *pLineCount = 1;
		return XUI_OK;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sText = sText;
	tDesc.iTextSize = -1;
	tDesc.pFont = pFont;
	tDesc.fMaxWidth = fWidth;
	tDesc.fMaxHeight = fHeight;
	tDesc.iWrapMode = XUI_TEXT_WRAP_WORD;
	tDesc.iFlags = XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_TOP;
	tDesc.fLineGap = 2.0f;
	iRet = pToast->pOwner->pParagraphLayout ? xuiTextLayoutReset(pToast->pOwner->pParagraphLayout,&tDesc)
        : xuiTextLayoutCreate(pToast->pContext,&pToast->pOwner->pParagraphLayout,&tDesc);
	pLayout=pToast->pOwner->pParagraphLayout;
	if ( iRet != XUI_OK ) {
		return iRet;
	}
    if(!__xuiToastModelCurrent(pToast) || before!=pToast->pOwner->iRevision)return XUI_ERROR_BUSY;
	*pSize = xuiTextLayoutGetSize(pLayout);
	if ( pLineCount != NULL ) {
		*pLineCount = xuiTextLayoutGetLineCount(pLayout);
	}
	return XUI_OK;
}

static int __xuiToastVisibleLimit(xui_toast_model_t* pToast)
{
	xui_rect_t tRoot;
	float fGap;
	float fItemHeight;
	float fMargin;
	float fUsable;
	int iAutomaticLimit;
	int iLimit;

	if ( !__xuiToastValid(pToast) ) {
		return 0;
	}
	tRoot = __xuiToastRootRect(pToast);
	if ( tRoot.fW <= 0 || tRoot.fH <= 0 ) return 0;
	fMargin = ((float)tRoot.fH > pToast->tMetrics.fMargin * 2.0f + 1.0f) ?
		pToast->tMetrics.fMargin : 0.0f;
	fUsable = __xuiToastMax(1.0f, (float)tRoot.fH - fMargin * 2.0f);
	fItemHeight = __xuiToastMin(pToast->tMetrics.fMinHeight, fUsable);
	fGap = __xuiToastMin(pToast->tMetrics.fGap,
		__xuiToastMax(0.0f, fUsable - fItemHeight));
	iAutomaticLimit = (int)((fUsable + fGap) / (fItemHeight + fGap));
	if ( iAutomaticLimit < 1 ) iAutomaticLimit = 1;
	iLimit = iAutomaticLimit;
	if ( pToast->tMetrics.iMaxVisible > 0 &&
	     pToast->tMetrics.iMaxVisible < iLimit ) {
		iLimit = pToast->tMetrics.iMaxVisible;
	}
	if ( iLimit < 1 ) iLimit = 1;
	if ( iLimit > XUI_TOAST_VISIBLE_CAPACITY ) iLimit = XUI_TOAST_VISIBLE_CAPACITY;
	return iLimit;
}

static int __xuiToastInvalidateActive(xui_toast_model_t* pToast)
{
	int i;
	int iRet;

	if ( !__xuiToastValid(pToast) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	for ( i = 0; i < XUI_TOAST_VISIBLE_CAPACITY; i++ ) {
		if ( pToast->arrWidgets[i] == NULL ) {
			continue;
		}
		iRet = xuiWidgetInvalidate(pToast->arrWidgets[i], XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		if ( iRet != XUI_OK ) {
			return iRet;
		}
	}
	return XUI_OK;
}

static bool __xuiToastRefreshHover(xui_toast_model_t* pToast, bool bInvalidate, bool bRetest)
{
	unsigned iHover = 0, iClose = 0;
	for ( int i = 0; i < XUI_POINTER_MAX; ++i ) {
		const xui_pointer_state_t* pPointer = &pToast->pContext->arrPointerStates[i];
		xui_widget pWidget = pPointer->pHoverWidget;
		/* Leave and contact cancellation clear hover but retain the coordinates. */
		if ( !pPointer->bAllocated || !pWidget ) continue;
		int iX = pPointer->fPointerX, iY = pPointer->fPointerY;
		if ( bRetest ) {
			/* Reflow can move a different slot under a tracked pointer. Use the
			 * real hit test, independent of capture and respecting overlays. */
			int iSlot;
			for ( iSlot = 0; iSlot < pToast->iActiveCount; ++iSlot ) {
				xui_widget pSlot = pToast->arrWidgets[iSlot];
				if ( !pToast->arrActive[iSlot].bClosing && xuiWidgetGetVisible(pSlot) &&
				     __xuiToastPointInRect(xuiWidgetGetWorldRect(pSlot), iX, iY) ) break;
			}
			if ( iSlot == pToast->iActiveCount ) continue;
			uint64_t iRevision = pToast->pOwner->iRevision;
			xui_widget pHit = xuiHitTest(pToast->pContext, iX, iY, XUI_WIDGET_HIT_DEFAULT);
			/* Hit testing may run layout callbacks. Do not use a replaced model. */
			if ( !__xuiToastValid(pToast) || pToast->pOwner->iRevision != iRevision ||
			     xuiInternalContextDestroyPending(pToast->pContext) ) return false;
			if ( pPointer->pHoverWidget != pWidget || pPointer->fPointerX != iX || pPointer->fPointerY != iY ) continue;
			pWidget = pHit;
		}
		for ( int iSlot = 0; iSlot < pToast->iActiveCount; ++iSlot ) {
			if ( pToast->arrWidgets[iSlot] != pWidget ) continue;
			if ( pToast->arrActive[iSlot].bClosing || !xuiWidgetGetEffectiveHitTestVisible(pWidget) ) break;
			xui_rect_t tWorld = xuiWidgetGetWorldRect(pWidget);
			if ( !__xuiToastPointInRect(tWorld, iX, iY) ) break;
			iHover |= 1u << iSlot;
			if ( __xuiToastPointInRect(pToast->arrActive[iSlot].tCloseRect,
			     iX - tWorld.fX, iY - tWorld.fY) ) iClose |= 1u << iSlot;
			break;
		}
	}
	unsigned iChanged = pToast->iHoverCloseMask ^ iClose;
	pToast->iHoverMask = iHover;
	pToast->iHoverCloseMask = iClose;
	for ( int i = 0; bInvalidate && i < pToast->iActiveCount; ++i ) {
		if ( iChanged & (1u << i) )
			(void)xuiWidgetInvalidate(pToast->arrWidgets[i], XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	return true;
}

static int __xuiToastWidgetSlot(const xui_toast_model_t* pToast, xui_widget pWidget)
{
	if ( pWidget != NULL ) {
		for ( int i = 0; i < XUI_TOAST_VISIBLE_CAPACITY; ++i ) {
			if ( pToast->arrWidgets[i] == pWidget ) return i;
		}
	}
	return -1;
}

static void __xuiToastKeyboardReturnGone(void* pUser)
{
	((xui_toast)pUser)->pKeyboardReturn = NULL;
}

static void __xuiToastForgetKeyboardFocus(xui_toast pOwner)
{
	xuiLifetimeUnwatch(&pOwner->tKeyboardReturnWatch);
	pOwner->pKeyboardReturn = NULL;
	pOwner->pKeyboardWidget = NULL;
}

static int __xuiToastLeaveKeyboardFocus(xui_toast_model_t* pToast, xui_widget pWidget)
{
	xui_toast pOwner = pToast->pOwner;
	xui_widget pReturn = pOwner->pKeyboardWidget == pWidget ? pOwner->pKeyboardReturn : NULL;
	__xuiToastForgetKeyboardFocus(pOwner);
	if ( xuiInternalContextDestroyPending(pToast->pContext) || xuiGetFocusWidget(pToast->pContext) != pWidget ) return XUI_OK;
	if ( !xuiInternalInputFocusAllowed(pToast->pContext, pReturn) ) pReturn = NULL;
	return xuiSetFocusWidget(pToast->pContext, pReturn);
}

static int __xuiToastHideSlots(xui_toast_model_t* pToast, int iStart)
{
	xui_rect_t tEmpty = {0};
	xui_toast pOwner = pToast->pOwner;
	xui_widget pFocus = xuiGetFocusWidget(pToast->pContext);
	int iFocusedSlot = __xuiToastWidgetSlot(pToast, pFocus);
	/* Slot widgets are reused. Never leave focus on a hidden or different toast. */
	if ( iFocusedSlot >= 0 && (iFocusedSlot >= iStart ||
	     pOwner->arrLayoutIds[iFocusedSlot] != pToast->arrActive[iFocusedSlot].iId) ) {
		uint64_t iRevision = pOwner->iRevision;
		int iRet = __xuiToastLeaveKeyboardFocus(pToast, pFocus);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiToastModelCurrent(pToast) || iRevision != pOwner->iRevision ||
		     xuiInternalContextDestroyPending(pToast->pContext) ) return XUI_ERROR_BUSY;
	}
	for ( int i = iStart; i < XUI_TOAST_VISIBLE_CAPACITY; ++i ) {
		if ( i < pToast->iActiveCount ) {
			xui_toast_item_t* pItem = &pToast->arrActive[i];
			pItem->tRect = pItem->tIconRect = pItem->tCloseRect = tEmpty;
		}
		xui_widget pWidget = pToast->arrWidgets[i];
		if ( pWidget == NULL ) continue;
		int iRet = xuiWidgetSetVisible(pWidget, 0);
		if ( iRet == XUI_OK ) iRet = xuiWidgetSetEnabled(pWidget, 0);
		if ( iRet == XUI_OK ) iRet = xuiWidgetSetRect(pWidget, tEmpty);
		if ( iRet != XUI_OK ) return iRet;
	}
	for ( int i = 0; i < XUI_TOAST_VISIBLE_CAPACITY; ++i ) {
		pOwner->arrLayoutIds[i] = i < iStart ? pToast->arrActive[i].iId : 0;
	}
	return XUI_OK;
}

static int __xuiToastLayout(xui_toast_model_t* pToast)
{
	xui_toast_item_t* pItem;
	xui_rect_t tRoot;
	xui_font pFont;
	uint64_t iRevision;
	xui_vec2_t tTitleSize;
	xui_vec2_t tMessageSize;
	float fAfterClose;
	float fAvailableH;
	float fAvailableW;
	float fCloseGap;
	float fCloseSize;
	float fWidth;
	float fTextX;
	float fCloseX;
	float fTextW;
	float fTitleH;
	float fTitleGap;
	float fMessageH;
	float fBodyH;
	float fDesiredH;
	float fIconGap;
	float fIconSize;
	float fInnerW;
	float fItemMaxH;
	float fItemMinH;
	float fMarginX;
	float fMarginY;
	float fMaxContentH;
	float fPaddingX;
	float fPaddingY;
	float fRemainingH;
	float fReservedH;
	float fStackGap;
	float fStackH;
	float fX;
	float fY;
	float fContentY;
	int iDirection;
	int iLayoutCount;
	int iRemaining;
	int i;
	int iRet;

	if ( !__xuiToastValid(pToast) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	tRoot = __xuiToastRootRect(pToast);
	if ( tRoot.fW <= 0 || tRoot.fH <= 0 ) {
		iRet = __xuiToastHideSlots(pToast, 0);
		if ( iRet != XUI_OK ) return iRet;
		(void)__xuiToastRefreshHover(pToast, false, false);
		pToast->tLayoutRootRect = tRoot;
		pToast->pLayoutFont = __xuiToastFont(pToast);
		return XUI_OK;
	}
	/* Resolve the font once for the entire measurement pass. */
	iRevision = pToast->pOwner->iRevision;
	pFont = __xuiToastFont(pToast);
	if ( pFont == NULL && pToast->iActiveCount > 0 ) pFont = xuiGetDefaultFont(pToast->pContext);
	if ( !__xuiToastModelCurrent(pToast) || iRevision != pToast->pOwner->iRevision ) return XUI_ERROR_BUSY;
	/* Drop side gutters before taking space from the minimum width. */
	fMarginX = __xuiToastMin(pToast->tMetrics.fMargin,
		__xuiToastMax(0.0f, (tRoot.fW - pToast->tMetrics.fMinWidth) * 0.5f));
	fMarginY = ((float)tRoot.fH > pToast->tMetrics.fMargin * 2.0f + 1.0f) ?
		pToast->tMetrics.fMargin : 0.0f;
	fAvailableW = __xuiToastMax(1.0f, (float)tRoot.fW - fMarginX * 2.0f);
	fAvailableH = __xuiToastMax(1.0f, (float)tRoot.fH - fMarginY * 2.0f);
	/* Keep admitted items ahead of pending ones when the visible limit shrinks.
	 * Hidden slots retain their elapsed time until they can appear again. */
	iLayoutCount = pToast->iActiveCount;
	if ( pToast->tMetrics.iMaxVisible > 0 && iLayoutCount > pToast->tMetrics.iMaxVisible )
		iLayoutCount = pToast->tMetrics.iMaxVisible;
	if ( fAvailableH < iLayoutCount ) iLayoutCount = (int)fAvailableH;
	fWidth = __xuiToastClamp(pToast->tMetrics.fWidth,
		__xuiToastMin(pToast->tMetrics.fMinWidth, fAvailableW), fAvailableW);
	fPaddingX = __xuiToastMin(pToast->tMetrics.fPaddingX, fWidth * 0.25f);
	fInnerW = __xuiToastMax(0.0f, fWidth - fPaddingX * 2.0f);
	fCloseSize = __xuiToastMin(pToast->tMetrics.fCloseSize, fInnerW);
	fCloseGap = (fCloseSize > 0.0f) ? __xuiToastMin(8.0f,
		__xuiToastMax(0.0f, fInnerW - fCloseSize)) : 0.0f;
	fAfterClose = __xuiToastMax(0.0f, fInnerW - fCloseSize - fCloseGap);
	fIconSize = __xuiToastMin(pToast->tMetrics.fIconSize,
		__xuiToastMax(0.0f, fAfterClose - __xuiToastMin(32.0f, fAfterClose)));
	fIconGap = (fIconSize > 0.0f) ? __xuiToastMin(pToast->tMetrics.fIconGap,
		__xuiToastMax(0.0f, fAfterClose - fIconSize - __xuiToastMin(32.0f, fAfterClose))) : 0.0f;
	fTextX = fPaddingX + fIconSize + fIconGap;
	fCloseX = fWidth - fPaddingX - fCloseSize;
	fTextW = __xuiToastMax(0.0f, fCloseX - fCloseGap - fTextX);
	if ( iLayoutCount > 1 ) {
		fStackGap = __xuiToastMin(pToast->tMetrics.fGap,
			__xuiToastMax(0.0f,
				(fAvailableH - (float)iLayoutCount) /
				(float)(iLayoutCount - 1)));
	} else {
		fStackGap = 0.0f;
	}
	fItemMinH = (iLayoutCount > 0) ?
		__xuiToastMin(pToast->tMetrics.fMinHeight,
			__xuiToastMax(1.0f,
				(fAvailableH - fStackGap * (float)(iLayoutCount - 1)) /
				(float)iLayoutCount)) : 1.0f;
	fPaddingY = __xuiToastMin(pToast->tMetrics.fPaddingY, fItemMinH * 0.25f);
	fRemainingH = fAvailableH;
	fStackH = 0.0f;
	for ( i = 0; i < iLayoutCount; i++ ) {
		pItem = &pToast->arrActive[i];
		iRemaining = iLayoutCount - i - 1;
		fReservedH = (float)iRemaining * (fItemMinH + fStackGap);
		fItemMaxH = __xuiToastMax(1.0f, fRemainingH - fReservedH);
		fMaxContentH = __xuiToastMax(0.0f, fItemMaxH - fPaddingY * 2.0f);
		tTitleSize = (xui_vec2_t){0.0f, 0.0f};
		tMessageSize = (xui_vec2_t){0.0f, 0.0f};
		fTitleH = 0.0f;
		fMessageH = 0.0f;
		fTitleGap = 0.0f;
		if ( (pItem->sTitle != NULL) && (pItem->sTitle[0] != 0) &&
		     fTextW > 0.0f && fMaxContentH > 0.0f ) {
			iRet = __xuiToastMeasureText(pToast, pFont, pItem->sTitle, fTextW,
				fMaxContentH, &tTitleSize, NULL);
			if ( iRet != XUI_OK ) return iRet;
			if ( pFont != __xuiToastFont(pToast) ) return XUI_ERROR_BUSY;
			fTitleH = __xuiToastMin(__xuiToastMax(tTitleSize.fY, 16.0f),
				fMaxContentH);
		}
		if ( fTitleH > 0.0f && (pItem->sMessage != NULL) &&
		     (pItem->sMessage[0] != 0) ) {
			fTitleGap = __xuiToastMin(2.0f,
				__xuiToastMax(0.0f, fMaxContentH - fTitleH));
		}
		if ( (pItem->sMessage != NULL) && (pItem->sMessage[0] != 0) &&
		     fTextW > 0.0f && fMaxContentH > fTitleH + fTitleGap ) {
			iRet = __xuiToastMeasureText(pToast, pFont, pItem->sMessage, fTextW,
				fMaxContentH - fTitleH - fTitleGap,
				&tMessageSize, &pItem->iMessageLineCount);
			if ( iRet != XUI_OK ) return iRet;
			if ( pFont != __xuiToastFont(pToast) ) return XUI_ERROR_BUSY;
			fMessageH = tMessageSize.fY;
		} else {
			pItem->iMessageLineCount = 0;
		}
		if ( fMessageH <= 0.0f ) fTitleGap = 0.0f;
		fBodyH = __xuiToastMax(fTitleH + fTitleGap + fMessageH,
			__xuiToastMin(fIconSize, fMaxContentH));
		fDesiredH = __xuiToastMax(fItemMinH, fBodyH + fPaddingY * 2.0f);
		pItem->fHeight = __xuiToastClamp(fDesiredH, 1.0f, fItemMaxH);
		if ( fIconSize > 0.0f && pItem->fHeight > fPaddingY * 2.0f ) {
			float fRenderIconSize = __xuiToastMin(fIconSize,
				pItem->fHeight - fPaddingY * 2.0f);
			pItem->tIconRect = xuiInternalRectFromFloatNearest(
				fPaddingX, (pItem->fHeight - fRenderIconSize) * 0.5f,
				fRenderIconSize, fRenderIconSize);
		} else {
			pItem->tIconRect = (xui_rect_t){0, 0, 0, 0};
		}
		if ( fCloseSize > 0.0f ) {
			float fRenderCloseSize = __xuiToastMin(fCloseSize, pItem->fHeight);
			pItem->tCloseRect = xuiInternalRectFromFloatNearest(
				fWidth - fPaddingX - fRenderCloseSize,
				(pItem->fHeight - fRenderCloseSize) * 0.5f,
				fRenderCloseSize, fRenderCloseSize);
		} else {
			pItem->tCloseRect = (xui_rect_t){0, 0, 0, 0};
		}
		fContentY = (pItem->fHeight - fBodyH) * 0.5f;
		if ( fTitleH > 0.0f ) {
			pItem->tTitleRect = xuiInternalRectFromFloatNearest(
				fTextX, fContentY, fTextW, fTitleH);
			if ( fMessageH > 0.0f ) {
				pItem->tMessageRect = xuiInternalRectFromFloatNearest(
					fTextX, fContentY + fTitleH + fTitleGap,
					fTextW, fMessageH);
			} else {
				pItem->tMessageRect = (xui_rect_t){0, 0, 0, 0};
			}
		} else {
			pItem->tTitleRect = (xui_rect_t){0, 0, 0, 0};
			pItem->tMessageRect = (fMessageH > 0.0f) ?
				xuiInternalRectFromFloatNearest(fTextX,
					(pItem->fHeight - fMessageH) * 0.5f,
					fTextW, fMessageH) : (xui_rect_t){0, 0, 0, 0};
		}
		fStackH += pItem->fHeight;
		fRemainingH -= pItem->fHeight;
		if ( i + 1 < iLayoutCount ) {
			fStackH += fStackGap;
			fRemainingH -= fStackGap;
		}
	}
	if ( pToast->iPlacement == XUI_TOAST_PLACEMENT_TOP_LEFT || pToast->iPlacement == XUI_TOAST_PLACEMENT_BOTTOM_LEFT ) {
		fX = (float)tRoot.fX + fMarginX;
	} else if ( pToast->iPlacement == XUI_TOAST_PLACEMENT_TOP_CENTER || pToast->iPlacement == XUI_TOAST_PLACEMENT_BOTTOM_CENTER ) {
		fX = (float)tRoot.fX + ((float)tRoot.fW - fWidth) * 0.5f;
	} else {
		fX = (float)(tRoot.fX + tRoot.fW) - fMarginX - fWidth;
	}
	if ( fX < tRoot.fX ) fX = tRoot.fX;
	if ( fX + fWidth > tRoot.fX + tRoot.fW ) fX = tRoot.fX + tRoot.fW - fWidth;
	iDirection = __xuiToastDirection(pToast);
	fY = __xuiToastBottomPlacement(pToast->iPlacement) ?
		(float)(tRoot.fY + tRoot.fH) - fMarginY - fStackH : (float)tRoot.fY + fMarginY;
	fY = __xuiToastMax(fY, (float)tRoot.fY);
	if ( iDirection == XUI_TOAST_DIRECTION_UP ) fY += fStackH;
	for ( i = 0; i < iLayoutCount; i++ ) {
		pItem = &pToast->arrActive[i];
		if ( iDirection == XUI_TOAST_DIRECTION_UP ) fY -= pItem->fHeight;
		pItem->tRect = xuiInternalRectFromFloatNearest(fX, fY,
			fWidth, pItem->fHeight);
		if ( pToast->arrWidgets[i] != NULL ) {
			iRet = xuiWidgetSetRect(pToast->arrWidgets[i], pItem->tRect);
			if ( iRet == XUI_OK ) iRet = xuiWidgetSetVisible(pToast->arrWidgets[i], 1);
			if ( iRet == XUI_OK ) iRet = xuiWidgetSetEnabled(pToast->arrWidgets[i], 1);
			/* Visibility gates hits on unused slots. Active slots keep their input policy. */
			if ( iRet == XUI_OK ) iRet = xuiWidgetSetLayer(pToast->arrWidgets[i], XUI_LAYER_TOOLTIP, 120 + i);
			if ( iRet != XUI_OK ) return iRet;
		}
		if ( iDirection == XUI_TOAST_DIRECTION_UP ) fY -= fStackGap;
		else fY += pItem->fHeight + fStackGap;
	}
	iRet = __xuiToastHideSlots(pToast, iLayoutCount);
	if ( iRet != XUI_OK ) return iRet;
	(void)__xuiToastRefreshHover(pToast, false, false);
	iRet = __xuiToastInvalidateActive(pToast);
	if ( iRet == XUI_OK ) {
		pToast->tLayoutRootRect = tRoot;
		pToast->pLayoutFont = pFont;
	}
	return iRet;
}

static int __xuiToastHasAccessibleClose(const xui_toast_item_t* pItem)
{
	return pItem->tCloseRect.fW > 0 && pItem->tCloseRect.fH > 0;
}

static void __xuiToastSyncAccessibility(xui_toast_model_t* pToast)
{
	xui_toast pOwner = pToast->pOwner;
#if defined(_WIN32)
	xui_widget arrRetired[XUI_TOAST_VISIBLE_CAPACITY];
	uint64_t arrRetiredFirst[XUI_TOAST_VISIBLE_CAPACITY];
	uint64_t arrRetiredLast[XUI_TOAST_VISIBLE_CAPACITY];
	int iRetired = 0;
	bool bChanged = false;
#endif
	for ( int i = 0; i < XUI_TOAST_VISIBLE_CAPACITY; ++i ) {
		xui_widget pWidget = pToast->arrWidgets[i];
		uint64_t iBase = i < pToast->iActiveCount && pOwner->arrLayoutIds[i] == pToast->arrActive[i].iId
			? pToast->arrActive[i].iAccessibleBase : 0;
		uint64_t iOldBase = pOwner->arrAccessibleBases[i];
		unsigned iCloseBit = 1u << i;
		int bClose = iBase && __xuiToastHasAccessibleClose(&pToast->arrActive[i]);
		int bOldClose = (pOwner->iAccessibleCloseMask & iCloseBit) != 0;
		if ( iBase == iOldBase && bClose == bOldClose ) continue;
		pOwner->arrAccessibleBases[i] = iBase;
		if ( bClose ) pOwner->iAccessibleCloseMask |= iCloseBit;
		else pOwner->iAccessibleCloseMask &= ~iCloseBit;
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
#if defined(_WIN32)
		bChanged = true;
		if ( iOldBase && pWidget && (iOldBase != iBase || bOldClose) ) {
			arrRetired[iRetired] = pWidget;
			arrRetiredFirst[iRetired] = iOldBase != iBase ? iOldBase : iOldBase + 2;
			arrRetiredLast[iRetired++] = iOldBase + 2;
		}
#endif
	}
#if defined(_WIN32)
	if ( bChanged ) xuiInternalNativeAccessibilityQueueOverlayChange(pToast->pContext);
	/* Publish all identities before disconnecting providers, which can reenter. */
	for ( int i = 0; i < iRetired; ++i )
		xuiInternalNativeAccessibilityRetireVirtualNodes(arrRetired[i], arrRetiredFirst[i], arrRetiredLast[i]);
#endif
}

static void __xuiToastAnnounceVisible(xui_toast_model_t* pToast)
{
#if defined(_WIN32)
	uint64_t revision = pToast->pOwner->iRevision;
	for ( int i = 0; i < pToast->iActiveCount; ++i ) {
		xui_toast_item_t* pItem = &pToast->arrActive[i];
		xui_widget pWidget = pToast->arrWidgets[i];
		if ( pItem->bClosing || pItem->bAnnouncementCommitted ||
		     !xuiWidgetGetEffectiveVisible(pWidget) ) continue;
		/* Mark the item, not its slot. A native client can reenter during delivery. */
		pItem->bAnnouncementCommitted = 1;
		xuiInternalNativeAccessibilityAnnounce(pWidget, pItem->sTitle, pItem->sMessage, false);
		if ( !__xuiToastValid(pToast) || pToast->pContext->bCloseRequested ||
		     pToast->pOwner->iRevision != revision ) return;
	}
#else
	(void)pToast;
#endif
}

static int __xuiToastCommitLayoutCandidate(xui_toast_model_t* pToast,
	xui_toast_model_t* pCandidate)
{
	int iRet;

	if ( !__xuiToastValid(pToast) || !__xuiToastValid(pCandidate) ||
	     pToast == pCandidate ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = __xuiToastLayout(pCandidate);
	if ( iRet == XUI_OK ) iRet=__xuiToastPublishCandidate(pToast,pCandidate);
	if ( iRet == XUI_OK ) {
		__xuiToastSyncAccessibility(pToast);
		if ( __xuiToastValid(pToast) ) __xuiToastAnnounceVisible(pToast);
	}
	return iRet;
}

static int __xuiToastCallbackLeave(xui_toast_model_t* pToast)
{
	if ( pToast == NULL ) return 0;
	if ( pToast->pOwner->iCallbackDepth > 0 ) pToast->pOwner->iCallbackDepth--;
	return __xuiToastValid(pToast);
}

static int __xuiToastNotifyClose(xui_toast_model_t* model,int id,int reason)
{
    if(!__xuiToastValid(model))return 0;
    xui_toast owner=model->pOwner;
    xui_toast_close_proc callback=owner->onClose;void* user=owner->pCloseUser;
    if(!callback || id<=0)return 1;
    xui_callback_snapshot_t snapshot={0};
    int status=xuiInternalManagerCallbackSnapshotBegin(&owner->tOwned,&owner->tCloseOwner,&snapshot,true);
    ++owner->iCallbackDepth;
    if(status==XUI_OK)callback(owner,id,reason,user);
    xerror* first=xrtTakeError();status=xuiInternalCallbackSnapshotEndOutcome(&snapshot,status,first);
    bool alive=__xuiToastCallbackLeave(model)!=0;return status==XUI_OK && alive;
}

static int __xuiToastNotifyClick(xui_toast_model_t* model,xui_toast_click_proc callback,
    int id,void* user,const xui_callback_owner_t* incoming)
{
    if(!__xuiToastValid(model))return 0;
    if(!callback || id<=0)return 1;
    xui_toast owner=model->pOwner;
    /* The function/user and owner are the same logical slot snapshot. Hold may
     * reenter Clear/Show and retire the original registration. */
    xui_callback_owner_t selected=incoming ? *incoming:(xui_callback_owner_t){0};
    xui_callback_snapshot_t snapshot={0};
    int status=xuiInternalManagerCallbackSnapshotBegin(&owner->tOwned,&selected,&snapshot,true);
    ++owner->iCallbackDepth;
    if(status==XUI_OK)callback(owner,id,user);
    xerror* first=xrtTakeError();status=xuiInternalCallbackSnapshotEndOutcome(&snapshot,status,first);
    bool alive=__xuiToastCallbackLeave(model)!=0;return status==XUI_OK && alive;
}

static int __xuiToastFindActiveById(xui_toast_model_t* pToast, int iToastId)
{
	int i;

	if ( !__xuiToastValid(pToast) || (iToastId <= 0) ) return -1;
	for ( i = 0; i < pToast->iActiveCount; i++ ) {
		if ( pToast->arrActive[i].iId == iToastId ) return i;
	}
	return -1;
}

static int __xuiToastFindPendingById(xui_toast_model_t* pToast, int iToastId)
{
	int i;

	if ( !__xuiToastValid(pToast) || (iToastId <= 0) ) return -1;
	for ( i = 0; i < pToast->iPendingCount; i++ ) {
		if ( pToast->arrPending[i].iId == iToastId ) return i;
	}
	return -1;
}

static int __xuiToastAllocateId(xui_toast_model_t* pToast)
{
	int iCandidate;
	int iAttempts;

	if ( !__xuiToastValid(pToast) ) return 0;
	iCandidate = (pToast->iNextId > 0) ? pToast->iNextId : 1;
	for ( iAttempts = 0;
	      iAttempts <= XUI_TOAST_VISIBLE_CAPACITY + XUI_TOAST_QUEUE_CAPACITY;
	      iAttempts++ ) {
		if ( (__xuiToastFindActiveById(pToast, iCandidate) < 0) &&
		     (__xuiToastFindPendingById(pToast, iCandidate) < 0) ) {
			pToast->iNextId = (iCandidate == INT_MAX) ? 1 : iCandidate + 1;
			return iCandidate;
		}
		iCandidate = (iCandidate == INT_MAX) ? 1 : iCandidate + 1;
	}
	return 0;
}

static int __xuiToastPromotePending(xui_toast_model_t* pToast)
{
	int iLimit;
	int iPromoted;
	int i;

	if ( !__xuiToastValid(pToast) ) {
		return -1;
	}
	iLimit = __xuiToastVisibleLimit(pToast);
	iPromoted = 0;
	while ( (pToast->iActiveCount < iLimit) && (pToast->iPendingCount > 0) ) {
		__xuiToastItemMove(&pToast->arrActive[pToast->iActiveCount], &pToast->arrPending[0]);
		pToast->arrActive[pToast->iActiveCount].fElapsed = 0.0f;
		pToast->iActiveCount++;
		iPromoted++;
		for ( i = 0; i + 1 < pToast->iPendingCount; i++ ) {
			__xuiToastItemMove(&pToast->arrPending[i], &pToast->arrPending[i + 1]);
		}
		pToast->iPendingCount--;
	}
	return iPromoted;
}

static int __xuiToastSyncLayout(xui_toast_model_t* pToast)
{
	xui_toast_model_t tCandidate;
	xui_rect_t tRoot;

	if ( !__xuiToastValid(pToast) ) return XUI_ERROR_INVALID_ARGUMENT;
	tRoot = __xuiToastRootRect(pToast);
	if ( __xuiToastRectSame(tRoot, pToast->tLayoutRootRect) &&
	     __xuiToastFont(pToast) == pToast->pLayoutFont ) return XUI_OK;
	tCandidate = *pToast;
	tCandidate.iExpectedRevision=pToast->pOwner->iRevision;
	if ( __xuiToastPromotePending(&tCandidate) < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiToastCommitLayoutCandidate(pToast, &tCandidate);
}

static int __xuiToastRemoveActiveAt(xui_toast_model_t* pToast, int iIndex, int iReason, int* pAlive)
{
	xui_toast_item_t retired;
	int iToastId;
	int i;
	int iRet;

	if ( !__xuiToastValid(pToast) || (iIndex < 0) || (iIndex >= pToast->iActiveCount) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
    int changed=__xuiToastChange(pToast);if(changed!=XUI_OK)return changed;
	if ( pAlive != NULL ) *pAlive = 1;
	iToastId = pToast->arrActive[iIndex].iId;
	retired=pToast->arrActive[iIndex];
    memset(&pToast->arrActive[iIndex],0,sizeof(retired));
	for ( i = iIndex; i + 1 < pToast->iActiveCount; i++ ) {
		__xuiToastItemMove(&pToast->arrActive[i], &pToast->arrActive[i + 1]);
	}
	pToast->iActiveCount--;
	if ( iReason == XUI_TOAST_CLOSE_TIMEOUT ) {
		__xuiToastCountAdd(&pToast->iExpireCount, 1);
	} else {
		__xuiToastCountAdd(&pToast->iCloseCount, 1);
	}
	__xuiToastCountAdd(&pToast->iChangeCount, 1);
	(void)__xuiToastPromotePending(pToast);
	iRet = __xuiToastLayout(pToast);
	if ( iRet == XUI_OK ) __xuiToastSyncAccessibility(pToast);
    iRet=__xuiToastItemRetire(pToast,&retired,iRet);
	if ( iRet == XUI_OK && __xuiToastValid(pToast) ) __xuiToastAnnounceVisible(pToast);
	if ( !__xuiToastNotifyClose(pToast, iToastId, iReason) && pAlive != NULL ) *pAlive = 0;
	return iRet;
}

static int __xuiToastRemovePendingAt(xui_toast_model_t* pToast, int iIndex, int iReason, int* pAlive)
{
	xui_toast_item_t retired;
	int iToastId;
	int i;
	int iRet;

	if ( !__xuiToastValid(pToast) || (iIndex < 0) || (iIndex >= pToast->iPendingCount) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
    int changed=__xuiToastChange(pToast);if(changed!=XUI_OK)return changed;
	if ( pAlive != NULL ) *pAlive = 1;
	iToastId = pToast->arrPending[iIndex].iId;
	retired=pToast->arrPending[iIndex];
    memset(&pToast->arrPending[iIndex],0,sizeof(retired));
	for ( i = iIndex; i + 1 < pToast->iPendingCount; i++ ) {
		__xuiToastItemMove(&pToast->arrPending[i], &pToast->arrPending[i + 1]);
	}
	pToast->iPendingCount--;
	__xuiToastCountAdd(&pToast->iCloseCount, 1);
	__xuiToastCountAdd(&pToast->iChangeCount, 1);
	iRet = XUI_OK;
    iRet=__xuiToastItemRetire(pToast,&retired,iRet);
	if ( !__xuiToastNotifyClose(pToast, iToastId, iReason) && pAlive != NULL ) *pAlive = 0;
	return iRet;
}

static int __xuiToastRequestActiveClose(xui_toast_model_t* pToast, int iIndex, int iReason, bool bFromInput)
{
	xui_toast_item_t* pItem;
	int iRet;

	if ( !__xuiToastValid(pToast) || (iIndex < 0) || (iIndex >= pToast->iActiveCount) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
    int changed=__xuiToastChange(pToast);if(changed!=XUI_OK)return changed;
	pItem = &pToast->arrActive[iIndex];
	if ( pItem->bClosing ) {
		return XUI_OK;
	}
	pItem->bClosing = 1;
	pItem->iCloseReason = iReason;
	if ( pToast->arrWidgets[iIndex] != NULL ) {
		iRet = xuiWidgetInvalidate(pToast->arrWidgets[iIndex], XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		if ( iRet != XUI_OK ) {
			pItem->bClosing = 0;
			pItem->iCloseReason = 0;
			return iRet;
		}
#if defined(_WIN32)
		if ( pToast->pOwner->arrAccessibleBases[iIndex] == pItem->iAccessibleBase ) {
			unsigned iOffset = iReason == XUI_TOAST_CLOSE_CLICK ? (pItem->onClick ? 1u : 0u) :
				(__xuiToastHasAccessibleClose(pItem) ? 2u : 0u);
			if ( iOffset ) xuiInternalNativeAccessibilityPrepareTransientInvoke(pToast->arrWidgets[iIndex],
				pItem->iAccessibleBase + iOffset, bFromInput);
		}
#else
		(void)bFromInput;
#endif
	}
	return XUI_OK;
}

static int __xuiToastProcessClosing(xui_toast_model_t* pToast, int* pAlive)
{
	xui_toast_click_proc onClick;
	void* pUser;
	int bAlive;
	int iId;
	int iReason;
	int iIndex;
	int i;
	int iRet;

	if ( !__xuiToastValid(pToast) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pAlive != NULL ) *pAlive = 1;
	i = 0;
	while ( i < pToast->iActiveCount ) {
		if ( !pToast->arrActive[i].bClosing ) {
			i++;
			continue;
		}
		iId = pToast->arrActive[i].iId;
		iReason = pToast->arrActive[i].iCloseReason;
		onClick = (iReason == XUI_TOAST_CLOSE_CLICK) ? pToast->arrActive[i].onClick : NULL;
		pUser = pToast->arrActive[i].pUser;
        xui_callback_owner_t selected=pToast->arrActive[i].tClickOwner;
		if ( !__xuiToastNotifyClick(pToast, onClick, iId, pUser,&selected) ) {
			if ( pAlive != NULL ) *pAlive = 0;
			return XUI_OK;
		}
		iIndex = __xuiToastFindActiveById(pToast, iId);
		if ( iIndex >= 0 ) {
			bAlive = 1;
			iRet = __xuiToastRemoveActiveAt(pToast, iIndex, iReason, &bAlive);
			if ( !bAlive ) {
				if ( pAlive != NULL ) *pAlive = 0;
				return iRet;
			}
			if ( iRet != XUI_OK ) return iRet;
			i = 0;
			continue;
		}
		i = 0;
	}
	return XUI_OK;
}

static int __xuiToastProgressWidth(float fWidth, float fDuration, float fElapsed)
{
	if ( fWidth <= 4.0f || fDuration <= 0.0f ) return 0;
	return xuiInternalSnapPixel((fWidth - 4.0f) *
		__xuiToastClamp(1.0f - fElapsed / fDuration, 0.0f, 1.0f));
}

static int __xuiToastProgressChanged(const xui_toast_model_t* pToast,
	const xui_toast_item_t* pItem, float fOldElapsed)
{
	float fWidth = (float)xuiInternalSnapSize(pItem->tRect.fW);
	if ( pToast->tMetrics.fProgressHeight <= 0.0f ) return 0;
	/* The resolved shadow can reduce the painted width by two pixels. */
	return __xuiToastProgressWidth(fWidth, pItem->fDuration, fOldElapsed) !=
		__xuiToastProgressWidth(fWidth, pItem->fDuration, pItem->fElapsed) ||
		__xuiToastProgressWidth(fWidth - 2.0f, pItem->fDuration, fOldElapsed) !=
		__xuiToastProgressWidth(fWidth - 2.0f, pItem->fDuration, pItem->fElapsed);
}

static int __xuiToastUpdateService(xui_toast_model_t* pToast, float fDelta)
{
	int arrActiveIds[XUI_TOAST_VISIBLE_CAPACITY];
	int iActiveCount = 0;
	int iIndex;
	int bAlive;
	int i;
	int iRet;

	if ( !__xuiToastValid(pToast) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	/* Only items visible at entry can consume this frame, and only if still
	 * visible when their turn arrives. IDs survive slot changes on promotion. */
	if ( fDelta > 0.0f ) {
		xui_widget pFocus = xuiGetFocusWidget(pToast->pContext);
		for ( i = 0; i < pToast->iActiveCount; i++ ) {
			if ( pToast->arrWidgets[i] != pFocus && xuiWidgetGetVisible(pToast->arrWidgets[i]) )
				arrActiveIds[iActiveCount++] = pToast->arrActive[i].iId;
		}
	}
	iRet = __xuiToastSyncLayout(pToast);
	if ( iRet != XUI_OK ) return iRet;
	bAlive = 1;
	iRet = __xuiToastProcessClosing(pToast, &bAlive);
	if ( iRet != XUI_OK ) return iRet;
	if ( !bAlive ) return XUI_OK;
	if ( !__xuiToastRefreshHover(pToast, true, true) ) return XUI_OK;
	/* A timeout can reflow the stack and clear a later item's hover. Do not
	 * charge that item for the interval it had spent paused before the reflow. */
	if ( pToast->iHoverMask ) {
		for ( i = 0; i < iActiveCount; i++ ) {
			iIndex = __xuiToastFindActiveById(pToast, arrActiveIds[i]);
			if ( iIndex >= 0 && (pToast->iHoverMask & (1u << iIndex)) ) arrActiveIds[i] = 0;
		}
	}
	if ( iActiveCount > 0 ) {
		for ( i = 0; i < iActiveCount; i++ ) {
			xui_toast_item_t* pItem;
			float fOldElapsed;
			if ( arrActiveIds[i] == 0 ) continue;
			iIndex = __xuiToastFindActiveById(pToast, arrActiveIds[i]);
			if ( iIndex < 0 || pToast->arrActive[iIndex].bClosing ||
			     pToast->arrActive[iIndex].fDuration <= 0.0f ||
			     xuiGetFocusWidget(pToast->pContext) == pToast->arrWidgets[iIndex] ||
			     !xuiWidgetGetVisible(pToast->arrWidgets[iIndex]) ||
			     (pToast->iHoverMask & (1u << iIndex)) ) {
				continue;
			}
			if ( pToast->arrActive[iIndex].fElapsed >= pToast->arrActive[iIndex].fDuration ||
			     fDelta >= pToast->arrActive[iIndex].fDuration - pToast->arrActive[iIndex].fElapsed ) {
				bAlive = 1;
				iRet = __xuiToastRemoveActiveAt(pToast, iIndex,
					XUI_TOAST_CLOSE_TIMEOUT, &bAlive);
				if ( !bAlive ) return iRet;
				if ( iRet != XUI_OK ) return iRet;
				if ( !__xuiToastRefreshHover(pToast, true, true) ) return XUI_OK;
				continue;
			}
			pItem = &pToast->arrActive[iIndex];
			fOldElapsed = pItem->fElapsed;
            iRet=__xuiToastChange(pToast);if(iRet!=XUI_OK)return iRet;
			pItem->fElapsed += fDelta;
			if ( pToast->arrWidgets[iIndex] != NULL && __xuiToastProgressChanged(pToast, pItem, fOldElapsed) ) {
				iRet = xuiWidgetInvalidate(pToast->arrWidgets[iIndex],
					XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
				if ( iRet != XUI_OK ) return iRet;
			}
		}
	}
	return XUI_OK;
}

static int __xuiToastDrawTextLayout(xui_toast_model_t* pToast, xui_draw_context pDraw,
	const char* sText, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags)
{
	xui_text_layout_desc_t tDesc;
	xui_text_layout pLayout;
	xui_font pFont;
	int iRet;

	if ( !__xuiToastValid(pToast) || (pDraw == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( (sText == NULL) || (sText[0] == 0) ||
	     (tRect.fW <= 0) || (tRect.fH <= 0) ) {
		return XUI_OK;
	}
	pFont = __xuiToastFont(pToast);
	if ( pFont == NULL ) return XUI_OK;
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sText = sText;
	tDesc.iTextSize = -1;
	tDesc.pFont = pFont;
	tDesc.fMaxWidth = tRect.fW;
	tDesc.fMaxHeight = tRect.fH;
	tDesc.iWrapMode = XUI_TEXT_WRAP_WORD;
	tDesc.iFlags = iFlags;
	tDesc.fLineGap = 2.0f;
	iRet = pToast->pOwner->pParagraphLayout ? xuiTextLayoutReset(pToast->pOwner->pParagraphLayout,&tDesc)
        : xuiTextLayoutCreate(pToast->pContext,&pToast->pOwner->pParagraphLayout,&tDesc);
	pLayout=pToast->pOwner->pParagraphLayout;
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	iRet = xuiInternalTextLayoutDrawContext(pLayout, pDraw, tRect, iColor, 0);
	return iRet;
}

static int __xuiToastDrawAtlas(xui_toast_model_t* pToast, xui_draw_context pDraw, const char* sName, xui_rect_t tDst, uint32_t iColor)
{
	xui_surface pAtlas;
	xui_rect_t tSrc;
	int iRet;

	if ( !__xuiToastValid(pToast) || (pDraw == NULL) || (sName == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( tDst.fW <= 0 || tDst.fH <= 0 ) return XUI_OK;
	pAtlas = NULL;
	iRet = xuiBuiltinAssetGetAtlas(pToast->pContext, &pAtlas);
	if ( iRet == XUI_OK ) {
		iRet = xuiBuiltinAssetGetRect(sName, &tSrc);
	}
	if ( (iRet == XUI_OK) && (pAtlas != NULL) ) {
		return xuiInternalDrawSurface(pDraw, pAtlas, tSrc, xuiInternalSnapRect(tDst), iColor, 0);
	}
	return iRet;
}

static int __xuiToastRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
    xui_manager_scope_t managerCall={0};
	xui_toast_item_view_t* pView;
	xui_toast_model_t* pToast;
	xui_toast_colors_t tColors;
	xui_toast_item_t* pItem;
	xui_rect_t tRect;
	xui_rect_t tShadow;
	xui_rect_t tBand;
	xui_rect_t tIconBg;
	xui_rect_t tIcon;
	xui_rect_t tClose;
	xui_rect_t tProgress;
	uint32_t iTypeColor;
	uint32_t iCloseColor;
	float fIconInset;
	int iProgressWidth;
	int iRet;

	(void)iStateId;
	pView = (xui_toast_item_view_t*)pUser;
	pToast = (pView != NULL && pView->pToast != NULL) ? &pView->pToast->tModel : NULL;
    int entered=pToast ? xuiInternalManagerScopeBegin(&pToast->pOwner->tOwned,&managerCall):XUI_ERROR_INVALID_STATE;
    if(entered!=XUI_OK)XUI_TOAST_NATIVE_RETURN(entered);
	if ( !__xuiToastValid(pToast) || (pView->iSlot < 0) || (pView->iSlot >= pToast->iActiveCount) || (pDraw == NULL) ) {
		XUI_TOAST_NATIVE_RETURN(XUI_OK);
	}
	pItem = &pToast->arrActive[pView->iSlot];
	tRect = xuiInternalSnapRect((xui_rect_t){0.0f, 0.0f, pItem->tRect.fW, pItem->tRect.fH});
	if ( tRect.fW <= 0 || tRect.fH <= 0 ) XUI_TOAST_NATIVE_RETURN(XUI_OK);
	__xuiToastResolveColors(pWidget, pToast, &tColors);
	float fRadius = xuiInternalStyleRadius(pWidget, "toast.radius", pToast->fRadius);
	iTypeColor = __xuiToastTypeColor(&tColors, pItem->iType);
	if ( (__xuiToastAlpha(tColors.iShadowColor) != 0) ) {
		tShadow = tRect;
		iRet = xuiInternalDrawBox(pDraw, tShadow, fRadius, tColors.iShadowColor, 0, 0);
		if ( iRet != XUI_OK ) XUI_TOAST_NATIVE_RETURN(iRet);
		tRect.fW = __xuiToastMax(1.0f, tRect.fW - 2.0f);
		tRect.fH = __xuiToastMax(1.0f, tRect.fH - 2.0f);
	}
	iRet = xuiInternalDrawBox(pDraw, tRect, fRadius, tColors.iBackgroundColor, 1, tColors.iBorderColor);
	if ( iRet != XUI_OK ) XUI_TOAST_NATIVE_RETURN(iRet);
	tBand = (xui_rect_t){0, 0, (tRect.fW < 4) ? tRect.fW : 4, tRect.fH};
	iRet = xuiInternalFillBoxPart(pDraw, tRect, tBand, fRadius, iTypeColor);
	if ( iRet != XUI_OK ) XUI_TOAST_NATIVE_RETURN(iRet);
	tIconBg = xuiInternalSnapRect(pItem->tIconRect);
	if ( tIconBg.fW > 0 && tIconBg.fH > 0 ) {
		iRet = xuiInternalDrawRectFill(pDraw, tIconBg, __xuiToastStyleColor(pWidget, "toast.icon.background.color", __xuiToastColorWithAlpha(iTypeColor, 32)));
		if ( iRet != XUI_OK ) XUI_TOAST_NATIVE_RETURN(iRet);
	}
	fIconInset = __xuiToastMin(3.0f,
		__xuiToastMax(0.0f, (float)pItem->tIconRect.fW * 0.1f));
	tIcon = xuiInternalInsetRect(pItem->tIconRect, fIconInset);
	iRet = __xuiToastDrawAtlas(pToast, pDraw,
		__xuiToastIconName(pItem->iType), tIcon, iTypeColor);
	if ( iRet != XUI_OK && pItem->tIconRect.fW > 0 && pItem->tIconRect.fH > 0 ) {
		iRet = xuiInternalDrawCircleFill(pDraw, pItem->tIconRect.fX + pItem->tIconRect.fW * 0.5f, pItem->tIconRect.fY + pItem->tIconRect.fH * 0.5f, pItem->tIconRect.fW * 0.28f, iTypeColor);
		if ( iRet != XUI_OK ) XUI_TOAST_NATIVE_RETURN(iRet);
	}
	if ( (pItem->sTitle != NULL) && (pItem->sTitle[0] != 0) ) {
		iRet = __xuiToastDrawTextLayout(pToast, pDraw, pItem->sTitle, pItem->tTitleRect,
			tColors.iTextColor, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
		if ( iRet != XUI_OK ) XUI_TOAST_NATIVE_RETURN(iRet);
	}
	iRet = __xuiToastDrawTextLayout(pToast, pDraw, pItem->sMessage, pItem->tMessageRect,
		tColors.iMutedTextColor, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_TOP | XUI_TEXT_CLIP);
	if ( iRet != XUI_OK ) XUI_TOAST_NATIVE_RETURN(iRet);
	iCloseColor = (!pItem->bClosing && (pToast->iHoverCloseMask & (1u << pView->iSlot))) ?
		tColors.iCloseHoverColor : tColors.iCloseColor;
	tClose = xuiInternalInsetRect(pItem->tCloseRect,
		__xuiToastMax(0.0f, ((float)pItem->tCloseRect.fW - 10.0f) * 0.5f));
	iRet = __xuiToastDrawAtlas(pToast, pDraw, "clear_10", tClose, iCloseColor);
	if ( iRet != XUI_OK && tClose.fW > 0 && tClose.fH > 0 ) {
		iRet = xuiInternalDrawLine(pDraw, tClose.fX, tClose.fY, tClose.fX + tClose.fW, tClose.fY + tClose.fH, 1.0f, iCloseColor);
		if ( iRet == XUI_OK ) iRet = xuiInternalDrawLine(pDraw, tClose.fX + tClose.fW, tClose.fY, tClose.fX, tClose.fY + tClose.fH, 1.0f, iCloseColor);
		if ( iRet != XUI_OK ) XUI_TOAST_NATIVE_RETURN(iRet);
	}
	iProgressWidth = __xuiToastProgressWidth(tRect.fW, pItem->fDuration, pItem->fElapsed);
	if ( iProgressWidth > 0 && pToast->tMetrics.fProgressHeight > 0.0f ) {
		float fProgressHeight = __xuiToastMin(pToast->tMetrics.fProgressHeight, tRect.fH);
		tProgress = xuiInternalRectFromFloatNearest(4.0f, tRect.fH - fProgressHeight, (float)iProgressWidth, fProgressHeight);
		if ( tProgress.fH > 0 ) {
			iRet = xuiInternalFillBoxPart(pDraw, tRect, tProgress, fRadius,
				__xuiToastStyleColor(pWidget, "toast.progress.color",
					__xuiToastColorWithAlpha(iTypeColor, 96)));
			if ( iRet != XUI_OK ) XUI_TOAST_NATIVE_RETURN(iRet);
		}
	}
	if ( tRect.fW > 4 && tRect.fH > 4 &&
	     xuiGetFocusWidget(pToast->pContext) == pWidget ) {
		iRet = xuiInternalDrawBox(pDraw, xuiInternalInsetRect(tRect, 2), xuiInternalInsetRadius(tRect, fRadius, 2), 0, 2,
			tColors.iTextColor);
		if ( iRet != XUI_OK ) XUI_TOAST_NATIVE_RETURN(iRet);
	}
	XUI_TOAST_NATIVE_RETURN(XUI_OK);
}

static int __xuiToastUpdate(xui_widget pWidget, float fDelta, void* pUser)
{
    xui_manager_scope_t managerCall={0};
	xui_toast pOwner = pUser;

	(void)pWidget;
	int entered=xuiInternalManagerScopeBegin(&pOwner->tOwned,&managerCall);
    if(entered!=XUI_OK)XUI_TOAST_NATIVE_RETURN(entered);
	if ( pOwner->bUpdating || (!pOwner->tModel.iActiveCount && !pOwner->tModel.iPendingCount) )
		XUI_TOAST_NATIVE_RETURN(XUI_OK);
	/* A nested xuiUpdate from a callback must not replay this close or tick peers. */
	pOwner->bUpdating = true;
	int iRet = __xuiToastUpdateService(&pOwner->tModel, fDelta);
	pOwner->bUpdating = false;
	XUI_TOAST_NATIVE_RETURN(iRet);
}

static int __xuiToastKeyboardEvent(xui_widget pWidget, const xui_event_t* pEvent,
	xui_toast_model_t* pToast, xui_toast_item_view_t* pView)
{
	xui_toast pOwner = pToast->pOwner;
	if ( pEvent->iPhase != XUI_EVENT_PHASE_TARGET || pEvent->pTarget != pWidget ) return XUI_OK;
	if ( pView->iPressedId && pView->iFocusGeneration != pToast->pContext->iFocusGeneration )
		pView->iPressedId = 0;
	if ( pEvent->iType == XUI_EVENT_FOCUS ) {
		if ( xuiGetFocusWidget(pToast->pContext) != pWidget ) return XUI_OK;
		if ( __xuiToastWidgetSlot(pToast, pEvent->pRelated) < 0 ) {
			__xuiToastForgetKeyboardFocus(pOwner);
			if ( pEvent->pRelated != NULL &&
			     xuiWidgetLifetimeWatch(pEvent->pRelated, &pOwner->tKeyboardReturnWatch,
				__xuiToastKeyboardReturnGone, pOwner) == XUI_OK ) pOwner->pKeyboardReturn = pEvent->pRelated;
		}
		pOwner->pKeyboardWidget = pWidget;
		return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	if ( pEvent->iType == XUI_EVENT_BLUR ) {
		if ( pOwner->pKeyboardWidget == pWidget && __xuiToastWidgetSlot(pToast, pEvent->pRelated) < 0 )
			__xuiToastForgetKeyboardFocus(pOwner);
		return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	int iKey = pEvent->iKey;
	if ( (iKey != XUI_KEY_ENTER && iKey != XUI_KEY_SPACE && iKey != XUI_KEY_ESCAPE) ||
	     xuiGetFocusWidget(pToast->pContext) != pWidget || pView->iSlot >= pToast->iActiveCount ) return XUI_OK;
	xui_toast_item_t* pItem = &pToast->arrActive[pView->iSlot];
	if ( pEvent->iType == XUI_EVENT_KEY_DOWN ) {
		if ( pEvent->iModifiers != 0 ) return XUI_OK;
		if ( !(pEvent->iFlags & XUI_INTERNAL_EVENT_KEY_REPEAT) && !pItem->bClosing &&
		     pOwner->arrLayoutIds[pView->iSlot] == pItem->iId && (iKey == XUI_KEY_ESCAPE || pItem->onClick != NULL) ) {
			pView->iPressedKey = iKey;
			pView->iFocusGeneration = pToast->pContext->iFocusGeneration;
			pView->iPressedId = pItem->iId;
		}
		return XUI_EVENT_DISPATCH_STOP;
	}
	if ( pView->iPressedId == 0 || iKey != pView->iPressedKey ) return XUI_OK;
	int iPressedId = pView->iPressedId;
	pView->iPressedId = 0;
	/* Release on the same item: held or stale keys cannot reach a promoted toast
	 * or repeat on the control that receives focus after dismissal. */
	if ( iPressedId == pItem->iId && !pItem->bClosing && pEvent->iModifiers == 0 ) {
		int iRet = __xuiToastRequestActiveClose(pToast, pView->iSlot,
			iKey == XUI_KEY_ESCAPE ? XUI_TOAST_CLOSE_BUTTON : XUI_TOAST_CLOSE_CLICK, true);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_EVENT_DISPATCH_STOP;
}

static int __xuiToastEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
    xui_manager_scope_t managerCall={0};
	xui_toast_item_view_t* pView;
	xui_toast_model_t* pToast;
	xui_toast_item_t* pItem;
	xui_toast_press_t* pPress;
	xui_rect_t tWorld;
	float fLocalX;
	float fLocalY;
	int bClose;
	int iRet;

	pView = (xui_toast_item_view_t*)pUser;
	pToast = (pView != NULL && pView->pToast != NULL) ? &pView->pToast->tModel : NULL;
    int entered=pToast ? xuiInternalManagerScopeBegin(&pToast->pOwner->tOwned,&managerCall):XUI_ERROR_INVALID_STATE;
    if(entered!=XUI_OK)XUI_TOAST_NATIVE_RETURN(entered);
	if ( !__xuiToastValid(pToast) || pEvent == NULL || pView->iSlot < 0 ) {
		XUI_TOAST_NATIVE_RETURN(XUI_OK);
	}
	if ( pEvent->iType == XUI_EVENT_FOCUS || pEvent->iType == XUI_EVENT_BLUR ||
	     pEvent->iType == XUI_EVENT_KEY_DOWN || pEvent->iType == XUI_EVENT_KEY_UP )
		XUI_TOAST_NATIVE_RETURN(__xuiToastKeyboardEvent(pWidget, pEvent, pToast, pView));
	if ( pEvent->iType == XUI_EVENT_POINTER_ENTER || pEvent->iType == XUI_EVENT_POINTER_MOVE ||
	     pEvent->iType == XUI_EVENT_POINTER_LEAVE || pEvent->iType == XUI_EVENT_POINTER_CAPTURE_LOST ) {
		(void)__xuiToastRefreshHover(pToast, true, false);
		if ( pEvent->iType == XUI_EVENT_POINTER_ENTER || pEvent->iType == XUI_EVENT_POINTER_MOVE )
			XUI_TOAST_NATIVE_RETURN(XUI_EVENT_DISPATCH_STOP);
		if ( pEvent->iType == XUI_EVENT_POINTER_LEAVE ) XUI_TOAST_NATIVE_RETURN(XUI_OK);
	}
	/* The dispatcher has loaded this pointer's bounded context slot. Keep the
	 * identity too, since that slot can later be recycled for another contact. */
	const xui_pointer_state_t* pPointer = pToast->pContext->pInputPointerState;
	if ( pPointer == NULL || pPointer->iPointerId != pEvent->iPointerId ||
	     pPointer->iPointerType != pEvent->iPointerType ) XUI_TOAST_NATIVE_RETURN(XUI_OK);
	pPress = &pToast->pOwner->arrPresses[pPointer - pToast->pContext->arrPointerStates];
	if ( pEvent->iType == XUI_EVENT_POINTER_CAPTURE_LOST ) {
		if ( pPress->iSlot == pView->iSlot && pPress->iPointerId == pEvent->iPointerId &&
		     pPress->iPointerType == pEvent->iPointerType ) pPress->iPressedId = 0;
		XUI_TOAST_NATIVE_RETURN(XUI_OK);
	}
	if ( pView->iSlot >= pToast->iActiveCount ) XUI_TOAST_NATIVE_RETURN(XUI_OK);
	pItem = &pToast->arrActive[pView->iSlot];
	tWorld = xuiWidgetGetWorldRect(pWidget);
	fLocalX = pEvent->fX - tWorld.fX;
	fLocalY = pEvent->fY - tWorld.fY;
	switch ( pEvent->iType ) {
	case XUI_EVENT_POINTER_DOWN:
		if ( pEvent->iButton == XUI_POINTER_BUTTON_LEFT ) {
			*pPress = (xui_toast_press_t){pEvent->iPointerId, pEvent->iPointerType, pView->iSlot,
				pItem->bClosing || !__xuiToastPointInRect(tWorld, pEvent->fX, pEvent->fY) ? 0 : pItem->iId,
				__xuiToastPointInRect(pItem->tCloseRect, fLocalX, fLocalY)};
		}
		XUI_TOAST_NATIVE_RETURN(XUI_OK);
	case XUI_EVENT_POINTER_CLICK:
		if ( pEvent->iButton != XUI_POINTER_BUTTON_LEFT ||
		     pPress->iPointerId != pEvent->iPointerId || pPress->iPointerType != pEvent->iPointerType ) {
			XUI_TOAST_NATIVE_RETURN(XUI_EVENT_DISPATCH_STOP);
		}
		/* Slot widgets outlive their data; another item can be in this slot on release. */
		if ( pPress->iSlot != pView->iSlot || pPress->iPressedId != pItem->iId || pItem->bClosing ||
		     !__xuiToastPointInRect(tWorld, pEvent->fX, pEvent->fY) ) {
			pPress->iPressedId = 0;
			XUI_TOAST_NATIVE_RETURN(XUI_EVENT_DISPATCH_STOP);
		}
		pPress->iPressedId = 0;
		bClose = __xuiToastPointInRect(pItem->tCloseRect, fLocalX, fLocalY);
		if ( bClose != pPress->bPressedClose ) XUI_TOAST_NATIVE_RETURN(XUI_EVENT_DISPATCH_STOP);
		iRet = __xuiToastRequestActiveClose(pToast, pView->iSlot,
			bClose ? XUI_TOAST_CLOSE_BUTTON : XUI_TOAST_CLOSE_CLICK, true);
		if ( iRet < 0 ) XUI_TOAST_NATIVE_RETURN(iRet);
		XUI_TOAST_NATIVE_RETURN(XUI_EVENT_DISPATCH_STOP);
	default:
		break;
	}
	XUI_TOAST_NATIVE_RETURN(XUI_OK);
}

static const xui_toast_item_t* __xuiToastAccessibleItem(xui_widget pWidget, const xui_toast_item_view_t* pView)
{
	if ( pView == NULL || pView->pToast == NULL ) return NULL;
	xui_toast_model_t* pToast = &pView->pToast->tModel;
	int i = pView->iSlot;
	if ( !__xuiToastValid(pToast) || i < 0 || i >= pToast->iActiveCount ||
	     pToast->arrWidgets[i] != pWidget || !xuiWidgetGetEffectiveVisible(pWidget) ||
	     pView->pToast->arrAccessibleBases[i] != pToast->arrActive[i].iAccessibleBase ) return NULL;
	return &pToast->arrActive[i];
}

static int __xuiToastAccessibleCount(xui_widget pWidget, void* pUser)
{
	const xui_toast_item_t* pItem = __xuiToastAccessibleItem(pWidget, pUser);
	return pItem ? 1 + (pItem->onClick != NULL) + __xuiToastHasAccessibleClose(pItem) : 0;
}

static int __xuiToastAccessibleGet(xui_widget pWidget, int iIndex,
	xui_accessible_node_t* pNode, void* pUser)
{
	const xui_toast_item_t* pItem = __xuiToastAccessibleItem(pWidget, pUser);
	if ( pItem == NULL || iIndex < 0 ) return XUI_ERROR_NOT_FOUND;
	int bClose = __xuiToastHasAccessibleClose(pItem);
	int bAction = pItem->onClick != NULL;
	if ( iIndex > bAction + bClose ) return XUI_ERROR_NOT_FOUND;
	int bEnabled = !pItem->bClosing && xuiWidgetGetEffectiveEnabled(pWidget);
	xui_rect_t tWorld = xuiWidgetGetWorldRect(pWidget);
	pNode->iId = pItem->iAccessibleBase;
	pNode->tBounds = tWorld;
	if ( !bEnabled ) pNode->iState |= XUI_ACCESSIBLE_STATE_DISABLED;
	if ( iIndex == 0 ) {
		int bTitle = pItem->sTitle[0] != 0;
		pNode->iRole = XUI_ACCESSIBLE_ROLE_GROUP;
		pNode->sName = xuiWidgetGetAccessibleName(pWidget);
		if ( !pNode->sName ) pNode->sName = bTitle ? pItem->sTitle :
			(pItem->sMessage[0] ? pItem->sMessage : "Notification");
		pNode->sDescription = xuiWidgetGetAccessibleDescription(pWidget);
		if ( !pNode->sDescription && bTitle ) pNode->sDescription = pItem->sMessage;
		if ( bEnabled && xuiInternalInputFocusAllowed(xuiWidgetGetContext(pWidget), pWidget) )
			pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS);
		return XUI_OK;
	}
	pNode->iParentId = pItem->iAccessibleBase;
	pNode->iRole = XUI_ACCESSIBLE_ROLE_BUTTON;
	if ( bEnabled ) pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE);
	if ( bAction && iIndex == 1 ) {
		pNode->iId += 1;
		pNode->sName = "Activate";
		if ( bClose ) pNode->tBounds.fW = pItem->tCloseRect.fX;
	} else {
		pNode->iId += 2;
		pNode->sName = "Close";
		pNode->tBounds = pItem->tCloseRect;
		pNode->tBounds.fX += tWorld.fX;
		pNode->tBounds.fY += tWorld.fY;
	}
	if ( pNode->tBounds.fW <= 0 || pNode->tBounds.fH <= 0 ) pNode->iState |= XUI_ACCESSIBLE_STATE_OFFSCREEN;
	return XUI_OK;
}

static int __xuiToastAccessibleAction(xui_widget pWidget, uint64_t iNodeId,
	int iAction, const void* pPayload, void* pUser)
{
	xui_toast_item_view_t* pView = pUser;
	const xui_toast_item_t* pItem = __xuiToastAccessibleItem(pWidget, pView);
	(void)pPayload;
	if ( pItem == NULL || iNodeId < pItem->iAccessibleBase || iNodeId > pItem->iAccessibleBase + 2 )
		return XUI_ERROR_NOT_FOUND;
	if ( pItem->bClosing || !xuiWidgetGetEffectiveEnabled(pWidget) ) return XUI_ERROR_INVALID_STATE;
	xui_context pContext = xuiWidgetGetContext(pWidget);
	if ( iAction == XUI_ACCESSIBLE_ACTION_FOCUS && iNodeId == pItem->iAccessibleBase )
		return xuiInternalInputFocusAllowed(pContext, pWidget) ? xuiSetFocusWidget(pContext, pWidget) : XUI_ERROR_UNSUPPORTED;
	if ( iAction != XUI_ACCESSIBLE_ACTION_ACTIVATE ) return XUI_ERROR_UNSUPPORTED;
	int iReason;
	if ( iNodeId == pItem->iAccessibleBase + 1 && pItem->onClick ) iReason = XUI_TOAST_CLOSE_CLICK;
	else if ( iNodeId == pItem->iAccessibleBase + 2 && __xuiToastHasAccessibleClose(pItem) ) iReason = XUI_TOAST_CLOSE_BUTTON;
	else return XUI_ERROR_NOT_FOUND;
	xui_manager_scope_t managerCall = {0};
	int iRet = xuiInternalManagerScopeBegin(&pView->pToast->tOwned, &managerCall);
	if ( iRet != XUI_OK ) return iRet;
	XUI_TOAST_STATUS_RETURN(__xuiToastRequestActiveClose(&pView->pToast->tModel, pView->iSlot, iReason, false));
}

static int __xuiToastTypeInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_cache_policy_t tPolicy;
	xui_toast_item_view_t* pView;
	const xui_toast_item_view_t* pCreateView;
	int iRet;

	(void)pUser;
	if ( (pWidget == NULL) || (pTypeData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pView = (xui_toast_item_view_t*)pTypeData;
	if ( pCreateData == NULL ) {
		pView->iSlot = -1;
		return xuiWidgetSetCacheRenderCallback(pWidget, NULL, NULL);
	}
	pCreateView = (const xui_toast_item_view_t*)pCreateData;
	*pView = *pCreateView;
	memset(&tPolicy, 0, sizeof(tPolicy));
	tPolicy.iSize = sizeof(tPolicy);
	tPolicy.iPolicy = XUI_CACHE_POLICY_SELF;
	tPolicy.iFlags = XUI_CACHE_CLEAR_ON_UPDATE | XUI_CACHE_UPDATE_ALL_STATES;
	tPolicy.iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
	iRet = xuiWidgetSetLayoutType(pWidget, XUI_LAYOUT_MANUAL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFlowMode(pWidget, XUI_FLOW_ABSOLUTE);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetOverflow(pWidget, XUI_OVERFLOW_VISIBLE);
	/* Stay out of ambient focus. A host's explicit notification shortcut can
	 * opt a slot in with xuiWidgetSetFocusable, then use xuiSetFocusWidget. */
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pWidget, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pWidget, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetVisible(pWidget, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEnabled(pWidget, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetLayer(pWidget, XUI_LAYER_TOOLTIP, 120 + pView->iSlot);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetCachePolicy(pWidget, &tPolicy);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetAccessibilityProvider(pWidget, __xuiToastAccessibleCount,
		__xuiToastAccessibleGet, __xuiToastAccessibleAction, pView);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_ENTER, __xuiToastEvent, pTypeData);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_LEAVE, __xuiToastEvent, pTypeData);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_MOVE, __xuiToastEvent, pTypeData);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_DOWN, __xuiToastEvent, pTypeData);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_CLICK, __xuiToastEvent, pTypeData);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_CAPTURE_LOST, __xuiToastEvent, pTypeData);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_FOCUS, __xuiToastEvent, pTypeData);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_BLUR, __xuiToastEvent, pTypeData);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_KEY_DOWN, __xuiToastEvent, pTypeData);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_KEY_UP, __xuiToastEvent, pTypeData);
	return iRet;
}

static void __xuiToastTypeDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_toast_item_view_t* pView;

	(void)pWidget;
	(void)pUser;
	pView = (xui_toast_item_view_t*)pTypeData;
	if ( pView != NULL ) {
		pView->pToast = NULL;
		pView->iSlot = -1;
	}
}

static xui_widget_type __xuiToastEnsureType(xui_context pContext)
{
	xui_widget_type pType;
	xui_widget_type_desc_t tDesc;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return NULL;
	}
	pType = xuiWidgetFindType(pContext, "toast-item");
	if ( pType != NULL ) {
		return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "toast-item";
	tDesc.pParent = xuiWidgetGetBaseType();
	tDesc.iTypeDataSize = sizeof(xui_toast_item_view_t);
	tDesc.onInit = __xuiToastTypeInit;
	tDesc.onDestroy = __xuiToastTypeDestroy;
	tDesc.onCacheRender = __xuiToastRender;
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet == XUI_OK ) {
		pType->iFlags |= XUI_INTERNAL_WIDGET_TYPE_PRESERVE_POINTER_FOCUS;
		__xuiToastRegisterColors(pContext, pType);
	}
	if ( iRet == XUI_ERROR_ALREADY_INITIALIZED ) {
		return xuiWidgetFindType(pContext, "toast-item");
	}
	return (iRet == XUI_OK) ? pType : NULL;
}

XUI_API int xuiToastCreatePreviewWidget(xui_context pContext, xui_widget* ppWidget)
{
	xui_widget_type pType;

	if ( ppWidget == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppWidget = NULL;
	if ( !xuiInternalContextIsValid(pContext) ) return XUI_ERROR_INVALID_ARGUMENT;
	pType = __xuiToastEnsureType(pContext);
	if ( pType == NULL ) return XUI_ERROR_NOT_INITIALIZED;
	return xuiWidgetCreateTyped(pContext, pType, ppWidget, NULL);
}

static void __xuiToastPartsInvalidated(void* raw)
{
    xui_toast owner=raw;owner->pPartsOwner=NULL;
    (void)xuiInternalManagerRequestClose(&owner->tOwned);
}
static int __xuiToastCreateWidgets(xui_toast_model_t* pToast)
{
	xui_widget_type pType;
	xui_toast_item_view_t tView;
	int i;
	int iRet;

	if ( !__xuiToastValid(pToast) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pType = __xuiToastEnsureType(pToast->pContext);
	if ( pType == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	for ( i = 0; i < XUI_TOAST_VISIBLE_CAPACITY; i++ ) {
		memset(&tView, 0, sizeof(tView));
		tView.pToast = pToast->pOwner;
		tView.iSlot = i;
		iRet = i==0 ? xuiWidgetCreateTyped(pToast->pContext,pType,&pToast->arrWidgets[i],&tView)
            : xuiInternalWidgetCreatePart(pToast->pOwner->pPartsOwner,pType,&pToast->arrWidgets[i],&tView);
		if ( iRet != XUI_OK ) return iRet;
        if(i==0){
            pToast->pOwner->pPartsOwner=pToast->arrWidgets[0];
            iRet=xuiWidgetLifetimeWatch(pToast->arrWidgets[0],&pToast->pOwner->tPartsWatch,__xuiToastPartsInvalidated,pToast->pOwner);
        }
        if(iRet==XUI_OK)iRet=i==0 ? xuiOverlayAttach(pToast->pContext,NULL,pToast->arrWidgets[0],XUI_LAYER_TOOLTIP,120)
            : xuiInternalWidgetOverlayAttachPart(pToast->pOwner->pPartsOwner,NULL,pToast->arrWidgets[i],XUI_LAYER_TOOLTIP,120+i);
		if ( iRet != XUI_OK ) return iRet;
	}
	/* The service must run even when slots are hidden or the viewport is empty. */
	xui_widget pService = NULL;
	xui_widget pPartsOwner = pToast->pOwner->pPartsOwner;
	iRet = xuiInternalWidgetCreatePart(pPartsOwner, xuiWidgetGetBaseType(), &pService, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetHitTestVisible(pService, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEnabled(pService, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetUpdateCallback(pService, __xuiToastUpdate, pToast->pOwner);
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetOverlayAttachPart(pPartsOwner, NULL, pService,
		XUI_LAYER_TOOLTIP, 120);
	return iRet;
}

XUI_API int xuiToastCreate(xui_context pContext, xui_toast* ppToast, const xui_toast_desc_t* pDesc)
{
	xui_toast_model_t* pToast=NULL;
	xui_toast owner=NULL;
	xui_call_scope_t construction={0};
	xui_lifetime_link_t constructionWatch={0};
	bool constructionAlive=false;
	int iRet;

	if ( ppToast == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*ppToast = NULL;
	if ( !xuiInternalContextIsValid(pContext) || !__xuiToastDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	int admission=xuiCallScopeBegin(pContext,&construction);if(admission!=XUI_OK)return admission;
	owner=xrtCalloc(1,sizeof(*owner));
	pToast=owner ? &owner->tModel:NULL;
	if(pToast)pToast->pOwner=owner;
	if ( pToast == NULL ) {
        return __xuiToastConstructorEnd(&construction,XUI_ERROR_OUT_OF_MEMORY,&constructionWatch,&constructionAlive,owner,ppToast);
    }
	pToast->pOwner->iMagic = XUI_TOAST_MAGIC;
	pToast->pContext = pContext;
	iRet=xuiInternalManagerRegister(pContext,&owner->tOwned,&g_xuiToastOwnedOps,owner);
	if(iRet!=XUI_OK){xrtFree(owner);owner=NULL;pToast=NULL;goto constructorDone;}
	constructionAlive=true;
	iRet=xuiInternalManagerWatch(&owner->tOwned,&constructionWatch,__xuiToastInvalidated,&constructionAlive);
	if(iRet!=XUI_OK)goto constructorDone;
	pToast->pFont = pDesc != NULL ? pDesc->pFont : NULL;
	pToast->iNextId = 1;
	pToast->iPlacement = (pDesc != NULL) ? pDesc->iPlacement : XUI_TOAST_PLACEMENT_TOP_RIGHT;
	pToast->iDirection = (pDesc != NULL) ? pDesc->iDirection : XUI_TOAST_DIRECTION_AUTO;
	__xuiToastDefaultMetrics(&pToast->tMetrics);
	__xuiToastDefaultColors(&pToast->tColors);
	if ( pDesc != NULL && pDesc->bHasMetrics ) pToast->tMetrics = pDesc->tMetrics;
	if ( pDesc != NULL && pDesc->bHasColors ) pToast->tColors = pDesc->tColors;
	pToast->tMetrics.iSize = sizeof(pToast->tMetrics);
	pToast->tColors.iSize = sizeof(pToast->tColors);
	iRet=xuiInternalFontAdmit(pContext,pToast->pFont);
	owner->bOwnedFont=pContext->pGroup && pToast->pFont && iRet==XUI_OK;
	if(iRet==XUI_OK)iRet=__xuiToastCreateWidgets(pToast);
constructorDone:
    return __xuiToastConstructorEnd(&construction,iRet,&constructionWatch,&constructionAlive,owner,ppToast);
}

static bool __xuiToastTrace(const void* raw,xrtownershipvisitor visit,void* user)
{
    const struct xui_toast_t* owner=raw;const xui_toast_model_t* model=&owner->tModel;
    if(owner->bOwnedFont && model->pFont && !visit(xuiFontOwnership(model->pFont),user))return false;
    for(int i=0;i<model->iActiveCount;++i)if(model->arrActive[i].tClickOwner.tReference.Data && !visit(model->arrActive[i].tClickOwner.tReference,user))return false;
    for(int i=0;i<model->iPendingCount;++i)if(model->arrPending[i].tClickOwner.tReference.Data && !visit(model->arrPending[i].tClickOwner.tReference,user))return false;
    if(owner->tCloseOwner.tReference.Data && !visit(owner->tCloseOwner.tReference,user))return false;
    return !owner->pParagraphLayout || xuiTextLayoutTraceOwnership(owner->pParagraphLayout,visit,user);
}
static int __xuiToastReady(const void* raw)
{
    const struct xui_toast_t* owner=raw;
    if(owner->iCallbackDepth)return XUI_ERROR_BUSY;
    return owner->pParagraphLayout ? xuiInternalTextLayoutDestroyReady(owner->pParagraphLayout):XUI_OK;
}
static int __xuiToastPrepare(void* raw,bool* complete)
{
    xui_toast owner=raw;*complete=owner->pParagraphLayout==NULL;
    if(*complete)return XUI_OK;
    bool consumed=false;int status=xuiTextLayoutDestroyOwnerChecked(owner->pParagraphLayout,&consumed);
    if(consumed)owner->pParagraphLayout=NULL;
    *complete=owner->pParagraphLayout==NULL;return status;
}
static void __xuiToastCloseParts(void* raw)
{
    xui_toast owner=raw;xui_widget parts=owner->pPartsOwner;owner->pPartsOwner=NULL;
    xuiLifetimeUnwatch(&owner->tPartsWatch);
    xui_widget focused=xuiGetFocusWidget(owner->tModel.pContext);
    if(__xuiToastWidgetSlot(&owner->tModel,focused)>=0)
        xuiInternalContextRecordFailure(owner->tModel.pContext,__xuiToastLeaveKeyboardFocus(&owner->tModel,focused));
    else __xuiToastForgetKeyboardFocus(owner);
    memset(owner->tModel.arrWidgets,0,sizeof(owner->tModel.arrWidgets));
    if(parts)xuiInternalContextRecordFailure(owner->tModel.pContext,xuiInternalWidgetRequestDestroy(parts,NULL));
}
static int __xuiToastFinalize(void* raw)
{
    xui_toast owner=raw;xui_toast_model_t* model=&owner->tModel;
    xui_cleanup_receipt_t receipt={0};xuiInternalCleanupStart(&receipt,XUI_OK);
    for(unsigned i=0;i<XUI_TOAST_VISIBLE_CAPACITY;++i)xuiInternalCleanupAdd(&receipt,__xuiToastItemRetire(model,&model->arrActive[i],XUI_OK));
    for(unsigned i=0;i<XUI_TOAST_QUEUE_CAPACITY;++i)xuiInternalCleanupAdd(&receipt,__xuiToastItemRetire(model,&model->arrPending[i],XUI_OK));
    if(owner->bOwnedFont)xuiInternalCleanupAdd(&receipt,xuiInternalFontRelease(model->pContext,model->pFont));
    xuiInternalCleanupAdd(&receipt,xuiInternalCallbackOwnerDropOutcome(model->pContext,&owner->tCloseOwner,receipt.status,receipt.error));
    xui_context context=model->pContext;owner->iMagic=0;xrtFree(owner);return xuiInternalCleanupEnd(context,&receipt);
}
static const xui_owned_manager_ops_t g_xuiToastOwnedOps={__xuiToastTrace,__xuiToastReady,__xuiToastPrepare,__xuiToastCloseParts,__xuiToastFinalize};
XUI_API int xuiToastDestroyOwnerChecked(xui_toast owner,bool* consumed)
{
    if(!consumed)return XUI_ERROR_INVALID_ARGUMENT;
    *consumed=false;if(!owner || owner->iMagic!=XUI_TOAST_MAGIC)return XUI_ERROR_INVALID_ARGUMENT;
    if(owner->tOwned.pending)return XUI_OK;
    xui_manager_scope_t scope={0};int status=xuiInternalManagerScopeBegin(&owner->tOwned,&scope);if(status!=XUI_OK)return status;
    status=xuiInternalManagerRequestClose(&owner->tOwned);*consumed=status==XUI_OK;
    return xuiInternalManagerScopeEnd(&scope,status);
}
XUI_API int xuiToastDestroyChecked(xui_toast owner)
{bool consumed=false;return xuiToastDestroyOwnerChecked(owner,&consumed);}
XUI_API void xuiToastDestroy(xui_toast owner)
{if(owner && owner->iMagic==XUI_TOAST_MAGIC)(void)xuiToastDestroyChecked(owner);}
XUI_API xui_context xuiToastGetContext(xui_toast owner)
{
    if(xuiInternalManagerReadStatus(owner ? &owner->tOwned:NULL)!=XUI_OK)return NULL;
    return owner && __xuiToastValid(&owner->tModel) ? owner->tModel.pContext:NULL;
}
XUI_API int xuiToastLifetimeWatch(xui_toast owner,xui_lifetime_link_t* link,xui_lifetime_invalidate_proc invalidated,void* user)
{return owner && __xuiToastValid(&owner->tModel) ? xuiInternalManagerWatch(&owner->tOwned,link,invalidated,user):XUI_ERROR_INVALID_ARGUMENT;}

XUI_API int xuiToastShowOwned(xui_toast pOwner,int iType,const char* sTitle,const char* sMessage,float fDuration,xui_toast_click_proc onClick,void* pUser,const xui_callback_owner_t* incoming,int* outputId)
{
    if(!outputId)return XUI_ERROR_INVALID_ARGUMENT;
    *outputId=0;
	xui_toast_model_t* pToast=pOwner ? &pOwner->tModel:NULL;
	xui_manager_scope_t managerCall={0};
	int managerAdmission=pOwner ? xuiInternalManagerScopeBegin(&pOwner->tOwned,&managerCall):XUI_ERROR_INVALID_ARGUMENT;
	if(managerAdmission!=XUI_OK)return managerAdmission;
	xui_toast_model_t tCandidate;
	xui_toast_item_t tDropped;
	xui_toast_item_t tItem;
	int iId;
	int iDroppedId;
	int iPromoted;
	int iRet;

	if ( !__xuiToastValid(pToast) || !__xuiToastTypeValid(iType) ||
	     !__xuiToastFloatValid(fDuration) || !xuiInternalCallbackOwnerValid(incoming) || (!onClick && incoming && incoming->onHold) ) {
		XUI_TOAST_STATUS_RETURN(XUI_ERROR_INVALID_ARGUMENT);
	}
    memset(&tItem,0,sizeof(tItem));
    xui_callback_owner_t candidate=incoming ? *incoming:(xui_callback_owner_t){0};
    bool held=false;iRet=xuiInternalCallbackHoldFresh(&candidate,&held);
    if(held)tItem.tClickOwner=candidate;
    if(iRet!=XUI_OK){
        if(held)XUI_TOAST_STATUS_RETURN(__xuiToastItemRetire(pToast,&tItem,iRet));
        XUI_TOAST_STATUS_RETURN(iRet);
    }
    if(!__xuiToastValid(pToast) || pToast->pContext->bCloseRequested){
        iRet=XUI_ERROR_INVALID_STATE;
        XUI_TOAST_STATUS_RETURN(__xuiToastItemRetire(pToast,&tItem,iRet));
    }
	tItem.sTitle = xrtStrDup(sTitle);
	tItem.sMessage = xrtStrDup(sMessage);
	if ( (tItem.sTitle == NULL) || (tItem.sMessage == NULL) ) {
		XUI_TOAST_STATUS_RETURN(__xuiToastItemRetire(pToast,&tItem,XUI_ERROR_OUT_OF_MEMORY));
	}
	tCandidate = *pToast;
	tCandidate.iExpectedRevision=pToast->pOwner->iRevision;
	memset(&tDropped, 0, sizeof(tDropped));
	iId = __xuiToastAllocateId(&tCandidate);
	if ( iId <= 0 || tCandidate.iExpectedRevision >= (UINT64_MAX >> 2) ) {
		XUI_TOAST_STATUS_RETURN(__xuiToastItemRetire(pToast,&tItem,XUI_ERROR_LIMIT_EXCEEDED));
	}
	tItem.iId = iId;
	/* Reserve three IDs per committed item, independent of the wrapping public ID. */
	tItem.iAccessibleBase = (tCandidate.iExpectedRevision + 1) << 2;
	tItem.iType = iType;
	tItem.fDuration = fDuration;
	tItem.onClick = onClick;
	tItem.pUser = pUser;
	iDroppedId = 0;
	if ( tCandidate.iPendingCount >= XUI_TOAST_QUEUE_CAPACITY ) {
		if ( !__xuiToastItemTake(tCandidate.arrPending,
			&tCandidate.iPendingCount, 0, &tDropped) ) {
			XUI_TOAST_STATUS_RETURN(__xuiToastItemRetire(pToast,&tItem,XUI_ERROR_INVALID_STATE));
		}
		iDroppedId = tDropped.iId;
		__xuiToastCountAdd(&tCandidate.iDropCount, 1);
		__xuiToastCountAdd(&tCandidate.iChangeCount, 1);
	}
	tCandidate.arrPending[tCandidate.iPendingCount] = tItem;
	tCandidate.iPendingCount++;
	__xuiToastCountAdd(&tCandidate.iShowCount, 1);
	__xuiToastCountAdd(&tCandidate.iChangeCount, 1);
	iPromoted = __xuiToastPromotePending(&tCandidate);
	if ( iPromoted < 0 ) {
		XUI_TOAST_STATUS_RETURN(__xuiToastItemRetire(pToast,&tItem,XUI_ERROR_INVALID_STATE));
	}
	if ( iPromoted > 0 ) {
		iRet = __xuiToastCommitLayoutCandidate(pToast, &tCandidate);
	} else {
		iRet=__xuiToastPublishCandidate(pToast,&tCandidate);
	}
	if ( iRet != XUI_OK ) {
		XUI_TOAST_STATUS_RETURN(__xuiToastItemRetire(pToast,&tItem,iRet));
	}
    memset(&tItem,0,sizeof(tItem));*outputId=iId;
	if ( iDroppedId > 0 ) {
		iRet=__xuiToastItemRetire(pToast,&tDropped,XUI_OK);
		(void)__xuiToastNotifyClose(pToast, iDroppedId, XUI_TOAST_CLOSE_CAPACITY_DROP);
	}
	XUI_TOAST_STATUS_RETURN(iRet);
}

XUI_API int xuiToastShow(xui_toast owner,int type,const char* title,const char* message,float duration,xui_toast_click_proc callback,void* user)
{int id=0;return xuiToastShowOwned(owner,type,title,message,duration,callback,user,NULL,&id)==XUI_OK ? id:-1;}

XUI_API int xuiToastClose(xui_toast pOwner, int iToastId)
{
	xui_toast_model_t* pToast=pOwner ? &pOwner->tModel:NULL;
	xui_manager_scope_t managerCall={0};
	int managerAdmission=pOwner ? xuiInternalManagerScopeBegin(&pOwner->tOwned,&managerCall):XUI_ERROR_INVALID_ARGUMENT;
	if(managerAdmission!=XUI_OK)return managerAdmission;
	int iIndex;

	if ( !__xuiToastValid(pToast) || (iToastId <= 0) ) {
		XUI_TOAST_STATUS_RETURN(XUI_ERROR_INVALID_ARGUMENT);
	}
	iIndex = __xuiToastFindActiveById(pToast, iToastId);
	if ( iIndex >= 0 ) {
		XUI_TOAST_STATUS_RETURN(__xuiToastRemoveActiveAt(pToast, iIndex, XUI_TOAST_CLOSE_API, NULL));
	}
	iIndex = __xuiToastFindPendingById(pToast, iToastId);
	if ( iIndex >= 0 ) {
		XUI_TOAST_STATUS_RETURN(__xuiToastRemovePendingAt(pToast, iIndex, XUI_TOAST_CLOSE_API, NULL));
	}
	XUI_TOAST_STATUS_RETURN(XUI_ERROR);
}

XUI_API int xuiToastClear(xui_toast pOwner)
{
	xui_toast_model_t* pToast=pOwner ? &pOwner->tModel:NULL;
	xui_manager_scope_t managerCall={0};
	int managerAdmission=pOwner ? xuiInternalManagerScopeBegin(&pOwner->tOwned,&managerCall):XUI_ERROR_INVALID_ARGUMENT;
	if(managerAdmission!=XUI_OK)return managerAdmission;
	xui_toast_item_t retired[XUI_TOAST_VISIBLE_CAPACITY+XUI_TOAST_QUEUE_CAPACITY];
	int arrIds[XUI_TOAST_VISIBLE_CAPACITY + XUI_TOAST_QUEUE_CAPACITY];
	int iCount;
	int i;
	int iRet;

	if ( !__xuiToastValid(pToast) ) {
		XUI_TOAST_STATUS_RETURN(XUI_ERROR_INVALID_ARGUMENT);
	}
    int changed=__xuiToastChange(pToast);if(changed!=XUI_OK)XUI_TOAST_STATUS_RETURN(changed);
	iCount = 0;
	for ( i = 0; i < pToast->iActiveCount; i++ ) {
		arrIds[iCount++] = pToast->arrActive[i].iId;
		retired[iCount-1]=pToast->arrActive[i];memset(&pToast->arrActive[i],0,sizeof(*retired));
	}
	for ( i = 0; i < pToast->iPendingCount; i++ ) {
		arrIds[iCount++] = pToast->arrPending[i].iId;
		retired[iCount-1]=pToast->arrPending[i];memset(&pToast->arrPending[i],0,sizeof(*retired));
	}
	pToast->iActiveCount = 0;
	pToast->iPendingCount = 0;
	__xuiToastCountAdd(&pToast->iCloseCount, iCount);
	__xuiToastCountAdd(&pToast->iChangeCount, 1);
	iRet = __xuiToastLayout(pToast);
	if ( iRet == XUI_OK ) __xuiToastSyncAccessibility(pToast);
    for(i=0;i<iCount;++i)iRet=__xuiToastItemRetire(pToast,&retired[i],iRet);
	for ( i = 0; i < iCount; i++ ) {
		if ( !__xuiToastNotifyClose(pToast, arrIds[i], XUI_TOAST_CLOSE_CLEAR) ) XUI_TOAST_STATUS_RETURN(iRet);
	}
	XUI_TOAST_STATUS_RETURN(iRet);
}

XUI_API int xuiToastGetActiveCount(xui_toast pOwner)
{
    int readStatus=xuiInternalManagerReadStatus(pOwner ? &pOwner->tOwned:NULL);
    if(readStatus!=XUI_OK)return 0;
	xui_toast_model_t* pToast=pOwner ? &pOwner->tModel:NULL;
	return (__xuiToastValid(pToast) ? pToast->iActiveCount : 0);
}

XUI_API int xuiToastGetPendingCount(xui_toast pOwner)
{
    int readStatus=xuiInternalManagerReadStatus(pOwner ? &pOwner->tOwned:NULL);
    if(readStatus!=XUI_OK)return 0;
	xui_toast_model_t* pToast=pOwner ? &pOwner->tModel:NULL;
	return (__xuiToastValid(pToast) ? pToast->iPendingCount : 0);
}

XUI_API int xuiToastSetPlacement(xui_toast pOwner, int iPlacement)
{
	xui_toast_model_t* pToast=pOwner ? &pOwner->tModel:NULL;
	xui_manager_scope_t managerCall={0};
	int managerAdmission=pOwner ? xuiInternalManagerScopeBegin(&pOwner->tOwned,&managerCall):XUI_ERROR_INVALID_ARGUMENT;
	if(managerAdmission!=XUI_OK)return managerAdmission;
	xui_toast_model_t tCandidate;
	int iRet;

	if ( !__xuiToastValid(pToast) || !__xuiToastPlacementValid(iPlacement) ) {
		XUI_TOAST_STATUS_RETURN(XUI_ERROR_INVALID_ARGUMENT);
	}
	if ( pToast->iPlacement == iPlacement ) XUI_TOAST_STATUS_RETURN(XUI_OK);
	tCandidate = *pToast;
	tCandidate.iExpectedRevision=pToast->pOwner->iRevision;
	tCandidate.iPlacement = iPlacement;
	__xuiToastCountAdd(&tCandidate.iChangeCount, 1);
	iRet = __xuiToastCommitLayoutCandidate(pToast, &tCandidate);
	XUI_TOAST_STATUS_RETURN(iRet);
}

XUI_API int xuiToastGetPlacement(xui_toast pOwner)
{
    int readStatus=xuiInternalManagerReadStatus(pOwner ? &pOwner->tOwned:NULL);
    if(readStatus!=XUI_OK)return 0;
	xui_toast_model_t* pToast=pOwner ? &pOwner->tModel:NULL;
	return (__xuiToastValid(pToast) ? pToast->iPlacement : XUI_TOAST_PLACEMENT_TOP_RIGHT);
}

XUI_API int xuiToastSetDirection(xui_toast pOwner, int iDirection)
{
	xui_toast_model_t* pToast=pOwner ? &pOwner->tModel:NULL;
	xui_manager_scope_t managerCall={0};
	int managerAdmission=pOwner ? xuiInternalManagerScopeBegin(&pOwner->tOwned,&managerCall):XUI_ERROR_INVALID_ARGUMENT;
	if(managerAdmission!=XUI_OK)return managerAdmission;
	xui_toast_model_t tCandidate;
	int iRet;

	if ( !__xuiToastValid(pToast) || !__xuiToastDirectionValid(iDirection) ) {
		XUI_TOAST_STATUS_RETURN(XUI_ERROR_INVALID_ARGUMENT);
	}
	if ( pToast->iDirection == iDirection ) XUI_TOAST_STATUS_RETURN(XUI_OK);
	tCandidate = *pToast;
	tCandidate.iExpectedRevision=pToast->pOwner->iRevision;
	tCandidate.iDirection = iDirection;
	__xuiToastCountAdd(&tCandidate.iChangeCount, 1);
	iRet = __xuiToastCommitLayoutCandidate(pToast, &tCandidate);
	XUI_TOAST_STATUS_RETURN(iRet);
}

XUI_API int xuiToastGetDirection(xui_toast pOwner)
{
    int readStatus=xuiInternalManagerReadStatus(pOwner ? &pOwner->tOwned:NULL);
    if(readStatus!=XUI_OK)return 0;
	xui_toast_model_t* pToast=pOwner ? &pOwner->tModel:NULL;
	return (__xuiToastValid(pToast) ? pToast->iDirection : XUI_TOAST_DIRECTION_AUTO);
}

XUI_API int xuiToastSetMetrics(xui_toast pOwner, const xui_toast_metrics_t* pMetrics)
{
	xui_toast_model_t* pToast=pOwner ? &pOwner->tModel:NULL;
	xui_manager_scope_t managerCall={0};
	int managerAdmission=pOwner ? xuiInternalManagerScopeBegin(&pOwner->tOwned,&managerCall):XUI_ERROR_INVALID_ARGUMENT;
	if(managerAdmission!=XUI_OK)return managerAdmission;
	xui_toast_model_t tCandidate;
	xui_toast_metrics_t tNewMetrics;
	int iRet;

	if ( !__xuiToastValid(pToast) || !__xuiToastMetricsValid(pMetrics) ) {
		XUI_TOAST_STATUS_RETURN(XUI_ERROR_INVALID_ARGUMENT);
	}
	tNewMetrics = *pMetrics;
	tNewMetrics.iSize = sizeof(tNewMetrics);
	if ( memcmp(&pToast->tMetrics, &tNewMetrics, sizeof(tNewMetrics)) == 0 ) XUI_TOAST_STATUS_RETURN(XUI_OK);
	tCandidate = *pToast;
	tCandidate.iExpectedRevision=pToast->pOwner->iRevision;
	tCandidate.tMetrics = tNewMetrics;
	if ( __xuiToastPromotePending(&tCandidate) < 0 ) {
		XUI_TOAST_STATUS_RETURN(XUI_ERROR_INVALID_ARGUMENT);
	}
	__xuiToastCountAdd(&tCandidate.iChangeCount, 1);
	iRet = __xuiToastCommitLayoutCandidate(pToast, &tCandidate);
	XUI_TOAST_STATUS_RETURN(iRet);
}

XUI_API int xuiToastGetMetrics(xui_toast pOwner, xui_toast_metrics_t* pMetrics)
{
    int readStatus=xuiInternalManagerReadStatus(pOwner ? &pOwner->tOwned:NULL);
    if(readStatus!=XUI_OK)return readStatus;
	xui_toast_model_t* pToast=pOwner ? &pOwner->tModel:NULL;
	if ( !__xuiToastValid(pToast) || (pMetrics == NULL) ) {
		return (XUI_ERROR_INVALID_ARGUMENT);
	}
	*pMetrics = pToast->tMetrics;
	pMetrics->iSize = sizeof(*pMetrics);
	return (XUI_OK);
}

XUI_API int xuiToastSetRadius(xui_toast pOwner, float fRadius)
{
	xui_toast_model_t* pToast=pOwner ? &pOwner->tModel:NULL;
	xui_manager_scope_t managerCall={0};
	int managerAdmission=pOwner ? xuiInternalManagerScopeBegin(&pOwner->tOwned,&managerCall):XUI_ERROR_INVALID_ARGUMENT;
	if(managerAdmission!=XUI_OK)return managerAdmission;
	if ( !__xuiToastValid(pToast) || !xuiInternalRadiusValid(fRadius) )
		XUI_TOAST_STATUS_RETURN(XUI_ERROR_INVALID_ARGUMENT);
	if ( pToast->fRadius == fRadius ) XUI_TOAST_STATUS_RETURN(XUI_OK);
	int iRet = __xuiToastChange(pToast);
	if ( iRet == XUI_OK ) iRet = __xuiToastInvalidateActive(pToast);
	if ( iRet == XUI_OK ) {
		pToast->fRadius = fRadius;
		__xuiToastCountAdd(&pToast->iChangeCount, 1);
	}
	XUI_TOAST_STATUS_RETURN(iRet);
}

XUI_API float xuiToastGetRadius(xui_toast pOwner)
{
	if ( xuiInternalManagerReadStatus(pOwner ? &pOwner->tOwned : NULL) != XUI_OK ) return 0.0f;
	return __xuiToastValid(&pOwner->tModel) ? pOwner->tModel.fRadius : 0.0f;
}

XUI_API int xuiToastSetColors(xui_toast pOwner, const xui_toast_colors_t* pColors)
{
	xui_toast_model_t* pToast=pOwner ? &pOwner->tModel:NULL;
	xui_manager_scope_t managerCall={0};
	int managerAdmission=pOwner ? xuiInternalManagerScopeBegin(&pOwner->tOwned,&managerCall):XUI_ERROR_INVALID_ARGUMENT;
	if(managerAdmission!=XUI_OK)return managerAdmission;
	xui_toast_colors_t tNewColors;
	xui_toast_colors_t tOldColors;
	int iRet;

	if ( !__xuiToastValid(pToast) || !__xuiToastColorsValid(pColors) ) {
		XUI_TOAST_STATUS_RETURN(XUI_ERROR_INVALID_ARGUMENT);
	}
	tNewColors = *pColors;
	tNewColors.iSize = sizeof(tNewColors);
	if ( memcmp(&pToast->tColors, &tNewColors, sizeof(tNewColors)) == 0 ) XUI_TOAST_STATUS_RETURN(XUI_OK);
	tOldColors = pToast->tColors;
    int changed=__xuiToastChange(pToast);if(changed!=XUI_OK)XUI_TOAST_STATUS_RETURN(changed);
	pToast->tColors = tNewColors;
	iRet = __xuiToastInvalidateActive(pToast);
	if ( iRet != XUI_OK ) {
		pToast->tColors = tOldColors;
		(void)__xuiToastInvalidateActive(pToast);
		XUI_TOAST_STATUS_RETURN(iRet);
	}
	__xuiToastCountAdd(&pToast->iChangeCount, 1);
	XUI_TOAST_STATUS_RETURN(XUI_OK);
}

XUI_API int xuiToastGetColors(xui_toast pOwner, xui_toast_colors_t* pColors)
{
    int readStatus=xuiInternalManagerReadStatus(pOwner ? &pOwner->tOwned:NULL);
    if(readStatus!=XUI_OK)return readStatus;
	xui_toast_model_t* pToast=pOwner ? &pOwner->tModel:NULL;
	if ( !__xuiToastValid(pToast) || (pColors == NULL) ) {
		return (XUI_ERROR_INVALID_ARGUMENT);
	}
	*pColors = pToast->tColors;
	pColors->iSize = sizeof(*pColors);
	return (XUI_OK);
}

XUI_API int xuiToastSetFont(xui_toast pOwner, xui_font pFont)
{
	xui_toast_model_t* pToast=pOwner ? &pOwner->tModel:NULL;
	xui_manager_scope_t managerCall={0};
	int managerAdmission=pOwner ? xuiInternalManagerScopeBegin(&pOwner->tOwned,&managerCall):XUI_ERROR_INVALID_ARGUMENT;
	if(managerAdmission!=XUI_OK)return managerAdmission;
    if(pToast->pFont==pFont)XUI_TOAST_STATUS_RETURN(XUI_OK);
    bool previousOwned=pOwner->bOwnedFont;
    xui_font_slot_update_t update={0};
    int status=xuiInternalFontSlotBegin(pToast->pContext,&pToast->pFont,pFont,true,&update);
    if(status!=XUI_OK)XUI_TOAST_STATUS_RETURN(status);
    pOwner->bOwnedFont=pToast->pContext->pGroup && pFont;
    xui_toast_model_t candidate=*pToast;
    candidate.iExpectedRevision=pOwner->iRevision;
    __xuiToastCountAdd(&candidate.iChangeCount,1);
    status=__xuiToastCommitLayoutCandidate(pToast,&candidate);
    bool committed=status==XUI_OK;
    if(!committed){pOwner->bOwnedFont=previousOwned;(void)xuiInternalFontSlotRestore(&update);}
    status=xuiInternalFontSlotEnd(&update,committed,status);
    XUI_TOAST_STATUS_RETURN(status);
}

XUI_API xui_font xuiToastGetFont(xui_toast pOwner)
{
    int readStatus=xuiInternalManagerReadStatus(pOwner ? &pOwner->tOwned:NULL);
    if(readStatus!=XUI_OK)return (xui_font){0};
	xui_toast_model_t* pToast=pOwner ? &pOwner->tModel:NULL;
	return (__xuiToastValid(pToast) ? __xuiToastFont(pToast) : NULL);
}

XUI_API int xuiToastSetCloseOwned(xui_toast owner,xui_toast_close_proc callback,void* user,const xui_callback_owner_t* incoming)
{
    if(!owner || !__xuiToastValid(&owner->tModel))return XUI_ERROR_INVALID_ARGUMENT;
    xui_manager_callback_update_t update={0};
    int status=xuiInternalManagerCallbackUpdateBegin(&owner->tOwned,&owner->tCloseOwner,callback!=NULL,incoming,&update);
    if(status!=XUI_OK)return status;
    owner->onClose=callback;owner->pCloseUser=callback ? user:NULL;
    xuiInternalManagerCallbackUpdatePublish(&update);
    return xuiInternalManagerCallbackUpdateEnd(&update,XUI_OK);
}
XUI_API int xuiToastSetClose(xui_toast owner,xui_toast_close_proc callback,void* user)
{return xuiToastSetCloseOwned(owner,callback,user,NULL);}

XUI_API xui_widget xuiToastGetItemWidget(xui_toast pOwner, int iSlot)
{
    int readStatus=xuiInternalManagerReadStatus(pOwner ? &pOwner->tOwned:NULL);
    if(readStatus!=XUI_OK)return (xui_widget){0};
	xui_toast_model_t* pToast=pOwner ? &pOwner->tModel:NULL;
	if ( !__xuiToastValid(pToast) || (iSlot < 0) || (iSlot >= XUI_TOAST_VISIBLE_CAPACITY) ) {
		return (NULL);
	}
	return (pToast->arrWidgets[iSlot]);
}

XUI_API xui_rect_t xuiToastGetItemRect(xui_toast pOwner, int iSlot)
{
    int readStatus=xuiInternalManagerReadStatus(pOwner ? &pOwner->tOwned:NULL);
    if(readStatus!=XUI_OK)return (xui_rect_t){0};
	xui_toast_model_t* pToast=pOwner ? &pOwner->tModel:NULL;
	if ( !__xuiToastValid(pToast) || (iSlot < 0) || (iSlot >= pToast->iActiveCount) ) {
		return ((xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f});
	}
	return (pToast->arrActive[iSlot].tRect);
}

XUI_API xui_rect_t xuiToastGetIconRect(xui_toast pOwner, int iSlot)
{
    int readStatus=xuiInternalManagerReadStatus(pOwner ? &pOwner->tOwned:NULL);
    if(readStatus!=XUI_OK)return (xui_rect_t){0};
	xui_toast_model_t* pToast=pOwner ? &pOwner->tModel:NULL;
	xui_rect_t tRect;

	if ( !__xuiToastValid(pToast) || (iSlot < 0) || (iSlot >= pToast->iActiveCount) ) {
		return ((xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f});
	}
	tRect = pToast->arrActive[iSlot].tIconRect;
	tRect.fX += pToast->arrActive[iSlot].tRect.fX;
	tRect.fY += pToast->arrActive[iSlot].tRect.fY;
	return (tRect);
}

XUI_API xui_rect_t xuiToastGetCloseRect(xui_toast pOwner, int iSlot)
{
    int readStatus=xuiInternalManagerReadStatus(pOwner ? &pOwner->tOwned:NULL);
    if(readStatus!=XUI_OK)return (xui_rect_t){0};
	xui_toast_model_t* pToast=pOwner ? &pOwner->tModel:NULL;
	xui_rect_t tRect;

	if ( !__xuiToastValid(pToast) || (iSlot < 0) || (iSlot >= pToast->iActiveCount) ) {
		return ((xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f});
	}
	tRect = pToast->arrActive[iSlot].tCloseRect;
	tRect.fX += pToast->arrActive[iSlot].tRect.fX;
	tRect.fY += pToast->arrActive[iSlot].tRect.fY;
	return (tRect);
}

XUI_API int xuiToastGetShowCount(xui_toast pOwner)
{
    int readStatus=xuiInternalManagerReadStatus(pOwner ? &pOwner->tOwned:NULL);
    if(readStatus!=XUI_OK)return 0;
	xui_toast_model_t* pToast=pOwner ? &pOwner->tModel:NULL;
	return (__xuiToastValid(pToast) ? pToast->iShowCount : 0);
}

XUI_API int xuiToastGetCloseCount(xui_toast pOwner)
{
    int readStatus=xuiInternalManagerReadStatus(pOwner ? &pOwner->tOwned:NULL);
    if(readStatus!=XUI_OK)return 0;
	xui_toast_model_t* pToast=pOwner ? &pOwner->tModel:NULL;
	return (__xuiToastValid(pToast) ? pToast->iCloseCount : 0);
}

XUI_API int xuiToastGetExpireCount(xui_toast pOwner)
{
    int readStatus=xuiInternalManagerReadStatus(pOwner ? &pOwner->tOwned:NULL);
    if(readStatus!=XUI_OK)return 0;
	xui_toast_model_t* pToast=pOwner ? &pOwner->tModel:NULL;
	return (__xuiToastValid(pToast) ? pToast->iExpireCount : 0);
}

XUI_API int xuiToastGetDropCount(xui_toast pOwner)
{
    int readStatus=xuiInternalManagerReadStatus(pOwner ? &pOwner->tOwned:NULL);
    if(readStatus!=XUI_OK)return 0;
	xui_toast_model_t* pToast=pOwner ? &pOwner->tModel:NULL;
	return (__xuiToastValid(pToast) ? pToast->iDropCount : 0);
}

XUI_API int xuiToastGetChangeCount(xui_toast pOwner)
{
    int readStatus=xuiInternalManagerReadStatus(pOwner ? &pOwner->tOwned:NULL);
    if(readStatus!=XUI_OK)return 0;
	xui_toast_model_t* pToast=pOwner ? &pOwner->tModel:NULL;
	return (__xuiToastValid(pToast) ? pToast->iChangeCount : 0);
}

#endif
