#include "xui_config.h"
#if XUI_ENABLE_RADIO
#include "xui_internal.h"
#include "xui_native_accessibility_internal.h"
#include "xui_choice_press.h"
#include "xui_choice_indicator.h"

#include <limits.h>
#include <math.h>
#include <string.h>

#define XUI_RADIO_SURFACE_DEPENDENCY_COUNT	2

typedef struct xui_radio_data_t {
	char* sText;
	int iTextCapacity;
	xui_font pFont;
	xui_radio_change_proc onChange;
	void* pChangeUser;
	xui_choice_indicator_t tIndicator;
	int bChecked;
	xui_choice_press_t tPress;
	int iChangeCount;
	int bUseBuiltinAtlas;
	xui_surface pUncheckedSurface;
	xui_surface pCheckedSurface;
	xui_rect_t tUncheckedSrc;
	xui_rect_t tCheckedSrc;
	xui_surface_dependency_t arrSurfaceDependencies[XUI_RADIO_SURFACE_DEPENDENCY_COUNT];
} xui_radio_data_t;

/* The enclosing native input/accessibility operation protects all control
 * storage through the full callback return tail. The typed slot is unchanged. */
static void __xuiRadioInvokeOwnedChange(xui_widget widget,xui_radio_data_t* data,xui_radio_change_proc callback,void* user,int value)
{
    if(!widget->pEventOwners || !widget->pEventOwners->pBindings){callback(widget,value,user);return;}
    xui_callback_snapshot_t snapshot={0};
    if(xuiInternalCallbackSnapshotBeginReported(widget,&data->onChange,&user,&snapshot)!=XUI_OK)return;
    callback(widget,value,user);
    (void)xuiInternalCallbackSnapshotEnd(&snapshot,XUI_OK);
}


typedef struct xui_radio_group_data_t {
	xui_radio_group_change_proc onChange;
	void* pChangeUser;
	int iOrientation;
	int iSelectedIndex;
	int iPendingSelectedIndex;
	float fGap;
	int bSyncing;
	uint32_t iSelectionVersion;
} xui_radio_group_data_t;

static int __xuiRadioSetCheckedInternal(xui_widget pWidget, xui_radio_data_t* pData, int bChecked, int bNotify, int bFromGroup);
static int __xuiRadioGroupSelectRadioInternal(xui_widget pGroup, xui_widget pRadio, int bNotify);
static int __xuiRadioGroupIsOption(xui_widget pWidget);
static int __xuiRadioGroupIndexOf(xui_widget pGroup, xui_widget pRadio);
static xui_widget __xuiRadioGroupRadioAt(xui_widget pGroup, int iIndex);
static int __xuiRadioGroupReconcileIndex(xui_widget pGroup, xui_radio_group_data_t* pData);

static int __xuiRadioFloatValid(float fValue)
{
	return isfinite(fValue) &&
	       fValue >= -XUI_LAYOUT_UNBOUNDED &&
	       fValue <= XUI_LAYOUT_UNBOUNDED;
}

static int __xuiRadioNonNegativeFloatValid(float fValue)
{
	return __xuiRadioFloatValid(fValue) && fValue >= 0.0f;
}

static int __xuiRadioSourceRectValid(xui_rect_t tRect)
{
	return __xuiRadioFloatValid(tRect.fX) &&
	       __xuiRadioFloatValid(tRect.fY) &&
	       __xuiRadioNonNegativeFloatValid(tRect.fW) &&
	       __xuiRadioNonNegativeFloatValid(tRect.fH);
}

static int __xuiRadioRectEqual(xui_rect_t tA, xui_rect_t tB)
{
	return tA.fX == tB.fX && tA.fY == tB.fY &&
	       tA.fW == tB.fW && tA.fH == tB.fH;
}

static int __xuiRadioDescValid(const xui_radio_desc_t* pDesc)
{
	return (pDesc == NULL) ||
		(pDesc->iSize >= sizeof(*pDesc) &&
		 __xuiRadioNonNegativeFloatValid(pDesc->fIndicatorSize) &&
		 __xuiRadioNonNegativeFloatValid(pDesc->fGap));
}

static int __xuiRadioGroupDescValid(const xui_radio_group_desc_t* pDesc)
{
	return (pDesc == NULL) ||
		(pDesc->iSize >= sizeof(*pDesc) &&
		 (pDesc->iOrientation == XUI_RADIO_GROUP_VERTICAL ||
		  pDesc->iOrientation == XUI_RADIO_GROUP_HORIZONTAL) &&
		 pDesc->iSelectedIndex >= -1 && __xuiRadioNonNegativeFloatValid(pDesc->fGap));
}

static int __xuiRadioTextRequired(const char* sText, int* pRequired)
{
	size_t iLength;

	if ( pRequired == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( sText == NULL ) {
		sText = "";
	}
	iLength = strlen(sText);
	if ( iLength >= (size_t)INT_MAX ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*pRequired = (int)iLength + 1;
	return XUI_OK;
}

static int __xuiRadioTextSet(xui_radio_data_t* pData, const char* sText)
{
	int iRequired;
	int iRet;

	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = __xuiRadioTextRequired(sText, &iRequired);
	if ( iRet != XUI_OK ) return iRet;
	if ( sText == NULL ) sText = "";
	iRet = xuiInternalTextBufferReserve(&pData->sText,
		&pData->iTextCapacity, iRequired);
	if ( iRet != XUI_OK ) return iRet;
	memmove(pData->sText, sText, (size_t)iRequired);
	return XUI_OK;
}

static int __xuiRadioInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser);

static XUI_NOINLINE xui_radio_data_t* __xuiRadioGetData(xui_widget pWidget)
{
	return xuiInternalIndicatorData(pWidget, __xuiRadioInit, "radio");
}

static int __xuiRadioDataAlive(xui_widget pWidget, const xui_radio_data_t* pData)
{
	return (pData != NULL) && (__xuiRadioGetData(pWidget) == pData);
}

#if XUI_ENABLE_RADIO_GROUP
static XUI_NOINLINE xui_radio_group_data_t* __xuiRadioGroupGetData(xui_widget pWidget)
{
	return xuiInternalWidgetDataAs(pWidget, "radiogroup");
}

static int __xuiRadioGroupDataAlive(xui_widget pWidget, const xui_radio_group_data_t* pData)
{
	return (pData != NULL) && (__xuiRadioGroupGetData(pWidget) == pData);
}


#endif
static uint32_t __xuiRadioComputeState(xui_widget pWidget, xui_radio_data_t* pData)
{
	return xuiInternalChoiceInputState(pWidget, &pData->tPress) |
		(pData->bChecked ? XUI_RADIO_STATE_CHECKED : 0);
}

static uint32_t __xuiRadioStateId(uint32_t iState)
{
	return xuiInternalChoiceStateId(iState, XUI_RADIO_STATE_CHECKED);
}

static int __xuiRadioSyncState(xui_widget pWidget, xui_radio_data_t* pData)
{
	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return xuiInternalChoiceSetVisualState(pWidget, &pData->tPress,
		__xuiRadioStateId(__xuiRadioComputeState(pWidget, pData)));
}

static int __xuiRadioContentMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	(void)pUser;
	xui_radio_data_t* data = __xuiRadioGetData(pWidget);
	if ( !data || !pSize ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiInternalIndicatorMeasure(pWidget, &data->tIndicator, data->pFont, data->sText, tConstraint, pSize);
}

static int __xuiRadioCacheRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	(void)pUser;
	xui_radio_data_t* data = __xuiRadioGetData(pWidget);
	if ( !data || !pDraw ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_choice_indicator_t* style = &data->tIndicator;
	xui_rect_t box = xuiInternalIndicatorGeometry(pWidget, style)->tIndicator;
	if ( box.fW <= 0 || box.fH <= 0 ) return XUI_OK;
	uint32_t state = __xuiRadioStateId(iStateId);
	bool checked = (state & XUI_RADIO_STATE_CHECKED) != 0;
	xui_surface surface = checked ? data->pCheckedSurface : data->pUncheckedSurface;
	const char* asset = data->bUseBuiltinAtlas ? (checked ? "radio_checked" : "radio_unchecked") : NULL;
	float x = box.fX + box.fW * 0.5f;
	float y = box.fY + box.fH * 0.5f;
	float radius = (box.fW < box.fH ? box.fW : box.fH) * 0.5f;
	int result;
	bool drawn = (surface || asset) && xuiInternalIndicatorSurface(pWidget, pDraw, surface,
		checked ? data->tCheckedSrc : data->tUncheckedSrc, asset, box);
	if ( !drawn && radius > 0.5f ) {
		xui_choice_paint_t paint = xuiInternalIndicatorPaint(pWidget, style, state, checked,
			"radio.dot.color", "radio.dot.disabled_color");
		float r = radius - 0.5f;
		if ( paint.fill & 0xffu ) {
			result = xuiInternalDrawCircleFill(pDraw, x, y, r, paint.fill);
			if ( result != XUI_OK ) return result;
		}
		if ( paint.border & 0xffu ) {
			result = xuiInternalDrawCircleStroke(pDraw, x, y, r, 1.0f, paint.border);
			if ( result != XUI_OK ) return result;
		}
		if ( paint.mark & 0xffu ) {
			float scale = xuiInternalStyleMetricOr(pWidget, "radio.dot.scale", 0.42f);
			if ( scale > 0 ) {
				result = xuiInternalDrawCircleFill(pDraw, x, y, scale < 1 ? r * scale : r, paint.mark);
				if ( result != XUI_OK ) return result;
			}
		}
	}
	if ( state & XUI_WIDGET_STATE_FOCUS ) {
		uint32_t color = xuiInternalIndicatorColor(pWidget, "choice.focus.color", style->iFocusColor);
		float width = xuiInternalStyleMetricOr(pWidget, "choice.focus.width", 2.0f);
		if ( (color & 0xffu) && width > 0 ) {
			if ( width > radius + 2 ) width = radius + 2;
			result = xuiInternalDrawCircleStroke(pDraw, x, y, radius + 2, width, color);
			if ( result != XUI_OK ) return result;
		}
	}
	return xuiInternalIndicatorDrawText(pWidget, pDraw, style, data->pFont, data->sText, state);
}

static void __xuiRadioNotify(xui_widget pWidget, xui_radio_data_t* pData)
{
	xui_radio_change_proc onChange;
	void* pChangeUser;
	int bChecked;

	onChange = pData->onChange;
	pChangeUser = pData->pChangeUser;
	bChecked = pData->bChecked;
	pData->iChangeCount++;
	if ( onChange != NULL ) __xuiRadioInvokeOwnedChange(pWidget,pData,onChange,pChangeUser,bChecked);
}

#if XUI_ENABLE_RADIO_GROUP
static xui_widget __xuiRadioFindGroup(xui_widget pWidget)
{
	xui_widget pParent;

	pParent = xuiWidgetGetParent(pWidget);
	return (__xuiRadioGroupGetData(pParent) != NULL) ? pParent : NULL;
}

int xuiInternalRadioGroupMoveSelection(xui_widget pWidget, int iDirection)
{
	xui_context pContext;
	xui_widget pGroup;
	xui_widget pCandidate;
	xui_widget pChild;
	xui_widget pWrap;
	xui_widget pOldFocus;
	int iCurrent;
	int iIndex;

	if ( !xuiInternalWidgetIsValid(pWidget) || (iDirection != -1 && iDirection != 1) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pContext = xuiWidgetGetContext(pWidget);
	pGroup = __xuiRadioFindGroup(pWidget);
	if ( pGroup == NULL ) return XUI_ERROR_UNSUPPORTED;
	iCurrent = __xuiRadioGroupIndexOf(pGroup, pWidget);
	if ( iCurrent < 0 ) return XUI_ERROR_UNSUPPORTED;
	pCandidate = NULL;
	pWrap = NULL;
	iIndex = 0;
	for ( pChild = xuiWidgetGetFirstChild(pGroup); pChild != NULL;
	     pChild = xuiWidgetGetNextSibling(pChild) ) {
		if ( !__xuiRadioGroupIsOption(pChild) ) continue;
		if ( xuiWidgetGetEffectiveFocusable(pChild) ) {
			if ( iDirection > 0 ) {
				if ( pWrap == NULL ) pWrap = pChild;
				if ( pCandidate == NULL && iIndex > iCurrent ) pCandidate = pChild;
			} else {
				pWrap = pChild;
				if ( iIndex < iCurrent ) pCandidate = pChild;
			}
		}
		iIndex++;
	}
	if ( pCandidate == NULL ) pCandidate = pWrap;
	if ( pCandidate == NULL || pCandidate == pWidget ||
	     !xuiInternalInputFocusAllowed(pContext, pCandidate) ) return XUI_OK;
	pOldFocus = xuiGetFocusWidget(pContext);
	iIndex = __xuiRadioGroupSelectRadioInternal(pGroup, pCandidate, 1);
	if ( iIndex != XUI_OK ) return iIndex;
	/* A callback can take focus or replace the selection before the key handler resumes. */
	if ( xuiInternalContextDestroyPending(pContext) || xuiGetFocusWidget(pContext) != pOldFocus ) {
		return XUI_OK;
	}
	pCandidate = xuiRadioGroupGetSelectedWidget(pGroup);
	if ( xuiInternalInputFocusAllowed(pContext, pCandidate) ) {
		return xuiSetFocusWidget(pContext, pCandidate);
	}
	return XUI_OK;
}


#endif
static int __xuiRadioSetCheckedInternal(xui_widget pWidget, xui_radio_data_t* pData, int bChecked, int bNotify, int bFromGroup)
{
	int bOldChecked;
	int iRet;

	bChecked = (bChecked != 0);
#if XUI_ENABLE_RADIO_GROUP
	if ( !bFromGroup ) {
		xui_widget pGroup = __xuiRadioFindGroup(pWidget);
		if ( bChecked && (pGroup != NULL) ) {
			return __xuiRadioGroupSelectRadioInternal(pGroup, pWidget, bNotify);
		}
		if ( !bChecked && (pGroup != NULL) ) {
			int iIndex = __xuiRadioGroupIndexOf(pGroup, pWidget);
			if ( xuiRadioGroupGetSelectedIndex(pGroup) == iIndex ) {
				return __xuiRadioGroupSelectRadioInternal(pGroup, NULL, bNotify);
			}
		}
	}

#endif
	if ( pData->bChecked == bChecked ) {
		return XUI_OK;
	}
	bOldChecked = pData->bChecked;
	pData->bChecked = bChecked;
	iRet = __xuiRadioSyncState(pWidget, pData);
	if ( iRet != XUI_OK ) {
		pData->bChecked = bOldChecked;
		(void)__xuiRadioSyncState(pWidget, pData);
		return iRet;
	}
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
	xuiInternalAccessibilityQueueRadioValueChange(pWidget, bOldChecked);
	if ( bNotify ) {
		__xuiRadioNotify(pWidget, pData);
		if ( !__xuiRadioDataAlive(pWidget, pData) ) return XUI_OK;
	}
	return XUI_OK;
}

static void __xuiRadioDefaultAction(xui_widget pWidget, void* pUser)
{
	xui_radio_data_t* pData;

	(void)pUser;
	pData = __xuiRadioGetData(pWidget);
	if ( pData == NULL || !xuiWidgetGetEffectiveEnabled(pWidget) ||
	     !xuiWidgetGetEffectiveVisible(pWidget) ) {
		return;
	}
	(void)__xuiRadioSetCheckedInternal(pWidget, pData, 1, 1, 0);
}

static int __xuiRadioEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	(void)pUser;
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	if ( !pData || !pEvent ) return XUI_ERROR_INVALID_ARGUMENT;

	bool bSync, bActivate;
	int iResult = xuiInternalChoicePressEvent(pWidget, pEvent, &pData->tPress,
		XUI_CHOICE_RADIO, &bSync, &bActivate);
	if ( bSync ) {
		if ( pEvent->iType == XUI_EVENT_POINTER_UP && !__xuiRadioDataAlive(pWidget, pData) ) return iResult;
		int iRet = __xuiRadioSyncState(pWidget, pData);
		if ( iRet != XUI_OK ) {
			if ( pEvent->iType == XUI_EVENT_POINTER_DOWN )
				(void)xuiInternalPointerPressCancel(xuiWidgetGetContext(pWidget), pWidget, &pData->tPress.tPointer);
			return iRet;
		}
#if XUI_ENABLE_RADIO_GROUP
		if ( pEvent->iType == XUI_EVENT_ENABLED_CHANGED || pEvent->iType == XUI_EVENT_VISIBLE_CHANGED ) {
			xui_widget pGroup = __xuiRadioFindGroup(pWidget);
			if ( pGroup ) return xuiInternalRadioGroupSyncTabStops(pGroup);
		}
#endif
	}
	if ( bActivate ) {
		int iRet = __xuiRadioSetCheckedInternal(pWidget, pData, 1, 1, 0);
		if ( iRet != XUI_OK ) return iRet;
	}
	return iResult;
}

static void __xuiRadioDefaultLayout(xui_layout_t* pLayout)
{
	memset(pLayout, 0, sizeof(*pLayout));
	pLayout->iLayoutType = XUI_LAYOUT_MANUAL;
	pLayout->iWidthMode = XUI_SIZE_CONTENT;
	pLayout->iHeightMode = XUI_SIZE_CONTENT;
	pLayout->iFlowMode = XUI_FLOW_BLOCK;
	pLayout->iDock = XUI_DOCK_FILL;
	pLayout->iOverflow = XUI_OVERFLOW_VISIBLE;
	pLayout->iAlignX = XUI_ALIGN_START;
	pLayout->iAlignY = XUI_ALIGN_START;
	pLayout->iTableRowSpan = 1;
	pLayout->iTableColumnSpan = 1;
	pLayout->iGridColumnCount = 1;
	pLayout->fMaxWidth = XUI_LAYOUT_UNBOUNDED;
	pLayout->fMaxHeight = XUI_LAYOUT_UNBOUNDED;
	pLayout->fShrink = 1.0f;
	pLayout->tPadding = (xui_thickness_t){4.0f, 3.0f, 4.0f, 3.0f};
}

static void __xuiRadioDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE | XUI_CACHE_UPDATE_ALL_STATES;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static int __xuiRadioInitCacheStates(xui_widget pWidget)
{
	static const uint32_t arrState[] = {
		0,
		XUI_WIDGET_STATE_HOVER,
		XUI_WIDGET_STATE_ACTIVE,
		XUI_WIDGET_STATE_FOCUS,
		XUI_WIDGET_STATE_DISABLED,
		XUI_RADIO_STATE_CHECKED,
		XUI_RADIO_STATE_CHECKED | XUI_WIDGET_STATE_HOVER,
		XUI_RADIO_STATE_CHECKED | XUI_WIDGET_STATE_ACTIVE,
		XUI_RADIO_STATE_CHECKED | XUI_WIDGET_STATE_FOCUS,
		XUI_RADIO_STATE_CHECKED | XUI_WIDGET_STATE_DISABLED
	};
	return xuiInternalWidgetInitCacheStates(pWidget, arrState, (int)(sizeof(arrState) / sizeof(arrState[0])));
}

static int __xuiRadioInitEvents(xui_widget pWidget)
{
	int iRet;

	iRet = xuiWidgetSetDefaultAction(pWidget, __xuiRadioDefaultAction, NULL);
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetInitPressEvents(pWidget, __xuiRadioEvent, XUI_EVENT_KEY_UP);
	return iRet;
}

static int __xuiRadioInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_radio_data_t* pData;
	const xui_radio_desc_t* pDesc;
	xui_context pContext;
	xui_thickness_t tPadding;
	int iRet;

	(void)pUser;
	pData = (xui_radio_data_t*)pTypeData;
	pDesc = (const xui_radio_desc_t*)pCreateData;
	if ( (pWidget == NULL) || (pData == NULL) || !__xuiRadioDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pContext = xuiWidgetGetContext(pWidget);
	pData->pFont = (pDesc != NULL && pDesc->pFont != NULL) ? pDesc->pFont : xuiGetDefaultFont(pContext);
	xuiInternalIndicatorInit(&pData->tIndicator, pDesc ? pDesc->iTextColor : 0,
		pDesc ? pDesc->iDisabledTextColor : 0, pDesc ? pDesc->iTextFlags : 0,
		pDesc ? pDesc->fIndicatorSize : 0, pDesc ? pDesc->fGap : 0);
	pData->bChecked = (pDesc != NULL) ? (pDesc->bChecked != 0) : 0;
	pData->bUseBuiltinAtlas = (pDesc != NULL) ? (pDesc->bUseBuiltinAtlas != 0) : 0;
	iRet = __xuiRadioTextSet(pData, (pDesc != NULL) ? pDesc->sText : "");
	if ( iRet != XUI_OK ) goto failed;
	tPadding = (xui_thickness_t){4.0f, 3.0f, 4.0f, 3.0f};
	iRet = xuiWidgetSetPadding(pWidget, tPadding);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pWidget, 1);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pWidget, 1);
	if ( iRet != XUI_OK ) goto failed;
	iRet = __xuiRadioInitCacheStates(pWidget);
	if ( iRet != XUI_OK ) goto failed;
	iRet = __xuiRadioInitEvents(pWidget);
	if ( iRet == XUI_OK ) iRet = __xuiRadioSyncState(pWidget, pData);
	if ( iRet == XUI_OK ) return XUI_OK;

failed:
	/* The generic chain destroys completed init stages. Until this stage
	 * succeeds it must release its own text; Widget still owns cache/events,
	 * and the Font slot is only borrowed until resource admission. */
	xrtFree(pData->sText);
	pData->sText = NULL;
	pData->iTextCapacity = 0;
	return iRet;
}

static void __xuiRadioDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_radio_data_t* pData;

	(void)pUser;
	pData = (xui_radio_data_t*)pTypeData;
	if ( pData == NULL ) return;
	(void)xuiInternalPointerPressCancel(xuiWidgetGetContext(pWidget), pWidget,
		&pData->tPress.tPointer);
	if ( pData->sText != NULL ) {
		xrtFree(pData->sText);
	}
	memset(pData, 0, sizeof(*pData));
}

static void __xuiRadioRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
	static const xui_control_style_t properties[] = {
		{"choice.text.color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, XUI_STYLE_PROPERTY_INHERITED},
		{"choice.text.disabled_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, XUI_STYLE_PROPERTY_INHERITED},
		{"choice.indicator.size", XUI_STYLE_VALUE_FLOAT, XUI_STYLE_DIRTY_LAYOUT, 0},
		{"choice.indicator.gap", XUI_STYLE_VALUE_FLOAT, XUI_STYLE_DIRTY_LAYOUT, 0},
		{"choice.accent.color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, XUI_STYLE_PROPERTY_INHERITED},
		{"choice.accent.hover_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, XUI_STYLE_PROPERTY_INHERITED},
		{"choice.accent.active_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, XUI_STYLE_PROPERTY_INHERITED},
		{"choice.border.color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, 0},
		{"choice.border.hover_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, 0},
		{"choice.focus.color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, XUI_STYLE_PROPERTY_INHERITED},
		{"choice.background.color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, 0},
		{"choice.background.hover_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, 0},
		{"choice.background.active_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, 0},
		{"choice.background.disabled_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, 0},
		{"choice.border.disabled_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, 0},
		{"radio.dot.color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, 0},
		{"radio.dot.disabled_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, 0},
		{"choice.focus.width", XUI_STYLE_VALUE_FLOAT, XUI_STYLE_DIRTY_PAINT, 0},
		{"radio.dot.scale", XUI_STYLE_VALUE_FLOAT, XUI_STYLE_DIRTY_PAINT, 0},
		{"text.color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, XUI_STYLE_PROPERTY_INHERITED},
		{"text.disabled_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, XUI_STYLE_PROPERTY_INHERITED},
		{"text.flags", XUI_STYLE_VALUE_INT, XUI_STYLE_DIRTY_LAYOUT, XUI_STYLE_PROPERTY_INHERITED},
		{"font.name", XUI_STYLE_VALUE_STRING, XUI_STYLE_DIRTY_LAYOUT, XUI_STYLE_PROPERTY_INHERITED},
	};
	xuiInternalRegisterControlStyles(pContext, pType, properties, sizeof(properties) / sizeof(properties[0]));
}

static int __xuiRadioPreparePaint(xui_widget pWidget)
{
	xui_radio_data_t* pData;
	int bChanged;

	pData = __xuiRadioGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bChanged = xuiInternalSurfaceDependencySync(pData->pUncheckedSurface,
		pData->arrSurfaceDependencies, 0);
	bChanged |= xuiInternalSurfaceDependencySync(pData->pCheckedSurface,
		pData->arrSurfaceDependencies, 1);
	return bChanged ? xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER) : XUI_OK;
}

static int __xuiRadioAccessibleNode(xui_widget pWidget, xui_accessible_node_t* pNode)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	if ( (pData == NULL) || (pNode == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pNode->iRole = XUI_ACCESSIBLE_ROLE_RADIO_BUTTON;
	pNode->sName = xuiWidgetGetAccessibleName(pWidget) != NULL ?
		xuiWidgetGetAccessibleName(pWidget) : pData->sText;
	pNode->sDescription = xuiWidgetGetAccessibleDescription(pWidget);
	pNode->sValue = pData->bChecked ? "true" : "false";
	pNode->iState |= XUI_ACCESSIBLE_STATE_SELECTABLE;
	if ( pData->bChecked ) pNode->iState |= XUI_ACCESSIBLE_STATE_CHECKED | XUI_ACCESSIBLE_STATE_SELECTED;
	pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE) |
		XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_SELECTION);
	return XUI_OK;
}

static int __xuiRadioAccessibleAction(xui_widget pWidget, int iAction, const void* pData)
{
	xui_radio_data_t* pRadio = __xuiRadioGetData(pWidget);
	if ( pRadio == NULL || iAction != XUI_ACCESSIBLE_ACTION_SET_SELECTION || pData != NULL )
		return XUI_ERROR_UNSUPPORTED;
	return __xuiRadioSetCheckedInternal(pWidget, pRadio, 1, 1, 0);
}

static const xui_internal_accessibility_adapter_t g_xuiRadioAccessible = {
	.getNode = __xuiRadioAccessibleNode, .performAction = __xuiRadioAccessibleAction
};

XUI_API xui_widget_type xuiRadioGetType(xui_context pContext)
{
	xui_widget_type_desc_t tDesc;
	xui_widget_type pType;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return NULL;
	}
	pType = xuiWidgetFindType(pContext, "radio");
	if ( pType != NULL ) {
		__xuiRadioRegisterStyleProperties(pContext, pType);
		pType->onPreparePaint = __xuiRadioPreparePaint;
		pType->pAccessibleAdapter = &g_xuiRadioAccessible;
#if XUI_ENABLE_RADIO_GROUP
		pType->onParentChanged = xuiInternalRadioGroupOptionParentChanged;
#endif
	return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "radio";
	tDesc.pParent = xuiWidgetGetBaseType();
	/* Borrowed indicator surfaces can change generation without dirtying the
	 * widget tree. Keep their existing dependency probe in the frame pass. */
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY |
		XUI_WIDGET_TYPE_PREPARE_FRAME_DEPENDENT;
	tDesc.iTypeDataSize = sizeof(xui_radio_data_t);
	tDesc.onInit = __xuiRadioInit;
	tDesc.onDestroy = __xuiRadioDestroy;
	tDesc.onContentMeasure = __xuiRadioContentMeasure;
	tDesc.onCacheRender = __xuiRadioCacheRender;
	__xuiRadioDefaultLayout(&tDesc.tLayout);
	__xuiRadioDefaultCachePolicy(&tDesc.tCachePolicy);
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) {
		return NULL;
	}
	__xuiRadioRegisterStyleProperties(pContext, pType);
	pType->onPreparePaint = __xuiRadioPreparePaint;
	pType->bCachedInputStates = true;
	pType->pAccessibleAdapter = &g_xuiRadioAccessible;
#if XUI_ENABLE_RADIO_GROUP
	pType->onParentChanged = xuiInternalRadioGroupOptionParentChanged;
#endif
	    static const size_t fontOffsets[]={offsetof(xui_radio_data_t,pFont)};
    pType->pFontOffsets=fontOffsets;pType->iFontSlotCount=sizeof(fontOffsets)/sizeof(fontOffsets[0]);

	    static const size_t surfaceOffsets[]={offsetof(xui_radio_data_t,pUncheckedSurface),offsetof(xui_radio_data_t,pCheckedSurface)};
    pType->pSurfaceOffsets=surfaceOffsets;pType->iSurfaceSlotCount=sizeof(surfaceOffsets)/sizeof(surfaceOffsets[0]);
    return pType;
}

XUI_API int xuiRadioCreate(xui_context pContext, xui_widget* ppWidget, const xui_radio_desc_t* pDesc)
{
	xui_widget_type pType;

	if ( ppWidget == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppWidget = NULL;
	if ( !xuiInternalContextIsValid(pContext) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !__xuiRadioDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	pType = xuiRadioGetType(pContext);
	if ( pType == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	return xuiWidgetCreateTyped(pContext, pType, ppWidget, pDesc);
}

XUI_API int xuiRadioSetChangeOwned(xui_widget pWidget,xui_radio_change_proc onChange,void* pUser,const xui_callback_owner_t* pOwner)
{
    xui_radio_data_t* pData=__xuiRadioGetData(pWidget);
    if(!pData)return XUI_ERROR_INVALID_ARGUMENT;
    xui_callback_update_t update={0};
    int result=xuiInternalCallbackUpdateBegin(pWidget,&pData->onChange,onChange!=NULL,pUser,pOwner,&update);
    if(result!=XUI_OK)return result;
    pData->onChange=onChange;pData->pChangeUser=pUser;
    xuiInternalCallbackUpdatePublish(&update);
    return xuiInternalCallbackUpdateEnd(&update,XUI_OK);
}

XUI_API int xuiRadioSetChange(xui_widget pWidget, xui_radio_change_proc onChange, void* pUser)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
    if(xuiInternalCallbackSlotOwned(pWidget,&pData->onChange))return xuiRadioSetChangeOwned(pWidget,onChange,pUser,NULL);
	pData->onChange = onChange;
	pData->pChangeUser = pUser;
	return XUI_OK;
}

XUI_API int xuiRadioSetText(xui_widget pWidget, const char* sText)
{
	xui_radio_data_t* pData;
	int iRequired;
	int iRet;

	pData = __xuiRadioGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( sText == NULL ) sText = "";
	if ( pData->sText != NULL && strcmp(pData->sText, sText) == 0 ) return XUI_OK;
	iRet = __xuiRadioTextRequired(sText, &iRequired);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalTextBufferReserve(&pData->sText,
		&pData->iTextCapacity, iRequired);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	memmove(pData->sText, sText, (size_t)iRequired);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	return XUI_OK;
}

XUI_API const char* xuiRadioGetText(xui_widget pWidget)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	return (pData != NULL && pData->sText != NULL) ? pData->sText : "";
}

XUI_API int xuiRadioSetFont(xui_widget pWidget, xui_font pFont)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->pFont == pFont ) return XUI_OK;
    xui_font_slot_update_t fontUpdate={0};
    int fontStatus=xuiInternalFontSlotPrepare(pWidget->pContext,&pData->pFont,pFont,pWidget->bTypeInitialized!=0,false,&fontUpdate);
    if(fontStatus!=XUI_OK)return fontStatus;
    fontUpdate.widget=pWidget;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return xuiInternalFontSlotEnd(&fontUpdate,true,iRet);
	fontStatus=xuiInternalFontSlotPublish(&fontUpdate);
    if(fontStatus!=XUI_OK)return xuiInternalFontSlotEnd(&fontUpdate,true,fontStatus);
	return xuiInternalFontSlotEnd(&fontUpdate,true,XUI_OK);
}

XUI_API xui_font xuiRadioGetFont(xui_widget pWidget)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	return (pData != NULL) ? pData->pFont : NULL;
}

XUI_API int xuiRadioSetTextFlags(xui_widget pWidget, uint32_t iTextFlags)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	uint32_t iDirtyFlags;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iTextFlags |= XUI_TEXT_CLIP;
	if ( pData->tIndicator.iTextFlags == iTextFlags ) return XUI_OK;
	iDirtyFlags = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	if ( ((pData->tIndicator.iTextFlags ^ iTextFlags) & XUI_TEXT_RTL) != 0 ) {
		iDirtyFlags |= XUI_WIDGET_DIRTY_LAYOUT;
	}
	iRet = xuiWidgetInvalidate(pWidget, iDirtyFlags);
	if ( iRet != XUI_OK ) return iRet;
	pData->tIndicator.iTextFlags = iTextFlags;
	return XUI_OK;
}

XUI_API uint32_t xuiRadioGetTextFlags(xui_widget pWidget)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	return (pData != NULL) ? pData->tIndicator.iTextFlags : 0;
}

XUI_API int xuiRadioSetChecked(xui_widget pWidget, int bChecked)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiRadioSetCheckedInternal(pWidget, pData, bChecked, 0, 0);
}

XUI_API int xuiRadioGetChecked(xui_widget pWidget)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	return (pData != NULL) ? pData->bChecked : 0;
}

XUI_API int xuiRadioSetTextColor(xui_widget pWidget, uint32_t iColor)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->tIndicator.iTextColor == iColor ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->tIndicator.iTextColor = iColor;
	return XUI_OK;
}

XUI_API uint32_t xuiRadioGetTextColor(xui_widget pWidget)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	return (pData != NULL) ? pData->tIndicator.iTextColor : 0;
}

XUI_API int xuiRadioSetDisabledTextColor(xui_widget pWidget, uint32_t iColor)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->tIndicator.iDisabledTextColor == iColor ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->tIndicator.iDisabledTextColor = iColor;
	return XUI_OK;
}

XUI_API uint32_t xuiRadioGetDisabledTextColor(xui_widget pWidget)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	return (pData != NULL) ? pData->tIndicator.iDisabledTextColor : 0;
}

XUI_API int xuiRadioSetIndicatorSize(xui_widget pWidget, float fSize)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || !__xuiRadioNonNegativeFloatValid(fSize) ||
	     (fSize <= 0.0f) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->tIndicator.fIndicatorSize == fSize ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->tIndicator.fIndicatorSize = fSize;
	return XUI_OK;
}

XUI_API float xuiRadioGetIndicatorSize(xui_widget pWidget)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	return (pData != NULL) ? pData->tIndicator.fIndicatorSize : 0.0f;
}

XUI_API int xuiRadioSetGap(xui_widget pWidget, float fGap)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || !__xuiRadioNonNegativeFloatValid(fGap) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->tIndicator.fGap == fGap ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->tIndicator.fGap = fGap;
	return XUI_OK;
}

XUI_API float xuiRadioGetGap(xui_widget pWidget)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	return (pData != NULL) ? pData->tIndicator.fGap : 0.0f;
}

XUI_API int xuiRadioSetColors(xui_widget pWidget, uint32_t iAccent, uint32_t iBorder, uint32_t iHoverBorder, uint32_t iFocus)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->tIndicator.iAccentColor == iAccent && pData->tIndicator.iAccentHoverColor == iAccent &&
	     pData->tIndicator.iAccentActiveColor == iAccent && pData->tIndicator.iBorderColor == iBorder &&
	     pData->tIndicator.iBorderHoverColor == iHoverBorder && pData->tIndicator.iFocusColor == iFocus ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->tIndicator.iAccentColor = iAccent;
	pData->tIndicator.iAccentHoverColor = iAccent;
	pData->tIndicator.iAccentActiveColor = iAccent;
	pData->tIndicator.iBorderColor = iBorder;
	pData->tIndicator.iBorderHoverColor = iHoverBorder;
	pData->tIndicator.iFocusColor = iFocus;
	return XUI_OK;
}

XUI_API int xuiRadioGetColors(xui_widget pWidget, uint32_t* pAccent, uint32_t* pBorder, uint32_t* pHoverBorder, uint32_t* pFocus)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pAccent != NULL ) *pAccent = pData->tIndicator.iAccentColor;
	if ( pBorder != NULL ) *pBorder = pData->tIndicator.iBorderColor;
	if ( pHoverBorder != NULL ) *pHoverBorder = pData->tIndicator.iBorderHoverColor;
	if ( pFocus != NULL ) *pFocus = pData->tIndicator.iFocusColor;
	return XUI_OK;
}

XUI_API int xuiRadioSetIndicatorSurface(xui_widget pWidget, xui_surface pUncheckedSurface, xui_rect_t tUncheckedSrc, xui_surface pCheckedSurface, xui_rect_t tCheckedSrc)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	int iRet;
	if ( pData == NULL || !__xuiRadioSourceRectValid(tUncheckedSrc) ||
	     !__xuiRadioSourceRectValid(tCheckedSrc) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->pUncheckedSurface == pUncheckedSurface && pData->pCheckedSurface == pCheckedSurface &&
	     __xuiRadioRectEqual(pData->tUncheckedSrc, tUncheckedSrc) &&
	     __xuiRadioRectEqual(pData->tCheckedSrc, tCheckedSrc) ) return XUI_OK;
    xui_surface_slot_update_t surfaces[2];memset(surfaces,0,sizeof(surfaces));
    xui_surface* slots[]={&pData->pUncheckedSurface,&pData->pCheckedSurface};
    xui_surface values[]={pUncheckedSurface,pCheckedSurface};
    iRet=xuiInternalSurfaceSlotsPrepare(pWidget,2,slots,values,surfaces);
    if(iRet!=XUI_OK)return iRet;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return xuiInternalSurfaceSlotsEnd(surfaces,2,false,iRet);
    iRet=xuiInternalSurfaceSlotsPublish(surfaces,2);
    if(iRet!=XUI_OK)return xuiInternalSurfaceSlotsEnd(surfaces,2,false,iRet);

	pData->tUncheckedSrc = tUncheckedSrc;

	pData->tCheckedSrc = tCheckedSrc;
	return xuiInternalSurfaceSlotsEnd(surfaces,2,true,XUI_OK);
}

XUI_API int xuiRadioGetIndicatorSurface(xui_widget pWidget, xui_surface* ppUncheckedSurface, xui_rect_t* pUncheckedSrc, xui_surface* ppCheckedSurface, xui_rect_t* pCheckedSrc)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( ppUncheckedSurface != NULL ) *ppUncheckedSurface = pData->pUncheckedSurface;
	if ( pUncheckedSrc != NULL ) *pUncheckedSrc = pData->tUncheckedSrc;
	if ( ppCheckedSurface != NULL ) *ppCheckedSurface = pData->pCheckedSurface;
	if ( pCheckedSrc != NULL ) *pCheckedSrc = pData->tCheckedSrc;
	return XUI_OK;
}

XUI_API int xuiRadioUseBuiltinAtlas(xui_widget pWidget, int bEnable)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bEnable = (bEnable != 0);
	if ( pData->bUseBuiltinAtlas == bEnable ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->bUseBuiltinAtlas = bEnable;
	return XUI_OK;
}

XUI_API int xuiRadioGetUseBuiltinAtlas(xui_widget pWidget)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	return (pData != NULL) ? pData->bUseBuiltinAtlas : 0;
}

XUI_API xui_rect_t xuiRadioGetIndicatorRect(xui_widget pWidget)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	return pData ? xuiInternalIndicatorGeometry(pWidget, &pData->tIndicator)->tIndicator : (xui_rect_t){0};
}

XUI_API xui_rect_t xuiRadioGetTextRect(xui_widget pWidget)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	return pData ? xuiInternalIndicatorGeometry(pWidget, &pData->tIndicator)->tText : (xui_rect_t){0};
}

XUI_API uint32_t xuiRadioGetState(xui_widget pWidget)
{
	xui_radio_data_t* pData = __xuiRadioGetData(pWidget);
	return (pData != NULL) ? __xuiRadioComputeState(pWidget, pData) : 0;
}

#if XUI_ENABLE_RADIO_GROUP
static int __xuiRadioGroupIsCheckCard(xui_widget pWidget)
{
	return xuiInternalWidgetMatchType(pWidget, "checkcard") != NULL;
}

static int __xuiRadioGroupIsOption(xui_widget pWidget)
{
	return __xuiRadioGetData(pWidget) != NULL || __xuiRadioGroupIsCheckCard(pWidget);
}

static int __xuiRadioGroupSetOptionChecked(xui_widget pOption, int bChecked, int bNotify)
{
	xui_radio_data_t* pRadioData;

	pRadioData = __xuiRadioGetData(pOption);
	if ( pRadioData != NULL ) return __xuiRadioSetCheckedInternal(pOption, pRadioData, bChecked, bNotify, 1);
	return xuiCheckCardSetCheckedFromGroup(pOption, bChecked, bNotify);
}

static int __xuiRadioGroupGetOptionChecked(xui_widget pOption)
{
	xui_radio_data_t* pRadioData;

	pRadioData = __xuiRadioGetData(pOption);
	if ( pRadioData != NULL ) return pRadioData->bChecked;
	return xuiCheckCardGetChecked(pOption);
}

static int __xuiRadioGroupNotifyOption(xui_widget pOption)
{
	xui_radio_data_t* pRadioData;

	pRadioData = __xuiRadioGetData(pOption);
	if ( pRadioData != NULL ) {
		__xuiRadioNotify(pOption, pRadioData);
		return XUI_OK;
	}
	return xuiInternalCheckCardNotifyFromGroup(pOption);
}

static int __xuiRadioGroupIndexOf(xui_widget pGroup, xui_widget pRadio)
{
	xui_widget pChild;
	int iIndex;

	iIndex = 0;
	for ( pChild = xuiWidgetGetFirstChild(pGroup); pChild != NULL; pChild = xuiWidgetGetNextSibling(pChild) ) {
		if ( !__xuiRadioGroupIsOption(pChild) ) {
			continue;
		}
		if ( pChild == pRadio ) {
			return iIndex;
		}
		iIndex++;
	}
	return -1;
}

static xui_widget __xuiRadioGroupRadioAt(xui_widget pGroup, int iIndex)
{
	xui_widget pChild;
	int i;

	i = 0;
	for ( pChild = xuiWidgetGetFirstChild(pGroup); pChild != NULL; pChild = xuiWidgetGetNextSibling(pChild) ) {
		if ( !__xuiRadioGroupIsOption(pChild) ) {
			continue;
		}
		if ( i == iIndex ) {
			return pChild;
		}
		i++;
	}
	return NULL;
}

static int __xuiRadioGroupReconcileIndex(xui_widget pGroup, xui_radio_group_data_t* pData)
{
	xui_widget pChild;
	int iIndex;

	if ( (pGroup == NULL) || (pData == NULL) ) return -1;
	pChild = __xuiRadioGroupRadioAt(pGroup, pData->iSelectedIndex);
	if ( (pChild != NULL) && __xuiRadioGroupGetOptionChecked(pChild) ) {
		return pData->iSelectedIndex;
	}
	iIndex = 0;
	for ( pChild = xuiWidgetGetFirstChild(pGroup); pChild != NULL; pChild = xuiWidgetGetNextSibling(pChild) ) {
		if ( !__xuiRadioGroupIsOption(pChild) ) continue;
		if ( __xuiRadioGroupGetOptionChecked(pChild) ) {
			pData->iSelectedIndex = iIndex;
			return iIndex;
		}
		iIndex++;
	}
	pData->iSelectedIndex = -1;
	return -1;
}

static int __xuiRadioGroupCanEnterOn(xui_widget pOption)
{
	/* A detached group still needs a Tab entry before it is first attached. */
	return xuiWidgetGetFocusable(pOption) && (pOption->bTabStop & XUI_INTERNAL_TAB_STOP_REQUESTED) &&
		xuiWidgetGetEffectiveEnabled(pOption) &&
		xuiWidgetGetEffectiveVisible(pOption);
}

int xuiInternalRadioGroupSyncTabStops(xui_widget pGroup)
{
	xui_radio_group_data_t* pData;
	xui_widget pChild;
	xui_widget pEntry;
	pData = __xuiRadioGroupGetData(pGroup);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pEntry = NULL;
	if ( xuiWidgetGetTabStop(pGroup) ) {
		pEntry = __xuiRadioGroupRadioAt(pGroup,
			__xuiRadioGroupReconcileIndex(pGroup, pData));
		if ( !__xuiRadioGroupCanEnterOn(pEntry) ) {
			pEntry = NULL;
			for ( pChild = xuiWidgetGetFirstChild(pGroup); pChild != NULL;
			     pChild = xuiWidgetGetNextSibling(pChild) ) {
				if ( __xuiRadioGroupIsOption(pChild) &&
				     __xuiRadioGroupCanEnterOn(pChild) ) {
					pEntry = pChild;
					break;
				}
			}
		}
	}
	for ( pChild = xuiWidgetGetFirstChild(pGroup); pChild != NULL;
	     pChild = xuiWidgetGetNextSibling(pChild) ) {
		if ( !__xuiRadioGroupIsOption(pChild) ) continue;
		pChild->bTabStop &= XUI_INTERNAL_TAB_STOP_REQUESTED;
		if ( pChild == pEntry ) pChild->bTabStop |= XUI_INTERNAL_TAB_STOP_ACTIVE;
	}
	return XUI_OK;
}

int xuiInternalRadioGroupTabStopChanged(xui_widget pWidget)
{
	xui_widget pGroup;
	if ( __xuiRadioGroupGetData(pWidget) != NULL ) return xuiInternalRadioGroupSyncTabStops(pWidget);
	pGroup = __xuiRadioFindGroup(pWidget);
	if ( pGroup != NULL && __xuiRadioGroupIsOption(pWidget) ) return xuiInternalRadioGroupSyncTabStops(pGroup);
	return XUI_OK;
}

void xuiInternalRadioGroupOptionFocusableChanged(xui_widget pWidget)
{
	xui_widget pGroup = __xuiRadioFindGroup(pWidget);
	if ( pGroup != NULL && __xuiRadioGroupIsOption(pWidget) ) {
		(void)xuiInternalRadioGroupSyncTabStops(pGroup);
	}
}

static int __xuiRadioGroupNotify(xui_widget pGroup, xui_radio_group_data_t* pData)
{
	xui_radio_group_change_proc onChange;
	xui_widget pSelected;
	int iSelectedIndex;

	if ( (pGroup == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	onChange = pData->onChange;
	iSelectedIndex = pData->iSelectedIndex;
	pSelected = __xuiRadioGroupRadioAt(pGroup, iSelectedIndex);
	if ( onChange != NULL ) XUI_INTERNAL_CALLBACK_VOID(pGroup, pData->onChange, xui_radio_group_change_proc, pData->pChangeUser, pGroup, pSelected, iSelectedIndex);
	return XUI_OK;
}

int xuiInternalRadioGroupRemoveOption(xui_widget pGroup, xui_widget pOption, int bNotify)
{
	xui_radio_group_data_t* pData;
	xui_widget pSelected;
	int iRet;

	pData = __xuiRadioGroupGetData(pGroup);
	if ( (pData == NULL) || !__xuiRadioGroupIsOption(pOption) ||
	     xuiWidgetGetParent(pOption) != pGroup ) return XUI_ERROR_INVALID_ARGUMENT;
	pSelected = __xuiRadioGroupRadioAt(pGroup, __xuiRadioGroupReconcileIndex(pGroup, pData));
	iRet = xuiWidgetRemoveFromParent(pOption);
	if ( iRet != XUI_OK ) return iRet;
	(void)__xuiRadioGroupReconcileIndex(pGroup, pData);
	iRet = xuiInternalRadioGroupSyncTabStops(pGroup);
	if ( iRet != XUI_OK ) return iRet;
	if ( pSelected == pOption ) {
		pData->iSelectionVersion++;
		if ( bNotify ) return __xuiRadioGroupNotify(pGroup, pData);
	}
	return XUI_OK;
}

typedef struct xui_radio_group_option_snapshot_t {
	xui_widget pWidget;
	int bChecked;
} xui_radio_group_option_snapshot_t;

static int __xuiRadioGroupSelectRadioOperation(xui_widget pGroup, xui_widget pRadio, int bNotify)
{
	xui_radio_group_data_t* pGroupData;
	xui_radio_group_option_snapshot_t arrStack[16];
	xui_radio_group_option_snapshot_t* arrOptions;
	xui_widget pChild;
	uint32_t iVersion;
	int iOptionIndex;
	int iChangedCount;
	int iIndex;
	int iNewIndex;
	int iOldIndex;
	int iRollback;
	int iRet;
	int bSelectionCurrent = 1;

	pGroupData = __xuiRadioGroupGetData(pGroup);
	if ( pGroupData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pGroupData->bSyncing ) {
		return XUI_OK;
	}
	iOptionIndex = 0;
	iChangedCount = 0;
	iNewIndex = -1;
	arrOptions = arrStack;
	for ( pChild = xuiWidgetGetFirstChild(pGroup); pChild != NULL; pChild = xuiWidgetGetNextSibling(pChild) ) {
		int bChecked;
		if ( !__xuiRadioGroupIsOption(pChild) ) continue;
		if ( pChild == pRadio ) iNewIndex = iOptionIndex;
		iOptionIndex++;
		bChecked = __xuiRadioGroupGetOptionChecked(pChild);
		if ( bChecked != (pChild == pRadio) ) {
			if ( iChangedCount < (int)(sizeof(arrStack) / sizeof(arrStack[0])) ) {
				arrStack[iChangedCount].pWidget = pChild;
				arrStack[iChangedCount].bChecked = bChecked;
			}
			iChangedCount++;
		}
	}
	if ( (pRadio != NULL) && (iNewIndex < 0) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iOldIndex = __xuiRadioGroupReconcileIndex(pGroup, pGroupData);
	/* A checked insertion can take the old index while leaving its former occupant checked. */
	if ( iOldIndex == iNewIndex && iChangedCount == 0 ) {
		pGroupData->iPendingSelectedIndex = -1;
		return xuiInternalRadioGroupSyncTabStops(pGroup);
	}
	/* Size the snapshot by changes, not by membership. A checked attachment
	 * must reconcile after parent linkage without allocating in a valid group. */
	if ( iChangedCount > (int)(sizeof(arrStack) / sizeof(arrStack[0])) ) {
		arrOptions = (xui_radio_group_option_snapshot_t*)xrtMalloc(
			(size_t)iChangedCount * sizeof(xui_radio_group_option_snapshot_t));
		if ( arrOptions == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
		iIndex = 0;
		for ( pChild = xuiWidgetGetFirstChild(pGroup); pChild != NULL; pChild = xuiWidgetGetNextSibling(pChild) ) {
			int bChecked;
			if ( !__xuiRadioGroupIsOption(pChild) ) continue;
			bChecked = __xuiRadioGroupGetOptionChecked(pChild);
			if ( bChecked == (pChild == pRadio) ) continue;
			arrOptions[iIndex].pWidget = pChild;
			arrOptions[iIndex].bChecked = bChecked;
			iIndex++;
		}
	}
	pGroupData->bSyncing = 1;
	for ( iIndex = 0; iIndex < iChangedCount; iIndex++ ) {
		iRet = __xuiRadioGroupSetOptionChecked(arrOptions[iIndex].pWidget, !arrOptions[iIndex].bChecked, 0);
		if ( iRet != XUI_OK ) {
			for ( iRollback = 0; iRollback < iIndex; iRollback++ ) {
				(void)__xuiRadioGroupSetOptionChecked(arrOptions[iRollback].pWidget,
					arrOptions[iRollback].bChecked, 0);
			}
			pGroupData->bSyncing = 0;
			pGroupData->iSelectedIndex = iOldIndex;
			if ( arrOptions != arrStack ) xrtFree(arrOptions);
			return iRet;
		}
	}
	pGroupData->bSyncing = 0;
	pGroupData->iSelectedIndex = iNewIndex;
	pGroupData->iPendingSelectedIndex = -1;
	iRet = xuiInternalRadioGroupSyncTabStops(pGroup);
	if ( iRet != XUI_OK ) {
		if ( arrOptions != arrStack ) xrtFree(arrOptions);
		return iRet;
	}
	pGroupData->iSelectionVersion++;
	iVersion = pGroupData->iSelectionVersion;
	if ( bNotify ) {
		xui_context pContext = xuiWidgetGetContext(pGroup);
		for ( iIndex = 0; iIndex < iChangedCount; iIndex++ ) {
			pChild = arrOptions[iIndex].pWidget;
			if ( xuiInternalWidgetIsValid(pChild) && xuiWidgetGetParent(pChild) == pGroup ) {
				(void)__xuiRadioGroupNotifyOption(pChild);
			}
			if ( xuiInternalContextDestroyPending(pContext) ||
			     !__xuiRadioGroupDataAlive(pGroup, pGroupData) ||
			     pGroupData->iSelectionVersion != iVersion ) {
				bSelectionCurrent = 0;
				break;
			}
			/* An unrelated member move may renumber the same selected widget. */
			if ( xuiRadioGroupGetSelectedWidget(pGroup) != pRadio ) {
				pGroupData->iSelectionVersion++;
				bSelectionCurrent = 0;
				break;
			}
		}
	}
	if ( arrOptions != arrStack ) xrtFree(arrOptions);
	if ( bNotify && bSelectionCurrent && (iOldIndex != iNewIndex) ) {
		return __xuiRadioGroupNotify(pGroup, pGroupData);
	}
	return XUI_OK;
}

static int __xuiRadioGroupSelectRadioInternal(xui_widget pGroup, xui_widget pRadio, int bNotify)
{
	xui_context pContext;
	int iRet;

	if ( !bNotify ) return __xuiRadioGroupSelectRadioOperation(pGroup, pRadio, 0);
	/* Option callbacks may destroy the group or another widget in the snapshot. */
	pContext = xuiWidgetGetContext(pGroup);
	xuiInternalOperationEnter(pContext);
	iRet = __xuiRadioGroupSelectRadioOperation(pGroup, pRadio, 1);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

void xuiInternalRadioGroupOptionParentChanged(xui_widget pWidget,
	xui_widget pOldParent, xui_widget pNewParent)
{
	if ( pOldParent != pNewParent && __xuiRadioGroupGetData(pOldParent) != NULL ) {
		pWidget->bTabStop = (pWidget->bTabStop & XUI_INTERNAL_TAB_STOP_REQUESTED) ? XUI_INTERNAL_TAB_STOP_DEFAULT : 0;
		(void)xuiInternalRadioGroupSyncTabStops(pOldParent);
	}
	if ( __xuiRadioGroupGetData(pNewParent) == NULL ) return;
	if ( __xuiRadioGroupGetOptionChecked(pWidget) ) {
		(void)__xuiRadioGroupSelectRadioInternal(pNewParent, pWidget, 0);
	} else {
		(void)xuiInternalRadioGroupSyncTabStops(pNewParent);
	}
}

static int __xuiRadioGroupApplyLayout(xui_widget pGroup, xui_radio_group_data_t* pData)
{
	int iRet;

	if ( (pGroup == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = xuiWidgetSetLayoutType(pGroup,
		(pData->iOrientation == XUI_RADIO_GROUP_HORIZONTAL) ? XUI_LAYOUT_ROW : XUI_LAYOUT_COLUMN);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetGap(pGroup, pData->fGap);
	return iRet;
}

static void __xuiRadioGroupDefaultLayout(xui_layout_t* pLayout)
{
	memset(pLayout, 0, sizeof(*pLayout));
	pLayout->iLayoutType = XUI_LAYOUT_COLUMN;
	pLayout->iWidthMode = XUI_SIZE_CONTENT;
	pLayout->iHeightMode = XUI_SIZE_CONTENT;
	pLayout->iFlowMode = XUI_FLOW_BLOCK;
	pLayout->iDock = XUI_DOCK_FILL;
	pLayout->iOverflow = XUI_OVERFLOW_VISIBLE;
	pLayout->iAlignX = XUI_ALIGN_START;
	pLayout->iAlignY = XUI_ALIGN_START;
	pLayout->iTableRowSpan = 1;
	pLayout->iTableColumnSpan = 1;
	pLayout->iGridColumnCount = 1;
	pLayout->fMaxWidth = XUI_LAYOUT_UNBOUNDED;
	pLayout->fMaxHeight = XUI_LAYOUT_UNBOUNDED;
	pLayout->fShrink = 1.0f;
	pLayout->fGap = 6.0f;
}

static int __xuiRadioGroupInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_radio_group_data_t* pData;
	const xui_radio_group_desc_t* pDesc;
	int iRet;

	(void)pUser;
	pData = (xui_radio_group_data_t*)pTypeData;
	pDesc = (const xui_radio_group_desc_t*)pCreateData;
	if ( (pWidget == NULL) || (pData == NULL) || !__xuiRadioGroupDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData->iOrientation = (pDesc != NULL && pDesc->iOrientation == XUI_RADIO_GROUP_HORIZONTAL) ? XUI_RADIO_GROUP_HORIZONTAL : XUI_RADIO_GROUP_VERTICAL;
	pData->iSelectedIndex = -1;
	pData->iPendingSelectedIndex = (pDesc != NULL) ? pDesc->iSelectedIndex : -1;
	pData->fGap = (pDesc != NULL && pDesc->fGap >= 0.0f) ? pDesc->fGap : 6.0f;
	iRet = xuiWidgetSetSizeMode(pWidget, XUI_SIZE_CONTENT, XUI_SIZE_CONTENT);
	if ( iRet == XUI_OK ) iRet = __xuiRadioGroupApplyLayout(pWidget, pData);
	return iRet;
}

static void __xuiRadioGroupDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	(void)pWidget;
	(void)pUser;
	if ( pTypeData != NULL ) {
		memset(pTypeData, 0, sizeof(xui_radio_group_data_t));
	}
}

static int __xuiRadioGroupAccessibleNode(xui_widget pWidget, xui_accessible_node_t* pNode)
{
	xui_radio_group_data_t* pData;

	pData = __xuiRadioGroupGetData(pWidget);
	if ( (pData == NULL) || (pNode == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pNode->iRole = XUI_ACCESSIBLE_ROLE_RADIO_GROUP;
	pNode->sName = xuiWidgetGetAccessibleName(pWidget) != NULL ?
		xuiWidgetGetAccessibleName(pWidget) : "Radio group";
	pNode->sDescription = xuiWidgetGetAccessibleDescription(pWidget);
	if ( pData->iOrientation == XUI_RADIO_GROUP_VERTICAL ) {
		pNode->iState |= XUI_ACCESSIBLE_STATE_VERTICAL;
	}
	return XUI_OK;
}

static const xui_internal_accessibility_adapter_t g_xuiRadioGroupAccessible = {
	.getNode = __xuiRadioGroupAccessibleNode,
	.performAction = NULL
};

XUI_API xui_widget_type xuiRadioGroupGetType(xui_context pContext)
{
	xui_widget_type_desc_t tDesc;
	xui_widget_type pType;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return NULL;
	}
	pType = xuiWidgetFindType(pContext, "radiogroup");
	if ( pType != NULL ) {
		pType->pAccessibleAdapter = &g_xuiRadioGroupAccessible;
		return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "radiogroup";
	tDesc.pParent = xuiWidgetGetBaseType();
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT;
	tDesc.iTypeDataSize = sizeof(xui_radio_group_data_t);
	tDesc.onInit = __xuiRadioGroupInit;
	tDesc.onDestroy = __xuiRadioGroupDestroy;
	__xuiRadioGroupDefaultLayout(&tDesc.tLayout);
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) {
		return NULL;
	}
	pType->pAccessibleAdapter = &g_xuiRadioGroupAccessible;
	return pType;
}

XUI_API int xuiRadioGroupCreate(xui_context pContext, xui_widget* ppWidget, const xui_radio_group_desc_t* pDesc)
{
	xui_widget_type pType;

	if ( ppWidget == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppWidget = NULL;
	if ( !xuiInternalContextIsValid(pContext) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !__xuiRadioGroupDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	pType = xuiRadioGroupGetType(pContext);
	if ( pType == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	(void)xuiRadioGetType(pContext);
	return xuiWidgetCreateTyped(pContext, pType, ppWidget, pDesc);
}

XUI_API int xuiRadioGroupSetChangeOwned(xui_widget pGroup, xui_radio_group_change_proc onChange, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_radio_group_data_t* pData = __xuiRadioGroupGetData(pGroup);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pGroup, &pData->onChange, onChange != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onChange = onChange;
	pData->pChangeUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiRadioGroupSetChange(xui_widget pGroup, xui_radio_group_change_proc onChange, void* pUser)
{
	xui_radio_group_data_t* pData = __xuiRadioGroupGetData(pGroup);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pGroup, &pData->onChange) )
		return xuiRadioGroupSetChangeOwned(pGroup, onChange, pUser, NULL);
	pData->onChange = onChange;
	pData->pChangeUser = pUser;
	return XUI_OK;
}

static int __xuiRadioGroupAddRadioOperation(xui_widget pGroup, xui_widget pRadio, xui_context pContext)
{
	xui_radio_group_data_t* pGroupData;
	xui_radio_data_t* pRadioData;
	xui_widget pOldGroup;
	xui_widget pOldParent;
	xui_widget pOldSelected;
	xui_widget pScan;
	int iIndex;
	int iRet;

	pGroupData = __xuiRadioGroupGetData(pGroup);
	pRadioData = __xuiRadioGetData(pRadio);
	if ( (pGroupData == NULL) || (pRadioData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( xuiWidgetGetContext(pGroup) != xuiWidgetGetContext(pRadio) ) return XUI_ERROR_INVALID_ARGUMENT;
	for ( pScan = pGroup; pScan != NULL; pScan = xuiWidgetGetParent(pScan) ) {
		if ( pScan == pRadio ) return XUI_ERROR_INVALID_ARGUMENT;
	}
	iIndex = __xuiRadioGroupIndexOf(pGroup, pRadio);
	if ( iIndex < 0 ) {
		pOldParent = xuiWidgetGetParent(pRadio);
		pOldGroup = (__xuiRadioGroupGetData(pOldParent) != NULL) ? pOldParent : NULL;
		pOldSelected = (pOldGroup != NULL) ? xuiRadioGroupGetSelectedWidget(pOldGroup) : NULL;
		if ( pOldParent != NULL ) {
			iRet = (pOldGroup != NULL) ?
				xuiInternalRadioGroupRemoveOption(pOldGroup, pRadio, 1) :
				xuiWidgetRemoveFromParent(pRadio);
			if ( iRet != XUI_OK ) return iRet;
			/* Removal can notify app code, which may move the option again. */
			if ( xuiInternalContextDestroyPending(pContext) ||
			     !__xuiRadioDataAlive(pRadio, pRadioData) ||
			     !__xuiRadioGroupDataAlive(pGroup, pGroupData) ||
			     xuiWidgetGetParent(pRadio) != NULL ) return XUI_OK;
		}
		iRet = xuiWidgetAddChild(pGroup, pRadio);
		if ( iRet != XUI_OK ) {
			if ( pOldParent != NULL && xuiWidgetAddChild(pOldParent, pRadio) == XUI_OK &&
			     pOldGroup != NULL && pOldSelected != NULL ) {
				(void)xuiRadioGroupSetSelectedWidget(pOldGroup, pOldSelected);
			}
			return iRet;
		}
		iIndex = __xuiRadioGroupIndexOf(pGroup, pRadio);
	}
	if ( pRadioData->bChecked || pGroupData->iPendingSelectedIndex == iIndex ) {
		return __xuiRadioGroupSelectRadioInternal(pGroup, pRadio, 0);
	}
	(void)__xuiRadioGroupReconcileIndex(pGroup, pGroupData);
	return xuiInternalRadioGroupSyncTabStops(pGroup);
}

XUI_API int xuiRadioGroupAddRadio(xui_widget pGroup, xui_widget pRadio)
{
	xui_context pContext = xuiWidgetGetContext(pGroup);
	int iRet;

	xuiInternalOperationEnter(pContext);
	iRet = __xuiRadioGroupAddRadioOperation(pGroup, pRadio, pContext);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

static int __xuiRadioGroupAddCheckCardOperation(xui_widget pGroup, xui_widget pCard, xui_context pContext)
{
	xui_radio_group_data_t* pGroupData;
	int iIndex;
	int iRet;

	pGroupData = __xuiRadioGroupGetData(pGroup);
	if ( (pGroupData == NULL) || !__xuiRadioGroupIsCheckCard(pCard) ||
	     xuiWidgetGetContext(pGroup) != xuiWidgetGetContext(pCard) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iIndex = __xuiRadioGroupIndexOf(pGroup, pCard);
	if ( iIndex < 0 ) {
		iRet = xuiCheckCardSetRadioGroup(pCard, pGroup);
		if ( iRet != XUI_OK ) return iRet;
		if ( xuiInternalContextDestroyPending(pContext) ||
		     !__xuiRadioGroupDataAlive(pGroup, pGroupData) ||
		     xuiWidgetGetParent(pCard) != pGroup ) return XUI_OK;
		iIndex = __xuiRadioGroupIndexOf(pGroup, pCard);
	}
	if ( xuiCheckCardGetChecked(pCard) || pGroupData->iPendingSelectedIndex == iIndex ) {
		return __xuiRadioGroupSelectRadioInternal(pGroup, pCard, 0);
	}
	(void)__xuiRadioGroupReconcileIndex(pGroup, pGroupData);
	return xuiInternalRadioGroupSyncTabStops(pGroup);
}

XUI_API int xuiRadioGroupAddCheckCard(xui_widget pGroup, xui_widget pCard)
{
	xui_context pContext = xuiWidgetGetContext(pGroup);
	int iRet;

	xuiInternalOperationEnter(pContext);
	iRet = __xuiRadioGroupAddCheckCardOperation(pGroup, pCard, pContext);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiRadioGroupAddOption(xui_widget pGroup, xui_widget* ppRadio, const xui_radio_desc_t* pDesc)
{
	xui_context pContext;
	xui_widget pRadio;
	int iRet;

	if ( ppRadio == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppRadio = NULL;
	if ( __xuiRadioGroupGetData(pGroup) == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pGroup);
	iRet = xuiRadioCreate(pContext, &pRadio, pDesc);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiRadioGroupAddRadio(pGroup, pRadio);
	if ( iRet != XUI_OK ) {
		xuiWidgetDestroy(pRadio);
		return iRet;
	}
	*ppRadio = pRadio;
	return XUI_OK;
}

XUI_API int xuiRadioGroupSetSelectedIndex(xui_widget pGroup, int iIndex)
{
	xui_radio_group_data_t* pData;
	xui_widget pRadio;

	pData = __xuiRadioGroupGetData(pGroup);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iIndex < -1 ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iIndex == -1 ) {
		return __xuiRadioGroupSelectRadioInternal(pGroup, NULL, 1);
	}
	pRadio = __xuiRadioGroupRadioAt(pGroup, iIndex);
	if ( pRadio == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return __xuiRadioGroupSelectRadioInternal(pGroup, pRadio, 1);
}

XUI_API int xuiRadioGroupGetSelectedIndex(xui_widget pGroup)
{
	xui_radio_group_data_t* pData = __xuiRadioGroupGetData(pGroup);
	return (pData != NULL) ? __xuiRadioGroupReconcileIndex(pGroup, pData) : -1;
}

XUI_API xui_widget xuiRadioGroupGetSelectedRadio(xui_widget pGroup)
{
	xui_radio_group_data_t* pData = __xuiRadioGroupGetData(pGroup);
	xui_widget pSelected;

	if ( pData == NULL ) return NULL;
	pSelected = __xuiRadioGroupRadioAt(pGroup, __xuiRadioGroupReconcileIndex(pGroup, pData));
	return (__xuiRadioGetData(pSelected) != NULL) ? pSelected : NULL;
}

XUI_API int xuiRadioGroupSetSelectedWidget(xui_widget pGroup, xui_widget pOption)
{
	xui_radio_group_data_t* pData;

	pData = __xuiRadioGroupGetData(pGroup);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pOption == NULL ) return __xuiRadioGroupSelectRadioInternal(pGroup, NULL, 1);
	if ( __xuiRadioGroupIndexOf(pGroup, pOption) < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiRadioGroupSelectRadioInternal(pGroup, pOption, 1);
}

XUI_API xui_widget xuiRadioGroupGetSelectedWidget(xui_widget pGroup)
{
	xui_radio_group_data_t* pData = __xuiRadioGroupGetData(pGroup);
	return (pData != NULL) ?
		__xuiRadioGroupRadioAt(pGroup, __xuiRadioGroupReconcileIndex(pGroup, pData)) : NULL;
}

XUI_API int xuiRadioGroupSetOrientation(xui_widget pGroup, int iOrientation)
{
	xui_radio_group_data_t* pData = __xuiRadioGroupGetData(pGroup);
	int iRet;
	if ( (pData == NULL) || ((iOrientation != XUI_RADIO_GROUP_VERTICAL) && (iOrientation != XUI_RADIO_GROUP_HORIZONTAL)) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->iOrientation == iOrientation ) return XUI_OK;
	iRet = xuiWidgetSetLayoutType(pGroup,
		(iOrientation == XUI_RADIO_GROUP_HORIZONTAL) ? XUI_LAYOUT_ROW : XUI_LAYOUT_COLUMN);
	if ( iRet != XUI_OK ) return iRet;
	pData->iOrientation = iOrientation;
	xuiInternalAccessibilityQueue(pGroup, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
	return XUI_OK;
}

XUI_API int xuiRadioGroupGetOrientation(xui_widget pGroup)
{
	xui_radio_group_data_t* pData = __xuiRadioGroupGetData(pGroup);
	return (pData != NULL) ? pData->iOrientation : XUI_RADIO_GROUP_VERTICAL;
}

XUI_API int xuiRadioGroupSetGap(xui_widget pGroup, float fGap)
{
	xui_radio_group_data_t* pData = __xuiRadioGroupGetData(pGroup);
	int iRet;
	if ( (pData == NULL) || !__xuiRadioNonNegativeFloatValid(fGap) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->fGap == fGap ) return XUI_OK;
	iRet = xuiWidgetSetGap(pGroup, fGap);
	if ( iRet != XUI_OK ) return iRet;
	pData->fGap = fGap;
	return XUI_OK;
}

XUI_API float xuiRadioGroupGetGap(xui_widget pGroup)
{
	xui_radio_group_data_t* pData = __xuiRadioGroupGetData(pGroup);
	return (pData != NULL) ? pData->fGap : 0.0f;
}

#endif

#endif
