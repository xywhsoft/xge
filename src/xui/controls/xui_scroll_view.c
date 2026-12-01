#include "xui_config.h"
#if XUI_ENABLE_SCROLL_VIEW
#include "xui_internal.h"
#include "xui_native_accessibility_internal.h"

#include <math.h>
#include <string.h>

#define XUI_SCROLL_VIEW_DEFAULT_VIEWPORT_WIDTH 240.0f
#define XUI_SCROLL_VIEW_DEFAULT_VIEWPORT_HEIGHT 160.0f

typedef struct xui_scroll_view_data_t {
	xui_widget pFrame;
	xui_widget pContent;
	xui_scroll_view_change_proc onChange;
	void* pChangeUser;
	int iChangeCount;
	uint32_t iFrameStyleHash;
	int bFrameStyleValid;
#if defined(_WIN32)
	xui_scroll_model_t tAccessibleModel;
	xui_scroll_model_t tAccessibleBefore;
#endif
} xui_scroll_view_data_t;

static void __xuiScrollViewRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
	static const char* arrNames[] = {
		"scrollview.background.color", "scrollview.corner.color", "scrollview.grip.color"
	};
	xui_style_property_info_t tInfo;
	size_t i;
	for ( i = 0; i < sizeof(arrNames) / sizeof(arrNames[0]); ++i ) {
		if ( xuiStyleFindProperty(pContext, arrNames[i]) != 0 ) continue;
		memset(&tInfo, 0, sizeof(tInfo));
		tInfo.iSize = sizeof(tInfo);
		tInfo.sName = arrNames[i];
		tInfo.pWidgetType = pType;
		tInfo.iValueType = XUI_STYLE_VALUE_COLOR;
		tInfo.iDirtyFlags = XUI_STYLE_DIRTY_DEFAULT;
		tInfo.iFlags = XUI_STYLE_PROPERTY_INHERITED;
		(void)xuiStyleRegisterProperty(pContext, &tInfo, NULL);
	}
}


static int __xuiScrollViewDescValid(const xui_scroll_view_desc_t* pDesc)
{
	if ( pDesc == NULL ) {
		return 1;
	}
	if ( pDesc->iSize != 0 && pDesc->iSize < sizeof(*pDesc) ) return 0;
	return (pDesc->iPolicyX == XUI_SCROLLBAR_POLICY_AUTO || pDesc->iPolicyX == XUI_SCROLLBAR_POLICY_ALWAYS || pDesc->iPolicyX == XUI_SCROLLBAR_POLICY_HIDDEN) &&
	       (pDesc->iPolicyY == XUI_SCROLLBAR_POLICY_AUTO || pDesc->iPolicyY == XUI_SCROLLBAR_POLICY_ALWAYS || pDesc->iPolicyY == XUI_SCROLLBAR_POLICY_HIDDEN) &&
	       (pDesc->iScrollbarMode == XUI_SCROLLBAR_MODE_FULL || pDesc->iScrollbarMode == XUI_SCROLLBAR_MODE_COMPACT) &&
	       (pDesc->iWheelAxis == XUI_WHEEL_AXIS_VERTICAL || pDesc->iWheelAxis == XUI_WHEEL_AXIS_HORIZONTAL || pDesc->iWheelAxis == XUI_WHEEL_AXIS_BOTH) &&
	       (pDesc->iCornerMode == XUI_SCROLL_FRAME_CORNER_NONE || pDesc->iCornerMode == XUI_SCROLL_FRAME_CORNER_AUTO || pDesc->iCornerMode == XUI_SCROLL_FRAME_CORNER_GRIP) &&
	       isfinite(pDesc->fContentWidth) && pDesc->fContentWidth >= 0.0f && pDesc->fContentWidth <= XUI_LAYOUT_UNBOUNDED &&
	       isfinite(pDesc->fContentHeight) && pDesc->fContentHeight >= 0.0f && pDesc->fContentHeight <= XUI_LAYOUT_UNBOUNDED &&
	       isfinite(pDesc->fOffsetX) && pDesc->fOffsetX >= -XUI_LAYOUT_UNBOUNDED && pDesc->fOffsetX <= XUI_LAYOUT_UNBOUNDED &&
	       isfinite(pDesc->fOffsetY) && pDesc->fOffsetY >= -XUI_LAYOUT_UNBOUNDED && pDesc->fOffsetY <= XUI_LAYOUT_UNBOUNDED &&
	       isfinite(pDesc->fScrollbarSize) && pDesc->fScrollbarSize >= 0.0f && pDesc->fScrollbarSize <= XUI_LAYOUT_UNBOUNDED &&
	       isfinite(pDesc->fMinThumbSize) && pDesc->fMinThumbSize >= 0.0f && pDesc->fMinThumbSize <= XUI_LAYOUT_UNBOUNDED &&
	       isfinite(pDesc->fButtonSize) && pDesc->fButtonSize >= 0.0f && pDesc->fButtonSize <= XUI_LAYOUT_UNBOUNDED &&
	       isfinite(pDesc->fWheelStep) && pDesc->fWheelStep >= 0.0f && pDesc->fWheelStep <= XUI_LAYOUT_UNBOUNDED &&
	       isfinite(pDesc->fViewportWidth) && pDesc->fViewportWidth >= 0.0f && pDesc->fViewportWidth <= XUI_LAYOUT_UNBOUNDED &&
	       isfinite(pDesc->fViewportHeight) && pDesc->fViewportHeight >= 0.0f && pDesc->fViewportHeight <= XUI_LAYOUT_UNBOUNDED;
}

static xui_scroll_view_data_t* __xuiScrollViewGetData(xui_widget pWidget)
{
	xui_context pContext;
	xui_widget_type pType;

	if ( !xuiInternalWidgetIsValid(pWidget) ) {
		return NULL;
	}
	pContext = xuiWidgetGetContext(pWidget);
	if ( !xuiInternalContextIsValid(pContext) ) return NULL;
	pType = xuiWidgetFindType(pContext, "scrollview");
	if ( (pType == NULL) || !xuiWidgetIsType(pWidget, pType) ) {
		return NULL;
	}
	return (xui_scroll_view_data_t*)xuiWidgetGetTypeData(pWidget);
}

static int __xuiScrollViewPreparePaint(xui_widget pWidget)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	uint32_t iHash = xuiWidgetGetStyleHash(pWidget);
	int iRet;
	if ( pData == NULL || pData->pFrame == NULL ) return XUI_OK;
	if ( pData->bFrameStyleValid && pData->iFrameStyleHash == iHash ) return XUI_OK;
	/* Resolve inherited owner colors before the framework prepares the frame. */
	iRet = xuiWidgetResolveStyle(pData->pFrame);
	if ( iRet != XUI_OK ) return iRet;
	pData->iFrameStyleHash = iHash;
	pData->bFrameStyleValid = 1;
	return XUI_OK;
}

static void __xuiScrollViewMakeFrameDesc(const xui_scroll_view_desc_t* pDesc, xui_scroll_frame_desc_t* pFrameDesc)
{
	memset(pFrameDesc, 0, sizeof(*pFrameDesc));
	pFrameDesc->iSize = sizeof(*pFrameDesc);
	pFrameDesc->iScrollbarMode = XUI_SCROLLBAR_MODE_COMPACT;
	pFrameDesc->iCornerMode = XUI_SCROLL_FRAME_CORNER_AUTO;
	pFrameDesc->fViewportWidth = XUI_SCROLL_VIEW_DEFAULT_VIEWPORT_WIDTH;
	pFrameDesc->fViewportHeight = XUI_SCROLL_VIEW_DEFAULT_VIEWPORT_HEIGHT;
	if ( pDesc == NULL ) {
		return;
	}
	pFrameDesc->fContentWidth = pDesc->fContentWidth;
	pFrameDesc->fContentHeight = pDesc->fContentHeight;
	pFrameDesc->fOffsetX = pDesc->fOffsetX;
	pFrameDesc->fOffsetY = pDesc->fOffsetY;
	pFrameDesc->iPolicyX = pDesc->iPolicyX;
	pFrameDesc->iPolicyY = pDesc->iPolicyY;
	pFrameDesc->iWheelAxis = pDesc->iWheelAxis;
	pFrameDesc->iScrollbarMode = pDesc->iScrollbarMode;
	pFrameDesc->iCornerMode = pDesc->iCornerMode;
	pFrameDesc->bContentDragEnabled = pDesc->bContentDragEnabled;
	pFrameDesc->fScrollbarSize = pDesc->fScrollbarSize;
	pFrameDesc->fMinThumbSize = pDesc->fMinThumbSize;
	pFrameDesc->fButtonSize = pDesc->fButtonSize;
	pFrameDesc->fWheelStep = pDesc->fWheelStep;
	pFrameDesc->iBackgroundColor = pDesc->iBackgroundColor;
	pFrameDesc->iTrackColor = pDesc->iTrackColor;
	pFrameDesc->iThumbColor = pDesc->iThumbColor;
	pFrameDesc->iHoverColor = pDesc->iHoverColor;
	pFrameDesc->iActiveColor = pDesc->iActiveColor;
	pFrameDesc->iFocusColor = pDesc->iFocusColor;
	pFrameDesc->iDisabledColor = pDesc->iDisabledColor;
	pFrameDesc->iButtonColor = pDesc->iButtonColor;
	pFrameDesc->iButtonIconColor = pDesc->iButtonIconColor;
	pFrameDesc->iCornerColor = pDesc->iCornerColor;
	pFrameDesc->iGripColor = pDesc->iGripColor;
	pFrameDesc->fViewportWidth = pDesc->fViewportWidth > 0.0f ? pDesc->fViewportWidth : XUI_SCROLL_VIEW_DEFAULT_VIEWPORT_WIDTH;
	pFrameDesc->fViewportHeight = pDesc->fViewportHeight > 0.0f ? pDesc->fViewportHeight : XUI_SCROLL_VIEW_DEFAULT_VIEWPORT_HEIGHT;
}

static float __xuiScrollViewMaxFloat(float fA, float fB)
{
	return (fA > fB) ? fA : fB;
}

static xui_rect_t __xuiScrollViewContentRect(const xui_scroll_model_t* pModel, xui_rect_t tViewport)
{
	/* Scrolling translates an already laid out pixel span; it must not resize it. */
	xui_rect_t tContent = xuiInternalRectFromFloatNearest(0.0f, 0.0f,
		__xuiScrollViewMaxFloat(pModel->fContentWidth, tViewport.fW),
		__xuiScrollViewMaxFloat(pModel->fContentHeight, tViewport.fH));
	tContent.fX = tViewport.fX + xuiInternalSnapPixel(-pModel->fScrollX);
	tContent.fY = tViewport.fY + xuiInternalSnapPixel(-pModel->fScrollY);
	return tContent;
}

static int __xuiScrollViewAlive(xui_widget pWidget, const xui_scroll_view_data_t* pData, xui_context pContext)
{
	return !xuiInternalContextDestroyPending(pContext) && __xuiScrollViewGetData(pWidget) == pData;
}

#if defined(_WIN32)
static void __xuiScrollViewObserveModel(xui_widget pWidget, xui_scroll_view_data_t* pData,
	const xui_scroll_model_t* pModel)
{
	const xui_scroll_model_t* pOld = &pData->tAccessibleModel;
	if ( pOld->iSize ) {
		if ( pOld->fScrollX == pModel->fScrollX && pOld->fScrollY == pModel->fScrollY &&
		     pOld->fContentWidth == pModel->fContentWidth && pOld->fContentHeight == pModel->fContentHeight &&
		     pOld->tViewportRect.fW == pModel->tViewportRect.fW && pOld->tViewportRect.fH == pModel->tViewportRect.fH )
			return;
		if ( xuiInternalAccessibilityQueueScrollChange(pWidget) ) pData->tAccessibleBefore = *pOld;
	}
	pData->tAccessibleModel = *pModel;
}
#endif

static int __xuiScrollViewSyncContent(xui_widget pWidget, xui_scroll_view_data_t* pData)
{
	xui_widget pViewport = xuiWidgetGetParent(pData->pContent);
	xui_scroll_model_t tModel;
	xui_rect_t tContent;
	xui_rect_t tOld;
	int iRet;
	if ( pViewport == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = xuiScrollFrameGetScrollSnapshot(pData->pFrame, &tModel);
	if ( iRet != XUI_OK ) return iRet;
	tContent = __xuiScrollViewContentRect(&tModel, xuiWidgetGetContentRect(pViewport));
	tOld = xuiWidgetGetRect(pData->pContent);
	if ( !pData->pContent->bArrangeValid ||
	     ((pData->pContent->iDirtyFlags | pData->pContent->iSubtreeDirtyFlags) & XUI_WIDGET_DIRTY_LAYOUT) != 0 ||
	     tOld.fX != tContent.fX || tOld.fY != tContent.fY || tOld.fW != tContent.fW || tOld.fH != tContent.fH ) {
#if defined(_WIN32)
		xui_context pContext = xuiWidgetGetContext(pWidget);
#endif
		bool bTranslated;
		iRet = xuiInternalLayoutTranslateClippedChild(pViewport, pData->pContent, tContent, &bTranslated);
		if ( iRet == XUI_OK && !bTranslated ) iRet = xuiWidgetArrangeChild(pViewport, pData->pContent, tContent);
#if defined(_WIN32)
		/* Arrange may synchronously change the model through a child callback. */
		if ( iRet != XUI_OK || !__xuiScrollViewAlive(pWidget, pData, pContext) ) return iRet;
		iRet = xuiScrollFrameGetScrollSnapshot(pData->pFrame, &tModel);
#endif
	}
#if defined(_WIN32)
	if ( iRet == XUI_OK ) __xuiScrollViewObserveModel(pWidget, pData, &tModel);
#else
	(void)pWidget;
#endif
	return iRet;
}

static int __xuiScrollViewLayoutContent(xui_widget pViewport, xui_rect_t tContentRect, void* pUser)
{
	xui_scroll_view_data_t* pData = (xui_scroll_view_data_t*)pUser;
	xui_scroll_model_t tModel;
	int iRet;
	if ( pViewport == NULL || pData == NULL || pData->pContent == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = xuiScrollFrameGetScrollSnapshot(pData->pFrame, &tModel);
	if ( iRet != XUI_OK ) return iRet;
	return xuiLayoutArrangeChild(pViewport, pData->pContent, __xuiScrollViewContentRect(&tModel, tContentRect));
}

static void __xuiScrollViewNotifyOffset(xui_widget pWidget, xui_scroll_view_data_t* pData,
	float fOffsetX, float fOffsetY)
{
	pData->iChangeCount++;
	if ( pData->onChange != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onChange, xui_scroll_view_change_proc, pData->pChangeUser, pWidget, fOffsetX, fOffsetY);
	}
}

static void __xuiScrollViewFrameChanged(xui_widget pFrame, float fOffsetX, float fOffsetY, void* pUser)
{
	xui_widget pWidget = (xui_widget)pUser;
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	xui_context pContext;
	int iRet;
	if ( pData == NULL || pFrame != pData->pFrame ) return;
	pContext = xuiWidgetGetContext(pWidget);
	iRet = __xuiScrollViewSyncContent(pWidget, pData);
	if ( !__xuiScrollViewAlive(pWidget, pData, pContext) ) return;
	if ( iRet != XUI_OK ) {
		xuiInternalReportError(pContext, pWidget, iRet, XUI_ERROR_STAGE_LAYOUT, 1,
			"scrollview.content", "ScrollView failed to arrange its scrolled content.");
		return;
	}
	/* A descendant layout callback can synchronously scroll this view again. */
	if ( xuiScrollFrameGetOffset(pFrame, &fOffsetX, &fOffsetY) != XUI_OK ) return;
	__xuiScrollViewNotifyOffset(pWidget, pData, fOffsetX, fOffsetY);
}

static int __xuiScrollViewLayoutComplete(xui_widget pWidget, xui_rect_t tContentRect, void* pUser)
{
	xui_scroll_view_data_t* pData;

	(void)tContentRect;
	pData = (xui_scroll_view_data_t*)pUser;
	if ( (pWidget == NULL) || (pData == NULL) || (pData->pFrame == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return __xuiScrollViewSyncContent(pWidget, pData);
}

static int __xuiScrollViewContentMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	xui_scroll_view_data_t* pData = (xui_scroll_view_data_t*)pUser;
	int iRet;
	(void)pWidget;
	if ( pData == NULL || pData->pFrame == NULL || pSize == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = xuiScrollFrameGetViewportHint(pData->pFrame, &pSize->fX, &pSize->fY);
	if ( iRet != XUI_OK ) return iRet;
	if ( (tConstraint.fX >= 0.0f) &&
	     (tConstraint.fX < XUI_LAYOUT_UNBOUNDED) &&
	     (pSize->fX > tConstraint.fX) ) pSize->fX = tConstraint.fX;
	if ( (tConstraint.fY >= 0.0f) &&
	     (tConstraint.fY < XUI_LAYOUT_UNBOUNDED) &&
	     (pSize->fY > tConstraint.fY) ) pSize->fY = tConstraint.fY;
	return XUI_OK;
}

static int __xuiScrollViewChildRect(xui_widget pContent, xui_widget pChild, int bClip, xui_rect_t* pRect)
{
	xui_widget pScan;
	xui_rect_t tRect = xuiWidgetGetRect(pChild);
	tRect.fX = 0.0f;
	tRect.fY = 0.0f;
	for ( pScan = pChild; pScan != NULL && pScan != pContent; pScan = xuiWidgetGetParent(pScan) ) {
		xui_rect_t tLocal = xuiWidgetGetRect(pScan);
		if ( bClip && pScan != pChild &&
		     (pScan->tLayout.iOverflow == XUI_OVERFLOW_HIDDEN || pScan->tLayout.iOverflow == XUI_OVERFLOW_CLIP) ) {
			tRect = xuiInternalRectIntersect(tRect, (xui_rect_t){0, 0, tLocal.fW, tLocal.fH});
		}
		tRect.fX += tLocal.fX;
		tRect.fY += tLocal.fY;
	}
	if ( pScan == NULL ) return 0;
	*pRect = tRect;
	return 1;
}

static int __xuiScrollViewFocus(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_scroll_view_data_t* pData = (xui_scroll_view_data_t*)pUser;
	xui_widget pChild = pEvent->pTarget;
	xui_context pContext = xuiWidgetGetContext(pWidget);
	xui_rect_t tRect;
	/* The press already hit visible content. Moving it before pointer-down would change its meaning. */
	if ( pEvent->iFlags & XUI_INTERNAL_EVENT_FOCUS_POINTER ) return XUI_OK;
	if ( pEvent->iPhase != XUI_EVENT_PHASE_BUBBLE || !xuiInternalWidgetIsValid(pChild) ||
	     xuiGetFocusWidget(pContext) != pChild ||
	     !__xuiScrollViewChildRect(pData->pContent, pChild, 1, &tRect) )
		return XUI_OK;
	/* Target focus handlers can invalidate geometry before the event reaches this view. */
	xui_widget pRoot = pContext->pRoot;
	xui_widget pOverlay = pContext->pOverlayRoot;
	if ( (pRoot && ((pRoot->iDirtyFlags | pRoot->iSubtreeDirtyFlags) & XUI_WIDGET_DIRTY_LAYOUT)) ||
	     (pOverlay && ((pOverlay->iDirtyFlags | pOverlay->iSubtreeDirtyFlags) & XUI_WIDGET_DIRTY_LAYOUT)) ) {
		int iRet = xuiLayout(pContext);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiScrollViewAlive(pWidget, pData, pContext) || xuiGetFocusWidget(pContext) != pChild ||
		     !xuiInternalWidgetIsValid(pChild) || !__xuiScrollViewChildRect(pData->pContent, pChild, 1, &tRect) )
			return XUI_OK;
	}
	/* Use only the portion exposed by intervening clips after nested views scroll. */
	if ( tRect.fW <= 0 || tRect.fH <= 0 ) return XUI_OK;
	return xuiScrollViewEnsureRectVisible(pWidget, tRect);
}

static void __xuiScrollViewDefaultLayout(xui_layout_t* pLayout)
{
	memset(pLayout, 0, sizeof(*pLayout));
	pLayout->iLayoutType = XUI_LAYOUT_OVERLAY;
	pLayout->iWidthMode = XUI_SIZE_CONTENT;
	pLayout->iHeightMode = XUI_SIZE_CONTENT;
	pLayout->iFlowMode = XUI_FLOW_BLOCK;
	pLayout->iDock = XUI_DOCK_FILL;
	pLayout->iOverflow = XUI_OVERFLOW_CLIP;
	pLayout->iMeasureContainment = XUI_MEASURE_CONTAIN_BOTH;
	pLayout->iAlignX = XUI_ALIGN_START;
	pLayout->iAlignY = XUI_ALIGN_START;
	pLayout->iTableRowSpan = 1;
	pLayout->iTableColumnSpan = 1;
	pLayout->iGridColumnCount = 1;
	pLayout->fMaxWidth = XUI_LAYOUT_UNBOUNDED;
	pLayout->fMaxHeight = XUI_LAYOUT_UNBOUNDED;
	pLayout->fShrink = 1.0f;
}

static void __xuiScrollViewDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static int __xuiScrollViewInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_scroll_view_data_t* pData;
	const xui_scroll_view_desc_t* pDesc;
	xui_scroll_frame_desc_t tFrameDesc;
	xui_widget pViewport;
	int iRet;

	(void)pUser;
	pData = (xui_scroll_view_data_t*)pTypeData;
	pDesc = (const xui_scroll_view_desc_t*)pCreateData;
	if ( (pWidget == NULL) || (pData == NULL) || !__xuiScrollViewDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	memset(pData, 0, sizeof(*pData));
	__xuiScrollViewMakeFrameDesc(pDesc, &tFrameDesc);
	iRet = xuiWidgetSetOverflow(pWidget, XUI_OVERFLOW_CLIP);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pWidget, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pWidget, 0);
	if ( iRet == XUI_OK ) iRet = xuiInternalScrollFrameCreatePart(pWidget,&pData->pFrame,&tFrameDesc);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalWidgetInsertPart(pWidget,pWidget,pData->pFrame,NULL);
	if ( iRet != XUI_OK ) {
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pFrame);
		pData->pFrame = NULL;
		return iRet;
	}
	iRet = xuiWidgetSetFlowMode(pData->pFrame, XUI_FLOW_BLOCK);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetSizeMode(pData->pFrame, XUI_SIZE_FILL, XUI_SIZE_FILL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetAlign(pData->pFrame, XUI_ALIGN_STRETCH, XUI_ALIGN_STRETCH);
	if ( iRet == XUI_OK ) iRet = xuiScrollFrameSetChange(pData->pFrame, __xuiScrollViewFrameChanged, pWidget);
	if ( iRet != XUI_OK ) {
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pFrame);
		pData->pFrame = NULL;
		return iRet;
	}
	pViewport = xuiScrollFrameGetViewportWidget(pData->pFrame);
	if ( pViewport == NULL ) {
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pFrame);
		pData->pFrame = NULL;
		return XUI_ERROR_NOT_INITIALIZED;
	}
	iRet = xuiInternalWidgetCreatePart(pWidget,NULL,&pData->pContent,NULL);
	if ( iRet != XUI_OK ) {
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pFrame);
		pData->pFrame = NULL;
		return iRet;
	}
	iRet = xuiInternalWidgetInsertPart(pWidget,pViewport,pData->pContent,NULL);
	if ( iRet != XUI_OK ) {
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pContent);
		pData->pContent = NULL;
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pFrame);
		pData->pFrame = NULL;
		return iRet;
	}
	iRet = xuiWidgetSetLayoutChildrenCallback(pViewport, __xuiScrollViewLayoutContent, pData);
	if ( iRet != XUI_OK ) {
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pContent);
		pData->pContent = NULL;
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pFrame);
		pData->pFrame = NULL;
		return iRet;
	}
	iRet = xuiWidgetSetLayoutType(pData->pContent, XUI_LAYOUT_MANUAL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFlowMode(pData->pContent, XUI_FLOW_ABSOLUTE);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetOverflow(pData->pContent, XUI_OVERFLOW_VISIBLE);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pData->pContent, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pData->pContent, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_FOCUS, __xuiScrollViewFocus, pData);
	if ( iRet != XUI_OK ) {
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pFrame);
		pData->pFrame = NULL;
		pData->pContent = NULL;
	}
#if defined(_WIN32)
	if ( iRet == XUI_OK ) (void)xuiScrollFrameGetScrollSnapshot(pData->pFrame, &pData->tAccessibleModel);
#endif
	return iRet;
}

static void __xuiScrollViewDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_scroll_view_data_t* pData;

	(void)pWidget;
	(void)pUser;
	pData = (xui_scroll_view_data_t*)pTypeData;
	if ( pData != NULL ) {
		memset(pData, 0, sizeof(*pData));
	}
}

static int __xuiScrollViewAccessibleNode(xui_widget pWidget, xui_accessible_node_t* pNode)
{
	if ( pWidget != pWidget->pContext->pRoot ) pNode->iRole = XUI_ACCESSIBLE_ROLE_GROUP;
	return XUI_OK;
}

static void __xuiScrollViewAccessibleFitAxis(int* pStart, int* pSize, int iViewport, float fOffset)
{
	if ( *pSize <= iViewport ) return;
	/* Keep a viewport-sized slice of an oversized item to avoid alternating between its edges. */
	int iOffset = -xuiInternalSnapPixel(-fOffset);
	int64_t iLast = (int64_t)*pStart + *pSize - iViewport;
	if ( iOffset > *pStart ) *pStart = iOffset < iLast ? iOffset : (int)iLast;
	*pSize = iViewport;
}

static int __xuiScrollViewAccessibleScrollTo(xui_widget pWidget, xui_widget pChild, float fX, float fY)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	xui_scroll_model_t tOld;
	float fNewX, fNewY;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_context pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	int iRet = xuiScrollViewGetScrollSnapshot(pWidget, &tOld);
	if ( iRet == XUI_OK && pChild ) {
		xui_rect_t tRect;
		/* An outer view only needs to reveal the pixels visible inside an inner view. */
		if ( !__xuiScrollViewChildRect(pData->pContent, pChild, 1, &tRect) ) iRet = XUI_ERROR_INVALID_ARGUMENT;
		else if ( tRect.fW <= 0 || tRect.fH <= 0 || tOld.tViewportRect.fW <= 0 || tOld.tViewportRect.fH <= 0 )
			iRet = XUI_ERROR_INVALID_STATE;
		else {
			__xuiScrollViewAccessibleFitAxis(&tRect.fX, &tRect.fW, tOld.tViewportRect.fW, tOld.fScrollX);
			__xuiScrollViewAccessibleFitAxis(&tRect.fY, &tRect.fH, tOld.tViewportRect.fH, tOld.fScrollY);
			iRet = xuiScrollViewEnsureRectVisible(pWidget, tRect);
		}
	} else if ( iRet == XUI_OK ) {
		iRet = xuiScrollViewSetOffset(pWidget, fX, fY);
	}
	/* Programmatic setters are silent; assistive scrolling is user input. */
	if ( iRet == XUI_OK && __xuiScrollViewAlive(pWidget, pData, pContext) &&
	     xuiScrollViewGetOffset(pWidget, &fNewX, &fNewY) == XUI_OK && (tOld.fScrollX != fNewX || tOld.fScrollY != fNewY) ) {
		__xuiScrollViewNotifyOffset(pWidget, pData, fNewX, fNewY);
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

static int __xuiScrollViewAccessibleSetOffset(xui_widget pWidget, float fX, float fY)
{ return __xuiScrollViewAccessibleScrollTo(pWidget, NULL, fX, fY); }

static int __xuiScrollViewAccessibleReveal(xui_widget pWidget, xui_widget pChild)
{ return __xuiScrollViewAccessibleScrollTo(pWidget, pChild, 0, 0); }

#if defined(_WIN32)
static const xui_scroll_model_t* __xuiScrollViewAccessiblePrevious(xui_widget pWidget)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	return pData && pData->tAccessibleBefore.iSize ? &pData->tAccessibleBefore : NULL;
}
#endif

static const xui_internal_accessible_scroll_t g_xuiScrollViewAccessibleScroll = {
	.snapshot = xuiScrollViewGetScrollSnapshot,
	.lineStep = xuiScrollViewGetWheelStep,
	.setOffset = __xuiScrollViewAccessibleSetOffset,
	.content = xuiScrollViewGetContentWidget,
	.reveal = __xuiScrollViewAccessibleReveal,
#if defined(_WIN32)
	.previous = __xuiScrollViewAccessiblePrevious
#endif
};

static const xui_internal_accessibility_adapter_t g_xuiScrollViewAccessible = {
	.getNode = __xuiScrollViewAccessibleNode,
	.pScroll = &g_xuiScrollViewAccessibleScroll
};

XUI_API xui_widget_type xuiScrollViewGetType(xui_context pContext)
{
	xui_widget_type_desc_t tDesc;
	xui_widget_type pType;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return NULL;
	}
	pType = xuiWidgetFindType(pContext, "scrollview");
	if ( pType != NULL ) {
		pType->onPreparePaint = __xuiScrollViewPreparePaint;
		__xuiScrollViewRegisterStyleProperties(pContext, pType);
		return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "scrollview";
	tDesc.pParent = xuiWidgetGetBaseType();
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY;
	tDesc.iTypeDataSize = sizeof(xui_scroll_view_data_t);
	tDesc.onInit = __xuiScrollViewInit;
	tDesc.onDestroy = __xuiScrollViewDestroy;
	tDesc.onContentMeasure = __xuiScrollViewContentMeasure;
	tDesc.onLayoutComplete = __xuiScrollViewLayoutComplete;
	__xuiScrollViewDefaultLayout(&tDesc.tLayout);
	__xuiScrollViewDefaultCachePolicy(&tDesc.tCachePolicy);
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) {
		return NULL;
	}
	__xuiScrollViewRegisterStyleProperties(pContext, pType);
	pType->onPreparePaint = __xuiScrollViewPreparePaint;
	pType->pAccessibleAdapter = &g_xuiScrollViewAccessible;
	return pType;
}

static int __xuiScrollViewCreateWithOwner(xui_context pContext, xui_widget* ppWidget, const xui_scroll_view_desc_t* pDesc,xui_widget pNativeOwner)
{
	xui_widget_type pType;

	if ( ppWidget == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppWidget = NULL;
	if ( !xuiInternalContextIsValid(pContext) ||
	     !__xuiScrollViewDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	pType = xuiScrollViewGetType(pContext);
	if ( pType == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	return (pNativeOwner ? xuiInternalWidgetCreatePart(pNativeOwner,pType,ppWidget,pDesc) : xuiWidgetCreateTyped(pContext,pType,ppWidget,pDesc));
}

XUI_API int xuiScrollViewCreate(xui_context pContext, xui_widget* ppWidget, const xui_scroll_view_desc_t* pDesc)
{return __xuiScrollViewCreateWithOwner(pContext,ppWidget,pDesc,NULL);}
int xuiInternalScrollViewCreatePart(xui_widget pOwner,xui_widget* ppWidget,const xui_scroll_view_desc_t* pDesc)
{
    if(ppWidget)*ppWidget=NULL;
    if(!xuiInternalWidgetIsValid(pOwner) || !ppWidget)return XUI_ERROR_INVALID_ARGUMENT;
    xui_context context=xuiWidgetGetContext(pOwner);
    xuiInternalOperationEnter(context);
    int status=__xuiScrollViewCreateWithOwner(context,ppWidget,pDesc,pOwner);
    xuiInternalOperationLeave(context);
    return status;
}


XUI_API int xuiScrollViewSetChangeOwned(xui_widget pWidget, xui_scroll_view_change_proc onChange, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pWidget, &pData->onChange, onChange != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onChange = onChange;
	pData->pChangeUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiScrollViewSetChange(xui_widget pWidget, xui_scroll_view_change_proc onChange, void* pUser)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onChange) )
		return xuiScrollViewSetChangeOwned(pWidget, onChange, pUser, NULL);
	pData->onChange = onChange;
	pData->pChangeUser = pUser;
	return XUI_OK;
}

XUI_API xui_widget xuiScrollViewGetFrameWidget(xui_widget pWidget)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	return (pData != NULL) ? pData->pFrame : NULL;
}

XUI_API xui_widget xuiScrollViewGetContentWidget(xui_widget pWidget)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	return (pData != NULL) ? pData->pContent : NULL;
}

XUI_API xui_widget xuiScrollViewGetViewportWidget(xui_widget pWidget)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	return (pData != NULL) ? xuiScrollFrameGetViewportWidget(pData->pFrame) : NULL;
}

XUI_API xui_scroll_model_t* xuiScrollViewGetModel(xui_widget pWidget)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	return (pData != NULL) ? xuiScrollFrameGetModel(pData->pFrame) : NULL;
}

XUI_API int xuiScrollViewGetScrollSnapshot(xui_widget pWidget, xui_scroll_model_t* pSnapshot)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollFrameGetScrollSnapshot(pData->pFrame, pSnapshot);
}

XUI_API int xuiScrollViewSetContentSize(xui_widget pWidget, float fWidth, float fHeight)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	xui_scroll_model_t tOld;
	xui_context pContext;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = xuiScrollFrameGetScrollSnapshot(pData->pFrame, &tOld);
	if ( iRet != XUI_OK ) return iRet;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iRet = xuiScrollFrameSetContentSize(pData->pFrame, fWidth, fHeight);
	if ( iRet == XUI_OK && __xuiScrollViewAlive(pWidget, pData, pContext) ) {
		iRet = __xuiScrollViewSyncContent(pWidget, pData);
		if ( iRet != XUI_OK && __xuiScrollViewAlive(pWidget, pData, pContext) ) {
			(void)xuiScrollFrameSetContentSize(pData->pFrame, tOld.fContentWidth, tOld.fContentHeight);
			(void)xuiScrollFrameSetOffset(pData->pFrame, tOld.fScrollX, tOld.fScrollY);
			(void)__xuiScrollViewSyncContent(pWidget, pData);
		}
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiScrollViewGetContentSize(xui_widget pWidget, float* pWidth, float* pHeight)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollFrameGetContentSize(pData->pFrame, pWidth, pHeight);
}

XUI_API int xuiScrollViewSetViewportHint(xui_widget pWidget, float fWidth, float fHeight)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	float fOldWidth;
	float fOldHeight;
	int iRet;
	if ( pData == NULL || fWidth <= 0.0f || fHeight <= 0.0f ||
	     fWidth > XUI_LAYOUT_UNBOUNDED || fHeight > XUI_LAYOUT_UNBOUNDED ||
	     fWidth != fWidth || fHeight != fHeight ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = xuiScrollFrameGetViewportHint(pData->pFrame, &fOldWidth, &fOldHeight);
	if ( iRet != XUI_OK ) return iRet;
	if ( fOldWidth == fWidth && fOldHeight == fHeight ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	return xuiScrollFrameSetViewportHint(pData->pFrame, fWidth, fHeight);
}

XUI_API int xuiScrollViewGetViewportHint(xui_widget pWidget, float* pWidth, float* pHeight)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollFrameGetViewportHint(pData->pFrame, pWidth, pHeight);
}

static int __xuiScrollViewFinishOffset(xui_widget pWidget, xui_scroll_view_data_t* pData,
	xui_context pContext, float fOldX, float fOldY, int iRet)
{
	if ( iRet == XUI_OK && __xuiScrollViewAlive(pWidget, pData, pContext) ) {
		iRet = __xuiScrollViewSyncContent(pWidget, pData);
		if ( iRet != XUI_OK && __xuiScrollViewAlive(pWidget, pData, pContext) ) {
			(void)xuiScrollFrameSetOffset(pData->pFrame, fOldX, fOldY);
			(void)__xuiScrollViewSyncContent(pWidget, pData);
		}
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiScrollViewSetOffset(xui_widget pWidget, float fOffsetX, float fOffsetY)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	xui_context pContext;
	float fOldX;
	float fOldY;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = xuiScrollFrameGetOffset(pData->pFrame, &fOldX, &fOldY);
	if ( iRet != XUI_OK ) return iRet;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iRet = xuiScrollFrameSetOffset(pData->pFrame, fOffsetX, fOffsetY);
	return __xuiScrollViewFinishOffset(pWidget, pData, pContext, fOldX, fOldY, iRet);
}

XUI_API int xuiScrollViewScrollBy(xui_widget pWidget, float fDeltaX, float fDeltaY)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	xui_context pContext;
	float fOldX;
	float fOldY;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = xuiScrollFrameGetOffset(pData->pFrame, &fOldX, &fOldY);
	if ( iRet != XUI_OK ) return iRet;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iRet = xuiScrollFrameScrollBy(pData->pFrame, fDeltaX, fDeltaY);
	return __xuiScrollViewFinishOffset(pWidget, pData, pContext, fOldX, fOldY, iRet);
}

XUI_API int xuiScrollViewGetOffset(xui_widget pWidget, float* pOffsetX, float* pOffsetY)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollFrameGetOffset(pData->pFrame, pOffsetX, pOffsetY);
}

XUI_API int xuiScrollViewEnsureRectVisible(xui_widget pWidget, xui_rect_t tContentRect)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	xui_context pContext;
	float fOldX;
	float fOldY;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = xuiScrollFrameGetOffset(pData->pFrame, &fOldX, &fOldY);
	if ( iRet != XUI_OK ) return iRet;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iRet = xuiScrollFrameEnsureRectVisible(pData->pFrame, tContentRect);
	return __xuiScrollViewFinishOffset(pWidget, pData, pContext, fOldX, fOldY, iRet);
}

XUI_API int xuiScrollViewEnsureChildVisible(xui_widget pWidget, xui_widget pChild)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	xui_rect_t tContentRect;

	if ( pData == NULL || !xuiInternalWidgetIsValid(pChild) ||
	     !__xuiScrollViewChildRect(pData->pContent, pChild, 0, &tContentRect) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return xuiScrollViewEnsureRectVisible(pWidget, tContentRect);
}

XUI_API int xuiScrollViewSetScrollbarPolicy(xui_widget pWidget, int iPolicyX, int iPolicyY)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollFrameSetScrollbarPolicy(pData->pFrame, iPolicyX, iPolicyY);
}

XUI_API int xuiScrollViewGetScrollbarPolicy(xui_widget pWidget, int* pPolicyX, int* pPolicyY)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollFrameGetScrollbarPolicy(pData->pFrame, pPolicyX, pPolicyY);
}

XUI_API int xuiScrollViewSetScrollbarMode(xui_widget pWidget, int iMode)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollFrameSetScrollbarMode(pData->pFrame, iMode);
}

XUI_API int xuiScrollViewGetScrollbarMode(xui_widget pWidget)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	return (pData != NULL) ? xuiScrollFrameGetScrollbarMode(pData->pFrame) : XUI_SCROLLBAR_MODE_COMPACT;
}

XUI_API int xuiScrollViewSetWheelAxis(xui_widget pWidget, int iAxis)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollFrameSetWheelAxis(pData->pFrame, iAxis);
}

XUI_API int xuiScrollViewGetWheelAxis(xui_widget pWidget)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	return (pData != NULL) ? xuiScrollFrameGetWheelAxis(pData->pFrame) : XUI_WHEEL_AXIS_VERTICAL;
}

XUI_API int xuiScrollViewSetWheelStep(xui_widget pWidget, float fStep)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollFrameSetWheelStep(pData->pFrame, fStep);
}

XUI_API float xuiScrollViewGetWheelStep(xui_widget pWidget)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	return (pData != NULL) ? xuiScrollFrameGetWheelStep(pData->pFrame) : 0.0f;
}

XUI_API int xuiScrollViewSetContentDragEnabled(xui_widget pWidget, int bEnabled)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollFrameSetContentDragEnabled(pData->pFrame, bEnabled);
}

XUI_API int xuiScrollViewIsContentDragEnabled(xui_widget pWidget)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	return (pData != NULL) ? xuiScrollFrameIsContentDragEnabled(pData->pFrame) : 0;
}

XUI_API int xuiScrollViewSetCornerMode(xui_widget pWidget, int iMode)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollFrameSetCornerMode(pData->pFrame, iMode);
}

XUI_API int xuiScrollViewGetCornerMode(xui_widget pWidget)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	return (pData != NULL) ? xuiScrollFrameGetCornerMode(pData->pFrame) : XUI_SCROLL_FRAME_CORNER_AUTO;
}

XUI_API int xuiScrollViewSetMetrics(xui_widget pWidget, float fScrollbarSize, float fMinThumbSize, float fButtonSize)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollFrameSetMetrics(pData->pFrame, fScrollbarSize, fMinThumbSize, fButtonSize);
}

XUI_API int xuiScrollViewGetMetrics(xui_widget pWidget, float* pScrollbarSize, float* pMinThumbSize, float* pButtonSize)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollFrameGetMetrics(pData->pFrame, pScrollbarSize, pMinThumbSize, pButtonSize);
}

XUI_API int xuiScrollViewSetBackgroundColor(xui_widget pWidget, uint32_t iColor)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollFrameSetBackgroundColor(pData->pFrame, iColor);
}

XUI_API uint32_t xuiScrollViewGetBackgroundColor(xui_widget pWidget)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	return (pData != NULL) ? xuiScrollFrameGetBackgroundColor(pData->pFrame) : 0u;
}

XUI_API int xuiScrollViewSetColors(xui_widget pWidget, uint32_t iTrack, uint32_t iThumb, uint32_t iHover, uint32_t iActive, uint32_t iFocus, uint32_t iDisabled)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollFrameSetColors(pData->pFrame, iTrack, iThumb, iHover, iActive, iFocus, iDisabled);
}

XUI_API int xuiScrollViewGetColors(xui_widget pWidget, uint32_t* pTrack, uint32_t* pThumb, uint32_t* pHover, uint32_t* pActive, uint32_t* pFocus, uint32_t* pDisabled)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollFrameGetColors(pData->pFrame, pTrack, pThumb, pHover, pActive, pFocus, pDisabled);
}

XUI_API int xuiScrollViewSetButtonColors(xui_widget pWidget, uint32_t iButton, uint32_t iIcon)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollFrameSetButtonColors(pData->pFrame, iButton, iIcon);
}

XUI_API int xuiScrollViewGetButtonColors(xui_widget pWidget, uint32_t* pButton, uint32_t* pIcon)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollFrameGetButtonColors(pData->pFrame, pButton, pIcon);
}

XUI_API int xuiScrollViewSetCornerColors(xui_widget pWidget, uint32_t iCorner, uint32_t iGrip)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollFrameSetCornerColors(pData->pFrame, iCorner, iGrip);
}

XUI_API int xuiScrollViewGetCornerColors(xui_widget pWidget, uint32_t* pCorner, uint32_t* pGrip)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiScrollFrameGetCornerColors(pData->pFrame, pCorner, pGrip);
}

XUI_API xui_rect_t xuiScrollViewGetViewportRect(xui_widget pWidget)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	return (pData != NULL) ? xuiScrollFrameGetViewportRect(pData->pFrame) : (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
}

XUI_API int xuiScrollViewGetChangeCount(xui_widget pWidget)
{
	xui_scroll_view_data_t* pData = __xuiScrollViewGetData(pWidget);
	return (pData != NULL) ? pData->iChangeCount : 0;
}

#endif
