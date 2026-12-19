/* Geometry and paint for a Unicode visual line, shared by the text inputs. */
typedef struct {
	int first, last;
	bool rtl;
	double x, width, logical_x;
	xui_text_shape_t shape;
	double* advance;
} xui_visual_bidi_run;

typedef struct {
	int first, visual;
} xui_visual_bidi_order;

typedef struct xui_visual_bidi_line {
	int count;
	bool valid;
	float width, height;
	xui_visual_bidi_order* logical;
	xui_visual_bidi_run runs[];
} xui_visual_bidi_line;

static inline bool xuiVisualBidiCandidate(const char* text, int bytes)
{
	for ( int i = 0; text && i < bytes; ++i )
		if ( (unsigned char)text[i] >= 0x80 )
			return xuiInternalTextBidiNeedsAnalysis(text, (size_t)bytes) != 0;
	return false;
}

static inline int xuiVisualBidiReady(const xui_visual_bidi_line* layout, bool managed)
{
	for ( int i = 0; layout && i < layout->count; ++i ) {
		int result = xuiInternalTextShapeReady(&layout->runs[i].shape, managed);
		if ( result != XUI_OK ) return result;
	}
	return XUI_OK;
}

static inline bool xuiVisualBidiTraceOwnership(const xui_visual_bidi_line* layout, xrtownershipvisitor visit, void* user)
{
	for ( int i = 0; layout && i < layout->count; ++i )
		if ( !xuiInternalTextShapeTraceOwnership(&layout->runs[i].shape, visit, user) ) return false;
	return true;
}

static inline void xuiVisualBidiCleanup(xui_context context, xui_visual_bidi_line** slot,
	xui_cleanup_receipt_t* receipt, bool defer)
{
	xui_visual_bidi_line* layout = *slot;
	if ( !layout ) return;
	bool complete = true;
	layout->valid = false;
	for ( int i = 0; i < layout->count; ++i ) {
		xui_visual_bidi_run* run = &layout->runs[i];
		bool consumed = false, called = false;
		int status = xuiInternalTextShapeFreeOutcome(&run->shape, &consumed, &called);
		if ( called ) xuiInternalContextCleanupOutcome(context, status, &receipt->status, &receipt->error);
		else if ( !defer || consumed || (status != XUI_ERROR_BUSY && status != XUI_STATUS_DEFERRED) )
			xuiInternalCleanupAdd(receipt, status);
		if ( consumed ) { xrtFree(run->advance); run->advance = NULL; }
		else complete = false;
	}
	if ( complete ) {
		xrtFree(layout->logical);
		xrtFree(layout);
		*slot = NULL;
	}
}

static inline int xuiVisualBidiCompare(const void* a, const void* b)
{
	int first = ((const xui_visual_bidi_order*)a)->first;
	int second = ((const xui_visual_bidi_order*)b)->first;
	return (first > second) - (first < second);
}

/* The analysis belongs to the physical paragraph. Shape one visual row with
 * paragraph direction and keep its byte offsets relative to that row. */
static inline int xuiVisualBidiBuild(xui_widget widget, xui_font font, const char* text,
	xui_text_bidi bidi, size_t start, size_t end, xui_visual_bidi_line** slot)
{
	xui_bidi_line_t line = {0};
	xui_visual_bidi_line* layout = NULL;
	xui_context context = widget->pContext;
	double width = 0;
	int result = xuiInternalTextBidiLine(bidi, start, end, &line);
	if ( result == XUI_OK && (!line.count || line.count > (SIZE_MAX - sizeof(*layout)) / sizeof(*layout->runs)) )
		result = XUI_ERROR_UNSUPPORTED;
	if ( result == XUI_OK ) {
		layout = xrtCalloc(1, sizeof(*layout) + line.count * sizeof(*layout->runs));
		if ( !layout ) result = XUI_ERROR_OUT_OF_MEMORY;
	}
	if ( result == XUI_OK ) {
		*slot = layout;
		layout->logical = xrtCalloc(line.count, sizeof(*layout->logical));
		if ( !layout->logical ) result = XUI_ERROR_OUT_OF_MEMORY;
	}
	for ( size_t i = 0; result == XUI_OK && i < line.count; ++i ) {
		xui_visual_bidi_run* run = &layout->runs[i];
		run->first = (int)(line.runs[i].start - start);
		run->last = (int)(line.runs[i].end - start);
		run->rtl = (line.runs[i].level & 1) != 0;
		run->x = width;
		layout->logical[i] = (xui_visual_bidi_order){run->first, (int)i};
		layout->count = (int)i + 1;
		xui_text_item_t item = {.iSize=sizeof(item), .pFont=font, .sText=text + start + run->first,
			.iTextSize=run->last - run->first, .iFlags=XUI_TEXT_SHAPE_DEFAULT | XUI_TEXT_SHAPE_RETAIN_PAINT |
				(run->rtl ? XUI_TEXT_SHAPE_RTL : 0)};
		result = xuiTextShape(context, &item, &run->shape);
		if ( result != XUI_OK ) break;
		if ( !xuiInternalContextIsValid(context) || !xuiInternalWidgetIsValid(widget) ) {
			result = XUI_ERROR_INVALID_STATE;
			break;
		}
		result = xuiInternalTextShapeCaretFragments(item.sText, item.iTextSize, &run->shape);
		if ( result != XUI_OK ) break;
		int count = run->shape.iClusterCount;
		run->advance = xrtCalloc((size_t)count + 1, sizeof(*run->advance));
		if ( !run->advance ) { result = XUI_ERROR_OUT_OF_MEMORY; break; }
		for ( int j = 0; j < count; ++j ) run->advance[j + 1] = run->advance[j] + run->shape.pClusters[j].fAdvance;
		run->width = run->advance[count];
		width += run->width;
		layout->height = fmaxf(layout->height, run->shape.fHeight);
	}
	xuiInternalTextBidiLineFree(&line);
	if ( result == XUI_OK ) {
		qsort(layout->logical, (size_t)layout->count, sizeof(*layout->logical), xuiVisualBidiCompare);
		double logical_x = 0;
		for ( int i = 0; i < layout->count; ++i ) {
			xui_visual_bidi_run* run = &layout->runs[layout->logical[i].visual];
			run->logical_x = logical_x;
			logical_x += run->width;
		}
		layout->width = (float)width;
		layout->valid = true;
	} else if ( layout ) {
		xui_cleanup_receipt_t receipt = {0};
		xuiInternalCleanupStart(&receipt, result);
		xuiVisualBidiCleanup(context, slot, &receipt, false);
		result = xuiInternalCleanupEnd(NULL, &receipt);
	}
	return result;
}

static inline int xuiVisualBidiClusterAfter(const xui_visual_bidi_run* run, int bytes)
{
	int lo = 0, hi = run->shape.iClusterCount;
	while ( lo < hi ) {
		int middle = lo + (hi - lo) / 2;
		if ( run->shape.pClusters[middle].iTextEnd <= bytes ) lo = middle + 1;
		else hi = middle;
	}
	return lo;
}

static inline double xuiVisualBidiRunX(const xui_visual_bidi_run* run, int at)
{
	double advance = run->advance[xuiVisualBidiClusterAfter(run, at - run->first)];
	return run->x + (run->rtl ? run->width - advance : advance);
}

static inline int xuiVisualBidiRunAt(const xui_visual_bidi_line* layout, int at, bool trailing)
{
	int lo = 0, hi = layout->count;
	while ( lo < hi ) {
		int middle = lo + (hi - lo) / 2;
		int first = layout->logical[middle].first;
		if ( first < at || (first == at && !trailing) ) lo = middle + 1;
		else hi = middle;
	}
	return layout->logical[lo > 0 ? lo - 1 : 0].visual;
}

static inline double xuiVisualBidiCaretX(const xui_visual_bidi_line* layout, int at, bool trailing)
{
	return xuiVisualBidiRunX(&layout->runs[xuiVisualBidiRunAt(layout, at, trailing)], at);
}

static inline double xuiVisualBidiLogicalAdvance(const xui_visual_bidi_line* layout, int at)
{
	const xui_visual_bidi_run* run = &layout->runs[xuiVisualBidiRunAt(layout, at, false)];
	return run->logical_x + run->advance[xuiVisualBidiClusterAfter(run, at - run->first)];
}

static inline int xuiVisualBidiRunAtX(const xui_visual_bidi_line* layout, double x)
{
	int lo = 0, hi = layout->count - 1;
	while ( lo < hi ) {
		int middle = lo + (hi - lo) / 2;
		const xui_visual_bidi_run* run = &layout->runs[middle];
		if ( x >= run->x + run->width ) lo = middle + 1;
		else hi = middle;
	}
	return lo;
}

static inline int xuiVisualBidiClusterAtX(const xui_visual_bidi_run* run, double x)
{
	int lo = 0, hi = run->shape.iClusterCount - 1;
	while ( lo < hi ) {
		int middle = lo + (hi - lo) / 2;
		if ( x >= run->advance[middle + 1] ) lo = middle + 1;
		else hi = middle;
	}
	return lo;
}

static inline int xuiVisualBidiHitMode(const xui_visual_bidi_line* layout, double x, bool glyph, bool* trailing)
{
	const xui_visual_bidi_run* run = &layout->runs[xuiVisualBidiRunAtX(layout, x)];
	if ( !run->shape.iClusterCount ) {
		if ( trailing ) *trailing = false;
		return run->first;
	}
	double local = run->rtl ? run->x + run->width - x : x - run->x;
	int index = xuiVisualBidiClusterAtX(run, local);
	const xui_text_cluster_t* cluster = &run->shape.pClusters[index];
	bool end = !glyph && local >= (run->advance[index] + run->advance[index + 1]) * .5;
	if ( trailing ) *trailing = end;
	return run->first + (end ? cluster->iTextEnd : cluster->iTextStart);
}

static inline int xuiVisualBidiHit(const xui_visual_bidi_line* layout, double x, bool* trailing)
{
	return xuiVisualBidiHitMode(layout, x, false, trailing);
}

static inline bool xuiVisualBidiRunSpan(const xui_visual_bidi_run* run, int a, int b,
	double* left, double* right)
{
	if ( a < run->first ) a = run->first;
	if ( b > run->last ) b = run->last;
	if ( a >= b ) return false;
	double x = xuiVisualBidiRunX(run, a), y = xuiVisualBidiRunX(run, b);
	*left = fmin(x, y);
	*right = fmax(x, y);
	return *left < *right;
}

static inline bool xuiVisualBidiNextSpan(const xui_visual_bidi_line* layout, int a, int b,
	int* next, double* left, double* right)
{
	bool found = false;
	while ( *next < layout->count ) {
		double x, y;
		if ( xuiVisualBidiRunSpan(&layout->runs[*next], a, b, &x, &y) ) {
			if ( found && x > *right ) break;
			if ( !found ) *left = x;
			*right = y;
			found = true;
		}
		++*next;
	}
	return found;
}

static inline bool xuiVisualBidiVisible(const xui_visual_bidi_line* layout, double left, double right,
	int after, int* first, int* last)
{
	bool found = false;
	int lo = 0, hi = layout->count;
	while ( lo < hi ) {
		int middle = lo + (hi - lo) / 2;
		if ( layout->runs[layout->logical[middle].visual].last <= after ) lo = middle + 1;
		else hi = middle;
	}
	for ( int i = lo; i < layout->count; ++i ) {
		const xui_visual_bidi_run* run = &layout->runs[layout->logical[i].visual];
		double x = fmax(left, run->x) - run->x, y = fmin(right, run->x + run->width) - run->x;
		if ( x >= y ) continue;
		double from = run->rtl ? run->width - y : x;
		double to = run->rtl ? run->width - x : y;
		int a = run->first + run->shape.pClusters[xuiVisualBidiClusterAtX(run, from)].iTextStart;
		int b = run->first + run->shape.pClusters[xuiVisualBidiClusterAtX(run, nextafter(to, from))].iTextEnd;
		if ( a < after ) a = after;
		if ( a >= b ) continue;
		if ( found && a > *last ) break;
		if ( !found ) *first = a;
		*last = b;
		found = true;
	}
	return found;
}

static inline int xuiVisualBidiStep(const xui_visual_bidi_line* layout, int offset,
	bool to_right, bool* trailing)
{
	int index = xuiVisualBidiRunAt(layout, offset, *trailing);
	for ( ; index >= 0 && index < layout->count; index += to_right ? 1 : -1 ) {
		const xui_visual_bidi_run* run = &layout->runs[index];
		bool forward = to_right != run->rtl;
		int at = offset;
		if ( at < run->first || at > run->last ) at = forward ? run->first : run->last;
		int cluster = xuiVisualBidiClusterAfter(run, at - run->first);
		if ( forward && cluster < run->shape.iClusterCount ) {
			*trailing = true;
			return run->first + run->shape.pClusters[cluster].iTextEnd;
		}
		if ( !forward && cluster > 0 ) {
			*trailing = false;
			return run->first + run->shape.pClusters[cluster - 1].iTextStart;
		}
		/* Adjacent visual runs can share a physical edge but not its logical offset. */
		offset = -1;
	}
	return -1;
}

static inline int xuiVisualBidiDrawSpans(xui_proxy proxy, xui_draw_context draw, const xui_visual_bidi_line* layout,
	xui_font font, const char* text, xui_rect_t content, double origin, float top, uint32_t color, bool center,
	const xui_text_paint_span_t* spans, int spanCount)
{
	xui_rect_t previous;
	int had_clip;
	int result = xuiInternalDrawClipGet(proxy, draw, &previous, &had_clip);
	if ( result != XUI_OK ) return result;
	xui_rect_t clip = had_clip ? xuiInternalRectIntersect(previous, content) : content;
	if ( clip.fW <= 0 || clip.fH <= 0 ) return XUI_OK;
	result = xuiInternalDrawClipSet(proxy, draw, clip);
	if ( result != XUI_OK ) return result;
	int first = xuiVisualBidiRunAtX(layout, clip.fX - origin - 1);
	for ( int i = first; i < layout->count; ++i ) {
		const xui_visual_bidi_run* run = &layout->runs[i];
		if ( origin + run->x > (double)clip.fX + clip.fW ) break;
		if ( run->width <= 0 ) continue;
		xui_rect_t rect = xuiInternalRectFromFloatNearest((float)(origin + run->x),
			top + (center ? (content.fH - run->shape.fHeight) * .5f : 0),
			(float)ceil(run->width), (float)ceil(run->shape.fHeight));
		uint32_t flags = run->rtl ? XUI_TEXT_RTL : 0;
		result = XUI_ERROR_UNSUPPORTED;
		xui_text_paint_span_t local[128];
		int localCount = 0;
		for ( int j = 0; j < spanCount && localCount < (int)(sizeof(local) / sizeof(local[0])); ++j ) {
			int a = spans[j].iStart > run->first ? spans[j].iStart : run->first;
			int b = spans[j].iEnd < run->last ? spans[j].iEnd : run->last;
			if ( a < b ) local[localCount++] = (xui_text_paint_span_t){sizeof(*local), a - run->first,
				b - run->first, spans[j].iColor};
		}
		if ( run->shape.pPaint && localCount && proxy->drawTextShapeRangeSpans )
			result = xuiInternalXgeDrawTextShapeRangeSpans(proxy, draw, &run->shape, 0, run->last - run->first,
				rect, color, flags, 0.0f, local, localCount);
		else if ( run->shape.pPaint && !localCount && proxy->drawTextShapeRange )
			result = xuiInternalXgeDrawTextShapeRange(proxy, draw, &run->shape, 0, run->last - run->first,
				rect, color, flags);
		if ( result == XUI_ERROR_UNSUPPORTED ) {
			xui_text_item_t item = {.iSize=sizeof(item), .pFont=font, .sText=text + run->first,
				.iTextSize=run->last - run->first,
				.iFlags=XUI_TEXT_SHAPE_DEFAULT | (run->rtl ? XUI_TEXT_SHAPE_RTL : 0)};
			result = localCount && proxy->drawTextSpans ?
				xuiInternalDrawTextSpans(proxy, draw, &item, rect, color, flags, local, localCount) :
				xuiInternalDrawText(proxy, draw, &item, rect, color, flags);
		}
		if ( result != XUI_OK ) break;
	}
	int restore = had_clip ? xuiInternalDrawClipSet(proxy, draw, previous) : xuiInternalDrawClipClear(proxy, draw);
	return result == XUI_OK ? restore : result;
}

static inline int xuiVisualBidiDraw(xui_proxy proxy, xui_draw_context draw, const xui_visual_bidi_line* layout,
	xui_font font, const char* text, xui_rect_t content, double origin, float top, uint32_t color, bool center)
{
	return xuiVisualBidiDrawSpans(proxy, draw, layout, font, text, content, origin, top, color, center, NULL, 0);
}
