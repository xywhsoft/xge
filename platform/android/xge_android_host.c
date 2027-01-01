/* Optional NativeActivity host for static clients. A client with its own
 * sokol_main can still supply it before the archive. Only preparation runs on
 * Android's main thread. Rendering callbacks and shutdown run with a GL context. */
#include <android/native_activity.h>
#include <android/log.h>
#include "xge_android_desc.h"
#include "xge.h"

extern void xgeAndroidPrepareV1(ANativeActivity*) __attribute__((weak));
extern int xgeAndroidStartV1(ANativeActivity*) __attribute__((weak));
extern void xgeAndroidSuspendV1(void) __attribute__((weak));
extern void xgeAndroidResumeV1(void) __attribute__((weak));
extern void xgeAndroidDrainV1(void) __attribute__((weak));
extern void xgeAndroidStopV1(void) __attribute__((weak));
extern void xgeAndroidFinalizeV1(void) __attribute__((weak));

static sapp_desc engine;
static int started, ready;

static void start(void)
{
	ANativeActivity* activity = (ANativeActivity*)sapp_android_get_native_activity();
	started = xgeAndroidStartV1 != NULL;
	if (!started || xgeAndroidStartV1(activity) != 0) {
		__android_log_write(ANDROID_LOG_ERROR, "XGE", "Android application startup failed");
		ANativeActivity_finish(activity);
		return;
	}
	engine.init_cb();
	ready = 1;
}

static void frame(void)
{
	if (!ready) return;
	engine.frame_cb();
	/* Owned resources closed inside a language callback can only be
	 * destroyed once the callback has returned on this thread. */
	if (xgeAndroidDrainV1) xgeAndroidDrainV1();
}

static void event(const sapp_event* e)
{
	if (!ready) return;
	if (e->type == SAPP_EVENTTYPE_SUSPENDED || e->type == SAPP_EVENTTYPE_RESUMED) {
		const int paused = e->type == SAPP_EVENTTYPE_SUSPENDED;
		sapp_event focus = *e;
		focus.type = paused ? SAPP_EVENTTYPE_UNFOCUSED : SAPP_EVENTTYPE_FOCUSED;
		engine.event_cb(&focus);
		if (paused && xgeAndroidSuspendV1) xgeAndroidSuspendV1();
		if (!paused && xgeAndroidResumeV1) xgeAndroidResumeV1();
	}
	engine.event_cb(e);
}

static void stop(void)
{
	if (started && xgeAndroidStopV1) xgeAndroidStopV1();
	if (started && xgeAndroidDrainV1) xgeAndroidDrainV1();
	if (ready) engine.cleanup_cb();
	if (started) {
		xgeUnit();
		if (xgeAndroidFinalizeV1) xgeAndroidFinalizeV1();
	}
	started = ready = 0;
}

sapp_desc sokol_main(int argc, char** argv)
{
	(void)argc;
	(void)argv;
	/* Sokol calls sokol_main inside ANativeActivity_onCreate, before its
	 * render thread exists. Main-Looper services must be created here. */
	if (xgeAndroidPrepareV1)
		xgeAndroidPrepareV1((ANativeActivity*)sapp_android_get_native_activity());
	engine = __xgeMakeAndroidSokolDesc();
	sapp_desc desc = engine;
	desc.init_cb = start;
	desc.frame_cb = frame;
	desc.event_cb = event;
	desc.cleanup_cb = stop;
	desc.high_dpi = true;
	desc.swap_interval = 1;
	desc.enable_dragndrop = false;
	return desc;
}
