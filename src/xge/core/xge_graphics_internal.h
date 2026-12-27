#ifndef XGE_GRAPHICS_INTERNAL_H
#define XGE_GRAPHICS_INTERNAL_H
#include "xge.h"
/* Single-line, cluster-aligned slice of a retained RTL glyph run. */
#define XGE_DRAW_INTERNAL_RTL_RANGE 0x80000000u
/* A logical cluster may contain several glyphs. Keep their visual order
 * within the cluster and never group through an explicit line break. */
static inline float xgeInternalGlyphClusterAdvance(const xge_glyph_run_t* run, int first, int* end)
{
	const xge_glyph_position_t* glyph = run->pGlyphs + first;
	float advance = glyph->fAdvanceX;
	int i = first + 1;
	while ( i < run->iGlyphCount && !(run->pGlyphs[i].iFlags & XGE_GLYPH_POSITION_LINE_BREAK) &&
	        run->pGlyphs[i].iCluster == glyph->iCluster && run->pGlyphs[i].iClusterEnd == glyph->iClusterEnd )
		advance += run->pGlyphs[i++].fAdvanceX;
	*end = i;
	return advance;
}
/* Built-in native owners only. The pair must enclose creation and the actual
 * final storage release, including resources retaining that owner's backend. */
XGE_API int xgeInternalGraphicsOwnerAcquire(void);
XGE_API int xgeInternalGraphicsOwnerRelease(void);
#if defined(XGE_STATIC_BUILD) && XGE_ENABLE_EMOJI
void xgeInternalEnableImplicitBuiltinEmoji(void);
#endif
#endif
