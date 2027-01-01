#ifdef _WIN32
#include <objbase.h>
#endif
static int __xgeSceneFrame(void);
static int __xgeSceneClear(void);
static bool g_xgeSceneStepping;
static void __xgeTextureUploadQueueFree(void);
static void __xgeFrameStatsRecordTime(double fSeconds);
static void __xgeRenderCommandReset(void);
static void __xgeRenderCommandUnit(void);
static int __xgeRenderCommandFlush(void);
static int __xgeFrameWithDelta(float fDelta);
static xspinlock g_xgeQuitSpin=XRT_SPIN_INIT;
static xge_quit_request_proc g_xgeQuitProc;
static void* g_xgeQuitUser;
static xge_callback_node_t* g_xgeQuitOwner;
static bool g_xgeQuitDispatching;
static xspinlock g_xgeFrameSpin=XRT_SPIN_INIT;
static xge_scene_proc g_xgeFrameProc;
static void* g_xgeFrameUser;
static xge_callback_node_t* g_xgeFrameOwner;
static bool g_xgeFrameDispatching;
static xge_callback_run_outcome_t* g_xgeFrameRun;
static uint64 g_xgeFrameRunThread;
/* Independent of callbacks: an initialized engine can retain commands and
 * owned data even when no language callback is registered. */
static xge_callback_owner_t g_xgeEngineCode;
static char* g_xgeTitle;
/* Logical Unit may precede the event loop's physical context teardown. Keep
 * the resolver and engine code until that boundary, or an OS-close retry. */
static bool g_xgeUnitPending;
static xatomicptr g_xgeOptionalVectorCacheCleanup;

/* Global SVG cache use publishes its cleanup from the feature module. */
static void __xgeVectorCacheCleanup(void)
{
    void (*cleanup)(void)=(void (*)(void))xrtAtomicPtrExchange(
        &g_xgeOptionalVectorCacheCleanup,NULL,XMEMORY_ACQ_REL);
    if(cleanup)cleanup();
}

static int __xgeUnitRetireCode(void)
{
    g_xgeUnitPending=true;
    int result=__xgeGraphicsLibraryRetire();
    if(result!=XGE_OK)return result;
    g_xgeUnitPending=false;
    xge_callback_owner_t code=g_xgeEngineCode;
    g_xgeEngineCode=(xge_callback_owner_t){0};
    /* The resident Drop hook protects the complete native return tail. */
    return __xgeCallbackOwnerDrop(code);
}

static void __xgeUnitBackendEnded(void)
{
    if(!g_xgeUnitPending){
        __xgeGraphicsBackendEnded(&g_xgeGraphicsLifetime,g_xge.bInitialized!=0);
        return;
    }
    /* BackendEnding already closed graphics admission. Keep callback/init
     * admission closed as well across an arbitrary final code-owner Drop. */
    xrtAtomic32Store(&g_xgeCallbackShutdown,1,XMEMORY_RELEASE);
    xerror* previous=xrtTakeError();xerror* first=NULL;int result=XGE_OK;
    __xgeCallbackOutcome(__xgeUnitRetireCode(),&result,&first);
    __xgeGraphicsBackendEnded(&g_xgeGraphicsLifetime,g_xge.bInitialized!=0);
    if(g_xgeUnitPending)__xgeGraphicsCloseFinish(&g_xgeGraphicsLifetime,true);
    xrtAtomic32Store(&g_xgeCallbackShutdown,0,XMEMORY_RELEASE);
    if(result!=XGE_OK){xrtErrorFree(previous);xrtSetErrorTake(first);}
    else xrtSetErrorTake(previous);
    __xgeFrameRunFailure(result);
}

uint64_t xgeInternalTransferThreadId(void)
{
    uint64_t thread=xrtAtomic64Load(&g_xgeTransferUiThread,XMEMORY_ACQUIRE);
    if(thread)return thread;
    /* Manual hosts can pump queued input before the native backend starts.
     * Only the thread that completed Init may install the XUI back-link. */
    (void)xrtSpinLock(&g_xgeGraphicsLifetime.lock);
    if(g_xgeGraphicsLifetime.phase==XGE_GRAPHICS_READY && !g_xgeGraphicsLifetime.closing &&
       g_xge.objDesc.iRunMode==XGE_RUN_MANUAL)
        thread=g_xgeGraphicsLifetime.creatorThread;
    (void)xrtSpinUnlock(&g_xgeGraphicsLifetime.lock);
    return thread;
}

int xgeInit(const xge_desc_t* pDesc)
{return xgeInitWithCode(pDesc,NULL);}

int xgeInitWithCode(const xge_desc_t* pDesc,const xge_callback_owner_t* codeOwner)
{
	xge_desc_t objDesc;
	if(!__xgeCallbackOwnerValid(codeOwner))return XGE_ERROR_INVALID_ARGUMENT;
	if(xrtAtomic32Load(&g_xgeCallbackShutdown,XMEMORY_ACQUIRE))return XGE_ERROR_INVALID_STATE;
    int graphicsAdmission=__xgeGraphicsInitBegin(&g_xgeGraphicsLifetime);
    if(graphicsAdmission!=XGE_OK)return graphicsAdmission;
	xge_callback_owner_t code=codeOwner ? *codeOwner:(xge_callback_owner_t){0};
	bool held=false;int status=__xgeCallbackOwnerHold(code,&held);
	char* title=NULL;
	if(status!=XGE_OK)goto rollback;

	__xgeConfigureGraphicsProcessStartup();
	/* Preloaded CPU textures retain their queued addresses across Init. */
	xge_texture_upload_node_t* uploads=g_xge.pTextureUploadHead;
	xge_texture_upload_node_t* uploadTail=g_xge.pTextureUploadTail;
	int textureCount=g_xge.iTextureCount;uint64_t textureBytes=g_xge.iTextureMemoryBytes;
#if XGE_ENABLE_TEXT
	/* Preserve Init's reset semantics without racing fallback snapshots or
	 * leaking a CPU fallback configured before engine initialization. */
	xrtSpinLock(&g_xgeFontFallbackSpin);
	xge_font_t previousFallback=g_xge.tFallbackFont;
#endif
	memset(&g_xge, 0, sizeof(g_xge));
	g_xge.pTextureUploadHead=uploads;g_xge.pTextureUploadTail=uploadTail;
	g_xge.iTextureCount=textureCount;g_xge.iTextureMemoryBytes=textureBytes;
#if XGE_ENABLE_TEXT
	xrtSpinUnlock(&g_xgeFontFallbackSpin);
	xgeFontFree(&previousFallback);
#endif
	memset(&objDesc, 0, sizeof(objDesc));

	if ( pDesc != NULL ) {
		objDesc = *pDesc;
	}
	if ( objDesc.iWidth <= 0 ) {
		objDesc.iWidth = 800;
	}
	if ( objDesc.iHeight <= 0 ) {
		objDesc.iHeight = 600;
	}
	if ( objDesc.sTitle == NULL ) {
		objDesc.sTitle = "XGE";
	}
	if ( (objDesc.iRunMode != XGE_RUN_GAME_LOOP) && (objDesc.iRunMode != XGE_RUN_MANUAL) ) {
		objDesc.iRunMode = XGE_RUN_GAME_LOOP;
	}
	if ( objDesc.iTargetFPS <= 0 ) {
		objDesc.iTargetFPS = 60;
	}
	size_t titleBytes=strlen(objDesc.sTitle)+1;
	title=xrtMalloc(titleBytes);
	if(!title){status=XGE_ERROR_OUT_OF_MEMORY;goto rollback;}
	memcpy(title,objDesc.sTitle,titleBytes);objDesc.sTitle=title;

	if ( !__xgeInputEventQueueReserve(XGE_INPUT_EVENT_QUEUE_INITIAL_CAPACITY) ) {
		__xgeLogError("input", "Ordered input queue allocation failed.");
		status=XGE_ERROR_OUT_OF_MEMORY;goto rollback;
	}

	g_xgeEngineCode=code;g_xgeTitle=title;
	g_xge.objDesc = objDesc;
	g_xge.iWidth = objDesc.iWidth;
	g_xge.iHeight = objDesc.iHeight;
	g_xge.iWindowWidth = objDesc.iWidth;
	g_xge.iWindowHeight = objDesc.iHeight;
	g_xge.iFramebufferWidth = objDesc.iWidth;
	g_xge.iFramebufferHeight = objDesc.iHeight;
	g_xge.fDpiScale = 1.0f;
	g_xge.tPlatformRuntime.iWindowWidth = objDesc.iWidth;
	g_xge.tPlatformRuntime.iWindowHeight = objDesc.iHeight;
	g_xge.tPlatformRuntime.iFramebufferWidth = objDesc.iWidth;
	g_xge.tPlatformRuntime.iFramebufferHeight = objDesc.iHeight;
	g_xge.tPlatformRuntime.fDpiScale = 1.0f;
	g_xge.iClearColor = XGE_COLOR_RGBA(0, 0, 0, 255);
	g_xge.iCursor = XGE_CURSOR_ARROW;
	g_xge.iBlend = XGE_BLEND_ALPHA;
	g_xge.fDelta = 1.0f / 60.0f;
	g_xge.fStartTime = xrtTimer();
	g_xge.fManualFrameLastTime = g_xge.fStartTime;
	g_xge.bManualFrameTimeValid = 1;
	g_xge.fFPSLastTime = g_xge.fStartTime;
	g_xge.iFPS = objDesc.iTargetFPS;
	g_xge.tPlatformBackend = xgePlatformBackendDefault();
	g_xge.tGraphicsBackend = xgeGraphicsBackendDefault();
	g_xge.tGpuCaps.iBackend = g_xge.tGraphicsBackend.iType;
	g_xge.iSceneUpdateMode = XGE_UPDATE_VARIABLE;
	g_xge.iSceneMaxUpdates = 1;
	g_xge.fSceneFixedStep = 1.0f / 60.0f;
	g_xge.iImeMode = XGE_IME_MODE_COMPOSITION;
#if XGE_ENABLE_2D
	g_xge.tCamera = xgeCameraDefault((float)objDesc.iWidth, (float)objDesc.iHeight);
#endif
#ifndef XGE_NO_AUDIO
	g_xge.tAudioListener.tForward.fZ = -1.0f;
	g_xge.tAudioListener.tUp.fY = 1.0f;
#endif
	g_xge.bInitialized = 1;
	g_xge.bRunning = 1;
	g_xge.bRenderRequested = 1;
    __xgeGraphicsInitialized(&g_xgeGraphicsLifetime);
	return XGE_OK;
rollback:
	{
		xerror* first=xrtTakeError();xrtFree(title);
		/* Keep initialization admission closed while arbitrary Drop runs. */
		if(held)__xgeCallbackOutcome(__xgeCallbackOwnerDrop(code),&status,&first);
		__xgeGraphicsInitAbort(&g_xgeGraphicsLifetime);xrtSetErrorTake(first);
		return status;
	}
}

void xgeUnit(void)
{
	int result=xgeUnitChecked();
	if(result!=XGE_OK && !xrtGetError())xrtSetErrorKind(XERR_STATE);
}

static int __xgeUnitError(int status,const char* message)
{
    if(!xrtGetError()){
        xerrordesc error={0};error.Kind=XERR_STATE;error.Domain="xge.cleanup";
        error.Code=status;error.Operation="xgeUnitChecked";error.Message=message;
        xerror* diagnostic=xrtErrorBuild(&error);
        if(diagnostic)xrtSetErrorTake(diagnostic);
    }
    return status;
}

static int __xgeUnitAdmissionError(int status,xge_graphics_shutdown_blockers blockers)
{
    if(status!=XGE_ERROR_BUSY)
        return __xgeUnitError(status,"xge.unit() must run on the graphics owner thread");
    if(blockers.lifecycleActive)
        return __xgeUnitError(status,"xge.unit() cannot run while XGE is being initialized or shut down");
    char message[256];
    if(blockers.fonts)
        snprintf(message,sizeof(message),
            "xge.unit() blocked by %llu live Font(s), %llu other graphics and %llu audio resource(s); call Font.close() and release remaining resources before retrying",
            (unsigned long long)blockers.fonts,(unsigned long long)blockers.otherGraphics,
            (unsigned long long)blockers.audio);
    else
        snprintf(message,sizeof(message),
            "xge.unit() blocked by %llu live graphics and %llu audio resource(s); close them before retrying",
            (unsigned long long)blockers.otherGraphics,(unsigned long long)blockers.audio);
    return __xgeUnitError(status,message);
}

int xgeUnitChecked(void)
{
	int i;
	uint32 expected=0;
	(void)xrtSpinLock(&g_xgeFrameSpin);
	bool busyFrame=g_xgeFrameDispatching || (g_xgeFrameRun && g_xgeFrameRunThread!=xrtThreadCurrentId());
    if(busyFrame || xrtAtomic32Load(&g_xgeCallbackShutdown,XMEMORY_ACQUIRE)){
        (void)xrtSpinUnlock(&g_xgeFrameSpin);return XGE_ERROR_INVALID_STATE;
    }
#if XGE_ENABLE_EMOJI
    (void)xrtSpinLock(&g_xgeGraphicsLifetime.lock);
    bool needsCurrent=g_xgeGraphicsLifetime.phase==XGE_GRAPHICS_RUNNING ||
        g_xgeGraphicsLifetime.phase==XGE_GRAPHICS_ATTACHING;
    (void)xrtSpinUnlock(&g_xgeGraphicsLifetime.lock);
    if(!needsCurrent)__xgeEmojiDrainRetired();
#endif
    xge_graphics_shutdown_blockers blockers={0};
    int graphicsAdmission=__xgeGraphicsCloseBegin(&g_xgeGraphicsLifetime,&blockers);
    if(graphicsAdmission!=XGE_OK){
        (void)xrtSpinUnlock(&g_xgeFrameSpin);
        return __xgeUnitAdmissionError(graphicsAdmission,blockers);
    }
	bool shutdown=!busyFrame && xrtAtomic32CompareExchange(&g_xgeCallbackShutdown,&expected,1,XMEMORY_ACQ_REL,XMEMORY_ACQUIRE);
	(void)xrtSpinUnlock(&g_xgeFrameSpin);
	if(!shutdown){__xgeGraphicsCloseAbort(&g_xgeGraphicsLifetime);return XGE_ERROR_INVALID_STATE;}
	if(xrtAtomic64Load(&g_xgeCallbackActivity,XMEMORY_ACQUIRE) || !xgePassIsIdle()){
		xrtAtomic32Store(&g_xgeCallbackShutdown,0,XMEMORY_RELEASE);
        __xgeGraphicsCloseAbort(&g_xgeGraphicsLifetime);return XGE_ERROR_INVALID_STATE;
	}
	bool initialized=g_xge.bInitialized!=0;
	xerror* previous=xrtTakeError();xerror* first=NULL;int result=XGE_OK;
    if(initialized){
        __xgeCallbackOutcome(__xgeSceneClear(),&result,&first);
        if(result!=XGE_OK){
            __xgeGraphicsCloseAbort(&g_xgeGraphicsLifetime);
            xrtAtomic32Store(&g_xgeCallbackShutdown,0,XMEMORY_RELEASE);
            xrtErrorFree(previous);xrtSetErrorTake(first);return result;
        }
    }
#define XGE_UNIT_STEP(Operation) do{(void)(Operation);__xgeCallbackOutcome(XGE_OK,&result,&first);}while(0)
	/* Clear pre-init registrations as well, without starting a graphics backend.
	 * Ending admission prevents arbitrary owner Drop from reinitializing the
	 * engine or republishing quit/drag callbacks halfway through teardown. */
	g_xge.bInitialized=0;
	__xgeCallbackOutcome(xgeSetFrameCallbackOwned(NULL,NULL,NULL),&result,&first);
	__xgeCallbackOutcome(xgeSetQuitRequestCallbackOwned(NULL,NULL,NULL),&result,&first);
	__xgeCallbackOutcome(xgeDragEventCallbackSetOwned(NULL,NULL,NULL),&result,&first);
	__xgeCallbackOutcome(__xgeDragDropUnit(),&result,&first);
#if defined(_WIN32) || defined(_WIN64)
	__xgeImeWin32ResetStartupState();
	__xgeCallbackOutcome(__xgeImeRetireTextClient(),&result,&first);
#endif
	__xgeCallbackOutcome(__xgeMiniProgramUnit(true),&result,&first);
	__xgeCallbackOutcome(xgeResourceProviderClearChecked(),&result,&first);
#if XGE_ENABLE_AUDIO
	/* Configuration may precede Init. Clear it even on a cold Unit; immutable
	 * snapshots held by in-flight readers release their own references later. */
	XGE_UNIT_STEP(xgeSoundFallbackClear());
#endif
	if(!initialized){
		XGE_UNIT_STEP(__xgeVectorCacheCleanup());
#if XGE_ENABLE_EMOJI
		XGE_UNIT_STEP(__xgeEmojiGlobalClear());
#endif
		goto finish;
	}
	g_xge.bRunning = 0;
#if XGE_ENABLE_2D
	XGE_UNIT_STEP(__xgeRenderThreadJoin());
#endif
#if XGE_ENABLE_2D
	XGE_UNIT_STEP(__xgeRenderCommandUnit());
#endif
#if XGE_ENABLE_2D
	XGE_UNIT_STEP(__xgeShapeAutoBatchReset());
#endif
	XGE_UNIT_STEP(__xgeBuiltinRenderersReset());
	XGE_UNIT_STEP(__xgeTextureUploadQueueFree());
#if XGE_ENABLE_EMOJI
	XGE_UNIT_STEP(__xgeEmojiGlobalClear());
#endif
	XGE_UNIT_STEP(__xgeVectorCacheCleanup());
	XGE_UNIT_STEP(xgeTextureFallbackClear());
#if XGE_ENABLE_TEXT
	XGE_UNIT_STEP(xgeFontFallbackClear());
#endif
#if XGE_ENABLE_AUDIO
	XGE_UNIT_STEP(__xgeAudioUnit());
#endif
	#if defined(_WIN32) || defined(_WIN64)
		XGE_UNIT_STEP(__xgeWin32ClipboardOwnerRelease());
	#endif
	if ( g_xge.sClipboardText != NULL ) {
		xrtFree(g_xge.sClipboardText);
		g_xge.sClipboardText = NULL;
		g_xge.iClipboardTextCapacity = 0u;
		g_xge.iClipboardSequence = 0u;
		g_xge.iClipboardCacheValid = 0;
	}
	for ( i = 0; i < g_xge.iImeQueueCount; i++ ) {
		if ( g_xge.pImeQueue[i].sText != NULL ) xrtFree(g_xge.pImeQueue[i].sText);
	}
	if ( g_xge.pImeQueue != NULL ) {
		xrtFree(g_xge.pImeQueue);
		g_xge.pImeQueue = NULL;
		g_xge.iImeQueueCount = 0;
		g_xge.iImeQueueCapacity = 0;
	}
	if ( g_xge.sImeEventText != NULL ) {
		xrtFree(g_xge.sImeEventText);
		g_xge.sImeEventText = NULL;
	}
	XGE_UNIT_STEP(__xgeInputEventQueueUnit());
	__xgeCallbackOutcome(xgeLogFlush(),&result,&first);
	__xgeCallbackOutcome(XGE_OK,&result,&first);
finish:
    xrtFree(g_xgeTitle);g_xgeTitle=NULL;g_xge.objDesc.sTitle=NULL;
    if(g_xge.bSokolRunning)g_xgeUnitPending=true;
    else __xgeCallbackOutcome(__xgeUnitRetireCode(),&result,&first);
    /* A failed library close retains the exact handle AND its code owner.
     * CLOSED blocks reinitialization until a creator-thread Unit retry. */
    __xgeGraphicsCloseFinish(&g_xgeGraphicsLifetime,g_xge.bSokolRunning!=0 || g_xgeUnitPending);
	xrtAtomic32Store(&g_xgeCallbackShutdown,0,XMEMORY_RELEASE);
	if(result!=XGE_OK){xrtErrorFree(previous);xrtSetErrorTake(first);}
	else xrtSetErrorTake(previous);
	__xgeFrameRunFailure(result);
	#undef XGE_UNIT_STEP
	return result;
}

uint64_t xgeGraphicsOwnedResourceCount(void)
{return __xgeGraphicsOwnerCount(&g_xgeGraphicsLifetime);}
int xgeInternalGraphicsOwnerAcquire(void)
{return __xgeGraphicsOwnerAcquire(&g_xgeGraphicsLifetime);}
int xgeInternalGraphicsOwnerRelease(void)
{return __xgeGraphicsOwnerRelease(&g_xgeGraphicsLifetime);}

void xgeMemoryFree(void* pData)
{
	if ( pData != NULL ) {
		xrtFree(pData);
	}
}

int xgeSetFrameCallbackOwned(xge_scene_proc proc,void* user,const xge_callback_owner_t* owner)
{
	if(proc && xrtAtomic32Load(&g_xgeCallbackShutdown,XMEMORY_ACQUIRE))return XGE_ERROR_INVALID_STATE;
	xge_callback_node_t* next=NULL;int result=__xgeCallbackNodePrepare(proc!=NULL,false,owner,&next);
	if(result!=XGE_OK)return result;
	(void)xrtSpinLock(&g_xgeFrameSpin);
	if(proc && xrtAtomic32Load(&g_xgeCallbackShutdown,XMEMORY_ACQUIRE)){
		(void)xrtSpinUnlock(&g_xgeFrameSpin);(void)__xgeCallbackNodeRelease(next);return XGE_ERROR_INVALID_STATE;
	}
	xge_callback_node_t* old=g_xgeFrameOwner;g_xgeFrameOwner=next;
	g_xgeFrameProc=proc;g_xgeFrameUser=proc ? user:NULL;
	(void)xrtSpinUnlock(&g_xgeFrameSpin);return __xgeCallbackNodeRelease(old);
}
static int __xgeFrameCallbackInvoke(int* output,bool* configured)
{
	if(!output || !configured)return XGE_ERROR_INVALID_ARGUMENT;
	if(xrtAtomic32Load(&g_xgeCallbackShutdown,XMEMORY_ACQUIRE))return XGE_ERROR_INVALID_STATE;
	(void)xrtSpinLock(&g_xgeFrameSpin);
	if(g_xgeFrameDispatching || xrtAtomic32Load(&g_xgeCallbackShutdown,XMEMORY_ACQUIRE) ||
		(g_xgeFrameRun && g_xgeFrameRunThread!=xrtThreadCurrentId())){
		(void)xrtSpinUnlock(&g_xgeFrameSpin);return XGE_ERROR_INVALID_STATE;
	}
	xge_scene_proc proc=g_xgeFrameProc;void* user=g_xgeFrameUser;xge_callback_node_t* node=g_xgeFrameOwner;
	if(!__xgeCallbackNodePin(node)){(void)xrtSpinUnlock(&g_xgeFrameSpin);return XGE_ERROR_INVALID_STATE;}
	g_xgeFrameDispatching=true;
	(void)xrtSpinUnlock(&g_xgeFrameSpin);
	xge_callback_snapshot_t snapshot={0};int status=__xgeCallbackSnapshotBegin(node,false,&snapshot);int frame=0;
	if(status==XGE_OK){
		if(proc)frame=proc(user);
		int outcome=frame<0 ? frame:XGE_OK;xerror* first=outcome!=XGE_OK ? xrtTakeError():NULL;
		__xgeCallbackOutcome(XGE_OK,&outcome,&first);
		__xgeCallbackOutcome(__xgeCallbackSnapshotEnd(&snapshot),&outcome,&first);
		xrtSetErrorTake(first);status=outcome;
	}
	(void)xrtSpinLock(&g_xgeFrameSpin);g_xgeFrameDispatching=false;(void)xrtSpinUnlock(&g_xgeFrameSpin);
	if(status==XGE_OK){*output=frame;*configured=proc!=NULL;}
	return status;
}
static void __xgeFrameRunFailure(int status)
{
	if(status>=0)return;
	(void)xrtSpinLock(&g_xgeFrameSpin);
	xge_callback_run_outcome_t* outcome=g_xgeFrameRunThread==xrtThreadCurrentId() ? g_xgeFrameRun:NULL;
	(void)xrtSpinUnlock(&g_xgeFrameSpin);
	/* The owning Run thread is still executing its synchronous event-loop
	 * callback/cleanup, so its stack record cannot disappear before return.
	 * Arbitrary public dispatch errors caught by a callback are not recorded. */
	__xgeCallbackRunRemember(outcome,status);
}
int xgeFrameCallbackDispatchChecked(int* output)
{bool configured=false;return __xgeFrameCallbackInvoke(output,&configured);}
int xgeRun(xge_scene_proc procFrame,void* user)
{return xgeRunOwned(procFrame,user,NULL);}
int xgeRunOwned(xge_scene_proc procFrame, void* pUser,const xge_callback_owner_t* owner)
{return xgeRunOwnedWithTransfer(procFrame,pUser,owner,NULL);}
int xgeRunOwnedWithTransfer(xge_scene_proc procFrame,void* pUser,const xge_callback_owner_t* owner,const xn_transfer_services_v1* services)
{
#if !defined(__ANDROID__) && !(defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
	sapp_desc objDesc;
#endif
#if (defined(_WIN32) || defined(_WIN64)) && !defined(__ANDROID__) && !(defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
	UINT iOldErrorMode;
#endif

    int graphicsAdmission=__xgeGraphicsRunCheck(&g_xgeGraphicsLifetime);
    if(graphicsAdmission!=XGE_OK)return graphicsAdmission;
	if ( g_xge.bInitialized == 0 ) return XGE_ERROR_NOT_INITIALIZED;
	xge_transfer_run_scope_t transfer={0};
	int admission=__xgeTransferRunBegin(&transfer,services);if(admission!=XGE_OK)return admission;
	xge_callback_run_outcome_t outcome={0};
	(void)xrtSpinLock(&g_xgeFrameSpin);
	if(g_xgeFrameRun || g_xgeFrameDispatching || xrtAtomic32Load(&g_xgeCallbackShutdown,XMEMORY_ACQUIRE)){
		(void)xrtSpinUnlock(&g_xgeFrameSpin);__xgeTransferRunEnd(&transfer);return XGE_ERROR_INVALID_STATE;
	}
	g_xgeFrameRun=&outcome;g_xgeFrameRunThread=xrtThreadCurrentId();(void)xrtSpinUnlock(&g_xgeFrameSpin);
	int result=xgeSetFrameCallbackOwned(procFrame,pUser,owner);
	if(result!=XGE_OK)goto finish;
	if(!g_xge.bInitialized){result=XGE_ERROR_INVALID_STATE;goto finish;}
	if ( g_xge.objDesc.iRunMode == XGE_RUN_MANUAL ) {
		goto finish;
	}
#if defined(__ANDROID__) || (defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
	goto finish;
#else
	objDesc = __xgeMakeSokolDesc();
#if defined(_WIN32) || defined(_WIN64)
	iOldErrorMode = SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX | SEM_NOGPFAULTERRORBOX);
	SetErrorMode(iOldErrorMode | SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX | SEM_NOGPFAULTERRORBOX);
#if XGE_ENABLE_XUI
	/* A screen reader can query the HWND as soon as Sokol shows it. Establish
	 * its STA before that first query, not just when XUI binds on frame one. */
	HRESULT uiApartment = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
#endif
#endif
	sapp_run(&objDesc);
#if defined(_WIN32) || defined(_WIN64)
#if XGE_ENABLE_XUI
	if (SUCCEEDED(uiApartment)) CoUninitialize();
#endif
	SetErrorMode(iOldErrorMode);
#endif
#endif
finish:
	__xgeCallbackRunRemember(&outcome,result);
	(void)xrtSpinLock(&g_xgeFrameSpin);g_xgeFrameRun=NULL;g_xgeFrameRunThread=0;(void)xrtSpinUnlock(&g_xgeFrameSpin);
	__xgeTransferRunEnd(&transfer);
	return outcome.iFirstStatus ? __xgeCallbackRunTake(&outcome):result;
}

void xgeSetQuitRequestCallback(xge_quit_request_proc proc, void* pUser)
{
	int result=xgeSetQuitRequestCallbackOwned(proc,pUser,NULL);
	if(result!=XGE_OK && !xrtGetError())xrtSetErrorKind(XERR_STATE);
}

int xgeSetQuitRequestCallbackOwned(xge_quit_request_proc proc,void* pUser,const xge_callback_owner_t* owner)
{
	if(proc && xrtAtomic32Load(&g_xgeCallbackShutdown,XMEMORY_ACQUIRE))return XGE_ERROR_INVALID_STATE;
	xge_callback_node_t* next=NULL;int result=__xgeCallbackNodePrepare(proc!=NULL,false,owner,&next);
	if(result!=XGE_OK)return result;
	(void)xrtSpinLock(&g_xgeQuitSpin);
	if(proc && xrtAtomic32Load(&g_xgeCallbackShutdown,XMEMORY_ACQUIRE)){
		(void)xrtSpinUnlock(&g_xgeQuitSpin);(void)__xgeCallbackNodeRelease(next);return XGE_ERROR_INVALID_STATE;
	}
	xge_callback_node_t* old=g_xgeQuitOwner;g_xgeQuitOwner=next;
	g_xgeQuitProc=proc;g_xgeQuitUser=proc ? pUser:NULL;
	(void)xrtSpinUnlock(&g_xgeQuitSpin);return __xgeCallbackNodeRelease(old);
}

int xgeQuitRequestDispatch(int* output)
{
	if(!output)return XGE_ERROR_INVALID_ARGUMENT;
	if(xrtAtomic32Load(&g_xgeCallbackShutdown,XMEMORY_ACQUIRE))return XGE_ERROR_INVALID_STATE;
	(void)xrtSpinLock(&g_xgeQuitSpin);
	if(g_xgeQuitDispatching){(void)xrtSpinUnlock(&g_xgeQuitSpin);*output=0;return XGE_OK;}
	xge_quit_request_proc proc=g_xgeQuitProc;void* user=g_xgeQuitUser;xge_callback_node_t* node=g_xgeQuitOwner;
	if(!__xgeCallbackNodePin(node)){(void)xrtSpinUnlock(&g_xgeQuitSpin);return XGE_ERROR_INVALID_STATE;}
	g_xgeQuitDispatching=true;(void)xrtSpinUnlock(&g_xgeQuitSpin);
	xge_callback_snapshot_t snapshot={0};int result=__xgeCallbackSnapshotBegin(node,false,&snapshot);int allow=1;
	if(result==XGE_OK){if(proc)allow=proc(user)!=0;result=__xgeCallbackSnapshotEnd(&snapshot);}
	(void)xrtSpinLock(&g_xgeQuitSpin);g_xgeQuitDispatching=false;(void)xrtSpinUnlock(&g_xgeQuitSpin);
	if(result==XGE_OK)*output=allow;
	return result;
}

int xgeRequestQuitChecked(int* output)
{
	if(!output)return XGE_ERROR_INVALID_ARGUMENT;
	if(!g_xge.bInitialized)return XGE_ERROR_INVALID_STATE;
	int allow=0;int result=xgeQuitRequestDispatch(&allow);
	if(result!=XGE_OK)return result;
	if(allow)xgeQuit();
	*output=allow;return XGE_OK;
}

int xgeRequestQuit(void)
{
	if(!g_xge.bInitialized)return 0;
	int allow=0;int result=xgeRequestQuitChecked(&allow);
	if(result!=XGE_OK && !xrtGetError())xrtSetErrorKind(XERR_STATE);
	return result==XGE_OK ? allow:0;
}

void xgeQuit(void)
{
	g_xge.bRunning = 0;
	if ( g_xge.bSokolRunning ) {
		sapp_quit();
	}
}

void xgeRenderRequest(void)
{
	__xgeRenderRequestInternal();
}

void xgeRenderRequestAfter(float fDelaySeconds)
{
	double fDeadline;

	if ( g_xge.bInitialized == 0 || !isfinite(fDelaySeconds) ) return;
	if ( fDelaySeconds <= 0.0f ) {
		__xgeRenderRequestInternal();
		return;
	}
	if ( (g_xge.objDesc.iFlags & XGE_INIT_ON_DEMAND) == 0 ) return;
	fDeadline = xrtTimer() + (double)fDelaySeconds;
	if ( g_xge.fOnDemandRenderDeadline <= 0.0 || fDeadline < g_xge.fOnDemandRenderDeadline ) {
		g_xge.fOnDemandRenderDeadline = fDeadline;
	}
}

static int __xgeFrameWithDelta(float fDelta)
{
	int iRet;
	double fFrameStart;

	if ( g_xge.bInitialized == 0 ) {
		return XGE_ERROR_NOT_INITIALIZED;
	}
	if ( g_xge.bRunning == 0 ) {
		return 0;
	}
#if XGE_ENABLE_EMOJI
	__xgeEmojiDrainRetired();
#endif
	fFrameStart = xrtTimer();
#if XGE_ENABLE_2D
	__xgeRenderCommandReset();
#endif
#if XGE_ENABLE_2D
	__xgeShapeAutoBatchReset();
#endif
	__xgeFrameStatsBeginFrame();
	g_xge.iFrameCount++;
	g_xge.tFrameStats.iFrameCount++;
	g_xge.fDelta = (isfinite(fDelta) && fDelta >= 0.0f) ? fDelta : 0.0f;
	if ( g_xge.fDelta > 0.0f ) {
		double fFPS = 1.0 / (double)g_xge.fDelta;
		g_xge.iFPS = fFPS >= (double)INT_MAX ? INT_MAX : (int)(fFPS + 0.5);
	} else {
		g_xge.iFPS = 0;
	}
	xgeTextureUploadFlush();
	bool configured=false;
	int frameStatus=__xgeFrameCallbackInvoke(&iRet,&configured);
	if(frameStatus!=XGE_OK){__xgeFrameRunFailure(frameStatus);xgeQuit();return frameStatus;}
	if(configured){
		if ( iRet != 0 ) {
			xgeQuit();
			return iRet;
		}
	} else {
		iRet = __xgeSceneFrame();
		if ( iRet != 0 ) {
			__xgeFrameRunFailure(iRet);
			xgeQuit();
			return iRet;
		}
	}
	__xgeInputBeginFrame();
	if ( g_xge.bRenderActive != 0 ) {
		(void)xgeFlush();
		g_xge.bRenderActive = 0;
	}
	__xgeFrameStatsRecordTime(xrtTimer() - fFrameStart);
	return 1;
}

int xgeFrame(void)
{
	double fNow;
	double fDelta;
	if ( g_xgeSceneStepping ) return XGE_ERROR_BUSY;

	if ( g_xge.bInitialized == 0 ) {
		return XGE_ERROR_NOT_INITIALIZED;
	}
	if ( g_xge.objDesc.iRunMode != XGE_RUN_MANUAL ) {
		return XGE_ERROR_UNSUPPORTED;
	}
    int access=__xgeGraphicsManualFrameAccess(&g_xgeGraphicsLifetime);
	if(access!=XGE_OK)return access;
	fNow = xrtTimer();
	fDelta = g_xge.bManualFrameTimeValid ? fNow - g_xge.fManualFrameLastTime :
		1.0 / (double)g_xge.objDesc.iTargetFPS;
	g_xge.fManualFrameLastTime = fNow;
	g_xge.bManualFrameTimeValid = 1;
	return __xgeFrameWithDelta((float)fDelta);
}

void xgeFrameStatsReset(void)
{
	memset(&g_xge.tFrameStats, 0, sizeof(g_xge.tFrameStats));
}

xge_frame_stats_t xgeFrameStatsGet(void)
{
	xge_frame_stats_t tStats;

	memset(&tStats, 0, sizeof(tStats));
	if ( g_xge.bInitialized == 0 ) {
		return tStats;
	}
	tStats = g_xge.tFrameStats;
	tStats.iDirtyRectCount = g_xge.iDirtyRectCount;
	return tStats;
}

static int __xgeSurfaceDirtyGenerationGet(void)
{
	if ( g_xge.bInitialized == 0 ) {
		return 0;
	}
	return g_xge.iSurfaceDirtyGeneration;
}

int xgeLogSetLevel(int iLevel)
{
	if ( __xgeLogLevelValid(iLevel) == 0 ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	g_xgeLogLevel = iLevel;
	return XGE_OK;
}

int xgeLogGetLevel(void)
{
	return g_xgeLogLevel;
}

int xgeLogWrite(int iLevel, const char* sTag, const char* sMessage)
{
	if ( (__xgeLogLevelValid(iLevel) == 0) || (sMessage == NULL) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	__xgeLogFormat(iLevel, sTag, "%s", sMessage);
	return XGE_OK;
}

int xgeLogFlush(void)
{
	fflush(stderr);
	return XGE_OK;
}

xge_platform_backend_t xgePlatformBackendDefault(void)
{
	xge_platform_backend_t tBackend;

	memset(&tBackend, 0, sizeof(tBackend));
	tBackend.iType = XGE_PLATFORM_BACKEND_SOKOL;
	tBackend.sName = "sokol";
	return tBackend;
}

int xgePlatformBackendSet(const xge_platform_backend_t* pBackend)
{
	if ( pBackend == NULL ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	g_xge.tPlatformBackend = *pBackend;
	if ( g_xge.tPlatformBackend.iType == XGE_PLATFORM_BACKEND_NONE ) {
		g_xge.tPlatformBackend.iType = XGE_PLATFORM_BACKEND_CUSTOM;
	}
	return XGE_OK;
}

xge_platform_backend_t xgePlatformBackendGet(void)
{
	if ( g_xge.tPlatformBackend.iType == XGE_PLATFORM_BACKEND_NONE ) {
		return xgePlatformBackendDefault();
	}
	return g_xge.tPlatformBackend;
}

static void __xgePlatformCapsCopy(char* sDst, int iDstSize, const char* sSrc)
{
	if ( (sDst == NULL) || (iDstSize <= 0) ) {
		return;
	}
	if ( sSrc == NULL ) {
		sSrc = "";
	}
	snprintf(sDst, (size_t)iDstSize, "%s", sSrc);
}

static void __xgePlatformCapsSokolTarget(xge_platform_caps_t* pCaps)
{
	if ( pCaps == NULL ) {
		return;
	}
	pCaps->bSokol = 1;
#if defined(SOKOL_GLCORE)
	pCaps->bSokolGLCore = 1;
#endif
#if defined(SOKOL_GLES3)
	pCaps->bSokolGLES3 = 1;
#endif
#if defined(SOKOL_D3D11)
	pCaps->bSokolD3D11 = 1;
#endif
#if defined(SOKOL_METAL)
	pCaps->bSokolMetal = 1;
#endif
#if defined(SOKOL_DUMMY_BACKEND)
	pCaps->bSokolDummy = 1;
#endif
#if defined(_WIN32)
	pCaps->bSokolWindows = 1;
	__xgePlatformCapsCopy(pCaps->sSokolTargetName, (int)sizeof(pCaps->sSokolTargetName), "windows");
#elif defined(__EMSCRIPTEN__)
	pCaps->bSokolWeb = 1;
	__xgePlatformCapsCopy(pCaps->sSokolTargetName, (int)sizeof(pCaps->sSokolTargetName), "web-emscripten");
#elif defined(__ANDROID__)
	pCaps->bSokolAndroid = 1;
	__xgePlatformCapsCopy(pCaps->sSokolTargetName, (int)sizeof(pCaps->sSokolTargetName), "android");
#elif defined(__APPLE__)
	#if defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
	pCaps->bSokolIOS = 1;
	__xgePlatformCapsCopy(pCaps->sSokolTargetName, (int)sizeof(pCaps->sSokolTargetName), "ios");
	#else
	pCaps->bSokolMacOS = 1;
	__xgePlatformCapsCopy(pCaps->sSokolTargetName, (int)sizeof(pCaps->sSokolTargetName), "macos");
	#endif
#elif defined(__linux__)
	#if defined(SOKOL_WAYLAND)
	pCaps->bSokolLinuxWayland = 1;
	__xgePlatformCapsCopy(pCaps->sSokolTargetName, (int)sizeof(pCaps->sSokolTargetName), "linux-wayland");
	#else
	pCaps->bSokolLinuxX11 = 1;
	__xgePlatformCapsCopy(pCaps->sSokolTargetName, (int)sizeof(pCaps->sSokolTargetName), "linux-x11");
	#endif
#else
	__xgePlatformCapsCopy(pCaps->sSokolTargetName, (int)sizeof(pCaps->sSokolTargetName), "unknown");
#endif
}

int xgePlatformCapsGet(xge_platform_caps_t* pCaps)
{
	xge_platform_backend_t tPlatform;
	xge_graphics_backend_t tGraphics;
	xge_egl_caps_t tEGLCaps;

	if ( pCaps == NULL ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	memset(pCaps, 0, sizeof(*pCaps));
	tPlatform = xgePlatformBackendGet();
	tGraphics = xgeGraphicsBackendGet();
	pCaps->iPlatformBackend = tPlatform.iType;
	pCaps->iGraphicsBackend = tGraphics.iType;
	__xgePlatformCapsCopy(pCaps->sPlatformName, (int)sizeof(pCaps->sPlatformName), tPlatform.sName);
	__xgePlatformCapsCopy(pCaps->sGraphicsName, (int)sizeof(pCaps->sGraphicsName), tGraphics.sName);
	pCaps->bRenderTarget = 1;
	pCaps->bResourceProvider = 1;
	pCaps->bThreadSafeSubmit = 0;
	pCaps->bAudio = XGE_ENABLE_AUDIO;
	if ( tPlatform.iType == XGE_PLATFORM_BACKEND_SOKOL ) {
		__xgePlatformCapsSokolTarget(pCaps);
		pCaps->bWindow = 1;
		pCaps->bMouse = 1;
		pCaps->bHighDPI = 1;
#if defined(__ANDROID__) || defined(__EMSCRIPTEN__) || (defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
		pCaps->bTouch = 1;
#else
		pCaps->bTouch = 0;
#endif
		pCaps->bKeyboard = 1;
		pCaps->bTextInput = 1;
		pCaps->bGamepad = 1;
		return XGE_OK;
	}
	if ( tPlatform.iType == XGE_PLATFORM_BACKEND_MINIPROGRAM ) {
		pCaps->bWindow = 1;
		pCaps->bOffscreen = 0;
		pCaps->bMiniProgram = 1;
		pCaps->bWASM = 1;
		pCaps->bHighDPI = 1;
		pCaps->bTouch = 1;
		pCaps->bMouse = 0;
		pCaps->bKeyboard = 1;
		pCaps->bTextInput = 1;
		pCaps->bGamepad = 0;
		return XGE_OK;
	}
	if ( tPlatform.iType == XGE_PLATFORM_BACKEND_WGL ) {
		pCaps->bOffscreen = 1;
		return XGE_OK;
	}
	if ( tPlatform.iType == XGE_PLATFORM_BACKEND_EGL ) {
		memset(&tEGLCaps, 0, sizeof(tEGLCaps));
		(void)xgeEGLCapsGet(&tEGLCaps);
		pCaps->bWindow = 0;
		pCaps->bOffscreen = tEGLCaps.bOffscreen;
		pCaps->bPBuffer = tEGLCaps.bPBuffer;
		pCaps->bSurfaceless = tEGLCaps.bSurfaceless;
		pCaps->bBoardLinux = (tEGLCaps.bBoardLinux != 0) && (tPlatform.sName != NULL) && (strcmp(tPlatform.sName, "egl-board-linux") == 0);
		pCaps->bTouch = 0;
		pCaps->bMouse = 0;
		pCaps->bKeyboard = 0;
		pCaps->bTextInput = 0;
		pCaps->bGamepad = 0;
		return XGE_OK;
	}
	return XGE_OK;
}

int xgePlatformRuntimeGet(xge_platform_runtime_t* pRuntime)
{
	if ( pRuntime == NULL ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	memset(pRuntime, 0, sizeof(*pRuntime));
	if ( g_xge.bInitialized == 0 ) {
		return XGE_ERROR_NOT_INITIALIZED;
	}
	*pRuntime = g_xge.tPlatformRuntime;
	pRuntime->bRunning = g_xge.bSokolRunning ? 1 : 0;
	pRuntime->iWindowWidth = (g_xge.iWindowWidth > 0) ? g_xge.iWindowWidth : g_xge.iWidth;
	pRuntime->iWindowHeight = (g_xge.iWindowHeight > 0) ? g_xge.iWindowHeight : g_xge.iHeight;
	pRuntime->iFramebufferWidth = (g_xge.iFramebufferWidth > 0) ? g_xge.iFramebufferWidth : g_xge.iWidth;
	pRuntime->iFramebufferHeight = (g_xge.iFramebufferHeight > 0) ? g_xge.iFramebufferHeight : g_xge.iHeight;
	pRuntime->fDpiScale = (g_xge.fDpiScale > 0.0f) ? g_xge.fDpiScale : 1.0f;
	return XGE_OK;
}

void* xgePlatformNativeHandle(void)
{
	xge_platform_backend_t tPlatform;

	if ( (g_xge.bInitialized == 0) || (g_xge.bSokolRunning == 0) ) return NULL;
	tPlatform = xgePlatformBackendGet();
	if ( tPlatform.iType != XGE_PLATFORM_BACKEND_SOKOL ) return NULL;
#if defined(_WIN32) || defined(_WIN64)
	return (void*)sapp_win32_get_hwnd();
#elif defined(__EMSCRIPTEN__)
	return NULL;
#elif defined(__ANDROID__)
	return (void*)sapp_android_get_native_activity();
#elif defined(__APPLE__)
	#if defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
	return (void*)sapp_ios_get_window();
	#else
	return (void*)sapp_macos_get_window();
	#endif
#elif defined(__linux__) && !defined(SOKOL_WAYLAND)
	return (void*)sapp_x11_get_window();
#else
	return NULL;
#endif
}

int xgePlatformVisitNativeHandle(xge_native_window_proc visit,void* user,bool* visited)
{
	if ( !visit || !visited ) return XGE_ERROR_INVALID_ARGUMENT;
	int admission = __xgeGraphicsWindowAccess(&g_xgeGraphicsLifetime);
	if ( admission == XGE_ERROR_NOT_INITIALIZED ) {
		*visited = false;
		return XGE_OK;
	}
	if ( admission != XGE_OK ) return admission;
	void* window = xgePlatformNativeHandle();
	if ( !window ) {
		*visited = false;
		return XGE_OK;
	}
	if ( !__xgeCallbackActivityEnter(false) ) return XGE_ERROR_BUSY;
	xerror* previous = xrtTakeError();
	xerror* first = NULL;
	int status = visit(window,user);
	int result = XGE_OK;
	__xgeCallbackOutcome(status > 0 ? XGE_ERROR_CALLBACK_FAILED : status, &result, &first);
	__xgeCallbackActivityLeave();
	if ( result == XGE_OK ) {
		*visited = true;
		xrtSetErrorTake(previous);
	} else {
		xrtErrorFree(previous);
		xrtSetErrorTake(first);
	}
	return result;
}

xge_graphics_backend_t xgeGraphicsBackendDefault(void)
{
	xge_graphics_backend_t tBackend;

	memset(&tBackend, 0, sizeof(tBackend));
#if defined(__ANDROID__)
	tBackend.iType = XGE_GPU_BACKEND_GLES30;
	tBackend.sName = "gles30";
#else
	tBackend.iType = XGE_GPU_BACKEND_OPENGL33;
	tBackend.sName = "opengl33";
#endif
	return tBackend;
}

int xgeGraphicsBackendSet(const xge_graphics_backend_t* pBackend)
{
	if ( pBackend == NULL ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	g_xge.tGraphicsBackend = *pBackend;
	if ( g_xge.tGraphicsBackend.iType == XGE_GPU_BACKEND_NONE ) {
		g_xge.tGraphicsBackend.iType = XGE_GPU_BACKEND_CUSTOM;
	}
	g_xge.tGpuCaps.iBackend = g_xge.tGraphicsBackend.iType;
	return XGE_OK;
}

xge_graphics_backend_t xgeGraphicsBackendGet(void)
{
	if ( g_xge.tGraphicsBackend.iType == XGE_GPU_BACKEND_NONE ) {
		return xgeGraphicsBackendDefault();
	}
	return g_xge.tGraphicsBackend;
}

static xge_backend_info_t __xgePlatformBackendInfo(const xge_platform_backend_t* backend)
{
	uint32_t mask = (backend->init ? XGE_BACKEND_CALLBACK_INIT : 0u) |
		(backend->unit ? XGE_BACKEND_CALLBACK_UNIT : 0u) |
		(backend->poll ? XGE_BACKEND_CALLBACK_POLL : 0u) |
		(backend->present ? XGE_BACKEND_CALLBACK_PRESENT : 0u);
	return (xge_backend_info_t){backend->iType, backend->sName, mask};
}

static xge_backend_info_t __xgeGraphicsBackendInfo(const xge_graphics_backend_t* backend)
{
	uint32_t mask = (backend->init ? XGE_BACKEND_CALLBACK_INIT : 0u) |
		(backend->unit ? XGE_BACKEND_CALLBACK_UNIT : 0u) |
		(backend->begin ? XGE_BACKEND_CALLBACK_BEGIN : 0u) |
		(backend->end ? XGE_BACKEND_CALLBACK_END : 0u);
	return (xge_backend_info_t){backend->iType, backend->sName, mask};
}

int xgePlatformBackendInfoGet(xge_platform_backend_ref backend,xge_backend_info_t* output)
{
	if ( !output ) return XGE_ERROR_INVALID_ARGUMENT;
	const xge_platform_backend_t* descriptor = NULL;
	int status = xgePlatformBackendDescribe(backend, &descriptor);
	if ( status == XGE_OK ) *output = __xgePlatformBackendInfo(descriptor);
	return status;
}

int xgeGraphicsBackendInfoGet(xge_graphics_backend_ref backend,xge_backend_info_t* output)
{
	if ( !output ) return XGE_ERROR_INVALID_ARGUMENT;
	const xge_graphics_backend_t* descriptor = NULL;
	int status = xgeGraphicsBackendDescribe(backend, &descriptor);
	if ( status == XGE_OK ) *output = __xgeGraphicsBackendInfo(descriptor);
	return status;
}

int xgePlatformBackendDefaultInfo(xge_backend_info_t* output)
{
	if ( !output ) return XGE_ERROR_INVALID_ARGUMENT;
	xge_platform_backend_t descriptor = xgePlatformBackendDefault();
	*output = __xgePlatformBackendInfo(&descriptor);
	return XGE_OK;
}

int xgeGraphicsBackendDefaultInfo(xge_backend_info_t* output)
{
	if ( !output ) return XGE_ERROR_INVALID_ARGUMENT;
	xge_graphics_backend_t descriptor = xgeGraphicsBackendDefault();
	*output = __xgeGraphicsBackendInfo(&descriptor);
	return XGE_OK;
}

int xgePlatformBackendCurrentInfo(xge_backend_info_t* output)
{
	if ( !output ) return XGE_ERROR_INVALID_ARGUMENT;
	int status = __xgeGraphicsWindowAccess(&g_xgeGraphicsLifetime);
	if ( status == XGE_ERROR_NOT_INITIALIZED ) return xgePlatformBackendDefaultInfo(output);
	if ( status != XGE_OK ) return status;
	xge_platform_backend_t descriptor = xgePlatformBackendGet();
	*output = __xgePlatformBackendInfo(&descriptor);
	return XGE_OK;
}

int xgeGraphicsBackendCurrentInfo(xge_backend_info_t* output)
{
	if ( !output ) return XGE_ERROR_INVALID_ARGUMENT;
	int status = __xgeGraphicsWindowAccess(&g_xgeGraphicsLifetime);
	if ( status == XGE_ERROR_NOT_INITIALIZED ) return xgeGraphicsBackendDefaultInfo(output);
	if ( status != XGE_OK ) return status;
	xge_graphics_backend_t descriptor = xgeGraphicsBackendGet();
	*output = __xgeGraphicsBackendInfo(&descriptor);
	return XGE_OK;
}

static void __xgeGpuCapsCopy(char* sDst, int iDstSize, const char* sSrc)
{
	if ( (sDst == NULL) || (iDstSize <= 0) ) {
		return;
	}
	if ( sSrc == NULL ) {
		sSrc = "";
	}
	snprintf(sDst, (size_t)iDstSize, "%s", sSrc);
}

int xgeGpuCapsGet(xge_gpu_caps_t* pCaps)
{
	const char* sVendor;
	const char* sRenderer;
	const char* sVersion;
	const char* sShading;
	int iMaxTextureSize;
	int iBackend;

	if ( pCaps == NULL ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	memset(pCaps, 0, sizeof(*pCaps));
	iBackend = g_xge.tGpuCaps.iBackend != XGE_GPU_BACKEND_NONE ? g_xge.tGpuCaps.iBackend : xgeGraphicsBackendDefault().iType;
	pCaps->iBackend = iBackend;
	if ( iBackend == XGE_GPU_BACKEND_WEBGL2 ) {
		pCaps->iMajorVersion = 2;
		pCaps->iMinorVersion = 0;
	} else if ( iBackend == XGE_GPU_BACKEND_GLES30 ) {
		pCaps->iMajorVersion = 3;
		pCaps->iMinorVersion = 0;
	} else {
		pCaps->iMajorVersion = 3;
		pCaps->iMinorVersion = 3;
	}
	sVendor = "";
	sRenderer = "";
	sVersion = "";
	sShading = "";
	iMaxTextureSize = 0;
	if ( (g_xge.bGraphicsRunning != 0) && (xge_glGetString != NULL) ) {
		sVendor = (const char*)xge_glGetString(GL_VENDOR);
		sRenderer = (const char*)xge_glGetString(GL_RENDERER);
		sVersion = (const char*)xge_glGetString(GL_VERSION);
		sShading = (const char*)xge_glGetString(GL_SHADING_LANGUAGE_VERSION);
		if ( xge_glGetIntegerv != NULL ) {
			xge_glGetIntegerv(GL_MAX_TEXTURE_SIZE, &iMaxTextureSize);
		}
	}
	pCaps->iMaxTextureSize = iMaxTextureSize;
	__xgeGpuCapsCopy(pCaps->sVendor, (int)sizeof(pCaps->sVendor), sVendor);
	__xgeGpuCapsCopy(pCaps->sRenderer, (int)sizeof(pCaps->sRenderer), sRenderer);
	__xgeGpuCapsCopy(pCaps->sVersion, (int)sizeof(pCaps->sVersion), sVersion);
	__xgeGpuCapsCopy(pCaps->sShadingLanguage, (int)sizeof(pCaps->sShadingLanguage), sShading);
	return XGE_OK;
}

int xgeGraphicsShaderHeaderGet(int iBackend, char* sBuffer, int iSize)
{
	int iLength = __xgeGraphicsShaderHeaderGet(iBackend, sBuffer, iSize);
	if ( iLength < 0 ) return iLength;
	return iLength >= iSize ? XGE_ERROR_BUFFER_TOO_SMALL : XGE_OK;
}

int xgeGraphicsLibraryNameGet(int iBackend, int iIndex, char* sBuffer, int iSize)
{
	const char* sName;

	if ( (sBuffer == NULL) || (iSize <= 0) || (iIndex < 0) ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	if ( iBackend == XGE_GPU_BACKEND_NONE ) {
		iBackend = xgeGraphicsBackendGet().iType;
	}
	sName = __xgeGraphicsLibraryName(iBackend, iIndex);
	if ( sName == NULL ) {
		sBuffer[0] = 0;
		return XGE_ERROR_FILE_NOT_FOUND;
	}
	if ( snprintf(sBuffer, (size_t)iSize, "%s", sName) >= iSize ) {
		return XGE_ERROR_BUFFER_TOO_SMALL;
	}
	return XGE_OK;
}

int xgeGraphicsMappingGet(int iBackend, xge_graphics_mapping_t* pMapping)
{
	if ( pMapping == NULL ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	if ( iBackend == XGE_GPU_BACKEND_NONE ) {
		iBackend = xgeGraphicsBackendGet().iType;
	}
	memset(pMapping, 0, sizeof(*pMapping));
	pMapping->iBackend = iBackend;
	pMapping->bVAO = 1;
	pMapping->bFramebufferObject = 1;
	pMapping->bDepthTexture = 1;
	pMapping->bClientSideVertexArray = 0;
	pMapping->iRGBA8InternalFormat = GL_RGBA8;
	pMapping->iRGBAFormat = GL_RGBA;
	pMapping->iUnsignedByteType = GL_UNSIGNED_BYTE;
	if ( iBackend == XGE_GPU_BACKEND_WEBGL2 ) {
		pMapping->bWebGL = 1;
		pMapping->bGLES = 1;
		pMapping->bDepthTexture = 1;
	} else if ( iBackend == XGE_GPU_BACKEND_GLES30 ) {
		pMapping->bGLES = 1;
	} else {
		pMapping->bOpenGLCore = 1;
	}
	return xgeGraphicsShaderHeaderGet(iBackend, pMapping->sShaderHeader, (int)sizeof(pMapping->sShaderHeader));
}

static void __xgeFrameStatsAddDrawCall(void)
{
	g_xge.tFrameStats.iDrawCallCount++;
}

static void __xgeFrameStatsAddBatch(void)
{
	g_xge.tFrameStats.iBatchCount++;
}

static void __xgeFrameStatsBeginFrame(void)
{
	g_xge.tFrameStats.iDrawCallCount = 0;
	g_xge.tFrameStats.iBatchCount = 0;
}

static void __xgeFrameStatsRecordTime(double fSeconds)
{
	float fMs;
	int iFrameCount;
	double fNow;
	double fElapsed;

	if ( fSeconds < 0.0 ) {
		fSeconds = 0.0;
	}
	g_xge.iFPSFrameCount++;
	fNow = xrtTimer();
	fElapsed = fNow - g_xge.fFPSLastTime;
	if ( fElapsed >= 1.0 ) {
		g_xge.iFPS = (int)((double)g_xge.iFPSFrameCount / fElapsed + 0.5);
		g_xge.iFPSFrameCount = 0;
		g_xge.fFPSLastTime = fNow;
	}
	fMs = (float)(fSeconds * 1000.0);
	iFrameCount = g_xge.tFrameStats.iFrameCount;
	g_xge.tFrameStats.fFrameTimeMs = fMs;
	if ( iFrameCount <= 1 ) {
		g_xge.tFrameStats.fFrameTimeAvgMs = fMs;
		g_xge.tFrameStats.fFrameTimeMaxMs = fMs;
		return;
	}
	g_xge.tFrameStats.fFrameTimeAvgMs = ((g_xge.tFrameStats.fFrameTimeAvgMs * (float)(iFrameCount - 1)) + fMs) / (float)iFrameCount;
	if ( fMs > g_xge.tFrameStats.fFrameTimeMaxMs ) {
		g_xge.tFrameStats.fFrameTimeMaxMs = fMs;
	}
}

#include "xge_scene.c"

int xgeRender(void)
{
	if ( g_xge.bInitialized == 0 ) {
		return XGE_ERROR_NOT_INITIALIZED;
	}
	if ( g_xge.objDesc.iRunMode != XGE_RUN_MANUAL ) {
		return XGE_ERROR_UNSUPPORTED;
	}
	if ( g_xge.bRunning == 0 ) {
		return 0;
	}
	return 1;
}

static xge_rect_t __xgeRectNormalize(xge_rect_t tRect)
{
	if ( tRect.fW < 0.0f ) {
		tRect.fX += tRect.fW;
		tRect.fW = -tRect.fW;
	}
	if ( tRect.fH < 0.0f ) {
		tRect.fY += tRect.fH;
		tRect.fH = -tRect.fH;
	}
	return tRect;
}

static xge_rect_t __xgeRectClampToWindow(xge_rect_t tRect)
{
	float fRight;
	float fBottom;
	float fMaxW;
	float fMaxH;

	tRect = __xgeRectNormalize(tRect);
	fMaxW = (float)g_xge.iWidth;
	fMaxH = (float)g_xge.iHeight;
	fRight = tRect.fX + tRect.fW;
	fBottom = tRect.fY + tRect.fH;
	if ( tRect.fX < 0.0f ) {
		tRect.fX = 0.0f;
	}
	if ( tRect.fY < 0.0f ) {
		tRect.fY = 0.0f;
	}
	if ( fRight > fMaxW ) {
		fRight = fMaxW;
	}
	if ( fBottom > fMaxH ) {
		fBottom = fMaxH;
	}
	tRect.fW = fRight - tRect.fX;
	tRect.fH = fBottom - tRect.fY;
	if ( tRect.fW < 0.0f ) {
		tRect.fW = 0.0f;
	}
	if ( tRect.fH < 0.0f ) {
		tRect.fH = 0.0f;
	}
	return tRect;
}

static xge_rect_t __xgeRectUnion(xge_rect_t tA, xge_rect_t tB)
{
	float fLeft;
	float fTop;
	float fRight;
	float fBottom;
	xge_rect_t tRect;

	tA = __xgeRectNormalize(tA);
	tB = __xgeRectNormalize(tB);
	fLeft = (tA.fX < tB.fX) ? tA.fX : tB.fX;
	fTop = (tA.fY < tB.fY) ? tA.fY : tB.fY;
	fRight = ((tA.fX + tA.fW) > (tB.fX + tB.fW)) ? (tA.fX + tA.fW) : (tB.fX + tB.fW);
	fBottom = ((tA.fY + tA.fH) > (tB.fY + tB.fH)) ? (tA.fY + tA.fH) : (tB.fY + tB.fH);
	tRect.fX = fLeft;
	tRect.fY = fTop;
	tRect.fW = fRight - fLeft;
	tRect.fH = fBottom - fTop;
	return tRect;
}

static xge_rect_t __xgeDirtyRectUnionAll(void)
{
	xge_rect_t tRect;
	int i;

	memset(&tRect, 0, sizeof(tRect));
	if ( g_xge.iDirtyRectCount <= 0 ) {
		return tRect;
	}
	tRect = g_xge.arrDirtyRects[0];
	for ( i = 1; i < g_xge.iDirtyRectCount; i++ ) {
		tRect = __xgeRectUnion(tRect, g_xge.arrDirtyRects[i]);
	}
	return tRect;
}

static void __xgeDirtyRectClear(void)
{
	g_xge.iDirtyRectCount = 0;
	memset(g_xge.arrDirtyRects, 0, sizeof(g_xge.arrDirtyRects));
}

int xgeGetWidth(void)
{
	return g_xge.iWidth;
}

int xgeGetHeight(void)
{
	return g_xge.iHeight;
}

float xgeGetDelta(void)
{
	return g_xge.fDelta;
}

int xgeGetFPS(void)
{
	return g_xge.iFPS;
}

double xgeTimer(void)
{
	if ( g_xge.bInitialized == 0 ) {
		return 0.0;
	}
	return xrtTimer() - g_xge.fStartTime;
}

int64_t xgeTimeNow(void)
{
	return (int64_t)xrtNow();
}

void xgeSleep(uint32_t iMilliseconds)
{
	xrtSleep(iMilliseconds);
}

void xgeSetTitle(const char* sTitle)
{
	int status=xgeSetTitleChecked(sTitle);
	if(status!=XGE_OK && !xrtGetError())xrtSetErrorKind(XERR_STATE);
}

int xgeSetTitleChecked(const char* title)
{
	int status=__xgeGraphicsWindowAccess(&g_xgeGraphicsLifetime);
	if(status!=XGE_OK)return status;
	if(!title)return XGE_ERROR_INVALID_ARGUMENT;
	size_t bytes=strlen(title)+1;char* next=xrtMalloc(bytes);
	if(!next)return XGE_ERROR_OUT_OF_MEMORY;
	memcpy(next,title,bytes);char* old=g_xgeTitle;
	g_xgeTitle=next;g_xge.objDesc.sTitle=next;
	if(g_xge.bSokolRunning)sapp_set_window_title(next);
	xrtFree(old);return XGE_OK;
}

const char* xgeGetTitle(void)
{
	(void)xrtSpinLock(&g_xgeGraphicsLifetime.lock);
	bool readable=!g_xgeGraphicsLifetime.initializing && !g_xgeGraphicsLifetime.closing &&
		g_xgeGraphicsLifetime.creatorThread==xrtThreadCurrentId();
	(void)xrtSpinUnlock(&g_xgeGraphicsLifetime.lock);
	return readable ? g_xgeTitle:NULL;
}

int xgeBegin(void)
{
	if ( g_xge.bInitialized == 0 ) {
		return XGE_ERROR_NOT_INITIALIZED;
	}
	if ( g_xge.bRenderActive != 0 ) {
		return XGE_ERROR_ALREADY_INITIALIZED;
	}
	g_xge.bRenderActive = 1;
	return XGE_OK;
}

int xgeFlush(void)
{
#if XGE_ENABLE_2D
	int iRet;
#endif

	if ( g_xge.bInitialized == 0 ) {
		return XGE_ERROR_NOT_INITIALIZED;
	}
	xgeTextureUploadFlush();
#if XGE_ENABLE_2D
	iRet = __xgeShapeAutoBatchFlush();
	if ( iRet != XGE_OK ) {
		return iRet;
	}
	if ( (g_xge.bRenderThreadEnabled != 0) && (g_xge.bGraphicsRunning == 0) ) {
		iRet = __xgeRenderCommandFlushThreaded();
	} else {
		iRet = __xgeRenderCommandFlush();
	}
	if ( iRet != XGE_OK ) {
		return iRet;
	}
#endif
	if ( (g_xge.bGraphicsRunning != 0) && (xge_glFlush != NULL) ) {
		xge_glFlush();
	}
	return XGE_OK;
}

int xgeRenderThreadSet(int bEnabled)
{
	xge_render_thread_caps_t tCaps;

	if ( g_xge.bInitialized == 0 ) {
		return XGE_ERROR_NOT_INITIALIZED;
	}
	if ( bEnabled == 0 ) {
	#if XGE_ENABLE_2D
	__xgeRenderThreadJoin();
#endif
		g_xge.bRenderThreadEnabled = 0;
		g_xge.bRenderThreadOwnsGLContext = 0;
		return XGE_OK;
	}
	(void)tCaps;
	/* No backend currently provides a persistent shared context. Running GL
	 * commands on a transient or foreign worker context invalidates handles. */
	return XGE_ERROR_UNSUPPORTED;
}

int xgeRenderThreadGet(void)
{
	return g_xge.bRenderThreadEnabled;
}

int xgeRenderThreadEGLSet(const xge_egl_desc_t* pDesc)
{
	if ( g_xge.bInitialized == 0 ) {
		return XGE_ERROR_NOT_INITIALIZED;
	}
	if ( g_xge.bRenderThreadEnabled != 0 ) {
		return XGE_ERROR_ALREADY_INITIALIZED;
	}
	if ( pDesc == NULL ) {
		memset(&g_xge.tRenderThreadEGLDesc, 0, sizeof(g_xge.tRenderThreadEGLDesc));
		memset(&g_xge.tRenderThreadLastEGL, 0, sizeof(g_xge.tRenderThreadLastEGL));
		g_xge.bRenderThreadEGLConfigured = 0;
		g_xge.bRenderThreadOwnsGLContext = 0;
		return XGE_OK;
	}
	/* A render-thread EGL context must persist and share GPU objects with the producer. */
	return XGE_ERROR_UNSUPPORTED;
}

int xgeRenderThreadCapsGet(xge_render_thread_caps_t* pCaps)
{
	if ( pCaps == NULL ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	memset(pCaps, 0, sizeof(*pCaps));
	pCaps->bSupported = 0;
	pCaps->bEnabled = g_xge.bRenderThreadEnabled;
	pCaps->bWorkerDrain = 0;
	pCaps->bGLContextOwned = (g_xge.bRenderThreadOwnsGLContext != 0) ? 1 : 0;
	pCaps->bAsyncFlush = 0;
	pCaps->bCanUseWithCurrentContext = 0;
	return XGE_OK;
}

int xgeEnd(void)
{
	int iRet;

	if ( g_xge.bInitialized == 0 ) {
		return XGE_ERROR_NOT_INITIALIZED;
	}
	if ( g_xge.bRenderActive == 0 ) {
		return XGE_ERROR_INVALID_ARGUMENT;
	}
	iRet = xgeFlush();
	g_xge.bRenderActive = 0;
	return iRet;
}

void xgeClear(uint32_t iColor)
{
	float fR;
	float fG;
	float fB;
	float fA;
	xge_rect_t tRect;

	/* Direct GL state must not pass queued draws in call order. */
	(void)xgeFlush();
	g_xge.iClearColor = iColor;
	tRect.fX = 0.0f;
	tRect.fY = 0.0f;
	tRect.fW = (float)g_xge.iWidth;
	tRect.fH = (float)g_xge.iHeight;
	xgeInvalidateRect(tRect);
	g_xge.iSurfaceDirtyGeneration++;
	if ( g_xge.bGraphicsRunning ) {
#if XGE_ENABLE_2D
		(void)__xgeShapeAutoBatchFlush();
#endif
		__xgeColorToFloat(iColor, &fR, &fG, &fB, &fA);
		xge_glClearColor(fR, fG, fB, fA);
		xge_glClear(GL_COLOR_BUFFER_BIT);
	}
}

void xgePresent(void)
{
	if ( g_xge.bInitialized != 0 ) {
		(void)xgeFlush();
		g_xge.bRenderActive = 0;
	}
	__xgeDirtyRectClear();
}

void xgeInvalidateRect(xge_rect_t tRect)
{
	if ( g_xge.bInitialized == 0 ) {
		return;
	}
	if ( g_xge.bRenderActive == 0 ) {
		xgeRenderRequest();
	}
	tRect = __xgeRectClampToWindow(tRect);
	if ( (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) ) {
		return;
	}
	if ( g_xge.iDirtyRectCount >= XGE_DIRTY_RECT_MAX ) {
		g_xge.arrDirtyRects[0] = __xgeRectUnion(__xgeDirtyRectUnionAll(), tRect);
		g_xge.iDirtyRectCount = 1;
		return;
	}
	g_xge.arrDirtyRects[g_xge.iDirtyRectCount++] = tRect;
}

uint32_t xgeColorRGBA(int iR, int iG, int iB, int iA)
{
	return XGE_COLOR_RGBA(iR, iG, iB, iA);
}

xge_color_t xgeColorUnpack(uint32_t iColor)
{
	xge_color_t tColor;

	tColor.fR = (float)XGE_COLOR_GET_R(iColor) / 255.0f;
	tColor.fG = (float)XGE_COLOR_GET_G(iColor) / 255.0f;
	tColor.fB = (float)XGE_COLOR_GET_B(iColor) / 255.0f;
	tColor.fA = (float)XGE_COLOR_GET_A(iColor) / 255.0f;
	return tColor;
}

void xgeBlendSet(int iBlend)
{
	g_xge.iBlend = iBlend;
	__xgeBlendApply(iBlend);
}

int xgeBlendGet(void)
{
	return g_xge.iBlend;
}

void xgeDepthTestSet(int bEnabled)
{
	g_xge.bDepthTestEnabled = bEnabled ? 1 : 0;
	__xgeDepthTestApply();
}

int xgeDepthTestGet(void)
{
	return g_xge.bDepthTestEnabled;
}

#if XGE_ENABLE_2D
xge_camera_t xgeCameraDefault(float fWidth, float fHeight)
{
	xge_camera_t tCamera;

	memset(&tCamera, 0, sizeof(tCamera));
	tCamera.tScale.fX = 1.0f;
	tCamera.tScale.fY = 1.0f;
	tCamera.tViewport.fX = 0.0f;
	tCamera.tViewport.fY = 0.0f;
	tCamera.tViewport.fW = fWidth;
	tCamera.tViewport.fH = fHeight;
	tCamera.iCoordinateMode = XGE_COORD_Y_DOWN;
	tCamera.iProjectionMode = XGE_CAMERA_ORTHO;
	return tCamera;
}

xge_camera_t xgeCameraPerspective(float fWidth, float fHeight, float fFovY, float fNearZ, float fFarZ)
{
	xge_camera_t tCamera;
	float fRadians;

	tCamera = xgeCameraDefault(fWidth, fHeight);
	tCamera.iProjectionMode = XGE_CAMERA_PERSPECTIVE;
	if ( fFovY <= 0.0f ) {
		fFovY = 60.0f;
	}
	if ( fNearZ <= 0.0f ) {
		fNearZ = 0.1f;
	}
	if ( fFarZ <= fNearZ ) {
		__xgeLogFormat(XGE_LOG_WARN, "camera", "far plane must exceed near plane; adjusting %.3f to %.3f", fFarZ, fNearZ + 1000.0f);
		fFarZ = fNearZ + 1000.0f;
	}
	tCamera.fFovY = fFovY;
	tCamera.fNearZ = fNearZ;
	tCamera.fFarZ = fFarZ;
	fRadians = fFovY * 0.017453292519943295f;
	tCamera.fPerspectiveDistance = (fHeight * 0.5f) / tanf(fRadians * 0.5f);
	if ( tCamera.fPerspectiveDistance <= 0.0f ) {
		tCamera.fPerspectiveDistance = fHeight;
	}
	return tCamera;
}

void xgeCameraSet(const xge_camera_t* pCamera)
{
	if ( pCamera == NULL ) {
		return;
	}
	g_xge.tCamera = *pCamera;
	if ( g_xge.tCamera.tScale.fX == 0.0f ) {
		g_xge.tCamera.tScale.fX = 1.0f;
	}
	if ( g_xge.tCamera.tScale.fY == 0.0f ) {
		g_xge.tCamera.tScale.fY = 1.0f;
	}
	if ( g_xge.tCamera.iProjectionMode == XGE_CAMERA_PERSPECTIVE ) {
		if ( g_xge.tCamera.fFovY <= 0.0f ) {
			g_xge.tCamera.fFovY = 60.0f;
		}
		if ( g_xge.tCamera.fNearZ <= 0.0f ) {
			g_xge.tCamera.fNearZ = 0.1f;
		}
		if ( g_xge.tCamera.fFarZ <= g_xge.tCamera.fNearZ ) {
			__xgeLogFormat(XGE_LOG_WARN, "camera", "far plane must exceed near plane; adjusting %.3f to %.3f", g_xge.tCamera.fFarZ, g_xge.tCamera.fNearZ + 1000.0f);
			g_xge.tCamera.fFarZ = g_xge.tCamera.fNearZ + 1000.0f;
		}
		if ( g_xge.tCamera.fPerspectiveDistance <= 0.0f ) {
			g_xge.tCamera.fPerspectiveDistance = (g_xge.tCamera.tViewport.fH * 0.5f) / tanf((g_xge.tCamera.fFovY * 0.017453292519943295f) * 0.5f);
		}
	}
}

xge_camera_t xgeCameraGet(void)
{
	return g_xge.tCamera;
}

xge_vec2_t xgeWorldToScreen(xge_vec2_t tPoint)
{
	xge_vec2_t tRet;
	xge_camera_t* pCamera;

	pCamera = &g_xge.tCamera;
	tRet.fX = (tPoint.fX - pCamera->tPosition.fX) * pCamera->tScale.fX;
	tRet.fY = (tPoint.fY - pCamera->tPosition.fY) * pCamera->tScale.fY;
	if ( pCamera->iCoordinateMode == XGE_COORD_CENTER ) {
		tRet.fX += pCamera->tViewport.fX + (pCamera->tViewport.fW * 0.5f);
		tRet.fY += pCamera->tViewport.fY + (pCamera->tViewport.fH * 0.5f);
	} else {
		tRet.fX += pCamera->tViewport.fX;
		tRet.fY += pCamera->tViewport.fY;
	}
	return tRet;
}

xge_vec2_t xgeScreenToWorld(xge_vec2_t tPoint)
{
	xge_vec2_t tRet;
	xge_camera_t* pCamera;
	float fX;
	float fY;

	pCamera = &g_xge.tCamera;
	fX = tPoint.fX - pCamera->tViewport.fX;
	fY = tPoint.fY - pCamera->tViewport.fY;
	if ( pCamera->iCoordinateMode == XGE_COORD_CENTER ) {
		fX -= pCamera->tViewport.fW * 0.5f;
		fY -= pCamera->tViewport.fH * 0.5f;
	}
	tRet.fX = (fX / pCamera->tScale.fX) + pCamera->tPosition.fX;
	tRet.fY = (fY / pCamera->tScale.fY) + pCamera->tPosition.fY;
	return tRet;
}

static void __xgeCameraProjectVertex(float fX, float fY, float fZ, uint32_t iFlags, float* pOutX, float* pOutY)
{
	xge_vec2_t tPoint;
	xge_camera_t* pCamera;
	float fCenterX;
	float fCenterY;
	float fDistance;
	float fScale;

	tPoint.fX = fX;
	tPoint.fY = fY;
	if ( (iFlags & XGE_DRAW_SCREEN_SPACE) == 0 ) {
		tPoint = xgeWorldToScreen(tPoint);
		pCamera = &g_xge.tCamera;
		if ( pCamera->iProjectionMode == XGE_CAMERA_PERSPECTIVE ) {
			fDistance = pCamera->fPerspectiveDistance;
			if ( fDistance <= 0.0f ) {
				fDistance = pCamera->tViewport.fH;
			}
			if ( (fDistance + fZ) > 0.0001f ) {
				fScale = fDistance / (fDistance + fZ);
				fCenterX = pCamera->tViewport.fX + (pCamera->tViewport.fW * 0.5f);
				fCenterY = pCamera->tViewport.fY + (pCamera->tViewport.fH * 0.5f);
				tPoint.fX = fCenterX + ((tPoint.fX - fCenterX) * fScale);
				tPoint.fY = fCenterY + ((tPoint.fY - fCenterY) * fScale);
			}
		}
	}
	if ( pOutX != NULL ) {
		*pOutX = tPoint.fX;
	}
	if ( pOutY != NULL ) {
		*pOutY = tPoint.fY;
	}
}


#endif

uint32_t xgeGetBuildFeatures(void)
{
	return XGE_FEATURES;
}
int xgeGetBuildInfo(xge_build_info_t *out)
{
    if(!out||out->size!=sizeof(*out))return XGE_ERROR_INVALID_ARGUMENT;
    *out=(xge_build_info_t){sizeof(*out),XGE_VERSION_MAJOR,XGE_VERSION_MINOR,XGE_VERSION_PATCH,
        XGE_FOUNDATION_API_REVISION,XGE_FEATURES,XGE_BUILD_ABI_FINGERPRINT};return XGE_OK;
}
int xgeCheckBuildCompatibility(uint64_t fingerprint,uint32_t features)
{
    return features==XGE_FEATURES&&(!fingerprint||fingerprint==XGE_BUILD_ABI_FINGERPRINT)?XGE_OK:XGE_ERROR_UNSUPPORTED;
}
