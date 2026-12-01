#include "xui.h"
#include "xui_test_proxy.h"
#include <stdio.h>
#include <string.h>

#define CHECK(e,m) do { if(!(e)) { printf("code editor style: %s (%d)\n",m,__LINE__); failed=1; goto cleanup; } } while(0)
static uint32_t colors[4096];
static xui_rect_t rects[4096];
static int count;
static xui_draw_text_proc baseText;
static int (*baseFill)(xui_proxy,xui_draw_context,xui_rect_t,uint32_t);
static xui_draw_text_spans_proc baseSpans;
static xui_draw_line_proc baseLine;
static xui_draw_surface_proc baseSurface;
static xui_surface infoAtlas;
static xui_rect_t infoSource;
static int infoIcons;
static int has(uint32_t c) { int i; for(i=0;i<count;i++) if(colors[i]==c) return 1; return 0; }
static int text(xui_proxy p, xui_draw_context d, const xui_text_item_t* pTextItem, xui_rect_t r, uint32_t c, uint32_t flags)
{
 if(count<4096) { rects[count]=r; colors[count++]=c; } return baseText(p, d, pTextItem, r, c, flags); }
static int fill(xui_proxy p,xui_draw_context d,xui_rect_t r,uint32_t c)
{ if(count<4096) { rects[count]=r; colors[count++]=c; } return baseFill(p,d,r,c); }
static int line(xui_proxy p, xui_draw_context d, float x0, float y0, float x1, float y1,
	float width, uint32_t color)
{
	if (count < 4096) { rects[count]=(xui_rect_t){x0,y0,x1-x0,y1-y0}; colors[count++]=color; }
	return baseLine(p,d,x0,y0,x1,y1,width,color);
}
static int surface(xui_proxy p, xui_draw_context d, xui_surface asset, xui_rect_t src,
	xui_rect_t dst, uint32_t color, uint32_t flags)
{
	if (asset == infoAtlas && src.fX == infoSource.fX && src.fY == infoSource.fY &&
		src.fW == infoSource.fW && src.fH == infoSource.fH && dst.fW > 0 && dst.fH > 0)
		++infoIcons;
	return baseSurface(p,d,asset,src,dst,color,flags);
}
static int spans(xui_proxy p, xui_draw_context d, const xui_text_item_t* pTextItem, xui_rect_t r, uint32_t c, uint32_t flags, const xui_text_paint_span_t* paints, int n)
{

	for(int i=0;i<n && count<4096;i++) { rects[count]=r; colors[count++]=paints[i].iColor; }
	return baseSpans(p, d, pTextItem, r, c, flags, paints, n);
}
static int signature(xui_widget w,int offset,xui_code_signature_help_t* help,void* user)
{
	static xui_code_signature_parameter_t parameter;
	(void)w; (void)offset; (void)user;
	memset(&parameter,0,sizeof(parameter)); parameter.iSize=sizeof(parameter);
	parameter.sLabel="value"; parameter.tLabelRange=(xui_code_range_t){5,10};
	help->iSize=sizeof(*help); help->sLabel="call(value)"; help->sDocumentation="Documentation";
	help->pParameters=&parameter; help->iParameterCount=1; help->iActiveParameter=0;
	return XUI_OK;
}
int main(void)
{
	static const char* const keys[]={"codeedit.margin.background_color","codeedit.line_number.color",
		"codeedit.line_number.active_color","codeedit.line_number.active_background_color",
		"codeedit.marker.color","codeedit.fold.color","codeedit.assist.active_color",
		"codeedit.assist.text.color","codeedit.assist.documentation.color","codeedit.diagnostic.info.color",
		"popup.panel.color"};
	xui_test_proxy_state_t proxy;
	xui_context ctx=NULL;
	xui_surface target=NULL;
	xui_font font=NULL;
	xui_widget edit=NULL;
	xui_code_edit_desc_t desc;
	xui_code_fold_range_t fold;
	xui_code_diagnostic_t diagnostic;
	xui_style_property_t props[11];
	xui_rect_i_t damage={0,0,640,480};
	int i,failed=0;
	xuiTestProxyInit(&proxy);
	baseText=proxy.tProxy.drawText; proxy.tProxy.drawText=text;
	baseFill=proxy.tProxy.drawRectFill; proxy.tProxy.drawRectFill=fill;
	baseSpans=proxy.tProxy.drawTextSpans; proxy.tProxy.drawTextSpans=spans;
	baseLine=proxy.tProxy.drawLine; proxy.tProxy.drawLine=line;
	baseSurface=proxy.tProxy.drawSurface; proxy.tProxy.drawSurface=surface;
	CHECK(xuiCreate(&ctx)==XUI_OK && xuiSetProxy(ctx,&proxy.tProxy)==XUI_OK,"context");
	CHECK(xuiBuiltinAssetGetAtlas(ctx,&infoAtlas)==XUI_OK && infoAtlas &&
		xuiBuiltinAssetGetRect("msgbox_info",&infoSource)==XUI_OK,"info diagnostic atlas cell");
	CHECK(proxy.tProxy.fontLoadFile(&proxy.tProxy,&font,"test.ttf",14,0)==XUI_OK,"font");
	CHECK(xuiSetDefaultFont(ctx,font)==XUI_OK && xuiInputViewport(ctx,640,480)==XUI_OK,"viewport");
	CHECK(xuiTestSurfaceCreate(&proxy,&target,640,480,XUI_SURFACE_USAGE_TARGET)==XUI_OK,"target");
	memset(&desc,0,sizeof(desc)); desc.iSize=sizeof(desc); desc.pFont=font;
	desc.sText="int main(void) {\n return 0;\n}\n"; desc.sLanguage="c";
	desc.bShowLineNumbers=1; desc.bShowFoldMargin=1; desc.bShowMarkerMargin=1; desc.bShowDiagnosticMargin=1;
	CHECK(xuiCodeEditCreate(ctx,&edit,&desc)==XUI_OK,"editor");
	CHECK(xuiSetRootWidget(ctx,edit)==XUI_OK && xuiWidgetSetRect(edit,(xui_rect_t){0,0,640,480})==XUI_OK,"root");
	CHECK(xuiCodeAnnotationSetMarker(xuiCodeEditGetAnnotations(edit),1,XUI_CODE_MARKER_BOOKMARK,0,"mark",0)==XUI_OK,"marker");
	memset(&fold,0,sizeof(fold)); fold.iSize=sizeof(fold); fold.iStartLine=0; fold.iEndLine=2; fold.iFlags=XUI_CODE_FOLD_HEADER;
	CHECK(xuiCodeFoldStateSetRanges(xuiCodeEditGetFoldState(edit),&fold,1)==XUI_OK,"fold");
	memset(&diagnostic,0,sizeof(diagnostic)); diagnostic.iSize=sizeof(diagnostic);
	diagnostic.tRange=(xui_code_range_t){0,3}; diagnostic.iSeverity=XUI_CODE_DIAGNOSTIC_INFO; diagnostic.sMessage="Info";
	CHECK(xuiCodeAnnotationSetDiagnostics(xuiCodeEditGetAnnotations(edit),&diagnostic,1)==XUI_OK,"diagnostic");
	CHECK(xuiSetFocusWidget(ctx,edit)==XUI_OK && xuiLayout(ctx)==XUI_OK,"focus layout");
	for(i=0;i<11;i++) {
		CHECK(xuiStyleFindProperty(ctx,keys[i])!=0,keys[i]);
		memset(&props[i],0,sizeof(props[i])); props[i].iSize=sizeof(props[i]); props[i].sName=keys[i];
		props[i].tValue.iSize=sizeof(props[i].tValue); props[i].tValue.iType=XUI_STYLE_VALUE_COLOR;
		props[i].tValue.iColor=0x621324ffu+((uint32_t)i<<16);
	}
	CHECK(xuiStyleSetDefault(ctx,props,11)==XUI_OK,"default stylesheet");
	CHECK(xuiRender(ctx,target,&damage,1)==XUI_OK,"render margins");
	for(i=0;i<6;i++) CHECK(has(props[i].tValue.iColor),keys[i]);
	CHECK(infoIcons==1,"diagnostic margin draws the built-in info icon");
	CHECK(has(props[9].tValue.iColor),"diagnostic underline preserves info severity theme");
	CHECK(xuiCodeProviderSetSignature(xuiCodeEditGetProviders(edit),signature,NULL)==XUI_OK,"provider");
	CHECK(xuiCodeEditRequestSignatureHelp(edit)==XUI_OK && xuiCodeEditIsSignatureHelpOpen(edit),"open assist");
	count=0;
	CHECK(xuiLayout(ctx)==XUI_OK && xuiRender(ctx,target,&damage,1)==XUI_OK,"assist render");
	for(i=6;i<9;i++) CHECK(has(props[i].tValue.iColor),keys[i]);
	CHECK(has(props[10].tValue.iColor),"detached assist popup uses theme on its first visible frame");
	count=0; infoIcons=0;
	CHECK(xuiRender(ctx,target,&damage,1)==XUI_OK,"warm render");
	if(count!=0) {
		xui_render_stats_t stats={0};
		stats.iSize=sizeof(stats);
		(void)xuiGetRenderStats(ctx,&stats);
		printf("warm updated widgets=%d caches=%d\n",stats.iUpdatedWidgets,stats.iUpdatedCaches);
		printf("warm paint count=%d colors:",count);
		for(i=0;i<count;i++) printf(" %08x@(%d,%d,%d,%d)",(unsigned)colors[i],
			rects[i].fX,rects[i].fY,rects[i].fW,rects[i].fH);
		puts("");
	}
	CHECK(count==0 && infoIcons==0,"warm editor and assist keep paint caches");
	props[7].tValue.iColor=0xb72745ffu;
	CHECK(xuiStyleSetDefault(ctx,props,11)==XUI_OK,"live theme");
	count=0;
	CHECK(xuiRender(ctx,target,&damage,1)==XUI_OK,"live assist render without update");
	CHECK(has(props[7].tValue.iColor) && xuiCodeEditIsSignatureHelpOpen(edit),"open cached assist follows owner theme");
	props[0].tValue.iColor=0; props[6].tValue.iColor=0;
	CHECK(xuiStyleSetDefault(ctx,props,11)==XUI_OK,"transparent margins and assist");
	count=0;
	CHECK(xuiRender(ctx,target,&damage,1)==XUI_OK && !has(0x621324ffu) && !has(0x681324ffu),"transparent colors suppress old fills without update");
	CHECK(xuiStyleClearDefault(ctx)==XUI_OK,"clear");
	count=0;
	CHECK(xuiRender(ctx,target,&damage,1)==XUI_OK,"restore render without update");
	CHECK(has(XUI_COLOR_RGBA(15,23,42,255)) && has(XUI_COLOR_RGBA(71,85,105,255)),"assist restores defaults");
	CHECK(has(XUI_COLOR_RGBA(241,245,249,255)),"margin restores defaults");
	CHECK(xuiCodeEditSetText(edit,"identifier")==XUI_OK,"identifier text");
	props[0].sName="codeedit.text.color"; props[0].tValue.iColor=0x123abcffu;
	CHECK(xuiStyleSetDefault(ctx,props,1)==XUI_OK,"identifier foreground theme");
	count=0;
	CHECK(xuiRender(ctx,target,&damage,1)==XUI_OK && has(0x123abcffu),"identifier paint follows stylesheet");
	props[0].tValue.iColor=0xcba321ffu;
	CHECK(xuiStyleSetDefault(ctx,props,1)==XUI_OK,"identifier live theme");
	count=0;
	CHECK(xuiRender(ctx,target,&damage,1)==XUI_OK && has(0xcba321ffu),"existing identifier follows live theme");
	puts("code editor global style colors passed");
cleanup:
	if(ctx) xuiDestroy(ctx);
	if(target) proxy.tProxy.surfaceDestroy(&proxy.tProxy,target);
	if(font) proxy.tProxy.fontDestroy(&proxy.tProxy,font);
	return failed;
}
