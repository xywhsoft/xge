/* Map the exact line supplied by the display provider. Keep bidi resolution
 * in source coordinates: a removed direction mark can separate visual runs. */
static int __xuiTextEditProjectBidiLine(xui_text_bidi bidi, size_t start, size_t end,
	const char* display, int bytes, int* source, bool* hyphen, xui_bidi_line_t* line)
{
	const char* text = xuiInternalTextBidiText(bidi) + start;
	const int length = (int)(end - start);
	int at = 0;
	for ( int i = 0; i < length; ) {
		int next = i + 1;
		while ( next < length && ((unsigned char)text[next] & 0xc0) == 0x80 ) ++next;
		int count = xuiInternalTextCopyDisplay(text + i, next - i, NULL);
		if ( count ) {
			if ( count > bytes - at || memcmp(display + at, text + i, (size_t)count) )
				return XUI_ERROR_UNSUPPORTED;
			for ( int j = 0; j < count; ++j ) source[at++] = i + j;
		}
		i = next;
	}
	if ( at < bytes ) {
		if ( bytes - at != 1 || display[at] != '-' || length < 2 ||
		     memcmp(text + length - 2, "\xc2\xad", 2) ) return XUI_ERROR_UNSUPPORTED;
		const int shy = length - 2;
		int status = xuiInternalTextBidiRestoreHyphenLevels(bidi, start, start + shy, line->levels);
		if ( status != XUI_OK ) return status;
		/* The visible replacement joins the preceding directional item, not
		 * the invisible SHY's trailing (L1-reset) run. */
		line->levels[shy] = line->levels[shy + 1] = at ? line->levels[source[at - 1]] : line->base;
		source[at++] = shy;
		*hyphen = true;
	}
	source[at] = length;
	return XUI_OK;
}

static int __xuiTextEditDisplayOffset(const int* map, int bytes, int source)
{
	if ( !map ) return source;
	int lo = 0, hi = bytes;
	while ( lo < hi ) {
		int middle = lo + (hi - lo) / 2;
		if ( map[middle] < source ) lo = middle + 1;
		else hi = middle;
	}
	return lo;
}

/* Only a displayed hyphen changes the source line's resolved run order. */
static int __xuiTextEditHyphenRuns(const xui_bidi_line_t* line, xui_bidi_run_t** output, int* count)
{
	const int length = (int)(line->end - line->start);
	int size = 1;
	for ( int i = 1; i < length; ++i ) size += line->levels[i] != line->levels[i - 1];
	if ( (size_t)size > SIZE_MAX / sizeof(**output) ) return XUI_ERROR_OUT_OF_MEMORY;
	xui_bidi_run_t* runs = xrtMalloc((size_t)size * sizeof(*runs));
	if ( !runs ) return XUI_ERROR_OUT_OF_MEMORY;
	int maxLevel = 0, minOdd = 256;
	for ( int i = 0, n = 0; i < length; ++n ) {
		int first = i++, level = line->levels[first];
		while ( i < length && line->levels[i] == level ) ++i;
		runs[n] = (xui_bidi_run_t){line->start + first, line->start + i, (uint8_t)level};
		if ( level > maxLevel ) maxLevel = level;
		if ( (level & 1) && level < minOdd ) minOdd = level;
	}
	/* UAX #9 L2, now including the replacement hyphen's restored level. */
	for ( int level = maxLevel; level >= minOdd; --level ) {
		for ( int i = 0; i < size; ) {
			if ( runs[i].level < level ) { ++i; continue; }
			int first = i++;
			while ( i < size && runs[i].level >= level ) ++i;
			for ( int a = first, b = i - 1; a < b; ++a, --b ) {
				xui_bidi_run_t swap = runs[a]; runs[a] = runs[b]; runs[b] = swap;
			}
		}
	}
	*output = runs;
	*count = size;
	return XUI_OK;
}

static int __xuiTextEditBuildProjectedBidi(xui_widget widget, xui_font font, xui_text_bidi bidi,
	size_t start, size_t end, xui_text_edit_paint_cache_t* entry)
{
	const int bytes = entry->iTextSize;
	xui_bidi_line_t line = {0};
	int status = xuiInternalTextBidiLine(bidi, start, end, &line);
	if ( status != XUI_OK ) return status;
	int* source = NULL;
	xui_bidi_run_t* hyphenRuns = NULL;
	xui_visual_bidi_line* layout = NULL;
	bool hyphen = false;
	if ( (size_t)bytes + 1 > SIZE_MAX / sizeof(*source) ||
	     !(source = xrtMalloc(((size_t)bytes + 1) * sizeof(*source))) ) {
		status = XUI_ERROR_OUT_OF_MEMORY;
		goto done;
	}
	status = __xuiTextEditProjectBidiLine(bidi, start, end, entry->sText, bytes, source, &hyphen, &line);
	if ( status != XUI_OK ) goto done;
	int count = (int)line.count;
	if ( hyphen ) {
		status = __xuiTextEditHyphenRuns(&line, &hyphenRuns, &count);
		if ( status != XUI_OK ) goto done;
	}
	const xui_bidi_run_t* runs = hyphenRuns ? hyphenRuns : line.runs;
	if ( (size_t)count > (SIZE_MAX - sizeof(*layout)) / sizeof(*layout->runs) ||
	     !(layout = xrtCalloc(1, sizeof(*layout) + (size_t)count * sizeof(*layout->runs))) ) {
		status = XUI_ERROR_OUT_OF_MEMORY;
		goto done;
	}
	entry->pBidi = layout;
	layout->logical = xrtCalloc((size_t)count, sizeof(*layout->logical));
	if ( !layout->logical ) { status = XUI_ERROR_OUT_OF_MEMORY; goto done; }
	xui_context context = widget->pContext;
	double width = 0;
	for ( int i = 0; i < count; ++i ) {
		const int first = __xuiTextEditDisplayOffset(source, bytes, (int)(runs[i].start - start));
		const int last = __xuiTextEditDisplayOffset(source, bytes, (int)(runs[i].end - start));
		if ( first == last ) continue;
		const int n = layout->count++;
		xui_visual_bidi_run* run = &layout->runs[n];
		run->first = first;
		run->last = last;
		run->rtl = (runs[i].level & 1) != 0;
		run->x = width;
		layout->logical[n] = (xui_visual_bidi_order){first, n};
		const xui_text_item_t item = {.iSize = sizeof(item), .pFont = font,
			.sText = entry->sText + run->first, .iTextSize = run->last - run->first,
			.iFlags = XUI_TEXT_SHAPE_DEFAULT | XUI_TEXT_SHAPE_RETAIN_PAINT | (run->rtl ? XUI_TEXT_SHAPE_RTL : 0)};
		status = xuiTextShape(context, &item, &run->shape);
		if ( status != XUI_OK ) goto done;
		if ( !xuiInternalContextIsValid(context) || !xuiInternalWidgetIsValid(widget) ) {
			status = XUI_ERROR_INVALID_STATE;
			goto done;
		}
		status = xuiInternalTextShapeCaretFragments(item.sText, item.iTextSize, &run->shape);
		if ( status != XUI_OK ) goto done;
		int clusters = run->shape.iClusterCount;
		run->advance = xrtCalloc((size_t)clusters + 1, sizeof(*run->advance));
		if ( !run->advance ) { status = XUI_ERROR_OUT_OF_MEMORY; goto done; }
		for ( int j = 0; j < clusters; ++j ) run->advance[j + 1] = run->advance[j] + run->shape.pClusters[j].fAdvance;
		run->width = run->advance[clusters];
		width += run->width;
		layout->height = fmaxf(layout->height, run->shape.fHeight);
	}
	qsort(layout->logical, (size_t)layout->count, sizeof(*layout->logical), xuiVisualBidiCompare);
	layout->width = (float)width;
	double logical = 0;
	for ( int i = 0; i < layout->count; ++i ) {
		xui_visual_bidi_run* run = &layout->runs[layout->logical[i].visual];
		run->logical_x = logical;
		logical += run->width;
	}
	layout->valid = true;
	entry->pDisplaySource = source;
	entry->bDisplayHyphen = hyphen;
	source = NULL;
done:
	xrtFree(source);
	xrtFree(hyphenRuns);
	xuiInternalTextBidiLineFree(&line);
	return status;
}

static int __xuiTextEditBidiDisplayOffset(const xui_text_edit_paint_cache_t* entry, int source)
{
	return __xuiTextEditDisplayOffset(entry->pDisplaySource, entry->iTextSize, source);
}

/* The map records source starts, not a single ambiguous boundary: deletion
 * can put the end of one cluster and the start of the next at the same X. */
static int __xuiTextEditSourceOffset(const xui_text_edit_paint_cache_t* entry, int display, bool trailing)
{
	if ( !entry->pDisplaySource || display < 0 ) return display;
	if ( trailing && display > 0 && !(entry->bDisplayHyphen && display == entry->iTextSize) )
		return entry->pDisplaySource[display - 1] + 1;
	return entry->pDisplaySource[display];
}

static int __xuiTextEditBidiHit(const xui_text_edit_paint_cache_t* entry, double x, bool glyph, bool* trailing)
{
	bool end;
	int at = xuiVisualBidiHitMode(entry->pBidi, x, glyph, &end);
	if ( trailing ) *trailing = end;
	return __xuiTextEditSourceOffset(entry, at, end);
}

static double __xuiTextEditBidiCaretX(const xui_text_edit_paint_cache_t* entry, int at, bool trailing)
{
	return xuiVisualBidiCaretX(entry->pBidi, __xuiTextEditBidiDisplayOffset(entry, at), trailing);
}

static bool __xuiTextEditBidiNextSpan(const xui_text_edit_paint_cache_t* entry, int a, int b,
	int* next, double* left, double* right)
{
	return xuiVisualBidiNextSpan(entry->pBidi, __xuiTextEditBidiDisplayOffset(entry, a),
		__xuiTextEditBidiDisplayOffset(entry, b), next, left, right);
}
