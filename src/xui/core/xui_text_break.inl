/* Private libunibreak 8.0 inclusion. See extlibs/libunibreak/README.xui.md.
 * Keep upstream sources unmodified and their external names out of XUI's ABI. */
#define unibreak_version __xuiUbVersion
#define ub_get_next_char_utf8 __xuiUbNext8
#define ub_get_next_char_utf16 __xuiUbNext16
#define ub_get_next_char_utf32 __xuiUbNext32
#define ub_bsearch __xuiUbSearch
#define lb_prop_supplementary __xuiUbSupplementary
#define lb_prop_supplementary_len __xuiUbSupplementaryCount
#define lb_prop_bmp __xuiUbBmp
#define lb_prop_lang_map __xuiUbLanguages
#define lb_init_break_context __xuiUbInit
#define lb_process_next_char __xuiUbProcess
#define set_linebreaks __xuiUbLineBreaks
#define init_linebreak __xuiUbInitLine
#define set_linebreaks_utf8 __xuiUbLine8
#define set_linebreaks_utf16 __xuiUbLine16
#define set_linebreaks_utf32 __xuiUbLine32
#define set_linebreaks_utf8_per_code_point __xuiUbLine8Points
#define set_linebreaks_utf16_per_code_point __xuiUbLine16Points
#define is_line_breakable __xuiUbPair
#define ub_get_char_eaw_class __xuiUbEastAsianWidth
#define ub_is_op_east_asian __xuiUbEastAsianOpen
#define ub_is_extended_pictographic __xuiUbPictographic

#include "extlibs/libunibreak/src/unibreakbase.c"
#include "extlibs/libunibreak/src/unibreakdef.c"
#include "extlibs/libunibreak/src/linebreakdata.c"
#include "extlibs/libunibreak/src/linebreakdef.c"
#include "extlibs/libunibreak/src/eastasianwidthdef.c"
#include "extlibs/libunibreak/src/emojidef.c"
#include "extlibs/libunibreak/src/linebreak.c"
#include "extlibs/libunibreak/src/graphemebreak.h"
#include "xge_unicode_grapheme.h"

static void set_graphemebreaks(const void* text, size_t size, char* map, get_next_char_t decode)
{
	__xgeGraphemeMap(text, size, map, decode);
}

#undef unibreak_version
#undef ub_get_next_char_utf8
#undef ub_get_next_char_utf16
#undef ub_get_next_char_utf32
#undef ub_bsearch
#undef lb_prop_supplementary
#undef lb_prop_supplementary_len
#undef lb_prop_bmp
#undef lb_prop_lang_map
#undef lb_init_break_context
#undef lb_process_next_char
#undef set_linebreaks
#undef init_linebreak
#undef set_linebreaks_utf8
#undef set_linebreaks_utf16
#undef set_linebreaks_utf32
#undef set_linebreaks_utf8_per_code_point
#undef set_linebreaks_utf16_per_code_point
#undef is_line_breakable
#undef ub_get_char_eaw_class
#undef ub_is_op_east_asian
#undef ub_is_extended_pictographic

#ifndef XUI_TEXT_BREAK_TEST_COUNT
#define XUI_TEXT_BREAK_TEST_COUNT(field, count) ((void)0)
#endif

#ifndef XUI_TEXT_BREAK_FLAGS_DEFINED
enum {
	XUI_LB_GRAPHEME = 1,
	XUI_LB_NORMAL = 2,
	XUI_LB_EMERGENCY = 4,
	XUI_LB_HARD = 8,
	XUI_LB_INVISIBLE = 16,
	XUI_LB_SOFT_HYPHEN = 32,
	XUI_LB_HYPHEN_USED = 64,
	XUI_LB_HARD_END = 128
};
#endif

static utf32_t __xuiTextBreakDecode(const void* pText, size_t iSize, size_t* pAt)
{
	uint32_t iScalar;
	XUI_TEXT_BREAK_TEST_COUNT(iDecode, 1);
	iScalar = xuiInternalUtf8NextScalar(pText, iSize, pAt);
	if ( iScalar != UINT32_MAX ) return iScalar;
	if ( *pAt >= iSize ) return EOS;
	/* Text layout substitutes one replacement character per malformed byte. */
	(*pAt)++;
	return 0xfffdu;
}

static int __xuiTextBreakLetter(enum LineBreakClass iClass)
{
	return iClass == LBP_AL || iClass == LBP_HL || iClass == LBP_NU;
}

static enum LineBreakClass __xuiTextBreakClass(utf32_t iScalar)
{
	/* Default language with strict CJ handling, identical to the map pass. */
	return resolve_lb_class(get_char_lb_class_default(iScalar), false, true, iScalar);
}

typedef struct xui_text_projection_info_t {
	int iHiddenBytes, iFormats;
	bool bSoftHyphen;
} xui_text_projection_info_t;

static int __xuiTextBreakMap(const char* sText, int iSize, unsigned char* pMap,
	xui_text_projection_info_t* pInfo)
{
	enum LineBreakClass iPrevious = LBP_Undefined;
	xge_grapheme_state_t state = {0};
	size_t iAt = 0, i;
	if ( iSize <= 0 ) return XUI_OK;
	/* Both maps describe the boundary after each byte. Translate in place
	 * before adding XUI's control and emergency break flags. */
	__xuiUbLineBreaks(sText, (size_t)iSize, "-strict", LBOT_PER_CODE_UNIT,
		(char*)pMap + 1, __xuiTextBreakDecode);
	for ( i = 1; i <= (size_t)iSize; i++ ) {
		XUI_TEXT_BREAK_TEST_COUNT(iMap, 1);
		pMap[i] = (pMap[i] != LINEBREAK_NOBREAK && pMap[i] != LINEBREAK_INSIDEACHAR) ? XUI_LB_NORMAL : 0;
	}
	pMap[iSize] |= XUI_LB_GRAPHEME; /* GB2 */
	while ( iAt < (size_t)iSize ) {
		size_t iStart = iAt, j;
		utf32_t iScalar = __xuiTextBreakDecode(sText, (size_t)iSize, &iAt);
		/* Printable ASCII has the default grapheme property. Still advance
		 * the state for adjacent combining marks and prepending characters. */
		uint8_t property = iScalar >= 0x20 && iScalar < 0x7f ? XGE_GB_OTHER : __xgeGraphemeProperty(iScalar);
		if ( __xgeGraphemePush(&state, property) ) {
			if ( iStart ) pMap[iStart] |= XUI_LB_GRAPHEME;
		} else pMap[iStart] &= (unsigned char)~XUI_LB_NORMAL;
		/* Match the full engine's default-language, strict LB1 resolution.
		 * In particular SA marks resolve to CM, using upstream category data. */
		enum LineBreakClass iClass = __xuiTextBreakClass(iScalar);
		XUI_TEXT_BREAK_TEST_COUNT(iProperties, 1);
		/* Tailoring is class-based, never a hand-maintained punctuation list. */
		if ( (pMap[iStart] & XUI_LB_GRAPHEME) && __xuiTextBreakLetter(iPrevious) &&
		     __xuiTextBreakLetter(iClass) ) pMap[iStart] |= XUI_LB_EMERGENCY;
		if ( iClass == LBP_BK || iClass == LBP_NL || iClass == LBP_CR || iClass == LBP_LF ) {
			pMap[iStart] |= XUI_LB_HARD;
			if ( !(iClass == LBP_CR && iAt < (size_t)iSize && sText[iAt] == '\n') )
				pMap[iAt] |= XUI_LB_HARD_END;
		}
        if ( iScalar == 0xadu || iScalar == 0x200bu || iScalar == 0x2060u || iScalar == 0xfeffu ||
             iScalar == 0x61cu || iScalar == 0x200eu || iScalar == 0x200fu ||
             (iScalar >= 0x202au && iScalar <= 0x202eu) ||
             (iScalar >= 0x2066u && iScalar <= 0x2069u) ) {
			if ( iScalar == 0xadu ) pMap[iAt] |= XUI_LB_SOFT_HYPHEN;
			if ( pInfo ) {
				pInfo->iHiddenBytes += (int)(iAt - iStart);
				pInfo->iFormats++;
				if ( iScalar == 0xadu ) pInfo->bSoftHyphen = true;
			}
			for ( j = iStart; j < iAt; j++ ) pMap[j] |= XUI_LB_INVISIBLE;
		}
		if ( iClass != LBP_CM ) iPrevious = iClass;
	}
	return XUI_OK;
}
