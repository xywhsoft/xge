#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "xui.h"
#include "xui_test_recorder.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
static int checks,failures,tracking;
static size_t allocations,largest,allocation_bytes;
static void record(size_t n){if(tracking){++allocations;allocation_bytes+=n;if(n>largest)largest=n;}}
static ptr mem_alloc(ptr u,size_t n){(void)u;record(n);return malloc(n);}
static ptr mem_realloc(ptr u,ptr p,size_t n){(void)u;record(n);return realloc(p,n);}
static void mem_free(ptr u,ptr p){(void)u;free(p);}
#define CK(expr) do{++checks;if(!(expr)){++failures;fprintf(stderr,"virtual-list line %d: %s\n",__LINE__,#expr);}}while(0)
typedef struct Source {int count,calls,min,max,version;char text[80];} Source;
static const char *text(xui_widget w,int index,void *user){(void)w;Source *s=user;++s->calls;if(index<s->min)s->min=index;if(index>s->max)s->max=index;if(index<0||index>=s->count){CK(0);return NULL;}if(index==7)return NULL;snprintf(s->text,sizeof(s->text),"snapshot-%d row-%d",s->version,index);return s->text;}
static double now(void){LARGE_INTEGER f,t;QueryPerformanceFrequency(&f);QueryPerformanceCounter(&t);return 1000.*t.QuadPart/f.QuadPart;}
static void track(void){allocations=largest=allocation_bytes=0;tracking=1;}
static int render(xui_context c,xui_surface surface){xui_rect_i_t full={0,0,420,280};int r=xuiDispatchPendingEvents(c);if(!r)r=xuiLayout(c);if(!r)r=xuiUpdate(c,.016f);return r?r:xuiRender(c,surface,&full,1);}
int main(void){xallocator allocator={NULL,mem_alloc,mem_realloc,mem_free};CK(xrtSetAllocator(&allocator));xui_test_recorder_t state;xuiTestRecorderInit(&state);xui_context c=NULL;xui_widget root=NULL,list=NULL;xui_surface surface=NULL;xui_font font=NULL;
    CK(xuiCreate(&c)==0&&c);if(!c)return 1;CK(xuiTestRecord(c,&state.hooks)==0);CK(xuiInputViewport(c,420,280)==0);CK(xuiWidgetCreate(c,&root)==0);CK(xuiSetRootWidget(c,root)==0);CK(xuiWidgetSetRect(root,(xui_rect_t){0,0,420,280})==0);CK(state.hooks.fontLoadFile(&state.hooks,&font,"fixture-font",16,0)==0);xui_list_view_desc_t desc={.iSize=sizeof(desc),.pFont=font,.iSelected=-1,.fItemHeight=24};CK(xuiListViewCreate(c,&list,&desc)==0);CK(xuiWidgetAddChild(root,list)==0);CK(xuiWidgetSetRect(list,(xui_rect_t){20,20,240,150})==0);CK(xuiTestSurfaceCreate(&state,&surface,420,280,XUI_SURFACE_USAGE_TARGET)==0);
    Source source={.count=50000,.min=INT_MAX,.max=-1,.version=1};double start=now();track();CK(xuiListViewSetVirtualItems(list,source.count,text,&source)==0);tracking=0;double adopt50=now()-start;size_t first_max=largest,first_alloc=allocations;CK(source.calls==0&&largest<8192&&allocation_bytes<32768);CK(xuiListViewGetItemCount(list)==50000);CK(!strcmp(xuiListViewGetItemText(list,49999),"snapshot-1 row-49999"));CK(!strcmp(xuiListViewGetItemText(list,7),""));CK(xuiListViewGetItemText(list,50000)==NULL);
    source.calls=0;source.min=INT_MAX;source.max=-1;CK(render(c,surface)==0);CK(source.calls>0&&source.calls<20&&source.min==0&&source.max<20);CK(xuiListViewSetScroll(list,40000*24.f)==0);source.calls=0;source.min=INT_MAX;source.max=-1;CK(render(c,surface)==0);CK(source.calls>0&&source.calls<20&&source.min>=39999&&source.max<40020);CK(xuiListViewSetSelected(list,45000)==0);CK(xuiListViewGetSelected(list)==45000&&xuiListViewIsItemSelected(list,45000));
    CK(xuiSetFocusWidget(c,list)==0);CK(xuiInputKeyDown(c,XUI_KEY_END,0)==0&&xuiDispatchPendingEvents(c)==0);CK(xuiListViewGetSelected(list)==49999);CK(xuiInputKeyDown(c,XUI_KEY_HOME,0)==0&&xuiDispatchPendingEvents(c)==0);CK(xuiListViewGetSelected(list)==0);
    source.count=1000000;source.calls=0;source.version=2;start=now();track();CK(xuiListViewSetVirtualItems(list,source.count,text,&source)==0);tracking=0;double adoptMillion=now()-start;size_t million_max=largest,million_alloc=allocations;CK(source.calls==0&&largest<8192&&allocation_bytes<32768);CK(xuiListViewGetItemCount(list)==1000000);CK(!strcmp(xuiListViewGetItemText(list,999999),"snapshot-2 row-999999"));CK(xuiListViewEnsureVisible(list,999999)==0);source.calls=0;source.min=INT_MAX;source.max=-1;CK(render(c,surface)==0);CK(source.calls>0&&source.calls<20&&source.max==999999);
    CK(xuiListViewSetVirtualItems(list,-1,text,&source)==XUI_ERROR_INVALID_ARGUMENT);CK(xuiListViewSetVirtualItems(list,INT_MAX,text,&source)==XUI_ERROR_INVALID_ARGUMENT);CK(xuiListViewGetItemCount(list)==1000000);
    CK(xuiListViewSetItemHeight(list,22.5f)==0 && xuiListViewSetScroll(list,900000*22.5f)==0);
    xui_rect_t view=xuiListViewGetViewportRect(list);
    for(int i=0;i<6;i++){
        xui_rect_t row=xuiListViewGetItemRect(list,900000+i);
        CK(row.fY==view.fY+(45*i+1)/2 && row.fH==23-i%2);
        CK(xuiListViewGetItemAt(list,row.fX+1,row.fY)==900000+i);
        CK(xuiListViewGetItemAt(list,row.fX+1,row.fY+row.fH-0.25f)==900000+i);
    }
    CK(xuiListViewSetItemHeight(list,24)==0);
    source.count=16;CK(xuiListViewSetVirtualItems(list,16,text,&source)==0);CK(xuiListViewGetSelected(list)==0);CK(xuiListViewSetSelected(list,15)==0);source.count=3;CK(xuiListViewSetVirtualItems(list,3,text,&source)==0);CK(xuiListViewGetSelected(list)==-1&&xuiListViewGetScroll(list)<100);
    source.version=3;CK(xuiListViewSetVirtualItems(list,3,text,&source)==0);CK(!strcmp(xuiListViewGetItemText(list,2),"snapshot-3 row-2"));int enabled[3]={1,0,1};CK(xuiListViewSetEnabledItems(list,enabled,3)==0);CK(!xuiListViewIsItemEnabled(list,1));CK(xuiListViewSetSelected(list,1)==0&&xuiListViewGetSelected(list)==-1);CK(xuiListViewSetSelected(list,0)==0);CK(xuiListViewSetSelectionMode(list,XUI_SELECTION_RANGE)==0);CK(xuiListViewIsItemSelected(list,0));CK(xuiInputKeyDown(c,XUI_KEY_DOWN,XUI_MOD_SHIFT)==0&&xuiDispatchPendingEvents(c)==0);CK(xuiListViewIsItemSelected(list,0)&&!xuiListViewIsItemSelected(list,1)&&xuiListViewIsItemSelected(list,2));CK(xuiListViewClearSelection(list)==0&&!xuiListViewIsItemSelected(list,0));CK(xuiListViewSetItemSelected(list,2,1)==0&&xuiListViewIsItemSelected(list,2));int selected[3]={0};CK(xuiListViewSetSelectionBuffer(list,selected,3)==0&&selected[2]);CK(xuiListViewSetSelectionBuffer(list,NULL,0)==0);CK(xuiListViewSetItemSelected(list,0,1)==0&&xuiListViewIsItemSelected(list,0));CK(xuiListViewSetSelectionMode(list,XUI_SELECTION_SINGLE)==0);
    CK(xuiListViewSetSelectionBuffer(list,selected,0)==0);CK(xuiListViewSetSelectionMode(list,XUI_SELECTION_MULTI)==0);CK(xuiListViewSetItemSelected(list,2,1)==0&&xuiListViewIsItemSelected(list,2));CK(xuiListViewSetVirtualItems(list,3,text,&source)==0);CK(xuiListViewSetItemSelected(list,1,1)==0&&xuiListViewIsItemSelected(list,1));CK(xuiListViewSetSelectionBuffer(list,NULL,0)==0);CK(xuiListViewSetSelectionMode(list,XUI_SELECTION_SINGLE)==0);CK(xuiListViewSetVirtualItems(list,3,NULL,NULL)==0);CK(!strcmp(xuiListViewGetItemText(list,1),""));char owned[24]="owned copy";const char *items[]={owned,"second"};CK(xuiListViewSetItems(list,items,2)==0);strcpy(owned,"mutated");CK(!strcmp(xuiListViewGetItemText(list,0),"owned copy"));CK(xuiListViewSetEnabledItems(list,NULL,0)==0);CK(xuiListViewSetVirtualItems(list,0,NULL,NULL)==0);CK(xuiListViewGetItemCount(list)==0&&xuiListViewGetItemText(list,0)==NULL);CK(render(c,surface)==0);
    xuiDestroy(c);state.hooks.fontDestroy(&state.hooks,font);state.hooks.surfaceDestroy(&state.hooks,surface);
    printf("{\"checks\":%d,\"failures\":%d,\"synthetic_rows\":true,\"rows\":1000000,\"adopt_50000_ms\":%.4f,\"adopt_million_ms\":%.4f,\"adopt_50000_backing_allocations\":%zu,\"adopt_50000_largest_backing_allocation\":%zu,\"adopt_million_backing_allocations\":%zu,\"adopt_million_largest_backing_allocation\":%zu,\"provider_not_enumerated_at_adoption\":true,\"visible_only_text\":true,\"lazy_selection_and_enabled\":true,\"owned_mode_roundtrip\":true}\n",checks,failures,adopt50,adoptMillion,first_alloc,first_max,million_alloc,million_max);return failures?1:0;
}
