#include "xui.h"
#include "xui_test_recorder.h"

#include <stddef.h>
#include <stdio.h>

#define CHECK(expr,message) do{if(!(expr)){printf("xui_system_font_policy_test failed: %s\n",message);return 1;}}while(0)

static int test_auto_lazy(void)
{
	xui_test_recorder_t state;
	xui_context context=NULL;
	xui_font font=NULL;
	xuiTestRecorderInit(&state);
	CHECK(xuiCreate(&context)==XUI_OK,"create AUTO context");
	CHECK(xuiTestRecord(context,&state.hooks)==XUI_OK,"bind AUTO recorder");
	CHECK(state.iSystemFontLoadCount==0,"AUTO must not load while binding");
	CHECK(xuiGetDefaultFont(context)!=NULL,"AUTO first use must load");
	CHECK(state.iSystemFontLoadCount==1,"AUTO must load exactly once");
	CHECK(xuiGetDefaultFont(context)!=NULL && state.iSystemFontLoadCount==1,"AUTO cache must be stable");
	CHECK(state.hooks.fontLoadFile(&state.hooks,&font,NULL,19.0f,0)==XUI_OK,"create custom font");
	CHECK(xuiSetDefaultFont(context,font)==XUI_OK,"replace automatic default");
	xuiDestroy(context);
	CHECK(state.iFontDestroyCount==1,"context must destroy its automatic font");
	state.hooks.fontDestroy(&state.hooks,font);
	CHECK(state.iFontDestroyCount==2,"custom raw font stays caller-owned");
	return 0;
}

static int test_auto_custom_first(void)
{
	xui_test_recorder_t state;
	xui_context context=NULL;
	xui_font font=NULL;
	xuiTestRecorderInit(&state);
	CHECK(xuiCreate(&context)==XUI_OK,"create custom-first context");
	CHECK(xuiTestRecord(context,&state.hooks)==XUI_OK,"bind custom-first recorder");
	CHECK(state.hooks.fontLoadFile(&state.hooks,&font,NULL,17.0f,0)==XUI_OK,"create custom-first font");
	CHECK(xuiSetDefaultFont(context,font)==XUI_OK,"set custom-first font");
	CHECK(xuiGetDefaultFont(context)==font,"custom font must remain default");
	CHECK(state.iSystemFontLoadCount==0,"custom-first AUTO must allocate no system font");
	xuiDestroy(context);
	CHECK(state.iFontDestroyCount==0,"raw custom font must not be context-owned");
	state.hooks.fontDestroy(&state.hooks,font);
	return 0;
}

static int test_disabled(void)
{
	xui_test_recorder_t state;
	xui_context_desc_t desc;
	xui_context context=NULL;
	xuiTestRecorderInit(&state);
	xuiContextDescDefault(&desc);
	desc.iSystemFontPolicy=XUI_SYSTEM_FONT_DISABLED;
	CHECK(xuiCreateEx(&desc,&context)==XUI_OK,"create DISABLED context");
	CHECK(xuiTestRecord(context,&state.hooks)==XUI_OK,"bind DISABLED recorder");
	CHECK(xuiEnsureDefaultFont(context)==XUI_ERROR_UNSUPPORTED,"DISABLED ensure result");
	CHECK(xuiGetDefaultFont(context)==NULL,"DISABLED getter");
	CHECK(state.iSystemFontLoadCount==0,"DISABLED must never call backend");
	xuiDestroy(context);
	return 0;
}

static int test_eager_and_rollback(void)
{
	xui_test_recorder_t state;
	xui_context_desc_t desc;
	xui_context context=NULL;
	xui_context seed=NULL;
	xuiTestRecorderInit(&state);
	xuiContextDescDefault(&desc);
	desc.iSystemFontPolicy=XUI_SYSTEM_FONT_EAGER;
	desc.fSystemFontSize=18.0f;
	CHECK(xuiTestCreate(&state.hooks,NULL,&seed)==XUI_OK,"create resource group");
	xuiTestRecorderFailSystemFontLoad(&state,XUI_ERROR_RESOURCE_FAILED);
	CHECK(xuiCreateShared(seed,&desc,&context)==XUI_ERROR_RESOURCE_FAILED,"EAGER load failure");
	CHECK(context==NULL,"failed EAGER creation must roll back");
	CHECK(xuiCreateShared(seed,&desc,&context)==XUI_OK,"retry EAGER creation");
	xuiDestroy(seed);
	CHECK(state.iSystemFontLoadCount==2,"EAGER loads on each creation attempt");
	CHECK(xuiGetDefaultFont(context)!=NULL,"EAGER default font");
	xuiDestroy(context);
	CHECK(state.iFontDestroyCount==1,"EAGER automatic font cleanup");
	return 0;
}

int main(void)
{
	if(test_auto_lazy()!=0)return 1;
	if(test_auto_custom_first()!=0)return 1;
	if(test_disabled()!=0)return 1;
	if(test_eager_and_rollback()!=0)return 1;
	printf("xui_system_font_policy_test passed\n");
	return 0;
}
