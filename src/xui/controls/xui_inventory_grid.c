#include "xui_config.h"
#if XUI_ENABLE_INVENTORY_GRID
#include "xui_internal.h"
#include "xui_native_accessibility_internal.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define XUI_INVENTORY_DEFAULT_SLOT_SIZE 48.0f
#define XUI_INVENTORY_DEFAULT_COLUMNS 8
#define XUI_INVENTORY_DEFAULT_VISIBLE_ROWS 4
#define XUI_INVENTORY_COOLDOWN_RADIAL_SEGMENTS 28
#define XUI_INVENTORY_TOOLTIP_TEXT_CAPACITY 256
#define XUI_INVENTORY_TOOLTIP_META_CAPACITY 128
#define XUI_INVENTORY_PI 3.14159265358979323846f

#define XUI_INVENTORY_STATE_HOVER 0x00010000u
#define XUI_INVENTORY_STATE_ACTIVE 0x00020000u
#define XUI_INVENTORY_STATE_SELECTED 0x00040000u
#define XUI_INVENTORY_STATE_CURRENT 0x00080000u
#define XUI_INVENTORY_STATE_DRAG_SOURCE 0x00100000u
#define XUI_INVENTORY_STATE_DROP_TARGET 0x00200000u

typedef struct xui_inventory_slot_painter_t {
	int iSlot;
	xui_inventory_animation_layer_proc onRender;
	void* pUser;
	xui_callback_record_t* pOwner;
} xui_inventory_slot_painter_t;

typedef struct xui_inventory_grid_data_t {
	xui_inventory_slot_t* arrSlots;
	xui_surface_dependency_t* arrIconDependencies;
	xui_inventory_slot_painter_t* arrSlotPainters;
	size_t iSlotPainterCount;
	size_t iSlotPainterCapacity;
	xui_font pFont;
	xui_scroll_model_t tScroll;
	xui_inventory_grid_layout_t tLayout;
	xui_inventory_grid_colors_t tColors;
	xui_inventory_gamepad_profile_t tGamepadProfile;
	xui_inventory_select_proc onSelect;
	void* pSelectUser;
	xui_inventory_activate_proc onActivate;
	void* pActivateUser;
	xui_inventory_context_proc onContext;
	void* pContextUser;
	xui_inventory_drag_proc onDrag;
	void* pDragUser;
	xui_inventory_drop_proc onDrop;
	void* pDropUser;
	xui_inventory_split_proc onSplit;
	void* pSplitUser;
	xui_inventory_tooltip_proc onTooltip;
	xui_inventory_tooltip_owned_proc onTooltipOwned;
	void* pTooltipUser;
	uint64_t iTooltipRevision;
	xui_inventory_slot_render_proc onRenderSlot;
	void* pRenderSlotUser;
	xui_inventory_animation_render_proc onRenderAnimation;
	xui_inventory_animation_layer_proc onRenderAnimationOwned;
	void* pRenderAnimationUser;
	uint64_t iPaintRevision;
	xui_widget pSplitPopup;
	xui_widget pSplitTitle;
	xui_widget pSplitInput;
	xui_widget pSplitOk;
	xui_widget pSplitCancel;
	int iSlotCount;
	bool bOwnIcons;
	int iCurrent;
	int iHoverSlot;
	int iActiveSlot;
	int iAnchorSlot;
	int iDragSource;
	int iDropTarget;
	int iDropMode;
	int iChangeCount;
	int iSelectCount;
	int iActivateCount;
	int iContextCount;
	int iDragCount;
	int iDropCount;
	int iSplitSlot;
	uint64_t iSplitRevision;
	bool bSplitCommitting;
	int iSplitMin;
	int iSplitMax;
	int iSplitCount;
	int iSplitCommitCount;
	int bTooltipVisible;
	int iTooltipSlot;
	uint32_t iChromeStyleVersion;
	int iResolvedColumns;
	int iResolvedRows;
	xui_inventory_visible_range_t tLastPaintRange;
	int iLastPaintSlotCount;
	float fContentWidth;
	float fContentHeight;
	float fPressX;
	float fPressY;
	float fDragX;
	float fDragY;
	uint64_t iActivePointerId;
	int iActivePointerType;
	char sTooltipTitle[XUI_INVENTORY_GRID_TEXT_CAPACITY];
	char sTooltipText[XUI_INVENTORY_TOOLTIP_TEXT_CAPACITY];
	char sTooltipMeta[XUI_INVENTORY_TOOLTIP_META_CAPACITY];
	char sAccessibleName[XUI_INVENTORY_GRID_TEXT_CAPACITY];
	char sAccessibleValue[64];
	int bPointerDown;
	int bDragging;
} xui_inventory_grid_data_t;

typedef struct xui_inventory_grid_style_t {
	xui_font pFont;
	xui_inventory_grid_layout_t tLayout;
	xui_inventory_grid_colors_t tColors;
} xui_inventory_grid_style_t;

typedef struct xui_inventory_sort_context_t {
	xui_widget pWidget;
	const xui_inventory_slot_t* arrSlots;
	int iSlotCount;
	int iSortMode;
	uint32_t iFlags;
	xui_inventory_compare_proc onCompare;
	void* pCompareUser;
	int bAborted;
} xui_inventory_sort_context_t;

struct xui_inventory_indices_t {
	xatomic32 iReferences;
	size_t iCount;
	int arrSlots[];
};

static xui_inventory_indices __xuiInventoryIndicesCreate(size_t iCount)
{
	if ( iCount > (SIZE_MAX - sizeof(struct xui_inventory_indices_t)) / sizeof(int) ) return NULL;
	xui_inventory_indices pIndices = xrtMalloc(sizeof(*pIndices) + iCount * sizeof(int));
	if ( pIndices != NULL ) {
		xrtAtomic32Store(&pIndices->iReferences, 1, XMEMORY_RELAXED);
		pIndices->iCount = iCount;
	}
	return pIndices;
}

XUI_API int xuiInventoryIndicesAddRef(xui_inventory_indices pIndices)
{
	if ( pIndices == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	uint32_t iRefs = xrtAtomic32Load(&pIndices->iReferences, XMEMORY_RELAXED);
	do {
		if ( iRefs == 0 || iRefs == UINT32_MAX ) return XUI_ERROR_INVALID_STATE;
	} while ( !xrtAtomic32CompareExchange(&pIndices->iReferences, &iRefs, iRefs + 1,
		XMEMORY_RELAXED, XMEMORY_RELAXED) );
	return XUI_OK;
}

XUI_API void xuiInventoryIndicesRelease(xui_inventory_indices pIndices)
{
	if ( pIndices != NULL && xrtAtomic32FetchSub(&pIndices->iReferences, 1, XMEMORY_ACQ_REL) == 1 )
		xrtFree(pIndices);
}

XUI_API int xuiInventoryIndicesGet(xui_inventory_indices pIndices, const int** ppSlots, size_t* pCount)
{
	if ( pIndices == NULL || ppSlots == NULL || pCount == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*pCount = pIndices->iCount;
	*ppSlots = pIndices->iCount != 0 ? pIndices->arrSlots : NULL;
	return XUI_OK;
}

static int __xuiInventoryAlpha(uint32_t iColor)
{
	return (int)(iColor & 0xffu);
}

static float __xuiInventoryMaxFloat(float fA, float fB)
{
	return (fA > fB) ? fA : fB;
}

static float __xuiInventoryMinFloat(float fA, float fB)
{
	return (fA < fB) ? fA : fB;
}

static float __xuiInventoryClampFloat(float fValue, float fMin, float fMax)
{
	if ( fValue < fMin ) return fMin;
	if ( fValue > fMax ) return fMax;
	return fValue;
}

static int __xuiInventoryClampInt(int iValue, int iMin, int iMax)
{
	if ( iValue < iMin ) return iMin;
	if ( iValue > iMax ) return iMax;
	return iValue;
}

static int __xuiInventoryMinInt(int iA, int iB)
{
	return (iA < iB) ? iA : iB;
}

static void __xuiInventoryIncrementCounter(int* pValue)
{
	if ( (pValue != NULL) && (*pValue < INT_MAX) ) {
		(*pValue)++;
	}
}

static int __xuiInventoryFloatValid(float fValue)
{
	return (fValue == fValue) && (fValue >= 0.0f) && (fValue <= XUI_LAYOUT_UNBOUNDED);
}

static int __xuiInventoryFloatFinite(float fValue)
{
	return (fValue == fValue) && (fValue >= -XUI_LAYOUT_UNBOUNDED) && (fValue <= XUI_LAYOUT_UNBOUNDED);
}

static int __xuiInventoryRectValid(xui_rect_t tRect)
{
	return __xuiInventoryFloatFinite(tRect.fX) &&
	       __xuiInventoryFloatFinite(tRect.fY) &&
	       __xuiInventoryFloatValid(tRect.fW) &&
	       __xuiInventoryFloatValid(tRect.fH);
}

static int __xuiInventoryRectEqual(xui_rect_t tA, xui_rect_t tB)
{
	return (tA.fX == tB.fX) && (tA.fY == tB.fY) &&
	       (tA.fW == tB.fW) && (tA.fH == tB.fH);
}

static int __xuiInventoryLayoutEqual(const xui_inventory_grid_layout_t* pA, const xui_inventory_grid_layout_t* pB)
{
	return (pA != NULL) && (pB != NULL) &&
	       (pA->iColumns == pB->iColumns) &&
	       (pA->iSelectionMode == pB->iSelectionMode) &&
	       (pA->fSlotSize == pB->fSlotSize) &&
	       (pA->fSlotGap == pB->fSlotGap) &&
	       (pA->fPadding == pB->fPadding) &&
	       (pA->fIconPadding == pB->fIconPadding) &&
	       (pA->fBorderWidth == pB->fBorderWidth) &&
	       (pA->fWheelStep == pB->fWheelStep) &&
	       (pA->fDragThreshold == pB->fDragThreshold);
}

static int __xuiInventoryLayoutGeometryEqual(const xui_inventory_grid_layout_t* pA,
	const xui_inventory_grid_layout_t* pB)
{
	return (pA != NULL) && (pB != NULL) &&
	       (pA->iColumns == pB->iColumns) &&
	       (pA->fSlotSize == pB->fSlotSize) &&
	       (pA->fSlotGap == pB->fSlotGap) &&
	       (pA->fPadding == pB->fPadding);
}

static int __xuiInventoryColorsEqual(const xui_inventory_grid_colors_t* pA, const xui_inventory_grid_colors_t* pB)
{
	return (pA != NULL) && (pB != NULL) &&
	       (memcmp((const char*)pA + sizeof(pA->iSize),
	               (const char*)pB + sizeof(pB->iSize),
	               sizeof(*pA) - sizeof(pA->iSize)) == 0);
}

static int __xuiInventorySlotValid(const xui_inventory_slot_t* pSlot)
{
	if ( pSlot == NULL ) return 1;
	if ( (pSlot->iSize != 0u) && (pSlot->iSize < sizeof(*pSlot)) ) return 0;
	if ( (pSlot->iCount < 0) || (pSlot->iMaxCount < 0) ) return 0;
	if ( !__xuiInventoryRectValid(pSlot->tIconSrc) ||
	     !__xuiInventoryFloatFinite(pSlot->fCooldownRate) ||
	     !__xuiInventoryFloatFinite(pSlot->fDurabilityRate) ||
	     !__xuiInventoryFloatFinite(pSlot->fAnimationScale) ) {
		return 0;
	}
	return 1;
}

static int __xuiInventorySlotEqual(const xui_inventory_slot_t* pA, const xui_inventory_slot_t* pB)
{
	return (pA != NULL) && (pB != NULL) &&
	       (pA->iSlotId == pB->iSlotId) &&
	       (pA->iItemId == pB->iItemId) &&
	       (pA->iCount == pB->iCount) &&
	       (pA->iMaxCount == pB->iMaxCount) &&
	       (pA->iSlotType == pB->iSlotType) &&
	       (pA->iItemType == pB->iItemType) &&
	       (pA->iFlags == pB->iFlags) &&
	       (pA->iQualityColor == pB->iQualityColor) &&
	       (pA->iIconTint == pB->iIconTint) &&
	       (pA->pIcon == pB->pIcon) &&
	       __xuiInventoryRectEqual(pA->tIconSrc, pB->tIconSrc) &&
	       (pA->fCooldownRate == pB->fCooldownRate) &&
	       (pA->fDurabilityRate == pB->fDurabilityRate) &&
	       (strcmp(pA->sText, pB->sText) == 0) &&
	       (strcmp(pA->sHotkey, pB->sHotkey) == 0) &&
	       (pA->pAnimation == pB->pAnimation) &&
	       (pA->iAnimationFlags == pB->iAnimationFlags) &&
	       (pA->fAnimationScale == pB->fAnimationScale) &&
	       (pA->iAnimationTint == pB->iAnimationTint);
}

static int __xuiInventoryRectContains(xui_rect_t tRect, float fX, float fY)
{
	return (tRect.fW > 0.0f) &&
	       (tRect.fH > 0.0f) &&
	       (fX >= tRect.fX) &&
	       (fY >= tRect.fY) &&
	       (fX < (tRect.fX + tRect.fW)) &&
	       (fY < (tRect.fY + tRect.fH));
}

static void __xuiInventorySafeCopy(char* sDst, int iCapacity, const char* sSrc)
{
	size_t iLength;
	size_t iMaxLength;

	if ( (sDst == NULL) || (iCapacity <= 0) ) {
		return;
	}
	if ( sSrc == NULL ) {
		sSrc = "";
	}
	iMaxLength = (size_t)iCapacity - 1u;
	iLength = strlen(sSrc);
	if ( iLength > iMaxLength ) iLength = iMaxLength;
	if ( iLength > 0u ) memcpy(sDst, sSrc, iLength);
	sDst[iLength] = '\0';
	xuiInternalUtf8TrimIncomplete(sDst);
}

static xui_inventory_grid_data_t* __xuiInventoryGetData(xui_widget pWidget)
{
	xui_context pContext;
	xui_widget_type pType;

	if ( !xuiInternalWidgetIsValid(pWidget) ) {
		return NULL;
	}
	pContext = xuiWidgetGetContext(pWidget);
	if ( !xuiInternalContextIsValid(pContext) ) {
		return NULL;
	}
	pType = xuiWidgetFindType(pContext, "inventorygrid");
	if ( (pType == NULL) || !xuiWidgetIsType(pWidget, pType) ) {
		return NULL;
	}
	return (xui_inventory_grid_data_t*)xuiWidgetGetTypeData(pWidget);
}

static int __xuiInventoryWidgetAlive(xui_widget pWidget)
{
	xui_context pContext;

	if ( !xuiInternalWidgetIsValid(pWidget) ) return 0;
	pContext = xuiWidgetGetContext(pWidget);
	return xuiInternalContextIsValid(pContext) && !xuiInternalContextDestroyPending(pContext);
}

static int __xuiInventoryDataAlive(xui_widget pWidget, const xui_inventory_grid_data_t* pData)
{
	return (pData != NULL) && (__xuiInventoryGetData(pWidget) == pData);
}

static int __xuiInventoryCanInteract(xui_widget pWidget)
{
	return xuiWidgetGetEffectiveEnabled(pWidget) && xuiWidgetGetEffectiveVisible(pWidget);
}

static int __xuiInventoryLayoutValid(const xui_inventory_grid_layout_t* pLayout)
{
	if ( pLayout == NULL ) {
		return 1;
	}
	if ( (pLayout->iSize != 0) && (pLayout->iSize < sizeof(*pLayout)) ) {
		return 0;
	}
	if ( (pLayout->iColumns < 0) ||
	     ((pLayout->iSelectionMode != XUI_INVENTORY_SELECTION_NONE) &&
	      (pLayout->iSelectionMode != XUI_INVENTORY_SELECTION_SINGLE) &&
	      (pLayout->iSelectionMode != XUI_INVENTORY_SELECTION_MULTI)) ||
	     ((pLayout->fSlotSize != 0.0f) && !__xuiInventoryFloatValid(pLayout->fSlotSize)) ||
	     ((pLayout->fSlotGap != 0.0f) && !__xuiInventoryFloatValid(pLayout->fSlotGap)) ||
	     ((pLayout->fPadding != 0.0f) && !__xuiInventoryFloatValid(pLayout->fPadding)) ||
	     ((pLayout->fIconPadding != 0.0f) && !__xuiInventoryFloatValid(pLayout->fIconPadding)) ||
	     ((pLayout->fBorderWidth != 0.0f) && !__xuiInventoryFloatValid(pLayout->fBorderWidth)) ||
	     ((pLayout->fWheelStep != 0.0f) && !__xuiInventoryFloatValid(pLayout->fWheelStep)) ||
	     ((pLayout->fDragThreshold != 0.0f) && !__xuiInventoryFloatValid(pLayout->fDragThreshold)) ) {
		return 0;
	}
	return 1;
}

static int __xuiInventoryDescValid(const xui_inventory_grid_desc_t* pDesc)
{
	int i;

	if ( pDesc == NULL ) {
		return 1;
	}
	if ( (pDesc->iSize != 0) && (pDesc->iSize < sizeof(*pDesc)) ) {
		return 0;
	}
	if ( pDesc->iSlotCount < 0 ) {
		return 0;
	}
	if ( pDesc->bHasLayout && !__xuiInventoryLayoutValid(&pDesc->tLayout) ) {
		return 0;
	}
	if ( pDesc->bHasColors &&
	     (pDesc->tColors.iSize != 0u) &&
	     (pDesc->tColors.iSize < sizeof(pDesc->tColors)) ) {
		return 0;
	}
	if ( pDesc->arrSlots != NULL ) {
		for ( i = 0; i < pDesc->iSlotCount; i++ ) {
			if ( !__xuiInventorySlotValid(&pDesc->arrSlots[i]) ) return 0;
		}
	}
	return 1;
}

static void __xuiInventoryDefaultLayoutValues(xui_inventory_grid_layout_t* pLayout)
{
	memset(pLayout, 0, sizeof(*pLayout));
	pLayout->iSize = sizeof(*pLayout);
	pLayout->iColumns = XUI_INVENTORY_DEFAULT_COLUMNS;
	pLayout->iSelectionMode = XUI_INVENTORY_SELECTION_SINGLE;
	pLayout->fSlotSize = XUI_INVENTORY_DEFAULT_SLOT_SIZE;
	pLayout->fSlotGap = 8.0f;
	pLayout->fPadding = 10.0f;
	pLayout->fIconPadding = 8.0f;
	pLayout->fBorderWidth = 1.0f;
	pLayout->fWheelStep = XUI_INVENTORY_DEFAULT_SLOT_SIZE + 8.0f;
	pLayout->fDragThreshold = 5.0f;
}

static void __xuiInventoryDefaultColors(xui_inventory_grid_colors_t* pColors)
{
	memset(pColors, 0, sizeof(*pColors));
	pColors->iSize = sizeof(*pColors);
	pColors->iBackgroundColor = XUI_COLOR_RGBA(243, 248, 252, 255);
	pColors->iSlotColor = XUI_COLOR_RGBA(250, 253, 255, 255);
	pColors->iEmptyColor = XUI_COLOR_RGBA(233, 241, 249, 255);
	pColors->iHoverColor = XUI_COLOR_RGBA(229, 243, 255, 255);
	pColors->iActiveColor = XUI_COLOR_RGBA(216, 235, 253, 255);
	pColors->iSelectedColor = XUI_COLOR_RGBA(47, 128, 237, 255);
	pColors->iDisabledColor = XUI_COLOR_RGBA(220, 229, 238, 185);
	pColors->iLockedColor = XUI_COLOR_RGBA(25, 38, 52, 88);
	pColors->iBorderColor = XUI_COLOR_RGBA(126, 168, 208, 255);
	pColors->iQualityColor = XUI_COLOR_RGBA(126, 168, 208, 255);
	pColors->iFocusColor = XUI_COLOR_RGBA(47, 128, 237, 215);
	pColors->iTextColor = XUI_COLOR_RGBA(31, 50, 73, 255);
	pColors->iMutedTextColor = XUI_COLOR_RGBA(96, 117, 139, 230);
	pColors->iCountColor = XUI_COLOR_RGBA(255, 255, 255, 255);
	pColors->iHotkeyColor = XUI_COLOR_RGBA(64, 89, 118, 230);
	pColors->iCooldownColor = XUI_COLOR_RGBA(21, 30, 42, 145);
	pColors->iDurabilityColor = XUI_COLOR_RGBA(78, 186, 124, 255);
	pColors->iDragColor = XUI_COLOR_RGBA(47, 128, 237, 110);
	pColors->iDropColor = XUI_COLOR_RGBA(42, 178, 120, 220);
}

static void __xuiInventoryDefaultGamepadProfile(xui_inventory_gamepad_profile_t* pProfile)
{
	if ( pProfile == NULL ) {
		return;
	}
	memset(pProfile, 0, sizeof(*pProfile));
	pProfile->iSize = sizeof(*pProfile);
	pProfile->iFlags = XUI_INVENTORY_GAMEPAD_SKIP_DISABLED | XUI_INVENTORY_GAMEPAD_SELECT_ON_MOVE;
	pProfile->iAcceptButton = XUI_INVENTORY_GAMEPAD_BUTTON_ACCEPT;
	pProfile->iCancelButton = XUI_INVENTORY_GAMEPAD_BUTTON_CANCEL;
	pProfile->iContextButton = XUI_INVENTORY_GAMEPAD_BUTTON_CONTEXT;
	pProfile->iLeftButton = XUI_INVENTORY_GAMEPAD_BUTTON_LEFT;
	pProfile->iRightButton = XUI_INVENTORY_GAMEPAD_BUTTON_RIGHT;
	pProfile->iUpButton = XUI_INVENTORY_GAMEPAD_BUTTON_UP;
	pProfile->iDownButton = XUI_INVENTORY_GAMEPAD_BUTTON_DOWN;
	pProfile->iPageUpButton = XUI_INVENTORY_GAMEPAD_BUTTON_PAGE_UP;
	pProfile->iPageDownButton = XUI_INVENTORY_GAMEPAD_BUTTON_PAGE_DOWN;
	pProfile->iHomeButton = XUI_INVENTORY_GAMEPAD_BUTTON_HOME;
	pProfile->iEndButton = XUI_INVENTORY_GAMEPAD_BUTTON_END;
}

static void __xuiInventoryApplyLayout(xui_inventory_grid_layout_t* pDst, const xui_inventory_grid_layout_t* pSrc)
{
	if ( (pDst == NULL) || (pSrc == NULL) ) {
		return;
	}
	if ( pSrc->iColumns >= 0 ) pDst->iColumns = pSrc->iColumns;
	if ( pSrc->iSelectionMode == XUI_INVENTORY_SELECTION_NONE ||
	     pSrc->iSelectionMode == XUI_INVENTORY_SELECTION_SINGLE ||
	     pSrc->iSelectionMode == XUI_INVENTORY_SELECTION_MULTI ) {
		pDst->iSelectionMode = pSrc->iSelectionMode;
	}
	if ( pSrc->fSlotSize > 0.0f ) pDst->fSlotSize = pSrc->fSlotSize;
	if ( pSrc->fSlotGap > 0.0f ) pDst->fSlotGap = pSrc->fSlotGap;
	if ( pSrc->fPadding > 0.0f ) pDst->fPadding = pSrc->fPadding;
	if ( pSrc->fIconPadding > 0.0f ) pDst->fIconPadding = pSrc->fIconPadding;
	if ( pSrc->fBorderWidth > 0.0f ) pDst->fBorderWidth = pSrc->fBorderWidth;
	if ( pSrc->fWheelStep > 0.0f ) pDst->fWheelStep = pSrc->fWheelStep;
	if ( pSrc->fDragThreshold > 0.0f ) pDst->fDragThreshold = pSrc->fDragThreshold;
}

static void __xuiInventoryApplyColors(xui_inventory_grid_colors_t* pDst, const xui_inventory_grid_colors_t* pSrc)
{
	if ( (pDst == NULL) || (pSrc == NULL) ) {
		return;
	}
	if ( pSrc->iBackgroundColor != 0u ) pDst->iBackgroundColor = pSrc->iBackgroundColor;
	if ( pSrc->iSlotColor != 0u ) pDst->iSlotColor = pSrc->iSlotColor;
	if ( pSrc->iEmptyColor != 0u ) pDst->iEmptyColor = pSrc->iEmptyColor;
	if ( pSrc->iHoverColor != 0u ) pDst->iHoverColor = pSrc->iHoverColor;
	if ( pSrc->iActiveColor != 0u ) pDst->iActiveColor = pSrc->iActiveColor;
	if ( pSrc->iSelectedColor != 0u ) pDst->iSelectedColor = pSrc->iSelectedColor;
	if ( pSrc->iDisabledColor != 0u ) pDst->iDisabledColor = pSrc->iDisabledColor;
	if ( pSrc->iLockedColor != 0u ) pDst->iLockedColor = pSrc->iLockedColor;
	if ( pSrc->iBorderColor != 0u ) pDst->iBorderColor = pSrc->iBorderColor;
	if ( pSrc->iQualityColor != 0u ) pDst->iQualityColor = pSrc->iQualityColor;
	if ( pSrc->iFocusColor != 0u ) pDst->iFocusColor = pSrc->iFocusColor;
	if ( pSrc->iTextColor != 0u ) pDst->iTextColor = pSrc->iTextColor;
	if ( pSrc->iMutedTextColor != 0u ) pDst->iMutedTextColor = pSrc->iMutedTextColor;
	if ( pSrc->iCountColor != 0u ) pDst->iCountColor = pSrc->iCountColor;
	if ( pSrc->iHotkeyColor != 0u ) pDst->iHotkeyColor = pSrc->iHotkeyColor;
	if ( pSrc->iCooldownColor != 0u ) pDst->iCooldownColor = pSrc->iCooldownColor;
	if ( pSrc->iDurabilityColor != 0u ) pDst->iDurabilityColor = pSrc->iDurabilityColor;
	if ( pSrc->iDragColor != 0u ) pDst->iDragColor = pSrc->iDragColor;
	if ( pSrc->iDropColor != 0u ) pDst->iDropColor = pSrc->iDropColor;
}

static int __xuiInventoryStyleColor(xui_widget pWidget, const char* sName, uint32_t* pColor)
{
	xui_style_property_t tProperty;
	int iRet;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty);
	if ( (iRet == XUI_OK) && (tProperty.tValue.iType == XUI_STYLE_VALUE_COLOR) ) {
		*pColor = tProperty.tValue.iColor;
		return 1;
	}
	return 0;
}

static int __xuiInventoryStyleFloat(xui_widget pWidget, const char* sName, float* pValue)
{
	xui_style_property_t tProperty;
	int iRet;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty);
	if ( (iRet == XUI_OK) && (tProperty.tValue.iType == XUI_STYLE_VALUE_FLOAT) && __xuiInventoryFloatValid(tProperty.tValue.fFloat) ) {
		*pValue = tProperty.tValue.fFloat;
		return 1;
	}
	return 0;
}

static int __xuiInventoryStyleInt(xui_widget pWidget, const char* sName, int* pValue)
{
	xui_style_property_t tProperty;
	int iRet;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty);
	if ( (iRet == XUI_OK) &&
	     ((tProperty.tValue.iType == XUI_STYLE_VALUE_INT) || (tProperty.tValue.iType == XUI_STYLE_VALUE_BOOL)) ) {
		*pValue = tProperty.tValue.iInt;
		return 1;
	}
	return 0;
}

static xui_font __xuiInventoryStyleFont(xui_widget pWidget, xui_font pBaseFont)
{
	xui_style_property_t tProperty;
	xui_font pFont;
	int iRet;

	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	iRet = xuiWidgetGetResolvedStyleProperty(pWidget, "font.name", &tProperty);
	if ( (iRet == XUI_OK) &&
	     (tProperty.tValue.iType == XUI_STYLE_VALUE_STRING) &&
	     (tProperty.tValue.sText != NULL) ) {
		pFont = xuiFindFont(xuiWidgetGetContext(pWidget), tProperty.tValue.sText);
		if ( pFont != NULL ) {
			return pFont;
		}
	}
	return pBaseFont;
}

static void __xuiInventoryResolve(xui_widget pWidget, const xui_inventory_grid_data_t* pData, xui_inventory_grid_style_t* pResolved)
{
	int iValue;

	memset(pResolved, 0, sizeof(*pResolved));
	pResolved->tLayout = pData->tLayout;
	pResolved->tColors = pData->tColors;
	pResolved->pFont = __xuiInventoryStyleFont(pWidget, (pData->pFont != NULL) ? pData->pFont : xuiGetDefaultFont(xuiWidgetGetContext(pWidget)));
	(void)__xuiInventoryStyleColor(pWidget, "inventory.background.color", &pResolved->tColors.iBackgroundColor);
	(void)__xuiInventoryStyleColor(pWidget, "inventory.slot.background.color", &pResolved->tColors.iSlotColor);
	(void)__xuiInventoryStyleColor(pWidget, "inventory.slot.empty_color", &pResolved->tColors.iEmptyColor);
	(void)__xuiInventoryStyleColor(pWidget, "inventory.slot.hover_color", &pResolved->tColors.iHoverColor);
	(void)__xuiInventoryStyleColor(pWidget, "inventory.slot.active_color", &pResolved->tColors.iActiveColor);
	(void)__xuiInventoryStyleColor(pWidget, "inventory.slot.selected_color", &pResolved->tColors.iSelectedColor);
	(void)__xuiInventoryStyleColor(pWidget, "inventory.slot.disabled_color", &pResolved->tColors.iDisabledColor);
	(void)__xuiInventoryStyleColor(pWidget, "inventory.slot.locked_color", &pResolved->tColors.iLockedColor);
	(void)__xuiInventoryStyleColor(pWidget, "inventory.slot.border_color", &pResolved->tColors.iBorderColor);
	(void)__xuiInventoryStyleColor(pWidget, "inventory.slot.quality_color", &pResolved->tColors.iQualityColor);
	(void)__xuiInventoryStyleColor(pWidget, "inventory.slot.focus_color", &pResolved->tColors.iFocusColor);
	(void)__xuiInventoryStyleColor(pWidget, "inventory.text.color", &pResolved->tColors.iTextColor);
	(void)__xuiInventoryStyleColor(pWidget, "inventory.text.muted_color", &pResolved->tColors.iMutedTextColor);
	(void)__xuiInventoryStyleColor(pWidget, "inventory.count.color", &pResolved->tColors.iCountColor);
	(void)__xuiInventoryStyleColor(pWidget, "inventory.hotkey.color", &pResolved->tColors.iHotkeyColor);
	(void)__xuiInventoryStyleColor(pWidget, "inventory.cooldown.color", &pResolved->tColors.iCooldownColor);
	(void)__xuiInventoryStyleColor(pWidget, "inventory.durability.color", &pResolved->tColors.iDurabilityColor);
	(void)__xuiInventoryStyleColor(pWidget, "inventory.drag.color", &pResolved->tColors.iDragColor);
	(void)__xuiInventoryStyleColor(pWidget, "inventory.drop.color", &pResolved->tColors.iDropColor);
	(void)__xuiInventoryStyleFloat(pWidget, "inventory.slot.size", &pResolved->tLayout.fSlotSize);
	(void)__xuiInventoryStyleFloat(pWidget, "inventory.slot.gap", &pResolved->tLayout.fSlotGap);
	(void)__xuiInventoryStyleFloat(pWidget, "inventory.padding", &pResolved->tLayout.fPadding);
	(void)__xuiInventoryStyleFloat(pWidget, "inventory.icon.padding", &pResolved->tLayout.fIconPadding);
	(void)__xuiInventoryStyleFloat(pWidget, "inventory.border.width", &pResolved->tLayout.fBorderWidth);
	(void)__xuiInventoryStyleFloat(pWidget, "inventory.wheel.step", &pResolved->tLayout.fWheelStep);
	(void)__xuiInventoryStyleFloat(pWidget, "inventory.drag.threshold", &pResolved->tLayout.fDragThreshold);
	iValue = pResolved->tLayout.iColumns;
	if ( __xuiInventoryStyleInt(pWidget, "inventory.columns", &iValue) && iValue >= 0 ) pResolved->tLayout.iColumns = iValue;
	if ( pResolved->tLayout.fSlotSize < 1.0f ) pResolved->tLayout.fSlotSize = XUI_INVENTORY_DEFAULT_SLOT_SIZE;
	if ( pResolved->tLayout.fWheelStep <= 0.0f ) pResolved->tLayout.fWheelStep = pResolved->tLayout.fSlotSize + pResolved->tLayout.fSlotGap;
}

static int __xuiInventoryComputeColumns(const xui_inventory_grid_data_t* pData, const xui_inventory_grid_style_t* pStyle, xui_rect_t tViewport)
{
	float fUnit;
	float fAvailable;
	int iColumns;

	if ( (pData == NULL) || (pStyle == NULL) ) {
		return 1;
	}
	if ( pStyle->tLayout.iColumns > 0 ) {
		iColumns = pStyle->tLayout.iColumns;
		if ( (pData->iSlotCount > 0) && (iColumns > pData->iSlotCount) ) {
			iColumns = pData->iSlotCount;
		}
		return iColumns;
	}
	fUnit = pStyle->tLayout.fSlotSize + pStyle->tLayout.fSlotGap;
	if ( fUnit <= 0.0f ) {
		return 1;
	}
	fAvailable = tViewport.fW - (pStyle->tLayout.fPadding * 2.0f) + pStyle->tLayout.fSlotGap;
	iColumns = (int)(fAvailable / fUnit);
	if ( iColumns < 1 ) {
		iColumns = 1;
	}
	if ( (pData->iSlotCount > 0) && (iColumns > pData->iSlotCount) ) {
		iColumns = pData->iSlotCount;
	}
	return iColumns;
}

static int __xuiInventorySyncLayout(xui_widget pWidget, xui_inventory_grid_data_t* pData, const xui_inventory_grid_style_t* pResolved)
{
	xui_rect_t tViewport;
	float fStride;
	int iColumns;
	int iRows;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || (pResolved == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	tViewport = xuiWidgetGetContentRect(pWidget);
	tViewport = xuiInternalSnapRect(tViewport);
	iColumns = __xuiInventoryComputeColumns(pData, pResolved, tViewport);
	if ( iColumns < 1 ) iColumns = 1;
	iRows = pData->iSlotCount / iColumns;
	if ( (pData->iSlotCount % iColumns) != 0 ) iRows++;
	if ( iRows < 0 ) iRows = 0;
	fStride = pResolved->tLayout.fSlotSize + pResolved->tLayout.fSlotGap;
	float fContentWidth = (pResolved->tLayout.fPadding * 2.0f) +
		((iColumns > 0) ? ((float)iColumns * pResolved->tLayout.fSlotSize + (float)(iColumns - 1) * pResolved->tLayout.fSlotGap) : 0.0f);
	float fContentHeight = (pResolved->tLayout.fPadding * 2.0f) +
		((iRows > 0) ? ((float)iRows * pResolved->tLayout.fSlotSize + (float)(iRows - 1) * pResolved->tLayout.fSlotGap) : 0.0f);
	if ( fStride <= 0.0f ) {
		fContentHeight = pResolved->tLayout.fPadding * 2.0f;
	}
	/* Clamp to the new viewport and content together. An intermediate clamp
	 * against the old content must not discard an offset that still fits. */
	xui_scroll_model_t tScroll = pData->tScroll;
	iRet = xuiScrollModelSetViewport(&tScroll, tViewport);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiScrollModelSetContentSize(&tScroll,
		__xuiInventoryMaxFloat(tViewport.fW, fContentWidth),
		__xuiInventoryMaxFloat(tViewport.fH, fContentHeight));
	if ( iRet != XUI_OK ) return iRet;
	if ( tScroll.fScrollX != pData->tScroll.fScrollX || tScroll.fScrollY != pData->tScroll.fScrollY ) {
		iRet = xuiScrollModelSetOffset(&tScroll, pData->tScroll.fScrollX, pData->tScroll.fScrollY);
		if ( iRet != XUI_OK ) return iRet;
	}
	pData->iResolvedColumns = iColumns;
	pData->iResolvedRows = iRows;
	pData->fContentWidth = fContentWidth;
	pData->fContentHeight = fContentHeight;
	pData->tScroll = tScroll;
	return XUI_OK;
}

static int __xuiInventorySlotAxisStart(int iIndex, float fStride, float fPadding)
{
	return (int)(fPadding + (float)iIndex * fStride);
}

static int __xuiInventorySlotAxisLocalStart(int iContentStart, float fOrigin)
{
	return (int)(iContentStart + fOrigin);
}

static xui_rect_t __xuiInventorySlotContentRect(const xui_inventory_grid_data_t* pData, const xui_inventory_grid_style_t* pResolved, int iSlot)
{
	float fStride;
	int iColumns;
	int iRow;
	int iColumn;

	if ( (pData == NULL) || (pResolved == NULL) || (iSlot < 0) ) {
		return (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	}
	iColumns = (pData->iResolvedColumns > 0) ? pData->iResolvedColumns : pResolved->tLayout.iColumns;
	if ( iColumns <= 0 ) iColumns = 1;
	iRow = iSlot / iColumns;
	iColumn = iSlot % iColumns;
	fStride = pResolved->tLayout.fSlotSize + pResolved->tLayout.fSlotGap;
	return xuiInternalSnapRect((xui_rect_t){
		__xuiInventorySlotAxisStart(iColumn, fStride, pResolved->tLayout.fPadding),
		__xuiInventorySlotAxisStart(iRow, fStride, pResolved->tLayout.fPadding),
		pResolved->tLayout.fSlotSize,
		pResolved->tLayout.fSlotSize
	});
}

static xui_rect_t __xuiInventorySlotLocalRect(xui_widget pWidget, xui_inventory_grid_data_t* pData, const xui_inventory_grid_style_t* pResolved, int iSlot)
{
	xui_rect_t tViewport;
	xui_rect_t tSlot;
	float fOffsetX;
	float fOffsetY;

	tViewport = xuiWidgetGetContentRect(pWidget);
	tSlot = __xuiInventorySlotContentRect(pData, pResolved, iSlot);
	fOffsetX = 0.0f;
	fOffsetY = 0.0f;
	(void)xuiScrollModelGetOffset(&pData->tScroll, &fOffsetX, &fOffsetY);
	tSlot.fX = __xuiInventorySlotAxisLocalStart(tSlot.fX, tViewport.fX - fOffsetX);
	tSlot.fY = __xuiInventorySlotAxisLocalStart(tSlot.fY, tViewport.fY - fOffsetY);
	return xuiInternalSnapRect(tSlot);
}

static int __xuiInventorySlotEnabled(const xui_inventory_slot_t* pSlot)
{
	if ( pSlot == NULL ) {
		return 0;
	}
	return ((pSlot->iFlags & (XUI_INVENTORY_SLOT_DISABLED | XUI_INVENTORY_SLOT_LOCKED)) == 0u);
}

static int __xuiInventorySelected(const xui_inventory_slot_t* pSlot)
{
	return (pSlot != NULL) && ((pSlot->iFlags & XUI_INVENTORY_SLOT_SELECTED) != 0u);
}

static int __xuiInventoryClearSelectionData(xui_inventory_grid_data_t* pData)
{
	int i;
	int bChanged;

	if ( pData == NULL ) return 0;
	bChanged = 0;
	for ( i = 0; i < pData->iSlotCount; i++ ) {
		if ( (pData->arrSlots[i].iFlags & XUI_INVENTORY_SLOT_SELECTED) != 0u ) bChanged = 1;
		pData->arrSlots[i].iFlags &= ~XUI_INVENTORY_SLOT_SELECTED;
	}
	return bChanged;
}

static void __xuiInventoryResetSlot(xui_inventory_slot_t* pSlot, int iSlot)
{
	if ( pSlot == NULL ) return;
	memset(pSlot, 0, sizeof(*pSlot));
	pSlot->iSize = sizeof(*pSlot);
	pSlot->iSlotId = iSlot;
	pSlot->iIconTint = XUI_COLOR_WHITE;
	pSlot->iAnimationTint = XUI_COLOR_WHITE;
	pSlot->fAnimationScale = 1.0f;
	pSlot->iFlags = XUI_INVENTORY_SLOT_EMPTY;
}

static void __xuiInventoryNormalizeSlot(xui_inventory_slot_t* pSlot)
{
	if ( pSlot == NULL ) {
		return;
	}
	pSlot->iSize = sizeof(*pSlot);
	if ( pSlot->iIconTint == 0u ) {
		pSlot->iIconTint = XUI_COLOR_WHITE;
	}
	if ( pSlot->iAnimationTint == 0u ) {
		pSlot->iAnimationTint = XUI_COLOR_WHITE;
	}
	if ( pSlot->fAnimationScale <= 0.0f ) {
		pSlot->fAnimationScale = 1.0f;
	}
	pSlot->fCooldownRate = __xuiInventoryClampFloat(pSlot->fCooldownRate, 0.0f, 1.0f);
	pSlot->fDurabilityRate = __xuiInventoryClampFloat(pSlot->fDurabilityRate, 0.0f, 1.0f);
	pSlot->sText[XUI_INVENTORY_GRID_TEXT_CAPACITY - 1] = '\0';
	pSlot->sHotkey[XUI_INVENTORY_GRID_HOTKEY_CAPACITY - 1] = '\0';
	xuiInternalUtf8TrimIncomplete(pSlot->sText);
	xuiInternalUtf8TrimIncomplete(pSlot->sHotkey);
	if ( (pSlot->pIcon == NULL) && (pSlot->iItemId == 0) && (pSlot->sText[0] == '\0') ) {
		pSlot->iFlags |= XUI_INVENTORY_SLOT_EMPTY;
	} else {
		pSlot->iFlags &= ~XUI_INVENTORY_SLOT_EMPTY;
	}
	if ( pSlot->pAnimation != NULL ) {
		pSlot->iFlags |= XUI_INVENTORY_SLOT_ANIMATION;
	}
}

static int __xuiInventoryNormalizeSelectionState(xui_inventory_grid_data_t* pData, int iPreferred, bool bInitializing)
{
	int iKeep;
	int bChanged;
	int i;

	if ( pData == NULL ) return 0;
	bool bCurrentInvalid = pData->iCurrent >= 0 && (pData->iCurrent >= pData->iSlotCount ||
		!__xuiInventorySlotEnabled(&pData->arrSlots[pData->iCurrent]));
	if ( bCurrentInvalid ) pData->iCurrent = -1;
	if ( pData->iAnchorSlot >= 0 && (pData->iAnchorSlot >= pData->iSlotCount ||
	     !__xuiInventorySlotEnabled(&pData->arrSlots[pData->iAnchorSlot])) ) {
		pData->iAnchorSlot = -1;
	}
	bChanged = 0;
	if ( pData->tLayout.iSelectionMode == XUI_INVENTORY_SELECTION_NONE ) {
		return __xuiInventoryClearSelectionData(pData);
	}
	if ( pData->tLayout.iSelectionMode == XUI_INVENTORY_SELECTION_SINGLE ) {
		iKeep = -1;
		if ( iPreferred >= 0 && iPreferred < pData->iSlotCount &&
		     __xuiInventorySelected(&pData->arrSlots[iPreferred]) &&
		     __xuiInventorySlotEnabled(&pData->arrSlots[iPreferred]) ) {
			iKeep = iPreferred;
		} else if ( pData->iCurrent >= 0 && pData->iCurrent < pData->iSlotCount &&
		            __xuiInventorySelected(&pData->arrSlots[pData->iCurrent]) &&
		            __xuiInventorySlotEnabled(&pData->arrSlots[pData->iCurrent]) ) {
			iKeep = pData->iCurrent;
		} else {
			for ( i = 0; i < pData->iSlotCount; i++ ) {
				if ( __xuiInventorySelected(&pData->arrSlots[i]) &&
				     __xuiInventorySlotEnabled(&pData->arrSlots[i]) ) {
					iKeep = i;
					break;
				}
			}
		}
		for ( i = 0; i < pData->iSlotCount; i++ ) {
			if ( i != iKeep && __xuiInventorySelected(&pData->arrSlots[i]) ) {
				pData->arrSlots[i].iFlags &= ~XUI_INVENTORY_SLOT_SELECTED;
				bChanged = 1;
			}
		}
		/* An ordinary content refresh must not move focus to an already selected slot. */
		if ( iKeep >= 0 && (bInitializing || bCurrentInvalid || iKeep == iPreferred) ) {
			pData->iCurrent = iKeep;
			pData->iAnchorSlot = iKeep;
		}
		return bChanged;
	}
	for ( i = 0; i < pData->iSlotCount; i++ ) {
		if ( __xuiInventorySelected(&pData->arrSlots[i]) &&
		     !__xuiInventorySlotEnabled(&pData->arrSlots[i]) ) {
			pData->arrSlots[i].iFlags &= ~XUI_INVENTORY_SLOT_SELECTED;
			bChanged = 1;
		}
	}
	return bChanged;
}

static int __xuiInventoryInvalidate(xui_widget pWidget, uint32_t iFlags)
{
	if ( pWidget == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	int iRet = xuiWidgetInvalidate(pWidget, iFlags);
	if ( iRet == XUI_OK ) {
		xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
		if ( pData != NULL ) pData->iPaintRevision++;
	}
	return iRet;
}

static xui_rect_t __xuiInventoryIntersectRect(xui_rect_t tA, xui_rect_t tB)
{
	float fLeft;
	float fTop;
	float fRight;
	float fBottom;

	fLeft = __xuiInventoryMaxFloat(tA.fX, tB.fX);
	fTop = __xuiInventoryMaxFloat(tA.fY, tB.fY);
	fRight = __xuiInventoryMinFloat(tA.fX + tA.fW, tB.fX + tB.fW);
	fBottom = __xuiInventoryMinFloat(tA.fY + tA.fH, tB.fY + tB.fH);
	if ( (fRight <= fLeft) || (fBottom <= fTop) ) {
		return (xui_rect_t){0.0f, 0.0f, 0.0f, 0.0f};
	}
	return xuiInternalSnapRect((xui_rect_t){fLeft, fTop, fRight - fLeft, fBottom - fTop});
}

static int __xuiInventoryInvalidateSlot(xui_widget pWidget, xui_inventory_grid_data_t* pData, int iSlot)
{
	xui_inventory_grid_style_t tResolved;
	xui_rect_t tBounds;
	xui_rect_t tSlot;

	if ( (pWidget == NULL) || (pData == NULL) || (iSlot < 0) || (iSlot >= pData->iSlotCount) ) {
		return XUI_OK;
	}
	__xuiInventoryResolve(pWidget, pData, &tResolved);
	if ( __xuiInventorySyncLayout(pWidget, pData, &tResolved) != XUI_OK ) {
		return __xuiInventoryInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	tSlot = __xuiInventorySlotLocalRect(pWidget, pData, &tResolved, iSlot);
	tSlot.fX -= 3.0f;
	tSlot.fY -= 3.0f;
	tSlot.fW += 6.0f;
	tSlot.fH += 6.0f;
	tBounds = xuiWidgetGetRect(pWidget);
	tBounds.fX = 0.0f;
	tBounds.fY = 0.0f;
	tSlot = __xuiInventoryIntersectRect(tSlot, tBounds);
	if ( (tSlot.fW <= 0.0f) || (tSlot.fH <= 0.0f) ) {
		return XUI_OK;
	}
	return xuiWidgetInvalidateRect(pWidget, tSlot, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiInventoryInvalidateHoverSlots(xui_widget pWidget, xui_inventory_grid_data_t* pData, int iOldSlot, int iNewSlot)
{
	int iRet;

	iRet = __xuiInventoryInvalidateSlot(pWidget, pData, iOldSlot);
	if ( iRet != XUI_OK ) return iRet;
	return __xuiInventoryInvalidateSlot(pWidget, pData, iNewSlot);
}

static void __xuiInventoryClearVisibleRange(xui_inventory_visible_range_t* pRange)
{
	if ( pRange == NULL ) return;
	memset(pRange, 0, sizeof(*pRange));
	pRange->iSize = sizeof(*pRange);
	pRange->iFirstSlot = -1;
	pRange->iLastSlot = -1;
	pRange->iFirstRow = -1;
	pRange->iLastRow = -1;
	pRange->iFirstColumn = -1;
	pRange->iLastColumn = -1;
}

static int __xuiInventorySyncSlotIcon(xui_proxy pProxy, xui_inventory_grid_data_t* pData, int iSlot)
{
	if ( (pData == NULL) || (pData->arrIconDependencies == NULL) ||
	     (iSlot < 0) || (iSlot >= pData->iSlotCount) ) return 0;
	return xuiInternalSurfaceDependencySync(pProxy, pData->arrSlots[iSlot].pIcon,
		&pData->arrIconDependencies[iSlot], 0);
}

static int __xuiInventoryComputeVisibleRange(xui_widget pWidget, xui_inventory_grid_data_t* pData, const xui_inventory_grid_style_t* pResolved, xui_inventory_visible_range_t* pRange)
{
	xui_rect_t tViewport;
	float fOffsetX;
	float fOffsetY;
	float fStride;
	int iFirstRow;
	int iLastRow;
	int iFirstColumn;
	int iLastColumn;
	int iStart;
	int iEnd;
	int iCount;

	if ( (pWidget == NULL) || (pData == NULL) || (pResolved == NULL) || (pRange == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiInventoryClearVisibleRange(pRange);
	pRange->iTotalRows = pData->iResolvedRows;
	pRange->iTotalColumns = pData->iResolvedColumns;
	if ( (pData->iSlotCount <= 0) || (pData->iResolvedRows <= 0) || (pData->iResolvedColumns <= 0) ) {
		return XUI_OK;
	}
	fStride = pResolved->tLayout.fSlotSize + pResolved->tLayout.fSlotGap;
	if ( (fStride <= 0.0f) || (pResolved->tLayout.fSlotSize <= 0.0f) ) {
		return XUI_OK;
	}
	tViewport = xuiWidgetGetContentRect(pWidget);
	if ( tViewport.fW <= 0.0f || tViewport.fH <= 0.0f ) return XUI_OK;
	fOffsetX = 0.0f;
	fOffsetY = 0.0f;
	(void)xuiScrollModelGetOffset(&pData->tScroll, &fOffsetX, &fOffsetY);

	iFirstRow = (int)floorf((fOffsetY - pResolved->tLayout.fPadding - pResolved->tLayout.fSlotSize) / fStride) + 1;
	iLastRow = (int)ceilf((fOffsetY + tViewport.fH - pResolved->tLayout.fPadding) / fStride) - 1;
	iFirstColumn = (int)floorf((fOffsetX - pResolved->tLayout.fPadding - pResolved->tLayout.fSlotSize) / fStride) + 1;
	iLastColumn = (int)ceilf((fOffsetX + tViewport.fW - pResolved->tLayout.fPadding) / fStride) - 1;
	if ( iFirstRow < 0 ) iFirstRow = 0;
	if ( iFirstColumn < 0 ) iFirstColumn = 0;
	if ( iLastRow >= pData->iResolvedRows ) iLastRow = pData->iResolvedRows - 1;
	if ( iLastColumn >= pData->iResolvedColumns ) iLastColumn = pData->iResolvedColumns - 1;
	if ( (iFirstRow > iLastRow) || (iFirstColumn > iLastColumn) ) {
		return XUI_OK;
	}

	/* All but the final row are full. Count the window without visiting each row. */
	const int iColumns = pData->iResolvedColumns;
	const int iLastSlot = pData->iSlotCount - 1;
	if ( iLastRow == iLastSlot / iColumns && iFirstColumn > iLastSlot % iColumns ) iLastRow--;
	if ( iFirstRow > iLastRow ) return XUI_OK;
	iStart = iFirstRow * iColumns + iFirstColumn;
	const int iTailStart = iLastRow * iColumns;
	iEnd = iTailStart + __xuiInventoryMinInt(iLastColumn, iLastSlot - iTailStart);
	iCount = (iLastRow - iFirstRow) * (iLastColumn - iFirstColumn + 1) + (iEnd - iTailStart - iFirstColumn + 1);
	if ( iFirstRow == iLastRow ) {
		iLastColumn = iEnd - iTailStart;
	}
	pRange->iFirstSlot = iStart;
	pRange->iLastSlot = iEnd;
	pRange->iSlotCount = iCount;
	pRange->iFirstRow = iFirstRow;
	pRange->iLastRow = iLastRow;
	pRange->iRowCount = iLastRow - iFirstRow + 1;
	pRange->iFirstColumn = iFirstColumn;
	pRange->iLastColumn = iLastColumn;
	pRange->iColumnCount = iLastColumn - iFirstColumn + 1;
	pRange->iPaintSlotCount = iCount;
	return XUI_OK;
}

static int __xuiInventoryAsciiLower(int iChar)
{
	if ( (iChar >= 'A') && (iChar <= 'Z') ) {
		return iChar + ('a' - 'A');
	}
	return iChar;
}

static int __xuiInventoryTextContains(const char* sText, const char* sNeedle, int bCaseInsensitive)
{
	const char* sScan;
	const char* sA;
	const char* sB;
	int iA;
	int iB;

	if ( (sNeedle == NULL) || (sNeedle[0] == '\0') ) return 1;
	if ( sText == NULL ) return 0;
	for ( sScan = sText; *sScan != '\0'; sScan++ ) {
		sA = sScan;
		sB = sNeedle;
		while ( (*sA != '\0') && (*sB != '\0') ) {
			iA = (unsigned char)*sA;
			iB = (unsigned char)*sB;
			if ( bCaseInsensitive ) {
				iA = __xuiInventoryAsciiLower(iA);
				iB = __xuiInventoryAsciiLower(iB);
			}
			if ( iA != iB ) break;
			sA++;
			sB++;
		}
		if ( *sB == '\0' ) return 1;
	}
	return 0;
}

static int __xuiInventoryCompareInt(int iA, int iB)
{
	if ( iA < iB ) return -1;
	if ( iA > iB ) return 1;
	return 0;
}

static int __xuiInventoryCompareUInt(uint32_t iA, uint32_t iB)
{
	if ( iA < iB ) return -1;
	if ( iA > iB ) return 1;
	return 0;
}

static int __xuiInventoryCompareText(const char* sA, const char* sB, int bCaseInsensitive)
{
	int iA;
	int iB;

	if ( sA == NULL ) sA = "";
	if ( sB == NULL ) sB = "";
	while ( (*sA != '\0') || (*sB != '\0') ) {
		iA = (unsigned char)*sA;
		iB = (unsigned char)*sB;
		if ( bCaseInsensitive ) {
			iA = __xuiInventoryAsciiLower(iA);
			iB = __xuiInventoryAsciiLower(iB);
		}
		if ( iA < iB ) return -1;
		if ( iA > iB ) return 1;
		if ( *sA != '\0' ) sA++;
		if ( *sB != '\0' ) sB++;
	}
	return 0;
}

static int __xuiInventorySortModeValid(int iSortMode)
{
	return ((iSortMode >= XUI_INVENTORY_SORT_NONE) && (iSortMode <= XUI_INVENTORY_SORT_TEXT)) ||
	       (iSortMode == XUI_INVENTORY_SORT_CUSTOM);
}

static int __xuiInventoryQueryMatches(xui_widget pWidget, const xui_inventory_slot_t* arrSlots, int iSlotCount, const xui_inventory_slot_query_t* pQuery, int iSlot)
{
	const xui_inventory_slot_t* pSlot;

	if ( (arrSlots == NULL) || (iSlot < 0) || (iSlot >= iSlotCount) ) return 0;
	if ( pQuery == NULL ) return 1;
	pSlot = &arrSlots[iSlot];
	if ( ((pQuery->iFlags & XUI_INVENTORY_QUERY_EXCLUDE_EMPTY) != 0u) &&
	     ((pSlot->iFlags & XUI_INVENTORY_SLOT_EMPTY) != 0u) ) {
		return 0;
	}
	if ( (pQuery->iRequiredFlags != 0u) && ((pSlot->iFlags & pQuery->iRequiredFlags) != pQuery->iRequiredFlags) ) {
		return 0;
	}
	if ( (pQuery->iRejectedFlags != 0u) && ((pSlot->iFlags & pQuery->iRejectedFlags) != 0u) ) {
		return 0;
	}
	if ( !__xuiInventoryTextContains(pSlot->sText, pQuery->sTextContains, (pQuery->iFlags & XUI_INVENTORY_QUERY_CASE_INSENSITIVE) != 0u) ) {
		return 0;
	}
	if ( (pQuery->onFilter != NULL) && !pQuery->onFilter(pWidget, iSlot, pSlot, pQuery->pFilterUser) ) {
		return 0;
	}
	return 1;
}

static int __xuiInventoryCompareSlots(xui_inventory_sort_context_t* pSort, int iSlotA, int iSlotB)
{
	const xui_inventory_slot_t* pSlotA;
	const xui_inventory_slot_t* pSlotB;
	int iRet;

	if ( (pSort == NULL) || (pSort->arrSlots == NULL) || pSort->bAborted ) return __xuiInventoryCompareInt(iSlotA, iSlotB);
	if ( (iSlotA < 0) || (iSlotA >= pSort->iSlotCount) ||
	     (iSlotB < 0) || (iSlotB >= pSort->iSlotCount) ) {
		return __xuiInventoryCompareInt(iSlotA, iSlotB);
	}
	pSlotA = &pSort->arrSlots[iSlotA];
	pSlotB = &pSort->arrSlots[iSlotB];
	iRet = 0;
	if ( (pSort->iSortMode == XUI_INVENTORY_SORT_CUSTOM) && (pSort->onCompare != NULL) ) {
		iRet = pSort->onCompare(pSort->pWidget, iSlotA, pSlotA, iSlotB, pSlotB, pSort->pCompareUser);
		if ( !__xuiInventoryWidgetAlive(pSort->pWidget) ) {
			pSort->bAborted = 1;
			return __xuiInventoryCompareInt(iSlotA, iSlotB);
		}
	} else {
		switch ( pSort->iSortMode ) {
		case XUI_INVENTORY_SORT_SLOT_ID:
			iRet = __xuiInventoryCompareInt(pSlotA->iSlotId, pSlotB->iSlotId);
			break;
		case XUI_INVENTORY_SORT_ITEM_ID:
			iRet = __xuiInventoryCompareInt(pSlotA->iItemId, pSlotB->iItemId);
			break;
		case XUI_INVENTORY_SORT_ITEM_TYPE:
			iRet = __xuiInventoryCompareInt(pSlotA->iItemType, pSlotB->iItemType);
			break;
		case XUI_INVENTORY_SORT_SLOT_TYPE:
			iRet = __xuiInventoryCompareInt(pSlotA->iSlotType, pSlotB->iSlotType);
			break;
		case XUI_INVENTORY_SORT_COUNT:
			iRet = __xuiInventoryCompareInt(pSlotA->iCount, pSlotB->iCount);
			break;
		case XUI_INVENTORY_SORT_QUALITY:
			iRet = __xuiInventoryCompareUInt(pSlotA->iQualityColor, pSlotB->iQualityColor);
			break;
		case XUI_INVENTORY_SORT_TEXT:
			iRet = __xuiInventoryCompareText(pSlotA->sText, pSlotB->sText, (pSort->iFlags & XUI_INVENTORY_QUERY_CASE_INSENSITIVE) != 0u);
			break;
		case XUI_INVENTORY_SORT_SLOT_INDEX:
		case XUI_INVENTORY_SORT_NONE:
		default:
			iRet = __xuiInventoryCompareInt(iSlotA, iSlotB);
			break;
		}
	}
	/* A custom comparator cannot move the pivot past itself. */
	if ( iSlotA == iSlotB ) return 0;
	if ( iRet == 0 ) {
		iRet = __xuiInventoryCompareInt(iSlotA, iSlotB);
	} else {
		iRet = (iRet < 0) ? -1 : 1;
	}
	if ( (pSort->iFlags & XUI_INVENTORY_QUERY_SORT_DESCENDING) != 0u ) {
		iRet = (iRet < 0) ? 1 : ((iRet > 0) ? -1 : 0);
	}
	return iRet;
}

static void __xuiInventorySortIndices(xui_inventory_sort_context_t* pSort, int* arrSlots, int iLeft, int iRight)
{
	while ( iLeft < iRight && !pSort->bAborted ) {
		int i = iLeft;
		int j = iRight;
		int iPivot = arrSlots[iLeft + (iRight - iLeft) / 2];
		while ( i <= j && !pSort->bAborted ) {
			while ( i <= iRight && __xuiInventoryCompareSlots(pSort, arrSlots[i], iPivot) < 0 ) i++;
			while ( j >= iLeft && __xuiInventoryCompareSlots(pSort, arrSlots[j], iPivot) > 0 ) j--;
			if ( i <= j ) {
				int iTemp = arrSlots[i];
				arrSlots[i++] = arrSlots[j];
				arrSlots[j--] = iTemp;
			}
		}
		/* Recurse into the smaller partition to bound stack usage. */
		if ( j - iLeft < iRight - i ) {
			__xuiInventorySortIndices(pSort, arrSlots, iLeft, j);
			iLeft = i;
		} else {
			__xuiInventorySortIndices(pSort, arrSlots, i, iRight);
			iRight = j;
		}
	}
}

static int __xuiInventorySetHover(xui_widget pWidget, xui_inventory_grid_data_t* pData, int iSlot)
{
	int iOldSlot;
	int iRet;

	if ( (pData == NULL) || (pData->iHoverSlot == iSlot) ) {
		return XUI_OK;
	}
	iOldSlot = pData->iHoverSlot;
	pData->iHoverSlot = iSlot;
	iRet = __xuiInventoryInvalidateHoverSlots(pWidget, pData, iOldSlot, iSlot);
	if ( iRet != XUI_OK ) {
		pData->iHoverSlot = iOldSlot;
	}
	return iRet;
}

static void __xuiInventoryNotifySelect(xui_widget pWidget, xui_inventory_grid_data_t* pData, int iSlot)
{
	if ( pData == NULL ) {
		return;
	}
	__xuiInventoryIncrementCounter(&pData->iSelectCount);
	if ( pData->onSelect != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onSelect, xui_inventory_select_proc, pData->pSelectUser, pWidget, iSlot);
	}
}

static void __xuiInventoryNotifyActivate(xui_widget pWidget, xui_inventory_grid_data_t* pData, int iSlot, int iButton)
{
	if ( pData == NULL ) {
		return;
	}
	__xuiInventoryIncrementCounter(&pData->iActivateCount);
	if ( pData->onActivate != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onActivate, xui_inventory_activate_proc, pData->pActivateUser, pWidget, iSlot, iButton);
	}
}

static int __xuiInventoryPrepareVisualChange(xui_widget pWidget, xui_inventory_grid_data_t* pData, int iSlot)
{
	float fOldX;
	float fOldY;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	fOldX = 0.0f;
	fOldY = 0.0f;
	(void)xuiScrollModelGetOffset(&pData->tScroll, &fOldX, &fOldY);
	if ( iSlot >= 0 ) {
		iRet = xuiInventoryGridEnsureSlotVisible(pWidget, iSlot);
		if ( iRet != XUI_OK ) {
			(void)xuiScrollModelSetOffset(&pData->tScroll, fOldX, fOldY);
			return iRet;
		}
	}
	iRet = __xuiInventoryInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		(void)xuiScrollModelSetOffset(&pData->tScroll, fOldX, fOldY);
	}
	return iRet;
}

static int __xuiInventorySelectionMatchesRange(const xui_inventory_grid_data_t* pData, int iStart, int iEnd)
{
	int i;

	if ( pData == NULL ) return 0;
	for ( i = 0; i < pData->iSlotCount; i++ ) {
		int bExpected = (i >= iStart) && (i <= iEnd) && __xuiInventorySlotEnabled(&pData->arrSlots[i]);
		if ( __xuiInventorySelected(&pData->arrSlots[i]) != bExpected ) return 0;
	}
	return 1;
}

static int __xuiInventorySetCurrentInternal(xui_widget pWidget, xui_inventory_grid_data_t* pData, int iSlot, int bNotify)
{
	int iOld;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( (iSlot < 0) || (iSlot >= pData->iSlotCount) || !__xuiInventorySlotEnabled(&pData->arrSlots[iSlot]) ) {
		iSlot = -1;
	}
	iOld = pData->iCurrent;
	if ( iOld == iSlot ) {
		return XUI_OK;
	}
	iRet = __xuiInventoryPrepareVisualChange(pWidget, pData, iSlot);
	if ( iRet != XUI_OK ) return iRet;
	pData->iCurrent = iSlot;
	if ( iSlot >= 0 ) {
		pData->iAnchorSlot = iSlot;
	}
	__xuiInventoryIncrementCounter(&pData->iChangeCount);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	if ( bNotify ) {
		__xuiInventoryNotifySelect(pWidget, pData, iSlot);
	}
	return XUI_OK;
}

static int __xuiInventorySelectRange(xui_widget pWidget, xui_inventory_grid_data_t* pData,
	int iFrom, int iTo, bool bRevealUnchanged)
{
	int iStart;
	int iEnd;
	int i;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || (iTo < 0) || (iTo >= pData->iSlotCount) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( !__xuiInventorySlotEnabled(&pData->arrSlots[iTo]) ) {
		return XUI_OK;
	}
	if ( (iFrom < 0) || (iFrom >= pData->iSlotCount) ) {
		iFrom = iTo;
	}
	iStart = (iFrom < iTo) ? iFrom : iTo;
	iEnd = (iFrom < iTo) ? iTo : iFrom;
	if ( (pData->iCurrent == iTo) && __xuiInventorySelectionMatchesRange(pData, iStart, iEnd) ) {
		return bRevealUnchanged ? xuiInventoryGridEnsureSlotVisible(pWidget, iTo) : XUI_OK;
	}
	iRet = __xuiInventoryPrepareVisualChange(pWidget, pData, iTo);
	if ( iRet != XUI_OK ) return iRet;
	__xuiInventoryClearSelectionData(pData);
	for ( i = iStart; i <= iEnd; i++ ) {
		if ( __xuiInventorySlotEnabled(&pData->arrSlots[i]) ) {
			pData->arrSlots[i].iFlags |= XUI_INVENTORY_SLOT_SELECTED;
		}
	}
	pData->iCurrent = iTo;
	__xuiInventoryIncrementCounter(&pData->iChangeCount);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	__xuiInventoryNotifySelect(pWidget, pData, iTo);
	return XUI_OK;
}

static int __xuiInventorySelectSlot(xui_widget pWidget, xui_inventory_grid_data_t* pData,
	int iSlot, uint32_t iModifiers, bool bRevealUnchanged)
{
	int bCtrl;
	int bShift;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( (iSlot < 0) || (iSlot >= pData->iSlotCount) || !__xuiInventorySlotEnabled(&pData->arrSlots[iSlot]) ) {
		return XUI_OK;
	}
	if ( pData->tLayout.iSelectionMode == XUI_INVENTORY_SELECTION_NONE ) {
		if ( bRevealUnchanged && pData->iCurrent == iSlot ) return xuiInventoryGridEnsureSlotVisible(pWidget, iSlot);
		return __xuiInventorySetCurrentInternal(pWidget, pData, iSlot, 1);
	}
	if ( pData->tLayout.iSelectionMode == XUI_INVENTORY_SELECTION_SINGLE ) {
		if ( (pData->iCurrent == iSlot) && (pData->iAnchorSlot == iSlot) &&
		     __xuiInventorySelectionMatchesRange(pData, iSlot, iSlot) ) {
			return bRevealUnchanged ? xuiInventoryGridEnsureSlotVisible(pWidget, iSlot) : XUI_OK;
		}
		iRet = __xuiInventoryPrepareVisualChange(pWidget, pData, iSlot);
		if ( iRet != XUI_OK ) return iRet;
		__xuiInventoryClearSelectionData(pData);
		pData->arrSlots[iSlot].iFlags |= XUI_INVENTORY_SLOT_SELECTED;
		pData->iCurrent = iSlot;
		pData->iAnchorSlot = iSlot;
		__xuiInventoryIncrementCounter(&pData->iChangeCount);
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
		__xuiInventoryNotifySelect(pWidget, pData, iSlot);
		return XUI_OK;
	}
	bCtrl = ((iModifiers & XUI_MOD_CTRL) != 0);
	bShift = ((iModifiers & XUI_MOD_SHIFT) != 0);
	if ( bShift && (pData->iAnchorSlot >= 0) ) {
		return __xuiInventorySelectRange(pWidget, pData, pData->iAnchorSlot, iSlot, bRevealUnchanged);
	}
	if ( !bCtrl && (pData->iCurrent == iSlot) && (pData->iAnchorSlot == iSlot) &&
	     __xuiInventorySelectionMatchesRange(pData, iSlot, iSlot) ) {
		return bRevealUnchanged ? xuiInventoryGridEnsureSlotVisible(pWidget, iSlot) : XUI_OK;
	}
	iRet = __xuiInventoryPrepareVisualChange(pWidget, pData, iSlot);
	if ( iRet != XUI_OK ) return iRet;
	if ( bCtrl ) {
		if ( __xuiInventorySelected(&pData->arrSlots[iSlot]) ) {
			pData->arrSlots[iSlot].iFlags &= ~XUI_INVENTORY_SLOT_SELECTED;
		} else {
			pData->arrSlots[iSlot].iFlags |= XUI_INVENTORY_SLOT_SELECTED;
		}
	} else {
		__xuiInventoryClearSelectionData(pData);
		pData->arrSlots[iSlot].iFlags |= XUI_INVENTORY_SLOT_SELECTED;
	}
	pData->iCurrent = iSlot;
	pData->iAnchorSlot = iSlot;
	__xuiInventoryIncrementCounter(&pData->iChangeCount);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	__xuiInventoryNotifySelect(pWidget, pData, iSlot);
	return XUI_OK;
}

static int __xuiInventorySuggestedDropMode(const xui_inventory_slot_t* pFrom, const xui_inventory_slot_t* pTo)
{
	if ( (pFrom == NULL) || (pTo == NULL) ) {
		return XUI_INVENTORY_DROP_NONE;
	}
	if ( (pTo->iFlags & XUI_INVENTORY_SLOT_EMPTY) != 0u ) {
		return XUI_INVENTORY_DROP_MOVE;
	}
	if ( (pFrom->iItemId != 0) && (pFrom->iItemId == pTo->iItemId) &&
	     (pTo->iMaxCount > 0) && (pTo->iCount < pTo->iMaxCount) ) {
		return XUI_INVENTORY_DROP_STACK;
	}
	return XUI_INVENTORY_DROP_SWAP;
}

static int __xuiInventoryHitAxis(double fPoint, float fOrigin, float fPadding, int iSize, float fStride, int iCount)
{
	if ( iCount <= 0 ) return -1;
	double fEstimate = ((double)fPoint - fOrigin - fPadding) / fStride;
	int iIndex = fEstimate >= iCount - 1 ? iCount - 1 : (fEstimate > 0.0 ? (int)fEstimate : 0);
	int iFirst = 0;
	int iEnd = iCount;

	/* The inverse is only a guess: resolve the same integer edges as the slot rect. */
	while ( iFirst < iEnd ) {
		int iStart = __xuiInventorySlotAxisLocalStart(__xuiInventorySlotAxisStart(iIndex, fStride, fPadding), fOrigin);
		if ( fPoint < iStart ) iEnd = iIndex;
		else if ( fPoint >= (double)iStart + iSize ) iFirst = iIndex + 1;
		else return iIndex;
		iIndex = iFirst + (iEnd - iFirst) / 2;
	}
	return -1;
}

static int __xuiInventoryHitLocal(xui_widget pWidget, xui_inventory_grid_data_t* pData, const xui_inventory_grid_style_t* pResolved, float fLocalX, float fLocalY, xui_inventory_hit_t* pHit)
{
	xui_rect_t tViewport;
	xui_rect_t tSlot;
	xui_rect_t tIcon;
	xui_rect_t tCount;
	xui_rect_t tHotkey;
	float fOffsetX;
	float fOffsetY;
	float fStride;
	int iColumn;
	int iRow;
	int iSlot;

	if ( pHit != NULL ) {
		memset(pHit, 0, sizeof(*pHit));
		pHit->iSize = sizeof(*pHit);
		pHit->iPart = XUI_INVENTORY_HIT_NONE;
		pHit->iSlot = -1;
		pHit->fX = fLocalX;
		pHit->fY = fLocalY;
	}
	if ( (pWidget == NULL) || (pData == NULL) || (pResolved == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->iSlotCount <= 0 ) {
		return XUI_OK;
	}
	tViewport = xuiWidgetGetContentRect(pWidget);
	if ( !__xuiInventoryRectContains(tViewport, fLocalX, fLocalY) ) {
		return XUI_OK;
	}
	fOffsetX = 0.0f;
	fOffsetY = 0.0f;
	(void)xuiScrollModelGetOffset(&pData->tScroll, &fOffsetX, &fOffsetY);
	fStride = pResolved->tLayout.fSlotSize + pResolved->tLayout.fSlotGap;
	if ( fStride <= 0.0f ) {
		return XUI_OK;
	}
	iColumn = __xuiInventoryHitAxis(fLocalX, tViewport.fX - fOffsetX, pResolved->tLayout.fPadding,
		pResolved->tLayout.fSlotSize, fStride, pData->iResolvedColumns);
	if ( iColumn < 0 ) return XUI_OK;
	iRow = __xuiInventoryHitAxis(fLocalY, tViewport.fY - fOffsetY, pResolved->tLayout.fPadding,
		pResolved->tLayout.fSlotSize, fStride, pData->iResolvedRows);
	if ( iRow < 0 ) return XUI_OK;
	iSlot = iRow * pData->iResolvedColumns;
	if ( iColumn >= pData->iSlotCount - iSlot ) {
		return XUI_OK;
	}
	iSlot += iColumn;
	tSlot = __xuiInventorySlotLocalRect(pWidget, pData, pResolved, iSlot);
	if ( pHit != NULL ) {
		pHit->iPart = XUI_INVENTORY_HIT_SLOT;
		pHit->iSlot = iSlot;
		pHit->tRect = tSlot;
		tIcon = xuiInternalInsetRect(tSlot, pResolved->tLayout.fIconPadding);
		tCount = (xui_rect_t){tSlot.fX + tSlot.fW - 22.0f, tSlot.fY + tSlot.fH - 15.0f, 20.0f, 13.0f};
		tHotkey = (xui_rect_t){tSlot.fX + 4.0f, tSlot.fY + 3.0f, 18.0f, 13.0f};
		if ( __xuiInventoryRectContains(tCount, fLocalX, fLocalY) ) {
			pHit->iPart = XUI_INVENTORY_HIT_COUNT;
		} else if ( __xuiInventoryRectContains(tHotkey, fLocalX, fLocalY) ) {
			pHit->iPart = XUI_INVENTORY_HIT_HOTKEY;
		} else if ( __xuiInventoryRectContains(tIcon, fLocalX, fLocalY) ) {
			pHit->iPart = XUI_INVENTORY_HIT_ICON;
		}
	}
	return XUI_OK;
}

static int __xuiInventoryHitWorld(xui_widget pWidget, xui_inventory_grid_data_t* pData,
	float fWorldX, float fWorldY, bool bClipPointer, xui_inventory_hit_t* pHit)
{
	xui_inventory_grid_style_t tResolved;
	xui_rect_t tWorld;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiInventoryResolve(pWidget, pData, &tResolved);
	iRet = __xuiInventorySyncLayout(pWidget, pData, &tResolved);
	if ( iRet != XUI_OK ) return iRet;
	tWorld = xuiWidgetGetWorldRect(pWidget);
	iRet = __xuiInventoryHitLocal(pWidget, pData, &tResolved, fWorldX - tWorld.fX, fWorldY - tWorld.fY, pHit);
	if ( iRet == XUI_OK && bClipPointer && pHit != NULL && pHit->iSlot >= 0 &&
	     !__xuiInventoryRectContains(xuiInternalWidgetVisibleWorldRect(pWidget, tWorld), fWorldX, fWorldY) ) {
		pHit->iPart = XUI_INVENTORY_HIT_NONE;
		pHit->iSlot = -1;
		pHit->tRect = (xui_rect_t){0};
	}
	return iRet;
}

static int __xuiInventoryDrawFill(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	if ( (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) || (__xuiInventoryAlpha(iColor) == 0) ) {
		return XUI_OK;
	}
	if ( (pProxy != NULL) && (pProxy->drawRectFill != NULL) && (pDraw != NULL) ) {
		return pProxy->drawRectFill(pProxy, pDraw, xuiInternalSnapRect(tRect), iColor);
	}
	return XUI_ERROR_NOT_INITIALIZED;
}

static int __xuiInventoryDrawRectFill(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	if ( (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) || (__xuiInventoryAlpha(iColor) == 0) ) {
		return XUI_OK;
	}
	return __xuiInventoryDrawFill(pProxy, pDraw, tRect, iColor);
}

static int __xuiInventoryDrawStroke(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	if ( (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) || (fWidth <= 0.0f) || (__xuiInventoryAlpha(iColor) == 0) ) {
		return XUI_OK;
	}
	if ( (pProxy != NULL) && (pDraw != NULL) ) {
		if ( pProxy->drawRectStroke != NULL ) {
			return pProxy->drawRectStroke(pProxy, pDraw, xuiInternalSnapRect(tRect), fWidth, iColor);
		}
	}
	return XUI_ERROR_NOT_INITIALIZED;
}

static int __xuiInventoryDrawText(xui_proxy pProxy, xui_draw_context pDraw, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags)
{
    xui_font pFont = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->pFont : NULL;
    const char* sText = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->sText : NULL;

	if ( (sText == NULL) || (sText[0] == '\0') || (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) || (__xuiInventoryAlpha(iColor) == 0) ) {
		return XUI_OK;
	}
	if ( (pProxy == NULL) || (pProxy->drawText == NULL) || (pDraw == NULL) || (pFont == NULL) ) {
		return XUI_OK;
	}
	return pProxy->drawText(pProxy, pDraw, pTextItem, xuiInternalSnapRect(tRect), iColor, iFlags | XUI_TEXT_CLIP);
}

static xui_vec2_t __xuiInventoryMeasureText(xui_proxy pProxy, xui_font pFont, const char* sText)
{
	xui_vec2_t tSize;

	tSize.fX = 0.0f;
	tSize.fY = 0.0f;
	if ( (sText == NULL) || (sText[0] == '\0') || (pProxy == NULL) || (pProxy->textMeasure == NULL) || (pFont == NULL) ) {
		return tSize;
	}
	(void)pProxy->textMeasure(pProxy, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=sText, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT}, &tSize);
	return tSize;
}

static int __xuiInventoryBuildOwnedTooltip(xui_widget pWidget, xui_inventory_grid_data_t* pData,
	int iSlot, const xui_inventory_slot_t* pSlot)
{
	xui_inventory_slot_t tSlot = *pSlot;
	uint64_t iRevision = pData->iTooltipRevision;
	xui_inventory_tooltip_owned_proc onTooltip = pData->onTooltipOwned;
	xui_context pContext = pWidget->pContext;
	void* pUser = pData->pTooltipUser;
	xui_callback_snapshot_t tSnapshot = {0};
	if ( xuiInternalCallbackSnapshotBeginReported(pWidget, &pData->onTooltipOwned, &pUser, &tSnapshot) != XUI_OK ) {
		return 0;
	}
	xstrview tText = {0};
	if ( pData->iTooltipRevision == iRevision ) tText = onTooltip(pWidget, iSlot, &tSlot, pUser);
	int iRet = (tText.Size != 0 && tText.Data == NULL) ? XUI_ERROR_INVALID_ARGUMENT : XUI_OK;
	if ( xrtGetError() != NULL ) iRet = XUI_ERROR_CALLBACK_FAILED;
	iRet = xuiInternalCallbackSnapshotEnd(&tSnapshot, iRet);
	if ( iRet != XUI_OK ) xuiInternalContextRecordOutcome(pContext, iRet, xrtGetError());
	int bCurrent = iRet == XUI_OK && __xuiInventoryDataAlive(pWidget, pData) &&
		pData->bTooltipVisible && pData->iTooltipRevision == iRevision && iSlot < pData->iSlotCount &&
		__xuiInventorySlotEqual(&tSlot, &pData->arrSlots[iSlot]);
	if ( bCurrent ) {
		size_t iCapacity = sizeof(pData->sTooltipText);
		size_t iCopy = tText.Size < iCapacity ? tText.Size : iCapacity - 1u;
		if ( iCopy != 0 ) memcpy(pData->sTooltipText, tText.Data, iCopy);
		pData->sTooltipText[iCopy] = '\0';
		xuiInternalUtf8TrimIncomplete(pData->sTooltipText);
	}
	xrtFree((void*)tText.Data);
	return bCurrent;
}

static int __xuiInventoryBuildTooltip(xui_widget pWidget, xui_inventory_grid_data_t* pData, int iSlot, const xui_inventory_slot_t* pSlot)
{
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || (pSlot == NULL) || ((pSlot->iFlags & XUI_INVENTORY_SLOT_EMPTY) != 0u) ) {
		return 0;
	}
	if ( pSlot->sText[0] != '\0' ) {
		__xuiInventorySafeCopy(pData->sTooltipTitle, (int)sizeof(pData->sTooltipTitle), pSlot->sText);
	} else if ( pSlot->iItemId != 0 ) {
		snprintf(pData->sTooltipTitle, sizeof(pData->sTooltipTitle), "Item %d", pSlot->iItemId);
	} else {
		snprintf(pData->sTooltipTitle, sizeof(pData->sTooltipTitle), "Slot %d", iSlot);
	}
	pData->sTooltipTitle[sizeof(pData->sTooltipTitle) - 1u] = '\0';
	xuiInternalUtf8TrimIncomplete(pData->sTooltipTitle);

	if ( pSlot->sHotkey[0] != '\0' ) {
		snprintf(pData->sTooltipMeta, sizeof(pData->sTooltipMeta), "Item %d  Slot %d  Hotkey %s", pSlot->iItemId, pSlot->iSlotId, pSlot->sHotkey);
	} else {
		snprintf(pData->sTooltipMeta, sizeof(pData->sTooltipMeta), "Item %d  Slot %d", pSlot->iItemId, pSlot->iSlotId);
	}
	pData->sTooltipMeta[sizeof(pData->sTooltipMeta) - 1u] = '\0';
	xuiInternalUtf8TrimIncomplete(pData->sTooltipMeta);

	if ( pData->onTooltipOwned != NULL ) {
		return __xuiInventoryBuildOwnedTooltip(pWidget, pData, iSlot, pSlot);
	}
	if ( pData->onTooltip != NULL ) {
		pData->sTooltipText[0] = '\0';
		iRet = pData->onTooltip(pWidget, iSlot, pSlot, pData->sTooltipText, (int)sizeof(pData->sTooltipText), pData->pTooltipUser);
		if ( !__xuiInventoryDataAlive(pWidget, pData) ) return 0;
		pData->sTooltipText[sizeof(pData->sTooltipText) - 1u] = '\0';
		xuiInternalUtf8TrimIncomplete(pData->sTooltipText);
		if ( iRet != XUI_OK ) {
			return 0;
		}
	} else if ( pSlot->iMaxCount > 1 ) {
		snprintf(pData->sTooltipText, sizeof(pData->sTooltipText), "Stack %d / %d", pSlot->iCount, pSlot->iMaxCount);
	} else if ( pSlot->iCount > 1 ) {
		snprintf(pData->sTooltipText, sizeof(pData->sTooltipText), "Stack %d", pSlot->iCount);
	} else if ( (pSlot->iFlags & XUI_INVENTORY_SLOT_LOCKED) != 0u ) {
		__xuiInventorySafeCopy(pData->sTooltipText, (int)sizeof(pData->sTooltipText), "Locked slot");
	} else if ( (pSlot->iFlags & XUI_INVENTORY_SLOT_DISABLED) != 0u ) {
		__xuiInventorySafeCopy(pData->sTooltipText, (int)sizeof(pData->sTooltipText), "Disabled slot");
	} else {
		__xuiInventorySafeCopy(pData->sTooltipText, (int)sizeof(pData->sTooltipText), "Ready");
	}
	pData->sTooltipText[sizeof(pData->sTooltipText) - 1u] = '\0';
	xuiInternalUtf8TrimIncomplete(pData->sTooltipText);
	return 1;
}

static xui_vec2_t __xuiInventoryTooltipMeasure(xui_context pContext, xui_widget pOwner, void* pUser)
{
	xui_inventory_grid_data_t* pData;
	xui_proxy pProxy;
	xui_font pFont;
	xui_vec2_t tTitle;
	xui_vec2_t tBody;
	xui_vec2_t tMeta;
	xui_vec2_t tSize;
	float fTextWidth;
	float fTextHeight;

	(void)pOwner;
	tSize.fX = 220.0f;
	tSize.fY = 70.0f;
	pData = (xui_inventory_grid_data_t*)pUser;
	if ( !xuiInternalContextIsValid(pContext) || (pData == NULL) ) {
		return tSize;
	}
	pProxy = xuiInternalContextGetProxy(pContext);
	pFont = (pData->pFont != NULL) ? pData->pFont : xuiGetDefaultFont(pContext);
	tTitle = __xuiInventoryMeasureText(pProxy, pFont, pData->sTooltipTitle);
	tBody = __xuiInventoryMeasureText(pProxy, pFont, pData->sTooltipText);
	tMeta = __xuiInventoryMeasureText(pProxy, pFont, pData->sTooltipMeta);
	fTextWidth = __xuiInventoryMaxFloat(tTitle.fX, __xuiInventoryMaxFloat(tBody.fX, tMeta.fX));
	fTextHeight = 18.0f;
	if ( pData->sTooltipText[0] != '\0' ) fTextHeight += 18.0f;
	if ( pData->sTooltipMeta[0] != '\0' ) fTextHeight += 16.0f;
	tSize.fX = __xuiInventoryClampFloat(62.0f + fTextWidth, 210.0f, 330.0f);
	tSize.fY = __xuiInventoryMaxFloat(58.0f, 16.0f + __xuiInventoryMaxFloat(36.0f, fTextHeight));
	return tSize;
}

static int __xuiInventoryTooltipPaint(xui_context pContext, xui_widget pOwner, xui_draw_context pDraw, xui_rect_t tRect, void* pUser)
{
	xui_inventory_grid_data_t* pData;
	xui_inventory_grid_style_t tResolved;
	const xui_inventory_slot_t* pSlot;
	xui_proxy pProxy;
	xui_surface_desc_t tSurfaceDesc;
	xui_font pFont;
	xui_rect_t tIcon;
	xui_rect_t tIconInner;
	xui_rect_t tSrc;
	xui_rect_t tText;
	uint32_t iQuality;
	uint32_t iIconBackground = XUI_COLOR_RGBA(245, 249, 253, 255);
	int iRet;

	pData = (xui_inventory_grid_data_t*)pUser;
	if ( (pData == NULL) || (pData->iTooltipSlot < 0) || (pData->iTooltipSlot >= pData->iSlotCount) ) {
		return XUI_OK;
	}
	__xuiInventoryResolve(pOwner, pData, &tResolved);
	(void)__xuiInventoryStyleColor(pOwner, "inventory.tooltip.icon_background_color", &iIconBackground);
	pSlot = &pData->arrSlots[pData->iTooltipSlot];
	pProxy = xuiInternalContextGetProxy(pContext);
	pFont = tResolved.pFont;
	if ( pProxy == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	(void)__xuiInventorySyncSlotIcon(pProxy, pData, pData->iTooltipSlot);
	iQuality = (pSlot->iQualityColor != 0u) ? pSlot->iQualityColor : tResolved.tColors.iQualityColor;
	if ( iQuality == 0u && !__xuiInventoryStyleColor(pOwner, "inventory.slot.quality_color", &iQuality) ) {
		iQuality = tResolved.tColors.iBorderColor;
	}
	tIcon = (xui_rect_t){tRect.fX + 10.0f, tRect.fY + 10.0f, 36.0f, 36.0f};
	iRet = __xuiInventoryDrawRectFill(pProxy, pDraw, tIcon, iIconBackground);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiInventoryDrawStroke(pProxy, pDraw, tIcon, 1.0f, iQuality);
	if ( iRet != XUI_OK ) return iRet;
	tIconInner = xuiInternalInsetRect(tIcon, 6.0f);
	if ( (pSlot->pIcon != NULL) && (pProxy->drawSurface != NULL) ) {
		memset(&tSurfaceDesc, 0, sizeof(tSurfaceDesc));
		if ( pProxy->surfaceGetDesc != NULL ) {
			(void)pProxy->surfaceGetDesc(pProxy, pSlot->pIcon, &tSurfaceDesc);
		}
		tSrc = pSlot->tIconSrc;
		if ( (tSrc.fW <= 0.0f) || (tSrc.fH <= 0.0f) ) {
			tSrc.fX = 0.0f;
			tSrc.fY = 0.0f;
			tSrc.fW = (tSurfaceDesc.iWidth > 0) ? (float)tSurfaceDesc.iWidth : tResolved.tLayout.fSlotSize;
			tSrc.fH = (tSurfaceDesc.iHeight > 0) ? (float)tSurfaceDesc.iHeight : tResolved.tLayout.fSlotSize;
		}
		iRet = pProxy->drawSurface(pProxy, pDraw, pSlot->pIcon, tSrc, xuiInternalSnapRect(tIconInner), (pSlot->iIconTint != 0u) ? pSlot->iIconTint : XUI_COLOR_WHITE, 0);
		if ( iRet != XUI_OK ) return iRet;
	} else {
		iRet = __xuiInventoryDrawRectFill(pProxy, pDraw, tIconInner, iQuality);
		if ( iRet != XUI_OK ) return iRet;
	}
	tText = (xui_rect_t){tRect.fX + 56.0f, tRect.fY + 9.0f, tRect.fW - 66.0f, 18.0f};
	iRet = __xuiInventoryDrawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=pData->sTooltipTitle, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tText, tResolved.tColors.iTextColor, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE);
	if ( iRet != XUI_OK ) return iRet;
	tText.fY += 19.0f;
	iRet = __xuiInventoryDrawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=pData->sTooltipText, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tText, tResolved.tColors.iMutedTextColor, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE);
	if ( iRet != XUI_OK ) return iRet;
	tText.fY = tRect.fY + tRect.fH - 23.0f;
	tText.fH = 16.0f;
	return __xuiInventoryDrawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=pData->sTooltipMeta, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tText, tResolved.tColors.iHotkeyColor, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE);
}

static int __xuiInventoryTooltipResolveBody(xui_context pContext, xui_widget pWidget, xui_tooltip_desc_t* pDesc, void* pUser)
{
	xui_inventory_grid_data_t* pData;
	xui_inventory_hit_t tHit;
	xui_rect_t tWorld;
	xui_rect_t tAnchor;

	pData = (xui_inventory_grid_data_t*)pUser;
	if ( !xuiInternalContextIsValid(pContext) || (pWidget == NULL) || (pDesc == NULL) || (pData == NULL) || !pData->bTooltipVisible ) {
		return 0;
	}
	if ( __xuiInventoryHitWorld(pWidget, pData, pContext->fTooltipMouseX, pContext->fTooltipMouseY, true, &tHit) != XUI_OK ) {
		return 0;
	}
	if ( (tHit.iSlot < 0) || (tHit.iSlot >= pData->iSlotCount) ) {
		return 0;
	}
	if ( !__xuiInventoryBuildTooltip(pWidget, pData, tHit.iSlot, &pData->arrSlots[tHit.iSlot]) ) {
		return 0;
	}
	if ( !__xuiInventoryDataAlive(pWidget, pData) ) return 0;
	pData->iTooltipSlot = tHit.iSlot;
	tWorld = xuiWidgetGetWorldRect(pWidget);
	tAnchor = tHit.tRect;
	tAnchor.fX += tWorld.fX;
	tAnchor.fY += tWorld.fY;
	memset(pDesc, 0, sizeof(*pDesc));
	pDesc->iSize = sizeof(*pDesc);
	pDesc->iType = XUI_TOOLTIP_CUSTOM;
	pDesc->iAnchor = XUI_TOOLTIP_ANCHOR_WIDGET_RIGHT;
	pDesc->bCustomAnchorRect = 1;
	pDesc->tAnchorRect = tAnchor;
	pDesc->fOffsetX = 8.0f;
	pDesc->fOffsetY = 0.0f;
	pDesc->fDelay = 0.18f;
	pDesc->bFollowCursor = 0;
	pDesc->onMeasure = __xuiInventoryTooltipMeasure;
	pDesc->onPaint = __xuiInventoryTooltipPaint;
	pDesc->pUser = pData;
	return 1;
}

static int __xuiInventoryTooltipResolve(xui_context pContext, xui_widget pWidget, xui_tooltip_desc_t* pDesc, void* pUser)
{
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) return 0;
	xuiInternalOperationEnter(pContext);
	iRet = __xuiInventoryTooltipResolveBody(pContext, pWidget, pDesc, pUser);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

static int __xuiInventoryDrawCooldownRect(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tSlot, float fRate, uint32_t iColor)
{
	xui_rect_t tOverlay;

	fRate = __xuiInventoryClampFloat(fRate, 0.0f, 1.0f);
	if ( fRate <= 0.0f ) {
		return XUI_OK;
	}
	tOverlay = tSlot;
	tOverlay.fY += tOverlay.fH * (1.0f - fRate);
	tOverlay.fH *= fRate;
	return __xuiInventoryDrawFill(pProxy, pDraw, tOverlay, iColor);
}

static int __xuiInventoryDrawCooldownRadial(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tSlot, float fRate, uint32_t iColor)
{
	xui_mesh_vertex_t arrVertices[XUI_INVENTORY_COOLDOWN_RADIAL_SEGMENTS + 2];
	uint32_t arrIndices[XUI_INVENTORY_COOLDOWN_RADIAL_SEGMENTS * 3];
	float fCenterX;
	float fCenterY;
	float fRadius;
	float fSweep;
	int iSegments;
	int i;

	fRate = __xuiInventoryClampFloat(fRate, 0.0f, 1.0f);
	if ( (fRate <= 0.0f) || (tSlot.fW <= 0.0f) || (tSlot.fH <= 0.0f) || (__xuiInventoryAlpha(iColor) == 0) ) {
		return XUI_OK;
	}
	if ( (pProxy == NULL) || (pProxy->drawMeshTriangles == NULL) || (pDraw == NULL) ) {
		return XUI_ERROR_UNSUPPORTED;
	}
	fCenterX = tSlot.fX + tSlot.fW * 0.5f;
	fCenterY = tSlot.fY + tSlot.fH * 0.5f;
	fRadius = __xuiInventoryMinFloat(tSlot.fW, tSlot.fH) * 0.5f;
	if ( fRadius > 1.0f ) {
		fRadius -= 1.0f;
	}
	fSweep = XUI_INVENTORY_PI * 2.0f * fRate;
	iSegments = (int)((float)XUI_INVENTORY_COOLDOWN_RADIAL_SEGMENTS * fRate + 0.999f);
	if ( iSegments < 1 ) iSegments = 1;
	if ( iSegments > XUI_INVENTORY_COOLDOWN_RADIAL_SEGMENTS ) iSegments = XUI_INVENTORY_COOLDOWN_RADIAL_SEGMENTS;
	arrVertices[0].fX = fCenterX;
	arrVertices[0].fY = fCenterY;
	arrVertices[0].iColor = iColor;
	for ( i = 0; i <= iSegments; i++ ) {
		float fAngle;
		float fStep;

		fStep = (iSegments > 0) ? ((float)i / (float)iSegments) : 0.0f;
		fAngle = -XUI_INVENTORY_PI * 0.5f + fSweep * fStep;
		arrVertices[i + 1].fX = fCenterX + cosf(fAngle) * fRadius;
		arrVertices[i + 1].fY = fCenterY + sinf(fAngle) * fRadius;
		arrVertices[i + 1].iColor = iColor;
	}
	for ( i = 0; i < iSegments; i++ ) {
		arrIndices[i * 3 + 0] = 0u;
		arrIndices[i * 3 + 1] = (uint32_t)(i + 1);
		arrIndices[i * 3 + 2] = (uint32_t)(i + 2);
	}
	return pProxy->drawMeshTriangles(pProxy, pDraw, arrVertices, iSegments + 2, arrIndices, iSegments * 3, 0);
}

static size_t __xuiInventoryPainterPosition(const xui_inventory_grid_data_t* pData, int iSlot)
{
	size_t first = 0;
	size_t last = pData->iSlotPainterCount;
	while ( first < last ) {
		size_t mid = first + (last - first) / 2;
		if ( pData->arrSlotPainters[mid].iSlot < iSlot ) first = mid + 1;
		else last = mid;
	}
	return first;
}

static const xui_inventory_slot_painter_t* __xuiInventoryFindPainter(
	const xui_inventory_grid_data_t* pData, int iSlot)
{
	size_t i = __xuiInventoryPainterPosition(pData, iSlot);
	return i < pData->iSlotPainterCount && pData->arrSlotPainters[i].iSlot == iSlot
		? &pData->arrSlotPainters[i] : NULL;
}

/* The graph mutation covers publication of the new array. Drop may reenter
 * and reuse an index afterwards, so it only receives the detached list. */
static xui_callback_record_t* __xuiInventoryDetachPainters(
	xui_inventory_grid_data_t* pData, int iFirstSlot, int iAfterLastSlot)
{
	size_t first = __xuiInventoryPainterPosition(pData, iFirstSlot);
	size_t last = __xuiInventoryPainterPosition(pData, iAfterLastSlot);
	if ( first == last ) return NULL;
	xui_callback_record_t* pRetired = NULL;
	for ( size_t i = first; i < last; ++i ) {
		xui_callback_record_t* pOwner = pData->arrSlotPainters[i].pOwner;
		if ( pOwner != NULL ) {
			pOwner->pNext = pRetired;
			pRetired = pOwner;
		}
	}
	memmove(pData->arrSlotPainters + first, pData->arrSlotPainters + last,
		(pData->iSlotPainterCount - last) * sizeof(*pData->arrSlotPainters));
	pData->iSlotPainterCount -= last - first;
	return pRetired;
}

static int __xuiInventoryReleasePainters(xui_context pContext, xui_callback_record_t* pRetired, int iStatus)
{
	if ( pRetired == NULL ) return iStatus;
	xerror* pFirst = xrtTakeError();
	if ( iStatus == XUI_OK && pFirst != NULL ) iStatus = XUI_ERROR_CALLBACK_FAILED;
	xuiInternalContextRecordOutcome(pContext, iStatus, pFirst);
	while ( pRetired != NULL ) {
		xui_callback_record_t* pNext = pRetired->pNext;
		pRetired->pNext = NULL;
		int iNext = xuiInternalCallbackRecordRelease(pContext, pRetired, iStatus, pFirst);
		xuiInternalContextCleanupOutcome(pContext, iNext, &iStatus, &pFirst);
		pRetired = pNext;
	}
	xrtSetErrorTake(pFirst);
	return iStatus;
}

static int __xuiInventoryInvokeSlotPainter(xui_widget pWidget, xui_inventory_slot_painter_t tPainter,
	const xui_inventory_slot_t* pSlot, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iState, uint32_t iTint)
{
	xui_context pContext = pWidget->pContext;
	int iStatus = xuiInternalCallbackRecordRetain(tPainter.pOwner);
	if ( iStatus != XUI_OK ) return iStatus;
	iStatus = tPainter.onRender(pWidget, tPainter.iSlot, pSlot, pDraw, tRect, iState,
		pSlot->iAnimationFlags, iTint, tPainter.pUser);
	xerror* pFirst = xrtTakeError();
	if ( iStatus == XUI_OK && pFirst != NULL ) iStatus = XUI_ERROR_CALLBACK_FAILED;
	int iNext = xuiInternalCallbackRecordRelease(pContext, tPainter.pOwner, iStatus, pFirst);
	xuiInternalContextCleanupOutcome(pContext, iNext, &iStatus, &pFirst);
	xrtSetErrorTake(pFirst);
	return iStatus;
}

static int __xuiInventoryPaintCurrent(xui_widget pWidget, xui_inventory_grid_data_t* pData, uint64_t iRevision)
{
	return __xuiInventoryDataAlive(pWidget, pData) && pData->iPaintRevision == iRevision;
}

static int __xuiInventoryDrawSlot(xui_widget pWidget, xui_proxy pProxy, xui_draw_context pDraw,
	xui_inventory_grid_data_t* pData, xui_inventory_grid_style_t* pResolved, int iSlot, bool* pInterrupted)
{
	const xui_inventory_slot_t* pSlot;
	xui_inventory_slot_t tSlotData;
	xui_surface_desc_t tSurfaceDesc;
	xui_rect_t tSlot;
	xui_rect_t tIcon;
	xui_rect_t tSrc;
	xui_rect_t tText;
	xui_rect_t tBar;
	float fCooldownRate;
	char sCount[32];
	uint32_t iState;
	uint32_t iFill;
	uint32_t iBorder;
	uint32_t iTextColor;
	int iHandled;
	int iRet;

	tSlotData = pData->arrSlots[iSlot];
	uint64_t iSlotRevision = pData->iPaintRevision;
	pSlot = &tSlotData;
	(void)__xuiInventorySyncSlotIcon(pProxy, pData, iSlot);
	tSlot = __xuiInventorySlotLocalRect(pWidget, pData, pResolved, iSlot);
	iState = 0u;
	if ( pData->iHoverSlot == iSlot ) iState |= XUI_INVENTORY_STATE_HOVER;
	if ( pData->iActiveSlot == iSlot ) iState |= XUI_INVENTORY_STATE_ACTIVE;
	if ( __xuiInventorySelected(pSlot) ) iState |= XUI_INVENTORY_STATE_SELECTED;
	if ( pData->iCurrent == iSlot ) iState |= XUI_INVENTORY_STATE_CURRENT;
	if ( pData->iDragSource == iSlot ) iState |= XUI_INVENTORY_STATE_DRAG_SOURCE;
	if ( pData->iDropTarget == iSlot ) iState |= XUI_INVENTORY_STATE_DROP_TARGET;
	if ( !__xuiInventorySlotEnabled(pSlot) || !xuiWidgetGetEffectiveEnabled(pWidget) ) iState |= XUI_WIDGET_STATE_DISABLED;
	if ( pData->onRenderSlot != NULL ) {
		xui_inventory_slot_render_proc onRender = pData->onRenderSlot;
		void* pUser = pData->pRenderSlotUser;
		uint64_t iRevision = pData->iPaintRevision;
		xui_callback_snapshot_t tSnapshot = {0};
		iRet = xuiInternalCallbackSnapshotBeginReturned(pWidget, &pData->onRenderSlot, &pUser, &tSnapshot);
		if ( iRet != XUI_OK ) return iRet;
		iHandled = __xuiInventoryPaintCurrent(pWidget, pData, iRevision) ?
			onRender(pWidget, iSlot, pSlot, pDraw, tSlot, iState, pUser) : 0;
		iRet = xuiInternalCallbackSnapshotEnd(&tSnapshot, iHandled < 0 ? iHandled : XUI_OK);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiInventoryPaintCurrent(pWidget, pData, iRevision) ) {
			*pInterrupted = true;
			return XUI_OK;
		}
		pResolved->pFont = __xuiInventoryStyleFont(pWidget, pData->pFont != NULL ?
			pData->pFont : xuiGetDefaultFont(pWidget->pContext));
		if ( iHandled ) return XUI_OK;
	}
	iFill = ((pSlot->iFlags & XUI_INVENTORY_SLOT_EMPTY) != 0u) ? pResolved->tColors.iEmptyColor : pResolved->tColors.iSlotColor;
	if ( (iState & XUI_INVENTORY_STATE_SELECTED) != 0u ) iFill = pResolved->tColors.iSelectedColor;
	else if ( (iState & XUI_INVENTORY_STATE_ACTIVE) != 0u ) iFill = pResolved->tColors.iActiveColor;
	else if ( (iState & XUI_INVENTORY_STATE_HOVER) != 0u ) iFill = pResolved->tColors.iHoverColor;
	iRet = __xuiInventoryDrawRectFill(pProxy, pDraw, tSlot, iFill);
	if ( iRet != XUI_OK ) return iRet;
	iBorder = (pSlot->iQualityColor != 0u) ? pSlot->iQualityColor : pResolved->tColors.iBorderColor;
	if ( (pSlot->iFlags & XUI_INVENTORY_SLOT_HIGHLIGHT) != 0u ) {
		iBorder = pResolved->tColors.iQualityColor;
	}
	iRet = __xuiInventoryDrawStroke(pProxy, pDraw, tSlot, pResolved->tLayout.fBorderWidth, iBorder);
	if ( iRet != XUI_OK ) return iRet;
	if ( (pSlot->pIcon != NULL) && (pProxy->drawSurface != NULL) ) {
		memset(&tSurfaceDesc, 0, sizeof(tSurfaceDesc));
		if ( pProxy->surfaceGetDesc != NULL ) {
			(void)pProxy->surfaceGetDesc(pProxy, pSlot->pIcon, &tSurfaceDesc);
		}
		tSrc = pSlot->tIconSrc;
		if ( (tSrc.fW <= 0.0f) || (tSrc.fH <= 0.0f) ) {
			tSrc.fX = 0.0f;
			tSrc.fY = 0.0f;
			tSrc.fW = (tSurfaceDesc.iWidth > 0) ? (float)tSurfaceDesc.iWidth : pResolved->tLayout.fSlotSize;
			tSrc.fH = (tSurfaceDesc.iHeight > 0) ? (float)tSurfaceDesc.iHeight : pResolved->tLayout.fSlotSize;
		}
		tIcon = xuiInternalInsetRect(tSlot, pResolved->tLayout.fIconPadding);
		iRet = pProxy->drawSurface(pProxy, pDraw, pSlot->pIcon, tSrc, xuiInternalSnapRect(tIcon), (pSlot->iIconTint != 0u) ? pSlot->iIconTint : XUI_COLOR_WHITE, 0);
		if ( iRet != XUI_OK ) return iRet;
	} else if ( pSlot->sText[0] != '\0' ) {
		tText = xuiInternalInsetRect(tSlot, 5.0f);
		iTextColor = ((iState & XUI_WIDGET_STATE_DISABLED) != 0u) ? pResolved->tColors.iMutedTextColor : pResolved->tColors.iTextColor;
		iRet = __xuiInventoryDrawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pResolved->pFont, .sText=pSlot->sText, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tText, iTextColor, XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( ((pSlot->iFlags & XUI_INVENTORY_SLOT_ANIMATION) != 0u) || pSlot->pAnimation != NULL ) {
		if ( !__xuiInventoryPaintCurrent(pWidget, pData, iSlotRevision) ) {
			*pInterrupted = true;
			return XUI_OK;
		}
		const xui_inventory_slot_painter_t* pPainter = __xuiInventoryFindPainter(pData, iSlot);
		if ( pPainter != NULL || pData->onRenderAnimation != NULL || pData->onRenderAnimationOwned != NULL ) {
			xui_rect_t tAnimation;
			float fScale;

			tAnimation = tSlot;
			fScale = (pSlot->fAnimationScale > 0.0f) ? pSlot->fAnimationScale : 1.0f;
			if ( fScale != 1.0f ) {
				float fW;
				float fH;

				fW = tSlot.fW * fScale;
				fH = tSlot.fH * fScale;
				tAnimation.fX = tSlot.fX + (tSlot.fW - fW) * 0.5f;
				tAnimation.fY = tSlot.fY + (tSlot.fH - fH) * 0.5f;
				tAnimation.fW = fW;
				tAnimation.fH = fH;
			}
			tAnimation = xuiInternalSnapRect(tAnimation);
			uint32_t iTint = pSlot->iAnimationTint != 0u ? pSlot->iAnimationTint : XUI_COLOR_WHITE;
			if ( pPainter != NULL ) {
				iRet = __xuiInventoryInvokeSlotPainter(pWidget, *pPainter, pSlot, pDraw, tAnimation, iState, iTint);
			} else {
				xui_inventory_animation_render_proc onRender = pData->onRenderAnimation;
				xui_inventory_animation_layer_proc onRenderOwned = pData->onRenderAnimationOwned;
				void* pUser = pData->pRenderAnimationUser;
				xui_callback_snapshot_t tSnapshot = {0};
				iRet = xuiInternalCallbackSnapshotBeginReturned(pWidget, &pData->onRenderAnimationOwned, &pUser, &tSnapshot);
				if ( iRet != XUI_OK ) return iRet;
				if ( __xuiInventoryPaintCurrent(pWidget, pData, iSlotRevision) ) {
					iRet = onRenderOwned != NULL ?
						onRenderOwned(pWidget, iSlot, pSlot, pDraw, tAnimation, iState, pSlot->iAnimationFlags, iTint, pUser) :
						onRender(pWidget, iSlot, pSlot, pSlot->pAnimation, pDraw, tAnimation, iState, pSlot->iAnimationFlags, iTint, pUser);
				}
				iRet = xuiInternalCallbackSnapshotEnd(&tSnapshot, iRet);
			}
			if ( iRet != XUI_OK ) return iRet;
			if ( !__xuiInventoryPaintCurrent(pWidget, pData, iSlotRevision) ) {
				*pInterrupted = true;
				return XUI_OK;
			}
			pResolved->pFont = __xuiInventoryStyleFont(pWidget, pData->pFont != NULL ?
				pData->pFont : xuiGetDefaultFont(pWidget->pContext));
		}
	}
	fCooldownRate = __xuiInventoryClampFloat(pSlot->fCooldownRate, 0.0f, 1.0f);
	if ( ((pSlot->iFlags & XUI_INVENTORY_SLOT_COOLDOWN) != 0u) && (fCooldownRate > 0.0f) ) {
		if ( (pSlot->iFlags & XUI_INVENTORY_SLOT_COOLDOWN_RADIAL) != 0u ) {
			iRet = __xuiInventoryDrawCooldownRadial(pProxy, pDraw, tSlot, fCooldownRate, pResolved->tColors.iCooldownColor);
			if ( iRet == XUI_ERROR_UNSUPPORTED ) {
				iRet = __xuiInventoryDrawCooldownRect(pProxy, pDraw, tSlot, fCooldownRate, pResolved->tColors.iCooldownColor);
			}
		} else {
			iRet = __xuiInventoryDrawCooldownRect(pProxy, pDraw, tSlot, fCooldownRate, pResolved->tColors.iCooldownColor);
		}
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( ((pSlot->iFlags & XUI_INVENTORY_SLOT_DURABILITY) != 0u) && (pSlot->fDurabilityRate > 0.0f) ) {
		tBar = (xui_rect_t){tSlot.fX + 5.0f, tSlot.fY + tSlot.fH - 6.0f, (tSlot.fW - 10.0f) * pSlot->fDurabilityRate, 3.0f};
		iRet = __xuiInventoryDrawFill(pProxy, pDraw, tBar, pResolved->tColors.iDurabilityColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( pSlot->sHotkey[0] != '\0' ) {
		tText = (xui_rect_t){tSlot.fX + 4.0f, tSlot.fY + 2.0f, tSlot.fW - 8.0f, 14.0f};
		iRet = __xuiInventoryDrawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pResolved->pFont, .sText=pSlot->sHotkey, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_TOP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tText, pResolved->tColors.iHotkeyColor, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_TOP);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( pSlot->iCount > 1 ) {
		snprintf(sCount, sizeof(sCount), "%d", pSlot->iCount);
		tText = (xui_rect_t){tSlot.fX + 2.0f, tSlot.fY + tSlot.fH - 17.0f, tSlot.fW - 5.0f, 15.0f};
		iRet = __xuiInventoryDrawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pResolved->pFont, .sText=sCount, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_RIGHT | XUI_TEXT_ALIGN_BOTTOM) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tText, pResolved->tColors.iCountColor, XUI_TEXT_ALIGN_RIGHT | XUI_TEXT_ALIGN_BOTTOM);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( (pSlot->iFlags & XUI_INVENTORY_SLOT_LOCKED) != 0u ) {
		iRet = __xuiInventoryDrawRectFill(pProxy, pDraw, tSlot, pResolved->tColors.iLockedColor);
		if ( iRet != XUI_OK ) return iRet;
	} else if ( (iState & XUI_WIDGET_STATE_DISABLED) != 0u ) {
		iRet = __xuiInventoryDrawRectFill(pProxy, pDraw, tSlot, pResolved->tColors.iDisabledColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( (iState & XUI_INVENTORY_STATE_DROP_TARGET) != 0u ) {
		iRet = __xuiInventoryDrawStroke(pProxy, pDraw, xuiInternalInsetRect(tSlot, 1.0f), 2.0f, pResolved->tColors.iDropColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( (iState & XUI_INVENTORY_STATE_DRAG_SOURCE) != 0u ) {
		iRet = __xuiInventoryDrawRectFill(pProxy, pDraw, tSlot, pResolved->tColors.iDragColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( ((iState & XUI_INVENTORY_STATE_CURRENT) != 0u) &&
	     (xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget) &&
	     xuiWidgetGetEffectiveEnabled(pWidget) ) {
		iRet = __xuiInventoryDrawStroke(pProxy, pDraw, xuiInternalInsetRect(tSlot, 1.0f), 1.0f, pResolved->tColors.iFocusColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiInventoryDrawDragPreview(xui_proxy pProxy, xui_draw_context pDraw, xui_inventory_grid_data_t* pData, const xui_inventory_grid_style_t* pResolved)
{
	const xui_inventory_slot_t* pSlot;
	xui_inventory_slot_t tSlotData;
	xui_surface_desc_t tSurfaceDesc;
	xui_rect_t tSlot;
	xui_rect_t tIcon;
	xui_rect_t tSrc;
	xui_rect_t tText;
	char sCount[32];
	int iRet;

	if ( (pData == NULL) || (pResolved == NULL) || !pData->bDragging ||
	     (pData->iDragSource < 0) || (pData->iDragSource >= pData->iSlotCount) ) {
		return XUI_OK;
	}
	tSlotData = pData->arrSlots[pData->iDragSource];
	pSlot = &tSlotData;
	(void)__xuiInventorySyncSlotIcon(pProxy, pData, pData->iDragSource);
	tSlot = xuiInternalSnapRect((xui_rect_t){
		pData->fDragX - pResolved->tLayout.fSlotSize * 0.5f,
		pData->fDragY - pResolved->tLayout.fSlotSize * 0.5f,
		pResolved->tLayout.fSlotSize,
		pResolved->tLayout.fSlotSize
	});
	iRet = __xuiInventoryDrawRectFill(pProxy, pDraw, tSlot, pResolved->tColors.iDragColor);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiInventoryDrawStroke(pProxy, pDraw, tSlot, 1.0f, (pSlot->iQualityColor != 0u) ? pSlot->iQualityColor : pResolved->tColors.iFocusColor);
	if ( iRet != XUI_OK ) return iRet;
	if ( (pSlot->pIcon != NULL) && (pProxy != NULL) && (pProxy->drawSurface != NULL) ) {
		memset(&tSurfaceDesc, 0, sizeof(tSurfaceDesc));
		if ( pProxy->surfaceGetDesc != NULL ) {
			(void)pProxy->surfaceGetDesc(pProxy, pSlot->pIcon, &tSurfaceDesc);
		}
		tSrc = pSlot->tIconSrc;
		if ( (tSrc.fW <= 0.0f) || (tSrc.fH <= 0.0f) ) {
			tSrc.fX = 0.0f;
			tSrc.fY = 0.0f;
			tSrc.fW = (tSurfaceDesc.iWidth > 0) ? (float)tSurfaceDesc.iWidth : pResolved->tLayout.fSlotSize;
			tSrc.fH = (tSurfaceDesc.iHeight > 0) ? (float)tSurfaceDesc.iHeight : pResolved->tLayout.fSlotSize;
		}
		tIcon = xuiInternalInsetRect(tSlot, pResolved->tLayout.fIconPadding);
		iRet = pProxy->drawSurface(pProxy, pDraw, pSlot->pIcon, tSrc, xuiInternalSnapRect(tIcon), (pSlot->iIconTint != 0u) ? pSlot->iIconTint : XUI_COLOR_WHITE, 0);
		if ( iRet != XUI_OK ) return iRet;
	} else if ( pSlot->sText[0] != '\0' ) {
		tText = xuiInternalInsetRect(tSlot, 5.0f);
		iRet = __xuiInventoryDrawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pResolved->pFont, .sText=pSlot->sText, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tText, pResolved->tColors.iTextColor, XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( pSlot->iCount > 1 ) {
		snprintf(sCount, sizeof(sCount), "%d", pSlot->iCount);
		tText = (xui_rect_t){tSlot.fX + 2.0f, tSlot.fY + tSlot.fH - 17.0f, tSlot.fW - 5.0f, 15.0f};
		iRet = __xuiInventoryDrawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pResolved->pFont, .sText=sCount, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_RIGHT | XUI_TEXT_ALIGN_BOTTOM) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tText, pResolved->tColors.iCountColor, XUI_TEXT_ALIGN_RIGHT | XUI_TEXT_ALIGN_BOTTOM);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiInventoryCacheRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_inventory_grid_data_t* pData;
	xui_inventory_grid_style_t tResolved;
	xui_inventory_visible_range_t tRange;
	xui_proxy pProxy;
	xui_rect_t tViewport;
	xui_rect_t tSlot;
	xui_rect_t tOldClip;
	int bHadClip = 0;
	bool bRestoreClip = false;
	int iRow;
	int iColumn;
	int iSlot;
	int iPainted;
	int iRet;

	(void)iStateId;
	(void)pUser;
	if ( (pWidget == NULL) || (pDraw == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	if ( pProxy == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	__xuiInventoryResolve(pWidget, pData, &tResolved);
	iRet = __xuiInventorySyncLayout(pWidget, pData, &tResolved);
	if ( iRet != XUI_OK ) return iRet;
	tViewport = xuiWidgetGetContentRect(pWidget);
	iRet = __xuiInventoryDrawFill(pProxy, pDraw, tViewport, tResolved.tColors.iBackgroundColor);
	if ( iRet != XUI_OK ) return iRet;
	__xuiInventoryClearVisibleRange(&pData->tLastPaintRange);
	pData->iLastPaintSlotCount = 0;
	iRet = __xuiInventoryComputeVisibleRange(pWidget, pData, &tResolved, &tRange);
	if ( iRet != XUI_OK ) return iRet;
	if ( tRange.iSlotCount <= 0 ) {
		pData->tLastPaintRange = tRange;
		if ( !pData->bDragging || tViewport.fW <= 0.0f || tViewport.fH <= 0.0f ) return XUI_OK;
	}
	if ( pProxy->drawClipGet != NULL && pProxy->drawClipSet != NULL && pProxy->drawClipClear != NULL ) {
		iRet = pProxy->drawClipGet(pProxy, pDraw, &tOldClip, &bHadClip);
		if ( iRet != XUI_OK ) return iRet;
		xui_rect_t tClip = bHadClip ? __xuiInventoryIntersectRect(tViewport, tOldClip) : tViewport;
		if ( tClip.fW <= 0.0f || tClip.fH <= 0.0f ) return XUI_OK;
		iRet = pProxy->drawClipSet(pProxy, pDraw, tClip);
		if ( iRet != XUI_OK ) return iRet;
		bRestoreClip = true;
	}
	iPainted = 0;
	bool bInterrupted = false;
	for ( iRow = tRange.iFirstRow; iRow >= 0 && iRow <= tRange.iLastRow; iRow++ ) {
		int iRowStart = iRow * pData->iResolvedColumns;
		for ( iColumn = tRange.iFirstColumn; iColumn <= tRange.iLastColumn; iColumn++ ) {
			if ( iColumn >= pData->iSlotCount - iRowStart ) break;
			iSlot = iRowStart + iColumn;
			tSlot = __xuiInventorySlotLocalRect(pWidget, pData, &tResolved, iSlot);
			if ( (tSlot.fX + tSlot.fW <= tViewport.fX) ||
			     (tSlot.fY + tSlot.fH <= tViewport.fY) ||
			     (tSlot.fX >= tViewport.fX + tViewport.fW) ||
			     (tSlot.fY >= tViewport.fY + tViewport.fH) ) {
				continue;
			}
			iRet = __xuiInventoryDrawSlot(pWidget, pProxy, pDraw, pData, &tResolved, iSlot, &bInterrupted);
			if ( iRet != XUI_OK || bInterrupted ) goto restore;
			iPainted++;
		}
	}
	tRange.iPaintSlotCount = iPainted;
	pData->tLastPaintRange = tRange;
	pData->iLastPaintSlotCount = iPainted;
	iRet = __xuiInventoryDrawDragPreview(pProxy, pDraw, pData, &tResolved);
restore:
	if ( bRestoreClip ) {
		int iClipRet = bHadClip ? pProxy->drawClipSet(pProxy, pDraw, tOldClip) : pProxy->drawClipClear(pProxy, pDraw);
		if ( iRet == XUI_OK ) iRet = iClipRet;
	}
	return iRet;
}

static int __xuiInventoryPointerMatches(const xui_inventory_grid_data_t* pData, const xui_event_t* pEvent)
{
	return (pData != NULL) && (pEvent != NULL) && pData->bPointerDown &&
	       (pData->iActivePointerId == pEvent->iPointerId) &&
	       (pData->iActivePointerType == pEvent->iPointerType);
}

static int __xuiInventoryHasEventCapture(xui_widget pWidget, const xui_event_t* pEvent)
{
	return xuiGetPointerCaptureEx(xuiWidgetGetContext(pWidget), pEvent->iPointerId, pEvent->iPointerType) == pWidget;
}

static int __xuiInventoryCancelPointer(xui_widget pWidget, xui_inventory_grid_data_t* pData, int bReleaseCapture)
{
	xui_context pContext;
	uint64_t iPointerId;
	int iPointerType;
	int bChanged;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	iPointerId = pData->iActivePointerId;
	iPointerType = pData->iActivePointerType;
	bChanged = pData->bPointerDown || pData->bDragging ||
	           (pData->iActiveSlot >= 0) || (pData->iDragSource >= 0) ||
	           (pData->iDropTarget >= 0) || (pData->iDropMode != XUI_INVENTORY_DROP_NONE);
	if ( bReleaseCapture &&
	     (xuiGetPointerCaptureEx(pContext, iPointerId, iPointerType) == pWidget) ) {
		iRet = xuiReleasePointerCaptureEx(pContext, iPointerId, iPointerType, pWidget);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiInventoryDataAlive(pWidget, pData) ) return XUI_OK;
	}
	pData->bPointerDown = 0;
	pData->bDragging = 0;
	pData->iActiveSlot = -1;
	pData->iDragSource = -1;
	pData->iDropTarget = -1;
	pData->iDropMode = XUI_INVENTORY_DROP_NONE;
	pData->iActivePointerId = 0;
	pData->iActivePointerType = XUI_POINTER_TYPE_MOUSE;
	if ( !bChanged || !__xuiInventoryDataAlive(pWidget, pData) ) return XUI_OK;
	iRet = __xuiInventoryInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	return iRet;
}

static int __xuiInventoryPointerMove(xui_widget pWidget, xui_inventory_grid_data_t* pData, const xui_event_t* pEvent)
{
	xui_inventory_grid_style_t tResolved;
	xui_inventory_hit_t tHit;
	xui_rect_t tWorld;
	float fDX;
	float fDY;
	float fOldDragX;
	float fOldDragY;
	int iOldDrop;
	int bCanDrag;
	int iRet;

	if ( (pEvent == NULL) || (pEvent->iPhase == XUI_EVENT_PHASE_CAPTURE) ) {
		return XUI_OK;
	}
	if ( !__xuiInventoryCanInteract(pWidget) ) {
		if ( pData->bPointerDown ) {
			iRet = __xuiInventoryCancelPointer(pWidget, pData, 1);
			if ( iRet != XUI_OK ) return iRet;
			if ( !__xuiInventoryDataAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
		}
		return __xuiInventorySetHover(pWidget, pData, -1);
	}
	if ( pData->bPointerDown && !__xuiInventoryPointerMatches(pData, pEvent) ) {
		return XUI_EVENT_DISPATCH_STOP;
	}
	if ( pData->bPointerDown && !__xuiInventoryHasEventCapture(pWidget, pEvent) ) {
		iRet = __xuiInventoryCancelPointer(pWidget, pData, 0);
		return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	}
	if ( pData->bPointerDown && (pData->iActivePointerType == XUI_POINTER_TYPE_MOUSE) &&
	     ((pEvent->iButtons & XUI_POINTER_BUTTON_LEFT) == 0u) ) {
		iRet = __xuiInventoryCancelPointer(pWidget, pData, 1);
		return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	}
	iRet = __xuiInventoryHitWorld(pWidget, pData, pEvent->fX, pEvent->fY, true, &tHit);
	if ( iRet != XUI_OK ) return iRet;
	if ( pData->bPointerDown && (pData->iActiveSlot >= 0) && ((pEvent->iButtons & XUI_POINTER_BUTTON_LEFT) != 0u) ) {
		__xuiInventoryResolve(pWidget, pData, &tResolved);
		fDX = pEvent->fX - pData->fPressX;
		fDY = pEvent->fY - pData->fPressY;
		if ( !pData->bDragging && ((fDX * fDX + fDY * fDY) >= (tResolved.tLayout.fDragThreshold * tResolved.tLayout.fDragThreshold)) ) {
			bCanDrag = 1;
			if ( pData->onDrag != NULL ) {
				XUI_INTERNAL_CALLBACK_RESULT(pWidget, pData->onDrag, xui_inventory_drag_proc, pData->pDragUser,
					bCanDrag, 0, pWidget, pData->iActiveSlot);
			}
			if ( !__xuiInventoryDataAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
			if ( !__xuiInventoryPointerMatches(pData, pEvent) ) return XUI_EVENT_DISPATCH_STOP;
			if ( !__xuiInventoryHasEventCapture(pWidget, pEvent) ) {
				iRet = __xuiInventoryCancelPointer(pWidget, pData, 0);
				return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
			}
			if ( !__xuiInventoryCanInteract(pWidget) ) {
				iRet = __xuiInventoryCancelPointer(pWidget, pData, 1);
				return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
			}
			if ( bCanDrag &&
			     (pData->iActiveSlot >= 0) && (pData->iActiveSlot < pData->iSlotCount) &&
			     __xuiInventorySlotEnabled(&pData->arrSlots[pData->iActiveSlot]) ) {
				pData->bDragging = 1;
				pData->iDragSource = pData->iActiveSlot;
				__xuiInventoryIncrementCounter(&pData->iDragCount);
			}
		}
		if ( pData->bDragging ) {
			iOldDrop = pData->iDropTarget;
			fOldDragX = pData->fDragX;
			fOldDragY = pData->fDragY;
			tWorld = xuiWidgetGetWorldRect(pWidget);
			pData->fDragX = pEvent->fX - tWorld.fX;
			pData->fDragY = pEvent->fY - tWorld.fY;
			pData->iDropTarget = (tHit.iSlot >= 0 && tHit.iSlot < pData->iSlotCount && tHit.iSlot != pData->iDragSource &&
			                         __xuiInventorySlotEnabled(&pData->arrSlots[tHit.iSlot])) ? tHit.iSlot : -1;
			pData->iDropMode = (pData->iDropTarget >= 0) ? __xuiInventorySuggestedDropMode(&pData->arrSlots[pData->iDragSource], &pData->arrSlots[pData->iDropTarget]) : XUI_INVENTORY_DROP_NONE;
			if ( (iOldDrop != pData->iDropTarget) || (fOldDragX != pData->fDragX) || (fOldDragY != pData->fDragY) ) {
				iRet = __xuiInventoryInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
				if ( iRet != XUI_OK ) return iRet;
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
	}
	return __xuiInventorySetHover(pWidget, pData, tHit.iSlot < pData->iSlotCount ? tHit.iSlot : -1);
}

static int __xuiInventoryPointerDown(xui_widget pWidget, xui_inventory_grid_data_t* pData, const xui_event_t* pEvent)
{
	xui_inventory_hit_t tHit;
	xui_context pContext;
	int iRet;
	int iCleanupRet;

	if ( (pEvent == NULL) || (pEvent->iPhase == XUI_EVENT_PHASE_CAPTURE) ||
	     !__xuiInventoryCanInteract(pWidget) ) {
		return XUI_OK;
	}
	if ( pData->bPointerDown && !__xuiInventoryPointerMatches(pData, pEvent) ) return XUI_EVENT_DISPATCH_STOP;
	pContext = xuiWidgetGetContext(pWidget);
	if ( pEvent->iButton == XUI_POINTER_BUTTON_LEFT ) {
		iRet = xuiSetFocusWidget(pContext, pWidget);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiInventoryDataAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
		if ( !__xuiInventoryCanInteract(pWidget) ) {
			return XUI_EVENT_DISPATCH_STOP;
		}
		iRet = __xuiInventoryHitWorld(pWidget, pData, pEvent->fX, pEvent->fY, true, &tHit);
		if ( iRet != XUI_OK ) return iRet;
		if ( (tHit.iSlot < 0) || !__xuiInventorySlotEnabled(&pData->arrSlots[tHit.iSlot]) ) {
			iRet = __xuiInventorySetHover(pWidget, pData, tHit.iSlot);
			if ( iRet != XUI_OK ) return iRet;
			return XUI_EVENT_DISPATCH_STOP;
		}
		iRet = xuiSetPointerCaptureEx(pContext, pEvent->iPointerId, pEvent->iPointerType, pWidget);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiInventoryDataAlive(pWidget, pData) ||
		     !__xuiInventoryHasEventCapture(pWidget, pEvent) ) return XUI_EVENT_DISPATCH_STOP;
		if ( !__xuiInventoryCanInteract(pWidget) ||
		     (tHit.iSlot < 0) || (tHit.iSlot >= pData->iSlotCount) ) {
			iCleanupRet = xuiReleasePointerCaptureEx(pContext, pEvent->iPointerId, pEvent->iPointerType, pWidget);
			return (iCleanupRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iCleanupRet;
		}
		pData->bPointerDown = 1;
		pData->bDragging = 0;
		pData->iActiveSlot = tHit.iSlot;
		pData->iDragSource = -1;
		pData->iDropTarget = -1;
		pData->iDropMode = XUI_INVENTORY_DROP_NONE;
		pData->fPressX = pEvent->fX;
		pData->fPressY = pEvent->fY;
		pData->fDragX = pEvent->fX - xuiWidgetGetWorldRect(pWidget).fX;
		pData->fDragY = pEvent->fY - xuiWidgetGetWorldRect(pWidget).fY;
		pData->iActivePointerId = pEvent->iPointerId;
		pData->iActivePointerType = pEvent->iPointerType;
		iRet = __xuiInventoryInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		if ( iRet != XUI_OK ) {
			iCleanupRet = __xuiInventoryCancelPointer(pWidget, pData, 1);
			return (iCleanupRet != XUI_OK) ? iCleanupRet : iRet;
		}
		iRet = __xuiInventorySetHover(pWidget, pData, tHit.iSlot);
		if ( iRet != XUI_OK ) {
			iCleanupRet = __xuiInventoryCancelPointer(pWidget, pData, 1);
			return (iCleanupRet != XUI_OK) ? iCleanupRet : iRet;
		}
		if ( tHit.iSlot >= 0 ) {
			iRet = __xuiInventorySelectSlot(pWidget, pData, tHit.iSlot, pEvent->iModifiers, false);
			if ( iRet != XUI_OK ) {
				iCleanupRet = __xuiInventoryCancelPointer(pWidget, pData, 1);
				return (iCleanupRet != XUI_OK) ? iCleanupRet : iRet;
			}
			if ( !__xuiInventoryDataAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
			if ( !__xuiInventoryPointerMatches(pData, pEvent) ) return XUI_EVENT_DISPATCH_STOP;
			if ( !__xuiInventoryHasEventCapture(pWidget, pEvent) ) {
				iCleanupRet = __xuiInventoryCancelPointer(pWidget, pData, 0);
				return (iCleanupRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iCleanupRet;
			}
			if ( !__xuiInventoryCanInteract(pWidget) ) {
				iCleanupRet = __xuiInventoryCancelPointer(pWidget, pData, 1);
				return (iCleanupRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iCleanupRet;
			}
			if ( (pData->iActiveSlot < 0) || (pData->iActiveSlot >= pData->iSlotCount) ||
			     !__xuiInventorySlotEnabled(&pData->arrSlots[pData->iActiveSlot]) ) {
				iCleanupRet = __xuiInventoryCancelPointer(pWidget, pData, 1);
				return (iCleanupRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iCleanupRet;
			}
		}
		return XUI_EVENT_DISPATCH_STOP;
	}
	if ( pEvent->iButton == XUI_POINTER_BUTTON_RIGHT ) {
		iRet = xuiSetFocusWidget(pContext, pWidget);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiInventoryDataAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
		if ( !__xuiInventoryCanInteract(pWidget) ) {
			return XUI_EVENT_DISPATCH_STOP;
		}
		iRet = __xuiInventoryHitWorld(pWidget, pData, pEvent->fX, pEvent->fY, true, &tHit);
		if ( iRet != XUI_OK ) return iRet;
		if ( tHit.iSlot >= 0 ) {
			iRet = __xuiInventorySelectSlot(pWidget, pData, tHit.iSlot, 0, false);
			if ( iRet != XUI_OK ) return iRet;
			if ( !__xuiInventoryDataAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
		}
		return XUI_EVENT_DISPATCH_STOP;
	}
	return XUI_OK;
}

static int __xuiInventoryPointerUp(xui_widget pWidget, xui_inventory_grid_data_t* pData, const xui_event_t* pEvent)
{
	xui_inventory_hit_t tHit;
	int iFrom;
	int iTo;
	int iMode;
	int iAccept;
	int bDragging;
	int iActiveSlot;
	xui_inventory_drop_proc onDrop;
	void* pDropUser;
	xui_callback_snapshot_t tDrop = {0};
	int iRet;

	if ( (pEvent == NULL) || (pEvent->iPhase == XUI_EVENT_PHASE_CAPTURE) ) {
		return XUI_OK;
	}
	if ( (pEvent->iButton != XUI_POINTER_BUTTON_LEFT) || !__xuiInventoryPointerMatches(pData, pEvent) ) return XUI_OK;
	/* Capture-lost can still be queued behind a release addressed to the old owner. */
	if ( !__xuiInventoryHasEventCapture(pWidget, pEvent) ) {
		iRet = __xuiInventoryCancelPointer(pWidget, pData, 0);
		return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	}
	if ( !__xuiInventoryCanInteract(pWidget) ) {
		iRet = __xuiInventoryCancelPointer(pWidget, pData, 1);
		return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	}
	iFrom = pData->iDragSource;
	bDragging = pData->bDragging;
	iActiveSlot = pData->iActiveSlot;
	iRet = __xuiInventoryHitWorld(pWidget, pData, pEvent->fX, pEvent->fY, true, &tHit);
	if ( iRet != XUI_OK ) return iRet;
	iTo = tHit.iSlot;
	if ( iTo == iFrom || (iTo >= 0 && !__xuiInventorySlotEnabled(&pData->arrSlots[iTo])) ) iTo = -1;
	/* Capture the publisher before releasing pointer capture, which can reenter. */
	onDrop = pData->onDrop;
	pDropUser = pData->pDropUser;
	if ( bDragging && iFrom >= 0 && iTo >= 0 && onDrop != NULL &&
	     xuiInternalCallbackSlotOwned(pWidget, &pData->onDrop) &&
	     xuiInternalCallbackSnapshotBeginReported(pWidget, &pData->onDrop, &pDropUser, &tDrop) != XUI_OK ) {
		onDrop = NULL;
	}
	if ( !__xuiInventoryDataAlive(pWidget, pData) ) goto stop;
	if ( !__xuiInventoryPointerMatches(pData, pEvent) ) goto stop;
	if ( !__xuiInventoryHasEventCapture(pWidget, pEvent) ) {
		iRet = __xuiInventoryCancelPointer(pWidget, pData, 0);
		goto done;
	}
	iRet = __xuiInventoryCancelPointer(pWidget, pData, 1);
	if ( iRet != XUI_OK ) goto done;
	if ( !__xuiInventoryDataAlive(pWidget, pData) || !__xuiInventoryCanInteract(pWidget) ) goto stop;
	iRet = __xuiInventorySetHover(pWidget, pData, tHit.iSlot < pData->iSlotCount ? tHit.iSlot : -1);
	if ( iRet != XUI_OK ) goto done;
	if ( bDragging && iFrom >= 0 && iFrom < pData->iSlotCount &&
	     iTo >= 0 && iTo < pData->iSlotCount && onDrop != NULL &&
	     __xuiInventorySlotEnabled(&pData->arrSlots[iFrom]) &&
	     __xuiInventorySlotEnabled(&pData->arrSlots[iTo]) ) {
		iMode = __xuiInventorySuggestedDropMode(&pData->arrSlots[iFrom], &pData->arrSlots[iTo]);
		iAccept = onDrop(pWidget, iFrom, iTo, iMode, pDropUser);
		iRet = xuiInternalCallbackSnapshotEnd(&tDrop, XUI_OK);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiInventoryDataAlive(pWidget, pData) ) goto stop;
		if ( iAccept ) {
			__xuiInventoryIncrementCounter(&pData->iDropCount);
			__xuiInventoryIncrementCounter(&pData->iChangeCount);
		}
	}
	if ( !bDragging && (tHit.iSlot >= 0) && (tHit.iSlot < pData->iSlotCount) && (tHit.iSlot == iActiveSlot) &&
	     __xuiInventorySlotEnabled(&pData->arrSlots[tHit.iSlot]) ) {
		__xuiInventoryNotifyActivate(pWidget, pData, tHit.iSlot, pEvent->iButton);
	}
stop:
	iRet = XUI_OK;
done:
	iRet = xuiInternalCallbackSnapshotEnd(&tDrop, iRet);
	return iRet == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
}

static int __xuiInventoryContextMenu(xui_widget pWidget, xui_inventory_grid_data_t* pData, const xui_event_t* pEvent)
{
	xui_inventory_hit_t tHit;
	xui_rect_t tAnchor;
	xui_rect_t tWorld;
	float fX;
	float fY;
	int iRet;

	if ( (pEvent == NULL) || (pEvent->iPhase == XUI_EVENT_PHASE_CAPTURE) ||
	     !__xuiInventoryCanInteract(pWidget) ) {
		return XUI_OK;
	}
	iRet = xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiInventoryDataAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
	if ( !__xuiInventoryCanInteract(pWidget) ) {
		return XUI_EVENT_DISPATCH_STOP;
	}
	memset(&tHit, 0, sizeof(tHit));
	tHit.iSlot = -1;
	tWorld = xuiWidgetGetWorldRect(pWidget);
	tAnchor = tWorld;
	const bool bKeyboard = pEvent->iKey == XUI_KEY_CONTEXT_MENU;
	if ( bKeyboard ) {
		int iSlot = pData->iCurrent;
		if ( iSlot >= 0 && iSlot < pData->iSlotCount && __xuiInventorySlotEnabled(&pData->arrSlots[iSlot]) ) {
			tHit.iSlot = iSlot;
			if ( pData->onContext != NULL ) {
				iRet = xuiInventoryGridEnsureSlotVisible(pWidget, iSlot);
				if ( iRet == XUI_OK ) iRet = xuiInventoryGridGetSlotRect(pWidget, iSlot, &tAnchor);
				if ( iRet != XUI_OK ) return iRet;
				tAnchor.fX += tWorld.fX;
				tAnchor.fY += tWorld.fY;
			}
		}
	} else {
		iRet = __xuiInventoryHitWorld(pWidget, pData, pEvent->fX, pEvent->fY, true, &tHit);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( !bKeyboard && tHit.iSlot >= 0 && !__xuiInventorySelected(&pData->arrSlots[tHit.iSlot]) ) {
		iRet = __xuiInventorySelectSlot(pWidget, pData, tHit.iSlot, 0, false);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiInventoryDataAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
		if ( !__xuiInventoryCanInteract(pWidget) ) {
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( tHit.iSlot >= pData->iSlotCount ) {
			return XUI_EVENT_DISPATCH_STOP;
		}
	}
	xuiInternalContextMenuPoint(pEvent, tAnchor, &fX, &fY);
	__xuiInventoryIncrementCounter(&pData->iContextCount);
	if ( pData->onContext != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onContext, xui_inventory_context_proc, pData->pContextUser, pWidget, tHit.iSlot, fX, fY);
	}
	return XUI_EVENT_DISPATCH_STOP;
}

static int __xuiInventoryFindEnabled(const xui_inventory_grid_data_t* pData, int iStart, int iStep)
{
	int i;

	if ( pData == NULL || iStep == 0 ) return -1;
	for ( i = iStart; i >= 0 && i < pData->iSlotCount; i += iStep ) {
		if ( __xuiInventorySlotEnabled(&pData->arrSlots[i]) ) return i;
	}
	return -1;
}

static int __xuiInventoryMoveFocus(xui_widget pWidget, xui_inventory_grid_data_t* pData, int iSlot)
{
	int iOld;
	int iRet;

	if ( pWidget == NULL || pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iSlot < 0 || iSlot >= pData->iSlotCount || !__xuiInventorySlotEnabled(&pData->arrSlots[iSlot]) ) {
		return XUI_OK;
	}
	iOld = pData->iCurrent;
	if ( iOld == iSlot ) return xuiInventoryGridEnsureSlotVisible(pWidget, iSlot);
	iRet = __xuiInventoryPrepareVisualChange(pWidget, pData, iSlot);
	if ( iRet != XUI_OK ) return iRet;
	pData->iCurrent = iSlot;
	__xuiInventoryIncrementCounter(&pData->iChangeCount);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	return XUI_OK;
}

static int __xuiInventoryMoveKeyboard(xui_widget pWidget, xui_inventory_grid_data_t* pData,
	int iSlot, uint32_t iModifiers)
{
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	/* Navigation can reveal the current slot even after scrolling without changing selection. */
	if ( pData->tLayout.iSelectionMode == XUI_INVENTORY_SELECTION_MULTI ) {
		if ( (iModifiers & XUI_MOD_SHIFT) != 0u && pData->iAnchorSlot >= 0 ) {
			return __xuiInventorySelectRange(pWidget, pData, pData->iAnchorSlot, iSlot, true);
		}
		if ( (iModifiers & XUI_MOD_CTRL) != 0u ) {
			return __xuiInventoryMoveFocus(pWidget, pData, iSlot);
		}
	}
	return __xuiInventorySelectSlot(pWidget, pData, iSlot, 0u, true);
}

static int __xuiInventorySelectAll(xui_widget pWidget, xui_inventory_grid_data_t* pData, int bNotify)
{
	int iNotifySlot;
	int bChanged;
	int iRet;
	int i;

	if ( pWidget == NULL || pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->tLayout.iSelectionMode != XUI_INVENTORY_SELECTION_MULTI ) return XUI_OK;
	bChanged = 0;
	for ( i = 0; i < pData->iSlotCount; i++ ) {
		int bSelected = __xuiInventorySlotEnabled(&pData->arrSlots[i]);
		if ( __xuiInventorySelected(&pData->arrSlots[i]) != bSelected ) bChanged = 1;
	}
	if ( !bChanged ) return XUI_OK;
	iNotifySlot = (pData->iCurrent >= 0 && pData->iCurrent < pData->iSlotCount &&
		__xuiInventorySlotEnabled(&pData->arrSlots[pData->iCurrent])) ? pData->iCurrent :
		__xuiInventoryFindEnabled(pData, 0, 1);
	iRet = __xuiInventoryPrepareVisualChange(pWidget, pData, iNotifySlot);
	if ( iRet != XUI_OK ) return iRet;
	for ( i = 0; i < pData->iSlotCount; i++ ) {
		if ( __xuiInventorySlotEnabled(&pData->arrSlots[i]) ) pData->arrSlots[i].iFlags |= XUI_INVENTORY_SLOT_SELECTED;
		else pData->arrSlots[i].iFlags &= ~XUI_INVENTORY_SLOT_SELECTED;
	}
	pData->iCurrent = iNotifySlot;
	if ( pData->iAnchorSlot < 0 ) pData->iAnchorSlot = iNotifySlot;
	__xuiInventoryIncrementCounter(&pData->iChangeCount);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	if ( bNotify && iNotifySlot >= 0 ) __xuiInventoryNotifySelect(pWidget, pData, iNotifySlot);
	return XUI_OK;
}

static int __xuiInventoryKeyMove(xui_widget pWidget, xui_inventory_grid_data_t* pData, int iDelta, uint32_t iModifiers)
{
	int iTarget;
	int iStep;
	int iRet;

	if ( pData->iSlotCount <= 0 || iDelta == 0 ) return XUI_OK;
	iStep = (iDelta >= 0) ? 1 : -1;
	if ( pData->iCurrent < 0 ) {
		iTarget = __xuiInventoryFindEnabled(pData, 0, 1);
	} else {
		int64_t iRequested = (int64_t)pData->iCurrent + iDelta;
		int iStart = iRequested < 0 ? 0 : (iRequested >= pData->iSlotCount ? pData->iSlotCount - 1 : (int)iRequested);
		iTarget = __xuiInventoryFindEnabled(pData, iStart, iStep);
		if ( iTarget < 0 && (iDelta < -1 || iDelta > 1) ) {
			/* A page ends at the nearest enabled slot before the boundary. */
			iTarget = __xuiInventoryFindEnabled(pData, iStart, -iStep);
			if ( (iTarget - pData->iCurrent) * (int64_t)iStep <= 0 ) iTarget = -1;
		}
	}
	if ( iTarget < 0 ) return XUI_OK;
	iRet = __xuiInventoryMoveKeyboard(pWidget, pData, iTarget, iModifiers);
	return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
}

static int __xuiInventoryGamepadFindTarget(xui_inventory_grid_data_t* pData, int iStart, int iStep, int iMin, int iMax, int bWrap, int bSkipDisabled)
{
	int iTarget;
	int iGuard;

	if ( (pData == NULL) || (iStep == 0) || (iMin > iMax) ) {
		return -1;
	}
	if ( iStart < iMin ) {
		iStart = bWrap ? iMax : iMin;
	} else if ( iStart > iMax ) {
		iStart = bWrap ? iMin : iMax;
	}
	iTarget = iStart;
	iGuard = iMax - iMin + 1;
	while ( iGuard-- > 0 ) {
		if ( (iTarget >= iMin) && (iTarget <= iMax) ) {
			if ( __xuiInventorySlotEnabled(&pData->arrSlots[iTarget]) ) {
				return iTarget;
			}
			if ( !bSkipDisabled ) {
				return -1;
			}
		}
		iTarget += iStep;
		if ( iTarget < iMin ) {
			if ( !bWrap ) return -1;
			iTarget = iMax;
		} else if ( iTarget > iMax ) {
			if ( !bWrap ) return -1;
			iTarget = iMin;
		}
	}
	return -1;
}

static int __xuiInventoryGamepadLastColumnSlot(const xui_inventory_grid_data_t* pData, int iColumn, int iColumns)
{
	int iTarget;

	if ( (pData == NULL) || (iColumns <= 0) || (iColumn < 0) || (iColumn >= iColumns) || (iColumn >= pData->iSlotCount) ) {
		return -1;
	}
	iTarget = ((pData->iSlotCount - 1) / iColumns) * iColumns + iColumn;
	while ( iTarget >= pData->iSlotCount ) {
		iTarget -= iColumns;
	}
	return (iTarget >= 0) ? iTarget : -1;
}

static int __xuiInventoryGamepadFindColumnTarget(xui_inventory_grid_data_t* pData, int iStart, int iColumn, int iColumns, int iStepRows, int bWrap, int bSkipDisabled)
{
	int iTarget;
	int iGuard;

	if ( (pData == NULL) || (iColumns <= 0) || (iStepRows == 0) || (iColumn < 0) || (iColumn >= iColumns) ) {
		return -1;
	}
	iTarget = iStart;
	iGuard = pData->iResolvedRows + 1;
	if ( iGuard < 1 ) iGuard = (pData->iSlotCount / iColumns) + 2;
	while ( iGuard-- > 0 ) {
		if ( (iTarget >= 0) && (iTarget < pData->iSlotCount) ) {
			if ( __xuiInventorySlotEnabled(&pData->arrSlots[iTarget]) ) {
				return iTarget;
			}
			if ( !bSkipDisabled ) {
				return -1;
			}
		}
		iTarget += iStepRows * iColumns;
		if ( (iTarget < 0) || (iTarget >= pData->iSlotCount) ) {
			if ( !bWrap ) return -1;
			iTarget = (iStepRows > 0) ? iColumn : __xuiInventoryGamepadLastColumnSlot(pData, iColumn, iColumns);
			if ( iTarget < 0 ) return -1;
		}
	}
	return -1;
}

static int __xuiInventoryKeyMoveVertical(xui_widget pWidget, xui_inventory_grid_data_t* pData,
	int iStepRows, uint32_t iModifiers)
{
	int iColumns;
	int iColumn;
	int iTarget;
	int iRet;

	if ( (pData == NULL) || (pData->iSlotCount <= 0) || (iStepRows == 0) ) return XUI_OK;
	iColumns = pData->iResolvedColumns;
	if ( (iColumns <= 0) || (pData->iCurrent < 0) ) {
		return __xuiInventoryKeyMove(pWidget, pData, (iStepRows < 0) ? -1 : 1, iModifiers);
	}
	iColumn = pData->iCurrent % iColumns;
	iTarget = pData->iCurrent + (iStepRows * iColumns);
	iTarget = __xuiInventoryGamepadFindColumnTarget(pData, iTarget, iColumn, iColumns,
		iStepRows, 0, 1);
	if ( iTarget < 0 ) return XUI_EVENT_DISPATCH_STOP;
	iRet = __xuiInventoryMoveKeyboard(pWidget, pData, iTarget, iModifiers);
	return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
}

static int __xuiInventoryGamepadSetTarget(xui_widget pWidget, xui_inventory_grid_data_t* pData, int iTarget, uint32_t iModifiers)
{
	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( (iTarget < 0) || (iTarget >= pData->iSlotCount) || !__xuiInventorySlotEnabled(&pData->arrSlots[iTarget]) ) {
		return XUI_OK;
	}
	if ( (pData->tGamepadProfile.iFlags & XUI_INVENTORY_GAMEPAD_MULTI_SELECT_MODIFIERS) == 0u ) {
		iModifiers = 0u;
	}
	if ( (pData->tGamepadProfile.iFlags & XUI_INVENTORY_GAMEPAD_SELECT_ON_MOVE) != 0u ) {
		return __xuiInventorySelectSlot(pWidget, pData, iTarget, iModifiers, false);
	}
	return __xuiInventorySetCurrentInternal(pWidget, pData, iTarget, 1);
}

static int __xuiInventoryGamepadMoveLinear(xui_widget pWidget, xui_inventory_grid_data_t* pData, int iDelta, uint32_t iModifiers)
{
	int iTarget;
	int iStep;

	if ( (pData == NULL) || (pData->iSlotCount <= 0) || (iDelta == 0) ) {
		return XUI_OK;
	}
	iTarget = (pData->iCurrent >= 0) ? (pData->iCurrent + iDelta) : 0;
	iTarget = __xuiInventoryClampInt(iTarget, 0, pData->iSlotCount - 1);
	iStep = (iDelta >= 0) ? 1 : -1;
	iTarget = __xuiInventoryGamepadFindTarget(pData, iTarget, iStep, 0, pData->iSlotCount - 1, 0, (pData->tGamepadProfile.iFlags & XUI_INVENTORY_GAMEPAD_SKIP_DISABLED) != 0u);
	return __xuiInventoryGamepadSetTarget(pWidget, pData, iTarget, iModifiers);
}

static int __xuiInventoryGamepadMoveHorizontal(xui_widget pWidget, xui_inventory_grid_data_t* pData, int iDelta, uint32_t iModifiers)
{
	int iColumns;
	int iRowStart;
	int iRowEnd;
	int iTarget;
	int iStep;

	if ( (pData == NULL) || (pData->iSlotCount <= 0) ) {
		return XUI_OK;
	}
	if ( (pData->tGamepadProfile.iFlags & XUI_INVENTORY_GAMEPAD_WRAP_ROWS) == 0u || pData->iCurrent < 0 ) {
		return __xuiInventoryGamepadMoveLinear(pWidget, pData, iDelta, iModifiers);
	}
	iColumns = pData->iResolvedColumns;
	if ( iColumns <= 0 ) {
		return __xuiInventoryGamepadMoveLinear(pWidget, pData, iDelta, iModifiers);
	}
	iStep = (iDelta >= 0) ? 1 : -1;
	iRowStart = (pData->iCurrent / iColumns) * iColumns;
	iRowEnd = __xuiInventoryMinInt(iRowStart + iColumns - 1, pData->iSlotCount - 1);
	iTarget = pData->iCurrent + iStep;
	if ( iTarget < iRowStart ) {
		iTarget = iRowEnd;
	} else if ( iTarget > iRowEnd ) {
		iTarget = iRowStart;
	}
	iTarget = __xuiInventoryGamepadFindTarget(pData, iTarget, iStep, iRowStart, iRowEnd, 1, (pData->tGamepadProfile.iFlags & XUI_INVENTORY_GAMEPAD_SKIP_DISABLED) != 0u);
	return __xuiInventoryGamepadSetTarget(pWidget, pData, iTarget, iModifiers);
}

static int __xuiInventoryGamepadMoveVertical(xui_widget pWidget, xui_inventory_grid_data_t* pData, int iDelta, uint32_t iModifiers)
{
	int iColumns;
	int iColumn;
	int iTarget;
	int iStepRows;
	int bWrap;
	int bSkipDisabled;

	if ( (pData == NULL) || (pData->iSlotCount <= 0) ) {
		return XUI_OK;
	}
	if ( pData->iCurrent < 0 ) {
		return __xuiInventoryGamepadMoveLinear(pWidget, pData, iDelta, iModifiers);
	}
	iColumns = pData->iResolvedColumns;
	if ( iColumns <= 0 ) {
		return __xuiInventoryGamepadMoveLinear(pWidget, pData, iDelta, iModifiers);
	}
	iColumn = pData->iCurrent % iColumns;
	iStepRows = (iDelta >= 0) ? 1 : -1;
	bWrap = ((pData->tGamepadProfile.iFlags & XUI_INVENTORY_GAMEPAD_WRAP_COLUMNS) != 0u);
	bSkipDisabled = ((pData->tGamepadProfile.iFlags & XUI_INVENTORY_GAMEPAD_SKIP_DISABLED) != 0u);
	iTarget = pData->iCurrent + (iStepRows * iColumns);
	if ( iTarget < 0 ) {
		if ( !bWrap ) return XUI_OK;
		iTarget = __xuiInventoryGamepadLastColumnSlot(pData, iColumn, iColumns);
	} else if ( iTarget >= pData->iSlotCount ) {
		if ( !bWrap ) return XUI_OK;
		iTarget = iColumn;
	}
	iTarget = __xuiInventoryGamepadFindColumnTarget(pData, iTarget, iColumn, iColumns,
		iStepRows, bWrap, bSkipDisabled);
	return __xuiInventoryGamepadSetTarget(pWidget, pData, iTarget, iModifiers);
}

static int __xuiInventoryGamepadOpenContext(xui_widget pWidget, xui_inventory_grid_data_t* pData)
{
	xui_rect_t tSlot;
	xui_rect_t tWorld;
	float fX;
	float fY;
	int iSlot;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iSlot = pData->iCurrent;
	if ( (iSlot < 0) || (iSlot >= pData->iSlotCount) ) {
		return XUI_OK;
	}
	if ( !__xuiInventorySelected(&pData->arrSlots[iSlot]) ) {
		iRet = __xuiInventorySelectSlot(pWidget, pData, iSlot, 0u, false);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiInventoryDataAlive(pWidget, pData) ) return XUI_OK;
		if ( !__xuiInventoryCanInteract(pWidget) ) return XUI_OK;
		if ( iSlot >= pData->iSlotCount ) return XUI_OK;
	}
	iRet = xuiInventoryGridGetSlotRect(pWidget, iSlot, &tSlot);
	if ( iRet != XUI_OK ) return iRet;
	tWorld = xuiWidgetGetWorldRect(pWidget);
	fX = tWorld.fX + tSlot.fX + tSlot.fW * 0.5f;
	fY = tWorld.fY + tSlot.fY + tSlot.fH * 0.5f;
	__xuiInventoryIncrementCounter(&pData->iContextCount);
	if ( pData->onContext != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onContext, xui_inventory_context_proc, pData->pContextUser, pWidget, iSlot, fX, fY);
	}
	return XUI_OK;
}

static int __xuiInventoryKeyDown(xui_widget pWidget, xui_inventory_grid_data_t* pData, const xui_event_t* pEvent)
{
	xui_inventory_grid_style_t tResolved;
	xui_rect_t tViewport;
	int iRows;
	int iDelta;
	int iTarget;
	int iRet;

	if ( (pEvent == NULL) || (pEvent->iPhase == XUI_EVENT_PHASE_BUBBLE) ||
	     !__xuiInventoryCanInteract(pWidget) ) {
		return XUI_OK;
	}
	__xuiInventoryResolve(pWidget, pData, &tResolved);
	iRet = __xuiInventorySyncLayout(pWidget, pData, &tResolved);
	if ( iRet != XUI_OK ) return iRet;
	switch ( pEvent->iKey ) {
	case 'A':
	case 'a':
		if ( (pEvent->iModifiers & XUI_MOD_CTRL) != 0u &&
		     pData->tLayout.iSelectionMode == XUI_INVENTORY_SELECTION_MULTI ) {
			iRet = __xuiInventorySelectAll(pWidget, pData, 1);
			return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
		}
		break;
	case XUI_KEY_LEFT:
		return __xuiInventoryKeyMove(pWidget, pData, -1, pEvent->iModifiers);
	case XUI_KEY_RIGHT:
		return __xuiInventoryKeyMove(pWidget, pData, 1, pEvent->iModifiers);
	case XUI_KEY_UP:
		return __xuiInventoryKeyMoveVertical(pWidget, pData, -1, pEvent->iModifiers);
	case XUI_KEY_DOWN:
		return __xuiInventoryKeyMoveVertical(pWidget, pData, 1, pEvent->iModifiers);
	case XUI_KEY_PAGE_UP:
	case XUI_KEY_PAGE_DOWN:
		if ( pData->iResolvedRows <= 0 ) return XUI_OK;
		tViewport = xuiWidgetGetContentRect(pWidget);
		double fRows = tViewport.fH / ((double)tResolved.tLayout.fSlotSize + tResolved.tLayout.fSlotGap);
		iRows = fRows >= pData->iResolvedRows ? pData->iResolvedRows : (fRows >= 1 ? (int)fRows : 1);
		int64_t iPage = (int64_t)iRows * pData->iResolvedColumns;
		iDelta = iPage > INT_MAX ? INT_MAX : (int)iPage;
		if ( pEvent->iKey == XUI_KEY_PAGE_UP ) iDelta = -iDelta;
		return __xuiInventoryKeyMove(pWidget, pData, iDelta, pEvent->iModifiers);
	case XUI_KEY_HOME:
		iTarget = __xuiInventoryFindEnabled(pData, 0, 1);
		if ( iTarget < 0 ) return XUI_OK;
		iRet = __xuiInventoryMoveKeyboard(pWidget, pData, iTarget, pEvent->iModifiers);
		return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	case XUI_KEY_END:
		iTarget = __xuiInventoryFindEnabled(pData, pData->iSlotCount - 1, -1);
		if ( iTarget < 0 ) return XUI_OK;
		iRet = __xuiInventoryMoveKeyboard(pWidget, pData, iTarget, pEvent->iModifiers);
		return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	case XUI_KEY_ENTER:
	case XUI_KEY_SPACE:
		if ( (pData->iCurrent >= 0) && (pData->iCurrent < pData->iSlotCount) &&
		     __xuiInventorySlotEnabled(&pData->arrSlots[pData->iCurrent]) ) {
			if ( pEvent->iKey == XUI_KEY_SPACE &&
			     (pEvent->iModifiers & XUI_MOD_CTRL) != 0u &&
			     pData->tLayout.iSelectionMode == XUI_INVENTORY_SELECTION_MULTI ) {
				iRet = __xuiInventorySelectSlot(pWidget, pData, pData->iCurrent, XUI_MOD_CTRL, false);
				return (iRet == XUI_OK) ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
			}
			__xuiInventoryNotifyActivate(pWidget, pData, pData->iCurrent, XUI_POINTER_BUTTON_LEFT);
			return XUI_EVENT_DISPATCH_STOP;
		}
		break;
	default:
		break;
	}
	return XUI_OK;
}

static int __xuiInventoryCommitScroll(xui_widget pWidget, xui_inventory_grid_data_t* pData,
	const xui_scroll_model_t* pNext, bool bCountChange, bool* pChanged)
{
	if ( pChanged != NULL ) *pChanged = false;
	if ( pData->tScroll.fScrollX == pNext->fScrollX && pData->tScroll.fScrollY == pNext->fScrollY ) return XUI_OK;
	int iRet = __xuiInventoryInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->tScroll = *pNext;
	if ( bCountChange ) __xuiInventoryIncrementCounter(&pData->iChangeCount);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	if ( pChanged != NULL ) *pChanged = true;
	return XUI_OK;
}

static int __xuiInventoryWheel(xui_widget pWidget, xui_inventory_grid_data_t* pData, const xui_event_t* pEvent)
{
	xui_inventory_grid_style_t tResolved;
	float fDX;
	float fDY;
	int iRet;

	if ( (pEvent == NULL) || (pEvent->iPhase == XUI_EVENT_PHASE_CAPTURE) ||
	     !__xuiInventoryCanInteract(pWidget) ) {
		return XUI_OK;
	}
	__xuiInventoryResolve(pWidget, pData, &tResolved);
	iRet = __xuiInventorySyncLayout(pWidget, pData, &tResolved);
	if ( iRet != XUI_OK ) return iRet;
	fDX = -pEvent->fWheelX * tResolved.tLayout.fWheelStep;
	fDY = -pEvent->fWheelY * tResolved.tLayout.fWheelStep;
	if ( fDX == 0.0f && fDY == 0.0f ) return XUI_OK;
	xui_scroll_model_t tNext = pData->tScroll;
	iRet = xuiScrollModelScrollBy(&tNext, fDX, fDY);
	if ( iRet != XUI_OK ) return iRet;
	bool bChanged = false;
	iRet = __xuiInventoryCommitScroll(pWidget, pData, &tNext, true, &bChanged);
	return iRet == XUI_OK && bChanged ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
}

static int __xuiInventoryEventBody(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_inventory_grid_data_t* pData;
	int iRet;

	(void)pUser;
	if ( (pWidget == NULL) || (pEvent == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( (pEvent->pTarget != NULL) && (pEvent->pTarget != pWidget) ) return XUI_OK;
	switch ( pEvent->iType ) {
	case XUI_EVENT_POINTER_MOVE:
		return __xuiInventoryPointerMove(pWidget, pData, pEvent);
	case XUI_EVENT_POINTER_LEAVE:
		if ( !pData->bPointerDown ) return __xuiInventorySetHover(pWidget, pData, -1);
		break;
	case XUI_EVENT_POINTER_DOWN:
		return __xuiInventoryPointerDown(pWidget, pData, pEvent);
	case XUI_EVENT_POINTER_UP:
		return __xuiInventoryPointerUp(pWidget, pData, pEvent);
	case XUI_EVENT_POINTER_DOUBLE_CLICK:
		if ( __xuiInventoryCanInteract(pWidget) &&
		     (pEvent->iButton == XUI_POINTER_BUTTON_LEFT || pEvent->iButton == 0) ) {
			xui_inventory_hit_t tHit;
			iRet = __xuiInventoryHitWorld(pWidget, pData, pEvent->fX, pEvent->fY, true, &tHit);
			if ( iRet != XUI_OK ) return iRet;
			if ( tHit.iSlot >= 0 && __xuiInventorySlotEnabled(&pData->arrSlots[tHit.iSlot]) ) {
				__xuiInventoryNotifyActivate(pWidget, pData, tHit.iSlot, XUI_POINTER_BUTTON_LEFT);
				return XUI_EVENT_DISPATCH_STOP;
			}
		}
		break;
	case XUI_EVENT_CONTEXT_MENU:
		return __xuiInventoryContextMenu(pWidget, pData, pEvent);
	case XUI_EVENT_KEY_DOWN:
		return __xuiInventoryKeyDown(pWidget, pData, pEvent);
	case XUI_EVENT_POINTER_WHEEL:
		return __xuiInventoryWheel(pWidget, pData, pEvent);
	case XUI_EVENT_POINTER_CAPTURE_LOST:
		if ( __xuiInventoryPointerMatches(pData, pEvent) ) {
			return __xuiInventoryCancelPointer(pWidget, pData, 0);
		}
		return XUI_OK;
	case XUI_EVENT_FOCUS:
	case XUI_EVENT_BLUR:
	case XUI_EVENT_ENABLED_CHANGED:
	case XUI_EVENT_VISIBLE_CHANGED:
	case XUI_EVENT_BOUNDS_CHANGED:
		if ( !__xuiInventoryCanInteract(pWidget) ) {
			iRet = __xuiInventoryCancelPointer(pWidget, pData, 1);
			if ( iRet != XUI_OK ) return iRet;
			if ( !__xuiInventoryDataAlive(pWidget, pData) ) return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pEvent->iType == XUI_EVENT_BOUNDS_CHANGED ) {
			xui_inventory_grid_style_t tResolved;
			__xuiInventoryResolve(pWidget, pData, &tResolved);
			iRet = __xuiInventorySyncLayout(pWidget, pData, &tResolved);
			if ( iRet != XUI_OK ) return iRet;
		}
		return __xuiInventoryInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	default:
		break;
	}
	return XUI_OK;
}

static int __xuiInventoryEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_context pContext;
	int iRet;

	if ( (pWidget == NULL) || (pEvent == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iRet = __xuiInventoryEventBody(pWidget, pEvent, pUser);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

static int __xuiInventoryContentMeasure(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	xui_inventory_grid_data_t* pData;
	xui_inventory_grid_style_t tResolved;
	int iColumns;
	int iRows;

	if ( (pWidget == NULL) || (pSize == NULL) || (pUser == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = (xui_inventory_grid_data_t*)pUser;
	__xuiInventoryResolve(pWidget, pData, &tResolved);
	iColumns = (tResolved.tLayout.iColumns > 0) ? tResolved.tLayout.iColumns : XUI_INVENTORY_DEFAULT_COLUMNS;
	if ( pData->iSlotCount > 0 && iColumns > pData->iSlotCount ) iColumns = pData->iSlotCount;
	if ( iColumns < 1 ) iColumns = 1;
	iRows = pData->iSlotCount / iColumns;
	if ( (pData->iSlotCount % iColumns) != 0 ) iRows++;
	if ( iRows < 1 ) iRows = XUI_INVENTORY_DEFAULT_VISIBLE_ROWS;
	if ( iRows > XUI_INVENTORY_DEFAULT_VISIBLE_ROWS ) iRows = XUI_INVENTORY_DEFAULT_VISIBLE_ROWS;
	pSize->fX = tResolved.tLayout.fPadding * 2.0f + (float)iColumns * tResolved.tLayout.fSlotSize + (float)(iColumns - 1) * tResolved.tLayout.fSlotGap;
	pSize->fY = tResolved.tLayout.fPadding * 2.0f + (float)iRows * tResolved.tLayout.fSlotSize + (float)(iRows - 1) * tResolved.tLayout.fSlotGap;
	pSize->fX = xuiInternalSnapSize(pSize->fX);
	pSize->fY = xuiInternalSnapSize(pSize->fY);
	if ( (tConstraint.fX >= 0.0f) &&
		(tConstraint.fX < XUI_LAYOUT_UNBOUNDED) &&
		(pSize->fX > tConstraint.fX) ) {
		pSize->fX = tConstraint.fX;
	}
	if ( (tConstraint.fY >= 0.0f) &&
		(tConstraint.fY < XUI_LAYOUT_UNBOUNDED) &&
		(pSize->fY > tConstraint.fY) ) {
		pSize->fY = tConstraint.fY;
	}
	return XUI_OK;
}

static int __xuiInventoryLayoutComplete(xui_widget pWidget, xui_rect_t tContentRect, void* pUser)
{
	xui_inventory_grid_data_t* pData;
	xui_inventory_grid_style_t tResolved;

	(void)tContentRect;
	if ( (pWidget == NULL) || (pUser == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pData = (xui_inventory_grid_data_t*)pUser;
	__xuiInventoryResolve(pWidget, pData, &tResolved);
	return __xuiInventorySyncLayout(pWidget, pData, &tResolved);
}

static void __xuiInventoryDefaultLayout(xui_layout_t* pLayout)
{
	memset(pLayout, 0, sizeof(*pLayout));
	pLayout->iLayoutType = XUI_LAYOUT_MANUAL;
	pLayout->iWidthMode = XUI_SIZE_CONTENT;
	pLayout->iHeightMode = XUI_SIZE_CONTENT;
	pLayout->iFlowMode = XUI_FLOW_BLOCK;
	pLayout->iDock = XUI_DOCK_FILL;
	pLayout->iOverflow = XUI_OVERFLOW_CLIP;
	pLayout->iAlignX = XUI_ALIGN_START;
	pLayout->iAlignY = XUI_ALIGN_START;
	pLayout->iTableRowSpan = 1;
	pLayout->iTableColumnSpan = 1;
	pLayout->iGridColumnCount = 1;
	pLayout->fMaxWidth = XUI_LAYOUT_UNBOUNDED;
	pLayout->fMaxHeight = XUI_LAYOUT_UNBOUNDED;
	pLayout->fShrink = 1.0f;
}

static void __xuiInventoryDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static void __xuiInventoryResetSplitState(xui_inventory_grid_data_t* pData)
{
	if ( pData == NULL ) {
		return;
	}
	pData->iSplitSlot = -1;
	pData->iSplitRevision++;
	pData->iSplitMin = 0;
	pData->iSplitMax = 0;
	pData->iSplitCount = 0;
}

static int __xuiInventorySplitSlotAvailable(xui_inventory_grid_data_t* pData, int iSlot)
{
	xui_inventory_slot_t* pSlot;

	if ( (pData == NULL) || (iSlot < 0) || (iSlot >= pData->iSlotCount) ) {
		return 0;
	}
	pSlot = &pData->arrSlots[iSlot];
	return ((pSlot->iFlags & XUI_INVENTORY_SLOT_EMPTY) == 0u) &&
	       __xuiInventorySlotEnabled(pSlot) &&
	       (pSlot->iCount > 1);
}

static int __xuiInventoryCloseSplitPopupInternal(xui_widget pWidget, xui_inventory_grid_data_t* pData)
{
	int iRet;

	(void)pWidget;
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = XUI_OK;
	if ( pData->pSplitPopup != NULL && xuiPopupIsOpen(pData->pSplitPopup) ) {
		iRet = xuiPopupSetOpen(pData->pSplitPopup, 0);
		if ( iRet != XUI_OK ) return iRet;
	}
	__xuiInventoryResetSplitState(pData);
	return XUI_OK;
}

static int __xuiInventorySplitInputCount(xui_inventory_grid_data_t* pData, int* pCount)
{
	float fValue;
	int iValue;
	int iRet;

	if ( (pData == NULL) || (pCount == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->pSplitInput != NULL ) {
		iRet = xuiNumericInputCommit(pData->pSplitInput);
		if ( iRet != XUI_OK ) return iRet;
		fValue = xuiNumericInputGetValue(pData->pSplitInput);
		iValue = (int)floorf(fValue + 0.5f);
	} else {
		iValue = pData->iSplitCount;
	}
	*pCount = __xuiInventoryClampInt(iValue, pData->iSplitMin, pData->iSplitMax);
	return XUI_OK;
}

static int __xuiInventoryCommitSplitPopupInternal(xui_widget pWidget, xui_inventory_grid_data_t* pData)
{
	xui_context pContext;
	int iSlot;
	int iCount;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || (pData->pSplitPopup == NULL) || !xuiPopupIsOpen(pData->pSplitPopup) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->bSplitCommitting ) return XUI_ERROR_INVALID_STATE;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iSlot = pData->iSplitSlot;
	if ( !__xuiInventorySplitSlotAvailable(pData, iSlot) ) {
		iRet = __xuiInventoryCloseSplitPopupInternal(pWidget, pData);
		xuiInternalOperationLeave(pContext);
		return iRet;
	}
	uint64_t iRevision = pData->iSplitRevision;
	pData->bSplitCommitting = true;
	iRet = __xuiInventorySplitInputCount(pData, &iCount);
	if ( !__xuiInventoryDataAlive(pWidget, pData) ) {
		xuiInternalOperationLeave(pContext);
		return iRet;
	}
	if ( iRet != XUI_OK || pData->iSplitRevision != iRevision ) {
		pData->bSplitCommitting = false;
		xuiInternalOperationLeave(pContext);
		return iRet;
	}
	pData->iSplitCount = iCount;
	__xuiInventoryIncrementCounter(&pData->iSplitCommitCount);
	__xuiInventoryIncrementCounter(&pData->iChangeCount);
	if ( pData->onSplit != NULL ) {
		XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onSplit, xui_inventory_split_proc, pData->pSplitUser, pWidget, iSlot, iCount);
	}
	iRet = XUI_OK;
	if ( __xuiInventoryDataAlive(pWidget, pData) ) {
		if ( pData->iSplitRevision == iRevision ) iRet = __xuiInventoryCloseSplitPopupInternal(pWidget, pData);
		if ( __xuiInventoryDataAlive(pWidget, pData) ) pData->bSplitCommitting = false;
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

static void __xuiInventorySplitDefaultAction(xui_widget pWidget, void* pUser)
{
	xui_widget pGrid;
	xui_inventory_grid_data_t* pData;

	(void)pWidget;
	pGrid = (xui_widget)pUser;
	pData = __xuiInventoryGetData(pGrid);
	if ( pData != NULL ) {
		(void)__xuiInventoryCommitSplitPopupInternal(pGrid, pData);
	}
}

static void __xuiInventorySplitCancelAction(xui_widget pWidget, void* pUser)
{
	xui_widget pGrid;
	xui_inventory_grid_data_t* pData;

	(void)pWidget;
	pGrid = (xui_widget)pUser;
	pData = __xuiInventoryGetData(pGrid);
	if ( pData != NULL ) {
		(void)__xuiInventoryCloseSplitPopupInternal(pGrid, pData);
	}
}

static void __xuiInventorySplitOkClick(xui_widget pWidget, void* pUser)
{
	__xuiInventorySplitDefaultAction(pWidget, pUser);
}

static void __xuiInventorySplitCancelClick(xui_widget pWidget, void* pUser)
{
	__xuiInventorySplitCancelAction(pWidget, pUser);
}

static void __xuiInventorySplitPopupChanged(xui_widget pWidget, int bOpen, void* pUser)
{
	xui_widget pGrid;
	xui_inventory_grid_data_t* pData;

	(void)pWidget;
	pGrid = (xui_widget)pUser;
	pData = __xuiInventoryGetData(pGrid);
	if ( (pData != NULL) && !bOpen ) {
		__xuiInventoryResetSplitState(pData);
	}
}

static int __xuiInventoryCreateSplitLabel(xui_widget pGrid, xui_inventory_grid_data_t* pData, xui_widget pContent)
{
	xui_label_desc_t tDesc;
	xui_widget pLabel;
	int iRet;

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sText = "Split stack";
	tDesc.pFont = pData->pFont;
	tDesc.iTextColor = XUI_COLOR_RGBA(45, 58, 78, 255);
	tDesc.iTextFlags = XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP;
	iRet = xuiInternalLabelCreatePart(pGrid,&pLabel,&tDesc);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiWidgetSetRect(pLabel, (xui_rect_t){10.0f, 8.0f, 200.0f, 18.0f});
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetHitTestVisible(pLabel, 0);
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetInsertPart(pGrid,pContent,pLabel,NULL);
	if ( iRet != XUI_OK ) {
		(void)xuiInternalWidgetDestroyPart(pGrid,pLabel);
		return iRet;
	}
	pData->pSplitTitle = pLabel;
	(void)xuiInternalWidgetBindPartSlot(pGrid,pLabel,&pData->pSplitTitle);
	return XUI_OK;
}

static int __xuiInventoryCreateSplitInput(xui_widget pGrid, xui_inventory_grid_data_t* pData, xui_widget pContent)
{
	xui_numeric_input_desc_t tDesc;
	xui_widget pInput;
	int iRet;

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pFont = pData->pFont;
	tDesc.fMin = 1.0f;
	tDesc.fMax = 99.0f;
	tDesc.fStep = 1.0f;
	tDesc.fValue = 1.0f;
	tDesc.iPrecision = 0;
	tDesc.bInteger = 1;
	tDesc.bSpinnerVisible = 1;
	tDesc.iBackgroundColor = XUI_COLOR_RGBA(255, 255, 255, 255);
	tDesc.iBorderColor = XUI_COLOR_RGBA(158, 188, 218, 255);
	tDesc.iFocusBorderColor = XUI_COLOR_RGBA(47, 128, 237, 255);
	tDesc.iTextColor = XUI_COLOR_RGBA(31, 50, 73, 255);
	iRet = xuiInternalNumericInputCreatePart(pGrid,&pInput,&tDesc);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiWidgetSetRect(pInput, (xui_rect_t){10.0f, 32.0f, 200.0f, 28.0f});
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetInsertPart(pGrid,pContent,pInput,NULL);
	if ( iRet != XUI_OK ) {
		(void)xuiInternalWidgetDestroyPart(pGrid,pInput);
		return iRet;
	}
	pData->pSplitInput = pInput;
	(void)xuiInternalWidgetBindPartSlot(pGrid,pInput,&pData->pSplitInput);
	return XUI_OK;
}

static int __xuiInventoryCreateSplitButton(xui_widget pGrid, xui_widget pContent, xui_font pFont,
	const char* sText, xui_rect_t tRect, int bPrimary, xui_button_click_proc onClick,
	xui_widget* ppButton)
{
	xui_button_desc_t tDesc;
	xui_widget pButton;
	int iRet;

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sText = sText;
	tDesc.pFont = pFont;
	tDesc.iTextFlags = XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP;
	tDesc.fBorderWidth = 1.0f;
	if ( bPrimary ) {
		tDesc.iTextColor = XUI_COLOR_RGBA(255, 255, 255, 255);
		tDesc.iNormalColor = XUI_COLOR_RGBA(47, 128, 237, 255);
		tDesc.iHoverColor = XUI_COLOR_RGBA(62, 140, 243, 255);
		tDesc.iActiveColor = XUI_COLOR_RGBA(35, 112, 214, 255);
		tDesc.iFocusColor = XUI_COLOR_RGBA(47, 128, 237, 255);
		tDesc.iBorderColor = XUI_COLOR_RGBA(47, 128, 237, 255);
	} else {
		tDesc.iTextColor = XUI_COLOR_RGBA(31, 50, 73, 255);
		tDesc.iNormalColor = XUI_COLOR_RGBA(255, 255, 255, 255);
		tDesc.iHoverColor = XUI_COLOR_RGBA(240, 247, 253, 255);
		tDesc.iActiveColor = XUI_COLOR_RGBA(225, 238, 250, 255);
		tDesc.iFocusColor = XUI_COLOR_RGBA(235, 245, 255, 255);
		tDesc.iBorderColor = XUI_COLOR_RGBA(158, 188, 218, 255);
	}
	iRet = xuiInternalButtonCreatePart(pGrid,&pButton,&tDesc);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiWidgetSetRect(pButton, tRect);
	if ( iRet == XUI_OK ) iRet = xuiButtonSetClick(pButton, onClick, pGrid);
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetInsertPart(pGrid,pContent,pButton,NULL);
	if ( iRet != XUI_OK ) {
		(void)xuiInternalWidgetDestroyPart(pGrid,pButton);
		return iRet;
	}
	if ( ppButton != NULL ) *ppButton = pButton;
	return XUI_OK;
}

static int __xuiInventoryCreateSplitPopup(xui_widget pWidget, xui_inventory_grid_data_t* pData)
{
	xui_popup_desc_t tPopupDesc;
	xui_widget pContent;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	memset(&tPopupDesc, 0, sizeof(tPopupDesc));
	tPopupDesc.iSize = sizeof(tPopupDesc);
	tPopupDesc.pOwner = pWidget;
	tPopupDesc.fContentWidth = 220.0f;
	tPopupDesc.fContentHeight = 96.0f;
	tPopupDesc.fPadding = 4.0f;
	tPopupDesc.fBorderWidth = 1.0f;
	tPopupDesc.fShadowSize = 4.0f;
	tPopupDesc.iAnchor = XUI_POPUP_ANCHOR_FIXED;
	tPopupDesc.iDirection = XUI_POPUP_DIRECTION_RIGHT_DOWN;
	tPopupDesc.iOutsidePolicy = XUI_POPUP_OUTSIDE_CLOSE;
	tPopupDesc.iOwnerPolicy = XUI_POPUP_OWNER_CLOSE;
	tPopupDesc.iEscapePolicy = XUI_POPUP_ESCAPE_CLOSE;
	tPopupDesc.iFocusPolicy = XUI_POPUP_FOCUS_CUSTOM;
	tPopupDesc.bConsumeInside = 1;
	tPopupDesc.iScrollbarMode = XUI_SCROLLBAR_MODE_COMPACT;
	tPopupDesc.iPanelColor = XUI_COLOR_RGBA(248, 251, 255, 255);
	tPopupDesc.iBorderColor = XUI_COLOR_RGBA(47, 128, 237, 255);
	tPopupDesc.iShadowColor = XUI_COLOR_RGBA(88, 121, 156, 72);
	tPopupDesc.iBackdropColor = XUI_COLOR_RGBA(0, 0, 0, 0);
	iRet = xuiInternalPopupCreatePart(pWidget,&pData->pSplitPopup,&tPopupDesc);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiPopupSetChange(pData->pSplitPopup, __xuiInventorySplitPopupChanged, pWidget);
	if ( iRet != XUI_OK ) goto fail;
	pContent = xuiPopupGetContentWidget(pData->pSplitPopup);
	if ( pContent == NULL ) {
		iRet = XUI_ERROR_NOT_INITIALIZED;
		goto fail;
	}
	iRet = xuiWidgetSetLayoutType(pContent, XUI_LAYOUT_MANUAL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetDefaultAction(pContent, __xuiInventorySplitDefaultAction, pWidget);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetCancelAction(pContent, __xuiInventorySplitCancelAction, pWidget);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryCreateSplitLabel(pWidget, pData, pContent);
	if ( iRet != XUI_OK ) goto fail;
	iRet = __xuiInventoryCreateSplitInput(pWidget, pData, pContent);
	if ( iRet != XUI_OK ) goto fail;
	iRet = __xuiInventoryCreateSplitButton(pWidget, pContent, pData->pFont,
		"Cancel", (xui_rect_t){84.0f, 68.0f, 58.0f, 24.0f}, 0,
		__xuiInventorySplitCancelClick, &pData->pSplitCancel);
	if ( iRet != XUI_OK ) goto fail;
	iRet = __xuiInventoryCreateSplitButton(pWidget, pContent, pData->pFont,
		"OK", (xui_rect_t){152.0f, 68.0f, 58.0f, 24.0f}, 1,
		__xuiInventorySplitOkClick, &pData->pSplitOk);
	if ( iRet != XUI_OK ) goto fail;
	iRet = xuiPopupSetFocusPolicy(pData->pSplitPopup, XUI_POPUP_FOCUS_CUSTOM, pData->pSplitInput);
	if ( iRet != XUI_OK ) goto fail;
	return XUI_OK;

fail:
	if ( pData->pSplitPopup != NULL ) {
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pSplitPopup);
	}
	pData->pSplitPopup = NULL;
	pData->pSplitTitle = NULL;
	pData->pSplitInput = NULL;
	pData->pSplitOk = NULL;
	pData->pSplitCancel = NULL;
	return iRet;
}

static int __xuiInventoryInitEvents(xui_widget pWidget)
{
	int iRet;

	iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_MOVE, __xuiInventoryEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_LEAVE, __xuiInventoryEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_DOWN, __xuiInventoryEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_UP, __xuiInventoryEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_DOUBLE_CLICK, __xuiInventoryEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_CONTEXT_MENU, __xuiInventoryEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_WHEEL, __xuiInventoryEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_CAPTURE_LOST, __xuiInventoryEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_KEY_DOWN, __xuiInventoryEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_FOCUS, __xuiInventoryEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_BLUR, __xuiInventoryEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_BOUNDS_CHANGED, __xuiInventoryEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_ENABLED_CHANGED, __xuiInventoryEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_VISIBLE_CHANGED, __xuiInventoryEvent, NULL);
	return iRet;
}

static int __xuiInventoryAccessibleCount(xui_widget pWidget, void* pUser)
{
	xui_inventory_grid_data_t* pData = (xui_inventory_grid_data_t*)pUser;

	if ( !__xuiInventoryDataAlive(pWidget, pData) || pData->iSlotCount >= 0x7ffffffe ) return 0;
	return pData->iSlotCount + 1;
}

static int __xuiInventoryAccessibleGet(xui_widget pWidget, int iIndex,
	xui_accessible_node_t* pNode, void* pUser)
{
	xui_inventory_grid_data_t* pData = (xui_inventory_grid_data_t*)pUser;
	xui_inventory_grid_style_t tResolved;
	const xui_inventory_slot_t* pSlot;
	xui_rect_t tWorld;
	xui_rect_t tWorldClip;
	xui_rect_t tViewport;
	xui_rect_t tSlot;
	int iSlot;
	int bControlDisabled;
	int bControlOffscreen;
	int bControlFocusable;
	int iRet;

	if ( !__xuiInventoryDataAlive(pWidget, pData) || pNode == NULL || iIndex < 0 || iIndex > pData->iSlotCount ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	tWorld = xuiWidgetGetWorldRect(pWidget);
	__xuiInventoryResolve(pWidget, pData, &tResolved);
	iRet = __xuiInventorySyncLayout(pWidget, pData, &tResolved);
	if ( iRet != XUI_OK ) return iRet;
	bControlDisabled = !xuiWidgetGetEffectiveEnabled(pWidget);
	bControlFocusable = xuiWidgetGetEffectiveFocusable(pWidget);
	tWorldClip = xuiInternalWidgetVisibleWorldRect(pWidget, tWorld);
	bControlOffscreen = tWorldClip.fW <= 0 || tWorldClip.fH <= 0;
	if ( iIndex == 0 ) {
		pNode->iId = 1;
		pNode->iRole = XUI_ACCESSIBLE_ROLE_LIST;
		pNode->sName = xuiWidgetGetAccessibleName(pWidget) != NULL ?
			xuiWidgetGetAccessibleName(pWidget) : "Inventory";
		pNode->sDescription = xuiWidgetGetAccessibleDescription(pWidget);
		pNode->tBounds = tWorldClip;
		if ( pData->tLayout.iSelectionMode == XUI_INVENTORY_SELECTION_MULTI ) {
			pNode->iState |= XUI_ACCESSIBLE_STATE_MULTISELECTABLE;
		}
		if ( xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget ) {
			pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSED;
		}
		if ( bControlDisabled ) pNode->iState |= XUI_ACCESSIBLE_STATE_DISABLED;
		if ( bControlOffscreen ) pNode->iState |= XUI_ACCESSIBLE_STATE_OFFSCREEN;
		if ( !bControlDisabled && !bControlOffscreen && bControlFocusable ) {
			pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSABLE;
			pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS);
		}
		pNode->iRowCount = pData->iResolvedRows;
		pNode->iColumnCount = pData->iResolvedColumns;
		return XUI_OK;
	}
	iSlot = iIndex - 1;
	pSlot = &pData->arrSlots[iSlot];
	pNode->iId = (uint64_t)iSlot + 2u;
	pNode->iParentId = 1;
	pNode->iRole = XUI_ACCESSIBLE_ROLE_LIST_ITEM;
	if ( pSlot->sText[0] != '\0' ) {
		pNode->sName = pSlot->sText;
	} else {
		snprintf(pData->sAccessibleName, sizeof(pData->sAccessibleName), "Slot %d", iSlot + 1);
		pData->sAccessibleName[sizeof(pData->sAccessibleName) - 1u] = '\0';
		pNode->sName = pData->sAccessibleName;
	}
	if ( pSlot->iCount > 0 ) {
		snprintf(pData->sAccessibleValue, sizeof(pData->sAccessibleValue), "%d", pSlot->iCount);
		pData->sAccessibleValue[sizeof(pData->sAccessibleValue) - 1u] = '\0';
		pNode->sValue = pData->sAccessibleValue;
	}
	pNode->sDescription = (pSlot->sHotkey[0] != '\0') ? pSlot->sHotkey : NULL;
	tSlot = __xuiInventorySlotLocalRect(pWidget, pData, &tResolved, iSlot);
	tViewport = xuiWidgetGetContentRect(pWidget);
	tSlot = __xuiInventoryIntersectRect(tSlot, tViewport);
	tSlot.fX += tWorld.fX;
	tSlot.fY += tWorld.fY;
	pNode->tBounds = __xuiInventoryIntersectRect(tSlot, tWorldClip);
	pNode->iRow = (pData->iResolvedColumns > 0) ? (iSlot / pData->iResolvedColumns) : 0;
	pNode->iColumn = (pData->iResolvedColumns > 0) ? (iSlot % pData->iResolvedColumns) : 0;
	pNode->iRowCount = 1;
	pNode->iColumnCount = 1;
	if ( pData->tLayout.iSelectionMode != XUI_INVENTORY_SELECTION_NONE ) {
		pNode->iState |= XUI_ACCESSIBLE_STATE_SELECTABLE;
	}
	if ( __xuiInventorySelected(pSlot) ) pNode->iState |= XUI_ACCESSIBLE_STATE_SELECTED;
	if ( pData->iCurrent == iSlot && xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget ) {
		pNode->iState |= XUI_ACCESSIBLE_STATE_FOCUSED;
	}
	if ( bControlDisabled || !__xuiInventorySlotEnabled(pSlot) ) pNode->iState |= XUI_ACCESSIBLE_STATE_DISABLED;
	if ( bControlOffscreen || pNode->tBounds.fW <= 0.0f || pNode->tBounds.fH <= 0.0f ) {
		pNode->iState |= XUI_ACCESSIBLE_STATE_OFFSCREEN;
	}
	if ( !bControlDisabled && !bControlOffscreen && __xuiInventorySlotEnabled(pSlot) ) {
		pNode->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW) |
			XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE);
		if ( bControlFocusable ) {
			pNode->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_FOCUS);
		}
		if ( pData->tLayout.iSelectionMode != XUI_INVENTORY_SELECTION_NONE ) {
			pNode->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_SELECTION);
		}
	}
	return XUI_OK;
}

#if defined(_WIN32)
static xui_inventory_grid_data_t* __xuiInventoryBuiltinAccessibleData(xui_widget pWidget)
{
	return pWidget->onAccessibleGet == __xuiInventoryAccessibleGet ? pWidget->pAccessibleUser : NULL;
}

int xuiInternalInventoryGridAccessibleNodeIndex(xui_widget pWidget, uint64_t iId, int* piIndex)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryBuiltinAccessibleData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_UNSUPPORTED;
	if ( iId == 0 || iId > (uint64_t)pData->iSlotCount + 1u ) return XUI_ERROR_NOT_FOUND;
	*piIndex = (int)(iId - 1u);
	return XUI_OK;
}

int xuiInternalInventoryGridNextAccessibleSelection(xui_widget pWidget, int iAfter, uint64_t* pId, int* piIndex)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryBuiltinAccessibleData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_UNSUPPORTED;
	*pId = 0;
	for ( int i = iAfter; i < pData->iSlotCount; ++i ) {
		if ( __xuiInventorySelected(&pData->arrSlots[i]) ) {
			*pId = (uint64_t)i + 2u;
			*piIndex = i + 1;
			break;
		}
	}
	return XUI_OK;
}
#endif

static int __xuiInventoryAccessibleAction(xui_widget pWidget, uint64_t iNodeId,
	int iAction, const void* pPayload, void* pUser)
{
	xui_inventory_grid_data_t* pData = (xui_inventory_grid_data_t*)pUser;
	int iSlot;
	int iRet;

	(void)pPayload;
	if ( !__xuiInventoryDataAlive(pWidget, pData) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !__xuiInventoryCanInteract(pWidget) ) {
		return XUI_ERROR_INVALID_STATE;
	}
	if ( iNodeId == 0 || iNodeId == 1 ) {
		return iAction == XUI_ACCESSIBLE_ACTION_FOCUS ?
			xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget) : XUI_ERROR_UNSUPPORTED;
	}
	if ( iNodeId < 2 || iNodeId > (uint64_t)pData->iSlotCount + 1u ) return XUI_ERROR_NOT_FOUND;
	iSlot = (int)iNodeId - 2;
	if ( !__xuiInventorySlotEnabled(&pData->arrSlots[iSlot]) ) return XUI_ERROR_INVALID_STATE;
	if ( iAction == XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW ) {
		return xuiInventoryGridEnsureSlotVisible(pWidget, iSlot);
	}
	if ( iAction == XUI_ACCESSIBLE_ACTION_FOCUS ) {
		iRet = xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget);
		if ( iRet != XUI_OK || !__xuiInventoryDataAlive(pWidget, pData) ) return iRet;
		if ( !__xuiInventoryCanInteract(pWidget) || iSlot >= pData->iSlotCount ||
		     !__xuiInventorySlotEnabled(&pData->arrSlots[iSlot]) ) {
			return XUI_ERROR_INVALID_STATE;
		}
		return __xuiInventoryMoveFocus(pWidget, pData, iSlot);
	}
	if ( iAction == XUI_ACCESSIBLE_ACTION_SET_SELECTION ) {
		if ( pData->tLayout.iSelectionMode == XUI_INVENTORY_SELECTION_NONE ) return XUI_ERROR_UNSUPPORTED;
		if ( xuiWidgetGetEffectiveFocusable(pWidget) ) {
			iRet = xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget);
			if ( iRet != XUI_OK || !__xuiInventoryDataAlive(pWidget, pData) ) return iRet;
			if ( !__xuiInventoryCanInteract(pWidget) || iSlot >= pData->iSlotCount ||
			     !__xuiInventorySlotEnabled(&pData->arrSlots[iSlot]) ) {
				return XUI_ERROR_INVALID_STATE;
			}
		}
		return __xuiInventorySelectSlot(pWidget, pData, iSlot, 0u, false);
	}
	if ( iAction == XUI_ACCESSIBLE_ACTION_ACTIVATE ) {
		__xuiInventoryNotifyActivate(pWidget, pData, iSlot, XUI_POINTER_BUTTON_LEFT);
		return XUI_OK;
	}
	return XUI_ERROR_UNSUPPORTED;
}

static int __xuiInventoryReleaseSlotIcons(xui_context pContext, const xui_inventory_slot_t* arrSlots, int iFirst, int iCount, int iRet)
{
	xerror* first = xrtTakeError();
	for ( int i = iFirst; i < iCount; i++ ) {
		if ( arrSlots[i].pIcon != NULL ) {
			xuiInternalContextCleanupOutcome(pContext, xuiSurfaceReleaseChecked(arrSlots[i].pIcon), &iRet, &first);
		}
	}
	xrtSetErrorTake(first);
	return iRet;
}

static int __xuiInventorySetSlotCountInternal(xui_widget pWidget, xui_inventory_grid_data_t* pData, int iSlotCount)
{
	xui_inventory_slot_t* arrSlots;
	xui_surface_dependency_t* arrIconDependencies;
	int iCopyCount;
	int i;
	int iRet;

	if ( (pWidget == NULL) || (pData == NULL) || (iSlotCount < 0) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( iSlotCount == pData->iSlotCount ) {
		return XUI_OK;
	}
	if ( (size_t)iSlotCount > ((size_t)-1) / sizeof(*arrSlots) ||
	     (size_t)iSlotCount > ((size_t)-1) / sizeof(*arrIconDependencies) ) return XUI_ERROR_OUT_OF_MEMORY;
	arrSlots = NULL;
	arrIconDependencies = NULL;
	if ( iSlotCount > 0 ) {
		arrSlots = (xui_inventory_slot_t*)xrtMalloc(sizeof(*arrSlots) * (size_t)iSlotCount);
		if ( arrSlots == NULL ) {
			return XUI_ERROR_OUT_OF_MEMORY;
		}
		arrIconDependencies = (xui_surface_dependency_t*)xrtMalloc(sizeof(*arrIconDependencies) * (size_t)iSlotCount);
		if ( arrIconDependencies == NULL ) {
			xrtFree(arrSlots);
			return XUI_ERROR_OUT_OF_MEMORY;
		}
	}
	iRet = __xuiInventoryCancelPointer(pWidget, pData, 1);
	if ( iRet != XUI_OK ) {
		xrtFree(arrSlots);
		xrtFree(arrIconDependencies);
		return iRet;
	}
	if ( !__xuiInventoryDataAlive(pWidget, pData) ) {
		xrtFree(arrSlots);
		xrtFree(arrIconDependencies);
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( (pData->iSplitSlot >= iSlotCount) || (iSlotCount == 0) ) {
		iRet = __xuiInventoryCloseSplitPopupInternal(pWidget, pData);
		if ( iRet != XUI_OK ) {
			xrtFree(arrSlots);
			xrtFree(arrIconDependencies);
			return iRet;
		}
		if ( !__xuiInventoryDataAlive(pWidget, pData) ) {
			xrtFree(arrSlots);
			xrtFree(arrIconDependencies);
			return XUI_ERROR_INVALID_ARGUMENT;
		}
	}
	iRet = __xuiInventoryInvalidate(pWidget, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		xrtFree(arrSlots);
		xrtFree(arrIconDependencies);
		return iRet;
	}
	/* Capture may have dispatched a finalizer that replaced slots. Move only the
	 * records and references present at publication time. */
	int iOldCount = pData->iSlotCount;
	iCopyCount = iSlotCount < iOldCount ? iSlotCount : iOldCount;
	if ( iCopyCount > 0 ) {
		memcpy(arrSlots, pData->arrSlots, sizeof(*arrSlots) * (size_t)iCopyCount);
		memcpy(arrIconDependencies, pData->arrIconDependencies, sizeof(*arrIconDependencies) * (size_t)iCopyCount);
	}
	if ( iSlotCount > iCopyCount ) {
		memset(arrIconDependencies + iCopyCount, 0, sizeof(*arrIconDependencies) * (size_t)(iSlotCount - iCopyCount));
		for ( i = iCopyCount; i < iSlotCount; i++ ) __xuiInventoryResetSlot(&arrSlots[i], i);
	}
	bool bOwned = pData->bOwnIcons;
	bool bMutate = bOwned || pData->iSlotPainterCount != 0;
	xrtownershipscope mutation = {0};
	if ( bMutate && !xrtOwnershipMutationBegin(&mutation) ) {
		xrtFree(arrSlots);
		xrtFree(arrIconDependencies);
		return XUI_ERROR_INVALID_STATE;
	}
	xui_inventory_slot_t* arrRetired = pData->arrSlots;
	xui_surface_dependency_t* arrRetiredDeps = pData->arrIconDependencies;
	pData->arrSlots = arrSlots;
	pData->arrIconDependencies = arrIconDependencies;
	pData->iSlotCount = iSlotCount;
	xui_callback_record_t* pRetiredPainters = __xuiInventoryDetachPainters(pData, iSlotCount, INT_MAX);
	if ( bMutate && !xrtOwnershipScopeEnd(&mutation) ) abort();
	xrtFree(arrRetiredDeps);
	if ( pData->iCurrent >= iSlotCount ) pData->iCurrent = -1;
	if ( pData->iHoverSlot >= iSlotCount ) pData->iHoverSlot = -1;
	if ( pData->iActiveSlot >= iSlotCount ) pData->iActiveSlot = -1;
	if ( pData->iAnchorSlot >= iSlotCount ) pData->iAnchorSlot = -1;
	if ( pData->iDragSource >= iSlotCount ) pData->iDragSource = -1;
	if ( pData->iDropTarget >= iSlotCount ) pData->iDropTarget = -1;
	__xuiInventoryIncrementCounter(&pData->iChangeCount);
	__xuiInventoryClearVisibleRange(&pData->tLastPaintRange);
	pData->iLastPaintSlotCount = 0;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
#if defined(_WIN32)
	if ( iSlotCount < iOldCount && __xuiInventoryBuiltinAccessibleData(pWidget) == pData )
		xuiInternalNativeAccessibilityRetireVirtualNodes(pWidget, (uint64_t)iSlotCount + 2u, (uint64_t)iOldCount + 1u);
#endif
	if ( bOwned ) iRet = __xuiInventoryReleaseSlotIcons(pWidget->pContext, arrRetired, iCopyCount, iOldCount, XUI_OK);
	xrtFree(arrRetired);
	return __xuiInventoryReleasePainters(pWidget->pContext, pRetiredPainters, iRet);
}

static void __xuiInventoryReleaseOwned(xui_widget pWidget, xui_inventory_grid_data_t* pData)
{
	if ( pData == NULL ) return;
	if ( pWidget != NULL ) {
		(void)xuiWidgetClearTooltip(pWidget);
		(void)__xuiInventoryCancelPointer(pWidget, pData, 1);
	}
	if ( pData->pSplitPopup != NULL ) {
		(void)xuiPopupSetOpen(pData->pSplitPopup, 0);
		(void)xuiInternalWidgetDestroyPart(pWidget,pData->pSplitPopup);
		pData->pSplitPopup = NULL;
	}
	pData->pSplitTitle = NULL;
	pData->pSplitInput = NULL;
	pData->pSplitOk = NULL;
	pData->pSplitCancel = NULL;
	xui_inventory_slot_t* arrRetired = pData->arrSlots;
	xui_surface_dependency_t* arrRetiredDeps = pData->arrIconDependencies;
	int iCount = pData->iSlotCount;
	bool bOwned = pData->bOwnIcons;
	bool bMutate = bOwned || pData->iSlotPainterCount != 0;
	xrtownershipscope mutation = {0};
	if ( bMutate && !xrtOwnershipMutationBegin(&mutation) ) abort();
	pData->arrSlots = NULL;
	pData->arrIconDependencies = NULL;
	pData->iSlotCount = 0;
	xui_callback_record_t* pRetiredPainters = __xuiInventoryDetachPainters(pData, 0, INT_MAX);
	xui_inventory_slot_painter_t* arrPainters = pData->arrSlotPainters;
	pData->arrSlotPainters = NULL;
	pData->iSlotPainterCapacity = 0;
	if ( bMutate && !xrtOwnershipScopeEnd(&mutation) ) abort();
	xrtFree(arrPainters);
	int iRet = bOwned ? __xuiInventoryReleaseSlotIcons(pWidget->pContext, arrRetired, 0, iCount, XUI_OK) : XUI_OK;
	iRet = __xuiInventoryReleasePainters(pWidget->pContext, pRetiredPainters, iRet);
	if ( iRet != XUI_OK ) xuiInternalContextRecordFailure(pWidget->pContext, iRet);
	xrtFree(arrRetired);
	xrtFree(arrRetiredDeps);
}

static int __xuiInventoryInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_inventory_grid_data_t* pData;
	const xui_inventory_grid_desc_t* pDesc;
	xui_context pContext;
	int i;
	int iRet;

	(void)pUser;
	pData = (xui_inventory_grid_data_t*)pTypeData;
	pDesc = (const xui_inventory_grid_desc_t*)pCreateData;
	if ( (pWidget == NULL) || (pData == NULL) || !__xuiInventoryDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	memset(pData, 0, sizeof(*pData));
	pContext = xuiWidgetGetContext(pWidget);
	pData->bOwnIcons = pContext->pOwnedProxy != NULL;
	pData->pFont = (pDesc != NULL && pDesc->pFont != NULL) ? pDesc->pFont : xuiGetDefaultFont(pContext);
	__xuiInventoryDefaultLayoutValues(&pData->tLayout);
	__xuiInventoryDefaultColors(&pData->tColors);
	__xuiInventoryDefaultGamepadProfile(&pData->tGamepadProfile);
	if ( (pDesc != NULL) && pDesc->bHasLayout ) {
		__xuiInventoryApplyLayout(&pData->tLayout, &pDesc->tLayout);
	}
	if ( (pDesc != NULL) && pDesc->bHasColors ) {
		__xuiInventoryApplyColors(&pData->tColors, &pDesc->tColors);
	}
	xuiScrollModelInit(&pData->tScroll);
	pData->iCurrent = -1;
	pData->iHoverSlot = -1;
	pData->iActiveSlot = -1;
	pData->iAnchorSlot = -1;
	pData->iDragSource = -1;
	pData->iDropTarget = -1;
	pData->iDropMode = XUI_INVENTORY_DROP_NONE;
	pData->iActivePointerType = XUI_POINTER_TYPE_MOUSE;
	pData->bTooltipVisible = 1;
	pData->iTooltipSlot = -1;
	__xuiInventoryClearVisibleRange(&pData->tLastPaintRange);
	__xuiInventoryResetSplitState(pData);
	iRet = xuiWidgetSetFocusable(pWidget, 1);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetTabStop(pWidget, 1);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetOverflow(pWidget, XUI_OVERFLOW_CLIP);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryInitEvents(pWidget);
	if ( iRet != XUI_OK ) {
		goto fail;
	}
	iRet = xuiWidgetSetTooltipResolver(pWidget, __xuiInventoryTooltipResolve, pData);
	if ( iRet != XUI_OK ) {
		goto fail;
	}
	iRet = __xuiInventoryCreateSplitPopup(pWidget, pData);
	if ( iRet != XUI_OK ) {
		goto fail;
	}
	if ( (pDesc != NULL) && (pDesc->iSlotCount > 0) ) {
		iRet = __xuiInventorySetSlotCountInternal(pWidget, pData, pDesc->iSlotCount);
		if ( iRet != XUI_OK ) goto fail;
		if ( pDesc->arrSlots != NULL ) {
			for ( i = 0; i < pDesc->iSlotCount; i++ ) {
				xui_inventory_slot_t slot = pDesc->arrSlots[i];
				__xuiInventoryNormalizeSlot(&slot);
				if ( pData->bOwnIcons && slot.pIcon != NULL ) {
					iRet = xuiInternalSurfaceAdmit(pContext, slot.pIcon);
					if ( iRet != XUI_OK ) goto fail;
				}
				pData->arrSlots[i] = slot;
			}
			(void)__xuiInventoryNormalizeSelectionState(pData, -1, true);
		}
	}
	iRet = xuiWidgetSetAccessibilityProvider(pWidget,
		__xuiInventoryAccessibleCount, __xuiInventoryAccessibleGet,
		__xuiInventoryAccessibleAction, pData);
	if ( iRet != XUI_OK ) goto fail;
	return XUI_OK;

fail:
	__xuiInventoryReleaseOwned(pWidget, pData);
	return iRet;
}

static bool __xuiInventoryTraceSlots(xui_widget pWidget, const void* pTypeData, xrtownershipvisitor onVisit, void* pUser)
{
	(void)pWidget;
	const xui_inventory_grid_data_t* pData = pTypeData;
	if ( pData == NULL ) return true;
	for ( size_t i = 0; i < pData->iSlotPainterCount; ++i ) {
		const xui_callback_record_t* pOwner = pData->arrSlotPainters[i].pOwner;
		if ( pOwner != NULL && !onVisit(pOwner->tOwner.tReference, pUser) ) return false;
	}
	if ( !pData->bOwnIcons ) return true;
	for ( int i = 0; i < pData->iSlotCount; i++ ) {
		xui_surface icon = pData->arrSlots[i].pIcon;
		if ( icon != NULL && !onVisit(xuiSurfaceOwnership(icon), pUser) ) return false;
	}
	return true;
}

static void __xuiInventoryDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_inventory_grid_data_t* pData;

	(void)pWidget;
	(void)pUser;
	pData = (xui_inventory_grid_data_t*)pTypeData;
	if ( pData != NULL ) {
		__xuiInventoryReleaseOwned(pWidget, pData);
		memset(pData, 0, sizeof(*pData));
	}
}

static void __xuiInventoryRegisterStyleProperty(xui_context pContext, xui_widget_type pType, const char* sName, int iValueType, uint32_t iDirtyFlags, uint32_t iFlags)
{
	xui_style_property_info_t tInfo;

	if ( xuiStyleFindProperty(pContext, sName) != 0 ) return;
	memset(&tInfo, 0, sizeof(tInfo));
	tInfo.iSize = sizeof(tInfo);
	tInfo.sName = sName;
	tInfo.iValueType = iValueType;
	tInfo.iDirtyFlags = iDirtyFlags;
	tInfo.iFlags = iFlags;
	tInfo.pWidgetType = pType;
	(void)xuiStyleRegisterProperty(pContext, &tInfo, NULL);
}

static int __xuiInventoryPreparePaint(xui_widget pWidget)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	xui_context pContext = xuiWidgetGetContext(pWidget);
	xui_proxy pProxy;
	int bGridChanged;
	int bTooltipChanged;
	int iRow;
	int iColumn;
	int iSlot;
	int iRet;

	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pProxy = xuiInternalContextGetProxy(pContext);
	bGridChanged = 0;
	bTooltipChanged = 0;
	if ( (xuiWidgetTooltipGetOwner(pContext) == pWidget) &&
	     (pContext->pTooltipPopupWidget != NULL) ) {
		bTooltipChanged = __xuiInventorySyncSlotIcon(pProxy, pData, pData->iTooltipSlot);
		bGridChanged |= bTooltipChanged;
	}
	if ( pData->bDragging ) {
		bGridChanged |= __xuiInventorySyncSlotIcon(pProxy, pData, pData->iDragSource);
	}
	if ( pData->tLastPaintRange.iPaintSlotCount > 0 ) {
		for ( iRow = pData->tLastPaintRange.iFirstRow;
		      iRow <= pData->tLastPaintRange.iLastRow; iRow++ ) {
			const int iRowStart = iRow * pData->tLastPaintRange.iTotalColumns;
			for ( iColumn = pData->tLastPaintRange.iFirstColumn;
			      iColumn <= pData->tLastPaintRange.iLastColumn; iColumn++ ) {
				if ( iColumn >= pData->iSlotCount - iRowStart ) break;
				iSlot = iRowStart + iColumn;
				bGridChanged |= __xuiInventorySyncSlotIcon(pProxy, pData, iSlot);
			}
		}
	}
	if ( bGridChanged ) {
		iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( pData->iChromeStyleVersion != pWidget->iStyleVersion ) {
		pData->iChromeStyleVersion = pWidget->iStyleVersion;
		bTooltipChanged = 1;
	}
	if ( bTooltipChanged && (xuiWidgetTooltipGetOwner(pContext) == pWidget) &&
	     (pContext->pTooltipPopupWidget != NULL) ) {
		return xuiWidgetInvalidate(pContext->pTooltipPopupWidget,
			XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	return XUI_OK;
}

static void __xuiInventoryRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
	uint32_t iPaintDirty;
	uint32_t iLayoutDirty;

	pType->onPreparePaint = __xuiInventoryPreparePaint;
	iPaintDirty = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	iLayoutDirty = XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.background.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.slot.background.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.slot.empty_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.slot.hover_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.slot.active_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.slot.selected_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.slot.disabled_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.slot.locked_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.slot.border_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.slot.quality_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.tooltip.icon_background_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.slot.focus_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.text.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.text.muted_color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.count.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.hotkey.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.cooldown.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.durability.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.drag.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.drop.color", XUI_STYLE_VALUE_COLOR, iPaintDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.slot.size", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.slot.gap", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.padding", XUI_STYLE_VALUE_FLOAT, iLayoutDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.icon.padding", XUI_STYLE_VALUE_FLOAT, iPaintDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.border.width", XUI_STYLE_VALUE_FLOAT, iPaintDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.wheel.step", XUI_STYLE_VALUE_FLOAT, iPaintDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.drag.threshold", XUI_STYLE_VALUE_FLOAT, iPaintDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "inventory.columns", XUI_STYLE_VALUE_INT, iLayoutDirty, 0);
	__xuiInventoryRegisterStyleProperty(pContext, pType, "font.name", XUI_STYLE_VALUE_STRING, iPaintDirty, XUI_STYLE_PROPERTY_INHERITED);
}

static int __xuiInventoryXsonSetText(xvalue* pTable, const char* sKey, const char* sValue)
{
	if ( sValue == NULL ) {
		return XUI_OK;
	}
	return xuiXrtValueObjectSetText(pTable, sKey, 0, (ptr)(void*)sValue, 0, FALSE) ? XUI_OK : XUI_ERROR_OUT_OF_MEMORY;
}

static int __xuiInventoryXsonSetInt(xvalue* pTable, const char* sKey, int iValue)
{
	return xuiXrtValueObjectSetInt(pTable, sKey, 0, iValue) ? XUI_OK : XUI_ERROR_OUT_OF_MEMORY;
}

static int __xuiInventoryXsonSetFloat(xvalue* pTable, const char* sKey, float fValue)
{
	return xuiXrtValueObjectSetFloat(pTable, sKey, 0, fValue) ? XUI_OK : XUI_ERROR_OUT_OF_MEMORY;
}

static int __xuiInventoryXsonSetBool(xvalue* pTable, const char* sKey, int bValue)
{
	return xuiXrtValueObjectSetBool(pTable, sKey, 0, bValue ? TRUE : FALSE) ? XUI_OK : XUI_ERROR_OUT_OF_MEMORY;
}

static int __xuiInventoryXsonSetObject(xvalue* pTable, const char* sKey, xvalue* pChild)
{
	if ( pChild == NULL ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	if ( !xuiXrtValueObjectSetTake(pTable, sKey, 0, pChild, TRUE) ) {
		xrtValueRelease(pChild);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	return XUI_OK;
}

static int __xuiInventoryXsonSetColor(xvalue* pTable, const char* sKey, uint32_t iColor)
{
	char sColor[16];

	snprintf(sColor, sizeof(sColor), "#%02X%02X%02X%02X",
		(unsigned int)((iColor >> 24) & 0xffu),
		(unsigned int)((iColor >> 16) & 0xffu),
		(unsigned int)((iColor >> 8) & 0xffu),
		(unsigned int)(iColor & 0xffu));
	sColor[sizeof(sColor) - 1u] = '\0';
	return __xuiInventoryXsonSetText(pTable, sKey, sColor);
}

static int __xuiInventoryXsonSetRect(xvalue* pTable, const char* sKey, xui_rect_t tRect)
{
	xvalue* pRect;
	int iRet;

	pRect = xrtValueObject();
	if ( pRect == NULL ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	iRet = __xuiInventoryXsonSetFloat(pRect, "x", tRect.fX);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetFloat(pRect, "y", tRect.fY);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetFloat(pRect, "w", tRect.fW);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetFloat(pRect, "h", tRect.fH);
	if ( iRet == XUI_OK ) {
		iRet = __xuiInventoryXsonSetObject(pTable, sKey, pRect);
		pRect = NULL;
	}
	if ( pRect != NULL ) {
		xrtValueRelease(pRect);
	}
	return iRet;
}

static int __xuiInventoryAppendSlotXValue(xvalue* pSlots, int iSlot, const xui_inventory_slot_t* pSlot)
{
	xvalue* pObj;
	xvalue* pAnimation;
	int iRet;

	pObj = xrtValueObject();
	if ( pObj == NULL ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	iRet = __xuiInventoryXsonSetInt(pObj, "index", iSlot);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pObj, "slotId", pSlot->iSlotId);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pObj, "itemId", pSlot->iItemId);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pObj, "count", pSlot->iCount);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pObj, "maxCount", pSlot->iMaxCount);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pObj, "slotType", pSlot->iSlotType);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pObj, "itemType", pSlot->iItemType);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pObj, "flags", (int)pSlot->iFlags);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetColor(pObj, "qualityColor", pSlot->iQualityColor);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetColor(pObj, "iconTint", pSlot->iIconTint);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetBool(pObj, "hasIcon", pSlot->pIcon != NULL);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetRect(pObj, "iconSrc", pSlot->tIconSrc);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetFloat(pObj, "cooldownRate", pSlot->fCooldownRate);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetFloat(pObj, "durabilityRate", pSlot->fDurabilityRate);
	if ( iRet == XUI_OK && pSlot->sText[0] != '\0' ) iRet = __xuiInventoryXsonSetText(pObj, "text", pSlot->sText);
	if ( iRet == XUI_OK && pSlot->sHotkey[0] != '\0' ) iRet = __xuiInventoryXsonSetText(pObj, "hotkey", pSlot->sHotkey);
	if ( iRet == XUI_OK && ((pSlot->pAnimation != NULL) || ((pSlot->iFlags & XUI_INVENTORY_SLOT_ANIMATION) != 0u) ||
	     (pSlot->iAnimationFlags != 0u) || (pSlot->fAnimationScale != 1.0f) || (pSlot->iAnimationTint != XUI_COLOR_WHITE)) ) {
		pAnimation = xrtValueObject();
		if ( pAnimation == NULL ) {
			iRet = XUI_ERROR_OUT_OF_MEMORY;
		} else {
			iRet = __xuiInventoryXsonSetBool(pAnimation, "hasObject", pSlot->pAnimation != NULL);
			if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pAnimation, "flags", (int)pSlot->iAnimationFlags);
			if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetFloat(pAnimation, "scale", pSlot->fAnimationScale);
			if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetColor(pAnimation, "tint", pSlot->iAnimationTint);
			if ( iRet == XUI_OK ) {
				iRet = __xuiInventoryXsonSetObject(pObj, "animation", pAnimation);
				pAnimation = NULL;
			}
			if ( pAnimation != NULL ) {
				xrtValueRelease(pAnimation);
			}
		}
	}
	if ( iRet == XUI_OK ) {
		if ( !xuiXrtValueArrayAppendTake(pSlots, pObj, TRUE) ) {
			iRet = XUI_ERROR_OUT_OF_MEMORY;
		} else {
			pObj = NULL;
		}
	}
	if ( pObj != NULL ) {
		xrtValueRelease(pObj);
	}
	return iRet;
}

XUI_API xui_widget_type xuiInventoryGridGetType(xui_context pContext)
{
	xui_widget_type_desc_t tDesc;
	xui_cache_policy_t tPolicy;
	xui_widget_type pType;
	int iRet;

	if ( !xuiInternalContextIsValid(pContext) ) return NULL;
	pType = xuiWidgetFindType(pContext, "inventorygrid");
	if ( pType != NULL ) {
		__xuiInventoryRegisterStyleProperties(pContext, pType);
		return pType;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "inventorygrid";
	tDesc.pParent = xuiWidgetGetBaseType();
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY |
		XUI_WIDGET_TYPE_PREPARE_FRAME_DEPENDENT;
	tDesc.iTypeDataSize = sizeof(xui_inventory_grid_data_t);
	tDesc.onInit = __xuiInventoryInit;
	tDesc.onDestroy = __xuiInventoryDestroy;
	tDesc.onContentMeasure = __xuiInventoryContentMeasure;
	tDesc.onLayoutComplete = __xuiInventoryLayoutComplete;
	tDesc.onCacheRender = __xuiInventoryCacheRender;
	__xuiInventoryDefaultLayout(&tDesc.tLayout);
	__xuiInventoryDefaultCachePolicy(&tPolicy);
	tDesc.tCachePolicy = tPolicy;
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) return NULL;
	pType->onTraceOwnership = __xuiInventoryTraceSlots;
	__xuiInventoryRegisterStyleProperties(pContext, pType);
	    static const size_t fontOffsets[]={offsetof(xui_inventory_grid_data_t,pFont)};
    pType->pFontOffsets=fontOffsets;pType->iFontSlotCount=sizeof(fontOffsets)/sizeof(fontOffsets[0]);
    return pType;
}

XUI_API int xuiInventoryGridCreate(xui_context pContext, xui_widget* ppWidget, const xui_inventory_grid_desc_t* pDesc)
{
	xui_widget_type pType;

	if ( ppWidget == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppWidget = NULL;
	if ( !xuiInternalContextIsValid(pContext) || !__xuiInventoryDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	pType = xuiInventoryGridGetType(pContext);
	if ( pType == NULL ) return XUI_ERROR_NOT_INITIALIZED;
	return xuiWidgetCreateTyped(pContext, pType, ppWidget, pDesc);
}

XUI_API int xuiInventoryGridSetSlotCount(xui_widget pWidget, int iSlotCount)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	xui_context pContext;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iRet = __xuiInventorySetSlotCountInternal(pWidget, pData, iSlotCount);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiInventoryGridGetSlotCount(xui_widget pWidget)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	return (pData != NULL) ? pData->iSlotCount : 0;
}

static void __xuiInventoryCopySlotMedia(xui_inventory_slot_t* pTo, const xui_inventory_slot_t* pFrom)
{
	pTo->pIcon = pFrom->pIcon;
	pTo->tIconSrc = pFrom->tIconSrc;
	pTo->iIconTint = pFrom->iIconTint;
	pTo->pAnimation = pFrom->pAnimation;
	pTo->iAnimationFlags = pFrom->iAnimationFlags;
	pTo->fAnimationScale = pFrom->fAnimationScale;
	pTo->iAnimationTint = pFrom->iAnimationTint;
	pTo->iFlags |= pFrom->iFlags & XUI_INVENTORY_SLOT_ANIMATION;
}

typedef enum xui_inventory_slot_update_t {
	XUI_INVENTORY_UPDATE_SLOT,
	XUI_INVENTORY_UPDATE_CONTENT,
	XUI_INVENTORY_UPDATE_DESCRIPTOR,
	XUI_INVENTORY_UPDATE_ICON
} xui_inventory_slot_update_t;

static xui_inventory_slot_t __xuiInventorySlotUpdate(xui_inventory_grid_data_t* pData, int iSlot,
	const xui_inventory_slot_t* pChange, xui_inventory_slot_update_t update)
{
	const xui_inventory_slot_t* pOld = &pData->arrSlots[iSlot];
	xui_inventory_slot_t slot = *pChange;
	if ( update == XUI_INVENTORY_UPDATE_CONTENT ) __xuiInventoryCopySlotMedia(&slot, pOld);
	if ( update == XUI_INVENTORY_UPDATE_DESCRIPTOR ) {
		slot.pAnimation = pOld->pAnimation;
		if ( __xuiInventoryFindPainter(pData, iSlot) != NULL ) slot.iFlags |= XUI_INVENTORY_SLOT_ANIMATION;
	}
	if ( update == XUI_INVENTORY_UPDATE_ICON ) {
		slot = *pOld;
		slot.pIcon = pChange->pIcon;
		slot.tIconSrc = pChange->tIconSrc;
		slot.iIconTint = pChange->iIconTint;
	}
	slot.iSlotId = slot.iSlotId != 0 ? slot.iSlotId : iSlot;
	__xuiInventoryNormalizeSlot(&slot);
	if ( pData->tLayout.iSelectionMode == XUI_INVENTORY_SELECTION_NONE ||
	     !__xuiInventorySlotEnabled(&slot) ) slot.iFlags &= ~XUI_INVENTORY_SLOT_SELECTED;
	return slot;
}

static int __xuiInventorySetSlot(xui_widget pWidget, xui_inventory_grid_data_t* pData, int iSlot,
	const xui_inventory_slot_t* pSlot, xui_inventory_slot_update_t update)
{
	if ( (pData == NULL) || (iSlot < 0) || (iSlot >= pData->iSlotCount) || !__xuiInventorySlotValid(pSlot) ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_inventory_slot_t change;
	if ( pSlot != NULL ) change = *pSlot;
	else __xuiInventoryResetSlot(&change, iSlot);
	xui_inventory_slot_t tSlot = __xuiInventorySlotUpdate(pData, iSlot, &change, update);
	if ( __xuiInventorySlotEqual(&pData->arrSlots[iSlot], &tSlot) &&
	     (update != XUI_INVENTORY_UPDATE_SLOT || __xuiInventoryFindPainter(pData, iSlot) == NULL) ) return XUI_OK;
	xui_context pContext = pWidget->pContext;
	bool bOwned = pData->bOwnIcons;
	xui_surface pRelease = NULL;
	xui_callback_record_t* pRetiredPainters = NULL;
	int iRet = XUI_OK;
	if ( bOwned && update != XUI_INVENTORY_UPDATE_CONTENT && tSlot.pIcon != NULL ) {
		iRet = xuiInternalSurfaceAdmit(pContext, tSlot.pIcon);
		if ( iRet != XUI_OK ) return iRet;
		pRelease = tSlot.pIcon;
	}
	if ( pData->bPointerDown && ((pData->iActiveSlot == iSlot) || (pData->iDragSource == iSlot) || (pData->iDropTarget == iSlot)) ) {
		iRet = __xuiInventoryCancelPointer(pWidget, pData, 1);
		if ( iRet != XUI_OK ) goto done;
		if ( !__xuiInventoryDataAlive(pWidget, pData) || iSlot >= pData->iSlotCount ) {
			iRet = XUI_ERROR_INVALID_ARGUMENT;
			goto done;
		}
		if ( update != XUI_INVENTORY_UPDATE_SLOT ) tSlot = __xuiInventorySlotUpdate(pData, iSlot, &change, update);
	}
	if ( (pData->iSplitSlot == iSlot) &&
	     (((tSlot.iFlags & (XUI_INVENTORY_SLOT_EMPTY | XUI_INVENTORY_SLOT_DISABLED | XUI_INVENTORY_SLOT_LOCKED)) != 0u) || (tSlot.iCount <= 1)) ) {
		iRet = __xuiInventoryCloseSplitPopupInternal(pWidget, pData);
		if ( iRet != XUI_OK ) goto done;
		if ( !__xuiInventoryDataAlive(pWidget, pData) || iSlot >= pData->iSlotCount ) {
			iRet = XUI_ERROR_INVALID_ARGUMENT;
			goto done;
		}
		if ( update != XUI_INVENTORY_UPDATE_SLOT ) tSlot = __xuiInventorySlotUpdate(pData, iSlot, &change, update);
	}
	iRet = __xuiInventoryInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) goto done;
	xrtownershipscope mutation = {0};
	bool bMutate = bOwned || (update == XUI_INVENTORY_UPDATE_SLOT && pData->iSlotPainterCount != 0);
	if ( bMutate && !xrtOwnershipMutationBegin(&mutation) ) {
		iRet = XUI_ERROR_INVALID_STATE;
		goto done;
	}
	if ( bOwned && pData->arrSlots[iSlot].pIcon != tSlot.pIcon ) {
		pRelease = pData->arrSlots[iSlot].pIcon;
	}
	int iOldCurrent = pData->iCurrent;
	int bWasSelected = __xuiInventorySelected(&pData->arrSlots[iSlot]);
	pData->arrSlots[iSlot] = tSlot;
	if ( update == XUI_INVENTORY_UPDATE_SLOT ) pRetiredPainters = __xuiInventoryDetachPainters(pData, iSlot, iSlot + 1);
	if ( bMutate && !xrtOwnershipScopeEnd(&mutation) ) abort();
	int bSelectionChanged = __xuiInventoryNormalizeSelectionState(pData,
		!bWasSelected && __xuiInventorySelected(&tSlot) ? iSlot : -1, false);
	__xuiInventoryIncrementCounter(&pData->iChangeCount);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	if ( bSelectionChanged || bWasSelected != __xuiInventorySelected(&pData->arrSlots[iSlot]) ) {
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	}
	if ( pData->iCurrent != iOldCurrent ) {
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	}
done:
	if ( pRelease != NULL ) {
		xerror* first = xrtTakeError();
		xuiInternalContextCleanupOutcome(pContext, xuiSurfaceReleaseChecked(pRelease), &iRet, &first);
		xrtSetErrorTake(first);
	}
	return __xuiInventoryReleasePainters(pContext, pRetiredPainters, iRet);
}

XUI_API int xuiInventoryGridSetSlot(xui_widget pWidget, int iSlot, const xui_inventory_slot_t* pSlot)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_context pContext = pWidget->pContext;
	xuiInternalOperationEnter(pContext);
	int status = __xuiInventorySetSlot(pWidget, pData, iSlot, pSlot, XUI_INVENTORY_UPDATE_SLOT);
	xuiInternalOperationLeave(pContext);
	return status;
}

XUI_API int xuiInventoryGridGetSlot(xui_widget pWidget, int iSlot, xui_inventory_slot_t* pSlot)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( (pData == NULL) || (pSlot == NULL) || (iSlot < 0) || (iSlot >= pData->iSlotCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	*pSlot = pData->arrSlots[iSlot];
	return XUI_OK;
}

static void __xuiInventoryCopyDescription(xui_inventory_slot_t* pSlot,
	const xui_inventory_slot_settings_t* pSettings,const char* sText,const char* sHotkey)
{
	pSlot->iSlotId = pSettings->iSlotId;
	pSlot->iItemId = pSettings->iItemId;
	pSlot->iCount = pSettings->iCount;
	pSlot->iMaxCount = pSettings->iMaxCount;
	pSlot->iSlotType = pSettings->iSlotType;
	pSlot->iItemType = pSettings->iItemType;
	pSlot->iFlags = pSettings->iFlags;
	pSlot->iQualityColor = pSettings->iQualityColor;
	pSlot->fCooldownRate = pSettings->fCooldownRate;
	pSlot->fDurabilityRate = pSettings->fDurabilityRate;
	__xuiInventorySafeCopy(pSlot->sText, sizeof(pSlot->sText), sText);
	__xuiInventorySafeCopy(pSlot->sHotkey, sizeof(pSlot->sHotkey), sHotkey);
}

static xui_inventory_slot_settings_t __xuiInventorySlotSettings(const xui_inventory_slot_t* pSlot)
{
	return (xui_inventory_slot_settings_t){
		.iSlotId=pSlot->iSlotId, .iItemId=pSlot->iItemId, .iCount=pSlot->iCount, .iMaxCount=pSlot->iMaxCount,
		.iSlotType=pSlot->iSlotType, .iItemType=pSlot->iItemType, .iFlags=pSlot->iFlags,
		.iQualityColor=pSlot->iQualityColor, .fCooldownRate=pSlot->fCooldownRate,
		.fDurabilityRate=pSlot->fDurabilityRate};
}

XUI_API int xuiInventoryGridSetSlotContent(xui_widget pWidget, int iSlot, const xui_inventory_slot_content_t* pContent)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL || pContent == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_inventory_slot_t slot = {.iSize=sizeof(slot)};
	__xuiInventoryCopyDescription(&slot, &pContent->tSettings, pContent->sText, pContent->sHotkey);
	xui_context pContext = pWidget->pContext;
	xuiInternalOperationEnter(pContext);
	int status = __xuiInventorySetSlot(pWidget, pData, iSlot, &slot, XUI_INVENTORY_UPDATE_CONTENT);
	xuiInternalOperationLeave(pContext);
	return status;
}

XUI_API int xuiInventoryGridGetSlotContent(xui_widget pWidget, int iSlot, xui_inventory_slot_content_t* pContent)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL || pContent == NULL || iSlot < 0 || iSlot >= pData->iSlotCount ) return XUI_ERROR_INVALID_ARGUMENT;
	const xui_inventory_slot_t* p = &pData->arrSlots[iSlot];
	*pContent = (xui_inventory_slot_content_t){
		.tSettings=__xuiInventorySlotSettings(p),
		.sText=p->sText, .sHotkey=p->sHotkey};
	return XUI_OK;
}

XUI_API int xuiInventoryGridSetSlotDescriptor(xui_widget pWidget, int iSlot, const xui_inventory_slot_desc_t* pDesc)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL || pDesc == NULL || pDesc->iSize < sizeof(*pDesc) )
		return XUI_ERROR_INVALID_ARGUMENT;
	xui_inventory_slot_t slot = {.iSize=sizeof(slot), .pIcon=pDesc->pIcon, .tIconSrc=pDesc->tIconSrc,
		.iIconTint=pDesc->iIconTint, .iAnimationFlags=pDesc->iAnimationFlags,
		.fAnimationScale=pDesc->fAnimationScale, .iAnimationTint=pDesc->iAnimationTint};
	__xuiInventoryCopyDescription(&slot, &pDesc->tSettings, pDesc->sText, pDesc->sHotkey);
	xui_call_scope_t scope = {0};
	int status = xuiCallScopeBegin(pWidget->pContext, &scope);
	if ( status != XUI_OK ) return status;
	status = __xuiInventorySetSlot(pWidget, pData, iSlot, &slot, XUI_INVENTORY_UPDATE_DESCRIPTOR);
	return xuiInternalCallScopeEndRestored(&scope, status, xrtTakeError());
}

XUI_API int xuiInventoryGridGetSlotDescriptor(xui_widget pWidget, int iSlot, xui_inventory_slot_desc_t* pDesc)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL || pDesc == NULL || pDesc->iSize < sizeof(*pDesc) || iSlot < 0 || iSlot >= pData->iSlotCount )
		return XUI_ERROR_INVALID_ARGUMENT;
	const xui_inventory_slot_t* pSlot = &pData->arrSlots[iSlot];
	*pDesc = (xui_inventory_slot_desc_t){.iSize=sizeof(*pDesc), .tSettings=__xuiInventorySlotSettings(pSlot),
		.sText=pSlot->sText, .sHotkey=pSlot->sHotkey, .pIcon=pSlot->pIcon, .tIconSrc=pSlot->tIconSrc,
		.iIconTint=pSlot->iIconTint, .iAnimationFlags=pSlot->iAnimationFlags,
		.fAnimationScale=pSlot->fAnimationScale, .iAnimationTint=pSlot->iAnimationTint};
	return XUI_OK;
}

XUI_API int xuiInventoryGridSetSlotIcon(xui_widget pWidget, int iSlot, xui_surface pIcon, xui_rect_t tSource, uint32_t iTint)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	const xui_inventory_slot_t change = {.iSize=sizeof(change), .pIcon=pIcon, .tIconSrc=tSource, .iIconTint=iTint};
	xui_context pContext = pWidget->pContext;
	xuiInternalOperationEnter(pContext);
	int status = __xuiInventorySetSlot(pWidget, pData, iSlot, &change, XUI_INVENTORY_UPDATE_ICON);
	xuiInternalOperationLeave(pContext);
	return status;
}

XUI_API int xuiInventoryGridGetSlotIcon(xui_widget pWidget, int iSlot, xui_surface* pIcon, xui_rect_t* pSource, uint32_t* pTint)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pIcon != NULL ) *pIcon = NULL;
	if ( pData == NULL || iSlot < 0 || iSlot >= pData->iSlotCount ) return XUI_ERROR_INVALID_ARGUMENT;
	const xui_inventory_slot_t* slot = &pData->arrSlots[iSlot];
	if ( pIcon != NULL ) *pIcon = slot->pIcon;
	if ( pSource != NULL ) *pSource = slot->tIconSrc;
	if ( pTint != NULL ) *pTint = slot->iIconTint;
	return XUI_OK;
}

XUI_API int xuiInventoryGridClearSlot(xui_widget pWidget, int iSlot)
{
	xui_inventory_slot_t tSlot;

	if ( iSlot < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(&tSlot, 0, sizeof(tSlot));
	tSlot.iSize = sizeof(tSlot);
	tSlot.iSlotId = iSlot;
	tSlot.iIconTint = XUI_COLOR_WHITE;
	tSlot.iAnimationTint = XUI_COLOR_WHITE;
	tSlot.fAnimationScale = 1.0f;
	tSlot.iFlags = XUI_INVENTORY_SLOT_EMPTY;
	return xuiInventoryGridSetSlot(pWidget, iSlot, &tSlot);
}

XUI_API int xuiInventoryGridClearAll(xui_widget pWidget)
{
	xui_inventory_grid_data_t* pData;
	xui_context pContext;
	int i;
	int iRet;

	pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iRet = __xuiInventoryCancelPointer(pWidget, pData, 1);
	if ( iRet == XUI_OK && __xuiInventoryDataAlive(pWidget, pData) ) {
		iRet = __xuiInventoryCloseSplitPopupInternal(pWidget, pData);
	}
	if ( iRet == XUI_OK && __xuiInventoryDataAlive(pWidget, pData) ) {
		iRet = __xuiInventoryInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	if ( iRet != XUI_OK || !__xuiInventoryDataAlive(pWidget, pData) ) {
		xuiInternalOperationLeave(pContext);
		return (iRet != XUI_OK) ? iRet : XUI_ERROR_INVALID_ARGUMENT;
	}
	bool bOwned = pData->bOwnIcons;
	bool bMutate = bOwned || pData->iSlotPainterCount != 0;
	int iIcons = 0;
	if ( bOwned ) {
		for ( i = 0; i < pData->iSlotCount; i++ ) iIcons += pData->arrSlots[i].pIcon != NULL;
	}
	xui_surface* arrRetired = NULL;
	if ( iIcons > 0 ) {
		arrRetired = xrtMalloc(sizeof(*arrRetired) * (size_t)iIcons);
		if ( arrRetired == NULL ) {
			xuiInternalOperationLeave(pContext);
			return XUI_ERROR_OUT_OF_MEMORY;
		}
	}
	xrtownershipscope mutation = {0};
	if ( bMutate && !xrtOwnershipMutationBegin(&mutation) ) {
		xrtFree(arrRetired);
		xuiInternalOperationLeave(pContext);
		return XUI_ERROR_INVALID_STATE;
	}
	int iRetired = 0;
	for ( i = 0; i < pData->iSlotCount; i++ ) {
		if ( bOwned && pData->arrSlots[i].pIcon != NULL ) arrRetired[iRetired++] = pData->arrSlots[i].pIcon;
		__xuiInventoryResetSlot(&pData->arrSlots[i], i);
	}
	xui_callback_record_t* pRetiredPainters = __xuiInventoryDetachPainters(pData, 0, INT_MAX);
	if ( bMutate && !xrtOwnershipScopeEnd(&mutation) ) abort();
	pData->iCurrent = -1;
	pData->iHoverSlot = -1;
	pData->iActiveSlot = -1;
	pData->iAnchorSlot = -1;
	pData->iDragSource = -1;
	pData->iDropTarget = -1;
	__xuiInventoryIncrementCounter(&pData->iChangeCount);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	if ( iRetired > 0 ) {
		xerror* first = xrtTakeError();
		for ( i = 0; i < iRetired; i++ ) {
			xuiInternalContextCleanupOutcome(pContext, xuiSurfaceReleaseChecked(arrRetired[i]), &iRet, &first);
		}
		xrtSetErrorTake(first);
	}
	xrtFree(arrRetired);
	iRet = __xuiInventoryReleasePainters(pContext, pRetiredPainters, iRet);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiInventoryGridSetCurrent(xui_widget pWidget, int iSlot, int bNotify)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	xui_context pContext;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iRet = __xuiInventorySetCurrentInternal(pWidget, pData, iSlot, bNotify);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiInventoryGridGetCurrent(xui_widget pWidget)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	return (pData != NULL) ? pData->iCurrent : -1;
}

static int __xuiInventorySetSelected(xui_widget pWidget, xui_inventory_grid_data_t* pData,
	int iSlot, int bSelected, int bNotify, bool bUpdateCurrent, bool* pbChanged)
{
	xui_context pContext;
	int bWasSelected;
	int bChanged;
	int iRet;
	int iRevision;

	if ( pbChanged != NULL ) *pbChanged = false;
	if ( (pData == NULL) || (iSlot < 0) || (iSlot >= pData->iSlotCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	bSelected = bSelected ? 1 : 0;
	if ( bSelected && (pData->tLayout.iSelectionMode == XUI_INVENTORY_SELECTION_NONE ||
	     !__xuiInventorySlotEnabled(&pData->arrSlots[iSlot])) ) return XUI_OK;
	bWasSelected = __xuiInventorySelected(&pData->arrSlots[iSlot]);
	bChanged = (bWasSelected != bSelected);
	if ( pData->tLayout.iSelectionMode == XUI_INVENTORY_SELECTION_SINGLE && bSelected ) {
		int i;
		for ( i = 0; i < pData->iSlotCount; i++ ) {
			if ( (i != iSlot) && __xuiInventorySelected(&pData->arrSlots[i]) ) {
				/* Adding without replacing selection is not possible in this case. */
				if ( !bUpdateCurrent ) return XUI_ERROR_INVALID_STATE;
				bChanged = 1;
				break;
			}
		}
	}
	if ( !bChanged ) return XUI_OK;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iRevision = pData->iChangeCount;
	iRet = __xuiInventoryInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet == XUI_OK && (!__xuiInventoryDataAlive(pWidget, pData) || pData->iChangeCount != iRevision) ) {
		xuiInternalOperationLeave(pContext);
		return pbChanged != NULL ? XUI_ERROR_NOT_FOUND : XUI_OK;
	}
	if ( iRet != XUI_OK ) {
		xuiInternalOperationLeave(pContext);
		return iRet;
	}
	if ( pData->tLayout.iSelectionMode == XUI_INVENTORY_SELECTION_SINGLE && bSelected ) {
		(void)__xuiInventoryClearSelectionData(pData);
	}
	if ( bSelected ) {
		pData->arrSlots[iSlot].iFlags |= XUI_INVENTORY_SLOT_SELECTED;
		if ( bUpdateCurrent ) {
			pData->iCurrent = iSlot;
			pData->iAnchorSlot = iSlot;
		}
	} else {
		pData->arrSlots[iSlot].iFlags &= ~XUI_INVENTORY_SLOT_SELECTED;
		if ( bUpdateCurrent && pData->iCurrent == iSlot ) pData->iCurrent = -1;
	}
	__xuiInventoryIncrementCounter(&pData->iChangeCount);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	if ( bUpdateCurrent ) xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	iRevision = pData->iChangeCount;
	if ( bNotify ) {
		__xuiInventoryNotifySelect(pWidget, pData, bSelected ? iSlot : -1);
	}
	if ( pbChanged != NULL )
		*pbChanged = __xuiInventoryDataAlive(pWidget, pData) && pData->iChangeCount == iRevision;
	xuiInternalOperationLeave(pContext);
	return XUI_OK;
}

XUI_API int xuiInventoryGridSetSelected(xui_widget pWidget, int iSlot, int bSelected, int bNotify)
{
	return __xuiInventorySetSelected(pWidget, __xuiInventoryGetData(pWidget), iSlot, bSelected, bNotify, true, NULL);
}

#if defined(_WIN32)
int xuiInternalInventoryGridModifyAccessibleSelection(xui_widget pWidget, uint64_t iId, bool bAdd, bool* pbChanged)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryBuiltinAccessibleData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_UNSUPPORTED;
	if ( iId < 2 || iId > (uint64_t)pData->iSlotCount + 1u ) return XUI_ERROR_NOT_FOUND;
	const int iSlot = (int)(iId - 2);
	if ( !xuiInternalAccessibilityCanAct(pWidget) || pWidget->bAccessibleActionActive ||
	     pWidget->bAccessibleQueryActive || pData->tLayout.iSelectionMode == XUI_INVENTORY_SELECTION_NONE ||
	     !__xuiInventorySlotEnabled(&pData->arrSlots[iSlot]) ) return XUI_ERROR_INVALID_STATE;
	pWidget->bAccessibleActionActive = 1;
	int iRet = __xuiInventorySetSelected(pWidget, pData, iSlot, bAdd, 1, false, pbChanged);
	pWidget->bAccessibleActionActive = 0;
	return iRet;
}
#endif

XUI_API int xuiInventoryGridGetSelected(xui_widget pWidget, int iSlot)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( (pData == NULL) || (iSlot < 0) || (iSlot >= pData->iSlotCount) ) return 0;
	return __xuiInventorySelected(&pData->arrSlots[iSlot]);
}

XUI_API int xuiInventoryGridClearSelection(xui_widget pWidget)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	int bChanged;
	int i;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bChanged = 0;
	for ( i = 0; i < pData->iSlotCount; i++ ) {
		if ( __xuiInventorySelected(&pData->arrSlots[i]) ) {
			bChanged = 1;
			break;
		}
	}
	if ( !bChanged && (pData->iCurrent < 0) && (pData->iAnchorSlot < 0) ) return XUI_OK;
	iRet = __xuiInventoryInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	(void)__xuiInventoryClearSelectionData(pData);
	pData->iCurrent = -1;
	pData->iAnchorSlot = -1;
	__xuiInventoryIncrementCounter(&pData->iChangeCount);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_FOCUS_CHANGED);
	return XUI_OK;
}

XUI_API int xuiInventoryGridSetLayout(xui_widget pWidget, const xui_inventory_grid_layout_t* pLayout)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	xui_inventory_grid_layout_t tLayout;
	uint32_t iDirtyFlags;
	int bGeometryChanged;
	int bPaintChanged;
	int bSelectionModeChanged;
	int iKeepSelected;
	int i;
	int iRet;
	if ( (pData == NULL) || !__xuiInventoryLayoutValid(pLayout) ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiInventoryDefaultLayoutValues(&tLayout);
	__xuiInventoryApplyLayout(&tLayout, pLayout);
	if ( __xuiInventoryLayoutEqual(&pData->tLayout, &tLayout) ) return XUI_OK;
	bGeometryChanged = !__xuiInventoryLayoutGeometryEqual(&pData->tLayout, &tLayout);
	bSelectionModeChanged = pData->tLayout.iSelectionMode != tLayout.iSelectionMode;
	bPaintChanged = bSelectionModeChanged ||
		(pData->tLayout.fIconPadding != tLayout.fIconPadding) ||
		(pData->tLayout.fBorderWidth != tLayout.fBorderWidth);
	iDirtyFlags = 0u;
	if ( bGeometryChanged ) {
		iDirtyFlags = XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	} else if ( bPaintChanged ) {
		iDirtyFlags = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	}
	if ( iDirtyFlags != 0u ) {
		iRet = __xuiInventoryInvalidate(pWidget, iDirtyFlags);
		if ( iRet != XUI_OK ) return iRet;
	}
	pData->tLayout = tLayout;
	if ( pData->tLayout.iSelectionMode == XUI_INVENTORY_SELECTION_NONE ) {
		(void)__xuiInventoryClearSelectionData(pData);
		pData->iAnchorSlot = -1;
	} else if ( pData->tLayout.iSelectionMode == XUI_INVENTORY_SELECTION_SINGLE ) {
		iKeepSelected = (pData->iCurrent >= 0 && pData->iCurrent < pData->iSlotCount &&
		                 __xuiInventorySelected(&pData->arrSlots[pData->iCurrent])) ? pData->iCurrent : -1;
		for ( i = 0; i < pData->iSlotCount; i++ ) {
			if ( !__xuiInventorySelected(&pData->arrSlots[i]) ) continue;
			if ( iKeepSelected < 0 ) iKeepSelected = i;
			else if ( i != iKeepSelected ) pData->arrSlots[i].iFlags &= ~XUI_INVENTORY_SLOT_SELECTED;
		}
		if ( iKeepSelected >= 0 ) {
			pData->iCurrent = iKeepSelected;
			pData->iAnchorSlot = iKeepSelected;
		}
	}
	__xuiInventoryIncrementCounter(&pData->iChangeCount);
	if ( bGeometryChanged ) {
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	}
	if ( bSelectionModeChanged ) {
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	}
	return XUI_OK;
}

XUI_API int xuiInventoryGridGetLayout(xui_widget pWidget, xui_inventory_grid_layout_t* pLayout)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( (pData == NULL) || (pLayout == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	*pLayout = pData->tLayout;
	return XUI_OK;
}

XUI_API int xuiInventoryGridSetFont(xui_widget pWidget, xui_font pFont)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	xui_font pResolvedFont;
	xui_font pOldFont;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pResolvedFont = (pFont != NULL) ? pFont : xuiGetDefaultFont(xuiWidgetGetContext(pWidget));
	if ( pData->pFont == pResolvedFont ) return XUI_OK;
    xui_font_slot_update_t fontUpdate={0};
    int fontStatus=xuiInternalFontSlotPrepare(pWidget->pContext,&pData->pFont,pResolvedFont,pWidget->bTypeInitialized!=0,true,&fontUpdate);
    if(fontStatus!=XUI_OK)return fontStatus;
    fontUpdate.widget=pWidget;
	pOldFont = pData->pFont;
	iRet = __xuiInventoryInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return xuiInternalFontSlotEnd(&fontUpdate,true,iRet);
	iRet = (pData->pSplitTitle != NULL) ? xuiLabelSetFont(pData->pSplitTitle, pResolvedFont) : XUI_OK;
	if ( iRet == XUI_OK && pData->pSplitInput != NULL ) iRet = xuiNumericInputSetFont(pData->pSplitInput, pResolvedFont);
	if ( iRet == XUI_OK && pData->pSplitOk != NULL ) iRet = xuiButtonSetFont(pData->pSplitOk, pResolvedFont);
	if ( iRet == XUI_OK && pData->pSplitCancel != NULL ) iRet = xuiButtonSetFont(pData->pSplitCancel, pResolvedFont);
	if ( iRet != XUI_OK ) {
		if ( pData->pSplitTitle != NULL ) (void)xuiLabelSetFont(pData->pSplitTitle, pOldFont);
		if ( pData->pSplitInput != NULL ) (void)xuiNumericInputSetFont(pData->pSplitInput, pOldFont);
		if ( pData->pSplitOk != NULL ) (void)xuiButtonSetFont(pData->pSplitOk, pOldFont);
		if ( pData->pSplitCancel != NULL ) (void)xuiButtonSetFont(pData->pSplitCancel, pOldFont);
		return xuiInternalFontSlotEnd(&fontUpdate,true,iRet);
	}
	fontStatus=xuiInternalFontSlotPublish(&fontUpdate);
    if(fontStatus!=XUI_OK)return xuiInternalFontSlotEnd(&fontUpdate,true,fontStatus);
	return xuiInternalFontSlotEnd(&fontUpdate,true,XUI_OK);
}

XUI_API xui_font xuiInventoryGridGetFont(xui_widget pWidget)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	return (pData != NULL) ? pData->pFont : NULL;
}

XUI_API int xuiInventoryGridSetMetrics(xui_widget pWidget, float fSlotSize, float fSlotGap, float fPadding, float fIconPadding, float fBorderWidth)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	uint32_t iDirtyFlags;
	int iRet;
	if ( (pData == NULL) || !__xuiInventoryFloatValid(fSlotSize) || (fSlotSize <= 0.0f) ||
	     !__xuiInventoryFloatValid(fSlotGap) || !__xuiInventoryFloatValid(fPadding) ||
	     !__xuiInventoryFloatValid(fIconPadding) || !__xuiInventoryFloatValid(fBorderWidth) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( (pData->tLayout.fSlotSize == fSlotSize) && (pData->tLayout.fSlotGap == fSlotGap) &&
	     (pData->tLayout.fPadding == fPadding) && (pData->tLayout.fIconPadding == fIconPadding) &&
	     (pData->tLayout.fBorderWidth == fBorderWidth) ) return XUI_OK;
	iDirtyFlags = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	if ( (pData->tLayout.fSlotSize != fSlotSize) ||
	     (pData->tLayout.fSlotGap != fSlotGap) ||
	     (pData->tLayout.fPadding != fPadding) ) {
		iDirtyFlags |= XUI_WIDGET_DIRTY_LAYOUT;
	}
	iRet = xuiWidgetInvalidate(pWidget, iDirtyFlags);
	if ( iRet != XUI_OK ) return iRet;
	pData->tLayout.fSlotSize = fSlotSize;
	pData->tLayout.fSlotGap = fSlotGap;
	pData->tLayout.fPadding = fPadding;
	pData->tLayout.fIconPadding = fIconPadding;
	pData->tLayout.fBorderWidth = fBorderWidth;
	return XUI_OK;
}

XUI_API int xuiInventoryGridSetColors(xui_widget pWidget, const xui_inventory_grid_colors_t* pColors)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	int iRet;
	if ( (pData == NULL) || (pColors == NULL) ||
	     ((pColors->iSize != 0u) && (pColors->iSize < sizeof(*pColors))) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( __xuiInventoryColorsEqual(&pData->tColors, pColors) ) return XUI_OK;
	iRet = __xuiInventoryInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->tColors = *pColors;
	pData->tColors.iSize = sizeof(pData->tColors);
	return XUI_OK;
}

XUI_API int xuiInventoryGridGetColors(xui_widget pWidget, xui_inventory_grid_colors_t* pColors)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( (pData == NULL) || (pColors == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	*pColors = pData->tColors;
	return XUI_OK;
}

XUI_API xui_scroll_model_t* xuiInventoryGridGetScrollModel(xui_widget pWidget)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	return (pData != NULL) ? &pData->tScroll : NULL;
}

static int __xuiInventoryReadScroll(xui_widget pWidget, xui_inventory_grid_data_t* pData, xui_scroll_model_t* pSnapshot)
{
	xui_inventory_grid_style_t tResolved;
	__xuiInventoryResolve(pWidget, pData, &tResolved);
	int iRet = __xuiInventorySyncLayout(pWidget, pData, &tResolved);
	if ( iRet == XUI_OK ) *pSnapshot = pData->tScroll;
	return iRet;
}

XUI_API int xuiInventoryGridGetScrollSnapshot(xui_widget pWidget, xui_scroll_model_t* pSnapshot)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL || pSnapshot == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiInventoryReadScroll(pWidget, pData, pSnapshot);
}

static int __xuiInventoryScrollOffset(xui_widget pWidget, float fX, float fY, bool bRelative)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL || !__xuiInventoryFloatFinite(fX) || !__xuiInventoryFloatFinite(fY) ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_context pContext = pWidget->pContext;
	xuiInternalOperationEnter(pContext);
	xui_scroll_model_t tNext;
	int iRet = __xuiInventoryReadScroll(pWidget, pData, &tNext);
	if ( iRet == XUI_OK ) {
		iRet = bRelative ? xuiScrollModelScrollBy(&tNext, fX, fY) : xuiScrollModelSetOffset(&tNext, fX, fY);
		if ( iRet == XUI_OK ) iRet = __xuiInventoryCommitScroll(pWidget, pData, &tNext, true, NULL);
	}
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiInventoryGridSetScrollOffset(xui_widget pWidget, float fX, float fY)
{
	return __xuiInventoryScrollOffset(pWidget, fX, fY, false);
}

XUI_API int xuiInventoryGridScrollBy(xui_widget pWidget, float fDeltaX, float fDeltaY)
{
	return __xuiInventoryScrollOffset(pWidget, fDeltaX, fDeltaY, true);
}

static int __xuiInventoryRevealRect(xui_widget pWidget, xui_inventory_grid_data_t* pData,
	xui_rect_t tContentRect, xui_scroll_model_t* pNext, bool bCountChange)
{
	int iRet = xuiScrollModelEnsureRectVisible(pNext, tContentRect);
	if ( iRet != XUI_OK ) return iRet;
	return __xuiInventoryCommitScroll(pWidget, pData, pNext, bCountChange, NULL);
}

XUI_API int xuiInventoryGridEnsureContentRectVisible(xui_widget pWidget, xui_rect_t tContentRect)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_context pContext = pWidget->pContext;
	xuiInternalOperationEnter(pContext);
	xui_scroll_model_t tNext;
	int iRet = __xuiInventoryReadScroll(pWidget, pData, &tNext);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryRevealRect(pWidget, pData, tContentRect, &tNext, true);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiInventoryGridGetSlotRect(xui_widget pWidget, int iSlot, xui_rect_t* pRect)
{
	xui_inventory_grid_data_t* pData;
	xui_inventory_grid_style_t tResolved;
	int iRet;

	pData = __xuiInventoryGetData(pWidget);
	if ( (pData == NULL) || (pRect == NULL) || (iSlot < 0) || (iSlot >= pData->iSlotCount) ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiInventoryResolve(pWidget, pData, &tResolved);
	iRet = __xuiInventorySyncLayout(pWidget, pData, &tResolved);
	if ( iRet != XUI_OK ) return iRet;
	*pRect = __xuiInventorySlotLocalRect(pWidget, pData, &tResolved, iSlot);
	return XUI_OK;
}

XUI_API int xuiInventoryGridHitTest(xui_widget pWidget, float fX, float fY, xui_inventory_hit_t* pHit)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( (pData == NULL) || (pHit == NULL) ||
	     !__xuiInventoryFloatFinite(fX) || !__xuiInventoryFloatFinite(fY) ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiInventoryHitWorld(pWidget, pData, fX, fY, false, pHit);
}

XUI_API int xuiInventoryGridEnsureSlotVisible(xui_widget pWidget, int iSlot)
{
	xui_inventory_grid_data_t* pData;
	xui_inventory_grid_style_t tResolved;
	int iRet;

	pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( (iSlot < 0) || (iSlot >= pData->iSlotCount) ) return XUI_OK;
	__xuiInventoryResolve(pWidget, pData, &tResolved);
	iRet = __xuiInventorySyncLayout(pWidget, pData, &tResolved);
	if ( iRet != XUI_OK ) return iRet;
	xui_scroll_model_t tNext = pData->tScroll;
	xui_rect_t tContent = __xuiInventorySlotContentRect(pData, &tResolved, iSlot);
	return __xuiInventoryRevealRect(pWidget, pData, tContent, &tNext, false);
}

XUI_API int xuiInventoryGridGetVisibleRange(xui_widget pWidget, xui_inventory_visible_range_t* pRange)
{
	xui_inventory_grid_data_t* pData;
	xui_inventory_grid_style_t tResolved;
	int iRet;

	pData = __xuiInventoryGetData(pWidget);
	if ( (pData == NULL) || (pRange == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiInventoryResolve(pWidget, pData, &tResolved);
	iRet = __xuiInventorySyncLayout(pWidget, pData, &tResolved);
	if ( iRet != XUI_OK ) return iRet;
	return __xuiInventoryComputeVisibleRange(pWidget, pData, &tResolved, pRange);
}

XUI_API int xuiInventoryGridGetLastPaintRange(xui_widget pWidget, xui_inventory_visible_range_t* pRange)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( (pData == NULL) || (pRange == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	*pRange = pData->tLastPaintRange;
	return XUI_OK;
}

XUI_API int xuiInventoryGridGetLastPaintSlotCount(xui_widget pWidget)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	return (pData != NULL) ? pData->iLastPaintSlotCount : 0;
}

static int __xuiInventoryQuerySlots(xui_widget pWidget, const xui_inventory_slot_query_t* pQuery,
	int* arrSlots, int iSlotCapacity, int* pSlotCount, xui_inventory_indices* pOwned)
{
	xui_inventory_grid_data_t* pData;
	xui_inventory_sort_context_t tSort;
	xui_inventory_slot_query_t tQuery;
	const xui_inventory_slot_query_t* pEffectiveQuery;
	xui_inventory_slot_t* arrSnapshot;
	const xui_inventory_slot_t* arrRead;
	xui_inventory_indices pIndices = NULL;
	int* arrMatched;
	char* sNeedleCopy;
	xui_context pContext;
	int i;
	int iMatched;
	int iCopyCount;
	int iSortMode;
	int iRet;
	int iSnapshotCount;
	uint32_t iAllowedFlags;

	pData = __xuiInventoryGetData(pWidget);
	if ( (pData == NULL) || (pSlotCount == NULL) || (iSlotCapacity < 0) || ((iSlotCapacity > 0) && (arrSlots == NULL)) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( (pQuery != NULL) && (pQuery->iSize != 0u) && (pQuery->iSize < sizeof(*pQuery)) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iAllowedFlags = XUI_INVENTORY_QUERY_EXCLUDE_EMPTY | XUI_INVENTORY_QUERY_CASE_INSENSITIVE | XUI_INVENTORY_QUERY_SORT_DESCENDING;
	if ( (pQuery != NULL) && (((pQuery->iFlags & ~iAllowedFlags) != 0u) ||
	     !__xuiInventorySortModeValid(pQuery->iSortMode) ||
	     ((pQuery->iSortMode == XUI_INVENTORY_SORT_CUSTOM) && (pQuery->onCompare == NULL))) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*pSlotCount = 0;
	if ( pData->iSlotCount <= 0 ) {
		if ( pOwned != NULL ) {
			*pOwned = __xuiInventoryIndicesCreate(0);
			if ( *pOwned == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
		}
		return XUI_OK;
	}
	iSnapshotCount = pData->iSlotCount;
	bool bCallbacks = pQuery != NULL && (pQuery->onFilter != NULL || pQuery->onCompare != NULL);
	if ( (size_t)iSnapshotCount > ((size_t)-1) / sizeof(*arrSnapshot) ||
	     (size_t)iSnapshotCount > ((size_t)-1) / sizeof(*arrMatched) ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	arrSnapshot = NULL;
	arrMatched = NULL;
	sNeedleCopy = NULL;
	pEffectiveQuery = NULL;
	if ( pQuery != NULL ) {
		tQuery = *pQuery;
		tQuery.iSize = sizeof(tQuery);
		if ( bCallbacks && pQuery->sTextContains != NULL ) {
			sNeedleCopy = xrtStrDup(pQuery->sTextContains);
			if ( sNeedleCopy == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
			tQuery.sTextContains = sNeedleCopy;
		}
		pEffectiveQuery = &tQuery;
	}
	arrRead = pData->arrSlots;
	if ( bCallbacks ) {
		arrSnapshot = (xui_inventory_slot_t*)xrtMalloc(sizeof(*arrSnapshot) * (size_t)iSnapshotCount);
		if ( arrSnapshot == NULL ) {
			xrtFree(sNeedleCopy);
			return XUI_ERROR_OUT_OF_MEMORY;
		}
		memcpy(arrSnapshot, arrRead, sizeof(*arrSnapshot) * (size_t)iSnapshotCount);
		arrRead = arrSnapshot;
	}
	if ( pOwned != NULL ) {
		pIndices = __xuiInventoryIndicesCreate((size_t)iSnapshotCount);
		arrMatched = pIndices != NULL ? pIndices->arrSlots : NULL;
	} else {
		arrMatched = (int*)xrtMalloc(sizeof(*arrMatched) * (size_t)iSnapshotCount);
	}
	if ( arrMatched == NULL ) {
		xrtFree(arrSnapshot);
		xrtFree(sNeedleCopy);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iRet = XUI_OK;
	iMatched = 0;
	for ( i = 0; i < iSnapshotCount; i++ ) {
		if ( __xuiInventoryQueryMatches(pWidget, arrRead, iSnapshotCount, pEffectiveQuery, i) ) {
			arrMatched[iMatched++] = i;
		}
		if ( bCallbacks && !__xuiInventoryWidgetAlive(pWidget) ) {
			iRet = XUI_ERROR_INVALID_ARGUMENT;
			goto cleanup;
		}
	}
	if ( iMatched > 1 ) {
		iSortMode = (pEffectiveQuery != NULL) ? pEffectiveQuery->iSortMode : XUI_INVENTORY_SORT_NONE;
		if ( (iSortMode == XUI_INVENTORY_SORT_NONE) && (pEffectiveQuery != NULL) && (pEffectiveQuery->onCompare != NULL) ) {
			iSortMode = XUI_INVENTORY_SORT_CUSTOM;
		}
		if ( (iSortMode != XUI_INVENTORY_SORT_NONE) || ((pEffectiveQuery != NULL) && ((pEffectiveQuery->iFlags & XUI_INVENTORY_QUERY_SORT_DESCENDING) != 0u)) ) {
			memset(&tSort, 0, sizeof(tSort));
			tSort.pWidget = pWidget;
			tSort.arrSlots = arrRead;
			tSort.iSlotCount = iSnapshotCount;
			tSort.iSortMode = iSortMode;
			tSort.iFlags = (pEffectiveQuery != NULL) ? pEffectiveQuery->iFlags : 0u;
			tSort.onCompare = (pEffectiveQuery != NULL) ? pEffectiveQuery->onCompare : NULL;
			tSort.pCompareUser = (pEffectiveQuery != NULL) ? pEffectiveQuery->pCompareUser : NULL;
			__xuiInventorySortIndices(&tSort, arrMatched, 0, iMatched - 1);
			if ( tSort.bAborted ) {
				iRet = XUI_ERROR_INVALID_ARGUMENT;
				goto cleanup;
			}
		}
	}
	*pSlotCount = iMatched;
	if ( pOwned != NULL ) {
		pIndices->iCount = (size_t)iMatched;
		*pOwned = pIndices;
		pIndices = NULL;
	} else {
		iCopyCount = (iMatched < iSlotCapacity) ? iMatched : iSlotCapacity;
		if ( iCopyCount > 0 ) memcpy(arrSlots, arrMatched, sizeof(*arrSlots) * (size_t)iCopyCount);
	}

cleanup:
	if ( pOwned != NULL ) xuiInventoryIndicesRelease(pIndices);
	else xrtFree(arrMatched);
	xrtFree(arrSnapshot);
	xrtFree(sNeedleCopy);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiInventoryGridQuerySlots(xui_widget pWidget, const xui_inventory_slot_query_t* pQuery,
	int* arrSlots, int iSlotCapacity, int* pSlotCount)
{
	return __xuiInventoryQuerySlots(pWidget, pQuery, arrSlots, iSlotCapacity, pSlotCount, NULL);
}

XUI_API int xuiInventoryGridQuerySlotsOwned(xui_widget pWidget, const xui_inventory_slot_query_t* pQuery,
	xui_inventory_indices* pOut)
{
	if ( pOut == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*pOut = NULL;
	int iCount = 0;
	return __xuiInventoryQuerySlots(pWidget, pQuery, NULL, 0, &iCount, pOut);
}

static int __xuiInventorySortSlots(xui_widget pWidget, const int* arrSlots, int iSlotCount, int iSortMode,
	uint32_t iFlags, xui_inventory_compare_proc onCompare, void* pUser, int* arrOutput, xui_inventory_indices* pOwned)
{
	xui_inventory_grid_data_t* pData;
	xui_inventory_sort_context_t tSort;
	xui_inventory_slot_t* arrSnapshot = NULL;
	xui_inventory_indices pIndices = NULL;
	int* arrWork;
	xui_context pContext;
	int i;
	int iRet;

	pData = __xuiInventoryGetData(pWidget);
	if ( (pData == NULL) || (iSlotCount < 0) || ((iSlotCount > 0) && (arrSlots == NULL)) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( !__xuiInventorySortModeValid(iSortMode) ||
	     ((iFlags & ~(XUI_INVENTORY_QUERY_CASE_INSENSITIVE | XUI_INVENTORY_QUERY_SORT_DESCENDING)) != 0u) ||
	     ((iSortMode == XUI_INVENTORY_SORT_CUSTOM) && (onCompare == NULL)) ) return XUI_ERROR_INVALID_ARGUMENT;
	for ( i = 0; i < iSlotCount; i++ ) {
		if ( (arrSlots[i] < 0) || (arrSlots[i] >= pData->iSlotCount) ) {
			return XUI_ERROR_INVALID_ARGUMENT;
		}
	}
	if ( (iSortMode == XUI_INVENTORY_SORT_NONE) && (onCompare != NULL) ) {
		iSortMode = XUI_INVENTORY_SORT_CUSTOM;
	}
	bool bSort = iSlotCount > 1 && (iSortMode != XUI_INVENTORY_SORT_NONE ||
		(iFlags & XUI_INVENTORY_QUERY_SORT_DESCENDING) != 0u);
	if ( !bSort && pOwned == NULL ) return XUI_OK;
	if ( (size_t)iSlotCount > SIZE_MAX / sizeof(*arrWork) ) return XUI_ERROR_OUT_OF_MEMORY;
	if ( pOwned != NULL ) {
		pIndices = __xuiInventoryIndicesCreate((size_t)iSlotCount);
		arrWork = pIndices != NULL ? pIndices->arrSlots : NULL;
	} else {
		arrWork = (int*)xrtMalloc(sizeof(*arrWork) * (size_t)iSlotCount);
	}
	if ( arrWork == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	if ( iSlotCount > 0 ) memcpy(arrWork, arrSlots, sizeof(*arrWork) * (size_t)iSlotCount);
	if ( !bSort ) {
		*pOwned = pIndices;
		return XUI_OK;
	}
	if ( iSortMode == XUI_INVENTORY_SORT_CUSTOM ) {
		if ( (size_t)pData->iSlotCount <= SIZE_MAX / sizeof(*arrSnapshot) )
			arrSnapshot = (xui_inventory_slot_t*)xrtMalloc(sizeof(*arrSnapshot) * (size_t)pData->iSlotCount);
		if ( arrSnapshot == NULL ) {
			if ( pOwned != NULL ) xuiInventoryIndicesRelease(pIndices);
			else xrtFree(arrWork);
			return XUI_ERROR_OUT_OF_MEMORY;
		}
		memcpy(arrSnapshot, pData->arrSlots, sizeof(*arrSnapshot) * (size_t)pData->iSlotCount);
	}
	memset(&tSort, 0, sizeof(tSort));
	tSort.pWidget = pWidget;
	tSort.arrSlots = arrSnapshot != NULL ? arrSnapshot : pData->arrSlots;
	tSort.iSlotCount = pData->iSlotCount;
	tSort.iSortMode = iSortMode;
	tSort.iFlags = iFlags;
	tSort.onCompare = onCompare;
	tSort.pCompareUser = pUser;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	__xuiInventorySortIndices(&tSort, arrWork, 0, iSlotCount - 1);
	iRet = tSort.bAborted ? XUI_ERROR_INVALID_ARGUMENT : XUI_OK;
	if ( pOwned != NULL ) {
		if ( iRet == XUI_OK ) *pOwned = pIndices;
		else xuiInventoryIndicesRelease(pIndices);
	} else {
		if ( iRet == XUI_OK ) memcpy(arrOutput, arrWork, sizeof(*arrOutput) * (size_t)iSlotCount);
		xrtFree(arrWork);
	}
	xrtFree(arrSnapshot);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiInventoryGridSortSlots(xui_widget pWidget, int* arrSlots, int iSlotCount, int iSortMode,
	uint32_t iFlags, xui_inventory_compare_proc onCompare, void* pUser)
{
	return __xuiInventorySortSlots(pWidget, arrSlots, iSlotCount, iSortMode, iFlags, onCompare, pUser, arrSlots, NULL);
}

XUI_API int xuiInventoryGridSortSlotsOwned(xui_widget pWidget, const int* arrSlots, int iSlotCount,
	int iSortMode, uint32_t iFlags, xui_inventory_compare_proc onCompare, void* pUser, xui_inventory_indices* pOut)
{
	if ( pOut == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*pOut = NULL;
	return __xuiInventorySortSlots(pWidget, arrSlots, iSlotCount, iSortMode, iFlags, onCompare, pUser, NULL, pOut);
}

XUI_API int xuiInventoryGridSetGamepadProfile(xui_widget pWidget, const xui_inventory_gamepad_profile_t* pProfile)
{
	xui_inventory_grid_data_t* pData;
	xui_inventory_gamepad_profile_t tProfile;

	pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pProfile == NULL ) {
		__xuiInventoryDefaultGamepadProfile(&tProfile);
		if ( memcmp(&pData->tGamepadProfile, &tProfile, sizeof(tProfile)) != 0 ) pData->tGamepadProfile = tProfile;
		return XUI_OK;
	}
	if ( (pProfile->iSize != 0u) && (pProfile->iSize < sizeof(*pProfile)) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( (pProfile->iFlags & ~(XUI_INVENTORY_GAMEPAD_WRAP_ROWS |
	                         XUI_INVENTORY_GAMEPAD_WRAP_COLUMNS |
	                         XUI_INVENTORY_GAMEPAD_SKIP_DISABLED |
	                         XUI_INVENTORY_GAMEPAD_SELECT_ON_MOVE |
	                         XUI_INVENTORY_GAMEPAD_MULTI_SELECT_MODIFIERS)) != 0u ||
	     (pProfile->iAcceptButton < 0) || (pProfile->iCancelButton < 0) ||
	     (pProfile->iContextButton < 0) || (pProfile->iLeftButton < 0) ||
	     (pProfile->iRightButton < 0) || (pProfile->iUpButton < 0) ||
	     (pProfile->iDownButton < 0) || (pProfile->iPageUpButton < 0) ||
	     (pProfile->iPageDownButton < 0) || (pProfile->iHomeButton < 0) ||
	     (pProfile->iEndButton < 0) ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(&tProfile, 0, sizeof(tProfile));
	tProfile = *pProfile;
	tProfile.iSize = sizeof(tProfile);
	if ( memcmp(&pData->tGamepadProfile, &tProfile, sizeof(tProfile)) == 0 ) return XUI_OK;
	pData->tGamepadProfile = tProfile;
	return XUI_OK;
}

XUI_API int xuiInventoryGridGetGamepadProfile(xui_widget pWidget, xui_inventory_gamepad_profile_t* pProfile)
{
	xui_inventory_grid_data_t* pData;

	pData = __xuiInventoryGetData(pWidget);
	if ( (pData == NULL) || (pProfile == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	*pProfile = pData->tGamepadProfile;
	pProfile->iSize = sizeof(*pProfile);
	return XUI_OK;
}

static int __xuiInventoryGamepadButtonBody(xui_widget pWidget, int iButton, int bPressed, uint32_t iModifiers)
{
	xui_inventory_grid_data_t* pData;
	xui_inventory_grid_style_t tResolved;
	xui_inventory_gamepad_profile_t* pProfile;
	xui_rect_t tViewport;
	int iRows;
	int iDelta;
	int iTarget;
	int bSkipDisabled;
	int iRet;

	pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( (iButton == 0) || !bPressed ) return XUI_OK;
	if ( !__xuiInventoryCanInteract(pWidget) ) return XUI_OK;
	__xuiInventoryResolve(pWidget, pData, &tResolved);
	iRet = __xuiInventorySyncLayout(pWidget, pData, &tResolved);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiInventoryDataAlive(pWidget, pData) ) return XUI_OK;
	if ( !__xuiInventoryCanInteract(pWidget) ) return XUI_OK;
	pProfile = &pData->tGamepadProfile;
	if ( iButton == pProfile->iLeftButton ) {
		return __xuiInventoryGamepadMoveHorizontal(pWidget, pData, -1, iModifiers);
	}
	if ( iButton == pProfile->iRightButton ) {
		return __xuiInventoryGamepadMoveHorizontal(pWidget, pData, 1, iModifiers);
	}
	if ( iButton == pProfile->iUpButton ) {
		return __xuiInventoryGamepadMoveVertical(pWidget, pData, -pData->iResolvedColumns, iModifiers);
	}
	if ( iButton == pProfile->iDownButton ) {
		return __xuiInventoryGamepadMoveVertical(pWidget, pData, pData->iResolvedColumns, iModifiers);
	}
	if ( iButton == pProfile->iPageUpButton || iButton == pProfile->iPageDownButton ) {
		tViewport = xuiWidgetGetContentRect(pWidget);
		iRows = (int)(tViewport.fH / (tResolved.tLayout.fSlotSize + tResolved.tLayout.fSlotGap));
		if ( iRows < 1 ) iRows = 1;
		iDelta = iRows * pData->iResolvedColumns;
		if ( iButton == pProfile->iPageUpButton ) iDelta = -iDelta;
		return __xuiInventoryGamepadMoveLinear(pWidget, pData, iDelta, iModifiers);
	}
	bSkipDisabled = ((pProfile->iFlags & XUI_INVENTORY_GAMEPAD_SKIP_DISABLED) != 0u);
	if ( iButton == pProfile->iHomeButton ) {
		iTarget = __xuiInventoryGamepadFindTarget(pData, 0, 1, 0, pData->iSlotCount - 1, 0, bSkipDisabled);
		return __xuiInventoryGamepadSetTarget(pWidget, pData, iTarget, iModifiers);
	}
	if ( iButton == pProfile->iEndButton ) {
		iTarget = __xuiInventoryGamepadFindTarget(pData, pData->iSlotCount - 1, -1, 0, pData->iSlotCount - 1, 0, bSkipDisabled);
		return __xuiInventoryGamepadSetTarget(pWidget, pData, iTarget, iModifiers);
	}
	if ( iButton == pProfile->iAcceptButton ) {
		if ( (pData->pSplitPopup != NULL) && xuiPopupIsOpen(pData->pSplitPopup) ) {
			return __xuiInventoryCommitSplitPopupInternal(pWidget, pData);
		}
		if ( (pData->iCurrent >= 0) && (pData->iCurrent < pData->iSlotCount) && __xuiInventorySlotEnabled(&pData->arrSlots[pData->iCurrent]) ) {
			__xuiInventoryNotifyActivate(pWidget, pData, pData->iCurrent, XUI_POINTER_BUTTON_LEFT);
		}
		return XUI_OK;
	}
	if ( iButton == pProfile->iContextButton ) {
		return __xuiInventoryGamepadOpenContext(pWidget, pData);
	}
	if ( iButton == pProfile->iCancelButton ) {
		if ( (pData->pSplitPopup != NULL) && xuiPopupIsOpen(pData->pSplitPopup) ) {
			return __xuiInventoryCloseSplitPopupInternal(pWidget, pData);
		}
		return XUI_OK;
	}
	return XUI_OK;
}

XUI_API int xuiInventoryGridGamepadButton(xui_widget pWidget, int iButton, int bPressed, uint32_t iModifiers)
{
	xui_context pContext;
	int iRet;

	if ( __xuiInventoryGetData(pWidget) == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iRet = __xuiInventoryGamepadButtonBody(pWidget, iButton, bPressed, iModifiers);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiInventoryGridSetSelectCallbackOwned(xui_widget pWidget, xui_inventory_select_proc onSelect, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pWidget, &pData->onSelect, onSelect != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onSelect = onSelect;
	pData->pSelectUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiInventoryGridSetSelectCallback(xui_widget pWidget, xui_inventory_select_proc onSelect, void* pUser)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onSelect) )
		return xuiInventoryGridSetSelectCallbackOwned(pWidget, onSelect, pUser, NULL);
	pData->onSelect = onSelect;
	pData->pSelectUser = pUser;
	return XUI_OK;
}

XUI_API int xuiInventoryGridSetActivateCallbackOwned(xui_widget pWidget, xui_inventory_activate_proc onActivate, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pWidget, &pData->onActivate, onActivate != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onActivate = onActivate;
	pData->pActivateUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiInventoryGridSetActivateCallback(xui_widget pWidget, xui_inventory_activate_proc onActivate, void* pUser)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onActivate) )
		return xuiInventoryGridSetActivateCallbackOwned(pWidget, onActivate, pUser, NULL);
	pData->onActivate = onActivate;
	pData->pActivateUser = pUser;
	return XUI_OK;
}

XUI_API int xuiInventoryGridSetContextCallbackOwned(xui_widget pWidget, xui_inventory_context_proc onContext, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pWidget, &pData->onContext, onContext != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onContext = onContext;
	pData->pContextUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiInventoryGridSetContextCallback(xui_widget pWidget, xui_inventory_context_proc onContext, void* pUser)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onContext) )
		return xuiInventoryGridSetContextCallbackOwned(pWidget, onContext, pUser, NULL);
	pData->onContext = onContext;
	pData->pContextUser = pUser;
	return XUI_OK;
}

XUI_API int xuiInventoryGridSetDragCallbackOwned(xui_widget pWidget, xui_inventory_drag_proc onDrag, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pWidget, &pData->onDrag, onDrag != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onDrag = onDrag;
	pData->pDragUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiInventoryGridSetDragCallback(xui_widget pWidget, xui_inventory_drag_proc onDrag, void* pUser)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onDrag) )
		return xuiInventoryGridSetDragCallbackOwned(pWidget, onDrag, pUser, NULL);
	pData->onDrag = onDrag;
	pData->pDragUser = pUser;
	return XUI_OK;
}

XUI_API int xuiInventoryGridSetDropCallbackOwned(xui_widget pWidget, xui_inventory_drop_proc onDrop, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pWidget, &pData->onDrop, onDrop != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onDrop = onDrop;
	pData->pDropUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiInventoryGridSetDropCallback(xui_widget pWidget, xui_inventory_drop_proc onDrop, void* pUser)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onDrop) )
		return xuiInventoryGridSetDropCallbackOwned(pWidget, onDrop, pUser, NULL);
	pData->onDrop = onDrop;
	pData->pDropUser = pUser;
	return XUI_OK;
}

XUI_API int xuiInventoryGridSetSplitCallbackOwned(xui_widget pWidget, xui_inventory_split_proc onSplit, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pWidget, &pData->onSplit, onSplit != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onSplit = onSplit;
	pData->pSplitUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiInventoryGridSetSplitCallback(xui_widget pWidget, xui_inventory_split_proc onSplit, void* pUser)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onSplit) )
		return xuiInventoryGridSetSplitCallbackOwned(pWidget, onSplit, pUser, NULL);
	pData->onSplit = onSplit;
	pData->pSplitUser = pUser;
	return XUI_OK;
}

XUI_API int xuiInventoryGridSetTooltipVisible(xui_widget pWidget, int bVisible)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	xui_context pContext;

	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bVisible = bVisible ? 1 : 0;
	if ( pData->bTooltipVisible == bVisible ) return XUI_OK;
	pData->bTooltipVisible = bVisible;
	if ( !pData->bTooltipVisible ) {
		pData->iTooltipSlot = -1;
		pContext = xuiWidgetGetContext(pWidget);
		if ( (pContext != NULL) && (xuiWidgetTooltipGetOwner(pContext) == pWidget) ) {
			xuiInternalTooltipCancel(pContext);
		}
	}
	return XUI_OK;
}

XUI_API int xuiInventoryGridGetTooltipVisible(xui_widget pWidget)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	return (pData != NULL) ? pData->bTooltipVisible : 0;
}

static int __xuiInventorySetTooltip(xui_widget pWidget, xui_inventory_grid_data_t* pData,
	xui_inventory_tooltip_proc onTooltip, xui_inventory_tooltip_owned_proc onTooltipOwned,
	void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pWidget, &pData->onTooltipOwned,
		onTooltipOwned != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onTooltip = onTooltip;
	pData->onTooltipOwned = onTooltipOwned;
	pData->pTooltipUser = pUser;
	pData->iTooltipRevision++;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	xui_context pContext = pWidget->pContext;
	if ( xuiWidgetTooltipGetOwner(pContext) == pWidget ) xuiInternalTooltipCancel(pContext);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiInventoryGridSetTooltipCallbackOwned(xui_widget pWidget, xui_inventory_tooltip_owned_proc onTooltip,
	void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiInventorySetTooltip(pWidget, pData, NULL, onTooltip, pUser, pOwner);
}

XUI_API int xuiInventoryGridSetTooltipCallback(xui_widget pWidget, xui_inventory_tooltip_proc onTooltip, void* pUser)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	xui_context pContext;

	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->onTooltipOwned != NULL )
		return __xuiInventorySetTooltip(pWidget, pData, onTooltip, NULL, pUser, NULL);
	pData->onTooltip = onTooltip;
	pData->pTooltipUser = pUser;
	pData->iTooltipRevision++;
	pContext = xuiWidgetGetContext(pWidget);
	if ( (pContext != NULL) && (xuiWidgetTooltipGetOwner(pContext) == pWidget) ) {
		xuiInternalTooltipCancel(pContext);
	}
	return XUI_OK;
}

static int __xuiInventoryPreparePainter(xui_widget pWidget, void* pUser)
{
	(void)pUser;
	return __xuiInventoryInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiInventoryGridSetRenderCallbackOwned(xui_widget pWidget, xui_inventory_slot_render_proc onRender, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iRet = xuiInternalCallbackUpdateBeginValidated(pWidget, &pData->onRenderSlot, onRender != NULL,
		pUser, pOwner, __xuiInventoryPreparePainter, NULL, &tUpdate);
	if ( iRet != XUI_OK ) return iRet;
	pData->onRenderSlot = onRender;
	pData->pRenderSlotUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiInventoryGridSetRenderCallback(xui_widget pWidget, xui_inventory_slot_render_proc onRender, void* pUser)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onRenderSlot) )
		return xuiInventoryGridSetRenderCallbackOwned(pWidget, onRender, pUser, NULL);
	if ( (pData->onRenderSlot == onRender) && (pData->pRenderSlotUser == pUser) ) return XUI_OK;
	iRet = __xuiInventoryInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->onRenderSlot = onRender;
	pData->pRenderSlotUser = pUser;
	return XUI_OK;
}

static int __xuiInventorySetAnimationPainter(xui_widget pWidget, xui_inventory_grid_data_t* pData,
	xui_inventory_animation_render_proc onRender, xui_inventory_animation_layer_proc onRenderOwned,
	void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_callback_update_t tUpdate = {0};
	int iRet = xuiInternalCallbackUpdateBeginValidated(pWidget, &pData->onRenderAnimationOwned, onRenderOwned != NULL,
		pUser, pOwner, __xuiInventoryPreparePainter, NULL, &tUpdate);
	if ( iRet != XUI_OK ) return iRet;
	pData->onRenderAnimation = onRender;
	pData->onRenderAnimationOwned = onRenderOwned;
	pData->pRenderAnimationUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiInventoryGridSetAnimationLayerOwned(xui_widget pWidget, xui_inventory_animation_layer_proc onRender,
	void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiInventorySetAnimationPainter(pWidget, pData, NULL, onRender, pUser, pOwner);
}

XUI_API int xuiInventoryGridSetAnimationRenderCallback(xui_widget pWidget, xui_inventory_animation_render_proc onRender, void* pUser)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->onRenderAnimationOwned != NULL )
		return __xuiInventorySetAnimationPainter(pWidget, pData, onRender, NULL, pUser, NULL);
	if ( (pData->onRenderAnimation == onRender) && (pData->pRenderAnimationUser == pUser) ) return XUI_OK;
	iRet = __xuiInventoryInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) return iRet;
	pData->onRenderAnimation = onRender;
	pData->pRenderAnimationUser = pUser;
	return XUI_OK;
}

static int __xuiInventoryOpenSplitPopupBody(xui_widget pWidget, int iSlot, float fX, float fY)
{
	xui_inventory_grid_data_t* pData;
	xui_inventory_slot_t* pSlot;
	xui_rect_t tSlotRect;
	xui_rect_t tWorld;
	char sTitle[96];
	int iDefault;
	int iRet;

	pData = __xuiInventoryGetData(pWidget);
	if ( (pData == NULL) || !__xuiInventorySplitSlotAvailable(pData, iSlot) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pData->pSplitPopup == NULL ) {
		iRet = __xuiInventoryCreateSplitPopup(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
	}
	pSlot = &pData->arrSlots[iSlot];
	pData->iSplitRevision++;
	pData->iSplitSlot = iSlot;
	pData->iSplitMin = 1;
	pData->iSplitMax = pSlot->iCount - 1;
	iDefault = pSlot->iCount / 2;
	if ( iDefault < 1 ) iDefault = 1;
	pData->iSplitCount = __xuiInventoryClampInt(iDefault, pData->iSplitMin, pData->iSplitMax);
	if ( pData->pSplitTitle != NULL ) {
		snprintf(sTitle, sizeof(sTitle), "Split %s", (pSlot->sText[0] != '\0') ? pSlot->sText : "stack");
		sTitle[sizeof(sTitle) - 1u] = '\0';
		xuiInternalUtf8TrimIncomplete(sTitle);
		iRet = xuiLabelSetText(pData->pSplitTitle, sTitle);
		if ( iRet != XUI_OK ) goto fail;
	}
	if ( pData->pSplitInput != NULL ) {
		iRet = xuiNumericInputSetRange(pData->pSplitInput, (float)pData->iSplitMin, (float)pData->iSplitMax);
		if ( iRet != XUI_OK ) goto fail;
		iRet = xuiNumericInputSetValue(pData->pSplitInput, (float)pData->iSplitCount);
		if ( iRet != XUI_OK ) goto fail;
	}
	if ( !__xuiInventoryFloatFinite(fX) || !__xuiInventoryFloatFinite(fY) ) {
		tWorld = xuiWidgetGetWorldRect(pWidget);
		if ( xuiInventoryGridGetSlotRect(pWidget, iSlot, &tSlotRect) == XUI_OK ) {
			fX = tWorld.fX + tSlotRect.fX + tSlotRect.fW;
			fY = tWorld.fY + tSlotRect.fY;
		} else {
			fX = tWorld.fX;
			fY = tWorld.fY;
		}
	}
	iRet = xuiPopupSetOwner(pData->pSplitPopup, pWidget);
	if ( iRet == XUI_OK ) iRet = xuiPopupSetAnchor(pData->pSplitPopup, XUI_POPUP_ANCHOR_FIXED);
	if ( iRet == XUI_OK ) iRet = xuiPopupSetDirection(pData->pSplitPopup, XUI_POPUP_DIRECTION_RIGHT_DOWN);
	if ( iRet == XUI_OK ) iRet = xuiPopupSetGap(pData->pSplitPopup, 0.0f);
	if ( iRet == XUI_OK ) iRet = xuiPopupSetAnchorRect(pData->pSplitPopup, (xui_rect_t){fX, fY, 0.0f, 0.0f});
	if ( iRet == XUI_OK ) iRet = xuiPopupSetFocusPolicy(pData->pSplitPopup, XUI_POPUP_FOCUS_CUSTOM, pData->pSplitInput);
	if ( iRet == XUI_OK ) iRet = xuiPopupSetFocusRestore(pData->pSplitPopup, pWidget);
	if ( iRet == XUI_OK ) iRet = xuiPopupSetOpen(pData->pSplitPopup, 1);
	if ( iRet == XUI_OK && __xuiInventoryDataAlive(pWidget, pData) && pData->pSplitInput != NULL ) {
		xui_widget pInnerInput;
		pInnerInput = xuiNumericInputGetInputWidget(pData->pSplitInput);
		iRet = xuiSetFocusWidget(xuiWidgetGetContext(pWidget), (pInnerInput != NULL) ? pInnerInput : pData->pSplitInput);
	}
	if ( iRet != XUI_OK ) goto fail;
	return iRet;

fail:
	if ( __xuiInventoryDataAlive(pWidget, pData) ) (void)__xuiInventoryCloseSplitPopupInternal(pWidget, pData);
	return iRet;
}

XUI_API int xuiInventoryGridOpenSplitPopup(xui_widget pWidget, int iSlot, float fX, float fY)
{
	xui_context pContext;
	int iRet;

	if ( __xuiInventoryGetData(pWidget) == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	xuiInternalOperationEnter(pContext);
	iRet = __xuiInventoryOpenSplitPopupBody(pWidget, iSlot, fX, fY);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

XUI_API int xuiInventoryGridCommitSplitPopup(xui_widget pWidget)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiInventoryCommitSplitPopupInternal(pWidget, pData);
}

XUI_API int xuiInventoryGridCloseSplitPopup(xui_widget pWidget)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	return __xuiInventoryCloseSplitPopupInternal(pWidget, pData);
}

XUI_API int xuiInventoryGridIsSplitPopupOpen(xui_widget pWidget)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	return (pData != NULL && pData->pSplitPopup != NULL) ? xuiPopupIsOpen(pData->pSplitPopup) : 0;
}

XUI_API xui_widget xuiInventoryGridGetSplitPopupWidget(xui_widget pWidget)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	return (pData != NULL) ? pData->pSplitPopup : NULL;
}

XUI_API xui_widget xuiInventoryGridGetSplitInputWidget(xui_widget pWidget)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	return (pData != NULL) ? pData->pSplitInput : NULL;
}

XUI_API int xuiInventoryGridGetSplitSlot(xui_widget pWidget)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	return (pData != NULL) ? pData->iSplitSlot : -1;
}

XUI_API int xuiInventoryGridGetSplitCount(xui_widget pWidget)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	return (pData != NULL) ? pData->iSplitCount : 0;
}

/* The caller holds the graph mutation gate and still owns the candidate
 * reference on failure. Array growth never runs an application callback. */
static int __xuiInventoryPublishPainter(xui_inventory_grid_data_t* pData, int iSlot,
	xui_inventory_slot_painter_t* pCandidate, xui_callback_record_t** ppRetired)
{
	size_t i = __xuiInventoryPainterPosition(pData, iSlot);
	bool bExisting = i < pData->iSlotPainterCount && pData->arrSlotPainters[i].iSlot == iSlot;
	if ( pCandidate->onRender == NULL ) {
		if ( bExisting ) *ppRetired = __xuiInventoryDetachPainters(pData, iSlot, iSlot + 1);
		return XUI_OK;
	}
	if ( bExisting ) *ppRetired = pData->arrSlotPainters[i].pOwner;
	else {
		if ( pData->iSlotPainterCount == pData->iSlotPainterCapacity ) {
			size_t capacity = pData->iSlotPainterCapacity ? pData->iSlotPainterCapacity * 2 : 4;
			xui_inventory_slot_painter_t* arrNext = capacity > SIZE_MAX / sizeof(*arrNext)
				? NULL : xrtRealloc(pData->arrSlotPainters, capacity * sizeof(*arrNext));
			if ( arrNext == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
			pData->arrSlotPainters = arrNext;
			pData->iSlotPainterCapacity = capacity;
		}
		memmove(pData->arrSlotPainters + i + 1, pData->arrSlotPainters + i,
			(pData->iSlotPainterCount - i) * sizeof(*pData->arrSlotPainters));
		pData->iSlotPainterCount++;
	}
	pData->arrSlotPainters[i] = *pCandidate;
	pCandidate->pOwner = NULL;
	return XUI_OK;
}

static int __xuiInventorySetSlotAnimation(xui_widget pWidget, int iSlot, xui_animation_object_t* pAnimation,
	const xui_inventory_slot_painter_t* pPainter, const xui_callback_owner_t* pOwner,
	uint32_t iFlags, float fScale, uint32_t iTint, bool bStyleOnly)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL || iSlot < 0 || iSlot >= pData->iSlotCount ||
	     !__xuiInventoryFloatFinite(fScale) ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_inventory_slot_t* pSlot = &pData->arrSlots[iSlot];
	if ( bStyleOnly ) pAnimation = pSlot->pAnimation;
	bool bActive = bStyleOnly || pAnimation != NULL || (pPainter != NULL && pPainter->onRender != NULL);
	float fResolvedScale = (fScale > 0.0f) ? fScale : 1.0f;
	uint32_t iResolvedTint = (iTint != 0u) ? iTint : XUI_COLOR_WHITE;
	bool bUpdatePainter = !bStyleOnly &&
		(pPainter != NULL || __xuiInventoryFindPainter(pData, iSlot) != NULL);
	if ( !bUpdatePainter && pSlot->pAnimation == pAnimation && pSlot->iAnimationFlags == iFlags &&
	     pSlot->fAnimationScale == fResolvedScale && pSlot->iAnimationTint == iResolvedTint &&
	     (((pSlot->iFlags & XUI_INVENTORY_SLOT_ANIMATION) != 0u) == bActive) ) return XUI_OK;

	xui_context pContext = pWidget->pContext;
	xui_call_scope_t tScope = {0};
	int iStatus = XUI_OK;
	xui_inventory_slot_painter_t tCandidate = {0};
	xui_callback_record_t* pRetired = NULL;
	uint64_t iRevision = pData->iPaintRevision;
	if ( bUpdatePainter ) {
		iStatus = xuiCallScopeBegin(pContext, &tScope);
		if ( iStatus != XUI_OK ) return iStatus;
		if ( pPainter != NULL ) tCandidate = *pPainter;
		iStatus = xuiInternalCallbackRecordCreate(pContext, tCandidate.onRender != NULL, pOwner, &tCandidate.pOwner);
		if ( iStatus != XUI_OK ) goto finish;
		if ( !__xuiInventoryPaintCurrent(pWidget, pData, iRevision) ) {
			iStatus = XUI_ERROR_INVALID_STATE;
			goto finish;
		}
	}
	iStatus = __xuiInventoryInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iStatus != XUI_OK ) goto finish;
	if ( !__xuiInventoryPaintCurrent(pWidget, pData, iRevision + 1) ) {
		iStatus = XUI_ERROR_INVALID_STATE;
		goto finish;
	}
	xrtownershipscope tMutation = {0};
	if ( bUpdatePainter ) {
		if ( !xrtOwnershipMutationBegin(&tMutation) ) {
			iStatus = XUI_ERROR_INVALID_STATE;
			goto finish;
		}
		iStatus = __xuiInventoryPublishPainter(pData, iSlot, &tCandidate, &pRetired);
		if ( iStatus != XUI_OK ) {
			if ( !xrtOwnershipScopeEnd(&tMutation) ) abort();
			goto finish;
		}
	}
	pSlot = &pData->arrSlots[iSlot];
	pSlot->pAnimation = pAnimation;
	pSlot->iAnimationFlags = iFlags;
	pSlot->fAnimationScale = fResolvedScale;
	pSlot->iAnimationTint = iResolvedTint;
	if ( bActive ) pSlot->iFlags |= XUI_INVENTORY_SLOT_ANIMATION;
	else pSlot->iFlags &= ~XUI_INVENTORY_SLOT_ANIMATION;
	if ( bUpdatePainter && !xrtOwnershipScopeEnd(&tMutation) ) abort();
	__xuiInventoryIncrementCounter(&pData->iChangeCount);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);

finish:
	if ( !bUpdatePainter ) return iStatus;
	iStatus = __xuiInventoryReleasePainters(pContext, tCandidate.pOwner, iStatus);
	iStatus = __xuiInventoryReleasePainters(pContext, pRetired, iStatus);
	return xuiInternalCallScopeEndRestored(&tScope, iStatus, xrtTakeError());
}

XUI_API int xuiInventoryGridSetSlotAnimation(xui_widget pWidget, int iSlot, xui_animation_object_t* pAnimation, uint32_t iFlags, float fScale, uint32_t iTint)
{
	return __xuiInventorySetSlotAnimation(pWidget, iSlot, pAnimation, NULL, NULL, iFlags, fScale, iTint, false);
}

XUI_API int xuiInventoryGridSetSlotAnimationLayerOwned(xui_widget pWidget, int iSlot,
	xui_inventory_animation_layer_proc onRender, void* pUser, const xui_callback_owner_t* pOwner,
	uint32_t iFlags, float fScale, uint32_t iTint)
{
	const xui_inventory_slot_painter_t tPainter = {.iSlot=iSlot, .onRender=onRender, .pUser=pUser};
	return __xuiInventorySetSlotAnimation(pWidget, iSlot, NULL, &tPainter, pOwner, iFlags, fScale, iTint, false);
}

XUI_API int xuiInventoryGridGetSlotAnimationLayer(xui_widget pWidget, int iSlot, int* pHasRenderer,
	uint32_t* pFlags, float* pScale, uint32_t* pTint)
{
	const xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL || pHasRenderer == NULL || iSlot < 0 || iSlot >= pData->iSlotCount )
		return XUI_ERROR_INVALID_ARGUMENT;
	const xui_inventory_slot_t* pSlot = &pData->arrSlots[iSlot];
	*pHasRenderer = __xuiInventoryFindPainter(pData, iSlot) != NULL;
	if ( pFlags != NULL ) *pFlags = pSlot->iAnimationFlags;
	if ( pScale != NULL ) *pScale = pSlot->fAnimationScale;
	if ( pTint != NULL ) *pTint = pSlot->iAnimationTint;
	return XUI_OK;
}

XUI_API int xuiInventoryGridSetSlotAnimationStyle(xui_widget pWidget, int iSlot, uint32_t iFlags, float fScale, uint32_t iTint)
{
	return __xuiInventorySetSlotAnimation(pWidget, iSlot, NULL, NULL, NULL, iFlags, fScale, iTint, true);
}

XUI_API int xuiInventoryGridGetSlotAnimationStyle(xui_widget pWidget, int iSlot, int* pActive, uint32_t* pFlags, float* pScale, uint32_t* pTint)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL || iSlot < 0 || iSlot >= pData->iSlotCount ) return XUI_ERROR_INVALID_ARGUMENT;
	const xui_inventory_slot_t* pSlot = &pData->arrSlots[iSlot];
	if ( pActive != NULL ) *pActive = (pSlot->iFlags & XUI_INVENTORY_SLOT_ANIMATION) != 0u || pSlot->pAnimation != NULL;
	if ( pFlags != NULL ) *pFlags = pSlot->iAnimationFlags;
	if ( pScale != NULL ) *pScale = pSlot->fAnimationScale;
	if ( pTint != NULL ) *pTint = pSlot->iAnimationTint;
	return XUI_OK;
}

XUI_API xui_animation_object_t* xuiInventoryGridGetSlotAnimation(xui_widget pWidget, int iSlot, uint32_t* pFlags, float* pScale, uint32_t* pTint)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	if ( (pData == NULL) || (iSlot < 0) || (iSlot >= pData->iSlotCount) ) return NULL;
	if ( pFlags != NULL ) *pFlags = pData->arrSlots[iSlot].iAnimationFlags;
	if ( pScale != NULL ) *pScale = pData->arrSlots[iSlot].fAnimationScale;
	if ( pTint != NULL ) *pTint = pData->arrSlots[iSlot].iAnimationTint;
	return pData->arrSlots[iSlot].pAnimation;
}

XUI_API int xuiInventoryGridClearSlotAnimation(xui_widget pWidget, int iSlot)
{
	return xuiInventoryGridSetSlotAnimation(pWidget, iSlot, NULL, 0u, 1.0f, XUI_COLOR_WHITE);
}

XUI_API int xuiInventoryGridGetTooltipSlot(xui_widget pWidget)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	return (pData != NULL) ? pData->iTooltipSlot : -1;
}

XUI_API int xuiInventoryGridGetHoverSlot(xui_widget pWidget)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	return (pData != NULL) ? pData->iHoverSlot : -1;
}

XUI_API int xuiInventoryGridGetActiveSlot(xui_widget pWidget)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	return (pData != NULL) ? pData->iActiveSlot : -1;
}

XUI_API int xuiInventoryGridGetDragSource(xui_widget pWidget)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	return (pData != NULL) ? pData->iDragSource : -1;
}

XUI_API int xuiInventoryGridGetDropTarget(xui_widget pWidget)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	return (pData != NULL) ? pData->iDropTarget : -1;
}

XUI_API int xuiInventoryGridGetChangeCount(xui_widget pWidget)
{
	xui_inventory_grid_data_t* pData = __xuiInventoryGetData(pWidget);
	return (pData != NULL) ? pData->iChangeCount : 0;
}

XUI_API int xuiInventoryGridToXValue(xui_widget pWidget, xvalue** ppValue)
{
	xui_inventory_grid_data_t* pData;
	xvalue* pRoot;
	xvalue* pLayout;
	xvalue* pColors;
	xvalue* pState;
	xvalue* pGamepad;
	xvalue* pSlots;
	float fScrollX;
	float fScrollY;
	int i;
	int iRet;

	if ( ppValue == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*ppValue = NULL;
	pData = __xuiInventoryGetData(pWidget);
	if ( pData == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pRoot = xrtValueObject();
	pLayout = xrtValueObject();
	pColors = xrtValueObject();
	pState = xrtValueObject();
	pGamepad = xrtValueObject();
	pSlots = xrtValueArray();
	if ( (pRoot == NULL) || (pLayout == NULL) || (pColors == NULL) || (pState == NULL) || (pGamepad == NULL) || (pSlots == NULL) ) {
		if ( pRoot != NULL ) xrtValueRelease(pRoot);
		if ( pLayout != NULL ) xrtValueRelease(pLayout);
		if ( pColors != NULL ) xrtValueRelease(pColors);
		if ( pState != NULL ) xrtValueRelease(pState);
		if ( pGamepad != NULL ) xrtValueRelease(pGamepad);
		if ( pSlots != NULL ) xrtValueRelease(pSlots);
		return XUI_ERROR_OUT_OF_MEMORY;
	}

	iRet = __xuiInventoryXsonSetText(pRoot, "kind", "xui.inventorygrid");
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pRoot, "version", 1);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetText(pRoot, "format", "xui.inventorygrid.v1");

	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pLayout, "columns", pData->tLayout.iColumns);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pLayout, "selectionMode", pData->tLayout.iSelectionMode);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetFloat(pLayout, "slotSize", pData->tLayout.fSlotSize);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetFloat(pLayout, "slotGap", pData->tLayout.fSlotGap);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetFloat(pLayout, "padding", pData->tLayout.fPadding);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetFloat(pLayout, "iconPadding", pData->tLayout.fIconPadding);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetFloat(pLayout, "borderWidth", pData->tLayout.fBorderWidth);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetFloat(pLayout, "wheelStep", pData->tLayout.fWheelStep);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetFloat(pLayout, "dragThreshold", pData->tLayout.fDragThreshold);

	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetColor(pColors, "background", pData->tColors.iBackgroundColor);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetColor(pColors, "slot", pData->tColors.iSlotColor);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetColor(pColors, "empty", pData->tColors.iEmptyColor);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetColor(pColors, "hover", pData->tColors.iHoverColor);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetColor(pColors, "active", pData->tColors.iActiveColor);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetColor(pColors, "selected", pData->tColors.iSelectedColor);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetColor(pColors, "disabled", pData->tColors.iDisabledColor);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetColor(pColors, "locked", pData->tColors.iLockedColor);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetColor(pColors, "border", pData->tColors.iBorderColor);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetColor(pColors, "quality", pData->tColors.iQualityColor);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetColor(pColors, "focus", pData->tColors.iFocusColor);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetColor(pColors, "text", pData->tColors.iTextColor);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetColor(pColors, "mutedText", pData->tColors.iMutedTextColor);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetColor(pColors, "count", pData->tColors.iCountColor);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetColor(pColors, "hotkey", pData->tColors.iHotkeyColor);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetColor(pColors, "cooldown", pData->tColors.iCooldownColor);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetColor(pColors, "durability", pData->tColors.iDurabilityColor);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetColor(pColors, "drag", pData->tColors.iDragColor);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetColor(pColors, "drop", pData->tColors.iDropColor);

	fScrollX = 0.0f;
	fScrollY = 0.0f;
	(void)xuiScrollModelGetOffset(&pData->tScroll, &fScrollX, &fScrollY);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pState, "slotCount", pData->iSlotCount);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pState, "current", pData->iCurrent);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pState, "hoverSlot", pData->iHoverSlot);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pState, "activeSlot", pData->iActiveSlot);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pState, "anchorSlot", pData->iAnchorSlot);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pState, "dragSource", pData->iDragSource);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pState, "dropTarget", pData->iDropTarget);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pState, "dropMode", pData->iDropMode);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pState, "changeCount", pData->iChangeCount);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pState, "resolvedColumns", pData->iResolvedColumns);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pState, "resolvedRows", pData->iResolvedRows);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetFloat(pState, "contentWidth", pData->fContentWidth);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetFloat(pState, "contentHeight", pData->fContentHeight);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetFloat(pState, "scrollX", fScrollX);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetFloat(pState, "scrollY", fScrollY);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetBool(pState, "tooltipVisible", pData->bTooltipVisible);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pState, "tooltipSlot", pData->iTooltipSlot);

	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pGamepad, "flags", (int)pData->tGamepadProfile.iFlags);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pGamepad, "accept", pData->tGamepadProfile.iAcceptButton);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pGamepad, "cancel", pData->tGamepadProfile.iCancelButton);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pGamepad, "context", pData->tGamepadProfile.iContextButton);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pGamepad, "left", pData->tGamepadProfile.iLeftButton);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pGamepad, "right", pData->tGamepadProfile.iRightButton);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pGamepad, "up", pData->tGamepadProfile.iUpButton);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pGamepad, "down", pData->tGamepadProfile.iDownButton);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pGamepad, "pageUp", pData->tGamepadProfile.iPageUpButton);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pGamepad, "pageDown", pData->tGamepadProfile.iPageDownButton);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pGamepad, "home", pData->tGamepadProfile.iHomeButton);
	if ( iRet == XUI_OK ) iRet = __xuiInventoryXsonSetInt(pGamepad, "end", pData->tGamepadProfile.iEndButton);

	for ( i = 0; (iRet == XUI_OK) && (i < pData->iSlotCount); i++ ) {
		iRet = __xuiInventoryAppendSlotXValue(pSlots, i, &pData->arrSlots[i]);
	}
	if ( iRet == XUI_OK ) {
		iRet = __xuiInventoryXsonSetObject(pRoot, "layout", pLayout);
		pLayout = NULL;
	}
	if ( iRet == XUI_OK ) {
		iRet = __xuiInventoryXsonSetObject(pRoot, "colors", pColors);
		pColors = NULL;
	}
	if ( iRet == XUI_OK ) {
		iRet = __xuiInventoryXsonSetObject(pRoot, "state", pState);
		pState = NULL;
	}
	if ( iRet == XUI_OK ) {
		iRet = __xuiInventoryXsonSetObject(pRoot, "gamepad", pGamepad);
		pGamepad = NULL;
	}
	if ( iRet == XUI_OK ) {
		iRet = __xuiInventoryXsonSetObject(pRoot, "slots", pSlots);
		pSlots = NULL;
	}
	if ( iRet == XUI_OK ) {
		*ppValue = pRoot;
		pRoot = NULL;
	}
	if ( pRoot != NULL ) xrtValueRelease(pRoot);
	if ( pLayout != NULL ) xrtValueRelease(pLayout);
	if ( pColors != NULL ) xrtValueRelease(pColors);
	if ( pState != NULL ) xrtValueRelease(pState);
	if ( pGamepad != NULL ) xrtValueRelease(pGamepad);
	if ( pSlots != NULL ) xrtValueRelease(pSlots);
	return iRet;
}

XUI_API int xuiInventoryGridExportXSON(xui_widget pWidget, char* sBuffer, int iCapacity)
{
	xvalue* pValue;
	str sText;
	size_t iSize;
	size_t iCopy;
	int iNeed;
	int iRet;

	if ( iCapacity < 0 ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = xuiInventoryGridToXValue(pWidget, &pValue);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	iSize = 0u;
	sText = xrtXlonStringify(pValue, true, &iSize);
	xrtValueRelease(pValue);
	if ( sText == NULL ) {
		return XUI_ERROR_RESOURCE_FAILED;
	}
	if ( iSize > (size_t)2147483646u ) {
		xrtFree(sText);
		return XUI_ERROR_BUFFER_TOO_SMALL;
	}
	iNeed = (int)iSize + 1;
	if ( (sBuffer != NULL) && (iCapacity > 0) ) {
		iCopy = (iSize < (size_t)(iCapacity - 1)) ? iSize : (size_t)(iCapacity - 1);
		if ( iCopy > 0u ) {
			memcpy(sBuffer, sText, iCopy);
		}
		sBuffer[iCopy] = '\0';
	}
	xrtFree(sText);
	return iNeed;
}

XUI_API int xuiInventoryGridSaveXSONFile(xui_widget pWidget, const char* sPath)
{
	xvalue* pValue;
	int iRet;

	if ( (sPath == NULL) || (sPath[0] == '\0') ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = xuiInventoryGridToXValue(pWidget, &pValue);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	iRet = xrtXlonStringifyFile(sPath, pValue, true) ? XUI_OK : XUI_ERROR_RESOURCE_FAILED;
	xrtValueRelease(pValue);
	return iRet;
}

#endif
