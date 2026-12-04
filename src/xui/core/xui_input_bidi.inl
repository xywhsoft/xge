#include "xui_visual_bidi.inl"

static void __xuiInputBidiCleanup(xui_widget widget, xui_input_data_t* data,
	xui_cleanup_receipt_t* receipt, bool defer)
{
	xuiVisualBidiCleanup(widget->pContext, &data->pBidiLayout, receipt, defer);
}

static int __xuiInputBidiBuild(xui_widget widget, xui_input_data_t* data,
	xui_font font, const char* text, int bytes)
{
	xui_text_bidi bidi = NULL;
	int result = xuiInternalTextBidiCreate(text, (size_t)bytes, XUI_BIDI_AUTO_LTR, &bidi);
	if ( result == XUI_OK )
		result = xuiInternalTextBidiParagraphCount(bidi) == 1 ?
			xuiVisualBidiBuild(widget, font, text, bidi, 0, (size_t)bytes, &data->pBidiLayout) :
			XUI_ERROR_UNSUPPORTED;
	xuiInternalTextBidiFree(bidi);
	if ( result == XUI_OK ) {
		data->tBidiCache.version = data->iTextVersion;
		data->tBidiCache.composing = data->bImeComposing != 0;
		data->tBidiCache.composition = data->iBidiImeVersion;
		data->tBidiCache.dpi = widget->pContext->iDpiGeneration;
		data->tBidiCache.font = font;
	}
	return result;
}

static const xui_input_bidi_layout* __xuiInputBidiEnsure(xui_widget widget, xui_input_data_t* data,
	xui_font font, const char* display)
{
	if ( !font || !display || data->bPassword || data->bBidiBuilding ||
	     (!data->bMaybeBidi && !data->bImeMaybeBidi) ) return NULL;
	bool composing = data->bImeComposing != 0;
	const xui_input_bidi_layout* layout = data->pBidiLayout;
	if ( layout && layout->valid && data->tBidiCache.version == data->iTextVersion && data->tBidiCache.composing == composing &&
	     (!composing || data->tBidiCache.composition == data->iBidiImeVersion) && data->tBidiCache.font == font &&
	     data->tBidiCache.dpi == widget->pContext->iDpiGeneration ) return layout;
	xui_proxy proxy = xuiInternalContextGetProxy(widget->pContext);
	xui_proxy_caps_t caps;
	if ( !proxy || !proxy->drawText || !proxy->drawClipGet || !proxy->drawClipSet || !proxy->drawClipClear ||
	     xuiGetProxyCaps(widget->pContext, &caps) != XUI_OK || !(caps.iCaps & XUI_PROXY_CAP_TEXT_RTL) ) return NULL;
	int bytes = composing ? (int)strlen(display) : data->iTextLength;
	if ( !xuiVisualBidiCandidate(display, bytes) ) {
		if ( !composing ) data->bMaybeBidi = false;
		return NULL;
	}
	if ( xuiVisualBidiReady(layout, widget->pContext->pOwnedProxy != NULL) != XUI_OK ) return NULL;
	int updating = data->bTextUpdating;
	if ( !updating ) data->bTextUpdating = 2;
	data->bBidiBuilding = true;
	xui_cleanup_receipt_t receipt = {0};
	xuiInternalCleanupStart(&receipt, XUI_OK);
	__xuiInputBidiCleanup(widget, data, &receipt, false);
	int result = xuiInternalCleanupEnd(NULL, &receipt);
	if ( result == XUI_OK && !data->pBidiLayout && xuiInternalWidgetIsValid(widget) )
		result = __xuiInputBidiBuild(widget, data, font, display, bytes);
	data->bBidiBuilding = false;
	data->bTextUpdating = updating;
	return result == XUI_OK && data->pBidiLayout && data->pBidiLayout->valid ? data->pBidiLayout : NULL;
}

static int __xuiInputBidiDraw(xui_proxy proxy, xui_draw_context draw, const xui_input_bidi_layout* layout,
	xui_font font, const char* text, xui_rect_t content, double origin, uint32_t color)
{
	return xuiVisualBidiDraw(proxy, draw, layout, font, text, content, origin, content.fY, color, true);
}
