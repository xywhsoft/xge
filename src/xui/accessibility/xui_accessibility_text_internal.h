#ifndef XUI_ACCESSIBILITY_TEXT_INTERNAL_H
#define XUI_ACCESSIBILITY_TEXT_INTERNAL_H
#include "xui.h"

/* Platform-neutral text ranges. Offsets count UTF-8 bytes, never UTF-16
 * code units. Geometry uses XUI world coordinates and is viewport clipped.
 * Query/action methods belong to the UI thread. Retain/release may run on
 * another thread, including after the widget/context has been destroyed. */
typedef struct xui_internal_accessible_text_range xui_internal_accessible_text_range;
typedef struct xui_internal_accessible_text_ops {
    void (*retain)(xui_internal_accessible_text_range*);
    void (*release)(xui_internal_accessible_text_range*);
    int (*clone)(xui_internal_accessible_text_range*, xui_internal_accessible_text_range**);
    int (*getOffsets)(xui_internal_accessible_text_range*, uint64_t*, uint64_t*, uint64_t*);
    int (*setOffsets)(xui_internal_accessible_text_range*, uint64_t, uint64_t);
    /* bytes excludes the terminator. NULL/0 queries size. A non-NULL buffer
     * must hold bytes+1; insufficient capacity leaves it unchanged. */
    int (*getText)(xui_internal_accessible_text_range*, char*, uint64_t, uint64_t*);
    int (*getRects)(xui_internal_accessible_text_range*, xui_rect_t*, uint64_t, uint64_t*);
    int (*select)(xui_internal_accessible_text_range*);
    int (*scrollIntoView)(xui_internal_accessible_text_range*, int);
    /* Peers must belong to the same View/provider. Ordered endpoints are
     * independent of the direction in which the selection was made. */
    int (*compare)(xui_internal_accessible_text_range*, xui_internal_accessible_text_range*, int*);
    int (*compareEndpoints)(xui_internal_accessible_text_range*, int,
        xui_internal_accessible_text_range*, int, int*);
    int (*setEndpoint)(xui_internal_accessible_text_range*, int,
        xui_internal_accessible_text_range*, int);
    /* Literal UTF-8 search; no match returns OK and NULL. Case insensitive
     * search uses the same Unicode regex engine as Document FindEx. */
    int (*findText)(xui_internal_accessible_text_range*, const char*, uint64_t,
        int, int, xui_internal_accessible_text_range**);
    int (*expand)(xui_internal_accessible_text_range*, int);
    int (*move)(xui_internal_accessible_text_range*, int, int, int*);
    int (*moveEndpoint)(xui_internal_accessible_text_range*, int, int, int, int*);
    /* Optional getText with a byte cap. The result ends at a UTF-8 scalar boundary. */
    int (*getTextPrefix)(xui_internal_accessible_text_range*, uint64_t, char*, uint64_t, uint64_t*);
} xui_internal_accessible_text_ops;
struct xui_internal_accessible_text_range {
    const xui_internal_accessible_text_ops* ops;
};
enum { XUI_INTERNAL_TEXT_START = 0, XUI_INTERNAL_TEXT_END = 1 };
enum {
    XUI_INTERNAL_TEXT_GRAPHEME = 0,
    XUI_INTERNAL_TEXT_FORMAT,
    XUI_INTERNAL_TEXT_WORD,
    XUI_INTERNAL_TEXT_LINE,
    XUI_INTERNAL_TEXT_PARAGRAPH,
    XUI_INTERNAL_TEXT_PAGE,
    XUI_INTERNAL_TEXT_ALL
};
enum {
    XUI_INTERNAL_TEXT_DOCUMENT = 1,
    XUI_INTERNAL_TEXT_SELECTION,
    XUI_INTERNAL_TEXT_CARET,
    XUI_INTERNAL_TEXT_CHILD,
    XUI_INTERNAL_TEXT_POINT,
    /* Optional: one visible span, or NOT_FOUND if no text is visible. */
    XUI_INTERNAL_TEXT_VISIBLE,
    /* Optional further visible span; child is the previous logical end.
     * Return NOT_FOUND when no disjoint span follows. */
    XUI_INTERNAL_TEXT_VISIBLE_NEXT
};
typedef struct xui_internal_accessible_text_request {
    int kind;
    uint64_t child;
    double x, y;
} xui_internal_accessible_text_request;
XUI_API int xuiInternalAccessibilityCreateTextRange(xui_widget, uint64_t,
    const xui_internal_accessible_text_request*, xui_internal_accessible_text_range**);
/* Native metadata reads may omit an expensive built-in text value. Custom
 * providers still use the ordinary node contract. */
int xuiInternalAccessibilityGetMetadata(xui_widget, int, xui_accessible_node_t*);
/* Optional borrowed UTF-8 spans, split at scalar boundaries. Consume on the
 * owning UI thread without entering callbacks or changing the widget. */
int xuiInternalAccessibilityBorrowTextValue(xui_widget, uint64_t, xstrview[2]);
int xuiInternalAccessibilityEditSummary(xui_widget, xui_accessible_node_t*);
struct xui_internal_accessibility_adapter_t;
int xuiInternalCodeEditAccessibleSummary(xui_widget, xui_accessible_node_t*,
    const struct xui_internal_accessibility_adapter_t*);
int xuiInternalCodeEditAccessibleValue(xui_widget, const struct xui_internal_accessibility_adapter_t*, xstrview[2]);

typedef struct xui_live_text_owner xui_live_text_owner;
enum {
    XUI_LIVE_TEXT_AFFINITY_WRAP = 1u << 0,
    XUI_LIVE_TEXT_AFFINITY_BIDI_TRAILING = 1u << 1
};
typedef struct xui_live_text_line_query {
    xui_widget widget;
    int unit;
    int length; /* -1 uses read(); otherwise endpoints are already scalar-aligned. */
    xui_call_scope_t scope;
    void* layout;
    xui_live_text_owner* owner;
} xui_live_text_line_query;
typedef struct xui_live_text_source {
    const char* (*read)(xui_widget, int*);
    int (*rects)(xui_live_text_owner*, int, int, xui_rect_t*, uint64_t, uint64_t*);
    int (*select)(xui_live_text_owner*, int, int, bool, bool);
    int (*scroll)(xui_live_text_owner*, int, int, bool, int);
    /* A successful preparation is paired with finish, even if a step fails.
     * Directions -1, 0, 1 mean previous, enclosing start, and next. */
    int (*prepareLines)(xui_live_text_line_query*);
    int (*finishLines)(xui_live_text_line_query*, int status);
    int (*lineBoundary)(const xui_live_text_line_query*, int offset, int direction, int* boundary);
    /* Two borrowed UTF-8 slices, valid until the next document mutation. */
    int (*readSegments)(xui_widget, xstrview segments[2]);
    /* Optional visual affinity for a degenerate point or caret range. */
    int (*selectAffinity)(xui_live_text_owner*, int, int, unsigned);
    int (*scrollAffinity)(xui_live_text_owner*, int, int, unsigned, int);
} xui_live_text_source;

xui_widget xuiInternalLiveTextWidget(const xui_live_text_owner*);
uint64_t xuiInternalLiveTextScope(const xui_live_text_owner*);
int xuiInternalLiveTextCreateScoped(xui_live_text_owner**, xui_widget, uint64_t,
    const xui_live_text_source*, const char* (*)(xui_live_text_owner*, int*),
    int, int, int, unsigned, xui_internal_accessible_text_range**);
int xuiInternalLiveTextCreate(xui_live_text_owner**, xui_widget, const xui_live_text_source*,
    int first, int last, int kind, bool trailing, xui_internal_accessible_text_range**);
int xuiInternalLiveTextCreateWithAffinity(xui_live_text_owner**, xui_widget, const xui_live_text_source*,
    int first, int last, int kind, unsigned affinity, xui_internal_accessible_text_range**);
void xuiInternalLiveTextRevoke(xui_live_text_owner**);
void xuiInternalLiveTextReplace(xui_live_text_owner*, const char* old, int length,
    int start, int removed, const char* insert, int inserted);
void xuiInternalLiveTextMove(xui_live_text_owner*, int start, int length, int destination);
#endif
