#include "xui_config.h"
#if XUI_ENABLE_TREE_SELECT
#include "xui_choice_popup.h"

typedef struct tree_items {
	xui_tree_node_desc_t* rows;
	int* parents;
	int count;
	xmap ids;
} tree_items;

typedef struct tree_select {
	choice_popup popup;
	tree_items model;
	int selected;
	bool leafOnly, showPath;
	char *filter, *label;
} tree_select;

static int init(xui_widget, void*, const void*, void*);
static tree_select* get(xui_widget w) { return xuiLeafData(w, init); }

static void dispose(tree_items* m)
{
	for (int i = 0; i < m->count; ++i) xrtFree((void*)m->rows[i].sText);
	xrtFree(m->rows);
	xrtFree(m->parents);
	if (m->ids.ValueSize) xrtMapUnit(&m->ids);
	*m = (tree_items){0};
}

static int find(const tree_items* m, int id)
{
	if (id < 0 || !m->ids.ValueSize) return -1;
	const int* index = xrtMapConstGet(&m->ids, xuiXrtBytes(&id,sizeof(id)));
	return index ? *index : -1;
}

static int copyNodes(tree_items* m, const xui_tree_node_desc_t* nodes, int count)
{
	if (count < 0 || (count && !nodes)) return XUI_ERROR_INVALID_ARGUMENT;
	if (!count) return XUI_OK;
	if ((size_t)count > SIZE_MAX/sizeof(*nodes)) return XUI_ERROR_LIMIT_EXCEEDED;
	m->rows = xrtCalloc((size_t)count, sizeof(*nodes));
	m->parents = xrtMalloc((size_t)count * sizeof(int));
	if (!m->rows || !m->parents || !xrtMapInit(&m->ids,sizeof(int))) return XUI_ERROR_OUT_OF_MEMORY;
	for (int i = 0; i < count; ++i) {
		xui_tree_node_state_t state = nodes[i].tState;
		int id = state.iId, parent = find(m,state.iParent);
		if (id < 0 || find(m,id) >= 0 || state.iParent < -1 || (state.iParent >= 0 && parent < 0))
			return XUI_ERROR_INVALID_ARGUMENT;
		int* entry = xrtMapGetOrAdd(&m->ids,xuiXrtBytes(&id,sizeof(id)),NULL);
		if (!entry) return XUI_ERROR_OUT_OF_MEMORY;
		*entry = i;
		m->parents[i] = parent;
		if (parent >= 0) m->rows[parent].tState.bHasChildren = 1;
		state.bHasChildren = state.bCheckReserved = state.bChecked = 0;
		m->rows[i].tState = state;
		m->rows[i].sText = xrtStrDup(nodes[i].sText ? nodes[i].sText : "");
		if (!m->rows[i].sText) return XUI_ERROR_OUT_OF_MEMORY;
		++m->count;
	}
	return XUI_OK;
}

/* A filtered child retains every ancestor. Expand only the projected copy,
 * leaving the original expansion flags untouched until the query is cleared. */
static int project(tree_select* d, tree_items* m, const char* filter)
{
	xui_widget view = d->popup.view;
	if (!filter || !*filter || !m->count) return xuiTreeViewSetNodeDescriptors(view,m->rows,m->count);
	xui_tree_node_desc_t* visible = xrtMalloc((size_t)m->count * sizeof(*visible));
	bool* keep = xrtCalloc((size_t)m->count,sizeof(bool));
	if (!visible || !keep) {
		xrtFree(visible);
		xrtFree(keep);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	for (int i = m->count-1; i >= 0; --i) {
		keep[i] |= choiceMatches(m->rows[i].sText, filter);
		if (keep[i] && m->parents[i] >= 0) keep[m->parents[i]] = true;
	}
	int count = 0;
	for (int i = 0; i < m->count; ++i) if (keep[i]) {
		visible[count] = m->rows[i];
		visible[count++].tState.bExpanded = 1;
	}
	int rc = xuiTreeViewSetNodeDescriptors(view,visible,count);
	xrtFree(visible);
	xrtFree(keep);
	return rc;
}

static char* pathText(const tree_items* m, int at, bool path)
{
	if (!path) return xrtStrDup(m->rows[at].sText);
	size_t size = 0;
	for (int i = at; i >= 0; i = m->parents[i]) {
		size_t bytes = strlen(m->rows[i].sText);
		if (size > INT_MAX-3u || bytes > INT_MAX-3u-size) return NULL;
		size += bytes + (i == at ? 0 : 3);
	}
	char* text = xrtMalloc(size+1);
	if (!text) return NULL;
	text[size] = 0;
	for (int i = at; i >= 0; i = m->parents[i]) {
		size_t bytes = strlen(m->rows[i].sText);
		size -= bytes;
		memcpy(text+size,m->rows[i].sText,bytes);
		if (m->parents[i] >= 0) { size -= 3; memcpy(text+size," / ",3); }
	}
	return text;
}

static bool allowed(tree_select* d, const tree_items* m, int index)
{
	return index >= 0 && m->rows[index].tState.bEnabled &&
		(!d->leafOnly || !m->rows[index].tState.bHasChildren);
}

static int replace(tree_select* d, const xui_tree_node_desc_t* nodes, int count)
{
	tree_items next = {0};
	int rc = copyNodes(&next,nodes,count);
	int index = rc == XUI_OK ? find(&next,d->selected) : -1;
	char* label = NULL;
	if (allowed(d,&next,index)) {
		label = pathText(&next,index,d->showPath);
		if (!label) rc = XUI_ERROR_OUT_OF_MEMORY;
	}
	if (rc == XUI_OK) rc = project(d,&next,d->filter);
	if (rc != XUI_OK) {
		dispose(&next);
		xrtFree(label);
		return rc;
	}
	dispose(&d->model);
	d->model = next;
	xrtFree(d->label);
	d->label = label;
	if (!label) d->selected = -1;
	return xuiTreeViewSetSelected(d->popup.view,d->selected);
}

static int restore(choice_popup* p)
{
	tree_select* d = (tree_select*)p;
	int id = d->selected;
	if (id >= 0 && xuiTreeViewGetNodeById(p->view,id)) {
		int rc = xuiTreeViewEnsureVisible(p->view,id);
		if (rc != XUI_OK) return rc;
	}
	return xuiTreeViewSetSelected(p->view,id);
}

static int selectId(tree_select* d, int id, bool notify)
{
	int i = find(&d->model,id);
	if (id < -1) return XUI_ERROR_INVALID_ARGUMENT;
	if (id >= 0 && i < 0) return XUI_ERROR_NOT_FOUND;
	if (i >= 0 && !allowed(d,&d->model,i)) return XUI_ERROR_INVALID_STATE;
	choice_popup* p = &d->popup;
	int rc = choiceBegin(&p->base);
	if (rc != XUI_OK) return rc;
	bool changed = id != d->selected;
	if (changed) {
		char* label = i < 0 ? NULL : pathText(&d->model,i,d->showPath);
		if (i >= 0 && !label) return choiceEnd(&p->base,XUI_ERROR_OUT_OF_MEMORY,false);
		xrtFree(d->label);
		d->selected = id;
		d->label = label;
	}
	if (notify && xuiPopupIsOpen(p->popup)) rc = xuiPopupSetOpen(p->popup,0);
	else if (xuiPopupIsOpen(p->popup)) rc = restore(p);
	return choiceEnd(&p->base,rc,notify && changed);
}

static const char* display(choice_popup* p) { return ((tree_select*)p)->label; }

static int clear(choice_popup* p, int last)
{
	(void)last;
	return selectId((tree_select*)p,-1,true);
}

static void accept(tree_select* d, int id)
{
	int i = find(&d->model,id);
	if (i < 0 || !d->model.rows[i].tState.bEnabled) return;
	if (!allowed(d,&d->model,i)) {
		xui_widget tree = d->popup.view;
		(void)xuiTreeViewSetNodeExpanded(tree,id,!xuiTreeViewGetNodeExpanded(tree,id));
	} else (void)selectId(d,id,true);
}

static int treeKey(choice_popup* p, const xui_event_t* e)
{
	if (e->iKey != XUI_KEY_ENTER && e->iKey != XUI_KEY_SPACE) return XUI_OK;
	if (!(e->iFlags & XUI_INTERNAL_EVENT_KEY_REPEAT)) {
		int row = xuiTreeViewGetFocusIndex(p->view);
		accept((tree_select*)p,xuiTreeViewGetVisibleNodeId(p->view,row));
	}
	return XUI_EVENT_DISPATCH_STOP;
}

static int clickRow(xui_widget view, const xui_event_t* e, void* user)
{
	if (e->iPhase == XUI_EVENT_PHASE_BUBBLE || e->iButton != XUI_POINTER_BUTTON_LEFT) return XUI_OK;
	int id;
	xui_rect_t r = xuiWidgetGetWorldRect(view);
	if (xuiTreeViewHitTest(view,e->fX-r.fX,e->fY-r.fY,&id) != XUI_TREE_VIEW_HIT_ROW) return XUI_OK;
	accept(user,id);
	return XUI_EVENT_DISPATCH_STOP;
}

static void search(xui_widget input, const char* text, void* user)
{
	(void)input;
	choice_popup* p = user;
	if (!p->base.busy) (void)xuiTreeSelectSetFilter(p->base.widget,text);
}

static void destroy(xui_widget w, void* data, void* user)
{
	(void)w; (void)user;
	tree_select* d = data;
	choicePopupDispose(&d->popup,false);
	dispose(&d->model);
	xrtFree(d->label);
	xrtFree(d->filter);
	d->filter = d->label = NULL;
}

static int init(xui_widget w, void* data, const void* desc, void* user)
{
	(void)user;
	const xui_tree_select_desc_t empty = {0};
	const xui_tree_select_desc_t* a = desc ? desc : &empty;
	if (a->iSize && a->iSize < sizeof(*a)) return XUI_ERROR_INVALID_ARGUMENT;
	tree_select* d = data;
	choice_popup* p = &d->popup;
	int rc = choiceInit(&p->base,w,a->pFont,a->tColors,a->fItemHeight,a->fRadius);
	if (rc != XUI_OK) return rc;
	d->leafOnly = a->bLeafOnly != 0;
	d->showPath = a->bShowPath != 0;
	d->selected = -1;
	p->key = treeKey;
	p->value = display;
	p->prepare = restore;
	p->remove = clear;
	xui_choice_colors_t c = p->base.colors;
	xui_tree_view_desc_t tree = {.iSize=sizeof(tree), .pFont=a->pFont, .iSelectedId=-1,
		.fIndent=18, .fItemHeight=p->base.row, .iTextColor=c.iText, .iDisabledTextColor=c.iMuted,
		.iBackgroundColor=c.iBackground, .iRowColor=c.iBackground, .iBorderColor=c.iBorder,
		.iSelectedColor=c.iAccent, .iHoverColor=c.iHover, .iExpanderColor=c.iText,
		.iTrackColor=c.iBackground, .iThumbColor=c.iBorder};
	rc = xuiInternalTreeViewCreatePart(w,&p->view,&tree);
	if (rc == XUI_OK) rc = choicePopupInit(p,a->sPlaceholder,a->fPopupHeight,a->bSearchable,search);
	if (rc == XUI_OK) rc = xuiTreeViewSetMetrics(p->view,p->base.row,18,4,0);
	if (rc == XUI_OK) rc = xuiWidgetSetEventHandler(p->view,XUI_EVENT_POINTER_CLICK,clickRow,d);
	if (rc == XUI_OK) rc = replace(d,a->arrNodes,a->iNodeCount);
	if (rc != XUI_OK) {
		choicePopupDispose(p,true);
		destroy(w,d,NULL);
	}
	return rc;
}

XUI_API xui_widget_type xuiTreeSelectGetType(xui_context ctx)
{
	static const size_t font = offsetof(tree_select, popup.base.font);
	return xuiLeafType(ctx, (xui_widget_type_desc_t){.sName = "tree_select", .iTypeDataSize = sizeof(tree_select),
		.onInit = init, .onDestroy = destroy, .onContentMeasure = choiceOwnerMeasure,
		.onCacheRender = choiceOwnerPaint}, &choiceAccessible, &font);
}

XUI_API int xuiTreeSelectCreate(xui_context ctx, xui_widget* out, const xui_tree_select_desc_t* desc)
{
	if (!out) return XUI_ERROR_INVALID_ARGUMENT;
	*out = NULL;
	xui_widget_type type = xuiTreeSelectGetType(ctx);
	return type ? xuiWidgetCreateTyped(ctx, type, out, desc) : XUI_ERROR_INVALID_ARGUMENT;
}

XUI_API xui_widget xuiTreeSelectGetPopupWidget(xui_widget w)
{
	tree_select* d = get(w);
	return d ? d->popup.popup : NULL;
}

XUI_API xui_widget xuiTreeSelectGetSearchInput(xui_widget w)
{
	tree_select* d = get(w);
	return d ? d->popup.input : NULL;
}

XUI_API int xuiTreeSelectSetOpen(xui_widget w, int open)
{
	return choiceOpen((choice_popup*)get(w), open != 0);
}

XUI_API int xuiTreeSelectIsOpen(xui_widget w)
{
	tree_select* d = get(w);
	return d && xuiPopupIsOpen(d->popup.popup);
}

XUI_API int xuiTreeSelectSetRadius(xui_widget w, float radius)
{
	return choiceRadius((choice_popup*)get(w), radius);
}

XUI_API float xuiTreeSelectGetRadius(xui_widget w)
{
	tree_select* d = get(w);
	return d ? d->popup.base.radius : 0;
}

XUI_API int xuiTreeSelectSetOnChangeOwned(xui_widget w, xui_choice_change_proc proc, void* user,
	const xui_callback_owner_t* owner)
{
	return choiceCallback((choice_base*)get(w), proc, user, owner);
}

XUI_API int xuiTreeSelectSetOnChange(xui_widget w, xui_choice_change_proc proc, void* user)
{
	return xuiTreeSelectSetOnChangeOwned(w, proc, user, NULL);
}

XUI_API xui_widget xuiTreeSelectGetTreeView(xui_widget w)
{
	tree_select* d = get(w);
	return d ? d->popup.view : NULL;
}

XUI_API int xuiTreeSelectSetNodes(xui_widget w, const xui_tree_node_desc_t* nodes, int count)
{
	tree_select* d = get(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	int rc = choiceBegin(&d->popup.base);
	if (rc != XUI_OK) return rc;
	return choiceEnd(&d->popup.base,replace(d,nodes,count),false);
}

XUI_API int xuiTreeSelectSetFilter(xui_widget w, const char* text)
{
	tree_select* d = get(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	if (!text) text = "";
	if (!strcmp(d->filter ? d->filter : "",text)) return XUI_OK;
	int rc = choiceBegin(&d->popup.base);
	if (rc != XUI_OK) return rc;
	char* copy = xrtStrDup(text);
	if (!copy) return choiceEnd(&d->popup.base,XUI_ERROR_OUT_OF_MEMORY,false);
	xui_widget tree = d->popup.view;
	if (!d->filter || !*d->filter) {
		for (int i = 0; i < d->model.count; ++i) {
			xui_tree_node_state_t* state = &d->model.rows[i].tState;
			state->bExpanded = xuiTreeViewGetNodeExpanded(tree,state->iId);
		}
	}
	rc = project(d,&d->model,copy);
	if (rc == XUI_OK) {
		xrtFree(d->filter);
		d->filter = copy;
		rc = xuiTreeViewSetSelected(tree,d->selected);
		if (rc == XUI_OK) rc = choiceSyncInput(d->popup.input,copy);
	} else xrtFree(copy);
	return choiceEnd(&d->popup.base,rc,false);
}

XUI_API int xuiTreeSelectSetSelected(xui_widget w, int id)
{
	tree_select* d = get(w);
	return d ? selectId(d,id,false) : XUI_ERROR_INVALID_ARGUMENT;
}

XUI_API int xuiTreeSelectGetSelected(xui_widget w)
{
	tree_select* d = get(w);
	return d ? d->selected : -1;
}

XUI_API const char* xuiTreeSelectGetDisplayText(xui_widget w)
{
	tree_select* d = get(w);
	return d && d->label ? d->label : "";
}

XUI_API int xuiTreeSelectClear(xui_widget w)
{
	return xuiTreeSelectSetSelected(w,-1);
}
#endif
