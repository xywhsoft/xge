static xui_draw_text_proc input_fields_base_draw;
static xui_draw_text_spans_proc input_fields_base_spans;
static unsigned input_fields_draws;
static void input_fields_check_draw(const xui_text_item_t* item)
{
    if(item->iTextSize!=4 || memcmp(item->sText,"i\xc3\xa9i",4))return;
    CHECK(!!item->sContext==!!XGE_ENABLE_HARFBUZZ);
    CHECK(!!item->iScript==!!XGE_ENABLE_HARFBUZZ);
    if(item->sContext)CHECK(item->iContextSize==4 && !item->iContextOffset && !memcmp(item->sContext,item->sText,4));
    if(item->iScript)CHECK(item->iScript==UINT32_C(0x4c61746e));
    CHECK(!item->sLanguage && !(item->iFlags & XUI_TEXT_SHAPE_RTL));input_fields_draws++;
}
static int input_fields_draw(xui_test_hooks proxy,xui_draw_context draw,const xui_text_item_t* item,
    xui_rect_t rect,uint32_t color,uint32_t flags)
{input_fields_check_draw(item);return input_fields_base_draw(proxy,draw,item,rect,color,flags);}
static int input_fields_spans(xui_test_hooks proxy,xui_draw_context draw,const xui_text_item_t* item,
    xui_rect_t rect,uint32_t color,uint32_t flags,const xui_text_paint_span_t* spans,int count)
{input_fields_check_draw(item);return input_fields_base_spans(proxy,draw,item,rect,color,flags,spans,count);}
static void document_input_cases(xui_test_recorder_t* proxy)
{
    input_fields_base_draw=proxy->hooks.drawText;
    input_fields_base_spans=proxy->hooks.drawTextSpans;
    proxy->hooks.drawText=input_fields_draw;
    {
        xui_context context;xui_font font;xui_surface surface;xui_document document;
        xui_document_transaction transaction;xui_document_snapshot snapshot;xui_document_renderer renderer;
        xui_doc_desc_t profile={0};xui_doc_node_desc_t node={0};uint64_t paragraph,leaf;
        xui_doc_renderer_desc_t desc={0};xui_draw_context draw;xui_doc_position_t position={0};xui_doc_rect_t caret;
        proxy->hooks.drawTextSpans=input_fields_spans;
        CHECK(xuiTestCreate(&proxy->hooks, NULL, &context)==XUI_OK &&
            proxy->hooks.fontLoadFile(&proxy->hooks,&font,"input.ttf",20,0)==XUI_OK &&
            xuiSetDefaultFont(context,font)==XUI_OK && xuiTestSurfaceCreate(proxy,&surface,320,120,XUI_SURFACE_USAGE_TARGET)==XUI_OK);
        profile.iSize=sizeof(profile);profile.iProfile=XUI_DOCUMENT_RICH;
        CHECK(xuiDocumentCreate(&profile,&document)==XUI_OK && xuiDocumentBeginTransaction(document,NULL,&transaction)==XUI_OK);
        node.iSize=sizeof(node);node.iKind=XUI_DOC_PARAGRAPH;
        CHECK(xuiDocumentTxnInsertNode(transaction,1,XUI_DOCUMENT_APPEND,&node,&paragraph)==XUI_OK);
        node.iKind=XUI_DOC_TEXT;node.sText="i\xc3\xa9i";node.iTextBytes=4;
        CHECK(xuiDocumentTxnInsertNode(transaction,paragraph,0,&node,&leaf)==XUI_OK && xuiDocumentTxnCommit(transaction,NULL)==XUI_OK);
        xuiDocumentTxnRelease(transaction);
        desc.iSize=sizeof(desc);desc.tFonts=(xui_doc_font_set_t){font,font,font,font,font};
        CHECK(xuiDocumentAcquireSnapshot(document,&snapshot)==XUI_OK && xuiDocumentRendererCreate(context,&desc,&renderer)==XUI_OK &&
            xuiDocumentRendererSetSnapshot(renderer,snapshot,NULL)==XUI_OK);xuiDocumentSnapshotRelease(snapshot);
        CHECK(xuiDocumentRendererLayout(renderer,320,0,120)==XUI_OK);
        position.iSize=sizeof(position);position.iDocumentId=xuiDocumentGetIdentity(document);
        position.iRevision=xuiDocumentGetRevision(document);position.iNodeId=leaf;position.iKind=XUI_DOC_POSITION_TEXT;position.iOffset=4;
        CHECK(xuiDocumentRendererGetCaretRect(renderer,&position,&caret)==XUI_OK && caret.x>0);
        input_fields_draws=0;CHECK(proxy->hooks.drawBegin(&proxy->hooks,&draw,surface)==XUI_OK &&
            xuiDocumentRendererDraw(renderer,draw,0,0,(xui_rect_t){0,0,320,120},NULL,0)==XUI_OK &&
            proxy->hooks.drawEnd(&proxy->hooks,draw)==XUI_OK && input_fields_draws==1);
        xuiDocumentRendererRelease(renderer);xuiDocumentRelease(document);
        proxy->hooks.surfaceDestroy(&proxy->hooks,surface);proxy->hooks.fontDestroy(&proxy->hooks,font);xuiDestroy(context);
    }
    proxy->hooks.drawText=input_fields_base_draw;proxy->hooks.drawTextSpans=input_fields_base_spans;
    puts("Document text input: context/script reach final draw; ordinary non-ASCII layout and caret passed");
}
