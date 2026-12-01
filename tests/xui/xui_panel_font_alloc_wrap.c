/* Fault-only DLL relink. Never link into a shipping DLL. */
#define XRT_MODULE_ALL
#include "extlibs/xrt/xrt.h"
#include "xui_internal.h"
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

enum { FAIL_TITLE = 1u, FAIL_RESTORE = 2u, TITLE_DIAGNOSTIC = 4u };
static _Thread_local unsigned iSlotFaults;
static _Thread_local unsigned iSlotHits;
static _Thread_local unsigned iSlotPhase;

__declspec(dllexport) unsigned xuiPanelTestFontSlotFault(unsigned iFaults)
{
	unsigned iPreviousHits = iSlotHits;
	iSlotFaults = iFaults;
	iSlotHits = 0;
	return iPreviousHits;
}

int __real_xuiInternalFontSlotBegin(xui_context, xui_font*, xui_font, bool, xui_font_slot_update_t*);
int __wrap_xuiInternalFontSlotBegin(xui_context pContext, xui_font* pSlot, xui_font pFont,
	bool bAdmitted, xui_font_slot_update_t* pUpdate)
{
	/* The test clears the Label slot: no new reference is admitted before Publish. */
	if ( pFont != NULL || !(iSlotFaults & FAIL_TITLE) )
		return __real_xuiInternalFontSlotBegin(pContext, pSlot, pFont, bAdmitted, pUpdate);
	iSlotPhase = FAIL_TITLE;
	int iStatus = __real_xuiInternalFontSlotBegin(pContext, pSlot, pFont, bAdmitted, pUpdate);
	iSlotPhase = 0;
	return iStatus;
}

int __real_xuiInternalResourceSlotRestore(xui_resource_slot_update_t*);
int __wrap_xuiInternalResourceSlotRestore(xui_resource_slot_update_t* pUpdate)
{
	if ( !(iSlotFaults & FAIL_RESTORE) ) return __real_xuiInternalResourceSlotRestore(pUpdate);
	iSlotPhase = FAIL_RESTORE;
	int iStatus = __real_xuiInternalResourceSlotRestore(pUpdate);
	iSlotPhase = 0;
	return iStatus;
}

bool __real_xrtOwnershipMutationBegin(xrtownershipscope*);
bool __wrap_xrtOwnershipMutationBegin(xrtownershipscope* pScope)
{
	if ( iSlotPhase & iSlotFaults ) {
		iSlotHits |= iSlotPhase;
		iSlotFaults &= ~iSlotPhase;
		if ( iSlotPhase == FAIL_RESTORE ) xrtSetErrorKind(XERR_RANGE);
		else if ( iSlotFaults & TITLE_DIAGNOSTIC ) xrtSetErrorKind(XERR_TYPE);
		return false;
	}
	return __real_xrtOwnershipMutationBegin(pScope);
}
