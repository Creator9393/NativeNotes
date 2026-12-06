#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "BacklinkPanel.h"
#include "NoteLinks.h"
#include "WikiCompletion.h"
#include <functional>

namespace fs=std::filesystem;
bool waitFor(const std::function<bool()>& done) {
    auto timeout=GetTickCount64()+5000;
    do {
        MSG message{};
        while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE))
            if(message.message!=WM_QUIT) DispatchMessageW(&message);
        if(done()) return true;
        Sleep(10);
    } while(GetTickCount64()<timeout);
    return false;
}
void writeNote(const fs::path& path,const std::wstring& text) { std::ofstream(path,std::ios::binary)<<utf8(text); }

struct VaultPaintTrace { int togglePaints{},headerPaints{}; bool toggleDark{}; RECT painted{}; };
LRESULT CALLBACK traceVaultPaint(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data) {
    auto& trace=*reinterpret_cast<VaultPaintTrace*>(data);
    if(msg==WM_DRAWITEM && l && reinterpret_cast<DRAWITEMSTRUCT*>(l)->hwndItem==sidebarToggle) {
        ++trace.togglePaints; trace.toggleDark=dark;
    }
    if(msg==WM_PAINT) {
        RECT update{};
        if(GetUpdateRect(h,&update,FALSE)) {
            UnionRect(&trace.painted,&trace.painted,&update);
            if(update.top<=34 && update.bottom>=100) ++trace.headerPaints;
        }
    }
    return DefSubclassProc(h,msg,w,l);
}

struct PrintedClient {
    HDC dc=CreateCompatibleDC(nullptr);
    HBITMAP bitmap{};
    HGDIOBJ old{};
    bool printed{};
    explicit PrintedClient(HWND h) {
        RECT rect{}; GetClientRect(h,&rect);
        bitmap=CreateBitmap(rect.right,rect.bottom,1,32,nullptr);
        old=SelectObject(dc,bitmap);
        printed=PrintWindow(h,dc,PW_CLIENTONLY)!=FALSE;
    }
    ~PrintedClient() { SelectObject(dc,old); DeleteObject(bitmap); DeleteDC(dc); }
    COLORREF pixel(int x,int y) const { return GetPixel(dc,x,y); }
};
RECT clientBounds(HWND owner,HWND child) {
    RECT bounds{}; GetWindowRect(child,&bounds);
    MapWindowPoints(nullptr,owner,reinterpret_cast<POINT*>(&bounds),2);
    return bounds;
}
LRESULT CALLBACK traceSplitterPaint(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data) {
    if(msg==WM_PAINT) ++*reinterpret_cast<int*>(data);
    return DefSubclassProc(h,msg,w,l);
}
bool splitterThemePixels(HWND owner,HWND panel) {
    const int y=180;
    auto left=clientBounds(owner,documents[active].edit).left;
    auto right=clientBounds(owner,panel).left;
    HWND boundaries[]={
        ChildWindowFromPointEx(owner,{left-2,y},CWP_SKIPINVISIBLE),
        ChildWindowFromPointEx(owner,{right-2,y},CWP_SKIPINVISIBLE)
    };
    int paints[2]{};
    struct Unhook {
        HWND* windows;
        ~Unhook(){ for(int i=0;i<2;++i) RemoveWindowSubclass(windows[i],traceSplitterPaint,92); }
    } unhook{boundaries};
    for(int i=0;i<2;++i)
        if(!boundaries[i] || boundaries[i]==owner || !SetWindowSubclass(boundaries[i],traceSplitterPaint,92,
           reinterpret_cast<DWORD_PTR>(&paints[i]))) return false;
    for(int step=0;step<4;++step) {
        paints[0]=paints[1]=0;
        SendMessageW(owner,WM_COMMAND,ID_THEME,0);
        if(!paints[0] || !paints[1]) {
            std::printf("Theme transition dark=%d: splitter WM_PAINT counts %d,%d\n",dark,paints[0],paints[1]);
            return false;
        }
        PrintedClient frame(owner);
        const auto background=dark?RGB(32,32,32):RGB(243,243,243);
        const auto line=dark?RGB(71,71,71):RGB(181,181,181);
        if(!frame.printed) return false;
        for(auto splitter:boundaries) {
            const auto rect=clientBounds(owner,splitter);
            if(rect.right-rect.left!=4 || frame.pixel(rect.left,y)!=background ||
               frame.pixel(rect.left+2,y)!=line || frame.pixel(rect.left+3,y)!=background) return false;
        }
    }
    return true;
}
bool splitterPixels(HWND owner,HWND panel,bool right,VaultPaintTrace& trace) {
    RECT client{}; GetClientRect(owner,&client);
    auto note=documents[active].edit;
    auto boundary=right?clientBounds(owner,panel).left:clientBounds(owner,note).left;
    const int y=180;
    HWND splitter=ChildWindowFromPointEx(owner,{boundary-2,y},CWP_SKIPINVISIBLE|CWP_SKIPDISABLED);
    if(!splitter || splitter==owner) return false;
    auto normal=dark?RGB(71,71,71):RGB(181,181,181);
    auto background=dark?RGB(32,32,32):RGB(243,243,243);
    auto accent=dark?RGB(113,138,161):RGB(110,144,176);
    auto before=clientBounds(owner,splitter);
    if(before.right-before.left!=4) return false;
    PrintedClient idle(owner);
    if(!idle.printed || idle.pixel(before.left,y)!=background || idle.pixel(before.left+2,y)!=normal) {
        std::printf("Splitter idle dark=%d right=%d bounds=%ld,%ld colors=%lx,%lx\n",dark,right,
                    before.left,before.right,idle.pixel(before.left,y),idle.pixel(before.left+2,y));
        return false;
    }
    for(int endMode=0;endMode<3;++endMode) {
        before=clientBounds(owner,splitter);
        auto localY=y-before.top;
        SendMessageW(splitter,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(2,localY));
        if(GetCapture()!=splitter) return false;
        SendMessageW(splitter,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(2+(right?-20:20),localY));
        auto moved=clientBounds(owner,splitter);
        if(moved.left==before.left) { ReleaseCapture(); return false; }
        PrintedClient dragging(owner);
        if(!dragging.printed || dragging.pixel(moved.left+1,y)!=accent) { ReleaseCapture(); return false; }
        trace.painted={};
        if(endMode==0) SendMessageW(splitter,WM_LBUTTONUP,0,MAKELPARAM(2,localY));
        else if(endMode==1) SendMessageW(splitter,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(-8000,localY));
        else { SetCapture(owner); ReleaseCapture(); }
        if(GetCapture()==splitter) { ReleaseCapture(); return false; }
        if(!PtInRect(&trace.painted,{before.left+2,y}) || !PtInRect(&trace.painted,{moved.left+2,y})) return false;
        PrintedClient released(owner);
        if(!released.printed || released.pixel(moved.left,y)!=background || released.pixel(moved.left+1,y)!=background || released.pixel(moved.left+2,y)!=normal ||
           released.pixel(moved.left+3,y)!=background || released.pixel(before.left+2,y)==accent) return false;

        // Redrawing at the same width must leave the same header and old/new splitter areas.
        const auto paints=trace.headerPaints;
        redrawVaultHeader(owner);
        PrintedClient clean(owner);
        if(!clean.printed || trace.headerPaints<=paints) return false;
        for(int x=min(before.left,moved.left)-2;x<max(before.right,moved.right)+2;++x)
            for(int row:{60,75,98,y,300})
                if(released.pixel(x,row)!=clean.pixel(x,row)) return false;
        const auto more=vaultHeaderRects(sidebarWidth(client.right)).more;
        bool dots=false;
        for(int x=more.left+4;x<more.right-4;++x)
            for(int row=more.top+5;row<more.bottom-5;++row)
                if(released.pixel(x,row)!=background) dots=true;
        auto button=clientBounds(owner,sidebarToggle);
        if(!dots || released.pixel(button.left+2,button.top+2)!=(dark?RGB(36,36,36):RGB(239,239,239))) return false;
    }
    return true;
}

int main() {
    if(!LoadLibraryW(L"Scintilla.dll")) return 1;
    auto lexilla=LoadLibraryW(L"lexilla.dll");
    if(!lexilla) return 2;
    createLexer=reinterpret_cast<CreateLexerFn>(GetProcAddress(lexilla,"CreateLexer"));
    if(!createLexer) return 3;
    auto base=fs::temp_directory_path()/(L"NativeNotes-wiki-test-"+std::to_wstring(GetCurrentProcessId()));
    auto root=base/L"notes";
    if(!fs::create_directories(root)) return 4;
    struct Cleanup { fs::path root; ~Cleanup(){std::error_code ec; fs::remove_all(root,ec);} } cleanup{base};
    rootFolder=root.wstring(); sessionPath=base/L"session.bin";
    hiddenItemsMode.store(HiddenItemsMode::Hide);
    const auto target=root/L"오늘 할 일.md", source=root/L"여행 계획.md";
    std::wstring document=L"# 오늘 할 일\n\n오후 일정\n\n";
    for(int i=0;i<85;++i) document+=L"문단 내용입니다.\n";
    document+=L"\n## 오후 일정\n작업을 마치기\n";
    writeNote(target,document);
    writeNote(source,L"# 여행 계획\n\n> - [ ] [[ 닫히지 않음 + [[  [[오늘 할 일#오후 일정]] **확인**\n- [[오늘 할 일|별명]] 두 번째 줄\n![[오늘 할 일]]\n");
    writeNote(root/L"기타.md",L"관련 없는 내용\n");
    auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW bar{}; bar.hInstance=instance; bar.lpszClassName=L"NativeNotesToolbar"; bar.lpfnWndProc=toolbarProc; RegisterClassW(&bar);
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    HWND h=CreateWindowExW(0,wc.lpszClassName,L"Wiki test",WS_OVERLAPPEDWINDOW,0,0,900,650,nullptr,nullptr,instance,nullptr);
    struct WindowCleanup { HWND h; ~WindowCleanup(){if(IsWindow(h)) DestroyWindow(h);} } windowCleanup{h};
    if(!h || !waitFor([]{return !!currentVaultIndex();}) || !loadFile(target.wstring())) return 5;
    auto index=currentVaultIndex();
    auto rows=noteBacklinks(*index,target);
    if(rows.size()!=2 || rows[0].path!=source || rows[0].line!=2 || rows[0].snippet!=L"닫히지 않음 + 오늘 할 일#오후 일정 확인" || rows[1].snippet!=L"별명 두 번째 줄") return 6;
    if(wikiCompletionOptions(*index,L"할 일",source)!=std::vector<std::wstring>{L"오늘 할 일"} ||
       wikiCompletionOptions(*index,L"오늘 할 일#오후",source)!=std::vector<std::wstring>{L"오후 일정"}) return 7;

    toggleBacklinks(h);
    HWND panel=GetDlgItem(h,ID_BACKLINK_LIST);
    if(!panel || SendMessageW(panel,LB_GETCOUNT,0,0)!=4) return 8;
    auto bounds=[](HWND control) { RECT rect{}; GetWindowRect(control,&rect); return rect; };
    showNoteToast(h,L"layout-test-toast");
    auto toast=FindWindowExW(h,nullptr,L"STATIC",L"layout-test-toast");
    if(!toast) return 26;
    auto testGeometry=[&](HWND edit) {
        const auto body=bounds(edit), reading=bounds(preview), right=bounds(panel), noteToast=bounds(toast);
        RECT client{}; GetClientRect(h,&client);
        MapWindowPoints(h,nullptr,reinterpret_cast<POINT*>(&client),2);
        if(body.left!=reading.left || body.right!=reading.right || body.top!=reading.top || body.bottom!=reading.bottom ||
           noteToast.left<body.left || noteToast.right>body.right || noteToast.bottom>body.bottom) return false;
        if((GetWindowLongPtrW(panel,GWL_STYLE)&WS_VISIBLE)==0) return body.right==client.right;
        auto panelTabs=bounds(GetDlgItem(h,ID_RIGHT_PANEL_TABS));
        return body.right<right.left && right.right==client.right && body.bottom==right.bottom &&
               body.top==panelTabs.top && panelTabs.bottom==right.top && panelTabs.left==right.left && panelTabs.right==right.right;
    };
    auto buttonColorsMatch=[&]() {
        HDC dc=CreateCompatibleDC(nullptr);
        HBITMAP bitmap=CreateBitmap(18,32,1,32,nullptr);
        auto old=SelectObject(dc,bitmap);
        DRAWITEMSTRUCT item{};
        item.CtlType=ODT_BUTTON; item.hwndItem=sidebarToggle; item.hDC=dc; item.rcItem={0,0,18,32};
        SendMessageW(h,WM_DRAWITEM,ID_SIDEBAR_TOGGLE,reinterpret_cast<LPARAM>(&item));
        auto rest=GetPixel(dc,2,2);
        SetPropW(sidebarToggle,L"NativeNotesSidebarHover",reinterpret_cast<HANDLE>(1));
        SendMessageW(h,WM_DRAWITEM,ID_SIDEBAR_TOGGLE,reinterpret_cast<LPARAM>(&item));
        auto hover=GetPixel(dc,2,2);
        RemovePropW(sidebarToggle,L"NativeNotesSidebarHover");
        SelectObject(dc,old); DeleteObject(bitmap); DeleteDC(dc);
        return rest==(dark?RGB(36,36,36):RGB(239,239,239)) && hover==(dark?RGB(57,57,57):RGB(222,232,242));
    };
    vaultPanelWidth=260; backlinkPanelWidth=240;
    defaultSaveFolder.clear();
    saveSettings();
    vaultPanelWidth=0; backlinkPanelWidth=0;
    loadSettings();
    if(vaultPanelWidth!=260 || backlinkPanelWidth!=240 || !defaultSaveFolder.empty()) return 31;
    for(bool light:{false,true}) {
        dark=!light;
        themeEditor(documents[active].edit);
        for(bool collapsed:{false,true}) {
            sidebarCollapsed=collapsed;
            for(int i=0;i<2;++i) {
                // Toggling via the app's command path also tests immediate layout.
                SendMessageW(h,WM_COMMAND,ID_VIEW_BACKLINKS,0);
                auto current=documents[active].edit;
                if(!testGeometry(current) || !buttonColorsMatch()) return 27;
                RECT client{}; GetClientRect(h,&client);
                auto editable=bounds(current), right=bounds(panel);
                MapWindowPoints(h,nullptr,reinterpret_cast<POINT*>(&client),2);
                if(editable.left-client.left!=sidebarWidth(client.right-client.left) ||
                   ((GetWindowLongPtrW(panel,GWL_STYLE)&WS_VISIBLE) && right.right-right.left!=240)) return 32;
                SendMessageW(h,WM_COMMAND,ID_READ,0);
                if(!testGeometry(current)) return 28;
                SetWindowPos(h,nullptr,0,0,i?900:650,650,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
                if(!testGeometry(current)) return 29;
                SendMessageW(h,WM_COMMAND,ID_READ,0);
            }
        }
    }
    sidebarCollapsed=false; layout();
    ShowWindow(h,SW_SHOWNOACTIVATE);
    VaultPaintTrace trace{};
    SetWindowSubclass(h,traceVaultPaint,91,reinterpret_cast<DWORD_PTR>(&trace));
    for(int i=0;i<4;++i) {
        const auto count=trace.togglePaints;
        SendMessageW(h,WM_COMMAND,ID_THEME,0);
        if(trace.togglePaints<=count || trace.toggleDark!=dark || !buttonColorsMatch()) return 33;
    }
    for(int width:{160,220,380,640,160}) {
        const auto paints=trace.headerPaints;
        RECT client{}; GetClientRect(h,&client);
        const auto before=sidebarWidth(client.right);
        vaultPanelWidth=width; layout();
        const auto after=sidebarWidth(client.right);
        const auto header=vaultHeaderRects(after);
        if(header.more.left>=header.more.right || header.more.right>after ||
           header.title.right>header.parent.left || header.add.right>header.more.left ||
           (before!=after && trace.headerPaints<=paints)) return 34;
    }
    const auto paints=trace.headerPaints;
    SendMessageW(h,WM_COMMAND,ID_SIDEBAR_TOGGLE,0);
    if(!sidebarCollapsed || trace.headerPaints<=paints) return 35;
    SendMessageW(h,WM_COMMAND,ID_SIDEBAR_TOGGLE,0);
    for(bool isDark:{false,true}) {
        if(dark!=isDark) SendMessageW(h,WM_COMMAND,ID_THEME,0);
        vaultPanelWidth=235; backlinkPanelWidth=240; layout();
        if(!splitterPixels(h,panel,false,trace) || !splitterPixels(h,panel,true,trace)) return 36;
    }
    if(!splitterThemePixels(h,panel)) return 37;
    RemoveWindowSubclass(h,traceVaultPaint,91);
    dismissVaultIndexToast(h);
    SendMessageW(panel,LB_SETCURSEL,2,0);
    SendMessageW(h,WM_COMMAND,MAKEWPARAM(ID_BACKLINK_LIST,LBN_SELCHANGE),reinterpret_cast<LPARAM>(panel));
    if(!waitFor([&]{return documents[active].path==source.wstring();})) return 9;
    auto edit=documents[active].edit;
    if(sci(edit,SCI_GETCURRENTPOS)!=static_cast<LRESULT>(rows[0].byteOffset)) return 10;
    SendMessageW(h,WM_COMMAND,ID_READ,0);
    if(previewActions.size()!=2 || previewActions[0].heading!=L"오후 일정") return 11;
    const auto& action=previewActions.front();
    openInternalPreviewLink(action.url,action.heading,action.broken);
    if(documents[active].path!=target.wstring()) return 12;
    edit=documents[active].edit;
    auto heading=sci(edit,SCI_GETCURRENTPOS);
    if(heading!=static_cast<LRESULT>(utf8(document.substr(0,document.find(L"## 오후 일정"))).size())) return 13;
    if(!readMode) SendMessageW(h,WM_COMMAND,ID_READ,0);
    updatePreview();
    if(previewHeadingPosition(heading)<0 || !jumpToNoteHeading(L"오후 일정") || jumpToNoteHeading(L"없는 제목")) return 14;
    POINT scroll{};
    SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
    if(scroll.y<=0) return 15;

    SendMessageW(h,WM_COMMAND,ID_READ,0);
    auto initial=utf8(L"[[오늘 할 일#오후");
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(initial.c_str()));
    sci(edit,SCI_GOTOPOS,initial.size());
    SCNotification typed{}; typed.nmhdr.hwndFrom=edit; typed.nmhdr.code=SCN_CHARADDED;
    SendMessageW(h,WM_NOTIFY,0,reinterpret_cast<LPARAM>(&typed));
    if(!sci(edit,SCI_AUTOCACTIVE)) return 16;
    for(bool isDark:{false,true}) {
        dark=isDark; refreshWikiCompletion(edit);
        auto expected=isDark?RGB(37,37,38):RGB(255,255,255);
        auto accent=isDark?RGB(43,79,112):RGB(0,103,192);
                auto back=static_cast<uint32_t>(sci(edit,SCI_GETELEMENTCOLOUR,SC_ELEMENT_LIST_BACK));
        auto selected=static_cast<uint32_t>(sci(edit,SCI_GETELEMENTCOLOUR,SC_ELEMENT_LIST_SELECTED_BACK));
        if(back!=(expected|0xff000000u) || selected!=(accent|0xff000000u)) {
            std::printf("Dark=%d background=0x%08x selection=0x%08x\n",isDark,back,selected);
            return 30;
        }
    }
    sci(edit,SCI_AUTOCCOMPLETE);
    char result[192]{};
    sci(edit,SCI_GETTEXT,sizeof(result),reinterpret_cast<LPARAM>(result));
    if(std::string(result)!=utf8(L"[[오늘 할 일#오후 일정]]")) return 17;

    initial=utf8(L"[[할 일");
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(initial.c_str()));
    sci(edit,SCI_GOTOPOS,initial.size());
    SendMessageW(h,WM_NOTIFY,0,reinterpret_cast<LPARAM>(&typed));
    if(!sci(edit,SCI_AUTOCACTIVE)) return 24;
    sci(edit,SCI_AUTOCCOMPLETE);
    sci(edit,SCI_GETTEXT,sizeof(result),reinterpret_cast<LPARAM>(result));
    if(std::string(result)!=utf8(L"[[오늘 할 일]]")) return 25;

    if(!createMissingLinkNote(root,L"새 노트").empty() && fs::is_regular_file(root/L"새 노트.md")) {
        initial=utf8(L"[[할 일");
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(initial.c_str()));
    sci(edit,SCI_GOTOPOS,initial.size());
    SendMessageW(h,WM_NOTIFY,0,reinterpret_cast<LPARAM>(&typed));
    if(!sci(edit,SCI_AUTOCACTIVE)) return 24;
    sci(edit,SCI_AUTOCCOMPLETE);
    sci(edit,SCI_GETTEXT,sizeof(result),reinterpret_cast<LPARAM>(result));
    if(std::string(result)!=utf8(L"[[오늘 할 일]]")) return 25;

    if(!createMissingLinkNote(root,L"새 노트").empty() || !createMissingLinkNote(root,L"../밖").empty()) return 18;
    } else return 19;
    auto renamed=root/L"바뀐 이름.md";
    fs::rename(source,renamed);
    if(!waitFor([&]{auto now=currentVaultIndex(); if(!now) return false;
        auto links=noteBacklinks(*now,target); return links.size()==2 && links[0].path==renamed;})) return 20;
    fs::remove(renamed);
    if(!waitFor([&]{auto now=currentVaultIndex(); return now && noteBacklinks(*now,target).empty();})) return 21;

    if(GetEnvironmentVariableW(L"NATIVE_NOTES_CHECK_EXAMPLES",nullptr,0)) {
        const fs::path examples=L"C:\\Notes";
        rootFolder=examples.wstring();
        startVaultIndex(rootFolder,false,{},h);
        if(!waitFor([]{return !!currentVaultIndex();})) return 22;
        auto examplesIndex=currentVaultIndex();
        auto backlinks=noteBacklinks(*examplesIndex,examples/L"오늘 할 일.md");
        auto headings=wikiCompletionOptions(*examplesIndex,L"오늘 할 일#오",examples/L"여행 계획.md");
        if(backlinks.size()<4 || headings!=std::vector<std::wstring>{L"오늘 할 일",L"오전",L"오후"}) return 23;
        std::printf("C:\\Notes example: %zu backlink rows, %zu heading completions\n",backlinks.size(),headings.size());
    }
    std::puts("Backlinks, autocomplete, heading navigation and note creation passed");
    return 0;
}
