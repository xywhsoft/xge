#include "xui_choice_fixture.h"

static void clickNode(xui_widget tree, int id)
{
	xui_rect_t box=xuiWidgetGetWorldRect(tree);
	xui_rect_t r=xuiTreeViewGetItemRect(tree,xuiTreeViewGetVisibleIndexOfId(tree,id));
	CHECK(r.fH>0);
	click(box.fX+r.fX+110,box.fY+r.fY+r.fH/2);
}

int main(void)
{
	start();
	xui_tree_node_desc_t nodes[]={
		{{.iId=0,.iParent=-1,.bEnabled=1},"Engine"},
		{{.iId=1,.iParent=0,.bEnabled=1},"Graphics"},
		{{.iId=2,.iParent=1,.bEnabled=1},"Shape"},
		{{.iId=3,.iParent=0,.bEnabled=0},"Legacy"},
		{{.iId=4,.iParent=-1,.bEnabled=1},"Other"}};
	xui_tree_select_desc_t desc={.iSize=sizeof(desc),.arrNodes=nodes,.iNodeCount=5,.bShowPath=1,
		.bLeafOnly=1,.bSearchable=XUI_ENABLE_INPUT,.fPopupHeight=128,.fItemHeight=20};
	OK(xuiTreeSelectCreate(ui,&w,&desc));
	attach(8,6,280,32);
	OK(xuiTreeSelectSetOnChange(w,onChange,&changed));
	OK(xuiTreeSelectSetRadius(w,6));
	CHECK(xuiTreeSelectGetRadius(w)==6);
	xui_widget tree=xuiTreeSelectGetTreeView(w);
	CHECK(xuiTreeViewGetVisibleCount(tree)==2);
	CHECK(xuiTreeSelectSetSelected(w,0)==XUI_ERROR_INVALID_STATE);
	CHECK(xuiTreeSelectSetSelected(w,3)==XUI_ERROR_INVALID_STATE);
	CHECK(xuiTreeSelectSetSelected(w,8)==XUI_ERROR_NOT_FOUND);
	draw(0);
	OK(xuiSetFocusWidget(ui,w));
	key(XUI_KEY_F4,XUI_MOD_ALT);
	CHECK(!xuiTreeSelectIsOpen(w) && xuiGetFocusWidget(ui)==w);
	key(XUI_KEY_DOWN,XUI_MOD_ALT);
	CHECK(xuiTreeSelectIsOpen(w));
#if XUI_ENABLE_INPUT
	key(XUI_KEY_DOWN,XUI_MOD_CTRL|XUI_MOD_ALT);
	CHECK(xuiGetFocusWidget(ui)==xuiTreeSelectGetSearchInput(w));
	OK(xuiInputSetModifiers(ui,0));
	typeQuery(xuiTreeSelectGetSearchInput(w),"sHap");
#else
	OK(xuiTreeSelectSetFilter(w,"sHap"));
#endif
	draw(0);
	CHECK(xuiTreeViewGetVisibleCount(tree)==3);
	clickNode(tree,2);
	CHECK(!xuiTreeSelectIsOpen(w) && xuiTreeSelectGetSelected(w)==2 && changed==1);
	CHECK(!strcmp(xuiTreeSelectGetDisplayText(w),"Engine / Graphics / Shape"));
	OK(xuiTreeSelectSetFilter(w,"Other"));
	CHECK(xuiTreeSelectGetSelected(w)==2 && xuiTreeViewGetVisibleCount(tree)==1);
	OK(xuiTreeSelectSetFilter(w,NULL));
	CHECK(xuiTreeViewGetVisibleCount(tree)==2);
	nodes[1].sText="Draw";
	OK(xuiTreeSelectSetNodes(w,nodes,5));
	CHECK(!strcmp(xuiTreeSelectGetDisplayText(w),"Engine / Draw / Shape"));
	nodes[1].tState.iParent=2;
	CHECK(xuiTreeSelectSetNodes(w,nodes,5)==XUI_ERROR_INVALID_ARGUMENT);
	CHECK(xuiTreeSelectGetSelected(w)==2);
	OK(xuiTreeSelectSetOpen(w,1));
	draw(0);
	CHECK(xuiTreeViewGetVisibleCount(tree)==5);
	OK(xuiSetFocusWidget(ui,tree));
	key(XUI_KEY_END,0);
	key(XUI_KEY_ESCAPE,0);
	CHECK(!xuiTreeSelectIsOpen(w) && xuiTreeSelectGetSelected(w)==2 && changed==1);
	key(XUI_KEY_DOWN,XUI_MOD_ALT);
	draw(0);
	OK(xuiSetFocusWidget(ui,tree));
	key(XUI_KEY_UP,XUI_MOD_ALT);
	CHECK(!xuiTreeSelectIsOpen(w) && xuiGetFocusWidget(ui)==w);
	OK(xuiTreeSelectSetOpen(w,1));
	draw(0);
	OK(xuiSetFocusWidget(ui,tree));
	key(XUI_KEY_END,0);
	key(XUI_KEY_ENTER,XUI_MOD_CTRL);
	CHECK(xuiTreeSelectIsOpen(w) && xuiTreeSelectGetSelected(w)==2 && changed==1);
	key(XUI_KEY_ENTER,0);
	CHECK(!xuiTreeSelectIsOpen(w) && xuiTreeSelectGetSelected(w)==4 && changed==2);
	OK(xuiTreeSelectClear(w));
	CHECK(xuiTreeSelectGetSelected(w)==-1 && !*xuiTreeSelectGetDisplayText(w));
	OK(xuiTreeSelectSetNodes(w,NULL,0));
	draw(0);
	finish();
	puts("TreeSelect passed");
	return 0;
}
