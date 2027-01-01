#include "xui_config.h"
#if XUI_ENABLE_HOTKEY_INPUT
#include "xui_leaf.h"
#include "xui_box.h"
#include <stdio.h>

typedef struct hotkey_input_data_t {
	xui_hotkey_value_t value, candidate;
	int mode, readOnly, clear, requireModifier, heldKey;
	bool recording, validating;
	uint32_t revision;
	float radius;
	xui_font font;
	uint32_t background, text, border, focus, error;
	/* Four modifiers, four separators and at most nine bytes for the key name. */
	char display[48], reason[192];
	uint8_t count, ends[5];
	xui_font measuredFont;
	uint32_t dpi;
	xui_vec2_t sizes[6]; /* Five keycaps and the full text. */
	xui_hotkey_input_validator_proc validate;
	xui_hotkey_input_change_proc changed;
	void *validateUser, *changedUser;
} hotkey_input_data_t;

static bool valid(xui_hotkey_value_t value)
{
	int key = value.iKey;
	if (value.iModifiers & ~(XUI_MOD_CTRL | XUI_MOD_ALT | XUI_MOD_SHIFT | XUI_MOD_SUPER)) return false;
	return (!key && !value.iModifiers) || (key >= 32 && key <= 126) ||
		(key >= XUI_KEY_BACKSPACE && key <= XUI_KEY_CONTEXT_MENU) ||
		(key >= XUI_KEY_F1 && key <= XUI_KEY_F25);
}

static const char* keyName(int key, char buf[8])
{
	static const char* const names[] = {"Backspace", "Tab", "Enter", "Esc", "Insert", "Delete",
		"Page Up", "Page Down", "End", "Home", "Left", "Up", "Right", "Down", "Menu"};
	if (key == XUI_KEY_SPACE) return "Space";
	if (key >= XUI_KEY_BACKSPACE && key <= XUI_KEY_CONTEXT_MENU) return names[key - XUI_KEY_BACKSPACE];
	if (key >= XUI_KEY_F1 && key <= XUI_KEY_F25) snprintf(buf, 8, "F%d", key - XUI_KEY_F1 + 1);
	else { buf[0] = (char)key; buf[1] = 0; }
	return buf;
}

static void format(hotkey_input_data_t* d)
{
	xui_hotkey_value_t v = d->recording ? d->candidate : d->value;
	char buf[8];
	const char* tokens[5];
	int count = 0;
	if (v.iModifiers & XUI_MOD_CTRL) tokens[count++] = "Ctrl";
	if (v.iModifiers & XUI_MOD_ALT) tokens[count++] = "Alt";
	if (v.iModifiers & XUI_MOD_SHIFT) tokens[count++] = "Shift";
	if (v.iModifiers & XUI_MOD_SUPER) tokens[count++] = "Super";
	if (v.iKey) tokens[count++] = keyName(v.iKey, buf);
	d->measuredFont = NULL;
	d->count = count;
	if (!count) {
		strcpy(d->display, d->recording ? "Press shortcut..." : "Unassigned");
		return;
	}
	char* p = d->display;
	for (int i = 0; i < count; ++i) {
		if (i) { memcpy(p, " + ", 3); p += 3; }
		size_t n = strlen(tokens[i]);
		memcpy(p, tokens[i], n);
		p += n;
		d->ends[i] = (uint8_t)(p - d->display);
	}
	*p = 0;
}

static int event(xui_widget, const xui_event_t*, void*);

static int init(xui_widget w, void* storage, const void* create, void* user)
{
	(void)user;
	const xui_hotkey_input_desc_t empty = {0};
	const xui_hotkey_input_desc_t* desc = create ? create : &empty;
	if ((desc->iSize && desc->iSize < sizeof(*desc)) || !valid(desc->tValue) ||
		!xuiInternalRadiusValid(desc->fRadius) || (unsigned)desc->iDisplayMode > 1)
		return XUI_ERROR_INVALID_ARGUMENT;
	hotkey_input_data_t* d = storage;
	d->value = desc->tValue;
	d->mode = desc->iDisplayMode;
	d->readOnly = !!desc->bReadOnly;
	d->requireModifier = !!desc->bRequireModifier;
	d->clear = !desc->bDisallowClear;
	d->font = desc->pFont;
	d->radius = desc->fRadius;
	xui_theme_t theme = {.iSize = sizeof(theme)};
	xuiGetTheme(w->pContext, &theme);
	d->background = desc->iBackgroundColor ? desc->iBackgroundColor : theme.iPanelColor;
	d->text = desc->iTextColor ? desc->iTextColor : theme.iTextColor;
	d->border = desc->iBorderColor ? desc->iBorderColor : theme.iBorderColor;
	d->focus = desc->iFocusColor ? desc->iFocusColor : theme.iAccentColor;
	d->error = desc->iErrorColor ? desc->iErrorColor : XUI_COLOR_RGBA(219, 68, 55, 255);
	format(d);
	static const int events[] = {XUI_EVENT_POINTER_DOWN, XUI_EVENT_KEY_DOWN, XUI_EVENT_KEY_UP,
		XUI_EVENT_TEXT, XUI_EVENT_FOCUS, XUI_EVENT_BLUR, XUI_EVENT_ENABLED_CHANGED, XUI_EVENT_VISIBLE_CHANGED};
	int rc = xuiLeafInteractive(w, event, events, sizeof(events) / sizeof(events[0]));
	return rc == XUI_OK ? xuiWidgetSetImeMode(w, XUI_IME_DISABLED) : rc;
}

static hotkey_input_data_t* getData(xui_widget w)
{
	return xuiLeafData(w, init);
}

static int refresh(xui_widget w, hotkey_input_data_t* d)
{
	++d->revision;
	format(d);
	return xuiLeafDirty(w);
}

static int stop(xui_widget w, hotkey_input_data_t* d)
{
	d->recording = false;
	d->reason[0] = 0;
	d->candidate = (xui_hotkey_value_t){0};
	return refresh(w, d);
}

static bool active(xui_widget w, hotkey_input_data_t* d)
{
	return getData(w) == d && !xuiInternalContextDestroyPending(w->pContext) &&
		!d->readOnly && xuiWidgetGetEffectiveEnabled(w) && xuiWidgetGetEffectiveVisible(w);
}

XUI_API int xuiHotKeyInputBeginCapture(xui_widget w)
{
	hotkey_input_data_t* d = getData(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	if (!active(w, d) || d->validating) return XUI_ERROR_INVALID_STATE;
	xui_context ctx = w->pContext;
	xuiInternalOperationEnter(ctx);
	int rc = xuiSetFocusWidget(ctx, w);
	if (rc == XUI_OK) {
		if (!active(w, d) || xuiGetFocusWidget(ctx) != w) rc = XUI_ERROR_INVALID_STATE;
		else {
			d->recording = true;
			d->reason[0] = 0;
			d->candidate = (xui_hotkey_value_t){0, xuiInputGetModifiers(ctx)};
			rc = refresh(w, d);
		}
	}
	xuiInternalOperationLeave(ctx);
	return rc;
}

XUI_API int xuiHotKeyInputCancelCapture(xui_widget w)
{
	hotkey_input_data_t* d = getData(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	return d->recording ? stop(w, d) : XUI_OK;
}

XUI_API int xuiHotKeyInputIsCapturing(xui_widget w)
{
	hotkey_input_data_t* d = getData(w);
	return d && d->recording && active(w, d) && xuiGetFocusWidget(w->pContext) == w;
}

/* Only user input takes this route. A validator may replace the value or close
 * the containing window. Do not apply an obsolete proposal after reentry. */
static int propose(xui_widget w, hotkey_input_data_t* d, xui_hotkey_value_t next)
{
	if (d->validating) return XUI_OK;
	char reason[sizeof(d->reason)] = {0};
	int accept = 1;
	if (!next.iKey && !d->clear) {
		accept = 0;
		strcpy(reason, "Required");
	} else if (d->requireModifier && next.iKey >= 32 && next.iKey <= 126 && !next.iModifiers) {
		accept = 0;
		strcpy(reason, "Modifier required");
	} else if (d->validate) {
		unsigned revision = d->revision;
		xui_hotkey_input_validator_proc callback = d->validate;
		void* user = d->validateUser;
		xui_callback_snapshot_t snapshot = {0};
		d->validating = true;
		int rc = xuiInternalCallbackSnapshotBeginReturned(w, &d->validate, &user, &snapshot);
		if (rc == XUI_OK) {
			accept = callback(w, d->value, next, reason, sizeof(reason), user);
			rc = xuiInternalCallbackSnapshotEnd(&snapshot, XUI_OK);
		}
		if (getData(w) != d) return rc;
		d->validating = false;
		if (rc != XUI_OK || !active(w, d) || d->revision != revision) return rc;
	}
	if (!accept) {
		d->candidate = next;
		d->recording = true;
		reason[sizeof(reason) - 1] = 0;
		strcpy(d->reason, reason[0] ? reason : "Unavailable");
		return refresh(w, d);
	}
	bool changed = d->value.iKey != next.iKey || d->value.iModifiers != next.iModifiers;
	d->value = next;
	int rc = stop(w, d);
	if (!changed || rc != XUI_OK) return rc;
	xuiInternalAccessibilityQueue(w, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
	if (!d->changed) return XUI_OK;
	xui_hotkey_input_change_proc callback = d->changed;
	void* user = d->changedUser;
	xui_callback_snapshot_t snapshot = {0};
	rc = xuiInternalCallbackSnapshotBeginReturned(w, &d->changed, &user, &snapshot);
	if (rc != XUI_OK) return rc;
	callback(w, next, user);
	return xuiInternalCallbackSnapshotEnd(&snapshot, XUI_OK);
}

static float clearWidth(hotkey_input_data_t* d, xui_rect_t rect)
{
	return d->clear && !d->readOnly && d->value.iKey && rect.fW >= 56 && rect.fH >= 10 ? fminf(28, rect.fH) : 0;
}

static int event(xui_widget w, const xui_event_t* e, void* user)
{
	(void)user;
	hotkey_input_data_t* d = getData(w);
	if (!d || e->pTarget != w) return XUI_OK;
	int rc = XUI_OK;
	switch (e->iType) {
	case XUI_EVENT_FOCUS:
		return xuiLeafDirty(w);
	case XUI_EVENT_ENABLED_CHANGED:
	case XUI_EVENT_VISIBLE_CHANGED:
	case XUI_EVENT_BLUR:
		d->heldKey = 0;
		return stop(w, d);
	case XUI_EVENT_POINTER_DOWN: {
		if (e->iButton != XUI_POINTER_BUTTON_LEFT || !active(w, d)) return XUI_OK;
		rc = xuiHotKeyInputBeginCapture(w);
		if (rc != XUI_OK) return rc;
		xui_rect_t r = xuiWidgetGetContentRect(w), world = xuiWidgetGetWorldRect(w);
		float x = e->fX - world.fX, y = e->fY - world.fY;
		if (x >= r.fX + r.fW - clearWidth(d, r) && x < r.fX + r.fW && y >= r.fY && y < r.fY + r.fH)
			rc = propose(w, d, (xui_hotkey_value_t){0});
		break;
	}
	case XUI_EVENT_KEY_UP:
		if (d->heldKey == e->iKey) d->heldKey = 0;
		else if (!d->recording) return XUI_OK;
		break;
	case XUI_EVENT_TEXT:
		if (!d->recording && !d->heldKey) return XUI_OK;
		break;
	case XUI_EVENT_KEY_DOWN:
		if (!active(w, d)) return XUI_OK;
		if (d->heldKey && e->iKey == d->heldKey) break;
		if (!d->recording) {
			if (e->iKey != XUI_KEY_ENTER || e->iModifiers) return XUI_OK;
			if (!(e->iFlags & XUI_INTERNAL_EVENT_KEY_REPEAT)) {
				d->heldKey = e->iKey;
				rc = xuiHotKeyInputBeginCapture(w);
			}
			break;
		}
		if (e->iKey == XUI_KEY_TAB && !(e->iModifiers & ~XUI_MOD_SHIFT))
			return stop(w, d);
		if (!e->iKey || (e->iFlags & XUI_INTERNAL_EVENT_KEY_REPEAT)) break;
		d->heldKey = e->iKey;
		if (e->iKey == XUI_KEY_ESCAPE && !e->iModifiers) rc = stop(w, d);
		else if (e->iKey == XUI_KEY_BACKSPACE && !e->iModifiers)
			rc = propose(w, d, (xui_hotkey_value_t){0});
		else {
			xui_hotkey_value_t value = {e->iKey, e->iModifiers};
			if (valid(value)) rc = propose(w, d, value);
		}
		break;
	default:
		return XUI_OK;
	}
	return rc == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : rc;
}

static int update(xui_widget w, float delta, void* user)
{
	(void)delta;
	hotkey_input_data_t* d = user;
	if (!d->recording) return XUI_OK;
	if (!active(w, d) || xuiGetFocusWidget(w->pContext) != w) return stop(w, d);
	uint32_t mods = xuiInputGetModifiers(w->pContext);
	if (d->reason[0] || d->candidate.iModifiers == mods) return XUI_OK;
	d->candidate.iModifiers = mods;
	return refresh(w, d);
}

static int measure(xui_widget w, xui_vec2_t limit, xui_vec2_t* out, void* user)
{
	(void)w; (void)user;
	return xuiLeafMeasure(limit, out, 184, 30);
}

static xui_text_item_t capText(hotkey_input_data_t* d, int i)
{
	int start = i ? d->ends[i-1] + 3 : 0;
	xui_text_item_t text = xuiLeafText(d->measuredFont, d->display + start);
	text.iTextSize = d->ends[i] - start;
	return text;
}

static int drawCaps(xui_draw_context draw, hotkey_input_data_t* d, xui_rect_t area,
	uint32_t ink, uint32_t border)
{
	int count = d->count;
	float right = area.fX + area.fW;
	/* Lay out from the main key backwards so narrow fields retain the main key. */
	float widths[5], total = 0;
	int height = 0;
	int first = count;
	for (int i = count - 1; i >= 0; --i) {
		xui_vec2_t* size = &d->sizes[i];
		if (!size->fX) {
			xui_text_item_t item = capText(d, i);
			int rc = xuiInternalXgeTextMeasure(&item, size);
			if (rc != XUI_OK) return rc;
		}
		widths[i] = fmaxf(20, ceilf(size->fX) + 12);
		height = (int)fmaxf(height, ceilf(size->fY) + 8);
		if (total + widths[i] > area.fW && first < count) break;
		total += widths[i] + 15;
		first = i;
	}
	if (height && height < area.fH) {
		area.fY += (area.fH - height) / 2;
		area.fH = height;
	}
	for (int i = first; i < count; ++i) {
		area.fW = fminf(widths[i], right - area.fX);
		int rc = xuiInternalDrawBox(draw, area, 0, (border & ~255u) | 28u, 1, border);
		if (rc != XUI_OK) return rc;
		xui_text_item_t item = capText(d, i);
		rc = xuiInternalDrawText(draw, &item, area, ink, XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
		if (rc != XUI_OK) return rc;
		if (i + 1 < count) {
			int x = area.fX + area.fW + 7, y = area.fY + area.fH/2;
			rc = xuiInternalDrawRectFill(draw, (xui_rect_t){x-3, y, 7, 1}, ink);
			if (rc == XUI_OK) rc = xuiInternalDrawRectFill(draw, (xui_rect_t){x, y-3, 1, 7}, ink);
			if (rc != XUI_OK) return rc;
		}
		area.fX += area.fW + 15;
	}
	return XUI_OK;
}

static int paint(xui_widget w, xui_draw_context draw, uint32_t state, void* user)
{
	(void)state; (void)user;
	hotkey_input_data_t* d = getData(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	xui_rect_t area = xuiWidgetGetContentRect(w);
	uint32_t ink = xuiLeafColor(w, "text.color", d->text);
	bool enabled = xuiWidgetGetEffectiveEnabled(w);
	if (!enabled) ink = (ink & ~255u) | ((ink & 255u) / 2);
	uint32_t border = d->reason[0] ? d->error : xuiGetFocusWidget(w->pContext) == w ? d->focus : d->border;
	int rc = xuiInternalDrawBox(draw, area, xuiInternalStyleRadius(w, "hotkey.input.radius", d->radius),
		xuiLeafColor(w, "background.color", d->background), 1, border);
	if (rc != XUI_OK || area.fW < 18 || area.fH < 10) return rc;
	float clear = clearWidth(d, area);
	if (clear > 0) {
		float x = area.fX + area.fW - clear * 0.5f, y = area.fY + area.fH * 0.5f;
		uint32_t clearInk = (ink & ~255u) | ((ink & 255u) * 2 / 3);
		rc = xuiInternalDrawLine(draw, x-3.5f, y-3.5f, x+3.5f, y+3.5f, 1, clearInk);
		if (rc == XUI_OK) rc = xuiInternalDrawLine(draw, x-3.5f, y+3.5f, x+3.5f, y-3.5f, 1, clearInk);
		if (rc != XUI_OK) return rc;
	}
	area.fX += 7;
	area.fW -= clear + 12;
	area.fY += 4;
	area.fH -= 8;
	xui_font font = xuiLeafFont(w, d->font);
	if (!font || area.fW <= 0 || area.fH <= 0) return XUI_OK;
	if (d->measuredFont != font || d->dpi != w->pContext->iDpiGeneration) {
		d->measuredFont = font;
		d->dpi = w->pContext->iDpiGeneration;
		memset(d->sizes, 0, sizeof(d->sizes));
	}
	if (d->reason[0]) {
		xui_rect_t reason = area;
		reason.fW = floorf(area.fW * 0.48f);
		reason.fX += area.fW - reason.fW;
		area.fW -= reason.fW + 4;
		xui_text_item_t item = xuiLeafText(font, d->reason);
		rc = xuiInternalDrawText(draw, &item, reason, d->error,
			XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
		if (rc != XUI_OK || area.fW <= 0) return rc;
	}
	if (d->mode == XUI_HOTKEY_INPUT_KEYCAPS && d->count)
		return drawCaps(draw, d, area, ink, d->border);
	xui_text_item_t item = xuiLeafText(font, d->display);
	xui_vec2_t* size = &d->sizes[5];
	if (!size->fX && (rc = xuiInternalXgeTextMeasure(&item, size)) != XUI_OK) return rc;
	return xuiInternalDrawText(draw, &item, area, ink, XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP |
		(size->fX > area.fW ? XUI_TEXT_ALIGN_RIGHT : XUI_TEXT_ALIGN_LEFT));
}

static int accessible(xui_widget w, xui_accessible_node_t* node)
{
	hotkey_input_data_t* d = getData(w);
	if (!d || !node) return XUI_ERROR_INVALID_ARGUMENT;
	node->iRole = XUI_ACCESSIBLE_ROLE_TEXTBOX;
	node->iState |= d->readOnly ? XUI_ACCESSIBLE_STATE_READONLY : XUI_ACCESSIBLE_STATE_EDITABLE;
	node->sValue = d->display;
	if (d->reason[0]) node->sDescription = d->reason;
	return XUI_OK;
}

XUI_API xui_widget_type xuiHotKeyInputGetType(xui_context ctx)
{
	static const xui_internal_accessibility_adapter_t adapter = {.getNode = accessible};
	static const size_t font = offsetof(hotkey_input_data_t, font);
	xui_widget_type_desc_t desc = {
		.sName = "hotkey_input", .iTypeDataSize = sizeof(hotkey_input_data_t),
		.onInit = init, .onContentMeasure = measure, .onCacheRender = paint, .onUpdate = update
	};
	xui_widget_type type = xuiLeafType(ctx, desc, &adapter, &font);
	if (type) xuiInternalRegisterRadius(ctx, type, "hotkey.input.radius");
	return type;
}

XUI_API int xuiHotKeyInputCreate(xui_context ctx, xui_widget* out, const xui_hotkey_input_desc_t* desc)
{
	if (!out) return XUI_ERROR_INVALID_ARGUMENT;
	*out = NULL;
	xui_widget_type type = xuiHotKeyInputGetType(ctx);
	return type ? xuiWidgetCreateTyped(ctx, type, out, desc) : XUI_ERROR_NOT_INITIALIZED;
}

XUI_API int xuiHotKeyInputSetValue(xui_widget w, xui_hotkey_value_t value)
{
	hotkey_input_data_t* d = getData(w);
	if (!d || !valid(value)) return XUI_ERROR_INVALID_ARGUMENT;
	bool changed = value.iKey != d->value.iKey || value.iModifiers != d->value.iModifiers;
	if (!changed && !d->recording) return XUI_OK;
	d->value = value;
	if (changed) xuiInternalAccessibilityQueue(w, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
	return stop(w, d);
}

XUI_API xui_hotkey_value_t xuiHotKeyInputGetValue(xui_widget w)
{
	hotkey_input_data_t* d = getData(w);
	return d ? d->value : (xui_hotkey_value_t){0};
}

XUI_API int xuiHotKeyInputClear(xui_widget w)
{
	return xuiHotKeyInputSetValue(w, (xui_hotkey_value_t){0});
}

XUI_API const char* xuiHotKeyInputGetDisplayText(xui_widget w)
{
	hotkey_input_data_t* d = getData(w);
	return d ? d->display : NULL;
}

XUI_API const char* xuiHotKeyInputGetError(xui_widget w)
{
	hotkey_input_data_t* d = getData(w);
	return d && d->reason[0] ? d->reason : NULL;
}

XUI_API int xuiHotKeyInputSetFont(xui_widget w, xui_font font)
{
	hotkey_input_data_t* d = getData(w);
	return xuiLeafSetFont(w, d ? &d->font : NULL, font);
}

XUI_API xui_font xuiHotKeyInputGetFont(xui_widget w)
{
	hotkey_input_data_t* d = getData(w);
	return d ? d->font : NULL;
}

XUI_API int xuiHotKeyInputSetDisplayMode(xui_widget widget, int value)
{
	hotkey_input_data_t* d = getData(widget);
	return xuiLeafSetInt(widget, d && (unsigned)value <= 1 ? &d->mode : NULL, value);
}

XUI_API int xuiHotKeyInputGetDisplayMode(xui_widget widget)
{
	hotkey_input_data_t* d = getData(widget);
	return d ? d->mode : 0;
}

XUI_API int xuiHotKeyInputSetRadius(xui_widget widget, float value)
{
	hotkey_input_data_t* d = getData(widget);
	return xuiInternalSetRadius(widget, d ? &d->radius : NULL, value);
}

XUI_API float xuiHotKeyInputGetRadius(xui_widget widget)
{
	hotkey_input_data_t* d = getData(widget);
	return d ? d->radius : 0;
}

XUI_API int xuiHotKeyInputSetAllowClear(xui_widget widget, int value)
{
	hotkey_input_data_t* d = getData(widget);
	return xuiLeafSetInt(widget, d ? &d->clear : NULL, !!value);
}

XUI_API int xuiHotKeyInputGetAllowClear(xui_widget widget)
{
	hotkey_input_data_t* d = getData(widget);
	return d ? d->clear : 0;
}

XUI_API int xuiHotKeyInputSetRequireModifier(xui_widget widget, int value)
{
	hotkey_input_data_t* d = getData(widget);
	return xuiLeafSetInt(widget, d ? &d->requireModifier : NULL, !!value);
}

XUI_API int xuiHotKeyInputGetRequireModifier(xui_widget widget)
{
	hotkey_input_data_t* d = getData(widget);
	return d ? d->requireModifier : 0;
}

XUI_API int xuiHotKeyInputSetReadOnly(xui_widget widget, int value)
{
	hotkey_input_data_t* d = getData(widget);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	if (d->readOnly == !!value) return XUI_OK;
	int rc = xuiLeafDirty(widget);
	if (rc == XUI_OK) d->readOnly = !!value;
	if (rc == XUI_OK && value && d->recording) return stop(widget, d);
	return rc;
}

XUI_API int xuiHotKeyInputGetReadOnly(xui_widget widget)
{
	hotkey_input_data_t* d = getData(widget);
	return d ? d->readOnly : 0;
}

XUI_API int xuiHotKeyInputSetValidatorOwned(xui_widget w, xui_hotkey_input_validator_proc callback,
	void* user, const xui_callback_owner_t* owner)
{
	hotkey_input_data_t* d = getData(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t update = {0};
	int rc = xuiInternalCallbackUpdateBegin(w, &d->validate, callback != NULL, user, owner, &update);
	if (rc != XUI_OK) return rc;
	d->validate = callback;
	d->validateUser = user;
	xuiInternalCallbackUpdatePublish(&update);
	return xuiInternalCallbackUpdateEnd(&update, XUI_OK);
}

XUI_API int xuiHotKeyInputSetValidator(xui_widget w, xui_hotkey_input_validator_proc callback, void* user)
{
	return xuiHotKeyInputSetValidatorOwned(w, callback, user, NULL);
}

XUI_API int xuiHotKeyInputSetOnChangedOwned(xui_widget w, xui_hotkey_input_change_proc callback,
	void* user, const xui_callback_owner_t* owner)
{
	hotkey_input_data_t* d = getData(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t update = {0};
	int rc = xuiInternalCallbackUpdateBegin(w, &d->changed, callback != NULL, user, owner, &update);
	if (rc != XUI_OK) return rc;
	d->changed = callback;
	d->changedUser = user;
	xuiInternalCallbackUpdatePublish(&update);
	return xuiInternalCallbackUpdateEnd(&update, XUI_OK);
}

XUI_API int xuiHotKeyInputSetOnChanged(xui_widget w, xui_hotkey_input_change_proc callback, void* user)
{
	return xuiHotKeyInputSetOnChangedOwned(w, callback, user, NULL);
}

#endif
