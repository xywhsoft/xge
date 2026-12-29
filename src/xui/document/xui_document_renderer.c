#include "xui_config.h"
#if XUI_ENABLE_DOCUMENT_VIEW
#include "xui_document_layout_internal.h"
#include "xui_document_web_internal.h"
#include "xui_text_internal.h"
#include "xui_internal.h"
#include "xui_resource_group.h"
#include "xui_callback_hold_internal.h"
#include <math.h>
#include <float.h>
#include <stdio.h>

typedef struct doc_renderer_call_t {xui_document_renderer renderer;xui_context context;xui_call_scope_t scope;} doc_renderer_call_t;
static int doc_renderer_call_begin(xui_document_renderer,doc_renderer_call_t*,bool,bool);
static int doc_renderer_call_end(doc_renderer_call_t*,int);
static bool doc_rows_trace_ownership(const doc_source_row*,xrtownershipvisitor,void*);
static int doc_rows_paint_ready(const doc_source_row*,bool);
static void doc_rows_update(doc_source_row*);
#define XUI_DOC_FONT_OUTPUT_MAGIC UINT32_C(0x5844464f)
#define XUI_DOC_FONT_OUTPUT_REPLACING UINT32_C(0x58444652)

static int doc_font_output_status(const xui_doc_font_output_t* output)
{
    if(!output)return XUI_ERROR_INVALID_ARGUMENT;
    if(output->_iMagic==XUI_DOC_FONT_OUTPUT_REPLACING)return XUI_ERROR_BUSY;
    if(output->_iMagic!=XUI_DOC_FONT_OUTPUT_MAGIC)return XUI_ERROR_INVALID_ARGUMENT;
    return output->_iCreatorThread==xrtThreadCurrentId() ? XUI_OK:XUI_ERROR_BUSY;
}

/* A backend finalizer can run while releasing the previous owner. Keep the
 * slot closed to reentrant mutation until the release reports consumption. */
static int doc_font_output_replace(xui_doc_font_output_t* output,xui_font incoming,bool dispose)
{
    xui_font previous=output->_pFont;
    bool consumed=true;
    int status=XUI_OK;
    if(previous){
        output->_pFont=NULL;
        output->_iMagic=XUI_DOC_FONT_OUTPUT_REPLACING;
        status=xuiFontReleaseOwnerChecked(previous,&consumed);
    }
    if(dispose && consumed)*output=(xui_doc_font_output_t){0};
    else{
        output->_pFont=consumed ? incoming:previous;
        output->_iMagic=XUI_DOC_FONT_OUTPUT_MAGIC;
    }
    if(incoming && !consumed){
        /* The caller still holds the incoming Font. Roll back our reference
         * without replacing the diagnostic from the refused release. */
        xerror* first=xrtTakeError();
        (void)xuiFontReleaseChecked(incoming);
        xrtClearError();
        xrtSetErrorTake(first);
    }
    return status;
}

/* The caller supplies fresh storage, as the renderer does for each callback. */
XUI_API int xuiDocumentFontOutputInit(xui_document_renderer renderer,xui_doc_font_output_t* output)
{
    if(!renderer || renderer->lifecycle!=renderer || renderer->destroying || !output)return XUI_ERROR_INVALID_ARGUMENT;
    if(renderer->creator_thread!=xrtThreadCurrentId())return XUI_ERROR_BUSY;
    if(!renderer->group)return XUI_ERROR_UNSUPPORTED;
    *output=(xui_doc_font_output_t){._pResourceGroup=renderer->group,._iCreatorThread=renderer->creator_thread,._iMagic=XUI_DOC_FONT_OUTPUT_MAGIC};
    return XUI_OK;
}
XUI_API int xuiDocumentFontOutputSetFont(xui_doc_font_output_t* output,xui_font font)
{
    if(!font)return xuiDocumentFontOutputClear(output);
    int status=doc_font_output_status(output);
    if(status!=XUI_OK)return status;
    if(font==output->_pFont)return XUI_OK;
    xui_resource_group group=xuiInternalFontGroup(font);
    if(!group || group!=output->_pResourceGroup)return XUI_ERROR_INVALID_ARGUMENT;
    status=xuiFontAddRef(font);
    if(status!=XUI_OK)return status;
    return doc_font_output_replace(output,font,false);
}
XUI_API int xuiDocumentFontOutputClear(xui_doc_font_output_t* output)
{
    int status=doc_font_output_status(output);
    return status==XUI_OK ? doc_font_output_replace(output,NULL,false):status;
}
XUI_API xui_font xuiDocumentFontOutputGetFont(const xui_doc_font_output_t* output)
{return output && output->_iMagic==XUI_DOC_FONT_OUTPUT_MAGIC ? output->_pFont:NULL;}
XUI_API int xuiDocumentFontOutputDisposeChecked(xui_doc_font_output_t* output)
{
    if(output && !output->_iMagic)return XUI_OK;
    int status=doc_font_output_status(output);
    return status==XUI_OK ? doc_font_output_replace(output,NULL,true):status;
}

static xui_document_renderer doc_renderer_root(xui_document_renderer renderer)
{return renderer->lifecycle ? renderer->lifecycle:renderer;}
typedef union doc_renderer_callback_t {
    xui_doc_font_owned_proc font;
    xui_doc_object_measure_owned_proc measure;
    xui_doc_object_draw_owned_proc draw;
} doc_renderer_callback_t;
static int doc_renderer_set_callback(xui_document_renderer renderer,unsigned slot,
    doc_renderer_callback_t callback,bool present,void* user,const xui_callback_owner_t* owner)
{
    if(!xuiInternalCallbackOwnerValid(owner) || (!present && owner && owner->onHold))return XUI_ERROR_INVALID_ARGUMENT;
    doc_renderer_call_t call={0};int status=doc_renderer_call_begin(renderer,&call,true,false);
    if(status!=XUI_OK)return doc_renderer_call_end(&call,status);
    if(!renderer->group || (slot==0 && renderer->desc.onFont) ||
        (slot==1 && renderer->desc.onObjectMeasure) || (slot==2 && renderer->desc.onObjectDraw))
        return doc_renderer_call_end(&call,XUI_ERROR_INVALID_STATE);
#if XUI_ENABLE_WEBVIEW
    if (slot != 0 && present && renderer->web_provider)
        return doc_renderer_call_end(&call, XUI_ERROR_INVALID_STATE);
#endif
    uint64 generation=renderer->callback_generation[slot];
    xui_callback_owner_t candidate=owner ? *owner:(xui_callback_owner_t){0};
    bool held=false;status=xuiInternalCallbackHoldFresh(&candidate,&held);
    xui_cleanup_receipt_t receipt={0};xuiInternalCleanupStart(&receipt,status);
    if(status==XUI_OK && (renderer->callback_generation[slot]!=generation ||
        renderer->context!=call.context || call.context->bCloseRequested || call.context->bDestroyPending || call.context->bDestroying))
        receipt.status=XUI_ERROR_INVALID_STATE;
    if(receipt.status==XUI_OK){
        xui_callback_owner_t previous=renderer->callback_owners[slot];
        renderer->callback_owners[slot]=candidate;candidate=(xui_callback_owner_t){0};
        renderer->callback_users[slot]=user;
        if(slot==0)renderer->font_resolver=callback.font;
        else if(slot==1)renderer->object_measure=callback.measure;
        else renderer->object_draw=callback.draw;
        ++renderer->callback_generation[slot];
        status=xuiInternalCallbackOwnerDropOutcome(call.context,&previous,receipt.status,receipt.error);
        xuiInternalCleanupAdd(&receipt,status);
    }else if(held){
        status=xuiInternalCallbackOwnerDropOutcome(call.context,&candidate,receipt.status,receipt.error);
        xuiInternalCleanupAdd(&receipt,status);
    }
    status=xuiInternalCleanupEnd(NULL,&receipt);
    return doc_renderer_call_end(&call,status);
}
XUI_API int xuiDocumentRendererSetFontResolverOwned(xui_document_renderer renderer,
    xui_doc_font_owned_proc callback,void* user,const xui_callback_owner_t* owner)
{return doc_renderer_set_callback(renderer,0,(doc_renderer_callback_t){.font=callback},callback!=NULL,user,owner);}
XUI_API int xuiDocumentRendererSetObjectMeasureOwned(xui_document_renderer renderer,
    xui_doc_object_measure_owned_proc callback,void* user,const xui_callback_owner_t* owner)
{return doc_renderer_set_callback(renderer,1,(doc_renderer_callback_t){.measure=callback},callback!=NULL,user,owner);}
XUI_API int xuiDocumentRendererSetObjectDrawOwned(xui_document_renderer renderer,
    xui_doc_object_draw_owned_proc callback,void* user,const xui_callback_owner_t* owner)
{return doc_renderer_set_callback(renderer,2,(doc_renderer_callback_t){.draw=callback},callback!=NULL,user,owner);}

#if XUI_ENABLE_WEBVIEW
static void doc_renderer_web_objects_changed(void* user)
{
    xui_document_renderer renderer = user;
    renderer->web_objects_dirty = true;
    if (renderer->web_owner_changed) renderer->web_owner_changed(renderer->web_owner);
}

static void doc_renderer_web_provider_gone(void* user)
{
    xui_document_renderer renderer = user;
    xuiLifetimeUnwatch(&renderer->web_change_link);
    renderer->web_provider = NULL;
    doc_renderer_web_objects_changed(renderer);
}

int doc_render_set_web_provider(xui_document_renderer renderer,
    xui_doc_web_provider provider, xui_lifetime_invalidate_proc changed, void* user)
{
    doc_renderer_call_t call = {0};
    int status = doc_renderer_call_begin(renderer, &call, false, false);
    if (status == XUI_OK && (renderer->retiring || renderer->context != call.context ||
        call.context->bCloseRequested || call.context->bDestroyPending || call.context->bDestroying))
        status = XUI_ERROR_INVALID_STATE;
    if (status != XUI_OK || (renderer->web_provider == provider &&
        renderer->web_owner_changed == changed && renderer->web_owner == user))
        return doc_renderer_call_end(&call, status);
    if (provider && (renderer->object_measure || renderer->object_draw ||
        renderer->desc.onObjectMeasure || renderer->desc.onObjectDraw))
        return doc_renderer_call_end(&call, XUI_ERROR_INVALID_STATE);
    if (provider) {
        status = doc_web_watch_renderer(provider, call.context,
            &renderer->web_provider_link, &renderer->web_change_link,
            doc_renderer_web_provider_gone, changed ? doc_renderer_web_objects_changed : NULL, renderer);
        if (status != XUI_OK) return doc_renderer_call_end(&call, status);
    } else {
        xuiLifetimeUnwatch(&renderer->web_change_link);
        xuiLifetimeUnwatch(&renderer->web_provider_link);
    }
    renderer->web_provider = provider;
    renderer->web_owner_changed = changed;
    renderer->web_owner = user;
    renderer->web_objects_dirty = true;
    return doc_renderer_call_end(&call, XUI_OK);
}

XUI_API int xuiDocumentRendererSetWebProvider(xui_document_renderer renderer,
    xui_doc_web_provider provider)
{
    return doc_render_set_web_provider(renderer, provider, NULL, NULL);
}
#endif

static void doc_renderer_begin_retire(xui_document_renderer renderer)
{
    if (renderer->retiring) return;
    renderer->retiring = true;
#if XUI_ENABLE_WEBVIEW
    /* No new renderer operation can start. Detach the widget observer even
     * if paint resources make the physical retirement take another turn. */
    xuiLifetimeUnwatch(&renderer->web_change_link);
    xuiLifetimeUnwatch(&renderer->web_provider_link);
    renderer->web_provider = NULL;
    renderer->web_owner_changed = NULL;
    renderer->web_owner = NULL;
#endif
}
/* The renderer's outer operation holds native storage through snapshot Drop.
 * Snapshot selection is immutable even if Hold or the callback changes the
 * registration. The independent owner keeps the selected closure executable. */
static int doc_renderer_snapshot(xui_document_renderer root,unsigned slot,xui_callback_snapshot_t* snapshot)
{
    xui_callback_owner_t owner=root->callback_owners[slot];
    bool held=false;int status=xuiInternalCallbackHoldIsolated(&owner,&held);
    if(status!=XUI_OK){
        if(!held)return status;
        snapshot->pContext=root->context;snapshot->tOwner=owner;
        return xuiInternalCallbackSnapshotEnd(snapshot,status);
    }
    snapshot->pContext=root->context;snapshot->tOwner=owner;
    if(!root->context || root->context->bCloseRequested || root->context->bDestroyPending || root->context->bDestroying)
        return xuiInternalCallbackSnapshotEnd(snapshot,XUI_ERROR_INVALID_STATE);
    return XUI_OK;
}
int doc_render_work_shape_begin(xui_document_renderer renderer,xui_text_shape_t** output)
{
    if(!renderer || !output)return XUI_ERROR_INVALID_ARGUMENT;
    *output=NULL;xui_document_renderer root=doc_renderer_root(renderer);
    if(root->work_shape_active || root->work_blocked)return XUI_ERROR_BUSY;
    bool consumed=false,called=false;int status=xuiInternalTextShapeFreeOutcome(&root->work_shape,&consumed,&called);
    if(called)xuiInternalContextRecordFailure(root->context,status);
    if(!consumed && !called && status==XUI_ERROR_BUSY)return XUI_ERROR_BUSY;
    if(status!=XUI_OK)return status;
    if(!consumed)return XUI_ERROR_INVALID_STATE;
    root->work_shape_active=true;*output=&root->work_shape;return XUI_OK;
}
int doc_render_work_shape_end(xui_document_renderer renderer,xui_text_shape_t* shape,int prior)
{
    if(!shape)return prior;
    xui_document_renderer root=doc_renderer_root(renderer);
    if(shape!=&root->work_shape || !root->work_shape_active)return XUI_ERROR_INVALID_STATE;
    xui_cleanup_receipt_t receipt={0};xuiInternalCleanupStart(&receipt,prior);
    bool consumed=false,called=false;int status=xuiInternalTextShapeFreeOutcome(shape,&consumed,&called);
    if(called)xuiInternalContextCleanupOutcome(root->context,status,&receipt.status,&receipt.error);
    else xuiInternalCleanupAdd(&receipt,status);
    root->work_shape_active=false;if(!consumed)root->work_blocked=true;
    return xuiInternalCleanupEnd(NULL,&receipt);
}
void doc_render_work_shape_move(xui_document_renderer renderer,xui_text_shape_t* source,xui_text_shape_t* output)
{
    xui_document_renderer root=doc_renderer_root(renderer);
    /* Internal unique-owner move; source and destination are real slots. */
    *output=*source;memset(source,0,sizeof(*source));root->work_shape_active=false;
}
int doc_render_resolve_font(xui_document_renderer renderer,const char* family,uint32 marks,float size,xui_font* output)
{
    xui_document_renderer root=doc_renderer_root(renderer);*output=NULL;
    xui_doc_font_owned_proc callback=root->font_resolver;
    if(!callback)return XUI_OK;
    void* user=root->callback_users[0];xui_callback_snapshot_t snapshot={0};
    int status=doc_renderer_snapshot(root,0,&snapshot);if(status!=XUI_OK)return status;
    xui_doc_font_output_t result={0};status=xuiDocumentFontOutputInit(root,&result);
    if(status==XUI_OK)status=callback(root,family,marks,size,&result,user);
    if(status>1)status=XUI_ERROR_INVALID_ARGUMENT;
    if(status>=0 && (root->retiring || !root->context || root->context->bCloseRequested || root->context->bDestroyPending || root->context->bDestroying))status=XUI_ERROR_INVALID_STATE;
    if(status==1 && !result._pFont)status=XUI_ERROR_INVALID_STATE;
    xerror* first=xrtTakeError();
    if(status>=0 && first)status=XUI_ERROR_CALLBACK_FAILED;
    if(status==1){
        xui_font font=result._pFont;size_t index;
        for(index=0;index<root->font_count;++index)if(root->fonts[index].font==font)break;
        if(index==root->font_count){
            status=doc_render_reserve((void**)&root->fonts,&root->font_capacity,root->font_count+1,sizeof(*root->fonts));
            if(status==XUI_OK){root->fonts[root->font_count++]=(doc_sized_font){NULL,font,0};result._pFont=NULL;}
            else first=xrtTakeError();
        }else status=XUI_OK;
        if(status==XUI_OK)*output=font;
    }
    xuiInternalContextCleanupOutcome(root->context,xuiDocumentFontOutputDisposeChecked(&result),&status,&first);
    return xuiInternalCallbackSnapshotEndOutcome(&snapshot,status,first);
}
int doc_render_measure_object(xui_document_renderer renderer,xui_doc_node_id node,float width,xui_vec2_t* size,float* baseline)
{
    xui_document_renderer root=doc_renderer_root(renderer);
#if XUI_ENABLE_WEBVIEW
    if (root->web_provider)
        return xuiDocumentWebObjectMeasure(renderer->snapshot, node, width,
            renderer->desc.fZoom, size, baseline, root->web_provider);
#endif
    xui_doc_object_measure_owned_proc callback=root->object_measure;
    if(!callback)return renderer->desc.onObjectMeasure ? renderer->desc.onObjectMeasure(renderer->snapshot,node,width,renderer->desc.fZoom,size,baseline,renderer->desc.pUser):XUI_ERROR_UNSUPPORTED;
    void* user=root->callback_users[1];xui_callback_snapshot_t snapshot={0};
    int status=doc_renderer_snapshot(root,1,&snapshot);if(status!=XUI_OK)return status;
    status=callback(root,renderer->snapshot,node,width,renderer->desc.fZoom,size,baseline,user);
    if(status>0)status=XUI_ERROR_INVALID_ARGUMENT;
    return xuiInternalCallbackSnapshotEnd(&snapshot,status);
}
static int doc_render_draw_object(xui_document_renderer renderer,xui_doc_node_id node,xui_draw_context draw,xui_rect_t bounds)
{
    xui_document_renderer root=doc_renderer_root(renderer);
#if XUI_ENABLE_WEBVIEW
    if (root->web_provider) {
        return xuiDocumentWebObjectDraw(renderer->snapshot, node, draw,
            bounds, root->web_provider);
    }
#endif
    xui_doc_object_draw_owned_proc callback=root->object_draw;
    if(!callback)return renderer->desc.onObjectDraw ? renderer->desc.onObjectDraw(renderer->snapshot,node,draw,bounds,renderer->desc.pUser):XUI_ERROR_UNSUPPORTED;
    void* user=root->callback_users[2];xui_callback_snapshot_t snapshot={0};
    int status=doc_renderer_snapshot(root,2,&snapshot);if(status!=XUI_OK)return status;
    status=callback(root,renderer->snapshot,node,draw,bounds,user);
    if(status>0)status=XUI_ERROR_INVALID_ARGUMENT;
    return xuiInternalCallbackSnapshotEnd(&snapshot,status);
}
static xui_font* doc_renderer_font_slot(xui_document_renderer r,unsigned index)
{
    static const size_t offsets[]={offsetof(xui_doc_font_set_t,normal),offsetof(xui_doc_font_set_t,bold),
        offsetof(xui_doc_font_set_t,italic),offsetof(xui_doc_font_set_t,boldItalic),offsetof(xui_doc_font_set_t,monospace)};
    return (xui_font*)((unsigned char*)&r->desc.tFonts+offsets[index]);
}
static void doc_renderer_context_gone(void* raw)
{((xui_document_renderer)raw)->context=NULL;}
XUI_API xui_context xuiDocumentRendererGetContext(xui_document_renderer r)
{return r && !r->destroying ? r->context:NULL;}
XUI_API bool xuiDocumentRendererOwnershipBusy(xui_document_renderer r)
{return doc_render_destroy_ready(r)!=XUI_OK;}
XUI_API int xuiDocumentRendererLifetimeWatch(xui_document_renderer r,xui_lifetime_link_t* link,xui_lifetime_invalidate_proc invalidated,void* user)
{
    if(!r || r->destroying || r->lifecycle!=r || !link || !invalidated)return XUI_ERROR_INVALID_ARGUMENT;
    if(r->creator_thread!=xrtThreadCurrentId())return XUI_ERROR_BUSY;
    if(link->pNext || link->ppPrevious || link->onInvalidate || link->pUser)return XUI_ERROR_INVALID_STATE;
    link->pNext=r->lifetime_links;link->ppPrevious=&r->lifetime_links;link->onInvalidate=invalidated;link->pUser=user;
    if(link->pNext)link->pNext->ppPrevious=&link->pNext;
    r->lifetime_links=link;return XUI_OK;
}
static bool doc_renderer_shape_trace(const xui_text_shape_t* shape,xrtownershipvisitor visit,void* user)
{return xuiInternalTextShapeTraceOwnership(shape,visit,user);}
static bool doc_renderer_block_trace(const doc_render_block* block,xrtownershipvisitor visit,void* user)
{
    for(size_t i=0;i<block->run_count;++i)if(!doc_renderer_shape_trace(&block->runs[i].shape,visit,user))return false;
    for(size_t i=0;i<block->paint_seed_count;++i)
        if(!block->paint_seeds[i].source_run && !doc_renderer_shape_trace(&block->paint_seeds[i].shape,visit,user))return false;
    for(size_t i=0;i<block->paint_group_count;++i)
        if(!block->paint_groups[i].shared_seed && !block->paint_groups[i].variant_span && !doc_renderer_shape_trace(&block->paint_groups[i].shape,visit,user))return false;
    for(const doc_render_paint_variant* variant=block->variants;variant;variant=variant->next)
        for(size_t i=0;i<variant->span_count;++i)
            if(!variant->spans[i].source_run && !doc_renderer_shape_trace(&variant->spans[i].shape,visit,user))return false;
    return true;
}
int doc_render_block_ready(const doc_render_block* block,bool managed)
{
    int status;
    for(size_t i=0;i<block->run_count;++i){status=xuiInternalTextShapeReady(&block->runs[i].shape,managed);if(status!=XUI_OK)return status;}
    for(size_t i=0;i<block->paint_seed_count;++i)if(!block->paint_seeds[i].source_run){status=xuiInternalTextShapeReady(&block->paint_seeds[i].shape,managed);if(status!=XUI_OK)return status;}
    for(size_t i=0;i<block->paint_group_count;++i)if(!block->paint_groups[i].shared_seed && !block->paint_groups[i].variant_span){status=xuiInternalTextShapeReady(&block->paint_groups[i].shape,managed);if(status!=XUI_OK)return status;}
    for(const doc_render_paint_variant* variant=block->variants;variant;variant=variant->next)
        for(size_t i=0;i<variant->span_count;++i)if(!variant->spans[i].source_run){status=xuiInternalTextShapeReady(&variant->spans[i].shape,managed);if(status!=XUI_OK)return status;}
    return XUI_OK;
}
/* The height tree is followed by a maximum width and a state byte per
 * group. Zero still marks groups that have never owned a layout. */
enum { DOC_LAYOUT_GROUP = 64 };
enum { DOC_GROUP_DIRTY = 1, DOC_GROUP_EXACT = 2, DOC_GROUP_PARTIAL = 4, DOC_GROUP_UNCACHED = 8 };
static size_t doc_render_group_count(size_t count)
{
    return (count + DOC_LAYOUT_GROUP - 1) / DOC_LAYOUT_GROUP;
}
static unsigned char* doc_render_layout_groups(double* heights, size_t count)
{
    return (unsigned char*)(heights + count + 1 + doc_render_group_count(count));
}
static void doc_render_dirty_size(xui_document_renderer r, const doc_render_block* b)
{
    if (r->heights) {
        size_t group = (size_t)(b - r->blocks) / DOC_LAYOUT_GROUP;
        unsigned char* state = doc_render_layout_groups(r->heights, r->count);
        if (state[group]) state[group] = DOC_GROUP_DIRTY;
    }
    r->size_dirty = 1;
}
static size_t doc_render_skip_empty(xui_document_renderer r, size_t i)
{
    if (!r->blocks) return r->count;
    if (r->heights) {
        const unsigned char* used = doc_render_layout_groups(r->heights, r->count);
        while (i < r->count && !used[i / DOC_LAYOUT_GROUP]) i += DOC_LAYOUT_GROUP;
    }
    return i;
}
static inline size_t doc_render_next_layout(xui_document_renderer r, size_t i)
{
    return i % DOC_LAYOUT_GROUP ? i : doc_render_skip_empty(r, i);
}
#define DOC_FOR_LAYOUT_BLOCK(r, i) \
    for (size_t i = doc_render_skip_empty((r), 0); i < (r)->count; i = doc_render_next_layout((r), i + 1))

static int doc_renderer_paint_ready(xui_document_renderer r)
{
    xui_document_renderer root=doc_renderer_root(r);
    bool managed=root->group!=NULL;int status=r==root ? doc_render_work_ready(root):XUI_OK;
    if(status!=XUI_OK)return status;
    DOC_FOR_LAYOUT_BLOCK(r, i) {
        if (!r->blocks[i].cache_bytes) continue;
        status = doc_render_block_ready(&r->blocks[i], managed);
        if (status != XUI_OK) return status;
    }
    return doc_rows_paint_ready(r->source_rows,managed);
}
int doc_render_destroy_ready(xui_document_renderer renderer)
{
    if(!renderer || renderer->lifecycle!=renderer)return XUI_ERROR_INVALID_ARGUMENT;
    if(renderer->creator_thread!=xrtThreadCurrentId() || renderer->destroying || renderer->calls)return XUI_ERROR_BUSY;
    return doc_renderer_paint_ready(renderer);
}
XUI_API bool xuiDocumentRendererTraceOwnership(xui_document_renderer r,xrtownershipvisitor visit,void* user)
{
    if(!r || r->lifecycle!=r || !visit || r->destroying || r->calls)return false;
    if(r->creator_thread!=xrtThreadCurrentId())return false;
    /* Raw descriptor callbacks remain C interoperability, never hidden
     * language-owning leaves. Safe declarations use the three Owned setters. */
    if(r->desc.onFont || r->desc.onObjectMeasure || r->desc.onObjectDraw)return false;
    if(r->snapshot){xrtownershipref ref=xuiDocumentSnapshotOwnership(r->snapshot);if(!ref.Data || !visit(ref,user))return false;}
    if(r->input){xrtownershipref ref=xuiDocumentPrepareOwnership(r->input);if(!ref.Data || !visit(ref,user))return false;}
    if(!doc_render_work_trace(r,visit,user))return false;
    if(r->group && !visit(xuiInternalGroupOwnership(r->group),user))return false;
    for(unsigned i=0;i<3;++i)if(r->callback_owners[i].tReference.Ops &&
        !visit(r->callback_owners[i].tReference,user))return false;
    for(unsigned i=0;i<5;++i)if((r->owned_font_mask&(1u<<i)) && !visit(xuiFontOwnership(*doc_renderer_font_slot(r,i)),user))return false;
    if(r->group)for(size_t i=0;i<r->font_count;++i)
        if(r->fonts[i].font && !visit(xuiFontOwnership(r->fonts[i].font),user))return false;
    DOC_FOR_LAYOUT_BLOCK(r, i)
        if (!doc_renderer_block_trace(&r->blocks[i], visit, user)) return false;
    return doc_rows_trace_ownership(r->source_rows,visit,user);
}

static int doc_impl_SetSnapshot(xui_document_renderer r, xui_document_snapshot s, xui_document_change_set changes);
static int doc_impl_SetSourceInput(xui_document_renderer r, xui_document_prepare p);
static int doc_impl_SetMode(xui_document_renderer r, uint32_t mode);
static int doc_impl_InvalidateObjects(xui_document_renderer r);
static int doc_impl_InvalidateFonts(xui_document_renderer r);
static int doc_impl_SetActivePosition(xui_document_renderer r, const xui_doc_position_t* p);
static int doc_impl_GetActiveSourceRange(xui_document_renderer r, uint64_t* start, uint64_t* end);
static int doc_impl_Layout(xui_document_renderer r, double width, double top, double height);
static int doc_impl_GetSize(xui_document_renderer r, xui_doc_rect_t* size, int* exact);
static int doc_impl_HitTest(xui_document_renderer r, double x, double y, xui_doc_position_t* out);
static int doc_impl_HitTaskMarker(xui_document_renderer r,
    double x, double y, xui_doc_node_id* item);
static int doc_impl_HitTestCell(xui_document_renderer r, double x, double y, xui_doc_cell_hit_t* out);
static int doc_impl_GetCellRect(xui_document_renderer r, xui_doc_node_id cell, xui_doc_cell_hit_t* out);
static int doc_impl_GetNodeRect(xui_document_renderer r, xui_doc_node_id id, xui_doc_rect_t* out);
static int doc_impl_GetCaretRect(xui_document_renderer r, const xui_doc_position_t* p, xui_doc_rect_t* out);
static int doc_impl_GetLineRange(xui_document_renderer r,
    const xui_doc_position_t* position, xui_doc_range_t* out);
static int doc_impl_GetRangeRects(xui_document_renderer r,
    const xui_doc_range_t* range, doc_query_rows* rows);
static int doc_impl_Draw(xui_document_renderer r, xui_draw_context draw, double ox, double oy, xui_rect_t clip,
    const xui_doc_range_t* selection, uint32_t selection_color);
static int doc_impl_GetStats(xui_document_renderer r, xui_doc_renderer_stats_t* out);

/* Image sources may name a surface in the owning XUI context. The registry
 * owns the handle; resolve it for each operation so replacement/removal never
 * leaves a cached dangling surface in the renderer. */
static int doc_render_image_surface(xui_document_renderer r, doc_node* n,
    xui_surface* surface, xui_surface_desc_t* desc)
{
    xui_resource resource;
    const char* name = doc_string(n->resource);
    if (!(name) || !(name[0])) return XUI_ERROR_UNSUPPORTED;
    resource = xuiResourceFind(r->context, name);
    if (!resource || xuiResourceGetKind(resource) != XUI_RESOURCE_SURFACE) return XUI_ERROR_UNSUPPORTED;
    *surface = (xui_surface)xuiResourceGetHandle(resource);
    if (!*surface || xuiInternalXgeSurfaceGetDesc(*surface, desc) != XUI_OK ||
        desc->iWidth <= 0 || desc->iHeight <= 0) return XUI_ERROR_UNSUPPORTED;
    return XUI_OK;
}
int doc_render_image_measure(xui_document_renderer r, doc_node* n, double available, xui_vec2_t* size)
{
    xui_surface surface; xui_surface_desc_t desc = {0};
    double width, height, zoom = r->desc.fZoom;
    int result;
    r->has_named_images = 1;
    result = doc_render_image_surface(r, n, &surface, &desc);
    if (result != XUI_OK) return result;
    width = n->attrs->fWidth > 0 ? n->attrs->fWidth : desc.iWidth;
    height = n->attrs->fHeight > 0 ? n->attrs->fHeight : desc.iHeight;
    if (n->attrs->fWidth > 0 && n->attrs->fHeight == 0) height *= width / desc.iWidth;
    if (n->attrs->fHeight > 0 && n->attrs->fWidth == 0) width *= height / desc.iHeight;
    width *= zoom; height *= zoom;
    if (width > available) { height *= available / width; width = available; }
    if (!isfinite(width) || !isfinite(height) || width <= 0 || height <= 0 ||
        width > FLT_MAX || height > FLT_MAX) return XUI_DOC_ERROR_LIMIT;
    size->fX = (float)width; size->fY = (float)height;
    return XUI_OK;
}
int doc_render_image_draw(xui_document_renderer r, doc_node* n, xui_draw_context draw, xui_rect_t bounds)
{
    xui_surface surface; xui_surface_desc_t desc = {0};
    int result = doc_render_image_surface(r, n, &surface, &desc);
    if (result != XUI_OK) return XUI_ERROR_UNSUPPORTED;
    return xuiInternalDrawSurface(draw, surface,
        (xui_rect_t){0, 0, (float)desc.iWidth, (float)desc.iHeight}, bounds, XUI_COLOR_WHITE, 0);
}
static int doc_render_image_placeholder(xui_document_renderer r, doc_node* n,
    xui_draw_context draw, xui_rect_t bounds)
{
    char alt[128];
    uint64_t bytes = n ? doc_seq_size(n->text) : 0;
    int result;
    if (r->desc.iImagePlaceholderColor) {
        result = xuiInternalDrawRectFill(draw, bounds,
            r->desc.iImagePlaceholderColor);
        if (result != XUI_OK) return result;
    }
    if (r->desc.iImageBorderColor) {
        result = xuiInternalDrawRectStroke(draw, bounds, 1,
            r->desc.iImageBorderColor);
        if (result != XUI_OK) return result;
    }
    if (!(bytes) || !(r->desc.iImageTextColor)) return XUI_OK;
    if (bytes >= sizeof(alt)) bytes = sizeof(alt) - 1;
    result = doc_seq_read(n->text, 0, alt, bytes);
    if (result != XUI_OK) return result;
    while (bytes && !doc_utf8(alt, bytes)) bytes--;
    if (!bytes) return XUI_OK;
    alt[bytes] = 0;
    return xuiInternalDrawText(draw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=r->desc.tFonts.normal, .sText=alt, .iTextSize=-1, .sLanguage=doc_effective_text_attrs(r->snapshot->state,n).sLanguage, .iFlags=XUI_TEXT_SHAPE_DEFAULT}, bounds, r->desc.iImageTextColor, XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
}

/* SOURCE rows keep layout ownership in an implicit treap. A source edit only
 * replaces its neighboring rows; suffix byte positions shift lazily. VISUAL
 * and LIVE retain their separate flat directory. */
struct doc_source_row {
    struct doc_source_row *left, *right;
    doc_render_block block;
    uint64_t priority;
    size_t count, cache_bytes;
    bool unmeasured, unsettled_height, uniform_estimate;
    double height, width;
    int64_t shift;
};
/* Read-only traversal: never call the indexed row accessor here, because its
 * lazy source-offset propagation writes fields and is not valid under freeze. */
static bool doc_rows_trace_ownership(const doc_source_row* row,xrtownershipvisitor visit,void* user)
{
    return !row || (doc_rows_trace_ownership(row->left,visit,user) &&
        doc_renderer_block_trace(&row->block,visit,user) && doc_rows_trace_ownership(row->right,visit,user));
}
static int doc_rows_paint_ready(const doc_source_row* row,bool managed)
{
    /* Uncached source subtrees own no shaped text to check before a splice. */
    if (!row || !row->cache_bytes) return XUI_OK;
    int status=doc_rows_paint_ready(row->left,managed);if(status!=XUI_OK)return status;
    status=doc_render_block_ready(&row->block,managed);return status!=XUI_OK ? status:doc_rows_paint_ready(row->right,managed);
}

/* Preparing a resident block can release shaped text even when another
 * run defers cleanup. The splice will only subtract what remains. */
static int doc_render_prepare_cached_block(xui_document_renderer r, doc_render_block* b, bool* complete)
{
    size_t previous = b->cache_bytes;
    int status = doc_render_block_prepare(r, b, complete);
    r->cache_bytes = r->cache_bytes - previous + b->cache_bytes;
    doc_render_dirty_size(r, b);
    return status;
}

static int doc_rows_range_prepare(xui_document_renderer renderer,doc_source_row* row,size_t first,size_t end,bool* complete)
{
    *complete=true;if(!row || !row->cache_bytes || first>=end)return XUI_OK;
    size_t left=row->left ? row->left->count:0;
    bool a=true,b=true,c=true;xui_cleanup_receipt_t receipt={0};xuiInternalCleanupStart(&receipt,XUI_OK);int status;
    if(first<left){status=doc_rows_range_prepare(renderer,row->left,first,end<left ? end:left,&a);if(status!=XUI_STATUS_DEFERRED)xuiInternalCleanupAdd(&receipt,status);}
    if(first<=left && end>left){status=doc_render_prepare_cached_block(renderer,&row->block,&b);if(status!=XUI_STATUS_DEFERRED)xuiInternalCleanupAdd(&receipt,status);}
    if(end>left+1){status=doc_rows_range_prepare(renderer,row->right,first>left+1 ? first-left-1:0,end-left-1,&c);if(status!=XUI_STATUS_DEFERRED)xuiInternalCleanupAdd(&receipt,status);}
    doc_rows_update(row);*complete=a&&b&&c;status=xuiInternalCleanupEnd(NULL,&receipt);
    return status!=XUI_OK ? status:*complete ? XUI_OK:XUI_STATUS_DEFERRED;
}

static int doc_renderer_paint_prepare(xui_document_renderer renderer,bool* complete)
{
    *complete=true;xui_cleanup_receipt_t receipt={0};xuiInternalCleanupStart(&receipt,XUI_OK);
    bool workComplete=true;int workStatus=renderer->lifecycle==renderer ? doc_render_work_prepare(renderer,&workComplete):XUI_OK;
    if(workStatus!=XUI_STATUS_DEFERRED)xuiInternalCleanupAdd(&receipt,workStatus);
    if(!workComplete)*complete=false;
    DOC_FOR_LAYOUT_BLOCK(renderer, i) {
        bool done=false;int status=doc_render_prepare_cached_block(renderer,&renderer->blocks[i],&done);
        if(status!=XUI_STATUS_DEFERRED)xuiInternalCleanupAdd(&receipt,status);
        if(!done)*complete=false;
    }
    bool rows=true;int status=doc_rows_range_prepare(renderer,renderer->source_rows,0,renderer->count,&rows);
    if(status!=XUI_STATUS_DEFERRED)xuiInternalCleanupAdd(&receipt,status);
    if(!rows)*complete=false;
    status=xuiInternalCleanupEnd(NULL,&receipt);
    return status!=XUI_OK ? status:*complete ? XUI_OK:XUI_STATUS_DEFERRED;
}

int doc_render_destroy_prepare(xui_document_renderer renderer,bool* complete)
{
    if(!renderer || renderer->lifecycle!=renderer || !complete)return XUI_ERROR_INVALID_ARGUMENT;
    *complete=false;if(renderer->creator_thread!=xrtThreadCurrentId())return XUI_ERROR_BUSY;
    if(renderer->destroying)return XUI_ERROR_INVALID_STATE;
    doc_renderer_begin_retire(renderer);if(renderer->calls)return XUI_STATUS_DEFERRED;
    ++renderer->calls;int status=doc_renderer_paint_prepare(renderer,complete);--renderer->calls;
    return status;
}
static size_t doc_rows_count(doc_source_row* n) { return n ? n->count : 0; }
static double doc_rows_height(doc_source_row* n) { return n ? n->height : 0; }
static double doc_rows_width(doc_source_row* n) { return n ? n->width : 0; }
/* A width change can refresh font metrics. Only skip subtrees whose rows
 * all still carry the same untouched estimate, including after a splice. */
static bool doc_rows_estimated_at(const doc_source_row* n, double height)
{
    return !n || (n->uniform_estimate && n->block.height == height);
}
static size_t doc_rows_cache_bytes(doc_source_row* n) { return n ? n->cache_bytes : 0; }
static void doc_rows_update(doc_source_row* n)
{
    if (!n) return;
    n->count = doc_rows_count(n->left) + 1 + doc_rows_count(n->right);
    n->height = doc_rows_height(n->left) + n->block.height + doc_rows_height(n->right);
    n->width = fmax(n->block.width, fmax(doc_rows_width(n->left), doc_rows_width(n->right)));
    n->unmeasured = !n->block.measured || n->block.line_partial ||
        (n->left && n->left->unmeasured) || (n->right && n->right->unmeasured);
    n->unsettled_height = (n->block.height_uncertain && !n->block.ever_measured) ||
        (n->left && n->left->unsettled_height) || (n->right && n->right->unsettled_height);
    n->cache_bytes = doc_rows_cache_bytes(n->left) + n->block.cache_bytes + doc_rows_cache_bytes(n->right);
    n->uniform_estimate = !n->cache_bytes && !n->block.ever_measured &&
        doc_rows_estimated_at(n->left, n->block.height) && doc_rows_estimated_at(n->right, n->block.height);
}
static uint64_t doc_rows_shift_offset(uint64_t value, int64_t shift)
{
    return shift >= 0 ? value + (uint64_t)shift : value - (uint64_t)(-shift);
}
static void doc_rows_apply(doc_source_row* n, int64_t shift)
{
    size_t i;
    if (!n || !shift) return;
    n->block.source_start = doc_rows_shift_offset(n->block.source_start, shift);
    n->block.source_end = doc_rows_shift_offset(n->block.source_end, shift);
    n->block.text_start = doc_rows_shift_offset(n->block.text_start, shift);
    n->block.text_end = doc_rows_shift_offset(n->block.text_end, shift);
    if (n->block.line_partial)
        n->block.line_cutoff = doc_rows_shift_offset(n->block.line_cutoff, shift);
    for (i = 0; i < n->block.fragment_count; i++) {
        n->block.fragments[i].start = doc_rows_shift_offset(n->block.fragments[i].start, shift);
        n->block.fragments[i].end = doc_rows_shift_offset(n->block.fragments[i].end, shift);
    }
    for (i = 0; i < n->block.run_count; i++)
        n->block.runs[i].base_offset = doc_rows_shift_offset(n->block.runs[i].base_offset, shift);
    n->shift += shift;
}
static void doc_rows_push(doc_source_row* n)
{
    if (!n || !n->shift) return;
    doc_rows_apply(n->left, n->shift);
    doc_rows_apply(n->right, n->shift);
    n->shift = 0;
}
static doc_source_row* doc_rows_join(doc_source_row* left, doc_source_row* right)
{
    if (!left) return right;
    if (!right) return left;
    if (left->priority <= right->priority) {
        doc_rows_push(left);
        left->right = doc_rows_join(left->right, right);
        doc_rows_update(left);
        return left;
    }
    doc_rows_push(right);
    right->left = doc_rows_join(left, right->left);
    doc_rows_update(right);
    return right;
}
static void doc_rows_split(doc_source_row* n, size_t count, doc_source_row** left, doc_source_row** right)
{
    size_t before;
    if (!n) { *left = *right = NULL; return; }
    doc_rows_push(n);
    before = doc_rows_count(n->left);
    if (count <= before) {
        doc_rows_split(n->left, count, left, &n->left);
        doc_rows_update(n); *right = n;
    } else {
        doc_rows_split(n->right, count - before - 1, &n->right, right);
        doc_rows_update(n); *left = n;
    }
}
static doc_source_row* doc_rows_at(doc_source_row* n, size_t index)
{
    while (n) {
        size_t before = doc_rows_count(n->left);
        doc_rows_push(n);
        if (index < before) n = n->left;
        else if (index == before) return n;
        else { index -= before + 1; n = n->right; }
    }
    return NULL;
}
static size_t doc_rows_source_at(doc_source_row* n, uint64_t offset)
{
    size_t base = 0, found = 0;
    while (n) {
        size_t before = doc_rows_count(n->left);
        doc_rows_push(n);
        if (n->block.source_start <= offset) {
            found = base + before;
            base += before + 1; n = n->right;
        } else n = n->left;
    }
    return found;
}
static double doc_rows_height_before(doc_source_row* n, size_t index)
{
    double height = 0;
    while (n && index) {
        size_t before = doc_rows_count(n->left);
        if (index <= before) n = n->left;
        else {
            height += doc_rows_height(n->left) + n->block.height;
            index -= before + 1; n = n->right;
        }
    }
    return height;
}
static size_t doc_rows_first_unsettled_before(doc_source_row* n,
    size_t limit, size_t base)
{
    size_t at, found;
    if (!n || !n->unsettled_height || base >= limit) return SIZE_MAX;
    at = base + doc_rows_count(n->left);
    found = doc_rows_first_unsettled_before(n->left, limit, base);
    if (found != SIZE_MAX) return found;
    if (at < limit && n->block.height_uncertain && !n->block.ever_measured)
        return at;
    return doc_rows_first_unsettled_before(n->right, limit, at + 1);
}
static size_t doc_rows_at_y(doc_source_row* n, double y)
{
    size_t base = 0, count = doc_rows_count(n);
    while (n) {
        double before = doc_rows_height(n->left);
        size_t rows = doc_rows_count(n->left);
        if (y < before) n = n->left;
        else if (y < before + n->block.height) return base + rows;
        else { y -= before + n->block.height; base += rows + 1; n = n->right; }
    }
    return count ? count - 1 : 0;
}
static void doc_rows_refresh(doc_source_row* n, size_t index)
{
    size_t before;
    if (!n) return;
    before = doc_rows_count(n->left);
    if (index < before) doc_rows_refresh(n->left, index);
    else if (index > before) doc_rows_refresh(n->right, index - before - 1);
    doc_rows_update(n);
}
static int doc_rows_unmeasure(xui_document_renderer r, doc_source_row* n, double line_height)
{
    if (doc_rows_estimated_at(n, line_height)) return XUI_OK;
    int status = doc_rows_unmeasure(r, n->left, line_height);
    if (status == XUI_OK && n->block.cache_bytes) status = doc_render_block_free(r, &n->block);
    if (status == XUI_OK) {
        n->block.height = line_height;
        n->block.ever_measured = 0;
        status = doc_rows_unmeasure(r, n->right, line_height);
    }
    doc_rows_update(n);
    return status;
}
/* Splices and directory teardown prepare all paint owners before unlinking
 * the rows. A failed build only contains fresh rows without layout storage. */
static void doc_rows_dispose_structure(xui_document_renderer renderer,
    doc_source_row* row, xui_cleanup_receipt_t* receipt)
{
    if (!row) return;
    doc_rows_dispose_structure(renderer, row->left, receipt);
    doc_rows_dispose_structure(renderer, row->right, receipt);
    if (row->block.cache_bytes)
        xuiInternalCleanupAdd(receipt, doc_render_block_free(renderer, &row->block));
    free(row);
}
static int doc_rows_free(xui_document_renderer renderer,doc_source_row* row)
{
    xui_cleanup_receipt_t receipt={0};xuiInternalCleanupStart(&receipt,XUI_OK);
    doc_rows_dispose_structure(renderer,row,&receipt);
    return xuiInternalCleanupEnd(NULL,&receipt);
}
/* Cleanup can consume some shapes before returning busy. Publish the
 * remaining bytes and invalidate exactness even when the caller will retry. */
static int doc_render_reset_block(xui_document_renderer r, doc_render_block* b, bool reflow)
{
    size_t bytes = b->cache_bytes;
    int status = reflow ? doc_render_block_reflow(r, b) : doc_render_block_free(r, b);
    r->cache_bytes = r->cache_bytes - bytes + b->cache_bytes;
    doc_render_dirty_size(r, b);
    return status == XUI_STATUS_DEFERRED ? XUI_ERROR_BUSY : status;
}
static void doc_render_evict(xui_document_renderer r, doc_render_block* b)
{
    (void)doc_render_reset_block(r, b, false);
    r->stats.iLayoutCacheEvictions++;
}
static void doc_render_evict_outside(xui_document_renderer r, doc_render_block* b, double y)
{
    if (b->cache_bytes && (y + b->height <= r->viewport_top ||
        y >= r->viewport_top + r->viewport_height)) doc_render_evict(r, b);
}
/* A group may still own busy paint after an eviction. Only a complete
 * pass can certify that it has no cached blocks. Shaping clears that hint. */
static void doc_render_trim_blocks(xui_document_renderer r, uint64_t limit,
    int reverse, size_t first_visible, size_t visible_end)
{
    size_t groups = doc_render_group_count(r->count);
    unsigned char* state = doc_render_layout_groups(r->heights, r->count);
    for (size_t step = 0; step < groups; step++) {
        size_t g = reverse ? groups - 1 - step : step;
        if (!state[g] || (state[g] & DOC_GROUP_UNCACHED)) continue;
        bool empty = true;
        size_t first = g * DOC_LAYOUT_GROUP, end = first + DOC_LAYOUT_GROUP;
        if (end > r->count) end = r->count;
        for (size_t j = 0; j < end - first; j++) {
            size_t index = reverse ? end - 1 - j : first + j;
            doc_render_block* b = &r->blocks[index];
            if (!b->cache_bytes) continue;
            if (index < first_visible || index >= visible_end) doc_render_evict(r, b);
            if (r->cache_bytes <= limit) return;
            if (b->cache_bytes) empty = false;
        }
        if (empty) state[g] |= DOC_GROUP_UNCACHED;
    }
}
static void doc_rows_trim_cache(xui_document_renderer r, doc_source_row* n, double y, int reverse)
{
    double row_y;
    if (!n || !n->cache_bytes || r->cache_bytes <= r->desc.iLayoutCacheBudgetBytes) return;
    row_y = y + doc_rows_height(n->left);
    if (reverse) doc_rows_trim_cache(r, n->right, row_y + n->block.height, reverse);
    else doc_rows_trim_cache(r, n->left, y, reverse);
    if (r->cache_bytes > r->desc.iLayoutCacheBudgetBytes)
        doc_render_evict_outside(r, &n->block, row_y);
    if (reverse) doc_rows_trim_cache(r, n->left, y, reverse);
    else doc_rows_trim_cache(r, n->right, row_y + n->block.height, reverse);
    doc_rows_update(n);
}
static uint64_t doc_rows_priority(uint64_t serial)
{
    serial += UINT64_C(0x9e3779b97f4a7c15);
    serial = (serial ^ (serial >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    serial = (serial ^ (serial >> 27)) * UINT64_C(0x94d049bb133111eb);
    return serial ^ (serial >> 31);
}
doc_render_block* doc_render_block_at_index(xui_document_renderer r, size_t index)
{
    doc_source_row* row;
    if (index >= r->count) return NULL;
    if (r->mode != XUI_DOC_SOURCE_TEXT) return &r->blocks[index];
    row = doc_rows_at(r->source_rows, index);
    return row ? &row->block : NULL;
}

doc_sequence* doc_render_source(xui_document_renderer r)
{
    return r->input ? doc_prepare_source_store(r->input) : r->snapshot->state->source;
}
int doc_render_live_base_to_input(xui_document_renderer r, uint64_t base, uint64_t* input)
{
    uint64_t old_size = doc_seq_size(r->snapshot->state->source);
    uint64_t new_size = doc_seq_size(doc_render_source(r));
    if (base < r->live_base_end) { *input = base; return XUI_OK; }
    if (new_size >= old_size) {
        if (base > UINT64_MAX - (new_size - old_size)) return XUI_DOC_ERROR_LIMIT;
        *input = base + new_size - old_size;
    } else {
        if (base < old_size - new_size) return XUI_DOC_ERROR_STALE;
        *input = base - (old_size - new_size);
    }
    return XUI_OK;
}
int doc_render_live_input_to_base(xui_document_renderer r, uint64_t input, uint64_t* base)
{
    uint64_t old_size = doc_seq_size(r->snapshot->state->source);
    uint64_t new_size = doc_seq_size(doc_render_source(r));
    if (!r->input || r->live_pending_full || input < r->live_start) { *base = input; return XUI_OK; }
    if (input < r->live_end) return XUI_DOC_ERROR_STALE;
    if (new_size >= old_size) {
        if (input < new_size - old_size) return XUI_DOC_ERROR_STALE;
        *base = input - (new_size - old_size);
    } else {
        if (input > UINT64_MAX - (old_size - new_size)) return XUI_DOC_ERROR_LIMIT;
        *base = input + old_size - new_size;
    }
    return XUI_OK;
}
int doc_render_live_text_edge(xui_document_renderer r, xui_doc_node_id node,
    uint64_t offset, unsigned affinity, uint64_t* source)
{
    xui_doc_position_t at = {.iSize = sizeof(at), .iDocumentId = r->snapshot->identity,
        .iRevision = r->snapshot->revision, .iKind = XUI_DOC_POSITION_TEXT,
        .iNodeId = node, .iOffset = offset, .iAffinity = affinity};
    int mapping, result = xuiDocumentPositionToSource(r->snapshot, &at, source, &mapping);
    if (result == XUI_OK && mapping == XUI_DOC_MAP_COLLAPSED) {
        /* A partial expansion still covers the entire source token. */
        at.iAffinity = affinity == XUI_DOC_AFTER ? XUI_DOC_BEFORE : XUI_DOC_AFTER;
        result = xuiDocumentPositionToSource(r->snapshot, &at, source, &mapping);
    }
    return result == XUI_OK && r->input ? doc_render_live_base_to_input(r, *source, source) : result;
}
int doc_render_live_position_source(xui_document_renderer r,
    const xui_doc_position_t* p, uint64_t* source)
{
    int mapping, result;
    if (p->iKind == XUI_DOC_POSITION_SOURCE) {
        if (!doc_prepare_position_valid(r->input, p)) return XUI_DOC_ERROR_STALE;
        *source = p->iOffset; return XUI_OK;
    }
    if (r->live_pending_full || p->iInputGeneration ||
        p->iDocumentId != r->snapshot->identity || p->iRevision != r->snapshot->revision)
        return XUI_DOC_ERROR_STALE;
    result = xuiDocumentPositionToSource(r->snapshot, p, source, &mapping);
    if (result != XUI_OK) return result;
    if (*source >= r->live_start && *source < r->live_base_end) return XUI_DOC_ERROR_STALE;
    return doc_render_live_base_to_input(r, *source, source);
}
int doc_render_compare(xui_document_renderer r, const xui_doc_position_t* a, const xui_doc_position_t* b, int* order)
{
    uint64_t left, right; int result;
    if (!r || !r->snapshot || !a || !b || !order) return XUI_ERROR_INVALID_ARGUMENT;
    if (!r->input) return xuiDocumentSnapshotComparePositions(r->snapshot, a, b, order);
    if (r->mode == XUI_DOC_LIVE_MARKDOWN) {
        result = doc_render_live_position_source(r, a, &left); if (result != XUI_OK) return result;
        result = doc_render_live_position_source(r, b, &right); if (result != XUI_OK) return result;
        *order = left < right ? -1 : left != right; return XUI_OK;
    }
    if (!doc_prepare_position_valid(r->input, a) || !doc_prepare_position_valid(r->input, b)) return XUI_DOC_ERROR_STALE;
    *order = a->iOffset < b->iOffset ? -1 : a->iOffset != b->iOffset; return XUI_OK;
}
int doc_render_copy_range(xui_document_renderer r, const xui_doc_range_t* range, char** text, uint64_t* bytes)
{
    int order, result; uint64_t start, end;
    if (!r->input) return xuiDocumentSnapshotCopyRange(r->snapshot, range, text, bytes);
    *text = NULL; *bytes = 0;
    result = doc_render_compare(r, &range->tAnchor, &range->tCaret, &order); if (result != XUI_OK) return result;
    if (r->mode == XUI_DOC_LIVE_MARKDOWN) {
        result = doc_render_live_position_source(r, order < 0 ? &range->tAnchor : &range->tCaret, &start);
        if (result == XUI_OK) result = doc_render_live_position_source(r, order < 0 ? &range->tCaret : &range->tAnchor, &end);
        if (result != XUI_OK) return result;
    } else {
        start = (order < 0 ? range->tAnchor : range->tCaret).iOffset;
        end = (order < 0 ? range->tCaret : range->tAnchor).iOffset;
    }
    if (end - start >= SIZE_MAX) return XUI_DOC_ERROR_LIMIT;
    *text = xrtMalloc((size_t)(end - start) + 1); if (!*text) return XUI_ERROR_OUT_OF_MEMORY;
    *bytes = end - start; doc_seq_read(doc_render_source(r), start, *text, *bytes); (*text)[*bytes] = 0; return XUI_OK;
}
static int doc_render_clear_checked(xui_document_renderer r,bool* completed)
{
    *completed=false;bool complete=false;int prepared=doc_renderer_paint_prepare(r,&complete);if(!complete)return prepared;
    *completed=true;
    xui_cleanup_receipt_t receipt={0};xuiInternalCleanupStart(&receipt,prepared);
    DOC_FOR_LAYOUT_BLOCK(r, i)
        xuiInternalCleanupAdd(&receipt, doc_render_block_free(r, &r->blocks[i]));
    xuiInternalCleanupAdd(&receipt,doc_rows_free(r,r->source_rows));
    free(r->blocks);free(r->heights);
    r->blocks = NULL; r->heights = NULL; r->source_rows = NULL; r->count = r->capacity = 0;
    r->cache_bytes = 0;
    r->size_width = 0; r->size_exact = 1; r->size_dirty = 1;
    r->live_height_prefix = 0;
    r->partial_hint_valid = 0;
    r->source_height_hint_valid = 0;
    r->has_named_images = 0;
    xrtMapClear(&r->block_index);
    return xuiInternalCleanupEnd(NULL,&receipt);
}
static int doc_render_clear(xui_document_renderer renderer)
{bool complete=false;return doc_render_clear_checked(renderer,&complete);}

static int doc_render_code_line_height(xui_document_renderer r,doc_node* node,double* output)
{
    xui_doc_attributes_t attrs={0};xui_font_metrics_t metrics={0};xui_font font=NULL;
    if(node)attrs=doc_effective_text_attrs(r->snapshot->state,node);
    attrs.iMarks|=XUI_DOC_CODE;
    int status=doc_layout_text_font(r,&attrs,0,&font);if(status!=XUI_OK)return status;
    status=xuiInternalXgeFontGetMetrics(font,&metrics);if(status!=XUI_OK)return status;
    *output=metrics.fLineHeight>0 ? metrics.fLineHeight:20*r->desc.fZoom;return XUI_OK;
}

static int doc_render_plain_ascii_line(doc_sequence* text,
    uint64_t start, uint64_t end, int* plain)
{
    char chunk[4096];
    uint64_t at;
    *plain = 0;
    if (end - start <= 8192) return XUI_OK;
    *plain = 1;
    for (at = start; at < end && *plain; ) {
        uint64_t n = end - at < sizeof(chunk) ? end - at :
            sizeof(chunk), i;
        int result = doc_seq_read(text, at, chunk, n);
        if (result != XUI_OK) return result;
        for (i = 0; i < n; i++)
            if ((unsigned char)chunk[i] < 0x20 ||
                (unsigned char)chunk[i] > 0x7e) {
                *plain = 0;
                break;
            }
        at += n;
    }
    return XUI_OK;
}
static int doc_render_code_slice(xui_document_renderer r, doc_node* node, double indent,
    uint64_t start, uint64_t end, uint64_t lines, double line_height)
{
    doc_render_block* b;
    int result;
    if (r->count >= 1000000 || lines > 1000000) return XUI_DOC_ERROR_LIMIT;
    result = doc_render_reserve((void**)&r->blocks, &r->capacity, r->count + 1, sizeof(*r->blocks));
    if (result != XUI_OK) return result;
    b = &r->blocks[r->count++]; memset(b, 0, sizeof(*b));
    b->node = node->id; b->indent = indent; b->code_slice = 1;
    b->text_start = start; b->text_end = end;
    b->height = lines * (line_height + r->desc.fLineGap * r->desc.fZoom);
    /* Protected scripts and tabs retain whole-line shaping. */
    xui_doc_attributes_t attrs = doc_effective_text_attrs(r->snapshot->state, node);
    return lines == 1 && !attrs.sLanguage ? doc_render_plain_ascii_line(node->text,
        start, end, &b->line_lazy) : XUI_OK;
}
static int doc_render_collect_code(xui_document_renderer r, doc_node* node, double indent)
{
    char buffer[4099];
    uint64_t bytes = doc_seq_size(node->text), offset = 0, start = 0, lines = 0, last_break = 0;
    size_t first = r->count;
    double line_height;
    int result=doc_render_code_line_height(r,node,&line_height);if(result!=XUI_OK)return result;
    while (offset < bytes) {
        uint64_t n = bytes - offset < 4096 ? bytes - offset : 4096;
        uint64_t read = bytes - offset < sizeof(buffer) ? bytes - offset : sizeof(buffer), consumed = n;
        int scan = 0;
        /* Three lookahead bytes cover every mandatory UTF-8 control and a
         * CRLF crossing the chunk edge. Only controls starting in n are used. */
        result = doc_seq_read(node->text, offset, buffer, read); if (result != XUI_OK) return result;
        while ((uint64_t)scan < n) {
            int line_end, next; uint64_t end;
            result = xuiInternalTextNextHardLine(buffer, (int)read, scan, &line_end, &next);
            if (result != XUI_OK) return result;
            if ((uint64_t)line_end >= n) break;
            end = offset + (uint64_t)next; last_break = end; lines++;
            if (end - start >= 8192) {
                result = doc_render_code_slice(r, node, indent, start, end, lines, line_height);
                if (result != XUI_OK) return result;
                start = end; lines = 0;
            }
            scan = next;
            if ((uint64_t)next > consumed) consumed = (uint64_t)next;
        }
        offset += consumed;
    }
    if (start < bytes || first == r->count) {
        result = doc_render_code_slice(r, node, indent, start, bytes,
            lines + 1, line_height);
        if (result != XUI_OK) return result;
    } else if (last_break == bytes) {
        /* EOF exactly on a slice cut still owns one trailing empty line. */
        r->blocks[r->count - 1].height += line_height + r->desc.fLineGap * r->desc.fZoom;
    }
    r->blocks[first].slice_count = r->count - first;
    r->blocks[r->count - 1].slice_last = 1;
    r->blocks[r->count - 1].height -= r->desc.fLineGap * r->desc.fZoom;
    r->blocks[r->count - 1].height += ((node->attrs->iFlags & XUI_DOC_SPACING_EXPLICIT) || node->attrs->fParagraphSpacing > 0 ?
        node->attrs->fParagraphSpacing : r->desc.fParagraphGap) * r->desc.fZoom;
    return xrtMapSet(&r->block_index, xuiXrtBytes(&node->id, sizeof(node->id)), &first) ? XUI_OK : XUI_ERROR_OUT_OF_MEMORY;
}
static int doc_render_collect_object_dependencies(xui_document_renderer r, doc_node* node)
{
    uint64_t i; int dependent = 0;
    if (node->kind == XUI_DOC_IMAGE) {
        const char* resource = doc_string(node->resource);
        if (resource && resource[0]) r->has_named_images = 1;
        dependent = 1;
    } else if (node->kind == XUI_DOC_HTML || node->kind == XUI_DOC_MATH ||
        node->kind == XUI_DOC_DIAGRAM || node->kind == XUI_DOC_EXTENSION) dependent = 1;
    for (i = 0; i < doc_seq_size(node->children); i++) {
        doc_node* child = doc_index_get(r->snapshot->state->index, doc_seq_get_id(node->children, i));
        if (child && doc_render_collect_object_dependencies(r, child)) dependent = 1;
    }
    return dependent;
}
static int doc_render_collect(xui_document_renderer r, uint64_t id, double indent)
{
    doc_node* n = doc_index_get(r->snapshot->state->index, id); uint64_t i;
    size_t first = r->count; int result;
    if (!n) return XUI_ERROR_NOT_FOUND;
    if (n->kind == XUI_DOC_ROOT || n->kind == XUI_DOC_QUOTE || n->kind == XUI_DOC_LIST || n->kind == XUI_DOC_LIST_ITEM || n->kind == XUI_DOC_FOOTNOTE) {
        if (n->kind == XUI_DOC_QUOTE || n->kind == XUI_DOC_LIST_ITEM) indent += r->desc.fIndent * r->desc.fZoom;
        if (n->kind == XUI_DOC_QUOTE && n->info && n->info->size) {
            doc_render_block* title;
            result = doc_render_reserve((void**)&r->blocks, &r->capacity,
                r->count + 1, sizeof(*r->blocks));
            if (result != XUI_OK) return result;
            title = &r->blocks[r->count]; memset(title, 0, sizeof(*title));
            title->node = id; title->indent = indent; title->admonition_title = 1;
            title->height = 24 * r->desc.fZoom;
            if (!xrtMapSet(&r->block_index,
                xuiXrtBytes(&id, sizeof(id)), &r->count)) return XUI_ERROR_OUT_OF_MEMORY;
            r->count++;
        }
        for (i = 0; i < doc_seq_size(n->children); i++) {
            result = doc_render_collect(r, doc_seq_get_id(n->children, i), indent);
            if (result != XUI_OK) return result;
        }
        if (n->kind == XUI_DOC_LIST_ITEM && first < r->count) {
            doc_render_block* b = &r->blocks[first]; doc_node* parent = doc_index_get(r->snapshot->state->index, n->parent);
            b->marker = id;
            if (n->attrs->iFlags & XUI_DOC_TASK) strcpy(b->marker_text, n->attrs->iFlags & XUI_DOC_CHECKED ? "[x]" : "[ ]");
            else if (parent->attrs->iFlags & XUI_DOC_ORDERED) snprintf(b->marker_text, sizeof(b->marker_text), "%llu.",
                (unsigned long long)(parent->attrs->iListStart + doc_child_index(parent, id)));
            else strcpy(b->marker_text, "\xe2\x80\xa2");
        }
        return XUI_OK;
    }
    if (n->kind == XUI_DOC_CODE_BLOCK && doc_seq_size(n->text) > 8192)
        return doc_render_collect_code(r, n, indent);
    result = doc_render_reserve((void**)&r->blocks, &r->capacity, r->count + 1, sizeof(*r->blocks));
    if (result != XUI_OK) return result;
    memset(&r->blocks[r->count], 0, sizeof(*r->blocks));
    r->blocks[r->count].node = id; r->blocks[r->count].indent = indent;
    r->blocks[r->count].object_dependent = doc_render_collect_object_dependencies(r, n);
    r->blocks[r->count].height = (24 + r->desc.fParagraphGap) * r->desc.fZoom;
    if (!xrtMapSet(&r->block_index, xuiXrtBytes(&id, sizeof(id)), &r->count)) return XUI_ERROR_OUT_OF_MEMORY;
    r->count++; return XUI_OK;
}
/* Build a new treap in source order. Until the next row fixes its right
 * child, each open node links back to its parent through right. Close the
 * remaining path with a NULL row, including on partial construction failure. */
static doc_source_row* doc_rows_append(doc_source_row* tail, doc_source_row* row)
{
    doc_source_row* subtree = NULL;
    while (tail && (!row || tail->priority > row->priority)) {
        doc_source_row* parent = tail->right;
        tail->right = subtree;
        doc_rows_update(tail);
        subtree = tail;
        tail = parent;
    }
    if (!row) return subtree;
    row->left = subtree;
    row->right = tail;
    return row;
}
static int doc_render_source_line(xui_document_renderer r, uint64_t start,
    uint64_t end, double line_height, int height_uncertain)
{
    doc_source_row* row = NULL;
    doc_render_block* b;
    if (r->count >= 1000000) return XUI_DOC_ERROR_LIMIT;
    if (r->mode == XUI_DOC_SOURCE_TEXT) {
        row = calloc(1, sizeof(*row));
        if (!row) return XUI_ERROR_OUT_OF_MEMORY;
        row->priority = doc_rows_priority(++r->source_row_serial);
        b = &row->block;
    } else {
        int result = doc_render_reserve((void**)&r->blocks, &r->capacity, r->count + 1, sizeof(*r->blocks));
        if (result != XUI_OK) return result;
        b = &r->blocks[r->count];
        memset(b, 0, sizeof(*b));
    }
    b->node = DOC_ROOT; b->source_line = 1;
    b->source_start = b->text_start = start;
    b->source_end = b->text_end = end;
    b->height = line_height;
    b->height_uncertain = height_uncertain;
    b->line_lazy = !height_uncertain && end - start > 8192;
    if (row) {
        r->source_rows = doc_rows_append(r->source_rows, row);
        r->stats.iSourceRowsCreated++;
    } else if (height_uncertain && !r->source_height_hint_valid) {
        r->source_height_hint = r->count;
        r->source_height_hint_valid = 1;
    }
    r->count++;
    return XUI_OK;
}
static int doc_render_collect_source_range(xui_document_renderer r, uint64_t first, uint64_t size)
{
    char buffer[4096]; uint64_t offset = first, line = first; int result;
    double line_height;result=doc_render_code_line_height(r,NULL,&line_height);if(result!=XUI_OK)return result;
    /* Variable metrics rule out prefix shaping even on printable ASCII. */
    int variable = r->desc.bSourceLineHeightMayVary ||
        doc_index_get(r->snapshot->state->index, DOC_ROOT)->attrs->sLanguage;
    char previous = 0; int height_uncertain = variable;
    while (offset < size) {
        uint64_t i, bytes = size - offset < sizeof(buffer) ? size - offset : sizeof(buffer);
        result = doc_seq_read(doc_render_source(r), offset, buffer, bytes);
        if (result != XUI_OK) goto done;
        r->stats.iSourceBytesScanned += bytes;
        for (i = 0; i < bytes; i++) {
            /* Fallback glyphs or control shaping can change the row height;
             * settle these rows before using their estimated prefix height. */
            if (buffer[i] == '\r' || buffer[i] == '\n') {
                if (buffer[i] != '\n' || previous != '\r') {
                    result = doc_render_source_line(r, line, offset + i,
                        line_height, height_uncertain);
                    if (result != XUI_OK) goto done;
                }
                line = offset + i + 1;
                height_uncertain = variable;
            } else if ((unsigned char)buffer[i] < 0x20 ||
                (unsigned char)buffer[i] > 0x7e) height_uncertain = 1;
            previous = buffer[i];
        }
        offset += bytes;
    }
    /* Include a terminal empty line only at EOF. At an interior partition it
     * would duplicate the first line of the following rendered container. */
    if (line < size || first == size || size == doc_seq_size(doc_render_source(r)))
        result = doc_render_source_line(r, line, size, line_height, height_uncertain);
done:
    if (r->source_rows) r->source_rows = doc_rows_append(r->source_rows, NULL);
    return result;
}
static double* doc_render_build_heights(const doc_render_block* blocks, size_t count)
{
    size_t groups = doc_render_group_count(count), i;
    double* heights = calloc(1, (count + 1 + groups) * sizeof(*heights) + groups);
    if (heights) for (i = 1; i <= count; i++) {
        size_t parent = i + (i & (~i + 1));
        /* LIVE splices move retained rows, including evicted rows with a width. */
        if (blocks[i - 1].ever_measured || blocks[i - 1].width || blocks[i - 1].cache_bytes)
            doc_render_layout_groups(heights, count)[(i - 1) / DOC_LAYOUT_GROUP] = DOC_GROUP_DIRTY;
        heights[i] += blocks[i - 1].height;
        if (parent <= count) heights[parent] += heights[i];
    }
    return heights;
}
static size_t doc_render_flat_source_at(const doc_render_block* blocks, size_t count, uint64_t offset)
{
    size_t low = 0, high = count;
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        if (blocks[mid].source_start <= offset) low = mid + 1;
        else high = mid;
    }
    return low ? low - 1 : 0;
}
static size_t doc_render_live_row_at(xui_document_renderer r, uint64_t offset)
{
    return doc_render_flat_source_at(r->blocks + r->live_first, r->live_rows, offset);
}
size_t doc_render_source_at(xui_document_renderer r, uint64_t offset)
{
    if (r->mode == XUI_DOC_SOURCE_TEXT) return doc_rows_source_at(r->source_rows, offset);
    if (r->input && r->live_rows) {
        /* Only the active rows have candidate offsets. The suffix retains
         * snapshot coordinates even when the edit crosses its old start. */
        size_t tail = r->live_first + r->live_rows;
        if (offset < r->live_start) return doc_render_flat_source_at(r->blocks, r->live_first, offset);
        if (offset < r->live_end) return r->live_first + doc_render_live_row_at(r, offset);
        if (tail == r->count) return tail - 1;
        return tail + doc_render_flat_source_at(r->blocks + tail, r->count - tail,
            r->live_base_end + (offset - r->live_end));
    }
    return doc_render_flat_source_at(r->blocks, r->count, offset);
}
/* Include the bytes immediately before and after the edit: either can
 * form a CRLF at a splice. Only a line-start edit needs the previous row.
 * The row containing end already includes the unchanged terminator. */
static int doc_render_source_splice(xui_document_renderer r, xui_document_prepare p)
{
    struct xui_document_renderer_t part = {0};
    doc_source_row *prefix, *tail, *removed_rows, *suffix;
    doc_render_block *first_block, *last_block;
    uint64_t start, end, bytes, removed, old_size = doc_seq_size(doc_render_source(r)), old_end, new_end;
    size_t first, last, count; int result;
    int64_t shift;
    if (!r->count || !r->source_rows || !doc_prepare_source_delta(p, r->input, &start, &end, &bytes)) return XUI_ERROR_NOT_FOUND;
    if (start > end || end > old_size || old_size - (end - start) > UINT64_MAX - bytes ||
        old_size - (end - start) + bytes != doc_seq_size(doc_prepare_source_store(p))) return XUI_ERROR_NOT_FOUND;
    if (start == end && !bytes) {
        r->stats.iSourceIncrementalUpdates++; r->stats.iSourceReusedBlocks += r->count; return XUI_OK;
    }
    first = doc_render_source_at(r, start ? start - 1 : 0);
    last = doc_render_source_at(r, end) + 1;
    first_block = doc_render_block_at_index(r, first);
    last_block = doc_render_block_at_index(r, last);
    /* An empty EOF line belongs to this rebuild, never also to the suffix. */
    if (last_block && last_block->source_start == old_size) { last = r->count; last_block = NULL; }
    old_end = last_block ? last_block->source_start : old_size;
    removed = end - start; new_end = old_end - removed + bytes;
    if (removed > INT64_MAX || bytes > INT64_MAX || old_size > INT64_MAX ||
        doc_seq_size(doc_prepare_source_store(p)) > INT64_MAX) return XUI_ERROR_NOT_FOUND;
    shift = (int64_t)bytes - (int64_t)removed;
    part.lifecycle=doc_renderer_root(r); part.context = r->context; part.group = r->group;
    part.snapshot = r->snapshot; part.input = p; part.desc = r->desc;
    part.mode = XUI_DOC_SOURCE_TEXT; part.source_row_serial = r->source_row_serial;
    result = doc_render_collect_source_range(&part, first_block->source_start, new_end);
    if (result != XUI_OK) { doc_rows_free(r,part.source_rows); return result; }
    count = first + part.count + r->count - last;
    if (count > 1000000) { doc_rows_free(r,part.source_rows); return XUI_DOC_ERROR_LIMIT; }
    bool removed_complete=false;result=doc_rows_range_prepare(r,r->source_rows,first,last,&removed_complete);
    if(!removed_complete){xerror* first_error=xrtTakeError();(void)doc_rows_free(r,part.source_rows);xrtErrorFree(xrtTakeError());xrtSetErrorTake(first_error);return result==XUI_STATUS_DEFERRED ? XUI_ERROR_BUSY:result;}
    /* All allocations have succeeded. Splits, suffix rebasing and joins are
     * allocation-free, so a failure cannot expose a half-updated directory. */
    doc_rows_split(r->source_rows, first, &prefix, &tail);
    doc_rows_split(tail, last - first, &removed_rows, &suffix);
    r->cache_bytes -= doc_rows_cache_bytes(removed_rows);
    doc_rows_free(r,removed_rows);
    doc_rows_apply(suffix, shift);
    r->source_rows = doc_rows_join(doc_rows_join(prefix, part.source_rows), suffix);
    r->source_row_serial = part.source_row_serial;
    r->stats.iSourceBytesScanned += part.stats.iSourceBytesScanned;
    r->stats.iSourceRowsCreated += part.stats.iSourceRowsCreated;
    r->stats.iSourceIncrementalUpdates++; r->stats.iSourceReusedBlocks += first + r->count - last;
    r->count = count;
    r->size_dirty = 1;
    return XUI_OK;
}
/* Complete syntax extents come from the parser, including empty blocks and
 * closing fences. Assign inter-block trivia to the preceding partition. */
typedef struct doc_live_partition { uint64_t start, end, node; } doc_live_partition;
static int doc_live_order(const void* a, const void* b)
{
    const doc_live_partition *x = a, *y = b;
    return x->start < y->start ? -1 : x->start != y->start;
}
static int doc_render_collect_live(xui_document_renderer r)
{
    doc_state* s = r->snapshot->state; doc_node* root = doc_index_get(s->index, DOC_ROOT);
    uint64_t count = doc_seq_size(root->children), size = doc_seq_size(s->source);
    uint64_t input_size = doc_seq_size(doc_render_source(r)), i, active = 0, previous_end = 0;
    doc_live_partition* starts = NULL; int result = XUI_OK, fallback = 0;
    if (count > SIZE_MAX / sizeof(*starts) - 1 || size >= SIZE_MAX || input_size >= SIZE_MAX) return XUI_DOC_ERROR_LIMIT;
    starts = calloc((size_t)count + 1, sizeof(*starts));
    if (!starts) { result = XUI_ERROR_OUT_OF_MEMORY; goto done; }
    for (i = 0; i < count; i++) {
        doc_node* n = doc_index_get(s->index, doc_seq_get_id(root->children, i)); uint64_t start;
        doc_node_source_range range; doc_node_source_range_get(s, n, &range);
        if (range.syntax_start == DOC_NONE || range.syntax_end == DOC_NONE || range.syntax_start > range.syntax_end || range.syntax_end > size) { fallback = 1; break; }
        start = range.syntax_start;
        starts[i] = (doc_live_partition){start, range.syntax_end, n->id};
    }
    if (!fallback && count) {
        qsort(starts, (size_t)count, sizeof(*starts), doc_live_order);
        for (i = 0; i < count; i++) {
            if (i && (starts[i].start <= starts[i - 1].start || starts[i].start < previous_end)) { fallback = 1; break; }
            previous_end = starts[i].end;
        }
        starts[0].start = 0;
    }
    starts[count].start = size;
    r->active_source = r->active_source < input_size ? r->active_source : input_size;
    if (!fallback && count && r->input && !r->live_pending_full) {
        for (i = 0; i < count && starts[i].node != r->live_active_node; i++) {}
        if (i == count || starts[i + 1].start != r->live_base_end ||
            starts[i].start > r->live_end || r->live_end > input_size) fallback = 1;
        else active = i;
    }
    r->live_fallback = fallback || r->live_pending_full;
    if (r->live_fallback || !count) {
        r->live_pending_full = !!r->input;
        r->live_start = 0; r->live_end = input_size;
        result = doc_render_collect_source_range(r, 0, input_size); goto done;
    }
    if (!r->input) {
        for (i = 1; i < count; i++) if (starts[i].start <= r->active_source) active = i;
        r->live_end = starts[active + 1].start;
        r->live_base_end = r->live_end;
        r->live_active_node = starts[active].node;
    }
    r->live_start = starts[active].start;
    for (i = 0; i < count && result == XUI_OK; i++) {
        if (i == active) {
            r->live_first = r->count;
            result = doc_render_collect_source_range(r, starts[i].start, r->live_end);
            r->live_rows = r->count - r->live_first;
        }
        else {
            size_t first = r->count, j;
            result = doc_render_collect(r, starts[i].node, 0);
            /* Keep the same source partition on every inactive block. Its
             * trailing trivia belongs to this block, independently of the
             * nearest-text approximation used by source caret mapping. */
            for (j = first; j < r->count; j++) {
                r->blocks[j].source_start = starts[i].start;
                r->blocks[j].source_end = starts[i + 1].start;
            }
        }
    }
done:
    free(starts); return result;
}
int doc_render_live_partition(xui_document_renderer r, uint64_t offset,
    uint64_t* node, uint64_t* first, uint64_t* last)
{
    size_t index; doc_render_block* block; doc_node* n;
    uint64_t base = offset, start, stop; int result;
    if (!r || !r->snapshot || !node || !first || !last ||
        r->mode != XUI_DOC_LIVE_MARKDOWN || r->live_fallback) return XUI_ERROR_UNSUPPORTED;
    if (r->input) {
        result = doc_render_live_input_to_base(r, offset, &base);
        if (result != XUI_OK) return result;
    }
    index = doc_render_source_at(r, offset);
    block = doc_render_block_at_index(r, index);
    if (!block || block->source_line || base < block->source_start ||
        base > block->source_end) return XUI_ERROR_NOT_FOUND;
    start = block->source_start; stop = block->source_end;
    if (r->input) {
        result = doc_render_live_base_to_input(r, start, &start);
        if (result == XUI_OK) result = doc_render_live_base_to_input(r, stop, &stop);
        if (result != XUI_OK) return result;
    }
    n = doc_index_get(r->snapshot->state->index, block->node);
    while (n && n->parent != DOC_ROOT && n->parent)
        n = doc_index_get(r->snapshot->state->index, n->parent);
    if (!n || n->parent != DOC_ROOT) return XUI_DOC_ERROR_SCHEMA;
    *node = n->id; *first = start; *last = stop;
    return XUI_OK;
}
static void doc_render_live_shift_row(doc_render_block* b, int64_t shift)
{
    size_t i;
    b->source_start = doc_rows_shift_offset(b->source_start, shift);
    b->source_end = doc_rows_shift_offset(b->source_end, shift);
    b->text_start = doc_rows_shift_offset(b->text_start, shift);
    b->text_end = doc_rows_shift_offset(b->text_end, shift);
    if (b->line_partial)
        b->line_cutoff = doc_rows_shift_offset(b->line_cutoff, shift);
    for (i = 0; i < b->fragment_count; i++) {
        b->fragments[i].start = doc_rows_shift_offset(b->fragments[i].start, shift);
        b->fragments[i].end = doc_rows_shift_offset(b->fragments[i].end, shift);
    }
    for (i = 0; i < b->run_count; i++)
        b->runs[i].base_offset = doc_rows_shift_offset(b->runs[i].base_offset, shift);
}
static void doc_render_live_splice_height_hint(xui_document_renderer r,
    const struct xui_document_renderer_t* part, size_t first)
{
    if (r->source_height_hint_valid && r->source_height_hint >= first)
        r->source_height_hint = first;
    if (part->source_height_hint_valid) {
        size_t at = first + part->source_height_hint;
        if (!r->source_height_hint_valid || at < r->source_height_hint) {
            r->source_height_hint = at;
            r->source_height_hint_valid = 1;
        }
    }
}
/* A direct successor inside the active syntax partition only changes nearby
 * source rows. Reuse all semantic blocks and untouched source layouts. Prepare
 * replacement rows first; a row-count change also builds new indices before
 * committing. */
static int doc_render_live_splice(xui_document_renderer r, xui_document_prepare p,
    uint64_t start, uint64_t end, uint64_t bytes, uint64_t candidate_end)
{
    struct xui_document_renderer_t part = {0};
    doc_render_block *new_blocks = NULL, *old_blocks = r->blocks;
    double* new_heights = NULL;
    xmap new_index = {0}; xmapiter iter; xbytesview key;
    size_t first, last, first_abs, last_abs, new_count, i;
    size_t old_count = r->count, old_live_rows = r->live_rows;
    uint64_t old_end, new_end, old_size = doc_seq_size(doc_render_source(r));
    int64_t shift; int result = XUI_ERROR_NOT_FOUND;
    if (!r->live_rows || !r->blocks || r->live_fallback || r->live_pending_full ||
        start < r->live_start || end > r->live_end || start > end ||
        end - start > INT64_MAX || bytes > INT64_MAX || old_size > INT64_MAX ||
        doc_seq_size(doc_prepare_source_store(p)) > INT64_MAX) return result;
    shift = (int64_t)bytes - (int64_t)(end - start);
    /* Use the same CRLF context as doc_render_source_splice. */
    first = doc_render_live_row_at(r, start > r->live_start ? start - 1 : start);
    last = doc_render_live_row_at(r, end) + 1;
    if (last < old_live_rows && r->blocks[r->live_first + last].source_start == old_size)
        last = old_live_rows;
    first_abs = r->live_first + first; last_abs = r->live_first + last;
    old_end = last < old_live_rows ? r->blocks[last_abs].source_start : r->live_end;
    new_end = old_end - (end - start) + bytes;
    part.lifecycle=doc_renderer_root(r); part.context = r->context; part.group = r->group;
    part.snapshot = r->snapshot; part.input = p; part.desc = r->desc;
    part.mode = r->mode; part.width = r->width;
    result = doc_render_collect_source_range(&part, r->blocks[first_abs].source_start, new_end);
    if (result != XUI_OK) goto fail;
    new_count = first_abs + part.count + old_count - last_abs;
    if (!part.count || new_count > 1000000) { result = XUI_DOC_ERROR_LIMIT; goto fail; }
    for(i=first_abs;i<last_abs;++i){
        bool complete=false;int cleanup=doc_render_prepare_cached_block(r,&old_blocks[i],&complete);
        if(!complete){result=cleanup==XUI_STATUS_DEFERRED ? XUI_ERROR_BUSY:cleanup;goto fail;}
    }
    if (part.count == last - first) {
        /* Most typing changes no line count. The NodeId map and Fenwick
         * directory keep their indices, so exchange only the prepared rows.
         * Everything below is allocation-free and cannot expose a partial
         * candidate on failure. */
        for (i = 0; i < part.count; i++) {
            size_t index = first_abs + i;
            double previous_height = old_blocks[index].height;
            (void)doc_render_reset_block(r, &old_blocks[index], false);
            old_blocks[index] = part.blocks[i];
            doc_render_set_height(r, index, old_blocks[index].height - previous_height);
        }
        if (shift) for (i = last_abs; i < r->live_first + old_live_rows; i++)
            doc_render_live_shift_row(&old_blocks[i], shift);
        free(part.blocks);
        r->live_end = candidate_end;
        r->size_dirty = 1;
        r->stats.iSourceBytesScanned += part.stats.iSourceBytesScanned;
        r->stats.iSourceRowsCreated += part.stats.iSourceRowsCreated;
        r->stats.iSourceIncrementalUpdates++;
        r->stats.iSourceReusedBlocks += old_count - (last_abs - first_abs);
        doc_render_live_splice_height_hint(r, &part, first_abs);
        xuiDocumentPrepareRetain(p); xuiDocumentPrepareRelease(r->input); r->input = p;
        return XUI_OK;
    }
    new_blocks = calloc(new_count, sizeof(*new_blocks));
    if (!new_blocks) { result = XUI_ERROR_OUT_OF_MEMORY; goto fail; }
    memcpy(new_blocks, old_blocks, first_abs * sizeof(*new_blocks));
    memcpy(new_blocks + first_abs, part.blocks, part.count * sizeof(*new_blocks));
    memcpy(new_blocks + first_abs + part.count, old_blocks + last_abs,
        (old_count - last_abs) * sizeof(*new_blocks));
    new_heights = doc_render_build_heights(new_blocks, new_count);
    if (!new_heights || !xrtMapInit(&new_index, sizeof(size_t))) {
        result = XUI_ERROR_OUT_OF_MEMORY; goto fail;
    }
    if (!xrtMapIterBegin(&r->block_index, &iter)) { result = XUI_DOC_ERROR_STALE; goto fail; }
    for (;;) {
        const size_t* old_slot = xrtMapIterNext(&iter, &key);
        size_t index;
        if (!old_slot) break;
        if (*old_slot < first_abs) index = *old_slot;
        else if (*old_slot >= last_abs) index = first_abs + part.count + (*old_slot - last_abs);
        else { result = XUI_DOC_ERROR_STALE; break; }
        if (!xrtMapSet(&new_index, key, &index)) { result = XUI_ERROR_OUT_OF_MEMORY; break; }
    }
    xrtMapIterEnd(&iter);
    if (result != XUI_OK) goto fail;
    /* No fallible operation remains. The shallow copies now take ownership of
     * the reused layout buffers; rebase retained row geometry in place. */
    for (i = first_abs; i < last_abs; i++)
        (void)doc_render_reset_block(r, &old_blocks[i], false);
    if (shift) for (i = first_abs + part.count;
        i < first_abs + part.count + old_live_rows - last; i++)
        doc_render_live_shift_row(&new_blocks[i], shift);
    free(old_blocks); free(r->heights); xrtMapUnit(&r->block_index);
    free(part.blocks);
    r->blocks = new_blocks; r->heights = new_heights; r->block_index = new_index;
    r->count = r->capacity = new_count;
    /* The visual suffix moved by the change in active row count. */
    if (r->live_height_prefix > r->live_first)
        r->live_height_prefix = r->live_height_prefix >= last_abs ?
            first_abs + part.count + (r->live_height_prefix - last_abs) : r->live_first;
    r->live_rows = first + part.count + old_live_rows - last;
    r->live_end = candidate_end;
    if (r->partial_hint_valid && r->partial_hint >= last_abs)
        r->partial_hint = first_abs + part.count + (r->partial_hint - last_abs);
    r->size_dirty = 1;
    r->stats.iSourceBytesScanned += part.stats.iSourceBytesScanned;
    r->stats.iSourceRowsCreated += part.stats.iSourceRowsCreated;
    r->stats.iSourceIncrementalUpdates++;
    r->stats.iSourceReusedBlocks += old_count - (last_abs - first_abs);
    doc_render_live_splice_height_hint(r, &part, first_abs);
    xuiDocumentPrepareRetain(p); xuiDocumentPrepareRelease(r->input); r->input = p;
    return XUI_OK;
fail:
    free(new_blocks); free(new_heights); xrtMapUnit(&new_index);
    for (i = 0; i < part.count; i++) doc_render_block_free(r,&part.blocks[i]);
    free(part.blocks);
    return result;
}
static int doc_render_empty_tail(xui_document_renderer r)
{
    doc_state* s = r->snapshot->state; uint64_t at = doc_seq_size(s->source); unsigned breaks = 0; char previous = 0;
    if (s->profile != XUI_DOCUMENT_MARKDOWN) return XUI_OK;
    while (at && breaks < 2) {
        char c; doc_seq_read(s->source, --at, &c, 1);
        if (c == '\r' || c == '\n') { if (c != '\r' || previous != '\n') breaks++; }
        else if (c != ' ' && c != '\t') break;
        previous = c;
    }
    if (breaks >= 2) {
        uint64_t id = DOC_ROOT; int result = doc_render_reserve((void**)&r->blocks, &r->capacity, r->count + 1, sizeof(*r->blocks));
        if (result != XUI_OK) return result;
        memset(&r->blocks[r->count], 0, sizeof(*r->blocks)); r->blocks[r->count].node = DOC_ROOT;
        r->blocks[r->count].virtual_gap = 1; r->blocks[r->count].height = 20 * r->desc.fZoom;
        if (!xrtMapSet(&r->block_index, xuiXrtBytes(&id, sizeof(id)), &r->count)) return XUI_ERROR_OUT_OF_MEMORY;
        r->count++;
    }
    return XUI_OK;
}
double doc_render_height_before(xui_document_renderer r, size_t index)
{
    double height = 0;
    if (r->mode == XUI_DOC_SOURCE_TEXT) return doc_rows_height_before(r->source_rows, index);
    for (; index; index -= index & (~index + 1)) height += r->heights[index];
    return height;
}
void doc_render_set_height(xui_document_renderer r, size_t index, double delta)
{
    size_t i;
    if (r->mode == XUI_DOC_SOURCE_TEXT) { doc_rows_refresh(r->source_rows, index); return; }
    for (i = index + 1; i <= r->count; i += i & (~i + 1)) r->heights[i] += delta;
}
size_t doc_render_block_at(xui_document_renderer r, double y)
{
    size_t index = 0, bit = 1; double top = 0;
    if (r->mode == XUI_DOC_SOURCE_TEXT) return doc_rows_at_y(r->source_rows, y);
    while (bit <= r->count / 2) bit <<= 1;
    for (; bit; bit >>= 1) {
        size_t next = index + bit;
        if (next <= r->count && top + r->heights[next] <= y) { top += r->heights[next]; index = next; }
    }
    return index < r->count ? index : r->count ? r->count - 1 : 0;
}
static int doc_render_materialize_block(xui_document_renderer r, size_t index,
    doc_render_block* b, double required_bottom, bool height_only)
{
    double previous; size_t previous_bytes; int result;
    if (!b) return XUI_ERROR_NOT_FOUND;
    if (b->measured && !b->partial && !b->line_partial) return XUI_OK;
    /* Mark before shaping: even an unsuccessful layout can retain busy paint. */
    if (r->blocks) doc_render_layout_groups(r->heights, r->count)[index / DOC_LAYOUT_GROUP] = DOC_GROUP_DIRTY;
    previous = b->height;
    previous_bytes = b->cache_bytes;
    if (b->measured && b->partial) {
        result = doc_layout_block_extend(r, b, r->width, required_bottom);
        if (result == XUI_ERROR_NOT_FOUND) result = doc_layout_block(r, b, r->width, 0);
    } else result = doc_layout_block(r, b, r->width, required_bottom);
    if (result == XUI_OK && r->live_rows) {
        if (b->partial && index < r->live_height_prefix) r->live_height_prefix = index;
        if (!b->partial && index == r->live_height_prefix) r->live_height_prefix++;
    }
    if (result == XUI_OK && b->partial && (!r->partial_hint_valid || index < r->partial_hint)) {
        r->partial_hint = index;
        r->partial_hint_valid = 1;
    }
    r->cache_bytes = r->cache_bytes - previous_bytes + b->cache_bytes;
    r->size_dirty = 1;
    if (result != XUI_OK) b->height = previous;
    /* A distant query only needs predecessor heights. Release their glyphs
     * before updating the source tree so its byte totals agree. */
    else if (height_only && r->cache_bytes > r->desc.iLayoutCacheBudgetBytes) {
        double y = r->viewport_height ? doc_render_height_before(r, index) : r->viewport_top;
        doc_render_evict_outside(r, b, y);
    }
    doc_render_set_height(r, index, b->height - previous);
    return result;
}
static int doc_render_materialize_visible(xui_document_renderer r, size_t index,
    doc_render_block* b, double required_bottom)
{
    if (b->measured && (!b->partial || required_bottom < b->partial_bottom)) return XUI_OK;
    return doc_render_materialize_block(r, index, b, required_bottom, false);
}
static int doc_render_cover_line(xui_document_renderer r, size_t index,
    doc_render_block* b, double required_x, uint64_t required_offset)
{
    double previous = b->height;
    size_t previous_bytes = b->cache_bytes;
    int result;
    if (!b->line_partial || (required_x <= b->line_exact_width &&
        required_offset <= b->line_cutoff)) return XUI_OK;
    result = doc_layout_line_extend(r, b, r->width, required_x,
        required_offset);
    r->cache_bytes = r->cache_bytes - previous_bytes + b->cache_bytes;
    if (result != XUI_OK) return result;
    doc_render_dirty_size(r, b);
    doc_render_set_height(r, index, b->height - previous);
    return XUI_OK;
}
static int doc_render_resolve_partial_before_y(xui_document_renderer r,
    double y);
int doc_render_cover_x(xui_document_renderer r, double x,
    double top, double height)
{
    size_t index;
    int result;
    if (!r || !isfinite(x) || !isfinite(top) || !isfinite(height) ||
        x < 0 || top < 0 || height < 0) return XUI_ERROR_INVALID_ARGUMENT;
    if (!height || !r->count) return XUI_OK;
    result = doc_render_resolve_partial_before_y(r, top);
    if (result != XUI_OK) return result;
    index = doc_render_block_at(r, top);
    for (; index < r->count; index++) {
        doc_render_block* b = doc_render_block_at_index(r, index);
        double block_top = doc_render_height_before(r, index);
        if (block_top > top + height) break;
        result = doc_render_materialize_visible(r, index, b,
            top + height - block_top + 1);
        if (result != XUI_OK) return result;
        result = doc_render_cover_line(r, index, b, x, 0);
        if (result != XUI_OK) return result;
    }
    return XUI_OK;
}
int doc_render_materialize(xui_document_renderer r, size_t index)
{
    doc_render_block* b = doc_render_block_at_index(r, index);
    return doc_render_materialize_block(r, index, b, 0, false);
}
/* Partial visual blocks and source rows with variable glyph metrics can move
 * every later block. Settle only uncertain predecessors before using their
 * accumulated height; the row-tree count and flat hint skip confirmed rows. */
static int doc_render_resolve_partial_before_index(xui_document_renderer r,
    size_t index, int include_source_row, int* changed)
{
    size_t i, source_limit = index;
    int did_change = 0, result;
    if (changed) *changed = 0;
    if (include_source_row && source_limit < r->count) source_limit++;
    if (r->mode == XUI_DOC_SOURCE_TEXT) {
        if (source_limit > r->count) source_limit = r->count;
        for (;;) {
            i = doc_rows_first_unsettled_before(r->source_rows,
                source_limit, 0);
            if (i == SIZE_MAX) break;
            result = doc_render_materialize_block(r, i, doc_render_block_at_index(r, i), 1, i < index);
            if (result != XUI_OK) return result;
            did_change = 1;
        }
        if (changed) *changed = did_change;
        return XUI_OK;
    }
    if (r->mode == XUI_DOC_LIVE_MARKDOWN && r->source_height_hint_valid &&
        source_limit > r->source_height_hint) {
        size_t end = source_limit < r->count ? source_limit : r->count;
        for (i = r->source_height_hint; i < end; i++) {
            doc_render_block* b = &r->blocks[i];
            if (!b->source_line || !b->height_uncertain || b->ever_measured)
                continue;
            result = doc_render_materialize_block(r, i, b, 1, i < index);
            if (result != XUI_OK) return result;
            did_change = 1;
        }
        r->source_height_hint = end;
        if (end == r->count) r->source_height_hint_valid = 0;
    }
    if (!r->partial_hint_valid || index <= r->partial_hint) {
        if (changed) *changed = did_change;
        return XUI_OK;
    }
    if (index > r->count) index = r->count;
    for (i = r->partial_hint; i < index; i++) {
        if (!r->blocks[i].partial) continue;
        result = doc_render_materialize_block(r, i, &r->blocks[i], 0, false);
        if (result != XUI_OK) return result;
        did_change = 1;
    }
    i = r->partial_hint;
    while (i < r->count && !r->blocks[i].partial) i++;
    r->partial_hint_valid = i < r->count;
    if (r->partial_hint_valid) r->partial_hint = i;
    if (changed) *changed = did_change;
    return XUI_OK;
}
static int doc_render_resolve_partial_before_y(xui_document_renderer r, double y)
{
    int changed, result;
    if (r->mode == XUI_DOC_SOURCE_TEXT && r->count) {
        do {
            size_t index = doc_render_block_at(r, y);
            result = doc_render_resolve_partial_before_index(r,
                index, 1, &changed);
            if (result != XUI_OK) return result;
        } while (changed);
        return XUI_OK;
    }
    if (!r->partial_hint_valid && !r->source_height_hint_valid) return XUI_OK;
    do {
        size_t index = doc_render_block_at(r, y);
        result = doc_render_resolve_partial_before_index(r,
            index, r->mode == XUI_DOC_LIVE_MARKDOWN, &changed);
        if (result != XUI_OK) return result;
    } while (changed && (r->partial_hint_valid ||
        r->source_height_hint_valid));
    return XUI_OK;
}
size_t doc_render_find(xui_document_renderer r, uint64_t id)
{
    doc_node* n = doc_index_get(r->snapshot->state->index, id);
    for (; n; n = doc_index_get(r->snapshot->state->index, n->parent)) {
        if (n->kind == XUI_DOC_TEXT) continue;
        size_t* index = xrtMapGet(&r->block_index, xuiXrtBytes(&n->id, sizeof(n->id)));
        if (index) return *index;
    }
    return SIZE_MAX;
}
/* SetTextStyle may split text runs while leaving every visual block in place.
 * Keep the block directory and unrelated measured blocks in that case. Each
 * INSERT must be the new half of the immediately following text SPLIT; other
 * structural edits still require a full rebuild. */
int doc_render_inline_style_splits(xui_document_change_set changes)
{
    if (!changes || !(changes->flags & XUI_DOC_CHANGE_STYLE) ||
        !(changes->flags & XUI_DOC_CHANGE_STRUCTURE) ||
        (changes->flags & (XUI_DOC_CHANGE_SOURCE | XUI_DOC_CHANGE_RESET))) return 0;
    /* Undo keeps the forward operation log, but swaps the snapshots. */
    doc_state* before = changes->undo ? changes->after : changes->before;
    doc_state* after = changes->undo ? changes->before : changes->after;
    for (uint64_t i = 0; i < changes->count; i++) {
        const xui_doc_operation_t* insert = &changes->ops[i];
        if (!(insert->iFlags & XUI_DOC_CHANGE_STRUCTURE)) continue;
        if (insert->iKind != XUI_DOC_OP_INSERT || i + 1 == changes->count) return 0;
        const xui_doc_operation_t* split = &changes->ops[++i];
        if (split->iKind != XUI_DOC_OP_SPLIT || split->iParentId ||
            split->iOtherNodeId != insert->iNodeId) return 0;
        doc_node* parent = doc_index_get(before->index, insert->iParentId);
        doc_node* old = doc_index_get(before->index, split->iNodeId);
        doc_node* left = doc_index_get(after->index, split->iNodeId);
        doc_node* right = doc_index_get(after->index, insert->iNodeId);
        if (!parent || (parent->kind != XUI_DOC_PARAGRAPH && parent->kind != XUI_DOC_HEADING) ||
            !old || !left || !right || old->kind != XUI_DOC_TEXT ||
            left->kind != XUI_DOC_TEXT || right->kind != XUI_DOC_TEXT ||
            old->parent != parent->id || left->parent != parent->id || right->parent != parent->id)
            return 0;
    }
    return 1;
}
static int doc_render_same_metrics(const doc_state* before, const doc_node* node)
{
    doc_node* old = node ? doc_index_get(before->index, node->id) : NULL;
    return old && old->kind == node->kind && doc_attributes_match(old->attrs, node->attrs, true);
}
int doc_render_metric_style_change(xui_document_change_set changes)
{
    if (!changes) return 0;
    for (uint64_t i = 0; i < changes->count; i++) {
        const xui_doc_operation_t* op = &changes->ops[i];
        if ((op->iFlags & XUI_DOC_CHANGE_STYLE) && !doc_render_same_metrics(changes->before,
            doc_index_get(changes->after->index, op->iNodeId))) return 1;
    }
    return 0;
}
/* A node's runs are contiguous, but edits can reorder node IDs. Accept a
 * binary search only on an exact hit and keep short prefix scans cheap. */
size_t doc_render_run_start(const doc_render_block* b, uint64_t node)
{
    enum { prefix = 16 };
    size_t low = prefix, high = b->run_count;
    if (high > 2 * prefix && b->runs[prefix - 1].node < node) {
        while (low < high) {
            size_t mid = low + (high - low) / 2;
            if (b->runs[mid].node < node) low = mid + 1;
            else high = mid;
        }
        if (low < b->run_count && b->runs[low].node == node) return low;
    }
    low = 0;
    while (low < b->run_count && b->runs[low].node != node) low++;
    return low;
}
static size_t doc_render_find_text(xui_document_renderer r, uint64_t id, uint64_t offset, uint32_t affinity)
{
    size_t first = doc_render_find(r, id), low = 0, high;
    if (first == SIZE_MAX || !r->blocks[first].code_slice || r->blocks[first].node != id) return first;
    high = r->blocks[first].slice_count;
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        uint64_t end = r->blocks[first + middle].text_end;
        if (offset < end || (offset == end && affinity == XUI_DOC_BEFORE)) high = middle;
        else low = middle + 1;
    }
    return first + (low < r->blocks[first].slice_count ? low : r->blocks[first].slice_count - 1);
}
XUI_API int xuiDocumentRendererCreate(xui_context context, const xui_doc_renderer_desc_t* desc, xui_document_renderer* out)
{
    xui_document_renderer r;
    if (out) *out = NULL;
    if (!context || !out || (desc && (desc->iSize != sizeof(*desc) || desc->bSourceLineHeightMayVary > 1 || !isfinite(desc->fZoom) || desc->fZoom < 0 ||
        !isfinite(desc->fParagraphGap) || desc->fParagraphGap < 0 || !isfinite(desc->fLineGap) || desc->fLineGap < 0 ||
        !isfinite(desc->fIndent) || desc->fIndent < 0))) return XUI_ERROR_INVALID_ARGUMENT;
    r = calloc(1, sizeof(*r)); if (!r) return XUI_ERROR_OUT_OF_MEMORY;
    r->context = context; r->lifecycle=r;r->creator_thread=xrtThreadCurrentId();
    r->resource_registry_generation = xuiResourceGetRegistryGeneration(context);
    r->dpi_scale = xuiGetVirtualDpi(context);
    r->uses_default_font = !desc || !desc->tFonts.normal;
    if (desc) r->desc = *desc;
    r->desc.iSize = sizeof(r->desc); r->stats.iSize = sizeof(r->stats);
    if (r->desc.fZoom == 0) r->desc.fZoom = 1;
    if (r->desc.fIndent == 0) r->desc.fIndent = 24;
    if (r->desc.fParagraphGap == 0) r->desc.fParagraphGap = 8;
    if (!r->desc.iLayoutCacheBudgetBytes) r->desc.iLayoutCacheBudgetBytes = UINT64_C(32) * 1024 * 1024;
    if (!r->desc.tFonts.normal) r->desc.tFonts.normal = xuiGetDefaultFont(context);
    if (!r->desc.iTextColor) r->desc.iTextColor = XUI_COLOR_RGBA(32, 36, 44, 255);
    if (!r->desc.iBorderColor) r->desc.iBorderColor = XUI_COLOR_RGBA(160, 167, 178, 255);
    if (!r->desc.iCodeBackground) r->desc.iCodeBackground = XUI_COLOR_RGBA(240, 242, 246, 255);
    if (!r->desc.iHighlightColor) r->desc.iHighlightColor = XUI_COLOR_RGBA(255, 235, 135, 255);
    if (!r->desc.iLinkColor) r->desc.iLinkColor = XUI_COLOR_RGBA(25, 100, 185, 255);
    if (!r->desc.iQuoteBorderColor) r->desc.iQuoteBorderColor = r->desc.iBorderColor;
    if (!r->desc.iRuleColor) r->desc.iRuleColor = r->desc.iBorderColor;
    if (!r->desc.iTableBorderColor) r->desc.iTableBorderColor = r->desc.iBorderColor;
    if (!r->desc.iImagePlaceholderColor) r->desc.iImagePlaceholderColor = XUI_COLOR_RGBA(238, 241, 245, 255);
    if (!r->desc.iImageBorderColor) r->desc.iImageBorderColor = XUI_COLOR_RGBA(170, 180, 192, 255);
    if (!r->desc.iImageTextColor) r->desc.iImageTextColor = XUI_COLOR_RGBA(90, 100, 112, 255);
    r->width = 640; r->mode = XUI_DOC_VISUAL; r->size_dirty = 1;
    if (!xrtMapInit(&r->block_index, sizeof(size_t))) { free(r); return XUI_ERROR_OUT_OF_MEMORY; }
    int admission=xuiInternalGroupAddRef(context->pGroup);
    if(admission==XUI_OK){
        r->group=context->pGroup;
        for(unsigned i=0;i<5 && admission==XUI_OK;++i){
            xui_font font=*doc_renderer_font_slot(r,i);if(!font)continue;
            admission=xuiInternalFontAdmit(context,font);if(admission==XUI_OK)r->owned_font_mask|=(uint8_t)(1u<<i);
        }
    }
    if(admission==XUI_OK)admission=xuiContextLifetimeWatch(context,&r->context_link,doc_renderer_context_gone,r);
    if(admission!=XUI_OK){
        xerror* first=xrtTakeError();
        for(unsigned i=5;i>0;--i)if(r->owned_font_mask&(1u<<(i-1)))(void)xuiFontReleaseChecked(*doc_renderer_font_slot(r,i-1));
        if(r->group)(void)xuiInternalGroupReleaseChecked(r->group);
        xrtMapUnit(&r->block_index);free(r);xrtSetErrorTake(first);return admission;
    }
    *out = r; return XUI_OK;
}
XUI_API int xuiDocumentRendererRequestClose(xui_document_renderer renderer)
{
    if(!renderer || renderer->lifecycle!=renderer || renderer->destroying)return XUI_ERROR_INVALID_ARGUMENT;
    if(renderer->creator_thread!=xrtThreadCurrentId())return XUI_ERROR_BUSY;
    doc_renderer_begin_retire(renderer);return XUI_OK;
}
XUI_API int xuiDocumentRendererReleaseOwnerChecked(xui_document_renderer r,bool* consumed)
{
    if(!consumed)return XUI_ERROR_INVALID_ARGUMENT;
    *consumed=false;
    if(!r || r->lifecycle!=r || r->destroying)return XUI_ERROR_INVALID_ARGUMENT;
    if(r->creator_thread!=xrtThreadCurrentId())return XUI_ERROR_BUSY;
    doc_renderer_begin_retire(r);if(r->calls)return XUI_STATUS_DEFERRED;
    xui_context context=r->context;xui_call_scope_t scope={0};
    if(context){int status=xuiInternalCleanupCallScopeBegin(context,&scope);if(status!=XUI_OK)return status;}
    ++r->calls;
    xui_cleanup_receipt_t receipt={0};xuiInternalCleanupStart(&receipt,XUI_OK);
    bool complete=false;int status=doc_renderer_paint_prepare(r,&complete);
    if(status!=XUI_STATUS_DEFERRED)xuiInternalCleanupAdd(&receipt,status);
    if(complete){
        /* All semantic paint owners have already been consumed. Only now may
         * structural cleanup discard their arrays and borrowed geometry. */
        xuiInternalCleanupAdd(&receipt,doc_render_clear(r));
        for(size_t i=0;i<r->font_count;++i){
            if(!r->fonts[i].font)continue;
            bool released=false;status=xuiFontReleaseOwnerChecked(r->fonts[i].font,&released);
            if(!released && (status==XUI_ERROR_BUSY || status==XUI_STATUS_DEFERRED)){complete=false;continue;}
            xuiInternalContextCleanupOutcome(context,status,&receipt.status,&receipt.error);
            if(released)r->fonts[i].font=NULL;else complete=false;
        }
        for(unsigned i=5;i>0;--i)if(r->owned_font_mask&(1u<<(i-1))){
            bool released=false;status=xuiFontReleaseOwnerChecked(*doc_renderer_font_slot(r,i-1),&released);
            if(!released && (status==XUI_ERROR_BUSY || status==XUI_STATUS_DEFERRED)){complete=false;continue;}
            xuiInternalContextCleanupOutcome(context,status,&receipt.status,&receipt.error);
            if(released)r->owned_font_mask&=(uint8_t)~(1u<<(i-1));else complete=false;
        }
    }
    if(!complete){
        --r->calls;receipt.status=xuiInternalCallScopeEndOutcome(&scope,receipt.status,&receipt.error);
        status=xuiInternalCleanupEnd(NULL,&receipt);return status==XUI_OK ? XUI_STATUS_DEFERRED:status;
    }
    r->destroying=true;*consumed=true;
    xuiLifetimeUnwatch(&r->context_link);xuiInternalLifetimeInvalidateAll(&r->lifetime_links);
    xuiInternalContextCleanupOutcome(context,XUI_OK,&receipt.status,&receipt.error);
    xrtMapUnit(&r->block_index);xuiDocumentSnapshotRelease(r->snapshot);xuiDocumentPrepareRelease(r->input);free(r->fonts);
    for(unsigned i=3;i>0;--i){
        xui_callback_owner_t owner=r->callback_owners[i-1];r->callback_owners[i-1]=(xui_callback_owner_t){0};
        xuiInternalCleanupAdd(&receipt,xuiInternalCallbackOwnerDropOutcome(context,&owner,receipt.status,receipt.error));
    }
    xui_resource_group group=r->group;free(r);
    if(group)xuiInternalContextCleanupOutcome(context,xuiInternalGroupReleaseChecked(group),&receipt.status,&receipt.error);
    receipt.status=xuiInternalCallScopeEndOutcome(&scope,receipt.status,&receipt.error);
    return xuiInternalCleanupEnd(NULL,&receipt);
}
XUI_API int xuiDocumentRendererReleaseChecked(xui_document_renderer r)
{bool consumed=false;return xuiDocumentRendererReleaseOwnerChecked(r,&consumed);}
XUI_API void xuiDocumentRendererRelease(xui_document_renderer r)
{if(r)(void)xuiDocumentRendererReleaseChecked(r);}
static int doc_impl_SetSnapshot(xui_document_renderer r, xui_document_snapshot s, xui_document_change_set changes)
{
    int rebuild, promote, paint_only; size_t i;
    int sparse_text;
    size_t common_block = SIZE_MAX, index = SIZE_MAX;
    uint64_t last_owner = 0;
    if (!r || !s) return XUI_ERROR_INVALID_ARGUMENT;
    if (r->mode != XUI_DOC_VISUAL && s->state->profile != XUI_DOCUMENT_MARKDOWN) return XUI_ERROR_UNSUPPORTED;
    if (!r->input && r->snapshot && r->snapshot->state == s->state &&
        r->snapshot->identity == s->identity && r->snapshot->revision == s->revision) return XUI_OK;
    promote = r->input && r->mode == XUI_DOC_SOURCE_TEXT && r->snapshot->identity == s->identity &&
        doc_render_source(r) == s->state->source &&
        doc_language_equal(doc_index_get(r->snapshot->state->index, DOC_ROOT)->attrs->sLanguage,
            doc_index_get(s->state->index, DOC_ROOT)->attrs->sLanguage);
    rebuild = !promote && (r->input || !r->snapshot || !changes || changes->identity != s->identity || changes->before_revision != r->snapshot->revision ||
        changes->before != r->snapshot->state || changes->after != s->state ||
        changes->after_revision != s->revision ||
        (changes->flags & (XUI_DOC_CHANGE_SOURCE | XUI_DOC_CHANGE_RESET)) ||
        ((changes->flags & XUI_DOC_CHANGE_STRUCTURE) &&
            !(r->mode == XUI_DOC_VISUAL && doc_render_inline_style_splits(changes))));
    paint_only = !rebuild && !promote && r->mode == XUI_DOC_VISUAL &&
        changes->flags == XUI_DOC_CHANGE_STYLE && changes->count;
    /* Reordered text can require linear searches, so bound the per-node work. */
    sparse_text = paint_only && changes->count <= 8;
    if (!rebuild && !promote) for (i = 0; i < changes->count; i++) {
        const xui_doc_operation_t* op = &changes->ops[i];
        doc_node* changed = doc_index_get(s->state->index, op->iNodeId);
        /* Text belongs to its paragraph or heading. Siblings share the same
         * block lookup, even inside a table. */
        uint64_t owner = changed && changed->kind == XUI_DOC_TEXT ? changed->parent : op->iNodeId;
        if (owner != last_owner) {
            index = doc_render_find(r, owner);
            last_owner = owner;
        }
        if (!i) common_block = index;
        else if (common_block != index) common_block = SIZE_MAX;
        /* A quote's own entry is just its title. Its children also inherit
         * styles, and adding or removing the title changes the directory. */
        if (changed && changed->kind == XUI_DOC_QUOTE) { rebuild = 1; break; }
        if ((op->iFlags & XUI_DOC_CHANGE_STYLE) && changed &&
            (changed->kind == XUI_DOC_ROOT ||
             (index == SIZE_MAX && doc_seq_size(changed->children)))) { rebuild = 1; break; }
        if (index != SIZE_MAX && r->blocks[index].code_slice) { rebuild = 1; break; }
        if (paint_only) {
            if (op->iKind != XUI_DOC_OP_ATTRIBUTES || op->iFlags != XUI_DOC_CHANGE_STYLE ||
                !doc_render_same_metrics(changes->before, changed))
                paint_only = 0;
            else if (changed->kind != XUI_DOC_TEXT) {
                sparse_text = 0;
                if (changed->kind != XUI_DOC_PARAGRAPH && changed->kind != XUI_DOC_HEADING &&
                    changed->kind != XUI_DOC_CELL) paint_only = 0;
            }
        }
    }
    if (rebuild) paint_only = 0;
    /* A color update retains all shapes. For a local edit, only its block
     * can discard paint. SetSnapshot preflights untracked replacements on entry. */
    if (changes && !paint_only) {
        int status = !rebuild && common_block != SIZE_MAX ?
            doc_render_block_ready(&r->blocks[common_block], r->group != NULL) :
            doc_renderer_paint_ready(r);
        if (status != XUI_OK) return status;
    }
    if (rebuild) {
        struct xui_document_renderer_t next = {0}; int result;
        next.lifecycle=doc_renderer_root(r); next.context = r->context; next.group = r->group;
        next.snapshot = s; next.desc = r->desc; next.width = r->width; next.mode = r->mode; next.active_source = r->active_source;
        if (!xrtMapInit(&next.block_index, sizeof(size_t))) return XUI_ERROR_OUT_OF_MEMORY;
        if (r->mode == XUI_DOC_SOURCE_TEXT) result = doc_render_collect_source_range(&next, 0, doc_seq_size(s->state->source));
        else if (r->mode == XUI_DOC_LIVE_MARKDOWN) result = doc_render_collect_live(&next);
        else result = doc_render_collect(&next, DOC_ROOT, 0);
        if (result == XUI_OK && r->mode == XUI_DOC_VISUAL) result = doc_render_empty_tail(&next);
        if (result == XUI_OK && r->mode != XUI_DOC_SOURCE_TEXT) {
            next.heights = doc_render_build_heights(next.blocks, next.count);
            if (!next.heights) result = XUI_ERROR_OUT_OF_MEMORY;
        }
        if (result != XUI_OK) { doc_render_clear(&next); xrtMapUnit(&next.block_index); return result; }
        bool directory_done=false;int clear_status=doc_render_clear_checked(r,&directory_done);
        if(!directory_done){xerror* first=xrtTakeError();(void)doc_render_clear(&next);xrtMapUnit(&next.block_index);xrtErrorFree(xrtTakeError());xrtSetErrorTake(first);return clear_status==XUI_STATUS_DEFERRED ? XUI_ERROR_BUSY:clear_status;}
        xrtMapUnit(&r->block_index);
        r->blocks = next.blocks; r->heights = next.heights; r->source_rows = next.source_rows;
        r->source_row_serial = next.source_row_serial;
        r->source_height_hint = next.source_height_hint;
        r->source_height_hint_valid = next.source_height_hint_valid;
        r->count = next.count; r->capacity = next.capacity; r->block_index = next.block_index;
        r->size_dirty = 1;
        r->has_named_images = next.has_named_images;
        r->active_source = next.active_source; r->live_start = next.live_start; r->live_end = next.live_end;
        r->live_active_node = next.live_active_node; r->live_base_end = next.live_base_end;
        r->live_first = next.live_first; r->live_rows = next.live_rows;
        r->live_fallback = next.live_fallback; r->live_pending_full = next.live_pending_full;
        r->stats.iSourceBytesScanned += next.stats.iSourceBytesScanned;
        r->stats.iSourceRowsCreated += next.stats.iSourceRowsCreated;
    } else if (!promote) {
        if (!paint_only) r->live_height_prefix = 0;
        int per_text = paint_only && sparse_text;
        size_t previous = SIZE_MAX, count = (per_text || common_block == SIZE_MAX) ? changes->count : 1;
        for (i = 0; i < count; i++) {
            const xui_doc_operation_t* op = &changes->ops[i];
            index = common_block == SIZE_MAX ? doc_render_find(r, op->iNodeId) : common_block;
            if (index == SIZE_MAX || (!per_text && index == previous)) continue;
            previous = index;
            doc_render_block* block = &r->blocks[index];
            size_t j;
            if (per_text) {
                j = doc_render_run_start(block, op->iNodeId);
                if (j == block->run_count) continue;
                doc_node* node = doc_index_get(s->state->index, op->iNodeId);
                xui_doc_attributes_t attrs = doc_effective_text_attrs(s->state, node);
                while (j < block->run_count && block->runs[j].node == node->id)
                    block->runs[j++].attrs = attrs;
                continue;
            }
            if (paint_only) {
                /* Interleaved edits may return to this block. Preview snapshots
                 * can share a revision, so only skip a proven promotion. */
                if (s->revision != changes->before_revision && block->shaped_revision == s->revision) continue;
                if (doc_render_shape_current(r, block)) block->shaped_revision = s->revision;
                for (j = 0; j < block->run_count; j++) {
                    doc_render_run* run = &block->runs[j];
                    doc_node* node = doc_index_get(s->state->index, run->node);
                    if (node) run->attrs = doc_effective_text_attrs(s->state, node);
                }
                for (j = 0; j < block->box_count; j++) {
                    doc_box* box = &block->boxes[j];
                    doc_node* node = doc_index_get(s->state->index, box->node);
                    if (node && (box->kind == XUI_DOC_PARAGRAPH ||
                        box->kind == XUI_DOC_HEADING || box->kind == XUI_DOC_CELL))
                        box->color = node->attrs->iBackgroundColor;
                }
                continue;
            }
            /* Try one short edit per measured table. Large pastes often
             * change row height and would shape the paragraph twice. */
            if (block->row_boxes && block->measured && block->run_count >= 16 &&
                r->mode == XUI_DOC_VISUAL && changes->flags == XUI_DOC_CHANGE_TEXT &&
                op->iKind == XUI_DOC_OP_TEXT &&
                op->iNewLength <= 16 && op->iOldLength <= 16 && !block->visual_fragments &&
                !block->variants && block->width == r->width &&
                /* ReplaceRange emits a delete and an insert at the same caret.
                 * Reshape the final paragraph once without changing the operation log. */
                (changes->count == 1 || (changes->count == 2 && !i && !op->iNewLength &&
                    op[1].iKind == XUI_DOC_OP_TEXT && op[1].iNodeId == op->iNodeId &&
                    op[1].iOffset == op->iOffset && !op[1].iOldLength && op[1].iNewLength <= 16))) {
                block->table_edit = op->iNodeId;
                block->measured = 0;
                doc_render_dirty_size(r, block);
                break;
            } else (void)doc_render_reset_block(r, block, false);
        }
    }
    if (!paint_only) r->layout_revision = s->revision;
    xuiDocumentSnapshotRetain(s); xuiDocumentSnapshotRelease(r->snapshot); r->snapshot = s;
    xuiDocumentPrepareRelease(r->input); r->input = NULL;
    return XUI_OK;
}
static int doc_render_set_live_input(xui_document_renderer r, xui_document_prepare p, int force_full)
{
    struct xui_document_renderer_t next = {0};
    uint64_t start, end, bytes, candidate_end = r->live_end;
    uint64_t source_size = doc_seq_size(doc_prepare_source_store(p));
    int full = force_full || r->live_pending_full || r->live_fallback;
    int result;
    if (!full) {
        if (!doc_prepare_source_delta(p, r->input, &start, &end, &bytes) ||
            start < r->live_start || end > r->live_end || start > end ||
            r->live_end - (end - start) > UINT64_MAX - bytes)
            full = 1;
        else {
            candidate_end = r->live_end - (end - start) + bytes;
            if (candidate_end > source_size) full = 1;
        }
    }
    if (!full) {
        result = doc_render_live_splice(r, p, start, end, bytes, candidate_end);
        if (result == XUI_OK) return XUI_OK;
        if (result != XUI_ERROR_NOT_FOUND) return result;
    }
    next.lifecycle=doc_renderer_root(r); next.context = r->context; next.group = r->group; next.snapshot = r->snapshot;
    next.input = p; next.desc = r->desc; next.width = r->width; next.mode = r->mode;
    next.active_source = r->active_source;
    next.live_active_node = r->live_active_node; next.live_base_end = r->live_base_end;
    next.live_pending_full = full; next.live_end = candidate_end;
    if (!xrtMapInit(&next.block_index, sizeof(size_t))) return XUI_ERROR_OUT_OF_MEMORY;
    result = doc_render_collect_live(&next);
    if (result == XUI_OK) {
        next.heights = doc_render_build_heights(next.blocks, next.count);
        if (!next.heights) result = XUI_ERROR_OUT_OF_MEMORY;
    }
    if (result != XUI_OK) { doc_render_clear(&next); xrtMapUnit(&next.block_index); return result; }
    bool directory_done=false;int clear_status=doc_render_clear_checked(r,&directory_done);
    if(!directory_done){xerror* first=xrtTakeError();(void)doc_render_clear(&next);xrtMapUnit(&next.block_index);xrtErrorFree(xrtTakeError());xrtSetErrorTake(first);return clear_status==XUI_STATUS_DEFERRED ? XUI_ERROR_BUSY:clear_status;}
    xrtMapUnit(&r->block_index);
    r->blocks = next.blocks; r->heights = next.heights;
    r->count = next.count; r->capacity = next.capacity; r->block_index = next.block_index;
    r->source_height_hint = next.source_height_hint;
    r->source_height_hint_valid = next.source_height_hint_valid;
    r->size_dirty = 1; r->has_named_images = next.has_named_images;
    r->active_source = next.active_source; r->live_start = next.live_start; r->live_end = next.live_end;
    r->live_active_node = next.live_active_node; r->live_base_end = next.live_base_end;
    r->live_first = next.live_first; r->live_rows = next.live_rows;
    r->live_fallback = next.live_fallback; r->live_pending_full = next.live_pending_full;
    r->stats.iSourceBytesScanned += next.stats.iSourceBytesScanned;
    r->stats.iSourceRowsCreated += next.stats.iSourceRowsCreated;
    xuiDocumentPrepareRetain(p); xuiDocumentPrepareRelease(r->input); r->input = p;
    return XUI_OK;
}
static int doc_impl_SetSourceInput(xui_document_renderer r, xui_document_prepare p)
{
    struct xui_document_renderer_t next = {0}; xui_doc_prepare_info_t info = {0}; int result;
    if (!r || !r->snapshot) return XUI_ERROR_INVALID_ARGUMENT;
    if (!p) return doc_impl_SetSnapshot(r, r->snapshot, NULL);
    if (r->mode != XUI_DOC_SOURCE_TEXT && r->mode != XUI_DOC_LIVE_MARKDOWN) return XUI_ERROR_UNSUPPORTED;
    if (r->input == p) return XUI_OK;
    info.iSize = sizeof(info); result = xuiDocumentPrepareGetInfo(p, &info); if (result != XUI_OK) return result;
    if (info.iDocumentId != r->snapshot->identity || info.iBaseRevision != r->snapshot->revision) return XUI_DOC_ERROR_STALE;
    if (r->mode == XUI_DOC_LIVE_MARKDOWN) return doc_render_set_live_input(r, p, 0);
    result = doc_render_source_splice(r, p);
    if (result == XUI_OK) goto applied;
    if (result != XUI_ERROR_NOT_FOUND) return result;
    next.snapshot = r->snapshot; next.input = p; next.desc = r->desc; next.width = r->width; next.mode = r->mode;
    next.lifecycle=doc_renderer_root(r); next.context = r->context; next.group = r->group;
    if (!xrtMapInit(&next.block_index, sizeof(size_t))) return XUI_ERROR_OUT_OF_MEMORY;
    result = doc_render_collect_source_range(&next, 0, info.iSourceBytes);
    if (result != XUI_OK) { doc_render_clear(&next); xrtMapUnit(&next.block_index); return result; }
    bool directory_done=false;int clear_status=doc_render_clear_checked(r,&directory_done);
    if(!directory_done){xerror* first=xrtTakeError();(void)doc_render_clear(&next);xrtMapUnit(&next.block_index);xrtErrorFree(xrtTakeError());xrtSetErrorTake(first);return clear_status==XUI_STATUS_DEFERRED ? XUI_ERROR_BUSY:clear_status;}
    xrtMapUnit(&r->block_index);
    r->blocks = next.blocks; r->source_rows = next.source_rows; r->source_row_serial = next.source_row_serial;
    r->count = next.count; r->capacity = next.capacity; r->heights = next.heights; r->block_index = next.block_index;
    r->size_dirty = 1;
    r->stats.iSourceBytesScanned += next.stats.iSourceBytesScanned;
    r->stats.iSourceRowsCreated += next.stats.iSourceRowsCreated;
applied:
    xuiDocumentPrepareRetain(p); xuiDocumentPrepareRelease(r->input); r->input = p; return XUI_OK;
}
static int doc_impl_SetMode(xui_document_renderer r, uint32_t mode)
{
    xui_document_snapshot s; uint32_t previous; int result;
    if (!r || (mode != XUI_DOC_VISUAL && mode != XUI_DOC_SOURCE_TEXT && mode != XUI_DOC_LIVE_MARKDOWN)) return XUI_ERROR_INVALID_ARGUMENT;
    if (r->mode == mode) return XUI_OK;
    if (r->input) return XUI_DOC_ERROR_BUSY;
    if (mode != XUI_DOC_VISUAL && r->snapshot && r->snapshot->state->profile != XUI_DOCUMENT_MARKDOWN) return XUI_ERROR_UNSUPPORTED;
    previous = r->mode; r->mode = mode;
    if (!r->snapshot) return XUI_OK;
    s = r->snapshot; r->snapshot = NULL;
    result = doc_impl_SetSnapshot(r, s, NULL);
    if (result != XUI_OK) { r->snapshot = s; r->mode = previous; }
    else xuiDocumentSnapshotRelease(s);
    return result;
}
static bool doc_render_can_reflow(xui_document_renderer r, const doc_render_block* b, float dpi)
{
    return r->snapshot && (b->measured || b->reflow) && (!b->partial || b->continuation) &&
        !b->line_partial && doc_render_shape_current(r, b) &&
        fabsf(b->dpi_scale - dpi) < .001f;
}
static int doc_impl_InvalidateObjects(xui_document_renderer r)
{
    if (!r) return XUI_ERROR_INVALID_ARGUMENT;
    uint64_t generation = xuiResourceGetRegistryGeneration(r->context);
    DOC_FOR_LAYOUT_BLOCK(r, i) {
        doc_render_block* block = &r->blocks[i];
        if (!block->object_dependent) continue;
        if (i < r->live_height_prefix) r->live_height_prefix = i;
        /* Object geometry/pixels changed, but immutable text and its fonts
         * can still seed the next layout, including a retained paragraph prefix. */
        int status = doc_render_reset_block(r, block,
            doc_render_can_reflow(r, block, xuiGetVirtualDpi(r->context)));
        if (status != XUI_OK) return status;
    }
    /* A busy block leaves the remaining images pending for the next refresh. */
    r->resource_registry_generation = generation;
    return XUI_OK;
}
static int doc_render_live_reset_source_heights(xui_document_renderer r)
{
    double line_height;int status=doc_render_code_line_height(r,NULL,&line_height);if(status!=XUI_OK)return status;
    /* LIVE has one contiguous source range, or all source rows in fallback. */
    size_t first = r->live_rows ? r->live_first : 0;
    size_t end = r->live_rows ? first + r->live_rows : r->count;
    r->source_height_hint_valid = 0;
    for (size_t i = first; i < end; i++) {
        doc_render_block* b = &r->blocks[i];
        if (!b->source_line) continue;
        if (b->height != line_height) doc_render_set_height(r, i, line_height - b->height);
        b->height = line_height;
        b->ever_measured = 0;
        if (b->height_uncertain && !r->source_height_hint_valid) {
            r->source_height_hint = i;
            r->source_height_hint_valid = 1;
        }
    }
    return XUI_OK;
}
static int doc_render_invalidate_fonts(xui_document_renderer r, float dpi_scale,
    xui_font default_font)
{
    struct xui_document_renderer_t next = {0};
    size_t old_font_count=r->font_count;
    bool font_changed=default_font!=r->desc.tFonts.normal,held=false;
    int result=doc_renderer_paint_ready(r);if(result!=XUI_OK)return result;
    if(font_changed && r->group && default_font){
        result=xuiInternalFontAdmit(r->context,default_font);if(result!=XUI_OK)return result;held=true;
    }
    xui_cleanup_receipt_t receipt={0};xui_cleanup_prefix_t prefix={0};
    if (r->snapshot) {
        next.lifecycle=doc_renderer_root(r); next.context = r->context; next.group = r->group;
        next.snapshot = r->snapshot; next.input = r->input;
        next.desc = r->desc; next.desc.tFonts.normal = default_font;
        next.width = r->width; next.mode = r->mode;
        next.active_source = r->active_source;
        next.live_start = r->live_start; next.live_end = r->live_end;
        next.live_active_node = r->live_active_node;
        next.live_base_end = r->live_base_end;
        next.live_pending_full = r->live_pending_full;
        next.source_row_serial = r->source_row_serial;
        if (!xrtMapInit(&next.block_index, sizeof(size_t))) {result=XUI_ERROR_OUT_OF_MEMORY;goto rollback;}
        if (r->mode == XUI_DOC_SOURCE_TEXT)
            result = doc_render_collect_source_range(&next, 0,
                doc_seq_size(doc_render_source(&next)));
        else if (r->mode == XUI_DOC_LIVE_MARKDOWN)
            result = doc_render_collect_live(&next);
        else result = doc_render_collect(&next, DOC_ROOT, 0);
        if (result == XUI_OK && r->mode == XUI_DOC_VISUAL)
            result = doc_render_empty_tail(&next);
        if (result == XUI_OK && r->mode != XUI_DOC_SOURCE_TEXT) {
            next.heights = doc_render_build_heights(next.blocks, next.count);
            if (!next.heights) result = XUI_ERROR_OUT_OF_MEMORY;
        }
        if(result==XUI_OK && (r->context->bDestroyPending || r->context->bDestroying))result=XUI_ERROR_INVALID_STATE;
        if(result!=XUI_OK)goto rollback;
        bool directory_done=false;int clear_status=doc_render_clear_checked(r,&directory_done);
        if(!directory_done){xerror* first=xrtTakeError();(void)doc_render_clear(&next);xrtMapUnit(&next.block_index);xrtErrorFree(xrtTakeError());xrtSetErrorTake(first);return clear_status==XUI_STATUS_DEFERRED ? XUI_ERROR_BUSY:clear_status;}
        xrtMapUnit(&r->block_index);
        r->blocks = next.blocks; r->heights = next.heights;
        r->source_rows = next.source_rows; r->source_row_serial = next.source_row_serial;
        r->source_height_hint = next.source_height_hint;
        r->source_height_hint_valid = next.source_height_hint_valid;
        r->count = next.count; r->capacity = next.capacity;
        r->block_index = next.block_index;
        r->has_named_images = next.has_named_images;
        r->active_source = next.active_source;
        r->live_start = next.live_start; r->live_end = next.live_end;
        r->live_active_node = next.live_active_node;
        r->live_base_end = next.live_base_end;
        r->live_first = next.live_first; r->live_rows = next.live_rows;
        r->live_fallback = next.live_fallback;
        r->live_pending_full = next.live_pending_full;
        r->stats.iSourceBytesScanned += next.stats.iSourceBytesScanned;
        r->stats.iSourceRowsCreated += next.stats.iSourceRowsCreated;
    }
    /* Old blocks are gone before their borrowed cache keys and font owners.
     * Entries created by rebuilding append after old_font_count and survive
     * this commit; no transient default-font key can outlive its owner. */
    xuiInternalCleanupStart(&receipt,XUI_OK);
    for(size_t i=0;i<old_font_count;++i){
        int cleanup=xuiFontReleaseChecked(r->fonts[i].font);
        xuiInternalContextCleanupOutcome(r->context,cleanup,&receipt.status,&receipt.error);
    }
    if(r->font_count>old_font_count)memmove(r->fonts,r->fonts+old_font_count,(r->font_count-old_font_count)*sizeof(*r->fonts));
    r->font_count-=old_font_count;
    xui_font previous=r->desc.tFonts.normal;
    bool previous_owned=(r->owned_font_mask&1u)!=0;
    r->desc.tFonts.normal=default_font;
    if(font_changed && r->group){
        if(held)r->owned_font_mask|=1u;else r->owned_font_mask&=(uint8_t)~1u;
        if(previous_owned)xuiInternalContextCleanupOutcome(r->context,xuiFontReleaseChecked(previous),&receipt.status,&receipt.error);
    }
    r->dpi_scale=dpi_scale;r->size_dirty=1;
    return xuiInternalCleanupEnd(NULL,&receipt);
rollback:
    xuiInternalCleanupStart(&receipt,result);
    if(receipt.status!=XUI_OK)xuiInternalCleanupAdd(&receipt,xuiInternalCleanupPrefixBegin(r->context,&prefix,receipt.status,receipt.error));
    xuiInternalContextCleanupOutcome(r->context,doc_render_clear(&next),&receipt.status,&receipt.error);
    xrtMapUnit(&next.block_index);
    while(r->font_count>old_font_count){
        xui_font font=r->fonts[--r->font_count].font;int cleanup=xuiFontReleaseChecked(font);
        xuiInternalContextCleanupOutcome(r->context,cleanup,&receipt.status,&receipt.error);
    }
    if(held)xuiInternalContextCleanupOutcome(r->context,xuiFontReleaseChecked(default_font),&receipt.status,&receipt.error);
    xuiInternalCleanupAdd(&receipt,xuiInternalCleanupPrefixEnd(&prefix));
    return xuiInternalCleanupEnd(NULL,&receipt);
}

static int doc_impl_InvalidateFonts(xui_document_renderer r)
{
    if (!r) return XUI_ERROR_INVALID_ARGUMENT;
    return doc_render_invalidate_fonts(r, xuiGetVirtualDpi(r->context),
        r->uses_default_font ? xuiGetDefaultFont(r->context) : r->desc.tFonts.normal);
}

#if XUI_ENABLE_WEBVIEW
static uint64_t doc_render_web_generation(xui_document_renderer r)
{
    return r->web_provider ? doc_web_object_generation(r->web_provider) : 0;
}

bool doc_render_web_objects_pending(xui_document_renderer r)
{
    return r->web_objects_dirty || doc_render_web_generation(r) != r->web_object_generation;
}
#endif

static int doc_render_invalidate_objects(xui_document_renderer r)
{
#if XUI_ENABLE_WEBVIEW
    uint64_t generation = doc_render_web_generation(r);
    bool pending = r->web_objects_dirty || generation != r->web_object_generation;
    r->web_objects_dirty = false;
    int status = doc_impl_InvalidateObjects(r);
    if (status == XUI_OK) r->web_object_generation = generation;
    else if (pending) r->web_objects_dirty = true;
    return status;
#else
    return doc_impl_InvalidateObjects(r);
#endif
}

static int doc_render_refresh_resources(xui_document_renderer r)
{
    uint64_t generation = xuiResourceGetRegistryGeneration(r->context);
    float dpi_scale = xuiGetVirtualDpi(r->context);
    xui_font default_font = r->uses_default_font ? xuiGetDefaultFont(r->context) : r->desc.tFonts.normal;
    int result;
    if (r->freeze_dynamic_refresh) return XUI_OK;
    if (dpi_scale != r->dpi_scale || default_font != r->desc.tFonts.normal) {
        result = doc_render_invalidate_fonts(r, dpi_scale, default_font);
        if (result != XUI_OK) return result;
    }
#if XUI_ENABLE_WEBVIEW
    if (doc_render_web_objects_pending(r)) return doc_render_invalidate_objects(r);
#endif
    if (generation == r->resource_registry_generation) return XUI_OK;
    if (!r->has_named_images) { r->resource_registry_generation = generation; return XUI_OK; }
    return doc_render_invalidate_objects(r);
}
static int doc_impl_SetActivePosition(xui_document_renderer r, const xui_doc_position_t* p)
{
    xui_document_snapshot s; uint64_t offset, previous; int mapping, result;
    if (!r || !r->snapshot || !p) return XUI_ERROR_INVALID_ARGUMENT;
    if (r->mode != XUI_DOC_LIVE_MARKDOWN) return XUI_ERROR_UNSUPPORTED;
    result = r->input ? doc_render_live_position_source(r, p, &offset) :
        xuiDocumentPositionToSource(r->snapshot, p, &offset, &mapping);
    if (result != XUI_OK) return result;
    if (offset >= r->live_start && (offset < r->live_end || (offset == r->live_end && offset == doc_seq_size(doc_render_source(r))))) {
        r->active_source = offset; return XUI_OK;
    }
    previous = r->active_source; r->active_source = offset;
    if (r->input) {
        result = doc_render_set_live_input(r, r->input, 1);
        if (result != XUI_OK) r->active_source = previous;
        return result;
    }
    s = r->snapshot; r->snapshot = NULL;
    result = doc_impl_SetSnapshot(r, s, NULL);
    if (result != XUI_OK) { r->snapshot = s; r->active_source = previous; }
    else xuiDocumentSnapshotRelease(s);
    return result;
}
static int doc_impl_GetActiveSourceRange(xui_document_renderer r, uint64_t* start, uint64_t* end)
{
    if (!r || !r->snapshot || !start || !end) return XUI_ERROR_INVALID_ARGUMENT;
    if (r->mode != XUI_DOC_LIVE_MARKDOWN) return XUI_ERROR_UNSUPPORTED;
    *start = r->live_start; *end = r->live_end; return XUI_OK;
}
static int doc_impl_Layout(xui_document_renderer r, double width, double top, double height)
{
    size_t i, start, first_visible = 0, visible_end = 0, visible_bytes = 0; double y; int result, reverse;
    if (!r || !r->snapshot || !isfinite(width) || !isfinite(top) || !isfinite(height) || width <= 0 || top < 0 || height < 0) return XUI_ERROR_INVALID_ARGUMENT;
    result = doc_render_refresh_resources(r); if (result != XUI_OK) return result;
    if (fabs(r->width - width) > .001) {
        r->live_height_prefix = 0;
        if (r->mode == XUI_DOC_SOURCE_TEXT) {
            double line_height;result=doc_render_code_line_height(r,NULL,&line_height);if(result!=XUI_OK)return result;
            result = doc_rows_unmeasure(r, r->source_rows, line_height);
            r->cache_bytes = doc_rows_cache_bytes(r->source_rows);
            if (result != XUI_OK) return result == XUI_STATUS_DEFERRED ? XUI_ERROR_BUSY : result;
        }
        else {
            double block_top = 0, keep_top = fmax(0, r->viewport_top - 128), keep_bottom = r->viewport_top + r->viewport_height + 128;
            float dpi_scale = xuiGetVirtualDpi(r->context);
            size_t next = 0;
            DOC_FOR_LAYOUT_BLOCK(r, i) {
                doc_render_block* block = &r->blocks[i];
                /* Rejoin the height tree only after a gap. */
                if (i != next) block_top = doc_render_height_before(r, i);
                next = i + 1;
                double block_bottom = block_top + block->height;
                bool keep = r->viewport_height > 0 && block_bottom >= keep_top && block_top <= keep_bottom &&
                    doc_render_can_reflow(r, block, dpi_scale);
                result = doc_render_reset_block(r, block, keep);
                if (result != XUI_OK) return result;
                block_top = block_bottom;
            }
            if(r->mode==XUI_DOC_LIVE_MARKDOWN){
                result=doc_render_live_reset_source_heights(r);if(result!=XUI_OK)return result;
            }
        }
        r->width = width;
        r->size_dirty = 1;
    }
    reverse = top < r->viewport_top;
    r->viewport_top = top; r->viewport_height = height;
    if (height == 0) return XUI_OK;
    result = doc_render_resolve_partial_before_y(r, fmax(0, top - 128));
    if (result != XUI_OK) return result;
    start = doc_render_block_at(r, fmax(0, top - 128));
    y = doc_render_height_before(r, start);
    for (i = start; i < r->count; i++) {
        doc_render_block* block = doc_render_block_at_index(r, i);
        if (!block) return XUI_ERROR_NOT_FOUND;
        if (i > start && y > top + height + 128) break;
        /* Once cache pressure is significant, speculative offscreen layout
         * would only be discarded and shaped again on the next frame. */
        if (!block->measured && (y + block->height <= top || y >= top + height) &&
            r->cache_bytes >= r->desc.iLayoutCacheBudgetBytes / 2) {
            y += block->height;
            continue;
        }
        result = doc_render_materialize_visible(r, i, block,
            top + height + 128 - y);
        if (result != XUI_OK) return result;
        /* Reuse these exact boundaries when trimming. Summing heights in
         * reverse can put a fractional line on the other side of the edge. */
        if (y + block->height > top && y < top + height) {
            if (!visible_end) first_visible = i;
            visible_end = i + 1;
            visible_bytes += block->cache_bytes;
        }
        y += block->height;
    }
    uint64_t limit = r->desc.iLayoutCacheBudgetBytes;
    if (visible_bytes > limit) limit = visible_bytes;
    if (r->cache_bytes > limit) {
        if (r->mode == XUI_DOC_SOURCE_TEXT)
            doc_rows_trim_cache(r, r->source_rows, 0, reverse);
        else
            doc_render_trim_blocks(r, limit, reverse, first_visible, visible_end);
    }
    return XUI_OK;
}
/* Resolve the block coverage above a revealed caret before choosing its
 * viewport. Numeric scrolling through estimated heights can otherwise keep
 * measuring unrelated predecessor blocks and moving the target again. */
int doc_render_prepare_caret_viewport(xui_document_renderer r,
    const xui_doc_position_t* position, double height, xui_doc_rect_t* caret)
{
    size_t index; double covered; int result, refresh = 0;
    result = doc_impl_GetCaretRect(r, position, caret);
    if (result != XUI_OK || r->mode == XUI_DOC_SOURCE_TEXT || !r->count)
        return result;
    index = doc_render_block_at(r, caret->y);
    covered = fmax(0, caret->y - doc_render_height_before(r, index));
    while (index && covered < height + 128) {
        doc_render_block* block = doc_render_block_at_index(r, --index);
        if (!block) return XUI_ERROR_NOT_FOUND;
        if (!block->measured || block->partial) {
            result = doc_render_materialize_visible(r, index, block, height + 128 - covered);
            if (result != XUI_OK) return result;
            refresh = 1;
        }
        covered += block->height;
    }
    /* Only laying out a preceding block can move this caret. */
    return refresh ? doc_impl_GetCaretRect(r, position, caret) : XUI_OK;
}
static int doc_impl_GetSize(xui_document_renderer r, xui_doc_rect_t* size, int* exact)
{
    int result;
    if (!r || !size || !exact) return XUI_ERROR_INVALID_ARGUMENT;
    result = doc_render_refresh_resources(r); if (result != XUI_OK) return result;
    if (r->mode == XUI_DOC_SOURCE_TEXT) {
        *size = (xui_doc_rect_t){0, 0, doc_rows_width(r->source_rows), doc_rows_height(r->source_rows)};
        *exact = !r->source_rows || !r->source_rows->unmeasured;
        return XUI_OK;
    }
    if (r->size_dirty) {
        /* Recompute only changed groups. An evicted block retains its width,
         * but the extent is provisional until every block is fully measured. */
        size_t groups = doc_render_group_count(r->count);
        unsigned char* state = doc_render_layout_groups(r->heights, r->count);
        double* widths = r->heights + r->count + 1;
        r->size_width = 0; r->size_exact = 1;
        for (size_t g = 0; g < groups; g++) {
            if (!state[g]) { r->size_exact = 0; continue; }
            if (state[g] & DOC_GROUP_DIRTY) {
                size_t end = (g + 1) * DOC_LAYOUT_GROUP;
                if (end > r->count) end = r->count;
                unsigned char size_state = DOC_GROUP_EXACT;
                widths[g] = 0;
                for (size_t i = g * DOC_LAYOUT_GROUP; i < end; i++) {
                    const doc_render_block* b = &r->blocks[i];
                    if (!b->measured || b->partial || b->line_partial) size_state = DOC_GROUP_PARTIAL;
                    if (b->width > widths[g]) widths[g] = b->width;
                }
                state[g] = (state[g] & DOC_GROUP_UNCACHED) | size_state;
            }
            if (!(state[g] & DOC_GROUP_EXACT)) r->size_exact = 0;
            if (widths[g] > r->size_width) r->size_width = widths[g];
        }
        r->size_dirty = 0;
    }
    *size = (xui_doc_rect_t){0, 0, r->size_width, doc_render_height_before(r, r->count)};
    *exact = r->size_exact;
    return XUI_OK;
}
static void doc_render_position(xui_document_renderer r, uint64_t id, uint64_t offset, xui_doc_position_t* out)
{
    doc_node* n = doc_index_get(r->snapshot->state->index, id);
    memset(out, 0, sizeof(*out)); out->iSize = sizeof(*out); out->iDocumentId = r->snapshot->identity; out->iRevision = r->snapshot->revision;
    out->iNodeId = id; out->iKind = n && doc_text_kind(n->kind) ? XUI_DOC_POSITION_TEXT : XUI_DOC_POSITION_GAP;
    if (r->mode == XUI_DOC_SOURCE_TEXT) out->iKind = XUI_DOC_POSITION_SOURCE;
    out->iOffset = offset; out->iAffinity = XUI_DOC_AFTER;
    if (r->input) {
        uint64_t source = offset;
        if (r->mode == XUI_DOC_LIVE_MARKDOWN && id != DOC_ROOT &&
            doc_render_live_position_source(r, out, &source) != XUI_OK) return;
        (void)xuiDocumentPrepareSourcePosition(r->input, source, XUI_DOC_AFTER, out);
        return;
    }
    if (r->mode == XUI_DOC_LIVE_MARKDOWN) {
        int mapping; uint64_t source = offset;
        if (id == DOC_ROOT || xuiDocumentPositionToSource(r->snapshot, out, &source, &mapping) == XUI_OK) {
            out->iNodeId = DOC_ROOT; out->iKind = XUI_DOC_POSITION_SOURCE; out->iOffset = source;
        }
    }
}
static int doc_render_node_descends(doc_state* state, uint64_t id, uint64_t ancestor);
static inline size_t doc_render_first_line(const doc_render_block* b, double y, bool exclude_edge)
{
    size_t low = 0, high = b->line_count;
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        double bottom = b->lines[middle].bottom;
        if (exclude_edge ? bottom <= y : bottom < y) low = middle + 1;
        else high = middle;
    }
    return low;
}
static const doc_render_block* doc_render_text_lines(xui_document_renderer r, size_t index)
{
    const doc_render_block* b = doc_render_block_at_index(r, index);
    /* Table row bounds can contain many text lines per cell. */
    return b && b->measured && b->lines_sorted && b->line_count && !b->row_boxes ? b : NULL;
}
static double doc_render_adjacent_y(xui_document_renderer r, size_t index, double y, int down)
{
    size_t line;
    const doc_render_block* b = doc_render_text_lines(r, index);
    double top;
    if (!b) return -1;
    top = doc_render_height_before(r, index);
    line = doc_render_first_line(b, y - top, false);
    if (line == b->line_count || y < top + b->lines[line].top) return -1;
    if (down ? line + 1 < b->line_count : line > 0)
        line = down ? line + 1 : line - 1;
    else {
        if (down && b->partial) return -1;
        if (down ? index + 1 == r->count : !index) return y;
        index = down ? index + 1 : index - 1;
        b = doc_render_text_lines(r, index);
        if (!b) return -1;
        top = doc_render_height_before(r, index);
        line = down ? 0 : b->line_count - 1;
    }
    /* Extending a partially shaped paragraph can rewrap its final line. */
    if (b->partial && line + 1 == b->line_count) return -1;
    return top + (b->lines[line].top + b->lines[line].bottom) * .5;
}
typedef struct doc_box_ranges {
    size_t first[2], end[2];
} doc_box_ranges;
static void doc_render_visible_ranges(const doc_render_block* b,
    double first_y, double last_y, size_t* first, size_t* end, doc_box_ranges* boxes)
{
    size_t low, high = b->line_count, begin;
    *boxes = (doc_box_ranges){.end = {b->box_count, 0}};
    *first = 0; *end = b->fragment_count;
    if (!b->lines_sorted || !b->line_count) return;
    begin = low = doc_render_first_line(b, first_y, false);
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        if (b->lines[middle].top <= last_y) low = middle + 1;
        else high = middle;
    }
    *first = begin < b->line_count ? b->lines[begin].first : b->fragment_count;
    *end = low > begin ? b->lines[low - 1].end : *first;
    if (b->row_boxes && low > begin) {
        for (int k = 0; k < 2; k++) {
            boxes->first[k] = b->row_boxes[begin].first[k];
            boxes->end[k] = b->row_boxes[low - 1].end[k];
        }
    }
}
static void doc_render_hit_fragments(const doc_render_block* b,
    double y, size_t* first, size_t* end)
{
    size_t line;
    *first = 0; *end = b->fragment_count;
    if (!b->lines_sorted || !b->line_count) return;
    line = doc_render_first_line(b, y, false);
    if (line == b->line_count) line--;
    if (line && y < b->lines[line].top &&
        y - b->lines[line - 1].bottom < b->lines[line].top - y) line--;
    *first = b->lines[line].first; *end = b->lines[line].end;
}
/* Instantiating the plain and reordered searches separately keeps the
 * ordinary line free of permutation checks inside the binary search. */
static inline size_t doc_render_search_x(const doc_fragment* fragments, const size_t* order,
    size_t low, size_t end, double x, bool exclude_edge, uint64_t* visits)
{
    size_t high = end - 1, probes = 1;
    const doc_fragment* last = &fragments[order ? order[high] : high];
    if (!exclude_edge && x > last->x + last->width) x = last->x + last->width;
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        const doc_fragment* f = &fragments[order ? order[middle] : middle];
        probes++;
        double right = f->x + f->width;
        if (exclude_edge ? right <= x : right < x) low = middle + 1;
        else high = middle;
    }
    if (visits) *visits += probes;
    return low;
}
/* Adjacent lines in one paragraph bound all fragments, even across style
 * changes. At a cell boundary the vertical order can reset. */
static inline bool doc_render_line_outside(const doc_fragment* f,
    size_t first, size_t at, size_t next, size_t end, double top, double low, double high)
{
    return (next < end && (f[next].flags & DOC_CONTINUED_LINE) && top + f[next].y + f[next].height < low) ||
        (at > first && (f[at].flags & DOC_CONTINUED_LINE) && top + f[at - 1].y > high);
}
static size_t doc_render_first_at_x(const doc_render_block* b,
    size_t low, size_t end, double x, int logical_hit, uint64_t* visits)
{
    const size_t* order = b->visual_fragments;
    if (end > b->visual_capacity)
        return doc_render_search_x(b->fragments, NULL, low, end, x, false, visits);
    low = doc_render_search_x(b->fragments, order, low, end, x, false, visits);
    if (!logical_hit) return low;
    /* At a shared edge prefer the earliest logical fragment, even when
     * trailing zero-width controls have the same advance. */
    size_t best = order[low];
    if (x < b->fragments[best].x) x = b->fragments[best].x;
    while (++low < end) {
        (*visits)++;
        if (b->fragments[order[low]].x > x) break;
        if (order[low] < best) best = order[low];
    }
    return best;
}
/* Logical and visual order coincide here. Adjacent advances share an edge,
 * so the first right edge past the clip also bounds its last visible fragment. */
static uint64_t doc_render_line_fragments_at_x(const doc_render_block* b,
    double left, double right, size_t* first, size_t* end)
{
    const doc_fragment* f = b->fragments;
    uint64_t probes = 2;
    if (f[*first].x < left)
        *first = doc_render_search_x(f, NULL, *first, *end, left, false, &probes);
    if (f[*end - 1].x > right)
        *end = doc_render_search_x(f, NULL, *first, *end, right, true, &probes) + 1;
    return probes;
}
/* Cells following the last reordered row, including empty cells, may
 * extend past the permutation. Their logical order is already visual. */
static size_t doc_render_visual_index(const doc_render_block* b, size_t at)
{
    return at < b->visual_capacity ? b->visual_fragments[at] : at;
}
/* Backgrounds and activation use the advances of the visual edge fragments.
 * Text ink may overhang them and is checked separately. */
static inline bool doc_render_line_outside_x(const doc_render_block* b,
    size_t first, size_t end, double left, double right)
{
    const doc_fragment* last = &b->fragments[doc_render_visual_index(b, end - 1)];
    return b->fragments[doc_render_visual_index(b, first)].x > right || last->x + last->width < left;
}
static void doc_render_grapheme(const doc_render_block* block, size_t at,
    size_t* first, size_t* end)
{
    *first = at; *end = at + 1;
    if (!(block->fragments[at].flags & DOC_GRAPHEME_MEMBER)) return;
    while (*first && (block->fragments[*first - 1].flags & DOC_GRAPHEME_JOIN))
        (*first)--;
    while (*end < block->fragment_count &&
        (block->fragments[*end - 1].flags & DOC_GRAPHEME_JOIN)) (*end)++;
}
static xui_doc_rect_t doc_render_grapheme_rect(const doc_render_block* block,
    size_t first, size_t end, double top)
{
    const doc_fragment* fragment = &block->fragments[first];
    double left = fragment->x, right = left + fragment->width;
    double upper = fragment->y, lower = upper + fragment->height;
    size_t i;
    for (i = first + 1; i < end; i++) {
        fragment = &block->fragments[i];
        left = fmin(left, fragment->x);
        right = fmax(right, fragment->x + fragment->width);
        upper = fmin(upper, fragment->y);
        lower = fmax(lower, fragment->y + fragment->height);
    }
    return (xui_doc_rect_t){left, top + upper, right - left, lower - upper};
}
static uint64_t doc_render_grapheme_visits(const doc_render_block* block,
    size_t first, size_t end)
{
    /* A standalone fragment is already counted by the caller's lookup/draw
     * loop. Its MEMBER fast path performs no additional fragment traversal. */
    if (end - first == 1) return 0;
    /* Boundary scans visit every interior edge plus at most two neighbours;
     * the bounding rectangle visits each cluster fragment once more. */
    return (uint64_t)(end - first) * 2 - 1 + (first > 0) +
        (end < block->fragment_count);
}
static int doc_render_same_inline_flow(xui_document_renderer renderer,
    const doc_fragment* first, const doc_fragment* next)
{
    doc_node *a, *b, *parent;
    if (first->node == next->node) return 1;
    a = doc_index_get(renderer->snapshot->state->index, first->node);
    b = doc_index_get(renderer->snapshot->state->index, next->node);
    if (!a || !b || !a->parent || a->parent != b->parent) return 0;
    parent = doc_index_get(renderer->snapshot->state->index, a->parent);
    return parent && (parent->kind == XUI_DOC_PARAGRAPH || parent->kind == XUI_DOC_HEADING);
}
static size_t doc_render_downstream_row(xui_document_renderer renderer,
    const doc_render_block* block, size_t end, uint64_t* visits)
{
    const doc_fragment* tail = &block->fragments[end - 1];
    size_t next;
    for (next = end; next < block->fragment_count; next++) {
        const doc_fragment* fragment = &block->fragments[next];
        (*visits)++;
        /* A forced break owns an explicit next insertion carrier, including
         * a terminal empty row. Preserve its metrics exactly. */
        if (tail->flags & DOC_FORCED_BREAK) return next;
        if (!doc_render_same_inline_flow(renderer, tail, fragment)) return SIZE_MAX;
        /* Logical baselines identify rows; mixed fonts and scripts can have
         * different glyph tops while sharing the same row. */
        if (fragment->y + fragment->baseline > tail->y + tail->baseline + .001)
            return next;
        /* Zero-length Text nodes keep their own insertion metrics, but must
         * not hide a wrapped glyph following them. Do not skip invisible
         * graphemes or structural carriers that happen to have zero width. */
        if (fragment->kind != XUI_DOC_TEXT || fragment->start != fragment->end ||
            fragment->run == UINT32_MAX || (fragment->flags & DOC_TRAILING_LINE)) break;
    }
    return SIZE_MAX;
}
static int doc_render_empty_wrap_edge(xui_document_renderer renderer,
    const doc_render_block* block, size_t at, uint64_t* visits)
{
    const doc_fragment* empty = &block->fragments[at];
    while (at) {
        const doc_fragment* previous = &block->fragments[--at];
        (*visits)++;
        if (!doc_render_same_inline_flow(renderer, empty, previous) ||
            fabs(previous->y + previous->baseline - empty->y - empty->baseline) > .001)
            return 0;
        if (previous->kind == XUI_DOC_TEXT && previous->start == previous->end &&
            previous->run != UINT32_MAX && !(previous->flags & DOC_TRAILING_LINE)) continue;
        return !(previous->flags & DOC_FORCED_BREAK);
    }
    /* A paragraph start or a carrier after a forced break owns its row even
     * when the following oversized glyph wraps onto a later row. */
    return 0;
}
static size_t doc_render_caret_downstream(xui_document_renderer renderer,
    const doc_render_block* block, const doc_fragment* chosen,
    const xui_doc_position_t* position, size_t first, size_t end,
    int* empty, int* after)
{
    const doc_fragment *head = &block->fragments[first], *tail = &block->fragments[end - 1];
    *empty = end - first == 1 && chosen->kind == XUI_DOC_TEXT &&
        chosen->start == chosen->end && !(chosen->flags & DOC_TRAILING_LINE) &&
        position->iAffinity == XUI_DOC_AFTER && doc_render_empty_wrap_edge(renderer,
            block, first, &renderer->stats.iCaretFragmentsExamined);
    if (position->iNodeId == head->node && position->iOffset == head->start)
        *after = 0;
    else if (position->iNodeId == tail->node && position->iOffset == tail->end)
        *after = tail->end > tail->start || end - first > 1;
    else *after = position->iAffinity == XUI_DOC_AFTER;
    if ((*empty || (*after && position->iNodeId == tail->node &&
        position->iOffset == tail->end)) && position->iAffinity == XUI_DOC_AFTER)
        return doc_render_downstream_row(renderer, block, end,
            &renderer->stats.iCaretFragmentsExamined);
    return SIZE_MAX;
}
static xui_doc_rect_t doc_render_grapheme_caret(xui_document_renderer renderer,
    const doc_render_block* block,
    const doc_fragment* chosen, const xui_doc_position_t* position, double top)
{
    size_t first, end, next;
    const doc_fragment *head;
    xui_doc_rect_t rect;
    int after, empty;
    doc_render_grapheme(block, (size_t)(chosen - block->fragments), &first, &end);
    renderer->stats.iCaretFragmentsExamined += doc_render_grapheme_visits(block, first, end);
    head = &block->fragments[first];
    next = doc_render_caret_downstream(renderer, block, chosen, position,
        first, end, &empty, &after);
    rect = doc_render_grapheme_rect(block, first, end, top);
    {
        if (next != SIZE_MAX) {
            size_t next_first, next_end;
            doc_render_grapheme(block, next, &next_first, &next_end);
            renderer->stats.iCaretFragmentsExamined +=
                doc_render_grapheme_visits(block, next_first, next_end);
            rect = doc_render_grapheme_rect(block, next_first, next_end, top);
            if (block->fragments[next_first].bidi_level & 1) rect.x += rect.width;
            if (empty) {
                /* An empty styled node still determines the input font. Only
                 * its row anchor follows downstream affinity. */
                rect.y = top + block->fragments[next].y +
                    block->fragments[next].baseline - chosen->baseline;
                rect.height = chosen->height;
            }
            rect.width = 1;
            return rect;
        }
    }
    if (after != !!(head->bidi_level & 1)) rect.x += rect.width;
    rect.width = 1;
    return rect;
}
static inline size_t doc_render_row_start(const doc_render_block* block, size_t low, size_t at, uint64_t* visits)
{
    size_t high = at, end = at + block->fragments[at].line_remaining;
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        if (visits) (*visits)++;
        if (middle + block->fragments[middle].line_remaining < end) low = middle + 1;
        else high = middle;
    }
    return low;
}
static size_t doc_render_row_first(const doc_render_block* block, size_t at)
{
    return doc_render_row_start(block, 0, at, NULL);
}
/* In a flat cell, glyph heights vary within a line, but lines do not
 * overlap. Keep adjacent lines at gaps and shared edges. */
static bool doc_render_cell_lines(const doc_render_block* b, double top, double y,
    size_t* begin, size_t* limit, bool single, uint64_t* visits)
{
    const doc_fragment* f = b->fragments;
    size_t first = *begin, end = *limit;
    size_t lo = first, hi = end;
    /* Mixed sizes can round a shared baseline or edge in either direction. */
    double tolerance = single ? 0 : .001;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        (*visits)++;
        if (top + f[mid].y + f[mid].height < y - tolerance) lo = mid + 1;
        else hi = mid;
    }
    *visits += (lo < end) + (lo > first);
    bool head = lo == first || f[lo - 1].line_remaining == 1;
    bool inside = lo < end && head && top + f[lo].y < y - tolerance &&
        y + tolerance < top + f[lo].y + f[lo].height;
    if (inside) first = lo;
    else if (lo > first) first = doc_render_row_start(b, first, lo - 1, visits);
    if (lo < end) {
        size_t next = lo + f[lo].line_remaining;
        if (next < end && y + tolerance >= top + f[lo].y + f[lo].height)
            next += f[next].line_remaining;
        end = next;
    }
    *begin = first; *limit = end;
    return inside;
}
/* Within a single run the rows stay ordered, even in a nested table.
 * Keep boundary rows intact: a neighbouring style may share their ink. */
static size_t doc_render_skip_rows(const doc_render_block* b, size_t i,
    double low, double high, uint64_t* visits)
{
    const doc_fragment* f = &b->fragments[i];
    if (f->run == UINT32_MAX) return i;
    size_t end = b->runs[f->run].end_fragment;
    if (end - i <= 128 || end - i <= f->line_remaining) return i;
    (*visits)++;
    if (f->y + f->height < low)
        doc_render_cell_lines(b, 0, low, &i, &end, false, visits);
    else if (f->y > high && i && (f->flags & DOC_CONTINUED_LINE) && f[-1].y > high)
        i = doc_render_row_start(b, i, end - 1, visits);
    return i;
}
static xui_doc_node_id doc_render_exact_range(const doc_render_block* b,
    size_t first, size_t end, double x, double y)
{
    size_t next = b->row_boxes && end - first > 2 ? first : SIZE_MAX;
    for (size_t i = first; i < end; ++i) {
        const doc_fragment* f = &b->fragments[i];
        if (i == next) {
            next = i + f->line_remaining;
            if (doc_render_line_outside_x(b, i, next, x, x) ||
                doc_render_line_outside(b->fragments, first, i, next, end, 0, y, y)) {
                i = next - 1; continue;
            }
        }
        if (!(f->flags & (DOC_INVISIBLE | DOC_LINE_CONTROL)) &&
            x >= f->x && x < f->x + f->width && y >= f->y && y < f->y + f->height)
            return f->node;
    }
    return 0;
}
/* Activation requires a visible fragment and excludes its bottom and right edges. */
xui_doc_node_id doc_render_exact_node(const doc_render_block* b, double x, double y)
{
    size_t first = 0, end = b->fragment_count;
    if (b->lines_sorted && b->line_count) {
        size_t line = doc_render_first_line(b, y, true);
        if (line == b->line_count || y < b->lines[line].top) return 0;
        first = b->lines[line].first; end = b->lines[line].end;
        if (b->row_boxes && end - first > 64) {
            const doc_table_boxes* row = &b->row_boxes[line];
            /* Text can extend beyond its cell. Keep document order but
             * search the lines of each flat cell independently. */
            size_t i = row->first[0];
            while (i < row->end[0] && b->boxes[i].kind != XUI_DOC_CELL) ++i;
            if (i == row->end[0]) {
                uint64_t ignored = 0;
                size_t at = first;
                for (i = row->first[1]; i < row->end[1]; ++i) {
                    first = at;
                    at += b->boxes[i].fragment_count;
                    end = at;
                    if (end - first > 64) doc_render_cell_lines(b, 0, y, &first, &end, false, &ignored);
                    xui_doc_node_id node = doc_render_exact_range(b, first, end, x, y);
                    if (node) return node;
                }
                return 0;
            }
        } else if (!b->row_boxes && end - first > 16) {
            const size_t* order = end <= b->visual_capacity ? b->visual_fragments : NULL;
            /* Avoid a full binary search for hits near the left edge of a plain line. */
            if (!order && x < b->fragments[first + 8].x)
                return doc_render_exact_range(b, first, first + 8, x, y);
            first = doc_render_search_x(b->fragments, order, first, end, x, true, NULL);
            if (order) first = order[first];
            end = first + 1;
        }
    }
    return doc_render_exact_range(b, first, end, x, y);
}
static const doc_box* doc_render_cell_at(const doc_render_block* b, double top,
    double x, double y, bool* ordered, size_t* first, size_t* end)
{
    const doc_box* best = NULL;
    doc_box_ranges boxes;
    if (!b->box_count || (b->box_count == 1 && b->boxes[0].kind != XUI_DOC_CELL)) return NULL;
    /* Include both sides of a shared border before testing the exact bounds. */
    doc_render_visible_ranges(b, y - top - .001, y - top + .001, first, end, &boxes);
    for (int k = 0; k < 2; k++) {
        for (size_t i = boxes.first[k]; i < boxes.end[k]; i++) {
            const doc_box* box = &b->boxes[i];
            if (box->kind != XUI_DOC_CELL) continue;
            /* The first range contains nested cells, or the entire unindexed table. */
            if (ordered && k == 0) *ordered = false;
            if (x < box->x || x >= box->x + box->width ||
                y < top + box->y || y >= top + box->y + box->height) continue;
            if (!ordered) return box;
            if (!best || box->width * box->height < best->width * best->height) best = box;
        }
    }
    if (ordered && *ordered && best) {
        /* Row fragments and outer borders are in the same cell order. */
        for (const doc_box* cell = b->boxes + boxes.first[1]; cell < best; ++cell)
            *first += cell->fragment_count;
        *end = *first + best->fragment_count;
    }
    return best;
}
/* Only paragraphs, headings and unwrapped text can be partial. A query
 * for a cell or task marker needs no more text than a pointer hit at y. */
static int doc_render_hit_block(xui_document_renderer r, double y, size_t* index,
    doc_render_block** block, double* top)
{
    double height;
    do {
        int result = doc_render_resolve_partial_before_y(r, y);
        if (result != XUI_OK) return result;
        *index = doc_render_block_at(r, y);
        *block = doc_render_block_at_index(r, *index);
        *top = doc_render_height_before(r, *index);
        height = (*block)->height;
        result = doc_render_materialize_visible(r, *index, *block, y - *top + 1);
        if (result != XUI_OK) return result;
    } while (height != (*block)->height && doc_render_block_at(r, y) != *index);
    return XUI_OK;
}
static int doc_render_hit_position(xui_document_renderer, doc_render_block*, uint64_t,
    size_t, double, double, xui_doc_position_t*);
static int doc_impl_HitTest(xui_document_renderer r, double x, double y, xui_doc_position_t* out)
{
    size_t index, i, first, end, best = SIZE_MAX; doc_render_block* b; uint64_t cell = 0;
    double best_dy = DBL_MAX, best_dx = DBL_MAX, top; int result;
    if (!r || !r->snapshot || !out || !isfinite(x) || !isfinite(y)) return XUI_ERROR_INVALID_ARGUMENT;
    result = doc_render_refresh_resources(r); if (result != XUI_OK) return result;
    if (!r->count) { doc_render_position(r, DOC_ROOT, 0, out); return XUI_OK; }
    result = doc_render_hit_block(r, y, &index, &b, &top);
    if (result != XUI_OK) return result;
    result = doc_render_cover_line(r, index, b, x, 0);
    if (result != XUI_OK) return result;
    bool ordered = true;
    const doc_box* box = doc_render_cell_at(b, top, x, y, &ordered, &first, &end);
    if (box) {
        cell = box->node;
        if (!ordered) {
            /* Each cell emits one contiguous range, including any nested table.
             * Skip other cells by text run before comparing individual fragments. */
            while (first < end) {
                const doc_fragment* f = &b->fragments[first];
                r->stats.iHitFragmentsExamined++;
                if (doc_render_node_descends(r->snapshot->state, f->node, cell)) break;
                first = f->run == UINT32_MAX ? first + 1 : b->runs[f->run].end_fragment;
            }
            while (first < end) {
                const doc_fragment* f = &b->fragments[end - 1];
                r->stats.iHitFragmentsExamined++;
                if (f->node == b->fragments[first].node || doc_render_node_descends(r->snapshot->state, f->node, cell)) break;
                end = f->run == UINT32_MAX ? end - 1 : b->runs[f->run].first_fragment;
            }
        }
        if (first < end && b->fragments[first].line_remaining < end - first) {
            const doc_fragment* f = b->fragments;
            bool single = f[first].kind == XUI_DOC_TEXT && f[first].node == f[end - 1].node;
            if (!ordered && !single) goto nearest;
            bool inside = doc_render_cell_lines(b, top, y, &first, &end, single, &r->stats.iHitFragmentsExamined);
            /* Keep the distance tie-break for mixed runs, gaps and shared edges. */
            if (!single || !inside) goto nearest;
        }
    } else if (b->box_count && b->boxes[b->box_count - 1].table) {
        /* Outside a table, preserve nearest-text hits across padded rows. */
        first = 0; end = b->fragment_count;
    } else doc_render_hit_fragments(b, y - top, &first, &end);
    if (first < end && b->fragments[first].line_remaining == end - first) {
        best = doc_render_first_at_x(b, first, end, x, 1, &r->stats.iHitFragmentsExamined);
        goto resolved;
    }
nearest:
    for (i = first; i < end; i++) {
        doc_fragment* f = &b->fragments[i];
        r->stats.iHitFragmentsExamined++;
        double dx = x < f->x ? f->x - x : x > f->x + f->width ? x - f->x - f->width : 0;
        double dy = y < top + f->y ? top + f->y - y : y > top + f->y + f->height ? y - top - f->y - f->height : 0;
        /* Pick the visual row before the horizontal caret. A weighted 2-D
         * distance can jump to the next row when clicking far past a short
         * line inside the same paragraph. */
        if (dy < best_dy || (dy == best_dy && dx < best_dx)) {
            best = i; best_dy = dy; best_dx = dx;
        }
    }
    if (best != SIZE_MAX) {
        /* Fragments on one visual row share a baseline even when font sizes,
         * scripts or inline objects give them different bounding boxes. */
        double baseline = b->fragments[best].y + b->fragments[best].baseline;
        best_dx = DBL_MAX;
        for (i = first; i < end; i++) {
            doc_fragment* f = &b->fragments[i]; double dx;
            r->stats.iHitFragmentsExamined++;
            if (fabs(f->y + f->baseline - baseline) > .001) continue;
            dx = x < f->x ? f->x - x : x > f->x + f->width ? x - f->x - f->width : 0;
            /* End uses a far-right coordinate. Subtracting finite fragment
             * widths from that value can round distinct distances to the
             * same double, so break ties by the actual visual edge. */
            if (dx < best_dx || (dx == best_dx &&
                ((x >= f->x + f->width && x >= b->fragments[best].x + b->fragments[best].width &&
                  f->x + f->width > b->fragments[best].x + b->fragments[best].width) ||
                 (x <= f->x && x <= b->fragments[best].x && f->x < b->fragments[best].x)))) {
                best = i; best_dx = dx;
            }
        }
    }
resolved:
    return doc_render_hit_position(r, b, cell, best, x, top, out);
}
static int doc_render_hit_position(xui_document_renderer r, doc_render_block* b,
    uint64_t cell, size_t best, double x, double top, xui_doc_position_t* out)
{
    if (best == SIZE_MAX) doc_render_position(r, cell ? cell : b->node, b->source_line ? b->source_start : 0, out);
    else {
        size_t cluster_first, cluster_end;
        xui_doc_rect_t rect;
        const doc_fragment* edge;
        int after;
        doc_render_grapheme(b, best, &cluster_first, &cluster_end);
        r->stats.iHitFragmentsExamined += doc_render_grapheme_visits(b, cluster_first, cluster_end);
        rect = doc_render_grapheme_rect(b, cluster_first, cluster_end, top);
        after = x >= rect.x + rect.width / 2;
        if (b->fragments[cluster_first].bidi_level & 1) after = !after;
        edge = &b->fragments[after ? cluster_end - 1 : cluster_first];
        if ((edge->flags & DOC_LINE_CONTROL) && !(edge->flags & DOC_TRAILING_LINE)) {
            /* A zero-width control is the end of the clicked row; placing
             * its downstream end would move the visible caret to another. */
            edge = &b->fragments[cluster_first];
            doc_render_position(r, edge->node, edge->start, out);
        } else if (edge->kind == XUI_DOC_HARD_BREAK) {
            doc_node* node = doc_index_get(r->snapshot->state->index, edge->node);
            doc_node* parent = node ? doc_index_get(r->snapshot->state->index, node->parent) : NULL;
            uint64_t child = parent ? doc_child_index(parent, node->id) : DOC_NONE;
            if (child == DOC_NONE) return XUI_DOC_ERROR_STALE;
            doc_render_position(r, parent->id, child, out);
        } else if (edge->bidi_active && doc_selectable_object_kind(edge->kind)) {
            doc_node* node = doc_index_get(r->snapshot->state->index, edge->node);
            doc_node* parent = node ? doc_index_get(r->snapshot->state->index, node->parent) : NULL;
            uint64_t child = parent ? doc_child_index(parent, node->id) : DOC_NONE;
            if (child == DOC_NONE) return XUI_DOC_ERROR_STALE;
            doc_render_position(r, parent->id, child + (after ? 1 : 0), out);
            if (after) out->iAffinity = XUI_DOC_BEFORE;
        } else {
            doc_render_position(r, edge->node, after ? edge->end : edge->start, out);
            if (after && edge->bidi_active) out->iAffinity = XUI_DOC_BEFORE;
            if (after && doc_render_downstream_row(r, b, cluster_end,
                &r->stats.iHitFragmentsExamined) != SIZE_MAX)
                out->iAffinity = XUI_DOC_BEFORE;
        }
    }
    return XUI_OK;
}
static int doc_impl_HitTaskMarker(xui_document_renderer r,
    double x, double y, xui_doc_node_id* item)
{
    size_t index;
    doc_render_block* block;
    doc_node* node;
    double top, width, left, height;
    int result;
    if (!r || !r->snapshot || !item || !isfinite(x) || !isfinite(y))
        return XUI_ERROR_INVALID_ARGUMENT;
    *item = 0;
    if (r->mode != XUI_DOC_VISUAL) return XUI_ERROR_UNSUPPORTED;
    result = doc_render_refresh_resources(r);
    if (result != XUI_OK) return result;
    if (!r->count || x < 0 || y < 0) return XUI_ERROR_NOT_FOUND;
    result = doc_render_hit_block(r, y, &index, &block, &top);
    if (result != XUI_OK) return result;
    node = doc_index_get(r->snapshot->state->index, block->marker);
    if (!node || node->kind != XUI_DOC_LIST_ITEM ||
        !(node->attrs->iFlags & XUI_DOC_TASK)) return XUI_ERROR_NOT_FOUND;
    width = r->desc.fIndent * r->desc.fZoom;
    height = 24 * r->desc.fZoom;
    left = fmax(0, block->indent - width);
    if (width <= 0 || height <= 0 || x < left || x >= left + width ||
        y < top || y >= top + height) return XUI_ERROR_NOT_FOUND;
    *item = node->id;
    return XUI_OK;
}
static int doc_render_cell_hit(xui_document_renderer r, const doc_box* box, double top, xui_doc_cell_hit_t* out)
{
    doc_node* cell = doc_index_get(r->snapshot->state->index, box->node);
    if (!cell || cell->kind != XUI_DOC_CELL) return XUI_DOC_ERROR_SCHEMA;
    out->iTableId = box->table; out->iCellId = box->node;
    out->iRow = box->row; out->iColumn = box->column;
    out->iRowSpan = cell->attrs->iRowSpan; out->iColumnSpan = cell->attrs->iColumnSpan;
    out->tBounds = (xui_doc_rect_t){box->x, top + box->y, box->width, box->height};
    return XUI_OK;
}
static int doc_impl_HitTestCell(xui_document_renderer r, double x, double y, xui_doc_cell_hit_t* out)
{
    size_t index, first, end; doc_render_block* block; double top; int result;
    if (!r || !r->snapshot || !out || out->iSize != sizeof(*out) || !isfinite(x) || !isfinite(y))
        return XUI_ERROR_INVALID_ARGUMENT;
    result = doc_render_refresh_resources(r); if (result != XUI_OK) return result;
    if (!r->count || x < 0 || y < 0) return XUI_ERROR_NOT_FOUND;
    result = doc_render_hit_block(r, y, &index, &block, &top);
    if (result != XUI_OK) return result;
    const doc_box* box = doc_render_cell_at(block, top, x, y, NULL, &first, &end);
    return box ? doc_render_cell_hit(r, box, top, out) : XUI_ERROR_NOT_FOUND;
}
static const doc_box* doc_render_cell_box(const doc_render_block* block, uint64_t cell)
{
    size_t i;
    /* Appended cells normally have increasing IDs. Only accept an exact hit:
     * row/column edits can reorder IDs, and nested cells precede this range. */
    if (block->row_boxes && block->line_count) {
        size_t low = block->row_boxes[0].first[1], high = block->box_count;
        while (low < high) {
            i = low + (high - low) / 2;
            if (block->boxes[i].node == cell) return &block->boxes[i];
            if (block->boxes[i].node < cell) low = i + 1;
            else high = i;
        }
    }
    for (i = 0; i < block->box_count; i++)
        if (block->boxes[i].node == cell) return &block->boxes[i];
    return NULL;
}
static int doc_impl_GetCellRect(xui_document_renderer r, xui_doc_node_id cell, xui_doc_cell_hit_t* out)
{
    doc_node* node; doc_render_block* block; const doc_box* box; size_t index; int result;
    if (!r || !r->snapshot || !cell || !out || out->iSize != sizeof(*out)) return XUI_ERROR_INVALID_ARGUMENT;
    node = doc_index_get(r->snapshot->state->index, cell);
    if (!node || node->kind != XUI_DOC_CELL) return XUI_ERROR_NOT_FOUND;
    result = doc_render_refresh_resources(r); if (result != XUI_OK) return result;
    index = doc_render_find(r, cell); if (index == SIZE_MAX) return XUI_ERROR_NOT_FOUND;
    result = doc_render_materialize(r, index); if (result != XUI_OK) return result;
    block = doc_render_block_at_index(r, index);
    box = doc_render_cell_box(block, cell);
    return box ? doc_render_cell_hit(r, box, doc_render_height_before(r, index), out) : XUI_ERROR_NOT_FOUND;
}
/* A row covers the complete contents of each spanning cell, including nested
 * tables. Restrict both fragment and box walks to the enclosing outer cell's row. */
static void doc_render_node_ranges(const doc_render_block* block, doc_state* state,
    uint64_t id, size_t* first, size_t* end, doc_box_ranges* boxes)
{
    if (block->row_boxes) {
        uint64_t cell = 0;
        for (doc_node* node = doc_index_get(state->index, id); node && node->id != block->node;
             node = doc_index_get(state->index, node->parent))
            if (node->kind == XUI_DOC_CELL) cell = node->id;
        const doc_box* box = cell ? doc_render_cell_box(block, cell) : NULL;
        if (box) {
            double y = box->y + box->height * .5;
            doc_render_visible_ranges(block, y, y, first, end, boxes);
            return;
        }
    }
    *first = 0; *end = block->fragment_count;
    *boxes = (doc_box_ranges){.end = {block->box_count, 0}};
}
static int doc_render_node_descends(doc_state* state, uint64_t id, uint64_t ancestor)
{
    doc_node* node;
    for (node = doc_index_get(state->index, id); node;
         node = doc_index_get(state->index, node->parent)) {
        if (node->id == ancestor) return 1;
        if (!node->parent || node->parent == node->id) break;
    }
    return 0;
}
static void doc_render_rect_union(xui_doc_rect_t* out, double x, double y,
    double width, double height, int* found)
{
    double right = x + fmax(1, width), bottom = y + fmax(1, height);
    if (!*found) {
        *out = (xui_doc_rect_t){x, y, right - x, bottom - y}; *found = 1;
    } else {
        double left = fmin(out->x, x), top = fmin(out->y, y);
        right = fmax(out->x + out->width, right);
        bottom = fmax(out->y + out->height, bottom);
        *out = (xui_doc_rect_t){left, top, right - left, bottom - top};
    }
}
static int doc_render_object_fragment(xui_document_renderer r,
    size_t index, doc_render_block* b, uint64_t id, doc_fragment** covered)
{
    size_t i = 0, end;
    int result = doc_render_materialize_visible(r, index, b, 1);
    *covered = NULL;
    while (result == XUI_OK) {
        /* The last partial line can still move. Only search newly committed
         * fragments after extension, or the object's row in a full table. */
        if (b->partial) end = b->lines[b->line_count - 1].first;
        else {
            doc_box_ranges boxes;
            doc_render_node_ranges(b, r->snapshot->state, id, &i, &end, &boxes);
        }
        while (i < end) {
            doc_fragment* f = &b->fragments[i];
            if (f->run != UINT32_MAX) i = b->runs[f->run].end_fragment;
            else if (f->node == id) { *covered = f; return XUI_OK; }
            else i++;
        }
        if (!b->partial) break;
        result = doc_render_materialize_block(r, index, b, b->partial_bottom + 1, false);
    }
    return result;
}
static int doc_render_partial_through_text(xui_document_renderer r,
    size_t index, doc_render_block* b, const xui_doc_position_t* p,
    doc_fragment** covered);
static int doc_impl_GetNodeRect(xui_document_renderer r, xui_doc_node_id id, xui_doc_rect_t* out)
{
    doc_render_block* block; doc_state* state; doc_node* node; size_t index, i; double top;
    int found = 0, result;
    if (!r || !r->snapshot || !id || !out) return XUI_ERROR_INVALID_ARGUMENT;
    if (r->mode != XUI_DOC_VISUAL) return XUI_ERROR_UNSUPPORTED;
    state = r->snapshot->state;
    node = doc_index_get(state->index, id);
    if (!node) return XUI_ERROR_NOT_FOUND;
    result = doc_render_refresh_resources(r); if (result != XUI_OK) return result;
    if (id == DOC_ROOT) {
        xui_doc_rect_t size; int exact;
        result = doc_impl_GetSize(r, &size, &exact);
        if (result == XUI_OK) *out = (xui_doc_rect_t){0, 0, size.width, size.height};
        return result;
    }
    if (node->kind == XUI_DOC_QUOTE || node->kind == XUI_DOC_LIST ||
        node->kind == XUI_DOC_LIST_ITEM || node->kind == XUI_DOC_FOOTNOTE) {
        size_t first = SIZE_MAX, last = SIZE_MAX;
        for (i = 0; i < r->count; i++) {
            block = doc_render_block_at_index(r, i);
            if (block && doc_render_node_descends(state, block->node, id)) {
                if (first == SIZE_MAX) first = i;
                last = i;
            }
        }
        if (first == SIZE_MAX) return XUI_ERROR_NOT_FOUND;
        top = doc_render_height_before(r, first);
        block = doc_render_block_at_index(r, last);
        *out = (xui_doc_rect_t){0, top, r->width,
            fmax(1, doc_render_height_before(r, last) + block->height - top)};
        return XUI_OK;
    }
    index = doc_render_find(r, id); if (index == SIZE_MAX) return XUI_ERROR_NOT_FOUND;
    if (r->blocks[index].code_slice && r->blocks[index].node == id) {
        size_t last = index + r->blocks[index].slice_count;
        double width = r->width;
        top = doc_render_height_before(r, index);
        for (i = index; i < last; i++) if (r->blocks[i].width > width) width = r->blocks[i].width;
        *out = (xui_doc_rect_t){0, top, width, fmax(1, doc_render_height_before(r, last) - top)};
        return XUI_OK;
    }
    block = doc_render_block_at_index(r, index);
    if (block && !block->measured && (doc_selectable_object_kind(node->kind) ||
        node->kind == XUI_DOC_TEXT || node->kind == XUI_DOC_FOOTNOTE_REF)) {
        result = doc_render_materialize_visible(r, index, block, 1);
        if (result != XUI_OK) return result;
    }
    if (block && block->partial && (node->kind == XUI_DOC_TEXT ||
        node->kind == XUI_DOC_FOOTNOTE_REF)) {
        xui_doc_position_t tail = {0}; doc_fragment* covered = NULL;
        tail.iKind = XUI_DOC_POSITION_TEXT;
        tail.iNodeId = id; tail.iOffset = doc_seq_size(node->text);
        tail.iAffinity = XUI_DOC_AFTER;
        result = doc_render_partial_through_text(r, index, block, &tail,
            &covered);
        if (result != XUI_OK) return result;
        if (covered) {
            top = doc_render_height_before(r, index);
            for (i = 0; i < block->fragment_count; ) {
                size_t first, end, j;
                xui_doc_rect_t rect;
                doc_render_grapheme(block, i, &first, &end);
                rect = doc_render_grapheme_rect(block, first, end, top);
                if (rect.y + rect.height < top + block->partial_bottom - .001) {
                    for (j = first; j < end; j++) if (block->fragments[j].node == id) {
                        doc_render_rect_union(out, rect.x, rect.y, rect.width, rect.height, &found);
                        break;
                    }
                }
                i = end;
            }
            if (found) return XUI_OK;
        }
    }
    if (block && block->partial && doc_selectable_object_kind(node->kind)) {
        doc_fragment* covered = NULL;
        result = doc_render_object_fragment(r, index, block, id,
            &covered);
        if (result != XUI_OK) return result;
        if (covered) {
            top = doc_render_height_before(r, index);
            *out = (xui_doc_rect_t){covered->x, top + covered->y,
                fmax(1, covered->width), fmax(1, covered->height)};
            return XUI_OK;
        }
    }
    result = doc_render_materialize(r, index); if (result != XUI_OK) return result;
    block = doc_render_block_at_index(r, index); top = doc_render_height_before(r, index);
    if (block->node == id) {
        *out = (xui_doc_rect_t){0, top, fmax(r->width, block->width), fmax(1, block->height)};
        return XUI_OK;
    }
    doc_box_ranges boxes;
    size_t stop;
    doc_render_node_ranges(block, state, id, &i, &stop, &boxes);
    for (; i < stop; ) {
        size_t first, end, j;
        doc_render_grapheme(block, i, &first, &end);
        for (j = first; j < end; j++) {
            if (doc_render_node_descends(state, block->fragments[j].node, id)) {
                xui_doc_rect_t rect = doc_render_grapheme_rect(block, first, end, top);
                doc_render_rect_union(out, rect.x, rect.y, rect.width, rect.height, &found);
                break;
            }
        }
        i = end;
    }
    for (int k = 0; k < 2; k++) {
        for (i = boxes.first[k]; i < boxes.end[k]; i++) {
            const doc_box* box = &block->boxes[i];
            if (doc_render_node_descends(state, box->node, id))
                doc_render_rect_union(out, box->x, top + box->y,
                    box->width, box->height, &found);
        }
    }
    if (found) return XUI_OK;
    *out = (xui_doc_rect_t){0, top, fmax(r->width, block->width), fmax(1, block->height)};
    return XUI_OK;
}
static doc_fragment* doc_render_caret_fragment(xui_document_renderer r,
    doc_render_block* b, const xui_doc_position_t* p)
{
    size_t i = p->iKind == XUI_DOC_POSITION_GAP ? b->run_count : doc_render_run_start(b, p->iNodeId);
    size_t stop;
    doc_box_ranges boxes;
    for (; i < b->run_count; i++) {
        doc_render_run* run = &b->runs[i]; size_t low, high;
        doc_fragment* chosen;
        if (run->node != p->iNodeId) break;
        if (p->iOffset < run->base_offset ||
            p->iOffset - run->base_offset > run->bytes) continue;
        if (p->iAffinity == XUI_DOC_AFTER &&
            p->iOffset - run->base_offset == run->bytes &&
            i + 1 < b->run_count && b->runs[i + 1].node == p->iNodeId &&
            b->runs[i + 1].base_offset == p->iOffset) continue;
        low = run->first_fragment; high = run->end_fragment;
        while (low < high) {
            size_t middle = low + (high - low) / 2;
            r->stats.iCaretFragmentsExamined++;
            if (b->fragments[middle].end < p->iOffset) low = middle + 1;
            else high = middle;
        }
        if (low >= run->end_fragment) continue;
        chosen = &b->fragments[low]; r->stats.iCaretFragmentsExamined++;
        if (p->iOffset < chosen->start || p->iOffset > chosen->end) continue;
        if (p->iOffset == chosen->end && low + 1 < run->end_fragment &&
            b->fragments[low + 1].start == p->iOffset &&
            (p->iAffinity == XUI_DOC_AFTER || (b->fragments[low + 1].flags & DOC_TRAILING_LINE))) {
            chosen = &b->fragments[low + 1]; r->stats.iCaretFragmentsExamined++;
        }
        return chosen;
    }
    if (p->iKind == XUI_DOC_POSITION_TEXT) {
        doc_node* node = doc_index_get(r->snapshot->state->index,
            p->iNodeId);
        if (node && (node->kind == XUI_DOC_TEXT ||
            node->kind == XUI_DOC_FOOTNOTE_REF ||
            node->kind == XUI_DOC_CODE_BLOCK ||
            node->kind == XUI_DOC_FRONT_MATTER)) return NULL;
    }
    /* Empty structural fragments and inline objects do not have a text run. */
    doc_render_node_ranges(b, r->snapshot->state, p->iNodeId, &i, &stop, &boxes);
    for (; i < stop; i++) {
        doc_fragment* f = &b->fragments[i];
        r->stats.iCaretFragmentsExamined++;
        if (f->node == p->iNodeId && p->iOffset >= f->start && p->iOffset <= f->end)
            return f;
    }
    return NULL;
}
/* A text boundary is final once its fragment belongs to a committed line.
 * Keep extending the saved paragraph projection until that happens; a missing
 * next cut leaves the caller to finish the block by the ordinary path. */
static int doc_render_partial_through_text(xui_document_renderer r,
    size_t index, doc_render_block* b, const xui_doc_position_t* p,
    doc_fragment** covered)
{
    doc_node* node;
    int result;
    *covered = NULL;
    if (!b || !b->partial || p->iKind != XUI_DOC_POSITION_TEXT)
        return XUI_OK;
    node = doc_index_get(r->snapshot->state->index, p->iNodeId);
    if (!node || (node->kind != XUI_DOC_TEXT &&
        node->kind != XUI_DOC_FOOTNOTE_REF)) return XUI_OK;
    do {
        doc_fragment* chosen = doc_render_caret_fragment(r, b, p);
        double caret_bottom = chosen ? chosen->y + chosen->height : b->partial_bottom;
        if (chosen && p->iAffinity == XUI_DOC_AFTER &&
            (chosen->end == p->iOffset || (chosen->flags & DOC_GRAPHEME_MEMBER))) {
            xui_doc_rect_t caret = doc_render_grapheme_caret(r, b, chosen, p, 0);
            caret_bottom = caret.y + caret.height;
        }
        if (chosen && caret_bottom < b->partial_bottom - .001) {
            *covered = chosen;
            return XUI_OK;
        }
        result = doc_render_materialize_block(r, index, b, b->partial_bottom + 1, false);
        if (result != XUI_OK) return result;
    } while (b->partial);
    return XUI_OK;
}
static int doc_render_partial_through_range_end(xui_document_renderer r,
    size_t index, doc_render_block* b, const xui_doc_position_t* end,
    doc_fragment** covered)
{
    doc_node *parent, *child;
    uint64_t child_id;
    *covered = NULL;
    if (!b) return XUI_OK;
    if (b->line_partial) {
        uint64_t offset;
        int result;
        if ((end->iKind != XUI_DOC_POSITION_TEXT &&
            end->iKind != XUI_DOC_POSITION_SOURCE) ||
            end->iNodeId != b->node ||
            end->iOffset < b->text_start ||
            end->iOffset > b->text_end) return XUI_OK;
        offset = end->iOffset < b->text_end ? end->iOffset + 1 :
            end->iOffset;
        result = doc_render_cover_line(r, index, b, 0, offset);
        if (result != XUI_OK) return result;
        *covered = doc_render_caret_fragment(r, b, end);
        return XUI_OK;
    }
    if (!b->partial) return XUI_OK;
    if (end->iKind == XUI_DOC_POSITION_TEXT)
        return doc_render_partial_through_text(r, index, b, end, covered);
    if (end->iKind != XUI_DOC_POSITION_GAP || !end->iOffset ||
        end->iNodeId != b->node) return XUI_OK;
    parent = doc_index_get(r->snapshot->state->index, end->iNodeId);
    if (!parent || end->iOffset > doc_seq_size(parent->children))
        return XUI_OK;
    child_id = doc_seq_get_id(parent->children, end->iOffset - 1);
    child = doc_index_get(r->snapshot->state->index, child_id);
    if (!child) return XUI_OK;
    if (doc_selectable_object_kind(child->kind))
        return doc_render_object_fragment(r, index, b,
            child_id, covered);
    if (child->kind == XUI_DOC_TEXT || child->kind == XUI_DOC_FOOTNOTE_REF) {
        xui_doc_position_t tail = *end;
        tail.iKind = XUI_DOC_POSITION_TEXT;
        tail.iNodeId = child_id;
        tail.iOffset = doc_seq_size(child->text);
        tail.iAffinity = XUI_DOC_AFTER;
        return doc_render_partial_through_text(r, index, b,
            &tail, covered);
    }
    return XUI_OK;
}
static int doc_render_object_edge_caret(xui_document_renderer r, uint64_t id,
    int after, xui_doc_rect_t* out)
{
    size_t index = doc_render_find(r, id);
    doc_fragment* f;
    int result;
    if (index == SIZE_MAX) return XUI_ERROR_NOT_FOUND;
    result = doc_render_resolve_partial_before_index(r, index, 0, NULL);
    if (result != XUI_OK) return result;
    result = doc_render_object_fragment(r, index, doc_render_block_at_index(r, index), id, &f);
    if (result != XUI_OK) return result;
    if (!f) return XUI_ERROR_NOT_FOUND;
    *out = (xui_doc_rect_t){f->x + ((after != !!(f->bidi_level & 1)) ? f->width : 0),
        doc_render_height_before(r, index) + f->y, 1, f->height};
    return XUI_OK;
}
static int doc_impl_GetCaretRect(xui_document_renderer r, const xui_doc_position_t* p, xui_doc_rect_t* out)
{
    size_t index; doc_render_block* b; double top; int result; xui_doc_position_t clamped;
    if (!r || !r->snapshot || !p || !out) return XUI_ERROR_INVALID_ARGUMENT;
    result = doc_render_refresh_resources(r); if (result != XUI_OK) return result;
    { int order; result = doc_render_compare(r, p, p, &order); if (result != XUI_OK) return result; }
    if (p->iDocumentId != r->snapshot->identity || p->iRevision != r->snapshot->revision) return XUI_DOC_ERROR_STALE;
    if (!r->count) { *out = (xui_doc_rect_t){0, 0, 1, 20 * r->desc.fZoom}; return XUI_OK; }
    if (p->iKind == XUI_DOC_POSITION_SOURCE && r->mode == XUI_DOC_LIVE_MARKDOWN) {
        if (r->live_fallback || !r->live_rows) index = doc_render_source_at(r, p->iOffset);
        else if (r->live_rows && p->iOffset >= r->live_start && p->iOffset <= r->live_end)
            index = r->live_first + doc_render_live_row_at(r, p->iOffset);
        else index = SIZE_MAX;
        if (index != SIZE_MAX) {
            b = &r->blocks[index];
            if (b->source_line && p->iOffset >= b->source_start) {
                char crlf[2] = {0};
                if (p->iOffset <= b->source_end) goto located;
                if (p->iOffset == b->source_end + 1 && b->source_end + 1 < doc_seq_size(doc_render_source(r))) {
                    doc_seq_read(doc_render_source(r), b->source_end, crlf, 2);
                    if (crlf[0] == '\r' && crlf[1] == '\n') goto located;
                }
            }
        }
        /* Inactive source syntax projects to the nearest semantic position.
         * The owning View activates its caret before asking for geometry. */
        { xui_doc_position_t mapped; uint64_t base = p->iOffset; int mapping;
          if (r->input) { result = doc_render_live_input_to_base(r, p->iOffset, &base); if (result != XUI_OK) return result; }
          result = xuiDocumentSourceToPositionEx(r->snapshot, base, p->iAffinity, &mapped, &mapping);
          return result == XUI_OK ? doc_impl_GetCaretRect(r, &mapped, out) : result; }
    }
    if (p->iKind == XUI_DOC_POSITION_GAP) {
        doc_node* n = doc_index_get(r->snapshot->state->index, p->iNodeId);
        uint64_t count = doc_seq_size(n->children);
        if (p->iAffinity == XUI_DOC_BEFORE && p->iOffset && p->iOffset <= count) {
            doc_node* previous = doc_index_get(r->snapshot->state->index,
                doc_seq_get_id(n->children, p->iOffset - 1));
            size_t block_index = previous ? doc_render_find(r, previous->id) : SIZE_MAX;
            doc_render_block* previous_block = block_index == SIZE_MAX ? NULL : doc_render_block_at_index(r, block_index);
            if (previous && doc_selectable_object_kind(previous->kind) && previous_block && previous_block->visual_fragments) {
                result = doc_render_object_edge_caret(r, previous->id, 1, out);
                if (result != XUI_ERROR_NOT_FOUND) return result;
            }
        }
        if (count && !(p->iNodeId == DOC_ROOT && p->iOffset == count && doc_render_block_at_index(r, r->count - 1)->virtual_gap)) {
            int end = p->iOffset == count; xui_doc_position_t edge = *p;
            n = doc_index_get(r->snapshot->state->index, doc_seq_get_id(n->children, end ? count - 1 : p->iOffset));
            while (doc_seq_size(n->children)) n = doc_index_get(r->snapshot->state->index, doc_seq_get_id(n->children, end ? doc_seq_size(n->children) - 1 : 0));
            if (end && n->kind == XUI_DOC_HARD_BREAK) {
                doc_node* parent = doc_index_get(r->snapshot->state->index, n->parent);
                index = doc_render_find(r, n->id);
                if (!parent || index == SIZE_MAX) return XUI_ERROR_NOT_FOUND;
                clamped = edge; clamped.iNodeId = parent->id;
                clamped.iKind = XUI_DOC_POSITION_GAP;
                clamped.iOffset = doc_seq_size(parent->children);
                p = &clamped;
                goto located;
            }
            if (doc_selectable_object_kind(n->kind)) {
                result = doc_render_object_edge_caret(r, n->id, end, out);
                if (result != XUI_ERROR_NOT_FOUND) return result;
            }
            edge.iNodeId = n->id; edge.iKind = doc_text_kind(n->kind) ? XUI_DOC_POSITION_TEXT : XUI_DOC_POSITION_GAP;
            edge.iOffset = end ? doc_seq_size(n->text) : 0;
            return doc_impl_GetCaretRect(r, &edge, out);
        }
    }
    if (p->iKind == XUI_DOC_POSITION_SOURCE && r->mode == XUI_DOC_SOURCE_TEXT) {
        index = doc_render_source_at(r, p->iOffset);
    } else { index = doc_render_find_text(r, p->iNodeId, p->iOffset, p->iAffinity); if (index == SIZE_MAX) return XUI_ERROR_NOT_FOUND; }
located:
    result = doc_render_resolve_partial_before_index(r, index, 0, NULL);
    if (result != XUI_OK) return result;
    b = doc_render_block_at_index(r, index);
    if (b && !b->measured && (p->iKind == XUI_DOC_POSITION_TEXT ||
        p->iKind == XUI_DOC_POSITION_SOURCE)) {
        result = doc_render_materialize_visible(r, index, b, 1);
        if (result != XUI_OK) return result;
    }
    if (b && b->line_partial && (p->iKind == XUI_DOC_POSITION_TEXT ||
        p->iKind == XUI_DOC_POSITION_SOURCE)) {
        uint64_t offset = p->iOffset < b->text_end ? p->iOffset + 1 :
            p->iOffset;
        doc_fragment* chosen;
        result = doc_render_cover_line(r, index, b, 0, offset);
        if (result != XUI_OK) return result;
        chosen = doc_render_caret_fragment(r, b, p);
        if (chosen) {
            top = doc_render_height_before(r, index);
            *out = doc_render_grapheme_caret(r, b, chosen, p, top);
            return XUI_OK;
        }
    }
    if (b && b->partial) {
        doc_fragment* chosen = NULL;
        result = doc_render_partial_through_text(r, index, b, p, &chosen);
        if (result != XUI_OK) return result;
        if (chosen) {
            top = doc_render_height_before(r, index);
            *out = doc_render_grapheme_caret(r, b, chosen, p, top);
            return XUI_OK;
        }
    }
    result = doc_render_materialize(r, index); if (result != XUI_OK) return result;
    b = doc_render_block_at_index(r, index); top = doc_render_height_before(r, index);
    if (b->source_line && p->iOffset > b->source_end) { clamped = *p; clamped.iOffset = b->source_end; p = &clamped; }
    {
        doc_fragment* chosen = doc_render_caret_fragment(r, b, p);
        if (chosen) {
            *out = doc_render_grapheme_caret(r, b, chosen, p, top);
            return XUI_OK;
        }
    }
    return XUI_ERROR_NOT_FOUND;
}
/* Most visible edges are small and nonnegative after rounding bias. */
static inline double doc_render_snap(double edge)
{
    double biased = edge + .5;
    return biased >= 0 && biased <= INT32_MAX ? (int32_t)biased : floor(biased);
}
static xui_rect_t doc_render_rect(double x, double y, double w, double h)
{
    double left = doc_render_snap(x), top = doc_render_snap(y);
    return (xui_rect_t){(float)left, (float)top,
        (float)(doc_render_snap(x + w) - left), (float)(doc_render_snap(y + h) - top)};
}
static int doc_render_visible(xui_rect_t rect, xui_rect_t clip)
{
    return rect.fX <= clip.fX + clip.fW && rect.fX + rect.fW >= clip.fX && rect.fY <= clip.fY + clip.fH && rect.fY + rect.fH >= clip.fY;
}
static int doc_render_fragment_range(xui_document_renderer r, const doc_fragment* f,
    xui_doc_range_t* out)
{
    if (f->run == UINT32_MAX && (doc_selectable_object_kind(f->kind) ||
        f->kind == XUI_DOC_SOFT_BREAK || f->kind == XUI_DOC_HARD_BREAK)) {
        doc_node* object = doc_index_get(r->snapshot->state->index, f->node);
        if (!object) return XUI_DOC_ERROR_SCHEMA;
        uint64_t start, end;
        if (object->parent == DOC_ROOT && r->mode == XUI_DOC_LIVE_MARKDOWN) {
            /* LIVE root positions are source bytes, including for standalone
             * objects. A child index can point into an unrelated paragraph. */
            doc_node_source_range bounds;
            doc_node_source_range_get(r->snapshot->state, object, &bounds);
            int result = doc_render_live_base_to_input(r, bounds.syntax_start, &start);
            if (result == XUI_OK) result = doc_render_live_base_to_input(r, bounds.syntax_end, &end);
            if (result != XUI_OK) return result;
        } else {
            doc_node* parent = doc_index_get(r->snapshot->state->index, object->parent);
            start = parent ? doc_child_index(parent, f->node) : DOC_NONE;
            if (start == DOC_NONE) return XUI_DOC_ERROR_SCHEMA;
            end = start + 1;
        }
        doc_render_position(r, object->parent, start, &out->tAnchor);
        doc_render_position(r, object->parent, end, &out->tCaret);
    } else {
        doc_render_position(r, f->node, f->start, &out->tAnchor);
        doc_render_position(r, f->node, f->end, &out->tCaret);
    }
    out->tCaret.iAffinity = XUI_DOC_BEFORE;
    return XUI_OK;
}
/* Order and validate once per paint/query. A text leaf containing neither
 * endpoint is either wholly selected or wholly outside the range. */
typedef struct doc_render_selection {
    const xui_doc_position_t *start, *end;
    uint64_t node;
    int included, source;
} doc_render_selection;

static int doc_render_order_selection(xui_document_renderer r, const xui_doc_range_t* range,
    doc_render_selection* selection)
{
    int order, result;
    *selection = (doc_render_selection){0};
    if (!range) return XUI_OK;
    result = doc_render_compare(r, &range->tAnchor, &range->tCaret, &order);
    if (result != XUI_OK || !order) return result;
    selection->start = order < 0 ? &range->tAnchor : &range->tCaret;
    selection->end = order < 0 ? &range->tCaret : &range->tAnchor;
    selection->source = range->tAnchor.iKind == XUI_DOC_POSITION_SOURCE &&
        range->tCaret.iKind == XUI_DOC_POSITION_SOURCE;
    return XUI_OK;
}
static bool doc_render_live_text(xui_document_renderer r, const doc_fragment* f)
{
    return r->mode == XUI_DOC_LIVE_MARKDOWN && f->node != DOC_ROOT &&
        f->run != UINT32_MAX && doc_text_kind(f->kind);
}
static int doc_render_selected(xui_document_renderer r, const doc_fragment* f,
    doc_render_selection* selection)
{
    const xui_doc_position_t *a = selection->start, *b = selection->end;
    xui_doc_range_t fragment;
    int left, right;
    if (!a) return 0;
    if (selection->source && f->node == DOC_ROOT && f->kind == XUI_DOC_TEXT)
        return a->iOffset < f->end && b->iOffset > f->start;
    if (r->mode == XUI_DOC_VISUAL && f->run != UINT32_MAX && a->iKind != XUI_DOC_POSITION_SOURCE) {
        if (a->iNodeId == f->node || b->iNodeId == f->node)
            return (a->iNodeId != f->node || a->iOffset < f->end) &&
                (b->iNodeId != f->node || b->iOffset > f->start);
        if (a->iKind == XUI_DOC_POSITION_TEXT && a->iNodeId == b->iNodeId) return 0;
        if (selection->node != f->node) {
            doc_render_position(r, f->node, f->start, &fragment.tAnchor);
            selection->node = f->node;
            selection->included = doc_render_compare(r, a, &fragment.tAnchor, &left) == XUI_OK && left < 0 &&
                doc_render_compare(r, b, &fragment.tAnchor, &right) == XUI_OK && right > 0;
        }
        return selection->included;
    }
    if (doc_render_live_text(r, f)) {
        uint64_t start, end;
        /* Intersect the source coverage, not the caret positions: two
         * glyphs from one character reference can have the same caret offset. */
        if (doc_render_live_text_edge(r, f->node, f->start, XUI_DOC_AFTER, &start) != XUI_OK ||
            doc_render_live_text_edge(r, f->node, f->end, XUI_DOC_BEFORE, &end) != XUI_OK) return 0;
        if (selection->source) return a->iOffset < end && b->iOffset > start;
        doc_render_position(r, DOC_ROOT, start, &fragment.tAnchor);
        doc_render_position(r, DOC_ROOT, end, &fragment.tCaret);
        fragment.tCaret.iAffinity = XUI_DOC_BEFORE;
    } else if (doc_render_fragment_range(r, f, &fragment) != XUI_OK) return 0;
    return doc_render_compare(r, a, &fragment.tCaret, &left) == XUI_OK && left < 0 &&
        doc_render_compare(r, b, &fragment.tAnchor, &right) == XUI_OK && right > 0;
}
/* Resolve the same structural insertion carrier used by GetCaretRect. Row
 * membership comes from layout indices, never from overlapping glyph bounds. */
static int doc_render_line_position(xui_document_renderer r, const doc_render_block* block,
    const xui_doc_position_t* position, xui_doc_position_t* out)
{
    doc_state* state = r->snapshot->state; doc_node* node; uint64_t count;
    *out = *position;
    if (position->iKind == XUI_DOC_POSITION_SOURCE &&
        r->mode == XUI_DOC_LIVE_MARKDOWN && !block->source_line) {
        uint64_t base = position->iOffset; int mapping, result;
        if (r->input) {
            result = doc_render_live_input_to_base(r, base, &base);
            if (result != XUI_OK) return result;
        }
        return xuiDocumentSourceToPositionEx(r->snapshot, base, position->iAffinity, out, &mapping);
    }
    if (out->iKind != XUI_DOC_POSITION_GAP) return XUI_OK;
    node = doc_index_get(state->index, out->iNodeId);
    if (!node) return XUI_DOC_ERROR_STALE;
    count = doc_seq_size(node->children);
    if (out->iAffinity == XUI_DOC_BEFORE && out->iOffset &&
        out->iOffset <= count && block->visual_fragments) {
        doc_node* previous = doc_index_get(state->index,
            doc_seq_get_id(node->children, out->iOffset - 1));
        if (previous && doc_selectable_object_kind(previous->kind)) {
            out->iNodeId = previous->id; out->iOffset = 0;
            return XUI_OK;
        }
    }
    if (count && !(out->iNodeId == DOC_ROOT && out->iOffset == count && block->virtual_gap)) {
        int end = out->iOffset == count;
        node = doc_index_get(state->index,
            doc_seq_get_id(node->children, end ? count - 1 : out->iOffset));
        while (node && doc_seq_size(node->children))
            node = doc_index_get(state->index, doc_seq_get_id(node->children,
                end ? doc_seq_size(node->children) - 1 : 0));
        if (!node) return XUI_DOC_ERROR_STALE;
        if (end && node->kind == XUI_DOC_HARD_BREAK) {
            node = doc_index_get(state->index, node->parent);
            if (!node) return XUI_DOC_ERROR_STALE;
            out->iNodeId = node->id; out->iOffset = doc_seq_size(node->children);
        } else {
            out->iNodeId = node->id;
            out->iKind = doc_text_kind(node->kind) ? XUI_DOC_POSITION_TEXT : XUI_DOC_POSITION_GAP;
            out->iOffset = end ? doc_seq_size(node->text) : 0;
        }
    }
    return XUI_OK;
}
static int doc_render_horizontal_row_range(xui_document_renderer r,
    const doc_render_block* block, xui_doc_range_t* out)
{
    xui_doc_range_t range;
    uint64_t start = block->source_line ? block->source_start : block->text_start;
    uint64_t stop = block->source_line ? block->source_end : block->text_end;
    if (block->source_line && stop < doc_seq_size(doc_render_source(r))) {
        char bytes[2] = {0}; uint64_t remaining = doc_seq_size(doc_render_source(r)) - stop;
        int result = doc_seq_read(doc_render_source(r), stop, bytes, remaining > 1 ? 2 : 1);
        if (result != XUI_OK) return result;
        if (bytes[0] == '\r') stop += bytes[1] == '\n' ? 2 : 1;
        else if (bytes[0] == '\n') stop++;
    }
    doc_render_position(r, block->node, start, &range.tAnchor);
    doc_render_position(r, block->node, stop, &range.tCaret);
    range.tCaret.iAffinity = XUI_DOC_BEFORE;
    *out = range; return XUI_OK;
}
static int doc_render_caret_row(xui_document_renderer r, doc_render_block* block,
    const xui_doc_position_t* position, size_t* first, size_t* end)
{
    xui_doc_position_t carrier;
    doc_fragment* chosen;
    size_t head, tail, next;
    int empty, after, result = doc_render_line_position(r, block, position, &carrier);
    if (result != XUI_OK) return result;
    /* Match GetCaretRect for a source position inside CRLF. */
    if (block->source_line && carrier.iOffset > block->source_end) carrier.iOffset = block->source_end;
    chosen = doc_render_caret_fragment(r, block, &carrier);
    if (!chosen) return XUI_ERROR_NOT_FOUND;
    /* An extended ASCII line publishes its end once at the row head. */
    if (block->line_lazy) { *first = 0; *end = block->fragment_count; return XUI_OK; }
    doc_render_grapheme(block, (size_t)(chosen - block->fragments), &head, &tail);
    next = doc_render_caret_downstream(r, block, chosen, &carrier, head, tail, &empty, &after);
    if (next != SIZE_MAX) head = next;
    *end = head + block->fragments[head].line_remaining;
    if (*end <= head || *end > block->fragment_count) return XUI_ERROR_INVALID_STATE;
    *first = doc_render_row_first(block, head);
    return XUI_OK;
}
/* A table row may contain several visual lines. Walk those lines first,
 * then cross the current cell's border at the remembered horizontal goal. */
int doc_render_vertical_move(xui_document_renderer r, double x, double y,
    int down, xui_doc_position_t* position)
{
    size_t index = doc_render_block_at(r, y), first, end;
    doc_render_block* b = r->mode == XUI_DOC_VISUAL ? doc_render_block_at_index(r, index) : NULL;
    if (!b || !b->row_boxes) {
        double target = doc_render_adjacent_y(r, index, y, down);
        if (target < 0) return XUI_ERROR_NOT_FOUND;
        return target == y ? XUI_OK : xuiDocumentRendererHitTest(r, x, target, position);
    }
    int result = doc_render_caret_row(r, b, position, &first, &end);
    if (result != XUI_OK) return result;
    doc_state* state = r->snapshot->state;
    doc_node* cell = doc_render_cell_ancestor(state, b->fragments[first].node);
    if (!cell) return XUI_ERROR_NOT_FOUND;
    double top = doc_render_height_before(r, index);
    if (down ? end < b->fragment_count : first > 0) {
        size_t at = down ? end : first - 1;
        doc_node* other = doc_render_cell_ancestor(state, b->fragments[at].node);
        if (other == cell) {
            first = down ? at : doc_render_row_first(b, at);
            end = at + b->fragments[at].line_remaining;
            size_t best = doc_render_first_at_x(b, first, end, x, 1, &r->stats.iHitFragmentsExamined);
            return doc_render_hit_position(r, b, cell->id, best, x, top, position);
        }
        /* Entering a nested table requires the physical column under x. */
        if (other && doc_render_node_descends(state, other->id, cell->id)) return XUI_ERROR_NOT_FOUND;
    }
    const doc_box* box = doc_render_cell_box(b, cell->id);
    if (!box || box->table != b->node) return XUI_ERROR_NOT_FOUND;
    y = top + box->y + (down ? box->height + .001 : -.001);
    if (y < 0 || y >= doc_render_height_before(r, r->count)) return XUI_OK;
    /* Before sizing, the view lays out at unit width. Its text padding
     * exceeds the cell width, so follow the leading column of a span. */
    x = r->width <= 1 ? box->x : fmax(box->x, fmin(x, nextafter(box->x + box->width, box->x)));
    return xuiDocumentRendererHitTest(r, x, y, position);
}
int doc_render_visual_move(xui_document_renderer r, const xui_doc_position_t* p,
    int right, xui_doc_position_t* out, int* logical_right)
{
    xui_doc_rect_t caret;
    doc_render_block* block;
    const doc_fragment* edge;
    size_t index, first, end, at;
    double top;
    int result, left;
    if (!out || !logical_right) return XUI_ERROR_INVALID_ARGUMENT;
    *logical_right = right;
    result = doc_impl_GetCaretRect(r, p, &caret);
    if (result != XUI_OK) return result;
    index = doc_render_block_at(r, caret.y + caret.height * .5);
    block = doc_render_block_at_index(r, index);
    if (!block || !block->visual_fragments) return XUI_ERROR_NOT_FOUND;
    top = doc_render_height_before(r, index);
    result = doc_render_caret_row(r, block, p, &first, &end);
    if (result != XUI_OK) return result;
    /* Visual order keeps each grapheme contiguous and internally logical. */
    at = doc_render_first_at_x(block, first, end, caret.x, 0, NULL);
    for (;;) {
        size_t head, tail, logical = doc_render_visual_index(block, at);
        xui_doc_rect_t rect;
        doc_render_grapheme(block, logical, &head, &tail);
        rect = doc_render_grapheme_rect(block, head, tail, top);
        if (rect.width > 0 && (right ? rect.x + rect.width - caret.x : caret.x - rect.x) > .001) {
            double inset = fmin(.0001, rect.width * .25);
            return doc_impl_HitTest(r, right ? rect.x + rect.width - inset : rect.x + inset,
                rect.y + rect.height * .5, out);
        }
        at -= logical - head;
        if (right) {
            at += tail - head;
            if (at >= end) break;
        } else if (at == first) break;
        else at--;
    }
    /* Cross a wrap in reading order. Leave cell and block transitions to
     * the editor's logical movement. */
    *logical_right = right != !!(block->fragments[first].bidi_base & 1);
    if (*logical_right ? end == block->fragment_count : !first) return XUI_ERROR_NOT_FOUND;
    at = *logical_right ? end : first - 1;
    edge = &block->fragments[at];
    if (block->box_count && block->boxes[block->box_count - 1].table) {
        doc_state* s = r->snapshot->state;
        doc_node* node = doc_render_cell_ancestor(s, block->fragments[first].node);
        if (node && !doc_render_node_descends(s, edge->node, node->id)) return XUI_ERROR_NOT_FOUND;
    }
    left = *logical_right != !!(edge->bidi_base & 1);
    at = left ? doc_render_row_first(block, at) : at + edge->line_remaining - 1;
    edge = &block->fragments[doc_render_visual_index(block, at)];
    return doc_impl_HitTest(r, left ? edge->x : edge->x + edge->width,
        top + edge->y + edge->height * .5, out);
}
static int doc_impl_GetLineRange(xui_document_renderer r,
    const xui_doc_position_t* position, xui_doc_range_t* out)
{
    xui_doc_rect_t caret; xui_doc_range_t range, fragment;
    doc_render_block* block;
    size_t index, first, end; int result;
    if (!r || !r->snapshot || !position || !out) return XUI_ERROR_INVALID_ARGUMENT;
    result = doc_render_refresh_resources(r); if (result != XUI_OK) return result;
    { int order; result = doc_render_compare(r, position, position, &order); if (result != XUI_OK) return result; }
    if (position->iDocumentId != r->snapshot->identity || position->iRevision != r->snapshot->revision)
        return XUI_DOC_ERROR_STALE;
    /* Unwrapped row bounds do not require the caret's X. In particular an
     * EOF/middle query must not shape a multi-megabyte horizontal suffix. */
    index = SIZE_MAX;
    if (position->iKind == XUI_DOC_POSITION_SOURCE) {
        if (r->mode == XUI_DOC_SOURCE_TEXT || r->live_fallback ||
            (r->mode == XUI_DOC_LIVE_MARKDOWN && !r->live_rows))
            index = doc_render_source_at(r, position->iOffset);
        else if (r->mode == XUI_DOC_LIVE_MARKDOWN && r->live_rows &&
            position->iOffset >= r->live_start && (position->iOffset < r->live_end ||
            (position->iOffset == r->live_end && r->live_end == doc_seq_size(doc_render_source(r)))))
            index = r->live_first + doc_render_live_row_at(r, position->iOffset);
    } else if (position->iKind == XUI_DOC_POSITION_TEXT)
        index = doc_render_find_text(r, position->iNodeId, position->iOffset, position->iAffinity);
    block = index == SIZE_MAX ? NULL : doc_render_block_at_index(r, index);
    if (block && (block->source_line || block->line_lazy))
        return doc_render_horizontal_row_range(r, block, out);
    result = doc_impl_GetCaretRect(r, position, &caret);
    if (result != XUI_OK) return result;
    if (!r->count) { range.tAnchor = range.tCaret = *position; *out = range; return XUI_OK; }
    index = doc_render_block_at(r, caret.y + caret.height * .5);
    block = doc_render_block_at_index(r, index);
    if (!block) return XUI_ERROR_NOT_FOUND;
    /* These rows never soft-wrap. Their logical bounds are already known,
     * including a horizontally unshaped suffix of arbitrarily large size. */
    if (block->source_line || block->line_lazy) {
        return doc_render_horizontal_row_range(r, block, out);
    }
    result = doc_render_caret_row(r, block, position, &first, &end);
    if (result != XUI_OK) return result;
    result = doc_render_fragment_range(r, &block->fragments[first], &range);
    if (result == XUI_OK) result = doc_render_fragment_range(r, &block->fragments[end - 1], &fragment);
    if (result != XUI_OK) return result;
    range.tCaret = fragment.tCaret;
    *out = range; return XUI_OK;
}
static int doc_render_grapheme_selected(xui_document_renderer r,
    const doc_render_block* block, size_t first, size_t end,
    doc_render_selection* selection)
{
    size_t i;
    /* A source row keeps the cluster contiguous even in visual RTL order. */
    if (block->source_line && selection->source)
        return selection->start->iOffset < block->fragments[end - 1].end &&
            selection->end->iOffset > block->fragments[first].start;
    for (i = first; i < end; i++)
        if (doc_render_selected(r, &block->fragments[i], selection)) return 1;
    return 0;
}
static int doc_render_range_emit(doc_query_rows* rows, const xui_doc_rect_t* rect)
{
    xui_doc_rect_t* entry = doc_query_rows_next(rows, sizeof(*entry));
    if (entry) *entry = *rect;
    return rows->status;
}
static size_t doc_render_range_descendant(xui_document_renderer r,
    uint64_t id, int last)
{
    doc_node* node = doc_index_get(r->snapshot->state->index, id);
    size_t index = doc_render_find(r, id);
    uint64_t count, i;
    if (index != SIZE_MAX) {
        doc_render_block* block = &r->blocks[index];
        if (last && block->admonition_title && block->node == id && node) {
            count = doc_seq_size(node->children);
            for (i = count; i > 0; i--) {
                uint64_t child = doc_seq_get_id(node->children, i - 1);
                size_t descendant = doc_render_range_descendant(r, child, 1);
                if (descendant != SIZE_MAX) return descendant;
            }
        }
        return last && block->code_slice && block->node == id ?
            index + block->slice_count - 1 : index;
    }
    if (!node) return SIZE_MAX;
    count = doc_seq_size(node->children);
    for (i = 0; i < count; i++) {
        uint64_t child = doc_seq_get_id(node->children, last ? count - 1 - i : i);
        index = doc_render_range_descendant(r, child, last);
        if (index != SIZE_MAX) return index;
    }
    return SIZE_MAX;
}
static size_t doc_render_range_bound(xui_document_renderer r,
    const xui_doc_position_t* position, int first)
{
    doc_node* node;
    uint64_t count, child;
    if (position->iKind != XUI_DOC_POSITION_GAP)
        return doc_render_find_text(r, position->iNodeId,
            position->iOffset, position->iAffinity);
    node = doc_index_get(r->snapshot->state->index, position->iNodeId);
    if (!node) return SIZE_MAX;
    count = doc_seq_size(node->children);
    if (count && (first ? position->iOffset < count : position->iOffset > 0)) {
        child = doc_seq_get_id(node->children,
            first ? position->iOffset : position->iOffset - 1);
        return doc_render_range_descendant(r, child, !first);
    }
    return doc_render_find(r, position->iNodeId);
}
int doc_render_position_may_bidi(xui_document_renderer r, const xui_doc_position_t* p)
{
    size_t index;
    doc_render_block* block;
    if (p->iKind == XUI_DOC_POSITION_SOURCE) {
        if (r->mode == XUI_DOC_SOURCE_TEXT || r->live_fallback) index = doc_render_source_at(r, p->iOffset);
        else if (r->mode == XUI_DOC_LIVE_MARKDOWN && r->live_rows &&
            p->iOffset >= r->live_start && p->iOffset <= r->live_end)
            index = r->live_first + doc_render_live_row_at(r, p->iOffset);
        else return 1;
    } else index = doc_render_range_bound(r, p, p->iAffinity != XUI_DOC_BEFORE);
    if (index == SIZE_MAX) return 1;
    block = doc_render_block_at_index(r, index);
    if (!block) return 1;
    if (block->visual_fragments) return 1;
    /* An ASCII horizontal prefix already certifies that the unseen suffix
     * cannot contain directional controls. Do not materialize its far end
     * merely to collapse a selection towards the visible start. */
    return !block->measured && !block->line_lazy && !block->virtual_gap;
}
int doc_render_visual_order(xui_document_renderer r, const xui_doc_position_t* anchor,
    const xui_doc_position_t* caret, int* order)
{
    xui_doc_rect_t a, b;
    int result, visual;
    if (!doc_render_position_may_bidi(r, anchor) && !doc_render_position_may_bidi(r, caret))
        return XUI_OK;
    result = xuiDocumentRendererGetCaretRect(r, anchor, &a);
    if (result == XUI_OK) result = xuiDocumentRendererGetCaretRect(r, caret, &b);
    if (result != XUI_OK) return result;
    visual = (a.x > b.x) - (a.x < b.x);
    if (visual == *order) return XUI_OK;
    /* Script shifts and mixed font sizes can give one row disjoint caret
     * rectangles. Across rows or blocks keep the logical selection order. */
    if (fabs(a.y - b.y) >= .001) {
        size_t index = doc_render_block_at(r, a.y + a.height * .5), first, end_a, end_b;
        doc_render_block* block;
        if (index != doc_render_block_at(r, b.y + b.height * .5)) return XUI_OK;
        block = doc_render_block_at_index(r, index);
        if (!block || doc_render_caret_row(r, block, anchor, &first, &end_a) != XUI_OK ||
            doc_render_caret_row(r, block, caret, &first, &end_b) != XUI_OK || end_a != end_b)
            return XUI_OK;
    }
    *order = visual;
    return XUI_OK;
}
/* The bounds can also be used for drawing. Only a resolved visual text
 * range guarantees that all text in the intervening blocks is selected. */
static bool doc_render_selection_bounds(xui_document_renderer r, const doc_render_selection* s,
    size_t* first, size_t* last)
{
    const xui_doc_position_t *start = s->start, *end = s->end;
    if (r->mode == XUI_DOC_LIVE_MARKDOWN && s->source) {
        /* Lists, quotes and sliced code can share a source interval. */
        size_t i = doc_render_source_at(r, start->iOffset);
        while (i && !r->blocks[i - 1].source_line &&
            r->blocks[i - 1].source_start == r->blocks[i].source_start) i--;
        *first = i;
        *last = doc_render_source_at(r, end->iOffset - 1);
    } else if (r->mode == XUI_DOC_SOURCE_TEXT && s->source) {
        *first = doc_render_source_at(r, start->iOffset);
        *last = doc_render_source_at(r, end->iOffset);
    } else if (start->iKind != XUI_DOC_POSITION_SOURCE &&
        end->iKind != XUI_DOC_POSITION_SOURCE) {
        size_t a = doc_render_range_bound(r, start, 1);
        size_t b = a != SIZE_MAX && start->iKind == XUI_DOC_POSITION_TEXT &&
            start->iNodeId == end->iNodeId && !r->blocks[a].code_slice ?
            a : doc_render_range_bound(r, end, 0);
        if (a != SIZE_MAX && b != SIZE_MAX && a <= b) {
            *first = a; *last = b;
            return r->mode == XUI_DOC_VISUAL && start->iKind == XUI_DOC_POSITION_TEXT &&
                end->iKind == XUI_DOC_POSITION_TEXT;
        }
    }
    return false;
}
/* A logical selection is contiguous before bidi reordering. Keep the
 * entire boundary row when its visual order may differ, and the entire
 * boundary grapheme otherwise. Only inactive LIVE blocks project source
 * tokens to glyphs. Active rows have the same offsets as SOURCE. */
static size_t doc_render_range_edge(xui_document_renderer r, doc_render_block* block,
    const xui_doc_position_t* p, int first, doc_fragment* known)
{
    size_t at, head, tail;
    if (p->iKind == XUI_DOC_POSITION_GAP ||
        (r->mode == XUI_DOC_LIVE_MARKDOWN && !block->source_line))
        return first ? 0 : block->fragment_count;
    if (!known) known = doc_render_caret_fragment(r, block, p);
    if (!known || known->run == UINT32_MAX) return first ? 0 : block->fragment_count;
    at = (size_t)(known - block->fragments);
    if (block->visual_fragments)
        return first ? doc_render_row_first(block, at) : at + known->line_remaining;
    doc_render_grapheme(block, at, &head, &tail);
    return first ? head : tail;
}

static int doc_impl_GetRangeRects(xui_document_renderer r,
    const xui_doc_range_t* range, doc_query_rows* rows)
{
    doc_render_selection selection;
    const xui_doc_position_t *start, *end;
    xui_doc_rect_t pending = {0};
    size_t first = 0, last, block_index, pending_block = SIZE_MAX;
    int result, has_pending = 0;
    if (!r->snapshot || !range) return XUI_ERROR_INVALID_ARGUMENT;
    result = doc_render_refresh_resources(r); if (result != XUI_OK) return result;
    result = doc_render_order_selection(r, range, &selection);
    if (result != XUI_OK || !selection.start || !r->count) return result;
    start = selection.start; end = selection.end;
    last = r->count - 1;
    if (last) doc_render_selection_bounds(r, &selection, &first, &last);
    if (r->mode == XUI_DOC_LIVE_MARKDOWN && selection.source) {
        /* Eviction drops glyphs but keeps exact heights. Resume at the first
         * uncertain visual block. Variable source rows settle separately. */
        for (size_t i = r->live_height_prefix; i < first && r->live_rows; i++) {
            if (r->blocks[i].source_line) { i = r->live_first + r->live_rows - 1; continue; }
            if (r->blocks[i].measured) continue;
            result = doc_render_materialize_block(r, i, &r->blocks[i], 1, true);
            if (result != XUI_OK) return result;
        }
    }
    if (first) {
        result = doc_render_resolve_partial_before_index(r, first, 0, NULL);
        if (result != XUI_OK) return result;
        if (selection.source && r->live_rows && first > r->live_height_prefix)
            r->live_height_prefix = first;
    }
    for (block_index = first; block_index <= last; block_index++) {
        doc_render_block* block = doc_render_block_at_index(r, block_index);
        doc_fragment* covered = NULL;
        double top; size_t i, stop;
        if (block_index == last && block && !block->measured &&
            ((end->iKind == XUI_DOC_POSITION_TEXT &&
                doc_render_find_text(r, end->iNodeId, end->iOffset,
                    end->iAffinity) == block_index) ||
             (end->iKind == XUI_DOC_POSITION_SOURCE &&
                block->source_line &&
                end->iOffset >= block->source_start &&
                end->iOffset <= block->source_end) ||
             (end->iKind == XUI_DOC_POSITION_GAP &&
                end->iNodeId == block->node))) {
            result = doc_render_materialize_visible(r, block_index, block, 1);
            if (result != XUI_OK) return result;
        }
        if (block_index == last)
            result = doc_render_partial_through_range_end(r, block_index,
                block, end, &covered);
        else result = XUI_OK;
        if (result != XUI_OK) return result;
        if (!covered) {
            result = doc_render_materialize(r, block_index);
            if (result != XUI_OK) return result;
        }
        block = doc_render_block_at_index(r, block_index);
        top = doc_render_height_before(r, block_index);
        i = block_index == first ? doc_render_range_edge(r, block, start, 1, NULL) : 0;
        stop = block_index == last ? doc_render_range_edge(r, block, end, 0, covered) :
            block->fragment_count;
        while (i < stop) {
            size_t cluster_first, cluster_end;
            xui_doc_rect_t next;
            int selected;
            doc_render_grapheme(block, doc_render_visual_index(block, i),
                &cluster_first, &cluster_end);
            next = doc_render_grapheme_rect(block, cluster_first, cluster_end, top);
            i += cluster_end - cluster_first;
            /* Invisible source controls create no physical gap. Keep a
             * neighbouring visual selection connected across those units. */
            if (next.width <= 0 || next.height <= 0) continue;
            selected = doc_render_grapheme_selected(r, block, cluster_first,
                cluster_end, &selection);
            if (selected && has_pending && pending_block == block_index &&
                fabs(pending.y - next.y) < .001 &&
                fabs(pending.height - next.height) < .001 &&
                next.x >= pending.x - .001 &&
                next.x <= pending.x + pending.width + .001) {
                double right = fmax(pending.x + pending.width, next.x + next.width);
                pending.width = right - pending.x;
            } else {
                if (has_pending) {
                    result = doc_render_range_emit(rows, &pending);
                    if (result != XUI_OK) return result;
                }
                has_pending = selected;
                if (selected) { pending = next; pending_block = block_index; }
            }
        }
    }
    return has_pending ? doc_render_range_emit(rows, &pending) : XUI_OK;
}
typedef struct doc_render_find_cursor {
    uint64_t node, end, index;
    doc_render_selection match;
} doc_render_find_cursor;

static uint64_t doc_render_find_hit(xui_document_renderer r, const doc_fragment* fragment,
    doc_render_find_cursor* cursor)
{
    uint64_t low = 0, high = r->find_count;
    if (!fragment->end) return DOC_NONE;
    bool projected = doc_render_live_text(r, fragment);
    /* Consecutive text fragments share the same lower bound until a match
     * ends in this leaf. Seek again after a jump or a LIVE source mapping. */
    if (cursor->node == fragment->node && cursor->end == fragment->start) {
        low = cursor->index;
        while (low < high && r->find_matches[low].tCaret.iNodeId == fragment->node &&
            r->find_matches[low].tCaret.iOffset <= fragment->start) low++;
    } else {
        xui_doc_position_t start; int order;
        if (projected) {
            /* Every glyph from an expanded entity can match the same source bytes. */
            start.iKind = XUI_DOC_POSITION_SOURCE;
            if (doc_render_live_text_edge(r, fragment->node, fragment->start,
                    XUI_DOC_AFTER, &start.iOffset) != XUI_OK) return DOC_NONE;
        } else doc_render_position(r, fragment->node, fragment->start, &start);
        while (low < high) {
            uint64_t mid = low + (high - low) / 2;
            const xui_doc_position_t* end = &r->find_matches[mid].tCaret;
            if (start.iKind == XUI_DOC_POSITION_SOURCE || end->iNodeId == start.iNodeId) order = end->iOffset > start.iOffset;
            else if (doc_render_compare(r, end, &start, &order) != XUI_OK) return DOC_NONE;
            if (order <= 0) low = mid + 1; else high = mid;
        }
    }
    cursor->node = fragment->run != UINT32_MAX && !projected ? fragment->node : 0;
    cursor->end = fragment->end;
    if (low < r->find_count && (cursor->index != low || !cursor->match.start)) {
        const xui_doc_range_t* hit = &r->find_matches[low];
        /* These matches came from this snapshot. Within a leaf the offsets
         * establish the order without validating both positions again. */
        if (hit->tAnchor.iNodeId == hit->tCaret.iNodeId && hit->tAnchor.iOffset < hit->tCaret.iOffset)
            cursor->match = (doc_render_selection){.start = &hit->tAnchor, .end = &hit->tCaret,
                .source = hit->tAnchor.iKind == XUI_DOC_POSITION_SOURCE};
        else (void)doc_render_order_selection(r, hit, &cursor->match);
    }
    cursor->index = low;
    if (low == r->find_count || !cursor->match.start) return DOC_NONE;
    if (projected) {
        uint64_t end;
        return doc_render_live_text_edge(r, fragment->node, fragment->end, XUI_DOC_BEFORE, &end) == XUI_OK &&
            cursor->match.start->iOffset < end ? low : DOC_NONE;
    }
    return doc_render_selected(r, fragment, &cursor->match) ? low : DOC_NONE;
}
static int doc_render_cell_selected(const xui_document_renderer r, const doc_box* box)
{
    return box->kind == XUI_DOC_CELL && box->table == r->table_selection.iTableId &&
        box->row >= r->table_selection.iRow && box->column >= r->table_selection.iColumn &&
        box->row - r->table_selection.iRow < r->table_selection.iRows &&
        box->column - r->table_selection.iColumn < r->table_selection.iColumns;
}
static int doc_render_quote_rails(xui_document_renderer r, doc_render_block* block,
    xui_draw_context draw, double ox, double top, xui_rect_t clip)
{
    uint64_t id = block->node;
    double indent = block->indent, step = r->desc.fIndent * r->desc.fZoom;
    if (!(r->desc.iQuoteBorderColor)) return XUI_OK;
    while (id && id != DOC_ROOT) {
        doc_node* node = doc_index_get(r->snapshot->state->index, id);
        if (!node) break;
        if (node->kind == XUI_DOC_QUOTE) {
            xui_rect_t rect = doc_render_rect(ox + fmax(0, indent - step) + 3,
                top, 2, block->height);
            if (doc_render_visible(rect, clip)) {
                int result = xuiInternalDrawRectFill(draw, rect,
                    r->desc.iQuoteBorderColor);
                if (result != XUI_OK) return result;
            }
        }
        if (node->kind == XUI_DOC_QUOTE || node->kind == XUI_DOC_LIST_ITEM)
            indent = fmax(0, indent - step);
        id = node->parent;
    }
    return XUI_OK;
}
uint32_t doc_render_text_foreground(const xui_document_renderer r,
    const xui_doc_attributes_t* attrs)
{
    if (doc_text_color_set(attrs)) return attrs->iTextColor;
    if (attrs->iFlags & XUI_DOC_TEXT_COLOR_CURRENT) return r->desc.iTextColor;
    return attrs->iMarks & XUI_DOC_LINK ? r->desc.iLinkColor : r->desc.iTextColor;
}
static uint32_t doc_render_text_background(xui_document_renderer r, const xui_doc_attributes_t* attrs)
{
    if (attrs->iFlags & XUI_DOC_BACKGROUND_COLOR_CURRENT) return doc_render_text_foreground(r, attrs);
    if (doc_background_color_set(attrs)) return attrs->iBackgroundColor;
    return attrs->iMarks & XUI_DOC_HIGHLIGHT ? r->desc.iHighlightColor : 0;
}
static void doc_render_finish_text(bool* pending)
{
    if (*pending) { xuiInternalXgeFinishTextBatch(); *pending = false; }
}
static int doc_render_decoration_line(xui_draw_context draw, const xui_font_metrics_t* metrics,
    double left, double right, double baseline, double height,
    uint32_t color, int strike)
{
    double thickness = strike ? metrics->fStrikeThickness : metrics->fUnderlineThickness;
    double offset = strike ? metrics->fStrikePosition : metrics->fUnderlinePosition;
    if (right <= left) return XUI_OK;
    if (!isfinite(thickness) || thickness <= 0 || !isfinite(offset)) {
        thickness = 1;
        offset = strike ? -height * .28 : fmax(1, height * .08);
    }
    return xuiInternalDrawLine(draw, (float)left, (float)(baseline + offset),
        (float)right, (float)(baseline + offset), (float)thickness, color);
}
static int doc_render_run_decorations(bool* pending,
    const doc_render_run* run, xui_draw_context draw, xui_rect_t rect,
    uint32_t color)
{
    xui_font_metrics_t metrics = {0}; int result = XUI_OK;
    uint32_t marks = run->attrs.iMarks;
    double baseline = rect.fY + (run->shape.fAscent > 0 ? run->shape.fAscent : rect.fH * .8);
    if (!(marks & DOC_DECORATION_MARKS)) return XUI_OK;
    doc_render_finish_text(pending);
    if (xuiInternalXgeFontGetMetrics(run->font, &metrics) != XUI_OK)
        memset(&metrics, 0, sizeof(metrics));
    if (marks & (XUI_DOC_UNDERLINE | XUI_DOC_LINK))
        result = doc_render_decoration_line(draw, &metrics, rect.fX,
            rect.fX + rect.fW, baseline, rect.fH, color, 0);
    if (result == XUI_OK && (marks & XUI_DOC_STRIKE))
        result = doc_render_decoration_line(draw, &metrics, rect.fX,
            rect.fX + rect.fW, baseline, rect.fH, color, 1);
    return result;
}
typedef struct doc_decoration_segment {
    double left, right;
    uint32_t color;
    int active;
} doc_decoration_segment;
static int doc_render_decoration_extend(xui_draw_context draw, const xui_font_metrics_t* metrics,
    doc_decoration_segment* segment, double left, double right,
    double baseline, double height, uint32_t color, int strike)
{
    int result = XUI_OK;
    if (right <= left) return XUI_OK;
    if (segment->active && (segment->color != color || left > segment->right + .001 ||
        right < segment->left - .001)) {
        result = doc_render_decoration_line(draw, metrics, segment->left,
            segment->right, baseline, height, segment->color, strike);
        segment->active = 0;
    }
    if (result != XUI_OK) return result;
    if (!segment->active) *segment = (doc_decoration_segment){left, right, color, 1};
    else {
        segment->left = fmin(segment->left, left);
        segment->right = fmax(segment->right, right);
    }
    return XUI_OK;
}
static size_t doc_render_paint_run_end(const doc_render_block* block,
    size_t limit, size_t first)
{
    size_t end = block->runs[doc_fragment_paint_run(&block->fragments[first])].end_fragment;
    return end < limit ? end : limit;
}
static int doc_render_group_decorations(xui_document_renderer r,
    const doc_render_block* block, const doc_render_paint_group* group, size_t limit,
    xui_draw_context draw, double ox, double top)
{
    xui_font_metrics_t metrics = {0};
    doc_decoration_segment segments[2] = {{0}};
    const doc_fragment* first;
    double baseline;
    size_t i = group->first_fragment; int result = XUI_OK, type;
    first = &block->fragments[group->origin_fragment];
    r->stats.iDrawFragmentsExamined++;
    baseline = doc_render_snap(top + first->y) + group->ascent;
    if (xuiInternalXgeFontGetMetrics(group->font, &metrics) != XUI_OK)
        memset(&metrics, 0, sizeof(metrics));
    while (i < limit) {
        size_t end = doc_render_paint_run_end(block, limit, i), head, tail;
        const doc_fragment *a = &block->fragments[i], *z = &block->fragments[end - 1];
        const doc_render_run* run = &block->runs[doc_fragment_paint_run(a)];
        uint32_t marks = run->attrs.iMarks, color = doc_render_text_foreground(r, &run->attrs);
        xui_doc_rect_t left, right;
        r->stats.iDrawFragmentsExamined += end - i > 1 ? 2 : 1;
        if ((marks & DOC_DECORATION_MARKS) &&
            (a->kind == XUI_DOC_SOFT_BREAK || z->end > a->start)) {
            doc_render_grapheme(block, i, &head, &tail);
            r->stats.iDrawFragmentsExamined += doc_render_grapheme_visits(block, head, tail);
            left = doc_render_grapheme_rect(block, head, tail, top);
            doc_render_grapheme(block, end - 1, &head, &tail);
            r->stats.iDrawFragmentsExamined += doc_render_grapheme_visits(block, head, tail);
            right = doc_render_grapheme_rect(block, head, tail, top);
            for (type = 0; type < 2; type++) {
                if (!(marks & (type ? XUI_DOC_STRIKE : XUI_DOC_UNDERLINE | XUI_DOC_LINK))) continue;
                result = doc_render_decoration_extend(draw, &metrics, &segments[type],
                    doc_render_snap(ox + fmin(left.x, right.x)),
                    doc_render_snap(ox + fmax(left.x + left.width, right.x + right.width)),
                    baseline, group->line_height, color, type);
                if (result != XUI_OK) return result;
            }
        }
        i = end;
    }
    for (type = 0; type < 2; type++) if (segments[type].active) {
        result = doc_render_decoration_line(draw, &metrics,
            segments[type].left, segments[type].right, baseline,
            group->line_height, segments[type].color, type);
        if (result != XUI_OK) return result;
    }
    return XUI_OK;
}
static int doc_render_group_text(const doc_render_block* block, const doc_render_paint_group* group,
    xui_draw_context draw, xui_rect_t rect, uint32_t color, float offset,
    xui_text_paint_span_t* spans, int count, int start, int end, bool* pending)
{
    xui_text_item_t item; doc_hyphen_lease lease;
    uint32_t flags = (group->bidi_level & 1) ? XUI_TEXT_RTL : 0;
    const xui_text_shape_t* shape = &group->shape;
    int base = 0, result;
    if ((group->shared_seed || group->variant_span) && !group->range_input) {
        if (group->shared_seed > block->paint_seed_count || (group->variant_span &&
            (!group->variant || group->variant_span > group->variant->span_count))) return XUI_ERROR_INVALID_STATE;
        shape = doc_render_seed_shape(block, group->variant_span ?
            &group->variant->spans[group->variant_span - 1] : &block->paint_seeds[group->shared_seed - 1]);
        base = (int)group->shape_start;
    }
    if (shape->pPaint && base) for (int i = 0; i < count; i++) {
        spans[i].iStart += base; spans[i].iEnd += base;
    }
    if (shape->pPaint && (group->justified || block->row_boxes)) {
        result = xuiInternalXgeDrawTextShapePart(draw, shape, base + start, base + end,
            rect, color, flags, offset, spans, count, rect, pending);
        if (result != XUI_ERROR_UNSUPPORTED) return result;
    }
    doc_render_finish_text(pending);
    if (shape->pPaint) {
        result = xuiInternalXgeDrawTextShapeRangeSpans(draw, shape, base + start, base + end,
            rect, color, flags, offset, spans, count);
        if (result != XUI_ERROR_UNSUPPORTED ||
            (shape != &group->shape && !group->justified && !group->trailing_spaces)) return result;
    } else base = 0;
    const char* language = block->runs[doc_fragment_paint_run(&block->fragments[group->origin_fragment])].attrs.sLanguage;
    result = group->range_input && group->shared_seed ?
        doc_render_seed_range_item(block, group, language, &item, &lease) :
        doc_render_group_item(group, language, &item, &lease);
    if (result != XUI_OK) return result;
    if (base || start) for (int i = 0; i < count; i++) {
        spans[i].iStart -= base + start; spans[i].iEnd -= base + start;
    }
    if (item.iFlags & XUI_TEXT_SHAPE_RANGE) {
        item.iRangeEnd = item.iRangeStart + end; item.iRangeStart += start;
    } else {
        item.sText += start; item.iTextSize = end - start;
        if (item.sContext) item.iContextOffset += start;
    }
    item.fDrawOffsetX = offset;
    result = xuiInternalDrawTextSpans(draw, &item, rect, color, flags, spans, count);
    doc_context_hyphen_release(&lease);
    return result;
}
static int doc_render_draw_paint_group(xui_document_renderer r,
    const doc_render_block* block, const doc_render_paint_group* group,
    xui_draw_context draw, double ox, double top, xui_rect_t clip, bool* pending)
{
    xui_text_paint_span_t small[16], *spans = small;
    const doc_fragment* first = &block->fragments[group->first_fragment];
    const doc_fragment* origin = &block->fragments[group->origin_fragment];
    double x = ox + doc_render_group_x(block, group), left = DBL_MAX, right = -DBL_MAX;
    double y = top + origin->y;
    if (x > clip.fX + clip.fW + 1 || x + group->paint_width < clip.fX - 1 ||
        y > clip.fY + clip.fH + 1 || y + group->line_height < clip.fY - 1) return XUI_OK;
    xui_rect_t rect = doc_render_rect(x, y, group->paint_width, group->line_height);
    size_t i, at = 0, count = 0;
    int result = XUI_OK;
    size_t limit = group->end_fragment - group->trailing_spaces;
    if (!group->bytes || limit == group->first_fragment) return XUI_OK;
    if (!doc_render_visible(rect, clip)) return XUI_OK;
    r->stats.iDrawFragmentsExamined += 3;
    /* Paint spans in glyph order, including ink crossing style boundaries. */
    count = (size_t)(doc_fragment_paint_run(&block->fragments[limit - 1]) -
        doc_fragment_paint_run(first)) + 1;
    if (count > sizeof(small) / sizeof(small[0])) {
        spans = malloc(count * sizeof(*spans));
        if (!spans) return XUI_ERROR_OUT_OF_MEMORY;
    }
    size_t from = 0;
    count = 0;
    for (i = group->first_fragment; i < limit; ) {
        size_t end = doc_render_paint_run_end(block, limit, i);
        if (group->justified) {
            size_t stop = i;
            do {
                const doc_fragment* f = &block->fragments[stop++];
                if (f->x < left) left = f->x;
                if (f->x + f->width > right) right = f->x + f->width;
                if (f->flags & DOC_JUSTIFY_CUT) break;
            } while (stop < end);
            r->stats.iDrawFragmentsExamined += stop - i;
            end = stop;
        }
        const doc_fragment *fragment = &block->fragments[i], *last = &block->fragments[end - 1];
        const doc_render_run* run = &block->runs[doc_fragment_paint_run(fragment)];
        size_t length = fragment->kind == XUI_DOC_SOFT_BREAK ? 1 : (size_t)(last->end - fragment->start);
        if (group->display_ends) length = group->display_ends[end - group->first_fragment - 1] - (uint32_t)at;
        r->stats.iDrawFragmentsExamined += end - i > 1 ? 2 : 1;
        if (length) spans[count++] = (xui_text_paint_span_t){sizeof(*spans),
            (int)at, (int)(at + length), doc_render_text_foreground(r, &run->attrs)};
        at += length; i = end;
        if (end == limit || (last->flags & DOC_JUSTIFY_CUT)) {
            if (group->justified) {
                x = ox + left;
                rect = doc_render_rect(x, y, right - left, group->line_height);
                left = DBL_MAX; right = -DBL_MAX;
            }
            if (count && (!group->justified || rect.fW > 0)) {
                /* Match the snapped origin of a plain centred or right-aligned run. */
                result = doc_render_group_text(block, group, draw, rect, r->desc.iTextColor,
                    run->aligned ? 0 : (float)(x - rect.fX), spans, (int)count, (int)from, (int)at, pending);
                if (result != XUI_OK) break;
            }
            from = at; count = 0;
        }
    }
    if (!block->row_boxes || group->decorations) doc_render_finish_text(pending);
    if (spans != small) free(spans);
    if (result == XUI_OK && group->decorations)
        result = doc_render_group_decorations(r, block, group, limit, draw, ox, top);
    return result;
}
static int doc_impl_Draw(xui_document_renderer r, xui_draw_context draw, double ox, double oy, xui_rect_t clip,
    const xui_doc_range_t* selection, uint32_t selection_color)
{
    size_t index, i; xui_rect_t saved = {0}; int had_clip = 0, result = XUI_OK;
    if (!r || !r->snapshot || !draw || !isfinite(ox) || !isfinite(oy)) return XUI_ERROR_INVALID_ARGUMENT;
    if (xuiInternalResourceManaged(draw, XUI_OWNED_DRAW) &&
            (!r->group || xuiInternalDrawGroup(draw) != r->group))
        return XUI_ERROR_INVALID_ARGUMENT;
    result = doc_render_refresh_resources(r); if (result != XUI_OK) return result;
    result = xuiInternalDrawClipGet(draw, &saved, &had_clip);
    if (result != XUI_OK) return result;
    if (had_clip) {
        float right = fminf(saved.fX + saved.fW, clip.fX + clip.fW), bottom = fminf(saved.fY + saved.fH, clip.fY + clip.fH);
        clip.fX = fmaxf(saved.fX, clip.fX); clip.fY = fmaxf(saved.fY, clip.fY); clip.fW = fmaxf(0, right - clip.fX); clip.fH = fmaxf(0, bottom - clip.fY);
    }
    result = doc_render_resolve_partial_before_y(r, fmax(0, clip.fY - oy));
    if (result != XUI_OK) return result;
    result = xuiInternalDrawClipSet(draw, clip);
    if (result != XUI_OK) goto draw_done;
    doc_render_selection selected, hits = {0};
    doc_render_find_cursor find = {0};
    (void)doc_render_order_selection(r, selection, &selected);
    size_t begin = 0, last = r->count ? r->count - 1 : 0;
    size_t hit_first = 0, hit_last = last;
    bool text_range = selected.start && last && doc_render_selection_bounds(r, &selected, &begin, &last);
    if (r->find_count && r->find_matches) {
        /* Find results are ordered. Skip blocks outside their combined range. */
        hits = (doc_render_selection){.start = &r->find_matches[0].tAnchor,
            .end = &r->find_matches[r->find_count - 1].tCaret, .source = r->mode != XUI_DOC_VISUAL};
        if (hit_last && (!hits.source || hits.start->iOffset < hits.end->iOffset))
            doc_render_selection_bounds(r, &hits, &hit_first, &hit_last);
    }
    index = doc_render_block_at(r, fmax(0, clip.fY - oy));
    for (; index < r->count; index++) {
        doc_render_block* b; size_t first_fragment, end_fragment;
        int intersects = selected.start && index >= begin && index <= last;
        bool interior = text_range && index > begin && index < last;
        bool finding = hits.start && index >= hit_first && index <= hit_last;
        double top = oy + doc_render_height_before(r, index);
        if (top > clip.fY + clip.fH) break;
        b = doc_render_block_at_index(r, index);
        result = doc_render_materialize_visible(r, index, b,
            clip.fY + clip.fH - top + 1);
        if (result != XUI_OK) break;
        b = doc_render_block_at_index(r, index);
        result = doc_render_cover_line(r, index, b,
            fmax(0, clip.fX + clip.fW - ox), 0);
        if (result != XUI_OK) break;
        doc_box_ranges boxes;
        doc_render_visible_ranges(b, clip.fY - top - 1,
            clip.fY + clip.fH - top + 1, &first_fragment, &end_fragment, &boxes);
        double left = clip.fX - ox - 1, right = clip.fX + clip.fW - ox + 1;
        if (b->line_lazy && first_fragment < end_fragment)
            doc_render_line_fragments_at_x(b, left, right, &first_fragment, &end_fragment);
        for (int k = 1; k >= 0; k--) for (i = boxes.end[k]; i > boxes.first[k]; i--) {
            doc_box* box = &b->boxes[i - 1];
            if (box->x > right || box->x + box->width < left) continue;
            xui_rect_t rect = doc_render_rect(ox + box->x, top + box->y, box->width, box->height);
            if (!doc_render_visible(rect, clip)) continue;
            uint32_t color = box->kind == XUI_DOC_RULE ? r->desc.iRuleColor :
                box->kind == XUI_DOC_QUOTE ? r->desc.iQuoteBorderColor :
                box->kind == XUI_DOC_CODE_BLOCK ? r->desc.iCodeBackground : box->color;
            if (box->kind == XUI_DOC_PARAGRAPH || box->kind == XUI_DOC_HEADING ||
                box->kind == XUI_DOC_CELL) {
                doc_node* node = doc_index_get(r->snapshot->state->index, box->node);
                if (node && (node->attrs->iFlags & XUI_DOC_BACKGROUND_COLOR_CURRENT)) {
                    xui_doc_attributes_t attrs = doc_effective_text_attrs(r->snapshot->state, node);
                    color = doc_render_text_foreground(r, &attrs);
                } else if (node && !color && !doc_background_color_set(node->attrs)) {
                    if (box->kind == XUI_DOC_CELL)
                        color = node->attrs->iFlags & XUI_DOC_HEADER ?
                            r->desc.iTableHeaderColor : r->desc.iTableCellColor;
                    else color = r->desc.iParagraphBackgroundColor;
                }
            }
            if (color) xuiInternalDrawRectFill(draw, rect, color);
            if (box->kind == XUI_DOC_CELL && !((r->table_selection.iTableId && doc_render_cell_selected(r, box))))
                xuiInternalDrawRectStroke(draw, rect, 1, r->desc.iTableBorderColor);
        }
        result = doc_render_quote_rails(r, b, draw, ox, top, clip);
        if (result != XUI_OK) break;
        if (b->admonition_title) {
            doc_node* quote = doc_index_get(r->snapshot->state->index, b->node);
            xui_rect_t rect = doc_render_rect(ox + b->indent, top,
                fmax(1, r->width - b->indent), b->height);
            if (quote && quote->info && doc_render_visible(rect, clip)) {
                result = xuiInternalDrawText(draw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=b->admonition_font, .sText=doc_string(quote->info), .iTextSize=-1, .sLanguage=doc_effective_text_attrs(r->snapshot->state,quote).sLanguage, .iFlags=XUI_TEXT_SHAPE_DEFAULT}, rect, r->desc.iQuoteBorderColor ? r->desc.iQuoteBorderColor : r->desc.iTextColor, XUI_TEXT_CLIP | XUI_TEXT_ALIGN_MIDDLE);
                if (result != XUI_OK) break;
            }
        }
        if (r->table_selection.iTableId) {
            for (int k = 1; k >= 0; k--) for (i = boxes.end[k]; i > boxes.first[k]; i--) {
                doc_box* box = &b->boxes[i - 1]; xui_rect_t rect;
                if (box->x > right || box->x + box->width < left || !doc_render_cell_selected(r, box)) continue;
                rect = doc_render_rect(ox + box->x, top + box->y, box->width, box->height);
                if (!doc_render_visible(rect, clip)) continue;
                xuiInternalDrawRectFill(draw, rect, r->table_selection_color);
                xuiInternalDrawRectStroke(draw, rect, 1, r->desc.iTableBorderColor);
            }
        }
        if (b->marker_text[0]) xuiInternalDrawText(draw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=r->desc.tFonts.normal, .sText=b->marker_text, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT}, doc_render_rect(ox + fmax(0, b->indent - r->desc.fIndent * r->desc.fZoom), top, r->desc.fIndent * r->desc.fZoom, 24 * r->desc.fZoom), r->desc.iTextColor, XUI_TEXT_CLIP);
        /* If the block has fewer runs than visible fragments, check the
         * final run styles once before walking individual graphemes. */
        size_t background_start = first_fragment, background_end = end_fragment;
        size_t visible = end_fragment - first_fragment;
        bool check_background = true;
        /* An active match already covers its selection. A separate selection
         * can extend beyond the first or last match. */
        bool marked = finding || intersects;
        bool bounded = finding ? !intersects || (r->find_active < r->find_count &&
            doc_find_range_equal(selection, &r->find_matches[r->find_active])) :
            !b->row_boxes && (begin == last || visible >= 32);
        if (b->run_count < visible && (!marked || (bounded && b->run_count <= visible / 16))) {
            for (i = 0; i < b->run_count; i++)
                if (doc_render_text_background(r, &b->runs[i].attrs)) break;
            check_background = i < b->run_count;
            if (!check_background && !marked) background_start = end_fragment;
            else if (!check_background) {
                /* Keep the entire boundary grapheme or bidi row. */
                const doc_render_selection* range = finding ? &hits : &selected;
                size_t from = index == (finding ? hit_first : begin) ? doc_render_range_edge(r, b, range->start, 1, NULL) : 0;
                size_t to = index == (finding ? hit_last : last) ? doc_render_range_edge(r, b, range->end, 0, NULL) : end_fragment;
                if (from > background_start) background_start = from;
                if (to < background_end) background_end = to;
            }
        }
        /* Clip backgrounds by line advance. Glyph ink may extend past it. */
        bool wide_table = b->row_boxes && b->width > clip.fW;
        bool tall_table = b->row_boxes && visible / 128 > boxes.end[1] - boxes.first[1];
        size_t span = background_end > background_start ? background_end - background_start : 0;
        bool clip_lines = span >= 16 && !b->line_lazy && !b->visual_fragments && (left > 0 || b->width > right);
        bool check_rows = b->row_boxes && (wide_table || span / 32 > boxes.end[1] - boxes.first[1]);
        for (size_t row = background_start, next; row < background_end; row = next) {
            i = tall_table ? doc_render_skip_rows(b, row, clip.fY - top - 1,
                clip.fY + clip.fH - top + 1, &r->stats.iDrawFragmentsExamined) : row;
            if (i >= background_end) break;
            next = background_end;
            if (clip_lines || check_rows) {
                size_t tail = i + b->fragments[i].line_remaining;
                r->stats.iDrawFragmentsExamined++;
                if (tail < next) next = tail;
            }
            if (check_rows) {
                r->stats.iDrawFragmentsExamined += (i > background_start) + (next < background_end);
                if (doc_render_line_outside(b->fragments, background_start, i, next, background_end,
                        top, clip.fY - 1, clip.fY + clip.fH + 1)) continue;
                if (wide_table) {
                    r->stats.iDrawFragmentsExamined += next - i > 1;
                    if (doc_render_line_outside_x(b, i, next, left, right)) continue;
                }
            }
            size_t stop = next;
            if (clip_lines && stop - i >= 16)
                r->stats.iDrawFragmentsExamined += doc_render_line_fragments_at_x(b, left, right, &i, &stop);
            while (i < stop) {
                size_t first = i, end = i + 1, j;
                xui_doc_rect_t bounds;
                xui_rect_t rect;
                uint32_t background = 0;
                int found = 0, active = 0;
                if (b->fragments[i].flags & DOC_GRAPHEME_MEMBER)
                    doc_render_grapheme(b, i, &first, &end);
                r->stats.iDrawFragmentsExamined += end - first + doc_render_grapheme_visits(b, first, end);
                i = end;
                if (check_background) for (j = first; j < end; j++) {
                    const doc_fragment* f = &b->fragments[j];
                    if (f->run != UINT32_MAX || f->kind == XUI_DOC_SOFT_BREAK || f->kind == XUI_DOC_HARD_BREAK) {
                        const xui_doc_attributes_t* attrs = &b->runs[f->run != UINT32_MAX ? f->run : f->break_style_run].attrs;
                        uint32_t color = doc_render_text_background(r, attrs);
                        if (color) background = color;
                    }
                }
                if (!background && !intersects && !finding) continue;
                bounds = doc_render_grapheme_rect(b, first, end, top);
                rect = doc_render_rect(ox + bounds.x, bounds.y, bounds.width, bounds.height);
                if (!doc_render_visible(rect, clip)) continue;
                if (finding) {
                    r->stats.iDrawFragmentsExamined += end - first;
                    for (j = first; j < end; j++) {
                        uint64_t hit = doc_render_find_hit(r, &b->fragments[j], &find);
                        if (hit != DOC_NONE) {
                            found = 1;
                            if (hit == r->find_active) active = 1;
                        }
                    }
                }
                if (background) xuiInternalDrawRectFill(draw, rect, background);
                if (found)
                    xuiInternalDrawRectFill(draw, rect, r->find_result_color);
                if (intersects && ((interior && b->fragments[first].run != UINT32_MAX) ||
                        doc_render_grapheme_selected(r, b, first, end, &selected)))
                    xuiInternalDrawRectFill(draw, rect, selection_color);
                if (active)
                    xuiInternalDrawRectFill(draw, rect, r->find_active_color);
            }
        }
        {
        /* Adjacent cell text can share a batch until an object, decoration or fallback. */
        bool cells_pending = false;
        size_t group_at = first_fragment < 16 ? 0 : doc_render_group_start(b, first_fragment);
        for (i = first_fragment; i < end_fragment; ) {
            if (tall_table) {
                size_t at = doc_render_skip_rows(b, i, clip.fY - top - 1,
                    clip.fY + clip.fH - top + 1, &r->stats.iDrawFragmentsExamined);
                if (at != i) { i = at; group_at = doc_render_group_start(b, i); }
            }
            doc_fragment* f = &b->fragments[i]; size_t end = i + 1;
            xui_rect_t rect;
            r->stats.iDrawFragmentsExamined++;
            while (group_at < b->paint_group_count &&
                b->paint_groups[group_at].end_fragment <= i) group_at++;
            if (group_at < b->paint_group_count && b->paint_groups[group_at].first_fragment == i) {
                const doc_render_paint_group* group = &b->paint_groups[group_at++];
                result = doc_render_draw_paint_group(r, b, group, draw,
                    ox, top, clip, &cells_pending);
                if (result != XUI_OK) break;
                i = group->end_fragment;
                continue;
            }
            if (f->run != UINT32_MAX && !doc_render_fragment_text(b, f)) {
                i++;
                continue;
            }
            if (f->run == UINT32_MAX) {
                rect = doc_render_rect(ox + f->x, top + f->y, f->width, f->height);
                doc_render_finish_text(&cells_pending);
                if (f->kind == XUI_DOC_SOFT_BREAK && doc_render_visible(rect, clip)) {
                    const doc_render_run* run = &b->runs[f->break_style_run];
                    result = doc_render_run_decorations(&cells_pending, run, draw, rect, doc_render_text_foreground(r, &run->attrs));
                    if (result != XUI_OK) break;
                }
                if (doc_render_visible(rect, clip) && f->kind != XUI_DOC_HARD_BREAK && f->kind != XUI_DOC_SOFT_BREAK && f->kind != XUI_DOC_PARAGRAPH && f->kind != XUI_DOC_HEADING && f->kind != XUI_DOC_CELL && f->kind != XUI_DOC_ROOT && f->kind != XUI_DOC_QUOTE) {
                    int object_result = doc_render_draw_object(r,f->node,draw,rect);
                    if (object_result == XUI_ERROR_UNSUPPORTED && f->kind == XUI_DOC_IMAGE)
                        object_result = doc_render_image_draw(r, doc_index_get(r->snapshot->state->index, f->node), draw, rect);
                    if (object_result == XUI_ERROR_UNSUPPORTED && f->kind == XUI_DOC_IMAGE)
                        object_result = doc_render_image_placeholder(r,
                            doc_index_get(r->snapshot->state->index, f->node), draw, rect);
                    if (object_result == XUI_ERROR_UNSUPPORTED) xuiInternalDrawRectStroke(draw, rect, 1, r->desc.iBorderColor);
                    else if (object_result != XUI_OK && object_result != XUI_ERROR_UNSUPPORTED) { result = object_result; break; }
                    if (intersects && doc_render_selected(r, f, &selected)) {
                        xuiInternalDrawRectFill(draw, rect, selection_color);
                        xuiInternalDrawRectStroke(draw, rect, 1, selection_color);
                    }
                }
            } else {
                doc_render_run* run = &b->runs[f->run]; uint64_t text_end = f->end; double width = f->width;
                bool linear = !f->bidi_active &&
                    (group_at == b->paint_group_count || b->paint_groups[group_at].first_fragment >= run->end_fragment);
                if (wide_table && linear && run->end_fragment - i <= f->line_remaining) {
                    /* A cached shape can extend beyond the final advance. */
                    const doc_fragment* last = &b->fragments[run->end_fragment - 1];
                    r->stats.iDrawFragmentsExamined += last != f;
                    if (f->x > right || (last->x + last->width < left && f->x + run->shape.fWidth < left)) {
                        i = run->end_fragment; continue;
                    }
                }
                int projected = !!(f->flags & DOC_FORMATTED);
                uint32_t color = doc_render_text_foreground(r, &run->attrs);
                /* Only projection and justification can split a linear run within a row. */
                if (linear && !run->split_paint) {
                    end = run->end_fragment < end_fragment ? run->end_fragment : end_fragment;
                    if (!b->line_lazy) {
                        if (end - i > f->line_remaining) end = i + f->line_remaining;
                        while (end > i + 1 && (b->fragments[end - 1].flags & DOC_LINE_CONTROL)) {
                            end--; r->stats.iDrawFragmentsExamined++;
                        }
                    }
                    const doc_fragment* last = &b->fragments[end - 1];
                    text_end = last->end;
                    width = last->x + last->width - f->x;
                    r->stats.iDrawFragmentsExamined++;
                } else while (end < end_fragment) {
                    doc_fragment* next = &b->fragments[end];
                    if ((b->fragments[end - 1].flags & DOC_JUSTIFY_CUT) || next->run != f->run || (!doc_render_fragment_text(b, next) && !(next->flags & DOC_INVISIBLE)) ||
                        next->start != text_end || fabs(next->y - f->y) > .001 ||
                        fabs(next->x - f->x - width) > .001) break;
                    r->stats.iDrawFragmentsExamined++;
                    if (next->flags & DOC_FORMATTED) projected = 1;
                    width += next->width; text_end = next->end; end++;
                }
                rect = doc_render_rect(ox + f->x, top + f->y, width, f->height);
                /* Reuse the full cached run's ink extent without reshaping.
                 * Measure aligned ink from its snapped origin so the final
                 * pixel survives. Selection and decorations keep logical advances. */
                xui_rect_t paint_rect = rect;
                if (run->shape.fWidth > (run->aligned ? rect.fW : width) && !projected &&
                    f->start == run->base_offset &&
                    text_end - run->base_offset == run->bytes)
                    paint_rect = doc_render_rect(run->aligned ? rect.fX : ox + f->x, top + f->y,
                        run->shape.fWidth, f->height);
                if (doc_render_visible(paint_rect, clip) && text_end > f->start) {
                    int from = (int)(f->start - run->base_offset), to = (int)(text_end - run->base_offset);
                    bool retained = !projected && run->shape.pPaint;
                    result = XUI_ERROR_UNSUPPORTED;
                    /* A decoration ends the batch. Only preflight its ink to join earlier
                     * text. Beyond 40 clusters the atlas walk can cost more than a flush. */
                    if (b->row_boxes && retained && (!(run->attrs.iMarks & DOC_DECORATION_MARKS) ||
                        (cells_pending && run->shape.iClusterCount <= 40)))
                        result = xuiInternalXgeDrawTextShapePart(draw, &run->shape, from, to, paint_rect,
                            color, XUI_TEXT_CLIP, 0, NULL, 0, paint_rect, &cells_pending);
                    if (result == XUI_ERROR_UNSUPPORTED) {
                        doc_render_finish_text(&cells_pending);
                        if (retained) result = xuiInternalXgeDrawTextShapeRange(draw, &run->shape,
                            from, to, paint_rect, color, XUI_TEXT_CLIP);
                    }
                    if (result == XUI_OK) {
                        result = doc_render_run_decorations(&cells_pending, run, draw, rect, color);
                        if (result != XUI_OK) break;
                        i = end; continue;
                    }
                    if (result != XUI_ERROR_UNSUPPORTED) break;
                    char* display = NULL; char* text = run->text + f->start - run->base_offset;
                    char terminator = run->text[text_end - run->base_offset];
                    if (projected) {
                        int bytes;
                        display = malloc((size_t)(text_end - f->start) + 2);
                        if (!display) { result = XUI_ERROR_OUT_OF_MEMORY; break; }
                        bytes = xuiInternalTextCopyDisplay(text, (int)(text_end - f->start), display);
                        if (b->fragments[end - 1].flags & DOC_HYPHEN_USED) display[bytes++] = '-';
                        display[bytes] = 0; text = display;
                    } else run->text[text_end - run->base_offset] = 0;
                    result = xuiInternalDrawText(draw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=run->font, .sText=text, .iTextSize=-1, .sLanguage=run->attrs.sLanguage, .iFlags=XUI_TEXT_SHAPE_DEFAULT}, paint_rect, color, XUI_TEXT_CLIP);
                    run->text[text_end - run->base_offset] = terminator;
                    free(display);
                    if (result == XUI_OK) result = doc_render_run_decorations(&cells_pending, run, draw, rect, color);
                    if (result != XUI_OK) break;
                }
            }
            i = end;
        }
        doc_render_finish_text(&cells_pending);
        }
        if (result != XUI_OK) break;
    }
draw_done:
    {
        int restored = XUI_OK;
        if (had_clip) restored = xuiInternalDrawClipSet(draw, saved);
        else restored = xuiInternalDrawClipClear(draw);
        if (result == XUI_OK) result = restored;
    }
    return result;
}
static int doc_impl_GetStats(xui_document_renderer r, xui_doc_renderer_stats_t* out)
{
    if (!r || !out || out->iSize != sizeof(*out)) return XUI_ERROR_INVALID_ARGUMENT;
    *out = r->stats; out->iBlocks = r->count; out->bLiveSourceFallback = r->live_fallback;
    /* Without an active group, LIVE displays the entire source, including source-only documents. */
    out->iSourceBlocks = r->mode == XUI_DOC_VISUAL ? 0 : (r->live_rows ? r->live_rows : r->count);
    out->iLayoutCacheBytes = r->cache_bytes;
    out->iLayoutCacheBudgetBytes = r->desc.iLayoutCacheBudgetBytes;
    return XUI_OK;
}

static int doc_renderer_call_begin(xui_document_renderer r,doc_renderer_call_t* call,bool readOnly,bool clearAll)
{
    if(!r || r->lifecycle!=r || r->destroying)return XUI_ERROR_INVALID_ARGUMENT;
    if(r->retiring)return XUI_ERROR_INVALID_STATE;
    if(r->creator_thread!=xrtThreadCurrentId())return XUI_ERROR_BUSY;
    if(!xuiInternalContextIsValid(r->context))return XUI_ERROR_INVALID_STATE;
    if(r->calls && !readOnly)return XUI_ERROR_BUSY;
    int status=xuiCallScopeBegin(r->context,&call->scope);if(status!=XUI_OK)return status;
    call->renderer=r;call->context=r->context;++r->calls;
    if(!readOnly){bool complete=false;status=doc_render_work_prepare(r,&complete);if(status==XUI_STATUS_DEFERRED)status=XUI_ERROR_BUSY;if(status!=XUI_OK)return status;}
    return clearAll ? doc_renderer_paint_ready(r):XUI_OK;
}
static int doc_renderer_call_end(doc_renderer_call_t* call,int status)
{
    if(!call->renderer)return status;
    xui_document_renderer r=call->renderer;xui_context context=call->context;
    if(status==XUI_OK && r->work_blocked)status=XUI_ERROR_BUSY;
    if(status==XUI_OK && (r->retiring || r->context!=context || context->bCloseRequested || context->bDestroyPending || context->bDestroying))status=XUI_ERROR_INVALID_STATE;
    xui_cleanup_receipt_t receipt={0};xuiInternalCleanupStart(&receipt,status);
    --r->calls;call->renderer=NULL;
    /* The tail can physically release a Widget-owned renderer. */
    receipt.status=xuiInternalCallScopeEndOutcome(&call->scope,receipt.status,&receipt.error);
    return xuiInternalCleanupEnd(NULL,&receipt);
}
XUI_API int xuiDocumentRendererSetSnapshot(xui_document_renderer r, xui_document_snapshot s, xui_document_change_set changes)
{
    doc_renderer_call_t call={0};int status=doc_renderer_call_begin(r,&call,false,!changes);
    if(status==XUI_OK)status=doc_impl_SetSnapshot(r,s,changes);
    return doc_renderer_call_end(&call,status);
}
XUI_API int xuiDocumentRendererSetSourceInput(xui_document_renderer r, xui_document_prepare p)
{
    doc_renderer_call_t call={0};int status=doc_renderer_call_begin(r,&call,false,true);
    if(status==XUI_OK)status=doc_impl_SetSourceInput(r,p);
    return doc_renderer_call_end(&call,status);
}
XUI_API int xuiDocumentRendererSetMode(xui_document_renderer r, uint32_t mode)
{
    doc_renderer_call_t call={0};int status=doc_renderer_call_begin(r,&call,false,true);
    if(status==XUI_OK)status=doc_impl_SetMode(r,mode);
    return doc_renderer_call_end(&call,status);
}
XUI_API int xuiDocumentRendererInvalidateObjects(xui_document_renderer r)
{
    doc_renderer_call_t call={0};int status=doc_renderer_call_begin(r,&call,false,true);
    if(status==XUI_OK)status=doc_render_invalidate_objects(r);
    return doc_renderer_call_end(&call,status);
}
XUI_API int xuiDocumentRendererInvalidateFonts(xui_document_renderer r)
{
    doc_renderer_call_t call={0};int status=doc_renderer_call_begin(r,&call,false,true);
    if(status==XUI_OK)status=doc_impl_InvalidateFonts(r);
    return doc_renderer_call_end(&call,status);
}
XUI_API int xuiDocumentRendererSetActivePosition(xui_document_renderer r, const xui_doc_position_t* p)
{
    doc_renderer_call_t call={0};int status=doc_renderer_call_begin(r,&call,false,false);
    if(status==XUI_OK)status=doc_impl_SetActivePosition(r,p);
    return doc_renderer_call_end(&call,status);
}
XUI_API int xuiDocumentRendererGetActiveSourceRange(xui_document_renderer r, uint64_t* start, uint64_t* end)
{
    doc_renderer_call_t call={0};int status=doc_renderer_call_begin(r,&call,false,false);
    if(status==XUI_OK)status=doc_impl_GetActiveSourceRange(r,start,end);
    return doc_renderer_call_end(&call,status);
}
XUI_API int xuiDocumentRendererLayout(xui_document_renderer r, double width, double top, double height)
{
    doc_renderer_call_t call={0};int status=doc_renderer_call_begin(r,&call,false,false);
    if(status==XUI_OK)status=doc_impl_Layout(r,width,top,height);
    return doc_renderer_call_end(&call,status);
}
XUI_API int xuiDocumentRendererGetSize(xui_document_renderer r, xui_doc_rect_t* size, int* exact)
{
    doc_renderer_call_t call={0};int status=doc_renderer_call_begin(r,&call,false,false);
    if(status==XUI_OK)status=doc_impl_GetSize(r,size,exact);
    return doc_renderer_call_end(&call,status);
}
XUI_API int xuiDocumentRendererHitTest(xui_document_renderer r, double x, double y, xui_doc_position_t* out)
{
    doc_renderer_call_t call={0};int status=doc_renderer_call_begin(r,&call,false,false);
    if(status==XUI_OK)status=doc_impl_HitTest(r,x,y,out);
    return doc_renderer_call_end(&call,status);
}
XUI_API int xuiDocumentRendererHitTaskMarker(xui_document_renderer r,
    double x, double y, xui_doc_node_id* item)
{
    doc_renderer_call_t call={0};int status=doc_renderer_call_begin(r,&call,false,false);
    if(status==XUI_OK)status=doc_impl_HitTaskMarker(r,x,y,item);
    return doc_renderer_call_end(&call,status);
}
XUI_API int xuiDocumentRendererHitTestCell(xui_document_renderer r, double x, double y, xui_doc_cell_hit_t* out)
{
    doc_renderer_call_t call={0};int status=doc_renderer_call_begin(r,&call,false,false);
    if(status==XUI_OK)status=doc_impl_HitTestCell(r,x,y,out);
    return doc_renderer_call_end(&call,status);
}
XUI_API int xuiDocumentRendererGetCellRect(xui_document_renderer r, xui_doc_node_id cell, xui_doc_cell_hit_t* out)
{
    doc_renderer_call_t call={0};int status=doc_renderer_call_begin(r,&call,false,false);
    if(status==XUI_OK)status=doc_impl_GetCellRect(r,cell,out);
    return doc_renderer_call_end(&call,status);
}
XUI_API int xuiDocumentRendererGetNodeRect(xui_document_renderer r, xui_doc_node_id id, xui_doc_rect_t* out)
{
    doc_renderer_call_t call={0};int status=doc_renderer_call_begin(r,&call,false,false);
    if(status==XUI_OK)status=doc_impl_GetNodeRect(r,id,out);
    return doc_renderer_call_end(&call,status);
}
XUI_API int xuiDocumentRendererGetCaretRect(xui_document_renderer r, const xui_doc_position_t* p, xui_doc_rect_t* out)
{
    doc_renderer_call_t call={0};int status=doc_renderer_call_begin(r,&call,false,false);
    if(status==XUI_OK)status=doc_impl_GetCaretRect(r,p,out);
    return doc_renderer_call_end(&call,status);
}
XUI_API int xuiDocumentRendererGetLineRange(xui_document_renderer r,
    const xui_doc_position_t* position, xui_doc_range_t* out)
{
    doc_renderer_call_t call={0};int status=doc_renderer_call_begin(r,&call,false,false);
    if(status==XUI_OK)status=doc_impl_GetLineRange(r,position,out);
    return doc_renderer_call_end(&call,status);
}
XUI_API int xuiDocumentRendererGetRangeRects(xui_document_renderer r,
    const xui_doc_range_t* range, xui_doc_rect_t* rects,
    uint64_t capacity, uint64_t* total)
{
    doc_renderer_call_t call={0};int status=doc_renderer_call_begin(r,&call,false,false);
    if (status == XUI_OK) {
        if (total) *total = 0;
        if (!total || (capacity && !rects)) status = XUI_ERROR_INVALID_ARGUMENT;
        else {
            doc_query_rows rows = {.items = rects, .capacity = capacity};
            status = doc_impl_GetRangeRects(r, range, &rows);
            if (status == XUI_OK) *total = rows.count;
        }
    }
    return doc_renderer_call_end(&call,status);
}

DOC_MODEL_POD_RESULT_FUNCTIONS(xuiDocumentRangeRects, xui_document_range_rects, doc_model_range_rects_type)

XUI_API int xuiDocumentRangeRectsGetEntries(xui_document_range_rects rectangles,
    const xui_doc_rect_t** entries, size_t* count)
{
    if (entries) *entries = NULL;
    if (count) *count = 0;
    if (!rectangles || !entries || !count || !doc_model_typed(&rectangles->owned, &doc_model_range_rects_type))
        return XUI_ERROR_INVALID_ARGUMENT;
    if (!doc_model_readable(&rectangles->owned)) return XUI_ERROR_INVALID_STATE;
    *entries = rectangles->entries;
    *count = rectangles->count;
    return XUI_OK;
}

XUI_API int xuiDocumentRendererCollectRangeRects(xui_document_renderer r,
    const xui_doc_range_t* range, xui_document_range_rects* out)
{
    if (!out) return XUI_ERROR_INVALID_ARGUMENT;
    *out = NULL;
    doc_renderer_call_t call = {0};
    int status = doc_renderer_call_begin(r, &call, false, false);
    doc_query_rows rows = {0};
    xui_document_range_rects rectangles = NULL;
    if (status == XUI_OK) {
        if (!r->snapshot || !doc_model_typed(&r->snapshot->owned, &doc_model_snapshot_type))
            status = XUI_ERROR_INVALID_ARGUMENT;
        else {
            rows.allocator = r->snapshot->state->allocator;
            /* The call tail may release the renderer's last snapshot reference. */
            doc_allocator_retain(rows.allocator);
            status = doc_impl_GetRangeRects(r, range, &rows);
            if (status == XUI_OK) {
                rectangles = doc_alloc(rows.allocator, sizeof(*rectangles));
                if (!rectangles) status = XUI_ERROR_OUT_OF_MEMORY;
            }
        }
    }
    status = doc_renderer_call_end(&call, status);
    if (status == XUI_OK) {
        atomic_init(&rectangles->refs, 1);
        doc_model_init(&rectangles->owned, &doc_model_range_rects_type, rows.allocator);
        rectangles->entries = rows.items;
        rectangles->count = (size_t)rows.count;
        *out = rectangles;
    } else {
        doc_free(rectangles);
        doc_free(rows.items);
    }
    doc_allocator_release(rows.allocator);
    return status;
}
XUI_API int xuiDocumentRendererDraw(xui_document_renderer r, xui_draw_context draw, double ox, double oy, xui_rect_t clip,
    const xui_doc_range_t* selection, uint32_t selection_color)
{
    doc_renderer_call_t call={0};int status=doc_renderer_call_begin(r,&call,false,false);
    if(status==XUI_OK)status=doc_impl_Draw(r,draw,ox,oy,clip,selection,selection_color);
    return doc_renderer_call_end(&call,status);
}
XUI_API int xuiDocumentRendererGetStats(xui_document_renderer r, xui_doc_renderer_stats_t* out)
{
    doc_renderer_call_t call={0};int status=doc_renderer_call_begin(r,&call,true,false);
    if(status==XUI_OK)status=doc_impl_GetStats(r,out);
    return doc_renderer_call_end(&call,status);
}

#endif
