#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain

static bool checked(HMENU menu,int id) {
    UINT state=GetMenuState(menu,id,MF_BYCOMMAND);
    return state!=static_cast<UINT>(-1) && (state&MF_CHECKED)!=0;
}

static bool menuLabel(HMENU menu,int position,const wchar_t* expected) {
    wchar_t text[100]{};
    GetMenuStringW(menu,position,text,100,MF_BYPOSITION);
    return wcscmp(text,expected)==0;
}

int main() {
    auto base=std::filesystem::temp_directory_path()/(L"NativeNotes-view-options-"+std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directories(base);
    sessionPath=base/L"session.bin";
    auto instance=GetModuleHandleW(nullptr);
    if(!LoadLibraryW(L"Scintilla.dll")) return 1;
    WNDCLASSW bar{}; bar.hInstance=instance; bar.lpszClassName=L"NativeNotesToolbar"; bar.lpfnWndProc=toolbarProc; RegisterClassW(&bar);
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    HMENU menu=CreateMenu(),view=CreatePopupMenu(),screenMode=CreatePopupMenu(),editorDisplay=CreatePopupMenu();
    HMENU language=CreatePopupMenu(),fold=CreatePopupMenu(),viewTabs=CreatePopupMenu(),fontSize=CreatePopupMenu();
    for(int i=0;i<3;++i) AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(CreatePopupMenu()),L"기타");
    AppendMenuW(screenMode,MF_STRING,ID_THEME,L"라이트/다크 전환");
    AppendMenuW(screenMode,MF_STRING,ID_READ,L"읽기 모드 전환");
    AppendMenuW(screenMode,MF_STRING,ID_FOCUS_MODE,L"집중 편집 모드\tCtrl+Shift+F11");
    AppendMenuW(screenMode,MF_STRING,ID_VIEW_ALWAYS_ON_TOP,L"항상 위에 표시");
    AppendMenuW(editorDisplay,MF_STRING,ID_VIEW_WRAP,L"자동 줄바꿈");
    AppendMenuW(editorDisplay,MF_SEPARATOR,0,nullptr);
    AppendMenuW(editorDisplay,MF_STRING,ID_VIEW_WHITESPACE,L"공백·탭 표시");
    AppendMenuW(editorDisplay,MF_STRING,ID_VIEW_EOL,L"줄 끝(CR/LF) 표시");
    AppendMenuW(editorDisplay,MF_STRING,ID_VIEW_ALL_SYMBOLS,L"모두 표시");
    AppendMenuW(fold,MF_STRING,ID_FOLD_ALL,L"모두 접기");
    AppendMenuW(fold,MF_STRING,ID_UNFOLD_ALL,L"모두 펼치기");
    AppendMenuW(fold,MF_SEPARATOR,0,nullptr);
    AppendMenuW(fold,MF_STRING,ID_FOLD_CURRENT,L"현재 단계 접기");
    AppendMenuW(fold,MF_STRING,ID_UNFOLD_CURRENT,L"현재 단계 펼치기");
    AppendMenuW(viewTabs,MF_STRING,ID_TAB_NEXT,L"다음 탭\tCtrl+Tab");
    AppendMenuW(viewTabs,MF_STRING,ID_TAB_PREVIOUS,L"이전 탭\tCtrl+Shift+Tab");
    AppendMenuW(fontSize,MF_STRING,ID_FONT_BIGGER,L"편집 글자 크게\tCtrl++");
    AppendMenuW(fontSize,MF_STRING,ID_FONT_SMALLER,L"편집 글자 작게\tCtrl+-");
    AppendMenuW(fontSize,MF_STRING,ID_FONT_RESET,L"편집 글자 기본 크기\tCtrl+0");
    AppendMenuW(view,MF_POPUP,reinterpret_cast<UINT_PTR>(screenMode),L"화면 모드");
    AppendMenuW(view,MF_POPUP,reinterpret_cast<UINT_PTR>(editorDisplay),L"편집 표시");
    AppendMenuW(view,MF_POPUP,reinterpret_cast<UINT_PTR>(fold),L"접기");
    AppendMenuW(view,MF_POPUP,reinterpret_cast<UINT_PTR>(language),L"언어");
    AppendMenuW(view,MF_POPUP,reinterpret_cast<UINT_PTR>(viewTabs),L"탭");
    AppendMenuW(view,MF_POPUP,reinterpret_cast<UINT_PTR>(fontSize),L"글자 크기");
    AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(view),L"보기");
    if(GetMenuItemCount(view)!=6 || !menuLabel(view,0,L"화면 모드") || !menuLabel(view,1,L"편집 표시") ||
       !menuLabel(view,2,L"접기") || !menuLabel(view,3,L"언어") || !menuLabel(view,4,L"탭") || !menuLabel(view,5,L"글자 크기") ||
       !menuLabel(screenMode,1,L"읽기 모드 전환") || GetMenuItemCount(editorDisplay)!=5 || GetMenuItemCount(fold)!=5 ||
       !(GetMenuState(editorDisplay,1,MF_BYPOSITION)&MF_SEPARATOR)) return 12;
    HWND window=CreateWindowExW(0,L"NativeNotesWindow",L"View options",WS_OVERLAPPEDWINDOW,0,0,800,600,nullptr,menu,instance,nullptr);
    if(!window) return 2;
    ShowWindow(window,SW_SHOWNOACTIVATE);
    newDocument(L"둘째.md");
    if(documents.size()<2 || !checked(editorDisplay,ID_VIEW_WRAP) ||
       sci(documents[0].edit,SCI_GETWRAPMODE)!=SC_WRAP_WORD ||
       sci(documents[1].edit,SCI_GETWRAPMODE)!=SC_WRAP_WORD) return 3;
    SendMessageW(window,WM_COMMAND,ID_VIEW_WRAP,0);
    if(editorWrap || checked(editorDisplay,ID_VIEW_WRAP) ||
       sci(documents[0].edit,SCI_GETWRAPMODE)!=SC_WRAP_NONE ||
       sci(documents[1].edit,SCI_GETWRAPMODE)!=SC_WRAP_NONE) return 4;
    SendMessageW(window,WM_COMMAND,ID_READ,0);
    if(!readMode || !IsWindowVisible(preview)) return 5;
    SendMessageW(window,WM_COMMAND,ID_VIEW_WHITESPACE,0);
    SendMessageW(window,WM_COMMAND,ID_VIEW_EOL,0);
    if(!showWhitespace || !showLineEnds || !checked(editorDisplay,ID_VIEW_WHITESPACE) ||
       !checked(editorDisplay,ID_VIEW_EOL) || !checked(editorDisplay,ID_VIEW_ALL_SYMBOLS) ||
       sci(documents[0].edit,SCI_GETVIEWWS)!=SCWS_VISIBLEALWAYS ||
       !sci(documents[1].edit,SCI_GETVIEWEOL) || !readMode || !IsWindowVisible(preview)) return 6;
    SendMessageW(window,WM_COMMAND,ID_VIEW_ALL_SYMBOLS,0);
    if(showWhitespace || showLineEnds || checked(editorDisplay,ID_VIEW_ALL_SYMBOLS) ||
       sci(documents[0].edit,SCI_GETVIEWWS)!=SCWS_INVISIBLE || sci(documents[1].edit,SCI_GETVIEWEOL)) return 7;
    SendMessageW(window,WM_COMMAND,ID_VIEW_ALWAYS_ON_TOP,0);
    if(!alwaysOnTop || !checked(screenMode,ID_VIEW_ALWAYS_ON_TOP) ||
       !(GetWindowLongPtrW(window,GWL_EXSTYLE)&WS_EX_TOPMOST)) return 8;
    editorWrap=true; showWhitespace=true; showLineEnds=true; alwaysOnTop=false;
    loadSettings();
    if(editorWrap || showWhitespace || showLineEnds || !alwaysOnTop) return 9;
    SendMessageW(window,WM_COMMAND,ID_READ,0);
    if(readMode || sci(documents[active].edit,SCI_GETWRAPMODE)!=SC_WRAP_NONE) return 10;
    SendMessageW(window,WM_COMMAND,ID_VIEW_ALWAYS_ON_TOP,0);
    if(alwaysOnTop || checked(screenMode,ID_VIEW_ALWAYS_ON_TOP) ||
       (GetWindowLongPtrW(window,GWL_EXSTYLE)&WS_EX_TOPMOST)) return 11;
    SetWindowPos(window,nullptr,0,0,1400,700,SWP_NOMOVE|SWP_NOZORDER);
    RECT originalEdit{},originalTree{};
    GetWindowRect(documents[active].edit,&originalEdit);
    GetWindowRect(tree,&originalTree);
    bool originalCollapsed=sidebarCollapsed;
    SendMessageW(window,WM_COMMAND,ID_FOCUS_MODE,0);
    if(!focusMode || !checked(screenMode,ID_FOCUS_MODE) || IsWindowVisible(toolbar) ||
       IsWindowVisible(tabs) || IsWindowVisible(tree) || IsWindowVisible(filterBox) ||
       IsWindowVisible(sidebarToggle) || !IsWindowVisible(statusBar)) return 13;
    RECT focused{}; GetWindowRect(documents[active].edit,&focused);
    RECT client{}; GetClientRect(window,&client);
    POINT origin{}; ClientToScreen(window,&origin);
    if(focused.right-focused.left>=client.right ||
       abs((focused.left+focused.right)/2-(origin.x+client.right/2))>2) return 14;
    SendMessageW(window,WM_COMMAND,ID_TAB_PREVIOUS,0);
    if(!focusMode || IsWindowVisible(tabs)) return 15;
    SendMessageW(window,WM_COMMAND,ID_READ,0);
    if(!readMode || !IsWindowVisible(preview) || !focusMode) return 16;
    showFind(false);
    SendMessageW(findBox,WM_KEYDOWN,VK_ESCAPE,0);
    if(findVisible || !focusMode) return 17;
    SendMessageW(preview,WM_KEYDOWN,VK_ESCAPE,0);
    if(focusMode || checked(screenMode,ID_FOCUS_MODE) || !IsWindowVisible(toolbar) ||
       !IsWindowVisible(tabs) || sidebarCollapsed!=originalCollapsed) return 18;
    SendMessageW(window,WM_COMMAND,ID_READ,0);
    SendMessageW(window,WM_COMMAND,ID_TAB_NEXT,0);
    RECT restoredEdit{},restoredTree{};
    GetWindowRect(documents[active].edit,&restoredEdit);
    GetWindowRect(tree,&restoredTree);
    if(!EqualRect(&originalEdit,&restoredEdit) || !EqualRect(&originalTree,&restoredTree)) return 19;
    SendMessageW(window,WM_COMMAND,ID_SIDEBAR_TOGGLE,0);
    RECT collapsedEdit{},collapsedToggle{};
    GetWindowRect(documents[active].edit,&collapsedEdit);
    GetWindowRect(sidebarToggle,&collapsedToggle);
    SendMessageW(window,WM_COMMAND,ID_FOCUS_MODE,0);
    SendMessageW(window,WM_COMMAND,ID_FOCUS_MODE,0);
    RECT restoredCollapsedEdit{},restoredToggle{};
    GetWindowRect(documents[active].edit,&restoredCollapsedEdit);
    GetWindowRect(sidebarToggle,&restoredToggle);
    if(!sidebarCollapsed || !EqualRect(&collapsedEdit,&restoredCollapsedEdit) ||
       !EqualRect(&collapsedToggle,&restoredToggle) || !IsWindowVisible(sidebarToggle)) return 20;
    SetWindowPos(window,nullptr,0,0,480,500,SWP_NOMOVE|SWP_NOZORDER);
    SendMessageW(window,WM_COMMAND,ID_FOCUS_MODE,0);
    GetClientRect(window,&client); GetWindowRect(documents[active].edit,&focused);
    if(focused.right-focused.left!=client.right) return 21;
    SendMessageW(window,WM_COMMAND,ID_FOCUS_MODE,0);
    DestroyWindow(window);
    std::filesystem::remove_all(base);
    return 0;
}
