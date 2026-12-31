#ifndef XUI_CHOICE_H
#define XUI_CHOICE_H
#include "xui_box.h"
#include "xui_leaf.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct choice_base {
	xui_widget widget;
	xui_font font;
	xui_choice_colors_t colors;
	float radius, row;
	bool busy;
	xui_choice_change_proc change;
	void* user;
} choice_base;

static inline int choiceInit(choice_base* b, xui_widget widget, xui_font font,
	xui_choice_colors_t colors, float row, float radius)
{
	if (!isfinite(row) || row < 0 || row > XUI_LAYOUT_UNBOUNDED ||
		!isfinite(radius) || radius < 0 || radius > XUI_LAYOUT_UNBOUNDED) return XUI_ERROR_INVALID_ARGUMENT;
	if (!colors.iBackground) colors.iBackground = 0xffffffff;
	if (!colors.iText) colors.iText = 0x203951ff;
	if (!colors.iMuted) colors.iMuted = 0x728399ff;
	if (!colors.iBorder) colors.iBorder = 0xc4d3e2ff;
	if (!colors.iAccent) colors.iAccent = 0x206dd0ff;
	if (!colors.iHover) colors.iHover = 0xf1f6fcff;
	if (!colors.iSelected) colors.iSelected = 0xe3efffff;
	*b = (choice_base){.widget = widget, .font = font, .colors = colors, .row = row ? row : 28, .radius = radius};
	return XUI_OK;
}

static inline int choiceBegin(choice_base* b)
{
	if (b->busy) return XUI_ERROR_BUSY;
	xuiInternalOperationEnter(b->widget->pContext);
	b->busy = true;
	return XUI_OK;
}

static inline int choiceFinish(choice_base* b, int result, bool changed, bool notify)
{
	xui_widget w = b->widget;
	xui_context ctx = w->pContext;
	b->busy = false;
	if (changed && result == XUI_OK && xuiInternalWidgetIsValid(w) && !xuiInternalContextDestroyPending(ctx)) {
		result = xuiLeafDirty(w);
		if (notify && result == XUI_OK) {
			xuiInternalAccessibilityQueue(w, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
			XUI_INTERNAL_CALLBACK_VOID(w, b->change, xui_choice_change_proc, b->user, w);
		}
	}
	xuiInternalOperationLeave(ctx);
	return result;
}

static inline int choiceEnd(choice_base* b, int result, bool notify)
{
	return choiceFinish(b, result, true, notify);
}

static inline int choiceCallback(choice_base* b, xui_choice_change_proc change, void* user,
	const xui_callback_owner_t* owner)
{
	if (!b) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t update = {0};
	int rc = xuiInternalCallbackUpdateBegin(b->widget, &b->change, change != NULL, user, owner, &update);
	if (rc != XUI_OK) return rc;
	b->change = change;
	b->user = user;
	xuiInternalCallbackUpdatePublish(&update);
	return xuiInternalCallbackUpdateEnd(&update, XUI_OK);
}

static inline int choiceText(choice_base* b, xui_draw_context draw, const char* text, xui_rect_t box,
	uint32_t color, int align)
{
	if (!text || !*text || box.fW <= 0 || box.fH <= 0) return XUI_OK;
	xui_font font = xuiLeafFont(b->widget, b->font);
	if (!font) return XUI_OK;
	xui_text_item_t item = xuiLeafText(font, text);
	return xuiInternalDrawText(draw, &item, box, color, align | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
}

static inline int choiceInsert(choice_base* b, xui_widget parent, xui_widget part)
{
	return xuiInternalWidgetInsertPart(b->widget, parent, part, NULL);
}

static inline void choiceDrop(choice_base* b, xui_widget part)
{
	if (!part) return;
	if (xuiWidgetGetParent(part)) (void)xuiInternalWidgetDetachPart(b->widget, part);
	(void)xuiInternalWidgetDestroyPart(b->widget, part);
}

static inline int choiceSearch(choice_base* b, xui_widget parent, xui_widget* out, xui_input_change_proc change, void* user)
{
#if XUI_ENABLE_INPUT
	xui_choice_colors_t c = b->colors;
	xui_input_desc_t desc = {.iSize = sizeof(desc), .sPlaceholder = "Search", .pFont = b->font,
		.iBackgroundColor = c.iBackground, .iHoverBackgroundColor = c.iBackground,
		.iBorderColor = c.iBorder, .iHoverBorderColor = c.iAccent, .iFocusBorderColor = c.iAccent,
		.iTextColor = c.iText, .iPlaceholderColor = c.iMuted, .fBorderWidth = 1};
	int rc = xuiInternalInputCreatePart(b->widget, out, &desc);
	if (rc == XUI_OK) rc = choiceInsert(b, parent, *out);
	if (rc == XUI_OK) rc = xuiInputSetChange(*out, change, user);
	if (rc == XUI_OK) rc = xuiInputSetRadius(*out, b->radius);
	return rc;
#else
	(void)b; (void)parent; (void)out; (void)change; (void)user;
	return XUI_ERROR_UNSUPPORTED;
#endif
}

static inline int choiceSyncInput(xui_widget input, const char* text)
{
#if XUI_ENABLE_INPUT
	if (input && strcmp(xuiInputGetText(input), text)) return xuiInputSetText(input, text);
#else
	(void)input; (void)text;
#endif
	return XUI_OK;
}

static inline unsigned char choiceFold(unsigned char c)
{
	return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

static inline bool choiceMatches(const char* text, const char* filter)
{
	if (!filter || !*filter) return true;
	for (; *text; ++text) {
		const char *a = text, *b = filter;
		while (*b && *a && choiceFold(*a) == choiceFold(*b)) { ++a; ++b; }
		if (!*b) return true;
	}
	return false;
}

static inline int choiceGroup(xui_widget w, xui_accessible_node_t* node)
{
	(void)w;
	node->iRole = XUI_ACCESSIBLE_ROLE_GROUP;
	return XUI_OK;
}

#endif
