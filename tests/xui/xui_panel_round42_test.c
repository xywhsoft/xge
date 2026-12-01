#include "xui_test_proxy.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "Panel line %d: %s\n", __LINE__, #c); exit(2); } } while (0)
#define OK(c) CHECK((c) == XUI_OK)

typedef struct panel_probe_t {
	xui_context context;
	xui_widget panel;
	xui_widget header;
	xui_widget target;
	xui_widget content;
	int phase;
	int captureLost;
	int blur;
	int clicks;
} panel_probe_t;

static int onHeader(xui_widget widget, const xui_event_t* event, void* raw)
{
	panel_probe_t* probe = raw;
	CHECK(widget == probe->header);
	switch ( event->iType ) {
	case XUI_EVENT_POINTER_DOWN:
		probe->target = event->pTarget;
		probe->phase = event->iPhase;
		break;
	case XUI_EVENT_POINTER_CAPTURE_LOST:
		CHECK(event->pTarget == widget && !xuiWidgetGetEffectiveVisible(widget));
		CHECK(xuiGetPointerCapture(probe->context) == NULL);
		++probe->captureLost;
		return xuiSetPointerCapture(probe->context, probe->content);
	case XUI_EVENT_BLUR:
		CHECK(event->pTarget == widget && xuiGetFocusWidget(probe->context) == NULL);
		++probe->blur;
		return xuiSetFocusWidget(probe->context, probe->content);
	case XUI_EVENT_POINTER_CLICK:
		++probe->clicks;
		break;
	}
	return XUI_OK;
}

static void press(panel_probe_t* probe, int x, int y)
{
	probe->target = NULL;
	probe->phase = 0;
	OK(xuiInputPointerDown(probe->context, x, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
	OK(xuiDispatchPendingEvents(probe->context));
}

static void release(panel_probe_t* probe, int x, int y)
{
	OK(xuiInputPointerUp(probe->context, x, y, XUI_POINTER_BUTTON_LEFT, 0));
	OK(xuiDispatchPendingEvents(probe->context));
}

int main(void)
{
	xui_test_proxy_state_t proxy;
	panel_probe_t probe = {0};
	xui_widget root, title, icon;
	xui_surface surface;
	xui_font font;
	xui_vec2_t first, again;
	const xui_rect_t source = {0, 0, 16, 16};
	const xui_panel_desc_t desc = {.iSize = sizeof(desc), .sTitle = "Panel audit", .bClipClient = 1};
	setvbuf(stdout, NULL, _IONBF, 0);
	xuiTestProxyInit(&proxy);
	OK(xuiCreate(&probe.context));
	OK(xuiSetProxy(probe.context, &proxy.tProxy));
	OK(proxy.tProxy.fontLoadMemory(&proxy.tProxy, &font, "body", 4, 14, XUI_FONT_FORMAT_TTF));
	OK(xuiSetDefaultFont(probe.context, font));
	OK(xuiInputViewport(probe.context, 360, 250));
	OK(xuiWidgetCreate(probe.context, &root));
	OK(xuiSetRootWidget(probe.context, root));
	OK(xuiPanelCreate(probe.context, &probe.panel, &desc));
	OK(xuiWidgetSetRect(probe.panel, (xui_rect_t){20, 30, 240, 160}));
	OK(xuiWidgetAddChild(root, probe.panel));
	probe.header = xuiPanelGetHeaderWidget(probe.panel);
	title = xuiPanelGetTitleWidget(probe.panel);
	icon = xuiPanelGetIconWidget(probe.panel);
	OK(xuiWidgetCreate(probe.context, &probe.content));
	OK(xuiWidgetSetPreferredSize(probe.content, (xui_vec2_t){90, 25}));
	OK(xuiWidgetSetFocusable(probe.content, 1));
	OK(xuiPanelAddChild(probe.panel, probe.content));
	OK(xuiWidgetSetEventHandler(probe.header, XUI_EVENT_POINTER_DOWN, onHeader, &probe));
	OK(xuiTestSurfaceCreate(&proxy, &surface, 16, 16, 0));
	OK(xuiPanelSetIcon(probe.panel, surface, source));
	OK(xuiRenderPrepare(probe.context));

	xui_rect_t h = xuiWidgetGetWorldRect(probe.header);
	xui_rect_t i = xuiWidgetGetWorldRect(icon);
	xui_rect_t t = xuiWidgetGetWorldRect(title);
	int x = i.fX + i.fW / 2, y = i.fY + i.fH / 2;
	int titleX = t.fX + t.fW / 2;
	CHECK(h.fW == 240 && h.fH == 28 && i.fW == 16 && i.fH == 16 &&
		x > h.fX && titleX > x && y > h.fY && y < h.fY + h.fH);
	CHECK(xuiWidgetGetVisible(icon) && xuiPanelGetIconSurface(probe.panel) == surface);
	xui_surface iconCache = xuiWidgetGetCacheSurface(icon, xuiWidgetGetStateId(icon));
	CHECK(iconCache != NULL && xuiTestSurfaceGetDrawCount(iconCache) > 0);
	CHECK(xuiTestProxyGetTextMeasureCount(&proxy) + xuiTestProxyGetTextShapeCount(&proxy) > 0);
	CHECK(xuiHitTest(probe.context, titleX, y, XUI_WIDGET_HIT_DEFAULT) == probe.header);
	press(&probe, titleX, y);
	CHECK(probe.target == probe.header && probe.phase == XUI_EVENT_PHASE_TARGET);
	release(&probe, titleX, y);
	xui_widget hit = xuiHitTest(probe.context, x, y, XUI_WIDGET_HIT_DEFAULT);
	press(&probe, x, y);
	bool iconPass = hit == probe.header && probe.target == probe.header && probe.phase == XUI_EVENT_PHASE_TARGET;
	printf("%s decorative icon: hit=%s, pointer target=%s, phase=%d\n", iconPass ? "PASS" : "FAIL",
		hit == icon ? "icon" : hit == probe.header ? "header" : "other",
		probe.target == icon ? "icon" : probe.target == probe.header ? "header" : "other", probe.phase);
	release(&probe, x, y);
	OK(xuiWidgetSetHitTestVisible(icon, 1));
	CHECK(xuiHitTest(probe.context, x, y, XUI_WIDGET_HIT_DEFAULT) == icon);
	OK(xuiWidgetSetHitTestVisible(icon, 0));
	OK(xuiPanelSetIcon(probe.panel, NULL, (xui_rect_t){0}));
	OK(xuiRenderPrepare(probe.context));
	CHECK(!xuiWidgetGetVisible(icon) && xuiHitTest(probe.context, x, y, XUI_WIDGET_HIT_DEFAULT) == probe.header);
	press(&probe, x, y);
	CHECK(probe.target == probe.header && probe.phase == XUI_EVENT_PHASE_TARGET);
	release(&probe, x, y);
	proxy.tProxy.surfaceDestroy(&proxy.tProxy, surface);

	OK(xuiWidgetSetFocusable(probe.header, 1));
	OK(xuiWidgetSetEventHandler(probe.header, XUI_EVENT_POINTER_CAPTURE_LOST, onHeader, &probe));
	OK(xuiWidgetSetEventHandler(probe.header, XUI_EVENT_BLUR, onHeader, &probe));
	OK(xuiWidgetSetEventHandler(probe.header, XUI_EVENT_POINTER_CLICK, onHeader, &probe));
	press(&probe, x, y);
	OK(xuiSetPointerCapture(probe.context, probe.header));
	CHECK(xuiGetFocusWidget(probe.context) == probe.header && xuiGetPointerCapture(probe.context) == probe.header);
	OK(xuiPanelSetHeaderHeight(probe.panel, 0));
	CHECK(xuiGetFocusWidget(probe.context) == probe.content && xuiGetPointerCapture(probe.context) == probe.content);
	OK(xuiRenderPrepare(probe.context));
	CHECK(!xuiWidgetGetEffectiveVisible(title) && xuiPanelGetClientRect(probe.panel).fY == 0 &&
		xuiHitTest(probe.context, x, y, XUI_WIDGET_HIT_DEFAULT) == probe.content);
	release(&probe, x, y);
	CHECK(probe.captureLost == 1 && probe.blur == 1 && probe.clicks == 0);
	OK(xuiReleasePointerCapture(probe.context, probe.content));
	OK(xuiPanelSetHeaderHeight(probe.panel, 28));
	OK(xuiRenderPrepare(probe.context));
	CHECK(xuiGetFocusWidget(probe.context) == probe.content && xuiGetPointerCapture(probe.context) == NULL &&
		xuiWidgetGetEffectiveVisible(title) && xuiPanelGetClientRect(probe.panel).fY == 28 &&
		xuiHitTest(probe.context, x, y, XUI_WIDGET_HIT_DEFAULT) == probe.header);
	printf("PASS collapse/reopen: capture-lost=%d, blur=%d, stale header clicks=%d, client y=0/28\n",
		probe.captureLost, probe.blur, probe.clicks);

	OK(xuiWidgetMeasure(title, (xui_vec2_t){180, 28}, &first));
	xuiTestProxyResetTextCounters(&proxy);
	for ( int n = 0; n < 4; ++n ) {
		OK(xuiWidgetMeasure(title, (xui_vec2_t){180, 28}, &again));
		CHECK(first.fX == again.fX && first.fY == again.fY);
		OK(xuiRenderPrepare(probe.context));
	}
	CHECK(xuiTestProxyGetTextMeasureCount(&proxy) == 0 && xuiTestProxyGetTextShapeCount(&proxy) == 0);
	printf("PASS warm title: %.0fx%.0f, four passes, no proxy measure or shape\n", first.fX, first.fY);
	OK(xuiDestroyChecked(probe.context));
	proxy.tProxy.fontDestroy(&proxy.tProxy, font);
	return iconPass ? 0 : 1;
}
