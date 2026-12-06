#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "TagSearch.h"
#include "AppState.h"
#include "DialogAppearance.h"
#include "UiTextLayout.h"
#include "FileActions.h"
#include "MarkdownTags.h"
#include "NoteLinks.h"
#include "Scintilla.h"
#include "TextUtil.h"
#include "VaultSearchInternal.h"
#include "../resources/TagStrings.h"
#include <algorithm>
#include <windowsx.h>
#include <uxtheme.h>

namespace {
bool tagMatches(const std::wstring& candidate,const std::wstring& tag) {
    return candidate==tag || (candidate.size()>tag.size() && candidate[tag.size()]==L'/' &&
                              candidate.compare(0,tag.size(),tag)==0);
}
bool markdownFile(const std::filesystem::path& path) {
    return _wcsicmp(path.extension().c_str(),L".md")==0;
}
HWND dialog{},tags{},notes{},tagLabel{},noteLabel{},openButton{};
std::wstring selectedTag;
std::vector<std::wstring> tagRows;
std::vector<std::filesystem::path> noteRows;
VaultTags current;
bool refreshPending{};
constexpr int tagListId=3001,noteListId=3002,openId=3003;

void drawTagListRow(const DRAWITEMSTRUCT& item) {
    auto rect=item.rcItem;
    const auto dc=item.hDC;
    const bool selected=(item.itemState&ODS_SELECTED)!=0;
    SetDCBrushColor(dc,selected?dialogSelection(dark):dialogInputBackground(dark));
    FillRect(dc,&rect,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    if(item.itemID!=static_cast<UINT>(-1)) {
        auto length=SendMessageW(item.hwndItem,LB_GETTEXTLEN,item.itemID,0);
        if(length>0) {
            std::wstring text(static_cast<size_t>(length)+1,L'\0');
            SendMessageW(item.hwndItem,LB_GETTEXT,item.itemID,reinterpret_cast<LPARAM>(text.data()));
            auto previous=uiFont?SelectObject(dc,uiFont):nullptr;
            SetTextColor(dc,dialogText(dark));
            SetBkMode(dc,TRANSPARENT);
            rect.left+=4;
            DrawTextW(dc,text.c_str(),-1,&rect,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
            if(previous) SelectObject(dc,previous);
        }
    }
    if((item.itemState&ODS_FOCUS) && !(item.itemState&ODS_NOFOCUSRECT))
        drawThemedFocusRect(dc,item.rcItem,dark);
}

void selectTag() {
    auto row=SendMessageW(tags,LB_GETCURSEL,0,0);
    if(row>=0 && static_cast<size_t>(row)<tagRows.size()) selectedTag=tagRows[row];
    noteRows=notesWithTag(current,selectedTag);
    SendMessageW(notes,LB_RESETCONTENT,0,0);
    for(const auto& path:noteRows) {
        auto label=path.lexically_relative(rootFolder).wstring();
        if(label.empty()) label=path.filename().wstring();
        SendMessageW(notes,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
    }
    if(!noteRows.empty()) SendMessageW(notes,LB_SETCURSEL,0,0);
    EnableWindow(openButton,!noteRows.empty());
}
void openSelectedNote() {
    auto row=SendMessageW(notes,LB_GETCURSEL,0,0);
    if(row>=0 && static_cast<size_t>(row)<noteRows.size()) loadFile(noteRows[row].wstring());
}
void layoutTagSearch(int width,int height) {
    if(!dialog || !tagLabel || !noteLabel || !tags || !notes || !openButton) return;
    const int dpi=uiLayout::dpi(dialog);
    auto s=[&](int value){return uiLayout::scale(value,dpi);};
    const int margin=s(12),half=(std::max)(1,(width-3*margin)/2);
    int buttonWidth=s(110),buttonHeight=s(26),labelHeight=s(20);
    if(auto dc=GetDC(dialog)) {
        for(UINT id:{IDS_TAGS,IDS_TAG_NOTES})
            labelHeight=(std::max)(labelHeight,int(uiLayout::measure(dc,uiFont,wikiUiText(id).c_str()).cy)+s(3));
        buttonWidth=uiLayout::buttonWidth(dc,uiFont,wikiUiText(IDS_TAG_OPEN).c_str(),110,dpi);
        buttonHeight=(std::max)(buttonHeight,int(uiLayout::measure(dc,uiFont,wikiUiText(IDS_TAG_OPEN).c_str()).cy)+s(8));
        ReleaseDC(dialog,dc);
    }
    const int listY=margin+labelHeight+s(4),buttonY=height-margin-buttonHeight;
    MoveWindow(tagLabel,margin,margin,half,labelHeight,TRUE);
    MoveWindow(noteLabel,2*margin+half,margin,half,labelHeight,TRUE);
    MoveWindow(tags,margin,listY,half,(std::max)(1,buttonY-s(10)-listY),TRUE);
    MoveWindow(notes,2*margin+half,listY,half,(std::max)(1,buttonY-s(10)-listY),TRUE);
    MoveWindow(openButton,(std::max)(margin,width-margin-buttonWidth),buttonY,buttonWidth,buttonHeight,TRUE);
}
LRESULT CALLBACK tagSearchProc(HWND h,UINT msg,WPARAM w,LPARAM l) {
    switch(msg) {
    case WM_GETMINMAXINFO: {
        const int dpi=uiLayout::dpi(h);
        int half=uiLayout::scale(150,dpi);
        for(UINT id:{IDS_TAGS,IDS_TAG_NOTES})
            half=(std::max)(half,int(uiLayout::measureWindow(h,uiFont,wikiUiText(id).c_str()).cx)+uiLayout::scale(8,dpi));
        auto* sizes=reinterpret_cast<MINMAXINFO*>(l);
        sizes->ptMinTrackSize={(std::max)(uiLayout::scale(360,dpi),2*half+uiLayout::scale(52,dpi)),uiLayout::scale(230,dpi)};
        return 0;
    }
    case WM_SIZE: layoutTagSearch(LOWORD(l),HIWORD(l)); return 0;
    case WM_MEASUREITEM: {
        auto& item=*reinterpret_cast<MEASUREITEMSTRUCT*>(l);
        if(item.CtlID!=tagListId && item.CtlID!=noteListId) break;
        item.itemHeight=MulDiv(22,GetDpiForWindow(h),96);
        return TRUE;
    }
    case WM_DRAWITEM: {
        auto& item=*reinterpret_cast<DRAWITEMSTRUCT*>(l);
        if(item.CtlID==openId) drawDialogButton(item,dark);
        else if(item.CtlID==tagListId || item.CtlID==noteListId) drawTagListRow(item);
        else break;
        return TRUE;
    }
    case WM_COMMAND:
        if(LOWORD(w)==tagListId && HIWORD(w)==LBN_SELCHANGE) selectTag();
        if(LOWORD(w)==openId || (LOWORD(w)==noteListId && HIWORD(w)==LBN_DBLCLK)) openSelectedNote();
        return 0;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORLISTBOX: {
        auto dc=reinterpret_cast<HDC>(w);
        const auto background=msg==WM_CTLCOLORLISTBOX?dialogInputBackground(dark):dialogBackground(dark);
        SetTextColor(dc,dialogText(dark));
        SetBkColor(dc,background);
        SetDCBrushColor(dc,background);
        return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
    }
    case WM_ERASEBKGND: {
        auto dc=reinterpret_cast<HDC>(w);
        RECT rect{}; GetClientRect(h,&rect);
        SetDCBrushColor(dc,dialogBackground(dark));
        FillRect(dc,&rect,static_cast<HBRUSH>(GetStockObject(DC_BRUSH))); return 1;
    }
    case WM_NCDESTROY:
        dialog=nullptr; tags=nullptr; notes=nullptr; tagLabel=nullptr; noteLabel=nullptr; openButton=nullptr;
        current.clear(); noteRows.clear(); tagRows.clear(); refreshPending=false;
        break;
    }
    return DefWindowProcW(h,msg,w,l);
}
}
VaultTags currentVaultTags() {
    VaultTags result;
    if(auto index=currentVaultIndex()) for(const auto& entry:index->files) {
        const auto& file=*entry.second;
        if(file.searchable && markdownFile(file.path)) result.emplace(file.path,file.tags);
    }
    if(rootFolder.empty()) return result;
    for(const auto& doc:documents) {
        if(!doc.dirty || doc.path.empty() || !markdownFile(doc.path)) continue;
        const auto path=std::filesystem::path(doc.path).lexically_normal();
        auto relative=path.lexically_relative(rootFolder);
        if(relative.empty() || *relative.begin()==L"..") continue;
        auto row=std::find_if(result.begin(),result.end(),[&](const auto& item){return _wcsicmp(item.first.c_str(),path.c_str())==0;});
        auto size=sci(doc.edit,SCI_GETLENGTH);
        if(size<0 || largeDocument(doc.edit) || static_cast<size_t>(size)>maxFileBytes) {
            if(row!=result.end()) result.erase(row);
            continue;
        }
        std::string text(static_cast<size_t>(size)+1,'\0');
        sci(doc.edit,SCI_GETTEXT,text.size(),reinterpret_cast<LPARAM>(text.data()));
        text.resize(size);
        if(row!=result.end()) row->second=markdownDocumentTags(text);
        else result.emplace(path,markdownDocumentTags(text));
    }
    return result;
}
std::map<std::wstring,size_t> tagUsage(const VaultTags& catalog,bool parents) {
    std::map<std::wstring,size_t> results;
    for(const auto& entry:catalog) for(const auto& raw:entry.second) {
        auto name=pathKey(raw);
        ++results[name];
        if(parents) for(size_t slash=name.find(L'/');slash!=std::wstring::npos;slash=name.find(L'/',slash+1))
            if(slash) ++results[name.substr(0,slash)];
    }
    return results;
}
std::vector<std::filesystem::path> notesWithTag(const VaultTags& catalog,const std::wstring& tag) {
    std::vector<std::filesystem::path> matches;
    if(tag.empty()) return matches;
    auto key=pathKey(tag);
    for(const auto& entry:catalog)
        if(std::any_of(entry.second.begin(),entry.second.end(),[&](const auto& candidate){return tagMatches(pathKey(candidate),key);}))
            matches.push_back(entry.first);
    return matches;
}
std::vector<std::wstring> tagCompletionOptions(const std::wstring& query) {
    std::vector<std::wstring> result;
    const auto key=pathKey(query);
    for(const auto& entry:tagUsage(currentVaultTags(),false)) {
        if(entry.first!=key && entry.first.compare(0,key.size(),key)==0) result.push_back(L"#"+entry.first);
        if(result.size()==100) break;
    }
    return result;
}
void refreshTagSearch() {
    refreshPending=false;
    if(!dialog) return;
    current=currentVaultTags();
    tagRows.clear();
    SendMessageW(tags,LB_RESETCONTENT,0,0);
    int selection=-1;
    for(const auto& entry:tagUsage(current,true)) {
        if(entry.first==selectedTag) selection=static_cast<int>(tagRows.size());
        tagRows.push_back(entry.first);
        auto label=L"#"+entry.first+L" ("+std::to_wstring(entry.second)+L")";
        SendMessageW(tags,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
    }
    if(selection<0 && selectedTag.empty() && !tagRows.empty()) selection=0;
    SendMessageW(tags,LB_SETCURSEL,selection,0);
    selectTag();
}
void scheduleTagSearchRefresh() {
    if(dialog && !refreshPending) {
        refreshPending=true;
        if(!PostMessageW(mainWindow,tagSearchRefreshMessage,0,0)) refreshPending=false;
    }
}
void rethemeTagSearch() {
    if(!dialog) return;
    themeOwnedDialogCaption(dialog,dark);
    for(HWND control:{tags,notes})
        SetWindowTheme(control,dark?L"DarkMode_Explorer":L"Explorer",nullptr);
    RedrawWindow(dialog,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_FRAME|RDW_ALLCHILDREN|RDW_UPDATENOW);
}
void showTagSearch(const std::wstring& tag) {
    selectedTag=pathKey(tag);
    const bool opening=!dialog || !IsWindowVisible(dialog);
    if(!dialog) {
        auto instance=GetModuleHandleW(nullptr);
        constexpr auto name=L"NativeNotesTagSearch";
        WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=name; wc.lpfnWndProc=tagSearchProc;
        wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        RegisterClassW(&wc);
        const int dpi=uiLayout::dpi(mainWindow);
        dialog=CreateWindowExW(0,name,wikiUiText(IDS_TAG_SEARCH).c_str(),
                              WS_CAPTION|WS_SYSMENU|WS_THICKFRAME|WS_CLIPCHILDREN,0,0,uiLayout::scale(570,dpi),uiLayout::scale(450,dpi),
                              mainWindow,nullptr,instance,nullptr);
        if(!dialog) return;
        auto make=[&](const wchar_t* type,UINT label,int id,DWORD style) {
            auto control=CreateWindowExW(0,type,label?wikiUiText(label).c_str():L"",WS_CHILD|WS_VISIBLE|style,
                                        0,0,0,0,dialog,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),instance,nullptr);
            SendMessageW(control,WM_SETFONT,reinterpret_cast<WPARAM>(uiFont),TRUE);
            return control;
        };
        tagLabel=make(L"STATIC",IDS_TAGS,0,0); noteLabel=make(L"STATIC",IDS_TAG_NOTES,0,0);
        const DWORD listStyle=WS_TABSTOP|WS_VSCROLL|WS_BORDER|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|
                              LBS_OWNERDRAWFIXED|LBS_HASSTRINGS;
        tags=make(L"LISTBOX",0,tagListId,listStyle);
        notes=make(L"LISTBOX",0,noteListId,listStyle);
        openButton=make(L"BUTTON",IDS_TAG_OPEN,openId,WS_TABSTOP|BS_OWNERDRAW);
        RECT rect{}; GetClientRect(dialog,&rect); layoutTagSearch(rect.right,rect.bottom);
    }
    refreshTagSearch();
    rethemeTagSearch();
    if(opening) {
        RECT rect{}; GetWindowRect(dialog,&rect);
        centerOwnedDialog(dialog,mainWindow,rect.right-rect.left,rect.bottom-rect.top,true);
    }
    ShowWindow(dialog,SW_SHOW);
    SetForegroundWindow(dialog);
    SetFocus(tags);
}
bool openEditorTagAt(HWND edit,LPARAM point) {
    if(sci(edit,SCI_GETSELECTIONSTART)!=sci(edit,SCI_GETSELECTIONEND)) return false;
    auto pos=sci(edit,SCI_POSITIONFROMPOINTCLOSE,GET_X_LPARAM(point),GET_Y_LPARAM(point));
    const auto length=sci(edit,SCI_GETLENGTH);
    if(pos<0 || pos>=length || sci(edit,SCI_GETSTYLEAT,pos)!=markdownTagStyle) return false;
    auto first=pos,last=pos+1;
    while(first>0 && sci(edit,SCI_GETSTYLEAT,first-1)==markdownTagStyle) --first;
    while(last<length && sci(edit,SCI_GETSTYLEAT,last)==markdownTagStyle) ++last;
    std::string text(static_cast<size_t>(last-first)+1,'\0');
    Sci_TextRangeFull range{{first,last},text.data()};
    sci(edit,SCI_GETTEXTRANGEFULL,0,reinterpret_cast<LPARAM>(&range));
    showTagSearch(wideUtf8(text.substr(1,last-first-1)));
    return true;
}
