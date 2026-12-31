#ifndef XUI_CODE_DOCUMENT_LIFETIME_INTERNAL_H
#define XUI_CODE_DOCUMENT_LIFETIME_INTERNAL_H
#include "xui_internal.h"
/* A single owning CodeEdit observes its unique Document. GetDocument is a
 * borrow; this protocol adds no shared/Attach ownership semantics. */
typedef int (*xui_internal_code_document_prepare_proc)(xui_code_document,int,int,const char*,int,bool,void*);
int xuiInternalCodeDocumentSetEditObserverChecked(xui_code_document,xui_context,
    xui_internal_code_document_prepare_proc,xui_internal_code_document_edit_proc,void*);
int xuiInternalCodeDocumentClaimOwner(xui_code_document,xui_widget);
int xuiInternalCodeDocumentDestroyOwned(xui_widget,xui_code_document);
/* Non-failing internal observer, called once per committed replacement before
 * its contiguous old bytes are overwritten. Never calls user code. */
typedef void (*xui_internal_code_document_rebase_proc)(void*, const char*, int, int, int, const char*, int);
void xuiInternalCodeDocumentSetRebase(xui_code_document, xui_widget,
    xui_internal_code_document_rebase_proc, void*);
/* The caller pins the document while validating output from a callback. */
int xuiInternalCodeDocumentCheckVersions(xui_code_document,uint32_t version,uint32_t changeVersion);
/* Advance from a known grapheme boundary and optionally return its first byte. */
int xuiInternalCodeDocumentNextGrapheme(xui_code_document document, int offset, char* first);
int xuiInternalCodeDocumentReadSegments(xui_code_document, xstrview segments[2]);
/* Counted internal edit over exact UTF-8 byte boundaries (not grapheme-clamped).
 * Native transformations share public validation, history, observers and the
 * checked write lifetime; public C-string edits keep their grapheme behavior. */
int xuiInternalCodeDocumentReplaceLength(xui_code_document,int,int,const char*,int);
/* History commands place the optional caret at the end of the last replayed edit. */
int xuiInternalCodeDocumentApplyHistory(xui_code_document document, xui_code_selection_model selection, int bUndo);
/* An editor owns its selection and binds it to exactly one document. */
int xuiInternalCodeSelectionClaimOwner(xui_code_selection_model selection, xui_widget editor, xui_code_document document);
void xuiInternalCodeSelectionDestroyOwned(xui_widget editor, xui_code_selection_model selection);
int xuiInternalCodeSelectionPrepare(xui_code_selection_model selection, xui_code_document document);
void xuiInternalCodeSelectionClampLength(xui_code_selection_model selection, int length);

#endif
