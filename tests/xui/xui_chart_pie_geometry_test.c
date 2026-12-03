#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "xui.h"
#include "xui_test_proxy.h"

#include <float.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <time.h>
#endif

#define PI 3.14159265358979323846
#define CHECK(e) do { if (!(e)) { fprintf(stderr, "line %d: %s\n", __LINE__, #e); exit(1); } } while (0)
#define OK(e) CHECK((e) == XUI_OK)

static xui_context context;
static xui_widget chart;
static xui_test_proxy_state_t proxy;
static uint64_t digest;
static int meshes, triangles, recording, fallback;

static void mix(uint64_t value)
{
	digest = (digest ^ value) * UINT64_C(1099511628211);
}

static void mix_float(float f)
{
	uint32_t bits;
	memcpy(&bits, &f, sizeof(bits));
	mix(bits);
}

static void mix_double(double d)
{
	uint64_t bits;
	memcpy(&bits, &d, sizeof(bits));
	mix(bits);
}

static void mix_rect(xui_rect_t r)
{
	mix(r.fX); mix(r.fY); mix(r.fW); mix(r.fH);
}

static int mesh(xui_proxy p, xui_draw_context d, const xui_mesh_vertex_t* v, int nv,
	const uint32_t* index, int ni, uint32_t flags)
{
	(void)p; (void)d;
	++meshes;
	if ( recording ) {
		mix(nv); mix(ni); mix(flags);
		for ( int i = 0; i < nv; ++i ) {
			mix_float(v[i].fX); mix_float(v[i].fY); mix(v[i].iColor);
		}
		for ( int i = 0; i < ni; ++i ) mix(index[i]);
	}
	return fallback ? XUI_ERROR_UNSUPPORTED : XUI_OK;
}

static int triangle(xui_proxy p, xui_draw_context d, xui_vec2_t a, xui_vec2_t b, xui_vec2_t c, uint32_t color)
{
	(void)p; (void)d;
	++triangles;
	if ( recording ) {
		mix_float(a.fX); mix_float(a.fY); mix_float(b.fX); mix_float(b.fY);
		mix_float(c.fX); mix_float(c.fY); mix(color);
	}
	return XUI_OK;
}

static void setup(void)
{
	xui_widget root;
	xuiTestProxyInit(&proxy);
	proxy.tProxy.drawMeshTriangles = mesh;
	proxy.tProxy.drawTriangleFill = triangle;
	OK(xuiCreate(&context));
	OK(xuiSetProxy(context, &proxy.tProxy));
	OK(xuiInputViewport(context, 920, 690));
	OK(xuiWidgetCreate(context, &root));
	OK(xuiSetRootWidget(context, root));
	OK(xuiWidgetSetRect(root, (xui_rect_t){0, 0, 920, 690}));
	OK(xuiChartCreate(context, &chart, NULL));
	OK(xuiWidgetAddChild(root, chart));
	OK(xuiWidgetSetRect(chart, (xui_rect_t){19, 27, 831, 609}));
	OK(xuiChartSetAnimation(chart, 0, 0));
	OK(xuiChartSetLegendVisible(chart, 0));
}

static void sample(float x, float y)
{
	xui_chart_hit_t hit;
	OK(xuiChartHitTest(chart, x, y, &hit));
	mix(hit.iPart); mix(hit.iSeries); mix(hit.iItem);
	mix_rect(hit.tRect); mix_float(hit.fX); mix_float(hit.fY);
}

static uint64_t snapshot(int count)
{
	const float rates[] = {0.0f, 0.16f, 0.27f, 0.45f, 0.62f, 0.79f, 0.95f, 1.0f, 1.1f};
	digest = UINT64_C(14695981039346656037);
	meshes = triangles = 0;
	recording = 1;
	OK(xuiWidgetInvalidate(chart, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER));
	OK(xuiRenderPrepare(context));
	CHECK(meshes == count && (!fallback || count == 0 || triangles >= 2 * count));
	mix(meshes); mix(triangles);
	CHECK(xuiWidgetGetAccessibleNodeCount(chart) == count + 1);
	for ( int i = 1; i <= count; ++i ) {
		xui_accessible_node_t node = {.iSize = sizeof(node)};
		OK(xuiWidgetGetAccessibleNode(chart, i, &node));
		CHECK(node.tBounds.fW > 0 && node.tRange.fValue > 0.0 && node.tRange.fMax >= node.tRange.fValue);
		mix(node.iId); mix(node.iState); mix(node.iRow); mix(node.iColumn); mix(node.iRowCount);
		mix_rect(node.tBounds); mix_double(node.tRange.fValue); mix_double(node.tRange.fMax);
	}
	xui_rect_t plot = xuiChartGetPlotRect(chart);
	float cx = plot.fX + plot.fW * 0.5f, cy = plot.fY + plot.fH * 0.5f;
	float radius = (plot.fW < plot.fH ? plot.fW : plot.fH) * 0.42f;
	for ( size_t i = 0; i < sizeof(rates) / sizeof(rates[0]); ++i ) {
		float r = radius * rates[i];
		sample(cx, cy - r); sample(cx + r, cy); sample(cx, cy + r); sample(cx - r, cy);
		for ( int j = 0; j < 512; ++j ) {
			double angle = (j + 0.173) * 2.0 * PI / 512;
			sample(cx + r * (float)cos(angle), cy + r * (float)sin(angle));
		}
	}
	recording = 0;
	return digest;
}

static void check_cardinal_hit(int series, int item, int dx, int dy)
{
	xui_rect_t plot = xuiChartGetPlotRect(chart);
	float cx = plot.fX + plot.fW * 0.5f, cy = plot.fY + plot.fH * 0.5f;
	float r = (plot.fW < plot.fH ? plot.fW : plot.fH) * 0.42f * 0.45f;
	xui_chart_hit_t hit;
	OK(xuiChartHitTest(chart, cx + dx * r, cy + dy * r, &hit));
	CHECK(hit.iPart == XUI_CHART_HIT_SERIES && hit.iSeries == series && hit.iItem == item);
}

static void geometry(void)
{
	xui_chart_point_t dense[128] = {0}, sparse[4099] = {0};
	xui_chart_point_t nonpositive[] = {{.value = -0.0}, {.value = -DBL_MAX}, {.value = 0.0}};
	int first, empty, last;
	OK(xuiChartAddSeries(chart, XUI_CHART_SERIES_PIE, "Dense", &first));
	OK(xuiChartAddSeries(chart, XUI_CHART_SERIES_PIE, "Empty ring", &empty));
	OK(xuiChartAddSeries(chart, XUI_CHART_SERIES_PIE, "Sparse", &last));
	int positives = 0;
	for ( int i = 0; i < 128; ++i ) dense[i].value = DBL_MAX;
	for ( int i = 0; i < 4099; ++i ) {
		if ( i % 31 != 0 ) sparse[i].value = i % 2 ? -1.0 : -0.0;
		else {
			switch ( positives % 7 ) {
			case 0: sparse[i].value = DBL_MAX; break;
			case 1: sparse[i].value = DBL_MIN; break;
			case 2: sparse[i].value = DBL_MAX * 0x1p-57; break;
			default: sparse[i].value = DBL_MAX / (1 + positives); break;
			}
			++positives;
		}
	}
	OK(xuiChartSetSeriesData(chart, first, dense, 128));
	OK(xuiChartSetSeriesData(chart, empty, nonpositive, 3));
	OK(xuiChartSetSeriesData(chart, last, sparse, 4099));
	printf("geometry sectors-zero-ring %016" PRIx64 "\n", snapshot(128 + positives));
	OK(xuiChartSetPieInnerRadius(chart, 0.27f));
	OK(xuiChartSetSeriesVisible(chart, empty, 0));
	printf("geometry donut-hidden-ring %016" PRIx64 "\n", snapshot(128 + positives));
	for ( int i = 0; i < 128; ++i ) dense[i].value = DBL_MIN;
	dense[64].value = DBL_MAX;
	OK(xuiChartSetSeriesData(chart, first, dense, 128));
	printf("geometry dominant-tiny-plateaus %016" PRIx64 "\n", snapshot(128 + positives));
	check_cardinal_hit(first, 0, 0, -1);
	dense[0].value = DBL_MAX;
	OK(xuiChartSetSeriesData(chart, first, dense, 128));
	printf("geometry inclusive-interior-plateau %016" PRIx64 "\n", snapshot(128 + positives));
	check_cardinal_hit(first, 0, 0, 1);
	OK(xuiChartSetPieMode(chart, XUI_CHART_PIE_ROSE));
	dense[32].value = DBL_MAX; /* Radius rejects slot 31, but slot 32 can still own their exact shared edge. */
	OK(xuiChartSetSeriesData(chart, first, dense, 128));
	printf("geometry rose-donut-gaps %016" PRIx64 "\n", snapshot(128 + positives));
	check_cardinal_hit(first, 32, 1, 0);
	OK(xuiWidgetSetRect(chart, (xui_rect_t){1, 7, 607, 477}));
	fallback = 1;
	printf("geometry rose-resized-triangles %016" PRIx64 "\n", snapshot(128 + positives));
	fallback = 0;
	OK(xuiChartSetSeriesData(chart, first, NULL, 0));
	OK(xuiChartSetSeriesVisible(chart, empty, 1));
	printf("geometry rose-cleared-ring %016" PRIx64 "\n", snapshot(positives));
	OK(xuiChartClearSeries(chart));
	printf("geometry no-series %016" PRIx64 "\n", snapshot(0));
}

static void reject(int series, xui_chart_point_t* points, int count, size_t limit, int nodes, uint64_t before)
{
	xallocationbudget* budget = NULL;
	xallocationscope scope = {0};
	xallocationbudgetinfo info = {.Size = sizeof(info)};
	CHECK(xrtAllocationBudgetCreate(limit, &budget) && xrtAllocationBudgetEnter(budget, &scope));
	int rc = xuiChartSetSeriesData(chart, series, points, count);
	CHECK(xrtAllocationBudgetLeave(&scope));
	xrtClearError();
	CHECK(xrtAllocationBudgetInfo(budget, &info));
	xrtAllocationBudgetFree(budget);
	CHECK(rc == XUI_ERROR_OUT_OF_MEMORY && info.PeakBytes == limit && info.Rejections == 1 &&
		info.LiveBytes == 0 && info.LiveCount == 0);
	CHECK(snapshot(nodes) == before);
	printf("rollback %d points: denied after %zu bytes, no live blocks, identical geometry and IDs\n", count, limit);
}

static void rollback(int faults)
{
	xui_chart_point_t points[99] = {0};
	int series;
	OK(xuiChartAddSeries(chart, XUI_CHART_SERIES_PIE, "Rollback", &series));
	for ( int i = 0; i < 99; ++i ) points[i].value = 1.0 + i;
	OK(xuiChartSetSeriesData(chart, series, points, 70));
	OK(xuiChartSetSeriesData(chart, series, points, 65));
	uint64_t before = snapshot(65);
	points[42].value = DBL_MAX;
	if ( faults ) reject(series, points, 65, 65 * sizeof(*points), 65, before);
	for ( int i = 0; i < 99; i += 2 ) points[i].value = 0.0;
	points[41].value = DBL_MAX;
	size_t indexed = sizeof(points) + 49 * sizeof(int);
	if ( faults ) {
		reject(series, points, 99, indexed, 65, before);
		/* Fits the points, sparse index and one checkpoint, but not a new ID run. */
		reject(series, points, 99, indexed + 2 * sizeof(double), 65, before);
	}
	points[41].value = NAN;
	CHECK(xuiChartSetSeriesData(chart, series, points, 99) == XUI_ERROR_INVALID_ARGUMENT && snapshot(65) == before);
	points[41].value = DBL_MAX;
	OK(xuiChartSetSeriesData(chart, series, points, 99));
	uint64_t after = snapshot(49);
	CHECK(after != before);
	printf("rollback retry %016" PRIx64 "\n", after);
}

static int cmp_double(const void* a, const void* b)
{
	double x = *(const double*)a, y = *(const double*)b;
	return (x > y) - (x < y);
}

static double seconds_per_tick(void)
{
#if defined(_WIN32)
	LARGE_INTEGER f;
	CHECK(QueryPerformanceFrequency(&f));
	return 1.0 / (double)f.QuadPart;
#else
	return 1e-9;
#endif
}

static uint64_t ticks(void)
{
#if defined(_WIN32)
	LARGE_INTEGER t;
	CHECK(QueryPerformanceCounter(&t));
	return (uint64_t)t.QuadPart;
#else
	struct timespec t;
	CHECK(clock_gettime(CLOCK_MONOTONIC, &t) == 0);
	return (uint64_t)t.tv_sec * UINT64_C(1000000000) + (uint64_t)t.tv_nsec;
#endif
}

static void benchmark(void)
{
	enum { REPS = 2048, SAMPLES = 5, DRAWS = 9 };
	const int sizes[] = {1024, 8192, 65536};
	xui_vec2_t samples[REPS];
	int series;
	const double tick_seconds = seconds_per_tick();
	OK(xuiChartAddSeries(chart, XUI_CHART_SERIES_PIE, "Dense", &series));
	for ( size_t s = 0; s < sizeof(sizes) / sizeof(sizes[0]); ++s ) {
		int n = sizes[s];
		xui_chart_point_t* points = calloc((size_t)n, sizeof(*points));
		CHECK(points != NULL);
		for ( int i = 0; i < n; ++i ) points[i].value = 1 + i % 19;
		OK(xuiChartSetSeriesData(chart, series, points, n));
		free(points);
		OK(xuiRenderPrepare(context));
		xui_rect_t plot = xuiChartGetPlotRect(chart);
		float cx = plot.fX + plot.fW * 0.5f, cy = plot.fY + plot.fH * 0.5f;
		float r = (plot.fW < plot.fH ? plot.fW : plot.fH) * 0.27f;
		for ( int i = 0; i < REPS; ++i ) {
			double a = (i + 0.5) * 2 * PI / REPS;
			samples[i] = (xui_vec2_t){cx + r * (float)cos(a), cy + r * (float)sin(a)};
		}
		double node_us[SAMPLES], hit_us[SAMPLES], draw_ms[SAMPLES];
		for ( int m = 0; m < SAMPLES; ++m ) {
			uint64_t start = ticks();
			for ( int i = 0; i < REPS; ++i ) {
				int index = (i * 65521) % n + 1;
				xui_accessible_node_t node = {.iSize = sizeof(node)};
				OK(xuiWidgetGetAccessibleNode(chart, index, &node));
				CHECK(node.iRow == index - 1 && node.tRange.fMax == 19.0);
			}
			node_us[m] = (ticks() - start) * tick_seconds * 1e6 / REPS;
			start = ticks();
			for ( int i = 0; i < REPS; ++i ) {
				xui_chart_hit_t hit;
				OK(xuiChartHitTest(chart, samples[i].fX, samples[i].fY, &hit));
				CHECK(hit.iPart == XUI_CHART_HIT_SERIES);
			}
			hit_us[m] = (ticks() - start) * tick_seconds * 1e6 / REPS;
			meshes = 0;
			start = ticks();
			for ( int i = 0; i < DRAWS; ++i ) {
				OK(xuiWidgetInvalidate(chart, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER));
				OK(xuiRenderPrepare(context));
			}
			uint64_t end = ticks();
			CHECK(meshes == n * DRAWS);
			draw_ms[m] = (end - start) * tick_seconds * 1e3 / DRAWS;
		}
		qsort(node_us, SAMPLES, sizeof(*node_us), cmp_double);
		qsort(hit_us, SAMPLES, sizeof(*hit_us), cmp_double);
		qsort(draw_ms, SAMPLES, sizeof(*draw_ms), cmp_double);
		printf("bench %5d: node %8.3f us, hit %8.3f us, draw %7.3f ms\n",
			n, node_us[SAMPLES / 2], hit_us[SAMPLES / 2], draw_ms[SAMPLES / 2]);
	}
}

int main(int argc, char** argv)
{
	setup();
	if ( argc == 1 ) geometry();
	else if ( strcmp(argv[1], "--rollback") == 0 ) rollback(1);
	else if ( strcmp(argv[1], "--rollback-reference") == 0 ) rollback(0);
	else if ( strcmp(argv[1], "--bench") == 0 ) benchmark();
	else CHECK(0);
	xuiDestroy(context);
	return 0;
}
