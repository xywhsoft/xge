/* The projection follows the display rows used by terminal selection. No text
 * is serialized until a client reads a range, and ranges share one projection. */
static void __xuiTerminalDiscardAccessibleText(xui_widget widget, xui_terminal_data_t* data)
{
	xuiInternalLiveTextRevoke(&data->pAccessibleText);
	xrtFree(data->sAccessibleText);
	xrtFree(data->pAccessibleRows);
	data->sAccessibleText = NULL;
	data->pAccessibleRows = NULL;
	if ( widget ) xuiInternalAccessibilityQueue(widget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
}

static int terminal_text_prepare(xui_terminal_data_t* data)
{
	if ( data->bProcessingQueue ) return XUI_ERROR_INVALID_STATE;
	if ( data->sAccessibleText ) return XUI_OK;
	int result = __xuiTerminalRebuildHistoryView(data);
	if ( result != XUI_OK ) return result;
	int rows = __xuiTerminalLogicalLineCount(data), length = 0, capacity = 0;
	char* text = NULL;
	if ( (size_t)rows >= SIZE_MAX / sizeof(int) ) return XUI_ERROR_OUT_OF_MEMORY;
	int* offsets = xrtMalloc(((size_t)rows + 1) * sizeof(*offsets));
	if ( !offsets ) return XUI_ERROR_OUT_OF_MEMORY;
	for ( int row = 0; row < rows; ++row ) {
		char* owned;
		const char* source = row < data->iScrollbackCount ?
			__xuiTerminalReadScrollbackLine(data, row, &owned) :
			__xuiTerminalLogicalLineText(data, row, &owned);
		size_t bytes = source ? strlen(source) : 0;
		bool newline = row + 1 < rows;
		if ( !source || length > INT_MAX - 1 - newline ||
		     bytes > (size_t)(INT_MAX - length - 1 - newline) ) {
			xrtFree(owned);
			goto failed;
		}
		int required = length + (int)bytes + newline + 1;
		if ( required > capacity ) {
			int grown = capacity ? capacity : 256;
			while ( grown < required ) grown = grown <= INT_MAX / 2 ? grown * 2 : required;
			char* next = xrtRealloc(text, (size_t)grown);
			if ( !next ) { xrtFree(owned); goto failed; }
			text = next;
			capacity = grown;
		}
		offsets[row] = length;
		memcpy(text + length, source, bytes);
		length += (int)bytes;
		if ( newline ) text[length++] = '\n';
		xrtFree(owned);
	}
	if ( !text ) {
		text = xrtMalloc(1);
		if ( !text ) goto failed;
	}
	text[length] = 0;
	offsets[rows] = length;
	data->sAccessibleText = text;
	data->pAccessibleRows = offsets;
	data->iAccessibleLength = length;
	data->iAccessibleRows = rows;
	return XUI_OK;
failed:
	xrtFree(offsets);
	xrtFree(text);
	return XUI_ERROR_OUT_OF_MEMORY;
}

static const char* terminal_text_read(xui_widget widget, int* bytes)
{
	xui_terminal_data_t* data = __xuiTerminalGetData(widget);
	if ( !data || terminal_text_prepare(data) != XUI_OK ) return NULL;
	*bytes = data->iAccessibleLength;
	return data->sAccessibleText;
}

static int terminal_text_row(const xui_terminal_data_t* data, int offset)
{
	int first = 0, last = data->iAccessibleRows;
	while ( last - first > 1 ) {
		int middle = first + (last - first) / 2;
		if ( data->pAccessibleRows[middle] <= offset ) first = middle;
		else last = middle;
	}
	return first;
}

static int terminal_text_row_end(const xui_terminal_data_t* data, int row)
{
	return data->pAccessibleRows[row + 1] - (row + 1 < data->iAccessibleRows);
}

static int terminal_text_at_column(const xui_terminal_data_t* data, int row, int column)
{
	int start = data->pAccessibleRows[row];
	return start + __xuiTerminalSelectionByteFromColumn(data->sAccessibleText + start,
		terminal_text_row_end(data, row) - start, column);
}

static int terminal_text_at_offset(const xui_terminal_data_t* data, int row, int offset)
{
	int start = data->pAccessibleRows[row];
	int end = __xuiTerminalMin(offset, terminal_text_row_end(data, row));
	return __xuiTerminalUtf8DisplayColumns(data->sAccessibleText + start, end - start);
}

static int terminal_text_line_boundary(const xui_live_text_line_query* query,
	int offset, int direction, int* boundary)
{
	xui_terminal_data_t* data = __xuiTerminalGetData(query->widget);
	int row = terminal_text_row(data, offset);
	if ( direction > 0 ) row = __xuiTerminalMin(data->iAccessibleRows, row + 1);
	if ( direction < 0 && data->pAccessibleRows[row] == offset && row > 0 ) --row;
	*boundary = data->pAccessibleRows[row];
	return XUI_OK;
}

typedef struct {
	xui_rect_t clip, content;
	double x, y;
	int top, first, end;
} terminal_text_view;

static xui_rect_t terminal_text_clip(xui_widget widget, xui_rect_t* content)
{
	xui_rect_t world = xuiWidgetGetWorldRect(widget);
	*content = xuiWidgetGetContentRect(widget);
	content->fX += world.fX;
	content->fY += world.fY;
	return xuiInternalRectIntersect(*content, xuiInternalWidgetVisibleWorldRect(widget, world));
}

static bool terminal_text_viewport(xui_widget widget, xui_terminal_data_t* data,
	terminal_text_view* view)
{
	view->clip = terminal_text_clip(widget, &view->content);
	if ( view->clip.fW <= 0 || view->clip.fH <= 0 ||
	     data->fCellWidth <= 0 || data->fCellHeight <= 0 ) return false;
	int remainder;
	int visible = __xuiTerminalViewportRows(data, __xuiTerminalScrollOffsetPixels(data),
		&view->top, &remainder);
	view->x = (double)view->content.fX + data->fPadding - __xuiTerminalScrollXPixels(data);
	view->y = (double)view->content.fY + data->fPadding - remainder;
	double first = view->top + floor((view->clip.fY - view->y) / data->fCellHeight);
	double end = view->top + ceil(((double)view->clip.fY + view->clip.fH - view->y) / data->fCellHeight);
	view->first = (int)fmin(data->iAccessibleRows, fmax(view->top, first));
	view->end = (int)fmin(fmin(data->iAccessibleRows, (double)view->top + visible), fmax(0, end));
	return view->first < view->end;
}

static int terminal_text_rects(xui_live_text_owner* owner, int first, int last,
	xui_rect_t* out, uint64_t capacity, uint64_t* count)
{
	xui_widget widget = xuiInternalLiveTextWidget(owner);
	xui_terminal_data_t* data = __xuiTerminalGetData(widget);
	terminal_text_view view;
	if ( first == last || !terminal_text_viewport(widget, data, &view) ) return XUI_OK;
	int a = __xuiTerminalMax(view.first, terminal_text_row(data, first));
	int b = __xuiTerminalMin(view.end - 1, terminal_text_row(data, last - 1));
	for ( int row = a; row <= b; ++row ) {
		int start = __xuiTerminalMax(first, data->pAccessibleRows[row]);
		int end = __xuiTerminalMin(last, terminal_text_row_end(data, row));
		if ( end <= start ) continue;
		int col = terminal_text_at_offset(data, row, start);
		int right = terminal_text_at_offset(data, row, end);
		double y = view.y + (double)(row - view.top) * data->fCellHeight;
		xui_rect_t rect = xuiInternalRectIntersect(view.clip, xuiInternalRectFromFloatNearest(
			(float)(view.x + col * (double)data->fCellWidth), (float)y,
			(right - col) * data->fCellWidth, data->fCellHeight));
		if ( rect.fW <= 0 || rect.fH <= 0 ) continue;
		if ( *count < capacity ) out[*count] = rect;
		++*count;
	}
	return XUI_OK;
}

static int terminal_text_select(xui_live_text_owner* owner, int first, int last, bool point, bool trailing)
{
	xui_widget widget = xuiInternalLiveTextWidget(owner);
	xui_terminal_data_t* data = __xuiTerminalGetData(widget);
	if ( !xuiInternalAccessibilityCanAct(widget) ) return XUI_ERROR_UNSUPPORTED;
	if ( first == last ) return xuiTerminalClearSelection(widget);
	int a = terminal_text_row(data, first), b = terminal_text_row(data, last);
	(void)point; (void)trailing;
	return xuiTerminalSetSelectionRange(widget, a, terminal_text_at_offset(data, a, first),
		b, terminal_text_at_offset(data, b, last));
}

static int terminal_text_scroll(xui_live_text_owner* owner, int first, int last, bool trailing, int align_top)
{
	xui_widget widget = xuiInternalLiveTextWidget(owner);
	xui_terminal_data_t* data = __xuiTerminalGetData(widget);
	if ( !xuiInternalAccessibilityCanAct(widget) ) return XUI_ERROR_UNSUPPORTED;
	(void)trailing;
	int row = terminal_text_row(data, align_top || first == last ? first : last - 1);
	xui_rect_t content, clip = terminal_text_clip(widget, &content);
	/* Align to the same visible edge used by text rectangles. If fully clipped,
	 * keep the previous content-relative alignment. */
	double edge = align_top ? 0 : data->tScroll.tViewportRect.fH;
	if ( clip.fW > 0 && clip.fH > 0 )
		edge = (double)clip.fY - content.fY + (align_top ? 0 : clip.fH);
	double row_edge = data->fPadding + ((double)row + !align_top) * data->fCellHeight;
	return xuiTerminalSetScrollOffset(widget, (float)fmax(0, row_edge - edge));
}

static const xui_live_text_source g_terminal_text = {
	.read = terminal_text_read, .rects = terminal_text_rects,
	.select = terminal_text_select, .scroll = terminal_text_scroll, .lineBoundary = terminal_text_line_boundary
};

static int terminal_text_visible(xui_widget widget, xui_terminal_data_t* data,
	const xui_internal_accessible_text_request* request, int* first, int* last)
{
	bool further = request->kind == XUI_INTERNAL_TEXT_VISIBLE_NEXT;
	terminal_text_view view;
	if ( !terminal_text_viewport(widget, data, &view) ) return further ? XUI_ERROR_NOT_FOUND : XUI_OK;
	if ( further && request->child >= (uint64_t)data->iAccessibleLength ) return XUI_ERROR_NOT_FOUND;
	double left = floor((view.clip.fX - view.x) / data->fCellWidth);
	double right = ceil(((double)view.clip.fX + view.clip.fW - view.x) / data->fCellWidth);
	int col0 = (int)fmin(data->iColumns, fmax(0, left));
	int col1 = (int)fmin(data->iColumns, fmax(0, right));
	if ( col0 == 0 && col1 == data->iColumns ) {
		if ( further ) return XUI_ERROR_NOT_FOUND;
		*first = data->pAccessibleRows[view.first];
		*last = terminal_text_row_end(data, view.end - 1);
		return XUI_OK;
	}
	int row = further ? terminal_text_row(data, (int)request->child) + 1 : view.first;
	for ( ; row < view.end && col0 < col1; ++row ) {
		int a = terminal_text_at_column(data, row, col0), b = terminal_text_at_column(data, row, col1);
		int end = terminal_text_row_end(data, row);
		if ( b < end && terminal_text_at_offset(data, row, b) < col1 )
			b = xuiInternalTextGraphemeNext(data->sAccessibleText, end, b);
		if ( a == b ) continue;
		*first = a; *last = b;
		return XUI_OK;
	}
	return further ? XUI_ERROR_NOT_FOUND : XUI_OK;
}

static int terminal_text_range(xui_widget widget, uint64_t id,
	const xui_internal_accessible_text_request* request, xui_internal_accessible_text_range** out)
{
	xui_terminal_data_t* data = __xuiTerminalGetData(widget);
	if ( !data || id != 1 ) return XUI_ERROR_UNSUPPORTED;
	if ( data->bProcessingQueue ) return XUI_ERROR_INVALID_STATE;
	int first = 0, last = INT_MAX;
	if ( request->kind == XUI_INTERNAL_TEXT_DOCUMENT )
		return xuiInternalLiveTextCreate(&data->pAccessibleText, widget, &g_terminal_text,
			first, last, request->kind, false, out);
	int result = terminal_text_prepare(data);
	if ( result != XUI_OK ) return result;
	first = last = 0;
	if ( data->iAccessibleRows > 0 ) switch ( request->kind ) {
	case XUI_INTERNAL_TEXT_SELECTION: {
		int a, b, c, d;
		if ( __xuiTerminalSelectionRange(data, &a, &b, &c, &d) ) {
			first = terminal_text_at_column(data, a, b);
			last = terminal_text_at_column(data, c, d);
			break;
		}
	}
		/* No active selection: use the terminal caret, not the start of history. */
		/* fall through */
	case XUI_INTERNAL_TEXT_CARET:
		first = last = terminal_text_at_column(data, data->iScrollbackCount + data->iCursorY, data->iCursorX);
		break;
	case XUI_INTERNAL_TEXT_POINT: {
		terminal_text_view view;
		int row, column;
		if ( !isfinite(request->x) || !isfinite(request->y) ) return XUI_ERROR_INVALID_ARGUMENT;
		if ( !terminal_text_viewport(widget, data, &view) ) break;
		double x = fmax(view.clip.fX, fmin((double)view.clip.fX + view.clip.fW - 0.5, request->x));
		double y = fmax(view.clip.fY, fmin((double)view.clip.fY + view.clip.fH - 0.5, request->y));
		result = __xuiTerminalContentPointToCell(data, view.content,
			(float)(x - view.content.fX), (float)(y - view.content.fY), true, &row, &column);
		if ( result != XUI_OK ) return result;
		first = last = terminal_text_at_column(data, row, column);
		break;
	}
	case XUI_INTERNAL_TEXT_VISIBLE:
	case XUI_INTERNAL_TEXT_VISIBLE_NEXT:
		result = terminal_text_visible(widget, data, request, &first, &last);
		if ( result != XUI_OK ) return result;
		break;
	default:
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	else if ( request->kind == XUI_INTERNAL_TEXT_VISIBLE_NEXT ) return XUI_ERROR_NOT_FOUND;
	return xuiInternalLiveTextCreate(&data->pAccessibleText, widget, &g_terminal_text,
		first, last, request->kind, false, out);
}

static int terminal_accessible_node(xui_widget widget, xui_accessible_node_t* node)
{
	node->iRole = XUI_ACCESSIBLE_ROLE_DOCUMENT;
	node->iState |= XUI_ACCESSIBLE_STATE_READONLY | XUI_ACCESSIBLE_STATE_SELECTABLE;
	if ( !node->sName ) node->sName = "Terminal";
	(void)widget;
	return XUI_OK;
}

static void __xuiTerminalAccessibleScrollChanged(xui_widget widget, xui_terminal_data_t* data,
	const xui_scroll_model_t* before)
{
#if defined(_WIN32)
	if ( !xuiInternalScrollModelSameAccessibleMetrics(before, &data->tScroll) &&
	     xuiInternalAccessibilityQueueScrollChange(widget) ) data->tAccessibleScrollBefore = *before;
#else
	(void)widget; (void)data; (void)before;
#endif
}

#if defined(_WIN32)
static float terminal_scroll_step(xui_widget widget)
{
	return __xuiTerminalGetData(widget)->fCellHeight;
}

static int terminal_scroll_set(xui_widget widget, float x, float y)
{
	return xuiTerminalSetScrollPosition(widget, x, y);
}

static const xui_scroll_model_t* terminal_scroll_before(xui_widget widget)
{
	return &__xuiTerminalGetData(widget)->tAccessibleScrollBefore;
}

static const xui_internal_accessible_scroll_t g_terminal_scroll = {
	.snapshot = xuiTerminalGetScrollSnapshot, .lineStep = terminal_scroll_step,
	.setOffset = terminal_scroll_set, .previous = terminal_scroll_before
};
#endif

static const xui_internal_accessibility_adapter_t g_xuiTerminalAccessible = {
	.getNode = terminal_accessible_node, .createTextRange = terminal_text_range,
#if defined(_WIN32)
	.pScroll = &g_terminal_scroll
#endif
};
