/* Deterministic Sokol lifecycle edges, including device errors, without a
 * real speaker. The Android integration test drives the actual mixer. */
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>

typedef int ma_engine;
typedef int ma_result;
enum { XGE_OK = 0, MA_SUCCESS = 0 };
static struct {
    int bAudioInitialized, bAudioSuspended, bAudioStoppedForSuspend;
    void* pAudioEngine;
} g_xge;
static bool g_xgeAudioTransition;
static int engine, starts, stops, errors, failure, busy;

static int __xgeAudioControlAccess(void) { return busy || g_xgeAudioTransition; }
static void __xgeLogError(const char* category, const char* text)
{
    assert(category && text && !g_xgeAudioTransition);
    ++errors;
}
static int ma_engine_stop(ma_engine* p)
{
    assert(p == &engine && g_xgeAudioTransition);
    ++stops;
    return failure;
}
static int ma_engine_start(ma_engine* p)
{
    assert(p == &engine && g_xgeAudioTransition);
    ++starts;
    return failure;
}
#include "src/xge/audio/xge_audio_suspend.inl"

int main(void)
{
    __xgeAudioSetSuspended(1);
    assert(g_xge.bAudioSuspended && !starts && !stops);
    g_xge.pAudioEngine = &engine;
    g_xge.bAudioInitialized = 1;
    g_xge.bAudioStoppedForSuspend = g_xge.bAudioSuspended;
    __xgeAudioSetSuspended(1);
    __xgeAudioSetSuspended(0);
    __xgeAudioSetSuspended(0);
    assert(starts == 1 && stops == 0 && !g_xge.bAudioSuspended);

    busy = 1;
    __xgeAudioSetSuspended(1);
    assert(!g_xge.bAudioSuspended && !stops);
    busy = 0;
    failure = -1;
    __xgeAudioSetSuspended(1);
    assert(errors == 1 && !g_xge.bAudioStoppedForSuspend);
    failure = 0;
    __xgeAudioSetSuspended(1);
    __xgeAudioSetSuspended(1);
    assert(stops == 2 && g_xge.bAudioStoppedForSuspend);
    failure = -1;
    __xgeAudioSetSuspended(0);
    assert(errors == 2 && g_xge.bAudioStoppedForSuspend);
    failure = 0;
    __xgeAudioSetSuspended(0);
    assert(starts == 3 && !g_xge.bAudioStoppedForSuspend);
    assert(!g_xgeAudioTransition);
    puts("Android audio suspension OK");
    return 0;
}
