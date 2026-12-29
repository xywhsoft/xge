#include "../src/xui/controls/xui_list_view.c"
#include "xui_style_collections_test.h"
#define K(key, field) {"listview." key, offsetof(xui_list_view_data_t, field)}
static const collection_key_t keys[]={
    K("background.color",colors.background), K("border.color",colors.border), K("focus.color",colors.focus),
    K("row.color",colors.row), K("row.hover_color",colors.hover), K("row.selected_color",colors.selected),
    K("text.color",colors.text), K("text.disabled_color",colors.disabledText), K("text.selected_color",colors.selectedText),
    K("scrollbar.track_color",scrollbar.track), K("scrollbar.thumb_color",scrollbar.thumb),
    K("scrollbar.hover_color",scrollbar.hover), K("scrollbar.active_color",scrollbar.active),
    K("scrollbar.focus_color",scrollbar.focus), K("scrollbar.disabled_color",scrollbar.disabled)
};
static void resolve(xui_widget w,void* b,void* e)
{
    const xui_list_view_data_t* base=b;
    xui_list_view_data_t* effective=e;
    effective->colors=__xuiListViewColors(w,base->colors,true);
    effective->colors.border=__xuiListViewColors(w,base->colors,false).border;
    effective->scrollbar=__xuiListViewScrollColors(w,base->scrollbar);
}
int main(void)
{
    xui_widget w; xui_list_view_data_t* d; xui_list_view_desc_t desc={0};
    xui_style_property_t metric={0}; const char* items[50]; float baseHeight; int i;
    for(i=0;i<COUNT(items);i++) items[i]="list row";
    collectionInit(); desc.iSize=sizeof(desc); desc.arrItems=items; desc.iItemCount=COUNT(items); desc.iSelected=0;
    CHECK(xuiListViewCreate(gContext,&w,&desc)==XUI_OK); d=__xuiListViewGetData(w);
    collectionAttach(w);
    collectionVerifyKeys(w,d,sizeof(*d),resolve,keys,COUNT(keys));
    collectionVerifyRenderedCascade(w,"listview.text.selected_color",d->colors.selectedText);
    collectionInline(w,"listview.text.selected_color",COLOR_A); collectionRender(); CHECK(collectionSeen(COLOR_A));
    collectionInline(w,"listview.text.selected_color",COLOR_B); collectionRender(); CHECK(collectionSeen(COLOR_B)); CHECK(!collectionSeen(COLOR_A));
    collectionInline(w,"listview.text.selected_color",0); collectionRender(); CHECK(!collectionSeen(COLOR_B));
    CHECK(xuiWidgetSetInlineStyle(w,NULL,0)==XUI_OK); collectionRender(); CHECK(collectionSeen(XUI_COLOR_WHITE));
    collectionInline(w,"listview.scrollbar.thumb_color",COLOR_C); collectionRender(); CHECK(collectionSeen(COLOR_C));
    CHECK(xuiListViewSetScrollbarColors(w,COLOR_A,COLOR_D,COLOR_A,COLOR_A,COLOR_A,COLOR_A)==XUI_OK);
    collectionRender(); CHECK(collectionSeen(COLOR_C)); CHECK(!collectionSeen(COLOR_D));
    CHECK(xuiWidgetSetInlineStyle(w,NULL,0)==XUI_OK); collectionRender(); CHECK(collectionSeen(COLOR_D));
    collectionInline(w,"listview.scrollbar.thumb_color",0); collectionRender(); CHECK(!collectionSeen(COLOR_D));
    baseHeight=xuiListViewGetItemHeight(w);
    metric.iSize=sizeof(metric); metric.sName="listview.item.height";
    metric.tValue.iSize=sizeof(metric.tValue); metric.tValue.iType=XUI_STYLE_VALUE_FLOAT; metric.tValue.fFloat=37.0f;
    CHECK(xuiWidgetSetInlineStyle(w,&metric,1)==XUI_OK); CHECK(xuiLayout(gContext)==XUI_OK);
    CHECK(xuiListViewGetItemHeight(w)==37.0f);
    xui_vec2_t measured;
    float height, padding, border;
    CHECK(xuiListViewSetMetrics(w,25,5,3)==XUI_OK);
    CHECK(xuiListViewSetItemHeight(w,baseHeight)==XUI_OK);
    CHECK(xuiListViewGetMetrics(w,&height,&padding,&border)==XUI_OK && height==37 && padding==5 && border==3);
    CHECK(xuiWidgetMeasureContent(w,(xui_vec2_t){640,480},&measured)==XUI_OK && measured.fY==228);
    CHECK(xuiWidgetSetInlineStyle(w,NULL,0)==XUI_OK); CHECK(xuiLayout(gContext)==XUI_OK);
    CHECK(xuiListViewGetItemHeight(w)==baseHeight);
    collectionVerifyDescendantStateIsolation(w,d->pViewport,
        xuiScrollFrameGetVScrollBarWidget(d->pFrame));
    collectionDone(); puts("style_collections list: PASS"); return 0;
}
