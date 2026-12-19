#include "xui_config.h"
#if XUI_ENABLE_DIFF_VIEW
#include "xui_choice.h"
#include "xui_diff_model.inl"

typedef struct diff_view {
	choice_base base;
	diff_model model;
	xui_widget list;
	char* title[2];
	uint32_t fill[2], ink[2];
	float offset, digits;
	xui_widget_event_proc nextKey;
	void* keyUser;
} diff_view;

static int init(xui_widget, void*, const void*, void*);
static diff_view* get(xui_widget w) { return xuiLeafData(w,init); }

static const char* rowText(xui_widget list, int index, void* user)
{
	(void)list;
	diff_view* d = user;
	if (index < 0 || index >= d->model.rows.count) return "";
	xui_diff_row_t* r = d->model.rows.data+index;
	return r->sRight ? r->sRight : r->sLeft;
}

static int publish(diff_view* d, diff_model* next)
{
	diff_model old = d->model;
	d->model = *next;
	int rc = xuiInternalListViewSetVirtualItemsResetSelection(d->list,next->rows.count,rowText,d);
	if (rc != XUI_OK) {
		d->model = old;
		return rc;
	}
	if (old.left.bytes == next->left.bytes) old.left = (diff_doc){0};
	if (old.right.bytes == next->right.bytes) old.right = (diff_doc){0};
	if (old.mates == next->mates) old.mates = NULL;
	freeModel(&old);
	d->digits = 30;
	for (int n = d->model.left.count > d->model.right.count ? d->model.left.count : d->model.right.count;
	     n >= 100; n /= 10) d->digits += 10;
	d->offset = 0;
	(void)xuiListViewSetScroll(d->list,0);
	return XUI_OK;
}

/* Keep the published buffers intact until the list accepts the new rows. */
static int rebuild(diff_view* d, const char* left, const char* right, int mode, bool ignore, bool replace)
{
	diff_model next = {.ignore=ignore};
	int rc = XUI_OK;
	bool match = replace || ignore != d->model.ignore;
	if (replace) {
		rc = splitText(&next.left,left);
		if (rc == XUI_OK) rc = splitText(&next.right,right);
	} else {
		next.left = d->model.left;
		next.right = d->model.right;
	}
	if (rc == XUI_OK && match) rc = matchLines(&next);
	if (!match) {
		next.coarse = d->model.coarse;
		next.mates = d->model.mates;
	}
	if (rc == XUI_OK) rc = projectRows(&next.rows,&next,mode);
	if (rc == XUI_OK) rc = publish(d,&next);
	if (rc != XUI_OK) {
		if (replace) freeModel(&next);
		else {
			if (match) xrtFree(next.mates);
			freeRows(&next.rows);
		}
	}
	return rc;
}

static int drawLine(diff_view* d, xui_draw_context draw, xui_rect_t box, const char* text,
	int start, int end, uint32_t color, uint32_t highlight)
{
	if (!text || !*text || box.fW <= 0) return XUI_OK;
	xui_font font = xuiLeafFont(d->base.widget,d->base.font);
	if (!font) return XUI_OK;
	xui_rect_t old;
	int clipped;
	int rc = xuiInternalDrawClipGet(draw,&old,&clipped);
	if (rc != XUI_OK) return rc;
	xui_rect_t clip = clipped ? xuiInternalRectIntersect(old,box) : box;
	if (clip.fW <= 0 || clip.fH <= 0) return XUI_OK;
	rc = xuiInternalDrawClipSet(draw,clip);
	if (rc != XUI_OK) return rc;
	box.fX -= d->offset;
	box.fW += d->offset;
	xui_text_item_t item = xuiLeafText(font,text);
	xui_text_paint_span_t span = {sizeof(span),start,end,highlight};
	rc = xuiInternalDrawTextSpans(draw,&item,box,color,XUI_TEXT_ALIGN_LEFT|XUI_TEXT_ALIGN_MIDDLE|XUI_TEXT_CLIP,
		end > start ? &span : NULL,end > start);
	int restore = clipped ? xuiInternalDrawClipSet(draw,old) : xuiInternalDrawClipClear(draw);
	return rc != XUI_OK ? rc : restore;
}

static int pane(diff_view* d, xui_draw_context draw, xui_rect_t box, const xui_diff_row_t* r, int side, int state)
{
	if (box.fW <= 0) return XUI_OK;
	bool unified = d->model.rows.mode == XUI_DIFF_UNIFIED;
	xui_choice_colors_t c = d->base.colors;
	const char* text = side ? r->sRight : r->sLeft;
	bool change = r->iKind != XUI_DIFF_EQUAL && text;
	bool disabled = (state & XUI_LIST_ITEM_DISABLED) != 0;
	uint32_t bg = change ? d->fill[side] : !text ? c.iHover :
		(state & XUI_LIST_ITEM_SELECTED) ? c.iSelected : (state & XUI_LIST_ITEM_HOVER) ? c.iHover : c.iBackground;
	uint32_t ink = disabled ? c.iMuted : d->ink[side];
	int rc = xuiInternalDrawRectFill(draw,box,bg);
	if (rc == XUI_OK && side && !unified)
		rc = xuiInternalDrawRectFill(draw,(xui_rect_t){box.fX,box.fY,1,box.fH},c.iBorder);
	if (rc == XUI_OK && (state & XUI_LIST_ITEM_SELECTED))
		rc = xuiInternalDrawRectFill(draw,(xui_rect_t){box.fX,box.fY,fminf(3,box.fW),box.fH},c.iAccent);
	for (int i = unified ? 0 : side; i <= (unified ? 1 : side) && rc == XUI_OK; ++i) {
		int number = i ? r->iRightLine : r->iLeftLine;
		float width = fminf(box.fW,d->digits);
		if (number) {
			char line[16];
			snprintf(line,sizeof(line),"%d",number);
			rc = choiceText(&d->base,draw,line,(xui_rect_t){box.fX,box.fY,width,box.fH},c.iMuted,XUI_TEXT_ALIGN_RIGHT);
		}
		box.fX += width; box.fW -= width;
	}
	if (rc == XUI_OK && change)
		rc = choiceText(&d->base,draw,side ? "+" : "-",(xui_rect_t){box.fX,box.fY,fminf(24,box.fW),box.fH},
			ink,XUI_TEXT_ALIGN_CENTER);
	box.fX += 24; box.fW -= 30;
	if (rc != XUI_OK) return rc;
	return drawLine(d,draw,box,text,side ? r->iRightStart : r->iLeftStart,side ? r->iRightEnd : r->iLeftEnd,
		disabled ? c.iMuted : c.iText,ink);
}

static int render(xui_widget list, int index, xui_draw_context draw, xui_rect_t box, int state, void* user)
{
	(void)list;
	diff_view* d = user;
	diff_rows* rows = &d->model.rows;
	if (index < 0 || index >= rows->count) return XUI_ERROR_INVALID_ARGUMENT;
	xui_diff_row_t* r = rows->data+index;
	int rc;
	if (rows->mode == XUI_DIFF_UNIFIED) rc = pane(d,draw,box,r,r->sRight != NULL,state);
	else {
		float width = floorf(box.fW * .5f);
		rc = pane(d,draw,(xui_rect_t){box.fX,box.fY,width,box.fH},r,0,state);
		box.fX += width; box.fW -= width;
		if (rc == XUI_OK) rc = pane(d,draw,box,r,1,state);
	}
	return rc == XUI_OK ? 1 : rc;
}

static int measure(xui_widget w, xui_vec2_t limit, xui_vec2_t* size, void* user)
{
	(void)w; (void)user;
	return xuiLeafMeasure(limit,size,640,320);
}

static int layout(xui_widget w, xui_rect_t r, void* user)
{
	(void)user;
	float h = fminf(32,r.fH*.3f);
	r.fY += h; r.fH -= h;
	return xuiLayoutArrangeChild(w,get(w)->list,r);
}

static int paint(xui_widget w, xui_draw_context draw, uint32_t state, void* user)
{
	(void)state; (void)user;
	diff_view* d = get(w);
	xui_rect_t r = xuiWidgetGetContentRect(w);
	r.fH = fminf(32,r.fH*.3f);
	if (r.fH <= 0 || r.fW <= 0) return XUI_OK;
	int rc = xuiInternalDrawRectFill(draw,r,d->base.colors.iHover);
	float width = xuiListViewGetViewportRect(d->list).fW;
	float mid = floorf((width > 0 ? width : r.fW)/2);
	for (int i = 0; i < 2 && rc == XUI_OK; ++i) {
		xui_rect_t box = {r.fX+i*mid+10,r.fY,mid-18,r.fH};
		rc = choiceText(&d->base,draw,d->title[i],box,d->ink[i],XUI_TEXT_ALIGN_LEFT);
	}
	return rc;
}

static void selected(xui_widget list, int index, void* user)
{
	(void)list; (void)index;
	diff_view* d = user;
	if (choiceBegin(&d->base) == XUI_OK) (void)choiceEnd(&d->base,XUI_OK,true);
}

static int jump(diff_view* d, int h, bool notify)
{
	if (h < 0 || h >= d->model.rows.changes) return XUI_ERROR_NOT_FOUND;
	int rc = choiceBegin(&d->base);
	if (rc != XUI_OK) return rc;
	int row = d->model.rows.hunks[h].iFirstRow;
	bool changed = xuiListViewGetSelected(d->list) != row;
	rc = xuiListViewSetSelected(d->list,row);
	if (rc == XUI_OK) rc = xuiListViewEnsureVisible(d->list,row);
	return choiceEnd(&d->base,rc,notify && changed);
}

static int navigate(diff_view* d, bool prev, bool notify)
{
	int row = xuiListViewGetSelected(d->list);
	diff_rows* r = &d->model.rows;
	if (!r->changes) return XUI_ERROR_NOT_FOUND;
	int h = row < 0 ? -1 : r->data[row].iHunk;
	if (h >= 0) h += prev ? -1 : 1;
	else {
		int lo = 0, hi = r->changes;
		while (lo < hi) {
			int mid = lo + (hi-lo)/2;
			if (r->hunks[mid].iFirstRow < row) lo = mid+1;
			else hi = mid;
		}
		h = lo - prev;
	}
	if (h < 0) h = r->changes-1;
	else if (h >= r->changes) h = 0;
	return jump(d,h,notify);
}

static int keyDown(xui_widget view, const xui_event_t* e, void* user)
{
	diff_view* d = user;
	if (e->iPhase == XUI_EVENT_PHASE_TARGET) {
		if (e->iKey == XUI_KEY_F7) {
			(void)navigate(d,(e->iModifiers & XUI_MOD_SHIFT) != 0,true);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if (e->iKey == XUI_KEY_LEFT || e->iKey == XUI_KEY_RIGHT ||
			(e->iKey == XUI_KEY_HOME && !(e->iModifiers & XUI_MOD_CTRL))) {
			float x = e->iKey == XUI_KEY_HOME ? 0 : d->offset + (e->iKey == XUI_KEY_LEFT ? -32 : 32);
			(void)xuiDiffViewSetHorizontalOffset(d->base.widget,fmaxf(0,x));
			return XUI_EVENT_DISPATCH_STOP;
		}
	}
	return d->nextKey ? d->nextKey(view,e,d->keyUser) : XUI_OK;
}

static void destroy(xui_widget w, void* data, void* user)
{
	(void)w; (void)user;
	diff_view* d = data;
	freeModel(&d->model);
	xrtFree(d->title[0]);
	xrtFree(d->title[1]);
	d->title[0] = d->title[1] = NULL;
}

static int init(xui_widget w, void* data, const void* desc, void* user)
{
	(void)user;
	diff_view* d = data;
	const xui_diff_view_desc_t empty = {0};
	const xui_diff_view_desc_t* a = desc ? desc : &empty;
	if (a->iSize && a->iSize < sizeof(*a)) return XUI_ERROR_INVALID_ARGUMENT;
	int rc = choiceInit(&d->base,w,a->pFont,a->tColors,a->fLineHeight,0);
	if (rc != XUI_OK) return rc;
	d->title[0] = xrtStrDup(a->sLeftTitle ? a->sLeftTitle : "Original");
	d->title[1] = xrtStrDup(a->sRightTitle ? a->sRightTitle : "Modified");
	if (!d->title[0] || !d->title[1]) rc = XUI_ERROR_OUT_OF_MEMORY;
	d->fill[0] = a->iDeleteBackground ? a->iDeleteBackground : 0xffebecff;
	d->fill[1] = a->iInsertBackground ? a->iInsertBackground : 0xe1f8eeff;
	d->ink[0] = a->iDeleteText ? a->iDeleteText : 0xb82644ff;
	d->ink[1] = a->iInsertText ? a->iInsertText : 0x047454ff;
	xui_choice_colors_t c = d->base.colors;
	xui_list_view_desc_t cfg = {.iSize=sizeof(cfg),.iSelected=-1,.pFont=a->pFont,.fItemHeight=d->base.row,
		.iBackgroundColor=c.iBackground,.iRowColor=c.iBackground,.iTextColor=c.iText,
		.iTrackColor=c.iBackground,.iThumbColor=c.iBorder,.iBorderColor=c.iBorder};
	if (rc == XUI_OK) rc = xuiInternalListViewCreatePart(w,&d->list,&cfg);
	if (rc == XUI_OK) rc = choiceInsert(&d->base,w,d->list);
	if (rc == XUI_OK) rc = xuiListViewSetMetrics(d->list,d->base.row,0,0);
	if (rc == XUI_OK) rc = xuiListViewSetItemRenderer(d->list,render,d);
	if (rc == XUI_OK) rc = xuiListViewSetSelect(d->list,selected,d);
	if (rc == XUI_OK) rc = xuiWidgetGetEventHandler(d->list,XUI_EVENT_KEY_DOWN,&d->nextKey,&d->keyUser);
	if (rc == XUI_OK) rc = xuiWidgetSetEventHandler(d->list,XUI_EVENT_KEY_DOWN,keyDown,d);
	if (rc == XUI_OK) rc = rebuild(d,a->sLeft,a->sRight,a->iMode,a->bIgnoreWhitespace != 0,true);
	if (rc != XUI_OK) {
		choiceDrop(&d->base,d->list);
		destroy(w,d,NULL);
	}
	return rc;
}

XUI_API xui_widget_type xuiDiffViewGetType(xui_context ctx)
{
	static const xui_internal_accessibility_adapter_t adapter = {.getNode=choiceGroup};
	static const size_t font = offsetof(diff_view,base.font);
	return xuiLeafType(ctx,(xui_widget_type_desc_t){.sName="diff_view",.iTypeDataSize=sizeof(diff_view),
		.onInit=init,.onDestroy=destroy,.onContentMeasure=measure,.onLayoutChildren=layout,
		.onCacheRender=paint},&adapter,&font);
}

XUI_API int xuiDiffViewCreate(xui_context ctx, xui_widget* out, const xui_diff_view_desc_t* desc)
{
	if (!out) return XUI_ERROR_INVALID_ARGUMENT;
	*out = NULL;
	xui_widget_type type = xuiDiffViewGetType(ctx);
	return type ? xuiWidgetCreateTyped(ctx, type, out, desc) : XUI_ERROR_INVALID_ARGUMENT;
}

XUI_API xui_widget xuiDiffViewGetListView(xui_widget w)
{
	diff_view* d = get(w);
	return d ? d->list : NULL;
}

XUI_API int xuiDiffViewSetTexts(xui_widget w, const char* left, const char* right)
{
	diff_view* d = get(w);
	if (!d) return XUI_ERROR_INVALID_ARGUMENT;
	int rc = choiceBegin(&d->base);
	if (rc != XUI_OK) return rc;
	rc = rebuild(d,left,right,d->model.rows.mode,d->model.ignore,true);
	return choiceEnd(&d->base,rc,false);
}

static int configure(diff_view* d, int mode, bool ignore)
{
	if (mode != XUI_DIFF_SIDE_BY_SIDE && mode != XUI_DIFF_UNIFIED) return XUI_ERROR_INVALID_ARGUMENT;
	if (d->model.rows.mode == mode && d->model.ignore == ignore) return XUI_OK;
	int rc = choiceBegin(&d->base);
	if (rc != XUI_OK) return rc;
	int h = xuiDiffViewGetCurrentHunk(d->base.widget);
	rc = rebuild(d,NULL,NULL,mode,ignore,false);
	if (rc == XUI_OK && h >= 0 && h < d->model.rows.changes) {
		int row = d->model.rows.hunks[h].iFirstRow;
		rc = xuiListViewSetSelected(d->list,row);
		if (rc == XUI_OK) rc = xuiListViewEnsureVisible(d->list,row);
	}
	return choiceEnd(&d->base,rc,false);
}

XUI_API int xuiDiffViewSetMode(xui_widget w, int mode)
{
	diff_view* d = get(w);
	return d ? configure(d,mode,d->model.ignore) : XUI_ERROR_INVALID_ARGUMENT;
}

XUI_API int xuiDiffViewSetIgnoreWhitespace(xui_widget w, int ignore)
{
	diff_view* d = get(w);
	return d ? configure(d,d->model.rows.mode,ignore != 0) : XUI_ERROR_INVALID_ARGUMENT;
}

XUI_API int xuiDiffViewGetMode(xui_widget w)
{
	diff_view* d = get(w);
	return d ? d->model.rows.mode : 0;
}

XUI_API int xuiDiffViewGetIgnoreWhitespace(xui_widget w)
{
	diff_view* d = get(w);
	return d ? d->model.ignore : 0;
}

XUI_API int xuiDiffViewGetRowCount(xui_widget w)
{
	diff_view* d = get(w);
	return d ? d->model.rows.count : 0;
}

XUI_API int xuiDiffViewGetHunkCount(xui_widget w)
{
	diff_view* d = get(w);
	return d ? d->model.rows.changes : 0;
}

XUI_API int xuiDiffViewIsCoarse(xui_widget w)
{
	diff_view* d = get(w);
	return d ? d->model.coarse : 0;
}

XUI_API float xuiDiffViewGetHorizontalOffset(xui_widget w)
{
	diff_view* d = get(w);
	return d ? d->offset : 0;
}

XUI_API int xuiDiffViewGetRow(xui_widget w, int index, xui_diff_row_t* row)
{
	diff_view* d = get(w);
	if (!d || !row) return XUI_ERROR_INVALID_ARGUMENT;
	if (index < 0 || index >= d->model.rows.count) return XUI_ERROR_NOT_FOUND;
	*row = d->model.rows.data[index];
	return XUI_OK;
}

XUI_API int xuiDiffViewGetHunk(xui_widget w, int index, xui_diff_hunk_t* hunk)
{
	diff_view* d = get(w);
	if (!d || !hunk) return XUI_ERROR_INVALID_ARGUMENT;
	if (index < 0 || index >= d->model.rows.changes) return XUI_ERROR_NOT_FOUND;
	*hunk = d->model.rows.hunks[index];
	return XUI_OK;
}

XUI_API int xuiDiffViewGetSelectedRow(xui_widget w)
{
	diff_view* d = get(w);
	return d ? xuiListViewGetSelected(d->list) : -1;
}

XUI_API int xuiDiffViewGetCurrentHunk(xui_widget w)
{
	xui_diff_row_t row;
	return xuiDiffViewGetRow(w,xuiDiffViewGetSelectedRow(w),&row) == XUI_OK ? row.iHunk : -1;
}

XUI_API int xuiDiffViewGoToHunk(xui_widget w, int index)
{
	diff_view* d = get(w);
	return d ? jump(d,index,false) : XUI_ERROR_INVALID_ARGUMENT;
}

XUI_API int xuiDiffViewNextHunk(xui_widget w, int prev)
{
	diff_view* d = get(w);
	return d ? navigate(d,prev != 0,false) : XUI_ERROR_INVALID_ARGUMENT;
}

XUI_API int xuiDiffViewSetHorizontalOffset(xui_widget w, float x)
{
	diff_view* d = get(w);
	if (!d || !isfinite(x) || x < 0 || x > XUI_LAYOUT_UNBOUNDED) return XUI_ERROR_INVALID_ARGUMENT;
	if (d->offset == x) return XUI_OK;
	d->offset = x;
	return xuiLeafDirty(xuiListViewGetViewportWidget(d->list));
}

XUI_API int xuiDiffViewSetOnChangeOwned(xui_widget w, xui_choice_change_proc proc, void* user,
	const xui_callback_owner_t* owner)
{
	return choiceCallback((choice_base*)get(w), proc, user, owner);
}

XUI_API int xuiDiffViewSetOnChange(xui_widget w, xui_choice_change_proc proc, void* user)
{
	return xuiDiffViewSetOnChangeOwned(w, proc, user, NULL);
}
#endif
