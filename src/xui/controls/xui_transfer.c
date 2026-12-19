#include "xui_config.h"
#if XUI_ENABLE_TRANSFER
#include "xui_choice_list.h"

typedef struct transfer_data {
	choice_base base;
	choice_model model;
	choice_list lists[2];
	xui_widget buttons[4];
	char* titles[2];
} transfer_data;

static int init(xui_widget, void*, const void*, void*);
static transfer_data* get(xui_widget w) { return xuiLeafData(w, init); }

static int syncButtons(transfer_data* d)
{
	for (int s = 0; s < 2; ++s) {
		choice_list* l = d->lists + s;
		bool any = false, marked = false;
		for (int i = 0; i < l->count && !marked; ++i) {
			choice_entry* e = d->model.items + l->map[i];
			if (e->disabled) continue;
			any = true;
			marked |= e->marked;
		}
		int rc = xuiWidgetSetEnabled(d->buttons[s], marked);
		if (rc == XUI_OK) rc = xuiWidgetSetEnabled(d->buttons[s+2], any);
		if (rc != XUI_OK) return rc;
	}
	return XUI_OK;
}

static int rebuild(transfer_data* d)
{
	int rc = choiceListRebuild(&d->lists[0]);
	if (rc == XUI_OK) rc = choiceListRebuild(&d->lists[1]);
	return rc == XUI_OK ? syncButtons(d) : rc;
}

static void markList(choice_list* l, int index)
{
	(void)index;
	for (int r = 0; r < l->count; ++r) {
		choice_entry* e = l->model->items + l->map[r];
		e->marked = !e->disabled && xuiListViewIsItemSelected(l->view, r);
	}
	(void)syncButtons((transfer_data*)l->base);
}

/* Capture the rows before rebuilding either projection. Filtered-out marks
 * remain intact and a disabled entry cannot cross the boundary. */
static int moveItems(transfer_data* d, bool target, bool all, choice_entry* single, bool notify)
{
	int rc = choiceBegin(&d->base);
	if (rc != XUI_OK) return rc;
	choice_list* l = &d->lists[!target];
	int count = single ? 1 : l->count;
	choice_entry** moved = count ? xrtMalloc((size_t)count * sizeof(*moved)) : NULL;
	if (count && !moved) return choiceEnd(&d->base, XUI_ERROR_OUT_OF_MEMORY, false);
	int n = 0;
	for (int i = 0; i < count; ++i) {
		choice_entry* e = single ? single : d->model.items + l->map[i];
		if (e->disabled || e->selected == target || (!single && !all && !e->marked)) continue;
		moved[n++] = e;
		e->selected = target;
	}
	if (n) {
		d->model.selected += target ? n : -n;
		rc = rebuild(d);
		if (rc != XUI_OK) {
			for (int i = 0; i < n; ++i) moved[i]->selected = !target;
			d->model.selected += target ? -n : n;
			(void)rebuild(d);
		} else {
			for (int i = 0; i < n; ++i) moved[i]->marked = false;
			rc = choiceListChecks(&d->lists[target]);
			if (rc == XUI_OK) rc = syncButtons(d);
		}
	}
	xrtFree(moved);
	return choiceEnd(&d->base, rc, notify && n);
}

static void press(xui_widget button, void* user)
{
	transfer_data* d = user;
	for (int i = 0; i < 4; ++i) if (d->buttons[i] == button) {
		(void)moveItems(d, !(i & 1), i >= 2, NULL, true);
		return;
	}
}

static void activate(xui_widget view, int index, int button, void* user)
{
	(void)view;
	choice_list* l = user;
	if (button == XUI_POINTER_BUTTON_LEFT && index >= 0 && index < l->count)
		(void)moveItems((transfer_data*)l->base, !l->side, false, l->model->items + l->map[index], true);
}

static void filter(xui_widget input, const char* text, void* user)
{
	(void)input;
	choice_list* l = user;
	if (!l->base->busy) (void)xuiTransferSetFilter(l->base->widget, l->side, text);
}

static int layout(xui_widget w, xui_rect_t r, void* user)
{
	(void)user;
	transfer_data* d = get(w);
	float gap = fminf(64, r.fW * .25f), pane = floorf((r.fW - gap) / 2);
	float h = fminf(34, r.fH * .2f), top = fminf(30, r.fH * .2f);
	for (int s = 0; s < 2; ++s) {
		choice_list* l = &d->lists[s];
		float x = r.fX + s * (pane + gap), y = r.fY + top;
		if (l->input) {
			int rc = xuiLayoutArrangeChild(w, l->input, (xui_rect_t){x, y, pane, fmaxf(0, h-4)});
			if (rc != XUI_OK) return rc;
			y += h;
		}
		int rc = xuiLayoutArrangeChild(w, l->view, (xui_rect_t){x, y, pane, fmaxf(0, r.fY+r.fH-y)});
		if (rc != XUI_OK) return rc;
	}
	float step = fminf(36, r.fH / 4), width = fminf(40, gap * .75f);
	for (int i = 0; i < 4; ++i) {
		xui_rect_t rect = {r.fX+pane+(gap-width)/2, r.fY+(r.fH-step*4)/2+step*i+2, width, fmaxf(0,step-4)};
		int rc = xuiLayoutArrangeChild(w, d->buttons[i], rect);
		if (rc != XUI_OK) return rc;
	}
	return XUI_OK;
}

static int paint(xui_widget w, xui_draw_context draw, uint32_t state, void* user)
{
	(void)state; (void)user;
	transfer_data* d = get(w);
	xui_rect_t r = xuiWidgetGetContentRect(w);
	float gap = fminf(64, r.fW * .25f), pane = floorf((r.fW-gap)/2);
	for (int s = 0; s < 2; ++s) {
		char count[40];
		int total = s ? d->model.selected : d->model.count - d->model.selected;
		if (d->lists[s].count == total) snprintf(count, sizeof(count), "%d", total);
		else snprintf(count, sizeof(count), "%d / %d", d->lists[s].count, total);
		xui_rect_t row = {r.fX+s*(pane+gap), r.fY, pane, fminf(30, r.fH*.2f)};
		int rc = choiceText(&d->base, draw, count, row, d->base.colors.iMuted, XUI_TEXT_ALIGN_RIGHT);
		row.fW -= 8 * strlen(count) + 10;
		if (rc == XUI_OK) rc = choiceText(&d->base, draw, d->titles[s], row, d->base.colors.iText, XUI_TEXT_ALIGN_LEFT);
		if (rc != XUI_OK) return rc;
	}
	return XUI_OK;
}

static int measure(xui_widget w, xui_vec2_t limit, xui_vec2_t* size, void* user)
{
	(void)w; (void)user;
	return xuiLeafMeasure(limit, size, 460, 246);
}

static void destroy(xui_widget w, void* data, void* user)
{
	(void)w; (void)user;
	transfer_data* d = data;
	for (int s = 0; s < 2; ++s) {
		choiceListDispose(&d->lists[s]);
		xrtFree(d->titles[s]);
		d->titles[s] = NULL;
	}
	choiceFree(&d->model);
}

static int init(xui_widget w, void* data, const void* desc, void* user)
{
	(void)user;
	const xui_transfer_desc_t empty = {0};
	const xui_transfer_desc_t* a = desc ? desc : &empty;
	if (a->iSize && a->iSize < sizeof(*a)) return XUI_ERROR_INVALID_ARGUMENT;
	transfer_data* d = data;
	int rc = choiceInit(&d->base, w, a->pFont, a->tColors, a->fItemHeight, a->fRadius);
	if (rc != XUI_OK) return rc;
	rc = choiceBuild(&d->model, a->arrItems, a->iItemCount, 0);
	for (int s = 0; s < 2 && rc == XUI_OK; ++s) {
		choice_list* l = &d->lists[s];
		const char* title = s ? a->sTargetTitle : a->sSourceTitle;
		d->titles[s] = xrtStrDup(title ? title : s ? "Selected" : "Available");
		if (!d->titles[s]) { rc = XUI_ERROR_OUT_OF_MEMORY; break; }
		rc = choiceListInit(l, &d->base, &d->model, s, markList, activate);
		if (rc == XUI_OK && a->bSearchable) rc = choiceSearch(&d->base, w, &l->input, filter, l);
		if (rc == XUI_OK) rc = choiceInsert(&d->base, w, l->view);
		if (rc == XUI_OK) rc = xuiWidgetSetAccessibleName(l->view, d->titles[s]);
	}
	const char* labels[] = {">", "<", ">>", "<<"};
	const char* hints[] = {"Add marked", "Remove marked", "Add all visible", "Remove all visible"};
	xui_choice_colors_t c = d->base.colors;
	for (int i = 0; i < 4 && rc == XUI_OK; ++i) {
		xui_button_desc_t btn = {.iSize = sizeof(btn), .sText = labels[i], .pFont = d->base.font,
			.iTextColor = c.iAccent, .iDisabledTextColor = c.iMuted, .iNormalColor = c.iBackground,
			.iHoverColor = c.iHover, .iActiveColor = c.iSelected, .iFocusColor = c.iSelected,
			.iDisabledColor = c.iHover, .iBorderColor = c.iBorder, .fBorderWidth = 1};
		rc = xuiInternalButtonCreatePart(w, &d->buttons[i], &btn);
		xui_widget b = d->buttons[i];
		if (rc == XUI_OK) rc = choiceInsert(&d->base, w, b);
		if (rc == XUI_OK) rc = xuiButtonSetClick(b, press, d);
		if (rc == XUI_OK) rc = xuiButtonSetRadius(b, d->base.radius);
		if (rc == XUI_OK) rc = xuiWidgetSetAccessibleName(b, hints[i]);
	}
	if (rc == XUI_OK) rc = rebuild(d);
	if (rc != XUI_OK) {
		for (int i = 0; i < 4; ++i) choiceDrop(&d->base, d->buttons[i]);
		for (int s = 0; s < 2; ++s) {
			choiceDrop(&d->base, d->lists[s].input);
			choiceDrop(&d->base, d->lists[s].view);
		}
		destroy(w, d, NULL);
	}
	return rc;
}

XUI_API xui_widget_type xuiTransferGetType(xui_context ctx)
{
	static const xui_internal_accessibility_adapter_t adapter = {.getNode = choiceGroup};
	static const size_t font = offsetof(transfer_data, base.font);
	return xuiLeafType(ctx, (xui_widget_type_desc_t){.sName = "transfer", .iTypeDataSize = sizeof(transfer_data),
		.onInit = init, .onDestroy = destroy, .onContentMeasure = measure, .onLayoutChildren = layout,
		.onCacheRender = paint}, &adapter, &font);
}

XUI_API int xuiTransferCreate(xui_context ctx, xui_widget* out, const xui_transfer_desc_t* desc)
{
	if (!out) return XUI_ERROR_INVALID_ARGUMENT;
	*out = NULL;
	xui_widget_type type = xuiTransferGetType(ctx);
	return type ? xuiWidgetCreateTyped(ctx, type, out, desc) : XUI_ERROR_INVALID_ARGUMENT;
}

XUI_API xui_widget xuiTransferGetListView(xui_widget w, int target)
{
	transfer_data* d = get(w);
	return d ? d->lists[!!target].view : NULL;
}

XUI_API xui_widget xuiTransferGetSearchInput(xui_widget w, int target)
{
	transfer_data* d = get(w);
	return d ? d->lists[!!target].input : NULL;
}

XUI_API int xuiTransferSetItems(xui_widget w, const xui_choice_item_t* items, int count)
{
	transfer_data* d = get(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	int rc = choiceBegin(&d->base);
	if (rc != XUI_OK) return rc;
	choice_model old = d->model;
	rc = choiceBuild(&d->model, items, count, 0);
	if (rc == XUI_OK) {
		rc = rebuild(d);
		if (rc == XUI_OK) choiceFree(&old);
		else {
			choiceFree(&d->model);
			d->model = old;
			(void)rebuild(d);
		}
	}
	return choiceEnd(&d->base, rc, false);
}

XUI_API int xuiTransferSetFilter(xui_widget w, int target, const char* text)
{
	transfer_data* d = get(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	int rc = choiceBegin(&d->base);
	if (rc != XUI_OK) return rc;
	rc = choiceListFilter(d->lists + !!target, text);
	if (rc == XUI_OK) rc = syncButtons(d);
	return choiceEnd(&d->base, rc, false);
}

XUI_API int xuiTransferMove(xui_widget w, int target, int all)
{
	transfer_data* d = get(w);
	return d ? moveItems(d, target != 0, all != 0, NULL, false) : XUI_ERROR_INVALID_ARGUMENT;
}

XUI_API int xuiTransferSetTarget(xui_widget w, int id, int target)
{
	transfer_data* d = get(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	choice_entry* e = choiceFind(&d->model, id);
	if (!e) return XUI_ERROR_NOT_FOUND;
	if (e->disabled) return XUI_ERROR_INVALID_STATE;
	return moveItems(d, target != 0, false, e, false);
}

XUI_API int xuiTransferSetMarked(xui_widget w, int id, int marked)
{
	transfer_data* d = get(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	choice_entry* e = choiceFind(&d->model, id);
	if (!e) return XUI_ERROR_NOT_FOUND;
	if (e->disabled) return XUI_ERROR_INVALID_STATE;
	int rc = choiceBegin(&d->base);
	if (rc != XUI_OK) return rc;
	e->marked = marked != 0;
	rc = choiceListChecks(&d->lists[e->selected]);
	if (rc == XUI_OK) rc = syncButtons(d);
	return choiceEnd(&d->base, rc, false);
}

XUI_API int xuiTransferIsMarked(xui_widget w, int id)
{
	transfer_data* d = get(w);
	choice_entry* e = d ? choiceFind(&d->model, id) : NULL;
	return e && e->marked;
}

XUI_API int xuiTransferIsTarget(xui_widget w, int id)
{
	transfer_data* d = get(w);
	choice_entry* e = d ? choiceFind(&d->model, id) : NULL;
	return e && e->selected;
}

XUI_API int xuiTransferGetTargetCount(xui_widget w)
{
	transfer_data* d = get(w);
	return d ? d->model.selected : 0;
}

XUI_API int xuiTransferCopyTargetIds(xui_widget w, int* ids, int capacity)
{
	transfer_data* d = get(w);
	return d ? choiceCopy(&d->model, ids, capacity) : XUI_ERROR_INVALID_ARGUMENT;
}

XUI_API int xuiTransferSetRadius(xui_widget w, float radius)
{
	transfer_data* d = get(w);
	if (!d || !isfinite(radius) || radius < 0 || radius > XUI_LAYOUT_UNBOUNDED) return XUI_ERROR_INVALID_ARGUMENT;
	int rc = XUI_OK;
	for (int i = 0; i < 4 && rc == XUI_OK; ++i) rc = xuiButtonSetRadius(d->buttons[i], radius);
#if XUI_ENABLE_INPUT
	for (int i = 0; i < 2 && rc == XUI_OK; ++i)
		if (d->lists[i].input) rc = xuiInputSetRadius(d->lists[i].input, radius);
#endif
	if (rc == XUI_OK) d->base.radius = radius;
	return rc;
}

XUI_API float xuiTransferGetRadius(xui_widget w)
{
	transfer_data* d = get(w);
	return d ? d->base.radius : 0;
}

XUI_API int xuiTransferSetOnChangeOwned(xui_widget w, xui_choice_change_proc proc, void* user,
	const xui_callback_owner_t* owner)
{
	return choiceCallback((choice_base*)get(w), proc, user, owner);
}

XUI_API int xuiTransferSetOnChange(xui_widget w, xui_choice_change_proc proc, void* user)
{
	return xuiTransferSetOnChangeOwned(w, proc, user, NULL);
}
#endif
