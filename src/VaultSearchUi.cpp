#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "UiLanguage.h"
#include "UiTextLayout.h"
#include "../resources/DocumentUiStrings.h"
#include "ThemePalette.h"
#include "DialogAppearance.h"
#include "AutoScroll.h"
#include "VaultIndex.h"
#include "VaultIndexPolicy.h"
#include "NoteLinks.h"
#include "../resources/VaultIndexStrings.h"
#include "VaultSearch.h"
#include "AppState.h"
#include "ScreenLayout.h"
#include "FileActions.h"
#include "FileTree.h"
#include "FindReplace.h"
#include "Ids.h"
#include "Scintilla.h"
#include "TextUtil.h"
#include "VaultSearchInternal.h"
#include <algorithm>
#include <climits>
#include <cstdlib>
#include <uxtheme.h>

HWND vaultResultsTree{},vaultBackButton{},vaultCancelButton{};
HWND vaultCaseButton{},vaultWordButton{},vaultRegexButton{};
static bool showing=false,working=false;
static std::wstring statusLine;
static RECT vaultStatusArea{};
static std::wstring previousNameFilter;
static std::vector<std::unique_ptr<VaultHit>> visibleHits;
static std::unique_ptr<VaultHit> pendingNavigation;

bool vaultSearchVisible() { return showing; }
const std::wstring& vaultSearchStatusLine() { return statusLine; }
static LRESULT CALLBACK vaultFilterProc(HWND control,UINT message,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR) {
    if(message==WM_KEYDOWN && w==VK_RETURN) {
        if(!showing) showVaultSearch();
        else { KillTimer(mainWindow,3); runVaultSearch(); }
        return 0;
    }
    if(message==WM_KEYDOWN && w==VK_ESCAPE && showing) { leaveVaultSearch(); return 0; }
    if(message==WM_NCDESTROY) RemoveWindowSubclass(control,vaultFilterProc,1);
    return DefSubclassProc(control,message,w,l);
}
void createVaultSearchControls(HWND parent,HINSTANCE instance) {
    SetWindowSubclass(filterBox,vaultFilterProc,1,0);
    vaultBackButton=CreateWindowExW(0,L"BUTTON",tr(IDS_DOC_SEARCH_BACK_TO_VAULT),WS_CHILD|BS_OWNERDRAW,
        8,37,95,30,parent,reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_VAULT_BACK)),instance,nullptr);
    vaultCancelButton=CreateWindowExW(0,L"BUTTON",tr(IDS_DOC_CANCEL),WS_CHILD|BS_OWNERDRAW,
        160,37,55,30,parent,reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_VAULT_CANCEL)),instance,nullptr);
    vaultCaseButton=CreateWindowExW(0,L"BUTTON",tr(IDS_DOC_SEARCH_CASE),WS_CHILD|BS_OWNERDRAW,
        10,102,36,25,parent,reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_FIND_CASE)),instance,nullptr);
    vaultWordButton=CreateWindowExW(0,L"BUTTON",tr(IDS_DOC_SEARCH_WORD),WS_CHILD|BS_OWNERDRAW,
        50,102,44,25,parent,reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_FIND_WORD)),instance,nullptr);
    vaultRegexButton=CreateWindowExW(0,L"BUTTON",tr(IDS_DOC_SEARCH_REGEX),WS_CHILD|BS_OWNERDRAW,
        98,102,36,25,parent,reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_FIND_REGEX)),instance,nullptr);
    vaultResultsTree=CreateWindowExW(0,WC_TREEVIEWW,L"",WS_CHILD|WS_CLIPSIBLINGS|TVS_HASBUTTONS|
        TVS_NOHSCROLL|TVS_SHOWSELALWAYS|TVS_INFOTIP,0,158,248,500,parent,nullptr,instance,nullptr);
    TreeView_SetExtendedStyle(vaultResultsTree,TVS_EX_DOUBLEBUFFER,TVS_EX_DOUBLEBUFFER);
    installAutoScroll(vaultResultsTree,AutoScrollSurface::Tree);
    if(HWND tip=TreeView_GetToolTips(vaultResultsTree)) SendMessageW(tip,TTM_SETMAXTIPWIDTH,0,800);
}
VaultSearchHeaderLayout measureVaultSearchHeader(HDC dc,HFONT font,int dpi,int side,int treeHeight,const wchar_t* text) {
    VaultSearchHeaderLayout r{};
    auto s=[&](int value){return uiLayout::scale(value,dpi);};
    auto width=[&](UINT id,int minimum) {
        return std::max(s(minimum),static_cast<int>(uiLayout::measure(dc,font,tr(id)).cx)+s(14));
    };
    const int back=width(IDS_DOC_SEARCH_BACK_TO_VAULT,76),cancel=width(IDS_DOC_CANCEL,56);
    const int matchCase=width(IDS_DOC_SEARCH_CASE,36),word=width(IDS_DOC_SEARCH_WORD,44),regex=width(IDS_DOC_SEARCH_REGEX,36);
    r.minimumWidth=std::max({back+cancel+s(22),matchCase+word+regex+s(24),
        static_cast<int>(uiLayout::measure(dc,font,tr(IDS_DOC_SEARCH_VAULT_PLACEHOLDER)).cx)+s(34)});
    const int right=std::max(s(9),side-s(8));
    const int cancelWidth=std::min(cancel,std::max(1,(right-s(8))/2));
    r.cancel={right-cancelWidth,s(37),right,s(67)};
    r.back={s(8),s(37),std::min(s(8)+back,std::max(s(9),static_cast<int>(r.cancel.left)-s(6))),s(67)};
    int x=s(10);
    auto option=[&](int w) {
        RECT box{x,s(102),std::min(x+w,right),s(127)};
        if(box.right<=box.left) box.right=box.left+1;
        x=box.right+s(4); return box;
    };
    r.matchCase=option(matchCase); r.word=option(word); r.regex=option(regex);
    r.status={s(8),s(130),right,s(156)};
    int wrap=std::max(1,static_cast<int>(r.status.right-r.status.left));
    auto measured=uiLayout::measure(dc,font,text,wrap);
    const int statusLimit=std::max(s(26),std::min(s(180),s(102)+treeHeight-s(130)-s(26)));
    r.status.bottom=r.status.top+std::clamp(static_cast<int>(measured.cy)+2*s(3),s(26),statusLimit);
    r.results={s(12),r.status.bottom+s(2),std::max(s(13),side-s(24)),0};
    r.results.bottom=std::max<LONG>(r.results.top+1,s(102)+treeHeight);
    return r;
}
int vaultSearchMinimumWidth(HWND owner) {
    auto dc=GetDC(owner);
    if(!dc) return 160;
    auto r=measureVaultSearchHeader(dc,uiFont,uiLayout::dpi(owner),240,400,L"");
    ReleaseDC(owner,dc);
    return r.minimumWidth;
}
void layoutVaultSearchControls(int side,int height,bool collapsed) {
    bool visible=showing && !collapsed;
    ShowWindow(vaultResultsTree,visible?SW_SHOW:SW_HIDE);
    ShowWindow(vaultBackButton,visible?SW_SHOW:SW_HIDE);
    ShowWindow(vaultCancelButton,visible && working?SW_SHOW:SW_HIDE);
    for(HWND button:{vaultCaseButton,vaultWordButton,vaultRegexButton}) ShowWindow(button,visible?SW_SHOW:SW_HIDE);
    if(!visible) return;
    auto dc=GetDC(mainWindow);
    auto r=measureVaultSearchHeader(dc,uiFont,uiLayout::dpi(mainWindow),side,height,statusLine.c_str());
    ReleaseDC(mainWindow,dc);
    vaultStatusArea=r.status;
    auto move=[](HWND control,RECT box) {
        MoveWindow(control,box.left,box.top,std::max(1L,box.right-box.left),std::max(1L,box.bottom-box.top),TRUE);
    };
    move(vaultBackButton,r.back); move(vaultCancelButton,r.cancel);
    move(vaultCaseButton,r.matchCase); move(vaultWordButton,r.word); move(vaultRegexButton,r.regex);
    move(vaultResultsTree,r.results);
}
void themeVaultSearchControls() {
    if(!vaultResultsTree) return;
    SetWindowTheme(vaultResultsTree,dark?L"DarkMode_Explorer":L"Explorer",nullptr);
    useThemedTreeFocus(vaultResultsTree);
    TreeView_SetBkColor(vaultResultsTree,themeColor(Tone::Sidebar,dark?RGB(31,31,31):RGB(249,249,249),dark));
    TreeView_SetTextColor(vaultResultsTree,themeColor(Tone::Text,dark?RGB(227,227,227):RGB(31,31,31),dark));
    InvalidateRect(vaultResultsTree,nullptr,TRUE);
    InvalidateRect(vaultBackButton,nullptr,TRUE);
    InvalidateRect(vaultCancelButton,nullptr,TRUE);
    for(HWND button:{vaultCaseButton,vaultWordButton,vaultRegexButton}) InvalidateRect(button,nullptr,TRUE);
}
void paintVaultSearchHeader(HDC dc,int side) {
    if(!showing) return;
    RECT area=vaultStatusArea;
    if(IsRectEmpty(&area)) area={8,130,side-8,156};
    HBRUSH background=CreateSolidBrush(themeColor(Tone::Chrome,dark?RGB(32,32,32):RGB(243,243,243),dark));
    FillRect(dc,&area,background); DeleteObject(background);
    SetBkMode(dc,TRANSPARENT);
    SetTextColor(dc,themeColor(Tone::Muted,dark?RGB(163,163,163):RGB(94,94,94),dark));
    HFONT old=reinterpret_cast<HFONT>(SelectObject(dc,uiFont));
    InflateRect(&area,0,-uiLayout::scale(3,uiLayout::dpi(mainWindow)));
    DrawTextW(dc,statusLine.c_str(),-1,&area,DT_WORDBREAK|DT_NOPREFIX|DT_END_ELLIPSIS);
    SelectObject(dc,old);
}
bool paintVaultSearchButton(const DRAWITEMSTRUCT& item) {
    if(item.hwndItem!=vaultBackButton && item.hwndItem!=vaultCancelButton &&
       item.hwndItem!=vaultCaseButton && item.hwndItem!=vaultWordButton && item.hwndItem!=vaultRegexButton) return false;
    bool on=(item.hwndItem==vaultCaseButton && findCase) ||
            (item.hwndItem==vaultWordButton && findWord) ||
            (item.hwndItem==vaultRegexButton && findRegex);
    HBRUSH background=CreateSolidBrush(on?themeColor(Tone::Selection,dark?RGB(47,47,47):RGB(204,228,247)):
                                          themeColor(Tone::Surface,dark?RGB(39,39,39):RGB(236,236,236)));
    FillRect(item.hDC,&item.rcItem,background); DeleteObject(background);
    SetBkMode(item.hDC,TRANSPARENT);
    SetTextColor(item.hDC,themeColor(Tone::Text,dark?RGB(227,227,227):RGB(31,31,31),dark));
    HFONT old=reinterpret_cast<HFONT>(SelectObject(item.hDC,uiFont));
    auto label=uiLayout::windowText(item.hwndItem);
    DrawTextW(item.hDC,label.c_str(),-1,
              const_cast<RECT*>(&item.rcItem),DT_SINGLELINE|DT_CENTER|DT_VCENTER);
    SelectObject(item.hDC,old);
    return true;
}
static void scrollToResult(const VaultHit& hit) {
    if(!loadFile(hit.path) || active<0) return;
    HWND edit=documents[active].edit;
    if(!readMode) {
        auto length=static_cast<size_t>(sci(edit,SCI_GETLENGTH));
        auto first=std::min(hit.byteStart,length);
        auto last=std::min(first+hit.byteLength,length);
        sci(edit,SCI_SETSEL,last,first);
        sci(edit,SCI_SCROLLCARET);
        return;
    }
    LONG previewLength=GetWindowTextLengthW(preview);
    LONG sourceLength=static_cast<LONG>(sci(edit,SCI_GETLENGTH));
    LONG wanted=sourceLength>0?static_cast<LONG>(static_cast<long long>(hit.byteStart)*previewLength/sourceLength):0;
    LONG position=-1;
    if(!hit.matchText.empty()) {
        FINDTEXTEXW match{}; match.lpstrText=const_cast<LPWSTR>(hit.matchText.c_str());
        LONG from=0,bestDistance=LONG_MAX;
        for(int i=0;i<10000 && from<previewLength;++i) {
            match.chrg={from,-1};
            if(SendMessageW(preview,EM_FINDTEXTEXW,FR_DOWN,reinterpret_cast<LPARAM>(&match))<0) break;
            LONG distance=std::abs(match.chrgText.cpMin-wanted);
            if(distance<bestDistance) { bestDistance=distance; position=match.chrgText.cpMin; }
            from=std::max(match.chrgText.cpMax,match.chrgText.cpMin+1);
            if(match.chrgText.cpMin>wanted && distance>bestDistance) break;
        }
    }
    if(position<0) {
        LONG lastLine=static_cast<LONG>(SendMessageW(preview,EM_GETLINECOUNT,0,0))-1;
        position=static_cast<LONG>(SendMessageW(preview,EM_LINEINDEX,
            std::min<LONG>(std::max<LONG>(0,hit.line-1),std::max<LONG>(0,lastLine)),0));
    }
    POINTL point{};
    SendMessageW(preview,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&point),position);
    POINT scroll{}; SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
    scroll.y=std::max<LONG>(0,scroll.y+point.y-45);
    SendMessageW(preview,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
    documents[active].previewScroll=scroll;
    documents[active].previewScrollValid=true;
    HideCaret(preview);
}
LRESULT handleVaultSearchNotify(NMHDR* n) {
    if(n->code==TVN_GETINFOTIPW) {
        auto* tip=reinterpret_cast<NMTVGETINFOTIPW*>(n);
        TVITEMW item{}; item.mask=TVIF_PARAM; item.hItem=tip->hItem;
        if(TreeView_GetItem(vaultResultsTree,&item) && item.lParam && tip->pszText && tip->cchTextMax>0) {
            const auto& hit=*reinterpret_cast<VaultHit*>(item.lParam);
            if(hit.fullLine) wcsncpy_s(tip->pszText,tip->cchTextMax,hit.fullLine->c_str(),_TRUNCATE);
        }
        return 0;
    }
    if(n->code==TVN_SELCHANGEDW) {
        auto* change=reinterpret_cast<NMTREEVIEWW*>(n);
        if(change->itemNew.lParam) {
            pendingNavigation=std::make_unique<VaultHit>(*reinterpret_cast<VaultHit*>(change->itemNew.lParam));
            PostMessageW(mainWindow,WM_APP+8,0,0);
        }
        return 0;
    }
    if(n->code!=NM_CUSTOMDRAW) return 0;
    auto* draw=reinterpret_cast<NMTVCUSTOMDRAW*>(n);
    if(draw->nmcd.dwDrawStage==CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
    if(draw->nmcd.dwDrawStage==CDDS_ITEMPOSTPAINT) {
        drawThemedTreeFocus(vaultResultsTree,draw->nmcd.hdc,reinterpret_cast<HTREEITEM>(draw->nmcd.dwItemSpec));
        return CDRF_DODEFAULT;
    }
    if(draw->nmcd.dwDrawStage!=CDDS_ITEMPREPAINT) return CDRF_DODEFAULT;
    if(!draw->nmcd.lItemlParam) {
        const bool selected=(draw->nmcd.uItemState&CDIS_SELECTED)!=0;
        draw->clrText=activePaletteTone(Tone::Text);
        draw->clrTextBk=themeColor(selected?Tone::Selection:Tone::Sidebar,
            selected?(dark?RGB(38,79,120):RGB(204,228,247)):(dark?RGB(31,31,31):RGB(249,249,249)));
        return CDRF_NOTIFYPOSTPAINT;
    }
    const auto& hit=*reinterpret_cast<VaultHit*>(draw->nmcd.lItemlParam);
    RECT item{}; if(!TreeView_GetItemRect(vaultResultsTree,reinterpret_cast<HTREEITEM>(draw->nmcd.dwItemSpec),&item,TRUE)) return CDRF_DODEFAULT;
    RECT client{}; GetClientRect(vaultResultsTree,&client);
    RECT row{0,item.top,client.right,item.bottom};
    bool selected=(draw->nmcd.uItemState&CDIS_SELECTED)!=0;
    HBRUSH background=CreateSolidBrush(selected?(themeColor(Tone::Selection,dark?RGB(38,79,120):RGB(204,228,247),dark)):
                                       (themeColor(Tone::Sidebar,dark?RGB(31,31,31):RGB(249,249,249),dark)));
    FillRect(draw->nmcd.hdc,&row,background); DeleteObject(background);
    int saved=SaveDC(draw->nmcd.hdc);
    IntersectClipRect(draw->nmcd.hdc,item.left,row.top,client.right,row.bottom);
    HFONT old=reinterpret_cast<HFONT>(SelectObject(draw->nmcd.hdc,uiFont));
    SetBkMode(draw->nmcd.hdc,TRANSPARENT);
    SetTextColor(draw->nmcd.hdc,themeColor(Tone::Text,dark?RGB(227,227,227):RGB(31,31,31),dark));
    std::wstring display=hit.display;
    size_t before=std::min(hit.highlight,display.size());
    size_t match=std::min(hit.highlightLength,display.size()-before);
    if(hit.fullLine && hit.matchLength) {
        const auto& line=*hit.fullLine;
        auto prefix=std::to_wstring(hit.line)+L": ";
        size_t start=hit.matchOffset>20?hit.matchOffset-20:0;
        size_t end=std::min(line.size(),hit.matchOffset+hit.matchLength+40);
        const int available=std::max<LONG>(1,client.right-item.left-4);
        for(;;) {
            std::wstring leading=prefix+(start?L"…":L"");
            std::wstring throughMatch=leading+line.substr(start,hit.matchOffset+hit.matchLength-start);
            std::replace(throughMatch.begin(),throughMatch.end(),L'\t',L' ');
            SIZE measured{};
            GetTextExtentPoint32W(draw->nmcd.hdc,throughMatch.c_str(),static_cast<int>(throughMatch.size()),&measured);
            if(measured.cx<=available || start>=hit.matchOffset) break;
            ++start;
        }
        display=prefix+(start?L"…":L"")+line.substr(start,end-start)+(end<line.size()?L"…":L"");
        std::replace(display.begin(),display.end(),L'\t',L' ');
        before=prefix.size()+(start?1:0)+hit.matchOffset-start;
        match=hit.matchLength;
    }
    int x=item.left,y=item.top+2;
    SIZE width{};
    if(before) {
        TextOutW(draw->nmcd.hdc,x,y,display.c_str(),static_cast<int>(before));
        GetTextExtentPoint32W(draw->nmcd.hdc,display.c_str(),static_cast<int>(before),&width); x+=width.cx;
    }
    if(match) {
        GetTextExtentPoint32W(draw->nmcd.hdc,display.c_str()+before,static_cast<int>(match),&width);
        RECT mark{x,item.top,x+width.cx,item.bottom};
        HBRUSH highlight=CreateSolidBrush(themeColor(Tone::Search,dark?RGB(107,83,24):RGB(255,224,138),dark));
        FillRect(draw->nmcd.hdc,&mark,highlight); DeleteObject(highlight);
        TextOutW(draw->nmcd.hdc,x,y,display.c_str()+before,static_cast<int>(match)); x+=width.cx;
    }
    auto after=before+match;
    if(after<display.size()) TextOutW(draw->nmcd.hdc,x,y,display.c_str()+after,static_cast<int>(display.size()-after));
    SelectObject(draw->nmcd.hdc,old); RestoreDC(draw->nmcd.hdc,saved);
    if(selected && GetFocus()==vaultResultsTree) drawThemedFocusRect(draw->nmcd.hdc,row,dark);
    return CDRF_SKIPDEFAULT;
}
void handleVaultSearchNavigation() {
    auto hit=std::move(pendingNavigation);
    if(showing && hit) scrollToResult(*hit);
}
void showVaultSearch() {
    if(!showing) {
        int length=GetWindowTextLengthW(filterBox);
        previousNameFilter.resize(length+1);
        GetWindowTextW(filterBox,previousNameFilter.data(),length+1);
        previousNameFilter.resize(length);
    }
    if(findVisible) hideFind();
    showing=true;
    statusLine=tr(IDS_DOC_SEARCH_ENTER_TERM);
    SendMessageW(filterBox,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(tr(IDS_DOC_SEARCH_VAULT_PLACEHOLDER)));
    layout();
    scheduleVaultSearch();
    SetFocus(filterBox);
}
void leaveVaultSearch() {
    pendingNavigation.reset();
    KillTimer(mainWindow,3);
    cancelVaultSearch();
    showing=false;
    SendMessageW(filterBox,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(tr(IDS_DOC_SEARCH_FILTER_NAME)));
    SetWindowTextW(filterBox,previousNameFilter.c_str());
    layout(); InvalidateRect(mainWindow,nullptr,TRUE);
    SetFocus(filterBox);
}
void scheduleVaultSearch() {
    if(!showing) return;
    KillTimer(mainWindow,3);
    SetTimer(mainWindow,3,250,nullptr);
}
void runVaultSearch() {
    if(!showing) return;
    VaultRequest request;
    request.generation=nextVaultSearchGeneration();
    request.root=rootFolder;
    request.term=wideUtf8(fieldText(filterBox));
    request.caseSensitive=findCase; request.wholeWord=findWord; request.regex=findRegex;
    auto mode=hiddenItemsMode.load();
    request.showHidden=mode==HiddenItemsMode::Show || (mode==HiddenItemsMode::FollowExplorer && explorerShowsHiddenItems());
    pendingNavigation.reset(); TreeView_DeleteAllItems(vaultResultsTree); visibleHits.clear();
    if(request.root.empty()) { working=false; statusLine=tr(IDS_DOC_SEARCH_NEED_VAULT); layout(); InvalidateRect(mainWindow,nullptr,TRUE); return; }
    if(vaultRootTooBroad(request.root)) {
        cancelVaultSearch(); working=false;
        statusLine=wikiUiText(IDS_VAULT_ROOT_UNSAFE);
        layout(); InvalidateRect(mainWindow,nullptr,TRUE); return;
    }
    if(request.term.empty()) { working=false; statusLine=tr(IDS_DOC_SEARCH_ENTER_TERM); layout(); InvalidateRect(mainWindow,nullptr,TRUE); return; }
    for(const auto& doc:documents) if(doc.dirty && !doc.path.empty()) {
        auto size=static_cast<size_t>(sci(doc.edit,SCI_GETLENGTH));
        if(largeDocument(doc.edit) || size>maxFileBytes) {
            request.unsaved[pathKey(doc.path)]={};
            continue;
        }
        std::string text(size+1,'\0');
        sci(doc.edit,SCI_GETTEXT,size+1,reinterpret_cast<LPARAM>(text.data()));
        text.resize(size);
        request.unsaved[pathKey(doc.path)]=std::move(text);
    }
    queueVaultSearch(std::move(request));
    working=true; statusLine=uiFormat(IDS_DOC_SEARCH_PROGRESS,{L"0",std::filesystem::path(rootFolder).filename().wstring()});
    layout(); InvalidateRect(mainWindow,nullptr,TRUE);
    wakeVaultSearchWorker();
}
void cancelVaultSearch() {
    pendingNavigation.reset();
    cancelVaultSearchWork();
    working=false; statusLine=tr(IDS_DOC_SEARCH_CANCELLED);
    layout(); InvalidateRect(mainWindow,nullptr,TRUE);
}
void receiveVaultSearchProgress(WPARAM token) {
    if(canceled(token) || !showing) return;
    size_t files; std::wstring folder;
    readVaultSearchProgress(files,folder);
    statusLine=uiFormat(IDS_DOC_SEARCH_PROGRESS,{std::to_wstring(files),folder});
    RECT bounds{}; GetClientRect(mainWindow,&bounds);
    const auto dpi=uiLayout::dpi(mainWindow);
    const int side=sidebarWidth(bounds.right);
    auto dc=GetDC(mainWindow);
    RECT statusBounds{}; GetWindowRect(statusBar,&statusBounds);
    const int treeHeight=std::max(1,static_cast<int>(bounds.bottom-(statusBounds.bottom-statusBounds.top)-126));
    auto measured=measureVaultSearchHeader(dc,uiFont,dpi,side,treeHeight,statusLine.c_str());
    ReleaseDC(mainWindow,dc);
    RECT oldArea=vaultStatusArea;
    if(measured.status.bottom!=oldArea.bottom) layout();
    RECT area{};
    UnionRect(&area,&oldArea,&vaultStatusArea);
    InvalidateRect(mainWindow,&area,FALSE);
}
void receiveVaultSearchResults(WPARAM token) {
    if(canceled(token) || !showing) return;
    auto packet=takeVaultSearchPacket();
    if(!packet || packet->generation!=token) return;
    working=false;
    if(packet->invalidRegex) statusLine=tr(IDS_DOC_SEARCH_REGEX_ERROR);
    else {
        statusLine=uiFormat(IDS_DOC_SEARCH_COUNT,{std::to_wstring(packet->count),std::to_wstring(packet->files)});
        if(packet->count>maxShown) statusLine+=tr(IDS_DOC_SEARCH_LIMIT_SUFFIX);
    }
    pendingNavigation.reset(); TreeView_DeleteAllItems(vaultResultsTree); visibleHits.clear();
    for(auto& group:packet->groups) {
        if(group.shown.empty()) continue;
        auto name=std::filesystem::path(group.path).filename().wstring()+L" ("+std::to_wstring(group.count)+L")";
        TVINSERTSTRUCTW file{}; file.hParent=TVI_ROOT; file.hInsertAfter=TVI_LAST;
        file.item.mask=TVIF_TEXT|TVIF_CHILDREN; file.item.pszText=name.data(); file.item.cChildren=1;
        HTREEITEM parent=TreeView_InsertItem(vaultResultsTree,&file);
        for(auto& hit:group.shown) {
            visibleHits.push_back(std::make_unique<VaultHit>(std::move(hit)));
            TVINSERTSTRUCTW row{}; row.hParent=parent; row.hInsertAfter=TVI_LAST;
            row.item.mask=TVIF_TEXT|TVIF_PARAM; row.item.pszText=visibleHits.back()->display.data();
            row.item.lParam=reinterpret_cast<LPARAM>(visibleHits.back().get());
            TreeView_InsertItem(vaultResultsTree,&row);
        }
        TreeView_Expand(vaultResultsTree,parent,TVE_EXPAND);
    }
    layout(); InvalidateRect(mainWindow,nullptr,TRUE);
}
