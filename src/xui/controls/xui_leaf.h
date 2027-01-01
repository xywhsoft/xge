#ifndef XUI_LEAF_H
#define XUI_LEAF_H

#include "xui_internal.h"
#include <math.h>
#include <stddef.h>
#include <string.h>

/* Common defaults for content-sized controls with one paint state. */
static inline xui_widget_type xuiLeafType(xui_context ctx, xui_widget_type_desc_t desc,
	const xui_internal_accessibility_adapter_t* adapter, const size_t* font)
{
	if (!xuiInternalContextIsValid(ctx)) return NULL;
	xui_widget_type type = xuiWidgetFindType(ctx, desc.sName);
	if (type) return type->onInit == desc.onInit ? type : NULL;
	desc.iSize = sizeof(desc);
	desc.pParent = xuiWidgetGetBaseType();
	desc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY;
	desc.tLayout = (xui_layout_t){
		.iLayoutType = XUI_LAYOUT_MANUAL, .iFlowMode = XUI_FLOW_BLOCK, .iDock = XUI_DOCK_FILL,
		.iWidthMode = XUI_SIZE_CONTENT, .iHeightMode = XUI_SIZE_CONTENT,
		.iAlignX = XUI_ALIGN_START, .iAlignY = XUI_ALIGN_START, .iOverflow = XUI_OVERFLOW_VISIBLE,
		.iTableRowSpan = 1, .iTableColumnSpan = 1, .iGridColumnCount = 1,
		.fMaxWidth = XUI_LAYOUT_UNBOUNDED, .fMaxHeight = XUI_LAYOUT_UNBOUNDED, .fShrink = 1
	};
	desc.tCachePolicy = (xui_cache_policy_t){.iSize = sizeof(xui_cache_policy_t),
		.iPolicy = XUI_CACHE_POLICY_SELF, .iFlags = XUI_CACHE_CLEAR_ON_UPDATE};
	if (xuiWidgetRegisterType(ctx, &type, &desc) != XUI_OK) return NULL;
	type->pAccessibleAdapter = adapter;
	if (font) {
		type->pFontOffsets = font;
		type->iFontSlotCount = type->iDefaultFontSlot = 1;
	}
	return type;
}

/* Built-in instances have a private initializer. Derived types still use the name chain. */
static inline void* xuiLeafNamedData(xui_widget widget, xui_widget_type_init_proc init, const char* name)
{
	xui_widget_type type = xuiWidgetGetType(widget);
	if ( !type || type->iMagic != XUI_WIDGET_TYPE_MAGIC || !__xuiContextValid(widget->pContext) ) return NULL;
	return type->onInit == init ? widget->pTypeData : xuiInternalWidgetDataAs(widget, name);
}

static inline void* xuiLeafData(xui_widget widget, xui_widget_type_init_proc init)
{
	/* GetType already rejects invalid and pending-destroy widgets. */
	xui_widget_type type = xuiWidgetGetType(widget);
	while (type && !type->onInit) type = type->pParent;
	return type && type->onInit == init ? widget->pTypeData : NULL;
}

static inline int xuiLeafDirty(xui_widget widget)
{
	return xuiWidgetInvalidate(widget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

/* Paint-only properties publish the new value after invalidation succeeds. */
static inline int xuiLeafSetInt(xui_widget w, int* slot, int value)
{
	if (!slot) return XUI_ERROR_INVALID_ARGUMENT;
	if (*slot == value) return XUI_OK;
	int rc = xuiLeafDirty(w);
	if (rc == XUI_OK) *slot = value;
	return rc;
}

static inline int xuiLeafSetFloat(xui_widget w, float* slot, float value)
{
	if (!slot || !isfinite(value)) return XUI_ERROR_INVALID_ARGUMENT;
	if (*slot == value) return XUI_OK;
	int rc = xuiLeafDirty(w);
	if (rc == XUI_OK) *slot = value;
	return rc;
}

static inline int xuiLeafSetU32(xui_widget w, uint32_t* slot, uint32_t value)
{
	if (!slot) return XUI_ERROR_INVALID_ARGUMENT;
	if (*slot == value) return XUI_OK;
	int rc = xuiLeafDirty(w);
	if (rc == XUI_OK) *slot = value;
	return rc;
}

static inline bool xuiLeafHasAncestorPainter(xui_widget pWidget)
{
	/* A subtree-cache painter can also use this control's raw value or range. */
	for ( xui_widget pParent = pWidget->pParent; pParent != NULL; pParent = pParent->pParent ) {
		if ( pParent->onCacheRender != NULL &&
		     (pParent->tCachePolicy.iPolicy == XUI_CACHE_POLICY_SUBTREE ||
		      pParent->tCachePolicy.iPolicy == XUI_CACHE_POLICY_AUTO) ) return true;
	}
	return false;
}

static inline int xuiLeafPassive(xui_widget widget)
{
	int rc = xuiWidgetSetFocusable(widget, 0);
	if (rc == XUI_OK) rc = xuiWidgetSetTabStop(widget, 0);
	if (rc == XUI_OK) rc = xuiWidgetSetHitTestVisible(widget, 0);
	return rc;
}

static inline int xuiLeafInteractive(xui_widget widget, xui_widget_event_proc handler,
	const int* events, size_t count)
{
	int rc = xuiWidgetSetFocusable(widget, 1);
	if (rc == XUI_OK) rc = xuiWidgetSetTabStop(widget, 1);
	for (size_t i = 0; rc == XUI_OK && i < count; ++i)
		rc = xuiWidgetSetEventHandler(widget, events[i], handler, NULL);
	return rc;
}

static inline int xuiLeafSetFont(xui_widget widget, xui_font* slot, xui_font font)
{
	if (!slot) return XUI_ERROR_INVALID_ARGUMENT;
	xui_font_slot_update_t update = {0};
	int rc = xuiInternalFontSlotPrepare(widget->pContext, slot, font, widget->bTypeInitialized != 0, false, &update);
	if (rc != XUI_OK) return rc;
	update.widget = widget;
	if (*slot != font) {
		rc = xuiLeafDirty(widget);
		if (rc == XUI_OK) rc = xuiInternalFontSlotPublish(&update);
	}
	return xuiInternalFontSlotEnd(&update, true, rc);
}

static inline xui_font xuiLeafFont(xui_widget widget, xui_font font)
{
	if (widget->iResolvedStyleCount) font = xuiInternalStyleFont(widget, font);
	return font ? font : xuiGetDefaultFont(widget->pContext);
}

static inline xui_text_item_t xuiLeafText(xui_font font, const char* text)
{
	return (xui_text_item_t){.iSize = sizeof(xui_text_item_t), .pFont = font,
		.sText = text, .iTextSize = -1, .iFlags = XUI_TEXT_SHAPE_DEFAULT};
}

static inline uint32_t xuiLeafColor(xui_widget widget, const char* name, uint32_t fallback)
{
	if (widget->iResolvedStyleCount) (void)xuiInternalStyleColor(widget, name, &fallback);
	return fallback;
}

static inline int xuiLeafMeasure(xui_vec2_t limit, xui_vec2_t* size, float width, float height)
{
	if (!size) return XUI_ERROR_INVALID_ARGUMENT;
	size->fX = limit.fX >= 0 ? fminf(limit.fX, width) : width;
	size->fY = limit.fY >= 0 ? fminf(limit.fY, height) : height;
	return XUI_OK;
}

static inline void xuiLeafRegisterColor(xui_context ctx, xui_widget_type type, const char* name)
{
	xui_style_property_info_t info = {.iSize = sizeof(info), .pWidgetType = type,
		.sName = name, .iValueType = XUI_STYLE_VALUE_COLOR,
		.iDirtyFlags = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER};
	if (!xuiStyleFindProperty(ctx, name)) (void)xuiStyleRegisterProperty(ctx, &info, NULL);
}

#endif
