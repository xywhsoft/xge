#include "xui_config.h"
#if XGE_ENABLE_XUI
#include "xui_internal.h"
#include "xui_resource_group.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#define XUI_OWNED_RESOURCE_MAGIC UINT32_C(0x584F574E)
struct xui_resource_group_t {
    xui_owned_resource_t tResource;
    xui_owned_resource_t* pDeferredDraws;
};
static const xrtownershipops resourceOps;
static int resourceFinish(xui_owned_resource_t*);
static int resourceRelease(xui_owned_resource_t*,bool,bool,bool*);
static int drawComplete(xui_owned_resource_t*);
static void deferDrawRelease(xui_owned_resource_t*);
enum {
    RESOURCE_CLAIMED=1u, RESOURCE_FINALIZING=2u, RESOURCE_FINALIZED=4u,
    RESOURCE_CLEARED=8u, RESOURCE_FINISHED=16u, RESOURCE_PINNED=32u,
    RESOURCE_FINISHING=64u, RESOURCE_DISPOSING=128u, RESOURCE_END_REQUESTED=256u,
    RESOURCE_DEFER_PENDING=512u, RESOURCE_DEFER_DRAINING=1024u
};
/* The XRT mutation gate admits concurrent mutators. It protects graph freeze,
 * not this object's counters. Writers acquire Mutation (or exclusive Freeze)
 * before this short lock. No allocator/semantic backend/owner hook runs under
 * it. The immutable pure CanEnd probe is nonblocking and cannot reenter. */
static void resourceLock(const xui_owned_resource_t* value)
{
    xatomic32* lock=(xatomic32*)&value->tLock;
    while(xrtAtomic32Exchange(lock,1,XMEMORY_ACQUIRE))
        while(xrtAtomic32Load(lock,XMEMORY_RELAXED)){}
}
static void resourceUnlock(const xui_owned_resource_t* value)
{xrtAtomic32Store((xatomic32*)&value->tLock,0,XMEMORY_RELEASE);}
static uint32_t resourceState(const xui_owned_resource_t* value)
{return xrtAtomic32Load(&value->tState,XMEMORY_ACQUIRE);}
static void resourceStateSet(xui_owned_resource_t* value,uint32_t state)
{xrtAtomic32Store(&value->tState,state,XMEMORY_RELEASE);}
static bool terminalDraw(const xui_owned_resource_t* value,uint32_t state)
{
    return value->iKind==XUI_OWNED_DRAW &&
        (state&(RESOURCE_FINALIZED|RESOURCE_CLEARED|RESOURCE_FINISHED))==(RESOURCE_FINALIZED|RESOURCE_CLEARED|RESOURCE_FINISHED) &&
        !(state&(RESOURCE_FINALIZING|RESOURCE_FINISHING));
}
static bool payloadReady(const xui_owned_resource_t* value,uint32_t state)
{
    if(state&RESOURCE_FINALIZED)return true;
    if(value->iKind==XUI_OWNED_TEXT_SHAPE)return xuiInternalOwnedTextShapeReady(value+1);
    if(value->iKind!=XUI_OWNED_DRAW)return true;
    const xui_owned_draw_t* draw=(const void*)value;
    return !draw->onCanEnd || draw->onCanEnd((const void*)(draw+1));
}
static void resourceInit(xui_owned_resource_t* value,unsigned kind,uint64_t creator)
{
    xrtAtomic32Init(&value->tState,0);xrtAtomic32Init(&value->tLock,0);
    value->iMagic=XUI_OWNED_RESOURCE_MAGIC;value->iKind=(uint16_t)kind;
    value->iReferences=value->iOwners=1;
    value->iCreatorThread=creator;
}
static bool affinityReady(const xui_owned_resource_t* value)
{
    uint32_t state=resourceState(value);
    /* Semantic duties are consumed. Only resident XRT storage remains. */
    if((state&(RESOURCE_FINALIZED|RESOURCE_FINISHED))==(RESOURCE_FINALIZED|RESOURCE_FINISHED) &&
       !(state&(RESOURCE_FINALIZING|RESOURCE_FINISHING)))return true;
    return value->iCreatorThread==xrtThreadCurrentId();
}
static bool checkedStatus(int status,const char* operation)
{
    if(status==XUI_OK)return true;
    if(!xrtGetError()){
        xerrordesc description={0};description.Kind=XERR_STATE;description.Code=status;
        description.Domain="xui.resource";description.Operation=operation;
        description.Message="Native resource cleanup returned a failing status.";
        xrtSetErrorTake(xrtErrorBuild(&description));
    }
    return false;
}
static bool valid(const xui_owned_resource_t* value)
{return value && value->iMagic==XUI_OWNED_RESOURCE_MAGIC && value->iKind>=XUI_OWNED_GROUP && value->iKind<=XUI_OWNED_TEXT_SHAPE;}
static xui_owned_resource_t* groupResource(xui_resource_group group)
{
    xui_owned_resource_t* value=(xui_owned_resource_t*)group;
    return valid(value) && value->iKind==XUI_OWNED_GROUP ? value:NULL;
}
bool xuiInternalResourceManaged(const void* raw,unsigned kind)
{const xui_owned_resource_t* value=raw;return valid(value) && value->iKind==kind;}
bool xuiInternalResourceReady(const void* raw,unsigned kind)
{
    const xui_owned_resource_t* value=raw;
    return xuiInternalResourceManaged(raw,kind) &&
        !(resourceState(value)&(RESOURCE_CLAIMED|RESOURCE_FINALIZING|RESOURCE_FINALIZED|RESOURCE_CLEARED|RESOURCE_DISPOSING|RESOURCE_END_REQUESTED)) &&
        value->iCreatorThread==xrtThreadCurrentId();
}
bool xuiInternalGroupReady(xui_resource_group group)
{
    const xui_owned_resource_t* value=groupResource(group);
    return value && xuiInternalResourceReady(value,XUI_OWNED_GROUP);
}
bool xuiInternalGroupCreator(xui_resource_group group)
{
    const xui_owned_resource_t* value=groupResource(group);
    return value && value->iCreatorThread==xrtThreadCurrentId();
}
static int mutationBegin(xrtownershipscope* scope)
{return xrtOwnershipMutationBegin(scope) ? XUI_OK:XUI_ERROR_INVALID_STATE;}
static void mutationEnd(xrtownershipscope* scope)
{if(!xrtOwnershipScopeEnd(scope))abort();}
static int resourceRef(xui_owned_resource_t* value,bool owner,bool pin)
{
    if(!valid(value))return XUI_ERROR_INVALID_ARGUMENT;
    xrtownershipscope mutation={0};int status=mutationBegin(&mutation);if(status!=XUI_OK)return status;
    resourceLock(value);uint32_t state=resourceState(value);
    bool terminal=terminalDraw(value,state);
    if(!value->iReferences || ((state&RESOURCE_CLAIMED) && !(pin && terminal)) ||
        ((state&RESOURCE_CLEARED) && !((!owner && !pin && terminal) || (pin && terminal))) ||
        (owner && (state&(RESOURCE_FINALIZING|RESOURCE_FINALIZED|RESOURCE_END_REQUESTED))) ||
        (pin && (state&(RESOURCE_FINALIZING|RESOURCE_FINALIZED)) && !terminal) ||
        value->iReferences==SIZE_MAX || (owner && value->iOwners==SIZE_MAX) || (pin && value->iPins==SIZE_MAX)){
        resourceUnlock(value);mutationEnd(&mutation);return XUI_ERROR_INVALID_STATE;
    }
    ++value->iReferences;if(owner)++value->iOwners;if(pin)++value->iPins;
    if(pin)resourceStateSet(value,state|RESOURCE_PINNED);
    resourceUnlock(value);mutationEnd(&mutation);return XUI_OK;
}
static int resourceShare(xui_owned_resource_t* value,unsigned kind)
{
    if(!valid(value) || value->iKind!=kind)return XUI_ERROR_INVALID_ARGUMENT;
    if(value->iCreatorThread!=xrtThreadCurrentId())return XUI_ERROR_BUSY;
    return resourceRef(value,true,false);
}
static void outcome(int next,int* status,xerror** first)
{
    xerror* error=xrtTakeError();
    if(next==XUI_OK && !error)return;
    if(*status==XUI_OK){*status=next==XUI_OK ? XUI_ERROR_CALLBACK_FAILED:next;*first=error;}
    else xrtErrorFree(error);
}
/* A backend finalizer consumes the payload on every result, including a
 * failing result without a diagnostic. Its one semantic duty is never retried.
 * Normal close and graph finalization share exactly this implementation. */
static int resourceFinalize(xui_owned_resource_t* value)
{
    xrtownershipscope mutation={0};int status=mutationBegin(&mutation);if(status!=XUI_OK)return status;
    resourceLock(value);uint32_t state=resourceState(value);
    if(state&(RESOURCE_FINALIZING|RESOURCE_PINNED)){
        resourceUnlock(value);mutationEnd(&mutation);return XUI_ERROR_BUSY;
    }
    if(state&RESOURCE_FINALIZED){resourceUnlock(value);mutationEnd(&mutation);return XUI_OK;}
    if(!affinityReady(value) || !payloadReady(value,state)){resourceUnlock(value);mutationEnd(&mutation);return XUI_ERROR_BUSY;}
    resourceStateSet(value,state|RESOURCE_FINALIZING|RESOURCE_FINALIZED);
    resourceUnlock(value);mutationEnd(&mutation);
    xerror* previous=xrtTakeError();xerror* first=NULL;
    if(value->onFinalize)outcome(value->onFinalize(value->pGroup,xuiInternalResourcePayload(value)),&status,&first);
    mutation=(xrtownershipscope){0};
    if(mutationBegin(&mutation)!=XUI_OK)abort();
    resourceLock(value);resourceStateSet(value,resourceState(value)&~RESOURCE_FINALIZING);
    resourceUnlock(value);mutationEnd(&mutation);
    if(status!=XUI_OK){xrtErrorFree(previous);xrtSetErrorTake(first);}
    else xrtSetErrorTake(previous);
    return status;
}
/* Called under exclusive freeze, or while normal last release has exclusive
 * ownership of the physical record. Never calls backend/owner code. */
static void resourceClear(xui_owned_resource_t* value)
{
    /* Like Cell's native quarantine, the cleared bit hides these owning
     * slots from the committed graph. Their physical references remain in
     * the same storage until Finish, with no duplicate retired-slot fields. */
    resourceStateSet(value,resourceState(value)|RESOURCE_CLEARED);
}

/* Keep restored dependencies visible to the ownership graph of an ordinary
 * live resource. An explicit graph claim retains its committed Clear state
 * until that graph transaction finishes. The resource lock is held here. */
static void resourceResumeFinish(xui_owned_resource_t* value)
{
    uint32_t state = resourceState(value) & ~RESOURCE_FINISHED;
    if (!(state & RESOURCE_CLAIMED)) state &= ~RESOURCE_CLEARED;
    resourceStateSet(value, state);
}

static int resourceFinish(xui_owned_resource_t* value)
{
    xrtownershipscope mutation={0};int status=mutationBegin(&mutation);if(status!=XUI_OK)return status;
    resourceLock(value);uint32_t state=resourceState(value);
    if(state&RESOURCE_FINISHING){resourceUnlock(value);mutationEnd(&mutation);return XUI_ERROR_BUSY;}
    if(state&RESOURCE_FINISHED){resourceUnlock(value);mutationEnd(&mutation);return XUI_OK;}
    if(!affinityReady(value)){resourceUnlock(value);mutationEnd(&mutation);return XUI_ERROR_BUSY;}
    xui_resource_group retired=value->pGroup;value->pGroup=NULL;
    xui_surface retiredTarget=NULL;
    if(value->iKind==XUI_OWNED_DRAW){retiredTarget=((xui_owned_draw_t*)value)->pTarget;((xui_owned_draw_t*)value)->pTarget=NULL;}
    resourceStateSet(value,state|RESOURCE_FINISHED|RESOURCE_FINISHING);
    resourceUnlock(value);mutationEnd(&mutation);
    xerror* first=NULL;
    if(retiredTarget){
        bool consumed=false;outcome(xuiSurfaceReleaseOwnerChecked(retiredTarget,&consumed),&status,&first);
        if(!consumed){
            mutation=(xrtownershipscope){0};if(mutationBegin(&mutation)!=XUI_OK)abort();
            resourceLock(value);((xui_owned_draw_t*)value)->pTarget=retiredTarget;
            value->pGroup=retired;
            resourceResumeFinish(value);
            resourceUnlock(value);mutationEnd(&mutation);
            retired=NULL;
            if(status==XUI_OK)status=XUI_ERROR_INVALID_STATE;
        }
    }
    if(retired){
        bool consumed=false;outcome(xuiInternalGroupReleaseOwnerChecked(retired,&consumed),&status,&first);
        if(!consumed){
            /* Infrastructure refusal consumed no edge. Keep it retryable;
             * completed owner Drop duties are never installed a second time. */
            mutation=(xrtownershipscope){0};if(mutationBegin(&mutation)!=XUI_OK)abort();
            resourceLock(value);value->pGroup=retired;
            resourceResumeFinish(value);
            resourceUnlock(value);mutationEnd(&mutation);
            if(status==XUI_OK)status=XUI_ERROR_INVALID_STATE;
        }
    }
    mutation=(xrtownershipscope){0};if(mutationBegin(&mutation)!=XUI_OK)abort();
    resourceLock(value);resourceStateSet(value,resourceState(value)&~RESOURCE_FINISHING);
    resourceUnlock(value);mutationEnd(&mutation);
    if(status!=XUI_OK)xrtSetErrorTake(first);
    return status;
}
/* A Draw's semantic end is independent from its physical reference count.
 * Run before dependency Finalize, then detach/release its true owning slots.
 * Existing snapshot/call pins keep only the terminal record alive. */
static int drawComplete(xui_owned_resource_t* value)
{
    uint32_t state=resourceState(value);
    if(terminalDraw(value,state))return XUI_OK;
    if(state&(RESOURCE_FINALIZING|RESOURCE_FINISHING))return XUI_OK;
    if((state&RESOURCE_PINNED) || !affinityReady(value) || !payloadReady(value,state))return XUI_ERROR_BUSY;
    xerror* previous=xrtTakeError();xerror* first=NULL;int status=XUI_OK;
    outcome(resourceFinalize(value),&status,&first);
    if(!(resourceState(value)&RESOURCE_FINALIZED)){
        if(status!=XUI_OK){xrtErrorFree(previous);xrtSetErrorTake(first);}else xrtSetErrorTake(previous);
        return status;
    }
    xrtownershipscope mutation={0};if(mutationBegin(&mutation)!=XUI_OK)abort();
    resourceLock(value);if(!(resourceState(value)&RESOURCE_CLEARED))resourceClear(value);
    resourceUnlock(value);mutationEnd(&mutation);
    outcome(resourceFinish(value),&status,&first);
    if(status!=XUI_OK){xrtErrorFree(previous);xrtSetErrorTake(first);}else xrtSetErrorTake(previous);
    return status;
}
static int resourceRelease(xui_owned_resource_t* value,bool owner,bool pin,bool* consumed)
{
    if(consumed)*consumed=false;
    if(!valid(value) || (owner && !consumed))return XUI_ERROR_INVALID_ARGUMENT;
    xrtownershipscope mutation={0};int status=mutationBegin(&mutation);if(status!=XUI_OK)return status;
    resourceLock(value);
    if(!value->iReferences || (owner && !value->iOwners) || (pin && !value->iPins)){
        resourceUnlock(value);mutationEnd(&mutation);return XUI_ERROR_INVALID_STATE;
    }
    bool lastDrawOwner=owner && value->iKind==XUI_OWNED_DRAW && value->iOwners==1;
    const uint32_t state = resourceState(value);
    const bool drawEnding = lastDrawOwner && (state & (RESOURCE_FINALIZING | RESOURCE_FINISHING));
    if(value->iReferences==1 || lastDrawOwner){
        bool affinity=affinityReady(value);
        if(!affinity || !payloadReady(value,state) || (drawEnding && value->iReferences==1)){
            /* A creator's valid Shape owner can wait on a retained paint.
             * Its address and owner stay intact; wrong-thread cleanup and
             * other resource kinds retain their actual checked error. */
            int pending=owner && value->iKind==XUI_OWNED_TEXT_SHAPE && affinity
                ? XUI_STATUS_DEFERRED:XUI_ERROR_BUSY;
            resourceUnlock(value);mutationEnd(&mutation);return pending;
        }
    }
    if(owner){--value->iOwners;*consumed=true;}
    if(lastDrawOwner)resourceStateSet(value,resourceState(value)|RESOURCE_END_REQUESTED);
    if(pin && --value->iPins==0)resourceStateSet(value,resourceState(value)&~RESOURCE_PINNED);
    /* Consume the last owner logically now, but retain its physical reference
     * through arbitrary End callbacks. Concurrent snapshot drops or a callback
     * releasing another owner cannot free the executing record. */
    bool completeDraw=lastDrawOwner && !drawEnding && !(resourceState(value)&RESOURCE_PINNED);
    if(completeDraw){
        resourceUnlock(value);mutationEnd(&mutation);
        xerror* previous=xrtTakeError();xerror* first=NULL;
        outcome(drawComplete(value),&status,&first);
        if (terminalDraw(value, resourceState(value))) {
            outcome(resourceRelease(value,false,false,NULL),&status,&first);
        } else {
            /* A dependency refused to release. The caller still owns the
             * same reference, even if the semantic End already ran. */
            mutation=(xrtownershipscope){0};if(mutationBegin(&mutation)!=XUI_OK)abort();
            resourceLock(value);++value->iOwners;*consumed=false;
            resourceUnlock(value);mutationEnd(&mutation);
            if(status==XUI_OK)status=XUI_ERROR_BUSY;
        }
        if(status!=XUI_OK){xrtErrorFree(previous);xrtSetErrorTake(first);}else xrtSetErrorTake(previous);
        return status;
    }
    bool last=--value->iReferences==0;
    if(last)resourceStateSet(value,resourceState(value)|RESOURCE_DISPOSING);
    resourceUnlock(value);mutationEnd(&mutation);
    if(!last)return XUI_OK;
    xerror* previous=xrtTakeError();xerror* first=NULL;
    outcome(resourceFinalize(value),&status,&first);
    if(!(resourceState(value)&RESOURCE_CLEARED)){
        mutation=(xrtownershipscope){0};if(mutationBegin(&mutation)!=XUI_OK)abort();
        resourceLock(value);resourceClear(value);resourceUnlock(value);mutationEnd(&mutation);
    }
    outcome(resourceFinish(value),&status,&first);
    bool storageRelease=value->iKind==XUI_OWNED_GROUP;
    value->iMagic=0;xrtFree(value);
    if(storageRelease)outcome(xuiInternalXgeReleaseGroup(),&status,&first);
    if(status!=XUI_OK){xrtErrorFree(previous);xrtSetErrorTake(first);}
    else xrtSetErrorTake(previous);
    return status;
}
int xuiInternalGroupAddRef(xui_resource_group group)
{return resourceRef(groupResource(group),true,false);}
int xuiInternalGroupReleaseOwnerChecked(xui_resource_group group,bool* consumed)
{return resourceRelease(groupResource(group),true,false,consumed);}
int xuiInternalGroupReleaseChecked(xui_resource_group group)
{bool consumed=false;return xuiInternalGroupReleaseOwnerChecked(group,&consumed);}
int xuiFontAddRef(xui_font font)
{return xuiInternalResourceManaged(font,XUI_OWNED_FONT) ? resourceRef((void*)font,true,false):XUI_ERROR_INVALID_ARGUMENT;}
int xuiSurfaceAddRef(xui_surface surface)
{return xuiInternalResourceManaged(surface,XUI_OWNED_SURFACE) ? resourceRef((void*)surface,true,false):XUI_ERROR_INVALID_ARGUMENT;}
int xuiFontShareOwned(xui_font font,xui_font* shared)
{
    if(!shared)return XUI_ERROR_INVALID_ARGUMENT;
    *shared=NULL;
    int status=resourceShare((void*)font,XUI_OWNED_FONT);
    if(status==XUI_OK)*shared=font;
    return status;
}
int xuiSurfaceShareOwned(xui_surface surface,xui_surface* shared)
{
    if(!shared)return XUI_ERROR_INVALID_ARGUMENT;
    *shared=NULL;
    int status=resourceShare((void*)surface,XUI_OWNED_SURFACE);
    if(status==XUI_OK)*shared=surface;
    return status;
}
int xuiFontReleaseOwnerChecked(xui_font font,bool* consumed)
{if(consumed)*consumed=false;return xuiInternalResourceManaged(font,XUI_OWNED_FONT) ? resourceRelease((void*)font,true,false,consumed):XUI_ERROR_INVALID_ARGUMENT;}
int xuiSurfaceReleaseOwnerChecked(xui_surface surface,bool* consumed)
{if(consumed)*consumed=false;return xuiInternalResourceManaged(surface,XUI_OWNED_SURFACE) ? resourceRelease((void*)surface,true,false,consumed):XUI_ERROR_INVALID_ARGUMENT;}
int xuiFontReleaseChecked(xui_font font)
{bool consumed=false;return xuiFontReleaseOwnerChecked(font,&consumed);}
int xuiSurfaceReleaseChecked(xui_surface surface)
{bool consumed=false;return xuiSurfaceReleaseOwnerChecked(surface,&consumed);}
xui_resource_group xuiInternalFontGroup(xui_font font)
{
    const xui_owned_resource_t* value=(const void*)font;
    if(!xuiInternalResourceManaged(font,XUI_OWNED_FONT))return NULL;
    resourceLock(value);xui_resource_group group=!(resourceState(value)&RESOURCE_CLEARED) ? value->pGroup:NULL;resourceUnlock(value);return group;
}
xui_resource_group xuiInternalSurfaceGroup(xui_surface surface)
{
    const xui_owned_resource_t* value=(const void*)surface;
    if(!xuiInternalResourceManaged(surface,XUI_OWNED_SURFACE))return NULL;
    resourceLock(value);xui_resource_group group=!(resourceState(value)&RESOURCE_CLEARED) ? value->pGroup:NULL;resourceUnlock(value);return group;
}
int xuiInternalResourcePin(void* raw,unsigned kind)
{return xuiInternalResourceManaged(raw,kind) ? resourceRef(raw,false,true):XUI_ERROR_INVALID_ARGUMENT;}
int xuiInternalResourceUnpin(void* raw,unsigned kind)
{
    if(!xuiInternalResourceManaged(raw,kind))return XUI_ERROR_INVALID_ARGUMENT;
    return resourceRelease(raw,false,true,NULL);
}

int xuiInternalGroupAllocate(xui_resource_group* output)
{
    xui_resource_group group=xrtCalloc(1,sizeof(*group));
    if(!group)return XUI_ERROR_OUT_OF_MEMORY;
    resourceInit(&group->tResource,XUI_OWNED_GROUP,xrtThreadCurrentId());
    *output=group;
    return XUI_OK;
}
static int resourceCreate(xui_resource_group group,size_t payload,xui_owned_payload_finalize_proc finalize,unsigned kind,void** output,void** data)
{
    size_t prefix=kind==XUI_OWNED_DRAW ? sizeof(xui_owned_draw_t):sizeof(xui_owned_resource_t);
    if(!output || !data || !finalize || !groupResource(group) || payload>SIZE_MAX-prefix)return XUI_ERROR_INVALID_ARGUMENT;
    xui_owned_resource_t* value=xrtCalloc(1,prefix+payload);if(!value)return XUI_ERROR_OUT_OF_MEMORY;
    int status=xuiInternalGroupAddRef(group);if(status!=XUI_OK){xrtFree(value);return status;}
    const xui_owned_resource_t* parent=groupResource(group);
    resourceInit(value,kind,parent->iCreatorThread);
    value->pGroup=group;value->onFinalize=finalize;
    *output=value;*data=xuiInternalResourcePayload(value);return XUI_OK;
}
int xuiFontCreateOwned(xui_resource_group group,size_t payload,xui_owned_payload_finalize_proc finalize,xui_font* output,void** data)
{void* raw=NULL;if(!output)return XUI_ERROR_INVALID_ARGUMENT;int status=resourceCreate(group,payload,finalize,XUI_OWNED_FONT,&raw,data);if(status==XUI_OK)*output=raw;return status;}
int xuiSurfaceCreateOwned(xui_resource_group group,size_t payload,xui_owned_payload_finalize_proc finalize,xui_surface* output,void** data)
{void* raw=NULL;if(!output)return XUI_ERROR_INVALID_ARGUMENT;int status=resourceCreate(group,payload,finalize,XUI_OWNED_SURFACE,&raw,data);if(status==XUI_OK)*output=raw;return status;}
static xui_owned_resource_t* textShapeResource(const xui_text_shape_t* shape)
{
    if(!shape)return NULL;
    xui_owned_resource_t* header=(xui_owned_resource_t*)shape-1;
    return valid(header) && header->iKind==XUI_OWNED_TEXT_SHAPE ? header:NULL;
}
int xuiInternalTextShapeAllocateOwned(xui_resource_group group,xui_text_shape_t** output)
{
    if(!output)return XUI_ERROR_INVALID_ARGUMENT;
    void* header=NULL;void* data=NULL;
    int status=resourceCreate(group,sizeof(xui_text_shape_t),xuiInternalOwnedTextShapeFinalize,XUI_OWNED_TEXT_SHAPE,&header,&data);
    if(status==XUI_OK)*output=data;
    return status;
}
int xuiTextShapeAddRef(const xui_text_shape_t* shape)
{return resourceRef(textShapeResource(shape),true,false);}
int xuiTextShapeShareOwned(const xui_text_shape_t* shape,const xui_text_shape_t** shared)
{
    if(!shared)return XUI_ERROR_INVALID_ARGUMENT;
    *shared=NULL;
    int status=resourceShare(textShapeResource(shape),XUI_OWNED_TEXT_SHAPE);
    if(status==XUI_OK)*shared=shape;
    return status;
}
int xuiTextShapeReleaseOwnerChecked(const xui_text_shape_t* shape,bool* consumed)
{return resourceRelease(textShapeResource(shape),true,false,consumed);}
int xuiTextShapeReleaseChecked(const xui_text_shape_t* shape)
{bool consumed=false;return xuiTextShapeReleaseOwnerChecked(shape,&consumed);}
xui_resource_group xuiInternalTextShapeGroup(const xui_text_shape_t* shape)
{
    xui_owned_resource_t* header=textShapeResource(shape);if(!header)return NULL;
    resourceLock(header);xui_resource_group group=header->pGroup;resourceUnlock(header);return group;
}
int xuiDrawCreateOwnedEx(xui_resource_group group,xui_surface target,size_t payload,xui_owned_payload_finalize_proc end,xui_payload_ready_proc ready,xui_draw_context* output,void** data)
{
    xui_owned_resource_t* parent=groupResource(group);
    if(!parent || !output || !data || !end)return XUI_ERROR_INVALID_ARGUMENT;
    if(target){
        if(!xuiInternalResourceManaged(target,XUI_OWNED_SURFACE) ||
           groupResource(xuiInternalSurfaceGroup(target))!=parent)return XUI_ERROR_INVALID_ARGUMENT;
        int retained=xuiSurfaceAddRef(target);if(retained!=XUI_OK)return retained;
    }
    void* raw=NULL;int status=resourceCreate(group,payload,end,XUI_OWNED_DRAW,&raw,data);
    if(status!=XUI_OK){
        xerror* primary=xrtTakeError();if(target)(void)xuiSurfaceReleaseChecked(target);
        xrtClearError();xrtSetErrorTake(primary);return status;
    }
    ((xui_owned_draw_t*)raw)->pTarget=target;((xui_owned_draw_t*)raw)->onCanEnd=ready;*output=raw;return XUI_OK;
}
static void deferDrawRelease(xui_owned_resource_t* value)
{
    struct xui_resource_group_t* cap = value->pGroup;
    xrtownershipscope mutation = {0};
    if (mutationBegin(&mutation) != XUI_OK) abort();
    resourceLock(value);
    resourceStateSet(value,resourceState(value) | RESOURCE_DEFER_PENDING);
    resourceUnlock(value);
    resourceLock(&cap->tResource);
    value->pPendingNext = cap->pDeferredDraws;
    cap->pDeferredDraws = value;
    resourceStateSet(&cap->tResource, resourceState(&cap->tResource) | RESOURCE_DEFER_PENDING);
    resourceUnlock(&cap->tResource);
    mutationEnd(&mutation);
}

int xuiInternalResourceRetireSlot(void* raw,unsigned kind)
{
    if(!xuiInternalResourceManaged(raw,kind))return XUI_ERROR_INVALID_ARGUMENT;
    xui_owned_resource_t* value=raw;
    bool consumed=false;
    return resourceRelease(value,true,false,&consumed);
}

static bool retireDeferredDraw(xui_owned_resource_t* value, int* status, xerror** first)
{
    const int next=drawComplete(value);
    if (next != XUI_ERROR_BUSY || xrtGetError()) outcome(next, status, first);
    if (!(resourceState(value)&RESOURCE_FINISHED)) return false;
    outcome(resourceRelease(value, false, false, NULL), status, first);
    return true;
}

/* End and the final scope tail each own a physical reference while executing
 * user code. A reentrant close may consume the last public owner meanwhile. */
static void finishDrawReference(xui_owned_resource_t* value, int* status, xerror** first)
{
    outcome(drawComplete(value), status, first);
    bool defer = false;
    if (!terminalDraw(value, resourceState(value))) {
        resourceLock(value);
        defer = value->iOwners == 0;
        resourceUnlock(value);
    }
    if (defer) {
        deferDrawRelease(value);
        if (*status == XUI_OK) *status = XUI_ERROR_BUSY;
    } else {
        outcome(resourceRelease(value, false, false, NULL), status, first);
    }
}

int xuiInternalGroupDrainDraws(xui_resource_group group, bool* complete)
{
    *complete = false;
    xui_owned_resource_t* parent = groupResource(group);
    if (!parent) return XUI_ERROR_INVALID_ARGUMENT;
    uint32_t state = resourceState(parent);
    if (!(state & (RESOURCE_DEFER_PENDING | RESOURCE_DEFER_DRAINING))) {
        *complete = true;
        return XUI_OK;
    }
    if (!xuiInternalGroupReady(group)) return XUI_ERROR_BUSY;
    if (state & RESOURCE_DEFER_DRAINING) return XUI_OK;
    const int pinned = resourceRef(parent, false, true);
    if (pinned != XUI_OK) return pinned;

    struct xui_resource_group_t* cap = group;
    xrtownershipscope mutation = {0};
    if (mutationBegin(&mutation) != XUI_OK) abort();
    resourceLock(parent);
    xui_owned_resource_t* pending = cap->pDeferredDraws;
    cap->pDeferredDraws = NULL;
    resourceStateSet(parent, resourceState(parent) | RESOURCE_DEFER_DRAINING);
    resourceUnlock(parent);
    mutationEnd(&mutation);

    xerror* previous = xrtTakeError();
    xerror* first = NULL;
    int status = XUI_OK;
    xui_owned_resource_t* retry = NULL;
    xui_owned_resource_t** tail = &retry;
    while (pending) {
        xui_owned_resource_t* value = pending;
        pending = value->pPendingNext;
        if (!retireDeferredDraw(value, &status, &first)) {
            *tail = value;
            tail = &value->pPendingNext;
        }
    }

    mutation = (xrtownershipscope){0};
    if (mutationBegin(&mutation) != XUI_OK) abort();
    resourceLock(parent);
    *tail = cap->pDeferredDraws;
    cap->pDeferredDraws = retry;
    *complete = !retry;
    state = resourceState(parent) & ~(RESOURCE_DEFER_PENDING | RESOURCE_DEFER_DRAINING);
    if (cap->pDeferredDraws) state |= RESOURCE_DEFER_PENDING;
    resourceStateSet(parent, state);
    resourceUnlock(parent);
    mutationEnd(&mutation);
    outcome(resourceRelease(parent, false, true, NULL), &status, &first);
    if (status != XUI_OK) {
        xrtErrorFree(previous);
        xrtSetErrorTake(first);
        return status;
    }
    xrtSetErrorTake(previous);
    return XUI_OK;
}

int xuiDrawAddRef(xui_draw_context draw)
{return xuiInternalResourceManaged(draw,XUI_OWNED_DRAW) ? resourceRef((void*)draw,true,false):XUI_ERROR_INVALID_ARGUMENT;}
int xuiDrawShareOwned(xui_draw_context draw,xui_draw_context* shared)
{
    if(!shared)return XUI_ERROR_INVALID_ARGUMENT;
    *shared=NULL;
    int status=resourceShare((void*)draw,XUI_OWNED_DRAW);
    if(status==XUI_OK)*shared=draw;
    return status;
}
int xuiDrawReleaseOwnerChecked(xui_draw_context draw,bool* consumed)
{if(consumed)*consumed=false;return xuiInternalResourceManaged(draw,XUI_OWNED_DRAW) ? resourceRelease((void*)draw,true,false,consumed):XUI_ERROR_INVALID_ARGUMENT;}
int xuiDrawReleaseChecked(xui_draw_context draw)
{bool consumed=false;return xuiDrawReleaseOwnerChecked(draw,&consumed);}
int xuiDrawEndChecked(xui_draw_context draw)
{
    if(!xuiInternalResourceManaged(draw,XUI_OWNED_DRAW))return XUI_ERROR_INVALID_ARGUMENT;
    xui_owned_resource_t* value=(void*)draw;xrtownershipscope mutation={0};
    int status=mutationBegin(&mutation);if(status!=XUI_OK)return status;
    resourceLock(value);
    if(!value->iReferences || value->iReferences==SIZE_MAX || !affinityReady(value) ||
       !payloadReady(value,resourceState(value))){
        resourceUnlock(value);mutationEnd(&mutation);return XUI_ERROR_BUSY;
    }
    uint32_t state=resourceState(value);resourceStateSet(value,state|RESOURCE_END_REQUESTED);
    bool deferred=(state&(RESOURCE_PINNED|RESOURCE_FINALIZING|RESOURCE_FINISHING))!=0;
    if(!deferred)++value->iReferences;
    resourceUnlock(value);mutationEnd(&mutation);
    if(deferred)return XUI_OK;
    xerror* previous=xrtTakeError();xerror* first=NULL;
    finishDrawReference(value,&status,&first);
    if(status!=XUI_OK){xrtErrorFree(previous);xrtSetErrorTake(first);}else xrtSetErrorTake(previous);
    return status;
}
bool xuiDrawEnded(xui_draw_context draw)
{
    return xuiInternalResourceManaged(draw,XUI_OWNED_DRAW) &&
        (resourceState((const void*)draw)&RESOURCE_FINALIZED)!=0;
}
xui_resource_group xuiInternalDrawGroup(xui_draw_context draw)
{
    if(!xuiInternalResourceManaged(draw,XUI_OWNED_DRAW))return NULL;
    xui_owned_resource_t* value=(void*)draw;resourceLock(value);
    xui_resource_group group=!(resourceState(value)&RESOURCE_CLEARED) ? value->pGroup:NULL;
    resourceUnlock(value);return group;
}
xui_surface xuiDrawGetTarget(xui_draw_context draw)
{
    if(!xuiInternalResourceManaged(draw,XUI_OWNED_DRAW))return NULL;
    xui_owned_resource_t* value=(void*)draw;resourceLock(value);
    xui_surface target=!(resourceState(value)&RESOURCE_CLEARED) ? ((xui_owned_draw_t*)value)->pTarget:NULL;
    resourceUnlock(value);return target;
}
int xuiDrawCallScopeBegin(xui_draw_context draw,xui_draw_scope_t* scope)
{
    if(!scope || scope->_pSelf || scope->_pDraw || !xuiInternalResourceManaged(draw,XUI_OWNED_DRAW))return XUI_ERROR_INVALID_ARGUMENT;
    xui_owned_resource_t* value=(void*)draw;
    if(value->iCreatorThread!=xrtThreadCurrentId())return XUI_ERROR_BUSY;
    int status=resourceRef(value,false,true);if(status!=XUI_OK)return status;
    scope->_pSelf=scope;scope->_pDraw=draw;return XUI_OK;
}
int xuiDrawCallScopeEnd(xui_draw_scope_t* scope)
{
    if(!scope || scope->_pSelf!=scope || !scope->_pDraw)return XUI_ERROR_INVALID_ARGUMENT;
    xui_owned_resource_t* value=(void*)scope->_pDraw;
    if(value->iCreatorThread!=xrtThreadCurrentId())return XUI_ERROR_BUSY;
    xrtownershipscope mutation={0};int status=mutationBegin(&mutation);if(status!=XUI_OK)return status;
    resourceLock(value);
    if(!value->iPins){resourceUnlock(value);mutationEnd(&mutation);return XUI_ERROR_INVALID_STATE;}
    scope->_pSelf=NULL;scope->_pDraw=NULL;
    if(--value->iPins==0)resourceStateSet(value,resourceState(value)&~RESOURCE_PINNED);
    bool complete=!value->iPins && (resourceState(value)&RESOURCE_END_REQUESTED);
    resourceUnlock(value);mutationEnd(&mutation);
    /* Keep this scope's actual physical reference until semantic End and
     * edge cleanup have returned, even if the final language owner closed. */
    xerror* previous=xrtTakeError();xerror* first=NULL;
    if(complete)finishDrawReference(value,&status,&first);
    else outcome(resourceRelease(value,false,false,NULL),&status,&first);
    if(status!=XUI_OK){xrtErrorFree(previous);xrtSetErrorTake(first);}else xrtSetErrorTake(previous);
    return status;
}
static bool resourceCount(const void* raw,size_t* count)
{const xui_owned_resource_t* value=raw;if(!valid(value) || !count || !value->iReferences)return false;*count=value->iReferences;return true;}
static bool resourceTrace(const void* raw,xrtownershipvisitor visit,void* context)
{
    const xui_owned_resource_t* value=raw;if(!valid(value) || !visit)return false;
    uint32_t state=resourceState(value);
    if(state&RESOURCE_CLEARED)return true;
    /* Finalize consumes set-aside data outside Freeze/Mutation. Refuse
     * partial payloads while a destructor clears a traced owning slot. */
    if((state&RESOURCE_FINALIZING) && (value->iKind==XUI_OWNED_TEXT_SHAPE))return false;
    if(value->iKind==XUI_OWNED_GROUP){
        const struct xui_resource_group_t* capability=raw;
        for (xui_owned_resource_t* pending = capability->pDeferredDraws; pending;
            pending = pending->pPendingNext) {
            if (!visit((xrtownershipref){pending, &resourceOps}, context)) return false;
        }
        return true;
    }
    if(value->pGroup && !visit(xuiInternalGroupOwnership(value->pGroup),context))return false;
    if(value->iKind==XUI_OWNED_TEXT_SHAPE)return xuiInternalOwnedTextShapeTrace(value+1,visit,context);
    return value->iKind!=XUI_OWNED_DRAW || !((const xui_owned_draw_t*)value)->pTarget ||
        visit(xuiSurfaceOwnership(((const xui_owned_draw_t*)value)->pTarget),context);
}
static const xrtownershipops resourceOps={resourceCount,resourceTrace};
static xrtownershipref ownership(const void* raw,unsigned kind)
{return xuiInternalResourceManaged(raw,kind) ? (xrtownershipref){raw,&resourceOps}:(xrtownershipref){0};}
xrtownershipref xuiInternalGroupOwnership(xui_resource_group group)
{return ownership(groupResource(group),XUI_OWNED_GROUP);}
xrtownershipref xuiFontOwnership(xui_font font){return ownership(font,XUI_OWNED_FONT);}
xrtownershipref xuiSurfaceOwnership(xui_surface surface){return ownership(surface,XUI_OWNED_SURFACE);}
xrtownershipref xuiDrawOwnership(xui_draw_context draw){return ownership(draw,XUI_OWNED_DRAW);}
xrtownershipref xuiTextShapeOwnership(const xui_text_shape_t* shape){return ownership(textShapeResource(shape),XUI_OWNED_TEXT_SHAPE);}
static bool adapterHold(const void* raw){return resourceRef((void*)raw,false,false)==XUI_OK;}
/* Both paths consume one physical snapshot reference exactly once. V2
 * preserves an explicit failed result even without an allocated diagnostic. */
static bool adapterDropChecked(const void* raw){return checkedStatus(resourceRelease((void*)raw,false,false,NULL),"ownership.drop");}
static void adapterDrop(const void* raw){(void)adapterDropChecked(raw);}
static bool busy(const void* raw)
{const xui_owned_resource_t* value=raw;return !valid(value) || (resourceState(value)&(RESOURCE_PINNED|RESOURCE_FINALIZING|RESOURCE_FINISHING|RESOURCE_DEFER_PENDING|RESOURCE_DEFER_DRAINING))!=0 || !affinityReady(value) || !payloadReady(value,resourceState(value));}
static bool adapterClaim(const void* raw,const void* token)
{
    xui_owned_resource_t* value=(void*)raw;
    if(!token || !valid(value))return false;
    resourceLock(value);uint32_t state=resourceState(value);
    if((state&(RESOURCE_PINNED|RESOURCE_FINALIZING|RESOURCE_FINISHING|RESOURCE_DEFER_PENDING|RESOURCE_DEFER_DRAINING)) ||
       ((state&RESOURCE_CLEARED) && !terminalDraw(value,state)) || !affinityReady(value) || (value->pClaim && value->pClaim!=token)){
        resourceUnlock(value);return false;
    }
    value->pClaim=token;resourceStateSet(value,state|RESOURCE_CLAIMED);resourceUnlock(value);return true;
}
static void adapterRestore(const void* raw,const void* token)
{xui_owned_resource_t* value=(void*)raw;resourceLock(value);uint32_t state=resourceState(value);if(!token || value->pClaim!=token || ((state&RESOURCE_CLEARED) && !terminalDraw(value,state)))abort();value->pClaim=NULL;resourceStateSet(value,state&~RESOURCE_CLAIMED);resourceUnlock(value);}
static bool adapterFinalize(const void* raw,const void* token)
{
    xui_owned_resource_t* value=(void*)raw;resourceLock(value);bool claimed=token && value->pClaim==token;resourceUnlock(value);
    return claimed && checkedStatus(value->iKind==XUI_OWNED_DRAW ? drawComplete(value):resourceFinalize(value),"ownership.finalize");
}
static void adapterClear(const void* raw,const void* token)
{xui_owned_resource_t* value=(void*)raw;resourceLock(value);uint32_t state=resourceState(value);if(!token || value->pClaim!=token || ((state&RESOURCE_CLEARED) && !terminalDraw(value,state)))abort();if(!(state&RESOURCE_CLEARED))resourceClear(value);resourceUnlock(value);}
static int adapterFinishStatus(const void* raw,const void* token)
{
    xui_owned_resource_t* value=(void*)raw;resourceLock(value);bool committed=token && value->pClaim==token && (resourceState(value)&RESOURCE_CLEARED);resourceUnlock(value);
    return committed ? resourceFinish(value):XUI_ERROR_INVALID_STATE;
}
static bool adapterFinish(const void* raw,const void* token)
{return checkedStatus(adapterFinishStatus(raw,token),"ownership.finish");}
static const xrtownershipadapterv1 resourceAdapter={sizeof(resourceAdapter),adapterHold,adapterDrop,adapterClaim,adapterRestore,adapterFinalize,adapterClear,adapterFinish};
static bool preparationReady(const void* raw)
{const xui_owned_resource_t* value=raw;return !busy(raw) && (value->iKind!=XUI_OWNED_DRAW || terminalDraw(value,resourceState(value)));}
static bool dropReady(const void* raw){return !busy(raw);}
static xrtownershipprepareresult prepare(const void* raw,const void* token)
{
    const xui_owned_resource_t* value=raw;if(!token || !valid(value))return XRT_OWNERSHIP_PREPARE_FAILED;
    resourceLock(value);uint32_t state=resourceState(value);
    bool claimed=value->pClaim==token && (!(state&RESOURCE_CLEARED) || terminalDraw(value,state));resourceUnlock(value);
    if(!claimed)return XRT_OWNERSHIP_PREPARE_FAILED;
    if(busy(raw))return XRT_OWNERSHIP_PREPARE_BUSY;
    if(value->iKind!=XUI_OWNED_DRAW)return XRT_OWNERSHIP_PREPARE_READY;
    int status=xuiDrawEndChecked((xui_draw_context)value);
    return checkedStatus(status,"ownership.prepare.end") ? XRT_OWNERSHIP_PREPARE_READY:XRT_OWNERSHIP_PREPARE_FAILED;
}
static const xrtownershippreparationv1 resourcePreparation={sizeof(resourcePreparation),&resourceAdapter,preparationReady,prepare};
static xrtownershipfinishresult finish(const void* raw,const void* token)
{
    int status=adapterFinishStatus(raw,token);
    if(status==XUI_ERROR_BUSY && !(resourceState(raw)&RESOURCE_FINISHED))return XRT_OWNERSHIP_FINISH_BUSY;
    return checkedStatus(status,"ownership.finish") ? XRT_OWNERSHIP_FINISH_READY:XRT_OWNERSHIP_FINISH_FAILED;
}
static const xrtownershipfinishv1 resourceCompletion={sizeof(resourceCompletion),&resourceAdapter,finish};
static const xrtownershipfinishv2 resourceCompletionV2={
    {sizeof(resourceCompletionV2),&resourceAdapter,finish},
    XRT_OWNERSHIP_FINISH_V2_TAG,adapterDropChecked,dropReady
};
static const xrtownershipquiescencev1 resourceQuiescence={sizeof(resourceQuiescence),&resourceOps,busy};
static bool exact(xrtownershipref ref){return ref.Ops==&resourceOps && valid(ref.Data);}
const xrtownershipadapterv1* xuiResourceOwnershipAdapterV1(xrtownershipref ref){return exact(ref) ? &resourceAdapter:NULL;}
const xrtownershippreparationv1* xuiResourceOwnershipPreparationV1(xrtownershipref ref){return exact(ref) ? &resourcePreparation:NULL;}
const xrtownershipfinishv1* xuiResourceOwnershipCompletionV1(xrtownershipref ref){return exact(ref) ? &resourceCompletion:NULL;}
const xrtownershipfinishv2* xuiResourceOwnershipCompletionV2(xrtownershipref ref){return exact(ref) ? &resourceCompletionV2:NULL;}
const xrtownershipquiescencev1* xuiResourceOwnershipQuiescenceV1(xrtownershipref ref){return exact(ref) ? &resourceQuiescence:NULL;}
bool xuiResourceOwnershipBusy(xrtownershipref ref){return !exact(ref) || busy(ref.Data);}
#endif
