#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain

int main() {
    auto instance=GetModuleHandleW(nullptr);
    LoadLibraryW(L"Scintilla.dll");
    WNDCLASSW bar{}; bar.hInstance=instance; bar.lpszClassName=L"NativeNotesToolbar"; bar.lpfnWndProc=toolbarProc; RegisterClassW(&bar);
    WNDCLASSW window{}; window.hInstance=instance; window.lpszClassName=L"NativeNotesWindow"; window.lpfnWndProc=windowProc; RegisterClassW(&window);
    HWND h=CreateWindowExW(0,L"NativeNotesWindow",L"Toolbar test",WS_OVERLAPPEDWINDOW,
        0,0,800,600,nullptr,nullptr,instance,nullptr);
    if(!h || !toolbar || !findTips) return 1;
    struct Cleanup { HWND h; ~Cleanup() { if(IsWindow(h)) DestroyWindow(h); } } cleanup{h};
    RECT area{}; GetClientRect(toolbar,&area);
    for(int i=12;i<toolbarButtonCount;++i) {
        RECT button=toolbarButtonRect(i,area.right);
        if(button.right<=button.left) return 2;
        TTTOOLINFOW tip{}; tip.cbSize=TTTOOLINFOW_V2_SIZE; tip.hwnd=toolbar; tip.uId=i+1;
        if(!SendMessageW(findTips,TTM_GETTOOLINFOW,0,reinterpret_cast<LPARAM>(&tip))) return 3;
        if(tip.rect.left!=button.left || tip.rect.right!=button.right) return 4;
        wchar_t label[128]{};
        tip.lpszText=label;
        SendMessageW(findTips,TTM_GETTEXTW,0,reinterpret_cast<LPARAM>(&tip));
        if(!label[0]) return 12;
    }
    if(toolbarButtonCommand(12)!=ID_VAULT_SEARCH || toolbarButtonCommand(13)!=ID_VIEW_WRAP ||
       toolbarButtonCommand(14)!=ID_VIEW_ALL_SYMBOLS || toolbarButtonCommand(15)!=ID_SETTINGS) return 5;
    auto click=[&](int index) {
        RECT button=toolbarButtonRect(index,area.right);
        SendMessageW(toolbar,WM_LBUTTONUP,0,MAKELPARAM((button.left+button.right)/2,17));
    };
    click(12);
    if(!vaultSearchVisible()) return 6;
    leaveVaultSearch();
    bool initialWrap=editorWrap;
    click(13);
    if(editorWrap==initialWrap || toolbarButtonActive(13)!=editorWrap) return 7;
    click(13);
    if(editorWrap!=initialWrap) return 8;
    bool initialWhitespace=showWhitespace,initialEol=showLineEnds;
    click(14);
    if(!showWhitespace || !showLineEnds || !toolbarButtonActive(14)) return 9;
    click(14);
    if(showWhitespace || showLineEnds || toolbarButtonActive(14)) return 10;
    showWhitespace=initialWhitespace; showLineEnds=initialEol;
    saveSettings();
    MoveWindow(toolbar,0,0,480,34,TRUE);
    RECT settings=toolbarButtonRect(15,480);
    if(settings.right!=480-8 || toolbarButtonRect(14,480).right!=0) return 11;
    return 0;
}
