#include "xui_xge_features.h"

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
