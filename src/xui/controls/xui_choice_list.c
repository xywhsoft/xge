#include "xui_config.h"
#if (XUI_ENABLE_MULTI_SELECT || XUI_ENABLE_TRANSFER)
#include "xui_choice_list.h"

void choiceFree(choice_model* m)
{
	for (int i = 0; i < m->count; ++i) xrtFree(m->items[i].text);
	xrtFree(m->items);
	xrtFree(m->ids);
	*m = (choice_model){0};
}

static int compareId(const void* a, const void* b)
{
	int x = ((const choice_index*)a)->id, y = ((const choice_index*)b)->id;
	return (x > y) - (x < y);
}

int choiceBuild(choice_model* out, const xui_choice_item_t* items, int count, int limit)
{
	if (count < 0 || (count && !items) || limit < 0) return XUI_ERROR_INVALID_ARGUMENT;
	if ((size_t)count > SIZE_MAX / sizeof(choice_entry)) return XUI_ERROR_LIMIT_EXCEEDED;
	choice_model m = {0};
	if (count) {
		m.items = xrtCalloc((size_t)count, sizeof(*m.items));
		m.ids = xrtMalloc((size_t)count * sizeof(*m.ids));
		if (!m.items || !m.ids) goto oom;
	}
	for (int i = 0; i < count; ++i) {
		if (items[i].iId < 0) goto invalid;
		m.ids[i] = (choice_index){items[i].iId, i};
		m.items[i] = (choice_entry){.text = xrtStrDup(items[i].sText ? items[i].sText : ""),
			.id = items[i].iId, .disabled = items[i].bDisabled != 0, .selected = items[i].bSelected != 0};
		if (!m.items[i].text) goto oom;
		++m.count;
		m.selected += m.items[i].selected;
	}
	if (count > 1) qsort(m.ids, (size_t)count, sizeof(*m.ids), compareId);
	for (int i = 1; i < count; ++i) if (m.ids[i-1].id == m.ids[i].id) goto invalid;
	if (limit && m.selected > limit) {
		choiceFree(&m);
		return XUI_ERROR_LIMIT_EXCEEDED;
	}
	*out = m;
	return XUI_OK;
invalid:
	choiceFree(&m);
	return XUI_ERROR_INVALID_ARGUMENT;
oom:
	choiceFree(&m);
	return XUI_ERROR_OUT_OF_MEMORY;
}

choice_entry* choiceFind(choice_model* m, int id)
{
	int lo = 0, hi = m->count;
	while (lo < hi) {
		int mid = lo + (hi - lo) / 2;
		if (m->ids[mid].id < id) lo = mid + 1;
		else hi = mid;
	}
	return lo < m->count && m->ids[lo].id == id ? m->items + m->ids[lo].index : NULL;
}

int choiceCopy(const choice_model* m, int* ids, int capacity)
{
	if (capacity < 0 || (capacity && !ids)) return XUI_ERROR_INVALID_ARGUMENT;
	for (int i = 0, n = 0; i < m->count && n < capacity; ++i)
		if (m->items[i].selected) ids[n++] = m->items[i].id;
	return m->selected;
}

static const char* listText(xui_widget view, int index, void* user)
{
	(void)view;
	choice_list* l = user;
	if (index < 0 || index >= l->count || l->map[index] >= l->model->count) return "";
	return l->model->items[l->map[index]].text;
}

static int drawItem(xui_widget view, int index, xui_draw_context draw, xui_rect_t r, int state, void* user)
{
	choice_list* l = user;
	xui_choice_colors_t c = l->base->colors;
	bool checked = (state & XUI_LIST_ITEM_SELECTED) != 0, disabled = (state & XUI_LIST_ITEM_DISABLED) != 0;
	bool focus = (state & XUI_LIST_ITEM_FOCUS) && xuiGetFocusWidget(view->pContext) == view;
	uint32_t bg = checked ? c.iSelected : (state & XUI_LIST_ITEM_HOVER) ? c.iHover : c.iBackground;
	int rc = xuiInternalDrawRectFill(draw, r, bg);
	if (r.fH >= 16 && r.fW >= 28 && rc == XUI_OK) {
		float x = r.fX + 9, y = r.fY + floorf((r.fH - 14) * .5f);
		uint32_t color = disabled ? c.iMuted : checked ? c.iAccent : c.iBorder;
		rc = xuiInternalDrawBox(draw, (xui_rect_t){x,y,14,14}, 0, checked ? color : c.iBackground, 1, color);
		if (rc == XUI_OK && checked) rc = xuiInternalDrawLine(draw, x+3,y+7,x+6,y+10,1.6f,XUI_COLOR_WHITE);
		if (rc == XUI_OK && checked) rc = xuiInternalDrawLine(draw, x+6,y+10,x+11,y+4,1.6f,XUI_COLOR_WHITE);
	}
	if (rc == XUI_OK && focus) rc = xuiInternalDrawRectFill(draw, (xui_rect_t){r.fX,r.fY,2,r.fH}, c.iAccent);
	r.fX += 31;
	r.fW -= 37;
	if (rc == XUI_OK) rc = choiceText(l->base, draw, listText(view,index,l), r, disabled ? c.iMuted : c.iText, XUI_TEXT_ALIGN_LEFT);
	return rc == XUI_OK ? 1 : rc;
}

static void checkedRow(xui_widget view, int index, void* user)
{
	choice_list* l = user;
	if (l->base->busy || index < 0 || index >= l->count) return;
	l->checked(l, xuiInternalListViewReadChecks(view, l->flags, l->count, index));
}

int choiceListInit(choice_list* l, choice_base* b, choice_model* m, int side,
	void (*checked)(choice_list*, int), xui_list_view_activate_proc activate)
{
	*l = (choice_list){.base = b, .model = m, .side = side, .checked = checked};
	xui_choice_colors_t c = b->colors;
	xui_list_view_desc_t d = {.iSize = sizeof(d), .iSelected = -1, .iSelectionMode = XUI_SELECTION_RANGE,
		.pFont = b->font, .fItemHeight = b->row, .fBorderWidth = 1, .iBackgroundColor = c.iBackground,
		.iRowColor = c.iBackground, .iBorderColor = c.iBorder, .iFocusColor = c.iAccent,
		.iTrackColor = c.iBackground, .iThumbColor = c.iBorder};
	int rc = xuiInternalListViewCreatePart(b->widget, &l->view, &d);
	if (rc == XUI_OK) rc = xuiListViewSetSelect(l->view, checkedRow, l);
	if (rc == XUI_OK && activate) rc = xuiListViewSetActivate(l->view, activate, l);
	if (rc == XUI_OK) rc = xuiListViewSetItemRenderer(l->view, drawItem, l);
	return rc;
}

int choiceListChecks(choice_list* l, int row)
{
	int end = row < 0 ? l->count : row + 1;
	for (int r = row < 0 ? 0 : row; r < end; ++r) {
		choice_entry* e = l->model->items + l->map[r];
		l->flags[r] = l->side < 0 ? e->selected : e->marked;
	}
	return xuiInternalListViewApplyChecks(l->view, l->flags, l->count, row);
}

/* Projections preserve source order. A hidden entry has no visible check. */
int choiceListCheckEntry(choice_list* l, const choice_entry* entry)
{
	int index = (int)(entry - l->model->items);
	if (l->count == l->model->count) return choiceListChecks(l, index);
	int lo = 0, hi = l->count;
	while (lo < hi) {
		int mid = lo + (hi - lo) / 2;
		if (l->map[mid] < index) lo = mid + 1;
		else hi = mid;
	}
	return lo < l->count && l->map[lo] == index ? choiceListChecks(l, lo) : XUI_OK;
}

int choiceListRebuild(choice_list* l)
{
	int size = l->model->count;
	if (size * (double)l->base->row > XUI_LAYOUT_UNBOUNDED) return XUI_ERROR_LIMIT_EXCEEDED;
	int* map = size ? xrtMalloc((size_t)size * 2 * sizeof(int)) : NULL;
	if (size && !map) return XUI_ERROR_OUT_OF_MEMORY;
	int* flags = map ? map + size : NULL;
	int count = 0;
	bool disabled = false, enabled = false;
	for (int i = 0; i < size; ++i) {
		choice_entry* e = &l->model->items[i];
		if ((l->side >= 0 && l->side != e->selected) || !choiceMatches(e->text, l->filter)) continue;
		map[count] = i;
		flags[count++] = !e->disabled;
		disabled |= e->disabled;
		enabled |= !e->disabled;
	}
	int rc = xuiInternalListViewSetVirtualItemsResetSelection(l->view, count, listText, l);
	if (rc != XUI_OK) { xrtFree(map); return rc; }
	xrtFree(l->map);
	l->map = map;
	l->flags = flags;
	l->count = count;
	l->hasEnabled = enabled;
	if (disabled) rc = xuiListViewSetEnabledItems(l->view, flags, count);
	return rc == XUI_OK ? choiceListChecks(l, -1) : rc;
}

int choiceListFilter(choice_list* l, const char* text)
{
	if (!text) text = "";
	if (!strcmp(l->filter ? l->filter : "", text)) return XUI_OK;
	char* copy = xrtStrDup(text);
	if (!copy) return XUI_ERROR_OUT_OF_MEMORY;
	char* old = l->filter;
	l->filter = copy;
	int rc = choiceListRebuild(l);
	if (rc == XUI_OK) rc = choiceSyncInput(l->input, copy);
	if (rc == XUI_OK) rc = xuiListViewSetScroll(l->view, 0);
	if (rc != XUI_OK) {
		l->filter = old;
		(void)choiceListRebuild(l);
		xrtFree(copy);
	} else xrtFree(old);
	return rc;
}

void choiceListDispose(choice_list* l)
{
	xrtFree(l->map);
	xrtFree(l->filter);
	*l = (choice_list){0};
}
#endif
