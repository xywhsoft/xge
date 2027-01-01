#include "xui_internal.h"
#include "xui_test_recorder.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#define CHECK(e) do{++checks;if(!(e)){fprintf(stderr,"style_registration:%d: %s\n",__LINE__,#e);failed=1;goto cleanup;}}while(0)
static const char* value(xui_widget widget,const char* key){xui_style_property_t p={0};return xuiWidgetGetResolvedStyleProperty(widget,key,&p)==XUI_OK ? p.tValue.sText:NULL;}
int main(void){int checks=0,failed=0;xui_context context=NULL;xui_widget root=NULL,child=NULL;xui_msgbox box=NULL;xui_font font=NULL;xui_test_recorder_t proxy;xuiTestRecorderInit(&proxy);
 CHECK(xuiTestCreate(&proxy.hooks, NULL, &context)==XUI_OK);
 CHECK(xuiWidgetCreate(context,&root)==XUI_OK && xuiWidgetCreate(context,&child)==XUI_OK && xuiSetRootWidget(context,root)==XUI_OK && xuiWidgetAddChild(root,child)==XUI_OK);
 {
    xui_style_property_t prop={.iSize=sizeof(prop),.sName="test.metric",
        .tValue={.iSize=sizeof(xui_style_value_t),.iType=XUI_STYLE_VALUE_FLOAT}};
    const float inputs[]={0.0f,1.0f,1.5f,XUI_LAYOUT_UNBOUNDED,XUI_LAYOUT_UNBOUNDED*2,-1.0f,NAN,INFINITY};
    for(size_t i=0;i<sizeof(inputs)/sizeof(*inputs);++i){
        prop.tValue.fFloat=inputs[i];
        CHECK(xuiWidgetSetInlineStyle(child,&prop,1)==XUI_OK);
        float bounded=7.0f;
        CHECK(xuiInternalStyleBoundedMetric(child,prop.sName,1.0f,&bounded)==(i<2));
        CHECK(bounded==(i<2?inputs[i]:7.0f));
        CHECK(xuiInternalStyleMetricOr(child,prop.sName,9.0f)==(i<4?inputs[i]:9.0f));
    }
    int flag=3;
    CHECK(!xuiInternalStyleInt(child,prop.sName,&flag) && flag==3);
    prop.tValue.iType=XUI_STYLE_VALUE_BOOL;prop.tValue.iInt=0;
    CHECK(xuiWidgetSetInlineStyle(child,&prop,1)==XUI_OK && xuiInternalStyleInt(child,prop.sName,&flag) && flag==0);
    CHECK(xuiInternalStyleMetricOr(child,prop.sName,9.0f)==9.0f && xuiWidgetSetInlineStyle(child,NULL,0)==XUI_OK);
 }
 /* Automatic IDs must skip reservations without changing a stored inherited color. */
 {
    uint32_t reserved=context->iNextStylePropertyId,automatic=0;
    xui_style_property_info_t a={.iSize=sizeof(a),.iPropertyId=reserved,.sName="reserved.fill",
        .iValueType=XUI_STYLE_VALUE_COLOR,.iFlags=XUI_STYLE_PROPERTY_INHERITED};
    xui_style_property_t color={.iSize=sizeof(color),.iPropertyId=reserved,
        .tValue={.iSize=sizeof(xui_style_value_t),.iType=XUI_STYLE_VALUE_COLOR,.iColor=0x123456ff}};
    CHECK(xuiStyleRegisterProperty(context,&a,NULL)==XUI_OK && xuiWidgetSetInlineStyle(root,&color,1)==XUI_OK);
    a.iPropertyId=0; a.sName="automatic.fill"; a.iFlags=0;
    CHECK(xuiStyleRegisterProperty(context,&a,&automatic)==XUI_OK);
    uint32_t fill=0;
    CHECK(xuiInternalStyleColor(child,"reserved.fill",&fill) && fill==color.tValue.iColor);
    CHECK(automatic && automatic!=reserved && !xuiInternalStyleColor(child,"automatic.fill",&fill));
    /* Rejecting a token of the wrong type must keep the previous inline value on refresh. */
    xui_style_value_t metric={.iSize=sizeof(metric),.iType=XUI_STYLE_VALUE_INT,.iInt=7};
    CHECK(xuiStyleSetToken(context,"test.metric.value",&metric)==XUI_OK);
    color.tValue.iType=XUI_STYLE_VALUE_TOKEN; color.tValue.sText="test.metric.value";
    CHECK(xuiWidgetSetInlineStyle(root,&color,1)==XUI_ERROR_INVALID_ARGUMENT && xuiStyleRefresh(context)==XUI_OK);
    CHECK(xuiWidgetGetInlineStyleProperty(root,"reserved.fill",&color)==XUI_OK &&
          color.tValue.iType==XUI_STYLE_VALUE_COLOR && color.tValue.iColor==fill);
    CHECK(xuiInternalStyleColor(child,"reserved.fill",&fill) && fill==color.tValue.iColor);
    CHECK(xuiWidgetSetInlineStyle(root,NULL,0)==XUI_OK);
 }
 /* A persisted style follows its name when a retired type's ID is reused. */
 {
    xui_widget_type type=NULL;
    xui_widget_type_desc_t desc={.iSize=sizeof(desc),.sName="style.owner",.pParent=xuiWidgetGetBaseType()};
    CHECK(xuiWidgetRegisterType(context,&type,&desc)==XUI_OK);
    xui_style_property_info_t info={.iSize=sizeof(info),.sName="custom.caption",.pWidgetType=type,.iValueType=XUI_STYLE_VALUE_STRING};
    xui_style_property_t p={.iSize=sizeof(p),.tValue={.iSize=sizeof(xui_style_value_t),.iType=XUI_STYLE_VALUE_STRING,.sText="kept"}};
    CHECK(xuiStyleRegisterProperty(context,&info,&p.iPropertyId)==XUI_OK);
    CHECK(xuiWidgetSetInlineStyle(child,&p,1)==XUI_OK && xuiWidgetUnregisterType(type)==XUI_OK);
    CHECK(value(child,info.sName) && !strcmp(value(child,info.sName),"kept"));
    info=(xui_style_property_info_t){.iSize=sizeof(info),.iPropertyId=p.iPropertyId,.sName="other.size",.iValueType=XUI_STYLE_VALUE_INT};
    CHECK(xuiStyleRegisterProperty(context,&info,NULL)==XUI_OK && xuiWidgetResolveStyle(child)==XUI_OK);
    CHECK(xuiWidgetGetResolvedStyleProperty(child,"custom.caption",&p)==XUI_OK && !p.iPropertyId && !strcmp(p.tValue.sText,"kept"));
    CHECK(xuiWidgetSetInlineStyle(child,NULL,0)==XUI_OK);
 }
 uint32_t g=xuiStyleGetGeneration(context);xui_widget_type window=xuiWindowGetType(context);CHECK(window && xuiStyleGetGeneration(context)==g+1);g=xuiStyleGetGeneration(context);
 for(int i=0;i<100;++i)CHECK(xuiWindowGetType(context)==window && xuiStyleGetGeneration(context)==g);
 CHECK(xuiStyleBeginUpdate(context)==XUI_OK);xui_widget_type picker=xuiIconPickerGetType(context);CHECK(picker && xuiStyleGetGeneration(context)==g);CHECK(xuiStyleEndUpdate(context)==XUI_OK && xuiStyleGetGeneration(context)==g+1);g=xuiStyleGetGeneration(context);
 for(int i=0;i<100;++i)CHECK(xuiIconPickerGetType(context)==picker && xuiStyleGetGeneration(context)==g);

 /* A type lookup must not undo a caller's explicit registered definition. */
 xui_style_property_info_t custom={0};uint32_t windowMin=xuiStyleFindProperty(context,"window.min_width");CHECK(windowMin && xuiStyleGetPropertyInfo(context,windowMin,&custom)==XUI_OK);custom.tDefaultValue=(xui_style_value_t){.iSize=sizeof(xui_style_value_t),.iType=XUI_STYLE_VALUE_FLOAT,.fFloat=321};CHECK(xuiStyleRegisterProperty(context,&custom,NULL)==XUI_OK);g=xuiStyleGetGeneration(context);CHECK(xuiWindowGetType(context)==window && xuiStyleGetGeneration(context)==g);CHECK(xuiStyleGetPropertyInfo(context,windowMin,&custom)==XUI_OK && custom.tDefaultValue.fFloat==321);
 CHECK(proxy.hooks.fontLoadFile(&proxy.hooks,&font,"mock.ttf",14,0)==XUI_OK && xuiSetDefaultFont(context,font)==XUI_OK);
 g=xuiStyleGetGeneration(context);xui_msgbox_desc_t desc={0};desc.iSize=sizeof(desc);desc.sMessage="registration";CHECK(xuiMsgBoxCreate(context,&box,&desc)==XUI_OK && xuiStyleGetGeneration(context)==g+1);xuiMsgBoxDestroy(box);box=NULL;g=xuiStyleGetGeneration(context);
 CHECK(xuiMsgBoxCreate(context,&box,&desc)==XUI_OK && xuiStyleGetGeneration(context)==g);xuiMsgBoxDestroy(box);box=NULL;
 xui_style_property_info_t info={0};info.iSize=sizeof(info);info.sName="test.inherited";info.iValueType=XUI_STYLE_VALUE_STRING;info.iFlags=XUI_STYLE_PROPERTY_INHERITED;info.tDefaultValue.iSize=sizeof(info.tDefaultValue);info.tDefaultValue.iType=XUI_STYLE_VALUE_STRING;info.tDefaultValue.sText="default";uint32_t id=0;CHECK(xuiStyleRegisterProperty(context,&info,&id)==XUI_OK && id);
 xui_style_property_info_t borrowed={0};CHECK(xuiStyleGetPropertyInfo(context,id,&borrowed)==XUI_OK);const char* original=borrowed.tDefaultValue.sText;g=xuiStyleGetGeneration(context);uint32_t again=0;
 CHECK(xuiStyleRegisterProperty(context,&borrowed,&again)==XUI_OK && again==id && xuiStyleGetGeneration(context)==g);CHECK(xuiStyleGetPropertyInfo(context,id,&borrowed)==XUI_OK && borrowed.tDefaultValue.sText==original);
 xui_style_property_t prop={0};prop.iSize=sizeof(prop);prop.sName=info.sName;prop.tValue.iSize=sizeof(prop.tValue);prop.tValue.iType=XUI_STYLE_VALUE_STRING;prop.tValue.sText="parent";CHECK(xuiWidgetSetInlineStyle(root,&prop,1)==XUI_OK && xuiStyleRefresh(context)==XUI_OK && !strcmp(value(child,info.sName),"parent"));
 borrowed.iFlags=0;CHECK(xuiStyleRegisterProperty(context,&borrowed,&again)==XUI_OK && again==id && !strcmp(value(child,info.sName),"default"));
 CHECK(xuiStyleGetPropertyInfo(context,id,&borrowed)==XUI_OK);borrowed.tDefaultValue.sText="changed";CHECK(xuiStyleRegisterProperty(context,&borrowed,NULL)==XUI_OK && !strcmp(value(child,info.sName),"changed"));
 /* Colliding numeric buckets and a registry larger than the index must retain
    exact name/ID lookup, values and the original newest-first ID semantics. */
 CHECK(xuiStyleBeginUpdate(context)==XUI_OK);
 for(int i=0;i<1024;++i){char key[64];snprintf(key,sizeof(key),"collision.%d",i);xui_style_property_info_t row={0};row.iSize=sizeof(row);row.sName=key;row.iPropertyId=100000u+(uint32_t)i*256u;row.iValueType=XUI_STYLE_VALUE_INT;row.tDefaultValue.iSize=sizeof(row.tDefaultValue);row.tDefaultValue.iType=XUI_STYLE_VALUE_INT;row.tDefaultValue.iInt=i;CHECK(xuiStyleRegisterProperty(context,&row,NULL)==XUI_OK);}
 CHECK(xuiStyleEndUpdate(context)==XUI_OK);
 for(int i=0;i<1024;++i){char key[64];snprintf(key,sizeof(key),"collision.%d",i);uint32_t expected=100000u+(uint32_t)i*256u;xui_style_property_info_t row={0};CHECK(xuiStyleFindProperty(context,key)==expected && xuiStyleGetPropertyInfo(context,expected,&row)==XUI_OK && row.tDefaultValue.iInt==i);}
 info=(xui_style_property_info_t){0};info.iSize=sizeof(info);info.sName="float.bits";info.iValueType=XUI_STYLE_VALUE_FLOAT;info.tDefaultValue.iSize=sizeof(info.tDefaultValue);info.tDefaultValue.iType=XUI_STYLE_VALUE_FLOAT;info.tDefaultValue.fFloat=NAN;CHECK(xuiStyleRegisterProperty(context,&info,&id)==XUI_OK);g=xuiStyleGetGeneration(context);CHECK(xuiStyleRegisterProperty(context,&info,NULL)==XUI_OK && xuiStyleGetGeneration(context)==g);
 info.tDefaultValue.fFloat=0.0f;CHECK(xuiStyleRegisterProperty(context,&info,NULL)==XUI_OK);g=xuiStyleGetGeneration(context);info.tDefaultValue.fFloat=-0.0f;CHECK(xuiStyleRegisterProperty(context,&info,NULL)==XUI_OK && xuiStyleGetGeneration(context)==g+1);CHECK(xuiStyleGetPropertyInfo(context,id,&info)==XUI_OK && signbit(info.tDefaultValue.fFloat));
 /* One refresh per new control type. Keep a caller's earlier definition. */
 xui_style_property_info_t sliderProperty = {
     .iSize = sizeof(sliderProperty), .sName = "slider.knob.size", .iValueType = XUI_STYLE_VALUE_FLOAT,
     .tDefaultValue = {.iSize = sizeof(sliderProperty.tDefaultValue), .iType = XUI_STYLE_VALUE_FLOAT, .fFloat = 19}
 };
 CHECK(xuiStyleRegisterProperty(context, &sliderProperty, &id) == XUI_OK);
 g = xuiStyleGetGeneration(context);
 xui_widget_type slider = xuiSliderGetType(context);
 CHECK(slider && xuiStyleGetGeneration(context) == g + 1);
 CHECK(xuiSliderGetType(context) == slider && xuiStyleGetGeneration(context) == g + 1);
 CHECK(xuiStyleFindProperty(context, sliderProperty.sName) == id);
 CHECK(xuiStyleGetPropertyInfo(context, id, &info) == XUI_OK &&
       !info.pWidgetType && info.tDefaultValue.fFloat == 19);
 g = xuiStyleGetGeneration(context);
 CHECK(xuiStyleBeginUpdate(context) == XUI_OK);
 CHECK(xuiRangeSliderGetType(context) && xuiTerminalGetType(context));
 uint32_t first = xuiStyleFindProperty(context, "terminal.palette.0");
 CHECK(first && xuiStyleFindProperty(context, "terminal.palette.15") == first + 15);
 CHECK(xuiStyleGetGeneration(context) == g);
 CHECK(xuiStyleEndUpdate(context) == XUI_OK && xuiStyleGetGeneration(context) == g + 1);
 CHECK(xuiStyleEndUpdate(context)==XUI_ERROR_INVALID_ARGUMENT);
cleanup:if(box)xuiMsgBoxDestroy(box);if(context)xuiDestroy(context);if(font)proxy.hooks.fontDestroy(&proxy.hooks,font);if(!failed)printf("style_registration passed: %d checks; stable cached getters, nested initialization, native MsgBox, borrowed strings, explicit updates/inheritance, 1024 colliding IDs and float bit identity\n",checks);return failed;}
