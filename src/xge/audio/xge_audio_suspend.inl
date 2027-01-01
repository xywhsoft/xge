/* Called only by the Sokol owner thread. Stop the output device, not the
 * individual voices: loops keep their cursors and paused sounds stay paused.
 * Remember the Activity state even before init and across audioUnit/init. */
static void __xgeAudioSetSuspended(int suspended)
{
    if (__xgeAudioControlAccess() != XGE_OK) return;
    g_xge.bAudioSuspended = suspended;
    if (!g_xge.bAudioInitialized || suspended == g_xge.bAudioStoppedForSuspend) return;

    ma_engine* engine = (ma_engine*)g_xge.pAudioEngine;
    g_xgeAudioTransition = true;
    ma_result result = suspended ? ma_engine_stop(engine) : ma_engine_start(engine);
    if (result == MA_SUCCESS) g_xge.bAudioStoppedForSuspend = suspended;
    g_xgeAudioTransition = false;
    if (result != MA_SUCCESS) {
        __xgeLogError("audio", suspended ? "audio device suspend failed." : "audio device resume failed.");
    }
}
