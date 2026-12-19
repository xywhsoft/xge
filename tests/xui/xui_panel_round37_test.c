#define XRT_MODULE_ALL
#include "extlibs/xrt/xrt.h"
#include "xui.h"
#include "xui_test_recorder.h"

#include <assert.h>
#include <stdio.h>

static bool sameRect(xui_rect_t a, xui_rect_t b)
{
	return a.fX == b.fX && a.fY == b.fY && a.fW == b.fW && a.fH == b.fH;
}

static bool panelChrome(void)
{
	xui_test_recorder_t backend;
	xui_context context;
	xui_widget root, panel;
	xuiTestRecorderInit(&backend);
	assert(xuiCreate(&context) == XUI_OK);
	assert(xuiTestRecord(context, &backend.hooks) == XUI_OK);
	assert(xuiInputViewport(context, 360, 260) == XUI_OK);
	assert(xuiWidgetCreate(context, &root) == XUI_OK);
	assert(xuiSetRootWidget(context, root) == XUI_OK);
	assert(xuiWidgetSetRect(root, (xui_rect_t){0, 0, 360, 260}) == XUI_OK);
	assert(xuiPanelCreate(context, &panel, NULL) == XUI_OK);
	assert(xuiWidgetSetRect(panel, (xui_rect_t){12, 16, 220, 150}) == XUI_OK);
	assert(xuiWidgetAddChild(root, panel) == XUI_OK);
	assert(xuiRenderPrepare(context) == XUI_OK);

	xui_widget header = xuiPanelGetHeaderWidget(panel);
	xui_widget client = xuiPanelGetClientWidget(panel);
	xui_surface cache = xuiWidgetGetCacheSurface(panel, xuiWidgetGetStateId(panel));
	uint32_t color = XUI_COLOR_RGBA(12, 45, 78, 255);
	assert(xuiPanelSetClientColor(panel, color) == XUI_OK);
	assert(xuiRenderPrepare(context) == XUI_OK && cache != NULL);
	xui_rect_t panelBefore = xuiWidgetGetRect(panel);
	xui_rect_t before = xuiPanelGetClientRect(panel);
	assert(sameRect(xuiTestSurfaceGetLastRectFillColorRect(cache, color), before));
	assert(xuiWidgetSetMargin(client, (xui_thickness_t){12, 5, 7, 3}) == XUI_OK);
	assert(xuiRenderPrepare(context) == XUI_OK);
	xui_rect_t after = xuiPanelGetClientRect(panel);
	xui_rect_t painted = xuiTestSurfaceGetLastRectFillColorRect(cache, color);
	assert(!sameRect(before, after) && sameRect(panelBefore, xuiWidgetGetRect(panel)));
	bool geometry = sameRect(painted, after);
	printf("%s warm client chrome: arranged=(%d,%d %dx%d) painted=(%d,%d %dx%d)\n",
		geometry ? "PASS" : "FAIL", after.fX, after.fY, after.fW, after.fH,
		painted.fX, painted.fY, painted.fW, painted.fH);

	xuiTestSurfaceReset(cache);
	assert(xuiRenderPrepare(context) == XUI_OK && xuiTestSurfaceGetDrawCount(cache) == 0);
	uint32_t headerColor = xuiPanelGetHeaderColor(panel);
	assert(xuiPanelSetHeaderHeight(panel, 0) == XUI_OK);
	assert(xuiRenderPrepare(context) == XUI_OK && !xuiWidgetGetVisible(header));
	assert(xuiTestSurfaceGetRectFillColorCount(cache, headerColor) == 0);
	assert(xuiPanelSetHeaderHeight(panel, 28) == XUI_OK);
	assert(xuiRenderPrepare(context) == XUI_OK && xuiWidgetGetVisible(header));
	assert(xuiTestSurfaceGetRectFillColorCount(cache, headerColor) == 1);
	assert(xuiDestroyChecked(context) == XUI_OK);
	return geometry;
}

typedef struct icon_probe_t {
	xui_widget panel;
	xui_surface expected;
	xui_rect_t source;
	xerror* error;
	int calls;
	bool coherent;
} icon_probe_t;

static bool holdOwner(const void* raw) { ++*(size_t*)raw; return true; }
static bool dropOwner(const void* raw) { assert(*(const size_t*)raw > 0); --*(size_t*)raw; return true; }
static bool countOwner(const void* raw, size_t* count) { *count = *(const size_t*)raw; return *count != 0; }
static bool traceOwner(const void* raw, xrtownershipvisitor visit, void* user)
{
	(void)raw;
	(void)visit;
	(void)user;
	return true;
}

static int finalizeIcon(xui_resource_group group, void* raw)
{
	(void)group;
	icon_probe_t* probe = *(icon_probe_t**)raw;
	++probe->calls;
	probe->coherent = xuiPanelGetIconSurface(probe->panel) == probe->expected &&
		sameRect(xuiPanelGetIconSource(probe->panel), probe->source) &&
		xuiWidgetGetVisible(xuiPanelGetIconWidget(probe->panel)) == (probe->expected != NULL);
	xrtSetErrorTake(xrtErrorRef(probe->error));
	return XUI_ERROR_BACKEND_FAILED;
}

static int iconDesc(xui_test_hooks group, xui_surface icon, xui_surface_desc_t* desc)
{
	(void)group;
	(void)icon;
	*desc = (xui_surface_desc_t){.iWidth = 16, .iHeight = 16};
	return XUI_OK;
}

static int iconGeneration(xui_test_hooks group, xui_surface icon, uint32_t* generation)
{
	(void)group;
	(void)icon;
	*generation = 1;
	return XUI_OK;
}

static bool iconCleanup(void)
{
	static const xrtownershipops ownerOps = {countOwner, traceOwner};
	xui_test_recorder_t backend;
	size_t refs = 1;
	const xui_callback_owner_t owner = {{&refs, &ownerOps}, holdOwner, dropOwner};
	const xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_resource_group group;
	xui_context context;
	xui_surface icon;
	void* payload;
	icon_probe_t probe = {0};
	xuiTestRecorderInit(&backend);
	backend.hooks.surfaceGetDesc = iconDesc;
	backend.hooks.surfaceGetGeneration = iconGeneration;
	assert(xuiTestGroupCreate(&backend.hooks, &owner, &group) == XUI_OK);
	assert(xuiTestGroupContext(group, &desc, &context) == XUI_OK);
	assert(xuiPanelCreate(context, &probe.panel, NULL) == XUI_OK);
	assert(xuiSurfaceCreateOwned(group, sizeof(icon_probe_t*), finalizeIcon, &icon, &payload) == XUI_OK);
	*(icon_probe_t**)payload = &probe;
	assert(xuiPanelSetIcon(probe.panel, icon, (xui_rect_t){2, 3, 8, 9}) == XUI_OK);
	assert(xuiSurfaceReleaseChecked(icon) == XUI_OK && probe.calls == 0);
	xrtSetErrorKind(XERR_RANGE);
	probe.error = xrtTakeError();
	assert(probe.error != NULL);
	int result = xuiPanelSetIcon(probe.panel, NULL, probe.source);
	bool error = result == XUI_ERROR_BACKEND_FAILED && xrtGetError() == probe.error;
	xrtClearError();
	xrtErrorFree(probe.error);
	bool published = xuiPanelGetIconSurface(probe.panel) == NULL &&
		sameRect(xuiPanelGetIconSource(probe.panel), probe.source) && !xuiWidgetGetVisible(xuiPanelGetIconWidget(probe.panel));
	bool pass = error && published && probe.calls == 1 && probe.coherent;
	printf("%s owned icon clear: status=%d error=%d calls=%d coherent-in-drop=%d coherent-on-return=%d\n",
		pass ? "PASS" : "FAIL", result, error, probe.calls, probe.coherent, published);
	assert(xuiDestroyChecked(context) == XUI_OK);
	assert(xuiInternalGroupReleaseChecked(group) == XUI_OK && refs == 1);
	return pass;
}

int main(void)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	bool chrome = panelChrome();
	bool icon = iconCleanup();
	return chrome && icon ? 0 : 1;
}
