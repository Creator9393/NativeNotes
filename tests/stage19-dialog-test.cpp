#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "Stage19Frame.h"
#include "DialogAppearance.h"
#include "UiTextLayout.h"
#include "NoticeIconCheck.h"
#include "HelpActions.h"
#include "SettingsDialog.h"
#include "FindReplace.h"
#include "FileActions.h"
#include "TagSearch.h"
#include "NoteLinks.h"
#include "OutlinePanel.h"
#include "ViewActions.h"
#include "WebSearch.h"
#include "VaultSearch.h"
#include "../resources/WikiStrings.h"
#include "../resources/DocumentUiStrings.h"
#include <cstdio>

namespace fs=std::filesystem;
namespace {
struct Files {
    fs::path folder; HWND window{};
    ~Files(){ if(IsWindow(window)) DestroyWindow(window); std::error_code ec; fs::remove_all(folder,ec); }
};
std::vector<COLORREF> iconInk(HICON icon,COLORREF fill) {
    constexpr int size=16;
    std::vector<COLORREF> result;
    HDC dc=CreateCompatibleDC(nullptr);
    auto bitmap=CreateBitmap(size,size,1,32,nullptr);
    auto old=SelectObject(dc,bitmap);
    RECT rect{0,0,size,size}; SetDCBrushColor(dc,fill);
    FillRect(dc,&rect,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    if(DrawIconEx(dc,0,0,icon,size,size,0,nullptr,DI_NORMAL))
        for(int y=0;y<size;++y) for(int x=0;x<size;++x) result.push_back(GetPixel(dc,x,y));
    SelectObject(dc,old); DeleteObject(bitmap); DeleteDC(dc);
    return result;
}
int captionPrints{},captionMatches{};
bool nativeIcon(HWND window) {
    const auto expected=reinterpret_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(dark?1:2),IMAGE_ICON,16,16,LR_SHARED));
    const auto smallIcon=reinterpret_cast<HICON>(SendMessageW(window,WM_GETICON,ICON_SMALL,0));
    const auto bigIcon=reinterpret_cast<HICON>(SendMessageW(window,WM_GETICON,ICON_BIG,0));
    if(!smallIcon || !bigIcon || !expected || (GetWindowLongPtrW(window,GWL_EXSTYLE)&WS_EX_DLGMODALFRAME)) {
        std::printf("icon handles small=%p big=%p expected=%p ex=%llx\n",smallIcon,bigIcon,expected,
            static_cast<unsigned long long>(GetWindowLongPtrW(window,GWL_EXSTYLE))); return false;
    }
    const auto black=iconInk(expected,RGB(0,0,0)),white=iconInk(expected,RGB(255,255,255));
    if(black.size()!=256 || white.size()!=256 || black!=iconInk(smallIcon,RGB(0,0,0)) ||
       white!=iconInk(smallIcon,RGB(255,255,255))) { std::puts("icon resource ink mismatch"); return false; }
    // Check the nonclient output too, when PrintWindow supplies the DWM
    // caption. Use opaque resource pixels so transparent corners do not
    // depend on active/inactive caption colors.
    Stage19Frame full(window,nullptr,true,2); // PW_RENDERFULLCONTENT
    if(!full.printed) return false;
    {
        ++captionPrints;
        RECT outer{}; GetWindowRect(window,&outer);
        POINT client{}; ClientToScreen(window,&client);
        const int captionHeight=client.y-outer.top;
        const auto captionFill=themeColor(Tone::Chrome,dark?RGB(39,39,39):RGB(239,239,239));
        RECT titleBand{full.width/2,2,full.width*2/3,captionHeight-2};
        if(IsRectEmpty(&titleBand) || full.ink(titleBand,captionFill,2)<
            static_cast<size_t>((titleBand.right-titleBand.left)*(titleBand.bottom-titleBand.top)/5)) {
            std::printf("caption fill=%zu expected=%lx band=%ldx%ld sample=%lx\n",full.ink(titleBand,captionFill,2),captionFill,
                        titleBand.right-titleBand.left,titleBand.bottom-titleBand.top,
                        full.pixel(full.width/2,captionHeight/2)); return false;
        }
        int wanted=0,best=0;
        for(size_t n=0;n<black.size();++n) if(black[n]==white[n]) ++wanted;
        for(int y=0;y+16<=captionHeight && y+16<full.height;++y)
            for(int x=0;x+16<(std::min)(LONG(70),full.width);++x) {
                int match=0;
                for(int n=0;n<256;++n) if(black[n]==white[n] && full.pixel(x+n%16,y+n/16)==black[n]) ++match;
                best=(std::max)(best,match);
            }
        if(wanted<10 || best*4<wanted*3) {
            std::printf("caption icon pixel matches=%d/%d\n",best,wanted); return false;
        }
        ++captionMatches;
    }
    COLORREF caption=CLR_INVALID,text=CLR_INVALID;
    if(SUCCEEDED(DwmGetWindowAttribute(window,DWMWA_CAPTION_COLOR,&caption,sizeof(caption))) &&
       caption!=themeColor(Tone::Chrome,dark?RGB(39,39,39):RGB(239,239,239))) {
        std::printf("caption %lx vs %lx\n",caption,themeColor(Tone::Chrome,dark?RGB(39,39,39):RGB(239,239,239))); return false;
    }
    if(SUCCEEDED(DwmGetWindowAttribute(window,DWMWA_TEXT_COLOR,&text,sizeof(text))) && text!=dialogText(dark)) {
        std::printf("caption text %lx vs %lx\n",text,dialogText(dark)); return false;
    }
    return true;
}
bool pixelAt(HWND window,HWND child,POINT local,COLORREF expected,const char* part) {
    Stage19Frame frame(window,child);
    auto got=frame.pixel(local.x,local.y);
    if(!frame.printed || got!=expected) {
        std::printf("%s pixel (%ld,%ld): %lx != %lx printed=%d\n",part,local.x,local.y,got,expected,frame.printed);
        return false;
    }
    return true;
}
bool dialogButton(HWND w,int id,COLORREF expected) {
    auto button=GetDlgItem(w,id);
    if(!button) return false;
    Stage19Frame frame(w,button);
    RECT inside{5,5,frame.width-5,frame.height-5};
    // Centered labels vary in width by font/locale. The two side strips
    // are outside the text and the inset focus rectangle; also require
    // substantial background ink inside the button itself.
    // A PrintWindow-compatible DC can quantize a channel by one or two
    // RGB levels. Require the intended fill, not exact driver rounding.
    auto ink=frame.ink(inside,expected,2);
    const RECT left{1,5,3,frame.height-5},right{frame.width-3,5,frame.width-1,frame.height-5};
    const auto sideInk=frame.ink(left,expected,2)+frame.ink(right,expected,2);
    bool passed=frame.printed && sideInk>=static_cast<size_t>((frame.height-10)*3) &&
        ink>static_cast<size_t>((inside.right-inside.left)*(inside.bottom-inside.top)/4);
    if(!passed) std::printf("button id=%d fill=%zu size=%ldx%ld expected=%lx sample=%lx\n",id,ink,frame.width,frame.height,expected,frame.pixel(7,7));
    return passed;
}
bool listFocus(HWND parent,HWND list,COLORREF selection,COLORREF background) {
    if(!list || SendMessageW(list,LB_GETCOUNT,0,0)<1) return false;
    SendMessageW(list,LB_SETCURSEL,0,0);
    SetFocus(list);
    SendMessageW(list,WM_UPDATEUISTATE,MAKEWPARAM(UIS_CLEAR,UISF_HIDEFOCUS),0);
    RedrawWindow(list,nullptr,nullptr,RDW_ERASE|RDW_INVALIDATE|RDW_UPDATENOW);
    RECT rect{},area{}; GetClientRect(list,&area);
    if(SendMessageW(list,LB_GETITEMRECT,0,reinterpret_cast<LPARAM>(&rect))==LB_ERR) return false;
    Stage19Frame frame(parent,list);
    const auto focus=dialogFocusColor(dark);
    if(GetFocus()!=list || !frame.focusEdge(rect,focus) ||
       frame.pixel(area.right-10,(rect.top+rect.bottom)/2)!=selection ||
       frame.pixel(area.right-10,area.bottom-8)!=background) {
        std::printf("list focus id=%d focus=%d edge=%lx want=%lx rect=%ld,%ld,%ld,%ld\n",GetDlgCtrlID(list),GetFocus()==list,
                    frame.pixel(rect.left+3,rect.top),focus,rect.left,rect.top,rect.right,rect.bottom);
        return false;
    }
    return true;
}
bool treeFocus(HWND owner,HWND treeView,HTREEITEM row=nullptr,bool wholeRow=false) {
    if(!row) row=TreeView_GetRoot(treeView);
    if(!row || !TreeView_SelectItem(treeView,row)) return false;
    SetFocus(treeView);
    SendMessageW(treeView,WM_UPDATEUISTATE,MAKEWPARAM(UIS_CLEAR,UISF_HIDEFOCUS),0);
    RedrawWindow(treeView,nullptr,nullptr,RDW_ERASE|RDW_INVALIDATE|RDW_UPDATENOW);
    RECT rect{}; TreeView_GetItemRect(treeView,row,&rect,TRUE);
    Stage19Frame frame(owner,treeView);
    if(wholeRow) { rect.left=0; rect.right=frame.width; }
    const auto expected=dialogFocusColor(dark);
    if(GetFocus()!=treeView || !frame.printed || !frame.focusEdge(rect,expected)) {
        std::printf("tree focus mark=%d pixel=%lx expected=%lx rect=%ld,%ld,%ld,%ld\n",GetFocus()==treeView,
             frame.pixel(rect.left+3,rect.top),expected,rect.left,rect.top,rect.right,rect.bottom);
        return false;
    }
    return true;
}
bool shortcutFocus(HWND dialog,HWND list) {
    ListView_SetItemState(list,0,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
    SetFocus(list);
    SendMessageW(list,WM_UPDATEUISTATE,MAKEWPARAM(UIS_CLEAR,UISF_HIDEFOCUS),0);
    RECT item{};
    if(!ListView_GetItemRect(list,0,&item,LVIR_BOUNDS)) return false;
    Stage19Frame frame(dialog,list);
    item.left=0; item.right=frame.width;
    Stage19Frame header(dialog,ListView_GetHeader(list));
    RECT cells{2,2,header.width-2,header.height-2};
    if(!frame.focusEdge(item,dialogFocusColor(dark)) || !header.printed ||
       header.ink(cells,dialogButtonBackground(dark),2)<static_cast<size_t>((cells.right-cells.left)*(cells.bottom-cells.top)/3)) {
        std::printf("shortcut list focus/header ink=%zu\n",header.ink(cells,dialogButtonBackground(dark),2)); return false;
    }
    return true;
}
bool backlinkFocus(HWND owner,HWND list) {
    // The sample has one source group and one actual backlink row.
    constexpr int row=2;
    if(!list || SendMessageW(list,LB_GETCOUNT,0,0)<=row) return false;
    SendMessageW(list,LB_SETCURSEL,row,0);
    SetFocus(list);
    SendMessageW(list,WM_UPDATEUISTATE,MAKEWPARAM(UIS_CLEAR,UISF_HIDEFOCUS),0);
    RECT rect{}; if(SendMessageW(list,LB_GETITEMRECT,row,reinterpret_cast<LPARAM>(&rect))==LB_ERR) return false;
    Stage19Frame frame(owner,list);
    return frame.focusEdge(rect,dialogFocusColor(dark));
}
template<class Ready> bool awaitFixture(Ready ready) {
    auto deadline=GetTickCount64()+5000;
    do {
        MSG message{};
        while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) if(message.message!=WM_QUIT) DispatchMessageW(&message);
        if(ready()) return true;
        Sleep(10);
    } while(GetTickCount64()<deadline);
    return false;
}
enum class ModalKind { GoTo, Rename, Broken, About, CopyNotice, YesNo, YesNoCancel, Settings };
struct Modal {
    HWND owner{}; ModalKind kind{};
    bool found{},passed{}; int attempts{};
};
Modal probe;
bool checkEnglishLayout{};
bool textControlsFit(HWND owner) {
    struct Check { HWND owner; bool passed=true; int checked=0; std::vector<RECT> occupied; } check{owner};
    EnumChildWindows(owner,[](HWND child,LPARAM value)->BOOL {
        auto& check=*reinterpret_cast<Check*>(value);
        if(!IsWindowVisible(child) || GetParent(child)!=check.owner) return TRUE;
        wchar_t cls[32]{}; GetClassNameW(child,cls,32);
        const bool button=_wcsicmp(cls,L"Button")==0;
        if(!button && _wcsicmp(cls,L"Static")!=0) return TRUE;
        const auto text=uiLayout::windowText(child);
        if(text.empty()) return TRUE;
        ++check.checked;
        RECT area{},outer{},client{};
        GetClientRect(child,&area); GetClientRect(check.owner,&client); GetWindowRect(child,&outer);
        MapWindowPoints(nullptr,check.owner,reinterpret_cast<POINT*>(&outer),2);
        check.passed=check.passed && outer.left>=0 && outer.top>=0 && outer.right<=client.right && outer.bottom<=client.bottom;
        for(const auto& other:check.occupied) {
            RECT overlap{}; if(IntersectRect(&overlap,&outer,&other)) check.passed=false;
        }
        check.occupied.push_back(outer);
        auto font=reinterpret_cast<HFONT>(SendMessageW(child,WM_GETFONT,0,0));
        const auto size=uiLayout::measureWindow(child,font,text.c_str(),button?0:area.right);
        Stage19Frame frame(check.owner,child);
        const int inset=button?5:0;
        const auto ink=frame.ink({inset,inset,frame.width-inset,frame.height-inset},dialogText(dark),56);
        if(size.cx>area.right-(button?8:0) || size.cy>area.bottom || !frame.printed || !ink) {
            std::printf("English dialog: control %d fit/pixels failed (%ldx%ld -> %ldx%ld, ink=%zu)\n",
                        GetDlgCtrlID(child),size.cx,size.cy,area.right,area.bottom,ink);
            check.passed=false;
        }
        return TRUE;
    },reinterpret_cast<LPARAM>(&check));
    return check.passed && check.checked>0;
}
bool shortcutColumnsFit(HWND owner,HWND list) {
    auto header=ListView_GetHeader(list);
    auto font=reinterpret_cast<HFONT>(SendMessageW(list,WM_GETFONT,0,0));
    if(!header || !font) return false;
    Stage19Frame pixels(owner,header);
    for(int col=0;col<3;++col) {
        wchar_t label[512]{};
        HDITEMW item{}; item.mask=HDI_TEXT; item.pszText=label; item.cchTextMax=512;
        if(!Header_GetItem(header,col,&item)) return false;
        const int width=ListView_GetColumnWidth(list,col);
        if(uiLayout::measureWindow(list,font,label).cx>width-10) return false;
        RECT cell{}; Header_GetItemRect(header,col,&cell);
        if(!pixels.printed || !pixels.ink(cell,dialogText(dark),56)) return false;
        for(int row=0;row<ListView_GetItemCount(list);++row) {
            ListView_GetItemText(list,row,col,label,512);
            if(uiLayout::measureWindow(list,font,label).cx>width-10) return false;
        }
    }
    return true;
}
const wchar_t* classOf(HWND w,wchar_t (&buffer)[32]) {
    GetClassNameW(w,buffer,32); return buffer;
}
bool inspectModal(HWND w,ModalKind kind) {
    if(!nativeIcon(w)) { std::puts("dialog icon or caption"); return false; }
    if(checkEnglishLayout && !textControlsFit(w)) return false;
    if(kind==ModalKind::Settings) {
        SendMessageW(w,WM_COMMAND,5103,0); // actual web settings page
        auto list=GetDlgItem(w,5160);
        const auto panel=themeColor(Tone::Chrome,dark?RGB(28,28,28):RGB(249,249,249));
        const auto selected=themeColor(Tone::Selection,dark?RGB(49,69,88):RGB(218,233,245));
        const auto input=themeColor(Tone::Body,dark?RGB(42,42,42):RGB(255,255,255));
        RECT rc{}; GetClientRect(w,&rc);
        return pixelAt(w,w,{rc.right-10,10},panel,"settings") && listFocus(w,list,selected,input);
    }
    if(!pixelAt(w,w,{3,3},dialogBackground(dark),"dialog")) return false;
    if(kind==ModalKind::GoTo || kind==ModalKind::Rename) {
        auto edit=GetDlgItem(w,1001); RECT rect{}; GetClientRect(edit,&rect);
        return edit && pixelAt(w,edit,{rect.right-10,rect.bottom/2},dialogInputBackground(dark),"input") &&
               dialogButton(w,IDOK,dialogButtonBackground(dark));
    }
    if(kind==ModalKind::Broken) {
        auto body=GetDlgItem(w,1202); wchar_t buffer[32]{},text[512]{};
        GetWindowTextW(body,text,512);
        if(wcscmp(classOf(body,buffer),L"Static")!=0 || (GetWindowLongPtrW(body,GWL_STYLE)&(WS_BORDER|WS_TABSTOP)) ||
           (GetWindowLongPtrW(body,GWL_EXSTYLE)&WS_EX_CLIENTEDGE) || GetFocus()==body ||
           !wcsstr(text,L"Missing fixture")) return false;
        RECT rect{}; GetClientRect(body,&rect);
        return pixelAt(w,body,{rect.right-5,rect.bottom-5},dialogBackground(dark),"broken plain text") &&
               dialogButton(w,IDCANCEL,dialogButtonBackground(dark));
    }
    auto body=GetDlgItem(w,2605); wchar_t buffer[32]{};
    if(!body || wcscmp(classOf(body,buffer),L"Static")!=0 || GetFocus()==body) return false;
    if(kind==ModalKind::About) {
        wchar_t details[1024]{};
        GetWindowTextW(body,details,static_cast<int>(std::size(details)));
        if(!wcsstr(details,appVersion()) || !wcsstr(details,appBuildTime().c_str())) return false;
    }
    if(kind==ModalKind::YesNoCancel && !questionNoticeAppearance(w,dark)) {
        std::puts("question notice body icon or palette mismatch"); return false;
    }
    if(kind==ModalKind::YesNo && !noticeIconMatches(noticeBodyIcon(w),LoadIconW(nullptr,IDI_WARNING))) {
        std::puts("warning severity icon changed"); return false;
    }
    RECT rect{}; GetClientRect(body,&rect);
    return pixelAt(w,body,{rect.right-5,rect.bottom-5},dialogBackground(dark),"notice text") &&
        dialogButton(w,kind==ModalKind::YesNo || kind==ModalKind::YesNoCancel?IDNO:IDOK,dialogButtonBackground(dark));
}
void CALLBACK modalTick(HWND,UINT,UINT_PTR,DWORD) {
    EnumThreadWindows(GetCurrentThreadId(),[](HWND w,LPARAM)->BOOL {
        wchar_t cls[32]{};
        if(wcscmp(classOf(w,cls),L"#32770")!=0 || GetWindow(w,GW_OWNER)!=probe.owner || !IsWindowVisible(w)) return TRUE;
        // Only this test's own dialog is inspected and dismissed.
        probe.found=true;
        probe.passed=inspectModal(w,probe.kind);
        if(probe.kind==ModalKind::YesNo) {
            SendMessageW(w,WM_CLOSE,0,0);
            SendMessageW(w,WM_COMMAND,IDCANCEL,0);
            probe.passed=probe.passed && IsWindowVisible(w);
        }
        const int result=probe.kind==ModalKind::YesNo?IDNO:
            probe.kind==ModalKind::About || probe.kind==ModalKind::CopyNotice?IDOK:IDCANCEL;
        PostMessageW(w,WM_COMMAND,result,0);
        return FALSE;
    },0);
    ++probe.attempts;
}
template<typename Run> bool modal(HWND owner,ModalKind kind,Run run) {
    probe={owner,kind}; auto timer=SetTimer(nullptr,0,20,modalTick);
    run(); KillTimer(nullptr,timer);
    if(!probe.found || !probe.passed)
        std::printf("modal %d found=%d pass=%d callbacks=%d\n",static_cast<int>(kind),probe.found,probe.passed,probe.attempts);
    return probe.found && probe.passed;
}
HWND ownedWindow(HWND owner,const wchar_t* name) {
    struct Find { HWND owner,found; const wchar_t* cls; } data{owner,nullptr,name};
    EnumThreadWindows(GetCurrentThreadId(),[](HWND window,LPARAM p)->BOOL{
        auto& find=*reinterpret_cast<Find*>(p);
        wchar_t cls[32]{};
        if(GetWindow(window,GW_OWNER)==find.owner && wcscmp(classOf(window,cls),find.cls)==0) {
            find.found=window; return FALSE;
        }
        return TRUE;
    },reinterpret_cast<LPARAM>(&data));
    return data.found;
}
}
int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    lexillaLibrary=LoadLibraryW(L"lexilla.dll");
    if(!lexillaLibrary || !(createLexer=reinterpret_cast<CreateLexerFn>(GetProcAddress(lexillaLibrary,"CreateLexer")))) return 1;
    INITCOMMONCONTROLSEX cc{sizeof(cc),ICC_WIN95_CLASSES}; InitCommonControlsEx(&cc);
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE);
    auto folder=fs::temp_directory_path()/(L"NativeNotes-stage19-dialog-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    if(!fs::create_directories(folder/L"notes")) return 2;
    Files files{folder}; sessionPath=folder/L"session.bin"; rootFolder=(folder/L"notes").wstring();
    auto path=folder/L"notes"/L"Sample.md";
    {std::ofstream out(path); out<<"# Heading\n\nTagged #tag\n";}
    {std::ofstream out(folder/L"notes"/L"Other.md"); out<<"Other [[Sample]] #tag\n";}
    auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesToolbar"; wc.lpfnWndProc=toolbarProc; RegisterClassW(&wc);
    wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    auto menu=CreateMenu(),search=CreatePopupMenu();
    AppendMenuW(search,MF_STRING,ID_FIND,L"Find\tCtrl+F");
    AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(search),L"Search");
    ACCEL accelerator{FVIRTKEY|FCONTROL,'F',ID_FIND};
    auto accel=CreateAcceleratorTableW(&accelerator,1); setHelpAccelerators(accel);
    auto h=files.window=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,wc.lpszClassName,L"Stage19 dialog regression",
        WS_OVERLAPPEDWINDOW,-16000,-16000,1100,850,nullptr,menu,instance,nullptr);
    if(!h || !loadFile(path.wstring())) return 2;
    ShowWindow(h,SW_SHOWNOACTIVATE);
    refreshTree();
    auto deadline=GetTickCount64()+5000;
    while(!currentVaultIndex() && GetTickCount64()<deadline) {
        MSG message{};
        while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) if(message.message!=WM_QUIT) DispatchMessageW(&message);
        Sleep(10);
    }
    if(!currentVaultIndex() || !TreeView_GetRoot(tree)) return 3;
    webSearchSites={{L"Example",L"https://example.test/?q={q}"}};
    showTagSearch(L"tag");
    auto tags=ownedWindow(h,L"NativeNotesTagSearch");
    auto help=showShortcutList(h);
    if(!tags || !help) return 4;
    auto shortcuts=GetDlgItem(help,6102);
    if(!shortcuts || ListView_GetItemCount(shortcuts)<1) return 4;
    int count=0;
    for(int preset=0;preset<themePresetCount;++preset) for(bool night:{false,true}) {
        std::printf("stage19 dialogs preset=%d dark=%d\n",preset,night);
        applyThemeSelection(h,static_cast<ThemePreset>(preset),night);
        if(!nativeIcon(tags) || !pixelAt(tags,tags,{3,3},dialogBackground(night),"tag background") ||
           !dialogButton(tags,3003,dialogButtonBackground(night))) return 5;
        if(!listFocus(tags,GetDlgItem(tags,3001),dialogSelection(night),dialogInputBackground(night)) ||
           !listFocus(tags,GetDlgItem(tags,3002),dialogSelection(night),dialogInputBackground(night))) return 6;
        if(!nativeIcon(help) || !pixelAt(help,help,{3,3},themeColor(Tone::Chrome,night?RGB(32,32,32):RGB(245,245,245)),"shortcut background") ||
           !pixelAt(help,GetDlgItem(help,6101),{8,8},themeColor(Tone::Body,night?RGB(42,42,42):RGB(255,255,255)),"shortcut input") ||
           !shortcutFocus(help,shortcuts)) return 7;
        if(!treeFocus(h,tree)) return 8;
        selectRightPanel(h,RightPanelTab::Outline);
        if(!treeFocus(h,outlineWindow())) return 18;
        selectRightPanel(h,RightPanelTab::Backlinks);
        if(!backlinkFocus(h,GetDlgItem(h,ID_BACKLINK_LIST))) return 19;
        showVaultSearch();
        SetWindowTextW(filterBox,L"Tagged"); KillTimer(h,3); runVaultSearch();
        if(!awaitFixture([]{
            auto root=TreeView_GetRoot(vaultResultsTree);
            return root && TreeView_GetChild(vaultResultsTree,root);
        })) return 20;
        auto group=TreeView_GetRoot(vaultResultsTree);
        TreeView_Expand(vaultResultsTree,group,TVE_EXPAND);
        if(!treeFocus(h,vaultResultsTree,group) ||
           !treeFocus(h,vaultResultsTree,TreeView_GetChild(vaultResultsTree,group),true)) return 21;
        leaveVaultSearch();
        if(!modal(h,ModalKind::GoTo,[]{showGoToLine();})) return 9;
        if(!modal(h,ModalKind::Rename,[]{std::wstring name=L"Sample.md"; chooseRenameName(name);})) return 10;
        if(!modal(h,ModalKind::Broken,[]{openInternalPreviewLink(L"Missing fixture",L"",true);})) return 11;
        if(!modal(h,ModalKind::About,[&]{SendMessageW(h,WM_COMMAND,ID_ABOUT,0);})) return 12;
        if(!modal(h,ModalKind::CopyNotice,[&]{themedMessageBox(h,L"Copied test notice",L"Copied",MB_OK|MB_ICONINFORMATION);})) return 13;
        int response=0;
        if(!modal(h,ModalKind::YesNo,[&]{response=themedMessageBox(h,L"Confirm test",L"Confirm",MB_YESNO|MB_ICONWARNING);}) || response!=IDNO) return 14;
        if(!modal(h,ModalKind::YesNoCancel,[&]{response=themedMessageBox(h,L"Cancel test",L"Confirm",MB_YESNOCANCEL|MB_ICONQUESTION);}) || response!=IDCANCEL) return 15;
        if(!modal(h,ModalKind::Settings,[&]{showSettingsDialog(h);})) return 16;
        ++count;
    }
    DestroyWindow(tags); DestroyWindow(help);
    const bool existingThemes=count==12 && captionMatches==120 && captionPrints==120;
    setActiveDisplayLanguage(DisplayLanguage::English);
    applyThemeSelection(h,ThemePreset::Default,false);
    showTagSearch(L"tag");
    tags=ownedWindow(h,L"NativeNotesTagSearch");
    help=showShortcutList(h);
    if(!tags || !help || !textControlsFit(tags) || !shortcutColumnsFit(help,GetDlgItem(help,6102))) return 22;
    checkEnglishLayout=true;
    if(!modal(h,ModalKind::GoTo,[]{showGoToLine();}) ||
       !modal(h,ModalKind::Rename,[]{std::wstring name=L"Sample.md"; chooseRenameName(name);}) ||
       !modal(h,ModalKind::Broken,[]{openInternalPreviewLink(L"Missing fixture",L"",true);}) ||
       !modal(h,ModalKind::About,[&]{SendMessageW(h,WM_COMMAND,ID_ABOUT,0);}) ||
       !modal(h,ModalKind::YesNoCancel,[&]{themedMessageBox(h,tr(IDS_DOC_RECOVER_QUESTION),tr(IDS_DOC_RECOVER_WORK),
                                                          MB_YESNOCANCEL|MB_ICONQUESTION);})) return 23;
    DestroyWindow(tags); DestroyWindow(help);
    setHelpAccelerators(nullptr); DestroyAcceleratorTable(accel);
    std::printf("PrintWindow: %d themes x app-owned dialogs, input/button/list chrome and solid focus edges; English modal/tag/shortcut text geometry and foreground ink. Caption icon resources checked; nonclient icon matches=%d/%d.\n",
                count,captionMatches,captionPrints);
    return existingThemes && captionMatches==125 && captionPrints==125?0:17;
}
