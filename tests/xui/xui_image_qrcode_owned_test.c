#include "xui_control_pixel_test.h"

static bool owned_hold(const void* raw) { ++*(int*)raw; return true; }
static bool owned_drop(const void* raw) { return --*(int*)raw >= 0; }
static bool owned_refs(const void* raw, size_t* out) { *out = (size_t)*(const int*)raw; return true; }
static bool owned_trace(const void* raw, xrtownershipvisitor visit, void* user) { return true; }

static int surface_finalized(xui_proxy proxy, void* raw)
{
	++**(int**)raw;
	return XUI_OK;
}

int main(void)
{
	static const xrtownershipops ops = {owned_refs, owned_trace};
	xui_test_proxy_state_t state;
	xui_proxy proxy = NULL;
	xui_context context = NULL;
	xui_surface first = NULL, second = NULL;
	xui_widget image = NULL, qr = NULL;
	xui_rect_t source = {0, 0, 8, 8};
	int refs = 1, firstDrops = 0, secondDrops = 0, thirdDrops = 0;
	xui_callback_owner_t owner = {{&refs, &ops}, owned_hold, owned_drop};
	void* payload = NULL;
	xuiTestProxyInit(&state);
	state.tProxy.fontLoadSystem = NULL;
	PIXEL_CHECK(xuiProxyCreateOwned(&state.tProxy, &owner, &proxy) == XUI_OK && proxy);
	if (!proxy) goto cleanup;
	PIXEL_CHECK(xuiCreateOwned(proxy, &context) == XUI_OK && context);
	if (!context) goto cleanup;
	PIXEL_CHECK(xuiSurfaceCreateOwned(proxy, sizeof(int*), surface_finalized, &first, &payload) == XUI_OK && first);
	if (!first) goto cleanup;
	*(int**)payload = &firstDrops;
	PIXEL_CHECK(xuiSurfaceCreateOwned(proxy, sizeof(int*), surface_finalized, &second, &payload) == XUI_OK && second);
	if (!second) goto cleanup;
	*(int**)payload = &secondDrops;
	xui_image_desc_t img = {.iSize = sizeof(img), .pSurface = first, .tSrc = source};
	xui_qrcode_desc_t code = {.iSize = sizeof(code), .sValue = "owned", .pIconSurface = first, .tIconSrc = source};
	PIXEL_CHECK(xuiImageCreate(context, &image, &img) == XUI_OK && image);
	PIXEL_CHECK(xuiQrCodeCreate(context, &qr, &code) == XUI_OK && qr);
	if (!image || !qr) goto cleanup;
	PIXEL_CHECK(xuiSurfaceReleaseChecked(first) == XUI_OK && firstDrops == 0);
	first = NULL;
	PIXEL_CHECK(xuiImageSetSurface(image, second) == XUI_OK && firstDrops == 0);
	PIXEL_CHECK(xuiQrCodeSetIcon(qr, second, source, 16) == XUI_OK && firstDrops == 1);
	PIXEL_CHECK(xuiSurfaceReleaseChecked(second) == XUI_OK && secondDrops == 0);
	second = NULL;
	PIXEL_CHECK(xuiQrCodeSetIcon(qr, NULL, (xui_rect_t){0}, 0) == XUI_OK && secondDrops == 0);
	PIXEL_CHECK(xuiWidgetDestroyChecked(image) == XUI_OK && secondDrops == 1);
	PIXEL_CHECK(xuiSurfaceCreateOwned(proxy, sizeof(int*), surface_finalized, &first, &payload) == XUI_OK && first);
	if (!first) goto cleanup;
	*(int**)payload = &thirdDrops;
	PIXEL_CHECK(xuiQrCodeSetIcon(qr, first, source, 16) == XUI_OK);
	PIXEL_CHECK(xuiSurfaceReleaseChecked(first) == XUI_OK && thirdDrops == 0);
	first = NULL;
	PIXEL_CHECK(xuiWidgetDestroyChecked(qr) == XUI_OK && firstDrops == 1 && secondDrops == 1 && thirdDrops == 1);
cleanup:
	if (first) xuiSurfaceReleaseChecked(first);
	if (second) xuiSurfaceReleaseChecked(second);
	if (context) PIXEL_CHECK(xuiDestroyChecked(context) == XUI_OK);
	if (proxy) PIXEL_CHECK(xuiProxyReleaseChecked(proxy) == XUI_OK && refs == 1);
	return pixel_result("xui_image_qrcode_owned_test");
}
