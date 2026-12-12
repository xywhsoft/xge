static int xuiTextEditSetScrollImpl(xui_widget, float, float);

typedef struct text_edit_accessible_layout {
	xui_call_scope_t scope;
	xui_widget widget;
	xui_context context;
	xui_text_edit_data_t* data;
	xui_font font;
	xui_rect_t view, clip;
} text_edit_accessible_layout;

static int text_edit_accessible_end(text_edit_accessible_layout* layout, int status)
{
	xui_text_edit_data_t* data = layout->data;
	data->iCacheActivity = 0;
	if ( status == XUI_OK && !__xuiTextEditAlive(layout->context, layout->widget, data) )
		status = XUI_ERROR_INVALID_STATE;
	return xuiInternalCallScopeEndRestored(&layout->scope, status, xrtTakeError());
}

static int text_edit_accessible_begin(xui_widget widget, text_edit_accessible_layout* layout)
{
	xui_text_edit_data_t* data = __xuiTextEditGetData(widget), resolved;
	if ( !data ) return XUI_ERROR_INVALID_STATE;
	if ( data->bImeActive ) return XUI_ERROR_UNSUPPORTED;
	if ( data->iCacheActivity ) return XUI_ERROR_BUSY;
	layout->widget = widget;
	layout->context = xuiWidgetGetContext(widget);
	layout->data = data;
	int status = xuiCallScopeBegin(layout->context, &layout->scope);
	if ( status != XUI_OK ) return status;
	data->iCacheActivity = 2;
	status = __xuiTextEditUpdateScrollModel(widget, data);
	if ( status != XUI_OK || !__xuiTextEditAlive(layout->context, widget, data) )
		return text_edit_accessible_end(layout, status);
	__xuiTextEditResolve(widget, data, &resolved);
	layout->font = resolved.pFont;
	xui_rect_t world = xuiWidgetGetWorldRect(widget);
	layout->view = data->tScrollViewportRect;
	layout->view.fX += world.fX;
	layout->view.fY += world.fY;
	layout->clip = xuiInternalRectIntersect(layout->view,
		xuiInternalWidgetVisibleWorldRect(widget, world));
	return XUI_OK;
}

static const char* text_edit_accessible_read(xui_widget widget, int* bytes)
{
	xui_text_edit_data_t* data = __xuiTextEditGetData(widget);
	/* The painter can temporarily substitute the preedit buffer. */
	if ( !data || (data->bImeActive && data->sText == data->sImeDisplay) ) return NULL;
	*bytes = data->iTextLength;
	return data->sText ? data->sText : "";
}

static int text_edit_accessible_prepare_lines(xui_live_text_line_query* query)
{
	text_edit_accessible_layout layout = {0};
	int status = text_edit_accessible_begin(query->widget, &layout);
	if ( status != XUI_OK ) return status;
	status = text_edit_accessible_end(&layout, status);
	if ( status != XUI_OK ) return status;
	xui_text_edit_data_t* data = __xuiTextEditGetData(query->widget);
	if ( !data ) return XUI_ERROR_INVALID_STATE;
	return data->bLinesDirty || data->bImeActive ? XUI_ERROR_BUSY : XUI_OK;
}

static int text_edit_accessible_line_at(const xui_text_edit_data_t* data, int offset)
{
	/* A shared byte at a soft break belongs to the later line for unit moves. */
	int first = 0, last = data->iLineCount;
	while ( first < last ) {
		int mid = first + (last - first) / 2;
		if ( data->pLines[mid].iStart <= offset ) first = mid + 1;
		else last = mid;
	}
	return first ? first - 1 : 0;
}

static int text_edit_physical_boundary(const xui_text_edit_data_t* data, int physical, int after)
{
	int first = 0, last = data->iLineCount;
	while ( first < last ) {
		int mid = first + (last - first) / 2;
		int value = data->pLines[mid].iPhysicalLine;
		if ( value < physical || (after && value == physical) ) first = mid + 1;
		else last = mid;
	}
	return first;
}

static int text_edit_accessible_boundary(const xui_live_text_line_query* query,
	int offset, int dir, int* boundary)
{
	xui_text_edit_data_t* data = __xuiTextEditGetData(query->widget);
	int line = text_edit_accessible_line_at(data, offset);
	if ( query->unit == XUI_INTERNAL_TEXT_PARAGRAPH ) {
		int physical = data->pLines[line].iPhysicalLine;
		line = text_edit_physical_boundary(data, physical, dir > 0);
		if ( dir < 0 && line > 0 && offset == data->pLines[line].iStart )
			line = text_edit_physical_boundary(data, data->pLines[line - 1].iPhysicalLine, 0);
	} else if ( dir > 0 ) ++line;
	else if ( dir < 0 && line > 0 && offset == data->pLines[line].iStart ) --line;
	*boundary = line == data->iLineCount ? data->iTextLength : data->pLines[line].iStart;
	return XUI_OK;
}

static int text_edit_accessible_row(const text_edit_accessible_layout* layout, double y)
{
	return __xuiTextEditLineAtHeight(layout->data, y - layout->view.fY + layout->data->fScrollY);
}

static int text_edit_accessible_rects(xui_live_text_owner* owner, int a, int b,
	xui_rect_t* out, uint64_t capacity, uint64_t* count)
{
	xui_widget widget = xuiInternalLiveTextWidget(owner);
	xui_text_edit_data_t* data = __xuiTextEditGetData(widget);
	if ( a == b || data->bImeActive ) return XUI_OK;
	text_edit_accessible_layout layout = {0};
	int status = text_edit_accessible_begin(widget, &layout);
	if ( status != XUI_OK ) return status;
	if ( layout.font && layout.clip.fW > 0 && layout.clip.fH > 0 ) {
		int first = text_edit_accessible_row(&layout, layout.clip.fY);
		int last = text_edit_accessible_row(&layout, (double)layout.clip.fY + layout.clip.fH - 1.0);
		for ( int i = first; i <= last && data->pLines[i].iStart < b; ++i ) {
			xui_rect_t rect;
			int next = 0;
			while ( __xuiTextEditNextRangeRect(widget, data, layout.font, layout.view, i, a, b, &next, &rect) ) {
				rect = xuiInternalRectIntersect(layout.clip, rect);
				if ( rect.fW <= 0 || rect.fH <= 0 ) continue;
				if ( *count < capacity ) out[*count] = rect;
				++*count;
			}
		}
	}
	status = text_edit_accessible_end(&layout, XUI_OK);
	return status == XUI_OK && !xuiInternalLiveTextWidget(owner) ? XUI_ERROR_INVALID_STATE : status;
}

static int text_edit_accessible_visible(const text_edit_accessible_layout* layout,
	int after, int* first, int* last)
{
	const xui_rect_t clip = layout->clip, view = layout->view;
	xui_text_edit_data_t* data = layout->data;
	if ( !layout->font || clip.fW <= 0 || clip.fH <= 0 ) return 0;
	int row = text_edit_accessible_row(layout, clip.fY);
	int bottom = text_edit_accessible_row(layout, (double)clip.fY + clip.fH - 1.0);
	if ( after > data->pLines[row].iStart ) {
		int after_row = text_edit_accessible_line_at(data, after);
		if ( after_row > row ) row = after_row;
	}
	float left = clip.fX - view.fX + data->fScrollX, right = left + clip.fW;
	int found = 0;
	for ( ; row <= bottom; ++row ) {
		const xui_text_edit_line_t* line = &data->pLines[row];
		int logical_end = row < bottom ? data->pLines[row + 1].iStart : line->iEnd;
		if ( logical_end <= after ) continue;
		const xui_text_edit_paint_cache_t* bidi = __xuiTextEditBidiLine(layout->widget, data, layout->font, row);
		if ( bidi ) {
			int next = __xuiTextEditBidiDisplayOffset(bidi, after > line->iStart ? after - line->iStart : 0);
			int a, b;
			while ( xuiVisualBidiVisible(bidi->pBidi, left, right, next, &a, &b) ) {
				const int start = __xuiTextEditSourceOffset(bidi, a, false) + line->iStart;
				if ( found && start > *last ) return found;
				if ( !found ) *first = start;
				*last = b == bidi->iTextSize ? logical_end : __xuiTextEditSourceOffset(bidi, b, true) + line->iStart;
				found = 1;
				next = b;
			}
			continue;
		}
		if ( left > 0 && left >= line->fW ) continue;
		int a = left <= 0 ? line->iStart :
			__xuiTextEditOffsetOnLine(layout->widget, data, layout->font, row, left, 1, NULL);
		int b;
		if ( right >= line->fW )
			b = logical_end;
		else {
			b = __xuiTextEditOffsetOnLine(layout->widget, data, layout->font, row,
				nextafterf(right, left), 1, NULL);
			b = __xuiTextEditNextVisualCaret(data, line->iEnd, b);
		}
		if ( a < after ) a = after;
		if ( b <= a ) continue;
		if ( found && a > *last ) break;
		if ( !found ) *first = a;
		*last = b;
		found = 1;
	}
	return found;
}

static int text_edit_accessible_select(xui_live_text_owner* owner, int a, int b, unsigned affinity)
{
	xui_widget widget = xuiInternalLiveTextWidget(owner);
	xui_text_edit_data_t* data = __xuiTextEditGetData(widget);
	if ( !data || data->bImeActive || !xuiInternalAccessibilityCanAct(widget) ) return XUI_ERROR_UNSUPPORTED;
	int version = data->iChangeCount, bytes = data->iTextLength;
	int status = xuiWidgetPerformAccessibleSelection(widget, 1, a, b);
	if ( status != XUI_OK || !affinity || a != b ||
	     !xuiInternalLiveTextWidget(owner) || data->iChangeCount != version ||
	     data->iTextLength != bytes || data->iSelectStart != a || data->iSelectEnd != b ) return status;
	text_edit_accessible_layout layout = {0};
	status = text_edit_accessible_begin(widget, &layout);
	if ( status != XUI_OK ) return status;
	int row = text_edit_accessible_line_at(data, a);
	bool at_wrap_start = (affinity & XUI_LIVE_TEXT_AFFINITY_WRAP) && row > 0 &&
		data->pLines[row].iStart == a && data->pLines[row - 1].iEnd == a;
	bool trailing = (affinity & XUI_LIVE_TEXT_AFFINITY_BIDI_TRAILING) != 0;
	if ( data->bCaretAtWrapStart != at_wrap_start || data->bCaretTrailing != trailing ) {
		data->bCaretAtWrapStart = at_wrap_start;
		data->bCaretTrailing = trailing;
		status = __xuiTextEditSyncCursor(widget, data);
	}
	return text_edit_accessible_end(&layout, status);
}

static float text_edit_accessible_scroll_x(const text_edit_accessible_layout* layout,
	int row, int a, int b, int align_top, unsigned affinity)
{
	xui_text_edit_data_t* data = layout->data;
	const xui_text_edit_line_t* line = &data->pLines[row];
	const float left = layout->clip.fX - layout->view.fX, width = layout->clip.fW;
	const float scroll = data->fScrollX;
	if ( a != b && a < line->iEnd && b > line->iStart ) {
		const xui_text_edit_paint_cache_t* bidi = __xuiTextEditBidiLine(layout->widget, data, layout->font, row);
		int next = 0;
		double first, last, x, y;
		if ( bidi && __xuiTextEditBidiNextSpan(bidi, a - line->iStart, b - line->iStart, &next, &first, &last) ) {
			while ( __xuiTextEditBidiNextSpan(bidi, a - line->iStart, b - line->iStart, &next, &x, &y) )
				last = y;
			/* Reveal the selected spans on the aligned row. If they cannot all fit,
			 * use the corresponding visual edge, as in single-line Input. */
			if ( last - first > width ) return (float)(align_top ? first - left : last - left - width);
			if ( first < scroll + left ) return (float)(first - left);
			if ( last > scroll + left + width ) return (float)(last - left - width);
			return scroll;
		}
	}
	const int offset = align_top ? a : b;
	float x = a == b ? __xuiTextEditCaretAdvance(layout->widget, data, layout->font, row, offset,
		(affinity & XUI_LIVE_TEXT_AFFINITY_BIDI_TRAILING) != 0) :
		__xuiTextEditMeasureRange(layout->widget, data, layout->font, line->iStart, offset).fX;
	if ( x < scroll + left ) return x - left;
	if ( x >= scroll + left + width ) return x - left - width + 1;
	return scroll;
}

static int text_edit_accessible_scroll(xui_live_text_owner* owner, int a, int b,
	unsigned affinity, int align_top)
{
	xui_widget widget = xuiInternalLiveTextWidget(owner);
	if ( !xuiInternalAccessibilityCanAct(widget) ) return XUI_ERROR_UNSUPPORTED;
	text_edit_accessible_layout layout = {0};
	int status = text_edit_accessible_begin(widget, &layout);
	if ( status != XUI_OK ) return status;
	xui_text_edit_data_t* data = layout.data;
	if ( layout.clip.fW > 0 && layout.clip.fH > 0 ) {
		int offset = align_top ? a : b;
		bool at_wrap_start = (affinity & XUI_LIVE_TEXT_AFFINITY_WRAP) != 0;
		int row = (a == b ? at_wrap_start : align_top) ? text_edit_accessible_line_at(data, offset) :
			__xuiTextEditFindLineForPos(data, offset);
		const xui_text_edit_line_t* line = &data->pLines[row];
		float top = layout.clip.fY - layout.view.fY;
		float y = align_top ? line->fY - top : line->fY + data->fLineHeight - top - layout.clip.fH;
		float scroll_x = text_edit_accessible_scroll_x(&layout, row, a, b, align_top, affinity);
		if ( __xuiTextEditAlive(layout.context, widget, data) )
			status = xuiTextEditSetScrollImpl(widget, scroll_x, y);
	}
	return text_edit_accessible_end(&layout, status);
}

static const xui_live_text_source text_edit_accessible_source = {
	.read = text_edit_accessible_read, .rects = text_edit_accessible_rects,
	.prepareLines = text_edit_accessible_prepare_lines, .lineBoundary = text_edit_accessible_boundary,
	.selectAffinity = text_edit_accessible_select, .scrollAffinity = text_edit_accessible_scroll
};

static int __xuiTextEditCreateAccessibleText(xui_widget widget, uint64_t id,
	const xui_internal_accessible_text_request* request, xui_internal_accessible_text_range** out)
{
	xui_text_edit_data_t* data = __xuiTextEditGetData(widget);
	int a = 0, b;
	unsigned affinity = 0;
	if ( id != 1 ) return XUI_ERROR_UNSUPPORTED;
	if ( !text_edit_accessible_read(widget, &b) ) return XUI_ERROR_INVALID_STATE;
	switch ( request->kind ) {
	case XUI_INTERNAL_TEXT_DOCUMENT: break;
	case XUI_INTERNAL_TEXT_SELECTION: __xuiTextEditSelectionRange(data, &a, &b); break;
	case XUI_INTERNAL_TEXT_CARET:
		a = b = data->iCursor;
		if ( data->bCaretAtWrapStart ) affinity |= XUI_LIVE_TEXT_AFFINITY_WRAP;
		if ( data->bCaretTrailing ) affinity |= XUI_LIVE_TEXT_AFFINITY_BIDI_TRAILING;
		break;
	case XUI_INTERNAL_TEXT_POINT:
	case XUI_INTERNAL_TEXT_VISIBLE:
	case XUI_INTERNAL_TEXT_VISIBLE_NEXT: {
		bool point = request->kind == XUI_INTERNAL_TEXT_POINT;
		bool further = request->kind == XUI_INTERNAL_TEXT_VISIBLE_NEXT;
		if ( point && (!isfinite(request->x) || !isfinite(request->y)) ) return XUI_ERROR_INVALID_ARGUMENT;
		if ( further && request->child >= (uint64_t)data->iTextLength ) return XUI_ERROR_NOT_FOUND;
		a = b = 0;
		if ( data->bImeActive && !point ) {
			if ( further ) return XUI_ERROR_NOT_FOUND;
			break;
		}
		text_edit_accessible_layout layout = {0};
		int status = text_edit_accessible_begin(widget, &layout);
		if ( status != XUI_OK ) return status;
		if ( point && layout.clip.fW > 0 && layout.clip.fH > 0 ) {
			const xui_rect_t clip = layout.clip;
			double x = fmax(clip.fX, fmin((double)clip.fX + clip.fW, request->x));
			double y = fmax(clip.fY, fmin((double)clip.fY + clip.fH - 1.0, request->y));
			int row = text_edit_accessible_row(&layout, y);
			bool trailing = false;
			a = b = __xuiTextEditOffsetOnLine(widget, data, layout.font, row,
				(float)(x - layout.view.fX) + data->fScrollX, 0, &trailing);
			if ( row > 0 && data->pLines[row].iStart == a && data->pLines[row - 1].iEnd == a )
				affinity |= XUI_LIVE_TEXT_AFFINITY_WRAP;
			if ( trailing ) affinity |= XUI_LIVE_TEXT_AFFINITY_BIDI_TRAILING;
		} else if ( !point ) {
			int found = text_edit_accessible_visible(&layout, further ? (int)request->child : 0, &a, &b);
			if ( further && !found ) status = XUI_ERROR_NOT_FOUND;
		}
		status = text_edit_accessible_end(&layout, status);
		if ( status != XUI_OK ) return status;
		if ( !text_edit_accessible_read(widget, &(int){0}) ) return XUI_ERROR_INVALID_STATE;
		break;
	}
	default: return XUI_ERROR_INVALID_ARGUMENT;
	}
	return xuiInternalLiveTextCreateWithAffinity(&data->pAccessibleText, widget, &text_edit_accessible_source,
		a, b, request->kind, affinity, out);
}
