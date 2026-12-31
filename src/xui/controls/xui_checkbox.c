#include "xui_config.h"
#if XUI_ENABLE_CHECKBOX
#include "xui_internal.h"
#include "xui_box.h"
#include "xui_choice_press.h"
#include "xui_choice_indicator.h"

#include <limits.h>
#include <math.h>
#include <string.h>

#define XUI_CHECKBOX_SURFACE_DEPENDENCY_COUNT	3

typedef struct xui_checkbox_data_t {
	char* sText;
	int iTextCapacity;
	xui_font pFont;
	xui_checkbox_change_proc onChange;
	void* pChangeUser;
	xui_choice_indicator_t tIndicator;
	float fRadius;
	int iCheckState;
	int bAutoThreeState;
	xui_choice_press_t tPress;
	int bUseBuiltinAtlas;
	xui_surface pUncheckedSurface;
	xui_surface pCheckedSurface;
	xui_surface pMixedSurface;
	xui_rect_t tUncheckedSrc;
	xui_rect_t tCheckedSrc;
	xui_rect_t tMixedSrc;
	xui_surface_dependency_t arrSurfaceDependencies[XUI_CHECKBOX_SURFACE_DEPENDENCY_COUNT];
} xui_checkbox_data_t;

/* The enclosing native input/accessibility operation protects all control
 * storage through the full callback return tail. The typed slot is unchanged. */
static void __xuiCheckBoxInvokeOwnedChange(xui_widget widget,xui_checkbox_data_t* data,xui_checkbox_change_proc callback,void* user,int value)
{
    if(!widget->pEventOwners || !widget->pEventOwners->pBindings){callback(widget,value,user);return;}
    xui_callback_snapshot_t snapshot={0};
    if(xuiInternalCallbackSnapshotBeginReported(widget,&data->onChange,&user,&snapshot)!=XUI_OK)return;
    callback(widget,value,user);
    (void)xuiInternalCallbackSnapshotEnd(&snapshot,XUI_OK);
}


static int __xuiCheckBoxFloatValid(float fValue)
{
	return isfinite(fValue) &&
	       fValue >= -XUI_LAYOUT_UNBOUNDED &&
	       fValue <= XUI_LAYOUT_UNBOUNDED;
}

static int __xuiCheckBoxNonNegativeFloatValid(float fValue)
{
	return __xuiCheckBoxFloatValid(fValue) && fValue >= 0.0f;
}

static int __xuiCheckBoxSourceRectValid(xui_rect_t tRect)
{
	return __xuiCheckBoxFloatValid(tRect.fX) &&
	       __xuiCheckBoxFloatValid(tRect.fY) &&
	       __xuiCheckBoxNonNegativeFloatValid(tRect.fW) &&
	       __xuiCheckBoxNonNegativeFloatValid(tRect.fH);
}

static int __xuiCheckBoxRectEqual(xui_rect_t tA, xui_rect_t tB)
{
	return tA.fX == tB.fX && tA.fY == tB.fY &&
	       tA.fW == tB.fW && tA.fH == tB.fH;
}

static int __xuiCheckBoxDescValid(const xui_checkbox_desc_t* pDesc)
{
	return (pDesc == NULL) ||
		(pDesc->iSize >= sizeof(*pDesc) &&
		 __xuiCheckBoxNonNegativeFloatValid(pDesc->fIndicatorSize) &&
		 __xuiCheckBoxNonNegativeFloatValid(pDesc->fGap));
}

static int __xuiCheckBoxTextRequired(const char* sText, int* pRequired)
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

static int __xuiCheckBoxTextSet(xui_checkbox_data_t* pData, const char* sText)
{
	int iRequired;
	int iRet;

	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = __xuiCheckBoxTextRequired(sText, &iRequired);
	if ( iRet != XUI_OK ) return iRet;
	if ( sText == NULL ) sText = "";
	iRet = xuiInternalTextBufferReserve(&pData->sText,
		&pData->iTextCapacity, iRequired);
	if ( iRet != XUI_OK ) return iRet;
	memmove(pData->sText, sText, (size_t)iRequired);
	return XUI_OK;
}

static int __xuiCheckBoxInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser);

static XUI_NOINLINE xui_checkbox_data_t* __xuiCheckBoxGetData(xui_widget pWidget)
{
	return xuiInternalIndicatorData(pWidget, __xuiCheckBoxInit, "checkbox");
}

static int __xuiCheckBoxDataAlive(xui_widget pWidget, const xui_checkbox_data_t* pData)
{
	return (pData != NULL) && (__xuiCheckBoxGetData(pWidget) == pData);
}

static uint32_t __xuiCheckBoxComputeState(xui_widget pWidget, xui_checkbox_data_t* pData)
{
	uint32_t iState = xuiInternalChoiceInputState(pWidget, &pData->tPress);
	if ( pData->iCheckState == XUI_CHECKBOX_CHECK_STATE_CHECKED ) iState |= XUI_CHECKBOX_STATE_CHECKED;
	else if ( pData->iCheckState == XUI_CHECKBOX_CHECK_STATE_MIXED ) iState |= XUI_CHECKBOX_STATE_MIXED;
	return iState;
}

static uint32_t __xuiCheckBoxStateId(uint32_t iState)
{
	return xuiInternalChoiceStateId(iState, XUI_CHECKBOX_STATE_CHECKED | XUI_CHECKBOX_STATE_MIXED);
}

static int __xuiCheckBoxSyncState(xui_widget pWidget, xui_checkbox_data_t* pData)
{
	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return xuiInternalChoiceSetVisualState(pWidget, &pData->tPress,
		__xuiCheckBoxStateId(__xuiCheckBoxComputeState(pWidget, pData)));
}

static int __xuiCheckBoxContentMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	(void)pUser;
	xui_checkbox_data_t* data = __xuiCheckBoxGetData(pWidget);
	if ( !data || !pSize ) return XUI_ERROR_INVALID_ARGUMENT;
	return xuiInternalIndicatorMeasure(pWidget, &data->tIndicator, data->pFont, data->sText, tConstraint, pSize);
}

static int __xuiCheckBoxDrawMark(xui_draw_context draw, xui_rect_t box, uint32_t color, bool mixed)
{
	if ( mixed ) {
		float y = box.fY + box.fH * 0.5f;
		return xuiInternalDrawLine(draw, box.fX + box.fW * 0.25f, y, box.fX + box.fW * 0.75f,
			y, box.fH >= 18.0f ? 2.4f : 2.0f, color);
	}
	float stroke = box.fW >= 18.0f ? 2.4f : 2.0f;
	float x = box.fX + box.fW * 0.43f;
	float y = box.fY + box.fH * 0.70f;
	int result = xuiInternalDrawLine(draw, box.fX + box.fW * 0.26f, box.fY + box.fH * 0.54f,
		x, y, stroke, color);
	if ( result != XUI_OK ) return result;
	return xuiInternalDrawLine(draw, x, y, box.fX + box.fW * 0.76f, box.fY + box.fH * 0.34f, stroke, color);
}

static int __xuiCheckBoxCacheRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	(void)pUser;
	xui_checkbox_data_t* data = __xuiCheckBoxGetData(pWidget);
	if ( !data || !pDraw ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_choice_indicator_t* style = &data->tIndicator;
	xui_rect_t box = xuiInternalIndicatorGeometry(pWidget, style)->tIndicator;
	if ( box.fW <= 0 || box.fH <= 0 ) return XUI_OK;
	uint32_t state = __xuiCheckBoxStateId(iStateId);
	bool mixed = (state & XUI_CHECKBOX_STATE_MIXED) != 0;
	bool checked = (state & XUI_CHECKBOX_STATE_CHECKED) != 0;
	xui_surface surface = mixed ? data->pMixedSurface : checked ? data->pCheckedSurface : data->pUncheckedSurface;
	const char* asset = data->bUseBuiltinAtlas && !mixed ? (checked ? "checkbox_checked" : "checkbox_unchecked") : NULL;
	float radius = 0;
	int result;
	bool drawn = (surface || asset) && xuiInternalIndicatorSurface(pWidget, pDraw, surface,
		mixed ? data->tMixedSrc : checked ? data->tCheckedSrc : data->tUncheckedSrc, asset, box);
	if ( !drawn ) {
		xui_choice_paint_t paint = xuiInternalIndicatorPaint(pWidget, style, state, checked || mixed,
			"checkbox.check.color", "checkbox.check.disabled_color");
		radius = xuiInternalStyleRadius(pWidget, "checkbox.radius", data->fRadius);
		result = xuiInternalDrawBox(pDraw, box, radius, paint.fill, 1.0f, paint.border);
		if ( result != XUI_OK ) return result;
		if ( paint.mark & 0xffu ) {
			result = __xuiCheckBoxDrawMark(pDraw, box, paint.mark, mixed);
			if ( result != XUI_OK ) return result;
		}
	}
	if ( state & XUI_WIDGET_STATE_FOCUS ) {
		uint32_t color = xuiInternalIndicatorColor(pWidget, "choice.focus.color", style->iFocusColor);
		float width = xuiInternalStyleMetricOr(pWidget, "choice.focus.width", 2.0f);
		if ( (color & 0xffu) && width > 0 ) {
			radius = xuiInternalBoxRadius(box, radius);
			result = xuiInternalDrawBox(pDraw, xuiInternalInsetRect(box, -2.0f),
				radius > 0 ? radius + 2.0f : 0, 0, width, color);
			if ( result != XUI_OK ) return result;
		}
	}
	return xuiInternalIndicatorDrawText(pWidget, pDraw, style, data->pFont, data->sText, state);
}

static void __xuiCheckBoxNotify(xui_widget pWidget, xui_checkbox_data_t* pData)
{
	xui_checkbox_change_proc onChange;
	void* pUser;
	int iCheckState;

	onChange = pData->onChange;
	pUser = pData->pChangeUser;
	iCheckState = pData->iCheckState;
	if ( onChange != NULL ) __xuiCheckBoxInvokeOwnedChange(pWidget,pData,onChange,pUser,iCheckState);
}

static int __xuiCheckBoxSetCheckStateInternal(xui_widget pWidget, xui_checkbox_data_t* pData, int iCheckState, int bNotify)
{
	int iOldCheckState;
	int iRet;

	if ( iCheckState < XUI_CHECKBOX_CHECK_STATE_UNCHECKED ||
	     iCheckState > XUI_CHECKBOX_CHECK_STATE_MIXED ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iCheckState == iCheckState ) return XUI_OK;
	iOldCheckState = pData->iCheckState;
	pData->iCheckState = iCheckState;
	iRet = __xuiCheckBoxSyncState(pWidget, pData);
	if ( iRet != XUI_OK ) {
		pData->iCheckState = iOldCheckState;
		(void)__xuiCheckBoxSyncState(pWidget, pData);
		return iRet;
	}
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
	if ( bNotify ) {
		__xuiCheckBoxNotify(pWidget, pData);
		if ( !__xuiCheckBoxDataAlive(pWidget, pData) ) return XUI_OK;
	}
	return XUI_OK;
}

static int __xuiCheckBoxNextCheckState(const xui_checkbox_data_t* pData)
{
	if ( pData->bAutoThreeState ) {
		return (pData->iCheckState + 1) % 3;
	}
	return pData->iCheckState == XUI_CHECKBOX_CHECK_STATE_CHECKED ?
		XUI_CHECKBOX_CHECK_STATE_UNCHECKED : XUI_CHECKBOX_CHECK_STATE_CHECKED;
}

static void __xuiCheckBoxDefaultAction(xui_widget pWidget, void* pUser)
{
	xui_checkbox_data_t* pData;

	(void)pUser;
	pData = __xuiCheckBoxGetData(pWidget);
	if ( pData == NULL || !xuiWidgetGetEffectiveEnabled(pWidget) ||
	     !xuiWidgetGetEffectiveVisible(pWidget) ) {
		return;
	}
	(void)__xuiCheckBoxSetCheckStateInternal(pWidget, pData, __xuiCheckBoxNextCheckState(pData), 1);
}

static int __xuiCheckBoxEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	(void)pUser;
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	if ( !pData || !pEvent ) return XUI_ERROR_INVALID_ARGUMENT;

	bool bSync, bActivate;
	int iResult = xuiInternalChoicePressEvent(pWidget, pEvent, &pData->tPress,
		XUI_CHOICE_TOGGLE, &bSync, &bActivate);
	if ( bSync ) {
		if ( pEvent->iType == XUI_EVENT_POINTER_UP && !__xuiCheckBoxDataAlive(pWidget, pData) ) return iResult;
		int iRet = __xuiCheckBoxSyncState(pWidget, pData);
		if ( iRet != XUI_OK ) {
			if ( pEvent->iType == XUI_EVENT_POINTER_DOWN )
				(void)xuiInternalPointerPressCancel(xuiWidgetGetContext(pWidget), pWidget, &pData->tPress.tPointer);
			return iRet;
		}
	}
	if ( bActivate ) {
		int iRet = __xuiCheckBoxSetCheckStateInternal(pWidget, pData, __xuiCheckBoxNextCheckState(pData), 1);
		if ( iRet != XUI_OK ) return iRet;
	}
	return iResult;
}

static void __xuiCheckBoxDefaultLayout(xui_layout_t* pLayout)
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

static void __xuiCheckBoxDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE | XUI_CACHE_UPDATE_ALL_STATES;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static int __xuiCheckBoxInitCacheStates(xui_widget pWidget)
{
	static const uint32_t arrState[] = {
		0,
		XUI_WIDGET_STATE_HOVER,
		XUI_WIDGET_STATE_ACTIVE,
		XUI_WIDGET_STATE_FOCUS,
		XUI_WIDGET_STATE_DISABLED,
		XUI_CHECKBOX_STATE_CHECKED,
		XUI_CHECKBOX_STATE_CHECKED | XUI_WIDGET_STATE_HOVER,
		XUI_CHECKBOX_STATE_CHECKED | XUI_WIDGET_STATE_ACTIVE,
		XUI_CHECKBOX_STATE_CHECKED | XUI_WIDGET_STATE_FOCUS,
		XUI_CHECKBOX_STATE_CHECKED | XUI_WIDGET_STATE_DISABLED,
		XUI_CHECKBOX_STATE_MIXED,
		XUI_CHECKBOX_STATE_MIXED | XUI_WIDGET_STATE_HOVER,
		XUI_CHECKBOX_STATE_MIXED | XUI_WIDGET_STATE_ACTIVE,
		XUI_CHECKBOX_STATE_MIXED | XUI_WIDGET_STATE_FOCUS,
		XUI_CHECKBOX_STATE_MIXED | XUI_WIDGET_STATE_DISABLED
	};
	return xuiInternalWidgetInitCacheStates(pWidget, arrState, (int)(sizeof(arrState) / sizeof(arrState[0])));
}

static int __xuiCheckBoxInitEvents(xui_widget pWidget)
{
	int iRet;

	iRet = xuiWidgetSetDefaultAction(pWidget, __xuiCheckBoxDefaultAction, NULL);
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetInitPressEvents(pWidget, __xuiCheckBoxEvent, XUI_EVENT_KEY_UP);
	return iRet;
}

static int __xuiCheckBoxInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_checkbox_data_t* pData;
	const xui_checkbox_desc_t* pDesc;
	xui_thickness_t tPadding;
	int iRet;

	(void)pUser;
	pData = (xui_checkbox_data_t*)pTypeData;
	pDesc = (const xui_checkbox_desc_t*)pCreateData;
	if ( (pWidget == NULL) || (pData == NULL) || !__xuiCheckBoxDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData->pFont = (pDesc != NULL) ? pDesc->pFont : NULL;
	xuiInternalIndicatorInit(&pData->tIndicator, pDesc ? pDesc->iTextColor : 0,
		pDesc ? pDesc->iDisabledTextColor : 0, pDesc ? pDesc->iTextFlags : 0,
		pDesc ? pDesc->fIndicatorSize : 0, pDesc ? pDesc->fGap : 0);
	pData->iCheckState = (pDesc != NULL && pDesc->bChecked) ?
		XUI_CHECKBOX_CHECK_STATE_CHECKED : XUI_CHECKBOX_CHECK_STATE_UNCHECKED;
	pData->bUseBuiltinAtlas = (pDesc != NULL) ? (pDesc->bUseBuiltinAtlas != 0) : 0;
	iRet = __xuiCheckBoxTextSet(pData, (pDesc != NULL) ? pDesc->sText : "");
	if ( iRet != XUI_OK ) {
		goto failed;
	}
	tPadding = (xui_thickness_t){4.0f, 3.0f, 4.0f, 3.0f};
	iRet = xuiWidgetSetPadding(pWidget, tPadding);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetFocusable(pWidget, 1);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pWidget, 1);
	if ( iRet != XUI_OK ) goto failed;
	iRet = __xuiCheckBoxInitCacheStates(pWidget);
	if ( iRet != XUI_OK ) {
		goto failed;
	}
	iRet = __xuiCheckBoxInitEvents(pWidget);
	if ( iRet != XUI_OK ) {
		goto failed;
	}
	iRet = __xuiCheckBoxSyncState(pWidget, pData);
	if ( iRet == XUI_OK ) return XUI_OK;

failed:
	/* A failed init stage still owns its partial text. Widget cache/events
	 * belong to the completed base stage; Font remains borrowed here. */
	xrtFree(pData->sText);
	pData->sText = NULL;
	pData->iTextCapacity = 0;
	return iRet;
}

static void __xuiCheckBoxDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_checkbox_data_t* pData;

	(void)pUser;
	pData = (xui_checkbox_data_t*)pTypeData;
	if ( pData == NULL ) {
		return;
	}
	(void)xuiInternalPointerPressCancel(xuiWidgetGetContext(pWidget), pWidget,
		&pData->tPress.tPointer);
	if ( pData->sText != NULL ) {
		xrtFree(pData->sText);
	}
	memset(pData, 0, sizeof(*pData));
}

static void __xuiCheckBoxRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
	static const xui_control_style_t properties[] = {
		{"checkbox.radius", XUI_STYLE_VALUE_FLOAT, XUI_STYLE_DIRTY_PAINT, 0},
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
		{"checkbox.check.color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, 0},
		{"checkbox.check.disabled_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, 0},
		{"choice.focus.width", XUI_STYLE_VALUE_FLOAT, XUI_STYLE_DIRTY_PAINT, 0},
		{"text.color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, XUI_STYLE_PROPERTY_INHERITED},
		{"text.disabled_color", XUI_STYLE_VALUE_COLOR, XUI_STYLE_DIRTY_PAINT, XUI_STYLE_PROPERTY_INHERITED},
		{"text.flags", XUI_STYLE_VALUE_INT, XUI_STYLE_DIRTY_LAYOUT, XUI_STYLE_PROPERTY_INHERITED},
		{"font.name", XUI_STYLE_VALUE_STRING, XUI_STYLE_DIRTY_LAYOUT, XUI_STYLE_PROPERTY_INHERITED},
	};
	xuiInternalRegisterControlStyles(pContext, pType, properties, sizeof(properties) / sizeof(properties[0]));
}

static int __xuiCheckBoxPreparePaint(xui_widget pWidget)
{
	xui_checkbox_data_t* pData;
	int bChanged;

	pData = __xuiCheckBoxGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bChanged = xuiInternalSurfaceDependencySync(pData->pUncheckedSurface,
		pData->arrSurfaceDependencies, 0);
	bChanged |= xuiInternalSurfaceDependencySync(pData->pCheckedSurface,
		pData->arrSurfaceDependencies, 1);
	bChanged |= xuiInternalSurfaceDependencySync(pData->pMixedSurface,
		pData->arrSurfaceDependencies, 2);
	return bChanged ? xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER) : XUI_OK;
}

static int __xuiCheckBoxAccessibleNode(xui_widget pWidget, xui_accessible_node_t* pNode)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	if ( (pData == NULL) || (pNode == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pNode->iRole = XUI_ACCESSIBLE_ROLE_CHECKBOX;
	pNode->sName = xuiWidgetGetAccessibleName(pWidget) != NULL ?
		xuiWidgetGetAccessibleName(pWidget) : pData->sText;
	pNode->sDescription = xuiWidgetGetAccessibleDescription(pWidget);
	pNode->sValue = pData->iCheckState == XUI_CHECKBOX_CHECK_STATE_MIXED ? "mixed" :
		(pData->iCheckState == XUI_CHECKBOX_CHECK_STATE_CHECKED ? "true" : "false");
	if ( pData->iCheckState == XUI_CHECKBOX_CHECK_STATE_CHECKED ) {
		pNode->iState |= XUI_ACCESSIBLE_STATE_CHECKED;
	} else if ( pData->iCheckState == XUI_CHECKBOX_CHECK_STATE_MIXED ) {
		pNode->iState |= XUI_ACCESSIBLE_STATE_MIXED;
	}
	pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE) |
		XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_TOGGLE);
	return XUI_OK;
}

static const xui_internal_accessibility_adapter_t g_xuiCheckBoxAccessible = {.getNode = __xuiCheckBoxAccessibleNode, .performAction = NULL};

XUI_API xui_widget_type xuiCheckBoxGetType(xui_context pContext)
{
	xui_widget_type_desc_t tDesc;
	xui_widget_type pType;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) {
		return NULL;
	}
	pType = xuiWidgetFindType(pContext, "checkbox");
	if ( pType != NULL ) {
		__xuiCheckBoxRegisterStyleProperties(pContext, pType);
		pType->onPreparePaint = __xuiCheckBoxPreparePaint;
		pType->pAccessibleAdapter = &g_xuiCheckBoxAccessible;
	return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "checkbox";
	tDesc.pParent = xuiWidgetGetBaseType();
	/* External image generations can change while this subtree is clean. */
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY |
		XUI_WIDGET_TYPE_PREPARE_FRAME_DEPENDENT;
	tDesc.iTypeDataSize = sizeof(xui_checkbox_data_t);
	tDesc.onInit = __xuiCheckBoxInit;
	tDesc.onDestroy = __xuiCheckBoxDestroy;
	tDesc.onContentMeasure = __xuiCheckBoxContentMeasure;
	tDesc.onCacheRender = __xuiCheckBoxCacheRender;
	__xuiCheckBoxDefaultLayout(&tDesc.tLayout);
	__xuiCheckBoxDefaultCachePolicy(&tDesc.tCachePolicy);
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) {
		return NULL;
	}
	__xuiCheckBoxRegisterStyleProperties(pContext, pType);
	pType->onPreparePaint = __xuiCheckBoxPreparePaint;
	pType->bCachedInputStates = true;
	pType->pAccessibleAdapter = &g_xuiCheckBoxAccessible;
	    static const size_t fontOffsets[]={offsetof(xui_checkbox_data_t,pFont)};
    pType->pFontOffsets=fontOffsets;pType->iFontSlotCount=sizeof(fontOffsets)/sizeof(fontOffsets[0]);
	pType->iDefaultFontSlot = 1;

	    static const size_t surfaceOffsets[]={offsetof(xui_checkbox_data_t,pUncheckedSurface),offsetof(xui_checkbox_data_t,pCheckedSurface),offsetof(xui_checkbox_data_t,pMixedSurface)};
    pType->pSurfaceOffsets=surfaceOffsets;pType->iSurfaceSlotCount=sizeof(surfaceOffsets)/sizeof(surfaceOffsets[0]);
    return pType;
}

static int __xuiCheckBoxCreateWithOwner(xui_context pContext, xui_widget* ppWidget, const xui_checkbox_desc_t* pDesc,xui_widget pNativeOwner)
{
	xui_widget_type pType;

	if ( ppWidget == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppWidget = NULL;
	if ( !xuiInternalContextIsValid(pContext) || !__xuiCheckBoxDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pType = xuiCheckBoxGetType(pContext);
	if ( pType == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	return (pNativeOwner ? xuiInternalWidgetCreatePart(pNativeOwner,pType,ppWidget,pDesc) : xuiWidgetCreateTyped(pContext,pType,ppWidget,pDesc));
}

XUI_API int xuiCheckBoxCreate(xui_context pContext, xui_widget* ppWidget, const xui_checkbox_desc_t* pDesc)
{return __xuiCheckBoxCreateWithOwner(pContext,ppWidget,pDesc,NULL);}
int xuiInternalCheckBoxCreatePart(xui_widget pOwner,xui_widget* ppWidget,const xui_checkbox_desc_t* pDesc)
{
    if(ppWidget)*ppWidget=NULL;
    if(!xuiInternalWidgetIsValid(pOwner) || !ppWidget)return XUI_ERROR_INVALID_ARGUMENT;
    xui_context context=xuiWidgetGetContext(pOwner);
    xuiInternalOperationEnter(context);
    int status=__xuiCheckBoxCreateWithOwner(context,ppWidget,pDesc,pOwner);
    xuiInternalOperationLeave(context);
    return status;
}


XUI_API int xuiCheckBoxSetChangeOwned(xui_widget pWidget,xui_checkbox_change_proc onChange,void* pUser,const xui_callback_owner_t* pOwner)
{
    xui_checkbox_data_t* pData=__xuiCheckBoxGetData(pWidget);
    if(!pData)return XUI_ERROR_INVALID_ARGUMENT;
    xui_callback_update_t update={0};
    int result=xuiInternalCallbackUpdateBegin(pWidget,&pData->onChange,onChange!=NULL,pUser,pOwner,&update);
    if(result!=XUI_OK)return result;
    pData->onChange=onChange;pData->pChangeUser=pUser;
    xuiInternalCallbackUpdatePublish(&update);
    return xuiInternalCallbackUpdateEnd(&update,XUI_OK);
}

XUI_API int xuiCheckBoxSetChange(xui_widget pWidget, xui_checkbox_change_proc onChange, void* pUser)
{
	xui_checkbox_data_t* pData;

	pData = __xuiCheckBoxGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
    if(xuiInternalCallbackSlotOwned(pWidget,&pData->onChange))return xuiCheckBoxSetChangeOwned(pWidget,onChange,pUser,NULL);
	pData->onChange = onChange;
	pData->pChangeUser = pUser;
	return XUI_OK;
}

XUI_API int xuiCheckBoxSetText(xui_widget pWidget, const char* sText)
{
	xui_checkbox_data_t* pData;
	int iRequired;
	int iRet;

	pData = __xuiCheckBoxGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( sText == NULL ) sText = "";
	if ( pData->sText != NULL && strcmp(pData->sText, sText) == 0 ) return XUI_OK;
	iRet = __xuiCheckBoxTextRequired(sText, &iRequired);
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

XUI_API const char* xuiCheckBoxGetText(xui_widget pWidget)
{
	xui_checkbox_data_t* pData;

	pData = __xuiCheckBoxGetData(pWidget);
	return (pData != NULL && pData->sText != NULL) ? pData->sText : "";
}

XUI_API int xuiCheckBoxSetFont(xui_widget pWidget, xui_font pFont)
{
	xui_checkbox_data_t* pData;
	int iRet;

	pData = __xuiCheckBoxGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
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

XUI_API xui_font xuiCheckBoxGetFont(xui_widget pWidget)
{
	xui_checkbox_data_t* pData;

	pData = __xuiCheckBoxGetData(pWidget);
	if ( pData == NULL ) return NULL;
	return pData->pFont != NULL ? pData->pFont : xuiGetDefaultFont(xuiWidgetGetContext(pWidget));
}

XUI_API int xuiCheckBoxSetTextFlags(xui_widget pWidget, uint32_t iTextFlags)
{
	xui_checkbox_data_t* pData;
	uint32_t iDirtyFlags;
	int iRet;

	pData = __xuiCheckBoxGetData(pWidget);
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

XUI_API uint32_t xuiCheckBoxGetTextFlags(xui_widget pWidget)
{
	xui_checkbox_data_t* pData;

	pData = __xuiCheckBoxGetData(pWidget);
	return (pData != NULL) ? pData->tIndicator.iTextFlags : 0;
}

XUI_API int xuiCheckBoxSetChecked(xui_widget pWidget, int bChecked)
{
	xui_checkbox_data_t* pData;

	pData = __xuiCheckBoxGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return __xuiCheckBoxSetCheckStateInternal(pWidget, pData,
		bChecked ? XUI_CHECKBOX_CHECK_STATE_CHECKED : XUI_CHECKBOX_CHECK_STATE_UNCHECKED, 0);
}

XUI_API int xuiCheckBoxGetChecked(xui_widget pWidget)
{
	xui_checkbox_data_t* pData;

	pData = __xuiCheckBoxGetData(pWidget);
	return (pData != NULL) ?
		(pData->iCheckState == XUI_CHECKBOX_CHECK_STATE_CHECKED) : 0;
}

XUI_API int xuiCheckBoxSetCheckState(xui_widget pWidget, int iCheckState)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiCheckBoxSetCheckStateInternal(pWidget, pData, iCheckState, 0);
}

XUI_API int xuiCheckBoxGetCheckState(xui_widget pWidget)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	return (pData != NULL) ? pData->iCheckState : XUI_CHECKBOX_CHECK_STATE_UNCHECKED;
}

XUI_API int xuiCheckBoxSetAutoThreeState(xui_widget pWidget, int bEnable)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bEnable = (bEnable != 0);
	if ( pData->bAutoThreeState == bEnable ) return XUI_OK;
	pData->bAutoThreeState = bEnable;
	return XUI_OK;
}

XUI_API int xuiCheckBoxGetAutoThreeState(xui_widget pWidget)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	return (pData != NULL) ? pData->bAutoThreeState : 0;
}

XUI_API int xuiCheckBoxSetTextColor(xui_widget pWidget, uint32_t iColor)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->tIndicator.iTextColor == iColor ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->tIndicator.iTextColor = iColor;
	return XUI_OK;
}

XUI_API uint32_t xuiCheckBoxGetTextColor(xui_widget pWidget)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	return (pData != NULL) ? pData->tIndicator.iTextColor : 0;
}

XUI_API int xuiCheckBoxSetDisabledTextColor(xui_widget pWidget, uint32_t iColor)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->tIndicator.iDisabledTextColor == iColor ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->tIndicator.iDisabledTextColor = iColor;
	return XUI_OK;
}

XUI_API uint32_t xuiCheckBoxGetDisabledTextColor(xui_widget pWidget)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	return (pData != NULL) ? pData->tIndicator.iDisabledTextColor : 0;
}

XUI_API int xuiCheckBoxSetIndicatorSize(xui_widget pWidget, float fSize)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || !__xuiCheckBoxNonNegativeFloatValid(fSize) ||
	     (fSize <= 0.0f) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->tIndicator.fIndicatorSize == fSize ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->tIndicator.fIndicatorSize = fSize;
	return XUI_OK;
}

XUI_API float xuiCheckBoxGetIndicatorSize(xui_widget pWidget)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	return (pData != NULL) ? pData->tIndicator.fIndicatorSize : 0.0f;
}

XUI_API int xuiCheckBoxSetGap(xui_widget pWidget, float fGap)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || !__xuiCheckBoxNonNegativeFloatValid(fGap) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->tIndicator.fGap == fGap ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->tIndicator.fGap = fGap;
	return XUI_OK;
}

XUI_API float xuiCheckBoxGetGap(xui_widget pWidget)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	return (pData != NULL) ? pData->tIndicator.fGap : 0.0f;
}

XUI_API int xuiCheckBoxSetRadius(xui_widget pWidget, float fRadius)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	return xuiInternalSetRadius(pWidget, pData ? &pData->fRadius : NULL, fRadius);
}

XUI_API float xuiCheckBoxGetRadius(xui_widget pWidget)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	return pData ? pData->fRadius : 0.0f;
}

XUI_API int xuiCheckBoxSetColors(xui_widget pWidget, uint32_t iAccent, uint32_t iBorder, uint32_t iHoverBorder, uint32_t iFocus)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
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

XUI_API int xuiCheckBoxGetColors(xui_widget pWidget, uint32_t* pAccent, uint32_t* pBorder, uint32_t* pHoverBorder, uint32_t* pFocus)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pAccent != NULL ) *pAccent = pData->tIndicator.iAccentColor;
	if ( pBorder != NULL ) *pBorder = pData->tIndicator.iBorderColor;
	if ( pHoverBorder != NULL ) *pHoverBorder = pData->tIndicator.iBorderHoverColor;
	if ( pFocus != NULL ) *pFocus = pData->tIndicator.iFocusColor;
	return XUI_OK;
}

XUI_API int xuiCheckBoxSetIndicatorSurface(xui_widget pWidget, xui_surface pUncheckedSurface, xui_rect_t tUncheckedSrc, xui_surface pCheckedSurface, xui_rect_t tCheckedSrc)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	int iRet;
	if ( pData == NULL || !__xuiCheckBoxSourceRectValid(tUncheckedSrc) ||
	     !__xuiCheckBoxSourceRectValid(tCheckedSrc) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->pUncheckedSurface == pUncheckedSurface && pData->pCheckedSurface == pCheckedSurface &&
	     __xuiCheckBoxRectEqual(pData->tUncheckedSrc, tUncheckedSrc) &&
	     __xuiCheckBoxRectEqual(pData->tCheckedSrc, tCheckedSrc) ) return XUI_OK;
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

XUI_API int xuiCheckBoxGetIndicatorSurface(xui_widget pWidget, xui_surface* ppUncheckedSurface, xui_rect_t* pUncheckedSrc, xui_surface* ppCheckedSurface, xui_rect_t* pCheckedSrc)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( ppUncheckedSurface != NULL ) *ppUncheckedSurface = pData->pUncheckedSurface;
	if ( pUncheckedSrc != NULL ) *pUncheckedSrc = pData->tUncheckedSrc;
	if ( ppCheckedSurface != NULL ) *ppCheckedSurface = pData->pCheckedSurface;
	if ( pCheckedSrc != NULL ) *pCheckedSrc = pData->tCheckedSrc;
	return XUI_OK;
}

XUI_API int xuiCheckBoxSetMixedIndicatorSurface(xui_widget pWidget, xui_surface pSurface, xui_rect_t tSrc)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	int iRet;
	if ( pData == NULL || !__xuiCheckBoxSourceRectValid(tSrc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->pMixedSurface == pSurface &&
	     __xuiCheckBoxRectEqual(pData->tMixedSrc, tSrc) ) return XUI_OK;
    xui_surface_slot_update_t surfaceUpdate={.widget=pWidget};
    iRet=xuiInternalSurfaceSlotPrepare(pWidget->pContext,&pData->pMixedSurface,pSurface,pWidget->bTypeInitialized!=0,false,&surfaceUpdate);
    if(iRet!=XUI_OK)return iRet;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return xuiInternalSurfaceSlotEnd(&surfaceUpdate,true,iRet);
    iRet=xuiInternalSurfaceSlotPublish(&surfaceUpdate);
    if(iRet!=XUI_OK)return xuiInternalSurfaceSlotEnd(&surfaceUpdate,true,iRet);
	pData->tMixedSrc = tSrc;
	return xuiInternalSurfaceSlotEnd(&surfaceUpdate,true,XUI_OK);
}

XUI_API int xuiCheckBoxGetMixedIndicatorSurface(xui_widget pWidget, xui_surface* ppSurface, xui_rect_t* pSrc)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( ppSurface != NULL ) *ppSurface = pData->pMixedSurface;
	if ( pSrc != NULL ) *pSrc = pData->tMixedSrc;
	return XUI_OK;
}

XUI_API int xuiCheckBoxUseBuiltinAtlas(xui_widget pWidget, int bEnable)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bEnable = (bEnable != 0);
	if ( pData->bUseBuiltinAtlas == bEnable ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->bUseBuiltinAtlas = bEnable;
	return XUI_OK;
}

XUI_API int xuiCheckBoxGetUseBuiltinAtlas(xui_widget pWidget)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	return (pData != NULL) ? pData->bUseBuiltinAtlas : 0;
}

XUI_API xui_rect_t xuiCheckBoxGetIndicatorRect(xui_widget pWidget)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	return pData ? xuiInternalIndicatorGeometry(pWidget, &pData->tIndicator)->tIndicator : (xui_rect_t){0};
}

XUI_API xui_rect_t xuiCheckBoxGetTextRect(xui_widget pWidget)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	return pData ? xuiInternalIndicatorGeometry(pWidget, &pData->tIndicator)->tText : (xui_rect_t){0};
}

XUI_API uint32_t xuiCheckBoxGetState(xui_widget pWidget)
{
	xui_checkbox_data_t* pData = __xuiCheckBoxGetData(pWidget);
	return (pData != NULL) ? __xuiCheckBoxComputeState(pWidget, pData) : 0;
}

#endif
