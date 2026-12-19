#ifndef XUI_UNICODE_CORE_H
#define XUI_UNICODE_CORE_H
#include <stdint.h>
#include <stddef.h>

/* Decode one scalar. End of input or malformed UTF-8 leaves the cursor unchanged. */
static inline uint32_t xuiInternalUtf8NextScalar(const void* source, size_t bytes, size_t* at)
{
	const unsigned char* text = (const unsigned char*)source;
	size_t start = *at;
	uint32_t cp;
	unsigned n, i;
	if ( start >= bytes ) return UINT32_MAX;
	cp = text[start];
	if ( cp < 0x80 ) { (*at)++; return cp; }
	if ( cp >= 0xc2 && cp <= 0xdf ) { n = 2; cp &= 31; }
	else if ( cp >= 0xe0 && cp <= 0xef ) { n = 3; cp &= 15; }
	else if ( cp >= 0xf0 && cp <= 0xf4 ) { n = 4; cp &= 7; }
	else return UINT32_MAX;
	if ( n > bytes - start ) return UINT32_MAX;
	for ( i = 1; i < n; i++ ) {
		if ( (text[start + i] & 0xc0) != 0x80 ) return UINT32_MAX;
		cp = (cp << 6) | (text[start + i] & 63);
	}
	if ( (n == 3 && cp < 0x800) || (n == 4 && cp < 0x10000) ||
	     cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff) ) return UINT32_MAX;
	*at += n;
	return cp;
}


/* Window-independent UTF-8 navigation shared by Document and XUI widgets. */
typedef int (*xui_internal_text_read_proc)(void* user, int offset, unsigned char* byte);
typedef int (*xui_internal_text_read64_proc)(void* user, int64_t offset, unsigned char* byte);

typedef enum xui_internal_word_policy_t {
    XUI_INTERNAL_WORD_NATURAL = 0,
    XUI_INTERNAL_WORD_IDENTIFIER,
    XUI_INTERNAL_WORD_TERMINAL
} xui_internal_word_policy_t;

typedef enum xui_internal_word_kind_t {
    XUI_INTERNAL_WORD_SPACE = 0,
    XUI_INTERNAL_WORD_TEXT,
    XUI_INTERNAL_WORD_SYMBOL
} xui_internal_word_kind_t;

int xuiInternalTextGraphemeNextRead(xui_internal_text_read_proc onRead, void* user, int length, int offset);
int xuiInternalTextGraphemePrevRead(xui_internal_text_read_proc onRead, void* user, int length, int offset);
int xuiInternalTextGraphemeClampRead(xui_internal_text_read_proc onRead, void* user, int length, int offset);
int xuiInternalTextGraphemeNext(const char* text, int length, int offset);
int xuiInternalTextGraphemePrev(const char* text, int length, int offset);
int xuiInternalTextGraphemeClamp(const char* text, int length, int offset);
int xuiInternalTextWordBoundaryRead(xui_internal_text_read_proc onRead, void* user,
    int length, int offset, xui_internal_word_policy_t policy);
xui_internal_word_kind_t xuiInternalTextWordRangeRead(xui_internal_text_read_proc onRead,
    void* user, int length, int offset, xui_internal_word_policy_t policy,
    int* start, int* end);
int xuiInternalTextWordPrevRead(xui_internal_text_read_proc onRead, void* user,
    int length, int offset, xui_internal_word_policy_t policy);
int xuiInternalTextWordNextRead(xui_internal_text_read_proc onRead, void* user,
    int length, int offset, xui_internal_word_policy_t policy);
int xuiInternalTextWordBoundary(const char* text, int length, int offset,
    xui_internal_word_policy_t policy);
xui_internal_word_kind_t xuiInternalTextWordRange(const char* text, int length,
    int offset, xui_internal_word_policy_t policy, int* start, int* end);
int xuiInternalTextWordPrev(const char* text, int length, int offset,
    xui_internal_word_policy_t policy);
int xuiInternalTextWordNext(const char* text, int length, int offset,
    xui_internal_word_policy_t policy);

/* Same Unicode boundary engine, with signed 64-bit offsets. Read callbacks
 * are never called outside [0,length). No allocation or contiguous input is
 * required, so Document piece stores can use this without narrowing offsets. */
int64_t xuiInternalTextGraphemeNext64Read(xui_internal_text_read64_proc, void*, int64_t, int64_t);
int64_t xuiInternalTextGraphemePrev64Read(xui_internal_text_read64_proc, void*, int64_t, int64_t);
int64_t xuiInternalTextGraphemeClamp64Read(xui_internal_text_read64_proc, void*, int64_t, int64_t);
int xuiInternalTextWordBoundary64Read(xui_internal_text_read64_proc, void*, int64_t, int64_t,
    xui_internal_word_policy_t);
xui_internal_word_kind_t xuiInternalTextWordRange64Read(xui_internal_text_read64_proc, void*,
    int64_t, int64_t, xui_internal_word_policy_t, int64_t*, int64_t*);
int64_t xuiInternalTextWordPrev64Read(xui_internal_text_read64_proc, void*, int64_t, int64_t,
    xui_internal_word_policy_t);
int64_t xuiInternalTextWordNext64Read(xui_internal_text_read64_proc, void*, int64_t, int64_t,
    xui_internal_word_policy_t);

#endif
