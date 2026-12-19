#include "xui_control_fixture.h"

static const xui_curve_key_t sample[] = {
	{5, 0, 0.1f, 0, 2.7f}, {7, 0.25f, 0.8f, 0.7f, 0.2f},
	{8, 0.65f, 0.49f, -0.2f, -1.5f}, {9, 1, 0.86f, 1.9f, 0}
};
static int phases[5];
static xui_curve_edit_t last;
static int destroyOnCommit;

static void edit(xui_widget widget, const xui_curve_edit_t* e, void* user)
{
	(void)user;
	++phases[e->iPhase];
	last = *e;
	if (destroyOnCommit && e->iPhase == XUI_CURVE_EDIT_COMMIT) xuiWidgetDestroy(widget);
}

static void sampling(void)
{
	CHECK(xuiCurveEditorEvaluate(w, 0, 42) == 42);
	OK(xuiCurveEditorSetKeys(w, sample, 1));
	CHECK(xuiCurveEditorEvaluate(w, 100, 0) == 0.1f);
	OK(xuiCurveEditorSetKeys(w, sample, 4));
	OK(xuiCurveEditorSetSelectedKey(w, 7));
	xui_curve_key_t k[9];
	int count;
	CHECK(xuiCurveEditorCopyKeys(w, k, 2, &count) == XUI_ERROR_BUFFER_TOO_SMALL && count == 4);
	OK(xuiCurveEditorCopyKeys(w, k, 9, &count));
	k[3].iId = 7;
	CHECK(xuiCurveEditorSetKeys(w, k, 4) == XUI_ERROR_INVALID_ARGUMENT);
	k[1].fTime = NAN;
	CHECK(xuiCurveEditorSetKeys(w, k, 2) == XUI_ERROR_INVALID_ARGUMENT);
	CHECK(xuiCurveEditorGetSelectedKey(w) == 7 && xuiCurveEditorGetKeyCount(w) == 4);
	OK(xuiCurveEditorSetPreset(w, XUI_CURVE_PRESET_PARTICLE));
	CHECK(xuiCurveEditorAddKey(w, &(xui_curve_key_t){.fTime = 12}, NULL) == XUI_ERROR_INVALID_ARGUMENT);
	CHECK(xuiCurveEditorSetKeys(w, k, 9) == XUI_ERROR_LIMIT_EXCEEDED);
	for (int mode = 0; mode <= 2; ++mode) {
		OK(xuiCurveEditorSetInterpolation(w, mode));
		CHECK(xuiCurveEditorEvaluate(w, -1, 0) == sample[0].fValue);
		CHECK(xuiCurveEditorEvaluate(w, 0.25f, 0) == sample[1].fValue);
		CHECK(xuiCurveEditorEvaluate(w, 2, 0) == sample[3].fValue);
		if (mode == XUI_CURVE_STEP) CHECK(xuiCurveEditorEvaluate(w, 0.24999f, 0) == sample[0].fValue);
#if XGE_ENABLE_PARTICLES
		xge_particle_curve_t particle = {.iCount = 4, .iInterpolation = mode};
		for (int i = 0; i < 4; ++i)
			particle.arrKeys[i] = (xge_particle_key_t){sample[i].fTime, sample[i].fValue,
				sample[i].fInTangent, sample[i].fOutTangent};
		for (int i = -10; i <= 1010; ++i) {
			float t = i / 1000.0f;
			CHECK(fabsf(xuiCurveEditorEvaluate(w, t, -1) - xgeParticleCurveEval(&particle, t, -1)) < 0.000002f);
		}
#endif
		draw(0);
	}
	OK(xuiCurveEditorSetPreset(w, XUI_CURVE_PRESET_GENERAL));
	uint64_t id;
	OK(xuiCurveEditorAddKey(w, &(xui_curve_key_t){.fTime = -2}, &id));
	CHECK(id && xuiCurveEditorGetSelectedKey(w) == 7);
	CHECK(xuiCurveEditorSetPreset(w, XUI_CURVE_PRESET_PARTICLE) == XUI_ERROR_INVALID_ARGUMENT);
	OK(xuiCurveEditorRemoveKey(w, id));
	OK(xuiCurveEditorSetKeys(w, (xui_curve_key_t[]){{1, 0, 0, 0, 4}, {2, 1, 0, -4, 0}}, 2));
	OK(xuiCurveEditorFitView(w));
	xui_curve_view_t view;
	OK(xuiCurveEditorGetView(w, &view));
	CHECK(view.fValueMax > 1 && view.fValueMin < 0);
	CHECK(xuiCurveEditorEvaluate(w, 0.5f, 0) == 1);
	OK(xuiCurveEditorSetView(w, (xui_curve_view_t){0, 1, 0, 1}));
	OK(xuiCurveEditorSetKeys(w, sample, 4));
	CHECK(!phases[XUI_CURVE_EDIT_COMMIT]);
}

static void pointer(int type, int x, int y, int button)
{
	if (type == 0) OK(xuiInputPointerDown(ui, x, y, button, button));
	if (type == 1) OK(xuiInputPointerMove(ui, x, y, button));
	if (type == 2) OK(xuiInputPointerUp(ui, x, y, button, 0));
	OK(xuiDispatchPendingEvents(ui));
}

static void interactions(void)
{
	draw(0);
	xui_rect_t r = xuiCurveEditorGetPlotRect(w);
	int x = r.fX + r.fW/4, y = r.fY + r.fH/5;
	OK(xuiCurveEditorSetSnap(w, .05f, .05f));
	pointer(0, x, y, 1);
	CHECK(xuiCurveEditorGetSelectedKey(w) == 7 && xuiGetPointerCapture(ui) == w);
	pointer(1, x+15, y+13, 1);
	pointer(1, x+26, y+18, 1);
	draw(0);
	pointer(2, x+26, y+18, 1);
	CHECK(!xuiGetPointerCapture(ui));
	CHECK(phases[XUI_CURVE_EDIT_BEGIN] == 1 && phases[XUI_CURVE_EDIT_PREVIEW] >= 1);
	CHECK(phases[XUI_CURVE_EDIT_COMMIT] == 1 && last.before.iId == 7);
	CHECK(fabsf(last.after.fTime - .35f) < 1e-5 && fabsf(last.after.fValue - .7f) < 1e-5);
	x = r.fX + (int)roundf(r.fW * .35f);
	y = r.fY + (int)roundf(r.fH * .3f);
	pointer(0, x, y, 1);
	pointer(1, x+230, y, 1);
	xui_curve_key_t k;
	OK(xuiCurveEditorGetKey(w, 7, &k));
	CHECK(k.fTime < .65f && k.fTime > .35f);
	OK(xuiInputKeyDown(ui, XUI_KEY_ESCAPE, 0));
	pointer(2, x+230, y, 1);
	OK(xuiCurveEditorGetKey(w, 7, &k));
	CHECK(fabsf(k.fTime-.35f) < 1e-5 && phases[XUI_CURVE_EDIT_CANCEL] == 1);
	int hx = x + (int)roundf(.30f * r.fW * .44f);
	int hy = y - (int)roundf(.30f * .2f * r.fH * .44f);
	pointer(0, hx, hy, 1);
	pointer(1, hx, hy+20, 1);
	pointer(2, hx, hy+20, 1);
	OK(xuiCurveEditorGetKey(w, 7, &k));
	CHECK(k.fInTangent == k.fOutTangent && k.fOutTangent < 0);
	OK(xuiInputKeyDown(ui, XUI_KEY_UP, 0));
	OK(xuiCurveEditorGetKey(w, 7, &k));
	CHECK(fabsf(k.fValue - .75f) < 1e-5);
	OK(xuiInputPointerWheel(ui, x, y, 0, 1, 0));
	OK(xuiDispatchPendingEvents(ui));
	xui_curve_view_t v;
	OK(xuiCurveEditorGetView(w, &v));
	CHECK(v.fTimeMax - v.fTimeMin < 1);
	pointer(0, x, y, XUI_POINTER_BUTTON_MIDDLE);
	pointer(1, x+20, y, XUI_POINTER_BUTTON_MIDDLE);
	pointer(2, x+20, y, XUI_POINTER_BUTTON_MIDDLE);
	xui_curve_view_t shifted;
	OK(xuiCurveEditorGetView(w, &shifted));
	CHECK(shifted.fTimeMin < v.fTimeMin);
	OK(xuiCurveEditorSetView(w, (xui_curve_view_t){0, 1, 0, 1}));
	draw(0);
	for (int i = 0; i < 2; ++i) {
		pointer(0, 180, 120, 1);
		pointer(2, 180, 120, 1);
	}
	CHECK(xuiCurveEditorGetKeyCount(w) == 5 && !last.before.iId && last.after.iId);
	OK(xuiInputKeyDown(ui, XUI_KEY_DELETE, 0));
	CHECK(xuiCurveEditorGetKeyCount(w) == 4 && !last.after.iId);
}

static void edgeCases(void)
{
	xui_rect_t r = xuiCurveEditorGetPlotRect(w);
	OK(xuiCurveEditorSetSelectedKey(w, 9));
	OK(xuiCurveEditorSetLimits(w, (xui_curve_limits_t){{0, 1, 0, 1}, 8}));
	OK(xuiInputKeyDown(ui, XUI_KEY_UP, XUI_MOD_SHIFT));
	CHECK(xuiCurveEditorEvaluate(w, 1, -1) == 1);
	int x = r.fX + r.fW, y = r.fY;
	pointer(0, x, y, 1);
	pointer(1, x-10, y+40, 1);
	CHECK(xuiCurveEditorEvaluate(w, 1, -1) < 1);
	OK(xuiReleasePointerCapture(ui, w));
	OK(xuiDispatchPendingEvents(ui));
	CHECK(last.iPhase == XUI_CURVE_EDIT_CANCEL && xuiCurveEditorEvaluate(w, 1, -1) == 1);
	pointer(2, x-10, y+40, 1);
	OK(xuiCurveEditorSetReadOnly(w, 1));
	OK(xuiInputKeyDown(ui, XUI_KEY_DELETE, 0));
	CHECK(xuiCurveEditorGetKeyCount(w) == 4);
	OK(xuiCurveEditorSetReadOnly(w, 0));

	/* A narrow view inside a long curve must match its two boundary spans. */
	enum { N = 16384 };
	xui_curve_key_t* keys = calloc(N, sizeof(*keys));
	CHECK(keys);
	for (int i = 0; i < N; ++i) {
		keys[i].fTime = (float)i;
		keys[i].fValue = (i % 2) ? .8f : .2f;
	}
	OK(xuiCurveEditorSetLimits(w, (xui_curve_limits_t){{0, N, 0, 1}, 0}));
	OK(xuiCurveEditorSetKeys(w, keys, N));
	OK(xuiCurveEditorSetView(w, (xui_curve_view_t){8000.25f, 8001.75f, 0, 1}));
	OK(xuiCurveEditorSetSelectedKey(w, 0));
	OK(xuiCurveEditorSetCursorTime(w, 8001.25f));
	draw(0);
	static unsigned char reference[sizeof(pixels)];
	memcpy(reference, pixels, sizeof(pixels));
	OK(xuiCurveEditorSetKeys(w, keys + 8000, 3));
	free(keys);
	draw(0);
	CHECK(!memcmp(reference, pixels, sizeof(pixels)));
	OK(xuiCurveEditorSetCursorVisible(w, 0));
	draw(0);
	CHECK(memcmp(reference, pixels, sizeof(pixels)));
	OK(xuiCurveEditorSetKeys(w, sample, 4));
}

int main(void)
{
	start();
	OK(xuiCurveEditorCreate(ui, &w, NULL));
	attach(0, 0, W, H);
	OK(xuiCurveEditorSetOnEdit(w, edit, NULL));
	sampling();
	interactions();
	edgeCases();
	OK(xuiCurveEditorSetRadius(w, 8));
	OK(xuiCurveEditorSetSelectedKey(w, 7));
	destroyOnCommit = 1;
	OK(xuiInputKeyDown(ui, XUI_KEY_DELETE, 0));
	finish();
	puts("CurveEditor passed");
	return 0;
}
