#include "xui_choice_fixture.h"

int main(void)
{
	start();
	char label[] = "Alpha";
	xui_choice_item_t items[] = {{8,label,0,0},{1,"Beta",0,0},{0,"Lock",1,0},{5,"Gamma",0,1}};
	xui_transfer_desc_t desc = {.iSize=sizeof(desc),.arrItems=items,.iItemCount=4,.fItemHeight=22,
		.bSearchable=XUI_ENABLE_INPUT};
	OK(xuiTransferCreate(ui,&w,&desc));
	attach(4,4,312,184);
	OK(xuiTransferSetOnChange(w,onChange,&changed));
	OK(xuiTransferSetRadius(w,4));
	CHECK(xuiTransferGetRadius(w)==4);
	label[0] = 'Q';
	draw(0);
	xui_widget left=xuiTransferGetListView(w,0), right=xuiTransferGetListView(w,1);
	CHECK(xuiListViewGetItemCount(left)==3 && xuiListViewGetItemCount(right)==1);
	CHECK(!strcmp(xuiListViewGetItemText(left,0),"Alpha"));
	clickList(left,0);
	CHECK(xuiTransferIsMarked(w,8));
	key(XUI_KEY_DOWN,0);
	key(XUI_KEY_SPACE,0);
	CHECK(xuiTransferIsMarked(w,1) && xuiTransferIsMarked(w,8) && !changed);
#if XUI_ENABLE_INPUT
	xui_widget input=xuiTransferGetSearchInput(w,0);
	OK(xuiSetFocusWidget(ui,input));
	typeQuery(input,"PH");
#else
	OK(xuiTransferSetFilter(w,0,"PH"));
#endif
	CHECK(xuiListViewGetItemCount(left)==1);
	draw(0);
	click(160,42);
	CHECK(xuiTransferIsTarget(w,8) && changed==1);
	CHECK(!xuiTransferIsTarget(w,1) && xuiTransferIsMarked(w,1));
	int revision=xuiListViewGetChangeCount(left);
	OK(xuiTransferSetMarked(w,1,0));
	OK(xuiTransferSetMarked(w,1,1));
	CHECK(xuiListViewGetChangeCount(left)==revision);
	OK(xuiTransferSetFilter(w,0,NULL));
	CHECK(xuiListViewIsItemSelected(left,0));
	draw(0);
	revision=xuiListViewGetChangeCount(left);
	OK(xuiTransferSetMarked(w,1,1));
	CHECK(xuiListViewGetChangeCount(left)==revision);
	CHECK(!(xuiWidgetGetDirtyFlags(w)&XUI_WIDGET_DIRTY_CACHE));
	OK(xuiTransferSetMarked(w,1,0));
	CHECK(!xuiListViewIsItemSelected(left,0));
	OK(xuiSetFocusWidget(ui,left));
	key('A',XUI_MOD_CTRL);
	CHECK(xuiTransferIsMarked(w,1) && !xuiTransferIsMarked(w,0) && changed==1);
	OK(xuiTransferMove(w,1,1));
	CHECK(xuiTransferGetTargetCount(w)==3 && !xuiTransferIsTarget(w,0));
	CHECK(xuiTransferSetTarget(w,0,1)==XUI_ERROR_INVALID_STATE);
	int ids[4]={0};
	CHECK(xuiTransferCopyTargetIds(w,ids,2)==3 && ids[0]==8 && ids[1]==1 && ids[2]==0);
	OK(xuiTransferSetFilter(w,1,"beta"));
	OK(xuiTransferMove(w,0,1));
	CHECK(xuiTransferGetTargetCount(w)==2 && !xuiTransferIsTarget(w,1));
	items[1].iId=8;
	CHECK(xuiTransferSetItems(w,items,4)==XUI_ERROR_INVALID_ARGUMENT);
	CHECK(xuiTransferGetTargetCount(w)==2 && changed==1);
	OK(xuiTransferSetItems(w,NULL,0));
	CHECK(xuiListViewGetItemCount(left)==0 && xuiListViewGetItemCount(right)==0);
	finish();
	puts("Transfer passed");
	return 0;
}
