#include "xui_native_draw.h"
extern __typeof__(xuiInternalDrawText) __real_xuiInternalDrawText;
extern __typeof__(xuiInternalXgeDrawTextShapeRange) __real_xuiInternalXgeDrawTextShapeRange;
extern __typeof__(xuiInternalXgeDrawTextShapeRangeSpans) __real_xuiInternalXgeDrawTextShapeRangeSpans;
extern __typeof__(xuiInternalXgeTextShape) __real_xuiInternalXgeTextShape;
/* Actual GPU output is compared to literal PUA glyph aliases in a project-owned
 * font. The oracle never shapes a clipped substring of the contextual text. */
#include "../src/xui/document/xui_document_layout_internal.h"
#include "xge.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum { W=160,H=160 };
#define CHECK(e) do{if(!(e)){fprintf(stderr,"ASCII retained paint line %d: %s\n",__LINE__,#e);exit(1);}}while(0)
static unsigned retained_draws,raw_draws,shapes;
static xui_rect_t rows[2];
int __wrap_xuiInternalXgeTextShape(const xui_text_item_t* item, xui_text_shape_t* shape)
{shapes++;return __real_xuiInternalXgeTextShape(item, shape);}
int __wrap_xuiInternalDrawText(xui_draw_context draw, const xui_text_item_t* item, xui_rect_t rect, uint32_t color, uint32_t flags)
{raw_draws++;return __real_xuiInternalDrawText(draw, item, rect, color, flags);}
int __wrap_xuiInternalXgeDrawTextShapeRange(xui_draw_context draw, const xui_text_shape_t* shape, int start, int end, xui_rect_t rect, uint32_t color, uint32_t flags)
{
    CHECK(retained_draws<2 && start==(retained_draws?2:0) && end==(retained_draws?3:2));
    rows[retained_draws++]=rect;
    return __real_xuiInternalXgeDrawTextShapeRange(draw, shape, start, end, rect, color, flags);
}
int __wrap_xuiInternalXgeDrawTextShapeRangeSpans(xui_draw_context draw, const xui_text_shape_t* shape, int start, int end, xui_rect_t rect, uint32_t color, uint32_t flags, float offset, const xui_text_paint_span_t* spans, int count)
{
    CHECK(retained_draws<2 && start==(retained_draws?2:0) && end==(retained_draws?3:2));
    rows[retained_draws++]=rect;
    CHECK(offset==0);
    return __real_xuiInternalXgeDrawTextShapeRangeSpans(draw, shape, start, end, rect, color, flags, offset, spans, count);
}
static void pixels_equal(xui_surface actual, xui_surface expected)
{
    unsigned char a[W*H*4],b[W*H*4];unsigned i,ink=0;
    CHECK(xuiSurfaceReadRGBA(actual, a, W*4)==XUI_OK && xuiSurfaceReadRGBA(expected, b, W*4)==XUI_OK);
    for(i=0;i<sizeof(a);i++){
        if(a[i]!=b[i])fprintf(stderr,"pixel byte %u: %u != %u\n",i,a[i],b[i]);
        CHECK(a[i]==b[i]);if(i%4==3 && a[i])ink++;
    }
    CHECK(ink>20);
}
static void literal(xui_draw_context draw, xui_font font, const char* text, xui_rect_t rect)
{
    CHECK(__real_xuiInternalDrawText(draw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t),.pFont=font,
        .sText=text,.iTextSize=-1,.iFlags=XUI_TEXT_SHAPE_DEFAULT}, rect, UINT32_C(0xff314159), XUI_TEXT_CLIP)==XUI_OK);
}
static void document_cases(xui_context context, xui_font font, xui_surface* targets)
{
    unsigned profile,pass;
    for(profile=0;profile<2;profile++){
        xui_document document;xui_document_transaction transaction;xui_document_snapshot snapshot;
        xui_document_renderer renderer;xui_doc_desc_t desc={0};xui_doc_node_desc_t child={0};
        xui_doc_renderer_desc_t layout={0};xui_doc_position_t before={0},after;
        xui_doc_rect_t caret_before,caret_after;uint64_t paragraph,leaf;
        desc.iSize=sizeof(desc);desc.iProfile=profile?XUI_DOCUMENT_MARKDOWN:XUI_DOCUMENT_RICH;
        CHECK(xuiDocumentCreate(&desc,&document)==XUI_OK);
        if(profile){
            CHECK(xuiDocumentLoadMarkdown(document,"a b",3)==XUI_OK &&
                xuiDocumentAcquireSnapshot(document,&snapshot)==XUI_OK &&
                xuiDocumentSnapshotGetChild(snapshot,1,0,&paragraph)==XUI_OK &&
                xuiDocumentSnapshotGetChild(snapshot,paragraph,0,&leaf)==XUI_OK);
            xuiDocumentSnapshotRelease(snapshot);
        }else{
            CHECK(xuiDocumentBeginTransaction(document,NULL,&transaction)==XUI_OK);
            child.iSize=sizeof(child);child.iKind=XUI_DOC_PARAGRAPH;
            CHECK(xuiDocumentTxnInsertNode(transaction,1,XUI_DOCUMENT_APPEND,&child,&paragraph)==XUI_OK);
            child.iKind=XUI_DOC_TEXT;child.sText="a b";child.iTextBytes=3;
            CHECK(xuiDocumentTxnInsertNode(transaction,paragraph,XUI_DOCUMENT_APPEND,&child,&leaf)==XUI_OK &&
                xuiDocumentTxnCommit(transaction,NULL)==XUI_OK);xuiDocumentTxnRelease(transaction);
        }
        layout.iSize=sizeof(layout);layout.tFonts=(xui_doc_font_set_t){font,font,font,font,font};
        layout.iTextColor=UINT32_C(0xff314159);
        CHECK(xuiDocumentAcquireSnapshot(document,&snapshot)==XUI_OK &&
            xuiDocumentRendererCreate(context,&layout,&renderer)==XUI_OK &&
            xuiDocumentRendererSetSnapshot(renderer,snapshot,NULL)==XUI_OK);
        xuiDocumentSnapshotRelease(snapshot);
        before.iSize=sizeof(before);before.iDocumentId=xuiDocumentGetIdentity(document);
        before.iRevision=xuiDocumentGetRevision(document);before.iKind=XUI_DOC_POSITION_TEXT;
        before.iNodeId=leaf;before.iOffset=2;before.iAffinity=XUI_DOC_BEFORE;
        after=before;after.iAffinity=XUI_DOC_AFTER;
        for(pass=0;pass<3;pass++){
            xui_draw_context draw;unsigned measured;
            CHECK(xuiDocumentRendererLayout(renderer,pass==1?100:45,0,H)==XUI_OK);
            if(pass==1)continue;
            CHECK(xuiDocumentRendererGetCaretRect(renderer,&before,&caret_before)==XUI_OK &&
                xuiDocumentRendererGetCaretRect(renderer,&after,&caret_after)==XUI_OK &&
                fabs(caret_before.x-42)<.001 && caret_before.y==0 &&
                caret_after.x==0 && caret_after.y>0);
            CHECK(renderer->blocks[0].runs[0].shape.pPaint &&
                renderer->blocks[0].runs[0].shape.iPaintBytes>3*sizeof(xge_glyph_position_t) &&
                renderer->blocks[0].cache_bytes>=renderer->blocks[0].runs[0].shape.iPaintBytes+
                    renderer->blocks[0].fragment_capacity*sizeof(doc_fragment));
            retained_draws=raw_draws=0;measured=shapes;
            CHECK(xuiSurfaceClear(targets[0], 0)==XUI_OK && xuiDrawBegin(targets[0], &draw)==XUI_OK &&
                xuiDocumentRendererDraw(renderer,draw,0,0,(xui_rect_t){0,0,W,H},NULL,0)==XUI_OK &&
                xuiDrawReleaseChecked(draw)==XUI_OK && retained_draws==2 && raw_draws==0 && shapes==measured);
            CHECK(xuiSurfaceClear(targets[1], 0)==XUI_OK && xuiDrawBegin(targets[1], &draw)==XUI_OK);
            literal(draw, font, "\xee\x90\x84 ", rows[0]);literal(draw, font, "\xee\x90\x85", rows[1]);
            CHECK(xuiDrawReleaseChecked(draw)==XUI_OK);pixels_equal(targets[0], targets[1]);
        }
        xuiDocumentRelease(document); /* Renderer owns the immutable snapshot. */
        CHECK(xuiDocumentRendererLayout(renderer,45,0,H)==XUI_OK);
        retained_draws=raw_draws=0;
        {xui_draw_context draw;CHECK(xuiSurfaceClear(targets[0], 0)==XUI_OK && xuiDrawBegin(targets[0], &draw)==XUI_OK &&
            xuiDocumentRendererDraw(renderer,draw,0,0,(xui_rect_t){0,0,W,H},NULL,0)==XUI_OK && xuiDrawReleaseChecked(draw)==XUI_OK);}
        CHECK(retained_draws==2);pixels_equal(targets[0], targets[1]);xuiDocumentRendererRelease(renderer);
    }
}
static void lifetime_and_cuts(xui_context context, xui_surface* targets, xui_font reference)
{
    xui_font font;xui_text_shape_t a={0},b={0},ligature={0},empty={0};xui_draw_context draw;
    char source[]="a b";xui_text_item_t item={0};xui_rect_t rect={0,0,42,50};
    CHECK(xuiContextXgeLoadFont(context, &font, "tests/xge/data/xge_ascii_context_fixture.ttf", 40, 0)==XUI_OK);
    item.iSize=sizeof(item);item.pFont=font;item.sText=source;item.iTextSize=3;
    item.iFlags=XUI_TEXT_SHAPE_DEFAULT|XUI_TEXT_SHAPE_RETAIN_PAINT;
    CHECK(__real_xuiInternalXgeTextShape(&item, &a)==XUI_OK && __real_xuiInternalXgeTextShape(&item, &b)==XUI_OK);
    item.sText="fi";item.iTextSize=2;
    CHECK(__real_xuiInternalXgeTextShape(&item, &ligature)==XUI_OK && ligature.iClusterCount==1);
    CHECK(__real_xuiInternalXgeDrawTextShapeRange(NULL, &ligature, 0, 1, rect, ~0u, 0)==XUI_ERROR_UNSUPPORTED &&
        __real_xuiInternalXgeDrawTextShapeRange(NULL, &ligature, 1, 2, rect, ~0u, 0)==XUI_ERROR_UNSUPPORTED &&
        __real_xuiInternalXgeDrawTextShapeRange(NULL, &ligature, -1, 2, rect, ~0u, 0)==XUI_ERROR_INVALID_ARGUMENT);
    item.sText="";item.iTextSize=0;CHECK(__real_xuiInternalXgeTextShape(&item, &empty)==XUI_OK && !empty.pPaint);
    memset(source,'x',3);xuiFontReleaseChecked(font); /* Neither source bytes nor the caller's font lifetime are borrowed. */
    xuiTextShapeFree(&b);
    CHECK(xuiSurfaceClear(targets[0], 0)==XUI_OK && xuiDrawBegin(targets[0], &draw)==XUI_OK &&
        __real_xuiInternalXgeDrawTextShapeRange(draw, &a, 0, 2, rect, UINT32_C(0xff314159), XUI_TEXT_CLIP)==XUI_OK &&
        xuiDrawReleaseChecked(draw)==XUI_OK && xuiSurfaceClear(targets[1], 0)==XUI_OK &&
        xuiDrawBegin(targets[1], &draw)==XUI_OK);
    literal(draw, reference, "\xee\x90\x84 ", rect);CHECK(xuiDrawReleaseChecked(draw)==XUI_OK);
    pixels_equal(targets[0], targets[1]);xuiTextShapeFree(&a);
    /* The last outstanding shape still keeps the primary/fallback carriers alive. */
    CHECK(xuiSurfaceClear(targets[0], 0)==XUI_OK && xuiDrawBegin(targets[0], &draw)==XUI_OK &&
        __real_xuiInternalXgeDrawTextShapeRange(draw, &ligature, 0, 2, rect, UINT32_C(0xff314159), XUI_TEXT_CLIP)==XUI_OK &&
        xuiDrawReleaseChecked(draw)==XUI_OK && xuiSurfaceClear(targets[1], 0)==XUI_OK && xuiDrawBegin(targets[1], &draw)==XUI_OK);
    literal(draw, reference, "\xee\x90\x88", rect);CHECK(xuiDrawReleaseChecked(draw)==XUI_OK);
    pixels_equal(targets[0], targets[1]);xuiTextShapeFree(&ligature);xuiTextShapeFree(&ligature);xuiTextShapeFree(&empty);
}
static int frame(void* ignored)
{
    xui_context context;xui_font font;
    xui_surface targets[2];xui_surface_desc_t desc={0};(void)ignored;

    CHECK(xuiCreate(&context)==XUI_OK && xuiContextXgeLoadFont(context, &font, "tests/xge/data/xge_ascii_context_fixture.ttf", 40, 0)==XUI_OK &&
        xuiSetDefaultFont(context,font)==XUI_OK);
    desc.iWidth=W;desc.iHeight=H;desc.iFlags=XUI_SURFACE_USAGE_TARGET|XUI_SURFACE_ALPHA_PREMULTIPLIED;
    CHECK(xuiSurfaceCreate(context, &targets[0], &desc)==XUI_OK && xuiSurfaceCreate(context, &targets[1], &desc)==XUI_OK);
    document_cases(context, font, targets);
    xui_context resources=NULL;CHECK(xuiCreateShared(context,NULL,&resources)==XUI_OK);
    xuiDestroy(context);
    lifetime_and_cuts(resources, targets, font);xuiDestroy(resources);
    xuiSurfaceReleaseChecked(targets[0]);xuiSurfaceReleaseChecked(targets[1]);xuiFontReleaseChecked(font);
    puts("Native retained ASCII paint: Rich/Markdown wrapping, affinity, width-only reflow, cache accounting, no draw reshaping, released Document/context/font/source, multiple owners and ligature-cut rejection; exact full RGBA oracle passed");
    xgeQuit();return XGE_OK;
}
int main(void)
{
    xge_desc_t desc={0};desc.iWidth=W;desc.iHeight=H;desc.sTitle="Document ASCII contextual glyphs";
    desc.iFlags=XGE_INIT_OFFSCREEN;desc.iRunMode=XGE_RUN_GAME_LOOP;
    CHECK(xgeInit(&desc)==XGE_OK && xgeRun(frame,NULL)==XGE_OK);xgeUnit();return 0;
}
