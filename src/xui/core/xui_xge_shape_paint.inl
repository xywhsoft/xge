/* An owned glyph result keeps the XUI font carrier alive, including its
 * fallback carrier. XGE's run holds native references but borrows their struct
 * addresses; freeing the wrapper before the run would leave dangling pointers. */
typedef struct xui_scaled_run_t {
    xge_glyph_run_t run;
    xui_scaled_font_t* font;
} xui_scaled_run_t;

typedef struct xui_xge_shape_paint {
    xui_scaled_run_t* pixels;
    xge_glyph_run_t run;
    xui_font font;
    uint64_t iCreatorThread;
} xui_xge_shape_paint;
/* Keep caret geometry and line breaks in logical units. Physical glyphs
 * use the same script, language, context and byte offsets at the target DPI. */
static int __xuiXgeScaledPaint(xui_xge_shape_paint* paint, xge_text_shape_desc_t* desc, float scale)
{
    int result = __xuiFontAtScale(paint->font, scale, &desc->pFont);
    if (result != XUI_OK) return result;
    xui_scaled_run_t* pixels = xrtCalloc(1, sizeof(*pixels));
    if (!pixels) return XUI_ERROR_OUT_OF_MEMORY;
    result = xgeTextShape(desc, &pixels->run);
    if (result != XGE_OK) {
        xrtFree(pixels);
        return result;
    }
    pixels->font = paint->font->pScaled;
    ++pixels->font->refs;
    paint->pixels = pixels;
    return XUI_OK;
}

static bool __xuiXgeShapePaintDropReady(const void* raw)
{return raw && ((const xui_xge_shape_paint*)raw)->iCreatorThread==xrtThreadCurrentId();}
static int __xuiXgeShapePaintFreeChecked(void* owned,bool* consumed)
{
    if(consumed)*consumed=false;
    if(!owned || !consumed)return XUI_ERROR_INVALID_ARGUMENT;
    xui_xge_shape_paint* paint=owned;
    if(!__xuiXgeShapePaintDropReady(paint))return XUI_ERROR_BUSY;
    xui_font font=paint->font;
    xerror* previous=xrtTakeError();int status=XUI_OK;xerror* first=NULL;
    if (paint->pixels) {
        xgeGlyphRunFree(&paint->pixels->run);
        __xuiScaledFontRelease(paint->pixels->font);
        xrtFree(paint->pixels);
        paint->pixels = NULL;
    }
    xgeGlyphRunFree(&paint->run);
    first=xrtTakeError();if(first)status=XUI_ERROR_BACKEND_FAILED;
    bool fontConsumed=true;
    {
        int next=xuiFontReleaseOwnerChecked(font,&fontConsumed);xerror* error=xrtTakeError();
        if(status==XUI_OK && (next!=XUI_OK || error)){status=next==XUI_OK ? XUI_ERROR_CALLBACK_FAILED:next;first=error;}
        else xrtErrorFree(error);
    }
    if(!fontConsumed){
        if(status==XUI_OK)status=XUI_ERROR_INVALID_STATE;
        xrtErrorFree(previous);xrtSetErrorTake(first);return status;
    }
    xrtFree(paint);
    *consumed=true;
    if(status!=XUI_OK){xrtErrorFree(previous);xrtSetErrorTake(first);}else xrtSetErrorTake(previous);
    return status;
}
static void __xuiXgeShapePaintFree(void* owned)
{
    bool consumed=false;int status=__xuiXgeShapePaintFreeChecked(owned,&consumed);
    if(status!=XUI_OK && !xrtGetError())xrtSetErrorKind(XERR_STATE);
}
static bool __xuiXgeShapePaintTrace(const void* raw,xrtownershipvisitor visit,void* user)
{
    if(!raw || !visit)return false;
    const xui_xge_shape_paint* paint=raw;
    if(!xuiInternalResourceManaged(paint->font,XUI_OWNED_FONT))return true;
    return visit(xuiFontOwnership(paint->font),user);
}
static int __xuiXgeShapePaintDrop(void* raw)
{
    bool consumed=false;int status=__xuiXgeShapePaintFreeChecked(raw,&consumed);
    /* The caller admitted this unique owner on its creator thread and calls
     * outside Freeze. It owns one real Font reference, whose release consumes
     * on every semantic result. A diagnostic failure never changes that bit. */
    if(!consumed)abort();
    return status;
}
static const xui_text_paint_ownership_v1_t __xuiXgeShapePaintOwnership={
    sizeof(xui_text_paint_ownership_v1_t),XUI_TEXT_PAINT_OWNERSHIP_V1_TAG,
    __xuiXgeShapePaintDropReady,__xuiXgeShapePaintTrace,__xuiXgeShapePaintDrop
};
static int __xuiXgeShapeGlyphAt(const xge_glyph_run_t* run,int offset)
{
    int lo=0,hi=run->iGlyphCount;
    while(lo<hi){int mid=lo+(hi-lo)/2;
        if(run->pGlyphs[mid].iCluster<(uint32_t)offset)lo=mid+1;else hi=mid;
    }
    return lo;
}
static int __xuiXgeShapeRange(const xui_text_shape_t* shape,int start,int end,
    const xui_xge_shape_paint** output,int* first_out,int* last_out)
{
    const xui_xge_shape_paint* paint;
    int first,last,i;
    if(!shape || shape->iSize<sizeof(*shape) || start<0 || end<start || end>shape->iTextSize)
        return XUI_ERROR_INVALID_ARGUMENT;
    if(!shape->pPaint || shape->paintFree!=__xuiXgeShapePaintFree)return XUI_ERROR_UNSUPPORTED;
    paint=shape->pPaint;
    if(xuiInternalResourceManaged(paint->font,XUI_OWNED_FONT) &&
       !xuiInternalResourceReady(paint->font,XUI_OWNED_FONT))return XUI_ERROR_INVALID_STATE;
    if(end>paint->run.iTextSize)return XUI_ERROR_INVALID_ARGUMENT;
    first=__xuiXgeShapeGlyphAt(&paint->run,start);
    last=__xuiXgeShapeGlyphAt(&paint->run,end);
    /* A caret can divide a ligature but the underlying glyph cannot be
     * submitted twice on separate rows. Reject before any GPU/clip mutation. */
    if(start!=end && (first==last || paint->run.pGlyphs[first].iCluster!=(uint32_t)start ||
        paint->run.pGlyphs[last-1].iClusterEnd!=(uint32_t)end))return XUI_ERROR_UNSUPPORTED;
    for(i=first;i<last;i++)if(paint->run.pGlyphs[i].iFlags & XGE_GLYPH_POSITION_LINE_BREAK)
        return XUI_ERROR_UNSUPPORTED;
    *output=paint;*first_out=first;*last_out=last;return XUI_OK;
}
/* Glyphs remain in logical cluster order. An RTL subset keeps the whole run's
 * visual positions, so its last cluster supplies the subset's left origin.
 * Use the cluster's first glyph, not a mark's position within that cluster. */
static float __xuiXgeShapeRangeOrigin(const xge_glyph_run_t* run,int first,int last)
{
    if(!(run->iFlags & XGE_TEXT_SHAPE_RTL) || first==last ||
        (first==0 && last==run->iGlyphCount))return 0;
    return run->pGlyphs[__xuiXgeShapeGlyphAt(run,(int)run->pGlyphs[last-1].iCluster)].fVisualX;
}
int xuiInternalXgeTextShapeRangeMeasure(const xui_text_shape_t* shape,
    int start,int end,xui_vec2_t* size)
{
    const xui_xge_shape_paint* paint;int first,last,i,result;float pen=0,right=0;
    if(!size)return XUI_ERROR_INVALID_ARGUMENT;
    memset(size,0,sizeof(*size));

    result=__xuiXgeShapeRange(shape,start,end,&paint,&first,&last);
    if(result!=XUI_OK)return result;
    if((paint->run.iFlags & XGE_TEXT_SHAPE_RTL) && start==0 && end==paint->run.iTextSize){
        size->fX=paint->run.fWidth;size->fY=paint->run.fHeight;return XUI_OK;
    }
    float origin=__xuiXgeShapeRangeOrigin(&paint->run,first,last);
    for(i=first;i<last;i++){
        const xge_glyph_position_t* glyph=&paint->run.pGlyphs[i];
        float edge,x=(paint->run.iFlags & XGE_TEXT_SHAPE_RTL)?glyph->fVisualX-origin:pen;
        if(glyph->iItemKind==XGE_TEXT_ITEM_EMOJI)edge=x+glyph->fOffsetX+glyph->fEmojiWidth;
        else{
            xge_glyph_metrics_t metrics;
            result=xgeFontGlyphGetByIndex(glyph->pFont,glyph->iGlyph,&metrics);
            if(result!=XGE_OK)return result;
            edge=x+glyph->fOffsetX+metrics.fX1;
        }
        if(edge>right)right=edge;
        pen+=glyph->fAdvanceX;
    }
    size->fX=fmaxf(pen,right);size->fY=paint->run.fHeight;return XUI_OK;
}
/* Match XGE's snapped atlas rectangles before reusing the outer clip.
 * Advances alone miss bearings, offsets and descenders. */
static bool __xuiXgeInkFits(const xge_glyph_run_t* run,xui_rect_t rect,xui_rect_t clip)
{
    xge_rect_t viewport=xgeViewportGet();
    if((run->iFlags & XGE_TEXT_SHAPE_RTL) || viewport.fX || viewport.fY ||
        viewport.fW!=xgeGetWidth() || viewport.fH!=xgeGetHeight())return false;
    float pen=floorf(rect.fX+.5f),baseline=floorf(rect.fY+run->fAscent+.5f);
    for(int i=0;i<run->iGlyphCount;i++){
        const xge_glyph_position_t* p=&run->pGlyphs[i];
        xge_glyph_t glyph;
        if(p->iItemKind!=XGE_TEXT_ITEM_GLYPH || (p->iFlags & XGE_GLYPH_POSITION_LINE_BREAK) ||
            xgeFontGlyphAtlasGetByIndex(p->pFont,p->iGlyph,&glyph)!=XGE_OK)return false;
        float x=floorf(pen+glyph.fOffsetX+p->fOffsetX+.5f);
        float y=floorf(baseline+glyph.fOffsetY+p->fOffsetY+.5f);
        if(x<clip.fX || x+glyph.iWidth>clip.fX+clip.fW ||
            y<clip.fY || y+glyph.iHeight>clip.fY+clip.fH)return false;
        pen+=p->fAdvanceX;
    }
    return true;
}
void xuiInternalXgeFinishTextBatch(void)
{
    xgeFlush();
}
int xuiInternalXgeDrawTextShapePart(xui_draw_context draw,
    const xui_text_shape_t* shape,int start,int end,xui_rect_t rect,
    uint32_t color,uint32_t flags,float offset,const xui_text_paint_span_t* spans,int count,xui_rect_t clip_rect,bool* pending)
{
    const xui_xge_shape_paint* paint;xge_glyph_run_t view;
    xge_text_paint_span_t small[XUI_XGE_PAINT_SPAN_STACK_CAPACITY],*native=small;
    xge_rect_t saved={0},clip;
    int first,last,i,had_clip=0,clipped=0,result;
    float origin;
    if(!(offset>=-.5f && offset<=.5f) || count<0 || (count && !spans))return XUI_ERROR_INVALID_ARGUMENT;
    result=__xuiXgeShapeRange(shape,start,end,&paint,&first,&last);
    if(result!=XUI_OK)return result;
    if(flags & ~(XUI_TEXT_CLIP|XUI_TEXT_UNDERLINE|XUI_TEXT_RTL))return XUI_ERROR_UNSUPPORTED;
    for(i=0;i<count;i++)if(spans[i].iSize<sizeof(*spans) || spans[i].iStart<0 ||
        spans[i].iEnd<spans[i].iStart || spans[i].iEnd>shape->iTextSize ||
        (i && spans[i].iStart<spans[i-1].iEnd))return XUI_ERROR_INVALID_ARGUMENT;
    if(!__xuiXgeDrawValid(draw))return XUI_ERROR_INVALID_ARGUMENT;
    if(start==end || rect.fW<=0 || rect.fH<=0 || !XGE_COLOR_GET_A(color))return XUI_OK;
    const xge_glyph_run_t* run = &paint->run;
    xge_font font = &paint->font->tFont;
    if (draw->fScale != 1.0f) {
        if (!paint->pixels || paint->pixels->font->scale != draw->fScale) return XUI_ERROR_UNSUPPORTED;
        run = &paint->pixels->run;
        font = &paint->pixels->font->font;
        first = __xuiXgeShapeGlyphAt(run, start);
        last = __xuiXgeShapeGlyphAt(run, end);
        if (first == last || run->pGlyphs[first].iCluster != (uint32_t)start ||
            run->pGlyphs[last-1].iClusterEnd != (uint32_t)end) return XUI_ERROR_UNSUPPORTED;
        offset *= draw->fScale;
        rect = __xuiScaleRect(rect, draw->fScale);
        clip_rect = __xuiScaleRect(clip_rect, draw->fScale);
    }
    view=*run;view.pGlyphs+=first;view.iGlyphCount=last-first;
    origin=__xuiXgeShapeRangeOrigin(run,first,last);
    if(count>(int)(sizeof(small)/sizeof(*small))){
        if((size_t)count>SIZE_MAX/sizeof(*native))return XUI_ERROR_OUT_OF_MEMORY;
        native=xrtMalloc((size_t)count*sizeof(*native));if(!native)return XUI_ERROR_OUT_OF_MEMORY;
    }
    for(i=0;i<count;i++)native[i]=(xge_text_paint_span_t){sizeof(*native),spans[i].iStart,spans[i].iEnd,spans[i].iColor};
    /* The range view borrows glyph/font storage only for this draw. Preserve
     * original cluster/caret offsets for colour spans, and rebase the RTL draw
     * origin without mutating retained glyphs or snapping the shifted origin. */
    if(flags & XUI_TEXT_CLIP){
        float left,right,top,bottom;
        saved=xgeClipGet();had_clip=saved.fW>0 && saved.fH>0;
        clip=__xuiXgeRect(clip_rect);
        if(had_clip){
            left=fmaxf(clip.fX,saved.fX);right=fminf(clip.fX+clip.fW,saved.fX+saved.fW);
            top=fmaxf(clip.fY,saved.fY);bottom=fminf(clip.fY+clip.fH,saved.fY+saved.fH);
            clip=(xge_rect_t){left,top,right-left,bottom-top};
        }
        if(clip.fW<=0 || clip.fH<=0){if(native!=small)xrtFree(native);return XUI_OK;}
        if(!pending || flags!=XUI_TEXT_CLIP || offset || count || !__xuiXgeInkFits(&view,rect,clip_rect)){
            xgeClipSet(clip);clipped=1;
        }
    }
    if(!clipped && (!pending || !*pending))xgeFlush();
    xgeGlyphRunDrawSpans(&view,(float)rect.fX+offset-origin,rect.fY,color,
        XGE_DRAW_SCREEN_SPACE | (offset!=0 || origin!=0?XGE_DRAW_TEXT_SUBPIXEL_X:0),native,count);
    if(flags & XUI_TEXT_UNDERLINE){
        xge_font_metrics_t metrics;float width=0;
        for(i=0;i<view.iGlyphCount;i++)width+=view.pGlyphs[i].fAdvanceX;
        if(xgeFontGetMetrics(font,&metrics)==XGE_OK){
            float y=rect.fY+view.fAscent+metrics.fUnderlinePosition;
            xgeShapeLinePx((float)rect.fX+offset,y,(float)rect.fX+offset+width,y,metrics.fUnderlineThickness,color);
        }
    }
    /* Setting or clearing the scissor already flushes queued text. */
    if(clipped){if(had_clip)xgeClipSet(saved);else xgeClipClear();}
    else if(pending)*pending=true;
    else xgeFlush();
    if(native!=small)xrtFree(native);
    __xuiXgeDrawMarkDirty(draw);return XUI_OK;
}
int xuiInternalXgeDrawTextShapeRangeSpans(xui_draw_context draw,
    const xui_text_shape_t* shape,int start,int end,xui_rect_t rect,
    uint32_t color,uint32_t flags,float offset,const xui_text_paint_span_t* spans,int count)
{
    return xuiInternalXgeDrawTextShapePart(draw,shape,start,end,rect,color,flags,offset,spans,count,rect,NULL);
}
int xuiInternalXgeDrawTextShapeRange(xui_draw_context draw,
    const xui_text_shape_t* shape,int start,int end,xui_rect_t rect,uint32_t color,uint32_t flags)
{
    return xuiInternalXgeDrawTextShapeRangeSpans(draw,shape,start,end,rect,color,flags,0,NULL,0);
}
