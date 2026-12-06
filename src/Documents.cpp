#define UNICODE
#define _UNICODE
#include "UiLanguage.h"
#include "../resources/DocumentUiStrings.h"
#include "DialogAppearance.h"
#include "AppState.h"
#include "Documents.h"
#include "Scintilla.h"
#include "TextUtil.h"
#include "SplitView.h"
#include "FileDrop.h"
#include "AutoScroll.h"
#include "Theme.h"
#include "ViewActions.h"
#include "ScreenLayout.h"
#include "Folding.h"
#include "SettingsSession.h"
#include "LargeDocument.h"
#include <cstring>

HWND createEditorControl() {
    HWND h=CreateWindowExW(0,L"Scintilla",L"",WS_CHILD|WS_CLIPSIBLINGS|WS_VSCROLL|WS_HSCROLL|WS_TABSTOP,0,34,100,100,mainWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
    if (!h) { themedMessageBox(mainWindow,tr(IDS_DOC_CREATE_EDITOR_FAILED),tr(IDS_DOC_ERROR),MB_ICONERROR); return nullptr; }
    SetWindowSubclass(h,editorWheelProc,1,0);
    installEditorFileDrop(h);
    installAutoScroll(h,AutoScrollSurface::Editor);
    sci(h,SCI_SETCODEPAGE,SC_CP_UTF8);
    sci(h,SCI_SETIMEINTERACTION,SC_IME_INLINE);
    return h;
}
void newDocument(const std::wstring& path, const std::string& contents, bool bom) {
    HWND h=createEditorControl(); if(!h) return;
    if(exceedsRichDocumentLimits(contents)) markLargeDocument(h);
    configureDocumentLexer(h,path);
    documents.push_back({h,path,false,bom});
    documents.back().pane=activePane();
    themeEditor(h,false);
    const auto eventMask=sci(h,SCI_GETMODEVENTMASK);
    sci(h,SCI_SETMODEVENTMASK,0);
    sci(h,SCI_SETUNDOCOLLECTION,0);
    if (!contents.empty()) sci(h,SCI_ADDTEXT,contents.size(),reinterpret_cast<LPARAM>(contents.data()));
    sci(h,SCI_SETUNDOCOLLECTION,1);
    sci(h,SCI_EMPTYUNDOBUFFER);
    sci(h,SCI_SETMODEVENTMASK,eventMask);
    if(!largeDocument(h) && lexerForPath(path) && strcmp(lexerForPath(path),"markdown")==0) refreshMarkdownFolds(h);
    sci(h,SCI_SETSAVEPOINT);
    documents.back().encoding=bom?TextEncoding::Utf8Bom:TextEncoding::Utf8;
    documents.back().lineEnding=detectLineEnding(contents);
    documents.back().characters=largeDocument(h)?contents.size():static_cast<size_t>(sci(h,SCI_COUNTCHARACTERS,0,sci(h,SCI_GETLENGTH)));
    if(documents.back().lineEnding==L"LF") sci(h,SCI_SETEOLMODE,SC_EOL_LF);
    else if(documents.back().lineEnding==L"CR") sci(h,SCI_SETEOLMODE,SC_EOL_CR);
    TCITEMW item{}; item.mask=TCIF_TEXT; std::wstring label=tabLabel(documents.back()); item.pszText=label.data();
    TabCtrl_InsertItem(paneTab(documents.back().pane),tabForDocument(static_cast<int>(documents.size()-1)),&item);
    layout(); selectDocument(static_cast<int>(documents.size()-1));
}

bool confirmSave(int i) {
    if (!documents[i].dirty) return true;
    if(i!=active) selectDocument(i);
    std::wstring question=uiFormat(IDS_DOC_SAVE_CHANGES_QUESTION,{title(documents[i])});
    int answer=themedMessageBox(mainWindow,question.c_str(),tr(IDS_DOC_CHANGES),MB_YESNOCANCEL|MB_ICONQUESTION);
    if (answer==IDCANCEL) return false;
    if (answer==IDNO) { documents[i].dirty=false; documents[i].recovered=false; synchronizeDocumentMetadata(i); return true; }
    return saveDocument(i);
}

void closeDocument(int index) {
    if(index<0) index=active;
    if(index<0 || index>=static_cast<int>(documents.size())) return;
    if(splitViewEnabled()) { closeSplitDocument(index); return; }
    int previouslyActive=active;
    bool closingActive=index==previouslyActive;
    if(index!=active && documents[index].dirty) selectDocument(index);
    if(!confirmSave(index)) {
        if(previouslyActive!=active) selectDocument(previouslyActive);
        return;
    }
    if(!documents[index].path.empty()) {
        recentlyClosedFiles.insert(recentlyClosedFiles.begin(),documents[index].path);
        if(recentlyClosedFiles.size()>10) recentlyClosedFiles.resize(10);
    }
    DestroyWindow(documents[index].edit);
    documents.erase(documents.begin()+index);
    TabCtrl_DeleteItem(tabs,index);
    if(closingActive) {
        active=-1;
        if(documents.empty()) newDocument(); else selectDocument(min(index,static_cast<int>(documents.size())-1));
    } else {
        int restored=previouslyActive-(index<previouslyActive?1:0);
        if(active==index) { active=-1; selectDocument(restored); }
        else { active=restored; TabCtrl_SetCurSel(tabs,active); updateTitle(); }
    }
    writeSession();
}
