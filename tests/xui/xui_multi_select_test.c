#include "xui_choice_fixture.h"

int main(void)
{
	start();
	xui_choice_item_t items[] = {{0,"Alpha",0,0},{6,"Beta",0,0},{9,"Gamma",0,0},{2,"Fixed",1,1}};
	xui_multi_select_desc_t desc = {.iSize=sizeof(desc),.arrItems=items,.iItemCount=4,
		.iMaxSelected=3,.fPopupHeight=128,.fItemHeight=22,.bSearchable=XUI_ENABLE_INPUT};
	OK(xuiMultiSelectCreate(ui,&w,&desc));
	attach(8,6,280,32);
	OK(xuiMultiSelectSetOnChange(w,onChange,&changed));
	OK(xuiMultiSelectSetRadius(w,5));
	CHECK(xuiMultiSelectGetRadius(w)==5);
	draw(0);
	click(276,20);
	draw(0);
	xui_widget view=xuiMultiSelectGetListView(w);
	CHECK(xuiMultiSelectIsOpen(w) && xuiWidgetGetEffectiveVisible(view));
#if XUI_ENABLE_INPUT
	typeQuery(xuiMultiSelectGetSearchInput(w),"gam");
	CHECK(xuiListViewGetItemCount(view)==1 && !strcmp(xuiListViewGetItemText(view,0),"Gamma"));
	OK(xuiMultiSelectSetFilter(w,NULL));
	CHECK(!*xuiInputGetText(xuiMultiSelectGetSearchInput(w)));
	draw(0);
#endif
	int revision=xuiListViewGetChangeCount(view);
	clickList(view,0);
	CHECK(xuiListViewGetChangeCount(view)==revision+1);
	CHECK(xuiMultiSelectIsOpen(w) && xuiMultiSelectIsSelected(w,0) && changed==1);
	key(XUI_KEY_DOWN,0);
	CHECK(!xuiMultiSelectIsSelected(w,6));
	draw(0);
	revision=xuiListViewGetChangeCount(view);
	key(XUI_KEY_SPACE,0);
	CHECK(xuiListViewGetChangeCount(view)==revision+1 && xuiListViewGetSelected(view)==0);
	CHECK(!(xuiWidgetGetDirtyFlags(view)&XUI_WIDGET_DIRTY_CACHE));
	CHECK(xuiMultiSelectIsSelected(w,6) && changed==2);
	CHECK(xuiMultiSelectSetSelected(w,9,1)==XUI_ERROR_LIMIT_EXCEEDED);
	clickList(view,2);
	CHECK(!xuiMultiSelectIsSelected(w,9) && changed==2);
	int checks[4];
	OK(xuiListViewSetSelectionBuffer(view,checks,4));
	key('A',XUI_MOD_CTRL);
	CHECK(changed==2 && checks[0] && checks[1] && !checks[2] && checks[3]);
	CHECK(xuiListViewGetSelected(view)==0 && xuiMultiSelectGetSelectedCount(w)==3);
	/* Selecting all in a locked-only projection must not erase a check. */
	OK(xuiMultiSelectSetFilter(w,"Fixed"));
	CHECK(checks[0] && xuiListViewGetItemCount(view)==1);
	revision=xuiListViewGetChangeCount(view);
	key('A',XUI_MOD_CTRL);
	CHECK(checks[0] && xuiListViewIsItemSelected(view,0) && xuiMultiSelectIsSelected(w,2));
	CHECK(xuiListViewGetChangeCount(view)==revision && changed==2);
	OK(xuiMultiSelectSetFilter(w,NULL));
	draw(0);
	/* Replace Alpha and Beta with Beta and Gamma at the cap. */
	key(XUI_KEY_END,0);
	key(XUI_KEY_SPACE,0);
	key(XUI_KEY_UP,XUI_MOD_SHIFT);
	CHECK(!checks[0] && checks[1] && checks[2] && checks[3] && changed==3);
	CHECK(!xuiMultiSelectIsSelected(w,0) && xuiMultiSelectIsSelected(w,9));
	OK(xuiMultiSelectSetSelected(w,9,0));
	OK(xuiMultiSelectSetSelected(w,0,1));
	OK(xuiListViewSetSelectionBuffer(view,NULL,0));
	OK(xuiMultiSelectSetFilter(w,"BeT"));
	CHECK(xuiListViewGetItemCount(view)==1 && xuiListViewIsItemSelected(view,0));
	OK(xuiMultiSelectSelectAllVisible(w,0));
	CHECK(xuiMultiSelectGetSelectedCount(w)==2 && xuiMultiSelectIsSelected(w,0));
	/* A hidden change updates the chips without touching the projected rows. */
	draw(0);
	revision=xuiListViewGetChangeCount(view);
	OK(xuiMultiSelectSetSelected(w,9,1));
	CHECK(xuiListViewGetChangeCount(view)==revision && !xuiListViewIsItemSelected(view,0));
	OK(xuiMultiSelectSetSelected(w,9,0));
	OK(xuiMultiSelectSetFilter(w,NULL));
	key(XUI_KEY_ESCAPE,0);
	CHECK(!xuiMultiSelectIsOpen(w));
	OK(xuiSetFocusWidget(ui,w));
	key(XUI_KEY_DELETE,XUI_MOD_ALT);
	key(XUI_KEY_BACKSPACE,XUI_MOD_CTRL);
	CHECK(xuiMultiSelectGetSelectedCount(w)==2 && xuiMultiSelectIsSelected(w,0));
	key(XUI_KEY_BACKSPACE,0);
	CHECK(xuiMultiSelectGetSelectedCount(w)==1 && xuiMultiSelectIsSelected(w,2));
	OK(xuiMultiSelectSelectAllVisible(w,1));
	int ids[4];
	CHECK(xuiMultiSelectCopySelectedIds(w,ids,4)==3 && ids[0]==0 && ids[1]==6 && ids[2]==2);
	OK(xuiMultiSelectClear(w));
	CHECK(xuiMultiSelectIsSelected(w,2));
	items[1].iId=0;
	CHECK(xuiMultiSelectSetItems(w,items,4)==XUI_ERROR_INVALID_ARGUMENT);
	key(XUI_KEY_F4,0);
	draw(0);
	CHECK(xuiMultiSelectIsOpen(w));
	key(XUI_KEY_F4,XUI_MOD_ALT);
	CHECK(xuiMultiSelectIsOpen(w));
	key(XUI_KEY_F4,0);
	CHECK(!xuiMultiSelectIsOpen(w) && xuiGetFocusWidget(ui)==w);
	OK(xuiMultiSelectSetOpen(w,1));
	draw(0);
	click(310,180);
	CHECK(!xuiMultiSelectIsOpen(w));
	OK(xuiMultiSelectSetItems(w,NULL,0));
	draw(0);
	CHECK(!xuiMultiSelectGetSelectedCount(w));
	finish();
	puts("MultiSelect passed");
	return 0;
}
