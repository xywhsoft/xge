#include "xui.h"
#include "xui_test_recorder.h"

#include <stdio.h>

static int failures;
#define CHECK(expr) ((expr) ? 1 : (++failures, fprintf(stderr, "%d: %s\n", __LINE__, #expr), 0))
#define REQUIRE(expr) do { if (!CHECK(expr)) goto cleanup; } while (0)

static xui_draw_text_proc base_draw;
static xui_font expected_font;
static uint32_t message_color;
static int draws, message_draws, wrong_font;

static int track_draw(xui_test_hooks group, xui_draw_context draw, const xui_text_item_t* item,
	xui_rect_t rect, uint32_t color, uint32_t flags)
{
	++draws;
	if (color == message_color) ++message_draws;
	if (item->pFont != expected_font) ++wrong_font;
	return base_draw(group, draw, item, rect, color, flags);
}

static int paint(xui_context context, xui_font font, const char* phase)
{
	expected_font = font;
	draws = message_draws = wrong_font = 0;
	if (!CHECK(xuiRenderPrepare(context) == XUI_OK)) return 0;
	printf("%s: text draws=%d, message draws=%d, wrong font=%d\n",
		phase, draws, message_draws, wrong_font);
	CHECK(font ? draws > 0 && wrong_font == 0 : draws == 0);
	return message_draws;
}

typedef struct {
	int clicks, clicked, closes, closed, reason;
} events_t;

static void clicked(xui_toast toast, int id, void* user)
{
	events_t* events = user;
	(void)toast;
	++events->clicks;
	events->clicked = id;
}

static void closed(xui_toast toast, int id, int reason, void* user)
{
	events_t* events = user;
	(void)toast;
	++events->closes;
	events->closed = id;
	events->reason = reason;
}

static int click(xui_context context, xui_rect_t rect)
{
	float x = rect.fX + rect.fW * 0.5f, y = rect.fY + rect.fH * 0.5f;
	return xuiInputPointerMove(context, x, y, 0) == XUI_OK &&
		xuiDispatchPendingEvents(context) == XUI_OK &&
		xuiInputPointerDown(context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT) == XUI_OK &&
		xuiDispatchPendingEvents(context) == XUI_OK &&
		xuiInputPointerUp(context, x, y, XUI_POINTER_BUTTON_LEFT, 0) == XUI_OK &&
		xuiDispatchPendingEvents(context) == XUI_OK && xuiUpdate(context, 0.0f) == XUI_OK;
}

static int same_rect(xui_rect_t a, xui_rect_t b)
{
	return a.fX == b.fX && a.fY == b.fY && a.fW == b.fW && a.fH == b.fH;
}

static const char message[] = "Message wraps across several words.";

static void inherited_stack(xui_context context, xui_widget focus, xui_font small, xui_font large)
{
	xui_toast toast = NULL;
	xui_toast_metrics_t metrics;
	xui_toast_colors_t colors;
	xui_rect_t lead, tail, grown, moved;
	xui_widget first, second;
	events_t events = {0};
	int first_id, second_id, pending_id, lines, changes;

	REQUIRE(xuiSetDefaultFont(context, small) == XUI_OK);
	REQUIRE(xuiToastCreate(context, &toast, NULL) == XUI_OK);
	CHECK(xuiToastGetFont(toast) == small);
	REQUIRE(xuiToastSetPlacement(toast, XUI_TOAST_PLACEMENT_BOTTOM_RIGHT) == XUI_OK);
	REQUIRE(xuiToastGetMetrics(toast, &metrics) == XUI_OK && xuiToastGetColors(toast, &colors) == XUI_OK);
	message_color = colors.iMutedTextColor;
	metrics.iMaxVisible = 2;
	REQUIRE(xuiToastSetMetrics(toast, &metrics) == XUI_OK && xuiToastSetClose(toast, closed, &events) == XUI_OK);
	first_id = xuiToastShow(toast, XUI_TOAST_TYPE_INFO, "Lead", message, 0.0f, clicked, &events);
	second_id = xuiToastShow(toast, XUI_TOAST_TYPE_INFO, "Timed", "", 1.0f, NULL, NULL);
	pending_id = xuiToastShow(toast, XUI_TOAST_TYPE_INFO, "Queued", "", 0.0f, clicked, &events);
	REQUIRE(first_id > 0 && second_id > first_id && pending_id > second_id);
	REQUIRE(xuiToastGetActiveCount(toast) == 2 && xuiToastGetPendingCount(toast) == 1);
	first = xuiToastGetItemWidget(toast, 0);
	second = xuiToastGetItemWidget(toast, 1);
	REQUIRE(xuiUpdate(context, 0.375f) == XUI_OK);
	lines = paint(context, small, "inherited small");
	CHECK(lines > 0);
	lead = xuiToastGetItemRect(toast, 0);
	tail = xuiToastGetItemRect(toast, 1);
	changes = xuiToastGetChangeCount(toast);

	REQUIRE(xuiSetDefaultFont(context, large) == XUI_OK && xuiUpdate(context, 0.25f) == XUI_OK);
	CHECK(xuiToastGetFont(toast) == large);
	grown = xuiToastGetItemRect(toast, 0);
	moved = xuiToastGetItemRect(toast, 1);
	printf("stack: lead height %d -> %d, sibling y %d -> %d\n", lead.fH, grown.fH, tail.fY, moved.fY);
	CHECK(grown.fH > lead.fH && moved.fY < tail.fY);
	CHECK(grown.fY + grown.fH == lead.fY + lead.fH && moved.fY + moved.fH + metrics.fGap == grown.fY);
	CHECK(paint(context, large, "inherited large") > lines);
	CHECK(same_rect(grown, xuiWidgetGetRect(first)) && same_rect(moved, xuiWidgetGetRect(second)));
	CHECK(xuiHitTest(context, moved.fX + 4, moved.fY + 4, XUI_WIDGET_HIT_DEFAULT) == second);
	CHECK(!xuiWidgetGetFocusable(first) && !xuiWidgetGetTabStop(first));
	CHECK(xuiToastGetActiveCount(toast) == 2 && xuiToastGetPendingCount(toast) == 1 &&
		xuiToastGetChangeCount(toast) == changes && xuiGetFocusWidget(context) == focus && events.closes == 0);

	REQUIRE(xuiUpdate(context, 0.375f) == XUI_OK);
	CHECK(events.closes == 1 && events.closed == second_id && events.reason == XUI_TOAST_CLOSE_TIMEOUT &&
		xuiToastGetExpireCount(toast) == 1 && xuiToastGetActiveCount(toast) == 2 && xuiToastGetPendingCount(toast) == 0);
	CHECK(xuiGetFocusWidget(context) == focus);
	CHECK(click(context, xuiToastGetItemRect(toast, 0)) && events.clicks == 1 && events.clicked == first_id &&
		events.closes == 2 && events.closed == first_id && events.reason == XUI_TOAST_CLOSE_CLICK);
	CHECK(click(context, xuiToastGetCloseRect(toast, 0)) && events.clicks == 1 &&
		events.closes == 3 && events.closed == pending_id && events.reason == XUI_TOAST_CLOSE_BUTTON);
	CHECK(xuiToastGetActiveCount(toast) == 0);

cleanup:
	if (toast) xuiToastDestroy(toast);
}

static void pin_and_clear(xui_context context, xui_font small, xui_font large)
{
	xui_toast toast = NULL;
	xui_toast_desc_t desc = {.iSize = sizeof(desc), .pFont = small};
	xui_theme_t theme = {.iSize = sizeof(theme)};
	xui_rect_t initial, expanded;

	REQUIRE(xuiSetDefaultFont(context, small) == XUI_OK);
	REQUIRE(xuiToastCreate(context, &toast, &desc) == XUI_OK);
	REQUIRE(xuiToastShow(toast, XUI_TOAST_TYPE_INFO, "Pinned", message, 0.0f, NULL, NULL) > 0);
	initial = xuiToastGetItemRect(toast, 0);
	paint(context, small, "explicit small");
	REQUIRE(xuiSetDefaultFont(context, large) == XUI_OK && xuiUpdate(context, 0.0f) == XUI_OK);
	CHECK(xuiToastGetFont(toast) == small && same_rect(initial, xuiToastGetItemRect(toast, 0)));
	REQUIRE(xuiToastSetFont(toast, NULL) == XUI_OK);
	expanded = xuiToastGetItemRect(toast, 0);
	CHECK(xuiToastGetFont(toast) == large);
	CHECK(expanded.fH > initial.fH);
	paint(context, large, "override cleared");

	REQUIRE(xuiGetTheme(context, &theme) == XUI_OK);
	theme.pFont = small;
	REQUIRE(xuiSetTheme(context, &theme) == XUI_OK && xuiUpdate(context, 0.0f) == XUI_OK);
	printf("cleared override: height %d -> %d (expected %d)\n",
		expanded.fH, xuiToastGetItemRect(toast, 0).fH, initial.fH);
	CHECK(xuiToastGetFont(toast) == small && same_rect(initial, xuiToastGetItemRect(toast, 0)));
	paint(context, small, "theme small");

	REQUIRE(xuiSetDefaultFont(context, NULL) == XUI_OK && xuiUpdate(context, 0.0f) == XUI_OK);
	CHECK(xuiToastGetFont(toast) == NULL);
	paint(context, NULL, "no Context font");
	REQUIRE(xuiSetDefaultFont(context, large) == XUI_OK && xuiUpdate(context, 0.0f) == XUI_OK);
	CHECK(same_rect(expanded, xuiToastGetItemRect(toast, 0)));
	paint(context, large, "Context font restored");

cleanup:
	if (toast) xuiToastDestroy(toast);
}

static bool proxy_hold(const void* user) { ++*(size_t*)user; return true; }
static bool proxy_drop(const void* user) { --*(size_t*)user; return true; }
static bool proxy_count(const void* user, size_t* count) { *count = *(const size_t*)user; return true; }
static bool proxy_trace(const void* user, xrtownershipvisitor visit, void* data) { return true; }
static int finalize_font(xui_resource_group group, void* data) { **(int**)data += 1; return XUI_OK; }

static void owned_override(const xui_context_desc_t* desc)
{
	xui_test_recorder_t owned;
	xuiTestRecorderInit(&owned);
	static const xrtownershipops ops = {proxy_count, proxy_trace};
	size_t refs = 1;
	xui_callback_owner_t owner = {{&refs, &ops}, proxy_hold, proxy_drop};
	xui_context context = NULL;
	xui_resource_group group = NULL;
	xui_toast toast = NULL;
	xui_font font = NULL;
	void* payload = NULL;
	int finalized = 0;
	REQUIRE(xuiTestGroupCreate(&owned.hooks, &owner, &group) == XUI_OK);
	REQUIRE(xuiTestGroupContext(group,desc,&context) == XUI_OK);
	REQUIRE(xuiToastCreate(context, &toast, NULL) == XUI_OK && xuiToastGetFont(toast) == NULL);
	REQUIRE(xuiFontCreateOwned(group, sizeof(int*), finalize_font, &font, &payload) == XUI_OK);
	*(int**)payload = &finalized;
	REQUIRE(xuiToastSetFont(toast, font) == XUI_OK && xuiToastGetFont(toast) == font);
	REQUIRE(xuiToastSetFont(toast, NULL) == XUI_OK);
	printf("owned override: clearing override finalized font %d time(s) before caller release\n", finalized);
	CHECK(finalized == 0);
cleanup:
	if (toast) CHECK(xuiToastDestroyChecked(toast) == XUI_OK);
	if (context) CHECK(xuiDestroyChecked(context) == XUI_OK);
	if (font && !finalized) CHECK(xuiFontReleaseChecked(font) == XUI_OK && finalized == 1);
	if (group) CHECK(xuiInternalGroupReleaseChecked(group) == XUI_OK && refs == 1);
}

int main(void)
{
	xui_context context = NULL;
	xui_widget root = NULL, focus = NULL;
	xui_font small = NULL, large = NULL;
	xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_test_recorder_t state;
	xuiTestRecorderInit(&state);
	xui_test_hooks group = &state.hooks;
	base_draw = group->drawText;
	group->drawText = track_draw;
	REQUIRE(xuiCreateEx(&desc, &context) == XUI_OK && xuiTestRecord(context, group) == XUI_OK);
	REQUIRE(xuiInputViewport(context, 640, 480) == XUI_OK && xuiWidgetCreate(context, &root) == XUI_OK &&
		xuiSetRootWidget(context, root) == XUI_OK && xuiWidgetCreate(context, &focus) == XUI_OK &&
		xuiWidgetAddChild(root, focus) == XUI_OK && xuiWidgetSetFocusable(focus, 1) == XUI_OK &&
		xuiSetFocusWidget(context, focus) == XUI_OK && xuiLayout(context) == XUI_OK);
	REQUIRE(group->fontLoadMemory(group, &small, "small", 5, 16.0f, XUI_FONT_FORMAT_TTF) == XUI_OK &&
		group->fontLoadMemory(group, &large, "large", 5, 34.0f, XUI_FONT_FORMAT_TTF) == XUI_OK);
	inherited_stack(context, focus, small, large);
	pin_and_clear(context, small, large);
	owned_override(&desc);

cleanup:
	if (context) xuiDestroy(context);
	if (small) group->fontDestroy(group, small);
	if (large) group->fontDestroy(group, large);
	printf("Toast default font: %s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
	return failures != 0;
}
