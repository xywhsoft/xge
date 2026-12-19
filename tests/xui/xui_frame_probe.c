/* GNU ld probes for the frame benchmark. Only calls crossing object-file
 * boundaries on the render thread are visible. The SDK stays unmodified. */
#include "xui_xge_features.h"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
	unsigned long long final, passes, flushes, targets, paths, allocations;
} frame_stats;

static _Thread_local frame_stats current;
static _Thread_local frame_stats total;
static _Thread_local xge_pass composing;
static _Thread_local int sampling;

int __real_xuiInternalComposeSurface(xui_composition_t*, xui_surface, xui_rect_t, xui_rect_t);
int __wrap_xuiInternalComposeSurface(xui_composition_t* state, xui_surface source, xui_rect_t src, xui_rect_t dst)
{
	xge_pass previous = composing;
	composing = &state->tPass;
	int status = __real_xuiInternalComposeSurface(state, source, src, dst);
	composing = previous;
	return status;
}

int __real_xgePassBegin(xge_pass);
int __wrap_xgePassBegin(xge_pass pass)
{
	int status = __real_xgePassBegin(pass);
	if (sampling && status == XGE_OK) {
		++current.passes;
		if (pass == composing) ++current.final;
	}
	return status;
}

int __real_xgeFlush(void);
int __wrap_xgeFlush(void)
{
	if (sampling) ++current.flushes;
	return __real_xgeFlush();
}

int __real_xgeRenderTargetCreate(xge_render_target, int, int);
int __wrap_xgeRenderTargetCreate(xge_render_target target, int width, int height)
{
	int status = __real_xgeRenderTargetCreate(target, width, height);
	if (sampling && status == XGE_OK) ++current.targets;
	return status;
}

#if XGE_ENABLE_SHAPE_EX
int __real_xgeShapeExCreate(xge_shape_ex*);
int __wrap_xgeShapeExCreate(xge_shape_ex* out)
{
	if (sampling) ++current.paths;
	return __real_xgeShapeExCreate(out);
}
#endif

void* __real_xrtMalloc(size_t);
void* __wrap_xrtMalloc(size_t size)
{
	if (sampling) ++current.allocations;
	return __real_xrtMalloc(size);
}

void* __real_xrtCalloc(size_t, size_t);
void* __wrap_xrtCalloc(size_t count, size_t size)
{
	if (sampling) ++current.allocations;
	return __real_xrtCalloc(count, size);
}

void* __real_xrtRealloc(void*, size_t);
void* __wrap_xrtRealloc(void* ptr, size_t size)
{
	if (sampling) ++current.allocations;
	return __real_xrtRealloc(ptr, size);
}

void xuiFrameProbeStart(void)
{
	current = (frame_stats){0};
	sampling = 1;
}

void xuiFrameProbeStop(void)
{
	sampling = 0;
}

void xuiFrameProbeCollect(int drawn)
{
	if (current.final != (unsigned)(drawn > 0) || current.paths != 0) {
		fprintf(stderr, "drawn=%d composition=%llu paths=%llu\n", drawn, current.final, current.paths);
		exit(1);
	}
	total.final += current.final;
	total.passes += current.passes;
	total.flushes += current.flushes;
	total.targets += current.targets;
	total.paths += current.paths;
	total.allocations += current.allocations;
}

void xuiFrameProbeReport(int samples)
{
	double n = samples;
	printf(",%.2f,%.2f,%.2f,%.2f,%.2f,%.2f", total.final/n, total.passes/n, total.flushes/n,
		total.targets/n, total.paths/n, total.allocations/n);
	total = (frame_stats){0};
}
