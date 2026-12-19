/* Immutable input lines are shared by both projections. The match table is
 * independent of the display mode. No per-line widgets or shaped runs. */
typedef struct diff_line {
	const char* text;
	int size;
	uint32_t hash, compact;
} diff_line;

typedef struct diff_doc {
	char* bytes;
	diff_line* lines;
	int count;
} diff_doc;

typedef struct diff_rows {
	xui_diff_row_t* data;
	xui_diff_hunk_t* hunks;
	int count, changes, mode;
} diff_rows;

typedef struct diff_model {
	diff_doc left, right;
	int* mates;
	bool ignore, coarse;
	diff_rows rows;
} diff_model;

static void freeRows(diff_rows* r)
{
	xrtFree(r->data);
	xrtFree(r->hunks);
	*r = (diff_rows){0};
}

static void freeModel(diff_model* m)
{
	freeRows(&m->rows);
	xrtFree(m->left.bytes);
	xrtFree(m->left.lines);
	xrtFree(m->right.bytes);
	xrtFree(m->right.lines);
	xrtFree(m->mates);
	*m = (diff_model){0};
}

static bool spaceByte(unsigned char c) { return c == ' ' || c == '\t'; }

static int splitText(diff_doc* doc, const char* text)
{
	if (!text || !*text) return XUI_OK;
	size_t size = strlen(text);
	if (size >= INT_MAX) return XUI_ERROR_LIMIT_EXCEEDED;
	int count = 1;
	for (size_t i = 0; i < size; ++i) {
		if (text[i] == '\n' || text[i] == '\r') ++count;
		if (text[i] == '\r' && text[i+1] == '\n') ++i;
	}
	if ((size_t)count > SIZE_MAX / sizeof(diff_line)) return XUI_ERROR_LIMIT_EXCEEDED;
	doc->lines = xrtMalloc((size_t)count * sizeof(diff_line));
	doc->bytes = xrtStrDup(text);
	if (!doc->lines || !doc->bytes) return XUI_ERROR_OUT_OF_MEMORY;
	char* p = doc->bytes;
	for (int i = 0; i < count; ++i) {
		char* start = p;
		uint32_t hash = 2166136261u, compact = hash;
		while (*p && *p != '\r' && *p != '\n') {
			unsigned char c = (unsigned char)*p++;
			hash = (hash ^ c) * 16777619u;
			if (!spaceByte(c)) compact = (compact ^ c) * 16777619u;
		}
		doc->lines[i] = (diff_line){start,(int)(p-start),hash,compact};
		if (*p == '\r' && p[1] == '\n') *p++ = 0;
		if (*p) *p++ = 0;
	}
	doc->count = count;
	return XUI_OK;
}

static bool sameLine(const diff_model* m, int i, int j)
{
	const diff_line* a = m->left.lines+i;
	const diff_line* b = m->right.lines+j;
	if (!m->ignore) return a->hash == b->hash && a->size == b->size && !memcmp(a->text,b->text,a->size);
	if (a->compact != b->compact) return false;
	const char *x = a->text, *y = b->text;
	for (;;) {
		while (spaceByte(*x)) ++x;
		while (spaceByte(*y)) ++y;
		if (*x != *y) return false;
		if (!*x) return true;
		++x; ++y;
	}
}

/* Myers frontiers store only reachable parity, diagonal k = 2*j - depth.
 * Use exactly the same tie break when walking the shortest path back. */
static int parentSlot(const int* prev, int depth, int j)
{
	return !j || (j < depth && prev[j-1] < prev[j]) ? j : j-1;
}

static int matchLines(diff_model* m)
{
	int n = m->left.count, k = m->right.count, start = 0;
	if (n > INT_MAX - k) return XUI_ERROR_LIMIT_EXCEEDED;
	m->coarse = false;
	if (!n || !k) return XUI_OK;
	m->mates = xrtMalloc((size_t)n * sizeof(int));
	if (!m->mates) return XUI_ERROR_OUT_OF_MEMORY;
	while (start < n && start < k && sameLine(m,start,start)) {
		m->mates[start] = start;
		++start;
	}
	while (n > start && k > start && sameLine(m,n-1,k-1)) m->mates[--n] = --k;
	for (int i = start; i < n; ++i) m->mates[i] = -1;
	n -= start;
	k -= start;
	if (!n || !k) return XUI_OK;

	/* Bound the trace to ~4.5 MiB. On overflow, preserve both common ends
	 * and report the remaining rectangle as one conservative change. */
	enum { limit = 1536 };
	if (abs(n-k) > limit) { m->coarse = true; return XUI_OK; }
	int* trace[limit+1];
	int depth = 0, rc = XUI_OK;
	for (; depth <= limit; ++depth) {
		int* frontier = trace[depth] = xrtMalloc((size_t)(depth+1)*sizeof(int));
		if (!frontier) { rc = XUI_ERROR_OUT_OF_MEMORY; break; }
		for (int j = 0; j <= depth; ++j) {
			int x = 0;
			if (depth) {
				int parent = parentSlot(trace[depth-1],depth,j);
				x = trace[depth-1][parent] + (parent != j);
			}
			int y = x - (2*j-depth);
			while (x < n && y < k && sameLine(m,x+start,y+start)) { ++x; ++y; }
			frontier[j] = x;
			if (x < n || y < k) continue;
			for (int d = depth; d > 0; --d) {
				int p = parentSlot(trace[d-1],d,(x-y+d)/2);
				int px = trace[d-1][p], py = px - (2*p-(d-1));
				while (x > px && y > py) m->mates[start+(--x)] = start+(--y);
				x = px; y = py;
			}
			while (x > 0) { --x; m->mates[start+x] = start+x; }
			++depth;
			goto done;
		}
	}
	m->coarse = rc == XUI_OK;
done:
	for (int i = 0; i < depth; ++i) xrtFree(trace[i]);
	return rc;
}

static bool continuation(char c) { return ((unsigned char)c & 0xc0) == 0x80; }

static void markRange(xui_diff_row_t* r)
{
	const char *a = r->sLeft, *b = r->sRight;
	int prefix = 0, x = r->iLeftEnd, y = r->iRightEnd;
	while (prefix < x && prefix < y && a[prefix] == b[prefix]) ++prefix;
	while (prefix && (continuation(a[prefix]) || continuation(b[prefix]))) --prefix;
	while (x > prefix && y > prefix && a[x-1] == b[y-1]) { --x; --y; }
	while (x < r->iLeftEnd && y < r->iRightEnd && (continuation(a[x]) || continuation(b[y]))) { ++x; ++y; }
	r->iLeftStart = r->iRightStart = prefix;
	r->iLeftEnd = x;
	r->iRightEnd = y;
}

static void emitRow(diff_rows* out, const diff_model* m, int x, int y, int change)
{
	xui_diff_row_t* row = out->data + out->count++;
	*row = (xui_diff_row_t){.iHunk=change,.iLeftLine=x+1,.iRightLine=y+1};
	if (x >= 0) row->sLeft = m->left.lines[x].text;
	if (y >= 0) row->sRight = m->right.lines[y].text;
	if (change < 0) return;
	row->iKind = x < 0 ? XUI_DIFF_INSERT : y < 0 ? XUI_DIFF_DELETE : XUI_DIFF_REPLACE;
	if (x >= 0) row->iLeftEnd = m->left.lines[x].size;
	if (y >= 0) row->iRightEnd = m->right.lines[y].size;
	if (row->iKind == XUI_DIFF_REPLACE) markRange(row);
}

/* A gap between consecutive matches is one hunk. Count first so identical
 * large files allocate only equal rows, with no hunk storage. */
static int projectRows(diff_rows* out, const diff_model* m, int mode)
{
	if (mode != XUI_DIFF_UNIFIED && mode != XUI_DIFF_SIDE_BY_SIDE) return XUI_ERROR_INVALID_ARGUMENT;
	out->mode = mode;
	int n = m->left.count, k = m->right.count;
	int total = 0, changes = 0;
	for (int pass = 0; pass < 2; ++pass) {
		int x = 0, y = 0;
		for (int i = 0; i <= n; ++i) {
			int j = i == n ? k : m->mates ? m->mates[i] : -1;
			if (j < 0) continue;
			int a = i-x, b = j-y;
			int length = mode == XUI_DIFF_UNIFIED ? a+b : a > b ? a : b;
			if (!pass) {
				total += length + (i < n);
				if (length) ++changes;
			} else {
				if (length) {
					int h = out->changes++;
					out->hunks[h] = (xui_diff_hunk_t){out->count,length,x+1,a,y+1,b};
					for (int t = 0; t < length; ++t) {
						int u = mode == XUI_DIFF_UNIFIED ? t-a : t;
						emitRow(out,m,t < a ? x+t : -1,u >= 0 && u < b ? y+u : -1,h);
					}
				}
				if (i < n) emitRow(out,m,i,j,-1);
			}
			if (i == n) break;
			x = i+1; y = j+1;
		}
		if (!pass) {
			if ((size_t)total > SIZE_MAX/sizeof(*out->data) || (size_t)changes > SIZE_MAX/sizeof(*out->hunks))
				return XUI_ERROR_LIMIT_EXCEEDED;
			if (total) out->data = xrtMalloc((size_t)total * sizeof(*out->data));
			if (changes) out->hunks = xrtMalloc((size_t)changes * sizeof(*out->hunks));
			if ((total && !out->data) || (changes && !out->hunks)) return XUI_ERROR_OUT_OF_MEMORY;
		}
	}
	return XUI_OK;
}
