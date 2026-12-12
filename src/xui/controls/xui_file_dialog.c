#include "xui_config.h"
#if XUI_ENABLE_FILE_DIALOG
#include "xui_internal.h"
#include "xui_callback_hold_internal.h"
#include "xui_owned_manager.h"

#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>
#endif

#define XUI_FILE_DIALOG_MAGIC 0x58464447u
#define XUI_FILE_DIALOG_ENTRY_GROW 32
#define XUI_FILE_DIALOG_FILTER_GROW 8
#define XUI_FILE_DIALOG_ROOT_GROW 16
#define XUI_FILE_DIALOG_MIN_WIDTH 560.0f
#define XUI_FILE_DIALOG_MIN_HEIGHT 430.0f
#define XUI_FILE_DIALOG_ICON_FOLDER "file_dialog_folder"
#define XUI_FILE_DIALOG_ICON_FILE "file_dialog_file"
#define XUI_FILE_DIALOG_ICON_DOCUMENT "file_dialog_document"
#define XUI_FILE_DIALOG_ICON_IMAGE "file_dialog_image"
#define XUI_FILE_DIALOG_ICON_SCRIPT "file_dialog_script"
#define XUI_FILE_DIALOG_ICON_UP "file_dialog_up"
#define XUI_FILE_DIALOG_ICON_REFRESH "file_dialog_refresh"
#define XUI_FILE_DIALOG_ICON_USER "file_dialog_user"
#define XUI_FILE_DIALOG_ICON_DOCUMENTS "file_dialog_documents"
#define XUI_FILE_DIALOG_ICON_PICTURES "file_dialog_pictures"
#define XUI_FILE_DIALOG_ICON_MUSIC "file_dialog_music"
#define XUI_FILE_DIALOG_ICON_VIDEOS "file_dialog_videos"
#define XUI_FILE_DIALOG_ICON_DOWNLOADS "file_dialog_downloads"
#define XUI_FILE_DIALOG_ICON_DESKTOP "file_dialog_desktop"
#define XUI_FILE_DIALOG_ICON_COMPUTER "file_dialog_computer"
#define XUI_FILE_DIALOG_ICON_DRIVE "file_dialog_drive"

enum {
	XUI_FILE_DIALOG_ROOT_USER = 1,
	XUI_FILE_DIALOG_ROOT_DOCUMENTS,
	XUI_FILE_DIALOG_ROOT_PICTURES,
	XUI_FILE_DIALOG_ROOT_MUSIC,
	XUI_FILE_DIALOG_ROOT_VIDEOS,
	XUI_FILE_DIALOG_ROOT_DOWNLOADS,
	XUI_FILE_DIALOG_ROOT_DESKTOP,
	XUI_FILE_DIALOG_ROOT_COMPUTER = 100,
	XUI_FILE_DIALOG_ROOT_DRIVE_FIRST = 1000
};

/* Internal only: skip the rest of a navigation without reporting a failure. */
enum { XUI_FILE_DIALOG_LIST_SUPERSEDED = 2 };

typedef struct xui_file_dialog_entry_t {
	char* sName;
	char* sPath;
	int bDir;
} xui_file_dialog_entry_t;

typedef struct xui_file_dialog_root_t {
	int iNodeId;
	int iParentId;
	char* sName;
	char* sPath;
	const char* sIconAsset;
	int bExpanded;
	int bShowInRoot;
} xui_file_dialog_root_t;

typedef struct xui_file_dialog_roots_t {
    xui_file_dialog_root_t* arrRoots;
    int iRootCount,iRootCapacity;
} xui_file_dialog_roots_t;

struct xui_file_dialog_t {
	uint32_t iMagic;
    xui_owned_manager_t tOwned;
    xui_lifetime_link_t tWindowWatch,tOverwriteWatch,tPathTipWatch,tReturnFocusWatch;
    xui_callback_owner_t tResultOwner,tContextOwner,tWindowEventOwner,tPathBlurOwner;
    bool bOwnedFont;

	xui_context pContext;
	xui_widget pWindow;
	xui_widget pReturnFocus;
    xui_widget pPartsOwner;
	xui_widget pBackdrop;
	xui_widget pPathRow;
	xui_widget pListRow;
	xui_widget pFieldRow;
	xui_widget pButtonRow;
	xui_widget pButtonSpacer;
	xui_widget pPathBar;
	xui_widget pPathBreadcrumb;
	xui_widget pRootList;
	xui_widget pFileList;
	uint32_t iWindowStyleHash, iListStyleHash;
	uint32_t arrListBase[8];
	int bWindowPaintReady, bListPaintReady;
	xui_widget pPathInput;
	xui_widget pNameInput;
	xui_widget pFilterCombo;
	xui_widget pUpButton;
	xui_widget pRefreshButton;
	xui_widget pOkButton;
	xui_widget pCancelButton;
	xui_msgbox pOverwriteBox;
	xui_widget pPathLabel;
	xui_widget pNameLabel;
	xui_msgtip pPathTip;
	xui_font pFont; /* Raw override; NULL inherits the Context default. */
	xui_widget_event_proc onPathInputBlur;
	void* pPathInputBlurUser;
	xui_widget_event_proc onWindowEvent;
	void* pWindowEventUser;
	xui_file_dialog_result_proc onResult;
	void* pResultUser;
	xui_file_dialog_context_proc onContext;
	void* pContextUser;
	char* sCurrentDir;
	char* sFileName;
	char* sFilter;
	char* sResultPath;
	char* sPendingSavePath;
	char** arrFilterNames;
	char** arrFilterPatterns;
	int iFilterCount;
	int iFilterCapacity;
	int iSelectedFilter;
    xui_file_dialog_roots_t tRoots;
	xui_file_dialog_entry_t* arrEntries;
	int iEntryCount;
	int iEntryCapacity;
	int iSelectedEntry;
	uint64_t iSubmitRevision;
	int iMode;
	int iResult;
	int iModalZ;
	int bModal;
	int bOpen;
	int bPathEditMode;
	int bPathApplying;
	int bInternalNameChange;
	int bDestroying;
	float fWidth;
	float fHeight;
};

static int __xuiFileDialogRefreshInternal(xui_file_dialog pDialog, int bRefreshRoots, int* piPathFailure);
static int __xuiFileDialogSyncRootTree(xui_file_dialog pDialog,const xui_file_dialog_root_t* roots,int count);
static int __xuiFileDialogSetDirectory(xui_file_dialog pDialog, const char* sDir, int* piPathFailure);
static int __xuiFileDialogApplyDirectory(xui_file_dialog pDialog, const char* sDir, int* piPathFailure);
static int __xuiFileDialogSetFilter(xui_file_dialog pDialog, const char* sFilter, const char* sInitialDir);
static int __xuiFileDialogGoUp(xui_file_dialog pDialog, int bInteractive);

static int __xuiFileDialogValid(xui_file_dialog pDialog)
{
	return (pDialog != NULL) && (pDialog->iMagic == XUI_FILE_DIALOG_MAGIC) && xuiInternalManagerAlive(&pDialog->tOwned);
}

static const xui_owned_manager_ops_t g_xuiFileDialogOwnedOps;
static void __xuiFileDialogWindowInvalidated(void* raw)
{ xui_file_dialog dialog=raw;dialog->pWindow=NULL;(void)xuiInternalManagerRequestClose(&dialog->tOwned); }
static void __xuiFileDialogOverwriteInvalidated(void* raw){((xui_file_dialog)raw)->pOverwriteBox=NULL;}
static void __xuiFileDialogPathTipInvalidated(void* raw){((xui_file_dialog)raw)->pPathTip=NULL;}
static void __xuiFileDialogInvalidated(void* raw){*(bool*)raw=false;}
#define XUI_FILE_DIALOG_STATUS_RETURN(...) do { int value=(__VA_ARGS__); return xuiInternalManagerScopeEnd(&managerCall,value); } while(0)
#define XUI_FILE_DIALOG_VALUE_RETURN(Type,...) do { Type value=(__VA_ARGS__); (void)xuiInternalManagerScopeEnd(&managerCall,XUI_OK); return value; } while(0)
#define XUI_FILE_DIALOG_VOID_CHECK(...) do { int value=(__VA_ARGS__); if(value<0)xuiInternalContextRecordOutcome(pDialog->pContext,value,xrtGetError()); } while(0)
#define XUI_FILE_DIALOG_VOID_RETURN() do { int status=xrtGetError() ? XUI_ERROR_CALLBACK_FAILED:XUI_OK; if(status!=XUI_OK)xuiInternalContextRecordOutcome(pDialog->pContext,status,xrtGetError()); (void)xuiInternalManagerScopeEnd(&managerCall,status); return; } while(0)
#define XUI_FILE_DIALOG_EVENT_RETURN(...) do { int value=(__VA_ARGS__); int ended=xuiInternalManagerScopeEnd(&managerCall,value<0 ? value:XUI_OK); return ended!=XUI_OK ? ended:value; } while(0)
static int __xuiFileDialogConstructorEnd(xui_call_scope_t* scope,int status,xui_lifetime_link_t* watch,bool* alive,xui_file_dialog dialog,xui_file_dialog* output)
{
    xerror* first=xrtTakeError();if(status==XUI_OK && first)status=XUI_ERROR_CALLBACK_FAILED;
    if(status==XUI_OK && *alive && dialog->pContext->bCloseRequested)status=XUI_ERROR_INVALID_STATE;
    if(status!=XUI_OK && *alive){(void)xuiInternalManagerRequestClose(&dialog->tOwned);xrtClearError();}
    status=xuiInternalCallScopeEndOutcome(scope,status,&first);xuiLifetimeUnwatch(watch);
    if(status==XUI_OK && !*alive)status=XUI_ERROR_INVALID_STATE;
    if(status==XUI_OK)*output=dialog;
    xrtSetErrorTake(first);return status;
}

static void __xuiFileDialogDestroyOrphan(xui_widget pWidget)
{
	if ( xuiInternalWidgetIsValid(pWidget) && xuiWidgetGetParent(pWidget) == NULL ) {
		xuiWidgetDestroy(pWidget);
	}
}

static uint32_t __xuiFileDialogStyleColor(xui_widget pWidget, const char* sName, uint32_t iBase)
{
	xui_style_property_t tProperty;
	memset(&tProperty, 0, sizeof(tProperty));
	tProperty.iSize = sizeof(tProperty);
	if ( xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty) == XUI_OK &&
		tProperty.tValue.iType == XUI_STYLE_VALUE_COLOR ) return tProperty.tValue.iColor;
	return iBase;
}

static xui_widget_type __xuiFileDialogType(xui_context pContext, const char* sName, xui_widget_type pParent)
{
	xui_widget_type pType = xuiWidgetFindType(pContext, sName);
	xui_widget_type_desc_t tDesc;
	if ( pType != NULL ) return pType;
	if ( pParent == NULL ) return NULL;
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = sName;
	tDesc.pParent = pParent;
	tDesc.iTypeDataSize = pParent->iTypeDataSize + sizeof(xui_file_dialog);
	return xuiWidgetRegisterType(pContext, &pType, &tDesc) == XUI_OK ? pType : NULL;
}

static void __xuiFileDialogRegisterColor(xui_context pContext, xui_widget_type pType, const char* sName, int bPrivate)
{
	xui_style_property_info_t tInfo;
	memset(&tInfo, 0, sizeof(tInfo));
	tInfo.iSize = sizeof(tInfo);
	tInfo.sName = sName;
	tInfo.pWidgetType = pType;
	tInfo.iValueType = XUI_STYLE_VALUE_COLOR;
	tInfo.iDirtyFlags = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
	tInfo.iFlags = XUI_STYLE_PROPERTY_INHERITED | (bPrivate ? XUI_STYLE_PROPERTY_PRIVATE : 0);
	(void)xuiStyleRegisterProperty(pContext, &tInfo, NULL);
}

static void __xuiFileDialogThemeDefaults(xui_context pContext, xui_widget_type pType,
	const char* const* arrNames, const char* const* arrTokens, int iCount)
{
	xui_style_property_t arrProperties[5];
	xui_style_desc_t tStyle;
	int i;
	memset(arrProperties, 0, sizeof(arrProperties));
	memset(&tStyle, 0, sizeof(tStyle));
	for ( i = 0; i < iCount; ++i ) {
		__xuiFileDialogRegisterColor(pContext, pType, arrNames[i], 1);
		arrProperties[i].iSize = sizeof(arrProperties[i]);
		arrProperties[i].sName = arrNames[i];
		arrProperties[i].tValue.iSize = sizeof(arrProperties[i].tValue);
		arrProperties[i].tValue.iType = XUI_STYLE_VALUE_TOKEN;
		arrProperties[i].tValue.sText = arrTokens[i];
	}
	tStyle.iSize = sizeof(tStyle);
	tStyle.pProperties = arrProperties;
	tStyle.iPropertyCount = iCount;
	(void)xuiStyleSetType(pContext, pType, &tStyle);
}

static void __xuiFileDialogRegisterColors(xui_context pContext, xui_widget_type pPathType, xui_widget_type pListType)
{
	static const char* arrNames[] = {"file_dialog.row.color", "file_dialog.row.hover_color",
		"file_dialog.row.selected_color", "file_dialog.focus.color", "file_dialog.text.color",
		"file_dialog.text.disabled_color", "file_dialog.text.selected_color", "file_dialog.icon.color"};
	static const char* arrPathNames[] = {"file_dialog.theme.panel", "file_dialog.theme.border"};
	static const char* arrPathTokens[] = {"theme.panel", "theme.border"};
	static const char* arrListNames[] = {"file_dialog.theme.text", "file_dialog.theme.disabled",
		"file_dialog.theme.hover", "file_dialog.theme.selected", "file_dialog.theme.focus"};
	static const char* arrListTokens[] = {"theme.text", "theme.state.disabled", "theme.state.hover", "theme.selection", "theme.state.focus"};
	size_t i;
	__xuiFileDialogRegisterColor(pContext, pPathType, "file_dialog.path.background.color", 0);
	__xuiFileDialogRegisterColor(pContext, pPathType, "file_dialog.path.border.color", 0);
	for ( i = 0; i < sizeof(arrNames) / sizeof(arrNames[0]); ++i )
		__xuiFileDialogRegisterColor(pContext, pListType, arrNames[i], 0);
	/* Private ancestor rules keep token dependencies when a public type rule is replaced. */
	__xuiFileDialogThemeDefaults(pContext, pPathType->pParent, arrPathNames, arrPathTokens, 2);
	__xuiFileDialogThemeDefaults(pContext, pListType->pParent, arrListNames, arrListTokens, 5);
}

static uint32_t __xuiFileDialogRowColor(xui_file_dialog pDialog, int iIndex, uint32_t iBase,
	const char* sNative, const char* sName, const char* sTheme)
{
	if ( sTheme != NULL && iBase == pDialog->arrListBase[iIndex] )
		iBase = __xuiFileDialogStyleColor(pDialog->pFileList, sTheme, iBase);
	iBase = __xuiFileDialogStyleColor(pDialog->pFileList, sNative, iBase);
	return __xuiFileDialogStyleColor(pDialog->pFileList, sName, iBase);
}

static int __xuiFileDialogListPreparePaint(xui_widget pWidget)
{
	xui_context pContext = xuiWidgetGetContext(pWidget);
	xui_widget_type pType = xuiWidgetFindType(pContext, "file-dialog-list");
	xui_widget_type pParent = pType->pParent;
	xui_file_dialog pDialog;
	uint32_t iHash;
	int iRet;
	for ( ; pParent != NULL && pParent->onPreparePaint == NULL; pParent = pParent->pParent ) {}
	if ( pParent != NULL ) {
		iRet = pParent->onPreparePaint(pWidget);
		if ( iRet != XUI_OK ) return iRet;
		if ( !xuiInternalWidgetIsValid(pWidget) || xuiInternalContextDestroyPending(pContext) || !xuiWidgetGetVisible(pWidget) ) return XUI_OK;
	}
	memcpy(&pDialog, (char*)xuiWidgetGetTypeData(pWidget) + pType->pParent->iTypeDataSize, sizeof(pDialog));
	if ( !__xuiFileDialogValid(pDialog) ) return XUI_OK;
	iHash = xuiWidgetGetStyleHash(pWidget);
	if ( !pDialog->bListPaintReady || pDialog->iListStyleHash != iHash ) {
		iRet = xuiInternalWidgetInvalidatePaintIfNeeded(
			xuiListViewGetViewportWidget(pWidget));
		if ( iRet != XUI_OK ) return iRet;
		pDialog->bListPaintReady = 1;
		pDialog->iListStyleHash = iHash;
	}
	return XUI_OK;
}

static int __xuiFileDialogResolveChildren(xui_widget pWidget)
{
	xui_widget pChild;
	int iRet;

	for ( pChild = xuiWidgetGetFirstChild(pWidget); pChild != NULL; pChild = xuiWidgetGetNextSibling(pChild) ) {
		iRet = xuiWidgetResolveStyle(pChild);
		if ( iRet != XUI_OK ) return iRet;
		iRet = __xuiFileDialogResolveChildren(pChild);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiFileDialogWindowPreparePaint(xui_widget pWidget)
{
	xui_context pContext = xuiWidgetGetContext(pWidget);
	xui_widget_type pType = xuiWidgetFindType(pContext, "file-dialog");
	xui_widget_type pParent = pType->pParent;
	xui_file_dialog pDialog;
	uint32_t iHash;
	int iRet;
	/* Window's hook is not automatically chained for derived service types. */
	for ( ; pParent != NULL && pParent->onPreparePaint == NULL; pParent = pParent->pParent ) {}
	if ( pParent != NULL ) {
		iRet = pParent->onPreparePaint(pWidget);
		if ( iRet != XUI_OK ) return iRet;
		if ( !xuiInternalWidgetIsValid(pWidget) || xuiInternalContextDestroyPending(pContext) || !xuiWidgetGetVisible(pWidget) ) return XUI_OK;
	}
	memcpy(&pDialog, (char*)xuiWidgetGetTypeData(pWidget) + pType->pParent->iTypeDataSize, sizeof(pDialog));
	if ( !__xuiFileDialogValid(pDialog) ) return XUI_OK;
	iHash = xuiWidgetGetStyleHash(pWidget);
	if ( !pDialog->bWindowPaintReady || pDialog->iWindowStyleHash != iHash ) {
		iRet = __xuiFileDialogResolveChildren(pWidget);
		if ( iRet == XUI_OK ) iRet = xuiInternalWidgetInvalidatePaintIfNeeded(pDialog->pPathBar);
		if ( iRet == XUI_OK ) iRet = xuiInternalWidgetInvalidatePaintIfNeeded(
			xuiTreeViewGetViewportWidget(pDialog->pRootList));
		if ( iRet == XUI_OK ) iRet = xuiInternalWidgetInvalidatePaintIfNeeded(
			xuiListViewGetViewportWidget(pDialog->pFileList));
		if ( iRet != XUI_OK ) return iRet;
		pDialog->bWindowPaintReady = 1;
		pDialog->iWindowStyleHash = iHash;
	}
	return XUI_OK;
}

static int __xuiFileDialogSetString(char** psDst, const char* sText)
{
	char* sNew;

	if ( psDst == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	sNew = xrtStrDup(sText);
	if ( sNew == NULL ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	if ( *psDst != NULL ) {
		xrtFree(*psDst);
	}
	*psDst = sNew;
	return XUI_OK;
}

static int __xuiFileDialogGrowCapacity(int iCurrent, int iNeed, int iGrow,
	size_t iElementSize, int* pCapacity)
{
	int iCapacity;

	if ( iCurrent < 0 || iNeed < 0 || iGrow <= 0 || iElementSize == 0u ||
	     pCapacity == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iCapacity = iCurrent > 0 ? iCurrent : iGrow;
	while ( iCapacity < iNeed ) {
		if ( iCapacity > INT_MAX - iGrow ) {
			iCapacity = iNeed;
			break;
		}
		iCapacity += iGrow;
	}
	if ( iCapacity < iNeed || (size_t)iCapacity > SIZE_MAX / iElementSize )
		return XUI_ERROR_LIMIT_EXCEEDED;
	*pCapacity = iCapacity;
	return XUI_OK;
}

static char* __xuiFileDialogDupRange(const char* sText, size_t iLen)
{
	if ( sText == NULL ) {
		return xrtStrDup("");
	}
	return xrtStrDupN(sText, iLen);
}

static int __xuiFileDialogIsSlash(char c)
{
	return c == '/' || c == '\\';
}

static size_t __xuiFileDialogPathComponentEnd(const char* sPath, size_t iLen, size_t iStart)
{
	while ( iStart < iLen && !__xuiFileDialogIsSlash(sPath[iStart]) ) iStart++;
	return iStart;
}

static int __xuiFileDialogPathTextAt(const char* sPath, size_t iLen, size_t iStart,
	const char* sText)
{
	size_t i;
	size_t iTextLen = strlen(sText);

	if ( iStart > iLen || iTextLen > iLen - iStart ) return 0;
	for ( i = 0u; i < iTextLen; i++ ) {
		if ( tolower((unsigned char)sPath[iStart + i]) !=
		     tolower((unsigned char)sText[i]) ) return 0;
	}
	return 1;
}

static size_t __xuiFileDialogUncRootLen(const char* sPath, size_t iLen, size_t iStart)
{
	size_t iServerEnd;
	size_t iShareStart;
	size_t iShareEnd;

	while ( iStart < iLen && __xuiFileDialogIsSlash(sPath[iStart]) ) iStart++;
	iServerEnd = __xuiFileDialogPathComponentEnd(sPath, iLen, iStart);
	if ( iServerEnd == iStart ) return iStart;
	iShareStart = iServerEnd;
	while ( iShareStart < iLen && __xuiFileDialogIsSlash(sPath[iShareStart]) ) iShareStart++;
	if ( iShareStart >= iLen ) return iLen;
	iShareEnd = __xuiFileDialogPathComponentEnd(sPath, iLen, iShareStart);
	if ( iShareEnd < iLen && __xuiFileDialogIsSlash(sPath[iShareEnd]) ) iShareEnd++;
	return iShareEnd;
}

static int __xuiFileDialogPathRootLen(const char* sPath)
{
	size_t iLen;
	size_t iRootLen;

	if ( sPath == NULL || sPath[0] == 0 ) {
		return 0;
	}
	iLen = strlen(sPath);
	if ( iLen >= 2u && sPath[1] == ':' ) {
		return (iLen >= 3u && __xuiFileDialogIsSlash(sPath[2])) ? 3 : 2;
	}
	if ( __xuiFileDialogIsSlash(sPath[0]) ) {
		if ( iLen >= 2u && __xuiFileDialogIsSlash(sPath[1]) ) {
			if ( iLen >= 4u && (sPath[2] == '?' || sPath[2] == '.') &&
			     __xuiFileDialogIsSlash(sPath[3]) ) {
				if ( iLen >= 6u && sPath[5] == ':' ) {
					iRootLen = (iLen >= 7u && __xuiFileDialogIsSlash(sPath[6])) ? 7u : 6u;
					return (int)iRootLen;
				}
				if ( iLen >= 8u && __xuiFileDialogPathTextAt(sPath, iLen, 4u, "UNC") &&
				     __xuiFileDialogIsSlash(sPath[7]) ) {
					iRootLen = __xuiFileDialogUncRootLen(sPath, iLen, 8u);
					return (int)iRootLen;
				}
				iRootLen = __xuiFileDialogPathComponentEnd(sPath, iLen, 4u);
				if ( iRootLen < iLen && __xuiFileDialogIsSlash(sPath[iRootLen]) ) iRootLen++;
				return (int)iRootLen;
			}
			iRootLen = __xuiFileDialogUncRootLen(sPath, iLen, 2u);
			return (int)iRootLen;
		}
		return 1;
	}
	return 0;
}

static int __xuiFileDialogModeValid(int iMode)
{
	return (iMode == XUI_FILE_DIALOG_MODE_OPEN_FILE) ||
	       (iMode == XUI_FILE_DIALOG_MODE_SAVE_FILE) ||
	       (iMode == XUI_FILE_DIALOG_MODE_SELECT_FOLDER);
}

static int __xuiFileDialogDescValid(const xui_file_dialog_desc_t* pDesc)
{
	if ( pDesc == NULL ) {
		return 1;
	}
	if ( (pDesc->iSize != 0) && (pDesc->iSize < sizeof(*pDesc)) ) {
		return 0;
	}
	if ( (pDesc->iMode != 0) && !__xuiFileDialogModeValid(pDesc->iMode) ) {
		return 0;
	}
	if ( !isfinite(pDesc->fWidth) || !isfinite(pDesc->fHeight) ||
	     (pDesc->fWidth < 0.0f) || (pDesc->fHeight < 0.0f) ) {
		return 0;
	}
	return 1;
}

static const char* __xuiFileDialogDefaultTitle(xui_context pContext, int iMode)
{
	if ( iMode == XUI_FILE_DIALOG_MODE_SAVE_FILE ) return xuiTranslate(pContext, XUI_TR_FILE_SAVE_FILE);
	if ( iMode == XUI_FILE_DIALOG_MODE_SELECT_FOLDER ) return xuiTranslate(pContext, XUI_TR_FILE_SELECT_FOLDER);
	return xuiTranslate(pContext, XUI_TR_FILE_OPEN_FILE);
}

static const char* __xuiFileDialogOkText(xui_context pContext, int iMode)
{
	if ( iMode == XUI_FILE_DIALOG_MODE_SAVE_FILE ) return xuiTranslate(pContext, XUI_TR_FILE_SAVE);
	if ( iMode == XUI_FILE_DIALOG_MODE_SELECT_FOLDER ) return xuiTranslate(pContext, XUI_TR_FILE_SELECT);
	return xuiTranslate(pContext, XUI_TR_FILE_OPEN);
}

static int __xuiFileDialogTextEquals(const char* sLeft, const char* sRight, size_t iRightSize)
{
	size_t i;

	if ( sLeft == NULL || sRight == NULL ) {
		return 0;
	}
	if ( strlen(sLeft) != iRightSize ) {
		return 0;
	}
	for ( i = 0; i < iRightSize; i++ ) {
		if ( tolower((unsigned char)sLeft[i]) != tolower((unsigned char)sRight[i]) ) {
			return 0;
		}
	}
	return 1;
}

static int __xuiFileDialogExtIn(const char* sExt, const char* const* arrExts, int iCount)
{
	int i;

	if ( sExt == NULL || arrExts == NULL || iCount <= 0 ) {
		return 0;
	}
	if ( sExt[0] == '.' ) {
		sExt++;
	}
	for ( i = 0; i < iCount; i++ ) {
		if ( __xuiFileDialogTextEquals(sExt, arrExts[i], strlen(arrExts[i])) ) {
			return 1;
		}
	}
	return 0;
}

static void __xuiFileDialogTrimSpan(const char** psText, size_t* pLen)
{
	const char* sText;
	size_t iLen;

	if ( psText == NULL || pLen == NULL || *psText == NULL ) {
		return;
	}
	sText = *psText;
	iLen = *pLen;
	while ( iLen > 0u && isspace((unsigned char)sText[0]) ) {
		sText++;
		iLen--;
	}
	while ( iLen > 0u && isspace((unsigned char)sText[iLen - 1u]) ) {
		iLen--;
	}
	*psText = sText;
	*pLen = iLen;
}

static const char* __xuiFileDialogIconAsset(const xui_file_dialog_entry_t* pEntry)
{
	static const char* const arrDocumentExts[] = {
		"txt", "text", "md", "markdown", "json", "xson", "xml", "yaml", "yml",
		"ini", "cfg", "conf", "log", "csv", "tsv", "rtf", "doc", "docx",
		"odt", "pdf", "html", "htm", "xhtml", "css", "scss", "less"
	};
	static const char* const arrImageExts[] = {
		"bmp", "dib", "jpg", "jpeg", "jfif", "png", "apng", "gif", "webp",
		"ico", "cur", "svg", "tif", "tiff", "tga", "psd", "avif", "heic",
		"heif", "raw", "dds", "exr", "hdr"
	};
	static const char* const arrScriptExts[] = {
		"c", "h", "cc", "cpp", "cxx", "hpp", "hxx", "m", "mm", "cs", "java",
		"js", "jsx", "ts", "tsx", "py", "pyw", "lua", "xs", "go", "rs",
		"php", "rb", "pl", "pm", "sh", "bash", "zsh", "ps1", "bat", "cmd",
		"sql", "swift", "kt", "kts", "scala", "r", "vue", "svelte", "glsl",
		"hlsl", "metal", "asm", "s"
	};
	const char* sExt;

	if ( pEntry == NULL ) {
		return XUI_FILE_DIALOG_ICON_FILE;
	}
	if ( pEntry->bDir ) {
		return XUI_FILE_DIALOG_ICON_FOLDER;
	}
	sExt = strrchr(pEntry->sName != NULL ? pEntry->sName : "", '.');
	if ( sExt != NULL ) {
		if ( __xuiFileDialogExtIn(sExt, arrDocumentExts, (int)(sizeof(arrDocumentExts) / sizeof(arrDocumentExts[0]))) ) {
			return XUI_FILE_DIALOG_ICON_DOCUMENT;
		}
		if ( __xuiFileDialogExtIn(sExt, arrImageExts, (int)(sizeof(arrImageExts) / sizeof(arrImageExts[0]))) ) {
			return XUI_FILE_DIALOG_ICON_IMAGE;
		}
		if ( __xuiFileDialogExtIn(sExt, arrScriptExts, (int)(sizeof(arrScriptExts) / sizeof(arrScriptExts[0]))) ) {
			return XUI_FILE_DIALOG_ICON_SCRIPT;
		}
	}
	return XUI_FILE_DIALOG_ICON_FILE;
}

static float __xuiFileDialogMaxFloat(float fA, float fB)
{
	return (fA > fB) ? fA : fB;
}

static xui_rect_t __xuiFileDialogItemIconRect(xui_rect_t tRow, float fSlotX)
{
	float fSlotWidth = fminf(16.0f, tRow.fX + tRow.fW - fSlotX);
	float fSize = floorf(fminf(tRow.fH, fSlotWidth));
	if ( fSize <= 0.0f ) return (xui_rect_t){0};
	return xuiInternalSnapRect((xui_rect_t){
		fSlotX + (fSlotWidth - fSize) * 0.5f,
		tRow.fY + (tRow.fH - fSize) * 0.5f, fSize, fSize});
}

static int __xuiFileDialogSetNavigationLabel(xui_file_dialog pDialog, xui_widget pButton, int iTextId)
{
	const char* sLabel = xuiTranslate(pDialog->pContext, iTextId);
	int iRet = xuiWidgetSetAccessibleName(pButton, sLabel);
	return iRet == XUI_OK ? xuiWidgetSetTooltipText(pButton, sLabel) : iRet;
}

static int __xuiFileDialogSetButtonIcon(xui_file_dialog pDialog, xui_widget pButton, const char* sAsset)
{
	xui_surface pAtlas;
	xui_rect_t tSrc;
	int iRet;

	if ( !__xuiFileDialogValid(pDialog) || pButton == NULL || sAsset == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = xuiBuiltinAssetGetAtlas(pDialog->pContext, &pAtlas);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	iRet = xuiBuiltinAssetGetRect(sAsset, &tSrc);
	if ( iRet != XUI_OK ) {
		return iRet;
	}
	iRet = xuiButtonSetIcon(pButton, pAtlas, tSrc);
	if ( iRet == XUI_OK ) iRet = xuiButtonSetIconLayout(pButton, XUI_BUTTON_ICON_LEFT, 16.0f, 0.0f);
	if ( iRet == XUI_OK ) iRet = xuiButtonSetIconColor(pButton, XUI_COLOR_WHITE);
	return iRet;
}

static xui_font __xuiFileDialogRowFont(xui_widget pWidget, xui_font pOverride)
{
	return pOverride != NULL ? pOverride : xuiGetDefaultFont(xuiWidgetGetContext(pWidget));
}

static int __xuiFileDialogDrawFileItem(xui_widget pWidget, int iIndex, xui_draw_context pDraw, xui_rect_t tRow, int iState, void* pUser)
{
	xui_file_dialog pDialog;
	xui_file_dialog_entry_t* pEntry;
	xui_proxy pProxy;
	xui_surface pAtlas;
	xui_rect_t tFill;
	xui_rect_t tIconSrc;
	xui_rect_t tIconDst;
	xui_rect_t tText;
	const char* sAsset;
	uint32_t iTextColor;
	uint32_t iRow, iHover, iSelected, iFocus, iDisabled, iSelectedText;
	int iRet;

	pDialog = (xui_file_dialog)pUser;
    if(!__xuiFileDialogValid(pDialog)){return XUI_OK;}
    xui_manager_scope_t managerCall={0};
    int admission=xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall);
    if(admission!=XUI_OK){return admission;}
	if ( !__xuiFileDialogValid(pDialog) || pWidget == NULL || pDraw == NULL || iIndex < 0 || iIndex >= pDialog->iEntryCount ) {
		XUI_FILE_DIALOG_EVENT_RETURN(0);
	}
	pEntry = &pDialog->arrEntries[iIndex];
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	if ( pProxy == NULL || pProxy->drawSurface == NULL || pProxy->drawText == NULL ||
	     pProxy->drawRectFill == NULL ) {
		XUI_FILE_DIALOG_EVENT_RETURN(0);
	}
	iRet = xuiBuiltinAssetGetAtlas(xuiWidgetGetContext(pWidget), &pAtlas);
	if ( iRet != XUI_OK || pAtlas == NULL ) {
		XUI_FILE_DIALOG_EVENT_RETURN(0);
	}
	sAsset = __xuiFileDialogIconAsset(pEntry);
	iRet = xuiBuiltinAssetGetRect(sAsset, &tIconSrc);
	if ( iRet != XUI_OK ) {
		XUI_FILE_DIALOG_EVENT_RETURN(0);
	}
	(void)xuiListViewGetColors(pWidget, NULL, NULL, &iFocus, &iRow, &iHover, &iSelected, &iTextColor, &iDisabled);
	iSelectedText = iTextColor == pDialog->arrListBase[6] ? XUI_COLOR_WHITE : iTextColor;
	iFocus = __xuiFileDialogRowColor(pDialog, 2, iFocus, "listview.focus.color", "file_dialog.focus.color", "file_dialog.theme.focus");
	iRow = __xuiFileDialogRowColor(pDialog, 3, iRow, "listview.row.color", "file_dialog.row.color", NULL);
	iHover = __xuiFileDialogRowColor(pDialog, 4, iHover, "listview.row.hover_color", "file_dialog.row.hover_color", "file_dialog.theme.hover");
	iSelected = __xuiFileDialogRowColor(pDialog, 5, iSelected, "listview.row.selected_color", "file_dialog.row.selected_color", "file_dialog.theme.selected");
	iTextColor = __xuiFileDialogRowColor(pDialog, 6, iTextColor, "listview.text.color", "file_dialog.text.color", "file_dialog.theme.text");
	iDisabled = __xuiFileDialogRowColor(pDialog, 7, iDisabled, "listview.text.disabled_color", "file_dialog.text.disabled_color", "file_dialog.theme.disabled");
	iSelectedText = __xuiFileDialogStyleColor(pWidget, "listview.text.selected_color", iSelectedText);
	iSelectedText = __xuiFileDialogStyleColor(pWidget, "file_dialog.text.selected_color", iSelectedText);
	if ( (iRow & 0xffu) != 0u ) {
		iRet = pProxy->drawRectFill(pProxy, pDraw, tRow, iRow);
		if ( iRet != XUI_OK ) XUI_FILE_DIALOG_EVENT_RETURN(iRet);
	}
	if ( (iState & XUI_LIST_ITEM_SELECTED) != 0 ) {
		tFill = xuiInternalSnapRect((xui_rect_t){tRow.fX + 3.0f, tRow.fY + 2.0f, __xuiFileDialogMaxFloat(1.0f, tRow.fW - 6.0f), __xuiFileDialogMaxFloat(1.0f, tRow.fH - 4.0f)});
		iRet = pProxy->drawRectFill(pProxy, pDraw, tFill, iSelected);
		if ( iRet != XUI_OK ) XUI_FILE_DIALOG_EVENT_RETURN(iRet);
	} else if ( (iState & XUI_LIST_ITEM_HOVER) != 0 ) {
		tFill = xuiInternalSnapRect((xui_rect_t){tRow.fX + 3.0f, tRow.fY + 2.0f, __xuiFileDialogMaxFloat(1.0f, tRow.fW - 6.0f), __xuiFileDialogMaxFloat(1.0f, tRow.fH - 4.0f)});
		iRet = pProxy->drawRectFill(pProxy, pDraw, tFill, iHover);
		if ( iRet != XUI_OK ) XUI_FILE_DIALOG_EVENT_RETURN(iRet);
	}
	if ( ((iState & XUI_LIST_ITEM_FOCUS) != 0) &&
	     (xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget) &&
	     ((iState & XUI_LIST_ITEM_DISABLED) == 0) &&
	     (pProxy->drawRectStroke != NULL) ) {
		tFill = xuiInternalSnapRect((xui_rect_t){tRow.fX + 3.0f, tRow.fY + 2.0f, __xuiFileDialogMaxFloat(1.0f, tRow.fW - 6.0f), __xuiFileDialogMaxFloat(1.0f, tRow.fH - 4.0f)});
		iRet = pProxy->drawRectStroke(pProxy, pDraw, tFill, 1.0f, iFocus);
		if ( iRet != XUI_OK ) XUI_FILE_DIALOG_EVENT_RETURN(iRet);
	}
	tIconDst = __xuiFileDialogItemIconRect(tRow, tRow.fX + 8.0f);
	if ( tIconDst.fW > 0.0f ) {
		iRet = pProxy->drawSurface(pProxy, pDraw, pAtlas, tIconSrc, tIconDst,
			__xuiFileDialogStyleColor(pWidget, "file_dialog.icon.color", XUI_COLOR_WHITE), 0);
		if ( iRet != XUI_OK ) XUI_FILE_DIALOG_EVENT_RETURN(iRet);
	}
	if ( (iState & XUI_LIST_ITEM_SELECTED) != 0 ) {
		iTextColor = iSelectedText;
	}
	if ( (iState & XUI_LIST_ITEM_DISABLED) != 0 ) iTextColor = iDisabled;
	xui_font pFont = __xuiFileDialogRowFont(pWidget, xuiListViewGetFont(pWidget));
	if ( pFont != NULL ) {
		tText = xuiInternalSnapRect((xui_rect_t){tRow.fX + 30.0f, tRow.fY, __xuiFileDialogMaxFloat(1.0f, tRow.fW - 38.0f), tRow.fH});
		iRet = pProxy->drawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=pEntry->sName != NULL ? pEntry->sName : "", .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tText, iTextColor, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
		if ( iRet != XUI_OK ) XUI_FILE_DIALOG_EVENT_RETURN(iRet);
	}
	XUI_FILE_DIALOG_EVENT_RETURN(1);
}

static void __xuiFileDialogEntryFree(xui_file_dialog_entry_t* pEntry)
{
	if ( pEntry == NULL ) {
		return;
	}
	if ( pEntry->sName != NULL ) {
		xrtFree(pEntry->sName);
	}
	if ( pEntry->sPath != NULL ) {
		xrtFree(pEntry->sPath);
	}
	memset(pEntry, 0, sizeof(*pEntry));
}

static void __xuiFileDialogClearEntries(xui_file_dialog pDialog)
{
	int i;

	if ( pDialog == NULL ) {
		return;
	}
	for ( i = 0; i < pDialog->iEntryCount; i++ ) {
		__xuiFileDialogEntryFree(&pDialog->arrEntries[i]);
	}
	pDialog->iEntryCount = 0;
	pDialog->iSelectedEntry = -1;
}

static void __xuiFileDialogReleaseEntryStorage(xui_file_dialog pDialog)
{
	if ( pDialog == NULL ) return;
	__xuiFileDialogClearEntries(pDialog);
	if ( pDialog->arrEntries != NULL ) xrtFree(pDialog->arrEntries);
	pDialog->arrEntries = NULL;
	pDialog->iEntryCapacity = 0;
}

static void __xuiFileDialogFreeRootItems(xui_file_dialog_roots_t* pRoots)
{
	int i;

	if ( pRoots == NULL ) {
		return;
	}
	for ( i = 0; i < pRoots->iRootCount; i++ ) {
		if ( pRoots->arrRoots[i].sName != NULL ) xrtFree(pRoots->arrRoots[i].sName);
		if ( pRoots->arrRoots[i].sPath != NULL ) xrtFree(pRoots->arrRoots[i].sPath);
	}
	if ( pRoots->arrRoots != NULL ) xrtFree(pRoots->arrRoots);
	pRoots->arrRoots = NULL;
	pRoots->iRootCount = 0;
	pRoots->iRootCapacity = 0;
}

static void __xuiFileDialogFreeFilters(xui_file_dialog pDialog)
{
	int i;

	if ( pDialog == NULL ) {
		return;
	}
	for ( i = 0; i < pDialog->iFilterCount; i++ ) {
		if ( pDialog->arrFilterNames != NULL && pDialog->arrFilterNames[i] != NULL ) {
			xrtFree(pDialog->arrFilterNames[i]);
		}
		if ( pDialog->arrFilterPatterns != NULL && pDialog->arrFilterPatterns[i] != NULL ) {
			xrtFree(pDialog->arrFilterPatterns[i]);
		}
	}
	if ( pDialog->arrFilterNames != NULL ) xrtFree(pDialog->arrFilterNames);
	if ( pDialog->arrFilterPatterns != NULL ) xrtFree(pDialog->arrFilterPatterns);
	pDialog->arrFilterNames = NULL;
	pDialog->arrFilterPatterns = NULL;
	pDialog->iFilterCount = 0;
	pDialog->iFilterCapacity = 0;
	pDialog->iSelectedFilter = -1;
}

static int __xuiFileDialogEnsureFilterCapacity(xui_file_dialog pDialog, int iNeed)
{
	char** arrNames;
	char** arrPatterns;
	int iNewCapacity;
	int iRet;

	if ( pDialog == NULL || iNeed < 0 ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( iNeed <= pDialog->iFilterCapacity ) {
		return XUI_OK;
	}
	iRet = __xuiFileDialogGrowCapacity(pDialog->iFilterCapacity, iNeed,
		XUI_FILE_DIALOG_FILTER_GROW, sizeof(char*), &iNewCapacity);
	if ( iRet != XUI_OK ) return iRet;
	arrNames = (char**)xrtRealloc(pDialog->arrFilterNames, sizeof(char*) * (size_t)iNewCapacity);
	if ( arrNames == NULL ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	pDialog->arrFilterNames = arrNames;
	arrPatterns = (char**)xrtRealloc(pDialog->arrFilterPatterns, sizeof(char*) * (size_t)iNewCapacity);
	if ( arrPatterns == NULL ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	pDialog->arrFilterPatterns = arrPatterns;
	memset(pDialog->arrFilterNames + pDialog->iFilterCapacity, 0, sizeof(char*) * (size_t)(iNewCapacity - pDialog->iFilterCapacity));
	memset(pDialog->arrFilterPatterns + pDialog->iFilterCapacity, 0, sizeof(char*) * (size_t)(iNewCapacity - pDialog->iFilterCapacity));
	pDialog->iFilterCapacity = iNewCapacity;
	return XUI_OK;
}

static int __xuiFileDialogAddFilterRange(xui_file_dialog pDialog, const char* sName, size_t iNameLen, const char* sPattern, size_t iPatternLen)
{
	char* sNewName;
	char* sNewPattern;
	int iRet;

	if ( pDialog == NULL || sPattern == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	__xuiFileDialogTrimSpan(&sName, &iNameLen);
	__xuiFileDialogTrimSpan(&sPattern, &iPatternLen);
	if ( iPatternLen == 0u ) {
		return XUI_OK;
	}
	if ( sName == NULL || iNameLen == 0u ) {
		sName = sPattern;
		iNameLen = iPatternLen;
	}
	iRet = __xuiFileDialogEnsureFilterCapacity(pDialog, pDialog->iFilterCount + 1);
	if ( iRet != XUI_OK ) return iRet;
	sNewName = __xuiFileDialogDupRange(sName, iNameLen);
	sNewPattern = __xuiFileDialogDupRange(sPattern, iPatternLen);
	if ( sNewName == NULL || sNewPattern == NULL ) {
		if ( sNewName != NULL ) xrtFree(sNewName);
		if ( sNewPattern != NULL ) xrtFree(sNewPattern);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	pDialog->arrFilterNames[pDialog->iFilterCount] = sNewName;
	pDialog->arrFilterPatterns[pDialog->iFilterCount] = sNewPattern;
	pDialog->iFilterCount++;
	return XUI_OK;
}

static int __xuiFileDialogAddFilter(xui_file_dialog pDialog, const char* sName, const char* sPattern)
{
	return __xuiFileDialogAddFilterRange(pDialog, sName, sName != NULL ? strlen(sName) : 0u, sPattern, sPattern != NULL ? strlen(sPattern) : 0u);
}

static int __xuiFileDialogParsePipeFilters(xui_file_dialog pDialog, const char* sSpec)
{
	const char* p;
	const char* sName;
	const char* sPattern;
	size_t iNameLen;
	size_t iPatternLen;
	int iRet;

	p = sSpec;
	while ( p != NULL && *p != 0 ) {
		sName = p;
		while ( *p != 0 && *p != '|' ) p++;
		iNameLen = (size_t)(p - sName);
		if ( *p != '|' ) break;
		p++;
		sPattern = p;
		while ( *p != 0 && *p != '|' ) p++;
		iPatternLen = (size_t)(p - sPattern);
		iRet = __xuiFileDialogAddFilterRange(pDialog, sName, iNameLen, sPattern, iPatternLen);
		if ( iRet != XUI_OK ) return iRet;
		if ( *p == '|' ) p++;
	}
	return XUI_OK;
}

static int __xuiFileDialogSetFilters(xui_file_dialog pDialog, const char* sSpec)
{
	xui_file_dialog_t tFilters;
	int iRet;

	if ( !__xuiFileDialogValid(pDialog) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	memset(&tFilters, 0, sizeof(tFilters));
	tFilters.iMagic = XUI_FILE_DIALOG_MAGIC;
	tFilters.iSelectedFilter = -1;
	if ( sSpec != NULL && sSpec[0] != 0 ) {
		iRet = __xuiFileDialogParsePipeFilters(&tFilters, sSpec);
		if ( iRet != XUI_OK ) goto cleanup;
	}
	if ( tFilters.iFilterCount == 0 ) {
		iRet = __xuiFileDialogAddFilter(&tFilters, "All Files (*.*)", "*.*");
		if ( iRet != XUI_OK ) goto cleanup;
	}
	tFilters.iSelectedFilter = 0;
	iRet = __xuiFileDialogSetString(&tFilters.sFilter, tFilters.arrFilterPatterns[0]);
	if ( iRet != XUI_OK ) goto cleanup;
	__xuiFileDialogFreeFilters(pDialog);
	if ( pDialog->sFilter != NULL ) xrtFree(pDialog->sFilter);
	pDialog->arrFilterNames = tFilters.arrFilterNames;
	pDialog->arrFilterPatterns = tFilters.arrFilterPatterns;
	pDialog->iFilterCount = tFilters.iFilterCount;
	pDialog->iFilterCapacity = tFilters.iFilterCapacity;
	pDialog->iSelectedFilter = tFilters.iSelectedFilter;
	pDialog->sFilter = tFilters.sFilter;
	tFilters.arrFilterNames = NULL;
	tFilters.arrFilterPatterns = NULL;
	tFilters.iFilterCount = 0;
	tFilters.iFilterCapacity = 0;
	tFilters.sFilter = NULL;
	return XUI_OK;

cleanup:
	__xuiFileDialogFreeFilters(&tFilters);
	if ( tFilters.sFilter != NULL ) xrtFree(tFilters.sFilter);
	return iRet;
}

static int __xuiFileDialogEnsureEntryCapacity(xui_file_dialog pDialog, int iNeed)
{
	xui_file_dialog_entry_t* pEntries;
	int iNewCapacity;
	int iRet;

	if ( pDialog == NULL || iNeed < 0 ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( iNeed <= pDialog->iEntryCapacity ) {
		return XUI_OK;
	}
	iRet = __xuiFileDialogGrowCapacity(pDialog->iEntryCapacity, iNeed,
		XUI_FILE_DIALOG_ENTRY_GROW, sizeof(*pEntries), &iNewCapacity);
	if ( iRet != XUI_OK ) return iRet;
	pEntries = (xui_file_dialog_entry_t*)xrtRealloc(pDialog->arrEntries, sizeof(xui_file_dialog_entry_t) * (size_t)iNewCapacity);
	if ( pEntries == NULL ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	pDialog->arrEntries = pEntries;
	memset(pDialog->arrEntries + pDialog->iEntryCapacity, 0, sizeof(xui_file_dialog_entry_t) * (size_t)(iNewCapacity - pDialog->iEntryCapacity));
	pDialog->iEntryCapacity = iNewCapacity;
	return XUI_OK;
}

static int __xuiFileDialogFilterMatch(xui_file_dialog pDialog, const char* sName)
{
	const char* sFilter;
	const char* p;
	size_t iTokenLen;

	if ( pDialog == NULL || sName == NULL ) {
		return 0;
	}
	sFilter = pDialog->sFilter;
	if ( sFilter == NULL || sFilter[0] == 0 || strcmp(sFilter, "*") == 0 || strcmp(sFilter, "*.*") == 0 ) {
		return 1;
	}
	p = sFilter;
	while ( *p != 0 ) {
		const char* sStart;
		while ( (*p == ';') || (*p == ',') || isspace((unsigned char)*p) ) p++;
		sStart = p;
		while ( (*p != 0) && (*p != ';') && (*p != ',') && !isspace((unsigned char)*p) ) p++;
		iTokenLen = (size_t)(p - sStart);
		if ( iTokenLen == 0u ) {
			continue;
		}
		if ( (iTokenLen == 1u && sStart[0] == '*') ||
		     (iTokenLen == 3u && sStart[0] == '*' && sStart[1] == '.' && sStart[2] == '*') ) {
			return 1;
		}
		if ( xrtStrGlob(xuiXrtText(sName, 0u), xuiXrtText(sStart, iTokenLen), XSTR_GLOB_CASE_ASCII) ) {
			return 1;
		}
	}
	return 0;
}

static bool __xuiFileDialogIncludesEntry(xui_file_dialog pDialog, const char* sName, int bDir)
{
	return bDir || (pDialog->iMode != XUI_FILE_DIALOG_MODE_SELECT_FOLDER && __xuiFileDialogFilterMatch(pDialog, sName));
}

/* On success the entry owns sPath; on failure it stays with the caller. */
static int __xuiFileDialogAppendEntry(xui_file_dialog pDialog, const char* sName, char* sPath, int bDir)
{
	xui_file_dialog_entry_t* pEntry;
	int iRet = __xuiFileDialogEnsureEntryCapacity(pDialog, pDialog->iEntryCount + 1);
	if ( iRet != XUI_OK ) return iRet;
	pEntry = &pDialog->arrEntries[pDialog->iEntryCount];
	pEntry->sName = xrtStrDup(sName);
	if ( pEntry->sName == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	pEntry->sPath = sPath;
	pEntry->bDir = bDir ? 1 : 0;
	pDialog->iEntryCount++;
	return XUI_OK;
}

static int __xuiFileDialogEntryCompare(const void* pLeft, const void* pRight)
{
	const xui_file_dialog_entry_t* pA = (const xui_file_dialog_entry_t*)pLeft;
	const xui_file_dialog_entry_t* pB = (const xui_file_dialog_entry_t*)pRight;
	int iCompare;

	if ( pA->bDir != pB->bDir ) return pA->bDir ? -1 : 1;
	iCompare = xrtStrCaseCompare(xuiXrtText(pA->sName, 0u), xuiXrtText(pB->sName, 0u));
	if ( iCompare != 0 ) return iCompare;
	return strcmp(pA->sName, pB->sName);
}

static int __xuiFileDialogSortEntries(xui_file_dialog pDialog)
{
	if ( pDialog == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pDialog->iEntryCount > 1 ) {
		qsort(pDialog->arrEntries, (size_t)pDialog->iEntryCount,
			sizeof(*pDialog->arrEntries), __xuiFileDialogEntryCompare);
	}
	return XUI_OK;
}

static void __xuiFileDialogSetPathFailure(int* piPathFailure, int iRet)
{
	if ( piPathFailure != NULL && (iRet == XUI_ERROR_FILE_NOT_FOUND ||
	     (iRet == XUI_ERROR_BACKEND_FAILED && !xrtErrorIs(xrtGetError(), XERR_MEMORY))) )
		*piPathFailure = iRet;
}

static int __xuiFileDialogReadDirectoryIdentity(const char* sDir, xfileinfo* pInfo)
{
	if ( !xrtPathStat(sDir, true, pInfo) ) {
		if ( xrtErrorIs(xrtGetError(), XERR_MEMORY) ) return XUI_ERROR_OUT_OF_MEMORY;
		/* Keep the previous existence check's quiet result for an unavailable path. */
		xrtClearError();
		return XUI_ERROR_FILE_NOT_FOUND;
	}
	return pInfo->Type == XFILE_TYPE_DIRECTORY ? XUI_OK : XUI_ERROR_FILE_NOT_FOUND;
}

static bool __xuiFileDialogListingCurrent(xui_file_dialog pDialog, uint64_t iRevision)
{
	return pDialog->iSubmitRevision == iRevision && __xuiFileDialogValid(pDialog) &&
		!xuiInternalContextDestroyPending(pDialog->pContext);
}

static int __xuiFileDialogListingResult(int iRet)
{
	return iRet == XUI_FILE_DIALOG_LIST_SUPERSEDED ? XUI_OK : iRet;
}

static int __xuiFileDialogEndListingScope(xui_manager_scope_t* pScope, int iRet)
{
	int iStatus = xuiInternalManagerScopeEnd(pScope, __xuiFileDialogListingResult(iRet));
	return iStatus == XUI_OK ? iRet : iStatus;
}

static int __xuiFileDialogBuildEntries(xui_file_dialog pDialog, const char* sDir,
	uint64_t iRevision, xui_file_dialog pEntries)
{
	xdir tDir;
	xdirentry tEntry;
	xdirnext iNext;
	xfileinfo tInfo;
	char* sPath;
	size_t i;
	int bDir;
	int iRet;

	if ( !__xuiFileDialogValid(pDialog) || sDir == NULL || pEntries == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = XUI_OK;
	memset(pEntries, 0, sizeof(*pEntries));
	pEntries->iMode = pDialog->iMode;
	pEntries->sFilter = pDialog->sFilter;
	pEntries->iSelectedEntry = -1;
	if ( sDir[0] == 0 ) {
		for ( i = 0; i < (size_t)pDialog->tRoots.iRootCount; ++i ) {
			xui_file_dialog_root_t* pRoot = &pDialog->tRoots.arrRoots[i];
			if ( pRoot->bShowInRoot && pRoot->sPath[0] != 0 ) {
				sPath = xrtStrDup(pRoot->sPath);
				if ( sPath == NULL ) {
					iRet = XUI_ERROR_OUT_OF_MEMORY;
					goto cleanup;
				}
				iRet = __xuiFileDialogAppendEntry(pEntries, pRoot->sName, sPath, 1);
				if ( iRet != XUI_OK ) {
					xrtFree(sPath);
					goto cleanup;
				}
			}
		}
	} else {
		xfileinfo tBefore, tAfter;
		iRet = __xuiFileDialogReadDirectoryIdentity(sDir, &tBefore);
		if ( !__xuiFileDialogListingCurrent(pDialog, iRevision) ) goto superseded;
		if ( iRet != XUI_OK ) return iRet;
		tDir = xrtDirOpen(sDir, 0u);
		if ( !__xuiFileDialogListingCurrent(pDialog, iRevision) ) {
			if ( tDir != NULL ) (void)xrtDirClose(tDir);
			goto superseded;
		}
		if ( tDir == NULL ) return XUI_ERROR_BACKEND_FAILED;
		for (;;) {
			iNext = xrtDirNext(tDir, &tEntry);
			/* A native call can re-enter and retire the borrowed filter or rows. */
			if ( !__xuiFileDialogListingCurrent(pDialog, iRevision) || iNext != XDIR_NEXT_ITEM ) break;
			const bool bNeedsStat = tEntry.Info.Type == XFILE_TYPE_NONE || tEntry.Info.Type == XFILE_TYPE_LINK;
			bDir = tEntry.Info.Type == XFILE_TYPE_DIRECTORY;
			if ( !bNeedsStat && !__xuiFileDialogIncludesEntry(pEntries, tEntry.Name.Data, bDir) ) continue;
			sPath = xrtDirEntryPath(tDir, &tEntry);
			if ( sPath == NULL ) {
				iRet = XUI_ERROR_OUT_OF_MEMORY;
				break;
			}
			if ( bNeedsStat ) {
				bool bStat = xrtPathStat(sPath, true, &tInfo);
				if ( !__xuiFileDialogListingCurrent(pDialog, iRevision) ) {
					xrtFree(sPath);
					break;
				}
				if ( bStat ) {
					bDir = tInfo.Type == XFILE_TYPE_DIRECTORY;
				} else {
					xrtClearError();
				}
				if ( !__xuiFileDialogIncludesEntry(pEntries, tEntry.Name.Data, bDir) ) {
					xrtFree(sPath);
					continue;
				}
			}
			iRet = __xuiFileDialogAppendEntry(pEntries, tEntry.Name.Data, sPath, bDir);
			if ( iRet != XUI_OK ) {
				xrtFree(sPath);
				break;
			}
		}
		if ( iNext == XDIR_NEXT_ERROR && iRet == XUI_OK ) iRet = XUI_ERROR_BACKEND_FAILED;
		if ( !xrtDirClose(tDir) && iRet == XUI_OK ) iRet = XUI_ERROR_BACKEND_FAILED;
		if ( !__xuiFileDialogListingCurrent(pDialog, iRevision) ) goto superseded;
		/* An open iterator can reach EOF after its directory is renamed or replaced. */
		if ( iRet == XUI_OK ) iRet = __xuiFileDialogReadDirectoryIdentity(sDir, &tAfter);
		if ( !__xuiFileDialogListingCurrent(pDialog, iRevision) ) goto superseded;
		if ( iRet == XUI_OK && (tBefore.Available & tAfter.Available & XFILE_INFO_IDENTITY) != 0u &&
		     (tBefore.Device != tAfter.Device || tBefore.Identity != tAfter.Identity) ) {
			iRet = XUI_ERROR_BACKEND_FAILED;
		}
		if ( iRet != XUI_OK ) goto cleanup;
	}
	iRet = __xuiFileDialogSortEntries(pEntries);
	if ( iRet != XUI_OK ) goto cleanup;
	return XUI_OK;

superseded:
	xrtClearError();
	iRet = XUI_FILE_DIALOG_LIST_SUPERSEDED;
cleanup:
	__xuiFileDialogReleaseEntryStorage(pEntries);
	return iRet;
}

static const char* __xuiFileDialogEntryText(xui_widget pWidget, int iIndex, void* pUser)
{
	xui_file_dialog pDialog = (xui_file_dialog)pUser;
	(void)pWidget;
	if ( !__xuiFileDialogValid(pDialog) || iIndex < 0 || iIndex >= pDialog->iEntryCount ) return "";
	return pDialog->arrEntries[iIndex].sName != NULL ? pDialog->arrEntries[iIndex].sName : "";
}

static xui_pointer_press_state_t* __xuiFileDialogLeftPress(xui_pointer_state_t* pState)
{
	/* Input stores presses in left, right, middle order. */
	return pState != NULL ? &pState->arrPresses[0] : NULL;
}

static void __xuiFileDialogRetireRowClicks(xui_file_dialog pDialog)
{
	xui_widget pViewport = xuiListViewGetViewportWidget(pDialog->pFileList);
	if ( pViewport == NULL ) return;

	/* The viewport survives relisting, but its rows do not. A held press must
	 * not establish new click history when it is released over a new row. */
	for ( int i = 0; i < XUI_POINTER_MAX; ++i ) {
		xui_pointer_state_t* pState = &pDialog->pContext->arrPointerStates[i];
		if ( !pState->bAllocated ) continue;
		xui_pointer_press_state_t* pPress = __xuiFileDialogLeftPress(pState);
		if ( pPress->pLastClickWidget == pViewport ) pPress->pLastClickWidget = NULL;
		if ( pPress->pWidget == pViewport ) pPress->bCanceled = true;
	}
}

static int __xuiFileDialogReplaceEntries(xui_file_dialog pDialog, xui_file_dialog pEntries)
{
	int iRet;

	if ( !__xuiFileDialogValid(pDialog) || pEntries == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iRet = xuiInternalListViewSetVirtualItemsResetSelection(pDialog->pFileList, pEntries->iEntryCount,
		__xuiFileDialogEntryText, pDialog);
	if ( iRet != XUI_OK ) return iRet;
	__xuiFileDialogReleaseEntryStorage(pDialog);
	pDialog->arrEntries = pEntries->arrEntries;
	pDialog->iEntryCount = pEntries->iEntryCount;
	pDialog->iEntryCapacity = pEntries->iEntryCapacity;
	pDialog->iSelectedEntry = -1;
	++pDialog->iSubmitRevision;
	pEntries->arrEntries = NULL;
	pEntries->iEntryCount = 0;
	pEntries->iEntryCapacity = 0;
	__xuiFileDialogRetireRowClicks(pDialog);
	return XUI_OK;
}

static int __xuiFileDialogSetNameText(xui_file_dialog pDialog, const char* sText)
{
	int iRet;

	if ( !__xuiFileDialogValid(pDialog) || pDialog->pNameInput == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pDialog->bInternalNameChange = 1;
	iRet = xuiInputSetText(pDialog->pNameInput, sText != NULL ? sText : "");
	pDialog->bInternalNameChange = 0;
	return iRet;
}

static int __xuiFileDialogClearSelection(xui_file_dialog pDialog)
{
	if ( !__xuiFileDialogValid(pDialog) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pDialog->iSelectedEntry = -1;
	if ( pDialog->pFileList != NULL ) {
		return xuiListViewSetSelected(pDialog->pFileList, -1);
	}
	return XUI_OK;
}

static int __xuiFileDialogSetSelectedName(xui_file_dialog pDialog, int iIndex)
{
	if ( !__xuiFileDialogValid(pDialog) || iIndex < 0 || iIndex >= pDialog->iEntryCount ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pDialog->iMode == XUI_FILE_DIALOG_MODE_SAVE_FILE && pDialog->arrEntries[iIndex].bDir ) {
		return XUI_OK;
	}
	return __xuiFileDialogSetNameText(pDialog, pDialog->arrEntries[iIndex].sName);
}

static int __xuiFileDialogEnsureRootCapacity(xui_file_dialog_roots_t* pRoots, int iNeed)
{
	xui_file_dialog_root_t* arrRoots;
	int iCapacity;
	int iRet;

	if ( pRoots == NULL || iNeed < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iNeed <= pRoots->iRootCapacity ) return XUI_OK;
	iRet = __xuiFileDialogGrowCapacity(pRoots->iRootCapacity, iNeed,
		XUI_FILE_DIALOG_ROOT_GROW, sizeof(*arrRoots), &iCapacity);
	if ( iRet != XUI_OK ) return iRet;
	arrRoots = (xui_file_dialog_root_t*)xrtRealloc(pRoots->arrRoots,
		sizeof(*arrRoots) * (size_t)iCapacity);
	if ( arrRoots == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	pRoots->arrRoots = arrRoots;
	memset(pRoots->arrRoots + pRoots->iRootCapacity, 0,
		sizeof(*arrRoots) * (size_t)(iCapacity - pRoots->iRootCapacity));
	pRoots->iRootCapacity = iCapacity;
	return XUI_OK;
}

static int __xuiFileDialogAddRoot(xui_file_dialog_roots_t* pRoots, int iNodeId, int iParentId,
	const char* sName, const char* sPath, const char* sIconAsset, int bExpanded, int bShowInRoot)
{
	xui_file_dialog_root_t* pRoot;
	int iRet;

	if ( pRoots == NULL || iNodeId < 0 || sName == NULL || sIconAsset == NULL )
		return XUI_ERROR_INVALID_ARGUMENT;
	iRet = __xuiFileDialogEnsureRootCapacity(pRoots, pRoots->iRootCount + 1);
	if ( iRet != XUI_OK ) return iRet;
	pRoot = &pRoots->arrRoots[pRoots->iRootCount];
	memset(pRoot, 0, sizeof(*pRoot));
	pRoot->sName = xrtStrDup(sName);
	pRoot->sPath = xrtStrDup(sPath);
	if ( pRoot->sName == NULL || pRoot->sPath == NULL ) {
		if ( pRoot->sName != NULL ) xrtFree(pRoot->sName);
		if ( pRoot->sPath != NULL ) xrtFree(pRoot->sPath);
		memset(pRoot, 0, sizeof(*pRoot));
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	pRoot->iNodeId = iNodeId;
	pRoot->iParentId = iParentId;
	pRoot->sIconAsset = sIconAsset;
	pRoot->bExpanded = bExpanded ? 1 : 0;
	pRoot->bShowInRoot = bShowInRoot ? 1 : 0;
	pRoots->iRootCount++;
	return XUI_OK;
}

static xui_file_dialog_root_t* __xuiFileDialogFindRoot(xui_file_dialog pDialog, int iNodeId, int* pIndex)
{
	int i;
	if ( !__xuiFileDialogValid(pDialog) ) return NULL;
	for ( i = 0; i < pDialog->tRoots.iRootCount; ++i ) {
		if ( pDialog->tRoots.arrRoots[i].iNodeId == iNodeId ) {
			if ( pIndex != NULL ) *pIndex = i;
			return &pDialog->tRoots.arrRoots[i];
		}
	}
	return NULL;
}

static int __xuiFileDialogRootProc(str sPath, size_t iSize, int bDir, ptr pData, ptr Param)
{
	xui_file_dialog_roots_t* pRoots = (xui_file_dialog_roots_t*)Param;
	int iParentId;
	int iNodeId;

	(void)iSize;
	(void)bDir;
	(void)pData;
	if ( pRoots == NULL ) return TRUE;
#if defined(_WIN32)
	iParentId = XUI_FILE_DIALOG_ROOT_COMPUTER;
#else
	iParentId = -1;
#endif
	iNodeId = XUI_FILE_DIALOG_ROOT_DRIVE_FIRST + pRoots->iRootCount;
	return __xuiFileDialogAddRoot(pRoots, iNodeId, iParentId, (const char*)sPath,
		(const char*)sPath, XUI_FILE_DIALOG_ICON_DRIVE, 0, 1) != XUI_OK;
}

#if defined(_WIN32)
static char* __xuiFileDialogKnownFolder(const KNOWNFOLDERID* pId)
{
	PWSTR sWide = NULL;
	char* sPath = NULL;
	if ( pId != NULL && SUCCEEDED(SHGetKnownFolderPath(pId, KF_FLAG_DEFAULT, NULL, &sWide)) && sWide != NULL ) {
		sPath = xrtUtf16To8((const uint16*)sWide, NULL);
	}
	if ( sWide != NULL ) CoTaskMemFree(sWide);
	return sPath;
}

static char* __xuiFileDialogKnownFolderOrFallback(const KNOWNFOLDERID* pId,
	const char* sProfile, const char* sFallback)
{
	char* sPath = __xuiFileDialogKnownFolder(pId);
	if ( sPath == NULL && sProfile != NULL && sFallback != NULL )
		sPath = xrtPathJoin(sProfile, sFallback);
	return sPath;
}
#endif

static int __xuiFileDialogRootsUnchanged(xui_file_dialog pDialog, const xui_file_dialog_roots_t* pRoots)
{
	if ( pRoots->iRootCount != pDialog->tRoots.iRootCount ||
	     pRoots->iRootCount != xuiTreeViewGetNodeCount(pDialog->pRootList) ) return 0;
	for ( int i = 0; i < pRoots->iRootCount; ++i ) {
		const xui_file_dialog_root_t* pNew = &pRoots->arrRoots[i];
		const xui_file_dialog_root_t* pOld = &pDialog->tRoots.arrRoots[i];
		const xui_tree_view_node_t* pNode = xuiTreeViewGetNode(pDialog->pRootList, i);
		if ( pNode == NULL || pNode->iId != pNew->iNodeId || pNode->iParent != pNew->iParentId ||
		     strcmp(pNode->sText, pNew->sName) != 0 || strcmp(pOld->sPath, pNew->sPath) != 0 ) return 0;
	}
	return 1;
}

static int __xuiFileDialogBuildRoots(xui_file_dialog pDialog, int* pbChanged)
{
	xui_file_dialog_roots_t tRootsStore;
	xui_file_dialog_roots_t* pRoots;
	xdirroots tRoots;
	size_t i;
	int iRet = XUI_OK;

	if ( pbChanged != NULL ) *pbChanged = 0;
	if ( !__xuiFileDialogValid(pDialog) ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(&tRootsStore, 0, sizeof(tRootsStore));
	pRoots = &tRootsStore;
#if defined(_WIN32)
	{
		static const struct {
			int iNodeId;
			int iTranslation;
			const KNOWNFOLDERID* pFolderId;
			const char* sFallback;
			const char* sIcon;
		} arrKnown[] = {
			{XUI_FILE_DIALOG_ROOT_DOCUMENTS, XUI_TR_FILE_DOCUMENTS, &FOLDERID_Documents, "Documents", XUI_FILE_DIALOG_ICON_DOCUMENTS},
			{XUI_FILE_DIALOG_ROOT_PICTURES, XUI_TR_FILE_PICTURES, &FOLDERID_Pictures, "Pictures", XUI_FILE_DIALOG_ICON_PICTURES},
			{XUI_FILE_DIALOG_ROOT_MUSIC, XUI_TR_FILE_MUSIC, &FOLDERID_Music, "Music", XUI_FILE_DIALOG_ICON_MUSIC},
			{XUI_FILE_DIALOG_ROOT_VIDEOS, XUI_TR_FILE_VIDEOS, &FOLDERID_Videos, "Videos", XUI_FILE_DIALOG_ICON_VIDEOS},
			{XUI_FILE_DIALOG_ROOT_DOWNLOADS, XUI_TR_FILE_DOWNLOADS, &FOLDERID_Downloads, "Downloads", XUI_FILE_DIALOG_ICON_DOWNLOADS},
			{XUI_FILE_DIALOG_ROOT_DESKTOP, XUI_TR_FILE_DESKTOP, &FOLDERID_Desktop, "Desktop", XUI_FILE_DIALOG_ICON_DESKTOP}
		};
		char* sProfile = __xuiFileDialogKnownFolder(&FOLDERID_Profile);
		if ( sProfile == NULL ) sProfile = xrtPathHome();
		if ( sProfile != NULL ) {
			iRet = __xuiFileDialogAddRoot(pRoots, XUI_FILE_DIALOG_ROOT_USER, -1,
				xuiTranslate(pDialog->pContext, XUI_TR_FILE_USER), sProfile,
				XUI_FILE_DIALOG_ICON_USER, 1, 0);
			for ( i = 0; i < sizeof(arrKnown) / sizeof(arrKnown[0]) && iRet == XUI_OK; ++i ) {
				char* sPath = __xuiFileDialogKnownFolderOrFallback(arrKnown[i].pFolderId,
					sProfile, arrKnown[i].sFallback);
				if ( sPath != NULL ) {
					iRet = __xuiFileDialogAddRoot(pRoots, arrKnown[i].iNodeId,
						XUI_FILE_DIALOG_ROOT_USER,
						xuiTranslate(pDialog->pContext, arrKnown[i].iTranslation), sPath,
						arrKnown[i].sIcon, 0, 0);
					xrtFree(sPath);
				}
			}
			xrtFree(sProfile);
		}
		if ( iRet == XUI_OK ) {
			iRet = __xuiFileDialogAddRoot(pRoots, XUI_FILE_DIALOG_ROOT_COMPUTER, -1,
				xuiTranslate(pDialog->pContext, XUI_TR_FILE_THIS_PC), "",
				XUI_FILE_DIALOG_ICON_COMPUTER, 1, 0);
		}
	}
#endif
	memset(&tRoots, 0, sizeof(tRoots));
	if ( iRet == XUI_OK ) {
		if ( !xrtDirRoots(&tRoots) ) {
			iRet = xrtErrorIs(xrtGetError(), XERR_MEMORY) ?
				XUI_ERROR_OUT_OF_MEMORY : XUI_ERROR_BACKEND_FAILED;
		} else {
			for ( i = 0; i < tRoots.Count; ++i ) {
				if ( __xuiFileDialogRootProc(tRoots.Items[i], strlen(tRoots.Items[i]), TRUE,
					NULL, pRoots) ) {
					iRet = XUI_ERROR_OUT_OF_MEMORY;
					break;
				}
			}
			xrtDirRootsFree(&tRoots);
		}
	}
	/* Publishing identical nodes would reset TreeView selection, focus and scroll. */
	if ( iRet == XUI_OK && __xuiFileDialogRootsUnchanged(pDialog, pRoots) ) {
		__xuiFileDialogFreeRootItems(pRoots);
		return XUI_OK;
	}
	if ( iRet == XUI_OK && pDialog->pRootList != NULL ) {
        iRet=__xuiFileDialogSyncRootTree(pDialog,pRoots->arrRoots,pRoots->iRootCount);
	}
	if ( iRet == XUI_OK ) {
		if ( pbChanged != NULL ) *pbChanged = 1;
		__xuiFileDialogFreeRootItems(&pDialog->tRoots);
		pDialog->tRoots.arrRoots = pRoots->arrRoots;
		pDialog->tRoots.iRootCount = pRoots->iRootCount;
		pDialog->tRoots.iRootCapacity = pRoots->iRootCapacity;
		pRoots->arrRoots = NULL;
		pRoots->iRootCount = 0;
		pRoots->iRootCapacity = 0;
	}
	__xuiFileDialogFreeRootItems(pRoots);
	return iRet;
}

static int __xuiFileDialogSyncRootTree(xui_file_dialog pDialog,const xui_file_dialog_root_t* roots,int count)
{
	xui_tree_view_node_t* arrNodes;
	int iCount;
	int i;
	int iRet;

	if ( !__xuiFileDialogValid(pDialog) || pDialog->pRootList == NULL )
		return XUI_ERROR_INVALID_ARGUMENT;
	iCount = count;
	if ( iCount <= 0 ) return xuiTreeViewSetNodes(pDialog->pRootList, NULL, 0);
	if ( (size_t)iCount > SIZE_MAX / sizeof(*arrNodes) ) return XUI_ERROR_LIMIT_EXCEEDED;
	arrNodes = (xui_tree_view_node_t*)xrtCalloc((size_t)iCount, sizeof(*arrNodes));
	if ( arrNodes == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	for ( i = 0; i < iCount; ++i ) {
		const xui_file_dialog_root_t* pRoot = &roots[i];
		const xui_file_dialog_root_t* pOld = __xuiFileDialogFindRoot(pDialog, pRoot->iNodeId, NULL);
		const xui_tree_view_node_t* pNode = xuiTreeViewGetNodeById(pDialog->pRootList, pRoot->iNodeId);
		arrNodes[i].iId = pRoot->iNodeId;
		arrNodes[i].iParent = pRoot->iParentId;
		arrNodes[i].sText = pRoot->sName;
		arrNodes[i].bExpanded = pOld != NULL && pNode != NULL && strcmp(pOld->sPath, pRoot->sPath) == 0 ?
			pNode->bExpanded : pRoot->bExpanded;
		arrNodes[i].bEnabled = 1;
		arrNodes[i].bIconReserved = 1;
	}
	iRet = xuiTreeViewSetNodes(pDialog->pRootList, arrNodes, iCount);
	xrtFree(arrNodes);
	return iRet;
}

static int __xuiFileDialogSyncRootSelection(xui_file_dialog pDialog, bool bKeepFocus)
{
	int iSelected = -1;
	int i;
	if ( !__xuiFileDialogValid(pDialog) || pDialog->pRootList == NULL )
		return XUI_ERROR_INVALID_ARGUMENT;
	for ( i = 0; i < pDialog->tRoots.iRootCount; ++i ) {
		xui_file_dialog_root_t* pRoot = &pDialog->tRoots.arrRoots[i];
		if ( pRoot->sPath[0] != 0 && pDialog->sCurrentDir != NULL &&
			strcmp(pRoot->sPath, pDialog->sCurrentDir) == 0 ) {
			iSelected = pRoot->iNodeId;
			break;
		}
	}
	return bKeepFocus ? xuiInternalTreeViewSetSelectedPreserveFocus(pDialog->pRootList, iSelected) :
		xuiTreeViewSetSelected(pDialog->pRootList, iSelected);
}

static int __xuiFileDialogDrawRootItem(xui_widget pWidget, int iNodeId, int iVisible,
	const xui_tree_view_node_t* pNode, xui_draw_context pDraw, xui_rect_t tRow,
	int iState, void* pUser)
{
	xui_file_dialog pDialog = (xui_file_dialog)pUser;
    if(!__xuiFileDialogValid(pDialog)){return XUI_OK;}
    xui_manager_scope_t managerCall={0};
    int admission=xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall);
    if(admission!=XUI_OK){return admission;}
	xui_file_dialog_root_t* pRoot;
	xui_proxy pProxy;
	xui_surface pAtlas;
	xui_rect_t tFill, tExpander, tIcon, tIconSrc, tText;
	float fIndent = 18.0f, fPadding = 6.0f, fBorderWidth = 1.0f;
	float fSafePadding;
	float fTextX;
	uint32_t iFocus, iRow, iHover, iSelected, iText, iDisabled, iExpander;
	int iRet;

	(void)iVisible;
	if ( !__xuiFileDialogValid(pDialog) || pWidget == NULL || pNode == NULL || pDraw == NULL ) XUI_FILE_DIALOG_EVENT_RETURN(0);
	pRoot = __xuiFileDialogFindRoot(pDialog, iNodeId, NULL);
	if ( pRoot == NULL ) XUI_FILE_DIALOG_EVENT_RETURN(0);
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	if ( pProxy == NULL || pProxy->drawSurface == NULL || pProxy->drawText == NULL ||
		pProxy->drawRectFill == NULL ) XUI_FILE_DIALOG_EVENT_RETURN(0);
	if ( xuiBuiltinAssetGetAtlas(xuiWidgetGetContext(pWidget), &pAtlas) != XUI_OK ||
		xuiBuiltinAssetGetRect(pRoot->sIconAsset, &tIconSrc) != XUI_OK ) XUI_FILE_DIALOG_EVENT_RETURN(0);
	(void)xuiTreeViewGetMetrics(pWidget, NULL, &fIndent, &fPadding, &fBorderWidth);
	(void)xuiTreeViewGetColors(pWidget, NULL, NULL, &iFocus, &iRow, &iHover,
		&iSelected, &iText, &iDisabled);
	(void)xuiTreeViewGetDecorationColors(pWidget, &iExpander, NULL, NULL);
	iRow = __xuiFileDialogStyleColor(pWidget, "treeview.row.color", iRow);
	iHover = __xuiFileDialogStyleColor(pWidget, "treeview.row.hover_color", iHover);
	iSelected = __xuiFileDialogStyleColor(pWidget, "treeview.row.selected_color", iSelected);
	iFocus = __xuiFileDialogStyleColor(pWidget, "treeview.focus.color", iFocus);
	iText = __xuiFileDialogStyleColor(pWidget, "treeview.text.color", iText);
	iDisabled = __xuiFileDialogStyleColor(pWidget, "treeview.text.disabled_color", iDisabled);
	iExpander = __xuiFileDialogStyleColor(pWidget, "treeview.expander.color", iExpander);
	if ( (iRow & 0xffu) != 0u ) {
		iRet = pProxy->drawRectFill(pProxy, pDraw, tRow, iRow);
		if ( iRet != XUI_OK ) XUI_FILE_DIALOG_EVENT_RETURN(iRet);
	}
	if ( (iState & XUI_TREE_ITEM_SELECTED) != 0 ) {
		tFill = xuiInternalSnapRect((xui_rect_t){tRow.fX + 3.0f, tRow.fY + 2.0f,
			__xuiFileDialogMaxFloat(1.0f, tRow.fW - 6.0f),
			__xuiFileDialogMaxFloat(1.0f, tRow.fH - 4.0f)});
		iRet = pProxy->drawRectFill(pProxy, pDraw, tFill, iSelected);
		if ( iRet != XUI_OK ) XUI_FILE_DIALOG_EVENT_RETURN(iRet);
		iText = __xuiFileDialogStyleColor(pWidget, "treeview.text.selected_color", XUI_COLOR_WHITE);
	} else if ( (iState & XUI_TREE_ITEM_HOVER) != 0 ) {
		tFill = xuiInternalSnapRect((xui_rect_t){tRow.fX + 3.0f, tRow.fY + 2.0f,
			__xuiFileDialogMaxFloat(1.0f, tRow.fW - 6.0f),
			__xuiFileDialogMaxFloat(1.0f, tRow.fH - 4.0f)});
		iRet = pProxy->drawRectFill(pProxy, pDraw, tFill, iHover);
		if ( iRet != XUI_OK ) XUI_FILE_DIALOG_EVENT_RETURN(iRet);
	}
	if ( (iState & XUI_TREE_ITEM_FOCUS) != 0 &&
		xuiGetFocusWidget(xuiWidgetGetContext(pWidget)) == pWidget &&
		pProxy->drawRectStroke != NULL ) {
		tFill = xuiInternalSnapRect((xui_rect_t){tRow.fX + 3.0f, tRow.fY + 2.0f,
			__xuiFileDialogMaxFloat(1.0f, tRow.fW - 6.0f),
			__xuiFileDialogMaxFloat(1.0f, tRow.fH - 4.0f)});
		iRet = pProxy->drawRectStroke(pProxy, pDraw, tFill, 1.0f, iFocus);
		if ( iRet != XUI_OK ) XUI_FILE_DIALOG_EVENT_RETURN(iRet);
	}
	fSafePadding = __xuiFileDialogMaxFloat(fPadding, fBorderWidth + 2.0f);
	float fExpanderHeight = fminf(14.0f, tRow.fH);
	tExpander = xuiInternalSnapRect((xui_rect_t){tRow.fX + fSafePadding +
		(float)pNode->iDepth * fIndent, tRow.fY + (tRow.fH - fExpanderHeight) * 0.5f,
		14.0f, fExpanderHeight});
	if ( (iState & XUI_TREE_ITEM_HAS_CHILDREN) != 0 ) {
		iRet = xuiInternalDrawDisclosureChevron(pProxy, pDraw, tExpander,
			(iState & XUI_TREE_ITEM_EXPANDED) != 0, iExpander);
		if ( iRet != XUI_OK ) XUI_FILE_DIALOG_EVENT_RETURN(iRet);
	}
	tIcon = __xuiFileDialogItemIconRect(tRow, tExpander.fX + tExpander.fW + 4.0f);
	if ( tIcon.fW > 0.0f ) {
		iRet = pProxy->drawSurface(pProxy, pDraw, pAtlas, tIconSrc, tIcon, XUI_COLOR_WHITE, 0);
		if ( iRet != XUI_OK ) XUI_FILE_DIALOG_EVENT_RETURN(iRet);
	}
	xui_font pFont = __xuiFileDialogRowFont(pWidget, xuiTreeViewGetFont(pWidget));
	if ( pFont != NULL ) {
		if ( (iState & XUI_TREE_ITEM_DISABLED) != 0 ) iText = iDisabled;
		fTextX = tExpander.fX + tExpander.fW + 25.0f;
		tText = xuiInternalSnapRect((xui_rect_t){fTextX, tRow.fY,
			__xuiFileDialogMaxFloat(1.0f, tRow.fW - fTextX - fPadding), tRow.fH});
		iRet = pProxy->drawText(pProxy, pDraw,
			&(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont,
			.sText=pRoot->sName, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT},
			tText, iText, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
		if ( iRet != XUI_OK ) XUI_FILE_DIALOG_EVENT_RETURN(iRet);
	}
	XUI_FILE_DIALOG_EVENT_RETURN(1);
}

static int __xuiFileDialogPathBarRender(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_proxy pProxy;
	xui_rect_t tRect;
	int iRet;

	(void)iStateId;
	(void)pUser;
	if ( pWidget == NULL || pDraw == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	if ( pProxy == NULL ) {
		return XUI_ERROR_NOT_INITIALIZED;
	}
	tRect = xuiInternalSnapRect(xuiWidgetGetContentRect(pWidget));
	if ( pProxy->drawRectFill != NULL ) {
		iRet = pProxy->drawRectFill(pProxy, pDraw, tRect,
			__xuiFileDialogStyleColor(pWidget, "file_dialog.path.background.color",
				__xuiFileDialogStyleColor(pWidget, "file_dialog.theme.panel", XUI_COLOR_WHITE)));
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( pProxy->drawRectStroke != NULL ) {
		iRet = pProxy->drawRectStroke(pProxy, pDraw, tRect, 1.0f,
			__xuiFileDialogStyleColor(pWidget, "file_dialog.path.border.color",
				__xuiFileDialogStyleColor(pWidget, "file_dialog.theme.border", XUI_COLOR_RGBA(0, 0, 0, 255))));
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiFileDialogBreadcrumbHit(xui_widget pBreadcrumb, float fX, float fY)
{
	xui_rect_t tWorld;
	xui_rect_t tItem;
	float fLocalX;
	float fLocalY;
	int i;
	int iCount;

	if ( pBreadcrumb == NULL ) {
		return -1;
	}
	tWorld = xuiWidgetGetWorldRect(pBreadcrumb);
	fLocalX = fX - tWorld.fX;
	fLocalY = fY - tWorld.fY;
	iCount = xuiBreadcrumbGetItemCount(pBreadcrumb);
	for ( i = 0; i < iCount; i++ ) {
		tItem = xuiBreadcrumbGetItemRect(pBreadcrumb, i);
		if ( xuiBreadcrumbGetItemClickable(pBreadcrumb, i) &&
		     fLocalX >= tItem.fX && fLocalY >= tItem.fY &&
		     fLocalX < tItem.fX + tItem.fW && fLocalY < tItem.fY + tItem.fH ) {
			return i;
		}
	}
	return -1;
}

static int __xuiFileDialogSetPathEditMode(xui_file_dialog pDialog, int bEdit)
{
	int bNewEdit;
	int bOldEdit;
	int iRet;

	if ( !__xuiFileDialogValid(pDialog) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	bNewEdit = bEdit ? 1 : 0;
	bOldEdit = pDialog->bPathEditMode;
	if ( bNewEdit == bOldEdit ) return XUI_OK;
	pDialog->bPathEditMode = bNewEdit;
	iRet = XUI_OK;
	if ( pDialog->pPathInput != NULL ) {
		iRet = xuiWidgetSetVisible(pDialog->pPathInput, bNewEdit);
	}
	if ( iRet == XUI_OK && pDialog->pPathBreadcrumb != NULL ) {
		iRet = xuiWidgetSetVisible(pDialog->pPathBreadcrumb, !bNewEdit);
	}
	if ( iRet == XUI_OK ) {
		if ( bNewEdit ) {
			iRet = xuiInputSetText(pDialog->pPathInput,
				pDialog->sCurrentDir != NULL ? pDialog->sCurrentDir : "");
			if ( iRet == XUI_OK ) iRet = xuiInputSetError(pDialog->pPathInput, 0);
			if ( iRet == XUI_OK ) iRet = xuiSetFocusWidget(pDialog->pContext, pDialog->pPathInput);
		} else if ( !pDialog->bPathApplying &&
			xuiGetFocusWidget(pDialog->pContext) == pDialog->pPathInput ) {
			iRet = xuiSetFocusWidget(pDialog->pContext, NULL);
		}
	}
	if ( iRet == XUI_OK && pDialog->pPathBar != NULL ) {
		iRet = xuiWidgetInvalidate(pDialog->pPathBar,
			XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	if ( iRet != XUI_OK ) {
		pDialog->bPathEditMode = bOldEdit;
		if ( pDialog->pPathInput != NULL ) (void)xuiWidgetSetVisible(pDialog->pPathInput, bOldEdit);
		if ( pDialog->pPathBreadcrumb != NULL ) (void)xuiWidgetSetVisible(pDialog->pPathBreadcrumb, !bOldEdit);
		if ( pDialog->pPathBar != NULL ) {
			(void)xuiWidgetInvalidate(pDialog->pPathBar,
				XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		}
	}
	return iRet;
}

static int __xuiFileDialogResetTransientState(xui_file_dialog pDialog)
{
	int iRet;

	if ( !__xuiFileDialogValid(pDialog) ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = __xuiFileDialogSetPathEditMode(pDialog, 0);
	if ( iRet == XUI_OK && pDialog->pPathInput != NULL ) {
		iRet = xuiInputSetError(pDialog->pPathInput, 0);
	}
	if ( iRet == XUI_OK && pDialog->pNameInput != NULL ) {
		iRet = xuiInputSetError(pDialog->pNameInput, 0);
	}
	if ( iRet == XUI_OK && pDialog->pPathTip != NULL ) {
		iRet = xuiMsgTipClose(pDialog->pPathTip);
	}
	return iRet;
}

static void __xuiFileDialogFormatNavigationTip(xui_file_dialog pDialog, const char* sPath, int bUnreadable,
	char* sMessage, size_t iCapacity)
{
	static const char* const arrUnreadable[XUI_LANGUAGE_COUNT] = {
		[XUI_LANGUAGE_EN] = "Cannot open folder: %s",
		[XUI_LANGUAGE_ZH] = "\xE6\x97\xA0\xE6\xB3\x95\xE6\x89\x93\xE5\xBC\x80\xE6\x96\x87\xE4\xBB\xB6\xE5\xA4\xB9\xEF\xBC\x9A%s",
		[XUI_LANGUAGE_RU] = "\xD0\x9D\xD0\xB5 \xD1\x83\xD0\xB4\xD0\xB0\xD0\xBB\xD0\xBE\xD1\x81\xD1\x8C \xD0\xBE\xD1\x82\xD0\xBA\xD1\x80\xD1\x8B\xD1\x82\xD1\x8C \xD0\xBF\xD0\xB0\xD0\xBF\xD0\xBA\xD1\x83: %s",
		[XUI_LANGUAGE_JA] = "\xE3\x83\x95\xE3\x82\xA9\xE3\x83\xAB\xE3\x83\x80\xE3\x83\xBC\xE3\x82\x92\xE9\x96\x8B\xE3\x81\x91\xE3\x81\xBE\xE3\x81\x9B\xE3\x82\x93: %s",
		[XUI_LANGUAGE_FR] = "Impossible d'ouvrir le dossier : %s",
		[XUI_LANGUAGE_ES] = "No se puede abrir la carpeta: %s"
	};
	const char* sFormat;

	if ( bUnreadable ) {
		int iLanguage = xuiGetLanguage(pDialog->pContext);
		sFormat = arrUnreadable[iLanguage >= 0 && iLanguage < XUI_LANGUAGE_COUNT ? iLanguage : XUI_LANGUAGE_EN];
	} else {
		sFormat = xuiTranslate(pDialog->pContext, XUI_TR_FILE_PATH_NOT_EXIST_FMT);
	}
	snprintf(sMessage, iCapacity, sFormat,
		(sPath != NULL && sPath[0] != 0) ? sPath : xuiTranslate(pDialog->pContext, XUI_TR_FILE_EMPTY));
	xuiInternalUtf8TrimIncomplete(sMessage);
}

static int __xuiFileDialogShowNavigationTip(xui_file_dialog pDialog, const char* sPath, int bUnreadable)
{
	char sMessage[512];
	if ( !__xuiFileDialogValid(pDialog) ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiFileDialogFormatNavigationTip(pDialog, sPath, bUnreadable, sMessage, sizeof(sMessage));
	if ( pDialog->pPathTip != NULL ) {
		return xuiMsgTipShow(pDialog->pPathTip, XUI_MSGTIP_ICON_ERROR, sMessage, 2.2f);
	}
	return XUI_OK;
}

static int __xuiFileDialogNavigationOutcome(xui_file_dialog pDialog, const char* sPath, int iRet, int iPathFailure)
{
	if ( iRet == XUI_FILE_DIALOG_LIST_SUPERSEDED ) return XUI_OK;
	if ( !__xuiFileDialogValid(pDialog) ) return iRet;
	/* Only rejected filesystem targets are handled inline; other failures still propagate. */
	if ( iPathFailure != XUI_OK && iRet == iPathFailure ) {
		xrtClearError();
		return __xuiFileDialogShowNavigationTip(pDialog, sPath, iPathFailure == XUI_ERROR_BACKEND_FAILED);
	}
	if ( iRet == XUI_OK && pDialog->pPathTip != NULL ) return xuiMsgTipClose(pDialog->pPathTip);
	return iRet;
}

static int __xuiFileDialogNavigateFolder(xui_file_dialog pDialog, const char* sPath)
{
	int iPathFailure = XUI_OK;
	int iRet = __xuiFileDialogSetDirectory(pDialog, sPath, &iPathFailure);
	/* On success the old row and its path may have been freed. */
	return __xuiFileDialogNavigationOutcome(pDialog,
		iPathFailure != XUI_OK && iRet == iPathFailure ? sPath : NULL, iRet, iPathFailure);
}

static void __xuiFileDialogShowPathError(xui_file_dialog pDialog, const char* sPath, int bUnreadable)
{
	(void)xuiInputSetError(pDialog->pPathInput, 1);
	(void)__xuiFileDialogShowNavigationTip(pDialog, sPath, bUnreadable);
}

static int __xuiFileDialogShowFolderError(xui_file_dialog pDialog)
{
	if ( !__xuiFileDialogValid(pDialog) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	(void)xuiInputSetError(pDialog->pNameInput, 1);
	if ( pDialog->pPathTip != NULL ) {
		(void)xuiMsgTipShow(pDialog->pPathTip, XUI_MSGTIP_ICON_ERROR, xuiTranslate(pDialog->pContext, XUI_TR_FILE_SELECT_FOLDER_FIRST), 2.2f);
	}
	return XUI_OK;
}

static int __xuiFileDialogSetBreadcrumb(xui_file_dialog pDialog, const char* sPath)
{
	xui_breadcrumb_item_t arrItems[XUI_BREADCRUMB_MAX_ITEMS];
	int iFirst = XUI_BREADCRUMB_MAX_ITEMS;
	char sLocal[512];

	if ( !__xuiFileDialogValid(pDialog) || pDialog->pPathBreadcrumb == NULL || sPath == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( sPath[0] == 0 ) {
		const xui_breadcrumb_item_t tRoot = {"Root", 1, 0};
		return xuiBreadcrumbSetItems(pDialog->pPathBreadcrumb, &tRoot, 1);
	}
	size_t iLen = strlen(sPath);
	if ( iLen > INT_MAX ) return XUI_ERROR_LIMIT_EXCEEDED;
	size_t iRoot = (size_t)__xuiFileDialogPathRootLen(sPath);
	/* The root includes its separator, so it needs one extra terminator. */
	char* sLabels = iLen + 2u <= sizeof(sLocal) ? sLocal : (char*)xrtMalloc(iLen + 2u);
	if ( sLabels == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	memcpy(sLabels, sPath, iRoot);
	sLabels[iRoot] = 0;
	memcpy(sLabels + iRoot + 1u, sPath + iRoot, iLen - iRoot + 1u);

	/* Work backwards so a deep path can never lose its leaf. Clicks use
	 * byte offsets into the original path, not the abbreviated labels. */
	size_t iEnd = iLen;
	while ( iEnd > iRoot ) {
		while ( iEnd > iRoot && __xuiFileDialogIsSlash(sPath[iEnd - 1u]) ) iEnd--;
		if ( iEnd == iRoot ) break;
		if ( iFirst == (iRoot ? 1 : 0) ) {
			/* Capacity exceeded: show root / ... / parent / current. */
			iFirst = XUI_BREADCRUMB_MAX_ITEMS - 2;
			arrItems[--iFirst] = (xui_breadcrumb_item_t){"...", 0, -1};
			break;
		}
		size_t iStart = iEnd;
		while ( iStart > iRoot && !__xuiFileDialogIsSlash(sPath[iStart - 1u]) ) iStart--;
		sLabels[iEnd + 1u] = 0;
		arrItems[--iFirst] = (xui_breadcrumb_item_t){sLabels + iStart + 1u, 1, (int)iEnd};
		iEnd = iStart;
	}
	if ( iRoot ) arrItems[--iFirst] = (xui_breadcrumb_item_t){sLabels, 1, (int)iRoot};
	int iRet = xuiBreadcrumbSetItems(pDialog->pPathBreadcrumb, arrItems + iFirst,
		XUI_BREADCRUMB_MAX_ITEMS - iFirst);
	if ( sLabels != sLocal ) xrtFree(sLabels);
	return iRet;
}

static int __xuiFileDialogUpdateBreadcrumb(xui_file_dialog pDialog)
{
	return __xuiFileDialogSetBreadcrumb(pDialog, pDialog->sCurrentDir != NULL ? pDialog->sCurrentDir : "");
}

static int __xuiFileDialogBuildCurrentPath(xui_file_dialog pDialog, const char* sNameOrPath, char** psPath)
{
	if ( pDialog == NULL || sNameOrPath == NULL || sNameOrPath[0] == 0 || psPath == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*psPath = NULL;
	if ( xrtPathIsAbs(sNameOrPath) || pDialog->sCurrentDir == NULL || pDialog->sCurrentDir[0] == 0 ) {
		*psPath = xrtStrDup(sNameOrPath);
	} else {
		*psPath = xrtPathJoin(pDialog->sCurrentDir, sNameOrPath);
	}
	return (*psPath != NULL) ? XUI_OK : XUI_ERROR_OUT_OF_MEMORY;
}

static int __xuiFileDialogNameHasExtension(const char* sNameOrPath)
{
	const char* sLastSep;
	const char* sDot;

	if ( sNameOrPath == NULL || sNameOrPath[0] == 0 ) {
		return 0;
	}
	sLastSep = strrchr(sNameOrPath, '/');
	if ( strrchr(sNameOrPath, '\\') != NULL && (sLastSep == NULL || strrchr(sNameOrPath, '\\') > sLastSep) ) {
		sLastSep = strrchr(sNameOrPath, '\\');
	}
	sDot = strrchr(sNameOrPath, '.');
	return (sDot != NULL) && (sLastSep == NULL || sDot > sLastSep);
}

static char* __xuiFileDialogDefaultSaveExtension(xui_file_dialog pDialog)
{
	const char* sPattern;
	const char* sStart;
	const char* sEnd;
	const char* sDot;
	size_t iLen;

	if ( !__xuiFileDialogValid(pDialog) || pDialog->iSelectedFilter < 0 || pDialog->iSelectedFilter >= pDialog->iFilterCount ) {
		return NULL;
	}
	sPattern = pDialog->arrFilterPatterns[pDialog->iSelectedFilter];
	if ( sPattern == NULL ) {
		return NULL;
	}
	sStart = sPattern;
	while ( *sStart != 0 ) {
		while ( *sStart == ';' || *sStart == ',' || isspace((unsigned char)*sStart) ) {
			sStart++;
		}
		sEnd = sStart;
		while ( *sEnd != 0 && *sEnd != ';' && *sEnd != ',' && !isspace((unsigned char)*sEnd) ) {
			sEnd++;
		}
		iLen = (size_t)(sEnd - sStart);
		if ( iLen > 2u && sStart[0] == '*' && sStart[1] == '.' ) {
			if ( iLen == 3u && sStart[2] == '*' ) {
				return NULL;
			}
			sDot = sStart + 1;
			return __xuiFileDialogDupRange(sDot, iLen - 1u);
		}
		sStart = sEnd;
	}
	return NULL;
}

static int __xuiFileDialogBuildSavePath(xui_file_dialog pDialog, const char* sNameOrPath, char** psPath)
{
	char* sNameWithExt;
	char* sExt;
	size_t iNameLen;
	size_t iExtLen;
	int iRet;

	if ( !__xuiFileDialogValid(pDialog) || sNameOrPath == NULL || sNameOrPath[0] == 0 || psPath == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*psPath = NULL;
	if ( __xuiFileDialogNameHasExtension(sNameOrPath) ) {
		return __xuiFileDialogBuildCurrentPath(pDialog, sNameOrPath, psPath);
	}
	sExt = __xuiFileDialogDefaultSaveExtension(pDialog);
	if ( sExt == NULL || sExt[0] == 0 ) {
		if ( sExt != NULL ) xrtFree(sExt);
		return __xuiFileDialogBuildCurrentPath(pDialog, sNameOrPath, psPath);
	}
	iNameLen = strlen(sNameOrPath);
	iExtLen = strlen(sExt);
	sNameWithExt = (char*)xrtMalloc(iNameLen + iExtLen + 1u);
	if ( sNameWithExt == NULL ) {
		xrtFree(sExt);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	memcpy(sNameWithExt, sNameOrPath, iNameLen);
	memcpy(sNameWithExt + iNameLen, sExt, iExtLen + 1u);
	iRet = __xuiFileDialogBuildCurrentPath(pDialog, sNameWithExt, psPath);
	xrtFree(sNameWithExt);
	xrtFree(sExt);
	return iRet;
}

static char* __xuiFileDialogParentDir(const char* sDir)
{
	size_t iLen;
	size_t iEnd;
	size_t iPos;
	size_t iRootLen;
	char* sParent;

	if ( sDir == NULL || sDir[0] == 0 ) {
		return xrtStrDup("");
	}
	iLen = strlen(sDir);
	iEnd = iLen;
	while ( iEnd > 0u && (sDir[iEnd - 1u] == '/' || sDir[iEnd - 1u] == '\\') ) {
		iEnd--;
	}
	if ( iEnd == 0u ) {
		return xrtStrDup("");
	}
	iRootLen = (size_t)__xuiFileDialogPathRootLen(sDir);
	if ( iEnd <= iRootLen ) {
		return xrtStrDup("");
	}
	iPos = iEnd;
	while ( iPos > 0u && sDir[iPos - 1u] != '/' && sDir[iPos - 1u] != '\\' ) {
		iPos--;
	}
	if ( iPos == 0u ) {
		return xrtStrDup("");
	}
	if ( iPos <= iRootLen ) {
		iPos = iRootLen;
	} else {
		iPos--;
	}
	sParent = (char*)xrtMalloc(iPos + 1u);
	if ( sParent == NULL ) {
		return NULL;
	}
	memcpy(sParent, sDir, iPos);
	sParent[iPos] = 0;
	return sParent;
}

static int __xuiFileDialogNotify(xui_file_dialog pDialog,int result)
{
    pDialog->iResult=result;xui_file_dialog_result_proc callback=pDialog->onResult;void* user=pDialog->pResultUser;
    if(!callback)return XUI_OK;
    /* This low-frequency result owns a stable byte snapshot across arbitrary
     * OwnerHold, callback reentry and owner Drop. It is not an RC string. */
    char* path=xrtStrDup(pDialog->sResultPath ? pDialog->sResultPath:"");
    if(!path)return XUI_ERROR_OUT_OF_MEMORY;
    xui_callback_owner_t selected=pDialog->tResultOwner;xui_callback_snapshot_t snapshot={0};
    int status=xuiInternalManagerCallbackSnapshotBegin(&pDialog->tOwned,&selected,&snapshot,false);
    if(status==XUI_OK)callback(pDialog,result,path,user);
    xerror* first=xrtTakeError();status=xuiInternalCallbackSnapshotEndOutcome(&snapshot,status,first);
    xrtFree(path);return status;
}
static int __xuiFileDialogNotifyContext(xui_file_dialog dialog,int index,const char* source,int directory,float x,float y)
{
    xui_file_dialog_context_proc callback=dialog->onContext;void* user=dialog->pContextUser;
    if(!callback)return XUI_OK;
    char* path=xrtStrDup(source ? source:"");if(!path)return XUI_ERROR_OUT_OF_MEMORY;
    xui_callback_owner_t selected=dialog->tContextOwner;xui_callback_snapshot_t snapshot={0};
    int status=xuiInternalManagerCallbackSnapshotBegin(&dialog->tOwned,&selected,&snapshot,false),value=0;
    if(status==XUI_OK){value=callback(dialog,index,path,directory,x,y,user);if(value<0)status=value;}
    xerror* first=xrtTakeError();if(status==XUI_OK && first)status=XUI_ERROR_CALLBACK_FAILED;
    status=xuiInternalCallbackSnapshotEndOutcome(&snapshot,status,first);xrtFree(path);return status!=XUI_OK ? status:value;
}

static int __xuiFileDialogFinishWithPath(xui_file_dialog pDialog, const char* sPath)
{
	char* sNewPath;
	char* sOldPath;
	int iMode;
	int bInvalidPath = 0;
	int iRet;

	if ( !__xuiFileDialogValid(pDialog) || sPath == NULL || sPath[0] == 0 ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	iMode = pDialog->iMode;
	/* The filesystem can change after a row is selected or an overwrite is offered. */
	if ( iMode == XUI_FILE_DIALOG_MODE_OPEN_FILE ) {
		bInvalidPath = !xrtFileExists(sPath);
	} else if ( iMode == XUI_FILE_DIALOG_MODE_SAVE_FILE ) {
		char* sParent = xrtPathParent(sPath);
		if ( sParent == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
		bInvalidPath = !xrtDirExists(sParent[0] != 0 ? sParent : ".") || xrtDirExists(sPath);
		xrtFree(sParent);
	}
	if ( bInvalidPath ) {
		iRet = xuiInputSetError(pDialog->pNameInput, 1);
		return iRet == XUI_OK ? XUI_ERROR_FILE_NOT_FOUND : iRet;
	}
	sNewPath = xrtStrDup(sPath);
	if ( sNewPath == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	/* Validation observers can relist or replace the session before we submit. */
	uint64_t iSubmitRevision = pDialog->iSubmitRevision;
	iRet = xuiInputSetError(pDialog->pNameInput, 0);
	if ( iRet != XUI_OK || !__xuiFileDialogValid(pDialog) ) {
		xrtFree(sNewPath);
		return iRet != XUI_OK ? iRet : XUI_ERROR_INVALID_STATE;
	}
	if ( pDialog->iSubmitRevision != iSubmitRevision ) {
		xrtFree(sNewPath);
		return XUI_OK;
	}
	sOldPath = pDialog->sResultPath;
	pDialog->sResultPath = sNewPath;
	iRet = xuiFileDialogSetOpen(pDialog, 0);
	if ( iRet != XUI_OK ) {
		pDialog->sResultPath = sOldPath;
		xrtFree(sNewPath);
		return iRet;
	}
	if ( sOldPath != NULL ) xrtFree(sOldPath);
	return __xuiFileDialogNotify(pDialog, XUI_FILE_DIALOG_RESULT_OK);
}

static int __xuiFileDialogCommitFolder(xui_file_dialog pDialog, bool bInteractive)
{
	int iSelected = pDialog->iSelectedEntry;
	const char* sPath = pDialog->sCurrentDir;
	if ( iSelected >= 0 && iSelected < pDialog->iEntryCount && pDialog->arrEntries[iSelected].bDir ) {
		sPath = pDialog->arrEntries[iSelected].sPath;
	}
	if ( sPath == NULL || sPath[0] == 0 ) return __xuiFileDialogShowFolderError(pDialog);
	if ( xrtDirExists((str)sPath) ) return __xuiFileDialogFinishWithPath(pDialog, sPath);

	char sMessage[512];
	/* Validation observers may replace the listing and free the rejected path. */
	if ( bInteractive ) __xuiFileDialogFormatNavigationTip(pDialog, sPath, 0, sMessage, sizeof(sMessage));
	int iRet = xuiInputSetError(pDialog->pNameInput, 1);
	if ( iRet != XUI_OK ) return iRet;
	if ( !bInteractive ) return XUI_ERROR_FILE_NOT_FOUND;
	if ( __xuiFileDialogValid(pDialog) && pDialog->bOpen && pDialog->pPathTip != NULL &&
	     xuiInputGetError(pDialog->pNameInput) ) {
		return xuiMsgTipShow(pDialog->pPathTip, XUI_MSGTIP_ICON_ERROR, sMessage, 2.2f);
	}
	return XUI_OK;
}

static void __xuiFileDialogOverwriteResult(xui_msgbox pBox, int iResult, void* pUser)
{
	xui_file_dialog pDialog;

	(void)pBox;
	pDialog = (xui_file_dialog)pUser;
    if(!__xuiFileDialogValid(pDialog)){return;}
    xui_manager_scope_t managerCall={0};
    int admission=xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall);
    if(admission!=XUI_OK){xuiInternalContextRecordOutcome(pDialog->pContext,admission,xrtGetError());return;}
	if ( !__xuiFileDialogValid(pDialog) ) {
		XUI_FILE_DIALOG_VOID_RETURN();
	}
	if ( iResult == XUI_MSGBOX_RESULT_YES && pDialog->sPendingSavePath != NULL && pDialog->sPendingSavePath[0] != 0 ) {
		int iRet = __xuiFileDialogFinishWithPath(pDialog, pDialog->sPendingSavePath);
		if ( iRet != XUI_ERROR_FILE_NOT_FOUND ) XUI_FILE_DIALOG_VOID_CHECK(iRet);
	}

    XUI_FILE_DIALOG_VOID_RETURN();
}

static int __xuiFileDialogOverwriteKeyDown(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	(void)pWidget;
	(void)pUser;
	/* A held Enter that opened this prompt must not also confirm it. */
	if ( pEvent->iKey == XUI_KEY_ENTER && (pEvent->iFlags & XUI_INTERNAL_EVENT_KEY_REPEAT) != 0u )
		return XUI_EVENT_DISPATCH_STOP;
	return XUI_OK;
}

static int __xuiFileDialogShowOverwriteConfirm(xui_file_dialog pDialog, const char* sPath)
{
	xui_msgbox_desc_t tDesc;
	char* sNewPath;
	char* sOldPath;
	char sMessage[768];
	int bCreated;
	int iRet;

	if ( !__xuiFileDialogValid(pDialog) || sPath == NULL || sPath[0] == 0 ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	sNewPath = xrtStrDup(sPath);
	if ( sNewPath == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	snprintf(sMessage, sizeof(sMessage), xuiTranslate(pDialog->pContext, XUI_TR_FILE_OVERWRITE_MESSAGE_FMT), sPath);
	xuiInternalUtf8TrimIncomplete(sMessage);
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sTitle = xuiTranslate(pDialog->pContext, XUI_TR_FILE_CONFIRM_SAVE_AS);
	tDesc.sMessage = sMessage;
	tDesc.pFont = pDialog->pFont;
	tDesc.iType = XUI_MSGBOX_ICON_QUEST;
	tDesc.iButtons = XUI_MSGBOX_BUTTON_YES_NO;
	bCreated = 0;
	if ( pDialog->pOverwriteBox == NULL ) {
		iRet = xuiMsgBoxCreate(pDialog->pContext, &pDialog->pOverwriteBox, &tDesc);
		if ( iRet != XUI_OK ) {
			xrtFree(sNewPath);
			return iRet;
		}
		bCreated = 1;
		iRet = xuiMsgBoxLifetimeWatch(pDialog->pOverwriteBox, &pDialog->tOverwriteWatch,
			__xuiFileDialogOverwriteInvalidated, pDialog);
		if ( iRet == XUI_OK ) {
			iRet = xuiWidgetSetEventHandler(xuiMsgBoxGetWindowWidget(pDialog->pOverwriteBox),
				XUI_EVENT_KEY_DOWN, __xuiFileDialogOverwriteKeyDown, NULL);
		}
		if ( iRet == XUI_OK ) {
			iRet = xuiMsgBoxSetResult(pDialog->pOverwriteBox,
				__xuiFileDialogOverwriteResult, pDialog);
		}
		if ( iRet != XUI_OK ) {
			xuiMsgBoxDestroy(pDialog->pOverwriteBox);
			pDialog->pOverwriteBox = NULL;
			xrtFree(sNewPath);
			return iRet;
		}
	}
	sOldPath = pDialog->sPendingSavePath;
	pDialog->sPendingSavePath = sNewPath;
	iRet = xuiMsgBoxShow(pDialog->pContext, &pDialog->pOverwriteBox, &tDesc);
	if ( iRet != XUI_OK ) {
		pDialog->sPendingSavePath = sOldPath;
		xrtFree(sNewPath);
		if ( bCreated ) {
			xuiLifetimeUnwatch(&pDialog->tOverwriteWatch);
			xuiMsgBoxDestroy(pDialog->pOverwriteBox);
			pDialog->pOverwriteBox = NULL;
		}
		return iRet;
	}
	if ( sOldPath != NULL ) xrtFree(sOldPath);
	return XUI_OK;
}

static int __xuiFileDialogCommitSavePath(xui_file_dialog pDialog, const char* sPath)
{
	if ( !__xuiFileDialogValid(pDialog) || sPath == NULL || sPath[0] == 0 ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( xrtFileExists((str)sPath) ) {
		return __xuiFileDialogShowOverwriteConfirm(pDialog, sPath);
	}
	return __xuiFileDialogFinishWithPath(pDialog, sPath);
}

static int __xuiFileDialogCommitSaveName(xui_file_dialog pDialog, const char* sName)
{
	char* sPath = NULL;
	int iRet = __xuiFileDialogBuildSavePath(pDialog, sName, &sPath);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiFileDialogCommitSavePath(pDialog, sPath);
	xrtFree(sPath);
	return iRet;
}

static void __xuiFileDialogRootSelect(xui_widget pWidget, int iNodeId, void* pUser)
{
	xui_file_dialog pDialog = (xui_file_dialog)pUser;
    if(!__xuiFileDialogValid(pDialog)){return;}
    xui_manager_scope_t managerCall={0};
    int admission=xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall);
    if(admission!=XUI_OK){xuiInternalContextRecordOutcome(pDialog->pContext,admission,xrtGetError());return;}
	xui_file_dialog_root_t* pRoot;
	(void)pWidget;
	if ( !__xuiFileDialogValid(pDialog) ) XUI_FILE_DIALOG_VOID_RETURN();
	pRoot = __xuiFileDialogFindRoot(pDialog, iNodeId, NULL);
	if ( pRoot != NULL && pRoot->sPath != NULL && pRoot->sPath[0] != 0 ) {
		const char* sPath = pRoot->sPath;
		int iPathFailure = XUI_OK;
		int iRet = __xuiFileDialogSetDirectory(pDialog, sPath, &iPathFailure);
		const bool bRejected = iPathFailure != XUI_OK && iRet == iPathFailure;
		iRet = __xuiFileDialogNavigationOutcome(pDialog, bRejected ? sPath : NULL, iRet, iPathFailure);
		/* The failed place keeps its keyboard focus, not the current directory selection. */
		if ( bRejected && iRet == XUI_OK && __xuiFileDialogValid(pDialog) )
			iRet = __xuiFileDialogSyncRootSelection(pDialog, true);
		XUI_FILE_DIALOG_VOID_CHECK(iRet);
	}

    XUI_FILE_DIALOG_VOID_RETURN();
}

static void __xuiFileDialogFileSelect(xui_widget pWidget, int iIndex, void* pUser)
{
	xui_file_dialog pDialog = (xui_file_dialog)pUser;
    if(!__xuiFileDialogValid(pDialog)){return;}
    xui_manager_scope_t managerCall={0};
    int admission=xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall);
    if(admission!=XUI_OK){xuiInternalContextRecordOutcome(pDialog->pContext,admission,xrtGetError());return;}

	if ( !__xuiFileDialogValid(pDialog) || iIndex < 0 || iIndex >= pDialog->iEntryCount ) {
		XUI_FILE_DIALOG_VOID_RETURN();
	}
	/* Native selection removal reports the changed row, not the new selection. */
	if ( xuiListViewGetSelected(pWidget) != iIndex ) {
		if ( pDialog->iSelectedEntry == iIndex ) {
			const xui_file_dialog_entry_t* pEntry = &pDialog->arrEntries[iIndex];
			pDialog->iSelectedEntry = -1;
			/* A folder selection in Save never replaces the user's draft. */
			if ( !(pDialog->iMode == XUI_FILE_DIALOG_MODE_SAVE_FILE && pEntry->bDir) &&
			     strcmp(xuiInputGetText(pDialog->pNameInput), pEntry->sName) == 0 )
				XUI_FILE_DIALOG_VOID_CHECK(__xuiFileDialogSetNameText(pDialog, ""));
		}
		XUI_FILE_DIALOG_VOID_RETURN();
	}
	pDialog->iSelectedEntry = iIndex;
	XUI_FILE_DIALOG_VOID_CHECK(__xuiFileDialogSetSelectedName(pDialog, iIndex));

    XUI_FILE_DIALOG_VOID_RETURN();
}

static void __xuiFileDialogFileActivate(xui_widget pWidget, int iIndex, int iButton, void* pUser)
{
	xui_file_dialog pDialog = (xui_file_dialog)pUser;
    if(!__xuiFileDialogValid(pDialog)){return;}
    xui_manager_scope_t managerCall={0};
    int admission=xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall);
    if(admission!=XUI_OK){xuiInternalContextRecordOutcome(pDialog->pContext,admission,xrtGetError());return;}

	(void)pWidget;
	if ( !__xuiFileDialogValid(pDialog) ||
	     iButton != XUI_POINTER_BUTTON_LEFT ||
	     iIndex < 0 || iIndex >= pDialog->iEntryCount ) XUI_FILE_DIALOG_VOID_RETURN();
	pDialog->iSelectedEntry = iIndex;
	if ( pDialog->arrEntries[iIndex].bDir ) {
		XUI_FILE_DIALOG_VOID_CHECK(__xuiFileDialogNavigateFolder(pDialog, pDialog->arrEntries[iIndex].sPath));
		XUI_FILE_DIALOG_VOID_RETURN();
	}
	int iRet = xuiFileDialogCommit(pDialog);
	/* File target validation failures already have inline feedback. */
	if ( iRet != XUI_ERROR_FILE_NOT_FOUND ) XUI_FILE_DIALOG_VOID_CHECK(iRet);

    XUI_FILE_DIALOG_VOID_RETURN();
}

static int __xuiFileDialogRootContext(xui_widget pWidget, int iNodeId, int iVisibleIndex,
	float fX, float fY, void* pUser)
{
	xui_file_dialog pDialog = (xui_file_dialog)pUser;
    if(!__xuiFileDialogValid(pDialog)){return XUI_OK;}
    xui_manager_scope_t managerCall={0};
    int admission=xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall);
    if(admission!=XUI_OK){return admission;}
	xui_file_dialog_root_t* pRoot;
	int iIndex = -1;

	(void)pWidget;
	(void)iVisibleIndex;
	if ( !__xuiFileDialogValid(pDialog) || pDialog->onContext == NULL ) XUI_FILE_DIALOG_EVENT_RETURN(XUI_OK);
	pRoot = __xuiFileDialogFindRoot(pDialog, iNodeId, &iIndex);
	if ( pRoot == NULL || pRoot->sPath == NULL || pRoot->sPath[0] == 0 ) XUI_FILE_DIALOG_EVENT_RETURN(XUI_OK);
	XUI_FILE_DIALOG_EVENT_RETURN(__xuiFileDialogNotifyContext(pDialog,iIndex,pRoot->sPath,1,fX,fY));
}

static int __xuiFileDialogListContext(xui_widget pWidget, int iIndex, float fX, float fY, void* pUser)
{
	xui_file_dialog pDialog = (xui_file_dialog)pUser;
    if(!__xuiFileDialogValid(pDialog)){return XUI_OK;}
    xui_manager_scope_t managerCall={0};
    int admission=xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall);
    if(admission!=XUI_OK){return admission;}
	const char* sPath = "";
	int bDirectory = 0;

	if ( !__xuiFileDialogValid(pDialog) || pDialog->onContext == NULL ) XUI_FILE_DIALOG_EVENT_RETURN(XUI_OK);
	if ( pWidget == pDialog->pFileList && iIndex >= 0 && iIndex < pDialog->iEntryCount ) {
		pDialog->iSelectedEntry = iIndex;
		sPath = pDialog->arrEntries[iIndex].sPath;
		bDirectory = pDialog->arrEntries[iIndex].bDir;
		(void)__xuiFileDialogSetSelectedName(pDialog, iIndex);
	}
	XUI_FILE_DIALOG_EVENT_RETURN(__xuiFileDialogNotifyContext(pDialog,iIndex,sPath,bDirectory,fX,fY));
}

static void __xuiFileDialogPathChange(xui_widget pWidget, const char* sText, void* pUser)
{
	(void)sText;
	(void)pUser;
	(void)xuiInputSetError(pWidget, 0);
}

static void __xuiFileDialogNameChange(xui_widget pWidget, const char* sText, void* pUser)
{
	xui_file_dialog pDialog = (xui_file_dialog)pUser;
    if(!__xuiFileDialogValid(pDialog)){return;}
    xui_manager_scope_t managerCall={0};
    int admission=xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall);
    if(admission!=XUI_OK){xuiInternalContextRecordOutcome(pDialog->pContext,admission,xrtGetError());return;}
	(void)sText;
	if ( __xuiFileDialogValid(pDialog) ) {
		if ( !pDialog->bInternalNameChange ) {
			(void)__xuiFileDialogClearSelection(pDialog);
		}
	}
	XUI_FILE_DIALOG_VOID_CHECK(xuiInputSetError(pWidget, 0));

    XUI_FILE_DIALOG_VOID_RETURN();
}

static int __xuiFileDialogValidatePathInput(xui_file_dialog pDialog, const char* sPath)
{
	if ( sPath == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( sPath[0] == 0 || xrtDirExists((str)sPath) ) return XUI_OK;
	__xuiFileDialogShowPathError(pDialog, sPath, 0);
	return XUI_ERROR_FILE_NOT_FOUND;
}

static int __xuiFileDialogSyncPathInput(xui_file_dialog pDialog)
{
	const char* sPath;
	int iRet;

	if ( !__xuiFileDialogValid(pDialog) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( !pDialog->bPathEditMode ) {
		return XUI_OK;
	}
	sPath = xuiInputGetText(pDialog->pPathInput);
	if ( sPath == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pDialog->sCurrentDir == NULL || strcmp(pDialog->sCurrentDir, sPath) != 0 ) {
		int iPathFailure = XUI_OK;
		iRet = __xuiFileDialogSetDirectory(pDialog, sPath, &iPathFailure);
		if ( iPathFailure != XUI_OK && iRet == iPathFailure && __xuiFileDialogValid(pDialog) ) {
			/* An unusable typed address is an inline rejection, not a dispatch failure. */
			xrtClearError();
			__xuiFileDialogShowPathError(pDialog, xuiInputGetText(pDialog->pPathInput),
				iPathFailure == XUI_ERROR_BACKEND_FAILED);
			return XUI_ERROR_FILE_NOT_FOUND;
		}
	} else {
		iRet = __xuiFileDialogValidatePathInput(pDialog, sPath);
	}
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInputSetError(pDialog->pPathInput, 0);
	if ( iRet == XUI_OK ) iRet = __xuiFileDialogSetPathEditMode(pDialog, 0);
	if ( iRet == XUI_OK && pDialog->pPathTip != NULL ) iRet = xuiMsgTipClose(pDialog->pPathTip);
	return iRet;
}

static void __xuiFileDialogUpClick(xui_widget pWidget, void* pUser)
{
	xui_file_dialog pDialog = (xui_file_dialog)pUser;
    if(!__xuiFileDialogValid(pDialog)){return;}
    xui_manager_scope_t managerCall={0};
    int admission=xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall);
    if(admission!=XUI_OK){xuiInternalContextRecordOutcome(pDialog->pContext,admission,xrtGetError());return;}

	(void)pWidget;
	int sync=__xuiFileDialogSyncPathInput(pDialog);
    if(sync<0)xuiInternalContextRecordOutcome(pDialog->pContext,sync,xrtGetError());
    if(sync==XUI_OK) {
		XUI_FILE_DIALOG_VOID_CHECK(__xuiFileDialogGoUp(pDialog, 1));
	}

    XUI_FILE_DIALOG_VOID_RETURN();
}

static int __xuiFileDialogCommitPathInput(xui_file_dialog pDialog)
{
	if ( !__xuiFileDialogValid(pDialog) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	return __xuiFileDialogSyncPathInput(pDialog);
}

static int __xuiFileDialogCommitNameInput(xui_file_dialog pDialog, int bNameFocused)
{
	const char* sName;
	int bSelected;
	int iRet;

	if ( !__xuiFileDialogValid(pDialog) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pDialog->iMode == XUI_FILE_DIALOG_MODE_SELECT_FOLDER ) {
		return __xuiFileDialogCommitFolder(pDialog, true);
	}
	bSelected = pDialog->iSelectedEntry >= 0 && pDialog->iSelectedEntry < pDialog->iEntryCount;
	if ( bNameFocused && pDialog->iMode == XUI_FILE_DIALOG_MODE_SAVE_FILE && bSelected &&
	     pDialog->arrEntries[pDialog->iSelectedEntry].bDir ) {
		/* Selecting a folder leaves the save name intact. Enter in that field submits it. */
		sName = xuiInputGetText(pDialog->pNameInput);
		if ( sName != NULL && sName[0] != 0 ) {
			iRet = __xuiFileDialogCommitSaveName(pDialog, sName);
			return iRet == XUI_ERROR_FILE_NOT_FOUND ? XUI_OK : iRet;
		}
	}
	/* Open/Save on a selected folder is navigation, just like activating its row. */
	if ( bSelected && pDialog->arrEntries[pDialog->iSelectedEntry].bDir ) {
		return __xuiFileDialogNavigateFolder(pDialog, pDialog->arrEntries[pDialog->iSelectedEntry].sPath);
	}
	if ( !bSelected ) {
		sName = xuiInputGetText(pDialog->pNameInput);
		if ( sName == NULL || sName[0] == 0 ) {
			(void)xuiInputSetError(pDialog->pNameInput, 1);
			return XUI_OK;
		}
	}
	iRet = xuiFileDialogCommit(pDialog);
	return iRet == XUI_ERROR_FILE_NOT_FOUND ? XUI_OK : iRet;
}

static void __xuiFileDialogDefaultAction(xui_widget pWidget, void* pUser)
{
	xui_file_dialog pDialog = (xui_file_dialog)pUser;
    if(!__xuiFileDialogValid(pDialog)){return;}
    xui_manager_scope_t managerCall={0};
    int admission=xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall);
    if(admission!=XUI_OK){xuiInternalContextRecordOutcome(pDialog->pContext,admission,xrtGetError());return;}
	(void)pWidget;
	if ( !__xuiFileDialogValid(pDialog) ) {
		XUI_FILE_DIALOG_VOID_RETURN();
	}
	xui_widget pFocus = xuiGetFocusWidget(pDialog->pContext);
	if ( pFocus == pDialog->pPathInput ) {
		int iRet = __xuiFileDialogCommitPathInput(pDialog);
		if ( iRet == XUI_OK && __xuiFileDialogValid(pDialog) && pDialog->bOpen &&
		     xuiGetFocusWidget(pDialog->pContext) == NULL &&
		     xuiWidgetGetEffectiveFocusable(pDialog->pFileList) &&
		     xuiInternalInputFocusAllowed(pDialog->pContext, pDialog->pFileList) ) {
			iRet = xuiSetFocusWidget(pDialog->pContext, pDialog->pFileList);
		}
		/* Invalid user input has already been reported in the path field. */
		if ( iRet != XUI_ERROR_FILE_NOT_FOUND ) XUI_FILE_DIALOG_VOID_CHECK(iRet);
	} else {
		XUI_FILE_DIALOG_VOID_CHECK(__xuiFileDialogCommitNameInput(pDialog, pFocus == pDialog->pNameInput));
	}

    XUI_FILE_DIALOG_VOID_RETURN();
}

static void __xuiFileDialogBreadcrumbClick(xui_widget pWidget, int iIndex, int iValue, void* pUser)
{
	xui_file_dialog pDialog = (xui_file_dialog)pUser;
    if(!__xuiFileDialogValid(pDialog)){return;}
    xui_manager_scope_t managerCall={0};
    int admission=xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall);
    if(admission!=XUI_OK){xuiInternalContextRecordOutcome(pDialog->pContext,admission,xrtGetError());return;}
	char* sPath = NULL;
	size_t iLen;
	int iRet;

	(void)pWidget;
	(void)iIndex;
	if ( !__xuiFileDialogValid(pDialog) || iValue < 0 ) {
		XUI_FILE_DIALOG_VOID_RETURN();
	}
	iLen = strlen(pDialog->sCurrentDir != NULL ? pDialog->sCurrentDir : "");
	if ( (size_t)iValue > iLen ) {
		XUI_FILE_DIALOG_VOID_RETURN();
	}
	if ( iValue != 0 ) {
		sPath = (char*)xrtMalloc((size_t)iValue + 1u);
		if ( sPath == NULL ) {
			XUI_FILE_DIALOG_VOID_CHECK(XUI_ERROR_OUT_OF_MEMORY);
			XUI_FILE_DIALOG_VOID_RETURN();
		}
		memcpy(sPath, pDialog->sCurrentDir, (size_t)iValue);
		sPath[iValue] = 0;
	}
	const char* sTarget = sPath != NULL ? sPath : "";
	int iPathFailure = XUI_OK;
	iRet = __xuiFileDialogSetDirectory(pDialog, sTarget, &iPathFailure);
	XUI_FILE_DIALOG_VOID_CHECK(__xuiFileDialogNavigationOutcome(pDialog, sTarget, iRet, iPathFailure));
	xrtFree(sPath);

    XUI_FILE_DIALOG_VOID_RETURN();
}

static void __xuiFileDialogFilterSelect(xui_widget pWidget, int iIndex, int iValue, void* pUser)
{
	xui_file_dialog pDialog = (xui_file_dialog)pUser;
    if(!__xuiFileDialogValid(pDialog)){return;}
    xui_manager_scope_t managerCall={0};
    int admission=xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall);
    if(admission!=XUI_OK){xuiInternalContextRecordOutcome(pDialog->pContext,admission,xrtGetError());return;}
	char* sNewFilter;
	char* sOldFilter;
	int iOldFilter;
	int iRet;

	(void)pWidget;
	(void)iValue;
	if ( !__xuiFileDialogValid(pDialog) || iIndex < 0 || iIndex >= pDialog->iFilterCount ) {
		XUI_FILE_DIALOG_VOID_RETURN();
	}
	if ( iIndex == pDialog->iSelectedFilter ) XUI_FILE_DIALOG_VOID_RETURN();
	sNewFilter = xrtStrDup(pDialog->arrFilterPatterns[iIndex]);
	if ( sNewFilter == NULL ) {
		XUI_FILE_DIALOG_VOID_CHECK(xuiComboBoxSetSelected(pDialog->pFilterCombo, pDialog->iSelectedFilter));
		XUI_FILE_DIALOG_VOID_RETURN();
	}
	sOldFilter = pDialog->sFilter;
	iOldFilter = pDialog->iSelectedFilter;
	pDialog->iSelectedFilter = iIndex;
	pDialog->sFilter = sNewFilter;
	iRet = __xuiFileDialogRefreshInternal(pDialog, 0, NULL);
    if(iRet<0)xuiInternalContextRecordOutcome(pDialog->pContext,iRet,xrtGetError());
	if ( iRet != XUI_OK && iRet != XUI_FILE_DIALOG_LIST_SUPERSEDED ) {
		pDialog->iSelectedFilter = iOldFilter;
		pDialog->sFilter = sOldFilter;
		xrtFree(sNewFilter);
		XUI_FILE_DIALOG_VOID_CHECK(xuiComboBoxSetSelected(pDialog->pFilterCombo, iOldFilter));
	} else if ( sOldFilter != NULL ) {
		xrtFree(sOldFilter);
	}

    XUI_FILE_DIALOG_VOID_RETURN();
}

static int __xuiFileDialogPathBarEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_file_dialog pDialog = (xui_file_dialog)pUser;
    if(!__xuiFileDialogValid(pDialog)){return XUI_OK;}
    xui_manager_scope_t managerCall={0};
    int admission=xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall);
    if(admission!=XUI_OK){return admission;}
	int bLeftButton;

	(void)pWidget;
	if ( !__xuiFileDialogValid(pDialog) || pEvent == NULL ) {
		XUI_FILE_DIALOG_EVENT_RETURN(XUI_ERROR_INVALID_ARGUMENT);
	}
	bLeftButton = (pEvent->iButton == 0) || (pEvent->iButton == XUI_POINTER_BUTTON_LEFT);
	if ( pEvent->iPhase == XUI_EVENT_PHASE_CAPTURE &&
	     pEvent->iType == XUI_EVENT_POINTER_DOWN &&
	     bLeftButton &&
	     !pDialog->bPathEditMode &&
	     __xuiFileDialogBreadcrumbHit(pDialog->pPathBreadcrumb, pEvent->fX, pEvent->fY) < 0 ) {
		(void)__xuiFileDialogSetPathEditMode(pDialog, 1);
		XUI_FILE_DIALOG_EVENT_RETURN(XUI_EVENT_DISPATCH_STOP);
	}
	XUI_FILE_DIALOG_EVENT_RETURN(XUI_OK);
}

static int __xuiFileDialogPathInputBlurEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_file_dialog pDialog = (xui_file_dialog)pUser;
    if(!__xuiFileDialogValid(pDialog)){return XUI_OK;}
    xui_manager_scope_t managerCall={0};
    int admission=xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall);
    if(admission!=XUI_OK){return admission;}
	xui_context pContext;
	int iRet;

	if ( !__xuiFileDialogValid(pDialog) || pEvent == NULL ) {
		XUI_FILE_DIALOG_EVENT_RETURN(XUI_ERROR_INVALID_ARGUMENT);
	}
	pContext = xuiWidgetGetContext(pWidget);
	if ( pDialog->onPathInputBlur != NULL ) {
		xui_widget_event_proc callback=pDialog->onPathInputBlur;void* user=pDialog->pPathInputBlurUser;
        xui_callback_owner_t selected=pDialog->tPathBlurOwner;xui_callback_snapshot_t snapshot={0};
        iRet=xuiInternalManagerCallbackSnapshotBegin(&pDialog->tOwned,&selected,&snapshot,false);
        if(iRet==XUI_OK){
            int value=callback(pWidget,pEvent,user);int status=value<0 ? value:XUI_OK;
            xerror* first=xrtTakeError();if(status==XUI_OK && first)status=XUI_ERROR_CALLBACK_FAILED;
            int ended=xuiInternalCallbackSnapshotEndOutcome(&snapshot,status,first);iRet=ended!=XUI_OK ? ended:value;
        }
		if ( iRet < 0 ) XUI_FILE_DIALOG_EVENT_RETURN(iRet);
	} else {
		iRet = XUI_OK;
	}
	if ( !xuiInternalWidgetIsValid(pWidget) || xuiInternalContextDestroyPending(pContext) ) {
		XUI_FILE_DIALOG_EVENT_RETURN(XUI_EVENT_DISPATCH_STOP);
	}
	if ( !__xuiFileDialogValid(pDialog) || pDialog->pPathInput != pWidget ) {
		XUI_FILE_DIALOG_EVENT_RETURN(XUI_EVENT_DISPATCH_STOP);
	}
	if ( pEvent->iType == XUI_EVENT_BLUR && xuiWidgetGetVisible(pDialog->pPathInput) && !pDialog->bPathApplying ) {
		pDialog->bPathApplying = 1;
		(void)__xuiFileDialogCommitPathInput(pDialog);
		pDialog->bPathApplying = 0;
	}
	XUI_FILE_DIALOG_EVENT_RETURN(iRet);
}

static int __xuiFileDialogWindowPointerEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_file_dialog pDialog = (xui_file_dialog)pUser;
    if(!__xuiFileDialogValid(pDialog)){return XUI_OK;}
    xui_manager_scope_t managerCall={0};
    int admission=xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall);
    if(admission!=XUI_OK){return admission;}
	xui_rect_t tPath;
	int bLeftButton;
	int iRet;

	(void)pWidget;
	if ( !__xuiFileDialogValid(pDialog) || pEvent == NULL ) {
		XUI_FILE_DIALOG_EVENT_RETURN(XUI_ERROR_INVALID_ARGUMENT);
	}
	if ( pEvent->iPhase == XUI_EVENT_PHASE_CAPTURE && pEvent->iType == XUI_EVENT_POINTER_DOUBLE_CLICK &&
	     pEvent->iClickCount == 2 && pEvent->iButton == XUI_POINTER_BUTTON_LEFT &&
	     pEvent->pTarget == xuiListViewGetViewportWidget(pDialog->pFileList) ) {
		/* Address blur can relist after input queues the double-click but before it is delivered. */
		const xui_pointer_press_state_t* pPress = __xuiFileDialogLeftPress(pDialog->pContext->pInputPointerState);
		if ( pPress != NULL && pPress->pWidget == pEvent->pTarget && pPress->bCanceled )
			XUI_FILE_DIALOG_EVENT_RETURN(XUI_EVENT_DISPATCH_STOP);
	}
	bLeftButton = (pEvent->iButton == 0) || (pEvent->iButton == XUI_POINTER_BUTTON_LEFT);
	if ( pEvent->iPhase != XUI_EVENT_PHASE_CAPTURE ||
	     pEvent->iType != XUI_EVENT_POINTER_DOWN ||
	     !bLeftButton ||
	     !xuiWidgetGetVisible(pDialog->pPathInput) ) {
		XUI_FILE_DIALOG_EVENT_RETURN(XUI_OK);
	}
	/* Invalid path edits must not block the controls that dismiss the dialog. */
	if ( pEvent->pTarget == pDialog->pCancelButton ||
	     pEvent->pTarget == xuiWindowGetCloseButtonWidget(pDialog->pWindow) ) {
		XUI_FILE_DIALOG_EVENT_RETURN(XUI_OK);
	}
	tPath = xuiWidgetGetWorldRect(pDialog->pPathBar);
	if ( pEvent->fX >= tPath.fX && pEvent->fY >= tPath.fY &&
	     pEvent->fX < tPath.fX + tPath.fW && pEvent->fY < tPath.fY + tPath.fH ) {
		XUI_FILE_DIALOG_EVENT_RETURN(XUI_OK);
	}
	pDialog->bPathApplying = 1;
	iRet = __xuiFileDialogCommitPathInput(pDialog);
	pDialog->bPathApplying = 0;
	if ( iRet != XUI_OK ) {
		XUI_FILE_DIALOG_EVENT_RETURN(XUI_EVENT_DISPATCH_STOP);
	}
	XUI_FILE_DIALOG_EVENT_RETURN(XUI_OK);
}

static int __xuiFileDialogBackdropEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_file_dialog pDialog = (xui_file_dialog)pUser;
    if(!__xuiFileDialogValid(pDialog)){return XUI_OK;}
    xui_manager_scope_t managerCall={0};
    int admission=xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall);
    if(admission!=XUI_OK){return admission;}

	(void)pWidget;
	if ( !__xuiFileDialogValid(pDialog) || pEvent == NULL || !pDialog->bOpen || !pDialog->bModal ) {
		XUI_FILE_DIALOG_EVENT_RETURN(XUI_OK);
	}
	if ( pEvent->iType == XUI_EVENT_POINTER_DOWN ) {
		(void)xuiSetFocusWidget(pDialog->pContext, pDialog->pWindow);
	}
	XUI_FILE_DIALOG_EVENT_RETURN(XUI_EVENT_DISPATCH_STOP);
}

static int __xuiFileDialogFocusAddress(xui_file_dialog pDialog)
{
	xui_context pContext = pDialog->pContext;
	xui_widget pCombo = pDialog->pFilterCombo;
	int iRet;

	if ( xuiComboBoxIsOpen(pCombo) ) {
		/* Dismiss the filter without accepting its highlighted item. */
		iRet = xuiComboBoxClose(pCombo);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiFileDialogValid(pDialog) || !pDialog->bOpen ||
		     xuiInternalContextDestroyPending(pContext) || xuiComboBoxIsOpen(pCombo) ) return XUI_OK;
		xui_widget pFocus = xuiGetFocusWidget(pContext);
		if ( pFocus != NULL && !xuiInternalInputFocusContains(pDialog->pWindow, pFocus) ) return XUI_OK;
	}
	iRet = pDialog->bPathEditMode ? xuiSetFocusWidget(pContext, pDialog->pPathInput) :
		__xuiFileDialogSetPathEditMode(pDialog, 1);
	if ( iRet == XUI_OK && __xuiFileDialogValid(pDialog) && pDialog->bOpen &&
	     !xuiInternalContextDestroyPending(pContext) && pDialog->bPathEditMode &&
	     xuiGetFocusWidget(pContext) == pDialog->pPathInput ) {
		iRet = xuiInputSelectAll(pDialog->pPathInput);
	}
	return iRet;
}

static int __xuiFileDialogWindowEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_file_dialog pDialog = (xui_file_dialog)pUser;
    if(!__xuiFileDialogValid(pDialog)){return XUI_OK;}
    xui_manager_scope_t managerCall={0};
    int admission=xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall);
    if(admission!=XUI_OK){return admission;}
	xui_context pContext = xuiWidgetGetContext(pWidget);
	int iRet = XUI_OK;

	if ( __xuiFileDialogValid(pDialog) && pDialog->onWindowEvent != NULL ) {
		xui_widget_event_proc callback=pDialog->onWindowEvent;void* user=pDialog->pWindowEventUser;
        xui_callback_owner_t selected=pDialog->tWindowEventOwner;xui_callback_snapshot_t snapshot={0};
        iRet=xuiInternalManagerCallbackSnapshotBegin(&pDialog->tOwned,&selected,&snapshot,false);
        if(iRet==XUI_OK){
            int value=callback(pWidget,pEvent,user);int status=value<0 ? value:XUI_OK;
            xerror* first=xrtTakeError();if(status==XUI_OK && first)status=XUI_ERROR_CALLBACK_FAILED;
            int ended=xuiInternalCallbackSnapshotEndOutcome(&snapshot,status,first);iRet=ended!=XUI_OK ? ended:value;
        }
		if ( iRet < 0 ) XUI_FILE_DIALOG_EVENT_RETURN(iRet);
	}
	if ( !xuiInternalWidgetIsValid(pWidget) || xuiInternalContextDestroyPending(pContext) ) XUI_FILE_DIALOG_EVENT_RETURN(iRet);
	if ( (iRet & XUI_EVENT_DISPATCH_STOP) == 0 && __xuiFileDialogValid(pDialog) && pDialog->bOpen &&
	     pEvent->iPhase != XUI_EVENT_PHASE_CAPTURE &&
	     pEvent->iType == XUI_EVENT_KEY_DOWN && pEvent->iKey == XUI_KEY_ENTER &&
	     ((pEvent->iFlags & XUI_INTERNAL_EVENT_KEY_REPEAT) != 0u ||
	      xuiInternalInputFocusContains(pDialog->pRootList, pEvent->pTarget)) ) {
		/* Places owns its Enter key even without an active row. A repeat after
		 * address navigation must not turn into the dialog's default submit. */
		XUI_FILE_DIALOG_EVENT_RETURN(XUI_EVENT_DISPATCH_STOP);
	}
	if ( (iRet & XUI_EVENT_DISPATCH_STOP) == 0 && __xuiFileDialogValid(pDialog) && pDialog->bOpen &&
	     pEvent->iType == XUI_EVENT_KEY_DOWN &&
	     ((pEvent->iKey == 'D' && pEvent->iModifiers == XUI_MOD_ALT) ||
	      (pEvent->iKey == 'L' && pEvent->iModifiers == XUI_MOD_CTRL)) ) {
		iRet = __xuiFileDialogFocusAddress(pDialog);
		XUI_FILE_DIALOG_EVENT_RETURN(iRet == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : iRet);
	}
	if ( (iRet & XUI_EVENT_DISPATCH_STOP) == 0 && __xuiFileDialogValid(pDialog) && pDialog->bOpen &&
	     pDialog->bPathEditMode && pEvent->iType == XUI_EVENT_KEY_DOWN && pEvent->iKey == XUI_KEY_TAB &&
	     (pEvent->iModifiers & XUI_MOD_CTRL) == 0 && xuiGetFocusWidget(pContext) == pDialog->pPathInput ) {
		/* Match pointer navigation. A valid edit still commits on blur, after Tab chooses its target. */
		int iPath = __xuiFileDialogValidatePathInput(pDialog, xuiInputGetText(pDialog->pPathInput));
		if ( iPath == XUI_ERROR_FILE_NOT_FOUND ) XUI_FILE_DIALOG_EVENT_RETURN(XUI_EVENT_DISPATCH_STOP);
		if ( iPath != XUI_OK ) XUI_FILE_DIALOG_EVENT_RETURN(iPath);
	}
	if ( __xuiFileDialogValid(pDialog) && pDialog->bOpen && pDialog->bModal ) {
		int iLayerRet = xuiInternalWidgetSetTreeLayer(pWidget, XUI_LAYER_MODAL, pDialog->iModalZ + 1);
		if ( iLayerRet != XUI_OK ) XUI_FILE_DIALOG_EVENT_RETURN(iLayerRet);
	}
	XUI_FILE_DIALOG_EVENT_RETURN(iRet);
}

static void __xuiFileDialogCancelAction(xui_widget pWidget, void* pUser)
{
    xui_file_dialog pDialog=(xui_file_dialog)pUser;
    if(!__xuiFileDialogValid(pDialog)){return;}
    xui_manager_scope_t managerCall={0};
    int admission=xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall);
    if(admission!=XUI_OK){xuiInternalContextRecordOutcome(pDialog->pContext,admission,xrtGetError());return;}
	(void)pWidget;
	XUI_FILE_DIALOG_VOID_CHECK(xuiFileDialogCancel(pDialog));

    XUI_FILE_DIALOG_VOID_RETURN();
}

static void __xuiFileDialogRefreshClick(xui_widget pWidget, void* pUser)
{
	xui_file_dialog pDialog = (xui_file_dialog)pUser;
    if(!__xuiFileDialogValid(pDialog)){return;}
    xui_manager_scope_t managerCall={0};
    int admission=xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall);
    if(admission!=XUI_OK){xuiInternalContextRecordOutcome(pDialog->pContext,admission,xrtGetError());return;}

	(void)pWidget;
	int sync=__xuiFileDialogSyncPathInput(pDialog);
    if(sync<0)xuiInternalContextRecordOutcome(pDialog->pContext,sync,xrtGetError());
    if(sync==XUI_OK) {
		int iPathFailure = XUI_OK;
		int iRet = __xuiFileDialogRefreshInternal(pDialog, 1, &iPathFailure);
		XUI_FILE_DIALOG_VOID_CHECK(__xuiFileDialogNavigationOutcome(pDialog, pDialog->sCurrentDir, iRet, iPathFailure));
	}

    XUI_FILE_DIALOG_VOID_RETURN();
}

static void __xuiFileDialogOkClick(xui_widget pWidget, void* pUser)
{
    xui_file_dialog pDialog=(xui_file_dialog)pUser;
    if(!__xuiFileDialogValid(pDialog)){return;}
    xui_manager_scope_t managerCall={0};
    int admission=xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall);
    if(admission!=XUI_OK){xuiInternalContextRecordOutcome(pDialog->pContext,admission,xrtGetError());return;}
	(void)pWidget;
	/* UIA Invoke bypasses the pointer handler that applies the edited address. */
	int iRet = __xuiFileDialogSyncPathInput(pDialog);
	if ( iRet == XUI_OK && __xuiFileDialogValid(pDialog) && pDialog->bOpen ) {
		iRet = __xuiFileDialogCommitNameInput(pDialog, 0);
	}
	if ( iRet != XUI_ERROR_FILE_NOT_FOUND ) XUI_FILE_DIALOG_VOID_CHECK(iRet);

    XUI_FILE_DIALOG_VOID_RETURN();
}

static void __xuiFileDialogCancelClick(xui_widget pWidget, void* pUser)
{
    xui_file_dialog pDialog=(xui_file_dialog)pUser;
    if(!__xuiFileDialogValid(pDialog)){return;}
    xui_manager_scope_t managerCall={0};
    int admission=xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall);
    if(admission!=XUI_OK){xuiInternalContextRecordOutcome(pDialog->pContext,admission,xrtGetError());return;}
	(void)pWidget;
	XUI_FILE_DIALOG_VOID_CHECK(xuiFileDialogCancel(pDialog));

    XUI_FILE_DIALOG_VOID_RETURN();
}

static void __xuiFileDialogWindowClose(xui_widget pWidget, void* pUser)
{
    xui_file_dialog pDialog=(xui_file_dialog)pUser;
    if(!__xuiFileDialogValid(pDialog)){return;}
    xui_manager_scope_t managerCall={0};
    int admission=xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall);
    if(admission!=XUI_OK){xuiInternalContextRecordOutcome(pDialog->pContext,admission,xrtGetError());return;}
	(void)pWidget;
	XUI_FILE_DIALOG_VOID_CHECK(xuiFileDialogCancel(pDialog));

    XUI_FILE_DIALOG_VOID_RETURN();
}

static int __xuiFileDialogLayoutInitial(xui_file_dialog pDialog)
{
	xui_size_t tViewport;
	float fW;
	float fH;
	float fX;
	float fY;

	if ( pDialog == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	fW = pDialog->fWidth;
	fH = pDialog->fHeight;
	fW = __xuiFileDialogMaxFloat(XUI_FILE_DIALOG_MIN_WIDTH, fW);
	fH = __xuiFileDialogMaxFloat(XUI_FILE_DIALOG_MIN_HEIGHT, fH);
	tViewport = xuiGetViewportSize(pDialog->pContext);
	if ( tViewport.iW > 0 ) {
		fW = (fW > (float)tViewport.iW - 24.0f) ? __xuiFileDialogMaxFloat(XUI_FILE_DIALOG_MIN_WIDTH, (float)tViewport.iW - 24.0f) : fW;
	}
	if ( tViewport.iH > 0 ) {
		fH = (fH > (float)tViewport.iH - 24.0f) ? __xuiFileDialogMaxFloat(XUI_FILE_DIALOG_MIN_HEIGHT, (float)tViewport.iH - 24.0f) : fH;
	}
	fX = ((float)tViewport.iW > fW) ? (((float)tViewport.iW - fW) * 0.5f) : 12.0f;
	fY = ((float)tViewport.iH > fH) ? (((float)tViewport.iH - fH) * 0.5f) : 12.0f;
	return xuiWidgetSetRect(pDialog->pWindow, xuiRectFromFloatNearest(fX, fY, fW, fH));
}

static int __xuiFileDialogApplyOverlay(xui_file_dialog pDialog)
{
	xui_size_t tViewport;
	int iRet;

	if ( !__xuiFileDialogValid(pDialog) || pDialog->pWindow == NULL || pDialog->pBackdrop == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pDialog->bOpen && pDialog->bModal ) {
		if ( xuiWidgetGetParent(pDialog->pBackdrop) == NULL ) {
			pDialog->iModalZ = xuiInternalOverlayNextZ(pDialog->pContext, XUI_LAYER_MODAL);
		}
		tViewport = xuiGetViewportSize(pDialog->pContext);
		iRet = xuiWidgetSetRect(pDialog->pBackdrop, (xui_rect_t){
			0.0f, 0.0f,
			tViewport.iW > 0 ? (float)tViewport.iW : 0.0f,
			tViewport.iH > 0 ? (float)tViewport.iH : 0.0f
		});
		if ( iRet == XUI_OK ) iRet = xuiWidgetSetVisible(pDialog->pBackdrop, 1);
		if ( iRet == XUI_OK ) iRet = xuiWidgetSetEnabled(pDialog->pBackdrop, 1);
		if ( iRet == XUI_OK ) iRet = xuiInternalWidgetOverlayAttachPart(pDialog->pWindow,pDialog->pWindow,
			pDialog->pBackdrop, XUI_LAYER_MODAL, pDialog->iModalZ);
		if ( iRet == XUI_OK ) iRet = xuiInternalWidgetSetTreeLayer(pDialog->pWindow,
			XUI_LAYER_MODAL, pDialog->iModalZ + 1);
		if ( iRet != XUI_OK ) return iRet;
		pDialog->pWindow->bModalFocus = 1;
		return xuiOverlayBringToFront(pDialog->pWindow);
	}
	pDialog->pWindow->bModalFocus = 0;
	iRet = xuiWidgetSetVisible(pDialog->pBackdrop, 0);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEnabled(pDialog->pBackdrop, 0);
	if ( iRet != XUI_OK ) return iRet;
	if ( xuiWidgetGetParent(pDialog->pBackdrop) != NULL ) {
		iRet = xuiInternalWidgetDetachPart(pDialog->pWindow,pDialog->pBackdrop);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( pDialog->bOpen ) {
		iRet = xuiInternalWidgetSetTreeLayer(pDialog->pWindow,
			XUI_LAYER_FLOATING, XUI_WINDOW_Z_TOPMOST);
		if ( iRet == XUI_OK ) iRet = xuiOverlayBringToFront(pDialog->pWindow);
		return iRet;
	}
	return XUI_OK;
}

XUI_API int xuiFileDialogCreate(xui_context pContext, xui_file_dialog* ppDialog, const xui_file_dialog_desc_t* pDesc)
{
	xui_file_dialog pDialog;
	xui_window_desc_t tWindow;
	xui_label_desc_t tLabel;
	xui_input_desc_t tInput;
	xui_button_desc_t tButton;
	xui_list_view_desc_t tList;
	xui_tree_view_desc_t tTree;
	xui_combobox_desc_t tCombo;
	xui_breadcrumb_desc_t tBreadcrumb;
	xui_msgtip_desc_t tTip;
	xui_widget pClient;
	xui_widget_type pWindowType, pPathType, pListType;
	void* pWindowData;
	void* pListData;
	xui_cache_policy_t tPathPolicy;
	const char* sTitle;
	const char* sInitialDir;
	int iRet;

	if ( ppDialog == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*ppDialog = NULL;
	if ( !xuiInternalContextIsValid(pContext) || !__xuiFileDialogDescValid(pDesc) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
    xui_call_scope_t construction={0};xui_lifetime_link_t constructionWatch={0};bool constructionAlive=true;
    int admission=xuiCallScopeBegin(pContext,&construction);if(admission!=XUI_OK)return admission;
	pWindowType = __xuiFileDialogType(pContext, "file-dialog", xuiWindowGetType(pContext));
	pPathType = __xuiFileDialogType(pContext, "file-dialog-path-bar",
		__xuiFileDialogType(pContext, "file-dialog-path-theme", xuiWidgetGetBaseType()));
	pListType = __xuiFileDialogType(pContext, "file-dialog-list",
		__xuiFileDialogType(pContext, "file-dialog-list-theme", xuiListViewGetType(pContext)));
	if(pWindowType==NULL || pPathType==NULL || pListType==NULL){xerror* first=xrtTakeError();int ended=xuiInternalCallScopeEndOutcome(&construction,XUI_ERROR_NOT_INITIALIZED,&first);xrtSetErrorTake(first);return ended;}
	__xuiFileDialogRegisterColors(pContext, pPathType, pListType);
	pDialog = (xui_file_dialog)xrtCalloc(1, sizeof(*pDialog));
	if ( pDialog == NULL ) {
		xerror* first=xrtTakeError();int ended=xuiInternalCallScopeEndOutcome(&construction,XUI_ERROR_OUT_OF_MEMORY,&first);xrtSetErrorTake(first);return ended;
	}
	pDialog->iMagic = XUI_FILE_DIALOG_MAGIC;
	pDialog->pContext = pContext;
    iRet=xuiInternalManagerRegister(pContext,&pDialog->tOwned,&g_xuiFileDialogOwnedOps,pDialog);
    if(iRet!=XUI_OK){xrtFree(pDialog);xerror* first=xrtTakeError();int ended=xuiInternalCallScopeEndOutcome(&construction,iRet,&first);xrtSetErrorTake(first);return ended;}
    if(xuiInternalManagerWatch(&pDialog->tOwned,&constructionWatch,__xuiFileDialogInvalidated,&constructionAlive)!=XUI_OK)abort();
	pDialog->pFont = (pDesc != NULL) ? pDesc->pFont : NULL;
    iRet=xuiInternalFontAdmit(pContext,pDialog->pFont);
    if(iRet!=XUI_OK)return __xuiFileDialogConstructorEnd(&construction,iRet,&constructionWatch,&constructionAlive,pDialog,ppDialog);
    pDialog->bOwnedFont=pContext->pOwnedProxy && pDialog->pFont;
	pDialog->iMode = (pDesc != NULL && pDesc->iMode != 0) ? pDesc->iMode : XUI_FILE_DIALOG_MODE_OPEN_FILE;
	pDialog->fWidth = (pDesc != NULL && pDesc->fWidth > 0.0f) ? pDesc->fWidth : 720.0f;
	pDialog->fHeight = (pDesc != NULL && pDesc->fHeight > 0.0f) ? pDesc->fHeight : 520.0f;
	pDialog->iSelectedEntry = -1;
	pDialog->iResult = XUI_FILE_DIALOG_RESULT_NONE;
	pDialog->bModal = (pDesc != NULL && pDesc->bModal) ? 1 : 0;
	pDialog->onResult = (pDesc != NULL) ? pDesc->onResult : NULL;
	pDialog->pResultUser = (pDesc != NULL) ? pDesc->pResultUser : NULL;
	iRet = __xuiFileDialogSetFilters(pDialog, (pDesc != NULL) ? pDesc->sFilter : NULL);
	if ( iRet == XUI_OK ) iRet = __xuiFileDialogSetString(&pDialog->sFileName, (pDesc != NULL) ? pDesc->sFileName : NULL);
	if ( iRet != XUI_OK ) {
        return __xuiFileDialogConstructorEnd(&construction,iRet,&constructionWatch,&constructionAlive,pDialog,ppDialog);
	}
	memset(&tWindow, 0, sizeof(tWindow));
	tWindow.iSize = sizeof(tWindow);
	sTitle = (pDesc != NULL && pDesc->sTitle != NULL) ? pDesc->sTitle : __xuiFileDialogDefaultTitle(pContext, pDialog->iMode);
	tWindow.sTitle = sTitle;
	tWindow.pFont = pDialog->pFont;
	tWindow.bClosed = 1;
	tWindow.bTopMost = 1;
	tWindow.bHideCollapse = 1;
	tWindow.bHideMaximize = 1;
	tWindow.fMinWidth = XUI_FILE_DIALOG_MIN_WIDTH;
	tWindow.fMinHeight = XUI_FILE_DIALOG_MIN_HEIGHT;
	iRet = xuiWidgetCreateTyped(pContext, pWindowType, &pDialog->pWindow, &tWindow);
    pDialog->pPartsOwner=pDialog->pWindow;
	if ( iRet != XUI_OK ) {
        return __xuiFileDialogConstructorEnd(&construction,iRet,&constructionWatch,&constructionAlive,pDialog,ppDialog);
	}
    iRet=xuiWidgetLifetimeWatch(pDialog->pWindow,&pDialog->tWindowWatch,__xuiFileDialogWindowInvalidated,pDialog);
    if(iRet!=XUI_OK)return __xuiFileDialogConstructorEnd(&construction,iRet,&constructionWatch,&constructionAlive,pDialog,ppDialog);
	iRet = xuiInternalWidgetCreatePart(pDialog->pWindow,NULL,&pDialog->pBackdrop,NULL);
	if ( iRet != XUI_OK ) {
        return __xuiFileDialogConstructorEnd(&construction,iRet,&constructionWatch,&constructionAlive,pDialog,ppDialog);
	}
	memset(&tLabel, 0, sizeof(tLabel));
	tLabel.iSize = sizeof(tLabel);
	tLabel.pFont = pDialog->pFont;
	tLabel.iTextFlags = XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP;
	tLabel.sText = xuiTranslate(pContext, XUI_TR_FILE_PATH);
	iRet = xuiInternalLabelCreatePart(pDialog->pWindow, &pDialog->pPathLabel, &tLabel);
	tLabel.sText = (pDialog->iMode == XUI_FILE_DIALOG_MODE_SELECT_FOLDER) ? xuiTranslate(pContext, XUI_TR_FILE_FOLDER) : xuiTranslate(pContext, XUI_TR_FILE_FILE);
	if ( iRet == XUI_OK ) iRet = xuiInternalLabelCreatePart(pDialog->pWindow, &pDialog->pNameLabel, &tLabel);
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetCreatePart(pDialog->pWindow,NULL,&pDialog->pPathRow,NULL);
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetCreatePart(pDialog->pWindow,NULL,&pDialog->pListRow,NULL);
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetCreatePart(pDialog->pWindow,NULL,&pDialog->pFieldRow,NULL);
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetCreatePart(pDialog->pWindow,NULL,&pDialog->pButtonRow,NULL);
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetCreatePart(pDialog->pWindow,NULL,&pDialog->pButtonSpacer,NULL);
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetCreatePart(pDialog->pWindow,pPathType, &pDialog->pPathBar, NULL);
	memset(&tBreadcrumb, 0, sizeof(tBreadcrumb));
	tBreadcrumb.iSize = sizeof(tBreadcrumb);
	tBreadcrumb.pFont = pDialog->pFont;
	tBreadcrumb.sSeparator = ">";
	tBreadcrumb.fGap = 6.0f;
	tBreadcrumb.fPaddingX = 0.0f;
	tBreadcrumb.fPaddingY = 4.0f;
	if ( iRet == XUI_OK ) iRet = xuiInternalBreadcrumbCreatePart(pDialog->pWindow, &pDialog->pPathBreadcrumb, &tBreadcrumb);
	memset(&tInput, 0, sizeof(tInput));
	tInput.iSize = sizeof(tInput);
	tInput.pFont = pDialog->pFont;
	tInput.bReadonly = 0;
	if ( iRet == XUI_OK ) iRet = xuiInternalInputCreatePart(pDialog->pWindow, &pDialog->pPathInput, &tInput);
	tInput.bReadonly = 0;
	if ( iRet == XUI_OK ) iRet = xuiInternalInputCreatePart(pDialog->pWindow, &pDialog->pNameInput, &tInput);
	memset(&tCombo, 0, sizeof(tCombo));
	tCombo.iSize = sizeof(tCombo);
	tCombo.arrItems = (const char**)pDialog->arrFilterNames;
	tCombo.iItemCount = pDialog->iFilterCount;
	tCombo.iSelected = pDialog->iSelectedFilter;
	tCombo.iMode = XUI_COMBOBOX_MODE_SELECT;
	tCombo.pFont = pDialog->pFont;
	tCombo.fPopupMaxHeight = 220.0f;
	if ( iRet == XUI_OK ) iRet = xuiInternalComboBoxCreatePart(pDialog->pWindow, &pDialog->pFilterCombo, &tCombo);
	memset(&tButton, 0, sizeof(tButton));
	tButton.iSize = sizeof(tButton);
	tButton.pFont = pDialog->pFont;
	tButton.fBorderWidth = 1.0f;
	tButton.sText = "";
	if ( iRet == XUI_OK ) iRet = xuiInternalButtonCreatePart(pDialog->pWindow, &pDialog->pUpButton, &tButton);
	tButton.sText = "";
	if ( iRet == XUI_OK ) iRet = xuiInternalButtonCreatePart(pDialog->pWindow, &pDialog->pRefreshButton, &tButton);
	tButton.sText = __xuiFileDialogOkText(pContext, pDialog->iMode);
	if ( iRet == XUI_OK ) iRet = xuiInternalButtonCreatePart(pDialog->pWindow, &pDialog->pOkButton, &tButton);
	tButton.sText = xuiTranslate(pContext, XUI_TR_FILE_CANCEL);
	if ( iRet == XUI_OK ) iRet = xuiInternalButtonCreatePart(pDialog->pWindow, &pDialog->pCancelButton, &tButton);
	memset(&tTree, 0, sizeof(tTree));
	tTree.iSize = sizeof(tTree);
	tTree.pFont = pDialog->pFont;
	tTree.fItemHeight = 26.0f;
	tTree.fIndent = 17.0f;
	tTree.fPadding = 5.0f;
	tTree.iSelectedId = -1;
	if ( iRet == XUI_OK ) iRet = xuiInternalTreeViewCreatePart(pDialog->pWindow, &pDialog->pRootList, &tTree);
	memset(&tList, 0, sizeof(tList));
	tList.iSize = sizeof(tList);
	tList.pFont = pDialog->pFont;
	tList.iSelectionMode = XUI_SELECTION_SINGLE;
	tList.fItemHeight = 24.0f;
	if ( iRet == XUI_OK ) iRet = xuiInternalWidgetCreatePart(pDialog->pWindow,pListType, &pDialog->pFileList, &tList);
	memset(&tTip, 0, sizeof(tTip));
	tTip.iSize = sizeof(tTip);
	tTip.pFont = pDialog->pFont;
	tTip.iType = XUI_MSGTIP_ICON_ERROR;
	tTip.sText = "";
	tTip.fDuration = 2.2f;
	if ( iRet == XUI_OK ) iRet = xuiMsgTipCreate(pContext, &pDialog->pPathTip, &tTip);
    if(iRet==XUI_OK)iRet=xuiMsgTipLifetimeWatch(pDialog->pPathTip,&pDialog->tPathTipWatch,__xuiFileDialogPathTipInvalidated,pDialog);
	if ( iRet != XUI_OK ) {
        return __xuiFileDialogConstructorEnd(&construction,iRet,&constructionWatch,&constructionAlive,pDialog,ppDialog);
	}
	#define XUI_FILE_DIALOG_SETUP(...) \
		do { if ( iRet == XUI_OK ) iRet = (__VA_ARGS__); } while ( 0 )
	pClient = xuiWindowGetClientWidget(pDialog->pWindow);
	if ( pClient == NULL ) iRet = XUI_ERROR_INVALID_STATE;
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetAccessibleName(pDialog->pPathInput, xuiLabelGetText(pDialog->pPathLabel)));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetAccessibleName(pDialog->pNameInput, xuiLabelGetText(pDialog->pNameLabel)));
	if ( pDialog->iMode != XUI_FILE_DIALOG_MODE_SELECT_FOLDER ) {
		XUI_FILE_DIALOG_SETUP(xuiWidgetSetAccessibleName(pDialog->pFilterCombo, xuiTranslate(pContext, XUI_TR_FILE_TYPE)));
	}
	XUI_FILE_DIALOG_SETUP(xuiWindowSetClose(pDialog->pWindow, __xuiFileDialogWindowClose, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiWidgetGetEventCallback(pDialog->pWindow, &pDialog->onWindowEvent, &pDialog->pWindowEventUser));
    if(iRet==XUI_OK && pDialog->pWindow->pEventOwners && pDialog->pWindow->pEventOwners->tPrimary.onHold){
        xui_callback_owner_t old=pDialog->pWindow->pEventOwners->tPrimary;bool held=false;iRet=xuiInternalCallbackHoldFresh(&old,&held);
        if(held)pDialog->tWindowEventOwner=old;
        if(iRet==XUI_OK && (!__xuiFileDialogValid(pDialog) || pContext->bCloseRequested))iRet=XUI_ERROR_INVALID_STATE;
    }
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetEventCallback(pDialog->pWindow, __xuiFileDialogWindowEvent, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetVisible(pDialog->pBackdrop, 0));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetEnabled(pDialog->pBackdrop, 0));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetFocusable(pDialog->pBackdrop, 0));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetTabStop(pDialog->pBackdrop, 0));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetSizeMode(pDialog->pBackdrop, XUI_SIZE_FILL, XUI_SIZE_FILL));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetEventHandler(pDialog->pBackdrop, XUI_EVENT_POINTER_ENTER, __xuiFileDialogBackdropEvent, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetEventHandler(pDialog->pBackdrop, XUI_EVENT_POINTER_LEAVE, __xuiFileDialogBackdropEvent, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetEventHandler(pDialog->pBackdrop, XUI_EVENT_POINTER_MOVE, __xuiFileDialogBackdropEvent, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetEventHandler(pDialog->pBackdrop, XUI_EVENT_POINTER_DOWN, __xuiFileDialogBackdropEvent, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetEventHandler(pDialog->pBackdrop, XUI_EVENT_POINTER_UP, __xuiFileDialogBackdropEvent, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetEventHandler(pDialog->pBackdrop, XUI_EVENT_POINTER_CLICK, __xuiFileDialogBackdropEvent, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetEventHandler(pDialog->pBackdrop, XUI_EVENT_POINTER_DOUBLE_CLICK, __xuiFileDialogBackdropEvent, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetEventHandler(pDialog->pBackdrop, XUI_EVENT_POINTER_WHEEL, __xuiFileDialogBackdropEvent, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetEventHandler(pDialog->pBackdrop, XUI_EVENT_CONTEXT_MENU, __xuiFileDialogBackdropEvent, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiInternalWidgetInsertPart(pDialog->pWindow,pClient,pDialog->pPathRow,NULL));
	XUI_FILE_DIALOG_SETUP(xuiInternalWidgetInsertPart(pDialog->pWindow,pClient,pDialog->pListRow,NULL));
	XUI_FILE_DIALOG_SETUP(xuiInternalWidgetInsertPart(pDialog->pWindow,pClient,pDialog->pFieldRow,NULL));
	XUI_FILE_DIALOG_SETUP(xuiInternalWidgetInsertPart(pDialog->pWindow,pClient,pDialog->pButtonRow,NULL));
	XUI_FILE_DIALOG_SETUP(xuiInternalWidgetInsertPart(pDialog->pWindow,pDialog->pPathRow,pDialog->pPathLabel,NULL));
	XUI_FILE_DIALOG_SETUP(xuiInternalWidgetInsertPart(pDialog->pWindow,pDialog->pPathRow,pDialog->pPathBar,NULL));
	XUI_FILE_DIALOG_SETUP(xuiInternalWidgetInsertPart(pDialog->pWindow,pDialog->pPathRow,pDialog->pUpButton,NULL));
	XUI_FILE_DIALOG_SETUP(xuiInternalWidgetInsertPart(pDialog->pWindow,pDialog->pPathRow,pDialog->pRefreshButton,NULL));
	XUI_FILE_DIALOG_SETUP(xuiInternalWidgetInsertPart(pDialog->pWindow,pDialog->pPathBar,pDialog->pPathBreadcrumb,NULL));
	XUI_FILE_DIALOG_SETUP(xuiInternalWidgetInsertPart(pDialog->pWindow,pDialog->pPathBar,pDialog->pPathInput,NULL));
	XUI_FILE_DIALOG_SETUP(xuiInternalWidgetInsertPart(pDialog->pWindow,pDialog->pListRow,pDialog->pRootList,NULL));
	XUI_FILE_DIALOG_SETUP(xuiInternalWidgetInsertPart(pDialog->pWindow,pDialog->pListRow,pDialog->pFileList,NULL));
	XUI_FILE_DIALOG_SETUP(xuiInternalWidgetInsertPart(pDialog->pWindow,pDialog->pFieldRow,pDialog->pNameLabel,NULL));
	XUI_FILE_DIALOG_SETUP(xuiInternalWidgetInsertPart(pDialog->pWindow,pDialog->pFieldRow,pDialog->pNameInput,NULL));
	XUI_FILE_DIALOG_SETUP(xuiInternalWidgetInsertPart(pDialog->pWindow,pDialog->pFieldRow,pDialog->pFilterCombo,NULL));
	XUI_FILE_DIALOG_SETUP(xuiInternalWidgetInsertPart(pDialog->pWindow,pDialog->pButtonRow,pDialog->pButtonSpacer,NULL));
	XUI_FILE_DIALOG_SETUP(xuiInternalWidgetInsertPart(pDialog->pWindow,pDialog->pButtonRow,pDialog->pOkButton,NULL));
	XUI_FILE_DIALOG_SETUP(xuiInternalWidgetInsertPart(pDialog->pWindow,pDialog->pButtonRow,pDialog->pCancelButton,NULL));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetLayoutType(pClient, XUI_LAYOUT_COLUMN));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetSizeMode(pClient, XUI_SIZE_FILL, XUI_SIZE_FILL));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetPadding(pClient, (xui_thickness_t){14.0f, 12.0f, 14.0f, 14.0f}));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetGap(pClient, 8.0f));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetLayoutType(pDialog->pPathRow, XUI_LAYOUT_ROW));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetLayoutType(pDialog->pListRow, XUI_LAYOUT_ROW));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetLayoutType(pDialog->pFieldRow, XUI_LAYOUT_ROW));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetLayoutType(pDialog->pButtonRow, XUI_LAYOUT_ROW));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetLayoutType(pDialog->pPathBar, XUI_LAYOUT_OVERLAY));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetGap(pDialog->pPathRow, 8.0f));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetGap(pDialog->pListRow, 8.0f));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetGap(pDialog->pFieldRow, 8.0f));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetGap(pDialog->pButtonRow, 8.0f));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetSizeMode(pDialog->pPathRow, XUI_SIZE_FILL, XUI_SIZE_FIXED));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetSizeMode(pDialog->pListRow, XUI_SIZE_FILL, XUI_SIZE_FILL));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetSizeMode(pDialog->pFieldRow, XUI_SIZE_FILL, XUI_SIZE_FIXED));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetSizeMode(pDialog->pButtonRow, XUI_SIZE_FILL, XUI_SIZE_CONTENT));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetPreferredSize(pDialog->pPathRow, (xui_vec2_t){0.0f, 32.0f}));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetPreferredSize(pDialog->pFieldRow, (xui_vec2_t){0.0f, 28.0f}));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetMinSize(pDialog->pButtonRow, (xui_vec2_t){0.0f, 28.0f}));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetFlex(pDialog->pListRow, 1.0f, 1.0f));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetMinSize(pDialog->pListRow, (xui_vec2_t){0.0f, 72.0f}));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetPreferredSize(pDialog->pPathLabel, (xui_vec2_t){58.0f, 32.0f}));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetPreferredSize(pDialog->pNameLabel, (xui_vec2_t){58.0f, 28.0f}));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetPreferredSize(pDialog->pPathBar, (xui_vec2_t){0.0f, 32.0f}));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetPreferredSize(pDialog->pRootList, (xui_vec2_t){168.0f, 0.0f}));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetPreferredSize(pDialog->pFilterCombo, (xui_vec2_t){210.0f, 28.0f}));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetPreferredSize(pDialog->pUpButton, (xui_vec2_t){32.0f, 32.0f}));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetPreferredSize(pDialog->pRefreshButton, (xui_vec2_t){32.0f, 32.0f}));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetPreferredSize(pDialog->pOkButton, (xui_vec2_t){78.0f, 28.0f}));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetPreferredSize(pDialog->pCancelButton, (xui_vec2_t){74.0f, 28.0f}));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetSizeMode(pDialog->pPathLabel, XUI_SIZE_CONTENT, XUI_SIZE_FILL));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetSizeMode(pDialog->pPathBar, XUI_SIZE_FILL, XUI_SIZE_FILL));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetSizeMode(pDialog->pPathBreadcrumb, XUI_SIZE_FILL, XUI_SIZE_FILL));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetSizeMode(pDialog->pPathInput, XUI_SIZE_FILL, XUI_SIZE_FILL));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetSizeMode(pDialog->pUpButton, XUI_SIZE_FIXED, XUI_SIZE_FILL));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetSizeMode(pDialog->pRefreshButton, XUI_SIZE_FIXED, XUI_SIZE_FILL));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetSizeMode(pDialog->pRootList, XUI_SIZE_FIXED, XUI_SIZE_FILL));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetSizeMode(pDialog->pFileList, XUI_SIZE_FILL, XUI_SIZE_FILL));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetSizeMode(pDialog->pNameInput, XUI_SIZE_FILL, XUI_SIZE_FILL));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetSizeMode(pDialog->pButtonSpacer, XUI_SIZE_FILL, XUI_SIZE_FILL));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetFlex(pDialog->pPathBar, 1.0f, 1.0f));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetFlex(pDialog->pFileList, 1.0f, 1.0f));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetFlex(pDialog->pNameInput, 1.0f, 1.0f));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetFlex(pDialog->pButtonSpacer, 1.0f, 1.0f));
	/* Keep themed breadcrumb backgrounds inside the path bar's 1px frame. */
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetMargin(pDialog->pPathBreadcrumb, (xui_thickness_t){8.0f, 1.0f, 8.0f, 1.0f}));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetFocusable(pDialog->pPathBar, 0));
	memset(&tPathPolicy, 0, sizeof(tPathPolicy));
	tPathPolicy.iSize = sizeof(tPathPolicy);
	tPathPolicy.iPolicy = XUI_CACHE_POLICY_SELF;
	tPathPolicy.iFlags = XUI_CACHE_CLEAR_ON_UPDATE;
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetCachePolicy(pDialog->pPathBar, &tPathPolicy));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetCacheRenderCallback(pDialog->pPathBar, __xuiFileDialogPathBarRender, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetEventCallback(pDialog->pPathBar, __xuiFileDialogPathBarEvent, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetVisible(pDialog->pPathInput, 0));
	XUI_FILE_DIALOG_SETUP(xuiButtonSetClick(pDialog->pUpButton, __xuiFileDialogUpClick, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiButtonSetClick(pDialog->pRefreshButton, __xuiFileDialogRefreshClick, pDialog));
	XUI_FILE_DIALOG_SETUP(__xuiFileDialogSetNavigationLabel(pDialog, pDialog->pUpButton, XUI_TR_FILE_UP_ONE_LEVEL));
	XUI_FILE_DIALOG_SETUP(__xuiFileDialogSetNavigationLabel(pDialog, pDialog->pRefreshButton, XUI_TR_FILE_REFRESH));
	XUI_FILE_DIALOG_SETUP(__xuiFileDialogSetButtonIcon(pDialog, pDialog->pUpButton, XUI_FILE_DIALOG_ICON_UP));
	XUI_FILE_DIALOG_SETUP(__xuiFileDialogSetButtonIcon(pDialog, pDialog->pRefreshButton, XUI_FILE_DIALOG_ICON_REFRESH));
	XUI_FILE_DIALOG_SETUP(xuiButtonSetClick(pDialog->pOkButton, __xuiFileDialogOkClick, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiButtonSetClick(pDialog->pCancelButton, __xuiFileDialogCancelClick, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetEventHandler(pDialog->pWindow, XUI_EVENT_POINTER_DOWN, __xuiFileDialogWindowPointerEvent, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetEventHandler(pDialog->pWindow, XUI_EVENT_POINTER_DOUBLE_CLICK, __xuiFileDialogWindowPointerEvent, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetDefaultAction(pDialog->pWindow, __xuiFileDialogDefaultAction, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetCancelAction(pDialog->pWindow, __xuiFileDialogCancelAction, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetDefaultAction(pDialog->pPathInput, __xuiFileDialogDefaultAction, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetCancelAction(pDialog->pPathInput, __xuiFileDialogCancelAction, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiWidgetGetEventHandler(pDialog->pPathInput, XUI_EVENT_BLUR, &pDialog->onPathInputBlur, &pDialog->pPathInputBlurUser));
    if(iRet==XUI_OK && pDialog->pPathInput->pEventOwners && pDialog->pPathInput->pEventOwners->pHandlers && pDialog->pPathInput->pEventOwners->pHandlers[XUI_EVENT_BLUR].onHold){
        xui_callback_owner_t old=pDialog->pPathInput->pEventOwners->pHandlers[XUI_EVENT_BLUR];bool held=false;iRet=xuiInternalCallbackHoldFresh(&old,&held);
        if(held)pDialog->tPathBlurOwner=old;
        if(iRet==XUI_OK && (!__xuiFileDialogValid(pDialog) || pContext->bCloseRequested))iRet=XUI_ERROR_INVALID_STATE;
    }
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetEventHandler(pDialog->pPathInput, XUI_EVENT_BLUR, __xuiFileDialogPathInputBlurEvent, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetDefaultAction(pDialog->pNameInput, __xuiFileDialogDefaultAction, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiWidgetSetCancelAction(pDialog->pNameInput, __xuiFileDialogCancelAction, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiInputSetChange(pDialog->pPathInput, __xuiFileDialogPathChange, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiInputSetChange(pDialog->pNameInput, __xuiFileDialogNameChange, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiBreadcrumbSetClick(pDialog->pPathBreadcrumb, __xuiFileDialogBreadcrumbClick, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiComboBoxSetSelect(pDialog->pFilterCombo, __xuiFileDialogFilterSelect, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiTreeViewSetSelect(pDialog->pRootList, __xuiFileDialogRootSelect, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiListViewSetSelect(pDialog->pFileList, __xuiFileDialogFileSelect, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiListViewSetActivate(pDialog->pFileList, __xuiFileDialogFileActivate, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiTreeViewSetContextMenu(pDialog->pRootList, __xuiFileDialogRootContext, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiListViewSetContextMenu(pDialog->pFileList, __xuiFileDialogListContext, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiTreeViewSetItemRenderer(pDialog->pRootList, __xuiFileDialogDrawRootItem, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiListViewSetItemRenderer(pDialog->pFileList, __xuiFileDialogDrawFileItem, pDialog));
	XUI_FILE_DIALOG_SETUP(xuiListViewGetColors(pDialog->pFileList, &pDialog->arrListBase[0], &pDialog->arrListBase[1],
		&pDialog->arrListBase[2], &pDialog->arrListBase[3], &pDialog->arrListBase[4], &pDialog->arrListBase[5],
		&pDialog->arrListBase[6], &pDialog->arrListBase[7]));
	if ( iRet != XUI_OK ) {
        return __xuiFileDialogConstructorEnd(&construction,iRet,&constructionWatch,&constructionAlive,pDialog,ppDialog);
	}
	pWindowType->onPreparePaint = __xuiFileDialogWindowPreparePaint;
	pListType->onPreparePaint = __xuiFileDialogListPreparePaint;
	pWindowData = xuiWidgetGetTypeData(pDialog->pWindow);
	pListData = xuiWidgetGetTypeData(pDialog->pFileList);
    if(pWindowData==NULL || pListData==NULL){
        return __xuiFileDialogConstructorEnd(&construction,XUI_ERROR_INVALID_STATE,&constructionWatch,&constructionAlive,pDialog,ppDialog);
    }
	memcpy((char*)pWindowData + pWindowType->pParent->iTypeDataSize, &pDialog, sizeof(pDialog));
	memcpy((char*)pListData + pListType->pParent->iTypeDataSize, &pDialog, sizeof(pDialog));
	if ( pDialog->iMode == XUI_FILE_DIALOG_MODE_SELECT_FOLDER ) {
		XUI_FILE_DIALOG_SETUP(xuiWidgetSetVisible(pDialog->pFilterCombo, 0));
		XUI_FILE_DIALOG_SETUP(xuiInputSetReadonly(pDialog->pNameInput, 1));
	}
	XUI_FILE_DIALOG_SETUP(__xuiFileDialogLayoutInitial(pDialog));
	#undef XUI_FILE_DIALOG_SETUP
	sInitialDir = (pDesc != NULL && pDesc->sInitialDir != NULL) ? pDesc->sInitialDir : ".";
	if ( iRet == XUI_OK ) iRet = xuiFileDialogSetDirectory(pDialog, sInitialDir);
	if ( iRet == XUI_OK ) iRet = __xuiFileDialogSetPathEditMode(pDialog, 0);
	if ( iRet == XUI_OK ) {
		iRet = __xuiFileDialogSetNameText(
			pDialog,
			(pDialog->iMode == XUI_FILE_DIALOG_MODE_SELECT_FOLDER) ? "" : (pDialog->sFileName != NULL ? pDialog->sFileName : "")
		);
	}
	if ( iRet != XUI_OK ) {
        return __xuiFileDialogConstructorEnd(&construction,iRet,&constructionWatch,&constructionAlive,pDialog,ppDialog);
	}
    return __xuiFileDialogConstructorEnd(&construction,XUI_OK,&constructionWatch,&constructionAlive,pDialog,ppDialog);
}

static bool __xuiFileDialogTrace(const void* raw,xrtownershipvisitor visit,void* user)
{
    const struct xui_file_dialog_t* dialog=raw;
    if(dialog->bOwnedFont && !visit(xuiFontOwnership(dialog->pFont),user))return false;
    const xui_callback_owner_t* slots[]={&dialog->tResultOwner,&dialog->tContextOwner,&dialog->tWindowEventOwner,&dialog->tPathBlurOwner};
    for(unsigned i=0;i<sizeof(slots)/sizeof(*slots);++i)if(slots[i]->tReference.Data && !visit(slots[i]->tReference,user))return false;
    return true;
}
static int __xuiFileDialogReady(const void* raw){(void)raw;return XUI_OK;}
static int __xuiFileDialogPrepare(void* raw,bool* complete){(void)raw;*complete=true;return XUI_OK;}

static void __xuiFileDialogReturnFocusInvalidated(void* pUser)
{
	((xui_file_dialog)pUser)->pReturnFocus = NULL;
}

static xui_widget __xuiFileDialogTakeReturnFocus(xui_file_dialog pDialog)
{
	xui_widget pFocus = pDialog->pReturnFocus;
	xuiLifetimeUnwatch(&pDialog->tReturnFocusWatch);
	pDialog->pReturnFocus = NULL;
	return pFocus;
}

static int __xuiFileDialogSaveReturnFocus(xui_file_dialog pDialog)
{
	xui_widget pFocus = xuiGetFocusWidget(pDialog->pContext);
	(void)__xuiFileDialogTakeReturnFocus(pDialog);
	if ( pFocus == NULL || xuiInternalInputFocusContains(pDialog->pWindow, pFocus) ) return XUI_OK;
	int iRet = xuiWidgetLifetimeWatch(pFocus, &pDialog->tReturnFocusWatch, __xuiFileDialogReturnFocusInvalidated, pDialog);
	if ( iRet == XUI_OK ) pDialog->pReturnFocus = pFocus;
	return iRet;
}

static void __xuiFileDialogCloseParts(void* raw)
{
    xui_file_dialog dialog=raw;xui_context context=dialog->pContext;
    xui_widget owner=dialog->pPartsOwner,window=dialog->pWindow,backdrop=dialog->pBackdrop;
    xui_msgbox box=dialog->pOverwriteBox;xui_msgtip tip=dialog->pPathTip;
    xuiLifetimeUnwatch(&dialog->tWindowWatch);xuiLifetimeUnwatch(&dialog->tOverwriteWatch);xuiLifetimeUnwatch(&dialog->tPathTipWatch);
    (void)__xuiFileDialogTakeReturnFocus(dialog);
    dialog->pWindow=NULL;dialog->pPartsOwner=NULL;dialog->pBackdrop=NULL;dialog->pOverwriteBox=NULL;dialog->pPathTip=NULL;dialog->bOpen=0;dialog->bDestroying=1;
    xui_cleanup_receipt_t receipt={0};xuiInternalCleanupStart(&receipt,XUI_OK);
    /* Context teardown already owns and will request every directory peer.
     * Its privileged path must not reenter ordinary requested-Context APIs. */
    if(!context->bCloseRequested && !context->bDestroyPending && !context->bDestroying){
        if(tip)xuiInternalCleanupAdd(&receipt,xuiMsgTipDestroyChecked(tip));
        if(box)xuiInternalCleanupAdd(&receipt,xuiMsgBoxDestroyChecked(box));
    }
    if(backdrop)xuiInternalCleanupAdd(&receipt,xuiInternalWidgetRequestDestroy(backdrop,owner));
    if(window)xuiInternalCleanupAdd(&receipt,xuiInternalWidgetRequestDestroy(window,NULL));
    (void)xuiInternalCleanupEnd(context,&receipt);
}
static int __xuiFileDialogFinalize(void* raw)
{
    xui_file_dialog pDialog=raw;xui_context context=pDialog->pContext;
    xui_cleanup_receipt_t receipt={0};xuiInternalCleanupStart(&receipt,XUI_OK);
	__xuiFileDialogFreeRootItems(&pDialog->tRoots);
	__xuiFileDialogReleaseEntryStorage(pDialog);
	if ( pDialog->sCurrentDir != NULL ) xrtFree(pDialog->sCurrentDir);
	if ( pDialog->sFileName != NULL ) xrtFree(pDialog->sFileName);
	if ( pDialog->sFilter != NULL ) xrtFree(pDialog->sFilter);
	if ( pDialog->sResultPath != NULL ) xrtFree(pDialog->sResultPath);
	if ( pDialog->sPendingSavePath != NULL ) xrtFree(pDialog->sPendingSavePath);
	__xuiFileDialogFreeFilters(pDialog);

    if(pDialog->bOwnedFont)xuiInternalCleanupAdd(&receipt,xuiInternalFontRelease(context,pDialog->pFont));
    xui_callback_owner_t* slots[]={&pDialog->tResultOwner,&pDialog->tContextOwner,&pDialog->tWindowEventOwner,&pDialog->tPathBlurOwner};
    for(unsigned i=0;i<sizeof(slots)/sizeof(*slots);++i)xuiInternalCleanupAdd(&receipt,xuiInternalCallbackOwnerDropOutcome(context,slots[i],receipt.status,receipt.error));
    pDialog->iMagic=0;xrtFree(pDialog);return xuiInternalCleanupEnd(context,&receipt);
}
static const xui_owned_manager_ops_t g_xuiFileDialogOwnedOps={__xuiFileDialogTrace,__xuiFileDialogReady,__xuiFileDialogPrepare,__xuiFileDialogCloseParts,__xuiFileDialogFinalize};
XUI_API int xuiFileDialogDestroyOwnerChecked(xui_file_dialog dialog,bool* consumed)
{
    if(!consumed)return XUI_ERROR_INVALID_ARGUMENT;
    *consumed=false;if(!dialog || dialog->iMagic!=XUI_FILE_DIALOG_MAGIC)return XUI_ERROR_INVALID_ARGUMENT;
    if(dialog->tOwned.pending)return XUI_OK;
    xui_manager_scope_t scope={0};int status=xuiInternalManagerScopeBegin(&dialog->tOwned,&scope);if(status!=XUI_OK)return status;
    status=xuiInternalManagerRequestClose(&dialog->tOwned);*consumed=status==XUI_OK;
    return xuiInternalManagerScopeEnd(&scope,status);
}
XUI_API int xuiFileDialogDestroyChecked(xui_file_dialog dialog)
{bool consumed=false;return xuiFileDialogDestroyOwnerChecked(dialog,&consumed);}
XUI_API void xuiFileDialogDestroy(xui_file_dialog dialog)
{if(dialog && dialog->iMagic==XUI_FILE_DIALOG_MAGIC)(void)xuiFileDialogDestroyChecked(dialog);}
XUI_API xui_context xuiFileDialogGetContext(xui_file_dialog dialog)
{
    if(xuiInternalManagerReadStatus(dialog ? &dialog->tOwned:NULL)!=XUI_OK)return NULL;
    return __xuiFileDialogValid(dialog) ? dialog->pContext:NULL;
}
XUI_API int xuiFileDialogLifetimeWatch(xui_file_dialog dialog,xui_lifetime_link_t* link,xui_lifetime_invalidate_proc invalidate,void* user)
{return __xuiFileDialogValid(dialog) ? xuiInternalManagerWatch(&dialog->tOwned,link,invalidate,user):XUI_ERROR_INVALID_ARGUMENT;}

static int __xuiFileDialogShowState(xui_file_dialog pDialog, int bExpectedOpen, int iRet)
{
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiInternalManagerReadStatus(&pDialog->tOwned);
	if ( iRet != XUI_OK ) return iRet;
	if ( !xuiInternalWidgetIsValid(pDialog->pWindow) ) return XUI_ERROR_INVALID_STATE;
	if ( pDialog->bOpen != bExpectedOpen ) return bExpectedOpen ? XUI_ERROR_INVALID_STATE : XUI_ERROR_BUSY;
	return XUI_OK;
}

static int __xuiFileDialogCreateAndOpen(xui_context context, xui_file_dialog* output,
	const xui_file_dialog_desc_t* desc)
{
	xui_call_scope_t construction = {0};
	int status = xuiCallScopeBegin(context, &construction);
	if ( status != XUI_OK ) return status;
	xui_file_dialog dialog = NULL;
	status = xuiFileDialogCreate(context, &dialog, desc);
	if ( status != XUI_OK ) {
		xerror* first = xrtTakeError();
		status = xuiInternalCallScopeEndOutcome(&construction, status, &first);
		xrtSetErrorTake(first);
		return status;
	}
	xui_lifetime_link_t watch = {0};
	bool alive = true;
	status = xuiFileDialogLifetimeWatch(dialog, &watch, __xuiFileDialogInvalidated, &alive);
	if ( status == XUI_OK ) status = __xuiFileDialogShowState(dialog, 1, xuiFileDialogSetOpen(dialog, 1));
	return __xuiFileDialogConstructorEnd(&construction, status, &watch, &alive, dialog, output);
}

XUI_API int xuiFileDialogShow(xui_context pContext, xui_file_dialog* ppDialog,
	const xui_file_dialog_desc_t* pDesc)
{
	xui_file_dialog pDialog;
	xui_font pFont;
	char* sNewFileName;
	char* sOldFileName;
	int iMode;
	int iRet;

	if ( ppDialog == NULL || !xuiInternalContextIsValid(pContext) ||
	     !__xuiFileDialogDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	pDialog = *ppDialog;
	if ( pDialog == NULL ) return __xuiFileDialogCreateAndOpen(pContext, ppDialog, pDesc);
	if ( !__xuiFileDialogValid(pDialog) || pDialog->pContext != pContext ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	xui_manager_scope_t managerCall = {0};
	iRet = xuiInternalManagerScopeBegin(&pDialog->tOwned, &managerCall);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiFileDialogShowState(pDialog, 0, XUI_OK);
	if ( iRet != XUI_OK ) XUI_FILE_DIALOG_STATUS_RETURN(iRet);
	if ( pDesc == NULL ) {
		iRet = xuiFileDialogSetOpen(pDialog, 1);
		XUI_FILE_DIALOG_STATUS_RETURN(__xuiFileDialogShowState(pDialog, 1, iRet));
	}
	iMode = pDesc->iMode != 0 ? pDesc->iMode : pDialog->iMode;
	pFont = pDesc->pFont != NULL ? pDesc->pFont : pDialog->pFont;
	if ( iMode != pDialog->iMode || pFont != pDialog->pFont ) XUI_FILE_DIALOG_STATUS_RETURN(XUI_ERROR_INVALID_STATE);
	if ( pDesc->sTitle != NULL ) {
		iRet = __xuiFileDialogShowState(pDialog, 0, xuiWindowSetTitle(pDialog->pWindow, pDesc->sTitle));
		if ( iRet != XUI_OK ) XUI_FILE_DIALOG_STATUS_RETURN(iRet);
	}
	sNewFileName = NULL;
	if ( pDesc->sFileName != NULL && iMode != XUI_FILE_DIALOG_MODE_SELECT_FOLDER ) {
		sNewFileName = xrtStrDup(pDesc->sFileName);
		if ( sNewFileName == NULL ) XUI_FILE_DIALOG_STATUS_RETURN(XUI_ERROR_OUT_OF_MEMORY);
	}
	/* A directory change clears the old open-file name. Install the new name after it. */
	if ( pDesc->sFilter != NULL )
		iRet = __xuiFileDialogShowState(pDialog, 0, __xuiFileDialogSetFilter(pDialog, pDesc->sFilter, pDesc->sInitialDir));
	else if ( pDesc->sInitialDir != NULL )
		iRet = __xuiFileDialogShowState(pDialog, 0, __xuiFileDialogSetDirectory(pDialog, pDesc->sInitialDir, NULL));
	if ( iRet == XUI_OK && sNewFileName != NULL ) {
		iRet = __xuiFileDialogShowState(pDialog, 0, __xuiFileDialogSetNameText(pDialog, sNewFileName));
		/* A filename supplied for the new session takes priority over the old row. */
		if ( iRet == XUI_OK )
			iRet = __xuiFileDialogShowState(pDialog, 0, __xuiFileDialogClearSelection(pDialog));
	}
	if ( iRet != XUI_OK ) {
		if ( sNewFileName != NULL ) xrtFree(sNewFileName);
		XUI_FILE_DIALOG_STATUS_RETURN(__xuiFileDialogListingResult(iRet));
	}
	if ( sNewFileName != NULL ) {
		sOldFileName = pDialog->sFileName;
		pDialog->sFileName = sNewFileName;
		if ( sOldFileName != NULL ) xrtFree(sOldFileName);
	}
	if ( pDesc->fWidth > 0.0f ) pDialog->fWidth = pDesc->fWidth;
	if ( pDesc->fHeight > 0.0f ) pDialog->fHeight = pDesc->fHeight;
	iRet = __xuiFileDialogShowState(pDialog, 0, __xuiFileDialogLayoutInitial(pDialog));
	if ( iRet == XUI_OK )
		iRet = __xuiFileDialogShowState(pDialog, 0, xuiFileDialogSetResult(pDialog, pDesc->onResult, pDesc->pResultUser));
	if ( iRet == XUI_OK )
		iRet = __xuiFileDialogShowState(pDialog, 0, xuiFileDialogSetModal(pDialog, pDesc->bModal));
	if ( iRet == XUI_OK )
		iRet = __xuiFileDialogShowState(pDialog, 1, xuiFileDialogSetOpen(pDialog, 1));
	XUI_FILE_DIALOG_STATUS_RETURN(iRet);
}

#if defined(XUI_FILE_DIALOG_TEST)
XUI_API int xuiFileDialogTestSetBreadcrumb(xui_file_dialog pDialog, const char* sPath)
{
	return __xuiFileDialogSetBreadcrumb(pDialog, sPath);
}

XUI_API int xuiFileDialogTestPathRootLen(const char* sPath)
{
	return __xuiFileDialogPathRootLen(sPath);
}

XUI_API int xuiFileDialogTestParentDir(const char* sPath, char* sBuffer, size_t iCapacity)
{
	char* sParent;
	size_t iLen;

	if ( sBuffer == NULL || iCapacity == 0u ) return XUI_ERROR_INVALID_ARGUMENT;
	sParent = __xuiFileDialogParentDir(sPath);
	if ( sParent == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	iLen = strlen(sParent);
	if ( iLen >= iCapacity ) {
		xrtFree(sParent);
		return XUI_ERROR_LIMIT_EXCEEDED;
	}
	memcpy(sBuffer, sParent, iLen + 1u);
	xrtFree(sParent);
	return XUI_OK;
}

XUI_API int xuiFileDialogTestPathTipOpen(xui_file_dialog pDialog)
{
	return __xuiFileDialogValid(pDialog) && pDialog->pPathTip != NULL &&
		xuiMsgTipIsOpen(pDialog->pPathTip);
}
#endif

static int __xuiFileDialogCreateShown(xui_context context,xui_file_dialog* output,const xui_file_dialog_desc_t* source,int mode)
{
    if(!output)return XUI_ERROR_INVALID_ARGUMENT;
    *output=NULL;if(!__xuiFileDialogDescValid(source))return XUI_ERROR_INVALID_ARGUMENT;
    xui_file_dialog_desc_t desc=source ? *source:(xui_file_dialog_desc_t){0};desc.iSize=sizeof(desc);desc.iMode=mode;desc.bModal=1;
    return __xuiFileDialogCreateAndOpen(context,output,&desc);
}
XUI_API int xuiOpenFileDialog(xui_context context,xui_file_dialog* output,const xui_file_dialog_desc_t* source)
{return __xuiFileDialogCreateShown(context,output,source,XUI_FILE_DIALOG_MODE_OPEN_FILE);}
XUI_API int xuiSaveFileDialog(xui_context context,xui_file_dialog* output,const xui_file_dialog_desc_t* source)
{return __xuiFileDialogCreateShown(context,output,source,XUI_FILE_DIALOG_MODE_SAVE_FILE);}
XUI_API int xuiSelectFolderDialog(xui_context context,xui_file_dialog* output,const xui_file_dialog_desc_t* source)
{return __xuiFileDialogCreateShown(context,output,source,XUI_FILE_DIALOG_MODE_SELECT_FOLDER);}

XUI_API int xuiFileDialogSetOpen(xui_file_dialog pDialog, int bOpen)
{
    xui_manager_scope_t managerCall={0};
    int admission=pDialog ? xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall):XUI_ERROR_INVALID_ARGUMENT;
    if(admission!=XUI_OK)return admission;
	int bNewOpen;
	int iRet;

	if ( !__xuiFileDialogValid(pDialog) ) {
		XUI_FILE_DIALOG_STATUS_RETURN(XUI_ERROR_INVALID_ARGUMENT);
	}
	bNewOpen = bOpen ? 1 : 0;
	if ( pDialog->bOpen == bNewOpen ) {
		if ( bNewOpen ) {
			iRet = xuiWindowSetOpen(pDialog->pWindow, 1);
			iRet = __xuiFileDialogShowState(pDialog, 1, iRet);
			if ( iRet == XUI_OK ) iRet = __xuiFileDialogApplyOverlay(pDialog);
			XUI_FILE_DIALOG_STATUS_RETURN(iRet);
		}
		XUI_FILE_DIALOG_STATUS_RETURN(XUI_OK);
	}
	iRet = __xuiFileDialogResetTransientState(pDialog);
	if ( iRet != XUI_OK ) XUI_FILE_DIALOG_STATUS_RETURN(iRet);
	if ( !bNewOpen && pDialog->pOverwriteBox != NULL && xuiMsgBoxIsOpen(pDialog->pOverwriteBox) ) {
		iRet = xuiMsgBoxSetOpen(pDialog->pOverwriteBox, 0);
		if ( iRet != XUI_OK ) XUI_FILE_DIALOG_STATUS_RETURN(iRet);
	}
	if ( bNewOpen ) {
		iRet = __xuiFileDialogSaveReturnFocus(pDialog);
		if ( iRet != XUI_OK ) XUI_FILE_DIALOG_STATUS_RETURN(iRet);
		pDialog->bOpen = 1;
		/* Prepare the modal focus scope before Window activation so nested
		 * dialogs can receive focus above an existing modal surface. */
		iRet = __xuiFileDialogApplyOverlay(pDialog);
		int iState = __xuiFileDialogShowState(pDialog, 1, XUI_OK);
		if ( iState != XUI_OK ) XUI_FILE_DIALOG_STATUS_RETURN(iRet != XUI_OK ? iRet : iState);
		if ( iRet == XUI_OK ) iRet = xuiWindowSetOpen(pDialog->pWindow, 1);
		iState = __xuiFileDialogShowState(pDialog, 1, XUI_OK);
		if ( iState != XUI_OK ) XUI_FILE_DIALOG_STATUS_RETURN(iRet != XUI_OK ? iRet : iState);
		if ( iRet != XUI_OK ) {
			pDialog->bOpen = 0;
			(void)__xuiFileDialogTakeReturnFocus(pDialog);
			(void)__xuiFileDialogApplyOverlay(pDialog);
			(void)xuiWindowSetOpen(pDialog->pWindow, 0);
			XUI_FILE_DIALOG_STATUS_RETURN(iRet);
		}
	} else {
		iRet = xuiWindowSetOpen(pDialog->pWindow, 0);
		if ( iRet != XUI_OK || !__xuiFileDialogValid(pDialog) ) XUI_FILE_DIALOG_STATUS_RETURN(iRet);
		pDialog->bOpen = 0;
		iRet = __xuiFileDialogApplyOverlay(pDialog);
		if ( iRet != XUI_OK ) {
			pDialog->bOpen = 1;
			(void)xuiWindowSetOpen(pDialog->pWindow, 1);
			(void)__xuiFileDialogApplyOverlay(pDialog);
			XUI_FILE_DIALOG_STATUS_RETURN(iRet);
		}
	}
	if ( bNewOpen ) {
		int bSave = pDialog->iMode == XUI_FILE_DIALOG_MODE_SAVE_FILE;
		xui_widget pInitialFocus = bSave ? pDialog->pNameInput : pDialog->pFileList;
		if ( xuiWidgetGetEffectiveFocusable(pInitialFocus) &&
		     xuiInternalInputFocusAllowed(pDialog->pContext, pInitialFocus) ) {
			iRet = xuiSetFocusWidget(pDialog->pContext, pInitialFocus);
			int iState = __xuiFileDialogShowState(pDialog, 1, XUI_OK);
			if ( iState != XUI_OK ) XUI_FILE_DIALOG_STATUS_RETURN(iRet != XUI_OK ? iRet : iState);
			if ( iRet == XUI_OK && bSave ) iRet = xuiInputSelectAll(pInitialFocus);
		}
		if ( iRet != XUI_OK ) {
			pDialog->bOpen = 0;
			(void)__xuiFileDialogTakeReturnFocus(pDialog);
			(void)__xuiFileDialogApplyOverlay(pDialog);
			(void)xuiWindowSetOpen(pDialog->pWindow, 0);
			XUI_FILE_DIALOG_STATUS_RETURN(iRet);
		}
	}
	if ( bNewOpen ) {
		++pDialog->iSubmitRevision;
		pDialog->iResult = XUI_FILE_DIALOG_RESULT_NONE;
		if ( pDialog->sResultPath != NULL ) {
			xrtFree(pDialog->sResultPath);
			pDialog->sResultPath = NULL;
		}
		if ( pDialog->sPendingSavePath != NULL ) {
			xrtFree(pDialog->sPendingSavePath);
			pDialog->sPendingSavePath = NULL;
		}
	} else if ( __xuiFileDialogValid(pDialog) && !pDialog->bOpen ) {
		++pDialog->iSubmitRevision;
		xui_context pContext = pDialog->pContext;
		xui_widget pFocus = __xuiFileDialogTakeReturnFocus(pDialog);
		/* Do not override focus chosen while the modal was being dismissed. */
		if ( pDialog->bModal && xuiGetFocusWidget(pContext) == NULL &&
		     xuiInternalInputFocusAllowed(pContext, pFocus) && xuiWidgetIsAttachedToContext(pFocus) )
			(void)xuiSetFocusWidget(pContext, pFocus);
	}
	XUI_FILE_DIALOG_STATUS_RETURN(XUI_OK);
}

XUI_API int xuiFileDialogIsOpen(xui_file_dialog pDialog)
{
    int readStatus=xuiInternalManagerReadStatus(pDialog ? &pDialog->tOwned:NULL);
    if(readStatus!=XUI_OK)return 0;
	return (__xuiFileDialogValid(pDialog) ? pDialog->bOpen : 0);
}

XUI_API int xuiFileDialogSetModal(xui_file_dialog pDialog, int bModal)
{
    xui_manager_scope_t managerCall={0};
    int admission=pDialog ? xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall):XUI_ERROR_INVALID_ARGUMENT;
    if(admission!=XUI_OK)return admission;
	int bOldModal;
	int iRet;

	if ( !__xuiFileDialogValid(pDialog) ) XUI_FILE_DIALOG_STATUS_RETURN(XUI_ERROR_INVALID_ARGUMENT);
	bModal = bModal ? 1 : 0;
	if ( pDialog->bModal == bModal ) XUI_FILE_DIALOG_STATUS_RETURN(XUI_OK);
	bOldModal = pDialog->bModal;
	pDialog->bModal = bModal;
	iRet = __xuiFileDialogApplyOverlay(pDialog);
	if ( iRet != XUI_OK ) {
		pDialog->bModal = bOldModal;
		(void)__xuiFileDialogApplyOverlay(pDialog);
		XUI_FILE_DIALOG_STATUS_RETURN(iRet);
	}
	XUI_FILE_DIALOG_STATUS_RETURN(XUI_OK);
}

XUI_API int xuiFileDialogIsModal(xui_file_dialog pDialog)
{
    int readStatus=xuiInternalManagerReadStatus(pDialog ? &pDialog->tOwned:NULL);
    if(readStatus!=XUI_OK)return 0;
	return (__xuiFileDialogValid(pDialog) ? pDialog->bModal : 0);
}

XUI_API int xuiFileDialogSetResultOwned(xui_file_dialog dialog,xui_file_dialog_result_proc callback,void* user,const xui_callback_owner_t* incoming)
{
    if(!__xuiFileDialogValid(dialog))return XUI_ERROR_INVALID_ARGUMENT;
    xui_manager_callback_update_t update={0};int status=xuiInternalManagerCallbackUpdateBegin(&dialog->tOwned,&dialog->tResultOwner,callback!=NULL,incoming,&update);
    if(status!=XUI_OK)return status;
    dialog->onResult=callback;dialog->pResultUser=user;xuiInternalManagerCallbackUpdatePublish(&update);
    return xuiInternalManagerCallbackUpdateEnd(&update,XUI_OK);
}
XUI_API int xuiFileDialogSetResult(xui_file_dialog dialog,xui_file_dialog_result_proc callback,void* user)
{return xuiFileDialogSetResultOwned(dialog,callback,user,NULL);}
XUI_API int xuiFileDialogSetContextMenuOwned(xui_file_dialog dialog,xui_file_dialog_context_proc callback,void* user,const xui_callback_owner_t* incoming)
{
    if(!__xuiFileDialogValid(dialog))return XUI_ERROR_INVALID_ARGUMENT;
    xui_manager_callback_update_t update={0};int status=xuiInternalManagerCallbackUpdateBegin(&dialog->tOwned,&dialog->tContextOwner,callback!=NULL,incoming,&update);
    if(status!=XUI_OK)return status;
    dialog->onContext=callback;dialog->pContextUser=user;xuiInternalManagerCallbackUpdatePublish(&update);
    return xuiInternalManagerCallbackUpdateEnd(&update,XUI_OK);
}
XUI_API int xuiFileDialogSetContextMenu(xui_file_dialog dialog,xui_file_dialog_context_proc callback,void* user)
{return xuiFileDialogSetContextMenuOwned(dialog,callback,user,NULL);}

static int __xuiFileDialogApplyFilter(xui_file_dialog pDialog, const char* sFilter, const char* sInitialDir)
{
	xui_file_dialog_t tOldFilters;
	int iRestore;
	int iRet;

	if ( !__xuiFileDialogValid(pDialog) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	memset(&tOldFilters, 0, sizeof(tOldFilters));
	tOldFilters.arrFilterNames = pDialog->arrFilterNames;
	tOldFilters.arrFilterPatterns = pDialog->arrFilterPatterns;
	tOldFilters.iFilterCount = pDialog->iFilterCount;
	tOldFilters.iFilterCapacity = pDialog->iFilterCapacity;
	tOldFilters.iSelectedFilter = pDialog->iSelectedFilter;
	tOldFilters.sFilter = pDialog->sFilter;
	pDialog->arrFilterNames = NULL;
	pDialog->arrFilterPatterns = NULL;
	pDialog->iFilterCount = 0;
	pDialog->iFilterCapacity = 0;
	pDialog->iSelectedFilter = -1;
	pDialog->sFilter = NULL;
	iRet = __xuiFileDialogSetFilters(pDialog, sFilter);
	if ( iRet == XUI_OK && pDialog->pFilterCombo != NULL ) {
		iRet = xuiComboBoxSetItems(pDialog->pFilterCombo,
			(const char**)pDialog->arrFilterNames, pDialog->iFilterCount);
		if ( iRet == XUI_OK ) {
			iRet = xuiComboBoxSetSelected(pDialog->pFilterCombo, pDialog->iSelectedFilter);
		}
	}
	/* Reopening with a new location must not enumerate the previous one.
	 * Keep the old filters until the requested listing succeeds. */
	if ( iRet == XUI_OK ) {
		iRet = sInitialDir != NULL ? __xuiFileDialogApplyDirectory(pDialog, sInitialDir, NULL) :
			__xuiFileDialogRefreshInternal(pDialog, 0, NULL);
	}
	if ( iRet == XUI_OK || iRet == XUI_FILE_DIALOG_LIST_SUPERSEDED ) {
		__xuiFileDialogFreeFilters(&tOldFilters);
		if ( tOldFilters.sFilter != NULL ) xrtFree(tOldFilters.sFilter);
		return iRet;
	}
	__xuiFileDialogFreeFilters(pDialog);
	if ( pDialog->sFilter != NULL ) xrtFree(pDialog->sFilter);
	pDialog->arrFilterNames = tOldFilters.arrFilterNames;
	pDialog->arrFilterPatterns = tOldFilters.arrFilterPatterns;
	pDialog->iFilterCount = tOldFilters.iFilterCount;
	pDialog->iFilterCapacity = tOldFilters.iFilterCapacity;
	pDialog->iSelectedFilter = tOldFilters.iSelectedFilter;
	pDialog->sFilter = tOldFilters.sFilter;
	if ( pDialog->pFilterCombo != NULL ) {
		iRestore = xuiComboBoxSetItems(pDialog->pFilterCombo,
			(const char**)pDialog->arrFilterNames, pDialog->iFilterCount);
		if ( iRestore == XUI_OK ) {
			(void)xuiComboBoxSetSelected(pDialog->pFilterCombo, pDialog->iSelectedFilter);
		}
	}
	return iRet;
}

static int __xuiFileDialogSetFilter(xui_file_dialog pDialog, const char* sFilter, const char* sInitialDir)
{
    xui_manager_scope_t managerCall={0};
    int admission=pDialog ? xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall):XUI_ERROR_INVALID_ARGUMENT;
    if(admission!=XUI_OK)return admission;
	return __xuiFileDialogEndListingScope(&managerCall, __xuiFileDialogApplyFilter(pDialog, sFilter, sInitialDir));
}

XUI_API int xuiFileDialogSetFilter(xui_file_dialog pDialog, const char* sFilter)
{
	return __xuiFileDialogListingResult(__xuiFileDialogSetFilter(pDialog, sFilter, NULL));
}

XUI_API const char* xuiFileDialogGetFilter(xui_file_dialog pDialog)
{
    int readStatus=xuiInternalManagerReadStatus(pDialog ? &pDialog->tOwned:NULL);
    if(readStatus!=XUI_OK)return NULL;
	return (__xuiFileDialogValid(pDialog) && pDialog->sFilter != NULL ? pDialog->sFilter : "");
}

static int __xuiFileDialogApplyDirectory(xui_file_dialog pDialog, const char* sDir, int* piPathFailure)
{
	xui_file_dialog_t tEntries;
	char* sNewDir;
	char* sOldDir;
	char* sOldName;
	float fOldScrollY = 0.0f;
	int bChanged;
	int iRet;

	if ( !__xuiFileDialogValid(pDialog) || sDir == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	/* The argument may point into the directory, address input, Places or a row. */
	sNewDir = xrtStrDup(sDir);
	if ( sNewDir == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	const uint64_t iRevision = pDialog->iSubmitRevision;
	bool bExists = sNewDir[0] == 0 || xrtDirExists((str)sNewDir);
	if ( !__xuiFileDialogListingCurrent(pDialog, iRevision) ) {
		xrtFree(sNewDir);
		xrtClearError();
		return XUI_FILE_DIALOG_LIST_SUPERSEDED;
	}
	if ( !bExists ) {
		xrtFree(sNewDir);
		if ( piPathFailure != NULL ) *piPathFailure = XUI_ERROR_FILE_NOT_FOUND;
		return XUI_ERROR_FILE_NOT_FOUND;
	}
	if ( pDialog->tRoots.iRootCount == 0 ) {
		iRet = __xuiFileDialogBuildRoots(pDialog, NULL);
		if ( !__xuiFileDialogListingCurrent(pDialog, iRevision) ) {
			xrtClearError();
			iRet = XUI_FILE_DIALOG_LIST_SUPERSEDED;
		}
		if ( iRet != XUI_OK ) {
			xrtFree(sNewDir);
			return iRet;
		}
	}
	iRet = __xuiFileDialogBuildEntries(pDialog, sNewDir, iRevision, &tEntries);
	if ( iRet != XUI_OK ) {
		xrtFree(sNewDir);
		__xuiFileDialogSetPathFailure(piPathFailure, iRet);
		return iRet;
	}
	bChanged = pDialog->sCurrentDir == NULL || strcmp(pDialog->sCurrentDir, sNewDir) != 0;
	sOldName = NULL;
	if ( bChanged && pDialog->iMode != XUI_FILE_DIALOG_MODE_SAVE_FILE ) {
		sOldName = xrtStrDup(xuiInputGetText(pDialog->pNameInput));
		if ( sOldName == NULL ) {
			xrtFree(sNewDir);
			__xuiFileDialogReleaseEntryStorage(&tEntries);
			return XUI_ERROR_OUT_OF_MEMORY;
		}
	}
	sOldDir = pDialog->sCurrentDir;
	pDialog->sCurrentDir = sNewDir;
	iRet = xuiInputSetText(pDialog->pPathInput, sNewDir);
	if ( iRet == XUI_OK ) iRet = xuiInputSetError(pDialog->pPathInput, 0);
	if ( iRet == XUI_OK ) iRet = xuiInputSetError(pDialog->pNameInput, 0);
	if ( iRet == XUI_OK ) iRet = __xuiFileDialogUpdateBreadcrumb(pDialog);
	if ( iRet == XUI_OK ) iRet = __xuiFileDialogSyncRootSelection(pDialog, false);
	if ( iRet == XUI_OK && sOldName != NULL ) iRet = __xuiFileDialogSetNameText(pDialog, "");
	if ( iRet == XUI_OK && bChanged ) {
		/* A different directory starts at the top. Reset before publishing its rows. */
		fOldScrollY = xuiListViewGetScroll(pDialog->pFileList);
		if ( fOldScrollY > 0.0f ) iRet = xuiListViewSetScroll(pDialog->pFileList, 0.0f);
	}
	if ( iRet == XUI_OK ) iRet = __xuiFileDialogReplaceEntries(pDialog, &tEntries);
	if ( iRet != XUI_OK ) {
		pDialog->sCurrentDir = sOldDir;
		(void)xuiInputSetText(pDialog->pPathInput, sOldDir != NULL ? sOldDir : "");
		(void)__xuiFileDialogUpdateBreadcrumb(pDialog);
		(void)__xuiFileDialogSyncRootSelection(pDialog, false);
		if ( sOldName != NULL ) (void)__xuiFileDialogSetNameText(pDialog, sOldName);
		if ( fOldScrollY > 0.0f ) (void)xuiListViewSetScroll(pDialog->pFileList, fOldScrollY);
		xrtFree(sNewDir);
		if ( sOldName != NULL ) xrtFree(sOldName);
		__xuiFileDialogReleaseEntryStorage(&tEntries);
		return iRet;
	}
	if ( sOldDir != NULL ) xrtFree(sOldDir);
	if ( sOldName != NULL ) xrtFree(sOldName);
	__xuiFileDialogReleaseEntryStorage(&tEntries);
	return XUI_OK;
}

static int __xuiFileDialogSetDirectory(xui_file_dialog pDialog, const char* sDir, int* piPathFailure)
{
    xui_manager_scope_t managerCall={0};
    int admission=pDialog ? xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall):XUI_ERROR_INVALID_ARGUMENT;
    if(admission!=XUI_OK)return admission;
	return __xuiFileDialogEndListingScope(&managerCall, __xuiFileDialogApplyDirectory(pDialog, sDir, piPathFailure));
}

XUI_API int xuiFileDialogSetDirectory(xui_file_dialog pDialog, const char* sDir)
{
	return __xuiFileDialogListingResult(__xuiFileDialogSetDirectory(pDialog, sDir, NULL));
}

XUI_API const char* xuiFileDialogGetDirectory(xui_file_dialog pDialog)
{
    int readStatus=xuiInternalManagerReadStatus(pDialog ? &pDialog->tOwned:NULL);
    if(readStatus!=XUI_OK)return NULL;
	return (__xuiFileDialogValid(pDialog) && pDialog->sCurrentDir != NULL ? pDialog->sCurrentDir : "");
}

static int __xuiFileDialogGoUp(xui_file_dialog pDialog, int bInteractive)
{
	char* sParent;
	int iPathFailure = XUI_OK;
	int iRet;

	if ( !__xuiFileDialogValid(pDialog) || pDialog->sCurrentDir == NULL ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( pDialog->sCurrentDir[0] == 0 ) {
		return XUI_OK;
	}
	sParent = __xuiFileDialogParentDir(pDialog->sCurrentDir);
	if ( sParent == NULL ) {
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	iRet = __xuiFileDialogSetDirectory(pDialog, sParent, bInteractive ? &iPathFailure : NULL);
	if ( bInteractive ) iRet = __xuiFileDialogNavigationOutcome(pDialog, sParent, iRet, iPathFailure);
	xrtFree(sParent);
	return iRet;
}

XUI_API int xuiFileDialogGoUp(xui_file_dialog pDialog)
{
    xui_manager_scope_t managerCall={0};
    int admission=pDialog ? xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall):XUI_ERROR_INVALID_ARGUMENT;
    if(admission!=XUI_OK)return admission;
	XUI_FILE_DIALOG_STATUS_RETURN(__xuiFileDialogListingResult(__xuiFileDialogGoUp(pDialog, 0)));
}

static int __xuiFileDialogRefreshInternal(xui_file_dialog pDialog, int bRefreshRoots, int* piPathFailure)
{
	xui_file_dialog_t tEntries;
	int bRootsChanged = 0;
	int iRet;

	if ( !__xuiFileDialogValid(pDialog) ) {
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	if ( bRefreshRoots || pDialog->tRoots.iRootCount == 0 ) {
		iRet = __xuiFileDialogBuildRoots(pDialog, &bRootsChanged);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( bRootsChanged ) {
		iRet = __xuiFileDialogSyncRootSelection(pDialog, false);
		if ( iRet != XUI_OK ) return iRet;
	}
	const uint64_t iRevision = pDialog->iSubmitRevision;
	char* sDir = xrtStrDup(pDialog->sCurrentDir != NULL ? pDialog->sCurrentDir : "");
	if ( sDir == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	iRet = __xuiFileDialogBuildEntries(pDialog, sDir, iRevision, &tEntries);
	xrtFree(sDir);
	if ( iRet == XUI_OK ) iRet = __xuiFileDialogReplaceEntries(pDialog, &tEntries);
	else __xuiFileDialogSetPathFailure(piPathFailure, iRet);
	__xuiFileDialogReleaseEntryStorage(&tEntries);
	return iRet;
}

XUI_API int xuiFileDialogRefresh(xui_file_dialog pDialog)
{
    xui_manager_scope_t managerCall={0};
    int admission=pDialog ? xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall):XUI_ERROR_INVALID_ARGUMENT;
    if(admission!=XUI_OK)return admission;
	XUI_FILE_DIALOG_STATUS_RETURN(__xuiFileDialogListingResult(__xuiFileDialogRefreshInternal(pDialog, 1, NULL)));
}

XUI_API int xuiFileDialogSelectIndex(xui_file_dialog pDialog, int iIndex)
{
    xui_manager_scope_t managerCall={0};
    int admission=pDialog ? xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall):XUI_ERROR_INVALID_ARGUMENT;
    if(admission!=XUI_OK)return admission;
	int iOldIndex;
	int iRet;

	if ( !__xuiFileDialogValid(pDialog) || iIndex < 0 || iIndex >= pDialog->iEntryCount ) {
		XUI_FILE_DIALOG_STATUS_RETURN(XUI_ERROR_INVALID_ARGUMENT);
	}
	iOldIndex = pDialog->iSelectedEntry;
	pDialog->iSelectedEntry = iIndex;
	iRet = xuiListViewSetSelected(pDialog->pFileList, iIndex);
	if ( iRet == XUI_OK ) iRet = __xuiFileDialogSetSelectedName(pDialog, iIndex);
	if ( iRet != XUI_OK ) {
		pDialog->iSelectedEntry = iOldIndex;
		(void)xuiListViewSetSelected(pDialog->pFileList, iOldIndex);
	}
	XUI_FILE_DIALOG_STATUS_RETURN(iRet);
}

XUI_API int xuiFileDialogCommit(xui_file_dialog pDialog)
{
    xui_manager_scope_t managerCall={0};
    int admission=pDialog ? xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall):XUI_ERROR_INVALID_ARGUMENT;
    if(admission!=XUI_OK)return admission;
	const char* sName;
	char* sPath;
	xui_file_dialog_entry_t* pEntry;
	int iRet;

	if ( !__xuiFileDialogValid(pDialog) ) {
		XUI_FILE_DIALOG_STATUS_RETURN(XUI_ERROR_INVALID_ARGUMENT);
	}
	if ( pDialog->iMode == XUI_FILE_DIALOG_MODE_SELECT_FOLDER ) {
		XUI_FILE_DIALOG_STATUS_RETURN(__xuiFileDialogCommitFolder(pDialog, false));
	}
	if ( pDialog->iSelectedEntry >= 0 && pDialog->iSelectedEntry < pDialog->iEntryCount ) {
		pEntry = &pDialog->arrEntries[pDialog->iSelectedEntry];
		if ( pEntry->bDir ) {
			XUI_FILE_DIALOG_STATUS_RETURN(xuiFileDialogSetDirectory(pDialog, pEntry->sPath));
		}
		if ( pDialog->iMode == XUI_FILE_DIALOG_MODE_SAVE_FILE ) {
			XUI_FILE_DIALOG_STATUS_RETURN(__xuiFileDialogCommitSavePath(pDialog, pEntry->sPath));
		} else {
			XUI_FILE_DIALOG_STATUS_RETURN(__xuiFileDialogFinishWithPath(pDialog, pEntry->sPath));
		}
	} else {
		sName = xuiInputGetText(pDialog->pNameInput);
		if ( pDialog->iMode == XUI_FILE_DIALOG_MODE_SAVE_FILE ) {
			XUI_FILE_DIALOG_STATUS_RETURN(__xuiFileDialogCommitSaveName(pDialog, sName));
		}
		sPath = NULL;
		iRet = __xuiFileDialogBuildCurrentPath(pDialog, sName, &sPath);
		if ( iRet != XUI_OK ) XUI_FILE_DIALOG_STATUS_RETURN(iRet);
		if ( xrtDirExists((str)sPath) ) {
			iRet = xuiFileDialogSetDirectory(pDialog, sPath);
			xrtFree(sPath);
			XUI_FILE_DIALOG_STATUS_RETURN(iRet);
		}
		iRet = __xuiFileDialogFinishWithPath(pDialog, sPath);
		xrtFree(sPath);
		XUI_FILE_DIALOG_STATUS_RETURN(iRet);
	}
}

XUI_API int xuiFileDialogCancel(xui_file_dialog pDialog)
{
    xui_manager_scope_t managerCall={0};
    int admission=pDialog ? xuiInternalManagerScopeBegin(&pDialog->tOwned,&managerCall):XUI_ERROR_INVALID_ARGUMENT;
    if(admission!=XUI_OK)return admission;
	int iRet;
	if ( !__xuiFileDialogValid(pDialog) ) {
		XUI_FILE_DIALOG_STATUS_RETURN(XUI_ERROR_INVALID_ARGUMENT);
	}
	iRet = xuiFileDialogSetOpen(pDialog, 0);
	if ( iRet != XUI_OK ) XUI_FILE_DIALOG_STATUS_RETURN(iRet);
	XUI_FILE_DIALOG_STATUS_RETURN(__xuiFileDialogNotify(pDialog, XUI_FILE_DIALOG_RESULT_CANCEL));
}

XUI_API int xuiFileDialogGetResult(xui_file_dialog pDialog)
{
    int readStatus=xuiInternalManagerReadStatus(pDialog ? &pDialog->tOwned:NULL);
    if(readStatus!=XUI_OK)return 0;
	return (__xuiFileDialogValid(pDialog) ? pDialog->iResult : XUI_FILE_DIALOG_RESULT_NONE);
}

XUI_API const char* xuiFileDialogGetResultPath(xui_file_dialog pDialog)
{
    int readStatus=xuiInternalManagerReadStatus(pDialog ? &pDialog->tOwned:NULL);
    if(readStatus!=XUI_OK)return NULL;
	return (__xuiFileDialogValid(pDialog) && pDialog->sResultPath != NULL ? pDialog->sResultPath : "");
}

XUI_API xui_widget xuiFileDialogGetWindowWidget(xui_file_dialog pDialog) {
    int readStatus=xuiInternalManagerReadStatus(pDialog ? &pDialog->tOwned:NULL);
    if(readStatus!=XUI_OK)return NULL;
    return (__xuiFileDialogValid(pDialog) ? pDialog->pWindow : NULL); }
XUI_API xui_widget xuiFileDialogGetRootListWidget(xui_file_dialog pDialog) {
    int readStatus=xuiInternalManagerReadStatus(pDialog ? &pDialog->tOwned:NULL);
    if(readStatus!=XUI_OK)return NULL;
    return (__xuiFileDialogValid(pDialog) ? pDialog->pRootList : NULL); }
XUI_API xui_widget xuiFileDialogGetFileListWidget(xui_file_dialog pDialog) {
    int readStatus=xuiInternalManagerReadStatus(pDialog ? &pDialog->tOwned:NULL);
    if(readStatus!=XUI_OK)return NULL;
    return (__xuiFileDialogValid(pDialog) ? pDialog->pFileList : NULL); }
XUI_API xui_widget xuiFileDialogGetPathBreadcrumbWidget(xui_file_dialog pDialog) {
    int readStatus=xuiInternalManagerReadStatus(pDialog ? &pDialog->tOwned:NULL);
    if(readStatus!=XUI_OK)return NULL;
    return (__xuiFileDialogValid(pDialog) ? pDialog->pPathBreadcrumb : NULL); }
XUI_API xui_widget xuiFileDialogGetPathInputWidget(xui_file_dialog pDialog) {
    int readStatus=xuiInternalManagerReadStatus(pDialog ? &pDialog->tOwned:NULL);
    if(readStatus!=XUI_OK)return NULL;
    return (__xuiFileDialogValid(pDialog) ? pDialog->pPathInput : NULL); }
XUI_API xui_widget xuiFileDialogGetNameInputWidget(xui_file_dialog pDialog) {
    int readStatus=xuiInternalManagerReadStatus(pDialog ? &pDialog->tOwned:NULL);
    if(readStatus!=XUI_OK)return NULL;
    return (__xuiFileDialogValid(pDialog) ? pDialog->pNameInput : NULL); }
XUI_API xui_widget xuiFileDialogGetFilterComboWidget(xui_file_dialog pDialog) {
    int readStatus=xuiInternalManagerReadStatus(pDialog ? &pDialog->tOwned:NULL);
    if(readStatus!=XUI_OK)return NULL;
    return (__xuiFileDialogValid(pDialog) ? pDialog->pFilterCombo : NULL); }
XUI_API xui_widget xuiFileDialogGetUpButtonWidget(xui_file_dialog pDialog) {
    int readStatus=xuiInternalManagerReadStatus(pDialog ? &pDialog->tOwned:NULL);
    if(readStatus!=XUI_OK)return NULL;
    return (__xuiFileDialogValid(pDialog) ? pDialog->pUpButton : NULL); }
XUI_API xui_widget xuiFileDialogGetRefreshButtonWidget(xui_file_dialog pDialog) {
    int readStatus=xuiInternalManagerReadStatus(pDialog ? &pDialog->tOwned:NULL);
    if(readStatus!=XUI_OK)return NULL;
    return (__xuiFileDialogValid(pDialog) ? pDialog->pRefreshButton : NULL); }
XUI_API xui_widget xuiFileDialogGetOkButtonWidget(xui_file_dialog pDialog) {
    int readStatus=xuiInternalManagerReadStatus(pDialog ? &pDialog->tOwned:NULL);
    if(readStatus!=XUI_OK)return NULL;
    return (__xuiFileDialogValid(pDialog) ? pDialog->pOkButton : NULL); }
XUI_API xui_widget xuiFileDialogGetCancelButtonWidget(xui_file_dialog pDialog) {
    int readStatus=xuiInternalManagerReadStatus(pDialog ? &pDialog->tOwned:NULL);
    if(readStatus!=XUI_OK)return NULL;
    return (__xuiFileDialogValid(pDialog) ? pDialog->pCancelButton : NULL); }
XUI_API xui_msgbox xuiFileDialogGetOverwriteMsgBox(xui_file_dialog pDialog) {
    int readStatus=xuiInternalManagerReadStatus(pDialog ? &pDialog->tOwned:NULL);
    if(readStatus!=XUI_OK)return NULL;
    return (__xuiFileDialogValid(pDialog) ? pDialog->pOverwriteBox : NULL); }
XUI_API int xuiFileDialogGetFilterCount(xui_file_dialog pDialog) {
    int readStatus=xuiInternalManagerReadStatus(pDialog ? &pDialog->tOwned:NULL);
    if(readStatus!=XUI_OK)return 0;
    return (__xuiFileDialogValid(pDialog) ? pDialog->iFilterCount : 0); }

XUI_API const char* xuiFileDialogGetFilterName(xui_file_dialog pDialog, int iIndex)
{
    int readStatus=xuiInternalManagerReadStatus(pDialog ? &pDialog->tOwned:NULL);
    if(readStatus!=XUI_OK)return NULL;
	if ( !__xuiFileDialogValid(pDialog) || iIndex < 0 || iIndex >= pDialog->iFilterCount ) return ("");
	return (pDialog->arrFilterNames[iIndex] != NULL ? pDialog->arrFilterNames[iIndex] : "");
}

XUI_API const char* xuiFileDialogGetFilterPattern(xui_file_dialog pDialog, int iIndex)
{
    int readStatus=xuiInternalManagerReadStatus(pDialog ? &pDialog->tOwned:NULL);
    if(readStatus!=XUI_OK)return NULL;
	if ( !__xuiFileDialogValid(pDialog) || iIndex < 0 || iIndex >= pDialog->iFilterCount ) return ("");
	return (pDialog->arrFilterPatterns[iIndex] != NULL ? pDialog->arrFilterPatterns[iIndex] : "");
}

XUI_API int xuiFileDialogGetEntryCount(xui_file_dialog pDialog) {
    int readStatus=xuiInternalManagerReadStatus(pDialog ? &pDialog->tOwned:NULL);
    if(readStatus!=XUI_OK)return 0;
    return (__xuiFileDialogValid(pDialog) ? pDialog->iEntryCount : 0); }

XUI_API const char* xuiFileDialogGetEntryName(xui_file_dialog pDialog, int iIndex)
{
    int readStatus=xuiInternalManagerReadStatus(pDialog ? &pDialog->tOwned:NULL);
    if(readStatus!=XUI_OK)return NULL;
	if ( !__xuiFileDialogValid(pDialog) || iIndex < 0 || iIndex >= pDialog->iEntryCount ) return ("");
	return (pDialog->arrEntries[iIndex].sName);
}

XUI_API const char* xuiFileDialogGetEntryPath(xui_file_dialog pDialog, int iIndex)
{
    int readStatus=xuiInternalManagerReadStatus(pDialog ? &pDialog->tOwned:NULL);
    if(readStatus!=XUI_OK)return NULL;
	if ( !__xuiFileDialogValid(pDialog) || iIndex < 0 || iIndex >= pDialog->iEntryCount ) return ("");
	return (pDialog->arrEntries[iIndex].sPath);
}

XUI_API int xuiFileDialogEntryIsDir(xui_file_dialog pDialog, int iIndex)
{
    int readStatus=xuiInternalManagerReadStatus(pDialog ? &pDialog->tOwned:NULL);
    if(readStatus!=XUI_OK)return 0;
	if ( !__xuiFileDialogValid(pDialog) || iIndex < 0 || iIndex >= pDialog->iEntryCount ) return (0);
	return (pDialog->arrEntries[iIndex].bDir);
}

#endif
