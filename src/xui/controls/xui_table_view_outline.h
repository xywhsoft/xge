#ifndef XUI_TABLE_VIEW_OUTLINE_H
#define XUI_TABLE_VIEW_OUTLINE_H

#include "xui.h"

/* An optional native outline column. Keep cell text, clipping, grid lines,
 * focus and the virtual accessibility provider on the normal TableView path. */
typedef struct xui_table_view_outline_t {
	int column;
	void* user;
	int (*disabled)(void* user, int row);
	int (*draw)(void* user, int row, xui_draw_context draw, xui_rect_t cell,
		uint32_t color, xui_rect_t* text);
	/* -1 for a leaf, 0 for collapsed and 1 for expanded. */
	int (*state)(void* user, int row);
	int (*expand)(void* user, int row, int expanded);
} xui_table_view_outline_t;

int xuiInternalTableViewSetOutline(xui_widget view, const xui_table_view_outline_t* outline);
int xuiInternalTableViewSetSortIndicator(xui_widget view, int column, int descending);

#endif
