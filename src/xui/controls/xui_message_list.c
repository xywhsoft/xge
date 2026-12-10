#include "xui_config.h"
#if XUI_ENABLE_MESSAGE_LIST
#include "xui_internal.h"
#include "xui_callback_hold_internal.h"
#include "xui_pointer_press_internal.h"
#include "xui_text_internal.h"
#include "xui_document_layout_internal.h"
#include "xui_document_web_internal.h"
#include "xui_document_accessible_internal.h"
#include "xui_document_ui.h"
#include "xui_native_accessibility_internal.h"
#ifdef _WIN32
#include "xui_accessibility_text_internal.h"
#endif

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <limits.h>
#include <string.h>

#define XUI_MESSAGE_LIST_DEFAULT_WIDTH 360.0f
#define XUI_MESSAGE_LIST_DEFAULT_HEIGHT 160.0f

#ifndef XUI_MESSAGE_LIST_AUDIT_STEP
#define XUI_MESSAGE_LIST_AUDIT_STEP(name) ((void)0)
#endif

typedef struct xui_message_text_caret_t {
	int iOffset;
	float fX;
} xui_message_text_caret_t;

typedef struct xui_message_accessible_document_node_t {
	xui_doc_node_id iDocumentNodeId;
	uint64_t iAccessibleId;
	uint64_t iParentAccessibleId;
#ifdef _WIN32
	uint32_t iFirstChild, iLastChild, iPreviousSibling, iNextSibling;
#endif
	char* sValue;
} xui_message_accessible_document_node_t;

typedef struct xui_message_document_binding_t {
	xui_widget pList;
	struct xui_message_document_binding_t* pNextDocument;
	xui_document pDocument;
	xui_document_renderer pRenderer;
    xui_document_renderer pWorkRenderer;
    bool bWorkReady,bRetiring,bTaskOwned;
    unsigned iCallbackActivity;
    xui_doc_view_activate_owned_proc onActivateOwned;
    void* pActivateUser;
    void* pTaskUser;
    xui_callback_owner_t tActivateOwner,tTaskOwner;
	uint64_t iSubscription;
	int iIndex;
	int bNeedsSync;
	xui_doc_range_t tSelection;
	xui_doc_node_id iPressedNode;
	xui_message_accessible_document_node_t* arrAccessibleNodes;
	uint64_t iAccessibleNodeCount;
	uint64_t iAccessibleIdentity;
	uint64_t iAccessibleRevision;
#ifdef _WIN32
	xui_document_snapshot pTextSnapshot;
	doc_plain_projection tTextProjection;
#endif
	xui_message_document_desc_t tDesc;
	xui_font pResolvedFont;
	uint32_t iResolvedTextColor;
} xui_message_document_binding_t;

typedef struct xui_message_node_data_t {
	uint64_t iAccessibleId;
#ifdef _WIN32
	xui_live_text_owner* pBodyText;
	int iPreviousTextStart, iPreviousTextEnd;
	size_t iPendingTextEvent;
#endif
	uint64_t iAccessibleDocumentId;
	uint64_t iAccessibleDocumentRevision;
	char* sAccessibleDocumentText;
	char* sId;
	char* sSender;
	char* sTime;
	char* sText;
	char* sParentId;
	char* sTitle;
	int iTextLength;
	uint32_t iTextCapacity;
	xui_message_document_binding_t* pDocumentBinding;
    xui_message_document_binding_t* pWorkBinding;
	int bDocumentSizeExact;
	int iType;
	int iFlags;
	int iAuxiliaryKind;
	void* pUser;
	xui_rect_t tNodeRect;
	xui_rect_t tBubbleRect;
	xui_rect_t tHeaderRect;
	xui_rect_t tTextRect;
	xui_text_layout pTextLayout;
	xui_font pTextLayoutFont;
	const char* sTextLayoutSource;
	float fTextLayoutWidth;
	uint32_t iTextDpiGeneration;
	xui_message_text_caret_t* arrTextCarets;
	int iTextCaretCount;
	int iTextCaretCapacity;
	int iTextCaretLine;
	xui_text_layout pTitleLayout;
	xui_font pTitleLayoutFont;
	const char* sTitleLayoutSource;
	float fTitleLayoutWidth;
	uint32_t iTitleLanguageRevision;
	uint32_t iTitleDpiGeneration;
	xui_vec2_t tMeasuredText;
	xui_vec2_t tMeasuredTitle;
	float fMetaWidth;
	float fNextY;
	int iSelectablePrefix;
	int bMeasureDirty;
} xui_message_node_data_t;

typedef struct xui_message_document_anchor_t {
	xui_message_document_binding_t* pBinding;
	xui_doc_position_t tPosition;
	uint8_t* arrMeasuredPrefix;
	size_t iPrefixCount;
	size_t iOldBlockCount;
	float fScreenY;
	float fLineFraction;
	int iNode;
	int bPrefixApplied;
} xui_message_document_anchor_t;

typedef struct xui_message_node_scope_t {
	struct xui_message_node_scope_t* pPrevious;
	const xui_message_node_t* pNode;
	unsigned iRetiredText;
} xui_message_node_scope_t;

#ifdef _WIN32
typedef struct message_text_change {
	uint64_t row, body;
	int beforeStart, beforeEnd, start, end;
} message_text_change;
#endif

typedef struct xui_message_list_data_t {
    xui_context pContext;
    xui_text_shape_t tCaretShape;
    int iCacheActivity,bLayingOut,bRendering;
	xui_message_node_data_t* arrNodes;
	xmap mapNodeIds;
	uint64_t iNextAccessibleId;
	int iNodeCount;
	int iNodeCapacity;
	xui_message_document_binding_t* pFirstDocument;
	xui_font pFont;
	xui_message_list_metrics_t tMetrics;
	xui_message_list_colors_t tColors;
	xui_message_list_event_proc onEvent;
	void* pEventUser;
	xui_message_node_scope_t* pNodeScope;
	xui_message_list_node_renderer_proc onRenderNode;
	void* pRenderNodeUser;
	float fScrollY;
	float fPendingScrollY;
	int bScrollPending;
	float fContentHeight;
	int iHover;
	int iSelected;
	int iSelectCount;
	int iClickCount;
	int iChangeCount;
	int bAutoScroll;
	int iSelectionAnchorNode;
	int iSelectionAnchorOffset;
	int iSelectionActiveNode;
	int iSelectionActiveOffset;
	xui_doc_position_t tSelectionAnchorDocument;
	xui_doc_position_t tSelectionActiveDocument;
	xui_doc_table_selection_t tTableSelection;
	xui_doc_cell_hit_t tTableDragAnchor;
	xui_doc_cell_hit_t tTableDragFocus;
	int iTableSelectionNode;
	int bTableSelecting;
	xui_pointer_owner_t tPointerOwner;
	xui_doc_node_id iPressedTaskNode;
	int iPressedTaskMessage;
	int bSelecting;
	int iDocumentSelectionNode;
	int bDocumentSelecting;
	xui_widget pContextMenu;
	int bLayoutValid;
	int iLayoutDirtyFrom;
	int iLaidOutCount;
	float fLayoutWidth;
	float fLayoutHeight;
	xui_font pLayoutFont;
	uint32_t iLayoutLanguageRevision;
	uint32_t iLayoutDpiGeneration;
	uint64_t iResourceRegistryGeneration;
	uint64_t iLayoutResourceGeneration;
	xui_message_document_anchor_t tPendingDocumentAnchor;
	xui_message_node_t tPublicNode;
#ifdef _WIN32
	message_text_change* arrTextChanges;
	size_t iTextChangeCount, iTextChangeCapacity;
#endif
} xui_message_list_data_t;

typedef struct message_text_change_span { int first, last; } message_text_change_span;
#ifdef _WIN32
static message_text_change_span message_text_changes_begin(xui_widget, xui_message_list_data_t*, int);
static message_text_change_span message_text_changes_before_doc(xui_widget, xui_message_list_data_t*,
	xui_message_document_binding_t*, xui_document_change_set);
static void message_text_changes_end(xui_widget, xui_message_list_data_t*, message_text_change_span, int);
#else
#define message_text_changes_begin(widget, data, row) ((message_text_change_span){-1, -1})
#define message_text_changes_before_doc(widget, data, binding, changes) ((message_text_change_span){-1, -1})
#define message_text_changes_end(widget, data, span, row) ((void)(span))
#endif

static void __xuiMessageRevokeBodyText(xui_message_node_data_t* pNode)
{
#ifdef _WIN32
	xuiInternalLiveTextRevoke(&pNode->pBodyText);
#else
	(void)pNode;
#endif
}

static void __xuiMessageAccessibleClearText(xui_message_node_data_t* pNode)
{
	if ( pNode == NULL ) return;
	xuiDocumentFreeBuffer(pNode->sAccessibleDocumentText);
	pNode->sAccessibleDocumentText = NULL;
	pNode->iAccessibleDocumentId = 0;
	pNode->iAccessibleDocumentRevision = 0;
}

static void __xuiMessageAccessibleClearDocumentValues(xui_message_document_binding_t* pBinding)
{
	uint64_t i;
	if ( pBinding == NULL ) return;
	for ( i = 0; i < pBinding->iAccessibleNodeCount; i++ ) {
		xuiDocumentFreeBuffer(pBinding->arrAccessibleNodes[i].sValue);
		pBinding->arrAccessibleNodes[i].sValue = NULL;
	}
	pBinding->iAccessibleRevision = 0;
}

static void __xuiMessageDropBodyProjection(xui_message_document_binding_t* pBinding)
{
#ifdef _WIN32
	if ( pBinding->pTextSnapshot ) {
		doc_plain_projection_free(&pBinding->tTextProjection);
		xuiDocumentSnapshotRelease(pBinding->pTextSnapshot);
		pBinding->pTextSnapshot = NULL;
	}
#else
	(void)pBinding;
#endif
}

static void __xuiMessageAccessibleFreeDocumentNodes(xui_message_document_binding_t* pBinding)
{
	if ( pBinding == NULL ) return;
	__xuiMessageAccessibleClearDocumentValues(pBinding);
	free(pBinding->arrAccessibleNodes);
	pBinding->arrAccessibleNodes = NULL;
	pBinding->iAccessibleNodeCount = 0;
	pBinding->iAccessibleIdentity = 0;
}

typedef struct xui_message_paint_t {
    xui_message_list_colors_t tColors;
    uint32_t iAuxiliaryColor;
    uint32_t iAuxiliaryHeaderColor;
    uint32_t iTextSelectionColor;
} xui_message_paint_t;

static void __xuiMessageStyleColor(xui_widget pWidget, const char* sName, uint32_t* pColor)
{
    xui_style_property_t tProperty;
    memset(&tProperty, 0, sizeof(tProperty));
    tProperty.iSize = sizeof(tProperty);
    if ( xuiWidgetGetResolvedStyleProperty(pWidget, sName, &tProperty) == XUI_OK &&
         tProperty.tValue.iType == XUI_STYLE_VALUE_COLOR ) *pColor = tProperty.tValue.iColor;
}

static void __xuiMessageResolvePaint(xui_widget pWidget, const xui_message_list_data_t* pData, xui_message_paint_t* pPaint)
{
    pPaint->tColors = pData->tColors;
    pPaint->iAuxiliaryColor = XUI_COLOR_RGBA(255, 255, 255, 226);
    pPaint->iAuxiliaryHeaderColor = XUI_COLOR_RGBA(232, 237, 243, 220);
    pPaint->iTextSelectionColor = XUI_COLOR_RGBA(68, 130, 205, 104);
    __xuiMessageStyleColor(pWidget, "messagelist.background.color", &pPaint->tColors.iBackgroundColor);
    __xuiMessageStyleColor(pWidget, "messagelist.bubble.self_color", &pPaint->tColors.iSelfBubbleColor);
    __xuiMessageStyleColor(pWidget, "messagelist.bubble.other_color", &pPaint->tColors.iOtherBubbleColor);
    __xuiMessageStyleColor(pWidget, "messagelist.bubble.system_color", &pPaint->tColors.iSystemBubbleColor);
    __xuiMessageStyleColor(pWidget, "messagelist.text.self_color", &pPaint->tColors.iSelfTextColor);
    __xuiMessageStyleColor(pWidget, "messagelist.text.other_color", &pPaint->tColors.iOtherTextColor);
    __xuiMessageStyleColor(pWidget, "messagelist.text.system_color", &pPaint->tColors.iSystemTextColor);
    __xuiMessageStyleColor(pWidget, "messagelist.text.meta_color", &pPaint->tColors.iMetaTextColor);
    __xuiMessageStyleColor(pWidget, "messagelist.avatar.self_color", &pPaint->tColors.iAvatarSelfColor);
    __xuiMessageStyleColor(pWidget, "messagelist.avatar.other_color", &pPaint->tColors.iAvatarOtherColor);
    __xuiMessageStyleColor(pWidget, "messagelist.row.hover_color", &pPaint->tColors.iHoverColor);
    __xuiMessageStyleColor(pWidget, "messagelist.row.selected_color", &pPaint->tColors.iSelectedColor);
    __xuiMessageStyleColor(pWidget, "messagelist.border.color", &pPaint->tColors.iBorderColor);
    __xuiMessageStyleColor(pWidget, "messagelist.auxiliary.background_color", &pPaint->iAuxiliaryColor);
    __xuiMessageStyleColor(pWidget, "messagelist.auxiliary.header_color", &pPaint->iAuxiliaryHeaderColor);
    __xuiMessageStyleColor(pWidget, "messagelist.text.selection_color", &pPaint->iTextSelectionColor);
}

static void __xuiMessageRegisterStyleProperties(xui_context pContext, xui_widget_type pType)
{
    static const char* const arrKeys[] = {
        "messagelist.background.color",
        "messagelist.bubble.self_color",
        "messagelist.bubble.other_color",
        "messagelist.bubble.system_color",
        "messagelist.text.self_color",
        "messagelist.text.other_color",
        "messagelist.text.system_color",
        "messagelist.text.meta_color",
        "messagelist.avatar.self_color",
        "messagelist.avatar.other_color",
        "messagelist.row.hover_color",
        "messagelist.row.selected_color",
        "messagelist.border.color",
        "messagelist.auxiliary.background_color",
        "messagelist.auxiliary.header_color",
        "messagelist.text.selection_color",
    };
    xui_style_property_info_t tInfo;
    size_t i;
    for ( i = 0; i < sizeof(arrKeys) / sizeof(arrKeys[0]); i++ ) {
        if ( xuiStyleFindProperty(pContext, arrKeys[i]) != 0 ) continue;
        memset(&tInfo, 0, sizeof(tInfo));
        tInfo.iSize = sizeof(tInfo);
        tInfo.sName = arrKeys[i];
        tInfo.iValueType = XUI_STYLE_VALUE_COLOR;
        tInfo.iDirtyFlags = XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
        tInfo.pWidgetType = pType;
        (void)xuiStyleRegisterProperty(pContext, &tInfo, NULL);
    }
}

static int __xuiMessageNodeCanSelectText(const xui_message_node_data_t* pNode);
static int __xuiMessageNodeCanSelect(const xui_message_node_data_t* pNode);
static xui_message_list_data_t* __xuiMessageListGetData(xui_widget pWidget);
static int __xuiMessageBindingRetire(xui_message_document_binding_t*,bool*);
static int __xuiMessageFreeDocumentBinding(xui_message_document_binding_t**);
static void __xuiMessageDestroyTemporaryData(xui_message_list_data_t* pData);
static int __xuiMessageCancelPointer(xui_widget pWidget,
	xui_message_list_data_t* pData);
static int __xuiMessageQueryCursor(xui_widget pWidget, int iX, int iY, void* pUser);
static int __xuiMessageInvalidateAfterNodeUpdate(xui_widget pWidget, xui_message_list_data_t* pData, int iIndex);
static int __xuiMessageHitDocument(xui_widget pWidget, xui_message_list_data_t* pData,
	int iIndex, double fWorldX, double fWorldY, int bClamp, xui_doc_position_t* pPosition);
static int __xuiMessageHitDocumentCell(xui_widget pWidget, xui_message_list_data_t* pData,
	int iIndex, double fWorldX, double fWorldY, xui_doc_cell_hit_t* pCell);
static int __xuiMessageHitDocumentTaskMarker(xui_widget pWidget,
	xui_message_list_data_t* pData, int iIndex, double fWorldX,
	double fWorldY, xui_doc_node_id* pItem);
static int __xuiMessageDocumentNodeActivatable(const xui_doc_node_info_t* pInfo);
static void __xuiMessageCaptureDocumentAnchor(xui_widget pWidget,
	xui_message_list_data_t* pData, xui_rect_t tContent,
	xui_message_document_anchor_t* pAnchor, int bForce);
static xui_font __xuiMessageFont(xui_widget pWidget, xui_message_list_data_t* pData);

static int __xuiMessageStyleAffectsMetrics(xui_message_document_binding_t* pBinding,
	xui_document_change_set pChanges)
{
	xui_document_snapshot pAfter = NULL;
	const uint32_t iColorFlags = XUI_DOC_TEXT_COLOR_EXPLICIT_ZERO |
		XUI_DOC_BACKGROUND_COLOR_EXPLICIT_ZERO |
		XUI_DOC_TEXT_COLOR_CURRENT | XUI_DOC_BACKGROUND_COLOR_CURRENT;
	uint64_t i;
	int bChanged = 0;
	if ( pChanges == NULL || pBinding->pRenderer->snapshot == NULL ||
	     xuiDocumentAcquireSnapshot(pBinding->pDocument, &pAfter) != XUI_OK ) return 0;
	for ( i = 0; i < pChanges->count; i++ ) {
		const xui_doc_operation_t* pOp = &pChanges->ops[i];
		xui_doc_node_info_t tBefore = {0}, tAfter = {0};
		const xui_doc_attributes_t *a, *b;
		if ( !(pOp->iFlags & XUI_DOC_CHANGE_STYLE) ) continue;
		tBefore.iSize = tAfter.iSize = sizeof(tBefore);
		if ( xuiDocumentSnapshotGetNode(pBinding->pRenderer->snapshot,
			pOp->iNodeId, &tBefore) != XUI_OK ||
		     xuiDocumentSnapshotGetNode(pAfter, pOp->iNodeId, &tAfter) != XUI_OK )
			{ bChanged = 1; break; }
		a = &tBefore.tAttributes; b = &tAfter.tAttributes;
		if ( tBefore.iKind != tAfter.iKind || a->iMarks != b->iMarks ||
		     ((a->iFlags ^ b->iFlags) & ~iColorFlags) ||
		     a->iHeadingLevel != b->iHeadingLevel ||
		     a->iAlignment != b->iAlignment ||
		     a->iRowSpan != b->iRowSpan || a->iColumnSpan != b->iColumnSpan ||
		     a->iListStart != b->iListStart || a->fFontSize != b->fFontSize ||
		     a->fWidth != b->fWidth || a->fHeight != b->fHeight ||
		     a->fParagraphSpacing != b->fParagraphSpacing ||
		     strcmp(a->sFontFamily, b->sFontFamily) )
			{ bChanged = 1; break; }
	}
	xuiDocumentSnapshotRelease(pAfter);
	return bChanged;
}

static size_t __xuiMessageDocumentFindBlock(xui_document_renderer pRenderer,
	xui_doc_node_id iNodeId)
{
	xui_doc_node_info_t tNode = {0};
	while ( iNodeId != 0 ) {
		size_t* pIndex = xrtMapGet(&pRenderer->block_index,
			xuiXrtBytes(&iNodeId, sizeof(iNodeId)));
		if ( pIndex != NULL ) return *pIndex;
		tNode.iSize = sizeof(tNode);
		if ( xuiDocumentSnapshotGetNode(pRenderer->snapshot,
			iNodeId, &tNode) != XUI_OK ) return SIZE_MAX;
		iNodeId = tNode.iParentId;
	}
	return SIZE_MAX;
}

static int __xuiMessageInlineStyleSplits(xui_document_change_set pChanges)
{
	uint64_t i;
	if ( pChanges == NULL || !(pChanges->flags & XUI_DOC_CHANGE_STYLE) ||
	     !(pChanges->flags & XUI_DOC_CHANGE_STRUCTURE) ) return 0;
	for ( i = 0; i < pChanges->count; i++ ) {
		const xui_doc_operation_t* pOp = &pChanges->ops[i];
		if ( !(pOp->iFlags & XUI_DOC_CHANGE_STRUCTURE) ) continue;
		if ( pOp->iKind == XUI_DOC_OP_INSERT ) {
			const xui_doc_operation_t* pNext = i + 1 < pChanges->count ?
				&pChanges->ops[i + 1] : NULL;
			if ( pNext == NULL || pNext->iKind != XUI_DOC_OP_SPLIT ||
			     pNext->iParentId != 0 || pNext->iOtherNodeId != pOp->iNodeId ||
			     pOp->iParentId == 0 ) return 0;
		} else if ( pOp->iKind == XUI_DOC_OP_SPLIT ) {
			const xui_doc_operation_t* pPrevious = i ? &pChanges->ops[i - 1] : NULL;
			if ( pPrevious == NULL || pPrevious->iKind != XUI_DOC_OP_INSERT ||
			     pOp->iParentId != 0 || pPrevious->iNodeId != pOp->iOtherNodeId )
				return 0;
		} else return 0;
	}
	return 1;
}

static void __xuiMessageDocumentChangedImpl(xui_document pDocument, xui_document_change_set pChanges, void* pUser, bool deferRenderer)
{
	xui_message_document_binding_t* pBinding = (xui_message_document_binding_t*)pUser;
	xui_message_list_data_t* pData;
	xui_document_snapshot pSnapshot = NULL;
	xui_doc_position_t tMapped;
	xui_message_document_anchor_t tAnchor = {0};
	int iMapping;
	int bSelectionMapFailed = 0;
	int bSelectionAffected;
	int bTableSelectionCleared = 0;
	int iRet;
	size_t i;
	(void)pDocument;
	if ( pBinding == NULL || pBinding->pList == NULL ) return;
	pData = __xuiMessageListGetData(pBinding->pList);
	if ( pData == NULL || pBinding->iIndex < 0 || pBinding->iIndex >= pData->iNodeCount ||
	     pData->arrNodes[pBinding->iIndex].pDocumentBinding != pBinding ) return;
	bSelectionAffected = pData->iSelectionAnchorNode == pBinding->iIndex ||
		pData->iSelectionActiveNode == pBinding->iIndex;
	message_text_change_span textBefore = message_text_changes_before_doc(pBinding->pList, pData, pBinding, pChanges);
	__xuiMessageAccessibleClearText(&pData->arrNodes[pBinding->iIndex]);
	__xuiMessageRevokeBodyText(&pData->arrNodes[pBinding->iIndex]);
	__xuiMessageDropBodyProjection(pBinding);
	__xuiMessageAccessibleClearDocumentValues(pBinding);
	/* Capture against the old renderer snapshot. A later layout cannot recover
	 * the old visible line after an inline style split reflows that same block. */
	if ( pData->tPendingDocumentAnchor.pBinding == pBinding ) {
		tAnchor = pData->tPendingDocumentAnchor;
		memset(&pData->tPendingDocumentAnchor, 0, sizeof(pData->tPendingDocumentAnchor));
	} else if ( !deferRenderer && pData->tPendingDocumentAnchor.pBinding == NULL && pChanges != NULL &&
	           (pChanges->flags & XUI_DOC_CHANGE_STYLE) &&
	           !(pChanges->flags & (XUI_DOC_CHANGE_SOURCE | XUI_DOC_CHANGE_RESET)) &&
	           __xuiMessageStyleAffectsMetrics(pBinding, pChanges) ) {
		__xuiMessageCaptureDocumentAnchor(pBinding->pList, pData,
			xuiWidgetGetContentRect(pBinding->pList), &tAnchor, 1);
		if ( tAnchor.pBinding != pBinding ) {
			xrtFree(tAnchor.arrMeasuredPrefix);
			memset(&tAnchor, 0, sizeof(tAnchor));
		}
	}
	if ( tAnchor.pBinding != NULL &&
	     (pChanges == NULL ||
	      xuiDocumentMapPosition(pChanges, &tAnchor.tPosition, &tMapped, &iMapping) != XUI_OK ||
	      iMapping == XUI_DOC_MAP_DELETED) ) {
		xrtFree(tAnchor.arrMeasuredPrefix);
		memset(&tAnchor, 0, sizeof(tAnchor));
	} else if ( tAnchor.pBinding != NULL ) tAnchor.tPosition = tMapped;
	if ( pBinding->tSelection.tAnchor.iSize != 0 ) {
		if ( xuiDocumentMapPosition(pChanges, &pBinding->tSelection.tAnchor, &tMapped, &iMapping) == XUI_OK )
			pBinding->tSelection.tAnchor = tMapped;
		else memset(&pBinding->tSelection, 0, sizeof(pBinding->tSelection));
		if ( pBinding->tSelection.tAnchor.iSize != 0 ) {
			if ( xuiDocumentMapPosition(pChanges, &pBinding->tSelection.tCaret, &tMapped, &iMapping) == XUI_OK )
				pBinding->tSelection.tCaret = tMapped;
			else memset(&pBinding->tSelection, 0, sizeof(pBinding->tSelection));
		}
	}
	if ( pData->iSelectionAnchorNode == pBinding->iIndex &&
	     pData->tSelectionAnchorDocument.iSize != 0 ) {
		if ( xuiDocumentMapPosition(pChanges, &pData->tSelectionAnchorDocument, &tMapped, &iMapping) == XUI_OK )
			pData->tSelectionAnchorDocument = tMapped;
		else bSelectionMapFailed = 1;
	}
	if ( pData->iSelectionActiveNode == pBinding->iIndex &&
	     pData->tSelectionActiveDocument.iSize != 0 ) {
		if ( xuiDocumentMapPosition(pChanges, &pData->tSelectionActiveDocument, &tMapped, &iMapping) == XUI_OK )
			pData->tSelectionActiveDocument = tMapped;
		else bSelectionMapFailed = 1;
	}
	if ( bSelectionMapFailed ) {
		pData->iSelectionAnchorNode = -1;
		pData->iSelectionActiveNode = -1;
		memset(&pData->tSelectionAnchorDocument, 0, sizeof(pData->tSelectionAnchorDocument));
		memset(&pData->tSelectionActiveDocument, 0, sizeof(pData->tSelectionActiveDocument));
		memset(&pBinding->tSelection, 0, sizeof(pBinding->tSelection));
		pBinding->iPressedNode = 0;
		pData->iDocumentSelectionNode = -1;
		(void)__xuiMessageCancelPointer(pBinding->pList, pData);
	}
    iRet=XUI_ERROR_BUSY;
    if(!deferRenderer) {
        iRet=xuiDocumentAcquireSnapshot(pBinding->pDocument,&pSnapshot);
        if(iRet==XUI_OK)iRet=xuiDocumentRendererSetSnapshot(pBinding->pRenderer,pSnapshot,pChanges);
    }
	if ( pData->iTableSelectionNode == pBinding->iIndex &&
	     pData->tTableSelection.iTableId != 0 ) {
		memset(&pData->tTableSelection, 0, sizeof(pData->tTableSelection));
		memset(&pData->tTableDragAnchor, 0, sizeof(pData->tTableDragAnchor));
		memset(&pData->tTableDragFocus, 0, sizeof(pData->tTableDragFocus));
		pData->iTableSelectionNode = -1;
		if ( pData->bTableSelecting )
			(void)__xuiMessageCancelPointer(pBinding->pList, pData);
		bTableSelectionCleared = 1;
	}
	if ( pSnapshot != NULL ) xuiDocumentSnapshotRelease(pSnapshot);
	if ( iRet == XUI_OK && tAnchor.pBinding != NULL ) {
		/* Previously unmeasured styled predecessors must be settled as well as
		 * the old measured prefix before resolving the mapped visible caret. */
		if ( tAnchor.arrMeasuredPrefix != NULL && pChanges != NULL &&
		     tAnchor.iOldBlockCount == pBinding->pRenderer->count ) {
			if ( (pChanges->flags & XUI_DOC_CHANGE_STRUCTURE) &&
			     !__xuiMessageInlineStyleSplits(pChanges) )
				memset(tAnchor.arrMeasuredPrefix, 1, tAnchor.iPrefixCount);
			for ( i = 0; i < pChanges->count; i++ ) {
				size_t iBlock = __xuiMessageDocumentFindBlock(pBinding->pRenderer,
					pChanges->ops[i].iNodeId);
				if ( iBlock < tAnchor.iPrefixCount )
					tAnchor.arrMeasuredPrefix[iBlock] = 1;
			}
		}
		pData->tPendingDocumentAnchor = tAnchor;
	} else xrtFree(tAnchor.arrMeasuredPrefix);
	pBinding->bNeedsSync = iRet != XUI_OK;
	pData->arrNodes[pBinding->iIndex].bMeasureDirty = 1;
	if ( pBinding->iIndex < pData->iLayoutDirtyFrom ) pData->iLayoutDirtyFrom = pBinding->iIndex;
	pData->iChangeCount++;
	message_text_changes_end(pBinding->pList, pData, textBefore, bSelectionMapFailed ? -1 : pBinding->iIndex);
	(void)xuiWidgetInvalidate(pBinding->pList, XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	xuiInternalAccessibilityQueue(pBinding->pList, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	xuiInternalAccessibilityQueue(pBinding->pList, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
	if ( bSelectionAffected || bTableSelectionCleared )
		xuiInternalAccessibilityQueue(pBinding->pList, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
}

static int __xuiMessageDocumentChanged(xui_document document,xui_document_change_set changes,void* raw)
{
    xui_message_document_binding_t* binding=raw;
    if(!binding || !binding->pList)return XUI_OK;
    xui_message_list_data_t* data=__xuiMessageListGetData(binding->pList);
    if(!data)return XUI_OK;
    xui_call_scope_t scope={0};int result=xuiCallScopeBegin(binding->pList->pContext,&scope);if(result!=XUI_OK)return result;
    int previous=data->iCacheActivity;bool defer=previous!=0 || binding->bRetiring;
    if(!previous)data->iCacheActivity=2;
    __xuiMessageDocumentChangedImpl(document,changes,raw,defer);
    data->iCacheActivity=previous;return xuiCallScopeEnd(&scope);
}

static void __xuiMessageDocumentRendererDesc(xui_message_document_binding_t* pBinding,
	xui_message_list_data_t* pData, xui_doc_renderer_desc_t* pDesc)
{
	xui_message_paint_t tPaint;
	*pDesc = pBinding->tDesc.tRenderer;
	if ( pDesc->iSize == 0 ) { memset(pDesc, 0, sizeof(*pDesc)); pDesc->iSize = sizeof(*pDesc); }
	if ( pDesc->tFonts.normal == NULL ) pDesc->tFonts.normal = __xuiMessageFont(pBinding->pList, pData);
	if ( pDesc->iTextColor == 0 ) {
		int iType = pData->arrNodes[pBinding->iIndex].iType;
		__xuiMessageResolvePaint(pBinding->pList, pData, &tPaint);
		pDesc->iTextColor = iType == XUI_MESSAGE_NODE_SELF ? tPaint.tColors.iSelfTextColor :
			iType == XUI_MESSAGE_NODE_SYSTEM ? tPaint.tColors.iSystemTextColor : tPaint.tColors.iOtherTextColor;
	}
}

#if XUI_ENABLE_WEBVIEW
static void __xuiMessageWebObjectsChanged(void* raw)
{
    xui_message_document_binding_t* binding = raw;
    xui_widget widget = binding->pList;
    xui_message_list_data_t* data = __xuiMessageListGetData(widget);
    int index = binding->iIndex;
    if (!data || binding->bRetiring || index < 0 || index >= data->iNodeCount ||
        data->arrNodes[index].pDocumentBinding != binding) return;
    data->arrNodes[index].bMeasureDirty = 1;
    data->arrNodes[index].bDocumentSizeExact = 0;
    if (index < data->iLayoutDirtyFrom) data->iLayoutDirtyFrom = index;
    ++data->iChangeCount;
    const uint32_t flags = XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER;
    if ((xuiWidgetGetDirtyFlags(widget) & flags) != flags)
        xuiInternalWidgetMarkDirtyFlags(widget, flags);
}
#endif

static int __xuiMessageDocumentSync(xui_message_document_binding_t* pBinding)
{
	xui_document_snapshot pSnapshot = NULL;
	xui_message_list_data_t* pData = (xui_message_list_data_t*)xuiWidgetGetTypeData(pBinding->pList);
	xui_doc_renderer_desc_t tDesc;
	int iRet;
    if(pBinding->bRetiring)return XUI_ERROR_BUSY;
    if(pBinding->pWorkRenderer && pBinding->bWorkReady) {
        pData->bLayoutValid=0;pData->arrNodes[pBinding->iIndex].bMeasureDirty=1;
        if(pBinding->pRenderer) {
            bool consumed=false;iRet=xuiDocumentRendererReleaseOwnerChecked(pBinding->pRenderer,&consumed);
            if(consumed)pBinding->pRenderer=NULL;
            if(iRet!=XUI_OK || !consumed)return iRet==XUI_STATUS_DEFERRED ? XUI_ERROR_BUSY:iRet;
        }
        pBinding->pRenderer=pBinding->pWorkRenderer;pBinding->pWorkRenderer=NULL;pBinding->bWorkReady=false;
        pBinding->pResolvedFont=pBinding->pRenderer->desc.tFonts.normal;
        pBinding->iResolvedTextColor=pBinding->pRenderer->desc.iTextColor;
        pData->arrNodes[pBinding->iIndex].bDocumentSizeExact=0;pBinding->bNeedsSync=1;
    } else if(pBinding->pWorkRenderer) {
        bool consumed=false;iRet=xuiDocumentRendererReleaseOwnerChecked(pBinding->pWorkRenderer,&consumed);
        if(consumed)pBinding->pWorkRenderer=NULL;
        if(iRet!=XUI_OK || !consumed)return iRet==XUI_STATUS_DEFERRED ? XUI_ERROR_BUSY:iRet;
    }
	if ( pData != NULL && pBinding->iIndex >= 0 && pBinding->iIndex < pData->iNodeCount &&
	     pData->arrNodes[pBinding->iIndex].pDocumentBinding == pBinding ) {
		__xuiMessageDocumentRendererDesc(pBinding, pData, &tDesc);
		if ( pBinding->pResolvedFont != tDesc.tFonts.normal ) {
            pData->bLayoutValid=0;pData->arrNodes[pBinding->iIndex].bMeasureDirty=1;
			iRet = xuiDocumentRendererCreate(xuiWidgetGetContext(pBinding->pList), &tDesc, &pBinding->pWorkRenderer);
#if XUI_ENABLE_WEBVIEW
            if (iRet == XUI_OK && pBinding->pRenderer->web_provider)
                iRet = doc_render_set_web_provider(pBinding->pWorkRenderer,
                    pBinding->pRenderer->web_provider, __xuiMessageWebObjectsChanged, pBinding);
#endif
			if ( iRet == XUI_OK ) iRet = xuiDocumentAcquireSnapshot(pBinding->pDocument, &pSnapshot);
			if ( iRet == XUI_OK ) iRet = xuiDocumentRendererSetSnapshot(pBinding->pWorkRenderer, pSnapshot, NULL);
			if ( pSnapshot != NULL ) xuiDocumentSnapshotRelease(pSnapshot);
            if(iRet!=XUI_OK)return iRet;
            pBinding->bWorkReady=true;
            bool consumed=false;iRet=xuiDocumentRendererReleaseOwnerChecked(pBinding->pRenderer,&consumed);
            if(consumed)pBinding->pRenderer=NULL;
            if(iRet!=XUI_OK || !consumed)return iRet==XUI_STATUS_DEFERRED ? XUI_ERROR_BUSY:iRet;
            pBinding->pRenderer=pBinding->pWorkRenderer;pBinding->pWorkRenderer=NULL;pBinding->bWorkReady=false;
			pData->arrNodes[pBinding->iIndex].bDocumentSizeExact = 0;
			pBinding->pResolvedFont = tDesc.tFonts.normal;
			pBinding->iResolvedTextColor = tDesc.iTextColor;
			pBinding->bNeedsSync = xuiDocumentSnapshotGetRevision(pBinding->pRenderer->snapshot) != xuiDocumentGetRevision(pBinding->pDocument);
		} else if ( pBinding->iResolvedTextColor != tDesc.iTextColor ) {
			/* Default text color is read during Draw, not text shaping. */
			pBinding->pRenderer->desc.iTextColor = tDesc.iTextColor;
			pBinding->iResolvedTextColor = tDesc.iTextColor;
		}
	}
	if ( !pBinding->bNeedsSync ) return XUI_OK;
	iRet = xuiDocumentAcquireSnapshot(pBinding->pDocument, &pSnapshot);
	if ( iRet == XUI_OK ) iRet = xuiDocumentRendererSetSnapshot(pBinding->pRenderer, pSnapshot, NULL);
	if ( pSnapshot != NULL ) xuiDocumentSnapshotRelease(pSnapshot);
	if ( iRet == XUI_OK ) {
		pBinding->bNeedsSync = xuiDocumentSnapshotGetRevision(pBinding->pRenderer->snapshot) != xuiDocumentGetRevision(pBinding->pDocument);
		if ( pBinding->bNeedsSync ) iRet = XUI_ERROR_BUSY;
	}
	return iRet;
}

static xui_message_list_data_t* __xuiMessageListGetData(xui_widget pWidget)
{
    if(xuiInternalWidgetIsValid(pWidget) && pWidget->pContext->bCloseRequested)return NULL;
	xui_context pContext;
	xui_widget_type pType;
	if ( !xuiInternalWidgetIsValid(pWidget) ) return NULL;
	pContext = xuiWidgetGetContext(pWidget);
	if ( !xuiInternalContextIsValid(pContext) ) return NULL;
	pType = xuiWidgetFindType(pContext, "messagelist");
	if ( pType == NULL || !xuiWidgetIsType(pWidget, pType) ) return NULL;
	return (xui_message_list_data_t*)xuiWidgetGetTypeData(pWidget);
}

static int __xuiMessageListAlive(xui_context pContext, xui_widget pWidget,
	const xui_message_list_data_t* pExpected)
{
	return xuiInternalContextIsValid(pContext) &&
		!xuiInternalContextDestroyPending(pContext) &&
		xuiInternalWidgetIsValid(pWidget) &&
		__xuiMessageListGetData(pWidget) == pExpected;
}

static void __xuiMessageClearPointerState(xui_message_list_data_t* pData)
{
	if ( pData == NULL ) return;
	if ( pData->bDocumentSelecting && pData->iDocumentSelectionNode >= 0 &&
	     pData->iDocumentSelectionNode < pData->iNodeCount &&
	     pData->arrNodes[pData->iDocumentSelectionNode].pDocumentBinding != NULL ) {
		pData->arrNodes[pData->iDocumentSelectionNode]
			.pDocumentBinding->iPressedNode = 0;
	}
	pData->iPressedTaskNode = 0;
	pData->iPressedTaskMessage = -1;
	pData->bSelecting = 0;
	pData->bDocumentSelecting = 0;
	pData->bTableSelecting = 0;
}

static int __xuiMessageCancelPointer(xui_widget pWidget,
	xui_message_list_data_t* pData)
{
	if ( pWidget == NULL || pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	__xuiMessageClearPointerState(pData);
	return xuiInternalPointerOwnerCancel(xuiWidgetGetContext(pWidget), pWidget,
		&pData->tPointerOwner);
}

static const char* __xuiMessageText(const char* sText)
{
	return (sText != NULL) ? sText : "";
}

static char* __xuiMessageDup(const char* sText)
{
	char* sCopy;
	size_t iLen;
	sText = __xuiMessageText(sText);
	iLen = strlen(sText);
	sCopy = (char*)xrtMalloc(iLen + 1u);
	if ( sCopy == NULL ) return NULL;
	memcpy(sCopy, sText, iLen + 1u);
	return sCopy;
}

static const size_t g_arrNodeTextOffsets[] = {
	offsetof(xui_message_node_t, sId),
	offsetof(xui_message_node_t, sSender),
	offsetof(xui_message_node_t, sTime),
	offsetof(xui_message_node_t, sText),
	offsetof(xui_message_node_t, sParentId),
	offsetof(xui_message_node_t, sTitle),
};

static const char* __xuiMessageScopeText(const xui_message_node_scope_t* pScope, size_t i)
{
	const char* sText;
	memcpy(&sText, (const unsigned char*)pScope->pNode + g_arrNodeTextOffsets[i], sizeof(sText));
	return sText;
}

static void __xuiMessageReleaseText(xui_message_list_data_t* pData, char* sText)
{
	xui_message_node_scope_t* pOwner = NULL;
	unsigned iBit = 0;
	xui_message_node_scope_t* pScope = pData != NULL ? pData->pNodeScope : NULL;
	if ( sText == NULL ) return;
	/* Retire to the oldest synchronous callback still observing this buffer. */
	for ( ; pScope != NULL; pScope = pScope->pPrevious ) {
		for ( size_t i = 0; i < sizeof(g_arrNodeTextOffsets) / sizeof(g_arrNodeTextOffsets[0]); i++ ) {
			if ( __xuiMessageScopeText(pScope, i) == sText ) {
				pOwner = pScope;
				iBit = 1u << i;
				break;
			}
		}
	}
	if ( pOwner != NULL ) pOwner->iRetiredText |= iBit;
	else xrtFree(sText);
}

static void __xuiMessageEndNodeScope(xui_message_list_data_t* pData, const xui_message_node_scope_t* pScope)
{
	pData->pNodeScope = pScope->pPrevious;
	for ( size_t i = 0; pScope->iRetiredText >> i; i++ ) {
		if ( pScope->iRetiredText & (1u << i) )
			xrtFree((void*)__xuiMessageScopeText(pScope, i));
	}
}

static int __xuiMessageReplace(xui_message_list_data_t* pData, char** ppText, const char* sText)
{
	char* sCopy;
	if ( ppText == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( strlen(__xuiMessageText(sText)) > INT_MAX ) return XUI_ERROR_LIMIT_EXCEEDED;
	sCopy = __xuiMessageDup(sText);
	if ( sCopy == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	__xuiMessageReleaseText(pData, *ppText);
	*ppText = sCopy;
	return XUI_OK;
}

static float __xuiMessageMax(float fA, float fB)
{
	return (fA > fB) ? fA : fB;
}

static float __xuiMessageMin(float fA, float fB)
{
	return (fA < fB) ? fA : fB;
}

static int __xuiMessageAlpha(uint32_t iColor)
{
	return (int)(iColor & 0xffu);
}

static int __xuiMessageDrawFill(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	if ( (pProxy == NULL) || (pDraw == NULL) || (pProxy->drawRectFill == NULL) || (__xuiMessageAlpha(iColor) == 0) ) {
		return XUI_OK;
	}
	return pProxy->drawRectFill(pProxy, pDraw, tRect, iColor);
}

static int __xuiMessageDrawRectFill(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, uint32_t iColor)
{
	if ( __xuiMessageAlpha(iColor) == 0 ) {
		return XUI_OK;
	}
	return __xuiMessageDrawFill(pProxy, pDraw, tRect, iColor);
}

static int __xuiMessageDrawRectStroke(xui_proxy pProxy, xui_draw_context pDraw, xui_rect_t tRect, float fWidth, uint32_t iColor)
{
	if ( (fWidth <= 0.0f) || (__xuiMessageAlpha(iColor) == 0) ) {
		return XUI_OK;
	}
	if ( (pProxy == NULL) || (pDraw == NULL) || (pProxy->drawRectStroke == NULL) ) {
		return XUI_OK;
	}
	return pProxy->drawRectStroke(pProxy, pDraw, tRect, fWidth, iColor);
}

static int __xuiMessageDrawText(xui_proxy pProxy, xui_draw_context pDraw, const xui_text_item_t* pTextItem, xui_rect_t tRect, uint32_t iColor, uint32_t iFlags)
{
    xui_font pFont = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->pFont : NULL;
    const char* sText = pTextItem && pTextItem->iSize >= sizeof(*pTextItem) ? pTextItem->sText : NULL;

	if ( (pProxy == NULL) || (pDraw == NULL) || (pFont == NULL) || (pProxy->drawText == NULL) || (sText == NULL) || (sText[0] == 0) ||
	     (tRect.fW <= 0.0f) || (tRect.fH <= 0.0f) || (__xuiMessageAlpha(iColor) == 0) ) {
		return XUI_OK;
	}
	return pProxy->drawText(pProxy, pDraw, pTextItem, tRect, iColor, iFlags);
}

static float __xuiMessageClamp(float fValue, float fMin, float fMax)
{
	if ( fMax < fMin ) fMax = fMin;
	if ( fValue < fMin ) return fMin;
	if ( fValue > fMax ) return fMax;
	return fValue;
}

static xui_rect_t __xuiMessageVisibleContent(xui_widget pWidget, xui_rect_t tWorld, xui_rect_t tContent)
{
	tContent.fX += tWorld.fX;
	tContent.fY += tWorld.fY;
	return xuiInternalRectIntersect(tContent, xuiInternalWidgetVisibleWorldRect(pWidget, tWorld));
}

static int __xuiMessageContainsVisiblePoint(xui_widget pWidget, xui_rect_t tWorld,
	xui_rect_t tContent, double fX, double fY)
{
	xui_rect_t tClip = __xuiMessageVisibleContent(pWidget, tWorld, tContent);
	return fX >= tClip.fX && fX < tClip.fX + tClip.fW &&
		fY >= tClip.fY && fY < tClip.fY + tClip.fH;
}

static int __xuiMessageFloatValid(float fValue)
{
	return (fValue == fValue) && (fValue >= 0.0f) && (fValue <= XUI_LAYOUT_UNBOUNDED);
}

static int __xuiMessageNodeTypeValid(int iType)
{
	return iType == XUI_MESSAGE_NODE_SELF || iType == XUI_MESSAGE_NODE_OTHER || iType == XUI_MESSAGE_NODE_SYSTEM || iType == XUI_MESSAGE_NODE_AUXILIARY;
}

static int __xuiMessageMetricsValid(const xui_message_list_metrics_t* pMetrics);

static int __xuiMessageStringLength(const char* sText, int* pLength)
{
	size_t iLength;
	if ( pLength == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iLength = strlen(__xuiMessageText(sText));
	if ( iLength > INT_MAX ) return XUI_ERROR_LIMIT_EXCEEDED;
	*pLength = (int)iLength;
	return XUI_OK;
}

static int __xuiMessageNodeHasExtension(const xui_message_node_t* pNode)
{
	return pNode != NULL && pNode->iSize >= offsetof(xui_message_node_t, iAuxiliaryKind) + sizeof(pNode->iAuxiliaryKind);
}

static int __xuiMessageDescValid(const xui_message_list_desc_t* pDesc)
{
	if ( pDesc == NULL ) return 1;
	if ( (pDesc->iSize != 0) && (pDesc->iSize < sizeof(*pDesc)) ) return 0;
	if ( pDesc->iNodeCount < 0 ) return 0;
	if ( (pDesc->iNodeCount > 0) && (pDesc->arrNodes == NULL) ) return 0;
	if ( pDesc->bHasMetrics && !__xuiMessageMetricsValid(&pDesc->tMetrics) ) return 0;
	return 1;
}

static void __xuiMessageDefaultMetrics(xui_message_list_metrics_t* pMetrics)
{
	memset(pMetrics, 0, sizeof(*pMetrics));
	pMetrics->iSize = sizeof(*pMetrics);
	pMetrics->fPaddingX = 16.0f;
	pMetrics->fPaddingY = 14.0f;
	pMetrics->fNodeGap = 14.0f;
	pMetrics->fAvatarSize = 34.0f;
	pMetrics->fAvatarGap = 8.0f;
	pMetrics->fBubblePaddingX = 12.0f;
	pMetrics->fBubblePaddingY = 8.0f;
	pMetrics->fSystemPaddingX = 8.0f;
	pMetrics->fSystemPaddingY = 4.0f;
	pMetrics->fMetaHeight = 18.0f;
	pMetrics->fMinBubbleHeight = 36.0f;
	pMetrics->fWheelStep = 48.0f;
}

static void __xuiMessageDefaultColors(xui_message_list_colors_t* pColors)
{
	memset(pColors, 0, sizeof(*pColors));
	pColors->iBackgroundColor = XUI_COLOR_RGBA(242, 243, 245, 255);
	pColors->iSelfBubbleColor = XUI_COLOR_RGBA(188, 232, 255, 255);
	pColors->iOtherBubbleColor = XUI_COLOR_RGBA(255, 255, 255, 255);
	pColors->iSystemBubbleColor = XUI_COLOR_RGBA(255, 255, 255, 180);
	pColors->iSelfTextColor = XUI_COLOR_RGBA(20, 28, 38, 255);
	pColors->iOtherTextColor = XUI_COLOR_RGBA(20, 28, 38, 255);
	pColors->iSystemTextColor = XUI_COLOR_RGBA(154, 158, 166, 255);
	pColors->iMetaTextColor = XUI_COLOR_RGBA(148, 153, 162, 255);
	pColors->iAvatarSelfColor = XUI_COLOR_RGBA(64, 82, 104, 255);
	pColors->iAvatarOtherColor = XUI_COLOR_RGBA(160, 198, 218, 255);
	pColors->iHoverColor = XUI_COLOR_RGBA(75, 138, 208, 40);
	pColors->iSelectedColor = XUI_COLOR_RGBA(47, 128, 237, 70);
	pColors->iBorderColor = XUI_COLOR_RGBA(214, 220, 228, 255);
}

static int __xuiMessageMetricsValid(const xui_message_list_metrics_t* pMetrics)
{
	if ( pMetrics == NULL ) return 0;
	if ( (pMetrics->iSize != 0) && (pMetrics->iSize < sizeof(*pMetrics)) ) return 0;
	return __xuiMessageFloatValid(pMetrics->fPaddingX) &&
	       __xuiMessageFloatValid(pMetrics->fPaddingY) &&
	       __xuiMessageFloatValid(pMetrics->fNodeGap) &&
	       __xuiMessageFloatValid(pMetrics->fAvatarSize) &&
	       __xuiMessageFloatValid(pMetrics->fAvatarGap) &&
	       __xuiMessageFloatValid(pMetrics->fBubblePaddingX) &&
	       __xuiMessageFloatValid(pMetrics->fBubblePaddingY) &&
	       __xuiMessageFloatValid(pMetrics->fSystemPaddingX) &&
	       __xuiMessageFloatValid(pMetrics->fSystemPaddingY) &&
	       __xuiMessageFloatValid(pMetrics->fMetaHeight) &&
	       __xuiMessageFloatValid(pMetrics->fMinBubbleHeight) &&
	       __xuiMessageFloatValid(pMetrics->fWheelStep);
}

static int __xuiMessageBindingRetire(xui_message_document_binding_t* binding,bool* complete)
{
    *complete=true;if(!binding)return XUI_OK;
    binding->bRetiring=true;
    if(binding->iCallbackActivity){*complete=false;return XUI_STATUS_DEFERRED;}
    xui_context context=binding->pList->pContext;
    xui_cleanup_receipt_t receipt={0};xuiInternalCleanupStart(&receipt,XUI_OK);
    xui_document_renderer* owners[]={&binding->pWorkRenderer,&binding->pRenderer};
    for(unsigned i=0;i<2;++i)if(*owners[i]) {
        bool consumed=false;int status=xuiDocumentRendererReleaseOwnerChecked(*owners[i],&consumed);
        if(consumed)*owners[i]=NULL;else *complete=false;
        if(status!=XUI_STATUS_DEFERRED)xuiInternalContextCleanupOutcome(context,status,&receipt.status,&receipt.error);
    }
    int status=xuiInternalCleanupEnd(NULL,&receipt);
    return status!=XUI_OK ? status:*complete ? XUI_OK:XUI_STATUS_DEFERRED;
}
static int __xuiMessageFreeDocumentBinding(xui_message_document_binding_t** slot)
{
    xui_message_document_binding_t* binding=*slot;if(!binding)return XUI_OK;
    bool complete=false;int status=__xuiMessageBindingRetire(binding,&complete);
    if(!complete)return status;
    xui_context context=binding->pList->pContext;
    xui_cleanup_receipt_t receipt={0};xuiInternalCleanupStart(&receipt,status);
    xrtownershipscope mutation={0};if(!xrtOwnershipMutationBegin(&mutation)){abort();}
    ++binding->iCallbackActivity;
    xui_callback_owner_t activate=binding->tActivateOwner,task=binding->tTaskOwner;
    binding->tActivateOwner=binding->tTaskOwner=(xui_callback_owner_t){0};
    if(!xrtOwnershipScopeEnd(&mutation)){abort();}
    xuiInternalCleanupAdd(&receipt,xuiInternalCallbackOwnerDropOutcome(context,&activate,receipt.status,receipt.error));
    xuiInternalCleanupAdd(&receipt,xuiInternalCallbackOwnerDropOutcome(context,&task,receipt.status,receipt.error));
    if(binding->iSubscription)doc_unsubscribe_native(binding->pDocument,binding->iSubscription);
    __xuiMessageDropBodyProjection(binding);
    __xuiMessageAccessibleFreeDocumentNodes(binding);xuiInternalCleanupAdd(&receipt,doc_document_release(binding->pDocument));
    if(!xrtOwnershipMutationBegin(&mutation)){abort();}
    --binding->iCallbackActivity;if(!xrtOwnershipScopeEnd(&mutation)){abort();}
    free(binding);*slot=NULL;return xuiInternalCleanupEnd(context,&receipt);
}

static int __xuiMessageBindingCallbackBegin(xui_message_document_binding_t* binding,xui_call_scope_t* scope,
    const xui_callback_owner_t* source,xui_callback_snapshot_t* snapshot)
{
    if(!binding || binding->bRetiring || binding->iCallbackActivity==UINT_MAX)return XUI_ERROR_INVALID_STATE;
    xui_widget widget=binding->pList;xui_context context=widget->pContext;
    int status=xuiCallScopeBegin(context,scope);if(status!=XUI_OK)return status;
    xrtownershipscope mutation={0};if(!xrtOwnershipMutationBegin(&mutation)){abort();}
    ++binding->iCallbackActivity;if(!xrtOwnershipScopeEnd(&mutation)){abort();}
    xui_callback_owner_t owner=*source;
    if(owner.onHold){
        bool held=false;status=xuiInternalCallbackHoldIsolated(&owner,&held);
        if(status==XUI_OK && (!xuiInternalWidgetIsValid(widget) || binding->bRetiring ||
           context->bCloseRequested || context->bDestroyPending || context->bDestroying))status=XUI_ERROR_INVALID_STATE;
        if(status==XUI_OK){snapshot->pContext=context;snapshot->tOwner=owner;}
        else {
            xerror* first=xrtTakeError();xuiInternalCallScopeRecordOutcome(scope,status,first);
            if(held){int cleanup=xuiInternalCallbackOwnerDropOutcome(context,&owner,status,first);xuiInternalContextCleanupOutcome(context,cleanup,&status,&first);}
            if(!xrtOwnershipMutationBegin(&mutation)){abort();}--binding->iCallbackActivity;if(!xrtOwnershipScopeEnd(&mutation)){abort();}
            status=xuiInternalCallScopeEndOutcome(scope,status,&first);xrtSetErrorTake(first);return status;
        }
    }
    return XUI_OK;
}
static int __xuiMessageBindingCallbackEnd(xui_message_document_binding_t* binding,xui_call_scope_t* scope,
    xui_callback_snapshot_t* snapshot)
{
    int status=xuiInternalCallbackSnapshotEnd(snapshot,XUI_OK);
    xrtownershipscope mutation={0};if(!xrtOwnershipMutationBegin(&mutation)){abort();}
    --binding->iCallbackActivity;if(!xrtOwnershipScopeEnd(&mutation)){abort();}xerror* first=xrtTakeError();
    status=xuiInternalCallScopeEndOutcome(scope,status,&first);xrtSetErrorTake(first);return status;
}
static int __xuiMessageBindingActivate(xui_message_document_binding_t* binding,xui_document_snapshot retained,
    xui_doc_node_id id)
{
    xui_doc_view_activate_owned_proc owned=binding->onActivateOwned;
    xui_doc_view_event_proc raw=binding->tDesc.onActivate;
    void* user=owned ? binding->pActivateUser:binding->tDesc.pUser;
    if(!owned && !raw)return XUI_OK;
    xui_call_scope_t scope={0};xui_callback_snapshot_t snapshot={0};
    int status=__xuiMessageBindingCallbackBegin(binding,&scope,&binding->tActivateOwner,&snapshot);if(status!=XUI_OK)return status;
    const doc_node* node=doc_index_get(retained->state->index,id);
    xstrview resource={0};
    if(node){
        doc_blob* text=node->kind==XUI_DOC_IMAGE && (node->attrs->iMarks & XUI_DOC_LINK) ? node->link_target:node->resource;
        resource=(xstrview){doc_string(text),text ? text->size:0};
        if(owned)owned(binding->pList,id,&resource,user);else raw(binding->pList,id,doc_string(text),user);
    }
    return __xuiMessageBindingCallbackEnd(binding,&scope,&snapshot);
}
static int __xuiMessageBindingToggle(xui_message_document_binding_t* binding,xui_doc_node_id id,int checked)
{
    xui_doc_task_toggle_proc callback=binding->tDesc.onTaskToggle;
    void* user=binding->bTaskOwned ? binding->pTaskUser:binding->tDesc.pUser;
    if(!callback)return XUI_OK;
    xui_call_scope_t scope={0};xui_callback_snapshot_t snapshot={0};
    int status=__xuiMessageBindingCallbackBegin(binding,&scope,&binding->tTaskOwner,&snapshot);if(status!=XUI_OK)return status;
    callback(binding->pList,id,checked,user);return __xuiMessageBindingCallbackEnd(binding,&scope,&snapshot);
}
static void __xuiMessageFreeNode(xui_message_list_data_t* pData, xui_message_node_data_t* pNode)
{
	if ( pNode == NULL ) return;
	__xuiMessageRevokeBodyText(pNode);
	__xuiMessageAccessibleClearText(pNode);
	(void)__xuiMessageFreeDocumentBinding(&pNode->pWorkBinding);
    (void)__xuiMessageFreeDocumentBinding(&pNode->pDocumentBinding);
    if(pNode->pWorkBinding || pNode->pDocumentBinding)return;
	if ( pNode->pTextLayout != NULL ) xuiTextLayoutDestroy(pNode->pTextLayout);
	if ( pNode->pTitleLayout != NULL ) xuiTextLayoutDestroy(pNode->pTitleLayout);
	if ( pNode->arrTextCarets != NULL ) xrtFree(pNode->arrTextCarets);
	__xuiMessageReleaseText(pData, pNode->sId);
	__xuiMessageReleaseText(pData, pNode->sSender);
	__xuiMessageReleaseText(pData, pNode->sTime);
	__xuiMessageReleaseText(pData, pNode->sText);
	__xuiMessageReleaseText(pData, pNode->sParentId);
	__xuiMessageReleaseText(pData, pNode->sTitle);
	memset(pNode, 0, sizeof(*pNode));
}

static void __xuiMessageInvalidateNodeTextLayout(xui_message_node_data_t* pNode)
{
	if ( pNode == NULL ) return;
	pNode->sTextLayoutSource = NULL;
	pNode->iTextCaretCount = 0;
}

static int __xuiMessageReplaceBody(xui_message_list_data_t* pData,
	xui_message_node_data_t* pNode, const char* sText, int iLength)
{
	size_t iSize = (size_t)iLength + 1u;
	char* sCopy = (char*)xrtMalloc(iSize);
	if ( sCopy == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	memcpy(sCopy, __xuiMessageText(sText), iSize);
	if ( pNode->pDocumentBinding == NULL ) __xuiMessageRevokeBodyText(pNode);
	__xuiMessageReleaseText(pData, pNode->sText);
	pNode->sText = sCopy;
	pNode->iTextLength = iLength;
	pNode->iTextCapacity = (uint32_t)iSize;
	return XUI_OK;
}

static int __xuiMessageCopyNode(xui_message_node_data_t* pDst, const xui_message_node_t* pSrc)
{
	int iType;
	int iRet;
	int iLength;
	int iBodyLength = 0;
	if ( (pDst == NULL) || (pSrc == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pSrc->iSize != 0 && pSrc->iSize < offsetof(xui_message_node_t, sParentId) )
		return XUI_ERROR_INVALID_ARGUMENT;
	iRet = __xuiMessageStringLength(pSrc->sId, &iLength);
	if ( iRet == XUI_OK ) iRet = __xuiMessageStringLength(pSrc->sSender, &iLength);
	if ( iRet == XUI_OK ) iRet = __xuiMessageStringLength(pSrc->sTime, &iLength);
	if ( iRet == XUI_OK ) iRet = __xuiMessageStringLength(pSrc->sText, &iBodyLength);
	if ( iRet == XUI_OK && __xuiMessageNodeHasExtension(pSrc) )
		iRet = __xuiMessageStringLength(pSrc->sParentId, &iLength);
	if ( iRet == XUI_OK && __xuiMessageNodeHasExtension(pSrc) )
		iRet = __xuiMessageStringLength(pSrc->sTitle, &iLength);
	if ( iRet != XUI_OK ) return iRet;
	memset(pDst, 0, sizeof(*pDst));
	pDst->bMeasureDirty = 1;
	iType = __xuiMessageNodeTypeValid(pSrc->iType) ? pSrc->iType : XUI_MESSAGE_NODE_OTHER;
	pDst->iType = iType;
	pDst->iFlags = pSrc->iFlags;
	pDst->pUser = pSrc->pUser;
	pDst->iAuxiliaryKind = __xuiMessageNodeHasExtension(pSrc) ? pSrc->iAuxiliaryKind : 0;
	iRet = __xuiMessageReplace(NULL, &pDst->sId, pSrc->sId);
	if ( iRet == XUI_OK ) iRet = __xuiMessageReplace(NULL, &pDst->sSender, pSrc->sSender);
	if ( iRet == XUI_OK ) iRet = __xuiMessageReplace(NULL, &pDst->sTime, pSrc->sTime);
	if ( iRet == XUI_OK ) iRet = __xuiMessageReplaceBody(NULL, pDst, pSrc->sText, iBodyLength);
	if ( iRet == XUI_OK ) iRet = __xuiMessageReplace(NULL, &pDst->sParentId, __xuiMessageNodeHasExtension(pSrc) ? pSrc->sParentId : NULL);
	if ( iRet == XUI_OK ) iRet = __xuiMessageReplace(NULL, &pDst->sTitle, __xuiMessageNodeHasExtension(pSrc) ? pSrc->sTitle : NULL);
	if ( iRet != XUI_OK ) __xuiMessageFreeNode(NULL, pDst);
	return iRet;
}

static int __xuiMessageReserve(xui_message_list_data_t* pData, int iCapacity)
{
	xui_message_node_data_t* pNewNodes;
	int iNewCapacity;
	if ( pData == NULL || iCapacity < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iCapacity <= pData->iNodeCapacity ) return XUI_OK;
	if ( (size_t)iCapacity > SIZE_MAX / sizeof(*pNewNodes) ) return XUI_ERROR_LIMIT_EXCEEDED;
	iNewCapacity = pData->iNodeCapacity > 0 ? pData->iNodeCapacity : 16;
	while ( iNewCapacity < iCapacity ) {
		if ( iNewCapacity > INT_MAX / 2 ) {
			iNewCapacity = iCapacity;
			break;
		}
		iNewCapacity *= 2;
	}
	if ( (size_t)iNewCapacity > SIZE_MAX / sizeof(*pNewNodes) ) return XUI_ERROR_LIMIT_EXCEEDED;
	pNewNodes = (xui_message_node_data_t*)xrtMalloc(sizeof(*pNewNodes) * (size_t)iNewCapacity);
	if ( pNewNodes == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	memset(pNewNodes, 0, sizeof(*pNewNodes) * (size_t)iNewCapacity);
	if ( pData->arrNodes != NULL ) {
		memcpy(pNewNodes, pData->arrNodes, sizeof(*pNewNodes) * (size_t)pData->iNodeCount);
		xrtFree(pData->arrNodes);
	}
	pData->arrNodes = pNewNodes;
	pData->iNodeCapacity = iNewCapacity;
	return XUI_OK;
}

static int __xuiMessageInitNodeIndex(xui_message_list_data_t* pData)
{
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->mapNodeIds.ValueSize != 0 ) return XUI_OK;
	return xuiXrtMapInit(&pData->mapNodeIds, sizeof(int)) ?
		XUI_OK : XUI_ERROR_OUT_OF_MEMORY;
}

static int __xuiMessageIndexNodeId(xui_message_list_data_t* pData, int iIndex)
{
	const char* sId;
	int* pStoredIndex;
	bool bNew;
	int iRet;
	if ( pData == NULL || iIndex < 0 || iIndex >= pData->iNodeCapacity )
		return XUI_ERROR_INVALID_ARGUMENT;
	sId = __xuiMessageText(pData->arrNodes[iIndex].sId);
	if ( sId[0] == 0 ) return XUI_OK;
	iRet = __xuiMessageInitNodeIndex(pData);
	if ( iRet != XUI_OK ) return iRet;
	pStoredIndex = (int*)xuiXrtMapGet(&pData->mapNodeIds, sId, strlen(sId));
	if ( pStoredIndex != NULL ) return XUI_OK;
	bNew = false;
	pStoredIndex = (int*)xuiXrtMapGetOrAdd(&pData->mapNodeIds,
		sId, strlen(sId), &bNew);
	if ( pStoredIndex == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	if ( bNew ) *pStoredIndex = iIndex;
	return XUI_OK;
}

static void __xuiMessageClearData(xui_message_list_data_t* pData)
{
	int i, iCount;
	if ( pData == NULL ) return;
	iCount = pData->iNodeCount;
	pData->iNodeCount = 0;
	pData->pFirstDocument = NULL;
	pData->iPressedTaskNode = 0;
	pData->iPressedTaskMessage = -1;
	xrtFree(pData->tPendingDocumentAnchor.arrMeasuredPrefix);
	memset(&pData->tPendingDocumentAnchor, 0, sizeof(pData->tPendingDocumentAnchor));
	for ( i = 0; i < iCount; i++ ) {
		__xuiMessageFreeNode(pData, &pData->arrNodes[i]);
	}
	if ( pData->mapNodeIds.ValueSize != 0 ) xrtMapClear(&pData->mapNodeIds);
	pData->iHover = -1;
	pData->iSelected = -1;
	pData->iSelectionAnchorNode = -1;
	pData->iSelectionAnchorOffset = 0;
	pData->iSelectionActiveNode = -1;
	pData->iSelectionActiveOffset = 0;
	memset(&pData->tSelectionAnchorDocument, 0, sizeof(pData->tSelectionAnchorDocument));
	memset(&pData->tSelectionActiveDocument, 0, sizeof(pData->tSelectionActiveDocument));
	pData->bSelecting = 0;
	pData->iDocumentSelectionNode = -1;
	pData->bDocumentSelecting = 0;
	memset(&pData->tTableSelection, 0, sizeof(pData->tTableSelection));
	memset(&pData->tTableDragAnchor, 0, sizeof(pData->tTableDragAnchor));
	memset(&pData->tTableDragFocus, 0, sizeof(pData->tTableDragFocus));
	pData->iTableSelectionNode = -1;
	pData->bTableSelecting = 0;
	pData->fScrollY = 0.0f;
	pData->bScrollPending = 0;
	pData->fContentHeight = 0.0f;
	pData->bLayoutValid = 0;
	pData->iLayoutDirtyFrom = 0;
	pData->iLaidOutCount = 0;
}

static xui_font __xuiMessageFont(xui_widget pWidget, xui_message_list_data_t* pData)
{
	if ( pData == NULL ) return NULL;
	return pData->pFont != NULL ? pData->pFont : xuiGetDefaultFont(xuiWidgetGetContext(pWidget));
}

static xui_message_node_t __xuiMessagePublicNode(const xui_message_node_data_t* pNode)
{
	xui_message_node_t tNode;
	memset(&tNode, 0, sizeof(tNode));
	if ( pNode == NULL ) return tNode;
	tNode.iSize = sizeof(tNode);
	tNode.sId = __xuiMessageText(pNode->sId);
	tNode.sSender = __xuiMessageText(pNode->sSender);
	tNode.sTime = __xuiMessageText(pNode->sTime);
	tNode.sText = __xuiMessageText(pNode->sText);
	tNode.iType = pNode->iType;
	tNode.iFlags = pNode->iFlags;
	tNode.pUser = pNode->pUser;
	tNode.sParentId = __xuiMessageText(pNode->sParentId);
	tNode.sTitle = __xuiMessageText(pNode->sTitle);
	tNode.iAuxiliaryKind = pNode->iAuxiliaryKind;
	return tNode;
}

static float __xuiMessageTextWidth(xui_widget pWidget, xui_font pFont, const char* sText)
{
	xui_proxy pProxy;
	xui_vec2_t tSize;
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	if ( (pProxy != NULL) && (pProxy->textMeasure != NULL) && (pFont != NULL) ) {
		tSize = (xui_vec2_t){0.0f, 0.0f};
		if ( pProxy->textMeasure(pProxy, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=__xuiMessageText(sText), .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT}, &tSize) == XUI_OK ) {
			return tSize.fX;
		}
	}
	return (float)strlen(__xuiMessageText(sText)) * 7.0f;
}

static float __xuiMessageLineHeight(xui_context pContext, xui_font pFont)
{
	xui_proxy pProxy;
	xui_font_metrics_t tMetrics;
	pProxy = xuiInternalContextGetProxy(pContext);
	if ( (pProxy != NULL) && (pProxy->fontGetMetrics != NULL) && (pFont != NULL) ) {
		memset(&tMetrics, 0, sizeof(tMetrics));
		if ( pProxy->fontGetMetrics(pProxy, pFont, &tMetrics) == XUI_OK && tMetrics.fLineHeight > 0.0f ) {
			return tMetrics.fLineHeight;
		}
	}
	return 18.0f;
}

static int __xuiMessageEnsureNodeTextLayout(xui_widget pWidget, xui_message_list_data_t* pData,
	xui_message_node_data_t* pNode, float fMaxWidth, xui_text_layout* ppLayout)
{
	xui_text_layout_desc_t tDesc;
	xui_font pFont;
	int iRet;

	if ( pWidget == NULL || pData == NULL || pNode == NULL || ppLayout == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppLayout = NULL;
	pFont = __xuiMessageFont(pWidget, pData);
	fMaxWidth = __xuiMessageMax(1.0f, fMaxWidth);
	if ( pNode->pTextLayout != NULL && pNode->pTextLayoutFont == pFont &&
	     pNode->sTextLayoutSource == pNode->sText && pNode->fTextLayoutWidth == fMaxWidth &&
	     pNode->iTextDpiGeneration == pWidget->pContext->iDpiGeneration ) {
		*ppLayout = pNode->pTextLayout;
		return XUI_OK;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sText = __xuiMessageText(pNode->sText);
	tDesc.iTextSize = pNode->iTextLength;
	tDesc.pFont = pFont;
	tDesc.fMaxWidth = fMaxWidth;
	tDesc.fMaxHeight = XUI_LAYOUT_UNBOUNDED;
	tDesc.iWrapMode = XUI_TEXT_WRAP_WORD;
	tDesc.iFlags = XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_TOP;
	tDesc.fLineGap = 2.0f;
	pNode->iTextCaretCount = 0;
    iRet=xuiInternalTextLayoutEnsure(xuiWidgetGetContext(pWidget),&pNode->pTextLayout,&tDesc);
	if ( iRet != XUI_OK ) {
		pNode->pTextLayoutFont = NULL;
		pNode->sTextLayoutSource = NULL;
		pNode->fTextLayoutWidth = 0.0f;
		return iRet;
	}
	pNode->pTextLayoutFont = pFont;
	pNode->sTextLayoutSource = pNode->sText;
	pNode->fTextLayoutWidth = fMaxWidth;
	pNode->iTextDpiGeneration = pWidget->pContext->iDpiGeneration;
	*ppLayout = pNode->pTextLayout;
	return XUI_OK;
}

static int __xuiMessageMeasureNodeWrapped(xui_widget pWidget, xui_message_list_data_t* pData,
	xui_message_node_data_t* pNode, float fMaxWidth, xui_vec2_t* pSize)
{
	xui_text_layout pLayout;
	xui_doc_rect_t tDocumentSize;
	int bExact;
	int iRet;
	if ( pNode->pDocumentBinding != NULL ) {
		iRet = __xuiMessageDocumentSync(pNode->pDocumentBinding);
		if ( iRet != XUI_OK ) return iRet;
		fMaxWidth = __xuiMessageMax(1.0f, fMaxWidth);
		iRet = xuiDocumentRendererLayout(pNode->pDocumentBinding->pRenderer, fMaxWidth, 0.0, 0.0);
		if ( iRet == XUI_OK ) iRet = xuiDocumentRendererGetSize(pNode->pDocumentBinding->pRenderer, &tDocumentSize, &bExact);
		if ( iRet != XUI_OK ) return iRet;
		if ( !isfinite(tDocumentSize.height) || tDocumentSize.height < 0 || tDocumentSize.height > 100000000.0 ) return XUI_DOC_ERROR_LIMIT;
		pNode->bDocumentSizeExact = bExact;
		pSize->fX = fMaxWidth;
		pSize->fY = (float)__xuiMessageMax(20.0f, (float)tDocumentSize.height);
		return XUI_OK;
	}

	iRet = __xuiMessageEnsureNodeTextLayout(pWidget, pData, pNode, fMaxWidth, &pLayout);
	if ( iRet == XUI_OK ) {
		*pSize = xuiTextLayoutGetSize(pLayout);
		return XUI_OK;
	}
	pSize->fX = __xuiMessageMin(__xuiMessageTextWidth(pWidget, __xuiMessageFont(pWidget, pData), pNode->sText), fMaxWidth);
	pSize->fY = __xuiMessageLineHeight(xuiWidgetGetContext(pWidget), __xuiMessageFont(pWidget, pData));
	return iRet;
}

static int __xuiMessageMeasureTitle(xui_widget pWidget, xui_message_list_data_t* pData,
	xui_message_node_data_t* pNode, const char* sText, float fMaxWidth, xui_vec2_t* pSize)
{
	xui_text_layout_desc_t tDesc;
	xui_font pFont;
	uint32_t iRevision;
	int iRet;
	if ( pWidget == NULL || pData == NULL || pNode == NULL || pSize == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pFont = __xuiMessageFont(pWidget, pData);
	iRevision = xuiGetLanguageRevision(xuiWidgetGetContext(pWidget));
	fMaxWidth = __xuiMessageMax(1.0f, fMaxWidth);
	if ( pNode->pTitleLayout != NULL && pNode->pTitleLayoutFont == pFont &&
	     pNode->sTitleLayoutSource == sText && pNode->fTitleLayoutWidth == fMaxWidth &&
	     pNode->iTitleLanguageRevision == iRevision &&
	     pNode->iTitleDpiGeneration == pWidget->pContext->iDpiGeneration ) {
		*pSize = xuiTextLayoutGetSize(pNode->pTitleLayout);
		return XUI_OK;
	}
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sText = __xuiMessageText(sText);
	tDesc.iTextSize = -1;
	tDesc.pFont = pFont;
	tDesc.fMaxWidth = fMaxWidth;
	tDesc.fMaxHeight = XUI_LAYOUT_UNBOUNDED;
	tDesc.iWrapMode = XUI_TEXT_WRAP_WORD;
	tDesc.iFlags = XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_TOP;
	tDesc.fLineGap = 2.0f;
    iRet=xuiInternalTextLayoutEnsure(xuiWidgetGetContext(pWidget),&pNode->pTitleLayout,&tDesc);
	if ( iRet != XUI_OK ) {
		pSize->fX = __xuiMessageMin(__xuiMessageTextWidth(pWidget, tDesc.pFont, sText), fMaxWidth);
		pSize->fY = __xuiMessageLineHeight(xuiWidgetGetContext(pWidget), tDesc.pFont);
		return iRet;
	}
	pNode->pTitleLayoutFont = pFont;
	pNode->sTitleLayoutSource = sText;
	pNode->fTitleLayoutWidth = fMaxWidth;
	pNode->iTitleLanguageRevision = iRevision;
	pNode->iTitleDpiGeneration = pWidget->pContext->iDpiGeneration;
	*pSize = xuiTextLayoutGetSize(pNode->pTitleLayout);
	return XUI_OK;
}

static const char* __xuiMessageAuxiliaryTitle(xui_widget pWidget, const xui_message_node_data_t* pNode)
{
	if ( pNode != NULL && pNode->sTitle != NULL && pNode->sTitle[0] != 0 ) return pNode->sTitle;
	return xuiTranslate(xuiWidgetGetContext(pWidget),
		(pNode != NULL && pNode->iAuxiliaryKind == XUI_MESSAGE_AUXILIARY_TOOL) ? XUI_TR_MESSAGE_TOOL : XUI_TR_MESSAGE_THINKING);
}

/* Node bottoms and selectable counts are monotone prefix indexes. */
static int __xuiMessageLowerBoundY(const xui_message_list_data_t* pData, float fY)
{
	int iLow = 0;
	int iHigh = pData->iLaidOutCount;
	while ( iLow < iHigh ) {
		int iMid = iLow + (iHigh - iLow) / 2;
		const xui_rect_t* pRect = &pData->arrNodes[iMid].tNodeRect;
		XUI_MESSAGE_LIST_AUDIT_STEP(HitNode);
		if ( pRect->fY + pRect->fH < fY ) iLow = iMid + 1;
		else iHigh = iMid;
	}
	return iLow;
}

static int __xuiMessageSelectableByCount(const xui_message_list_data_t* pData, int iCount)
{
	int iLow = 0;
	int iHigh = pData->iLaidOutCount;
	if ( iCount <= 0 ) return -1;
	while ( iLow < iHigh ) {
		int iMid = iLow + (iHigh - iLow) / 2;
		XUI_MESSAGE_LIST_AUDIT_STEP(HitNode);
		if ( pData->arrNodes[iMid].iSelectablePrefix < iCount ) iLow = iMid + 1;
		else iHigh = iMid;
	}
	return iLow < pData->iLaidOutCount ? iLow : -1;
}

static void __xuiMessageDirtyNode(xui_message_list_data_t* pData, int iIndex)
{
	pData->arrNodes[iIndex].bMeasureDirty = 1;
	if ( iIndex < pData->iLayoutDirtyFrom ) pData->iLayoutDirtyFrom = iIndex;
}

static int __xuiMessageLayoutNodesForContent(xui_widget pWidget,
	xui_message_list_data_t* pData, xui_rect_t tContent, int bUpdateScroll);

/* The renderer's internal height index is a Fenwick tree. Keep this small
 * lookup local so the MessageList audit can still link against the DLL. */
static double __xuiMessageDocumentHeightBefore(xui_document_renderer pRenderer, size_t iIndex)
{
	double fHeight = 0;
	for ( ; iIndex; iIndex -= iIndex & (~iIndex + 1) ) fHeight += pRenderer->heights[iIndex];
	return fHeight;
}

static size_t __xuiMessageDocumentBlockAt(xui_document_renderer pRenderer, double fY)
{
	size_t iIndex = 0, iBit = 1;
	double fTop = 0;
	while ( iBit <= pRenderer->count / 2 ) iBit <<= 1;
	for ( ; iBit; iBit >>= 1 ) {
		size_t iNext = iIndex + iBit;
		if ( iNext <= pRenderer->count && fTop + pRenderer->heights[iNext] <= fY ) {
			fTop += pRenderer->heights[iNext];
			iIndex = iNext;
		}
	}
	return iIndex < pRenderer->count ? iIndex : pRenderer->count - 1;
}

static int __xuiMessageShouldFollowEnd(const xui_message_list_data_t* pData)
{
	return pData->bAutoScroll && pData->fScrollY >=
		__xuiMessageMax(0.0f, pData->fContentHeight - pData->fLayoutHeight) - 0.5f;
}

static void __xuiMessageCaptureDocumentAnchor(xui_widget pWidget,
	xui_message_list_data_t* pData, xui_rect_t tContent,
	xui_message_document_anchor_t* pAnchor, int bForce)
{
	xui_message_node_data_t* pNode;
	xui_document_renderer pRenderer;
	xui_doc_rect_t tCaret;
	float fLocalY, fTextScreenY;
	int iIndex, bAll, bFrozen;
	size_t i, iBlock;
	memset(pAnchor, 0, sizeof(*pAnchor));
	if ( pData->pFirstDocument == NULL || pData->iLaidOutCount == 0 ||
	     tContent.fH <= 0 || pData->fScrollY <= 0 ) return;
	if ( __xuiMessageShouldFollowEnd(pData) ) return;
	iIndex = __xuiMessageLowerBoundY(pData, pData->fScrollY);
	if ( iIndex < 0 || iIndex >= pData->iLaidOutCount ) return;
	pNode = &pData->arrNodes[iIndex];
	if ( pNode->pDocumentBinding == NULL ||
	     (pNode->iType == XUI_MESSAGE_NODE_AUXILIARY &&
	      (pNode->iFlags & XUI_MESSAGE_NODE_FLAG_COLLAPSED) != 0) ) return;
	bAll = !pData->bLayoutValid || pData->fLayoutWidth != tContent.fW ||
		pData->pLayoutFont != __xuiMessageFont(pWidget, pData) ||
		pData->iLayoutLanguageRevision != xuiGetLanguageRevision(xuiWidgetGetContext(pWidget)) ||
		pData->iLayoutDpiGeneration != pWidget->pContext->iDpiGeneration;
	if ( !bForce && !bAll && !pNode->bMeasureDirty &&
	     pData->iLayoutResourceGeneration == xuiResourceGetRegistryGeneration(
	     xuiWidgetGetContext(pWidget)) ) return;
	fTextScreenY = pNode->tTextRect.fY - pData->fScrollY;
	pAnchor->fScreenY = __xuiMessageMin(__xuiMessageMax(0.0f, tContent.fH - 1.0f),
		__xuiMessageMax(__xuiMessageMin(20.0f, tContent.fH / 4.0f),
			fTextScreenY + 4.0f));
	fLocalY = pData->fScrollY + pAnchor->fScreenY - pNode->tTextRect.fY;
	if ( fLocalY < 0 || fLocalY >= pNode->tTextRect.fH ) return;
	pRenderer = pNode->pDocumentBinding->pRenderer;
	if ( pRenderer == NULL || pRenderer->snapshot == NULL ) return;
	bFrozen = pRenderer->freeze_dynamic_refresh;
	pRenderer->freeze_dynamic_refresh = 1;
	if ( xuiDocumentRendererHitTest(pRenderer,
		__xuiMessageMin(45.0f, pNode->tTextRect.fW / 3.0f),
		fLocalY, &pAnchor->tPosition) == XUI_OK &&
	     xuiDocumentRendererGetCaretRect(pRenderer, &pAnchor->tPosition, &tCaret) == XUI_OK ) {
		pAnchor->pBinding = pNode->pDocumentBinding;
		pAnchor->iNode = iIndex;
		pAnchor->fLineFraction = __xuiMessageClamp(
			(float)((fLocalY - tCaret.y) / __xuiMessageMax(1.0f, (float)tCaret.height)),
			0.0f, 0.99f);
		if ( pRenderer->mode != XUI_DOC_SOURCE_TEXT && pRenderer->count ) {
			iBlock = __xuiMessageDocumentBlockAt(pRenderer, fLocalY);
			pAnchor->iPrefixCount = iBlock + 1;
			pAnchor->iOldBlockCount = pRenderer->count;
			pAnchor->arrMeasuredPrefix = (uint8_t*)xrtMalloc(pAnchor->iPrefixCount);
			if ( pAnchor->arrMeasuredPrefix != NULL )
				for ( i = 0; i < pAnchor->iPrefixCount; i++ )
					pAnchor->arrMeasuredPrefix[i] = (uint8_t)(
						pRenderer->blocks[i].ever_measured || pRenderer->blocks[i].object_dependent);
		}
	}
	pRenderer->freeze_dynamic_refresh = bFrozen;
}

static int __xuiMessageApplyDocumentAnchor(xui_widget pWidget,
	xui_message_list_data_t* pData, xui_rect_t tContent,
	xui_message_document_anchor_t* pAnchor, int* pbChanged)
{
	xui_message_node_data_t* pNode;
	xui_document_renderer pRenderer;
	xui_doc_rect_t tCaret, tSize;
	float fHeight, fScroll;
	int bExact, iRet;
	size_t i;
	if ( pAnchor->pBinding == NULL ) return XUI_OK;
	if ( pAnchor->iNode < 0 || pAnchor->iNode >= pData->iNodeCount ) return XUI_OK;
	pNode = &pData->arrNodes[pAnchor->iNode];
	if ( pNode->pDocumentBinding != pAnchor->pBinding ) return XUI_OK;
	pRenderer = pNode->pDocumentBinding->pRenderer;
	if ( pRenderer == NULL || pRenderer->snapshot == NULL ||
	     pAnchor->tPosition.iDocumentId != pRenderer->snapshot->identity ||
	     pAnchor->tPosition.iRevision != pRenderer->snapshot->revision ) return XUI_OK;
	if ( !pAnchor->bPrefixApplied ) {
		pAnchor->bPrefixApplied = 1;
		if ( pAnchor->arrMeasuredPrefix != NULL &&
		     pAnchor->iOldBlockCount == pRenderer->count ) {
			for ( i = 0; i < pAnchor->iPrefixCount; i++ ) {
				if ( !pAnchor->arrMeasuredPrefix[i] ) continue;
				iRet = xuiDocumentRendererLayout(pRenderer,
					__xuiMessageMax(1.0f, pNode->tTextRect.fW),
					__xuiMessageDocumentHeightBefore(pRenderer, i), 1.0);
				if ( iRet != XUI_OK ) return iRet;
			}
		}
	}
	iRet = xuiDocumentRendererGetCaretRect(pRenderer, &pAnchor->tPosition, &tCaret);
	if ( iRet != XUI_OK ) return XUI_OK;
	iRet = xuiDocumentRendererGetSize(pRenderer, &tSize, &bExact);
	if ( iRet != XUI_OK ) return iRet;
	if ( !isfinite(tSize.height) || tSize.height < 0 || tSize.height > 100000000.0 )
		return XUI_DOC_ERROR_LIMIT;
	pNode->bDocumentSizeExact = bExact;
	fHeight = __xuiMessageMax(20.0f, (float)tSize.height);
	if ( fabsf(pNode->tMeasuredText.fY - fHeight) > 0.01f ) {
		pNode->tMeasuredText.fY = fHeight;
		if ( pAnchor->iNode < pData->iLayoutDirtyFrom )
			pData->iLayoutDirtyFrom = pAnchor->iNode;
		iRet = __xuiMessageLayoutNodesForContent(pWidget, pData, tContent, 1);
		if ( iRet != XUI_OK ) return iRet;
		*pbChanged = 1;
	}
	fScroll = pNode->tTextRect.fY + (float)tCaret.y +
		pAnchor->fLineFraction * (float)tCaret.height - pAnchor->fScreenY;
	fScroll = __xuiMessageClamp(fScroll, 0.0f,
		__xuiMessageMax(0.0f, pData->fContentHeight - tContent.fH));
	if ( fabsf(pData->fScrollY - fScroll) > 0.25f ) {
		pData->fScrollY = fScroll;
		*pbChanged = 1;
	}
	return XUI_OK;
}

static int __xuiMessageLayoutNodesForContent(xui_widget pWidget, xui_message_list_data_t* pData,
	xui_rect_t tContent, int bUpdateScroll)
{
	xui_message_node_data_t* pNode;
	float fY;
	float fConversationLaneX;
	float fConversationLaneW;
	float fTextMax;
	float fBubbleW;
	float fBubbleH;
	float fRowH;
	float fAuxIndent;
	float fHeaderH;
	float fMetaW;
	float fLineHeight;
	float fAnchorOffset = 0.0f;
	xui_vec2_t tTextSize;
	xui_vec2_t tTitleSize;
	xui_font pFont;
	uint32_t iLanguageRevision;
	int iStart;
	int iAnchor = -1;
	int iSelectable;
	int bAll;
	int bMeasure;
	int bPinEnd = 0;
	int iRet;
	int i;
	if ( (pWidget == NULL) || (pData == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
    int publicationVersion=pData->iChangeCount;
	pFont = __xuiMessageFont(pWidget, pData);
	iLanguageRevision = xuiGetLanguageRevision(xuiWidgetGetContext(pWidget));
	bAll = !pData->bLayoutValid || pData->fLayoutWidth != tContent.fW ||
		pData->pLayoutFont != pFont || pData->iLayoutLanguageRevision != iLanguageRevision ||
		pData->iLayoutDpiGeneration != pWidget->pContext->iDpiGeneration;
	iStart = bAll ? 0 : pData->iLayoutDirtyFrom;
	if ( iStart >= pData->iNodeCount && !bAll && pData->fLayoutHeight == tContent.fH ) return XUI_OK;
	if ( bUpdateScroll && pData->iLaidOutCount > 0 ) {
		bPinEnd = __xuiMessageShouldFollowEnd(pData);
		iAnchor = __xuiMessageLowerBoundY(pData, pData->fScrollY);
		if ( iAnchor < pData->iLaidOutCount ) fAnchorOffset = pData->fScrollY - pData->arrNodes[iAnchor].tNodeRect.fY;
		else iAnchor = -1;
	}
	fConversationLaneX = pData->tMetrics.fPaddingX + pData->tMetrics.fAvatarSize + pData->tMetrics.fAvatarGap;
	fConversationLaneW = __xuiMessageMax(0.0f, tContent.fW - fConversationLaneX * 2.0f);
	fTextMax = __xuiMessageMax(1.0f, fConversationLaneW - pData->tMetrics.fBubblePaddingX * 2.0f);
	fLineHeight = iStart < pData->iNodeCount ? __xuiMessageLineHeight(xuiWidgetGetContext(pWidget), pFont) : 0.0f;
	/* Finish fallible measurements before replacing any prefix geometry. */
	for ( i = iStart; i < pData->iNodeCount; i++ ) {
		pNode = &pData->arrNodes[i];
		bMeasure = bAll || pNode->bMeasureDirty;
		if ( !bMeasure ) continue;
		XUI_MESSAGE_LIST_AUDIT_STEP(MeasureNode);
		if ( pNode->iType == XUI_MESSAGE_NODE_SYSTEM ) {
			iRet = __xuiMessageMeasureNodeWrapped(pWidget, pData, pNode,
				__xuiMessageMax(1.0f, fConversationLaneW - pData->tMetrics.fSystemPaddingX * 2.0f), &pNode->tMeasuredText);
		} else if ( pNode->iType == XUI_MESSAGE_NODE_AUXILIARY ) {
			fAuxIndent = (pNode->sParentId != NULL && pNode->sParentId[0] != 0) ? 12.0f : 0.0f;
			fBubbleW = __xuiMessageMax(0.0f, fConversationLaneW - fAuxIndent);
			iRet = __xuiMessageMeasureTitle(pWidget, pData, pNode, __xuiMessageAuxiliaryTitle(pWidget, pNode),
				__xuiMessageMax(16.0f, fBubbleW - pData->tMetrics.fBubblePaddingX * 2.0f - 20.0f), &pNode->tMeasuredTitle);
			if ( iRet != XUI_OK && (pFont != NULL || pNode->pDocumentBinding != NULL) ) return iRet;
			if ( (pNode->iFlags & XUI_MESSAGE_NODE_FLAG_COLLAPSED) == 0 )
				iRet = __xuiMessageMeasureNodeWrapped(pWidget, pData, pNode,
					__xuiMessageMax(16.0f, fBubbleW - pData->tMetrics.fBubblePaddingX * 2.0f), &pNode->tMeasuredText);
		} else {
			iRet = __xuiMessageMeasureNodeWrapped(pWidget, pData, pNode, fTextMax, &pNode->tMeasuredText);
			pNode->fMetaWidth = __xuiMessageTextWidth(pWidget, pFont, pNode->sSender);
		}
		if ( iRet != XUI_OK && (pFont != NULL || pNode->pDocumentBinding != NULL) ) return iRet;
	}
	fY = iStart > 0 ? pData->arrNodes[iStart - 1].fNextY : pData->tMetrics.fPaddingY;
	iSelectable = iStart > 0 ? pData->arrNodes[iStart - 1].iSelectablePrefix : 0;
	for ( i = iStart; i < pData->iNodeCount; i++ ) {
		XUI_MESSAGE_LIST_AUDIT_STEP(LayoutNode);
		pNode = &pData->arrNodes[i];
		memset(&pNode->tNodeRect, 0, sizeof(pNode->tNodeRect));
		memset(&pNode->tBubbleRect, 0, sizeof(pNode->tBubbleRect));
		memset(&pNode->tHeaderRect, 0, sizeof(pNode->tHeaderRect));
		memset(&pNode->tTextRect, 0, sizeof(pNode->tTextRect));
		if ( pNode->iType == XUI_MESSAGE_NODE_SYSTEM ) {
			tTextSize = pNode->tMeasuredText;
			fBubbleW = __xuiMessageMin(fConversationLaneW, __xuiMessageMax(56.0f, tTextSize.fX + pData->tMetrics.fSystemPaddingX * 2.0f));
			fBubbleH = __xuiMessageMax(fLineHeight, tTextSize.fY) + pData->tMetrics.fSystemPaddingY * 2.0f;
			pNode->tNodeRect = (xui_rect_t){0.0f, fY, tContent.fW, fBubbleH};
			pNode->tBubbleRect = (xui_rect_t){(tContent.fW - fBubbleW) * 0.5f, fY, fBubbleW, fBubbleH};
			pNode->tTextRect = (xui_rect_t){pNode->tBubbleRect.fX + pData->tMetrics.fSystemPaddingX, fY + pData->tMetrics.fSystemPaddingY, __xuiMessageMax(0.0f, fBubbleW - pData->tMetrics.fSystemPaddingX * 2.0f), fBubbleH - pData->tMetrics.fSystemPaddingY * 2.0f};
			fY += fBubbleH + pData->tMetrics.fNodeGap;
			goto node_done;
		}
		if ( pNode->iType == XUI_MESSAGE_NODE_AUXILIARY ) {
			fAuxIndent = (pNode->sParentId != NULL && pNode->sParentId[0] != 0) ? 12.0f : 0.0f;
			fBubbleW = __xuiMessageMax(0.0f, fConversationLaneW - fAuxIndent);
			fHeaderH = fLineHeight + 10.0f;
			tTitleSize = pNode->tMeasuredTitle;
			fHeaderH = __xuiMessageMax(fHeaderH, tTitleSize.fY + 8.0f);
			memset(&tTextSize, 0, sizeof(tTextSize));
			if ( (pNode->iFlags & XUI_MESSAGE_NODE_FLAG_COLLAPSED) == 0 ) {
				tTextSize = pNode->tMeasuredText;
			}
			fBubbleH = fHeaderH + ((pNode->iFlags & XUI_MESSAGE_NODE_FLAG_COLLAPSED) ? 0.0f : (tTextSize.fY + pData->tMetrics.fBubblePaddingY * 2.0f));
			pNode->tNodeRect = (xui_rect_t){0.0f, fY, tContent.fW, fBubbleH};
			pNode->tBubbleRect = (xui_rect_t){fConversationLaneX + fAuxIndent, fY, fBubbleW, fBubbleH};
			pNode->tHeaderRect = (xui_rect_t){pNode->tBubbleRect.fX, fY, fBubbleW, fHeaderH};
			pNode->tTextRect = (xui_rect_t){pNode->tBubbleRect.fX + pData->tMetrics.fBubblePaddingX, fY + fHeaderH + pData->tMetrics.fBubblePaddingY, __xuiMessageMax(0.0f, fBubbleW - pData->tMetrics.fBubblePaddingX * 2.0f), tTextSize.fY};
			fY += fBubbleH + pData->tMetrics.fNodeGap;
			goto node_done;
		}
		tTextSize = pNode->tMeasuredText;
		fMetaW = pNode->fMetaWidth;
		fBubbleW = __xuiMessageMin(fConversationLaneW,
			__xuiMessageMax(48.0f, __xuiMessageMax(tTextSize.fX + pData->tMetrics.fBubblePaddingX * 2.0f, fMetaW)));
		fBubbleH = __xuiMessageMax(pData->tMetrics.fMinBubbleHeight, tTextSize.fY + pData->tMetrics.fBubblePaddingY * 2.0f);
		fRowH = __xuiMessageMax(pData->tMetrics.fAvatarSize, pData->tMetrics.fMetaHeight + fBubbleH);
		pNode->tNodeRect = (xui_rect_t){0.0f, fY, tContent.fW, fRowH};
		if ( pNode->iType == XUI_MESSAGE_NODE_SELF ) {
			pNode->tBubbleRect = (xui_rect_t){fConversationLaneX + fConversationLaneW - fBubbleW, fY + pData->tMetrics.fMetaHeight, fBubbleW, fBubbleH};
		} else {
			pNode->tBubbleRect = (xui_rect_t){fConversationLaneX, fY + pData->tMetrics.fMetaHeight, fBubbleW, fBubbleH};
		}
		pNode->tTextRect = (xui_rect_t){pNode->tBubbleRect.fX + pData->tMetrics.fBubblePaddingX, pNode->tBubbleRect.fY + pData->tMetrics.fBubblePaddingY, __xuiMessageMax(0.0f, fBubbleW - pData->tMetrics.fBubblePaddingX * 2.0f), fBubbleH - pData->tMetrics.fBubblePaddingY * 2.0f};
		fY += fRowH + pData->tMetrics.fNodeGap;
	node_done:
        if(publicationVersion!=pData->iChangeCount || pWidget->bDestroyPending || pWidget->pContext->bCloseRequested) {
            pData->bLayoutValid=0;return XUI_ERROR_BUSY;
        }
		pNode->fNextY = fY;
		iSelectable += __xuiMessageNodeCanSelect(pNode) ? 1 : 0;
		pNode->iSelectablePrefix = iSelectable;
		pNode->bMeasureDirty = 0;
	}
	pData->fContentHeight = __xuiMessageMax(0.0f, fY - pData->tMetrics.fNodeGap + pData->tMetrics.fPaddingY);
	if ( bUpdateScroll ) {
		if ( bPinEnd ) pData->fScrollY = __xuiMessageMax(0.0f, pData->fContentHeight - tContent.fH);
		else if ( iAnchor >= 0 && iAnchor < pData->iNodeCount ) pData->fScrollY = pData->arrNodes[iAnchor].tNodeRect.fY + fAnchorOffset;
		pData->fScrollY = __xuiMessageClamp(pData->fScrollY, 0.0f, __xuiMessageMax(0.0f, pData->fContentHeight - tContent.fH));
	}
	pData->bLayoutValid = 1;
	pData->iLayoutDirtyFrom = pData->iNodeCount;
	pData->iLaidOutCount = pData->iNodeCount;
	pData->fLayoutWidth = tContent.fW;
	pData->fLayoutHeight = tContent.fH;
	pData->pLayoutFont = pFont;
	pData->iLayoutLanguageRevision = iLanguageRevision;
	pData->iLayoutDpiGeneration = pWidget->pContext->iDpiGeneration;
	return XUI_OK;
}

static int __xuiMessageLayoutNodesImpl(xui_widget pWidget, xui_message_list_data_t* pData)
{
	xui_rect_t tContent = xuiWidgetGetContentRect(pWidget);
	xui_doc_rect_t tSize;
	xui_message_document_anchor_t tAnchor;
	xui_message_node_data_t* pNode;
	float fHeight;
	int iRet, i, iFirst, iDirty, iPass, bExact, bChanged = 0, bAnchorChanged;
	if ( pData->tPendingDocumentAnchor.pBinding != NULL ) {
		tAnchor = pData->tPendingDocumentAnchor;
		memset(&pData->tPendingDocumentAnchor, 0, sizeof(pData->tPendingDocumentAnchor));
	} else __xuiMessageCaptureDocumentAnchor(pWidget, pData, tContent, &tAnchor, 0);
	iRet = __xuiMessageLayoutNodesForContent(pWidget, pData, tContent, 1);
	if ( iRet != XUI_OK ) goto cleanup;
	if ( pData->pFirstDocument == NULL ) goto cleanup;
	for ( iPass = 0; iPass < 8; iPass++ ) {
		bAnchorChanged = 0;
		iRet = __xuiMessageApplyDocumentAnchor(pWidget, pData, tContent,
			&tAnchor, &bAnchorChanged);
		if ( iRet != XUI_OK ) goto cleanup;
		if ( bAnchorChanged ) bChanged = 1;
		iDirty = pData->iNodeCount;
		iFirst = __xuiMessageLowerBoundY(pData, pData->fScrollY);
		for ( i = iFirst; i < pData->iNodeCount; i++ ) {
			pNode = &pData->arrNodes[i];
			if ( pNode->tNodeRect.fY > pData->fScrollY + tContent.fH ) break;
			if ( pNode->pDocumentBinding == NULL ||
			     (pNode->iType == XUI_MESSAGE_NODE_AUXILIARY &&
			      (pNode->iFlags & XUI_MESSAGE_NODE_FLAG_COLLAPSED) != 0) ) continue;
			iRet = __xuiMessageDocumentSync(pNode->pDocumentBinding);
			if ( iRet != XUI_OK ) goto cleanup;
			if ( pNode->bDocumentSizeExact ) {
				iRet = xuiDocumentRendererGetSize(pNode->pDocumentBinding->pRenderer,
					&tSize, &bExact);
				if ( iRet != XUI_OK ) goto cleanup;
				if ( bExact ) continue;
				pNode->bDocumentSizeExact = 0;
			}
			iRet = xuiDocumentRendererLayout(pNode->pDocumentBinding->pRenderer,
				__xuiMessageMax(1.0f, pNode->tTextRect.fW),
				__xuiMessageMax(0.0f, pData->fScrollY - pNode->tTextRect.fY),
				__xuiMessageMax(0.0f, tContent.fH));
			if ( iRet == XUI_OK ) iRet = xuiDocumentRendererGetSize(
				pNode->pDocumentBinding->pRenderer, &tSize, &bExact);
			if ( iRet != XUI_OK ) goto cleanup;
			if ( !isfinite(tSize.height) || tSize.height < 0 || tSize.height > 100000000.0 )
				{ iRet = XUI_DOC_ERROR_LIMIT; goto cleanup; }
			pNode->bDocumentSizeExact = bExact;
			fHeight = __xuiMessageMax(20.0f, (float)tSize.height);
			if ( fabsf(pNode->tMeasuredText.fY - fHeight) > 0.01f ) {
				pNode->tMeasuredText.fY = fHeight;
				if ( i < iDirty ) iDirty = i;
			}
		}
		if ( iDirty == pData->iNodeCount ) {
			if ( !bAnchorChanged ) break;
			continue;
		}
		if ( iDirty < pData->iLayoutDirtyFrom ) pData->iLayoutDirtyFrom = iDirty;
		iRet = __xuiMessageLayoutNodesForContent(pWidget, pData, tContent, 1);
		if ( iRet != XUI_OK ) goto cleanup;
		bChanged = 1;
	}
	if ( bChanged ) {
		(void)xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
cleanup:
	if ( iRet == XUI_OK )
		pData->iLayoutResourceGeneration = xuiResourceGetRegistryGeneration(xuiWidgetGetContext(pWidget));
	xrtFree(tAnchor.arrMeasuredPrefix);
	return iRet;
}
static int __xuiMessageLayoutNodes(xui_widget widget,xui_message_list_data_t* data)
{
    if(data->bLayingOut)return XUI_ERROR_BUSY;
    bool own=data->iCacheActivity==0;xui_call_scope_t scope={0};
    if(own){int status=xuiCallScopeBegin(widget->pContext,&scope);if(status!=XUI_OK)return status;data->iCacheActivity=2;}
    int publicationVersion=data->iChangeCount;
    data->bLayingOut=1;int status=__xuiMessageLayoutNodesImpl(widget,data);data->bLayingOut=0;
    if(status==XUI_OK && (publicationVersion!=data->iChangeCount || widget->bDestroyPending || widget->pContext->bCloseRequested)) {
        data->bLayoutValid=0;data->iLayoutDirtyFrom=0;status=XUI_ERROR_BUSY;
    }
    if(own){data->iCacheActivity=0;xerror* error=xrtTakeError();status=xuiInternalCallScopeEndRestored(&scope,status,error);}
    return status;
}


static int __xuiMessageInvalidate(xui_widget pWidget, xui_message_list_data_t* pData)
{
	int iRet;
	int iPaintRet;
	if ( pData != NULL ) pData->iChangeCount++;
	iRet = __xuiMessageLayoutNodes(pWidget, pData);
	iPaintRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet == XUI_OK ) xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_NODE_CHANGED);
	return iRet != XUI_OK ? iRet : iPaintRet;
}

static void __xuiMessageAccessibleFoldChanged(xui_widget pWidget,
	const xui_message_node_data_t* pNode)
{
	if ( pNode->pDocumentBinding != NULL )
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_STATE_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
}

static int __xuiMessageDocumentSelectionRange(const xui_message_list_data_t* pData,
	int iNode, xui_doc_range_t* pRange);
static int __xuiMessageGetTextSelectionForNode(const xui_message_list_data_t* pData,
	int iNode, int* pStart, int* pEnd);
static int __xuiMessageNodeCanSelect(const xui_message_node_data_t* pNode);
static int __xuiMessageNodeCanSelectText(const xui_message_node_data_t* pNode);
static void __xuiMessageSetTextSelection(xui_message_list_data_t* pData,
	int iAnchorNode, int iAnchorOffset, int iActiveNode, int iActiveOffset);
static int __xuiMessageSetBodySelection(xui_widget pWidget, xui_message_list_data_t* pData,
	int iNode, int iAnchor, int iCaret, const xui_doc_range_t* pRange);
static int __xuiMessageAccessibleSelection(xui_message_list_data_t* pData,
	int iNode, xui_accessible_node_t* pResult);

typedef struct xui_message_accessible_id_map_t {
	xui_doc_node_id iDocumentNodeId;
	uint64_t iAccessibleId;
#ifdef _WIN32
	uint32_t iProjectionIndex;
#endif
} xui_message_accessible_id_map_t;

static int __xuiMessageAccessibleIdMapCompare(const void* pA, const void* pB)
{
	const xui_message_accessible_id_map_t* pLeft = (const xui_message_accessible_id_map_t*)pA;
	const xui_message_accessible_id_map_t* pRight = (const xui_message_accessible_id_map_t*)pB;
	return pLeft->iDocumentNodeId < pRight->iDocumentNodeId ? -1 :
		pLeft->iDocumentNodeId > pRight->iDocumentNodeId ? 1 : 0;
}

static const xui_message_accessible_id_map_t* __xuiMessageAccessibleIdMapFind(
	const xui_message_accessible_id_map_t* arrMap,
	uint64_t iCount, xui_doc_node_id iDocumentNodeId)
{
	uint64_t iLow = 0, iHigh = iCount;
	while ( iLow < iHigh ) {
		uint64_t iMid = iLow + (iHigh - iLow) / 2;
		if ( arrMap[iMid].iDocumentNodeId < iDocumentNodeId ) iLow = iMid + 1;
		else iHigh = iMid;
	}
	return iLow < iCount && arrMap[iLow].iDocumentNodeId == iDocumentNodeId ?
		&arrMap[iLow] : NULL;
}

static int __xuiMessageAccessibleBuildDocument(xui_message_list_data_t* pData,
	xui_message_node_data_t* pNode)
{
	xui_message_document_binding_t* pBinding = pNode->pDocumentBinding;
	xui_document_snapshot pSnapshot = NULL;
	xui_doc_node_id* arrDocumentIds = NULL;
	xui_message_accessible_document_node_t* arrNodes = NULL;
	xui_message_accessible_id_map_t* arrOld = NULL;
	xui_message_accessible_id_map_t* arrNew = NULL;
	uint64_t iIdentity, iRevision, iCount = 0, iNext, i;
	int iRet;
	if ( pBinding == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = xuiDocumentAcquireSnapshot(pBinding->pDocument, &pSnapshot);
	if ( iRet != XUI_OK ) return iRet;
	iIdentity = xuiDocumentSnapshotGetIdentity(pSnapshot);
	iRevision = xuiDocumentSnapshotGetRevision(pSnapshot);
	if ( pBinding->arrAccessibleNodes != NULL &&
	     pBinding->iAccessibleIdentity == iIdentity &&
	     pBinding->iAccessibleRevision == iRevision ) {
		xuiDocumentSnapshotRelease(pSnapshot);
		return XUI_OK;
	}
	iRet = doc_accessible_snapshot_ids(pSnapshot, &arrDocumentIds, &iCount);
	if ( iRet != XUI_OK ) goto done;
	if ( iCount >= INT_MAX || iCount > SIZE_MAX / sizeof(*arrNodes) ||
	     iCount > SIZE_MAX / sizeof(*arrNew) ||
	     pBinding->iAccessibleNodeCount > SIZE_MAX / sizeof(*arrOld) ) {
		iRet = XUI_DOC_ERROR_LIMIT; goto done;
	}
	arrNodes = calloc((size_t)iCount, sizeof(*arrNodes));
	arrNew = malloc((size_t)iCount * sizeof(*arrNew));
	if ( !arrNodes || !arrNew ) { iRet = XUI_ERROR_OUT_OF_MEMORY; goto done; }
	if ( pBinding->iAccessibleIdentity == iIdentity && pBinding->iAccessibleNodeCount ) {
		arrOld = malloc((size_t)pBinding->iAccessibleNodeCount * sizeof(*arrOld));
		if ( !arrOld ) { iRet = XUI_ERROR_OUT_OF_MEMORY; goto done; }
		for ( i = 0; i < pBinding->iAccessibleNodeCount; i++ ) {
			arrOld[i] = (xui_message_accessible_id_map_t){
				.iDocumentNodeId = pBinding->arrAccessibleNodes[i].iDocumentNodeId,
				.iAccessibleId = pBinding->arrAccessibleNodes[i].iAccessibleId
			};
		}
		qsort(arrOld, (size_t)pBinding->iAccessibleNodeCount,
			sizeof(*arrOld), __xuiMessageAccessibleIdMapCompare);
	}
	iNext = pData->iNextAccessibleId;
	for ( i = 0; i < iCount; i++ ) {
		const xui_message_accessible_id_map_t* pOld = arrOld ? __xuiMessageAccessibleIdMapFind(arrOld,
			pBinding->iAccessibleNodeCount, arrDocumentIds[i]) : NULL;
		uint64_t iAccessibleId = pOld ? pOld->iAccessibleId : 0;
		if ( iAccessibleId == 0 ) {
			if ( iNext == UINT64_MAX ) { iRet = XUI_DOC_ERROR_LIMIT; goto done; }
			iAccessibleId = ++iNext;
		}
		arrNodes[i].iDocumentNodeId = arrDocumentIds[i];
		arrNodes[i].iAccessibleId = iAccessibleId;
		arrNew[i] = (xui_message_accessible_id_map_t){
			.iDocumentNodeId = arrDocumentIds[i], .iAccessibleId = iAccessibleId
		};
#ifdef _WIN32
		arrNew[i].iProjectionIndex = (uint32_t)i;
#endif
	}
	qsort(arrNew, (size_t)iCount, sizeof(*arrNew), __xuiMessageAccessibleIdMapCompare);
	for ( i = 0; i < iCount; i++ ) {
		doc_node* pDocumentNode = doc_index_get(pSnapshot->state->index, arrDocumentIds[i]);
		if ( pDocumentNode == NULL ) { iRet = XUI_DOC_ERROR_SCHEMA; goto done; }
		if ( pDocumentNode->id == DOC_ROOT ) {
			arrNodes[i].iParentAccessibleId = pNode->iAccessibleId;
			continue;
		}
		const xui_message_accessible_id_map_t* pParent = __xuiMessageAccessibleIdMapFind(arrNew,
			iCount, pDocumentNode->parent);
		if ( pParent == NULL ) { iRet = XUI_DOC_ERROR_SCHEMA; goto done; }
		arrNodes[i].iParentAccessibleId = pParent->iAccessibleId;
#ifdef _WIN32
		/* Relation offsets are one-based, so a zeroed leaf needs no sentinel setup. */
		xui_message_accessible_document_node_t* pNavigation = &arrNodes[pParent->iProjectionIndex];
		arrNodes[i].iPreviousSibling = pNavigation->iLastChild;
		if ( pNavigation->iLastChild ) arrNodes[pNavigation->iLastChild - 1].iNextSibling = (uint32_t)i + 1;
		else pNavigation->iFirstChild = (uint32_t)i + 1;
		pNavigation->iLastChild = (uint32_t)i + 1;
#endif
	}
	__xuiMessageAccessibleFreeDocumentNodes(pBinding);
	pBinding->arrAccessibleNodes = arrNodes;
	pBinding->iAccessibleNodeCount = iCount;
	pBinding->iAccessibleIdentity = iIdentity;
	pBinding->iAccessibleRevision = iRevision;
	pData->iNextAccessibleId = iNext;
	arrNodes = NULL;
done:
	free(arrDocumentIds); free(arrOld); free(arrNew); free(arrNodes);
	xuiDocumentSnapshotRelease(pSnapshot);
	return iRet;
}

static int __xuiMessageAccessibleDocumentExposed(const xui_message_node_data_t* pNode)
{
	return pNode->iType != XUI_MESSAGE_NODE_AUXILIARY || !(pNode->iFlags & XUI_MESSAGE_NODE_FLAG_COLLAPSED);
}

static int __xuiMessageAccessibleCount(xui_widget pWidget, void* pUser)
{
	xui_message_list_data_t* pData = (xui_message_list_data_t*)pUser;
	uint64_t iCount;
	(void)pWidget;
	if ( pData == NULL || pData->iNodeCount == INT_MAX ) return 0;
	iCount = (uint64_t)pData->iNodeCount + 1;
	for ( xui_message_document_binding_t* pBinding = pData->pFirstDocument; pBinding != NULL;
	      pBinding = pBinding->pNextDocument ) {
		xui_message_node_data_t* pNode = &pData->arrNodes[pBinding->iIndex];
		XUI_MESSAGE_LIST_AUDIT_STEP(AccessibleCount);
		if ( !__xuiMessageAccessibleDocumentExposed(pNode) ) continue;
		if ( __xuiMessageAccessibleBuildDocument(pData, pNode) != XUI_OK ||
		     pBinding->iAccessibleNodeCount > INT_MAX - iCount ) return 0;
		iCount += pBinding->iAccessibleNodeCount;
	}
	return (int)iCount;
}

static int __xuiMessageAccessibleLocate(xui_message_list_data_t* pData,
	int iIndex, int* pMessageIndex, uint64_t* pDocumentIndex)
{
	uint64_t iRow;
	if ( iIndex <= 0 ) return XUI_ERROR_NOT_FOUND;
	/* Strip the document spans preceding this ordinal to recover the row index. */
	iRow = (uint64_t)iIndex - 1;
	for ( xui_message_document_binding_t* pBinding = pData->pFirstDocument; pBinding != NULL;
	      pBinding = pBinding->pNextDocument ) {
		const uint64_t iBoundRow = (uint64_t)pBinding->iIndex;
		xui_message_node_data_t* pNode = &pData->arrNodes[pBinding->iIndex];
		XUI_MESSAGE_LIST_AUDIT_STEP(AccessibleLocate);
		if ( iRow <= iBoundRow ) break;
		if ( !__xuiMessageAccessibleDocumentExposed(pNode) ) continue;
		int iRet = __xuiMessageAccessibleBuildDocument(pData, pNode);
		if ( iRet != XUI_OK ) return iRet;
		if ( iRow - iBoundRow - 1 < pBinding->iAccessibleNodeCount ) {
			*pMessageIndex = pBinding->iIndex;
			*pDocumentIndex = iRow - iBoundRow - 1;
			return XUI_OK;
		}
		iRow -= pBinding->iAccessibleNodeCount;
	}
	if ( iRow >= (uint64_t)pData->iNodeCount ) return XUI_ERROR_NOT_FOUND;
	*pMessageIndex = (int)iRow;
	*pDocumentIndex = UINT64_MAX;
	return XUI_OK;
}

static int __xuiMessageAccessibleBody(xui_message_node_data_t* pNode, const char** psValue)
{
	xui_document_snapshot pSnapshot = NULL;
	xui_document pDocument;
	char* sText = NULL;
	uint64_t iBytes = 0, iIdentity, iRevision;
	int iRet;
	if ( pNode->pDocumentBinding == NULL ) {
		*psValue = __xuiMessageText(pNode->sText);
		return XUI_OK;
	}
	pDocument = pNode->pDocumentBinding->pDocument;
	iIdentity = xuiDocumentGetIdentity(pDocument);
	iRevision = xuiDocumentGetRevision(pDocument);
	if ( pNode->sAccessibleDocumentText != NULL &&
	     pNode->iAccessibleDocumentId == iIdentity &&
	     pNode->iAccessibleDocumentRevision == iRevision ) {
		*psValue = pNode->sAccessibleDocumentText;
		return XUI_OK;
	}
	iRet = xuiDocumentAcquireSnapshot(pDocument, &pSnapshot);
	if ( iRet == XUI_OK ) iRet = xuiDocumentSnapshotCopyPlainText(pSnapshot, &sText, &iBytes);
	if ( pSnapshot != NULL ) {
		iIdentity = xuiDocumentSnapshotGetIdentity(pSnapshot);
		iRevision = xuiDocumentSnapshotGetRevision(pSnapshot);
		xuiDocumentSnapshotRelease(pSnapshot);
	}
	if ( iRet != XUI_OK ) return iRet;
	if ( memchr(sText, 0, (size_t)iBytes) != NULL ) {
		xuiDocumentFreeBuffer(sText);
		return XUI_DOC_ERROR_UNREPRESENTABLE;
	}
	__xuiMessageAccessibleClearText(pNode);
	pNode->sAccessibleDocumentText = sText;
	pNode->iAccessibleDocumentId = iIdentity;
	pNode->iAccessibleDocumentRevision = iRevision;
	*psValue = sText;
	return XUI_OK;
}

static int __xuiMessageAccessibleDocumentRect(const xui_message_node_data_t* pMessage,
	const doc_node* pNode, xui_doc_rect_t* pRect)
{
	xui_message_document_binding_t* pBinding = pMessage->pDocumentBinding;
	int iRet;
	if ( pNode->id == DOC_ROOT ) {
		*pRect = (xui_doc_rect_t){0, 0, pMessage->tTextRect.fW, pMessage->tTextRect.fH};
		return XUI_OK;
	}
	iRet = __xuiMessageDocumentSync(pBinding);
	if ( iRet != XUI_OK ) return iRet;
	if ( pNode->kind == XUI_DOC_CELL ) {
		xui_doc_cell_hit_t tCell = {0};
		tCell.iSize = sizeof(tCell);
		iRet = xuiDocumentRendererGetCellRect(pBinding->pRenderer, pNode->id, &tCell);
		if ( iRet == XUI_OK ) *pRect = tCell.tBounds;
		return iRet;
	}
	return xuiDocumentRendererGetNodeRect(pBinding->pRenderer, pNode->id, pRect);
}

static xui_rect_t __xuiMessageDocumentPaintRect(xui_rect_t tBody, xui_doc_rect_t tRect)
{
	return xuiInternalRectIntersect(tBody, (xui_rect_t){tBody.fX + (float)tRect.x,
		tBody.fY + (float)tRect.y, (float)tRect.width, (float)tRect.height});
}

static int __xuiMessageAccessibleGetDocument(xui_widget pWidget,
	xui_message_list_data_t* pData, int iMessage, uint64_t iDocumentIndex,
	xui_accessible_node_t* pResult)
{
	xui_message_node_data_t* pMessage = &pData->arrNodes[iMessage];
	xui_message_document_binding_t* pBinding = pMessage->pDocumentBinding;
	xui_message_accessible_document_node_t* pEntry;
	xui_document_snapshot pSnapshot = NULL;
	doc_node* pNode;
	xui_doc_rect_t tNodeRect = {0};
	xui_rect_t tWorld, tContent;
	int iRet;
	if ( pBinding == NULL || iDocumentIndex >= pBinding->iAccessibleNodeCount )
		return XUI_ERROR_NOT_FOUND;
	iRet = __xuiMessageLayoutNodes(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiDocumentAcquireSnapshot(pBinding->pDocument, &pSnapshot);
	if ( iRet != XUI_OK ) return iRet;
	if ( pBinding->iAccessibleIdentity != pSnapshot->identity ||
	     pBinding->iAccessibleRevision != pSnapshot->revision ) {
		xuiDocumentSnapshotRelease(pSnapshot);
		return XUI_DOC_ERROR_STALE;
	}
	pEntry = &pBinding->arrAccessibleNodes[iDocumentIndex];
	pNode = doc_index_get(pSnapshot->state->index, pEntry->iDocumentNodeId);
	if ( pNode == NULL ) { xuiDocumentSnapshotRelease(pSnapshot); return XUI_DOC_ERROR_STALE; }
	pResult->iId = pEntry->iAccessibleId;
	pResult->iParentId = pEntry->iParentAccessibleId;
	pResult->iRole = doc_accessible_role(pNode);
	pResult->iState = XUI_ACCESSIBLE_STATE_READONLY;
	pResult->sName = "";
	pResult->sDescription = doc_string(pNode->title);
	if ( pNode->id == DOC_ROOT ) {
		pResult->sName = "Document";
		iRet = __xuiMessageAccessibleBody(pMessage, &pResult->sValue);
	} else {
		if ( pEntry->sValue == NULL ) {
			uint64_t iBytes = 0;
			iRet = doc_accessible_snapshot_value(pSnapshot, pNode,
				&pEntry->sValue, &iBytes);
		}
		if ( iRet == XUI_OK ) {
			if ( pNode->kind == XUI_DOC_IMAGE ) {
				pResult->sName = pEntry->sValue;
				if ( pNode->attrs->iMarks & XUI_DOC_LINK )
					pResult->sDescription = doc_string(pNode->link_target);
			}
			else if ( pNode->kind == XUI_DOC_TEXT &&
			         (pNode->attrs->iMarks & XUI_DOC_LINK) ) {
				pResult->sName = pEntry->sValue;
				pResult->sDescription = doc_string(pNode->resource);
				pResult->sValue = pEntry->sValue;
			} else if ( pNode->kind == XUI_DOC_PARAGRAPH ||
			            pNode->kind == XUI_DOC_HEADING ||
			            pNode->kind == XUI_DOC_TEXT ||
			            pNode->kind == XUI_DOC_CODE_BLOCK ||
			            pNode->kind == XUI_DOC_FOOTNOTE_REF ||
			            pNode->kind == XUI_DOC_LIST ||
			            pNode->kind == XUI_DOC_LIST_ITEM ||
			            pNode->kind == XUI_DOC_QUOTE ||
			            pNode->kind == XUI_DOC_FOOTNOTE ||
			            pNode->kind == XUI_DOC_TABLE ||
			            pNode->kind == XUI_DOC_ROW ||
			            pNode->kind == XUI_DOC_CELL ||
			            pNode->kind == XUI_DOC_MATH ||
			            pNode->kind == XUI_DOC_DIAGRAM ||
			            pNode->kind == XUI_DOC_HTML ||
			            pNode->kind == XUI_DOC_EXTENSION )
				pResult->sValue = pEntry->sValue;
		}
	}
	if ( iRet != XUI_OK ) { xuiDocumentSnapshotRelease(pSnapshot); return iRet; }
	if ( pNode->kind == XUI_DOC_HEADING ) pResult->iLevel = (int)pNode->attrs->iHeadingLevel;
	if ( pNode->kind == XUI_DOC_LIST_ITEM && (pNode->attrs->iFlags & XUI_DOC_TASK) &&
	     (pNode->attrs->iFlags & XUI_DOC_CHECKED) )
		pResult->iState |= XUI_ACCESSIBLE_STATE_CHECKED;
	if ( pNode->kind == XUI_DOC_LIST_ITEM && (pNode->attrs->iFlags & XUI_DOC_TASK) &&
	     pBinding->tDesc.onTaskToggle != NULL ) {
		pResult->iState &= ~XUI_ACCESSIBLE_STATE_READONLY;
		pResult->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_TOGGLE);
	}
	if ( pNode->kind == XUI_DOC_TABLE ) {
		doc_node* pFirstRow = NULL;
		uint64_t iRows = doc_seq_size(pNode->children), iColumns = 0, i;
		pResult->iRowCount = iRows > INT_MAX ? INT_MAX : (int)iRows;
		if ( iRows ) pFirstRow = doc_index_get(pSnapshot->state->index,
			doc_seq_get_id(pNode->children, 0));
		if ( pFirstRow != NULL ) for ( i = 0; i < doc_seq_size(pFirstRow->children); i++ ) {
			doc_node* pCell = doc_index_get(pSnapshot->state->index,
				doc_seq_get_id(pFirstRow->children, i));
			if ( pCell != NULL ) iColumns += pCell->attrs->iColumnSpan ? pCell->attrs->iColumnSpan : 1;
		}
		pResult->iColumnCount = iColumns > INT_MAX ? INT_MAX : (int)iColumns;
	}
	if ( pNode->kind == XUI_DOC_CELL ) {
		doc_table_cell_slot tSlot;
		iRet = doc_table_locate_cell(pSnapshot->state, pNode->id, &tSlot);
		if ( iRet != XUI_OK ) { xuiDocumentSnapshotRelease(pSnapshot); return iRet; }
		pResult->iRow = tSlot.row > INT_MAX ? INT_MAX : (int)tSlot.row;
		pResult->iColumn = tSlot.column > INT_MAX ? INT_MAX : (int)tSlot.column;
		pResult->iRowCount = tSlot.row_span > INT_MAX ? INT_MAX : (int)tSlot.row_span;
		pResult->iColumnCount = tSlot.column_span > INT_MAX ? INT_MAX : (int)tSlot.column_span;
		if ( pData->iTableSelectionNode == iMessage &&
		     pData->tTableSelection.iTableId == tSlot.table &&
		     tSlot.row >= pData->tTableSelection.iRow &&
		     tSlot.column >= pData->tTableSelection.iColumn &&
		     (uint64_t)tSlot.row + tSlot.row_span <=
			(uint64_t)pData->tTableSelection.iRow + pData->tTableSelection.iRows &&
		     (uint64_t)tSlot.column + tSlot.column_span <=
			(uint64_t)pData->tTableSelection.iColumn + pData->tTableSelection.iColumns)
			pResult->iState |= XUI_ACCESSIBLE_STATE_SELECTED;
	}
	if ( pNode->id == DOC_ROOT ) {
		pResult->iState |= XUI_ACCESSIBLE_STATE_SELECTABLE;
		pResult->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_SELECTION);
		iRet = __xuiMessageAccessibleSelection(pData, iMessage, pResult);
		if ( iRet != XUI_OK ) { xuiDocumentSnapshotRelease(pSnapshot); return iRet; }
	} else if ( __xuiMessageNodeCanSelect(pMessage) &&
	     doc_accessible_text_selectable_kind(pNode->kind) ) {
		xui_doc_range_t tRange;
		pResult->iState |= XUI_ACCESSIBLE_STATE_SELECTABLE;
		pResult->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_SELECTION);
		iRet = __xuiMessageDocumentSelectionRange(pData, iMessage, &tRange);
		if ( iRet == XUI_OK ) {
			int bSelected = 0;
			iRet = doc_accessible_snapshot_selection_offsets(pSnapshot, pNode,
				&tRange, &pResult->iTextStart, &pResult->iTextEnd, &bSelected);
			if ( iRet != XUI_OK ) { xuiDocumentSnapshotRelease(pSnapshot); return iRet; }
			if ( bSelected ) pResult->iState |= XUI_ACCESSIBLE_STATE_SELECTED;
		} else if ( iRet != XUI_ERROR_NOT_FOUND ) {
			xuiDocumentSnapshotRelease(pSnapshot); return iRet;
		}
	} else if ( __xuiMessageNodeCanSelect(pMessage) &&
	     doc_selectable_object_kind(pNode->kind) ) {
		xui_doc_range_t tRange;
		int bSelected = 0;
		pResult->iState |= XUI_ACCESSIBLE_STATE_SELECTABLE;
		pResult->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_SELECTION);
		iRet = __xuiMessageDocumentSelectionRange(pData, iMessage, &tRange);
		if ( iRet == XUI_OK ) {
			iRet = doc_accessible_snapshot_object_selected(pSnapshot,
				pNode, &tRange, &bSelected);
			if ( iRet != XUI_OK ) { xuiDocumentSnapshotRelease(pSnapshot); return iRet; }
			if ( bSelected ) pResult->iState |= XUI_ACCESSIBLE_STATE_SELECTED;
		} else if ( iRet != XUI_ERROR_NOT_FOUND ) {
			xuiDocumentSnapshotRelease(pSnapshot); return iRet;
		}
	}
	iRet = __xuiMessageAccessibleDocumentRect(pMessage, pNode, &tNodeRect);
	if ( iRet != XUI_OK && iRet != XUI_ERROR_NOT_FOUND ) {
		xuiDocumentSnapshotRelease(pSnapshot);
		return iRet;
	}
	tWorld = xuiWidgetGetWorldRect(pWidget);
	tContent = xuiWidgetGetContentRect(pWidget);
	if ( iRet == XUI_OK ) {
		xui_rect_t tBody = {tWorld.fX + tContent.fX + pMessage->tTextRect.fX,
			tWorld.fY + tContent.fY + pMessage->tTextRect.fY - pData->fScrollY,
			pMessage->tTextRect.fW, pMessage->tTextRect.fH};
		pResult->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW);
		/* The renderer may lay out objects beyond the body it can paint into. */
		pResult->tBounds = xuiInternalRectIntersect(__xuiMessageDocumentPaintRect(tBody, tNodeRect),
			__xuiMessageVisibleContent(pWidget, tWorld, tContent));
		if ( pResult->tBounds.fW <= 0 || pResult->tBounds.fH <= 0 )
			pResult->iState |= XUI_ACCESSIBLE_STATE_OFFSCREEN;
	} else pResult->iState |= XUI_ACCESSIBLE_STATE_OFFSCREEN;
	if ( (pBinding->onActivateOwned || pBinding->tDesc.onActivate) && (pNode->kind == XUI_DOC_IMAGE ||
	     (pNode->kind == XUI_DOC_TEXT && (pNode->attrs->iMarks & XUI_DOC_LINK)) ||
	     pNode->kind == XUI_DOC_MATH || pNode->kind == XUI_DOC_DIAGRAM ||
	     pNode->kind == XUI_DOC_HTML) )
		pResult->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_ACTIVATE);
	xuiDocumentSnapshotRelease(pSnapshot);
	return XUI_OK;
}

static int __xuiMessageAccessibleSelection(xui_message_list_data_t* pData,
	int iNode, xui_accessible_node_t* pResult)
{
	xui_message_node_data_t* pNode = &pData->arrNodes[iNode];
	uint64_t iAnchor, iCaret;
	int iStart, iEnd, iRet;
	if ( !__xuiMessageNodeCanSelect(pNode) ) return XUI_OK;
	if ( pNode->pDocumentBinding != NULL ) {
		xui_doc_range_t tRange;
		xui_document_snapshot pSnapshot = NULL;
		doc_plain_projection tProjection = {0};
		iRet = __xuiMessageDocumentSelectionRange(pData, iNode, &tRange);
		if ( iRet == XUI_ERROR_NOT_FOUND ) return XUI_OK;
		if ( iRet != XUI_OK ) return iRet;
		iRet = xuiDocumentAcquireSnapshot(pNode->pDocumentBinding->pDocument, &pSnapshot);
		if ( iRet == XUI_OK ) iRet = doc_plain_project(pSnapshot, XUI_DOC_SEMANTIC, &tProjection);
		if ( iRet == XUI_OK && tProjection.bytes > INT_MAX ) iRet = XUI_DOC_ERROR_LIMIT;
		if ( iRet == XUI_OK ) iRet = doc_plain_project_position(&tProjection, &tRange.tAnchor, &iAnchor);
		if ( iRet == XUI_OK ) iRet = doc_plain_project_position(&tProjection, &tRange.tCaret, &iCaret);
		if ( pSnapshot != NULL ) xuiDocumentSnapshotRelease(pSnapshot);
		if ( iRet == XUI_OK ) {
			if ( pData->iSelectionAnchorNode > pData->iSelectionActiveNode ) {
				uint64_t iSwap = iAnchor; iAnchor = iCaret; iCaret = iSwap;
			}
			pResult->iTextStart = (int)iAnchor;
			pResult->iTextEnd = (int)iCaret;
			if ( iAnchor != iCaret ) pResult->iState |= XUI_ACCESSIBLE_STATE_SELECTED;
		}
		doc_plain_projection_free(&tProjection);
		return iRet;
	}
	if ( !__xuiMessageNodeCanSelectText(pNode) ) return XUI_OK;
	if ( strlen(__xuiMessageText(pNode->sText)) > INT_MAX ) return XUI_DOC_ERROR_LIMIT;
	if ( __xuiMessageGetTextSelectionForNode(pData, iNode, &iStart, &iEnd) ) {
		if ( pData->iSelectionAnchorNode > pData->iSelectionActiveNode ||
		     (pData->iSelectionAnchorNode == pData->iSelectionActiveNode &&
		      pData->iSelectionAnchorOffset > pData->iSelectionActiveOffset) ) {
			pResult->iTextStart = iEnd;
			pResult->iTextEnd = iStart;
		} else {
			pResult->iTextStart = iStart;
			pResult->iTextEnd = iEnd;
		}
		pResult->iState |= XUI_ACCESSIBLE_STATE_SELECTED;
	} else if ( pData->iSelectionAnchorNode == iNode &&
	            pData->iSelectionActiveNode == iNode &&
	            pData->iSelectionAnchorOffset == pData->iSelectionActiveOffset )
		pResult->iTextStart = pResult->iTextEnd = pData->iSelectionAnchorOffset;
	return XUI_OK;
}

static int __xuiMessageAccessibleGet(xui_widget pWidget, int iIndex,
	xui_accessible_node_t* pResult, void* pUser)
{
	xui_message_list_data_t* pData = (xui_message_list_data_t*)pUser;
	xui_message_node_data_t* pNode;
	xui_rect_t tWorld, tContent, tRect;
	uint64_t iDocumentIndex;
	int iMessage, iRet;
	if ( pData == NULL || pResult == NULL || iIndex < 0 )
		return XUI_ERROR_NOT_FOUND;
	tWorld = xuiWidgetGetWorldRect(pWidget);
	if ( iIndex == 0 ) {
		pResult->iId = 1;
		pResult->iRole = XUI_ACCESSIBLE_ROLE_LIST;
		pResult->sName = xuiWidgetGetAccessibleName(pWidget) ?
			xuiWidgetGetAccessibleName(pWidget) : "Messages";
		pResult->tBounds = xuiInternalWidgetVisibleWorldRect(pWidget, tWorld);
		pResult->iState = XUI_ACCESSIBLE_STATE_READONLY;
		if ( pResult->tBounds.fW <= 0 || pResult->tBounds.fH <= 0 )
			pResult->iState |= XUI_ACCESSIBLE_STATE_OFFSCREEN;
		return XUI_OK;
	}
	iRet = __xuiMessageAccessibleLocate(pData, iIndex, &iMessage, &iDocumentIndex);
	if ( iRet != XUI_OK ) return iRet;
	if ( iDocumentIndex != UINT64_MAX )
		return __xuiMessageAccessibleGetDocument(pWidget, pData,
			iMessage, iDocumentIndex, pResult);
	iRet = __xuiMessageLayoutNodes(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	pNode = &pData->arrNodes[iMessage];
	if ( pNode->iAccessibleId < 2 ) return XUI_ERROR_INVALID_STATE;
	pResult->iId = pNode->iAccessibleId;
	pResult->iParentId = 1;
	pResult->iRole = pNode->iType == XUI_MESSAGE_NODE_AUXILIARY ?
		XUI_ACCESSIBLE_ROLE_GROUP : XUI_ACCESSIBLE_ROLE_LIST_ITEM;
	pResult->sName = pNode->iType == XUI_MESSAGE_NODE_AUXILIARY ?
		__xuiMessageAuxiliaryTitle(pWidget, pNode) :
		pNode->sSender && pNode->sSender[0] ? pNode->sSender :
		pNode->iType == XUI_MESSAGE_NODE_SYSTEM ? "System message" : "Message";
	pResult->sDescription = __xuiMessageText(pNode->sTime);
	pResult->iState = XUI_ACCESSIBLE_STATE_READONLY | XUI_ACCESSIBLE_STATE_SELECTABLE;
	pResult->iActions = XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SET_SELECTION) |
		XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW);
	if ( pNode->iType == XUI_MESSAGE_NODE_AUXILIARY &&
	     (pNode->iFlags & XUI_MESSAGE_NODE_FLAG_COLLAPSIBLE) ) {
		int bCollapsed = (pNode->iFlags & XUI_MESSAGE_NODE_FLAG_COLLAPSED) != 0;
		pResult->iState |= bCollapsed ? XUI_ACCESSIBLE_STATE_COLLAPSED : XUI_ACCESSIBLE_STATE_EXPANDED;
		pResult->iActions |= XUI_ACCESSIBLE_ACTION_MASK(XUI_ACCESSIBLE_ACTION_TOGGLE) |
			XUI_ACCESSIBLE_ACTION_MASK(bCollapsed ? XUI_ACCESSIBLE_ACTION_EXPAND : XUI_ACCESSIBLE_ACTION_COLLAPSE);
	}
	if ( pNode->iType == XUI_MESSAGE_NODE_AUXILIARY &&
	     (pNode->iFlags & XUI_MESSAGE_NODE_FLAG_COLLAPSED) ) pResult->sValue = "";
	else {
		iRet = __xuiMessageAccessibleBody(pNode, &pResult->sValue);
		if ( iRet != XUI_OK ) return iRet;
	}
	iRet = __xuiMessageAccessibleSelection(pData, iMessage, pResult);
	if ( iRet != XUI_OK ) return iRet;
	/* Row selection is independent of the text range reported on this row. */
	pResult->iState &= ~XUI_ACCESSIBLE_STATE_SELECTED;
	if ( iMessage == pData->iSelected ) pResult->iState |= XUI_ACCESSIBLE_STATE_SELECTED;
	tContent = xuiWidgetGetContentRect(pWidget);
	tRect = pNode->tNodeRect;
	pResult->tBounds = (xui_rect_t){tWorld.fX + tContent.fX + tRect.fX,
		tWorld.fY + tContent.fY + tRect.fY - pData->fScrollY, tRect.fW, tRect.fH};
	pResult->tBounds = xuiInternalRectIntersect(pResult->tBounds,
		__xuiMessageVisibleContent(pWidget, tWorld, tContent));
	if ( pResult->tBounds.fW <= 0 || pResult->tBounds.fH <= 0 )
		pResult->iState |= XUI_ACCESSIBLE_STATE_OFFSCREEN;
	return XUI_OK;
}

static xui_doc_cell_hit_t __xuiMessageTableSlotHit(const doc_table_cell_slot* pSlot)
{
	xui_doc_cell_hit_t tHit = {0};
	tHit.iSize = sizeof(tHit);
	tHit.iTableId = pSlot->table;
	tHit.iCellId = pSlot->cell;
	tHit.iRow = pSlot->row;
	tHit.iColumn = pSlot->column;
	tHit.iRowSpan = pSlot->row_span;
	tHit.iColumnSpan = pSlot->column_span;
	return tHit;
}

static xui_doc_table_selection_t __xuiMessageTableRangeFromCells(
	const xui_doc_cell_hit_t* pAnchor, const xui_doc_cell_hit_t* pFocus)
{
	xui_doc_table_selection_t tRange = {0};
	uint32_t iEndRow, iEndColumn;
	tRange.iSize = sizeof(tRange);
	tRange.iTableId = pAnchor->iTableId;
	tRange.iRow = pAnchor->iRow < pFocus->iRow ? pAnchor->iRow : pFocus->iRow;
	tRange.iColumn = pAnchor->iColumn < pFocus->iColumn ? pAnchor->iColumn : pFocus->iColumn;
	iEndRow = pAnchor->iRow + pAnchor->iRowSpan;
	iEndColumn = pAnchor->iColumn + pAnchor->iColumnSpan;
	if ( pFocus->iRow + pFocus->iRowSpan > iEndRow )
		iEndRow = pFocus->iRow + pFocus->iRowSpan;
	if ( pFocus->iColumn + pFocus->iColumnSpan > iEndColumn )
		iEndColumn = pFocus->iColumn + pFocus->iColumnSpan;
	tRange.iRows = iEndRow - tRange.iRow;
	tRange.iColumns = iEndColumn - tRange.iColumn;
	return tRange;
}

static int __xuiMessageFinishAccessibleSelection(xui_widget pWidget,
	xui_message_list_data_t* pData, int iRow, int bBodyChanged)
{
	if ( iRow != pData->iSelected ) {
		int iRet = xuiMessageListSetSelected(pWidget, iRow);
		if ( iRet != XUI_OK && bBodyChanged )
			xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
		return iRet;
	}
	if ( !bBodyChanged ) return XUI_OK;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiMessageSetDocumentTableSelectionAt(xui_widget pWidget,
	xui_message_list_data_t* pData, int iMessage,
	const xui_doc_table_selection_t* pSelection, int bInteraction)
{
	xui_message_node_data_t* pMessage;
	xui_document_snapshot pSnapshot = NULL;
	xui_doc_table_selection_t tExpanded;
	doc_table_cell_slot tFirst, tLast;
	int bChanged;
	int iRet;
	if ( pData == NULL || iMessage < 0 || iMessage >= pData->iNodeCount )
		return XUI_ERROR_INVALID_ARGUMENT;
	pMessage = &pData->arrNodes[iMessage];
	if ( pMessage->pDocumentBinding == NULL ) return XUI_ERROR_NOT_FOUND;
	if ( pSelection == NULL ) {
		if ( pData->iTableSelectionNode != iMessage ||
		     pData->tTableSelection.iTableId == 0 ) return XUI_OK;
		iRet = __xuiMessageCancelPointer(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		memset(&pData->tTableSelection, 0, sizeof(pData->tTableSelection));
		memset(&pData->tTableDragAnchor, 0, sizeof(pData->tTableDragAnchor));
		memset(&pData->tTableDragFocus, 0, sizeof(pData->tTableDragFocus));
		pData->iTableSelectionNode = -1;
		pData->bTableSelecting = 0;
		xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
		return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	}
	if ( pSelection->iSize != sizeof(*pSelection) || !pSelection->iTableId ||
	     !pSelection->iRows || !pSelection->iColumns ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( !__xuiMessageNodeCanSelect(pMessage) ) return XUI_ERROR_UNSUPPORTED;
	iRet = xuiDocumentAcquireSnapshot(pMessage->pDocumentBinding->pDocument, &pSnapshot);
	if ( iRet != XUI_OK ) return iRet;
	tExpanded = *pSelection;
	iRet = doc_table_expand_selection(pSnapshot->state, tExpanded.iTableId,
		&tExpanded.iRow, &tExpanded.iColumn,
		&tExpanded.iRows, &tExpanded.iColumns);
	if ( iRet == XUI_OK ) iRet = doc_table_cell_at(pSnapshot->state,
		tExpanded.iTableId, tExpanded.iRow, tExpanded.iColumn, &tFirst);
	if ( iRet == XUI_OK ) iRet = doc_table_cell_at(pSnapshot->state,
		tExpanded.iTableId, tExpanded.iRow + tExpanded.iRows - 1,
		tExpanded.iColumn + tExpanded.iColumns - 1, &tLast);
	xuiDocumentSnapshotRelease(pSnapshot);
	if ( iRet != XUI_OK ) return iRet;
	if ( !bInteraction ) {
		iRet = __xuiMessageCancelPointer(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
	}
	bChanged = pData->iTableSelectionNode != iMessage ||
		pData->tTableSelection.iTableId != tExpanded.iTableId ||
		pData->tTableSelection.iRow != tExpanded.iRow ||
		pData->tTableSelection.iColumn != tExpanded.iColumn ||
		pData->tTableSelection.iRows != tExpanded.iRows ||
		pData->tTableSelection.iColumns != tExpanded.iColumns;
	message_text_change_span textBefore = message_text_changes_begin(pWidget, pData, -1);
	__xuiMessageSetTextSelection(pData, -1, 0, -1, 0);
	message_text_changes_end(pWidget, pData, textBefore, -1);
	pData->iDocumentSelectionNode = -1;
	pData->bSelecting = pData->bDocumentSelecting = 0;
	pData->tTableSelection = tExpanded;
	pData->tTableDragAnchor = __xuiMessageTableSlotHit(&tFirst);
	pData->tTableDragFocus = __xuiMessageTableSlotHit(&tLast);
	pData->iTableSelectionNode = iMessage;
	if ( !bInteraction ) return __xuiMessageFinishAccessibleSelection(pWidget, pData, iMessage, bChanged);
	if ( bChanged ) xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiMessageUpdateTableDrag(xui_widget pWidget,
	xui_message_list_data_t* pData, double fWorldX, double fWorldY)
{
	xui_doc_cell_hit_t tCell = {0}, tAnchor;
	xui_doc_table_selection_t tRange;
	int iMessage, iRet;
	if ( pData == NULL || !pData->bTableSelecting ) return XUI_ERROR_INVALID_STATE;
	iMessage = pData->iTableSelectionNode;
	if ( iMessage < 0 || iMessage >= pData->iNodeCount ) return XUI_ERROR_INVALID_STATE;
	tCell.iSize = sizeof(tCell);
	iRet = __xuiMessageHitDocumentCell(pWidget, pData, iMessage,
		fWorldX, fWorldY, &tCell);
	if ( iRet == XUI_ERROR_NOT_FOUND ) return XUI_OK;
	if ( iRet != XUI_OK ) return iRet;
	if ( tCell.iTableId != pData->tTableDragAnchor.iTableId ) return XUI_OK;
	if ( tCell.iCellId == pData->tTableDragFocus.iCellId ) return XUI_OK;
	tAnchor = pData->tTableDragAnchor;
	tRange = __xuiMessageTableRangeFromCells(&tAnchor, &tCell);
	if ( tRange.iRow == pData->tTableSelection.iRow &&
	     tRange.iColumn == pData->tTableSelection.iColumn &&
	     tRange.iRows == pData->tTableSelection.iRows &&
	     tRange.iColumns == pData->tTableSelection.iColumns ) {
		pData->tTableDragFocus = tCell;
		return XUI_OK;
	}
	iRet = __xuiMessageSetDocumentTableSelectionAt(pWidget, pData,
		iMessage, &tRange, 1);
	if ( pData->iTableSelectionNode == iMessage &&
	     pData->tTableSelection.iTableId == tAnchor.iTableId ) {
		pData->tTableDragAnchor = tAnchor;
		pData->tTableDragFocus = tCell;
		pData->bTableSelecting = 1;
	}
	return iRet;
}

static int __xuiMessageExtendTableSelection(xui_widget pWidget,
	xui_message_list_data_t* pData, int iKey)
{
	xui_document_snapshot pSnapshot = NULL;
	xui_message_document_binding_t* pBinding;
	doc_table_cell_slot tAnchor, tFocus, tTarget;
	xui_doc_table_selection_t tRange;
	xui_doc_cell_hit_t tAnchorHit, tTargetHit, tTargetRect = {0};
	xui_rect_t tContent;
	doc_node* pNode;
	uint32_t iRow, iColumn;
	float fTop, fBottom, fScroll;
	int iMessage, bActive, bAtEdge = 0, iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bActive = pData->tTableSelection.iTableId != 0;
	iMessage = bActive ? pData->iTableSelectionNode : pData->iDocumentSelectionNode;
	if ( iMessage < 0 || iMessage >= pData->iNodeCount ||
	     !__xuiMessageNodeCanSelect(&pData->arrNodes[iMessage]) ) return XUI_ERROR_NOT_FOUND;
	pBinding = pData->arrNodes[iMessage].pDocumentBinding;
	if ( pBinding == NULL ) return XUI_ERROR_NOT_FOUND;
	iRet = xuiDocumentAcquireSnapshot(pBinding->pDocument, &pSnapshot);
	if ( iRet != XUI_OK ) return iRet;
	if ( bActive ) {
		iRet = doc_table_locate_cell(pSnapshot->state,
			pData->tTableDragAnchor.iCellId, &tAnchor);
		if ( iRet == XUI_OK ) iRet = doc_table_locate_cell(pSnapshot->state,
			pData->tTableDragFocus.iCellId, &tFocus);
		if ( iRet != XUI_OK || tAnchor.table != pData->tTableSelection.iTableId ||
		     tFocus.table != tAnchor.table ) {
			iRet = doc_table_cell_at(pSnapshot->state,
				pData->tTableSelection.iTableId, pData->tTableSelection.iRow,
				pData->tTableSelection.iColumn, &tAnchor);
			if ( iRet == XUI_OK ) iRet = doc_table_cell_at(pSnapshot->state,
				pData->tTableSelection.iTableId,
				pData->tTableSelection.iRow + pData->tTableSelection.iRows - 1,
				pData->tTableSelection.iColumn + pData->tTableSelection.iColumns - 1,
				&tFocus);
		}
	} else {
		if ( pData->tSelectionActiveDocument.iSize == 0 ||
		     pData->tSelectionActiveDocument.iKind == XUI_DOC_POSITION_SOURCE )
			iRet = XUI_ERROR_NOT_FOUND;
		else {
			pNode = doc_index_get(pSnapshot->state->index,
				pData->tSelectionActiveDocument.iNodeId);
			while ( pNode != NULL && pNode->kind != XUI_DOC_CELL )
				pNode = pNode->parent ? doc_index_get(pSnapshot->state->index,
					pNode->parent) : NULL;
			iRet = pNode != NULL ? doc_table_locate_cell(pSnapshot->state,
				pNode->id, &tFocus) : XUI_ERROR_NOT_FOUND;
			if ( iRet == XUI_OK ) tAnchor = tFocus;
		}
	}
	if ( iRet != XUI_OK ) { xuiDocumentSnapshotRelease(pSnapshot); return iRet; }
	iRow = tFocus.row; iColumn = tFocus.column;
	if ( iKey == XUI_KEY_LEFT ) {
		if ( iColumn == 0 ) bAtEdge = 1; else iColumn--;
	} else if ( iKey == XUI_KEY_RIGHT ) {
		iColumn += tFocus.column_span;
		if ( iColumn >= tFocus.columns ) bAtEdge = 1;
	} else if ( iKey == XUI_KEY_UP ) {
		if ( iRow == 0 ) bAtEdge = 1; else iRow--;
	} else if ( iKey == XUI_KEY_DOWN ) {
		iRow += tFocus.row_span;
		if ( iRow >= tFocus.rows ) bAtEdge = 1;
	} else { xuiDocumentSnapshotRelease(pSnapshot); return XUI_ERROR_INVALID_ARGUMENT; }
	if ( bAtEdge && bActive ) { xuiDocumentSnapshotRelease(pSnapshot); return XUI_OK; }
	tTarget = tFocus;
	if ( !bAtEdge ) iRet = doc_table_cell_at(pSnapshot->state,
		tFocus.table, iRow, iColumn, &tTarget);
	xuiDocumentSnapshotRelease(pSnapshot);
	if ( iRet != XUI_OK ) return iRet;
	tAnchorHit = __xuiMessageTableSlotHit(&tAnchor);
	tTargetHit = __xuiMessageTableSlotHit(&tTarget);
	tRange = __xuiMessageTableRangeFromCells(&tAnchorHit, &tTargetHit);
	iRet = __xuiMessageSetDocumentTableSelectionAt(pWidget, pData,
		iMessage, &tRange, 1);
	if ( iRet != XUI_OK ) return iRet;
	pData->tTableDragAnchor = tAnchorHit;
	pData->tTableDragFocus = tTargetHit;
	iRet = __xuiMessageLayoutNodes(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiMessageDocumentSync(pBinding);
	if ( iRet != XUI_OK ) return iRet;
	tTargetRect.iSize = sizeof(tTargetRect);
	if ( xuiDocumentRendererGetCellRect(pBinding->pRenderer,
	     tTarget.cell, &tTargetRect) != XUI_OK ) return XUI_OK;
	tContent = xuiWidgetGetContentRect(pWidget);
	fTop = pData->arrNodes[iMessage].tTextRect.fY + (float)tTargetRect.tBounds.y;
	fBottom = fTop + (float)tTargetRect.tBounds.height;
	fScroll = pData->fScrollY;
	if ( fTop < fScroll ) fScroll = fTop;
	else if ( fBottom > fScroll + tContent.fH ) fScroll = fBottom - tContent.fH;
	return fScroll != pData->fScrollY ? xuiMessageListSetScroll(pWidget, fScroll) : XUI_OK;
}

static float __xuiMessageRevealOffset(float fScroll, float fFirst, float fLast)
{
	/* Keep the current offset if the target or viewport already contains the other. */
	return __xuiMessageClamp(fScroll, __xuiMessageMin(fFirst, fLast), __xuiMessageMax(fFirst, fLast));
}

static float __xuiMessageScrollOffsetToReveal(xui_widget pWidget,
	float fScrollY, float fTop, float fHeight)
{
	xui_rect_t tWorld = xuiWidgetGetWorldRect(pWidget);
	xui_rect_t tContent = xuiWidgetGetContentRect(pWidget);
	xui_rect_t tClip = __xuiMessageVisibleContent(pWidget, tWorld, tContent);
	float fViewTop = 0.0f, fViewBottom = tContent.fH;
	if ( tClip.fW > 0 && tClip.fH > 0 ) {
		fViewTop = (float)tClip.fY - tWorld.fY - tContent.fY;
		fViewBottom = fViewTop + tClip.fH;
	}
	return __xuiMessageRevealOffset(fScrollY, fTop - fViewTop, fTop + fHeight - fViewBottom);
}

#if XUI_ENABLE_SCROLL_VIEW
static int __xuiMessageInside(xui_widget pWidget, xui_widget pAncestor)
{
	for ( ; pWidget != NULL; pWidget = xuiWidgetGetParent(pWidget) )
		if ( pWidget == pAncestor ) return 1;
	return 0;
}

static xui_widget __xuiMessageScrollParent(xui_widget pWidget, xui_widget_type pType)
{
	for ( xui_widget pHost = xuiWidgetGetParent(pWidget); pType && pHost; pHost = xuiWidgetGetParent(pHost) ) {
		if ( xuiWidgetIsType(pHost, pType) && __xuiMessageInside(pWidget, xuiScrollViewGetContentWidget(pHost)) )
			return pHost;
	}
	return NULL;
}

static xui_rect_t __xuiMessageClipBeforeScroll(xui_widget pWidget, xui_widget pSpace, xui_rect_t tRect)
{
	if ( pSpace == NULL )
		return xuiInternalRectIntersect(tRect, xuiInternalWidgetVisibleWorldRect(pWidget, xuiWidgetGetWorldRect(pWidget)));
	/* Clips inside this scroll content travel with it; the viewport outside it does not. */
	for ( xui_widget pClip = xuiWidgetGetParent(pWidget); pClip; pClip = xuiWidgetGetParent(pClip) ) {
		int iOverflow = xuiWidgetGetOverflow(pClip);
		if ( iOverflow == XUI_OVERFLOW_CLIP || iOverflow == XUI_OVERFLOW_HIDDEN )
			tRect = xuiInternalRectIntersect(tRect, xuiWidgetGetWorldRect(pClip));
		if ( pClip == pSpace ) break;
	}
	return tRect;
}

static xui_rect_t __xuiMessageRevealViewport(xui_widget pHost, xui_widget pViewport, xui_widget pNext)
{
	xui_rect_t tRect = xuiScrollViewGetViewportRect(pHost);
	xui_rect_t tWorld = xuiWidgetGetWorldRect(pViewport);
	xui_rect_t tContent = xuiWidgetGetContentRect(pViewport);
	tRect.fX = tWorld.fX + tContent.fX;
	tRect.fY = tWorld.fY + tContent.fY;
	return __xuiMessageClipBeforeScroll(pViewport,
		pNext ? xuiScrollViewGetContentWidget(pNext) : NULL, tRect);
}

static xui_rect_t __xuiMessageRevealWorldRect(xui_rect_t tContent, xui_doc_rect_t tTarget, float fScrollY)
{
	return (xui_rect_t){tContent.fX + (float)tTarget.x,
		tContent.fY + (float)tTarget.y - fScrollY, (float)tTarget.width, (float)tTarget.height};
}

static float __xuiMessageRevealAxis(float fScroll, float fStart, float fLength, float fViewStart, float fViewLength)
{
	float fFirst = fScroll + (fStart - fViewStart);
	return __xuiMessageRevealOffset(fScroll, fFirst, fFirst + (fLength - fViewLength));
}
#endif

enum xui_message_reveal_mode {
	XUI_MESSAGE_REVEAL_ACCESSIBLE,
	XUI_MESSAGE_REVEAL_ACCESSIBLE_OBJECT,
	XUI_MESSAGE_REVEAL_TEXT_TOP,
	XUI_MESSAGE_REVEAL_TEXT_BOTTOM,
	XUI_MESSAGE_REVEAL_KEYBOARD,
	XUI_MESSAGE_REVEAL_KEYBOARD_END
};

static float __xuiMessageRevealVertical(enum xui_message_reveal_mode mode, float scroll,
	float first, float last)
{
	if ( mode == XUI_MESSAGE_REVEAL_TEXT_TOP ) return first;
	if ( mode == XUI_MESSAGE_REVEAL_TEXT_BOTTOM ) return last;
	return __xuiMessageRevealOffset(scroll, first, last);
}

static int __xuiMessageObjectCanReachClip(const xui_message_list_data_t* pData,
	xui_doc_rect_t tTarget, xui_rect_t tContent, xui_rect_t tClip)
{
	float fX = tContent.fX + (float)tTarget.x;
	float fY = tContent.fY + (float)tTarget.y;
	float fMaxScroll = __xuiMessageMax(0.0f, pData->fContentHeight - tContent.fH);
	/* Inside this clip, the MessageList can only move the object vertically. */
	return tClip.fW > 0 && tClip.fH > 0 &&
		fX < tClip.fX + tClip.fW && fX + (float)tTarget.width > tClip.fX &&
		fY - fMaxScroll < tClip.fY + tClip.fH && fY + (float)tTarget.height > tClip.fY;
}


#if XUI_ENABLE_SCROLL_VIEW
typedef struct xui_message_reveal_stage_t {
	xui_widget pHost;
	xui_rect_t tAllowed;
	float fScrollX, fScrollY, fMaxX, fMaxY;
} xui_message_reveal_stage_t;

static int __xuiMessageRevealObjectPlan(xui_widget pWidget, xui_widget_type pScrollType,
	xui_widget pHost, xui_rect_t tContent, xui_message_reveal_stage_t* arrStages, size_t iCount)
{
	arrStages[0].tAllowed = __xuiMessageClipBeforeScroll(pWidget, xuiScrollViewGetContentWidget(pHost), tContent);
	for ( size_t i = 1; i < iCount; ++i ) {
		xui_message_reveal_stage_t* stage = &arrStages[i];
		xui_scroll_model_t model = {.iSize = sizeof(model)};
		xui_widget pViewport = xuiScrollViewGetViewportWidget(pHost);
		xui_widget pNext = __xuiMessageScrollParent(pHost, pScrollType);
		if ( pViewport == NULL ) return XUI_ERROR_BUSY;
		stage->pHost = pHost;
		stage->tAllowed = __xuiMessageRevealViewport(pHost, pViewport, pNext);
		int iRet = xuiScrollViewGetScrollSnapshot(pHost, &model);
		if ( iRet != XUI_OK ) return iRet;
		iRet = xuiScrollModelGetMaxOffset(&model, &stage->fMaxX, &stage->fMaxY);
		if ( iRet != XUI_OK ) return iRet;
		stage->fScrollX = model.fScrollX;
		stage->fScrollY = model.fScrollY;
		pHost = pNext;
	}
	/* Pull each outer clip back through that host's full offset range. The resulting
	 * inner target is both paintable locally and reachable from the next viewport. */
	for ( size_t i = iCount - 1; i > 0; --i ) {
		const xui_message_reveal_stage_t* stage = &arrStages[i];
		xui_rect_t rect = stage->tAllowed;
		if ( rect.fW <= 0 || rect.fH <= 0 ) return XUI_ERROR_UNSUPPORTED;
		rect.fX -= stage->fScrollX;
		rect.fY -= stage->fScrollY;
		rect.fW += stage->fMaxX;
		rect.fH += stage->fMaxY;
		arrStages[i - 1].tAllowed = xuiInternalRectIntersect(arrStages[i - 1].tAllowed, rect);
	}
	return XUI_OK;
}

static int __xuiMessageRevealInScrollViews(xui_widget pWidget, xui_message_list_data_t* pData,
	xui_doc_rect_t tTarget, enum xui_message_reveal_mode eMode, xui_widget_type pScrollType,
	xui_widget pHost, const xui_message_reveal_stage_t* stages, size_t stageCount)
{
	xui_context pContext = xuiWidgetGetContext(pWidget);
	const int bKeyboard = eMode == XUI_MESSAGE_REVEAL_KEYBOARD || eMode == XUI_MESSAGE_REVEAL_KEYBOARD_END;
	xui_rect_t tLocal = xuiWidgetGetContentRect(pWidget);
	xui_rect_t tWorld = xuiWidgetGetWorldRect(pWidget);
	xui_rect_t tContent = {tWorld.fX + tLocal.fX, tWorld.fY + tLocal.fY, tLocal.fW, tLocal.fH};
	xui_rect_t tVisible;
	xui_rect_t tRect;
	xui_rect_t tClip;
	int iChange = pData->iChangeCount;
	int iSelect = pData->iSelectCount;
	xui_widget pFocus = bKeyboard ? xuiGetFocusWidget(pContext) : NULL;
	int iRet;
	tClip = __xuiMessageClipBeforeScroll(pWidget, xuiScrollViewGetContentWidget(pHost), tContent);
	if ( stages ) {
		tClip = xuiInternalRectIntersect(tClip, stages[0].tAllowed);
		if ( !__xuiMessageObjectCanReachClip(pData, tTarget, tContent, tClip) )
			return XUI_ERROR_UNSUPPORTED;
	} else if ( tClip.fW <= 0 || tClip.fH <= 0 ) return XUI_OK;
	float fOffsetY = eMode == XUI_MESSAGE_REVEAL_KEYBOARD_END ? pData->fScrollY :
		__xuiMessageRevealVertical(eMode, pData->fScrollY, (float)tTarget.y + tContent.fY - tClip.fY,
			(float)(tTarget.y + tTarget.height) + tContent.fY - (tClip.fY + tClip.fH));
	iRet = fOffsetY == pData->fScrollY ? XUI_OK : xuiMessageListSetScroll(pWidget, fOffsetY);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiMessageListAlive(pContext, pWidget, pData) || pData->iChangeCount != iChange ||
	     (bKeyboard && (pData->iSelectCount != iSelect || xuiGetFocusWidget(pContext) != pFocus)) )
		return XUI_ERROR_BUSY;
	fOffsetY = pData->fScrollY;
	size_t i = 1;
	for ( ; pHost != NULL; ++i ) {
		if ( stages && (i >= stageCount || pHost != stages[i].pHost) ) return XUI_ERROR_BUSY;
		xui_widget pSpace = xuiScrollViewGetContentWidget(pHost);
		xui_widget pViewport = xuiWidgetGetParent(pSpace);
		xui_widget pNext = __xuiMessageScrollParent(pHost, pScrollType);
		float fX, fY, fNewX, fNewY;
		if ( pViewport == NULL || !__xuiMessageInside(pWidget, pSpace) ) return XUI_ERROR_BUSY;
		tVisible = __xuiMessageRevealViewport(pHost, pViewport, pNext);
		if ( stages ) tVisible = xuiInternalRectIntersect(tVisible, stages[i].tAllowed);
		/* Recompute the target after each inner viewport has moved. */
		tWorld = xuiWidgetGetWorldRect(pWidget);
		tContent.fX = tWorld.fX + tLocal.fX;
		tContent.fY = tWorld.fY + tLocal.fY;
		tRect = __xuiMessageRevealWorldRect(tContent, tTarget, fOffsetY);
		tRect = __xuiMessageClipBeforeScroll(pWidget, pSpace, xuiInternalRectIntersect(tRect, tContent));
		if ( tRect.fW <= 0 || tRect.fH <= 0 || tVisible.fW <= 0 || tVisible.fH <= 0 )
			return stages ? XUI_ERROR_BUSY : XUI_OK;
		iRet = xuiScrollViewGetOffset(pHost, &fX, &fY);
		if ( iRet != XUI_OK ) return iRet;
		fNewX = bKeyboard ? fX : __xuiMessageRevealAxis(fX, tRect.fX, tRect.fW, tVisible.fX, tVisible.fW);
		float fFirstY = fY + (tRect.fY - tVisible.fY);
		fNewY = __xuiMessageRevealVertical(eMode, fY, fFirstY, fFirstY + tRect.fH - tVisible.fH);
		if ( fNewX != fX || fNewY != fY ) {
			iRet = xuiScrollViewSetOffset(pHost, fNewX, fNewY);
			if ( iRet != XUI_OK ) return iRet;
			/* ScrollView may call application code before returning. */
			if ( !__xuiMessageListAlive(pContext, pWidget, pData) ||
			     pData->iChangeCount != iChange || pData->fScrollY != fOffsetY ||
			     (bKeyboard && (pData->iSelectCount != iSelect || xuiGetFocusWidget(pContext) != pFocus)) ||
			     !xuiInternalAccessibilityCanAct(pWidget) || !__xuiMessageInside(pWidget, pSpace) )
				return XUI_ERROR_BUSY;
			tClip = xuiWidgetGetContentRect(pWidget);
			if ( tClip.fX != tLocal.fX || tClip.fY != tLocal.fY || tClip.fW != tLocal.fW || tClip.fH != tLocal.fH ||
			     __xuiMessageScrollParent(pHost, pScrollType) != pNext ) return XUI_ERROR_BUSY;
		}
		pHost = pNext;
	}
	if ( stages ) {
		if ( i != stageCount ) return XUI_ERROR_BUSY;
		tWorld = xuiWidgetGetWorldRect(pWidget);
		tContent.fX = tWorld.fX + tLocal.fX;
		tContent.fY = tWorld.fY + tLocal.fY;
		tVisible = __xuiMessageVisibleContent(pWidget, tWorld, tLocal);
		tRect = xuiInternalRectIntersect(tVisible, __xuiMessageRevealWorldRect(tContent, tTarget, fOffsetY));
		if ( tRect.fW <= 0 || tRect.fH <= 0 ) return XUI_ERROR_BUSY;
	}
	return XUI_OK;
}
#endif

static int __xuiMessageReveal(xui_widget pWidget, xui_message_list_data_t* pData,
	xui_doc_rect_t tTarget, enum xui_message_reveal_mode eMode)
{
	float fOffsetY;
	const int bText = eMode == XUI_MESSAGE_REVEAL_TEXT_TOP || eMode == XUI_MESSAGE_REVEAL_TEXT_BOTTOM;
	const int bObject = bText || eMode == XUI_MESSAGE_REVEAL_ACCESSIBLE_OBJECT;
#if XUI_ENABLE_SCROLL_VIEW
	xui_widget_type pScrollType = xuiWidgetFindType(xuiWidgetGetContext(pWidget), "scrollview");
	xui_widget pHost = __xuiMessageScrollParent(pWidget, pScrollType);
	if ( pHost != NULL ) {
		xui_rect_t tLocal = xuiWidgetGetContentRect(pWidget);
		xui_rect_t tWorld = xuiWidgetGetWorldRect(pWidget);
		xui_rect_t tContent = {tWorld.fX + tLocal.fX, tWorld.fY + tLocal.fY, tLocal.fW, tLocal.fH};
		xui_rect_t tVisible = __xuiMessageVisibleContent(pWidget, tWorld, tLocal);
		xui_rect_t tRect = __xuiMessageRevealWorldRect(tContent, tTarget, pData->fScrollY);
		const int bKeyboard = eMode == XUI_MESSAGE_REVEAL_KEYBOARD || eMode == XUI_MESSAGE_REVEAL_KEYBOARD_END;
		/* A short outer viewport can already sit entirely within a large target. */
		if ( !bText && tVisible.fW > 0 && tVisible.fH > 0 && tRect.fW > 0 && tRect.fH > 0 &&
		     (bKeyboard || __xuiMessageRevealAxis(0, tRect.fX, tRect.fW, tVisible.fX, tVisible.fW) == 0) &&
		     __xuiMessageRevealAxis(0, tRect.fY, tRect.fH, tVisible.fY, tVisible.fH) == 0 ) return XUI_OK;
		if ( !bObject )
			return __xuiMessageRevealInScrollViews(pWidget, pData, tTarget, eMode, pScrollType, pHost, NULL, 0);
		xui_message_reveal_stage_t local[8];
		xui_message_reveal_stage_t* stages = local;
		size_t count = 1;
		for ( xui_widget scan = pHost; scan; scan = __xuiMessageScrollParent(scan, pScrollType) ) ++count;
		if ( count > sizeof(local) / sizeof(local[0]) ) {
			if ( count > SIZE_MAX / sizeof(*stages) ) return XUI_ERROR_OUT_OF_MEMORY;
			stages = (xui_message_reveal_stage_t*)xrtMalloc(count * sizeof(*stages));
			if ( stages == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
		}
		int result = __xuiMessageRevealObjectPlan(pWidget, pScrollType, pHost, tContent, stages, count);
		if ( result == XUI_OK )
			result = __xuiMessageRevealInScrollViews(pWidget, pData, tTarget, eMode, pScrollType, pHost, stages, count);
		if ( stages != local ) xrtFree(stages);
		return result;
	}
#endif
	if ( eMode == XUI_MESSAGE_REVEAL_KEYBOARD_END ) return XUI_OK;
	if ( bObject ) {
		xui_rect_t tWorld = xuiWidgetGetWorldRect(pWidget), tContent = xuiWidgetGetContentRect(pWidget);
		xui_rect_t tClip = __xuiMessageVisibleContent(pWidget, tWorld, tContent);
		tContent.fX += tWorld.fX;
		tContent.fY += tWorld.fY;
		if ( !__xuiMessageObjectCanReachClip(pData, tTarget, tContent, tClip) )
			return XUI_ERROR_UNSUPPORTED;
		if ( bText ) {
			float first = (float)tTarget.y + tContent.fY - tClip.fY;
			fOffsetY = __xuiMessageRevealVertical(eMode, pData->fScrollY, first,
				first + (float)tTarget.height - tClip.fH);
			return xuiMessageListSetScroll(pWidget, fOffsetY);
		}
	}
	fOffsetY = __xuiMessageScrollOffsetToReveal(pWidget, pData->fScrollY, (float)tTarget.y, (float)tTarget.height);
	return fOffsetY == pData->fScrollY ? XUI_OK : xuiMessageListSetScroll(pWidget, fOffsetY);
}

static int __xuiMessageAccessibleDocumentAction(xui_widget pWidget,
	xui_message_list_data_t* pData, int iMessage, uint64_t iDocumentIndex,
	int iAction, const void* pPayload)
{
	xui_message_node_data_t* pMessage = &pData->arrNodes[iMessage];
	xui_message_document_binding_t* pBinding = pMessage->pDocumentBinding;
	xui_message_accessible_document_node_t* pEntry;
	xui_document_snapshot pSnapshot = NULL;
	doc_node* pNode;
	int iRet;
	if ( pBinding == NULL || iDocumentIndex >= pBinding->iAccessibleNodeCount )
		return XUI_ERROR_NOT_FOUND;
	if ( iAction == XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW ) {
		if ( pData->bRendering ) return XUI_ERROR_BUSY;
		iRet = __xuiMessageLayoutNodes(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		if ( iDocumentIndex >= pBinding->iAccessibleNodeCount ) return XUI_DOC_ERROR_STALE;
	}
	pEntry = &pBinding->arrAccessibleNodes[iDocumentIndex];
	iRet = xuiDocumentAcquireSnapshot(pBinding->pDocument, &pSnapshot);
	if ( iRet != XUI_OK ) return iRet;
	if ( pBinding->iAccessibleIdentity != pSnapshot->identity ||
	     pBinding->iAccessibleRevision != pSnapshot->revision ) {
		xuiDocumentSnapshotRelease(pSnapshot);
		return XUI_DOC_ERROR_STALE;
	}
	pNode = doc_index_get(pSnapshot->state->index, pEntry->iDocumentNodeId);
	if ( pNode == NULL ) { xuiDocumentSnapshotRelease(pSnapshot); return XUI_DOC_ERROR_STALE; }
	if ( iAction == XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW ) {
		xui_doc_rect_t tRect = {0};
		int bObject = doc_selectable_object_kind(pNode->kind);
		iRet = __xuiMessageAccessibleDocumentRect(pMessage, pNode, &tRect);
		xuiDocumentSnapshotRelease(pSnapshot);
		if ( iRet == XUI_ERROR_NOT_FOUND ) return XUI_ERROR_UNSUPPORTED;
		if ( iRet != XUI_OK ) return iRet;
		if ( bObject ) {
			xui_rect_t tPaint = __xuiMessageDocumentPaintRect(pMessage->tTextRect, tRect);
			/* An empty body intersection cannot be recovered by scrolling any container. */
			if ( tPaint.fW <= 0 || tPaint.fH <= 0 ) return XUI_ERROR_UNSUPPORTED;
			return __xuiMessageReveal(pWidget, pData,
				(xui_doc_rect_t){tPaint.fX, tPaint.fY, tPaint.fW, tPaint.fH}, XUI_MESSAGE_REVEAL_ACCESSIBLE_OBJECT);
		}
		tRect.x += pMessage->tTextRect.fX;
		tRect.y += pMessage->tTextRect.fY;
		return __xuiMessageReveal(pWidget, pData, tRect, XUI_MESSAGE_REVEAL_ACCESSIBLE);
	}
	if ( iAction == XUI_ACCESSIBLE_ACTION_TOGGLE &&
	     pNode->kind == XUI_DOC_LIST_ITEM && (pNode->attrs->iFlags & XUI_DOC_TASK) &&
	     pBinding->tDesc.onTaskToggle != NULL ) {
        xui_doc_node_id task=pNode->id;int checked=(pNode->attrs->iFlags & XUI_DOC_CHECKED)==0;
        int notified=__xuiMessageBindingToggle(pBinding,task,checked);
        xuiDocumentSnapshotRelease(pSnapshot);return notified;
	}
	if ( iAction == XUI_ACCESSIBLE_ACTION_ACTIVATE && (pBinding->onActivateOwned || pBinding->tDesc.onActivate) &&
	     (pNode->kind == XUI_DOC_IMAGE ||
	      (pNode->kind == XUI_DOC_TEXT && (pNode->attrs->iMarks & XUI_DOC_LINK)) ||
	      pNode->kind == XUI_DOC_MATH || pNode->kind == XUI_DOC_DIAGRAM ||
	      pNode->kind == XUI_DOC_HTML) ) {
        int notified=__xuiMessageBindingActivate(pBinding,pSnapshot,pNode->id);
        xuiDocumentSnapshotRelease(pSnapshot);return notified;
	}
	if ( iAction == XUI_ACCESSIBLE_ACTION_SET_SELECTION && pPayload == NULL &&
	     pNode->kind == XUI_DOC_CELL && __xuiMessageNodeCanSelect(pMessage) ) {
		doc_table_cell_slot tSlot;
		xui_doc_table_selection_t tSelected = {0};
		iRet = doc_table_locate_cell(pSnapshot->state, pNode->id, &tSlot);
		xuiDocumentSnapshotRelease(pSnapshot);
		if ( iRet != XUI_OK ) return iRet;
		tSelected.iSize = sizeof(tSelected);
		tSelected.iTableId = tSlot.table;
		tSelected.iRow = tSlot.row;
		tSelected.iColumn = tSlot.column;
		tSelected.iRows = tSlot.row_span;
		tSelected.iColumns = tSlot.column_span;
		return __xuiMessageSetDocumentTableSelectionAt(pWidget, pData,
			iMessage, &tSelected, 0);
	}
	if ( iAction == XUI_ACCESSIBLE_ACTION_SET_SELECTION &&
	     __xuiMessageNodeCanSelect(pMessage) ) {
		xui_doc_range_t tRange = {0};
		if ( doc_selectable_object_kind(pNode->kind) )
			iRet = doc_accessible_snapshot_object_range(pSnapshot, pNode, &tRange);
		else iRet = doc_accessible_snapshot_selection_range(pSnapshot, pNode,
			(const xui_accessible_selection_t*)pPayload, &tRange);
		xuiDocumentSnapshotRelease(pSnapshot);
		if ( iRet != XUI_OK ) return iRet;
		iRet = __xuiMessageCancelPointer(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		int bChanged = __xuiMessageSetBodySelection(pWidget, pData, iMessage, 0, 0, &tRange);
		return __xuiMessageFinishAccessibleSelection(pWidget, pData, iMessage, bChanged);
	}
	xuiDocumentSnapshotRelease(pSnapshot);
	return XUI_ERROR_UNSUPPORTED;
}

static int __xuiMessageFindAccessibleRow(const xui_message_list_data_t* pData, uint64_t iNodeId)
{
	int iLow = 0, iHigh = pData->iNodeCount;
	/* Appending and replacing rows assigns monotonically increasing outer IDs. */
	while ( iLow < iHigh ) {
		const int iMid = iLow + (iHigh - iLow) / 2;
		const uint64_t iId = pData->arrNodes[iMid].iAccessibleId;
		XUI_MESSAGE_LIST_AUDIT_STEP(AccessibleRowSearch);
		if ( iId == iNodeId ) return iMid;
		if ( iId < iNodeId ) iLow = iMid + 1;
		else iHigh = iMid;
	}
	return -1;
}

#ifdef _WIN32
static xui_message_list_data_t* __xuiMessageBuiltInAccessibleData(xui_widget pWidget)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	return pData && pWidget->onAccessibleCount == __xuiMessageAccessibleCount &&
		pWidget->onAccessibleGet == __xuiMessageAccessibleGet && pWidget->pAccessibleUser == pData ?
		pData : NULL;
}

int xuiInternalMessageListAccessibleRow(xui_widget pWidget, uint64_t iId)
{
	xui_message_list_data_t* pData = __xuiMessageBuiltInAccessibleData(pWidget);
	return pData ? __xuiMessageFindAccessibleRow(pData, iId) : -1;
}

static int __xuiMessageAccessibleRowOrdinal(xui_message_list_data_t* pData, int iRow, int* pIndex)
{
	uint64_t iOrdinal = (uint64_t)iRow + 1;
	/* Only expanded embedded documents before this message shift its ordinal. */
	for ( xui_message_document_binding_t* pBinding = pData->pFirstDocument;
	      pBinding != NULL && pBinding->iIndex < iRow; pBinding = pBinding->pNextDocument ) {
		xui_message_node_data_t* pNode = &pData->arrNodes[pBinding->iIndex];
		if ( !__xuiMessageAccessibleDocumentExposed(pNode) ) continue;
		int iRet = __xuiMessageAccessibleBuildDocument(pData, pNode);
		if ( iRet != XUI_OK ) return iRet;
		if ( iOrdinal >= INT_MAX || pBinding->iAccessibleNodeCount >= INT_MAX - iOrdinal )
			return XUI_ERROR_OUT_OF_MEMORY;
		iOrdinal += pBinding->iAccessibleNodeCount;
	}
	if ( iOrdinal >= INT_MAX ) return XUI_ERROR_OUT_OF_MEMORY;
	*pIndex = (int)iOrdinal;
	return XUI_OK;
}

int xuiInternalMessageListAccessibleSelection(xui_widget pWidget, uint64_t* pId, int* pIndex)
{
	xui_message_list_data_t* pData = __xuiMessageBuiltInAccessibleData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_UNSUPPORTED;
	if ( pId == NULL || pIndex == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*pId = 0;
	*pIndex = -1;
	const int iRow = pData->iSelected;
	if ( iRow < 0 || iRow >= pData->iNodeCount ) return XUI_OK;
	int iRet = __xuiMessageAccessibleRowOrdinal(pData, iRow, pIndex);
	if ( iRet != XUI_OK ) return iRet;
	*pId = pData->arrNodes[iRow].iAccessibleId;
	return XUI_OK;
}

int xuiInternalMessageListAccessibleGridItem(xui_widget pWidget, uint64_t iTableId, int iTableIndex,
	int iRow, int iColumn, int* pIndex, uint64_t* pId)
{
	xui_message_list_data_t* pData = __xuiMessageBuiltInAccessibleData(pWidget);
	xui_document_snapshot pSnapshot = NULL;
	uint64_t iDocumentIndex;
	int iMessage;
	if ( pData == NULL ) return XUI_ERROR_UNSUPPORTED;
	int iRet = __xuiMessageAccessibleLocate(pData, iTableIndex, &iMessage, &iDocumentIndex);
	if ( iRet != XUI_OK ) return iRet;
	if ( iDocumentIndex == UINT64_MAX ) return XUI_DOC_ERROR_STALE;
	xui_message_document_binding_t* pBinding = pData->arrNodes[iMessage].pDocumentBinding;
	const xui_message_accessible_document_node_t* arrNodes = pBinding->arrAccessibleNodes;
	const xui_message_accessible_document_node_t* pTable = &arrNodes[iDocumentIndex];
	if ( pTable->iAccessibleId != iTableId ) return XUI_DOC_ERROR_STALE;
	iRet = xuiDocumentAcquireSnapshot(pBinding->pDocument, &pSnapshot);
	if ( iRet != XUI_OK ) return iRet;
	doc_table_cell_slot tSlot;
	if ( pBinding->iAccessibleIdentity != pSnapshot->identity ||
	     pBinding->iAccessibleRevision != pSnapshot->revision ) iRet = XUI_DOC_ERROR_STALE;
	else iRet = doc_table_cell_at(pSnapshot->state, pTable->iDocumentNodeId,
		(uint32_t)iRow, (uint32_t)iColumn, &tSlot);
	xuiDocumentSnapshotRelease(pSnapshot);
	if ( iRet != XUI_OK ) return iRet;
	/* The slot's anchor can be in an earlier row. Use only this table's direct links. */
	uint32_t iTarget = pTable->iFirstChild;
	for ( uint32_t i = tSlot.row; i && iTarget; --i ) iTarget = arrNodes[iTarget - 1].iNextSibling;
	if ( !iTarget ) return XUI_DOC_ERROR_STALE;
	for ( iTarget = arrNodes[iTarget - 1].iFirstChild; iTarget; iTarget = arrNodes[iTarget - 1].iNextSibling ) {
		const xui_message_accessible_document_node_t* pCell = &arrNodes[iTarget - 1];
		if ( pCell->iDocumentNodeId != tSlot.cell ) continue;
		uint64_t iOrdinal = (uint64_t)iTableIndex - iDocumentIndex + iTarget - 1;
		if ( iOrdinal >= INT_MAX ) return XUI_ERROR_OUT_OF_MEMORY;
		*pIndex = (int)iOrdinal;
		*pId = pCell->iAccessibleId;
		return XUI_OK;
	}
	return XUI_DOC_ERROR_STALE;
}

int xuiInternalMessageListAccessibleRelation(xui_widget pWidget, uint64_t iId, int iSourceIndex,
	enum xui_native_doc_relation eRelation, int* pIndex, uint64_t* pId)
{
	xui_message_list_data_t* pData = __xuiMessageBuiltInAccessibleData(pWidget);
	if ( pData == NULL || (iId != 1 && iSourceIndex <= 0) ) return XUI_ERROR_UNSUPPORTED;
	*pIndex = -1;
	*pId = 0;
	const int bChild = eRelation == XUI_NATIVE_DOC_FIRST_CHILD || eRelation == XUI_NATIVE_DOC_LAST_CHILD;
	if ( iId == 1 ) {
		if ( !bChild || !pData->iNodeCount ) return XUI_OK;
		int iRow = eRelation == XUI_NATIVE_DOC_FIRST_CHILD ? 0 : pData->iNodeCount - 1;
		int iRet = __xuiMessageAccessibleRowOrdinal(pData, iRow, pIndex);
		if ( iRet == XUI_OK ) *pId = pData->arrNodes[iRow].iAccessibleId;
		return iRet;
	}
	int iRow;
	uint64_t iDocumentIndex;
	int iRet = __xuiMessageAccessibleLocate(pData, iSourceIndex, &iRow, &iDocumentIndex);
	if ( iRet != XUI_OK ) return iRet;
	xui_message_node_data_t* pNode = &pData->arrNodes[iRow];
	xui_message_document_binding_t* pBinding = pNode->pDocumentBinding;
	if ( iDocumentIndex != UINT64_MAX ) {
		const xui_message_accessible_document_node_t* pEntry = &pBinding->arrAccessibleNodes[iDocumentIndex];
		if ( pEntry->iAccessibleId != iId ) return XUI_ERROR_INVALID_STATE;
		uint32_t iTarget;
		switch ( eRelation ) {
		case XUI_NATIVE_DOC_FIRST_CHILD: iTarget = pEntry->iFirstChild; break;
		case XUI_NATIVE_DOC_LAST_CHILD: iTarget = pEntry->iLastChild; break;
		case XUI_NATIVE_DOC_NEXT_SIBLING: iTarget = pEntry->iNextSibling; break;
		case XUI_NATIVE_DOC_PREVIOUS_SIBLING: iTarget = pEntry->iPreviousSibling; break;
		default: return XUI_ERROR_UNSUPPORTED;
		}
		if ( iTarget ) {
			uint64_t iOrdinal = (uint64_t)iSourceIndex - iDocumentIndex + iTarget - 1;
			if ( iOrdinal >= INT_MAX ) return XUI_ERROR_OUT_OF_MEMORY;
			*pIndex = (int)iOrdinal;
			*pId = pBinding->arrAccessibleNodes[iTarget - 1].iAccessibleId;
		}
		return XUI_OK;
	}
	if ( pNode->iAccessibleId != iId ) return XUI_ERROR_INVALID_STATE;
	if ( bChild ) {
		if ( pBinding == NULL || !__xuiMessageAccessibleDocumentExposed(pNode) ) return XUI_OK;
		iRet = __xuiMessageAccessibleBuildDocument(pData, pNode);
		if ( iRet != XUI_OK ) return iRet;
		if ( pBinding->iAccessibleNodeCount == 0 ) return XUI_OK;
		if ( iSourceIndex >= INT_MAX - 1 ) return XUI_ERROR_OUT_OF_MEMORY;
		*pIndex = iSourceIndex + 1;
		*pId = pBinding->arrAccessibleNodes[0].iAccessibleId;
		return XUI_OK;
	}
	const int bNext = eRelation == XUI_NATIVE_DOC_NEXT_SIBLING;
	const int iTargetRow = iRow + (bNext ? 1 : -1);
	if ( iTargetRow < 0 || iTargetRow >= pData->iNodeCount ) return XUI_OK;
	/* Between adjacent outer rows there is at most one embedded document span. */
	xui_message_node_data_t* pSpan = bNext ? pNode : &pData->arrNodes[iTargetRow];
	uint64_t iDistance = 1;
	if ( pSpan->pDocumentBinding && __xuiMessageAccessibleDocumentExposed(pSpan) ) {
		iRet = __xuiMessageAccessibleBuildDocument(pData, pSpan);
		if ( iRet != XUI_OK ) return iRet;
		iDistance += pSpan->pDocumentBinding->iAccessibleNodeCount;
	}
	if ( bNext ? iDistance >= (uint64_t)(INT_MAX - iSourceIndex) : iDistance >= (uint64_t)iSourceIndex )
		return XUI_ERROR_INVALID_STATE;
	*pIndex = iSourceIndex + (bNext ? (int)iDistance : -(int)iDistance);
	*pId = pData->arrNodes[iTargetRow].iAccessibleId;
	return XUI_OK;
}
#endif

static void __xuiMessageQueueRowSelection(xui_widget pWidget, xui_message_list_data_t* pData, int iOldRow)
{
	const int iCurrentRow = pData->iSelected;
	if ( iOldRow == iCurrentRow ) return;
#ifdef _WIN32
	if ( xuiInternalNativeAccessibilityListening(pWidget->pContext) &&
	     __xuiMessageBuiltInAccessibleData(pWidget) ) {
		int iBefore = -1, iCurrent = -1;
		if ( (iOldRow < 0 || __xuiMessageAccessibleRowOrdinal(pData, iOldRow, &iBefore) == XUI_OK) &&
		     (iCurrentRow < 0 || __xuiMessageAccessibleRowOrdinal(pData, iCurrentRow, &iCurrent) == XUI_OK) ) {
			xuiInternalNativeAccessibilityTrackVirtualSelectionWithRemoval(pWidget,
				iOldRow < 0 ? 0 : pData->arrNodes[iOldRow].iAccessibleId, iBefore,
				iCurrentRow < 0 ? 0 : pData->arrNodes[iCurrentRow].iAccessibleId, iCurrent);
		}
	}
#endif
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
}

static int __xuiMessageAccessibleAction(xui_widget pWidget, uint64_t iNodeId,
	int iAction, const void* pPayload, void* pUser)
{
	xui_message_list_data_t* pData = (xui_message_list_data_t*)pUser;
	xui_message_node_data_t* pNode = NULL;
	uint64_t iDocumentIndex = UINT64_MAX;
	int i;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iAction == XUI_ACCESSIBLE_ACTION_FOCUS && (iNodeId == 0 || iNodeId == 1) )
		return xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget);
	i = __xuiMessageFindAccessibleRow(pData, iNodeId);
	if ( i >= 0 ) pNode = &pData->arrNodes[i];
	for ( xui_message_document_binding_t* pBinding = pData->pFirstDocument;
	      pNode == NULL && pBinding != NULL; pBinding = pBinding->pNextDocument ) {
		xui_message_node_data_t* pCandidate = &pData->arrNodes[pBinding->iIndex];
		int iBuild;
		uint64_t j;
		if ( !__xuiMessageAccessibleDocumentExposed(pCandidate) ) continue;
		iBuild = __xuiMessageAccessibleBuildDocument(pData, pCandidate);
		if ( iBuild != XUI_OK ) return iBuild;
		for ( j = 0; j < pBinding->iAccessibleNodeCount; j++ )
			if ( pBinding->arrAccessibleNodes[j].iAccessibleId == iNodeId ) {
				pNode = pCandidate; i = pBinding->iIndex; iDocumentIndex = j; break;
			}
	}
	if ( pNode == NULL ) return XUI_ERROR_NOT_FOUND;
	if ( iDocumentIndex != UINT64_MAX ) {
		if ( iAction == XUI_ACCESSIBLE_ACTION_FOCUS )
			return xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget);
		if ( pNode->pDocumentBinding->arrAccessibleNodes[iDocumentIndex].iDocumentNodeId != DOC_ROOT ||
		     iAction != XUI_ACCESSIBLE_ACTION_SET_SELECTION )
			return __xuiMessageAccessibleDocumentAction(pWidget, pData,
				i, iDocumentIndex, iAction, pPayload);
	}
	if ( iAction == XUI_ACCESSIBLE_ACTION_FOCUS )
		return xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget);
	if ( iAction == XUI_ACCESSIBLE_ACTION_SCROLL_INTO_VIEW ) {
		xui_rect_t tRect;
		int iRet;
		if ( pData->bRendering ) return XUI_ERROR_BUSY;
		iRet = __xuiMessageLayoutNodes(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		tRect = pData->arrNodes[i].tNodeRect;
		return __xuiMessageReveal(pWidget, pData,
			(xui_doc_rect_t){tRect.fX, tRect.fY, tRect.fW, tRect.fH}, XUI_MESSAGE_REVEAL_ACCESSIBLE);
	}
	if ( iAction == XUI_ACCESSIBLE_ACTION_SET_SELECTION ) {
		const xui_accessible_selection_t* pSelection = (const xui_accessible_selection_t*)pPayload;
		int iAnchor = 0, iCaret = 0, iRet, bChanged = 0;
		if ( pSelection != NULL && (pSelection->iSize < sizeof(*pSelection) ||
		     pSelection->iAnchor < 0 || pSelection->iCaret < 0)) return XUI_ERROR_INVALID_ARGUMENT;
		if ( !__xuiMessageNodeCanSelect(pNode) )
			return pSelection == NULL ? xuiMessageListSetSelected(pWidget, i) : XUI_ERROR_UNSUPPORTED;
		if ( pNode->pDocumentBinding != NULL ) {
			xui_document_snapshot pSnapshot = NULL;
			doc_plain_projection tProjection = {0};
			xui_doc_position_t tAnchor, tCaret;
			const char* sValue = NULL;
			iRet = __xuiMessageAccessibleBody(pNode, &sValue);
			if ( iRet != XUI_OK ) return iRet;
			iRet = xuiDocumentAcquireSnapshot(pNode->pDocumentBinding->pDocument, &pSnapshot);
			if ( iRet == XUI_OK ) iRet = doc_plain_project(pSnapshot, XUI_DOC_SEMANTIC, &tProjection);
			if ( iRet == XUI_OK && tProjection.bytes > INT_MAX ) iRet = XUI_DOC_ERROR_LIMIT;
			if ( iRet == XUI_OK && pSelection != NULL &&
			     ((uint64_t)pSelection->iAnchor > tProjection.bytes ||
			      (uint64_t)pSelection->iCaret > tProjection.bytes)) iRet = XUI_ERROR_INVALID_ARGUMENT;
			if ( iRet == XUI_OK ) {
				iAnchor = pSelection ? pSelection->iAnchor : 0;
				iCaret = pSelection ? pSelection->iCaret : (int)tProjection.bytes;
				if ((iAnchor < (int)tProjection.bytes &&
				     ((unsigned char)tProjection.text[iAnchor] & 0xc0u) == 0x80u) ||
				    (iCaret < (int)tProjection.bytes &&
				     ((unsigned char)tProjection.text[iCaret] & 0xc0u) == 0x80u))
					iRet = XUI_DOC_ERROR_UTF8;
			}
			if ( iRet == XUI_OK ) {
				tAnchor = doc_plain_unproject(&tProjection, (uint64_t)iAnchor, iAnchor <= iCaret);
				tCaret = iAnchor == iCaret ? tAnchor :
					doc_plain_unproject(&tProjection, (uint64_t)iCaret, iCaret < iAnchor);
			}
			doc_plain_projection_free(&tProjection);
			if ( pSnapshot != NULL ) xuiDocumentSnapshotRelease(pSnapshot);
			if ( iRet != XUI_OK ) return iRet;
			iRet = __xuiMessageCancelPointer(pWidget, pData);
			if ( iRet != XUI_OK ) return iRet;
			xui_doc_range_t tRange = {tAnchor, tCaret};
			bChanged = __xuiMessageSetBodySelection(pWidget, pData, i, 0, 0, &tRange);
		} else if ( __xuiMessageNodeCanSelectText(pNode) ) {
			const char* sValue = __xuiMessageText(pNode->sText);
			size_t iBytes = strlen(sValue);
			if ( iBytes > INT_MAX ) return XUI_DOC_ERROR_LIMIT;
			iAnchor = pSelection ? pSelection->iAnchor : 0;
			iCaret = pSelection ? pSelection->iCaret : (int)iBytes;
			if ( (size_t)iAnchor > iBytes || (size_t)iCaret > iBytes )
				return XUI_ERROR_INVALID_ARGUMENT;
			if ( (iAnchor < (int)iBytes && ((unsigned char)sValue[iAnchor] & 0xc0u) == 0x80u) ||
			     (iCaret < (int)iBytes && ((unsigned char)sValue[iCaret] & 0xc0u) == 0x80u) )
				return XUI_DOC_ERROR_UTF8;
			xui_context pContext = pWidget->pContext;
			int iChange = pData->iChangeCount;
			uint32_t iProvider = pWidget->iAccessibleProviderGeneration;
			iRet = __xuiMessageCancelPointer(pWidget, pData);
			if ( iRet != XUI_OK ) return iRet;
			if ( !__xuiMessageListAlive(pContext, pWidget, pData) ||
			     pData->iChangeCount != iChange || pWidget->iAccessibleProviderGeneration != iProvider ||
			     !xuiInternalAccessibilityCanAct(pWidget) ) return XUI_ERROR_INVALID_STATE;
			bChanged = __xuiMessageSetBodySelection(pWidget, pData, i, iAnchor, iCaret, NULL);
		} else if ( pSelection != NULL ) return XUI_ERROR_UNSUPPORTED;
		return __xuiMessageFinishAccessibleSelection(pWidget, pData, i, bChanged);
	}
	if ( pNode->iType == XUI_MESSAGE_NODE_AUXILIARY &&
	     (pNode->iFlags & XUI_MESSAGE_NODE_FLAG_COLLAPSIBLE) &&
	     (iAction == XUI_ACCESSIBLE_ACTION_TOGGLE || iAction == XUI_ACCESSIBLE_ACTION_EXPAND ||
	      iAction == XUI_ACCESSIBLE_ACTION_COLLAPSE) ) {
		int bCollapsed = (pNode->iFlags & XUI_MESSAGE_NODE_FLAG_COLLAPSED) != 0;
		int bNext = iAction == XUI_ACCESSIBLE_ACTION_TOGGLE ? !bCollapsed :
			iAction == XUI_ACCESSIBLE_ACTION_COLLAPSE;
		if ( bNext == bCollapsed ) return XUI_OK;
		message_text_change_span before = message_text_changes_begin(pWidget, pData, i);
		if ( bNext ) {
			__xuiMessageRevokeBodyText(pNode);
			pNode->iFlags |= XUI_MESSAGE_NODE_FLAG_COLLAPSED;
		}
		else pNode->iFlags &= ~XUI_MESSAGE_NODE_FLAG_COLLAPSED;
		message_text_changes_end(pWidget, pData, before, i);
		__xuiMessageDirtyNode(pData, i);
		{
			int iRet = __xuiMessageInvalidate(pWidget, pData);
			if ( iRet == XUI_OK ) __xuiMessageAccessibleFoldChanged(pWidget, pNode);
			return iRet;
		}
	}
	return XUI_ERROR_UNSUPPORTED;
}

static int __xuiMessageNotify(xui_widget pWidget, xui_message_list_data_t* pData, int iEvent, int iIndex, const xui_event_t* pInput)
{
	xui_context pContext;
	xui_message_list_event_t tEvent;
	xui_message_node_t tNode;
	xui_message_node_scope_t tScope;
	if ( pData == NULL || pData->onEvent == NULL ) return 1;
	pContext = xuiWidgetGetContext(pWidget);
	memset(&tEvent, 0, sizeof(tEvent));
	tEvent.iSize = sizeof(tEvent);
	tEvent.iEvent = iEvent;
	tEvent.iIndex = iIndex;
	tEvent.iNodeType = -1;
	if ( (iIndex >= 0) && (iIndex < pData->iNodeCount) ) {
		tNode = __xuiMessagePublicNode(&pData->arrNodes[iIndex]);
		tEvent.pNode = &tNode;
		tEvent.iNodeType = tNode.iType;
		tScope = (xui_message_node_scope_t){pData->pNodeScope, &tNode, 0};
		pData->pNodeScope = &tScope;
	}
	if ( pInput != NULL ) {
		tEvent.fX = pInput->fX;
		tEvent.fY = pInput->fY;
		tEvent.iButton = pInput->iButton;
		tEvent.iModifiers = pInput->iModifiers;
	}
	XUI_INTERNAL_CALLBACK_VOID(pWidget, pData->onEvent, xui_message_list_event_proc, pData->pEventUser, pWidget, &tEvent);
	if ( tEvent.pNode != NULL ) __xuiMessageEndNodeScope(pData, &tScope);
	return __xuiMessageListAlive(pContext, pWidget, pData);
}

static int __xuiMessageGetIndexAtData(xui_widget pWidget, xui_message_list_data_t* pData, float fX, float fY)
{
	xui_rect_t tContent;
	xui_rect_t tRect;
	xui_rect_t tWorld;
	float fLocalX;
	float fLocalY;
	int i;
	if ( (pWidget == NULL) || (pData == NULL) ) return -1;
	if ( __xuiMessageLayoutNodes(pWidget, pData) != XUI_OK ) return -1;
	tContent = xuiWidgetGetContentRect(pWidget);
	tWorld = xuiWidgetGetWorldRect(pWidget);
	if ( !__xuiMessageContainsVisiblePoint(pWidget, tWorld, tContent, fX, fY) ) return -1;
	fLocalX = fX - tWorld.fX - tContent.fX;
	fLocalY = fY - tWorld.fY - tContent.fY + pData->fScrollY;
	i = __xuiMessageLowerBoundY(pData, fLocalY);
	if ( i < pData->iNodeCount ) {
		tRect = pData->arrNodes[i].tNodeRect;
		if ( fLocalX >= tRect.fX && fLocalX <= tRect.fX + tRect.fW && fLocalY >= tRect.fY && fLocalY <= tRect.fY + tRect.fH ) {
			return i;
		}
	}
	return -1;
}

static int __xuiMessageNodeCanSelectText(const xui_message_node_data_t* pNode)
{
	if ( pNode == NULL || pNode->pDocumentBinding != NULL || pNode->iType == XUI_MESSAGE_NODE_SYSTEM ) return 0;
	if ( pNode->iType == XUI_MESSAGE_NODE_AUXILIARY && (pNode->iFlags & XUI_MESSAGE_NODE_FLAG_COLLAPSED) != 0 ) return 0;
	return pNode->sText != NULL && pNode->sText[0] != 0;
}

static int __xuiMessageNodeCanSelect(const xui_message_node_data_t* pNode)
{
	if ( pNode == NULL || pNode->iType == XUI_MESSAGE_NODE_SYSTEM ) return 0;
	if ( pNode->iType == XUI_MESSAGE_NODE_AUXILIARY && (pNode->iFlags & XUI_MESSAGE_NODE_FLAG_COLLAPSED) != 0 ) return 0;
	return pNode->pDocumentBinding != NULL || __xuiMessageNodeCanSelectText(pNode);
}

static int __xuiMessageDocumentBoundary(xui_message_document_binding_t* pBinding,
	int bEnd, xui_doc_position_t* pPosition)
{
	xui_document_snapshot pSnapshot = NULL;
	xui_doc_node_info_t tRoot = {0};
	int iRet;
	if ( pBinding == NULL || pPosition == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = xuiDocumentAcquireSnapshot(pBinding->pDocument, &pSnapshot);
	tRoot.iSize = sizeof(tRoot);
	if ( iRet == XUI_OK ) iRet = xuiDocumentSnapshotGetNode(pSnapshot, XUI_DOCUMENT_ROOT, &tRoot);
	if ( iRet == XUI_OK ) {
		memset(pPosition, 0, sizeof(*pPosition));
		pPosition->iSize = sizeof(*pPosition);
		pPosition->iKind = XUI_DOC_POSITION_GAP;
		pPosition->iDocumentId = xuiDocumentSnapshotGetIdentity(pSnapshot);
		pPosition->iRevision = xuiDocumentSnapshotGetRevision(pSnapshot);
		pPosition->iNodeId = XUI_DOCUMENT_ROOT;
		pPosition->iOffset = bEnd ? tRoot.iChildCount : 0;
		pPosition->iAffinity = bEnd ? XUI_DOC_BEFORE : XUI_DOC_AFTER;
	}
	if ( pSnapshot != NULL ) xuiDocumentSnapshotRelease(pSnapshot);
	return iRet;
}

static int __xuiMessageDocumentSelectionRange(const xui_message_list_data_t* pData,
	int iNode, xui_doc_range_t* pRange)
{
	int iStart, iEnd;
	int bForward;
	xui_message_document_binding_t* pBinding;
	int iRet;
	if ( pData == NULL || pRange == NULL || iNode < 0 || iNode >= pData->iNodeCount ||
	     pData->iSelectionAnchorNode < 0 || pData->iSelectionActiveNode < 0 ) return XUI_ERROR_NOT_FOUND;
	pBinding = pData->arrNodes[iNode].pDocumentBinding;
	if ( pBinding == NULL || !__xuiMessageNodeCanSelect(&pData->arrNodes[iNode]) ) return XUI_ERROR_NOT_FOUND;
	bForward = pData->iSelectionAnchorNode <= pData->iSelectionActiveNode;
	iStart = bForward ? pData->iSelectionAnchorNode : pData->iSelectionActiveNode;
	iEnd = bForward ? pData->iSelectionActiveNode : pData->iSelectionAnchorNode;
	if ( iNode < iStart || iNode > iEnd ) return XUI_ERROR_NOT_FOUND;
	memset(pRange, 0, sizeof(*pRange));
	if ( iNode == iStart &&
	     (bForward ? pData->tSelectionAnchorDocument.iSize : pData->tSelectionActiveDocument.iSize) != 0 )
		pRange->tAnchor = bForward ? pData->tSelectionAnchorDocument : pData->tSelectionActiveDocument;
	else {
		iRet = __xuiMessageDocumentBoundary(pBinding, 0, &pRange->tAnchor);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( iNode == iEnd &&
	     (bForward ? pData->tSelectionActiveDocument.iSize : pData->tSelectionAnchorDocument.iSize) != 0 )
		pRange->tCaret = bForward ? pData->tSelectionActiveDocument : pData->tSelectionAnchorDocument;
	else {
		iRet = __xuiMessageDocumentBoundary(pBinding, 1, &pRange->tCaret);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiMessagePositionCompare(int iNodeA, int iOffsetA, int iNodeB, int iOffsetB)
{
	if ( iNodeA != iNodeB ) return (iNodeA < iNodeB) ? -1 : 1;
	if ( iOffsetA != iOffsetB ) return (iOffsetA < iOffsetB) ? -1 : 1;
	return 0;
}

static int __xuiMessageGetTextSelectionForNode(const xui_message_list_data_t* pData, int iNode, int* pStart, int* pEnd)
{
	int iStartNode;
	int iStartOffset;
	int iEndNode;
	int iEndOffset;
	int iLength;
	if ( pStart != NULL ) *pStart = 0;
	if ( pEnd != NULL ) *pEnd = 0;
	if ( (pData == NULL) || (iNode < 0) || (iNode >= pData->iNodeCount) ||
	     pData->iSelectionAnchorNode < 0 || pData->iSelectionActiveNode < 0 ||
	     __xuiMessagePositionCompare(pData->iSelectionAnchorNode, pData->iSelectionAnchorOffset, pData->iSelectionActiveNode, pData->iSelectionActiveOffset) == 0 ) return 0;
	if ( __xuiMessagePositionCompare(pData->iSelectionAnchorNode, pData->iSelectionAnchorOffset, pData->iSelectionActiveNode, pData->iSelectionActiveOffset) <= 0 ) {
		iStartNode = pData->iSelectionAnchorNode;
		iStartOffset = pData->iSelectionAnchorOffset;
		iEndNode = pData->iSelectionActiveNode;
		iEndOffset = pData->iSelectionActiveOffset;
	} else {
		iStartNode = pData->iSelectionActiveNode;
		iStartOffset = pData->iSelectionActiveOffset;
		iEndNode = pData->iSelectionAnchorNode;
		iEndOffset = pData->iSelectionAnchorOffset;
	}
	if ( iNode < iStartNode || iNode > iEndNode ) return 0;
	iLength = (int)strlen(__xuiMessageText(pData->arrNodes[iNode].sText));
	if ( pStart != NULL ) *pStart = (iNode == iStartNode) ? iStartOffset : 0;
	if ( pEnd != NULL ) *pEnd = (iNode == iEndNode) ? iEndOffset : iLength;
	if ( pStart != NULL && *pStart < 0 ) *pStart = 0;
	if ( pEnd != NULL && *pEnd > iLength ) *pEnd = iLength;
	return pStart != NULL && pEnd != NULL && *pEnd > *pStart;
}

static int __xuiMessageCaretFinish(xui_message_list_data_t* data,int primary,bool retainWaiting)
{
    xerror* first=xrtTakeError();
    if(primary==XUI_OK && first)primary=XUI_ERROR_CALLBACK_FAILED;
    bool consumed=false,called=false;
    int cleanup=xuiInternalTextShapeFreeOutcome(&data->tCaretShape,&consumed,&called);
    bool wait=!called && !consumed && cleanup==XUI_ERROR_BUSY;
    if(called)xuiInternalContextCleanupOutcome(data->pContext,cleanup,&primary,&first);
    else if(!wait) {
        xerror* error=xrtTakeError();
        if(primary==XUI_OK && (cleanup!=XUI_OK || error)){primary=cleanup!=XUI_OK ? cleanup:XUI_ERROR_CALLBACK_FAILED;first=error;}
        else xrtErrorFree(error);
    }
    if(primary==XUI_OK && wait && !retainWaiting)primary=XUI_ERROR_BUSY;
    xrtSetErrorTake(first);return primary;
}
static int __xuiMessageEnsureLineCarets(xui_widget pWidget, xui_message_list_data_t* pData,
	xui_message_node_data_t* pNode, xui_text_layout pLayout, int iLine, const xui_text_line_t* pLine)
{
	xui_text_shape_t* pShape=&pData->tCaretShape;
	xui_message_text_caret_t* pCarets;
	const char* sText;
	const char* sDisplay;
	int iLength = pLine->iTextSize;
	int iBoundary, iCapacity = 1, iCount = 1;
	int iSource = 0, iDisplay = 0, iDisplaySize, iDisplayBoundary = 0;
	int iCluster = 0, iClusterEnd = 0;
	int iRet;
	float fX = 0.0f;
	if ( pNode->iTextCaretCount > 0 && pNode->iTextCaretLine == iLine ) return XUI_OK;
	pNode->iTextCaretCount = 0;
    iRet=__xuiMessageCaretFinish(pData,XUI_OK,false);if(iRet!=XUI_OK)return iRet;
	iRet = xuiInternalTextLayoutGetDisplayLine(pLayout, iLine, &sDisplay, &iDisplaySize);
	if ( iRet != XUI_OK ) return iRet;
	sText = xuiTextLayoutGetText(pLayout) + pLine->iTextOffset;
	iRet = xuiTextShape(xuiWidgetGetContext(pWidget), &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=__xuiMessageFont(pWidget, pData), .sText=sDisplay, .iTextSize=iDisplaySize, .iFlags=XUI_TEXT_SHAPE_DEFAULT}, pShape);
	if ( iRet != XUI_OK ) { return __xuiMessageCaretFinish(pData,iRet,false); }
	/* Layout lines already end at grapheme boundaries. Work on this line only,
	 * including zero-width source boundaries that disappeared from its display. */
	for ( iBoundary = 0; iBoundary < iLength; iCapacity++ ) {
		XUI_MESSAGE_LIST_AUDIT_STEP(CaretSource);
		if ( iCapacity == INT_MAX ) { return __xuiMessageCaretFinish(pData,XUI_ERROR_OUT_OF_MEMORY,false); }
		iBoundary = xuiInternalTextGraphemeNext(sText, iLength, iBoundary);
	}
	if ( (size_t)iCapacity > SIZE_MAX / sizeof(*pCarets) ) { return __xuiMessageCaretFinish(pData,XUI_ERROR_OUT_OF_MEMORY,false); }
	if ( pNode->iTextCaretCapacity < iCapacity ) {
		pCarets = (xui_message_text_caret_t*)xrtRealloc(pNode->arrTextCarets,
			sizeof(*pCarets) * (size_t)iCapacity);
		if ( pCarets == NULL ) { return __xuiMessageCaretFinish(pData,XUI_ERROR_OUT_OF_MEMORY,false); }
		pNode->arrTextCarets = pCarets;
		pNode->iTextCaretCapacity = iCapacity;
	}
	pCarets = pNode->arrTextCarets;
	pCarets[0] = (xui_message_text_caret_t){pLine->iTextOffset, 0.0f};
	for ( iBoundary = 0; iBoundary < iLength; ) {
		uint32 iScalar = 0;
		XUI_MESSAGE_LIST_AUDIT_STEP(CaretSource);
		iBoundary = xuiInternalTextGraphemeNext(sText, iLength, iBoundary);
		/* Display is an ordered source subsequence plus an optional final '-'.
		 * Match whole UTF-8 scalars: removed and retained scalars can share bytes. */
		while ( iSource < iBoundary ) {
			xstrview tView = {sText + iSource, (size_t)(iLength - iSource)};
			size_t iRead = 0;
			XUI_MESSAGE_LIST_AUDIT_STEP(CaretDecode);
			if ( xrtUtf8Decode(tView, &iScalar, &iRead) != XUTF_OK ) iRead = 1;
			if ( iRead <= (size_t)(iDisplaySize - iDisplay) &&
			     memcmp(sText + iSource, sDisplay + iDisplay, iRead) == 0 ) iDisplay += (int)iRead;
			iSource += (int)iRead;
		}
		if ( iSource == iLength && iDisplay < iDisplaySize ) {
			/* The selected hyphen belongs to the original SHY's ending offset. */
			if ( iScalar != 0xADu || pLine->iBreakType != XUI_TEXT_BREAK_WRAP ||
			     iDisplaySize - iDisplay != 1 || sDisplay[iDisplay] != '-' ) {
                return __xuiMessageCaretFinish(pData,XUI_ERROR_INVALID_STATE,false);
			}
			iDisplay++;
		}
		while ( iCluster < pShape->iClusterCount && pShape->pClusters[iCluster].iTextEnd <= iDisplay ) {
			XUI_MESSAGE_LIST_AUDIT_STEP(CaretCluster);
			fX += pShape->pClusters[iCluster].fAdvance;
			iClusterEnd = pShape->pClusters[iCluster++].iTextEnd;
		}
		while ( iDisplayBoundary < iDisplay ) {
			XUI_MESSAGE_LIST_AUDIT_STEP(CaretDisplay);
			iDisplayBoundary = xuiInternalTextGraphemeNext(sDisplay, iDisplaySize, iDisplayBoundary);
		}
		if ( iClusterEnd == iDisplay && iDisplayBoundary == iDisplay )
			pCarets[iCount++] = (xui_message_text_caret_t){pLine->iTextOffset + iBoundary, fX};
	}
    iRet=__xuiMessageCaretFinish(pData,XUI_OK,true);if(iRet!=XUI_OK)return iRet;
	pNode->iTextCaretLine = iLine;
	pNode->iTextCaretCount = iCount;
	return XUI_OK;
}

static float __xuiMessageLineCaretX(const xui_message_node_data_t* pNode, const xui_text_line_t* pLine, int iOffset)
{
	int iLow = 0;
	int iHigh = pNode->iTextCaretCount - 1;
	if ( iOffset <= pLine->iTextOffset ) return 0.0f;
	if ( iOffset >= pLine->iTextOffset + pLine->iTextSize ) return pNode->arrTextCarets[iHigh].fX;
	while ( iLow < iHigh ) {
		int iMid = iLow + (iHigh - iLow) / 2;
		if ( pNode->arrTextCarets[iMid].iOffset < iOffset ) iLow = iMid + 1;
		else iHigh = iMid;
	}
	return pNode->arrTextCarets[iLow].fX;
}

static int __xuiMessageLowerBoundLineY(xui_text_layout pLayout, float fY)
{
	int iLow = 0;
	int iHigh = xuiTextLayoutGetLineCount(pLayout);
	xui_text_line_t tLine;
	while ( iLow < iHigh ) {
		int iMid = iLow + (iHigh - iLow) / 2;
		XUI_MESSAGE_LIST_AUDIT_STEP(HitLine);
		if ( xuiTextLayoutGetLine(pLayout, iMid, &tLine) != XUI_OK ) return iHigh;
		if ( tLine.fY + tLine.fH < fY ) iLow = iMid + 1;
		else iHigh = iMid;
	}
	return iLow;
}

static int __xuiMessageHitTextOffsetLocal(xui_widget pWidget, xui_message_list_data_t* pData,
	int iIndex, float fLocalX, float fLocalY, int* pOffset)
{
	xui_message_node_data_t* pNode;
	xui_text_layout pLayout;
	xui_text_line_t tLine;
	xui_rect_t tText;
	int iLine;
	int iLow;
	int iHigh;
	pNode = &pData->arrNodes[iIndex];
	if ( !__xuiMessageNodeCanSelectText(pNode) ) return 0;
	tText = pNode->tTextRect;
	if ( fLocalX < tText.fX || fLocalX > tText.fX + tText.fW || fLocalY < tText.fY || fLocalY > tText.fY + tText.fH ) return 0;
	pLayout = pNode->pTextLayout;
	iLine = __xuiMessageLowerBoundLineY(pLayout, fLocalY - tText.fY);
	if ( xuiTextLayoutGetLine(pLayout, iLine, &tLine) != XUI_OK || fLocalY < tText.fY + tLine.fY ) return 0;
	if ( __xuiMessageEnsureLineCarets(pWidget, pData, pNode, pLayout, iLine, &tLine) != XUI_OK ) return 0;
	iLow = 0;
	iHigh = pNode->iTextCaretCount - 1;
	while ( iLow < iHigh ) {
		int iMid = iLow + (iHigh - iLow) / 2;
		float fMiddle = (pNode->arrTextCarets[iMid].fX + pNode->arrTextCarets[iMid + 1].fX) * 0.5f;
		XUI_MESSAGE_LIST_AUDIT_STEP(HitCaret);
		if ( fLocalX - tText.fX > fMiddle ) iLow = iMid + 1;
		else iHigh = iMid;
	}
	if ( pOffset != NULL ) *pOffset = pNode->arrTextCarets[iLow].iOffset;
	return 1;
}

static int __xuiMessageHitTextOffset(xui_widget pWidget, xui_message_list_data_t* pData,
	float fX, float fY, int* pNodeIndex, int* pOffset)
{
	if ( pNodeIndex != NULL ) *pNodeIndex = -1;
	if ( pOffset != NULL ) *pOffset = 0;
	int iIndex = __xuiMessageGetIndexAtData(pWidget, pData, fX, fY);
	if ( iIndex < 0 ) return 0;
	xui_rect_t tContent = xuiWidgetGetContentRect(pWidget);
	xui_rect_t tWorld = xuiWidgetGetWorldRect(pWidget);
	if ( !__xuiMessageHitTextOffsetLocal(pWidget, pData, iIndex,
		fX - tWorld.fX - tContent.fX, fY - tWorld.fY - tContent.fY + pData->fScrollY, pOffset) ) return 0;
	if ( pNodeIndex != NULL ) *pNodeIndex = iIndex;
	return 1;
}

static int __xuiMessageResolveSelectionEndpoint(xui_widget pWidget, xui_message_list_data_t* pData,
	float fX, float fY, int iAnchorNode, int* pNodeIndex, int* pOffset,
	xui_doc_position_t* pDocumentPosition)
{
	xui_rect_t tContent, tWorld, tText;
	xui_message_node_data_t* pNode;
	float fLocalX, fLocalY;
	int iCandidate, iBefore, iAfter, i, iCount, bStart;
	if ( pNodeIndex == NULL || pOffset == NULL || pDocumentPosition == NULL ||
	     pWidget == NULL || pData == NULL || iAnchorNode < 0 || iAnchorNode >= pData->iNodeCount ) return 0;
	*pNodeIndex = -1;
	*pOffset = 0;
	memset(pDocumentPosition, 0, sizeof(*pDocumentPosition));
	if ( __xuiMessageLayoutNodes(pWidget, pData) != XUI_OK ) return 0;
	tContent = xuiWidgetGetContentRect(pWidget);
	tWorld = xuiWidgetGetWorldRect(pWidget);
	fLocalX = fX - tWorld.fX - tContent.fX;
	fLocalY = fY - tWorld.fY - tContent.fY + pData->fScrollY;
	i = __xuiMessageLowerBoundY(pData, fLocalY);
	iCount = i > 0 ? pData->arrNodes[i - 1].iSelectablePrefix : 0;
	iBefore = __xuiMessageSelectableByCount(pData, iCount);
	iAfter = __xuiMessageSelectableByCount(pData, iCount + 1);
	iCandidate = -1;
	if ( iAfter >= 0 ) {
		pNode = &pData->arrNodes[iAfter];
		if ( fLocalY >= pNode->tNodeRect.fY &&
		     fLocalY <= pNode->tNodeRect.fY + pNode->tNodeRect.fH ) iCandidate = iAfter;
	}
	if ( iCandidate < 0 ) {
		if ( fLocalY < pData->arrNodes[iAnchorNode].tNodeRect.fY )
			iCandidate = iBefore >= 0 ? iBefore : iAfter;
		else iCandidate = iAfter >= 0 ? iAfter : iBefore;
	}
	if ( iCandidate < 0 ) return 0;
	pNode = &pData->arrNodes[iCandidate];
	tText = pNode->tTextRect;
	bStart = iCandidate < iAnchorNode ||
		(iCandidate == iAnchorNode && (fLocalY < tText.fY ||
		(fLocalY <= tText.fY + tText.fH && fLocalX < tText.fX)));
	*pNodeIndex = iCandidate;
	if ( pNode->pDocumentBinding != NULL ) {
		if ( fLocalY >= tText.fY && fLocalY <= tText.fY + tText.fH &&
		     __xuiMessageHitDocument(pWidget, pData, iCandidate, fX, fY, 1,
		         pDocumentPosition) == XUI_OK ) return 1;
		return __xuiMessageDocumentBoundary(pNode->pDocumentBinding,
			!bStart, pDocumentPosition) == XUI_OK;
	}
	/* Stay on the line when dragging sideways in the anchor body. Outside
	 * other bodies, keep the whole-message behavior of cross-row drags. */
	if ( iCandidate == iAnchorNode )
		fLocalX = __xuiMessageClamp(fLocalX, tText.fX, tText.fX + tText.fW);
	if ( __xuiMessageHitTextOffsetLocal(pWidget, pData, iCandidate, fLocalX, fLocalY, pOffset) ) return 1;
	*pOffset = bStart ? 0 : (int)strlen(__xuiMessageText(pNode->sText));
	return 1;
}

static xui_message_document_binding_t* __xuiMessagePressedDocument(xui_message_list_data_t* pData)
{
	int iNode = pData->iDocumentSelectionNode;
	return pData->bDocumentSelecting && iNode >= 0 && iNode < pData->iNodeCount ?
		pData->arrNodes[iNode].pDocumentBinding : NULL;
}

static int __xuiMessageUpdateSelectionEndpoint(xui_widget pWidget,
	xui_message_list_data_t* pData, float fX, float fY)
{
	xui_doc_position_t tHit;
	xui_message_document_binding_t* pBinding;
	int iNode, iOffset;
	if ( !__xuiMessageResolveSelectionEndpoint(pWidget, pData, fX, fY,
	     pData->iSelectionAnchorNode, &iNode, &iOffset, &tHit) ||
	     (!pData->bSelecting && !pData->bDocumentSelecting) ) return 0;
	if ( iNode == pData->iSelectionActiveNode && iOffset == pData->iSelectionActiveOffset &&
	     tHit.iKind == pData->tSelectionActiveDocument.iKind &&
	     tHit.iNodeId == pData->tSelectionActiveDocument.iNodeId &&
	     tHit.iOffset == pData->tSelectionActiveDocument.iOffset &&
	     tHit.iAffinity == pData->tSelectionActiveDocument.iAffinity ) return 0;
	message_text_change_span before = message_text_changes_begin(pWidget, pData, -1);
	pData->iSelectionActiveNode = iNode;
	pData->iSelectionActiveOffset = iOffset;
	pData->tSelectionActiveDocument = tHit;
	message_text_changes_end(pWidget, pData, before, -1);
	pBinding = __xuiMessagePressedDocument(pData);
	if ( pBinding != NULL ) {
		if ( iNode == pBinding->iIndex ) pBinding->tSelection.tCaret = tHit;
		pBinding->iPressedNode = 0;
	}
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	return 1;
}

static void __xuiMessageSetTextSelection(xui_message_list_data_t* pData, int iAnchorNode, int iAnchorOffset, int iActiveNode, int iActiveOffset)
{
	if ( pData == NULL ) return;
	pData->iSelectionAnchorNode = iAnchorNode;
	pData->iSelectionAnchorOffset = iAnchorOffset;
	pData->iSelectionActiveNode = iActiveNode;
	pData->iSelectionActiveOffset = iActiveOffset;
	memset(&pData->tSelectionAnchorDocument, 0, sizeof(pData->tSelectionAnchorDocument));
	memset(&pData->tSelectionActiveDocument, 0, sizeof(pData->tSelectionActiveDocument));
	memset(&pData->tTableSelection, 0, sizeof(pData->tTableSelection));
	memset(&pData->tTableDragAnchor, 0, sizeof(pData->tTableDragAnchor));
	memset(&pData->tTableDragFocus, 0, sizeof(pData->tTableDragFocus));
	pData->iTableSelectionNode = -1;
	pData->bTableSelecting = 0;
}

static int __xuiMessageSameDocumentPosition(const xui_doc_position_t* pA, const xui_doc_position_t* pB)
{
	return pA->iSize == pB->iSize && pA->iKind == pB->iKind &&
		pA->iDocumentId == pB->iDocumentId && pA->iRevision == pB->iRevision &&
		pA->iNodeId == pB->iNodeId && pA->iOffset == pB->iOffset &&
		pA->iAffinity == pB->iAffinity && pA->iInputGeneration == pB->iInputGeneration;
}

static int __xuiMessageSetBodySelection(xui_widget pWidget, xui_message_list_data_t* pData,
	int iNode, int iAnchor, int iCaret, const xui_doc_range_t* pRange)
{
	int bChanged = pData->iTableSelectionNode >= 0 ||
		pData->iSelectionAnchorNode != iNode || pData->iSelectionActiveNode != iNode ||
		pData->iSelectionAnchorOffset != iAnchor || pData->iSelectionActiveOffset != iCaret;
	if ( pRange != NULL )
		bChanged = bChanged ||
			!__xuiMessageSameDocumentPosition(&pData->tSelectionAnchorDocument, &pRange->tAnchor) ||
			!__xuiMessageSameDocumentPosition(&pData->tSelectionActiveDocument, &pRange->tCaret);
	else
		bChanged = bChanged || pData->tSelectionAnchorDocument.iSize || pData->tSelectionActiveDocument.iSize;
	if ( !bChanged ) return 0;
	message_text_change_span before = message_text_changes_begin(pWidget, pData, -1);
	__xuiMessageSetTextSelection(pData, iNode, iAnchor, iNode, iCaret);
	pData->iDocumentSelectionNode = pRange != NULL ? iNode : -1;
	if ( pRange != NULL ) {
		pData->tSelectionAnchorDocument = pRange->tAnchor;
		pData->tSelectionActiveDocument = pRange->tCaret;
		pData->arrNodes[iNode].pDocumentBinding->tSelection = *pRange;
	}
	message_text_changes_end(pWidget, pData, before, -1);
	return bChanged;
}

static int __xuiMessagePointInRect(xui_rect_t tRect, float fX, float fY)
{
	return fX >= tRect.fX && fX <= tRect.fX + tRect.fW && fY >= tRect.fY && fY <= tRect.fY + tRect.fH;
}

static int __xuiMessageAppendSelectionBytes(char** ppText, int* pLength, int* pCapacity, const char* sText, int iLength)
{
	char* sNew;
	int iRequired;
	int iCapacity;
	if ( ppText == NULL || pLength == NULL || pCapacity == NULL || iLength < 0 ||
	     (iLength > 0 && sText == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( *pLength < 0 || *pLength > INT_MAX - iLength - 1 ) return XUI_DOC_ERROR_LIMIT;
	iRequired = *pLength + iLength + 1;
	if ( iRequired > *pCapacity ) {
		iCapacity = (*pCapacity > 0) ? *pCapacity : 128;
		while ( iCapacity < iRequired )
			iCapacity = iCapacity > INT_MAX / 2 ? iRequired : iCapacity * 2;
		sNew = (char*)xrtMalloc((size_t)iCapacity);
		if ( sNew == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
		if ( *ppText != NULL && *pLength > 0 ) memcpy(sNew, *ppText, (size_t)*pLength);
		if ( *ppText != NULL ) xrtFree(*ppText);
		*ppText = sNew;
		*pCapacity = iCapacity;
	}
	if ( iLength > 0 && sText != NULL ) memcpy(*ppText + *pLength, sText, (size_t)iLength);
	*pLength += iLength;
	(*ppText)[*pLength] = 0;
	return XUI_OK;
}

static int __xuiMessageBuildSelectedText(xui_message_list_data_t* pData, char** ppText)
{
	char* sText;
	const char* sNodeText;
	int iStartNode;
	int iStartOffset;
	int iEndNode;
	int iEndOffset;
	int iLength;
	int iCapacity;
	int i;
	int iNodeStart;
	int iNodeEnd;
	int iRet;
	if ( ppText != NULL ) *ppText = NULL;
	if ( pData == NULL || ppText == NULL ||
	     __xuiMessagePositionCompare(pData->iSelectionAnchorNode, pData->iSelectionAnchorOffset, pData->iSelectionActiveNode, pData->iSelectionActiveOffset) == 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( __xuiMessagePositionCompare(pData->iSelectionAnchorNode, pData->iSelectionAnchorOffset, pData->iSelectionActiveNode, pData->iSelectionActiveOffset) <= 0 ) {
		iStartNode = pData->iSelectionAnchorNode;
		iStartOffset = pData->iSelectionAnchorOffset;
		iEndNode = pData->iSelectionActiveNode;
		iEndOffset = pData->iSelectionActiveOffset;
	} else {
		iStartNode = pData->iSelectionActiveNode;
		iStartOffset = pData->iSelectionActiveOffset;
		iEndNode = pData->iSelectionAnchorNode;
		iEndOffset = pData->iSelectionAnchorOffset;
	}
	if ( iStartNode < 0 || iEndNode >= pData->iNodeCount ) return XUI_ERROR_INVALID_ARGUMENT;
	sText = NULL;
	iLength = 0;
	iCapacity = 0;
	for ( i = iStartNode; i <= iEndNode; i++ ) {
		if ( !__xuiMessageNodeCanSelectText(&pData->arrNodes[i]) ) continue;
		sNodeText = __xuiMessageText(pData->arrNodes[i].sText);
		iNodeStart = (i == iStartNode) ? iStartOffset : 0;
		iNodeEnd = (i == iEndNode) ? iEndOffset : (int)strlen(sNodeText);
		if ( iNodeStart < 0 ) iNodeStart = 0;
		if ( iNodeEnd > (int)strlen(sNodeText) ) iNodeEnd = (int)strlen(sNodeText);
		if ( iNodeEnd < iNodeStart ) iNodeEnd = iNodeStart;
		if ( iLength > 0 ) {
			iRet = __xuiMessageAppendSelectionBytes(&sText, &iLength, &iCapacity, "\n", 1);
			if ( iRet != XUI_OK ) goto failed;
		}
		iRet = __xuiMessageAppendSelectionBytes(&sText, &iLength, &iCapacity, sNodeText + iNodeStart, iNodeEnd - iNodeStart);
		if ( iRet != XUI_OK ) goto failed;
	}
	if ( sText == NULL || iLength == 0 ) {
		if ( sText != NULL ) xrtFree(sText);
		return XUI_ERROR_INVALID_ARGUMENT;
	}
	*ppText = sText;
	return XUI_OK;
failed:
	if ( sText != NULL ) xrtFree(sText);
	return iRet;
}

static int __xuiMessageBuildMixedSelectedText(xui_message_list_data_t* pData, char** ppText)
{
	char* sText = NULL;
	int iLength = 0, iCapacity = 0, iStart, iEnd, i, iRet = XUI_OK;
	if ( ppText != NULL ) *ppText = NULL;
	if ( pData == NULL || ppText == NULL || pData->iSelectionAnchorNode < 0 ||
	     pData->iSelectionActiveNode < 0 || pData->iSelectionAnchorNode >= pData->iNodeCount ||
	     pData->iSelectionActiveNode >= pData->iNodeCount ) return XUI_ERROR_INVALID_ARGUMENT;
	iStart = pData->iSelectionAnchorNode < pData->iSelectionActiveNode ?
		pData->iSelectionAnchorNode : pData->iSelectionActiveNode;
	iEnd = pData->iSelectionAnchorNode > pData->iSelectionActiveNode ?
		pData->iSelectionAnchorNode : pData->iSelectionActiveNode;
	for ( i = iStart; i <= iEnd; i++ ) {
		xui_message_node_data_t* pNode = &pData->arrNodes[i];
		const char* sPart = NULL;
		int iPartLength = 0;
		char* sDocumentText = NULL;
		if ( !__xuiMessageNodeCanSelect(pNode) ) continue;
		if ( pNode->pDocumentBinding != NULL ) {
			xui_document_snapshot pSnapshot = NULL;
			xui_doc_range_t tRange;
			uint64_t iBytes = 0;
			iRet = __xuiMessageDocumentSelectionRange(pData, i, &tRange);
			if ( iRet == XUI_OK ) iRet = xuiDocumentAcquireSnapshot(pNode->pDocumentBinding->pDocument, &pSnapshot);
			if ( iRet == XUI_OK ) iRet = xuiDocumentSnapshotCopyRange(pSnapshot, &tRange,
				&sDocumentText, &iBytes);
			if ( pSnapshot != NULL ) xuiDocumentSnapshotRelease(pSnapshot);
			if ( iRet != XUI_OK ) { xuiDocumentFreeBuffer(sDocumentText); goto failed; }
			if ( iBytes >= INT_MAX ) {
				xuiDocumentFreeBuffer(sDocumentText);
				iRet = XUI_DOC_ERROR_LIMIT;
				goto failed;
			}
			sPart = sDocumentText;
			iPartLength = (int)iBytes;
		} else {
			int iPartStart = 0, iPartEnd;
			sPart = __xuiMessageText(pNode->sText);
			iPartEnd = (int)strlen(sPart);
			if ( i == pData->iSelectionAnchorNode ) iPartStart = pData->iSelectionAnchorOffset;
			if ( i == pData->iSelectionActiveNode ) iPartEnd = pData->iSelectionActiveOffset;
			if ( pData->iSelectionAnchorNode > pData->iSelectionActiveNode ) {
				iPartStart = i == pData->iSelectionActiveNode ? pData->iSelectionActiveOffset : 0;
				iPartEnd = i == pData->iSelectionAnchorNode ? pData->iSelectionAnchorOffset : (int)strlen(sPart);
			}
			if ( iPartStart < 0 ) iPartStart = 0;
			if ( iPartEnd > (int)strlen(sPart) ) iPartEnd = (int)strlen(sPart);
			if ( iPartEnd < iPartStart ) iPartEnd = iPartStart;
			sPart += iPartStart;
			iPartLength = iPartEnd - iPartStart;
		}
		if ( iPartLength > 0 ) {
			if ( iLength > 0 ) iRet = __xuiMessageAppendSelectionBytes(&sText,
				&iLength, &iCapacity, "\n", 1);
			if ( iRet == XUI_OK ) iRet = __xuiMessageAppendSelectionBytes(&sText,
				&iLength, &iCapacity, sPart, iPartLength);
		}
		xuiDocumentFreeBuffer(sDocumentText);
		if ( iRet != XUI_OK ) goto failed;
	}
	if ( iLength == 0 ) { iRet = XUI_ERROR_INVALID_ARGUMENT; goto failed; }
	*ppText = sText;
	return XUI_OK;
failed:
	if ( sText != NULL ) xrtFree(sText);
	return iRet;
}

static void __xuiMessageContextMenuSelect(xui_widget pMenu, int iIndex, int iValue, void* pUser)
{
	xui_widget pWidget = (xui_widget)pUser;
	(void)pMenu;
	(void)iIndex;
	if ( iValue != 1 || __xuiMessageListGetData(pWidget) == NULL ) return;
	(void)xuiSetFocusWidget(xuiWidgetGetContext(pWidget), pWidget);
	(void)xuiMessageListCopySelection(pWidget);
}

static int __xuiMessageOpenContextMenu(xui_widget pWidget, xui_message_list_data_t* pData, float fX, float fY)
{
	xui_menu_item_t tItem;
	if ( pWidget == NULL || pData == NULL || pData->pContextMenu == NULL ) return XUI_ERROR_NOT_INITIALIZED;
	memset(&tItem, 0, sizeof(tItem));
	tItem.sText = xuiTranslate(xuiWidgetGetContext(pWidget), XUI_TR_MESSAGE_COPY);
	tItem.sShortcut = "Ctrl+C";
	tItem.iType = XUI_MENU_ITEM_NORMAL;
	tItem.iState = (xuiMessageListGetSelectedText(pWidget, NULL, 0) > 1) ? XUI_MENU_ITEM_ENABLED : 0u;
	tItem.iValue = 1;
	if ( xuiMenuSetItems(pData->pContextMenu, &tItem, 1) != XUI_OK ) return XUI_ERROR;
	return xuiMenuOpenAt(pData->pContextMenu, pWidget, fX, fY);
}

static int __xuiMessageBeginPointerCapture(xui_widget pWidget,
	xui_message_list_data_t* pData, const xui_event_t* pEvent)
{
	xui_context pContext;
	int iRet;
	if ( !xuiInternalWidgetIsValid(pWidget) || pData == NULL || pEvent == NULL )
		return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	iRet = xuiSetFocusWidget(pContext, pWidget);
	if ( iRet != XUI_OK ) return iRet;
	if ( !__xuiMessageListAlive(pContext, pWidget, pData) )
		return XUI_ERROR_INVALID_STATE;
	return xuiInternalPointerOwnerBegin(pContext, pWidget, pEvent,
		&pData->tPointerOwner);
}

static int __xuiMessageKeyboardSelect(xui_widget pWidget,
	xui_message_list_data_t* pData, int iTarget, const xui_event_t* pEvent)
{
	if ( pData == NULL || iTarget < 0 || iTarget >= pData->iNodeCount )
		return XUI_OK;
	if ( pData->bRendering ) return XUI_ERROR_BUSY;
	xui_context pContext = xuiWidgetGetContext(pWidget);
	xui_widget pFocus = xuiGetFocusWidget(pContext);
	const int iChange = pData->iChangeCount, iSelect = pData->iSelectCount;
	const int iOldSelected = pData->iSelected;
	const int bEnd = pEvent->iKey == XUI_KEY_END;
	/* End must reach the append-follow boundary, not just reveal the last row. */
	int iRet = bEnd ? xuiMessageListScrollToEnd(pWidget) : __xuiMessageLayoutNodes(pWidget, pData);
	if ( !__xuiMessageListAlive(pContext, pWidget, pData) || pData->iChangeCount != iChange ||
	     pData->iSelectCount != iSelect || xuiGetFocusWidget(pContext) != pFocus )
		return XUI_EVENT_DISPATCH_STOP;
	if ( iRet != XUI_OK ) return iRet;
	xui_rect_t tRect = pData->arrNodes[iTarget].tNodeRect;
	iRet = __xuiMessageReveal(pWidget, pData, (xui_doc_rect_t){tRect.fX, tRect.fY, tRect.fW, tRect.fH},
		bEnd ? XUI_MESSAGE_REVEAL_KEYBOARD_END : XUI_MESSAGE_REVEAL_KEYBOARD);
	/* Scrolling an ancestor can replace the rows or supersede this key's selection. */
	if ( !__xuiMessageListAlive(pContext, pWidget, pData) || pData->iChangeCount != iChange ||
	     pData->iSelectCount != iSelect || xuiGetFocusWidget(pContext) != pFocus )
		return XUI_EVENT_DISPATCH_STOP;
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiMessageListSetSelected(pWidget, iTarget);
	if ( iRet != XUI_OK ) return iRet;
	if ( iOldSelected != iTarget )
		(void)__xuiMessageNotify(pWidget, pData, XUI_MESSAGE_EVENT_SELECT, iTarget, pEvent);
	return XUI_EVENT_DISPATCH_STOP;
}

static int __xuiMessageKeyboardPageTarget(xui_widget pWidget,
	xui_message_list_data_t* pData, int iCurrent, int iDirection, int* pTarget)
{
	xui_rect_t tContent;
	xui_rect_t tClip;
	float fPageHeight;
	float fY;
	int iRet;
	int iTarget;
	if ( pTarget == NULL || pData == NULL || iCurrent < 0 ||
	     iCurrent >= pData->iNodeCount || (iDirection != -1 && iDirection != 1) )
		return XUI_ERROR_INVALID_ARGUMENT;
	iRet = __xuiMessageLayoutNodes(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	tContent = xuiWidgetGetContentRect(pWidget);
	tClip = __xuiMessageVisibleContent(pWidget, xuiWidgetGetWorldRect(pWidget), tContent);
	fPageHeight = tClip.fW > 0.0f && tClip.fH > 0.0f ? tClip.fH : tContent.fH;
	fY = pData->arrNodes[iCurrent].tNodeRect.fY +
		(iDirection < 0 ? -fPageHeight : fPageHeight);
	iTarget = __xuiMessageLowerBoundY(pData, fY);
	if ( iTarget >= pData->iNodeCount ) iTarget = pData->iNodeCount - 1;
	if ( iDirection < 0 && iTarget >= iCurrent ) iTarget = iCurrent - 1;
	if ( iDirection > 0 && iTarget <= iCurrent ) iTarget = iCurrent + 1;
	if ( iTarget < 0 ) iTarget = 0;
	if ( iTarget >= pData->iNodeCount ) iTarget = pData->iNodeCount - 1;
	*pTarget = iTarget;
	return XUI_OK;
}

static int __xuiMessageKeyboardEvent(xui_widget pWidget,
	xui_message_list_data_t* pData, const xui_event_t* pEvent)
{
	int iCurrent;
	int iTarget;
	int iRet;
	if ( pData == NULL || pEvent == NULL ||
	     pEvent->iPhase == XUI_EVENT_PHASE_BUBBLE ||
	     !xuiWidgetGetEffectiveEnabled(pWidget) ) return XUI_OK;
	if ( (pEvent->iModifiers & (XUI_MOD_CTRL | XUI_MOD_ALT | XUI_MOD_SUPER)) != 0 ) return XUI_OK;
	if ( pData->iNodeCount <= 0 ) return XUI_OK;
	iCurrent = pData->iSelected >= 0 && pData->iSelected < pData->iNodeCount ?
		pData->iSelected : -1;
	switch ( pEvent->iKey ) {
	case XUI_KEY_UP:
		iTarget = iCurrent < 0 ? pData->iNodeCount - 1 : iCurrent - 1;
		break;
	case XUI_KEY_DOWN:
		iTarget = iCurrent < 0 ? 0 : iCurrent + 1;
		break;
	case XUI_KEY_HOME:
		iTarget = 0;
		break;
	case XUI_KEY_END:
		iTarget = pData->iNodeCount - 1;
		break;
	case XUI_KEY_PAGE_UP:
		if ( iCurrent < 0 ) iTarget = 0;
		else {
			iRet = __xuiMessageKeyboardPageTarget(pWidget, pData,
				iCurrent, -1, &iTarget);
			if ( iRet != XUI_OK ) return iRet;
		}
		break;
	case XUI_KEY_PAGE_DOWN:
		if ( iCurrent < 0 ) iTarget = pData->iNodeCount - 1;
		else {
			iRet = __xuiMessageKeyboardPageTarget(pWidget, pData,
				iCurrent, 1, &iTarget);
			if ( iRet != XUI_OK ) return iRet;
		}
		break;
	case XUI_KEY_ENTER:
		if ( iCurrent < 0 ) return XUI_OK;
		pData->iClickCount++;
		(void)__xuiMessageNotify(pWidget, pData,
			XUI_MESSAGE_EVENT_CLICK, iCurrent, pEvent);
		return XUI_EVENT_DISPATCH_STOP;
	default:
		return XUI_OK;
	}
	if ( iTarget < 0 ) iTarget = 0;
	if ( iTarget >= pData->iNodeCount ) iTarget = pData->iNodeCount - 1;
	return __xuiMessageKeyboardSelect(pWidget, pData, iTarget, pEvent);
}

static int __xuiMessageEvent(xui_widget pWidget, const xui_event_t* pEvent, void* pUser)
{
	xui_message_list_data_t* pData;
	xui_message_node_data_t* pNode;
	xui_message_document_binding_t* pBinding;
	xui_doc_position_t tDocumentHit;
	xui_doc_position_t tDocumentAnchor;
	xui_context pContext;
	xui_rect_t tContent;
	xui_rect_t tHeader;
	xui_rect_t tWorld;
	float fMaxScroll;
	float fOldScroll;
	int iIndex;
	int iTextNode;
	int iTextOffset;
	int bChanged;
	(void)pUser;
	pData = __xuiMessageListGetData(pWidget);
	if ( (pData == NULL) || (pEvent == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	if ( pData->tPointerOwner.bActive &&
	     (pEvent->iType == XUI_EVENT_POINTER_MOVE ||
	      pEvent->iType == XUI_EVENT_POINTER_LEAVE ||
	      pEvent->iType == XUI_EVENT_POINTER_DOWN ||
	      pEvent->iType == XUI_EVENT_POINTER_UP ||
	      pEvent->iType == XUI_EVENT_POINTER_CLICK ||
	      pEvent->iType == XUI_EVENT_POINTER_DOUBLE_CLICK ||
	      (pEvent->iType == XUI_EVENT_CONTEXT_MENU && pEvent->iKey != XUI_KEY_CONTEXT_MENU)) &&
	     !xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) ) {
		return XUI_OK;
	}
	if ( pEvent->iType == XUI_EVENT_CONTEXT_MENU && pEvent->iKey == XUI_KEY_CONTEXT_MENU ) {
		int iRet = __xuiMessageLayoutNodes(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
	}
	if ( pEvent->iType == XUI_EVENT_POINTER_MOVE ) {
		if ( pData->bRendering ) return XUI_OK;
		if ( pData->tPointerOwner.bActive &&
		     (pEvent->iButtons & XUI_POINTER_BUTTON_LEFT) == 0 ) {
			int iRet = __xuiMessageCancelPointer(pWidget, pData);
			return iRet == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
		}
		iIndex = __xuiMessageGetIndexAtData(pWidget, pData, pEvent->fX, pEvent->fY);
		bChanged = 0;
		if ( iIndex != pData->iHover ) {
			pData->iHover = iIndex;
			if ( !__xuiMessageNotify(pWidget, pData, XUI_MESSAGE_EVENT_HOVER, iIndex, pEvent) )
				return XUI_EVENT_DISPATCH_STOP;
			bChanged = 1;
		}
		if ( pData->bTableSelecting ) {
			int iRet = __xuiMessageUpdateTableDrag(pWidget, pData,
				pEvent->fX, pEvent->fY);
			if ( iRet != XUI_OK ) return iRet;
			if ( bChanged ) (void)xuiWidgetInvalidate(pWidget,
				XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pData->bSelecting || __xuiMessagePressedDocument(pData) != NULL ) {
			tContent = xuiWidgetGetContentRect(pWidget);
			tWorld = xuiWidgetGetWorldRect(pWidget);
			fMaxScroll = __xuiMessageMax(0.0f, pData->fContentHeight - tContent.fH);
			fOldScroll = pData->fScrollY;
			if ( pEvent->fY < tWorld.fY + tContent.fY + 12.0f ) pData->fScrollY -= pData->tMetrics.fWheelStep * 0.35f;
			else if ( pEvent->fY > tWorld.fY + tContent.fY + tContent.fH - 12.0f ) pData->fScrollY += pData->tMetrics.fWheelStep * 0.35f;
			pData->fScrollY = __xuiMessageClamp(pData->fScrollY, 0.0f, fMaxScroll);
			if ( pData->fScrollY != fOldScroll ) bChanged = 1;
			if ( __xuiMessageUpdateSelectionEndpoint(pWidget, pData, pEvent->fX, pEvent->fY) )
				bChanged = 1;
		}
		if ( bChanged ) return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		if ( pData->bDocumentSelecting ) return XUI_EVENT_DISPATCH_STOP;
	} else if ( pEvent->iType == XUI_EVENT_POINTER_LEAVE ) {
		if ( pData->iHover != -1 && !pData->bSelecting ) {
			pData->iHover = -1;
			if ( !__xuiMessageNotify(pWidget, pData, XUI_MESSAGE_EVENT_HOVER, -1, pEvent) )
				return XUI_EVENT_DISPATCH_STOP;
			return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		}
	} else if ( pEvent->iType == XUI_EVENT_POINTER_DOWN ) {
		if ( pData->tPointerOwner.bActive ) return XUI_EVENT_DISPATCH_STOP;
		pData->iPressedTaskNode = 0;
		iIndex = __xuiMessageGetIndexAtData(pWidget, pData, pEvent->fX, pEvent->fY);
		if ( iIndex >= 0 ) {
			xui_message_node_data_t* arrNodesBefore = pData->arrNodes;
			int iChangeBefore = pData->iChangeCount;
			int iOldSelected = pData->iSelected;
			pData->iSelected = iIndex;
			pData->iSelectCount++;
			__xuiMessageQueueRowSelection(pWidget, pData, iOldSelected);
			if ( !__xuiMessageNotify(pWidget, pData, XUI_MESSAGE_EVENT_SELECT, iIndex, pEvent) )
				return XUI_EVENT_DISPATCH_STOP;
			if ( pData->arrNodes != arrNodesBefore || pData->iChangeCount != iChangeBefore ||
			     iIndex >= pData->iNodeCount ) return XUI_EVENT_DISPATCH_STOP;
			pNode = &pData->arrNodes[iIndex];
			tContent = xuiWidgetGetContentRect(pWidget);
			tWorld = xuiWidgetGetWorldRect(pWidget);
			tHeader = pNode->tHeaderRect;
			if ( pEvent->iButton == XUI_POINTER_BUTTON_LEFT &&
			     pNode->iType == XUI_MESSAGE_NODE_AUXILIARY &&
			     (pNode->iFlags & XUI_MESSAGE_NODE_FLAG_COLLAPSIBLE) != 0 &&
			     __xuiMessagePointInRect(tHeader,
			         pEvent->fX - tWorld.fX - tContent.fX,
			         pEvent->fY - tWorld.fY - tContent.fY + pData->fScrollY) ) {
				message_text_change_span before = message_text_changes_begin(pWidget, pData, iIndex);
				__xuiMessageRevokeBodyText(pNode);
				pNode->iFlags ^= XUI_MESSAGE_NODE_FLAG_COLLAPSED;
				message_text_changes_end(pWidget, pData, before, iIndex);
				__xuiMessageDirtyNode(pData, iIndex);
				arrNodesBefore = pData->arrNodes;
				iChangeBefore = pData->iChangeCount;
				if ( !__xuiMessageNotify(pWidget, pData, XUI_MESSAGE_EVENT_TOGGLE, iIndex, pEvent) )
					return XUI_EVENT_DISPATCH_STOP;
				if ( pData->arrNodes != arrNodesBefore || pData->iChangeCount != iChangeBefore ||
				     iIndex >= pData->iNodeCount ) return XUI_EVENT_DISPATCH_STOP;
				{
					int iRet = __xuiMessageInvalidate(pWidget, pData);
				if ( iRet == XUI_OK ) __xuiMessageAccessibleFoldChanged(pWidget, pNode);
					return iRet;
				}
			}
			if ( pEvent->iButton == XUI_POINTER_BUTTON_LEFT &&
			     pNode->pDocumentBinding != NULL &&
			     pNode->pDocumentBinding->tDesc.onTaskToggle != NULL ) {
				xui_doc_node_id iTask = 0;
				if ( __xuiMessageHitDocumentTaskMarker(pWidget, pData, iIndex,
				     pEvent->fX, pEvent->fY, &iTask) == XUI_OK ) {
					int iRet;
					pData->iPressedTaskNode = iTask;
					pData->iPressedTaskMessage = iIndex;
					iRet = __xuiMessageBeginPointerCapture(pWidget, pData, pEvent);
					if ( iRet != XUI_OK ) {
						pData->iPressedTaskNode = 0;
						return iRet;
					}
					return XUI_EVENT_DISPATCH_STOP;
				}
			}
			if ( pEvent->iButton == XUI_POINTER_BUTTON_LEFT &&
			     (pEvent->iModifiers & XUI_MOD_ALT) && pNode->pDocumentBinding != NULL ) {
				xui_doc_cell_hit_t tCell = {0};
				tCell.iSize = sizeof(tCell);
				if ( __xuiMessageHitDocumentCell(pWidget, pData, iIndex,
				     pEvent->fX, pEvent->fY, &tCell) == XUI_OK ) {
					xui_doc_table_selection_t tRange =
						__xuiMessageTableRangeFromCells(&tCell, &tCell);
					int iRet = __xuiMessageSetDocumentTableSelectionAt(pWidget,
						pData, iIndex, &tRange, 1);
					if ( iRet != XUI_OK ) return iRet;
					pData->tTableDragAnchor = tCell;
					pData->tTableDragFocus = tCell;
					pData->bTableSelecting = 1;
					iRet = __xuiMessageBeginPointerCapture(pWidget, pData, pEvent);
					if ( iRet != XUI_OK ) {
						pData->bTableSelecting = 0;
						return iRet;
					}
					return XUI_EVENT_DISPATCH_STOP;
				}
			}
			if ( pEvent->iButton == XUI_POINTER_BUTTON_LEFT && pNode->pDocumentBinding != NULL &&
			     __xuiMessageHitDocument(pWidget, pData, iIndex, pEvent->fX, pEvent->fY, 0, &tDocumentHit) == XUI_OK ) {
				pBinding = pNode->pDocumentBinding;
				tDocumentAnchor = (pEvent->iModifiers & XUI_MOD_SHIFT) != 0 &&
					pData->iSelectionAnchorNode == iIndex &&
					pData->tSelectionAnchorDocument.iSize != 0 ?
					pData->tSelectionAnchorDocument : tDocumentHit;
				xui_doc_range_t tRange = {tDocumentAnchor, tDocumentHit};
				if ( __xuiMessageSetBodySelection(pWidget, pData, iIndex, 0, 0, &tRange) )
					xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
				pBinding->iPressedNode = (pEvent->iModifiers & XUI_MOD_SHIFT) == 0 ?
					tDocumentHit.iNodeId : 0;
				pData->bDocumentSelecting = 1;
				{
					int iRet = __xuiMessageBeginPointerCapture(pWidget, pData, pEvent);
					if ( iRet != XUI_OK ) {
						pData->bDocumentSelecting = 0;
						pBinding->iPressedNode = 0;
						return iRet;
					}
				}
				(void)xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
				return XUI_EVENT_DISPATCH_STOP;
			}
			if ( pEvent->iButton == XUI_POINTER_BUTTON_LEFT && __xuiMessageHitTextOffset(pWidget, pData, pEvent->fX, pEvent->fY, &iTextNode, &iTextOffset) ) {
				int iRet;
				bChanged = __xuiMessageSetBodySelection(pWidget, pData, iTextNode, iTextOffset, iTextOffset, NULL);
				if ( bChanged ) xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
				pData->bSelecting = 1;
				iRet = __xuiMessageBeginPointerCapture(pWidget, pData, pEvent);
				if ( iRet != XUI_OK ) {
					pData->bSelecting = 0;
					return iRet;
				}
				if ( bChanged || iOldSelected != iIndex )
					(void)xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
				return XUI_EVENT_DISPATCH_STOP;
			}
			return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		}
	} else if ( pEvent->iType == XUI_EVENT_POINTER_CAPTURE_LOST ) {
		int iRet;
		if ( !xuiInternalPointerOwnerCaptureLost(&pData->tPointerOwner, pEvent) )
			return XUI_OK;
		__xuiMessageClearPointerState(pData);
		iRet = xuiWidgetInvalidate(pWidget,
			XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		return iRet == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
	} else if ( pEvent->iType == XUI_EVENT_POINTER_UP ) {
		if ( pEvent->iButton != XUI_POINTER_BUTTON_LEFT ||
		     !xuiInternalPointerOwnerMatches(&pData->tPointerOwner, pEvent) )
			return XUI_OK;
		if ( pData->iPressedTaskNode != 0 ) {
			xui_doc_node_id iPressed = pData->iPressedTaskNode;
			int iMessage = pData->iPressedTaskMessage;
			int iRet = __xuiMessageCancelPointer(pWidget, pData);
			if ( iRet != XUI_OK ) return iRet;
			if ( iMessage >= 0 && iMessage < pData->iNodeCount ) {
				xui_doc_node_id iReleased = 0;
				pBinding = pData->arrNodes[iMessage].pDocumentBinding;
				if ( pBinding != NULL && pBinding->tDesc.onTaskToggle != NULL &&
				     __xuiMessageHitDocumentTaskMarker(pWidget, pData, iMessage,
				         pEvent->fX, pEvent->fY, &iReleased) == XUI_OK &&
				     iReleased == iPressed ) {
					xui_document_snapshot pSnapshot = NULL;
					if ( xuiDocumentAcquireSnapshot(pBinding->pDocument, &pSnapshot) == XUI_OK ) {
						doc_node* pTask = doc_index_get(pSnapshot->state->index, iPressed);
						if ( pTask != NULL && pTask->kind == XUI_DOC_LIST_ITEM &&
						     (pTask->attrs->iFlags & XUI_DOC_TASK) ) {
                            int checked=(pTask->attrs->iFlags & XUI_DOC_CHECKED)==0;
                            int notified=__xuiMessageBindingToggle(pBinding,iPressed,checked);
                            xuiDocumentSnapshotRelease(pSnapshot);
                            if(notified!=XUI_OK)return notified;
							return XUI_EVENT_DISPATCH_STOP;
						}
						xuiDocumentSnapshotRelease(pSnapshot);
					}
				}
			}
			return XUI_EVENT_DISPATCH_STOP;
		}
		if ( pData->bTableSelecting ) {
			int iRet = __xuiMessageUpdateTableDrag(pWidget, pData,
				pEvent->fX, pEvent->fY);
			int iReleaseRet = __xuiMessageCancelPointer(pWidget, pData);
			if ( iRet == XUI_OK ) iRet = iReleaseRet;
			return iRet == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
		}
		/* The release may be the only input at this point. Unlike move it
		 * commits the endpoint without stepping edge scrolling. */
		bChanged = (pData->bSelecting || __xuiMessagePressedDocument(pData) != NULL) &&
			__xuiMessageUpdateSelectionEndpoint(pWidget, pData, pEvent->fX, pEvent->fY);
		pBinding = __xuiMessagePressedDocument(pData);
		int iDocumentIndex = pBinding != NULL ? pBinding->iIndex : -1;
		xui_doc_node_id iPressedNode = pBinding != NULL ? pBinding->iPressedNode : 0;
		{
			int iRet = __xuiMessageCancelPointer(pWidget, pData);
			if ( iRet != XUI_OK ) return iRet;
			if ( bChanged ) {
				iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
				return iRet == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
			}
		}
		if ( iPressedNode != 0 && iDocumentIndex >= 0 &&
		     iDocumentIndex < pData->iNodeCount &&
		     (pBinding = pData->arrNodes[iDocumentIndex].pDocumentBinding) != NULL &&
		     (pBinding->onActivateOwned || pBinding->tDesc.onActivate) &&
		     __xuiMessageHitDocument(pWidget, pData, iDocumentIndex,
		         pEvent->fX, pEvent->fY, 0, &tDocumentHit) == XUI_OK &&
		     tDocumentHit.iNodeId == iPressedNode ) {
			xui_document_snapshot pSnapshot = NULL;
			xui_doc_node_info_t tInfo = {0};
			tInfo.iSize = sizeof(tInfo);
			if ( xuiDocumentAcquireSnapshot(pBinding->pDocument, &pSnapshot) == XUI_OK ) {
				int iRet = XUI_OK;
				if ( xuiDocumentSnapshotGetNode(pSnapshot, tDocumentHit.iNodeId, &tInfo) == XUI_OK &&
				     __xuiMessageDocumentNodeActivatable(&tInfo) )
					iRet = __xuiMessageBindingActivate(pBinding, pSnapshot, tDocumentHit.iNodeId);
				xuiDocumentSnapshotRelease(pSnapshot);
				if ( iRet != XUI_OK ) return iRet;
			}
		}
		return XUI_EVENT_DISPATCH_STOP;
	} else if ( pEvent->iType == XUI_EVENT_POINTER_CLICK || pEvent->iType == XUI_EVENT_POINTER_DOUBLE_CLICK ) {
		iIndex = __xuiMessageGetIndexAtData(pWidget, pData, pEvent->fX, pEvent->fY);
		if ( iIndex >= 0 ) {
			pData->iClickCount++;
			if ( !__xuiMessageNotify(pWidget, pData,
				pEvent->iType == XUI_EVENT_POINTER_CLICK ? XUI_MESSAGE_EVENT_CLICK : XUI_MESSAGE_EVENT_DOUBLE_CLICK,
				iIndex, pEvent) ) return XUI_EVENT_DISPATCH_STOP;
		}
	} else if ( pEvent->iType == XUI_EVENT_CONTEXT_MENU ) {
		float fMenuX = pEvent->fX;
		float fMenuY = pEvent->fY;
		int iRet = __xuiMessageCancelPointer(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		if ( !__xuiMessageListAlive(pContext, pWidget, pData) )
			return XUI_EVENT_DISPATCH_STOP;
		if ( pEvent->iKey == XUI_KEY_CONTEXT_MENU ) {
			tWorld = xuiWidgetGetWorldRect(pWidget);
			tContent = xuiWidgetGetContentRect(pWidget);
			iIndex = pData->iSelected;
			if ( iIndex >= 0 && iIndex < pData->iNodeCount ) {
				xui_rect_t tNode = pData->arrNodes[iIndex].tNodeRect;
				fMenuX = tWorld.fX + tContent.fX + tNode.fX;
				fMenuY = tWorld.fY + tContent.fY + tNode.fY - pData->fScrollY + tNode.fH;
			} else {
				fMenuX = tWorld.fX + tContent.fX;
				fMenuY = tWorld.fY + tContent.fY;
			}
		} else {
			iIndex = __xuiMessageGetIndexAtData(pWidget, pData, pEvent->fX, pEvent->fY);
		}
		if ( iIndex >= 0 ) {
			int iOldSelected = pData->iSelected;
			pNode = &pData->arrNodes[iIndex];
			pData->iSelected = iIndex;
			__xuiMessageQueueRowSelection(pWidget, pData, iOldSelected);
			if ( __xuiMessageNodeCanSelectText(pNode) && __xuiMessagePositionCompare(pData->iSelectionAnchorNode, pData->iSelectionAnchorOffset, pData->iSelectionActiveNode, pData->iSelectionActiveOffset) == 0 ) {
				if ( __xuiMessageSetBodySelection(pWidget, pData, iIndex, 0, pNode->iTextLength, NULL) )
					xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
			}
			if ( !__xuiMessageNotify(pWidget, pData, XUI_MESSAGE_EVENT_CONTEXT_MENU, iIndex, pEvent) )
				return XUI_EVENT_DISPATCH_STOP;
			(void)__xuiMessageOpenContextMenu(pWidget, pData, fMenuX, fMenuY);
			return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
		}
		if ( !__xuiMessageNotify(pWidget, pData, XUI_MESSAGE_EVENT_CONTEXT_MENU, -1, pEvent) )
			return XUI_EVENT_DISPATCH_STOP;
		(void)__xuiMessageOpenContextMenu(pWidget, pData, fMenuX, fMenuY);
		return XUI_EVENT_DISPATCH_STOP;
	} else if ( pEvent->iType == XUI_EVENT_POINTER_WHEEL ) {
		int iRet;
		if ( pEvent->iPhase == XUI_EVENT_PHASE_CAPTURE || pData->bRendering ||
		     !xuiWidgetGetEffectiveEnabled(pWidget) || !isfinite(pEvent->fWheelY) ||
		     pEvent->fWheelY == 0.0f ) return XUI_OK;
		tWorld = xuiWidgetGetWorldRect(pWidget);
		if ( !__xuiMessageContainsVisiblePoint(pWidget, tWorld, xuiWidgetGetContentRect(pWidget),
		     pEvent->fX, pEvent->fY) ) return XUI_OK;
		iRet = __xuiMessageLayoutNodes(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
		tContent = xuiWidgetGetContentRect(pWidget);
		fMaxScroll = __xuiMessageMax(0.0f, pData->fContentHeight - tContent.fH);
		fOldScroll = pData->fScrollY;
		pData->fScrollY = __xuiMessageClamp(pData->fScrollY - pEvent->fWheelY * pData->tMetrics.fWheelStep, 0.0f, fMaxScroll);
		if ( pData->fScrollY != fOldScroll ) {
			xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
			iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
			if ( iRet != XUI_OK ) return iRet;
			(void)__xuiMessageNotify(pWidget, pData, XUI_MESSAGE_EVENT_SCROLL, -1, pEvent);
			return XUI_EVENT_DISPATCH_STOP;
		}
	} else if ( pEvent->iType == XUI_EVENT_BOUNDS_CHANGED ) {
		return __xuiMessageInvalidate(pWidget, pData);
	} else if ( pEvent->iType == XUI_EVENT_ENABLED_CHANGED ||
	            pEvent->iType == XUI_EVENT_VISIBLE_CHANGED ) {
		if ( !xuiWidgetGetEffectiveEnabled(pWidget) ||
		     !xuiWidgetGetEffectiveVisible(pWidget) ) {
			int iRet = __xuiMessageCancelPointer(pWidget, pData);
			if ( iRet != XUI_OK ) return iRet;
			if ( !__xuiMessageListAlive(pContext, pWidget, pData) ) return XUI_OK;
			pData->iHover = -1;
		}
		return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	} else if ( pEvent->iType == XUI_EVENT_KEY_DOWN ) {
		if ( pEvent->iPhase == XUI_EVENT_PHASE_BUBBLE || !xuiWidgetGetEffectiveEnabled(pWidget) ) return XUI_OK;
		if ( pEvent->iModifiers == (XUI_MOD_ALT | XUI_MOD_SHIFT) &&
		     (pEvent->iKey == XUI_KEY_LEFT || pEvent->iKey == XUI_KEY_RIGHT ||
		      pEvent->iKey == XUI_KEY_UP || pEvent->iKey == XUI_KEY_DOWN) ) {
			int iRet = __xuiMessageExtendTableSelection(pWidget, pData, pEvent->iKey);
			return iRet == XUI_ERROR_NOT_FOUND ? XUI_OK :
				iRet == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
		}
		if ( pEvent->iKey == XUI_KEY_ESCAPE && pEvent->iModifiers == 0 && pData->tTableSelection.iTableId != 0 ) {
			int iRet = __xuiMessageSetDocumentTableSelectionAt(pWidget, pData,
				pData->iTableSelectionNode, NULL, 0);
			return iRet == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : iRet;
		}
		if ( pEvent->iModifiers == XUI_MOD_CTRL && (pEvent->iKey == 'c' || pEvent->iKey == 'C') ) {
			return xuiMessageListCopySelection(pWidget) == XUI_OK ? (int)XUI_EVENT_DISPATCH_STOP : XUI_OK;
		}
		return __xuiMessageKeyboardEvent(pWidget, pData, pEvent);
	}
	return XUI_OK;
}

static int __xuiMessageInitEvents(xui_widget pWidget)
{
	int iRet;
	iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_MOVE, __xuiMessageEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_LEAVE, __xuiMessageEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_DOWN, __xuiMessageEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_UP, __xuiMessageEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_CLICK, __xuiMessageEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_DOUBLE_CLICK, __xuiMessageEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_CONTEXT_MENU, __xuiMessageEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_CAPTURE_LOST, __xuiMessageEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_POINTER_WHEEL, __xuiMessageEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_KEY_DOWN, __xuiMessageEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_BOUNDS_CHANGED, __xuiMessageEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_ENABLED_CHANGED, __xuiMessageEvent, NULL);
	if ( iRet == XUI_OK ) iRet = xuiWidgetSetEventHandler(pWidget, XUI_EVENT_VISIBLE_CHANGED, __xuiMessageEvent, NULL);
	return iRet;
}

static int __xuiMessageContentMeasureImpl(xui_widget pWidget, xui_vec2_t tConstraint, xui_vec2_t* pSize, void* pUser)
{
	(void)pUser;
	(void)tConstraint;
	if ( (pWidget == NULL) || (pSize == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( __xuiMessageListGetData(pWidget) == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pSize->fX = XUI_MESSAGE_LIST_DEFAULT_WIDTH;
	pSize->fY = XUI_MESSAGE_LIST_DEFAULT_HEIGHT;
	return XUI_OK;
}
static int __xuiMessageContentMeasure(xui_widget widget,xui_vec2_t constraint,xui_vec2_t* size,void* user)
{
    xui_message_list_data_t* data=__xuiMessageListGetData(widget);if(!data)return XUI_ERROR_INVALID_ARGUMENT;
    if(data->iCacheActivity)return XUI_ERROR_BUSY;
    xui_call_scope_t scope={0};int status=xuiCallScopeBegin(widget->pContext,&scope);if(status!=XUI_OK)return status;
    data->iCacheActivity=2;status=__xuiMessageContentMeasureImpl(widget,constraint,size,user);data->iCacheActivity=0;
    xerror* error=xrtTakeError();return xuiInternalCallScopeEndRestored(&scope,status,error);
}


static int __xuiMessageDrawWrappedText(xui_widget pWidget, xui_message_list_data_t* pData, xui_proxy pProxy, xui_draw_context pDraw, xui_text_layout pLayout, int iNodeIndex, xui_rect_t tRect, uint32_t iColor, int bCenter, uint32_t iSelectionColor)
{
	xui_text_line_t tLine;
	xui_font pFont;
	xui_rect_t tContent;
	xui_rect_t tLineRect;
	xui_rect_t tSelectionRect;
	const char* sDisplay;
	int iDisplaySize;
	float fStart;
	float fEnd;
	int iStart;
	int iEnd;
	int iLine;
	int iRet;
	if ( pWidget == NULL || pData == NULL || pProxy == NULL || pDraw == NULL || tRect.fW <= 0.0f || tRect.fH <= 0.0f ) return XUI_OK;
	pFont = __xuiMessageFont(pWidget, pData);
	/* Headless callers may intentionally omit a font; preserve the old no-op rendering behavior. */
	if ( pFont == NULL ) return XUI_OK;
	/* The bubble shrinks after measurement; paint and hit must retain that wrap. */
	if ( pLayout == NULL ) return XUI_ERROR_NOT_INITIALIZED;
	tContent = xuiWidgetGetContentRect(pWidget);
	for ( iLine = __xuiMessageLowerBoundLineY(pLayout, tContent.fY - tRect.fY);
	      iLine < xuiTextLayoutGetLineCount(pLayout); iLine++ ) {
		XUI_MESSAGE_LIST_AUDIT_STEP(RenderLine);
		memset(&tLine, 0, sizeof(tLine));
		tLine.iSize = sizeof(tLine);
		if ( xuiTextLayoutGetLine(pLayout, iLine, &tLine) != XUI_OK ) return XUI_ERROR_INVALID_STATE;
		if ( tRect.fY + tLine.fY > tContent.fY + tContent.fH ) break;
		if ( tLine.iTextSize <= 0 ) continue;
		tLineRect = xuiInternalRectFromFloatNearest(
			tRect.fX + (bCenter ? __xuiMessageMax(0.0f,
				(tRect.fW - tLine.fW) * 0.5f) : 0.0f),
			tRect.fY + tLine.fY, bCenter ? tLine.fW : tRect.fW, tLine.fH);
		if ( iNodeIndex >= 0 && __xuiMessageGetTextSelectionForNode(pData, iNodeIndex, &iStart, &iEnd) ) {
			iStart = (iStart > tLine.iTextOffset) ? iStart : tLine.iTextOffset;
			iEnd = (iEnd < tLine.iTextOffset + tLine.iTextSize) ? iEnd : tLine.iTextOffset + tLine.iTextSize;
			if ( iEnd > iStart ) {
				xui_message_node_data_t* pNode = &pData->arrNodes[iNodeIndex];
				iRet = __xuiMessageEnsureLineCarets(pWidget, pData, pNode, pLayout, iLine, &tLine);
				if ( iRet != XUI_OK ) return iRet;
				fStart = __xuiMessageLineCaretX(pNode, &tLine, iStart);
				fEnd = __xuiMessageLineCaretX(pNode, &tLine, iEnd);
				tSelectionRect = xuiInternalRectFromFloatNearest(
					tLineRect.fX + fStart, tLineRect.fY,
					fEnd - fStart, tLineRect.fH);
				if ( fEnd > fStart ) (void)__xuiMessageDrawFill(pProxy, pDraw, tSelectionRect, iSelectionColor);
			}
		}
		iRet = xuiInternalTextLayoutGetDisplayLine(pLayout, iLine, &sDisplay, &iDisplaySize);
		if ( iRet != XUI_OK ) return iRet;
		iRet = __xuiMessageDrawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=sDisplay, .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_TOP | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tLineRect, iColor, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_TOP | XUI_TEXT_CLIP);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiMessageHitDocument(xui_widget pWidget, xui_message_list_data_t* pData,
	int iIndex, double fWorldX, double fWorldY, int bClamp, xui_doc_position_t* pPosition)
{
	xui_message_node_data_t* pNode;
	xui_rect_t tWorld;
	xui_rect_t tContent;
	xui_rect_t tText;
	double fX, fY;
	int iRet;
	if ( pData == NULL || pPosition == NULL || iIndex < 0 || iIndex >= pData->iNodeCount ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = __xuiMessageLayoutNodes(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	pNode = &pData->arrNodes[iIndex];
	if ( pNode->pDocumentBinding == NULL || !__xuiMessageNodeCanSelect(pNode) )
		return XUI_ERROR_NOT_FOUND;
	tWorld = xuiWidgetGetWorldRect(pWidget);
	tContent = xuiWidgetGetContentRect(pWidget);
	tText = pNode->tTextRect;
	fX = fWorldX - tWorld.fX - tContent.fX - tText.fX;
	fY = fWorldY - tWorld.fY - tContent.fY - tText.fY + pData->fScrollY;
	if ( !bClamp && (fX < 0 || fY < 0 || fX >= tText.fW || fY >= tText.fH ||
	     !__xuiMessageContainsVisiblePoint(pWidget, tWorld, tContent, fWorldX, fWorldY)) )
		return XUI_ERROR_NOT_FOUND;
	if ( bClamp ) {
		fX = __xuiMessageClamp((float)fX, 0.0f, __xuiMessageMax(0.0f, tText.fW - 1.0f));
		fY = __xuiMessageClamp((float)fY, 0.0f, __xuiMessageMax(0.0f, tText.fH - 1.0f));
	}
	iRet = __xuiMessageDocumentSync(pNode->pDocumentBinding);
	return iRet == XUI_OK ? xuiDocumentRendererHitTest(pNode->pDocumentBinding->pRenderer,
		fX, fY, pPosition) : iRet;
}

static int __xuiMessageHitDocumentCell(xui_widget pWidget, xui_message_list_data_t* pData,
	int iIndex, double fWorldX, double fWorldY, xui_doc_cell_hit_t* pCell)
{
	xui_doc_position_t tPosition = {0};
	xui_rect_t tWorld, tContent, tText;
	int iRet;
	if ( pCell == NULL || pCell->iSize != sizeof(*pCell) ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = __xuiMessageHitDocument(pWidget, pData, iIndex, fWorldX, fWorldY, 0, &tPosition);
	if ( iRet != XUI_OK ) return iRet;
	tWorld = xuiWidgetGetWorldRect(pWidget);
	tContent = xuiWidgetGetContentRect(pWidget);
	tText = pData->arrNodes[iIndex].tTextRect;
	return xuiDocumentRendererHitTestCell(pData->arrNodes[iIndex].pDocumentBinding->pRenderer,
		fWorldX - tWorld.fX - tContent.fX - tText.fX,
		fWorldY - tWorld.fY - tContent.fY - tText.fY + pData->fScrollY, pCell);
}

static int __xuiMessageHitDocumentTaskMarker(xui_widget pWidget,
	xui_message_list_data_t* pData, int iIndex, double fWorldX,
	double fWorldY, xui_doc_node_id* pItem)
{
	xui_message_node_data_t* pNode;
	xui_rect_t tWorld, tContent, tText;
	double fX, fY;
	int iRet;
	if ( pData == NULL || pItem == NULL || iIndex < 0 ||
	     iIndex >= pData->iNodeCount ) return XUI_ERROR_INVALID_ARGUMENT;
	*pItem = 0;
	iRet = __xuiMessageLayoutNodes(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	pNode = &pData->arrNodes[iIndex];
	if ( pNode->pDocumentBinding == NULL ) return XUI_ERROR_NOT_FOUND;
	tWorld = xuiWidgetGetWorldRect(pWidget);
	tContent = xuiWidgetGetContentRect(pWidget);
	tText = pNode->tTextRect;
	fX = fWorldX - tWorld.fX - tContent.fX - tText.fX;
	fY = fWorldY - tWorld.fY - tContent.fY - tText.fY + pData->fScrollY;
	if ( fX < 0 || fY < 0 || fX >= tText.fW || fY >= tText.fH ||
	     !__xuiMessageContainsVisiblePoint(pWidget, tWorld, tContent, fWorldX, fWorldY) )
		return XUI_ERROR_NOT_FOUND;
	iRet = __xuiMessageDocumentSync(pNode->pDocumentBinding);
	return iRet == XUI_OK ? xuiDocumentRendererHitTaskMarker(
		pNode->pDocumentBinding->pRenderer, fX, fY, pItem) : iRet;
}

static int __xuiMessageDocumentNodeActivatable(const xui_doc_node_info_t* pInfo)
{
	if ( pInfo == NULL ) return 0;
	return pInfo->iKind == XUI_DOC_IMAGE ||
		(pInfo->iKind == XUI_DOC_TEXT &&
		 (pInfo->tAttributes.iMarks & XUI_DOC_LINK) != 0) ||
		pInfo->iKind == XUI_DOC_MATH ||
		pInfo->iKind == XUI_DOC_DIAGRAM ||
		pInfo->iKind == XUI_DOC_HTML;
}

static int __xuiMessageQueryCursor(xui_widget pWidget, int iX, int iY, void* pUser)
{
	xui_message_list_data_t* pData = (xui_message_list_data_t*)pUser;
	xui_message_node_data_t* pNode;
	xui_message_document_binding_t* pBinding;
	xui_doc_position_t tPosition = {0};
	xui_doc_node_info_t tInfo = {0};
	xui_document_snapshot pSnapshot = NULL;
	xui_doc_node_id iTask = 0;
	xui_rect_t tContent;
	xui_rect_t tWorld;
	float fLocalX;
	float fLocalY;
	int iIndex;
	int iRet;
	if ( !xuiWidgetGetEffectiveEnabled(pWidget) ) return XUI_CURSOR_NOT_ALLOWED;
	if ( pData == NULL ) pData = __xuiMessageListGetData(pWidget);
	if ( pData == NULL ) return XUI_CURSOR_ARROW;
	iIndex = __xuiMessageGetIndexAtData(pWidget, pData, (float)iX, (float)iY);
	if ( iIndex < 0 ) return XUI_CURSOR_ARROW;
	pNode = &pData->arrNodes[iIndex];
	tWorld = xuiWidgetGetWorldRect(pWidget);
	tContent = xuiWidgetGetContentRect(pWidget);
	fLocalX = (float)iX - tWorld.fX - tContent.fX;
	fLocalY = (float)iY - tWorld.fY - tContent.fY + pData->fScrollY;
	if ( pNode->iType == XUI_MESSAGE_NODE_AUXILIARY &&
	     (pNode->iFlags & XUI_MESSAGE_NODE_FLAG_COLLAPSIBLE) != 0 &&
	     __xuiMessagePointInRect(pNode->tHeaderRect, fLocalX, fLocalY) )
		return XUI_CURSOR_HAND;
	pBinding = pNode->pDocumentBinding;
	if ( pBinding != NULL ) {
		if ( pBinding->tDesc.onTaskToggle != NULL &&
		     __xuiMessageHitDocumentTaskMarker(pWidget, pData, iIndex,
		         iX, iY, &iTask) == XUI_OK && iTask != 0 )
			return XUI_CURSOR_HAND;
		iRet = __xuiMessageHitDocument(pWidget, pData, iIndex,
			iX, iY, 0, &tPosition);
		if ( iRet != XUI_OK ) return XUI_CURSOR_ARROW;
		if ( (pBinding->onActivateOwned || pBinding->tDesc.onActivate) ) {
			tInfo.iSize = sizeof(tInfo);
			iRet = xuiDocumentAcquireSnapshot(pBinding->pDocument, &pSnapshot);
			if ( iRet == XUI_OK )
				iRet = xuiDocumentSnapshotGetNode(pSnapshot,
					tPosition.iNodeId, &tInfo);
			if ( pSnapshot != NULL ) xuiDocumentSnapshotRelease(pSnapshot);
			if ( iRet == XUI_OK && __xuiMessageDocumentNodeActivatable(&tInfo) )
				return XUI_CURSOR_HAND;
		}
		return XUI_CURSOR_IBEAM;
	}
	if ( __xuiMessageNodeCanSelectText(pNode) &&
	     __xuiMessagePointInRect(pNode->tTextRect, fLocalX, fLocalY) )
		return XUI_CURSOR_IBEAM;
	return XUI_CURSOR_ARROW;
}

static int __xuiMessageDrawDocument(xui_message_list_data_t* pData, int iIndex,
	xui_message_node_data_t* pNode, xui_draw_context pDraw, xui_rect_t tRect, xui_rect_t tViewport,
	uint32_t iDefaultSelectionColor)
{
	xui_message_document_binding_t* pBinding = pNode->pDocumentBinding;
	xui_rect_t tClip;
	xui_doc_range_t tSelection;
	const xui_doc_range_t* pSelection = NULL;
	uint32_t iSelectionColor;
	int iRet;
	if ( pBinding == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	tClip.fX = __xuiMessageMax(tRect.fX, tViewport.fX);
	tClip.fY = __xuiMessageMax(tRect.fY, tViewport.fY);
	tClip.fW = __xuiMessageMax(0.0f, __xuiMessageMin(tRect.fX + tRect.fW, tViewport.fX + tViewport.fW) - tClip.fX);
	tClip.fH = __xuiMessageMax(0.0f, __xuiMessageMin(tRect.fY + tRect.fH, tViewport.fY + tViewport.fH) - tClip.fY);
	if ( tClip.fW <= 0.0f || tClip.fH <= 0.0f ) return XUI_OK;
	iRet = __xuiMessageDocumentSync(pBinding);
	if ( iRet != XUI_OK ) return iRet;
	iRet = xuiDocumentRendererLayout(pBinding->pRenderer, __xuiMessageMax(1.0f, tRect.fW),
		__xuiMessageMax(0.0f, tClip.fY - tRect.fY), tClip.fH);
	if ( iRet != XUI_OK ) return iRet;
	if ( __xuiMessageDocumentSelectionRange(pData, iIndex, &tSelection) == XUI_OK )
		pSelection = &tSelection;
	iSelectionColor = pBinding->tDesc.iSelectionColor ? pBinding->tDesc.iSelectionColor : iDefaultSelectionColor;
	if ( pData->iTableSelectionNode == iIndex && pData->tTableSelection.iTableId ) {
		pBinding->pRenderer->table_selection = pData->tTableSelection;
		pBinding->pRenderer->table_selection_color = iSelectionColor;
		pSelection = NULL;
	}
	iRet = xuiDocumentRendererDraw(pBinding->pRenderer, pDraw, tRect.fX, tRect.fY,
		tClip, pSelection, iSelectionColor);
	memset(&pBinding->pRenderer->table_selection, 0,
		sizeof(pBinding->pRenderer->table_selection));
	return iRet;
}

static int __xuiMessageCacheRenderImpl(xui_widget pWidget, xui_draw_context pDraw, uint32_t iStateId, void* pUser)
{
	xui_message_list_data_t* pData;
	xui_context pContext;
	xui_message_paint_t tPaint;
	xui_message_node_data_t* pNode;
	xui_message_node_t tPublicNode;
	xui_proxy pProxy;
	xui_font pFont;
	xui_rect_t tContent;
	xui_rect_t tNode;
	xui_rect_t tBubble;
	xui_rect_t tText;
	xui_rect_t tHeader;
	xui_rect_t tAvatar;
	xui_rect_t tMeta;
	uint32_t iBubbleColor;
	uint32_t iAvatarColor;
	uint32_t iTextColor;
	int i;
	int iHandled = 0;
	int iRet;
	(void)iStateId;
	(void)pUser;
	pData = __xuiMessageListGetData(pWidget);
	if ( (pData == NULL) || (pDraw == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pContext = xuiWidgetGetContext(pWidget);
	pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	if ( pProxy == NULL ) return XUI_ERROR_NOT_INITIALIZED;
	__xuiMessageResolvePaint(pWidget, pData, &tPaint);
	pFont = __xuiMessageFont(pWidget, pData);
	tContent = xuiWidgetGetContentRect(pWidget);
	iRet = __xuiMessageLayoutNodes(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	(void)__xuiMessageDrawFill(pProxy, pDraw, tContent, tPaint.tColors.iBackgroundColor);
	for ( i = __xuiMessageLowerBoundY(pData, pData->fScrollY); i < pData->iNodeCount; i++ ) {
		XUI_MESSAGE_LIST_AUDIT_STEP(RenderNode);
		pNode = &pData->arrNodes[i];
		if ( pNode->tNodeRect.fY > pData->fScrollY + tContent.fH ) break;
		tNode = pNode->tNodeRect;
		tNode.fX += tContent.fX;
		tNode.fY += tContent.fY - pData->fScrollY;
		if ( tNode.fY + tNode.fH < tContent.fY || tNode.fY > tContent.fY + tContent.fH ) continue;
		tPublicNode = __xuiMessagePublicNode(pNode);
		if ( pData->onRenderNode != NULL ) {
			xui_message_node_data_t* arrNodes = pData->arrNodes;
			int iChangeCount = pData->iChangeCount;
			xui_message_list_node_renderer_proc callback = pData->onRenderNode;
			void* user = pData->pRenderNodeUser;
			xui_callback_snapshot_t snapshot = {0};
			xui_message_node_scope_t tScope = {pData->pNodeScope, &tPublicNode, 0};
			pData->pNodeScope = &tScope;
			iRet = xuiInternalCallbackSnapshotBeginReturned(pWidget, &pData->onRenderNode, &user, &snapshot);
			if ( iRet == XUI_OK ) {
				iHandled = callback(pWidget, i, &tPublicNode, pDraw, tNode, (i == pData->iSelected ? XUI_WIDGET_STATE_ACTIVE : 0) | (i == pData->iHover ? XUI_WIDGET_STATE_HOVER : 0), user);
				iRet = xuiInternalCallbackSnapshotEnd(&snapshot, iHandled < 0 ? iHandled : XUI_OK);
			}
			__xuiMessageEndNodeScope(pData, &tScope);
			if ( iRet != XUI_OK ) return iRet;
			if ( !__xuiMessageListAlive(pContext, pWidget, pData) ) return XUI_OK;
			if ( pData->arrNodes != arrNodes || pData->iChangeCount != iChangeCount ) return XUI_OK;
			if ( iHandled < 0 ) return iHandled;
			if ( iHandled ) continue;
		}
		if ( i == pData->iHover ) (void)__xuiMessageDrawFill(pProxy, pDraw, tNode, tPaint.tColors.iHoverColor);
		if ( i == pData->iSelected ) (void)__xuiMessageDrawFill(pProxy, pDraw, tNode, tPaint.tColors.iSelectedColor);
		tBubble = pNode->tBubbleRect;
		tBubble.fX += tContent.fX;
		tBubble.fY += tContent.fY - pData->fScrollY;
		if ( pNode->iType == XUI_MESSAGE_NODE_SYSTEM ) {
			(void)__xuiMessageDrawRectFill(pProxy, pDraw, tBubble, tPaint.tColors.iSystemBubbleColor);
			tText = pNode->tTextRect;
			tText.fX += tContent.fX;
			tText.fY += tContent.fY - pData->fScrollY;
			iRet = pNode->pDocumentBinding != NULL ?
				__xuiMessageDrawDocument(pData, i, pNode, pDraw, tText, tContent, tPaint.iTextSelectionColor) :
				__xuiMessageDrawWrappedText(pWidget, pData, pProxy, pDraw, pNode->pTextLayout, i, tText, tPaint.tColors.iSystemTextColor, 1, tPaint.iTextSelectionColor);
			if ( iRet != XUI_OK ) return iRet;
			continue;
		}
		if ( pNode->iType == XUI_MESSAGE_NODE_AUXILIARY ) {
			(void)__xuiMessageDrawRectFill(pProxy, pDraw, tBubble, tPaint.iAuxiliaryColor);
			(void)__xuiMessageDrawRectStroke(pProxy, pDraw, tBubble, 1.0f, tPaint.tColors.iBorderColor);
			tHeader = pNode->tHeaderRect;
			tHeader.fX += tContent.fX;
			tHeader.fY += tContent.fY - pData->fScrollY;
			(void)__xuiMessageDrawFill(pProxy, pDraw, tHeader, tPaint.iAuxiliaryHeaderColor);
			(void)__xuiMessageDrawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=(pNode->iFlags & XUI_MESSAGE_NODE_FLAG_COLLAPSED) ? ">" : "v", .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, (xui_rect_t){tHeader.fX + 7.0f, tHeader.fY, 12.0f, tHeader.fH}, tPaint.tColors.iMetaTextColor, XUI_TEXT_ALIGN_CENTER | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
			tText = (xui_rect_t){tHeader.fX + 23.0f, tHeader.fY + (tHeader.fH - pNode->tMeasuredTitle.fY) * 0.5f,
				__xuiMessageMin(pNode->fTitleLayoutWidth, __xuiMessageMax(0.0f, tHeader.fW - 30.0f)), pNode->tMeasuredTitle.fY};
			iRet = __xuiMessageDrawWrappedText(pWidget, pData, pProxy, pDraw, pNode->pTitleLayout, -1, tText, tPaint.tColors.iMetaTextColor, 0, tPaint.iTextSelectionColor);
			if ( iRet != XUI_OK ) return iRet;
			if ( (pNode->iFlags & XUI_MESSAGE_NODE_FLAG_COLLAPSED) == 0 ) {
				tText = pNode->tTextRect;
				tText.fX += tContent.fX;
				tText.fY += tContent.fY - pData->fScrollY;
				iRet = pNode->pDocumentBinding != NULL ?
					__xuiMessageDrawDocument(pData, i, pNode, pDraw, tText, tContent, tPaint.iTextSelectionColor) :
					__xuiMessageDrawWrappedText(pWidget, pData, pProxy, pDraw, pNode->pTextLayout, i, tText, tPaint.tColors.iOtherTextColor, 0, tPaint.iTextSelectionColor);
				if ( iRet != XUI_OK ) return iRet;
			}
			continue;
		}
		iBubbleColor = (pNode->iType == XUI_MESSAGE_NODE_SELF) ? tPaint.tColors.iSelfBubbleColor : tPaint.tColors.iOtherBubbleColor;
		iTextColor = (pNode->iType == XUI_MESSAGE_NODE_SELF) ? tPaint.tColors.iSelfTextColor : tPaint.tColors.iOtherTextColor;
		tAvatar.fY = tNode.fY + pData->tMetrics.fMetaHeight;
		tAvatar.fW = pData->tMetrics.fAvatarSize;
		tAvatar.fH = pData->tMetrics.fAvatarSize;
		tAvatar.fX = (pNode->iType == XUI_MESSAGE_NODE_SELF) ? (tContent.fX + tContent.fW - pData->tMetrics.fPaddingX - pData->tMetrics.fAvatarSize) : (tContent.fX + pData->tMetrics.fPaddingX);
		iAvatarColor = (pNode->iType == XUI_MESSAGE_NODE_SELF) ? tPaint.tColors.iAvatarSelfColor : tPaint.tColors.iAvatarOtherColor;
		if ( __xuiMessageAlpha(iAvatarColor) != 0 ) {
			if ( pProxy->drawCircleFill != NULL ) {
				(void)pProxy->drawCircleFill(pProxy, pDraw, tAvatar.fX + tAvatar.fW * 0.5f, tAvatar.fY + tAvatar.fH * 0.5f, pData->tMetrics.fAvatarSize * 0.5f, iAvatarColor);
			} else {
				(void)__xuiMessageDrawRectFill(pProxy, pDraw, tAvatar, iAvatarColor);
			}
		}
		tMeta.fY = tNode.fY;
		tMeta.fH = pData->tMetrics.fMetaHeight;
		tMeta.fX = tBubble.fX;
		tMeta.fW = tBubble.fW;
		if ( pNode->iType == XUI_MESSAGE_NODE_SELF ) {
			(void)__xuiMessageDrawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=__xuiMessageText(pNode->sSender), .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_RIGHT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tMeta, tPaint.tColors.iMetaTextColor, XUI_TEXT_ALIGN_RIGHT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
		} else {
			(void)__xuiMessageDrawText(pProxy, pDraw, &(xui_text_item_t){.iSize=sizeof(xui_text_item_t), .pFont=pFont, .sText=__xuiMessageText(pNode->sSender), .iTextSize=-1, .iFlags=XUI_TEXT_SHAPE_DEFAULT | ((XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP) & XUI_TEXT_RTL ? XUI_TEXT_SHAPE_RTL : 0)}, tMeta, tPaint.tColors.iMetaTextColor, XUI_TEXT_ALIGN_LEFT | XUI_TEXT_ALIGN_MIDDLE | XUI_TEXT_CLIP);
		}
		(void)__xuiMessageDrawRectFill(pProxy, pDraw, tBubble, iBubbleColor);
		(void)__xuiMessageDrawRectStroke(pProxy, pDraw, tBubble, 1.0f, tPaint.tColors.iBorderColor);
		tText = pNode->tTextRect;
		tText.fX += tContent.fX;
		tText.fY += tContent.fY - pData->fScrollY;
		iRet = pNode->pDocumentBinding != NULL ?
			__xuiMessageDrawDocument(pData, i, pNode, pDraw, tText, tContent, tPaint.iTextSelectionColor) :
			__xuiMessageDrawWrappedText(pWidget, pData, pProxy, pDraw, pNode->pTextLayout, i, tText, iTextColor, 0, tPaint.iTextSelectionColor);
		if ( iRet != XUI_OK ) return iRet;
	}
	return XUI_OK;
}

static int __xuiMessageCacheRenderClipped(xui_widget pWidget, xui_draw_context pDraw,
	uint32_t iStateId, void* pUser)
{
	xui_proxy pProxy = xuiInternalContextGetProxy(xuiWidgetGetContext(pWidget));
	xui_rect_t tClip = xuiWidgetGetContentRect(pWidget), tOldClip;
	int bHadClip, iRet, iRestore;
	if ( pProxy == NULL || pProxy->drawClipGet == NULL || pProxy->drawClipSet == NULL ||
	     pProxy->drawClipClear == NULL ) return __xuiMessageCacheRenderImpl(pWidget, pDraw, iStateId, pUser);
	iRet = pProxy->drawClipGet(pProxy, pDraw, &tOldClip, &bHadClip);
	if ( iRet != XUI_OK ) return iRet;
	if ( bHadClip ) tClip = xuiInternalRectIntersect(tClip, tOldClip);
	if ( tClip.fW <= 0 || tClip.fH <= 0 ) return XUI_OK;
	iRet = pProxy->drawClipSet(pProxy, pDraw, xuiInternalSnapRect(tClip));
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiMessageCacheRenderImpl(pWidget, pDraw, iStateId, pUser);
	iRestore = bHadClip ? pProxy->drawClipSet(pProxy, pDraw, tOldClip) : pProxy->drawClipClear(pProxy, pDraw);
	return iRet != XUI_OK ? iRet : iRestore;
}

static int __xuiMessageCacheRender(xui_widget widget,xui_draw_context draw,uint32_t state,void* user)
{
    xui_message_list_data_t* data=__xuiMessageListGetData(widget);
    if(!data)return XUI_ERROR_INVALID_ARGUMENT;
    if(data->iCacheActivity)return XUI_ERROR_BUSY;
    xui_call_scope_t scope={0};int status=xuiCallScopeBegin(widget->pContext,&scope);if(status!=XUI_OK)return status;
    data->iCacheActivity=2;data->bRendering=1;
    status=__xuiMessageCacheRenderClipped(widget,draw,state,user);
    data->bRendering=0;data->iCacheActivity=0;
    xerror* error=xrtTakeError();return xuiInternalCallScopeEndRestored(&scope,status,error);
}


static int __xuiMessageInitContextMenu(xui_widget pWidget, xui_message_list_data_t* pData)
{
	xui_menu_desc_t tDesc;
	int iRet;
	if ( pWidget == NULL || pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.pOwner = pWidget;
	tDesc.pFont = pData->pFont;
	iRet = xuiInternalMenuCreatePart(pWidget,&pData->pContextMenu,&tDesc);
	if ( iRet != XUI_OK ) {
		pData->pContextMenu = NULL;
		return iRet;
	}
	return xuiMenuSetSelect(pData->pContextMenu, __xuiMessageContextMenuSelect, pWidget);
}

#ifdef _WIN32
#include "xui_message_list_accessible_text.inl"
#endif

static int __xuiMessageInit(xui_widget pWidget, void* pTypeData, const void* pCreateData, void* pUser)
{
	xui_message_list_data_t* pData;
	const xui_message_list_desc_t* pDesc;
	int iRet;
	(void)pUser;
	pData = (xui_message_list_data_t*)pTypeData;
	pDesc = (const xui_message_list_desc_t*)pCreateData;
	if ( (pWidget == NULL) || (pData == NULL) || !__xuiMessageDescValid(pDesc) ) return XUI_ERROR_INVALID_ARGUMENT;
	memset(pData, 0, sizeof(*pData));
    pData->pContext=pWidget->pContext;
	iRet = __xuiMessageInitNodeIndex(pData);
	if ( iRet != XUI_OK ) return iRet;
	pData->iNextAccessibleId = 1;
	__xuiMessageDefaultMetrics(&pData->tMetrics);
	__xuiMessageDefaultColors(&pData->tColors);
	pData->pFont = pDesc != NULL ? pDesc->pFont : NULL;
	pData->iResourceRegistryGeneration = xuiResourceGetRegistryGeneration(xuiWidgetGetContext(pWidget));
	if ( pDesc != NULL && pDesc->bHasMetrics ) {
		if ( !__xuiMessageMetricsValid(&pDesc->tMetrics) ) return XUI_ERROR_INVALID_ARGUMENT;
		pData->tMetrics = pDesc->tMetrics;
	}
	if ( pDesc != NULL && pDesc->bHasColors ) pData->tColors = pDesc->tColors;
	pData->iHover = -1;
	pData->iSelected = -1;
	pData->iSelectionAnchorNode = -1;
	pData->iSelectionActiveNode = -1;
	pData->iDocumentSelectionNode = -1;
	pData->iTableSelectionNode = -1;
	pData->bAutoScroll = (pDesc == NULL) ? 1 : (pDesc->bAutoScroll ? 1 : 0);
	if ( pDesc != NULL && pDesc->iNodeCount > 0 ) {
		iRet = xuiMessageListSetNodes(pWidget, pDesc->arrNodes, pDesc->iNodeCount);
		if ( iRet != XUI_OK ) return iRet;
	}
	(void)xuiWidgetSetFocusable(pWidget, 1);
	(void)xuiWidgetSetTabStop(pWidget, 1);
	iRet = __xuiMessageInitEvents(pWidget);
	if ( iRet != XUI_OK ) return iRet;
	/* Clipboard remains available even if a platform cannot create a popup menu. */
	(void)__xuiMessageInitContextMenu(pWidget, pData);
	return xuiWidgetSetAccessibilityProvider(pWidget,
		__xuiMessageAccessibleCount, __xuiMessageAccessibleGet,
		__xuiMessageAccessibleAction, pData);
}

static void __xuiMessageDestroy(xui_widget pWidget, void* pTypeData, void* pUser)
{
	xui_message_list_data_t* pData;
	(void)pUser;
	pData = (xui_message_list_data_t*)pTypeData;
	if ( pData == NULL ) return;
	if ( pWidget != NULL ) (void)__xuiMessageCancelPointer(pWidget, pData);
	if ( pData->pContextMenu != NULL ) {
		xui_widget pPopup = xuiMenuGetPopupWidget(pData->pContextMenu);
		if ( pPopup != NULL ) (void)xuiInternalWidgetDestroyPart(pData->pContextMenu,pPopup);
		else (void)xuiInternalWidgetDestroyPart(pWidget,pData->pContextMenu);
		pData->pContextMenu = NULL;
	}
	__xuiMessageClearData(pData);
#ifdef _WIN32
	free(pData->arrTextChanges);
#endif
	if ( pData->arrNodes != NULL ) xrtFree(pData->arrNodes);
	if ( pData->mapNodeIds.ValueSize != 0 ) xrtMapUnit(&pData->mapNodeIds);
	memset(pData, 0, sizeof(*pData));
}

static int __xuiMessageUpdate(xui_widget pWidget, float fDelta, void* pUser)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	uint64_t iGeneration;
	int iRet;
	(void)fDelta;
	(void)pUser;
	if ( pData == NULL || pData->pFirstDocument == NULL ) return XUI_OK;
	iGeneration = xuiResourceGetRegistryGeneration(xuiWidgetGetContext(pWidget));
	if ( iGeneration == pData->iResourceRegistryGeneration ) return XUI_OK;
	iRet = xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet == XUI_OK ) pData->iResourceRegistryGeneration = iGeneration;
	return iRet;
}

static void __xuiMessageDefaultLayout(xui_layout_t* pLayout)
{
	memset(pLayout, 0, sizeof(*pLayout));
	pLayout->iLayoutType = XUI_LAYOUT_MANUAL;
	pLayout->iWidthMode = XUI_SIZE_FILL;
	pLayout->iHeightMode = XUI_SIZE_FILL;
	pLayout->iDock = XUI_DOCK_FILL;
	pLayout->iOverflow = XUI_OVERFLOW_HIDDEN;
	pLayout->iTableRowSpan = 1;
	pLayout->iTableColumnSpan = 1;
	pLayout->iGridColumnCount = 1;
	pLayout->fMaxWidth = XUI_LAYOUT_UNBOUNDED;
	pLayout->fMaxHeight = XUI_LAYOUT_UNBOUNDED;
	pLayout->fShrink = 1.0f;
}

static void __xuiMessageDefaultCachePolicy(xui_cache_policy_t* pPolicy)
{
	memset(pPolicy, 0, sizeof(*pPolicy));
	pPolicy->iSize = sizeof(*pPolicy);
	pPolicy->iPolicy = XUI_CACHE_POLICY_SELF;
	pPolicy->iFlags = XUI_CACHE_CLEAR_ON_UPDATE;
	pPolicy->iClearColor = XUI_COLOR_RGBA(0, 0, 0, 0);
}

static int __xuiMessagePayloadPrepare(xui_widget widget,void* raw,bool* complete)
{
    if(!complete)return XUI_ERROR_INVALID_ARGUMENT;
    *complete=false;xui_message_list_data_t* data=raw;bool waiting=false;
    data->bLayoutValid=0;data->iLayoutDirtyFrom=0;
    xui_cleanup_receipt_t receipt={0};xuiInternalCleanupStart(&receipt,XUI_OK);

    bool consumed=false,called=false;
    int scratch=xuiInternalTextShapeFreeOutcome(&data->tCaretShape,&consumed,&called);
    if(!consumed)waiting=true;
    if(!consumed && !called && scratch==XUI_ERROR_BUSY){}
    else if(called)xuiInternalContextCleanupOutcome(widget->pContext,scratch,&receipt.status,&receipt.error);
    else xuiInternalCleanupAdd(&receipt,scratch);
    for(int i=0;i<data->iNodeCount;++i){
        xui_message_node_data_t* node=&data->arrNodes[i];
        node->bMeasureDirty=1;node->sTextLayoutSource=node->sTitleLayoutSource=NULL;
        node->pTextLayoutFont=node->pTitleLayoutFont=NULL;node->iTextCaretCount=0;
        xui_text_layout* layouts[]={&node->pTextLayout,&node->pTitleLayout};
        for(unsigned j=0;j<2;++j)if(*layouts[j]){
            bool consumed=false;int status=xuiTextLayoutDestroyOwnerChecked(*layouts[j],&consumed);
            if(consumed)*layouts[j]=NULL;
            if(status!=XUI_STATUS_DEFERRED)xuiInternalCleanupAdd(&receipt,status);
            if(!consumed)waiting=true;
        }
        xui_message_document_binding_t* bindings[]={node->pWorkBinding,node->pDocumentBinding};
        for(unsigned k=0;k<2;++k)if(bindings[k]) {
            bool done=false;int status=__xuiMessageBindingRetire(bindings[k],&done);
            if(status!=XUI_STATUS_DEFERRED)xuiInternalCleanupAdd(&receipt,status);
            if(!done)waiting=true;
        }
    }

    *complete=!waiting;int status=xuiInternalCleanupEnd(NULL,&receipt);
    return status!=XUI_OK ? status:waiting ? XUI_STATUS_DEFERRED:XUI_OK;
}
static int __xuiMessageDestroyPrepare(xui_widget widget,void* raw,bool* complete)
{
    if(!complete)return XUI_ERROR_INVALID_ARGUMENT;
    *complete=false;xui_message_list_data_t* data=raw;
    if(data->iCacheActivity)return XUI_STATUS_DEFERRED;
    data->iCacheActivity=1;int status=__xuiMessagePayloadPrepare(widget,raw,complete);data->iCacheActivity=0;
    return status;
}
static int __xuiMessageDestroyReady(xui_widget widget,const void* raw)
{
    (void)widget;const xui_message_list_data_t* data=raw;int status;
    if(data->iCacheActivity)return XUI_ERROR_BUSY;
    status=xuiInternalTextShapeReady(&data->tCaretShape,widget->pContext->pOwnedProxy!=NULL);if(status!=XUI_OK)return status;
    for(int i=0;i<data->iNodeCount;++i){
        const xui_message_node_data_t* node=&data->arrNodes[i];
        if(node->pTextLayout){status=xuiInternalTextLayoutDestroyReady(node->pTextLayout);if(status!=XUI_OK)return status;}
        if(node->pTitleLayout){status=xuiInternalTextLayoutDestroyReady(node->pTitleLayout);if(status!=XUI_OK)return status;}
        xui_message_document_binding_t* bindings[]={node->pWorkBinding,node->pDocumentBinding};
        for(unsigned k=0;k<2;++k)if(bindings[k]) {
            if(bindings[k]->iCallbackActivity)return XUI_ERROR_BUSY;
            if(bindings[k]->pRenderer){status=doc_render_destroy_ready(bindings[k]->pRenderer);if(status!=XUI_OK)return status;}
            if(bindings[k]->pWorkRenderer){status=doc_render_destroy_ready(bindings[k]->pWorkRenderer);if(status!=XUI_OK)return status;}
        }
    }
    return XUI_OK;
}
static bool __xuiMessageTraceOwnership(xui_widget widget,const void* raw,xrtownershipvisitor visit,void* user)
{
    (void)widget;const xui_message_list_data_t* data=raw;
    if(data->iCacheActivity || !xuiInternalTextShapeTraceOwnership(&data->tCaretShape,visit,user))return false;
    for(int i=0;i<data->iNodeCount;++i){
        const xui_message_node_data_t* node=&data->arrNodes[i];
        if(node->pTextLayout && !xuiTextLayoutTraceOwnership(node->pTextLayout,visit,user))return false;
        if(node->pTitleLayout && !xuiTextLayoutTraceOwnership(node->pTitleLayout,visit,user))return false;
        xui_message_document_binding_t* bindings[]={node->pWorkBinding,node->pDocumentBinding};
        for(unsigned k=0;k<2;++k)if(bindings[k]) {
            if(bindings[k]->pDocument){xrtownershipref ref=xuiDocumentOwnership(bindings[k]->pDocument);if(!ref.Data || !visit(ref,user))return false;}
#ifdef _WIN32
            if(bindings[k]->pTextSnapshot){xrtownershipref ref=xuiDocumentSnapshotOwnership(bindings[k]->pTextSnapshot);if(!ref.Data || !visit(ref,user))return false;}
#endif
            if(bindings[k]->tActivateOwner.tReference.Data && !visit(bindings[k]->tActivateOwner.tReference,user))return false;
            if(bindings[k]->tTaskOwner.tReference.Data && !visit(bindings[k]->tTaskOwner.tReference,user))return false;
            if(bindings[k]->pRenderer && !xuiDocumentRendererTraceOwnership(bindings[k]->pRenderer,visit,user))return false;
            if(bindings[k]->pWorkRenderer && !xuiDocumentRendererTraceOwnership(bindings[k]->pWorkRenderer,visit,user))return false;
        }
    }
    return true;
}
static int __xuiMessageLayoutComplete(xui_widget pWidget, xui_rect_t tContent, void* pUser)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	(void)pUser;
	if ( pData == NULL || !pData->bScrollPending || tContent.fW <= 0 || tContent.fH <= 0 ||
	     !xuiWidgetGetEffectiveVisible(pWidget) ) return XUI_OK;
	return xuiMessageListSetScroll(pWidget, pData->fPendingScrollY);
}

XUI_API xui_widget_type xuiMessageListGetType(xui_context pContext)
{
	xui_widget_type_desc_t tDesc;
	xui_widget_type pType;
	int iRet;
	if ( !xuiInternalContextIsValid(pContext) ) return NULL;
	pType = xuiWidgetFindType(pContext, "messagelist");
	if ( pType != NULL ) return pType;
	memset(&tDesc, 0, sizeof(tDesc));
	tDesc.iSize = sizeof(tDesc);
	tDesc.sName = "messagelist";
	tDesc.pParent = xuiWidgetGetBaseType();
	tDesc.iFlags = XUI_WIDGET_TYPE_DEFAULT_LAYOUT | XUI_WIDGET_TYPE_DEFAULT_CACHE_POLICY;
	tDesc.iTypeDataSize = sizeof(xui_message_list_data_t);
	tDesc.onInit = __xuiMessageInit;
	tDesc.onDestroy = __xuiMessageDestroy;
	tDesc.onUpdate = __xuiMessageUpdate;
	tDesc.onContentMeasure = __xuiMessageContentMeasure;
	tDesc.onLayoutComplete = __xuiMessageLayoutComplete;
	tDesc.onCacheRender = __xuiMessageCacheRender;
	tDesc.onQueryCursor = __xuiMessageQueryCursor;
	__xuiMessageDefaultLayout(&tDesc.tLayout);
	__xuiMessageDefaultCachePolicy(&tDesc.tCachePolicy);
	iRet = xuiWidgetRegisterType(pContext, &pType, &tDesc);
	if ( iRet != XUI_OK ) return NULL;
#ifdef _WIN32
	pType->pAccessibleAdapter = &g_xuiMessageBodyAccessible;
#endif
	__xuiMessageRegisterStyleProperties(pContext, pType);
	    static const size_t fontOffsets[]={offsetof(xui_message_list_data_t,pFont)};
    pType->onTraceOwnership=__xuiMessageTraceOwnership;pType->onDestroyReady=__xuiMessageDestroyReady;pType->onDestroyPrepare=__xuiMessageDestroyPrepare;
    pType->pFontOffsets=fontOffsets;pType->iFontSlotCount=sizeof(fontOffsets)/sizeof(fontOffsets[0]);
	pType->iDefaultFontSlot = 1;
    return pType;
}

XUI_API int xuiMessageListCreate(xui_context pContext, xui_widget* ppWidget, const xui_message_list_desc_t* pDesc)
{
	xui_widget_type pType;
	if ( ppWidget == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppWidget = NULL;
	if ( !xuiInternalContextIsValid(pContext) || !__xuiMessageDescValid(pDesc) )
		return XUI_ERROR_INVALID_ARGUMENT;
	pType = xuiMessageListGetType(pContext);
	if ( pType == NULL ) return XUI_ERROR_NOT_INITIALIZED;
	return xuiWidgetCreateTyped(pContext, pType, ppWidget, pDesc);
}

XUI_API int xuiMessageListSetEventOwned(xui_widget pWidget, xui_message_list_event_proc onEvent, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t tUpdate = {0};
	int iResult = xuiInternalCallbackUpdateBegin(pWidget, &pData->onEvent, onEvent != NULL, pUser, pOwner, &tUpdate);
	if ( iResult != XUI_OK ) return iResult;
	pData->onEvent = onEvent;
	pData->pEventUser = pUser;
	xuiInternalCallbackUpdatePublish(&tUpdate);
	return xuiInternalCallbackUpdateEnd(&tUpdate, XUI_OK);
}

XUI_API int xuiMessageListSetEvent(xui_widget pWidget, xui_message_list_event_proc onEvent, void* pUser)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onEvent) )
		return xuiMessageListSetEventOwned(pWidget, onEvent, pUser, NULL);
	pData->onEvent = onEvent;
	pData->pEventUser = pUser;
	return XUI_OK;
}

XUI_API int xuiMessageListSetNodeRendererOwned(xui_widget pWidget, xui_message_list_node_renderer_proc onRender, void* pUser, const xui_callback_owner_t* pOwner)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	xui_callback_update_t update = {0};
	int status = xuiInternalCallbackUpdateBegin(pWidget, &pData->onRenderNode, onRender != NULL, pUser, pOwner, &update);
	if ( status != XUI_OK ) return status;
	pData->onRenderNode = onRender;
	pData->pRenderNodeUser = pUser;
	xuiInternalCallbackUpdatePublish(&update);
	status = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	return xuiInternalCallbackUpdateEnd(&update, status);
}

XUI_API int xuiMessageListSetNodeRenderer(xui_widget pWidget, xui_message_list_node_renderer_proc onRender, void* pUser)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( xuiInternalCallbackSlotOwned(pWidget, &pData->onRenderNode) )
		return xuiMessageListSetNodeRendererOwned(pWidget, onRender, pUser, NULL);
	pData->onRenderNode = onRender;
	pData->pRenderNodeUser = pUser;
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int xuiMessageListSetNodesImpl(xui_widget pWidget, const xui_message_node_t* pNodes, int iCount)
{
	xui_message_list_data_t* pData;
	xui_message_list_data_t tNew;
	xui_message_node_data_t* arrOldNodes;
	int i;
	int iRet;
	if ( (iCount < 0) || (iCount > 0 && pNodes == NULL) ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiMessageListGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( (uint64_t)iCount > UINT64_MAX - pData->iNextAccessibleId ) return XUI_DOC_ERROR_LIMIT;
	memset(&tNew, 0, sizeof(tNew));
	iRet = __xuiMessageInitNodeIndex(&tNew);
	if ( iRet == XUI_OK ) iRet = __xuiMessageReserve(&tNew, iCount);
	if ( iRet != XUI_OK ) {
		__xuiMessageDestroyTemporaryData(&tNew);
		return iRet;
	}
	for ( i = 0; i < iCount; i++ ) {
		iRet = __xuiMessageCopyNode(&tNew.arrNodes[i], &pNodes[i]);
		if ( iRet != XUI_OK ) {
			tNew.iNodeCount = i;
			__xuiMessageDestroyTemporaryData(&tNew);
			return iRet;
		}
		tNew.iNodeCount = i + 1;
		tNew.arrNodes[i].iAccessibleId = pData->iNextAccessibleId + (uint64_t)i + 1u;
		iRet = __xuiMessageIndexNodeId(&tNew, i);
		if ( iRet != XUI_OK ) {
			__xuiMessageDestroyTemporaryData(&tNew);
			return iRet;
		}
	}
	iRet = __xuiMessageCancelPointer(pWidget, pData);
	if ( iRet != XUI_OK ) {
		__xuiMessageDestroyTemporaryData(&tNew);
		return iRet;
	}
    bool complete=false;iRet=__xuiMessagePayloadPrepare(pWidget,pData,&complete);
    if(iRet!=XUI_OK || !complete){__xuiMessageDestroyTemporaryData(&tNew);return iRet==XUI_STATUS_DEFERRED ? XUI_ERROR_BUSY:iRet;}
	arrOldNodes = pData->arrNodes;
	__xuiMessageClearData(pData);
	if ( arrOldNodes != NULL ) xrtFree(arrOldNodes);
	if ( pData->mapNodeIds.ValueSize != 0 ) xrtMapUnit(&pData->mapNodeIds);
	pData->arrNodes = tNew.arrNodes;
	pData->mapNodeIds = tNew.mapNodeIds;
	pData->iNodeCount = tNew.iNodeCount;
	pData->iNodeCapacity = tNew.iNodeCapacity;
	pData->iNextAccessibleId += (uint64_t)iCount;
	iRet = __xuiMessageInvalidate(pWidget, pData);
	if ( iRet == XUI_OK && pData->bAutoScroll ) iRet = xuiMessageListScrollToEnd(pWidget);
	if ( iRet == XUI_OK ) xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	return iRet;
}
XUI_API int xuiMessageListSetNodes(xui_widget pWidget,const xui_message_node_t* pNodes,int iCount)
{
    xui_message_list_data_t* data=__xuiMessageListGetData(pWidget);
    if(!data)return XUI_ERROR_INVALID_ARGUMENT;
    if(data->iCacheActivity)return XUI_ERROR_BUSY;
    xui_call_scope_t scope={0};int status=xuiCallScopeBegin(pWidget->pContext,&scope);
    if(status!=XUI_OK)return status;
    data->iCacheActivity=1;status=xuiMessageListSetNodesImpl(pWidget,pNodes,iCount);data->iCacheActivity=0;
    xerror* error=xrtTakeError();return xuiInternalCallScopeEndRestored(&scope,status,error);
}


static int xuiMessageListAddNodeImpl(xui_widget pWidget, const xui_message_node_t* pNode)
{
	xui_message_list_data_t* pData;
	int bFollowEnd;
	int iRet;
	if ( pNode == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	pData = __xuiMessageListGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iNodeCount == INT_MAX ) return XUI_DOC_ERROR_LIMIT;
	if ( pData->iNextAccessibleId == UINT64_MAX ) return XUI_DOC_ERROR_LIMIT;
	bFollowEnd = __xuiMessageShouldFollowEnd(pData);
	iRet = __xuiMessageReserve(pData, pData->iNodeCount + 1);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiMessageCopyNode(&pData->arrNodes[pData->iNodeCount], pNode);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiMessageIndexNodeId(pData, pData->iNodeCount);
	if ( iRet != XUI_OK ) {
		__xuiMessageFreeNode(pData, &pData->arrNodes[pData->iNodeCount]);
		return iRet;
	}
	pData->arrNodes[pData->iNodeCount].iAccessibleId = ++pData->iNextAccessibleId;
	pData->iNodeCount++;
	__xuiMessageDirtyNode(pData, pData->iNodeCount - 1);
	iRet = __xuiMessageInvalidate(pWidget, pData);
	if ( iRet == XUI_OK && bFollowEnd && pData->bAutoScroll ) iRet = xuiMessageListScrollToEnd(pWidget);
	if ( iRet == XUI_OK ) xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	return iRet;
}
XUI_API int xuiMessageListAddNode(xui_widget pWidget,const xui_message_node_t* pNode)
{
    xui_message_list_data_t* data=__xuiMessageListGetData(pWidget);
    if(!data)return XUI_ERROR_INVALID_ARGUMENT;
    if(data->iCacheActivity)return XUI_ERROR_BUSY;
    xui_call_scope_t scope={0};int status=xuiCallScopeBegin(pWidget->pContext,&scope);
    if(status!=XUI_OK)return status;
    data->iCacheActivity=1;status=xuiMessageListAddNodeImpl(pWidget,pNode);data->iCacheActivity=0;
    xerror* error=xrtTakeError();return xuiInternalCallScopeEndRestored(&scope,status,error);
}


static int __xuiMessageFindNodeById(const xui_message_list_data_t* pData, const char* sId)
{
	const int* pIndex;
	int i;
	if ( pData == NULL || sId == NULL ) return -1;
	XUI_MESSAGE_LIST_AUDIT_STEP(NodeIdLookup);
	if ( sId[0] != 0 && pData->mapNodeIds.ValueSize != 0 ) {
		pIndex = (const int*)xrtMapConstGet(&pData->mapNodeIds,
			xuiXrtBytes(sId, strlen(sId)));
		if ( pIndex == NULL ) return -1;
		if ( *pIndex >= 0 && *pIndex < pData->iNodeCount &&
		     strcmp(__xuiMessageText(pData->arrNodes[*pIndex].sId), sId) == 0 )
			return *pIndex;
	}
	for ( i = 0; i < pData->iNodeCount; i++ ) {
		XUI_MESSAGE_LIST_AUDIT_STEP(NodeIdScan);
		if ( strcmp(__xuiMessageText(pData->arrNodes[i].sId), sId) == 0 ) return i;
	}
	return -1;
}

typedef struct xui_message_callback_update_t {
    xui_call_scope_t scope;
    xui_message_document_binding_t* binding;
    xui_callback_owner_t previous;
    xrtownershipscope mutation;
} xui_message_callback_update_t;
static int __xuiMessageCallbackUpdateBegin(xui_widget widget,const char* id,bool has,
    const xui_callback_owner_t* incoming,unsigned bit,xui_message_callback_update_t* update)
{
    if(!id || !xuiInternalCallbackOwnerValid(incoming) || (!has && incoming && incoming->onHold))return XUI_ERROR_INVALID_ARGUMENT;
    xui_message_list_data_t* data=__xuiMessageListGetData(widget);if(!data)return XUI_ERROR_INVALID_ARGUMENT;
    int status=xuiCallScopeBegin(widget->pContext,&update->scope);if(status!=XUI_OK)return status;
    int index=__xuiMessageFindNodeById(data,id);xui_message_document_binding_t* binding=index<0 ? NULL:data->arrNodes[index].pDocumentBinding;
    if(!binding || binding->bRetiring || binding->iCallbackActivity==UINT_MAX){
        xerror* first=xrtTakeError();status=xuiInternalCallScopeEndOutcome(&update->scope,!binding ? XUI_ERROR_NOT_FOUND:XUI_ERROR_BUSY,&first);xrtSetErrorTake(first);return status;
    }
    xrtownershipscope mutation={0};if(!xrtOwnershipMutationBegin(&mutation)){abort();}
    ++binding->iCallbackActivity;if(!xrtOwnershipScopeEnd(&mutation)){abort();}
    xui_callback_owner_t candidate=incoming ? *incoming:(xui_callback_owner_t){0};
    bool held=false;status=xuiInternalCallbackHoldFresh(&candidate,&held);
    if(status==XUI_OK && (!xuiInternalWidgetIsValid(widget) || binding->bRetiring || widget->pContext->bCloseRequested ||
       binding->iIndex<0 || binding->iIndex>=data->iNodeCount || data->arrNodes[binding->iIndex].pDocumentBinding!=binding))status=XUI_ERROR_INVALID_STATE;
    if(status==XUI_OK && !xrtOwnershipMutationBegin(&update->mutation))status=XUI_ERROR_INVALID_STATE;
    if(status==XUI_OK){
        xui_callback_owner_t* slot=bit==1 ? &binding->tActivateOwner:&binding->tTaskOwner;
        update->previous=*slot;*slot=candidate;update->binding=binding;return XUI_OK;
    }
    xerror* first=xrtTakeError();xuiInternalCallScopeRecordOutcome(&update->scope,status,first);
    if(held){int cleanup=xuiInternalCallbackOwnerDropOutcome(widget->pContext,&candidate,status,first);xuiInternalContextCleanupOutcome(widget->pContext,cleanup,&status,&first);}
    if(!xrtOwnershipMutationBegin(&mutation)){abort();}--binding->iCallbackActivity;if(!xrtOwnershipScopeEnd(&mutation)){abort();}
    status=xuiInternalCallScopeEndOutcome(&update->scope,status,&first);xrtSetErrorTake(first);return status;
}
static int __xuiMessageCallbackUpdateEnd(xui_message_callback_update_t* update)
{
    if(!xrtOwnershipScopeEnd(&update->mutation))abort();
    xui_message_document_binding_t* binding=update->binding;xui_context context=binding->pList->pContext;
    int status=XUI_OK;xerror* first=xrtTakeError();if(first)status=XUI_ERROR_CALLBACK_FAILED;
    xuiInternalCallScopeRecordOutcome(&update->scope,status,first);
    int cleanup=xuiInternalCallbackOwnerDropOutcome(context,&update->previous,status,first);
    xuiInternalContextCleanupOutcome(context,cleanup,&status,&first);
    xrtownershipscope mutation={0};if(!xrtOwnershipMutationBegin(&mutation)){abort();}
    --binding->iCallbackActivity;if(!xrtOwnershipScopeEnd(&mutation)){abort();}
    status=xuiInternalCallScopeEndOutcome(&update->scope,status,&first);xrtSetErrorTake(first);return status;
}
XUI_API int xuiMessageListSetNodeDocumentActivateOwned(xui_widget widget,const char* id,
    xui_doc_view_activate_owned_proc callback,void* user,const xui_callback_owner_t* owner)
{
    xui_message_callback_update_t update={0};int status=__xuiMessageCallbackUpdateBegin(widget,id,callback!=NULL,owner,1,&update);if(status!=XUI_OK)return status;
    update.binding->onActivateOwned=callback;update.binding->pActivateUser=user;update.binding->tDesc.onActivate=NULL;
    return __xuiMessageCallbackUpdateEnd(&update);
}
XUI_API int xuiMessageListSetNodeDocumentTaskToggleOwned(xui_widget widget,const char* id,
    xui_doc_task_toggle_proc callback,void* user,const xui_callback_owner_t* owner)
{
    xui_message_callback_update_t update={0};int status=__xuiMessageCallbackUpdateBegin(widget,id,callback!=NULL,owner,2,&update);if(status!=XUI_OK)return status;
    update.binding->tDesc.onTaskToggle=callback;update.binding->pTaskUser=user;update.binding->bTaskOwned=callback!=NULL;
    return __xuiMessageCallbackUpdateEnd(&update);
}
static void __xuiMessagePublishDocument(xui_message_list_data_t* pData, int iIndex,
	xui_message_document_binding_t* pBinding)
{
	xui_message_node_data_t* pNode = &pData->arrNodes[iIndex];
	xui_message_document_binding_t* pOld = pNode->pDocumentBinding;
	xui_message_document_binding_t** ppLink = &pData->pFirstDocument;
	if ( pBinding == pOld ) return;
	/* Keep the sparse chain in row order and update it with the active binding. */
	while ( *ppLink != NULL && (*ppLink)->iIndex < iIndex )
		ppLink = &(*ppLink)->pNextDocument;
	xui_message_document_binding_t* pNext = pOld ? pOld->pNextDocument : *ppLink;
	if ( pOld != NULL ) pOld->pNextDocument = NULL;
	if ( pBinding != NULL ) pBinding->pNextDocument = pNext;
	*ppLink = pBinding ? pBinding : pNext;
	pNode->pDocumentBinding = pBinding;
	pNode->pWorkBinding = pOld;
}

static int xuiMessageListSetNodeDocumentImpl(xui_widget pWidget, const char* sId,
	const xui_message_document_desc_t* pDesc)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	xui_message_document_binding_t* pBinding = NULL;
	xui_message_document_binding_t* pOld;
	xui_doc_renderer_desc_t tRendererDesc;
	xui_document_snapshot pSnapshot = NULL;
	float fOldScroll;
	int iOldChanges;
	int iIndex;
	int bSelectionAffected;
	int iRet;
	if ( pData == NULL || sId == NULL ||
	     (pDesc != NULL && (pDesc->iSize != sizeof(*pDesc) || pDesc->pDocument == NULL ||
	     (pDesc->tRenderer.iSize != 0 && pDesc->tRenderer.iSize != sizeof(pDesc->tRenderer)))) )
		return XUI_ERROR_INVALID_ARGUMENT;
	iIndex = __xuiMessageFindNodeById(pData, sId);
	if ( iIndex < 0 ) return XUI_ERROR_NOT_FOUND;
    xui_message_node_data_t* node=&pData->arrNodes[iIndex];
    iRet=__xuiMessageFreeDocumentBinding(&node->pWorkBinding);
    if(iRet!=XUI_OK || node->pWorkBinding)return iRet==XUI_STATUS_DEFERRED ? XUI_ERROR_BUSY:iRet;
	if ( pDesc != NULL ) {
		pBinding = (xui_message_document_binding_t*)calloc(1, sizeof(*pBinding));
		if ( pBinding == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
        node->pWorkBinding=pBinding;
		pBinding->pList = pWidget;
		pBinding->iIndex = iIndex;
		iRet=doc_document_hold(pDesc->pDocument);if(iRet!=XUI_OK)return iRet;
		pBinding->pDocument = pDesc->pDocument;
		pBinding->tDesc = *pDesc;
		__xuiMessageDocumentRendererDesc(pBinding, pData, &tRendererDesc);
		pBinding->pResolvedFont = tRendererDesc.tFonts.normal;
		pBinding->iResolvedTextColor = tRendererDesc.iTextColor;
		iRet = xuiDocumentRendererCreate(xuiWidgetGetContext(pWidget), &tRendererDesc, &pBinding->pRenderer);
		if ( iRet == XUI_OK ) iRet = xuiDocumentAcquireSnapshot(pBinding->pDocument, &pSnapshot);
		if ( iRet == XUI_OK ) iRet = xuiDocumentRendererSetSnapshot(pBinding->pRenderer, pSnapshot, NULL);
		if ( pSnapshot != NULL ) xuiDocumentSnapshotRelease(pSnapshot);
        if ( iRet == XUI_OK ) iRet = doc_subscribe_native(pBinding->pDocument,
			__xuiMessageDocumentChanged, pBinding, &pBinding->iSubscription);
        if(iRet!=XUI_OK)return iRet;
	}
	pOld = pData->arrNodes[iIndex].pDocumentBinding;
	fOldScroll = pData->fScrollY;
	iOldChanges = pData->iChangeCount;
	message_text_change_span textBefore = message_text_changes_begin(pWidget, pData, -1);
	__xuiMessagePublishDocument(pData, iIndex, pBinding);
	__xuiMessageInvalidateNodeTextLayout(&pData->arrNodes[iIndex]);
	iRet = __xuiMessageInvalidateAfterNodeUpdate(pWidget, pData, iIndex);
	if ( iRet != XUI_OK ) {
        xerror* primary=xrtTakeError();xui_cleanup_prefix_t prefix={0};
        (void)xuiInternalCleanupPrefixBegin(pWidget->pContext,&prefix,iRet,primary);
		__xuiMessagePublishDocument(pData, iIndex, pOld);
        /* Failed candidate remains a real draft until checked retirement. */
		__xuiMessageInvalidateNodeTextLayout(&pData->arrNodes[iIndex]);
		__xuiMessageDirtyNode(pData, iIndex);
		(void)__xuiMessageLayoutNodes(pWidget, pData);
		pData->fScrollY = fOldScroll;
		pData->iChangeCount = iOldChanges;
		(void)xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
        xrtErrorFree(xrtTakeError());(void)xuiInternalCleanupPrefixEnd(&prefix);xrtSetErrorTake(primary);
		return iRet;
	}
	if ( pData->iPressedTaskNode != 0 &&
	     pData->iPressedTaskMessage == iIndex ) {
		(void)__xuiMessageCancelPointer(pWidget, pData);
	}
	bSelectionAffected = pData->iSelectionAnchorNode >= 0 && pData->iSelectionActiveNode >= 0 &&
	     ((iIndex >= pData->iSelectionAnchorNode && iIndex <= pData->iSelectionActiveNode) ||
	      (iIndex >= pData->iSelectionActiveNode && iIndex <= pData->iSelectionAnchorNode));
	if ( pData->iTableSelectionNode == iIndex ) bSelectionAffected = 1;
	if ( bSelectionAffected ) {
		__xuiMessageSetTextSelection(pData, -1, 0, -1, 0);
		/* A replaced body is not the sender for its predecessor's selection. */
#ifdef _WIN32
		pData->arrNodes[iIndex].iPreviousTextStart = pData->arrNodes[iIndex].iPreviousTextEnd = -1;
#endif
		message_text_changes_end(pWidget, pData, textBefore, -1);
	}
	if ( bSelectionAffected || pData->iDocumentSelectionNode == iIndex ) {
		pData->iDocumentSelectionNode = -1;
		(void)__xuiMessageCancelPointer(pWidget, pData);
	}
	if ( pOld != NULL && pData->tPendingDocumentAnchor.pBinding == pOld ) {
		xrtFree(pData->tPendingDocumentAnchor.arrMeasuredPrefix);
		memset(&pData->tPendingDocumentAnchor, 0,
			sizeof(pData->tPendingDocumentAnchor));
	}
	__xuiMessageAccessibleClearText(&pData->arrNodes[iIndex]);
	__xuiMessageRevokeBodyText(&pData->arrNodes[iIndex]);
    iRet=__xuiMessageFreeDocumentBinding(&node->pWorkBinding);
    if(iRet!=XUI_OK || node->pWorkBinding)return iRet==XUI_STATUS_DEFERRED ? XUI_ERROR_BUSY:iRet;
	if ( bSelectionAffected ) xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_VALUE_CHANGED);
	return XUI_OK;
}
XUI_API int xuiMessageListSetNodeDocument(xui_widget pWidget,const char* sId,const xui_message_document_desc_t* pDesc)
{
    xui_message_list_data_t* data=__xuiMessageListGetData(pWidget);
    if(!data)return XUI_ERROR_INVALID_ARGUMENT;
    if(data->iCacheActivity)return XUI_ERROR_BUSY;
    xui_call_scope_t scope={0};int status=xuiCallScopeBegin(pWidget->pContext,&scope);
    if(status!=XUI_OK)return status;
    data->iCacheActivity=1;status=xuiMessageListSetNodeDocumentImpl(pWidget,sId,pDesc);data->iCacheActivity=0;
    xerror* error=xrtTakeError();return xuiInternalCallScopeEndRestored(&scope,status,error);
}


XUI_API xui_document xuiMessageListGetNodeDocument(xui_widget pWidget, const char* sId)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	int iIndex = __xuiMessageFindNodeById(pData, sId);
	return iIndex < 0 || pData->arrNodes[iIndex].pDocumentBinding == NULL ? NULL :
		pData->arrNodes[iIndex].pDocumentBinding->pDocument;
}

#if XUI_ENABLE_WEBVIEW
XUI_API int xuiMessageListSetNodeWebProvider(xui_widget widget, const char* id,
    xui_doc_web_provider provider)
{
    xui_message_list_data_t* data = __xuiMessageListGetData(widget);
    if (!data || !id) return XUI_ERROR_INVALID_ARGUMENT;
    int index = __xuiMessageFindNodeById(data, id);
    if (index < 0 || !data->arrNodes[index].pDocumentBinding) return XUI_ERROR_NOT_FOUND;
    xui_message_document_binding_t* binding = data->arrNodes[index].pDocumentBinding;
    if (data->iCacheActivity || binding->bRetiring || binding->pWorkRenderer || !binding->pRenderer)
        return XUI_ERROR_BUSY;
    xui_call_scope_t scope = {0};
    int status = xuiCallScopeBegin(widget->pContext, &scope);
    if (status != XUI_OK) return status;
    if (binding->pRenderer->web_provider != provider) {
        data->iCacheActivity = 1;
        status = doc_render_set_web_provider(binding->pRenderer, provider,
            __xuiMessageWebObjectsChanged, binding);
        data->iCacheActivity = 0;
        if (status == XUI_OK) __xuiMessageWebObjectsChanged(binding);
    }
    xerror* error = xrtTakeError();
    return xuiInternalCallScopeEndRestored(&scope, status, error);
}
#endif

XUI_API int xuiMessageListGetNodeDocumentRenderStats(xui_widget pWidget,
	const char* sId, xui_doc_renderer_stats_t* pStats)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	int iIndex;
	if ( pData == NULL || sId == NULL || pStats == NULL ||
	     pStats->iSize != sizeof(*pStats) ) return XUI_ERROR_INVALID_ARGUMENT;
	iIndex = __xuiMessageFindNodeById(pData, sId);
	if ( iIndex < 0 || pData->arrNodes[iIndex].pDocumentBinding == NULL )
		return XUI_ERROR_NOT_FOUND;
	if ( pData->arrNodes[iIndex].pDocumentBinding->bRetiring ) return XUI_ERROR_BUSY;
	return xuiDocumentRendererGetStats(
		pData->arrNodes[iIndex].pDocumentBinding->pRenderer, pStats);
}

static int __xuiMessageInvalidateNodeDocumentLayout(xui_widget pWidget,
	const char* sId, int bFonts)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	xui_message_document_anchor_t tAnchor;
	int iIndex;
	int iRet;
	if ( pData == NULL || sId == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iIndex = __xuiMessageFindNodeById(pData, sId);
	if ( iIndex < 0 || pData->arrNodes[iIndex].pDocumentBinding == NULL )
		return XUI_ERROR_NOT_FOUND;
	if ( pData->tPendingDocumentAnchor.pBinding == NULL ) {
		__xuiMessageCaptureDocumentAnchor(pWidget, pData,
			xuiWidgetGetContentRect(pWidget), &tAnchor, 1);
		if ( tAnchor.pBinding == pData->arrNodes[iIndex].pDocumentBinding )
			pData->tPendingDocumentAnchor = tAnchor;
		else xrtFree(tAnchor.arrMeasuredPrefix);
	}
	iRet = bFonts ? xuiDocumentRendererInvalidateFonts(
		pData->arrNodes[iIndex].pDocumentBinding->pRenderer) :
		xuiDocumentRendererInvalidateObjects(
			pData->arrNodes[iIndex].pDocumentBinding->pRenderer);
	if ( iRet != XUI_OK ) {
		xrtFree(pData->tPendingDocumentAnchor.arrMeasuredPrefix);
		memset(&pData->tPendingDocumentAnchor, 0, sizeof(pData->tPendingDocumentAnchor));
		return iRet;
	}
	__xuiMessageDirtyNode(pData, iIndex);
	pData->iChangeCount++;
	return xuiWidgetInvalidate(pWidget,
		XUI_WIDGET_DIRTY_LAYOUT | XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiMessageListInvalidateNodeDocumentObjects(xui_widget pWidget,
	const char* sId)
{
	return __xuiMessageInvalidateNodeDocumentLayout(pWidget, sId, 0);
}

XUI_API int xuiMessageListInvalidateNodeDocumentFonts(xui_widget pWidget,
	const char* sId)
{
	return __xuiMessageInvalidateNodeDocumentLayout(pWidget, sId, 1);
}

XUI_API int xuiMessageListHitNodeDocument(xui_widget pWidget, const char* sId,
	double fWorldX, double fWorldY, xui_doc_position_t* pPosition)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	int iIndex;
	if ( pData == NULL || sId == NULL || pPosition == NULL )
		return XUI_ERROR_INVALID_ARGUMENT;
	iIndex = __xuiMessageFindNodeById(pData, sId);
	if ( iIndex < 0 ) return XUI_ERROR_NOT_FOUND;
	return __xuiMessageHitDocument(pWidget, pData, iIndex, fWorldX, fWorldY, 0, pPosition);
}

XUI_API int xuiMessageListGetNodeDocumentSelection(xui_widget pWidget, const char* sId,
	xui_doc_range_t* pRange)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	int iIndex;
	if ( pData == NULL || sId == NULL || pRange == NULL )
		return XUI_ERROR_INVALID_ARGUMENT;
	iIndex = __xuiMessageFindNodeById(pData, sId);
	if ( iIndex < 0 || pData->arrNodes[iIndex].pDocumentBinding == NULL ) return XUI_ERROR_NOT_FOUND;
	return __xuiMessageDocumentSelectionRange(pData, iIndex, pRange);
}

XUI_API int xuiMessageListSetNodeDocumentTableSelection(xui_widget pWidget,
	const char* sId, const xui_doc_table_selection_t* pSelection)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	int iIndex;
	if ( pData == NULL || sId == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iIndex = __xuiMessageFindNodeById(pData, sId);
	if ( iIndex < 0 ) return XUI_ERROR_NOT_FOUND;
	return __xuiMessageSetDocumentTableSelectionAt(pWidget, pData,
		iIndex, pSelection, 0);
}

XUI_API int xuiMessageListGetNodeDocumentTableSelection(xui_widget pWidget,
	const char* sId, xui_doc_table_selection_t* pResult)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	int iIndex;
	if ( pData == NULL || sId == NULL || pResult == NULL ||
	     pResult->iSize != sizeof(*pResult) ) return XUI_ERROR_INVALID_ARGUMENT;
	iIndex = __xuiMessageFindNodeById(pData, sId);
	if ( iIndex < 0 || pData->arrNodes[iIndex].pDocumentBinding == NULL ||
	     pData->iTableSelectionNode != iIndex ||
	     pData->tTableSelection.iTableId == 0 ) return XUI_ERROR_NOT_FOUND;
	*pResult = pData->tTableSelection;
	return XUI_OK;
}

static int __xuiMessageBodyObserved(const xui_message_list_data_t* pData, const char* sBody)
{
	for ( const xui_message_node_scope_t* pScope = pData->pNodeScope;
	      pScope != NULL; pScope = pScope->pPrevious ) {
		if ( pScope->pNode->sText == sBody ) return 1;
	}
	return 0;
}

static int __xuiMessageAppendBody(xui_message_list_data_t* pData,
	xui_message_node_data_t* pNode, const char* sText)
{
	const size_t iMaximum = (size_t)INT_MAX + 1u;
	size_t iOldLength = (size_t)pNode->iTextLength;
	size_t iAddLength = strlen(sText);
	size_t iCapacity = pNode->iTextCapacity;
	size_t iRequired;
	char* sNew;

	if ( iAddLength > (size_t)INT_MAX - iOldLength ) return XUI_ERROR_LIMIT_EXCEEDED;
	iRequired = iOldLength + iAddLength + 1u;
	if ( iRequired <= iCapacity && !__xuiMessageBodyObserved(pData, pNode->sText) ) {
		/* The suffix may borrow bytes from the existing body. */
		memmove(pNode->sText + iOldLength, sText, iAddLength + 1u);
	} else {
		if ( iCapacity < iRequired ) {
			if ( iCapacity < 32u ) iCapacity = 32u;
			else iCapacity = iCapacity <= iMaximum / 2u ? iCapacity * 2u : iMaximum;
			if ( iCapacity < iRequired ) iCapacity = iRequired;
		}
		sNew = (char*)xrtMalloc(iCapacity);
		if ( sNew == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
		memcpy(sNew, pNode->sText, iOldLength);
		memcpy(sNew + iOldLength, sText, iAddLength + 1u);
		__xuiMessageReleaseText(pData, pNode->sText);
		pNode->sText = sNew;
		pNode->iTextCapacity = (uint32_t)iCapacity;
	}
	pNode->iTextLength = (int)(iRequired - 1u);
	return XUI_OK;
}

static int __xuiMessageInvalidateAfterNodeUpdate(xui_widget pWidget, xui_message_list_data_t* pData, int iIndex)
{
	int bFollowEnd;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bFollowEnd = __xuiMessageShouldFollowEnd(pData);
	__xuiMessageDirtyNode(pData, iIndex);
	iRet = __xuiMessageInvalidate(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	if ( bFollowEnd && pData->bAutoScroll ) return xuiMessageListScrollToEnd(pWidget);
	return XUI_OK;
}

static void __xuiMessageClampNodeSelection(xui_message_list_data_t* pData, int iIndex)
{
	const xui_message_node_data_t* pNode = &pData->arrNodes[iIndex];
	const char* sText = __xuiMessageText(pNode->sText);
	int iLength = pNode->iTextLength;
	if ( pData->iSelectionAnchorNode == iIndex )
		pData->iSelectionAnchorOffset = xuiInternalTextGraphemeClamp(sText, iLength, pData->iSelectionAnchorOffset);
	if ( pData->iSelectionActiveNode == iIndex )
		pData->iSelectionActiveOffset = xuiInternalTextGraphemeClamp(sText, iLength, pData->iSelectionActiveOffset);
}

static int xuiMessageListUpdateNodeTextImpl(xui_widget pWidget, const char* sId, const char* sText)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	xui_message_node_data_t* pNode;
	int iIndex;
	int iLength;
	int iRet;
	if ( pData == NULL || sId == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iIndex = __xuiMessageFindNodeById(pData, sId);
	if ( iIndex < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	pNode = &pData->arrNodes[iIndex];
	iRet = __xuiMessageStringLength(sText, &iLength);
	if ( iRet != XUI_OK ) return iRet;
	if ( iLength == pNode->iTextLength &&
	     memcmp(__xuiMessageText(pNode->sText), __xuiMessageText(sText), (size_t)iLength) == 0 ) return XUI_OK;
	message_text_change_span before = message_text_changes_begin(pWidget, pData, iIndex);
	iRet = __xuiMessageReplaceBody(pData, pNode, sText, iLength);
	if ( iRet != XUI_OK ) return iRet;
	__xuiMessageInvalidateNodeTextLayout(pNode);
	__xuiMessageClampNodeSelection(pData, iIndex);
	message_text_changes_end(pWidget, pData, before, iIndex);
	return __xuiMessageInvalidateAfterNodeUpdate(pWidget, pData, iIndex);
}
XUI_API int xuiMessageListUpdateNodeText(xui_widget pWidget,const char* sId,const char* sText)
{
    xui_message_list_data_t* data=__xuiMessageListGetData(pWidget);
    if(!data)return XUI_ERROR_INVALID_ARGUMENT;
    if(data->iCacheActivity)return XUI_ERROR_BUSY;
    xui_call_scope_t scope={0};int status=xuiCallScopeBegin(pWidget->pContext,&scope);
    if(status!=XUI_OK)return status;
    data->iCacheActivity=1;status=xuiMessageListUpdateNodeTextImpl(pWidget,sId,sText);data->iCacheActivity=0;
    xerror* error=xrtTakeError();return xuiInternalCallScopeEndRestored(&scope,status,error);
}


static int xuiMessageListAppendNodeTextImpl(xui_widget pWidget, const char* sId, const char* sText)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	int iIndex;
	int iRet;
	if ( pData == NULL || sId == NULL || sText == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iIndex = __xuiMessageFindNodeById(pData, sId);
	if ( iIndex < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( sText[0] == 0 ) return XUI_OK;
	message_text_change_span before = message_text_changes_begin(pWidget, pData, iIndex);
	iRet = __xuiMessageAppendBody(pData, &pData->arrNodes[iIndex], sText);
	if ( iRet != XUI_OK ) return iRet;
	if ( pData->arrNodes[iIndex].pDocumentBinding == NULL )
		__xuiMessageRevokeBodyText(&pData->arrNodes[iIndex]);
	__xuiMessageInvalidateNodeTextLayout(&pData->arrNodes[iIndex]);
	__xuiMessageClampNodeSelection(pData, iIndex);
	message_text_changes_end(pWidget, pData, before, iIndex);
	return __xuiMessageInvalidateAfterNodeUpdate(pWidget, pData, iIndex);
}
XUI_API int xuiMessageListAppendNodeText(xui_widget pWidget,const char* sId,const char* sText)
{
    xui_message_list_data_t* data=__xuiMessageListGetData(pWidget);
    if(!data)return XUI_ERROR_INVALID_ARGUMENT;
    if(data->iCacheActivity)return XUI_ERROR_BUSY;
    xui_call_scope_t scope={0};int status=xuiCallScopeBegin(pWidget->pContext,&scope);
    if(status!=XUI_OK)return status;
    data->iCacheActivity=1;status=xuiMessageListAppendNodeTextImpl(pWidget,sId,sText);data->iCacheActivity=0;
    xerror* error=xrtTakeError();return xuiInternalCallScopeEndRestored(&scope,status,error);
}


static int xuiMessageListSetNodeTitleImpl(xui_widget pWidget, const char* sId, const char* sTitle)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	int iIndex;
	int iRet;
	if ( pData == NULL || sId == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iIndex = __xuiMessageFindNodeById(pData, sId);
	if ( iIndex < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( strcmp(__xuiMessageText(pData->arrNodes[iIndex].sTitle),
		__xuiMessageText(sTitle)) == 0 ) return XUI_OK;
	iRet = __xuiMessageReplace(pData, &pData->arrNodes[iIndex].sTitle, sTitle);
	if ( iRet != XUI_OK ) return iRet;
	pData->arrNodes[iIndex].sTitleLayoutSource = NULL;
	return __xuiMessageInvalidateAfterNodeUpdate(pWidget, pData, iIndex);
}
XUI_API int xuiMessageListSetNodeTitle(xui_widget pWidget,const char* sId,const char* sTitle)
{
    xui_message_list_data_t* data=__xuiMessageListGetData(pWidget);
    if(!data)return XUI_ERROR_INVALID_ARGUMENT;
    if(data->iCacheActivity)return XUI_ERROR_BUSY;
    xui_call_scope_t scope={0};int status=xuiCallScopeBegin(pWidget->pContext,&scope);
    if(status!=XUI_OK)return status;
    data->iCacheActivity=1;status=xuiMessageListSetNodeTitleImpl(pWidget,sId,sTitle);data->iCacheActivity=0;
    xerror* error=xrtTakeError();return xuiInternalCallScopeEndRestored(&scope,status,error);
}


static int xuiMessageListSetNodeCollapsedImpl(xui_widget pWidget, const char* sId, int bCollapsed)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	int iIndex, iOld, iRet;
	if ( pData == NULL || sId == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iIndex = __xuiMessageFindNodeById(pData, sId);
	if ( iIndex < 0 || pData->arrNodes[iIndex].iType != XUI_MESSAGE_NODE_AUXILIARY ) return XUI_ERROR_INVALID_ARGUMENT;
	iOld = (pData->arrNodes[iIndex].iFlags & XUI_MESSAGE_NODE_FLAG_COLLAPSED) != 0;
	if ( iOld == (bCollapsed != 0) ) return XUI_OK;
	message_text_change_span before = message_text_changes_begin(pWidget, pData, iIndex);
	__xuiMessageRevokeBodyText(&pData->arrNodes[iIndex]);
	if ( bCollapsed ) pData->arrNodes[iIndex].iFlags |= XUI_MESSAGE_NODE_FLAG_COLLAPSED;
	else pData->arrNodes[iIndex].iFlags &= ~XUI_MESSAGE_NODE_FLAG_COLLAPSED;
	message_text_changes_end(pWidget, pData, before, iIndex);
	iRet = __xuiMessageInvalidateAfterNodeUpdate(pWidget, pData, iIndex);
	if ( iRet == XUI_OK && iOld != (bCollapsed != 0) )
		__xuiMessageAccessibleFoldChanged(pWidget, &pData->arrNodes[iIndex]);
	return iRet;
}
XUI_API int xuiMessageListSetNodeCollapsed(xui_widget pWidget,const char* sId,int bCollapsed)
{
    xui_message_list_data_t* data=__xuiMessageListGetData(pWidget);
    if(!data)return XUI_ERROR_INVALID_ARGUMENT;
    if(data->iCacheActivity)return XUI_ERROR_BUSY;
    xui_call_scope_t scope={0};int status=xuiCallScopeBegin(pWidget->pContext,&scope);
    if(status!=XUI_OK)return status;
    data->iCacheActivity=1;status=xuiMessageListSetNodeCollapsedImpl(pWidget,sId,bCollapsed);data->iCacheActivity=0;
    xerror* error=xrtTakeError();return xuiInternalCallScopeEndRestored(&scope,status,error);
}


XUI_API int xuiMessageListGetNodeCollapsed(xui_widget pWidget, const char* sId)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	int iIndex;
	if ( pData == NULL || sId == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iIndex = __xuiMessageFindNodeById(pData, sId);
	if ( iIndex < 0 || pData->arrNodes[iIndex].iType != XUI_MESSAGE_NODE_AUXILIARY ) return XUI_ERROR_INVALID_ARGUMENT;
	return (pData->arrNodes[iIndex].iFlags & XUI_MESSAGE_NODE_FLAG_COLLAPSED) ? 1 : 0;
}

static int xuiMessageListClearImpl(xui_widget pWidget)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = __xuiMessageCancelPointer(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
    bool complete=false;iRet=__xuiMessagePayloadPrepare(pWidget,pData,&complete);
    if(iRet!=XUI_OK || !complete)return iRet==XUI_STATUS_DEFERRED ? XUI_ERROR_BUSY:iRet;
	__xuiMessageClearData(pData);
	iRet = __xuiMessageInvalidate(pWidget, pData);
	if ( iRet == XUI_OK ) xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	return iRet;
}
XUI_API int xuiMessageListClear(xui_widget pWidget)
{
    xui_message_list_data_t* data=__xuiMessageListGetData(pWidget);
    if(!data)return XUI_ERROR_INVALID_ARGUMENT;
    if(data->iCacheActivity)return XUI_ERROR_BUSY;
    xui_call_scope_t scope={0};int status=xuiCallScopeBegin(pWidget->pContext,&scope);
    if(status!=XUI_OK)return status;
    data->iCacheActivity=1;status=xuiMessageListClearImpl(pWidget);data->iCacheActivity=0;
    xerror* error=xrtTakeError();return xuiInternalCallScopeEndRestored(&scope,status,error);
}


XUI_API int xuiMessageListGetNodeCount(xui_widget pWidget)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	return (pData != NULL) ? pData->iNodeCount : 0;
}

XUI_API const xui_message_node_t* xuiMessageListGetNode(xui_widget pWidget, int iIndex)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	if ( pData == NULL || iIndex < 0 || iIndex >= pData->iNodeCount ) return NULL;
	pData->tPublicNode = __xuiMessagePublicNode(&pData->arrNodes[iIndex]);
	return &pData->tPublicNode;
}

XUI_API int xuiMessageListGetNodeDescriptor(xui_widget pWidget, int iIndex, xui_message_node_t* pNode)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	if ( pData == NULL || pNode == NULL || iIndex < 0 || iIndex >= pData->iNodeCount ) return XUI_ERROR_INVALID_ARGUMENT;
	*pNode = __xuiMessagePublicNode(&pData->arrNodes[iIndex]);
	return XUI_OK;
}

XUI_API int xuiMessageListSetSelected(xui_widget pWidget, int iIndex)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	int iOldSelected;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( iIndex < -1 || iIndex >= pData->iNodeCount ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->iSelected == iIndex ) return XUI_OK;
	iOldSelected = pData->iSelected;
	pData->iSelected = iIndex;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) {
		pData->iSelected = iOldSelected;
		return iRet;
	}
	pData->iSelectCount++;
	__xuiMessageQueueRowSelection(pWidget, pData, iOldSelected);
	return XUI_OK;
}

XUI_API int xuiMessageListGetSelected(xui_widget pWidget)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	return (pData != NULL) ? pData->iSelected : -1;
}

XUI_API int xuiMessageListGetHoverIndex(xui_widget pWidget)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	return (pData != NULL) ? pData->iHover : -1;
}

XUI_API int xuiMessageListGetNodeAt(xui_widget pWidget, float fX, float fY)
{
	return __xuiMessageGetIndexAtData(pWidget, __xuiMessageListGetData(pWidget), fX, fY);
}

XUI_API xui_rect_t xuiMessageListGetNodeRect(xui_widget widget,int index)
{
    xui_rect_t result={0};xui_message_list_data_t* data=__xuiMessageListGetData(widget);
    if(!data || index<0 || index>=data->iNodeCount || data->iCacheActivity)return result;
    xui_call_scope_t scope={0};int status=xuiCallScopeBegin(widget->pContext,&scope);if(status!=XUI_OK)return result;
    data->iCacheActivity=2;status=__xuiMessageLayoutNodes(widget,data);
    if(status==XUI_OK)result=data->arrNodes[index].tNodeRect;
    data->iCacheActivity=0;xerror* error=xrtTakeError();
    return xuiInternalCallScopeEndRestored(&scope,status,error)==XUI_OK ? result:(xui_rect_t){0};
}

XUI_API xui_rect_t xuiMessageListGetBubbleRect(xui_widget widget,int index)
{
    xui_rect_t result={0};xui_message_list_data_t* data=__xuiMessageListGetData(widget);
    if(!data || index<0 || index>=data->iNodeCount || data->iCacheActivity)return result;
    xui_call_scope_t scope={0};int status=xuiCallScopeBegin(widget->pContext,&scope);if(status!=XUI_OK)return result;
    data->iCacheActivity=2;status=__xuiMessageLayoutNodes(widget,data);
    if(status==XUI_OK)result=data->arrNodes[index].tBubbleRect;
    data->iCacheActivity=0;xerror* error=xrtTakeError();
    return xuiInternalCallScopeEndRestored(&scope,status,error)==XUI_OK ? result:(xui_rect_t){0};
}

XUI_API int xuiMessageListSetScroll(xui_widget pWidget, float fOffsetY)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	xui_rect_t tContent;
	int iRet;
	if ( pData == NULL || fOffsetY != fOffsetY ||
	     fOffsetY < -XUI_LAYOUT_UNBOUNDED || fOffsetY > XUI_LAYOUT_UNBOUNDED )
		return XUI_ERROR_INVALID_ARGUMENT;
	/* All rows in a cache pass must use the same scroll offset. */
	if ( pData->bRendering ) return XUI_ERROR_BUSY;
	iRet = __xuiMessageLayoutNodes(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	tContent = xuiWidgetGetContentRect(pWidget);
	/* A hidden conversation may still have the layout from its old width. */
	pData->bScrollPending = tContent.fW <= 0 || tContent.fH <= 0 || !xuiWidgetGetEffectiveVisible(pWidget);
	if ( pData->bScrollPending ) pData->fPendingScrollY = __xuiMessageMax(0.0f, fOffsetY);
	fOffsetY = __xuiMessageClamp(fOffsetY, 0.0f,
		__xuiMessageMax(0.0f, pData->fContentHeight - tContent.fH));
	if ( pData->fScrollY == fOffsetY ) return XUI_OK;
	pData->fScrollY = fOffsetY;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API float xuiMessageListGetScroll(xui_widget pWidget)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	return (pData != NULL) ? pData->fScrollY : 0.0f;
}

XUI_API int xuiMessageListScrollBy(xui_widget pWidget, float fDeltaY)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	if ( pData == NULL || fDeltaY != fDeltaY ||
	     fDeltaY < -XUI_LAYOUT_UNBOUNDED || fDeltaY > XUI_LAYOUT_UNBOUNDED ||
	     pData->fScrollY + fDeltaY != pData->fScrollY + fDeltaY )
		return XUI_ERROR_INVALID_ARGUMENT;
	return xuiMessageListSetScroll(pWidget, pData->fScrollY + fDeltaY);
}

XUI_API int xuiMessageListEnsureVisible(xui_widget pWidget, int iIndex)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	xui_rect_t tRect;
	float fOffsetY;
	int iRet;
	if ( pData == NULL || iIndex < 0 || iIndex >= pData->iNodeCount ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->bRendering ) return XUI_ERROR_BUSY;
	iRet = __xuiMessageLayoutNodes(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	tRect = pData->arrNodes[iIndex].tNodeRect;
	fOffsetY = __xuiMessageScrollOffsetToReveal(pWidget, pData->fScrollY, tRect.fY, tRect.fH);
	return fOffsetY == pData->fScrollY ? XUI_OK : xuiMessageListSetScroll(pWidget, fOffsetY);
}

XUI_API int xuiMessageListScrollToEnd(xui_widget pWidget)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	xui_rect_t tContent;
	float fOldScroll;
	float fEnd;
	int iPass;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->bRendering ) return XUI_ERROR_BUSY;
	fOldScroll = pData->fScrollY;
	iRet = __xuiMessageLayoutNodes(pWidget, pData);
	if ( iRet != XUI_OK ) return iRet;
	tContent = xuiWidgetGetContentRect(pWidget);
	for ( iPass = 0; iPass < 8; iPass++ ) {
		fEnd = __xuiMessageMax(0.0f, pData->fContentHeight - tContent.fH);
		if ( fabsf(pData->fScrollY - fEnd) <= 0.01f ) break;
		pData->fScrollY = fEnd;
		iRet = __xuiMessageLayoutNodes(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
	}
	pData->fScrollY = __xuiMessageMax(0.0f, pData->fContentHeight - tContent.fH);
	pData->bScrollPending = 0;
	if ( pData->fScrollY == fOldScroll ) return XUI_OK;
	xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_BOUNDS_CHANGED);
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

XUI_API int xuiMessageListSetAutoScroll(xui_widget pWidget, int bAutoScroll)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	bAutoScroll = bAutoScroll ? 1 : 0;
	if ( pData->bAutoScroll == bAutoScroll ) return XUI_OK;
	pData->bAutoScroll = bAutoScroll;
	return XUI_OK;
}

XUI_API int xuiMessageListGetAutoScroll(xui_widget pWidget)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	return (pData != NULL) ? pData->bAutoScroll : 0;
}

static int xuiMessageListSetFontImpl(xui_widget pWidget, xui_font pFont)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( pData->pFont == pFont ) return XUI_OK;
	xui_font_slot_update_t fontUpdate = {0};
	iRet = xuiInternalFontSlotPrepare(pWidget->pContext, &pData->pFont, pFont,
		pWidget->bTypeInitialized != 0, false, &fontUpdate);
	if ( iRet != XUI_OK ) return iRet;
	fontUpdate.widget = pWidget;
	iRet = xuiInternalFontSlotPublish(&fontUpdate);
	if ( iRet != XUI_OK ) return xuiInternalFontSlotEnd(&fontUpdate, true, iRet);
	if ( pData->pContextMenu != NULL ) iRet = xuiMenuSetFont(pData->pContextMenu, pFont);
	if ( iRet == XUI_OK ) iRet = __xuiMessageInvalidate(pWidget, pData);
	if ( iRet != XUI_OK ) {
		xerror* error = xrtTakeError();
		if ( xuiInternalFontSlotRestore(&fontUpdate) == XUI_OK ) {
			pData->bLayoutValid = 0;
			/* The private menu mirrors the list's raw override, including NULL. */
			if ( pData->pContextMenu != NULL ) (void)xuiMenuSetFont(pData->pContextMenu, fontUpdate.previous);
		}
		xrtSetErrorTake(error);
	}
	return xuiInternalFontSlotEnd(&fontUpdate, true, iRet);
}
XUI_API int xuiMessageListSetFont(xui_widget pWidget,xui_font pFont)
{
    xui_message_list_data_t* data=__xuiMessageListGetData(pWidget);
    if(!data)return XUI_ERROR_INVALID_ARGUMENT;
    if(data->iCacheActivity)return XUI_ERROR_BUSY;
    xui_call_scope_t scope={0};int status=xuiCallScopeBegin(pWidget->pContext,&scope);
    if(status!=XUI_OK)return status;
    data->iCacheActivity=1;status=xuiMessageListSetFontImpl(pWidget,pFont);data->iCacheActivity=0;
    xerror* error=xrtTakeError();return xuiInternalCallScopeEndRestored(&scope,status,error);
}


XUI_API xui_font xuiMessageListGetFont(xui_widget pWidget)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	return (pData != NULL) ? __xuiMessageFont(pWidget, pData) : NULL;
}

XUI_API int xuiMessageListSetMetrics(xui_widget pWidget, const xui_message_list_metrics_t* pMetrics)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	xui_message_list_metrics_t tMetrics;
	xui_message_list_metrics_t tOld;
	int iRet;
	if ( pData == NULL || !__xuiMessageMetricsValid(pMetrics) ) return XUI_ERROR_INVALID_ARGUMENT;
	tMetrics = *pMetrics;
	tMetrics.iSize = sizeof(tMetrics);
	if ( memcmp(&pData->tMetrics, &tMetrics, sizeof(tMetrics)) == 0 ) return XUI_OK;
	tOld = pData->tMetrics;
	pData->tMetrics = tMetrics;
	pData->bLayoutValid = 0;
	iRet = __xuiMessageInvalidate(pWidget, pData);
	if ( iRet != XUI_OK ) {
		pData->tMetrics = tOld;
		pData->bLayoutValid = 0;
	}
	return iRet;
}

XUI_API int xuiMessageListGetMetrics(xui_widget pWidget, xui_message_list_metrics_t* pMetrics)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	if ( pData == NULL || pMetrics == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*pMetrics = pData->tMetrics;
	pMetrics->iSize = sizeof(*pMetrics);
	return XUI_OK;
}

XUI_API int xuiMessageListSetColors(xui_widget pWidget, const xui_message_list_colors_t* pColors)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	xui_message_list_colors_t tOld;
	int iRet;
	if ( pData == NULL || pColors == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( memcmp(&pData->tColors, pColors, sizeof(*pColors)) == 0 ) return XUI_OK;
	tOld = pData->tColors;
	pData->tColors = *pColors;
	iRet = xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
	if ( iRet != XUI_OK ) pData->tColors = tOld;
	return iRet;
}

XUI_API int xuiMessageListGetColors(xui_widget pWidget, xui_message_list_colors_t* pColors)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	if ( pData == NULL || pColors == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*pColors = pData->tColors;
	return XUI_OK;
}

XUI_API int xuiMessageListClearTextSelection(xui_widget pWidget)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	int i;
	int bHadSelection;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	{
		int iRet = __xuiMessageCancelPointer(pWidget, pData);
		if ( iRet != XUI_OK ) return iRet;
	}
	bHadSelection = pData->iSelectionAnchorNode >= 0 || pData->iSelectionActiveNode >= 0 ||
		pData->iDocumentSelectionNode >= 0 || pData->iTableSelectionNode >= 0;
	message_text_change_span before = message_text_changes_begin(pWidget, pData, -1);
	__xuiMessageSetTextSelection(pData, -1, 0, -1, 0);
	message_text_changes_end(pWidget, pData, before, -1);
	pData->bSelecting = 0;
	pData->bDocumentSelecting = 0;
	pData->iDocumentSelectionNode = -1;
	for ( i = 0; i < pData->iNodeCount; i++ ) {
		if ( pData->arrNodes[i].pDocumentBinding != NULL )
			memset(&pData->arrNodes[i].pDocumentBinding->tSelection, 0,
				sizeof(pData->arrNodes[i].pDocumentBinding->tSelection));
	}
	if ( bHadSelection ) xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_SELECTION_CHANGED);
	return xuiWidgetInvalidate(pWidget, XUI_WIDGET_DIRTY_CACHE | XUI_WIDGET_DIRTY_RENDER);
}

static int __xuiMessageBuildAnySelectedText(xui_message_list_data_t* pData, char** ppText)
{
	int i, iStart, iEnd;
	if ( pData == NULL || ppText == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	*ppText = NULL;
	if ( pData->tTableSelection.iTableId != 0 ) {
		xui_document_snapshot pSnapshot = NULL;
		char* sMatrix = NULL;
		char* sCopy;
		uint64_t iBytes = 0;
		xui_doc_table_selection_t* pSelected = &pData->tTableSelection;
		int iRet;
		if ( pData->iTableSelectionNode < 0 ||
		     pData->iTableSelectionNode >= pData->iNodeCount ||
		     pData->arrNodes[pData->iTableSelectionNode].pDocumentBinding == NULL )
			return XUI_ERROR_INVALID_STATE;
		iRet = xuiDocumentAcquireSnapshot(pData->arrNodes[
			pData->iTableSelectionNode].pDocumentBinding->pDocument, &pSnapshot);
		if ( iRet == XUI_OK ) iRet = xuiDocumentSnapshotCopyTableMatrix(pSnapshot,
			pSelected->iTableId, pSelected->iRow, pSelected->iColumn,
			pSelected->iRows, pSelected->iColumns, &sMatrix, &iBytes);
		if ( pSnapshot != NULL ) xuiDocumentSnapshotRelease(pSnapshot);
		if ( iRet != XUI_OK ) return iRet;
		if ( iBytes >= INT_MAX || memchr(sMatrix, 0, (size_t)iBytes) != NULL ) {
			xuiDocumentFreeBuffer(sMatrix);
			return iBytes >= INT_MAX ? XUI_DOC_ERROR_LIMIT : XUI_DOC_ERROR_UNREPRESENTABLE;
		}
		sCopy = (char*)xrtMalloc((size_t)iBytes + 1);
		if ( sCopy == NULL ) { xuiDocumentFreeBuffer(sMatrix); return XUI_ERROR_OUT_OF_MEMORY; }
		memcpy(sCopy, sMatrix, (size_t)iBytes);
		sCopy[iBytes] = 0;
		xuiDocumentFreeBuffer(sMatrix);
		*ppText = sCopy;
		return XUI_OK;
	}
	if ( pData->iSelectionAnchorNode >= 0 && pData->iSelectionActiveNode >= 0 &&
	     pData->iSelectionAnchorNode < pData->iNodeCount &&
	     pData->iSelectionActiveNode < pData->iNodeCount ) {
		iStart = pData->iSelectionAnchorNode < pData->iSelectionActiveNode ?
			pData->iSelectionAnchorNode : pData->iSelectionActiveNode;
		iEnd = pData->iSelectionAnchorNode > pData->iSelectionActiveNode ?
			pData->iSelectionAnchorNode : pData->iSelectionActiveNode;
		for ( i = iStart; i <= iEnd; i++ ) {
			if ( pData->arrNodes[i].pDocumentBinding != NULL )
				return __xuiMessageBuildMixedSelectedText(pData, ppText);
		}
	}
	return __xuiMessageBuildSelectedText(pData, ppText);
}

XUI_API int xuiMessageListGetSelectedText(xui_widget pWidget, char* sBuffer, int iCapacity)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	char* sText;
	size_t iLength;
	int iNeed;
	int iRet;
	if ( pData == NULL || iCapacity < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = __xuiMessageBuildAnySelectedText(pData, &sText);
	if ( iRet != XUI_OK ) {
		if ( sBuffer != NULL && iCapacity > 0 ) sBuffer[0] = 0;
		return iRet == XUI_ERROR_INVALID_ARGUMENT ? 0 : iRet;
	}
	iLength = strlen(sText);
	if ( iLength >= INT_MAX ) {
		xrtFree(sText);
		if ( sBuffer != NULL && iCapacity > 0 ) sBuffer[0] = 0;
		return XUI_ERROR_LIMIT_EXCEEDED;
	}
	iNeed = (int)iLength + 1;
	if ( sBuffer != NULL && iCapacity > 0 ) {
		strncpy(sBuffer, sText, (size_t)iCapacity - 1u);
		sBuffer[iCapacity - 1] = 0;
	}
	xrtFree(sText);
	return iNeed;
}

XUI_API int xuiMessageListCopySelection(xui_widget pWidget)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	xui_proxy pProxy;
	char* sText;
	int iRet;
	if ( pData == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iRet = __xuiMessageBuildAnySelectedText(pData, &sText);
	if ( iRet != XUI_OK ) return iRet;
	xui_context pContext = xuiWidgetGetContext(pWidget);
	pProxy = xuiInternalContextGetProxy(pContext);
	if ( pProxy == NULL || pProxy->clipboardSetText == NULL ) {
		xrtFree(sText);
		return XUI_ERROR_UNSUPPORTED;
	}
	xuiInternalOperationEnter(pContext);
	iRet = pProxy->clipboardSetText(pProxy, sText);
	xrtFree(sText);
	if ( iRet == XUI_OK && __xuiMessageListAlive(pContext, pWidget, pData) )
		(void)__xuiMessageNotify(pWidget, pData, XUI_MESSAGE_EVENT_COPY, pData->iSelected, NULL);
	xuiInternalOperationLeave(pContext);
	return iRet;
}

static int __xuiMessageAppendEscaped(char* sBuffer, int iCapacity, int* pPos, const char* sText)
{
	const unsigned char* p;
	int iPos;
	if ( pPos == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iPos = *pPos;
	if ( sText == NULL ) sText = "";
	for ( p = (const unsigned char*)sText; *p != 0; p++ ) {
		char ch = (char)*p;
		if ( ch == '\\' || ch == '\t' || ch == '\n' || ch == '\r' ) {
			if ( iPos > INT_MAX - 2 ) return XUI_ERROR_LIMIT_EXCEEDED;
			if ( sBuffer != NULL && iPos + 2 < iCapacity ) {
				sBuffer[iPos] = '\\';
				sBuffer[iPos + 1] = (ch == '\t') ? 't' : ((ch == '\n') ? 'n' : ((ch == '\r') ? 'r' : '\\'));
			}
			iPos += 2;
		} else {
			if ( iPos == INT_MAX ) return XUI_ERROR_LIMIT_EXCEEDED;
			if ( sBuffer != NULL && iPos + 1 < iCapacity ) sBuffer[iPos] = ch;
			iPos++;
		}
	}
	*pPos = iPos;
	return XUI_OK;
}

static int __xuiMessageAppendRaw(char* sBuffer, int iCapacity, int* pPos, const char* sText)
{
	size_t iBytes;
	int iLen;
	int iPos;
	if ( pPos == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iBytes = strlen(__xuiMessageText(sText));
	if ( iBytes > INT_MAX ) return XUI_ERROR_LIMIT_EXCEEDED;
	iLen = (int)iBytes;
	iPos = *pPos;
	if ( iPos < 0 || iPos > INT_MAX - iLen ) return XUI_ERROR_LIMIT_EXCEEDED;
	if ( sBuffer != NULL && iPos < iCapacity ) {
		int iCopy = iLen;
		if ( iCopy > iCapacity - iPos - 1 ) iCopy = iCapacity - iPos - 1;
		if ( iCopy > 0 ) memcpy(sBuffer + iPos, sText, (size_t)iCopy);
	}
	*pPos = iPos + iLen;
	return XUI_OK;
}

XUI_API int xuiMessageListExportText(xui_widget pWidget, char* sBuffer, int iCapacity)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	xui_message_node_data_t* pNode;
	int i;
	int iPos;
	int iRet;
	char sNum[64];
	if ( pData == NULL || iCapacity < 0 ) return XUI_ERROR_INVALID_ARGUMENT;
	iPos = 0;
	iRet = __xuiMessageAppendRaw(sBuffer, iCapacity, &iPos, "MESSAGELIST2\n");
	for ( i = 0; i < pData->iNodeCount; i++ ) {
		pNode = &pData->arrNodes[i];
		sprintf(sNum, "N\t%d\t%d\t%d\t", pNode->iType, pNode->iFlags, pNode->iAuxiliaryKind);
		if ( iRet == XUI_OK ) iRet = __xuiMessageAppendRaw(sBuffer, iCapacity, &iPos, sNum);
		if ( iRet == XUI_OK ) iRet = __xuiMessageAppendEscaped(sBuffer, iCapacity, &iPos, pNode->sId);
		if ( iRet == XUI_OK ) iRet = __xuiMessageAppendRaw(sBuffer, iCapacity, &iPos, "\t");
		if ( iRet == XUI_OK ) iRet = __xuiMessageAppendEscaped(sBuffer, iCapacity, &iPos, pNode->sParentId);
		if ( iRet == XUI_OK ) iRet = __xuiMessageAppendRaw(sBuffer, iCapacity, &iPos, "\t");
		if ( iRet == XUI_OK ) iRet = __xuiMessageAppendEscaped(sBuffer, iCapacity, &iPos, pNode->sTitle);
		if ( iRet == XUI_OK ) iRet = __xuiMessageAppendRaw(sBuffer, iCapacity, &iPos, "\t");
		if ( iRet == XUI_OK ) iRet = __xuiMessageAppendEscaped(sBuffer, iCapacity, &iPos, pNode->sSender);
		if ( iRet == XUI_OK ) iRet = __xuiMessageAppendRaw(sBuffer, iCapacity, &iPos, "\t");
		if ( iRet == XUI_OK ) iRet = __xuiMessageAppendEscaped(sBuffer, iCapacity, &iPos, pNode->sTime);
		if ( iRet == XUI_OK ) iRet = __xuiMessageAppendRaw(sBuffer, iCapacity, &iPos, "\t");
		if ( iRet == XUI_OK ) iRet = __xuiMessageAppendEscaped(sBuffer, iCapacity, &iPos, pNode->sText);
		if ( iRet == XUI_OK ) iRet = __xuiMessageAppendRaw(sBuffer, iCapacity, &iPos, "\n");
		if ( iRet != XUI_OK ) break;
	}
	if ( sBuffer != NULL && iCapacity > 0 ) {
		sBuffer[(iPos < iCapacity) ? iPos : (iCapacity - 1)] = 0;
	}
	if ( iRet != XUI_OK ) return iRet;
	if ( iPos == INT_MAX ) return XUI_ERROR_LIMIT_EXCEEDED;
	return iPos + 1;
}

static char* __xuiMessageUnescapeField(const char* sStart, const char* sEnd)
{
	char* sOut;
	char* sWrite;
	const char* p;
	size_t iLen;
	if ( sStart == NULL || sEnd == NULL || sEnd < sStart ) return NULL;
	iLen = (size_t)(sEnd - sStart);
	sOut = (char*)xrtMalloc(iLen + 1u);
	if ( sOut == NULL ) return NULL;
	sWrite = sOut;
	for ( p = sStart; p < sEnd; p++ ) {
		if ( *p == '\\' && p + 1 < sEnd ) {
			p++;
			*sWrite++ = (*p == 't') ? '\t' : ((*p == 'n') ? '\n' : ((*p == 'r') ? '\r' : *p));
		} else {
			*sWrite++ = *p;
		}
	}
	*sWrite = 0;
	return sOut;
}

static int __xuiMessageParseIntField(const char* sStart, const char* sEnd, int* pValue)
{
	char sNumber[32];
	char* sParseEnd;
	long iValue;
	size_t iLength;
	if ( sStart == NULL || sEnd == NULL || pValue == NULL || sEnd <= sStart ) return XUI_ERROR_INVALID_ARGUMENT;
	iLength = (size_t)(sEnd - sStart);
	if ( iLength >= sizeof(sNumber) ) return XUI_ERROR_INVALID_ARGUMENT;
	memcpy(sNumber, sStart, iLength);
	sNumber[iLength] = 0;
	iValue = strtol(sNumber, &sParseEnd, 10);
	if ( sParseEnd == sNumber || *sParseEnd != 0 || iValue < INT_MIN || iValue > INT_MAX ) return XUI_ERROR_INVALID_ARGUMENT;
	*pValue = (int)iValue;
	return XUI_OK;
}

static void __xuiMessageDestroyTemporaryData(xui_message_list_data_t* pData)
{
	if ( pData == NULL ) return;
	__xuiMessageClearData(pData);
	if ( pData->arrNodes != NULL ) xrtFree(pData->arrNodes);
	if ( pData->mapNodeIds.ValueSize != 0 ) xrtMapUnit(&pData->mapNodeIds);
	pData->arrNodes = NULL;
	pData->iNodeCapacity = 0;
}

static int __xuiMessageAppendImportedNode(xui_message_list_data_t* pData, const xui_message_node_t* pNode)
{
	int iRet;
	iRet = __xuiMessageReserve(pData, pData->iNodeCount + 1);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiMessageCopyNode(&pData->arrNodes[pData->iNodeCount], pNode);
	if ( iRet != XUI_OK ) return iRet;
	iRet = __xuiMessageIndexNodeId(pData, pData->iNodeCount);
	if ( iRet != XUI_OK ) {
		__xuiMessageFreeNode(pData, &pData->arrNodes[pData->iNodeCount]);
		return iRet;
	}
	pData->iNodeCount++;
	return XUI_OK;
}

static int xuiMessageListImportTextImpl(xui_widget pWidget, const char* sText)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	xui_message_list_data_t tImported;
	xui_message_node_t tNode;
	xui_message_node_data_t* arrOldNodes;
	int iOldNodeCount;
	const char* p;
	const char* e;
	const char* n;
	const char* f[10];
	char* sId;
	char* sParentId;
	char* sTitle;
	char* sSender;
	char* sTime;
	char* sBody;
	int iField;
	int iRet;
	int bVersion2;
	if ( pData == NULL || sText == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	if ( strlen(sText) > INT_MAX ) return XUI_ERROR_LIMIT_EXCEEDED;
	memset(&tImported, 0, sizeof(tImported));
	iRet = __xuiMessageInitNodeIndex(&tImported);
	if ( iRet != XUI_OK ) return iRet;
	p = sText;
	bVersion2 = strncmp(p, "MESSAGELIST2", 12) == 0;
	if ( bVersion2 || strncmp(p, "MESSAGELIST1", 12) == 0 ) {
		e = strchr(p, '\n');
		p = (e != NULL) ? e + 1 : p + strlen(p);
	}
	while ( *p != 0 ) {
		e = strchr(p, '\n');
		if ( e == NULL ) e = p + strlen(p);
		n = (*e == '\n') ? e + 1 : e;
		if ( e > p && e[-1] == '\r' ) e--;
		if ( e > p && p[0] == 'N' && p[1] == '\t' ) {
			f[0] = p;
			iField = 1;
			for ( ; iField < (bVersion2 ? 10 : 7); iField++ ) {
				f[iField] = strchr(f[iField - 1] + 1, '\t');
				if ( f[iField] == NULL || f[iField] > e ) break;
			}
			if ( iField == (bVersion2 ? 10 : 7) ) {
				memset(&tNode, 0, sizeof(tNode));
				tNode.iSize = sizeof(tNode);
				iRet = __xuiMessageParseIntField(f[1] + 1, f[2], &tNode.iType);
				if ( iRet == XUI_OK ) iRet = __xuiMessageParseIntField(f[2] + 1, f[3], &tNode.iFlags);
				if ( iRet == XUI_OK && bVersion2 ) iRet = __xuiMessageParseIntField(f[3] + 1, f[4], &tNode.iAuxiliaryKind);
				if ( iRet != XUI_OK || !__xuiMessageNodeTypeValid(tNode.iType) ) {
					__xuiMessageDestroyTemporaryData(&tImported);
					return XUI_ERROR_INVALID_ARGUMENT;
				}
				sId = __xuiMessageUnescapeField(f[bVersion2 ? 4 : 3] + 1, f[bVersion2 ? 5 : 4]);
				sParentId = bVersion2 ? __xuiMessageUnescapeField(f[5] + 1, f[6]) : __xuiMessageDup("");
				sTitle = bVersion2 ? __xuiMessageUnescapeField(f[6] + 1, f[7]) : __xuiMessageDup("");
				sSender = __xuiMessageUnescapeField(f[bVersion2 ? 7 : 4] + 1, f[bVersion2 ? 8 : 5]);
				sTime = __xuiMessageUnescapeField(f[bVersion2 ? 8 : 5] + 1, f[bVersion2 ? 9 : 6]);
				sBody = __xuiMessageUnescapeField(f[bVersion2 ? 9 : 6] + 1, e);
				if ( sId == NULL || sParentId == NULL || sTitle == NULL || sSender == NULL || sTime == NULL || sBody == NULL ) {
					if ( sId != NULL ) xrtFree(sId);
					if ( sParentId != NULL ) xrtFree(sParentId);
					if ( sTitle != NULL ) xrtFree(sTitle);
					if ( sSender != NULL ) xrtFree(sSender);
					if ( sTime != NULL ) xrtFree(sTime);
					if ( sBody != NULL ) xrtFree(sBody);
					__xuiMessageDestroyTemporaryData(&tImported);
					return XUI_ERROR_OUT_OF_MEMORY;
				}
				tNode.sId = sId;
				tNode.sParentId = sParentId;
				tNode.sTitle = sTitle;
				tNode.sSender = sSender;
				tNode.sTime = sTime;
				tNode.sText = sBody;
				iRet = __xuiMessageAppendImportedNode(&tImported, &tNode);
				xrtFree(sId);
				xrtFree(sParentId);
				xrtFree(sTitle);
				xrtFree(sSender);
				xrtFree(sTime);
				xrtFree(sBody);
				if ( iRet != XUI_OK ) {
					__xuiMessageDestroyTemporaryData(&tImported);
					return iRet;
				}
			} else {
				__xuiMessageDestroyTemporaryData(&tImported);
				return XUI_ERROR_INVALID_ARGUMENT;
			}
		} else if ( e > p ) {
			__xuiMessageDestroyTemporaryData(&tImported);
			return XUI_ERROR_INVALID_ARGUMENT;
		}
		p = n;
	}
	iRet = __xuiMessageCancelPointer(pWidget, pData);
	if ( iRet != XUI_OK ) {
		__xuiMessageDestroyTemporaryData(&tImported);
		return iRet;
	}
	if ( (uint64_t)tImported.iNodeCount > UINT64_MAX - pData->iNextAccessibleId ) {
		__xuiMessageDestroyTemporaryData(&tImported);
		return XUI_DOC_ERROR_LIMIT;
	}
    bool complete=false;iRet=__xuiMessagePayloadPrepare(pWidget,pData,&complete);
    if(iRet!=XUI_OK || !complete){__xuiMessageDestroyTemporaryData(&tImported);return iRet==XUI_STATUS_DEFERRED ? XUI_ERROR_BUSY:iRet;}
	arrOldNodes = pData->arrNodes;
	iOldNodeCount = pData->iNodeCount;
	xrtFree(pData->tPendingDocumentAnchor.arrMeasuredPrefix);
	memset(&pData->tPendingDocumentAnchor, 0,
		sizeof(pData->tPendingDocumentAnchor));
	pData->arrNodes = NULL;
	pData->iNodeCount = 0;
	pData->pFirstDocument = NULL;
	pData->iNodeCapacity = 0;
	while ( iOldNodeCount > 0 ) __xuiMessageFreeNode(pData, &arrOldNodes[--iOldNodeCount]);
	if ( arrOldNodes != NULL ) xrtFree(arrOldNodes);
	if ( pData->mapNodeIds.ValueSize != 0 ) xrtMapUnit(&pData->mapNodeIds);
	pData->arrNodes = tImported.arrNodes;
	pData->mapNodeIds = tImported.mapNodeIds;
	pData->iNodeCount = tImported.iNodeCount;
	pData->iNodeCapacity = tImported.iNodeCapacity;
	for ( iField = 0; iField < pData->iNodeCount; iField++ )
		pData->arrNodes[iField].iAccessibleId = ++pData->iNextAccessibleId;
	pData->iHover = -1;
	pData->iSelected = -1;
	pData->iSelectionAnchorNode = -1;
	pData->iSelectionAnchorOffset = 0;
	pData->iSelectionActiveNode = -1;
	pData->iSelectionActiveOffset = 0;
	memset(&pData->tSelectionAnchorDocument, 0, sizeof(pData->tSelectionAnchorDocument));
	memset(&pData->tSelectionActiveDocument, 0, sizeof(pData->tSelectionActiveDocument));
	pData->bSelecting = 0;
	pData->iDocumentSelectionNode = -1;
	pData->bDocumentSelecting = 0;
	memset(&pData->tTableSelection, 0, sizeof(pData->tTableSelection));
	memset(&pData->tTableDragAnchor, 0, sizeof(pData->tTableDragAnchor));
	memset(&pData->tTableDragFocus, 0, sizeof(pData->tTableDragFocus));
	pData->iTableSelectionNode = -1;
	pData->bTableSelecting = 0;
	pData->fScrollY = 0.0f;
	pData->bScrollPending = 0;
	pData->fContentHeight = 0.0f;
	pData->bLayoutValid = 0;
	pData->iLayoutDirtyFrom = 0;
	pData->iLaidOutCount = 0;
	iRet = __xuiMessageInvalidate(pWidget, pData);
	if ( iRet == XUI_OK ) xuiInternalAccessibilityQueue(pWidget, XUI_ACCESSIBLE_EVENT_TREE_CHANGED);
	return iRet;
}
XUI_API int xuiMessageListImportText(xui_widget pWidget,const char* sText)
{
    xui_message_list_data_t* data=__xuiMessageListGetData(pWidget);
    if(!data)return XUI_ERROR_INVALID_ARGUMENT;
    if(data->iCacheActivity)return XUI_ERROR_BUSY;
    xui_call_scope_t scope={0};int status=xuiCallScopeBegin(pWidget->pContext,&scope);
    if(status!=XUI_OK)return status;
    data->iCacheActivity=1;status=xuiMessageListImportTextImpl(pWidget,sText);data->iCacheActivity=0;
    xerror* error=xrtTakeError();return xuiInternalCallScopeEndRestored(&scope,status,error);
}


XUI_API int xuiMessageListSaveFile(xui_widget pWidget, const char* sPath)
{
	FILE* fp;
	char* sBuffer;
	size_t iBytes;
	int iCloseRet;
	int iNeed;
	int iRet;
	if ( sPath == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	iNeed = xuiMessageListExportText(pWidget, NULL, 0);
	if ( iNeed < 0 ) return iNeed;
	sBuffer = (char*)xrtMalloc((size_t)iNeed);
	if ( sBuffer == NULL ) return XUI_ERROR_OUT_OF_MEMORY;
	iRet = xuiMessageListExportText(pWidget, sBuffer, iNeed);
	if ( iRet < 0 ) {
		xrtFree(sBuffer);
		return iRet;
	}
	fp = fopen(sPath, "wb");
	if ( fp == NULL ) {
		xrtFree(sBuffer);
		return XUI_ERROR_FILE_NOT_FOUND;
	}
	iBytes = (size_t)iNeed - 1u;
	iRet = fwrite(sBuffer, 1u, iBytes, fp) == iBytes ? XUI_OK : XUI_ERROR;
	iCloseRet = fclose(fp);
	if ( iRet != XUI_OK || iCloseRet != 0 ) {
		xrtFree(sBuffer);
		return XUI_ERROR;
	}
	xrtFree(sBuffer);
	return XUI_OK;
}

XUI_API int xuiMessageListLoadFile(xui_widget pWidget, const char* sPath)
{
	FILE* fp;
	char* sBuffer;
	long iSize;
	int iRet;
	if ( sPath == NULL ) return XUI_ERROR_INVALID_ARGUMENT;
	fp = fopen(sPath, "rb");
	if ( fp == NULL ) return XUI_ERROR_FILE_NOT_FOUND;
	if ( fseek(fp, 0, SEEK_END) != 0 ) {
		fclose(fp);
		return XUI_ERROR;
	}
	iSize = ftell(fp);
	if ( iSize < 0 || iSize >= INT_MAX || fseek(fp, 0, SEEK_SET) != 0 ) {
		fclose(fp);
		return XUI_ERROR;
	}
	sBuffer = (char*)xrtMalloc((size_t)iSize + 1u);
	if ( sBuffer == NULL ) {
		fclose(fp);
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	if ( fread(sBuffer, 1u, (size_t)iSize, fp) != (size_t)iSize ) {
		fclose(fp);
		xrtFree(sBuffer);
		return XUI_ERROR;
	}
	if ( fclose(fp) != 0 ) {
		xrtFree(sBuffer);
		return XUI_ERROR;
	}
	sBuffer[iSize] = 0;
	iRet = xuiMessageListImportText(pWidget, sBuffer);
	xrtFree(sBuffer);
	return iRet;
}

XUI_API int xuiMessageListGetSelectCount(xui_widget pWidget)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	return (pData != NULL) ? pData->iSelectCount : 0;
}

XUI_API int xuiMessageListGetClickCount(xui_widget pWidget)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	return (pData != NULL) ? pData->iClickCount : 0;
}

XUI_API int xuiMessageListGetChangeCount(xui_widget pWidget)
{
	xui_message_list_data_t* pData = __xuiMessageListGetData(pWidget);
	return (pData != NULL) ? pData->iChangeCount : 0;
}

#endif
