#include "xui.h"
#include "xge.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef XUI_IME_DEMO_MODE
#error XUI_IME_DEMO_MODE must be defined before including main.inc.c
#endif

#ifndef XUI_IME_DEMO_NAME
#define XUI_IME_DEMO_NAME "XUI IME"
#endif

#ifndef XUI_IME_DEMO_DESCRIPTION
#define XUI_IME_DEMO_DESCRIPTION "Windows IME presentation mode"
#endif

#define IME_DEMO_W 900
#define IME_DEMO_H 680
#define IME_DEMO_OFFSET_X 10.0f
#define IME_DEMO_OFFSET_Y 20.0f
#define IME_DEMO_RTL "\xd7\x90\xd7\x91\xd7\x92"
#define IME_DEMO_MIXED "\t# AB " IME_DEMO_RTL "\tCD 12345 "
#define IME_DEMO_TAIL 65536

typedef struct xui_ime_demo_edit_t {
	xui_widget pWidget;
	int iPreeditBytes;
	unsigned int iChanges;
} xui_ime_demo_edit_t;

typedef struct xui_ime_demo_t {
	xui_proxy_t tProxy;
	xui_context pContext;
	xui_surface pTarget;
	xui_font pFont;
	xui_widget pRoot;
	xui_widget pStatus;
	xui_widget pInput;
	xui_widget pTextEdit;
	xui_widget pCodeEdit;
	xui_ime_demo_edit_t arrEdits[3];
	char sLastTitle[160];
	int iFrame;
	int iMaxFrames;
	bool bWrap;
	bool bLong;
} xui_ime_demo_t;

static int __xuiImeDemoEditEvent(xui_widget pWidget, const xui_edit_event_t* pEvent, void* pUser)
{
	xui_ime_demo_edit_t* pEdit = pUser;
	(void)pWidget;
	if ( pEvent->iType == XUI_EDIT_EVENT_COMPOSITION_CHANGED ) pEdit->iPreeditBytes = pEvent->iTextSize;
	if ( pEvent->iType == XUI_EDIT_EVENT_TEXT_CHANGED ) pEdit->iChanges++;
	return XUI_OK;
}

static int __xuiImeDemoBindEdit(xui_ime_demo_edit_t* pEdit, xui_widget pWidget, const char* sName)
{
	int iRet = xuiWidgetSetAccessibleName(pWidget, sName);
	if ( iRet != XUI_OK ) return iRet;
	pEdit->pWidget = pWidget;
	return xuiEditSetEvent(pWidget, __xuiImeDemoEditEvent, pEdit);
}

static const char* __xuiImeDemoFindCjkFont(void)
{
	static const char* arrPaths[] = {
		"C:\\Windows\\Fonts\\msyh.ttc",
		"C:\\Windows\\Fonts\\NotoSansSC-VF.ttf",
		"C:\\Windows\\Fonts\\simsun.ttc",
		"C:\\Windows\\Fonts\\Consolas-with-Yahei_Nerd_Font.ttf"
	};
	FILE* pFile;
	int i;

	for ( i = 0; i < (int)(sizeof(arrPaths) / sizeof(arrPaths[0])); i++ ) {
		pFile = fopen(arrPaths[i], "rb");
		if ( pFile != NULL ) {
			fclose(pFile);
			return arrPaths[i];
		}
	}
	return NULL;
}

static int __xuiImeDemoRootRender(xui_widget pWidget, xui_draw_context pDraw,
	uint32_t iStateId, void* pUser)
{
	xui_ime_demo_t* pDemo;
	xui_rect_t tRect;

	(void)iStateId;
	pDemo = (xui_ime_demo_t*)pUser;
	if ( pWidget == NULL || pDraw == NULL || pDemo == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	tRect = xuiWidgetGetRect(pWidget);
	tRect.fX = 0.0f;
	tRect.fY = 0.0f;
	if ( tRect.fW <= 0.0f || tRect.fH <= 0.0f ) return XUI_OK;
	if ( pDemo->tProxy.drawRectFill == NULL ) return XUI_OK;
	return pDemo->tProxy.drawRectFill(&pDemo->tProxy, pDraw, tRect,
		XUI_COLOR_RGBA(239, 244, 250, 255));
}

static int __xuiImeDemoAddLabel(xui_ime_demo_t* pDemo, xui_widget* ppWidget,
	const char* sText, float fHeight, uint32_t iColor)
{
	xui_label_desc_t tDesc;
	int iRet;

	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sText = sText;
	tDesc.pFont = pDemo->pFont;
	tDesc.iTextColor = iColor;
	tDesc.iTextFlags = XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE;
	iRet = xuiLabelCreate(pDemo->pContext, ppWidget, &tDesc);
	if ( iRet != XUI_OK ) return iRet;
	(void)xuiWidgetSetSizeMode(*ppWidget, XUI_SIZE_FILL, XUI_SIZE_FIXED);
	(void)xuiWidgetSetPreferredSize(*ppWidget, (xui_vec2_t){0.0f, fHeight});
	return xuiWidgetAddChild(pDemo->pRoot, *ppWidget);
}

static void __xuiImeDemoWrap(xui_widget pWidget, int iState, void* pUser)
{
	xui_ime_demo_t* pDemo = pUser;
	(void)pWidget;
	(void)xuiCodeEditSetWordWrap(pDemo->pCodeEdit, iState == XUI_CHECKBOX_CHECK_STATE_CHECKED);
	(void)xuiSetFocusWidget(pDemo->pContext, pDemo->pCodeEdit);
}

static char* __xuiImeDemoLongText(const char* sPrefix)
{
	size_t n = strlen(sPrefix);
	char* text = malloc(n + IME_DEMO_TAIL + 1);
	if ( text ) {
		memcpy(text, sPrefix, n);
		memset(text + n, 'W', IME_DEMO_TAIL);
		text[n + IME_DEMO_TAIL] = '\0';
	}
	return text;
}

static void __xuiImeDemoAppend(xui_widget pWidget, void* pUser)
{
	xui_ime_demo_t* pDemo = pUser;
	xui_widget editor = pDemo->pCodeEdit;
	int end = xuiCodeDocumentGetLength(xuiCodeEditGetDocument(editor));
	char* text = __xuiImeDemoLongText("\n" IME_DEMO_MIXED);
	(void)pWidget;
	if ( !text ) return;
	xui_code_text_edit_t edit = {.iSize = sizeof(edit), .tRange = {end, end}, .sText = text};
	/* Keep the short mixed prefix in view. One Undo removes the sample. */
	int caret = end + (int)sizeof(IME_DEMO_MIXED);
	int status = xuiCodeEditApplyTextEdits(editor, &edit, 1, caret, caret);
	free(text);
	if ( status == XUI_OK ) (void)xuiSetFocusWidget(pDemo->pContext, editor);
}

static int __xuiImeDemoCodeOptions(xui_ime_demo_t* pDemo)
{
	xui_widget row, wrap, append;
	xui_checkbox_desc_t check = {.iSize = sizeof(check), .sText = "Word wrap",
		.pFont = pDemo->pFont, .bChecked = pDemo->bWrap};
	xui_button_desc_t button = {.iSize = sizeof(button), .sText = "Append 64 KiB line",
		.pFont = pDemo->pFont, .iTextFlags = XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE};
	int status = xuiWidgetCreate(pDemo->pContext, &row);
	if ( status != XUI_OK ) return status;
	(void)xuiWidgetSetLayoutType(row, XUI_LAYOUT_ROW);
	(void)xuiWidgetSetSizeMode(row, XUI_SIZE_FILL, XUI_SIZE_FIXED);
	(void)xuiWidgetSetPreferredSize(row, (xui_vec2_t){0, 30});
	(void)xuiWidgetSetGap(row, 8);
	status = xuiWidgetAddChild(pDemo->pRoot, row);
	if ( status == XUI_OK ) status = xuiCheckBoxCreate(pDemo->pContext, &wrap, &check);
	if ( status == XUI_OK ) status = xuiCheckBoxSetChange(wrap, __xuiImeDemoWrap, pDemo);
	if ( status == XUI_OK ) status = xuiWidgetAddChild(row, wrap);
	if ( status == XUI_OK ) status = xuiButtonCreate(pDemo->pContext, &append, &button);
	if ( status == XUI_OK ) status = xuiButtonSetClick(append, __xuiImeDemoAppend, pDemo);
	if ( status == XUI_OK ) status = xuiWidgetAddChild(row, append);
	if ( status != XUI_OK ) return status;
	(void)xuiWidgetSetSizeMode(wrap, XUI_SIZE_FIXED, XUI_SIZE_FILL);
	(void)xuiWidgetSetPreferredSize(wrap, (xui_vec2_t){118, 30});
	(void)xuiWidgetSetSizeMode(append, XUI_SIZE_FIXED, XUI_SIZE_FILL);
	return xuiWidgetSetPreferredSize(append, (xui_vec2_t){168, 30});
}

static int __xuiImeDemoCreateUi(xui_ime_demo_t* pDemo)
{
	static const char sCodeText[] =
		"# CodeEdit IME test\n"
		"def greet(name):\n"
		"\tmessage = f\"Hello, {name}\"\n"
		"\treturn message\n"
		"\n"
		"# Mixed text\n"
		IME_DEMO_MIXED;
	xui_widget pTitle;
	xui_input_desc_t tInput;
	xui_text_edit_desc_t tTextEdit;
	xui_code_edit_desc_t tCodeEdit;
	int iRet;

	iRet = xuiWidgetCreate(pDemo->pContext, &pDemo->pRoot);
	if ( iRet != XUI_OK ) { fprintf(stderr, "root create failed: %d\n", iRet); return iRet; }
	(void)xuiWidgetSetCacheRenderCallback(pDemo->pRoot, __xuiImeDemoRootRender, pDemo);
	(void)xuiWidgetSetLayoutType(pDemo->pRoot, XUI_LAYOUT_COLUMN);
	(void)xuiWidgetSetSizeMode(pDemo->pRoot, XUI_SIZE_FILL, XUI_SIZE_FILL);
	(void)xuiWidgetSetPadding(pDemo->pRoot, (xui_thickness_t){18.0f, 16.0f, 18.0f, 16.0f});
	(void)xuiWidgetSetGap(pDemo->pRoot, 8.0f);
	(void)xuiWidgetSetRect(pDemo->pRoot, (xui_rect_t){0.0f, 0.0f, IME_DEMO_W, IME_DEMO_H});
	iRet = xuiSetRootWidget(pDemo->pContext, pDemo->pRoot);
	if ( iRet != XUI_OK ) { fprintf(stderr, "set root failed: %d\n", iRet); return iRet; }

	iRet = __xuiImeDemoAddLabel(pDemo, &pTitle, XUI_IME_DEMO_NAME " - " XUI_IME_DEMO_DESCRIPTION,
		30.0f, XUI_COLOR_RGBA(31, 58, 87, 255));
	if ( iRet != XUI_OK ) { fprintf(stderr, "title label failed: %d\n", iRet); return iRet; }
	iRet = __xuiImeDemoAddLabel(pDemo, &pDemo->pStatus,
		"Focus a control and type with a Windows IME. Tab changes focus.",
		24.0f, XUI_COLOR_RGBA(78, 96, 118, 255));
	if ( iRet != XUI_OK ) { fprintf(stderr, "status label failed: %d\n", iRet); return iRet; }

	memset(&tInput, 0, sizeof(tInput));
	tInput.iSize = sizeof(tInput);
	tInput.pFont = pDemo->pFont;
	tInput.sPlaceholder = "Single-line input: type pinyin here";
	tInput.iMaxLength = 0;
	iRet = xuiInputCreate(pDemo->pContext, &pDemo->pInput, &tInput);
	if ( iRet != XUI_OK ) { fprintf(stderr, "input create failed: %d\n", iRet); return iRet; }
	(void)xuiWidgetSetSizeMode(pDemo->pInput, XUI_SIZE_FILL, XUI_SIZE_FIXED);
	(void)xuiWidgetSetPreferredSize(pDemo->pInput, (xui_vec2_t){0.0f, 38.0f});
	iRet = xuiWidgetAddChild(pDemo->pRoot, pDemo->pInput);
	if ( iRet != XUI_OK ) { fprintf(stderr, "input add failed: %d\n", iRet); return iRet; }

	memset(&tTextEdit, 0, sizeof(tTextEdit));
	tTextEdit.iSize = sizeof(tTextEdit);
	tTextEdit.pFont = pDemo->pFont;
	tTextEdit.sText = "TextEdit marked-text test:\n"
		"AB 12345 " IME_DEMO_RTL " CD\n"
		"Next paragraph. AB " IME_DEMO_RTL " CD";
	tTextEdit.bWordWrap = 1;
	tTextEdit.bLineNumbers = 1;
	iRet = xuiTextEditCreate(pDemo->pContext, &pDemo->pTextEdit, &tTextEdit);
	if ( iRet != XUI_OK ) { fprintf(stderr, "text edit create failed: %d\n", iRet); return iRet; }
	(void)xuiWidgetSetSizeMode(pDemo->pTextEdit, XUI_SIZE_FILL, XUI_SIZE_FIXED);
	(void)xuiWidgetSetPreferredSize(pDemo->pTextEdit, (xui_vec2_t){0.0f, 190.0f});
	iRet = xuiWidgetAddChild(pDemo->pRoot, pDemo->pTextEdit);
	if ( iRet != XUI_OK ) { fprintf(stderr, "text edit add failed: %d\n", iRet); return iRet; }

	memset(&tCodeEdit, 0, sizeof(tCodeEdit));
	tCodeEdit.iSize = sizeof(tCodeEdit);
	tCodeEdit.pFont = pDemo->pFont;
	tCodeEdit.sLanguage = "python";
	tCodeEdit.sText = sCodeText;
	char* sLongText = NULL;
	if ( pDemo->bLong ) {
		sLongText = __xuiImeDemoLongText(sCodeText);
		if ( !sLongText ) return XUI_ERROR_OUT_OF_MEMORY;
		tCodeEdit.sText = sLongText;
	}
	tCodeEdit.bWordWrap = pDemo->bWrap;
	tCodeEdit.bShowLineNumbers = 1;
	tCodeEdit.bShowFoldMargin = 1;
	tCodeEdit.bShowMarkerMargin = 1;
	tCodeEdit.iTabColumns = 4;
	tCodeEdit.iIndentColumns = 4;
	iRet = xuiCodeEditCreate(pDemo->pContext, &pDemo->pCodeEdit, &tCodeEdit);
	free(sLongText);
	if ( iRet != XUI_OK ) { fprintf(stderr, "code edit create failed: %d\n", iRet); return iRet; }
	(void)xuiWidgetSetSizeMode(pDemo->pCodeEdit, XUI_SIZE_FILL, XUI_SIZE_FILL);
	(void)xuiWidgetSetFlex(pDemo->pCodeEdit, 1.0f, 1.0f);
	iRet = xuiWidgetAddChild(pDemo->pRoot, pDemo->pCodeEdit);
	if ( iRet != XUI_OK ) { fprintf(stderr, "code edit add failed: %d\n", iRet); return iRet; }
	iRet = __xuiImeDemoCodeOptions(pDemo);
	if ( iRet != XUI_OK ) return iRet;

	iRet = __xuiImeDemoBindEdit(&pDemo->arrEdits[0], pDemo->pInput, "Input");
	if ( iRet == XUI_OK ) iRet = __xuiImeDemoBindEdit(&pDemo->arrEdits[1], pDemo->pTextEdit, "TextEdit");
	if ( iRet == XUI_OK ) iRet = __xuiImeDemoBindEdit(&pDemo->arrEdits[2], pDemo->pCodeEdit, "CodeEdit");
	if ( iRet == XUI_OK ) iRet = xuiSetFocusWidget(pDemo->pContext, pDemo->pInput);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiLayout(pDemo->pContext);
	if ( iRet != XUI_OK ) fprintf(stderr, "initial layout failed: %d\n", iRet);
	return iRet;
}

static int __xuiImeDemoCreateAssets(xui_ime_demo_t* pDemo)
{
	xui_surface_desc_t tSurface;
	const char* sCjkFont;
	int iRet;

	pDemo->tProxy = xuiProxyXge();
	iRet = xuiCreate(&pDemo->pContext);
	if ( iRet != XUI_OK ) { fprintf(stderr, "xuiCreate failed: %d\n", iRet); return iRet; }
	iRet = xuiSetProxy(pDemo->pContext, &pDemo->tProxy);
	if ( iRet != XUI_OK ) { fprintf(stderr, "xuiSetProxy failed: %d\n", iRet); return iRet; }
	iRet = xuiInputViewport(pDemo->pContext, (float)IME_DEMO_W, (float)IME_DEMO_H);
	if ( iRet != XUI_OK ) { fprintf(stderr, "xuiInputViewport failed: %d\n", iRet); return iRet; }

	memset(&tSurface, 0, sizeof(tSurface));
	tSurface.iKind = XUI_SURFACE_KIND_TEXTURE;
	tSurface.iFormat = XUI_SURFACE_FORMAT_RGBA8;
	tSurface.iWidth = IME_DEMO_W;
	tSurface.iHeight = IME_DEMO_H;
	tSurface.iFlags = XUI_SURFACE_ALPHA_PREMULTIPLIED | XUI_SURFACE_USAGE_TARGET;
	iRet = pDemo->tProxy.surfaceCreate(&pDemo->tProxy, &pDemo->pTarget, &tSurface);
	if ( iRet != XUI_OK ) { fprintf(stderr, "surfaceCreate failed: %d\n", iRet); return iRet; }

	/* The mixed samples need Hebrew in the primary face as well as CJK. */
	sCjkFont = __xuiImeDemoFindCjkFont();
	if ( !sCjkFont || xgeFontFallbackSet(sCjkFont, 16.0f) != XGE_OK )
		fprintf(stderr, "CJK fallback unavailable; check glyph coverage before testing.\n");
	iRet = pDemo->tProxy.fontLoadFile(&pDemo->tProxy, &pDemo->pFont,
		"C:\\Windows\\Fonts\\segoeui.ttf", 16.0f, XUI_FONT_FORMAT_TTF);
	xgeFontFallbackClear();
	if ( iRet != XUI_OK && sCjkFont )
		iRet = pDemo->tProxy.fontLoadFile(&pDemo->tProxy, &pDemo->pFont, sCjkFont, 16.0f, XUI_FONT_FORMAT_TTF);
	if ( iRet != XUI_OK ) { fprintf(stderr, "fontLoadFile failed: %d\n", iRet); return iRet; }
	(void)xuiSetDefaultFont(pDemo->pContext, pDemo->pFont);
	iRet = __xuiImeDemoCreateUi(pDemo);
	if ( iRet != XUI_OK ) fprintf(stderr, "create UI failed: %d\n", iRet);
	return iRet;
}

static void __xuiImeDemoDestroy(xui_ime_demo_t* pDemo)
{
	if ( pDemo->pContext != NULL ) {
		xuiDestroy(pDemo->pContext);
		pDemo->pContext = NULL;
	}
	if ( pDemo->pFont != NULL ) {
		pDemo->tProxy.fontDestroy(&pDemo->tProxy, pDemo->pFont);
		pDemo->pFont = NULL;
	}
	if ( pDemo->pTarget != NULL ) {
		pDemo->tProxy.surfaceDestroy(&pDemo->tProxy, pDemo->pTarget);
		pDemo->pTarget = NULL;
	}
}

static void __xuiImeDemoUpdateStatus(xui_ime_demo_t* pDemo)
{
	char sStatus[256];
	char sTitle[sizeof(pDemo->sLastTitle)] = XUI_IME_DEMO_NAME;
	xge_ime_candidate_info_t tInfo;
	xui_widget pFocus = xuiGetFocusWidget(pDemo->pContext);
	int iRet;

	/* Candidate visibility alone does not distinguish a preedit from a commit. */
	for ( size_t i = 0; i < sizeof(pDemo->arrEdits) / sizeof(pDemo->arrEdits[0]); ++i ) {
		const xui_ime_demo_edit_t* pEdit = &pDemo->arrEdits[i];
		int iStart, iEnd;
		if ( pFocus != pEdit->pWidget || xuiEditGetSelection(pFocus, &iStart, &iEnd) != XUI_OK ) continue;
		snprintf(sTitle, sizeof(sTitle), "%s - %s | selection %d:%d | preedit %d B | changes %u",
			XUI_IME_DEMO_NAME, xuiWidgetGetAccessibleName(pFocus), iStart, iEnd,
			pEdit->iPreeditBytes, pEdit->iChanges);
		break;
	}
	if ( strcmp(pDemo->sLastTitle, sTitle) != 0 && xgeSetTitleChecked(sTitle) == XGE_OK )
		memcpy(pDemo->sLastTitle, sTitle, sizeof(sTitle));

	memset(&tInfo, 0, sizeof(tInfo));
	tInfo.iSize = sizeof(tInfo);
	iRet = xgeImeCandidateGetInfo(&tInfo);
	if ( iRet == XGE_OK && tInfo.bVisible ) {
		snprintf(sStatus, sizeof(sStatus),
			"Mode: %s | candidates: %d | selected: %d | XUI selectable: %s",
			XUI_IME_DEMO_NAME, tInfo.iCount, tInfo.iSelection,
			tInfo.bCanSelect ? "yes" : "no (native fallback)");
	} else {
		snprintf(sStatus, sizeof(sStatus),
			"Mode: %s | no candidate UI is active", XUI_IME_DEMO_NAME);
	}
	(void)xuiLabelSetText(pDemo->pStatus, sStatus);
}

static int __xuiImeDemoFrame(void* pUser)
{
	xui_ime_demo_t* pDemo;
	xui_rect_i_t tFull;
	xui_rect_t tSrc;
	xui_rect_t tDst;
	int iRet;

	pDemo = (xui_ime_demo_t*)pUser;
	if ( pDemo == NULL ) return XGE_ERROR_INVALID_ARGUMENT;
	if ( pDemo->pContext == NULL ) {
		iRet = __xuiImeDemoCreateAssets(pDemo);
		if ( iRet != XUI_OK ) return iRet;
	}
	iRet = xgeBegin();
	if ( iRet != XGE_OK ) return iRet;
	iRet = xuiProxyXgePumpInputRect(pDemo->pContext,
		(xui_rect_t){IME_DEMO_OFFSET_X, IME_DEMO_OFFSET_Y, IME_DEMO_W, IME_DEMO_H});
	if ( iRet != XUI_OK ) return iRet;
	__xuiImeDemoUpdateStatus(pDemo);
	iRet = xuiUpdate(pDemo->pContext, xgeGetDelta());
	if ( iRet != XUI_OK ) return iRet;
	iRet = pDemo->tProxy.surfaceClear(&pDemo->tProxy, pDemo->pTarget,
		XUI_COLOR_RGBA(239, 244, 250, 255));
	if ( iRet != XUI_OK ) return iRet;
	tFull = (xui_rect_i_t){0, 0, IME_DEMO_W, IME_DEMO_H};
	iRet = xuiRender(pDemo->pContext, pDemo->pTarget, &tFull, 1);
	if ( iRet != XUI_OK ) return iRet;
	xgeClear(XUI_COLOR_RGBA(18, 23, 31, 255));
	tSrc = (xui_rect_t){0.0f, 0.0f, IME_DEMO_W, IME_DEMO_H};
	tDst = (xui_rect_t){IME_DEMO_OFFSET_X, IME_DEMO_OFFSET_Y, IME_DEMO_W, IME_DEMO_H};
	iRet = pDemo->tProxy.surfaceDraw(&pDemo->tProxy, pDemo->pTarget, tSrc, tDst,
		XUI_COLOR_WHITE, XUI_SURFACE_DRAW_SCREEN_SPACE);
	if ( iRet == XUI_OK ) iRet = xgeEnd();
	if ( iRet != XGE_OK ) return iRet;
	pDemo->iFrame++;
	if ( pDemo->iMaxFrames > 0 && pDemo->iFrame >= pDemo->iMaxFrames ) xgeQuit();
	return XGE_OK;
}

int main(int argc, char** argv)
{
	xui_ime_demo_t tDemo;
	xge_desc_t tDesc;
	int iRet;

	memset(&tDemo, 0, sizeof(tDemo));
	for ( int i = 1; i < argc; ++i ) {
		if ( strcmp(argv[i], "--wrap") == 0 ) tDemo.bWrap = true;
		else if ( strcmp(argv[i], "--long") == 0 ) tDemo.bLong = true;
		else if ( strcmp(argv[i], "--frames") == 0 && i + 1 < argc ) {
			tDemo.iMaxFrames = atoi(argv[++i]);
			if ( tDemo.iMaxFrames <= 0 ) return 1;
		} else {
			printf("usage: %s [--wrap] [--long] [--frames N]\n", argv[0]);
			return 1;
		}
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iWidth = IME_DEMO_W + 20;
	tDesc.iHeight = IME_DEMO_H + 50;
	tDesc.sTitle = XUI_IME_DEMO_NAME;
	tDesc.iFlags = XGE_INIT_WINDOW | XGE_INIT_VSYNC;
	tDesc.iRunMode = XGE_RUN_GAME_LOOP;
	tDesc.iTargetFPS = 60;
	iRet = xgeInit(&tDesc);
	if ( iRet != XGE_OK ) return 1;
	iRet = xgeImeSetMode(XUI_IME_DEMO_MODE);
	if ( iRet != XGE_OK ) {
		printf("xgeImeSetMode failed: %d\n", iRet);
		xgeUnit();
		return 1;
	}
	iRet = xgeRun(__xuiImeDemoFrame, &tDemo);
	__xuiImeDemoDestroy(&tDemo);
	xgeUnit();
	if ( tDemo.iMaxFrames > 0 ) {
		printf("xui_ime_demo mode=%d frames=%d result=%d title=%s\n",
			XUI_IME_DEMO_MODE, tDemo.iFrame, iRet, tDemo.sLastTitle);
	}
	return iRet == XGE_OK ? 0 : 1;
}
