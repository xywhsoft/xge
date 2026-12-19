#include "xui_document_ui.h"
#include "xge.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum { W=180,H=180 };
#define CHECK(e) do{if(!(e)){fprintf(stderr,"text range %d: %s\n",__LINE__,#e);exit(1);}}while(0)
static unsigned pixels,documents;
static void equal(xui_surface* targets)
{
    unsigned char a[W*H*4],b[W*H*4];unsigned ink=0;
    CHECK(xuiSurfaceReadRGBA(targets[0],a,W*4)==XUI_OK && xuiSurfaceReadRGBA(targets[1],b,W*4)==XUI_OK);
    for(unsigned i=0;i<sizeof(a);i++){
        if(a[i]!=b[i])fprintf(stderr,"range RGBA case=%u byte=%u actual=%u expected=%u\n",pixels,i,a[i],b[i]);
        CHECK(a[i]==b[i]);if(i%4==3 && a[i])ink++;
    }
    CHECK(ink>20);pixels++;
}
static void range_cases(xui_context context,xui_font font,float size,xui_surface* targets)
{
    const char text[]="\xce\xbb-\xce\xbc \xce\xbd-\xce\xbe";
    const int starts[]={0,3,6,0},ends[]={2,5,9,11};
#ifdef TEST_NO_HB
    const unsigned directions=1;
    (void)size;
#else
    const unsigned directions=2;
#endif
    for(unsigned direction=0;direction<directions;direction++){
        xui_text_item_t full={.iSize=sizeof(full),.pFont=font,.sText=text,.iTextSize=11,
            .iFlags=XUI_TEXT_SHAPE_DEFAULT|XUI_TEXT_SHAPE_RETAIN_PAINT|(direction?XUI_TEXT_SHAPE_RTL:0)};
        xui_text_shape_t joint={0};CHECK(xuiTextShape(context,&full,&joint)==XUI_OK && joint.pPaint);
#ifndef TEST_NO_HB
        if(!direction)CHECK(fabsf(joint.pClusters[0].fAdvance-size*1.15f)<.002f);
#endif
        for(unsigned part=0;part<4;part++)for(unsigned borrowed=0;borrowed<2;borrowed++){
            xui_text_item_t item=full;item.iFlags|=XUI_TEXT_SHAPE_RANGE;
            item.iRangeStart=starts[part];item.iRangeEnd=ends[part];item.pShape=borrowed?&joint:NULL;
            item.fDrawOffsetX=borrowed?-.375f:.375f;
            xui_text_shape_t selected={0};xui_vec2_t measured,exact;
            CHECK(xuiTextShape(context,&item,&selected)==XUI_OK && selected.iTextSize==ends[part]-starts[part]);
            CHECK(xuiTextShapeRangeMeasure(&joint,starts[part],ends[part],&exact)==XUI_OK);
            CHECK(fabsf(selected.fWidth-exact.fX)<.002f && xuiTextMeasure(&item,&measured)==XUI_OK && measured.fX==ceilf(exact.fX));
            int n=0;for(int i=0;i<joint.iClusterCount;i++)if(joint.pClusters[i].iTextStart>=starts[part] && joint.pClusters[i].iTextEnd<=ends[part]){
                CHECK(n<selected.iClusterCount && selected.pClusters[n].iTextStart==joint.pClusters[i].iTextStart-starts[part] &&
                    selected.pClusters[n].iTextEnd==joint.pClusters[i].iTextEnd-starts[part] &&
                    selected.pClusters[n].fAdvance==joint.pClusters[i].fAdvance);n++;
            }CHECK(n==selected.iClusterCount && !selected.pPaint);xuiTextShapeFree(&selected);
            for(unsigned method=0;method<5;method++){
                xui_rect_t rect={11.25f,7.5f,140,64};xui_draw_context draw;
                uint32_t color=XUI_COLOR_RGBA(40,100,220,255),flags=XUI_TEXT_CLIP|XUI_TEXT_UNDERLINE|
                    (method==2 || method==4?XUI_TEXT_ALIGN_RIGHT|XUI_TEXT_ALIGN_BOTTOM:0);
                xui_text_paint_span_t local={sizeof(local),0,ends[part]-starts[part],XUI_COLOR_RGBA(220,40,80,255)};
                item.pPaintSpans=method>=3?&local:NULL;item.iPaintSpanCount=method>=3?1:0;
                CHECK(xuiSurfaceClear(targets[0],0)==XUI_OK && xuiSurfaceClear(targets[1],0)==XUI_OK);
                if(method==2 || method==4)CHECK(xuiSurfaceDrawText(targets[0],&item,rect,color,flags)==XUI_OK);
                else{CHECK(xuiDrawBegin(targets[0],&draw)==XUI_OK);
                    if(method==1)CHECK(xuiDrawTextSpans(draw,&item,rect,color,flags,&local,1)==XUI_OK);
                    else CHECK(xuiDrawText(draw,&item,rect,color,flags)==XUI_OK);
                    CHECK(xuiDrawReleaseChecked(draw)==XUI_OK);}
                CHECK(xuiDrawBegin(targets[1],&draw)==XUI_OK);
                xui_rect_t placed=rect;if(method==2 || method==4){placed.fX+=rect.fW-exact.fX;placed.fY+=rect.fH-exact.fY;}
                /* Reference uses a separately retained full result, exact
                 * global colour offsets and the original caller clip. */
                CHECK(xuiDrawClipSet(draw,rect)==XUI_OK);
                xui_text_paint_span_t global=local;global.iStart+=starts[part];global.iEnd+=starts[part];
                CHECK(xuiDrawTextShapeRangeSpans(draw,&joint,starts[part],ends[part],placed,color,
                    XUI_TEXT_UNDERLINE|(direction?XUI_TEXT_RTL:0),item.fDrawOffsetX,method==1 || method>=3?&global:NULL,method==1 || method>=3?1:0)==XUI_OK);
                CHECK(xuiDrawClipClear(draw)==XUI_OK && xuiDrawReleaseChecked(draw)==XUI_OK);equal(targets);
            }
        }
        xui_text_item_t empty=full;empty.iFlags|=XUI_TEXT_SHAPE_RANGE;empty.iRangeStart=empty.iRangeEnd=5;
        xui_text_shape_t zero={0};CHECK(xuiTextShape(context,&empty,&zero)==XUI_OK && !zero.iClusterCount && !zero.fWidth);xuiTextShapeFree(&zero);
        xui_text_item_t bad=empty;bad.iRangeStart=1;bad.iRangeEnd=2;
        xui_vec2_t measured;xui_draw_context draw;
        CHECK(xuiTextShape(context,&bad,&zero)==XUI_ERROR_INVALID_ARGUMENT && xuiTextMeasure(&bad,&measured)==XUI_ERROR_INVALID_ARGUMENT);
        CHECK(xuiDrawBegin(targets[0],&draw)==XUI_OK);
        CHECK(xuiDrawText(draw,&bad,(xui_rect_t){0,0,W,H},~0u,0)==XUI_ERROR_INVALID_ARGUMENT &&
            xuiDrawTextSpans(draw,&bad,(xui_rect_t){0,0,W,H},~0u,0,NULL,0)==XUI_ERROR_INVALID_ARGUMENT &&
            xuiSurfaceDrawText(targets[1],&bad,(xui_rect_t){0,0,W,H},~0u,0)==XUI_ERROR_INVALID_ARGUMENT);
        CHECK(xuiDrawReleaseChecked(draw)==XUI_OK);
        xui_context other;
        CHECK(xuiCreateXge(&other)==XUI_OK);
        CHECK(xuiTextShape(other,&empty,&zero)==XUI_ERROR_INVALID_ARGUMENT);
        CHECK(xuiDestroyChecked(other)==XUI_OK);
        CHECK(xuiTextShapeFreeChecked(&joint)==XUI_OK);
    }
}
#ifndef TEST_NO_HB
static void ligature_cases(xui_context context,float size,xui_surface target)
{
    xui_font font;xui_text_shape_t joint={0},selected={0};xui_text_item_t full={.iSize=sizeof(full),
        .sText="xffiy",.iTextSize=5,.iFlags=XUI_TEXT_SHAPE_DEFAULT|XUI_TEXT_SHAPE_RETAIN_PAINT};
    CHECK(xuiContextXgeLoadFont(context,&font,"tests/xge/data/xge_opentype_fixture.ttf",size,0)==XUI_OK);full.pFont=font;
    CHECK(xuiTextShape(context,&full,&joint)==XUI_OK && joint.pPaint);
    for(unsigned borrowed=0;borrowed<2;borrowed++){
        xui_text_item_t item=full;item.iFlags|=XUI_TEXT_SHAPE_RANGE;item.iRangeStart=1;item.iRangeEnd=4;item.pShape=borrowed?&joint:NULL;
        CHECK(xuiTextShape(context,&item,&selected)==XUI_OK && selected.iClusterCount==1 && selected.iTextSize==3 && selected.iCaretCount==2);
        CHECK(selected.pCarets[0].iTextOffset==1 && selected.pCarets[1].iTextOffset==2 &&
            fabsf(selected.pCarets[0].fAdvance-size*.25f)<.002f && fabsf(selected.pCarets[1].fAdvance-size*.8f)<.002f);
        xuiTextShapeFree(&selected);item.iRangeEnd=2;xui_vec2_t measured;xui_draw_context draw;
        CHECK(xuiTextShape(context,&item,&selected)==XUI_ERROR_UNSUPPORTED &&
            xuiTextMeasure(&item,&measured)==XUI_ERROR_UNSUPPORTED);
        CHECK(xuiDrawBegin(target,&draw)==XUI_OK &&
            xuiDrawText(draw,&item,(xui_rect_t){0,0,W,H},~0u,0)==XUI_ERROR_UNSUPPORTED &&
            xuiDrawTextSpans(draw,&item,(xui_rect_t){0,0,W,H},~0u,0,NULL,0)==XUI_ERROR_UNSUPPORTED &&
            xuiSurfaceDrawText(target,&item,(xui_rect_t){0,0,W,H},~0u,0)==XUI_ERROR_UNSUPPORTED && xuiDrawReleaseChecked(draw)==XUI_OK);
        item.iRangeStart=item.iRangeEnd=2;
        CHECK(xuiTextShape(context,&item,&selected)==XUI_OK && !selected.iClusterCount && !selected.iCaretCount && !selected.fWidth);
        xuiTextShapeFree(&selected);
    }
    xuiTextShapeFree(&joint);CHECK(xuiFontReleaseChecked(font)==XUI_OK);
    puts("Native whole-item RANGE: rebased GDEF ligature carets, fresh/borrowed interior rejection through all five callbacks and empty interior passed");
}
static void document_cases(xui_context context,xui_font font,float size,xui_surface* targets)
{
    const char text[]="\xce\xbb\xc2\xad\xce\xbc \xce\xbd\xc2\xad\xce\xbe";
    const unsigned starts[]={0,2,4,7,9,11},ends[]={2,4,6,9,11,13};
    const double ems[]={.4,0,.3,.5,.15,.3},rows[]={0,0,0,1,1,2};
    for(unsigned form=0;form<2;form++){
        xui_document d;xui_document_snapshot snapshot;xui_document_renderer r;uint64_t leaf=0;
        xui_doc_desc_t profile={.iSize=sizeof(profile),.iProfile=form?XUI_DOCUMENT_MARKDOWN:XUI_DOCUMENT_RICH};
        CHECK(xuiDocumentCreate(&profile,&d)==XUI_OK);
        if(form)CHECK(xuiDocumentLoadMarkdown(d,text,13)==XUI_OK);
        else{
            xui_document_transaction txn;uint64_t paragraph;
            xui_doc_node_desc_t node={.iSize=sizeof(node),.iKind=XUI_DOC_PARAGRAPH};
            CHECK(xuiDocumentBeginTransaction(d,NULL,&txn)==XUI_OK &&
                xuiDocumentTxnInsertNode(txn,1,XUI_DOCUMENT_APPEND,&node,&paragraph)==XUI_OK);
            node.iKind=XUI_DOC_TEXT;node.sText=text;node.iTextBytes=13;
            CHECK(xuiDocumentTxnInsertNode(txn,paragraph,XUI_DOCUMENT_APPEND,&node,&leaf)==XUI_OK && xuiDocumentTxnCommit(txn,NULL)==XUI_OK);
            xuiDocumentTxnRelease(txn);
        }
        CHECK(xuiDocumentAcquireSnapshot(d,&snapshot)==XUI_OK && xuiDocumentRendererCreate(context,NULL,&r)==XUI_OK &&
            xuiDocumentRendererSetSnapshot(r,snapshot,NULL)==XUI_OK && xuiDocumentRendererLayout(r,size*.7f,0,H)==XUI_OK);
        for(unsigned i=0;i<6;i++){
            xui_doc_position_t at={.iSize=sizeof(at),.iKind=XUI_DOC_POSITION_TEXT,
                .iDocumentId=xuiDocumentSnapshotGetIdentity(snapshot),.iRevision=xuiDocumentSnapshotGetRevision(snapshot),.iNodeId=leaf};
            xui_doc_rect_t a,z;
            if(form){int mapping;CHECK(xuiDocumentSourceToPositionEx(snapshot,starts[i],XUI_DOC_AFTER,&at,&mapping)==XUI_OK);}
            else{at.iOffset=starts[i];at.iAffinity=XUI_DOC_AFTER;}
            CHECK(xuiDocumentRendererGetCaretRect(r,&at,&a)==XUI_OK);
            if(form){int mapping;CHECK(xuiDocumentSourceToPositionEx(snapshot,ends[i],XUI_DOC_BEFORE,&at,&mapping)==XUI_OK);}
            else{at.iOffset=ends[i];at.iAffinity=XUI_DOC_BEFORE;}
            CHECK(xuiDocumentRendererGetCaretRect(r,&at,&z)==XUI_OK);
            CHECK(fabs(fabs(z.x-a.x)-size*ems[i])<.002 && fabs(a.y-size*rows[i])<.002);
        }
        CHECK(xuiSurfaceClear(targets[0],0)==XUI_OK && xuiSurfaceClear(targets[1],0)==XUI_OK);
        xui_draw_context draw;CHECK(xuiDrawBegin(targets[0],&draw)==XUI_OK &&
            xuiDocumentRendererDraw(r,draw,0,0,(xui_rect_t){0,0,W,H},NULL,0)==XUI_OK && xuiDrawReleaseChecked(draw)==XUI_OK);
        CHECK(xuiDrawBegin(targets[1],&draw)==XUI_OK);
        const char* expected[]={"\xce\xbb\xce\xbc","\xce\xbd-","\xce\xbe"};
        for(unsigned row=0;row<3;row++)CHECK(xuiDrawText(draw,&(xui_text_item_t){.iSize=sizeof(xui_text_item_t),.pFont=font,
            .sText=expected[row],.iTextSize=-1,.iFlags=XUI_TEXT_SHAPE_DEFAULT},(xui_rect_t){0,(int)floor(row*size+.5),W,H},XUI_COLOR_RGBA(32,36,44,255),0)==XUI_OK);
        CHECK(xuiDrawReleaseChecked(draw)==XUI_OK);equal(targets);documents++;
        xuiDocumentRendererRelease(r);xuiDocumentSnapshotRelease(snapshot);xuiDocumentRelease(d);
    }
}
#endif
static void text_input_cases(xui_context context, xui_font font)
{
    for(unsigned field=0;field<5;field++){
        xui_text_item_t item={0},before;xui_text_shape_t shape={0};
        item.iSize=sizeof(item);item.pFont=font;item.sText="i";item.iTextSize=1;item.iFlags=XUI_TEXT_SHAPE_DEFAULT;
        if(field==1){item.sContext="ii";item.iContextSize=2;item.iContextOffset=1;}
        if(field==2)item.iScript=UINT32_C(0x4c61746e);
        if(field==3)item.sLanguage="en";
        if(field==4)item.iFlags|=XUI_TEXT_SHAPE_RTL;
        before=item;
        int supported=!field || XGE_ENABLE_HARFBUZZ;
        CHECK(xuiTextShape(context,&item,&shape)==(supported?XUI_OK:XUI_ERROR_UNSUPPORTED));
        CHECK(!memcmp(&item,&before,sizeof(item)));
        if(!supported)CHECK(!shape.pClusters && !shape.pCarets && !shape.iClusterCount);
        xuiTextShapeFree(&shape);
        item.sLanguage="en--US";
        CHECK(xuiTextShape(context,&item,&shape)==XUI_ERROR_INVALID_ARGUMENT && !shape.pClusters);
    }
}
static int frame(void* user)
{
    float size=*(float*)user;xui_context context;xui_font font;
    xui_surface targets[2];xui_surface_desc_t desc={.iWidth=W,.iHeight=H,.iFlags=XUI_SURFACE_USAGE_TARGET|XUI_SURFACE_ALPHA_PREMULTIPLIED};
    CHECK(xuiCreateXge(&context)==XUI_OK &&
        xuiContextXgeLoadFont(context,&font,"tests/xge/data/xge_shy_future_fixture.ttf",size,0)==XUI_OK && xuiSetDefaultFont(context,font)==XUI_OK);
    CHECK(xuiSurfaceCreate(context,&targets[0],&desc)==XUI_OK && xuiSurfaceCreate(context,&targets[1],&desc)==XUI_OK);
    text_input_cases(context,font);
    range_cases(context,font,size,targets);
#ifndef TEST_NO_HB
    ligature_cases(context,size,targets[0]);
    xui_context shared;
    CHECK(xuiCreateShared(context,NULL,&shared)==XUI_OK && xuiSetDefaultFont(shared,font)==XUI_OK);
    document_cases(context,font,size,targets);
    CHECK(xuiDestroyChecked(context)==XUI_OK);
    context=shared;
    document_cases(context,font,size,targets);
#endif
    CHECK(xuiSurfaceReleaseChecked(targets[0])==XUI_OK && xuiSurfaceReleaseChecked(targets[1])==XUI_OK);
    CHECK(xuiDestroyChecked(context)==XUI_OK && xuiFontReleaseChecked(font)==XUI_OK);
    printf("XUI whole-item range: %u exact RGBA cases, %u complete-pattern Document cases at %g passed\n",pixels,documents,(double)size);
    xgeQuit();return XGE_OK;
}
int main(void)
{
    xge_desc_t desc={.iWidth=W,.iHeight=H,.iFlags=XGE_INIT_OFFSCREEN,.iRunMode=XGE_RUN_GAME_LOOP};float sizes[]={40,37};
    for(unsigned i=0;i<2;i++){CHECK(xgeInit(&desc)==XGE_OK && xgeRun(frame,&sizes[i])==XGE_OK);CHECK(xgeUnitChecked()==XGE_OK);}return 0;
}
