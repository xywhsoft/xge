/* Exercise Android face selection without requiring host fonts or libandroid. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { XGE_OK, XGE_SYSTEM_FONT_MONOSPACE, XGE_FONT_SLANT_NORMAL=0 };
typedef int* xge_font;
typedef struct { float fPixelSize; int iRole,iWeight,iSlant; } xge_system_font_desc_t;
static const char* expected;
static int indexWanted;
static int __xgeSystemFontLoadPath(xge_font font,const char* path,int face,float size)
{
	assert(size==19.0f);
	++*font;
	return strcmp(path,expected)==0 && face==indexWanted ? XGE_OK:-1;
}
#include "src/xge/text/xge_android_font.inl"

int main(void)
{
	int calls=0;
	xge_system_font_desc_t desc={19.0f,0,700,1};
	assert(__xgeAndroidChineseFace(NULL)==-1 && __xgeAndroidChineseFace("z")==-1);
	assert(__xgeAndroidChineseFace("zhx")==-1 && __xgeAndroidChineseFace("en-US")==-1);
	assert(__xgeAndroidChineseFace("ZH_hans_CN")==2 && __xgeAndroidChineseFace("zh")==2);
	assert(__xgeAndroidChineseFace("zh-Hant-HK")==3 && __xgeAndroidChineseFace("zh_TW")==3);
	assert(__xgeAndroidChineseFace("zh-HK")==3 && __xgeAndroidChineseFace("zh-MO")==3);
	expected="/system/fonts/NotoSansCJK-Regular.ttc";
	indexWanted=2;
	assert(__xgeAndroidLegacyFont(&calls,&desc,2)==0 && calls==1);
	expected="/system/fonts/NotoSansTC-Regular.otf";
	indexWanted=0;
	assert(__xgeAndroidLegacyFont(&calls,&desc,3)==0 && calls==3);
	expected="/system/fonts/Roboto-BoldItalic.ttf";
	assert(__xgeAndroidLegacyFont(&calls,&desc,-1)==0 && calls==4);
	expected="/system/fonts/Roboto-Regular.ttf";
	assert(__xgeAndroidLegacyFont(&calls,&desc,-1)==0 && calls==6);
	assert(__xgeAndroidLegacyFont(&calls,&desc,2)!=0 && calls==9);
	desc.iRole=XGE_SYSTEM_FONT_MONOSPACE;
	expected="/system/fonts/DroidSansMono.ttf";
	assert(__xgeAndroidLegacyFont(&calls,&desc,-1)==0 && calls==10);
	puts("Android font selection OK");
	return 0;
}
