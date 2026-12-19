/* Scale edges independently so adjacent logical rectangles remain adjacent.
 * The unit-density path does no floating-point coordinate conversion. */
static int __xuiScaleEdge(int64_t value, float scale)
{
	double x = (double)value * scale;
	if ( x >= INT32_MAX ) return INT32_MAX;
	if ( x <= INT32_MIN ) return INT32_MIN;
	return (int)round(x);
}

static xui_rect_t __xuiScaleRect(xui_rect_t r, float scale)
{
	if ( scale == 1.0f ) return r;
	int x = __xuiScaleEdge(r.fX, scale);
	int y = __xuiScaleEdge(r.fY, scale);
	int64_t right = __xuiScaleEdge((int64_t)r.fX + r.fW, scale);
	int64_t bottom = __xuiScaleEdge((int64_t)r.fY + r.fH, scale);
	return (xui_rect_t){x, y,
		right <= x ? 0 : right - x > INT32_MAX ? INT32_MAX : (int)(right - x),
		bottom <= y ? 0 : bottom - y > INT32_MAX ? INT32_MAX : (int)(bottom - y)};
}

static int __xuiScaleSize(int* width, int* height, float scale)
{
	if ( scale != 1.0f ) {
		*width = __xuiScaleEdge(*width, scale);
		*height = __xuiScaleEdge(*height, scale);
	}
	if ( *width <= 0 || *height <= 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( *width > INT32_MAX / 4 || *height > INT32_MAX / (*width * 4) ) return XUI_ERROR_OUT_OF_MEMORY;
	return XUI_OK;
}

static int __xuiScaledTargetCreate(xui_surface surface, int width, int height)
{
	surface->iLogicalWidth = width;
	surface->iLogicalHeight = height;
	surface->fScale = surface->tOwned.pGroup->fRenderScale;
	int result = __xuiScaleSize(&width, &height, surface->fScale);
	if ( result != XUI_OK ) return result;
	return xgeRenderTargetCreate(&surface->tTarget, width, height);
}

/* Rebuild only targets that receive a write. The resize operation rebinds
 * XGE's pending texture uploads before publishing the new backing storage. */
static int __xuiScaledTargetPrepare(xui_surface surface)
{
	float scale = surface->tOwned.pGroup->fRenderScale;
	if ( scale == surface->fScale ) return XUI_OK;
	int width = surface->iLogicalWidth, height = surface->iLogicalHeight;
	int result = __xuiScaleSize(&width, &height, scale);
	if ( result != XUI_OK ) return result;
	xge_sampler_t sampler = xgeTextureGetSampler(&surface->tTarget.tTexture);
	result = xgeRenderTargetResize(&surface->tTarget, width, height);
	if ( result != XGE_OK ) return result;
	surface->fScale = scale;
	__xuiXgeSurfaceBump(surface);
	return xgeTextureSetSampler(&surface->tTarget.tTexture, &sampler);
}

/* Use the same rounded edges for full uploads and partial updates. A local
 * width ratio loses the fractional phase when the update starts mid-row. */
static void __xuiExpandPixels(unsigned char* dst, xui_rect_t rect, float scale,
	const unsigned char* src, xui_rect_i_t area, int stride)
{
	int top = 0;
	for ( int y = 0; y < area.iH; ++y ) {
		int bottom = __xuiScaleEdge(area.iY + y + 1, scale) - rect.fY;
		if ( bottom == top ) continue;
		unsigned char* row = dst + (size_t)top * rect.fW * 4;
		const unsigned char* input = src + (size_t)y * stride;
		int left = 0;
		for ( int x = 0; x < area.iW; ++x ) {
			int right = __xuiScaleEdge(area.iX + x + 1, scale) - rect.fX;
			while ( left < right ) {
				memcpy(row + left * 4, input + x * 4, 4);
				++left;
			}
		}
		while ( ++top < bottom ) memcpy(dst + (size_t)top * rect.fW * 4, row, rect.fW * 4);
	}
}

static int __xuiScaledUpdate(xui_surface surface, xui_rect_i_t area, const void* pixels, int stride)
{
	if ( !pixels || area.iX < 0 || area.iY < 0 || area.iW <= 0 || area.iH <= 0 ||
	     area.iW > surface->iLogicalWidth - area.iX || area.iH > surface->iLogicalHeight - area.iY ||
	     area.iW > INT32_MAX / 4 ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( stride <= 0 ) stride = area.iW * 4;
	if ( stride < area.iW * 4 ) return XUI_ERROR_INVALID_ARGUMENT;
	int result = __xuiScaledTargetPrepare(surface);
	if ( result != XUI_OK ) return result;
	xui_rect_t rect = __xuiScaleRect((xui_rect_t){area.iX, area.iY, area.iW, area.iH}, surface->fScale);
	if ( !rect.fW || !rect.fH ) return XUI_OK;
	void* scaled = NULL;
	if ( rect.fW != area.iW || rect.fH != area.iH ) {
		scaled = xrtMalloc((size_t)rect.fW * rect.fH * 4);
		if ( !scaled ) return XUI_ERROR_OUT_OF_MEMORY;
		__xuiExpandPixels(scaled, rect, surface->fScale, pixels, area, stride);
		pixels = scaled;
		stride = rect.fW * 4;
	}
	result = xgeTextureUpdateRGBA(&surface->tTarget.tTexture, rect.fX, rect.fY, rect.fW, rect.fH, pixels, stride);
	if ( scaled ) xrtFree(scaled);
	return result;
}

static int __xuiReadLogical(xui_surface surface, void* pixels, int stride)
{
	if ( surface->fScale == 1.0f ) return xgeRenderTargetReadPixels(&surface->tTarget, pixels, stride);
	int width = surface->iLogicalWidth, height = surface->iLogicalHeight;
	int pw = surface->tTarget.iWidth, ph = surface->tTarget.iHeight;
	if ( !pixels || width > INT32_MAX / 4 ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( stride <= 0 ) stride = width * 4;
	if ( stride < width * 4 ) return XUI_ERROR_INVALID_ARGUMENT;
	unsigned char* physical = xrtMalloc((size_t)pw * ph * 4);
	if ( !physical ) return XUI_ERROR_OUT_OF_MEMORY;
	int result = xgeRenderTargetReadPixels(&surface->tTarget, physical, pw * 4);
	if ( result == XGE_OK ) {
		/* Sample the center of each logical pixel, including the last
		 * subpixel when the target is smaller than its logical extent. */
		for ( int y = 0; y < height; ++y ) {
			int sy = (int)((y + 0.5) * surface->fScale);
			const unsigned char* row = physical + (size_t)(sy < ph ? sy : ph - 1) * pw * 4;
			unsigned char* output = (unsigned char*)pixels + (size_t)y * stride;
			for ( int x = 0; x < width; ++x ) {
				int sx = (int)((x + 0.5) * surface->fScale);
				memcpy(output + x * 4, row + (sx < pw ? sx : pw - 1) * 4, 4);
			}
		}
	}
	xrtFree(physical);
	return result;
}

int xuiSurfaceReadPixels(xui_surface surface, void* pixels, int stride, xui_surface_read_extent_t* extent)
{
	if ( !extent || !__xuiXgeSurfaceValid(surface) ) return XUI_ERROR_INVALID_ARGUMENT;
	int result = __xuiXgeSurfaceSize(surface, &extent->iWidth, &extent->iHeight);
	if ( result != XGE_OK || !pixels ) return result;
	if ( extent->iWidth > INT32_MAX / 4 || stride < extent->iWidth * 4 ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( surface->iFlags & XUI_SURFACE_USAGE_TARGET )
		return xgeRenderTargetReadPixels(&surface->tTarget, pixels, stride);
	return xgeTextureReadPixels(&surface->tTexture, pixels, stride);
}

static int __xuiFontAtScale(xui_font font, float scale, xge_font* out)
{
	if ( scale == 1.0f ) {
		*out = &font->tFont;
		return XUI_OK;
	}
	if ( !font->pScaled || font->pScaled->scale != scale ) {
		xui_scaled_font_t* next = xrtCalloc(1, sizeof(*next));
		if ( !next ) return XUI_ERROR_OUT_OF_MEMORY;
		next->refs = 1;
		next->scale = scale;
		float size = font->tFont.fSize * scale;
		int result = xgeFontCreateSized(&next->font, &font->tFont, size);
		if ( result == XGE_OK && font->bHasFallback ) {
			result = xgeFontCreateSized(&next->fallback, &font->tFallbackFont, size);
			if ( result == XGE_OK ) xgeFontSetFallback(&next->font, &next->fallback);
		}
		if ( result != XGE_OK ) {
			__xuiScaledFontRelease(next);
			return result;
		}
		__xuiScaledFontRelease(font->pScaled);
		font->pScaled = next;
	}
	*out = &font->pScaled->font;
	return XUI_OK;
}
