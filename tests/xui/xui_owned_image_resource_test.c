/* Actual synchronous image resource + asynchronous native request code.
 * CPU codec/backend only; no engine/device/window/browser/network. */
#define main xui_unused_image_fonts_main
#include "xui_owned_fonts_test.c"
#undef main
#include "xui_resource_group.h"
#include "../../include/xui_document_ui.h"
#include "../../src/xui/document/xui_document_image_resource.c"
static int imageDecodeGate(xge_image,const void*,int,uint32_t);
#define xgeImageLoadMemoryEx imageDecodeGate
#include "../../src/xui/document/xui_document_image_async.c"
#undef xgeImageLoadMemoryEx

typedef struct ImageTest {
    xui_test_recorder_t state;
    Owner owner;
    xui_resource_group group;
    xui_context context;
    unsigned created,dropped;
    int loadResult,dropResult;
    unsigned char failPixel;
    bool removeOnRead,closeOnLoad,uploadReentry;
    xui_doc_image_request target,peer;
    xui_widget removeAfterUpload;
    atomic_int block,entered,allow;
} ImageTest;
typedef struct ImageSurface {ImageTest* test;xui_surface_desc_t desc;int result;} ImageSurface;
static const unsigned char rgba[16]={1,2,3,255,4,5,6,255,7,8,9,255,10,11,12,255};
static void* pngData;static size_t pngBytes;
static char* imagePath;
static int imageSurfaceDrop(xui_resource_group group,void* raw)
{(void)group;ImageSurface* surface=raw;++surface->test->dropped;return surface->result;}
static int imageCreate(xui_test_hooks group,xui_surface* output,int width,int height)
{
    ImageTest* test=group->pUser;void* raw=NULL;
    int status=xuiSurfaceCreateOwned(group->group,sizeof(ImageSurface),imageSurfaceDrop,output,&raw);
    if(status==XUI_OK){
        *(ImageSurface*)raw=(ImageSurface){test,{.iKind=XUI_SURFACE_KIND_TEXTURE,.iFormat=XUI_SURFACE_FORMAT_RGBA8,.iWidth=width,.iHeight=height},test->dropResult};
        ++test->created;
    }
    return status;
}
static void queueRemoval(ImageTest* test)
{
    if(test->removeAfterUpload){
        xui_widget widget=test->removeAfterUpload;test->removeAfterUpload=NULL;
        assert(xuiWidgetDestroyChecked(widget)==XUI_OK);
    }
}
static int imageLoad(xui_test_hooks group,xui_surface* output,const void* data,int bytes,uint32_t flags)
{
    (void)flags;assert(data && bytes>0);ImageTest* test=group->pUser;
    int status=imageCreate(group,output,2,2);
    queueRemoval(test);
    if(test->closeOnLoad){test->closeOnLoad=false;xuiDestroy(test->context);}
    return status==XUI_OK ? test->loadResult:status;
}
static int imageUpload(xui_test_hooks group,xui_surface* output,int width,int height,const void* pixels,int stride,uint32_t flags)
{
    (void)flags;assert(pixels && stride>=width*4);ImageTest* test=group->pUser;
    int status=imageCreate(group,output,width,height);
    if(test->uploadReentry){
        test->uploadReentry=false;xui_resource none=NULL;
        assert(xuiDocumentImageResourcePoll(test->target,&none)==XUI_DOC_ERROR_BUSY && !none);
        assert(xuiDocumentImageResourceReleaseChecked(test->peer)==XUI_OK);
        assert(xuiDocumentImageResourceReleaseChecked(test->target)==XUI_OK);
    }
    queueRemoval(test);
    return status==XUI_OK && (!test->failPixel || *(const unsigned char*)pixels==test->failPixel) ? test->loadResult:status;
}
static int imageDesc(xui_test_hooks group,xui_surface surface,xui_surface_desc_t* output)
{assert(xuiInternalSurfaceGroup(surface)==group->group);*output=((ImageSurface*)xuiInternalResourcePayload(surface))->desc;return XUI_OK;}
static int imageRead(xui_test_hooks group,xui_surface surface,void* pixels,int stride)
{
    ImageTest* test=group->pUser;assert(xuiInternalSurfaceGroup(surface)==group->group && stride==8);
    if(test->removeOnRead){
        test->removeOnRead=false;assert(xuiResourceRemove(xuiResourceFind(test->context,"image"))==XUI_OK);
        assert(test->dropped==0 && refs(xuiSurfaceOwnership(surface))==1);
    }
    memcpy(pixels,rgba,sizeof(rgba));return XUI_OK;
}
/* The decode worker cannot see creator-thread recorder state. Async cases
 * run one fixture at a time and join the jobs before releasing the group. */
static _Atomic(ImageTest*) decodeFixture;
static void imageSetup(ImageTest* test)
{
    memset(test,0,sizeof(*test));atomic_init(&test->block,0);atomic_init(&test->entered,0);atomic_init(&test->allow,1);
    xuiTestRecorderInit(&test->state);test->owner.refs=1;test->state.hooks.pUser=test;
    atomic_store(&decodeFixture,test);
    test->state.hooks.surfaceLoadMemory=imageLoad;test->state.hooks.surfaceCreateRGBA=imageUpload;
    test->state.hooks.surfaceGetDesc=imageDesc;test->state.hooks.surfaceReadRGBA=imageRead;
    xui_callback_owner_t owner=ownerRef(&test->owner);
    assert(xuiTestGroupCreate(&test->state.hooks,&owner,&test->group)==XUI_OK && xuiTestGroupContext(test->group,NULL,&test->context)==XUI_OK);
}
static void imageGroupFinish(ImageTest* test)
{assert(xuiInternalGroupReleaseChecked(test->group)==XUI_OK && drop(&test->owner));}
static void imageFinish(ImageTest* test)
{assert(xuiDestroyChecked(test->context)==XUI_OK && test->created==test->dropped);imageGroupFinish(test);}
static int imageDecodeGate(xge_image image,const void* encoded,int bytes,uint32_t flags)
{
    xui_doc_image_request job=(void*)((unsigned char*)image - offsetof(struct xui_doc_image_request_t,image));
    ImageTest* test=atomic_load(&decodeFixture);assert(test && test->context==job->context);
    if(atomic_load_explicit(&test->block,memory_order_acquire)){
        atomic_fetch_add_explicit(&test->entered,1,memory_order_release);
        while(!atomic_load_explicit(&test->allow,memory_order_acquire))xrtSleep(1);
    }
    return xgeImageLoadMemoryEx(image,encoded,bytes,flags);
}
static void waitEntered(ImageTest* test,int count)
{
    for(unsigned i=0;i<10000 && atomic_load_explicit(&test->entered,memory_order_acquire)<count;++i)xrtSleep(1);
    assert(atomic_load_explicit(&test->entered,memory_order_acquire)>=count);
}
static void waitRequest(xui_doc_image_request job)
{assert(job->worker && xrtThreadWaitFor(job->worker,10000)==XWAIT_OK);}
static void indexEmpty(void)
{doc_image_index_enter();assert(!doc_image_requests);doc_image_index_leave();}
static xrtownershipref matchedSurface;static unsigned matchedEdges;
static bool imageVisit(xrtownershipref ref,void* user)
{(void)user;if(ref.Data==matchedSurface.Data && ref.Ops==matchedSurface.Ops)++matchedEdges;return true;}
static void syncRoundTrip(bool failedCleanup)
{
    ImageTest test;imageSetup(&test);test.dropResult=failedCleanup ? XUI_ERROR_BACKEND_FAILED:XUI_OK;
    xui_resource resource=NULL;assert(xuiDocumentImageResourceLoadMemory(test.context,"image",pngData,pngBytes,NULL,&resource)==XUI_OK && resource);
    xui_surface surface=xuiResourceGetHandle(resource);assert(refs(xuiSurfaceOwnership(surface))==1 && test.created==1 && !test.dropped);
    matchedSurface=xuiSurfaceOwnership(surface);matchedEdges=0;xrtownershipscope freeze={0};assert(xrtOwnershipFreezeTryBegin(&freeze));
    assert(xuiContextTraceOwnership(test.context,imageVisit,NULL) && matchedEdges==1);assert(xrtOwnershipScopeEnd(&freeze));
    test.removeOnRead=true;void* encoded=NULL;size_t bytes=0;
    xui_call_scope_t outer={0};assert(xuiCallScopeBegin(test.context,&outer)==XUI_OK);
    int status=doc_image_resource_export_png(test.context,"image",&encoded,&bytes);
    assert(status==(failedCleanup ? XUI_ERROR_BACKEND_FAILED:XUI_OK) && test.dropped==1 && !xrtGetError());
    assert(xuiCallScopeEnd(&outer)==(failedCleanup ? XUI_ERROR_BACKEND_FAILED:XUI_OK) && !xrtGetError());
    if(failedCleanup)assert(!encoded && !bytes);
    else{int width=0,height=0;assert(encoded && bytes && xgeImageInfoMemory(encoded,(int)bytes,&width,&height)==XGE_OK && width==2 && height==2);xrtFree(encoded);}
    imageFinish(&test);
}
static void syncFailures(void)
{
    ImageTest test;imageSetup(&test);test.loadResult=XUI_ERROR_OUT_OF_MEMORY;test.dropResult=XUI_ERROR_BACKEND_FAILED;
    xui_resource resource=(void*)(uintptr_t)1;xui_call_scope_t outer={0};assert(xuiCallScopeBegin(test.context,&outer)==XUI_OK);
    assert(xuiDocumentImageResourceLoadMemory(test.context,"image",pngData,pngBytes,NULL,&resource)==XUI_ERROR_OUT_OF_MEMORY && !resource && !xrtGetError());
    assert(test.created==1 && test.dropped==1 && xuiCallScopeEnd(&outer)==XUI_ERROR_OUT_OF_MEMORY && !xrtGetError());imageFinish(&test);
    ImageTest other;imageSetup(&test);imageSetup(&other);xui_surface foreign=NULL;assert(imageCreate(&other.state.hooks,&foreign,2,2)==XUI_OK);
    assert(xuiCallScopeBegin(test.context,&outer)==XUI_OK);
    assert(doc_image_resource_register_surface(test.context,"bad",foreign,&resource)==XUI_ERROR_INVALID_ARGUMENT && !resource && refs(xuiSurfaceOwnership(foreign))==1 && !other.dropped);
    assert(xuiCallScopeEnd(&outer)==XUI_OK);bool consumed=false;assert(xuiSurfaceReleaseOwnerChecked(foreign,&consumed)==XUI_OK && consumed);
    imageFinish(&test);imageFinish(&other);
}
static void countGone(void* raw){++*(unsigned*)raw;}
static void syncReentrantContextClose(bool fromFile)
{
    ImageTest test;imageSetup(&test);unsigned gone=0;xui_lifetime_link_t watch={0};assert(xuiContextLifetimeWatch(test.context,&watch,countGone,&gone)==XUI_OK);
    test.closeOnLoad=true;xui_resource resource=(void*)(uintptr_t)1;
    int status=fromFile ? xuiDocumentImageResourceLoadFile(test.context,"image",imagePath,NULL,&resource):
        xuiDocumentImageResourceLoadMemory(test.context,"image",pngData,pngBytes,NULL,&resource);
    assert(status==XUI_ERROR_INVALID_STATE && !resource);
    assert(gone==1 && !watch.ppPrevious && test.created==1 && test.dropped==1);imageGroupFinish(&test);
}
static xui_doc_image_request newRequest(ImageTest* test,const char* name)
{
    xui_doc_image_request job=NULL;assert(xuiDocumentImageResourceLoadMemoryAsync(test->context,name,pngData,pngBytes,NULL,&job)==XUI_OK && job);return job;
}
static void asyncRoundTrip(bool cancelled)
{
    ImageTest test;imageSetup(&test);xui_doc_image_request job=newRequest(&test,"image");
    if(cancelled)assert(xuiDocumentImageResourceCancel(job)==XUI_OK);
    waitRequest(job);xui_resource resource=NULL;
    assert(xuiDocumentImageResourcePoll(job,&resource)==(cancelled ? XUI_DOC_ERROR_CANCELLED:XUI_OK));
    assert((resource!=NULL)==!cancelled && xuiDocumentImageResourceReleaseChecked(job)==XUI_OK);xrtClearError();imageFinish(&test);indexEmpty();
}
static void asyncPollCurrentGeneration(void)
{
    ImageTest test;imageSetup(&test);atomic_store(&test.block,1);atomic_store(&test.allow,0);
    xui_doc_image_request job=newRequest(&test,"current");waitEntered(&test,1);
    xui_resource current=(void*)(uintptr_t)1;
    assert(xuiDocumentImageResourcePollStatus(job)==XUI_DOC_ERROR_BUSY);
    assert(xuiDocumentImageResourcePoll(job,&current)==XUI_DOC_ERROR_BUSY && !current);
    atomic_store_explicit(&test.allow,1,memory_order_release);waitRequest(job);
    assert(xuiDocumentImageResourcePollStatus(job)==XUI_OK);
    assert(xuiDocumentImageResourcePoll(job,&current)==XUI_OK && current);
    assert(xuiResourceRemove(current)==XUI_OK);
    xui_resource replacement=NULL;
    assert(xuiDocumentImageResourceLoadMemory(test.context,"current",pngData,pngBytes,NULL,&replacement)==XUI_OK && replacement);
    assert(xuiDocumentImageResourcePoll(job,&current)==XUI_OK && !current);
    assert(xuiDocumentImageResourceReleaseChecked(job)==XUI_OK);
    assert(xuiResourceFind(test.context,"current")==replacement);
    imageFinish(&test);indexEmpty();
}
static void removePublishedOnWidgetDestroy(xui_widget widget,void* data,void* user)
{
    (void)widget;(void)data;
    ImageTest* test=user;
    xui_resource resource=xuiResourceFind(test->context,"cleanup-tail");
    assert(resource && xuiResourceRemove(resource)==XUI_OK);
}
static void installRemovalWidget(ImageTest* test)
{
    xui_widget_type type=NULL;
    xui_widget_type_desc_t desc={.iSize=sizeof(desc),.sName="test.poll.cleanup",
        .pParent=xuiWidgetGetBaseType(),.onDestroy=removePublishedOnWidgetDestroy,.pUser=test};
    assert(xuiWidgetRegisterType(test->context,&type,&desc)==XUI_OK);
    assert(xuiWidgetCreateTyped(test->context,type,&test->removeAfterUpload,NULL)==XUI_OK);
}
static void syncLoadCleanupTail(bool fromFile,bool wantsOutput)
{
    ImageTest test;imageSetup(&test);installRemovalWidget(&test);
    const char* name="cleanup-tail";
    xui_resource output=(void*)(uintptr_t)1;
    int status;
    if(fromFile && wantsOutput)status=xuiDocumentImageResourceLoadFile(test.context,name,imagePath,NULL,&output);
    else if(fromFile)status=xuiDocumentImageResourceLoadFileStatus(test.context,name,imagePath,NULL);
    else if(wantsOutput)status=xuiDocumentImageResourceLoadMemory(test.context,name,pngData,pngBytes,NULL,&output);
    else status=xuiDocumentImageResourceLoadMemoryStatus(test.context,name,pngData,pngBytes,NULL);
    assert(status==XUI_OK && (!wantsOutput || !output));
    assert(test.created==1 && test.dropped==1 && !xuiResourceFind(test.context,name));
    imageFinish(&test);
}
static void asyncPollCleanupTail(void)
{
    ImageTest test;imageSetup(&test);installRemovalWidget(&test);
    xui_doc_image_request job=newRequest(&test,"cleanup-tail");waitRequest(job);
    xui_resource output=(void*)(uintptr_t)1;
    assert(xuiDocumentImageResourcePoll(job,&output)==XUI_OK && !output);
    assert(test.created==1 && test.dropped==1 && !xuiResourceFind(test.context,"cleanup-tail"));
    assert(xuiDocumentImageResourceReleaseChecked(job)==XUI_OK);
    imageFinish(&test);indexEmpty();
}
static void asyncBlockedContextClose(void)
{
    ImageTest test;imageSetup(&test);atomic_store(&test.block,1);atomic_store(&test.allow,0);
    xui_doc_image_request job=newRequest(&test,"image");waitEntered(&test,1);
    unsigned gone=0;xui_lifetime_link_t watch={0};assert(xuiContextLifetimeWatch(test.context,&watch,countGone,&gone)==XUI_OK);
    bool consumed=true;assert(xuiDestroyOwnerChecked(test.context,&consumed)==XUI_STATUS_DEFERRED && !consumed && !gone);
    assert(atomic_load(&job->cancelled) && job->worker && xrtThreadState(job->worker)==XTHREAD_RUNNING && !test.created);
    atomic_store_explicit(&test.allow,1,memory_order_release);waitRequest(job);assert(!gone);
    assert(xuiDestroyOwnerChecked(test.context,&consumed)==XUI_OK && consumed && gone==1 && !test.created);
    imageGroupFinish(&test);indexEmpty();
}
static void asyncFailureClassification(bool failedCleanup)
{
    ImageTest test;imageSetup(&test);xui_doc_image_request job=newRequest(&test,"image");waitRequest(job);
    test.loadResult=XUI_ERROR_OUT_OF_MEMORY;test.dropResult=failedCleanup ? XUI_ERROR_BACKEND_FAILED:XUI_OK;
    xui_call_scope_t outer={0};assert(xuiCallScopeBegin(test.context,&outer)==XUI_OK);
    xui_resource resource=(void*)(uintptr_t)1;
    assert(xuiDocumentImageResourcePoll(job,&resource)==XUI_ERROR_OUT_OF_MEMORY && !resource && test.created==1 && test.dropped==1 && !xrtGetError());
    assert(xuiCallScopeEnd(&outer)==(failedCleanup ? XUI_ERROR_OUT_OF_MEMORY:XUI_OK) && !xrtGetError());
    assert(xuiDocumentImageResourceReleaseChecked(job)==XUI_OK);imageFinish(&test);indexEmpty();
}
static void asyncPeerFailureLocal(void)
{
    ImageTest test;imageSetup(&test);xui_doc_image_request success=newRequest(&test,"success");
    unsigned char other[16];memcpy(other,rgba,sizeof(other));other[0]=77;void* encoded=NULL;size_t bytes=0;
    assert(xgeImageEncodePNGEx(2,2,other,8,XGE_IMAGE_STRAIGHT_ALPHA,&encoded,&bytes)==XGE_OK);
    xui_doc_image_request failure=NULL;assert(xuiDocumentImageResourceLoadMemoryAsync(test.context,"failure",encoded,bytes,NULL,&failure)==XUI_OK);
    xrtFree(encoded);waitRequest(success);waitRequest(failure);test.loadResult=XUI_ERROR_OUT_OF_MEMORY;test.failPixel=77;
    xui_call_scope_t outer={0};assert(xuiCallScopeBegin(test.context,&outer)==XUI_OK);xui_resource resource=NULL;
    assert(xuiDocumentImageResourcePoll(success,&resource)==XUI_OK && resource && !xrtGetError());
    assert(xuiCallScopeEnd(&outer)==XUI_OK && !xrtGetError());
    assert(xuiDocumentImageResourcePoll(failure,NULL)==XUI_ERROR_OUT_OF_MEMORY && !xrtGetError());
    assert(xuiDocumentImageResourceReleaseChecked(success)==XUI_OK && xuiDocumentImageResourceReleaseChecked(failure)==XUI_OK);
    imageFinish(&test);indexEmpty();
}
static void asyncPeerDiagnosticLocal(void)
{
    ImageTest test;imageSetup(&test);xui_doc_image_request success=newRequest(&test,"success"),failure=NULL;
    assert(xuiDocumentImageResourceLoadFileAsync(test.context,"failure","__xui_owned_image_missing_20261105__.png",NULL,&failure)==XUI_OK);
    waitRequest(success);waitRequest(failure);
    xui_call_scope_t outer={0};assert(xuiCallScopeBegin(test.context,&outer)==XUI_OK);xui_resource resource=NULL;
    assert(xuiDocumentImageResourcePoll(success,&resource)==XUI_OK && resource && !xrtGetError());
    assert(xuiCallScopeEnd(&outer)==XUI_OK && !xrtGetError());
    assert(xuiDocumentImageResourcePoll(failure,NULL)==XUI_DOC_ERROR_IO && xrtGetError());xrtClearError();
    assert(xuiDocumentImageResourceReleaseChecked(success)==XUI_OK && xuiDocumentImageResourceReleaseChecked(failure)==XUI_OK);
    imageFinish(&test);indexEmpty();
}
static void asyncQueuedCancellation(void)
{
    ImageTest test;imageSetup(&test);atomic_store(&test.block,1);atomic_store(&test.allow,0);
    xui_doc_image_request jobs[4];char name[8];
    for(unsigned i=0;i<4;++i){snprintf(name,sizeof(name),"job%u",i);jobs[i]=newRequest(&test,name);}
    waitEntered(&test,4);xui_doc_image_request queued=newRequest(&test,"queued");assert(!queued->started && !queued->worker);
    assert(xuiDocumentImageResourceCancel(queued)==XUI_OK && queued->terminal && !queued->encoded);
    assert(xuiDocumentImageResourceReleaseChecked(queued)==XUI_OK);
    for(unsigned i=0;i<4;++i)assert(xuiDocumentImageResourceReleaseChecked(jobs[i])==XUI_OK);
    atomic_store_explicit(&test.allow,1,memory_order_release);
    for(unsigned i=0;i<4;++i)waitRequest(jobs[i]);
    xui_call_scope_t boundary={0};assert(xuiCallScopeBegin(test.context,&boundary)==XUI_OK && xuiCallScopeEnd(&boundary)==XUI_OK);
    imageFinish(&test);indexEmpty();
}
static void asyncPeerClose(void)
{
    ImageTest test;imageSetup(&test);test.target=newRequest(&test,"target");test.peer=newRequest(&test,"peer");
    waitRequest(test.target);waitRequest(test.peer);test.uploadReentry=true;xui_resource resource=(void*)(uintptr_t)1;
    assert(xuiDocumentImageResourcePoll(test.target,&resource)==XUI_ERROR_INVALID_STATE && !resource && !test.uploadReentry);
    assert(!test.context->pOwnedManagers && !test.context->pPendingManagers && test.created==1 && test.dropped==1);
    imageFinish(&test);indexEmpty();
}
static void asyncConstructorOom(void)
{
    for(size_t budget=0;budget<24;++budget){
        ImageTest test;imageSetup(&test);xui_doc_image_request job=(void*)(uintptr_t)1;
        assert(xrtMemDebugFailAfter(budget));
        int status=xuiDocumentImageResourceLoadMemoryAsync(test.context,"image",pngData,pngBytes,NULL,&job);
        xrtMemDebugFailClear();xrtClearError();
        if(status==XUI_OK){
            assert(job);if(job->worker)waitRequest(job);
            assert(xuiDocumentImageResourceReleaseChecked(job)==XUI_OK);
        }else assert(!job);
        assert(!test.context->pOwnedManagers && !test.context->pPendingManagers);
        imageFinish(&test);indexEmpty();
    }
}
/* XGE has one creator while any graphics owner is live. Exercise the
 * rejected cross-thread create and transfer ownership after the final drop.
 * Both workers remain alive for all forty request/cancellation cycles. */
typedef struct CreatorWork {atomic_int* stage;int index;unsigned completed;} CreatorWork;
static int32 imageCreator(ptr raw)
{
    CreatorWork* work=raw;
    for(int round=0;round<40;++round){
        int first=round*3;
        if((round&1)==work->index){
            while(atomic_load_explicit(work->stage,memory_order_acquire)!=first)xrtSleep(1);
            ImageTest test;imageSetup(&test);
            xui_doc_image_request job=newRequest(&test,"image");
            atomic_store_explicit(work->stage,first+1,memory_order_release);
            while(atomic_load_explicit(work->stage,memory_order_acquire)!=first+2)xrtSleep(1);
            assert(xuiDocumentImageResourceCancel(job)==XUI_OK);waitRequest(job);
            assert(xuiDocumentImageResourcePoll(job,NULL)==XUI_DOC_ERROR_CANCELLED);
            assert(xuiDocumentImageResourceReleaseChecked(job)==XUI_OK);
            xrtClearError();imageFinish(&test);++work->completed;
            atomic_store_explicit(work->stage,first+3,memory_order_release);
        }else{
            while(atomic_load_explicit(work->stage,memory_order_acquire)!=first+1)xrtSleep(1);
            xui_context denied=(void*)(uintptr_t)1;
            assert(xuiCreate(&denied)==XUI_ERROR_INVALID_STATE && !denied);
            xrtClearError();
            atomic_store_explicit(work->stage,first+2,memory_order_release);
        }
    }
    return 0;
}
static void creatorHandoff(void)
{
    atomic_int stage=0;CreatorWork work[2]={{&stage,0,0},{&stage,1,0}};xthread* threads[2];
    for(unsigned i=0;i<2;++i){threads[i]=xrtThreadCreate(imageCreator,&work[i],0);assert(threads[i]);}
    for(unsigned i=0;i<2;++i){assert(xrtThreadWaitFor(threads[i],20000)==XWAIT_OK && xrtThreadExitCode(threads[i])==0 && work[i].completed==20);xrtThreadDestroy(threads[i]);}
    indexEmpty();
}
int main(void)
{
    const xge_host_xrt_contract_t contract=XGE_HOST_XRT_LOCAL_CONTRACT_INIT;
    assert(xgeHostXrtBind(&contract,resolve,NULL,NULL)==XGE_HOST_XRT_OK && xrtMemDebugEnable(true));
    xmemdebugsnapshot before,after;xrtMemDebugSnapshot(&before);
    assert(xgeImageEncodePNGEx(2,2,rgba,8,XGE_IMAGE_STRAIGHT_ALPHA,&pngData,&pngBytes)==XGE_OK && pngData && pngBytes);
    xfile fixture=xrtFileTemp(NULL,"xui-owned-image-",".png",&imagePath);
    assert(fixture && imagePath && xrtClose(fixture) && xrtFileWriteAll(imagePath,(xbytesview){pngData,pngBytes}));
    syncRoundTrip(false);syncRoundTrip(true);syncFailures();syncReentrantContextClose(false);syncReentrantContextClose(true);
    syncLoadCleanupTail(false,true);syncLoadCleanupTail(true,true);syncLoadCleanupTail(false,false);syncLoadCleanupTail(true,false);
    asyncRoundTrip(false);asyncRoundTrip(true);asyncPollCurrentGeneration();asyncPollCleanupTail();
    asyncFailureClassification(false);asyncFailureClassification(true);asyncPeerFailureLocal();asyncPeerDiagnosticLocal();
    asyncBlockedContextClose();asyncQueuedCancellation();asyncPeerClose();asyncConstructorOom();creatorHandoff();
    assert(xrtFileDelete(imagePath));xrtFree(imagePath);
    xrtFree(pngData);xrtClearError();xrtMemDebugSnapshot(&after);assert(before.LiveCount==after.LiveCount && before.LiveBytes==after.LiveBytes);
    puts("Document images: actual Surface register/read pin + checked first NULL; native worker cancel/context retirement/reentry and 40 creator handoffs balanced");return 0;
}
