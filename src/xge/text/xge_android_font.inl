/* Android's default CJK collection orders Japanese, Korean, Simplified
 * Chinese and Traditional Chinese faces. Prefer the system matcher when
 * present. These indices apply only to the named legacy collection. */
static int __xgeAndroidFontTag(const char* tag,const char* lower)
{
	while(*lower){
		unsigned char c=(unsigned char)*tag++;
		if(c>='A' && c<='Z')c=(unsigned char)(c-'A'+'a');
		if(c!=*lower++)return 0;
	}
	return !*tag || *tag=='-' || *tag=='_';
}

static int __xgeAndroidChineseFace(const char* lang)
{
	if(!lang || !__xgeAndroidFontTag(lang,"zh"))return -1;
	lang+=2;
	if(*lang){
		++lang;
		if(__xgeAndroidFontTag(lang,"hant") || __xgeAndroidFontTag(lang,"tw") ||
		   __xgeAndroidFontTag(lang,"hk") || __xgeAndroidFontTag(lang,"mo"))return 3;
	}
	return 2;
}

static int __xgeAndroidLegacyFont(xge_font font,const xge_system_font_desc_t* desc,int face)
{
	int result;
	float size=desc->fPixelSize;
	if(face>=0){
		result=__xgeSystemFontLoadPath(font,"/system/fonts/NotoSansCJK-Regular.ttc",face,size);
		if(result==XGE_OK)return result;
		result=__xgeSystemFontLoadPath(font,face==3 ? "/system/fonts/NotoSansTC-Regular.otf":
			"/system/fonts/NotoSansSC-Regular.otf",0,size);
		if(result==XGE_OK)return result;
		return __xgeSystemFontLoadPath(font,"/system/fonts/DroidSansFallback.ttf",0,size);
	}
	if(desc->iRole==XGE_SYSTEM_FONT_MONOSPACE){
		result=__xgeSystemFontLoadPath(font,"/system/fonts/DroidSansMono.ttf",0,size);
		if(result==XGE_OK)return result;
		return __xgeSystemFontLoadPath(font,"/system/fonts/RobotoMono-Regular.ttf",0,size);
	}
	int bold=desc->iWeight>=600;
	if(bold || desc->iSlant!=XGE_FONT_SLANT_NORMAL){
		const char* style=desc->iSlant==XGE_FONT_SLANT_NORMAL ? "/system/fonts/Roboto-Bold.ttf":
			bold ? "/system/fonts/Roboto-BoldItalic.ttf":"/system/fonts/Roboto-Italic.ttf";
		result=__xgeSystemFontLoadPath(font,style,0,size);
		if(result==XGE_OK)return result;
	}
	result=__xgeSystemFontLoadPath(font,"/system/fonts/Roboto-Regular.ttf",0,size);
	if(result==XGE_OK)return result;
	return __xgeSystemFontLoadPath(font,"/system/fonts/DroidSans.ttf",0,size);
}
