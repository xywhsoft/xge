/* Only linked into the two fault-injected audit DLLs. */
#define XRT_MODULE_ALL
#include "extlibs/xrt/xrt.h"
#include "xui.h"
#include <string.h>

enum { LABEL = 1, BINDING, ADMISSION, RESIZE, RESIZE_AFTER_COPY };
typedef void (*observe_proc)(void);
static _Thread_local unsigned mode, hits, labelCopies, liveLabels;
static _Thread_local void* labels[16];
static _Thread_local observe_proc observe;

__declspec(dllexport) unsigned xuiCascaderTestFault(unsigned next, observe_proc probe)
{
	unsigned previous = hits;
	hits = 0;
	labelCopies = 0;
	mode = next;
	observe = probe;
	return previous;
}

__declspec(dllexport) unsigned xuiCascaderTestLiveLabels(void)
{
	return liveLabels;
}

char* __real_xrtStrDup(const char* text);
char* __wrap_xrtStrDup(const char* text)
{
	if ( text == NULL || strncmp(text, "Round51 owned ", 14) != 0 ) return __real_xrtStrDup(text);
	if ( mode == LABEL && ++labelCopies == 2 ) {
		mode = 0;
		++hits;
		return NULL;
	}
	char* copy = __real_xrtStrDup(text);
	if ( copy && liveLabels < sizeof(labels) / sizeof(labels[0]) ) labels[liveLabels++] = copy;
	return copy;
}

void __real_xrtFree(void* pointer);
void __wrap_xrtFree(void* pointer)
{
	for ( unsigned i = 0; i < liveLabels; ++i ) {
		if ( labels[i] == pointer ) {
			labels[i] = labels[--liveLabels];
			break;
		}
	}
	__real_xrtFree(pointer);
}

void* __real_xrtCalloc(size_t count, size_t size);
void* __wrap_xrtCalloc(size_t count, size_t size)
{
	if ( mode == BINDING ) {
		mode = 0;
		++hits;
		return NULL;
	}
	return __real_xrtCalloc(count, size);
}

bool __real_xrtOwnershipMutationBegin(xrtownershipscope* scope);
bool __wrap_xrtOwnershipMutationBegin(xrtownershipscope* scope)
{
	if ( mode == ADMISSION ) {
		mode = 0;
		++hits;
		return false;
	}
	return __real_xrtOwnershipMutationBegin(scope);
}

int __real_xuiScrollViewSetContentSize(xui_widget widget, float width, float height);
int __wrap_xuiScrollViewSetContentSize(xui_widget widget, float width, float height)
{
	if ( mode == RESIZE || (mode == RESIZE_AFTER_COPY && liveLabels == 2) ) {
		mode = 0;
		++hits;
		if ( observe ) observe();
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	return __real_xuiScrollViewSetContentSize(widget, width, height);
}
