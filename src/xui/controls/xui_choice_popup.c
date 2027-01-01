#include "xui_config.h"
#if (XUI_ENABLE_MULTI_SELECT || XUI_ENABLE_TREE_SELECT)
#include "xui_choice_popup.h"

static bool openNow(choice_popup* p) { return xuiPopupIsOpen(p->popup) != 0; }

static int resizePanel(choice_popup* p)
{
	xui_rect_t owner = xuiWidgetGetWorldRect(p->base.widget);
	xui_size_t vp = xuiGetViewportSize(p->base.widget->pContext);
	float above = owner.fY, below = vp.iH - owner.fY - owner.fH;
	float height = fminf(p->height, fmaxf(above, below) - 14);
	height = fmaxf(1, height);
	float width = fmaxf(1, fminf(owner.fW, vp.iW - 12) - 2);
	float search = p->input ? fminf(34, height * .42f) : 0;
	int rc = xuiPopupSetAnchor(p->popup, above > below && below < p->height+14 ?
		XUI_POPUP_ANCHOR_TOP_LEFT : XUI_POPUP_ANCHOR_BOTTOM_LEFT);
	if (rc == XUI_OK) rc = xuiPopupSetDirection(p->popup, above > below && below < p->height+14 ?
		XUI_POPUP_DIRECTION_RIGHT_UP : XUI_POPUP_DIRECTION_RIGHT_DOWN);
	if (rc == XUI_OK) rc = xuiPopupSetContentSize(p->popup, width, height);
	if (rc == XUI_OK && p->input)
		rc = xuiWidgetSetRect(p->input, (xui_rect_t){2,2,fmaxf(0,width-4),fmaxf(0,search-4)});
	if (rc == XUI_OK) rc = xuiWidgetSetRect(p->view, (xui_rect_t){0,search,width,height-search});
	return rc;
}

int choiceOpen(choice_popup* p, bool open)
{
	if (!p) return XUI_ERROR_INVALID_ARGUMENT;
	if (open == openNow(p)) return XUI_OK;
	xui_widget w = p->base.widget;
	if (open && (!xuiWidgetGetEffectiveEnabled(w) || !xuiWidgetGetEffectiveVisible(w)))
		return XUI_ERROR_INVALID_STATE;
	int rc = choiceBegin(&p->base);
	if (rc != XUI_OK) return rc;
	if (open) rc = resizePanel(p);
	if (rc == XUI_OK && open && p->prepare) rc = p->prepare(p);
	if (rc == XUI_OK) rc = xuiPopupSetOpen(p->popup, open);
	return choiceEnd(&p->base, rc, false);
}

int choiceRadius(choice_popup* p, float radius)
{
	if (!p || !isfinite(radius) || radius < 0 || radius > XUI_LAYOUT_UNBOUNDED) return XUI_ERROR_INVALID_ARGUMENT;
	int rc = xuiPopupSetRadius(p->popup, radius);
#if XUI_ENABLE_INPUT
	if (rc == XUI_OK && p->input) rc = xuiInputSetRadius(p->input, radius);
#endif
	if (rc == XUI_OK) {
		p->base.radius = radius;
		rc = xuiLeafDirty(p->base.widget);
	}
	return rc;
}

static void popupChanged(xui_widget popup, int open, void* user)
{
	(void)popup; (void)open;
	choice_popup* p = user;
	if (xuiInternalWidgetIsValid(p->base.widget)) {
		(void)xuiLeafDirty(p->base.widget);
		xuiInternalAccessibilityQueue(p->base.widget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	}
}

static int dispatch(xui_widget widget, const xui_event_t* e, void* user)
{
	choice_popup* p = user;
	bool input = widget == p->input;
	if (e->iPhase == XUI_EVENT_PHASE_TARGET && openNow(p)) {
		if ((!e->iModifiers && e->iKey == XUI_KEY_F4) ||
		    (e->iModifiers == XUI_MOD_ALT && e->iKey == XUI_KEY_UP) ||
		    (!(e->iModifiers & ~XUI_MOD_SHIFT) && e->iKey == XUI_KEY_ESCAPE)) {
			if (e->iFlags & XUI_INTERNAL_EVENT_KEY_REPEAT) return XUI_EVENT_DISPATCH_STOP;
			int rc = choiceOpen(p, false);
			return rc == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : rc;
		}
		if (e->iModifiers == XUI_MOD_ALT && e->iKey == XUI_KEY_DOWN) return XUI_EVENT_DISPATCH_STOP;
		/* Leave application shortcuts alone without disabling list selection or text editing. */
		if ((e->iModifiers & ~XUI_MOD_SHIFT) && (e->iKey == XUI_KEY_ENTER ||
		    (input && e->iKey == XUI_KEY_DOWN))) return XUI_OK;
		if (input && (e->iKey == XUI_KEY_DOWN || e->iKey == XUI_KEY_ENTER)) {
			if (xuiSetFocusWidget(widget->pContext, p->view) == XUI_OK && p->nextKey) {
				xui_event_t down = *e;
				down.iKey = XUI_KEY_DOWN;
				down.pTarget = p->view;
				(void)p->nextKey(p->view, &down, p->keyUser);
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		if (!input && p->key) {
			int rc = p->key(p, e);
			if (rc != XUI_OK) return rc;
		}
	}
	xui_widget_event_proc next = input ? p->nextInput : p->nextKey;
	return next ? next(widget, e, input ? p->inputUser : p->keyUser) : XUI_OK;
}

static xui_rect_t valueArea(xui_rect_t r, bool selected, xui_rect_t* clear)
{
	int width = selected && r.fW > 58 && r.fH >= 12 ? 22 : 0;
	*clear = (xui_rect_t){r.fX + r.fW - 25 - width, r.fY, width, r.fH};
	return (xui_rect_t){r.fX + 7, r.fY, r.fW - 32 - width, r.fH};
}

static int ownerEvent(xui_widget w, const xui_event_t* e, void* user)
{
	(void)user;
	choice_popup* p = xuiWidgetGetTypeData(w);
	if (!p || e->pTarget != w) return XUI_OK;
	if (e->iType == XUI_EVENT_FOCUS || e->iType == XUI_EVENT_BLUR) return xuiLeafDirty(w);
	if (e->iType == XUI_EVENT_BOUNDS_CHANGED) return openNow(p) && !p->base.busy ? resizePanel(p) : XUI_OK;
	if (p->base.busy || !xuiWidgetGetEffectiveEnabled(w)) return XUI_OK;
	if (e->iType == XUI_EVENT_KEY_DOWN) {
		bool remove = e->iKey == XUI_KEY_BACKSPACE || e->iKey == XUI_KEY_DELETE;
		bool plain = !(e->iModifiers & ~XUI_MOD_SHIFT);
		bool toggle = (!e->iModifiers && e->iKey == XUI_KEY_F4) ||
			(e->iModifiers == XUI_MOD_ALT && e->iKey == XUI_KEY_DOWN) ||
			(plain && (e->iKey == XUI_KEY_SPACE || e->iKey == XUI_KEY_ENTER || e->iKey == XUI_KEY_DOWN));
		if (!toggle && !(plain && remove)) return XUI_OK;
		if (e->iFlags & XUI_INTERNAL_EVENT_KEY_REPEAT) return XUI_EVENT_DISPATCH_STOP;
		int rc = toggle ? choiceOpen(p, !openNow(p)) : p->remove(p, e->iKey == XUI_KEY_BACKSPACE);
		return rc == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : rc;
	}
	if (e->iType != XUI_EVENT_POINTER_DOWN || e->iButton != XUI_POINTER_BUTTON_LEFT) return XUI_OK;
	if (!openNow(p) && xuiSetFocusWidget(w->pContext,w) != XUI_OK) return XUI_EVENT_DISPATCH_STOP;
	if (!xuiInternalWidgetIsValid(w) || !xuiWidgetGetEffectiveEnabled(w) || !xuiWidgetGetEffectiveVisible(w))
		return XUI_EVENT_DISPATCH_STOP;
	xui_rect_t world = xuiWidgetGetWorldRect(w), clear;
	xui_vec2_t point = {e->fX - world.fX, e->fY - world.fY};
	xui_rect_t area = valueArea(xuiWidgetGetContentRect(w), p->value(p) != NULL, &clear);
	int rc;
	if (point.fX >= clear.fX && point.fX < clear.fX + clear.fW &&
	    point.fY >= clear.fY && point.fY < clear.fY + clear.fH) {
		rc = p->remove(p,0);
	} else {
		if (p->content && point.fX >= area.fX && point.fX < area.fX + area.fW) {
			rc = p->content(p,NULL,area,&point);
			if (rc != XUI_OK) return rc;
		}
		rc = choiceOpen(p,!openNow(p));
	}
	return rc == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : rc;
}

int choicePopupInit(choice_popup* p, const char* placeholder, float height, bool searchable, xui_input_change_proc filter)
{
	if (!isfinite(height) || height < 0 || height > XUI_LAYOUT_UNBOUNDED) return XUI_ERROR_INVALID_ARGUMENT;
	p->height = height ? height : 206;
	p->placeholder = xrtStrDup(placeholder ? placeholder : "Select");
	if (!p->placeholder) return XUI_ERROR_OUT_OF_MEMORY;
	xui_choice_colors_t c = p->base.colors;
	xui_widget w = p->base.widget;
	xui_popup_desc_t d = {.iSize = sizeof(d), .pOwner = w, .iAnchor = XUI_POPUP_ANCHOR_BOTTOM_LEFT,
		.iDirection = XUI_POPUP_DIRECTION_RIGHT_DOWN, .iOutsidePolicy = XUI_POPUP_OUTSIDE_CLOSE,
		.iOwnerPolicy = XUI_POPUP_OWNER_PASSTHROUGH, .iEscapePolicy = XUI_POPUP_ESCAPE_CLOSE,
		.iFocusPolicy = XUI_POPUP_FOCUS_CUSTOM, .fContentWidth = 180, .fContentHeight = p->height,
		.fGap = 3, .fBorderWidth = 1, .fShadowSize = 4, .iPanelColor = c.iBackground,
		.iBorderColor = c.iBorder, .iShadowColor = 0x17263832};
	int rc = xuiInternalPopupCreatePart(w, &p->popup, &d);
	if (rc != XUI_OK) return rc;
	xui_widget panel = xuiPopupGetContentWidget(p->popup);
	if (searchable) rc = choiceSearch(&p->base, panel, &p->input, filter, p);
	if (rc == XUI_OK) rc = choiceInsert(&p->base, panel, p->view);
	if (rc == XUI_OK) rc = xuiPopupSetChange(p->popup, popupChanged, p);
	if (rc == XUI_OK) rc = xuiPopupSetFocusRestore(p->popup, w);
	if (rc == XUI_OK) rc = xuiPopupSetFocusPolicy(p->popup, XUI_POPUP_FOCUS_CUSTOM, p->input ? p->input : p->view);
	if (rc == XUI_OK) rc = xuiPopupSetRadius(p->popup, p->base.radius);
	if (rc == XUI_OK) rc = xuiWidgetGetEventHandler(p->view, XUI_EVENT_KEY_DOWN, &p->nextKey, &p->keyUser);
	if (rc == XUI_OK) rc = xuiWidgetSetEventHandler(p->view, XUI_EVENT_KEY_DOWN, dispatch, p);
	if (rc == XUI_OK && p->input) rc = xuiWidgetGetEventHandler(p->input, XUI_EVENT_KEY_DOWN, &p->nextInput, &p->inputUser);
	if (rc == XUI_OK && p->input) rc = xuiWidgetSetEventHandler(p->input, XUI_EVENT_KEY_DOWN, dispatch, p);
	const int events[] = {XUI_EVENT_FOCUS,XUI_EVENT_BLUR,XUI_EVENT_POINTER_DOWN,XUI_EVENT_KEY_DOWN,XUI_EVENT_BOUNDS_CHANGED};
	if (rc == XUI_OK) rc = xuiLeafInteractive(w, ownerEvent, events, sizeof(events)/sizeof(events[0]));
	return rc;
}

void choicePopupDispose(choice_popup* p, bool failed)
{
	if (failed) {
		choiceDrop(&p->base, p->input);
		choiceDrop(&p->base, p->view);
		choiceDrop(&p->base, p->popup);
	}
	xrtFree(p->placeholder);
	p->placeholder = NULL;
}

int choiceOwnerMeasure(xui_widget w, xui_vec2_t limit, xui_vec2_t* size, void* user)
{
	(void)w; (void)user;
	return xuiLeafMeasure(limit, size, 224, 34);
}

int choiceOwnerPaint(xui_widget w, xui_draw_context draw, uint32_t state, void* user)
{
	(void)state; (void)user;
	choice_popup* p = xuiWidgetGetTypeData(w);
	xui_rect_t r = xuiWidgetGetContentRect(w);
	xui_choice_colors_t c = p->base.colors;
	bool enabled = xuiWidgetGetEffectiveEnabled(w), open = openNow(p);
	uint32_t edge = enabled && (open || xuiGetFocusWidget(w->pContext) == w) ? c.iAccent : c.iBorder;
	int rc = xuiInternalDrawBox(draw,r,p->base.radius,c.iBackground,1,edge);
	if (rc != XUI_OK || r.fW < 22 || r.fH < 12) return rc;
	const char* value = p->value(p);
	float x = r.fX+r.fW-14, y = r.fY+r.fH/2, sign = open ? -1 : 1;
	rc = xuiInternalDrawLine(draw,x-4,y-2*sign,x,y+2*sign,1.5f,c.iMuted);
	if (rc == XUI_OK) rc = xuiInternalDrawLine(draw,x,y+2*sign,x+4,y-2*sign,1.5f,c.iMuted);
	xui_rect_t clear;
	r = valueArea(r, value != NULL, &clear);
	if (rc == XUI_OK && clear.fW) {
		x = clear.fX + clear.fW/2;
		rc = xuiInternalDrawLine(draw,x-3,y-3,x+3,y+3,1.4f,c.iMuted);
		if (rc == XUI_OK) rc = xuiInternalDrawLine(draw,x-3,y+3,x+3,y-3,1.4f,c.iMuted);
	}
	if (rc != XUI_OK) return rc;
	if (value && p->content) return p->content(p,draw,r,NULL);
	return choiceText(&p->base,draw,value ? value : p->placeholder,r,enabled && value ? c.iText : c.iMuted,XUI_TEXT_ALIGN_LEFT);
}

static int accessible(xui_widget w, xui_accessible_node_t* node)
{
	choice_popup* p = xuiWidgetGetTypeData(w);
	node->iRole = XUI_ACCESSIBLE_ROLE_COMBOBOX;
	node->iState |= openNow(p) ? XUI_ACCESSIBLE_STATE_EXPANDED : XUI_ACCESSIBLE_STATE_COLLAPSED;
	node->sValue = p->value(p);
	if (!node->sValue) node->sValue = p->placeholder;
	if (xuiWidgetGetEffectiveEnabled(w)) node->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_EXPAND) |
		XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_COLLAPSE) | XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE);
	return XUI_OK;
}

static int action(xui_widget w, int code, const void* unused)
{
	(void)unused;
	choice_popup* p = xuiWidgetGetTypeData(w);
	if (code == XUI_ACCESSIBLE_ACTION_ACTIVATE) return choiceOpen(p,!openNow(p));
	if (code == XUI_ACCESSIBLE_ACTION_EXPAND || code == XUI_ACCESSIBLE_ACTION_COLLAPSE)
		return choiceOpen(p,code == XUI_ACCESSIBLE_ACTION_EXPAND);
	return XUI_ERROR_UNSUPPORTED;
}

const xui_internal_accessibility_adapter_t choiceAccessible = {.getNode=accessible, .performAction=action};
#endif
