/* Ranges retain offsets and a revocable owner, never a copy of the text. */
typedef struct xui_live_text_range xui_live_text_range;
struct xui_live_text_owner {
	atomic_uint refs;
	atomic_bool locked;
	xui_widget widget; /* Only the UI thread reads or clears this pointer. */
	const xui_live_text_source* source;
	xui_live_text_range* ranges;
	uint64_t scope;
	const char* (*readScoped)(xui_live_text_owner*, int*);
};

typedef struct live_text_view {
	const char* sText;
	const char* sTail;
	int iTextLength;
	int iSplit;
} live_text_view;
struct xui_live_text_range {
	xui_internal_accessible_text_range base;
	atomic_uint refs;
	xui_live_text_owner* owner;
	xui_live_text_range* next;
	xui_live_text_range** previous;
	int first, last;
	unsigned affinity;
	bool whole, point;
};

static const xui_internal_accessible_text_ops live_text_ops;

/* Only the list is shared with COM release threads. Endpoint queries and
 * rebasing run on the UI thread; no callbacks run with the list locked. */
static void live_text_lock(xui_live_text_owner* owner)
{
	while ( atomic_exchange_explicit(&owner->locked, true, memory_order_acquire) ) {}
}

static void live_text_unlock(xui_live_text_owner* owner)
{
	atomic_store_explicit(&owner->locked, false, memory_order_release);
}

static void live_text_rebase(xui_live_text_range* range, int start, int end, int inserted)
{
	int new_end = start + inserted;
	int delta = new_end - end;
	if ( range->first == range->last ) {
		int at = range->first;
		if ( at >= start ) at = at <= end ? new_end : at + delta;
		range->first = range->last = at;
		return;
	}
	if ( start == end ) {
		/* Insertions at the ends are outside a nonempty half-open range. */
		if ( range->first >= start ) range->first += inserted;
		if ( range->last > start ) range->last += inserted;
	} else {
		if ( range->first >= end ) range->first += delta;
		else if ( range->first > start ) range->first = start;
		if ( range->last >= end ) range->last += delta;
		else if ( range->last > start ) range->last = new_end;
	}
}

void xuiInternalLiveTextReplace(xui_live_text_owner* owner, const char* old, int length,
	int start, int removed, const char* text, int inserted)
{
	if ( !owner || atomic_load_explicit(&owner->refs, memory_order_relaxed) == 1 ) return;
	int prefix = 0, suffix = 0, common = removed < inserted ? removed : inserted;
	if ( common > 0 ) {
		old += start;
		while ( prefix < common && old[prefix] == text[prefix] ) prefix++;
		if ( prefix == removed && prefix == inserted ) return;
		/* A full assignment may have preserved text at both ends. Do not
		 * mistake matching bytes inside a UTF-8 scalar for a boundary. */
		while ( prefix > 0 && ((prefix < removed && ((unsigned char)old[prefix] & 0xc0) == 0x80) ||
			(prefix < inserted && ((unsigned char)text[prefix] & 0xc0) == 0x80)) ) prefix--;
		while ( suffix < common - prefix && old[removed - suffix - 1] == text[inserted - suffix - 1] ) suffix++;
		while ( suffix > 0 && ((unsigned char)old[removed - suffix] & 0xc0) == 0x80 ) suffix--;
	}
	length += inserted - removed;
	live_text_lock(owner);
	for ( xui_live_text_range* range = owner->ranges; range; range = range->next ) {
		if ( range->whole ) range->last = length;
		else live_text_rebase(range, start + prefix, start + removed - suffix, inserted - prefix - suffix);
	}
	live_text_unlock(owner);
}

void xuiInternalLiveTextMove(xui_live_text_owner* owner, int start, int length, int destination)
{
	if ( !owner || atomic_load_explicit(&owner->refs, memory_order_relaxed) == 1 ) return;
	int end = start + length;
	live_text_lock(owner);
	for ( xui_live_text_range* range = owner->ranges; range; range = range->next ) {
		if ( range->whole ) continue;
		if ( range->first >= start && range->last <= end &&
		     (range->first != range->last || (range->first > start && range->first < end)) ) {
			range->first += destination - start;
			range->last += destination - start;
		} else {
			live_text_rebase(range, start, end, 0);
			live_text_rebase(range, destination, destination, length);
		}
	}
	live_text_unlock(owner);
}

static const live_text_view* live_text_data(const xui_live_text_range* range, live_text_view* view)
{
	xui_live_text_owner* owner = range->owner;
	if ( !owner->widget ) return NULL;
	if ( owner->readScoped ) {
		view->sText = owner->readScoped(owner, &view->iTextLength);
		view->iSplit = view->iTextLength;
		view->sTail = NULL;
	} else if ( owner->source->readSegments ) {
		xstrview segments[2];
		if ( owner->source->readSegments(owner->widget, segments) != XUI_OK ||
		     segments[0].Size > INT_MAX || segments[1].Size > INT_MAX - segments[0].Size ) return NULL;
		view->iTextLength = (int)(segments[0].Size + segments[1].Size);
		view->sText = segments[0].Size || !segments[1].Size ? segments[0].Data : segments[1].Data;
		bool split = segments[0].Size && segments[1].Size;
		view->iSplit = split ? (int)segments[0].Size : view->iTextLength;
		view->sTail = split ? segments[1].Data : NULL;
	} else {
		view->sText = owner->source->read(owner->widget, &view->iTextLength);
		view->sTail = NULL;
		view->iSplit = view->iTextLength;
	}
	return view->sText ? view : NULL;
}

static int live_text_read_byte(void* opaque, int offset, unsigned char* byte)
{
	const live_text_view* view = opaque;
	if ( offset < 0 || offset >= view->iTextLength ) return 0;
	*byte = (unsigned char)(offset < view->iSplit ? view->sText[offset] : view->sTail[offset - view->iSplit]);
	return 1;
}

static void live_text_copy(const live_text_view* data, int a, int b, char* out)
{
	int middle = a < data->iSplit ? (b < data->iSplit ? b : data->iSplit) : a;
	if ( middle > a ) memcpy(out, data->sText + a, (size_t)(middle - a));
	if ( b > middle ) memcpy(out + (middle - a), data->sTail + (middle - data->iSplit), (size_t)(b - middle));
}

static void live_text_owner_release(xui_live_text_owner* owner)
{
	if ( atomic_fetch_sub(&owner->refs, 1) == 1 ) free(owner);
}

xui_widget xuiInternalLiveTextWidget(const xui_live_text_owner* owner)
{
	return owner->widget;
}

uint64_t xuiInternalLiveTextScope(const xui_live_text_owner* owner)
{
	return owner->scope;
}

void xuiInternalLiveTextRevoke(xui_live_text_owner** slot)
{
	xui_live_text_owner* owner = *slot;
	if ( !owner ) return;
	*slot = NULL;
	owner->widget = NULL;
	live_text_owner_release(owner);
}

static int live_text_new(xui_live_text_owner* owner, int first, int last, bool whole,
	xui_internal_accessible_text_range** out)
{
	xui_live_text_range* range = malloc(sizeof(*range));
	if ( !range ) return XUI_ERROR_OUT_OF_MEMORY;
	range->base.ops = &live_text_ops;
	atomic_init(&range->refs, 1);
	atomic_fetch_add(&owner->refs, 1);
	range->owner = owner;
	range->first = first;
	range->last = last;
	range->whole = whole;
	range->point = false;
	range->affinity = 0;
	live_text_lock(owner);
	range->next = owner->ranges;
	range->previous = &owner->ranges;
	if ( range->next ) range->next->previous = &range->next;
	owner->ranges = range;
	live_text_unlock(owner);
	*out = &range->base;
	return XUI_OK;
}

static void live_text_retain(xui_internal_accessible_text_range* base)
{
	atomic_fetch_add(&((xui_live_text_range*)base)->refs, 1);
}

static void live_text_release(xui_internal_accessible_text_range* base)
{
	xui_live_text_range* range = (xui_live_text_range*)base;
	if ( atomic_fetch_sub(&range->refs, 1) == 1 ) {
		xui_live_text_owner* owner = range->owner;
		live_text_lock(owner);
		*range->previous = range->next;
		if ( range->next ) range->next->previous = range->previous;
		live_text_unlock(owner);
		live_text_owner_release(owner);
		free(range);
	}
}

static int live_text_clamp(const live_text_view* data, uint64_t at)
{
	if ( at >= (uint64_t)data->iTextLength ) return data->iTextLength;
	while ( data->sText && at ) {
		unsigned char byte;
		if ( !live_text_read_byte((void*)data, (int)at, &byte) || (byte & 0xc0) != 0x80 ) break;
		--at;
	}
	return (int)at;
}

static int live_text_grapheme_clamp(const live_text_view* data, int offset)
{
	return data->sTail ? xuiInternalTextGraphemeClampRead(live_text_read_byte, (void*)data, data->iTextLength, offset) :
		xuiInternalTextGraphemeClamp(data->sText, data->iTextLength, offset);
}

static void live_text_bounds(const live_text_view* data,
	const xui_live_text_range* range, int* first, int* last)
{
	*first = live_text_clamp(data, (uint64_t)range->first);
	*last = live_text_clamp(data, (uint64_t)range->last);
}

static void live_text_geometry_bounds(const live_text_view* data,
	const xui_live_text_range* range, int* first, int* last)
{
	int a, b;
	live_text_bounds(data, range, &a, &b);
	/* A literal text range can split a grapheme. Painting and editing cannot. */
	*first = live_text_grapheme_clamp(data, a);
	*last = *first;
	if ( a != b ) {
		int start = live_text_grapheme_clamp(data, b);
		*last = start == b ? b : data->sTail ?
			xuiInternalTextGraphemeNextRead(live_text_read_byte, (void*)data, data->iTextLength, start) :
			xuiInternalTextGraphemeNext(data->sText, data->iTextLength, start);
	}
}

static void live_text_assign(xui_live_text_range* range, int first, int last)
{
	if ( first != range->first || last != range->last ) range->whole = range->point = false;
	range->first = first;
	range->last = last;
}

static int live_text_clone(xui_internal_accessible_text_range* base,
	xui_internal_accessible_text_range** out)
{
	xui_live_text_range* range = (xui_live_text_range*)base;
	*out = NULL;
	live_text_view view;
	if ( !live_text_data(range, &view) ) return XUI_ERROR_INVALID_STATE;
	int result = live_text_new(range->owner, range->first, range->last, range->whole, out);
	if ( result == XUI_OK ) {
		xui_live_text_range* copy = (xui_live_text_range*)*out;
		copy->point = range->point;
		copy->affinity = range->affinity;
	}
	return result;
}

static int live_text_offsets(xui_internal_accessible_text_range* base,
	uint64_t* first, uint64_t* last, uint64_t* length)
{
	xui_live_text_range* range = (xui_live_text_range*)base;
	live_text_view view;
	const live_text_view* data = live_text_data(range, &view);
	int a, b;
	if ( !data ) return XUI_ERROR_INVALID_STATE;
	live_text_bounds(data, range, &a, &b);
	*first = (uint64_t)a;
	*last = (uint64_t)b;
	*length = (uint64_t)data->iTextLength;
	return XUI_OK;
}

static int live_text_set_offsets(xui_internal_accessible_text_range* base,
	uint64_t first, uint64_t last)
{
	xui_live_text_range* range = (xui_live_text_range*)base;
	live_text_view view;
	const live_text_view* data = live_text_data(range, &view);
	if ( !data ) return XUI_ERROR_INVALID_STATE;
	if ( first > last || last > (uint64_t)data->iTextLength ) return XUI_ERROR_INVALID_ARGUMENT;
	live_text_assign(range, live_text_clamp(data, first), live_text_clamp(data, last));
	return XUI_OK;
}

static int live_text_get_prefix(xui_internal_accessible_text_range* base, uint64_t limit,
	char* buffer, uint64_t capacity, uint64_t* bytes)
{
	xui_live_text_range* range = (xui_live_text_range*)base;
	live_text_view view;
	const live_text_view* data = live_text_data(range, &view);
	int a, b;
	*bytes = 0;
	if ( !data ) return XUI_ERROR_INVALID_STATE;
	live_text_bounds(data, range, &a, &b);
	if ( limit < (uint64_t)(b - a) ) b = live_text_clamp(data, (uint64_t)a + limit);
	*bytes = (uint64_t)(b - a);
	if ( !buffer ) return XUI_OK;
	if ( capacity <= *bytes ) return XUI_ERROR_BUFFER_TOO_SMALL;
	live_text_copy(data, a, b, buffer);
	buffer[*bytes] = 0;
	return XUI_OK;
}

static int live_text_get(xui_internal_accessible_text_range* base, char* buffer,
	uint64_t capacity, uint64_t* bytes)
{
	return live_text_get_prefix(base, UINT64_MAX, buffer, capacity, bytes);
}

static int live_text_peers(xui_live_text_range* range,
	xui_internal_accessible_text_range* other, int a[2], int b[2])
{
	live_text_view view;
	const live_text_view* data = live_text_data(range, &view);
	if ( !data ) return XUI_ERROR_INVALID_STATE;
	if ( !other || other->ops != &live_text_ops ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_live_text_range* peer = (xui_live_text_range*)other;
	if ( peer->owner != range->owner )
		return peer->owner->widget ? XUI_ERROR_INVALID_ARGUMENT : XUI_ERROR_INVALID_STATE;
	live_text_bounds(data, range, a, a + 1);
	live_text_bounds(data, peer, b, b + 1);
	return XUI_OK;
}

static int live_text_compare(xui_internal_accessible_text_range* base,
	xui_internal_accessible_text_range* other, int* equal)
{
	int a[2], b[2];
	int result = live_text_peers((xui_live_text_range*)base, other, a, b);
	if ( result == XUI_OK ) *equal = a[0] == b[0] && a[1] == b[1];
	return result;
}

static int live_text_compare_endpoints(xui_internal_accessible_text_range* base, int edge,
	xui_internal_accessible_text_range* other, int peer_edge, int* order)
{
	int a[2], b[2];
	if ( (unsigned)edge > 1 || (unsigned)peer_edge > 1 ) return XUI_ERROR_INVALID_ARGUMENT;
	int result = live_text_peers((xui_live_text_range*)base, other, a, b);
	if ( result == XUI_OK ) *order = (a[edge] > b[peer_edge]) - (a[edge] < b[peer_edge]);
	return result;
}

static void live_text_assign_edge(xui_live_text_range* range, int a, int b, int edge, int at)
{
	if ( edge == XUI_INTERNAL_TEXT_START ) { a = at; if ( b < a ) b = a; }
	else { b = at; if ( a > b ) a = b; }
	live_text_assign(range, a, b);
}

static int live_text_set_endpoint(xui_internal_accessible_text_range* base, int edge,
	xui_internal_accessible_text_range* other, int peer_edge)
{
	xui_live_text_range* range = (xui_live_text_range*)base;
	int a[2], b[2];
	if ( (unsigned)edge > 1 || (unsigned)peer_edge > 1 ) return XUI_ERROR_INVALID_ARGUMENT;
	int result = live_text_peers(range, other, a, b);
	if ( result == XUI_OK ) live_text_assign_edge(range, a[0], a[1], edge, b[peer_edge]);
	return result;
}

static int live_text_is_line_unit(int unit)
{
	return unit == XUI_INTERNAL_TEXT_LINE || unit == XUI_INTERNAL_TEXT_PARAGRAPH;
}

typedef struct live_text_walk {
	xui_live_text_line_query line;
	live_text_view view;
	const xui_live_text_source* source;
	int status;
} live_text_walk;

static int live_text_walk_finish(live_text_walk* walk)
{
	return walk->source && walk->source->finishLines ?
		walk->source->finishLines(&walk->line, walk->status) : walk->status;
}

static int live_text_walk_begin(xui_live_text_range* range, int unit, live_text_walk* walk)
{
	xui_live_text_owner* owner = range->owner;
	if ( !owner->widget ) return XUI_ERROR_INVALID_STATE;
	if ( (unsigned)unit > XUI_INTERNAL_TEXT_ALL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( owner->readScoped && unit == XUI_INTERNAL_TEXT_FORMAT ) unit = XUI_INTERNAL_TEXT_WORD;
	walk->line.widget = owner->widget;
	walk->line.owner = owner;
	walk->line.unit = unit;
	walk->line.length = -1;
	if ( live_text_is_line_unit(unit) ) {
		walk->source = owner->source;
		if ( walk->source->prepareLines ) {
			walk->status = walk->source->prepareLines(&walk->line);
			if ( walk->status != XUI_OK ) return walk->status;
		}
	}
	if ( walk->line.length >= 0 ) walk->view.iTextLength = walk->line.length;
	else if ( !live_text_data(range, &walk->view) ) {
		walk->status = XUI_ERROR_INVALID_STATE;
		return live_text_walk_finish(walk);
	}
	return XUI_OK;
}

static int live_text_walk_line(live_text_walk* walk, int at, int direction)
{
	int boundary = at;
	walk->status = walk->source->lineBoundary(&walk->line, at, direction, &boundary);
	if ( walk->status == XUI_OK && (boundary < 0 || boundary > walk->view.iTextLength ||
	     (direction > 0 ? boundary < at : boundary > at)) ) walk->status = XUI_ERROR_INVALID_STATE;
	return boundary;
}

static int live_text_step(live_text_walk* walk, int at, bool forward)
{
	if ( walk->status != XUI_OK ) return at;
	const char* text = walk->view.sText;
	int length = walk->view.iTextLength, unit = walk->line.unit;
	if ( walk->view.sTail ) {
		if ( unit == XUI_INTERNAL_TEXT_GRAPHEME ) return forward ?
			xuiInternalTextGraphemeNextRead(live_text_read_byte, &walk->view, length, at) :
			xuiInternalTextGraphemePrevRead(live_text_read_byte, &walk->view, length, at);
		if ( unit == XUI_INTERNAL_TEXT_WORD ) return forward ?
			xuiInternalTextWordNextRead(live_text_read_byte, &walk->view, length, at, XUI_INTERNAL_WORD_NATURAL) :
			xuiInternalTextWordPrevRead(live_text_read_byte, &walk->view, length, at, XUI_INTERNAL_WORD_NATURAL);
	}
	if ( unit == XUI_INTERNAL_TEXT_GRAPHEME )
		return forward ? xuiInternalTextGraphemeNext(text, length, at) : xuiInternalTextGraphemePrev(text, length, at);
	if ( unit == XUI_INTERNAL_TEXT_WORD )
		return forward ? xuiInternalTextWordNext(text, length, at, XUI_INTERNAL_WORD_NATURAL) :
			xuiInternalTextWordPrev(text, length, at, XUI_INTERNAL_WORD_NATURAL);
	if ( walk->source && walk->source->lineBoundary )
		return live_text_walk_line(walk, at, forward ? 1 : -1);
	return forward ? length : 0; /* A single-line source has one run of every larger unit. */
}

static int live_text_unit_start(live_text_walk* walk, int at)
{
	const live_text_view* data = &walk->view;
	int unit = walk->line.unit;
	if ( unit == XUI_INTERNAL_TEXT_GRAPHEME )
		return at == data->iTextLength ? live_text_step(walk, at, false) :
			live_text_grapheme_clamp(data, at);
	if ( unit == XUI_INTERNAL_TEXT_WORD ) {
		int first, last;
		xui_internal_word_kind_t kind = data->sTail ?
			xuiInternalTextWordRangeRead(live_text_read_byte, &walk->view, data->iTextLength, at,
				XUI_INTERNAL_WORD_NATURAL, &first, &last) :
			xuiInternalTextWordRange(data->sText, data->iTextLength, at, XUI_INTERNAL_WORD_NATURAL, &first, &last);
		if ( kind == XUI_INTERNAL_WORD_TEXT ) return first;
		return live_text_step(walk, at, false);
	}
	if ( walk->source && walk->source->lineBoundary ) return live_text_walk_line(walk, at, 0);
	return 0;
}

static int live_text_expand(xui_internal_accessible_text_range* base, int unit)
{
	xui_live_text_range* range = (xui_live_text_range*)base;
	live_text_walk walk = {0};
	int result = live_text_walk_begin(range, unit, &walk);
	if ( result != XUI_OK ) return result;
	int first = live_text_unit_start(&walk, live_text_clamp(&walk.view, (uint64_t)range->first));
	int last = live_text_step(&walk, first, true);
	if ( walk.status == XUI_OK ) live_text_assign(range, first, last);
	return live_text_walk_finish(&walk);
}

static int live_text_move_common(xui_internal_accessible_text_range* base, int edge,
	int unit, int count, int* moved)
{
	xui_live_text_range* range = (xui_live_text_range*)base;
	*moved = 0;
	if ( !count ) {
		if ( !range->owner->widget ) return XUI_ERROR_INVALID_STATE;
		return (unsigned)unit <= XUI_INTERNAL_TEXT_ALL ? XUI_OK : XUI_ERROR_INVALID_ARGUMENT;
	}
	live_text_walk walk = {0};
	int result = live_text_walk_begin(range, unit, &walk);
	if ( result != XUI_OK ) return result;
	int a, b, steps = 0;
	live_text_bounds(&walk.view, range, &a, &b);
	int at = edge == XUI_INTERNAL_TEXT_END ? b : a;
	if ( edge < 0 && a != b ) at = live_text_unit_start(&walk, at);
	while ( walk.status == XUI_OK && steps != count ) {
		int next = live_text_step(&walk, at, count > 0);
		if ( walk.status != XUI_OK || next == at ||
		     (edge < 0 && a != b && next == walk.view.iTextLength) ) break;
		at = next;
		steps += count > 0 ? 1 : -1;
	}
	if ( walk.status == XUI_OK && steps ) {
		if ( edge < 0 ) {
			int end = a == b ? at : live_text_step(&walk, at, true);
			if ( walk.status == XUI_OK ) live_text_assign(range, at, end);
		} else live_text_assign_edge(range, a, b, edge, at);
	}
	result = live_text_walk_finish(&walk);
	if ( result == XUI_OK ) *moved = steps;
	return result;
}

static int live_text_move(xui_internal_accessible_text_range* base, int unit, int count, int* moved)
{
	return live_text_move_common(base, -1, unit, count, moved);
}

static int live_text_move_endpoint(xui_internal_accessible_text_range* base, int edge,
	int unit, int count, int* moved)
{
	if ( (unsigned)edge > 1 ) return XUI_ERROR_INVALID_ARGUMENT;
	return live_text_move_common(base, edge, unit, count, moved);
}

static int live_text_find(xui_internal_accessible_text_range* base, const char* needle,
	uint64_t bytes, int backward, int ignore_case, xui_internal_accessible_text_range** out)
{
	xui_live_text_range* range = (xui_live_text_range*)base;
	live_text_view view;
	const live_text_view* data = live_text_data(range, &view);
	int a, b, first = -1, last = -1, result = XUI_OK;
	size_t escaped_bytes, offset = 0;
	xregexconfig config;
	*out = NULL;
	if ( !data ) return XUI_ERROR_INVALID_STATE;
	if ( !needle || !bytes || bytes > SIZE_MAX ) return XUI_ERROR_INVALID_ARGUMENT;
	live_text_bounds(data, range, &a, &b);
	if ( a == b ) return XUI_OK;
	char* escaped = xrtRegexEscape((xstrview){needle, (size_t)bytes}, &escaped_bytes);
	if ( !escaped ) return XUI_ERROR_OUT_OF_MEMORY;
	xrtRegexConfigInit(&config);
	if ( ignore_case ) config.Flags |= XREGEX_IGNORE_CASE;
	xregex* regex = xrtRegexCompileConfig((xstrview){escaped, escaped_bytes}, &config);
	xrtFree(escaped);
	if ( !regex ) return XUI_ERROR_INVALID_STATE;
	xregexmatcher* matcher = xrtRegexMatcherCreate(regex);
	xrtRegexRelease(regex);
	if ( !matcher ) return XUI_ERROR_OUT_OF_MEMORY;
	char* flat = NULL;
	xstrview text = {NULL, (size_t)(b - a)};
	if ( b <= data->iSplit ) text.Data = data->sText + a;
	else if ( a >= data->iSplit ) text.Data = data->sTail + (a - data->iSplit);
	else {
		flat = malloc(text.Size);
		if ( !flat ) { xrtRegexMatcherFree(matcher); return XUI_ERROR_OUT_OF_MEMORY; }
		live_text_copy(data, a, b, flat);
		text.Data = flat;
	}
	for (;;) {
		xregexcapture match = {0};
		xregexresult state = xrtRegexMatcherFind(matcher, text, offset);
		if ( state == XREGEX_NONE ) break;
		if ( state != XREGEX_MATCH || !xrtRegexMatcherCapture(matcher, 0, &match) ||
		     !match.Matched || match.Span.Begin >= match.Span.End || match.Span.End > text.Size ) {
			result = XUI_ERROR_INVALID_STATE;
			break;
		}
		int start = a + (int)match.Span.Begin, end = a + (int)match.Span.End;
		if ( live_text_clamp(data, (uint64_t)start) == start &&
		     live_text_clamp(data, (uint64_t)end) == end ) {
			first = start;
			last = end;
			if ( !backward ) break;
		}
		/* Advance by a scalar to preserve overlapping matches, even within one grapheme. */
		offset = match.Span.Begin + 1;
		while ( offset < text.Size && ((unsigned char)data->sText[a + offset] & 0xc0) == 0x80 ) ++offset;
		if ( offset >= text.Size ) break;
	}
	xrtRegexMatcherFree(matcher);
	free(flat);
	return result == XUI_OK && first >= 0 ? live_text_new(range->owner, first, last, false, out) : result;
}

static int live_text_rects(xui_internal_accessible_text_range* base,
	xui_rect_t* out, uint64_t capacity, uint64_t* count)
{
	xui_live_text_range* range = (xui_live_text_range*)base;
	live_text_view view;
	int first, last;
	*count = 0;
	if ( !live_text_data(range, &view) ) return XUI_ERROR_INVALID_STATE;
	live_text_geometry_bounds(&view, range, &first, &last);
	return range->owner->source->rects(range->owner, first, last, out, capacity, count);
}

static int live_text_select(xui_internal_accessible_text_range* base)
{
	xui_live_text_range* range = (xui_live_text_range*)base;
	live_text_view view;
	int first, last;
	if ( !live_text_data(range, &view) ) return XUI_ERROR_INVALID_STATE;
	live_text_geometry_bounds(&view, range, &first, &last);
	const xui_live_text_source* source = range->owner->source;
	if ( source->selectAffinity )
		return source->selectAffinity(range->owner, first, last, range->point ? range->affinity : 0);
	return source->select(range->owner, first, last, range->point,
		(range->affinity & XUI_LIVE_TEXT_AFFINITY_WRAP) != 0);
}

static int live_text_scroll(xui_internal_accessible_text_range* base, int align_top)
{
	xui_live_text_range* range = (xui_live_text_range*)base;
	live_text_view view;
	int first, last;
	if ( !live_text_data(range, &view) ) return XUI_ERROR_INVALID_STATE;
	live_text_geometry_bounds(&view, range, &first, &last);
	const xui_live_text_source* source = range->owner->source;
	unsigned affinity = range->point ? range->affinity : 0;
	if ( source->scrollAffinity ) return source->scrollAffinity(range->owner, first, last, affinity, align_top);
	return source->scroll(range->owner, first, last, (affinity & XUI_LIVE_TEXT_AFFINITY_WRAP) != 0, align_top);
}

static const xui_internal_accessible_text_ops live_text_ops = {
	.retain = live_text_retain, .release = live_text_release, .clone = live_text_clone,
	.getOffsets = live_text_offsets, .setOffsets = live_text_set_offsets, .getText = live_text_get,
	.getRects = live_text_rects, .select = live_text_select, .scrollIntoView = live_text_scroll,
	.compare = live_text_compare, .compareEndpoints = live_text_compare_endpoints,
	.setEndpoint = live_text_set_endpoint, .findText = live_text_find, .expand = live_text_expand,
	.move = live_text_move, .moveEndpoint = live_text_move_endpoint, .getTextPrefix = live_text_get_prefix
};

int xuiInternalLiveTextCreateScoped(xui_live_text_owner** slot, xui_widget widget, uint64_t scope,
	const xui_live_text_source* source, const char* (*readScoped)(xui_live_text_owner*, int*),
	int first, int last, int kind, unsigned affinity,
	xui_internal_accessible_text_range** out)
{
	if ( !*slot ) {
		xui_live_text_owner* owner = malloc(sizeof(*owner));
		if ( !owner ) return XUI_ERROR_OUT_OF_MEMORY;
		atomic_init(&owner->refs, 1);
		atomic_init(&owner->locked, false);
		owner->widget = widget;
		owner->source = source;
		owner->ranges = NULL;
		owner->scope = scope;
		owner->readScoped = readScoped;
		*slot = owner;
	}
	int result = live_text_new(*slot, first, last, kind == XUI_INTERNAL_TEXT_DOCUMENT, out);
	if ( result == XUI_OK && (kind == XUI_INTERNAL_TEXT_POINT || kind == XUI_INTERNAL_TEXT_CARET) ) {
		xui_live_text_range* range = (xui_live_text_range*)*out;
		range->point = true;
		range->affinity = affinity;
	}
	return result;
}

int xuiInternalLiveTextCreateWithAffinity(xui_live_text_owner** slot, xui_widget widget,
	const xui_live_text_source* source, int first, int last, int kind, unsigned affinity,
	xui_internal_accessible_text_range** out)
{
	return xuiInternalLiveTextCreateScoped(slot, widget, 0, source, NULL,
		first, last, kind, affinity, out);
}

int xuiInternalLiveTextCreate(xui_live_text_owner** slot, xui_widget widget,
	const xui_live_text_source* source, int first, int last, int kind, bool trailing,
	xui_internal_accessible_text_range** out)
{
	return xuiInternalLiveTextCreateWithAffinity(slot, widget, source, first, last, kind,
		trailing ? XUI_LIVE_TEXT_AFFINITY_WRAP : 0, out);
}
