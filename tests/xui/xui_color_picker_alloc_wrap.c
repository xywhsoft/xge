/* Fault-only DLL relink; not part of the ColorPicker SDK. */
#include <stddef.h>

static _Thread_local size_t fault_size;
static _Thread_local unsigned remaining, hits;

__declspec(dllexport) unsigned xuiColorPickerTestDamageFault(size_t size, unsigned failures)
{
	unsigned previous = hits;
	fault_size = size;
	remaining = failures;
	hits = 0;
	return previous;
}

void* __real_xrtMalloc(size_t size);

void* __wrap_xrtMalloc(size_t size)
{
	if ( remaining && size == fault_size ) {
		--remaining;
		++hits;
		return NULL;
	}
	return __real_xrtMalloc(size);
}
