/* Real XGE adapters while the Windows clipboard is held open; no native
 * clipboard writes or payload reads. Successful/empty operations use the
 * test recorder. This does not verify physical input. */
#include "xui_document_ui.h"
#include "xge.h"
#include "xui_test_recorder.h"
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks, failures;
#define CHECK(e) do { checks++; if (!(e)) { fprintf(stderr,"clipboard line %d: %s (win32=%lu)\n",__LINE__,#e,(unsigned long)GetLastError()); failed=1; goto done; } } while (0)
typedef struct clipboard_lock { HDESK desktop; HANDLE ready,release,thread; int opened; } clipboard_lock;
static DWORD WINAPI hold_clipboard(void* user)
{
    clipboard_lock* lock = user; HWND owner = NULL;
    if (SetThreadDesktop(lock->desktop)) owner = CreateWindowExW(0,L"STATIC",L"Document clipboard lock",WS_POPUP,0,0,0,0,NULL,NULL,GetModuleHandleW(NULL),NULL);
    lock->opened = owner && OpenClipboard(owner);
    SetEvent(lock->ready);
    if (lock->opened) { WaitForSingleObject(lock->release,10000); CloseClipboard(); }
    if (owner) DestroyWindow(owner);
    return 0;
}
static void unlock_clipboard(clipboard_lock* lock)
{
    if (lock->release) SetEvent(lock->release);
    if (lock->thread) { WaitForSingleObject(lock->thread,12000); CloseHandle(lock->thread); }
    if (lock->ready) CloseHandle(lock->ready);
    if (lock->release) CloseHandle(lock->release);
    memset(lock,0,sizeof(*lock));
}
static int lock_clipboard(clipboard_lock* lock, HDESK desktop)
{
    lock->desktop=desktop; lock->ready=CreateEventW(NULL,TRUE,FALSE,NULL); lock->release=CreateEventW(NULL,TRUE,FALSE,NULL);
    if (!lock->ready || !lock->release) return 0;
    lock->thread=CreateThread(NULL,0,hold_clipboard,lock,0,NULL);
    return lock->thread && WaitForSingleObject(lock->ready,5000)==WAIT_OBJECT_0 && lock->opened;
}
static int expected_source(xui_document document, const char* expected)
{
    xui_document_snapshot snapshot=NULL; uint64_t bytes; char actual[256]; int result;
    result=xuiDocumentAcquireSnapshot(document,&snapshot);
    if (result==XUI_OK) result=xuiDocumentSnapshotCopySource(snapshot,actual,sizeof(actual),&bytes);
    xuiDocumentSnapshotRelease(snapshot);
    return result==XUI_OK && bytes==strlen(expected) && !strcmp(actual,expected);
}
static int find_text(xui_document document,const char* text,xui_doc_range_t* range)
{
    xui_document_snapshot snapshot=NULL; uint64_t matches; int result=xuiDocumentAcquireSnapshot(document,&snapshot);
    if (result==XUI_OK) result=xuiDocumentSnapshotFind(snapshot,XUI_DOC_SEMANTIC,text,strlen(text),NULL,range,1,&matches);
    xuiDocumentSnapshotRelease(snapshot); return result==XUI_OK && matches==1;
}
enum { LOCKED_COPY,LOCKED_CUT,LOCKED_PASTE,EMPTY_PASTE,COPY,CUT,PASTE,CHANGED_EMPTY_PASTE };
static xui_clipboard_get_text_proc original_get_text;
static xui_context active;
extern __typeof__(xuiClipboardGetText) __real_xuiClipboardGetText;
extern __typeof__(xuiClipboardGetData) __real_xuiClipboardGetData;
extern __typeof__(xuiClipboardSetItems) __real_xuiClipboardSetItems;
extern __typeof__(xuiClipboardSetText) __real_xuiClipboardSetText;
static int lockedText(xui_test_hooks hooks, char* text, int capacity)
{
    (void)hooks;
    return __real_xuiClipboardGetText(active,text,capacity);
}
static int lockedData(xui_test_hooks hooks, const char* format, void* output, size_t capacity)
{
    (void)hooks;
    return __real_xuiClipboardGetData(active,format,output,capacity);
}
static unsigned text_reads;
static unsigned native_rich_writes,native_text_writes;
static int native_rich_formats;
static int observed_native_set_items(xui_test_hooks proxy,const xui_clipboard_item_t* items,int count)
{
    native_rich_writes++;
    native_rich_formats=count==3 &&
        !strcmp(items[0].sFormat,XUI_CLIPBOARD_FORMAT_TEXT_UTF8) &&
        !strcmp(items[1].sFormat,XUI_CLIPBOARD_FORMAT_DOCUMENT_FRAGMENT) &&
        !strcmp(items[2].sFormat,XUI_CLIPBOARD_FORMAT_HTML) &&
        items[0].iDataSize && items[1].iDataSize && items[2].iDataSize;
    (void)proxy;
    return __real_xuiClipboardSetItems(active,items,count);
}
static int observed_native_set_text(xui_test_hooks proxy,const char* text)
{
    native_text_writes++;
    (void)proxy;
    return __real_xuiClipboardSetText(active,text);
}
static int changed_empty_text(xui_test_hooks proxy,char* text,int capacity)
{
    if (++text_reads==2) { if (capacity>0) text[0]=0; return 0; }
    return original_get_text(proxy,text,capacity);
}
static int exercise(xui_test_recorder_t* proxy,HDESK desktop,unsigned mode,unsigned operation,int reverse)
{
    const char* initial="before keep 中文 😀 tail\n"; const char* selected="keep 中文 😀";
    const char* pasted="外部 中文 😀";
    xui_document document=NULL; xui_document_snapshot saved=NULL; xui_widget editor=NULL; xui_context context=NULL;
    xui_doc_desc_t document_desc={.iSize=sizeof(document_desc),.iProfile=mode ? XUI_DOCUMENT_MARKDOWN : XUI_DOCUMENT_RICH,.iMarkdownDialect=XUI_MD_GFM};
    xui_doc_editor_desc_t desc={0}; xui_doc_range_t selection,after; uint64_t revision;
    clipboard_lock lock={0}; xui_test_hooks_t effective=proxy->hooks;
    char seed[96],text[128],expected[256]; int result,failed=0,has_native_text=0; DWORD sequence=0;
    if (operation<=LOCKED_PASTE) {
        native_rich_writes=native_text_writes=0;native_rich_formats=0;
        effective.clipboardSetText=observed_native_set_text;effective.clipboardGetText=lockedText;
        effective.clipboardSetItems=observed_native_set_items;effective.clipboardGetData=lockedData;
    } else if (operation==CHANGED_EMPTY_PASTE) {
        original_get_text=effective.clipboardGetText;text_reads=0;effective.clipboardGetText=changed_empty_text;
    }
    CHECK(xuiCreate(&context)==XUI_OK && xuiTestRecord(context,&effective)==XUI_OK);
    active=context;
    CHECK(xuiDocumentCreate(&document_desc,&document)==XUI_OK);
    if (mode) CHECK(xuiDocumentLoadMarkdown(document,initial,strlen(initial))==XUI_OK);
    desc.iSize=sizeof(desc);desc.tView.iSize=sizeof(desc.tView);desc.tView.pDocument=document;
    desc.iMode=mode==2 ? XUI_DOC_SOURCE_TEXT : mode==3 ? XUI_DOC_LIVE_MARKDOWN : XUI_DOC_VISUAL;
    CHECK(xuiDocumentEditorCreate(context,&desc,&editor)==XUI_OK);
    CHECK(xuiSetRootWidget(context,editor)==XUI_OK && xuiWidgetSetRect(editor,(xui_rect_t){0,0,600,400})==XUI_OK);
    if (!mode) CHECK(xuiDocumentEditorInsertText(editor,initial,strlen(initial))==XUI_OK);
    CHECK(xuiDocumentClearHistory(document)==XUI_OK && xuiDocumentAcquireSnapshot(document,&saved)==XUI_OK);
    CHECK(xuiDocumentMarkSaved(document,saved)==XUI_OK);
    if (mode>=2) {
        CHECK(xuiDocumentViewGetSelection(editor,&selection)==XUI_OK);
        selection.tAnchor.iOffset=strlen("before ");selection.tCaret.iOffset=selection.tAnchor.iOffset+strlen(selected);
    } else CHECK(find_text(document,selected,&selection));
    if (reverse) { xui_doc_position_t swap=selection.tAnchor;selection.tAnchor=selection.tCaret;selection.tCaret=swap; }
    CHECK(xuiDocumentViewSetSelection(editor,&selection)==XUI_OK);
    revision=xuiDocumentGetRevision(document);
    snprintf(seed,sizeof(seed),"external-%u-%u 中文 😀\r\nsecond",mode,operation);
    CHECK(xuiTestRecorderSetClipboardText(proxy,operation==EMPTY_PASTE ? "" : operation==PASTE ? pasted : seed)==XUI_OK);
    if (operation<=LOCKED_PASTE) {
        CHECK(lock_clipboard(&lock,desktop));
        CHECK(GetOpenClipboardWindow()!=NULL);
        sequence=GetClipboardSequenceNumber();has_native_text=IsClipboardFormatAvailable(CF_UNICODETEXT);
    }
    result=xuiDocumentEditorExecute(editor,operation==LOCKED_COPY || operation==COPY ? XUI_DOC_EDIT_COPY : operation==LOCKED_CUT || operation==CUT ? XUI_DOC_EDIT_CUT : XUI_DOC_EDIT_PASTE);
    if (operation<=LOCKED_PASTE) {
        CHECK(GetClipboardSequenceNumber()==sequence);
        if (operation!=LOCKED_PASTE && mode<2) {
            CHECK(native_rich_writes==1 && native_rich_formats && native_text_writes==0);
        } else {
            CHECK(native_rich_writes==0 && native_text_writes==(operation!=LOCKED_PASTE));
        }
        if (operation==LOCKED_PASTE && has_native_text) {
            int read=__real_xuiClipboardGetText(context,text,sizeof(text));
            if (read!=XUI_ERROR_BACKEND_FAILED) fprintf(stderr,"native clipboard read returned %d while held open\n",read);
            CHECK(read==XUI_ERROR_BACKEND_FAILED);
        }
    }
    unlock_clipboard(&lock);
    if (operation<=LOCKED_PASTE || operation==EMPTY_PASTE || operation==COPY || operation==CHANGED_EMPTY_PASTE) {
        int required=operation<=LOCKED_PASTE ? XUI_ERROR_BACKEND_FAILED : XUI_OK;
        if (operation==CHANGED_EMPTY_PASTE) required=XUI_DOC_ERROR_STALE;
        /* With no supported native format, Paste may be a successful no-op.
         * No current user clipboard payload is read to build this fixture. */
        if (operation==LOCKED_PASTE && !has_native_text && result==XUI_OK) required=XUI_OK;
        if (operation==CHANGED_EMPTY_PASTE) CHECK(text_reads==2);
        CHECK(xuiDocumentGetRevision(document)==revision && !xuiDocumentIsDirty(document));
        CHECK(!xuiDocumentCanUndo(document) && !xuiDocumentCanRedo(document));
        CHECK(xuiDocumentViewGetSelection(editor,&after)==XUI_OK);
        CHECK(after.tAnchor.iOffset==selection.tAnchor.iOffset && after.tCaret.iOffset==selection.tCaret.iOffset);
        CHECK(find_text(document,"keep 中文 😀 tail",&after));
        if (mode) CHECK(expected_source(document,initial));
        if (operation==COPY) CHECK(effective.clipboardGetText(&effective,text,sizeof(text))==(int)strlen(selected) && !strcmp(text,selected));
        if (result!=required) fprintf(stderr,"native clipboard mode %u operation %u result=%d expected=%d revision=%llu/%llu\n",mode,operation,result,required,(unsigned long long)xuiDocumentGetRevision(document),(unsigned long long)revision);
        CHECK(result==required);
    } else {
        CHECK(result==XUI_OK && xuiDocumentGetRevision(document)==revision+1 && xuiDocumentIsDirty(document));
        CHECK(xuiDocumentCanUndo(document) && !xuiDocumentCanRedo(document));
        if (operation==CUT) {
            CHECK(effective.clipboardGetText(&effective,text,sizeof(text))==(int)strlen(selected) && !strcmp(text,selected));
            CHECK(!find_text(document,selected,&after));
        } else CHECK(find_text(document,pasted,&after));
        snprintf(expected,sizeof(expected),"before %s tail\n",operation==CUT ? "" : pasted);
        if (mode) CHECK(expected_source(document,expected));
        CHECK(xuiDocumentUndo(document,NULL)==XUI_OK && !xuiDocumentIsDirty(document));
        CHECK(!xuiDocumentCanUndo(document) && xuiDocumentCanRedo(document));
        CHECK(find_text(document,"keep 中文 😀 tail",&after));
        if (mode) CHECK(expected_source(document,initial));
        CHECK(xuiDocumentRedo(document,NULL)==XUI_OK && xuiDocumentIsDirty(document));
        if (mode) CHECK(expected_source(document,expected));
    }
done:
    unlock_clipboard(&lock);
    if (editor) xuiWidgetDestroy(editor);
    xuiDocumentSnapshotRelease(saved);xuiDocumentRelease(document);
    if (context) xuiDestroy(context);
    if (failed) { failures++; fprintf(stderr,"Document clipboard case mode=%u operation=%u reverse=%d failed.\n",mode,operation,reverse); }
    return !failed;
}
static void exercise_plain_cut(xui_test_recorder_t* proxy,  HDESK desktop, int multiline)
{
    static const char message[]="before keep after";
    const xui_input_desc_t input={.iSize=sizeof(input),.sText=message};
    const xui_text_edit_desc_t text={.iSize=sizeof(text),.sText=message};
    xui_test_hooks_t effective=proxy->hooks;
    xui_context context=NULL;
    xui_widget editor=NULL;
    clipboard_lock lock={0};
    int first=-1,last=-1,failed=0;

    effective.clipboardSetText=observed_native_set_text;
    native_text_writes=0;
    CHECK(xuiCreate(&context)==XUI_OK && xuiTestRecord(context,&effective)==XUI_OK);
    active=context;
    CHECK((multiline ? xuiTextEditCreate(context,&editor,&text) : xuiInputCreate(context,&editor,&input))==XUI_OK);
    CHECK(xuiEditSetSelection(editor,7,11)==XUI_OK && !xuiEditCanUndo(editor));
    CHECK(lock_clipboard(&lock,desktop) && GetOpenClipboardWindow()!=NULL);
    DWORD sequence=GetClipboardSequenceNumber();
    int result=xuiEditCut(editor);
    printf("%s locked cut result=%d, text unchanged=%d, can undo=%d\n",multiline ? "TextEdit" : "Input",
        result,!strcmp(xuiEditGetText(editor),message),xuiEditCanUndo(editor));
    CHECK(native_text_writes==1 && GetClipboardSequenceNumber()==sequence);
    CHECK(result==XUI_ERROR_BACKEND_FAILED);
    CHECK(!strcmp(xuiEditGetText(editor),message) && !xuiEditCanUndo(editor));
    CHECK(xuiEditGetSelection(editor,&first,&last)==XUI_OK && first==7 && last==11);

done:
    unlock_clipboard(&lock);
    if (context) xuiDestroy(context);
    printf("%s locked native clipboard cut: %s\n",multiline ? "TextEdit" : "Input",failed ? "failed" : "preserved edit");
    if (failed) failures++;
}

int main(int argc,char** argv)
{
    /* Keep every probe, including a failed lock attempt, off the user desktop. */
    HWINSTA station=CreateWindowStationW(NULL,0,WINSTA_ALL_ACCESS,NULL);
    if(!station || !SetProcessWindowStation(station)) return 2;
    HDESK desktop=CreateDesktopW(L"Default",NULL,NULL,0,GENERIC_ALL,NULL);
    if(!desktop || !SetThreadDesktop(desktop)) return 2;
    xui_test_recorder_t proxy;
    xge_desc_t desc={.iRunMode=XGE_RUN_MANUAL}; DWORD original_sequence=GetClipboardSequenceNumber(),final_sequence;
    HMODULE module=GetModuleHandleW(NULL); char runtime[4096];
    int failed=0,xge_ready=0; unsigned modes=0;
    int plain_only=argc==2 && !strcmp(argv[1],"--plain-cut");
    if (argc!=1 && !plain_only) return 2;
    CHECK(module && GetModuleFileNameA(module,runtime,sizeof(runtime))>0);
    printf("Document native clipboard runtime: %s\n",runtime);
    CHECK(xgeInit(&desc)==XGE_OK); xge_ready=1;
    xuiTestRecorderInit(&proxy);
    exercise_plain_cut(&proxy,desktop,0);
    exercise_plain_cut(&proxy,desktop,1);
    for (unsigned mode=0;!plain_only && mode<4;mode++) {
        for (unsigned operation=0;operation<=CHANGED_EMPTY_PASTE;operation++) {
            exercise(&proxy,desktop,mode,operation,operation%2);
            if (operation<=LOCKED_CUT) exercise(&proxy,desktop,mode,operation,!(operation%2));
        }
        modes++;
    }
done:
    if (xge_ready) xgeUnit();
    final_sequence=GetClipboardSequenceNumber();
    printf("Document native clipboard: %u modes, %u failed cases, %u checks; native failures while locked, recorded successful/empty paths; clipboard sequence %lu -> %lu.\n",modes,failures,checks,(unsigned long)original_sequence,(unsigned long)final_sequence);
    return failed || failures ? 1 : 0;
}
