/* A single line in visual order. Bytes and advances inside each run stay in
 * logical order; only the conversion to or from the physical axis is reversed. */
typedef struct {
	int first, last;
	bool rtl;
	double x, width;
	xui_text_shape_t shape;
	double* advance;
} xui_input_bidi_run;

typedef struct {
	int first, visual;
} xui_input_bidi_order;

struct xui_input_bidi_layout {
	xui_font font;
	uint32_t version, composition, dpi;
	int bytes, count;
	bool composing, valid;
	float width, height;
	xui_input_bidi_order* logical;
	xui_input_bidi_run runs[];
};

static bool __xuiInputBidiCandidate(const char* text, int bytes)
{
	for ( int i = 0; text && i < bytes; ++i )
		if ( (unsigned char)text[i] >= 0x80 )
			return xuiInternalTextBidiNeedsAnalysis(text, (size_t)bytes) != 0;
	return false;
}

static int __xuiInputBidiReady(const xui_input_bidi_layout* layout, bool managed)
{
	for ( int i = 0; layout && i < layout->count; ++i ) {
		int result = xuiInternalTextShapeReady(&layout->runs[i].shape, managed);
		if ( result != XUI_OK ) return result;
	}
	return XUI_OK;
}

static void __xuiInputBidiCleanup(xui_widget widget, xui_input_data_t* data,
	xui_cleanup_receipt_t* receipt, bool defer)
{
	xui_input_bidi_layout* layout = data->pBidiLayout;
	if ( !layout ) return;
	bool complete = true;
	layout->valid = false;
	for ( int i = 0; i < layout->count; ++i ) {
		xui_input_bidi_run* run = &layout->runs[i];
		bool consumed = false, called = false;
		int status = xuiInternalTextShapeFreeOutcome(&run->shape, &consumed, &called);
		if ( called ) xuiInternalContextCleanupOutcome(widget->pContext, status, &receipt->status, &receipt->error);
		else if ( !defer || consumed || (status != XUI_ERROR_BUSY && status != XUI_STATUS_DEFERRED) )
			xuiInternalCleanupAdd(receipt, status);
		if ( consumed ) { xrtFree(run->advance); run->advance = NULL; }
		else complete = false;
	}
	if ( complete ) {
		xrtFree(layout->logical);
		xrtFree(layout);
		data->pBidiLayout = NULL;
	}
}

static int __xuiInputBidiCompare(const void* a, const void* b)
{
	int first = ((const xui_input_bidi_order*)a)->first;
	int second = ((const xui_input_bidi_order*)b)->first;
	return (first > second) - (first < second);
}

static int __xuiInputBidiBuild(xui_widget widget, xui_input_data_t* data,
	xui_font font, const char* text, int bytes)
{
	xui_text_bidi bidi = NULL;
	xui_bidi_line_t line = {0};
	xui_input_bidi_layout* layout = NULL;
	xui_context context = widget->pContext;
	double width = 0;
	int result = xuiInternalTextBidiCreate(text, (size_t)bytes, XUI_BIDI_AUTO_LTR, &bidi);
	if ( result == XUI_OK && xuiInternalTextBidiParagraphCount(bidi) == 1 )
		result = xuiInternalTextBidiLine(bidi, 0, (size_t)bytes, &line);
	if ( result == XUI_OK && (!line.count || line.count > (SIZE_MAX - sizeof(*layout)) / sizeof(*layout->runs)) )
		result = XUI_ERROR_UNSUPPORTED;
	if ( result == XUI_OK ) {
		layout = xrtCalloc(1, sizeof(*layout) + line.count * sizeof(*layout->runs));
		if ( !layout ) result = XUI_ERROR_OUT_OF_MEMORY;
	}
	if ( result == XUI_OK ) {
		data->pBidiLayout = layout;
		layout->logical = xrtCalloc(line.count, sizeof(*layout->logical));
		if ( !layout->logical ) result = XUI_ERROR_OUT_OF_MEMORY;
	}
	for ( size_t i = 0; result == XUI_OK && i < line.count; ++i ) {
		xui_input_bidi_run* run = &layout->runs[i];
		run->first = (int)line.runs[i].start;
		run->last = (int)line.runs[i].end;
		run->rtl = (line.runs[i].level & 1) != 0;
		run->x = width;
		layout->logical[i] = (xui_input_bidi_order){run->first, (int)i};
		layout->count = (int)i + 1;
		xui_text_item_t item = {.iSize=sizeof(item), .pFont=font, .sText=text + run->first,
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
	xuiInternalTextBidiFree(bidi);
	if ( result == XUI_OK ) {
		qsort(layout->logical, (size_t)layout->count, sizeof(*layout->logical), __xuiInputBidiCompare);
		layout->version = data->iTextVersion;
		layout->composing = data->bImeComposing != 0;
		layout->composition = data->iBidiImeVersion;
		layout->dpi = context->iDpiGeneration;
		layout->font = font;
		layout->bytes = bytes;
		layout->width = (float)width;
		layout->valid = true;
	} else if ( layout ) {
		xui_cleanup_receipt_t receipt = {0};
		xuiInternalCleanupStart(&receipt, result);
		__xuiInputBidiCleanup(widget, data, &receipt, false);
		result = xuiInternalCleanupEnd(NULL, &receipt);
	}
	return result;
}

static const xui_input_bidi_layout* __xuiInputBidiEnsure(xui_widget widget, xui_input_data_t* data,
	xui_font font, const char* display)
{
	if ( !font || !display || data->bPassword || data->bBidiBuilding ||
	     (!data->bMaybeBidi && !data->bImeMaybeBidi) ) return NULL;
	bool composing = data->bImeComposing != 0;
	const xui_input_bidi_layout* layout = data->pBidiLayout;
	if ( layout && layout->valid && layout->version == data->iTextVersion && layout->composing == composing &&
	     (!composing || layout->composition == data->iBidiImeVersion) && layout->font == font &&
	     layout->dpi == widget->pContext->iDpiGeneration ) return layout;
	xui_proxy proxy = xuiInternalContextGetProxy(widget->pContext);
	xui_proxy_caps_t caps;
	if ( !proxy || !proxy->drawText || !proxy->drawClipGet || !proxy->drawClipSet || !proxy->drawClipClear ||
	     xuiGetProxyCaps(widget->pContext, &caps) != XUI_OK || !(caps.iCaps & XUI_PROXY_CAP_TEXT_RTL) ) return NULL;
	int bytes = composing ? (int)strlen(display) : data->iTextLength;
	if ( !__xuiInputBidiCandidate(display, bytes) ) {
		if ( !composing ) data->bMaybeBidi = false;
		return NULL;
	}
	if ( __xuiInputBidiReady(layout, widget->pContext->pOwnedProxy != NULL) != XUI_OK ) return NULL;
	int updating = data->bTextUpdating;
	if ( !updating ) data->bTextUpdating = 2;
	data->bBidiBuilding = true;
	xui_cleanup_receipt_t receipt = {0};
	xuiInternalCleanupStart(&receipt, XUI_OK);
	__xuiInputBidiCleanup(widget, data, &receipt, false);
	int result = xuiInternalCleanupEnd(NULL, &receipt);
	if ( result == XUI_OK && !data->pBidiLayout && xuiInternalWidgetIsValid(widget) )
		result = __xuiInputBidiBuild(widget, data, font, display, bytes);
	data->bBidiBuilding = false;
	data->bTextUpdating = updating;
	return result == XUI_OK && data->pBidiLayout && data->pBidiLayout->valid ? data->pBidiLayout : NULL;
}

static int __xuiInputBidiClusterAfter(const xui_input_bidi_run* run, int bytes)
{
	int lo = 0, hi = run->shape.iClusterCount;
	while ( lo < hi ) {
		int middle = lo + (hi - lo) / 2;
		if ( run->shape.pClusters[middle].iTextEnd <= bytes ) lo = middle + 1;
		else hi = middle;
	}
	return lo;
}

static double __xuiInputBidiRunX(const xui_input_bidi_run* run, int at)
{
	double advance = run->advance[__xuiInputBidiClusterAfter(run, at - run->first)];
	return run->x + (run->rtl ? run->width - advance : advance);
}

static int __xuiInputBidiRunAt(const xui_input_bidi_layout* layout, int at, bool trailing)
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

static double __xuiInputBidiCaretX(const xui_input_bidi_layout* layout, int at, bool trailing)
{
	return __xuiInputBidiRunX(&layout->runs[__xuiInputBidiRunAt(layout, at, trailing)], at);
}

static int __xuiInputBidiRunAtX(const xui_input_bidi_layout* layout, double x)
{
	int lo = 0, hi = layout->count - 1;
	while ( lo < hi ) {
		int middle = lo + (hi - lo) / 2;
		const xui_input_bidi_run* run = &layout->runs[middle];
		if ( x >= run->x + run->width ) lo = middle + 1;
		else hi = middle;
	}
	return lo;
}

static int __xuiInputBidiClusterAtX(const xui_input_bidi_run* run, double x)
{
	int lo = 0, hi = run->shape.iClusterCount - 1;
	while ( lo < hi ) {
		int middle = lo + (hi - lo) / 2;
		if ( x >= run->advance[middle + 1] ) lo = middle + 1;
		else hi = middle;
	}
	return lo;
}

static int __xuiInputBidiHit(const xui_input_bidi_layout* layout, double x, bool* trailing)
{
	const xui_input_bidi_run* run = &layout->runs[__xuiInputBidiRunAtX(layout, x)];
	double local = run->rtl ? run->x + run->width - x : x - run->x;
	int index = __xuiInputBidiClusterAtX(run, local);
	const xui_text_cluster_t* cluster = &run->shape.pClusters[index];
	bool end = local >= (run->advance[index] + run->advance[index + 1]) * .5;
	if ( trailing ) *trailing = end;
	return run->first + (end ? cluster->iTextEnd : cluster->iTextStart);
}

static bool __xuiInputBidiRunSpan(const xui_input_bidi_run* run, int a, int b,
	double* left, double* right)
{
	if ( a < run->first ) a = run->first;
	if ( b > run->last ) b = run->last;
	if ( a >= b ) return false;
	double x = __xuiInputBidiRunX(run, a), y = __xuiInputBidiRunX(run, b);
	*left = fmin(x, y);
	*right = fmax(x, y);
	return *left < *right;
}

static bool __xuiInputBidiNextSpan(const xui_input_bidi_layout* layout, int a, int b,
	int* next, double* left, double* right)
{
	bool found = false;
	while ( *next < layout->count ) {
		double x, y;
		if ( __xuiInputBidiRunSpan(&layout->runs[*next], a, b, &x, &y) ) {
			if ( found && x > *right ) break;
			if ( !found ) *left = x;
			*right = y;
			found = true;
		}
		++*next;
	}
	return found;
}

static bool __xuiInputBidiVisible(const xui_input_bidi_layout* layout, double left, double right,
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
		const xui_input_bidi_run* run = &layout->runs[layout->logical[i].visual];
		double x = fmax(left, run->x) - run->x, y = fmin(right, run->x + run->width) - run->x;
		if ( x >= y ) continue;
		double from = run->rtl ? run->width - y : x;
		double to = run->rtl ? run->width - x : y;
		int a = run->first + run->shape.pClusters[__xuiInputBidiClusterAtX(run, from)].iTextStart;
		int b = run->first + run->shape.pClusters[__xuiInputBidiClusterAtX(run, nextafter(to, from))].iTextEnd;
		if ( a < after ) a = after;
		if ( a >= b ) continue;
		if ( found && a > *last ) break;
		if ( !found ) *first = a;
		*last = b;
		found = true;
	}
	return found;
}

static int __xuiInputBidiStep(const xui_input_bidi_layout* layout, int offset,
	bool to_right, bool* trailing)
{
	int index = __xuiInputBidiRunAt(layout, offset, *trailing);
	for ( ; index >= 0 && index < layout->count; index += to_right ? 1 : -1 ) {
		const xui_input_bidi_run* run = &layout->runs[index];
		bool forward = to_right != run->rtl;
		int at = offset;
		if ( at < run->first || at > run->last ) at = forward ? run->first : run->last;
		int cluster = __xuiInputBidiClusterAfter(run, at - run->first);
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

static int __xuiInputBidiDraw(xui_proxy proxy, xui_draw_context draw, const xui_input_bidi_layout* layout,
	xui_font font, const char* text, xui_rect_t content, double origin, uint32_t color)
{
	xui_rect_t previous;
	int had_clip;
	int result = proxy->drawClipGet(proxy, draw, &previous, &had_clip);
	if ( result != XUI_OK ) return result;
	xui_rect_t clip = had_clip ? xuiInternalRectIntersect(previous, content) : content;
	if ( clip.fW <= 0 || clip.fH <= 0 ) return XUI_OK;
	result = proxy->drawClipSet(proxy, draw, clip);
	if ( result != XUI_OK ) return result;
	int first = __xuiInputBidiRunAtX(layout, clip.fX - origin - 1);
	for ( int i = first; i < layout->count; ++i ) {
		const xui_input_bidi_run* run = &layout->runs[i];
		if ( origin + run->x > (double)clip.fX + clip.fW ) break;
		if ( run->width <= 0 ) continue;
		xui_rect_t rect = xuiInternalRectFromFloatNearest((float)(origin + run->x),
			content.fY + (content.fH - run->shape.fHeight) * .5f,
			(float)ceil(run->width), (float)ceil(run->shape.fHeight));
		uint32_t flags = run->rtl ? XUI_TEXT_RTL : 0;
		result = XUI_ERROR_UNSUPPORTED;
		if ( run->shape.pPaint && proxy->drawTextShapeRange )
			result = proxy->drawTextShapeRange(proxy, draw, &run->shape, 0, run->last - run->first,
				rect, color, flags);
		if ( result == XUI_ERROR_UNSUPPORTED ) {
			xui_text_item_t item = {.iSize=sizeof(item), .pFont=font, .sText=text + run->first,
				.iTextSize=run->last - run->first,
				.iFlags=XUI_TEXT_SHAPE_DEFAULT | (run->rtl ? XUI_TEXT_SHAPE_RTL : 0)};
			result = proxy->drawText(proxy, draw, &item, rect, color, flags);
		}
		if ( result != XUI_OK ) break;
	}
	int restore = had_clip ? proxy->drawClipSet(proxy, draw, previous) : proxy->drawClipClear(proxy, draw);
	return result == XUI_OK ? restore : result;
}
