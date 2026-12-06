#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "SplitView.h"
#include "OutlinePanel.h"
#include "BacklinkPanel.h"
#include "ThemePalette.h"
#include <cstdio>

namespace {
namespace fs=std::filesystem;
bool visible(HWND h) { return h && (GetWindowLongPtrW(h,GWL_STYLE)&WS_VISIBLE)!=0; }
std::string editorText(HWND edit) {
    auto length=static_cast<size_t>(sci(edit,SCI_GETLENGTH));
    std::string result(length+1,'\0'); sci(edit,SCI_GETTEXT,result.size(),reinterpret_cast<LPARAM>(result.data()));
    result.resize(length); return result;
}
std::wstring readerText(HWND reader) {
    std::wstring result(GetWindowTextLengthW(reader)+1,L'\0');
    result.resize(GetWindowTextW(reader,result.data(),static_cast<int>(result.size()))); return result;
}
RECT bounds(HWND window) { RECT rect{}; GetWindowRect(window,&rect); return rect; }
HWND editorFor(int pane,const fs::path& file) {
    for(int index:paneDocuments(pane)) if(documents[index].path==file.wstring()) return documents[index].edit;
    return nullptr;
}
std::wstring treeLabel(HWND tree,HTREEITEM item) {
    wchar_t text[200]{}; TVITEMW value{}; value.hItem=item; value.mask=TVIF_TEXT; value.pszText=text; value.cchTextMax=200;
    return TreeView_GetItem(tree,&value)?text:L"";
}
COLORREF paintedEdge(HWND window,int x,int y) {
    RECT rect{}; GetClientRect(window,&rect);
    HDC dc=CreateCompatibleDC(nullptr); HBITMAP bitmap=CreateBitmap(rect.right,rect.bottom,1,32,nullptr);
    auto old=SelectObject(dc,bitmap);
    SendMessageW(window,WM_PRINTCLIENT,reinterpret_cast<WPARAM>(dc),PRF_CLIENT);
    auto result=GetPixel(dc,x,y);
    SelectObject(dc,old); DeleteObject(bitmap); DeleteDC(dc);
    return result;
}
bool dragTab(HWND source,int index,HWND destination) {
    RECT tab{},target{}; if(!TabCtrl_GetItemRect(source,index,&tab) || !GetWindowRect(destination,&target)) return false;
    POINT end{target.right-10,(target.top+target.bottom)/2}; ScreenToClient(source,&end);
    int x=tab.left+8,y=(tab.top+tab.bottom)/2;
    SendMessageW(source,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));
    if(GetCapture()!=source) return false;
    SendMessageW(source,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(end.x,end.y));
    SendMessageW(source,WM_LBUTTONUP,0,MAKELPARAM(end.x,end.y));
    return GetCapture()!=source;
}
}

int main() {
    const std::string prefix="# Main\r\nbody\r\n## Child ##\r\n"
        "\x60\x60\x60\x60text\r\n# ignored\r\n\x60\x60\x60\r\n## also ignored\r\n\x60\x60\x60\x60\r\n"
        "~~~\n# hidden\n~~~\n    # indented code\n#not-heading\n"
        "### Grandchild\n###### Deep\n";
    auto parsed=parseOutline(prefix);
    if(parsed.size()!=4 || parsed[0].level!=1 || parsed[1].text!=L"Child" ||
       parsed[2].level!=3 || parsed[3].level!=6 || parsed[3].byteOffset!=prefix.find("###### Deep")) {
        std::printf("headings: %zu\n",parsed.size());
        for(const auto& row:parsed) std::printf("%d %d %zu %s\n",row.level,row.line,row.byteOffset,utf8(row.text).c_str());
        return 1;
    }
    if(!LoadLibraryW(L"Scintilla.dll")) return 2;
    lexillaLibrary=LoadLibraryW(L"lexilla.dll");
    if(!lexillaLibrary || !(createLexer=reinterpret_cast<CreateLexerFn>(GetProcAddress(lexillaLibrary,"CreateLexer")))) return 3;
    auto folder=fs::temp_directory_path()/(L"NativeNotes-split-outline-"+std::to_wstring(GetCurrentProcessId()));
    if(!fs::create_directory(folder)) return 4;
    struct Cleanup { fs::path path; ~Cleanup(){std::error_code ec; fs::remove_all(path,ec);} } cleanup{folder};
    sessionPath=folder/L"session.bin"; rootFolder.clear(); sidebarCollapsed=true;
    auto a=folder/L"A.md",b=folder/L"B.md";
    std::string body=prefix;
    for(int i=0;i<120;++i) body+="Text of the note, row "+std::to_string(i)+"\n";
    body+="# Last\nend\n";
    std::ofstream(a,std::ios::binary)<<body;
    std::ofstream(b,std::ios::binary)<<"# Different note\nSecond pane\n";
    auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW bar{}; bar.hInstance=instance; bar.lpszClassName=L"NativeNotesToolbar"; bar.lpfnWndProc=toolbarProc; RegisterClassW(&bar);
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    HWND h=CreateWindowExW(0,wc.lpszClassName,L"Split test",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        0,0,1200,780,nullptr,nullptr,instance,nullptr);
    struct WindowCleanup { HWND h; ~WindowCleanup(){if(IsWindow(h)) DestroyWindow(h);} } windowCleanup{h};
    if(!h) return 5;
    MSG posted{}; PeekMessageW(&posted,h,WM_APP+3,WM_APP+3,PM_REMOVE);
    if(!loadFile(a.wstring()) || !loadFile(b.wstring())) return 6;
    closeDocument(0);
    if(!loadFile(a.wstring()) || documents.size()!=2) return 7;
    HWND left=documents[active].edit,other=editorFor(0,b);
    SendMessageW(h,WM_COMMAND,ID_SPLIT_VIEW,0);
    if(!splitViewEnabled() || activePane()!=0 || documents.size()!=3 ||
       TabCtrl_GetItemCount(paneTab(0))!=2 || TabCtrl_GetItemCount(paneTab(1))!=1) return 8;
    HWND right=editorFor(1,a);
    if(!right || right==left || !sameDocument(left,right) || !visible(left) || !visible(right)) return 9;
    sci(left,SCI_GOTOPOS,3); sci(right,SCI_GOTOPOS,9);
    if(sci(left,SCI_GETCURRENTPOS)!=3 || sci(right,SCI_GETCURRENTPOS)!=9) return 10;
    const char suffix[]="\nshared text\n";
    sci(left,SCI_APPENDTEXT,sizeof(suffix)-1,reinterpret_cast<LPARAM>(suffix));
    if(editorText(right)!=body+suffix || !documents[documentIndex(left)].dirty || !documents[documentIndex(right)].dirty) return 11;
    activatePaneForWindow(right);
    if(activePane()!=1 || documents[active].edit!=right) return 12;
    SendMessageW(h,WM_COMMAND,ID_TOOL_UNDO,0);
    if(editorText(left)!=body || editorText(right)!=body) return 13;
    sci(right,SCI_APPENDTEXT,sizeof(suffix)-1,reinterpret_cast<LPARAM>(suffix));
    SendMessageW(h,WM_COMMAND,ID_SAVE,0); body+=suffix;
    std::ifstream savedFile(a,std::ios::binary);
    std::string disk((std::istreambuf_iterator<char>(savedFile)),{}); savedFile.close();
    if(disk!=body || documents[documentIndex(left)].dirty || documents[documentIndex(right)].dirty) return 14;
    SendMessageW(h,WM_COMMAND,ID_READ,0);
    if(!readMode || !visible(paneReader(1)) || visible(right) || !visible(left) || sci(left,SCI_GETREADONLY)) return 15;
    activatePaneForWindow(left);
    if(activePane()!=0 || readMode || preview!=paneReader(0)) return 16;
    const char live[]="\n## Live title\nlive update\n";
    sci(left,SCI_APPENDTEXT,sizeof(live)-1,reinterpret_cast<LPARAM>(live)); body+=live;
    SendMessageW(h,splitReaderRefreshMessage,0,0);
    if(readerText(paneReader(1)).find(L"live update")==std::wstring::npos || activePane()!=0 || readMode) return 17;
    SendMessageW(h,WM_COMMAND,ID_READ,0);
    if(!visible(paneReader(0)) || !visible(paneReader(1)) || !sci(left,SCI_GETREADONLY) ||
       readerText(paneReader(0)).find(L"live update")==std::wstring::npos) return 38;
    SendMessageW(h,WM_COMMAND,ID_READ,0);
    if(sci(left,SCI_GETREADONLY) || !visible(left)) return 39;
    SendMessageW(h,WM_COMMAND,ID_VIEW_OUTLINE,0);
    auto outline=outlineWindow(),panelTabs=GetDlgItem(h,ID_RIGHT_PANEL_TABS);
    if(!outline || !panelTabs || !visible(outline) || TabCtrl_GetCurSel(panelTabs)!=1 || TreeView_GetCount(outline)!=6) return 18;
    auto main=TreeView_GetRoot(outline),child=TreeView_GetChild(outline,main),grandchild=TreeView_GetChild(outline,child);
    auto deep=TreeView_GetChild(outline,grandchild),last=TreeView_GetNextSibling(outline,main);
    if(treeLabel(outline,main)!=L"Main" || treeLabel(outline,child)!=L"Child" ||
       treeLabel(outline,deep)!=L"Deep" || treeLabel(outline,last)!=L"Last" ||
       treeLabel(outline,TreeView_GetChild(outline,last))!=L"Live title") return 19;
    if(!navigateOutlineHeading(2) || sci(left,SCI_GETCURRENTPOS)!=body.find("### Grandchild") ||
       TreeView_GetSelection(outline)!=grandchild) return 20;
    sci(left,SCI_GOTOPOS,body.find("###### Deep")+8);
    updateOutlineHighlight();
    if(TreeView_GetSelection(outline)!=deep) return 21;
    const char added[]="\n### Reload outline\n";
    sci(left,SCI_APPENDTEXT,sizeof(added)-1,reinterpret_cast<LPARAM>(added)); body+=added;
    if(TreeView_GetCount(outline)!=6) return 22;
    SendMessageW(h,WM_TIMER,outlineRefreshTimer,0);
    if(TreeView_GetCount(outline)!=7) return 23;
    SendMessageW(h,splitReaderRefreshMessage,0,0);
    activatePaneForWindow(paneReader(1));
    if(activePane()!=1 || !readMode || !navigateOutlineHeading(4)) return 24;
    POINT readerScroll{}; SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&readerScroll));
    if(readerScroll.y<=0 || sci(right,SCI_GETCURRENTPOS)!=body.find("# Last")) {
        std::printf("reader navigation: scroll=%ld caret=%lld expected=%zu heading=%ld\n",readerScroll.y,
            static_cast<long long>(sci(right,SCI_GETCURRENTPOS)),body.find("# Last"),previewHeadingPosition(body.find("# Last")));
        for(auto& heading:parseOutline(body)) std::printf("heading at %zu: %ld\n",heading.byteOffset,previewHeadingPosition(heading.byteOffset));
        auto rendered=readerText(preview);
        std::printf("warning=%s length=%zu last=%zu first=%s\n",utf8(previewWarning()).c_str(),rendered.size(),rendered.find(L"Last"),utf8(rendered.substr(0,200)).c_str());
        FINDTEXTEXW find{{0,-1},const_cast<LPWSTR>(L"Last"),{}};
        SendMessageW(preview,EM_FINDTEXTEXW,FR_DOWN,reinterpret_cast<LPARAM>(&find));
        CHARRANGE selection{find.chrgText.cpMin,find.chrgText.cpMin};
        SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&selection));
        PARAFORMAT2 format{}; format.cbSize=sizeof(format);
        SendMessageW(preview,EM_GETPARAFORMAT,0,reinterpret_cast<LPARAM>(&format));
        std::printf("found last=%ld, spacing=%ld\n",find.chrgText.cpMin,format.dySpaceBefore);
        return 25;
    }
    activatePaneForWindow(left);
    SendMessageW(h,WM_COMMAND,ID_SAVE,0);
    if(!dragTab(paneTab(0),tabForDocument(documentIndex(other)),paneTab(1)) ||
       documents.size()!=3 || editorFor(1,b)!=other || TabCtrl_GetItemCount(paneTab(0))!=1 ||
       TabCtrl_GetItemCount(paneTab(1))!=2 || activePane()!=1) return 26;
    SendMessageW(h,WM_COMMAND,ID_FIND,0);
    SetWindowTextW(findBox,L"Second pane");
    if(!findNext(false,true) || findTotal!=1 || selectedEditorText(other).find("Second pane")==std::string::npos) return 40;
    activatePaneForWindow(left);
    if(findTotal!=0 || activePane()!=0) return 41;
    hideFind();
    if(!loadFile(b.wstring()) || !sameDocument(documents[active].edit,other) || documents.size()!=4) return 42;
    closeDocument(active);
    if(documents.size()!=3 || !editorFor(1,b)) return 43;
    activatePane(1,false);
    if(!loadFile(a.wstring()) || documents[active].edit!=right || !readMode) return 27;
    TabCtrl_SetCurSel(panelTabs,0);
    NMHDR tabChange{panelTabs,ID_RIGHT_PANEL_TABS,static_cast<UINT>(TCN_SELCHANGE)};
    SendMessageW(h,WM_NOTIFY,0,reinterpret_cast<LPARAM>(&tabChange));
    if(visible(outline) || !visible(GetDlgItem(h,ID_BACKLINK_LIST)) || activePane()!=1) return 28;
    TabCtrl_SetCurSel(panelTabs,1); SendMessageW(h,WM_NOTIFY,0,reinterpret_cast<LPARAM>(&tabChange));
    if(!visible(outline)) return 29;
    const int oldRatio=splitRatio();
    auto divider=splitDivider();
    SendMessageW(divider,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(2,60));
    SendMessageW(divider,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(72,60));
    SendMessageW(divider,WM_LBUTTONUP,0,MAKELPARAM(2,60));
    if(splitRatio()<=oldRatio) return 30;
    for(int preset=0;preset<themePresetCount;++preset) for(bool night:{false,true}) {
        applyThemeSelection(h,static_cast<ThemePreset>(preset),night);
        auto l=bounds(paneFrame(0)),r=bounds(paneFrame(1)),edge=bounds(divider),panel=bounds(outline);
        if(l.right!=edge.left || edge.right!=r.left || r.right>=panel.left ||
           l.bottom!=r.bottom || !visible(left) || !visible(paneReader(1)) ||
           paintedEdge(paneFrame(0),0,10)!=activePaletteTone(Tone::Border) ||
           paintedEdge(paneFrame(1),0,10)!=activePaletteTone(Tone::Link) ||
           paintedEdge(divider,2,40)!=themeColor(Tone::Border,dark?RGB(71,71,71):RGB(181,181,181)) ||
           TreeView_GetBkColor(outline)!=activePaletteTone(Tone::Sidebar) ||
           TreeView_GetTextColor(outline)!=activePaletteTone(Tone::Text)) return 31;
        auto root=TreeView_GetRoot(outline);
        NMTVCUSTOMDRAW item{}; item.nmcd.hdr.hwndFrom=outline; item.nmcd.hdr.code=NM_CUSTOMDRAW;
        item.nmcd.dwDrawStage=CDDS_ITEMPREPAINT; item.nmcd.uItemState=CDIS_SELECTED; item.nmcd.dwItemSpec=reinterpret_cast<DWORD_PTR>(root);
        LRESULT result=0;
        if(!handleOutlineNotify(&item.nmcd.hdr,result) || item.clrTextBk!=activePaletteTone(Tone::Selection) ||
           item.clrText!=activePaletteTone(Tone::Text) || item.clrTextBk==activePaletteTone(Tone::Sidebar)) return 32;
        activatePaneForWindow(left);
        if(paintedEdge(paneFrame(0),0,10)!=activePaletteTone(Tone::Link) ||
           paintedEdge(paneFrame(1),0,10)!=activePaletteTone(Tone::Border)) return 33;
        activatePaneForWindow(paneReader(1));
    }
    setSplitRatio(640);
    sci(left,SCI_GOTOPOS,body.find("### Grandchild"));
    const auto caret=sci(left,SCI_GETCURRENTPOS),rightCaret=sci(right,SCI_GETCURRENTPOS);
    POINT expected{},restored{}; SendMessageW(paneReader(1),EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&expected));
    POINTL top{20,0},originalTopPoint{};
    const LONG originalTop=static_cast<LONG>(SendMessageW(paneReader(1),EM_CHARFROMPOS,0,reinterpret_cast<LPARAM>(&top)));
    SendMessageW(paneReader(1),EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&originalTopPoint),originalTop);
    auto originalBounds=bounds(paneReader(1));
    auto originalText=readerText(paneReader(1));
    const auto originalLines=SendMessageW(paneReader(1),EM_GETLINECOUNT,0,0);
    SCROLLINFO beforeScroll{sizeof(SCROLLINFO),SIF_ALL}; GetScrollInfo(paneReader(1),SB_VERT,&beforeScroll);
    auto session=folder/L"split.nnsession";
    writeSessionTo(session);
    const auto recordedScroll=documents[documentIndex(right)].previewScroll;
    if(!validSessionFile(session.wstring())) return 34;
    for(const auto& doc:documents) DestroyWindow(doc.edit);
    documents.clear(); active=-1; resetSplitViewForSession(); TabCtrl_DeleteAllItems(tabs);
    restoreSessionFrom(session);
    left=editorFor(0,a); right=editorFor(1,a);
    if(!splitViewEnabled() || splitRatio()!=640 || activePane()!=1 || documents.size()!=3 ||
       !left || !right || !sameDocument(left,right) || documentIndex(right)!=active || !readMode ||
       sci(left,SCI_GETCURRENTPOS)!=caret || sci(right,SCI_GETCURRENTPOS)!=rightCaret ||
       !editorFor(1,b) || !visible(left) || !visible(paneReader(1))) return 35;
    SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&restored));
    const LONG restoredTop=static_cast<LONG>(SendMessageW(preview,EM_CHARFROMPOS,0,reinterpret_cast<LPARAM>(&top)));
    POINTL restoredTopPoint{};
    SendMessageW(preview,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&restoredTopPoint),originalTop);
    if(restoredTop!=originalTop || abs(restoredTopPoint.y-originalTopPoint.y)>2) {
        std::printf("restored reader scroll: actual=%ld expected=%ld saved=%ld\n",restored.y,expected.y,documents[active].previewScroll.y);
        auto changedBounds=bounds(preview);
        SCROLLINFO afterScroll{sizeof(SCROLLINFO),SIF_ALL}; GetScrollInfo(preview,SB_VERT,&afterScroll);
        int zn=0,zd=0; SendMessageW(preview,EM_GETZOOM,reinterpret_cast<WPARAM>(&zn),reinterpret_cast<LPARAM>(&zd));
        std::printf("recorded=%ld original size=%ldx%ld lines=%lld text=%zu range=%d page=%u; after size=%ldx%ld lines=%lld text=%zu range=%d page=%u zoom=%d/%d\n",
            recordedScroll.y,originalBounds.right-originalBounds.left,originalBounds.bottom-originalBounds.top,static_cast<long long>(originalLines),originalText.size(),
            beforeScroll.nMax,beforeScroll.nPage,changedBounds.right-changedBounds.left,changedBounds.bottom-changedBounds.top,
            static_cast<long long>(SendMessageW(preview,EM_GETLINECOUNT,0,0)),readerText(preview).size(),afterScroll.nMax,afterScroll.nPage,zn,zd);
        std::printf("logical top original=%ld y=%ld restored=%ld y=%ld\n",originalTop,originalTopPoint.y,restoredTop,restoredTopPoint.y);
        return 36;
    }
    activatePaneForWindow(left);
    sci(left,SCI_APPENDTEXT,sizeof(suffix)-1,reinterpret_cast<LPARAM>(suffix));
    auto dirtySession=folder/L"dirty.nnsession";
    writeSessionTo(dirtySession);
    if(!validSessionFile(dirtySession.wstring())) return 44;
    std::ifstream dirtyFile(dirtySession,std::ios::binary);
    auto dirtyBytes=std::string((std::istreambuf_iterator<char>(dirtyFile)),{});
    dirtyFile.close();
    // Two views share one saved dirty text payload, rather than two divergent copies.
    const auto full=body+suffix;
    auto first=dirtyBytes.find(full);
    if(first==std::string::npos || dirtyBytes.find(full,first+full.size())!=std::string::npos) return 45;
    SendMessageW(h,splitReaderRefreshMessage,0,0);
    activatePaneForWindow(paneReader(1));
    SendMessageW(h,WM_COMMAND,ID_SPLIT_VIEW,0);
    if(splitViewEnabled() || documents.size()!=2 || documents[active].edit!=right ||
       !readMode || !documents[active].dirty || editorText(right)!=body+suffix ||
       TabCtrl_GetItemCount(tabs)!=2) return 37;
    SendMessageW(h,WM_COMMAND,ID_READ,0);
    SendMessageW(h,WM_COMMAND,ID_SAVE,0);
    std::puts("split panes, shared document/undo/save, independent mode and session, outline tree and 12 palettes passed");
    return 0;
}
