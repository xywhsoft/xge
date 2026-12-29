/* The plain row and rich Document own separate retained text scopes. A
 * scope lasts for one exposed body revision, independently of row ordinals. */
static int message_text_projection(xui_message_document_binding_t* binding)
{
	if ( binding->pTextSnapshot ) return XUI_OK;
	xui_document_snapshot snapshot = NULL;
	int result = xuiDocumentAcquireSnapshot(binding->pDocument, &snapshot);
	if ( result == XUI_OK ) result = doc_plain_project(snapshot, XUI_DOC_SEMANTIC,
		&binding->tTextProjection);
	if ( result == XUI_OK && binding->tTextProjection.bytes > INT_MAX )
		result = XUI_DOC_ERROR_LIMIT;
	if ( result != XUI_OK ) {
		doc_plain_projection_free(&binding->tTextProjection);
		if ( snapshot ) xuiDocumentSnapshotRelease(snapshot);
		return result;
	}
	binding->pTextSnapshot = snapshot;
	return XUI_OK;
}

static int message_text_row(xui_live_text_owner* owner, xui_message_list_data_t** data)
{
	xui_widget widget = xuiInternalLiveTextWidget(owner);
	*data = widget && xuiInternalWidgetIsValid(widget) ? __xuiMessageBuiltInAccessibleData(widget) : NULL;
	if ( *data == NULL || xuiInternalContextDestroyPending(widget->pContext) ) return -1;
	int row = __xuiMessageFindAccessibleRow(*data, xuiInternalLiveTextScope(owner));
	return row >= 0 && (*data)->arrNodes[row].pBodyText == owner &&
		__xuiMessageNodeCanSelect(&(*data)->arrNodes[row]) ? row : -1;
}

static int message_text_current(xui_live_text_owner* owner, int row)
{
	xui_message_list_data_t* data;
	return message_text_row(owner, &data) == row;
}

static const char* message_text_read(xui_live_text_owner* owner, int* length)
{
	xui_message_list_data_t* data;
	int row = message_text_row(owner, &data);
	if ( row < 0 ) return NULL;
	xui_message_node_data_t* node = &data->arrNodes[row];
	if ( node->pDocumentBinding ) {
		const doc_plain_projection* projection = &node->pDocumentBinding->tTextProjection;
		*length = (int)projection->bytes;
		return projection->text;
	}
	*length = node->iTextLength;
	return node->sText;
}

static int message_text_project_range(const doc_plain_projection* projection,
	const xui_doc_range_t* range, int* start, int* end)
{
	uint64_t a, b;
	int result = doc_plain_project_position(projection, &range->tAnchor, &a);
	if ( result == XUI_OK ) result = doc_plain_project_position(projection, &range->tCaret, &b);
	if ( result == XUI_OK ) {
		*start = (int)(a < b ? a : b);
		*end = (int)(a < b ? b : a);
	}
	return result;
}

static int message_text_selection(xui_message_list_data_t* data, int row, int* start, int* end)
{
	xui_message_node_data_t* node = &data->arrNodes[row];
	*start = *end = -1;
	if ( !__xuiMessageNodeCanSelect(node) ||
	     data->iSelectionAnchorNode < 0 || data->iSelectionActiveNode < 0 )
		return XUI_ERROR_NOT_FOUND;
	int a = data->iSelectionAnchorNode, b = data->iSelectionActiveNode;
	if ( (row < a && row < b) || (row > a && row > b) ) return XUI_ERROR_NOT_FOUND;
	if ( node->pDocumentBinding ) {
		xui_message_document_binding_t* binding = node->pDocumentBinding;
		int result = message_text_projection(binding);
		if ( result != XUI_OK ) return result;
		const doc_plain_projection* p = &binding->tTextProjection;
		const xui_doc_position_t* left = a <= b ? &data->tSelectionAnchorDocument : &data->tSelectionActiveDocument;
		const xui_doc_position_t* right = a <= b ? &data->tSelectionActiveDocument : &data->tSelectionAnchorDocument;
		xui_doc_range_t selection = {
			row == (a <= b ? a : b) && left->iSize ? *left : doc_plain_unproject(p, 0, 1),
			row == (a <= b ? b : a) && right->iSize ? *right : doc_plain_unproject(p, p->bytes, 0)
		};
		result = message_text_project_range(p, &selection, start, end);
		if ( result != XUI_OK ) return result;
		if ( *start != *end || a == b ) return XUI_OK;
	} else {
		if ( __xuiMessageGetTextSelectionForNode(data, row, start, end) ) return XUI_OK;
		if ( a == row && b == row ) {
			*start = *end = data->iSelectionAnchorOffset;
			return XUI_OK;
		}
	}
	*start = *end = -1;
	return XUI_ERROR_NOT_FOUND;
}

static message_text_change_span message_text_change_bounds(xui_message_list_data_t* data, int row)
{
	if ( row >= 0 ) return (message_text_change_span){row, row};
	int a = data->iSelectionAnchorNode, b = data->iSelectionActiveNode;
	if ( a < 0 || b < 0 ) return (message_text_change_span){0, -1};
	return a <= b ? (message_text_change_span){a, b} : (message_text_change_span){b, a};
}

static message_text_change_span message_text_changes_begin(xui_widget widget,
	xui_message_list_data_t* data, int row)
{
	if ( !xuiInternalNativeAccessibilityListening(widget->pContext) )
		return (message_text_change_span){-1, -1};
	message_text_change_span span = message_text_change_bounds(data, row);
	for ( int i = span.first; i <= span.last; ++i ) {
		xui_message_node_data_t* node = &data->arrNodes[i];
		int a, b;
		if ( message_text_selection(data, i, &a, &b) != XUI_OK ) a = b = -1;
		node->iPreviousTextStart = a;
		node->iPreviousTextEnd = b;
	}
	return span;
}

static message_text_change_span message_text_changes_before_doc(xui_widget widget,
	xui_message_list_data_t* data, xui_message_document_binding_t* binding, xui_document_change_set changes)
{
	message_text_change_span span = message_text_change_bounds(data, -1);
	if ( binding->iIndex < span.first || binding->iIndex > span.last ||
	     !xuiInternalNativeAccessibilityListening(widget->pContext) )
		return (message_text_change_span){-1, -1};
	/* The subscription runs after document publication. Read the old
	 * endpoints against the old projection, even if nobody held a range. */
	if ( !binding->pTextSnapshot && changes && changes->before ) {
		xui_document_snapshot snapshot = NULL;
		if ( doc_snapshot_create(changes->before, changes->identity, changes->before_revision, &snapshot) == XUI_OK ) {
			doc_plain_projection* p = &binding->tTextProjection;
			if ( doc_plain_project(snapshot, XUI_DOC_SEMANTIC, p) == XUI_OK && p->bytes <= INT_MAX )
				binding->pTextSnapshot = snapshot;
			else {
				doc_plain_projection_free(p);
				xuiDocumentSnapshotRelease(snapshot);
			}
		}
	}
	return message_text_changes_begin(widget, data, -1);
}

static void message_text_track_change(xui_widget widget, xui_message_list_data_t* data,
	int row, int a, int b, int start, int end)
{
	xui_message_node_data_t* node = &data->arrNodes[row];
	if ( (a == start && b == end) || !__xuiMessageNodeCanSelect(node) ) return;
	uint64_t body = node->iAccessibleId;
	if ( node->pDocumentBinding ) {
		xui_message_document_binding_t* binding = node->pDocumentBinding;
		if ( __xuiMessageAccessibleBuildDocument(data, node) != XUI_OK || !binding->iAccessibleNodeCount ) return;
		body = binding->arrAccessibleNodes[0].iAccessibleId;
	}
	size_t index = node->iPendingTextEvent;
	if ( index && index <= data->iTextChangeCount ) {
		message_text_change* old = &data->arrTextChanges[index - 1];
		if ( old->row == node->iAccessibleId && old->body == body ) {
			old->start = start;
			old->end = end;
			return;
		}
	}
	if ( data->iTextChangeCount == data->iTextChangeCapacity ) {
		size_t capacity = data->iTextChangeCapacity ? data->iTextChangeCapacity * 2 : 8;
		if ( capacity > SIZE_MAX / sizeof(*data->arrTextChanges) ) return;
		message_text_change* changes = realloc(data->arrTextChanges, capacity * sizeof(*changes));
		if ( !changes ) return;
		data->arrTextChanges = changes;
		data->iTextChangeCapacity = capacity;
	}
	if ( !xuiInternalAccessibilityQueueMessageTextSelection(widget) ) return;
	data->arrTextChanges[data->iTextChangeCount++] =
		(message_text_change){node->iAccessibleId, body, a, b, start, end};
	node->iPendingTextEvent = data->iTextChangeCount;
}

static void message_text_changes_end(xui_widget widget, xui_message_list_data_t* data,
	message_text_change_span before, int row)
{
	if ( before.first < 0 ) return;
	message_text_change_span after = message_text_change_bounds(data, row);
	for ( int i = before.first; i <= before.last; ++i )
		if ( row < 0 && (i < after.first || i > after.last) )
			message_text_track_change(widget, data, i, data->arrNodes[i].iPreviousTextStart,
				data->arrNodes[i].iPreviousTextEnd, -1, -1);
	for ( int i = after.first; i <= after.last; ++i ) {
		int a = -1, b = -1, start, end;
		if ( i >= before.first && i <= before.last ) {
			a = data->arrNodes[i].iPreviousTextStart;
			b = data->arrNodes[i].iPreviousTextEnd;
		}
		if ( message_text_selection(data, i, &start, &end) != XUI_OK ) start = end = -1;
		message_text_track_change(widget, data, i, a, b, start, end);
	}
}

void xuiInternalMessageListFlushTextSelection(xui_widget widget)
{
	xui_message_list_data_t* data = __xuiMessageListGetData(widget);
	if ( !data || !data->iTextChangeCount ) return;
	/* Detach the batch before crossing the UIA boundary. Removed or folded
	 * providers are not event targets even if their old row still exists. */
	message_text_change* changes = data->arrTextChanges;
	size_t count = data->iTextChangeCount;
	data->arrTextChanges = NULL;
	data->iTextChangeCount = data->iTextChangeCapacity = 0;
	for ( size_t i = 0; i < count && __xuiMessageListAlive(widget->pContext, widget, data); ++i ) {
		const message_text_change* change = &changes[i];
		int row = __xuiMessageFindAccessibleRow(data, change->row);
		if ( row < 0 || !__xuiMessageBuiltInAccessibleData(widget) ) continue;
		xui_message_node_data_t* node = &data->arrNodes[row];
		node->iPendingTextEvent = 0;
		if ( (change->beforeStart == change->start && change->beforeEnd == change->end) ||
		     !__xuiMessageNodeCanSelect(node) ) continue;
		xui_message_document_binding_t* binding = node->pDocumentBinding;
		if ( binding ? (!binding->iAccessibleNodeCount ||
		     binding->arrAccessibleNodes[0].iAccessibleId != change->body) : change->body != change->row )
			continue;
		const xui_accessibility_event_t event = {sizeof(event), XUI_INTERNAL_ACCESSIBLE_EVENT_MESSAGE_TEXT_SELECTION,
			change->body, widget->iAccessibilityRevision};
		xuiInternalNativeAccessibilityNotify(widget->pContext, widget, &event);
	}
	free(changes);
}

static xui_doc_range_t message_text_positions(const doc_plain_projection* projection,
	int first, int last)
{
	xui_doc_position_t start = doc_plain_unproject(projection, (uint64_t)first, 1);
	return (xui_doc_range_t){start, first == last ? start :
		doc_plain_unproject(projection, (uint64_t)last, 0)};
}

typedef struct message_text_geometry {
	xui_rect_t body, clip;
} message_text_geometry;

static message_text_geometry message_text_geometry_get(xui_widget widget,
	const xui_message_list_data_t* data, const xui_message_node_data_t* node)
{
	xui_rect_t world = xuiWidgetGetWorldRect(widget), content = xuiWidgetGetContentRect(widget);
	xui_rect_t body = node->tTextRect;
	body.fX += world.fX + content.fX;
	body.fY += world.fY + content.fY - __xuiMessageScrollPixel(data->fScrollY);
	return (message_text_geometry){body, xuiInternalRectIntersect(body,
		__xuiMessageVisibleContent(widget, world, content))};
}

static int message_text_prepare(xui_widget widget, xui_message_list_data_t* data, int row,
	xui_call_scope_t* scope)
{
	if ( data->iCacheActivity ) return XUI_ERROR_BUSY;
	int result = xuiCallScopeBegin(widget->pContext, scope);
	if ( result != XUI_OK ) return result;
	data->iCacheActivity = 2;
	result = __xuiMessageLayoutNodes(widget, data);
	if ( result == XUI_OK && data->arrNodes[row].pDocumentBinding )
		result = __xuiMessageDocumentSync(data->arrNodes[row].pDocumentBinding);
	return result;
}

static int message_text_finish(xui_message_list_data_t* data, xui_call_scope_t* scope, int result)
{
	data->iCacheActivity = 0;
	return xuiInternalCallScopeEndRestored(scope, result, xrtTakeError());
}

/* Visible intervals are accumulated in logical order, even for bidi runs
 * or adjoining table cells. Only projected structural breaks bridge boxes. */
static int message_text_visible_add(const char* text, const doc_plain_projection* projection,
	int after, int a, int b, int* start, int* end)
{
	if ( a < after ) a = after;
	if ( b <= a ) return 1;
	if ( *end > *start && a > *end ) {
		if ( projection ) {
			uint64_t lo = 0, hi = projection->count, at = (uint64_t)*end;
			while ( lo < hi ) {
				uint64_t mid = lo + (hi - lo) / 2;
				if ( projection->spans[mid].start < at ) lo = mid + 1;
				else hi = mid;
			}
			while ( lo < projection->count && at < (uint64_t)a ) {
				const doc_plain_span* span = &projection->spans[lo++];
				if ( span->start != at || span->literal ) return 0;
				at += span->length;
			}
			if ( at != (uint64_t)a ) return 0;
		} else {
			for ( int i = *end; i < a; ++i )
				if ( text[i] != '\r' && text[i] != '\n' ) return 0;
		}
	}
	if ( *end == *start ) *start = a;
	if ( b > *end ) *end = b;
	return 1;
}

static int message_text_rich_visible(xui_message_document_binding_t* binding,
	message_text_geometry geo, int after, int* start, int* end)
{
	xui_document_renderer renderer = binding->pRenderer;
	const doc_plain_projection* p = &binding->tTextProjection;
	double left = geo.clip.fX - geo.body.fX, right = left + geo.clip.fW;
	double top = geo.clip.fY - geo.body.fY, bottom = top + geo.clip.fH;
	int result = doc_render_cover_x(renderer, right, top, geo.clip.fH);
	if ( result != XUI_OK ) return result;
	if ( !binding->pTextSnapshot || binding->pTextSnapshot->identity != renderer->snapshot->identity ||
	     binding->pTextSnapshot->revision != renderer->snapshot->revision ) return XUI_DOC_ERROR_STALE;
	for ( size_t i = doc_render_block_at(renderer, top); i < renderer->count; ++i ) {
		double y = doc_render_height_before(renderer, i);
		if ( y >= bottom ) break;
		const doc_render_block* block = doc_render_block_at_index(renderer, i);
		size_t j = 0, limit = block->fragment_count;
		if ( block->lines_sorted && block->line_count ) {
			size_t lo = 0, hi = block->line_count;
			while ( lo < hi ) {
				size_t mid = lo + (hi - lo) / 2;
				if ( y + block->lines[mid].bottom <= top ) lo = mid + 1;
				else hi = mid;
			}
			if ( lo == block->line_count ) continue;
			j = block->lines[lo].first;
			hi = block->line_count;
			while ( lo < hi ) {
				size_t mid = lo + (hi - lo) / 2;
				if ( y + block->lines[mid].top < bottom ) lo = mid + 1;
				else hi = mid;
			}
			if ( lo ) limit = block->lines[lo - 1].end;
		}
		while ( j < limit ) {
			double l = INFINITY, r = -INFINITY, t = INFINITY, b = -INFINITY;
			const doc_fragment *begin = NULL, *end_fragment = NULL;
			do {
				const doc_fragment* f = &block->fragments[j++];
				l = fmin(l, f->x); r = fmax(r, f->x + f->width);
				t = fmin(t, y + f->y); b = fmax(b, y + f->y + f->height);
				if ( f->run < block->run_count && f->end > f->start && doc_text_kind(f->kind) ) {
					if ( !begin ) begin = f;
					end_fragment = f;
				}
			} while ( j < limit && (block->fragments[j - 1].flags & DOC_GRAPHEME_JOIN) );
			if ( !begin || r <= l || b <= t ||
			     r <= left || l >= right || b <= top || t >= bottom ) continue;
			xui_doc_range_t range = {p->origin, p->origin};
			range.tAnchor.iKind = range.tCaret.iKind = XUI_DOC_POSITION_TEXT;
			range.tAnchor.iNodeId = begin->node; range.tAnchor.iOffset = begin->start;
			range.tCaret.iNodeId = end_fragment->node; range.tCaret.iOffset = end_fragment->end;
			int a, z;
			result = message_text_project_range(p, &range, &a, &z);
			if ( result != XUI_OK ) return result;
			if ( !message_text_visible_add(p->text, p, after, a, z, start, end) ) return XUI_OK;
		}
	}
	return XUI_OK;
}

static int message_text_plain_geometry(xui_widget widget, xui_message_list_data_t* data,
	xui_message_node_data_t* node, message_text_geometry geo, int first, int last,
	xui_rect_t* out, uint64_t capacity, uint64_t* count, int* visibleStart, int* visibleEnd)
{
	xui_text_layout layout = node->pTextLayout;
	if ( !layout ) return XUI_OK;
	const float right = geo.clip.fX + geo.clip.fW, bottom = geo.clip.fY + geo.clip.fH;
	for ( int i = __xuiMessageLowerBoundLineY(layout, geo.clip.fY - geo.body.fY);
	      i < xuiTextLayoutGetLineCount(layout); ++i ) {
		xui_text_line_t line = {.iSize = sizeof(line)};
		int result = xuiTextLayoutGetLine(layout, i, &line);
		if ( result != XUI_OK ) return result;
		float y = geo.body.fY + line.fY;
		if ( y >= bottom || (line.iTextOffset >= last && !visibleStart) ) break;
		if ( line.iTextSize <= 0 || y + line.fH <= geo.clip.fY ||
		     line.iTextOffset + line.iTextSize <= first ) continue;
		result = __xuiMessageEnsureLineCarets(widget, data, node, layout, i, &line);
		if ( result != XUI_OK ) return result;
		if ( visibleStart ) {
			int lo = 0, hi = node->iTextCaretCount - 1;
			while ( lo < hi ) {
				int mid = lo + (hi - lo) / 2;
				if ( geo.body.fX + node->arrTextCarets[mid + 1].fX <= geo.clip.fX ) lo = mid + 1;
				else hi = mid;
			}
			for ( int j = lo; j + 1 < node->iTextCaretCount; ++j ) {
				const xui_message_text_caret_t* c = &node->arrTextCarets[j];
				if ( geo.body.fX + c->fX >= right ) break;
				if ( c[1].fX <= c->fX ) continue;
				if ( !message_text_visible_add(node->sText, NULL, first, c->iOffset, c[1].iOffset,
				     visibleStart, visibleEnd) ) return XUI_OK;
			}
		} else {
			float a = __xuiMessageLineCaretX(node, &line, first);
			float b = __xuiMessageLineCaretX(node, &line, last);
			xui_rect_t rect = xuiInternalRectIntersect(geo.clip,
				xuiInternalRectFromFloatNearest(geo.body.fX + a, y, b - a, line.fH));
			if ( rect.fW > 0 && rect.fH > 0 ) {
				if ( *count < capacity ) out[*count] = rect;
				++*count;
			}
		}
	}
	return XUI_OK;
}

static int message_text_rects(xui_live_text_owner* owner, int first, int last,
	xui_rect_t* out, uint64_t capacity, uint64_t* count)
{
	xui_widget widget = xuiInternalLiveTextWidget(owner);
	xui_message_list_data_t* data;
	int row = message_text_row(owner, &data);
	if ( row < 0 ) return XUI_DOC_ERROR_STALE;
	*count = 0;
	if ( first == last ) return XUI_OK;
	xui_call_scope_t scope = {0};
	int result = message_text_prepare(widget, data, row, &scope);
	if ( result == XUI_OK && !message_text_current(owner, row) ) result = XUI_DOC_ERROR_STALE;
	if ( result == XUI_OK ) {
		xui_message_node_data_t* node = &data->arrNodes[row];
		message_text_geometry geo = message_text_geometry_get(widget, data, node);
		if ( geo.clip.fW > 0 && geo.clip.fH > 0 && node->pDocumentBinding ) {
			xui_message_document_binding_t* binding = node->pDocumentBinding;
			int a = 0, b = 0;
			while ( result == XUI_OK && first < last ) {
				a = b = 0;
				result = message_text_rich_visible(binding, geo, first, &a, &b);
				if ( result != XUI_OK || b <= a || a >= last ) break;
				xui_doc_range_t range = message_text_positions(&binding->tTextProjection, a, b < last ? b : last);
				xui_doc_rect_t local[16], *rects = local;
				uint64_t n = 0;
				result = xuiDocumentRendererGetRangeRects(binding->pRenderer, &range, local, 16, &n);
				if ( result == XUI_OK && n > 16 ) {
					if ( n > SIZE_MAX / sizeof(*rects) ) result = XUI_DOC_ERROR_LIMIT;
					else if ( !(rects = malloc((size_t)n * sizeof(*rects))) ) result = XUI_ERROR_OUT_OF_MEMORY;
					else result = xuiDocumentRendererGetRangeRects(binding->pRenderer, &range, rects, n, &n);
				}
				if ( result == XUI_OK && !message_text_current(owner, row) ) result = XUI_DOC_ERROR_STALE;
				for ( uint64_t i = 0; result == XUI_OK && i < n; ++i ) {
					xui_rect_t rect = xuiInternalRectIntersect(geo.clip,
						__xuiMessageDocumentPaintRect(geo.body, rects[i]));
					if ( rect.fW <= 0 || rect.fH <= 0 ) continue;
					if ( *count < capacity ) out[*count] = rect;
					++*count;
				}
				if ( rects != local ) free(rects);
				first = b;
			}
		} else if ( geo.clip.fW > 0 && geo.clip.fH > 0 )
			result = message_text_plain_geometry(widget, data, node, geo, first, last,
				out, capacity, count, NULL, NULL);
	}
	return scope.pContext ? message_text_finish(data, &scope, result) : result;
}

static int message_text_select(xui_live_text_owner* owner, int first, int last, bool point, bool trailing)
{
	(void)point; (void)trailing;
	xui_widget widget = xuiInternalLiveTextWidget(owner);
	xui_message_list_data_t* data;
	int row = message_text_row(owner, &data);
	if ( row < 0 ) return XUI_DOC_ERROR_STALE;
	if ( data->iCacheActivity || widget->bAccessibleActionActive || widget->bAccessibleQueryActive ||
	     !xuiInternalAccessibilityCanAct(widget) ) return XUI_ERROR_INVALID_STATE;
	int result = __xuiMessageCancelPointer(widget, data);
	if ( result != XUI_OK ) return result;
	if ( message_text_row(owner, &data) != row || !xuiInternalAccessibilityCanAct(widget) )
		return XUI_DOC_ERROR_STALE;
	xui_message_document_binding_t* binding = data->arrNodes[row].pDocumentBinding;
	int changed;
	if ( binding ) {
		xui_doc_range_t range = message_text_positions(&binding->tTextProjection, first, last);
		changed = __xuiMessageSetBodySelection(widget, data, row, 0, 0, &range);
	} else changed = __xuiMessageSetBodySelection(widget, data, row, first, last, NULL);
	/* ITextRange::Select does not invoke SelectionItem::Select. */
	if ( !changed ) return XUI_OK;
	return xuiWidgetInvalidate(widget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int message_text_plain_line(xui_text_layout layout, int at, xui_text_line_t* line)
{
	int lo = 0, hi = xuiTextLayoutGetLineCount(layout);
	while ( lo < hi ) {
		int mid = lo + (hi - lo) / 2;
		if ( xuiTextLayoutGetLine(layout, mid, line) != XUI_OK ) return -1;
		if ( line->iTextOffset <= at ) lo = mid + 1;
		else hi = mid;
	}
	return lo && xuiTextLayoutGetLine(layout, lo - 1, line) == XUI_OK ? lo - 1 : -1;
}

static int message_text_scroll(xui_live_text_owner* owner, int first, int last, bool trailing, int top)
{
	(void)trailing;
	xui_widget widget = xuiInternalLiveTextWidget(owner);
	xui_message_list_data_t* data;
	int row = message_text_row(owner, &data);
	if ( row < 0 ) return XUI_DOC_ERROR_STALE;
	if ( !xuiInternalAccessibilityCanAct(widget) ) return XUI_ERROR_INVALID_STATE;
	xui_call_scope_t scope = {0};
	xui_doc_rect_t target = {0};
	int result = message_text_prepare(widget, data, row, &scope);
	if ( result == XUI_OK && !message_text_current(owner, row) ) result = XUI_DOC_ERROR_STALE;
	if ( result == XUI_OK ) {
		xui_message_node_data_t* node = &data->arrNodes[row];
		int at = top ? first : last;
		if ( node->pDocumentBinding ) {
			xui_message_document_binding_t* binding = node->pDocumentBinding;
			xui_doc_position_t pos = doc_plain_unproject(&binding->tTextProjection, at, top);
			result = xuiDocumentRendererGetCaretRect(binding->pRenderer, &pos, &target);
		} else {
			xui_text_line_t line = {.iSize = sizeof(line)};
			int i = message_text_plain_line(node->pTextLayout, !top && first < last ? last - 1 : at, &line);
			if ( i < 0 ) result = XUI_ERROR_NOT_FOUND;
			else result = __xuiMessageEnsureLineCarets(widget, data, node, node->pTextLayout, i, &line);
			if ( result == XUI_OK )
				target = (xui_doc_rect_t){__xuiMessageLineCaretX(node, &line, at), line.fY, 1, line.fH};
		}
		/* The line-end insertion point can be exactly on the paint edge. */
		target.x = fmin(target.x, fmax(0, node->tTextRect.fW - 1)) + node->tTextRect.fX;
		target.y += node->tTextRect.fY;
	}
	if ( scope.pContext ) result = message_text_finish(data, &scope, result);
	if ( result == XUI_OK && message_text_row(owner, &data) == row )
		result = __xuiMessageReveal(widget, data, target,
			top ? XUI_MESSAGE_REVEAL_TEXT_TOP : XUI_MESSAGE_REVEAL_TEXT_BOTTOM);
	if ( result == XUI_OK && message_text_row(owner, &data) != row ) result = XUI_DOC_ERROR_STALE;
	return result;
}

static int message_text_lines_prepare(xui_live_text_line_query* query)
{
	xui_message_list_data_t* data;
	int row = message_text_row(query->owner, &data);
	if ( row < 0 ) return XUI_DOC_ERROR_STALE;
	int result = message_text_prepare(query->widget, data, row, &query->scope);
	if ( result == XUI_OK && !message_text_read(query->owner, &query->length) )
		result = XUI_DOC_ERROR_STALE;
	if ( result == XUI_OK ) query->layout = data;
	if ( result != XUI_OK && query->scope.pContext )
		result = message_text_finish(data, &query->scope, result);
	return result;
}

static int message_text_lines_finish(xui_live_text_line_query* query, int result)
{
	return message_text_finish(query->layout, &query->scope, result);
}

static int message_text_line_boundary(const xui_live_text_line_query* query,
	int at, int direction, int* boundary)
{
	xui_message_list_data_t* data;
	int row = message_text_row(query->owner, &data), length;
	if ( row < 0 ) return XUI_DOC_ERROR_STALE;
	const char* text = message_text_read(query->owner, &length);
	if ( !text ) return XUI_DOC_ERROR_STALE;
	if ( !length || (direction < 0 && !at) || (direction > 0 && at == length) ) {
		*boundary = at;
		return XUI_OK;
	}
	int probe = at;
	if ( direction < 0 || probe == length ) {
		do { --probe; } while ( probe && ((unsigned char)text[probe] & 0xc0) == 0x80 );
	}
	xui_message_node_data_t* node = &data->arrNodes[row];
	int a, b;
	if ( query->unit == XUI_INTERNAL_TEXT_PARAGRAPH ) {
		a = probe; b = probe;
		while ( a && text[a - 1] != '\n' ) --a;
		while ( b < length && text[b++] != '\n' ) {}
	} else if ( node->pDocumentBinding ) {
		xui_message_document_binding_t* binding = node->pDocumentBinding;
		const doc_plain_projection* p = &binding->tTextProjection;
		xui_doc_position_t pos = doc_plain_unproject(p, probe, 1);
		xui_doc_range_t line;
		int result = xuiDocumentRendererGetLineRange(binding->pRenderer, &pos, &line);
		if ( result == XUI_OK && message_text_row(query->owner, &data) != row ) result = XUI_DOC_ERROR_STALE;
		if ( result == XUI_OK ) result = message_text_project_range(p, &line, &a, &b);
		if ( result != XUI_OK ) return result;
		/* A projected paragraph/cell separator has no rendered width. */
		if ( b < length && (text[b] == '\n' || text[b] == '\t') ) ++b;
	} else {
		xui_text_line_t line = {.iSize = sizeof(line)}, next = {.iSize = sizeof(next)};
		int i = message_text_plain_line(node->pTextLayout, probe, &line);
		if ( i < 0 ) return XUI_ERROR_UNSUPPORTED;
		a = line.iTextOffset;
		b = xuiTextLayoutGetLine(node->pTextLayout, i + 1, &next) == XUI_OK ? next.iTextOffset : length;
	}
	if ( a > probe || b <= probe ) return XUI_ERROR_UNSUPPORTED;
	*boundary = direction > 0 ? b : a;
	return XUI_OK;
}

static const xui_live_text_source g_message_body_text = {
	.rects = message_text_rects, .select = message_text_select, .scroll = message_text_scroll,
	.prepareLines = message_text_lines_prepare, .finishLines = message_text_lines_finish,
	.lineBoundary = message_text_line_boundary
};

static int message_text_create(xui_widget widget, uint64_t id,
	const xui_internal_accessible_text_request* request, xui_internal_accessible_text_range** out)
{
	xui_message_list_data_t* data = __xuiMessageBuiltInAccessibleData(widget);
	if ( !data || id <= 1 ) return XUI_ERROR_UNSUPPORTED;
	int row = __xuiMessageFindAccessibleRow(data, id);
	if ( row >= 0 ) {
		if ( !__xuiMessageNodeCanSelectText(&data->arrNodes[row]) ) return XUI_ERROR_UNSUPPORTED;
	} else {
		for ( xui_message_document_binding_t* b = data->pFirstDocument; b; b = b->pNextDocument ) {
			/* A native Document provider comes from this existing ID map. */
			if ( b->iAccessibleNodeCount && b->arrAccessibleNodes[0].iAccessibleId == id &&
			     __xuiMessageNodeCanSelect(&data->arrNodes[b->iIndex]) ) {
				row = b->iIndex;
				break;
			}
		}
		if ( row < 0 ) return XUI_ERROR_UNSUPPORTED;
	}
	xui_message_node_data_t* node = &data->arrNodes[row];
	xui_message_document_binding_t* binding = node->pDocumentBinding;
	const doc_plain_projection* p = binding ? &binding->tTextProjection : NULL;
	const uint64_t rowId = node->iAccessibleId;
	int result = binding ? message_text_projection(binding) : XUI_OK;
	if ( result != XUI_OK ) return result;
	int first = 0, last = binding ? (int)p->bytes : node->iTextLength;
	switch ( request->kind ) {
	case XUI_INTERNAL_TEXT_DOCUMENT: break;
	case XUI_INTERNAL_TEXT_SELECTION:
		result = message_text_selection(data, row, &first, &last);
		if ( result == XUI_ERROR_NOT_FOUND ) result = XUI_ERROR_UNSUPPORTED;
		break;
	case XUI_INTERNAL_TEXT_CHILD: {
		result = XUI_ERROR_INVALID_ARGUMENT;
		if ( !binding ) break;
		for ( uint64_t i = 1; i < binding->iAccessibleNodeCount; ++i ) {
			const xui_message_accessible_document_node_t* entry = &binding->arrAccessibleNodes[i];
			if ( entry->iAccessibleId != request->child ) continue;
			doc_node* child = doc_index_get(p->state->index, entry->iDocumentNodeId);
			xui_doc_range_t range;
			if ( !child ) break;
			result = doc_selectable_object_kind(child->kind) ?
				doc_accessible_snapshot_object_range(binding->pTextSnapshot, child, &range) :
				doc_accessible_snapshot_selection_range(binding->pTextSnapshot, child, NULL, &range);
			if ( result == XUI_OK ) result = message_text_project_range(p, &range, &first, &last);
			if ( result == XUI_OK && first == last ) result = XUI_ERROR_UNSUPPORTED;
			break;
		}
		break;
	}
	case XUI_INTERNAL_TEXT_POINT:
	case XUI_INTERNAL_TEXT_VISIBLE:
	case XUI_INTERNAL_TEXT_VISIBLE_NEXT: {
		const int change = data->iChangeCount;
		xui_call_scope_t scope = {0};
		result = message_text_prepare(widget, data, row, &scope);
		message_text_geometry geo = {0};
		if ( result == XUI_OK && change != data->iChangeCount ) result = XUI_DOC_ERROR_STALE;
		if ( result == XUI_OK ) geo = message_text_geometry_get(widget, data, node);
		first = last = 0;
		if ( result == XUI_OK && request->kind == XUI_INTERNAL_TEXT_POINT ) {
			if ( !isfinite(request->x) || !isfinite(request->y) ) result = XUI_ERROR_INVALID_ARGUMENT;
			else if ( geo.clip.fW <= 0 || geo.clip.fH <= 0 ) result = XUI_ERROR_NOT_FOUND;
			else {
				double x = fmax(geo.clip.fX, fmin(request->x, geo.clip.fX + geo.clip.fW - .01));
				double y = fmax(geo.clip.fY, fmin(request->y, geo.clip.fY + geo.clip.fH - .01));
				if ( binding ) {
					xui_doc_position_t position;
					uint64_t offset = 0;
					result = xuiDocumentRendererHitTest(binding->pRenderer, x - geo.body.fX,
						y - geo.body.fY, &position);
					if ( result == XUI_OK && change != data->iChangeCount ) result = XUI_DOC_ERROR_STALE;
					if ( result == XUI_OK ) result = doc_plain_project_position(p, &position, &offset);
					first = last = (int)offset;
				} else if ( __xuiMessageHitTextOffsetLocal(widget, data, row,
				        node->tTextRect.fX + (float)(x - geo.body.fX),
				        node->tTextRect.fY + (float)(y - geo.body.fY), &first) ) last = first;
				else result = XUI_ERROR_NOT_FOUND;
			}
		} else if ( result == XUI_OK && geo.clip.fW > 0 && geo.clip.fH > 0 ) {
			int after = request->child > INT_MAX ? INT_MAX : (int)request->child;
			result = binding ? message_text_rich_visible(binding, geo, after, &first, &last) :
				message_text_plain_geometry(widget, data, node, geo, after, node->iTextLength,
					NULL, 0, NULL, &first, &last);
		}
		if ( result == XUI_OK && request->kind != XUI_INTERNAL_TEXT_POINT && first == last )
			result = XUI_ERROR_NOT_FOUND;
		if ( scope.pContext ) result = message_text_finish(data, &scope, result);
		break;
	}
	default: result = XUI_ERROR_UNSUPPORTED; break;
	}
	if ( result != XUI_OK ) return result;
	if ( !__xuiMessageListAlive(widget->pContext, widget, data) || row >= data->iNodeCount ||
	     data->arrNodes[row].iAccessibleId != rowId || data->arrNodes[row].pDocumentBinding != binding ||
	     !__xuiMessageNodeCanSelect(&data->arrNodes[row]) ) return XUI_DOC_ERROR_STALE;
	node = &data->arrNodes[row];
	return xuiInternalLiveTextCreateScoped(&node->pBodyText, widget, rowId,
		&g_message_body_text, message_text_read, first, last, request->kind, 0, out);
}

static const xui_internal_accessibility_adapter_t g_xuiMessageBodyAccessible = {
	.createTextRange = message_text_create
};
