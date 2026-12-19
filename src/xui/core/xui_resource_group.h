#ifndef XUI_RESOURCE_GROUP_INTERNAL_H
#define XUI_RESOURCE_GROUP_INTERNAL_H
#include "xui.h"
#include <stddef.h>

/* Group and handles have one allocation each. Their storage is always
 * released through XGE on the thread that acquired the graphics owner. */
typedef struct xui_resource_group_t* xui_resource_group;
typedef bool (*xui_payload_ready_proc)(const void*);
enum { XUI_OWNED_GROUP=1, XUI_OWNED_FONT=2, XUI_OWNED_SURFACE=3, XUI_OWNED_DRAW=4, XUI_OWNED_TEXT_SHAPE=5 };
typedef int (*xui_owned_payload_finalize_proc)(xui_resource_group,void*);
typedef struct xui_owned_resource_t {
    _Alignas(max_align_t) uint32_t iMagic;
    uint16_t iKind;
    size_t iReferences,iOwners,iPins;
    const void* pClaim;
    /* Clear quarantines this exact owning slot; Finish consumes it. */
    xui_resource_group pGroup;
    xui_owned_payload_finalize_proc onFinalize;
    uint64_t iCreatorThread;
    /* Mutable fields above are protected by Mutation/Freeze then tLock.
     * Readiness uses the published atomic state without taking the lock. */
    xatomic32 tState,tLock;
    /* Deferred draws retain the final scope pin until End can finish. */
    struct xui_owned_resource_t* pPendingNext;
} xui_owned_resource_t;
struct xui_resource_group_t {
    xui_owned_resource_t tResource;
    xui_owned_resource_t* pDeferredDraws;
    xui_context pFirstContext; /* intrusive, non-owning, creator thread only */
    float fRenderScale;
};

/* Draw alone owns an additional target slot. Other resource headers keep
 * their existing size, and backend payloads remain in this allocation. */
typedef struct xui_owned_draw_t {
    xui_owned_resource_t tResource;
    xui_surface pTarget;
    xui_payload_ready_proc onCanEnd;
} xui_owned_draw_t;

/* A KindShape handle is the actual immutable C record at header+80. These
 * cold functions accept only this typed factory's handles, never arbitrary
 * legacy stack records. Native text owns the precise payload protocol. */
int xuiInternalTextShapeAllocateOwned(xui_resource_group,xui_text_shape_t**);
bool xuiInternalOwnedTextShapeReady(const void*);
bool xuiInternalOwnedTextShapeTrace(const void*,xrtownershipvisitor,void*);
int xuiInternalOwnedTextShapeFinalize(xui_resource_group,void*);
int xuiInternalXgeReleaseGroup(void);
int xuiInternalGroupAllocate(xui_resource_group*);
int xuiInternalGroupAddRef(xui_resource_group);
int xuiInternalGroupReleaseOwnerChecked(xui_resource_group,bool*);
int xuiInternalGroupReleaseChecked(xui_resource_group);
xrtownershipref xuiInternalGroupOwnership(xui_resource_group);
int xuiFontCreateOwned(xui_resource_group,size_t,xui_owned_payload_finalize_proc,xui_font*,void**);
int xuiSurfaceCreateOwned(xui_resource_group,size_t,xui_owned_payload_finalize_proc,xui_surface*,void**);
int xuiDrawCreateOwnedEx(xui_resource_group,xui_surface,size_t,xui_owned_payload_finalize_proc,xui_payload_ready_proc,xui_draw_context*,void**);
xui_resource_group xuiInternalDrawGroup(xui_draw_context);
xui_resource_group xuiInternalSurfaceGroup(xui_surface);
xui_resource_group xuiInternalFontGroup(xui_font);
xui_resource_group xuiInternalTextShapeGroup(const xui_text_shape_t*);
bool xuiInternalGroupReady(xui_resource_group);
bool xuiInternalGroupCreator(xui_resource_group);
/* Cleanup holds a Group owner. A failed finalizer and remaining work are
 * independent outcomes, so return both to the owning Context. */
int xuiInternalGroupDrainDraws(xui_resource_group group, bool* complete);
bool xuiInternalResourceManaged(const void*,unsigned);
bool xuiInternalResourceReady(const void*,unsigned);
int xuiInternalResourcePin(void*,unsigned);
int xuiInternalResourceUnpin(void*,unsigned);
int xuiInternalResourceRetireSlot(void*,unsigned);
static inline void* xuiInternalResourcePayload(void* resource)
{
    xui_owned_resource_t* value=resource;
    return value->iKind==XUI_OWNED_DRAW ? (void*)((xui_owned_draw_t*)resource+1):(void*)(value+1);
}
#endif
