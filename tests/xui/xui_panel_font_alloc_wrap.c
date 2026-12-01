/* Fault-only DLL relink: -Wl,--wrap=xrtMalloc. Never link into a shipping DLL. */
#include <stddef.h>

static _Thread_local size_t iFaultSize;
static _Thread_local unsigned iRemaining;
static _Thread_local unsigned iHits;

__declspec(dllexport) unsigned xuiPanelTestDamageAllocationFault(size_t iSize, unsigned iFailures)
{
	unsigned iPreviousHits = iHits;
	iFaultSize = iSize;
	iRemaining = iFailures;
	iHits = 0;
	return iPreviousHits;
}

void* __real_xrtMalloc(size_t iSize);

void* __wrap_xrtMalloc(size_t iSize)
{
	if ( iRemaining != 0 && iSize == iFaultSize ) {
		--iRemaining;
		++iHits;
		return NULL;
	}
	return __real_xrtMalloc(iSize);
}
