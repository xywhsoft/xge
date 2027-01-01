#include "xui_config.h"
#if XUI_ENABLE_MULTI_SELECT
#include "xui_choice_list.h"
#include "xui_choice_popup.h"

enum { MULTI_CHIPS = 16 };
typedef struct multi_chip { int index; float width; } multi_chip;

typedef struct multi_data {
	choice_popup popup;
	choice_model model;
	choice_list list;
	int limit, cached;
	multi_chip chip[MULTI_CHIPS];
	xui_font measuredFont;
	uint32_t dpi;
	char summary[48];
} multi_data;

static int init(xui_widget, void*, const void*, void*);
static multi_data* get(xui_widget w) { return xuiLeafData(w, init); }

static int updateOne(multi_data* d, int id, bool selected, bool notify);

/* Remember the visible prefix. More locked items can still fit in a wide field. */
static int nextSelected(multi_data* d, int slot, int from)
{
	if (slot < d->cached) return d->chip[slot].index;
	while (from < d->model.count && !d->model.items[from].selected) ++from;
	if (slot < MULTI_CHIPS) d->chip[d->cached++] = (multi_chip){from, 0};
	return from;
}

static const char* display(choice_popup* popup)
{
	multi_data* d = (multi_data*)popup;
	if (!d->model.selected) return NULL;
	if (d->model.selected == 1) return d->model.items[nextSelected(d,0,0)].text;
	snprintf(d->summary, sizeof(d->summary), "%d selected", d->model.selected);
	return d->summary;
}

static int chips(choice_popup* p, xui_draw_context draw, xui_rect_t area, const xui_vec2_t* point)
{
	multi_data* d = (multi_data*)p;
	xui_widget w = p->base.widget;
	xui_font font = xuiLeafFont(w, p->base.font);
	if (!font || area.fH < 16) return XUI_OK;
	if (d->measuredFont != font || d->dpi != w->pContext->iDpiGeneration) {
		d->measuredFont = font;
		d->dpi = w->pContext->iDpiGeneration;
		d->cached = 0;
	}
	xui_choice_colors_t c = p->base.colors;
	int right = area.fX + area.fW, height = area.fH < 32 ? area.fH - 8 : 24;
	int remaining = d->model.selected, hits = 0, index = -1;
	bool enabled = xuiWidgetGetEffectiveEnabled(w);
	for (int slot = 0; remaining && hits < MULTI_CHIPS; ++slot, --remaining) {
		int room = right - area.fX - (remaining > 1 ? 35 : 0);
		if (room < 34) break;
		index = nextSelected(d,slot,index+1);
		choice_entry* e = &d->model.items[index];
		multi_chip* chip = slot < MULTI_CHIPS ? &d->chip[slot] : NULL;
		float width = chip ? chip->width : 0;
		if (!width) {
			xui_text_item_t item = xuiLeafText(font, e->text);
			xui_vec2_t size;
			int rc = xuiInternalXgeTextMeasure(&item, &size);
			if (rc != XUI_OK) return rc;
			width = fmaxf(32, ceilf(size.fX) + (e->disabled ? 14 : 29));
			if (chip) chip->width = width;
		}
		xui_rect_t r = {area.fX, area.fY + (area.fH-height)/2, fminf(room,width), height};
		bool locked = e->disabled || !enabled;
		float x = r.fX + r.fW - 10, y = r.fY + height*.5f;
		if (!locked) ++hits;
		if (point) {
			if (!locked && point->fX >= x-8 && point->fX < x+8 &&
			    point->fY >= r.fY && point->fY < r.fY+r.fH) {
				int rc = updateOne(d,e->id,false,true);
				return rc == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : rc;
			}
			if (point->fX < r.fX + r.fW) break;
		} else {
			int rc = xuiInternalDrawBox(draw,r,fminf(4,p->base.radius),c.iSelected,0,0);
			xui_rect_t text = {r.fX+7,r.fY,r.fW-(e->disabled ? 14 : 26),height};
			if (rc == XUI_OK) rc = choiceText(&p->base,draw,e->text,text,locked ? c.iMuted : c.iText,XUI_TEXT_ALIGN_LEFT);
			if (!locked && rc == XUI_OK) {
				rc = xuiInternalDrawLine(draw,x-2.5f,y-2.5f,x+2.5f,y+2.5f,1,c.iMuted);
				if (rc == XUI_OK) rc = xuiInternalDrawLine(draw,x-2.5f,y+2.5f,x+2.5f,y-2.5f,1,c.iMuted);
			}
			if (rc != XUI_OK) return rc;
		}
		area.fX += r.fW + 4;
	}
	if (!remaining || point) return XUI_OK;
	char more[24];
	snprintf(more,sizeof(more),"+%d",remaining);
	area.fW = right-area.fX;
	return choiceText(&p->base,draw,more,area,c.iMuted,XUI_TEXT_ALIGN_LEFT);
}

static bool set(multi_data* d, choice_entry* e, bool selected)
{
	if (e->disabled || e->selected == selected) return false;
	if (selected && d->limit && d->model.selected >= d->limit) return false;
	e->selected = selected;
	d->model.selected += selected ? 1 : -1;
	d->cached = 0;
	return true;
}

/* Consume a full ListView selection, including Shift ranges and Ctrl+A.
 * Remove first so the cap is applied to the final set, not the old one. */
static void checked(choice_list* l, int index)
{
	multi_data* d = (multi_data*)l->base;
	if (choiceBegin(l->base) != XUI_OK) return;
	bool changed = false;
	if (index >= 0) changed = set(d, d->model.items+l->map[index], l->flags[index]);
	else for (int pass = 0; pass < 2; ++pass)
		for (int r = 0; r < l->count; ++r)
			if (l->flags[r] == pass)
				changed |= set(d, d->model.items+l->map[r], pass != 0);
	int rc = choiceListChecks(l, index);
	(void)choiceFinish(l->base, rc, changed, true);
}

static int updateOne(multi_data* d, int id, bool selected, bool notify)
{
	choice_entry* e = choiceFind(&d->model,id);
	if (!e) return XUI_ERROR_NOT_FOUND;
	if (e->disabled) return XUI_ERROR_INVALID_STATE;
	if (e->selected == selected) return XUI_OK;
	int rc = choiceBegin(&d->popup.base);
	if (rc != XUI_OK) return rc;
	if (!set(d,e,selected)) rc = XUI_ERROR_LIMIT_EXCEEDED;
	else rc = choiceListCheckEntry(&d->list, e);
	return choiceEnd(&d->popup.base, rc, notify);
}

static int updateAll(multi_data* d, bool visible, bool selected, bool notify)
{
	int rc = choiceBegin(&d->popup.base);
	if (rc != XUI_OK) return rc;
	bool changed = false;
	int count = visible ? d->list.count : d->model.count;
	for (int i = 0; i < count; ++i)
		changed |= set(d, &d->model.items[visible ? d->list.map[i] : i], selected);
	if (changed) rc = choiceListChecks(&d->list, -1);
	return choiceFinish(&d->popup.base, rc, changed, notify);
}

static int removeValue(choice_popup* p, int last)
{
	multi_data* d = (multi_data*)p;
	if (!last) return updateAll(d,false,false,true);
	for (int i = d->model.count-1; i >= 0; --i) {
		choice_entry* e = &d->model.items[i];
		if (e->selected && !e->disabled) return updateOne(d,e->id,false,true);
	}
	return XUI_OK;
}

static int listKey(choice_popup* p, const xui_event_t* e)
{
	if (e->iKey != XUI_KEY_ENTER) return XUI_OK;
	(void)choiceOpen(p,false);
	return XUI_EVENT_DISPATCH_STOP;
}

static void search(xui_widget input, const char* text, void* user)
{
	(void)input;
	choice_popup* p = user;
	if (!p->base.busy) (void)xuiMultiSelectSetFilter(p->base.widget,text);
}

static void destroy(xui_widget w, void* data, void* user)
{
	(void)w; (void)user;
	multi_data* d = data;
	choicePopupDispose(&d->popup,false);
	choiceListDispose(&d->list);
	choiceFree(&d->model);
}

static int init(xui_widget w, void* data, const void* desc, void* user)
{
	(void)user;
	const xui_multi_select_desc_t empty = {0};
	const xui_multi_select_desc_t* a = desc ? desc : &empty;
	if (a->iSize && a->iSize < sizeof(*a)) return XUI_ERROR_INVALID_ARGUMENT;
	multi_data* d = data;
	choice_popup* p = &d->popup;
	int rc = choiceInit(&p->base,w,a->pFont,a->tColors,a->fItemHeight,a->fRadius);
	if (rc != XUI_OK) return rc;
	d->limit = a->iMaxSelected;
	p->value = display;
	p->content = chips;
	p->remove = removeValue;
	p->key = listKey;
	rc = choiceBuild(&d->model,a->arrItems,a->iItemCount,d->limit);
	if (rc == XUI_OK) rc = choiceListInit(&d->list,&p->base,&d->model,-1,checked,NULL);
	p->view = d->list.view;
	if (rc == XUI_OK) rc = choicePopupInit(p,a->sPlaceholder,a->fPopupHeight,a->bSearchable,search);
	d->list.input = p->input;
	if (rc == XUI_OK) rc = xuiListViewSetMetrics(p->view,p->base.row,0,0);
	if (rc == XUI_OK) rc = choiceListRebuild(&d->list);
	if (rc != XUI_OK) {
		choicePopupDispose(p,true);
		destroy(w,d,NULL);
	}
	return rc;
}

XUI_API xui_widget_type xuiMultiSelectGetType(xui_context ctx)
{
	static const size_t font = offsetof(multi_data, popup.base.font);
	return xuiLeafType(ctx, (xui_widget_type_desc_t){.sName = "multi_select", .iTypeDataSize = sizeof(multi_data),
		.onInit = init, .onDestroy = destroy, .onContentMeasure = choiceOwnerMeasure,
		.onCacheRender = choiceOwnerPaint}, &choiceAccessible, &font);
}

XUI_API int xuiMultiSelectCreate(xui_context ctx, xui_widget* out, const xui_multi_select_desc_t* desc)
{
	if (!out) return XUI_ERROR_INVALID_ARGUMENT;
	*out = NULL;
	xui_widget_type type = xuiMultiSelectGetType(ctx);
	return type ? xuiWidgetCreateTyped(ctx, type, out, desc) : XUI_ERROR_INVALID_ARGUMENT;
}

XUI_API xui_widget xuiMultiSelectGetPopupWidget(xui_widget w)
{
	multi_data* d = get(w);
	return d ? d->popup.popup : NULL;
}

XUI_API xui_widget xuiMultiSelectGetSearchInput(xui_widget w)
{
	multi_data* d = get(w);
	return d ? d->popup.input : NULL;
}

XUI_API int xuiMultiSelectSetOpen(xui_widget w, int open)
{
	return choiceOpen((choice_popup*)get(w), open != 0);
}

XUI_API int xuiMultiSelectIsOpen(xui_widget w)
{
	multi_data* d = get(w);
	return d && xuiPopupIsOpen(d->popup.popup);
}

XUI_API int xuiMultiSelectSetRadius(xui_widget w, float radius)
{
	return choiceRadius((choice_popup*)get(w), radius);
}

XUI_API float xuiMultiSelectGetRadius(xui_widget w)
{
	multi_data* d = get(w);
	return d ? d->popup.base.radius : 0;
}

XUI_API int xuiMultiSelectSetOnChangeOwned(xui_widget w, xui_choice_change_proc proc, void* user,
	const xui_callback_owner_t* owner)
{
	return choiceCallback((choice_base*)get(w), proc, user, owner);
}

XUI_API int xuiMultiSelectSetOnChange(xui_widget w, xui_choice_change_proc proc, void* user)
{
	return xuiMultiSelectSetOnChangeOwned(w, proc, user, NULL);
}

XUI_API xui_widget xuiMultiSelectGetListView(xui_widget w)
{
	multi_data* d = get(w);
	return d ? d->list.view : NULL;
}

XUI_API int xuiMultiSelectSetItems(xui_widget w, const xui_choice_item_t* items, int count)
{
	multi_data* d = get(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	int rc = choiceBegin(&d->popup.base);
	if (rc != XUI_OK) return rc;
	choice_model old = d->model;
	rc = choiceBuild(&d->model,items,count,d->limit);
	if (rc == XUI_OK) {
		d->cached = 0;
		rc = choiceListRebuild(&d->list);
		if (rc == XUI_OK) choiceFree(&old);
		else {
			choiceFree(&d->model);
			d->model = old;
			d->cached = 0;
			(void)choiceListRebuild(&d->list);
		}
	}
	return choiceEnd(&d->popup.base,rc,false);
}

XUI_API int xuiMultiSelectSetFilter(xui_widget w, const char* text)
{
	multi_data* d = get(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	int rc = choiceBegin(&d->popup.base);
	if (rc != XUI_OK) return rc;
	return choiceEnd(&d->popup.base,choiceListFilter(&d->list,text),false);
}

XUI_API int xuiMultiSelectSetSelected(xui_widget w, int id, int selected)
{
	multi_data* d = get(w);
	return d ? updateOne(d,id,selected != 0,false) : XUI_ERROR_INVALID_ARGUMENT;
}

XUI_API int xuiMultiSelectIsSelected(xui_widget w, int id)
{
	multi_data* d = get(w);
	choice_entry* e = d ? choiceFind(&d->model,id) : NULL;
	return e && e->selected;
}

XUI_API int xuiMultiSelectGetSelectedCount(xui_widget w)
{
	multi_data* d = get(w);
	return d ? d->model.selected : 0;
}

XUI_API int xuiMultiSelectCopySelectedIds(xui_widget w, int* ids, int capacity)
{
	multi_data* d = get(w);
	return d ? choiceCopy(&d->model,ids,capacity) : XUI_ERROR_INVALID_ARGUMENT;
}

XUI_API int xuiMultiSelectSelectAllVisible(xui_widget w, int selected)
{
	multi_data* d = get(w);
	return d ? updateAll(d,true,selected != 0,false) : XUI_ERROR_INVALID_ARGUMENT;
}

XUI_API int xuiMultiSelectClear(xui_widget w)
{
	multi_data* d = get(w);
	return d ? updateAll(d,false,false,false) : XUI_ERROR_INVALID_ARGUMENT;
}
#endif
