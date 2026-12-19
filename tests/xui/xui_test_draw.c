/* Link-time drawing substitute for suites that omit the XGE translation unit.
 * Native silhouettes and clip restoration are tested in xui_radius_test.c. */
#include "xui_box.h"
#include "xui_xge_features.h"

int xuiInternalDrawBox(xui_proxy proxy, xui_draw_context draw, xui_rect_t rect,
	float radius, uint32_t fill, float width, uint32_t border)
{
	(void)radius;
	if ( !proxy || !draw ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( rect.fW <= 0 || rect.fH <= 0 ) return XUI_OK;
	int status = (fill & 255u) ? proxy->drawRectFill(proxy, draw, rect, fill) : XUI_OK;
	if ( status != XUI_OK || width <= 0 || !(border & 255u) ) return status;
	return proxy->drawRectStroke(proxy, draw, rect, width, border);
}

int xuiInternalFillBoxPart(xui_proxy proxy, xui_draw_context draw, xui_rect_t box,
	xui_rect_t part, float radius, uint32_t fill)
{
	(void)box;
	return xuiInternalDrawBox(proxy, draw, part, radius, fill, 0, 0);
}

int xuiInternalComposeSurface(xui_composition_t* composition, xui_surface source,
	xui_rect_t src, xui_rect_t dst)
{
	xui_proxy proxy = composition->pProxy;
	return proxy->surfaceDrawTo(proxy, composition->pTarget, source, src, dst, XUI_COLOR_WHITE, 0);
}

int xuiInternalComposeEnd(xui_composition_t* composition)
{
	(void)composition;
	return XUI_OK;
}

int xuiInternalXgeDrawBuiltinIcon(xui_proxy proxy, xui_draw_context draw,
	const char* name, xui_rect_t rect, uint32_t color)
{
	(void)proxy;
	(void)draw;
	(void)name;
	(void)rect;
	(void)color;
	return XUI_ERROR_UNSUPPORTED;
}
