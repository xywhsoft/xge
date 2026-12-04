typedef struct code_access_layout {
	xui_call_scope_t scope;
	xui_widget widget;
	xui_context context;
	xui_code_edit_data_t* data;
	xui_proxy proxy;
	xui_font font;
	xui_rect_t body, clip;
	float line_height, column_width;
} code_access_layout;

typedef struct code_access_row {
	xui_code_edit_line_layout_t* layout;
	const xui_visual_bidi_line* wrap;
	const char* text;
	int start, end, line_start, line_end, logical_end;
	float x, y;
} code_access_row;

static int __xuiCodeEditGetOffsetRectImpl(xui_widget, int, const xui_code_selection_t*, xui_rect_t*);

static int code_access_end_scope(xui_widget widget, xui_code_edit_data_t* data,
	xui_call_scope_t* scope, int status)
{
	data->iCacheActivity = 0;
	if ( status == XUI_OK && !__xuiCodeEditAlive(scope->pContext, widget, data) )
		status = XUI_ERROR_INVALID_STATE;
	return xuiInternalCallScopeEndRestored(scope, status, xrtTakeError());
}

static int code_access_end(code_access_layout* layout, int status)
{
	return code_access_end_scope(layout->widget, layout->data, &layout->scope, status);
}

static int code_access_begin_scope(xui_widget widget, xui_code_edit_data_t* data,
	xui_call_scope_t* scope, bool measure)
{
	if ( !data ) return XUI_ERROR_INVALID_STATE;
	if ( measure && data->bImeComposing ) return XUI_ERROR_UNSUPPORTED;
	if ( data->iCacheActivity || data->bProducingLineLayout ) return XUI_ERROR_BUSY;
	int status = xuiCallScopeBegin(widget->pContext, scope);
	if ( status != XUI_OK ) return status;
	data->iCacheActivity = 2;
	if ( measure ) status = __xuiCodeEditUpdateScrollModel(widget, data);
	if ( status != XUI_OK || !__xuiCodeEditAlive(scope->pContext, widget, data) )
		return code_access_end_scope(widget, data, scope, status);
	return XUI_OK;
}

static int code_access_begin(xui_widget widget, code_access_layout* layout)
{
	xui_code_edit_data_t* data = __xuiCodeEditGetData(widget);
	int status = code_access_begin_scope(widget, data, &layout->scope, true);
	if ( status != XUI_OK ) return status;
	layout->widget = widget;
	layout->context = widget->pContext;
	layout->data = data;
	layout->proxy = xuiInternalContextGetProxy(layout->context);
	layout->font = __xuiCodeEditResolveFont(widget, data);
	layout->line_height = __xuiCodeEditLineHeight(widget, data);
	layout->column_width = __xuiCodeEditColumnWidth(widget, data);
	layout->body = __xuiCodeEditToWorldRect(widget, data->tScrollViewportRect);
	float margin = 0.0f;
	(void)xuiCodeMarginModelGetTotalWidth(data->pMargins, &margin);
	layout->body.fX += margin;
	layout->body.fW = fmaxf(0.0f, layout->body.fW - margin);
	layout->clip = xuiInternalRectIntersect(layout->body,
		xuiInternalWidgetVisibleWorldRect(widget, xuiWidgetGetWorldRect(widget)));
	return XUI_OK;
}

static int code_access_row_at(const code_access_layout* layout, float y)
{
	float row = (y - layout->body.fY - 4.0f + layout->data->fScrollY) / layout->line_height;
	int count = __xuiCodeEditVisibleLineCount(layout->data);
	return (int)fmaxf(0.0f, fminf(row, (float)(count - 1)));
}

static int code_access_get_row(const code_access_layout* layout, int visual_row, code_access_row* row)
{
	xui_code_edit_data_t* data = layout->data;
	if ( __xuiCodeEditVisibleRowIsInlineCompletion(data, visual_row) ) return XUI_ERROR_NOT_FOUND;
	int line, wrap_row;
	float base_x;
	int status = __xuiCodeEditWrapVisualSegment(layout->widget, data, visual_row,
		&line, &wrap_row, &row->start, &row->end, &base_x, &row->layout);
	if ( status != XUI_OK ) return status;
	status = xuiCodeDocumentGetLineRange(data->pDocument, line, &row->line_start, &row->line_end);
	if ( status != XUI_OK ) return status;
	status = __xuiCodeEditReadRange(data, row->line_start, row->line_end, &row->text);
	if ( status != XUI_OK ) return status;
	if ( !row->layout ) row->layout = __xuiCodeEditLineLayoutEnsure(layout->proxy, layout->font, data,
		row->text, row->line_end - row->line_start, layout->column_width);
	if ( !row->layout ) return XUI_ERROR_OUT_OF_MEMORY;
	row->wrap = __xuiCodeEditWrapBidi(row->layout, wrap_row);
	if ( row->wrap ) base_x = 0.0f;
	row->x = layout->body.fX + 4.0f - data->fScrollX - base_x;
	row->y = layout->body.fY + 4.0f + (float)visual_row * layout->line_height - data->fScrollY;
	row->logical_end = row->end;
	if ( row->end == row->line_end && line + 1 < xuiCodeDocumentGetLineCount(data->pDocument) )
		(void)xuiCodeDocumentGetLineRange(data->pDocument, line + 1, &row->logical_end, NULL);
	return XUI_OK;
}

static float code_access_offset_x(const code_access_row* row, int offset)
{
	return xuiInternalSnapPixel(row->x + __xuiCodeEditLineLayoutOffsetX(row->layout, offset - row->line_start));
}

static int code_access_clip_offset(const code_access_row* row, float x, bool end)
{
	int offset = __xuiCodeEditLineLayoutOffsetFromX(row->layout, x - row->x);
	int bytes = row->line_end - row->line_start;
	float stop = code_access_offset_x(row, row->line_start + offset);
	if ( end && stop < x ) offset = xuiInternalTextGraphemeNext(row->text, bytes, offset);
	if ( !end && stop > x ) offset = xuiInternalTextGraphemePrev(row->text, bytes, offset);
	offset += row->line_start;
	return offset < row->start ? row->start : (offset > row->end ? row->end : offset);
}

static bool code_access_add_visible(int a, int b, int after, int* first, int* last)
{
	if ( a < after ) a = after;
	if ( a >= b ) return true;
	if ( *last && a > *last ) return false;
	if ( !*last ) *first = a;
	*last = b;
	return true;
}

static bool code_access_visible_bidi(const code_access_row* row, xui_rect_t clip, int after, int* first, int* last)
{
	if ( row->wrap ) {
		int cursor = after > row->start ? after - row->start : 0, a, b;
		while ( xuiVisualBidiVisible(row->wrap, clip.fX - row->x, clip.fX + clip.fW - row->x, cursor, &a, &b) ) {
			if ( !code_access_add_visible(row->start + a, row->start + b, after, first, last) ) return false;
			cursor = b;
		}
		float x = xuiInternalSnapPixel(row->x + (float)xuiVisualBidiCaretX(row->wrap, row->end - row->start, true));
		return x < clip.fX || x >= clip.fX + clip.fW ||
			code_access_add_visible(row->end, row->logical_end, after, first, last);
	}
	const xui_code_edit_line_layout_t* layout = row->layout;
	int next = row->line_start;
	for ( int i = 0; i <= layout->iSegmentCount; ++i ) {
		const xui_code_edit_text_segment_t* part = i < layout->iSegmentCount ? &layout->pSegments[i] : NULL;
		int begin = part ? row->line_start + part->iStart : row->end;
		if ( next < begin ) {
			int a = code_access_clip_offset(row, clip.fX, false);
			int b = code_access_clip_offset(row, clip.fX + clip.fW, true);
			if ( !code_access_add_visible(a > next ? a : next, b < begin ? b : begin, after, first, last) )
				return false;
		}
		if ( !part ) break;
		next = row->line_start + part->iEnd;
		if ( part->pBidi ) {
			double x = row->x + part->fX;
			int cursor = after > begin ? after - begin : 0, a, b;
			while ( xuiVisualBidiVisible(part->pBidi, clip.fX - x, clip.fX + clip.fW - x, cursor, &a, &b) ) {
				if ( !code_access_add_visible(begin + a, begin + b, after, first, last) ) return false;
				cursor = b;
			}
		} else {
			int a = code_access_clip_offset(row, clip.fX, false);
			int b = code_access_clip_offset(row, clip.fX + clip.fW, true);
			if ( !code_access_add_visible(a > begin ? a : begin, b < next ? b : next, after, first, last) )
				return false;
		}
	}
	float end = code_access_offset_x(row, row->end);
	return end < clip.fX || end >= clip.fX + clip.fW ||
		code_access_add_visible(row->end, row->logical_end, after, first, last);
}

/* One pass over the painted rows. Adjacent visible spans coalesce, but a
 * fold or horizontal clipping must not make hidden bytes look visible. */
static int code_access_scan(const code_access_layout* layout, int first, int last,
	int* visible_first, int* visible_last, xui_rect_t* rects, uint64_t capacity, uint64_t* count)
{
	const xui_rect_t clip = layout->clip;
	if ( clip.fW <= 0.0f || clip.fH <= 0.0f ) return XUI_OK;
	int row_index = code_access_row_at(layout, clip.fY);
	int bottom = code_access_row_at(layout, nextafterf(clip.fY + clip.fH, clip.fY));
	for ( ; row_index <= bottom; ++row_index ) {
		code_access_row row;
		int status = code_access_get_row(layout, row_index, &row);
		if ( status == XUI_ERROR_NOT_FOUND ) continue;
		if ( status != XUI_OK ) return status;
		if ( row.logical_end <= first || row.y >= clip.fY + clip.fH ||
		     row.y + layout->line_height <= clip.fY ) continue;
		if ( count ) {
			if ( row.start >= last ) break;
			int a = first > row.start ? first : row.start;
			int b = last < row.end ? last : row.end;
			if ( a >= b ) continue;
			if ( row.wrap || row.layout->bBidi ) {
				int start = row.wrap ? row.start : row.line_start;
				xui_code_visual_spans cursor = {.at = a - start};
				double left, right;
				while ( __xuiCodeEditRowSpan(row.layout, row.wrap, b - start, &cursor, &left, &right) ) {
					xui_rect_t rect = xuiInternalRectIntersect(clip, xuiInternalRectFromFloatNearest(
						(float)(row.x + left), row.y, (float)(right - left), layout->line_height));
					if ( rect.fW <= 0 || rect.fH <= 0 ) continue;
					if ( *count < capacity ) rects[*count] = rect;
					++*count;
				}
				continue;
			}
			float x = code_access_offset_x(&row, a), right = code_access_offset_x(&row, b);
			xui_rect_t rect = xuiInternalRectIntersect(clip,
				xuiInternalRectFromFloatNearest(x, row.y, right - x, layout->line_height));
			if ( rect.fW <= 0.0f || rect.fH <= 0.0f ) continue;
			if ( *count < capacity ) rects[*count] = rect;
			++*count;
		} else {
			if ( row.wrap || row.layout->bBidi ) {
				if ( !code_access_visible_bidi(&row, clip, first, visible_first, visible_last) ) break;
				continue;
			}
			float x = code_access_offset_x(&row, row.start), right = code_access_offset_x(&row, row.end);
			if ( right < clip.fX || (right == clip.fX && row.start < row.end) || x >= clip.fX + clip.fW ) continue;
			int a = x >= clip.fX ? row.start : code_access_clip_offset(&row, clip.fX, false);
			int b = right < clip.fX + clip.fW ? row.logical_end :
				code_access_clip_offset(&row, clip.fX + clip.fW, true);
			if ( a < first ) a = first;
			if ( a >= b ) continue;
			if ( *visible_last && a > *visible_last ) break;
			if ( !*visible_last ) *visible_first = a;
			*visible_last = b;
		}
	}
	return XUI_OK;
}

static int code_access_read_segments(xui_widget widget, xstrview segments[2])
{
	xui_code_edit_data_t* data = __xuiCodeEditGetData(widget);
	if ( !data || !__xuiCodeEditAlive(widget->pContext, widget, data) ) return XUI_ERROR_INVALID_STATE;
	return xuiInternalCodeDocumentReadSegments(data->pDocument, segments);
}

static int code_access_rects(xui_live_text_owner* owner, int first, int last,
	xui_rect_t* rects, uint64_t capacity, uint64_t* count)
{
	xui_widget widget = xuiInternalLiveTextWidget(owner);
	xui_code_edit_data_t* data = __xuiCodeEditGetData(widget);
	if ( !data ) return XUI_ERROR_INVALID_STATE;
	if ( first == last || data->bImeComposing ) return XUI_OK;
	code_access_layout layout = {0};
	int status = code_access_begin(widget, &layout);
	if ( status != XUI_OK ) return status;
	status = code_access_scan(&layout, first, last, NULL, NULL, rects, capacity, count);
	return code_access_end(&layout, status);
}

static unsigned code_access_caret_affinity(xui_code_edit_data_t* data, const xui_code_selection_t* selection)
{
	if ( data->bWordWrap ) return __xuiCodeEditWrapCaretAffinity(data, selection);
	return __xuiCodeEditBidiCaretTrailing(data, selection) ? XUI_LIVE_TEXT_AFFINITY_BIDI_TRAILING : 0;
}

static int code_access_select(xui_live_text_owner* owner, int first, int last, unsigned affinity)
{
	xui_widget widget = xuiInternalLiveTextWidget(owner);
	xui_code_edit_data_t* data = __xuiCodeEditGetData(widget);
	if ( !data || data->bImeComposing || !xuiInternalAccessibilityCanAct(widget) ) return XUI_ERROR_UNSUPPORTED;
	xui_code_selection_t selection;
	if ( first != last ) affinity = 0;
	if ( xuiCodeSelectionGetState(data->pSelection, &selection) == XUI_OK &&
	     first == selection.iAnchorOffset && last == selection.iCaretOffset &&
	     affinity == code_access_caret_affinity(data, &selection) ) return XUI_OK;
	return __xuiCodeEditSetSelection(widget, first, last, affinity);
}

static int code_access_scroll(xui_live_text_owner* owner, int first, int last, unsigned affinity, int top)
{
	xui_widget widget = xuiInternalLiveTextWidget(owner);
	if ( !xuiInternalAccessibilityCanAct(widget) ) return XUI_ERROR_UNSUPPORTED;
	code_access_layout layout = {0};
	int status = code_access_begin(widget, &layout);
	if ( status != XUI_OK ) return status;
	xui_code_edit_data_t* data = layout.data;
	int offset = top ? first : last, line;
	char byte;
	if ( !top && last > first && xuiCodeDocumentGetByte(data->pDocument, last - 1, &byte) == XUI_OK && byte == '\n' ) --offset;
	status = xuiCodeDocumentOffsetToLineColumn(data->pDocument, offset, &line, NULL);
	if ( status == XUI_OK && !__xuiCodeEditLineVisible(data, line) ) status = XUI_ERROR_UNSUPPORTED;
	if ( status == XUI_OK && layout.clip.fW > 0.0f && layout.clip.fH > 0.0f ) {
		xui_rect_t rect;
		if ( data->bWordWrap ) {
			int row = 0;
			float x = 0.0f;
			if ( first != last ) affinity = top ? 0 :
				XUI_LIVE_TEXT_AFFINITY_WRAP | XUI_LIVE_TEXT_AFFINITY_BIDI_TRAILING;
			status = __xuiCodeEditWrapOffsetGeometry(widget, data, offset, affinity, &row, NULL, NULL, &x);
			rect = (xui_rect_t){layout.body.fX + 4.0f + x - data->fScrollX,
				layout.body.fY + 4.0f + (float)row * layout.line_height - data->fScrollY, 2.0f, layout.line_height};
		} else status = __xuiCodeEditGetOffsetRectImpl(widget, offset, NULL, &rect);
		if ( status == XUI_OK && __xuiCodeEditAlive(layout.context, widget, data) ) {
			float right = layout.clip.fX + layout.clip.fW;
			float dx = rect.fX < layout.clip.fX ? rect.fX - layout.clip.fX :
				fmaxf(0.0f, rect.fX + rect.fW - right);
			float dy = top ? rect.fY - layout.clip.fY :
				rect.fY + rect.fH - layout.clip.fY - layout.clip.fH;
			status = xuiCodeEditSetScroll(widget, data->fScrollX + dx, data->fScrollY + dy);
		}
	}
	return code_access_end(&layout, status);
}

static int code_access_prepare_line(xui_live_text_line_query* query)
{
	xui_code_edit_data_t* data = __xuiCodeEditGetData(query->widget);
	bool wrap = data && data->bWordWrap && query->unit == XUI_INTERNAL_TEXT_LINE;
	int status = code_access_begin_scope(query->widget, data, &query->scope, wrap);
	if ( status == XUI_OK ) {
		query->layout = data;
		query->length = xuiCodeDocumentGetLength(data->pDocument);
	}
	return status;
}

static int code_access_finish_line(xui_live_text_line_query* query, int status)
{
	return code_access_end_scope(query->widget, query->layout, &query->scope, status);
}

static int code_access_line_layout(const xui_live_text_line_query* query, int line, int* start,
	xui_code_edit_line_layout_t** layout)
{
	xui_code_edit_data_t* data = query->layout;
	*layout = NULL;
	int status = xuiCodeDocumentGetLineRange(data->pDocument, line, start, NULL);
	if ( status != XUI_OK || query->unit != XUI_INTERNAL_TEXT_LINE ||
	     !data->bWordWrap || !__xuiCodeEditLineVisible(data, line) ) return status;
	status = __xuiCodeEditWrapEnsureLine(query->widget, data, line, data->fWrapLayoutWidth, layout);
	if ( !__xuiCodeEditAlive(query->scope.pContext, query->widget, data) ) return XUI_ERROR_INVALID_STATE;
	return status;
}

static int code_access_line_boundary(const xui_live_text_line_query* query,
	int offset, int direction, int* boundary)
{
	xui_code_edit_data_t* data = query->layout;
	xui_code_document document = data->pDocument;
	xui_code_edit_line_layout_t* layout;
	int line, start;
	int status = xuiCodeDocumentOffsetToLineColumn(document, offset, &line, NULL);
	if ( status != XUI_OK ) return status;
	status = code_access_line_layout(query, line, &start, &layout);
	if ( status != XUI_OK ) return status;
	int segment = layout ? __xuiCodeEditWrapSegmentForOffset(layout, offset - start, 0) : 0;
	int row_start = layout ? start + layout->pWrapOffsets[segment] : start;
	if ( direction > 0 ) {
		if ( layout && segment + 2 < layout->iWrapOffsetCount )
			*boundary = start + layout->pWrapOffsets[segment + 1];
		else if ( line + 1 < xuiCodeDocumentGetLineCount(document) )
			return xuiCodeDocumentGetLineRange(document, line + 1, boundary, NULL);
		else *boundary = query->length;
	} else if ( direction == 0 || offset > row_start || (line == 0 && segment == 0) ) {
		*boundary = row_start;
	} else if ( segment > 0 ) {
		*boundary = start + layout->pWrapOffsets[segment - 1];
	} else {
		/* The previous logical line may be cold, folded, or only partly visible. */
		status = code_access_line_layout(query, line - 1, &start, &layout);
		if ( status != XUI_OK ) return status;
		*boundary = start;
		if ( layout && layout->iWrapOffsetCount > 1 )
			*boundary += layout->pWrapOffsets[layout->iWrapOffsetCount - 2];
	}
	return XUI_OK;
}

static const xui_live_text_source code_access_source = {
	.readSegments = code_access_read_segments, .rects = code_access_rects,
	.selectAffinity = code_access_select, .scrollAffinity = code_access_scroll,
	.prepareLines = code_access_prepare_line, .finishLines = code_access_finish_line,
	.lineBoundary = code_access_line_boundary
};

static void code_access_rebase(void* owner, const char* old, int length, int start,
	int removed, const char* text, int inserted)
{
	xuiInternalLiveTextReplace(owner, old, length, start, removed, text, inserted);
}

static int code_access_create(xui_widget widget, uint64_t id,
	const xui_internal_accessible_text_request* request, xui_internal_accessible_text_range** out)
{
	xui_code_edit_data_t* data = __xuiCodeEditGetData(widget);
	if ( !data || id != 1 ) return XUI_ERROR_UNSUPPORTED;
	int length = xuiCodeDocumentGetLength(data->pDocument), first = 0, last = length;
	unsigned affinity = 0;
	switch ( request->kind ) {
	case XUI_INTERNAL_TEXT_DOCUMENT: break;
	case XUI_INTERNAL_TEXT_SELECTION:
	case XUI_INTERNAL_TEXT_CARET: {
		xui_code_selection_t selection;
		int status = xuiCodeSelectionGetState(data->pSelection, &selection);
		if ( status != XUI_OK ) return status;
		if ( request->kind == XUI_INTERNAL_TEXT_CARET ) {
			first = last = selection.iCaretOffset;
			affinity = code_access_caret_affinity(data, &selection);
		} else {
			first = selection.iAnchorOffset < selection.iCaretOffset ? selection.iAnchorOffset : selection.iCaretOffset;
			last = selection.iAnchorOffset > selection.iCaretOffset ? selection.iAnchorOffset : selection.iCaretOffset;
		}
		break;
	}
	case XUI_INTERNAL_TEXT_POINT:
	case XUI_INTERNAL_TEXT_VISIBLE:
	case XUI_INTERNAL_TEXT_VISIBLE_NEXT: {
		bool point = request->kind == XUI_INTERNAL_TEXT_POINT;
		bool next = request->kind == XUI_INTERNAL_TEXT_VISIBLE_NEXT;
		if ( point && (!isfinite(request->x) || !isfinite(request->y)) ) return XUI_ERROR_INVALID_ARGUMENT;
		if ( next && request->child >= (uint64_t)length ) return XUI_ERROR_NOT_FOUND;
		first = last = 0;
		if ( data->bImeComposing && !point ) {
			if ( next ) return XUI_ERROR_NOT_FOUND;
			break;
		}
		code_access_layout layout = {0};
		int status = code_access_begin(widget, &layout);
		if ( status != XUI_OK ) return status;
		if ( point && layout.clip.fW > 0.0f && layout.clip.fH > 0.0f ) {
			const xui_rect_t clip = layout.clip;
			float x = (float)fmax(clip.fX, fmin(clip.fX + clip.fW, request->x));
			float y = (float)fmax(clip.fY, fmin(nextafterf(clip.fY + clip.fH, clip.fY), request->y));
			status = __xuiCodeEditHitOffsetEx(widget, data, x, y, 1, &first, &affinity, NULL);
			last = first;
		} else if ( !point ) {
			status = code_access_scan(&layout, next ? (int)request->child : 0, length, &first, &last, NULL, 0, NULL);
			if ( status == XUI_OK && next && last == 0 ) status = XUI_ERROR_NOT_FOUND;
		}
		status = code_access_end(&layout, status);
		if ( status != XUI_OK ) return status;
		break;
	}
	default: return XUI_ERROR_UNSUPPORTED;
	}
	bool attached = data->pAccessibleText != NULL;
	int status = xuiInternalLiveTextCreateWithAffinity(&data->pAccessibleText, widget,
		&code_access_source, first, last, request->kind, affinity, out);
	if ( !attached ) {
		if ( status == XUI_OK ) xuiInternalCodeDocumentSetRebase(data->pDocument, widget,
			code_access_rebase, data->pAccessibleText);
		else xuiInternalLiveTextRevoke(&data->pAccessibleText);
	}
	return status;
}

static const xui_internal_accessibility_adapter_t g_xuiCodeEditAccessible;

static bool code_access_default(xui_widget widget, const xui_internal_accessibility_adapter_t* adapter)
{
	return adapter == &g_xuiCodeEditAccessible && !widget->pEditDelegate && __xuiCodeEditGetData(widget);
}

int xuiInternalCodeEditAccessibleSummary(xui_widget widget, xui_accessible_node_t* node,
	const xui_internal_accessibility_adapter_t* adapter)
{
	if ( !code_access_default(widget, adapter) ) return XUI_ERROR_UNSUPPORTED;
	int status = xuiInternalAccessibilityEditSummary(widget, node);
	/* The native bridge checks pointer presence to advertise ValuePattern. */
	node->sValue = "";
	if ( status == XUI_OK ) node->iState |= XUI_ACCESSIBLE_STATE_MULTILINE | XUI_ACCESSIBLE_STATE_SELECTABLE;
	return status;
}

int xuiInternalCodeEditAccessibleValue(xui_widget widget, const xui_internal_accessibility_adapter_t* adapter,
	xstrview spans[2])
{
	if ( !code_access_default(widget, adapter) ) return XUI_ERROR_UNSUPPORTED;
	if ( widget->bAccessibleQueryActive ) return XUI_ERROR_BUSY;
	return code_access_read_segments(widget, spans);
}

static int code_access_node(xui_widget widget, xui_accessible_node_t* node)
{
	int status = xuiInternalAccessibilityEditNode(widget, node);
	if ( status == XUI_OK ) node->iState |= XUI_ACCESSIBLE_STATE_MULTILINE | XUI_ACCESSIBLE_STATE_SELECTABLE;
	return status;
}

static int code_access_action(xui_widget widget, int action, const void* argument)
{
	xui_code_edit_data_t* data = __xuiCodeEditGetData(widget);
	if ( !data || data->bImeComposing ) return XUI_ERROR_UNSUPPORTED;
	return xuiInternalAccessibilityEditAction(widget, action, argument);
}

static const xui_internal_accessibility_adapter_t g_xuiCodeEditAccessible = {
	.getNode = code_access_node, .performAction = code_access_action, .createTextRange = code_access_create
};
